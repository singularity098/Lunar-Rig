// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/RingModBlock.hpp"

#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Oscillator.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kWaveNames[] = { "Sine", "Square" };

class RingModBlock : public Block {
public:
    RingModBlock()
    {
        fFrequency.snap(300.0f);
        fMix.snap(1.0f);
        fDepth.snap(0.0f);
        fSquare.snap(0.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fFrequency.prepare(sampleRate, 0.03);
        fMix.prepare(sampleRate);
        fDepth.prepare(sampleRate, 0.05);
        fSquare.prepare(sampleRate, 0.005);
        fLfo.prepare(sampleRate);
        for (Oversampler4x& product : fProduct)
            product.prepare();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kRingParamFrequency: fFrequency.setTarget(value); break;
        case kRingParamMix:       fMix.setTarget(value / 100.0f); break;
        case kRingParamRate:      fLfo.setRate(value); break;
        case kRingParamDepth:     fDepth.setTarget(value / 100.0f); break;
        case kRingParamWave:      fSquare.setTarget(value >= 0.5f ? 1.0f : 0.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fFrequency.snap(fFrequency.target());
            fMix.snap(fMix.target());
            fDepth.snap(fDepth.target());
            fSquare.snap(fSquare.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const double lfo = Lfo::shape(LfoShape::Sine, fLfo.advance());
            const double hz = fFrequency.next() * std::exp2(fDepth.next() * lfo);
            const double step = hz / (4.0 * fSampleRate);
            const float square = fSquare.next();
            float carrier[4];
            for (float& value : carrier)
            {
                fPhase += step;
                fPhase -= std::floor(fPhase);
                // the sine 3 dB up, so both waves give what comes in back as loud
                const float sine = static_cast<float>(M_SQRT2) * Lfo::shape(LfoShape::Sine, fPhase);
                value = square > 0.0f ? sine + (blepPulse(fPhase, step, 0.5) - sine) * square : sine;
            }
            // equal power: the new pitches have nothing in common with the dry ones
            const float mix = fMix.next();
            const float dry = std::cos(mix * static_cast<float>(M_PI / 2.0));
            const float wet = std::sin(mix * static_cast<float>(M_PI / 2.0));
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                // at 4x the rate: a square's harmonics times the note's reach far past half of it, and what folded back
                // was tones that have nothing to do with either
                int k = 0;
                io[ch][i] = io[ch][i] * dry + wet * fProduct[ch].process(io[ch][i], [&](float x) { return x * carrier[k++]; });
            }
        }
    }

    void reset() override
    {
        fPhase = 0.0;
        for (Oversampler4x& product : fProduct)
            product.reset();
        fLfo.reset();
        fSnap = true;
    }

private:
    double fSampleRate = 48000.0;
    double fPhase = 0.0;
    Oversampler4x fProduct[2];
    Lfo fLfo;
    Smoother fFrequency, fMix, fDepth;
    Smoother fSquare; // how much of the carrier is the square
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kRingModBlockDescriptor = {
    "ringmod",
    "Ring Mod",
    Category::Modulation,
    kRingParamCount,
    {
        ParamSpec { "Frequency", "Hz", 20.0f, 3000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 0.05f, 10.0f, 1.0f, ParamScale::Log },
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Wave", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kWaveNames },
    },
    [] { return std::unique_ptr<Block>(new RingModBlock()); },
};

} // namespace lunarrig
