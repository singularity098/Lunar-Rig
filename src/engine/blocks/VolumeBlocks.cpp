// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/VolumeBlocks.hpp"

#include "engine/TempoSync.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/PickDetector.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lunarrig {

namespace {

constexpr const char* kTaperNames[] = { "Audio", "Linear" };
constexpr const char* kVolumeSourceNames[] = { "Pedal", "Envelope", "LFO" };
constexpr const char* kVolumeDirectionNames[] = { "Up", "Down" };
constexpr float kDbPerLog2 = 6.0205999f; // 20 * log10(2)
// Envelope: the treadle reaches the toe at -Sensitivity dBFS, and the heel this far below it
constexpr float kEnvelopeRangeDb = 40.0f;

class VolumeBlock : public Block {
public:
    VolumeBlock() { fGain.snap(1.0f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fGain.prepare(sampleRate, 0.015);
        fLfo.prepare(sampleRate);
        updateRate();
        updateEnvelope();
        fSnap = true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kVolumeParamVolume:
            fTravel = value / 100.0f;
            break;
        case kVolumeParamTaper:
            fLinear = value >= 0.5f;
            break;
        case kVolumeParamSource:
            fSource = static_cast<VolumeSource>(std::clamp(static_cast<int>(value + 0.5f), 0, 2));
            break;
        case kVolumeParamDepth:
            fDepth = std::clamp(value / 100.0f, 0.0f, 1.0f);
            break;
        case kVolumeParamSensitivity:
            fSensitivityDb = value;
            break;
        case kVolumeParamAttack:
            fAttackMs = value;
            updateEnvelope();
            break;
        case kVolumeParamDecay:
            fDecayMs = value;
            updateEnvelope();
            break;
        case kVolumeParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kVolumeParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kVolumeParamDirection:
            fDown = value >= 0.5f;
            break;
        }
        if (fSource == VolumeSource::Pedal)
            fGain.setTarget(gainAt(fTravel));
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateRate();
        }
    }

    void setSongPosition(double beats) override
    {
        // synced: lock the LFO to the song, so the treadle is heel down on the beat
        if (fSync)
        {
            const ParamSpec& spec = kVolumeBlockDescriptor.params[kVolumeParamRate];
            fLfo.syncTo(songPhase(beats, rateNoteBeats(rateNoteIndex(spec.toNormalized(fRateHz)))));
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        const bool pedal = fSource == VolumeSource::Pedal;
        if (fSnap)
        {
            fSnap = false;
            if (pedal)
                fGain.snap(fGain.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            float in = std::fabs(io[0][i]);
            if (numChannels > 1)
                in = std::max(in, std::fabs(io[1][i]));
            // the envelope and LFO keep running whatever the source, so switching to one doesn't start from nothing
            const float level = fLevel.process(in);
            const float levelDb = level > 1e-6f ? kDbPerLog2 * std::log2(level) : -120.0f;
            const float pushed = std::clamp(1.0f + (levelDb + fSensitivityDb) / kEnvelopeRangeDb, 0.0f, 1.0f);
            fPushed = pushed + (fPushed - pushed) * (pushed > fPushed ? fAttackCoef : fDecayCoef);
            const double lfoPhase = fLfo.advance();
            if (!pedal)
            {
                float moved = fSource == VolumeSource::Lfo
                                  ? static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * lfoPhase))
                                  : fPushed;
                if (fDown)
                    moved = 1.0f - moved;
                fPosition = 1.0f - fDepth * (1.0f - moved);
                fGain.setTarget(gainAt(fPosition * fTravel));
            }
            float gain = fGain.next();
            if (std::fabs(gain - fGain.target()) < 1e-5f)
            {
                // arrive exactly, so heel down is true silence
                fGain.snap(fGain.target());
                gain = fGain.target();
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                io[ch][i] *= gain;
        }
        fShown = pedal ? fTravel : fPosition;
    }

    void reset() override
    {
        fSnap = true;
        fLevel.reset();
        fPushed = 0.0f;
        fLfo.reset();
        if (fSource != VolumeSource::Pedal)
        {
            fPosition = fDown ? 1.0f : 1.0f - fDepth;
            fGain.snap(gainAt(fPosition * fTravel));
        }
    }

    // Where the treadle is, 0 heel down .. 1 toe down: Volume with the Pedal source, else where the source has it
    float meter() const override { return fShown; }

private:
    float gainAt(float travel) const { return fLinear ? std::clamp(travel, 0.0f, 1.0f) : volumeTaper(travel); }

    void updateEnvelope()
    {
        fLevel.setWindow(fSampleRate, 20.0);
        fAttackCoef = EnvelopeFollower::coef(fSampleRate, std::max(0.1f, fAttackMs));
        fDecayCoef = EnvelopeFollower::coef(fSampleRate, std::max(1.0f, fDecayMs));
    }

    void updateRate()
    {
        const ParamSpec& spec = kVolumeBlockDescriptor.params[kVolumeParamRate];
        fLfo.setRate(fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : fRateHz);
    }

    double fSampleRate = 48000.0;
    float fTravel = 1.0f;
    bool fLinear = false;
    VolumeSource fSource = VolumeSource::Pedal;
    float fDepth = 1.0f;
    float fSensitivityDb = 25.0f;
    float fAttackMs = 50.0f, fDecayMs = 300.0f;
    float fRateHz = 1.0f;
    bool fSync = false;
    double fBpm = 120.0;
    bool fDown = false;
    float fPosition = 1.0f;
    float fShown = 1.0f;
    PeakHold fLevel;
    float fPushed = 0.0f; // how far the playing has pushed the treadle, 0 heel .. 1 toe
    float fAttackCoef = 0.0f, fDecayCoef = 0.0f;
    Lfo fLfo;
    Smoother fGain;
    bool fSnap = true;
};

constexpr double kPauseMs = 40.0;   // this long under the threshold re-arms the swell
constexpr float kQuietUnder = 0.7f; // ... 3 dB under it, so a note dying away around the threshold doesn't flutter
constexpr double kFadeMs = 150.0;   // once armed, what's left of the last note fades out over this
constexpr double kDuckMs = 1.5;     // a new note cuts any remainder this fast before swelling (the pick masks it)
// A new note over a ringing one: a pick, heard in the highs (dsp/PickDetector.hpp), that brings the level up to where
// it was kPickBackMs before it, or nearly, within kPickWaitMs (a squeak on the strings or a finger landing on them doesn't); or,
// for a soft or a muffled one, the fast envelope jumping to kRetriggerJump times the slow one
constexpr double kPickBackMs = 5.0;
constexpr double kPickWaitMs = 14.0;
constexpr float kPickLevel = 1.0f;
constexpr float kRetriggerJump = 2.5f;

class SwellBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fFast.prepare(sampleRate, 0.5, 20.0);
        fSlow.prepare(sampleRate, 30.0, 300.0);
        fPick.prepare(sampleRate);
        fLevel.setWindow(sampleRate, 10.0);
        fPickWait = static_cast<int>(kPickWaitMs / 1000.0 * sampleRate);
        fBack.assign(static_cast<size_t>(std::max(1.0, kPickBackMs / 1000.0 * sampleRate)), 0.0f);
        fPauseSamples = static_cast<int>(kPauseMs / 1000.0 * sampleRate);
        fDuckStep = static_cast<float>(1.0 / (kDuckMs / 1000.0 * sampleRate));
        fFadeStep = static_cast<float>(1.0 / (kFadeMs / 1000.0 * sampleRate));
        updateAttack();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSwellParamAttack:
            fAttackMs = value;
            updateAttack();
            break;
        case kSwellParamThreshold:
            fThreshold = dbToGain(value);
            break;
        case kSwellParamRetrigger:
            fRetrigger = value >= 0.5f;
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        for (uint32_t i = 0; i < frames; ++i)
        {
            float in = std::fabs(io[0][i]);
            if (numChannels > 1)
                in = std::max(in, std::fabs(io[1][i]));
            const float fast = fFast.process(in);
            const float slow = fSlow.process(in);
            const bool loud = fast > 2.0f * fThreshold;
            const bool newNote = pickOver(io[0][i], in, loud) || (loud && fast > kRetriggerJump * slow);

            if (fast < kQuietUnder * fThreshold)
            {
                if (++fQuiet >= fPauseSamples)
                    fState = State::Armed;
            }
            else if (fast >= fThreshold)
            {
                fQuiet = 0;
                if (fState == State::Armed)
                    fState = fGain > 0.0f ? State::Ducking : State::Swelling;
                else if (fRetrigger && fState != State::Ducking && newNote && fGain > 0.5f)
                    fState = State::Ducking;
            }

            switch (fState)
            {
            case State::Armed:
                // silent until the next note: fade what's left of the last one out
                fGain = std::max(0.0f, fGain - fFadeStep);
                break;
            case State::Ducking:
                fGain = std::max(0.0f, fGain - fDuckStep);
                if (fGain <= 0.0f)
                    fState = State::Swelling;
                break;
            case State::Swelling:
                fGain = std::min(1.0f, fGain + fAttackStep);
                if (fGain >= 1.0f)
                    fState = State::Open;
                break;
            case State::Open:
                break;
            }

            // an S-curve, like turning a volume knob up smoothly
            const float g = fGain * fGain * (3.0f - 2.0f * fGain);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                io[ch][i] *= g;
        }
    }

    void reset() override
    {
        fFast.reset();
        fSlow.reset();
        fPick.reset();
        fLevel.reset();
        std::fill(fBack.begin(), fBack.end(), 0.0f);
        fBackAt = 0;
        fPickLeft = 0;
        fBefore = 0.0f;
        fState = State::Armed;
        fGain = 0.0f;
        fQuiet = 0;
    }

private:
    enum class State { Armed, Ducking, Swelling, Open };

    // Whether a pick has just been heard and the note it starts is there
    bool pickOver(float x, float in, bool loud)
    {
        const float level = fLevel.process(in);
        const float back = fBack[fBackAt];
        fBack[fBackAt] = level;
        fBackAt = (fBackAt + 1) % fBack.size();
        if (fPick.process(x))
        {
            fPickLeft = fPickWait;
            fBefore = back;
        }
        if (fPickLeft == 0)
            return false;
        --fPickLeft;
        if (!loud || in <= kPickLevel * fBefore)
            return false;
        fPickLeft = 0;
        return true;
    }

    void updateAttack() { fAttackStep = static_cast<float>(1.0 / (std::max(1.0f, fAttackMs) / 1000.0 * fSampleRate)); }

    double fSampleRate = 48000.0;
    float fAttackMs = 400.0f;
    float fThreshold = 0.01f;
    bool fRetrigger = true;
    EnvelopeFollower fFast, fSlow;
    PickDetector fPick;
    PeakHold fLevel;
    std::vector<float> fBack; // fLevel's last kPickBackMs
    size_t fBackAt = 0;
    int fPickWait = 0, fPickLeft = 0;
    float fBefore = 0.0f;
    int fPauseSamples = 0;
    float fDuckStep = 0.0f;
    float fFadeStep = 0.0f;
    float fAttackStep = 0.0f;
    State fState = State::Armed;
    float fGain = 0.0f;
    int fQuiet = 0;
};

} // namespace

float volumeTaper(float travel)
{
    // -60 dB to 0 dB along the travel, reaching true silence at the heel
    const float t = std::clamp(travel, 0.0f, 1.0f);
    if (t <= 0.0f)
        return 0.0f;
    const float db = -60.0f * (1.0f - t);
    const float fadeToZero = std::min(1.0f, t * 20.0f); // the last 5% of travel fades the -57..-60 dB out to zero
    return std::exp2(db / kDbPerLog2) * fadeToZero;
}

const BlockDescriptor kVolumeBlockDescriptor = {
    "volume",
    "Volume",
    Category::Dynamics,
    kVolumeParamCount,
    {
        ParamSpec { "Volume", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Taper", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kTaperNames },
        ParamSpec { "Source", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kVolumeSourceNames },
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Sensitivity", "dB", 0.0f, 40.0f, 25.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 2000.0f, 50.0f, ParamScale::Log },
        ParamSpec { "Decay", "ms", 20.0f, 3000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Rate", "Hz", 0.05f, 10.0f, 1.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Direction", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kVolumeDirectionNames },
    },
    [] { return std::unique_ptr<Block>(new VolumeBlock()); },
    kVolumeParamSync,
    kVolumeParamRate,
    true, // syncedIsRate
};

const BlockDescriptor kSwellBlockDescriptor = {
    "swell",
    "Auto Swell",
    Category::Dynamics,
    kSwellParamCount,
    {
        ParamSpec { "Attack", "ms", 30.0f, 3000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Threshold", "dB", -70.0f, -10.0f, -45.0f, ParamScale::Linear },
        ParamSpec { "Retrigger", "", 0.0f, 1.0f, 1.0f, ParamScale::Toggle },
    },
    [] { return std::unique_ptr<Block>(new SwellBlock()); },
};

} // namespace lunarrig
