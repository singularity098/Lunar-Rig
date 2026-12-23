// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/PartialModel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lunarrig {

// Retune's shifter (owner, 2026-12-23: "can we do the same with the retuning feature"): the CapoShifter with a way out
// of its bad splices.
//
// The CapoShifter resamples, which is exact for whatever is played, until its tap runs out of room and splices. In a
// single note that lands a whole period away and can't be heard; a chord has no period, and every splice left some of
// its strings out of phase: the last of the warble. So:
// - A note or chord starts on the tap, its attack as soon as ever (3 ms, shifting down).
// - Splices that match well (kGood) are taken, as before.
// - Where the best splice is a poor one, the PartialModel takes over instead, if it's sure of itself (kReady): it
//   carries on with every partial in the phase the tap had it in, so there's nothing to hear, and shifts them one by
//   one from there, 6.7 ms late. Not sure (a chug, a slide), the splice is taken as before: it never does worse.
// - A new attack, or the model losing the thread (kLost), goes back to the tap, near the newest input, where the
//   waveform carries on best from what was just heard.
//
// Tuned on scenes with a known answer (strings made partial by partial, then again at the new pitch) and the owner's
// recordings against themselves at another tape speed; docs/Architecture.md, decisions log 66.
class RetuneShifter : public CapoShifter {
public:
    static constexpr float kGood = 0.92f;      // a splice's match, and over 35 ms
    static constexpr double kReadyDb = -24.0;  // PartialModel::error() to take over ...
    static constexpr double kLostDb = -14.0;   // ... and to give up
    static constexpr double kLandMs = 4.0;     // how much later than the newest input it may land then

    // Non-RT
    void prepare(double sampleRate)
    {
        CapoShifter::prepare(sampleRate);
        for (PartialModel& model : fModels)
            model.prepare(sampleRate);
        size_t size = 1;
        while (size < static_cast<size_t>(2 * fSegment))
            size <<= 1;
        fPlayed.assign(size, 0.0f);
        fLand = static_cast<int>(kLandMs * 0.001 * sampleRate);
        reset();
    }

    // RT from here on
    void reset()
    {
        CapoShifter::reset();
        for (PartialModel& model : fModels)
            model.reset();
        std::fill(fPlayed.begin(), fPlayed.end(), 0.0f);
        fPlayedAt = 0;
        fState = State::Tap;
        fFromModel = false;
        fStereo = false;
        fAttackAgo = 0;
        fTakeovers = 0;
    }

    void setRatio(double ratio)
    {
        CapoShifter::setRatio(ratio);
        for (PartialModel& model : fModels)
            model.setRatio(fRatio);
    }

    // Chords by the PartialModel (the default), or everything spliced, as until 2026-12-23
    void setPoly(bool poly) { fPoly = poly; }

    double delay() const { return fState == State::Model ? fModels[0].latency() : fDelay; }
    bool shifting() const { return fState == State::Model || CapoShifter::shifting(); }
    int takeovers() const { return fTakeovers; } // the times the model took over, for tests
    bool modelPlays() const { return fState == State::Model; }

    void process(float* const* io, uint32_t numChannels, uint32_t frames)
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        if (fState == State::Tap && fFade == 0 && (!fPoly || (fRatio == 1.0 && fDelay == 0.0)))
        {
            CapoShifter::process(io, numChannels, frames);
            fStale = true;
            return;
        }
        if (fStale)
        {
            // the models heard nothing of what went by
            forget();
            fStale = false;
            fStereo = false;
        }
        const double step = 1.0 - fRatio;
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
            // the second channel has a model of its own only while it differs from the first
            if (numChannels > 1 && io[1][i] != io[0][i] && !fStereo)
            {
                fStereo = true;
                if (fState != State::Tap)
                    toTap(false);
                forget();
            }
            float modelled[2];
            modelled[0] = fModels[0].process(io[0][i]);
            modelled[1] = fStereo ? fModels[1].process(numChannels > 1 ? io[1][i] : io[0][i]) : modelled[0];

            if (fDelay != 0.0)
                fDelay += step;
            if (fFade > 0 && fOld != 0.0)
                fOld += step;
            ++fSince;
            ++fAttackAgo;
            if (onset && !fFromModel)
                fAttackAgo = 0;
            if (onset && fState == State::Tap && !fFromModel)
                struck(0);

            if (fFade == 0)
                decide(onset, step);

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float y = fState == State::Model ? modelled[ch] : tap(ch, fDelay);
                if (fFade > 0)
                {
                    const float t = 1.0f - static_cast<float>(fFade) / static_cast<float>(fCrossfade);
                    const float g = 0.5f - 0.5f * std::cos(static_cast<float>(M_PI) * t);
                    y = y * g + (fFromModel ? modelled[ch] : tap(ch, fOld)) * (1.0f - g);
                }
                io[ch][i] = y;
            }
            if (fFade > 0 && --fFade == 0 && fFromModel)
            {
                fFromModel = false;
                struck(fAttackAgo);
            }
            fPlayed[fPlayedAt] = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
            fPlayedAt = (fPlayedAt + 1) & (fPlayed.size() - 1);
            fWrite = (fWrite + 1) & fMask;
        }
    }

private:
    // Tap: the CapoShifter's; Waiting: for a hop, to hand over at; Joining: the model sounds, not yet heard; Model: heard
    enum class State { Tap, Waiting, Joining, Model };

    void struck(int since)
    {
        for (PartialModel& model : fModels)
        {
            model.struck(since);
            model.listen(false);
        }
    }

    // The models start from nothing (not even silence before now)
    void forget()
    {
        for (PartialModel& model : fModels)
            model.reset();
        struck(0);
    }

    bool ready() const { return fModels[0].ready(kReadyDb) && (!fStereo || fModels[1].ready(kReadyDb)); }
    bool lost() const { return fModels[0].error() > kLostDb || (fStereo && fModels[1].error() > kLostDb); }

    // where a new note starts: the newest input shifting down, room for the tap to run into shifting up
    double start() const { return fRatio < 1.0 ? fLow : fLow + fUpOnset; }

    // ... and coming back from the model. Shifting up that's no further back than the model was: the model has played the
    // new note's first milliseconds by then, and they'd be heard twice
    double backFrom() const
    {
        return fRatio < 1.0 ? fLow : std::clamp<double>(fModels[0].latency(), fLow + fMinLag, fLow + fUpOnset);
    }

    void toTap(bool onset)
    {
        const bool heard = fState == State::Model;
        fState = State::Tap;
        if (!heard)
        {
            for (PartialModel& model : fModels)
                model.stop();
            return;
        }
        // fDelay went on while the model played: it means nothing now
        const double to = fRatio == 1.0 ? 0.0 : onset ? backFrom() : land();
        splice(to);
        fOld = 0.0;
        fFromModel = true;
        fAttackAgo = 0;
    }

    void decide(bool onset, double step)
    {
        if (fState == State::Model)
        {
            if (onset || fRatio == 1.0 || !fPoly || lost())
                toTap(onset);
            return;
        }
        if (fRatio == 1.0 || !fPoly)
        {
            toTap(false);
            if (fRatio == 1.0)
            {
                if (fDelay != 0.0)
                    splice(0.0);
            }
            else if (fDelay == 0.0)
                splice(start());
            return;
        }
        if (fDelay == 0.0)
        {
            splice(start());
            return;
        }
        if (onset && fDelay > start() + (step > 0.0 ? 0.5 : 1.0) * fMinLag)
        {
            toTap(true);
            splice(start());
            return;
        }
        if (fState == State::Tap)
            consider(step);
        PartialModel& first = fModels[0];
        if (fState == State::Waiting && first.hopDone())
        {
            // the next hop's middle plays two hops from now, where the tap will be `ahead` further on
            const double ahead = step * 2.0 * first.hopSamples();
            for (PartialModel& model : fModels)
                model.align(fDelay + ahead);
            fState = State::Joining;
            fJoined = 0;
        }
        else if (fState == State::Joining && first.hopDone() && ++fJoined == 2)
        {
            splice(fDelay); // both sound the same now: from the tap (fOld) to the model
            fState = State::Model;
            ++fTakeovers;
        }
    }

    // The CapoShifter's splices, but the model instead of a poor one
    void consider(double step)
    {
        const bool down = step > 0.0;
        const bool forced = down ? fDelay > fLow + fMaxLag : fDelay < fLow;
        const bool room = down ? fDelay > fLow + fMinLag : fDelay < start();
        const bool closeToEnd = !down && fDelay < fLow + 0.5 * fMinLag && fSince >= std::max(1, fCheck / 6);
        if (!forced && !closeToEnd && !(room && fSince >= fCheck))
            return;
        fSince = 0;
        float match = 0.0f;
        double to = 0.0;
        if (down)
            to = search(fLow, fDelay - fMinLag, fLow, match);
        else
        {
            const double lo = std::max(fDelay + fMinLag, fLow + fCrossfade * (fRatio - 1.0));
            to = search(lo, std::max(lo, fDelay + fMaxLag), lo, match);
        }
        if (match >= kGood && fVerified >= kGood)
        {
            splice(to);
            return;
        }
        fModels[0].listen(true);
        fModels[1].listen(fStereo);
        // (shifting up, the tap must last until the model is heard: a hop to wait for, two to join, the crossfade)
        const double needs = down ? 0.0 : -step * (3 * fModels[0].hopSamples() + fCrossfade);
        if (ready() && fDelay > fLow + needs)
        {
            fState = State::Waiting;
            return;
        }
        const float frac = std::clamp(static_cast<float>(down ? (fDelay - fLow) / fRamp : (start() - fDelay) / fUpOnset),
                                      0.0f, 1.0f);
        if (forced || (match >= kMatchHigh - (kMatchHigh - kMatchLow) * frac
                       && fVerified >= kVerifyMatch - (kVerifyMatch - kVerifyLow) * frac))
            splice(to);
    }

    // The delay, up to kLandMs past backFrom(), whose input best carries on from what was just played
    double land() const
    {
        const int from = static_cast<int>(std::ceil(backFrom()));
        if (static_cast<double>(fFilled) < from + fLand + 2 + fSegment * std::max(1.0, fRatio))
            return backFrom();
        double best = -1e9;
        int at = from;
        for (int d = from; d <= from + fLand; ++d)
        {
            double xy = 0.0, xx = 1e-12, yy = 1e-12;
            for (int k = 1; k <= fSegment; k += fStride)
            {
                const float a = fPlayed[(fPlayedAt - static_cast<size_t>(k)) & (fPlayed.size() - 1)];
                const float b = fMono[(fWrite - static_cast<size_t>(d + std::lround(k * fRatio))) & fMask];
                xy += a * b;
                xx += a * a;
                yy += b * b;
            }
            const double score = xy / std::sqrt(xx * yy) - 0.05 * (d - from) / fLand;
            if (score > best)
            {
                best = score;
                at = d;
            }
        }
        return at;
    }

    std::array<PartialModel, 2> fModels;
    std::vector<float> fPlayed; // the last of the output, for land()
    size_t fPlayedAt = 0;
    State fState = State::Tap;
    bool fPoly = true;
    bool fStereo = false;    // the channels differ
    bool fFromModel = false; // the crossfade comes from the model
    bool fStale = true;      // the models haven't heard the last input
    int fJoined = 0, fLand = 192, fAttackAgo = 0, fTakeovers = 0;
};

} // namespace lunarrig
