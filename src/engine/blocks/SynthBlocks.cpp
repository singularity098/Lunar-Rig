// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/SynthBlocks.hpp"

#include "engine/blocks/SynthParts.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/BandSteps.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Oscillator.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kOctaveNames[] = { "-2", "-1", "0", "+1" };
constexpr float kTwoPi = 6.2831853f;

// ---------------------------------------------------------------------------------------------------------------------

constexpr int kSaws = 7;
// How far each saw is from the one in the middle, the outermost at 1: the spacing measured on the synthesizer that had the
// first of these (A. Szabo, "How to Emulate the Super Saw", 2010). Uneven, so the beating never lines up, and the inner
// pair close, which is the slow swirl under the fast one.
constexpr double kSawSpread[kSaws] = { -1.0, -0.5716, -0.1775, 0.0, 0.1810, 0.5650, 0.9766 };
// Each side gets flat ones and sharp ones, so neither is out of tune (with the flat ones left and the sharp ones
// right, the whole sound leaned)
constexpr float kSawPan[kSaws] = { -1.0f, 1.0f, 1.0f, 0.0f, -1.0f, -1.0f, 1.0f };

class SuperSawBlock : public TrackedSynth {
public:
    SuperSawBlock()
    {
        setAttack(10.0f);
        setRelease(300.0f);
        setMix(100.0f);
        updateDetune();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSuperSawParamDetune:
            fDetune = value;
            updateDetune();
            break;
        case kSuperSawParamWidth:     fWidth = value / 100.0f; break;
        case kSuperSawParamCutoff:    fCutoff = value; break;
        case kSuperSawParamResonance: fQ = value; break;
        case kSuperSawParamEnv:       fEnvAmount = value / 100.0f; break;
        case kSuperSawParamAttack:    setAttack(value); break;
        case kSuperSawParamRelease:   setRelease(value); break;
        case kSuperSawParamOctave:    setOctave(value); break;
        case kSuperSawParamGlide:     setGlide(value); break;
        case kSuperSawParamMix:       setMix(value); break;
        case kSuperSawParamPickFilter: setPickFilter(value); break;
        case kSuperSawParamTrack: setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override { BandSteps::warm(); }

    void resetVoice() override
    {
        // free-running saws start at scattered phases, like analog oscillators
        for (int k = 0; k < kSaws; ++k)
            fPhase[k] = std::fmod(0.137 + 0.618 * k, 1.0);
        for (int ch = 0; ch < 2; ++ch)
        {
            fSteps[ch].reset();
            fHistory[ch] = {};
        }
    }

    void render(const Note& note, float& left, float& right) override
    {
        float l = 0.0f, r = 0.0f;
        for (int k = 0; k < kSaws; ++k)
        {
            const double dt = note.dt * fRatio[k];
            const float pan = fWidth * kSawPan[k], toLeft = 1.0f - pan, toRight = 1.0f + pan;
            double& phase = fPhase[k];
            phase += dt;
            if (phase >= 1.0)
            {
                phase -= 1.0;
                fSteps[0].step(-2.0f * toLeft, phase / dt);
                fSteps[1].step(-2.0f * toRight, phase / dt);
            }
            const auto v = static_cast<float>(2.0 * phase - 1.0);
            l += v * toLeft;
            r += v * toRight;
        }
        fFilter.set(fSampleRate, openedCutoff(fCutoff, fEnvAmount, note.play, fSampleRate), fQ);
        // seven saws at unrelated phases add up like noise: about the square root of seven
        const float gain = note.amp * 0.1f;
        left = fFilter.process(fSteps[0].next(l), fHistory[0]) * gain;
        right = fFilter.process(fSteps[1].next(r), fHistory[1]) * gain;
    }

private:
    void updateDetune()
    {
        for (int k = 0; k < kSaws; ++k)
            fRatio[k] = std::exp2(kSawSpread[k] * fDetune / 1200.0);
    }

    float fDetune = 25.0f;
    float fWidth = 0.7f;
    float fCutoff = 3000.0f;
    float fQ = 1.0f;
    float fEnvAmount = 0.3f;
    double fPhase[kSaws] {}, fRatio[kSaws] {};
    BandSteps fSteps[2];
    SynthFilter fFilter;
    ResonantFilter::History fHistory[2];
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kFmRatioNames[] = { "1:0.5", "1:1", "1:2", "1:3", "1:3.5", "1:4", "1:7" };
constexpr double kFmRatios[] = { 0.5, 1.0, 2.0, 3.0, 3.5, 4.0, 7.0 };
constexpr int kFmRatioCount = sizeof(kFmRatios) / sizeof(kFmRatios[0]);

class FmSynthBlock : public TrackedSynth {
public:
    FmSynthBlock()
    {
        setAttack(2.0f);
        setRelease(500.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kFmParamRatio:
            fRatio = kFmRatios[std::clamp(static_cast<int>(value), 0, kFmRatioCount - 1)];
            break;
        case kFmParamIndex: fIndex = value; break;
        case kFmParamDecay:
            fDecayMs = value;
            updateDecay();
            break;
        case kFmParamSustain:  fSustain = value / 100.0f; break;
        case kFmParamFeedback: fFeedback = value / 100.0f; break;
        case kFmParamAttack:   setAttack(value); break;
        case kFmParamRelease:  setRelease(value); break;
        case kFmParamOctave:   setOctave(value); break;
        case kFmParamGlide:    setGlide(value); break;
        case kFmParamMix:      setMix(value); break;
        case kFmParamPickFilter: setPickFilter(value); break;
        case kFmParamTrack: setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        updateDecay();
        fRise = follow(fSampleRate, 0.8);
    }

    void resetVoice() override
    {
        fCarrier = fModulator = 0.0;
        fLastMod[0] = fLastMod[1] = 0.0f;
        fBrightness = 0.0f;
        fStruck = false;
    }

    void render(const Note& note, float& left, float& right) override
    {
        // each pick: up to full brightness (in a millisecond or two: at once, it clicked under a note still sounding),
        // then down to Sustain
        fStruck = fStruck || note.onset;
        if (fStruck)
        {
            fBrightness += (1.02f - fBrightness) * fRise;
            fStruck = fBrightness < 1.0f;
        }
        else
        {
            fBrightness *= fDecayCoef;
        }
        // Index is for a hard pick. A soft one is mellow, as on an electric piano, and a note mellows as it dies away
        const float touch = (0.3f + 0.7f * std::min(1.0f, note.hard)) * (0.7f + 0.3f * std::min(1.0f, note.play));
        float index = fIndex * (fSustain + (1.0f - fSustain) * fBrightness) * touch;
        // FM spreads sidebands about (index + 1) x the modulator's frequency each way: keep them under Nyquist
        const double modHz = note.hz * fRatio;
        index = std::min(index, static_cast<float>(std::max(0.0, 0.4 * fSampleRate / modHz - 1.0)));

        advancePhase(fCarrier, note.dt);
        advancePhase(fModulator, note.dt * fRatio);
        // the feedback goes by the last two samples: by one, a high setting breaks into a hiss at half the sample rate
        const float back = fFeedback * 0.8f * (fLastMod[0] + fLastMod[1]);
        const float mod = std::sin(kTwoPi * static_cast<float>(fModulator) + back);
        fLastMod[1] = fLastMod[0];
        fLastMod[0] = mod;
        // (the same loudness at any Index: the highs it brings are what the ear hears best)
        const float level = 0.36f / (1.0f + 0.09f * index);
        left = right = std::sin(kTwoPi * static_cast<float>(fCarrier) + index * mod) * note.amp * level;
    }

private:
    void updateDecay() { fDecayCoef = EnvelopeFollower::coef(fSampleRate, std::max(1.0f, fDecayMs)); }

    double fRatio = 1.0;
    float fIndex = 3.0f;
    float fDecayMs = 400.0f;
    float fSustain = 0.2f;
    float fFeedback = 0.0f;
    float fDecayCoef = 0.0f, fRise = 1.0f;
    double fCarrier = 0.0, fModulator = 0.0;
    float fLastMod[2] {};
    float fBrightness = 0.0f;
    bool fStruck = false;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kFoldGateNames[] = { "Follow", "Pluck" };

// The timbre circuit of the west coast's best known oscillator, a sine pushed into five folding cells side by side: each one
// does nothing until the sine passes its threshold and then pulls it back the other way, so the top of the wave
// turns down, up again, down again. In volts, from the published analysis of the schematic (F. Esqueda et al.,
// "Virtual Analog Buchla 259 Wavefolder", DAFx 2017; the figures from memory, and they meet: the peaks of the folds come
// out level, at 3 V). Scaled to 1.
float foldCells(float v)
{
    const float a = std::fabs(v);
    float y = 5.0f * a;
    y -= 12.0f * std::max(0.0f, 0.8333f * a - 0.5f);
    y += 17.647f * std::max(0.0f, 0.5743f * a - 1.0338f);
    y -= 27.777f * std::max(0.0f, 0.3768f * a - 1.1281f);
    y += 36.363f * std::max(0.0f, 0.2673f * a - 1.0907f);
    y -= 21.428f * std::max(0.0f, 0.2829f * a - 1.5446f);
    return std::copysign(y, v) * (v == 0.0f ? 0.0f : 1.0f / 3.0f);
}

class FoldSynthBlock : public TrackedSynth {
public:
    FoldSynthBlock()
    {
        setAttack(3.0f);
        setRelease(80.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kFoldParamFold:     fFold = value / 100.0f; break;
        case kFoldParamEnv:      fEnvAmount = value / 100.0f; break;
        case kFoldParamSymmetry: fSymmetry = value / 100.0f; break;
        case kFoldParamGate:     fPluck = value >= 0.5f; break;
        case kFoldParamDecay:
            fDecayMs = value;
            updateDecay();
            break;
        case kFoldParamTone:
            fTone = value;
            updateTone();
            break;
        case kFoldParamOctave: setOctave(value); break;
        case kFoldParamGlide:  setGlide(value); break;
        case kFoldParamMix:    setMix(value); break;
        case kFoldParamPickFilter: setPickFilter(value); break;
        case kFoldParamTrack: setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fOversampler.prepare();
        fDcBlock.setLowPass(fSampleRate, 10.0);
        fLift = follow(fSampleRate, 1.5);
        updateDecay();
        updateTone();
    }

    void resetVoice() override
    {
        fPhase = 0.0;
        fOversampler.reset();
        fDcBlock.reset();
        fMellow.reset();
        fGateFilter.reset();
        fPing = 0.0f;
        fLit = false;
        fOpen = 0.0f;
    }

    // (a ping dies away in its own time, not the note's)
    bool ringing() const override { return fPluck && fPing > 1e-4f; }

    void render(const Note& note, float& left, float& right) override
    {
        advancePhase(fPhase, note.dt);
        const float osc = std::sin(kTwoPi * static_cast<float>(fPhase));

        // the gate's lamp: with Pluck lit for a moment by each pick, then left to go out, quickly at first and more and more
        // slowly, as the light-dependent resistor beside it recovers; else as bright as you play
        const float full = note.full;
        if (fPluck)
        {
            fLit = fLit || note.onset;
            if (fLit)
            {
                fPing += (1.05f - fPing) * fLift;
                fLit = fPing < 1.0f;
            }
            else
            {
                fPing -= fPing * fFade * (0.35f + 0.65f * fPing);
            }
            fOpen = fPing * (0.25f + 0.75f * std::min(1.0f, note.hard));
        }
        else
        {
            fOpen = std::min(1.0f, note.amp / full);
        }

        // the sine's size at the folder: just under the first fold, up to the last of them
        // (fewer folds for a note high up, where they'd be past hearing and fold back as grit)
        const float drive = std::min(1.0f, fFold + fEnvAmount * std::min(1.0f, fPluck ? fOpen : note.play))
                          * std::min(1.0f, 900.0f / static_cast<float>(note.hz));
        const float size = 0.6f + 4.7f * drive, offset = 1.4f * fSymmetry;
        float y = fOversampler.process(osc, [size, offset](float v) { return foldCells(size * v + offset); });
        // the circuit's own output is dull (6 dB an octave down from 1.3 kHz), which is what keeps the folds sweet; Tone takes
        // that up and down with the gate's filter (4 kHz: as built)
        y = fMellow.lowPass(fDcBlock.highPass(y));

        // the low-pass gate: one lamp for both loudness and brightness
        const double cutoff = std::min(90.0 * std::pow(fTone / 90.0, std::sqrt(static_cast<double>(fOpen))), 0.45 * fSampleRate);
        fGateFilter.set(fSampleRate, cutoff, 0.6);
        left = right = fGateFilter.process(y).low * fOpen * full * 0.42f;
    }

private:
    void updateDecay() { fFade = 1.0f - EnvelopeFollower::coef(fSampleRate, 0.75 * std::max(1.0f, fDecayMs)); }
    void updateTone() { fMellow.setLowPass(fSampleRate, 1330.0 * fTone / 4000.0); }

    float fFold = 0.3f;
    float fEnvAmount = 0.5f;
    float fSymmetry = 0.0f;
    bool fPluck = false;
    float fDecayMs = 300.0f;
    float fTone = 8000.0f;
    float fFade = 0.0f, fLift = 1.0f;
    double fPhase = 0.0;
    Oversampler4x fOversampler;
    OnePole fDcBlock, fMellow;
    Svf fGateFilter;
    float fPing = 0.0f, fOpen = 0.0f;
    bool fLit = false;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kAcidWaveNames[] = { "Saw", "Square" };

// The bass machine's filter: four capacitors in a row with diodes between, so each stage loads the one before it (in a
// transistor ladder they're apart), which makes its knee soft, its slope 18 dB an octave to the ear and its resonance rubbery.
// The first capacitor is half the others' size. Solved for each sample with the resonance's loop closed, no delay
// in it, so it's in tune up high and squeals at the same setting whatever the pitch: by itself, the loop rings for
// ever at a feedback of 17, at the square root of 2 times the corner (both worked out from the circuit's equations).
// The loop goes through a coupling capacitor: down low there's no resonance to thin the note out.
class DiodeLadder {
public:
    void reset() { fS1 = fS2 = fS3 = fS4 = fSh = 0.0f; }

    // `hz`: where it rings; `k`: the feedback
    void set(double sampleRate, double hz, float k)
    {
        const auto g = std::tan(static_cast<float>(M_PI * std::min(hz, 0.4 * sampleRate) / sampleRate)) * 0.70710678f;
        fG = g;
        fD4 = 1.0f / (1.0f + 2.0f * g);
        fB4 = g * fD4;
        fD3 = 1.0f / (1.0f + 2.0f * g - g * fB4);
        fB3 = g * fD3;
        fD2 = 1.0f / (1.0f + 2.0f * g - g * fB3);
        fB2 = g * fD2;
        fD1 = 1.0f / (1.0f + 2.0f * g - 2.0f * g * fB2);
        fB1 = 2.0f * g * fD1;
        const auto gh = static_cast<float>(std::tan(M_PI * 95.0 / sampleRate));
        fCh = 1.0f / (1.0f + gh);
        fGh = gh * fCh;
        fK = k * fCh;
    }

    float process(float x)
    {
        // each stage in terms of the one before it, from the last; then all of them in terms of the current going in
        const float a4 = fS4 * fD4;
        const float a3 = (fS3 + fG * a4) * fD3;
        const float a2 = (fS2 + fG * a3) * fD2;
        const float a1 = (fS1 + 2.0f * fG * a2) * fD1;
        const float s = a4 + fB4 * (a3 + fB3 * (a2 + fB2 * a1)), gain = fB4 * fB3 * fB2 * fB1;
        // the pair of transistors in front bends: u = bend(x - k (output - its slow part)), by Newton's method
        const float e = x - fK * (s - fSh), loop = fK * gain;
        float u = bend(e / (1.0f + loop));
        for (int i = 0; i < 3; ++i)
        {
            const float z = e - loop * u, r = 1.0f / std::sqrt(1.0f + z * z);
            u -= (u - z * r) / (1.0f + loop * r * r * r);
        }
        const float v1 = a1 + fB1 * u, v2 = a2 + fB2 * v1, v3 = a3 + fB3 * v2, v4 = a4 + fB4 * v3;
        fS1 = 2.0f * v1 - fS1;
        fS2 = 2.0f * v2 - fS2;
        fS3 = 2.0f * v3 - fS3;
        fS4 = 2.0f * v4 - fS4;
        const float rise = (v4 - fSh) * fGh;
        fSh += 2.0f * rise;
        return v4;
    }

    static float bend(float x) { return x / std::sqrt(1.0f + x * x); }

private:
    float fG = 0.0f, fB1 = 0.0f, fB2 = 0.0f, fB3 = 0.0f, fB4 = 0.0f, fD1 = 1.0f, fD2 = 1.0f, fD3 = 1.0f, fD4 = 1.0f;
    float fK = 0.0f, fCh = 1.0f, fGh = 0.0f;
    float fS1 = 0.0f, fS2 = 0.0f, fS3 = 0.0f, fS4 = 0.0f, fSh = 0.0f;
};

class AcidSynthBlock : public TrackedSynth {
public:
    AcidSynthBlock()
    {
        setAttack(2.0f);
        setRelease(40.0f);
        setGlide(60.0f);
        setOctave(1.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kAcidParamWave:      fSquare = value >= 0.5f; break;
        case kAcidParamCutoff:    fCutoff = value; break;
        case kAcidParamResonance: fResonance = value / 100.0f; break;
        case kAcidParamEnvMod:    fEnvMod = value / 100.0f; break;
        case kAcidParamDecay:     fDecayMs = value; break;
        case kAcidParamAccent: fAccent = value / 100.0f; break;
        case kAcidParamDrive:  fDrive = value / 100.0f; break;
        case kAcidParamOctave: setOctave(value); break;
        case kAcidParamGlide:  setGlide(value); break;
        case kAcidParamMix:    setMix(value); break;
        case kAcidParamPickFilter: setPickFilter(value); break;
        case kAcidParamTrack: setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        BandSteps::warm();
        fOversampler.prepare();
        fRise = follow(fSampleRate, 1.2);
        fCharge = follow(fSampleRate, 25.0);
        fDrain = follow(fSampleRate, 280.0);
        fThin.setLowPass(fSampleRate, 24.0);
    }

    void resetVoice() override
    {
        fPhase = 0.0;
        fSteps.reset();
        fLadder.reset();
        fOversampler.reset();
        fThin.reset();
        fEnv = fSweep = 0.0f;
        fStruck = false;
    }

    // One voice, whose notes slide into each other
    bool oneLine() const override { return true; }

    void render(const Note& note, float& left, float& right) override
    {
        // A hard pick is an accent: louder, its envelope as short as Decay goes, and a push to the filter that's still there
        // when the next one comes, so a row of accents climbs. That's the machine's swagger.
        const float hard = std::clamp((note.hard - 0.55f) / 0.4f, 0.0f, 1.0f);
        const float accent = fAccent * hard * hard * (3.0f - 2.0f * hard);
        fStruck = fStruck || note.onset;
        if (fStruck)
        {
            fEnv += (1.05f - fEnv) * fRise;
            fStruck = fEnv < 1.0f;
        }
        else
        {
            const float decayMs = fDecayMs + (std::min(fDecayMs, 160.0f) - fDecayMs) * accent;
            fEnv -= fEnv / (decayMs * 0.001f * static_cast<float>(fSampleRate));
        }
        const float push = fEnv * accent;
        fSweep += (push - fSweep) * (push > fSweep ? fCharge : fDrain);
        const double cutoff = fCutoff * std::exp2(4.5f * fEnvMod * fEnv + 1.6f * fSweep);
        const float k = 1.0f + 15.6f * fResonance;

        const float osc = fSteps.next(fSquare ? stepPulse(fPhase, note.dt, 0.5, fSteps, 0.34f) : stepSaw(fPhase, note.dt, fSteps));
        fLadder.set(2.0 * fSampleRate, std::min(cutoff, 0.4 * fSampleRate), k);
        // Drive: into the filter's bend a little, then the box behind it that every acid record has, which the resonance
        // makes scream; it's after the note's level, so it cleans up as the note dies away
        const float full = note.full, level = std::min(1.0f, note.amp / full) * (1.0f + 0.5f * accent);
        const float into = 0.55f * (1.0f + fDrive) * (1.0f + 0.16f * k), gain = 1.0f + 14.0f * fDrive * fDrive;
        const float out = 1.7f * level * gain * (1.0f + 0.13f * k);
        float y = fOversampler.process(osc, [&](float x) { return DiodeLadder::bend(out * fLadder.process(into * x)); });
        y = fThin.highPass(y);
        left = right = y * full * 0.62f / std::pow(gain, 0.13f);
    }

private:
    bool fSquare = false;
    float fCutoff = 300.0f;
    float fResonance = 0.7f;
    float fEnvMod = 0.6f;
    float fDecayMs = 250.0f;
    float fAccent = 0.5f;
    float fDrive = 0.3f;
    double fPhase = 0.0;
    BandSteps fSteps;
    DiodeLadder fLadder;
    Oversampler2x fOversampler;
    OnePole fThin;
    float fEnv = 0.0f, fSweep = 0.0f;
    float fRise = 1.0f, fCharge = 1.0f, fDrain = 1.0f;
    bool fStruck = false;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr double kEnsembleSlowHz = 0.63;
constexpr double kEnsembleFastHz = 5.7;
constexpr double kEnsembleMs = 4.0;   // the lines' middle delay
constexpr double kEnsembleSwingMs = 2.0;

class StringSynthBlock : public TrackedSynth {
public:
    StringSynthBlock()
    {
        setAttack(300.0f);
        setRelease(1200.0f);
        setMix(100.0f);
        // a key held down: the strings keep singing where the guitar's die away
        setFollow(0.35f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kStringParamLow:      fLevels[0] = value / 100.0f; break;
        case kStringParamMid:      fLevels[1] = value / 100.0f; break;
        case kStringParamHigh:     fLevels[2] = value / 100.0f; break;
        case kStringParamEnsemble: fEnsemble = value / 100.0f; break;
        case kStringParamTone:
            fTone = value;
            updateTone();
            break;
        case kStringParamAttack:  setAttack(value); break;
        case kStringParamRelease: setRelease(value); break;
        case kStringParamOctave:  setOctave(value); break;
        case kStringParamMix:     setMix(value); break;
        case kStringParamPickFilter: setPickFilter(value); break;
        case kStringParamTrack: setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        BandSteps::warm();
        fLine.prepare(static_cast<size_t>(std::ceil((kEnsembleMs + 1.3 * kEnsembleSwingMs + 1.0) / 1000.0 * fSampleRate)));
        fSlow.prepare(fSampleRate);
        fSlow.setRate(kEnsembleSlowHz);
        fFast.prepare(fSampleRate);
        fFast.setRate(kEnsembleFastHz);
        fGlide = follow(fSampleRate, 30.0);
        fCello[0].setLowPass(fSampleRate, 900.0);
        fCello[1].setLowPass(fSampleRate, 2400.0);
        fViola.setLowPass(fSampleRate, 110.0);
        fViolin.setLowPass(fSampleRate, 650.0);
        updateTone();
    }

    void resetVoice() override
    {
        for (int k = 0; k < 3; ++k)
        {
            fPhase[k] = 0.0;
            fSteps[k].reset();
        }
        fLine.reset();
        for (OnePole* f : { &fCello[0], &fCello[1], &fViola, &fViolin })
            f->reset();
        for (Svf& f : fToneFilter)
            f.reset();
        fSlow.reset();
        fFast.reset();
        fNow = fEnsemble;
    }

    // A key: a saw divided down from the one an octave above it, twice, so the three octaves are locked together; each
    // through its own stop's filter (the low one round, the high one thin)
    void render(const Note& note, float& left, float& right) override
    {
        static constexpr double kMultiples[3] = { 0.5, 1.0, 2.0 };
        float saw[3];
        for (int k = 0; k < 3; ++k)
            saw[k] = fSteps[k].next(stepSaw(fPhase[k], std::min(0.45, note.dt * kMultiples[k]), fSteps[k]));
        const float low = fCello[1].lowPass(fCello[0].lowPass(saw[0]) * 0.65f + saw[0] * 0.35f) * 1.25f;
        const float mid = fViola.highPass(saw[1]);
        const float high = fViolin.highPass(saw[2]) * 1.1f;
        left = right = (low * fLevels[0] + mid * fLevels[1] + high * fLevels[2]) * note.amp * 0.3f;
    }

    // The ensemble, one for the whole keyboard, as in the machine (with one for each note, a chord's went in and out of step
    // with itself): three delay lines swept a third of a cycle apart by a slow and a fast sine, the dry sound not among
    // them, so the pitch of one rises as another's falls and what you hear is a section. Its lines sit left, middle and
    // right.
    void finish(float& left, float& right) override
    {
        fNow += (fEnsemble - fNow) * fGlide;
        const double slow = fSlow.advance(), fast = fFast.advance();
        fLine.write(left);
        const auto perMs = static_cast<float>(fSampleRate / 1000.0);
        float line[3];
        for (int k = 0; k < 3; ++k)
        {
            const double offset = k / 3.0;
            const float sweep = 0.8f * Lfo::shape(LfoShape::Sine, slow + offset) + 0.2f * Lfo::shape(LfoShape::Sine, fast + offset);
            line[k] = fLine.readFractional((static_cast<float>(kEnsembleMs) + static_cast<float>(kEnsembleSwingMs) * fNow * sweep) * perMs);
        }
        const float wet = std::min(1.0f, 1.6f * fNow), dry = 0.85f * left * std::sqrt(1.0f - wet * wet);
        left = fToneFilter[0].process(dry + wet * (0.72f * line[0] + 0.5f * line[1] + 0.12f * line[2])).low;
        right = fToneFilter[1].process(dry + wet * (0.12f * line[0] + 0.5f * line[1] + 0.72f * line[2])).low;
    }

private:
    void updateTone()
    {
        for (Svf& filter : fToneFilter)
            filter.set(fSampleRate, std::min<double>(fTone, 0.45 * fSampleRate), 0.6);
    }

    float fLevels[3] = { 0.5f, 0.8f, 0.4f };
    float fEnsemble = 0.8f, fNow = 0.8f, fGlide = 1.0f;
    float fTone = 4000.0f;
    double fPhase[3] {};
    BandSteps fSteps[3];
    OnePole fCello[2], fViola, fViolin;
    DelayLine fLine;
    Lfo fSlow, fFast;
    Svf fToneFilter[2];
};

} // namespace

double fmRatio(int choice)
{
    return kFmRatios[std::clamp(choice, 0, kFmRatioCount - 1)];
}

const BlockDescriptor kSuperSawBlockDescriptor = {
    "supersaw",
    "Super Saw",
    Category::Synth,
    kSuperSawParamCount,
    {
        ParamSpec { "Detune", "ct", 0.0f, 100.0f, 25.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Cutoff", "Hz", 100.0f, 12000.0f, 3000.0f, ParamScale::Log },
        ParamSpec { "Resonance", "", 0.5f, 10.0f, 1.0f, ParamScale::Log },
        ParamSpec { "Env", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<SuperSawBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
};

const BlockDescriptor kFmSynthBlockDescriptor = {
    "fmsynth",
    "FM Synth",
    Category::Synth,
    kFmParamCount,
    {
        ParamSpec { "Ratio", "", 0.0f, static_cast<float>(kFmRatioCount - 1), 1.0f, ParamScale::Choice, kFmRatioNames },
        ParamSpec { "Index", "", 0.0f, 10.0f, 3.0f, ParamScale::Linear },
        ParamSpec { "Decay", "ms", 20.0f, 3000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Sustain", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 2.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 500.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<FmSynthBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
};

const BlockDescriptor kFoldSynthBlockDescriptor = {
    "foldsynth",
    "Fold Synth",
    Category::Synth,
    kFoldParamCount,
    {
        ParamSpec { "Fold", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Env", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Symmetry", "%", -100.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Gate", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kFoldGateNames },
        ParamSpec { "Decay", "ms", 30.0f, 3000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Tone", "Hz", 500.0f, 16000.0f, 8000.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<FoldSynthBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
};

const BlockDescriptor kAcidSynthBlockDescriptor = {
    "acidsynth",
    "Acid Synth",
    Category::Synth,
    kAcidParamCount,
    {
        ParamSpec { "Wave", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kAcidWaveNames },
        ParamSpec { "Cutoff", "Hz", 60.0f, 5000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Resonance", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Env Mod", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Decay", "ms", 30.0f, 2000.0f, 250.0f, ParamScale::Log },
        ParamSpec { "Accent", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 1.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 60.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<AcidSynthBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
};

const BlockDescriptor kStringSynthBlockDescriptor = {
    "stringsynth",
    "String Machine",
    Category::Synth,
    kStringParamCount,
    {
        ParamSpec { "Low", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mid", "%", 0.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "High", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Ensemble", "%", 0.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 500.0f, 12000.0f, 4000.0f, ParamScale::Log },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 1200.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<StringSynthBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
};

} // namespace lunarrig
