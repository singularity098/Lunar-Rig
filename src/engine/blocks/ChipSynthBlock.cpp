// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/ChipSynthBlock.hpp"

#include "engine/blocks/SynthParts.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/BandSteps.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/Lfo.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace lunarrig {

namespace {

constexpr const char* kOctaveNames[] = { "-2", "-1", "0", "+1" };
// Never reorder, remove or add one of these once released (Choices), without a migration like chipMigrate()'s
constexpr const char* kWaveNames[] = { "Pulse 12%", "Pulse 25%", "Pulse 50%", "Triangle", "Saw", "Organ", "Metal" };
constexpr const char* kArpNames[] = { "Off",   "Octave", "Major",   "Minor",   "Fifth",     "2 Octaves",
                                      "Sus 4", "Dim",    "Major 7", "Minor 7", "Chord" };
constexpr const char* kDutyNames[] = { "Steady", "Pick", "Step", "Sweep" };
constexpr const char* kSecondNames[] = { "Off", "Detune", "Octave", "Fifth", "Bass" };
constexpr const char* kEnvelopeNames[] = { "Follow", "Hold", "Pluck", "Blip", "Swell" };
static_assert(sizeof(kWaveNames) / sizeof(kWaveNames[0]) == kChipWaveCount);
static_assert(sizeof(kArpNames) / sizeof(kArpNames[0]) == kChipArpCount);
static_assert(sizeof(kDutyNames) / sizeof(kDutyNames[0]) == kChipDutyCount);
static_assert(sizeof(kSecondNames) / sizeof(kSecondNames[0]) == kChipSecondCount);
static_assert(sizeof(kEnvelopeNames) / sizeof(kEnvelopeNames[0]) == kChipEnvelopeCount);

struct Arp {
    int size;
    int notes[4]; // semitones
};
constexpr Arp kArps[kChipArpCount] = {
    { 1, {} },          { 2, { 0, 12 } },      { 3, { 0, 4, 7 } },     { 3, { 0, 3, 7 } },     { 3, { 0, 7, 12 } }, { 3, { 0, 12, 24 } },
    { 3, { 0, 5, 7 } }, { 4, { 0, 3, 6, 9 } }, { 4, { 0, 4, 7, 11 } }, { 4, { 0, 3, 7, 10 } }, { 1, {} },
};

// The lists until 2026-12-25 were the first of these: a saved value is a place in a list that long
constexpr int kOldWaves = 4, kOldArps = 5;
int fromOldList(float normalized, int count) { return std::clamp(static_cast<int>(std::lround(normalized * (count - 1))), 0, count - 1); }

constexpr double kFrameHz = 60.0; // a game's music moves once a picture
constexpr double kVibratoHz = 6.0, kVibratoCents = 40.0;
constexpr double kVibratoDelay = 0.15; // s after the pick, then fading in over the same again
constexpr double kEchoBeats = 0.375;   // a dotted sixteenth
constexpr double kEchoMaxMs = 450.0;

// A cycle made of steps (the triangle's 32, the saw's 7, the organ's 32 at four bits, the metal's 93 bits), at one
// loudness and with no DC
struct Staircase {
    std::array<float, 96> level {};
    int size = 1;

    void settle(float rms)
    {
        float mean = 0.0f, power = 0.0f;
        for (int i = 0; i < size; ++i)
            mean += level[static_cast<size_t>(i)] / static_cast<float>(size);
        for (int i = 0; i < size; ++i)
        {
            float& v = level[static_cast<size_t>(i)];
            v -= mean;
            power += v * v / static_cast<float>(size);
        }
        for (int i = 0; i < size; ++i)
            level[static_cast<size_t>(i)] *= rms / std::sqrt(power);
    }
};

struct Staircases {
    Staircase triangle, saw, organ, metal;

    Staircases()
    {
        // down from the top in 16 steps, and up again
        triangle.size = 32;
        for (int i = 0; i < 32; ++i)
            triangle.level[static_cast<size_t>(i)] = static_cast<float>(i < 16 ? 15 - i : i - 16);
        triangle.settle(1.0f); // (nearly all of it is its fundamental, which the ear hears least)
        // an adder that adds six times and starts again
        saw.size = 7;
        for (int i = 0; i < 7; ++i)
            saw.level[static_cast<size_t>(i)] = static_cast<float>(i);
        saw.settle(0.8f);
        // a handheld's 32 samples of four bits: the note and its octaves
        organ.size = 32;
        for (int i = 0; i < 32; ++i)
        {
            const double p = 2.0 * M_PI * (i + 0.5) / 32.0;
            const double y = std::sin(p) + 0.7 * std::sin(2.0 * p) + 0.45 * std::sin(4.0 * p) + 0.3 * std::sin(8.0 * p);
            organ.level[static_cast<size_t>(i)] = static_cast<float>(std::round(7.5 + 3.9 * y));
        }
        organ.settle(0.85f);
        // the noise channel's short loop: 93 random bits, over and over, which is a note with everything out of tune in it
        metal.size = 93;
        uint32_t bits = 1;
        for (int i = 0; i < 93; ++i)
        {
            metal.level[static_cast<size_t>(i)] = (bits & 1u) != 0u ? -1.0f : 1.0f;
            const uint32_t feed = (bits ^ (bits >> 6)) & 1u;
            bits = (bits >> 1) | (feed << 14);
        }
        metal.settle(1.65f);
    }

    static const Staircases& get()
    {
        static const Staircases all;
        return all;
    }
};

// One of the chip's channels: a wave at a pitch
class Channel {
public:
    void reset(double phase = 0.0)
    {
        fSteps.reset();
        fAt = phase;
        fStep = 0;
        fSize = 0;
        fHigh = false;
        fSoft = 0.0f;
    }

    // One sample, `dt` of a cycle on. `width`: the share of its cycle a pulse is high
    float next(int wave, double dt, double width)
    {
        dt = std::min(dt, 0.45);
        if (wave <= kChipWavePulse50)
            return fSteps.next(pulse(dt, width));
        const float y = fSteps.next(staircase(dt, stairs(wave)));
        if (wave != kChipWaveMetal)
            return y;
        // (93 bits a cycle is a hiss with a note in it: softened, it's the note with a rattle)
        fSoft += (y - fSoft) * std::min(0.9f, static_cast<float>(2.0 * M_PI * 7.0 * dt));
        return fSoft;
    }

private:
    static const Staircase& stairs(int wave)
    {
        const Staircases& all = Staircases::get();
        return wave == kChipWaveTriangle ? all.triangle : wave == kChipWaveSaw ? all.saw : wave == kChipWaveOrgan ? all.organ : all.metal;
    }

    // (as loud at any width, and with no DC: a thin pulse has a lot, which thumped at every note's start and end)
    float pulse(double dt, double width)
    {
        if (fSize != 0)
        {
            fAt = (fStep + fAt) / fSize;
            fSize = 0;
        }
        const auto w = static_cast<float>(width);
        const float gain = 0.84f / std::sqrt(w * (1.0f - w)), low = -w * gain;
        // the width moves the levels a hair and the falling edge, which may have been passed already
        float level = fHigh ? low + gain : low;
        const auto flip = [&](bool high, double since) {
            fHigh = high;
            fSteps.step(high ? gain : -gain, since);
            level = high ? low + gain : low;
        };
        fAt += dt;
        if (fHigh && fAt >= width)
            flip(false, std::min(1.0, (fAt - width) / dt));
        if (fAt >= 1.0)
        {
            fAt -= 1.0;
            if (!fHigh)
                flip(true, fAt / dt);
            if (fAt >= width)
                flip(false, (fAt - width) / dt);
        }
        return level;
    }

    float staircase(double dt, const Staircase& s)
    {
        if (fSize != s.size)
        {
            const double phase = fSize == 0 ? fAt : (fStep + fAt) / fSize;
            const double at = phase * s.size;
            fSize = s.size;
            fStep = std::min(static_cast<int>(at), s.size - 1);
            fAt = std::clamp(at - fStep, 0.0, 0.999);
        }
        const double d = dt * s.size;
        fAt += d;
        while (fAt >= 1.0)
        {
            fAt -= 1.0;
            const float before = s.level[static_cast<size_t>(fStep)];
            fStep = fStep + 1 < s.size ? fStep + 1 : 0;
            const float now = s.level[static_cast<size_t>(fStep)];
            if (now != before)
                fSteps.step(now - before, fAt / d);
        }
        return s.level[static_cast<size_t>(fStep)];
    }

    BandSteps fSteps;
    double fAt = 0.0;   // where in the cycle (a pulse), or in the step it's on (a staircase)
    int fStep = 0, fSize = 0; // (0: a pulse)
    bool fHigh = false;
    float fSoft = 0.0f;
};

class ChipSynthBlock : public TrackedSynth {
public:
    ChipSynthBlock()
    {
        setAttack(1.0f);
        setRelease(30.0f);
        setGlide(0.1f);
        setMix(100.0f);
    }

    bool configure(const nlohmann::json& config) override
    {
        fChannels = config.is_object() && config.contains(kChipChannelsKey);
        applyChoices();
        return TrackedSynth::configure(config);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kChipParamWave:
            fWaveValue = value;
            applyChoices();
            break;
        case kChipParamArp:
            fArpValue = value;
            applyChoices();
            break;
        case kChipParamArpRate:  fArpHz = value; break;
        case kChipParamQuantize: fQuantize = value >= 0.5f; break;
        case kChipParamVibrato:  fVibrato = value / 100.0f; break;
        case kChipParamCrush:    fCrush = value / 100.0f; break;
        case kChipParamOctave:   setOctave(value); break;
        case kChipParamMix:      setMix(value); break;
        case kChipParamPickFilter: setPickFilter(value); break;
        case kChipParamTrack:    setTrack(value); break;
        case kChipParamDuty:     fDutyValue = std::clamp(static_cast<int>(value), 0, kChipDutyCount - 1); break;
        case kChipParamSecond:   fSecondValue = std::clamp(static_cast<int>(value), 0, kChipSecondCount - 1); break;
        case kChipParamEnvelope: fEnvelopeValue = std::clamp(static_cast<int>(value), 0, kChipEnvelopeCount - 1); break;
        case kChipParamSlide:    fSlideValue = value; break;
        case kChipParamNoise:    fNoiseValue = value / 100.0f; break;
        case kChipParamEcho:     fEchoValue = value / 100.0f; break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm > 0.0 && bpm != fBpm)
        {
            fBpm = bpm;
            updateEcho();
        }
    }

protected:
    void prepareVoice() override
    {
        BandSteps::warm();
        Staircases::get();
        fVibratoLfo.prepare(fSampleRate);
        fVibratoLfo.setRate(kVibratoHz);
        fSweepLfo.prepare(fSampleRate);
        fSweepLfo.setRate(0.55);
        fVolumeStep = follow(fSampleRate, 0.7);
        fVolumeOff = follow(fSampleRate, 6.0);
        fEchoLine.prepare(static_cast<size_t>(std::ceil(2.0 * kEchoMaxMs / 1000.0 * fSampleRate)) + 4);
        fEchoTime.prepare(fSampleRate, 2.0);
        fEchoGlide = follow(fSampleRate, 20.0);
        updateEcho();
        fEchoTime.snap();
    }

    void resetVoice() override
    {
        fFirst.reset();
        fSecond.reset(0.37);
        fNoiseSteps.reset();
        fArpPhase = 0.0;
        fArpStep = 0;
        fFrameClock = 0.0;
        fFrames = 1 << 20;
        fSince = 1e9;
        fVolume = fRegister = 0.0f;
        fNoiseVolume = 0.0f;
        fBits = 0x2a5bu;
        fVibratoLfo.reset();
        fSweepLfo.reset();
        fEchoLine.reset();
        fEchoTime.snap();
        fEchoNow = fChannels ? fEchoValue : 0.0f;
        fHeld[0] = fHeld[1] = 0.0f;
        fHold = 1.0f;
    }

    void shareWith(TrackedSynth& voice) const override
    {
        auto& chip = static_cast<ChipSynthBlock&>(voice);
        chip.fChannels = fChannels;
        chip.applyChoices();
    }

    double targetHz(double tracked) override
    {
        if (!fQuantize || tracked <= 0.0)
            return tracked;
        return 440.0 * std::exp2(std::round(12.0 * std::log2(tracked / 440.0)) / 12.0);
    }

    void render(const Note& note, float& left, float& right) override
    {
        if (note.onset)
        {
            fArpStep = 0;
            fArpPhase = 0.0;
        }
        const Arp& arp = kArps[fArp];
        if (arp.size > 1)
            stepArp();
        play(note, note.dt, arp.notes[fArpStep % arp.size], left, right);
    }

    // The chord you hold on one channel, one note after another: a console has two or three channels, so its games' chords
    // were played like this, too fast to follow, and the shimmer is half their sound
    bool oneChannel() const override { return fArp == kChipArpChord; }

    void renderChord(const Note* notes, int count, float& left, float& right) override
    {
        left = right = 0.0f;
        if (count == 0)
            return;
        // the notes held; when none is, the ones dying away
        int held[kVoices], n = 0;
        Note all = notes[0];
        all.on = all.onset = false;
        for (int k = 0; k < count; ++k)
        {
            all.on = all.on || notes[k].on;
            all.onset = all.onset || notes[k].onset;
            all.amp = std::max(all.amp, notes[k].amp);
            all.hard = std::max(all.hard, notes[k].hard);
            all.play = std::max(all.play, notes[k].play);
        }
        for (int k = 0; k < count; ++k)
            if (notes[k].on || !all.on)
                held[n++] = k;
        // (the notes of one strum start within moments of each other: it's one start)
        all.onset = all.onset && fSince > 0.06;
        stepArp();
        const Note& turn = notes[held[fArpStep % n]];
        // (three voices' chord is louder than one channel's)
        const float level = n > 1 ? 1.35f : 1.0f;
        play(all, turn.dt, 0, left, right);
        left *= level;
        right *= level;
    }

    // The chip's output stage, which every voice shares: its coarse samples (Crush), and the echo
    void finish(float& left, float& right) override
    {
        const float full = fullScale();
        if (fCrush > 0.0f)
        {
            // fewer bits, then fewer samples too from halfway up (each held until the next)
            fHold += std::min(1.0f, static_cast<float>(44100.0 / fSampleRate) * std::exp2(-5.0f * std::max(0.0f, fCrush - 0.5f)));
            if (fHold >= 1.0f || fCrush <= 0.5f)
            {
                fHold -= std::floor(fHold);
                const float step = full * std::exp2(-(15.0f - 11.0f * fCrush));
                fHeld[0] = std::round(left / step) * step;
                fHeld[1] = std::round(right / step) * step;
            }
            left = fHeld[0];
            right = fHeld[1];
        }
        // the echo: the notes again a dotted sixteenth later, softer, as games played them on a channel they had to spare: first
        // on the right, then on the left, and once round again
        const float wanted = fChannels ? fEchoValue : 0.0f;
        fEchoNow += (wanted - fEchoNow) * fEchoGlide;
        fEchoTime.advance();
        const float once = fEchoTime.read([this](double at) { return fEchoLine.readFractional(at); });
        const float twice = fEchoTime.read([this](double at) { return fEchoLine.readFractional(2.0 * at); });
        fEchoLine.write(fEchoNow > 1e-4f ? (0.5f * (left + right) + 0.4f * fEchoNow * twice) : 0.0f);
        left += fEchoNow * (0.12f * once + 0.5f * twice);
        right += fEchoNow * (0.75f * once + 0.08f * twice);
    }

private:
    // The level of a channel at full volume, for a guitar this hot
    float fullScale() const { return 4.0f * std::min(reference(), 0.25f); }

    void stepArp()
    {
        fArpPhase += fArpHz / fSampleRate;
        if (fArpPhase >= 1.0)
        {
            fArpPhase -= 1.0;
            fArpStep = (fArpStep + 1) % 5040; // (any chord's size goes into it)
        }
    }

    // One sample of the note at `dt`, `semitones` up
    void play(const Note& note, double dt, int semitones, float& left, float& right)
    {
        const int duty = fChannels ? fDutyValue : 0, second = fChannels ? fSecondValue : 0, envelope = fChannels ? fEnvelopeValue : 0;
        if (note.onset)
        {
            fSince = 0.0;
            fFrames = 0;
            fFrameClock = 0.0;
        }
        fSince += 1.0 / fSampleRate;
        fFrameClock += kFrameHz / fSampleRate;
        const bool frame = fFrameClock >= 1.0 || note.onset;
        if (fFrameClock >= 1.0)
        {
            fFrameClock -= 1.0;
            fFrames = std::min(fFrames + 1, 1 << 20);
        }
        if (frame)
            fNoiseVolume = std::max(0.0f, 1.0f - static_cast<float>(fFrames) / 9.0f);

        // the pitch: the arpeggio's step, the slide (a third of the way there every frame), the vibrato
        double shift = semitones;
        if (fChannels && fSlideValue != 0.0f && fFrames < 24)
            shift += fSlideValue * std::pow(0.68, fFrames);
        const double fade = std::clamp((fSince - kVibratoDelay) / kVibratoDelay, 0.0, 1.0);
        const float lfo = Lfo::shape(LfoShape::Sine, fVibratoLfo.advance());
        shift += fVibrato * fade * kVibratoCents / 100.0 * lfo;
        if (shift != fShift)
        {
            fShift = shift;
            fRatio = std::exp2(shift / 12.0);
        }
        dt *= fRatio;

        // the volume: your string's, or one of the chip's own shapes
        const float full = note.full;
        const float hard = 0.35f + 0.65f * std::min(1.0f, note.hard);
        float volume = 0.0f;
        switch (envelope)
        {
        case kChipEnvelopeHold:  volume = note.on ? 0.6f : 0.0f; break;
        case kChipEnvelopePluck: volume = note.on ? hard * std::max(0.0f, 1.0f - moment() / 40.0f) : 0.0f; break;
        case kChipEnvelopeBlip:  volume = hard * std::max(0.0f, 1.0f - moment() / 8.0f); break;
        case kChipEnvelopeSwell: volume = note.on ? 0.65f * std::min(1.0f, moment() / 28.0f) : 0.0f; break;
        default:                 volume = std::min(1.0f, note.amp / full); break;
        }
        if (fCrush > 0.0f)
        {
            // sixteen steps, set once a frame (a pick's rise at once). They count from your hard picks: from full scale, a guitar
            // straight into an interface had three or four of them and its notes stopped short
            const float steps = std::round(volume * 15.0f) / 15.0f;
            if (frame || (steps > fRegister && fSince < 0.05))
                fRegister = volume > 0.004f ? std::max(steps, 1.0f / 15.0f) : 0.0f;
            volume = fRegister;
        }
        fVolume += (volume - fVolume) * (volume > 0.0f || envelope == kChipEnvelopeFollow ? fVolumeStep : fVolumeOff);

        // the channels
        const bool isPulse = fWave <= kChipWavePulse50;
        float a = fFirst.next(fWave, dt, isPulse ? width(duty) : 0.5);
        if (second == kChipSecondOff)
        {
            left = right = a * fVolume;
        }
        else
        {
            static constexpr double kRatios[kChipSecondCount] = { 1.0, 1.0057, 2.0, 1.498307, 0.5 };
            static constexpr float kLevels[kChipSecondCount] = { 0.0f, 0.8f, 0.55f, 0.65f, 0.95f };
            const float b = kLevels[second] * fSecond.next(second == kChipSecondBass ? kChipWaveTriangle : fWave, dt * kRatios[second],
                                                           isPulse ? width(duty) : 0.5);
            // one a little to each side; the bass stays in the middle
            const float side = second == kChipSecondBass ? 0.0f : 0.35f;
            a *= 0.85f;
            left = (a * (1.0f + side) + b * (1.0f - side)) * fVolume;
            right = (a * (1.0f - side) + b * (1.0f + side)) * fVolume;
        }
        if (fChannels && fNoiseValue > 0.0f && (fNoiseVolume > 0.0f || fNoiseTail > 0))
        {
            const float n = noise() * fNoiseValue * hard;
            left += n;
            right += n;
        }
        const float level = 0.27f * full;
        left *= level;
        right *= level;
    }

    // Frames since the pick, and the part of one
    float moment() const { return static_cast<float>(fFrames) + static_cast<float>(fFrameClock); }

    // How much of its cycle a pulse is high
    double width(int duty)
    {
        static constexpr double kWidths[] = { 0.125, 0.25, 0.5 };
        const double own = kWidths[fWave];
        switch (duty)
        {
        case kChipDutyPick: // thin for an instant, as a pick is
            return fFrames < 2 ? (fWave == kChipWavePulse12 ? 0.5 : 0.125) : own;
        case kChipDutyStep: // through all three, a few frames each
        {
            static constexpr int kSteps[] = { 0, 1, 2, 1 };
            return kWidths[kSteps[(fFrames / 4 + fWave) % 4]];
        }
        case kChipDutySweep: // slowly, all the way: a home computer's
            return 0.29 + 0.21 * Lfo::shape(LfoShape::Triangle, fSweepLfo.advance());
        default: return own;
        }
    }

    // The noise channel: a shift register's random bits, clocked faster than any note and slowing down, in a volume that
    // steps down frame by frame
    float noise()
    {
        if (fNoiseVolume > 0.0f)
            fNoiseTail = BandSteps::kDelay * 2;
        else
            --fNoiseTail;
        const double clock = 15000.0 * std::pow(0.86, std::min(fFrames, 12)) / fSampleRate;
        float level = (fBits & 1u) != 0u ? -1.0f : 1.0f;
        fNoiseClock += clock;
        while (fNoiseClock >= 1.0)
        {
            fNoiseClock -= 1.0;
            const uint32_t feed = (fBits ^ (fBits >> 1)) & 1u;
            fBits = (fBits >> 1) | (feed << 14);
            const float now = (fBits & 1u) != 0u ? -1.0f : 1.0f;
            if (now != level)
                fNoiseSteps.step(now - level, std::min(1.0, fNoiseClock / clock));
            level = now;
        }
        return fNoiseSteps.next(level) * fNoiseVolume * 0.9f;
    }

    // Wave and Arp as saved: until the UI has brought an old block up to date (kChipChannelsKey) the host's values are places
    // in the old lists
    void applyChoices()
    {
        const int wave = std::clamp(static_cast<int>(fWaveValue), 0, kChipWaveCount - 1);
        const int arp = std::clamp(static_cast<int>(fArpValue), 0, kChipArpCount - 1);
        fWave = fChannels ? wave : fromOldList(fWaveValue / (kChipWaveCount - 1), kOldWaves);
        fArp = fChannels ? arp : fromOldList(fArpValue / (kChipArpCount - 1), kOldArps);
    }

    void updateEcho()
    {
        double ms = kEchoBeats * 60000.0 / std::max(20.0, fBpm);
        while (ms > kEchoMaxMs)
            ms *= 0.5;
        fEchoTime.setMs(ms);
    }

    bool fChannels = true; // the block has the controls and lists of 2026-12-25 (one configure() finds without isn't new)
    float fWaveValue = kChipWavePulse25, fArpValue = kChipArpOff;
    int fWave = kChipWavePulse25, fArp = kChipArpOff;
    int fDutyValue = 0, fSecondValue = 0, fEnvelopeValue = 0;
    float fSlideValue = 0.0f, fNoiseValue = 0.0f, fEchoValue = 0.0f;
    float fArpHz = 30.0f;
    bool fQuantize = false;
    float fVibrato = 0.3f;
    float fCrush = 0.3f;
    double fBpm = 120.0;

    Channel fFirst, fSecond;
    double fArpPhase = 0.0;
    int fArpStep = 0;
    double fFrameClock = 0.0, fSince = 1e9;
    int fFrames = 1 << 20;
    double fShift = 0.0, fRatio = 1.0;
    float fVolume = 0.0f, fRegister = 0.0f, fVolumeStep = 1.0f, fVolumeOff = 1.0f;
    Lfo fVibratoLfo, fSweepLfo;

    BandSteps fNoiseSteps;
    uint32_t fBits = 0x2a5bu;
    double fNoiseClock = 0.0;
    float fNoiseVolume = 0.0f;
    int fNoiseTail = 0;

    DelayLine fEchoLine;
    DelayTime fEchoTime;
    float fEchoNow = 0.0f, fEchoGlide = 1.0f;
    float fHeld[2] {}, fHold = 1.0f;
};

} // namespace

void chipMigrate(std::array<float, kParamsPerSlot>& params)
{
    params[kChipParamWave] = static_cast<float>(fromOldList(params[kChipParamWave], kOldWaves)) / (kChipWaveCount - 1);
    params[kChipParamArp] = static_cast<float>(fromOldList(params[kChipParamArp], kOldArps)) / (kChipArpCount - 1);
}

bool chipUses(int param, int wave, int arp)
{
    if (param == kChipParamDuty)
        return wave <= kChipWavePulse50;
    if (param == kChipParamArpRate)
        return arp != kChipArpOff;
    return true;
}

const BlockDescriptor kChipSynthBlockDescriptor = {
    "chipsynth",
    "Chip Synth",
    Category::Synth,
    kChipParamCount,
    {
        ParamSpec { "Wave", "", 0.0f, static_cast<float>(kChipWaveCount - 1), 1.0f, ParamScale::Choice, kWaveNames },
        ParamSpec { "Arp", "", 0.0f, static_cast<float>(kChipArpCount - 1), 0.0f, ParamScale::Choice, kArpNames },
        ParamSpec { "Arp Rate", "Hz", 5.0f, 60.0f, 30.0f, ParamScale::Log },
        ParamSpec { "Quantize", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Vibrato", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Crush", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
        ParamSpec { "Duty", "", 0.0f, static_cast<float>(kChipDutyCount - 1), 0.0f, ParamScale::Choice, kDutyNames },
        ParamSpec { "2nd Voice", "", 0.0f, static_cast<float>(kChipSecondCount - 1), 0.0f, ParamScale::Choice, kSecondNames },
        ParamSpec { "Envelope", "", 0.0f, static_cast<float>(kChipEnvelopeCount - 1), 0.0f, ParamScale::Choice, kEnvelopeNames },
        ParamSpec { "Slide", "st", -24.0f, 24.0f, 0.0f, ParamScale::Stepped },
        ParamSpec { "Noise", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Echo", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new Voiced<ChipSynthBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "8-bit chiptune game console arcade",
};

} // namespace lunarrig
