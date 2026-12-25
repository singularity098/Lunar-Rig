// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/ChordShifter.hpp"

#include <algorithm>
#include <cstdint>

namespace lunarrig {

// Retune's shifter: one voice of the ChordShifter, in place
class RetuneShifter {
public:
    // Non-RT
    void prepare(double sampleRate)
    {
        fShifter.prepare(sampleRate);
        fShifter.voice(0).setReach(false); // (within an octave up it seldom needs it: left as it was)
    }

    // RT from here on
    void reset() { fShifter.reset(); }
    void setRatio(double ratio) { fShifter.set(0, ratio); }
    double ratio() const { return fShifter.voice(0).ratio(); }

    // Chords by the PartialModel (the default), or everything spliced, as until 2026-12-23
    void setPoly(bool poly) { fShifter.voice(0).setPoly(poly); }

    double delay() const { return fShifter.voice(0).delay(); }
    bool shifting() const { return fShifter.voice(0).shifting(); }
    int takeovers() const { return fShifter.voice(0).takeovers(); } // the times the model took over, for tests
    bool modelPlays() const { return fShifter.voice(0).modelPlays(); }

    void process(float* const* io, uint32_t numChannels, uint32_t frames)
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        for (uint32_t start = 0; start < frames; start += ChordShifter<1>::kChunk)
        {
            const uint32_t n = std::min(ChordShifter<1>::kChunk, frames - start);
            fShifter.run(io, numChannels, start, n);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                for (uint32_t k = 0; k < n; ++k)
                    io[ch][start + k] = fShifter.out(0, ch, k);
        }
    }

private:
    ChordShifter<1> fShifter;
};

} // namespace lunarrig
