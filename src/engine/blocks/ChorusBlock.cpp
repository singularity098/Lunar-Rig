// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/ChorusBlock.hpp"

#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/ModVoices.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kTypeNames[] = { "Classic", "Dimension", "Tri", "Vibrato" };

struct Voicing {
    int voices;
    float centerMs; // average delay
    float depthMs;  // modulation at 100% depth (each way)
};

constexpr Voicing kVoicings[] = {
    { 1, 5.0f, 2.2f }, // Classic: a CE-2's delay (measured ones sweep 2.2 to 4.5 ms and 4.5 to 6.8 ms at most)
    { 2, 5.0f, 1.2f }, // Dimension
    { 3, 9.0f, 3.0f }, // Tri
    { 1, 5.0f, 2.3f }, // Vibrato
};

constexpr double kMaxDelayMs = 20.0;
constexpr float kDimensionCross = 0.5f;      // how much of the other side's line is taken away from each side
constexpr double kDimensionCrossHz = 300.0;  // ... above this, so the lows stay whole

// Dimension's LFO: it rests at each end and glides between them
float trapezoid(double phase)
{
    const float t = std::clamp(1.5f * Lfo::shape(LfoShape::Sine, phase), -1.0f, 1.0f);
    return t * (1.5f - 0.5f * t * t);
}

class ChorusBlock : public Block {
public:
    ChorusBlock()
    {
        fDepth.snap(0.5f);
        fMix.snap(0.5f);
        fTone.set(8000.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>(std::ceil(kMaxDelayMs / 1000.0 * sampleRate)) + 4);
        fLfo.prepare(sampleRate);
        fDepth.prepare(sampleRate, 0.05);
        fMix.prepare(sampleRate);
        fTone.prepare(sampleRate);
        fDryLows.prepare(sampleRate);
        fType.prepare(sampleRate);
        for (OnePole& filter : fCross)
            filter.setLowPass(sampleRate, kDimensionCrossHz);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kChorusParamRate:
            fLfo.setRate(value);
            break;
        case kChorusParamDepth:
            fDepth.setTarget(value / 100.0f);
            break;
        case kChorusParamMix:
            fMixKnob = value / 100.0f;
            break;
        case kChorusParamType:
            fType.set(static_cast<ChorusType>(std::clamp(static_cast<int>(value), 0, 3)));
            break;
        case kChorusParamTone:
            fTone.set(value);
            break;
        case kChorusParamWidth:
            fWidth = value / 100.0f;
            break;
        case kChorusParamDryLows:
            fDryLows.set(value);
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fDepth.snap(fDepth.target());
            fTone.snap();
            fDryLows.snap();
            fType.snap();
            fMix.snap(fType.now() == ChorusType::Vibrato ? 1.0f : fMixKnob);
        }

        const float msToSamples = static_cast<float>(fSampleRate / 1000.0);
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float fade = fType.next();
            const ChorusType type = fType.now();
            const Voicing& v = kVoicings[static_cast<int>(type)];
            const double phase = fLfo.advance();
            const float depth = fDepth.next() * v.depthMs;
            // Vibrato is all wet
            fMix.setTarget(type == ChorusType::Vibrato ? 1.0f : fMixKnob);
            const float mix = fMix.next();
            fTone.next();
            fDryLows.next();
            // equal power, so the chorus doesn't jump in level when it's switched in
            const float dryGain = std::cos(mix * static_cast<float>(M_PI / 2.0));
            const float wetGain = std::sin(mix * static_cast<float>(M_PI / 2.0)) * fade;

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float x = io[ch][i];
                const float lows = fDryLows.take(static_cast<int>(ch), x);
                fLines[ch].write(x);
                const auto voice = [&](float lfo) {
                    return fLines[ch].readFractional(std::max(1.0f, (v.centerMs + depth * lfo) * msToSamples));
                };
                const bool right = ch == 1;
                float wet = 0.0f;
                switch (type)
                {
                case ChorusType::Classic:
                    // the right side's LFO up to half a cycle off
                    wet = voice(Lfo::shape(LfoShape::Triangle, phase + (right ? 0.5 * fWidth : 0.0)));
                    break;
                case ChorusType::Dimension: {
                    // two lines swept opposite ways, so one goes up as the other goes down. Each side has its own
                    // line and some of the other one turned over; at full Width the two sides swap them.
                    const double p = phase + (right ? 0.5 * fWidth : 0.0);
                    const float own = voice(trapezoid(p)), other = voice(trapezoid(p + 0.5));
                    wet = (own - kDimensionCross * fCross[ch].highPass(other)) * 0.92f;
                    break;
                }
                case ChorusType::Tri:
                    // a third of a cycle apart; the right side's voices up to halfway between the left's
                    for (int k = 0; k < 3; ++k)
                        wet += voice(Lfo::shape(LfoShape::Triangle, phase + k / 3.0 + (right ? fWidth / 6.0 : 0.0)));
                    wet *= 0.57735f;
                    break;
                case ChorusType::Vibrato:
                    // a sine, as in the CE-1: with a triangle the pitch jumps between two notes
                    wet = voice(Lfo::shape(LfoShape::Sine, phase + (right ? 0.5 * fWidth : 0.0)));
                    break;
                }
                io[ch][i] = lows + x * dryGain + fTone.process(static_cast<int>(ch), wet) * wetGain;
            }
        }
    }

    double lateness(double before) const override
    {
        // (Vibrato has no dry side, whatever the Mix)
        const bool late = fType.now() == ChorusType::Vibrato || fMixKnob > 0.5f;
        return before + (late ? kVoicings[static_cast<size_t>(fType.now())].centerMs * 0.001 * fSampleRate : 0.0);
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fCross[ch].reset();
        }
        fTone.reset();
        fDryLows.reset();
        fLfo.reset();
        fSnap = true;
    }

private:
    double fSampleRate = 48000.0;
    FadedSwitch<ChorusType> fType { ChorusType::Classic };
    float fMixKnob = 0.5f;
    float fWidth = 1.0f;
    DelayLine fLines[2];
    OnePole fCross[2];
    GlidingTone fTone;
    DryLows fDryLows;
    Lfo fLfo;
    Smoother fDepth, fMix;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kChorusBlockDescriptor = {
    "chorus",
    "Chorus",
    Category::Modulation,
    kChorusParamCount,
    {
        ParamSpec { "Rate", "Hz", 0.05f, 10.0f, 0.8f, ParamScale::Log },
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Tone", "Hz", 1000.0f, 20000.0f, 8000.0f, ParamScale::Log },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Dry Lows", "Hz", DryLows::kOffHz, DryLows::kTopHz, DryLows::kOffHz, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new ChorusBlock()); },
};

} // namespace lunarrig
