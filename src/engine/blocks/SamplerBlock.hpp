// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

#include <memory>
#include <string>
#include <vector>

namespace lunarrig {

// Sampler (owner, 2026-12-09): plays the user's own sample (WAV, AIFF, FLAC or MP3; the block config's "path") at every note you play.
// When the sample is loaded its pitch is found (the tuner's detector over its steady part, analyzeSample()), and each
// note plays it shifted from that pitch to the note's, its length unchanged: overlapping grains read at the note's
// speed while the sample moves on at its own, as the Fart's Duration Fixed. Tune corrects the found pitch (an octave
// off, or a sample with no clear pitch, which plays as C3 at Tune 0). Length cuts it short, Tone darkens or thins it,
// Hold Held fades it out when the note ends, Overlap Single plays one at a time. Mono or Poly like the synths
// (blocks/TrackedSynth.hpp); in Poly the voices share the one copy of the sample.
extern const BlockDescriptor kSamplerBlockDescriptor;

enum SamplerParam {
    kSamplerParamLength,  // %, of the sample's length
    kSamplerParamTone,    // %, 50 = as recorded
    kSamplerParamTune,    // semitones, added to the found pitch (what the sample is taken to be)
    kSamplerParamOctave,  // choice: -2, -1, 0, +1
    kSamplerParamMix,     // %
    kSamplerParamHold,    // choice: One Shot, Held
    kSamplerParamOverlap, // choice: Stack, Single
    kSamplerParamPickFilter, // ms
    kSamplerParamTrack,   // choice: Block In, Rig In
    kSamplerParamCount
};

// A sample as the Sampler plays it: mono (the channels' mean), peak-normalized, at its file's rate, with its pitch
struct SamplerSample {
    std::vector<float> pcm;
    double sampleRate = 48000.0;
    double hz = 0.0;      // the pitch found, 0 if none
    double seconds = 0.0; // its length as loaded (at most kSamplerMaxSeconds)
};

// The longest sample loaded, in seconds; the rest of a longer file is left out
constexpr double kSamplerMaxSeconds = 30.0;
// What a sample with no clear pitch is played as, at Tune 0 (C3)
constexpr double kSamplerDefaultHz = 130.8128;

// The pitch of a sample, in Hz, or 0 if it has none clear: the median of the tuner's detector over the windows of its
// first few seconds that are loud and periodic. Not real-time safe.
double analyzeSample(const float* pcm, size_t frames, double sampleRate);

// Loads a sample (WAV, AIFF, FLAC or MP3, src/state/SampleDecoder.*; a file inside a zip too) and finds its pitch; nullptr if it can't be read or
// holds nonsense (NaN, or far past full scale). The same file is loaded once while any block holds it. Not real-time
// safe. The UI calls it too, for the panel's line about the sample.
std::shared_ptr<const SamplerSample> loadSamplerSample(const std::string& path);

// Auditioning (owner, 2026-12-13: clicking through samples plays each): the UI sets the config's "audition" to
// samplerAuditionStamp() when it picks a sample, and a Sampler built from that config within kSamplerAuditionWindowMs
// plays its sample once at its own pitch, without a note. A chain loaded later (a project, a preset, undo) carries an
// old stamp and stays quiet.
constexpr const char* kSamplerAuditionKey = "audition";
constexpr long long kSamplerAuditionWindowMs = 5000;
// Now, in milliseconds since 1970 (the stamp's clock: the UI's and the DSP's processes share it)
long long samplerAuditionStamp();

// "A2" for 110 Hz (the nearest note)
std::string noteName(double hz);

} // namespace lunarrig
