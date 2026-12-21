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

namespace xythos {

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

nlohmann::json profileToJson(const Profile& profile, double mains)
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
    return { { "version", 1 }, { "mains", mains }, { "channels", std::move(channels) } };
}

// From a saved project, so hostile until checked: anything out of place and nothing is taken
bool profileFromJson(const nlohmann::json& json, Profile& profile, double& mains)
{
    profile = Profile {};
    if (!json.is_object())
        return false;
    const auto number = [](const nlohmann::json& j, const char* key, double& out) {
        if (!j.contains(key) || !j[key].is_number())
            return false;
        out = j[key].get<double>();
        return std::isfinite(out);
    };
    if (!number(json, "mains", mains) || (mains != 50.0 && mains != 60.0))
        return false;
    if (!json.contains("channels") || !json["channels"].is_array() || json["channels"].size() > 2)
        return false;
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

class HumEliminatorBlock : public Block {
public:
    HumEliminatorBlock()
        : fOwn(new Profile)
        , fBuffers(new Profile[3])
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
            if (profileFromJson(config[kLearntKey], *fOwn, mains))
            {
                fOwnMains = mains;
                fPendingLoad = true;
                publish();
            }
            else
                *fOwn = Profile {};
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
            // forget everything, and learn afresh
            fLearnRequest = false;
            fPendingLoad = false;
            for (Channel& channel : fChannels)
            {
                channel.hum.reset();
                channel.tones.reset();
                channel.bursts.reset();
            }
            startOver();
            *fOwn = Profile {};
            publish();
        }
        if (fPendingLoad)
        {
            fPendingLoad = false;
            load();
        }
        const bool hold = fHoldMode && fLearnt;
        for (Channel& channel : fChannels)
        {
            channel.hum.setHold(hold);
            channel.tones.setHold(hold);
            channel.bursts.setHold(hold);
        }

        // each channel has its own hum (a stereo block before this one may have changed it)
        for (uint32_t ch = 0; ch < numChannels && ch < 2; ++ch)
        {
            Channel& c = fChannels[ch];
            float* x = io[ch];
            for (uint32_t i = 0; i < frames; ++i)
            {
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
        // process() wasn't called while bypassed: the hum's phase, and the whines', are out of step
        for (Channel& channel : fChannels)
        {
            channel.hum.resync();
            channel.tones.resync();
        }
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
        const Profile& profile = fBuffers[fFront];
        if (!profile.any())
            return nullptr;
        return profileToJson(profile, fFrontMains[fFront]);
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

    // RT. The channels take what fOwn holds (if it's for this mains), and search for its phase
    void load()
    {
        if (!fOwn->any() || fOwnMains != fMains)
            return;
        for (int ch = 0; ch < 2; ++ch)
        {
            // a second channel the project didn't keep starts from the first's
            const ChannelProfile& p = fOwn->channels[ch].valid ? fOwn->channels[ch] : fOwn->channels[0];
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

    // RT. What the channels hold now, into fOwn
    void save(uint32_t numChannels)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            ChannelProfile& p = fOwn->channels[ch];
            const Channel& c = fChannels[ch];
            p.valid = (ch == 0 || static_cast<uint32_t>(ch) < numChannels) && c.hum.learnt()
                && (ch == 0 || fOwn->channels[0].valid);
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
        fOwnMains = fMains;
    }

    // RT (or before the block runs). Hands fOwn to learnt() through a triple buffer: written into the back buffer,
    // then swapped with the shared one, which learnt() swaps with its front one
    void publish()
    {
        fBuffers[fBack] = *fOwn;
        fFrontMains[fBack] = fOwnMains;
        fBack = fShared.exchange(fBack | kDirty, std::memory_order_acq_rel) & kIndex;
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

    std::unique_ptr<Profile> fOwn; // the audio thread's (and configure()'s, before it runs)
    double fOwnMains = 60.0;
    std::unique_ptr<Profile[]> fBuffers;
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

} // namespace xythos
