// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/TextureBlocks.hpp"

#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr int kChaosTick = 16;          // samples per attractor step
constexpr double kChaosPitchMs = 3.0;   // the vibrato's widest swing each way
constexpr double kChaosWarmUp = 20.0;   // how long the attractors run before the first sound, to be on their paths

// The Lorenz system, stepped with a few Euler steps per tick (its steps are tiny at audio rates)
struct Lorenz {
    double x = 1.0, y = 1.0, z = 20.0;

    void step(double dt, double rho)
    {
        constexpr double kSigma = 10.0, kBeta = 8.0 / 3.0;
        constexpr int kSub = 4;
        const double h = dt / kSub;
        for (int k = 0; k < kSub; ++k)
        {
            const double dx = kSigma * (y - x);
            const double dy = x * (rho - z) - y;
            const double dz = x * y - kBeta * z;
            x += h * dx;
            y += h * dy;
            z += h * dz;
        }
        // never let rounding carry it off (it stays well inside these on its attractor)
        x = std::clamp(x, -60.0, 60.0);
        y = std::clamp(y, -80.0, 80.0);
        z = std::clamp(z, 0.0, 120.0);
    }
};

class ChaosModBlock : public Block {
public:
    ChaosModBlock()
    {
        fMix.snap(1.0f);
        fFilter.snap(0.6f);
        fCutoff.snap(std::log2(1200.0f));
        fQ.snap(2.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>((2.0 * kChaosPitchMs + 1.0) / 1000.0 * sampleRate) + 8);
        for (Smoother* s : { &fFilter, &fCutoff, &fQ, &fVolume, &fPitch })
            s->prepare(sampleRate, 0.03);
        fSmooth = 1.0f - EnvelopeFollower::coef(sampleRate, 5.0);
        // The two sides start far apart. (They used to start 0.001 apart, and it took them 10 s at the default Speed to
        // part, minutes at a slow one: until then Width did nothing.)
        fStart[0] = Lorenz {};
        fStart[1] = Lorenz { -7.0, -2.0, 31.0 };
        for (Lorenz& start : fStart)
            for (int k = 0; k < static_cast<int>(kChaosWarmUp / 0.01); ++k)
                start.step(0.01, fRho);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kChaosParamSpeed:     fSpeed = value; break;
        case kChaosParamChaos:     fRho = 25.0 + 20.0 * value / 100.0; break;
        case kChaosParamFilter:    fFilter.setTarget(value / 100.0f); break;
        case kChaosParamCutoff:    fCutoff.setTarget(std::log2(value)); break;
        case kChaosParamResonance: fQ.setTarget(value); break;
        case kChaosParamVolume:    fVolume.setTarget(value / 100.0f); break;
        case kChaosParamPitch:     fPitch.setTarget(value / 100.0f); break;
        case kChaosParamWidth:     fWidth = value / 100.0f; break;
        case kChaosParamMix:       fMix.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother* s : { &fMix, &fFilter, &fCutoff, &fQ, &fVolume, &fPitch })
                s->snap(s->target());
        }
        const auto widest = static_cast<float>(kChaosPitchMs / 1000.0 * fSampleRate);
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (--fUntilTick <= 0)
            {
                fUntilTick = kChaosTick;
                const double dt = fSpeed * kChaosTick / fSampleRate;
                for (int a = 0; a < 2; ++a)
                {
                    fAttractor[a].step(dt, fRho);
                    // each coordinate scaled to about -1..1 on the attractor
                    fTarget[a][0] = static_cast<float>(std::clamp(fAttractor[a].x / 20.0, -1.0, 1.0));
                    fTarget[a][1] = static_cast<float>(std::clamp(fAttractor[a].y / 27.0, -1.0, 1.0));
                    fTarget[a][2] = static_cast<float>(std::clamp((fAttractor[a].z - 24.0) / 20.0, -1.0, 1.0));
                }
            }
            const float mix = fMix.next();
            const float filter = fFilter.next(), cutoff = fCutoff.next(), q = fQ.next();
            const float volume = fVolume.next(), swing = fPitch.next() * widest;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                // the right channel blends from the first attractor to its own with Width
                float m[3];
                for (int c = 0; c < 3; ++c)
                {
                    const float target = ch == 0 ? fTarget[0][c] : fTarget[0][c] + (fTarget[1][c] - fTarget[0][c]) * fWidth;
                    fValue[ch][c] += (target - fValue[ch][c]) * fSmooth;
                    m[c] = fValue[ch][c];
                }
                const float x = io[ch][i];
                fLines[ch].write(x);
                // the delay is as long as the swing needs: none (1 is the sample just written) at 0% Pitch
                float y = fLines[ch].readFractional(1.0f + swing * (1.0f + m[2]));
                if (filter > 0.0005f)
                {
                    const double hz = std::exp2(static_cast<double>(cutoff + 3.0f * filter * m[0]));
                    fFilters[ch].set(fSampleRate, std::clamp(hz, 30.0, 0.45 * fSampleRate), q);
                    // faded in over the first few percent, so Filter comes and goes without a click
                    y += (fFilters[ch].process(y).low - y) * std::min(1.0f, filter * 20.0f);
                }
                y *= 1.0f - volume * 0.5f * (1.0f + m[1]);
                io[ch][i] = x + (y - x) * mix;
            }
        }
    }

    void reset() override
    {
        for (int a = 0; a < 2; ++a)
            fAttractor[a] = fStart[a];
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fFilters[ch].reset();
            for (float& v : fValue[ch])
                v = 0.0f;
        }
        fUntilTick = 0;
        fSnap = true;
    }

private:
    double fSampleRate = 48000.0;
    float fSpeed = 0.8f;
    double fRho = 37.0;
    float fWidth = 0.5f;
    Smoother fMix, fFilter, fCutoff, fQ, fVolume, fPitch; // Cutoff in octaves
    Lorenz fStart[2], fAttractor[2];
    float fTarget[2][3] = {};
    float fValue[2][3] = {};
    float fSmooth = 0.01f;
    int fUntilTick = 0;
    DelayLine fLines[2];
    Svf fFilters[2];
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kChaosModBlockDescriptor = {
    "chaosmod",
    "Chaos Mod",
    Category::Modulation,
    kChaosParamCount,
    {
        ParamSpec { "Speed", "", 0.05f, 10.0f, 0.8f, ParamScale::Log },
        ParamSpec { "Chaos", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Filter", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Cutoff", "Hz", 100.0f, 16000.0f, 1200.0f, ParamScale::Log },
        ParamSpec { "Resonance", "", 0.5f, 10.0f, 2.0f, ParamScale::Log },
        ParamSpec { "Volume", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Pitch", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ChaosModBlock()); },
};

} // namespace lunarrig
