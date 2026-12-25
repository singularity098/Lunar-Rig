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

// The shifter for chords: Retune's (dsp/RetuneShifter.hpp; owner, 2026-12-23: "can we do the same with the retuning
// feature"), and since 2026-12-25 the Poly Octave's, Pitch Shifter's, Whammy's, Auto Whammy's and Harmonizer's, as
// many voices of one input as they have. It's the CapoShifter with a way out of its bad splices.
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
// - Shifting far up, the tap has too little room to wait for the model (two octaves up it runs through 21 ms of input
//   meanwhile). A voice told to reach back (setReach()) splices once more, that far, and is taken over from there.
// - A new attack, or the model losing the thread (kLostDb), goes back to the tap, near the newest input, where the
//   waveform carries on best from what was just heard.
//
// The voices share one analysis of the input (it's most of the work), and it only runs while one of them wants it.
//
// Tuned on scenes with a known answer (strings made partial by partial, then again at the new pitch) and the owner's
// recordings against themselves at another tape speed; docs/Architecture.md, decisions log 66, 75 and 98.

// The analysis the voices share: a model per channel, the second only while the channels differ
struct ChordModel {
    std::array<PartialModel, 2> channels;
    bool stereo = false;
    bool stale = true;  // it hasn't heard the last input
    int pending = -1;   // samples since an attack (or a break) it has yet to be told of: some voice still sounds from it

    void prepare(double sampleRate, int voices)
    {
        for (PartialModel& model : channels)
            model.prepare(sampleRate, voices);
    }
    void reset()
    {
        for (PartialModel& model : channels)
            model.reset();
        pending = -1;
        stereo = false;
    }
    void struck(int since)
    {
        for (PartialModel& model : channels)
        {
            model.struck(since);
            model.listen(false);
        }
        pending = -1;
    }
    // It starts from nothing (not even silence before now)
    void forget()
    {
        for (PartialModel& model : channels)
            model.reset();
        struck(0);
    }
    void listen()
    {
        channels[0].listen(true);
        channels[1].listen(stereo);
    }
    void stop(int voice)
    {
        for (PartialModel& model : channels)
            model.stop(voice);
    }
    bool ready(double errorDb) const
    {
        return pending < 0 && channels[0].ready(errorDb) && (!stereo || channels[1].ready(errorDb));
    }
    bool lost(double errorDb) const { return channels[0].error() > errorDb || (stereo && channels[1].error() > errorDb); }
};

class ChordVoice : public CapoShifter {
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

    // Non-RT: `voice` of the model's
    void prepare(double sampleRate, ChordModel& model, int voice)
    {
        CapoShifter::prepare(sampleRate);
        fModel = &model;
        fVoice = voice;
        size_t size = 1;
        while (size < static_cast<size_t>(2 * fSegment))
            size <<= 1;
        fPlayed.assign(size, 0.0f);
        fLand = static_cast<int>(kLandMs * 0.001 * sampleRate);
        fJoin = std::max(1, static_cast<int>(kJoinMs * 0.001 * sampleRate));
        setRatio(fRatio);
        reset();
    }

    // RT from here on
    void reset()
    {
        CapoShifter::reset();
        std::fill(fPlayed.begin(), fPlayed.end(), 0.0f);
        fPlayedAt = 0;
        fState = State::Tap;
        fFromModel = false;
        fReaching = false;
        fAttackAgo = 0;
        fTakeovers = 0;
        if (fModel != nullptr)
            fModel->stop(fVoice);
    }

    void setRatio(double ratio)
    {
        CapoShifter::setRatio(ratio);
        if (fModel == nullptr)
            return; // before prepare(), which passes it on
        for (PartialModel& model : fModel->channels)
            model.setRatio(fRatio, fVoice);
    }

    // Chords by the PartialModel (the default), or everything spliced, as until 2026-12-23
    void setPoly(bool poly) { fPoly = poly; }
    // Whether it goes further back to be taken over, shifting far up
    void setReach(bool reach) { fReach = reach; }

    double delay() const { return fState == State::Model ? fModel->channels[0].latency() : fDelay; }
    bool shifting() const { return fState == State::Model || CapoShifter::shifting(); }
    int takeovers() const { return fTakeovers; }
    bool modelPlays() const { return fState == State::Model; }

    // It needs nothing of the model for now: CapoShifter::process() will do
    bool simple() const { return fState == State::Tap && !fading() && (!fPoly || (fRatio == 1.0 && fDelay == 0.0)); }
    // The model can't forget what this voice is playing from it
    bool holdsModel() const { return fState != State::Tap || fFromModel; }

    // One sample, not simple(): hearInput(); then the model hears it too; then play(), which gives the voice's
    void hearInput(const float* x, uint32_t numChannels)
    {
        float mono = 0.0f;
        for (uint32_t ch = 0; ch < numChannels; ++ch)
        {
            write(ch, x[ch]);
            mono += x[ch];
        }
        mono /= static_cast<float>(numChannels);
        hear(mono);
        if (fFilled < fMask)
            ++fFilled;
    }
    // (the model is about to forget everything: the channels weren't the same after all)
    void leaveModel()
    {
        if (fState != State::Tap)
            toTap(false);
    }
    void play(float* y, uint32_t numChannels, bool othersHold)
    {
        const bool onset = fPick == 0;
        const double step = 1.0 - fRatio;
        float modelled[2];
        modelled[0] = fModel->channels[0].out(fVoice);
        modelled[1] = fModel->stereo ? fModel->channels[1].out(fVoice) : modelled[0];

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
            fModel->pending = 0;

        if (!fading())
            decide(step);

        for (uint32_t ch = 0; ch < numChannels; ++ch)
        {
            const float now = fState == State::Model ? modelled[ch] : tap(ch, fDelay);
            y[ch] = fading() ? faded(ch, now, fFromModel ? modelled[ch] : tap(ch, fOld)) : now;
        }
        fadeOn();
        if (fFromModel && !fading())
        {
            fFromModel = false;
            // back on the tap: an attack or a break, unless it plays on well for another voice
            if (!othersHold || fModel->pending >= 0)
                fModel->pending = fAttackAgo;
        }
        fPlayed[fPlayedAt] = numChannels > 1 ? 0.5f * (y[0] + y[1]) : y[0];
        fPlayedAt = (fPlayedAt + 1) & (fPlayed.size() - 1);
        fWrite = (fWrite + 1) & fMask;
    }

private:
    // Tap: the CapoShifter's; Waiting: for a hop, to hand over at; Joining: the model sounds, not yet heard; Model: heard
    enum class State { Tap, Waiting, Joining, Model };

    // Coming back from the model, a new note starts as it does on the tap; but shifting up no further back than the model
    // was: it has played the note's first milliseconds by then, and they'd be heard twice
    double backFrom() const
    {
        return fRatio < 1.0 ? fStart : std::min<double>(fStart, std::max<double>(fModel->channels[0].latency(), fLow + fMinLag));
    }

    void toTap(bool onset)
    {
        const bool heard = fState == State::Model;
        fState = State::Tap;
        fReaching = false;
        if (!heard)
        {
            fModel->stop(fVoice);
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
            if (onset || fRatio == 1.0 || !fPoly || fModel->lost(fLostDb))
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
            else if (!fading())
            {
                // Classic, as CapoShifter::process(): a pick found while a crossfade ran is still to be played
                if (onset)
                    strike();
                else if (step > 0.0)
                    spliceDown();
                else
                    spliceUp();
                return;
            }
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
            fReaching = false;
            if (fState != State::Tap)
                toTap(true);
            strike();
            return;
        }
        if (fState == State::Tap)
            consider(step);
        PartialModel& first = fModel->channels[0];
        if (fState == State::Waiting && first.hopDone())
        {
            // the next hop's middle plays two hops from now, where the tap will be `ahead` further on
            const double ahead = step * 2.0 * first.hopSamples();
            for (PartialModel& model : fModel->channels)
                model.align(fDelay + ahead, fVoice);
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
        if (fReaching)
        {
            // far enough back now: the model takes over from here, if it's still sure
            fReaching = false;
            if (fModel->ready(fLostDb - kLostDb))
            {
                fState = State::Waiting;
                return;
            }
        }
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
        fModel->listen();
        // (shifting up, the tap must last until the model is heard: a hop to wait for, two to join, the crossfade)
        const double needs = down ? 0.0 : -step * (3 * fModel->channels[0].hopSamples() + fJoin);
        const double poor = std::clamp((kFair - std::min(match, fVerified)) / (kFair - kPoor), 0.0f, 1.0f);
        const double errorDb = kReadyDb + (kPoorDb - kReadyDb) * poor;
        const bool ready = fModel->ready(errorDb);
        if (ready && fDelay > fLow + needs)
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
        if (ready && fReach)
        {
            // one more splice, far enough back to be taken over after it (it's as poor as any, but the last)
            const double lo = std::max(furthestOn(), fLow + needs - step * fCrossfade + 1.0);
            float further = 0.0f;
            const double back = search(lo, lo + fMaxLag, lo, further);
            if (further > 0.0f && back >= lo)
            {
                fLostDb = errorDb + kLostDb;
                fReaching = true;
                splice(back, further);
                return;
            }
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

    ChordModel* fModel = nullptr;
    int fVoice = 0;
    std::vector<float> fPlayed; // the last of the output, for land()
    size_t fPlayedAt = 0;
    State fState = State::Tap;
    bool fPoly = true, fReach = false;
    bool fFromModel = false; // the crossfade comes from the model
    bool fReaching = false;  // spliced back to be taken over
    double fLostDb = -14.0;  // the model's error to give up at
    int fJoined = 0, fLand = 192, fJoin = 144, fAttackAgo = 0, fTakeovers = 0;
};

// N voices of one input (up to PartialModel::kMaxVoices). A voice that's off costs nothing and starts afresh when it's
// turned on.
template <int N>
class ChordShifter {
public:
    static_assert(N <= PartialModel::kMaxVoices);
    static constexpr uint32_t kChunk = 32;

    // Non-RT
    void prepare(double sampleRate)
    {
        fModel.prepare(sampleRate, N);
        for (int v = 0; v < N; ++v)
        {
            fVoices[at(v)].prepare(sampleRate, fModel, v);
            fVoices[at(v)].setReach(true);
        }
        reset();
    }

    // RT from here on
    void reset()
    {
        fModel.reset();
        fModel.stale = true;
        for (int v = 0; v < N; ++v)
        {
            fVoices[at(v)].reset();
            fOn[v] = true;
            for (auto& channel : fOut[v])
                std::fill(std::begin(channel), std::end(channel), 0.0f);
        }
    }

    // Before each run()
    void set(int v, double ratio, bool on = true)
    {
        if (on && !fOn[v])
            fVoices[at(v)].reset();
        else if (!on && fOn[v])
        {
            fVoices[at(v)].reset(); // (lets go of the model)
            for (auto& channel : fOut[v])
                std::fill(std::begin(channel), std::end(channel), 0.0f);
        }
        fOn[v] = on;
        fVoices[at(v)].setRatio(ratio);
    }

    // The voices over io[..][start, start + n), n <= kChunk; out() has the results, silence for a voice that's off
    void run(const float* const* io, uint32_t numChannels, uint32_t start, uint32_t n)
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        int busy[N], count = 0;
        for (int v = 0; v < N; ++v)
        {
            if (!fOn[v])
                continue;
            if (!fVoices[at(v)].simple())
            {
                busy[count++] = v;
                continue;
            }
            float* out[2] = { fOut[v][0], fOut[v][1] };
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                std::copy(io[ch] + start, io[ch] + start + n, out[ch]);
            fVoices[at(v)].CapoShifter::process(out, numChannels, n);
        }
        if (count == 0)
        {
            fModel.stale = true;
            return;
        }
        if (fModel.stale)
        {
            // it heard nothing of what went by
            fModel.forget();
            fModel.stale = false;
            fModel.stereo = false;
        }
        for (uint32_t k = 0; k < n; ++k)
        {
            float x[2] = {};
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                x[ch] = io[ch][start + k];
            for (int b = 0; b < count; ++b)
                fVoices[at(busy[b])].hearInput(x, numChannels);
            // the second channel has a model of its own only while it differs from the first
            if (numChannels > 1 && x[1] != x[0] && !fModel.stereo)
            {
                fModel.stereo = true;
                for (int b = 0; b < count; ++b)
                    fVoices[at(busy[b])].leaveModel();
                fModel.forget();
            }
            fModel.channels[0].process(x[0]);
            if (fModel.stereo)
                fModel.channels[1].process(x[numChannels > 1 ? 1 : 0]);
            int holding = 0;
            for (int b = 0; b < count; ++b)
                holding += fVoices[at(busy[b])].holdsModel() ? 1 : 0;
            for (int b = 0; b < count; ++b)
            {
                ChordVoice& voice = fVoices[at(busy[b])];
                const bool held = voice.holdsModel();
                float y[2] = {};
                voice.play(y, numChannels, holding - (held ? 1 : 0) > 0);
                holding += (voice.holdsModel() ? 1 : 0) - (held ? 1 : 0);
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                    fOut[busy[b]][ch][k] = y[ch];
            }
            // an attack: it's told once the last voice has let go of the note before
            if (fModel.pending >= 0)
            {
                if (holding == 0)
                    fModel.struck(fModel.pending);
                else
                    ++fModel.pending;
            }
        }
    }

    // Voice v's output for the chunk run() last did, sample k of it
    float out(int v, uint32_t ch, uint32_t k) const { return fOut[v][ch][k]; }

    ChordVoice& voice(int v) { return fVoices[at(v)]; }
    const ChordVoice& voice(int v) const { return fVoices[at(v)]; }

private:
    static constexpr size_t at(int v) { return static_cast<size_t>(v); }

    ChordModel fModel;
    std::array<ChordVoice, static_cast<size_t>(N)> fVoices;
    float fOut[N][2][kChunk] {};
    bool fOn[N] {};
};

} // namespace lunarrig
