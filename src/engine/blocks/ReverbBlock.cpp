// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/ReverbBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/ReverbTank.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

// An early reflection: when after the direct sound, and how loud
struct Reflection {
    float ms;
    float gain;
};
constexpr int kReflections = 14;

// The strongest first reflections of a shoebox room (7.4 x 5.6 x 3.1 m) and of a hall (34 x 21 x 13 m), from a source
// to two spaced microphones: its mirror images in the walls (image-source method). Each side's energy is 1; some are
// turned over, or their lows would all add up.
constexpr Reflection kRoomReflections[2][kReflections] = {
    { { 7.96f, 0.45f }, { 9.50f, -0.40f }, { 9.97f, 0.21f }, { 10.38f, 0.28f }, { 11.25f, -0.22f }, { 11.74f, 0.25f }, { 12.17f, -0.22f },
      { 12.65f, 0.25f }, { 13.93f, -0.31f }, { 15.33f, 0.26f }, { 15.79f, 0.20f }, { 17.10f, -0.17f }, { 18.14f, 0.15f }, { 19.18f, -0.20f } },
    { { 7.28f, 0.50f }, { 9.45f, 0.26f }, { 10.05f, -0.30f }, { 11.00f, 0.22f }, { 12.60f, -0.20f }, { 13.29f, -0.38f }, { 14.90f, 0.21f },
      { 15.36f, 0.24f }, { 16.29f, -0.30f }, { 16.98f, 0.17f }, { 18.12f, -0.20f }, { 23.28f, 0.19f }, { 25.54f, -0.19f }, { 27.37f, 0.17f } },
};
constexpr Reflection kHallReflections[2][kReflections] = {
    { { 32.27f, 0.38f }, { 33.09f, -0.23f }, { 34.80f, -0.37f }, { 35.59f, 0.22f }, { 37.79f, 0.36f }, { 39.75f, -0.35f }, { 40.49f, 0.21f },
      { 46.03f, 0.19f }, { 57.99f, -0.24f }, { 59.54f, 0.23f }, { 61.37f, 0.23f }, { 63.58f, -0.22f }, { 78.91f, 0.20f }, { 86.04f, -0.19f } },
    { { 24.44f, 0.43f }, { 25.36f, -0.25f }, { 37.89f, -0.35f }, { 40.78f, 0.34f }, { 41.51f, 0.20f }, { 45.35f, -0.32f }, { 46.04f, 0.19f },
      { 48.76f, -0.18f }, { 52.50f, 0.25f }, { 54.93f, -0.24f }, { 64.41f, 0.22f }, { 67.95f, 0.21f }, { 70.03f, -0.21f }, { 83.92f, 0.19f } },
};

struct Voicing {
    ReverbTank::Shape shape;
    const Reflection (*reflections)[kReflections]; // null: none
    float early;          // their level against the tail's
    float tailMs;         // the tail starts this long after the sound
    float toneHz;         // a gentle roll-off of the whole reverb
    double lowRatio;      // how much longer than Decay the lows ring
    double absorption;    // 1/s taken off at 8 kHz at the default Damping, on top of the Decay: air, or a plate's steel
    float level;          // evens out the types' loudness
};

const Voicing kVoicings[3] = {
    // a small room: reflections from close walls, then a dense, short-pathed tail; walls soak up lows as well as highs
    { { 13.0, 41.0, 20.0, 0.0, 0.0, 0.5 }, kRoomReflections, 0.95f, 9.0f, 7500.0f, 1.0, 0.45, 0.56f },
    // a concert hall: a gap, reflections from far walls, a tail that takes a moment to build; long lows, highs lost to air
    { { 47.0, 127.0, 62.0, 12.0, 0.06, 0.4 }, kHallReflections, 0.6f, 20.0f, 6000.0f, 1.2, 0.65, 0.62f },
    // a steel plate (an EMT 140's impulse responses were the model): no reflections and no gap, dense at once
    { { 19.0, 67.0, 13.0, 0.0, 0.0, 0.5 }, nullptr, 0.0f, 0.0f, 7000.0f, 1.0, 0.62, 0.61f },
};
constexpr double kMaxLineMs = 128.0, kMaxDiffusionMs = 62.0;

constexpr double kMaxPreDelayMs = 250.0;
constexpr double kMaxReflectionMs = 90.0;
constexpr double kFadeMs = 40.0; // of a change of Type or Pre-Delay

constexpr const char* kTypeNames[] = { "Room", "Hall", "Plate" };

// Bending waves cross a steel plate the faster the higher they are, so a sound arrives highs first, its lows up to
// 10 ms after them: first-order allpasses whose corners lie closer together towards the highs, which makes the delay
// fall with the square root of the frequency, as in steel. Each stage takes the one before's last output (that costs
// 24 samples in all), so they can all be worked out at once.
class PlateDispersion {
public:
    static constexpr int kStages = 24;

    void prepare(double sampleRate)
    {
        for (int i = 0; i < kStages; ++i)
        {
            // the k-th corner where the integral of f^0.5 reaches k: 100 Hz to 6.4 kHz
            const double u = (i + 0.5) / kStages;
            const double root = std::sqrt(100.0) + u * (std::sqrt(6400.0) - std::sqrt(100.0));
            const double t = std::tan(M_PI * std::min(root * root, 0.45 * sampleRate) / sampleRate);
            fA[i] = static_cast<float>((t - 1.0) / (t + 1.0));
        }
        reset();
    }

    void reset()
    {
        fState.fill(0.0f);
        fOut.fill(0.0f);
    }

    float process(float x)
    {
        alignas(32) float in[kStages];
        in[0] = x;
        for (int i = 1; i < kStages; ++i)
            in[i] = fOut[static_cast<size_t>(i - 1)];
        for (int i = 0; i < kStages; ++i)
        {
            const float y = fA[i] * in[i] + fState[i];
            fState[i] = in[i] - fA[i] * y;
            fOut[i] = y;
        }
        return fOut[kStages - 1];
    }

private:
    alignas(32) std::array<float, kStages> fA {}, fState {}, fOut {};
};

class ReverbBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (DelayLine& line : fPreDelay)
            line.prepare(static_cast<size_t>((kMaxPreDelayMs + kMaxReflectionMs) / 1000.0 * sampleRate) + 2);
        fTank.prepare(sampleRate, kMaxLineMs, kMaxDiffusionMs);
        for (PlateDispersion& plate : fPlate)
            plate.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fWidth.prepare(sampleRate);
        fLevel.prepare(sampleRate, 0.05);
        fFadeStep = static_cast<float>(1.0 / (kFadeMs / 1000.0 * sampleRate));
        updateTank();
        updateFilters();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kReverbParamType:
            fType = static_cast<ReverbType>(std::clamp(static_cast<int>(value), 0, 2));
            updateTank();
            updateFilters();
            break;
        case kReverbParamDecay:
            fDecaySeconds = value;
            updateTank();
            break;
        case kReverbParamPreDelay:
            fPreDelayMs = value;
            break;
        case kReverbParamDamping:
            fDamping = value / 100.0f;
            updateTank();
            break;
        case kReverbParamLowCut:
            fLowCut = value;
            updateFilters();
            break;
        case kReverbParamHighCut:
            fHighCut = value;
            updateFilters();
            break;
        case kReverbParamWidth:
            fWidth.setTarget(value / 100.0f);
            break;
        case kReverbParamMix:
            fMix.setTarget(value / 100.0f);
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            // first buffer after prepare()/reset(): start at the parameter values instead of gliding to them
            fSnap = false;
            fMix.snap(fMix.target());
            fWidth.snap(fWidth.target());
            fLevel.snap(fLevel.target());
            fNow = pathNow();
            fFade = 0.0f;
        }
        if (fFade <= 0.0f)
            if (const Path path = pathNow(); !(path == fNow))
            {
                fNext = path;
                fFade = 1.0f;
            }

        for (uint32_t i = 0; i < frames; ++i)
        {
            const float inL = io[0][i];
            const float inR = numChannels > 1 ? io[1][i] : inL;
            fPreDelay[0].write(inL);
            fPreDelay[1].write(inR);

            // what the tank is fed and the early reflections, off the pre-delay lines; a new Type or Pre-Delay fades in
            Taps taps = read(fNow);
            if (fFade > 0.0f)
            {
                const Taps next = read(fNext);
                for (int ch = 0; ch < 2; ++ch)
                {
                    taps.feed[ch] = taps.feed[ch] * fFade + next.feed[ch] * (1.0f - fFade);
                    taps.plate[ch] = taps.plate[ch] * fFade + next.plate[ch] * (1.0f - fFade);
                    taps.early[ch] = taps.early[ch] * fFade + next.early[ch] * (1.0f - fFade);
                }
                fFade -= fFadeStep;
                if (fFade <= 0.0f)
                {
                    fFade = 0.0f;
                    fNow = fNext;
                }
            }
            const bool plate = fNow.type == ReverbType::Plate || (fFade > 0.0f && fNext.type == ReverbType::Plate);
            if (plate)
            {
                taps.feed[0] += fPlate[0].process(taps.plate[0]);
                // (the same on both sides, a mono guitar's, needs working out once)
                if (numChannels > 1)
                    taps.feed[1] += fPlate[1].process(taps.plate[1]);
                else
                    taps.feed[1] += taps.feed[0] - taps.feed[1];
            }

            float wet[2];
            fTank.process(taps.feed[0], taps.feed[1], wet[0], wet[1]);
            for (int ch = 0; ch < 2; ++ch)
            {
                wet[ch] = fTone[ch].lowPass(wet[ch] + taps.early[ch]);
                if (fLowCutOn)
                    wet[ch] = fLowCutFilter[ch].process(wet[ch]);
                if (fHighCutOn)
                    wet[ch] = fHighCutFilter[ch].process(wet[ch]);
            }

            const float mix = fMix.next();
            const float dryGain = dryGainForMix(mix);
            const float wetGain = wetGainForMix(mix) * fLevel.next();
            if (numChannels == 1)
            {
                // the sides have nothing in common, so their sum is 3 dB louder than either
                io[0][i] = inL * dryGain + static_cast<float>(M_SQRT1_2) * (wet[0] + wet[1]) * wetGain;
                continue;
            }
            const float mid = 0.5f * (wet[0] + wet[1]);
            const float side = 0.5f * (wet[0] - wet[1]) * fWidth.next();
            io[0][i] = inL * dryGain + (mid + side) * wetGain;
            io[1][i] = inR * dryGain + (mid - side) * wetGain;
        }
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fPreDelay[ch].reset();
            fPlate[ch].reset();
            fTone[ch].reset();
            fLowCutFilter[ch].reset();
            fHighCutFilter[ch].reset();
        }
        fTank.reset();
        fSnap = true;
    }

private:
    // What's read off the pre-delay lines: changes when Type or Pre-Delay does
    struct Path {
        ReverbType type = ReverbType::Hall;
        size_t preDelay = 1, tail = 1;
        float early = 0.0f;
        size_t reflections[2][kReflections] {};

        bool operator==(const Path& other) const { return type == other.type && preDelay == other.preDelay; }
    };

    struct Taps {
        float feed[2], plate[2], early[2];
    };

    const Voicing& voicing() const { return kVoicings[static_cast<int>(fType)]; }

    Path pathNow() const
    {
        const Voicing& v = voicing();
        const double perMs = fSampleRate / 1000.0;
        Path path;
        path.type = fType;
        path.preDelay = std::max<size_t>(static_cast<size_t>(fPreDelayMs * perMs), 1);
        path.tail = path.preDelay + static_cast<size_t>(v.tailMs * perMs);
        path.early = v.reflections != nullptr ? v.early : 0.0f;
        if (v.reflections != nullptr)
            for (int ch = 0; ch < 2; ++ch)
                for (int r = 0; r < kReflections; ++r)
                    path.reflections[ch][r] = path.preDelay + static_cast<size_t>(v.reflections[ch][r].ms * perMs);
        return path;
    }

    Taps read(const Path& path) const
    {
        Taps taps {};
        for (int ch = 0; ch < 2; ++ch)
        {
            const float feed = fPreDelay[ch].read(path.tail);
            (path.type == ReverbType::Plate ? taps.plate[ch] : taps.feed[ch]) = feed;
            if (path.early > 0.0f)
            {
                const Reflection* reflections = kVoicings[static_cast<int>(path.type)].reflections[ch];
                float sum = 0.0f;
                for (int r = 0; r < kReflections; ++r)
                    sum += fPreDelay[ch].read(path.reflections[ch][r]) * reflections[r].gain;
                taps.early[ch] = sum * path.early;
            }
        }
        return taps;
    }

    // How long the tail rings at each frequency: Decay is its middle's
    void updateTank()
    {
        const Voicing& v = voicing();
        ReverbTank::Decay decay;
        decay.mid = std::max(0.05f, fDecaySeconds);
        double lowRatio = v.lowRatio;
        if (fType == ReverbType::Plate) // the longer a plate's damper lets it ring, the more its lows outlast the rest
            lowRatio = std::clamp(0.9 + 0.3 * (decay.mid - 1.5), 0.9, 1.6);
        decay.low = decay.mid * lowRatio;
        // Damping: up to the default the absorption of air or steel, past it soft surfaces too
        const double damping = fDamping / 0.4;
        const double soft = std::max(0.0, (fDamping - 0.4) / 0.6);
        decay.high = 1.0 / (std::exp2(2.5 * soft) / decay.mid + v.absorption * std::pow(damping, 1.5));
        fTank.setShape(v.shape);
        fTank.setDecay(decay);
        // a longer tail piles up louder; take a little of that back
        fLevel.setTarget(v.level * static_cast<float>(std::pow(decay.mid / 2.5, -0.15)));
    }

    void updateFilters()
    {
        fLowCutOn = fLowCut > 20.5f;
        fHighCutOn = fHighCut < 19900.0f;
        const double nyquistSafe = 0.45 * fSampleRate;
        for (int ch = 0; ch < 2; ++ch)
        {
            fTone[ch].setLowPass(fSampleRate, voicing().toneHz);
            fLowCutFilter[ch].setHighPass(fSampleRate, std::min<double>(fLowCut, nyquistSafe));
            fHighCutFilter[ch].setLowPass(fSampleRate, std::min<double>(fHighCut, nyquistSafe));
        }
    }

    double fSampleRate = 48000.0;

    DelayLine fPreDelay[2];
    ReverbTank fTank;
    PlateDispersion fPlate[2];
    OnePole fTone[2];
    Biquad fLowCutFilter[2], fHighCutFilter[2];
    Smoother fMix, fWidth, fLevel;
    Path fNow, fNext;
    float fFade = 0.0f, fFadeStep = 0.0f; // 1 (fNow) to 0 (fNext) while a change is being crossfaded

    ReverbType fType = ReverbType::Hall;
    float fDecaySeconds = 2.5f;
    float fPreDelayMs = 10.0f;
    float fDamping = 0.4f;
    float fLowCut = 80.0f;
    float fHighCut = 9000.0f;
    bool fLowCutOn = true;
    bool fHighCutOn = true;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kReverbBlockDescriptor = {
    "reverb",
    "Reverb",
    Category::Reverb,
    kReverbParamCount,
    {
        ParamSpec { "Type", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Decay", "s", 0.2f, 20.0f, 2.5f, ParamScale::Log },
        ParamSpec { "Pre-Delay", "ms", 0.0f, 250.0f, 10.0f, ParamScale::Linear },
        ParamSpec { "Damping", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Low Cut", "Hz", 20.0f, 1000.0f, 80.0f, ParamScale::Log },
        ParamSpec { "High Cut", "Hz", 1000.0f, 20000.0f, 9000.0f, ParamScale::Log },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 25.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ReverbBlock()); },
};

} // namespace lunarrig
