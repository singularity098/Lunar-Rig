// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lunarrig {

// Turns down the bursts of noise a single coil picks up at the same points of every mains cycle (a dimmer's or a
// power supply's switching: brief, never the same twice, so they can't be learnt and subtracted like the hum).
//
// Above a split, it learns while quiet how much noise each point of the mains cycle carries (the HumCanceller says
// where in the cycle it is, and when it's quiet). At a point that carries more than the cycle's quieter part, the band
// above the split is turned down to bring it to that level, as far as what's playing allows: the band's level over the
// last cycle, less the noise, counts as signal, so under a note the gain stays at 1, and over a quiet tail or between
// notes the bursts come down to the hiss around them. The rest of the cycle, and everything under the split, goes
// through untouched (the bands add back to exactly the input).
//
// Real-time safe after prepare(): process() doesn't allocate.
class BurstSuppressor {
public:
    static constexpr int kBins = 128;

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fSplit.setLowPass(sampleRate, std::min(kSplitHz, 0.4 * sampleRate));
        fRing.assign(static_cast<size_t>(sampleRate / 45.0) + 4, 0.0f);
        fLearnRate = static_cast<float>(kBins / (kLearnTime * sampleRate));
        fGainCoef = static_cast<float>(std::exp(-1.0 / (kGainTime * sampleRate)));
        reset();
    }

    void setAmount(float amount) { fAmount = std::clamp(amount, 0.0f, 1.0f); }

    // Hold: keep the profile as it is
    void setHold(bool hold) { fHold = hold; }

    // RT. phase: where in the mains cycle (0..1); period: its length in samples; learn: how quiet it is (0..1);
    // locked: whether the phase is known (while the HumCanceller searches for it, nothing is learnt or turned down)
    float process(float x, double phase, double period, float learn, bool locked = true)
    {
        const float low = fSplit.process(x);
        const float high = x - low;
        const float hp = high * high;

        // the band's level over the last cycle
        const int size = static_cast<int>(fRing.size());
        const int length = std::clamp(static_cast<int>(period + 0.5), 1, size - 1);
        if (length != fLength)
        {
            fLength = length;
            fSum = 0.0;
            for (int m = 0; m < length; ++m)
            {
                const float v = fRing[(fPos - m + size) % size];
                fSum += double(v) * v;
            }
        }
        if (++fPos >= size)
            fPos = 0;
        const float leaving = fRing[(fPos - length + size) % size];
        fSum += double(hp) - double(leaving) * leaving;
        fRing[fPos] = high;
        if (fPos == 0)
        {
            fSum = 0.0;
            for (int m = 0; m < length; ++m)
            {
                const float v = fRing[(fPos - m + size) % size];
                fSum += double(v) * v;
            }
        }
        const float level = static_cast<float>(std::max(fSum, 0.0) / length);

        // the noise at this point of the cycle
        const double pos = phase * kBins;
        int i = static_cast<int>(pos);
        const float t = static_cast<float>(pos - i);
        i = std::clamp(i, 0, kBins - 1);
        const int j = i + 1 >= kBins ? 0 : i + 1;
        if (learn >= 0.99f && locked && !fHold)
        {
            fProfile[i] += fLearnRate * (1.0f - t) * (hp - fProfile[i]);
            fProfile[j] += fLearnRate * t * (hp - fProfile[j]);
        }
        const float noise = fProfile[i] + t * (fProfile[j] - fProfile[i]);
        if (phase < fLastPhase)
            measure();
        fLastPhase = phase;

        // bring it down to the quieter part's level, allowing for what's playing
        // (only what stands kMargin above it: plain hiss, a little uneven, is left alone)
        const float signal = std::max(level - fMean, 0.0f);
        float g = 1.0f;
        if (locked && noise > kMargin * fBase)
            g = std::sqrt((signal + fBase) / (signal + fBase + noise - kMargin * fBase));
        g = 1.0f - fAmount * (1.0f - std::max(g, kMinGain));
        fGain = g + (fGain - g) * fGainCoef;
        return low + fGain * high;
    }

    void reset()
    {
        std::fill(std::begin(fProfile), std::end(fProfile), 0.0f);
        std::fill(fRing.begin(), fRing.end(), 0.0f);
        fSplit.reset();
        fPos = 0;
        fLength = 0;
        fSum = 0.0;
        fMean = fBase = 0.0f;
        fGain = 1.0f;
        fLastPhase = 0.0;
    }

    // RT. The profile (kBins points of the cycle from phase 0), to save and load
    void saveProfile(float* profile) const { std::copy(std::begin(fProfile), std::end(fProfile), profile); }
    void loadProfile(const float* profile)
    {
        for (int b = 0; b < kBins; ++b)
            fProfile[b] = std::isfinite(profile[b]) ? std::clamp(profile[b], 0.0f, 1.0f) : 0.0f;
        measure();
    }

    // The noise at each point of the cycle against the quieter part's (for tests)
    float peakToBase() const { return fBase > 0.0f ? fPeak / fBase : 1.0f; }
    float gain() const { return fGain; }

private:
    static constexpr double kSplitHz = 2000.0;
    static constexpr double kLearnTime = 1.0;    // s, for each point of the cycle
    static constexpr double kGainTime = 0.00003; // s
    static constexpr float kMinGain = 0.1f;      // -20 dB at most
    static constexpr float kMargin = 2.0f;       // how far above the quieter part a point must be to be turned down
    static constexpr int kBaseRank = kBins / 8;  // the quieter part of the cycle: its lowest eighth

    // once a cycle: the profile's mean and its quieter part
    void measure()
    {
        float sorted[kBins];
        double sum = 0.0;
        float peak = 0.0f;
        for (int b = 0; b < kBins; ++b)
        {
            sorted[b] = fProfile[b];
            sum += fProfile[b];
            peak = std::max(peak, fProfile[b]);
        }
        std::nth_element(sorted, sorted + kBaseRank, sorted + kBins);
        fBase = sorted[kBaseRank];
        fMean = static_cast<float>(sum / kBins);
        fPeak = peak;
    }

    double fSampleRate = 48000.0;
    Biquad fSplit;
    std::vector<float> fRing;
    int fPos = 0, fLength = 0;
    double fSum = 0.0;
    float fProfile[kBins] = {};
    float fLearnRate = 0.0f, fGainCoef = 0.0f;
    float fMean = 0.0f, fBase = 0.0f, fPeak = 0.0f;
    float fGain = 1.0f, fAmount = 1.0f;
    double fLastPhase = 0.0;
    bool fHold = false;
};

} // namespace lunarrig
