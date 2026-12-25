// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/tuner/PitchDetector.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace lunarrig {

// The tuner's analysis side (docs/Architecture.md 4.9). The audio thread copies the dry input into a lock-free
// ring buffer with push(); analyze() runs on another thread and reads the latest audio from it.
//
// The pitch detector doesn't depend on the level, so a quiet input works as well as a loud one; only the gate
// (kGateDb, far below a guitar's level) decides whether there's anything to analyse.
//
// Fast where it can be, steady where it should be (2026-12-25):
// - a new note is read from the shortest window that holds kMinPeriods of it, so a high string answers in some 40 ms
//   instead of the 100 the full window took to fill;
// - a pitch that holds still is averaged over up to 340 ms, one that moves (a peg being turned) over less, so the reading
//   doesn't trail behind it;
// - a note keeps its octave while it rings: a low string's fundamental dies first, and what's left is periodic an octave up.
class Tuner {
public:
    static constexpr double kWindowSeconds = 0.085; // the longest analysis window; long enough for 31 Hz
    static constexpr double kMinPeriods = 4.0;      // a window shorter than that holds at least this many periods...
    static constexpr double kShortClarity = 0.95;   // ...this clearly
    static constexpr double kMovingCents = 0.3;     // a longer span is used if it agrees with the shorter one this well
    static constexpr double kTrustedPeriods = 3.0;  // ...if the shorter one holds this many periods
    static constexpr double kHoldCents = 60.0;      // a held note's octave is looked for this close to where it was
    static constexpr double kHoldAfter = 0.7;       // ...once it has rung this long (seconds): in a riff an octave is a new note
    static constexpr double kHoldShare = 0.7;       // ...and was already this periodic there (1: as much as at its own period)
    static constexpr double kReplaceAfter = 0.05;   // a different reading without a pick lasts this long before the note's forgotten
    static constexpr double kAttackRatio = 1.5;     // a jump in the level this big is a new note
    static constexpr double kMinFrequency = 25.0;
    static constexpr double kMaxFrequency = 1500.0;
    static constexpr double kGateDb = -74.0;        // RMS
    static constexpr double kMinClarity = 0.85;
    static constexpr double kSteadyRatio = 2.0;     // only audio whose level stays within this factor is analysed
    static constexpr double kChunkSeconds = 0.005;  // ...compared in chunks of whole periods at least this long

    // Non-RT, with audio stopped and no analyze() running
    void prepare(double sampleRate);

    // RT. Adds dry input; `right` may be null (mono). Stereo input is analysed as the sum of both channels.
    void push(const float* left, const float* right, uint32_t frames);

    // RT. Forgets the audio pushed so far (call when the tuner is switched on, so old audio isn't analysed).
    void restart() { fStart.store(fWritten.load(std::memory_order_relaxed), std::memory_order_relaxed); }

    // Non-RT. Analyses the most recent audio. Frequency is 0 when there's no clear note.
    PitchDetector::Result analyze();

private:
    // The note held from one analysis to the next
    struct Held {
        double period = 0.0;    // samples; 0: none
        double level = 0.0;     // RMS it has fallen to
        double octave[3] = {};  // how periodic it has been at a half, a third and a quarter of its period
        uint64_t at = 0;        // when it was last read
        double lasted = 0.0;    // seconds since it began
    };
    // How much of the end of fSpan is at a steady level, looking back from `count` until it's `most` or more; `level` is the
    // RMS at its very end
    uint32_t steadySpan(uint32_t count, uint32_t most, double period, double& level) const;
    // Whether a window from there begins just before the note does: too little silence for steadySpan() to notice, but
    // enough to put a low note's reading out by cents
    bool startsInSilence(uint32_t from, double period) const;
    // Whether the audio is at least as loud at the end of fSpan as a full window before it: a note starting, not ending
    bool rising(uint32_t count, uint32_t chunk) const;
    // The period that continues the held note, given what the detector chose; and what it learns from it. 0 for another
    // note without a pick, the first time: one stray reading isn't one.
    double holdOctave(double period, double level, uint64_t now);
    // Takes a reading into `held`: `same` when it's the note there already, else it starts afresh
    void follow(Held& held, bool same, double period, double level, uint64_t now) const;

    PitchDetector fDetector;
    Held fHeld;
    Held fOther;                // a note that may be about to take its place
    uint64_t fHeldStart = 0;    // fStart when fHeld was set

    double fSampleRate = 48000.0;
    std::unique_ptr<std::atomic<float>[]> fRing; // power-of-two size
    uint32_t fRingMask = 0;
    std::atomic<uint64_t> fWritten { 0 }; // samples pushed in total
    std::atomic<uint64_t> fStart { 0 };   // first sample that may be analysed
    std::vector<float> fSpan;
};

} // namespace lunarrig
