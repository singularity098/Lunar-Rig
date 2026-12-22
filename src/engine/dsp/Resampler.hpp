// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lunarrig {

// Streaming sample-rate conversion between any two whole rates (48000 -> 96000, 44100 -> 48000, ...), for running a
// NAM model at the rate it was trained at.
//
// Output sample j sits at input position j * inRate / outRate - delay, tracked exactly in integers (no drift however
// long it runs). It's made from a Kaiser-windowed sinc centred there, read from a table with linear interpolation:
// kZeroCrossings each side at the lower rate's cutoff, kCutoff of its Nyquist. An output sample is made once every
// input sample under its kernel has been pushed, so with delay = halfWidth() output j appears as soon as input
// floor(j * inRate / outRate) has: the converter delays the signal by exactly `delay` input samples, no more.
//
// prepare() allocates; push(), pull() and reset() are real-time safe.
class Resampler {
public:
    static constexpr int kZeroCrossings = 12; // each side of the kernel, at the cutoff
    static constexpr int kPhases = 512;       // table entries per zero crossing
    static constexpr double kCutoff = 0.92;   // of the lower rate's Nyquist (44.2 kHz at 96 -> 48 kHz)
    static constexpr double kKaiserBeta = 8.0;

    // Half the kernel's width, in input samples: the least delay that lets pull() make each output sample at once
    static double halfWidth(uint32_t inRate, uint32_t outRate)
    {
        return kZeroCrossings / scale(inRate, outRate);
    }

    // Non-RT. maxPush: the most input samples pushed between two pulls that take everything they can.
    void prepare(uint32_t inRate, uint32_t outRate, double delay, uint32_t maxPush)
    {
        fIn = std::max<uint32_t>(inRate, 1);
        fOut = std::max<uint32_t>(outRate, 1);
        fScale = scale(fIn, fOut);
        fHalfWidth = halfWidth(fIn, fOut);
        fDelay = std::max(delay, 0.0);
        fDelayInt = static_cast<int64_t>(std::floor(fDelay));
        fDelayFrac = fDelay - static_cast<double>(fDelayInt);
        fKernel = table().data();

        // what a pull reaches back to: the kernel behind the oldest output position still due, plus what was pushed
        const size_t span = static_cast<size_t>(maxPush) + static_cast<size_t>(std::ceil(fDelay + 2.0 * fHalfWidth)) + 8;
        size_t size = 64;
        while (size < span)
            size *= 2;
        fRing.assign(size, 0.0f);
        fMask = size - 1;
        reset();
    }

    void reset()
    {
        std::fill(fRing.begin(), fRing.end(), 0.0f);
        fCount = 0;
        fBase = 0;
        fFrac = 0;
    }

    void push(const float* x, uint32_t n)
    {
        for (uint32_t i = 0; i < n; ++i)
            fRing[static_cast<size_t>(fCount + i) & fMask] = x[i];
        fCount += n;
    }

    // Makes the output samples whose kernel is all pushed, up to maxOut; returns how many
    uint32_t pull(float* out, uint32_t maxOut)
    {
        const float* kernel = fKernel;
        if (!kernel)
            return 0; // not prepared
        const double tableScale = fScale * kPhases;
        const int tableEnd = kZeroCrossings * kPhases;
        uint32_t made = 0;
        while (made < maxOut)
        {
            // the centre: fBase + fFrac / fOut - delay, as a whole part and a fraction in [0, 1)
            int64_t centre = fBase - fDelayInt;
            double frac = static_cast<double>(fFrac) / fOut - fDelayFrac;
            if (frac < 0.0)
            {
                frac += 1.0;
                --centre;
            }
            const int64_t last = centre + static_cast<int64_t>(std::floor(frac + fHalfWidth));
            if (last >= fCount)
                break;
            const int64_t first = centre + static_cast<int64_t>(std::ceil(frac - fHalfWidth));

            double sum = 0.0;
            for (int64_t i = first; i <= last; ++i)
            {
                const double x = std::abs(static_cast<double>(i - centre) - frac) * tableScale;
                const int index = static_cast<int>(x);
                if (index >= tableEnd)
                    continue;
                const double t = x - index;
                const double h = kernel[index] + (kernel[index + 1] - kernel[index]) * t;
                // before the first sample pushed is silence (the ring starts at zero, but may have wrapped since)
                const float sample = i < 0 ? 0.0f : fRing[static_cast<size_t>(i) & fMask];
                sum += h * sample;
            }
            out[made++] = static_cast<float>(sum * fScale);

            fFrac += fIn;
            fBase += static_cast<int64_t>(fFrac / fOut);
            fFrac %= fOut;
        }
        return made;
    }

private:
    // the cutoff, in cycles per input sample times two: 1 is the input's Nyquist
    static double scale(uint32_t inRate, uint32_t outRate)
    {
        const double ratio = static_cast<double>(std::max<uint32_t>(outRate, 1)) / std::max<uint32_t>(inRate, 1);
        return std::min(1.0, ratio) * kCutoff;
    }

    // sinc(x) times the Kaiser window, x in zero crossings from 0 to kZeroCrossings (one entry past it, zero, for
    // the interpolation). Made on first use, which prepare() is.
    static const std::vector<float>& table()
    {
        static const std::vector<float> kTable = [] {
            auto bessel0 = [](double x) {
                double sum = 1.0, term = 1.0;
                for (int k = 1; k < 50; ++k)
                {
                    term *= (x / (2.0 * k)) * (x / (2.0 * k));
                    sum += term;
                    if (term < 1e-12 * sum)
                        break;
                }
                return sum;
            };
            const int n = kZeroCrossings * kPhases;
            std::vector<float> values(static_cast<size_t>(n) + 2, 0.0f);
            const double norm = bessel0(kKaiserBeta);
            for (int i = 0; i <= n; ++i)
            {
                const double x = static_cast<double>(i) / kPhases;
                const double sinc = i == 0 ? 1.0 : std::sin(M_PI * x) / (M_PI * x);
                const double r = x / kZeroCrossings;
                const double window = bessel0(kKaiserBeta * std::sqrt(std::max(0.0, 1.0 - r * r))) / norm;
                values[static_cast<size_t>(i)] = static_cast<float>(sinc * window);
            }
            return values;
        }();
        return kTable;
    }

    std::vector<float> fRing;
    const float* fKernel = nullptr;
    size_t fMask = 0;
    int64_t fCount = 0; // input samples pushed
    int64_t fBase = 0;  // the next output's position: fBase + fFrac / fOut input samples (before the delay)
    uint64_t fFrac = 0;
    uint32_t fIn = 1, fOut = 1;
    double fScale = 1.0, fHalfWidth = 0.0;
    double fDelay = 0.0, fDelayFrac = 0.0;
    int64_t fDelayInt = 0;
};

} // namespace lunarrig
