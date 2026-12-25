// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Xylophone and the other mallet instruments (InstrumentBlocks.hpp): real ones' samples (resources/xylophone/), struck by
// your notes.

#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/StruckSynth.hpp"

#include <iterator>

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
constexpr int kBars = static_cast<int>(std::size(kXyloNotes)) / kMallets;

// The other instruments', from tools/prepare_struck_samples.py
constexpr StruckNote kMarimbaNotes[] = {
    { 41, 1.7f, { -14.9f, -16.2f } }, { 48, 2.0f, { -12.8f, -15.0f } }, { 55, -0.1f, { -11.8f, -16.0f } },
    { 59, 3.1f, { -10.2f, -10.5f } }, { 65, 0.1f, { -10.0f, -11.9f } }, { 72, 4.5f, { -10.6f, -12.3f } },
    { 79, -2.3f, { -12.7f, -14.3f } }, { 83, 0.1f, { -9.6f, -10.0f } }, { 89, -2.6f, { -14.5f, -14.6f } },
    { 96, -1.4f, { -17.9f, -15.6f } },
};
// with soft and hard mallets
constexpr StruckNote kVibesSoftNotes[] = {
    { 53, -3.3f, { -14.3f, -10.2f } }, { 60, -0.2f, { -7.6f, -14.5f } }, { 67, -0.1f, { -9.7f, -9.9f } },
    { 74, -0.1f, { -9.2f, -10.5f } }, { 81, 0.0f, { -8.5f, -8.9f } }, { 88, -0.0f, { -10.0f, -10.5f } },
};
constexpr StruckNote kVibesHardNotes[] = {
    { 53, 1.7f, { -16.0f, -12.7f } }, { 60, -1.3f, { -14.8f, -13.2f } }, { 67, -0.1f, { -12.7f, -15.3f } },
    { 74, 0.1f, { -9.7f, -10.0f } }, { 81, 0.0f, { -8.0f, -9.7f } }, { 88, -0.0f, { -9.5f, -10.3f } },
};
constexpr StruckNote kGlockNotes[] = {
    { 79, 8.4f, { -12.0f, -17.6f } }, { 84, 12.3f, { -13.4f, -16.5f } }, { 91, 12.0f, { -14.1f, -14.6f } },
    { 96, 15.5f, { -15.3f, -16.0f } }, { 108, 24.4f, { -14.6f, -22.6f } },
};
constexpr StruckNote kBellNotes[] = {
    { 60, 3.1f, { -14.5f, -15.6f } }, { 64, 4.7f, { -14.2f, -15.6f } }, { 68, 5.3f, { -13.6f, -16.8f } },
    { 72, 6.0f, { -13.8f, -14.6f } }, { 76, 11.2f, { -15.8f, -17.6f } },
};
constexpr StruckNote kBalafonNotes[] = {
    { 61, 10.3f, { -17.6f, -20.3f } }, { 65, 18.7f, { -19.9f, -21.0f } }, { 72, -2.7f, { -14.0f, -20.9f } },
    { 77, 1.1f, { -12.4f, -17.5f } }, { 84, 2.7f, { -13.9f, -14.6f } }, { 89, -13.5f, { -12.4f, -16.7f } },
};

enum { kSetXylo, kSetMarimba = kMallets, kSetVibesSoft, kSetVibesHard, kSetGlock, kSetBells, kSetBalafon, kSetCount };
constexpr StruckSet kSets[] = {
    { "0", kXyloNotes, kBars }, { "1", kXyloNotes + kBars, kBars }, { "2", kXyloNotes + 2 * kBars, kBars },
    { "marimba", kMarimbaNotes, static_cast<int>(std::size(kMarimbaNotes)) },
    { "vibes0", kVibesSoftNotes, static_cast<int>(std::size(kVibesSoftNotes)) },
    { "vibes1", kVibesHardNotes, static_cast<int>(std::size(kVibesHardNotes)) },
    { "glock", kGlockNotes, static_cast<int>(std::size(kGlockNotes)) },
    { "bells", kBellNotes, static_cast<int>(std::size(kBellNotes)) },
    { "balafon", kBalafonNotes, static_cast<int>(std::size(kBalafonNotes)) },
};
static_assert(std::size(kSets) == kSetCount);

struct Bars {
    const char* name;
    int sets[kMallets];     // what soft, medium and hard mallets play; where it's the same, the mallets are made softer or harder
    float out;
    int octave;             // up from the knob's, so that it's in its range on a guitar
    int top;                // StruckSynth::fTop
    float motor = 0.0f;     // Hz: a vibraphone's fans
};
// (the Xylophone first: blocks from before there was a Type have a 0 there)
constexpr Bars kInstruments[] = {
    { "Xylophone", { kSetXylo, kSetXylo + 1, kSetXylo + 2 }, 0.26f, 0, 91 },
    { "Marimba", { kSetMarimba, kSetMarimba, kSetMarimba }, 0.26f, -1, 84 },
    { "Vibraphone", { kSetVibesSoft, kSetVibesSoft, kSetVibesHard }, 0.2f, -1, 96, 5.4f },
    { "Glockenspiel", { kSetGlock, kSetGlock, kSetGlock }, 0.16f, 1, 96 },
    { "Tubular Bells", { kSetBells, kSetBells, kSetBells }, 0.2f, -1, 96 },
    { "Balafon", { kSetBalafon, kSetBalafon, kSetBalafon }, 0.26f, 0, 91 },
};
constexpr int kTypeCount = static_cast<int>(std::size(kInstruments));
constexpr const char* kTypeNames[] = { "Xylophone", "Marimba", "Vibraphone", "Glockenspiel", "Tubular Bells", "Balafon" };
static_assert(std::size(kTypeNames) == std::size(kInstruments));

class XylophoneBlock : public StruckSynth {
public:
    XylophoneBlock()
    {
        fSustain = true; // (nothing stops a bar)
        fDecay = fLongest = 3.0f;
        fEven = -14.0f;
        fSlope = 0.1f;
        fShelfHz = 3000.0f;
        fHammerMs = 6.0f;
        updateType();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kXyloParamMallets:
            fMallets = std::clamp(static_cast<int>(value), 0, kMallets - 1);
            updateType();
            break;
        case kXyloParamType:
            fType = std::clamp(static_cast<int>(value), 0, kTypeCount - 1);
            updateType();
            break;
        case kXyloParamMotor: fMotor = value / 100.0f; break;
        case kXyloParamBright:
            fBrightKnob = value;
            updateMallets();
            break;
        case kXyloParamDecay:
            fDecay = value;
            updateDecay();
            break;
        case kXyloParamRoll:   fRoll = value >= 0.5f; break;
        case kXyloParamSpeed:  fSpeed = value; break;
        case kXyloParamKnock:
            fKnock = value;
            updateMallets();
            break;
        case kXyloParamOctave:
            fOctave = value;
            updateType();
            break;
        case kXyloParamMix:    setMix(value); break;
        case kXyloParamPickFilter: setPickFilter(value); break;
        case kXyloParamTrack:  setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        static std::weak_ptr<const StruckSamples> kept; // about 50 MB decoded
        fSamples = StruckSamples::shared(kept, kSets, kSetCount, &builtinXylophoneSample);
        updateType();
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

    // The vibraphone's motor turns a fan in each bar's tube, opening and closing them, all of them together
    void finish(float& left, float& right) override
    {
        const float hz = kInstruments[fType].motor;
        if (hz <= 0.0f || fMotor <= 0.0f)
            return;
        fFan += static_cast<float>(hz / fSampleRate);
        fFan -= std::floor(fFan);
        const float turn = 6.2831853f * fFan;
        left *= 1.0f - 0.55f * fMotor * (0.5f + 0.5f * std::sin(turn));
        right *= 1.0f - 0.55f * fMotor * (0.5f + 0.5f * std::sin(turn + 0.9f));
    }

private:
    void updateType()
    {
        const Bars& bars = kInstruments[fType];
        const int set = bars.sets[fMallets];
        fOut = bars.out;
        fTop = bars.top;
        setNotes(kSets[set].notes, kSets[set].count, fSamples ? fSamples->first(set) : 0);
        setOctave(fOctave + 2.0f + static_cast<float>(bars.octave)); // (setOctave() counts from two down)
        updateMallets();
    }

    // An instrument sampled with one kind of mallets: softer ones are darker and knock less, harder ones the opposite
    void updateMallets()
    {
        const auto& sets = kInstruments[fType].sets;
        const float harder = sets[fMallets] == sets[1] ? static_cast<float>(fMallets - 1) : 0.0f;
        fBright = std::clamp(fBrightKnob + 25.0f * harder, 0.0f, 125.0f);
        fHammer = std::max(-0.9f, (fKnock - 50.0f) / 50.0f * 2.0f + 0.6f * harder);
        updateTone();
    }

    int fType = 0, fMallets = 1;
    float fBrightKnob = 50.0f, fKnock = 50.0f, fOctave = 1.0f, fMotor = 0.5f, fFan = 0.0f;
    bool fRoll = false;
    float fSpeed = 14.0f, fNext = 1.0f;
    int fHand = 0;
    uint32_t fSeed = 0x5eed1u;
};

} // namespace

const BlockDescriptor kXylophoneBlockDescriptor = {
    "xylophone",
    "Mallets",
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
        ParamSpec { "Type", "", 0.0f, kTypeCount - 1.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Motor", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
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
    "xylophone marimba vibraphone vibes glockenspiel tubular bells chimes balafon mallet percussion",
    true, // sampled
};

} // namespace lunarrig
