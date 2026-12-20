// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/HumEliminatorBlock.hpp"

#include "engine/dsp/BurstSuppressor.hpp"
#include "engine/dsp/HumCanceller.hpp"
#include "engine/dsp/ToneCanceller.hpp"

#include <algorithm>

namespace xythos {

namespace {

constexpr const char* kMainsNames[] = { "60 Hz", "50 Hz" };

class HumEliminatorBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        for (Channel& channel : fChannels)
        {
            channel.hum.prepare(sampleRate);
            channel.tones.prepare(sampleRate);
            channel.bursts.prepare(sampleRate);
            apply(channel);
        }
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kHumParamAmount:
            fAmount = std::clamp(value / 100.0f, 0.0f, 1.0f);
            break;
        case kHumParamAdapt:
            fAdapt = value;
            break;
        case kHumParamMains:
            fMains = value >= 0.5f ? 50.0 : 60.0;
            break;
        case kHumParamBursts:
            fBursts = std::clamp(value / 100.0f, 0.0f, 1.0f);
            break;
        default:
            return;
        }
        for (Channel& channel : fChannels)
            apply(channel);
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        // each channel has its own hum (a stereo block before this one may have changed it)
        for (uint32_t ch = 0; ch < numChannels && ch < 2; ++ch)
        {
            Channel& c = fChannels[ch];
            float* x = io[ch];
            for (uint32_t i = 0; i < frames; ++i)
            {
                // the whines first, so the hum's template never learns them (it would follow a whine near a harmonic
                // as it slowly turned, and add it back under a note); they learn from what's left of both
                const float quiet = c.hum.learning();
                const float y = c.hum.process(x[i] - c.tones.estimate());
                c.tones.update(y, quiet);
                x[i] = c.bursts.process(y, c.hum.phase(), c.hum.period(), quiet);
            }
        }
    }

    void reset() override
    {
        for (Channel& channel : fChannels)
        {
            channel.hum.reset();
            channel.tones.reset();
            channel.bursts.reset();
        }
    }

private:
    struct Channel {
        HumCanceller hum;
        ToneCanceller tones;
        BurstSuppressor bursts;
    };

    void apply(Channel& channel) const
    {
        channel.hum.setMains(fMains);
        channel.hum.setLearnTime(fAdapt);
        channel.hum.setAmount(fAmount);
        channel.tones.setMains(fMains);
        channel.tones.setAmount(fAmount);
        channel.bursts.setAmount(fBursts);
    }

    Channel fChannels[2];
    float fAmount = 1.0f;
    float fBursts = 1.0f;
    double fAdapt = 0.5;
    double fMains = 60.0;
};

} // namespace

const BlockDescriptor kHumEliminatorBlockDescriptor = {
    "humeliminator",
    "Hum Eliminator",
    Category::Dynamics,
    kHumParamCount,
    {
        ParamSpec { "Amount", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Adapt", "s", 0.1f, 3.0f, 0.5f, ParamScale::Log },
        ParamSpec { "Mains", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kMainsNames },
        ParamSpec { "Bursts", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new HumEliminatorBlock()); },
};

} // namespace xythos
