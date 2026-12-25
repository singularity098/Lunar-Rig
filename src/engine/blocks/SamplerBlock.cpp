// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/SamplerBlock.hpp"

#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/tuner/PitchDetector.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"

#include "state/SampleDecoder.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>

namespace lunarrig {

namespace {

constexpr const char* kOctaveNames[] = { "-2", "-1", "0", "+1" };
constexpr const char* kHoldNames[] = { "One Shot", "Held" };
constexpr const char* kOverlapNames[] = { "Stack", "Single" };

// A float file can hold anything; past +60 dB the file is taken as damaged (as the IR block does)
constexpr float kMaxPeak = 1000.0f;
// up to this many notes sounding at once (a new one fades out the oldest), and slots for those fading out
constexpr int kSounding = 4;
constexpr int kVoices = 6;
// the furthest a sample is played from its own pitch: a ratio of 1/8 to 4
constexpr double kMinRatio = 0.125, kMaxRatio = 4.0;
// the sample's peak once loaded, and its level in the block: a little over a DI guitar's, with room for chords
constexpr float kPeak = 0.9f;
constexpr float kLevel = 0.5f;
// the grains' length, about this many seconds (a whole number of the note's periods)
constexpr double kGrain = 0.035;
// Overlap Single: how quickly a new note fades out the last one, in seconds
constexpr double kCutFade = 0.01;

// The sample at a position: cubic Hermite between the samples around it
float readAt(const std::vector<float>& pcm, double pos)
{
    const auto i = static_cast<int64_t>(pos);
    const auto t = static_cast<float>(pos - static_cast<double>(i));
    const auto n = static_cast<int64_t>(pcm.size());
    auto at = [&](int64_t k) { return k < 0 || k >= n ? 0.0f : pcm[static_cast<size_t>(k)]; };
    const float y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

class SamplerBlock : public TrackedSynth {
public:
    bool configure(const nlohmann::json& config) override
    {
        const std::string path = config.is_object() ? config.value("path", std::string()) : std::string();
        // no sample yet (just added) or one that can't be read: the block is silent, not broken
        fSample = path.empty() ? nullptr : loadSamplerSample(path);
        // just picked in the UI: play it once (a stamp from a few seconds ago at most, or a little ahead on a skewed
        // clock)
        fAuditionPending = false;
        if (fSample && config.is_object())
            if (const auto it = config.find(kSamplerAuditionKey); it != config.end() && it->is_number_integer())
            {
                const long long age = samplerAuditionStamp() - it->get<long long>();
                fAuditionPending = age >= -1000 && age <= kSamplerAuditionWindowMs;
            }
        return TrackedSynth::configure(config);
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        TrackedSynth::process(io, numChannels, frames);
        const SamplerSample* sample = fSample.get();
        if (fAuditionPending && sample != nullptr && sample->pcm.size() >= 4)
        {
            fAuditionPending = false;
            fAuditionOn = true;
            fAuditionPos = 0.0;
        }
        if (!fAuditionOn)
            return;
        if (sample == nullptr)
        {
            fAuditionOn = false;
            return;
        }
        // at its own pitch and speed, cut by Length, faded over its last 5 ms (30 ms when Length cuts it)
        const double advance = sample->sampleRate / fSampleRate;
        const double end = static_cast<double>(sample->pcm.size() - 1) * fLength;
        const double fadeFrom = end - std::min(0.5 * end, (fLength < 1.0f ? 0.03 : 0.005) * fSampleRate * advance);
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (fAuditionPos >= end)
            {
                fAuditionOn = false;
                break;
            }
            float y = readAt(sample->pcm, fAuditionPos) * kLevel;
            if (fAuditionPos > fadeFrom && end > fadeFrom)
                y *= static_cast<float>((end - fAuditionPos) / (end - fadeFrom));
            for (uint32_t c = 0; c < numChannels; ++c)
                io[c][i] += y;
            fAuditionPos += advance;
        }
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSamplerParamLength:     fLength = std::clamp(value / 100.0f, 0.05f, 1.0f); break;
        case kSamplerParamTone:       fToneValue = value; updateTone(); break;
        case kSamplerParamTune:       fTune = std::exp2(std::clamp(value, -24.0f, 24.0f) / 12.0); break;
        case kSamplerParamOctave:     setOctave(value); break;
        case kSamplerParamMix:        setMix(value); break;
        case kSamplerParamHold:       fHeld = value >= 0.5f; break;
        case kSamplerParamOverlap:    fSingle = value >= 0.5f; break;
        case kSamplerParamPickFilter: setPickFilter(value); break;
        case kSamplerParamTrack:      setTrack(value); break;
        }
    }

protected:
    void shareWith(TrackedSynth& voice) const override { static_cast<SamplerBlock&>(voice).fSample = fSample; }

    bool singleSound() const override { return fSingle; }

    void stopSounds() override { cutAll(); }

    // (a one-shot plays on after its note's Release)
    bool ringing() const override
    {
        for (const Voice& voice : fVoices)
            if (voice.active)
                return true;
        return false;
    }

    void prepareVoice() override { updateTone(); }

    void resetVoice() override
    {
        for (Voice& voice : fVoices)
            voice.active = false;
        fTone.reset();
        fWasOn = false;
    }

    void render(const Note& note, float& left, float& right) override
    {
        if (note.onset)
            trigger(note);
        else if (fHeld && fWasOn && !note.on)
            for (Voice& voice : fVoices)
                if (voice.active)
                    voice.fadeStep = std::max(voice.fadeStep, static_cast<float>(1.0 / (0.06 * fSampleRate)));
        fWasOn = note.on;
        float sum = 0.0f;
        for (Voice& voice : fVoices)
            if (voice.active)
                sum += renderVoice(voice, note);
        if (fToneMode != 0)
        {
            const Svf::Out out = fTone.process(sum);
            sum = fToneMode < 0 ? out.low : out.high;
        }
        left = right = sum;
    }

private:
    struct Voice {
        bool active = false;
        double pos = 0.0;      // where it is in the sample, in its frames
        double step = 1.0;     // how fast the grains read it (the note's pitch)
        double advance = 1.0;  // how fast pos moves: the sample's own speed, so its length never changes
        bool grains = false;   // at another pitch than the sample's: two grains around pos, read at step
        double grainLength = 1.0; // in output samples
        std::array<double, 2> grainPhase {};
        std::array<double, 2> grainShift {}; // where each reads, from pos, so that it joins the other one in phase
        double period = 0.0;   // the sample's own, in its frames; 0 when it has no pitch
        double end = 0.0, fadeFrom = 0.0; // where it stops (Length), and where the fade to it starts
        float velocity = 0.0f;
        float time = 0.0f;     // seconds since it started
        float fade = 1.0f, fadeStep = 0.0f;
    };

    void cutAll()
    {
        const auto step = static_cast<float>(1.0 / (kCutFade * fSampleRate));
        for (Voice& v : fVoices)
            if (v.active)
                v.fadeStep = std::max(v.fadeStep, step);
    }

    void trigger(const Note& note)
    {
        const SamplerSample* sample = fSample.get();
        if (sample == nullptr || sample->pcm.size() < 4 || !(note.target > 0.0))
            return;
        if (fSingle)
            cutAll();
        int sounding = 0;
        Voice* oldest = nullptr;
        for (Voice& v : fVoices)
            if (v.active && v.fadeStep == 0.0f)
            {
                ++sounding;
                if (!oldest || v.time > oldest->time)
                    oldest = &v;
            }
        if (sounding >= kSounding && oldest)
            oldest->fadeStep = static_cast<float>(1.0 / (0.005 * fSampleRate));
        Voice* voice = nullptr;
        for (Voice& v : fVoices)
            if (!v.active)
            {
                voice = &v;
                break;
            }
        if (!voice)
        {
            voice = &fVoices[0];
            for (Voice& v : fVoices)
                if (v.fade < voice->fade)
                    voice = &v;
        }

        const double own = (sample->hz > 0.0 ? sample->hz : kSamplerDefaultHz) * fTune;
        const double ratio = std::clamp(note.target / own, kMinRatio, kMaxRatio);
        voice->active = true;
        voice->pos = 0.0;
        voice->advance = sample->sampleRate / fSampleRate;
        voice->step = ratio * voice->advance;
        voice->grains = std::abs(ratio - 1.0) > 1e-4;
        if (voice->grains)
        {
            // a whole number of the note's periods, so the grains overlap in step with it
            const double hz = ratio * own;
            const double periods = std::max(1.0, std::round(kGrain * hz));
            voice->grainLength = std::max(8.0, periods * fSampleRate / hz);
            // the second grain is at its middle (full weight, reading pos) at the start, so the attack is whole
            voice->grainPhase = { 0.0, 0.5 * voice->grainLength };
            voice->period = sample->hz > 0.0 ? sample->sampleRate / sample->hz : 0.0;
            voice->grainShift = {};
            voice->grainShift[0] = joiningShift(sample->pcm, *voice, 0);
        }
        voice->end = static_cast<double>(sample->pcm.size() - 1) * fLength;
        // fade out over its last 30 ms (as heard) when Length cuts it short, and over 5 ms at its own end
        const double fade = std::min(0.5 * voice->end, (fLength < 1.0f ? 0.03 : 0.005) * fSampleRate * voice->advance);
        voice->fadeFrom = voice->end - fade;
        voice->velocity = 0.0f;
        voice->time = 0.0f;
        voice->fade = 1.0f;
        voice->fadeStep = 0.0f;
    }

    // Where a grain that's about to start should read, from where it would: within half a period of it, at the place
    // that looks most like what the other grain is about to play. Reading a fixed distance apart, the two met at any
    // phase, and a note came out up to half a semitone sharp or flat. A search a grain (about 60 a second)
    static double joiningShift(const std::vector<float>& pcm, const Voice& v, size_t grain)
    {
        if (v.period < 4.0)
            return 0.0;
        constexpr int kPlaces = 64, kPoints = 48;
        const double half = 0.5 * v.grainLength, drift = v.step - v.advance;
        const size_t other = 1 - grain;
        const double here = v.pos + (v.grainPhase[grain] - half) * drift;
        const double there = v.pos + v.grainShift[other] + (v.grainPhase[other] - half) * drift;
        const double spacing = 1.5 * v.period / kPoints;
        std::array<float, kPoints> wanted {};
        for (int k = 0; k < kPoints; ++k)
            wanted[static_cast<size_t>(k)] = readAt(pcm, there + k * spacing);
        std::array<float, kPlaces + 1> match {};
        int best = 0;
        for (int i = 0; i <= kPlaces; ++i)
        {
            const double from = here + (static_cast<double>(i) / kPlaces - 0.5) * v.period;
            float dot = 0.0f, energy = 1e-9f;
            for (int k = 0; k < kPoints; ++k)
            {
                const float x = readAt(pcm, from + k * spacing);
                dot += x * wanted[static_cast<size_t>(k)];
                energy += x * x;
            }
            match[static_cast<size_t>(i)] = dot / std::sqrt(energy);
            if (match[static_cast<size_t>(i)] > match[static_cast<size_t>(best)])
                best = i;
        }
        if (!(match[static_cast<size_t>(best)] > 0.0f))
            return 0.0;
        double place = best;
        if (best > 0 && best < kPlaces)
        {
            const float a = match[static_cast<size_t>(best - 1)], b = match[static_cast<size_t>(best)], c = match[static_cast<size_t>(best + 1)];
            if (const float curve = a - 2.0f * b + c; curve < 0.0f)
                place += std::clamp(0.5f * (a - c) / curve, -0.5f, 0.5f);
        }
        return (place / kPlaces - 0.5) * v.period;
    }

    float renderVoice(Voice& v, const Note& note)
    {
        const SamplerSample* sample = fSample.get();
        if (sample == nullptr || v.pos >= v.end || v.fade <= 0.0f)
        {
            v.active = false;
            return 0.0f;
        }
        const std::vector<float>& pcm = sample->pcm;
        // as loud as the pick (its level over the first few ms)
        v.time += static_cast<float>(1.0 / fSampleRate);
        if (v.time < 0.015f)
            v.velocity = std::max(v.velocity, std::min(1.0f, note.envelope * 5.0f));

        float y;
        if (!v.grains)
        {
            y = readAt(pcm, v.pos);
        }
        else
        {
            // two grains, half a grain apart, each read at the note's speed and centred on pos, with sin² windows
            // that add up to 1; a grain reading outside the sample doesn't count, so the start isn't quieter
            float sum = 0.0f, weight = 0.0f;
            const double half = 0.5 * v.grainLength;
            const auto frames = static_cast<double>(pcm.size());
            for (size_t g = 0; g < v.grainPhase.size(); ++g)
            {
                const double phase = v.grainPhase[g];
                const double at = v.pos + v.grainShift[g] + (phase - half) * (v.step - v.advance);
                const auto s = static_cast<float>(std::sin(3.14159265358979 * phase / v.grainLength));
                if (at >= 0.0 && at < frames)
                {
                    sum += s * s * readAt(pcm, at);
                    weight += s * s;
                }
            }
            y = weight > 1e-3f ? sum / std::max(weight, 0.5f) : 0.0f;
        }

        float env = v.fade;
        if (v.pos > v.fadeFrom && v.end > v.fadeFrom)
            env *= static_cast<float>((v.end - v.pos) / (v.end - v.fadeFrom));
        if (v.fadeStep > 0.0f)
            v.fade -= v.fadeStep;
        v.pos += v.advance;
        if (v.grains)
        {
            for (double& phase : v.grainPhase)
                phase += 1.0;
            for (size_t g = 0; g < v.grainPhase.size(); ++g)
                if (v.grainPhase[g] >= v.grainLength)
                {
                    v.grainPhase[g] -= v.grainLength;
                    v.grainShift[g] = joiningShift(pcm, v, g);
                }
        }
        return y * kLevel * v.velocity * env;
    }

    // Tone: 50% leaves the sample as it is; below, a low-pass closes down to 250 Hz; above, a high-pass opens up to
    // 800 Hz
    void updateTone()
    {
        const float u = (fToneValue - 50.0f) / 50.0f;
        if (std::abs(u) < 0.01f)
        {
            fToneMode = 0;
            return;
        }
        const int mode = u < 0.0f ? -1 : 1;
        if (mode != fToneMode)
            fTone.reset();
        fToneMode = mode;
        const double hz = u < 0.0f ? 16000.0 * std::exp2(6.0 * u) : 20.0 * std::exp2(5.3 * u);
        fTone.set(fSampleRate, std::min(hz, 0.45 * fSampleRate), 0.707);
    }

    std::shared_ptr<const SamplerSample> fSample;
    bool fAuditionPending = false, fAuditionOn = false; // the sample just picked, played once (process())
    double fAuditionPos = 0.0;
    float fLength = 1.0f;
    float fToneValue = 50.0f;
    int fToneMode = 0;
    double fTune = 1.0;
    Svf fTone;
    bool fHeld = false, fSingle = false, fWasOn = false;
    std::array<Voice, kVoices> fVoices;
};

} // namespace

double analyzeSample(const float* pcm, size_t frames, double sampleRate)
{
    if (pcm == nullptr || !(sampleRate > 0.0))
        return 0.0;
    const uint32_t window = sampleRate > 60000.0 ? 8192u : 4096u;
    if (frames < window)
        return 0.0;
    PitchDetector detector;
    detector.prepare(sampleRate, window, 28.0, 2500.0);
    // the first six seconds, a quarter window at a time
    const size_t span = std::min(frames, static_cast<size_t>(6.0 * sampleRate));
    const size_t hop = window / 4;
    struct Frame {
        double rms, clarity, hz;
    };
    std::vector<Frame> found;
    double loudest = 0.0;
    for (size_t at = 0; at + window <= span; at += hop)
    {
        const PitchDetector::Result r = detector.detect(pcm + at, window);
        found.push_back({ r.rms, r.clarity, r.frequency });
        loudest = std::max(loudest, r.rms);
    }
    // the steady part: loud (within 12 dB of the loudest) and periodic
    std::vector<double> semitones;
    for (const Frame& f : found)
        if (f.hz > 0.0 && f.rms >= 0.25 * loudest && f.clarity >= 0.8)
            semitones.push_back(12.0 * std::log2(f.hz / 440.0));
    if (semitones.size() < 3 || !(loudest > 1e-4))
        return 0.0;
    std::nth_element(semitones.begin(), semitones.begin() + static_cast<ptrdiff_t>(semitones.size() / 2),
                     semitones.end());
    return 440.0 * std::exp2(semitones[semitones.size() / 2] / 12.0);
}

std::shared_ptr<const SamplerSample> loadSamplerSample(const std::string& path)
{
    // a file inside a zip is extracted to the cache first
    const std::optional<std::string> file = materializeLibraryFile(path);
    if (!file)
        return nullptr;
    // the same file (same path, size and time) is loaded once while a block holds it
    std::error_code ec;
    const std::filesystem::path fsPath = pathFromUtf8(*file);
    const auto size = std::filesystem::file_size(fsPath, ec);
    const auto time = ec ? std::filesystem::file_time_type {} : std::filesystem::last_write_time(fsPath, ec);
    const std::string key = *file + "|" + std::to_string(ec ? 0 : size) + "|"
                          + std::to_string(static_cast<long long>(time.time_since_epoch().count())); // (libc++: a 128-bit count)
    static std::mutex mutex;
    static std::map<std::string, std::weak_ptr<const SamplerSample>> cache;
    {
        const std::lock_guard<std::mutex> lock(mutex);
        if (const auto it = cache.find(key); it != cache.end())
            if (std::shared_ptr<const SamplerSample> kept = it->second.lock())
                return kept;
    }

    auto sample = std::make_shared<SamplerSample>();
    const std::optional<std::string> bytes = readAudioFile(*file);
    std::optional<MonoAudio> audio = bytes ? decodeAudio(*bytes, kSamplerMaxSeconds) : std::nullopt;
    if (!audio || audio->pcm.size() < 4)
    {
        std::fprintf(stderr, "Lunar Rig: can't load sample %s: %s\n", path.c_str(),
                     bytes ? "not a WAV, AIFF, FLAC or MP3 file with audio" : "can't read it");
        return nullptr;
    }
    sample->pcm = std::move(audio->pcm);
    sample->sampleRate = audio->sampleRate;
    float peak = 0.0f;
    for (float v : sample->pcm)
    {
        if (!(std::fabs(v) <= kMaxPeak))
            return nullptr;
        peak = std::max(peak, std::fabs(v));
    }
    if (peak > 1e-6f)
        for (float& v : sample->pcm)
            v *= kPeak / peak;
    sample->seconds = static_cast<double>(sample->pcm.size()) / sample->sampleRate;
    sample->hz = analyzeSample(sample->pcm.data(), sample->pcm.size(), sample->sampleRate);

    const std::lock_guard<std::mutex> lock(mutex);
    // drop entries no block holds any more
    for (auto it = cache.begin(); it != cache.end();)
        it = it->second.expired() ? cache.erase(it) : std::next(it);
    cache[key] = sample;
    return sample;
}

long long samplerAuditionStamp()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string noteName(double hz)
{
    if (!(hz > 0.0))
        return {};
    static constexpr const char* kNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0)));
    return std::string(kNames[((midi % 12) + 12) % 12]) + std::to_string(midi / 12 - 1);
}

const BlockDescriptor kSamplerBlockDescriptor = {
    "sampler",
    "Sampler",
    Category::Synth,
    kSamplerParamCount,
    {
        ParamSpec { "Length", "%", 5.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tune", "st", -24.0f, 24.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Hold", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kHoldNames },
        ParamSpec { "Overlap", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kOverlapNames },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<SamplerBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,  // lookahead
    false,
    true,  // poly
    nullptr,
    true, // sampled
};

} // namespace lunarrig
