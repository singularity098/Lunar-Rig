// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/OrganBlock.hpp"

#include "engine/blocks/RotaryBlock.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Fdn.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr float kTwoPi = 6.2831853f;
constexpr int kStops = 5;
enum { kTonewheel, kCombo, kPipe };
constexpr int kTypeCount = 3;
constexpr const char* kTypeNames[] = { "Tonewheel", "Combo", "Pipe" };
constexpr const char* kPercNames[] = { "Off", "2nd", "3rd" };
constexpr const char* kRotorNames[] = { "Off", "Chorus", "Slow", "Fast" };

// 16', 8', 4', 2 2/3', 2': from the wheels' gears, a twelfth a hair flat; a church's is tuned pure
constexpr float kFeet[kStops] = { 0.5f, 1.0f, 2.0f, 2.9966f, 4.0f };

// What a stop is made of: its harmonics' levels, dB. A wheel's is nearly a sine; a transistor organ's a filtered square; the
// pipes measured from a church organ's (VCSL's, CC0): a stopped flute for the 16', open principals for the rest
constexpr int kMaxHarmonics = 9;
struct Wave {
    int count;
    float db[kMaxHarmonics];
};
constexpr float kNone = -200.0f;
constexpr Wave kWheel { 3, { 0.0f, -36.0f, -31.0f } };
constexpr Wave kSquare { 9, { 0.0f, -26.0f, -9.5f, -30.0f, -14.5f, -34.0f, -19.0f, kNone, -24.0f } };
constexpr Wave kBourdon { 5, { 0.0f, -30.0f, -10.0f, -34.0f, -27.0f } };
constexpr Wave kPrincipal { 8, { 0.0f, -7.0f, -12.0f, -17.0f, -21.0f, -25.0f, -29.0f, -32.0f } };

class OrganBlock : public TrackedSynth {
public:
    OrganBlock()
    {
        setMix(100.0f);
        setGlide(0.1f);
        setRelease(20.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kOrganParamSub:
        case kOrganParamFund:
        case kOrganParamOctave:
        case kOrganParamTwelfth:
        case kOrganParamTwoOct:
            // a drawbar's steps are 3 dB each: squared, 50 % is four of its eight down
            fDrawn[static_cast<size_t>(index)] = value * value / 10000.0f;
            break;
        case kOrganParamAttack: fSwellMs = value; break;
        case kOrganParamTone:
            fToneHz = value;
            updateTone();
            break;
        case kOrganParamDry: setDry(value); break;
        case kOrganParamType:
            fType = std::clamp(static_cast<int>(value), 0, kTypeCount - 1);
            fBuilt = false;
            break;
        case kOrganParamClick: fClick = value / 100.0f; break;
        case kOrganParamPerc:  fPerc = std::clamp(static_cast<int>(value), 0, 2); break;
        case kOrganParamRotor:
            fRotor = std::clamp(static_cast<int>(value), 0, 3);
            if (fRotary && fRotor >= 2)
                fRotary->setParam(kRotaryParamSpeed, fRotor == 3 ? 1.0f : 0.0f);
            break;
        case kOrganParamDrive:      fDrive = value / 100.0f; break;
        case kOrganParamPickFilter: setPickFilter(value); break;
        case kOrganParamTrack:      setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fRotary = kRotaryBlockDescriptor.create();
        for (int p = 0; p < kRotaryParamCount; ++p)
            fRotary->setParam(p, kRotaryBlockDescriptor.params[static_cast<size_t>(p)].def);
        fRotary->setParam(kRotaryParamSpeed, fRotor == 3 ? 1.0f : 0.0f);
        fRotary->prepare(fSampleRate, 1);
        fScanner.prepare(static_cast<size_t>(0.004 * fSampleRate));
        fChurch.prepare(fSampleRate, 1.6);
        fChurch.setSize(1.5);
        fChurch.setDecay(2.2);
        fChurch.setDamping(3800.0);
        fNoiseCoef = 1.0f - std::exp(-kTwoPi * 2200.0f / static_cast<float>(fSampleRate));
        updateTone();
        fBuilt = false;
    }

    void resetVoice() override
    {
        if (fRotary)
            fRotary->reset();
        fScanner.reset();
        fChurch.reset();
        fLow = {};
        fBars = {};
        for (size_t k = 0; k < kLanes; ++k)
        {
            // (the wheels never stop: a note takes them up wherever they are)
            const float phase = std::fmod(0.61803f * static_cast<float>(k * k + 1), 1.0f);
            fBars.c[k] = std::cos(kTwoPi * phase);
            fBars.s[k] = std::sin(kTwoPi * phase);
        }
        fCount = 0;
        fWasOn = fDown = false;
        fSwell = fSwelled = fPercLevel = fPuff = fPuffLow = 0.0f;
        fGapLeft = 0;
        fLevel = 0.0f;
        fSounding = 0.0f;
    }

    bool ringing() const override { return fSounding > 1e-5f; }

    // A key plays its note, not your vibrato: small movements off the semitone are kept small, a bend still goes there
    double targetHz(double tracked) override
    {
        const double pitch = 69.0 + 12.0 * std::log2(tracked / 440.0), key = std::round(pitch), off = pitch - key;
        return 440.0 * std::exp2((key + 4.0 * off * off * off - 69.0) / 12.0);
    }

    void render(const Note& note, float& left, float& right) override
    {
        left = right = 0.0f;
        const bool pressed = note.on && (note.onset || !fWasOn);
        // a new key without a pick: a hammer-on, a slide
        const bool moved = note.on && fWasOn && std::fabs(std::log2(note.hz / fHz)) > 0.6 / 12.0;
        fWasOn = note.on;
        if (!note.on && !ringing())
        {
            fCount = 0;
            return;
        }
        if (pressed || moved)
        {
            // the same key again: up for a moment first (8 ms; 12 until 2026-12-25)
            fGapLeft = pressed && fDown ? static_cast<int>(0.008 * fSampleRate) : 0;
            fStrike = true;
            // (it was picked `late` ms ago: a slow Attack is that far on by now, but for its last 2 ms, or it would click)
            fSwelled = pressed ? std::max(0.0f, std::min(note.late, fSwellMs - 2.0f)) / fSwellMs : 0.0f;
        }
        if (fGapLeft > 0)
            --fGapLeft;
        fDown = note.on && fGapLeft == 0;
        if (fStrike && fDown)
        {
            fStrike = false;
            strike(note.envelope / note.reference);
        }
        if (fCount == 0)
            control(note);
        fCount = (fCount + 1) % kBlock;

        // the bars, each its own oscillators through its own contact
        alignas(32) float sumLeft[8] {}, sumRight[8] {};
        for (size_t at = 0; at < fLanes; at += 8)
            for (size_t j = 0; j < 8; ++j)
            {
                const size_t k = at + j;
                fBars.amp[k] += (fBars.to[k] - fBars.amp[k]) * fBars.rise[k];
                const float y = fBars.amp[k] * fBars.s[k];
                const float c = fBars.c[k] * fBars.tc[k] - fBars.s[k] * fBars.ts[k];
                fBars.s[k] = fBars.s[k] * fBars.tc[k] + fBars.c[k] * fBars.ts[k];
                fBars.c[k] = c;
                sumLeft[j] += y * fBars.left[k];
                sumRight[j] += y * fBars.right[k];
            }
        float l = 0.0f, r = 0.0f;
        for (size_t j = 0; j < 8; ++j)
        {
            l += sumLeft[j];
            r += sumRight[j];
        }
        // the click's scratch of the contacts, or a pipe's puff of wind
        if (fPuff > 1e-4f)
        {
            fSeed = fSeed * 1664525u + 1013904223u;
            const float white = static_cast<float>(static_cast<int32_t>(fSeed)) / 2147483648.0f;
            fPuffLow += (white - fPuffLow) * fNoiseCoef;
            const float puff = fPuff * (fType == kPipe ? fPuffLow : white - fPuffLow);
            l += puff;
            r += puff;
            fPuff *= fPuffFall;
        }
        fLevel += (fGate - fLevel) * 0.004f;
        left = l * fLevel;
        right = r * fLevel;
    }

    void finish(float& left, float& right) override
    {
        const float loud = std::min(reference(), 0.25f) / kFirstReference;
        if (fDrive > 0.0f)
        {
            // the amp, driven the same however hot your guitar is
            const float gain = 3.0f + 40.0f * fDrive * fDrive, scale = std::max(0.02f, loud);
            const float rest = std::tanh(0.2f);
            const float back = scale / std::pow(gain, 0.75f), wet = std::min(1.0f, 4.0f * fDrive);
            const auto amp = [&](float x) { return x + ((std::tanh(x / scale * gain + 0.2f) - rest) * back - x) * wet; };
            left = amp(left);
            right = amp(right);
        }
        for (int k = 0; k < 2 && fToneCoef < 1.0f; ++k)
        {
            fLow[static_cast<size_t>(2 * k)] += (left - fLow[static_cast<size_t>(2 * k)]) * fToneCoef;
            fLow[static_cast<size_t>(2 * k + 1)] += (right - fLow[static_cast<size_t>(2 * k + 1)]) * fToneCoef;
            left = fLow[static_cast<size_t>(2 * k)];
            right = fLow[static_cast<size_t>(2 * k + 1)];
        }
        if (fType == kPipe)
        {
            float l, r;
            fChurch.process(left, right, l, r);
            left += 0.55f * l;
            right += 0.55f * r;
            return;
        }
        if (fRotor >= 1)
        {
            // the scanner: along a delay line and back 6.9 times a second, its sound and the dry one together; a little of it is
            // on with the speaker too, as most players have it
            const float x = 0.5f * (left + right);
            fScanner.write(x);
            fScan += static_cast<float>(6.9 / fSampleRate);
            fScan -= std::floor(fScan);
            const float turn = 0.5f + 0.5f * std::sin(kTwoPi * fScan);
            const float y = fScanner.readFractional(1.0f + 0.0011f * turn * static_cast<float>(fSampleRate));
            left = right = fRotor == 1 ? 0.72f * (x + y) : 0.78f * x + 0.42f * y;
        }
        if (fRotor >= 2)
        {
            float* const io[2] = { &left, &right };
            fRotary->process(io, 2, 1);
        }
    }

private:
    static constexpr int kBlock = 32;
    static constexpr size_t kLanes = 48; // (five stops of up to nine harmonics, and the percussion)
    static constexpr size_t kPercLane = 45;

    struct Bars {
        alignas(32) std::array<float, kLanes> ratio {}, level {}, amp {}, to {}, rise {}, c {}, s {}, tc {}, ts {}, left {}, right {};
        std::array<int, kLanes> stop {};
    };

    static Wave wave(int type, int stop)
    {
        return type == kTonewheel ? kWheel : type == kCombo ? kSquare : stop == 0 ? kBourdon : kPrincipal;
    }

    // The type's oscillators
    void build()
    {
        fBuilt = true;
        size_t k = 0;
        for (int stop = 0; stop < kStops; ++stop)
        {
            const Wave w = wave(fType, stop);
            // a rank of pipes is never quite in tune with the others, nor in the same place
            static constexpr float kCents[kStops] = { 1.2f, 0.0f, -1.7f, 2.1f, -2.6f };
            static constexpr float kPan[kStops] = { 0.0f, 0.12f, -0.3f, 0.3f, -0.2f };
            const float feet = fType == kPipe ? (stop == 3 ? 3.0f : kFeet[stop]) * std::exp2(kCents[stop] / 1200.0f) : kFeet[stop];
            const float pan = fType == kPipe ? kPan[stop] : 0.0f;
            for (int h = 0; h < w.count; ++h)
            {
                if (w.db[h] <= kNone)
                    continue;
                fBars.ratio[k] = feet * static_cast<float>(h + 1);
                fBars.level[k] = std::exp2(w.db[h] / 6.02f);
                fBars.stop[k] = stop;
                fBars.left[k] = std::sqrt(1.0f - pan);
                fBars.right[k] = std::sqrt(1.0f + pan);
                ++k;
            }
        }
        for (; k < kLanes; ++k)
        {
            fBars.ratio[k] = 1.0f;
            fBars.level[k] = fBars.to[k] = 0.0f;
            fBars.stop[k] = 0;
            fBars.left[k] = fBars.right[k] = 1.0f;
        }
        fLanes = kLanes;
        for (int stop = 0; stop < kStops; ++stop)
            fContact[static_cast<size_t>(stop)] = -1;
    }

    // A key goes down
    void strike(float hardness)
    {
        for (int stop = 0; stop < kStops; ++stop)
        {
            // its contacts close one after another, over a few ms, in an order that's this key's and this time's own
            fSeed = fSeed * 1664525u + 1013904223u;
            const float whim = static_cast<float>(fSeed >> 8) / 16777216.0f;
            const float spread = fType == kTonewheel ? 0.0045f * fClick : fType == kPipe ? 0.012f : 0.0f;
            fContact[static_cast<size_t>(stop)] = static_cast<int>(whim * spread * static_cast<float>(fSampleRate) / kBlock);
        }
        fPercLevel = 1.0f;
        fSwell = fSwelled;
        const float hard = std::clamp(hardness, 0.3f, 1.2f);
        fPuff = fClick * hard * std::min(1.0f, *std::max_element(fDrawn.begin(), fDrawn.end())) * (fType == kTonewheel ? 0.05f : fType == kCombo ? 0.015f : 0.12f);
        fPuffFall = std::exp(-1.0f / (static_cast<float>(fSampleRate) * (fType == kPipe ? 0.022f : 0.0016f)));
    }

    void control(const Note& note)
    {
        if (!fBuilt)
            build();
        const auto rate = static_cast<float>(fSampleRate);
        fHz = note.hz;
        const auto hz = static_cast<float>(note.hz);
        const auto rising = [rate](float ms) { return 1.0f - std::exp(-1.0f / (0.001f * ms * rate)); };
        fSwell = std::min(1.0f, fSwell + kBlock / (std::max(1.0f, fSwellMs) * 0.001f * rate));
        const float swell = fSwell * fSwell * (3.0f - 2.0f * fSwell);
        fPercLevel *= std::exp(-kBlock / (rate * 0.19f));

        // a contact closes in no time at all, which is the click; a pipe takes a while to speak, a low one longer
        const float close = fType == kPipe ? std::clamp(26.0f * std::sqrt(220.0f / hz), 9.0f, 70.0f)
                                           : 0.15f + 3.5f * (1.0f - fClick) * (1.0f - fClick);
        const float open = fType == kPipe ? 45.0f : 1.2f + 3.0f * (1.0f - fClick);
        const float up = rising(close), down = rising(open);
        const float top = std::min(16000.0f, 0.45f * rate);
        // the 8' of a tonewheel organ with percussion on is a little softer
        const float out = fType == kTonewheel ? 0.036f : fType == kCombo ? 0.03f : 0.028f;
        float sounding = 0.0f;
        for (auto& contact : fContact)
            if (contact >= 0)
                --contact;
        for (size_t k = 0; k < fLanes; ++k)
        {
            float f = hz * fBars.ratio[k];
            float level = fBars.level[k] * fDrawn[static_cast<size_t>(fBars.stop[k])];
            bool closed = fDown && fContact[static_cast<size_t>(fBars.stop[k])] < 0;
            if (k == kPercLane)
            {
                f = hz * (fPerc == 2 ? kFeet[3] : kFeet[2]);
                level = fPerc > 0 && fType != kPipe ? 0.9f * fPercLevel : 0.0f;
                closed = fDown;
            }
            // the highest bars go back an octave where the wheels (or the pipes) end
            while (f > 6000.0f && fBars.level[k] == 1.0f)
                f *= 0.5f;
            // higher wheels and pipes are softer
            level *= std::pow(std::max(f, 60.0f) / 440.0f, fType == kPipe ? -0.25f : -0.12f);
            fBars.to[k] = closed && f < top ? out * level * swell : 0.0f;
            fBars.rise[k] = closed ? up : down;
            const float step = kTwoPi * f / rate;
            fBars.tc[k] = std::cos(step);
            fBars.ts[k] = std::sin(step);
            // (its circle kept round)
            const float round = 1.5f - 0.5f * (fBars.c[k] * fBars.c[k] + fBars.s[k] * fBars.s[k]);
            fBars.c[k] *= round;
            fBars.s[k] *= round;
            sounding = std::max(sounding, fBars.amp[k] + fBars.to[k]);
        }
        fSounding = sounding;
        // a key's as loud however it's pressed, and as long as the string can be heard; what's before the block still turns
        // it up and down
        if (note.on)
        {
            const float level = 20.0f * std::log10(std::max(1e-6f, note.envelope) / note.reference);
            fGate = loudness(note) * std::clamp((level + 50.0f) / 16.0f, 0.0f, 1.0f);
            if (fLevel == 0.0f)
                fLevel = fGate;
        }
    }

    void updateTone()
    {
        fToneCoef = fToneHz >= 19999.0f ? 1.0f : 1.0f - std::exp(-kTwoPi * std::min(fToneHz * 1.55f, 0.45f * static_cast<float>(fSampleRate)) / static_cast<float>(fSampleRate));
    }

    int fType = kTonewheel, fPerc = 0, fRotor = 2;
    std::array<float, kStops> fDrawn { 0.64f, 1.0f, 0.36f, 0.09f, 0.04f };
    float fClick = 0.4f, fDrive = 0.15f, fSwellMs = 5.0f, fToneHz = 7000.0f, fToneCoef = 1.0f;

    Bars fBars;
    size_t fLanes = kLanes;
    bool fBuilt = false, fWasOn = false, fDown = false, fStrike = false;
    std::array<int, kStops> fContact { -1, -1, -1, -1, -1 };
    int fCount = 0, fGapLeft = 0;
    double fHz = 110.0;
    float fSwell = 0.0f, fSwelled = 0.0f, fPercLevel = 0.0f, fPuff = 0.0f, fPuffFall = 0.99f, fPuffLow = 0.0f, fNoiseCoef = 0.2f;
    float fGate = 0.0f, fLevel = 0.0f, fSounding = 0.0f, fScan = 0.0f;
    uint32_t fSeed = 0x0e6a9u;
    std::array<float, 4> fLow {};
    std::unique_ptr<Block> fRotary;
    DelayLine fScanner;
    Fdn fChurch;
};

} // namespace

const BlockDescriptor kOrganBlockDescriptor = {
    "organ",
    "Organ",
    Category::Synth,
    kOrganParamCount,
    {
        ParamSpec { "Sub", "%", 0.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "Fund", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Octave", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "12th", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "2 Oct", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 1000.0f, 5.0f, ParamScale::Log },
        ParamSpec { "Tone", "Hz", 500.0f, 20000.0f, 7000.0f, ParamScale::Log },
        ParamSpec { "Dry", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, kTypeCount - 1.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Click", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Percussion", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kPercNames },
        ParamSpec { "Rotor", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kRotorNames },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 15.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<OrganBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "hammond b3 leslie tonewheel church pipe combo keys",
};

} // namespace lunarrig
