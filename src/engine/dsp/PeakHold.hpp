// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

// The level the dynamics blocks listen to: the highest peak of the last few milliseconds. A rectified wave falls to
// nothing twice a cycle, and a compressor or gate that follows it wavers with it: it settles short of what its curve
// says, and distorts low notes. This stays put over a cycle as long as the window, rises at once, and lets go a
// window after the last peak whatever the level was (an envelope that falls exponentially takes longer the louder the
// note was: over 100 ms from a chug down to a gate's threshold).
class PeakHold {
public:
    // Any time (RT): the window's length. What is held stays.
    void setWindow(double sampleRate, double ms)
    {
        fBlock = std::max(1, static_cast<int>(std::lround(ms * 0.001 * sampleRate / kBlocks)));
    }

    void reset()
    {
        fPeaks.fill(0.0f);
        fNow = fHeld = 0.0f;
        fAt = fNewest = 0;
    }

    // One sample's level (rectified); returns the highest of the window (its length, up to an eighth longer)
    float process(float level)
    {
        fNow = std::max(fNow, level);
        const float held = std::max(fHeld, fNow);
        if (++fAt >= fBlock)
        {
            fAt = 0;
            fNewest = (fNewest + 1) % kBlocks;
            fPeaks[static_cast<size_t>(fNewest)] = fNow;
            fNow = 0.0f;
            fHeld = *std::max_element(fPeaks.begin(), fPeaks.end());
        }
        return held;
    }

private:
    static constexpr int kBlocks = 8;
    std::array<float, kBlocks> fPeaks {}; // each block's peak
    float fNow = 0.0f;                    // the block under way
    float fHeld = 0.0f;                   // the highest of fPeaks
    int fBlock = 90, fAt = 0, fNewest = 0;
};

} // namespace lunarrig
