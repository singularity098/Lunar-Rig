// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/DelayFxBlocks.hpp"

#include "engine/blocks/DelayBlock.hpp"
#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/PitchShifter.hpp"
#include "engine/dsp/SincReader.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lunarrig {

namespace {

constexpr double kReverseFadeMs = 30.0;   // from one slice to the next, a tenth of a short one
constexpr double kReverseFadeShare = 0.1;
constexpr double kReverseBlockMs = 2.5;   // the level is watched in blocks of this
constexpr float kReverseStartLevel = 0.004f; // -48 dBFS: a note after silence starts a slice...
constexpr float kReverseStartJump = 10.0f;   // ... if it's this much louder than what the slice has so far
constexpr double kReverseFoundMs = 1.5;      // about how long ago that note started, once it's found
constexpr double kReverseEarlyMs = 30.0;     // notes this much ahead of a slice's place are still in it, whole

// The input is cut into slices of Time, one after another, and each plays backwards while the next is recorded, with a
// short crossfade between them: every note comes back once, at full level, its attack last. (Until 2026-12-25 two
// slices half a Time apart sounded together, each faded in and out all along: every note came back twice, and how loud
// depended on where it fell.)
//
// When a note's attack comes back depends on where in its slice it was played, so the slices start where they're
// expected: on the beat with Sync while the host plays (a note on the beat comes back on the beat), otherwise with the
// first note after a silence. They're recorded from a little before that, since hands are often early, and played as much
// later, so the times don't change.
class ReverseDelayBlock : public Block {
public:
    ReverseDelayBlock()
    {
        fFeedback.snap(0.3f);
        fMix.snap(0.5f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fLongest = static_cast<int>(1.002 * kRevDelayMaxMs / 1000.0 * sampleRate);
        const int fade = static_cast<int>(kReverseFadeMs / 1000.0 * sampleRate);
        for (int ch = 0; ch < 2; ++ch)
        {
            // a slice plays back twice as far as it's long
            fLines[ch].prepare(static_cast<size_t>(2 * (fLongest + fade) + 2.0 * kReverseEarlyMs / 1000.0 * sampleRate) + 16);
            fEchoes[ch].prepare(static_cast<size_t>(fLongest + 16));
            fTone[ch].prepare(sampleRate, 20.0);
        }
        fTime.prepare(sampleRate);
        fFeedback.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fBlock = std::max(1, static_cast<int>(kReverseBlockMs / 1000.0 * sampleRate));
        updateTime();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kRevDelayParamTime:
            fTimeMs = value;
            updateTime();
            break;
        case kRevDelayParamSync:
            fSync = value >= 0.5f;
            updateTime();
            break;
        case kRevDelayParamFeedback: fFeedback.setTarget(value / 100.0f); break;
        case kRevDelayParamMix:      fMix.setTarget(value / 100.0f); break;
        case kRevDelayParamTone:
            for (RepeatTone& tone : fTone)
                tone.setTone(value);
            break;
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

    void setSongPosition(double beats) override
    {
        fSongBeats = beats;
        fSongPlays = true;
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fTime.snap();
            fFeedback.snap(fFeedback.target());
            fMix.snap(fMix.target());
            for (RepeatTone& tone : fTone)
                tone.snap();
            fToGo = fSliceSamples;
        }
        const bool onTheBeat = fSync && fSongPlays;
        fSongPlays = false;
        if (onTheBeat)
            followSong();

        for (uint32_t i = 0; i < frames; ++i)
        {
            float level = 0.0f;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                fLines[ch].write(io[ch][i]);
                level = std::max(level, std::fabs(io[ch][i]));
            }
            ++fRecorded;
            if (listen(level) && !onTheBeat)
                startHere();
            if (fWaits > 0 && --fWaits == 0)
                play();
            if (--fToGo <= 0.0)
                turn();

            fTime.advance();
            const float feedback = fFeedback.next();
            const float mix = fMix.next();
            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix);
            float gains[2];
            size_t backs[2];
            for (int k = 0; k < 2; ++k)
            {
                backs[k] = static_cast<size_t>(fSlices[k].from + 2 * std::max(0, fSlices[k].age));
                gains[k] = fSlices[k].next();
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float backwards = 0.0f;
                for (int k = 0; k < 2; ++k)
                    if (gains[k] > 0.0f)
                        backwards += fLines[ch].read(backs[k]) * gains[k];
                // Feedback repeats the reversed sound (fed back into what's reversed, every other repeat came out
                // forwards)
                const float again = fTime.read([&](double at) { return fEchoes[ch].readFractional(at); });
                const float wet = fTone[ch].process(backwards + again);
                fEchoes[ch].write(limitFeedback(wet * feedback));
                io[ch][i] = io[ch][i] * dryGain + wet * wetGain;
            }
        }
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fEchoes[ch].reset();
            fTone[ch].reset();
        }
        fSlices[0] = fSlices[1] = Slice {};
        fNewest = 0;
        fWaits = 0;
        fRecorded = 0;
        fToGo = fSliceSamples;
        fPeaks.fill(0.0f);
        fBlockPeak = fBefore = 0.0f;
        fBlockAt = 0;
        fSnap = true;
    }

private:
    // One slice playing backwards
    struct Slice {
        int age = -1; // samples played; -1: not playing
        int length = 0, fade = 1;
        int ending = 0; // samples into its fade-out
        int from = 1;   // how far back its last sample was when it started

        // its gain at the next sample
        float next()
        {
            if (age < 0)
                return 0.0f;
            float gain = 1.0f;
            if (age < fade)
                gain = std::sin(angle(age));
            if (age >= length || ending > 0)
            {
                gain *= std::cos(angle(ending));
                if (++ending >= fade)
                {
                    age = -1;
                    return gain;
                }
            }
            ++age;
            return gain;
        }

        // 0 to a quarter turn over the fade, slow at both ends (a straight line's corners were heard as ticks)
        float angle(int at) const
        {
            const float t = (static_cast<float>(at) + 0.5f) / static_cast<float>(fade);
            return 0.5f * static_cast<float>(M_PI) * t * t * (3.0f - 2.0f * t);
        }
    };

    // The slice being recorded is complete: it plays once the wait for early notes is over
    void turn()
    {
        fToGo += fSliceSamples;
        if (fRecorded < fBlock * 4)
            return; // (the song jumped: the next one takes it along)
        if (fWaits > 0)
            play();
        fLength = std::min(fRecorded, fLongest);
        fWait = 2 * early() + 2;
        fWaits = fWait;
        fRecorded = 0;
        fBefore = 0.0f;
    }

    // It starts playing, the one before it fades out
    void play()
    {
        if (fSlices[fNewest].age >= 0)
            fSlices[fNewest].ending = std::max(1, fSlices[fNewest].ending);
        fNewest = 1 - fNewest;
        const int fade = static_cast<int>(std::min(kReverseFadeMs / 1000.0 * fSampleRate, kReverseFadeShare * fLength));
        fSlices[fNewest] = Slice { 0, fLength, std::max(1, fade), 0, 1 + fWait - fWaits };
        fWaits = 0;
    }

    // how much before its place a slice starts
    int early() const { return static_cast<int>(std::min(kReverseEarlyMs / 1000.0 * fSampleRate, 0.1 * fSliceSamples)); }

    // The level, in blocks. true: a note starts, and the slice being recorded was silent so far
    bool listen(float level)
    {
        fBlockPeak = std::max(fBlockPeak, level);
        if (++fBlockAt < fBlock)
            return false;
        fBlockAt = 0;
        // (the last blocks are the note itself, on its way up)
        fBefore = std::max(fBefore, fPeaks[2]);
        fPeaks = { fBlockPeak, fPeaks[0], fPeaks[1] };
        fBlockPeak = 0.0f;
        const float now = std::max(fPeaks[0], fPeaks[1]);
        return fRecorded > 8 * fBlock && now > kReverseStartLevel && now > kReverseStartJump * fBefore;
    }

    void startHere()
    {
        fRecorded = early() + static_cast<int>(kReverseFoundMs / 1000.0 * fSampleRate);
        fToGo = fSliceSamples - fRecorded;
        fBefore = 1.0f;
    }

    // Slices on the song's beat: their places are whole numbers of them from the song's start
    void followSong()
    {
        const double slices = (fSongBeats * 60.0 / std::max(fBpm, 1.0) * fSampleRate + early()) / fSliceSamples;
        const double toGo = (1.0 - (slices - std::floor(slices))) * fSliceSamples;
        double off = toGo - fToGo;
        off -= std::round(off / fSliceSamples) * fSliceSamples;
        if (std::fabs(off) > 0.002 * fSampleRate)
            fToGo = toGo;
    }

    void updateTime()
    {
        const double ms = echoMs(kReverseDelayBlockDescriptor.params[kRevDelayParamTime], fTimeMs, fSync, fBpm, kRevDelayMaxMs);
        fSliceSamples = ms / 1000.0 * fSampleRate;
        fToGo = std::min(fToGo, fSliceSamples);
        fTime.setMs(ms);
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 500.0f;
    bool fSync = false;
    double fSongBeats = 0.0;
    bool fSongPlays = false;
    double fSliceSamples = 24000.0;
    double fToGo = 24000.0; // until the slice being recorded is complete
    int fRecorded = 0;      // of it, so far
    int fLongest = 96000;
    Slice fSlices[2];
    int fNewest = 0;
    int fLength = 0, fWait = 0, fWaits = 0; // the next one to play: its length, its wait, and what's left of that
    int fBlock = 120, fBlockAt = 0;
    float fBlockPeak = 0.0f, fBefore = 0.0f;
    std::array<float, 3> fPeaks {};
    DelayLine fLines[2], fEchoes[2];
    DelayTime fTime;
    RepeatTone fTone[2];
    Smoother fFeedback, fMix;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr uint32_t kPitchDelayChunk = 32;

// The shifting is the CapoShifter's (one tap, spliced where the waveform matches). Until 2026-12-25 it was two taps
// always sounding together (dsp/PitchShifter.hpp): their beating moved the tone itself, an octave up came out as tones
// 12 Hz either side of it, wavering by 6 to 16 dB. And each repeat came 10 to 25 ms later than the last asked for: the
// echo is read sooner now by what the shifter takes, so they're in time.
class PitchDelayBlock : public Block {
public:
    PitchDelayBlock()
    {
        fFeedback.snap(0.5f);
        fMix.snap(0.4f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].prepare(static_cast<size_t>(std::ceil(kDelayMaxSeconds * 1.002 * sampleRate)) + 8);
            fTone[ch].prepare(sampleRate, 30.0);
        }
        fShifter.prepare(sampleRate);
        fShifter.setRatio(fRatio);
        fTime.prepare(sampleRate);
        fFeedback.prepare(sampleRate);
        fMix.prepare(sampleRate);
        updateTime();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kPitchDelayParamTime:     fTimeMs = value; break;
        case kPitchDelayParamSync:     fSync = value >= 0.5f; break;
        case kPitchDelayParamFeedback: fFeedback.setTarget(value / 100.0f); return;
        case kPitchDelayParamMix:      fMix.setTarget(value / 100.0f); return;
        case kPitchDelayParamShift:    fShift = std::round(value); break;
        case kPitchDelayParamFine:     fFine = value; break;
        case kPitchDelayParamTone:
            for (RepeatTone& tone : fTone)
                tone.setTone(value);
            return;
        }
        fRatio = semitonesToRatio(fShift + fFine / 100.0);
        fShifter.setRatio(fRatio);
        updateTime();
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
            fTime.snap();
            fFeedback.snap(fFeedback.target());
            fMix.snap(fMix.target());
            for (RepeatTone& tone : fTone)
                tone.snap();
        }
        numChannels = std::min<uint32_t>(numChannels, 2);
        for (uint32_t from = 0; from < frames; from += kPitchDelayChunk)
        {
            const uint32_t count = std::min(kPitchDelayChunk, frames - from);
            // the repeat, shifted; it goes round again, so each pass is shifted once more
            float repeat[2][kPitchDelayChunk];
            for (uint32_t i = 0; i < count; ++i)
            {
                fTime.advance();
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                    repeat[ch][i] = fTime.read([&](double at) { return fLines[ch].readFractional(std::max(1.0, at - i)); });
            }
            float* channels[2] = { repeat[0], repeat[1] };
            fShifter.process(channels, numChannels, count);
            for (uint32_t i = 0; i < count; ++i)
            {
                const float feedback = fFeedback.next();
                const float mix = fMix.next();
                const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix);
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                {
                    float& x = io[ch][from + i];
                    const float wet = fTone[ch].process(repeat[ch][i]);
                    fLines[ch].write(x + limitFeedback(wet * feedback));
                    x = x * dryGain + wet * wetGain;
                }
            }
        }
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fTone[ch].reset();
        }
        fShifter.reset();
        fSnap = true;
    }

private:
    void updateTime()
    {
        const double ms = echoMs(kPitchDelayBlockDescriptor.params[kPitchDelayParamTime], fTimeMs, fSync, fBpm, kDelayMaxSeconds * 1000.0);
        const double taken = fRatio == 1.0 ? 0.0 : fShifter.attackDelay() / fSampleRate * 1000.0;
        fTime.setMs(std::max(2.0, ms - taken));
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 400.0f;
    bool fSync = false;
    float fShift = 12.0f;
    float fFine = 0.0f;
    double fRatio = 2.0;
    DelayLine fLines[2];
    CapoShifter fShifter;
    DelayTime fTime;
    RepeatTone fTone[2];
    Smoother fFeedback, fMix;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr double kRepeatEdgeMs = 2.0;    // a gated repeat fades in and out over this, so it doesn't click
constexpr double kRepeatSeamMs = 6.0;    // the crossfade from a repeat's end to the next one's start
constexpr double kRepeatBlendMs = 3.0;   // the crossfade between your playing and the repeats
constexpr double kRepeatMaxPitch = 36.0; // semitones, however many repeats

// What you play is always recorded, also while repeating. A press marks the moment; the last Slice before it repeats,
// read from the recording at first and from a copy of it once that's made (a little every sample), before new sound can
// come round to it. Repeats run into each other: the end of one fades into what was played just before the slice, which
// leads into its start (each used to fade out and in, a 9 dB hole in a held note at every repeat).
class BeatRepeatBlock : public Block {
public:
    BeatRepeatBlock() { fMix.snap(1.0f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fLongest = 1.002 * kRepeatMaxMs / 1000.0 * sampleRate;
        const int seam = static_cast<int>(std::ceil(kRepeatSeamMs / 1000.0 * sampleRate)) + SincReader::kTaps;
        fAfter = seam;
        fBefore = static_cast<int>(std::ceil(fLongest)) + seam;
        size_t size = 1;
        while (size < 2 * static_cast<size_t>(fBefore + fAfter))
            size <<= 1;
        fMask = static_cast<int64_t>(size) - 1;
        for (int ch = 0; ch < 2; ++ch)
        {
            fTape[ch].assign(size, 0.0f);
            fTaken[ch].assign(static_cast<size_t>(fBefore + fAfter), 0.0f);
        }
        fReader.prepare();
        fMix.prepare(sampleRate);
        fBlend.prepare(sampleRate, kRepeatBlendMs / 1000.0);
        updateSlice();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kRepeatParamRepeat: {
            const bool held = value >= 0.5f;
            if (held && !fHeld && fLatch)
                fLatched = !fLatched;
            fHeld = held;
            break;
        }
        case kRepeatParamLatch:
            if (fLatch && value < 0.5f)
                fLatched = false;
            fLatch = value >= 0.5f;
            break;
        case kRepeatParamSlice:
            fSliceMs = value;
            updateSlice();
            break;
        case kRepeatParamSync:
            fSync = value >= 0.5f;
            updateSlice();
            break;
        case kRepeatParamGate:    fGate = value / 100.0f; break;
        case kRepeatParamDecay:   fDecay = value / 100.0f; break;
        case kRepeatParamPitch:   fPitch = std::round(value); break;
        case kRepeatParamReverse: fReverse = value >= 0.5f; break;
        case kRepeatParamMix:     fMix.setTarget(value / 100.0f); break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateSlice();
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
        }
        const bool wanted = fLatch ? fLatched : fHeld;
        if (wanted && !fRepeating)
            start();
        else if (!wanted)
            fRepeating = false;
        fBlend.setTarget(fRepeating ? 1.0f : 0.0f);

        const double edge = kRepeatEdgeMs / 1000.0 * fSampleRate;
        for (uint32_t i = 0; i < frames; ++i)
        {
            for (uint32_t ch = 0; ch < 2; ++ch)
                fTape[ch][static_cast<size_t>(fNow & fMask)] = io[std::min(ch, numChannels - 1)][i];
            ++fNow;
            const float blend = fBlend.next();
            const float mix = fMix.next();
            if (!fRepeating && blend < 1e-4f)
                continue;
            copyOn();

            const double seam = std::min(kRepeatSeamMs / 1000.0 * fSampleRate, 0.25 * fLength);
            const bool gated = fGate < 0.999f || fDecay >= 0.999f;
            float now = fLevel, next = 0.0f; // the repeat's gain, and the next one's, fading in under its end
            if (gated)
            {
                const double sounding = fGate * fLength, side = std::min(edge, 0.25 * sounding);
                const double in = fCount > 0 ? fPos / side : 1.0;
                now *= static_cast<float>(std::clamp(std::min(in, (sounding - fPos) / side), 0.0, 1.0));
            }
            else if (fPos > fLength - seam)
            {
                if (!fSeam)
                    fNextLength = fSliceSamples; // turning Slice while it repeats takes the next repeat
                fSeam = true;
                const auto t = static_cast<float>(0.5 * M_PI * (fPos - (fLength - seam)) / seam);
                now *= std::cos(t);
                next = fLevel * (1.0f - fDecay) * std::sin(t);
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float repeat = now > 0.0f ? sound(ch, fPos, fLength) * now : 0.0f;
                if (next > 0.0f)
                    repeat += sound(ch, fPos - fLength, fNextLength) * next;
                io[ch][i] = io[ch][i] * (1.0f - blend * mix) + repeat * blend * mix;
            }

            fPos += fSpeed;
            if (fPos >= fLength)
            {
                fPos -= fLength;
                fLength = fSeam ? fNextLength : fSliceSamples;
                fPos = std::min(fPos, 0.5 * fLength);
                fSeam = false;
                ++fCount;
                fLevel *= 1.0f - fDecay;
                fSpeed = semitonesToRatio(std::clamp(fPitch * fCount, -kRepeatMaxPitch, kRepeatMaxPitch));
                fReader.setRatio(fSpeed);
            }
        }
    }

    uint32_t latched() const override { return fLatched ? 1u << kRepeatParamRepeat : 0u; }

    void setLatched(uint32_t bits) override { fLatched = (bits >> kRepeatParamRepeat) & 1u; }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill(fTape[ch].begin(), fTape[ch].end(), 0.0f);
            std::fill(fTaken[ch].begin(), fTaken[ch].end(), 0.0f);
        }
        fNow = fEnd = 0;
        fToCopy = 0;
        fRepeating = false;
        fBlend.snap(0.0f);
        fSnap = true;
    }

private:
    void start()
    {
        fEnd = fNow;
        fToCopy = fBefore + fAfter;
        fLength = fNextLength = fSliceSamples;
        fPos = 0.0;
        fCount = 0;
        fLevel = 1.0f;
        fSpeed = 1.0;
        fReader.setRatio(1.0);
        fSeam = false;
        fRepeating = true;
    }

    // Copies what the repeats need, newest first, once the last of it is recorded
    void copyOn()
    {
        if (fToCopy == 0 || fNow < fEnd + fAfter)
            return;
        for (int n = 0; n < 8 && fToCopy > 0; ++n)
        {
            --fToCopy;
            for (int ch = 0; ch < 2; ++ch)
                fTaken[ch][static_cast<size_t>(fToCopy)] = fTape[ch][static_cast<size_t>((fEnd - fBefore + fToCopy) & fMask)];
        }
    }

    // The sound `pos` samples into a repeat of the last `length` samples before the press (a little before its start
    // and past its end too)
    float sound(uint32_t ch, double pos, double length) const
    {
        const double at = fReverse ? -1.0 - pos : pos - length; // from the press
        const double whole = std::floor(at);
        const int64_t first = static_cast<int64_t>(whole) - (SincReader::kHalf - 1);
        float around[SincReader::kTaps];
        for (int k = 0; k < SincReader::kTaps; ++k)
        {
            const int64_t from = first + k;
            if (fToCopy > 0)
                around[k] = fEnd + from < fNow ? fTape[ch][static_cast<size_t>((fEnd + from) & fMask)] : 0.0f;
            else
                around[k] = from >= -fBefore && from < fAfter ? fTaken[ch][static_cast<size_t>(from + fBefore)] : 0.0f;
        }
        return fReader.read(around, static_cast<float>(at - whole));
    }

    void updateSlice()
    {
        const double ms = echoMs(kBeatRepeatBlockDescriptor.params[kRepeatParamSlice], fSliceMs, fSync, fBpm, kRepeatMaxMs);
        fSliceSamples = std::clamp(ms / 1000.0 * fSampleRate, 16.0, fLongest);
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    bool fHeld = false, fLatch = false, fLatched = false;
    float fSliceMs = 125.0f;
    bool fSync = false;
    float fGate = 1.0f;
    float fDecay = 0.0f;
    double fPitch = 0.0;
    bool fReverse = false;
    double fSliceSamples = 6000.0, fLongest = 96000.0;

    std::vector<float> fTape[2];  // the last few seconds played
    int64_t fMask = 0;
    int64_t fNow = 0;             // samples recorded
    int64_t fEnd = 0;             // ... when Repeat was pressed
    std::vector<float> fTaken[2]; // the copy: fBefore samples before that and fAfter after
    int fBefore = 0, fAfter = 0;
    int fToCopy = 0;              // of it, still to be copied
    SincReader fReader;
    bool fRepeating = false, fSeam = false;
    double fLength = 6000.0, fNextLength = 6000.0; // this repeat's and the next one's
    double fPos = 0.0;
    int fCount = 0;
    float fLevel = 1.0f;
    double fSpeed = 1.0;
    Smoother fMix, fBlend;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kReverseDelayBlockDescriptor = {
    "reversedelay",
    "Reverse Delay",
    Category::Delay,
    kRevDelayParamCount,
    {
        ParamSpec { "Time", "ms", 100.0f, static_cast<float>(kRevDelayMaxMs), 500.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 20000.0f, 8000.0f, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new ReverseDelayBlock()); },
    kRevDelayParamSync,
    kRevDelayParamTime,
    false,
};

const BlockDescriptor kPitchDelayBlockDescriptor = {
    "pitchdelay",
    "Pitch Delay",
    Category::Delay,
    kPitchDelayParamCount,
    {
        ParamSpec { "Time", "ms", 20.0f, 2000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Shift", "st", -12.0f, 12.0f, 12.0f, ParamScale::Linear },
        ParamSpec { "Fine", "ct", -50.0f, 50.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 20000.0f, 6000.0f, ParamScale::Log },
    },
    [] { return std::unique_ptr<Block>(new PitchDelayBlock()); },
    kPitchDelayParamSync,
    kPitchDelayParamTime,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    false,
    false,
};

const BlockDescriptor kBeatRepeatBlockDescriptor = {
    "beatrepeat",
    "Beat Repeat",
    Category::Delay,
    kRepeatParamCount,
    {
        ParamSpec { "Repeat", "", 0.0f, 1.0f, 0.0f, ParamScale::Momentary },
        ParamSpec { "Latch", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Slice", "ms", 10.0f, static_cast<float>(kRepeatMaxMs), 125.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Gate", "%", 10.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Decay", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Pitch", "st", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Reverse", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BeatRepeatBlock()); },
    kRepeatParamSync,
    kRepeatParamSlice,
    false,
};

} // namespace lunarrig
