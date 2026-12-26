// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Chorus in four types: Classic (one voice, like a CE-2), Dimension (two lines swept opposite ways, each side one of
// them less some of the other, like a Dimension D: wide and still), Tri (three voices a third of a cycle apart, lush)
// and Vibrato (one voice, wet only, on a sine). In stereo the voices' LFOs are offset between the sides by Width. Dry
// Lows keeps what's under it out of the chorus, for a bass (a CE-2B's way). No config.
extern const BlockDescriptor kChorusBlockDescriptor;

enum ChorusParam {
    kChorusParamRate,  // Hz
    kChorusParamDepth, // %
    kChorusParamMix,   // %
    kChorusParamType,  // choice: ChorusType
    kChorusParamTone,  // Hz, low-pass on the wet signal; off at the top of the range
    kChorusParamWidth, // %
    kChorusParamDryLows, // Hz, what's below stays dry; off at the bottom of the range
    kChorusParamCount
};

enum class ChorusType { Classic, Dimension, Tri, Vibrato };

} // namespace lunarrig
