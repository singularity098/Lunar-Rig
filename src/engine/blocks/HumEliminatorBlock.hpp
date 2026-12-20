// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace xythos {

// Hum Eliminator (owner, 2026-11-14): takes a single-coil pickup's mains hum away by learning it and subtracting it
// (dsp/HumCanceller.hpp), so the guitar itself goes through untouched; then steady whines that aren't harmonics of the
// mains (dsp/ToneCanceller.hpp), subtracted the same way, and the bursts of noise at fixed points of the mains cycle,
// turned down between notes and over their tails (dsp/BurstSuppressor.hpp; 2026-12-20). Goes first in the chain.
// What it has learnt is saved with the project (Block::learnt(), the config's kLearntKey), so it starts out knowing the
// hum; Learn makes it learn afresh, and Hold keeps what it has (2026-12-20).
extern const BlockDescriptor kHumEliminatorBlockDescriptor;

// Config key marking a block saved with Bursts (2026-12-20); older blocks get its default (ChainMigration)
constexpr const char* kHumBurstsKey = "bursts";
// (Learning and Learn need no key: the slots older blocks saved as 0 are their defaults, Auto and not pressed)

// Seconds of quiet a fresh hum is learnt from before it counts as learnt (and Hold holds it)
constexpr double kHumLearnSeconds = 4.0;

enum HumEliminatorParam {
    kHumParamAmount, // %: how much of the learnt hum is taken away
    kHumParamAdapt,  // s: how fast the learnt hum follows changes while you're not playing
    kHumParamMains,  // choice: 60 Hz, 50 Hz
    kHumParamBursts, // %: how far the bursts of noise are turned down (2026-12-20)
    kHumParamLearning, // choice: Auto (keeps learning between notes), Hold (keeps what it has learnt) (2026-12-20)
    kHumParamLearn,    // momentary: forget, and learn afresh from the next few seconds of quiet (2026-12-20)
    kHumParamCount
};

} // namespace xythos
