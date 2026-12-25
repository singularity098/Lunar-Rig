// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Bitcrusher / lo-fi: fewer bits (quantization grit) and a lower sample rate (aliasing, on purpose), then a
// low-pass to tame it. The bits cover the playing's own recent peak, as a sampler's do with its input set right, so a
// setting sounds the same whatever comes in. The held steps are band-limited (4x oversampling, PolyBLEP): the only
// aliases are the lower rate's own, at any host rate. No config.
extern const BlockDescriptor kBitcrusherBlockDescriptor;

enum BitcrusherParam {
    kCrushParamBits, // 1..16 (fractional values give in-between step sizes)
    kCrushParamRate, // Hz, the reduced sample rate; off at the top of the range
    kCrushParamTone, // Hz, low-pass after; off at the top of the range
    kCrushParamMix,  // %
    kCrushParamCount
};

} // namespace lunarrig
