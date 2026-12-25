// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/PitchBlocks.hpp"

#include "engine/TempoSync.hpp"
#include "engine/blocks/PitchVoices.hpp"
#include "engine/blocks/TrackedInput.hpp"
#include "engine/dsp/ChordShifter.hpp"
#include "engine/dsp/DelayLine.hpp" // dryGainForMix()
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lunarrig {

namespace {

class PitchShifterBlock : public Block {
public:
    PitchShifterBlock()
    {
        fLevel[0].snap(1.0f);
        fLevel[1].snap(0.0f);
        fDry.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother* s : { &fLevel[0], &fLevel[1], &fDry })
            s->prepare(sampleRate);
        fVoices.prepare(sampleRate);
        fTone.prepare(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPitchParamShift1: fShift[0] = std::round(value); break;
        case kPitchParamLevel1: fLevel[0].setTarget(value / 100.0f); break;
        case kPitchParamShift2: fShift[1] = std::round(value); break;
        case kPitchParamLevel2: fLevel[1].setTarget(value / 100.0f); break;
        case kPitchParamDetune: fDetune = value; break;
        case kPitchParamDry:    fDry.setTarget(value / 100.0f); break;
        case kPitchParamTone:   fTone.setHz(value); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother* s : { &fLevel[0], &fLevel[1], &fDry })
                s->snap(s->target());
        }
        const double ratios[2] = { semitonesToRatio(fShift[0] + fDetune / 100.0),
                                   semitonesToRatio(fShift[1] - fDetune / 100.0) };
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            for (int v = 0; v < 2; ++v)
                fVoices.set(v, ratios[v], voiceAudible(fLevel[v]));
            fVoices.run(io, numChannels, start, n);
            for (uint32_t k = 0; k < n; ++k)
            {
                const float levels[2] = { fLevel[0].next(), fLevel[1].next() };
                const float dry = fDry.next();
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                {
                    const float wet = fVoices.out(0, ch, k) * levels[0] + fVoices.out(1, ch, k) * levels[1];
                    io[ch][start + k] = io[ch][start + k] * dry + fTone.process(ch, wet);
                }
            }
        }
    }

    double lateness(double before) const override
    {
        return before + voicesLate(fSampleRate, { fLevel[0].target(), fLevel[1].target() },
                                   { semitonesToRatio(fShift[0] + fDetune / 100.0), semitonesToRatio(fShift[1] - fDetune / 100.0) },
                                   fDry.target());
    }

    void reset() override
    {
        fVoices.reset();
        fTone.reset();
        fSnap = true;
    }

private:
    static constexpr uint32_t kChunk = ChordShifter<2>::kChunk;

    double fSampleRate = 48000.0;
    float fShift[2] = { 12.0f, 7.0f };
    float fDetune = 0.0f;
    Smoother fLevel[2], fDry;
    ChordShifter<2> fVoices;
    VoiceTone fTone;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kIntervalNames[] = { "+2 Oct", "+1 Oct", "+5th", "+4th", "+2nd", "-2nd",
                                           "-4th",   "-5th",   "-1 Oct", "-2 Oct", "Dive" };
constexpr double kIntervals[] = { 24.0, 12.0, 7.0, 5.0, 2.0, -2.0, -5.0, -7.0, -12.0, -24.0, -36.0 };
constexpr int kIntervalCount = sizeof(kIntervals) / sizeof(kIntervals[0]);
constexpr const char* kWhammyModeNames[] = { "Whammy", "Harmony" };

class WhammyBlock : public Block {
public:
    WhammyBlock() { fPosition.snap(0.0f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fPosition.prepare(sampleRate, 0.02);
        fTreadle.prepare(sampleRate);
        fVoices.prepare(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kWhammyParamPosition: fPosition.setTarget(value / 100.0f); break;
        case kWhammyParamInterval:
            fInterval = kIntervals[std::clamp(static_cast<int>(value), 0, kIntervalCount - 1)];
            break;
        case kWhammyParamMode: fHarmony = value >= 0.5f; break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fPosition.snap(fPosition.target());
            fTreadle.park(fPosition.target());
        }
        fTreadle.process(fPosition.target(), frames);
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            // the shift moves a chunk (0.7 ms) at a time, along the smoothed position; within half a cent of no
            // shift it's none, so the heel passes the guitar straight through
            float position = 0.0f;
            for (uint32_t k = 0; k < n; ++k)
                position = fPosition.next();
            const double semitones = fInterval * position;
            fVoices.set(0, movingRatio(semitones));
            fVoices.run(io, numChannels, start, n);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                for (uint32_t k = 0; k < n; ++k)
                {
                    const float x = io[ch][start + k], wet = fVoices.out(0, ch, k);
                    io[ch][start + k] = fHarmony ? 0.7071f * (x + wet) : wet;
                }
        }
    }

    double lateness(double before) const override
    {
        // (Harmony has the guitar itself beside it)
        return fHarmony ? before
                        : before + CapoShifter::attackDelay(fSampleRate, movingRatio(fInterval * (fSnap ? fPosition.target() : fTreadle.position())));
    }

    void reset() override
    {
        fVoices.reset();
        fSnap = true;
    }

private:
    static constexpr uint32_t kChunk = ChordShifter<1>::kChunk;

    double fSampleRate = 48000.0;
    double fInterval = 12.0;
    bool fHarmony = false;
    Smoother fPosition;
    ParkedTreadle fTreadle;
    ChordShifter<1> fVoices;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

// ---------------------------------------------------------------------------------------------------------------------

constexpr double kPolyRatios[4] = { 0.25, 0.5, 2.0, 4.0 };

class PolyOctaveBlock : public Block {
public:
    PolyOctaveBlock()
    {
        fLevel[0].snap(0.0f);
        fLevel[1].snap(0.7f);
        fLevel[2].snap(0.0f);
        fLevel[3].snap(0.0f);
        fDry.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother& s : fLevel)
            s.prepare(sampleRate);
        fDry.prepare(sampleRate);
        fVoices.prepare(sampleRate);
        fTone.prepare(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPolyOctParamSub2: fLevel[0].setTarget(value / 100.0f); break;
        case kPolyOctParamSub1: fLevel[1].setTarget(value / 100.0f); break;
        case kPolyOctParamUp1:  fLevel[2].setTarget(value / 100.0f); break;
        case kPolyOctParamUp2:  fLevel[3].setTarget(value / 100.0f); break;
        case kPolyOctParamDry:  fDry.setTarget(value / 100.0f); break;
        case kPolyOctParamTone: fTone.setHz(value); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother& s : fLevel)
                s.snap(s.target());
            fDry.snap(fDry.target());
        }
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            for (int v = 0; v < 4; ++v)
                fVoices.set(v, kPolyRatios[v], voiceAudible(fLevel[v]));
            fVoices.run(io, numChannels, start, n);
            for (uint32_t k = 0; k < n; ++k)
            {
                float levels[4];
                for (int v = 0; v < 4; ++v)
                    levels[v] = fLevel[v].next();
                const float dry = fDry.next();
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                {
                    float wet = 0.0f;
                    for (int v = 0; v < 4; ++v)
                        wet += fVoices.out(v, ch, k) * levels[v];
                    io[ch][start + k] = io[ch][start + k] * dry + fTone.process(ch, wet);
                }
            }
        }
    }

    double lateness(double before) const override
    {
        return before + voicesLate(fSampleRate, { fLevel[0].target(), fLevel[1].target(), fLevel[2].target(), fLevel[3].target() },
                                   kPolyRatios, fDry.target());
    }

    void reset() override
    {
        fVoices.reset();
        fTone.reset();
        fSnap = true;
    }

private:
    static constexpr uint32_t kChunk = ChordShifter<4>::kChunk;

    double fSampleRate = 48000.0;
    Smoother fLevel[4], fDry;
    ChordShifter<4> fVoices;
    VoiceTone fTone;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kKeyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
constexpr const char* kScaleNames[] = { "Major", "Minor", "Dorian", "Mixolydian", "Lydian", "Phrygian", "Harm. Minor" };
constexpr int kScales[][7] = {
    { 0, 2, 4, 5, 7, 9, 11 }, // major
    { 0, 2, 3, 5, 7, 8, 10 }, // natural minor
    { 0, 2, 3, 5, 7, 9, 10 }, // dorian
    { 0, 2, 4, 5, 7, 9, 10 }, // mixolydian
    { 0, 2, 4, 6, 7, 9, 11 }, // lydian
    { 0, 1, 3, 5, 7, 8, 10 }, // phrygian
    { 0, 2, 3, 5, 7, 8, 11 }, // harmonic minor
};
constexpr int kScaleCount = sizeof(kScales) / sizeof(kScales[0]);
constexpr const char* kVoiceNames[] = { "-Oct", "-7th", "-6th", "-5th", "-4th", "-3rd", "-2nd", "Unison",
                                        "+2nd", "+3rd", "+4th", "+5th", "+6th", "+7th", "+Oct" };
constexpr int kVoiceCount = 15; // steps -7 .. +7

class HarmonizerBlock : public Block {
public:
    HarmonizerBlock()
    {
        fLevel[0].snap(1.0f);
        fLevel[1].snap(0.0f);
        fDry.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother* s : { &fLevel[0], &fLevel[1], &fDry })
            s->prepare(sampleRate);
        for (Smoother& s : fShift)
            s.prepare(sampleRate, 0.015);
        fInput.prepare(sampleRate);
        fVoices.prepare(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        const int choice = static_cast<int>(value);
        switch (index)
        {
        case kHarmParamKey:    fKey = std::clamp(choice, 0, 11); break;
        case kHarmParamScale:  fScale = std::clamp(choice, 0, kScaleCount - 1); break;
        case kHarmParamVoice1: fSteps[0] = std::clamp(choice, 0, kVoiceCount - 1) - 7; break;
        case kHarmParamLevel1: fLevel[0].setTarget(value / 100.0f); break;
        case kHarmParamVoice2: fSteps[1] = std::clamp(choice, 0, kVoiceCount - 1) - 7; break;
        case kHarmParamLevel2: fLevel[1].setTarget(value / 100.0f); break;
        case kHarmParamDry:    fDry.setTarget(value / 100.0f); break;
        case kHarmParamTrack:  fInput.setTrackRig(value); break;
        }
    }

    bool configure(const nlohmann::json& config) override
    {
        fInput.configure(config);
        return true;
    }

    uint32_t latency() const override { return fInput.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fInput.setRig(input, numChannels); }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother* s : { &fLevel[0], &fLevel[1], &fDry })
                s->snap(s->target());
        }
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            float shifts[2] = { fShift[0].value(), fShift[1].value() };
            // first the played notes over the chunk (io[..][i] is delayed by the lookahead from here on)
            for (uint32_t i = start; i < start + n; ++i)
            {
                const NoteTracker::Note& played = fInput.process(io, numChannels, i);
                if (played.on)
                {
                    // the played note, to the nearest semitone; the harmony is relative to it, so bends carry over
                    const int note = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(played.hz / 440.0)));
                    for (int v = 0; v < 2; ++v)
                        fShift[v].setTarget(static_cast<float>(harmonySemitones(note, fKey, fScale, fSteps[v])));
                }
                for (int v = 0; v < 2; ++v)
                    shifts[v] = fShift[v].next();
            }
            // then the voices, each shifted over the chunk by where its glide to the harmony has got to
            for (int v = 0; v < 2; ++v)
                fVoices.set(v, movingRatio(shifts[v]), voiceAudible(fLevel[v]));
            fVoices.run(io, numChannels, start, n);
            for (uint32_t k = 0; k < n; ++k)
            {
                const float levels[2] = { fLevel[0].next(), fLevel[1].next() };
                const float dry = fDry.next();
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                {
                    const float wet = fVoices.out(0, ch, k) * levels[0] + fVoices.out(1, ch, k) * levels[1];
                    io[ch][start + k] = io[ch][start + k] * dry + wet;
                }
            }
        }
    }

    double lateness(double before) const override
    {
        // (the semitones of a scale's step, near enough)
        const double ratios[2] = { semitonesToRatio(fSteps[0] * 12.0 / 7.0), semitonesToRatio(fSteps[1] * 12.0 / 7.0) };
        return before + voicesLate(fSampleRate, { fLevel[0].target(), fLevel[1].target() }, ratios, fDry.target());
    }

    void reset() override
    {
        fVoices.reset();
        fInput.reset();
        fSnap = true;
    }

private:
    static constexpr uint32_t kChunk = ChordShifter<2>::kChunk;

    TrackedInput fInput;
    ChordShifter<2> fVoices;
    double fSampleRate = 48000.0;
    int fKey = 0;
    int fScale = 0;
    int fSteps[2] = { 2, 4 };
    Smoother fShift[2];
    Smoother fLevel[2], fDry;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kDetuneVoiceNames[] = { "Both", "Up", "Down" };

class DetuneBlock : public Block {
public:
    DetuneBlock() { fMix.snap(0.5f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        fVoices.prepare(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kDetuneParamDetune: fCents = value; break;
        case kDetuneParamVoices: fVoiceMode = std::clamp(static_cast<int>(value), 0, 2); break;
        case kDetuneParamWidth:  fWidth = value / 100.0f; break;
        case kDetuneParamMix:    fMix.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
        }
        const double ratios[2] = { semitonesToRatio(fCents / 100.0), semitonesToRatio(-fCents / 100.0) };
        // stereo: the up voice leans left and the down voice right
        const float width = numChannels > 1 ? fWidth : 0.0f;
        const float near = 0.5f + 0.5f * width, far = 0.5f - 0.5f * width;
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            fVoices.run(0, io, numChannels, start, n, ratios[0], fVoiceMode != 2);
            fVoices.run(1, io, numChannels, start, n, ratios[1], fVoiceMode != 1);
            for (uint32_t k = 0; k < n; ++k)
            {
                const float mix = fMix.next();
                const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix);
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                {
                    const float up = fVoices.out(0, ch, k), down = fVoices.out(1, ch, k);
                    float wet;
                    switch (fVoiceMode)
                    {
                    case 1:  wet = up; break;
                    case 2:  wet = down; break;
                    default: wet = ch == 0 ? up * near + down * far : down * near + up * far; break;
                    }
                    io[ch][start + k] = io[ch][start + k] * dryGain + wet * wetGain;
                }
            }
        }
    }

    double lateness(double before) const override
    {
        return before + (leads(wetGainForMix(fMix.target()), dryGainForMix(fMix.target()))
                             ? CapoShifter::attackDelay(fSampleRate, semitonesToRatio(-fCents / 100.0)) : 0.0);
    }

    void reset() override
    {
        fVoices.reset();
        fSnap = true;
    }

private:
    static constexpr uint32_t kChunk = CapoVoices<2>::kChunk;

    double fSampleRate = 48000.0;
    float fCents = 10.0f;
    int fVoiceMode = 0;
    float fWidth = 0.8f;
    Smoother fMix;
    CapoVoices<2> fVoices;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kArpChordNames[] = { "Octaves", "Major", "Minor", "Power", "Sus4", "Major 7", "Minor 7", "Dom 7" };
constexpr int kArpChords[][4] = { { 0 },       { 0, 4, 7 },     { 0, 3, 7 },     { 0, 7 },
                                  { 0, 5, 7 }, { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 4, 7, 10 } };
constexpr int kArpChordSizes[] = { 1, 3, 3, 2, 3, 4, 4, 4 };
constexpr int kArpChordCount = sizeof(kArpChordSizes) / sizeof(kArpChordSizes[0]);
constexpr const char* kArpPatternNames[] = { "Up", "Down", "Up-Down", "Random" };
constexpr const char* kArpRangeNames[] = { "1 Oct", "2 Oct" };
constexpr double kArpGateMs = 3.0; // each step's edges, so they don't click

class ArpeggiatorBlock : public Block {
public:
    bool configure(const nlohmann::json& /*config*/) override { return true; }

    ArpeggiatorBlock() { fMix.snap(1.0f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fMix.prepare(sampleRate);
        fGate.prepare(sampleRate, kArpGateMs / 1000.0);
        fLfo.prepare(sampleRate);
        fSampleRate = sampleRate;
        fVoices.prepare(sampleRate);
        updateRate();
        updateGlide();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kArpParamChord:   fChord = std::clamp(static_cast<int>(value), 0, kArpChordCount - 1); break;
        case kArpParamPattern: fPattern = std::clamp(static_cast<int>(value), 0, 3); break;
        case kArpParamRange:   fOctaves = value >= 0.5f ? 2 : 1; break;
        case kArpParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kArpParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kArpParamGate: fGateLength = value / 100.0f; break;
        case kArpParamGlide:
            fGlideMs = value;
            updateGlide();
            break;
        case kArpParamMix: fMix.setTarget(value / 100.0f); break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateRate();
        }
    }

    void setSongPosition(double beats) override
    {
        // synced: each step starts on the beat, and the pattern counts from the song's start
        if (fSync)
        {
            const double cycle = rateNoteBeats(rateNoteIndex(kArpeggiatorBlockDescriptor.params[kArpParamRate].toNormalized(fRateHz)));
            const double phase = songPhase(beats, cycle);
            fLfo.syncTo(phase);
            // away from a step's edges, where the song and the running phase could disagree on which step it is
            if (phase > 0.05 && phase < 0.95)
                fStep = static_cast<long long>(std::floor(beats / cycle));
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fShift.snap(static_cast<float>(noteFor(fStep)));
        }
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            // the steps and the gate move every sample; the shift a chunk (0.7 ms) at a time, from the step (or the
            // glide) at the chunk's end
            float shift = fShift.value();
            for (uint32_t k = 0; k < n; ++k)
            {
                const double previous = fLfo.phase();
                const double phase = fLfo.advance();
                if (phase < previous)
                    ++fStep;
                fShift.setTarget(static_cast<float>(noteFor(fStep)));
                if (fGlideMs < 0.5f)
                    fShift.snap(fShift.target());
                fGate.setTarget(phase < fGateLength ? 1.0f : 0.0f);
                shift = fShift.next();
                const float gate = fGate.next();
                const float mix = fMix.next();
                fDryGains[k] = dryGainForMix(mix);
                fWetGains[k] = wetGainForMix(mix) * gate;
            }
            fVoices.run(0, io, numChannels, start, n, movingRatio(shift), true);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                for (uint32_t k = 0; k < n; ++k)
                    io[ch][start + k] = io[ch][start + k] * fDryGains[k] + fVoices.out(0, ch, k) * fWetGains[k];
        }
    }

    double lateness(double before) const override
    {
        // (whatever its step shifts by: the middle of its chords)
        return before + (leads(wetGainForMix(fMix.target()), dryGainForMix(fMix.target()))
                             ? CapoShifter::attackDelay(fSampleRate, semitonesToRatio(7.0)) : 0.0);
    }

    void reset() override
    {
        fVoices.reset();
        fLfo.reset();
        fStep = 0;
        fRandomStep = -1;
        fGate.snap(0.0f);
        fSnap = true;
    }

private:
    // The interval for a step; Random picks a new note (never the same twice running) once per step
    int noteFor(long long step)
    {
        const int notes = arpNoteCount(fChord, fOctaves);
        int index;
        if (fPattern == 3)
        {
            if (step != fRandomStep)
            {
                fRandomStep = step;
                int pick = static_cast<int>(random() % static_cast<uint32_t>(notes));
                if (pick == fRandomIndex && notes > 1)
                    pick = (pick + 1) % notes;
                fRandomIndex = pick;
            }
            index = std::min(fRandomIndex, notes - 1);
        }
        else
        {
            index = arpPatternIndex(fPattern, step, notes);
        }
        return arpNote(fChord, fOctaves, index);
    }

    uint32_t random()
    {
        fRandom ^= fRandom << 13;
        fRandom ^= fRandom >> 17;
        fRandom ^= fRandom << 5;
        return fRandom;
    }

    void updateRate()
    {
        const ParamSpec& spec = kArpeggiatorBlockDescriptor.params[kArpParamRate];
        fLfo.setRate(fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : fRateHz);
    }

    void updateGlide() { fShift.prepare(fSampleRate, std::max(0.5f, fGlideMs) / 3000.0); }

    static constexpr uint32_t kChunk = CapoVoices<1>::kChunk;

    double fSampleRate = 48000.0;
    CapoVoices<1> fVoices;
    float fDryGains[kChunk] {}, fWetGains[kChunk] {};
    double fBpm = 120.0;
    int fChord = 1;
    int fPattern = 0;
    int fOctaves = 1;
    float fRateHz = 8.0f;
    bool fSync = false;
    float fGateLength = 0.8f;
    float fGlideMs = 0.0f;
    Lfo fLfo;
    long long fStep = 0;
    long long fRandomStep = -1;
    int fRandomIndex = 0;
    uint32_t fRandom = 0x6c8e9cf5u;
    Smoother fShift, fGate, fMix;
    bool fSnap = true;
};

} // namespace

int harmonySemitones(int note, int key, int scale, int steps)
{
    const int* degrees = kScales[std::clamp(scale, 0, kScaleCount - 1)];
    const int pc = ((note - key) % 12 + 12) % 12;
    // the scale degree at or just below the note
    int degree = 0;
    for (int d = 0; d < 7; ++d)
        if (degrees[d] <= pc)
            degree = d;
    const int target = degree + steps;
    const int octaves = target >= 0 ? target / 7 : -((-target + 6) / 7);
    const int wrapped = target - octaves * 7;
    return degrees[wrapped] + 12 * octaves - degrees[degree];
}

int arpNoteCount(int chord, int octaves)
{
    return kArpChordSizes[std::clamp(chord, 0, kArpChordCount - 1)] * std::clamp(octaves, 1, 2) + 1;
}

int arpNote(int chord, int octaves, int index)
{
    const int c = std::clamp(chord, 0, kArpChordCount - 1);
    const int size = kArpChordSizes[c];
    const int i = std::clamp(index, 0, arpNoteCount(c, octaves) - 1);
    // the chord in each octave, then the top octave to finish
    return 12 * (i / size) + kArpChords[c][i % size];
}

int arpPatternIndex(int pattern, long long step, int notes)
{
    if (notes <= 1)
        return 0;
    const long long s = step < 0 ? 0 : step;
    switch (pattern)
    {
    case 1: return notes - 1 - static_cast<int>(s % notes);
    case 2: {
        const long long period = 2LL * notes - 2;
        const int k = static_cast<int>(s % period);
        return k < notes ? k : static_cast<int>(period) - k;
    }
    default: return static_cast<int>(s % notes);
    }
}

int whammyIntervalCount()
{
    return kIntervalCount;
}

double whammyIntervalSemitones(int index)
{
    return kIntervals[std::clamp(index, 0, kIntervalCount - 1)];
}

const BlockDescriptor kPitchShifterBlockDescriptor = {
    "pitch",
    "Pitch Shifter",
    Category::Pitch,
    kPitchParamCount,
    {
        ParamSpec { "Shift 1", "st", -24.0f, 24.0f, 12.0f, ParamScale::Linear },
        ParamSpec { "Level 1", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Shift 2", "st", -24.0f, 24.0f, 7.0f, ParamScale::Linear },
        ParamSpec { "Level 2", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Detune", "ct", 0.0f, 50.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Dry", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Window", "ms", 15.0f, 100.0f, 45.0f, ParamScale::Log, nullptr, true },
        ParamSpec { "Tone", "Hz", 1000.0f, 20000.0f, 20000.0f, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new PitchShifterBlock()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    false,
    false,
};

const BlockDescriptor kWhammyBlockDescriptor = {
    "whammy",
    "Whammy",
    Category::Pitch,
    kWhammyParamCount,
    {
        ParamSpec { "Position", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Interval", "", 0.0f, static_cast<float>(kIntervalCount - 1), 1.0f, ParamScale::Choice,
                    kIntervalNames },
        ParamSpec { "Mode", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kWhammyModeNames },
    },
    [] { return std::unique_ptr<Block>(new WhammyBlock()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    false,
    false,
};

const BlockDescriptor kPolyOctaveBlockDescriptor = {
    "polyoctave",
    "Poly Octave",
    Category::Pitch,
    kPolyOctParamCount,
    {
        ParamSpec { "Sub 2", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Sub 1", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Up 1", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Up 2", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Dry", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 500.0f, 20000.0f, 20000.0f, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new PolyOctaveBlock()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    false,
    false,
};

const BlockDescriptor kHarmonizerBlockDescriptor = {
    "harmonizer",
    "Harmonizer",
    Category::Pitch,
    kHarmParamCount,
    {
        ParamSpec { "Key", "", 0.0f, 11.0f, 0.0f, ParamScale::Choice, kKeyNames },
        ParamSpec { "Scale", "", 0.0f, static_cast<float>(kScaleCount - 1), 0.0f, ParamScale::Choice, kScaleNames },
        ParamSpec { "Voice 1", "", 0.0f, static_cast<float>(kVoiceCount - 1), 9.0f, ParamScale::Choice, kVoiceNames },
        ParamSpec { "Level 1", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Voice 2", "", 0.0f, static_cast<float>(kVoiceCount - 1), 11.0f, ParamScale::Choice, kVoiceNames },
        ParamSpec { "Level 2", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Dry", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Window", "ms", 15.0f, 100.0f, 40.0f, ParamScale::Log, nullptr, true },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new HarmonizerBlock()); },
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

const BlockDescriptor kDetuneBlockDescriptor = {
    "detune",
    "Detune",
    Category::Pitch,
    kDetuneParamCount,
    {
        ParamSpec { "Detune", "ct", 1.0f, 50.0f, 10.0f, ParamScale::Linear },
        ParamSpec { "Voices", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kDetuneVoiceNames },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new DetuneBlock()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    false,
    false,
};

const BlockDescriptor kArpeggiatorBlockDescriptor = {
    "arpeggiator",
    "Arpeggiator",
    Category::Synth,
    kArpParamCount,
    {
        ParamSpec { "Chord", "", 0.0f, static_cast<float>(kArpChordCount - 1), 1.0f, ParamScale::Choice, kArpChordNames },
        ParamSpec { "Pattern", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kArpPatternNames },
        ParamSpec { "Range", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kArpRangeNames },
        ParamSpec { "Rate", "Hz", 0.5f, 20.0f, 8.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Gate", "%", 10.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "Glide", "ms", 0.0f, 200.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ArpeggiatorBlock()); },
    kArpParamSync,
    kArpParamRate,
    true,
};

} // namespace lunarrig
