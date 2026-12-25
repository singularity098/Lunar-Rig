// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/WarbleBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr double kWowMs = 4.0;       // delay swing at 100% (about 25 cents at 0.5 Hz)
constexpr double kFlutterMs = 0.15;  // at 100% (about 15 cents)
// Flutter comes from several things that turn, and never holds still: two rates that don't meet, and a strength that
// wanders between half and all of it
constexpr double kFlutterHz = 9.0;
constexpr double kFlutter2Hz = 14.7;
constexpr double kFlutterWanderHz = 1.3;
constexpr double kToneOffHz = 19900.0;
constexpr double kBaseMs = 1.0;

class WarbleBlock : public Block {
public:
    WarbleBlock()
    {
        fDepth.snap(0.3f);
        fFlutter.snap(0.15f);
        fMix.snap(1.0f);
        fRandomAmount.snap(0.4f);
        fDrive.snap(0.2f);
        fToneOctave.snap(std::log2(5000.0f));
        fToneOn.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>(std::ceil((2.0 * kWowMs + 2.0 * kFlutterMs + kBaseMs + 2.0) / 1000.0 * sampleRate)));
        fWow.prepare(sampleRate);
        fFlutterLfo.prepare(sampleRate);
        fFlutterLfo.setRate(kFlutterHz);
        fFlutter2Lfo.prepare(sampleRate);
        fFlutter2Lfo.setRate(kFlutter2Hz);
        updateRate();
        fDepth.prepare(sampleRate, 0.05);
        fFlutter.prepare(sampleRate, 0.05);
        fMix.prepare(sampleRate);
        fRandomAmount.prepare(sampleRate, 0.05);
        fDrive.prepare(sampleRate);
        fToneOctave.prepare(sampleRate / kToneTick);
        fToneOn.prepare(sampleRate);
        for (Oversampler4x& tape : fTape)
            tape.prepare();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kWarbleParamDepth:   fDepth.setTarget(value / 100.0f); break;
        case kWarbleParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kWarbleParamFlutter: fFlutter.setTarget(value / 100.0f); break;
        case kWarbleParamRandom:  fRandomAmount.setTarget(value / 100.0f); break;
        case kWarbleParamTone:
            fToneOctave.setTarget(std::log2(value));
            fToneOn.setTarget(value < kToneOffHz ? 1.0f : 0.0f);
            break;
        case kWarbleParamDrive: fDrive.setTarget(value / 100.0f); break;
        case kWarbleParamMix:   fMix.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fDepth.snap(fDepth.target());
            fFlutter.snap(fFlutter.target());
            fMix.snap(fMix.target());
            fRandomAmount.snap(fRandomAmount.target());
            fDrive.snap(fDrive.target());
            fToneOctave.snap(fToneOctave.target());
            fToneOn.snap(fToneOn.target());
            updateTone();
        }
        const float msToSamples = static_cast<float>(fSampleRate / 1000.0);
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fToneAt >= kToneTick)
            {
                fToneAt = 0;
                if (fToneOctave.advance())
                    updateTone();
            }
            // wow: a sine, or as Random goes up a wandering curve; both run, so turning Random never jumps
            const float sine = Lfo::shape(LfoShape::Sine, fWow.advance());
            const float wander = fRandom.next();
            const float wow = sine + (wander - sine) * fRandomAmount.next();
            const float strength = 0.75f + 0.25f * fFlutterRandom.next();
            const float flutter = strength * (0.75f * Lfo::shape(LfoShape::Sine, fFlutterLfo.advance())
                                              + 0.25f * Lfo::shape(LfoShape::Sine, fFlutter2Lfo.advance()));
            const float delay = msToSamples * static_cast<float>(kBaseMs + kWowMs * fDepth.next() * (1.0f + wow)
                                                                 + kFlutterMs * fFlutter.next() * (1.0f + flutter));
            const float mix = fMix.next();
            const float drive = fDrive.next();
            const float tone = fToneOn.next();
            // the tape's saturation, as loud at any Drive
            const float gain = 0.001f + 6.0f * drive;
            const float heard = gain * kTapeLevel;
            const float level = std::sqrt(1.0f + heard * heard) / gain;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                fLines[ch].write(x);
                float y = fLines[ch].readFractional(std::max(1.0f, delay));
                y = level * fTape[ch].process(y, [gain](float v) { return shaper::soft(v * gain); });
                y += (fToneFilter[ch].process(y) - y) * tone;
                io[ch][i] = x + (y - x) * mix;
            }
        }
    }

    double lateness(double before) const override
    {
        const double ms = kBaseMs + kWowMs * fDepth.target() + kFlutterMs * fFlutter.target(); // the tape's middle
        return before + (fMix.target() > 0.5f ? ms * 0.001 * fSampleRate : 0.0);
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fToneFilter[ch].reset();
            fTape[ch].reset();
        }
        fWow.reset();
        fFlutterLfo.reset();
        fFlutter2Lfo.reset(0.3);
        fFlutterRandom.prepare(fSampleRate, kFlutterWanderHz, 0x2545f491u);
        fRandom.prepare(fSampleRate, fRateHz, 0x9e3779b9u);
        fSnap = true;
    }

private:
    void updateRate()
    {
        fWow.setRate(fRateHz);
        fRandom.setRate(fSampleRate, fRateHz);
    }

    void updateTone()
    {
        for (Biquad& filter : fToneFilter)
            filter.setLowPass(fSampleRate, std::min(std::exp2(static_cast<double>(fToneOctave.value())), 0.45 * fSampleRate));
    }

    static constexpr int kToneTick = 16;      // samples between redesigns of the tone filter while it glides
    static constexpr float kTapeLevel = 0.12f; // the level (RMS) Drive is matched at

    double fSampleRate = 48000.0;
    float fRateHz = 0.6f;
    DelayLine fLines[2];
    Biquad fToneFilter[2];
    Oversampler4x fTape[2];
    Lfo fWow, fFlutterLfo, fFlutter2Lfo;
    RandomLfo fRandom, fFlutterRandom;
    Smoother fDepth, fFlutter, fMix, fRandomAmount, fDrive, fToneOctave, fToneOn;
    int fToneAt = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kWarbleBlockDescriptor = {
    "warble",
    "Warble",
    Category::Modulation,
    kWarbleParamCount,
    {
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 0.1f, 5.0f, 0.6f, ParamScale::Log },
        ParamSpec { "Flutter", "%", 0.0f, 100.0f, 15.0f, ParamScale::Linear },
        ParamSpec { "Random", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 20000.0f, 5000.0f, ParamScale::Log },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new WarbleBlock()); },
};

} // namespace lunarrig
