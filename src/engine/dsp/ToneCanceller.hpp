// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace lunarrig {

// Removes steady whines that aren't harmonics of the mains (a switching power supply's or an LED driver's carrier and
// its sidebands, a monitor's whine) by subtracting them, like the HumCanceller does the hum: the guitar goes through
// untouched.
//
// While the input is quiet (the HumCanceller says when), it collects a stretch of the input, less the tones it already
// tracks, and finds the sharp peaks in its spectrum (an FFT spread over the following samples, a few butterflies a
// sample, so no buffer takes longer than another). Each peak gets an oscillator; while quiet, its amplitude and phase
// are learnt by LMS and its frequency follows the drift of that phase. Under notes the oscillators run on as they
// were, and after a long note the subtraction fades out until it's quiet again. Tones that die away are dropped.
//
// Real-time safe after prepare(): process() doesn't allocate.
class ToneCanceller {
public:
    static constexpr int kMaxTones = 24;

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fTwoPiOverRate = 2.0 * M_PI / sampleRate;
        fMinLearn = static_cast<int>(0.5 * sampleRate / kBlock);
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
        fLearnRate = static_cast<float>(1.0 / (kLearnTime * sampleRate));
        fFreqGain = 0.3;
        fFadeStart = static_cast<int>(kFadeStart * sampleRate);
        fFadeEnd = static_cast<int>(kFadeEnd * sampleRate);
        fCoef = static_cast<float>(std::exp(-1.0 / (0.01 * sampleRate)));
        reset();
    }

    void setMains(double hz) { fMains = hz < 55.0 ? 50.0 : 60.0; }
    void setAmount(float amount) { fAmount = std::clamp(amount, 0.0f, 1.0f); }

    // RT. What to take away from the next input sample: the tones now, scaled by Amount and the fade (so it can go
    // before the HumCanceller, which then never learns them)
    float estimate()
    {
        float est = 0.0f;
        for (int k = 0; k < fCount; ++k)
            est += fTones[k].a.real() * fTones[k].z.real() - fTones[k].a.imag() * fTones[k].z.imag();
        fEstimate = est;
        return fAmount * fScale * est;
    }

    // RT. After estimate(): err is what's left of that sample once everything (the tones, the hum) is taken away, as
    // if the tones had been taken away in full; learn is how quiet it is (0..1, the HumCanceller's learning())
    void update(float err, float learn)
    {
        err += (1.0f - fAmount * fScale) * fEstimate;

        if (learn > 1e-3f)
        {
            fQuiet = 0;
            const float step = 2.0f * fLearnRate * learn * err;
            for (int k = 0; k < fCount; ++k)
                fTones[k].a += step * std::conj(fTones[k].z);
        }
        else if (fQuiet < fFadeEnd)
            ++fQuiet;

        // advance the oscillators
        for (int k = 0; k < fCount; ++k)
            fTones[k].z *= fTones[k].w;
        if (++fTick >= kBlock)
        {
            fTick = 0;
            everyBlock(learn);
        }

        // find new tones in what's left (not while holding)
        if (learn >= kCollectLearn && fStage == Stage::Collect && !fHold)
        {
            fBuffer[static_cast<size_t>(fFill)] = { err, 0.0f };
            fInSum += double(err) * err;
            if (++fFill >= fN)
            {
                fStage = Stage::Window;
                fWork = 0;
            }
        }
        else if (fStage == Stage::Collect)
        {
            fFill = 0;
            fInSum = 0.0;
        }
        if (fStage != Stage::Collect)
            analyse();

        // the subtraction fades out after a long note, since the oscillators may have drifted
        const float hold = std::clamp(static_cast<float>(fFadeEnd - fQuiet) / static_cast<float>(fFadeEnd - fFadeStart),
            0.0f, 1.0f);
        fScale = hold + (fScale - hold) * fCoef;
    }

    // RT. Both at once, for a signal with nothing else taken away: returns x less the tones
    float process(float x, float learn)
    {
        const float y = x - estimate();
        update(y, learn);
        return y;
    }

    void reset()
    {
        fCount = 0;
        fStage = Stage::Collect;
        fFill = 0;
        fInSum = 0.0;
        fTick = 0;
        fQuiet = 0;
        fScale = 1.0f;
        fEstimate = 0.0f;
    }

    // Hold: keep the tones it has (their phase and frequency are still followed while quiet), find no new ones
    void setHold(bool hold) { fHold = hold; }

    // RT. The oscillators are out of step (the block was bypassed, so update() wasn't called): learn them afresh
    void resync()
    {
        for (int k = 0; k < fCount; ++k)
        {
            fTones[k].a = fTones[k].last = {};
            fTones[k].learnt = 0;
        }
    }

    // RT. Adds a tone at hz that was found at amplitude level before (a saved profile's), to be learnt while quiet
    void addTone(double hz, float level)
    {
        if (fCount >= kMaxTones || !(hz >= kMinHz && hz < 0.45 * fSampleRate) || !(level > 0.0f && level < 1.0f))
            return;
        Tone& t = fTones[fCount++];
        t.omega = 2.0 * M_PI * hz / fSampleRate;
        t.w = std::polar(1.0f, static_cast<float>(t.omega));
        t.z = { 1.0f, 0.0f };
        t.a = t.last = {};
        t.peak = t.found = level;
        t.learnt = 0;
    }

    int toneCount() const { return fCount; }
    double toneFrequency(int k) const { return std::arg(fTones[k].w) / (2.0 * M_PI) * fSampleRate; }
    float toneLevel(int k) const { return std::abs(fTones[k].a); }

private:
    static constexpr double kLearnTime = 0.15; // s
    static constexpr double kFadeStart = 1.5;  // s into a note
    static constexpr double kFadeEnd = 3.0;
    static constexpr int kBlock = 256;         // samples between frequency updates
    static constexpr int kButterfliesPerSample = 8;
    static constexpr int kBinsPerSample = 4;
    static constexpr int kRefHalf = 64;        // bins either side for a peak's surroundings

    struct Tone {
        std::complex<float> a;    // amplitude and phase
        std::complex<float> z;    // the oscillator
        std::complex<float> w;    // its step
        std::complex<float> last; // a, a block ago
        double omega = 0.0;       // radians per sample
        float peak = 0.0f;        // the most it has held
        float found = 0.0f;       // the amplitude it was found at
        int learnt = 0;           // blocks it has learnt for (up to fMinLearn)
    };

    enum class Stage { Collect, Window, Bitrev, Fft, Power, Scan };

    void everyBlock(float learn)
    {
        for (int k = 0; k < fCount; ++k)
        {
            Tone& t = fTones[k];
            // keep the oscillator on the unit circle
            t.z /= std::abs(t.z);
            const float level = std::abs(t.a);
            // while quiet, a phase that keeps turning means the frequency is off: follow it
            if (learn > 0.9f && level > 0.0f && std::abs(t.last) > 0.0f)
            {
                const double turn = std::arg(t.a * std::conj(t.last)) / kBlock;
                t.omega += fFreqGain * std::clamp(turn, -0.02 * fTwoPiOverRate, 0.02 * fTwoPiOverRate) * learn;
                t.w = std::polar(1.0f, static_cast<float>(t.omega));
            }
            t.last = t.a;
            t.peak = std::max(t.peak, level);
            if (learn > 0.9f && t.learnt < fMinLearn)
                ++t.learnt;
        }
        // drop tones that have died away, or turned out to hold little of what was found (not while holding)
        if (learn > 0.9f && !fHold)
            for (int k = 0; k < fCount;)
            {
                const Tone& t = fTones[k];
                const float level = std::abs(t.a);
                if (t.learnt >= fMinLearn && (level < 0.1f * t.peak || level < 0.2f * t.found))
                    fTones[k] = fTones[--fCount];
                else
                    ++k;
            }
    }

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
                // the mains' harmonics are the HumCanceller's
                const double h = hz / fMains;
                if (std::abs(h - std::round(h)) * fMains < kMainsGuardHz)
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

    // A peak found at hz with power p: track it unless a tone already does
    void consider(double hz, float p)
    {
        // a Hann-windowed sine of amplitude A has |X| = A N / 4 at its peak
        const float amp = 4.0f * std::sqrt(p) / static_cast<float>(fN);
        // and it must matter against what came in: at least 1% of the stretch's power (in a band of its own)
        const float inPower = static_cast<float>(fInSum / fN);
        if (0.5f * amp * amp < kMinShare * inPower)
            return;
        for (int k = 0; k < fCount; ++k)
            if (std::abs(toneFrequency(k) - hz) < 2.5 * fBinHz)
                return;
        int slot = fCount;
        if (fCount >= kMaxTones)
        {
            // replace the weakest, if it's weaker
            slot = 0;
            for (int k = 1; k < fCount; ++k)
                if (std::abs(fTones[k].a) < std::abs(fTones[slot].a))
                    slot = k;
            if (std::abs(fTones[slot].a) >= amp)
                return;
        }
        else
            ++fCount;
        Tone& t = fTones[slot];
        t.omega = 2.0 * M_PI * hz / fSampleRate;
        t.w = std::polar(1.0f, static_cast<float>(t.omega));
        t.z = { 1.0f, 0.0f };
        t.a = t.last = {};
        t.peak = 0.0f;
        t.found = amp;
        t.learnt = 0;
    }

    static constexpr float kCollectLearn = 0.6f; // how quiet the stretch it looks at must stay
    static constexpr double kMinHz = 150.0;
    static constexpr double kMaxHz = 20000.0;
    static constexpr float kPeakRatio = 20.0f;   // a peak's power against its surroundings' mean (13 dB)
    static constexpr float kMinShare = 0.001f;   // of the stretch's power
    static constexpr double kMainsGuardHz = 2.0; // either side of each harmonic of the mains

    double fSampleRate = 48000.0;
    double fTwoPiOverRate = 2.0 * M_PI / 48000.0;
    double fMains = 60.0;
    float fAmount = 1.0f;
    Tone fTones[kMaxTones];
    int fCount = 0;
    float fLearnRate = 0.0f;
    double fFreqGain = 0.3;
    int fMinLearn = 1;
    int fTick = 0;
    float fEstimate = 0.0f;
    int fQuiet = 0, fFadeStart = 0, fFadeEnd = 1;
    float fScale = 1.0f, fCoef = 0.0f;
    bool fHold = false;

    // the analysis
    int fN = 0, fLog2N = 0;
    std::vector<std::complex<float>> fBuffer, fTwiddle;
    std::vector<float> fPower;
    Stage fStage = Stage::Collect;
    int fFill = 0, fWork = 0, fSpan = 1, fLo = 0, fHi = 0;
    double fInSum = 0.0, fRefSum = 0.0, fBinHz = 1.0;
};

} // namespace lunarrig
