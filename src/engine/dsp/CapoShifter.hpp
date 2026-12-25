// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/PickDetector.hpp"
#include "engine/dsp/SincReader.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace lunarrig {

// A shift by a ratio, polyphonic, a few ms late (attackDelay()): Retune's (Classic, and Poly's tap: dsp/RetuneShifter.hpp)
// and, one per voice, every pitch pedal's (blocks/PitchBlocks.cpp). First the global capo's (owner, 2026-12-20: the
// shifter before it had "a weird warble when hitting low notes, and chords are bad").
//
// One tap reads the input at a delay that moves by (1 - ratio) samples per sample: that alone is a perfect pitch shift
// of everything played, chords included (it's resampling, dsp/SincReader.hpp). Only when the delay leaves its range
// does it splice, jumping by a period or more of what's playing to the spot whose recent waveform best matches the
// current tap's (normalized cross-correlation), with a short crossfade; so a splice lands in phase and is hard to hear.
//
// - Which spot: the likeliest few over 10 ms are each compared over 35 ms too (a bass note's whole period: 10 ms alone
//   takes spots a fraction of a period away on low notes, undoing the shift). Taken as soon as one is good enough
//   (0.95, less the longer it waits), so the delay stays about a period of the lowest note.
// - A pick (dsp/PickDetector.hpp) starts the tap afresh next to the newest input, so attacks come through within a few
//   milliseconds, also over strings that still ring. The lows of what was ringing fade out slower than the rest: cut
//   off as fast, a low string thumps. Shifting up it starts further back, as the delay then shrinks and each jump back
//   repeats something; and a tap that's close enough already is left where it is.
//
// Judged on scenes with a known answer (strings made partial by partial, then again at the new pitch) and on the
// owner's recordings against themselves at another tape speed; docs/Architecture.md, decisions log 41, 66, 75.
class CapoShifter {
public:
    static constexpr double kMinRatio = 0.125;     // three octaves down (the Whammy's Dive, the Auto Whammy's Dive Bomb)
    static constexpr double kMaxRatio = 8.0;       // three octaves up (the Auto Whammy's Zap)
    static constexpr double kCrossfadeMs = 10.0;   // of a splice
    static constexpr double kUpCrossfadeMs = 3.0;  // ... shifting up, where the tap runs out of room meanwhile

    // When it splices
    static constexpr double kCheckMs = 2.0;        // how often it looks for one while the delay is in range
    static constexpr double kMinLagMs = 2.0;       // the shortest jump
    static constexpr double kMaxLagMs = 55.0;      // the longest (a 5-string's low B is 32 ms, drop A 36)
    static constexpr double kRampMs = 30.0;        // the delay over which what it takes falls from the first to the second:
    static constexpr float kMatchHigh = 0.95f, kMatchLow = 0.8f;    // the match over kSegmentMs
    static constexpr float kVerifyHigh = 0.9f, kVerifyLow = 0.85f;  // ... and over kVerifyMs
    // ... and on to these by the end of its range, shifting down: a splice is forced there, however bad, so a fair one on
    // the way is better, and sooner (fast picking: 35 ms always reach back over the last pick, and nothing matched)
    static constexpr float kMatchLast = 0.4f, kVerifyLast = 0.1f;

    // Which spot it takes
    static constexpr double kSegmentMs = 10.0;     // how much recent waveform is compared
    static constexpr double kVerifyMs = 35.0;      // ... and then over a low note's period
    static constexpr int kBest = 6;                // the likeliest spots, compared in full
    static constexpr float kWhole = 0.05f;         // how much less they may match over kVerifyMs than over kSegmentMs
    static constexpr float kUpWhole = 0.5f;        // ... shifting up, where that often reaches back to the note before
    static constexpr float kLagPenalty = 0.2f;     // prefers the jump that keeps the delay short, between close matches
    static constexpr float kUpLagPenalty = 0.07f;  // ... shifting up
    // It's chosen on the input with its highs lifted (x[n] - 0.95 x[n - 1]): a chord's weaker notes then count as much as
    // its root, whose period alone would otherwise win (an E power chord's B jumping half a cycle). The exact spot is
    // then found on the plain input: a string's inharmonic highs would pull it off the fundamental's period, a steady
    // pitch error where splices are frequent (an octave: 11 cents).
    static constexpr float kEmphasis = 0.95f;
    static constexpr double kSearchHz = 3000.0;    // ... and nothing above this, so every fourth sample tells it all

    // Picks
    static constexpr double kStartMs = 1.5;        // the delay one starts from (it's a millisecond old when found)
    static constexpr double kStartFadeMs = 2.5;    // ... and the crossfade to it
    static constexpr double kLowFadeMs = 6.0;      // ... for what was ringing below kLowFadeHz
    static constexpr double kLowFadeHz = 400.0;
    static constexpr double kNearMs = 3.0;         // a tap this close behind it already stays where it is
    static constexpr double kUpNearMs = 12.0;      // ... shifting up, where each start brings the next jump back nearer
    static constexpr double kAttackMs = 8.0;       // no splice until this much of the attack has played
    // Shifting up it starts further back, so the first jump back doesn't play the attack again: by what the delay loses
    // in kUpFreeMs, up to kUpRoomMs. And no jump goes back to before the note's own first milliseconds
    static constexpr double kUpFreeMs = 20.0;
    static constexpr double kUpRoomMs = 10.0;
    static constexpr double kPickMs = 2.0;
    static constexpr float kLeastRise = 1.0f, kUpLeastRise = 1.2f; // PickDetector::setLeastRise()

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        const double scale = sampleRate / 48000.0;
        fSegment = std::max(8, static_cast<int>(kSegmentMs * 0.001 * sampleRate));
        fVerify = std::max(fSegment, static_cast<int>(kVerifyMs * 0.001 * sampleRate));
        fMaxLag = static_cast<float>(kMaxLagMs * 0.001 * sampleRate);
        fRamp = static_cast<float>(kRampMs * 0.001 * sampleRate);
        fMinLag = static_cast<float>(kMinLagMs * 0.001 * sampleRate);
        fStartFade = std::max(1, static_cast<int>(kStartFadeMs * 0.001 * sampleRate));
        fLowLength = static_cast<int>(kLowFadeMs * 0.001 * sampleRate);
        fLowCoeff = static_cast<float>(1.0 - std::exp(-2.0 * M_PI * kLowFadeHz / sampleRate));
        fCheck = std::max(1, static_cast<int>(kCheckMs * 0.001 * sampleRate));
        fStride = std::max(1, static_cast<int>(std::lround(4.0 * scale)));
        // the deepest read: an up splice's candidates (from fLow plus the crossfade's travel, at the highest ratio),
        // beyond the onset delay, plus the segment before them
        const double deepest = 2.0 * kMaxRatio * kUpCrossfadeMs * 0.001 * sampleRate + (kStartMs + kUpRoomMs) * 0.001 * sampleRate + 2.0 * fMaxLag
                               + fVerify + 2 * fStride + 2 * SincReader::kTaps;
        size_t size = 1;
        while (size < static_cast<size_t>(deepest))
            size <<= 1;
        for (std::vector<float>& ring : fRing)
            ring.assign(size + SincReader::kTaps, 0.0f); // (its first samples again after its last: tap())
        fMono.assign(size, 0.0f);
        fLifted.assign(size, 0.0f);
        for (Biquad& lp : fSearchLp)
            lp.setLowPass(sampleRate, std::min(kSearchHz, 0.4 * sampleRate));
        for (int k = 0; k < 2; ++k)
        {
            fScratch[k].assign(size + 1, 0.0f);
            fEnergy[k].assign(size + 2, 0.0);
            fSparse[k].assign(size / static_cast<size_t>(fStride) + 4, 0.0f);
        }
        fMask = size - 1;
        fPicks.prepare(sampleRate, true);
        fReader.prepare();
        updateRange();
        reset();
    }

    // RT
    void reset()
    {
        for (std::vector<float>& ring : fRing)
            std::fill(ring.begin(), ring.end(), 0.0f);
        std::fill(fMono.begin(), fMono.end(), 0.0f);
        std::fill(fLifted.begin(), fLifted.end(), 0.0f);
        for (Biquad& lp : fSearchLp)
            lp.reset();
        fLast = 0.0f;
        fWrite = 0;
        fDelay = 0.0;
        fOld = 0.0;
        fFade = fLowFade = 0;
        fSince = 0;
        fFilled = 0;
        fPick = -1;
        fAge = 1 << 30;
        fStruck = 0;
        fPicks.reset();
    }

    // RT. 1 passes the input straight through (after a short crossfade from the shifted sound). Three octaves either
    // way.
    void setRatio(double ratio)
    {
        fRatio = std::clamp(ratio, kMinRatio, kMaxRatio);
        updateRange();
    }

    double ratio() const { return fRatio; }

    // true while it's doing anything but passing the input through
    bool shifting() const { return fDelay != 0.0 || fFade > 0; }

    // The tap's delay now, in samples (0: straight through)
    double delay() const { return fDelay; }

    // About how late a pick comes through, in samples: what a delay pedal, which has the time, reads sooner by. It's
    // found when a millisecond old, and the tap plays its way there from fStart behind it, or from nearer if it was
    // (three quarters of that, measured over plucks at every ratio)
    double attackDelay() const { return attackDelay(fSampleRate, fRatio); }
    // ... at any ratio, for what a pedal reports (Block::lateness())
    static double attackDelay(double sampleRate, double ratio)
    {
        ratio = std::clamp(ratio, kMinRatio, kMaxRatio);
        return ratio == 1.0 ? 0.0 : 0.75 * (0.001 * sampleRate + startFor(sampleRate, ratio, lowFor(sampleRate, ratio)) / ratio);
    }

    // RT: shifts io[0 .. numChannels) in place (1 or 2 channels; the splices are found from their mix, so the
    // channels stay together)
    void process(float* const* io, uint32_t numChannels, uint32_t frames)
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        const double step = 1.0 - fRatio;
        const bool through = fRatio == 1.0;
        for (uint32_t i = 0; i < frames; ++i)
        {
            float mono = 0.0f;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                write(ch, io[ch][i]);
                mono += io[ch][i];
            }
            mono /= static_cast<float>(numChannels);
            hear(mono);
            if (fFilled < fMask)
                ++fFilled;

            if (fDelay != 0.0)
                fDelay += step;
            if ((fFade > 0 || fLowFade > 0) && fOld != 0.0)
                fOld += step;
            ++fSince;
            fStruck = std::max(0, fStruck - 1);

            if (!fading())
            {
                if (through)
                {
                    if (fDelay != 0.0)
                        splice(0.0);
                    fPick = -1;
                }
                else if (fDelay == 0.0)
                {
                    splice(fStart);
                    fPick = -1;
                }
                else if (fPick >= 0)
                    strike();
                else if (step > 0.0)
                    spliceDown();
                else if (step < 0.0)
                    spliceUp();
            }

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float y = tap(ch, fDelay);
                io[ch][i] = fading() ? faded(ch, y, tap(ch, fOld)) : y;
            }
            fadeOn();
            fWrite = (fWrite + 1) & fMask;
        }
    }

protected: // (dsp/RetuneShifter.hpp builds on it)
    void updateRange()
    {
        fReader.setRatio(fRatio);
        fPicks.setLeastRise(fRatio > 1.0 ? kUpLeastRise : kLeastRise);
        fCrossfade = crossfadeFor(fSampleRate, fRatio);
        if (fFade > 0 && fFadeLength > fCrossfade)
        {
            // (a fade from when it was shifting down, faster now: it would outlast the tap's room)
            fFade = std::max(1, fFade * fCrossfade / fFadeLength);
            fFadeLength = fCrossfade;
        }
        fLow = lowFor(fSampleRate, fRatio);
        fStart = startFor(fSampleRate, fRatio, fLow);
    }

    static int crossfadeFor(double sampleRate, double ratio)
    {
        return std::max(1, static_cast<int>((ratio > 1.0 ? kUpCrossfadeMs : kCrossfadeMs) * 0.001 * sampleRate));
    }
    // The nearest a tap may be: it needs the samples just after the one it reads, and shifting up it gets closer while
    // it fades out
    static double lowFor(double sampleRate, double ratio)
    {
        return SincReader::kHalf + 1.0 + crossfadeFor(sampleRate, ratio) * std::max(ratio - 1.0, 0.0);
    }
    // Where an attack starts
    static double startFor(double sampleRate, double ratio, double low)
    {
        const double ms = 0.001 * sampleRate;
        return std::max(low, kStartMs * ms) + std::clamp((ratio - 1.0) * kUpFreeMs, 0.0, kUpRoomMs) * ms;
    }

    void write(uint32_t ch, float x)
    {
        fRing[ch][fWrite] = x;
        if (fWrite < static_cast<size_t>(SincReader::kTaps))
            fRing[ch][fWrite + fMask + 1] = x;
    }

    // the input `delay` samples ago (0: the sample just written)
    float tap(uint32_t ch, double delay) const
    {
        if (delay == 0.0)
            return fRing[ch][fWrite];
        delay = std::max(delay, static_cast<double>(SincReader::kHalf));
        const double whole = std::ceil(delay);
        const size_t from = (fWrite - static_cast<size_t>(whole) - (SincReader::kHalf - 1)) & fMask;
        return fReader.read(fRing[ch].data() + from, static_cast<float>(whole - delay));
    }

    // The channels' mix, for the splices and the picks. A pick waits while a crossfade runs: fPick counts the samples
    // since it
    void hear(float mono)
    {
        fMono[fWrite] = mono;
        const float x = mono > -1e4f && mono < 1e4f ? mono : 0.0f; // (a bad sample would stay in the filters)
        fLifted[fWrite] = fSearchLp[1].process(fSearchLp[0].process(x - kEmphasis * fLast));
        fLast = x;
        if (fPicks.process(mono))
            fPick = fAge = 0;
        else
        {
            fPick += fPick >= 0 ? 1 : 0;
            fAge = std::min(fAge + 1, 1 << 30);
        }
    }

    // `match`: how alike the two taps are, 0..1 (what their sum's level needs)
    void splice(double to, float match = 0.0f, int length = 0)
    {
        fOld = fDelay;
        fDelay = to;
        fFadeLength = length > 0 ? length : fCrossfade;
        fFade = fFadeLength;
        fFadeMatch = std::clamp(match, 0.0f, 1.0f);
        fLowFade = 0;
        fLowLeft = false;
        fSince = 0;
    }

    // ... to a new note
    void spliceToPick(double to)
    {
        splice(to, 0.0f, fStartFade);
        fLowFade = fLowLength;
        fLowLeft = fLowLength > 0;
        for (auto& lows : fLows)
            lows[0] = lows[1] = 0.0f;
    }

    bool fading() const { return fFade > 0 || fLowFade > 0; }
    void fadeOn()
    {
        fFade = std::max(0, fFade - 1);
        fLowFade = std::max(0, fLowFade - 1);
    }

    // The crossfade from the old sound to the new one
    float faded(uint32_t ch, float now, float old)
    {
        // how much of the old is left
        auto left = [](int count, int length) {
            return count > 0 ? 0.5f + 0.5f * std::cos(static_cast<float>(M_PI) * (1.0f - static_cast<float>(count) / static_cast<float>(length)))
                             : 0.0f;
        };
        const float out = left(fFade, fFadeLength), in = 1.0f - out;
        if (fLowLeft)
        {
            // the lows, slower, on top of the rest
            const float off = old - now;
            fLows[ch][0] += (off - fLows[ch][0]) * fLowCoeff;
            fLows[ch][1] += (fLows[ch][0] - fLows[ch][1]) * fLowCoeff;
            return now + out * off + (left(fLowFade, fLowLength) - out) * fLows[ch][1];
        }
        // (made up for what two waves that aren't alike lose in their sum)
        return (now * in + old * out) / std::sqrt(in * in + out * out + 2.0f * fFadeMatch * in * out);
    }

    // A new note: started from where it began, if the tap isn't about there anyway (the old note's tail is what's
    // dropped; shifting up it mustn't be much closer either, or it runs out of room in the attack)
    void strike()
    {
        const double ms = 0.001 * fSampleRate;
        const double to = fStart + fPick;
        fPick = -1;
        if (fDelay > to + (fRatio > 1.0 ? kUpNearMs : kNearMs) * ms || (fRatio > 1.0 && fDelay < to - 0.5 * kNearMs * ms))
            spliceToPick(to);
        fStruck = static_cast<int>(fDelay / fRatio + kAttackMs * ms);
    }

    bool goodMatch(float match, float frac) const
    {
        const float late = fRatio < 1.0 ? static_cast<float>(std::clamp((fDelay - fLow - fRamp) / (fStart + fMaxLag - fLow - fRamp), 0.0, 1.0))
                                        : 0.0f;
        return match >= kMatchHigh - (kMatchHigh - kMatchLow) * frac - (kMatchLow - kMatchLast) * late
               && fVerified >= kVerifyHigh - (kVerifyHigh - kVerifyLow) * frac - (kVerifyLow - kVerifyLast) * late;
    }

    // Shifting down the delay grows; a splice jumps back to newer input, dropping a period
    void spliceDown()
    {
        const bool forced = fDelay > fStart + fMaxLag;
        if (fDelay <= fLow + fMinLag || ((fSince < fCheck || fStruck > 0) && !forced))
            return;
        fSince = 0;
        const float frac = static_cast<float>(std::min((fDelay - fLow) / fRamp, 1.0));
        float match = 0.0f;
        const double to = search(fLow, fDelay - fMinLag, fLow, match);
        if (forced || goodMatch(match, frac))
            splice(to, match);
    }

    // Shifting up the delay shrinks; a splice jumps further back, repeating a period
    void spliceUp()
    {
        // close to the end of its range it looks more often (every sixth of kCheckMs), but never at every sample:
        // that searched up to 48 times in a row and took 6 ms for a 128-sample buffer (2.7 ms of audio), so pitching
        // up broke up and crackled in a host (owner, 2026-12-21: "a strobing glitch"); now 0.4 ms at worst
        const bool forced = fDelay < fLow;
        const bool closeToEnd = fDelay < fLow + 0.5 * fMinLag && fSince >= std::max(1, fCheck / 6);
        const double room = std::max<double>(fStart - fLow, fMinLag);
        if (!(forced || (fStruck == 0 && (closeToEnd || (fSince >= fCheck && fDelay < fLow + room)))))
            return;
        fSince = 0;
        const float frac = static_cast<float>(std::clamp((fLow + room - fDelay) / room, 0.0, 1.0));
        // the new tap must still be at least fLow back once the crossfade has run (it moves fCrossfade (ratio - 1)
        // closer meanwhile); otherwise every forced splice would end lower than the last, down to no delay at all
        const double lo = furthestOn();
        float match = 0.0f;
        const double to = search(lo, furthestBack(lo), lo, match);
        if (forced || goodMatch(match, frac))
            splice(to, match);
    }

    // Where a jump back can go, shifting up
    double furthestOn() const { return std::max(fDelay + fMinLag, fLow + fCrossfade * (fRatio - 1.0)); }
    double furthestBack(double lo) const
    {
        // not to before the note's own attack, if that leaves any room: the note before it would sound again, and then
        // the pick
        const double own = fAge - kPickMs * 0.001 * fSampleRate;
        const double hi = std::max(lo, fDelay + fMaxLag);
        return own > lo + 2.0 * fMinLag ? std::min(hi, own) : hi;
    }

    // The delay in [lo, hi] before which the input best matches what's before the current tap, less a penalty for being
    // far from `prefer`. `match`: how well over fSegment samples; fVerified: over fVerify
    double search(double lo, double hi, double prefer, float& match)
    {
        const int from = static_cast<int>(std::ceil(lo));
        const int to = static_cast<int>(std::floor(hi));
        const int current = static_cast<int>(std::lround(fDelay));
        const int deepest = std::max(to, current) + fVerify + 2 * fStride;
        if (to < from || from < fStride || current < 2 || deepest + 1 > static_cast<int>(fFilled))
        {
            match = 0.0f;
            return std::clamp(fDelay, lo, hi);
        }
        // fScratch[0][j] = the mono input j samples ago, fScratch[1][j] the same with its highs lifted; fEnergy[k][j] =
        // the sum of the squares before j
        float* plain = fScratch[0].data();
        float* lifted = fScratch[1].data();
        for (int j = 0; j <= deepest; ++j)
        {
            plain[j] = fMono[(fWrite - static_cast<size_t>(j)) & fMask];
            lifted[j] = fLifted[(fWrite - static_cast<size_t>(j)) & fMask];
        }
        for (int k = 0; k < 2; ++k)
        {
            double sum = 0.0;
            for (int j = 0; j <= deepest; ++j)
            {
                fEnergy[k][j] = sum;
                sum += static_cast<double>(fScratch[k][j]) * fScratch[k][j];
            }
            fEnergy[k][deepest + 1] = sum;
        }
        const float span = static_cast<float>(std::clamp(hi - lo, 1.0, static_cast<double>(fRamp)));
        const float penalty = fRatio > 1.0 ? kUpLagPenalty : kLagPenalty, slack = fRatio > 1.0 ? kUpWhole : kWhole;
        auto score = [&](float c, int d) { return c - penalty * static_cast<float>(std::abs(d - prefer)) / span; };
        // the likeliest spots, best first, each a peak of its own (not the slope of one outside the range: a mellow low
        // note matches itself well a couple of milliseconds away). From every fStride-th sample from the current tap's
        // and from the spots', side by side
        std::array<std::pair<float, int>, kBest> likely;
        likely.fill({ -1e9f, from });
        const int count = (fSegment + fStride - 1) / fStride, spots = (to - from) / fStride + 1;
        for (int k = 0; k < count; ++k)
            fSparse[0][k] = lifted[current + 1 + k * fStride];
        for (int k = 0; k < spots + count + 1; ++k)
            fSparse[1][k] = lifted[from + 1 + (k - 1) * fStride];
        auto rough = [&](int k) {
            const int d = from + k * fStride;
            return score(normalized(fStride * dot(fSparse[0].data(), fSparse[1].data() + k + 1, count), current, d, 1, fSegment), d);
        };
        float before = rough(-1), here = rough(0);
        for (int k = 0; k < spots; ++k)
        {
            const float next = rough(k + 1);
            if (here >= before && here > next && here > likely.back().first)
            {
                likely.back() = { here, from + k * fStride };
                for (size_t i = likely.size() - 1; i > 0 && likely[i].first > likely[i - 1].first; --i)
                    std::swap(likely[i], likely[i - 1]);
            }
            before = here;
            here = next;
        }
        // compared in full, and over a whole low note's period: 10 ms is less than half a bass note's, so a spot a
        // fraction of a period away can match there (0.96 a tenth of a 41 Hz period away), and splices by a fraction
        // of a period undo the shift
        int best = from;
        float bestScore = -1e9f;
        match = fVerified = 0.0f;
        for (const auto& [roughly, near] : likely)
        {
            if (roughly < -1e8f)
                break;
            int at = near;
            float c = -1.0f;
            for (int d = std::max(from, near - fStride); d <= std::min(to, near + fStride); ++d)
            {
                const float full = correlation(current, d, 1);
                if (full > c)
                {
                    c = full;
                    at = d;
                }
            }
            const float whole = correlation(current, at, 1, fVerify);
            if (const float s = score(std::min(c, whole + slack), at); s > bestScore)
            {
                bestScore = s;
                match = c;
                fVerified = whole;
                best = at;
            }
        }
        // the exact spot near it on the plain input, from the newest of it: in a bend or a vibrato the period from a
        // while ago isn't this one's any more
        const int newest = std::clamp(std::abs(best - current), fSegment / 4, fSegment);
        float bestPlain = -2.0f;
        for (int d = std::max(from, best - fStride), last = std::min(to, best + fStride); d <= last; ++d)
        {
            const float c = correlation(current, d, 0, newest);
            if (c > bestPlain)
            {
                bestPlain = c;
                best = d;
            }
        }
        // a best spot at the edge of the range whose neighbour outside matches better isn't the spot itself (that lies
        // outside, and a splice here would land out of phase: a steady pitch error): no match yet
        if ((best == from && correlation(current, best - 1, 0, newest) > bestPlain)
            || (best == to && correlation(current, best + 1, 0, newest) > bestPlain))
            match = fVerified = 0.0f;
        // between two samples: the top of the parabola through the best spot and its neighbours
        double between = 0.0;
        if (best > from && best < to)
        {
            const double left = correlation(current, best - 1, 0, newest), right = correlation(current, best + 1, 0, newest);
            const double bend = left - 2.0 * bestPlain + right;
            if (bend < -1e-9)
                between = std::clamp(0.5 * (left - right) / bend, -0.5, 0.5);
        }
        return std::clamp(best + between + (fDelay - current), lo, std::max(lo, hi));
    }

    // normalized cross-correlation of the segments before delays a and b, on the plain input (`which` 0) or with its
    // highs lifted (1)
    float correlation(int a, int b, int which, int length = 0) const
    {
        const int segment = length > 0 ? length : fSegment;
        return normalized(dot(fScratch[which].data() + a + 1, fScratch[which].data() + b + 1, segment), a, b, which, segment);
    }

    float normalized(float product, int a, int b, int which, int segment) const
    {
        const std::vector<double>& energy = fEnergy[which];
        const double xx = energy[a + 1 + segment] - energy[a + 1];
        const double yy = energy[b + 1 + segment] - energy[b + 1];
        return static_cast<float>(product / std::sqrt(xx * yy + 1e-20));
    }

    // (in lanes, which compilers turn into vector code; a plain sum they may not)
    static float dot(const float* x, const float* y, int count)
    {
        constexpr int kLanes = 16;
        float sums[kLanes] = {};
        int k = 0;
        for (; k + kLanes <= count; k += kLanes)
            for (int l = 0; l < kLanes; ++l)
                sums[l] += x[k + l] * y[k + l];
        float sum = 0.0f;
        for (; k < count; ++k)
            sum += x[k] * y[k];
        for (const float s : sums)
            sum += s;
        return sum;
    }

    double fSampleRate = 48000.0;
    double fRatio = 1.0;
    std::vector<float> fRing[2];
    std::vector<float> fMono;
    std::vector<float> fLifted; // the same with its highs lifted, up to kSearchHz
    Biquad fSearchLp[2];
    float fLast = 0.0f;
    std::vector<float> fScratch[2];
    std::vector<double> fEnergy[2]; // double: differences of running sums
    std::vector<float> fSparse[2];
    size_t fMask = 0, fWrite = 0, fFilled = 0;
    int fCrossfade = 144, fSegment = 480, fVerify = 1440, fCheck = 96, fStride = 4;
    int fStartFade = 72;
    float fRamp = 1440.0f, fMaxLag = 1440.0f, fMinLag = 96.0f;
    double fLow = 17.0;    // the shortest delay of a tap
    double fStart = 96.0;  // the delay an attack starts from
    double fDelay = 0.0; // the tap's delay (0: straight through)
    double fOld = 0.0;   // the tap fading out during a splice
    float fVerified = 0.0f; // the last search's match over fVerify
    int fFade = 0, fFadeLength = 144;
    float fFadeMatch = 0.0f;
    int fLowFade = 0, fLowLength = 480;
    bool fLowLeft = false; // the crossfade has a slower one for the lows
    float fLowCoeff = 0.05f, fLows[2][2] = {};
    int fSince = 0;
    int fPick = -1; // samples since a pick that hasn't been acted on (-1: none)
    int fAge = 1 << 30; // ... since the last one
    int fStruck = 0; // samples until a new note's attack has played
    PickDetector fPicks;
    SincReader fReader;
};

} // namespace lunarrig
