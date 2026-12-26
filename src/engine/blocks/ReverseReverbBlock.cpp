// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/ReverseReverbBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoCloud.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr float kReverseMinMs = 100.0f, kReverseMaxMs = 2000.0f, kReverseMaxTailMs = 1000.0f;
constexpr int kUpdate = 32; // samples between two looks at the filters

// A real reverb loses its highs first, so backwards they come in last: the sound under kDark swells over the whole Time,
// the rest climbs kSteeper times as far, and is only there towards the top
constexpr double kDark = 1200.0;
constexpr double kSteeper = 1.7;
constexpr float kBright = 1.25f; // the late part has less time to be heard in

class ReverseReverbBlock : public Block {
public:
    ReverseReverbBlock()
    {
        for (int p = 0; p < kReverseRevParamCount; ++p)
            setParam(p, kReverseReverbBlockDescriptor.params[static_cast<size_t>(p)].def);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (EchoCloud* cloud : { &fDarkCloud, &fBrightCloud })
            cloud->prepare(sampleRate, kReverseMaxMs + kReverseMaxTailMs);
        fDiffuser.prepare(sampleRate, kMostSpreadMs);
        fSmear.prepare(sampleRate, kSmearMs);
        fSmear.setMs(kSmearMs);
        for (OnePole& split : fSplit)
            split.setLowPass(sampleRate, kDark);
        for (Smoother* s : { &fTone, &fLowCut })
            s->prepare(sampleRate / kUpdate, 0.03);
        fMix.prepare(sampleRate);
        updateSwell();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kReverseRevParamTime:
            fTimeMs = value;
            updateSwell();
            break;
        case kReverseRevParamSync:
            fSync = value >= 0.5f;
            updateSwell();
            break;
        case kReverseRevParamRise:
            fRise = value;
            updateSwell();
            break;
        case kReverseRevParamTail:
            fTailMs = value;
            updateSwell();
            break;
        case kReverseRevParamTone:   fTone.setTarget(std::log2(value)); break;
        case kReverseRevParamLowCut: fLowCut.setTarget(std::log2(value)); break;
        case kReverseRevParamMix:    fMix.setTarget(value / 100.0f); break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            if (fSync)
                updateSwell();
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother* s : { &fTone, &fLowCut, &fMix })
                s->snap(s->target());
            fCount = 0;
            updateFilters();
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (--fCount <= 0)
            {
                fCount = kUpdate;
                const bool tone = fTone.advance(), low = fLowCut.advance();
                if (tone || low)
                    updateFilters();
            }
            const float in[2] = { io[0][i], numChannels > 1 ? io[1][i] : io[0][i] };
            const float darkL = fSplit[0].lowPass(in[0]), darkR = fSplit[1].lowPass(in[1]);
            Diffuser::Channels c, late;
            fDarkCloud.process(darkL, darkR, c);
            fBrightCloud.process(in[0] - darkL, in[1] - darkR, late);
            for (size_t k = 0; k < c.size(); ++k)
                c[k] += late[k] * kBright;
            fDiffuser.process(c);
            fSmear.process(c);

            float wet[2] = { (c[0] + c[1] + c[2] + c[3]) * 0.5f, (c[4] + c[5] + c[6] + c[7]) * 0.5f };
            for (int side = 0; side < 2; ++side)
                wet[side] = fHighPass.process(fLowPass.process(wet[side], fHeard[side][0]), fHeard[side][1]);

            const float mix = fMix.next();
            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix) * kLevel;
            if (numChannels == 1)
            {
                io[0][i] = in[0] * dryGain + static_cast<float>(M_SQRT1_2) * (wet[0] + wet[1]) * wetGain;
            }
            else
            {
                io[0][i] = in[0] * dryGain + wet[0] * wetGain;
                io[1][i] = in[1] * dryGain + wet[1] * wetGain;
            }
        }
    }

    void reset() override
    {
        fDarkCloud.reset();
        fBrightCloud.reset();
        fDiffuser.reset();
        fSmear.reset();
        for (OnePole& split : fSplit)
            split.reset();
        for (auto& side : fHeard)
            for (Biquad::History& h : side)
                h = {};
        fSnap = true;
    }

private:
    static constexpr float kLevel = 1.6f;
    static constexpr double kMostSpreadMs = 40.0;
    static constexpr double kSmearMs = 11.0; // every echo of the spreading spread once more: over a second or two the cloud alone is grainy

    void updateSwell()
    {
        const ParamSpec& time = kReverseReverbBlockDescriptor.params[kReverseRevParamTime];
        const double top = echoMs(time, fTimeMs, fSync, fBpm, kReverseMaxMs);
        // each echo is spread into a little burst, as long as leaves no gaps between two; its middle comes half of it
        // later, and the swell ends that much sooner
        const double spread = std::clamp(top / 20.0 + 10.0, 14.0, kMostSpreadMs);
        fDiffuser.setMs(spread);
        const double rising = std::max(20.0, top - 0.5 * (spread + kSmearMs));
        const double length = rising + fTailMs, at = rising / length;
        const auto swell = [at](double climbDb) {
            return [at, climbDb](double place) {
                if (place <= at)
                    return std::pow(10.0, climbDb / 20.0 * (place / at - 1.0));
                const double closing = 1.0 - (place - at) / (1.0 - at);
                return closing * closing;
            };
        };
        fDarkCloud.set(length, swell(fRise));
        fBrightCloud.set(length, swell(fRise * kSteeper));
    }

    void updateFilters()
    {
        fLowPass.setLowPassMatched(fSampleRate, std::min(std::exp2(static_cast<double>(fTone.value())), 0.45 * fSampleRate), 0.6);
        fHighPass.setHighPass(fSampleRate, std::exp2(static_cast<double>(fLowCut.value())));
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 500.0f, fRise = 30.0f, fTailMs = 60.0f;
    bool fSync = false;
    EchoCloud fDarkCloud, fBrightCloud;
    Diffuser fDiffuser, fSmear;
    OnePole fSplit[2];
    Biquad fLowPass, fHighPass;
    Biquad::History fHeard[2][2];
    Smoother fTone, fLowCut, fMix;
    int fCount = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kReverseReverbBlockDescriptor = {
    "reversereverb",
    "Reverse Reverb",
    Category::Reverb,
    kReverseRevParamCount,
    {
        ParamSpec { "Time", "ms", kReverseMinMs, kReverseMaxMs, 500.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Rise", "dB", 6.0f, 60.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Tail", "ms", 10.0f, kReverseMaxTailMs, 60.0f, ParamScale::Log },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 7000.0f, ParamScale::Log },
        ParamSpec { "Low Cut", "Hz", 20.0f, 800.0f, 120.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 16.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ReverseReverbBlock()); },
    kReverseRevParamSync, kReverseRevParamTime, false,
    nullptr, 24.0f, MeterStyle::Reduction, false, false, false,
    "shoegaze swell backwards", // alsoFoundBy
};

} // namespace lunarrig
