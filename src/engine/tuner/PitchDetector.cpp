// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/tuner/PitchDetector.hpp"

#include <AudioFFT.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace lunarrig {

PitchDetector::PitchDetector()
    : fFft(std::make_unique<audiofft::AudioFFT>())
{
}

PitchDetector::~PitchDetector() = default;

void PitchDetector::prepare(double sampleRate, uint32_t windowSize, double minFrequency, double maxFrequency)
{
    fSampleRate = sampleRate;
    fSize = windowSize;
    fMinLag = std::max(2, static_cast<int>(std::floor(sampleRate / maxFrequency)));
    fMaxLag = std::min(static_cast<int>(windowSize) - 2, static_cast<int>(std::ceil(sampleRate / minFrequency)) + 2);
    fX.assign(windowSize, 0.0);
    fNsdf.assign(windowSize, 0.0);
    fSpan.assign(maxSpan(), 0.0);
    fHann.assign(maxSpan(), 0.0);
    fHannLength = 0;
    fLagEnd = 0;

    fFft->init(windowSize * 2);
    fPadded.assign(windowSize * 2, 0.0f);
    fRe.assign(audiofft::AudioFFT::ComplexSize(windowSize * 2), 0.0f);
    fIm.assign(fRe.size(), 0.0f);
}

PitchDetector::Result PitchDetector::detect(const float* const all, uint32_t count)
{
    Result result;
    const int n = static_cast<int>(fSize);
    result.rms = analyze(all + count - n, fSize);
    double period = coarse(result.clarity);
    if (period <= 0.0)
        return result;

    // Refinement over the longest span that still holds the same note
    const int longest = static_cast<int>(std::min(count, maxSpan()));
    for (int span = longest; span >= n; span /= 2)
    {
        if (refine(all + count - span, span, period))
            break;
    }

    result.frequency = fSampleRate / period;
    return result;
}

double PitchDetector::analyze(const float* const samples, uint32_t count)
{
    const int n = static_cast<int>(std::min(count, fSize));
    fLagEnd = 0;
    double mean = 0.0;
    for (int i = 0; i < n; ++i)
        mean += samples[i];
    mean /= n;
    double energy = 0.0;
    for (int i = 0; i < n; ++i)
    {
        fX[i] = samples[i] - mean;
        energy += fX[i] * fX[i];
    }
    if (energy <= 0.0)
        return 0.0;

    // Autocorrelation r(t) through |FFT|^2, at a level of 1 (single precision, which is plenty: refine() doesn't use it)
    const double gain = 1.0 / std::sqrt(energy);
    std::fill(fPadded.begin(), fPadded.end(), 0.0f);
    for (int i = 0; i < n; ++i)
        fPadded[i] = static_cast<float>(gain * fX[i]);
    fFft->fft(fPadded.data(), fRe.data(), fIm.data());
    for (size_t i = 0; i < fRe.size(); ++i)
    {
        fRe[i] = fRe[i] * fRe[i] + fIm[i] * fIm[i];
        fIm[i] = 0.0f;
    }
    fFft->ifft(fPadded.data(), fRe.data(), fIm.data());

    // NSDF n(t) = 2 r(t) / m(t), with m(t) the energy of both overlapping parts
    fLagEnd = std::min(fMaxLag + 2, n - 1);
    double m = 2.0 * energy;
    fNsdf[0] = 1.0;
    for (int t = 1; t < fLagEnd; ++t)
    {
        m -= fX[t - 1] * fX[t - 1] + fX[n - t] * fX[n - t];
        fNsdf[t] = m > 1e-9 * energy ? 2.0 * energy * fPadded[t] / m : 0.0;
    }
    return std::sqrt(energy / n);
}

double PitchDetector::coarse(double& clarity) const
{
    clarity = 0.0;
    // Key maxima: the highest point of each positive region after the first zero crossing
    const int end = std::min(fMaxLag, fLagEnd - 1);
    int t = 1;
    while (t < end && fNsdf[t] > 0.0)
        ++t;
    int peaks[64];
    int numPeaks = 0;
    bool positive = false;
    int best = -1;
    for (; t < end && numPeaks < 64; ++t)
    {
        if (fNsdf[t] > 0.0)
        {
            if (!positive)
            {
                positive = true;
                best = -1;
            }
            if (best < 0 || fNsdf[t] > fNsdf[best])
                best = t;
        }
        else if (positive)
        {
            positive = false;
            if (best >= fMinLag)
                peaks[numPeaks++] = best;
        }
    }
    // the last region counts only if it peaked before the end: the slope up to a peak out of reach isn't one
    if (positive && best >= fMinLag && best < end - 1 && numPeaks < 64)
        peaks[numPeaks++] = best;
    if (numPeaks == 0)
        return 0.0;

    double highest = 0.0;
    for (int i = 0; i < numPeaks; ++i)
        highest = std::max(highest, fNsdf[peaks[i]]);
    int chosen = peaks[0];
    for (int i = 0; i < numPeaks; ++i)
    {
        if (fNsdf[peaks[i]] >= kKeyMaxRatio * highest)
        {
            chosen = peaks[i];
            break;
        }
    }
    const double period = nsdfPeak(chosen, clarity);
    clarity = std::min(1.0, clarity);
    return period;
}

double PitchDetector::peakNear(double& lag, double cents) const
{
    const double ratio = std::exp2(cents / 1200.0);
    const int from = std::max(1, static_cast<int>(lag / ratio)), to = static_cast<int>(std::ceil(lag * ratio));
    if (to >= fLagEnd - 1)
        return 0.0;
    int best = from;
    for (int t = from; t <= to; ++t)
    {
        if (fNsdf[t] > fNsdf[best])
            best = t;
    }
    double value = 0.0;
    const double peak = nsdfPeak(best, value);
    lag = peak;
    return value;
}

double PitchDetector::nsdfPeak(int p, double& value) const
{
    const double a = fNsdf[p - 1], b = fNsdf[p], c = fNsdf[p + 1];
    const double denom = a - 2.0 * b + c;
    const double shift = denom < 0.0 ? std::clamp((a - c) / (2.0 * denom), -1.0, 1.0) : 0.0;
    value = b - (a - c) * shift / 4.0;
    return p + shift;
}

bool PitchDetector::refine(const float* samples, int span, double& result)
{
    double period = result;
    double mean = 0.0;
    for (int i = 0; i < span; ++i)
        mean += samples[i];
    mean /= span;
    for (int i = 0; i < span; ++i)
        fSpan[i] = samples[i] - mean;

    // Low-pass above the first few harmonics: the period stays the same, but broadband noise no longer blurs the
    // correlation peak (which matters most for low notes, whose peak is broad). 4th order Butterworth.
    const double cutoff = kRefineCutoffHarmonics * fSampleRate / period;
    // the filter's start-up is skipped, unless that leaves less than the two periods there must be (a low B in one window)
    const int warmup = std::min(span / 4, static_cast<int>(4.0 * fSampleRate / cutoff));
    if (cutoff < 0.4 * fSampleRate && span - warmup > 2.0 * period + 4.0)
    {
        const double w = 2.0 * M_PI * cutoff / fSampleRate;
        for (const double q : { 0.5411961, 1.3065630 })
        {
            const double alpha = std::sin(w) / (2.0 * q), cw = std::cos(w), a0 = 1.0 + alpha;
            const double b0 = (1.0 - cw) / 2.0 / a0, b1 = (1.0 - cw) / a0, a1 = -2.0 * cw / a0;
            const double a2 = (1.0 - alpha) / a0;
            double z1 = 0.0, z2 = 0.0;
            for (int i = 0; i < span; ++i)
            {
                const double x = fSpan[i];
                const double y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b0 * x - a2 * y;
                fSpan[i] = y;
            }
        }
        std::copy(fSpan.begin() + warmup, fSpan.begin() + span, fSpan.begin());
        span -= warmup;
    }

    // Correlate a whole number of periods (about half the span) with itself k periods later. Twice, as the
    // whole number of periods depends on the period.
    for (int iteration = 0; iteration < 2; ++iteration)
    {
        const int periods = std::max(1, static_cast<int>(span / 2 / period));
        const int length = static_cast<int>(std::lround(periods * period));
        const int k = static_cast<int>((span - 2 - length) / period);
        if (k < 1)
            return false;
        const int centre = static_cast<int>(std::lround(k * period));
        makeWindow(length);

        // Climb to the local maximum near k periods (the coarse period's error is multiplied by k), staying within
        // a quarter period so it's the same peak; then a parabola through it and its neighbours
        const int radius = std::max(2, static_cast<int>(period / 4));
        int p = centre;
        double cp = crossCorrelation(p, length);
        for (const int step : { -1, 1 })
        {
            for (int i = p + step; std::abs(i - centre) <= radius && i + 1 + length <= span && i > 1; i += step)
            {
                const double c = crossCorrelation(i, length);
                if (c <= cp)
                    break;
                p = i;
                cp = c;
            }
        }
        if (p < 2 || p + 1 + length > span || cp < kMinRefineCorrelation)
            return false;
        const double a = crossCorrelation(p - 1, length), c = crossCorrelation(p + 1, length);
        const double denom = a - 2.0 * cp + c;
        const double shift = denom < 0.0 ? std::clamp((a - c) / (2.0 * denom), -0.5, 0.5) : 0.0;
        period = (p + shift) / k;
    }
    result = period;
    return true;
}

void PitchDetector::makeWindow(int length)
{
    if (length == fHannLength)
        return;
    // cos by rotation: a cosine per sample was most of the tuner's work
    fHannLength = length;
    const std::complex<double> turn = std::polar(1.0, 2.0 * M_PI / length);
    std::complex<double> z = std::polar(1.0, M_PI / length);
    for (int i = 0; i < length; ++i)
    {
        fHann[i] = 0.5 - 0.5 * z.real();
        z = { z.real() * turn.real() - z.imag() * turn.imag(), z.real() * turn.imag() + z.imag() * turn.real() };
    }
}

double PitchDetector::crossCorrelation(int lag, int length) const
{
    // Hann-weighted (makeWindow()), so changes of level within the span (an attack, a decay) don't bias the peak.
    // Summed in four lanes, which the compiler can do at once.
    constexpr int kLanes = 4;
    const double* const x = fSpan.data();
    const double* const y = x + lag;
    const double* const w = fHann.data();
    double xy[kLanes] = {}, xx[kLanes] = {}, yy[kLanes] = {};
    int i = 0;
    for (; i + kLanes <= length; i += kLanes)
    {
        for (int l = 0; l < kLanes; ++l)
        {
            const double wx = w[i + l] * x[i + l], wy = w[i + l] * y[i + l];
            xy[l] += wx * y[i + l];
            xx[l] += wx * x[i + l];
            yy[l] += wy * y[i + l];
        }
    }
    for (; i < length; ++i)
    {
        xy[0] += w[i] * x[i] * y[i];
        xx[0] += w[i] * x[i] * x[i];
        yy[0] += w[i] * y[i] * y[i];
    }
    const double sxy = xy[0] + xy[1] + xy[2] + xy[3];
    const double sxx = xx[0] + xx[1] + xx[2] + xx[3], syy = yy[0] + yy[1] + yy[2] + yy[3];
    return sxx > 0.0 && syy > 0.0 ? sxy / std::sqrt(sxx * syy) : 0.0;
}

} // namespace lunarrig
