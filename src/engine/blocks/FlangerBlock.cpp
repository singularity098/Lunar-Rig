// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/FlangerBlock.hpp"

#include "engine/TempoSync.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/ModVoices.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr double kMaxDelayMs = 40.0;
constexpr float kDepthOctaves = 2.0f;

class FlangerBlock : public Block {
public:
    FlangerBlock()
    {
        fDepth.snap(0.6f);
        fManual.snap(1.5f);
        fFeedback.snap(0.5f);
        fMix.snap(0.5f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (FlangerLine& line : fLines)
            line.prepare(sampleRate, kMaxDelayMs);
        fNotches.prepare(sampleRate, NotchMix::Effect::Flanger);
        fLfo.prepare(sampleRate);
        fDepth.prepare(sampleRate, 0.05);
        fManual.prepare(sampleRate, 0.05);
        fFeedback.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fDryLows.prepare(sampleRate);
        updateRate();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kFlangerParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kFlangerParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kFlangerParamDepth:
            fDepth.setTarget(value / 100.0f);
            break;
        case kFlangerParamManual:
            fManual.setTarget(value);
            break;
        case kFlangerParamFeedback:
            fFeedback.setTarget(std::clamp(value, -95.0f, 95.0f) / 100.0f);
            break;
        case kFlangerParamMix:
            fMix.setTarget(value / 100.0f);
            break;
        case kFlangerParamWidth:
            fWidth = value / 100.0f;
            break;
        case kFlangerParamDryLows:
            fDryLows.set(value);
            break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateRate();
        }
    }

    void setSongPosition(double beats) override
    {
        // synced: lock the LFO to the song, so the sweep starts from its bottom on the beat
        if (fSync)
        {
            const ParamSpec& spec = kFlangerBlockDescriptor.params[kFlangerParamRate];
            fLfo.syncTo(songPhase(beats, rateNoteBeats(rateNoteIndex(spec.toNormalized(fRateHz)))) + 0.75);
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fDepth.snap(fDepth.target());
            fManual.snap(fManual.target());
            fFeedback.snap(fFeedback.target());
            fMix.snap(fMix.target());
            fDryLows.snap();
        }

        const float msToSamples = static_cast<float>(fSampleRate / 1000.0);
        for (uint32_t i = 0; i < frames; ++i)
        {
            const double phase = fLfo.advance();
            const float depth = fDepth.next();
            const float manual = fManual.next();
            const float feedback = fFeedback.next();
            fNotches.set(fMix.next(), feedback);
            fDryLows.next();

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const double p = phase + (ch == 1 ? 0.5 * fWidth : 0.0);
                const float lfo = Lfo::shape(LfoShape::Triangle, p);
                const float delayMs = manual * std::exp2(depth * kDepthOctaves * lfo);
                float x = io[ch][i];
                const float lows = fDryLows.take(static_cast<int>(ch), x);
                io[ch][i] = lows + fNotches.process(static_cast<int>(ch), x,
                                                    fLines[ch].process(x, delayMs * msToSamples, feedback));
            }
        }
    }

    double lateness(double before) const override
    {
        return before + (fMix.target() > 0.5f ? fManual.target() * 0.001 * fSampleRate : 0.0);
    }

    void reset() override
    {
        for (FlangerLine& line : fLines)
            line.reset();
        fNotches.reset();
        fDryLows.reset();
        fLfo.reset(0.75); // start at the bottom of the sweep
        fSnap = true;
    }

private:
    void updateRate()
    {
        const ParamSpec& spec = kFlangerBlockDescriptor.params[kFlangerParamRate];
        fLfo.setRate(fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : fRateHz);
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fRateHz = 0.3f;
    bool fSync = false;
    float fWidth = 0.5f;
    FlangerLine fLines[2];
    NotchMix fNotches;
    DryLows fDryLows;
    Lfo fLfo;
    Smoother fDepth, fManual, fFeedback, fMix;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kFlangerBlockDescriptor = {
    "flanger",
    "Flanger",
    Category::Modulation,
    kFlangerParamCount,
    {
        ParamSpec { "Rate", "Hz", 0.02f, 10.0f, 0.3f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Manual", "ms", 0.2f, 8.0f, 1.5f, ParamScale::Log },
        ParamSpec { "Feedback", "%", -95.0f, 95.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Dry Lows", "Hz", DryLows::kOffHz, DryLows::kTopHz, DryLows::kOffHz, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new FlangerBlock()); },
    kFlangerParamSync,
    kFlangerParamRate,
    true,
};

} // namespace lunarrig
