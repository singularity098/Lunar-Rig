// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Organ (owner, 2026-12-24: "not sounding all that great to me... can it be improved?"; until then the guitar itself, shifted):
// your notes played on an organ's keys. Type: a tonewheel organ (sine waves off spinning wheels, nine contacts under each
// key closing one after another, percussion), a transistor combo organ, and a church's pipes, each stop a rank of its
// own. Rotor is the speaker cabinet its sound comes from, spinning up and down as the real one does, or the organ's own
// chorus. A chord's every note has its key in Poly tracking, what a new Organ starts with (Tracking).
extern const BlockDescriptor kOrganBlockDescriptor;

enum OrganParam {
    kOrganParamSub,     // %, an octave down: 16'
    kOrganParamFund,    // %, 8'
    kOrganParamOctave,  // %, 4'
    kOrganParamTwelfth, // %, an octave and a fifth up: 2 2/3'
    kOrganParamTwoOct,  // %, 2'
    kOrganParamAttack,  // ms
    kOrganParamTone,    // Hz, low-pass on the organ; off at the top of the range
    kOrganParamDry,     // %
    // since 2026-12-24 (kOrganKeysKey)
    kOrganParamType,    // choice: Tonewheel, Combo, Pipe
    kOrganParamClick,   // %: the keys' click, or a pipe's chiff
    kOrganParamPerc,    // choice: Off, 2nd, 3rd
    kOrganParamRotor,   // choice: Off, Chorus, Slow, Fast (not the Pipe's)
    kOrganParamDrive,   // %
    kOrganParamPickFilter, // ms
    kOrganParamTrack,   // choice: Block In, Rig In
    kOrganParamCount
};

// In the config of blocks that have the controls from Type on (ChainMigration)
inline constexpr const char* kOrganKeysKey = "keys";

} // namespace lunarrig
