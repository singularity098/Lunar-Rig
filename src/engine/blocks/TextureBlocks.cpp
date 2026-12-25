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
constexpr double kChaosPitchMs = 3.0;   // the vibrato's widest swing
constexpr double kChaosDelayMs = 4.0;   // ... around this delay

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
    ChaosModBlock() { fMix.snap(1.0f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>((kChaosDelayMs + kChaosPitchMs + 1.0) / 1000.0 * sampleRate) + 8);
        fSmooth = 1.0f - EnvelopeFollower::coef(sampleRate, 5.0);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kChaosParamSpeed:     fSpeed = value; break;
        case kChaosParamChaos:     fRho = 25.0 + 20.0 * value / 100.0; break;
        case kChaosParamFilter:    fFilter = value / 100.0f; break;
        case kChaosParamCutoff:    fCutoff = value; break;
        case kChaosParamResonance: fQ = value; break;
        case kChaosParamVolume:    fVolume = value / 100.0f; break;
        case kChaosParamPitch:     fPitch = value / 100.0f; break;
        case kChaosParamWidth:     fWidth = value / 100.0f; break;
        case kChaosParamMix:       fMix.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
        }
        const double base = kChaosDelayMs / 1000.0 * fSampleRate;
        const double swing = kChaosPitchMs / 1000.0 * fSampleRate * fPitch;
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
                float y = swing > 0.0 ? fLines[ch].readFractional(static_cast<float>(base + swing * m[2])) : x;
                if (fFilter > 0.0f)
                {
                    const double cutoff = fCutoff * std::exp2(3.0 * fFilter * m[0]);
                    fFilters[ch].set(fSampleRate, std::clamp(cutoff, 30.0, 0.45 * fSampleRate), fQ);
                    y = fFilters[ch].process(y).low;
                }
                y *= 1.0f - fVolume * 0.5f * (1.0f + m[1]);
                io[ch][i] = x + (y - x) * mix;
            }
        }
    }

    void reset() override
    {
        fAttractor[0] = Lorenz {};
        fAttractor[1] = Lorenz { 1.001, 1.0, 20.0 };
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
    float fFilter = 0.6f, fCutoff = 1200.0f, fQ = 2.0f, fVolume = 0.0f, fPitch = 0.0f, fWidth = 0.5f;
    Smoother fMix;
    Lorenz fAttractor[2];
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
