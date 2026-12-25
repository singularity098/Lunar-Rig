// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Single Coil (owner, 2026-12-21): a humbucker made to sound like a single coil. A pickup is a resonant low-pass
// (its inductance against the cable's capacitance); a single coil's resonance sits higher and peaks more. One filter
// divides the humbucker's resonance out and puts a single coil's in: its zeros sit on the humbucker's poles, its poles
// where a single coil's are. A second one sets the level under it, the mids a little below the lows. The humbucker's
// side comes from the owner's Boden 7 (tests/recordings/hum/), the single coil's is voiced to come through an amp and its
// speaker (docs/Architecture.md 4.11, "Single Coil, voiced for an amp"). No hum or hiss is added. No config.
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
// low shelf (a second-order one: its gain in dB, its middle and Q)
struct PickupPair {
    float humFreq, humQ, singleFreq, singleQ;
    float mids;
    float lows, lowFreq, lowQ;
};

// The humbucker's side and the level are the owner's recordings' (fitted 2026-12-24 to four matched pairs, the noise
// taken out). The single coil's side is voiced to be heard through an amp (2026-12-25; the owner of the plain fit: "it
// barely has any effect now"): the recorded one is an active voicing that peaks at 6.5 kHz, where a guitar speaker has
// little left, and keeps a humbucker's lows. A coil on a cable peaks lower, and its lows go down with its mids.
// The recordings' own fit, for reference: 6673 Hz Q 1.91, mids -3.3, lows +10.8 dB (bridge); 6251 Hz Q 1.70, -3.7, +11.2.
constexpr PickupPair kPickupPairs[2] = {
    { 3504.0f, 0.523f, 5200.0f, 2.0f, -1.5f, 2.0f, 164.0f, 0.586f }, // Bridge
    { 4656.0f, 0.300f, 5000.0f, 2.0f, -1.5f, 2.0f, 119.0f, 0.641f }, // Neck
};

} // namespace lunarrig
