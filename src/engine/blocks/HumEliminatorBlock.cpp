// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/HumEliminatorBlock.hpp"

#include "engine/dsp/HissReducer.hpp"
#include "engine/dsp/HumField.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace lunarrig {

namespace {

constexpr const char* kMainsNames[] = { "60 Hz", "50 Hz" };
constexpr const char* kLearningNames[] = { "Auto", "Hold" };

// What a channel has learnt, independent of the sample rate: what a saved project keeps
struct ChannelProfile {
    bool valid = false;
    HumField::Shapes hum;
    HissReducer::Noise hiss;
};

struct Profile {
    ChannelProfile channels[2];
    bool any() const { return channels[0].valid || channels[1].valid; }
    // a second channel that wasn't kept starts from the first's
    const ChannelProfile& channel(int ch) const { return channels[ch].valid ? channels[ch] : channels[0]; }
};

// A stacked profile (owner, 2026-12-21: "stack trainings into a single profile"): one layer per hum of its own (another
// room's, another guitar's), each a whole Profile. The block takes one layer at a time, the one that matches the hum
// it hears (HumField does that).
struct Stack {
    Profile layers[kHumMaxLayers];
    int count = 0;
    bool any() const { return count > 0 && layers[0].any(); }
    // only the layers in use, so publishing a single hum copies one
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

// Numbers as 16-bit parts of the largest, little-endian
std::string packed(const std::vector<float>& values, float& peak)
{
    peak = 0.0f;
    for (const float v : values)
        peak = std::max(peak, std::abs(v));
    std::vector<uint8_t> bytes;
    bytes.reserve(values.size() * 2);
    for (const float v : values)
    {
        const int n = peak > 0.0f ? static_cast<int>(std::lround(v / peak * 32767.0f)) : 0;
        const uint16_t u = static_cast<uint16_t>(static_cast<int16_t>(std::clamp(n, -32767, 32767)));
        bytes.push_back(static_cast<uint8_t>(u & 255));
        bytes.push_back(static_cast<uint8_t>(u >> 8));
    }
    return toBase64(bytes.data(), bytes.size());
}

bool unpacked(const std::string& text, double peak, std::vector<float>& values)
{
    std::vector<uint8_t> bytes(values.size() * 2);
    if (!fromBase64(text, bytes.data(), bytes.size()))
        return false;
    for (size_t k = 0; k < values.size(); ++k)
    {
        const auto v = static_cast<int16_t>(static_cast<uint16_t>(bytes[2 * k] | bytes[2 * k + 1] << 8));
        values[k] = static_cast<float>(peak * v / 32767.0);
    }
    return true;
}

// Version 2 (2026-12-24), a channel: "hz" (the mains'), "harmonics" (how many are kept), "whines" (their Hz), "shapes",
// each { "spread", "peak", "data": the harmonics' real parts, their imaginary ones, the whines' the same way, packed()
// }, and "hiss", the HissReducer's sums for each band. HumField::Shapes says what they are.
nlohmann::json channelsToJson(const Profile& profile)
{
    constexpr int kH = HumField::kMaxHarmonics, kT = HumField::kMaxTones;
    nlohmann::json channels = nlohmann::json::array();
    for (const ChannelProfile& c : profile.channels)
    {
        if (!c.valid)
            break; // a second channel only after the first
        const HumField::Shapes& s = c.hum;
        int harmonics = 1;
        for (int k = 0; k < s.count; ++k)
            for (int h = 0; h < kH; ++h)
                if (s.shape[k][h] != 0.0f || s.shape[k][kH + h] != 0.0f)
                    harmonics = std::max(harmonics, h + 1);
        nlohmann::json whines = nlohmann::json::array(), shapes = nlohmann::json::array(), hiss = nlohmann::json::array();
        for (int t = 0; t < s.tones; ++t)
            whines.push_back(s.toneHz[t]);
        for (int k = 0; k < s.count; ++k)
        {
            std::vector<float> values;
            for (const int part : { 0, kH })
                values.insert(values.end(), s.shape[k] + part, s.shape[k] + part + harmonics);
            for (const int part : { 2 * kH, 2 * kH + kT })
                values.insert(values.end(), s.shape[k] + part, s.shape[k] + part + s.tones);
            float peak = 0.0f;
            std::string data = packed(values, peak);
            shapes.push_back({ { "spread", s.spread[k] }, { "peak", peak }, { "data", std::move(data) } });
        }
        for (int b = 0; b < HissReducer::kBands; ++b)
            hiss.push_back(std::vector<double>(std::begin(c.hiss.sums[b]), std::end(c.hiss.sums[b])));
        channels.push_back({ { "hz", s.hz }, { "harmonics", harmonics }, { "whines", std::move(whines) },
                             { "shapes", std::move(shapes) }, { "hiss", std::move(hiss) } });
    }
    return channels;
}

// A stacked profile's first layer is where a single one's hum is ("channels"); the others follow under "stack", each
// { "channels": [...] }
nlohmann::json stackToJson(const Stack& stack, double mains)
{
    nlohmann::json json = { { "version", 2 }, { "mains", mains }, { "channels", channelsToJson(stack.layers[0]) } };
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

// Version 1 (until 2026-12-24) kept one waveform of the hum, a mains cycle of kOldPoints samples: the only shape it
// has. (Its "bursts", the noise at each point of the cycle, are learnt anew as the hiss.)
constexpr int kOldPoints = 1024, kOldTones = 16;

bool oldChannelFromJson(const nlohmann::json& j, HumField::Shapes& s)
{
    constexpr int kH = HumField::kMaxHarmonics, kT = HumField::kMaxTones;
    double peak = 0.0;
    if (!jsonNumber(j, "peak", peak) || peak < 0.0 || peak > 10.0 || !j.contains("template") || !j["template"].is_string())
        return false;
    std::vector<float> table(kOldPoints);
    if (!unpacked(j["template"].get<std::string>(), peak, table))
        return false;
    double sum = 0.0;
    for (int h = 1; h <= kH; ++h)
    {
        double re = 0.0, im = 0.0;
        for (int k = 0; k < kOldPoints; ++k)
        {
            const double angle = 2.0 * M_PI * ((h * k) % kOldPoints) / kOldPoints;
            re += table[static_cast<size_t>(k)] * std::cos(angle) / kOldPoints;
            im -= table[static_cast<size_t>(k)] * std::sin(angle) / kOldPoints;
        }
        s.shape[0][h - 1] = static_cast<float>(re);
        s.shape[0][kH + h - 1] = static_cast<float>(im);
        sum += re * re + im * im;
    }
    s.spread[0] = static_cast<float>(sum);
    s.count = sum > 0.0 ? 1 : 0;
    const float size = static_cast<float>(std::sqrt(sum));
    for (int h = 0; h < 2 * kH && size > 0.0f; ++h)
        s.shape[0][h] /= size;
    if (j.contains("tones"))
    {
        if (!j["tones"].is_array() || j["tones"].size() > kOldTones)
            return false;
        for (const nlohmann::json& t : j["tones"])
        {
            if (!t.is_array() || t.size() != 2 || !t[0].is_number() || !t[1].is_number())
                return false;
            const double hz = t[0].get<double>(), level = t[1].get<double>();
            if (!std::isfinite(hz) || !std::isfinite(level) || hz < 50.0 || hz > 24000.0 || s.tones >= kT)
                return false;
            s.toneHz[s.tones] = hz;
            s.shape[0][2 * kH + s.tones++] = size > 0.0f ? static_cast<float>(0.5 * level / size) : 0.0f;
        }
    }
    return true;
}

bool channelFromJson(const nlohmann::json& j, ChannelProfile& c)
{
    constexpr int kH = HumField::kMaxHarmonics, kT = HumField::kMaxTones;
    HumField::Shapes& s = c.hum;
    double harmonics = 0.0;
    if (!jsonNumber(j, "harmonics", harmonics) || harmonics < 1.0 || harmonics > kH)
        return false;
    const int used = static_cast<int>(harmonics);
    if (!j.contains("whines") || !j["whines"].is_array() || j["whines"].size() > static_cast<size_t>(kT)
        || !j.contains("shapes") || !j["shapes"].is_array() || j["shapes"].size() > static_cast<size_t>(HumField::kMaxShapes))
        return false;
    for (const nlohmann::json& t : j["whines"])
    {
        const double hz = t.is_number() ? t.get<double>() : 0.0;
        if (!(hz >= 50.0 && hz <= 24000.0))
            return false;
        s.toneHz[s.tones++] = hz;
    }
    for (const nlohmann::json& shape : j["shapes"])
    {
        double spread = 0.0, peak = 0.0;
        if (!shape.is_object() || !jsonNumber(shape, "spread", spread) || spread < 0.0 || spread > 1.0
            || !jsonNumber(shape, "peak", peak) || peak < 0.0 || peak > 1000.0 || !shape.contains("data")
            || !shape["data"].is_string())
            return false;
        std::vector<float> values(static_cast<size_t>(2 * (used + s.tones)));
        if (!unpacked(shape["data"].get<std::string>(), peak, values))
            return false;
        const float* v = values.data();
        for (const int part : { 0, kH })
        {
            std::copy(v, v + used, s.shape[s.count] + part);
            v += used;
        }
        for (const int part : { 2 * kH, 2 * kH + kT })
        {
            std::copy(v, v + s.tones, s.shape[s.count] + part);
            v += s.tones;
        }
        s.spread[s.count++] = static_cast<float>(spread);
    }
    if (j.contains("hiss"))
    {
        const nlohmann::json& hiss = j["hiss"];
        if (!hiss.is_array() || hiss.size() != HissReducer::kBands)
            return false;
        for (int b = 0; b < HissReducer::kBands; ++b)
        {
            const nlohmann::json& band = hiss[static_cast<size_t>(b)];
            if (!band.is_array() || band.size() != HissReducer::kSums)
                return false;
            for (size_t i = 0; i < HissReducer::kSums; ++i)
            {
                const double v = band[i].is_number() ? band[i].get<double>() : -1.0;
                if (!(v >= 0.0 && v <= 1e12))
                    return false;
                c.hiss.sums[b][i] = v;
            }
        }
    }
    return true;
}

// One layer's channels (hostile until checked)
bool channelsFromJson(const nlohmann::json& json, double mains, bool old, Profile& profile)
{
    profile = Profile {};
    if (!json.is_object() || !json.contains("channels") || !json["channels"].is_array() || json["channels"].size() > 2)
        return false;
    int ch = 0;
    for (const nlohmann::json& j : json["channels"])
    {
        if (!j.is_object())
            return false;
        ChannelProfile& c = profile.channels[ch++];
        if (!jsonNumber(j, "hz", c.hum.hz) || std::abs(c.hum.hz - mains) > 1.0)
            return false;
        if (!(old ? oldChannelFromJson(j, c.hum) : channelFromJson(j, c)))
            return false;
        c.hum.tidy();
        c.valid = c.hum.any();
    }
    return profile.channels[0].valid;
}

// From a saved project or profile, so hostile until checked: anything out of place and nothing is taken
bool stackFromJson(const nlohmann::json& json, Stack& stack, double& mains)
{
    stack.count = 0;
    if (!json.is_object())
        return false;
    double version = 0.0;
    if (!jsonNumber(json, "mains", mains) || (mains != 50.0 && mains != 60.0) || !jsonNumber(json, "version", version)
        || (version != 1.0 && version != 2.0))
        return false;
    const bool old = version == 1.0;
    if (!channelsFromJson(json, mains, old, stack.layers[0]))
        return false;
    int count = 1;
    if (json.contains("stack"))
    {
        const nlohmann::json& more = json["stack"];
        if (!more.is_array() || more.size() > static_cast<size_t>(kHumMaxLayers - 1))
            return false;
        for (const nlohmann::json& layer : more)
            if (!channelsFromJson(layer, mains, old, stack.layers[count++]))
                return false;
    }
    stack.count = count;
    return true;
}

double alike(const Profile& a, const Profile& b)
{
    const HumField::Shapes& x = a.channels[0].hum;
    const HumField::Shapes& y = b.channels[0].hum;
    return 0.5 * (x.likeness(y) + y.likeness(x));
}

void join(Profile& into, const Profile& other)
{
    for (int ch = 0; ch < 2; ++ch)
    {
        if (!other.channels[ch].valid)
            continue;
        ChannelProfile& c = into.channels[ch];
        if (!c.valid)
            c = into.channels[0];
        c.hum.join(other.channels[ch].hum);
        const HissReducer::Noise& more = other.channels[ch].hiss;
        if (!c.hiss.any())
            c.hiss = more;
        else if (more.any())
            for (int b = 0; b < HissReducer::kBands; ++b)
                for (int i = 0; i < HissReducer::kSums; ++i)
                    c.hiss.sums[b][i] = 0.5 * (c.hiss.sums[b][i] + more.sums[b][i]);
    }
}

class HumEliminatorBlock : public Block {
public:
    HumEliminatorBlock()
        : fOwn(new Stack)
        , fBuffers(new Stack[3])
        , fDefaults(new Default[3])
    {
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        for (Channel& channel : fChannels)
        {
            channel.hum.setMains(fMains);
            channel.hum.prepare(sampleRate);
            channel.hiss.prepare(sampleRate);
            channel.frames = channel.layer = 0;
            apply(channel);
        }
        fSampleRate = sampleRate;
        fPublishEvery = static_cast<int>(sampleRate);
        fStackLoaded = false;
        // what it had learnt survives a new sample rate (the plugin activated again)
        startOver();
        fPendingLoad = fOwn->any();
    }

    bool configure(const nlohmann::json& config) override
    {
        fKeep = config.is_object() && config.contains(kProfileSessionKey);
        // a saved project's hum: taken at the first process(), once the host has set Mains
        if (config.is_object() && config.contains(kLearntKey))
        {
            double mains = 60.0;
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
        case kHumParamMains:
        {
            const double mains = value >= 0.5f ? 50.0 : 60.0;
            if (mains != fMains)
            {
                // the channels forget the hum (HumField::setMains()): take the saved one again if it was for this
                // mains, else learn afresh
                fMains = mains;
                for (Channel& channel : fChannels)
                {
                    channel.hum.setMains(mains);
                    channel.hiss.reset();
                    channel.frames = 0;
                }
                startOver();
                fStackLoaded = false;
                fPendingLoad = fOwn->any();
                fInUse = 0;
                if (fRan)
                    fWantsDefault = false; // changed by hand: the default isn't for this mains
            }
            return;
        }
        case kHumParamHiss:
            fHiss = std::clamp(value / 100.0f, 0.0f, 1.0f);
            break;
        case kHumParamLearning:
        {
            const bool hold = value >= 0.5f;
            if (fHoldMode && !hold)
                fInUse = 0; // Auto, by hand: it learns on from the default
            fHoldMode = hold;
            return;
        }
        case kHumParamLearn:
        {
            const bool pressed = value >= 0.5f;
            if (pressed && !fLearnPressed)
            {
                // by hand, so it's kept: switched off and on it doesn't go back to the default
                fLearnRequest = fKeep = true;
                fWantsDefault = fLoadDefault = false;
            }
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
        takeDefault();
        fRan = true;
        if (fLearnRequest)
        {
            // forget everything (every layer of a stacked profile too), and learn afresh
            fLearnRequest = false;
            fPendingLoad = false;
            forget();
            fOwn->count = 0;
            fOwn->layers[0].channels[0].valid = fOwn->layers[0].channels[1].valid = false;
            fStackLoaded = false;
            fInUse = 0;
            publish();
        }
        if (fPendingLoad)
        {
            fPendingLoad = false;
            load();
        }
        // (the default can come a moment after the pedal is switched on, or be set while it's learning)
        if (fLoadDefault || (fWantsDefault && !fLearnt && defaultProfile().id != 0))
            loadDefault();
        // a stacked profile is kept as it is, and so is the default; Learn starts over from one
        const bool hold = (fHoldMode || fStackLoaded || fInUse != 0) && fLearnt;

        // each channel has its own hum (a stereo block before this one may have changed it)
        for (uint32_t ch = 0; ch < numChannels && ch < 2; ++ch)
        {
            Channel& c = fChannels[ch];
            c.hum.setHold(hold);
            float* x = io[ch];
            for (uint32_t i = 0; i < frames; ++i)
            {
                const float y = c.hum.process(x[i]);
                if (c.hum.frames() != c.frames)
                {
                    c.frames = c.hum.frames();
                    cycle(c, static_cast<int>(ch), hold);
                }
                x[i] = c.hiss.process(y);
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
        // Switched on: it takes the default profile (owner, 2026-12-24: "we are not going to relearn every time we turn
        // the pedal on. It just loads that profile right away and engages"), but keeps what was learned with Learn, or
        // a profile picked by hand, since the plugin was opened. Without a default (owner, 2026-12-21) it learns from
        // a clean slate, every time; Hold (a loaded profile) keeps what it has.
        takeDefault();
        if (defaultProfile().id != 0)
            fLoadDefault = !fLearnRequest && !(fKeep && (fLearnt || fPendingLoad)); // (Learn pressed while off: it learns)
        else if (!fLearnRequest)
        {
            fWantsDefault = true;
            fLearnRequest = !fHoldMode;
        }
        // process() wasn't called while bypassed: the hum's phase, and the whines', are out of step
        for (Channel& channel : fChannels)
            channel.hum.resync();
    }

    void reset() override
    {
        forget();
        fStackLoaded = false;
        fPendingLoad = fOwn->any();
    }

    void setDefaultLearnt(const nlohmann::json& learnt, int id) override
    {
        const std::lock_guard<std::mutex> lock(fDefaultMutex);
        Default& next = fDefaults[fDefaultBack];
        next.id = id > 0 && stackFromJson(learnt, next.stack, next.mains) ? id : 0;
        if (fDefaultGiven >= 0 && next.id != fDefaultGiven)
            ++fDefaultChanges;
        fDefaultGiven = next.id;
        next.change = fDefaultChanges;
        fDefaultBack = fDefaultShared.exchange(fDefaultBack | kDirty, std::memory_order_acq_rel) & kIndex;
    }

    int defaultInUse() const override { return fInUse; }

    // How far along the learning is (100 once learnt)
    float meter() const override
    {
        return fLearnt ? 100.0f : static_cast<float>(100.0 * std::min(fQuietSeconds / kHumLearnSeconds, 1.0));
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
        HumField hum;
        HissReducer hiss;
        int frames = 0; // the last of the hum's that was gone over
        int layer = 0;  // the one whose hiss it uses
    };

    // The default profile (setDefaultLearnt()), taken whenever the pedal is switched on
    struct Default {
        Stack stack;
        double mains = 60.0;
        int id = 0;     // 0: there's none
        int change = 0; // counts the times it became another profile
    };

    const Default& defaultProfile() const { return fDefaults[fDefaultFront]; }

    // RT. The newest default, if there's a new one. Another profile set as the default is what the pedal takes next,
    // whatever was picked or learned before.
    void takeDefault()
    {
        if (!(fDefaultShared.load(std::memory_order_acquire) & kDirty))
            return;
        const int change = defaultProfile().change;
        fDefaultFront = fDefaultShared.exchange(fDefaultFront, std::memory_order_acq_rel) & kIndex;
        if (defaultProfile().change != change)
            fKeep = false;
    }

    // RT. The default profile in place of what the block has, and held; its mains goes before the Mains control (the
    // UI and the plugin set that to it)
    void loadDefault()
    {
        fLoadDefault = fWantsDefault = false;
        const Default& from = defaultProfile();
        if (from.id == 0)
            return;
        fMains = from.mains;
        for (Channel& channel : fChannels)
            channel.hum.setMains(fMains);
        forget();
        fOwn->copyFrom(from.stack);
        fOwnMains = from.mains;
        load();
        publish();
        fKeep = false;
        fInUse = from.id;
    }

    void apply(Channel& channel) const
    {
        channel.hum.setAmount(fAmount);
        channel.hiss.setAmount(fHiss);
    }

    void startOver()
    {
        fLearnt = false;
        fQuietSeconds = 0.0;
        fSincePublish = 0;
    }

    void forget()
    {
        for (Channel& channel : fChannels)
        {
            channel.hum.reset();
            channel.hiss.reset();
            channel.frames = channel.layer = 0;
        }
        startOver();
    }

    // RT, once a mains cycle, when the hum's level is known afresh
    void cycle(Channel& c, int ch, bool hold)
    {
        if (fStackLoaded && c.hum.layer() != c.layer && c.hum.layer() < fOwn->count)
        {
            c.layer = c.hum.layer();
            c.hiss.setNoise(fOwn->layers[c.layer].channel(ch).hiss);
        }
        const bool known = c.hum.locked() && c.hum.shapes() > 0;
        float hum[HissReducer::kBands], whines[HissReducer::kBands];
        for (int b = 0; b < HissReducer::kBands; ++b)
            c.hum.powerIn(HissReducer::kFrom[b], HissReducer::kTo[b], hum[b], whines[b]);
        // (held, it still learns the hiss if the profile is from before there was any)
        const bool learn = !hold || !fOwn->any() || !fOwn->layers[c.layer].channel(ch).hiss.any();
        c.hiss.frame(hum, whines, c.hum.period(), c.hum.quiet(), learn ? kHissMemory * fMains : 0.0, known);
        if (ch == 0 && !fLearnt && c.hum.quiet() >= 0.99f)
        {
            fQuietSeconds += c.hum.period() / fSampleRate;
            if (fQuietSeconds >= kHumLearnSeconds)
            {
                fLearnt = true;
                fSincePublish = fPublishEvery; // save it now
            }
        }
    }

    // RT. The channels take what fOwn holds (if it's for this mains), and search for its phase
    void load()
    {
        fStackLoaded = false;
        if (!fOwn->any() || fOwnMains != fMains)
            return;
        for (int ch = 0; ch < 2; ++ch)
        {
            const HumField::Shapes* layers[kHumMaxLayers];
            for (int l = 0; l < fOwn->count; ++l)
                layers[l] = &fOwn->layers[l].channel(ch).hum;
            Channel& c = fChannels[ch];
            c.hum.load(layers, fOwn->count);
            c.hiss.setNoise(fOwn->layers[0].channel(ch).hiss);
            c.frames = c.layer = 0;
        }
        fStackLoaded = fOwn->count > 1;
        fLearnt = true;
        fQuietSeconds = kHumLearnSeconds;
        fSincePublish = 0;
    }

    // RT. What the channels hold now, into fOwn (never a stacked profile, which is kept as it is)
    void save(uint32_t numChannels)
    {
        Profile& own = fOwn->layers[0];
        for (int ch = 0; ch < 2; ++ch)
        {
            ChannelProfile& p = own.channels[ch];
            const Channel& c = fChannels[ch];
            p.valid = (ch == 0 || static_cast<uint32_t>(ch) < numChannels) && c.hum.shapes() > 0
                && (ch == 0 || own.channels[0].valid);
            if (!p.valid)
                continue;
            c.hum.save(p.hum);
            p.hiss = c.hiss.noise();
        }
        fOwn->count = own.any() ? 1 : 0;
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

    static constexpr int kIndex = 3, kDirty = 4;
    static constexpr double kHissMemory = 60.0; // s of quiet

    Channel fChannels[2];
    double fSampleRate = 48000.0;
    float fAmount = 1.0f;
    float fHiss = 1.0f;
    double fMains = 60.0;
    bool fHoldMode = false, fLearnPressed = false, fLearnRequest = false, fPendingLoad = false;
    bool fLearnt = false;
    double fQuietSeconds = 0.0; // heard so far, until it counts as learnt
    int fSincePublish = 0, fPublishEvery = 48000;

    std::unique_ptr<Stack> fOwn; // the audio thread's (and configure()'s, before it runs)
    double fOwnMains = 60.0;
    bool fStackLoaded = false; // a stacked profile is loaded for this mains: its layers are matched

    std::unique_ptr<Stack[]> fBuffers;
    double fFrontMains[3] = { 60.0, 60.0, 60.0 };
    int fBack = 0;
    mutable std::atomic<int> fShared { 1 };
    mutable int fFront = 2;
    mutable std::mutex fReadMutex;

    // The default profile, handed to the audio thread the way learnt() is handed back: through a triple buffer
    std::unique_ptr<Default[]> fDefaults;
    int fDefaultBack = 0;
    std::atomic<int> fDefaultShared { 1 };
    int fDefaultFront = 2; // the audio thread's
    std::mutex fDefaultMutex;
    int fDefaultGiven = -1, fDefaultChanges = 0; // under the mutex: the last one's id, -1 before the first
    int fInUse = 0;             // the id of the default it took and holds
    bool fKeep = false;         // what it has was learned or picked by hand: switched on, it keeps it
    bool fLoadDefault = false;  // at the next process()
    bool fWantsDefault = true;  // it's learning only because there was no default yet
    bool fRan = false;
};

} // namespace

const BlockDescriptor kHumEliminatorBlockDescriptor = {
    "humeliminator",
    "Hum Eliminator",
    Category::Dynamics,
    kHumParamCount,
    {
        ParamSpec { "Amount", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Adapt", "s", 0.1f, 3.0f, 0.5f, ParamScale::Log, nullptr, true },
        ParamSpec { "Mains", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kMainsNames },
        ParamSpec { "Hiss", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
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
        // one much like it takes it in, else it's another layer
        int like = -1;
        double best = kHumSameLayer;
        for (int k = 0; k < into->count; ++k)
            if (const double a = alike(into->layers[k], layer); a >= best)
            {
                like = k;
                best = a;
            }
        if (like >= 0)
        {
            join(into->layers[like], layer);
            ++result.joined;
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
