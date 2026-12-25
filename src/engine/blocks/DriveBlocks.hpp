// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// The drive pedals. Most run the pedal's circuit, solved sample by sample from its schematic (DriveCircuits.hpp), at 4x
// the sample rate (zero-latency IIR oversampling) to keep aliasing down. No config.

// Overdrive: Screamer (Tube Screamer), Blues (Bluesbreaker) and Transparent (Klon).
extern const BlockDescriptor kOverdriveBlockDescriptor;

enum OverdriveParam {
    kOdParamDrive, // %
    kOdParamTone,  // %
    kOdParamLevel, // dB
    kOdParamType,  // choice: OverdriveType
    kOdParamMix,   // %
    kOdParamCount
};

enum class OverdriveType { Screamer, Blues, Transparent };

// Distortion: RAT, DS-1 and Metal (after the Metal Zone's plan: a mid hump, two clipping stages, scooped mids).
extern const BlockDescriptor kDistortionBlockDescriptor;

enum DistortionParam {
    kDistParamDrive, // %
    kDistParamTone,  // %
    kDistParamLevel, // dB
    kDistParamType,  // choice: DistortionType
    kDistParamCount
};

enum class DistortionType { Rat, Ds1, Metal };

// Fuzz: Face (Fuzz Face, germanium; Bias below 50% starves it into a gated sputter), Muff (Big Muff) and Octave (after
// the Octavia's plan: a fuzz folded in half by two diodes, an octave up). Tone on Face and Octave, which have none, is a
// low-pass that's open all the way up.
extern const BlockDescriptor kFuzzBlockDescriptor;

enum FuzzParam {
    kFuzzParamFuzz,  // %
    kFuzzParamTone,  // %
    kFuzzParamLevel, // dB
    kFuzzParamType,  // choice: FuzzType
    kFuzzParamBias,  // %, 50 is normal (the Face only)
    kFuzzParamCount
};

enum class FuzzType { Face, Muff, Octave };

// Boost: Clean (flat, with a pedal's soft headroom), Treble (the Rangemaster) and Mid.
extern const BlockDescriptor kBoostBlockDescriptor;

enum BoostParam {
    kBoostParamGain, // dB
    kBoostParamType, // choice: BoostType
    kBoostParamTone, // %, 50 is flat
    kBoostParamCount
};

enum class BoostType { Clean, Treble, Mid };

// Envelope Drive: the drive follows your picking. Range sets how much harder playing adds (or, below 0, takes away),
// so it can be clean when you play softly and dirty when you dig in, or the other way round. Not a real pedal's circuit.
extern const BlockDescriptor kEnvDriveBlockDescriptor;

enum EnvDriveParam {
    kEnvDriveParamDrive,       // %, the drive when playing softly
    kEnvDriveParamRange,       // %, -100..100: how much digging in adds
    kEnvDriveParamSensitivity, // %
    kEnvDriveParamRelease,     // ms
    kEnvDriveParamTone,        // %
    kEnvDriveParamLevel,       // dB
    kEnvDriveParamCount
};

// Gated Fuzz (after the Fuzz Factory's plan): Comp starves the fuzz into a sputter, Gate cuts it off under a level, Stab
// below 100% lets it feed back into squeals and oscillation that ride your notes (and die away when you stop).
extern const BlockDescriptor kGatedFuzzBlockDescriptor;

enum GatedFuzzParam {
    kGatedFuzzParamDrive, // %
    kGatedFuzzParamGate,  // %, 0 is off
    kGatedFuzzParamComp,  // %
    kGatedFuzzParamStab,  // %, 100 is stable
    kGatedFuzzParamTone,  // %
    kGatedFuzzParamLevel, // dB
    kGatedFuzzParamCount
};

} // namespace lunarrig
