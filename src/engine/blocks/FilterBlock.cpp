// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/FilterBlock.hpp"

#include "engine/TempoSync.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/ResonantFilter.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace lunarrig {

namespace {

enum FilterType { kLowPass, kBandPass, kHighPass, kNotch };

// What both pedals are built round: the filter in stereo, its Type and Resonance gliding to where they're set.
// Its cutoff comes from outside, as an octave (log2 of Hz), every sample.
class SweptFilter {
public:
    SweptFilter() { fMix.snap(1.0f); }

    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        for (Smoother* s : { &fDamping, &fLow, &fBand, &fHigh })
            s->prepare(sampleRate, 0.01);
        fMix.prepare(sampleRate);
        reset();
    }

    void setType(int type)
    {
        fType = std::clamp(type, 0, 3);
        update();
    }

    void setResonance(float q)
    {
        fQ = q;
        update();
    }

    void setMix(float percent) { fMix.setTarget(percent / 100.0f); }

    void reset()
    {
        fHistory[0] = fHistory[1] = {};
        update();
        for (Smoother* s : { &fDamping, &fLow, &fBand, &fHigh, &fMix })
            s->snap(s->target());
    }

    // Frame i, in place
    void process(float* const* io, uint32_t numChannels, uint32_t i, float octave)
    {
        fFilter.set(fSampleRate, std::exp2(std::clamp(octave, kLowestOctave, kHighestOctave)), fDamping.next());
        const float low = fLow.next(), band = fBand.next(), high = fHigh.next(), mix = fMix.next();
        for (uint32_t ch = 0; ch < numChannels; ++ch)
        {
            const float x = io[ch][i];
            const ResonantFilter::Out out = fFilter.process(x, fHistory[ch]);
            io[ch][i] = x + (low * out.low + band * out.band + high * out.high - x) * mix;
        }
    }

private:
    // 20 Hz to 18 kHz: past these a sweep only waits, silent or doing nothing (and, at the top, how long would depend
    // on the sample rate)
    static constexpr float kLowestOctave = 4.32f, kHighestOctave = 14.14f;

    void update()
    {
        fDamping.setTarget(1.0f / fQ);
        // Resonance should change the sound, not the loudness. The peak gets narrower as it gets higher; with these,
        // on the owner's guitar recordings, the low-pass and the band-pass stay within about 3 dB of bypass from one
        // end of the knob to the other (the bare low-pass rose by 9 dB; the band-pass, its peak held at unity, fell
        // by 11).
        const float sharp = fQ * 1.41421356f;
        const float shelf = std::pow(sharp, -0.2f);
        fLow.setTarget(fType == kLowPass ? shelf : fType == kNotch ? 1.0f : 0.0f);
        fHigh.setTarget(fType == kHighPass ? shelf : fType == kNotch ? 1.0f : 0.0f);
        fBand.setTarget(fType == kBandPass ? 1.3f * std::sqrt(sharp) / fQ : 0.0f);
    }

    double fSampleRate = 48000.0;
    int fType = kLowPass;
    float fQ = 4.0f;
    ResonantFilter fFilter;
    ResonantFilter::History fHistory[2];
    Smoother fDamping, fLow, fBand, fHigh, fMix;
};

// The pedals' clock: an LFO whose cycles are counted, by the song's position when that's followed, so that a jump in
// the song (pressing play, a loop starting over) is on the right step at once and not from the next tick
class StepClock {
public:
    void prepare(double sampleRate) { fLfo.prepare(sampleRate); }
    void setRate(double hz) { fLfo.setRate(hz); }

    void reset()
    {
        fLfo.reset();
        fStep = 0;
    }

    // One sample; true when a new step starts
    bool advance()
    {
        const double before = fLfo.phase();
        if (fLfo.advance() >= before)
            return false;
        ++fStep;
        return true;
    }

    // The song is at `beats` and a cycle takes `cycleBeats`; true when that is another step than the one under way
    bool follow(double beats, double cycleBeats)
    {
        const double cycles = beats / cycleBeats, whole = std::floor(cycles), phase = cycles - whole;
        fLfo.syncTo(phase);
        // the LFO may be a hair to the other side of a cycle's end
        const long long step = static_cast<long long>(whole) + std::llround(phase - fLfo.phase());
        if (step == fStep)
            return false;
        fStep = step;
        return true;
    }

    double phase() const { return fLfo.phase(); }
    long long step() const { return fStep; }

private:
    Lfo fLfo;
    long long fStep = 0;
};

// xorshift32, -1..1
float nextRandom(uint32_t& state)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state) / 2147483648.0f - 1.0f;
}

constexpr const char* kTypeNames[] = { "Low-pass", "Band-pass", "High-pass", "Notch" };
constexpr const char* kShapeNames[] = { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Steps" };
constexpr float kDepthOctaves = 3.0f;
constexpr double kJumpSeconds = 0.001; // a jump of the cutoff takes about this long, or it clicks

class FilterBlock : public Block {
public:
    FilterBlock()
    {
        fDepth.snap(0.5f);
        fOctave.snap(std::log2(800.0f));
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fClock.prepare(sampleRate);
        fFilter.prepare(sampleRate);
        fDepth.prepare(sampleRate, 0.03);
        fOctave.prepare(sampleRate, 0.03);
        fSweep.prepare(sampleRate, kJumpSeconds);
        updateRate();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kFilterParamType:      fFilter.setType(static_cast<int>(value)); break;
        case kFilterParamCutoff:    fOctave.setTarget(std::log2(value)); break;
        case kFilterParamResonance: fFilter.setResonance(value); break;
        case kFilterParamShape:     fShape = std::clamp(static_cast<int>(value), 0, 5); break;
        case kFilterParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kFilterParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kFilterParamDepth: fDepth.setTarget(value / 100.0f); break;
        case kFilterParamMix:   fFilter.setMix(value); break;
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
        // synced: lock the LFO to the song, so each cycle (and each random step) starts on the beat
        if (fSync && fClock.follow(beats, rateNoteBeats(note())))
            fStep = nextRandom(fRandom);
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fDepth.snap(fDepth.target());
            fOctave.snap(fOctave.target());
            fFilter.reset();
            fSweep.snap(sweep());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (fClock.advance())
                fStep = nextRandom(fRandom);
            fSweep.setTarget(sweep());
            fFilter.process(io, numChannels, i, fOctave.next() + fDepth.next() * kDepthOctaves * fSweep.next());
        }
    }

    void reset() override
    {
        fClock.reset();
        fStep = nextRandom(fRandom);
        fSnap = true;
    }

private:
    // Where the LFO has the cutoff, -1..1
    float sweep() const
    {
        const double phase = fClock.phase();
        switch (fShape)
        {
        case 1:  return Lfo::shape(LfoShape::Triangle, phase);
        case 2:  return Lfo::shape(LfoShape::SawUp, phase);
        case 3:  return Lfo::shape(LfoShape::SawDown, phase);
        case 4:  return phase < 0.5 ? 1.0f : -1.0f; // (LfoShape::Square's edges take a twelfth of the cycle)
        case 5:  return fStep;
        default: return Lfo::shape(LfoShape::Sine, phase);
        }
    }

    int note() const { return rateNoteIndex(kFilterBlockDescriptor.params[kFilterParamRate].toNormalized(fRateHz)); }
    void updateRate() { fClock.setRate(fSync ? rateNoteHz(note(), fBpm) : fRateHz); }

    double fBpm = 120.0;
    int fShape = 0;
    float fRateHz = 1.0f;
    bool fSync = false;
    StepClock fClock;
    SweptFilter fFilter;
    Smoother fDepth, fOctave, fSweep;
    float fStep = 0.0f; // the random step held
    uint32_t fRandom = 0x2545f491u;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kRobotTypeNames[] = { "Low-pass", "Band-pass" };
constexpr const char* kRobotSourceNames[] = { "Random", "Loop 8", "Envelope" };

// Loop 8's pattern, from Low (0) to High (1): eight places evenly apart, each once, so it uses the whole range and
// every step is heard to move
constexpr float kRobotLoop[] = { 5 / 7.0f, 1 / 7.0f, 3 / 7.0f, 1.0f, 0.0f, 4 / 7.0f, 2 / 7.0f, 6 / 7.0f };
constexpr long long kRobotLoopSteps = 8;

class RobotFilterBlock : public Block {
public:
    RobotFilterBlock()
    {
        fLow.snap(std::log2(300.0f));
        fHigh.snap(std::log2(3000.0f));
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fClock.prepare(sampleRate);
        fFilter.prepare(sampleRate);
        fLow.prepare(sampleRate, 0.03);
        fHigh.prepare(sampleRate, 0.03);
        fPeak.setWindow(sampleRate, 25.0); // a cycle of the lowest notes, so a held one gives steady steps
        fEnvelope.prepare(sampleRate, 0.0, 100.0);
        fHardRise = 1.0f - EnvelopeFollower::coef(sampleRate, 40.0);
        fHardFall = static_cast<float>(std::pow(10.0, -0.5 / 20.0 / sampleRate));
        updateRate();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kRobotParamType:      fFilter.setType(value >= 0.5f ? kBandPass : kLowPass); break;
        case kRobotParamSource:    fSource = std::clamp(static_cast<int>(value), 0, 2); break;
        case kRobotParamLow:       fLow.setTarget(std::log2(value)); break;
        case kRobotParamHigh:      fHigh.setTarget(std::log2(value)); break;
        case kRobotParamResonance: fFilter.setResonance(value); break;
        case kRobotParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kRobotParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kRobotParamGlide:
            fGlide = value / 100.0f;
            updateRate();
            break;
        case kRobotParamMix: fFilter.setMix(value); break;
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
        // synced: each step starts on the beat, and the loop counts from the song's start
        if (fSync && fClock.follow(beats, rateNoteBeats(note())))
            hold();
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fLow.snap(fLow.target());
            fHigh.snap(fHigh.target());
            fFilter.reset();
            hold();
            fValue = fHeld;
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            float in = std::fabs(io[0][i]);
            if (numChannels > 1)
                in = std::max(in, std::fabs(io[1][i]));
            const float level = fEnvelope.process(fPeak.process(in));
            if (level > fHard)
                fHard += (level - fHard) * fHardRise;
            else if (level > fHard * 0.03f) // it waits while you don't play
                fHard = std::max(kLeastHard, fHard * fHardFall);

            if (fClock.advance())
                hold();
            // the glide runs on the cutoff's octave position, so it sounds even
            fValue = fHeld + (fValue - fHeld) * fGlideCoef;
            const float low = fLow.next(), high = fHigh.next();
            fFilter.process(io, numChannels, i, low + (high - low) * fValue);
        }
    }

    void reset() override
    {
        fPeak.reset();
        fEnvelope.reset();
        fHard = kFirstHard;
        fClock.reset();
        fSnap = true;
    }

private:
    // A new step: takes its place between Low and High
    void hold()
    {
        switch (fSource)
        {
        case 1:
            fHeld = kRobotLoop[((fClock.step() % kRobotLoopSteps) + kRobotLoopSteps) % kRobotLoopSteps];
            break;
        case 2: {
            // how hard you're playing: your hard picks lately reach High, whatever the guitar's level, and 24 dB
            // under them is Low
            const float db = 20.0f * std::log10(std::max(1e-6f, fEnvelope.value()) / fHard);
            fHeld = std::clamp(1.0f + db / 24.0f, 0.0f, 1.0f);
            break;
        }
        default:
            fHeld = 0.5f + 0.5f * nextRandom(fRandom);
            break;
        }
    }

    int note() const
    {
        return rateNoteIndex(kRobotFilterBlockDescriptor.params[kRobotParamRate].toNormalized(fRateHz));
    }

    void updateRate()
    {
        const double hz = fSync ? rateNoteHz(note(), fBpm) : fRateHz;
        fClock.setRate(hz);
        // Glide 0: a jump smoothed over half a millisecond, so it doesn't click; 100%: most of a step
        const double ms = std::max(0.5, 300.0 * fGlide / hz);
        fGlideCoef = EnvelopeFollower::coef(fSampleRate, ms);
    }

    static constexpr float kFirstHard = 0.063f, kLeastHard = 0.016f; // -24 and -36 dBFS

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    int fSource = 0;
    float fRateHz = 8.0f;
    bool fSync = false;
    float fGlide = 0.1f;
    float fGlideCoef = 0.0f;
    StepClock fClock;
    SweptFilter fFilter;
    Smoother fLow, fHigh; // log2 of Hz
    PeakHold fPeak;
    EnvelopeFollower fEnvelope;
    float fHard = kFirstHard, fHardRise = 0.001f, fHardFall = 1.0f; // the level of your hard picks lately
    float fHeld = 0.5f, fValue = 0.5f;
    uint32_t fRandom = 0x2545f491u;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kFilterBlockDescriptor = {
    "filter",
    "Filter",
    Category::Filter,
    kFilterParamCount,
    {
        ParamSpec { "Type", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Cutoff", "Hz", 60.0f, 8000.0f, 800.0f, ParamScale::Log },
        ParamSpec { "Resonance", "", 0.5f, 15.0f, 4.0f, ParamScale::Log },
        ParamSpec { "Shape", "", 0.0f, 5.0f, 0.0f, ParamScale::Choice, kShapeNames },
        ParamSpec { "Rate", "Hz", 0.05f, 15.0f, 1.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new FilterBlock()); },
    kFilterParamSync,
    kFilterParamRate,
    true,
};

const BlockDescriptor kRobotFilterBlockDescriptor = {
    "robotfilter",
    "Robot Filter",
    Category::Filter,
    kRobotParamCount,
    {
        ParamSpec { "Type", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kRobotTypeNames },
        ParamSpec { "Source", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kRobotSourceNames },
        ParamSpec { "Low", "Hz", 60.0f, 8000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "High", "Hz", 200.0f, 12000.0f, 3000.0f, ParamScale::Log },
        ParamSpec { "Resonance", "", 0.5f, 15.0f, 6.0f, ParamScale::Log },
        ParamSpec { "Rate", "Hz", 0.5f, 30.0f, 8.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Glide", "%", 0.0f, 100.0f, 10.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new RobotFilterBlock()); },
    kRobotParamSync,
    kRobotParamRate,
    true,
};

} // namespace lunarrig
