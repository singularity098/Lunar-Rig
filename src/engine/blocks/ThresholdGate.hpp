// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/blocks/NoteStarts.hpp"
#include "engine/blocks/NoteThreshold.hpp"
#include "engine/blocks/TrackedInput.hpp"

#include <algorithm>
#include <cstdint>

namespace lunarrig {

// The Threshold of a pedal that changes the sound even at rest (Auto Wah, Talk Box; owner, 2026-12-30: "the pedal should
// audibly be in bypass when below the threshold note"): how much of the pedal is heard, 0 under the note and 1 from it up,
// with a short fade between. The pedal keeps running behind it, so its sweep is where it should be when it comes in.
// Off, it's all heard and nothing is tracked. The notes are the rig's input's, as the Auto Whammy's (TrackedInput.hpp),
// with the same Lookahead.
class ThresholdGate {
public:
    // Non-RT
    void prepare(double sampleRate)
    {
        fInput.prepare(sampleRate);
        fStarts.prepare(sampleRate);
        fThreshold.prepare(sampleRate);
        fStep = static_cast<float>(1.0 / (0.003 * sampleRate));
        reset();
    }

    // Non-RT: the lookahead from a block's config, and which steps its Threshold has (kThresholdLowKey)
    void configure(const nlohmann::json& config)
    {
        fFromE2 = !(config.is_object() && config.contains(kThresholdLowKey));
        const double lookahead = config.is_object() ? config.value(TrackedInput::kConfigKey, 0.0) : 0.0;
        fInput.configure({ { "poly", false }, { TrackedInput::kConfigKey, lookahead } });
        fInput.setTrackRig(1.0f);
        setThreshold(fKnob);
    }

    uint32_t latency() const { return fInput.latency(); }

    // RT, before each process()
    void setRig(const float* const* input, uint32_t numChannels) { fInput.setRig(input, numChannels); }

    // RT. The knob's step (thresholdNote())
    void setThreshold(float step)
    {
        fKnob = step;
        // (the old steps come as the nearest of the new ones, which are finer: none is lost)
        const int note = thresholdNote(fFromE2 ? thresholdStepFromE2(step / kThresholdSpec.max) : static_cast<int>(step));
        if (note == fNote)
            return;
        // (turned on: what the tracker heard before it was turned off is long over)
        if (fNote == 0)
        {
            if (fInput.latency() == 0) // (with Lookahead it has run all along, and holds the sound)
                fInput.reset();
            fStarts.reset();
            fThreshold.reset();
        }
        fNote = note;
        fThreshold.setNote(note);
    }

    // RT
    void reset()
    {
        fInput.reset();
        fStarts.reset();
        fThreshold.reset();
        fSnap = true;
    }

    // RT. Sample i of the buffer: delays io[..][i] by the lookahead in place, and returns how much of the pedal is heard
    float process(float* const* io, uint32_t numChannels, uint32_t i)
    {
        bool open = true;
        if (fNote > 0)
        {
            const NoteTracker::Note& note = fInput.process(io, numChannels, i);
            fStarts.process(fInput.heard(), note);
            open = fThreshold.process(note, fStarts.level());
        }
        else if (fInput.latency() > 0)
        {
            fInput.process(io, numChannels, i); // (for its delay)
        }
        const float to = open ? 1.0f : 0.0f;
        fGate = fSnap ? to : to > fGate ? std::min(to, fGate + fStep) : std::max(to, fGate - fStep);
        fSnap = false;
        return fGate;
    }

    float gate() const { return fGate; }

private:
    TrackedInput fInput;
    NoteStarts fStarts;
    NoteThreshold fThreshold;
    float fKnob = 0.0f;   // as set, in this block's steps
    bool fFromE2 = false; // ... which are the old ones
    int fNote = 0; // MIDI; 0: Off
    float fGate = 1.0f, fStep = 1.0f;
    bool fSnap = true;
};

} // namespace lunarrig
