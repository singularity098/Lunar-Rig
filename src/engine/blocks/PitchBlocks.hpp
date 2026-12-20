// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace xythos {

// Pitch Shifter, Whammy, Poly Octave and Detune shift with the global capo's shifter (dsp/CapoShifter.hpp), one per
// voice (owner, 2026-12-20: the old one warbled): every note of a chord shifted exactly, splices only where the
// waveform matches, no pitch detection, zero reported latency. Their Window controls went (the Pitch Shifter's is
// kept as a retired slot, so Tone keeps its host parameter).
//
// The other pitch blocks (Laser Whammy, Harmonizer, Organ, Arpeggiator, Sustainer) share a delay-line pitch shifter
// (dsp/PitchShifter.hpp): polyphonic, zero reported latency, with a slight warble; a longer Window warbles less on low
// notes but trails more. (An HQ mode, spectral shifting with 25 to 150 ms of latency, was removed on 2026-12-20: too
// much latency to play live; a saved "hq" config is ignored.) The Capo, a block until 2026-12-20, is the global capo.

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

// Laser Whammy (owner, 2026-12-08; after the hybrid ring-mod and pitch-shift "laser" pedals): a whammy that moves by
// itself. Each Mode is a pair of settings at heel and toe: a pitch shift (with a second voice a few cents off in some,
// for a chorused beam), a ring modulator's frequency and how much of it, and whether the dry note stays under it. The
// pedal's position comes from the Source: your playing (Envelope: Attack, Decay, Sensitivity), an LFO (Rate, Sync,
// Shape) or Position (Pedal: an expression pedal through MIDI learn). With Envelope and LFO, Position is where it
// rests and the sweep goes from there to the toe; Down turns it over (it rests at the toe and playing brings it back).
extern const BlockDescriptor kLaserWhammyBlockDescriptor;

enum LaserWhammyParam {
    kLaserWhammyParamMode,        // choice: laserModeName()
    kLaserWhammyParamPosition,    // %: the pedal (Pedal), or where it rests (Envelope, LFO)
    kLaserWhammyParamSource,      // choice: Envelope, LFO, Pedal
    kLaserWhammyParamSensitivity, // dB of gain into the envelope
    kLaserWhammyParamAttack,      // ms, the envelope's
    kLaserWhammyParamDecay,       // ms, the envelope's
    kLaserWhammyParamDirection,   // choice: Up, Down
    kLaserWhammyParamRate,        // Hz, LFO
    kLaserWhammyParamSync,        // toggle: Rate as a note value
    kLaserWhammyParamShape,       // choice: Sine, Triangle, Ramp Up, Ramp Down, Square
    kLaserWhammyParamMix,         // %
    kLaserWhammyParamLevel,       // dB
    kLaserWhammyParamWindow,      // ms
    kLaserWhammyParamCount
};

// A Laser Whammy mode's settings, heel to toe
struct LaserMode {
    const char* name;
    float pitchHeel, pitchToe; // semitones
    float ringHeel, ringToe;   // Hz, the ring modulator's carrier
    float ring;                // 0..1: how much of the sound is ring modulated
    float detune;              // cents: a second voice this far above the first (0: none)
    bool dry;                  // the dry note stays under the effect (a harmony)
};

int laserModeCount();
const LaserMode& laserMode(int index);
// The pedal position (0 heel .. 1 toe) for a source's amount (0..1: the envelope's or the LFO's), at rest position
// `rest`, Down or not
float laserPedalPosition(float rest, float amount, bool down);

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
// (config "poly"; blocks/TrackedInput.hpp) the intervals come from the chord's lowest note.
extern const BlockDescriptor kHarmonizerBlockDescriptor;

enum HarmonizerParam {
    kHarmParamKey,    // choice: C .. B
    kHarmParamScale,  // choice: harmonizerScale()
    kHarmParamVoice1, // choice: scale steps, -Oct .. +Oct
    kHarmParamLevel1, // %
    kHarmParamVoice2, // choice
    kHarmParamLevel2, // %
    kHarmParamDry,    // %
    kHarmParamWindow, // ms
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

// Organ: the guitar turned into stacked organ pipes, with drawbar-like levels for the sub octave, the fundamental,
// the octave, the twelfth and two octaves up; Attack swells each new note in like an organ key instead of a pick.
extern const BlockDescriptor kOrganBlockDescriptor;

enum OrganParam {
    kOrganParamSub,     // %, an octave down
    kOrganParamFund,    // %
    kOrganParamOctave,  // %
    kOrganParamTwelfth, // %, an octave and a fifth up
    kOrganParamTwoOct,  // %
    kOrganParamAttack,  // ms
    kOrganParamTone,    // Hz, low-pass on the organ; off at the top of the range
    kOrganParamDry,     // %
    kOrganParamWindow,  // ms
    kOrganParamCount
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
    kArpParamWindow,  // ms
    kArpParamCount
};

// The arpeggiator's notes for a chord (Chord choice) over `octaves` (1 or 2), in semitones from the played note,
// lowest first; and which of the `notes` a fixed pattern (Up, Down, Up-Down) plays at step `step`
int arpNoteCount(int chord, int octaves);
int arpNote(int chord, int octaves, int index);
int arpPatternIndex(int pattern, long long step, int notes);

// Sustainer (E-Bow, infinite sustain): holds each note at the level you picked it, and over Bloom it grows into a
// harmonic (an octave, a twelfth or two octaves up) like an amp feeding back. A new pick starts again; the note
// lets go when it fades too far to hold.
extern const BlockDescriptor kSustainerBlockDescriptor;

enum SustainerParam {
    kSustainParamSustain,  // %
    kSustainParamBloom,    // ms
    kSustainParamHarmonic, // choice: Octave, Oct+5th, 2 Oct, 5th
    kSustainParamFeedback, // %, how much of the harmonic the note blooms into
    kSustainParamTone,     // Hz, low-pass; off at the top of the range
    kSustainParamMix,      // %
    kSustainParamCount
};

} // namespace xythos
