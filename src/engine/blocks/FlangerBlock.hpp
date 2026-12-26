// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Flanger: a short swept delay with feedback (high feedback gives the jet; below zero the delayed sound is turned over,
// in the mix as well as in what's fed back: the hollow sound). What's fed back has a headroom, so it rings, not clips.
// The sweep is exponential around the Manual delay, so the comb notches move evenly in pitch. Tempo sync. In
// stereo, the right side's LFO is offset by Width. Dry Lows keeps what's under it out of the flanger, for a bass. No config.
extern const BlockDescriptor kFlangerBlockDescriptor;

enum FlangerParam {
    kFlangerParamRate,     // Hz; when synced, the same knob picks a note value (rateNoteIndex)
    kFlangerParamSync,     // toggle
    kFlangerParamDepth,    // %: 100% sweeps two octaves each way
    kFlangerParamManual,   // ms, the centre delay
    kFlangerParamFeedback, // %, -95..95
    kFlangerParamMix,      // %
    kFlangerParamWidth,    // %
    kFlangerParamDryLows,  // Hz, what's below stays dry; off at the bottom of the range
    kFlangerParamCount
};

} // namespace lunarrig
