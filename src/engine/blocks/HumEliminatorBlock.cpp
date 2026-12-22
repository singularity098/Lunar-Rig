// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/HumEliminatorBlock.hpp"

#include "engine/dsp/BurstSuppressor.hpp"
#include "engine/dsp/HumCanceller.hpp"
#include "engine/dsp/ToneCanceller.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

namespace lunarrig {

namespace {

constexpr const char* kMainsNames[] = { "60 Hz", "50 Hz" };
constexpr const char* kLearningNames[] = { "Auto", "Hold" };

// What a channel has learnt, independent of the sample rate: what a saved project keeps
struct ChannelProfile {
    bool valid = false;
    double hz = 0.0; // the mains frequency found
    float table[HumCanceller::kProfilePoints] = {};
    float bursts[BurstSuppressor::kBins] = {};
    int toneCount = 0;
    double toneHz[ToneCanceller::kMaxTones] = {};
    float toneLevel[ToneCanceller::kMaxTones] = {};
};

struct Profile {
    ChannelProfile channels[2];
    bool any() const { return channels[0].valid || channels[1].valid; }
};

// A stacked profile (owner, 2026-12-21: "stack trainings into a single profile that works for both" pickup positions):
// one layer per pickup's hum, each a whole Profile. One template can't cancel two different hums (an average of them
// cancels neither), so the block takes one layer at a time, the one that matches the hum it hears (matchStep()).
struct Stack {
    Profile layers[kHumMaxLayers];
    int count = 0;
    bool any() const { return count > 0 && layers[0].any(); }
    // only the layers in use, so publishing a single pickup's hum copies one
    void copyFrom(const Stack& other)
    {
        count = other.count;
        for (int l = 0; l < count; ++l)
            layers[l] = other.layers[l];
    }
};

// Base64 (RFC 4648, with padding), for the saved tables
constexpr char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string toBase64(const uint8_t* data, size_t size)
{
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3)
    {
        const uint32_t v = uint32_t(data[i]) << 16 | (i + 1 < size ? uint32_t(data[i + 1]) << 8 : 0u)
            | (i + 2 < size ? uint32_t(data[i + 2]) : 0u);
        out += kBase64[v >> 18 & 63];
        out += kBase64[v >> 12 & 63];
        out += i + 1 < size ? kBase64[v >> 6 & 63] : '=';
        out += i + 2 < size ? kBase64[v & 63] : '=';
    }
    return out;
}

// Decodes exactly `size` bytes, or fails
bool fromBase64(const std::string& text, uint8_t* out, size_t size)
{
    if (size == 0 || text.size() != (size + 2) / 3 * 4)
        return false;
    const size_t padding = (3 - size % 3) % 3;
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    size_t n = 0;
    for (size_t i = 0; i < text.size(); i += 4)
    {
        uint32_t v = 0;
        for (size_t j = 0; j < 4; ++j)
        {
            const size_t at = i + j;
            int d = value(text[at]);
            if (at >= text.size() - padding)
                d = text[at] == '=' ? 0 : -1; // the padding, and only there
            if (d < 0)
                return false;
            v = v << 6 | static_cast<uint32_t>(d);
        }
        for (int k = 2; k >= 0 && n < size; --k)
            out[n++] = static_cast<uint8_t>(v >> (8 * k) & 255);
    }
    return n == size;
}

nlohmann::json channelsToJson(const Profile& profile)
{
    nlohmann::json channels = nlohmann::json::array();
    for (const ChannelProfile& c : profile.channels)
    {
        if (!c.valid)
            break; // a second channel only after the first
        // the template as 16-bit samples of its peak, little-endian
        float peak = 0.0f;
        for (float v : c.table)
            peak = std::max(peak, std::abs(v));
        uint8_t table[HumCanceller::kProfilePoints * 2];
        for (int k = 0; k < HumCanceller::kProfilePoints; ++k)
        {
            const int v = peak > 0.0f ? static_cast<int>(std::lround(c.table[k] / peak * 32767.0f)) : 0;
            const uint16_t u = static_cast<uint16_t>(static_cast<int16_t>(std::clamp(v, -32767, 32767)));
            table[2 * k] = static_cast<uint8_t>(u & 255);
            table[2 * k + 1] = static_cast<uint8_t>(u >> 8);
        }
        uint8_t bursts[BurstSuppressor::kBins * 4];
        for (int b = 0; b < BurstSuppressor::kBins; ++b)
        {
            uint32_t u;
            std::memcpy(&u, &c.bursts[b], 4);
            for (int j = 0; j < 4; ++j)
                bursts[4 * b + j] = static_cast<uint8_t>(u >> (8 * j) & 255);
        }
        nlohmann::json tones = nlohmann::json::array();
        for (int k = 0; k < c.toneCount; ++k)
            tones.push_back({ c.toneHz[k], c.toneLevel[k] });
        channels.push_back({
            { "hz", c.hz },
            { "peak", peak },
            { "template", toBase64(table, sizeof(table)) },
            { "bursts", toBase64(bursts, sizeof(bursts)) },
            { "tones", std::move(tones) },
        });
    }
    return channels;
}

// A stacked profile's first layer is where a single one's hum is ("channels"), so older builds take that one; the
// others follow under "stack", each { "channels": [...] }
nlohmann::json stackToJson(const Stack& stack, double mains)
{
    nlohmann::json json = { { "version", 1 }, { "mains", mains }, { "channels", channelsToJson(stack.layers[0]) } };
    if (stack.count > 1)
    {
        nlohmann::json more = nlohmann::json::array();
        for (int l = 1; l < stack.count; ++l)
            more.push_back({ { "channels", channelsToJson(stack.layers[l]) } });
        json["stack"] = std::move(more);
    }
    return json;
}

bool jsonNumber(const nlohmann::json& j, const char* key, double& out)
{
    if (!j.contains(key) || !j[key].is_number())
        return false;
    out = j[key].get<double>();
    return std::isfinite(out);
}

// One layer's channels (hostile until checked)
bool channelsFromJson(const nlohmann::json& json, double mains, Profile& profile)
{
    profile = Profile {};
    if (!json.is_object() || !json.contains("channels") || !json["channels"].is_array() || json["channels"].size() > 2)
        return false;
    const auto& number = jsonNumber;
    int ch = 0;
    for (const nlohmann::json& j : json["channels"])
    {
        if (!j.is_object())
            return false;
        ChannelProfile& c = profile.channels[ch++];
        double peak = 0.0;
        if (!number(j, "hz", c.hz) || std::abs(c.hz - mains) > 1.0 || !number(j, "peak", peak) || peak < 0.0
            || peak > 10.0)
            return false;
        if (!j.contains("template") || !j["template"].is_string() || !j.contains("bursts") || !j["bursts"].is_string())
            return false;
        uint8_t table[HumCanceller::kProfilePoints * 2];
        uint8_t bursts[BurstSuppressor::kBins * 4];
        if (!fromBase64(j["template"].get<std::string>(), table, sizeof(table))
            || !fromBase64(j["bursts"].get<std::string>(), bursts, sizeof(bursts)))
            return false;
        for (int k = 0; k < HumCanceller::kProfilePoints; ++k)
        {
            const auto v = static_cast<int16_t>(static_cast<uint16_t>(table[2 * k] | table[2 * k + 1] << 8));
            c.table[k] = static_cast<float>(peak * v / 32767.0);
        }
        for (int b = 0; b < BurstSuppressor::kBins; ++b)
        {
            const uint32_t u = uint32_t(bursts[4 * b]) | uint32_t(bursts[4 * b + 1]) << 8
                | uint32_t(bursts[4 * b + 2]) << 16 | uint32_t(bursts[4 * b + 3]) << 24;
            float v;
            std::memcpy(&v, &u, 4);
            c.bursts[b] = std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f;
        }
        if (j.contains("tones"))
        {
            if (!j["tones"].is_array() || j["tones"].size() > ToneCanceller::kMaxTones)
                return false;
            for (const nlohmann::json& t : j["tones"])
            {
                if (!t.is_array() || t.size() != 2 || !t[0].is_number() || !t[1].is_number())
                    return false;
                const double hz = t[0].get<double>(), level = t[1].get<double>();
                if (!std::isfinite(hz) || !std::isfinite(level))
                    return false;
                c.toneHz[c.toneCount] = hz;
                c.toneLevel[c.toneCount] = static_cast<float>(level);
                ++c.toneCount;
            }
        }
        c.valid = true;
    }
    return profile.any();
}

// From a saved project or profile, so hostile until checked: anything out of place and nothing is taken
bool stackFromJson(const nlohmann::json& json, Stack& stack, double& mains)
{
    stack.count = 0;
    if (!json.is_object())
        return false;
    if (!jsonNumber(json, "mains", mains) || (mains != 50.0 && mains != 60.0))
        return false;
    if (!channelsFromJson(json, mains, stack.layers[0]))
        return false;
    int count = 1;
    if (json.contains("stack"))
    {
        const nlohmann::json& more = json["stack"];
        if (!more.is_array() || more.size() > static_cast<size_t>(kHumMaxLayers - 1))
            return false;
        for (const nlohmann::json& layer : more)
            if (!channelsFromJson(layer, mains, stack.layers[count++]))
                return false;
    }
    stack.count = count;
    return true;
}

// Whether two layers hold the same pickup's hum: channel 0's templates alike in shape at some shift (the phase a
// template was saved from is arbitrary), and in level within 3 dB
bool sameHum(const Profile& a, const Profile& b)
{
    constexpr int n = HumCanceller::kProfilePoints;
    const float* x = a.channels[0].table;
    const float* y = b.channels[0].table;
    double px = 0.0, py = 0.0;
    for (int k = 0; k < n; ++k)
    {
        px += double(x[k]) * x[k];
        py += double(y[k]) * y[k];
    }
    if (px <= 0.0 || py <= 0.0 || px > 2.0 * py || py > 2.0 * px)
        return false;
    double best = 0.0;
    for (int shift = 0; shift < n; ++shift)
    {
        double c = 0.0;
        for (int k = 0; k < n; ++k)
            c += double(x[k]) * y[(k + shift) & (n - 1)];
        best = std::max(best, c);
    }
    return best > kHumSameLayer * std::sqrt(px * py);
}

class HumEliminatorBlock : public Block {
public:
    HumEliminatorBlock()
        : fOwn(new Stack)
        , fBuffers(new Stack[3])
    {
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Channel& channel : fChannels)
        {
            channel.hum.prepare(sampleRate);
            channel.tones.prepare(sampleRate);
            channel.bursts.prepare(sampleRate);
            apply(channel);
        }
        fLearnSamples = static_cast<int>(kHumLearnSeconds * sampleRate);
        fPublishEvery = static_cast<int>(sampleRate);
        // the layers' matching: a period (at 50 Hz, the longest) of each layer's template and of the input
        fMatchCap = static_cast<int>(sampleRate / 50.0) + 8;
        fMatchSum.assign(static_cast<size_t>(fMatchCap), 0.0f);
        fMatchSquares.assign(static_cast<size_t>(fMatchCap), 0.0f);
        fMatchCount.assign(static_cast<size_t>(fMatchCap), 0);
        fLayerTables.assign(static_cast<size_t>(fMatchCap * kHumMaxLayers), 0.0f);
        fStackLoaded = false;
        // what it had learnt survives a new sample rate (the plugin activated again)
        startOver();
        fPendingLoad = fOwn->any();
    }

    bool configure(const nlohmann::json& config) override
    {
        // a saved project's hum: taken at the first process(), once the host has set Mains
        if (config.is_object() && config.contains(kLearntKey))
        {
            double mains = 60.0;
            fActive = 0;
            if (stackFromJson(config[kLearntKey], *fOwn, mains))
            {
                fOwnMains = mains;
                fPendingLoad = true;
                publish();
            }
            else
                fOwn->count = 0;
        }
        return true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kHumParamAmount:
            fAmount = std::clamp(value / 100.0f, 0.0f, 1.0f);
            break;
        case kHumParamAdapt:
            fAdapt = value;
            break;
        case kHumParamMains:
        {
            const double mains = value >= 0.5f ? 50.0 : 60.0;
            if (mains != fMains)
            {
                // the channels forget the hum (HumCanceller::setMains()): take the saved one again if it was for
                // this mains, else learn afresh
                fMains = mains;
                for (Channel& channel : fChannels)
                    apply(channel);
                startOver();
                fStackLoaded = false;
                fPendingLoad = fOwn->any();
            }
            return;
        }
        case kHumParamBursts:
            fBursts = std::clamp(value / 100.0f, 0.0f, 1.0f);
            break;
        case kHumParamLearning:
            fHoldMode = value >= 0.5f;
            return;
        case kHumParamLearn:
        {
            const bool pressed = value >= 0.5f;
            if (pressed && !fLearnPressed)
                fLearnRequest = true;
            fLearnPressed = pressed;
            return;
        }
        default:
            return;
        }
        for (Channel& channel : fChannels)
            apply(channel);
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fLearnRequest)
        {
            // forget everything (every layer of a stacked profile too), and learn afresh
            fLearnRequest = false;
            fPendingLoad = false;
            for (Channel& channel : fChannels)
            {
                channel.hum.reset();
                channel.tones.reset();
                channel.bursts.reset();
            }
            startOver();
            fOwn->count = 0;
            fOwn->layers[0] = Profile {};
            fActive = 0;
            fStackLoaded = false;
            publish();
        }
        if (fPendingLoad)
        {
            fPendingLoad = false;
            load();
        }
        if (fSwitchTo >= 0)
        {
            fActive = fSwitchTo;
            fSwitchTo = -1;
            loadLayer();
        }
        // a stacked profile is kept as it is (Auto would turn the layer in use into the next pickup's hum before
        // the switch to its own layer was made); Learn starts over from one
        const bool hold = (fHoldMode || fStackLoaded) && fLearnt;
        for (Channel& channel : fChannels)
        {
            channel.hum.setHold(hold);
            channel.tones.setHold(hold);
            channel.bursts.setHold(hold);
        }
        fMatchAdvance = 1.0 / fChannels[0].hum.period();

        // each channel has its own hum (a stereo block before this one may have changed it)
        for (uint32_t ch = 0; ch < numChannels && ch < 2; ++ch)
        {
            Channel& c = fChannels[ch];
            float* x = io[ch];
            for (uint32_t i = 0; i < frames; ++i)
            {
                if (ch == 0 && fStackLoaded)
                    matchSample(x[i]);
                // the whines first, so the hum's template never learns them (it would follow a whine near a harmonic
                // as it slowly turned, and add it back under a note); they learn from what's left of both, and
                // nothing learns while the hum's phase is searched for
                const bool locked = c.hum.locked();
                const float quiet = locked ? c.hum.learning() : 0.0f;
                const float y = c.hum.process(x[i] - c.tones.estimate());
                c.tones.update(y, quiet);
                x[i] = c.bursts.process(y, c.hum.phase(), c.hum.period(), quiet, locked);
                if (ch == 0 && !fLearnt && quiet >= 0.99f && ++fQuietSamples >= fLearnSamples)
                {
                    fLearnt = true;
                    fSincePublish = fPublishEvery; // save it now
                }
            }
        }
        if (fStackLoaded)
            matchStep(frames);

        // what it has learnt, for the project to save: once learnt, then while it keeps learning, once a second
        if (fLearnt && (!hold || !fOwn->any()))
        {
            fSincePublish += static_cast<int>(frames);
            if (fSincePublish >= fPublishEvery)
            {
                fSincePublish = 0;
                save(numChannels);
                publish();
            }
        }
    }

    void resume() override
    {
        // Switched on (owner, 2026-12-21): it learns from a clean slate, every time; Hold (a loaded profile) keeps
        // what it has
        if (!fHoldMode)
            fLearnRequest = true;
        // process() wasn't called while bypassed: the hum's phase, and the whines', are out of step
        for (Channel& channel : fChannels)
        {
            channel.hum.resync();
            channel.tones.resync();
        }
        restartMatch();
    }

    void reset() override
    {
        for (Channel& channel : fChannels)
        {
            channel.hum.reset();
            channel.tones.reset();
            channel.bursts.reset();
        }
        startOver();
        fStackLoaded = false;
        fPendingLoad = fOwn->any();
    }

    // How far along the learning is (100 once learnt)
    float meter() const override
    {
        return fLearnt ? 100.0f : 100.0f * static_cast<float>(fQuietSamples) / static_cast<float>(std::max(fLearnSamples, 1));
    }

    nlohmann::json learnt() const override
    {
        const std::lock_guard<std::mutex> lock(fReadMutex);
        if (fShared.load(std::memory_order_acquire) & kDirty)
            fFront = fShared.exchange(fFront, std::memory_order_acq_rel) & kIndex;
        const Stack& stack = fBuffers[fFront];
        if (!stack.any())
            return nullptr;
        return stackToJson(stack, fFrontMains[fFront]);
    }

private:
    struct Channel {
        HumCanceller hum;
        ToneCanceller tones;
        BurstSuppressor bursts;
    };

    void apply(Channel& channel) const
    {
        channel.hum.setMains(fMains);
        channel.hum.setLearnTime(fAdapt);
        channel.hum.setAmount(fAmount);
        channel.tones.setMains(fMains);
        channel.tones.setAmount(fAmount);
        channel.bursts.setAmount(fBursts);
    }

    void startOver()
    {
        fLearnt = false;
        fQuietSamples = 0;
        fSincePublish = 0;
    }

    // RT. The channels take what fOwn holds (if it's for this mains), the layer in use, and search for its phase
    void load()
    {
        fStackLoaded = false;
        if (!fOwn->any() || fOwnMains != fMains)
            return;
        fActive = std::clamp(fActive, 0, fOwn->count - 1);
        loadLayer();
        prepareMatch();
    }

    // RT. The layer fActive into the channels
    void loadLayer()
    {
        const Profile& layer = fOwn->layers[fActive];
        for (int ch = 0; ch < 2; ++ch)
        {
            // a second channel the project didn't keep starts from the first's
            const ChannelProfile& p = layer.channels[ch].valid ? layer.channels[ch] : layer.channels[0];
            if (!p.valid)
                continue;
            Channel& c = fChannels[ch];
            c.hum.reset();
            c.tones.reset();
            c.bursts.reset();
            c.hum.loadTemplate(p.table, p.hz);
            c.bursts.loadProfile(p.bursts);
            for (int k = 0; k < p.toneCount; ++k)
                c.tones.addTone(p.toneHz[k], p.toneLevel[k]);
        }
        fLearnt = true;
        fQuietSamples = fLearnSamples;
        fSincePublish = 0;
    }

    // RT. What the channels hold now, into fOwn's layer in use (a hum learnt at another mains starts a new profile)
    void save(uint32_t numChannels)
    {
        if (fOwnMains != fMains || fActive >= fOwn->count)
        {
            fOwn->count = 0;
            fActive = 0;
        }
        Profile& layer = fOwn->layers[fActive];
        for (int ch = 0; ch < 2; ++ch)
        {
            ChannelProfile& p = layer.channels[ch];
            const Channel& c = fChannels[ch];
            p.valid = (ch == 0 || static_cast<uint32_t>(ch) < numChannels) && c.hum.learnt()
                && (ch == 0 || layer.channels[0].valid);
            if (!p.valid)
                continue;
            p.hz = c.hum.saveTemplate(p.table);
            c.bursts.saveProfile(p.bursts);
            p.toneCount = c.tones.toneCount();
            for (int k = 0; k < p.toneCount; ++k)
            {
                p.toneHz[k] = c.tones.toneFrequency(k);
                p.toneLevel[k] = c.tones.toneLevel(k);
            }
        }
        fOwn->count = std::max(fOwn->count, fActive + 1);
        fOwnMains = fMains;
    }

    // RT (or before the block runs). Hands fOwn to learnt() through a triple buffer: written into the back buffer,
    // then swapped with the shared one, which learnt() swaps with its front one
    void publish()
    {
        fBuffers[fBack].copyFrom(*fOwn);
        fFrontMains[fBack] = fOwnMains;
        fBack = fShared.exchange(fBack | kDirty, std::memory_order_acq_rel) & kIndex;
    }

    // ---- Which layer of a stacked profile: the input's last kMatchPeriods mains periods are averaged (by a phase of
    // our own, at the canceller's period, so a template that doesn't fit can't pull it), which leaves the hum and
    // little else while nothing plays. Each layer's template is slid along that average (every shift, as the phase a
    // layer was saved at is arbitrary), and scored by how much less is left once it's taken away there, as the
    // canceller takes it, at its own level: 2 <average, template> - |template|^2. The best wins when the same layer
    // wins twice running and either
    //  - most of the input repeats every period, the winner takes away at least half the average, and a quarter of
    //    it more than the layer in use (a pickup with its own hum), or
    //  - taking the layer in use away would leave half again more than came in, and the winner leaves less (a pickup
    //    much quieter than the one in use: its hum may be under the hiss, but the louder one's template mustn't stay).

    static constexpr int kMatchPeriods = 8;
    static constexpr double kMatchPeriodic = 0.5; // how much of the input must repeat every period
    static constexpr double kMatchExplains = 0.5; // how much of the average the winner must take away
    static constexpr double kMatchBetter = 0.25;  // and how much more than the layer in use, of the average
    static constexpr double kMatchWorse = 0.5;    // what the layer in use may add, of the input, before it's wrong
    static constexpr int kMatchStride = 4;        // the coarse search: every 2nd shift, on every 4th sample

    enum class MatchState { Gather, Score };

    // RT. Each layer's channel 0 template over one period at this rate and mains
    void prepareMatch()
    {
        fStackLoaded = fOwn->count > 1;
        if (!fStackLoaded)
            return;
        fMatchSize = std::clamp(static_cast<int>(std::lround(fSampleRate / fMains)), 4, fMatchCap - 3);
        for (int l = 0; l < fOwn->count; ++l)
        {
            const float* points = fOwn->layers[l].channels[0].table;
            float* table = &fLayerTables[static_cast<size_t>(l * fMatchCap)];
            double power = 0.0;
            for (int k = 0; k < fMatchSize; ++k)
            {
                // linear between the 1024 points (it only has to rank the layers)
                const double pos = static_cast<double>(k) * HumCanceller::kProfilePoints / fMatchSize;
                const int i = static_cast<int>(pos);
                const float t = static_cast<float>(pos - i);
                const float v = points[i % HumCanceller::kProfilePoints] * (1.0f - t)
                    + points[(i + 1) % HumCanceller::kProfilePoints] * t;
                table[k] = v;
                power += double(v) * v;
            }
            fLayerPower[l] = power;
        }
        fCandidate = -1;
        restartMatch();
    }

    void restartMatch()
    {
        std::fill(fMatchSum.begin(), fMatchSum.end(), 0.0f);
        std::fill(fMatchSquares.begin(), fMatchSquares.end(), 0.0f);
        std::fill(fMatchCount.begin(), fMatchCount.end(), 0);
        fMatchPeriodsDone = 0;
        fMatchPhase = 0.0;
        fMatchState = MatchState::Gather;
    }

    // RT, a sample of channel 0's input
    void matchSample(float x)
    {
        if (fMatchState != MatchState::Gather)
            return;
        const int bin = std::min(static_cast<int>(fMatchPhase * fMatchSize), fMatchSize - 1);
        fMatchSum[static_cast<size_t>(bin)] += x;
        fMatchSquares[static_cast<size_t>(bin)] += x * x;
        ++fMatchCount[static_cast<size_t>(bin)];
        fMatchPhase += fMatchAdvance;
        if (fMatchPhase >= 1.0)
        {
            fMatchPhase -= 1.0;
            if (++fMatchPeriodsDone >= kMatchPeriods)
                startScoring();
        }
    }

    void startScoring()
    {
        // the average period (into fMatchSum), and how much of the input it holds
        double periodic = 0.0, total = 0.0;
        for (int b = 0; b < fMatchSize; ++b)
        {
            const int n = fMatchCount[static_cast<size_t>(b)];
            const float mean = n > 0 ? fMatchSum[static_cast<size_t>(b)] / static_cast<float>(n) : 0.0f;
            fMatchSum[static_cast<size_t>(b)] = mean;
            periodic += double(mean) * mean;
            total += n > 0 ? double(fMatchSquares[static_cast<size_t>(b)]) / n : 0.0;
        }
        fMatchPower = periodic;
        fMatchTotal = total;
        fMatchPeriodic = periodic >= kMatchPeriodic * total;
        if (!(total > 1e-16))
        {
            restartMatch(); // nothing there
            return;
        }
        fMatchState = MatchState::Score;
        fMatchLayer = 0;
        fMatchShift = 0;
        fMatchBest = 0;
        fMatchBestScore = -1e300;
    }

    double matchScore(int layer, int shift, int stride) const
    {
        const float* table = &fLayerTables[static_cast<size_t>(layer * fMatchCap)];
        double acc = 0.0;
        int k = shift;
        for (int m = 0; m < fMatchSize; m += stride)
        {
            acc += double(fMatchSum[static_cast<size_t>(m)]) * table[k];
            k += stride;
            if (k >= fMatchSize)
                k -= fMatchSize;
        }
        return acc;
    }

    // RT, after each buffer: some of the scoring (about 100 multiplies a sample)
    void matchStep(uint32_t frames)
    {
        if (fMatchState != MatchState::Score)
            return;
        int budget = std::max(16, static_cast<int>(frames) / 2);
        while (budget-- > 0 && fMatchState == MatchState::Score)
        {
            if (fMatchShift < fMatchSize)
            {
                if (const double sc = matchScore(fMatchLayer, fMatchShift, kMatchStride); sc > fMatchBestScore)
                {
                    fMatchBestScore = sc;
                    fMatchBest = fMatchShift;
                }
                fMatchShift += 2;
                continue;
            }
            // around the best, on every sample: how much of the average this layer explains (at the best gain)
            double best = 0.0;
            for (int j = fMatchBest - kMatchStride; j <= fMatchBest + kMatchStride; ++j)
                best = std::max(best, matchScore(fMatchLayer, (j + fMatchSize) % fMatchSize, 1));
            fLayerScore[fMatchLayer] = 2.0 * best - fLayerPower[fMatchLayer];
            if (++fMatchLayer < fOwn->count)
            {
                fMatchShift = 0;
                fMatchBest = 0;
                fMatchBestScore = -1e300;
                continue;
            }
            decide();
            restartMatch();
        }
    }

    void decide()
    {
        int best = 0;
        for (int l = 1; l < fOwn->count; ++l)
            if (fLayerScore[l] > fLayerScore[best])
                best = l;
        const double gain = fLayerScore[best], current = fLayerScore[fActive];
        const bool ownHum = fMatchPeriodic && gain >= kMatchExplains * fMatchPower
            && gain >= current + kMatchBetter * fMatchPower;
        const bool tooLoud = current < -kMatchWorse * fMatchTotal && gain > current + kMatchWorse * fMatchTotal;
        if (best != fActive && (ownHum || tooLoud))
        {
            if (fCandidate == best)
            {
                fSwitchTo = best;
                fCandidate = -1;
            }
            else
                fCandidate = best;
        }
        else
            fCandidate = -1;
    }

    static constexpr int kIndex = 3, kDirty = 4;

    Channel fChannels[2];
    double fSampleRate = 48000.0;
    float fAmount = 1.0f;
    float fBursts = 1.0f;
    double fAdapt = 0.5;
    double fMains = 60.0;
    bool fHoldMode = false, fLearnPressed = false, fLearnRequest = false, fPendingLoad = false;
    bool fLearnt = false;
    int fQuietSamples = 0, fLearnSamples = 1, fSincePublish = 0, fPublishEvery = 48000;

    std::unique_ptr<Stack> fOwn; // the audio thread's (and configure()'s, before it runs)
    double fOwnMains = 60.0;
    int fActive = 0;    // the layer in use
    int fSwitchTo = -1; // the layer to change to at the next buffer
    bool fStackLoaded = false; // a stacked profile is loaded for this mains: its layers are matched

    std::vector<float> fMatchSum, fMatchSquares, fLayerTables;
    std::vector<int> fMatchCount;
    int fMatchCap = 968, fMatchSize = 800, fMatchPeriodsDone = 0;
    double fMatchPhase = 0.0, fMatchAdvance = 1.0 / 800.0, fMatchPower = 0.0, fMatchTotal = 0.0;
    bool fMatchPeriodic = false;
    MatchState fMatchState = MatchState::Gather;
    int fMatchLayer = 0, fMatchShift = 0, fMatchBest = 0, fCandidate = -1;
    double fMatchBestScore = 0.0;
    double fLayerPower[kHumMaxLayers] = {}, fLayerScore[kHumMaxLayers] = {};

    std::unique_ptr<Stack[]> fBuffers;
    double fFrontMains[3] = { 60.0, 60.0, 60.0 };
    int fBack = 0;
    mutable std::atomic<int> fShared { 1 };
    mutable int fFront = 2;
    mutable std::mutex fReadMutex;
};

} // namespace

const BlockDescriptor kHumEliminatorBlockDescriptor = {
    "humeliminator",
    "Hum Eliminator",
    Category::Dynamics,
    kHumParamCount,
    {
        ParamSpec { "Amount", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Adapt", "s", 0.1f, 3.0f, 0.5f, ParamScale::Log },
        ParamSpec { "Mains", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kMainsNames },
        ParamSpec { "Bursts", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Learning", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kLearningNames },
        ParamSpec { "Learn", "", 0.0f, 1.0f, 0.0f, ParamScale::Momentary },
    },
    [] { return std::unique_ptr<Block>(new HumEliminatorBlock()); },
    -1,
    -1,
    false,
    "Learned",
    100.0f,
    MeterStyle::Percent,
};

HumStack stackHumLearnt(const nlohmann::json& base, const nlohmann::json& add)
{
    HumStack result;
    static_assert((HumCanceller::kProfilePoints & (HumCanceller::kProfilePoints - 1)) == 0, "sameHum() wraps by masking");
    // (off the audio thread: on the heap, they're big)
    auto into = std::make_unique<Stack>();
    auto more = std::make_unique<Stack>();
    double mains = 0.0, moreMains = 0.0;
    if (!stackFromJson(base, *into, mains) || !stackFromJson(add, *more, moreMains))
    {
        result.error = HumStack::Error::Invalid;
        return result;
    }
    if (mains != moreMains)
    {
        result.error = HumStack::Error::Mains;
        return result;
    }
    for (int l = 0; l < more->count; ++l)
    {
        const Profile& layer = more->layers[l];
        // the same pickup's hum again replaces what it had (the newer learning), else it's another layer
        int same = -1;
        for (int k = 0; k < into->count && same < 0; ++k)
            if (sameHum(into->layers[k], layer))
                same = k;
        if (same >= 0)
        {
            into->layers[same] = layer;
            ++result.replaced;
            continue;
        }
        if (into->count >= kHumMaxLayers)
        {
            result.error = HumStack::Error::Full;
            return result;
        }
        into->layers[into->count++] = layer;
        ++result.added;
    }
    result.layers = into->count;
    result.learnt = stackToJson(*into, mains);
    return result;
}

int humLearntLayers(const nlohmann::json& learnt)
{
    auto stack = std::make_unique<Stack>();
    double mains = 0.0;
    return stackFromJson(learnt, *stack, mains) ? stack->count : 0;
}

} // namespace lunarrig
