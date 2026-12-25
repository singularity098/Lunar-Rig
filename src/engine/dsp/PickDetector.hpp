// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lunarrig {

// The last millisecond's energy against the loudest millisecond of the 40 ms before it (longer than the longest string's
// period, whose edge comes round once each)
class Burst {
public:
    static constexpr int kMemory = 40;         // milliseconds
    static constexpr int kSkip = 2;            // ... up to so many before now

    // Non-RT
    void prepare(double sampleRate)
    {
        fSquares.assign(static_cast<size_t>(std::max(1, static_cast<int>(std::lround(0.001 * sampleRate)))), 0.0f);
        reset();
    }

    // RT
    void reset()
    {
        std::fill(fSquares.begin(), fSquares.end(), 0.0f);
        fPeaks.fill(0.0f);
        fAt = 0;
        fSum = 0.0;
        fEnergy = fPeak = fBefore = 0.0f;
        fNewest = 0;
    }

    void process(float x)
    {
        const float square = x * x;
        fSum += static_cast<double>(square) - fSquares[fAt];
        fSquares[fAt] = square;
        fEnergy = std::max(0.0f, static_cast<float>(fSum)) / static_cast<float>(fSquares.size());
        fPeak = std::max(fPeak, fEnergy);
        if (++fAt < fSquares.size())
            return;
        // a millisecond is over: its peak goes into the memory (and the sum is made afresh, so no error stays in it)
        fAt = 0;
        fSum = 0.0;
        for (const float s : fSquares)
            fSum += s;
        constexpr int size = kMemory + kSkip;
        fNewest = (fNewest + 1) % size;
        fPeaks[static_cast<size_t>(fNewest)] = fPeak;
        fPeak = 0.0f;
        fBefore = 0.0f;
        for (int k = kSkip - 1; k < size; ++k)
            fBefore = std::max(fBefore, fPeaks[static_cast<size_t>((fNewest - k + 2 * size) % size)]);
    }

    float energy() const { return fEnergy; }
    float before() const { return fBefore; }

private:
    std::vector<float> fSquares; // the last millisecond's
    std::array<float, kMemory + kSkip> fPeaks {}; // the loudest moment of each millisecond before
    double fSum = 0.0;
    float fEnergy = 0.0f, fPeak = 0.0f, fBefore = 0.0f;
    size_t fAt = 0;
    int fNewest = 0;
};

// What the last 40 ms of the sound don't foretell of the next sample: a linear predictor's error. Ringing strings go on as
// they were, however bright; a pick is news.
class Surprise {
public:
    static constexpr int kOrder = 20;
    static constexpr double kHeardMs = 40.0; // what it's fitted to
    static constexpr double kFitMs = 4.0;    // ... and how often
    static constexpr float kEmphasis = 0.9f; // (the highs lifted first, or the fit is all about the lows)

    // Non-RT
    void prepare(double sampleRate)
    {
        fHeard = std::max(4 * kOrder, static_cast<int>(kHeardMs * 0.001 * sampleRate));
        fEvery = std::max(1, static_cast<int>(kFitMs * 0.001 * sampleRate));
        fPast.assign(static_cast<size_t>(2 * fHeard), 0.0f);
        fWindowed.assign(static_cast<size_t>(fHeard), 0.0f);
        fWindow.resize(static_cast<size_t>(fHeard));
        for (int i = 0; i < fHeard; ++i)
            fWindow[static_cast<size_t>(i)] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 0.5) / fHeard));
        reset();
    }

    // RT
    void reset()
    {
        std::fill(fPast.begin(), fPast.end(), 0.0f);
        fWeights.fill(0.0f);
        fAt = 0;
        fCount = 0;
        fLast = 0.0f;
    }

    float process(float x)
    {
        const float lifted = x - kEmphasis * fLast;
        fLast = x;
        // (the past is kept twice, so that any stretch of it is in one piece, the oldest first)
        const float* const before = fPast.data() + fAt + fHeard - kOrder;
        float foretold = 0.0f;
        for (int k = 0; k < kOrder; ++k)
            foretold += fWeights[static_cast<size_t>(k)] * before[k];
        fPast[static_cast<size_t>(fAt)] = fPast[static_cast<size_t>(fAt + fHeard)] = lifted;
        fAt = fAt + 1 < fHeard ? fAt + 1 : 0;
        if (++fCount >= fEvery)
        {
            fCount = 0;
            fit();
        }
        return lifted - foretold;
    }

private:
    // Levinson's recursion on the autocorrelation
    void fit()
    {
        const float* const past = fPast.data() + fAt;
        for (int i = 0; i < fHeard; ++i)
            fWindowed[static_cast<size_t>(i)] = past[i] * fWindow[static_cast<size_t>(i)];
        std::array<double, kOrder + 1> alike;
        for (int k = 0; k <= kOrder; ++k)
            alike[static_cast<size_t>(k)] = product(fWindowed.data() + k, fWindowed.data(), fHeard - k);
        std::array<double, kOrder + 1> a {}, next {};
        a[0] = 1.0;
        double left = alike[0] * 1.0001 + 1e-12;
        for (size_t m = 1; m <= kOrder; ++m)
        {
            double sum = alike[m];
            for (size_t k = 1; k < m; ++k)
                sum += a[k] * alike[m - k];
            const double turn = -sum / left;
            next = a;
            for (size_t k = 1; k < m; ++k)
                next[k] = a[k] + turn * a[m - k];
            next[m] = turn;
            a = next;
            left *= 1.0 - turn * turn;
            if (!(left > 0.0))
                break; // (rounding: what it has is as good as it gets)
        }
        for (size_t k = 0; k < kOrder; ++k)
        {
            const auto weight = static_cast<float>(-a[kOrder - k]);
            fWeights[k] = std::isfinite(weight) ? weight : 0.0f;
        }
    }

    // (in lanes, which compilers turn into vector code; a plain sum they may not)
    static double product(const float* x, const float* y, int count)
    {
        constexpr int kLanes = 16;
        float sums[kLanes] = {};
        int k = 0;
        for (; k + kLanes <= count; k += kLanes)
            for (int l = 0; l < kLanes; ++l)
                sums[l] += x[k + l] * y[k + l];
        double sum = 0.0;
        for (; k < count; ++k)
            sum += static_cast<double>(x[k]) * y[k];
        for (const float s : sums)
            sum += s;
        return sum;
    }

    std::vector<float> fPast, fWindow, fWindowed;
    std::array<float, kOrder> fWeights {}; // the oldest sample's first
    float fLast = 0.0f;
    int fHeard = 1920, fEvery = 192, fAt = 0, fCount = 0;
};

// Picks, as soon as they can be told, also over strings still ringing (for the CapoShifter, 2026-12-24).
//
// A pick is a burst above 3 kHz, where a ringing string has died down already: twice the energy of the 40 ms before. On 8
// minutes of the owner's recordings it finds 350 of 446 picked notes a millisecond in; the one before it, a jump of 10 dB
// in the waveform's slope, found 147.
//
// What it missed was fast picking, each pick little louder up there than the one before, still inside those 40 ms. So a
// keen one (the CapoShifter's, 2026-12-25) also takes a smaller burst if the sound around it is news (Surprise): the two
// together must have jumped as much. It needs the news sooner after a pick too, when a low string's second edge can be
// brighter than its first. docs/Architecture.md, decisions log 111.
class PickDetector {
public:
    static constexpr double kHighPassHz = 3000.0;
    static constexpr float kJump = 2.0f;       // in energy
    static constexpr float kFloor = 3e-9f;     // -85 dBFS up there: quieter is no pick
    static constexpr double kHoldMs = 20.0;    // the shortest time between two

    static constexpr double kKeenHoldMs = 12.0; // ... if the second is news (a pick touches the string, then lets it go)
    static constexpr float kKeenJump = 3.2f;    // the burst's times the surprise's
    static constexpr float kKeenFloor = 1e-9f;

    // Non-RT
    void prepare(double sampleRate, bool keen = false)
    {
        fHighPass.setHighPass(sampleRate, std::min(kHighPassHz, 0.4 * sampleRate));
        fHighs.prepare(sampleRate);
        fKeen = keen;
        if (fKeen)
        {
            fSurprise.prepare(sampleRate);
            fNews.prepare(sampleRate);
        }
        fHoldFor = static_cast<int>(kHoldMs * 0.001 * sampleRate);
        fKeenHoldFor = static_cast<int>(kKeenHoldMs * 0.001 * sampleRate);
        reset();
    }

    // RT
    void reset()
    {
        fHighPass.reset();
        fHighs.reset();
        if (fKeen)
        {
            fSurprise.reset();
            fNews.reset();
        }
        fSince = fHoldFor;
    }

    // What the highs of a pick that's told by its surprise must have done at least (in energy)
    void setLeastRise(float rise) { fLeastRise = rise; }

    // Whether a pick is found at this sample
    bool process(float x)
    {
        // (a bad sample would stay in the filters)
        x = x > -1e4f && x < 1e4f ? x : 0.0f;
        fHighs.process(fHighPass.process(x));
        if (fKeen)
            fNews.process(fSurprise.process(x));
        fSince = std::min(fSince + 1, fHoldFor + 1);
        const float energy = fHighs.energy(), before = fHighs.before();
        const bool burst = fSince > fHoldFor && energy > kFloor && energy > kJump * before;
        if (!burst && !(fKeen && fSince > fKeenHoldFor && news(energy, before)))
            return false;
        fSince = 0;
        return true;
    }

private:
    bool news(float energy, float before) const
    {
        return energy > kKeenFloor && energy >= fLeastRise * before && fNews.energy() > std::max(kKeenFloor, fNews.before())
               && static_cast<double>(energy) * fNews.energy() > static_cast<double>(kKeenJump) * before * fNews.before();
    }

    Biquad fHighPass;
    Burst fHighs, fNews;
    Surprise fSurprise;
    bool fKeen = false;
    float fLeastRise = 1.0f;
    int fSince = 0, fHoldFor = 960, fKeenHoldFor = 576; // (since the last one, in samples)
};

} // namespace lunarrig
