// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/InstrumentFiles.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace lunarrig {

// One note of a sampled instrument that's struck or plucked (the Piano, the Xylophone, the Banjo, the Bass). cents: how far it is from where it should
// be; db: how loud each layer is, struck softly and hard (both as the tools/prepare_*_samples.py that made it measured)
struct StruckNote {
    static constexpr int kLayers = 2;
    int midi;
    float cents;
    float db[kLayers];
};

struct StruckSample {
    std::vector<int16_t> pcm; // interleaved
    int channels = 2;         // 1: heard on both sides (the Bass)
    size_t frames = 0;
    double rate = 44100.0;
    // Rings on for as long as the note's held (StruckSet::ringsOn): from loopEnd it goes back by loopLength frames, faded over into the
    // same waveform there, loopFall times as loud, which is how much the string had died away in between. 0: it ends with the sample
    size_t loopEnd = 0, loopLength = 0;
    float loopFall = 1.0f;
    static constexpr double kLoopFade = 0.08; // s
};

// The notes one instrument (or kind of mallet) is sampled at, its files "<id>-<midi>-<layer>" ("<midi>-<layer>" for "")
struct StruckSet {
    const char* id;
    const StruckNote* notes;
    int count;
    bool ringsOn = false; // mono samples only
};

// A pedal's samples (MP3s embedded in the plugin), decoded. Non-RT.
class StruckSamples {
public:
    using Find = EmbeddedFile (*)(const char* id);
    StruckSamples(const StruckSet* sets, int count, Find find);

    // The set's first note
    int first(int set) const { return fFirst[static_cast<size_t>(set)]; }
    // A note's layer; of a note sampled at one level, that one
    const StruckSample& sample(int note, int layer) const
    {
        const StruckSample& own = fSamples[static_cast<size_t>(note * StruckNote::kLayers + layer)];
        return own.frames > 0 ? own : fSamples[static_cast<size_t>(note * StruckNote::kLayers)];
    }
    bool layered(int note) const { return fSamples[static_cast<size_t>(note * StruckNote::kLayers + 1)].frames > 0; }

    // `kept`'s samples if a block still has them, else decoded now and kept there: every block of a type shares them, and they go
    // with the last one
    static std::shared_ptr<const StruckSamples> shared(std::weak_ptr<const StruckSamples>& kept, const StruckSet* sets, int count, Find find);

private:
    std::vector<StruckSample> fSamples;
    std::vector<int> fFirst;
};

// What the Piano, the Xylophone, the Banjo and the Bass share: your notes strike samples. A note is struck by a pick, or by a new pitch
// without one (a hammer-on, a slide: a step each semitone); how hard, against how hard you've been picking, is how loud
// and bright it is.
class StruckSynth : public TrackedSynth {
protected:
    void prepareVoice() override
    {
        updateTone();
        updateDecay();
        fSplit = 1.0f - EnvelopeFollower::coef(fSampleRate, 1000.0 / (6.2831853 * 700.0));
        fHammerFade = EnvelopeFollower::coef(fSampleRate, fHammerMs);
        fGainSlew = 1.0f - EnvelopeFollower::coef(fSampleRate, 2.0);
        fStolen = EnvelopeFollower::coef(fSampleRate, 4.0);
        fBendSlew = 1.0f - EnvelopeFollower::coef(fSampleRate, 12.0);
    }

    void resetVoice() override
    {
        for (Voice& voice : fVoices)
            voice.sample = nullptr;
        fHeld = -1;
        fHeldMidi = -1;
        fWasOn = false;
        fSince = fGap = 10.0f;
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
        // vibrato, and a string a little out of tune; and with fBends a bend or a slow slide, however far: only a jump is a
        // new note
        const bool bent = fBends && fHeldMidi >= 0 && !note.onset && std::fabs(pitch - fPitch) < 0.55;
        if (fHeldMidi >= 0 && (bent || std::fabs(pitch - fHeldMidi) < 0.65))
            midi = fHeldMidi;
        // (not a pick heard only after its note was struck, nor, yet, the last note back without one: NoteTracker::Note)
        const bool on = note.on && (fWasOn || !note.back);
        // (and the tracker hears some picks twice, 55 to 65 ms apart: after a note on its own, one so soon could only
        // be a tremolo's)
        fSince += static_cast<float>(1.0 / fSampleRate);
        const bool young = fHeld >= 0 && fSince < 0.045f;
        const bool late = fWasOn && fHeld >= 0 && fSince < (fGap > 0.2f ? 0.075f : 0.045f) && midi == fHeldMidi;
        if (on && ((note.onset && !late) || !fWasOn || midi != fHeldMidi))
        {
            strike(note, midi, fWasOn && young && midi != fHeldMidi);
            if (fSince > 0.045f)
                fGap = fSince;
            fSince = 0.0f;
        }
        if (!on && fWasOn)
            release();
        fWasOn = on;
        if (fBends && on && pitch != fPitch)
        {
            fPitch = pitch;
            if (fHeld >= 0)
                fVoices[static_cast<size_t>(fHeld)].bendTo = static_cast<float>(std::exp2((pitch - fHeldMidi) / 12.0));
        }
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

    // The notes it's sampled at (fCount of them from fNotes, the first of them the samples' note fFirst)
    void setNotes(const StruckNote* notes, int count, int first)
    {
        fNotes = notes;
        fCount = count;
        fFirst = first;
    }

    void updateTone()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fTone[ch].set(fSampleRate, std::min<double>(fToneHz, 0.45 * fSampleRate), 0.707);
            fShelf[ch].setHighShelf(fSampleRate, fShelfHz, (fBright - 50.0) / 50.0 * 9.0);
        }
    }

    // Decay at its longest leaves the notes as they were recorded; shorter, they die sooner: 60 dB down after it
    void updateDecay()
    {
        const double rate = std::max(0.0, 1.0 / fDecay - 1.0 / fLongest);
        fRing = static_cast<float>(std::pow(10.0, (-3.0 * rate + fHoldUp / 20.0) / fSampleRate));
    }

    // Again, as hard as the string is ringing now (a roll's strokes); `gain` for a stroke of its own
    void strikeAgain(const Note& note, float gain)
    {
        const int midi = fHeldMidi;
        const float bend = fHeld >= 0 ? fVoices[static_cast<size_t>(fHeld)].bend : 1.0f;
        strike(note, midi, false);
        if (fHeld >= 0)
        {
            Voice& voice = fVoices[static_cast<size_t>(fHeld)];
            voice.bend = voice.bendTo = bend;
            voice.level *= gain;
            voice.gain *= gain;
            voice.target *= gain;
        }
    }

    bool held() const { return fHeld >= 0; }

    std::shared_ptr<const StruckSamples> fSamples;
    float fBright = 50.0f, fDecay = 20.0f, fDetune = 0.0f, fHammer = 0.0f, fToneHz = 16000.0f;
    float fLongest = 20.0f;  // s: a decay that leaves the notes alone
    float fHoldUp = 0.0f;    // dB a second its notes are held up by, against their own decay (the Bass's Decay, turned up)
    bool fSustain = false;   // a note rings on when it's let go
    float fDampMs = 0.0f;    // how long it takes to stop otherwise; 0: a piano's dampers
    bool fBends = false;     // the note follows your bends and vibrato
    float fOut = 0.28f;
    // a layer's level is evened out over the notes to this, but above fTop, by fSlope dB a semitone
    float fEven = -16.0f, fSlope = 0.25f;
    int fTop = 74;
    float fShelfHz = 2200.0f;
    float fHammerMs = 15.0f; // how long the hammer's knock lasts

private:
    static constexpr int kVoices = 12;

    struct Voice {
        const StruckSample* sample = nullptr;
        double pos = 0.0, pos2 = 0.0, step = 1.0, step2 = 1.0;
        float bend = 1.0f, bendTo = 1.0f; // fBends: how far from the note struck
        float level = 0.0f;  // the sample's own, evened out
        float gain = 0.0f, target = 0.0f;
        float fade = 1.0f, damping = 1.0f;
        float hold = 1e9f;   // once it's ringing on: fHoldUp no further than keeps it level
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
        for (size_t v = 0; v < kVoices; ++v)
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
        for (int k = 1; k < fCount; ++k)
            if (std::abs(fNotes[k].midi - midi) < std::abs(fNotes[nearest].midi - midi))
                nearest = k;
        const StruckNote& from = fNotes[nearest];
        const Strength blow = strength(note);
        // (a note sampled at one level, a hard one, is darkened for every softer blow)
        const int layer = blow.hardness + (fBright - 50.0f) / 250.0f > kHardLayer || !fSamples->layered(fFirst + nearest) ? 1 : 0;
        const StruckSample& sample = fSamples->sample(fFirst + nearest, layer);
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
        const float even = fEven - fSlope * static_cast<float>(std::max(0, from.midi - fTop));
        voice.level = fOut * std::exp2(std::clamp(even - from.db[layer], -4.0f, 4.0f) / 6.02f);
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
        if (fDampMs > 0.0f)
            return EnvelopeFollower::coef(fSampleRate, fDampMs);
        return EnvelopeFollower::coef(fSampleRate, std::clamp(150.0 - 1.4 * (midi - 30), 50.0, 160.0));
    }

    void renderVoice(Voice& voice, float (&sum)[2])
    {
        const StruckSample& sample = *voice.sample;
        const double end = static_cast<double>(sample.frames) - 3.0;
        const auto loop = static_cast<double>(sample.loopLength);
        if (loop > 0.0 && voice.pos >= static_cast<double>(sample.loopEnd))
        {
            voice.pos -= loop;
            voice.fade *= sample.loopFall;
            voice.hold = static_cast<float>(std::pow(static_cast<double>(sample.loopFall), -voice.step / loop));
        }
        if (voice.pos >= end || voice.fade * voice.gain < 1e-6f)
        {
            voice.sample = nullptr;
            return;
        }
        float y[2] {};
        read(sample, voice.pos, y);
        if (loop > 0.0)
        {
            const double over = sample.rate * StruckSample::kLoopFade;
            const auto t = static_cast<float>((voice.pos - static_cast<double>(sample.loopEnd)) / over + 1.0);
            if (t > 0.0f)
            {
                float again[2] {};
                read(sample, voice.pos - loop, again);
                y[0] = y[1] = y[0] + (again[0] * sample.loopFall - y[0]) * t;
            }
        }
        if (fDetune > 0.0f && voice.pos2 < end)
        {
            float second[2] {};
            read(sample, voice.pos2, second);
            y[0] = 0.6f * (y[0] + second[0]);
            y[1] = 0.6f * (y[1] + second[1]);
        }
        voice.bend += (voice.bendTo - voice.bend) * fBendSlew;
        voice.pos += voice.step * voice.bend;
        voice.pos2 += voice.step2 * voice.bend;
        voice.gain += (voice.target - voice.gain) * fGainSlew;
        voice.fade *= voice.damping * std::min(fRing, voice.hold);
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
    static void read(const StruckSample& sample, double pos, float (&y)[2])
    {
        const auto i = static_cast<size_t>(pos);
        const auto t = static_cast<float>(pos - static_cast<double>(i));
        const int next = sample.channels;
        const int16_t* p = sample.pcm.data() + static_cast<size_t>(next) * i;
        for (int ch = 0; ch < next; ++ch)
        {
            const auto y0 = static_cast<float>(i > 0 ? p[ch - next] : 0), y1 = static_cast<float>(p[ch]),
                       y2 = static_cast<float>(p[ch + next]), y3 = static_cast<float>(p[ch + 2 * next]);
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            y[ch] = (((c3 * t + c2) * t + c1) * t + y1) * (1.0f / 32768.0f);
        }
        if (next == 1)
            y[1] = y[0];
    }

    // blows harder than this play the hard samples, darkened until they meet the soft ones here
    static constexpr float kHardLayer = 0.72f;

    const StruckNote* fNotes = nullptr;
    int fCount = 0, fFirst = 0;
    std::array<Voice, kVoices> fVoices;
    int fHeld = -1, fHeldMidi = -1;
    bool fWasOn = false;
    double fPitch = -1.0; // fBends: the last pitch heard, in semitones
    float fBendSlew = 0.001f;
    float fSince = 10.0f, fGap = 10.0f; // s since the last note was struck, and between it and the one before
    float fRing = 1.0f, fSplit = 0.1f, fHammerFade = 0.99f, fGainSlew = 0.01f, fStolen = 0.99f;
    Svf fTone[2];
    Biquad fShelf[2];
};

} // namespace lunarrig
