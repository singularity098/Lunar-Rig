// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Acoustic Sim: makes an electric guitar sound like an acoustic one in front of a microphone. The strings of the two
// ring and die away alike (measured: docs/Architecture.md 4.11, "The Acoustic Sim's body"); what differs is what
// carries them. So it takes the pickup's treble roll-off out (Pickup) and puts the strings through a guitar's body: 64
// resonances at the density and sharpness of a real one's (dsp/GuitarBodies.hpp; Body), the low ones ringing on for a
// tenth of a second, with the treble above them straight from the strings. Resonance goes from no body to one and a
// half; Width listens from both sides of the guitar, which adds up to the plain sound in mono. No latency. No config.
extern const BlockDescriptor kAcousticBlockDescriptor;

enum AcousticParam {
    kAcousticParamBody,      // choice: Dreadnought, Jumbo, Parlor, Classical
    kAcousticParamPickup,    // choice: Single Coil, Humbucker, Neutral
    kAcousticParamResonance, // %
    kAcousticParamTop,       // dB
    kAcousticParamBass,      // dB
    kAcousticParamWidth,     // %
    kAcousticParamMix,       // %
    kAcousticParamLevel,     // dB
    kAcousticParamCount
};

} // namespace lunarrig
