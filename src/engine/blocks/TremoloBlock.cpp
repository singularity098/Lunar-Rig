// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/TremoloBlock.hpp"

#include "engine/TempoSync.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kTypeNames[] = { "Sine", "Triangle", "Square", "Opto", "Harmonic", "Pan" };

constexpr double kHarmonicCrossoverHz = 750.0;
constexpr double kSquareEdgeMs = 5.0; // however slow the rate: with edges a share of the cycle, a slow one was mushy

// Opto, a blackface Fender's: a neon lamp lights over part of the LFO's cycle, and a photocell next to it lets the
// signal through to ground while it's lit. The volume drops at once, stays down, and comes back once the cell has
// darkened again (its conductance falls exponentially, so the volume rises along an S).
constexpr double kLampLitFrom = 0.45, kLampLitTo = 0.85; // of the cycle: the beat, at 0.25, is loud
constexpr double kCellOnMs = 3.0;
constexpr double kCellOffMs = 10.0;
constexpr float kCellFloor = 0.02f; // what's left at 100% Depth

constexpr double kGlideMs = 1.0; // the gain's own smoothing, for when the song or the type jumps

class TremoloBlock : public Block {
public:
    TremoloBlock()
    {
        fDepth.snap(0.6f);
        fLevel.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fLfo.prepare(sampleRate);
        fDepth.prepare(sampleRate, 0.03);
        fLevel.prepare(sampleRate);
        for (OnePole& filter : fCrossover)
            filter.setLowPass(sampleRate, kHarmonicCrossoverHz);
        fCellOn = EnvelopeFollower::coef(sampleRate, kCellOnMs);
        fCellOff = EnvelopeFollower::coef(sampleRate, kCellOffMs);
        fGlide = EnvelopeFollower::coef(sampleRate, kGlideMs);
        fEdgeStep = static_cast<float>(1000.0 / (kSquareEdgeMs * sampleRate));
        updateRate();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kTremParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kTremParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kTremParamDepth:
            fDepth.setTarget(value / 100.0f);
            break;
        case kTremParamType:
            fType = static_cast<TremoloType>(std::clamp(static_cast<int>(value), 0, 5));
            break;
        case kTremParamLevel:
            fLevel.setTarget(dbToGain(value));
            break;
        }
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
        // synced: lock the LFO to the song, so the loudest point lands on the beat
        if (fSync)
        {
            const ParamSpec& spec = kTremoloBlockDescriptor.params[kTremParamRate];
            fLfo.syncTo(songPhase(beats, rateNoteBeats(rateNoteIndex(spec.toNormalized(fRateHz)))) + 0.25);
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fDepth.snap(fDepth.target());
            fLevel.snap(fLevel.target());
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            const double phase = fLfo.advance();
            const float depth = fDepth.next();
            const float level = fLevel.next();

            // 0..1, where 1 is full volume
            float mod;
            switch (fType)
            {
            case TremoloType::Triangle:
                mod = 0.5f + 0.5f * Lfo::shape(LfoShape::Triangle, phase);
                break;
            case TremoloType::Square:
                fEdge = std::clamp(fEdge + (phase < 0.5 ? fEdgeStep : -fEdgeStep), 0.0f, 1.0f);
                mod = fEdge * fEdge * (3.0f - 2.0f * fEdge);
                break;
            case TremoloType::Opto: {
                const float lamp = phase >= kLampLitFrom && phase < kLampLitTo ? 1.0f : 0.0f;
                fCell = lamp + (fCell - lamp) * (lamp > fCell ? fCellOn : fCellOff);
                // the cell against what's before it: down to 1 - Depth while it's lit
                const float floor = std::max(kCellFloor, 1.0f - depth);
                const float gain = floor / (floor + (1.0f - floor) * fCell);
                mod = depth > 0.001f ? 1.0f - (1.0f - gain) / depth : 1.0f;
                break;
            }
            default:
                mod = 0.5f + 0.5f * Lfo::shape(LfoShape::Sine, phase);
                break;
            }
            fMod = fFirst ? mod : mod + (fMod - mod) * fGlide;
            fFirst = false;
            mod = fMod;

            if (fType == TremoloType::Harmonic)
            {
                // lows and highs pulse in opposite phase; a complementary one-pole split, so they sum back flat
                const float lowGain = 1.0f - depth * mod;
                const float highGain = 1.0f - depth * (1.0f - mod);
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                {
                    const float x = io[ch][i];
                    const float low = fCrossover[ch].lowPass(x);
                    io[ch][i] = (low * lowGain + (x - low) * highGain) * level;
                }
            }
            else if (fType == TremoloType::Pan && numChannels == 2)
            {
                // equal-power pan around the centre
                const float pan = depth * (2.0f * mod - 1.0f); // -1..1
                const float angle = static_cast<float>((pan + 1.0f) * M_PI / 4.0);
                const float gainL = std::cos(angle) * static_cast<float>(M_SQRT2);
                const float gainR = std::sin(angle) * static_cast<float>(M_SQRT2);
                io[0][i] *= gainL * level;
                io[1][i] *= gainR * level;
            }
            else
            {
                const float gain = (1.0f - depth * (1.0f - mod)) * level;
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                    io[ch][i] *= gain;
            }
        }
    }

    void reset() override
    {
        fLfo.reset();
        fCell = 0.0f;
        fEdge = 0.5f;
        fFirst = true;
        for (OnePole& filter : fCrossover)
            filter.reset();
        fSnap = true;
    }

private:
    void updateRate()
    {
        const ParamSpec& spec = kTremoloBlockDescriptor.params[kTremParamRate];
        fLfo.setRate(fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : fRateHz);
    }

    double fBpm = 120.0;
    float fRateHz = 5.0f;
    bool fSync = false;
    TremoloType fType = TremoloType::Sine;
    Lfo fLfo;
    Smoother fDepth, fLevel;
    OnePole fCrossover[2];
    float fCellOn = 0.0f, fCellOff = 0.0f, fGlide = 0.0f, fEdgeStep = 0.004f;
    float fCell = 0.0f; // Opto: how much the photocell lets through to ground, 0..1
    float fEdge = 0.5f; // Square: where its edge is
    float fMod = 1.0f;
    bool fFirst = true;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kTremoloBlockDescriptor = {
    "tremolo",
    "Tremolo",
    Category::Modulation,
    kTremParamCount,
    {
        ParamSpec { "Rate", "Hz", 0.5f, 20.0f, 5.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Depth", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 5.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Level", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new TremoloBlock()); },
    kTremParamSync,
    kTremParamRate,
    true,
};

} // namespace lunarrig
