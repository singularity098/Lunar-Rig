// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lunarrig {

// Reads between samples with a windowed sinc (Kaiser, 32 taps), for the CapoShifter's moving taps (2026-12-24; they
// were four-point Hermite curves, which lost highs and folded some back as tones that move the wrong way).
//
// Flat to 19 kHz at 48 kHz with everything else 80 dB down. Read faster than it was written (shifting up), what would
// end up over half the sample rate is filtered out first: a kernel for each quarter of an octave up to three octaves.
class SincReader {
public:
    static constexpr int kTaps = 32;
    static constexpr int kHalf = kTaps / 2; // the samples it needs after the point it reads
    static constexpr int kPhases = 128;
    static constexpr int kKernels = 13;     // for ratios up to 2^((k) / 4)

    using Kernel = std::vector<float>;      // (kPhases + 1) x kTaps

    // Non-RT (the tables are made the first time and shared)
    void prepare()
    {
        static const std::array<Kernel, kKernels> kernels = make();
        fKernels = &kernels;
        setRatio(1.0);
    }

    // RT
    void setRatio(double ratio)
    {
        if (fKernels == nullptr)
            return;
        const int k = ratio <= 1.0 ? 0 : static_cast<int>(std::ceil(4.0 * std::log2(ratio) - 1e-6));
        fKernel = (*fKernels)[static_cast<size_t>(std::clamp(k, 0, kKernels - 1))].data();
    }

    // The value `fraction` (0..1) of the way from from[kHalf - 1] to from[kHalf]
    float read(const float* from, float fraction) const
    {
        const float at = fraction * kPhases;
        const int phase = std::min(static_cast<int>(at), kPhases - 1);
        const float t = at - static_cast<float>(phase);
        const float* const a = fKernel + phase * kTaps;
        const float* const b = a + kTaps;
        // (eight sums side by side, so it's vectorized without fast-math)
        float sum[8] = {};
        for (int i = 0; i < kTaps; i += 8)
            for (int l = 0; l < 8; ++l)
                sum[l] += from[i + l] * (a[i + l] + t * (b[i + l] - a[i + l]));
        return (sum[0] + sum[4]) + (sum[1] + sum[5]) + ((sum[2] + sum[6]) + (sum[3] + sum[7]));
    }

private:
    static double bessel(double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
            term *= (0.5 * x / k) * (0.5 * x / k);
            sum += term;
        }
        return sum;
    }

    static std::array<Kernel, kKernels> make()
    {
        constexpr double kBeta = 8.0;
        std::array<Kernel, kKernels> kernels;
        for (int k = 0; k < kKernels; ++k)
        {
            // (a little over what fits: its edge is wide, and a guitar has next to nothing up there)
            const double cutoff = std::min(1.0, std::exp2(-0.25 * k) + 0.06);
            Kernel& kernel = kernels[static_cast<size_t>(k)];
            kernel.resize(static_cast<size_t>((kPhases + 1) * kTaps));
            for (int p = 0; p <= kPhases; ++p)
            {
                double sum = 0.0;
                float* const row = kernel.data() + p * kTaps;
                for (int i = 0; i < kTaps; ++i)
                {
                    const double x = i - (kHalf - 1) - static_cast<double>(p) / kPhases;
                    const double edge = std::max(0.0, 1.0 - (x / kHalf) * (x / kHalf));
                    const double sinc = std::fabs(x) < 1e-9 ? 1.0 : std::sin(M_PI * cutoff * x) / (M_PI * cutoff * x);
                    const double value = sinc * bessel(kBeta * std::sqrt(edge));
                    row[i] = static_cast<float>(value);
                    sum += value;
                }
                for (int i = 0; i < kTaps; ++i)
                    row[i] = static_cast<float>(row[i] / sum);
            }
        }
        return kernels;
    }

    const std::array<Kernel, kKernels>* fKernels = nullptr;
    const float* fKernel = nullptr;
};

} // namespace lunarrig
