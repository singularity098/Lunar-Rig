// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Wah pedal: a wah's circuit (dsp/WahCircuit.hpp). Position is the pedal (map an expression pedal to it with MIDI learn).
// Types set the sweep range, the resonance and how much of the lows comes through: Classic (a Cry Baby's), Vox, Wide and
// Bass (the lows go round it). No config.
extern const BlockDescriptor kWahBlockDescriptor;

enum WahParam {
    kWahParamPosition,  // %, heel (0) to toe (100)
    kWahParamType,      // choice: WahType
    kWahParamResonance, // %, 50 is the type's own
    kWahParamLevel,     // dB
    kWahParamCount
};

enum class WahType { Classic, Vox, Wide, Bass };

// Auto wah / envelope filter: the filter sweeps up (or down) between Low and High, moved by the Source: your playing
// dynamics (Envelope, the default), an LFO (Rate, tempo-syncable) or Position (Pedal: an expression pedal through MIDI
// learn). Type picks a wah's voicing (the Wah block's: Classic, Vox, Wide, Bass), which sets the range and resonance
// in place of Low and High (Resonance then scales the type's own); Custom uses the knobs. Filter types: Wah (the wah
// pedal's circuit), low-pass, band-pass and high-pass (a state variable filter, as in the first envelope filters).
// Type, Source, Position, Rate and Sync came later (2026-12-08): at 0, as blocks saved before them hold them, they're
// Custom, Envelope and the rest unused, which is how those blocks sounded; kAutoWahSourceKey migrates them to their
// defaults (state/ChainMigration.cpp). Threshold (2026-12-30), whatever the Source: only notes from there up are filtered,
// and under it the guitar goes through as it is (ThresholdGate.hpp); 0 is Off, so it needs no migration. Config:
// "lookahead" (ms), for the Threshold.
extern const BlockDescriptor kAutoWahBlockDescriptor;

enum AutoWahParam {
    kAutoWahParamSensitivity, // dB of gain into the envelope
    kAutoWahParamDecay,       // ms
    kAutoWahParamLow,         // Hz
    kAutoWahParamHigh,        // Hz
    kAutoWahParamResonance,   // Q
    kAutoWahParamDirection,   // choice: Up, Down
    kAutoWahParamFilter,      // choice: AutoWahFilter
    kAutoWahParamMix,         // %
    kAutoWahParamType,        // choice: AutoWahType
    kAutoWahParamSource,      // choice: AutoWahSource
    kAutoWahParamPosition,    // %, Pedal source: heel (Low) to toe (High)
    kAutoWahParamRate,        // Hz, LFO source
    kAutoWahParamSync,        // toggle: Rate as a note value
    kAutoWahParamThreshold,   // kThresholdSpec: 0 is Off
    kAutoWahParamCount
};

enum class AutoWahFilter { Wah, LowPass, BandPass, HighPass };
enum class AutoWahType { Custom, Classic, Vox, Wide, Bass }; // the Wah's WahType, after Custom
enum class AutoWahSource { Envelope, Lfo, Pedal };

inline constexpr const char* kAutoWahSourceKey = "source";

} // namespace lunarrig
