// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/MoreSynthBlocks.hpp"

#include "engine/blocks/SynthParts.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/BandSteps.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Oscillator.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lunarrig {

namespace {

constexpr const char* kOctaveNames[] = { "-2", "-1", "0", "+1" };
constexpr double kTwoPi = 6.283185307179586;

// Hash noise 0..1 for a whole number (fixed "random" choices in the tables)
float hash01(uint32_t n)
{
    n ^= n >> 16;
    n *= 0x7feb352dU;
    n ^= n >> 15;
    n *= 0x846ca68bU;
    n ^= n >> 16;
    return static_cast<float>(n & 0xffffff) / static_cast<float>(0x1000000);
}

// ---------------------------------------------------------------------------------------------------------------------
// Theremin

class ThereminBlock : public TrackedSynth {
public:
    ThereminBlock()
    {
        setGlide(120.0f);
        setAttack(60.0f);
        setRelease(400.0f);
        setMix(100.0f);
        // the left hand holds the volume: the note sings on where the string dies away
        setFollow(0.35f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kThereminParamGlide:   setGlide(value); break;
        case kThereminParamVibrato: fVibrato = value / 100.0f; break;
        case kThereminParamRate:
            fRate = value;
            updateRate();
            break;
        case kThereminParamWobble:  fWobble = value / 100.0f; break;
        case kThereminParamTimbre:  fTimbre = value / 100.0f; break;
        case kThereminParamAttack:  setAttack(value); break;
        case kThereminParamRelease: setRelease(value); break;
        case kThereminParamOctave:  setOctave(value); break;
        case kThereminParamMix:     setMix(value); break;
        case kThereminParamPickFilter: setPickFilter(value); break;
        case kThereminParamTrack:   setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fVibratoLfo.prepare(fSampleRate / kEvery);
        updateRate();
        fDcBlock.setLowPass(fSampleRate, 15.0);
        fSettle = follow(fSampleRate / kEvery, 220.0);
        fLeave = follow(fSampleRate / kEvery, 40.0);
    }

    void resetVoice() override
    {
        fPhase = 0.0;
        fVibratoLfo.reset();
        fPitchDrift.prepare(fSampleRate / kEvery, 0.7, 0x5eed1u);
        fLevelDrift.prepare(fSampleRate / kEvery, 1.3, 0x5eed2u);
        fDcBlock.reset();
        fCount = 0;
        fHand = 0.0f;
        fRatio = 1.0;
        fRatioStep = 0.0;
        fLevel = 1.0f;
        fLevelStep = 0.0f;
    }

    // One hand in the air: a melody's notes are one sound that moves
    bool oneLine() const override { return true; }

    void render(const Note& note, float& left, float& right) override
    {
        if (fCount == 0)
        {
            // The vibrato on top of yours (up to half a semitone): the player's hand, still while it finds the note and
            // shaking once it's there. And the old instrument's drift (up to 15 cents).
            const bool there = note.on && std::fabs(std::log2(note.hz / note.target)) < 40.0 / 1200.0;
            fHand += ((there ? 1.0f : 0.1f) - fHand) * (there ? fSettle : fLeave);
            const double cents = 50.0 * fVibrato * fHand * Lfo::shape(LfoShape::Sine, fVibratoLfo.advance())
                               + 15.0 * fWobble * fPitchDrift.next();
            fRatioStep = (std::exp2(cents / 1200.0) - fRatio) / kEvery;
            fLevelStep = (1.0f + 0.25f * fWobble * fLevelDrift.next() - fLevel) / kEvery;
            // Timbre: from a pure sine to a reedy, slightly lopsided voice, a cello's low down and near a soprano's up high
            const float t = fTimbre * std::min(1.0f, 700.0f / static_cast<float>(note.hz));
            fShape = t;
            fBend = 1.0f + 5.0f * t;
            fBias = 0.35f * t;
            fOffset = std::tanh(fBend * fBias);
            fScale = 1.0f / std::tanh(fBend);
            fEven = 0.3f / (1.0f + 0.45f * t);
        }
        fCount = (fCount + 1) % kEvery;
        fRatio += fRatioStep;
        fLevel += fLevelStep;
        advancePhase(fPhase, std::min(note.dt * fRatio, 0.45));
        const auto s = static_cast<float>(std::sin(kTwoPi * fPhase));
        float y = s;
        if (fShape > 0.0f)
            y += ((std::tanh(fBend * (s + fBias)) - fOffset) * fScale - s) * fShape;
        left = right = fDcBlock.highPass(y) * note.amp * fLevel * fEven;
    }

private:
    static constexpr int kEvery = 16;
    void updateRate() { fVibratoLfo.setRate(fRate); }

    float fVibrato = 0.2f;
    float fRate = 5.5f;
    float fWobble = 0.3f;
    float fTimbre = 0.15f;
    double fPhase = 0.0;
    Lfo fVibratoLfo;
    RandomLfo fPitchDrift, fLevelDrift;
    OnePole fDcBlock;
    int fCount = 0;
    float fHand = 0.0f, fSettle = 1.0f, fLeave = 1.0f; // how much of the vibrato there is
    double fRatio = 1.0, fRatioStep = 0.0;
    float fLevel = 1.0f, fLevelStep = 0.0f;
    float fShape = 0.0f, fBend = 1.0f, fBias = 0.0f, fOffset = 0.0f, fScale = 1.0f, fEven = 0.3f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Sync Lead

class SyncLeadBlock : public TrackedSynth {
public:
    SyncLeadBlock()
    {
        setAttack(3.0f);
        setRelease(150.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSyncParamSync: fSync = value; break;
        case kSyncParamEnv:  fEnv = value / 100.0f; break;
        case kSyncParamDecay:
            fDecayMs = value;
            fDecay = EnvelopeFollower::coef(fSampleRate, fDecayMs);
            break;
        case kSyncParamSub: fSub = value / 100.0f; break;
        case kSyncParamTone:
            fTone = value;
            updateTone();
            break;
        case kSyncParamAttack:  setAttack(value); break;
        case kSyncParamRelease: setRelease(value); break;
        case kSyncParamOctave:  setOctave(value); break;
        case kSyncParamGlide:   setGlide(value); break;
        case kSyncParamMix:     setMix(value); break;
        case kSyncParamPickFilter: setPickFilter(value); break;
        case kSyncParamTrack:   setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        BandSteps::warm();
        fDecay = EnvelopeFollower::coef(fSampleRate, fDecayMs);
        updateTone();
    }

    void resetVoice() override
    {
        fMaster = fSlave = fSubPhase = 0.0;
        fSteps.reset();
        fSweep = 0.0f;
        fToneFilter.reset();
    }

    bool oneLine() const override { return true; } // a lead

    void render(const Note& note, float& left, float& right) override
    {
        fSweep = note.onset ? 1.0f : fSweep * fDecay;

        // the synced saw's pitch: Sync times the note, swept up to three octaves higher by each pick, further by a hard one
        const double dtMaster = note.dt;
        const double ratio = fSync * std::exp2(3.0 * fEnv * fSweep * (0.4f + 0.6f * std::min(1.0f, note.hard)));
        const double dtSlave = std::min(dtMaster * ratio, 0.45);

        fMaster += dtMaster;
        if (fMaster >= 1.0)
        {
            // the note's cycle starts over, and the saw with it, wherever it was (having perhaps ended a cycle of its own
            // within the same sample)
            fMaster -= 1.0;
            const double since = std::clamp(fMaster / dtMaster, 0.0, 1.0);
            double before = fSlave + dtSlave * (1.0 - since);
            if (before >= 1.0)
            {
                before -= 1.0;
                fSteps.step(-2.0f, std::min(1.0, since + before / dtSlave));
            }
            fSteps.step(static_cast<float>(-2.0 * before), since);
            fSlave = dtSlave * since;
        }
        else
        {
            fSlave += dtSlave;
            if (fSlave >= 1.0)
            {
                fSlave -= 1.0;
                fSteps.step(-2.0f, std::min(1.0, fSlave / dtSlave));
            }
        }
        const float sub = fSub > 0.0f ? stepPulse(fSubPhase, 0.5 * dtMaster, 0.5, fSteps, 0.7f * fSub) : 0.0f;
        const float y = fSteps.next(static_cast<float>(2.0 * fSlave - 1.0) + sub);
        left = right = fToneFilter.process(y).low * note.amp * 0.33f;
    }

private:
    void updateTone() { fToneFilter.set(fSampleRate, std::min<double>(fTone, 0.45 * fSampleRate), 0.7); }

    float fSync = 2.0f;
    float fEnv = 0.5f;
    float fDecayMs = 300.0f;
    float fDecay = 0.0f;
    float fSub = 0.2f;
    float fTone = 6000.0f;
    double fMaster = 0.0, fSlave = 0.0, fSubPhase = 0.0;
    BandSteps fSteps;
    float fSweep = 0.0f;
    Svf fToneFilter;
};

// ---------------------------------------------------------------------------------------------------------------------
// Phase Distortion

constexpr const char* kPdWaveNames[] = { "Saw", "Square", "Pulse", "Reso Saw", "Reso Tri" };

// One sample of a phase-distorted cosine: phase p (0..1), distortion d (0..1), dt the phase step (it keeps the
// bends from getting steeper than the note's rate allows, so high notes don't alias)
float pdWave(int wave, double p, double d, double dt)
{
    switch (wave)
    {
    case 1: // Square: each half races through its half-cycle, then holds
    {
        const double w = std::clamp(1.0 - 0.98 * d, std::min(1.0, 8.0 * dt), 1.0);
        const double half = p < 0.5 ? 0.0 : 1.0;
        const double x = 2.0 * p - half;
        return static_cast<float>(-std::cos(M_PI * (half + std::min(1.0, x / w))));
    }
    case 2: // Pulse: the whole cycle squeezed into the start, then held
    {
        const double m = std::clamp(1.0 - 0.95 * d, std::min(1.0, 6.0 * dt), 1.0);
        return p < m ? static_cast<float>(-std::cos(kTwoPi * p / m)) : -1.0f;
    }
    case 3: // Reso Saw: a sine many times faster, restarting each cycle, under a falling ramp
    case 4: // Reso Tri: the same under a triangle
    {
        const double ratio = std::min(1.0 + 15.0 * d, 0.2 / std::max(dt, 1e-9));
        const double window = wave == 3 ? 1.0 - p : (p < 0.5 ? 2.0 * p : 2.0 - 2.0 * p);
        return static_cast<float>(1.0 - (1.0 - std::cos(kTwoPi * ratio * p)) * window);
    }
    default: // Saw: the first half of the cosine sped up, the second slowed down
    {
        const double m = std::clamp(0.5 - 0.49 * d, std::min(0.5, 4.0 * dt), 0.5);
        const double q = p < m ? 0.5 * p / m : 0.5 + 0.5 * (p - m) / (1.0 - m);
        return static_cast<float>(-std::cos(kTwoPi * q));
    }
    }
}

class PdSynthBlock : public TrackedSynth {
public:
    PdSynthBlock()
    {
        setAttack(2.0f);
        setRelease(300.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPdParamWave:   fWave = std::clamp(static_cast<int>(value), 0, 4); break;
        case kPdParamAmount: fAmount = value / 100.0f; break;
        case kPdParamEnv:    fEnv = value / 100.0f; break;
        case kPdParamDecay:
            fDecayMs = value;
            fDecay = EnvelopeFollower::coef(fSampleRate, fDecayMs);
            break;
        case kPdParamSustain: fSustain = value / 100.0f; break;
        case kPdParamDetune:  fDetune = value; break;
        case kPdParamAttack:  setAttack(value); break;
        case kPdParamRelease: setRelease(value); break;
        case kPdParamOctave:  setOctave(value); break;
        case kPdParamGlide:   setGlide(value); break;
        case kPdParamMix:     setMix(value); break;
        case kPdParamPickFilter: setPickFilter(value); break;
        case kPdParamTrack:   setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fDecay = EnvelopeFollower::coef(fSampleRate, fDecayMs);
        fRise = follow(fSampleRate, 0.8);
        fSmooth = follow(fSampleRate, 4.0);
        for (OnePole& f : fDcBlock)
            f.setLowPass(fSampleRate, 15.0);
        for (Halve& h : fHalve)
            h.prepare();
    }

    void resetVoice() override
    {
        fPhase[0] = fPhase[1] = 0.0;
        fPick = 0.0f;
        fStruck = false;
        fDepth = fAmount;
        for (OnePole& f : fDcBlock)
            f.reset();
        for (Halve& h : fHalve)
            h.reset();
    }

    void render(const Note& note, float& left, float& right) override
    {
        // the DCW envelope: up by Env on each pick (a hard one's further), falling to Sustain over Decay
        fStruck = fStruck || note.onset;
        if (fStruck)
        {
            fPick += (1.03f - fPick) * fRise;
            fStruck = fPick < 1.0f;
        }
        else
        {
            fPick = fSustain + (fPick - fSustain) * fDecay;
        }
        fDepth += (fAmount - fDepth) * fSmooth;
        const double d = std::clamp(fDepth + fEnv * fPick * (0.4f + 0.6f * std::min(1.0f, note.hard)), 0.0f, 1.0f);

        // (the waves differ in how loud they are, by 6 dB)
        static constexpr float kEven[5] = { 1.0f, 0.78f, 1.1f, 0.95f, 1.15f };
        const float level = note.amp * 0.34f * kEven[fWave];
        const float a = line(0, note.dt, d);
        if (fDetune > 0.0f)
        {
            // the second line, a few cents up, on the right, a little of each in the other side
            const float b = line(1, std::min(note.dt * std::exp2(fDetune / 1200.0), 0.45), d);
            left = (a + 0.35f * b) * level * 0.85f;
            right = (b + 0.35f * a) * level * 0.85f;
        }
        else
        {
            left = right = a * level;
        }
    }

private:
    // One of the two lines, made at twice the rate: the bends have corners, whose harmonics fold back
    float line(int k, double dt, double d)
    {
        advancePhase(fPhase[k], 0.5 * dt);
        const float first = pdWave(fWave, fPhase[k], d, 0.5 * dt);
        advancePhase(fPhase[k], 0.5 * dt);
        return fDcBlock[k].highPass(fHalve[k].process(first, pdWave(fWave, fPhase[k], d, 0.5 * dt)));
    }

    int fWave = 0;
    float fAmount = 0.3f;
    float fEnv = 0.5f;
    float fDecayMs = 400.0f;
    float fDecay = 0.0f;
    float fSustain = 0.3f;
    float fDetune = 6.0f;
    double fPhase[2] {};
    float fPick = 0.0f, fRise = 1.0f, fDepth = 0.3f, fSmooth = 1.0f;
    bool fStruck = false;
    OnePole fDcBlock[2];
    Halve fHalve[2];
};

// ---------------------------------------------------------------------------------------------------------------------
// Wavetable

constexpr const char* kWavetableNames[] = { "Vocal", "Metal", "PWM", "Digital" };
constexpr int kWavetableCount = 4;
// Each wave is kept in copies with more and more harmonics, half an octave apart (an octave apart, a note could lose nearly
// all of its top one), each as long as reading it needs. The last is what the one after them would hold.
constexpr int kWaveTops[] = { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512 };
constexpr int kWaveLevels = sizeof(kWaveTops) / sizeof(kWaveTops[0]) - 1;
constexpr double kWaveReach = 21000.0; // Hz: how high a note's harmonics go
constexpr int waveSize(int level) { return std::clamp(16 * kWaveTops[level], 256, 4096); }

// The harmonic h's amplitude (and phase, as a share of a cycle) in a table's frame, for a note at `hz`
void wavetableHarmonic(int table, int frame, int h, float hz, float& amplitude, float& phase)
{
    const float t = static_cast<float>(frame) / (kWavetableFrames - 1);
    phase = 0.0f;
    switch (table)
    {
    case 0: // Vocal: vowels U, O, A, E, I. A throat's formants stay where they are whatever the note
    {
        static constexpr float kVowels[5][3] = {
            { 325, 700, 2530 }, { 450, 800, 2830 }, { 800, 1150, 2900 }, { 400, 1700, 2600 }, { 290, 2200, 3000 },
        };
        static constexpr float kWidth[3] = { 90, 110, 160 }, kGain[3] = { 1.0f, 0.6f, 0.3f };
        const float pos = t * 4.0f;
        const int v = std::min(3, static_cast<int>(pos));
        const float frac = pos - v;
        const float at = hz * h;
        float a = 0.12f;
        for (int k = 0; k < 3; ++k)
        {
            const float formant = kVowels[v][k] + (kVowels[v + 1][k] - kVowels[v][k]) * frac;
            // (as wide as a third of the note at least, or a high note falls between them)
            const float z = (at - formant) / std::max(kWidth[k], 0.35f * hz);
            a += kGain[k] * std::exp(-0.5f * z * z);
        }
        amplitude = a / std::pow(std::max(1.0f, at / 130.0f), 0.7f); // the voice's own roll-off under the formants
        break;
    }
    case 1: // Metal: uneven, clangy harmonics, more of them further in
    {
        if (h == 1)
        {
            amplitude = 1.0f;
            break;
        }
        const float strong = hash01(static_cast<uint32_t>(h) * 7919u) < 0.25f + 0.6f * t ? 1.0f : 0.08f;
        amplitude = strong * (0.25f + 0.75f * hash01(static_cast<uint32_t>(h) * 104729u))
                  / std::pow(static_cast<float>(h), 1.4f - 0.8f * t);
        phase = hash01(static_cast<uint32_t>(h) * 15485863u);
        break;
    }
    case 2: // PWM: a pulse narrowing from square to 5%
    {
        const float width = 0.5f - 0.45f * t;
        amplitude = std::sin(static_cast<float>(M_PI) * h * width) / h;
        phase = 0.25f; // cosines: the pulse's own shape
        break;
    }
    default: // Digital: every n-th harmonic only, n growing, the slope flattening: saw, square, then thinner combs
    {
        const int every = frame + 1;
        amplitude = (h - 1) % every == 0 ? 1.0f / std::pow(static_cast<float>(h), 1.0f - 0.08f * frame) : 0.0f;
        break;
    }
    }
}

struct WaveBank {
    std::vector<float> data; // [table][frame][level], each with a sample more before it and two after (its own, round again)
    size_t offset[kWaveLevels + 1] {};

    WaveBank()
    {
        for (int level = 0; level < kWaveLevels; ++level)
            offset[level + 1] = offset[level] + static_cast<size_t>(waveSize(level)) + 3;
        data.assign(static_cast<size_t>(kWavetableCount * kWavetableFrames) * offset[kWaveLevels], 0.0f);
        constexpr int kLongest = waveSize(kWaveLevels - 1);
        std::vector<float> sine(kLongest), wave(kLongest);
        for (int i = 0; i < kLongest; ++i)
            sine[static_cast<size_t>(i)] = static_cast<float>(std::sin(kTwoPi * i / kLongest));
        for (int table = 0; table < kWavetableCount; ++table)
        {
            for (int frame = 0; frame < kWavetableFrames; ++frame)
            {
                std::fill(wave.begin(), wave.end(), 0.0f);
                float power = 0.0f;
                int h = 1;
                for (int level = 0; level < kWaveLevels; ++level)
                {
                    const int size = waveSize(level), stride = kLongest / size;
                    // the note this copy is mostly for; only the Vocal's harmonics depend on it, and start afresh in each
                    const auto hz = static_cast<float>(kWaveReach / kWaveTops[level + 1]);
                    if (table == 0)
                    {
                        std::fill(wave.begin(), wave.end(), 0.0f);
                        power = 0.0f;
                        h = 1;
                    }
                    const int step = table == 0 ? stride : 1;
                    for (; h <= kWaveTops[level]; ++h)
                    {
                        float amplitude, phase;
                        wavetableHarmonic(table, frame, h, hz, amplitude, phase);
                        if (amplitude == 0.0f)
                            continue;
                        // (what the ear makes of it: highs count for more)
                        const float bright = std::min(3.5f, 0.75f + 0.25f * static_cast<float>(h));
                        power += amplitude * amplitude * bright;
                        const auto shift = static_cast<int>(phase * kLongest);
                        for (int i = 0; i < kLongest; i += step)
                            wave[static_cast<size_t>(i)] += amplitude * sine[static_cast<size_t>((h * i + shift) & (kLongest - 1))];
                    }
                    float peak = 0.0f;
                    for (int i = 0; i < size; ++i)
                        peak = std::max(peak, std::fabs(wave[static_cast<size_t>(i * stride)]));
                    const float gain = std::min(0.62f / std::sqrt(0.5f * power), 1.5f / peak);
                    float* w = data.data() + place(table, frame, level);
                    for (int i = -1; i < size + 2; ++i)
                        w[i] = gain * wave[static_cast<size_t>(((i + size) % size) * stride)];
                }
            }
        }
    }

    size_t place(int table, int frame, int level) const
    {
        return static_cast<size_t>(table * kWavetableFrames + frame) * offset[kWaveLevels] + offset[level] + 1;
    }

    static const WaveBank& get()
    {
        static const WaveBank bank;
        return bank;
    }
};

class WavetableBlock : public TrackedSynth {
public:
    WavetableBlock()
    {
        setAttack(5.0f);
        setRelease(250.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kWavetableParamTable:    fTable = std::clamp(static_cast<int>(value), 0, kWavetableCount - 1); break;
        case kWavetableParamPosition: fPosition = value / 100.0f; break;
        case kWavetableParamEnv:      fEnv = value / 100.0f; break;
        case kWavetableParamLfoRate:
            fLfoRate = value;
            fLfo.setRate(fLfoRate);
            break;
        case kWavetableParamLfoDepth: fLfoDepth = value / 100.0f; break;
        case kWavetableParamAttack:   setAttack(value); break;
        case kWavetableParamRelease:  setRelease(value); break;
        case kWavetableParamOctave:   setOctave(value); break;
        case kWavetableParamGlide:    setGlide(value); break;
        case kWavetableParamMix:      setMix(value); break;
        case kWavetableParamPickFilter: setPickFilter(value); break;
        case kWavetableParamTrack:    setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        fBank = &WaveBank::get(); // built once, off the audio thread
        fLfo.prepare(fSampleRate);
        fLfo.setRate(fLfoRate);
        fPosCoef = follow(fSampleRate, 8.0);
        fReach = std::min(kWaveReach, 0.47 * fSampleRate) / fSampleRate;
    }

    void resetVoice() override
    {
        fPhase = 0.0;
        fLfo.reset();
        fPos[0] = fPos[1] = fPosition;
        fRoom = 0.0;
    }

    void render(const Note& note, float& left, float& right) override
    {
        advancePhase(fPhase, note.dt);
        // as many harmonics as fit, going from one copy to the next bit by bit as the pitch moves
        const double room = fReach / std::max(note.dt, 1e-9);
        if (std::fabs(room - fRoom) > 1e-4 * fRoom)
        {
            fRoom = room;
            fLevel = 0;
            while (fLevel < kWaveLevels - 1 && kWaveTops[fLevel + 1] <= room)
                ++fLevel;
            fUp = static_cast<float>(std::clamp(std::log2(room / kWaveTops[fLevel]) / std::log2(static_cast<double>(kWaveTops[fLevel + 1]) / kWaveTops[fLevel]), 0.0, 1.0));
        }
        // the position: the knob, your playing, the LFO, a quarter of a cycle apart on the two sides, so the sound moves
        // between them
        const float place = fPosition + fEnv * std::min(1.0f, note.play);
        const double lfo = fLfo.advance();
        const auto side = [&](int ch) {
            const float target = std::clamp(place + 0.5f * fLfoDepth * Lfo::shape(LfoShape::Sine, lfo + 0.25 * ch), 0.0f, 1.0f);
            fPos[ch] += (target - fPos[ch]) * fPosCoef;
            return wave(fPos[ch]) * note.amp * 0.39f;
        };
        left = side(0);
        if (fLfoDepth > 0.0f || std::fabs(fPos[0] - fPos[1]) > 1e-4f)
        {
            right = side(1);
        }
        else
        {
            right = left;
            fPos[1] = fPos[0];
        }
    }

private:
    float wave(float position) const
    {
        const float frame = position * (kWavetableFrames - 1);
        const int f0 = std::clamp(static_cast<int>(frame), 0, kWavetableFrames - 2);
        const float t = frame - f0;
        const auto at = [&](int level) { return read(f0, level) * (1.0f - t) + read(f0 + 1, level) * t; };
        const float top = at(fLevel);
        return fUp >= 1.0f || fLevel == 0 ? top : top * fUp + at(fLevel - 1) * (1.0f - fUp);
    }

    float read(int frame, int level) const
    {
        const float* w = fBank->data.data() + fBank->place(fTable, frame, level);
        const int size = waveSize(level);
        const double x = fPhase * size;
        const int i = std::min(static_cast<int>(x), size - 1);
        const auto f = static_cast<float>(x - i);
        const float a = w[i - 1], b = w[i], c = w[i + 1], d = w[i + 2];
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    const WaveBank* fBank = nullptr;
    int fTable = 0;
    float fPosition = 0.2f;
    float fEnv = 0.5f;
    float fLfoRate = 0.3f;
    float fLfoDepth = 0.0f;
    double fPhase = 0.0, fReach = 0.45, fRoom = 0.0;
    int fLevel = 0;
    float fUp = 1.0f;
    float fPos[2] { 0.2f, 0.2f };
    float fPosCoef = 1.0f;
    Lfo fLfo;
};

// ---------------------------------------------------------------------------------------------------------------------
// Sub Bass

constexpr const char* kSubBassWaveNames[] = { "Sine", "Triangle", "Square", "Saw" };

// The transistor ladder: four equal stages one after another, each buffered from the next, the last fed back to the front,
// 24 dB an octave. Solved for each sample with the loop closed, no delay in it, so the resonance stays in tune and
// as strong up high (with one, it went flat and wild). The front pair of transistors bends (tanh); the stages' own bending is
// far less and left out. By itself it rings for ever at a feedback of 4.
class TransistorLadder {
public:
    void reset() { fS[0] = fS[1] = fS[2] = fS[3] = 0.0f; }

    void set(double sampleRate, double hz, float k)
    {
        const auto g = static_cast<float>(std::tan(M_PI * std::min(hz, 0.45 * sampleRate) / sampleRate));
        fG = g / (1.0f + g);
        fH = 1.0f / (1.0f + g);
        fK = k;
    }

    float process(float x)
    {
        const float gain = fG * fG * fG * fG;
        const float s = fH * (fS[3] + fG * (fS[2] + fG * (fS[1] + fG * fS[0])));
        const float e = x - fK * s, loop = fK * gain;
        float u = std::tanh(e / (1.0f + loop));
        for (int i = 0; i < 2; ++i)
        {
            const float t = std::tanh(e - loop * u);
            u -= (u - t) / (1.0f + loop * (1.0f - t * t));
        }
        for (float& state : fS)
        {
            const float v = (u - state) * fG;
            u = v + state;
            state = u + v;
        }
        return u;
    }

private:
    float fG = 0.0f, fH = 1.0f, fK = 0.0f;
    float fS[4] {};
};

class SubBassBlock : public TrackedSynth {
public:
    SubBassBlock()
    {
        setAttack(3.0f);
        setRelease(120.0f);
        setGlide(20.0f);
        setOctave(1.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSubBassParamWave:      fWave = std::clamp(static_cast<int>(value), 0, 3); break;
        case kSubBassParamSub:       fSub = value / 100.0f; break;
        case kSubBassParamCutoff:    fCutoff = value; break;
        case kSubBassParamResonance: fResonance = value / 100.0f; break;
        case kSubBassParamGrowl:     fGrowl = value / 100.0f; break;
        case kSubBassParamEnv:       fEnv = value / 100.0f; break;
        case kSubBassParamAttack:    setAttack(value); break;
        case kSubBassParamRelease:   setRelease(value); break;
        case kSubBassParamOctave:    setOctave(value); break;
        case kSubBassParamGlide:     setGlide(value); break;
        case kSubBassParamMix:       setMix(value); break;
        case kSubBassParamPickFilter: setPickFilter(value); break;
        case kSubBassParamTrack:     setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        BandSteps::warm();
        fOversampler.prepare();
    }

    void resetVoice() override
    {
        fPhase = fSubPhase = 0.0;
        fSteps.reset();
        fLadder.reset();
        fOversampler.reset();
    }

    bool oneLine() const override { return true; } // a bass

    void render(const Note& note, float& left, float& right) override
    {
        advancePhase(fSubPhase, 0.5 * note.dt);
        float osc;
        switch (fWave)
        {
        case 1: osc = fSteps.next(stepTriangle(fPhase, note.dt, fSteps)); break;
        case 2: osc = fSteps.next(stepPulse(fPhase, note.dt, 0.5, fSteps, 0.72f)); break;
        case 3: osc = fSteps.next(stepSaw(fPhase, note.dt, fSteps)); break;
        default:
            advancePhase(fPhase, note.dt);
            osc = static_cast<float>(std::sin(kTwoPi * fPhase));
            break;
        }
        // The sine an octave under it, where a speaker can still play it: a guitar's low strings put it at 15 to 25 Hz, which
        // took the loudness and gave nothing back. It moves up to the wave's own octave there.
        const float deep = std::clamp((0.5f * static_cast<float>(note.hz) - 25.0f) / 9.0f, 0.0f, 1.0f);
        const auto sub = static_cast<float>(deep * std::sin(kTwoPi * fSubPhase) + (1.0f - deep) * std::sin(2.0 * kTwoPi * fSubPhase));

        // Growl: how hard the front of the ladder is pushed. The feedback takes lows away, which are put back
        const float k = 4.05f * fResonance, push = 0.32f * std::exp2(3.6f * fGrowl);
        const double cutoff = openedCutoff(fCutoff, fEnv, note.play, fSampleRate, 0.42);
        fLadder.set(2.0 * fSampleRate, cutoff, k);
        const float in = push * (1.0f + 0.6f * k);
        const float y = fOversampler.process(osc + fSub * sub, [&](float x) { return fLadder.process(in * x); });
        left = right = y * note.amp * 0.62f / std::pow(push, 0.62f);
    }

private:
    int fWave = 3;
    float fSub = 0.5f;
    float fCutoff = 500.0f;
    float fResonance = 0.2f;
    float fGrowl = 0.2f;
    float fEnv = 0.3f;
    double fPhase = 0.0, fSubPhase = 0.0;
    BandSteps fSteps;
    TransistorLadder fLadder;
    Oversampler2x fOversampler;
};

// ---------------------------------------------------------------------------------------------------------------------
// Laser

constexpr const char* kLaserWaveNames[] = { "Sine", "Square", "Saw" };
constexpr float kLaserMaxEchoMs = 1000.0f;

class LaserBlock : public TrackedSynth {
public:
    LaserBlock()
    {
        setAttack(1.0f);
        setRelease(150.0f);
        setGlide(0.1f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kLaserParamDive:    fDive = value; break;
        case kLaserParamSpeed:
            fSpeedMs = value;
            updateSpeed();
            break;
        case kLaserParamWave:    fWave = std::clamp(static_cast<int>(value), 0, 2); break;
        case kLaserParamRepeat:  fRepeat = value; break;
        case kLaserParamEcho:    fEcho = value / 100.0f; break;
        case kLaserParamTime:
            fTimeMs = value;
            fTime.setMs(fTimeMs);
            break;
        case kLaserParamRelease: setRelease(value); break;
        case kLaserParamOctave:  setOctave(value); break;
        case kLaserParamMix:     setMix(value); break;
        case kLaserParamPickFilter: setPickFilter(value); break;
        case kLaserParamTrack:   setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        BandSteps::warm();
        fLine.prepare(static_cast<size_t>(std::ceil(kLaserMaxEchoMs / 1000.0 * fSampleRate)) + 4);
        fTime.prepare(fSampleRate);
        fTime.setMs(fTimeMs);
        fTime.snap();
        fEchoGlide = follow(fSampleRate, 20.0);
        fLowCut.setLowPass(fSampleRate, 60.0);
        updateSpeed();
    }

    void resetVoice() override
    {
        fPhase = 0.0;
        fSteps.reset();
        fHeight = 0.0;
        fSinceRepeat = 0.0;
        fLine.reset();
        fTime.snap();
        fLowCut.reset();
        fEchoNow = fEcho;
    }

    void render(const Note& note, float& left, float& right) override
    {
        fSinceRepeat += 1.0 / fSampleRate;
        // (Repeat: fire again while the note rings)
        if (note.onset || (fRepeat > 0.0f && note.on && fSinceRepeat >= 1.0 / fRepeat))
        {
            fHeight = 1.0;
            fSinceRepeat = 0.0;
        }
        // the dive: Dive semitones above the note, falling exponentially to it, nearly there after Speed
        const double dt = std::min(fHeight > 1e-5 ? note.dt * std::exp2(fDive * fHeight / 12.0) : note.dt, 0.45);
        fHeight *= fFall;
        float osc;
        switch (fWave)
        {
        case 1: osc = fSteps.next(stepPulse(fPhase, dt, 0.5, fSteps, 0.68f)); break;
        case 2: osc = fSteps.next(stepSaw(fPhase, dt, fSteps, 1.05f)); break;
        default:
            advancePhase(fPhase, dt);
            osc = static_cast<float>(1.1 * std::sin(kTwoPi * fPhase));
            break;
        }
        left = right = osc * note.amp * 0.3f;
    }

    // The echo, one for all the voices: feedback up to 85%, the right side's repeats a little earlier
    void finish(float& left, float& right) override
    {
        fEchoNow += (fEcho - fEchoNow) * fEchoGlide;
        fTime.advance();
        const float wetL = fTime.read([this](double at) { return fLine.readFractional(at); });
        const float wetR = fTime.read([this](double at) { return fLine.readFractional(std::max(1.0, 0.75 * at)); });
        fLine.write(limitFeedback(fLowCut.highPass(left + 0.85f * fEchoNow * wetL)));
        left += 0.6f * fEchoNow * wetL;
        right += 0.6f * fEchoNow * wetR;
    }

private:
    void updateSpeed() { fFall = std::exp(-3000.0 / (std::max(1.0, static_cast<double>(fSpeedMs)) * fSampleRate)); }

    float fDive = 24.0f;
    float fSpeedMs = 150.0f;
    int fWave = 1;
    float fRepeat = 0.0f;
    float fEcho = 0.35f, fEchoNow = 0.35f, fEchoGlide = 1.0f;
    float fTimeMs = 180.0f;
    double fPhase = 0.0;
    BandSteps fSteps;
    double fHeight = 0.0, fFall = 0.0; // how much of the dive is left
    double fSinceRepeat = 0.0;
    DelayLine fLine;
    DelayTime fTime;
    OnePole fLowCut;
};

// ---------------------------------------------------------------------------------------------------------------------
// Drone Keeper

constexpr const char* kDroneRegisterNames[] = { "Low", "Mid", "High" };
constexpr const char* kDroneRootNames[] = { "Auto", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
constexpr int kDroneUpdate = 64; // samples between histogram decays
constexpr double kDroneDecideSeconds = 0.1;
constexpr double kDroneChangeOut = 0.3, kDroneChangeIn = 1.5; // s: the drone fades out, moves, fades back in
constexpr double kDroneRise = 1.5; // s
constexpr float kDroneSwitch = 1.25f; // a new root must score this much higher than the current one ...
constexpr double kDroneConfirm = 0.6;  // s: ... for this long, so a passing note doesn't move the drone
constexpr float kDroneGuitar = 0.05f;  // the level of your playing, until you have
constexpr float kDroneLowest = 2.0f;   // Poly: a chord's lowest note counts for this much more: it's mostly its root

float droneScore(const float weights[12], int root)
{
    return weights[root] + 0.6f * weights[(root + 7) % 12] + 0.25f * (weights[(root + 4) % 12] + weights[(root + 3) % 12]);
}

// (Not a TrackedSynth since 2026-12-23: in Poly each of a chord's notes had a drone keeper of its own, all of them
// guessing apart. One hears every note now.)
class DroneBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t) override
    {
        fSampleRate = sampleRate;
        fInput.prepare(sampleRate);
        fLevel.prepare(sampleRate);
        updateMemory();
        BandSteps::warm();
        fRiseCoef = follow(sampleRate, kDroneRise * 1000.0 / 3.0);
        fLouder = follow(sampleRate, 400.0);
        fSofter = follow(sampleRate, 6000.0);
        fFall = EnvelopeFollower::coef(sampleRate, fFade * 1000.0);
        fSlowLfo.prepare(sampleRate);
        fSlowLfo.setRate(0.05);
        reset();
    }

    bool configure(const nlohmann::json& config) override
    {
        fInput.configure(config);
        reset();
        return true;
    }

    uint32_t latency() const override { return fInput.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fInput.setRig(input, numChannels); }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kDroneParamMemory:
            fMemory = value;
            updateMemory();
            break;
        case kDroneParamRegister: fRegister = std::clamp(static_cast<int>(value), 0, 2); break;
        case kDroneParamFifth:    fFifth = value / 100.0f; break;
        case kDroneParamOctave:   fOctaveUp = value / 100.0f; break;
        case kDroneParamMotion:   fMotion = value / 100.0f; break;
        case kDroneParamTone:     fTone = value; break;
        case kDroneParamFade:
            fFade = value;
            fFall = EnvelopeFollower::coef(fSampleRate, fFade * 1000.0);
            break;
        case kDroneParamHold:  fHold = value >= 0.5f; break;
        case kDroneParamLevel: fLevel.setTarget(value / 100.0f); break;
        case kDroneParamPickFilter: fInput.setPickFilter(value); break;
        case kDroneParamTrack: fInput.setTrackRig(value); break;
        case kDroneParamRoot:  fPicked = std::clamp(static_cast<int>(value), 0, 12) - 1; break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fLevel.snap(fLevel.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            // (io[..][i] is the guitar from here on: delayed by the lookahead, if any)
            const NoteTracker::Note& note = fInput.process(io, numChannels, i);
            listen(note);
            if (note.on)
                fGuitar += (std::max(note.envelope, 0.003f) - fGuitar) * (note.envelope > fGuitar ? fLouder : fSofter);
            float left, right;
            render(note.on, left, right);
            const float level = fLevel.next();
            if (numChannels == 1)
            {
                io[0][i] += 0.5f * (left + right) * level;
            }
            else
            {
                io[0][i] += left * level;
                io[1][i] += right * level;
            }
        }
    }

    // The root it's droning on, for the panel: 1..12 for C..B, 0 while it's silent
    float meter() const override { return fRoot >= 0 && fGain > 0.01f ? static_cast<float>(fRoot + 1) : 0.0f; }

    void reset() override
    {
        fInput.reset();
        fSnap = true;
        for (float& w : fWeights)
            w = 0.0f;
        fRoot = fHeard = fRival = -1;
        fRivalFor = 0.0;
        fCount = 0;
        fSinceDecision = 0.0;
        fGain = 0.0f;
        fChange = 1.0f;
        fStarted = false;
        for (int k = 0; k < kVoices; ++k)
            fPhase[k] = std::fmod(0.31 + 0.618 * k, 1.0);
        for (Svf& f : fFilter)
            f.reset();
        for (BandSteps& steps : fSteps)
            steps.reset();
        fGuitar = kDroneGuitar;
        fSlowLfo.reset();
        fDrift.prepare(fSampleRate, 0.13, 0xd70e1u);
        fFilterCount = 0;
    }

private:
    static constexpr int kVoices = 8;

    void updateMemory() { fKeep = std::exp(-kDroneUpdate / (std::max(0.5f, fMemory) * fSampleRate)); }

    void render(bool playing, float& left, float& right)
    {
        // the drone's level: up while you play (or for good, with Hold), down over Fade
        fStarted = fStarted || playing;
        if (fRoot >= 0 && (playing || (fHold && fStarted)))
            fGain += (1.0f - fGain) * fRiseCoef;
        else
            fGain *= fFall;

        // where it should be: the Root you picked, or what it hears, which Hold leaves where it is. A new root: fade
        // out, move, fade back in (at once while silent)
        const int wanted = fPicked >= 0 ? fPicked : (fHold && fRoot >= 0 && fStarted ? fRoot : fHeard);
        if (wanted != fRoot)
        {
            if (fRoot < 0 || fGain * fChange < 0.01f)
            {
                fRoot = wanted;
                fChange = fRoot >= 0 && fGain > 0.01f ? 0.0f : 1.0f;
            }
            else
            {
                fChange -= static_cast<float>(1.0 / (kDroneChangeOut * fSampleRate));
                if (fChange <= 0.0f)
                {
                    fChange = 0.0f;
                    fRoot = wanted;
                }
            }
        }
        else if (fChange < 1.0f)
        {
            fChange = std::min(1.0f, fChange + static_cast<float>(1.0 / (kDroneChangeIn * fSampleRate)));
        }

        const float gain = fGain * fChange;
        left = right = 0.0f;
        if (fRoot >= 0 && gain >= 1e-5f)
            voices(gain, left, right);
    }

    void hear(double midi, float amount)
    {
        const int pitchClass = ((static_cast<int>(std::lround(midi)) % 12) + 12) % 12;
        fWeights[pitchClass] += amount;
    }

    // The pitch-class weights: each sample of a sounding note adds its level to its class (in Poly, every note of a
    // chord); all of them fade with Memory. A decision every 100 ms.
    void listen(const NoteTracker::Note& note)
    {
        if (fInput.poly())
        {
            if (note.on)
            {
                const TrackedInput::Frame& frame = fInput.frame();
                float count = kDroneLowest;
                for (int b = 0; b < TrackedInput::kBands; ++b)
                {
                    if (!frame.sounding[static_cast<size_t>(b)])
                        continue;
                    hear(PolyNoteFinder::kFirstNote + b, count * std::min(1.0f, note.envelope * 4.0f));
                    count = 1.0f;
                }
            }
        }
        else if (note.on && note.hz > 20.0)
        {
            hear(69.0 + 12.0 * std::log2(note.hz / 440.0), std::min(1.0f, note.envelope * 4.0f));
        }
        if (++fCount >= kDroneUpdate)
        {
            fCount = 0;
            for (float& w : fWeights)
                w *= fKeep;
        }
        fSinceDecision += 1.0 / fSampleRate;
        if (fSinceDecision < kDroneDecideSeconds)
            return;
        fSinceDecision = 0.0;
        const int best = droneRoot(fWeights);
        if (fHeard < 0)
        {
            fHeard = best;
            return;
        }
        if (best < 0 || best == fHeard || droneScore(fWeights, best) <= kDroneSwitch * droneScore(fWeights, fHeard))
        {
            fRival = -1;
            return;
        }
        if (best != fRival)
            fRivalFor = 0.0;
        fRival = best;
        fRivalFor += kDroneDecideSeconds;
        if (fRivalFor >= kDroneConfirm)
        {
            fHeard = best;
            fRival = -1;
        }
    }

    void voices(float gain, float& left, float& right)
    {
        // C in the register's octave (1, 2 or 3), up to the root
        const double root = 16.351597831287414 * std::exp2(fRegister + 1) * std::exp2(fRoot / 12.0);
        // three saws on the root, two on the fifth, two an octave up (each pair a little apart and spread, neither side flat
        // or sharp as a whole), a sine on the root for body
        static constexpr double kRatio[kVoices] = { 1.0, 1.0, 1.0, 1.5, 1.5, 2.0, 2.0, 1.0 };
        static constexpr double kCents[kVoices] = { -6.5, 0.0, 6.5, 4.5, -4.5, -4.0, 4.0, 0.0 };
        static constexpr float kPan[kVoices] = { -0.8f, 0.0f, 0.8f, -0.6f, 0.6f, 0.7f, -0.7f, 0.0f };
        const float level[kVoices] = { 1.0f, 1.0f, 1.0f, fFifth, fFifth, fOctaveUp, fOctaveUp, 1.2f };

        // the filter drifts slowly with Motion (an LFO over twenty seconds and a wandering random), and the saws' tuning
        // with it, so their beating never settles into a pattern
        const double slow = fSlowLfo.advance();
        const float drift = fDrift.next();
        if (fFilterCount == 0)
        {
            const double cutoff = fTone * std::exp2(fMotion * (1.2f * Lfo::shape(LfoShape::Sine, slow) + 0.8f * drift));
            for (Svf& f : fFilter)
                f.set(fSampleRate, std::min(cutoff, 0.45 * fSampleRate), 0.9);
            for (int k = 0; k < kVoices; ++k)
            {
                const double sway = 1.0 + 0.7 * fMotion * Lfo::shape(LfoShape::Sine, 3.0 * slow + 0.31 * k);
                fDt[k] = std::min(root * kRatio[k] * std::exp2(kCents[k] * sway / 1200.0) / fSampleRate, 0.45);
            }
        }
        fFilterCount = (fFilterCount + 1) % 32;

        float l = 0.0f, r = 0.0f;
        for (int k = 0; k < kVoices - 1; ++k)
        {
            if (level[k] <= 0.0f)
                continue;
            const float toLeft = level[k] * (1.0f - kPan[k]), toRight = level[k] * (1.0f + kPan[k]);
            fPhase[k] += fDt[k];
            if (fPhase[k] >= 1.0)
            {
                fPhase[k] -= 1.0;
                fSteps[0].step(-2.0f * toLeft, fPhase[k] / fDt[k]);
                fSteps[1].step(-2.0f * toRight, fPhase[k] / fDt[k]);
            }
            const auto v = static_cast<float>(2.0 * fPhase[k] - 1.0);
            l += v * toLeft;
            r += v * toRight;
        }
        advancePhase(fPhase[kVoices - 1], fDt[kVoices - 1]);
        const float body = level[kVoices - 1] * static_cast<float>(std::sin(kTwoPi * fPhase[kVoices - 1]));

        // as loud as the guitar, at half of Level, however hot it is (it was at a fixed level, which buried a guitar straight
        // into an interface)
        const float out = gain * 0.62f * std::min(fGuitar, 0.25f);
        left = fFilter[0].process(fSteps[0].next(l) + body).low * out;
        right = fFilter[1].process(fSteps[1].next(r) + body).low * out;
    }

    double fSampleRate = 48000.0;
    TrackedInput fInput;
    Smoother fLevel;
    bool fSnap = true;
    float fMemory = 8.0f;
    int fRegister = 1;
    float fFifth = 0.6f;
    float fOctaveUp = 0.3f;
    float fMotion = 0.5f;
    float fTone = 1200.0f;
    float fFade = 4.0f;
    bool fHold = false;

    float fWeights[12] {};
    float fKeep = 1.0f;
    int fCount = 0;
    double fSinceDecision = 0.0;
    int fPicked = -1;             // Root: the pitch class, or -1 for Auto
    int fRoot = -1, fHeard = -1;  // what it plays; what it has made of your notes
    int fRival = -1;              // another root that fits better, and for how long
    double fRivalFor = 0.0;
    bool fStarted = false;        // you've played
    float fGain = 0.0f, fChange = 1.0f;
    float fRiseCoef = 1.0f, fFall = 0.0f;
    double fPhase[kVoices] {};
    double fDt[kVoices] {};
    BandSteps fSteps[2];
    float fGuitar = kDroneGuitar, fLouder = 1.0f, fSofter = 1.0f; // the guitar's level lately
    Svf fFilter[2];
    Lfo fSlowLfo;
    RandomLfo fDrift;
    int fFilterCount = 0;
};

// ---------------------------------------------------------------------------------------------------------------------
// Harmonic Painter

class HarmonicPainterBlock : public TrackedSynth {
public:
    HarmonicPainterBlock()
    {
        setAttack(5.0f);
        setRelease(300.0f);
        setMix(100.0f);
        updateShape();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kHarmonicParamTilt:
            fTilt = value;
            updateShape();
            break;
        case kHarmonicParamOddEven:
            fOddEven = value / 100.0f;
            updateShape();
            break;
        case kHarmonicParamStretch:
            fStretch = value / 100.0f;
            updateShape();
            break;
        case kHarmonicParamShimmer: fShimmer = value / 100.0f; break;
        case kHarmonicParamRate:
            fRate = value;
            updateRates();
            break;
        case kHarmonicParamSpread:
            fSpread = value / 100.0f;
            updateShape();
            break;
        case kHarmonicParamAttack:  setAttack(value); break;
        case kHarmonicParamRelease: setRelease(value); break;
        case kHarmonicParamOctave:  setOctave(value); break;
        case kHarmonicParamGlide:   setGlide(value); break;
        case kHarmonicParamMix:     setMix(value); break;
        case kHarmonicParamPickFilter: setPickFilter(value); break;
        case kHarmonicParamTrack:   setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        for (int k = 0; k < kHarmonicPartials; ++k)
            fOctaves[k] = std::log2(static_cast<float>(k + 1));
        updateRates();
    }

    void resetVoice() override
    {
        for (int k = 0; k < kHarmonicPartials; ++k)
        {
            const double phase = kTwoPi * hash01(static_cast<uint32_t>(k + 1) * 2654435761u);
            fCos[k] = static_cast<float>(std::cos(phase));
            fSin[k] = static_cast<float>(std::sin(phase));
            fLeft[k] = fRight[k] = 0.0f;
            fSeed[k] = 0x9e3779b9u + static_cast<uint32_t>(k) * 7u;
            fDriftAt[k] = hash01(static_cast<uint32_t>(k) * 7177u);
            fDriftFrom[k] = random(k);
            fDriftTo[k] = random(k);
        }
        fCount = 0;
        fLanes = fRows = 0;
        fFresh = true;
    }

    // Sines, each a point going round a circle: 128 of them at once, in rows of eight (the first 32, as they were, end at
    // 2.6 kHz on a guitar's low E). What changes about them changes every 32 samples, their levels in a straight line between.
    void render(const Note& note, float& left, float& right) override
    {
        if (fCount == 0)
            control(note);
        fCount = (fCount + 1) % kBlock;
        alignas(32) float l[8] {}, r[8] {};
        for (int at = 0; at < fLanes; at += 8)
            for (int j = 0; j < 8; ++j)
            {
                const int k = at + j;
                fLeft[k] += fLeftStep[k];
                fRight[k] += fRightStep[k];
                const float s = fSin[k] * fTurnCos[k] + fCos[k] * fTurnSin[k];
                fCos[k] = fCos[k] * fTurnCos[k] - fSin[k] * fTurnSin[k];
                fSin[k] = s;
                l[j] += s * fLeft[k];
                r[j] += s * fRight[k];
            }
        left = right = 0.0f;
        for (int j = 0; j < 8; ++j)
        {
            left += l[j];
            right += r[j];
        }
        left *= note.amp;
        right *= note.amp;
    }

private:
    static constexpr int kBlock = 32;

    float random(int k)
    {
        uint32_t& s = fSeed[k];
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<float>(s) / 2147483648.0f - 1.0f;
    }

    void control(const Note& note)
    {
        // A string's upper harmonics die away first: as the note does, it mellows. Tilt is the sound of a note as it's picked
        const float mellow = -0.7f * (1.0f - std::min(1.0f, note.play / 0.7f));
        const auto step = static_cast<float>(kTwoPi * note.dt);
        constexpr auto kTop = static_cast<float>(0.45 * kTwoPi);
        float level[kHarmonicPartials];
        int count = 0;
        for (int k = 0; k < kHarmonicPartials; ++k)
        {
            // (fading out from 0.4 of the sample rate, gone at 0.45)
            const float turn = std::min(step * fRatio[k], kTop);
            level[k] = fAmp[k] * std::min(1.0f, (kTop - turn) * (1.0f / (0.05f * 6.2831853f)));
            // the sine and cosine of an angle within a half turn, by their series about a quarter turn (all eight of a row
            // at once)
            const float y = turn - 1.5707963f, y2 = y * y;
            fTurnSin[k] = 1.0f - y2 * (0.5f - y2 * (1.0f / 24.0f - y2 * (1.0f / 720.0f - y2 * (1.0f / 40320.0f - y2 * (1.0f / 3628800.0f)))));
            fTurnCos[k] = -y * (1.0f - y2 * (1.0f / 6.0f - y2 * (1.0f / 120.0f - y2 * (1.0f / 5040.0f - y2 * (1.0f / 362880.0f - y2 * (1.0f / 39916800.0f))))));
            const float round = 1.5f - 0.5f * (fCos[k] * fCos[k] + fSin[k] * fSin[k]);
            fCos[k] *= round;
            fSin[k] *= round;
        }
        while (count < kHarmonicPartials && step * fRatio[count] < kTop)
            ++count;
        // The loudness is the same whatever the shape (to the ear, for which highs count for more)
        float power = 1e-9f;
        for (int k = 0; k < count; ++k)
            power += level[k] * level[k] * std::min(3.5f, 0.75f + 0.25f * static_cast<float>(k + 1));
        const float gain = 0.23f / std::sqrt(0.5f * power);
        const int rows = (count + 7) / 8 * 8, lanes = std::max(fRows, rows); // (a row past the top fades out first)
        for (int k = 0; k < lanes; ++k)
        {
            float to = k < count ? level[k] * gain : 0.0f;
            if (mellow < -0.001f && k > 0)
                to *= std::exp2(mellow * fOctaves[k]);
            if (fShimmer > 0.0f)
            {
                fDriftAt[k] += fDriftStep[k];
                if (fDriftAt[k] >= 1.0f)
                {
                    fDriftAt[k] -= std::floor(fDriftAt[k]);
                    fDriftFrom[k] = fDriftTo[k];
                    fDriftTo[k] = random(k);
                }
                const float t = fDriftAt[k] * fDriftAt[k] * (3.0f - 2.0f * fDriftAt[k]);
                to *= 1.0f + 0.95f * fShimmer * (fDriftFrom[k] + (fDriftTo[k] - fDriftFrom[k]) * t);
            }
            const float toLeft = to * (1.0f - fPan[k]), toRight = to * (1.0f + fPan[k]);
            if (fFresh)
            {
                fLeft[k] = toLeft;
                fRight[k] = toRight;
            }
            fLeftStep[k] = (toLeft - fLeft[k]) / kBlock;
            fRightStep[k] = (toRight - fRight[k]) / kBlock;
        }
        fFresh = false;
        fLanes = lanes;
        fRows = rows;
    }

    void updateShape()
    {
        // Tilt in dB per octave; Odd/Even fades the even (or odd) harmonics above the fundamental; Stretch pulls the
        // harmonics sharp, more the higher they are (a stiff string's or a bell's); Spread puts the odd ones on one side and the
        // even on the other, the fundamental in the middle
        const float exponent = fTilt / 6.0206f;
        const double b = 0.002 * fStretch;
        for (int k = 0; k < kHarmonicPartials; ++k)
        {
            const int n = k + 1;
            float a = std::pow(static_cast<float>(n), exponent);
            if (n > 1)
                a *= n % 2 == 0 ? std::min(1.0f, 1.0f + fOddEven) : std::min(1.0f, 1.0f - fOddEven);
            fAmp[k] = a;
            fRatio[k] = static_cast<float>(n * std::sqrt(1.0 + b * n * n));
            fPan[k] = n == 1 ? 0.0f : n % 2 == 1 ? -fSpread : fSpread;
        }
    }

    void updateRates()
    {
        for (int k = 0; k < kHarmonicPartials; ++k)
            fDriftStep[k] = static_cast<float>(fRate * (0.6 + 0.8 * hash01(static_cast<uint32_t>(k) * 40503u)) * kBlock / fSampleRate);
    }

    float fTilt = -6.0f;
    float fOddEven = 0.0f;
    float fStretch = 0.0f;
    float fShimmer = 0.2f;
    float fRate = 0.5f;
    float fSpread = 0.3f;
    alignas(32) float fAmp[kHarmonicPartials] {}, fRatio[kHarmonicPartials] {}, fPan[kHarmonicPartials] {}, fOctaves[kHarmonicPartials] {};
    alignas(32) float fCos[kHarmonicPartials] {}, fSin[kHarmonicPartials] {}, fTurnCos[kHarmonicPartials] {}, fTurnSin[kHarmonicPartials] {};
    alignas(32) float fLeft[kHarmonicPartials] {}, fRight[kHarmonicPartials] {}, fLeftStep[kHarmonicPartials] {}, fRightStep[kHarmonicPartials] {};
    float fDriftAt[kHarmonicPartials] {}, fDriftStep[kHarmonicPartials] {}, fDriftFrom[kHarmonicPartials] {}, fDriftTo[kHarmonicPartials] {};
    uint32_t fSeed[kHarmonicPartials] {};
    int fCount = 0, fLanes = 0, fRows = 0;
    bool fFresh = true;
};

} // namespace

const float* wavetableWave(int table, int frame, int harmonics, int& size)
{
    int level = 0;
    while (level < kWaveLevels - 1 && kWaveTops[level + 1] <= harmonics)
        ++level;
    size = waveSize(level);
    const WaveBank& bank = WaveBank::get();
    return bank.data.data() + bank.place(std::clamp(table, 0, kWavetableCount - 1), std::clamp(frame, 0, kWavetableFrames - 1), level);
}

int droneRoot(const float weights[12])
{
    int best = -1;
    float bestScore = 0.0f;
    for (int root = 0; root < 12; ++root)
    {
        const float score = droneScore(weights, root);
        if (score > bestScore * 1.0001f && score > 1e-6f)
        {
            best = root;
            bestScore = score;
        }
    }
    return best;
}

#define TRACKED_SYNTH_TAIL                                                                                             \
    -1, -1, false, nullptr, 24.0f, MeterStyle::Reduction, true, false, true

#define PICK_FILTER_AND_TRACK                                                                                          \
    ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },                                          \
    ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames }

const BlockDescriptor kThereminBlockDescriptor = {
    "theremin",
    "Theremin",
    Category::Synth,
    kThereminParamCount,
    {
        ParamSpec { "Glide", "ms", 1.0f, 1000.0f, 120.0f, ParamScale::Log },
        ParamSpec { "Vibrato", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 2.0f, 9.0f, 5.5f, ParamScale::Linear },
        ParamSpec { "Wobble", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Timbre", "%", 0.0f, 100.0f, 15.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 60.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
    },
    [] { return std::unique_ptr<Block>(new Voiced<ThereminBlock>()); },
    TRACKED_SYNTH_TAIL,
};

const BlockDescriptor kSyncLeadBlockDescriptor = {
    "synclead",
    "Sync Lead",
    Category::Synth,
    kSyncParamCount,
    {
        ParamSpec { "Sync", "x", 1.0f, 8.0f, 2.0f, ParamScale::Linear },
        ParamSpec { "Env", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "ms", 20.0f, 3000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Sub", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 500.0f, 16000.0f, 6000.0f, ParamScale::Log },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 3.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 150.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
    },
    [] { return std::unique_ptr<Block>(new Voiced<SyncLeadBlock>()); },
    TRACKED_SYNTH_TAIL,
};

const BlockDescriptor kPdSynthBlockDescriptor = {
    "pdsynth",
    "Phase Distortion",
    Category::Synth,
    kPdParamCount,
    {
        ParamSpec { "Wave", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kPdWaveNames },
        ParamSpec { "Amount", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Env", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "ms", 20.0f, 3000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Sustain", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Detune", "ct", 0.0f, 50.0f, 6.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 2.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
    },
    [] { return std::unique_ptr<Block>(new Voiced<PdSynthBlock>()); },
    TRACKED_SYNTH_TAIL,
};

const BlockDescriptor kWavetableBlockDescriptor = {
    "wavetable",
    "Wavetable",
    Category::Synth,
    kWavetableParamCount,
    {
        ParamSpec { "Table", "", 0.0f, static_cast<float>(kWavetableCount - 1), 0.0f, ParamScale::Choice, kWavetableNames },
        ParamSpec { "Position", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Env", "%", -100.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "LFO Rate", "Hz", 0.05f, 10.0f, 0.3f, ParamScale::Log },
        ParamSpec { "LFO Depth", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 5.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 250.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
    },
    [] { return std::unique_ptr<Block>(new Voiced<WavetableBlock>()); },
    TRACKED_SYNTH_TAIL,
};

const BlockDescriptor kSubBassBlockDescriptor = {
    "subbass",
    "Sub Bass",
    Category::Synth,
    kSubBassParamCount,
    {
        ParamSpec { "Wave", "", 0.0f, 3.0f, 3.0f, ParamScale::Choice, kSubBassWaveNames },
        ParamSpec { "Sub", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Cutoff", "Hz", 40.0f, 5000.0f, 500.0f, ParamScale::Log },
        ParamSpec { "Resonance", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Growl", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Env", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 3.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 120.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 1.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 20.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
    },
    [] { return std::unique_ptr<Block>(new Voiced<SubBassBlock>()); },
    TRACKED_SYNTH_TAIL,
};

const BlockDescriptor kLaserBlockDescriptor = {
    "laser",
    "Laser",
    Category::Synth,
    kLaserParamCount,
    {
        ParamSpec { "Dive", "st", 0.0f, 48.0f, 24.0f, ParamScale::Linear },
        ParamSpec { "Speed", "ms", 10.0f, 2000.0f, 150.0f, ParamScale::Log },
        ParamSpec { "Wave", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kLaserWaveNames },
        ParamSpec { "Repeat", "Hz", 0.0f, 20.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Echo", "%", 0.0f, 100.0f, 35.0f, ParamScale::Linear },
        ParamSpec { "Time", "ms", 20.0f, kLaserMaxEchoMs, 180.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 150.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
    },
    [] { return std::unique_ptr<Block>(new Voiced<LaserBlock>()); },
    TRACKED_SYNTH_TAIL,
};

const BlockDescriptor kDroneBlockDescriptor = {
    "drone",
    "Drone Keeper",
    Category::Synth,
    kDroneParamCount,
    {
        ParamSpec { "Memory", "s", 2.0f, 30.0f, 8.0f, ParamScale::Log },
        ParamSpec { "Register", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kDroneRegisterNames },
        ParamSpec { "Fifth", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Octave Up", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Motion", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 200.0f, 8000.0f, 1200.0f, ParamScale::Log },
        ParamSpec { "Fade", "s", 0.5f, 20.0f, 4.0f, ParamScale::Log },
        ParamSpec { "Hold", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Level", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
        ParamSpec { "Root", "", 0.0f, 12.0f, 0.0f, ParamScale::Choice, kDroneRootNames },
    },
    [] { return std::unique_ptr<Block>(new DroneBlock()); },
    -1, -1, false, "Droning", 12.0f, MeterStyle::Note, true, false, true,
};

const BlockDescriptor kHarmonicPainterBlockDescriptor = {
    "harmonicpainter",
    "Harmonic Painter",
    Category::Synth,
    kHarmonicParamCount,
    {
        ParamSpec { "Tilt", "dB/oct", -18.0f, 6.0f, -6.0f, ParamScale::Linear },
        ParamSpec { "Odd/Even", "%", -100.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Stretch", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Shimmer", "%", 0.0f, 100.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 0.05f, 8.0f, 0.5f, ParamScale::Log },
        ParamSpec { "Spread", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 3000.0f, 5.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 5000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        PICK_FILTER_AND_TRACK,
    },
    [] { return std::unique_ptr<Block>(new Voiced<HarmonicPainterBlock>()); },
    TRACKED_SYNTH_TAIL,
};

} // namespace lunarrig
