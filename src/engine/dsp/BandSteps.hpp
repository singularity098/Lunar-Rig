// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace lunarrig {

// Saws, pulses, staircases and triangles without aliasing: the waveform is written as it is, jumps and all, and every
// jump (or corner) is replaced by one with nothing above the audible range, a windowed sinc's step looked up in a table
// at the exact moment between two samples. That needs to see a few samples past the jump, so what comes out is kDelay
// samples late (a quarter of a millisecond). A jump costs 24 multiplications, and between jumps there's nothing to do.
// It folds 15 to 30 dB less back than Oscillator.hpp's two-sample polyBLEP: a saw at 440 Hz had its aliases 45 dB down,
// which a bright filter lets you hear as a rasp that isn't in tune.
//
// Flat to about 0.37 of the sample rate (17.8 kHz at 48); what's left above half of it folds to above 21 kHz.
class BandSteps {
public:
    static constexpr int kDelay = 12;

    void reset()
    {
        fLine.fill(0.0f);
        fPos = 0;
    }

    // The waveform jumps by `height`, `since` samples (0..1) before the sample about to be written
    void step(float height, double since) { add(table().step, height, since); }

    // Its slope changes by `slope` per sample there
    void corner(float slope, double since) { add(table().corner, slope, since); }

    // Writes the waveform's next sample, jumps and corners included; returns the one kDelay before, made smooth
    float next(float wave)
    {
        fLine[(fPos + kDelay) & kMask] += wave;
        const float out = fLine[fPos];
        fLine[fPos] = 0.0f;
        fPos = (fPos + 1) & kMask;
        return out;
    }

    // Non-RT: builds the tables (once), for prepare()
    static void warm() { table(); }

private:
    static constexpr int kTaps = 2 * kDelay, kPhases = 128;
    static constexpr size_t kSize = 32, kMask = kSize - 1;

    using Rows = std::array<std::array<float, kTaps>, kPhases + 1>;

    struct Tables {
        Rows step {}, corner {}; // [the jump's place between two samples][sample]

        Tables()
        {
            // the windowed sinc's integral (the step) and its integral (the ramp), finely, from -kDelay to kDelay
            constexpr int fine = kPhases * 8, count = kTaps * fine;
            constexpr double cutoff = 0.455, beta = 8.5;
            const auto bessel = [](double x) {
                double sum = 1.0, term = 1.0;
                for (int k = 1; k < 40; ++k)
                {
                    term *= 0.25 * x * x / (k * k);
                    sum += term;
                }
                return sum;
            };
            const auto impulse = [&](double x) {
                const double w = x / kDelay, z = 2.0 * M_PI * cutoff * x;
                return (std::fabs(z) < 1e-9 ? 1.0 : std::sin(z) / z) * bessel(beta * std::sqrt(std::max(0.0, 1.0 - w * w)));
            };
            double total = 0.0;
            for (int i = 0; i < count; ++i)
                total += impulse((i + 0.5) / fine - kDelay);
            double s = 0.0, r = 0.0; // up to the point under way
            int at = 0;
            for (int tap = 0; tap < kTaps; ++tap)
                for (int phase = 0; phase < kPhases; ++phase)
                {
                    const double x = static_cast<double>(tap) - kDelay + static_cast<double>(phase) / kPhases;
                    const auto p = static_cast<size_t>(phase), t = static_cast<size_t>(tap);
                    step[p][t] = static_cast<float>(s - (x >= 0.0 ? 1.0 : 0.0));
                    corner[p][t] = static_cast<float>(r - std::max(0.0, x));
                    for (int i = 0; i < fine / kPhases; ++i, ++at)
                    {
                        const double rise = impulse((at + 0.5) / fine - kDelay) / total;
                        r += (s + 0.5 * rise) / fine;
                        s += rise;
                    }
                }
            // (a whole sample on is the next sample's row 0; at the jump itself the waveform is still before it)
            for (int tap = 0; tap < kTaps; ++tap)
            {
                const auto t = static_cast<size_t>(tap);
                const bool last = tap == kTaps - 1;
                step[kPhases][t] = last ? 0.0f : step[0][t + 1] + (tap == kDelay - 1 ? 1.0f : 0.0f);
                corner[kPhases][t] = last ? 0.0f : corner[0][t + 1];
            }
        }
    };

    static const Tables& table()
    {
        static const Tables tables;
        return tables;
    }

    void add(const Rows& rows, float amount, double since)
    {
        const auto x = static_cast<float>(std::clamp(since, 0.0, 1.0) * kPhases);
        const int phase = std::min(static_cast<int>(x), kPhases - 1);
        const float frac = x - static_cast<float>(phase);
        const auto &a = rows[static_cast<size_t>(phase)], &b = rows[static_cast<size_t>(phase) + 1];
        for (size_t tap = 0; tap < kTaps; ++tap)
            fLine[(fPos + tap) & kMask] += amount * (a[tap] + (b[tap] - a[tap]) * frac);
    }

    std::array<float, kSize> fLine {};
    size_t fPos = 0;
};

// The oscillators on them. Phases run 0..1; dt is the phase step per sample (at most 0.5). Each moves the phase on a
// sample, tells `out` of its jumps and returns the waveform's value there (times `gain`), for out.next().

inline float stepSaw(double& phase, double dt, BandSteps& out, float gain = 1.0f)
{
    phase += dt;
    if (phase >= 1.0)
    {
        phase -= 1.0;
        out.step(-2.0f * gain, phase / dt);
    }
    return static_cast<float>(2.0 * phase - 1.0) * gain;
}

// High for `width` of the cycle
inline float stepPulse(double& phase, double dt, double width, BandSteps& out, float gain = 1.0f)
{
    const bool high = phase < width;
    phase += dt;
    if (phase >= 1.0)
    {
        if (high)
            out.step(-2.0f * gain, (phase - width) / dt);
        phase -= 1.0;
        out.step(2.0f * gain, phase / dt);
        if (phase >= width)
            out.step(-2.0f * gain, (phase - width) / dt);
    }
    else if (high && phase >= width)
    {
        out.step(-2.0f * gain, (phase - width) / dt);
    }
    return phase < width ? gain : -gain;
}

inline float stepTriangle(double& phase, double dt, BandSteps& out, float gain = 1.0f)
{
    const auto slope = static_cast<float>(4.0 * dt) * gain;
    const bool rising = phase < 0.5;
    phase += dt;
    if (rising && phase >= 0.5)
        out.corner(-2.0f * slope, (phase - 0.5) / dt);
    if (phase >= 1.0)
    {
        phase -= 1.0;
        out.corner(2.0f * slope, phase / dt);
    }
    return static_cast<float>(phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase) * gain;
}

} // namespace lunarrig
