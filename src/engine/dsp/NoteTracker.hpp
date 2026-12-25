// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/NoteHearing.hpp"
#include "engine/dsp/OnsetDetector.hpp"
#include "engine/dsp/PitchTracker.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace lunarrig {

// Follows one note at a time for the synths and pitch pedals: when a note starts, at which pitch, when it was picked and
// when it ends.
// - Which note plays is the note network's to say (NoteHearing.hpp; owner, 2026-12-24: "improve the tracking in both
//   engines"). Until then the pitch tracker's estimates started and ended the notes, by some thirty rules about clicks,
//   mutes, harmonics and scrapes, and the network only spoke up where they missed one. On clips the network had never
//   heard those rules held it back: without them fewer notes go missing and a third as many wrong ones play
//   (docs/Architecture.md 4.11, "The network leads").
// - Every hop (5.3 ms) the network shares its certainty out among the notes, and none. A note likelier than not starts
//   once its shares, hop after hop, come to kSure: at once when it's very sure, a hop or two later when it isn't. (Out of
//   silence a very quiet one also needs a pick or a clear pitch: the strings brushed.)
// - The note ends when the network is surer that none plays (unless a long note's pitch is still clear), when the level
//   falls back to the noise floor (followed, so hum doesn't hold notes on) or well below the note's peak, or when it
//   falls faster than a ringing string's does and the network has its doubts: a mute.
// - A long note's harmonics (an octave, a twelfth, two octaves) don't take over without a pick or a swell: its
//   fundamental dies away first (a bass's low E after three seconds).
// - Its pitch, to the cent, is the pitch tracker's (PitchTracker.hpp): the last clear estimate's within a semitone of
//   the note. (At each pick of a low string the estimates read up to a semitone off for 20 to 50 ms, and a string being
//   stopped slides as it dies. So an estimate counts if it's clear, or nearly as clear as the note's clearest lately,
//   which creeps up; in a new note's first 60 ms all but the doubtful ones do; and one over half a semitone off only
//   while the network hears the next semitone coming: a bend.) A semitone's step without a pick is the note bent, not a
//   new one.
// - Its picks (Note::onset, for what plays once a note) are the network's too: a new note's, heard up to 40 ms after it
//   started, or the playing note's, picked again, if it's sure (a finger stopping the string sounds like a pick to it
//   too, but never as surely). The click detectors tell when: where the lookahead goes back to, and
//   from when the note's velocity is measured.
// - A sound the network doesn't know, or a note over the highest it was shown (E6): a very clear pitch held 60 ms while
//   it hears nothing plays all the same.
// - The Pick Filter: a new note must have been likely at all for that long.
// - Lookahead (optional, up to kMaxLookaheadMs): the output is that much behind the input, and the block delays its audio
//   to match (reporting the latency). Each note then starts back where it was picked, or first likely, at the pitch found
//   since.
class NoteTracker {
public:
    static constexpr double kMaxLookaheadMs = 30.0;

    struct Note {
        bool on = false;
        double hz = 0.0;       // the pitch; kept after the note ends (0 until the first note)
        float envelope = 0.0f; // the input's level
        bool onset = false;    // a new pick starts a note at this sample
        float velocity = 0.0f; // how hard the note was picked: the input's peak from its pick until it was found
        bool back = false;     // the last note, just ended, sounds again and no pick was heard (for its first 50 ms):
                               // it may be a finger stopping the string, so what sends or strikes notes waits
        float late = 0.0f;     // how long before it started here (or was picked again) it was picked, ms
    };

    // Non-RT, before prepare(): the note network another tracker runs on the same signal, which must have had each sample
    // before this one gets it (the poly note finder's); without it the tracker runs its own
    void useHearing(const NoteHearing* hearing) { fGiven = hearing; }

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        if (fGiven == nullptr)
        {
            if (!fOwnHearing)
                fOwnHearing = std::make_unique<NoteHearing>();
            fOwnHearing->prepare(sampleRate);
        }
        fTracker.prepare(sampleRate);
        fOnsetDetector.prepare(sampleRate);
        fRing.assign(static_cast<size_t>(std::ceil(kMaxLookaheadMs / 1000.0 * sampleRate)) + 2, Note {});
        fAttack = 1.0f - EnvelopeFollower::coef(sampleRate, 0.3);
        fRelease = EnvelopeFollower::coef(sampleRate, 4.0);
        fRecentRelease = EnvelopeFollower::coef(sampleRate, 20.0);
        fFloorFall = 1.0f - EnvelopeFollower::coef(sampleRate, 20.0);
        fFloorRise = static_cast<float>(std::pow(10.0, 6.0 / 20.0 / sampleRate)); // 6 dB/s
        fRecentNote = static_cast<int64_t>(0.15 * sampleRate);
        fSettleTime = static_cast<int64_t>(0.06 * sampleRate);
        fRecentClick = static_cast<int64_t>(0.06 * sampleRate);
        fClickFilter.setHighPass(sampleRate, 2000.0);
        fClickDetector.prepare(sampleRate);
        fClickDetector.setThreshold(0.002f);
        fDefaultHold = static_cast<int>(0.015 * sampleRate);
        setPickFilter(fPickMs);
        setLookahead(fLookaheadMs);
        reset();
    }

    // Non-RT (it changes the latency). Clamped to kMaxLookaheadMs.
    void setLookahead(double ms)
    {
        fLookaheadMs = std::clamp(ms, 0.0, kMaxLookaheadMs);
        fLookahead = static_cast<int>(std::lround(fLookaheadMs / 1000.0 * fSampleRate));
        if (!fRing.empty())
            fLookahead = std::min<int>(fLookahead, static_cast<int>(fRing.size()) - 2);
    }

    // The latency the output has, in samples
    uint32_t latency() const { return static_cast<uint32_t>(fLookahead); }

    void setPickFilter(float ms)
    {
        fPickMs = ms;
        fPickHold = static_cast<int64_t>(std::lround(ms * 0.001 * fSampleRate));
    }

    void reset()
    {
        fTracker.reset();
        if (fOwnHearing)
            fOwnHearing->reset();
        fOnsetDetector.reset();
        fClickFilter.reset();
        fClickDetector.reset();
        std::fill(fRing.begin(), fRing.end(), Note {});
        fOut = Note {};
        fTime = 0;
        fEstimates = 0;
        fEnvelope = fHeldPeak = fRecent = fPeak = 0.0f;
        fFloor = 0.0003f;
        fHold = 0;
        fSounding = false;
        fLevels.fill(0.0f);
        fLevelPos = 0;
        fOn = fSteady = fClearNow = false;
        fNote = 0;
        fHz = fSteadyHz = 0.0;
        fClearest = 1.0f;
        fVelocity = 0.0f;
        fClearTime = fClickTime = fLastTrigger = -1000000;
        fEstimateTime = 0;
        fBeganTime = 0;
        fEndTime = -fRecentNote;
        fLikelyHops.fill(0);
        fUnheard = fNext = -1;
        fUnheardTime = 0;
        fNextSum = 0.0f;
        fPickPeak = fPickNeeded = fLate = 0.0f;
        fAwaitingPick = fBack = fPickedBefore = false;
    }

    // One input sample (the signal to track); returns the note at the output (fLookahead samples ago)
    const Note& process(float in)
    {
        ++fTime;
        followLevel(in);
        if (fOwnHearing)
            fOwnHearing->process(in, eager());
        // a click: a jump in the level, or in the level of the pick's click (high-passed), which stands out even while a
        // loud note rings. A pick, or a finger stopping the string: which, the network tells.
        bool clicked = fOnsetDetector.process(std::fabs(in));
        clicked = fClickDetector.process(std::fabs(fClickFilter.process(in))) || clicked;
        if (clicked)
        {
            fClickTime = fTime;
            fTracker.forget();
        }
        if (fTime - fClickTime < fRecentClick)
            fPickPeak = std::max(clicked ? 0.0f : fPickPeak, fEnvelope);
        fTracker.process(in);
        const bool estimated = fTracker.estimates() != fEstimates;
        fEstimates = fTracker.estimates();
        if (estimated)
            fEstimateTime = fTime;
        at(fTime) = Note { fOn, fSteadyHz, fEnvelope, false, fVelocity, isBack(), fLate };

        if (!fSounding)
        {
            if (fOn)
                end(fTime);
            fNext = -1;
        }
        else if (fOn && fEnvelope < kMuteDrop * fRecent && !heard())
        {
            end(fTime); // falling far faster than a ringing string does: muted
        }
        else if (estimated)
        {
            fLevels[static_cast<size_t>(fLevelPos)] = fEnvelope;
            fLevelPos = (fLevelPos + 1) % kLevels;
            if (fOn && fTime - fBeganTime > milliseconds(kMuteAgeMs) && fEnvelope < kMuteFall * fLevels[static_cast<size_t>(fLevelPos)]
                && shareAround(fNote) < kMuteHeard)
                end(fTime);
            if (!fOn)
                unheard();
            else if (fTracker.voiced())
                follow(fTracker.hz(), fTracker.aperiodicity());
        }
        if (hearing().fresh())
            hear();

        const Note& now = at(fTime);
        fOut = fLookahead > 0 ? at(fTime - fLookahead) : Note { fOn, fSteadyHz, fEnvelope, now.onset, fVelocity, isBack(), fLate };
        if (fOut.hz <= 0.0)
            fOut.hz = fSteadyHz;
        return fOut;
    }

    const Note& note() const { return fOut; }

    // The playing note's pitch as the last estimate had it, clear or not (the pitch reported holds back from unclear
    // ones); no lookahead
    double trackedHz() const { return fHz; }

    // A note is playing and its pitch is clear right now, or it's an old one the network hears a harmonic of: one note, not
    // a chord (for the poly note finder)
    bool clear() const { return fOn && (fClearNow || fOvertoneHeld); }

    // A note may be about to start: just after a click, or one is likely but not yet sure (for NoteHearing::process())
    bool eager() const { return fNext >= 0 || fTime - fClickTime < milliseconds(kEagerMs); }

private:
    // The network's say (NoteHearing's shares: how sure it is of each note, or of none, 1 together)
    static constexpr float kLikely = 0.5f;    // a note this likely, and likelier than the playing one,
    static constexpr float kSure = 0.9f;      // plays once its shares, hop after hop, come to this
    static constexpr float kSurePeek = 0.85f; // half a hop early it must be this likely as well: the two look at nearly the same
    static constexpr double kEagerMs = 45.0;  // for this long after a click it looks half a hop early
    static constexpr float kEarly = 0.1f;     // with lookahead it starts where it was first this likely,
    static constexpr double kEarlyMs = 10.0;  // or at a click up to this long before
    static constexpr float kGone = 0.5f;      // none this likely: the note ends,
    static constexpr float kHoldsClear = 0.1f; // unless it had a pitch this clear (its aperiodicity)
    static constexpr double kHoldsMs = 20.0;   // in its last few estimates
    static constexpr float kHeard = 0.7f;     // it hears the playing note, whatever the level does
    // A long note's harmonics
    static constexpr double kOvertoneMs = 1000.0;  // a note this long after its last pick
    static constexpr float kOvertonePick = -2.0f; // doesn't give way to its harmonic without a pick (a logit) or a click,
    static constexpr float kOvertoneRise = 1.2f;  // or the level rising this much over the last 60 ms'
    // The level
    static constexpr float kMinGate = 0.0015f; // about -56 dBFS
    static constexpr float kFaint = 0.004f;    // under -48 dBFS a note starts only with a pick this sure (a logit),
    static constexpr float kFaintPicked = 0.0f; // or a clear pitch
    static constexpr float kFloorGate = 4.0f;  // a note starts 12 dB over the noise floor
    static constexpr float kPeakGate = 0.003f; // and ends 50 dB under its peak,
    static constexpr float kMuteDrop = 0.1f;   // or 20 dB under the recent level,
    static constexpr float kMuteFall = 0.35f;  // or 9 dB under its level 64 ms before,
    static constexpr double kMuteAgeMs = 80.0; // once it's this old,
    static constexpr float kMuteHeard = 0.4f;  // and the network is less sure of it than this
    // The pitch (the estimates' aperiodicity: 0 for a pure tone)
    static constexpr float kSingle = 0.08f;       // clearer than this, it's one note alone (clear())
    static constexpr float kSteady = 0.02f;       // the reported pitch follows estimates clearer than this,
    static constexpr float kNearClearest = 1.5f;  // or within this of the note's clearest lately,
    static constexpr float kClearestRise = 1.03f; // which creeps up this much an estimate,
    static constexpr float kClearestStep = 0.0005f;
    static constexpr float kDoubtful = 0.1f;      // or than this while the note is young
    static constexpr float kBending = 0.3f;       // over half a semitone off, with the next semitone this likely
    static constexpr float kUnheardClear = 0.05f; // a pitch clearer than this,
    static constexpr double kUnheardMs = 60.0;    // for this long, while the network hears nothing: a note too
    static constexpr int kHighest = NoteHearing::kNotes + 1; // (up to F#6)
    // The picks (how sure the network is that a note was picked in the last 40 ms: a logit)
    static constexpr float kPicked = -2.0f;     // a new note was, surer than this: most are
    static constexpr float kPickedAgain = 3.0f; // the playing one was, or the last one back after a moment, surer than this
    static constexpr float kNotPicked = -1.0f;  // and it was under this since the last
    static constexpr double kBackMs = 50.0;     // Note::back
    static constexpr double kLatePickMs = 40.0; // it may hear a note's pick this long after the note started
    static constexpr double kPickGapMs = 45.0;  // a held note's picks are at least this far apart (16ths at 330 bpm)

    Note& at(int64_t time)
    {
        const auto size = static_cast<int64_t>(fRing.size());
        return fRing[static_cast<size_t>(((time % size) + size) % size)]; // (time is negative at the start)
    }

    void followLevel(float in)
    {
        const float a = std::fabs(in);
        // hold for a period of the note (or 15 ms), so the level doesn't ripple between the wave's peaks
        const int hold = fOn && fHz > 0.0 ? static_cast<int>(1.2 * fSampleRate / fHz) : fDefaultHold;
        if (a > fEnvelope)
        {
            fEnvelope += (a - fEnvelope) * fAttack;
            fHold = hold;
            fHeldPeak = 0.0f;
        }
        else
        {
            // then it falls fast, down to the highest peak since: a decaying note's next peak is a little under the
            // held level, so it never restarted the hold, and the level fell away between a low note's peaks (a bass's
            // open A, 36 ms apart: it read as a mute)
            fHeldPeak = std::max(fHeldPeak, a);
            if (fHold > 0)
            {
                --fHold;
            }
            else if (fEnvelope * fRelease <= fHeldPeak)
            {
                fEnvelope = std::max(fHeldPeak, fEnvelope * fRelease);
                fHold = hold;
                fHeldPeak = 0.0f;
            }
            else
            {
                fEnvelope *= fRelease;
            }
        }
        // the recent level: a slower follower, which a muted string's level falls far below
        fRecent = fEnvelope > fRecent ? fEnvelope : fRecent * fRecentRelease;
        // the noise floor: follows the level down quickly, and up only slowly, between notes
        if (fEnvelope < fFloor)
            fFloor += (fEnvelope - fFloor) * fFloorFall;
        else if (!fOn)
            fFloor = std::min(0.03f, fFloor * fFloorRise);

        const float open = std::max(kMinGate, kFloorGate * fFloor);
        if (fOn)
            fPeak = std::max(fPeak, fEnvelope);
        if (!fSounding)
            fSounding = fEnvelope > open;
        else if (fEnvelope < std::max(0.5f * open, fOn ? kPeakGate * fPeak : 0.0f))
            fSounding = false;
    }

    // No note plays: one the network doesn't know (a sound that's no guitar's, a note over the highest it was shown), its
    // pitch very clear for a while, plays anyway
    void unheard()
    {
        const int n = fTracker.voiced() && fTracker.ownPeriod() && fTracker.aperiodicity() < kUnheardClear
                    ? static_cast<int>(std::lround(noteOf(fTracker.hz()))) : -1;
        if (n < 0 || n > kHighest || n != fUnheard)
        {
            fUnheard = n;
            fUnheardTime = fTime;
        }
        else if (fTime - fUnheardTime >= milliseconds(kUnheardMs))
        {
            play(n);
        }
    }

    // A clear pitch found while a note plays: the note's, if it's near
    void follow(double hz, float aperiodicity)
    {
        fClearNow = false;
        const double off = noteOf(hz) - fNote;
        if (std::fabs(off) > 1.0)
        {
            // (an old note's octave or twelfth, clear: what's left of it rings on)
            if (aperiodicity < kHoldsClear && fTime - fBeganTime > milliseconds(kOvertoneMs) && harmonicOf(static_cast<int>(std::lround(noteOf(hz))), fNote))
                fClearTime = fTime;
            return;
        }
        fClearNow = fTracker.ownPeriod() && aperiodicity < kSingle;
        fClearTime = aperiodicity < kHoldsClear ? fTime : fClearTime;
        fHz = hz;
        // (the pitch reported is the last clear estimate's; until the note has had one, the last one's; or one nearly as
        // clear as its clearest lately: a note that stays less clear is followed again within a few hundred ms)
        fClearest = std::min(aperiodicity, fClearest * kClearestRise + kClearestStep);
        const bool steady = aperiodicity < std::max(kSteady, kNearClearest * fClearest)
                         || (fTime - fBeganTime < fSettleTime && aperiodicity < kDoubtful);
        // (over half a semitone from the note, where the network doesn't hear the next one coming: not a bend but a string
        // picked hard, sharp for a moment, or one being stopped)
        const bool far = std::fabs(off) >= 0.5 && shareOf(fNote + (off > 0.0 ? 1 : -1)) < kBending;
        if ((steady || !fSteady) && !far)
            fSteadyHz = hz;
        fSteady = fSteady || steady;
    }

    // The network's hearing, a hop (5.3 ms) at a time: which note plays
    void hear()
    {
        const NoteHearing& h = hearing();
        const int lead = h.lead();
        if (h.peeking())
        {
            peek(lead);
            return;
        }
        for (int n = 0; n < NoteHearing::kNotes; ++n)
            fLikelyHops[static_cast<size_t>(n)] = h.share(n) > kEarly ? fLikelyHops[static_cast<size_t>(n)] + 1 : 0;
        fPickedBefore = fPickedBefore && !(fOn && onsetOf(fNote) < kNotPicked);
        if (fOn && lead == fNote)
        {
            fOvertoneHeld = false;
            fNext = -1;
            pickedAgain();
            return;
        }
        const float share = h.share(lead);
        fOvertoneHeld = fOn && share > kLikely && overtone(lead);
        if (fSounding && share > kLikely && !faint(lead) && !fOvertoneHeld)
        {
            if (lead != fNext)
                fNextSum = 0.0f;
            fNext = lead;
            fNextSum += share;
            if (fNextSum >= kSure && static_cast<int64_t>(fLikelyHops[static_cast<size_t>(lead)]) * h.hopSamples() >= fPickHold)
            {
                play(lead);
                return;
            }
        }
        else
        {
            fNext = -1;
        }
        if (fOn && h.none() > kGone && fEstimateTime - fClearTime > milliseconds(kHoldsMs))
            end(fTime);
        else
            pickedAgain();
    }

    // Half a hop early: a note may start or be picked again, but nothing ends and no time is counted
    void peek(int lead)
    {
        if (fOn && lead == fNote)
        {
            pickedAgain();
            return;
        }
        const float share = hearing().share(lead);
        if (fSounding && share > kSurePeek && !faint(lead) && !overtone(lead) && share + (lead == fNext ? fNextSum : 0.0f) >= kSure
            && static_cast<int64_t>(fLikelyHops[static_cast<size_t>(lead)]) * hearing().hopSamples() >= fPickHold)
            play(lead);
    }

    // Out of silence, very quiet, with no pick surely heard and no clear pitch: the strings brushed, not a note
    bool faint(int n) const
    {
        return !fOn && fEnvelope < kFaint && onsetOf(n) < kFaintPicked
            && !(fTracker.voiced() && fTracker.aperiodicity() < kDoubtful && std::fabs(noteOf(fTracker.hz()) - n) < 1.0);
    }

    // The network hears a harmonic of a note long held, with no pick and no swell: that note, its fundamental dying away
    bool overtone(int n) const
    {
        if (!fOn || fTime - std::max(fBeganTime, fLastTrigger) < milliseconds(kOvertoneMs)
            || onsetOf(n) > kOvertonePick || fTime - fClickTime < fRecentClick
            || fEnvelope > kOvertoneRise * recentLevel(kLevels - 1))
            return false;
        return harmonicOf(n, fNote);
    }

    static bool harmonicOf(int n, int of) { return n - of == 12 || n - of == 19 || n - of == 24; }

    // The pitch of a note the network hears: the pitch tracker's if it found one there
    double pitchFor(int n) const
    {
        if (fTracker.voiced() && std::fabs(noteOf(fTracker.hz()) - n) < 0.5)
            return fTracker.hz();
        const double centre = 440.0 * std::exp2((NoteHearing::kFirstNote + n - 69) / 12.0), found = n < NoteHearing::kNotes ? hearing().pitchOf(n) : 0.0;
        return found > 0.0 && std::fabs(noteOf(found) - n) < 0.5 ? found : centre;
    }

    static double noteOf(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0) - NoteHearing::kFirstNote; }
    // How sure the network is of a note, of one or its neighbours, and of a pick of it (which may be over its highest)
    float shareOf(int n) const { return n >= 0 && n < NoteHearing::kNotes ? hearing().share(n) : 0.0f; }
    float shareAround(int n) const { return n < NoteHearing::kNotes ? hearing().shareAround(n) : 0.0f; }
    float onsetOf(int n) const { return n < NoteHearing::kNotes ? hearing().onset(n) : -20.0f; }
    // The network hears the playing note
    bool heard() const { return fOn && shareAround(fNote) > kHeard; }
    const NoteHearing& hearing() const { return fGiven ? *fGiven : *fOwnHearing; }

    // The highest level of the last few estimates (4 ms each)
    float recentLevel(int count) const
    {
        float level = 0.0f;
        for (int k = 1; k <= count; ++k)
            level = std::max(level, fLevels[static_cast<size_t>((fLevelPos - k + kLevels) % kLevels)]);
        return level;
    }

    // From one time to another, ms (0 if it's the other way round)
    float since(int64_t from, int64_t to) const { return static_cast<float>(1000.0 * static_cast<double>(std::max<int64_t>(0, to - from)) / fSampleRate); }
    int64_t milliseconds(double ms) const { return static_cast<int64_t>(0.001 * ms * fSampleRate); }

    // The note was picked: Note::onset, which what plays once a note (a sampler, a drum) goes by
    void trigger(int64_t t)
    {
        if (fTime - fClickTime < fRecentClick)
            fLate = since(fClickTime, t);
        at(t).onset = true;
        for (int64_t k = t; k <= fTime; ++k)
        {
            at(k).velocity = fVelocity;
            at(k).back = false;
            at(k).late = fLate;
        }
        fLastTrigger = fTime;
        fAwaitingPick = fBack = false;
    }

    bool isBack() const { return fOn && fBack && fTime - fBeganTime < milliseconds(kBackMs); }

    // The playing note picked again, or its pick heard moments after it started
    void pickedAgain()
    {
        if (!fOn)
            return;
        const float onset = onsetOf(fNote);
        if (fAwaitingPick)
        {
            if (fTime - fBeganTime > milliseconds(kLatePickMs))
                fAwaitingPick = false;
            else if (onset > fPickNeeded)
            {
                fVelocity = std::max(fVelocity, fEnvelope);
                trigger(std::max(fBeganTime, fTime - fLookahead));
                fPickedBefore = true;
            }
            return;
        }
        if (!fPickedBefore && onset > kPickedAgain && fTime - fLastTrigger > milliseconds(kPickGapMs))
        {
            const bool click = fTime - fClickTime < fRecentClick;
            fVelocity = click ? std::max(fPickPeak, fEnvelope) : fEnvelope;
            trigger(std::max({ click ? fClickTime : fTime, fBeganTime, fTime - fLookahead }));
            fPickedBefore = true;
        }
    }

    // The network's note plays from here on
    void play(int n)
    {
        const double hz = pitchFor(n);
        const float onset = onsetOf(n);
        fNext = -1;
        const bool click = fTime - fClickTime < fRecentClick;
        // (a semitone from the playing note with no pick: that note bent)
        const bool bent = fOn && std::abs(n - fNote) == 1 && onset < kPicked && !click;
        const bool again = !fOn && n == fNote && fTime - fEndTime < fRecentNote;
        fNote = n;
        fHz = fSteadyHz = hz;
        fSteady = false;
        fClearest = 1.0f;
        if (bent)
            return;
        const int64_t first = fTime - (n < NoteHearing::kNotes ? static_cast<int64_t>(fLikelyHops[static_cast<size_t>(n)]) * hearing().hopSamples() : 0);
        const int64_t begin = std::clamp<int64_t>(click ? std::clamp(fClickTime, first - milliseconds(kEarlyMs), first) : first, fTime - fLookahead, fTime);
        fOn = true;
        fBeganTime = fTime;
        fPeak = fEnvelope;
        fVelocity = click ? std::max(fPickPeak, fEnvelope) : fEnvelope;
        fLate = since(click ? fClickTime : first, begin);
        for (int64_t t = begin; t <= fTime; ++t)
            at(t) = Note { true, fHz, at(t).envelope, false, fVelocity, again, fLate };
        fPickNeeded = again ? kPickedAgain : kPicked;
        fAwaitingPick = true;
        fPickedBefore = false;
        fBack = again;
        if (onset > fPickNeeded)
        {
            trigger(begin);
            fPickedBefore = true;
        }
    }

    // Ends the note from `from` (back to at most the lookahead)
    void end(int64_t from)
    {
        fOn = false;
        fClearNow = false;
        fEndTime = fTime;
        for (int64_t t = std::max(from, fTime - fLookahead + 1); t <= fTime; ++t)
            at(t).on = false;
    }

    double fSampleRate = 48000.0;
    PitchTracker fTracker;
    const NoteHearing* fGiven = nullptr;
    std::unique_ptr<NoteHearing> fOwnHearing;
    OnsetDetector fOnsetDetector, fClickDetector;
    Biquad fClickFilter;
    std::vector<Note> fRing;
    Note fOut;
    int fLookahead = 0;
    double fLookaheadMs = 0.0;
    float fPickMs = 0.0f;
    int64_t fPickHold = 0;
    int64_t fTime = 0;
    uint32_t fEstimates = 0;

    // the level
    float fAttack = 1.0f, fRelease = 0.99f, fRecentRelease = 0.999f, fFloorFall = 0.001f, fFloorRise = 1.0f;
    float fEnvelope = 0.0f, fHeldPeak = 0.0f, fRecent = 0.0f, fFloor = 0.0003f, fPeak = 0.0f;
    int fHold = 0, fDefaultHold = 720;
    bool fSounding = false;
    static constexpr int kLevels = 16; // 64 ms of estimates
    std::array<float, kLevels> fLevels {};
    int fLevelPos = 0;

    // the note
    bool fOn = false;
    int fNote = 0;          // the network's (NoteHearing's numbering)
    double fHz = 0.0;       // its pitch as last found
    double fSteadyHz = 0.0; // the pitch reported: the last clear estimate's
    bool fSteady = false;   // ... once the note has had one
    float fClearest = 1.0f; // the clearest of its estimates lately (their aperiodicity; it creeps up)
    bool fClearNow = false;
    int64_t fClearTime = -1000000;
    bool fOvertoneHeld = false; // the network hears a harmonic of the playing note, which goes on (overtone())
    int64_t fEstimateTime = 0; // the last estimate's (none come once the level is under the pitch tracker's gate)
    int64_t fBeganTime = 0, fEndTime = 0, fSettleTime = 2880, fRecentNote = 7200;
    float fVelocity = 0.0f;
    std::array<int, NoteHearing::kNotes> fLikelyHops {}; // how many hops in a row each note has been likely at all
    int fUnheard = -1;      // the note only the pitch tracker finds, and since when
    int64_t fUnheardTime = 0;
    int fNext = -1;         // the note that may be next, and its shares together
    float fNextSum = 0.0f;
    // its picks
    int64_t fClickTime = -1000000, fRecentClick = 2880, fLastTrigger = -1000000;
    float fPickPeak = 0.0f, fPickNeeded = 0.0f, fLate = 0.0f;
    bool fAwaitingPick = false, fBack = false, fPickedBefore = false;
};

} // namespace lunarrig
