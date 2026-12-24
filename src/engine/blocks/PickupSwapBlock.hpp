// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Single Coil (owner, 2026-12-21): a humbucker made to sound like a single coil. A pickup is a resonant low-pass
// (its inductance against the cable's capacitance); a single coil's resonance sits higher and peaks more. One filter
// divides the humbucker's resonance out and puts a single coil's in: its zeros sit on the humbucker's poles, its poles
// where a single coil's are. A second one is the rest of it: a humbucker's mids are far louder than a single coil's,
// its lows hardly at all (2026-12-24). The pairs are fitted to the owner's Boden 7 (Fishman Fluence), the same riffs
// recorded in both voicings on two days (tests/recordings/hum/; docs/Architecture.md 4.11, "Single Coil"); a single
// coil's hum and hiss are no part of it. No config.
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

// A fitted pair: the humbucker's resonance and Q, and the single coil's; the mids' level (dB, at Output 0 dB); and the
// low shelf that keeps the lows up (a second-order one: its gain in dB, its middle and Q)
struct PickupPair {
    float humFreq, humQ, singleFreq, singleQ;
    float mids;
    float lows, lowFreq, lowQ;
};

// Fitted on 2026-12-24 to four pairs of recordings, bridge and neck on two days, the noise taken out: each riff lined up
// with its other take, and the two compared in sixth octaves, 62 Hz to 12.7 kHz, wherever both stood over their noise.
// Within 0.8 (bridge) and 1.1 dB RMS (neck) of what was measured, levels included at the default Output of -6 dB; the
// two days themselves are 1.7 and 2.3 dB apart. (The pairs until then, resonances only: 2.8 and 3.3 dB off.)
constexpr PickupPair kPickupPairs[2] = {
    { 3504.0f, 0.523f, 6673.0f, 1.91f, -3.3f, 10.8f, 164.0f, 0.586f }, // Bridge
    { 4656.0f, 0.300f, 6251.0f, 1.70f, -3.7f, 11.2f, 119.0f, 0.641f }, // Neck
};

} // namespace lunarrig
