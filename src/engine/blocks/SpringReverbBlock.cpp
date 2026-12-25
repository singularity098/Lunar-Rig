// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/SpringReverbBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lunarrig {

namespace {

// One spring of a reverb tank, after Välimäki, Parker and Abel's parametric model (2010), extended.
//
// A wave crosses a spring the slower the closer its frequency is to a limit (some kHz: the transition frequency), and above it
// hardly at all: a click arrives as a chirp that starts low and curls up towards that limit, and every trip back and
// forth stretches it further. That's the "drip". It's made with a long chain of allpass filters whose delay grows
// towards the limit, in a loop with the time the trip takes.
//
// - The first arrival comes after one crossing, the echoes after every two (there and back): as in a tank, where the
//   pickup sits at the far end.
// - The chain has 100 stages and any limit (a stage's delay isn't a whole number of samples: an allpass makes up the
//   fraction, tuned so the limit lands exactly).
// - Each stage takes the one before's last output, so all can be worked out at once; that costs one sample per stage,
//   which come off the crossing time.
// - A spring in a tank is two, hooked end to end, wound opposite ways: part of the wave turns round at the hook. Two
//   allpasses in the loop scatter the echoes likewise, so the first few chirps stay apart and the tail turns into a wash.
class Spring {
public:
    static constexpr int kStages = 104;

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        // the most a stage delays: half a period of the lowest limit
        int rows = 4;
        while (rows < sampleRate / (2.0 * kLowestLimitHz) + 4.0)
            rows *= 2;
        fRows = rows;
        fHistory.assign(static_cast<size_t>(rows) * kStages, 0.0f);
        fLine.prepare(static_cast<size_t>(std::ceil(0.12 * sampleRate)) + 8);
        for (int k = 0; k < 2; ++k)
        {
            fScatterLength[k] = static_cast<size_t>(kScatterMs[k] / 1000.0 * sampleRate);
            fScatter[k].prepare(fScatterLength[k] + 2);
        }
        reset();
    }

    void reset()
    {
        std::fill(fHistory.begin(), fHistory.end(), 0.0f);
        fFraction.fill(0.0f);
        fOut.fill(0.0f);
        fRow = 0;
        fLine.reset();
        for (DelayLine& line : fScatter)
            line.reset();
        fDamping.reset();
        fBack = 0.0f;
    }

    // RT. The limit, how strongly the chirps curl (the stages' coefficient), one crossing's time, the decay, and the
    // tone (a low-pass in the loop: the highs die sooner)
    void set(double limitHz, double curl, double crossingMs, double decaySeconds, double toneHz)
    {
        // each stage delays by half a period of the limit: whole samples, and the rest by a first-order allpass that
        // has just the phase needed there
        const double w = 2.0 * M_PI * limitHz / fSampleRate;
        const double samples = M_PI / w;
        const int whole = std::clamp(static_cast<int>(samples - 0.5), 1, fRows - 2);
        const double lag = M_PI - whole * w;
        fWhole = whole;
        fShare = static_cast<float>(-std::sin(0.5 * (lag - w)) / std::sin(0.5 * (lag + w)));
        fCurl = static_cast<float>(curl);
        // the chain's own delay in the lows, where the trip's time is meant
        const double chain = kStages * (samples * (1.0 - curl) / (1.0 + curl) + 1.0);
        const double crossing = crossingMs / 1000.0 * fSampleRate;
        fThere = std::max(2.0f, static_cast<float>(crossing - chain));
        const double scatter = static_cast<double>(fScatterLength[0] + fScatterLength[1]);
        fRound = std::max(fThere + 1.0f, static_cast<float>(2.0 * crossing - chain - scatter));
        fFeedback = -static_cast<float>(std::pow(10.0, -3.0 * 2.0 * crossing / (decaySeconds * fSampleRate)));
        fDamping.setLowPass(fSampleRate, toneHz);
    }

    float process(float x)
    {
        x += fBack;
        const float* const row0 = &fHistory[static_cast<size_t>((fRow - fWhole + fRows) & (fRows - 1)) * kStages];
        const float* const row1 = &fHistory[static_cast<size_t>((fRow - fWhole - 1 + fRows) & (fRows - 1)) * kStages];
        float* const now = &fHistory[static_cast<size_t>(fRow) * kStages];
        alignas(32) float in[kStages];
        in[0] = x;
        for (int s = 1; s < kStages; ++s)
            in[s] = fOut[static_cast<size_t>(s - 1)];
        const float share = fShare, curl = fCurl;
        float* const fraction = fFraction.data();
        float* const out = fOut.data();
        for (int s = 0; s < kStages; ++s)
        {
            const float delayed = share * (row0[s] - fraction[s]) + row1[s];
            fraction[s] = delayed;
            const float w = in[s] - curl * delayed;
            now[s] = w;
            out[s] = curl * w + delayed;
        }
        fRow = (fRow + 1) & (fRows - 1);

        fLine.write(fOut[kStages - 1]);
        // the way back
        float back = fDamping.lowPass(fLine.readFractional(fRound));
        for (int k = 0; k < 2; ++k)
        {
            const float d = fScatter[k].read(fScatterLength[k]);
            const float v = back + kScatter * d;
            fScatter[k].write(v);
            back = d - kScatter * v;
        }
        fBack = fFeedback * back;
        return fLine.readFractional(fThere);
    }

    static constexpr double kLowestLimitHz = 2000.0;

private:
    static constexpr double kScatterMs[2] = { 7.3, 11.9 };
    static constexpr float kScatter = 0.2f;

    double fSampleRate = 48000.0;
    int fRows = 16, fRow = 0, fWhole = 5;
    float fShare = 0.0f, fCurl = 0.6f;
    float fThere = 1000.0f, fRound = 2000.0f;
    float fFeedback = 0.5f, fBack = 0.0f;
    std::vector<float> fHistory; // [row][stage]: each stage's memory, a row per sample
    alignas(32) std::array<float, kStages> fFraction {}, fOut {};
    DelayLine fLine;
    DelayLine fScatter[2];
    size_t fScatterLength[2] { 1, 1 };
    OnePole fDamping;
};

constexpr int kSprings = 3;
// Accutronics' tanks have springs of 33, 37 and 41 ms, so their echoes fall between each other's
constexpr double kCrossingMs[kSprings] = { 33.0, 41.0, 37.0 };
constexpr double kLimitSpread[kSprings] = { 1.0, 0.92, 1.07 };

class SpringReverbBlock : public Block {
public:
    SpringReverbBlock()
    {
        fMix.snap(0.3f);
        fDwell.snap(0.5f);
        fWidth.snap(0.6f);
        fDecayNow.snap(2.5f);
        fToneNow.snap(5000.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Spring& spring : fSprings)
            spring.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fDwell.prepare(sampleRate);
        fWidth.prepare(sampleRate);
        fTensionNow.prepare(kUpdatesPerSecond, 0.06);
        fDripNow.prepare(kUpdatesPerSecond, 0.06);
        fDecayNow.prepare(kUpdatesPerSecond, 0.06);
        fToneNow.prepare(kUpdatesPerSecond, 0.06);
        fUpdateEvery = std::max(1, static_cast<int>(sampleRate / kUpdatesPerSecond));
        fInputHighPass.setHighPass(sampleRate, 110.0);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSpringParamDecay:   fDecayNow.setTarget(value); break;
        case kSpringParamTension: fTensionNow.setTarget(value / 100.0f); break;
        case kSpringParamDrip:    fDripNow.setTarget(value / 100.0f); break;
        case kSpringParamTone:    fToneNow.setTarget(value); break;
        case kSpringParamDwell:   fDwell.setTarget(value / 100.0f); break;
        case kSpringParamMix:     fMix.setTarget(value / 100.0f); break;
        case kSpringParamWidth:   fWidth.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fDwell.snap(fDwell.target());
            fWidth.snap(fWidth.target());
            fTensionNow.snap(fTensionNow.target());
            fDripNow.snap(fDripNow.target());
            fDecayNow.snap(fDecayNow.target());
            fToneNow.snap(fToneNow.target());
            update();
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            // The springs glide to where the knobs are, or they'd jump
            if (--fUntilUpdate <= 0)
            {
                fUntilUpdate = fUpdateEvery;
                bool moved = false;
                for (Smoother* knob : { &fTensionNow, &fDripNow, &fDecayNow, &fToneNow })
                    moved |= knob->advance();
                if (moved)
                    update();
            }

            const float inL = io[0][i];
            const float inR = numChannels > 1 ? io[1][i] : inL;
            const float mix = fMix.next();
            const float dwell = fDwell.next();

            // the driver: mono into all springs, overdriven by Dwell; nothing above the springs' limit gets across
            const float driveGain = 1.0f + 8.0f * dwell * dwell;
            float drive = shaper::soft(fInputHighPass.process(0.5f * (inL + inR)) * driveGain) / std::sqrt(driveGain);
            for (Biquad& filter : fLimit)
                drive = filter.process(drive);
            float y[kSprings];
            for (int k = 0; k < kSprings; ++k)
                y[k] = fSprings[k].process(drive);

            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix) * kLevel;
            const float width = fWidth.next();
            // Width 0: all in the middle; 100: one on each side, one in the middle
            const float own = 0.5f + 0.5f * width, other = 0.5f - 0.5f * width;
            const float middle = 0.6f * y[2];
            if (numChannels == 1)
            {
                io[0][i] = inL * dryGain + (0.6f * (y[0] + y[1]) + middle) * wetGain;
            }
            else
            {
                io[0][i] = inL * dryGain + (y[0] * own + y[1] * other + middle) * wetGain;
                io[1][i] = inR * dryGain + (y[1] * own + y[0] * other + middle) * wetGain;
            }
        }
    }

    void reset() override
    {
        for (Spring& spring : fSprings)
            spring.reset();
        fInputHighPass.reset();
        for (Biquad& filter : fLimit)
            filter.reset();
        fSnap = true;
        fUntilUpdate = 0;
    }

private:
    static constexpr double kUpdatesPerSecond = 1500.0;
    static constexpr float kLevel = 0.6f;

    void update()
    {
        const double tension = fTensionNow.value(), drip = fDripNow.value();
        const double limitHz = 2600.0 + 3400.0 * tension;
        const double slack = 1.3 - 0.6 * tension; // the crossing times: tighter springs are quicker
        const double curl = 0.35 + 0.4 * drip;
        for (int k = 0; k < kSprings; ++k)
            fSprings[k].set(limitHz * kLimitSpread[k], curl, kCrossingMs[k] * slack, fDecayNow.value(), fToneNow.value());
        // the stages repeat their curve mirrored above the limit: a steep low-pass keeps that out (Butterworth, 6th order)
        constexpr double kQ[3] = { 0.5176, 0.7071, 1.9319 };
        for (int k = 0; k < 3; ++k)
            fLimit[k].setLowPass(fSampleRate, std::min(0.92 * limitHz, 0.45 * fSampleRate), kQ[k]);
    }

    double fSampleRate = 48000.0;
    Spring fSprings[kSprings];
    Biquad fInputHighPass, fLimit[3];
    Smoother fMix, fDwell, fWidth;
    Smoother fTensionNow, fDripNow, fDecayNow, fToneNow; // moved kUpdatesPerSecond times a second
    int fUpdateEvery = 32, fUntilUpdate = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kSpringReverbBlockDescriptor = {
    "reverb.spring",
    "Spring Reverb",
    Category::Reverb,
    kSpringParamCount,
    {
        ParamSpec { "Decay", "s", 0.5f, 6.0f, 2.5f, ParamScale::Log },
        ParamSpec { "Tension", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Drip", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 10000.0f, 5000.0f, ParamScale::Log },
        ParamSpec { "Dwell", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 11.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new SpringReverbBlock()); },
};

} // namespace lunarrig
