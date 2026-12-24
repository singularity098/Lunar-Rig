// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Xylophone (InstrumentBlocks.hpp): a real one's samples (resources/xylophone/), struck by your notes.

#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/StruckSynth.hpp"

#include <cstdio>
#include <mutex>

namespace lunarrig {

namespace {

constexpr const char* kMalletNames[] = { "Soft", "Medium", "Hard" };
constexpr const char* kXyloOctaveNames[] = { "0", "+1", "+2" };
constexpr int kMallets = 3;

// The bars sampled, from tools/prepare_xylophone_samples.py (it's tuned a little sharp, as they are)
constexpr StruckNote kXyloNotes[] = {
    // soft mallets
    { 67, 13.2f, { -9.5f, -18.1f } }, { 72, 12.3f, { -9.7f, -12.0f } }, { 79, 13.8f, { -10.8f, -12.7f } },
    { 84, 15.3f, { -10.3f, -13.2f } }, { 91, 16.1f, { -14.5f, -13.7f } }, { 96, 16.6f, { -14.3f, -16.0f } },
    { 103, 18.3f, { -18.1f, -18.7f } }, { 108, 17.5f, { -22.0f, -20.2f } },
    // medium
    { 67, 12.8f, { -16.3f, -18.0f } }, { 72, 12.3f, { -17.3f, -17.8f } }, { 79, 13.8f, { -12.8f, -12.5f } },
    { 84, 15.3f, { -14.1f, -16.4f } }, { 91, 16.0f, { -14.6f, -16.8f } }, { 96, 16.6f, { -16.1f, -14.8f } },
    { 103, 20.2f, { -13.8f, -14.1f } }, { 108, 16.8f, { -15.3f, -16.2f } },
    // hard
    { 67, 13.6f, { -21.4f, -18.2f } }, { 72, 12.3f, { -20.1f, -17.8f } }, { 79, 13.8f, { -18.3f, -19.1f } },
    { 84, 15.3f, { -20.2f, -16.7f } }, { 91, 16.0f, { -15.8f, -16.5f } }, { 96, 16.8f, { -17.1f, -16.9f } },
    { 103, 17.5f, { -13.6f, -13.8f } }, { 108, 18.0f, { -16.1f, -16.6f } },
};
constexpr int kBars = static_cast<int>(sizeof(kXyloNotes) / sizeof(kXyloNotes[0])) / kMallets;

EmbeddedFile xyloFile(int note, int layer)
{
    char id[40];
    std::snprintf(id, sizeof(id), "%d-%03d-%d", note / kBars, kXyloNotes[note].midi, layer);
    return builtinXylophoneSample(id);
}

// About 10 MB decoded, shared by every Xylophone there is, and let go with the last one. Non-RT.
std::shared_ptr<const StruckSamples> xyloSamples()
{
    static std::mutex mutex;
    static std::weak_ptr<const StruckSamples> shared;
    const std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const StruckSamples> samples = shared.lock();
    if (!samples)
    {
        samples = std::make_shared<const StruckSamples>(kBars * kMallets, &xyloFile);
        shared = samples;
    }
    return samples;
}

class XylophoneBlock : public StruckSynth {
public:
    XylophoneBlock()
    {
        setNotes(kXyloNotes + kBars, kBars, kBars);
        fSustain = true; // (nothing stops a bar)
        fDecay = fLongest = 3.0f;
        fOut = 0.26f;
        fEven = -14.0f;
        fSlope = 0.1f;
        fTop = 91;
        fShelfHz = 3000.0f;
        fHammerMs = 6.0f;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kXyloParamMallets:
        {
            const int mallets = std::clamp(static_cast<int>(value), 0, kMallets - 1);
            setNotes(kXyloNotes + kBars * mallets, kBars, kBars * mallets);
            break;
        }
        case kXyloParamBright:
            fBright = value;
            updateTone();
            break;
        case kXyloParamDecay:
            fDecay = value;
            updateDecay();
            break;
        case kXyloParamRoll:   fRoll = value >= 0.5f; break;
        case kXyloParamSpeed:  fSpeed = value; break;
        case kXyloParamKnock:  fHammer = std::max(-0.9f, (value - 50.0f) / 50.0f * 2.0f); break;
        case kXyloParamOctave: setOctave(value + 2.0f); break; // (setOctave() counts from two down)
        case kXyloParamMix:    setMix(value); break;
        case kXyloParamPickFilter: setPickFilter(value); break;
        case kXyloParamTrack:  setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fSamples = xyloSamples();
        StruckSynth::prepareVoice();
    }

    void render(const Note& note, float& left, float& right) override
    {
        StruckSynth::render(note, left, right);
        // a roll: two hands in turn, one a little softer, never quite even, from your pick on
        if (!fRoll || !held())
        {
            fNext = 1.0f;
            fHand = 0;
            return;
        }
        if (note.onset)
        {
            fNext = 1.0f;
            fHand = 0;
        }
        fNext -= static_cast<float>(fSpeed / fSampleRate);
        if (fNext > 0.0f)
            return;
        fSeed = fSeed * 1664525u + 1013904223u;
        const float loose = static_cast<float>(fSeed >> 8) / 16777216.0f - 0.5f;
        fHand ^= 1;
        fNext += 1.0f + 0.12f * loose;
        strikeAgain(note, (fHand ? 0.8f : 0.95f) * (1.0f + 0.2f * loose));
    }

private:
    bool fRoll = false;
    float fSpeed = 14.0f, fNext = 1.0f;
    int fHand = 0;
    uint32_t fSeed = 0x5eed1u;
};

} // namespace

const BlockDescriptor kXylophoneBlockDescriptor = {
    "xylophone",
    "Xylophone",
    Category::Synth,
    kXyloParamCount,
    {
        ParamSpec { "Mallets", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kMalletNames },
        ParamSpec { "Bright", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "s", 0.1f, 3.0f, 3.0f, ParamScale::Log },
        ParamSpec { "Roll", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Speed", "Hz", 6.0f, 24.0f, 14.0f, ParamScale::Linear },
        ParamSpec { "Knock", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Octave", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kXyloOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<XylophoneBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "marimba mallet percussion",
};

} // namespace lunarrig
