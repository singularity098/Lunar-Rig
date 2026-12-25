// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/PhaserBlock.hpp"

#include "engine/TempoSync.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/ModVoices.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kTypeNames[] = { "4 Stage", "6 Stage", "8 Stage", "12 Stage", "Vibe" };
constexpr int kStageCounts[] = { 4, 6, 8, 12, 4 };
constexpr float kDepthOctaves = 2.5f; // each way at 100%
// Vibe: a Uni-Vibe's four stages have capacitors of 15, 220, 0.47 and 4.7 nF, so their frequencies lie more than eight
// octaves apart: these ratios around the sweep's. Its photocells sweep lower than a phaser's transistors, which
// kVibeScale stands for: at Center 700 the sweep is a Uni-Vibe's.
constexpr double kVibeRatios[] = { 0.616, 0.042, 19.7, 1.97 };
constexpr double kVibeScale = 0.6;
// Its lamp and photocells brighten sooner than they darken
constexpr double kLampOnMs = 10.0;
constexpr double kLampOffMs = 40.0;

class PhaserBlock : public Block {
public:
    PhaserBlock()
    {
        fDepth.snap(0.7f);
        fCenter.snap(700.0f);
        fFeedback.snap(0.3f);
        fMix.snap(0.5f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fLfo.prepare(sampleRate);
        fDepth.prepare(sampleRate, 0.05);
        fCenter.prepare(sampleRate, 0.05);
        fFeedback.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fType.prepare(sampleRate);
        for (PhaserChain& chain : fChains)
            chain.prepare(sampleRate);
        fNotches.prepare(sampleRate, NotchMix::Effect::Phaser);
        fLampOn = EnvelopeFollower::coef(sampleRate, kLampOnMs);
        fLampOff = EnvelopeFollower::coef(sampleRate, kLampOffMs);
        updateRate();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPhaserParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kPhaserParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kPhaserParamDepth:
            fDepth.setTarget(value / 100.0f);
            break;
        case kPhaserParamCenter:
            fCenter.setTarget(value);
            break;
        case kPhaserParamFeedback:
            fFeedbackKnob = std::clamp(value, -90.0f, 90.0f) / 100.0f;
            break;
        case kPhaserParamMix:
            fMix.setTarget(value / 100.0f);
            break;
        case kPhaserParamType:
            fType.set(static_cast<PhaserType>(std::clamp(static_cast<int>(value), 0, 4)));
            break;
        case kPhaserParamWidth:
            fWidth = value / 100.0f;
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
            const ParamSpec& spec = kPhaserBlockDescriptor.params[kPhaserParamRate];
            fLfo.syncTo(songPhase(beats, rateNoteBeats(rateNoteIndex(spec.toNormalized(fRateHz)))) + 0.75);
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fDepth.snap(fDepth.target());
            fCenter.snap(fCenter.target());
            fMix.snap(fMix.target());
            fType.snap();
            fFeedback.snap(fType.now() == PhaserType::Vibe ? 0.0f : fFeedbackKnob);
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            const float fade = fType.next();
            const bool vibe = fType.now() == PhaserType::Vibe;
            const int stages = kStageCounts[static_cast<int>(fType.now())];
            const double phase = fLfo.advance();
            const float depth = fDepth.next() * kDepthOctaves;
            const float center = fCenter.next();
            fFeedback.setTarget(vibe ? 0.0f : fFeedbackKnob); // a Uni-Vibe has none
            const float feedback = fFeedback.next();
            fNotches.set(fMix.next(), feedback);

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const double p = phase + (ch == 1 ? 0.5 * fWidth : 0.0);
                float a[PhaserChain::kMaxStages];
                if (vibe)
                {
                    // the lamp's glow: it lingers dark and flashes bright (a squared sine), and lags behind
                    const float s = 0.5f + 0.5f * Lfo::shape(LfoShape::Sine, p);
                    const float glow = s * s;
                    fLamp[ch] = glow + (fLamp[ch] - glow) * (glow > fLamp[ch] ? fLampOn : fLampOff);
                    const double freq = kVibeScale * center * std::exp2(depth * (2.0f * fLamp[ch] - 1.0f));
                    for (int s4 = 0; s4 < stages; ++s4)
                        a[s4] = fChains[ch].coefficient(freq * kVibeRatios[s4]);
                }
                else
                {
                    const float lfo = Lfo::shape(LfoShape::Triangle, p);
                    std::fill(a, a + stages, fChains[ch].coefficient(center * std::exp2(depth * lfo)));
                }
                const float x = io[ch][i];
                io[ch][i] = fNotches.process(static_cast<int>(ch), x, fChains[ch].process(x, a, stages, feedback), fade);
            }
        }
    }

    void reset() override
    {
        for (PhaserChain& chain : fChains)
            chain.reset();
        fNotches.reset();
        fLamp[0] = fLamp[1] = 0.0f;
        fLfo.reset(0.75);
        fSnap = true;
    }

private:
    void updateRate()
    {
        const ParamSpec& spec = kPhaserBlockDescriptor.params[kPhaserParamRate];
        fLfo.setRate(fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : fRateHz);
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fRateHz = 0.5f;
    bool fSync = false;
    FadedSwitch<PhaserType> fType { PhaserType::Stages4 };
    float fFeedbackKnob = 0.3f;
    float fWidth = 0.5f;
    Lfo fLfo;
    Smoother fDepth, fCenter, fFeedback, fMix;
    PhaserChain fChains[2];
    NotchMix fNotches;
    float fLampOn = 0.0f, fLampOff = 0.0f;
    float fLamp[2] {}; // Vibe: how bright each side's lamp looks to its photocells, 0..1
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kPhaserBlockDescriptor = {
    "phaser",
    "Phaser",
    Category::Modulation,
    kPhaserParamCount,
    {
        ParamSpec { "Rate", "Hz", 0.02f, 10.0f, 0.5f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Center", "Hz", 100.0f, 4000.0f, 700.0f, ParamScale::Log },
        ParamSpec { "Feedback", "%", -90.0f, 90.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new PhaserBlock()); },
    kPhaserParamSync,
    kPhaserParamRate,
    true,
};

} // namespace lunarrig
