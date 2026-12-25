// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Feedback (the Sustainer until 2026-12-25; its typeId still is): an amp feeding back, at any volume. Each note is held
// at its own level, as an E-Bow holds it, and over Bloom one of its harmonics takes over and sings.
//
// What it was: a copy of the guitar shifted up, its level rising in a straight line from the pick, and the note held at
// the level of the pick's peak. A shifted copy has a shifted pick too, and half the picks of a melody weren't noticed, so
// the harmonic of the note before was still at full level: a new note came with a chipmunk's copy of itself 9 dB under
// it (owner, 2026-12-25: "the notes sound 'fake' before the sustainer even had a chance to 'bloom' in"). Real feedback is
// one partial of the string, driven by the speaker: nearly a sine, no pick in it, growing by so many dB a second from
// nothing. So it's made that way now:
//
// - The harmonic is a tone locked to the string's own partial (kept in phase with it, so bends and vibrato carry over),
//   growing from -48 dB in even dB over Bloom, and starting again with every note.
// - The note's pick goes through untouched, and what's held afterwards is the level of the note's body.
// - Picks are heard by the note tracker (TrackedInput) and, sooner, by the PickDetector, which ducks the harmonic until
//   the tracker says whether there's a new note.
extern const BlockDescriptor kFeedbackBlockDescriptor;

enum FeedbackParam {
    kFeedbackParamSustain,  // %
    kFeedbackParamBloom,    // ms
    kFeedbackParamHarmonic, // choice: Octave, Oct+5th, 2 Oct, 5th
    kFeedbackParamFeedback, // %, how much of the note turns into the harmonic
    kFeedbackParamTone,     // Hz, low-pass; off at the top of the range
    kFeedbackParamMix,      // %
    kFeedbackParamTrack,    // choice: Block In, Rig In (since 2026-12-25: kFeedbackTrackKey)
    kFeedbackParamCount
};

// The config key of a block that has Track set (one saved without it gets the default, Rig In; ChainMigration.cpp)
inline constexpr const char* kFeedbackTrackKey = "track";

} // namespace lunarrig
