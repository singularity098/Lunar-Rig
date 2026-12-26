// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

// What the modulation pedals share: the Flanger's line and the Phaser's chain (the Modulation Sweeper has both), their
// mix, and what lets a type or a tone change without a click. docs/Architecture.md 4.11, "The Modulation pedals,
// reviewed".

// A resonance's headroom: only what's fed back meets it, so an effect without feedback stays clean
constexpr float kResonanceHeadroom = 0.8f;

inline float limitResonance(float x)
{
    return kResonanceHeadroom * shaper::medium(x * (1.0f / kResonanceHeadroom));
}

// Mixes an effect whose notches come from dry and wet cancelling: equal parts at 50%, where they're deepest. As loud
// at any Mix and Feedback, by what broadband sound gains from it.
//
// Below zero Feedback turns the wet side over as well as what's fed back, as the odd/even switch of a flanger does.
// With the feedback alone turned over, its peaks grow right where the mix has its notches, and around -60% the two
// cancel out and nothing is left of the effect. The lows stay out of it, and a phaser's highs, or they'd be gone: there
// the two sides of the mix are the same.
class NotchMix {
public:
    enum class Effect { Flanger, Phaser };

    void prepare(double sampleRate, Effect effect)
    {
        fKeepHighs = effect == Effect::Phaser;
        for (OnePole& filter : fLows)
            filter.setLowPass(sampleRate, kKeepLowsHz);
        for (OnePole& filter : fHighs)
            filter.setLowPass(sampleRate, kKeepHighsHz);
        reset();
    }

    void reset()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fLows[ch].reset();
            fHighs[ch].reset();
        }
    }

    // Once a sample, before its channels
    void set(float mix, float feedback)
    {
        const float turned = std::clamp(-feedback / kTurnOver, 0.0f, 1.0f); // glides as Feedback goes through zero
        const float wet = mix * (1.0f - (1.0f - kTurnedWet) * turned);
        // (a phaser's feedback is kept off the lows and the highs, so it adds less)
        const float loop = feedback * (fKeepHighs ? 0.92f : 1.0f);
        const float level = (1.0f + kMakeup * 4.0f * mix * (1.0f - mix))
                            / std::sqrt((1.0f - mix) * (1.0f - mix) + wet * wet / (1.0f - loop * loop));
        fDry = (1.0f - mix) * level;
        fWet = mix * level * (1.0f - turned);
        fTurned = -mix * kTurnedWet * level * turned;
    }

    // `fade`: the wet side's gain
    float process(int ch, float dry, float wet, float fade = 1.0f)
    {
        float turned = fLows[ch].highPass(wet);
        if (fKeepHighs)
            turned = fHighs[ch].lowPass(turned);
        return dry * fDry + (wet * fWet + turned * fTurned) * fade;
    }

private:
    static constexpr float kMakeup = 0.08f;       // for a guitar, whose loudest partials the notches sweep through
    static constexpr float kTurnOver = 0.02f;     // turned over from -2% down
    static constexpr float kTurnedWet = 0.8f;     // a little less of it then: a gentler comb
    static constexpr double kKeepLowsHz = 150.0;
    static constexpr double kKeepHighsHz = 5000.0;
    bool fKeepHighs = false;
    OnePole fLows[2], fHighs[2];
    float fDry = 1.0f, fWet = 0.0f, fTurned = 0.0f;
};

// A flanger's delay line: what comes out of it goes back in, up to its headroom, like a bucket brigade's
class FlangerLine {
public:
    // Non-RT
    void prepare(double sampleRate, double maxMs)
    {
        fLine.prepare(static_cast<size_t>(std::ceil(maxMs / 1000.0 * sampleRate)) + 4);
        fMaxDelay = static_cast<float>(fLine.capacity() - 4);
    }

    void reset() { fLine.reset(); }

    // `delay` in samples; returns what comes out of the line
    float process(float x, float delay, float feedback)
    {
        const float delayed = fLine.readFractional(std::clamp(delay, 1.5f, fMaxDelay));
        fLine.write(x + limitResonance(feedback * delayed));
        return delayed;
    }

private:
    DelayLine fLine;
    float fMaxDelay = 1.0f;
};

// A phaser's chain of first-order allpasses with feedback round it. The loop is solved with no delay in it, as in the
// circuit: a sample's delay there turned the phase of the highs enough for a resonance of its own at 6 to 10 kHz. The
// feedback is kept off the lows and the top (a coupling capacitor at one end, op-amps at the other): in the bass and
// the highs the chain doesn't turn the phase, and all of it would be boosted.
class PhaserChain {
public:
    static constexpr int kMaxStages = 12;

    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fHigh = integrator(kFeedbackLowHz);
        fLow = integrator(std::min(kFeedbackHighHz, 0.4 * sampleRate));
        reset();
    }

    void reset()
    {
        std::fill(std::begin(fState), std::end(fState), 0.0f);
        fLowState = fHighState = 0.0f;
    }

    // An allpass's coefficient for the frequency where it turns the phase by 90 degrees
    float coefficient(double hz) const
    {
        // tan(y), y from -pi/4: a continued fraction, right to a millionth, since this runs every sample
        const double y = M_PI * std::min(hz, 0.45 * fSampleRate) / fSampleRate - 0.25 * M_PI;
        const double y2 = y * y;
        return static_cast<float>(y * (945.0 + y2 * (y2 - 105.0)) / (945.0 + y2 * (15.0 * y2 - 420.0)));
    }

    // `a`: each stage's coefficient. Returns the end of the chain.
    float process(float x, const float* a, int stages, float feedback)
    {
        // the whole chain is gain * in + rest this sample, and the feedback's filters through * out + kept
        float gain = 1.0f, rest = 0.0f;
        for (int s = 0; s < stages; ++s)
        {
            rest = a[s] * rest + fState[s];
            gain *= a[s];
        }
        const float through = (1.0f - fHigh) * fLow;
        const float kept = (1.0f - fHigh) * ((1.0f - fLow) * fLowState - fHighState);
        const float out = (gain * (x + feedback * kept) + rest) / (1.0f - feedback * gain * through);

        float y = x + limitResonance(feedback * (through * out + kept));
        for (int s = 0; s < stages; ++s)
        {
            const float in = y;
            y = a[s] * in + fState[s];
            fState[s] = in - a[s] * y;
        }

        const float v = (y - fLowState) * fLow;
        const float low = v + fLowState;
        fLowState = low + v;
        const float w = (low - fHighState) * fHigh;
        fHighState += 2.0f * w;
        return y;
    }

private:
    static constexpr double kFeedbackLowHz = 90.0;
    static constexpr double kFeedbackHighHz = 5000.0;

    float integrator(double hz) const
    {
        const double g = std::tan(M_PI * hz / fSampleRate);
        return static_cast<float>(g / (1.0 + g));
    }

    double fSampleRate = 48000.0;
    float fState[kMaxStages] {};
    float fLow = 0.5f, fHigh = 0.01f;
    float fLowState = 0.0f, fHighState = 0.0f;
};

// Something that can't be glided (a type, a number of voices): the effect is faded out, changed and faded in again
template <typename T>
class FadedSwitch {
public:
    explicit FadedSwitch(T value) : fNow(value), fWanted(value) {}

    void prepare(double sampleRate) { fStep = static_cast<float>(1.0 / (kFadeSeconds * sampleRate)); }
    void set(T value) { fWanted = value; }

    void snap()
    {
        fNow = fWanted;
        fFade = 1.0f;
    }

    T now() const { return fNow; }

    // Once a sample, before now(): the effect's gain, 1 but around a change
    float next()
    {
        if (fNow == fWanted && fFade >= 1.0f)
            return 1.0f;
        if (fNow != fWanted)
        {
            fFade -= fStep;
            if (fFade <= 0.0f)
            {
                fFade = 0.0f;
                fNow = fWanted;
            }
        }
        else
        {
            fFade = std::min(1.0f, fFade + fStep);
        }
        return fFade * fFade * (3.0f - 2.0f * fFade);
    }

private:
    static constexpr double kFadeSeconds = 0.006;
    T fNow, fWanted;
    float fStep = 0.01f;
    float fFade = 1.0f;
};

// A one-pole low-pass Tone knob for two channels, off at the top of its range, that glides when it's turned
class GlidingTone {
public:
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fCoef.prepare(sampleRate);
        set(fHz);
        reset();
    }

    void set(float hz)
    {
        fHz = hz;
        const double cut = std::min<double>(hz, 0.49 * fSampleRate);
        fCoef.setTarget(hz >= kOffHz ? 0.0f : static_cast<float>(std::exp(-2.0 * M_PI * cut / fSampleRate)));
    }

    void snap() { fCoef.snap(fCoef.target()); }
    void reset() { fState[0] = fState[1] = 0.0f; }

    // Once a sample, before its channels
    void next() { fNow = fCoef.next(); }

    float process(int ch, float x)
    {
        fState[ch] = x + (fState[ch] - x) * fNow;
        return fState[ch];
    }

    static constexpr float kOffHz = 19900.0f;

private:
    double fSampleRate = 48000.0;
    float fHz = 20000.0f;
    Smoother fCoef;
    float fNow = 0.0f;
    float fState[2] {};
};

// A Dry Lows knob for two channels: what's under it passes by the effect, untouched and at full level, so a bass keeps its
// bottom under a chorus. The effect gets a 12 dB/octave high-pass and the low side is what that left out, so the two add up
// to the input. Off at the bottom of its range, where a slot saved before the knob was there has it.
class DryLows {
public:
    static constexpr float kOffHz = 20.0f, kTopHz = 800.0f;

    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fCoef.prepare(sampleRate, 0.05);
        fShare.prepare(sampleRate);
        set(fHz);
        reset();
    }

    void set(float hz)
    {
        fHz = hz;
        fCoef.setTarget(static_cast<float>(std::exp(-2.0 * M_PI * hz / fSampleRate)));
        fShare.setTarget(hz > kOffHz * 1.01f ? 1.0f : 0.0f);
    }

    void snap()
    {
        fCoef.snap(fCoef.target());
        fShare.snap(fShare.target());
    }
    void reset() { fState[0] = fState[1] = {}; }

    // Once a sample, before its channels
    void next()
    {
        fNow = fCoef.next();
        fHeld = fShare.next();
    }

    // Takes the lows out of x, for the effect, and returns them
    float take(int ch, float& x)
    {
        // (the filters run while it's off too, or their first moments would be heard when it's turned on)
        std::array<float, 2>& z = fState[ch];
        z[0] = x + (z[0] - x) * fNow;
        const float first = x - z[0];
        z[1] = first + (z[1] - first) * fNow;
        const float low = fHeld * (z[0] + z[1]);
        x -= low;
        return low;
    }

private:
    double fSampleRate = 48000.0;
    float fHz = kOffHz;
    Smoother fCoef, fShare;
    float fNow = 0.0f, fHeld = 0.0f;
    std::array<float, 2> fState[2] {};
};

} // namespace lunarrig
