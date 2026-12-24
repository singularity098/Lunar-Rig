// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace lunarrig {

// Finds steady whines that aren't harmonics of the mains (a switching power supply's or an LED driver's carrier and its
// sidebands, a computer's clock, a monitor's whine) in what the HumField leaves of a quiet input: it collects a stretch
// of it and looks for the sharp peaks in its spectrum, an FFT spread over the following samples, a few butterflies a
// sample, so no buffer takes longer than another.
//
// Real-time safe after prepare(): process() doesn't allocate.
class ToneFinder {
public:
    static constexpr int kMaxFound = 32;

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        // ~0.6 s or more: bins under 1.5 Hz apart, so the sidebands of a carrier 120 Hz apart, and two tones 5 Hz
        // apart, come out as separate peaks
        fN = 1024;
        while (fN < 0.6 * sampleRate)
            fN *= 2;
        fLog2N = 0;
        while ((1 << fLog2N) < fN)
            ++fLog2N;
        fBuffer.assign(static_cast<size_t>(fN), {});
        fTwiddle.resize(static_cast<size_t>(fN / 2));
        for (int k = 0; k < fN / 2; ++k)
            fTwiddle[static_cast<size_t>(k)] = std::polar(1.0f, static_cast<float>(-2.0 * M_PI * k / fN));
        fPower.assign(static_cast<size_t>(fN / 2), 0.0f);
        reset();
    }

    // RT, once a mains cycle. The mains' exact frequency: its harmonics aren't whines (a computer's clock may be half a
    // hertz from one)
    void setMains(double hz)
    {
        if (fStage != Stage::Collect)
            return;
        fMainsLow = fFill == 0 ? hz : std::min(fMainsLow, hz);
        fMainsHigh = fFill == 0 ? hz : std::max(fMainsHigh, hz);
    }

    // RT. The next sample of what's left once everything known has been taken away, and whether nothing is played
    void process(float x, bool quiet)
    {
        if (fStage != Stage::Collect)
        {
            analyse();
            return;
        }
        if (!quiet)
        {
            fFill = 0;
            fInSum = 0.0;
            return;
        }
        fBuffer[static_cast<size_t>(fFill)] = { x, 0.0f };
        fInSum += double(x) * x;
        if (++fFill >= fN)
        {
            fStage = Stage::Window;
            fWork = 0;
        }
    }

    // RT. The whines found since clearFound(): frequency and amplitude
    int found() const { return fFound; }
    double foundHz(int k) const { return fFoundHz[k]; }
    float foundLevel(int k) const { return fFoundLevel[k]; }
    void clearFound() { fFound = 0; }

    void reset()
    {
        fStage = Stage::Collect;
        fFill = 0;
        fInSum = 0.0;
        fFound = 0;
    }

private:
    static constexpr int kButterfliesPerSample = 8;
    static constexpr int kBinsPerSample = 4;
    static constexpr int kRefHalf = 64; // bins either side for a peak's surroundings

    enum class Stage { Collect, Window, Bitrev, Fft, Power, Scan };

    // The FFT and the peak search, a little each sample
    void analyse()
    {
        switch (fStage)
        {
        case Stage::Window:
            for (int n = 0; n < kButterfliesPerSample * 2 && fWork < fN; ++n, ++fWork)
            {
                const float w = 0.5f - 0.5f * std::cos(static_cast<float>(2.0 * M_PI * fWork / fN));
                fBuffer[static_cast<size_t>(fWork)] *= w;
            }
            if (fWork >= fN)
            {
                fStage = Stage::Bitrev;
                fWork = 0;
            }
            break;
        case Stage::Bitrev:
            for (int n = 0; n < kButterfliesPerSample * 2 && fWork < fN; ++n, ++fWork)
            {
                int r = 0;
                for (int b = 0, v = fWork; b < fLog2N; ++b, v >>= 1)
                    r = (r << 1) | (v & 1);
                if (r > fWork)
                    std::swap(fBuffer[static_cast<size_t>(fWork)], fBuffer[static_cast<size_t>(r)]);
            }
            if (fWork >= fN)
            {
                fStage = Stage::Fft;
                fWork = 0;
                fSpan = 1;
            }
            break;
        case Stage::Fft:
            // fWork counts butterflies within the current stage (span = half the group size)
            for (int n = 0; n < kButterfliesPerSample; ++n)
            {
                const int group = fWork / fSpan, j = fWork % fSpan;
                const int i0 = group * 2 * fSpan + j, i1 = i0 + fSpan;
                const std::complex<float> t = fTwiddle[static_cast<size_t>(j * (fN / (2 * fSpan)))] * fBuffer[static_cast<size_t>(i1)];
                fBuffer[static_cast<size_t>(i1)] = fBuffer[static_cast<size_t>(i0)] - t;
                fBuffer[static_cast<size_t>(i0)] += t;
                if (++fWork >= fN / 2)
                {
                    fWork = 0;
                    fSpan *= 2;
                    if (fSpan >= fN)
                    {
                        fStage = Stage::Power;
                        break;
                    }
                }
            }
            break;
        case Stage::Power:
            for (int n = 0; n < kButterfliesPerSample * 2 && fWork < fN / 2; ++n, ++fWork)
                fPower[static_cast<size_t>(fWork)] = std::norm(fBuffer[static_cast<size_t>(fWork)]);
            if (fWork >= fN / 2)
            {
                fStage = Stage::Scan;
                fBinHz = fSampleRate / fN;
                fLo = std::max(kRefHalf + 4, static_cast<int>(kMinHz / fBinHz));
                fHi = std::min(fN / 2 - kRefHalf - 4, static_cast<int>(std::min(kMaxHz, 0.45 * fSampleRate) / fBinHz));
                fWork = fLo;
                fRefSum = 0.0;
                for (int k = fLo - kRefHalf; k <= fLo + kRefHalf; ++k)
                    fRefSum += fPower[static_cast<size_t>(k)];
            }
            break;
        case Stage::Scan:
            for (int n = 0; n < kBinsPerSample && fWork < fHi; ++n, ++fWork)
            {
                const int k = fWork;
                const float* P = fPower.data();
                const float ref = static_cast<float>(fRefSum / (2 * kRefHalf + 1));
                fRefSum += P[k + kRefHalf + 1] - P[k - kRefHalf];
                if (P[k] < kPeakRatio * ref)
                    continue;
                bool isMax = true;
                for (int j = 1; j <= 3 && isMax; ++j)
                    isMax = P[k] > P[k - j] && P[k] >= P[k + j];
                if (!isMax)
                    continue;
                // where between the bins: a parabola through the log powers
                const double l0 = std::log(P[k - 1] + 1e-30), l1 = std::log(P[k] + 1e-30), l2 = std::log(P[k + 1] + 1e-30);
                const double den = l0 - 2.0 * l1 + l2;
                const double off = den < 0.0 ? std::clamp(0.5 * (l0 - l2) / den, -0.5, 0.5) : 0.0;
                const double hz = (k + off) * fBinHz;
                // the mains' harmonics are the HumField's own
                const double h = std::round(2.0 * hz / (fMainsLow + fMainsHigh)); // (it moves h times as far as the mains)
                if (hz > h * fMainsLow - kMainsGuardHz && hz < h * fMainsHigh + kMainsGuardHz)
                    continue;
                consider(hz, P[k]);
            }
            if (fWork >= fHi)
            {
                fStage = Stage::Collect;
                fFill = 0;
                fInSum = 0.0;
            }
            break;
        case Stage::Collect:
            break;
        }
    }

    // A peak found at hz with power p
    void consider(double hz, float p)
    {
        // a Hann-windowed sine of amplitude A has |X| = A N / 4 at its peak
        const float amp = 4.0f * std::sqrt(p) / static_cast<float>(fN);
        // and it must matter against what came in
        const float inPower = static_cast<float>(fInSum / fN);
        if (0.5f * amp * amp < kMinShare * inPower)
            return;
        int slot = fFound;
        if (fFound >= kMaxFound)
        {
            // in place of the weakest, if that's weaker
            slot = 0;
            for (int k = 1; k < fFound; ++k)
                if (fFoundLevel[k] < fFoundLevel[slot])
                    slot = k;
            if (fFoundLevel[slot] >= amp)
                return;
        }
        else
            ++fFound;
        fFoundHz[slot] = hz;
        fFoundLevel[slot] = amp;
    }

    static constexpr double kMinHz = 150.0;
    static constexpr double kMaxHz = 20000.0;
    static constexpr float kPeakRatio = 20.0f;   // a peak's power against its surroundings' mean (13 dB)
    static constexpr float kMinShare = 0.001f;   // of the stretch's power
    static constexpr double kMainsGuardHz = 0.3; // either side of each harmonic of the mains

    double fSampleRate = 48000.0;
    double fMainsLow = 60.0, fMainsHigh = 60.0; // while it collected
    int fN = 0, fLog2N = 0;
    std::vector<std::complex<float>> fBuffer, fTwiddle;
    std::vector<float> fPower;
    Stage fStage = Stage::Collect;
    int fFill = 0, fWork = 0, fSpan = 1, fLo = 0, fHi = 0;
    double fInSum = 0.0, fRefSum = 0.0, fBinHz = 1.0;
    int fFound = 0;
    double fFoundHz[kMaxFound] = {};
    float fFoundLevel[kMaxFound] = {};
};

} // namespace lunarrig
