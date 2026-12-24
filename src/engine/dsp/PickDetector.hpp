// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lunarrig {

// Picks, as soon as they can be told, also over strings still ringing (for the CapoShifter, 2026-12-24).
//
// A pick is a burst above 3 kHz, where a ringing string has died down already. So: the last millisecond's energy up
// there against the loudest millisecond of the 40 ms before it (longer than the longest string's period, whose edge
// comes round once each), and a pick is twice that. On 8 minutes of the owner's recordings it finds 350 of 446 picked
// notes a millisecond in; the one before it, a jump of 10 dB in the waveform's slope, found 147.
class PickDetector {
public:
    static constexpr double kHighPassHz = 3000.0;
    static constexpr int kMemory = 40;         // milliseconds
    static constexpr int kSkip = 2;            // ... up to so many before now
    static constexpr float kJump = 2.0f;       // in energy
    static constexpr float kFloor = 3e-9f;     // -85 dBFS up there: quieter is no pick
    static constexpr double kHoldMs = 20.0;    // the shortest time between two

    // Non-RT
    void prepare(double sampleRate)
    {
        fHighPass.setHighPass(sampleRate, std::min(kHighPassHz, 0.4 * sampleRate));
        fBlock = std::max(1, static_cast<int>(std::lround(0.001 * sampleRate)));
        fSquares.assign(static_cast<size_t>(fBlock), 0.0f);
        fHoldFor = static_cast<int>(kHoldMs * 0.001 * sampleRate);
        reset();
    }

    // RT
    void reset()
    {
        fHighPass.reset();
        std::fill(fSquares.begin(), fSquares.end(), 0.0f);
        fPeaks.fill(0.0f);
        fAt = 0;
        fSum = 0.0;
        fPeak = fBefore = 0.0f;
        fNewest = 0;
        fHold = 0;
    }

    // Whether a pick is found at this sample
    bool process(float x)
    {
        // (a bad sample would stay in the filter)
        const float h = fHighPass.process(x > -1e4f && x < 1e4f ? x : 0.0f);
        const float square = h * h;
        fSum += static_cast<double>(square) - fSquares[static_cast<size_t>(fAt)];
        fSquares[static_cast<size_t>(fAt)] = square;
        const float energy = std::max(0.0f, static_cast<float>(fSum)) / static_cast<float>(fBlock);
        fPeak = std::max(fPeak, energy);
        if (++fAt == fBlock)
        {
            // a millisecond is over: its peak goes into the memory (and the sum is made afresh, so no error stays in it)
            fAt = 0;
            fSum = 0.0;
            for (const float s : fSquares)
                fSum += s;
            fNewest = (fNewest + 1) % static_cast<int>(fPeaks.size());
            fPeaks[static_cast<size_t>(fNewest)] = fPeak;
            fPeak = 0.0f;
            fBefore = 0.0f;
            for (int k = kSkip - 1; k < static_cast<int>(fPeaks.size()); ++k)
                fBefore = std::max(fBefore, fPeaks[static_cast<size_t>((fNewest - k + 2 * static_cast<int>(fPeaks.size()))
                                                                      % static_cast<int>(fPeaks.size()))]);
        }
        if (fHold > 0)
        {
            --fHold;
            return false;
        }
        if (!(energy > kFloor && energy > kJump * fBefore))
            return false;
        fHold = fHoldFor;
        return true;
    }

private:
    Biquad fHighPass;
    std::vector<float> fSquares; // the last millisecond's
    std::array<float, kMemory + kSkip> fPeaks {}; // the loudest moment of each millisecond before
    double fSum = 0.0;
    float fPeak = 0.0f, fBefore = 0.0f;
    int fBlock = 48, fAt = 0, fNewest = 0, fHold = 0, fHoldFor = 960;
};

} // namespace lunarrig
