// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Rotary speaker (Leslie): the highs go to a spinning horn, the lows to a slower drum. Each is loudest and brightest
// where it faces the microphone, and there its Doppler pitch shift goes through zero; the horn is heard off the
// cabinet's walls too. Two virtual microphones Width apart make the stereo image. Switching Speed makes the horn and
// drum speed up or slow down at their own rates, scaled by Ramp. Drive overdrives the amp in front, at the same level.
// No config.
extern const BlockDescriptor kRotaryBlockDescriptor;

enum RotaryParam {
    kRotaryParamSpeed,   // choice: Slow, Fast (map a footswitch to it)
    kRotaryParamSlow,    // Hz, horn rotation at Slow
    kRotaryParamFast,    // Hz, horn rotation at Fast
    kRotaryParamRamp,    // %, how long speed changes take (100% is the real thing's few seconds)
    kRotaryParamDrive,   // %
    kRotaryParamBalance, // dB, horn against drum
    kRotaryParamWidth,   // %
    kRotaryParamMix,     // %
    kRotaryParamCount
};

} // namespace lunarrig
