// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Diffuser.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lunarrig {

// The reverbs' tank (Reverb, Shimmer, Bloom Reverb; 2026-12-24): a diffuser that turns every sound into a few hundred
// echoes within some milliseconds (dsp/Diffuser.hpp), then sixteen delay lines feeding each other.
//
// - The diffuser, because a tank alone builds up its density over a few hundred milliseconds, which is heard as flutter
//   at first.
// - The lines mix through a Hadamard matrix, every line equally into every other. (The tank before this one, Fdn.hpp,
//   uses a Householder matrix on eight, which mostly sends a line back into itself: each rang on its own, a metallic tail
//   whose level swung by 9 dB under a steady note.)
// - The decay is set for lows, mids and highs apart: each line's filter takes off exactly what its length should lose.
// - Each side listens to all sixteen lines, at places spread over their lengths, so the sound comes out evenly from the
//   start instead of waiting for the ends of the lines.
// - A few lines' lengths drift very slightly (Shape::driftMs), which keeps a long tail from settling into a pitch.
// - Every length change (setShape()) is a crossfade, so sizes can be turned while it rings.
//
// Judged by tests/ReverbTankTests.cpp: decay times per band, density, colour (how far a tail's spectrum is from
// noise's), steadiness. Real-time safe after prepare().
class ReverbTank {
public:
    static constexpr int kLines = 16;
    static constexpr int kChannels = Diffuser::kChannels;
    using Channels = Diffuser::Channels;

    struct Shape {
        double shortestMs = 40.0, longestMs = 110.0; // the lines' lengths, spread evenly (in ratio) between these
        double diffusionMs = 25.0;                   // how long the diffuser spreads a sound over
        double firstMs = 0.0;                        // where in the lines the sides start listening
        double driftMs = 0.0;                        // how far the drifting lines move, each way
        double driftHz = 0.5;

        bool operator==(const Shape&) const = default;
    };

    // Seconds to fall by 60 dB, at three frequencies
    struct Decay {
        double low = 2.0, mid = 2.0, high = 2.0;
        double lowHz = 200.0;   // the lows are below about here
        double highHz = 8000.0; // where `high` is measured; the highs fall off smoothly from `mid` to it

        bool operator==(const Decay&) const = default;
    };
    static constexpr double kMidHz = 1000.0;

    // Non-RT. The longest shape it will be given
    void prepare(double sampleRate, double maxLineMs, double maxDiffusionMs)
    {
        fSampleRate = sampleRate;
        fMaxLine = maxLineMs / 1000.0 * sampleRate;
        fLines.prepare(kLines, static_cast<size_t>(std::ceil(fMaxLine + kMaxDriftMs / 1000.0 * sampleRate)) + 8);
        fDiffuser.prepare(sampleRate, maxDiffusionMs);
        fFadeStep = static_cast<float>(1.0 / (kFadeMs / 1000.0 * sampleRate));
        fGlideCoef = static_cast<float>(1.0 - std::exp(-1.0 / (kGlideMs / 1000.0 * sampleRate)));
        for (int k = 0; k < kDrifting; ++k)
            fDrift[k].prepare(sampleRate, fShape.driftHz * kDriftRates[k], 2.0 * M_PI * k / kDrifting);
        fDiffuser.setMs(fShape.diffusionMs);
        fTarget = geometryOf(fShape);
        shapeChanged();
        takeShape();
        reset();
    }

    // RT. Takes effect with a crossfade; while one is running, the newest waits its turn
    void setShape(const Shape& shape)
    {
        if (shape == fShape)
            return;
        fShape = shape;
        fDiffuser.setMs(shape.diffusionMs);
        fTarget = geometryOf(shape);
        shapeChanged();
        fPending = true;
        if (fFresh)
            takeShape();
    }

    // RT
    void setDecay(const Decay& decay)
    {
        if (decay == fDecay)
            return;
        fDecay = decay;
        updateDecay();
    }

    // How much louder than what's fed in (each side) a steady sound comes out, in the middle frequencies
    double steadyGain() const
    {
        double lost = 0.0;
        for (const int length : fTarget.length)
            lost += 1.0 - std::pow(10.0, -6.0 * length / (std::max(0.02, fDecay.mid) * fSampleRate));
        return 1.0 / std::sqrt(std::max(1e-6, lost / kLines));
    }

    void reset()
    {
        fLines.reset();
        fDiffuser.reset();
        fHigh.fill(0.0f);
        fLow.fill(0.0f);
        fFresh = true;
        takeDecay();
        if (fPending)
            takeShape();
    }

    void process(float inL, float inR, float& outL, float& outR)
    {
        Channels in;
        for (int c = 0; c < kChannels; ++c)
            in[static_cast<size_t>(c)] = (c & 1) != 0 ? inR : inL;
        process(in, outL, outR);
    }

    // ... fed by the diffuser's eight channels (dsp/EchoCloud.hpp)
    void process(Channels in, float& outL, float& outR)
    {
        fFresh = false;
        if (fPending && fFade <= 0.0f)
        {
            fNext = fTarget;
            fFade = 1.0f;
            fPending = false;
        }

        fDiffuser.process(in);
        if (fGliding > 0)
            glide();

        // what comes back from the lines' ends, less what each should have lost
        alignas(64) float back[kLines];
        for (int k = 0; k < kDrifting; ++k)
            fOffset[static_cast<size_t>(k)] = fDrift[k].next() * fDriftSamples;
        read(fNow, back);
        if (fFade > 0.0f)
        {
            float next[kLines];
            read(fNext, next);
            for (int i = 0; i < kLines; ++i)
                back[i] = back[i] * fFade + next[i] * (1.0f - fFade);
        }
        for (int i = 0; i < kLines; ++i)
        {
            fHigh[i] = back[i] + (fHigh[i] - back[i]) * fHighCoef[i];
            fLow[i] += (fHigh[i] - fLow[i]) * fLowCoef;
            back[i] = fGain[i] * (fHigh[i] + fLowBoost[i] * fLow[i]);
        }

        alignas(64) float mixed[kLines];
        hadamard16(back, mixed);
        for (int i = 0; i < kLines; ++i)
            fLines.write(i, mixed[i] + in[static_cast<size_t>(i & (kChannels - 1))] * kFeedSigns[i]);

        listen(fNow, outL, outR);
        if (fFade > 0.0f)
        {
            float l, r;
            listen(fNext, l, r);
            outL = outL * fFade + l * (1.0f - fFade);
            outR = outR * fFade + r * (1.0f - fFade);
            fFade -= fFadeStep;
            if (fFade <= 0.0f)
            {
                fNow = fNext;
                fFade = 0.0f;
            }
        }
        fLines.advance();
    }

private:
    static constexpr int kDrifting = 4; // lines 1, 5, 9 and 13
    static constexpr double kMaxDriftMs = 2.0;
    static constexpr double kFadeMs = 60.0;
    static constexpr double kGlideMs = 20.0;
    static constexpr double kDriftRates[kDrifting] = { 1.0, 1.31, 0.77, 1.13 };
    static constexpr float kFeedSigns[kLines] = { 1, 1, -1, 1, -1, 1, 1, -1, 1, -1, 1, 1, -1, -1, -1, 1 };
    // Where each side listens in the lines, in sixteenths of each, with its sign
    static constexpr double kTapPlaces[2][kLines] = {
        { 0.31, 9.62, 4.44, 13.27, 2.58, 11.13, 7.71, 15.39, 5.83, 1.26, 12.52, 8.34, 14.67, 3.91, 10.18, 6.47 },
        { 8.73, 1.58, 12.21, 5.36, 15.62, 3.17, 0.44, 10.79, 14.28, 7.53, 2.39, 11.66, 6.12, 9.81, 4.92, 13.35 },
    };
    static constexpr float kTapSigns[2][kLines] = {
        { 1, -1, -1, 1, 1, 1, -1, 1, -1, 1, -1, -1, 1, -1, 1, -1 },
        { -1, 1, -1, -1, 1, -1, 1, 1, 1, -1, 1, -1, -1, 1, 1, -1 },
    };
    static constexpr float kOutput = 0.25f; // 1 / sqrt(kLines)

    struct Geometry {
        int length[kLines] {};
        int tap[2][kLines] {};
    };

    Geometry geometryOf(const Shape& shape) const
    {
        Geometry g;
        const double ms = fSampleRate / 1000.0;
        const double ratio = shape.longestMs / shape.shortestMs;
        for (int i = 0; i < kLines; ++i)
        {
            // lengths without common factors, so the lines' echoes don't line up; every other one from each end, so
            // neighbours in the mixing matrix differ
            const int place = (i * 7) % kLines;
            const double length = std::min(shape.shortestMs * std::pow(ratio, place / (kLines - 1.0)) * ms, fMaxLine);
            g.length[i] = primeNear(static_cast<int>(length));
            for (int side = 0; side < 2; ++side)
            {
                const double first = std::min(shape.firstMs * ms, 0.8 * length);
                g.tap[side][i] = static_cast<int>(first + (length - first) * kTapPlaces[side][i] / kLines);
            }
        }
        return g;
    }

    static int primeNear(int n)
    {
        for (n = std::max(n, 7) | 1;; n += 2)
        {
            bool prime = true;
            for (int d = 3; d * d <= n && prime; d += 2)
                prime = n % d != 0;
            if (prime)
                return n;
        }
    }

    void takeShape()
    {
        fNow = fTarget;
        fFade = 0.0f;
        fPending = false;
    }

    void shapeChanged()
    {
        fDriftSamples = static_cast<float>(std::min(fShape.driftMs, kMaxDriftMs) / 1000.0 * fSampleRate);
        for (int k = 0; k < kDrifting; ++k)
            fDrift[k].setRate(fSampleRate, fShape.driftHz * kDriftRates[k]);
        updateDecay();
    }

    // Each line's gain and filters, from what its length should lose
    void updateDecay()
    {
        if (fTarget.length[0] == 0)
            return; // before prepare()
        const auto after = [this](double samples, double seconds) { return -3.0 * samples / (std::max(0.02, seconds) * fSampleRate); };
        const double highHz = std::min(fDecay.highHz, 0.45 * fSampleRate);
        const double cosHigh = std::cos(2.0 * M_PI * highHz / fSampleRate);
        const double cosMid = std::cos(2.0 * M_PI * kMidHz / fSampleRate);
        const double low = 1.0 - std::exp(-2.0 * M_PI * fDecay.lowHz / fSampleRate);
        fLowCoef = static_cast<float>(low);
        // the shelf's low-pass at kMidHz
        const double dr = 1.0 - (1.0 - low) * cosMid, di = (1.0 - low) * std::sin(2.0 * M_PI * kMidHz / fSampleRate);
        const double lowAtMidRe = low * dr / (dr * dr + di * di), lowAtMidIm = -low * di / (dr * dr + di * di);
        for (int i = 0; i < kLines; ++i)
        {
            const double length = fTarget.length[i];
            const double mid = after(length, fDecay.mid);
            // the highs: a one-pole low-pass that takes off the difference between mid and high at highHz
            const double r = std::pow(10.0, std::min(0.0, after(length, std::min(fDecay.high, fDecay.mid)) - mid));
            const double r2 = r * r;
            double p = 0.0;
            if (r2 < 0.99999)
            {
                const double b = 1.0 - r2 * cosHigh;
                p = (b - std::sqrt(std::max(0.0, b * b - (1.0 - r2) * (1.0 - r2)))) / (1.0 - r2);
            }
            // the lows: a shelf, on what's left once the middle is right (what both filters do at kMidHz comes off the
            // gain, so each depends a little on the other: a few rounds settle it)
            const double highAtMid = (1.0 - p) / std::sqrt(1.0 - 2.0 * p * cosMid + p * p);
            double boost = 0.0, gain = 1.0;
            for (int round = 0; round < 4; ++round)
            {
                const double re = 1.0 + boost * lowAtMidRe, im = boost * lowAtMidIm;
                gain = std::pow(10.0, mid) / (highAtMid * std::sqrt(re * re + im * im));
                boost = std::pow(10.0, after(length, fDecay.low)) / gain - 1.0;
            }
            fGainTo[i] = static_cast<float>(std::min(gain, 0.99999 / std::max(1.0, 1.0 + boost)));
            fHighCoefTo[i] = static_cast<float>(p);
            fLowBoostTo[i] = static_cast<float>(boost);
        }
        if (fFresh)
            takeDecay();
        else
            fGliding = static_cast<int>(kGlideMs * 8.0 / 1000.0 * fSampleRate);
    }

    void takeDecay()
    {
        fGain = fGainTo;
        fHighCoef = fHighCoefTo;
        fLowBoost = fLowBoostTo;
        fGliding = 0;
    }

    void glide()
    {
        if (--fGliding <= 0)
        {
            takeDecay();
            return;
        }
        for (int i = 0; i < kLines; ++i)
        {
            fGain[i] += (fGainTo[i] - fGain[i]) * fGlideCoef;
            fHighCoef[i] += (fHighCoefTo[i] - fHighCoef[i]) * fGlideCoef;
            fLowBoost[i] += (fLowBoostTo[i] - fLowBoost[i]) * fGlideCoef;
        }
    }

    void read(const Geometry& g, float* back) const
    {
        for (int i = 0; i < kLines; ++i)
            back[i] = fLines.read(i, g.length[i]);
        if (fDriftSamples <= 0.0f)
            return;
        for (int k = 0; k < kDrifting; ++k)
        {
            const int i = 4 * k + 1;
            const float at = static_cast<float>(g.length[i]) - fDriftSamples - 2.0f + fOffset[static_cast<size_t>(k)];
            const float whole = std::floor(at);
            const float t = at - whole;
            const int d = static_cast<int>(whole);
            const float y0 = fLines.read(i, d - 1), y1 = fLines.read(i, d), y2 = fLines.read(i, d + 1), y3 = fLines.read(i, d + 2);
            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            back[i] = ((c3 * t + c2) * t + c1) * t + y1;
        }
    }

    void listen(const Geometry& g, float& left, float& right) const
    {
        float l = 0.0f, r = 0.0f;
        for (int i = 0; i < kLines; ++i)
        {
            l += fLines.read(i, g.tap[0][i]) * kTapSigns[0][i];
            r += fLines.read(i, g.tap[1][i]) * kTapSigns[1][i];
        }
        left = l * kOutput;
        right = r * kOutput;
    }

    static void hadamard16(const float* x, float* y)
    {
        alignas(64) float a[16], b[16];
        const auto step = [](const float* from, float* to) {
            for (int i = 0; i < 8; ++i)
            {
                to[2 * i] = from[i] + from[i + 8];
                to[2 * i + 1] = from[i] - from[i + 8];
            }
        };
        step(x, a);
        step(a, b);
        step(b, a);
        for (int i = 0; i < 8; ++i)
        {
            y[2 * i] = (a[i] + a[i + 8]) * 0.25f;
            y[2 * i + 1] = (a[i] - a[i + 8]) * 0.25f;
        }
    }

    double fSampleRate = 48000.0;
    double fMaxLine = 1.0;
    Shape fShape;
    Decay fDecay;
    Diffuser fDiffuser;
    DelayBank fLines;
    Geometry fNow, fNext, fTarget;
    float fFade = 0.0f, fFadeStep = 0.0f; // 1 (fNow) to 0 (fNext) while a shape change is being crossfaded
    bool fPending = false;
    bool fFresh = true; // nothing has gone through since reset(): shapes are taken at once
    SineLfo fDrift[kDrifting];
    std::array<float, kDrifting> fOffset {};
    float fDriftSamples = 0.0f;
    float fLowCoef = 0.0f;
    alignas(64) std::array<float, kLines> fHigh {}, fLow {}, fGain {}, fHighCoef {}, fLowBoost {};
    // ... the last three glide to where the decay was set
    alignas(64) std::array<float, kLines> fGainTo {}, fHighCoefTo {}, fLowBoostTo {};
    int fGliding = 0;
    float fGlideCoef = 1.0f;
};

} // namespace lunarrig
