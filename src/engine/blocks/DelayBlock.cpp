// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/DelayBlock.hpp"

#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kModeNames[] = { "Mono", "Stereo", "Ping-Pong" };

constexpr float kMinDelayMs = 1.0f;
constexpr float kMaxDelayMs = 2000.0f;
constexpr double kModRateHz = 0.6;
constexpr double kModMaxMs = 3.0;
constexpr double kSpreadMaxMs = 50.0;
constexpr double kLowCutHz = 20.0; // (40 Hz until 2026-12-25: a 5-string's low B lost 6 dB more than Feedback, every repeat)

class DelayBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        const size_t maxDelay = static_cast<size_t>(
            std::ceil((kDelayMaxSeconds * 1.002 + (kModMaxMs + kSpreadMaxMs + 10.0) / 1000.0) * sampleRate));
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].prepare(maxDelay);
            fTone[ch].prepare(sampleRate, kLowCutHz);
        }
        fTime.prepare(sampleRate);
        fMode.prepare(sampleRate);
        fSpread.prepare(sampleRate, 0.05);
        fMod.prepare(sampleRate, 0.05);
        fMix.prepare(sampleRate);
        fFeedback.prepare(sampleRate);
        fLfo[0].prepare(sampleRate, kModRateHz, 0.0);
        fLfo[1].prepare(sampleRate, kModRateHz, M_PI / 2.0);
        updateTimes();
        fSnap = true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kDelayParamTime:     fTimeMs = value; break;
        case kDelayParamSync:     fSync = value >= 0.5f; break;
        case kDelayParamFeedback: fFeedback.setTarget(value / 100.0f); return;
        case kDelayParamMix:      fMix.setTarget(value / 100.0f); return;
        case kDelayParamTone:
            for (RepeatTone& tone : fTone)
                tone.setTone(value);
            return;
        case kDelayParamMode:   fMode.want(std::clamp(static_cast<int>(value), 0, 2)); return;
        case kDelayParamSpread: fSpreadMs = value; break;
        case kDelayParamMod:    fModDepth = value / 100.0f; break;
        }
        updateTimes();
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateTimes();
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            // first buffer after prepare()/reset(): start at the parameter values instead of gliding to them
            fSnap = false;
            fTime.snap();
            fMode.snap();
            for (Smoother* s : { &fSpread, &fMod, &fMix, &fFeedback })
                s->snap(s->target());
            for (RepeatTone& tone : fTone)
                tone.snap();
        }

        const double maxDelay = static_cast<double>(fLines[0].capacity() - 4);

        for (uint32_t i = 0; i < frames; ++i)
        {
            const float mix = fMix.next();
            const float feedback = fFeedback.next();
            const float dryGain = dryGainForMix(mix);
            const float wetGain = wetGainForMix(mix);
            const double depth = fMod.next();
            const double spread = fSpread.next();
            fTime.advance();

            double mod[2];
            for (int ch = 0; ch < 2; ++ch)
                mod[ch] = (1.0 + fLfo[ch].next()) * 0.5 * depth;
            // a line's sound one Time ago (and `more` samples, for the right side's Spread)
            auto echo = [&](int ch, double more) {
                return fTime.read([&](double at) {
                    return fLines[ch].readFractional(std::clamp(at + mod[ch] + more, 1.0, maxDelay));
                });
            };
            const float loopL = echo(0, 0.0);

            if (numChannels == 1)
            {
                const float x = io[0][i];
                fLines[0].write(x + limitFeedback(fTone[0].process(loopL) * feedback));
                io[0][i] = x * dryGain + loopL * wetGain;
                continue;
            }

            const float inL = io[0][i];
            const float inR = io[1][i];
            // (a change of mode moves what's recorded and what's heard from side to side: both dip meanwhile)
            const float up = fMode.next();
            const float wet = wetGain * up;
            const auto mode = static_cast<DelayMode>(fMode.value());
            if (mode == DelayMode::Mono)
            {
                // one echo, in the middle (two lines wavering apart, added together, comb the sound); both lines get
                // it, for a change of mode
                const float x = 0.5f * (inL + inR);
                const float again = limitFeedback(fTone[0].process(loopL) * feedback);
                fTone[1].process(loopL);
                fLines[0].write((x + again) * up);
                fLines[1].write((x + again) * up);
                io[0][i] = inL * dryGain + loopL * wet;
                io[1][i] = inR * dryGain + loopL * wet;
                continue;
            }

            // Spread is where the right side is heard from, not how long its loop is: the sides stay that far apart
            // and both repeat in time (in the loop, each repeat would drift further off the beat)
            const float loopR = echo(1, 0.0);
            const float outR = spread > 0.0 ? echo(1, spread) : loopR;
            const float againL = limitFeedback(fTone[0].process(loopL) * feedback);
            const float againR = limitFeedback(fTone[1].process(loopR) * feedback);
            if (mode == DelayMode::Stereo)
            {
                fLines[0].write((inL + againL) * up);
                fLines[1].write((inR + againR) * up);
            }
            else
            {
                // Ping-Pong: the input enters on the left; repeats bounce left -> right -> left
                fLines[0].write((0.5f * (inL + inR) + againR) * up);
                fLines[1].write(againL * up);
            }
            io[0][i] = inL * dryGain + loopL * wet;
            io[1][i] = inR * dryGain + outR * wet;
        }
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fTone[ch].reset();
        }
        fSnap = true;
    }

private:
    void updateTimes()
    {
        fTime.setMs(echoMs(kDelayBlockDescriptor.params[kDelayParamTime], fTimeMs, fSync, fBpm, kDelayMaxSeconds * 1000.0));
        fSpread.setTarget(static_cast<float>(fSpreadMs / 1000.0 * fSampleRate));
        fMod.setTarget(static_cast<float>(fModDepth * kModMaxMs / 1000.0 * fSampleRate));
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    DelayLine fLines[2];
    DelayTime fTime;
    Switchover fMode;
    RepeatTone fTone[2];
    Smoother fSpread, fMod, fMix, fFeedback; // the first two in samples
    SineLfo fLfo[2];

    float fTimeMs = 400.0f;
    bool fSync = false;
    float fSpreadMs = 0.0f;
    float fModDepth = 0.0f;
    bool fSnap = true;
};

} // namespace

int delayNoteIndex(float normalizedTime)
{
    // the top of the knob is the longest note, like the unsynced time
    return timeNoteIndex(normalizedTime);
}

const char* delayNoteName(int index)
{
    return noteName(index);
}

double delayNoteBeats(int index)
{
    return noteBeats(index);
}

const BlockDescriptor kDelayBlockDescriptor = {
    "delay",
    "Delay",
    Category::Delay,
    kDelayParamCount,
    {
        ParamSpec { "Time", "ms", kMinDelayMs, kMaxDelayMs, 400.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 500.0f, 20000.0f, 6000.0f, ParamScale::Log },
        ParamSpec { "Mode", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kModeNames },
        ParamSpec { "Spread", "ms", 0.0f, 50.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mod", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new DelayBlock()); },
    kDelayParamSync,
    kDelayParamTime,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    false,
    true, // stereo: its Stereo and Ping-Pong modes spread a Mono chain too
};

} // namespace lunarrig
