// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Single Coil (owner, 2026-12-21): a humbucker made to sound like a single coil. A pickup is a resonant low-pass
// (its inductance against the cable's capacitance); a single coil's resonance sits higher and peaks more, and its
// output is lower. One filter divides the humbucker's resonance out and puts a single coil's in: its zeros sit on
// the humbucker's poles, its poles where a single coil's are. The pairs are fitted to the owner's Boden 7 (Fishman
// Fluence) recorded in both voicings (tests/recordings/hum/; docs/Architecture.md 4.11, "Single Coil"). No config.
extern const BlockDescriptor kPickupSwapBlockDescriptor;

enum PickupSwapParam {
    kPickupSwapParamPickup, // Choice: Bridge, Neck (which fitted pair)
    kPickupSwapParamAmount, // %, 0 leaves the humbucker as it is
    kPickupSwapParamBite,   // %, moves the single coil's resonance up to 1/2 octave either way
    kPickupSwapParamGlass,  // %, its peak higher or flatter
    kPickupSwapParamBody,   // dB, low mids around 250 Hz
    kPickupSwapParamOutput, // dB
    kPickupSwapParamCount
};

// A fitted pair: the humbucker's resonance and Q, and the single coil's
struct PickupPair {
    float humFreq, humQ, singleFreq, singleQ;
};

// Fitted on 2026-12-21 to the hum recordings' playing (their quiet parts' floor taken out), 150 Hz to 12 kHz, the
// level aside: about 1.6 dB RMS off in third-octave bands. The single coils were 6.1 (bridge) and 8.5 dB (neck) quieter.
constexpr PickupPair kPickupPairs[2] = {
    { 3107.0f, 1.08f, 6080.0f, 1.49f }, // Bridge
    { 3597.0f, 0.50f, 5867.0f, 1.90f }, // Neck
};

} // namespace lunarrig
