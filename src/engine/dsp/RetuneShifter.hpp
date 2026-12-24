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
// - Where the best splice is a poor one, the PartialModel takes over instead, if it's sure of itself: the poorer the
//   splice, the less sure it has to be. It carries on with every partial in the phase the tap had it in, so there's
//   nothing to hear, and shifts them one by one from there, 6.7 ms late. Not sure (a chug, a slide), the splice is
//   taken as before: it never does worse.
// - A new attack, or the model losing the thread (kLostDb), goes back to the tap, near the newest input, where the
//   waveform carries on best from what was just heard.
//
// Tuned on scenes with a known answer (strings made partial by partial, then again at the new pitch) and the owner's
// recordings against themselves at another tape speed; docs/Architecture.md, decisions log 66 and 72.
class RetuneShifter : public CapoShifter {
public:
    static constexpr float kGood = 0.92f;      // a splice's match, and over 35 ms
    static constexpr double kReadyDb = -24.0;  // PartialModel::error() to take over from a fair splice (kFair) ...
    static constexpr double kPoorDb = -12.0;   // ... and from a poor one (kPoor)
    static constexpr float kFair = 0.95f;
    static constexpr float kPoor = 0.75f;
    static constexpr double kLostDb = 6.0;     // ... and to give up: this much worse than that
    // Shifting down, a low note has no whole period to splice by until the delay has grown to one: if the sound repeats
    // this well further back, the tap (perfect until it splices) waits for it, up to kPatienceMs
    static constexpr float kRepeats = 0.75f;
    static constexpr double kPatienceMs = 40.0;
    static constexpr double kJoinMs = 3.0;     // the crossfade to the model and back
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
        fJoin = std::max(1, static_cast<int>(kJoinMs * 0.001 * sampleRate));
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
        if (fState == State::Tap && !fading() && (!fPoly || (fRatio == 1.0 && fDelay == 0.0)))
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
                write(ch, io[ch][i]);
                mono += io[ch][i];
            }
            mono /= static_cast<float>(numChannels);
            hear(mono);
            const bool onset = fPick == 0;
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
            if (fading() && fOld != 0.0)
                fOld += step;
            ++fSince;
            fStruck = std::max(0, fStruck - 1);
            ++fAttackAgo;
            if (onset && !fFromModel)
                fAttackAgo = 0;
            if (onset && fState == State::Tap && !fFromModel)
                struck(0);

            if (!fading())
                decide(step);

            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float y = fState == State::Model ? modelled[ch] : tap(ch, fDelay);
                io[ch][i] = fading() ? faded(ch, y, fFromModel ? modelled[ch] : tap(ch, fOld)) : y;
            }
            fadeOn();
            if (fFromModel && !fading())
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

    bool ready(double errorDb) const { return fModels[0].ready(errorDb) && (!fStereo || fModels[1].ready(errorDb)); }
    bool lost() const { return fModels[0].error() > fLostDb || (fStereo && fModels[1].error() > fLostDb); }

    // Coming back from the model, a new note starts as it does on the tap; but shifting up no further back than the model
    // was: it has played the note's first milliseconds by then, and they'd be heard twice
    double backFrom() const
    {
        return fRatio < 1.0 ? fStart : std::min<double>(fStart, std::max<double>(fModels[0].latency(), fLow + fMinLag));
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
        const double to = fRatio == 1.0 ? 0.0 : onset ? backFrom() + std::max(fPick, 0) : land();
        fPick = -1;
        if (onset && fRatio != 1.0)
            spliceToPick(to);
        else
            splice(to, 0.0f, fJoin);
        fOld = 0.0;
        fFromModel = true;
        fAttackAgo = 0;
    }

    void decide(double step)
    {
        const bool onset = fPick >= 0;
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
                splice(fStart);
            fPick = -1;
            return;
        }
        if (fDelay == 0.0)
        {
            splice(fStart);
            fPick = -1;
            return;
        }
        if (onset)
        {
            if (fState != State::Tap)
                toTap(true);
            strike();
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
            splice(fDelay, 1.0f, fJoin); // both sound the same now: from the tap (fOld) to the model
            fState = State::Model;
            ++fTakeovers;
        }
    }

    // The CapoShifter's splices, but the model instead of a poor one
    void consider(double step)
    {
        const bool down = step > 0.0;
        const double reach = std::max<double>(fStart - fLow, fMinLag);
        const bool forced = down ? fDelay > fStart + fMaxLag : fDelay < fLow;
        const bool room = down ? fDelay > fLow + fMinLag : fDelay < fLow + reach;
        const bool closeToEnd = !down && fDelay < fLow + 0.5 * fMinLag && fSince >= std::max(1, fCheck / 6);
        if (!forced && (fStruck > 0 || (!closeToEnd && !(room && fSince >= fCheck))))
            return;
        fSince = 0;
        float match = 0.0f;
        double to = 0.0;
        if (down)
            to = search(fLow, fDelay - fMinLag, fLow, match);
        else
        {
            const double lo = furthestOn();
            to = search(lo, furthestBack(lo), lo, match);
        }
        if (match >= kGood && fVerified >= kGood)
        {
            splice(to, match);
            return;
        }
        fModels[0].listen(true);
        fModels[1].listen(fStereo);
        // (shifting up, the tap must last until the model is heard: a hop to wait for, two to join, the crossfade)
        const double needs = down ? 0.0 : -step * (3 * fModels[0].hopSamples() + fJoin);
        const double poor = std::clamp((kFair - std::min(match, fVerified)) / (kFair - kPoor), 0.0f, 1.0f);
        const double errorDb = kReadyDb + (kPoorDb - kReadyDb) * poor;
        if (ready(errorDb) && fDelay > fLow + needs)
        {
            if (down && fDelay < fLow + kPatienceMs * 0.001 * fSampleRate)
            {
                float older = 0.0f;
                const double from = fDelay + fMinLag;
                search(from, from + kPatienceMs * 0.001 * fSampleRate, from, older);
                if (std::min(older, fVerified) >= kRepeats)
                    return;
            }
            fLostDb = errorDb + kLostDb;
            fState = State::Waiting;
            return;
        }
        const float frac = std::clamp(static_cast<float>(down ? (fDelay - fLow) / fRamp : (fLow + reach - fDelay) / reach),
                                      0.0f, 1.0f);
        if (forced || goodMatch(match, frac))
            splice(to, match);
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
    double fLostDb = -14.0; // the model's error to give up at
    int fJoined = 0, fLand = 192, fJoin = 144, fAttackAgo = 0, fTakeovers = 0;
};

} // namespace lunarrig
