// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"

#include <array>
#include <cmath>
#include <cstdint>

namespace lunarrig {

// The turn a first-order allpass gives: half a turn under hz, none over it, a quarter at it. That's a Q 0.5 high-pass's
// phase, and close to a steeper one's; upside down it's a low-pass's.
class HalfTurn {
public:
    void reset() { fIn = fOut = 0.0; }

    void set(double sampleRate, double hz)
    {
        const double t = std::tan(M_PI * hz / sampleRate);
        fPhase = (1.0 - t) / (1.0 + t);
    }

    float process(float x)
    {
        const double y = fPhase * (x + fOut) - fIn;
        fIn = x;
        fOut = y;
        return static_cast<float>(y);
    }

private:
    double fPhase = 0.0, fIn = 0.0, fOut = 0.0;
};

// The Oversampler4x's delay, 4.4 samples, for a dry signal that doesn't go through one
class OversamplerDelay {
public:
    void reset()
    {
        fLine.fill(0.0f);
        fIn = fOut = 0.0f;
    }

    float process(float x)
    {
        const float four = fLine[fPos];
        fLine[fPos] = x;
        fPos = (fPos + 1) & 3u;
        const float y = kFraction * (four - fOut) + fIn;
        fIn = four;
        fOut = y;
        return y;
    }

private:
    static constexpr float kFraction = 0.6f / 1.4f; // a first-order allpass that delays by 0.4 samples
    std::array<float, 4> fLine {};
    uint32_t fPos = 0;
    float fIn = 0.0f, fOut = 0.0f;
};

// The clean side of a blend. The driven side comes out a few samples late (the oversampling) and its filters turn its
// phase, by half a turn at the ends of the bass's range: mixed with the untouched bass, the two cancel there (low E lost
// 13 dB at Blend 50%, and there was a hole at 2.5 to 4 kHz). So the driven side's filters are of the kinds an allpass can
// follow (a Q 0.5 high-pass, Linkwitz-Riley low-passes), and the clean side is given the same delay and the same turns: it
// stays flat, and at every setting of the blend the two add up.
class CleanPath {
public:
    void reset()
    {
        fLate.reset();
        fBottom.reset();
        fTop.reset();
    }

    // What the driven side has: a Q 0.5 high-pass at `highPassHz`, a Linkwitz-Riley low-pass at `lowPassHz`
    void match(double sampleRate, double highPassHz, double lowPassHz)
    {
        fBottom.set(sampleRate, highPassHz);
        fTop.setAllPass(sampleRate, lowPassHz);
    }

    float process(float x) { return fTop.process(bottom(late(x))); }
    float late(float x) { return fLate.process(x); }
    float bottom(float x) { return fBottom.process(x); }

private:
    OversamplerDelay fLate;
    HalfTurn fBottom;
    Biquad fTop;
};

} // namespace lunarrig
