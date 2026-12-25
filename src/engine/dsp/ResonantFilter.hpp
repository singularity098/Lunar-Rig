// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>

namespace lunarrig {

// The filter of an analog filter pedal: two integrators and a summer giving low-pass, band-pass and high-pass at
// once, 12 dB an octave (the Svf's structure, topology-preserving, so its cutoff can move every sample), with the
// diodes such a circuit has across its resonance. While the ringing is quiet the resonance is what Q says; as it
// nears full scale the diodes conduct and damp it, towards Q 0.7. So a high Q sings as a note dies away and
// never shoots out over a hard pick, where the plain filter turns a note 23 dB up at Q 15. The diodes' harmonics go
// through the integrators like everything else, so they fold back very little and no oversampling is needed.
class ResonantFilter {
public:
    struct Out {
        float low, band, high;
    };

    // One channel's integrators; the design serves both channels
    struct History {
        float z1 = 0.0f, z2 = 0.0f;
    };

    // `damping` is 1/Q. Safe to call every sample.
    void set(double sampleRate, double freq, float damping)
    {
        fG = std::tan(static_cast<float>(M_PI * std::clamp(freq, 1.0, 0.45 * sampleRate) / sampleRate));
        fLoop = 1.0f + fG * (fG + damping);
        fDamping = damping;
    }

    Out process(float x, History& h) const
    {
        // the band is where the first integrator, its input and the damping it causes agree: solved by Newton's
        // method from the answer without diodes. The left side only ever rises, so there's one answer.
        const float in = h.z1 + fG * (x - h.z2);
        float band = in / fLoop;
        for (int i = 0; i < 2; ++i)
        {
            const float u = band * band * (1.0f / (kLimit * kLimit)), d = 1.0f / (1.0f + u);
            const float diodes = kDiodes * u * d;
            band -= (band * (fLoop + fG * diodes) - in) / (fLoop + fG * kDiodes * u * (3.0f + u) * d * d);
        }
        const float up = band - h.z1; // what the first integrator gained: g times the high-pass
        const float low = h.z2 + fG * band;
        h.z1 = band + up;
        h.z2 = low + fG * band;
        const float u = band * band * (1.0f / (kLimit * kLimit));
        return { low, band, x - low - band * (fDamping + kDiodes * u / (1.0f + u)) };
    }

private:
    static constexpr float kLimit = 1.6f;  // the ringing's level where the diodes have half their say
    static constexpr float kDiodes = 1.4f; // the damping they add when they conduct fully
    float fG = 0.0f, fLoop = 1.0f, fDamping = 1.0f;
};

} // namespace lunarrig
