// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// 7-band graphic EQ (100 Hz to 6.4 kHz in octaves, like a GE-7) with an output level. The three graphic EQs' curves go
// through their sliders: what a slider says is what its frequency gets, whatever the ones beside it do. No config.
extern const BlockDescriptor kGraphicEqBlockDescriptor;

constexpr int kGraphicEqBands = 7;
constexpr float kGraphicEqFreqs[kGraphicEqBands] = { 100.0f, 200.0f, 400.0f, 800.0f, 1600.0f, 3200.0f, 6400.0f };
constexpr int kGraphicEqParamLevel = kGraphicEqBands; // params 0..6 are the bands' gains in dB

// 10-band graphic EQ (31 Hz to 16 kHz in octaves) with an output level (owner, 2026-12-11: the whole spectrum, on a
// wider pedal of sliders). No config.
extern const BlockDescriptor kGraphicEq10BlockDescriptor;

constexpr int kGraphicEq10Bands = 10;
constexpr float kGraphicEq10Freqs[kGraphicEq10Bands] = { 31.5f,   63.0f,   125.0f,  250.0f,  500.0f,
                                                         1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f };
constexpr int kGraphicEq10ParamLevel = kGraphicEq10Bands;

// 15-band graphic EQ (25 Hz to 16 kHz in 2/3 octaves, the ISO centres; owner, 2026-12-11: a rack unit) with an output
// level, each ±12 dB: 16 parameters, every slot's. No config.
extern const BlockDescriptor kGraphicEq15BlockDescriptor;

constexpr int kGraphicEq15Bands = 15;
constexpr float kGraphicEq15Freqs[kGraphicEq15Bands] = { 25.0f,   40.0f,   63.0f,   100.0f,  160.0f,
                                                         250.0f,  400.0f,  630.0f,  1000.0f, 1600.0f,
                                                         2500.0f, 4000.0f, 6300.0f, 10000.0f, 16000.0f };
constexpr int kGraphicEq15ParamLevel = kGraphicEq15Bands;

// Parametric EQ: low and high cut, low and high shelves, one sweepable mid band, and an output level.
// The cuts are off at the ends of their ranges. No config.
extern const BlockDescriptor kParametricEqBlockDescriptor;

enum ParametricEqParam {
    kParEqParamLowCut,  // Hz
    kParEqParamLow,     // dB, shelf at 100 Hz
    kParEqParamMidFreq, // Hz
    kParEqParamMid,     // dB
    kParEqParamQ,
    kParEqParamHigh,    // dB, shelf at 4 kHz
    kParEqParamHighCut, // Hz
    kParEqParamLevel,   // dB
    kParEqParamCount
};

} // namespace lunarrig
