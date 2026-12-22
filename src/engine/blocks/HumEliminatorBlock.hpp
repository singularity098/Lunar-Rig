// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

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

// Stacked profiles (owner, 2026-12-21: one profile for every pickup position): a saved hum may hold up to this many
// pickups' hums, each a layer; the block uses the layer that matches the hum it hears, changing over while nothing
// plays (half a second or so after a pickup switch). A stacked profile is never changed by learning (Learning acts as
// Hold); Learn forgets every layer and learns one afresh.
constexpr int kHumMaxLayers = 6;
// How alike in shape (normalized correlation at the best shift) two layers' hums must be to count as the same pickup
constexpr double kHumSameLayer = 0.95;

struct HumStack {
    enum class Error { None, Invalid, Mains, Full };
    nlohmann::json learnt; // the stacked hum, null on an error
    int layers = 0;        // how many it holds
    int added = 0;         // add's layers that were new
    int replaced = 0;      // and the ones that replaced a layer of base's (the same pickup's hum, learnt again)
    Error error = Error::None;
};

// base's layers, then add's (both a Block::learnt() of the Hum Eliminator's or a profile's learnt part); a layer of
// add's with the same hum as one of base's replaces it. Invalid if either doesn't check out, Mains if they were learnt
// at different mains, Full past kHumMaxLayers. Not real-time.
HumStack stackHumLearnt(const nlohmann::json& base, const nlohmann::json& add);

// How many pickups' hums a learnt holds (0 if it doesn't check out)
int humLearntLayers(const nlohmann::json& learnt);

enum HumEliminatorParam {
    kHumParamAmount, // %: how much of the learnt hum is taken away
    kHumParamAdapt,  // s: how fast the learnt hum follows changes while you're not playing
    kHumParamMains,  // choice: 60 Hz, 50 Hz
    kHumParamBursts, // %: how far the bursts of noise are turned down (2026-12-20)
    kHumParamLearning, // choice: Auto (keeps learning between notes), Hold (keeps what it has learnt) (2026-12-20)
    kHumParamLearn,    // momentary: forget, and learn afresh from the next few seconds of quiet (2026-12-20)
    kHumParamCount
};

} // namespace lunarrig
