// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"
#include "engine/TempoSync.hpp"
#include "engine/dsp/Biquad.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

// What the delay pedals share (2026-12-25; each had its own, with the same faults)

// Keeps runaway feedback bounded (below 1.0): linear up to 0.5, then a smooth tanh knee
inline float limitFeedback(float x)
{
    const float a = std::fabs(x);
    if (a <= 0.5f)
        return x;
    return std::copysign(0.5f + 0.5f * std::tanh(2.0f * (a - 0.5f)), x);
}

// A time knob in ms, or (synced) the note the same knob picks at `bpm`; one that doesn't fit in `maxMs` is halved
// until it does, so it stays on the beat
inline double echoMs(const ParamSpec& spec, float ms, bool sync, double bpm, double maxMs)
{
    return sync ? noteMs(timeNoteIndex(spec.toNormalized(ms)), bpm, maxMs) : std::min<double>(ms, maxMs);
}

// Where a delay is read, and how that place moves when its time changes. A small change glides, which bends the pitch
// a little, like an analog delay; one that would have to race there (over half speed: it sounded like a tape being
// spooled) fades across to the new time instead, at pitch. It comes to rest exactly on the target, on a whole sample,
// where a repeat is an exact copy: between two samples each repeat loses some highs (1 dB at 12 kHz, every time round).
class DelayTime {
public:
    static constexpr double kGlideSeconds = 0.12;
    static constexpr double kFadeSeconds = 0.03;
    static constexpr double kMaxBend = 0.5; // the fastest glide, in samples per sample

    // `reach`: the largest multiple of this time that's read (the Pattern Delay's eighth step: 8)
    void prepare(double sampleRate, double reach = 1.0)
    {
        fSampleRate = sampleRate;
        fCoef = 1.0 - std::exp(-1.0 / (kGlideSeconds * sampleRate));
        fJump = kMaxBend * kGlideSeconds * sampleRate / reach;
        fFadeLength = std::max(1, static_cast<int>(kFadeSeconds * sampleRate));
        fCos = static_cast<float>(std::cos(0.5 * M_PI / fFadeLength));
        fSin = static_cast<float>(std::sin(0.5 * M_PI / fFadeLength));
        snap();
    }

    void setMs(double ms)
    {
        const double samples = std::max(1.0, ms / 1000.0 * fSampleRate);
        // (below 10 ms a delay is a tuned comb, and the fraction is its tuning)
        fTarget = samples < 0.01 * fSampleRate ? samples : std::round(samples);
    }

    void snap()
    {
        fNow = fTarget;
        fFade = 0;
    }

    // Once a sample
    void advance()
    {
        if (fFade > 0)
        {
            --fFade;
            const float in = fIn * fCos + fOut * fSin;
            fOut = fOut * fCos - fIn * fSin;
            fIn = in;
            return;
        }
        const double gap = fTarget - fNow;
        if (gap == 0.0)
            return;
        if (std::fabs(gap) > fJump)
        {
            fBefore = fNow;
            fNow = fTarget;
            fFade = fFadeLength;
            fIn = 0.0f;
            fOut = 1.0f;
        }
        else if (std::fabs(gap) < 0.002)
            fNow = fTarget;
        else
            fNow += gap * fCoef;
    }

    // at(samples): the sound that long ago
    template <typename At>
    float read(At&& at) const
    {
        return fFade > 0 ? at(fNow) * fIn + at(fBefore) * fOut : at(fNow);
    }

    double now() const { return fNow; }
    double target() const { return fTarget; }

private:
    double fSampleRate = 48000.0;
    double fCoef = 1.0, fJump = 1.0;
    double fTarget = 1.0, fNow = 1.0, fBefore = 1.0;
    int fFade = 0, fFadeLength = 1;
    float fIn = 1.0f, fOut = 0.0f, fCos = 1.0f, fSin = 0.0f;
};

// What a repeat loses each time round: the Tone low-pass (off at the top of its knob) and a low cut for rumble. The
// knob glides, and switching it off and on again is a fade (the filter had stood still meanwhile, and clicked).
class RepeatTone {
public:
    static constexpr float kOffHz = 19900.0f;

    void prepare(double sampleRate, double lowCutHz)
    {
        fSampleRate = sampleRate;
        fLowCut.setHighPass(sampleRate, lowCutHz);
        fOpenCoef = static_cast<float>(1.0 - std::exp(-1.0 / (0.01 * sampleRate)));
        fGlide = 1.0 - std::exp(-kEvery / (0.02 * sampleRate));
        setTone(fKnob);
        snap();
    }

    void setTone(float hz)
    {
        fKnob = hz;
        fTarget = std::min<double>(hz, 0.45 * fSampleRate);
        fWantOpen = hz >= kOffHz ? 1.0f : 0.0f;
    }

    void snap()
    {
        fHz = fTarget;
        fOpen = fWantOpen;
        fLow.setLowPass(fSampleRate, fHz);
        fCount = 0;
    }

    void reset()
    {
        fLow.reset();
        fLowCut.reset();
        snap();
    }

    float process(float x)
    {
        if (fHz != fTarget && --fCount <= 0)
        {
            fCount = kEvery;
            fHz = std::fabs(fHz / fTarget - 1.0) < 1e-3 ? fTarget : fHz * std::pow(fTarget / fHz, fGlide);
            fLow.setLowPass(fSampleRate, fHz);
        }
        fOpen += (fWantOpen - fOpen) * fOpenCoef;
        x = fLowCut.process(x);
        const float low = fLow.process(x);
        return low + (x - low) * fOpen;
    }

private:
    static constexpr int kEvery = 16; // samples between two steps of the glide
    double fSampleRate = 48000.0;
    double fTarget = 6000.0, fHz = 6000.0, fGlide = 1.0;
    float fKnob = 6000.0f, fWantOpen = 0.0f, fOpen = 0.0f, fOpenCoef = 1.0f;
    int fCount = 0;
    Biquad fLow, fLowCut;
};

// A choice that can't change under a sounding echo (which effect it goes through, how many voices): turned down, changed,
// and turned up again, 15 ms in all
class Switchover {
public:
    void prepare(double sampleRate) { fStep = static_cast<float>(1.0 / (0.0075 * sampleRate)); }
    void want(int value) { fWanted = value; }
    void snap()
    {
        fValue = fWanted;
        fGain = 1.0f;
    }

    // Once a sample: the gain. The choice in force is value()
    float next()
    {
        if (fValue == fWanted)
            fGain = std::min(1.0f, fGain + fStep);
        else if ((fGain -= fStep) <= 0.0f)
        {
            fGain = 0.0f;
            fValue = fWanted;
        }
        return fGain;
    }

    int value() const { return fValue; }

private:
    int fValue = 0, fWanted = 0;
    float fGain = 1.0f, fStep = 1.0f;
};

} // namespace lunarrig
