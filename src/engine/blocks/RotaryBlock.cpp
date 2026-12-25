// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/RotaryBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kSpeedNames[] = { "Slow", "Fast" };

constexpr double kCrossoverHz = 800.0;
constexpr double kDrumRatio = 0.85; // the drum turns a little slower than the horn: 342 rpm to its 400
// The time constants of the speed changes at 100% Ramp: a third of the time they take, which owners measured at 1.25 to
// 1.8 s up and 1 to 2.4 s down for the horn, 5 to 7 s up and 5.5 to 8 s down for the heavy drum
constexpr double kHornUpSeconds = 0.5, kHornDownSeconds = 0.65;
constexpr double kDrumUpSeconds = 1.8, kDrumDownSeconds = 2.2;

// A rotor as a microphone hears it: how far its mouth moves to and fro (the Doppler), and its level turned away from
// the microphone (1 towards it), below and above a split, since it beams its highs more than its lows
struct Rotor {
    float baseMs, swingMs;
    float lowAway, highAway;
    double splitHz;
};

constexpr Rotor kHorn = { 1.0f, 0.4f, 0.62f, 0.38f, 2500.0 };
constexpr Rotor kDrum = { 1.0f, 0.12f, 0.85f, 0.45f, 250.0 };

// The cabinet's walls: the horn heard again from another side of its turn, a little later and softer
struct Reflection {
    double turn;
    float ms, gain;
};
constexpr Reflection kReflections[] = { { 0.31, 1.7f, 0.14f }, { 0.55, 2.9f, 0.1f } };

constexpr double kLateMs = 1.7; // how late a pick comes through (measured: both rotors, their filters and the walls)
constexpr float kOutput = 1.2f; // as loud as bypass, turning

class RotaryBlock : public Block {
public:
    RotaryBlock()
    {
        fBalance.snap(1.0f);
        fMix.snap(1.0f);
        fDrive.snap(0.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        const size_t size = static_cast<size_t>(std::ceil(0.01 * sampleRate));
        fHorn.prepare(size);
        fDrum.prepare(size);
        for (Biquad& filter : fLow)
            filter.setLowPass(sampleRate, kCrossoverHz);
        for (Biquad& filter : fHigh)
            filter.setHighPass(sampleRate, kCrossoverHz);
        for (int ch = 0; ch < 2; ++ch)
        {
            fHornSplit[ch].setLowPass(sampleRate, kHorn.splitHz);
            fDrumSplit[ch].setLowPass(sampleRate, kDrum.splitHz);
        }
        fAmp.prepare();
        fBalance.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fDrive.prepare(sampleRate);
        updateRamp();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kRotaryParamSpeed:   fFast = value >= 0.5f; break;
        case kRotaryParamSlow:    fSlowHz = value; break;
        case kRotaryParamFast:    fFastHz = value; break;
        case kRotaryParamRamp:
            fRamp = value / 100.0f;
            updateRamp();
            break;
        case kRotaryParamDrive:   fDrive.setTarget(value / 100.0f); break;
        case kRotaryParamBalance: fBalance.setTarget(dbToGain(value)); break;
        case kRotaryParamWidth:   fWidth = value / 100.0f; break;
        case kRotaryParamMix:     fMix.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fBalance.snap(fBalance.target());
            fMix.snap(fMix.target());
            fDrive.snap(fDrive.target());
            fHornHz = fFast ? fFastHz : fSlowHz;
            fDrumHz = fHornHz * kDrumRatio;
        }

        const double target = fFast ? fFastHz : fSlowHz;
        // the microphones: left at 0, right up to half a turn round
        const double micOffset = 0.5 * fWidth;
        for (uint32_t i = 0; i < frames; ++i)
        {
            fHornHz += (target - fHornHz) * (target > fHornHz ? fHornUp : fHornDown);
            const double drumTarget = target * kDrumRatio;
            fDrumHz += (drumTarget - fDrumHz) * (drumTarget > fDrumHz ? fDrumUp : fDrumDown);
            fHornPhase += fHornHz / fSampleRate;
            fHornPhase -= std::floor(fHornPhase);
            // the drum turns the other way
            fDrumPhase -= fDrumHz / fSampleRate;
            fDrumPhase -= std::floor(fDrumPhase);

            const float drive = fDrive.next();
            const float balance = fBalance.next();
            const float mix = fMix.next();

            // the amp in front: mono, as in the real cabinet, and as loud however hard it's driven
            float in = io[0][i];
            if (numChannels > 1)
                in = 0.5f * (in + io[1][i]);
            const float gain = 0.001f + 20.0f * drive * drive;
            const float heard = gain * kAmpLevel;
            const float level = std::sqrt(1.0f + heard * heard) / gain;
            const float amp = level * fAmp.process(in, [gain](float v) { return shaper::soft(v * gain); });
            const float low = fLow[1].process(fLow[0].process(amp));
            const float high = fHigh[1].process(fHigh[0].process(amp));
            fHorn.write(high);
            fDrum.write(low);

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const double mic = ch == 1 ? micOffset : 0.0;
                float horn = rotor(kHorn, fHorn, fHornSplit[ch], fHornPhase + mic);
                for (const Reflection& wall : kReflections)
                {
                    const float facing = std::cos(static_cast<float>(2.0 * M_PI * (fHornPhase + mic + wall.turn)));
                    horn += wall.gain * (0.75f + 0.25f * facing)
                            * fHorn.readFractional(milliseconds(kHorn.baseMs + wall.ms - kHorn.swingMs * facing));
                }
                const float drum = rotor(kDrum, fDrum, fDrumSplit[ch], fDrumPhase + mic);
                const float wet = (horn * balance + drum) * kOutput;
                const float x = io[ch][i];
                io[ch][i] = x + (wet - x) * mix;
            }
        }
    }

    double lateness(double before) const override
    {
        return before + (fMix.target() > 0.5f ? kLateMs * 0.001 * fSampleRate : 0.0);
    }

    void reset() override
    {
        fHorn.reset();
        fDrum.reset();
        for (int k = 0; k < 2; ++k)
        {
            fLow[k].reset();
            fHigh[k].reset();
            fHornSplit[k].reset();
            fDrumSplit[k].reset();
        }
        fAmp.reset();
        fHornPhase = 0.0;
        fDrumPhase = 0.25;
        fSnap = true;
    }

private:
    static constexpr float kAmpLevel = 0.05f; // the level (RMS) the amp's drive is matched at

    float milliseconds(float ms) const { return ms * static_cast<float>(fSampleRate / 1000.0); }

    // A rotor at `turn` (0: its mouth faces the microphone, where it's nearest and loudest)
    float rotor(const Rotor& r, const DelayLine& line, OnePole& split, double turn) const
    {
        const float facing = std::cos(static_cast<float>(2.0 * M_PI * turn));
        const float x = line.readFractional(milliseconds(r.baseMs - r.swingMs * facing));
        const float towards = 0.5f + 0.5f * facing;
        const float low = split.lowPass(x);
        return low * (r.lowAway + (1.0f - r.lowAway) * towards)
               + (x - low) * (r.highAway + (1.0f - r.highAway) * towards);
    }

    void updateRamp()
    {
        const double scale = std::max(0.02, static_cast<double>(fRamp));
        const auto step = [&](double seconds) { return 1.0 - std::exp(-1.0 / (seconds * scale * fSampleRate)); };
        fHornUp = step(kHornUpSeconds);
        fHornDown = step(kHornDownSeconds);
        fDrumUp = step(kDrumUpSeconds);
        fDrumDown = step(kDrumDownSeconds);
    }

    double fSampleRate = 48000.0;
    bool fFast = false;
    float fSlowHz = 0.8f;
    float fFastHz = 6.7f;
    float fRamp = 1.0f;
    float fWidth = 0.5f;
    double fHornHz = 0.8, fDrumHz = 0.7;
    double fHornPhase = 0.0, fDrumPhase = 0.25;
    double fHornUp = 0.0, fHornDown = 0.0, fDrumUp = 0.0, fDrumDown = 0.0;
    Oversampler4x fAmp;
    DelayLine fHorn, fDrum; // both microphones read from these
    Biquad fLow[2], fHigh[2]; // two cascaded Butterworths each: a Linkwitz-Riley crossover (the halves sum flat)
    OnePole fHornSplit[2], fDrumSplit[2];
    Smoother fBalance, fMix, fDrive;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kRotaryBlockDescriptor = {
    "rotary",
    "Rotary",
    Category::Modulation,
    kRotaryParamCount,
    {
        ParamSpec { "Speed", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kSpeedNames },
        ParamSpec { "Slow", "Hz", 0.3f, 2.0f, 0.8f, ParamScale::Log },
        ParamSpec { "Fast", "Hz", 3.0f, 9.0f, 6.7f, ParamScale::Log },
        ParamSpec { "Ramp", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Balance", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new RotaryBlock()); },
};

} // namespace lunarrig
