// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Tremolo in six types: sine, triangle and square volume tremolo; opto (a lamp that flashes and a
// photocell that shorts the sound while it's lit, quick to and slow from it, as in a blackface amp); harmonic (lows and highs pulse in turns, like a brownface Fender);
// and pan (auto-pan in stereo, plain tremolo in mono). Tempo sync. No config.
extern const BlockDescriptor kTremoloBlockDescriptor;

enum TremoloParam {
    kTremParamRate,  // Hz; when synced, the same knob picks a note value (rateNoteIndex)
    kTremParamSync,  // toggle
    kTremParamDepth, // %
    kTremParamType,  // choice: TremoloType
    kTremParamLevel, // dB
    kTremParamCount
};

enum class TremoloType { Sine, Triangle, Square, Opto, Harmonic, Pan };

} // namespace lunarrig
