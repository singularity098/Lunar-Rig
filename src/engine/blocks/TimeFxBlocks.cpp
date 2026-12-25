// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/TimeFxBlocks.hpp"

#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/EchoParts.hpp"
#include "engine/dsp/PitchShifter.hpp"
#include "engine/dsp/SincReader.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr double kTapeBufferSeconds = 5.0;
constexpr float kTapeFadeSpeed = 0.04f; // below this speed the sound fades out (a stopped reel is silent)
constexpr double kTapeEdgeMs = 5.0;      // the crossfade back to the live signal
constexpr double kTapeJumpMs = 15.0;     // ... and to where the reel starts from
constexpr double kTapeRumbleHz = 20.0;   // slowed down, a low note becomes a thump: nothing below this is heard
constexpr double kTapeSincFrom = SincReader::kHalf + 1.0; // the delay from which it's read with the better reader

class TapeStopBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>(kTapeBufferSeconds * sampleRate));
        fEdgeStep = static_cast<float>(1000.0 / (kTapeEdgeMs * sampleRate));
        fJumpStep = static_cast<float>(1000.0 / (kTapeJumpMs * sampleRate));
        fReader.prepare();
        for (OnePole& rumble : fRumble)
            rumble.setLowPass(sampleRate, kTapeRumbleHz);
        reset();
    }

    void setParam(int index, float value) override
    {
        const bool on = value >= 0.5f;
        switch (index)
        {
        case kTapeStopParamStop:
            if (on && !fHeld && fLatch)
                fLatched = !fLatched;
            fHeld = on;
            break;
        case kTapeStopParamLatch:
            if (fLatch && !on)
                fLatched = false;
            fLatch = on;
            break;
        case kTapeStopParamStopTime:  fStopMs = value; break;
        case kTapeStopParamStartTime: fStartMs = value; break;
        case kTapeStopParamCurve:     fCurve = value / 100.0f; break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        const bool stop = fLatch ? fLatched : fHeld;
        if (stop && (fState == State::Running || fState == State::Starting))
            beginStop();
        else if (!stop && (fState == State::Stopping || fState == State::Stopped))
            beginStart();

        const double power = 1.0 + 2.0 * fCurve;
        for (uint32_t i = 0; i < frames; ++i)
        {
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                fLines[ch].write(io[ch][i]);

            // the reel's speed: down to a halt, or back up from where it is
            switch (fState)
            {
            case State::Stopping:
                fElapsed += fStopStep;
                fSpeed = fElapsed >= 1.0 ? 0.0 : fFrom * std::pow(1.0 - fElapsed, power);
                if (fElapsed >= 1.0)
                    fState = State::Stopped;
                break;
            case State::Starting:
                fElapsed += fStartStep;
                fSpeed = fElapsed >= 1.0 ? 1.0 : 1.0 - (1.0 - fFrom) * std::pow(1.0 - fElapsed, power);
                if (fElapsed >= 1.0)
                    fState = State::Landing;
                break;
            default:
                break;
            }
            const double deepest = static_cast<double>(fLines[0].capacity()) - 4.0;
            fDelay = std::clamp(fDelay + 1.0 - fSpeed, 1.0, deepest);
            fOldDelay = std::clamp(fOldDelay + 1.0 - fOldSpeed, 1.0, deepest);
            fJump = std::min(1.0f, fJump + fJumpStep);

            // the live signal returns over a few ms once the reel is back at full speed
            if (fState == State::Landing)
            {
                fLive = std::min(1.0f, fLive + fEdgeStep);
                if (fLive >= 1.0f)
                {
                    fState = State::Running;
                    fSpeed = 1.0;
                }
            }
            else if (fState != State::Running)
            {
                fLive = std::max(0.0f, fLive - fEdgeStep);
            }
            if (fLive >= 1.0f)
                continue;
            float gain = gainAt(fSpeed), oldGain = 0.0f;
            if (fJump < 1.0f)
            {
                oldGain = gainAt(fOldSpeed) * std::cos(0.5f * static_cast<float>(M_PI) * fJump);
                gain *= std::sin(0.5f * static_cast<float>(M_PI) * fJump);
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float played = gain > 0.0f ? sound(ch, fDelay) * gain : 0.0f;
                if (oldGain > 0.0f)
                    played += sound(ch, fOldDelay) * oldGain;
                played = fRumble[ch].highPass(played);
                io[ch][i] = io[ch][i] * fLive + played * (1.0f - fLive);
            }
        }
    }

    uint32_t latched() const override { return fLatched ? 1u << kTapeStopParamStop : 0u; }

    void setLatched(uint32_t bits) override { fLatched = (bits >> kTapeStopParamStop) & 1u; }

    void reset() override
    {
        for (DelayLine& line : fLines)
            line.reset();
        fState = State::Running;
        fSpeed = fOldSpeed = 1.0;
        fDelay = fOldDelay = 1.0;
        fLive = fJump = 1.0f;
        for (OnePole& rumble : fRumble)
            rumble.reset();
    }

private:
    enum class State { Running, Stopping, Stopped, Starting, Landing };

    static float gainAt(double speed) { return static_cast<float>(std::min(1.0, speed / kTapeFadeSpeed)); }

    float sound(uint32_t ch, double delay) const
    {
        return delay >= kTapeSincFrom ? fLines[ch].readWith(fReader, delay) : fLines[ch].readFractional(delay);
    }

    void beginStop()
    {
        if (fState == State::Running)
        {
            fDelay = 1.0;
            for (OnePole& rumble : fRumble)
                rumble.reset();
        }
        fState = State::Stopping;
        fFrom = fSpeed;
        fElapsed = 0.0;
        fStopStep = 1.0 / (std::max(10.0f, fStopMs) / 1000.0 * fSampleRate);
    }

    void beginStart()
    {
        const double power = 1.0 + 2.0 * fCurve;
        fFrom = fSpeed;
        fElapsed = 0.0;
        if (fStartMs < 1.0f)
        {
            // straight back to the live signal
            fState = State::Landing;
            return;
        }
        // the reel jumps to where it has to start from; what it was playing, at the speed it had, fades out under it
        fOldDelay = fDelay;
        fOldSpeed = fSpeed;
        fJump = 0.0f;
        const double samples = fStartMs / 1000.0 * fSampleRate;
        fStartStep = 1.0 / samples;
        // the rising speed (quick at first, then settling, as a motor's does) averages (1 - from) / (power + 1) short of
        // full: start that far behind the live signal and the reel catches it up exactly as it reaches full speed
        fDelay = std::clamp(1.0 + samples * (1.0 - fFrom) / (power + 1.0), 1.0, static_cast<double>(fLines[0].capacity()) - 4.0);
        fState = State::Starting;
    }

    double fSampleRate = 48000.0;
    bool fHeld = false, fLatch = false, fLatched = false;
    float fStopMs = 800.0f, fStartMs = 300.0f, fCurve = 0.5f;
    DelayLine fLines[2];
    State fState = State::Running;
    double fSpeed = 1.0, fFrom = 1.0, fElapsed = 0.0, fStopStep = 0.0, fStartStep = 0.0;
    double fDelay = 1.0;
    double fOldDelay = 1.0, fOldSpeed = 1.0; // what it played before a jump
    float fJump = 1.0f, fJumpStep = 0.001f;
    float fLive = 1.0f, fEdgeStep = 0.004f;
    SincReader fReader;
    OnePole fRumble[2];
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kBounceDirectionNames[] = { "Fall", "Rise" };
constexpr const char* kBounceCountNames[] = { "4", "6", "8", "12", "16", "24" };
constexpr int kBounceCounts[] = { 4, 6, 8, 12, 16, 24 };
constexpr int kMaxBounces = 24;
constexpr double kBounceMaxSeconds = 10.0; // the last bounce comes this late at most

class BounceDelayBlock : public Block {
public:
    BounceDelayBlock() { fMix.snap(0.4f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        fLine.prepare(static_cast<size_t>(kBounceMaxSeconds * sampleRate) + 8);
        for (Tap& tap : fTaps)
        {
            tap.time.prepare(sampleRate);
            tap.left.prepare(sampleRate);
            tap.right.prepare(sampleRate);
        }
        fUpdate = true;
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kBounceParamTime:      fTimeMs = value; break;
        case kBounceParamSync:      fSync = value >= 0.5f; break;
        case kBounceParamGravity:   fGravity = value / 100.0f; break;
        case kBounceParamDirection: fRise = value >= 0.5f; break;
        case kBounceParamBounces:   fBounces = kBounceCounts[std::clamp(static_cast<int>(value), 0, 5)]; break;
        case kBounceParamBounce:    fBounce = value / 100.0f; break;
        case kBounceParamTone:      fToneHz = value; break;
        case kBounceParamSpread:    fSpread = value / 100.0f; break;
        case kBounceParamMix:       fMix.setTarget(value / 100.0f); return;
        }
        fUpdate = true;
    }

    void setTempo(double bpm) override
    {
        if (fSync && bpm != fBpm)
            fUpdate = true;
        fBpm = bpm;
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fUpdate)
            updateTaps();
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            for (Tap& tap : fTaps)
            {
                tap.time.snap();
                tap.left.snap(tap.left.target());
                tap.right.snap(tap.right.target());
            }
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float mono = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
            float out[2] = { 0.0f, 0.0f };
            for (Tap& tap : fTaps)
            {
                tap.time.advance();
                const float left = tap.left.next(), right = tap.right.next();
                if (left + right < 1e-6f)
                    continue;
                const float y = tap.tone.lowPass(tap.time.read([&](double at) { return fLine.readFractional(at); }));
                out[0] += y * left;
                out[1] += y * right;
            }
            fLine.write(mono);
            const float mix = fMix.next();
            const float dry = dryGainForMix(mix), wet = wetGainForMix(mix);
            if (numChannels == 1)
            {
                io[0][i] = io[0][i] * dry + 0.5f * (out[0] + out[1]) * wet;
            }
            else
            {
                io[0][i] = io[0][i] * dry + out[0] * wet;
                io[1][i] = io[1][i] * dry + out[1] * wet;
            }
        }
    }

    void reset() override
    {
        fLine.reset();
        for (Tap& tap : fTaps)
            tap.tone.reset();
        fSnap = true;
    }

private:
    struct Tap {
        DelayTime time;
        Smoother left, right;
        OnePole tone;
    };

    void updateTaps()
    {
        fUpdate = false;
        const double time = std::max(10.0, echoMs(kBounceDelayBlockDescriptor.params[kBounceParamTime], fTimeMs, fSync, fBpm,
                                                  kBounceMaxSeconds * 1000.0));
        // each gap is this much of the last: a light ball (0%) bounces on, a heavy one (100%) settles fast
        const double ratio = 0.93 - 0.45 * fGravity;
        // the bounces that fit; what doesn't is left off at the quiet end, so Rise still builds up to its last
        int fits = 0;
        for (double end = 0.0; fits < fBounces; ++fits)
            if ((end += time * std::pow(ratio, fits)) > kBounceMaxSeconds * 1000.0)
                break;
        double at = 0.0;
        for (int k = 0; k < kMaxBounces; ++k)
        {
            Tap& tap = fTaps[k];
            if (k >= fits)
            {
                tap.left.setTarget(0.0f);
                tap.right.setTarget(0.0f);
                continue;
            }
            // Fall: the first gap is Time, then each shorter, loud first and quieter each bounce; Rise: the same in
            // reverse, building up to the last
            const int n = fRise ? fits - 1 - k : k;
            at += time * std::pow(ratio, n);
            tap.time.setMs(at);
            const float gain = std::pow(fBounce, static_cast<float>(n));
            const float pan = (k % 2 == 0 ? -1.0f : 1.0f) * fSpread;
            tap.left.setTarget(gain * std::sqrt(0.5f * (1.0f - pan)));
            tap.right.setTarget(gain * std::sqrt(0.5f * (1.0f + pan)));
            // each bounce a little darker than the last
            tap.tone.setLowPass(fSampleRate, std::min(fToneHz / std::sqrt(1.0 + 0.35 * n), 0.45 * fSampleRate));
        }
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 400.0f;
    bool fSync = false;
    float fGravity = 0.5f;
    bool fRise = false;
    int fBounces = 12;
    float fBounce = 0.85f, fToneHz = 8000.0f, fSpread = 0.5f;
    bool fUpdate = true, fSnap = true;
    Smoother fMix;
    DelayLine fLine;
    std::array<Tap, kMaxBounces> fTaps;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kPatternPitchNames[] = { "Off", "Oct Up", "Oct Down", "Fifth", "Up + Down" };
constexpr float kPatternDefaults[kPatternTaps] = { 0.0f, 0.0f, 70.0f, 0.0f, 0.0f, 50.0f, 0.0f, 35.0f };
constexpr double kPatternMaxStepMs = 1000.0;
constexpr int kPatternShifts = 2;          // intervals sounding at once (Up + Down)
constexpr uint32_t kPatternChunk = 32;
constexpr double kPatternAheadMs = 10.0;  // how much sooner the shifted recordings are read
constexpr double kPatternChangeMs = 7.5;  // a change of interval fades out and in, over this each

// What you play is recorded as it is and, with Pitch, shifted on its way into a recording of its own (one per interval);
// the taps read whichever is theirs. The shifting is the CapoShifter's, one for each interval however many taps play it,
// and those taps read sooner by what it takes, so they stay on the grid. (Until 2026-12-25 the taps' sum was shifted, by
// two taps always sounding together: a held note wavered by 6 to 8 dB, and they came 11 to 15 ms late.)
class PatternDelayBlock : public Block {
public:
    PatternDelayBlock()
    {
        fMix.snap(0.4f);
        fFeedback.snap(0.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        fFeedback.prepare(sampleRate);
        const auto longest = static_cast<size_t>(1.002 * kPatternTaps * kPatternMaxStepMs / 1000.0 * sampleRate) + 16;
        fLine.prepare(longest);
        for (Shifted& shifted : fShifted)
        {
            shifted.line.prepare(longest);
            shifted.shifter.prepare(sampleRate);
            shifted.step = static_cast<float>(1000.0 / (kPatternChangeMs * sampleRate));
            shifted.ahead = static_cast<int>(kPatternAheadMs / 1000.0 * sampleRate);
            shifted.pad.prepare(static_cast<size_t>(shifted.ahead) + 8);
        }
        for (Tap& tap : fTaps)
        {
            for (Smoother* gain : { &tap.left, &tap.right, &tap.level, &tap.plain, &tap.shifted[0], &tap.shifted[1] })
                gain->prepare(sampleRate);
        }
        fStep.prepare(sampleRate, kPatternTaps);
        fUpdate = true;
        reset();
    }

    void setParam(int index, float value) override
    {
        if (index >= kPatternParamTap1 && index < kPatternParamTap1 + kPatternTaps)
        {
            fTaps[index - kPatternParamTap1].level.setTarget(value / 100.0f);
            return;
        }
        switch (index)
        {
        case kPatternParamTime:     fTimeMs = value; break;
        case kPatternParamSync:     fSync = value >= 0.5f; break;
        case kPatternParamFeedback: fFeedback.setTarget(std::min(0.9f, value / 100.0f)); return;
        case kPatternParamPitch:    fPitch = std::clamp(static_cast<int>(value), 0, 4); break;
        case kPatternParamSpread:   fSpread = value / 100.0f; break;
        case kPatternParamTone:     fToneHz = value; break;
        case kPatternParamMix:      fMix.setTarget(value / 100.0f); return;
        }
        fUpdate = true;
    }

    void setTempo(double bpm) override
    {
        if (fSync && bpm != fBpm)
            fUpdate = true;
        fBpm = bpm;
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fUpdate)
            update();
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fFeedback.snap(fFeedback.target());
            fStep.snap();
            for (Shifted& shifted : fShifted)
                shifted.start();
            for (Tap& tap : fTaps)
                for (Smoother* gain : { &tap.left, &tap.right, &tap.level, &tap.plain, &tap.shifted[0], &tap.shifted[1] })
                    gain->snap(gain->target());
        }
        for (uint32_t from = 0; from < frames; from += kPatternChunk)
        {
            const uint32_t count = std::min(kPatternChunk, frames - from);
            float recorded[kPatternChunk];
            for (uint32_t i = 0; i < count; ++i)
                recorded[i] = tick(io, numChannels, from + i, i);
            for (Shifted& shifted : fShifted)
                shifted.record(recorded, count);
        }
    }

    void reset() override
    {
        fLine.reset();
        for (Shifted& shifted : fShifted)
        {
            shifted.line.reset();
            shifted.pad.reset();
            shifted.shifter.reset();
        }
        fTone[0].reset();
        fTone[1].reset();
        fSnap = true;
    }

private:
    struct Tap {
        Smoother level, left, right;
        Smoother plain, shifted[kPatternShifts]; // how much of each recording it plays: all of one, but while Pitch changes
    };

    // The recording of one interval. Its notes come `ahead` later than they were played, whatever the shifter takes
    struct Shifted {
        int wanted = 0, interval = 0; // semitones; 0: nothing plays it
        float gain = 0.0f, step = 0.003f;
        CapoShifter shifter;
        DelayLine pad, line;
        int ahead = 480;

        // Before the first sound: with no fades
        void start()
        {
            interval = wanted;
            shifter.setRatio(semitonesToRatio(interval));
            gain = 1.0f;
        }

        void record(const float* from, uint32_t count)
        {
            if (interval != wanted && gain <= 0.0f)
            {
                gain = 0.0f;
                if (interval == 0)
                {
                    // it had stood still: it's heard once it has something to work with (three fades from now)
                    shifter.reset();
                    pad.reset();
                    gain = -3.0f;
                }
                interval = wanted;
                shifter.setRatio(semitonesToRatio(interval));
            }
            if (interval == 0)
            {
                gain = 0.0f;
                for (uint32_t i = 0; i < count; ++i)
                    line.write(0.0f);
                return;
            }
            const float move = interval == wanted ? step : -step;
            float chunk[kPatternChunk];
            std::copy(from, from + count, chunk);
            float* channels[1] = { chunk };
            shifter.process(channels, 1, count);
            const auto wait = static_cast<size_t>(std::max(1, ahead + 1 - static_cast<int>(std::lround(shifter.attackDelay()))));
            for (uint32_t i = 0; i < count; ++i)
            {
                pad.write(chunk[i]);
                gain = std::min(1.0f, move > 0.0f ? gain + move : std::max(0.0f, gain + move));
                line.write(pad.read(wait) * std::max(0.0f, gain));
            }
        }
    };

    // One sample, `i` into the chunk (the shifted recordings end where the chunk starts); returns what's recorded
    float tick(float* const* io, uint32_t numChannels, uint32_t frame, uint32_t i)
    {
        fStep.advance();
        const float mono = numChannels > 1 ? 0.5f * (io[0][frame] + io[1][frame]) : io[0][frame];
        float out[2] = { 0.0f, 0.0f };
        for (int k = 0; k < kPatternTaps; ++k)
        {
            Tap& tap = fTaps[k];
            const float level = tap.level.next();
            const float left = tap.left.next() * level, right = tap.right.next() * level;
            const float plain = tap.plain.next();
            const float shifted[kPatternShifts] = { tap.shifted[0].next(), tap.shifted[1].next() };
            if (level < 1e-5f)
                continue;
            float y = 0.0f;
            if (plain > 1e-5f)
                y += plain * fStep.read([&](double step) { return fLine.readFractional(step * (k + 1)); });
            for (int s = 0; s < kPatternShifts; ++s)
                if (shifted[s] > 1e-5f)
                    y += shifted[s] * fStep.read([&](double step) {
                        return fShifted[s].line.readFractional(std::max(1.0, step * (k + 1) - fShifted[s].ahead - i));
                    });
            out[0] += y * left;
            out[1] += y * right;
        }
        for (int ch = 0; ch < 2; ++ch)
            out[ch] = fTone[ch].lowPass(out[ch]);
        // the pattern again: its last step, fed back in
        const float again = fStep.read([&](double step) { return fLine.readFractional(step * kPatternTaps); });
        const float recorded = mono + limitFeedback(again * fFeedback.next());
        fLine.write(recorded);
        const float mix = fMix.next();
        const float dry = dryGainForMix(mix), wet = wetGainForMix(mix);
        if (numChannels == 1)
        {
            io[0][frame] = io[0][frame] * dry + 0.5f * (out[0] + out[1]) * wet;
        }
        else
        {
            io[0][frame] = io[0][frame] * dry + out[0] * wet;
            io[1][frame] = io[1][frame] * dry + out[1] * wet;
        }
        return recorded;
    }

    void update()
    {
        fUpdate = false;
        fStep.setMs(echoMs(kPatternDelayBlockDescriptor.params[kPatternParamTime], fTimeMs, fSync, fBpm, kPatternMaxStepMs));
        // Pitch: every other tap (the even steps) plays the first interval; with Up + Down the odd ones the second
        static constexpr int kShifts[5][kPatternShifts] = { { 0, 0 }, { 12, 0 }, { -12, 0 }, { 7, 0 }, { 12, -12 } };
        for (int s = 0; s < kPatternShifts; ++s)
            fShifted[s].wanted = kShifts[fPitch][s];
        for (int k = 0; k < kPatternTaps; ++k)
        {
            Tap& tap = fTaps[k];
            const bool even = (k + 1) % 2 == 0;
            const bool first = fPitch != 0 && even, second = fPitch == 4 && !even;
            tap.shifted[0].setTarget(first ? 1.0f : 0.0f);
            tap.shifted[1].setTarget(second ? 1.0f : 0.0f);
            tap.plain.setTarget(first || second ? 0.0f : 1.0f);
            const float pan = (k % 2 == 0 ? -1.0f : 1.0f) * fSpread;
            tap.left.setTarget(std::sqrt(1.0f - pan));
            tap.right.setTarget(std::sqrt(1.0f + pan));
        }
        for (OnePole& tone : fTone)
            tone.setLowPass(fSampleRate, std::min<double>(fToneHz, 0.45 * fSampleRate));
    }

    double fSampleRate = 48000.0;
    double fBpm = 120.0;
    float fTimeMs = 125.0f;
    bool fSync = false;
    int fPitch = 0;
    float fSpread = 0.6f, fToneHz = 9000.0f;
    bool fUpdate = true, fSnap = true;
    Smoother fMix, fFeedback;
    DelayTime fStep;
    std::array<Tap, kPatternTaps> fTaps;
    DelayLine fLine;
    std::array<Shifted, kPatternShifts> fShifted;
    OnePole fTone[2];
};

} // namespace

const BlockDescriptor kTapeStopBlockDescriptor = {
    "tapestop",
    "Tape Stop",
    Category::Delay,
    kTapeStopParamCount,
    {
        ParamSpec { "Stop", "", 0.0f, 1.0f, 0.0f, ParamScale::Momentary },
        ParamSpec { "Latch", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Stop Time", "ms", 50.0f, 4000.0f, 800.0f, ParamScale::Log },
        ParamSpec { "Start Time", "ms", 0.0f, 4000.0f, 300.0f, ParamScale::Linear },
        ParamSpec { "Curve", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new TapeStopBlock()); },
};

const BlockDescriptor kBounceDelayBlockDescriptor = {
    "bouncedelay",
    "Bouncing Ball",
    Category::Delay,
    kBounceParamCount,
    {
        ParamSpec { "Time", "ms", 40.0f, 2000.0f, 400.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Gravity", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Direction", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kBounceDirectionNames },
        ParamSpec { "Bounces", "", 0.0f, 5.0f, 3.0f, ParamScale::Choice, kBounceCountNames },
        ParamSpec { "Bounce", "%", 30.0f, 100.0f, 85.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 8000.0f, ParamScale::Log },
        ParamSpec { "Spread", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new BounceDelayBlock()); },
    kBounceParamSync,
    kBounceParamTime,
    false,
};

const BlockDescriptor kPatternDelayBlockDescriptor = {
    "patterndelay",
    "Pattern Delay",
    Category::Delay,
    kPatternParamCount,
    {
        ParamSpec { "Tap 1", "%", 0.0f, 100.0f, kPatternDefaults[0], ParamScale::Linear },
        ParamSpec { "Tap 2", "%", 0.0f, 100.0f, kPatternDefaults[1], ParamScale::Linear },
        ParamSpec { "Tap 3", "%", 0.0f, 100.0f, kPatternDefaults[2], ParamScale::Linear },
        ParamSpec { "Tap 4", "%", 0.0f, 100.0f, kPatternDefaults[3], ParamScale::Linear },
        ParamSpec { "Tap 5", "%", 0.0f, 100.0f, kPatternDefaults[4], ParamScale::Linear },
        ParamSpec { "Tap 6", "%", 0.0f, 100.0f, kPatternDefaults[5], ParamScale::Linear },
        ParamSpec { "Tap 7", "%", 0.0f, 100.0f, kPatternDefaults[6], ParamScale::Linear },
        ParamSpec { "Tap 8", "%", 0.0f, 100.0f, kPatternDefaults[7], ParamScale::Linear },
        ParamSpec { "Time", "ms", 20.0f, 1000.0f, 125.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Feedback", "%", 0.0f, 90.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Pitch", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kPatternPitchNames },
        ParamSpec { "Spread", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 16000.0f, 9000.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new PatternDelayBlock()); },
    kPatternParamSync,
    kPatternParamTime,
    false,
};

} // namespace lunarrig
