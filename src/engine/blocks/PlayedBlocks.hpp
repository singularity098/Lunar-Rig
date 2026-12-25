// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Strum Machine: turns each picked note into a strummed chord. The note is followed (NoteTracker), and on each pick
// (NoteStarts) up to four strings come in one after another, Strum ms apart, like a hand sweeping across them: low to
// high (Down), high to low (Up), or alternating. Each is the guitar again from the pick on, shifted (CapoShifter), so
// each has its own pick (2026-12-25; before, the strings faded in on the played note's ring). Chord picks the notes over the played one:
// Diatonic builds them from Key and Scale, so every note gets the chord that belongs to it; the others are fixed
// shapes. Track and Lookahead as in the synths (blocks/TrackedInput.hpp); in Poly the shape goes on the lowest
// of the notes played last, strummed when any of its notes starts.
extern const BlockDescriptor kStrumBlockDescriptor;

enum StrumParam {
    kStrumParamChord,     // choice: Diatonic, Major, Minor, Power, Sus4, Dom7, Maj7, Min7, Octaves
    kStrumParamKey,       // choice: C .. B (Diatonic)
    kStrumParamScale,     // choice: Major, Minor (Diatonic)
    kStrumParamNotes,     // choice: 2, 3, 4 added notes
    kStrumParamStrum,     // ms between strings
    kStrumParamDirection, // choice: Down, Up, Alternate
    kStrumParamLevel,     // %, of the added notes
    kStrumParamDry,       // %
    kStrumParamWindow,    // retired (ParamSpec::retired): the capo shifter has no window
    kStrumParamTrack,     // choice: Block In, Rig In
    kStrumParamCount
};

int strumChordNote(int chord, int key, int scale, int playedMidi, int index); // semitones over the played note

// Hard Tune: pitch correction for guitar. The played note is followed and pulled to the nearest note of Key and
// Scale: Speed 0 snaps at once (the robotic sound), longer speeds glide like a gentle correction; Amount pulls part
// way. The correction is a pitch shift of the input (CapoShifter). Track and Lookahead as in the
// synths. In Poly tracking the whole chord is shifted by its notes' average distance from the scale (louder notes
// count more), since one shift moves every note.
extern const BlockDescriptor kHardTuneBlockDescriptor;

enum HardTuneParam {
    kHardTuneParamKey,    // choice: C .. B
    kHardTuneParamScale,  // choice: Chromatic, Major, Minor, Major Pent., Minor Pent., Blues
    kHardTuneParamSpeed,  // ms
    kHardTuneParamAmount, // %
    kHardTuneParamMix,    // %
    kHardTuneParamWindow, // retired (ParamSpec::retired): the capo shifter has no window
    kHardTuneParamTrack,  // choice: Block In, Rig In
    kHardTuneParamCount
};

} // namespace lunarrig
