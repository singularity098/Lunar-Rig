// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/DoppelgangerBlock.hpp"

#include "engine/blocks/DelayBlock.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kOrderNames[] = { "Flange 1st", "Chorus 1st" };
constexpr const char* kVoiceNames[] = { "1 Voice", "2 Voices", "3 Voices" };

constexpr float kMinTimeMs = 1.0f;
constexpr float kMaxTimeMs = 2000.0f;
constexpr double kLowCutHz = 20.0;

constexpr double kFlangeMinMs = 0.25;   // the closest the flanger gets
constexpr double kFlangeSweepMs = 5.0;  // sweep at 100% depth
constexpr double kChorusBaseMs = 10.0;
constexpr double kChorusSweepMs = 8.0;
constexpr int kMaxVoices = 3;

// How the echoes are made, for feedback g and delay T:
//
//   s(t) = x(t) + g F B(t)               one clean line repeating at 2T
//   A(t) = s(t - T)                      = x(t-T) + g² F² x(t-3T) + ...        (odd echoes)
//   B(t) = g F s(t - 2T)                 = g F x(t-2T) + g³ F³ x(t-4T) + ...   (even echoes)
//
// F is the tone filter, once per repeat. The two streams are the Delay block's echoes (the first at full level, each
// one after it g times the last), split by parity, so each stream goes through its own effect outside the loop: every
// echo gets exactly one. (Until 2026-12-25 the first came out at g already: 7 dB down at the default Feedback.)
class DoppelgangerBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        const size_t maxDelay = static_cast<size_t>(std::ceil((2.0 * kDelayMaxSeconds * 1.002 + 0.06) * sampleRate));
        const size_t flangeMax =
            static_cast<size_t>(std::ceil((kFlangeMinMs + kFlangeSweepMs + 2.0) / 1000.0 * sampleRate));
        const size_t chorusMax =
            static_cast<size_t>(std::ceil((kChorusBaseMs + kChorusSweepMs + 2.0) / 1000.0 * sampleRate));
        for (Channel& c : fChannels)
        {
            c.line.prepare(maxDelay);
            c.flanger.prepare(flangeMax);
            c.chorus.prepare(chorusMax);
            for (RepeatTone& tone : c.tone)
                tone.prepare(sampleRate, kLowCutHz);
        }
        fTime.prepare(sampleRate, 2.0);
        fOrder.prepare(sampleRate);
        fVoices.prepare(sampleRate);
        fWidth.prepare(sampleRate, 0.05);
        for (Smoother* s : { &fMix, &fFeedback, &fFlangeDepth, &fFlangeRegen, &fFlangeMix, &fChorusDepth, &fChorusMix,
                             &fBounce })
            s->prepare(sampleRate);
        fFlangeLfo.prepare(sampleRate, fFlangeRate);
        fChorusLfo.prepare(sampleRate, fChorusRate);
        updateOffsets();
        updateTargets();
        fSnap = true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kDoppelParamTime:
            fTimeMs = value;
            break;
        case kDoppelParamSync:
            fSync = value >= 0.5f;
            break;
        case kDoppelParamFeedback:
            fFeedbackValue = value / 100.0f;
            break;
        case kDoppelParamMix:
            fMixValue = value / 100.0f;
            break;
        case kDoppelParamTone:
            for (Channel& c : fChannels)
                for (RepeatTone& tone : c.tone)
                    tone.setTone(value);
            break;
        case kDoppelParamOrder:
            fOrder.setTarget(static_cast<int>(value) == static_cast<int>(DoppelgangerOrder::ChorusFirst) ? 1.0f : 0.0f);
            break;
        case kDoppelParamFlangeRate:
            fFlangeRate = value;
            fFlangeLfo.setRate(fSampleRate, value);
            break;
        case kDoppelParamFlangeDepth:
            fFlangeDepthValue = value / 100.0f;
            break;
        case kDoppelParamFlangeRegen:
            fFlangeRegenValue = value / 100.0f;
            break;
        case kDoppelParamFlangeMix:
            fFlangeMixValue = value / 100.0f;
            break;
        case kDoppelParamChorusRate:
            fChorusRate = value;
            fChorusLfo.setRate(fSampleRate, value);
            break;
        case kDoppelParamChorusDepth:
            fChorusDepthValue = value / 100.0f;
            break;
        case kDoppelParamChorusVoices:
            fVoices.want(std::clamp(static_cast<int>(value), 1, kMaxVoices));
            break;
        case kDoppelParamChorusMix:
            fChorusMixValue = value / 100.0f;
            break;
        case kDoppelParamWidth:
            fWidth.setTarget(value / 100.0f);
            break;
        case kDoppelParamBounce:
            fBounceValue = value / 100.0f;
            break;
        }
        updateTargets();
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateTargets();
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            // first buffer after prepare()/reset(): start at the parameter values instead of gliding to them
            fSnap = false;
            fTime.snap();
            fVoices.snap();
            fWidth.snap(fWidth.target());
            updateOffsets();
            for (Channel& c : fChannels)
                for (RepeatTone& tone : c.tone)
                    tone.snap();
            for (Smoother* s : { &fOrder, &fMix, &fFeedback, &fFlangeDepth, &fFlangeRegen, &fFlangeMix, &fChorusDepth,
                                 &fChorusMix, &fBounce })
                s->snap(s->target());
        }

        const double maxDelay = static_cast<double>(fChannels[0].line.capacity() - 4);
        const float flangeMin = static_cast<float>(kFlangeMinMs / 1000.0 * fSampleRate);
        const float flangeSweep = static_cast<float>(kFlangeSweepMs / 1000.0 * fSampleRate);
        const float chorusBase = static_cast<float>(kChorusBaseMs / 1000.0 * fSampleRate);
        const float chorusSweep = static_cast<float>(kChorusSweepMs / 1000.0 * fSampleRate);
        const uint32_t channels = std::min<uint32_t>(numChannels, 2);

        for (uint32_t i = 0; i < frames; ++i)
        {
            const float mix = fMix.next();
            const float g = fFeedback.next();
            const float dryGain = dryGainForMix(mix);
            const float wetGain = wetGainForMix(mix);
            fTime.advance();
            const float flangeDepth = fFlangeDepth.next();
            const float regen = fFlangeRegen.next();
            const float flangeMix = fFlangeMix.next();
            const float chorusDepth = fChorusDepth.next();
            const float chorusMix = fChorusMix.next();
            const float bounce = channels == 2 ? fBounce.next() : 0.0f;
            fFlangeLfo.next();
            fChorusLfo.next();
            const float chorusFirst = fOrder.next();
            const int before = fVoices.value();
            const float voicesUp = fVoices.next();
            const int voiceCount = fVoices.value();
            if (fWidth.advance() || voiceCount != before)
                updateOffsets();
            // what brings each effect's sound back to the level of a plain echo: a comb with regeneration r adds up to
            // (2 - r^2) / (1 - r^2) of the power that goes in, N voices and the echo itself to 1 + 1/N
            const float flangeLevel = std::sqrt((1.0f - regen * regen) / (2.0f - regen * regen));
            const float voiceGain = 1.0f / static_cast<float>(voiceCount);
            const float chorusLevel = std::sqrt(1.0f / (1.0f + voiceGain));

            for (uint32_t ch = 0; ch < channels; ++ch)
            {
                Channel& c = fChannels[ch];
                const float x = io[ch][i];

                // the two echo streams
                const float odd = fTime.read([&](double at) { return c.line.readFractional(std::min(at, maxDelay)); });
                const float second = fTime.read([&](double at) { return c.line.readFractional(std::min(2.0 * at, maxDelay)); });
                const float even = g * c.tone[0].process(second);
                c.line.write(x + limitFeedback(g * c.tone[1].process(even)));

                // flanger
                const float flangeIn = odd + chorusFirst * (even - odd);
                const float flangeLfo = fFlangeLfo.shifted(fFlangeOffset[ch][0], fFlangeOffset[ch][1]);
                const float flangeDelay = flangeMin + (1.0f + flangeLfo) * 0.5f * flangeDepth * flangeSweep;
                const float flangeTap = c.flanger.readFractional(std::max(flangeDelay, 1.0f));
                c.flanger.write(flangeIn + limitFeedback(regen * flangeTap));
                const float flanged = flangeLevel * (flangeIn + flangeTap);
                const float flangeOut = flangeIn + flangeMix * (flanged - flangeIn);

                // chorus
                const float chorusIn = even + chorusFirst * (odd - even);
                float voices = 0.0f;
                for (int v = 0; v < voiceCount; ++v)
                {
                    const float lfo = fChorusLfo.shifted(fChorusOffset[ch][v][0], fChorusOffset[ch][v][1]);
                    voices += c.chorus.readFractional(chorusBase + (1.0f + lfo) * 0.5f * chorusDepth * chorusSweep);
                }
                c.chorus.write(chorusIn);
                const float chorused = chorusLevel * (chorusIn + voices * voiceGain * voicesUp);
                const float chorusOut = chorusIn + chorusMix * (chorused - chorusIn);

                // Bounce: flanged echoes lean left and chorused ones right
                const float flangeGain = ch == 0 ? 1.0f : 1.0f - bounce;
                const float chorusGain = ch == 0 ? 1.0f - bounce : 1.0f;
                const float wet = flangeOut * flangeGain + chorusOut * chorusGain;
                io[ch][i] = x * dryGain + wet * wetGain;
            }
        }
    }

    void reset() override
    {
        for (Channel& c : fChannels)
        {
            c.line.reset();
            c.flanger.reset();
            c.chorus.reset();
            for (RepeatTone& tone : c.tone)
                tone.reset();
        }
        fSnap = true;
    }

private:
    struct Channel {
        DelayLine line, flanger, chorus;
        RepeatTone tone[2]; // one per repeat: to the even echoes, and from them round again
    };

    // LFO phase offsets: the right side is shifted by Width (up to 180° for the flanger, 90° for the chorus);
    // chorus voices are spread evenly around the cycle
    void updateOffsets()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            const double side = ch == 1 ? fWidth.value() : 0.0;
            const double flange = side * M_PI;
            fFlangeOffset[ch][0] = static_cast<float>(std::cos(flange));
            fFlangeOffset[ch][1] = static_cast<float>(std::sin(flange));
            for (int v = 0; v < kMaxVoices; ++v)
            {
                const double phase = 2.0 * M_PI * v / std::max(1, fVoices.value()) + side * M_PI / 2.0;
                fChorusOffset[ch][v][0] = static_cast<float>(std::cos(phase));
                fChorusOffset[ch][v][1] = static_cast<float>(std::sin(phase));
            }
        }
    }

    void updateTargets()
    {
        fTime.setMs(echoMs(kDoppelgangerBlockDescriptor.params[kDoppelParamTime], fTimeMs, fSync, fBpm, kDelayMaxSeconds * 1000.0));
        fMix.setTarget(fMixValue);
        fFeedback.setTarget(fFeedbackValue);
        fFlangeDepth.setTarget(fFlangeDepthValue);
        fFlangeRegen.setTarget(fFlangeRegenValue);
        fFlangeMix.setTarget(fFlangeMixValue);
        fChorusDepth.setTarget(fChorusDepthValue);
        fChorusMix.setTarget(fChorusMixValue);
        fBounce.setTarget(fBounceValue);
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    Channel fChannels[2];
    DelayTime fTime;
    Switchover fVoices;
    Smoother fWidth, fOrder, fMix, fFeedback, fFlangeDepth, fFlangeRegen, fFlangeMix, fChorusDepth, fChorusMix, fBounce;
    SineLfo fFlangeLfo, fChorusLfo;
    float fFlangeOffset[2][2] = { { 1.0f, 0.0f }, { 1.0f, 0.0f } };
    float fChorusOffset[2][kMaxVoices][2] {};

    float fTimeMs = 450.0f;
    bool fSync = false;
    float fFeedbackValue = 0.45f;
    float fMixValue = 0.35f;
    float fFlangeRate = 0.25f;
    float fFlangeDepthValue = 0.7f;
    float fFlangeRegenValue = 0.7f;
    float fFlangeMixValue = 1.0f;
    float fChorusRate = 0.8f;
    float fChorusDepthValue = 0.6f;
    float fChorusMixValue = 1.0f;
    float fBounceValue = 0.0f;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kDoppelgangerBlockDescriptor = {
    "doppelganger",
    "Doppelganger Delay",
    Category::Delay,
    kDoppelParamCount,
    {
        ParamSpec { "Time", "ms", kMinTimeMs, kMaxTimeMs, 450.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 45.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 500.0f, 20000.0f, 7000.0f, ParamScale::Log },
        ParamSpec { "Order", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kOrderNames },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Bounce", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Flange Rate", "Hz", 0.05f, 5.0f, 0.25f, ParamScale::Log },
        ParamSpec { "Flange Depth", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Flange Regen", "%", -95.0f, 95.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Flange Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Chorus Rate", "Hz", 0.05f, 5.0f, 0.8f, ParamScale::Log },
        ParamSpec { "Chorus Depth", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Voices", "", 1.0f, 3.0f, 3.0f, ParamScale::Choice, kVoiceNames },
        ParamSpec { "Chorus Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new DoppelgangerBlock()); },
    kDoppelParamSync,
    kDoppelParamTime,
    false,
};

} // namespace lunarrig
