// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Hum Eliminator (owner, 2026-11-14): takes the hum, buzz and whines a single-coil pickup hears out of the air away by
// learning them and subtracting them (dsp/HumField.hpp), so the guitar itself goes through untouched. What it learns
// isn't one hum but how the hum changes as the guitar turns (owner, 2026-12-24: "kind of like how we calibrate a
// compass"): while it learns, the guitar is to be turned every way, strings muted. The hiss and crackle that never
// repeats, and so can't be subtracted, is turned down where nothing is played (dsp/HissReducer.hpp). Goes first in the
// chain. What it has learnt is saved with the project (Block::learnt(), the config's kLearntKey), so it starts out
// knowing the hum; Learn makes it learn afresh, and Hold keeps what it has (2026-12-20).
extern const BlockDescriptor kHumEliminatorBlockDescriptor;

// Config key marking a block saved with Bursts, now Hiss (2026-12-20); older blocks get its default (ChainMigration)
constexpr const char* kHumBurstsKey = "bursts";
// (Learning and Learn need no key: the slots older blocks saved as 0 are their defaults, Auto and not pressed)

// Seconds of quiet a fresh hum is learnt from before it counts as learnt (and Hold holds it): time to turn the guitar
// every way (was 4, for a guitar held still)
constexpr double kHumLearnSeconds = 10.0;

// Stacked profiles (owner, 2026-12-21: one profile for every pickup position): a saved hum may hold up to this many
// different hums, each a layer; the block uses the layer that matches the hum it hears. A stacked profile is never
// changed by learning (Learning acts as Hold); Learn forgets every layer and learns one afresh. The pickups of one
// guitar hear the same field, so their hums are mostly alike, and are joined in one layer instead (2026-12-24).
constexpr int kHumMaxLayers = 6;
// How alike two hums must be to share a layer (HumField::Shapes::likeness(), the mean of both ways round). Of the
// owner's recordings: the same day's 0.6 to 0.9, whichever pickup; another day's, elsewhere, 0.05 to 0.15.
constexpr double kHumSameLayer = 0.45;

struct HumStack {
    enum class Error { None, Invalid, Mains, Full };
    nlohmann::json learnt; // the stacked hum, null on an error
    int layers = 0;        // how many it holds
    int added = 0;         // add's layers that were new
    int joined = 0;        // and the ones joined to one of base's layers (a hum much like it)
    Error error = Error::None;
};

// base's layers, then add's (both a Block::learnt() of the Hum Eliminator's or a profile's learnt part); a layer of
// add's much like one of base's is joined to it (kHumSameLayer). Invalid if either doesn't check out, Mains if they
// were learnt at different mains, Full past kHumMaxLayers. Not real-time.
HumStack stackHumLearnt(const nlohmann::json& base, const nlohmann::json& add);

// How many hums a learnt holds (0 if it doesn't check out)
int humLearntLayers(const nlohmann::json& learnt);

enum HumEliminatorParam {
    kHumParamAmount, // %: how much of the learnt hum is taken away
    kHumParamAdapt,  // retired (2026-12-24: it follows the hum by itself, each mains cycle)
    kHumParamMains,  // choice: 60 Hz, 50 Hz
    kHumParamHiss,   // %: how far the hiss that can't be subtracted is turned down (2026-12-20, as Bursts)
    kHumParamLearning, // choice: Auto (keeps learning between notes), Hold (keeps what it has learnt) (2026-12-20)
    kHumParamLearn,    // momentary: forget, and learn afresh from the next few seconds of quiet (2026-12-20)
    kHumParamCount
};

} // namespace lunarrig
