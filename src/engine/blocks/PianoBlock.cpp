// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Piano (InstrumentBlocks.hpp): a Steinway B's samples (resources/piano/), struck by your notes.

#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/InstrumentFiles.hpp"

#include <dr_mp3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace lunarrig {

namespace {

constexpr const char* kOctaveNames[] = { "-2", "-1", "0", "+1" };
constexpr int kLayers = 2; // struck softly, hard

// The notes sampled. cents: how far each is from where it should be (a piano's tuning is stretched: its lowest notes a
// little flat, its highest a little sharp); db: how loud each layer is (both as tools/prepare_piano_samples.py measured)
struct PianoNote {
    int midi;
    float cents;
    float db[kLayers];
};
constexpr PianoNote kPianoNotes[] = {
    { 22, -11.0f, { -15.6f, -17.0f } }, { 26, -20.0f, { -15.6f, -16.1f } }, { 30, -4.0f, { -16.2f, -17.9f } },
    { 34, -5.0f, { -18.9f, -18.8f } },  { 38, 3.0f, { -14.6f, -15.1f } },   { 42, 0.0f, { -15.9f, -17.1f } },
    { 46, 10.0f, { -14.8f, -16.1f } },  { 50, 1.3f, { -14.5f, -15.5f } },   { 54, -4.0f, { -15.8f, -16.2f } },
    { 58, -1.0f, { -16.7f, -18.0f } },  { 62, -1.3f, { -14.3f, -14.4f } },  { 66, -3.6f, { -15.9f, -17.8f } },
    { 70, -2.2f, { -14.6f, -16.8f } },  { 74, -0.5f, { -15.7f, -17.7f } },  { 78, 0.0f, { -17.1f, -19.1f } },
    { 82, 2.0f, { -17.0f, -17.0f } },   { 86, 1.0f, { -17.6f, -18.4f } },   { 90, -7.6f, { -17.9f, -17.9f } },
    { 94, -3.0f, { -22.1f, -22.9f } },  { 98, 7.0f, { -26.7f, -26.4f } },
};
constexpr int kNotes = static_cast<int>(sizeof(kPianoNotes) / sizeof(kPianoNotes[0]));

struct PianoSample {
    std::vector<int16_t> pcm; // stereo, interleaved
    size_t frames = 0;
    double rate = 44100.0;
};

// All of them decoded: about 45 MB, shared by every Piano there is, and let go with the last one. Non-RT.
class PianoSamples {
public:
    static std::shared_ptr<const PianoSamples> get()
    {
        static std::mutex mutex;
        static std::weak_ptr<const PianoSamples> shared;
        const std::lock_guard<std::mutex> lock(mutex);
        std::shared_ptr<const PianoSamples> samples = shared.lock();
        if (!samples)
        {
            samples = std::make_shared<const PianoSamples>();
            shared = samples;
        }
        return samples;
    }

    PianoSamples()
    {
        std::atomic<int> next { 0 };
        const auto work = [&] {
            for (int k = next++; k < kNotes * kLayers; k = next++)
                decode(k);
        };
        std::array<std::thread, 3> helpers;
        for (std::thread& helper : helpers)
            helper = std::thread(work);
        work();
        for (std::thread& helper : helpers)
            helper.join();
    }

    const PianoSample& sample(int note, int layer) const { return fSamples[static_cast<size_t>(note * kLayers + layer)]; }

private:
    void decode(int k)
    {
        char id[16];
        std::snprintf(id, sizeof(id), "%03d-%d", kPianoNotes[k / kLayers].midi, k % kLayers);
        const EmbeddedFile file = builtinPianoSample(id);
        drmp3 mp3;
        if (!file.data || !drmp3_init_memory(&mp3, file.data, file.size, nullptr))
            return;
        PianoSample& sample = fSamples[static_cast<size_t>(k)];
        if (mp3.channels == 2)
        {
            constexpr size_t kChunk = 44100;
            sample.rate = mp3.sampleRate;
            sample.pcm.reserve(2 * kChunk * 10);
            for (;;)
            {
                const size_t at = sample.pcm.size();
                sample.pcm.resize(at + 2 * kChunk);
                const auto got = static_cast<size_t>(drmp3_read_pcm_frames_s16(&mp3, kChunk, sample.pcm.data() + at));
                sample.pcm.resize(at + 2 * got);
                if (got < kChunk)
                    break;
            }
            sample.pcm.shrink_to_fit();
            sample.frames = sample.pcm.size() / 2;
        }
        drmp3_uninit(&mp3);
    }

    std::array<PianoSample, static_cast<size_t>(kNotes * kLayers)> fSamples;
};

constexpr int kPianoVoices = 12;

class PianoBlock : public TrackedSynth {
public:
    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPianoParamBright:
            fBright = value;
            updateTone();
            break;
        case kPianoParamDecay:
            fDecay = value;
            updateDecay();
            break;
        case kPianoParamSustain: fSustain = value >= 0.5f; break;
        case kPianoParamDetune:  fDetune = value; break;
        case kPianoParamHammer:  fHammer = std::max(-0.9f, (value - 50.0f) / 50.0f * 1.5f); break;
        case kPianoParamTone:
            fToneHz = value;
            updateTone();
            break;
        case kPianoParamOctave: setOctave(value); break;
        case kPianoParamMix:    setMix(value); break;
        case kPianoParamPickFilter: setPickFilter(value); break;
        case kPianoParamTrack:  setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fSamples = PianoSamples::get();
        updateTone();
        updateDecay();
        fSplit = 1.0f - EnvelopeFollower::coef(fSampleRate, 1000.0 / (6.2831853 * 700.0));
        fHammerFade = EnvelopeFollower::coef(fSampleRate, 15.0);
        fGainSlew = 1.0f - EnvelopeFollower::coef(fSampleRate, 2.0);
        fStolen = EnvelopeFollower::coef(fSampleRate, 4.0);
    }

    void resetVoice() override
    {
        for (Voice& voice : fVoices)
            voice.sample = nullptr;
        fHeld = -1;
        fHeldMidi = -1;
        fWasOn = false;
        for (int ch = 0; ch < 2; ++ch)
        {
            fTone[ch].reset();
            fShelf[ch].reset();
        }
    }

    void render(const Note& note, float& left, float& right) override
    {
        // a new note: a pick, or a new pitch without one (a hammer-on, a slide: a step each semitone); letting go damps
        // the held note
        const double pitch = note.target > 0.0 ? 69.0 + 12.0 * std::log2(note.target / 440.0) : -1.0;
        int midi = static_cast<int>(std::lround(pitch));
        if (fHeldMidi >= 0 && std::fabs(pitch - fHeldMidi) < 0.65)
            midi = fHeldMidi; // vibrato, and a string a little out of tune
        // (not a pick heard only after its note was struck, nor, yet, the last note back without one: NoteTracker::Note)
        const bool on = note.on && (fWasOn || !note.back);
        const bool young = fHeld >= 0 && fVoices[static_cast<size_t>(fHeld)].age < 0.045f;
        const bool late = fWasOn && young && midi == fHeldMidi;
        if (on && ((note.onset && !late) || !fWasOn || midi != fHeldMidi))
            strike(note, midi, fWasOn && young && midi != fHeldMidi);
        if (!on && fWasOn)
            release();
        fWasOn = on;
        // how hard: the pick's level over its first few ms
        if (fHeld >= 0)
        {
            Voice& held = fVoices[static_cast<size_t>(fHeld)];
            if (held.age < 0.012f)
                held.target = std::max(held.target, held.level * strength(note).gain);
        }

        float sum[2] = { 0.0f, 0.0f };
        for (Voice& voice : fVoices)
            if (voice.sample)
                renderVoice(voice, sum);
        for (int ch = 0; ch < 2; ++ch)
            sum[ch] = fShelf[ch].process(fTone[ch].process(sum[ch]).low);
        left = sum[0];
        right = sum[1];
    }

    bool ringing() const override
    {
        for (const Voice& voice : fVoices)
            if (voice.sample)
                return true;
        return false;
    }

private:
    struct Voice {
        const PianoSample* sample = nullptr;
        double pos = 0.0, pos2 = 0.0, step = 1.0, step2 = 1.0;
        float level = 0.0f;  // the sample's own, evened out
        float gain = 0.0f, target = 0.0f;
        float fade = 1.0f, damping = 1.0f;
        float knock = 0.0f;  // the Hammer control's, dying away
        float soft = 1.0f;   // a softer blow's darker tone: a one-pole
        float low[2] {}, dark[2] {};
        float age = 0.0f;    // s
    };

    struct Strength {
        float gain, hardness;
    };

    // How hard a note is struck: its pick against your hard ones, over 36 dB, from a touch to fortissimo
    static Strength strength(const Note& note)
    {
        const float db = 20.0f * std::log10(std::max(1e-6f, note.envelope) / note.reference);
        const float hardness = std::clamp(1.0f + db / 36.0f, 0.05f, 1.0f);
        return { loudness(note) * std::exp2((hardness - 1.0f) * 26.0f / 6.02f), hardness };
    }

    void strike(const Note& note, int midi, bool instead)
    {
        if (fHeld >= 0)
        {
            // the last one was the start of this one, its pitch not found yet; or the damper falls on it
            if (instead)
                fVoices[static_cast<size_t>(fHeld)].damping = fStolen;
            else if (!fSustain)
                fVoices[static_cast<size_t>(fHeld)].damping = damper(fHeldMidi);
        }
        // a free voice, else the quietest
        size_t pick = 0;
        float quietest = 1e9f;
        for (size_t v = 0; v < kPianoVoices; ++v)
        {
            const Voice& voice = fVoices[v];
            const float loud = voice.sample ? voice.gain * voice.fade / (1.0f + voice.age) : -1.0f;
            if (loud < quietest)
            {
                quietest = loud;
                pick = v;
            }
        }
        int nearest = 0;
        for (int k = 1; k < kNotes; ++k)
            if (std::abs(kPianoNotes[k].midi - midi) < std::abs(kPianoNotes[nearest].midi - midi))
                nearest = k;
        const PianoNote& from = kPianoNotes[nearest];
        const Strength blow = strength(note);
        const int layer = blow.hardness + (fBright - 50.0f) / 250.0f > kHardLayer ? 1 : 0;
        const PianoSample& sample = fSamples->sample(nearest, layer);
        fHeld = static_cast<int>(pick);
        fHeldMidi = midi;
        Voice& voice = fVoices[pick];
        voice = Voice {};
        if (sample.frames < 8)
            return;
        voice.sample = &sample;
        const double step = sample.rate / fSampleRate * std::exp2((midi - from.midi - from.cents / 100.0) / 12.0);
        voice.step = step * std::exp2(-0.5 * fDetune / 1200.0);
        voice.step2 = step * std::exp2(0.5 * fDetune / 1200.0);
        // evened out over the keys, but for the top octaves, whose short notes are quieter
        const float even = -16.0f - 0.25f * static_cast<float>(std::max(0, from.midi - 74));
        voice.level = kPianoLevel * std::exp2(std::clamp(even - from.db[layer], -4.0f, 4.0f) / 6.02f);
        voice.gain = voice.target = voice.level * blow.gain;
        voice.knock = fHammer;
        // between the layers and below them, a softer blow is darker too
        const float dark = layer == 1 ? 9.0f * (1.0f - blow.hardness) : 4.0f * (kHardLayer - blow.hardness);
        const double hz = std::max(700.0, 15000.0 * std::exp2(-std::max(0.0f, dark)));
        voice.soft = 1.0f - EnvelopeFollower::coef(fSampleRate, 1000.0 / (6.2831853 * hz));
    }

    void release()
    {
        if (fHeld >= 0 && !fSustain)
            fVoices[static_cast<size_t>(fHeld)].damping = damper(fHeldMidi);
        fHeld = -1;
        fHeldMidi = -1;
    }

    // Long bass strings take the dampers longer
    float damper(int midi) const
    {
        return EnvelopeFollower::coef(fSampleRate, std::clamp(150.0 - 1.4 * (midi - 30), 50.0, 160.0));
    }

    void renderVoice(Voice& voice, float (&sum)[2])
    {
        const PianoSample& sample = *voice.sample;
        const double end = static_cast<double>(sample.frames) - 3.0;
        if (voice.pos >= end || voice.fade * voice.gain < 1e-6f)
        {
            voice.sample = nullptr;
            return;
        }
        float y[2];
        read(sample, voice.pos, y);
        if (fDetune > 0.0f && voice.pos2 < end)
        {
            float second[2];
            read(sample, voice.pos2, second);
            y[0] = 0.6f * (y[0] + second[0]);
            y[1] = 0.6f * (y[1] + second[1]);
        }
        voice.pos += voice.step;
        voice.pos2 += voice.step2;
        voice.gain += (voice.target - voice.gain) * fGainSlew;
        voice.fade *= voice.damping * fRing;
        voice.knock *= fHammerFade;
        voice.age += static_cast<float>(1.0 / fSampleRate);
        const float gain = voice.gain * voice.fade;
        for (int ch = 0; ch < 2; ++ch)
        {
            voice.low[ch] += (y[ch] - voice.low[ch]) * fSplit;
            const float hit = y[ch] + (y[ch] - voice.low[ch]) * voice.knock;
            voice.dark[ch] += (hit - voice.dark[ch]) * voice.soft;
            sum[ch] += voice.dark[ch] * gain;
        }
    }

    // The sample at a position: cubic Hermite between the frames around it
    static void read(const PianoSample& sample, double pos, float (&y)[2])
    {
        const auto i = static_cast<size_t>(pos);
        const auto t = static_cast<float>(pos - static_cast<double>(i));
        const int16_t* p = sample.pcm.data() + 2 * i;
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto y0 = static_cast<float>(i > 0 ? p[ch - 2] : 0), y1 = static_cast<float>(p[ch]),
                       y2 = static_cast<float>(p[ch + 2]), y3 = static_cast<float>(p[ch + 4]);
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            y[ch] = (((c3 * t + c2) * t + c1) * t + y1) * (1.0f / 32768.0f);
        }
    }

    void updateTone()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fTone[ch].set(fSampleRate, std::min<double>(fToneHz, 0.45 * fSampleRate), 0.707);
            fShelf[ch].setHighShelf(fSampleRate, 2200.0, (fBright - 50.0) / 50.0 * 9.0);
        }
    }

    // Decay at its longest leaves the strings as they were recorded; shorter, they die sooner: 60 dB down after it
    void updateDecay()
    {
        const double rate = std::max(0.0, 1.0 / fDecay - 1.0 / 20.0);
        fRing = static_cast<float>(std::pow(10.0, -3.0 * rate / fSampleRate));
    }

    static constexpr float kPianoLevel = 0.28f;
    // blows harder than this play the hard samples, darkened until they meet the soft ones here
    static constexpr float kHardLayer = 0.72f;

    std::shared_ptr<const PianoSamples> fSamples;
    float fBright = 50.0f, fDecay = 20.0f, fDetune = 0.0f, fHammer = 0.0f, fToneHz = 16000.0f;
    bool fSustain = false;
    std::array<Voice, kPianoVoices> fVoices;
    int fHeld = -1, fHeldMidi = -1;
    bool fWasOn = false;
    float fRing = 1.0f, fSplit = 0.1f, fHammerFade = 0.99f, fGainSlew = 0.01f, fStolen = 0.99f;
    Svf fTone[2];
    Biquad fShelf[2];
};

} // namespace

const BlockDescriptor kPianoBlockDescriptor = {
    "piano",
    "Piano",
    Category::Synth,
    kPianoParamCount,
    {
        ParamSpec { "Bright", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "s", 1.0f, 20.0f, 20.0f, ParamScale::Log },
        ParamSpec { "Sustain", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Detune", "ct", 0.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Hammer", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 16000.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<PianoBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
};

} // namespace lunarrig
