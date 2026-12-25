// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/NoteTracker.hpp"
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/PickDetector.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

// When a new note starts, for what should begin again with each one (the Feedback's harmonic, the Laser Whammy's
// moves; 2026-12-25). None of the detectors will do alone: the PickDetector is 3 ms late but also hears a pick in every
// scrape and squeak, the note tracker knows its notes but not for 15 to 40 ms. So:
// - A pick with a jump in the level is a new note at once; but not a finger touching the string before it's picked, some
//   30 dB quieter than the notes. If one passes for a note, the pick after it is one still, however soon.
// - What the tracker starts is one too, if a pick or a jump came shortly before, or it's another note than the one
//   before (a hammer-on); unless it was told at the pick already. A start with neither is the tracker finding the note
//   it had again.
class NoteStarts {
public:
    static constexpr float kJump = 1.35f;        // the level against 20 ms ago's: a pick
    static constexpr double kTogetherMs = 12.0;  // a pick and its jump come this close
    static constexpr double kMemoryMs = 90.0;    // the tracker's start belongs to a pick this recent
    static constexpr double kOnceMs = 110.0;     // ... and to the start told at it
    static constexpr double kApartMs = 45.0;     // two notes at least, unless the second is far louder (kFarLouder)
    static constexpr double kFrontMs = 12.0;     // a pick has reached its level by then
    static constexpr float kFarLouder = 2.0f;
    static constexpr float kFaint = 0.05f;       // of your picks lately (falling 6 dB every two seconds)

    // Non-RT
    void prepare(double sampleRate)
    {
        const double ms = 0.001 * sampleRate;
        fPicks.prepare(sampleRate);
        fLevel.setWindow(sampleRate, 30.0);
        fRise = 1.0f - EnvelopeFollower::coef(sampleRate, 20.0);
        fTogether = static_cast<int>(kTogetherMs * ms);
        fMemory = static_cast<int>(kMemoryMs * ms);
        fOnce = static_cast<int>(kOnceMs * ms);
        fApart = static_cast<int>(kApartMs * ms);
        fFront = static_cast<int>(kFrontMs * ms);
        fForget = static_cast<float>(std::pow(0.5, 1.0 / (2.0 * sampleRate)));
        reset();
    }

    // RT
    void reset()
    {
        fPicks.reset();
        fLevel.reset();
        fPeak = fBefore = fLately = fFrontPeak = 0.0f;
        fSincePick = fSinceJump = fSinceStart = kLong;
        fHz = 0.0;
    }

    // One sample of the guitar, and the tracker's note at it: true where a new note starts
    bool process(float x, const NoteTracker::Note& note)
    {
        fPeak = fLevel.process(std::fabs(x));
        count(fSincePick, fPicks.process(x));
        fLately = std::max(fPeak, fLately * fForget);
        count(fSinceJump, fPeak > std::max(kFloor, kFaint * fLately) && fPeak > kJump * fBefore);
        count(fSinceStart, false);
        fBefore += (fPeak - fBefore) * fRise;
        if (fSinceStart < fFront)
            fFrontPeak = std::max(fFrontPeak, fPeak);
        const bool apart = fSinceStart > fApart || (fSinceStart > fFront && fPeak > kFarLouder * fFrontPeak);
        bool start = apart && fSincePick < fTogether && fSinceJump < fTogether;
        if (note.onset)
        {
            const bool another = fHz > 0.0 && note.hz > 0.0 && std::fabs(std::log2(note.hz / fHz)) > 0.7 / 12.0;
            const bool told = fSinceStart < fOnce;
            start = start || (!told && (another || fSincePick < fMemory || fSinceJump < fMemory)) || (told && another && fSinceStart > fApart);
        }
        if (note.on && note.hz > 0.0)
            fHz = note.hz;
        if (start)
        {
            fSinceStart = 0;
            fFrontPeak = fPeak;
        }
        return start;
    }

    float level() const { return fPeak; }               // the last 30 ms' peak
    int sincePick() const { return fSincePick; }        // samples since what may be a pick
    int sinceJump() const { return fSinceJump; }        // ... since the level jumped
    int sinceStart() const { return fSinceStart; }

private:
    static constexpr int kLong = 1 << 30;
    static constexpr float kFloor = 0.002f; // -54 dBFS

    static void count(int& since, bool now) { since = now ? 0 : std::min(since + 1, kLong); }

    PickDetector fPicks;
    PeakHold fLevel;
    float fPeak = 0.0f, fBefore = 0.0f, fRise = 0.0f, fLately = 0.0f, fForget = 1.0f, fFrontPeak = 0.0f;
    int fSincePick = kLong, fSinceJump = kLong, fSinceStart = kLong;
    int fTogether = 576, fMemory = 4320, fOnce = 5280, fApart = 2160, fFront = 576;
    double fHz = 0.0; // the last note's pitch
};

} // namespace lunarrig
