// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/ResonantFilter.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

// What the synths are built from besides TrackedSynth (2026-12-25; the oscillators are dsp/BandSteps.hpp's)

// A filter's cutoff for its knob's, opened by how you play (Note::play): `amount` of five octaves at a hard pick, less
// for a softer one and as the note dies away. Measured against your own hard picks: against full scale, a guitar straight
// into an interface opened a third of it.
inline double openedCutoff(double cutoff, float amount, float play, double sampleRate, double ceiling = 0.45)
{
    return std::min(cutoff * std::exp2(amount * 5.0f * std::min(1.0f, play)), ceiling * sampleRate);
}

// The coefficient of a one-pole's step towards its target
inline float follow(double sampleRate, double ms) { return 1.0f - static_cast<float>(std::exp(-1000.0 / (std::max(0.001, ms) * sampleRate))); }

// The low-pass of an analog synth: the ResonantFilter, whose peak sings but never runs away, at an even loudness whatever the
// Resonance (with the plain filter a note was 16 dB louder at the top of the knob)
class SynthFilter {
public:
    void set(double sampleRate, double cutoff, float q)
    {
        if (q != fQ)
        {
            fQ = q;
            fGain = 1.1f * std::pow(1.0f + 0.35f * q * q, -0.1f);
        }
        fFilter.set(sampleRate, cutoff, 1.0f / q);
    }

    float process(float x, ResonantFilter::History& history) const { return fFilter.process(x, history).low * fGain; }

private:
    ResonantFilter fFilter;
    float fQ = 0.0f, fGain = 1.0f;
};

// Two samples made at twice the rate, brought down to one
class Halve {
public:
    void prepare() { fChains.setCoefs(halfband::design<8>(0.05)); }
    void reset() { fChains.reset(); }

    // `first`, then `second`
    float process(float first, float second)
    {
        fChains.process(second, first);
        return 0.5f * (first + second);
    }

private:
    halfband::Chains<8> fChains;
};

} // namespace lunarrig
