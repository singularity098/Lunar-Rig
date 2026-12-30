// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/TalkBoxBlock.hpp"

#include "engine/blocks/ThresholdGate.hpp"
#include "engine/dsp/OnsetDetector.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

// Vowel formants (adult male voice, after Peterson and Barney)
constexpr Formants kU { 300.0f, 870.0f, 2240.0f };
constexpr Formants kO { 570.0f, 840.0f, 2410.0f };
constexpr Formants kA { 730.0f, 1090.0f, 2440.0f };
constexpr Formants kE { 530.0f, 1840.0f, 2480.0f };
constexpr Formants kI { 270.0f, 2290.0f, 3010.0f };

constexpr const char* kPathNames[] = { "Oo-Ah", "Ee-Ah", "Oo-Ee", "A-E-I-O-U" };
struct Path {
    const Formants* points[5];
    int count;
};
constexpr Path kPaths[] = {
    { { &kU, &kO, &kA }, 3 },
    { { &kI, &kE, &kA }, 3 },
    { { &kU, &kA, &kI }, 3 },
    { { &kA, &kE, &kI, &kO, &kU }, 5 },
};
constexpr int kPathCount = sizeof(kPaths) / sizeof(kPaths[0]);
constexpr float kTwoPi = 6.2831853f;
constexpr const char* kSourceNames[] = { "Pedal", "Envelope", "LFO" };
constexpr int kFormants = 5;
constexpr float kUpper[2] = { 3400.0f, 4450.0f };                              // the fourth and fifth hardly move
constexpr float kBandwidths[kFormants] = { 75.0f, 95.0f, 140.0f, 220.0f, 300.0f }; // Hz, at Resonance 50 %
constexpr int kBlock = 16;                                                    // samples between control updates
constexpr float kAirFrom = 700.0f, kAirTo = 3000.0f;                           // Hz: the lips' 6 dB an octave, between
constexpr float kAir = kAirTo / kAirFrom - 1.0f;
constexpr float kMouthLevel = 0.215f;                                          // the voice's level against the guitar's

// tanh, to a ten-thousandth, without its cost: it runs at 4x the sample rate
float saturate(float x)
{
    const float v = std::clamp(x, -4.95f, 4.95f), v2 = v * v;
    return v * (135135.0f + v2 * (17325.0f + v2 * (378.0f + v2))) / (135135.0f + v2 * (62370.0f + v2 * (3150.0f + 28.0f * v2)));
}

float lerpLog(float a, float b, float t)
{
    return a * std::pow(b / a, t);
}

// What a talk box is: the guitar through a small horn driver, turned up until it's gritty and hardly gets any louder; up a tube
// into the player's mouth; and what the mouth makes of it, into a microphone. A mouth is a tube with resonances one after
// another (a cascade, so each vowel has its natural balance and loudness, like speech), and the lips close it. What leaves
// so small an opening is louder the higher it is, 6 dB an octave: without that, "ee" is a dull "oo".
class TalkBoxBlock : public Block {
public:
    TalkBoxBlock()
    {
        fMix.snap(1.0f);
        fLevel.snap(1.0f);
    }

    bool configure(const nlohmann::json& config) override
    {
        fGate.configure(config);
        return true;
    }

    uint32_t latency() const override { return fGate.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fGate.setRig(input, numChannels); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fGate.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fLevel.prepare(sampleRate);
        fEnvelope.prepare(sampleRate, 5.0, 150.0);
        fDriver.prepare(sampleRate, 2.0, 60.0);
        fOnset.prepare(sampleRate);
        for (Channel& c : fChannels)
        {
            c.tubeLow.set(sampleRate, 160.0, 0.7);
            c.tubeHigh.set(sampleRate, 5200.0, 0.8);
            c.air.setLowPass(sampleRate, kAirTo);
            c.driver.prepare();
        }
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kTalkParamPosition:    fKnob = value / 100.0f; break;
        case kTalkParamVowels:      fPath = std::clamp(static_cast<int>(value), 0, kPathCount - 1); break;
        case kTalkParamSource:      fSource = std::clamp(static_cast<int>(value), 0, 2); break;
        case kTalkParamSensitivity: fSensitivity = value / 100.0f; break;
        case kTalkParamRate:        fRateHz = value; break;
        case kTalkParamResonance:   fNarrow = std::exp2((value - 50.0f) / 33.0f); break;
        case kTalkParamMix:         fMix.setTarget(value / 100.0f); break;
        case kTalkParamLevel:       fLevel.setTarget(dbToGain(value)); break;
        case kTalkParamHuman:       fHuman = value / 100.0f; break;
        case kTalkParamDrive:       fDrive = value / 100.0f; break;
        case kTalkParamThreshold:   fGate.setThreshold(value); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fLevel.snap(fLevel.target());
            fSnapMouth = true;
        }
        const float push = 0.7f + 7.0f * fDrive * fDrive;
        const float even = 1.0f / std::tanh(push);
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float heard = fGate.process(io, numChannels, i);
            float in = std::fabs(io[0][i]);
            if (numChannels > 1)
                in = std::max(in, std::fabs(io[1][i]));
            const float env = fEnvelope.process(in);
            const float level = fDriver.process(in);
            fPicked = fOnset.process(in) || fPicked;
            if (fCount == 0)
                control(env);
            fCount = (fCount + 1) % kBlock;

            // the driver: the same grit however hot your guitar is, and half as many dB between soft and loud
            const float held = std::max(level, 0.002f);
            const float loud = held * std::clamp(std::sqrt(0.16f / held), 0.5f, 4.0f) * kMouthLevel;
            const float mix = fMix.next();
            const float gain = fLevel.next();
            fVoiceGain += (fGainTo - fVoiceGain) * 0.01f;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                Channel& c = fChannels[ch];
                float y = c.driver.process(x / held * push, saturate) * even * loud;
                y = c.tubeHigh.process(c.tubeLow.process(y).high).low;
                for (Svf& formant : c.formants)
                    y = formant.process(y).low;
                y += c.air.highPass(y) * kAir;
                y = c.lips.lowPass(y) * fVoiceGain;
                io[ch][i] = x + ((x + (y - x) * mix) * gain - x) * heard;
            }
        }
    }

    // Where along the vowels it is (0..1): the UI rocks the treadle there (owner, 2026-12-10: a treadle, like the Auto
    // Wah), whatever moves it. Under the Threshold the mouth rests, unless it's your foot's
    float meter() const override
    {
        const float rest = fSource == 0 ? fShown : fSource == 1 ? fKnob : 0.0f;
        return rest + (fShown - rest) * fGate.gate();
    }

    void reset() override
    {
        for (Channel& c : fChannels)
        {
            c.tubeLow.reset();
            c.tubeHigh.reset();
            for (Svf& formant : c.formants)
                formant.reset();
            c.lips.reset();
            c.air.reset();
            c.driver.reset();
        }
        fGate.reset();
        fEnvelope.reset();
        fDriver.reset();
        fOnset.reset();
        fPhase = 0.0f;
        fSpeed = fReach = 1.0f;
        fVowel = 0;
        fPicked = false;
        fCount = 0;
        fSnap = true;
    }

private:
    struct Channel {
        Svf tubeLow, tubeHigh;
        std::array<Svf, kFormants> formants;
        OnePole lips, air;
        Oversampler4x driver;
    };

    // Moves the mouth: where along the vowels it's going, and how far the lips are closed
    void control(float env)
    {
        const auto dt = static_cast<float>(kBlock / fSampleRate);
        const bool picked = fPicked;
        fPicked = false;
        float to = fKnob, closed = 0.0f;
        if (fSource == 1)
        {
            // Position is where it rests; playing harder opens it towards the end of the path
            const float envDb = env > 1e-7f ? 20.0f * std::log10(env) : -140.0f;
            const float topDb = -6.0f - 36.0f * fSensitivity;
            to = fKnob + (1.0f - fKnob) * std::clamp((envDb - (topDb - 30.0f)) / 30.0f, 0.0f, 1.0f);
        }
        else if (fSource == 2)
        {
            to = speak(dt, picked, closed);
        }
        // a mouth is never quite still
        fWander += 1.3f * dt;
        fWander -= std::floor(fWander);
        fWander2 += 0.83f * dt;
        fWander2 -= std::floor(fWander2);
        const float sway = fHuman * (std::sin(kTwoPi * fWander) + std::sin(kTwoPi * fWander2)) * 0.5f;

        // (tongue and jaw take a moment to get anywhere; the lips are quicker)
        const float ease = fSnapMouth ? 1.0f : 1.0f - std::exp(-dt / 0.016f);
        fShown += (to - fShown) * ease;
        fClosed += (closed - fClosed) * (fSnapMouth ? 1.0f : 1.0f - std::exp(-dt / 0.009f));
        const Formants f = talkBoxFormants(fPath, fShown);
        const float to5[kFormants] = { f.f1 * (1.0f + 0.03f * sway) + (230.0f - f.f1) * 0.8f * fClosed, f.f2 * (1.0f - 0.02f * sway) * (1.0f - 0.12f * fClosed),
                                       f.f3, kUpper[0], kUpper[1] };
        for (int k = 0; k < kFormants; ++k)
        {
            const float q = std::clamp(to5[k] / kBandwidths[k] * fNarrow, 0.7f, 40.0f);
            for (Channel& c : fChannels)
                c.formants[static_cast<size_t>(k)].set(fSampleRate, to5[k], q);
        }
        for (Channel& c : fChannels)
            c.lips.setLowPass(fSampleRate, 9000.0f * std::exp2(-3.8f * fClosed));
        // sharper resonances are louder ones: evened out, though an open mouth stays the louder
        fGainTo = (1.0f - 0.9f * fClosed) * std::pow(fNarrow, -0.7f);
        if (fSnapMouth)
            fVoiceGain = fGainTo;
        fSnapMouth = false;
    }

    // LFO: a syllable each turn. At Human 0 the mouth just sweeps to Position and back, evenly. With it, a person's:
    // the lips part, the mouth opens onto the vowel quicker than it leaves it and stays there a moment, no two alike;
    // and a pick starts a syllable of its own, as a player mouths the notes they play. (Along A-E-I-O-U each syllable is
    // the next vowel.)
    float speak(float dt, bool picked, float& closed)
    {
        const float human = std::min(1.0f, 2.0f * fHuman);
        fPhase += fRateHz * fSpeed * dt;
        if (fPhase >= 1.0f || (picked && human > 0.0f && fPhase > 0.2f))
        {
            fPhase = fPhase >= 1.0f ? fPhase - std::floor(fPhase) : 0.0f;
            fSpeed = 1.0f + 0.35f * fHuman * (whim() - 0.5f);
            fReach = 1.0f - 0.35f * fHuman * whim();
            fStay = 0.30f + 0.15f * fHuman * (whim() - 0.5f);
            ++fVowel;
        }
        const float even = 0.5f - 0.5f * std::cos(kTwoPi * fPhase);
        const float opened = 0.26f, leaving = opened + fStay;
        const float t = fPhase < opened ? fPhase / opened : fPhase < leaving ? 1.0f : 1.0f - (fPhase - leaving) / (1.0f - leaving);
        const float spoken = 0.5f - 0.5f * std::cos(0.5f * kTwoPi * t);
        const float edge = std::clamp(std::min(fPhase / 0.07f, (1.0f - fPhase) / 0.12f), 0.0f, 1.0f);
        closed = human * 0.8f * (1.0f - edge * edge * (3.0f - 2.0f * edge));
        const int count = kPaths[fPath].count;
        if (count == 5 && human > 0.0f)
            return fKnob * static_cast<float>(fVowel % count) / static_cast<float>(count - 1);
        return fKnob * (even + (spoken * fReach - even) * human);
    }

    float whim()
    {
        fSeed = fSeed * 1664525u + 1013904223u;
        return static_cast<float>(fSeed >> 8) / 16777216.0f;
    }

    double fSampleRate = 48000.0;
    float fKnob = 1.0f, fSensitivity = 0.5f, fRateHz = 1.0f, fNarrow = 1.0f, fHuman = 0.6f, fDrive = 0.4f;
    int fPath = 0, fSource = 2;

    ThresholdGate fGate;
    std::array<Channel, 2> fChannels;
    EnvelopeFollower fEnvelope, fDriver;
    OnsetDetector fOnset;
    Smoother fMix, fLevel;
    float fShown = 0.0f, fClosed = 0.0f, fVoiceGain = 1.0f, fGainTo = 1.0f;
    float fPhase = 0.0f, fSpeed = 1.0f, fReach = 1.0f, fStay = 0.3f, fWander = 0.0f, fWander2 = 0.37f;
    int fVowel = 0, fCount = 0;
    uint32_t fSeed = 0x7a1cu;
    bool fPicked = false, fSnap = true, fSnapMouth = true;
};

} // namespace

Formants talkBoxFormants(int path, float position)
{
    const Path& p = kPaths[std::clamp(path, 0, kPathCount - 1)];
    const float x = std::clamp(position, 0.0f, 1.0f) * static_cast<float>(p.count - 1);
    const int i = std::min(static_cast<int>(x), p.count - 2);
    const float t = x - static_cast<float>(i);
    const Formants& a = *p.points[i];
    const Formants& b = *p.points[i + 1];
    return { lerpLog(a.f1, b.f1, t), lerpLog(a.f2, b.f2, t), lerpLog(a.f3, b.f3, t) };
}

const BlockDescriptor kTalkBoxBlockDescriptor = {
    "talkbox",
    "Talk Box",
    Category::Wah,
    kTalkParamCount,
    {
        ParamSpec { "Position", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Vowels", "", 0.0f, static_cast<float>(kPathCount - 1), 0.0f, ParamScale::Choice, kPathNames },
        ParamSpec { "Source", "", 0.0f, 2.0f, 2.0f, ParamScale::Choice, kSourceNames },
        ParamSpec { "Sensitivity", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 0.1f, 10.0f, 1.8f, ParamScale::Log },
        ParamSpec { "Resonance", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Human", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        kThresholdSpec,
    },
    [] { return std::unique_ptr<Block>(new TalkBoxBlock()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true, // lookahead
};

} // namespace lunarrig
