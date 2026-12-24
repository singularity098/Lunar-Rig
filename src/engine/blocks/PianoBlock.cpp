// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Piano (InstrumentBlocks.hpp): a Steinway B's samples (resources/piano/), struck by your notes.

#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/StruckSynth.hpp"

#include <cstdio>
#include <mutex>

namespace lunarrig {

namespace {

constexpr const char* kOctaveNames[] = { "-2", "-1", "0", "+1" };

// The notes sampled, from tools/prepare_piano_samples.py (a piano's tuning is stretched: its lowest notes a little flat,
// its highest a little sharp)
constexpr StruckNote kPianoNotes[] = {
    { 22, -11.0f, { -15.6f, -17.0f } }, { 26, -20.0f, { -15.6f, -16.1f } }, { 30, -4.0f, { -16.2f, -17.9f } },
    { 34, -5.0f, { -18.9f, -18.8f } },  { 38, 3.0f, { -14.6f, -15.1f } },   { 42, 0.0f, { -15.9f, -17.1f } },
    { 46, 10.0f, { -14.8f, -16.1f } },  { 50, 1.3f, { -14.5f, -15.5f } },   { 54, -4.0f, { -15.8f, -16.2f } },
    { 58, -1.0f, { -16.7f, -18.0f } },  { 62, -1.3f, { -14.3f, -14.4f } },  { 66, -3.6f, { -15.9f, -17.8f } },
    { 70, -2.2f, { -14.6f, -16.8f } },  { 74, -0.5f, { -15.7f, -17.7f } },  { 78, 0.0f, { -17.1f, -19.1f } },
    { 82, 2.0f, { -17.0f, -17.0f } },   { 86, 1.0f, { -17.6f, -18.4f } },   { 90, -7.6f, { -17.9f, -17.9f } },
    { 94, -3.0f, { -22.1f, -22.9f } },  { 98, 7.0f, { -26.7f, -26.4f } },
};
constexpr int kNotes = static_cast<int>(sizeof(kPianoNotes) / sizeof(kPianoNotes[0]));

EmbeddedFile pianoFile(int note, int layer)
{
    char id[40];
    std::snprintf(id, sizeof(id), "%03d-%d", kPianoNotes[note].midi, layer);
    return builtinPianoSample(id);
}

// About 45 MB decoded, shared by every Piano there is, and let go with the last one. Non-RT.
std::shared_ptr<const StruckSamples> pianoSamples()
{
    static std::mutex mutex;
    static std::weak_ptr<const StruckSamples> shared;
    const std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const StruckSamples> samples = shared.lock();
    if (!samples)
    {
        samples = std::make_shared<const StruckSamples>(kNotes, &pianoFile);
        shared = samples;
    }
    return samples;
}

class PianoBlock : public StruckSynth {
public:
    PianoBlock() { setNotes(kPianoNotes, kNotes, 0); }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPianoParamBright:
            fBright = value;
            updateTone();
            break;
        case kPianoParamDecay:
            fDecay = value;
            updateDecay();
            break;
        case kPianoParamSustain: fSustain = value >= 0.5f; break;
        case kPianoParamDetune:  fDetune = value; break;
        case kPianoParamHammer:  fHammer = std::max(-0.9f, (value - 50.0f) / 50.0f * 1.5f); break;
        case kPianoParamTone:
            fToneHz = value;
            updateTone();
            break;
        case kPianoParamOctave: setOctave(value); break;
        case kPianoParamMix:    setMix(value); break;
        case kPianoParamPickFilter: setPickFilter(value); break;
        case kPianoParamTrack:  setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fSamples = pianoSamples();
        StruckSynth::prepareVoice();
    }
};

} // namespace

const BlockDescriptor kPianoBlockDescriptor = {
    "piano",
    "Piano",
    Category::Synth,
    kPianoParamCount,
    {
        ParamSpec { "Bright", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "s", 1.0f, 20.0f, 20.0f, ParamScale::Log },
        ParamSpec { "Sustain", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Detune", "ct", 0.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Hammer", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 16000.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<PianoBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
};

} // namespace lunarrig
