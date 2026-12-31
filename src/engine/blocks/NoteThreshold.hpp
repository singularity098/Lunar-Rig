// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"
#include "engine/dsp/NoteTracker.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace lunarrig {

// The Threshold knob of the pedals that have one (Auto Whammy, Auto Wah, Talk Box): 0 is Off, then a step per semitone
// from the lowest string of a 5-string bass in drop A, about as low as the tracker hears, to the 24th fret of a guitar's
// high E
inline constexpr int kThresholdFirstNote = 21, kThresholdLastNote = 88; // A0, E6
inline constexpr int kThresholdSteps = kThresholdLastNote - kThresholdFirstNote + 1;
inline constexpr ParamSpec kThresholdSpec { "Threshold", "", 0.0f, static_cast<float>(kThresholdSteps), 0.0f, ParamScale::Stepped };

// Until 2026-12-31 the steps began at a guitar's low E. The config of a block whose steps begin at A0 has this key;
// thresholdFromE2() brings the others up to date (ChainMigration.cpp), and the DSP reads them that way until then.
inline constexpr const char* kThresholdLowKey = "thresholdFromA0";
inline constexpr int kThresholdOldFirstNote = 40, kThresholdOldSteps = kThresholdLastNote - kThresholdOldFirstNote + 1;

// An old step as the one for the same note now; Off stays Off
inline int thresholdStepNow(int oldStep)
{
    return oldStep <= 0 ? 0 : std::min(oldStep, kThresholdOldSteps) + kThresholdOldFirstNote - kThresholdFirstNote;
}

// The step of a host value (0..1) saved with the old steps
inline int thresholdStepFromE2(float normalized)
{
    return thresholdStepNow(static_cast<int>(std::lround(std::clamp(normalized, 0.0f, 1.0f) * kThresholdOldSteps)));
}

// The same as a host value
inline float thresholdFromE2(float normalized)
{
    return kThresholdSpec.toNormalized(static_cast<float>(thresholdStepFromE2(normalized)));
}

// Whether a control is one of these (and not a compressor's, in dB)
inline bool isNoteThreshold(const ParamSpec& spec)
{
    return spec.scale == ParamScale::Stepped && std::strcmp(spec.name, kThresholdSpec.name) == 0;
}

// The lowest note (MIDI) a step lets through; 0: Off
inline int thresholdNote(int step)
{
    return step <= 0 ? 0 : kThresholdFirstNote + std::min(step, kThresholdSteps) - 1;
}

// "G3", "Off"
inline std::string thresholdText(int step)
{
    static constexpr const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int note = thresholdNote(step);
    return note <= 0 ? "Off" : names[note % 12] + std::to_string(note / 12 - 1);
}

// Whether what's played is up at a threshold note or over it (the Auto Whammy's Threshold; owner, 2026-12-27: "chug some
// lower notes and riff away, and nothing happens... but as soon as you hit notes above that threshold note, the whammy
// pedal slams down, then it comes back to normal for lower notes again"). The threshold note itself counts as up.
//
// A false yes in the middle of a riff is worse than one a few milliseconds late, so going up takes a pitch that holds
// still up there for kSureMs; coming down takes one estimate. A note that stops leaves it up while it may only have been
// lost (it still rings), and down as soon as it's muted.
class NoteThreshold {
public:
    static constexpr double kSureMs = 4.0;
    static constexpr double kSlack = 0.1;      // semitones either side of the line, so a note near it doesn't flutter
    static constexpr double kGapMs = 20.0;     // this long without a note, and quiet: muted
    static constexpr double kLostMs = 400.0;   // ... or this long, however loud
    static constexpr float kMuted = 0.15f;     // of the note's peak

    // Non-RT
    void prepare(double sampleRate)
    {
        fSure = static_cast<int>(kSureMs * 0.001 * sampleRate);
        fGap = static_cast<int>(kGapMs * 0.001 * sampleRate);
        fLost = static_cast<int>(kLostMs * 0.001 * sampleRate);
        reset();
    }

    // RT. The lowest note (MIDI) that counts as up
    void setNote(int midi)
    {
        // half way to the semitone below
        const double line = midi - 0.5;
        fUpHz = 440.0 * std::exp2((line + kSlack - 69.0) / 12.0);
        fDownHz = 440.0 * std::exp2((line - kSlack - 69.0) / 12.0);
    }

    // RT
    void reset()
    {
        fUp = false;
        fAbove = fOff = 0;
        fPeak = 0.0f;
    }

    // RT. One sample: the tracker's note, and the guitar's level
    bool process(const NoteTracker::Note& note, float level)
    {
        if (note.on && note.hz > 0.0)
        {
            fOff = 0;
            fPeak = note.onset ? level : std::max(fPeak, level);
            fAbove = note.hz >= fUpHz ? std::min(fAbove + 1, 1 << 30) : 0;
            if (fAbove > fSure)
                fUp = true;
            else if (note.hz < fDownHz)
                fUp = false;
        }
        else
        {
            fAbove = 0;
            fOff = std::min(fOff + 1, 1 << 30);
            if (fOff > fLost || (fOff > fGap && level < kMuted * fPeak))
                fUp = false;
        }
        return fUp;
    }

    bool up() const { return fUp; }

private:
    double fUpHz = 0.0, fDownHz = 0.0;
    int fSure = 192, fGap = 960, fLost = 19200;
    int fAbove = 0, fOff = 0;
    float fPeak = 0.0f;
    bool fUp = false;
};

} // namespace lunarrig
