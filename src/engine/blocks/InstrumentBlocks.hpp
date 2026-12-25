// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Instruments played from your notes (blocks/TrackedSynth.hpp: single notes, or chords in Poly; Track and Lookahead
// as in the synths).

// Fart: every pick plays a fart sample at your note (an octave down by default): 25 recordings (resources/farts/,
// public domain, cut and measured by tools/prepare_fart_samples.py), each with its pitch measured, played faster or
// slower to land on the note (pitch and length change together, as on a sampler). Random picks one each time from
// those within half an octave of the note (the nearest three if fewer), so high notes get the squeakers and low
// notes the rumbles, never the same twice running. Pitch Natural plays them as recorded. Length cuts them short
// (with a fade), Tone darkens (a low-pass) or thins (a high-pass), Hold Held fades them out when the note ends.
// Up to three at once; a fourth fades out the oldest. Overlap Single plays one at a time (a new one cuts the last
// short; in Poly, only the lowest note of a chord plays). Duration Fixed keeps every fart its recorded length at any
// pitch (granular: overlapping grains read at the note's speed while the sample moves on at its own).
// (Overlap and Duration came after Track, owner 2026-11-10: the slots keep their order.)
extern const BlockDescriptor kFartBlockDescriptor;

enum FartParam {
    kFartParamType,    // choice: Random, then fartTypeName()
    kFartParamLength,  // %, of each sample's length
    kFartParamTone,    // %, 50 = as recorded
    kFartParamPitch,   // choice: Follow, Natural
    kFartParamOctave,  // choice: -2, -1, 0, +1
    kFartParamMix,     // %
    kFartParamHold,    // choice: One Shot, Held
    kFartParamPickFilter, // ms
    kFartParamTrack,   // choice: Block In, Rig In
    kFartParamOverlap, // choice: Stack, Single
    kFartParamDuration, // choice: Varies, Fixed
    kFartParamCount
};

constexpr int kFartTypes = 25;
const char* fartTypeName(int type);

// Families of instruments are one pedal each, named after the family (owner, 2026-12-24: "when a clarinet is hiding
// behind the saxophone ... it's just not very obvious"; decisions log 78). Their typeIds, and the names here, are from
// when they were named after its most common instrument: Brass is `trumpet`, Woodwinds `saxophone`, Harmonica &
// Accordion `harmonica`, Mallets `xylophone`, Plucked Strings `banjo`. The Violin kept its name.

// Brass and Violin (PerformedBlocks.cpp; owner, 2026-12-23: the synthesized ones sounded nothing like it): your notes
// played with what recordings of real players' notes were measured to be made of (dsp/PerformedTone.hpp,
// resources/instruments/): each harmonic's level at each pitch and loudness, and how the pitch, the loudness, the
// breath or bow noise and every harmonic moved in time. A pick is a new breath or bow stroke; a hammer-on or slide
// carries the note over. How hard a note is played is judged against how hard you've been picking lately. Room is the
// small room it's played in. Blocks saved before Room haven't the "room" config key (ChainMigration).
inline constexpr const char* kPerformedRoomKey = "room";

// Brass: Bright and how hard you pick open it up; it scoops into notes, growls (a flutter) and has a delayed vibrato.
// Mute: open, Harmon or straight, each from recordings of that mute (Straight was Cup until 2026-12-23).
extern const BlockDescriptor kTrumpetBlockDescriptor;

enum TrumpetParam {
    kTrumpetParamBright,  // %
    kTrumpetParamGrowl,   // %
    kTrumpetParamScoop,   // cents below the note each note starts
    kTrumpetParamVibrato, // %
    kTrumpetParamMute,    // choice: Open, Harmon, Straight
    kTrumpetParamAttack,  // ms
    kTrumpetParamRelease, // ms
    kTrumpetParamOctave,  // choice: -2, -1, 0, +1
    kTrumpetParamGlide,   // ms
    kTrumpetParamMix,     // %
    kTrumpetParamPickFilter, // ms
    kTrumpetParamTrack,   // choice: Block In, Rig In
    kTrumpetParamRoom,    // %, (after Track: 2026-12-23)
    kTrumpetParamType,    // choice: the brass, the Trumpet first, 0, what blocks saved before it have (2026-12-24)
    kTrumpetParamSection, // toggle: one player or five
    kTrumpetParamCount
};

// Violin: a violin, viola or cello (Body), alone or as five players (Ensemble). The recorded player's vibrato is part of
// the motion: Vibrato is how much of it there is, Rate how fast it goes.
extern const BlockDescriptor kViolinBlockDescriptor;

enum ViolinParam {
    kViolinParamBody,     // choice: Violin, Viola, Cello
    kViolinParamVibrato,  // %
    kViolinParamRate,     // Hz, the vibrato's
    kViolinParamBow,      // %, bow noise
    kViolinParamEnsemble, // toggle
    kViolinParamAttack,   // ms
    kViolinParamRelease,  // ms
    kViolinParamOctave,   // choice: -2, -1, 0, +1
    kViolinParamGlide,    // ms
    kViolinParamMix,      // %
    kViolinParamPickFilter, // ms
    kViolinParamTrack,    // choice: Block In, Rig In
    kViolinParamRoom,     // %, (after Track: 2026-12-23)
    kViolinParamCount
};

// Woodwinds (owner, 2026-12-23: "a saxophone pedal using the same high level of quality"; 2026-12-24: "I want a flute
// and clarinet", as modes of one pedal), played like the Brass and Violin above from recorded players' notes: a tenor's and a saxello's (a soprano's sister), a flute's and a
// clarinet's. The other sizes are those made smaller or bigger. Growl is the player singing into the instrument, Breath
// the air around the note, and Section five players in unison on instruments of different sizes. The knobs are relative:
// at their defaults each type plays as its player does, but without the breath (owner, 2026-12-24).
extern const BlockDescriptor kSaxophoneBlockDescriptor;

enum WindParam {
    kWindParamType,    // choice: four saxophones, four flutes, three clarinets (kWindTypes)
    kWindParamBright,  // %
    kWindParamBreath,  // %
    kWindParamGrowl,   // %
    kWindParamScoop,   // %, how far below the note each note starts
    kWindParamVibrato, // %
    kWindParamSection, // toggle
    kWindParamAttack,  // ms
    kWindParamRelease, // ms
    kWindParamOctave,  // choice: -2, -1, 0, +1 (the Flute and Piccolo an octave above that)
    kWindParamGlide,   // ms
    kWindParamRoom,    // %
    kWindParamMix,     // %
    kWindParamPickFilter, // ms
    kWindParamTrack,   // choice: Block In, Rig In
    kWindParamCount
};

// Harmonica & Accordion: the free reeds (owner, 2026-12-24: "a harmonica pedal?"), one pedal for the family: a blues harp, a chromatic
// harmonica and an accordion, each played from recordings of a real one like the woodwinds above. Hands is the player's, cupped
// round the harp: a wah as a note starts, a flutter as it's held. Bend starts notes under their pitch, Grit is a
// microphone in those hands into a small amp, and Musette three reeds a note, a little apart in pitch. No Breath by
// default, like the Woodwinds (owner, 2026-12-24).
extern const BlockDescriptor kHarmonicaBlockDescriptor;

enum HarmonicaParam {
    kHarpParamType,    // choice: Harmonica, Chromatic, Accordion
    kHarpParamBright,  // %
    kHarpParamBreath,  // %, 25 as recorded
    kHarpParamHands,   // %
    kHarpParamBend,    // %, 100: notes start a whole tone under
    kHarpParamVibrato, // %
    kHarpParamGrit,    // %
    kHarpParamMusette, // toggle
    kHarpParamAttack,  // ms
    kHarpParamRelease, // ms
    kHarpParamOctave,  // choice: -2, -1, 0, +1 (the harmonicas an octave above that)
    kHarpParamGlide,   // ms
    kHarpParamRoom,    // %
    kHarpParamMix,     // %
    kHarpParamPickFilter, // ms
    kHarpParamTrack,   // choice: Block In, Rig In
    kHarpParamCount
};

// Mallets (XylophoneBlock.cpp; owner, 2026-12-24): samples of a real xylophone and the others of its kind, their bars struck with soft, medium or hard
// mallets. It rings on when your string stops, as bars do; Roll strikes the bar over and over while your note lasts, the
// way a player holds a note on one.
extern const BlockDescriptor kXylophoneBlockDescriptor;

enum XylophoneParam {
    kXyloParamMallets, // choice: Soft, Medium, Hard
    kXyloParamBright,  // %
    kXyloParamDecay,   // s, 60 dB down (at most: as recorded)
    kXyloParamRoll,    // toggle
    kXyloParamSpeed,   // the roll's strokes, Hz
    kXyloParamKnock,   // %, the mallet's click (50 = as recorded)
    kXyloParamOctave,  // choice: 0, +1, +2
    kXyloParamMix,     // %
    kXyloParamPickFilter, // ms
    kXyloParamTrack,   // choice: Block In, Rig In
    kXyloParamType,     // choice: the mallet instruments, the Xylophone first, 0, what blocks saved before it have (2026-12-24)
    kXyloParamMotor,    // %, the vibraphone's: how deep its tremolo is
    kXyloParamCount
};

// Plucked Strings (owner, 2026-12-24: "can we add other stringed instruments? Like a mandolin, ukulele, banjo?"),
// one pedal for the family: Type. Real ones' samples plucked by your picks (blocks/StruckSynth.hpp), following your bends.
extern const BlockDescriptor kBanjoBlockDescriptor;

enum BanjoParam {
    kBanjoParamType,    // choice: Banjo, Mandolin, Ukulele, Harp, Zither
    kBanjoParamBright,  // %, 50 as recorded
    kBanjoParamPick,    // %, how much of the pick there is
    kBanjoParamDecay,   // s, the longest: as recorded
    kBanjoParamRing,    // toggle: the strings ring on
    kBanjoParamTremolo, // toggle: tremolo picking
    kBanjoParamSpeed,   // Hz, its strokes
    kBanjoParamOctave,  // choice: -1, 0, +1
    kBanjoParamMix,     // %
    kBanjoParamPickFilter, // ms
    kBanjoParamTrack,   // choice: Block In, Rig In
    kBanjoParamCount
};

// Bass (BassBlock.cpp; owner, 2026-12-25: "all kinds of basses"), one pedal for the family: Type. Real ones' samples plucked by your picks
// (blocks/StruckSynth.hpp), a bowed double bass (dsp/PerformedTone.hpp) and thirteen synthesized ones. An octave down by default: a
// guitar plays in a bass's range. The knobs from Drive to Decay, and Motion, stand for what suits the type at 50%.
extern const BlockDescriptor kBassBlockDescriptor;

enum BassParam {
    kBassParamType,    // choice: Studio, Rock, Metal, Vintage, Slap, Muted, Fretless, Upright, Bowed, Acoustic, 808, Sub, Analog,
                       // Acid, FM, Reese, Wobble, Growl, House, Pluck, Donk, Future, 8-Bit
    kBassParamDrive,   // %, the amp; 0 clean
    kBassParamTone,    // %, how bright
    kBassParamPunch,   // %, how much of the pick, or of the filter's or the pitch's snap
    kBassParamDecay,   // %, how long a note lasts
    kBassParamSub,     // %, a sine at the note under it, past the amp
    kBassParamMotion,  // %, the wobble's depth, the saws' detune, the bow's vibrato (bassUses())
    kBassParamRate,    // Hz, the wobble's
    kBassParamSync,    // toggle: a note value instead
    kBassParamGlide,   // ms, the synthesized ones'
    kBassParamRelease, // ms, how long it takes to stop when you let go
    kBassParamOctave,  // choice: -2, -1 (the default), 0, +1
    kBassParamMix,     // %
    kBassParamPickFilter, // ms
    kBassParamTrack,   // choice: Block In, Rig In
    kBassParamCount
};

// Whether a control does anything with this type: the UI shows only those
bool bassUses(int param, int type);

// Piano (PianoBlock.cpp): samples of a Steinway B (resources/piano/), 20 notes struck softly and hard. Each note you pick
// strikes one, up to twelve ringing at once, brighter the harder you pick. Letting go of a note damps it, unless Sustain
// is on (the pedal down). Decay at its top lets notes ring as recorded; Detune sets a copy of each a little out of tune.
extern const BlockDescriptor kPianoBlockDescriptor;

enum PianoParam {
    kPianoParamBright,  // %
    kPianoParamDecay,   // s
    kPianoParamSustain, // toggle
    kPianoParamDetune,  // cents
    kPianoParamHammer,  // %
    kPianoParamTone,    // Hz, low-pass
    kPianoParamOctave,  // choice: -2, -1, 0, +1
    kPianoParamMix,     // %
    kPianoParamPickFilter, // ms
    kPianoParamTrack,   // choice: Block In, Rig In
    kPianoParamCount
};

} // namespace lunarrig
