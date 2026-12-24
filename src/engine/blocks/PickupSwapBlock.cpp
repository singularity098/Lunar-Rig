// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/PickupSwapBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr uint32_t kUpdateInterval = 32; // samples between filter redesigns while a control moves
constexpr float kBiteOctaves = 0.5f;     // Bite at ±100%
constexpr float kGlassOctaves = 0.75f;   // Glass at ±100%: the Q 1.7 times or 0.6 of it
constexpr double kBodyFreq = 250.0;
constexpr double kBodyQ = 0.7;

const char* const kPickupChoices[] = { "Bridge", "Neck" };

class PickupSwapBlock : public Block {
public:
    PickupSwapBlock()
    {
        fOutput.snap(dbToGain(-6.0f));
        retarget();
        snapAll();
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother* s : controls())
            s->prepare(sampleRate / kUpdateInterval, 0.03);
        fOutput.prepare(sampleRate);
        fSnap = true;
        updateFilters();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPickupSwapParamPickup: fPickup = std::clamp(static_cast<int>(value), 0, 1); break;
        case kPickupSwapParamAmount: fAmount = std::clamp(value / 100.0f, 0.0f, 1.0f); break;
        case kPickupSwapParamBite:   fBite = std::clamp(value / 100.0f, -1.0f, 1.0f); break;
        case kPickupSwapParamGlass:  fGlass = std::clamp(value / 100.0f, -1.0f, 1.0f); break;
        case kPickupSwapParamBody:   fBody.setTarget(value); return;
        case kPickupSwapParamOutput: fOutput.setTarget(dbToGain(value)); return;
        default: return;
        }
        retarget();
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            snapAll();
            updateFilters();
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fCounter >= kUpdateInterval)
            {
                fCounter = 0;
                bool moving = false;
                for (Smoother* s : controls())
                    moving |= s->advance();
                if (moving)
                    updateFilters();
            }
            const float gain = fOutput.next();
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float x = fLows[ch].process(fSwap[ch].process(io[ch][i]));
                if (fBodyOn)
                    x = fBodyFilter[ch].process(x);
                io[ch][i] = x * gain;
            }
        }
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fSwap[ch].reset();
            fLows[ch].reset();
            fBodyFilter[ch].reset();
        }
    }

private:
    std::array<Smoother*, 9> controls()
    {
        return { &fHumFreq, &fHumQ, &fSingleFreq, &fSingleQ, &fMids, &fLow, &fLowFreq, &fLowQ, &fBody };
    }

    void snapAll()
    {
        for (Smoother* s : controls())
            s->snap(s->target());
        fOutput.snap(fOutput.target());
    }

    // The resonances as log2 values, so a sweep moves evenly in octaves. Amount slides the single coil's from the
    // humbucker's (where the filter is flat) to its own, and the levels from nothing.
    void retarget()
    {
        const PickupPair& pair = kPickupPairs[fPickup];
        const float humF = std::log2(pair.humFreq), humQ = std::log2(pair.humQ);
        const float singleF = std::log2(pair.singleFreq) + fBite * kBiteOctaves;
        const float singleQ = std::log2(pair.singleQ) + fGlass * kGlassOctaves;
        fHumFreq.setTarget(humF);
        fHumQ.setTarget(humQ);
        fSingleFreq.setTarget(humF + (singleF - humF) * fAmount);
        fSingleQ.setTarget(humQ + (singleQ - humQ) * fAmount);
        fMids.setTarget(pair.mids * fAmount);
        fLow.setTarget(pair.lows * fAmount);
        fLowFreq.setTarget(std::log2(pair.lowFreq));
        fLowQ.setTarget(std::log2(pair.lowQ));
    }

    void updateFilters()
    {
        // (s²/wh² + s/(wh Qh) + 1) / (s²/ws² + s/(ws Qs) + 1): flat at DC, the humbucker's resonance divided out
        // and the single coil's put in. Each frequency is prewarped on its own, so both land where they should.
        const double c = 2.0 * fSampleRate;
        const double limit = 0.42 * fSampleRate;
        auto warp = [&](float log2Freq) {
            const double f = std::min(std::exp2(static_cast<double>(log2Freq)), limit);
            return c * std::tan(M_PI * f / fSampleRate);
        };
        const double wh = warp(fHumFreq.value()), ws = warp(fSingleFreq.value());
        const double qh = std::exp2(static_cast<double>(fHumQ.value()));
        const double qs = std::exp2(static_cast<double>(fSingleQ.value()));
        for (Biquad& f : fSwap)
            f.setAnalog(c, 1.0 / (wh * wh), 1.0 / (wh * qh), 1.0, 1.0 / (ws * ws), 1.0 / (ws * qs), 1.0);

        // a low shelf over the mids' level: g A (s² + s sqrt(A)/Q + A) / (A s² + s sqrt(A)/Q + 1), s against its middle
        const double wl = warp(fLowFreq.value());
        const double a = std::pow(10.0, static_cast<double>(fLow.value()) / 40.0);
        const double g = std::pow(10.0, static_cast<double>(fMids.value()) / 20.0);
        const double damp = std::sqrt(a) / (std::exp2(static_cast<double>(fLowQ.value())) * wl);
        for (Biquad& f : fLows)
            f.setAnalog(c, g * a / (wl * wl), g * a * damp, g * a * a, a / (wl * wl), damp, 1.0);

        fBodyOn = std::fabs(fBody.value()) > 0.01f;
        for (Biquad& f : fBodyFilter)
            f.setPeak(fSampleRate, kBodyFreq, fBody.value(), kBodyQ);
    }

    double fSampleRate = 48000.0;
    int fPickup = 0;
    float fAmount = 1.0f, fBite = 0.0f, fGlass = 0.0f;
    Smoother fHumFreq, fHumQ, fSingleFreq, fSingleQ, fMids, fLow, fLowFreq, fLowQ, fBody, fOutput;
    Biquad fSwap[2], fLows[2], fBodyFilter[2];
    bool fBodyOn = false;
    uint32_t fCounter = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kPickupSwapBlockDescriptor = {
    "singlecoil",
    "Single Coil",
    Category::Eq,
    kPickupSwapParamCount,
    {
        ParamSpec { "Pickup", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kPickupChoices },
        ParamSpec { "Amount", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Bite", "%", -100.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Glass", "%", -100.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Body", "dB", -6.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Output", "dB", -18.0f, 6.0f, -6.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new PickupSwapBlock()); },
};

} // namespace lunarrig
