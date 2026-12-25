// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/EchoBlocks.hpp"

#include "engine/blocks/DelayBlock.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lunarrig {

namespace {

constexpr const char* kHeadNames[] = { "1", "2", "3", "1+2", "1+3", "2+3", "1+2+3" };
constexpr int kHeadMasks[] = { 1, 2, 4, 3, 5, 6, 7 };
constexpr int kHeadChoices = 7;

// How the tape's speed wanders at Wow 100% (shares of the speed). A repeat's pitch is the speed it's played at over the
// speed it was recorded at, so it bends by up to twice these, whatever Time is
constexpr double kWowHz = 0.7, kWowDepth = 0.008;         // the capstan and pinch roller, slightly out of round
constexpr double kFlutterHz = 9.5, kFlutterDepth = 0.002; // ... and what rattles in the tape's path
constexpr double kDriftHz = 0.3, kDriftDepth = 0.005;     // the tape slipping, at random
constexpr double kWowReferenceMs = 300.0;                 // the Time the rates are for: a faster tape wobbles faster
constexpr double kMotorSeconds = 0.25;                    // how long the motor takes to a new speed

constexpr double kTapeSyncMaxMs = 2000.0; // the longest synced first head (a longer note is halved)
constexpr float kLoopCeiling = 0.3f;      // where the feedback flattens out: about as loud as playing

// The tape itself: sound is written at one place, at the speed the tape runs at that moment, and read by three heads
// further along. Each head hears what was recorded when the tape at it passed the record head, so a change of speed
// bends the pitch of everything already on the tape, and it's back at pitch when the first sound recorded at the new
// speed comes round, as on the real machines. (Until 2026-12-25 this was a delay line whose time was changed: turned
// up, it ran backwards; and the wow bent the pitch by more the longer the delay, 6 cents or 300.)
class Tape {
public:
    static constexpr int kHeads = 3;

    // `longest`: samples from the record head to the last playback head, at the slowest the tape runs
    void prepare(size_t longest)
    {
        size_t size = 1;
        while (size < longest + 8)
            size <<= 1;
        fSpeeds.assign(size, 0.0f);
        fMask = size - 1;
        fSound.prepare(size - 4);
    }

    void clear() { fSound.reset(); }

    // A blank tape that has always run at `speed`. The tape's length to the first head is 1
    void start(double speed)
    {
        fSpeed = static_cast<float>(speed);
        fNow = 0;
        fAt = 0.0;
        for (int h = 0; h < kHeads; ++h)
        {
            fHeads[h].sample = -static_cast<int64_t>(std::ceil((h + 1) / static_cast<double>(fSpeed)));
            fHeads[h].at = static_cast<double>(fHeads[h].sample) * fSpeed;
        }
    }

    // A sample passes at `speed`; then read() each head, then write()
    void advance(float speed)
    {
        const double here = fAt; // the tape at the record head, for the sample about to be written
        const auto oldest = fNow - static_cast<int64_t>(fMask) + 4;
        fSpeeds[static_cast<size_t>(fNow) & fMask] = speed;
        fAt += speed;
        for (int h = 0; h < kHeads; ++h)
        {
            // on to the last sample recorded before the piece of tape that's at this head now (its place is added up from
            // the same speeds in the same order as the tape's, so the two never drift apart)
            Head& head = fHeads[h];
            const double place = here - (h + 1);
            float step = speedAt(head.sample);
            while (head.at + step <= place || head.sample < oldest)
            {
                head.at += step;
                ++head.sample;
                step = speedAt(head.sample);
            }
            head.back = static_cast<double>(fNow - head.sample) - std::clamp((place - head.at) / step, 0.0, 1.0);
        }
        ++fNow;
    }

    float read(int head) const { return fSound.readFractional(std::max(1.0, fHeads[head].back)); }
    void write(float x) { fSound.write(x); }

private:
    struct Head {
        int64_t sample = 0; // the last sample recorded before the tape at this head
        double at = 0.0;    // where on the tape that is
        double back = 1.0;  // how long ago the tape at this head was recorded, in samples
    };

    float speedAt(int64_t sample) const { return sample < 0 ? fSpeed : fSpeeds[static_cast<size_t>(sample) & fMask]; }

    DelayLine fSound;
    std::vector<float> fSpeeds; // the tape's speed at each sample
    size_t fMask = 0;
    int64_t fNow = 0;
    double fAt = 0.0;
    float fSpeed = 1e-4f; // before the start
    Head fHeads[kHeads];
};

class TapeEchoBlock : public Block {
public:
    TapeEchoBlock()
    {
        fFeedback.snap(0.4f);
        fMix.snap(0.35f);
        fDrive.snap(0.3f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        // three heads, the first at up to kTapeSyncMaxMs, plus room for the speed's wander
        fTape.prepare(static_cast<size_t>(std::ceil((3.0 * kTapeSyncMaxMs * 1.03 + 10.0) / 1000.0 * sampleRate)));
        fMotor = 1.0 - std::exp(-1.0 / (kMotorSeconds * sampleRate));
        for (Smoother* s : { &fFeedback, &fMix, &fDrive, &fHeadGains[0], &fHeadGains[1], &fHeadGains[2] })
            s->prepare(sampleRate);
        fWowLfo.prepare(sampleRate);
        fFlutterLfo.prepare(sampleRate);
        fDrift.prepare(sampleRate, kDriftHz, 0x51ed2701u);
        fRecordHead.prepare();
        fTone.prepare(sampleRate, 20.0);
        fHighPass.setLowPass(sampleRate, 90.0);
        updateTime();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kTapeParamTime:
            fTimeMs = value;
            updateTime();
            break;
        case kTapeParamSync:
            fSync = value >= 0.5f;
            updateTime();
            break;
        case kTapeParamFeedback:
            fKnob = value / 100.0f;
            updateLoop();
            break;
        case kTapeParamMix:      fMix.setTarget(value / 100.0f); break;
        case kTapeParamTone:     fTone.setTone(value); break;
        case kTapeParamWow:      fWow = value / 100.0f; break;
        case kTapeParamDrive:    fDrive.setTarget(value / 100.0f); break;
        case kTapeParamHeads: {
            const int mask = tapeHeadsMask(static_cast<int>(value));
            fHeadCount = 0;
            for (int h = 0; h < Tape::kHeads; ++h)
                fHeadCount += (mask >> h) & 1;
            updateLoop();
            const float each = 1.0f / std::sqrt(static_cast<float>(fHeadCount));
            for (int h = 0; h < Tape::kHeads; ++h)
                fHeadGains[h].setTarget((mask >> h) & 1 ? each : 0.0f);
            break;
        }
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateTime();
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fSpeed = fSpeedTarget;
            fTape.start(fSpeed);
            fWander = fWow;
            fTone.snap();
            for (Smoother* s : { &fFeedback, &fMix, &fDrive, &fHeadGains[0], &fHeadGains[1], &fHeadGains[2] })
                s->snap(s->target());
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            fSpeed += (fSpeedTarget - fSpeed) * fMotor;
            fWander += (fWow - fWander) * static_cast<float>(fMotor);
            const double wander = fWander * (kWowDepth * Lfo::shape(LfoShape::Sine, fWowLfo.advance())
                                             + kFlutterDepth * Lfo::shape(LfoShape::Sine, fFlutterLfo.advance())
                                             + kDriftDepth * fDrift.next());
            fTape.advance(static_cast<float>(fSpeed * (1.0 + wander)));
            const float feedback = fFeedback.next();
            const float mix = fMix.next();
            const float drive = fDrive.next();

            float echo = 0.0f;
            for (int h = 0; h < Tape::kHeads; ++h)
            {
                const float gain = fHeadGains[h].next();
                if (gain > 1e-5f)
                    echo += fTape.read(h) * gain;
            }
            // each pass loses highs and lows
            echo = fHighPass.highPass(fTone.process(echo));

            const float in = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
            // the loop flattens out as it builds up, so a runaway echo stays about as loud as playing
            const float again = kLoopCeiling * shaper::soft(echo * feedback / kLoopCeiling);
            // the record head saturates: louder playing and more Drive compress the repeats
            const float gain = 1.0f + 6.0f * drive;
            fTape.write(fRecordHead.process((in + again) * gain, [](float x) { return shaper::soft(x); }) / gain);

            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                io[ch][i] = io[ch][i] * dryGain + echo * wetGain;
        }
    }

    void reset() override
    {
        fTape.clear();
        fRecordHead.reset();
        fTone.reset();
        fHighPass.reset();
        fSnap = true;
    }

private:
    // Feedback's gain round the loop: the knob as it says up to 70%, then rising past what a pass loses (from about 88%
    // the echo feeds itself), as these machines' Intensity knobs do. (It used to stop at 1, less the losses: with one
    // head even 100% died away.) Several heads add up where their echoes meet in step, so each gets less of it, or the
    // echo would feed itself from the middle of the knob on.
    void updateLoop()
    {
        const float over = std::max(0.0f, (fKnob - 0.7f) / 0.3f);
        fFeedback.setTarget((fKnob + 0.4f * over * over) * std::pow(static_cast<float>(fHeadCount), -0.25f));
    }

    void updateTime()
    {
        const double ms = echoMs(kTapeEchoBlockDescriptor.params[kTapeParamTime], fTimeMs, fSync, fBpm,
                                 fSync ? kTapeSyncMaxMs : kTapeMaxHeadMs);
        fSpeedTarget = 1000.0 / (ms * fSampleRate);
        const double faster = std::clamp(kWowReferenceMs / ms, 0.5, 2.0);
        fWowLfo.setRate(kWowHz * faster);
        fFlutterLfo.setRate(kFlutterHz * faster);
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 300.0f;
    bool fSync = false;
    float fKnob = 0.4f;
    int fHeadCount = 1;
    float fWow = 0.3f, fWander = 0.3f;
    // the tape's speed, in lengths to the first head per sample
    double fSpeed = 1e-4, fSpeedTarget = 1e-4, fMotor = 1.0;
    Tape fTape;
    Oversampler4x fRecordHead;
    RepeatTone fTone;
    OnePole fHighPass;
    Lfo fWowLfo, fFlutterLfo;
    RandomLfo fDrift;
    Smoother fFeedback, fMix, fDrive, fHeadGains[Tape::kHeads];
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr float kDbPerLog2 = 6.0205999f;
constexpr double kDuckLowCutHz = 20.0;
constexpr double kDuckHoldMs = 25.0;  // longer than half a period of the lowest string: the level doesn't fall between its peaks
constexpr float kDuckKneeDb = 6.0f;   // over the threshold by this much, the repeats are fully down
constexpr double kDuckAttackMs = 8.0;

class DuckingDelayBlock : public Block {
public:
    DuckingDelayBlock()
    {
        fFeedback.snap(0.4f);
        fMix.snap(0.35f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].prepare(static_cast<size_t>(std::ceil((kDelayMaxSeconds * 1.002 + 0.01) * sampleRate)));
            fTone[ch].prepare(sampleRate, kDuckLowCutHz);
        }
        fTime.prepare(sampleRate);
        fFeedback.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fLevel.setWindow(sampleRate, kDuckHoldMs);
        fAttack = EnvelopeFollower::coef(sampleRate, kDuckAttackMs);
        updateTime();
        updateRelease();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kDuckParamTime:
            fTimeMs = value;
            updateTime();
            break;
        case kDuckParamSync:
            fSync = value >= 0.5f;
            updateTime();
            break;
        case kDuckParamFeedback: fFeedback.setTarget(value / 100.0f); break;
        case kDuckParamMix:      fMix.setTarget(value / 100.0f); break;
        case kDuckParamTone:
            for (RepeatTone& tone : fTone)
                tone.setTone(value);
            break;
        case kDuckParamThreshold: fThresholdDb = value; break;
        case kDuckParamDuck:      fDuckDb = value; break;
        case kDuckParamRelease:
            fReleaseMs = value;
            updateRelease();
            break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateTime();
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fTime.snap();
            fFeedback.snap(fFeedback.target());
            fMix.snap(fMix.target());
            for (RepeatTone& tone : fTone)
                tone.snap();
        }
        const double maxDelay = static_cast<double>(fLines[0].capacity() - 4);
        float maxDuck = 0.0f;
        for (uint32_t i = 0; i < frames; ++i)
        {
            fTime.advance();
            const float feedback = fFeedback.next();
            const float mix = fMix.next();

            float peak = std::fabs(io[0][i]);
            if (numChannels > 1)
                peak = std::max(peak, std::fabs(io[1][i]));
            const float level = fLevel.process(peak);
            const float levelDb = level > 1e-7f ? kDbPerLog2 * std::log2(level) : -140.0f;
            // full ducking kDuckKneeDb over the threshold, eased in from the threshold. It moves in dB: Release takes
            // as long after a loud note as after a soft one (falling with the level, it took 85 ms or 780)
            const float wanted = fDuckDb * std::clamp((levelDb - fThresholdDb) / kDuckKneeDb, 0.0f, 1.0f);
            fDuck = wanted + (fDuck - wanted) * (wanted > fDuck ? fAttack : fRelease);
            maxDuck = std::max(maxDuck, fDuck);
            const float duckGain = std::exp2(-fDuck / kDbPerLog2);

            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix) * duckGain;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                const float wet = fTime.read([&](double at) { return fLines[ch].readFractional(std::min(at, maxDelay)); });
                fLines[ch].write(x + limitFeedback(fTone[ch].process(wet) * feedback));
                io[ch][i] = x * dryGain + wet * wetGain;
            }
        }
        fMeter = maxDuck;
    }

    float meter() const override { return fMeter; }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fTone[ch].reset();
        }
        fLevel.reset();
        fDuck = 0.0f;
        fMeter = 0.0f;
        fSnap = true;
    }

private:
    void updateTime()
    {
        fTime.setMs(echoMs(kDuckingDelayBlockDescriptor.params[kDuckParamTime], fTimeMs, fSync, fBpm, kDelayMaxSeconds * 1000.0));
    }

    // Release is how long the repeats take to within a tenth of full level
    void updateRelease() { fRelease = EnvelopeFollower::coef(fSampleRate, fReleaseMs / 2.3); }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 400.0f;
    bool fSync = false;
    float fThresholdDb = -40.0f;
    float fDuckDb = 15.0f;
    float fReleaseMs = 300.0f;
    float fAttack = 0.0f, fRelease = 0.0f;
    float fDuck = 0.0f; // dB
    float fMeter = 0.0f;
    DelayLine fLines[2];
    DelayTime fTime;
    RepeatTone fTone[2];
    PeakHold fLevel;
    Smoother fFeedback, fMix;
    bool fSnap = true;
};

} // namespace

int tapeHeadsMask(int choice)
{
    return kHeadMasks[std::clamp(choice, 0, kHeadChoices - 1)];
}

const BlockDescriptor kTapeEchoBlockDescriptor = {
    "tapeecho",
    "Tape Echo",
    Category::Delay,
    kTapeParamCount,
    {
        ParamSpec { "Time", "ms", 40.0f, static_cast<float>(kTapeMaxHeadMs), 300.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 800.0f, 20000.0f, 3500.0f, ParamScale::Log },
        ParamSpec { "Wow", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Heads", "", 0.0f, static_cast<float>(kHeadChoices - 1), 0.0f, ParamScale::Choice, kHeadNames },
    },
    [] { return std::unique_ptr<Block>(new TapeEchoBlock()); },
    kTapeParamSync,
    kTapeParamTime,
    false,
};

const BlockDescriptor kDuckingDelayBlockDescriptor = {
    "duckdelay",
    "Ducking Delay",
    Category::Delay,
    kDuckParamCount,
    {
        ParamSpec { "Time", "ms", 1.0f, 2000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 500.0f, 20000.0f, 6000.0f, ParamScale::Log },
        ParamSpec { "Threshold", "dB", -60.0f, 0.0f, -40.0f, ParamScale::Linear },
        ParamSpec { "Duck", "dB", 0.0f, 30.0f, 15.0f, ParamScale::Linear },
        ParamSpec { "Release", "ms", 50.0f, 2000.0f, 300.0f, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new DuckingDelayBlock()); },
    kDuckParamSync,
    kDuckParamTime,
    false,
    "Ducking",
    30.0f,
};

} // namespace lunarrig
