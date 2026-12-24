// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Retune (owner, 2026-12-21; was the global Capo, and before that the Capo block): the whole rig shifted by whole
// semitones (Shift), plus Fine in cents, before the chain, with dsp/RetuneShifter.hpp; Timbre keeps the guitar's own
// brightness, which a shift moves along with the strings (since 2026-12-24; it mixed the dry pick attack back in before);
// Mode (owner, 2026-12-23) shifts chords partial by partial (Poly) or splices them (Classic). A global pedal
// (Params.hpp, kRetunePedal): never in the chain, its controls host parameters of their own, not in presets (like a
// real capo it belongs to the guitar, not the tone).
extern const BlockDescriptor kRetuneBlockDescriptor;

// (Poly is 0, which is what projects saved before the control have in its place)
enum RetuneMode { kRetunePoly, kRetuneClassic };

enum RetuneParam {
    kRetuneParamShift,  // semitones, whole
    kRetuneParamFine,   // cents
    kRetuneParamTimbre, // %: how much of the pickup's own response is put back
    kRetuneParamMode,   // RetuneMode
    kRetuneParamCount
};

} // namespace lunarrig
