// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Volume pedal: map an expression pedal to Volume with MIDI learn. The audio taper feels even across the travel;
// linear is there for swells that should come in late.
// Source (owner, 2026-12-10: an auto mode, like the Auto Wah's): Pedal (the default) is Volume alone; Envelope (your
// playing, rising over Attack and falling over Decay) or LFO (Rate, tempo-syncable) move the treadle themselves, from
// heel (Depth below toe) to toe, with Volume the toe's level; Direction Down turns that over (a ducker). The treadle's
// position is meter(). The controls after Taper came later: kVolumeAutoKey migrates blocks saved before them to their
// defaults (state/ChainMigration.cpp; held at 0 they'd be Pedal anyway, but with no Depth). No other config.
extern const BlockDescriptor kVolumeBlockDescriptor;

enum VolumeParam {
    kVolumeParamVolume,      // %
    kVolumeParamTaper,       // choice: Audio, Linear
    kVolumeParamSource,      // choice: VolumeSource
    kVolumeParamDepth,       // %, how far the auto sources move the treadle back from the toe
    kVolumeParamSensitivity, // dB of gain into the envelope: peaks at 0 dBFS after it are the toe, 40 dB lower the heel
    kVolumeParamAttack,      // ms, the envelope's rise
    kVolumeParamDecay,       // ms, its fall
    kVolumeParamRate,        // Hz, LFO
    kVolumeParamSync,        // toggle: Rate as a note value
    kVolumeParamDirection,   // choice: Up, Down
    kVolumeParamCount
};

enum class VolumeSource { Pedal, Envelope, Lfo };

inline constexpr const char* kVolumeAutoKey = "auto";

// Auto swell ("slow gear"): each new note fades in over Attack, like a volume-knob swell. A note is new when the
// playing comes up through Threshold after a pause, or (with Retrigger) on a fresh pick while still ringing, told by the
// burst of highs a pick makes (dsp/PickDetector.hpp) or a jump in the level.
// No config.
extern const BlockDescriptor kSwellBlockDescriptor;

enum SwellParam {
    kSwellParamAttack,    // ms
    kSwellParamThreshold, // dB
    kSwellParamRetrigger, // toggle
    kSwellParamCount
};

// The audio taper: 0..1 travel to gain
float volumeTaper(float travel);

} // namespace lunarrig
