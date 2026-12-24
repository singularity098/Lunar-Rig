// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace lunarrig {

// Turns down the rest of what a single coil picks up out of the air: a hiss above 2 kHz or so, full of brief bursts
// (dimmers and power supplies switching), that is never the same twice, so the HumField can't subtract it. It comes the
// same ways through the coil as the hum does, so how loud it is follows from the hum's level now (and the whines'),
// whichever way the guitar points: a few numbers a band, learnt while nothing plays, tell it within a decibel or two.
//
// Each band is compared with that over the last mains cycle (exactly one, so the bursts always count alike). A band
// with nothing but noise in it is turned down by up to 15 dB; one kOpen (7 dB) above its noise goes through untouched,
// to the bit, and a pick opens it within a few samples. Whatever is under the lowest band is left as it is always: the
// gains are second-order shelves', which leave everything an octave or more below them alone.
//
// Real-time safe after prepare(): process() doesn't allocate.
class HissReducer {
public:
    static constexpr int kBands = 4;
    // What each listens to: from well under where its gain starts to matter, so nothing played there is turned down
    static constexpr double kFrom[kBands] = { 1300.0, 2300.0, 4000.0, 6500.0 };
    static constexpr double kTo[kBands] = { 3500.0, 6000.0, 10000.0, 17000.0 };

    // What it has learnt, for a band's noise power as a + b * (the hum's power in the band) + c * (the whines'): the
    // least squares fit's sums, of every pair of (1, hum, whines), then each with what was heard. Two of them averaged
    // are what both heard together.
    static constexpr int kSums = 9;
    struct Noise {
        double sums[kBands][kSums] = {};
        bool any() const { return sums[0][0] > 0.0; }
    };

    void prepare(double sampleRate) // non-RT
    {
        fSampleRate = sampleRate;
        fSize = static_cast<int>(sampleRate / 45.0) + 4;
        fRing.assign(static_cast<size_t>(fSize * kBands), 0.0f);
        fRelease = static_cast<float>(1.0 - std::exp(-1.0 / (0.04 * sampleRate)));
        fAttack = static_cast<float>(1.0 - std::exp(-1.0 / (0.0001 * sampleRate)));
        for (int b = 0; b < kBands; ++b)
        {
            // the shelves
            const double g = std::tan(M_PI * std::min(1.4 * kFrom[b], 0.4 * sampleRate) / sampleRate);
            fShelfA[b] = static_cast<float>(1.0 / (1.0 + g * (g + kDamping)));
            fShelfG[b] = static_cast<float>(g);
            // the bands' filters, fourth order either side
            const double top = std::min(kTo[b], 0.45 * sampleRate), low = std::min(kFrom[b], 0.4 * sampleRate);
            for (int s = 0; s < 4; ++s)
            {
                const double q = s % 2 == 0 ? 1.8477590650225735 : 0.7653668647301796; // (Butterworth)
                const double w = std::tan(M_PI * (s < 2 ? low : top) / sampleRate);
                fBandG[s][b] = static_cast<float>(w);
                fBandK[s][b] = static_cast<float>(q);
                fBandA[s][b] = static_cast<float>(1.0 / (1.0 + w * (w + q)));
            }
        }
        reset();
    }

    void setAmount(float amount) { fAmount = std::clamp(amount, 0.0f, 1.0f); }

    void reset() // RT. Forgets everything
    {
        std::fill(fRing.begin(), fRing.end(), 0.0f);
        fPos = fLength = 0;
        for (auto* a : { &fBand1, &fBand2 })
            for (auto& s : *a)
                std::fill(std::begin(s), std::end(s), 0.0f);
        for (int b = 0; b < kBands; ++b)
        {
            fShelf1[b] = fShelf2[b] = 0.0f;
            fGain[b] = 1.0f;
            fSum[b] = 0.0;
            fNow[b] = 0.0f;
            fOff[b] = 1.0f;
            fAlways[b] = fHum[b] = fWhines[b] = 0.0f;
        }
        fNoise = Noise {};
        fFrames = 0;
    }

    // RT. x: with the hum taken away
    float process(float x)
    {
        // each band's power over the last cycle
        float v[kBands];
        for (int b = 0; b < kBands; ++b)
            v[b] = x;
        for (int s = 0; s < 4; ++s)
            for (int b = 0; b < kBands; ++b)
            {
                const float hp = (v[b] - (fBandG[s][b] + fBandK[s][b]) * fBand1[s][b] - fBand2[s][b]) * fBandA[s][b];
                const float v1 = fBandG[s][b] * hp, bp = v1 + fBand1[s][b];
                const float v2 = fBandG[s][b] * bp, lp = v2 + fBand2[s][b];
                fBand1[s][b] = bp + v1;
                fBand2[s][b] = lp + v2;
                v[b] = s < 2 ? hp : lp;
            }
        float* const in = &fRing[static_cast<size_t>(fPos * kBands)];
        int left = fPos - fLength;
        left += left < 0 ? fSize : 0;
        const float* const out = &fRing[static_cast<size_t>(left * kBands)];
        for (int b = 0; b < kBands; ++b)
        {
            const float p = v[b] * v[b];
            fSum[b] += double(p) - double(fLength > 0 ? out[b] : 0.0f);
            in[b] = p;
        }
        if (++fPos >= fSize)
            fPos = 0;

        // how far each is open: a band's highs above it (a pick) open it too
        float want[kBands];
        for (int b = 0; b < kBands; ++b)
        {
            const float level = static_cast<float>(fSum[b]) * fScale;
            const float t = fNow[b] > 0.0f ? std::clamp((level / fNow[b] - kShut) / (kOpen - kShut), 0.0f, 1.0f) : 1.0f;
            want[b] = 1.0f - fAmount * (1.0f - kFloor) * (1.0f - t);
        }
        for (int b = kBands - 2; b >= 0; --b)
            want[b] = std::max(want[b], want[b + 1]);
        float y = x, under = 1.0f;
        for (int b = 0; b < kBands; ++b)
        {
            fGain[b] += (want[b] > fGain[b] ? fAttack : fRelease) * (want[b] - fGain[b]);
            if (fGain[b] > 0.9999f)
                fGain[b] = 1.0f;
            // a shelf from the band below's gain to this one's: (r s^2 + sqrt(r) k s + 1) / (s^2 + k s + 1)
            const float r = std::min(fGain[b] / under, 1.0f);
            under = fGain[b];
            const float hp = (y - (fShelfG[b] + kDamping) * fShelf1[b] - fShelf2[b]) * fShelfA[b];
            const float v1 = fShelfG[b] * hp, bp = v1 + fShelf1[b];
            const float v2 = fShelfG[b] * bp, lp = v2 + fShelf2[b];
            fShelf1[b] = bp + v1;
            fShelf2[b] = lp + v2;
            y += (r - 1.0f) * hp + (std::sqrt(r) - 1.0f) * kDamping * bp;
        }
        return y;
    }

    // RT, once a mains cycle: the hum's and the whines' power in each band now, the cycle's length in samples, and how
    // sure it is that nothing plays (0..1). memory: cycles after which what it learnt has faded to a third (0: learn
    // nothing). known: whether there's a hum to go by at all
    void frame(const float* hum, const float* whines, double period, float quiet, double memory, bool known)
    {
        const int length = std::clamp(static_cast<int>(std::lround(period)), 1, fSize - 1);
        // (afresh each time, against rounding)
        fLength = length;
        fScale = 1.0f / static_cast<float>(length);
        for (int b = 0; b < kBands; ++b)
            fSum[b] = 0.0;
        for (int k = 1; k <= length; ++k)
        {
            const float* const p = &fRing[static_cast<size_t>(((fPos - k + fSize) % fSize) * kBands)];
            for (int b = 0; b < kBands; ++b)
                fSum[b] += p[b];
        }
        if (quiet > 0.5f && known && memory > 0.0)
        {
            fFrames = std::min(fFrames + 1, 1 << 20);
            const double share = std::max(1.0 / fFrames, 1.0 / memory);
            for (int b = 0; b < kBands; ++b)
                learn(b, fSum[b] * fScale, hum[b], whines[b], share);
        }
        for (int b = 0; b < kBands; ++b)
        {
            const float expected = known && fFrames >= kWarmup
                ? std::min(fAlways[b] + fHum[b] * hum[b] + fWhines[b] * whines[b], 1e6f) : 0.0f;
            // how far off that is this way round, heard while nothing plays, and good for a while after
            if (expected <= 0.0f)
                fOff[b] = 1.0f;
            else if (quiet > 0.9f)
            {
                const float off = std::clamp(level(b) / expected, 0.5f, 10.0f);
                fOff[b] += (off > fOff[b] ? 0.3f : 0.1f) * (off - fOff[b]);
            }
            else
                fOff[b] += 0.003f * (1.0f - fOff[b]);
            fNow[b] = expected * fOff[b];
        }
    }

    const Noise& noise() const { return fNoise; }
    // RT. What was learnt before, to go on from
    void setNoise(const Noise& noise)
    {
        fNoise = noise;
        fFrames = noise.any() ? kLoadedFrames : 0;
        for (int b = 0; b < kBands; ++b)
        {
            fNow[b] = 0.0f;
            fOff[b] = 1.0f;
            fit(b);
        }
    }
    float gain(int band) const { return fGain[band]; }
    float level(int band) const { return static_cast<float>(fSum[band]) * fScale; } // the band's power over the last cycle
    float expected(int band) const { return fNow[band]; }                          // and its noise's

private:
    static constexpr float kFloor = 0.18f; // -15 dB
    static constexpr float kShut = 2.3f;   // over the noise: below this (3.5 dB) nothing's there
    static constexpr float kOpen = 5.0f;   // above this (7 dB) it's all let through
    static constexpr float kDamping = 1.41421356f;
    static constexpr int kWarmup = 60;     // cycles it learns from before it turns anything down
    static constexpr int kLoadedFrames = 600; // and as how many what it's given counts

    // Another cycle heard, its error weighed against its level
    void learn(int b, double heard, double hum, double whines, double share)
    {
        double* const f = fNoise.sums[b];
        const double expect = fNow[b] > 0.0f ? std::clamp(double(fNow[b] / fOff[b]), 0.25 * heard, 4.0 * heard) : heard;
        const double w = 1.0 / (expect * expect + 1e-26);
        const double row[3] = { kUnit, hum, whines };
        int n = 0;
        for (int i = 0; i < 3; ++i)
            for (int j = i; j < 3; ++j, ++n)
                f[n] += share * (w * row[i] * row[j] - f[n]);
        for (int i = 0; i < 3; ++i, ++n)
            f[n] += share * (w * row[i] * heard - f[n]);
        fit(b);
    }

    // The three numbers from the sums, none of them below 0
    void fit(int b)
    {
        const double* const f = fNoise.sums[b]; // aa ah aw hh hw ww, a h w times what was heard
        // every choice of which are above 0; the best fit wins
        const double aa = f[0], ah = f[1], aw = f[2], hh = f[3], hw = f[4], ww = f[5];
        const double m[3][3] = { { aa, ah, aw }, { ah, hh, hw }, { aw, hw, ww } }, *const r = f + 6;
        double best = 0.0, at[3] = {};
        for (int set = 1; set < 8; ++set)
        {
            double a[3][4];
            double x[3] = {};
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 4; ++j)
                {
                    const bool on = (set >> i & 1) && (j == 3 || (set >> j & 1));
                    a[i][j] = on ? (j == 3 ? r[i] : m[i][j] * (i == j ? 1.0 + 1e-3 : 1.0)) : (i == j ? 1.0 : 0.0);
                }
            bool good = true;
            for (int i = 0; i < 3 && good; ++i)
            {
                good = a[i][i] > 1e-30;
                for (int k = i + 1; k < 3 && good; ++k)
                {
                    const double g = a[k][i] / a[i][i];
                    for (int j = i; j < 4; ++j)
                        a[k][j] -= g * a[i][j];
                }
            }
            for (int i = 2; i >= 0 && good; --i)
            {
                double s = a[i][3];
                for (int j = i + 1; j < 3; ++j)
                    s -= a[i][j] * x[j];
                x[i] = s / a[i][i];
                good = x[i] >= 0.0;
            }
            if (!good)
                continue;
            double gain = 0.0; // how much less error than with none
            for (int i = 0; i < 3; ++i)
                gain += x[i] * r[i];
            if (gain > best)
            {
                best = gain;
                std::copy(x, x + 3, at);
            }
        }
        fAlways[b] = static_cast<float>(std::min(at[0] * kUnit, 1e6));
        fHum[b] = static_cast<float>(std::min(at[1], 1e6));
        fWhines[b] = static_cast<float>(std::min(at[2], 1e6));
    }

    static constexpr double kUnit = 1e-10; // (so the three columns are of a size)

    double fSampleRate = 48000.0;
    float fAmount = 1.0f;
    float fShelfA[kBands] = {}, fShelfG[kBands] = {}, fShelf1[kBands] = {}, fShelf2[kBands] = {};
    float fBandG[4][kBands] = {}, fBandK[4][kBands] = {}, fBandA[4][kBands] = {}, fBand1[4][kBands] = {}, fBand2[4][kBands] = {};
    std::vector<float> fRing; // the bands' squares, a frame of kBands a sample
    int fSize = 1, fPos = 0, fLength = 0;
    double fSum[kBands] = {};
    float fScale = 0.0f;
    float fGain[kBands] = {}, fNow[kBands] = {}, fOff[kBands] = {};
    float fAttack = 1.0f, fRelease = 1.0f;
    float fAlways[kBands] = {}, fHum[kBands] = {}, fWhines[kBands] = {};
    int fFrames = 0;
    Noise fNoise;
};

} // namespace lunarrig
