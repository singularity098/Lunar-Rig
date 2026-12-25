// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/BitcrusherBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

// How many times the host's rate the steps are drawn at
constexpr int kOversampling = 4;

// The slowly fading peak the bits are spread over never gets under this (-46 dBFS), so what's left when nobody plays
// isn't blown up into steps of its own
constexpr float kQuietest = 0.005f;

class BitcrusherBlock : public Block {
public:
    BitcrusherBlock() { fMix.snap(1.0f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        for (Oversampler4x& os : fOversampler)
            os.prepare();
        // 6 dB in 4 s
        fPeakRelease = static_cast<float>(std::exp2(-1.0 / (4.0 * sampleRate)));
        updateTone();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kCrushParamBits:
            fSteps = std::exp2(std::clamp(value, 1.0f, 16.0f) - 1.0f);
            break;
        case kCrushParamRate:
            fRate = value;
            break;
        case kCrushParamTone:
            fTone = value;
            updateTone();
            break;
        case kCrushParamMix:
            fMix.setTarget(value / 100.0f);
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
        }
        // all the way up, it only takes bits away
        const double rate = fRate > 47900.0f ? 1.0 : std::min(1.0, fRate / (kOversampling * fSampleRate));
        for (uint32_t i = 0; i < frames; ++i)
        {
            // the bits cover what you play, whatever the input's level: the loudest peaks lately
            float loudest = std::fabs(io[0][i]);
            if (numChannels > 1)
                loudest = std::max(loudest, std::fabs(io[1][i]));
            fPeak = std::max({ loudest, fPeak * fPeakRelease, kQuietest });
            const float perVolt = fSteps / fPeak, step = fPeak / fSteps;

            const float mix = fMix.next();
            const double phase = fPhase;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                Crusher& c = fCrusher[ch];
                fPhase = phase;
                io[ch][i] = fOversampler[ch].process(io[ch][i], [&](float x) {
                    // sample and hold at the reduced rate. The samples are taken when they're due, between ours, and
                    // each step is drawn there too (PolyBLEP): what folds back is the crusher's own aliasing, not the
                    // host's sample rate on top of it.
                    float out = c.drawn;
                    fPhase += rate;
                    float next = c.held;
                    if (fPhase >= 1.0)
                    {
                        fPhase -= 1.0;
                        const float ago = static_cast<float>(fPhase / rate); // 0..1 of our samples
                        const float due = x + (c.last - x) * ago;
                        const float taken = std::round(due * perVolt) * step;
                        const float jump = taken - c.held;
                        c.held = next = taken;
                        out += 0.5f * jump * ago * ago;
                        next -= 0.5f * jump * (1.0f - ago) * (1.0f - ago);
                    }
                    c.last = x;
                    c.drawn = next;
                    const float wet = fToneOn ? fToneFilter[ch].process(out) : out;
                    return x + (wet - x) * mix;
                });
            }
        }
    }

    void reset() override
    {
        fPhase = 1.0;
        fPeak = kQuietest;
        for (int ch = 0; ch < 2; ++ch)
        {
            fCrusher[ch] = {};
            fOversampler[ch].reset();
            fToneFilter[ch].reset();
        }
        fSnap = true;
    }

private:
    struct Crusher {
        float held = 0.0f;  // the sample it's holding
        float drawn = 0.0f; // the last output, a sample late so a step can be drawn round where it falls
        float last = 0.0f;  // the input before
    };

    void updateTone()
    {
        fToneOn = fTone < 19900.0f;
        for (Biquad& filter : fToneFilter)
            filter.setLowPass(kOversampling * fSampleRate, fTone);
    }

    double fSampleRate = 48000.0;
    float fSteps = 128.0f;
    float fRate = 12000.0f;
    float fTone = 8000.0f;
    bool fToneOn = true;
    double fPhase = 1.0;
    float fPeak = kQuietest, fPeakRelease = 1.0f;
    Crusher fCrusher[2];
    Oversampler4x fOversampler[2];
    Biquad fToneFilter[2];
    Smoother fMix;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kBitcrusherBlockDescriptor = {
    "bitcrusher",
    "Bitcrusher",
    Category::Distortion,
    kCrushParamCount,
    {
        ParamSpec { "Bits", "", 1.0f, 16.0f, 8.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 500.0f, 48000.0f, 12000.0f, ParamScale::Log },
        ParamSpec { "Tone", "Hz", 500.0f, 20000.0f, 8000.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BitcrusherBlock()); },
};

} // namespace lunarrig
