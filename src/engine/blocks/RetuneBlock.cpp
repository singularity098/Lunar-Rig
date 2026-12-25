// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/RetuneBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/RetuneShifter.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

// Timbre (after Hypertune's; the Capo block had it until 2026-12-20, and this one another until 2026-12-24): the
// guitar's own brightness. A guitar tuned down keeps its pickups, whose highs fall off where they always did; shifted by
// resampling, that fall-off moves with the strings, and what's left is duller (down) or shriller (up), a pick's attack
// most of all. So the shifted sound goes through the pickup's response over the shifted pickup's. The two numbers are
// fitted to the owner's fret by fret recordings: a note shifted down onto the same string's real lower one.
constexpr double kPickupHz = 2000.0;
constexpr double kPickupQ = 0.7;
constexpr double kMostShift = 7.0; // semitones: a longer shift gets this one's correction (7 dB at the top)
const char* const kModes[] = { "Poly", "Classic" };

constexpr uint32_t kChunk = 32; // Timbre follows the knobs once a chunk

class RetuneBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fShifter.prepare(sampleRate);
        fTone.prepare(sampleRate / kChunk);
        update();
        fTone.snap(fTone.target());
        design();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kRetuneParamShift: fShift = std::round(value); update(); break;
        case kRetuneParamFine: fFine = value; update(); break;
        case kRetuneParamTimbre: fTimbre = std::clamp(value / 100.0f, 0.0f, 1.0f); update(); break;
        case kRetuneParamMode: fShifter.setPoly(std::lround(value) == kRetunePoly); break;
        default: break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            float* chunk[2] = { io[0] + start, numChannels > 1 ? io[1] + start : nullptr };
            fShifter.process(chunk, numChannels, n);
            if (fTone.advance())
                design();
            else if (fTone.target() == 0.0f)
                continue; // (nothing to put right: the sound stays exactly what it was)
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                for (uint32_t i = 0; i < n; ++i)
                    chunk[ch][i] = fPickup[ch].process(chunk[ch][i]);
        }
    }

    double lateness(double before) const override
    {
        return before + CapoShifter::attackDelay(fSampleRate, fShifter.ratio());
    }

    void reset() override
    {
        fShifter.reset();
        for (Biquad& filter : fPickup)
            filter.reset();
    }

private:
    void update()
    {
        const double shift = (fShift + fFine / 100.0) / 12.0;
        fShifter.setRatio(std::exp2(shift));
        fTone.setTarget(static_cast<float>(std::clamp(shift, -kMostShift / 12.0, kMostShift / 12.0)) * fTimbre);
    }

    void design()
    {
        const double w = 2.0 * M_PI * kPickupHz, moved = w * std::exp2(static_cast<double>(fTone.value()));
        for (Biquad& filter : fPickup)
            filter.setAnalog(2.0 * fSampleRate, 1.0 / (moved * moved), 1.0 / (moved * kPickupQ), 1.0,
                             1.0 / (w * w), 1.0 / (w * kPickupQ), 1.0);
    }

    RetuneShifter fShifter;
    double fSampleRate = 48000.0, fShift = 0.0, fFine = 0.0;
    float fTimbre = 1.0f;
    Smoother fTone; // octaves the pickup's response is put back by, once a chunk
    Biquad fPickup[2];
};

} // namespace

const BlockDescriptor kRetuneBlockDescriptor = {
    "retune",
    "Retune",
    Category::Pitch,
    kRetuneParamCount,
    {
        ParamSpec { "Shift", "st", -12.0f, 12.0f, 0.0f, ParamScale::Stepped }, // whole semitones
        ParamSpec { "Fine", "ct", -50.0f, 50.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Timbre", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Mode", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kModes },
    },
    [] { return std::unique_ptr<Block>(new RetuneBlock()); },
};

} // namespace lunarrig
