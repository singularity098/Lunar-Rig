// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lunarrig {

// Several delay lines of one length, written together
class DelayBank {
public:
    void prepare(int lines, size_t longest)
    {
        size_t size = 1;
        while (size < longest + 4)
            size <<= 1;
        fMask = size - 1;
        // each line starts a little further on, or they'd all compete for the same cache sets
        fStride = size + 80;
        fBuffer.assign(fStride * static_cast<size_t>(lines), 0.0f);
        fWrite = 0;
    }
    void reset() { std::fill(fBuffer.begin(), fBuffer.end(), 0.0f); }
    void write(int line, float x) { fBuffer[static_cast<size_t>(line) * fStride + fWrite] = x; }
    // `delay` samples before what's written now (0: that itself)
    float read(int line, int delay) const
    {
        return fBuffer[static_cast<size_t>(line) * fStride + ((fWrite - static_cast<size_t>(delay)) & fMask)];
    }
    void advance() { fWrite = (fWrite + 1) & fMask; }

private:
    std::vector<float> fBuffer;
    size_t fMask = 0, fStride = 0, fWrite = 0;
};

// Turns every sound into hundreds of echoes within some milliseconds, for the reverbs (dsp/ReverbTank.hpp,
// dsp/EchoCloud.hpp; 2026-12-24): three steps of eight delays each, mixed through a Hadamard matrix, so what goes into
// one channel comes out of each of the eight as 64 echoes, and what goes into all as 512. It adds no colour and loses
// nothing, and what comes out of two channels has nothing in common. Real-time safe after prepare().
class Diffuser {
public:
    static constexpr int kChannels = 8;
    static constexpr int kSteps = 3;
    using Channels = std::array<float, kChannels>;

    // Non-RT
    void prepare(double sampleRate, double maxMs)
    {
        fSampleRate = sampleRate;
        fLongest = maxMs / 1000.0 * sampleRate;
        fLines.prepare(kDelays, static_cast<size_t>(std::ceil(fLongest)) + 8);
        fFadeStep = static_cast<float>(1.0 / (kFadeMs / 1000.0 * sampleRate));
        fTarget = delaysFor(fMs);
        reset();
    }

    // RT. How long it spreads a sound over; a change is crossfaded, and while one is, the newest waits its turn
    void setMs(double ms)
    {
        if (ms == fMs)
            return;
        fMs = ms;
        fTarget = delaysFor(ms);
        fPending = true;
        if (fFresh)
            take();
    }

    void reset()
    {
        fLines.reset();
        fFresh = true;
        take();
    }

    void process(Channels& x)
    {
        fFresh = false;
        if (fPending && fFade <= 0.0f)
        {
            fNext = fTarget;
            fFade = 1.0f;
            fPending = false;
        }
        for (int step = 0; step < kSteps; ++step)
        {
            float d[kChannels];
            for (int c = 0; c < kChannels; ++c)
            {
                const int line = step * kChannels + c;
                fLines.write(line, x[static_cast<size_t>(c)]);
                d[c] = fLines.read(line, fNow[static_cast<size_t>(line)]) * kFlips[step][c];
            }
            if (fFade > 0.0f)
                for (int c = 0; c < kChannels; ++c)
                {
                    const int line = step * kChannels + c;
                    d[c] = d[c] * fFade + fLines.read(line, fNext[static_cast<size_t>(line)]) * kFlips[step][c] * (1.0f - fFade);
                }
            hadamard8(d, x.data());
        }
        fLines.advance();
        if (fFade > 0.0f)
        {
            fFade -= fFadeStep;
            if (fFade <= 0.0f)
            {
                fNow = fNext;
                fFade = 0.0f;
            }
        }
    }

private:
    static constexpr int kDelays = kSteps * kChannels;
    static constexpr double kFadeMs = 60.0;
    using Delays = std::array<int, kDelays>;

    static constexpr float kFlips[kSteps][kChannels] = {
        { 1, -1, 1, 1, -1, 1, -1, -1 }, { 1, 1, -1, 1, -1, -1, 1, -1 }, { -1, 1, 1, -1, 1, -1, 1, 1 }
    };
    // Where each channel's delay falls within a diffuser step, in eighths of it
    static constexpr double kDiffuserPlaces[kSteps][kChannels] = {
        { 0.17, 3.61, 6.29, 1.48, 7.83, 4.37, 2.71, 5.56 },
        { 5.22, 0.41, 2.87, 7.64, 3.35, 6.58, 1.13, 4.79 },
        { 2.31, 7.42, 4.63, 0.28, 5.87, 1.69, 6.36, 3.14 },
    };
    static constexpr double kStepShares[kSteps] = { 0.55, 0.29, 0.16 };

    Delays delaysFor(double ms) const
    {
        Delays delays;
        for (int step = 0; step < kSteps; ++step)
        {
            const double span = std::min(ms / 1000.0 * fSampleRate, fLongest) * kStepShares[step];
            for (int c = 0; c < kChannels; ++c)
                delays[static_cast<size_t>(step * kChannels + c)] = static_cast<int>(span * kDiffuserPlaces[step][c] / kChannels);
        }
        return delays;
    }

    void take()
    {
        fNow = fTarget;
        fFade = 0.0f;
        fPending = false;
    }

    static void hadamard8(const float* x, float* y)
    {
        float a[8], b[8];
        for (int i = 0; i < 4; ++i)
        {
            a[2 * i] = x[i] + x[i + 4];
            a[2 * i + 1] = x[i] - x[i + 4];
        }
        for (int i = 0; i < 4; ++i)
        {
            b[2 * i] = a[i] + a[i + 4];
            b[2 * i + 1] = a[i] - a[i + 4];
        }
        for (int i = 0; i < 4; ++i)
        {
            y[2 * i] = (b[i] + b[i + 4]) * 0.35355339f;
            y[2 * i + 1] = (b[i] - b[i + 4]) * 0.35355339f;
        }
    }

    double fSampleRate = 48000.0;
    double fLongest = 1.0;
    double fMs = 25.0;
    DelayBank fLines;
    Delays fNow {}, fNext {}, fTarget {};
    float fFade = 0.0f, fFadeStep = 0.0f; // 1 (fNow) to 0 (fNext) while a change is being crossfaded
    bool fPending = false;
    bool fFresh = true; // nothing has gone through since reset(): changes are taken at once
};

} // namespace lunarrig
