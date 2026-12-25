// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/CloudBlocks.hpp"

#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/ModVoices.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

// xorshift32, for the grains' and voices' randomness (deterministic per block)
class Random {
public:
    explicit Random(uint32_t seed) : fState(seed ? seed : 1u) {}

    // 0..1
    float next()
    {
        fState ^= fState << 13;
        fState ^= fState >> 17;
        fState ^= fState << 5;
        return static_cast<float>(fState >> 8) / 16777216.0f;
    }

private:
    uint32_t fState;
};

constexpr const char* kGrainPitchNames[] = { "0", "+12", "-12", "+/-12", "+7", "Oct + 5th", "Random" };
constexpr double kGrainBufferSeconds = 2.5;
constexpr int kMaxGrains = 32;
constexpr double kGrainEdgeMs = 3.0;     // the fade of a grain that would run into the newest sound, or off the oldest
constexpr double kGrainFreezeMs = 5.0;   // the recording fades out and in over this at a Freeze
constexpr double kGrainTogetherMs = 5.0; // grains scattered over less than this mostly add up in step

class GrainCloudBlock : public Block {
public:
    GrainCloudBlock() { fMix.snap(0.5f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        fFeedback.prepare(sampleRate);
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].prepare(static_cast<size_t>(kGrainBufferSeconds * sampleRate));
            // round and round, shifted down it would pile up as rumble, shifted up as hiss
            fLoop[ch].prepare(sampleRate, 40.0);
            fLoop[ch].setTone(12000.0f);
        }
        fEdge = kGrainEdgeMs / 1000.0 * sampleRate;
        fFreezeStep = static_cast<float>(1000.0 / (kGrainFreezeMs * sampleRate));
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kGrainParamSize:     fSizeMs = value; break;
        case kGrainParamDensity:
            fDensity = value;
            // (turned up from a few a second, the next one was still seconds away)
            fUntilNext = std::min(fUntilNext, static_cast<int>(1.5 * interval()));
            break;
        case kGrainParamDelay:    fDelayMs = value; break;
        case kGrainParamSpray:    fSprayMs = value; break;
        case kGrainParamPitch:    fPitch = std::clamp(static_cast<int>(value), 0, 6); break;
        case kGrainParamReverse:  fReverse = value / 100.0f; break;
        case kGrainParamFeedback: fFeedback.setTarget(std::min(0.9f, value / 100.0f)); break;
        case kGrainParamWidth:    fWidth = value / 100.0f; break;
        case kGrainParamFreeze:   fFreeze = value >= 0.5f; break;
        case kGrainParamMix:      fMix.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fFeedback.snap(fFeedback.target());
            fRecording = fFreeze ? 0.0f : 1.0f;
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            // Freeze: the recording fades out, then stands still; it fades in again after (cut off, the seam it left
            // clicked in every grain that crossed it)
            fRecording = std::clamp(fRecording + (fFreeze ? -fFreezeStep : fFreezeStep), 0.0f, 1.0f);
            const bool records = fRecording > 0.0f;
            if (--fUntilNext <= 0)
            {
                spawn(records);
                // the next grain: on average 1/density away, give or take half of that
                fUntilNext = static_cast<int>(interval() * (0.5 + fRandom.next()));
            }
            float out[2] = { 0.0f, 0.0f };
            const double moves = records ? 1.0 : 0.0;
            for (Grain& grain : fGrains)
                if (grain.left > 0)
                    play(grain, moves, numChannels, out);
            const float mix = fMix.next();
            const float feedback = fFeedback.next();
            const float dry = dryGainForMix(mix), wet = wetGainForMix(mix);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                const float cloud = numChannels > 1 ? out[ch] : 0.5f * (out[0] + out[1]);
                const float again = limitFeedback(fLoop[ch].process(cloud * feedback));
                if (records)
                    fLines[ch].write((x + again) * fRecording);
                io[ch][i] = x * dry + cloud * wet;
            }
        }
    }

    void reset() override
    {
        for (DelayLine& line : fLines)
            line.reset();
        for (RepeatTone& loop : fLoop)
            loop.reset();
        for (Grain& grain : fGrains)
            grain.left = 0;
        fUntilNext = 0;
        fSnap = true;
    }

private:
    struct Grain {
        double delay = 1.0; // samples behind the write head
        double step = 1.0;  // how far the read moves per sample (negative: backwards)
        int left = 0;
        double turn = 0.0, cosine = 1.0, before = 1.0; // the Hann window's cosine, by recurrence
        float gain[2] = { 0.7f, 0.7f };
    };

    double interval() const { return fSampleRate / std::max(0.5f, fDensity); }

    void play(Grain& grain, double moves, uint32_t numChannels, float* out)
    {
        float w = static_cast<float>(0.5 - 0.5 * grain.cosine);
        const double next = grain.turn * grain.cosine - grain.before;
        grain.before = grain.cosine;
        grain.cosine = next;
        // a Freeze (or its end) changes how fast it nears the newest sound, or the oldest: it fades out before it's there
        const double nears = grain.step - moves;
        const double room = nears > 0.0 ? grain.delay - 2.0 : static_cast<double>(fLines[0].capacity()) - 4.0 - grain.delay;
        const double speed = std::fabs(nears);
        if (room < speed * std::min<double>(fEdge, grain.left))
            w *= static_cast<float>(std::max(0.0, room / (speed * fEdge)));
        for (int ch = 0; ch < 2; ++ch)
            out[ch] += fLines[numChannels > 1 ? ch : 0].readFractional(std::max(1.0, grain.delay)) * w * grain.gain[ch];
        grain.delay -= nears;
        --grain.left;
        if (room <= 0.0 && speed > 0.0)
            grain.left = 0;
    }

    double pitchRatio()
    {
        static constexpr int kRandom[] = { -12, -5, 0, 7, 12 };
        int semitones = 0;
        const float r = fRandom.next();
        switch (fPitch)
        {
        case 1: semitones = 12; break;
        case 2: semitones = -12; break;
        case 3: semitones = r < 0.5f ? 12 : -12; break;
        case 4: semitones = 7; break;
        case 5: semitones = r < 0.34f ? 0 : (r < 0.67f ? 7 : 12); break;
        case 6: semitones = kRandom[std::min(4, static_cast<int>(r * 5.0f))]; break;
        default: break;
        }
        return std::exp2(semitones / 12.0);
    }

    // What keeps the cloud about as loud as the input. About density x size grains sound at once, unrelated to each other
    // when they're scattered: their powers add up (a Hann window's is 3/8). Unshifted grains from nearly the same
    // moment add up in step instead. Few and far between, each is a little over the input's level at most.
    float level() const
    {
        const float overlap = std::min<float>(fDensity * fSizeMs / 1000.0f, kMaxGrains);
        const float together = fPitch == 0 ? (1.0f - fReverse) * std::max(0.0f, 1.0f - fSprayMs / static_cast<float>(kGrainTogetherMs)) : 0.0f;
        const float apart = std::sqrt(0.375f * overlap);
        return 1.0f / std::max(0.84f, apart + (0.5f * overlap - apart) * together);
    }

    void spawn(bool records)
    {
        Grain* grain = nullptr;
        for (Grain& g : fGrains)
            if (g.left <= 0)
            {
                grain = &g;
                break;
            }
        if (grain == nullptr)
            return;
        const auto length = std::max(16, static_cast<int>(fSizeMs / 1000.0f * fSampleRate));
        const bool reverse = fRandom.next() < fReverse;
        const double ratio = pitchRatio();
        grain->step = reverse ? -ratio : ratio;
        grain->left = length;
        const double turn = 2.0 * M_PI / length;
        grain->turn = 2.0 * std::cos(turn);
        grain->cosine = 1.0;
        grain->before = std::cos(turn);
        // far enough back that a faster read never catches the write head (frozen: nothing new is written)
        const double travel = (grain->step - (records ? 1.0 : 0.0)) * length;
        const double sprayed = (fDelayMs + fSprayMs * fRandom.next()) / 1000.0 * fSampleRate;
        const double capacity = static_cast<double>(fLines[0].capacity()) - 4.0;
        double start = sprayed + std::max(0.0, travel) + 2.0;
        // backwards grains read further back as they go: keep them inside the buffer
        start = std::max(2.0, std::min(start, capacity - std::max(0.0, -travel)));
        // (unshifted, a grain on whole samples is an exact copy)
        grain->delay = ratio == 1.0 ? std::ceil(start) : start;
        const float pan = (fRandom.next() * 2.0f - 1.0f) * fWidth;
        const float gain = level();
        grain->gain[0] = gain * std::sqrt(1.0f - pan);
        grain->gain[1] = gain * std::sqrt(1.0f + pan);
    }

    double fSampleRate = 48000.0;
    float fSizeMs = 80.0f, fDensity = 15.0f, fDelayMs = 50.0f, fSprayMs = 300.0f;
    int fPitch = 0;
    float fReverse = 0.2f, fWidth = 0.8f;
    bool fFreeze = false;
    float fRecording = 1.0f, fFreezeStep = 0.004f;
    double fEdge = 144.0;
    Smoother fMix, fFeedback;
    DelayLine fLines[2];
    RepeatTone fLoop[2];
    std::array<Grain, kMaxGrains> fGrains;
    int fUntilNext = 0;
    Random fRandom { 0x9e3779b9u };
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kSwarmVoiceNames[] = { "4", "8", "12", "16" };
constexpr int kMaxSwarm = 16;
constexpr double kMaxSpreadMs = 40.0;
constexpr double kMaxWanderMs = 20.0;  // the furthest a voice's delay strays each way
constexpr int kSwarmTick = 16;         // samples between a voice's updates; its delay and level glide in between
// How steeply a RandomLfo of 1 Hz and height 1 climbs when it climbs fast (twice its average slope, rms)
constexpr double kWanderSlope = 1.9;

class SwarmBlock : public Block {
public:
    SwarmBlock()
    {
        fMix.snap(0.5f);
        fTone.set(6000.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        fTone.prepare(sampleRate);
        fLine.prepare(static_cast<size_t>((kMaxSpreadMs + 2.0 * kMaxWanderMs + 1.0) / 1000.0 * sampleRate) + 8);
        fFollow = static_cast<float>(1.0 - std::exp(-kSwarmTick / (0.03 * sampleRate)));
        Random random(0x5eed1234u);
        for (int v = 0; v < kMaxSwarm; ++v)
        {
            Voice& voice = fVoices[v];
            voice.place = (static_cast<float>(v) + 0.3f + 0.4f * random.next()) / kMaxSwarm;
            voice.wingHz = 25.0f + 85.0f * random.next();
            voice.wingPhase = random.next();
            voice.pan = (v % 2 == 0 ? -1.0f : 1.0f) * (0.3f + 0.7f * random.next());
            voice.drift.prepare(sampleRate / kSwarmTick, fSpeed, 0x1000u + 977u * static_cast<uint32_t>(v));
        }
        updateVoices();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSwarmParamVoices: fCount = 4 * (std::clamp(static_cast<int>(value), 0, 3) + 1); break;
        case kSwarmParamSpread: fSpreadMs = value; break;
        case kSwarmParamDrift:  fDriftCents = value; break;
        case kSwarmParamSpeed:  fSpeed = value; break;
        case kSwarmParamBuzz:   fBuzz = value / 100.0f; break;
        case kSwarmParamTone:   fTone.set(value); return;
        case kSwarmParamWidth:  fWidth = value / 100.0f; break;
        case kSwarmParamMix:    fMix.setTarget(value / 100.0f); return;
        }
        fUpdate = true;
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fUpdate)
            updateVoices();
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fTone.snap();
            fAt = 0;
            for (Voice& voice : fVoices)
            {
                voice.now = voice.wanted;
                moveVoice(voice);
                voice.delay += voice.delayStep * kSwarmTick;
                voice.left += voice.leftStep * kSwarmTick;
                voice.right += voice.rightStep * kSwarmTick;
            }
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (fAt == 0)
            {
                fAt = kSwarmTick;
                for (Voice& voice : fVoices)
                    moveVoice(voice);
            }
            --fAt;
            const float mono = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
            fLine.write(mono);
            float left = 0.0f, right = 0.0f;
            for (Voice& voice : fVoices)
            {
                if (voice.silent)
                    continue;
                voice.delay += voice.delayStep;
                voice.left += voice.leftStep;
                voice.right += voice.rightStep;
                const float y = fLine.readFractional(std::max(1.0f, voice.delay));
                left += y * voice.left;
                right += y * voice.right;
            }
            const float mix = fMix.next();
            const float dry = dryGainForMix(mix), wet = wetGainForMix(mix);
            fTone.next();
            left = fTone.process(0, left) * wet;
            right = fTone.process(1, right) * wet;
            if (numChannels == 1)
            {
                io[0][i] = io[0][i] * dry + 0.5f * (left + right);
            }
            else
            {
                io[0][i] = io[0][i] * dry + left;
                io[1][i] = io[1][i] * dry + right;
            }
        }
    }

    void reset() override
    {
        fLine.reset();
        fTone.reset();
        for (Voice& voice : fVoices)
        {
            voice.delay = voice.left = voice.right = 0.0f;
            voice.delayStep = voice.leftStep = voice.rightStep = 0.0f;
        }
        fSnap = true;
    }

private:
    // What the knobs make of a voice: its shortest delay and how far it strays from the middle of its range (samples),
    // and its level on each side and how much of it the wings take
    struct Shape {
        float base = 2.0f, wander = 0.0f, left = 0.0f, right = 0.0f, buzz = 0.0f;
    };

    struct Voice {
        float place = 0.5f; // where in the spread its delay sits
        float wingHz = 50.0f, wingPhase = 0.0f, pan = 0.0f;
        RandomLfo drift;
        Shape wanted, now; // now follows wanted, so turning a knob glides
        float delay = 0.0f, left = 0.0f, right = 0.0f;
        float delayStep = 0.0f, leftStep = 0.0f, rightStep = 0.0f;
        bool silent = false;
    };

    // Every kSwarmTick samples: where a voice's delay and levels go over the next ones
    void moveVoice(Voice& voice)
    {
        voice.now.base += (voice.wanted.base - voice.now.base) * fFollow;
        voice.now.wander += (voice.wanted.wander - voice.now.wander) * fFollow;
        voice.now.left += (voice.wanted.left - voice.now.left) * fFollow;
        voice.now.right += (voice.wanted.right - voice.now.right) * fFollow;
        voice.now.buzz += (voice.wanted.buzz - voice.now.buzz) * fFollow;
        const float drift = voice.drift.next();
        // the wings: a flutter in level, its rate wandering with the drift
        voice.wingPhase += voice.wingHz * (1.0f + 0.15f * drift) * static_cast<float>(kSwarmTick / fSampleRate);
        voice.wingPhase -= std::floor(voice.wingPhase);
        voice.silent = voice.now.left + voice.now.right < 1e-5f && voice.left + voice.right < 1e-5f;
        if (voice.silent)
            return;
        const float wing = 1.0f - voice.now.buzz * 0.5f * (1.0f + std::sin(6.2831853f * voice.wingPhase));
        constexpr float kStep = 1.0f / kSwarmTick;
        voice.delayStep = (voice.now.base + voice.now.wander * (1.0f + drift) - voice.delay) * kStep;
        voice.leftStep = (voice.now.left * wing - voice.left) * kStep;
        voice.rightStep = (voice.now.right * wing - voice.right) * kStep;
    }

    void updateVoices()
    {
        fUpdate = false;
        const double spread = std::min(kMaxSpreadMs, static_cast<double>(fSpreadMs)) / 1000.0 * fSampleRate;
        const double bend = std::exp2(fDriftCents / 1200.0) - 1.0;
        for (int v = 0; v < kMaxSwarm; ++v)
        {
            Voice& voice = fVoices[v];
            // each voice drifts at its own rate, around Speed, and far enough for it to bend by Drift
            const double hz = fSpeed * (0.6 + 0.8 * voice.place);
            voice.drift.setRate(fSampleRate / kSwarmTick, hz);
            voice.wanted.wander = static_cast<float>(
                std::min(kMaxWanderMs / 1000.0 * fSampleRate, bend * fSampleRate / (kWanderSlope * hz)));
            voice.wanted.base = static_cast<float>(2.0 + spread * voice.place);
            voice.wanted.buzz = fBuzz;
            const float gain = v < fCount ? 1.0f / std::sqrt(static_cast<float>(fCount)) : 0.0f;
            const float pan = voice.pan * fWidth;
            voice.wanted.left = gain * std::sqrt(0.5f * (1.0f - pan));
            voice.wanted.right = gain * std::sqrt(0.5f * (1.0f + pan));
        }
    }

    double fSampleRate = 48000.0;
    int fCount = 12;
    float fSpreadMs = 15.0f, fDriftCents = 15.0f, fSpeed = 2.0f, fBuzz = 0.3f, fWidth = 0.8f;
    bool fUpdate = true;
    Smoother fMix;
    GlidingTone fTone;
    DelayLine fLine;
    std::array<Voice, kMaxSwarm> fVoices;
    float fFollow = 0.01f;
    int fAt = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kGrainCloudBlockDescriptor = {
    "graincloud",
    "Grain Cloud",
    Category::Delay,
    kGrainParamCount,
    {
        ParamSpec { "Size", "ms", 20.0f, 300.0f, 80.0f, ParamScale::Log },
        ParamSpec { "Density", "/s", 1.0f, 60.0f, 15.0f, ParamScale::Log },
        ParamSpec { "Delay", "ms", 0.0f, 1000.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Spray", "ms", 0.0f, 1500.0f, 300.0f, ParamScale::Linear },
        ParamSpec { "Pitch", "", 0.0f, 6.0f, 0.0f, ParamScale::Choice, kGrainPitchNames },
        ParamSpec { "Reverse", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Feedback", "%", 0.0f, 90.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "Freeze", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 11.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new GrainCloudBlock()); },
};

const BlockDescriptor kSwarmBlockDescriptor = {
    "swarm",
    "Swarm",
    Category::Modulation,
    kSwarmParamCount,
    {
        ParamSpec { "Voices", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kSwarmVoiceNames },
        ParamSpec { "Spread", "ms", 2.0f, 40.0f, 15.0f, ParamScale::Log },
        ParamSpec { "Drift", "ct", 0.0f, 60.0f, 15.0f, ParamScale::Linear },
        ParamSpec { "Speed", "Hz", 0.1f, 10.0f, 2.0f, ParamScale::Log },
        ParamSpec { "Buzz", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 6000.0f, ParamScale::Log },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new SwarmBlock()); },
};

} // namespace lunarrig
