// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/AmbientBlocks.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoCloud.hpp"
#include "engine/dsp/ReverbTank.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/SpectralHold.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kIntervalNames[] = { "+1 Oct", "+5th", "+Oct+5th", "+2 Oct", "-1 Oct" };
constexpr double kIntervalRatios[] = { 2.0, 1.4983, 2.9966, 4.0, 0.5 };
// The tank of the ambient reverbs (dsp/ReverbTank.hpp). `size` 0..1
constexpr double kAmbientShortestMs = 34.0, kAmbientLongestMs = 92.0;
constexpr double kAmbientMaxScale = 1.5;

ReverbTank::Shape ambientShape(double size)
{
    const double scale = 0.5 + size;
    ReverbTank::Shape shape;
    shape.shortestMs = kAmbientShortestMs * scale;
    shape.longestMs = kAmbientLongestMs * scale;
    shape.diffusionMs = 12.0 + 26.0 * size;
    // hardly any drift: enough to fill in the notes that would fall in a gap between the tank's resonances, not enough for
    // a held note to waver
    shape.driftMs = 0.06;
    shape.driftHz = 0.35;
    return shape;
}

// `toneHz`: where the highs die away in about a second, however long the rest rings
ReverbTank::Decay ambientDecay(double seconds, double toneHz)
{
    ReverbTank::Decay decay;
    decay.low = decay.mid = seconds;
    decay.highHz = toneHz;
    decay.high = 1.0 / (1.0 / seconds + 0.75);
    return decay;
}

// A longer tail piles up louder; take a little of that back
float ambientLevel(double seconds)
{
    return static_cast<float>(std::pow(seconds / 5.0, -0.2));
}

// The tail goes through a pitch shifter and back into the tank, so each time round it climbs an interval (Brian Eno and
// Daniel Lanois's patch of a reverb and an AMS or Eventide harmonizer)
class ShimmerBlock : public Block {
public:
    ShimmerBlock()
    {
        fShimmer.snap(0.5f);
        fMix.snap(0.35f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fTank.prepare(sampleRate, kAmbientLongestMs * kAmbientMaxScale, 38.0);
        fShifter.prepare(sampleRate);
        fShifter.setRatio(fRatio);
        fShimmer.prepare(sampleRate, 0.05);
        fMix.prepare(sampleRate);
        fFeedbackHighPass.setLowPass(sampleRate, 150.0);
        fLoop.prepare(sampleRate, 0.05);
        fLevel.prepare(sampleRate, 0.05);
        updateTank();
        updateLowCut();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kShimmerParamDecay:
            fDecay = value;
            updateTank();
            break;
        case kShimmerParamShimmer:
            fShimmer.setTarget(value / 100.0f);
            break;
        case kShimmerParamInterval:
            fRatio = kIntervalRatios[std::clamp(static_cast<int>(value), 0, 4)];
            fShifter.setRatio(fRatio);
            break;
        case kShimmerParamTone:
            fTone = value;
            updateTank();
            break;
        case kShimmerParamSize:
            fSize = value / 100.0f;
            updateTank();
            break;
        case kShimmerParamLowCut:
            fLowCut = value;
            updateLowCut();
            break;
        case kShimmerParamMix:
            fMix.setTarget(value / 100.0f);
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fShimmer.snap(fShimmer.target());
            fMix.snap(fMix.target());
            fLoop.snap(fLoop.target());
            fLevel.snap(fLevel.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float inL = io[0][i];
            const float inR = numChannels > 1 ? io[1][i] : inL;
            const float shimmer = fShimmer.next();
            const float mix = fMix.next();

            // the tail, shifted and fed back in: each climb is quieter than the last, by the same amount however long
            // the decay (fLoop takes out what the tank piles up). Soft-limited, to be safe
            float shifted = fFeedbackHighPass.highPass(static_cast<float>(M_SQRT1_2) * (fLastL + fLastR));
            float* const channel[1] = { &shifted };
            fShifter.process(channel, 1, 1);
            const float feed = shaper::soft(shifted * shimmer * std::sqrt(std::sqrt(shimmer)) * fLoop.next());

            float wetL, wetR;
            fTank.process(inL + feed, inR + feed, wetL, wetR);
            fLastL = wetL;
            fLastR = wetR;
            wetL = fLowCutFilter[0].process(wetL);
            wetR = fLowCutFilter[1].process(wetR);

            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix) * fLevel.next();
            if (numChannels == 1)
            {
                io[0][i] = inL * dryGain + static_cast<float>(M_SQRT1_2) * (wetL + wetR) * wetGain;
            }
            else
            {
                io[0][i] = inL * dryGain + wetL * wetGain;
                io[1][i] = inR * dryGain + wetR * wetGain;
            }
        }
    }

    void reset() override
    {
        fTank.reset();
        fShifter.reset();
        fFeedbackHighPass.reset();
        fLowCutFilter[0].reset();
        fLowCutFilter[1].reset();
        fLastL = fLastR = 0.0f;
        fSnap = true;
    }

private:
    static constexpr double kClimb = 0.8; // at full Shimmer, each climb's level against the one before (-2 dB)

    void updateTank()
    {
        fTank.setShape(ambientShape(fSize));
        fTank.setDecay(ambientDecay(fDecay, fTone));
        fLoop.setTarget(static_cast<float>(kClimb / fTank.steadyGain()));
        fLevel.setTarget(0.38f * ambientLevel(fDecay));
    }

    void updateLowCut()
    {
        for (Biquad& filter : fLowCutFilter)
            filter.setHighPass(fSampleRate, fLowCut);
    }

    double fSampleRate = 48000.0;
    ReverbTank fTank;
    CapoShifter fShifter;
    OnePole fFeedbackHighPass;
    Biquad fLowCutFilter[2];
    Smoother fShimmer, fMix, fLoop, fLevel;
    float fDecay = 6.0f;
    double fRatio = 2.0;
    float fTone = 6000.0f;
    float fSize = 0.6f;
    float fLowCut = 150.0f;
    float fLastL = 0.0f, fLastR = 0.0f;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

// Holds the sound that's playing as a pad (dsp/SpectralHold.hpp), under the dry signal
class FreezeBlock : public Block {
public:
    FreezeBlock() { fLevel.snap(0.7f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fHold.prepare(sampleRate);
        fHold.setLayering(fLayer);
        fHold.setFades(fFadeInMs, fFadeOutMs);
        fLevel.prepare(sampleRate);
        updateTone();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kFreezeParamFreeze:
            if (const bool freeze = value >= 0.5f; freeze != fFreeze)
            {
                fFreeze = freeze;
                if (freeze)
                    fHold.capture(false);
                else
                    fHold.release();
            }
            break;
        case kFreezeParamLayer:
            fLayer = value >= 0.5f;
            fHold.setLayering(fLayer);
            break;
        case kFreezeParamFadeIn:
            fFadeInMs = value;
            fHold.setFades(fFadeInMs, fFadeOutMs);
            break;
        case kFreezeParamFadeOut:
            fFadeOutMs = value;
            fHold.setFades(fFadeInMs, fFadeOutMs);
            break;
        case kFreezeParamTone:
            fTone = value;
            updateTone();
            break;
        case kFreezeParamLevel:
            fLevel.setTarget(value / 100.0f);
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fLevel.snap(fLevel.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float inL = io[0][i];
            const float inR = numChannels > 1 ? io[1][i] : inL;
            float heldL, heldR;
            fHold.process(&inL, &inR, &heldL, &heldR, 1);
            if (fToneOn)
            {
                heldL = fToneFilter[0].process(heldL);
                heldR = fToneFilter[1].process(heldR);
            }
            const float gain = fLevel.next() * kLevel;
            if (numChannels == 1)
            {
                io[0][i] = inL + 0.5f * (heldL + heldR) * gain;
            }
            else
            {
                io[0][i] = inL + heldL * gain;
                io[1][i] = inR + heldR * gain;
            }
        }
    }

    void reset() override
    {
        fHold.reset();
        if (fFreeze) // (nothing's there to hold any more, but with Layer what's played next joins in)
            fHold.capture(false);
        fToneFilter[0].reset();
        fToneFilter[1].reset();
        fSnap = true;
    }

private:
    static constexpr float kLevel = 1.4f; // at the default Level, as loud as what was captured

    void updateTone()
    {
        fToneOn = fTone < 19900.0f;
        for (Biquad& filter : fToneFilter)
            filter.setLowPass(fSampleRate, std::min<double>(fTone, 0.45 * fSampleRate));
    }

    double fSampleRate = 48000.0;
    SpectralHold fHold;
    Biquad fToneFilter[2];
    Smoother fLevel;
    bool fFreeze = false;
    bool fLayer = false;
    float fFadeInMs = 300.0f, fFadeOutMs = 1500.0f;
    float fTone = 8000.0f;
    bool fToneOn = true;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr double kBloomMaxMs = 5000.0;

// Every sound comes back as a cloud of echoes that grows louder over Bloom, then feeds a tank: the reverb behind each
// note swells up and peaks at Bloom, whatever else is being played. (Until 2026-12-24 the tank's input was turned down
// at each pick and back up over Bloom: by then a plucked note has faded, so long blooms all but vanished.)
class BloomReverbBlock : public Block {
public:
    BloomReverbBlock() { fMix.snap(0.4f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fCloud.prepare(sampleRate, kBloomMaxMs);
        fTank.prepare(sampleRate, kAmbientLongestMs * kAmbientMaxScale, 38.0);
        fMix.prepare(sampleRate);
        fLevel.prepare(sampleRate, 0.05);
        updateCloud();
        updateTank();
        updateLowCut();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kBloomParamDecay:
            fDecay = value;
            updateTank();
            break;
        case kBloomParamBloom:
            fBloomMs = value;
            updateCloud();
            break;
        case kBloomParamSize:
            fSize = value / 100.0f;
            updateTank();
            break;
        case kBloomParamTone:
            fTone = value;
            updateTank();
            break;
        case kBloomParamLowCut:
            fLowCut = value;
            updateLowCut();
            break;
        case kBloomParamMix:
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
            fLevel.snap(fLevel.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float inL = io[0][i];
            const float inR = numChannels > 1 ? io[1][i] : inL;
            Diffuser::Channels cloud;
            fCloud.process(inL, inR, cloud);
            float wetL, wetR;
            fTank.process(cloud, wetL, wetR);
            wetL = fLowCutFilter[0].process(wetL);
            wetR = fLowCutFilter[1].process(wetR);

            const float mix = fMix.next();
            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix) * fLevel.next();
            if (numChannels == 1)
            {
                io[0][i] = inL * dryGain + static_cast<float>(M_SQRT1_2) * (wetL + wetR) * wetGain;
            }
            else
            {
                io[0][i] = inL * dryGain + wetL * wetGain;
                io[1][i] = inR * dryGain + wetR * wetGain;
            }
        }
    }

    void reset() override
    {
        fCloud.reset();
        fTank.reset();
        fLowCutFilter[0].reset();
        fLowCutFilter[1].reset();
        fSnap = true;
    }

private:
    void updateCloud()
    {
        // rises like the swell of a volume pedal; its end is rounded off
        fCloud.set(fBloomMs, [](double place) {
            const double end = place > 0.85 ? 0.5 + 0.5 * std::cos(M_PI * (place - 0.85) / 0.15) : 1.0;
            return place * std::sqrt(place) * end;
        });
    }

    void updateTank()
    {
        fTank.setShape(ambientShape(fSize));
        fTank.setDecay(ambientDecay(fDecay, fTone));
        fLevel.setTarget(0.45f * ambientLevel(fDecay));
    }

    void updateLowCut()
    {
        for (Biquad& filter : fLowCutFilter)
            filter.setHighPass(fSampleRate, fLowCut);
    }

    double fSampleRate = 48000.0;
    EchoCloud fCloud;
    ReverbTank fTank;
    Biquad fLowCutFilter[2];
    Smoother fMix, fLevel;
    float fDecay = 5.0f;
    float fBloomMs = 1200.0f;
    float fSize = 0.7f;
    float fTone = 7000.0f;
    float fLowCut = 120.0f;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr double kGatedMaxMs = 1500.0;      // the longest Hold and Release
constexpr double kGateOpenMs = 1.0;
constexpr double kGateKeepMs = 30.0;        // open this long after the last sample over the Threshold
constexpr double kGateCloseMs = 25.0;
constexpr double kAttackMs = 60.0;          // about how long a note counts as new
constexpr float kSustained = 0.2f;          // how much of a note goes in after that (-14 dB)

// Every sound comes back as a burst of reverb that stays loud for Hold and is then cut off over Release: the "non-linear"
// program of the 80s' digital reverbs (the AMS RMX16's), made after a big room's microphones through a noise gate. It's
// the reverb itself that ends, not a gate that waits for the playing to stop. It was made for drums, which stop by
// themselves; so that a ringing chord gets its burst and its cut too, the reverb is fed mostly with each note's attack
// (until 2026-12-24 a held note kept the gate open to its end). The Threshold only lets in what's louder.
class GatedReverbBlock : public Block {
public:
    GatedReverbBlock() { fMix.snap(0.4f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fCloud.prepare(sampleRate, kGatedMaxMs);
        fDiffuser.prepare(sampleRate, 40.0);
        fEnvelope.prepare(sampleRate, 0.5, 60.0);
        fSustain.prepare(sampleRate, kAttackMs, 60.0);
        fMix.prepare(sampleRate);
        fOpenStep = static_cast<float>(1.0 / (kGateOpenMs / 1000.0 * sampleRate));
        fCloseStep = static_cast<float>(1.0 / (kGateCloseMs / 1000.0 * sampleRate));
        fKeepSamples = static_cast<int>(kGateKeepMs / 1000.0 * sampleRate);
        updateCloud();
        updateRoom();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kGatedRevParamSize:
            fSize = value / 100.0f;
            updateRoom();
            break;
        case kGatedRevParamDecay:
            fDecay = value;
            updateCloud();
            break;
        case kGatedRevParamThreshold:
            fThreshold = dbToGain(value);
            break;
        case kGatedRevParamHold:
            fHoldMs = value;
            updateCloud();
            break;
        case kGatedRevParamRelease:
            fReleaseMs = value;
            updateCloud();
            break;
        case kGatedRevParamTone:
            fTone = value;
            updateRoom();
            break;
        case kGatedRevParamMix:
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
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float inL = io[0][i];
            const float inR = numChannels > 1 ? io[1][i] : inL;
            // what's under the Threshold stays out of the reverb
            const float level = fEnvelope.process(std::max(std::fabs(inL), std::fabs(inR)));
            const float sustained = fSustain.process(level);
            if (level > fThreshold)
                fKeep = fKeepSamples;
            else if (fKeep > 0)
                --fKeep;
            fGate = fKeep > 0 ? std::min(1.0f, fGate + fOpenStep) : std::max(0.0f, fGate - fCloseStep);
            // ... and most of what's no longer new: all of it while the level is well over what it lately was
            const float fresh = std::clamp((level - 1.1f * sustained) / (0.4f * level + 1e-9f), 0.0f, 1.0f);
            const float feed = fGate * fGate * (3.0f - 2.0f * fGate) * (kSustained + (1.0f - kSustained) * fresh);

            Diffuser::Channels c;
            fCloud.process(inL * feed, inR * feed, c);
            fDiffuser.process(c);
            const float wetL = fToneFilter[0].process((c[0] + c[1] + c[2] + c[3]) * 0.5f);
            const float wetR = fToneFilter[1].process((c[4] + c[5] + c[6] + c[7]) * 0.5f);

            const float mix = fMix.next();
            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix) * kLevel;
            if (numChannels == 1)
            {
                io[0][i] = inL * dryGain + static_cast<float>(M_SQRT1_2) * (wetL + wetR) * wetGain;
            }
            else
            {
                io[0][i] = inL * dryGain + wetL * wetGain;
                io[1][i] = inR * dryGain + wetR * wetGain;
            }
        }
    }

    void reset() override
    {
        fCloud.reset();
        fDiffuser.reset();
        fEnvelope.reset();
        fSustain.reset();
        fToneFilter[0].reset();
        fToneFilter[1].reset();
        fKeep = 0;
        fGate = 0.0f;
        fSnap = true;
    }

private:
    static constexpr float kLevel = 1.6f;

    void updateCloud()
    {
        const double length = fHoldMs + fReleaseMs;
        const double held = fHoldMs / length;
        const double decay = -3.0 * length / 1000.0 / std::max(0.05f, fDecay);
        fCloud.set(length, [held, decay](double place) {
            const double closing = place > held ? 1.0 - (place - held) / (1.0 - held) : 1.0;
            return std::pow(10.0, decay * place) * closing * closing;
        });
    }

    void updateRoom()
    {
        fDiffuser.setMs(8.0 + 32.0 * fSize);
        for (Biquad& filter : fToneFilter)
            filter.setLowPass(fSampleRate, std::min<double>(fTone, 0.45 * fSampleRate), 0.6);
    }

    double fSampleRate = 48000.0;
    EchoCloud fCloud;
    Diffuser fDiffuser;
    EnvelopeFollower fEnvelope, fSustain;
    Biquad fToneFilter[2];
    Smoother fMix;
    float fSize = 0.5f;
    float fDecay = 2.0f;
    float fThreshold = 0.01f;
    float fHoldMs = 250.0f;
    float fReleaseMs = 40.0f;
    float fTone = 7000.0f;
    int fKeep = 0, fKeepSamples = 1440;
    float fGate = 0.0f, fOpenStep = 0.0f, fCloseStep = 0.0f;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kShimmerBlockDescriptor = {
    "shimmer",
    "Shimmer",
    Category::Reverb,
    kShimmerParamCount,
    {
        ParamSpec { "Decay", "s", 1.0f, 20.0f, 6.0f, ParamScale::Log },
        ParamSpec { "Shimmer", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Interval", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kIntervalNames },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 6000.0f, ParamScale::Log },
        ParamSpec { "Size", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Low Cut", "Hz", 20.0f, 1000.0f, 150.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ShimmerBlock()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    false,
    false,
};

const BlockDescriptor kFreezeBlockDescriptor = {
    "freeze",
    "Freeze",
    Category::Reverb,
    kFreezeParamCount,
    {
        ParamSpec { "Freeze", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Layer", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Fade In", "ms", 10.0f, 3000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Fade Out", "ms", 50.0f, 10000.0f, 1500.0f, ParamScale::Log },
        ParamSpec { "Tone", "Hz", 1000.0f, 20000.0f, 8000.0f, ParamScale::Log },
        ParamSpec { "Level", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new FreezeBlock()); },
};

const BlockDescriptor kBloomReverbBlockDescriptor = {
    "bloomreverb",
    "Bloom Reverb",
    Category::Reverb,
    kBloomParamCount,
    {
        ParamSpec { "Decay", "s", 1.0f, 20.0f, 5.0f, ParamScale::Log },
        ParamSpec { "Bloom", "ms", 50.0f, 5000.0f, 1200.0f, ParamScale::Log },
        ParamSpec { "Size", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 7000.0f, ParamScale::Log },
        ParamSpec { "Low Cut", "Hz", 20.0f, 1000.0f, 120.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BloomReverbBlock()); },
};

const BlockDescriptor kGatedReverbBlockDescriptor = {
    "gatedreverb",
    "Gated Reverb",
    Category::Reverb,
    kGatedRevParamCount,
    {
        ParamSpec { "Size", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "s", 0.5f, 6.0f, 2.0f, ParamScale::Log },
        ParamSpec { "Threshold", "dB", -70.0f, -10.0f, -40.0f, ParamScale::Linear },
        ParamSpec { "Hold", "ms", 10.0f, 1000.0f, 250.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 5.0f, 500.0f, 40.0f, ParamScale::Log },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 7000.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new GatedReverbBlock()); },
};

} // namespace lunarrig
