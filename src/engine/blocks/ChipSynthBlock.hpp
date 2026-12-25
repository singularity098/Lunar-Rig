// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

#include <array>

namespace lunarrig {

// Chip Synth: the sound chip of an 8-bit game console, played by your guitar. Pulses at three widths, a stepped triangle, a
// stepped saw, a small wavetable and a metallic buzz; fast arpeggios for chords, the one you're holding among them; a
// second channel; notes that slide in; a hit of noise on each pick; the chip's own volume envelopes and echo; Crush for its
// coarse volume and samples. What moves on it moves 60 times a second, as a game's music did, once a picture.
extern const BlockDescriptor kChipSynthBlockDescriptor;

enum ChipSynthParam {
    kChipParamWave,     // choice: ChipWave
    kChipParamArp,      // choice: ChipArp
    kChipParamArpRate,  // Hz, notes per second
    kChipParamQuantize, // toggle: snap to semitones
    kChipParamVibrato,  // %
    kChipParamCrush,    // %
    kChipParamOctave,   // choice: -2, -1, 0, +1
    kChipParamMix,      // %
    kChipParamPickFilter, // ms a new note must hold steady before it sounds (0 = off)
    kChipParamTrack,    // choice: Block In, Rig In (the clean guitar, before the chain)
    // since 2026-12-25 (kChipChannelsKey)
    kChipParamDuty,     // choice: ChipDuty, how a pulse's width moves
    kChipParamSecond,   // choice: ChipSecond, the second channel
    kChipParamEnvelope, // choice: ChipEnvelope, how a note's volume goes
    kChipParamSlide,    // semitones from the note it starts at
    kChipParamNoise,    // %: a hit of noise on each pick
    kChipParamEcho,     // %
    kChipParamCount
};

enum ChipWave {
    kChipWavePulse12,
    kChipWavePulse25,
    kChipWavePulse50,
    kChipWaveTriangle,
    kChipWaveSaw, // (from here on since 2026-12-25)
    kChipWaveOrgan,
    kChipWaveMetal,
    kChipWaveCount
};

enum ChipArp {
    kChipArpOff,
    kChipArpOctave,
    kChipArpMajor,
    kChipArpMinor,
    kChipArpFifth,
    kChipArpTwoOctaves, // (from here on since 2026-12-25)
    kChipArpSus4,
    kChipArpDim,
    kChipArpMajor7,
    kChipArpMinor7,
    kChipArpChord, // the notes you hold, one after another (Poly)
    kChipArpCount
};

enum ChipDuty { kChipDutySteady, kChipDutyPick, kChipDutyStep, kChipDutySweep, kChipDutyCount };
enum ChipSecond { kChipSecondOff, kChipSecondDetune, kChipSecondOctave, kChipSecondFifth, kChipSecondBass, kChipSecondCount };
enum ChipEnvelope {
    kChipEnvelopeFollow,
    kChipEnvelopeHold,
    kChipEnvelopePluck,
    kChipEnvelopeBlip,
    kChipEnvelopeSwell,
    kChipEnvelopeCount
};

// The config key of blocks that have the controls and the longer lists of 2026-12-25; until the UI brings an old block up to
// date, its host values are the old lists' (chipMigrate())
inline constexpr const char* kChipChannelsKey = "channels";
void chipMigrate(std::array<float, kParamsPerSlot>& params);

// Whether a control does anything with this Wave and Arp: the panel hides those that don't
bool chipUses(int param, int wave, int arp);

} // namespace lunarrig
