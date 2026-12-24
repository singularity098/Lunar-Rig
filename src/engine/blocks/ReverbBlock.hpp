// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Studio reverb: a room, a hall or a plate. The room and the hall are the walls' first reflections, then a dense tail
// (dsp/ReverbTank.hpp); the plate is dense from its first moment, with the lows ringing longest, as an EMT 140 does.
// In stereo the tail is fully stereo; in mono the two sides are summed. No config.
extern const BlockDescriptor kReverbBlockDescriptor;

enum ReverbParam {
    kReverbParamType,     // choice: ReverbType
    kReverbParamDecay,    // seconds (RT60 at 1 kHz; the lows and highs have theirs, by Type and Damping)
    kReverbParamPreDelay, // ms
    kReverbParamDamping,  // % high-frequency damping inside the tank
    kReverbParamLowCut,   // Hz, on the wet signal; off at the bottom of the range
    kReverbParamHighCut,  // Hz, on the wet signal; off at the top of the range
    kReverbParamWidth,    // % stereo width of the wet signal
    kReverbParamMix,      // %
    kReverbParamCount
};

enum class ReverbType { Room, Hall, Plate };

} // namespace lunarrig
