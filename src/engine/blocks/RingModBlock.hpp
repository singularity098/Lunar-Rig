// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Ring modulator: the signal times a carrier (sine or square), giving sum and difference tones: bells, robots and
// clangs. As loud as what comes in, and multiplied at 4x the sample rate, so nothing folds back. An LFO can sweep the
// carrier's frequency. No config.
extern const BlockDescriptor kRingModBlockDescriptor;

enum RingModParam {
    kRingParamFrequency, // Hz
    kRingParamMix,       // %
    kRingParamRate,      // Hz, LFO
    kRingParamDepth,     // %: 100% sweeps an octave each way
    kRingParamWave,      // choice: Sine, Square
    kRingParamCount
};

} // namespace lunarrig
