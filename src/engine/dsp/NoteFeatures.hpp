// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace lunarrig {

// What the note network (dsp/NoteNet.hpp) sees of the input, a hop at a time (64 samples of a copy decimated to about
// 12 kHz: 5.3 ms). tools/notenet trains the network on this very code, so whatever changes here needs a new training.
// - Four spectra (Hann windows of 171, 85, 43 and 21 ms), read on a pitch axis of three bins a semitone, 24 Hz to about
//   4.9 kHz: the long ones tell the low strings of a chord apart, the short ones see a new note first.
// - How well the signal repeats at each pitch's period, over a window of one period (YIN's difference): a single note
//   shows there within two of its periods, sooner than in any spectrum.
// - The input's level and its click band's (over 2 kHz), and how they moved lately: picks and mutes.
// Levels are in dB against the loudest lately (falling 40 dB a second), so the guitar's own level hardly matters.
class NoteFeatures {
public:
    static constexpr int kFirstNote = 21; // A0
    static constexpr int kNotes = 68;     // ... to E6
    static constexpr int kPerNote = 3;    // bins a semitone, the middle one on the note
    static constexpr int kSpectrumBins = 270;
    static constexpr int kSpectra = 4;
    static constexpr int kPeriodBins = kNotes * kPerNote;
    static constexpr int kGlobals = 8;
    static constexpr int kCount = kSpectra * kSpectrumBins + kPeriodBins + kGlobals;
    static constexpr int kHopSize = 64; // decimated samples

    // Non-RT
    void prepare(double sampleRate)
    {
        fDecimation = std::max(1, static_cast<int>(std::lround(sampleRate / 12000.0)));
        fRate = sampleRate / fDecimation;
        fHighPass.setHighPass(sampleRate, 22.0);
        for (Biquad& filter : fAntiAlias)
            filter.setLowPass(sampleRate, std::min(0.4 * fRate, 0.45 * sampleRate));
        fClickFilter.setHighPass(sampleRate, 2000.0);
        for (int i = 0; i < kLongest; ++i)
        {
            fCos[static_cast<size_t>(i)] = static_cast<float>(std::cos(2.0 * M_PI * i / kLongest));
            fSin[static_cast<size_t>(i)] = static_cast<float>(-std::sin(2.0 * M_PI * i / kLongest));
        }
        for (int s = 0; s < kSpectra; ++s)
        {
            const int n = kLongest >> s;
            const double binHz = fRate / n;
            for (int b = 0; b < kSpectrumBins; ++b)
            {
                const double centre = binNote(b);
                Read& read = fReads[static_cast<size_t>(s)][static_cast<size_t>(b)];
                const double at = hz(centre) / binHz;
                const double low = hz(centre - 0.5 / kPerNote) / binHz, high = hz(centre + 0.5 / kPerNote) / binHz;
                read.at = std::clamp(static_cast<int>(at), 0, n / 2 - 1);
                read.part = static_cast<float>(std::clamp(at - read.at, 0.0, 1.0));
                read.from = static_cast<int>(std::ceil(low));
                read.to = std::min(n / 2, static_cast<int>(std::floor(high)));
                read.there = at < n / 2 - 1;
            }
        }
        for (int b = 0; b < kPeriodBins; ++b)
        {
            const double centre = binNote(b);
            Read& read = fPeriodReads[static_cast<size_t>(b)];
            const double at = fRate / hz(centre);
            read.at = std::clamp(static_cast<int>(at), kMinLag, kMaxLag - 1);
            read.part = static_cast<float>(std::clamp(at - read.at, 0.0, 1.0));
            read.from = std::max(kMinLag, static_cast<int>(std::ceil(fRate / hz(centre + 0.5 / kPerNote))));
            read.to = std::min(kMaxLag, static_cast<int>(std::floor(fRate / hz(centre - 0.5 / kPerNote))));
        }
        fRelease = static_cast<float>(40.0 * kHopSize / fRate);
        reset();
    }

    void reset()
    {
        fHighPass.reset();
        fClickFilter.reset();
        for (Biquad& filter : fAntiAlias)
            filter.reset();
        fRing.fill(0.0f);
        fWrite = 0;
        fPhase = fSinceHop = 0;
        fPeak = fClickPeak = 0.0f;
        fReference = kQuietest;
        fLoudness.fill(kSilence);
        fClicks.fill(kSilence);
        fValues.fill(0.0f);
        fHopCount = 0;
    }

    // One input sample; true when a hop is complete: compute() then gives its values
    bool process(float in)
    {
        const float x = fHighPass.process(in);
        fPeak = std::max(fPeak, std::fabs(x));
        fClickPeak = std::max(fClickPeak, std::fabs(fClickFilter.process(in)));
        const float filtered = fAntiAlias[1].process(fAntiAlias[0].process(x));
        if (++fPhase < fDecimation)
            return false;
        fPhase = 0;
        fRing[static_cast<size_t>(fWrite)] = filtered;
        fWrite = (fWrite + 1) % kLongest;
        if (++fSinceHop < kHopSize)
            return false;
        fSinceHop = 0;
        return true;
    }

    int hopSamples() const { return kHopSize * fDecimation; }

    const std::array<float, kCount>& compute()
    {
        for (int i = 0; i < kLongest; ++i)
            fRecent[static_cast<size_t>(i)] = fRing[static_cast<size_t>((fWrite + i) % kLongest)];
        // the spectra, on the pitch axis
        float loudest = 0.0f;
        for (int s = 0; s < kSpectra; ++s)
        {
            std::array<float, kLongest / 2 + 1>& levels = fLevels[static_cast<size_t>(s)];
            analyse(kLongest >> s, 1 << s, levels.data());
            float* out = fValues.data() + s * kSpectrumBins;
            for (int b = 0; b < kSpectrumBins; ++b)
            {
                const Read& read = fReads[static_cast<size_t>(s)][static_cast<size_t>(b)];
                float level = 0.0f;
                if (read.there)
                {
                    level = levels[static_cast<size_t>(read.at)] * (1.0f - read.part) + levels[static_cast<size_t>(read.at + 1)] * read.part;
                    for (int k = read.from; k <= read.to; ++k)
                        level = std::max(level, levels[static_cast<size_t>(k)]);
                }
                out[b] = level;
                loudest = std::max(loudest, level);
            }
        }
        fReference = std::max({ fReference - fRelease, decibels(loudest), kQuietest });
        for (int i = 0; i < kSpectra * kSpectrumBins; ++i)
            fValues[static_cast<size_t>(i)] = std::max(0.0f, 1.0f + (decibels(fValues[static_cast<size_t>(i)]) - fReference) / kRange);

        // how far the signal differs from itself a period ago
        fSquares[0] = 0.0;
        for (int j = 0; j < 2 * kMaxLag; ++j)
        {
            const float x = fRecent[static_cast<size_t>(kLongest - 1 - j)];
            fNewest[static_cast<size_t>(j)] = x;
            fSquares[static_cast<size_t>(j + 1)] = fSquares[static_cast<size_t>(j)] + static_cast<double>(x) * x;
        }
        for (int lag = kMinLag; lag <= kMaxLag; ++lag)
        {
            const int window = std::max(kMinWindow, lag);
            const float cross = dot(fNewest.data(), fNewest.data() + lag, window);
            const auto energy = static_cast<float>(fSquares[static_cast<size_t>(window)]
                                                   + fSquares[static_cast<size_t>(lag + window)] - fSquares[static_cast<size_t>(lag)]);
            fDifference[static_cast<size_t>(lag)] = energy > 1e-12f ? std::max(0.0f, (energy - 2.0f * cross) / energy) : 1.0f;
        }
        float* periods = fValues.data() + kSpectra * kSpectrumBins;
        for (int b = 0; b < kPeriodBins; ++b)
        {
            const Read& read = fPeriodReads[static_cast<size_t>(b)];
            float d = fDifference[static_cast<size_t>(read.at)] * (1.0f - read.part) + fDifference[static_cast<size_t>(read.at + 1)] * read.part;
            for (int lag = read.from; lag <= read.to; ++lag)
                d = std::min(d, fDifference[static_cast<size_t>(lag)]);
            periods[b] = std::max(0.0f, -0.4f * std::log10(d + 0.003f));
        }

        // the level and the click band
        const float level = decibels(fPeak), click = decibels(fClickPeak);
        fPeak = fClickPeak = 0.0f;
        auto ago = [&](const std::array<float, 8>& past, int hops) { return past[static_cast<size_t>((fHopCount - hops + 64) % 8)]; };
        float* globals = periods + kPeriodBins;
        globals[0] = std::max(-1.0f, (level - fReference) / kRange);
        int g = 1;
        for (const int hops : { 1, 2, 4, 8 })
            globals[g++] = std::clamp((level - ago(fLoudness, hops)) / 20.0f, -2.0f, 2.0f);
        globals[5] = std::max(-1.0f, (click - fReference) / kRange);
        globals[6] = std::clamp((click - std::max({ ago(fClicks, 1), ago(fClicks, 2), ago(fClicks, 3), ago(fClicks, 4) })) / 20.0f, -2.0f, 2.0f);
        globals[7] = 1.0f + fReference / kRange;
        fLoudness[static_cast<size_t>(fHopCount % 8)] = level;
        fClicks[static_cast<size_t>(fHopCount % 8)] = click;
        fHopCount = (fHopCount + 1) % (1 << 20);
        return fValues;
    }

    // The last hop's spectra, for what the notes' pitches and levels are: the samples in spectrum s (171 ms down to 21),
    // its bins' levels (spectrumSize(s) / 2 + 1 of them), and the rate they are at
    static constexpr int spectrumSize(int s) { return kLongest >> s; }
    const float* spectrum(int s) const { return fLevels[static_cast<size_t>(s)].data(); }
    double rate() const { return fRate; }

    // The pitch of a bin of either axis, as a MIDI note
    static double binNote(int b) { return kFirstNote + (b - (kPerNote - 1) / 2) / static_cast<double>(kPerNote); }

private:
    static constexpr int kLongest = 2048;
    static constexpr int kMinLag = 6, kMaxLag = 460, kMinWindow = 24;
    static constexpr float kRange = 60.0f;     // dB under the loudest that are seen
    static constexpr float kQuietest = -76.0f; // the reference never falls under this (dBFS, a sine's peak level)
    static constexpr float kSilence = -120.0f;

    struct Read {
        int at = 0, from = 0, to = 0;
        float part = 0.0f;
        bool there = false;
    };

    static double hz(double note) { return 440.0 * std::exp2((note - 69.0) / 12.0); }
    static float decibels(float level) { return 20.0f * std::log10(level + 1e-6f); }

    static float dot(const float* a, const float* b, int n)
    {
        float sums[16] = {};
        int j = 0;
        for (; j + 16 <= n; j += 16)
            for (int k = 0; k < 16; ++k)
                sums[k] += a[j + k] * b[j + k];
        float sum = 0.0f;
        for (const float s : sums)
            sum += s;
        for (; j < n; ++j)
            sum += a[j] * b[j];
        return sum;
    }

    // The levels of the newest n samples' bins (Hann window; a sine of level 1 reads 1). A real FFT by a complex one of
    // half the size.
    void analyse(int n, int step, float* levels)
    {
        const int half = n / 2;
        int bits = 0;
        while ((1 << bits) < half)
            ++bits;
        const float* x = fRecent.data() + (kLongest - n);
        for (int i = 0; i < half; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                r |= ((i >> b) & 1) << (bits - 1 - b);
            fRe[static_cast<size_t>(r)] = x[2 * i] * (0.5f - 0.5f * fCos[static_cast<size_t>(2 * i * step)]);
            fIm[static_cast<size_t>(r)] = x[2 * i + 1] * (0.5f - 0.5f * fCos[static_cast<size_t>((2 * i + 1) * step)]);
        }
        for (int len = 2; len <= half; len <<= 1)
        {
            const int part = len >> 1, turn = kLongest / len;
            for (int k = 0; k < part; ++k)
            {
                fTurnCos[static_cast<size_t>(k)] = fCos[static_cast<size_t>(k * turn)];
                fTurnSin[static_cast<size_t>(k)] = fSin[static_cast<size_t>(k * turn)];
            }
            for (int start = 0; start < half; start += len)
            {
                float* __restrict ra = fRe.data() + start;
                float* __restrict ia = fIm.data() + start;
                float* __restrict rb = ra + part;
                float* __restrict ib = ia + part;
                for (int k = 0; k < part; ++k)
                {
                    const float c = fTurnCos[static_cast<size_t>(k)], s = fTurnSin[static_cast<size_t>(k)];
                    const float re = rb[k] * c - ib[k] * s, im = rb[k] * s + ib[k] * c;
                    rb[k] = ra[k] - re;
                    ib[k] = ia[k] - im;
                    ra[k] += re;
                    ia[k] += im;
                }
            }
        }
        const float scale = 4.0f / static_cast<float>(n); // (the window's sum is n / 2)
        for (int k = 0; k <= half; ++k)
        {
            const auto a = static_cast<size_t>(k % half), b = static_cast<size_t>((half - k) % half);
            const float er = 0.5f * (fRe[a] + fRe[b]), ei = 0.5f * (fIm[a] - fIm[b]);
            const float orr = 0.5f * (fIm[a] + fIm[b]), oi = -0.5f * (fRe[a] - fRe[b]);
            const float c = k == half ? -1.0f : fCos[static_cast<size_t>(k * step)], s = k == half ? 0.0f : fSin[static_cast<size_t>(k * step)];
            const float re = er + orr * c - oi * s, im = ei + orr * s + oi * c;
            levels[k] = scale * std::sqrt(re * re + im * im);
        }
    }

    double fRate = 12000.0;
    int fDecimation = 4;
    float fRelease = 0.2f;
    Biquad fHighPass, fClickFilter;
    Biquad fAntiAlias[2];
    std::array<float, kLongest> fRing {}, fRecent {}, fCos {}, fSin {};
    std::array<float, kLongest / 2 + 1> fRe {}, fIm {}, fTurnCos {}, fTurnSin {};
    std::array<std::array<Read, kSpectrumBins>, kSpectra> fReads {};
    std::array<Read, kPeriodBins> fPeriodReads {};
    std::array<float, 2 * kMaxLag> fNewest {};
    std::array<double, 2 * kMaxLag + 1> fSquares {};
    std::array<float, kMaxLag + 2> fDifference {};
    std::array<float, kCount> fValues {};
    int fWrite = 0, fPhase = 0, fSinceHop = 0, fHopCount = 0;
    float fPeak = 0.0f, fClickPeak = 0.0f, fReference = kQuietest;
    std::array<float, 8> fLoudness {}, fClicks {};
    std::array<std::array<float, kLongest / 2 + 1>, kSpectra> fLevels {};
};

} // namespace lunarrig
