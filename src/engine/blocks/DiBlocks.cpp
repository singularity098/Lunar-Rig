// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/DiBlocks.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

// Knob changes redesign the filters (and the gains that go with them) every kUpdateInterval samples while they glide
constexpr uint32_t kUpdateInterval = 32;
constexpr double kGlideSeconds = 0.03;
constexpr int kMaxFilters = 12;
constexpr double kOversampling = 4.0;

// A level knob that is off at the bottom of its range (its last 3 dB fade out), not just 24 or 30 dB down
float dbToGainOrOff(float db, float bottom)
{
    return dbToGain(db) * std::clamp((db - bottom) / 3.0f, 0.0f, 1.0f);
}

// A preamp's Bass and Treble. A bass amp's data sheet gives what a knob does at a frequency ("12 dB at 40 Hz"), so that's
// where these reach it: the shelf's middle is over an octave further in, and its slope is a passive tone stack's, gentle.
// (Biquad's shelves have half of their gain at the frequency they're given.)
void setBass(Biquad& filter, double sampleRate, double hz, double gainDb)
{
    filter.setLowShelf(sampleRate, 2.2 * hz, 1.1 * gainDb, 0.6);
}

void setTreble(Biquad& filter, double sampleRate, double hz, double gainDb)
{
    filter.setHighShelf(sampleRate, hz / 2.2, 1.1 * gainDb, 0.6);
}

// What a switch sets (dB, or log2 of Hz), gliding there like a knob does: a filter that jumps clicks
template <size_t N>
class Glide {
public:
    void prepare(double updateRate)
    {
        for (Smoother& value : fValue)
            value.prepare(updateRate, kGlideSeconds);
    }

    void aim(const std::array<double, N>& target, bool now)
    {
        for (size_t i = 0; i < N; ++i)
        {
            if (now)
                fValue[i].snap(static_cast<float>(target[i]));
            else
                fValue[i].setTarget(static_cast<float>(target[i]));
        }
    }

    bool advance()
    {
        bool moved = false;
        for (Smoother& value : fValue)
            moved = value.advance() || moved;
        return moved;
    }

    double operator[](size_t i) const { return fValue[i].value(); }
    double hz(size_t i) const { return std::exp2(fValue[i].value()); }

private:
    std::array<Smoother, N> fValue;
};

// A triode and the capacitor in front of it, run at 4x. The curve bends sooner on the way to cut-off than towards the
// grid's side, which gives a little 2nd harmonic that grows with the level. Played hard, the grid starts to conduct on the
// peaks and charges the capacitor, which pushes the tube's working point off centre over the next 20 ms or so: that's
// what keeps the even harmonics (and a slight give) in a tube that's overdriven, where a fixed curve ends up square and
// odd. At unity for small signals, no output for no input.
class Triode {
public:
    void prepare(double sampleRate)
    {
        // 25 ms: also the stage's own high-pass, 6 Hz
        fLeak = static_cast<float>(1.0 - std::exp(-1.0 / (0.025 * kOversampling * sampleRate)));
        fCharging = kGridCurrent * fLeak;
    }

    void reset() { fCharge = 0.0f; }

    float process(float x)
    {
        const float grid = x - fCharge;
        fCharge += grid * fLeak + std::max(grid - kGridConducts, 0.0f) * fCharging;
        return (curve(grid + kBias) - curve(kBias)) * kUnity;
    }

private:
    static float curve(float x) { return shaper::asymmetric(x, 1.0f, 0.65f); }

    static constexpr float kBias = -0.08f;
    static constexpr float kUnity = 1.023f; // 1 / the curve's slope at kBias
    static constexpr float kGridConducts = 0.5f;
    static constexpr float kGridCurrent = 0.45f; // against the leak's
    float fLeak = 0.0f, fCharging = 0.0f;
    float fCharge = 0.0f;
};

// A signal transformer's core. What saturates it is the flux, the voltage summed over time, so a note an octave lower
// fills it twice as far at the same level, and the highs never do. As the core fills, it stops passing the lows: a rounder
// bottom with harmonics of the low notes, 3rds mostly, and a little 2nd from the magnetism left in the core. Everything
// above about 250 Hz goes past it.
class Transformer {
public:
    void prepare(double sampleRate)
    {
        fSplit = static_cast<float>(1.0 - std::exp(-2.0 * M_PI * 250.0 / sampleRate));
        // in units of a full-scale 40 Hz sine; leaks away under 4 Hz
        fSum = static_cast<float>(2.0 * M_PI * 40.0 / sampleRate);
        fLeak = static_cast<float>(2.0 * M_PI * 4.0 / sampleRate);
    }

    void reset() { fLow = fFlux = 0.0f; }

    // drive: how far a full-scale 40 Hz sine fills the core (1: into its bend)
    float process(float x, float drive)
    {
        fLow += (x - fLow) * fSplit;
        fFlux += fLow * fSum - fFlux * fLeak;
        return x + fLow * (passes(fFlux * drive + kResidual * std::min(drive, 1.0f)) - 1.0f);
    }

private:
    // the slope of a saturating curve: 1 while there's room in the core, kAir (what passes without one) when it's full
    static float passes(float flux)
    {
        const float d = 1.0f + flux * flux;
        return kAir + (1.0f - kAir) / (d * std::sqrt(d));
    }

    static constexpr float kAir = 0.3f;
    static constexpr float kResidual = 0.06f;
    float fSplit = 0.0f, fSum = 0.0f, fLeak = 0.0f;
    float fLow = 0.0f, fFlux = 0.0f;
};

// The clean side of a blend. The driven side comes out a few samples late (the oversampling) and its filters turn its
// phase, by half a turn at the ends of the bass's range: mixed with the untouched bass, the two cancel there (low E lost
// 13 dB at Blend 50%, and there was a hole at 2.5 to 4 kHz). So the driven side's filters are of the kinds an allpass can
// follow (a Q 0.5 high-pass, Linkwitz-Riley low-passes), and the clean side is given the same delay and the same turns: it
// stays flat, and at every setting of the blend the two add up.
class CleanPath {
public:
    void reset()
    {
        fLine.fill(0.0f);
        fIn = fOut = 0.0f;
        fPhaseIn = fPhaseOut = 0.0;
        fTop.reset();
    }

    // What the driven side has: DiBase::blendHighPass() at `highPassHz`, blendLowPass() at `lowPassHz`
    void match(double sampleRate, double highPassHz, double lowPassHz)
    {
        const double t = std::tan(M_PI * highPassHz / sampleRate);
        fPhase = (1.0 - t) / (1.0 + t);
        fTop.setAllPass(sampleRate, lowPassHz);
    }

    float process(float x) { return fTop.process(bottom(late(x))); }

    // The Oversampler4x's delay: 4.4 samples
    float late(float x)
    {
        const float four = fLine[fPos];
        fLine[fPos] = x;
        fPos = (fPos + 1) & 3u;
        const float y = kFraction * (four - fOut) + fIn;
        fIn = four;
        fOut = y;
        return y;
    }

    // The high-pass's turn
    float bottom(float x)
    {
        const double y = fPhase * (x + fPhaseOut) - fPhaseIn;
        fPhaseIn = x;
        fPhaseOut = y;
        return static_cast<float>(y);
    }

private:
    static constexpr float kFraction = 0.6f / 1.4f; // a first-order allpass that delays by 0.4 samples
    std::array<float, 4> fLine {};
    uint32_t fPos = 0;
    float fIn = 0.0f, fOut = 0.0f;
    double fPhase = 0.0, fPhaseIn = 0.0, fPhaseOut = 0.0;
    Biquad fTop;
};

// The gain reduction of an optical compressor's cell (a lamp and a photoresistor). It listens to its own output, so a
// slope s gives a ratio of 1 + s well over the threshold, coming in gently through a wide knee. (What it hears is worked
// out, the input less the reduction right now: a detector on the output itself keeps hearing the peak the cell has just
// turned down, and squashes the start of a note 14 dB too far.) Both halves of the cell attack together; one lets go in
// about 60 ms, the other in slowMinMs to slowMaxMs: the longer and harder it has been working (its history), the slower.
class OptoCell {
public:
    void prepare(double sampleRate, float slope, double attackMs, float slowMinMs, float slowMaxMs)
    {
        fSlope = slope;
        fDetector.prepare(sampleRate, 0.5, 25.0);
        fAttack = EnvelopeFollower::coef(sampleRate, attackMs * (1.0 + slope)); // (the loop makes it 1 + s times as fast)
        fFastRelease = EnvelopeFollower::coef(sampleRate, 60.0);
        fHistoryCoef = EnvelopeFollower::coef(sampleRate, 3000.0);
        fSamplesPerMs = static_cast<float>(sampleRate / 1000.0);
        fSlowMinMs = slowMinMs;
        fSlowRangeMs = slowMaxMs - slowMinMs;
    }

    void reset()
    {
        fDetector.reset();
        fFast = fSlow = fHistory = fReduction = 0.0f;
    }

    // The gain for this sample, from the input (the louder channel)
    float gain(float in, float thresholdDb, float kneeDb)
    {
        const float over = 20.0f * std::log10(fDetector.process(in) + 1e-9f) - fReduction - thresholdDb;
        float target = 0.0f;
        if (2.0f * over >= kneeDb)
            target = over * fSlope;
        else if (2.0f * over > -kneeDb)
            target = (over + 0.5f * kneeDb) * (over + 0.5f * kneeDb) / (2.0f * kneeDb) * fSlope;

        fHistory = fReduction + (fHistory - fReduction) * fHistoryCoef;
        const float slowMs = fSlowMinMs + fSlowRangeMs * std::clamp(fHistory / 12.0f, 0.0f, 1.0f);
        const float slowRelease = std::exp(-1.0f / (slowMs * fSamplesPerMs));
        fFast = target + (fFast - target) * (target > fFast ? fAttack : fFastRelease);
        fSlow = target + (fSlow - target) * (target > fSlow ? fAttack : slowRelease);
        fReduction = std::max(0.5f * (fFast + fSlow), 0.0f);
        return std::exp(-fReduction * 0.11512925f); // ln(10) / 20
    }

    float reduction() const { return fReduction; } // dB

private:
    EnvelopeFollower fDetector;
    float fSlope = 2.0f;
    float fAttack = 0.0f, fFastRelease = 0.0f, fHistoryCoef = 0.0f, fSamplesPerMs = 48.0f;
    float fSlowMinMs = 500.0f, fSlowRangeMs = 4500.0f;
    float fFast = 0.0f, fSlow = 0.0f, fHistory = 0.0f, fReduction = 0.0f;
};

// What the DI boxes share: their knobs (smoothed, in their own units; switches glide too, 0 to 1), filter banks, two
// oversamplers and a DC blocker per channel, and the loop. A box implements design() (filters and gains from the knobs)
// and sample() (one sample, one channel), and sidechain() if it needs every channel's sample first (a compressor).
class DiBase : public Block {
public:
    explicit DiBase(const BlockDescriptor& descriptor)
        : fDescriptor(descriptor)
    {
        for (int i = 0; i < fDescriptor.numParams; ++i)
            fKnob[static_cast<size_t>(i)].snap(fDescriptor.params[static_cast<size_t>(i)].def);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother& knob : fKnob)
            knob.prepare(updateRate(), kGlideSeconds);
        for (auto& pair : fOversampler)
            for (Oversampler4x& os : pair)
                os.prepare();
        for (OnePole& dc : fDcBlock)
            dc.setLowPass(sampleRate, 5.0);
        prepareBox(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        if (index < 0 || index >= fDescriptor.numParams)
            return;
        Smoother& knob = fKnob[static_cast<size_t>(index)];
        if (fDescriptor.params[static_cast<size_t>(index)].scale == ParamScale::Choice)
        {
            knob.snap(value); // (what it sets glides)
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
            for (Smoother& knob : fKnob)
                knob.snap(knob.target());
            fDesign = true;
        }
        if (fDesign)
        {
            fDesign = false;
            design();
            fSnap = false;
        }
        const uint32_t channels = std::min(numChannels, 2u);
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fCounter >= kUpdateInterval)
            {
                fCounter = 0;
                bool moved = glide();
                for (Smoother& knob : fKnob)
                    moved = knob.advance() || moved;
                if (moved)
                    design();
            }
            sidechain(io[0][i], channels > 1 ? io[1][i] : 0.0f);
            for (uint32_t ch = 0; ch < channels; ++ch)
                io[ch][i] = sample(ch, io[ch][i]);
        }
    }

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
        resetBox();
        fSnap = true;
    }

protected:
    virtual void prepareBox(double /*sampleRate*/) {}
    virtual void resetBox() {}
    virtual void design() = 0;
    virtual bool glide() { return false; } // moves what the switches set; true while it does
    virtual void sidechain(float /*left*/, float /*right*/) {}
    virtual float sample(uint32_t ch, float x) = 0;

    float knob(int index) const { return fKnob[static_cast<size_t>(index)].value(); }
    int choice(int index) const { return static_cast<int>(std::lround(knob(index))); }
    bool snapping() const { return fSnap; } // in design(): nothing to glide from
    double updateRate() const { return fSampleRate / kUpdateInterval; }
    double nyquistSafe(double hz) const { return std::min(hz, 0.45 * fSampleRate); }

    // Rumble and subsonics out before a gain stage. Low enough for a five-string: a low B (31 Hz) loses 0.4 dB, a low A
    // (27.5 Hz) 0.7 dB.
    void designInput(Biquad& filter) const { filter.setHighPass(fSampleRate, 18.0); }

    // The driven side's filters where it's blended with the clean bass (CleanPath)
    void blendHighPass(Biquad& filter, double hz) const { filter.setHighPass(fSampleRate, hz, 0.5); }

    void blendLowPass(Biquad& first, Biquad& second, double hz) const
    {
        first.setLowPass(fSampleRate, hz);
        second.setLowPass(fSampleRate, hz);
    }

    float dcBlock(uint32_t ch, float x) { return fDcBlock[ch].highPass(x); }

    double fSampleRate = 48000.0;
    Biquad fFilters[2][kMaxFilters];
    Oversampler4x fOversampler[2][2];

private:
    const BlockDescriptor& fDescriptor;
    std::array<Smoother, kParamsPerSlot> fKnob;
    OnePole fDcBlock[2];
    uint32_t fCounter = 0;
    bool fDesign = true;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------
// Studio DI

constexpr const char* kLowCutNames[] = { "Off", "30 Hz", "60 Hz", "100 Hz" };

class StudioDiBlock : public DiBase {
public:
    StudioDiBlock() : DiBase(kStudioDiBlockDescriptor) {}

protected:
    void prepareBox(double sampleRate) override
    {
        for (Transformer& core : fCore)
            core.prepare(sampleRate);
        fCut.prepare(updateRate());
    }

    void resetBox() override
    {
        for (Transformer& core : fCore)
            core.reset();
    }

    bool glide() override { return fCut.advance(); }

    // filters: 0 low cut, 1 air shelf, 2 the transformer's top
    void design() override
    {
        static constexpr double kLowCut[] = { 1.0, 30.0, 60.0, 100.0 }; // (off: 1 Hz)
        fCut.aim({ std::log2(kLowCut[std::clamp(choice(kStudioDiLowCut), 0, 3)]) }, snapping());
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            f[0].setHighPass(fSampleRate, fCut.hz(0));
            f[1].setHighShelf(fSampleRate, nyquistSafe(9000.0), knob(kStudioDiAir));
            f[2].setLowPass(fSampleRate, nyquistSafe(21000.0), 0.6);
        }
        // a big, clean core at 30%, a small one that a bass fills at 100%
        fIron = 18.0f * std::pow(knob(kStudioDiIron) / 100.0f, 2.2f);
        fLevel = dbToGain(knob(kStudioDiLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        const float y = fCore[ch].process(f[0].process(x), fIron);
        return f[2].process(f[1].process(dcBlock(ch, y))) * fLevel;
    }

private:
    Transformer fCore[2];
    Glide<1> fCut;
    float fIron = 0.0f, fLevel = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Valve DI

constexpr const char* kValveCharacterNames[] = { "Flat", "Deep", "Bright", "Mid", "Scoop", "Vintage" };

class ValveDiBlock : public DiBase {
public:
    ValveDiBlock() : DiBase(kValveDiBlockDescriptor) {}

protected:
    void prepareBox(double sampleRate) override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fTube[ch].prepare(sampleRate);
            fCore[ch].prepare(sampleRate);
        }
        fVoice.prepare(updateRate());
    }

    void resetBox() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fTube[ch].reset();
            fCore[ch].reset();
        }
    }

    bool glide() override { return fVoice.advance(); }

    // filters: 0 low shelf, 1 mid peak, 2 high shelf, 3 top (each voicing sets them)
    void design() override
    {
        struct Voicing {
            double lowHz, lowDb, midHz, midDb, midQ, highHz, highDb, topHz;
        };
        static constexpr Voicing kVoicings[] = {
            { 80.0, 0.0, 800.0, 0.0, 0.8, 4000.0, 0.0, 20000.0 },   // Flat
            { 80.0, 5.0, 800.0, -2.0, 0.8, 4000.0, 0.0, 20000.0 },  // Deep
            { 100.0, -1.0, 800.0, 0.0, 0.8, 3000.0, 5.0, 20000.0 }, // Bright
            { 80.0, 0.0, 800.0, 5.0, 0.8, 4000.0, 0.0, 20000.0 },   // Mid
            { 80.0, 3.0, 600.0, -6.0, 0.7, 4000.0, 3.0, 20000.0 },  // Scoop
            { 80.0, 0.0, 250.0, 3.0, 0.8, 4000.0, 0.0, 4500.0 },    // Vintage: warm, no top
        };
        const Voicing& v = kVoicings[std::clamp(choice(kValveDiCharacter), 0, 5)];
        fVoice.aim({ std::log2(v.lowHz), v.lowDb, std::log2(v.midHz), v.midDb, v.midQ, std::log2(v.highHz), v.highDb,
                     std::log2(v.topHz) },
                   snapping());
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            f[0].setLowShelf(fSampleRate, fVoice.hz(0), fVoice[1]);
            f[1].setPeak(fSampleRate, fVoice.hz(2), fVoice[3], fVoice[4]);
            f[2].setHighShelf(fSampleRate, fVoice.hz(5), fVoice[6]);
            f[3].setLowPass(fSampleRate, nyquistSafe(fVoice.hz(7)), 0.7);
        }
        const float warmth = knob(kValveDiWarmth) / 100.0f;
        // scaled back a little less than it's driven, for what the tube rounds off
        fDrive = dbToGain(24.0f * warmth);
        fBack = dbToGain(-21.0f * warmth);
        fIron = 1.5f * warmth;
        fLevel = dbToGain(knob(kValveDiLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        const float tube = fOversampler[ch][0].process(x * fDrive, [this, ch](float v) { return fTube[ch].process(v); });
        // the tube, then its output transformer, which fills as the tube is driven
        const float warm = fCore[ch].process(dcBlock(ch, tube) * fBack, fIron);
        return f[3].process(f[2].process(f[1].process(f[0].process(warm)))) * fLevel;
    }

private:
    Triode fTube[2];
    Transformer fCore[2];
    Glide<8> fVoice;
    float fDrive = 1.0f, fBack = 1.0f, fIron = 0.0f, fLevel = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Tube Preamp

constexpr const char* kTubeMidFreqNames[] = { "220 Hz", "450 Hz", "800 Hz", "1.6 kHz", "3 kHz" };

class TubePreampBlock : public DiBase {
public:
    TubePreampBlock() : DiBase(kTubePreampBlockDescriptor) {}

protected:
    void prepareBox(double sampleRate) override
    {
        for (auto& pair : fTube)
            for (Triode& tube : pair)
                tube.prepare(sampleRate);
        fMidHz.prepare(updateRate());
    }

    void resetBox() override
    {
        for (auto& pair : fTube)
            for (Triode& tube : pair)
                tube.reset();
    }

    bool glide() override { return fMidHz.advance(); }

    // filters: 0 input high-pass, 1 bass, 2 mid, 3 treble, 4-5 Ultra Lo (deep shelf, mid cut), 6 Ultra Hi, 7 top
    void design() override
    {
        static constexpr double kMidHz[] = { 220.0, 450.0, 800.0, 1600.0, 3000.0 };
        fMidHz.aim({ std::log2(kMidHz[std::clamp(choice(kTubePreMidFreq), 0, 4)]) }, snapping());
        const double ultraLo = knob(kTubePreUltraLo), ultraHi = knob(kTubePreUltraHi);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            designInput(f[0]);
            setBass(f[1], fSampleRate, 40.0, knob(kTubePreBass));
            f[2].setPeak(fSampleRate, fMidHz.hz(0), knob(kTubePreMid), 0.9);
            setTreble(f[3], fSampleRate, 4000.0, knob(kTubePreTreble));
            // Ultra Lo, as measured on the real amp: +2 dB at 40 Hz (with the mid cut's skirt taken off) and -10 dB at
            // 500 Hz. Ultra Hi: +9 dB at 8 kHz.
            setBass(f[4], fSampleRate, 40.0, 3.0 * ultraLo);
            f[5].setPeak(fSampleRate, 500.0, -10.5 * ultraLo, 0.6);
            setTreble(f[6], fSampleRate, 8000.0, 9.0 * ultraHi);
            f[7].setLowPass(fSampleRate, nyquistSafe(14000.0), 0.7);
        }
        // up to 26 dB into the first tube, then, after the tone stack, up to 12 dB into the second (which the lows the
        // stack boosts reach first); a little of it all shows as level
        const float gain = knob(kTubePreGain) / 100.0f;
        fGain = dbToGain(26.0f * gain);
        fBetween = dbToGain(-14.0f * gain);
        fOut = dbToGain(-6.5f * gain) * dbToGain(knob(kTubePreLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        auto& tube = fTube[ch];
        float y = fOversampler[ch][0].process(f[0].process(x) * fGain, [&tube](float v) { return tube[0].process(v); });
        y *= fBetween;
        for (int k = 1; k <= 6; ++k)
            y = f[k].process(y);
        // (a tube turns the wave over, so the second one works on the first one's other side)
        y = fOversampler[ch][1].process(y, [&tube](float v) { return -tube[1].process(-v); });
        return f[7].process(dcBlock(ch, y)) * fOut;
    }

private:
    Triode fTube[2][2];
    Glide<1> fMidHz;
    float fGain = 1.0f, fBetween = 1.0f, fOut = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Driver DI

class DriverDiBlock : public DiBase {
public:
    DriverDiBlock() : DiBase(kDriverDiBlockDescriptor) {}

protected:
    void prepareBox(double sampleRate) override
    {
        for (auto& pair : fTube)
            for (Triode& tube : pair)
                tube.prepare(sampleRate);
        for (CleanPath& clean : fClean)
            clean.match(sampleRate, kSpeakerBottom, kSpeakerTop);
    }

    void resetBox() override
    {
        for (auto& pair : fTube)
            for (Triode& tube : pair)
                tube.reset();
        for (CleanPath& clean : fClean)
            clean.reset();
    }

    // filters: 0 high-pass into the drive, 1 its mid push, 2-6 the speaker, 7 Presence, 8 Bass, 9 Treble
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            blendHighPass(f[0], kSpeakerBottom);
            f[1].setPeak(fSampleRate, 700.0, 4.0, 0.7);
            // a bass amp's miked speakers: the cab's bump, the scoop in the low mids, the cone's edge, then nothing above
            // about 5 kHz
            f[2].setPeak(fSampleRate, 90.0, 3.5, 0.9);
            f[3].setPeak(fSampleRate, 500.0, -7.0, 0.7);
            f[4].setPeak(fSampleRate, 2500.0, 3.5, 0.9);
            blendLowPass(f[5], f[6], kSpeakerTop);
            setTreble(f[7], fSampleRate, 4000.0, knob(kDriverPresence));
            setBass(f[8], fSampleRate, 80.0, knob(kDriverBass));
            setTreble(f[9], fSampleRate, 5000.0, knob(kDriverTreble));
        }
        // 6 to 42 dB into the amp's two tubes
        const float drive = knob(kDriverDrive) / 100.0f;
        fDrive[0] = dbToGain(6.0f + 18.0f * drive);
        fDrive[1] = dbToGain(18.0f * drive);
        // (scaled back so that a real bass stays about as loud, 0 to 3 dB up, wherever the knob is; so in the other drives)
        fAmpLevel = dbToGain(-6.0f - 35.0f * drive + 12.0f * drive * drive);
        fBlend = knob(kDriverBlend) / 100.0f;
        fLevel = dbToGain(knob(kDriverLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        auto& tube = fTube[ch];
        float driven = fOversampler[ch][0].process(f[1].process(f[0].process(x)) * fDrive[0], [this, &tube](float v) {
            return tube[1].process(tube[0].process(v) * fDrive[1]);
        });
        driven = dcBlock(ch, driven) * fAmpLevel;
        for (int k = 2; k <= 7; ++k)
            driven = f[k].process(driven);
        const float clean = fClean[ch].process(x);
        const float mix = clean + (driven - clean) * fBlend;
        return f[9].process(f[8].process(mix)) * fLevel;
    }

private:
    static constexpr double kSpeakerBottom = 35.0, kSpeakerTop = 5000.0;
    Triode fTube[2][2];
    CleanPath fClean[2];
    float fDrive[2] = { 1.0f, 1.0f };
    float fAmpLevel = 1.0f, fBlend = 1.0f, fLevel = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Modern Drive

class ModernDriveBlock : public DiBase {
public:
    ModernDriveBlock() : DiBase(kModernDriveBlockDescriptor) {}

protected:
    void prepareBox(double sampleRate) override
    {
        for (CleanPath& clean : fClean)
            clean.match(sampleRate, kBottom, kTop);
        // between the stages, 9 kHz: a high-gain stage has only so much bandwidth, and it keeps the next one's fizz down
        fSlewCoef = static_cast<float>(1.0 - std::exp(-2.0 * M_PI * 9000.0 / (kOversampling * sampleRate)));
    }

    void resetBox() override
    {
        for (CleanPath& clean : fClean)
            clean.reset();
        fSlew[0] = fSlew[1] = 0.0f;
    }

    // filters: 0 high-pass into the drive, 1 Grunt, 2 Attack, 3 and 8 top of the drive, 4 Bass, 5 Lo Mid, 6 Hi Mid,
    // 7 Treble
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            blendHighPass(f[0], kBottom);
            f[1].setLowShelf(fSampleRate, 150.0, -6.0 + 18.0 * knob(kModernGrunt) / 100.0);
            f[2].setHighShelf(fSampleRate, 2500.0, -6.0 + 18.0 * knob(kModernAttack) / 100.0);
            blendLowPass(f[3], f[8], kTop);
            setBass(f[4], fSampleRate, 80.0, knob(kModernBass));
            f[5].setPeak(fSampleRate, 500.0, knob(kModernLoMid), 1.0);
            f[6].setPeak(fSampleRate, 1500.0, knob(kModernHiMid), 1.0);
            setTreble(f[7], fSampleRate, 5000.0, knob(kModernTreble));
        }
        // 12 to 54 dB over two stages: the first rounds, the second squares off
        const float drive = knob(kModernDrive) / 100.0f;
        fDrive[0] = dbToGain(9.0f + 18.0f * drive);
        fDrive[1] = dbToGain(3.0f + 24.0f * drive);
        fDriven = dbToGain(-9.2f - 45.5f * drive + 23.4f * drive * drive);
        fBlend = knob(kModernBlend) / 100.0f;
        fLevel = dbToGain(knob(kModernLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        const float in = f[2].process(f[1].process(f[0].process(x))) * fDrive[0];
        float driven = fOversampler[ch][0].process(in, [this, ch](float v) {
            fSlew[ch] += (shaper::soft(v) - fSlew[ch]) * fSlewCoef;
            // the second stage idles a little off its middle, as the chips in these do: some 2nd harmonic with the 3rd
            // (and nothing for nothing: what it idles at is taken off, or the block starts with a thump)
            return shaper::medium(fSlew[ch] * fDrive[1] + kOffset) - fIdle;
        });
        driven = f[8].process(f[3].process(dcBlock(ch, driven))) * fDriven;
        const float clean = fClean[ch].process(x);
        float y = clean + (driven - clean) * fBlend;
        for (int k = 4; k <= 7; ++k)
            y = f[k].process(y);
        return y * fLevel;
    }

private:
    static constexpr double kBottom = 80.0, kTop = 6500.0;
    static constexpr float kOffset = 0.12f;
    const float fIdle = shaper::medium(kOffset);
    CleanPath fClean[2];
    float fSlew[2] = { 0.0f, 0.0f };
    float fSlewCoef = 1.0f;
    float fDrive[2] = { 1.0f, 1.0f };
    float fDriven = 1.0f, fBlend = 1.0f, fLevel = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Crossover Drive

class CrossoverDriveBlock : public DiBase {
public:
    CrossoverDriveBlock() : DiBase(kCrossoverDriveBlockDescriptor) {}

protected:
    void resetBox() override
    {
        for (CleanPath& clean : fClean)
            clean.reset();
    }

    // filters: 0-1 the crossover's low-pass and 4-5 its high-pass (Linkwitz-Riley: two Butterworths each, so the
    // bands sum back flat), 2 Tone, 3 high-pass after the drive (keeps its intermodulation out of the clean lows; the
    // lows turn with it, and wait for the drive's oversampling)
    void design() override
    {
        const double xover = knob(kXoverFreq);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            f[0].setLowPass(fSampleRate, xover);
            f[1].setLowPass(fSampleRate, xover);
            f[4].setHighPass(fSampleRate, xover);
            f[5].setHighPass(fSampleRate, xover);
            f[2].setLowPass(fSampleRate, nyquistSafe(1500.0 * std::pow(8.0, knob(kXoverTone) / 100.0)), 0.7);
            blendHighPass(f[3], 0.4 * xover);
            fClean[ch].match(fSampleRate, 0.4 * xover, 1000.0);
        }
        // 12 dB at 0 (where the band is still about linear and the bands sum flat), up to 50 dB; part of it shows as level
        const float drive = knob(kXoverDrive) / 100.0f;
        fDrive = dbToGain(12.0f + 38.0f * drive);
        fDriveBack = dbToGain(-12.0f - 24.0f * drive);
        fLows = dbToGainOrOff(knob(kXoverLows), -24.0f);
        fHighs = dbToGainOrOff(knob(kXoverHighs), -24.0f);
        fLevel = dbToGain(knob(kXoverLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        const float low = f[1].process(f[0].process(fClean[ch].bottom(fClean[ch].late(x))));
        const float high = f[5].process(f[4].process(x));
        const float clipped = fOversampler[ch][0].process(high * fDrive, shaper::medium) * fDriveBack;
        const float driven = f[3].process(f[2].process(clipped));
        return (low * fLows + driven * fHighs) * fLevel;
    }

private:
    CleanPath fClean[2];
    float fDrive = 1.0f, fDriveBack = 1.0f, fLows = 1.0f, fHighs = 1.0f, fLevel = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Dual Drive

class DualDriveBlock : public DiBase {
public:
    DualDriveBlock() : DiBase(kDualDriveBlockDescriptor) {}

protected:
    void prepareBox(double sampleRate) override
    {
        for (CleanPath& clean : fClean)
            clean.match(sampleRate, kBottom, kTop);
    }

    void resetBox() override
    {
        for (CleanPath& clean : fClean)
            clean.reset();
    }

    // filters: 0 high-pass into the drive, 1 and 8 top of the drive, 2-4 Color (mid cut, bass and treble lift), 5 Bass,
    // 6 Mid, 7 Treble
    void design() override
    {
        const double color = knob(kDualColor);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            blendHighPass(f[0], kBottom);
            blendLowPass(f[1], f[8], kTop);
            f[2].setPeak(fSampleRate, 500.0, -8.0 * color, 0.7);
            f[3].setLowShelf(fSampleRate, 100.0, 4.0 * color);
            f[4].setHighShelf(fSampleRate, 3000.0, 4.0 * color);
            setBass(f[5], fSampleRate, 80.0, knob(kDualBass));
            f[6].setPeak(fSampleRate, 600.0, knob(kDualMid), 0.8);
            setTreble(f[7], fSampleRate, 3500.0, knob(kDualTreble));
        }
        const float drive = knob(kDualDrive) / 100.0f;
        fDrive = dbToGain(12.0f + 36.0f * drive);
        fDriveBack = dbToGain(-8.0f - 42.7f * drive + 18.2f * drive * drive);
        fCleanLevel = dbToGainOrOff(knob(kDualClean), -30.0f);
        fDist = dbToGainOrOff(knob(kDualDist), -30.0f);
        fLevel = dbToGain(knob(kDualLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        // an op-amp's gain into diodes to ground
        float dist = fOversampler[ch][0].process(f[0].process(x) * fDrive, shaper::hard) * fDriveBack;
        dist = f[8].process(f[1].process(dist));
        dist = f[4].process(f[3].process(f[2].process(dist)));
        const float mix = fClean[ch].process(x) * fCleanLevel + dist * fDist;
        return f[7].process(f[6].process(f[5].process(mix))) * fLevel;
    }

private:
    static constexpr double kBottom = 80.0, kTop = 5500.0;
    CleanPath fClean[2];
    float fDrive = 1.0f, fDriveBack = 1.0f, fCleanLevel = 1.0f, fDist = 1.0f, fLevel = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Hi-Fi Preamp

class HiFiPreampBlock : public DiBase {
public:
    HiFiPreampBlock() : DiBase(kHiFiPreampBlockDescriptor) {}

    float meter() const override { return fCompOn ? fCell.reduction() : 0.0f; }

protected:
    void prepareBox(double sampleRate) override
    {
        fCell.prepare(sampleRate, 3.0f, 5.0, 250.0f, 1500.0f); // 4:1, quicker than a leveler, for slap
        for (Triode& tube : fTube)
            tube.prepare(sampleRate);
    }

    void resetBox() override
    {
        fCell.reset();
        for (Triode& tube : fTube)
            tube.reset();
    }

    // filters: 0 input high-pass, 1 Bass, 2 Mid, 3 Treble
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            designInput(f[0]);
            setBass(f[1], fSampleRate, 60.0, knob(kHiFiBass));
            f[2].setPeak(fSampleRate, knob(kHiFiMidFreq), knob(kHiFiMid), 0.8);
            setTreble(f[3], fSampleRate, 4000.0, knob(kHiFiTreble));
        }
        // the threshold comes down from over full scale (it comes in from nothing), to where a bass straight into an
        // interface plays (-20 dBFS) by a third of the way, to -42 dBFS, with a little make-up gain
        const float comp = knob(kHiFiComp) / 100.0f;
        fCompOn = comp > 0.0f;
        fThreshold = 3.0f - 45.0f * std::pow(comp, 0.6f);
        fMakeup = dbToGain(11.0f * std::pow(comp, 1.7f));
        const float gain = knob(kHiFiGain) / 100.0f;
        fDrive = dbToGain(18.0f * gain);
        fBack = dbToGain(-16.0f * gain);
        fLevel = dbToGain(knob(kHiFiLevel));
    }

    // both channels turned down alike, by the louder one
    void sidechain(float left, float right) override
    {
        fGain = fCompOn ? fCell.gain(std::max(std::fabs(left), std::fabs(right)), fThreshold, 6.0f) : 1.0f;
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        const float in = f[0].process(x) * fGain * fMakeup;
        const float warm = fOversampler[ch][0].process(in * fDrive, [this, ch](float v) { return fTube[ch].process(v); });
        return f[3].process(f[2].process(f[1].process(dcBlock(ch, warm) * fBack))) * fLevel;
    }

private:
    OptoCell fCell;
    Triode fTube[2];
    bool fCompOn = false;
    float fGain = 1.0f, fThreshold = 0.0f, fMakeup = 1.0f, fDrive = 1.0f, fBack = 1.0f, fLevel = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// British Preamp

class BritishPreampBlock : public DiBase {
public:
    BritishPreampBlock() : DiBase(kBritishPreampBlockDescriptor) {}

protected:
    // filters: 0 input high-pass, 1-3 Pre Shape (mid cut, low and high lift), 4-8 the graphic, 9 top
    void design() override
    {
        static constexpr double kBandHz[] = { 63.0, 200.0, 600.0, 1600.0, 5000.0 };
        const double shape = knob(kBritPreShape);
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& f = fFilters[ch];
            designInput(f[0]);
            f[1].setPeak(fSampleRate, 400.0, -10.0 * shape, 0.6);
            setBass(f[2], fSampleRate, 60.0, 4.0 * shape);
            setTreble(f[3], fSampleRate, 5000.0, 4.0 * shape);
            for (int b = 0; b < 5; ++b)
                f[4 + b].setPeak(fSampleRate, nyquistSafe(kBandHz[b]), knob(kBrit63 + b), 1.1);
            f[9].setLowPass(fSampleRate, nyquistSafe(12000.0), 0.7);
        }
        // op-amps: clean until they run out of room. Some of the gain shows as level.
        const float gain = knob(kBritGain) / 100.0f;
        fDrive = dbToGain(26.0f * gain);
        fBack = dbToGain(-21.5f * gain) * dbToGain(knob(kBritLevel));
    }

    float sample(uint32_t ch, float x) override
    {
        auto& f = fFilters[ch];
        float y = fOversampler[ch][0].process(f[0].process(x) * fDrive, shaper::medium) * fBack;
        for (int k = 1; k <= 9; ++k)
            y = f[k].process(y);
        return y;
    }

private:
    float fDrive = 1.0f, fBack = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Opto DI

class OptoDiBlock : public DiBase {
public:
    OptoDiBlock() : DiBase(kOptoDiBlockDescriptor) {}

    float meter() const override { return fCell.reduction(); }

protected:
    void prepareBox(double sampleRate) override
    {
        fCell.prepare(sampleRate, 2.0f, 10.0, 500.0f, 5000.0f); // about 3:1, in 10 ms
        for (Triode& tube : fTube)
            tube.prepare(sampleRate);
    }

    void resetBox() override
    {
        fCell.reset();
        for (Triode& tube : fTube)
            tube.reset();
    }

    // filters: 0 Bright
    void design() override
    {
        for (int ch = 0; ch < 2; ++ch)
            setTreble(fFilters[ch][0], fSampleRate, 6000.0, 4.0 * knob(kOptoBright));
        fThreshold = -6.0f - 40.0f * knob(kOptoPeakReduction) / 100.0f;
        fMakeup = dbToGain(knob(kOptoGain));
        fMix = knob(kOptoMix) / 100.0f;
    }

    // both channels turned down alike, by the louder one
    void sidechain(float left, float right) override
    {
        fGain = fCell.gain(std::max(std::fabs(left), std::fabs(right)), fThreshold, 10.0f);
    }

    float sample(uint32_t ch, float x) override
    {
        const float y = x + (x * fGain * fMakeup - x) * fMix;
        // the output stage's tube, at unity for normal levels
        const float out = fOversampler[ch][0].process(y, [this, ch](float v) { return fTube[ch].process(v); });
        return fFilters[ch][0].process(dcBlock(ch, out));
    }

private:
    OptoCell fCell;
    Triode fTube[2];
    float fGain = 1.0f, fThreshold = 0.0f, fMakeup = 1.0f, fMix = 1.0f;
};

} // namespace

const BlockDescriptor kStudioDiBlockDescriptor = {
    "studiodi",
    "Studio DI",
    Category::Di,
    kStudioDiParamCount,
    {
        ParamSpec { "Iron", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Low Cut", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kLowCutNames },
        ParamSpec { "Air", "dB", -6.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new StudioDiBlock()); },
};

const BlockDescriptor kValveDiBlockDescriptor = {
    "valvedi",
    "Valve DI",
    Category::Di,
    kValveDiParamCount,
    {
        ParamSpec { "Character", "", 0.0f, 5.0f, 0.0f, ParamScale::Choice, kValveCharacterNames },
        ParamSpec { "Warmth", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ValveDiBlock()); },
};

const BlockDescriptor kTubePreampBlockDescriptor = {
    "tubepreamp",
    "Tube Preamp",
    Category::Di,
    kTubePreParamCount,
    {
        ParamSpec { "Gain", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
        ParamSpec { "Bass", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mid", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mid Freq", "", 0.0f, 4.0f, 1.0f, ParamScale::Choice, kTubeMidFreqNames },
        ParamSpec { "Treble", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Ultra Lo", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Ultra Hi", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new TubePreampBlock()); },
};

const BlockDescriptor kDriverDiBlockDescriptor = {
    "driverdi",
    "Driver DI",
    Category::Di,
    kDriverParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Presence", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Bass", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Treble", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new DriverDiBlock()); },
};

const BlockDescriptor kModernDriveBlockDescriptor = {
    "moderndrive",
    "Modern Drive",
    Category::Di,
    kModernParamCount,
    {
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Blend", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Grunt", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Attack", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Bass", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Lo Mid", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Hi Mid", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Treble", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ModernDriveBlock()); },
};

const BlockDescriptor kCrossoverDriveBlockDescriptor = {
    "crossoverdrive",
    "Crossover Drive",
    Category::Di,
    kXoverParamCount,
    {
        ParamSpec { "Crossover", "Hz", 80.0f, 500.0f, 220.0f, ParamScale::Log },
        ParamSpec { "Lows", "dB", -24.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Highs", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new CrossoverDriveBlock()); },
};

const BlockDescriptor kDualDriveBlockDescriptor = {
    "dualdrive",
    "Dual Drive",
    Category::Di,
    kDualParamCount,
    {
        ParamSpec { "Clean", "dB", -30.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Dist", "dB", -30.0f, 6.0f, -6.0f, ParamScale::Linear },
        ParamSpec { "Color", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Bass", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mid", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Treble", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new DualDriveBlock()); },
};

const BlockDescriptor kHiFiPreampBlockDescriptor = {
    "hifipreamp",
    "Hi-Fi Preamp",
    Category::Di,
    kHiFiParamCount,
    {
        ParamSpec { "Gain", "%", 0.0f, 100.0f, 25.0f, ParamScale::Linear },
        ParamSpec { "Comp", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Bass", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mid", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mid Freq", "Hz", 180.0f, 1000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Treble", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new HiFiPreampBlock()); },
    -1, -1, false,
    "Comp",
};

const BlockDescriptor kBritishPreampBlockDescriptor = {
    "britishpreamp",
    "British Preamp",
    Category::Di,
    kBritParamCount,
    {
        ParamSpec { "Gain", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Pre Shape", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "63 Hz", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "200 Hz", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "600 Hz", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "1.6 kHz", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "5 kHz", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BritishPreampBlock()); },
};

const BlockDescriptor kOptoDiBlockDescriptor = {
    "optodi",
    "Opto DI",
    Category::Di,
    kOptoParamCount,
    {
        ParamSpec { "Peak Reduction", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Gain", "dB", -12.0f, 24.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Bright", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
    },
    [] { return std::unique_ptr<Block>(new OptoDiBlock()); },
    -1, -1, false,
    "Reduction",
};

} // namespace lunarrig
