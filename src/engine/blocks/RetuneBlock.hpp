// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Retune (owner, 2026-12-21; was the global Capo, and before that the Capo block): the whole rig shifted by whole
// semitones (Shift), plus Fine in cents, before the chain, with dsp/CapoShifter.hpp; Timbre gives back the pick attack
// the splices soften. A global pedal (Params.hpp, kRetunePedal): never in the chain, its controls host parameters of
// their own, not in presets (like a real capo it belongs to the guitar, not the tone).
extern const BlockDescriptor kRetuneBlockDescriptor;

enum RetuneParam {
    kRetuneParamShift,  // semitones, whole
    kRetuneParamFine,   // cents
    kRetuneParamTimbre, // %: the dry pick attack mixed back in at each attack
    kRetuneParamCount
};

} // namespace lunarrig
