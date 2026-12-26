// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/AnalogDelayBlock.hpp"

#include "engine/dsp/BandSteps.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kTypeNames[] = { "Compact", "Memory", "Carbon" };

struct Voicing {
    int cells;           // samples the chips hold: half their stages
    double filterHz;     // the low-pass before the chip, and the one after
    double lowCutHz;     // what the coupling capacitors take off a repeat
    float preamp;        // the level into the compander
    double detectorMs;   // the compander's averaging
};

constexpr Voicing kVoicings[] = {
    { 2048, 2900.0, 45.0, 1.5f, 10.0 }, // Compact
    { 4096, 4000.0, 35.0, 2.4f, 18.0 }, // Memory
    { 4096, 2200.0, 55.0, 1.5f, 12.0 }, // Carbon
};

constexpr double kOfTheClock = 0.45;       // the filters stay under this share of the clock, or its images would sing along
constexpr double kClockSeconds = 0.05;     // the clock's way to a new Time
constexpr double kWaver = 0.015;           // Mod 100%: the clock's swing. The repeats' pitch bends by up to twice that
constexpr float kFloor = 0.03f;            // where the compander gives up (30 dB down): silence stays silent
constexpr float kRail = 2.0f;              // the compressor's op-amp, over the chip's own ceiling of 1
constexpr float kLopsided = 0.05f;         // the chip's second harmonic
constexpr float kLoopCeiling = 0.3f;       // where the feedback flattens out: about as loud as playing
constexpr double kButterworth3 = 2.0;      // a third-order Butterworth's delay at the bottom, over its angular frequency

// The chip. It takes a sample of its input at every tick of its clock and hands on the one it took `cells` ticks before,
// holding it until the next tick: a staircase. Ticks fall wherever they fall between the plugin's own samples.
class BucketBrigade {
public:
    static constexpr int kCells = 4096;
    static constexpr double kLate = BandSteps::kDelay + 2.0; // samples: the staircase's smoothing, and seeing past a tick

    void prepare() { BandSteps::warm(); }

    void clear()
    {
        fCells.fill(0.0f);
        fGains.fill(1.0f);
        fIn.fill(0.0f);
        fOut.reset();
        fHeld = 0.0f;
        fHeldGain = 1.0f;
        fNext = 0;
        fPhase = 0.0;
    }

    // One sample at `ticks` ticks a sample. `gain` goes along with it, for gain() when it comes out
    float process(float x, float gain, double ticks, int cells)
    {
        fIn = { fIn[1], fIn[2], fIn[3], x };
        const double end = fPhase + ticks;
        for (double tick = std::floor(fPhase) + 1.0; tick <= end; tick += 1.0)
        {
            const double at = (tick - fPhase) / ticks; // 0..1 between the samples before last and last but one
            fCells[fNext & (kCells - 1)] = chip(between(static_cast<float>(at)));
            fGains[fNext & (kCells - 1)] = gain;
            ++fNext;
            const uint32_t last = (fNext - static_cast<uint32_t>(cells)) & (kCells - 1);
            const float out = fCells[last];
            fHeldGain = fGains[last];
            fOut.step(out - fHeld, 1.0 - at);
            fHeld = out;
        }
        fPhase = end - std::floor(end);
        return fOut.next(fHeld);
    }

    // What the sound now coming out was turned up by on its way in
    float gain() const { return fHeldGain; }

private:
    // Its transfer: a little lopsided, and flat at 1
    static float chip(float x) { return shaper::medium(x) * (1.0f - kLopsided * shaper::medium(x)); }

    float between(float t) const
    {
        const float c1 = 0.5f * (fIn[2] - fIn[0]);
        const float c2 = fIn[0] - 2.5f * fIn[1] + 2.0f * fIn[2] - 0.5f * fIn[3];
        const float c3 = 0.5f * (fIn[3] - fIn[0]) + 1.5f * (fIn[1] - fIn[2]);
        return ((c3 * t + c2) * t + c1) * t + fIn[1];
    }

    std::array<float, kCells> fCells {}, fGains {};
    std::array<float, 4> fIn {};
    BandSteps fOut;
    float fHeld = 0.0f, fHeldGain = 1.0f;
    uint32_t fNext = 0;
    double fPhase = 0.0;
};

// 18 dB an octave, maximally flat
class ThirdOrder {
public:
    void set(double sampleRate, double hz)
    {
        fOne.setLowPass(sampleRate, hz);
        fTwo.set(sampleRate, hz, 1.0);
    }
    float process(float x) { return fTwo.process(fOne.lowPass(x)).low; }
    void reset()
    {
        fOne.reset();
        fTwo.reset();
    }

private:
    OnePole fOne;
    Svf fTwo;
};

class AnalogDelayBlock : public Block {
public:
    AnalogDelayBlock()
    {
        fFeedback.snap(0.4f);
        fMix.snap(0.1f);
        fDrive.snap(1.0f);
        fTone.snap(1.0f);
        fMod.snap(0.2f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fHz = 0.0;
        fChip.prepare();
        for (Smoother* s : { &fFeedback, &fMix, &fDrive })
            s->prepare(sampleRate);
        for (Smoother* s : { &fTone, &fMod })
            s->prepare(sampleRate / kUpdate, 0.03);
        fLfo.prepare(sampleRate);
        fType.prepare(sampleRate);
        fGlide = 1.0 - std::exp(-1.0 / (kClockSeconds * sampleRate));
        updateTime();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kAnalogParamTime:
            fTimeMs = value;
            updateTime();
            break;
        case kAnalogParamSync:
            fSync = value >= 0.5f;
            updateTime();
            break;
        case kAnalogParamFeedback: {
            // as it says up to 60%, then rising past what a pass loses: from about 80% on the repeats feed themselves
            const float knob = value / 100.0f, over = std::max(0.0f, (knob - 0.6f) / 0.4f);
            fFeedback.setTarget(knob + 0.6f * over * over);
            break;
        }
        case kAnalogParamMix:   fMix.setTarget(value / 100.0f); break;
        case kAnalogParamType:  fType.want(std::clamp(static_cast<int>(value), 0, 2)); break;
        case kAnalogParamTone:  fTone.setTarget(std::exp2(value / 50.0f - 1.0f)); break;
        case kAnalogParamDrive: fDrive.setTarget(dbToGain(-6.0f + 0.24f * value)); break;
        case kAnalogParamMod:   fMod.setTarget(value / 100.0f); break;
        case kAnalogParamRate:  fLfo.setRate(value); break;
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
            for (Smoother* s : { &fFeedback, &fMix, &fDrive, &fTone, &fMod })
                s->snap(s->target());
            fType.snap();
            fMs = fTargetMs;
            fVoice = fType.value();
            fCount = 0;
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            const float fade = fType.next();
            if (fType.value() != fVoice)
            {
                // other chips: empty ones
                fVoice = fType.value();
                clear();
                fCount = 0;
            }
            const Voicing& v = kVoicings[fVoice];
            fMs += (fTargetMs - fMs) * fGlide;
            const float sweep = Lfo::shape(LfoShape::Triangle, fLfo.advance());
            if (--fCount <= 0)
            {
                fCount = kUpdate;
                update(v, sweep);
            }
            const float feedback = fFeedback.next(), mix = fMix.next(), drive = fDrive.next();

            const float in = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
            const float again = kLoopCeiling * shaper::soft(fEcho * feedback * fade / kLoopCeiling);
            const float gain = v.preamp * drive;

            // squeezed 2:1 into the chip: the gain follows what comes out, and it takes a moment to
            const float squeezed = kRail * shaper::hard((in + again) * gain / (fCompress + kFloor) / kRail);
            fCompress += (std::fabs(squeezed) - fCompress) * fDetector;
            const float held = fAfter.process(fChip.process(fBefore.process(squeezed), gain, fTicks, v.cells));
            // and let out again by what's left of it
            fExpand += (std::fabs(held) - fExpand) * fDetector;
            fEcho = fLowCut.highPass(held * (fExpand + kFloor) / fChip.gain());

            const float dryGain = dryGainForMix(mix), wet = fEcho * wetGainForMix(mix) * fade;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                io[ch][i] = io[ch][i] * dryGain + wet;
        }
    }

    void reset() override
    {
        clear();
        fLfo.reset();
        fSnap = true;
    }

private:
    static constexpr int kUpdate = 16; // samples between two looks at the clock and the filters

    void clear()
    {
        fChip.clear();
        fBefore.reset();
        fAfter.reset();
        fLowCut.reset();
        fCompress = fExpand = fEcho = 0.0f;
    }

    void updateTime()
    {
        fTargetMs = echoMs(kAnalogDelayBlockDescriptor.params[kAnalogParamTime], fTimeMs, fSync, fBpm,
                           fSync ? kAnalogSyncMaxMs : kAnalogMaxMs);
    }

    void update(const Voicing& v, float sweep)
    {
        const double tone = fTone.next(), mod = fMod.next();
        // the filters are late too, and so is the staircase: the clock makes up for it, so the echo comes when Time says
        double hz = std::min(v.filterHz * tone, kOfTheClock * v.cells / (fMs * 0.001));
        const double filters = 2.0 * kButterworth3 / (2.0 * M_PI * hz);
        const double chip = std::max(0.004, fMs * 0.001 - filters - BucketBrigade::kLate / fSampleRate);
        const double clock = (v.cells + 0.5) / chip * (1.0 + kWaver * mod * sweep);
        fTicks = clock / fSampleRate;
        if (hz != fHz)
        {
            fHz = hz;
            fBefore.set(fSampleRate, hz);
            fAfter.set(fSampleRate, hz);
        }
        fDetector = static_cast<float>(1.0 - std::exp(-1.0 / (v.detectorMs * 0.001 * fSampleRate)));
        fLowCut.setLowPass(fSampleRate, v.lowCutHz);
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 300.0f;
    bool fSync = false;
    double fTargetMs = 300.0, fMs = 300.0, fGlide = 1.0;
    int fVoice = 0;
    BucketBrigade fChip;
    ThirdOrder fBefore, fAfter;
    OnePole fLowCut;
    double fTicks = 0.1, fHz = 0.0;
    float fDetector = 0.0f, fCompress = 0.0f, fExpand = 0.0f, fEcho = 0.0f;
    Lfo fLfo;
    Switchover fType;
    Smoother fFeedback, fMix, fDrive, fTone, fMod;
    int fCount = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kAnalogDelayBlockDescriptor = {
    "analogdelay",
    "Analog Delay",
    Category::Delay,
    kAnalogParamCount,
    {
        ParamSpec { "Time", "ms", static_cast<float>(kAnalogMinMs), static_cast<float>(kAnalogMaxMs), 300.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 10.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Mod", "%", 0.0f, 100.0f, 15.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 0.1f, 10.0f, 0.8f, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new AnalogDelayBlock()); },
    kAnalogParamSync, kAnalogParamTime, false,
    nullptr, 24.0f, MeterStyle::Reduction, false, false, false,
    "bucket brigade bbd echo memory man carbon copy dm-2 dm2", // alsoFoundBy
};

} // namespace lunarrig
