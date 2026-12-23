// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lunarrig {

// The global capo's pitch shifter (owner, 2026-12-20: "not sounding so great ... a weird warble when hitting low
// notes, and chords are bad"), and since the same day the Pitch Shifter's, Whammy's, Poly Octave's and Detune's, one
// per voice. A shift by a ratio, polyphonic, with no reported latency.
//
// One tap reads the input at a delay that moves by (1 - ratio) samples per sample: that alone is a perfect pitch shift
// of everything played, chords included (it's resampling). Only when the delay leaves its range does it splice, jumping
// by about one period of what's playing to the spot whose recent waveform best matches the current tap's
// (normalized cross-correlation), with a short crossfade; so a splice lands in phase and is hard to hear. The old
// delay-line shifter (PitchVoice) instead always mixed two taps half a window apart with sliding weights, a comb
// filter that keeps changing: the warble.
//
// Splices are taken as soon as a good match (correlation 0.95, less the longer it waits) is a few milliseconds away
// and the spot also matches over 35 ms (a bass note's whole period: 10 ms alone took spots a fraction of a period
// away on low notes, undoing the shift), so the delay stays about one period of the lowest note; and shifting down, a
// pick attack makes it jump straight to the newest input, so attacks arrive within about 3 ms. Shifting up, an attack
// sets the delay to 10 ms, so the jumps back that shifting up needs don't repeat it.
//
// Tuned (2026-12-20) on 12 of the owner's recordings shifted -1, -2, -5 and +2 semitones, scored by the
// energy-weighted spectral distance from Rubber Band's offline R3 engine: 40.7 against the old shifter's 103 (its 50
// ms window), at an average delay of 18 ms (the old one's averaged 25); and on synthetic notes and chords (13: low E,
// drop A, power chords, open chords) by how much each note's level wobbles in 100 ms frames, about half the old one's.
// The first version (46, 14 ms) took a low note's waveform edges for picks and spliced bass notes by fractions of their
// period; a steady low E shifted came out at its own pitch.
class CapoShifter {
public:
    static constexpr double kCrossfadeMs = 3.0;
    static constexpr double kMinRatio = 0.125;   // three octaves down (the Whammy's Dive, the Laser Whammy's Dive Bomb)
    static constexpr double kMaxRatio = 8.0;     // three octaves up (the Laser Whammy's Zap)
    static constexpr double kSegmentMs = 10.0;   // how much recent waveform a splice compares
    static constexpr double kVerifyMs = 35.0;    // ... and then, for the spot it picked, over a low note's period:
    static constexpr float kVerifyMatch = 0.9f;  // this much at first ...
    static constexpr float kVerifyLow = 0.8f;    // ... and this much at the end of the ramp
    static constexpr double kMaxLagMs = 40.0;    // the longest jump (a 5-string's low B is 32 ms, drop A 36)
    static constexpr double kRampMs = 30.0;      // the delay over which the match it takes falls to kMatchLow
    static constexpr double kMinLagMs = 2.0;     // the shortest
    static constexpr double kCheckMs = 2.0;      // how often it looks for a splice while the delay is in range
    static constexpr double kUpOnsetMs = 10.0;   // shifting up: the delay an attack starts from
    static constexpr float kMatchHigh = 0.95f;   // the correlation it takes at first ...
    static constexpr float kMatchLow = 0.7f;     // ... and at the end of the range
    static constexpr float kLagPenalty = 0.1f;   // prefers the jump that keeps the delay short, between close matches
    // Which jump a splice takes is chosen on the input with its highs lifted (x[n] - 0.95 x[n - 1]): a chord's weaker
    // notes then count as much as its root, whose period alone would otherwise win (an E power chord's B jumping half a
    // cycle). The exact spot is then found on the plain input: a string's inharmonic highs would pull it off the
    // fundamental's period, a steady pitch error where splices are frequent (an octave: 11 cents).
    static constexpr float kEmphasis = 0.95f;
    // A pick attack: the slope's fast envelope 3x its slow one, and kOnsetJump times the highest it has been lately
    // (that peak falling over kOnsetPeakMs). A low note's waveform has a sharp edge once a period, which the fast
    // envelope alone took for a pick every 50 ms: each jumped to the newest input, undoing the shift (an 82 Hz low E
    // came out at its own pitch).
    static constexpr float kOnsetJump = 3.0f;
    static constexpr double kOnsetPeakMs = 80.0;
    static constexpr double kOnsetRiseMs = 5.0;  // how fast that peak follows a rise

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        const double scale = sampleRate / 48000.0;
        fCrossfade = std::max(1, static_cast<int>(kCrossfadeMs * 0.001 * sampleRate));
        fSegment = std::max(8, static_cast<int>(kSegmentMs * 0.001 * sampleRate));
        fVerify = std::max(fSegment, static_cast<int>(kVerifyMs * 0.001 * sampleRate));
        fMaxLag = static_cast<float>(kMaxLagMs * 0.001 * sampleRate);
        fRamp = static_cast<float>(kRampMs * 0.001 * sampleRate);
        fMinLag = static_cast<float>(kMinLagMs * 0.001 * sampleRate);
        fUpOnset = static_cast<float>(kUpOnsetMs * 0.001 * sampleRate);
        fCheck = std::max(1, static_cast<int>(kCheckMs * 0.001 * sampleRate));
        fCoarse = std::max(1, static_cast<int>(std::lround(4.0 * scale)));
        fStride = std::max(1, static_cast<int>(std::lround(4.0 * scale)));
        // the deepest read: an up splice's candidates (from fLow plus the crossfade's travel, at the highest ratio),
        // beyond the onset delay, plus the segment before them
        const double deepest = (2.0 * kMaxRatio - 1.0) * fCrossfade + 8.0 + fUpOnset + 2.0 * fMaxLag + fVerify + fCoarse
                               + 16.0;
        size_t size = 1;
        while (size < static_cast<size_t>(deepest))
            size <<= 1;
        for (std::vector<float>& ring : fRing)
            ring.assign(size, 0.0f);
        fMono.assign(size, 0.0f);
        for (int k = 0; k < 2; ++k)
        {
            fScratch[k].assign(size + 1, 0.0f);
            fEnergy[k].assign(size + 2, 0.0);
        }
        fMask = size - 1;
        fFastCoeff = static_cast<float>(1.0 - std::exp(-1.0 / (0.001 * sampleRate)));
        fSlowCoeff = static_cast<float>(1.0 - std::exp(-1.0 / (0.05 * sampleRate)));
        fOnsetHold = static_cast<int>(0.05 * sampleRate);
        fPeakDecay = static_cast<float>(std::exp(-1.0 / (kOnsetPeakMs * 0.001 * sampleRate)));
        fPeakRise = static_cast<float>(1.0 - std::exp(-1.0 / (kOnsetRiseMs * 0.001 * sampleRate)));
        updateRange();
        reset();
    }

    // RT
    void reset()
    {
        for (std::vector<float>& ring : fRing)
            std::fill(ring.begin(), ring.end(), 0.0f);
        std::fill(fMono.begin(), fMono.end(), 0.0f);
        fWrite = 0;
        fDelay = 0.0;
        fOld = 0.0;
        fFade = 0;
        fSince = 0;
        fFilled = 0;
        fPrev = fFast = fSlow = fPeak = 0.0f;
        fHold = 0;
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
                fRing[ch][fWrite] = io[ch][i];
                mono += io[ch][i];
            }
            mono /= static_cast<float>(numChannels);
            fMono[fWrite] = mono;
            const bool onset = detectOnset(mono);
            if (fFilled < fMask)
                ++fFilled;

            if (fDelay != 0.0)
                fDelay += step;
            if (fFade > 0 && fOld != 0.0)
                fOld += step;
            ++fSince;

            if (fFade == 0)
            {
                if (through)
                {
                    if (fDelay != 0.0)
                        splice(0.0);
                }
                else if (fDelay == 0.0)
                    splice(step > 0.0 ? fLow : fLow + fUpOnset);
                else if (step > 0.0)
                    spliceDown(onset);
                else if (step < 0.0)
                    spliceUp(onset);
            }

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float y = tap(ch, fDelay);
                if (fFade > 0)
                {
                    const float t = 1.0f - static_cast<float>(fFade) / static_cast<float>(fCrossfade);
                    const float g = 0.5f - 0.5f * std::cos(static_cast<float>(M_PI) * t);
                    y = y * g + tap(ch, fOld) * (1.0f - g);
                }
                io[ch][i] = y;
            }
            if (fFade > 0)
                --fFade;
            fWrite = (fWrite + 1) & fMask;
        }
    }

protected: // (dsp/RetuneShifter.hpp builds on it)
    void updateRange()
    {
        // a new tap reads the crossfade's length ahead as it fades in, so it starts at least that far back
        fLow = fCrossfade * std::max(fRatio, 1.0) + 3.0;
    }

    // the input `delay` samples ago (0: the sample just written), Hermite-interpolated
    float tap(uint32_t ch, double delay) const
    {
        if (delay == 0.0)
            return fRing[ch][fWrite];
        delay = std::max(delay, 2.0);
        const double whole = std::floor(delay);
        const auto t = static_cast<float>(delay - whole);
        const size_t d = static_cast<size_t>(whole);
        const std::vector<float>& r = fRing[ch];
        // the four samples around the point, oldest first: delays d + 2, d + 1, d, d - 1
        const float xm1 = r[(fWrite - d - 2) & fMask];
        const float x0 = r[(fWrite - d - 1) & fMask];
        const float x1 = r[(fWrite - d) & fMask];
        const float x2 = r[(fWrite - d + 1) & fMask];
        // between x0 (delay d + 1) and x1 (delay d): the point is 1 - t of the way from x0
        const float f = 1.0f - t;
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    void splice(double to)
    {
        fOld = fDelay;
        fDelay = to;
        fFade = fCrossfade;
        fSince = 0;
    }

    // Shifting down the delay grows; a splice jumps back to newer input, dropping a period
    void spliceDown(bool onset)
    {
        if (onset && fDelay > fLow + 0.5 * fMinLag)
        {
            splice(fLow); // a new note: start it from the newest input (the old one's tail is what's dropped)
            return;
        }
        const bool forced = fDelay > fLow + fMaxLag;
        if (fDelay <= fLow + fMinLag || (fSince < fCheck && !forced))
            return;
        fSince = 0;
        const float frac = static_cast<float>(std::min((fDelay - fLow) / fRamp, 1.0));
        float match = 0.0f;
        const double to = search(fLow, fDelay - fMinLag, fLow, match);
        if (forced || (match >= kMatchHigh - (kMatchHigh - kMatchLow) * frac
                       && fVerified >= kVerifyMatch - (kVerifyMatch - kVerifyLow) * frac))
            splice(to);
    }

    // Shifting up the delay shrinks; a splice jumps further back, repeating a period
    void spliceUp(bool onset)
    {
        const double rest = fLow + fUpOnset;
        if (onset && fDelay > rest + fMinLag)
        {
            splice(rest);
            return;
        }
        // close to the end of its range it looks more often (every sixth of kCheckMs), but never at every sample:
        // that searched up to 48 times in a row and took 6 ms for a 128-sample buffer (2.7 ms of audio), so pitching
        // up broke up and crackled in a host (owner, 2026-12-21: "a strobing glitch"); now 0.4 ms at worst
        const bool forced = fDelay < fLow;
        const bool closeToEnd = fDelay < fLow + 0.5 * fMinLag && fSince >= std::max(1, fCheck / 6);
        if (!(forced || closeToEnd || (fSince >= fCheck && fDelay < rest)))
            return;
        fSince = 0;
        const float frac = static_cast<float>(std::clamp((rest - fDelay) / std::max<double>(fUpOnset, 1.0), 0.0, 1.0));
        // the new tap must still be at least fLow back once the crossfade has run (it moves fCrossfade (ratio - 1)
        // closer meanwhile); otherwise every forced splice would end lower than the last, down to no delay at all
        const double lo = std::max(fDelay + fMinLag, fLow + fCrossfade * (fRatio - 1.0));
        float match = 0.0f;
        const double to = search(lo, std::max(lo, fDelay + fMaxLag), lo, match);
        if (forced || (match >= kMatchHigh - (kMatchHigh - kMatchLow) * frac
                       && fVerified >= kVerifyMatch - (kVerifyMatch - kVerifyLow) * frac))
            splice(to);
    }

    // The delay in [lo, hi] whose last fSegment samples best match those before the current tap, less a penalty for
    // being far from `prefer`; keeps the current tap's fraction of a sample, so the match stays exact
    double search(double lo, double hi, double prefer, float& match)
    {
        const int from = static_cast<int>(std::ceil(lo));
        const int to = static_cast<int>(std::floor(hi));
        const int current = static_cast<int>(std::lround(fDelay));
        const int deepest = std::max(to, current) + fVerify + 1;
        if (to < from || from < 2 || current < 2 || deepest + 1 > static_cast<int>(fFilled))
        {
            match = 0.0f;
            return std::clamp(fDelay, lo, hi);
        }
        // fScratch[0][j] = the mono input j samples ago, fScratch[1][j] the same with its highs lifted; fEnergy[k][j] =
        // the sum of the squares before j
        float* plain = fScratch[0].data();
        float* lifted = fScratch[1].data();
        plain[deepest + 1] = fMono[(fWrite - deepest - 1) & fMask];
        for (int j = deepest; j >= 0; --j)
        {
            plain[j] = fMono[(fWrite - j) & fMask];
            lifted[j] = plain[j] - kEmphasis * plain[j + 1];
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
        int best = from;
        float bestScore = -1e9f, bestMatch = -1.0f;
        auto consider = [&](int d, int stride) {
            const float c = correlation(current, d, stride, 1);
            const float score = c - kLagPenalty * static_cast<float>(std::abs(d - prefer)) / span;
            if (score > bestScore)
            {
                bestScore = score;
                bestMatch = c;
                best = d;
            }
        };
        for (int d = from; d <= to; d += fCoarse)
            consider(d, fStride);
        const int coarse = best;
        for (int d = std::max(from, coarse - fCoarse); d <= std::min(to, coarse + fCoarse); ++d)
            consider(d, 1);
        match = bestMatch;
        // the exact spot near it on the plain input
        float bestPlain = -2.0f;
        for (int d = std::max(from, best - fCoarse); d <= std::min(to, best + fCoarse); ++d)
        {
            const float c = correlation(current, d, 1, 0);
            if (c > bestPlain)
            {
                bestPlain = c;
                best = d;
            }
        }
        // a best spot at the edge of the range whose neighbour outside matches better isn't the spot itself (that lies
        // outside, and a splice here would land out of phase: a steady pitch error): no match yet
        if ((best == from && best > 2 && correlation(current, best - 1, 1, 0) > bestPlain)
            || (best == to && best + 1 + fSegment <= deepest && correlation(current, best + 1, 1, 0) > bestPlain))
            match = 0.0f;
        // and over a whole low note's period it must match too: 10 ms is less than half a bass note's, so a spot a
        // fraction of a period away can match there (0.96 a tenth of a 41 Hz period away), and splices by a fraction
        // of a period undo the shift
        fVerified = match > 0.0f ? correlation(current, best, fStride, 1, fVerify) : 0.0f;
        return best + (fDelay - current);
    }

    // normalized cross-correlation of the segments before delays a and b (the product from every `stride`th sample,
    // the energies from all of them)
    // (on the plain input, `which` 0, or with its highs lifted, 1)
    float correlation(int a, int b, int stride, int which, int length = 0) const
    {
        const int segment = length > 0 ? length : fSegment;
        const float* x = fScratch[which].data() + a + 1;
        const float* y = fScratch[which].data() + b + 1;
        float xy = 0.0f;
        for (int k = 0; k < segment; k += stride)
            xy += x[k] * y[k];
        const std::vector<double>& energy = fEnergy[which];
        const double xx = energy[a + 1 + segment] - energy[a + 1];
        const double yy = energy[b + 1 + segment] - energy[b + 1];
        return static_cast<float>(xy * stride / std::sqrt(xx * yy + 1e-20));
    }

    // a pick attack: the highs' fast envelope jumping over their slow one
    bool detectOnset(float x)
    {
        const float e = std::fabs(x - fPrev);
        fPrev = x;
        fFast += (e - fFast) * fFastCoeff;
        fSlow += (e - fSlow) * fSlowCoeff;
        const float recent = fPeak;
        fPeak = fFast > fPeak ? fPeak + (fFast - fPeak) * fPeakRise : fPeak * fPeakDecay;
        if (fHold > 0)
        {
            --fHold;
            return false;
        }
        if (fFast > 3.0f * fSlow && fFast > kOnsetJump * recent && fFast > 1e-4f)
        {
            fHold = fOnsetHold;
            return true;
        }
        return false;
    }

    double fSampleRate = 48000.0;
    double fRatio = 1.0;
    std::vector<float> fRing[2];
    std::vector<float> fMono;
    std::vector<float> fScratch[2];
    std::vector<double> fEnergy[2]; // double: differences of running sums
    size_t fMask = 0, fWrite = 0, fFilled = 0;
    int fCrossfade = 144, fSegment = 480, fVerify = 1440, fCheck = 96, fCoarse = 4, fStride = 2;
    float fRamp = 1440.0f, fMaxLag = 1440.0f, fMinLag = 96.0f, fUpOnset = 480.0f;
    double fLow = 147.0;
    double fDelay = 0.0; // the tap's delay (0: straight through)
    double fOld = 0.0;   // the tap fading out during a splice
    float fVerified = 0.0f; // the last search's match over fVerify
    int fFade = 0;
    int fSince = 0;
    float fPrev = 0.0f, fFast = 0.0f, fSlow = 0.0f, fFastCoeff = 0.0f, fSlowCoeff = 0.0f;
    float fPeak = 0.0f, fPeakDecay = 0.0f, fPeakRise = 0.0f;
    int fHold = 0, fOnsetHold = 2400;
};

} // namespace lunarrig
