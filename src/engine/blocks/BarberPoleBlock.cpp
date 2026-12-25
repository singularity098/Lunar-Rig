// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/BarberPoleBlock.hpp"

#include "engine/TempoSync.hpp"
#include "engine/dsp/ModVoices.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kDirectionNames[] = { "Up", "Down" };
constexpr const char* kStageNames[] = { "4 Stage", "6 Stage", "8 Stage" };
constexpr int kStageCounts[] = { 4, 6, 8 };
constexpr int kMaxExtraStages = 4;

// A phase difference network: two chains of four first-order allpasses whose outputs stay 90 degrees apart (within
// 1.7) from 24 Hz to over 12 kHz, and turn by about as much for every octave. These are the frequencies where each
// allpass turns the phase by 90 degrees (before the bilinear transform; found numerically, minimax).
constexpr int kNetworkStages = 4;
constexpr double kNetworkI[kNetworkStages] = { 12.497, 143.392, 1049.377, 8025.728 };
constexpr double kNetworkQ[kNetworkStages] = { 50.837, 388.802, 2845.352, 32647.426 };
// The stages past four, before the network: they add their notches evenly over the same range
constexpr double kExtraHz[kMaxExtraStages] = { 330.0, 1700.0, 80.0, 7000.0 };

// The feedback's band: the network's two sides aren't 90 degrees apart outside it, and the loop's gain would be over 1
constexpr double kFeedbackLowHz = 50.0;
constexpr double kFeedbackHighHz = 6000.0;

constexpr double kSlipSeconds = 0.02; // how fast it slides to where the song is, when that jumps

class BarberPoleBlock : public Block {
public:
    BarberPoleBlock()
    {
        fFeedback.snap(0.4f);
        fMix.snap(0.5f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fFeedback.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fNotches.prepare(sampleRate, NotchMix::Effect::Phaser);
        fStages.prepare(sampleRate);
        for (int s = 0; s < kNetworkStages; ++s)
        {
            fCoefI[s] = coefficient(kNetworkI[s]);
            fCoefQ[s] = coefficient(kNetworkQ[s]);
        }
        for (int s = 0; s < kMaxExtraStages; ++s)
            fCoefExtra[s] = coefficient(std::min(kExtraHz[s], 0.4 * sampleRate));
        fSlipCoef = std::exp(-1.0 / (kSlipSeconds * sampleRate));
        updateRate();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kBarberParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kBarberParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kBarberParamDirection:
            fDown = value >= 0.5f;
            updateRate();
            break;
        case kBarberParamStages:    fStages.set(kStageCounts[std::clamp(static_cast<int>(value), 0, 2)]); break;
        case kBarberParamFeedback:  fFeedback.setTarget(std::clamp(value, 0.0f, 80.0f) / 100.0f); break;
        case kBarberParamWidth:     fWidth = value / 100.0f; break;
        case kBarberParamMix:       fMix.setTarget(value / 100.0f); break;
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
        if (!fSync)
            return;
        const ParamSpec& spec = kBarberPoleBlockDescriptor.params[kBarberParamRate];
        const double at = songPhase(beats, rateNoteBeats(rateNoteIndex(spec.toNormalized(fRateHz))));
        double delta = (fDown ? -at : at) - fTurn;
        delta -= std::round(delta);
        if (std::fabs(delta) > 0.001)
        {
            // the notches slide there instead of jumping
            fTurn += delta;
            fSlip -= delta;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fFeedback.snap(fFeedback.target());
            fMix.snap(fMix.target());
            fStages.snap();
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float fade = fStages.next();
            const int extra = fStages.now() - kNetworkStages;
            fTurn += fStep;
            fTurn -= std::floor(fTurn);
            fSlip *= fSlipCoef;
            const float feedback = fFeedback.next();
            fNotches.set(fMix.next(), feedback);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                Side& side = fSides[ch];
                const float x = io[ch][i];
                float y = x + limitResonance(feedback * side.last);
                for (int s = 0; s < extra; ++s)
                    y = allpass(fCoefExtra[s], side.extra[s], y);
                float inPhase = y, quadrature = y;
                for (int s = 0; s < kNetworkStages; ++s)
                {
                    inPhase = allpass(fCoefI[s], side.i[s], inPhase);
                    quadrature = allpass(fCoefQ[s], side.q[s], quadrature);
                }
                // turning the two against each other turns the phase of everything by the same angle
                const auto angle = static_cast<float>(2.0 * M_PI * (fTurn + fSlip + (ch == 1 ? 0.5 * fWidth : 0.0)));
                y = std::cos(angle) * inPhase + std::sin(angle) * quadrature;
                side.last = side.high.highPass(side.low.lowPass(y));
                io[ch][i] = fNotches.process(static_cast<int>(ch), x, y, fade);
            }
        }
    }

    void reset() override
    {
        for (Side& side : fSides)
        {
            side = Side {};
            side.low.setLowPass(fSampleRate, kFeedbackHighHz);
            side.high.setLowPass(fSampleRate, kFeedbackLowHz);
        }
        fNotches.reset();
        fTurn = fSlip = 0.0;
        fSnap = true;
    }

private:
    struct Side {
        float extra[kMaxExtraStages] {};
        float i[kNetworkStages] {};
        float q[kNetworkStages] {};
        float last = 0.0f;
        OnePole low, high;
    };

    float coefficient(double hz) const
    {
        const double t = M_PI * hz / fSampleRate;
        return static_cast<float>((t - 1.0) / (t + 1.0));
    }

    static float allpass(float a, float& z, float x)
    {
        const float y = a * x + z;
        z = x - a * y;
        return y;
    }

    void updateRate()
    {
        const ParamSpec& spec = kBarberPoleBlockDescriptor.params[kBarberParamRate];
        const double hz = fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : fRateHz;
        fStep = (fDown ? -hz : hz) / fSampleRate;
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fRateHz = 0.2f;
    bool fSync = false;
    bool fDown = false;
    FadedSwitch<int> fStages { 6 };
    float fWidth = 0.5f;
    double fTurn = 0.0, fStep = 0.0; // how far the phase is turned, in cycles
    double fSlip = 0.0, fSlipCoef = 0.0;
    float fCoefI[kNetworkStages] {}, fCoefQ[kNetworkStages] {}, fCoefExtra[kMaxExtraStages] {};
    NotchMix fNotches;
    Side fSides[2];
    Smoother fFeedback, fMix;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kBarberPoleBlockDescriptor = {
    "barberpole",
    "Barber Pole",
    Category::Modulation,
    kBarberParamCount,
    {
        ParamSpec { "Rate", "Hz", 0.02f, 2.0f, 0.2f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Direction", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kDirectionNames },
        ParamSpec { "Stages", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kStageNames },
        ParamSpec { "Feedback", "%", 0.0f, 80.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BarberPoleBlock()); },
    kBarberParamSync,
    kBarberParamRate,
    true,
};

} // namespace lunarrig
