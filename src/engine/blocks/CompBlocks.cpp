// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/CompBlocks.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

// Knob changes redesign the filters and coefficients every kUpdateInterval samples while they glide
constexpr uint32_t kUpdateInterval = 32;
constexpr float kLn10Over20 = 0.11512925f;

float levelDb(float x) { return 20.0f * std::log10(std::fabs(x) + 1e-9f); }
float reductionGain(float reductionDb) { return std::exp(-reductionDb * kLn10Over20); }

// How far a level is over the threshold, with a soft knee `knee` dB wide around it (0 below it)
float kneeExcess(float over, float knee)
{
    if (2.0f * over >= knee)
        return over;
    if (knee <= 0.0f || 2.0f * over <= -knee)
        return 0.0f;
    const float t = over + knee / 2.0f;
    return t * t / (2.0f * knee);
}

// One step of a gain reduction (dB) towards its target: attack while it grows, release while it falls
float follow(float value, float target, float attackCoef, float releaseCoef)
{
    return target + (value - target) * (target > value ? attackCoef : releaseCoef);
}

float coef(double sampleRate, double ms) { return EnvelopeFollower::coef(sampleRate, ms); }

// The level's window: a cycle of a low note, so the gain doesn't waver with the wave
constexpr double kLevelMs = 15.0;

// A reduction in two parts, as a release network of two time constants makes it: the fast one does the work at once,
// the slow one takes `share` of it over as the playing goes on. A short peak is let go quickly, a long passage slowly.
class TwoPartReduction {
public:
    void reset() { fFast = fSlow = 0.0f; }

    void setTimes(double sampleRate, double attackMs, double fastReleaseMs, double slowAttackMs, double slowReleaseMs,
                  float share)
    {
        fAttack = coef(sampleRate, attackMs);
        fFastRelease = coef(sampleRate, fastReleaseMs);
        fSlowAttack = coef(sampleRate, slowAttackMs);
        fSlowRelease = coef(sampleRate, slowReleaseMs);
        fShare = share;
    }

    float value() const { return fFast + fSlow; }

    // One step towards `target` (dB)
    float process(float target)
    {
        fSlow = follow(fSlow, target * fShare, fSlowAttack, fSlowRelease);
        fFast = follow(fFast, std::max(target - fSlow, 0.0f), fAttack, fFastRelease);
        return value();
    }

private:
    float fAttack = 0.0f, fFastRelease = 0.0f, fSlowAttack = 0.0f, fSlowRelease = 0.0f;
    float fShare = 0.0f;
    float fFast = 0.0f, fSlow = 0.0f;
};

// A triode-like stage: the wave flattens sooner on one side (even harmonics); no output for no input
constexpr float kTubeBias = 0.15f;
const float kTubeOffset = shaper::asymmetric(kTubeBias, 1.0f, 0.6f);
float tube(float x) { return shaper::asymmetric(x + kTubeBias, 1.0f, 0.6f) - kTubeOffset; }

// A class-A transistor stage (a Neve preamp's): biased off centre, more headroom than the tube, a gentle 2nd and 3rd
constexpr float kClassABias = 0.1f;
const float kClassAOffset = shaper::asymmetric(kClassABias, 1.2f, 0.8f);
float classA(float x) { return shaper::asymmetric(x + kClassABias, 1.2f, 0.8f) - kClassAOffset; }

// What the compressors share: their knobs (smoothed, in their own units), filters, two oversamplers and a DC blocker
// per channel, and the loop. A compressor implements design() (coefficients and filters from the knobs) and frame()
// (one frame, both channels: the detection is linked), and sets fReduction (dB) in frame() for the meter.
class CompBase : public Block {
public:
    explicit CompBase(const BlockDescriptor& descriptor)
        : fDescriptor(descriptor)
    {
        for (int i = 0; i < fDescriptor.numParams; ++i)
            fKnob[static_cast<size_t>(i)].snap(fDescriptor.params[static_cast<size_t>(i)].def);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother& knob : fKnob)
            knob.prepare(sampleRate / kUpdateInterval, 0.03);
        for (auto& pair : fOversampler)
            for (Oversampler4x& os : pair)
                os.prepare();
        for (OnePole& dc : fDcBlock)
            dc.setLowPass(sampleRate, 10.0);
        prepareComp(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        if (index < 0 || index >= fDescriptor.numParams)
            return;
        const ParamScale scale = fDescriptor.params[static_cast<size_t>(index)].scale;
        Smoother& knob = fKnob[static_cast<size_t>(index)];
        if (scale == ParamScale::Choice || scale == ParamScale::Toggle)
        {
            knob.snap(value);
            fDesign = true;
        }
        else
        {
            knob.setTarget(value);
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother& knob : fKnob)
                knob.snap(knob.target());
            fDesign = true;
        }
        if (fDesign)
        {
            fDesign = false;
            design();
        }
        const int channels = numChannels > 1 ? 2 : 1;
        float maxReduction = 0.0f;
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fCounter >= kUpdateInterval)
            {
                fCounter = 0;
                bool moved = false;
                for (Smoother& knob : fKnob)
                    moved = knob.advance() || moved;
                if (moved)
                    design();
            }
            float x[2] = { io[0][i], channels > 1 ? io[1][i] : 0.0f };
            frame(x, channels);
            io[0][i] = x[0];
            if (channels > 1)
                io[1][i] = x[1];
            maxReduction = std::max(maxReduction, fReduction);
        }
        fMeter = maxReduction;
    }

    float meter() const override { return fMeter; }

    void reset() override
    {
        for (auto& pair : fOversampler)
            for (Oversampler4x& os : pair)
                os.reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            for (Biquad& filter : fFilters[ch])
                filter.reset();
            fDcBlock[ch].reset();
        }
        resetComp();
        fReduction = fMeter = 0.0f;
        fSnap = true;
    }

protected:
    virtual void prepareComp(double /*sampleRate*/) {}
    virtual void resetComp() {}
    virtual void design() = 0;
    virtual void frame(float* x, int channels) = 0;

    float knob(int index) const { return fKnob[static_cast<size_t>(index)].value(); }
    int choice(int index) const { return static_cast<int>(std::lround(knob(index))); }

    double nyquistSafe(double hz) const { return std::min(hz, 0.45 * fSampleRate); }
    float dcBlock(int ch, float x) { return fDcBlock[ch].highPass(x); }

    // The dry side of Mix or Blend, for a wet side that went through an oversampler: its filters turn the highs' phase (by
    // half a cycle at 6 kHz), and against an untouched dry signal that cuts a notch there. So the dry goes through the
    // same filters. Not needed with nothing dry in the mix.
    float dryInPhase(int ch, float x, float mix)
    {
        return mix < 1.0f ? fOversampler[ch][1].process(x, [](float v) { return v; }) : x;
    }

    // A transformer's iron: only the lows (under the filter `lowPass`, 150 Hz or so) go through a slightly asymmetric
    // curve, and replace the clean lows by `amount`; at unity for small signals
    float iron(int ch, int lowPass, float x, float drive, float amount)
    {
        const float low = fFilters[ch][lowPass].process(x);
        const float driven = shaper::asymmetric(low * drive, 1.0f, 0.85f) / drive;
        return x + (driven - low) * amount;
    }

    double fSampleRate = 48000.0;
    Biquad fFilters[2][6];
    Oversampler4x fOversampler[2][2]; // the wet side's, and the dry's (dryInPhase())
    float fReduction = 0.0f; // dB, set by frame()

private:
    const BlockDescriptor& fDescriptor;
    std::array<Smoother, kParamsPerSlot> fKnob;
    OnePole fDcBlock[2];
    float fMeter = 0.0f;
    uint32_t fCounter = 0;
    bool fDesign = true;
    bool fSnap = true;
};

// The Neve diode-bridge compressor's control side, shared by Diode Bridge and Console Comp. It's a feedback design:
// the side chain hears the bridge's output, so a slope s gives a ratio of 1 + s, and a loud passage is let go faster while it's
// still over the threshold. The output's level is the input's less the reduction, so the level is found at the input,
// where it holds steady over a cycle without the reduction in it (a held output level would overshoot).
class BridgeControl {
public:
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fLevel.setWindow(sampleRate, kLevelMs);
    }

    void reset()
    {
        fLevel.reset();
        fReduction.reset();
    }

    // share: how much of the reduction the slow part takes over (the Auto settings; 0 otherwise). The loop speeds the
    // attack up by its gain, so the network's own is that much slower: attackMs is what comes out.
    void setCurve(float thresholdDb, float slope, double attackMs, double fastReleaseMs, double slowAttackMs,
                  double slowReleaseMs, float share)
    {
        fThreshold = thresholdDb;
        fSlope = slope;
        fReduction.setTimes(fSampleRate, attackMs * (1.0 + slope), fastReleaseMs, slowAttackMs, slowReleaseMs, share);
    }

    // The reduction (dB) for this sample, from the bridge's input level (linear, the louder channel)
    float process(float input)
    {
        const float outDb = levelDb(fLevel.process(input)) - fReduction.value();
        return fReduction.process(kneeExcess(outDb - fThreshold, 6.0f) * fSlope);
    }

private:
    double fSampleRate = 48000.0;
    PeakHold fLevel;
    TwoPartReduction fReduction;
    float fThreshold = -20.0f, fSlope = 1.0f;
};

// The bridge's diodes: they shunt the signal, and less of it at its peaks, where they run out of current. The bridge is
// balanced, which cancels the even harmonics but for a little mismatch, so it's mostly the 3rd, growing with the
// reduction (about 0.5% at 10 dB). The bridge's output sits near the threshold while it works, so the curve is scaled to
// the threshold's level (`reference`); bounded, for any level. `gain` is what the bridge leaves of the signal.
float bridgeColour(float x, float gain, float reference)
{
    const float u = x / reference;
    const float bend = u * u / (1.0f + u * u);
    return x + (1.0f - gain) * bend * (0.05f * x + 0.01f * reference);
}

constexpr float kBridgeRatios[] = { 1.5f, 2.0f, 3.0f, 4.0f, 6.0f };
constexpr const char* kBridgeRatioNames[] = { "1.5:1", "2:1", "3:1", "4:1", "6:1" };

// ---------------------------------------------------------------------------------------------------------------------
// Diode Bridge

constexpr const char* kRecoveryNames[] = { "100 ms", "400 ms", "800 ms", "1.5 s", "Auto 1", "Auto 2" };

class DiodeBridgeBlock : public CompBase {
public:
    DiodeBridgeBlock() : CompBase(kDiodeBridgeBlockDescriptor) {}

protected:
    void prepareComp(double sampleRate) override
    {
        fControl.prepare(sampleRate);
        fLimitAttack = coef(sampleRate, 1.0);
        fLimitRelease = coef(sampleRate, 100.0);
    }

    void resetComp() override
    {
        fControl.reset();
        fLimit = 0.0f;
    }

    // filters: 0 the input transformer's lows, 1 the output transformer's top
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fFilters[ch][0].setLowPass(fSampleRate, 150.0);
            fFilters[ch][1].setLowPass(fSampleRate, nyquistSafe(22000.0), 0.6);
        }
        static constexpr double kRecovery[] = { 100.0, 400.0, 800.0, 1500.0 };
        const int recovery = std::clamp(choice(kBridgeRecovery), 0, 5);
        const float threshold = knob(kBridgeThreshold);
        const float slope = kBridgeRatios[std::clamp(choice(kBridgeRatio), 0, 4)] - 1.0f;
        if (recovery == 4) // Auto 1: short peaks 100 ms, long passages 2 s (the 33609's figures)
            fControl.setCurve(threshold, slope, 4.0, 100.0, 300.0, 2000.0, 0.5f);
        else if (recovery == 5) // Auto 2: 50 ms and 5 s
            fControl.setCurve(threshold, slope, 4.0, 50.0, 600.0, 5000.0, 0.5f);
        else
            fControl.setCurve(threshold, slope, 4.0, kRecovery[recovery], 4.0, kRecovery[recovery], 0.0f);
        fReference = dbToGain(threshold);
        fLimitThreshold = knob(kBridgeLimit);
        fGain = dbToGain(knob(kBridgeGain));
        fMix = knob(kBridgeMix) / 100.0f;
    }

    void frame(float* x, int channels) override
    {
        const float reduction = fControl.process(channels > 1 ? std::max(std::fabs(x[0]), std::fabs(x[1])) : std::fabs(x[0]));
        const float gain = reductionGain(reduction);

        float wet[2];
        float peak = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
        {
            const float in = iron(ch, 0, x[ch], 2.0f, 0.5f);
            const float bridged = dcBlock(ch, bridgeColour(in * gain, gain, fReference));
            wet[ch] = fFilters[ch][1].process(bridged) * fGain;
            peak = std::max(peak, std::fabs(wet[ch]));
        }
        // the limiter after it: fast, 20:1, feed-forward
        const float limitTarget = kneeExcess(levelDb(peak) - fLimitThreshold, 2.0f) * (1.0f - 1.0f / 20.0f);
        fLimit = follow(fLimit, limitTarget, fLimitAttack, fLimitRelease);
        const float limitGain = reductionGain(fLimit);
        for (int ch = 0; ch < channels; ++ch)
            x[ch] += (wet[ch] * limitGain - x[ch]) * fMix;
        fReduction = reduction + fLimit;
    }

private:
    BridgeControl fControl;
    float fReference = 0.1f, fLimitThreshold = 0.0f, fGain = 1.0f, fMix = 1.0f;
    float fLimit = 0.0f, fLimitAttack = 0.0f, fLimitRelease = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Console Comp

constexpr const char* kConsoleAttackNames[] = { "Fast", "Medium", "Slow" };

class ConsoleCompBlock : public CompBase {
public:
    ConsoleCompBlock() : CompBase(kConsoleCompBlockDescriptor) {}

protected:
    void prepareComp(double sampleRate) override { fControl.prepare(sampleRate); }

    void resetComp() override { fControl.reset(); }

    // filters: 0 the input transformer's lows, 1 the output transformer's top
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fFilters[ch][0].setLowPass(fSampleRate, 120.0);
            fFilters[ch][1].setLowPass(fSampleRate, nyquistSafe(20000.0), 0.6);
        }
        static constexpr double kAttack[] = { 2.0, 8.0, 25.0 };
        const double release = knob(kConsoleRelease);
        const float threshold = knob(kConsoleThreshold);
        fControl.setCurve(threshold, kBridgeRatios[std::clamp(choice(kConsoleRatio), 0, 4)] - 1.0f,
                          kAttack[std::clamp(choice(kConsoleAttack), 0, 2)], release, 1.0, release, 0.0f);
        const float drive = knob(kConsoleDrive) / 100.0f;
        // from 12 dB under to 24 dB over unity into the preamp, scaled back so a quarter of the rise (in dB) shows as
        // level
        fDrive = dbToGain(-12.0f + 36.0f * drive);
        fDriveBack = dbToGain(12.0f - 27.0f * drive);
        fIronDrive = 2.0f + 6.0f * drive;
        fIronAmount = 0.3f + 0.7f * drive;
        fReference = dbToGain(threshold);
        fLevel = dbToGain(knob(kConsoleLevel));
        fMix = knob(kConsoleMix) / 100.0f;
    }

    void frame(float* x, int channels) override
    {
        // the preamp: the class-A stage, its input transformer's iron
        float pre[2];
        float peak = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
        {
            const float driven = fOversampler[ch][0].process(x[ch] * fDrive, classA) * fDriveBack;
            pre[ch] = dcBlock(ch, iron(ch, 0, driven, fIronDrive, fIronAmount));
            peak = std::max(peak, std::fabs(pre[ch]));
        }
        // the compressor's bridge
        const float reduction = fControl.process(peak);
        const float gain = reductionGain(reduction);
        for (int ch = 0; ch < channels; ++ch)
        {
            const float wet = fFilters[ch][1].process(bridgeColour(pre[ch] * gain, gain, fReference)) * fLevel;
            const float dry = dryInPhase(ch, x[ch], fMix);
            x[ch] = dry + (wet - dry) * fMix;
        }
        fReduction = reduction;
    }

private:
    BridgeControl fControl;
    float fDrive = 1.0f, fDriveBack = 1.0f, fIronDrive = 2.0f, fIronAmount = 0.3f;
    float fReference = 0.1f, fLevel = 1.0f, fMix = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Opto Leveler

constexpr const char* kLevelerModeNames[] = { "Compress", "Limit" };

class OptoLevelerBlock : public CompBase {
public:
    OptoLevelerBlock() : CompBase(kOptoLevelerBlockDescriptor) {}

protected:
    void prepareComp(double sampleRate) override
    {
        fLevel.setWindow(sampleRate, kLevelMs);
        fAttack = coef(sampleRate, 28.0); // about 10 ms in the loop, compressing
        fFastRelease = coef(sampleRate, 15.0);
        fHistoryCoef = coef(sampleRate, 3000.0);
        fSamplesPerMs = static_cast<float>(sampleRate / 1000.0);
    }

    void resetComp() override
    {
        fLevel.reset();
        fFast = fSlow = fHistory = 0.0f;
    }

    // filters: 0 the side chain's emphasis (it listens to the cell's output: the input's level less the reduction)
    void design() override
    {
        const double emphasis = 12.0 * knob(kLevelerEmphasis) / 100.0;
        for (int ch = 0; ch < 2; ++ch)
            fFilters[ch][0].setHighShelf(fSampleRate, 2000.0, emphasis);
        fThreshold = -6.0f - 40.0f * knob(kLevelerPeakReduction) / 100.0f;
        const bool limit = choice(kLevelerMode) == 1;
        fSlope = limit ? 9.0f : 2.0f; // feedback: about 10:1 and 3:1 well over the threshold
        fKnee = limit ? 4.0f : 10.0f;
        fGain = dbToGain(knob(kLevelerGain));
        fMix = knob(kLevelerMix) / 100.0f;
    }

    void frame(float* x, int channels) override
    {
        float fed = std::fabs(fFilters[0][0].process(x[0]));
        if (channels > 1)
            fed = std::max(fed, std::fabs(fFilters[1][0].process(x[1])));
        const float target = kneeExcess(levelDb(fLevel.process(fed)) - fReduction - fThreshold, fKnee) * fSlope;

        // The cell attacks in about 10 ms. Half of it lets go within 60 ms of the note's end, the other half in 0.5 to
        // 5 s: the longer and harder it has been working (its history), the slower.
        fHistory = fReduction + (fHistory - fReduction) * fHistoryCoef;
        const float slowMs = 500.0f + 4500.0f * std::clamp(fHistory / 12.0f, 0.0f, 1.0f);
        const float slowRelease = std::exp(-1.0f / (slowMs * fSamplesPerMs));
        fFast = follow(fFast, target, fAttack, fFastRelease);
        fSlow = follow(fSlow, target, fAttack, slowRelease);
        const float reduction = std::max(0.5f * (fFast + fSlow), 0.0f);
        const float gain = reductionGain(reduction);

        for (int ch = 0; ch < channels; ++ch)
        {
            // the cell, and the gain stage into the output tube
            const float wet = dcBlock(ch, fOversampler[ch][0].process(x[ch] * gain * fGain, tube));
            const float dry = dryInPhase(ch, x[ch], fMix);
            x[ch] = dry + (wet - dry) * fMix;
        }
        fReduction = reduction;
    }

private:
    PeakHold fLevel;
    float fAttack = 0.0f, fFastRelease = 0.0f, fHistoryCoef = 0.0f, fSamplesPerMs = 48.0f;
    float fFast = 0.0f, fSlow = 0.0f, fHistory = 0.0f;
    float fThreshold = -22.0f, fSlope = 2.0f, fKnee = 10.0f, fGain = 1.0f, fMix = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Opto Stomp

class OptoStompBlock : public CompBase {
public:
    OptoStompBlock() : CompBase(kOptoStompBlockDescriptor) {}

protected:
    void prepareComp(double sampleRate) override
    {
        fLed.prepare(sampleRate, 1.0, 15.0);
        fCellAttack = 1.0f - coef(sampleRate, 6.0);
        fPerSecond = static_cast<float>(1.0 / sampleRate);
    }

    void resetComp() override
    {
        fLed.reset();
        fConductance = 0.0f;
    }

    // filters: 0 Tone
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
            fFilters[ch][0].setHighShelf(fSampleRate, nyquistSafe(2500.0), knob(kOptoStompTone));
        const float sustainDb = 40.0f * knob(kOptoStompSustain) / 100.0f;
        fLedDrive = dbToGain(sustainDb);
        fMakeup = dbToGain(0.3f * sustainDb); // a little automatic make-up
        fLevel = dbToGain(knob(kOptoStompLevel));
        fBlend = knob(kOptoStompBlend) / 100.0f;
    }

    void frame(float* x, int channels) override
    {
        const float in = channels > 1 ? std::max(std::fabs(x[0]), std::fabs(x[1])) : std::fabs(x[0]);
        const float light = fLed.process(in) * fLedDrive;
        // the photoresistor's conductance for this much light: it grows a little slower than the light, so the ratio
        // rises gently with the level (about 3:1 when it's working hard)
        const float target = light > 1e-6f ? std::exp(0.7f * std::log(light)) : 0.0f;
        if (target > fConductance)
        {
            fConductance += (target - fConductance) * fCellAttack;
        }
        else
        {
            // it recovers quickly while bright, then slower and slower as it darkens
            const float tau = 0.06f + 0.6f / (1.0f + fConductance);
            fConductance += (target - fConductance) * std::min(fPerSecond / tau, 1.0f);
        }
        // the cell shunts the signal: a divider
        const float gain = fMakeup / (1.0f + fConductance);
        for (int ch = 0; ch < channels; ++ch)
        {
            const float wet = fFilters[ch][0].process(x[ch] * gain);
            x[ch] = (x[ch] + (wet - x[ch]) * fBlend) * fLevel;
        }
        fReduction = 20.0f * std::log10(1.0f + fConductance);
    }

private:
    EnvelopeFollower fLed;
    float fCellAttack = 0.0f, fPerSecond = 0.0f;
    float fConductance = 0.0f;
    float fLedDrive = 1.0f, fMakeup = 1.0f, fLevel = 1.0f, fBlend = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// FET Limiter

constexpr const char* kFetRatioNames[] = { "4:1", "8:1", "12:1", "20:1", "All" };
constexpr float kFetThreshold = -10.0f; // dBFS, after Input, at 4:1
constexpr float kFetLevel = 0.316f;     // ... as a level

// The FET, a resistor that bends with the voltage across it (mostly the 2nd harmonic), scaled to the threshold's level, near
// which it works: `amount` of it
float fetColour(float v, float amount)
{
    const float u = v / kFetLevel;
    return v + amount * u * u / (1.0f + u * u) * (kFetLevel - 0.6f * v);
}

class FetLimiterBlock : public CompBase {
public:
    FetLimiterBlock() : CompBase(kFetLimiterBlockDescriptor) {}

protected:
    void resetComp() override { fGr.reset(); }

    void design() override
    {
        const int ratio = std::clamp(choice(kFetRatio), 0, 4);
        static constexpr float kRatios[] = { 4.0f, 8.0f, 12.0f, 20.0f };
        static constexpr float kKnees[] = { 4.0f, 3.0f, 2.0f, 1.0f };
        const bool all = ratio == 4;
        // All buttons in: past the threshold the output falls again (it over-compresses), the attack lags, so the start of a note
        // gets through, and it distorts more. A higher ratio also has a higher threshold.
        fSlope = all ? 1.1f : 1.0f - 1.0f / kRatios[ratio];
        fKnee = all ? 0.0f : kKnees[ratio];
        fThreshold = kFetThreshold + (all ? 0.0f : static_cast<float>(ratio));
        fFetAmount = all ? 0.16f : 0.04f;
        // The release is the programme's: a short peak is let go in Release, a long passage in part more slowly
        const double release = knob(kFetRelease) * (all ? 0.7 : 1.0);
        fGr.setTimes(fSampleRate, knob(kFetAttack) * (all ? 3.0 : 1.0), release, 400.0, 3.0 * release, all ? 0.0f : 0.35f);
        const float input = knob(kFetInput);
        fInput = dbToGain(input);
        fOutput = dbToGain(knob(kFetOutput) - input); // the level stays put as Input pushes it harder
        fMix = knob(kFetMix) / 100.0f;
    }

    void frame(float* x, int channels) override
    {
        const float peak = (channels > 1 ? std::max(std::fabs(x[0]), std::fabs(x[1])) : std::fabs(x[0])) * fInput;
        const float reduction = fGr.process(kneeExcess(levelDb(peak) - fThreshold, fKnee) * fSlope);
        const float gain = reductionGain(reduction);
        // the FET and the class-A output amplifier (it clips about 6 dB over full scale), which grits up when Input
        // pushes it
        const float fet = std::min(reduction / 20.0f, 1.0f) * fFetAmount;
        for (int ch = 0; ch < channels; ++ch)
        {
            const float y = fOversampler[ch][0].process(x[ch] * fInput * gain, [fet](float v) {
                return shaper::asymmetric(fetColour(v, fet), 2.0f, 1.6f);
            });
            const float wet = dcBlock(ch, y) * fOutput;
            const float dry = dryInPhase(ch, x[ch], fMix);
            x[ch] = dry + (wet - dry) * fMix;
        }
        fReduction = reduction;
    }

private:
    TwoPartReduction fGr;
    float fSlope = 0.75f, fKnee = 4.0f, fThreshold = kFetThreshold, fFetAmount = 0.04f;
    float fInput = 1.0f, fOutput = 1.0f, fMix = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Squash Comp

constexpr const char* kSquashAttackNames[] = { "Fast", "Slow" };
constexpr float kSquashCeiling = 0.1f; // where notes are held (peaks at -20 dBFS)
constexpr float kOtaInput = 0.5f;      // the OTA's input: a hot guitar bends it, whatever its gain
constexpr double kFastDrain = 60.0, kSlowDrain = 15.0; // of the bias a second, for each ceiling's worth over it
constexpr float kOtaRail = 0.4f;       // what its output stage can put out: a pick before the squeeze stops there

class SquashCompBlock : public CompBase {
public:
    SquashCompBlock() : CompBase(kSquashCompBlockDescriptor) {}

protected:
    void prepareComp(double sampleRate) override { fLevel.setWindow(sampleRate, kLevelMs); }

    void resetComp() override
    {
        fLevel.reset();
        fBias = 1.0f;
    }

    // filters: 0 the OTA circuit's darker top
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
            fFilters[ch][0].setLowPass(fSampleRate, nyquistSafe(6500.0), 0.7);
        // The capacitor refills through its resistor (about 1 s until the gain is back), and a transistor drains it while
        // the output's peaks are over the ceiling, harder the further over they are: 5 ms for a firm pick, or 20
        fRefill = static_cast<float>(1.0 / (1.0 * fSampleRate));
        fDrain = static_cast<float>((choice(kSquashAttack) == 1 ? kSlowDrain : kFastDrain) / fSampleRate);
        fMaxGain = dbToGain(36.0f * knob(kSquashSustain) / 100.0f);
        fOutput = dbToGain(knob(kSquashLevel));
        fBlend = knob(kSquashBlend) / 100.0f;
    }

    void frame(float* x, int channels) override
    {
        // The OTA's gain is its bias current, at most Sustain's: quiet notes come up by up to that. Its output's peaks are
        // what the detector hears (worked out from the input's, so low notes don't waver), and it takes the bias away until
        // they're at the ceiling; as the note dies the bias comes back, and the note stays at the same level until there's no
        // more to give.
        const float gain = fMaxGain * fBias;
        const auto ota = [gain](float v) {
            return kOtaRail * shaper::medium(gain * kOtaInput * shaper::soft(v / kOtaInput) / kOtaRail);
        };
        float in = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            in = std::max(in, std::fabs(x[ch]));
        const float over = std::max(ota(fLevel.process(in)) / kSquashCeiling - 1.0f, 0.0f);
        for (int ch = 0; ch < channels; ++ch)
        {
            const float wet = fFilters[ch][0].process(fOversampler[ch][0].process(x[ch], ota));
            const float dry = dryInPhase(ch, x[ch], fBlend);
            x[ch] = (dry + (wet - dry) * fBlend) * fOutput;
        }
        // (the drain is a current, whatever's left in the capacitor, so a hard squeeze holds as tightly as a light one)
        fBias += (1.0f - fBias) * fRefill;
        fBias *= fBias / (fBias + fDrain * over);
        fReduction = -20.0f * std::log10(fBias);
    }

private:
    PeakHold fLevel;
    float fBias = 1.0f; // of the most Sustain allows
    float fRefill = 0.0f, fDrain = 0.0f;
    float fMaxGain = 1.0f, fOutput = 1.0f, fBlend = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Multiband Comp

class MultiCompBlock : public CompBase {
public:
    MultiCompBlock() : CompBase(kMultiCompBlockDescriptor) {}

protected:
    void prepareComp(double sampleRate) override
    {
        // half a cycle of the lowest note each band holds, and a little more (a low B's cycle is 32 ms)
        static constexpr double kWindowMs[] = { 18.0, 8.0, 3.0 };
        for (int b = 0; b < kBands; ++b)
            fBand[b].level.setWindow(sampleRate, kWindowMs[b]);
    }

    void resetComp() override
    {
        for (Band& band : fBand)
        {
            band.level.reset();
            band.reduction = 0.0f;
        }
        for (Heard& heard : fHeard)
            heard = {};
    }

    void design() override
    {
        const double low = knob(kMultiLowSplit), high = std::max<double>(knob(kMultiHighSplit), 1.5 * low);
        fLowPass[0].setLowPass(fSampleRate, low);
        fHighPass[0].setHighPass(fSampleRate, low);
        fAround[0].setAllPass(fSampleRate, low);
        fLowPass[1].setLowPass(fSampleRate, high);
        fHighPass[1].setHighPass(fSampleRate, high);
        fAround[1].setAllPass(fSampleRate, high);

        // Where each band's playing peaks, straight into an interface (the recordings: a bass is all lows, -26 dBFS,
        // its highs near -70; a guitar's mids are its loudest, -26, its highs near -45, louder after an amp), and how far
        // Comp brings the threshold under that
        static constexpr float kUsual[] = { -24.0f, -28.0f, -42.0f };
        static constexpr double kAttack[] = { 1.6, 1.0, 0.5 }, kRelease[] = { 1.4, 1.0, 0.7 };
        const float amount = knob(kMultiComp) / 100.0f;
        fSlope = 1.0f - 1.0f / knob(kMultiRatio);
        for (int b = 0; b < kBands; ++b)
        {
            Band& band = fBand[b];
            const float under = kDeepest * amount;
            band.threshold = kUsual[b] + kKnee / 2.0f - under;
            band.attack = coef(fSampleRate, knob(kMultiAttack) * kAttack[b]);
            band.release = coef(fSampleRate, knob(kMultiRelease) * kRelease[b]);
            // most of what usual playing loses is given back
            band.makeup = kGivenBack * kneeExcess(kUsual[b] - band.threshold, kKnee) * fSlope + knob(kMultiLow + b);
        }
        fBlend = knob(kMultiBlend) / 100.0f;
        fLevel = dbToGain(knob(kMultiLevel));
    }

    void frame(float* x, int channels) override
    {
        float bands[2][kBands], dry[2];
        for (int ch = 0; ch < channels; ++ch)
        {
            Heard& h = fHeard[ch];
            const float low = fLowPass[0].process(fLowPass[0].process(x[ch], h.low[0]), h.low[1]);
            const float rest = fHighPass[0].process(fHighPass[0].process(x[ch], h.rest[0]), h.rest[1]);
            // the lows turned round as the upper crossover turns the others, so the three add up
            bands[ch][0] = fAround[1].process(low, h.lowAround);
            bands[ch][1] = fLowPass[1].process(fLowPass[1].process(rest, h.mid[0]), h.mid[1]);
            bands[ch][2] = fHighPass[1].process(fHighPass[1].process(rest, h.high[0]), h.high[1]);
            // ... and the clean side as all of them are
            dry[ch] = fAround[1].process(fAround[0].process(x[ch], h.dry[0]), h.dry[1]);
        }
        float wet[2] = {};
        fReduction = 0.0f;
        for (int b = 0; b < kBands; ++b)
        {
            Band& band = fBand[b];
            const float peak = channels > 1 ? std::max(std::fabs(bands[0][b]), std::fabs(bands[1][b])) : std::fabs(bands[0][b]);
            const float over = levelDb(band.level.process(peak)) - band.threshold;
            // the attack lets so much of a hit through and no more: out of silence all the make-up is on
            const float wanted = kneeExcess(over, kKnee) * fSlope;
            band.reduction = std::max(follow(band.reduction, wanted, band.attack, band.release), wanted - kLetThrough);
            const float gain = reductionGain(band.reduction - band.makeup);
            for (int ch = 0; ch < channels; ++ch)
                wet[ch] += bands[ch][b] * gain;
            fReduction = std::max(fReduction, band.reduction);
        }
        for (int ch = 0; ch < channels; ++ch)
            x[ch] = (dry[ch] + (wet[ch] - dry[ch]) * fBlend) * fLevel;
    }

private:
    static constexpr int kBands = 3;
    static constexpr float kKnee = 8.0f;
    static constexpr float kDeepest = 28.0f;   // dB under where the band usually peaks, with Comp all the way up
    static constexpr float kGivenBack = 0.65f;
    static constexpr float kLetThrough = 18.0f; // dB

    struct Band {
        PeakHold level;
        float threshold = 0.0f, makeup = 0.0f, attack = 0.0f, release = 0.0f, reduction = 0.0f;
    };
    struct Heard {
        Biquad::History low[2], rest[2], lowAround, mid[2], high[2], dry[2];
    };

    Biquad fLowPass[2], fHighPass[2], fAround[2];
    Heard fHeard[2];
    Band fBand[kBands];
    float fSlope = 0.75f, fBlend = 1.0f, fLevel = 1.0f;
};

} // namespace

// The defaults suit a guitar straight into an interface, whose peaks are at -25 to -5 dBFS and mostly near -20: a few dB
// of reduction on the louder notes, made up for, so switching a pedal on changes the sound and hardly the loudness

const BlockDescriptor kDiodeBridgeBlockDescriptor = {
    "diodebridge",
    "Diode Bridge",
    Category::Dynamics,
    kBridgeParamCount,
    {
        ParamSpec { "Threshold", "dB", -40.0f, 0.0f, -30.0f, ParamScale::Linear },
        ParamSpec { "Ratio", "", 0.0f, 4.0f, 1.0f, ParamScale::Choice, kBridgeRatioNames },
        ParamSpec { "Recovery", "", 0.0f, 5.0f, 4.0f, ParamScale::Choice, kRecoveryNames },
        ParamSpec { "Limit", "dB", -24.0f, 0.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Gain", "dB", -6.0f, 24.0f, 2.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new DiodeBridgeBlock()); },
    -1, -1, false,
    "Reduction",
};

const BlockDescriptor kConsoleCompBlockDescriptor = {
    "consolecomp",
    "Console Comp",
    Category::Dynamics,
    kConsoleParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Threshold", "dB", -40.0f, 0.0f, -28.0f, ParamScale::Linear },
        ParamSpec { "Ratio", "", 0.0f, 4.0f, 2.0f, ParamScale::Choice, kBridgeRatioNames },
        ParamSpec { "Attack", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kConsoleAttackNames },
        ParamSpec { "Release", "ms", 50.0f, 3000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Level", "dB", -24.0f, 24.0f, 1.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ConsoleCompBlock()); },
    -1, -1, false,
    "Reduction",
};

const BlockDescriptor kOptoLevelerBlockDescriptor = {
    "optoleveler",
    "Opto Leveler",
    Category::Dynamics,
    kLevelerParamCount,
    {
        ParamSpec { "Peak Reduction", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Gain", "dB", -12.0f, 24.0f, 3.0f, ParamScale::Linear },
        ParamSpec { "Mode", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kLevelerModeNames },
        ParamSpec { "Emphasis", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new OptoLevelerBlock()); },
    -1, -1, false,
    "Reduction",
};

const BlockDescriptor kOptoStompBlockDescriptor = {
    "optostomp",
    "Opto Stomp",
    Category::Dynamics,
    kOptoStompParamCount,
    {
        ParamSpec { "Sustain", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "dB", -6.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, -2.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new OptoStompBlock()); },
    -1, -1, false,
    "Reduction",
};

const BlockDescriptor kFetLimiterBlockDescriptor = {
    "fetlimiter",
    "FET Limiter",
    Category::Dynamics,
    kFetParamCount,
    {
        ParamSpec { "Input", "dB", 0.0f, 48.0f, 22.0f, ParamScale::Linear },
        ParamSpec { "Output", "dB", -24.0f, 24.0f, 4.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 0.02f, 0.8f, 0.3f, ParamScale::Log },
        ParamSpec { "Release", "ms", 50.0f, 1100.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Ratio", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kFetRatioNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new FetLimiterBlock()); },
    -1, -1, false,
    "Reduction",
};

const BlockDescriptor kSquashCompBlockDescriptor = {
    "squashcomp",
    "Squash Comp",
    Category::Dynamics,
    kSquashParamCount,
    {
        ParamSpec { "Sustain", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Attack", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kSquashAttackNames },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, -6.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new SquashCompBlock()); },
    -1, -1, false,
    "Reduction",
    36.0f,
};

const BlockDescriptor kMultiCompBlockDescriptor = {
    "multicomp",
    "Multiband Comp",
    Category::Dynamics,
    kMultiParamCount,
    {
        ParamSpec { "Comp", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Low", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mid", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "High", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Low Split", "Hz", 60.0f, 600.0f, 200.0f, ParamScale::Log },
        ParamSpec { "High Split", "Hz", 800.0f, 6000.0f, 2000.0f, ParamScale::Log },
        ParamSpec { "Ratio", ":1", 1.5f, 20.0f, 4.0f, ParamScale::Log },
        ParamSpec { "Attack", "ms", 1.0f, 100.0f, 12.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 40.0f, 1000.0f, 180.0f, ParamScale::Log },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new MultiCompBlock()); },
    -1, -1, false,
    "Reduction", 24.0f, MeterStyle::Reduction, false, false, false,
    "multi band compressor bass spectracomp", // alsoFoundBy
};

} // namespace lunarrig
