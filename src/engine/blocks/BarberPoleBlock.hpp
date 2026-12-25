// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Barber-pole phaser: a sweep that rises (or falls) forever, like the stripes on a barber's pole. The chain's phase is
// turned round, by the same angle at every frequency (as a frequency shifter does, very slowly), so its notches all
// move one way without end, each reaching the next one's place after a cycle. Tempo sync (one cycle per note value).
// No config.
extern const BlockDescriptor kBarberPoleBlockDescriptor;

enum BarberPoleParam {
    kBarberParamRate,      // Hz, notches past each pitch per second; when synced, a note value (rateNoteIndex)
    kBarberParamSync,      // toggle
    kBarberParamDirection, // choice: Up, Down
    kBarberParamStages,    // choice: 4, 6, 8 stages
    kBarberParamFeedback,  // %
    kBarberParamWidth,     // %
    kBarberParamMix,       // %
    kBarberParamCount
};

} // namespace lunarrig
