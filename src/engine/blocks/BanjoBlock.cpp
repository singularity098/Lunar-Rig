// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Banjo and the other plucked strings (InstrumentBlocks.hpp): real ones' samples (resources/banjo/), plucked by your notes,
// and bent with your bends.

#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/StruckSynth.hpp"

#include <iterator>

namespace lunarrig {

namespace {

constexpr const char* kBanjoOctaveNames[] = { "-1", "0", "+1" };

// The notes sampled, from tools/prepare_struck_samples.py
constexpr StruckNote kBanjoNotes[] = {
    { 39, 26.5f, { -14.2f, -14.2f } }, { 42, 37.9f, { -19.5f, -19.5f } }, { 45, 33.1f, { -15.0f, -15.0f } },
    { 49, 38.8f, { -18.2f, -18.2f } }, { 52, 37.2f, { -17.5f, -17.5f } }, { 55, 61.2f, { -16.9f, -16.9f } },
    { 58, 39.5f, { -16.7f, -16.7f } }, { 63, 4.3f, { -15.0f, -15.0f } }, { 68, 26.0f, { -17.1f, -17.1f } },
    { 71, 11.0f, { -12.7f, -12.7f } },
};
constexpr StruckNote kMandolinNotes[] = {
    { 55, -0.1f, { -21.3f, -23.1f } }, { 59, 4.2f, { -17.2f, -17.6f } }, { 63, 0.1f, { -18.7f, -17.0f } },
    { 67, 3.2f, { -14.1f, -14.2f } }, { 71, 0.1f, { -18.5f, -19.1f } }, { 75, 0.1f, { -21.6f, -23.9f } },
    { 79, 1.0f, { -12.7f, -12.9f } }, { 83, 1.9f, { -16.6f, -20.0f } }, { 88, 1.7f, { -26.7f, -26.8f } },
};
constexpr StruckNote kUkuleleNotes[] = {
    { 60, 0.2f, { -13.5f, -13.5f } }, { 64, -3.1f, { -14.5f, -14.5f } }, { 67, 3.4f, { -14.5f, -14.5f } },
    { 71, -1.8f, { -14.5f, -14.5f } }, { 75, -5.3f, { -17.9f, -17.9f } }, { 79, -6.5f, { -15.5f, -15.5f } },
    { 84, -3.0f, { -12.7f, -12.7f } },
};
constexpr StruckNote kHarpNotes[] = {
    { 31, -28.6f, { -15.4f, -15.1f } }, { 38, -8.6f, { -11.0f, -11.4f } }, { 45, -7.6f, { -11.5f, -12.2f } },
    { 52, -5.7f, { -13.9f, -14.8f } }, { 59, -13.5f, { -11.3f, -12.3f } }, { 65, -0.4f, { -11.5f, -12.7f } },
    { 72, -11.4f, { -14.4f, -17.3f } }, { 79, -3.8f, { -14.1f, -17.4f } }, { 86, -7.0f, { -14.8f, -15.3f } },
    { 93, -19.0f, { -15.1f, -16.7f } },
};
constexpr StruckNote kZitherNotes[] = {
    { 47, 0.1f, { -13.8f, -23.0f } }, { 51, -0.4f, { -16.1f, -21.3f } }, { 56, -0.5f, { -15.5f, -16.0f } },
    { 61, -1.7f, { -14.9f, -14.8f } }, { 66, 0.5f, { -12.9f, -16.3f } }, { 71, 0.7f, { -13.3f, -15.8f } },
    { 75, -3.2f, { -15.7f, -16.8f } }, { 80, -0.3f, { -15.8f, -21.0f } },
};

constexpr StruckSet kSets[] = {
    { "banjo", kBanjoNotes, static_cast<int>(std::size(kBanjoNotes)) },
    { "mandolin", kMandolinNotes, static_cast<int>(std::size(kMandolinNotes)) },
    { "ukulele", kUkuleleNotes, static_cast<int>(std::size(kUkuleleNotes)) },
    { "harp", kHarpNotes, static_cast<int>(std::size(kHarpNotes)) },
    { "zither", kZitherNotes, static_cast<int>(std::size(kZitherNotes)) },
};

struct Strings {
    const char* name;
    float out;
    int octave;    // up from the knob's, so that it's in its range on a guitar
    int top;       // StruckSynth::fTop
    float damp;    // ms: how long a string takes to stop when the next note comes or you let go
};
// (as in kSets)
constexpr Strings kInstruments[] = {
    { "Banjo", 0.34f, 0, 74, 90.0f },   { "Mandolin", 0.34f, 1, 76, 70.0f }, { "Ukulele", 0.3f, 1, 79, 80.0f },
    { "Harp", 0.28f, 0, 84, 320.0f }, { "Zither", 0.3f, 0, 79, 260.0f },
};
constexpr int kTypeCount = static_cast<int>(std::size(kInstruments));
constexpr const char* kTypeNames[] = { "Banjo", "Mandolin", "Ukulele", "Harp", "Zither" };
static_assert(std::size(kTypeNames) == std::size(kInstruments) && std::size(kSets) == std::size(kInstruments));

class BanjoBlock : public StruckSynth {
public:
    BanjoBlock()
    {
        fDecay = fLongest = 6.0f;
        fEven = -15.0f;
        fSlope = 0.1f;
        fShelfHz = 2500.0f;
        fHammerMs = 10.0f;
        fBends = true;
        updateType();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kBanjoParamType:
            fType = std::clamp(static_cast<int>(value), 0, kTypeCount - 1);
            updateType();
            break;
        case kBanjoParamBright:
            fBright = value;
            updateTone();
            break;
        case kBanjoParamPick: fHammer = std::max(-0.9f, (value - 50.0f) / 50.0f * 1.8f); break;
        case kBanjoParamDecay:
            fDecay = value;
            updateDecay();
            break;
        case kBanjoParamRing:    fSustain = value >= 0.5f; break;
        case kBanjoParamTremolo: fTremolo = value >= 0.5f; break;
        case kBanjoParamSpeed:   fSpeed = value; break;
        case kBanjoParamOctave:
            fOctave = value;
            updateType();
            break;
        case kBanjoParamMix:        setMix(value); break;
        case kBanjoParamPickFilter: setPickFilter(value); break;
        case kBanjoParamTrack:      setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        static std::weak_ptr<const StruckSamples> kept; // about 25 MB decoded
        fSamples = StruckSamples::shared(kept, kSets, kTypeCount, &builtinBanjoSample);
        updateType();
        StruckSynth::prepareVoice();
    }

    void render(const Note& note, float& left, float& right) override
    {
        StruckSynth::render(note, left, right);
        // tremolo picking: down and up in turn, the ups lighter, never quite even, while your note rings
        if (!fTremolo || !held() || note.onset)
        {
            fNext = 1.0f;
            fUp = false;
            return;
        }
        fNext -= static_cast<float>(fSpeed / fSampleRate);
        if (fNext > 0.0f)
            return;
        fSeed = fSeed * 1664525u + 1013904223u;
        const float loose = static_cast<float>(fSeed >> 8) / 16777216.0f - 0.5f;
        fUp = !fUp;
        fNext += 1.0f + 0.1f * loose;
        strikeAgain(note, (fUp ? 0.72f : 0.92f) * (1.0f + 0.2f * loose));
    }

private:
    void updateType()
    {
        const Strings& strings = kInstruments[fType];
        fOut = strings.out;
        fTop = strings.top;
        fDampMs = strings.damp;
        setNotes(kSets[fType].notes, kSets[fType].count, fSamples ? fSamples->first(fType) : 0);
        setOctave(fOctave + 1.0f + static_cast<float>(strings.octave)); // (setOctave() counts from two down)
    }

    int fType = 0;
    float fOctave = 1.0f;
    bool fTremolo = false, fUp = false;
    float fSpeed = 12.0f, fNext = 1.0f;
    uint32_t fSeed = 0xba2d0u;
};

} // namespace

const BlockDescriptor kBanjoBlockDescriptor = {
    "banjo",
    "Plucked Strings",
    Category::Synth,
    kBanjoParamCount,
    {
        ParamSpec { "Type", "", 0.0f, kTypeCount - 1.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Bright", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Pick", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "s", 0.1f, 6.0f, 6.0f, ParamScale::Log },
        ParamSpec { "Ring", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Tremolo", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Speed", "Hz", 6.0f, 20.0f, 12.0f, ParamScale::Linear },
        ParamSpec { "Octave", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kBanjoOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<BanjoBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "banjo mandolin ukulele harp zither koto",
    true, // sampled
};

} // namespace lunarrig
