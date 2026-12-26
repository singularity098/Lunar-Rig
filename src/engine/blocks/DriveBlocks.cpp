// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/DriveBlocks.hpp"

#include "engine/blocks/DriveCircuits.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/CleanPath.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

// Knobs that glide redesign filters and circuits every kUpdateInterval samples
constexpr uint32_t kUpdateInterval = 32;

// What the drive pedals share: two channels of oversamplers, smoothed drive/tone/level/mix, and the loop. A pedal
// implements design() (its circuit or filters, for the current type and knobs), rest() (what they start from) and
// drive() (one sample, one channel).
class DriveBase : public Block {
public:
    DriveBase()
    {
        fDrive.snap(0.5f);
        fTone.snap(0.5f);
        fBias.snap(0.5f);
        fLevel.snap(1.0f);
        fMix.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Oversampler4x& os : fOversampler)
            os.prepare();
        fDrive.prepare(sampleRate, 0.03);
        fTone.prepare(sampleRate / kUpdateInterval, 0.03);
        fBias.prepare(sampleRate / kUpdateInterval, 0.03);
        fLevel.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fDuckStep = static_cast<float>(1.0 / (0.005 * sampleRate));
        for (OnePole& filter : fCoupling)
            filter.setLowPass(circuitRate(), 5.0);
        reset();
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            updateBlend(fNextType);
            for (Smoother* s : { &fDrive, &fTone, &fBias, &fLevel, &fMix })
                s->snap(s->target());
            fDuck = 1.0f;
            start(fNextType);
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fCounter >= kUpdateInterval)
            {
                fCounter = 0;
                const bool tone = fTone.advance(), bias = fBias.advance();
                if (tone || bias || !fDrive.settled())
                    design();
            }
            // a new type starts from rest, so the old one fades out and it fades in
            if (fNextType != fType)
            {
                fDuck -= fDuckStep;
                if (fDuck <= 0.0f)
                {
                    fDuck = 0.0f;
                    start(fNextType);
                }
            }
            else if (fDuck < 1.0f)
            {
                fDuck = std::min(1.0f, fDuck + fDuckStep);
            }
            fDrive.next();
            fMix.next();
            const float level = fLevel.next() * fDuck;
            nextFrame(io, numChannels, i);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                io[ch][i] = drive(ch, io[ch][i]) * level;
        }
    }

    void reset() override
    {
        for (Oversampler4x& os : fOversampler)
            os.reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            for (Biquad& filter : fFilters[ch])
                filter.reset();
            fCoupling[ch].reset();
            fTurn[ch].reset();
        }
        fSnap = true;
    }

protected:
    virtual void design() = 0;
    virtual void rest() {}
    virtual float drive(uint32_t ch, float x) = 0;
    // Before a frame's channels are processed
    virtual void nextFrame(float* const* /*io*/, uint32_t /*numChannels*/, uint32_t /*frame*/) {}

    // What a pedal's Blend (0 clean, 1 driven) goes by, for each type
    struct Blend {
        double turnHz; // the clean side's phase goes with the circuit's lows: half a turn under this, or they'd cancel
        double louder; // dB the driven side is louder than the clean one: in the middle they're equal
    };
    virtual Blend blend(int /*type*/) const { return { 0.0, 0.0 }; }

    void setBlend(float value)
    {
        fBlend = value / 100.0f;
        updateBlend(fType);
    }
    // For the pedals that got their Blend later: all driven until the config says their slot is that
    void configureBlend(const nlohmann::json& config)
    {
        fHasBlend = config.is_object() && config.contains(kDriveBlendKey);
        updateBlend(fType);
    }

    void setType(float value) { fNextType = std::clamp(static_cast<int>(value), 0, 2); }

    // Runs `circuit` (volts in, volts out) at 4x the sample rate. A pedal's volume pot wide open is anything from half
    // a volt to several, so `makeup` brings each type to about the same loudness with Level at 0 dB.
    template <typename F>
    float volts(uint32_t ch, float x, double makeup, F&& circuit)
    {
        return volts(ch, x, makeup, fMix.value(), circuit);
    }

    template <typename F>
    float volts(uint32_t ch, float x, double makeup, float wet, F&& circuit)
    {
        const double out = makeup / drives::kVoltsAtFullScale;
        // the dry share takes the same way through the oversampler, or the two would comb where they're mixed
        return fOversampler[ch].process(x, [&](float v) {
            const float y = static_cast<float>(out * circuit(v * drives::kVoltsAtFullScale));
            const float dry = fTurns ? fTurn[ch].process(v) : v;
            return dry + (fCoupling[ch].highPass(y) - dry) * wet;
        });
    }

    double circuitRate() const { return 4.0 * fSampleRate; }

    double fSampleRate = 48000.0;
    int fType = 0;
    Oversampler4x fOversampler[2];
    Biquad fFilters[2][2];
    Smoother fDrive, fTone, fBias, fLevel, fMix;

private:
    void start(int type)
    {
        fType = type;
        updateBlend(type);
        design();
        rest();
    }

    void updateBlend(int type)
    {
        const Blend b = blend(type);
        fTurns = b.turnHz > 0.0;
        for (HalfTurn& turn : fTurn)
            turn.set(circuitRate(), b.turnHz);
        if (fBlend < 0.0f) // it has a Mix, or none
            return;
        const float clean = (1.0f - fBlend) * dbToGain(static_cast<float>(b.louder));
        fMix.setTarget(fHasBlend ? fBlend / (fBlend + clean) : 1.0f);
    }

    OnePole fCoupling[2]; // the capacitor at every pedal's output: lopsided clipping leaves DC
    uint32_t fCounter = 0;
    int fNextType = 0;
    float fDuck = 1.0f, fDuckStep = 0.01f;
    HalfTurn fTurn[2];
    bool fTurns = false;
    float fBlend = -1.0f; // 0..1, once it's set
    bool fHasBlend = true;
    bool fSnap = true;
};

float dbToGainD(double db)
{
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

// ---------------------------------------------------------------------------------------------------------------------
// Overdrive

constexpr const char* kOdTypeNames[] = { "Screamer", "Blues", "Transparent" };

class OverdriveBlock : public DriveBase {
public:
    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kOdParamDrive: fDrive.setTarget(value / 100.0f); break;
        case kOdParamTone:  fTone.setTarget(value / 100.0f); break;
        case kOdParamLevel: fLevel.setTarget(dbToGain(value)); break;
        case kOdParamMix:   fMix.setTarget(value / 100.0f); break;
        case kOdParamType:  setType(value); break;
        }
    }

protected:
    void design() override
    {
        const double drive = fDrive.value(), tone = fTone.value();
        switch (static_cast<OverdriveType>(fType))
        {
        case OverdriveType::Screamer:    fScreamer.design(circuitRate(), drive, tone); break;
        case OverdriveType::Blues:       fBlues.design(circuitRate(), drive, tone); break;
        case OverdriveType::Transparent: fKlon.design(circuitRate(), drive, tone); break;
        }
    }

    void rest() override
    {
        switch (static_cast<OverdriveType>(fType))
        {
        case OverdriveType::Screamer:    fScreamer.rest(); break;
        case OverdriveType::Blues:       fBlues.rest(); break;
        case OverdriveType::Transparent: fKlon.rest(); break;
        }
    }

    float drive(uint32_t ch, float x) override
    {
        switch (static_cast<OverdriveType>(fType))
        {
        case OverdriveType::Screamer:
            return volts(ch, x, kScreamerMakeup, [&](double v) { return fScreamer.process(ch, v); });
        case OverdriveType::Blues:
            return volts(ch, x, kBluesMakeup, [&](double v) { return fBlues.process(ch, v); });
        case OverdriveType::Transparent:
            return volts(ch, x, kKlonMakeup, [&](double v) { return fKlon.process(ch, v); });
        }
        return x;
    }

private:
    static constexpr double kScreamerMakeup = 0.562;
    static constexpr double kBluesMakeup = 0.891;
    static constexpr double kKlonMakeup = 0.251;

    drives::Screamer fScreamer;
    drives::Bluesbreaker fBlues;
    drives::Klon fKlon;
};

// ---------------------------------------------------------------------------------------------------------------------
// Distortion

constexpr const char* kDistTypeNames[] = { "RAT", "DS-1", "Metal" };

class DistortionBlock : public DriveBase {
public:
    bool configure(const nlohmann::json& config) override
    {
        configureBlend(config);
        return true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kDistParamDrive: fDrive.setTarget(value / 100.0f); break;
        case kDistParamTone:  fTone.setTarget(value / 100.0f); break;
        case kDistParamLevel: fLevel.setTarget(dbToGain(value)); break;
        case kDistParamType:  setType(value); break;
        case kDistParamBlend: setBlend(value); break;
        }
    }

protected:
    Blend blend(int type) const override
    {
        constexpr Blend kBlends[] = { { 40.0, 16.5 }, { 95.0, 12.2 }, { 190.0, 12.5 } };
        return kBlends[type];
    }

    void design() override
    {
        const double drive = fDrive.value(), tone = fTone.value();
        switch (static_cast<DistortionType>(fType))
        {
        case DistortionType::Rat:   fRat.design(circuitRate(), drive, tone); break;
        case DistortionType::Ds1:   fDs1.design(circuitRate(), drive, tone); break;
        case DistortionType::Metal: fMetal.design(circuitRate(), drive, tone); break;
        }
    }

    void rest() override
    {
        switch (static_cast<DistortionType>(fType))
        {
        case DistortionType::Rat:   fRat.rest(); break;
        case DistortionType::Ds1:   fDs1.rest(); break;
        case DistortionType::Metal: fMetal.rest(); break;
        }
    }

    float drive(uint32_t ch, float x) override
    {
        switch (static_cast<DistortionType>(fType))
        {
        case DistortionType::Rat:
            return volts(ch, x, kRatMakeup, [&](double v) { return fRat.process(ch, v); });
        case DistortionType::Ds1:
            return volts(ch, x, kDs1Makeup, [&](double v) { return fDs1.process(ch, v); });
        case DistortionType::Metal:
            return volts(ch, x, kMetalMakeup, [&](double v) { return fMetal.process(ch, v); });
        }
        return x;
    }

private:
    static constexpr double kRatMakeup = 0.841;
    static constexpr double kDs1Makeup = 1.58;
    static constexpr double kMetalMakeup = 0.216;

    drives::Rat fRat;
    drives::Ds1 fDs1;
    drives::Metal fMetal;
};

// ---------------------------------------------------------------------------------------------------------------------
// Fuzz

constexpr const char* kFuzzTypeNames[] = { "Face", "Muff", "Octave" };

// The Fuzz Face's second collector resistor: 8.2k at 50%, up to 100k below it, where the transistor sits saturated and
// only lets the loud parts of the wave through, and down to 2.5k above it
double biasedCollector(double bias)
{
    const double from = 2.0 * bias - 1.0; // -1 .. 1
    return 8.2e3 * std::pow(from < 0.0 ? 100.0 / 8.2 : 8.2 / 2.5, -from);
}

class FuzzBlock : public DriveBase {
public:
    bool configure(const nlohmann::json& config) override
    {
        configureBlend(config);
        return true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kFuzzParamFuzz:  fDrive.setTarget(value / 100.0f); break;
        case kFuzzParamTone:  fTone.setTarget(value / 100.0f); break;
        case kFuzzParamLevel: fLevel.setTarget(dbToGain(value)); break;
        case kFuzzParamBias:  fBias.setTarget(value / 100.0f); break;
        case kFuzzParamType:  setType(value); break;
        case kFuzzParamBlend: setBlend(value); break;
        }
    }

    void reset() override
    {
        DriveBase::reset();
        fTreble[0].reset();
        fTreble[1].reset();
    }

protected:
    Blend blend(int type) const override
    {
        constexpr Blend kBlends[] = { { 17.0, 11.8 }, { 38.0, 14.9 }, { 0.0, 9.2 } };
        return kBlends[type];
    }

    void design() override
    {
        const double fuzz = fDrive.value(), tone = fTone.value();
        switch (static_cast<FuzzType>(fType))
        {
        case FuzzType::Face:   fFace.design(circuitRate(), fuzz, biasedCollector(fBias.value())); break;
        case FuzzType::Muff:   fMuff.design(circuitRate(), fuzz, tone); break;
        case FuzzType::Octave: fOctave.design(circuitRate(), fuzz); break;
        }
        // the Face and the Octavia have no tone knob: ours takes highs off, and none all the way up
        for (OnePole& filter : fTreble)
            filter.setLowPass(circuitRate(), 800.0 * std::pow(56.0, tone));
    }

    void rest() override
    {
        switch (static_cast<FuzzType>(fType))
        {
        case FuzzType::Face:   fFace.rest(); break;
        case FuzzType::Muff:   fMuff.rest(); break;
        case FuzzType::Octave: fOctave.rest(); break;
        }
    }

    float drive(uint32_t ch, float x) override
    {
        switch (static_cast<FuzzType>(fType))
        {
        case FuzzType::Face:
            return volts(ch, x, kFaceMakeup, [&](double v) {
                return fTreble[ch].lowPass(static_cast<float>(fFace.process(ch, v)));
            });
        case FuzzType::Muff:
            return volts(ch, x, kMuffMakeup, [&](double v) { return fMuff.process(ch, v); });
        case FuzzType::Octave:
            return volts(ch, x, kOctaveMakeup, [&](double v) {
                return fTreble[ch].lowPass(static_cast<float>(fOctave.process(ch, v)));
            });
        }
        return x;
    }

private:
    static constexpr double kFaceMakeup = 1.41;
    static constexpr double kMuffMakeup = 1.12;
    static constexpr double kOctaveMakeup = 0.501;

    drives::FuzzFace fFace;
    drives::BigMuff fMuff;
    drives::OctaveFuzz fOctave;
    OnePole fTreble[2];
};

// ---------------------------------------------------------------------------------------------------------------------
// Chainsaw

// (DriveBase's tone is the High knob, its bias the Low one)
class ChainsawBlock : public DriveBase {
public:
    ChainsawBlock()
    {
        fDrive.snap(1.0f);
        fTone.snap(1.0f);
        fBias.snap(1.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSawParamDrive: fDrive.setTarget(value / 100.0f); break;
        case kSawParamLow:   fBias.setTarget(value / 100.0f); break;
        case kSawParamHigh:  fTone.setTarget(value / 100.0f); break;
        case kSawParamLevel: fLevel.setTarget(dbToGain(value)); break;
        case kSawParamBlend: setBlend(value); break;
        }
    }

protected:
    Blend blend(int /*type*/) const override { return { 190.0, 12.5 }; }
    void design() override { fCircuit.design(circuitRate(), fDrive.value(), fBias.value(), fTone.value()); }
    void rest() override { fCircuit.rest(); }

    float drive(uint32_t ch, float x) override
    {
        return volts(ch, x, kMakeup, [&](double v) { return fCircuit.process(ch, v); });
    }

private:
    static constexpr double kMakeup = 0.114;

    drives::Chainsaw fCircuit;
};

// ---------------------------------------------------------------------------------------------------------------------
// Bender Fuzz

class BenderBlock : public DriveBase {
public:
    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kBenderParamAttack: fDrive.setTarget(value / 100.0f); break;
        case kBenderParamTone:   fTone.setTarget(value / 100.0f); break;
        case kBenderParamLevel:  fLevel.setTarget(dbToGain(value)); break;
        case kBenderParamBias:   fBias.setTarget(value / 100.0f); break;
        case kBenderParamBlend:  setBlend(value); break;
        }
    }

    void reset() override
    {
        DriveBase::reset();
        fTreble[0].reset();
        fTreble[1].reset();
    }

protected:
    Blend blend(int /*type*/) const override { return { 75.0, 12.0 }; }
    void design() override
    {
        fCircuit.design(circuitRate(), fDrive.value(), biasedCollector(fBias.value()));
        for (OnePole& filter : fTreble)
            filter.setLowPass(circuitRate(), 800.0 * std::pow(56.0, fTone.value()));
    }

    void rest() override { fCircuit.rest(); }

    float drive(uint32_t ch, float x) override
    {
        return volts(ch, x, kMakeup, [&](double v) {
            return fTreble[ch].lowPass(static_cast<float>(fCircuit.process(ch, v)));
        });
    }

private:
    static constexpr double kMakeup = 1.75;

    drives::ToneBender fCircuit;
    OnePole fTreble[2];
};

// ---------------------------------------------------------------------------------------------------------------------
// Boost

constexpr const char* kBoostTypeNames[] = { "Clean", "Treble", "Mid" };

class BoostBlock : public DriveBase {
public:
    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kBoostParamGain: fDrive.setTarget(dbToGain(value)); break;
        case kBoostParamTone: fTone.setTarget(value / 100.0f); break;
        case kBoostParamType: setType(value); break;
        }
    }

protected:
    // filters: 0 the mid boost's hump, 1 tone shelf
    void design() override
    {
        const double tone = fTone.value();
        for (auto& f : fFilters)
        {
            f[0].setPeak(fSampleRate, 800.0, 10.0, 0.8);
            f[1].setHighShelf(fSampleRate, 3000.0, -9.0 + 18.0 * tone);
        }
        if (static_cast<BoostType>(fType) == BoostType::Treble)
            fRangemaster.design(circuitRate());
    }

    void rest() override
    {
        if (static_cast<BoostType>(fType) == BoostType::Treble)
            fRangemaster.rest();
    }

    float drive(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        const float gain = fDrive.value();
        float y;
        if (static_cast<BoostType>(fType) == BoostType::Treble)
        {
            // Gain is the volume pot after the transistor, as on the pedal: all the way up at 24 dB
            y = gain * volts(ch, x, kTrebleMakeup, [&](double v) { return fRangemaster.process(ch, v); });
        }
        else
        {
            // a pedal's headroom: clean until about 2.0, then rounding off
            const float in = static_cast<BoostType>(fType) == BoostType::Mid ? f[0].process(x) : x;
            y = 2.0f * fOversampler[ch].process(0.5f * in * gain, shaper::hard);
        }
        return f[1].process(y);
    }

private:
    static constexpr double kTrebleMakeup = 0.045; // the pot 24 dB down, and 3

    drives::Rangemaster fRangemaster;
};

// ---------------------------------------------------------------------------------------------------------------------
// Envelope drive

class EnvDriveBlock : public DriveBase {
public:
    void prepare(double sampleRate, uint32_t maxFrames) override
    {
        DriveBase::prepare(sampleRate, maxFrames);
        fHold.setWindow(sampleRate, 17.0);
        updateEnvelope();
        fAmountSmooth.setLowPass(sampleRate, 30.0);
        for (int ch = 0; ch < 2; ++ch)
        {
            fCleanBottom[ch].set(sampleRate, kBottomHz);
            fCleanTop[ch].set(sampleRate, topHz());
        }
    }

    bool configure(const nlohmann::json& config) override
    {
        configureBlend(config);
        return true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kEnvDriveParamDrive:       fDrive.setTarget(value / 100.0f); break;
        case kEnvDriveParamRange:       fRange = value / 100.0f; break;
        case kEnvDriveParamSensitivity: fSensitivity = value / 100.0f; break;
        case kEnvDriveParamRelease:
            fReleaseMs = value;
            updateEnvelope();
            break;
        case kEnvDriveParamTone:  fTone.setTarget(value / 100.0f); break;
        case kEnvDriveParamLevel: fLevel.setTarget(dbToGain(value)); break;
        case kEnvDriveParamBlend: setBlend(value); break;
        }
    }

    void reset() override
    {
        DriveBase::reset();
        fHold.reset();
        fEnvelope.reset();
        fAmountSmooth.reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            fCleanLate[ch].reset();
            fCleanBottom[ch].reset();
            fCleanTop[ch].reset();
        }
        fGain = 1.0f;
        fMakeup = 1.0f;
    }

protected:
    // filters: 0 input high-pass, 1 tone shelf
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fFilters[ch][0].setHighPass(fSampleRate, kBottomHz);
            fFilters[ch][1].setHighShelf(fSampleRate, 1800.0, -12.0 + 18.0 * fTone.value());
            fPost[ch].setLowPass(fSampleRate, topHz());
        }
    }

    void nextFrame(float* const* io, uint32_t numChannels, uint32_t frame) override
    {
        // the playing level of whichever channel is louder, 0 at kWindow under the sensitivity point and 1 at it
        float in = std::fabs(io[0][frame]);
        if (numChannels > 1)
            in = std::max(in, std::fabs(io[1][frame]));
        // (its peaks held over a bass's low B, so the gain doesn't wobble along with a low note's wave)
        const float env = fEnvelope.process(fHold.process(in));
        const float envDb = env > 1e-7f ? 20.0f * std::log10(env) : -140.0f;
        const float topDb = -4.0f - 36.0f * fSensitivity;
        const float amount = std::clamp((envDb - topDb) / kWindow + 1.0f, 0.0f, 1.0f);
        const float total = std::clamp(fDrive.value() + fRange * fAmountSmooth.lowPass(amount), 0.0f, 1.0f);
        fGain = dbToGainD(40.0 * total);
        // make up for what the clipping does to the playing level, so soft notes stay soft and loud ones loud
        // whatever the gain: only the tone changes
        const float e = std::max(env, 1e-3f);
        const float clean = shaper::medium(e * fGain) / (e * fGain); // 1 unclipped, towards 0 the harder it clips
        // (a squared-off wave is louder than a clean one with the same peak)
        fMakeup = 1.0f / (fGain * clean * (1.0f + 0.55f * (1.0f - clean)));
    }

    float drive(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        const float clipped = fOversampler[ch].process(f[0].process(x) * fGain, shaper::medium) * fMakeup;
        const float driven = fPost[ch].process(f[1].process(clipped));
        // the clean side as late as the driven one and turned as its filters turn it, so the two don't cancel
        const float clean = -fCleanTop[ch].process(fCleanBottom[ch].process(fCleanLate[ch].process(x)));
        const float wet = fMix.value();
        return wet >= 1.0f ? driven : clean + (driven - clean) * wet;
    }

private:
    static constexpr double kBottomHz = 80.0;
    double topHz() const { return std::min(9000.0, 0.45 * fSampleRate); }
    void updateEnvelope() { fEnvelope.prepare(fSampleRate, 3.0, fReleaseMs); }

    // From soft picking to hard, dB
    static constexpr float kWindow = 24.0f;

    PeakHold fHold;
    EnvelopeFollower fEnvelope;
    OnePole fAmountSmooth;
    Biquad fPost[2];
    OversamplerDelay fCleanLate[2];
    HalfTurn fCleanBottom[2], fCleanTop[2];
    float fRange = 0.6f;
    float fSensitivity = 0.5f;
    float fReleaseMs = 150.0f;
    float fGain = 1.0f;
    float fMakeup = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Gated fuzz

class GatedFuzzBlock : public DriveBase {
public:
    GatedFuzzBlock()
    {
        fDrive.snap(0.7f);
        fBias.snap(0.7f);
    }

    void prepare(double sampleRate, uint32_t maxFrames) override
    {
        DriveBase::prepare(sampleRate, maxFrames);
        for (EnvelopeFollower& env : fEnvelope)
            env.prepare(sampleRate, 1.0, 60.0);
        fGateAttack = EnvelopeFollower::coef(sampleRate, 1.0);
        fGateRelease = EnvelopeFollower::coef(sampleRate, 20.0);
        fAliveStep = static_cast<float>(1.0 / (0.15 * sampleRate));
        for (HalfTurn& turn : fCleanTurn)
            turn.set(sampleRate, 45.0);
    }

    bool configure(const nlohmann::json& config) override
    {
        configureBlend(config);
        return true;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kGatedFuzzParamDrive: fDrive.setTarget(value / 100.0f); break;
        case kGatedFuzzParamGate:
            fGateThreshold = value <= 0.0f ? 0.0f : dbToGain(-80.0f + 0.6f * value);
            break;
        case kGatedFuzzParamComp:  fBias.setTarget(value / 100.0f); break;
        case kGatedFuzzParamStab:  fStab = value / 100.0f; break;
        case kGatedFuzzParamTone:  fTone.setTarget(value / 100.0f); break;
        case kGatedFuzzParamLevel: fLevel.setTarget(dbToGain(value)); break;
        case kGatedFuzzParamBlend: setBlend(value); break;
        }
    }

    void reset() override
    {
        DriveBase::reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            fEnvelope[ch].reset();
            fBand[ch].reset();
            fTreble[ch].reset();
            fClean[ch].reset();
            fCleanTurn[ch].reset();
            fLast[ch] = 0.0f;
            fOpen[ch] = false;
            fGate[ch] = 0.0f;
            fAlive[ch] = 0.0f;
        }
    }

protected:
    Blend blend(int /*type*/) const override { return { 0.0, 15.2 }; }

    void design() override
    {
        fCircuit.design(circuitRate(), fDrive.value(), collector(fBias.value()));
        for (OnePole& filter : fTreble)
            filter.setLowPass(circuitRate(), 800.0 * std::pow(56.0, fTone.value()));
    }

    void rest() override { fCircuit.rest(); }

    void nextFrame(float* const* /*io*/, uint32_t /*numChannels*/, uint32_t /*frame*/) override
    {
        if (fStab == fBandStab)
            return;
        fBandStab = fStab;
        // lower Stab: more feedback, and higher squeals
        fLoopGain = kFeedback * (1.0f - fStab) * (1.0f - fStab);
        for (Svf& band : fBand)
            band.set(fSampleRate, 200.0 * std::exp2(3.5 * (1.0 - fStab)), 3.0);
    }

    float drive(uint32_t ch, float x) override
    {
        const float env = fEnvelope[ch].process(x);
        // the gate opens at its threshold and closes 6 dB under it, so a note fading through it doesn't chatter
        fOpen[ch] = env > (fOpen[ch] ? 0.5f * fGateThreshold : fGateThreshold) || fGateThreshold <= 0.0f;
        const float open = fOpen[ch] ? 1.0f : 0.0f;
        fGate[ch] = open + (fGate[ch] - open) * (open > fGate[ch] ? fGateAttack : fGateRelease);
        // the feedback only lives while something is playing, so the squeal dies away once you stop
        fAlive[ch] = std::clamp(fAlive[ch] + (env > 6e-4f ? fAliveStep : -fAliveStep), 0.0f, 1.0f);

        const float feedback = fLoopGain * fAlive[ch] * fBand[ch].process(fLast[ch]).band * fBand[ch].k();
        const float y = volts(ch, x + feedback, kMakeup, 1.0f, [&](double v) {
            return fTreble[ch].lowPass(static_cast<float>(fCircuit.process(ch, v)));
        });
        fLast[ch] = y;
        // the clean side past the gate and out of the feedback, as late as the oversampling, its lows turned as Blend says
        const float clean = fCleanTurn[ch].process(fClean[ch].process(x));
        const float wet = fMix.value(), fuzz = y * fGate[ch];
        return wet >= 1.0f ? fuzz : clean + (fuzz - clean) * wet;
    }

private:
    static constexpr double kMakeup = 2;
    static constexpr float kFeedback = 0.35f;

    // The germanium pair's second collector resistor: normal at 100%, starved further and further below it
    static double collector(double comp) { return 8.2e3 * std::pow(200.0 / 8.2, 1.0 - comp); }

    drives::GatedFuzz fCircuit;
    OnePole fTreble[2];
    OversamplerDelay fClean[2];
    HalfTurn fCleanTurn[2];
    EnvelopeFollower fEnvelope[2];
    Svf fBand[2];
    float fLast[2] {};
    bool fOpen[2] {};
    float fGate[2] {};
    float fAlive[2] {};
    float fGateThreshold = 0.0f;
    float fGateAttack = 0.0f, fGateRelease = 0.0f, fAliveStep = 0.0f;
    float fStab = 1.0f;
    float fBandStab = -1.0f;
    float fLoopGain = 0.0f;
};

} // namespace

const BlockDescriptor kOverdriveBlockDescriptor = {
    "overdrive",
    "Overdrive",
    Category::Distortion,
    kOdParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kOdTypeNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new OverdriveBlock()); },
};

const BlockDescriptor kDistortionBlockDescriptor = {
    "distortion",
    "Distortion",
    Category::Distortion,
    kDistParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kDistTypeNames },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new DistortionBlock()); },
};

const BlockDescriptor kFuzzBlockDescriptor = {
    "fuzz",
    "Fuzz",
    Category::Distortion,
    kFuzzParamCount,
    {
        ParamSpec { "Fuzz", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kFuzzTypeNames },
        ParamSpec { "Bias", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new FuzzBlock()); },
};

const BlockDescriptor kChainsawBlockDescriptor = {
    "chainsaw",
    "Chainsaw",
    Category::Distortion,
    kSawParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Low", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "High", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ChainsawBlock()); },
    -1, -1, false,
    nullptr, 24.0f, MeterStyle::Reduction, false, false, false,
    "hm-2 hm2 heavy metal swedish death metal buzz", // alsoFoundBy
};

const BlockDescriptor kBenderBlockDescriptor = {
    "bender",
    "Bender Fuzz",
    Category::Distortion,
    kBenderParamCount,
    {
        ParamSpec { "Attack", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Bias", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BenderBlock()); },
    -1, -1, false,
    nullptr, 24.0f, MeterStyle::Reduction, false, false, false,
    "tone bender mkii mk2", // alsoFoundBy
};

const BlockDescriptor kBoostBlockDescriptor = {
    "boost",
    "Boost",
    Category::Distortion,
    kBoostParamCount,
    {
        ParamSpec { "Gain", "dB", 0.0f, 24.0f, 6.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kBoostTypeNames },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BoostBlock()); },
};

const BlockDescriptor kEnvDriveBlockDescriptor = {
    "envdrive",
    "Envelope Drive",
    Category::Distortion,
    kEnvDriveParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Range", "%", -100.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Sensitivity", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Release", "ms", 20.0f, 1000.0f, 150.0f, ParamScale::Log },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new EnvDriveBlock()); },
};

const BlockDescriptor kGatedFuzzBlockDescriptor = {
    "gatedfuzz",
    "Gated Fuzz",
    Category::Distortion,
    kGatedFuzzParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Gate", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Comp", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Stab", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new GatedFuzzBlock()); },
};

} // namespace lunarrig
