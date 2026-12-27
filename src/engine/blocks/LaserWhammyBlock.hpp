// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace lunarrig {

// Auto Whammy (the Laser Whammy until 2026-12-25; owner, 2026-12-08; after the hybrid ring-mod and pitch-shift "laser" pedals): a whammy that moves by
// itself. Each Mode is a pair of settings at heel and toe: a pitch shift (with a second voice a few cents off in some,
// for a chorused beam), a ring modulator's frequency and how much of it, and whether the dry note stays under it. What
// moves the pedal between them is the Source:
//
// - Pick (since 2026-12-25, the default): every note you pick plays the mode's own move (LaserMove), in time rather than by
//   how loud you play, so a dive starts on the note you played and a shot lands on it. Wait holds it back, Time is how
//   long it takes, Rate how often it comes again, Random makes each one different.
// - Envelope (your playing's level: Sensitivity, Attack, Decay), LFO (Rate, Sync, Shape) and Pedal (Position: an
//   expression pedal through MIDI learn), as before. With Envelope and LFO, Position is where it rests and the sweep
//   goes from there to the toe; Reverse turns it over (it rests at the toe and playing brings it back).
//
// Threshold (Pick; owner, 2026-12-27): only notes from there up move the pedal, and under it the guitar goes through as it
// is (NoteThreshold.hpp). It has Sensitivity's slot, which only the Envelope uses: all sixteen were taken.
//
// Depth scales what the mode does to the pitch (and the ring modulator's sweep), whatever the source.
extern const BlockDescriptor kLaserWhammyBlockDescriptor;

enum LaserWhammyParam {
    kLaserWhammyParamMode,        // choice: laserMode()
    kLaserWhammyParamPosition,    // %: the pedal (Pedal), or where it rests
    kLaserWhammyParamSource,      // choice: LaserSource
    kLaserWhammyParamSensitivity, // Envelope: dB of gain into it. Pick: Threshold (kLaserThresholdSpec)
    kLaserWhammyParamAttack,      // ms, the envelope's
    kLaserWhammyParamDecay,       // ms, the envelope's
    kLaserWhammyParamDirection,   // choice: Normal, Reverse
    kLaserWhammyParamRate,        // Hz: the LFO's, or how often a move comes again
    kLaserWhammyParamSync,        // toggle: Rate as a note value
    kLaserWhammyParamShape,       // choice: Sine, Triangle, Ramp Up, Ramp Down, Square
    kLaserWhammyParamMix,         // %
    kLaserWhammyParamLevel,       // dB
    // since 2026-12-25 (kLaserMovesKey)
    kLaserWhammyParamWait,        // s from the pick until the move
    kLaserWhammyParamTime,        // ms: how long the move (a dive, a shot, one dip) takes
    kLaserWhammyParamDepth,       // %
    kLaserWhammyParamRandom,      // %
    kLaserWhammyParamCount
};

enum LaserSource { kLaserSourcePick, kLaserSourceEnvelope, kLaserSourceLfo, kLaserSourcePedal };

// The config key of a block with the controls and the modes of 2026-12-25. One without it has the old lists' Mode and
// Source, which laserMigrate() turns into the new ones' (ChainMigration.cpp), and the DSP reads that way until then.
inline constexpr const char* kLaserMovesKey = "moves";
// Host values (0..1) of the old Mode and Source into the new lists' (what they were called stays; the rest of the
// controls are the same)
void laserMigrate(std::array<float, kParamsPerSlot>& params);

// ... and of one that has the Threshold and the Slam mode (2026-12-27). One without it has the list of modes before Slam, and
// under Pick whatever Sensitivity was left at, which did nothing: laserThresholdMigrate() turns the Threshold Off.
inline constexpr const char* kLaserThresholdKey = "threshold";
void laserThresholdMigrate(std::array<float, kParamsPerSlot>& params);

// The Threshold, as the UI shows it while Source is Pick, on the slot Sensitivity has otherwise: 0 is Off, then a step per
// semitone from kLaserFirstNote
extern const ParamSpec kLaserThresholdSpec;
inline constexpr int kLaserFirstNote = 40; // E2
int laserThresholdNote(int step);          // MIDI; 0: Off
std::string laserThresholdText(int step);  // "G3", "Off"

// What a note does with the pedal (Source: Pick). 0 is the heel, 1 the toe.
enum class LaserMove {
    Shot,   // from the toe to the heel, fast and then slower: lands on the note
    Shots,  // ... again and again, at Rate
    Sweep,  // from the heel to the toe, and stays there
    Rise,   // from the toe up to the heel, and stays there
    Dips,   // at the heel, with a short visit to the toe at Rate
    Cycle,  // back and forth at Rate (Shape), coming in over Time
    Wobble, // ... about the middle, where the pitch is the note's
    Flutter, // once: about the middle too, the bar flicked and left to shake at Rate until it's still (Time)
    Steps,  // somewhere else at each step of Rate
    Hold,   // at the toe
    Slam,   // down to the toe on the first note, and there until the notes stop or go under the Threshold
};

struct LaserMode {
    const char* name;
    LaserMove move;
    float pitchHeel, pitchToe; // semitones
    float ringHeel, ringToe;   // Hz, the ring modulator's carrier
    float ringAtHeel, ringAtToe; // 0..1: how much of the sound is ring modulated
    float detune;              // cents: a second voice this far above the first (0: none)
    bool dry;                  // the dry note stays under the effect (a harmony)
    // the knobs it's made for: the UI sets them when the mode is picked, with Source at Pick
    float waitS, timeMs, rateHz;
    int shape;                 // of the Shape choice
    float random;              // %
    int note = 0;              // the Threshold (MIDI; 0: Off)
};

int laserModeCount();
const LaserMode& laserMode(int index);
// The controls a mode is made for (parameter, real value)
std::vector<std::pair<int, float>> laserModeSettings(int index);
// The spec of a control with this source (Threshold for Sensitivity under Pick), and its default with this mode, normalized
const ParamSpec& laserSpec(int param, int source);
float laserDefault(int param, int mode, int source);
// Whether a control does anything with this mode and source: the UI shows only those
bool laserUses(int param, int mode, int source);
// The pedal position (0 heel .. 1 toe) for a source's amount (0..1), at rest position `rest`, reversed or not
float laserPedalPosition(float rest, float amount, bool reverse);

} // namespace lunarrig
