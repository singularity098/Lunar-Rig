// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Talk box: the guitar through a horn driver and a tube into a player's mouth (reworked 2026-12-24; owner: "sound more like a
// real talk box, like a person is operating it"). Position moves through the chosen vowel path: it follows the Position knob
// (an expression pedal through MIDI learn), your picking (Envelope), or the LFO, the default (owner), which speaks a syllable a
// turn: Human is how much like a person. The driver runs at 4x, and the lips give the upper formants what speech has of them
// (2026-12-25). Threshold (2026-12-30), whatever the Source: only notes from there up talk, and under it the guitar goes
// through as it is (ThresholdGate.hpp); 0 is Off, so it needs no migration. Config: "lookahead" (ms), for the Threshold.
extern const BlockDescriptor kTalkBoxBlockDescriptor;

enum TalkBoxParam {
    kTalkParamPosition,    // %
    kTalkParamVowels,      // choice: talkBoxPath()
    kTalkParamSource,      // choice: Pedal, Envelope, LFO
    kTalkParamSensitivity, // %, Envelope
    kTalkParamRate,        // Hz, LFO
    kTalkParamResonance,   // %
    kTalkParamMix,         // %
    kTalkParamLevel,       // dB
    kTalkParamHuman,       // %, LFO (since 2026-12-24, like Drive: kTalkHumanKey)
    kTalkParamDrive,       // %
    kTalkParamThreshold,   // kThresholdSpec: 0 is Off
    kTalkParamCount
};

// In the config of blocks that have Human and Drive (ChainMigration)
inline constexpr const char* kTalkHumanKey = "human";

struct Formants {
    float f1, f2, f3; // Hz
};

// The formants at `position` (0..1) along vowel path `path` (Vowels choice)
Formants talkBoxFormants(int path, float position);

} // namespace lunarrig
