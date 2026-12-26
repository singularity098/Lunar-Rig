// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/EnhancerBlock.hpp"

#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr int kUpdate = 16; // samples between two looks at the gains and the filters

// Where the three bands meet. Their sum, the mids turned over, is an allpass: every pitch as loud as it was, the lows
// 2 / (2 pi) * (1/150 + 1/1200) = 2.4 ms late and the highs not at all.
constexpr double kLowMeetsMid = 150.0, kMidMeetsHigh = 1200.0;

constexpr float kLowContourDb = 12.0f; // each at its most
constexpr float kProcessDb = 14.0f;

// The highs' boost follows how much of them there is: all of it where they're kFewDb under the mids (a neck pickup, a
// bass), a third of it where they're kManyDb under (a pick attack, a bright chord, and the hiss while nothing plays)
constexpr float kFewDb = -30.0f, kManyDb = -8.0f, kLeast = 0.35f;
constexpr double kProcessAttackMs = 8.0, kProcessReleaseMs = 90.0;

// The exciter's curve, for a wave kHarmonicDrive high: a 2nd harmonic, half as much 3rd, some more above, less what's left
// of the wave itself in it (kFundamental). At its most the 2nd is 11 dB under what it's made from.
constexpr float kHarmonicBias = 0.5f;
constexpr float kHarmonicDrive = 1.6f;
constexpr float kFundamental = 0.5912f;
constexpr float kHarmonicsMost = 2.0f;
const float kHarmonicOffset = shaper::soft(kHarmonicBias);
float harmonicsOf(float v)
{
    const float bounded = 3.0f * shaper::soft(v / 3.0f);
    return shaper::soft(bounded + kHarmonicBias) - kHarmonicOffset - kFundamental * bounded;
}
constexpr double kExciterAttackMs = 1.0, kExciterReleaseMs = 25.0;
constexpr float kQuiet = 1.5e-4f; // -76 dBFS: under this there's only hiss, and it gets no harmonics

class EnhancerBlock : public Block {
public:
    EnhancerBlock()
    {
        for (int p = 0; p < kEnhancerParamCount; ++p)
            setParam(p, kEnhancerBlockDescriptor.params[static_cast<size_t>(p)].def);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother* s : { &fLow, &fHigh, &fHarmonics, &fTune })
            s->prepare(sampleRate / kUpdate, 0.03);
        fLevel.prepare(sampleRate);
        for (Side& side : fSides)
        {
            const double middle = std::sqrt(kLowMeetsMid * kMidMeetsHigh);
            side.bands.set(sampleRate, middle, middle / (kLowMeetsMid + kMidMeetsHigh));
            side.exciter.prepare();
            side.dc.setLowPass(sampleRate, 20.0);
        }
        fMids.prepare(sampleRate, kProcessAttackMs, kProcessReleaseMs);
        fHighs.prepare(sampleRate, kProcessAttackMs, kProcessReleaseMs);
        fExcited.prepare(sampleRate, kExciterAttackMs, kExciterReleaseMs);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kEnhancerParamLowContour: fLow.setTarget(kLowContourDb * value / 100.0f); break;
        case kEnhancerParamProcess:    fHigh.setTarget(kProcessDb * value / 100.0f); break;
        case kEnhancerParamHarmonics:  fHarmonics.setTarget(kHarmonicsMost * value / 100.0f); break;
        case kEnhancerParamTune:       fTune.setTarget(std::log2(value)); break;
        case kEnhancerParamLevel:      fLevel.setTarget(dbToGain(value)); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother* s : { &fLow, &fHigh, &fHarmonics, &fTune, &fLevel })
                s->snap(s->target());
            fCount = 0;
            update(true);
            fLowGain = fLowTo;
            fHighGain = fHighTo;
        }
        const uint32_t channels = std::min(numChannels, 2u);
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (--fCount <= 0)
            {
                fCount = kUpdate;
                update(false);
            }
            fLowGain += (fLowTo - fLowGain) * kGlide;
            fHighGain += (fHighTo - fHighGain) * kGlide;

            // both sides turned up alike, by the louder one's highs
            float mids = 0.0f, highs = 0.0f, above[2] = {}, out[2] = {}, loudest = 0.0f;
            for (uint32_t ch = 0; ch < channels; ++ch)
            {
                Side& side = fSides[ch];
                const float x = io[ch][i];
                const Svf::Out bands = side.bands.process(x);
                const float mid = side.bands.k() * bands.band;
                mids = std::max(mids, std::fabs(mid));
                highs = std::max(highs, std::fabs(side.top.process(bands.high).high));
                out[ch] = fLowGain * bands.low - mid + fHighGain * bands.high;
                above[ch] = side.tune.process(x).high;
                loudest = std::max(loudest, std::fabs(above[ch]));
            }
            fMids.process(mids);
            fHighs.process(highs);
            const float held = fExcited.process(loudest);
            const float harmonics = fHarmonics.value() * held * held / (held + kQuiet);
            const float level = fLevel.next();
            for (uint32_t ch = 0; ch < channels; ++ch)
            {
                Side& side = fSides[ch];
                // the wave at its own level's size, bent, less what of it is still the wave
                const float u = above[ch] / (held + 1e-6f) * kHarmonicDrive;
                const float made = side.exciter.process(u, harmonicsOf);
                io[ch][i] = (out[ch] + side.dc.highPass(made) * harmonics) * level;
            }
        }
    }

    void reset() override
    {
        for (Side& side : fSides)
        {
            side.bands.reset();
            side.top.reset();
            side.tune.reset();
            side.exciter.reset();
            side.dc.reset();
        }
        fMids.reset();
        fHighs.reset();
        fExcited.reset();
        fSnap = true;
    }

private:
    struct Side {
        Svf bands;
        Svf top;  // what counts as highs: above 3 kHz
        Svf tune; // what the exciter hears
        Oversampler4x exciter;
        OnePole dc;
    };

    static constexpr float kGlide = 0.02f; // the gains between two looks, a sample

    void update(bool all)
    {
        if (fLow.advance() || all)
            fLowTo = dbToGain(fLow.value());
        if (fTune.advance() || all)
            for (Side& side : fSides)
            {
                side.tune.set(fSampleRate, std::exp2(fTune.value()), M_SQRT1_2);
                side.top.set(fSampleRate, 3000.0, M_SQRT1_2);
            }
        fHarmonics.advance();
        fHigh.advance();
        // how far the highs are under the mids
        const float under = 20.0f * std::log10((fHighs.value() + 1e-6f) / (fMids.value() + 1e-6f));
        const float lacking = std::clamp((under - kManyDb) / (kFewDb - kManyDb), 0.0f, 1.0f);
        fHighTo = dbToGain(fHigh.value() * (kLeast + (1.0f - kLeast) * lacking));
    }

    double fSampleRate = 48000.0;
    Side fSides[2];
    EnvelopeFollower fMids, fHighs, fExcited;
    Smoother fLow, fHigh, fHarmonics, fTune, fLevel;
    float fLowGain = 1.0f, fLowTo = 1.0f, fHighGain = 1.0f, fHighTo = 1.0f;
    int fCount = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kEnhancerBlockDescriptor = {
    "enhancer",
    "Enhancer",
    Category::Eq,
    kEnhancerParamCount,
    {
        ParamSpec { "Low Contour", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
        ParamSpec { "Process", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Harmonics", "%", 0.0f, 100.0f, 25.0f, ParamScale::Linear },
        ParamSpec { "Tune", "Hz", 500.0f, 6000.0f, 1500.0f, ParamScale::Log },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, -1.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new EnhancerBlock()); },
    -1, -1, false,
    nullptr, 24.0f, MeterStyle::Reduction, false, false, false,
    "exciter sonic maximizer bbe aural aphex", // alsoFoundBy
};

} // namespace lunarrig
