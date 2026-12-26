// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Analog delay: a bucket brigade, the chip that hands the sound along as charge from one capacitor to the next. Time is
// its clock, so turning it bends the pitch of what's in the chip, and a longer time samples the sound more coarsely and
// darkens it. A compander round the chip keeps its noise down, and lets the start of every pick through hot, which grits
// it. Each repeat is murkier than the one before, and near the top of Feedback they feed themselves. The repeats are
// mono. Tempo sync. No config.
extern const BlockDescriptor kAnalogDelayBlockDescriptor;

enum AnalogDelayParam {
    kAnalogParamTime,     // ms; when synced, the same knob picks a note value (timeNoteIndex)
    kAnalogParamSync,     // toggle
    kAnalogParamFeedback, // %
    kAnalogParamMix,      // %
    kAnalogParamType,     // choice: AnalogDelayType
    kAnalogParamTone,     // %: the filters round the chip, 50 as the pedal has them, an octave either way
    kAnalogParamDrive,    // %: how hard the chip is driven
    kAnalogParamMod,      // %: how far the clock wavers
    kAnalogParamRate,     // Hz, how fast
    kAnalogParamCount
};

// After the DM-2 (one short chip), the Deluxe Memory Man (two, brighter, with a hot preamp) and the Carbon Copy (two,
// the darkest)
enum class AnalogDelayType { Compact, Memory, Carbon };

constexpr double kAnalogMinMs = 20.0, kAnalogMaxMs = 1000.0;
constexpr double kAnalogSyncMaxMs = 1200.0; // the longest synced time (a longer note is halved)

} // namespace lunarrig
