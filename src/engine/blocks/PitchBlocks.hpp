// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// These shift with the ChordShifter (dsp/ChordShifter.hpp; owner, 2026-12-25: "make sure their algorithms match how
// they're supposed to work"), one voice of it each: resampled, with splices only where the waveform matches (the capo's
// way; owner, 2026-12-20: the old delay-line shifter warbled), and where a chord has no such place, partial by partial.
// The Detune, which hardly ever splices, and the Arpeggiator, which starts afresh every step, have the CapoShifter alone.
// No pitch detection for the shifting, zero reported latency. Their Window controls went (the Pitch Shifter's and the
// Harmonizer's are kept as retired slots, so the controls after them keep their host parameters). An HQ mode, spectral
// shifting with 25 to 150 ms of latency, was removed on 2026-12-20: too much latency to play live; a saved "hq" config
// is ignored. The Capo, a block until 2026-12-20, is the global Retune. The Laser Whammy and the Feedback (once the
// Sustainer) have files of their own.

// Pitch Shifter / harmonizer: two voices at fixed intervals (whole semitones) plus a shared detune, and the dry
// signal. One voice a few cents off is a detune chorus; +4 and +7 a major-chord harmony.
extern const BlockDescriptor kPitchShifterBlockDescriptor;

enum PitchShifterParam {
    kPitchParamShift1, // semitones, rounded
    kPitchParamLevel1, // %
    kPitchParamShift2, // semitones, rounded
    kPitchParamLevel2, // %
    kPitchParamDetune, // cents: voice 1 up, voice 2 down
    kPitchParamDry,    // %
    kPitchParamWindow, // retired (ParamSpec::retired): the capo shifter has no window
    kPitchParamTone,   // Hz, low-pass on the voices; off at the top of the range
    kPitchParamCount
};

// Whammy: Position (an expression pedal through MIDI learn) bends from no shift to the chosen interval. Whammy mode is
// the shifted signal only; Harmony adds the dry signal.
extern const BlockDescriptor kWhammyBlockDescriptor;

enum WhammyParam {
    kWhammyParamPosition, // %
    kWhammyParamInterval, // choice: whammyIntervalSemitones()
    kWhammyParamMode,     // choice: Whammy, Harmony
    kWhammyParamCount
};

int whammyIntervalCount();
double whammyIntervalSemitones(int index);

// Poly Octave (POG style): octaves down and up, for chords too
extern const BlockDescriptor kPolyOctaveBlockDescriptor;

enum PolyOctaveParam {
    kPolyOctParamSub2, // %, two octaves down
    kPolyOctParamSub1, // %
    kPolyOctParamUp1,  // %
    kPolyOctParamUp2,  // %, two octaves up
    kPolyOctParamDry,  // %
    kPolyOctParamTone, // Hz, low-pass on the octaves; off at the top of the range
    kPolyOctParamCount
};

// Harmonizer: one or two voices a scale interval away from the played note, in a key and scale, so a "third above"
// is major or minor as the scale needs. It follows single notes (dsp/PitchTracker.hpp) to know the note; the
// shifting itself works on anything. Notes outside the scale use their nearest scale note's interval. In Poly tracking
// (config "poly"; blocks/TrackedInput.hpp) the intervals come from the lowest of the notes played last.
extern const BlockDescriptor kHarmonizerBlockDescriptor;

enum HarmonizerParam {
    kHarmParamKey,    // choice: C .. B
    kHarmParamScale,  // choice: harmonizerScale()
    kHarmParamVoice1, // choice: scale steps, -Oct .. +Oct
    kHarmParamLevel1, // %
    kHarmParamVoice2, // choice
    kHarmParamLevel2, // %
    kHarmParamDry,    // %
    kHarmParamWindow, // retired (ParamSpec::retired): the capo shifter has no window
    kHarmParamTrack,  // choice: Block In, Rig In: what the played note is found from
    kHarmParamCount
};

// The semitones from the played note (MIDI note number `note`) to the note `steps` scale steps away, for a key
// (0 = C) and scale (index into the Scale choice)
int harmonySemitones(int note, int key, int scale, int steps);

// Detune: one or two voices a few cents off the dry signal (Up, Down or Both), spread across the stereo field: a
// thickening micro-pitch doubler without a chorus's sweep.
extern const BlockDescriptor kDetuneBlockDescriptor;

enum DetuneParam {
    kDetuneParamDetune, // cents
    kDetuneParamVoices, // choice: Both, Up, Down
    kDetuneParamWidth,  // %
    kDetuneParamMix,    // %
    kDetuneParamCount
};

// Arpeggiator: steps the held note or chord through a chord's intervals in a pattern, in time (tempo sync locks the
// steps to the beat). Gate shortens each step for a staccato pattern; Glide slides between steps.
extern const BlockDescriptor kArpeggiatorBlockDescriptor;

enum ArpeggiatorParam {
    kArpParamChord,   // choice: arpChordIntervals()
    kArpParamPattern, // choice: Up, Down, Up-Down, Random
    kArpParamRange,   // choice: 1 Oct, 2 Oct
    kArpParamRate,    // Hz, steps per second; when synced, a note value (rateNoteIndex)
    kArpParamSync,    // toggle
    kArpParamGate,    // %
    kArpParamGlide,   // ms
    kArpParamMix,     // %
    kArpParamCount
};

// The arpeggiator's notes for a chord (Chord choice) over `octaves` (1 or 2), in semitones from the played note,
// lowest first; and which of the `notes` a fixed pattern (Up, Down, Up-Down) plays at step `step`
int arpNoteCount(int chord, int octaves);
int arpNote(int chord, int octaves, int index);
int arpPatternIndex(int pattern, long long step, int notes);

} // namespace lunarrig
