// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Reverse delay: what you play comes back backwards, in slices of Time, each playing while the next is recorded; Feedback
// repeats the reversed sound. The slices start on the song's beat (Sync) or with the first note after a silence. Tempo
// sync. No config.
extern const BlockDescriptor kReverseDelayBlockDescriptor;

enum ReverseDelayParam {
    kRevDelayParamTime,     // ms; when synced, a note value (timeNoteIndex)
    kRevDelayParamSync,     // toggle
    kRevDelayParamFeedback, // %
    kRevDelayParamMix,      // %
    kRevDelayParamTone,     // Hz, low-pass on the repeats; off at the top of the range
    kRevDelayParamCount
};

constexpr double kRevDelayMaxMs = 2000.0;

// Pitch delay: every repeat is shifted again, so the repeats climb (or fall) in steps, or drift with a few cents of
// Fine. Tempo sync. No config.
extern const BlockDescriptor kPitchDelayBlockDescriptor;

enum PitchDelayParam {
    kPitchDelayParamTime,     // ms; when synced, a note value (timeNoteIndex)
    kPitchDelayParamSync,     // toggle
    kPitchDelayParamFeedback, // %
    kPitchDelayParamMix,      // %
    kPitchDelayParamShift,    // semitones per repeat, rounded
    kPitchDelayParamFine,     // cents per repeat
    kPitchDelayParamTone,     // Hz, low-pass in the feedback path; off at the top of the range
    kPitchDelayParamCount
};

// Beat repeat (glitch, stutter): while Repeat is held (or, with Latch, from one press to the next), the last Slice
// of what you played repeats over and over, instead of your playing. Gate shortens each repeat, Decay fades them,
// Pitch moves each repeat up or down, Reverse plays them backwards. Turning Slice while it repeats takes the next
// repeat. Tempo sync. No config.
extern const BlockDescriptor kBeatRepeatBlockDescriptor;

enum BeatRepeatParam {
    kRepeatParamRepeat,  // momentary
    kRepeatParamLatch,   // toggle
    kRepeatParamSlice,   // ms; when synced, a note value (timeNoteIndex)
    kRepeatParamSync,    // toggle
    kRepeatParamGate,    // %
    kRepeatParamDecay,   // %, level lost per repeat
    kRepeatParamPitch,   // semitones per repeat, rounded
    kRepeatParamReverse, // toggle
    kRepeatParamMix,     // %
    kRepeatParamCount
};

constexpr double kRepeatMaxMs = 2000.0;

} // namespace lunarrig
