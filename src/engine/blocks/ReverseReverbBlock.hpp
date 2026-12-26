// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Reverse Reverb: the swell of shoegaze (2026-12-26). Every note's reverb comes in from nothing, gets louder and brighter over
// Time and stops, like a tape of a reverb played backwards; the multi-effects of the late 80s made it this way, from a
// cloud of echoes that rises instead of fading. The notes themselves stay the right way round (the Reverse Delay turns
// them), and there's no gate: whatever is played swells, chords over chords. No config.
extern const BlockDescriptor kReverseReverbBlockDescriptor;

enum ReverseReverbParam {
    kReverseRevParamTime,   // ms, from the note to the top of its swell (synced: the note it lasts)
    kReverseRevParamSync,   // toggle
    kReverseRevParamRise,   // dB, how far the swell climbs
    kReverseRevParamTail,   // ms, how long it takes to stop
    kReverseRevParamTone,   // Hz, low-pass
    kReverseRevParamLowCut, // Hz
    kReverseRevParamMix,    // %
    kReverseRevParamCount
};

} // namespace lunarrig
