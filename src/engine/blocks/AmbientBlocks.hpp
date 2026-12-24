// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Shimmer reverb: a reverb whose tail is pitch shifted (an octave up by default; dsp/CapoShifter.hpp) and fed back in, so
// it rises into a choir-like halo. No config.
extern const BlockDescriptor kShimmerBlockDescriptor;

enum ShimmerParam {
    kShimmerParamDecay,    // s
    kShimmerParamShimmer,  // %, how much shifted tail is fed back
    kShimmerParamInterval, // choice: +1 Oct, +5th, +Oct+5th, +2 Oct, -1 Oct
    kShimmerParamTone,     // Hz, damping
    kShimmerParamSize,     // %
    kShimmerParamLowCut,   // Hz, on the wet signal
    kShimmerParamMix,      // %
    kShimmerParamCount
};

// Freeze: while Freeze is on, the note or chord that was ringing holds indefinitely as a pad under your playing
// (dsp/SpectralHold.hpp); off, it fades away. Layer adds each note you play to it. The dry signal always passes. No
// config.
extern const BlockDescriptor kFreezeBlockDescriptor;

enum FreezeParam {
    kFreezeParamFreeze,  // toggle (map a footswitch to it)
    kFreezeParamLayer,   // toggle
    kFreezeParamFadeIn,  // ms
    kFreezeParamFadeOut, // ms
    kFreezeParamTone,    // Hz, low-pass on the held sound; off at the top of the range
    kFreezeParamLevel,   // %
    kFreezeParamCount
};

// Bloom reverb: what you play goes through a cloud of echoes that rises over Bloom (dsp/EchoCloud.hpp) before the reverb,
// so every note's reverb swells up behind it instead of splashing on the pick attack. No config.
extern const BlockDescriptor kBloomReverbBlockDescriptor;

enum BloomReverbParam {
    kBloomParamDecay,  // s
    kBloomParamBloom,  // ms
    kBloomParamSize,   // %
    kBloomParamTone,   // Hz, damping
    kBloomParamLowCut, // Hz, on the wet signal
    kBloomParamMix,    // %
    kBloomParamCount
};

// Gated reverb (the 80s drum sound): every note or chord louder than Threshold sets off a dense burst of reverb that
// lasts Hold and is cut off over Release, whether the note rings on or not, like the non-linear programs of the digital
// reverbs that sound came from. No config.
extern const BlockDescriptor kGatedReverbBlockDescriptor;

enum GatedReverbParam {
    kGatedRevParamSize,      // %
    kGatedRevParamDecay,     // s, how much the burst fades before its cut
    kGatedRevParamThreshold, // dB, what's quieter gets no reverb
    kGatedRevParamHold,      // ms, from the note
    kGatedRevParamRelease,   // ms
    kGatedRevParamTone,      // Hz, low-pass
    kGatedRevParamMix,       // %
    kGatedRevParamCount
};

} // namespace lunarrig
