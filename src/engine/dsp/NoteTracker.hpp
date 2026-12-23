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

// Turns the pitch tracker's estimates into notes for the synths and pitch pedals: when a note starts, at which
// pitch, and when it ends.
// - The level is a peak follower that holds for a period and then falls fast, so a muted string ends its note
//   within a few ms (the tracker's own follower releases over 80 ms, so notes ran on past every mute).
// - A note starts at a pitch two estimates in a row agree on (about 4 ms apart), with a clear pitch; once it plays,
//   less clear estimates near its pitch still follow it (bends, vibrato, the decay). A doubtful new pitch needs a
//   third estimate: a less clear one (without a pick), or one at a harmonic or subharmonic of the note before or
//   over an octave from it (what the tracker finds while a pick or a finger stops the string: the chirps). A new
//   note without a pick also needs the level not to be falling away (at least half the last 32 ms' peak: else the
//   string is being stopped). Other pitches that never agree end the note after four estimates. A note ends when
//   the level falls back to the noise floor (followed, so hum doesn't hold notes on) or well below the note's
//   peak, or when no clear pitch has been found for 35 ms (palm mutes, scrapes).
// - A new pick (OnsetDetector, confirmed by the level rising after it: a mute clicks too) ends the note before it,
//   so the old pitch doesn't run into the new note; a pitch
//   change without a pick (hammer-ons, slides) moves the note once its new pitch is confirmed.
// - A note picked over and over (picked again within two semitones of its pitch, within 250 ms) plays on through
//   its next picks, each a fresh start (Note::onset) for what plays it: its pitch can't be found again between the
//   picks of a tremolo, a low string's not even once (owner's recordings, 2026-11-09).
// - A mute without a click: the level 9 dB under where it was 64 ms before, once the note is 80 ms old (a string
//   rings down a few dB a second; a finger stops it in 50 to 100 ms, its pitch rising meanwhile, which used to play as
//   a run of semitones). And a note an octave or more below the playing one, without a pick, only while the level
//   holds (a string being stopped falls away at twice its period for a moment).
// - A low note being repeated starts up to 2 semitones sharp at each pick: for 80 ms after the pick that pitch doesn't
//   take over, and the note coming back without a pick is still the repeated one (owner's recordings, 2026-11-12).
// - A note held 500 ms and decayed 6 dB plays on through estimates near its octave or two octaves, with no pick and
//   no swell: its harmonics, once its fundamental has died away (a bass's low B after seven seconds).
// - The pitch reported is the last clear estimate's (owner's recordings, 2026-11-17: at each pick of a repeated low
//   note the estimates read up to a semitone flat for 20-50 ms, and a string being stopped slid a semitone or two as
//   it died, each a wrong note for a moment). The note is still followed by every estimate near it; only what's
//   reported holds back, until an estimate is clear again (aperiodicity under 0.02, or within 1.5 times the note's
//   clearest lately, which creeps up, so a note that stays less clear is followed again within a few hundred ms).
//   In a new note's first 60 ms all but the doubtful estimates count: a string picked hard starts sharp and settles.
// - A click in a repeated low note waits a period of that note more before it's called a mute: the 3 ms average
//   level it is judged by ripples with the note's own wave, and every other pick of a tremolo read as a mute.
// - A new note without a pick is judged against the last 60 ms' level, not 32 ms' (a string being stopped falls
//   steadily, and its sliding pitch started notes), unless it's the note that plays or just ended coming back, a
//   pick was heard in the last 150 ms, or its pitch is very clear (a pull-off).
// - Pick scrapes (owner's recordings, 2026-11-17): a pick touching the string before it plucks it rings the string
//   for 10 to 70 ms, a clear pitch, often octaves up, at a tenth of the note's level, and played as a blip before the
//   note. A picked note found while none plays (not the last one coming back) under 15% of the picked notes' level
//   lately must hold its pitch 40 ms first. (Not without a pick: a decayed note found again after a wrong pitch; not
//   over 15%: a palm-muted chug among brighter ones.) And the level doubling within two estimates while a note plays is
//   a pick too: the click detectors rest 60 ms after the scrape's click, so the real pick went unheard and the
//   scrape's note played on through it.
// - The Pick Filter: a new note must also hold its pitch for that long before it sounds.
// - Lookahead (optional, up to kMaxLookaheadMs): the output is that much behind the input, and the block delays
//   its audio to match (reporting the latency). Each note then starts back at its pick, at the pitch found
//   after it, so notes start on time without the pick's unsteady pitch, and pick-filter waits cost nothing.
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
        fUnvoicedLimit = static_cast<int64_t>(0.035 * sampleRate);
        fRecentNote = static_cast<int64_t>(0.15 * sampleRate);
        fPickHoldUp = static_cast<int64_t>(0.012 * sampleRate);
        fMaxClickWait = static_cast<int64_t>(0.045 * sampleRate);
        fSettleTime = static_cast<int64_t>(0.06 * sampleRate);
        fMuteAge = static_cast<int64_t>(0.08 * sampleRate);
        fRepeatGap = static_cast<int64_t>(0.25 * sampleRate);
        fRepeatHold = static_cast<int64_t>(0.15 * sampleRate);
        fSharpAttack = static_cast<int64_t>(0.08 * sampleRate);
        fOvertoneAge = static_cast<int64_t>(0.5 * sampleRate);
        fAverageCoef = 1.0f - EnvelopeFollower::coef(sampleRate, 3.0);
        fClickFilter.setHighPass(sampleRate, 2000.0);
        fClickDetector.prepare(sampleRate);
        fClickDetector.setThreshold(0.002f);
        fDefaultHold = static_cast<int>(0.015 * sampleRate);
        fLoudAge = static_cast<int64_t>(0.08 * sampleRate);
        fFaintHold = static_cast<int64_t>(kFaintHoldMs * 0.001 * sampleRate);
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

    // Whether a jump in the level while a note plays counts as a pick (it does by default). The poly note finder turns
    // it off for its own tracker: its chord notes are let in the moment the single note ends.
    void setSurgePicks(bool on) { fSurgePicks = on; }

    void reset()
    {
        fTracker.reset();
        if (fOwnHearing)
            fOwnHearing->reset();
        fHeard = -1;
        fHeardRun = 0;
        fOnsetDetector.reset();
        fClickFilter.reset();
        fClickDetector.reset();
        fMisses = 0;
        fEstimates = 0;
        fClickTime = -1;
        fClickWait = 0;
        fLastTrigger = -1000000;
        fPickNeeded = 0.0f;
        fAwaitingPick = fBack = false;
        fAverage = 0.0f;
        std::fill(fRing.begin(), fRing.end(), Note {});
        fTime = 0;
        fEnvelope = 0.0f;
        fHold = 0;
        fHeldPeak = 0.0f;
        fFloor = 0.0003f;
        fOn = false;
        fSounding = false;
        fHz = fSteadyHz = 0.0;
        fPeak = 0.0f;
        fRecent = 0.0f;
        fMuted = false;
        fCandidate = Candidate {};
        fPickPending = false;
        fRepeating = fHeldThrough = false;
        fRepeatHz = 0.0;
        fOvertoneHeld = false;
        fLastPick = 0;
        fStartTime = fBeganTime = 0;
        fPickPeak = fVelocity = 0.0f;
        fPickTime = 0;
        fLastVoiced = 0;
        fEndTime = -fRecentNote;
        fLevels.fill(0.0f);
        fLevelPos = 0;
        fLoud = fBeganLevel = 0.0f;
        fPicked = false;
        fOut = Note {};
    }

    // One input sample (the signal to track); returns the note at the output (fLookahead samples ago)
    const Note& process(float in)
    {
        ++fTime;
        followLevel(in);
        if (fOwnHearing)
            fOwnHearing->process(in);
        // a pick: a jump in the level, or in the level of the pick's click (high-passed), which stands out even
        // while a loud note rings
        bool clicked = fOnsetDetector.process(std::fabs(in));
        clicked = fClickDetector.process(std::fabs(fClickFilter.process(in))) || clicked;
        // (the detectors rest 60 ms after a click, so a pick that soon after another click, the pick touching the
        // string first, went unheard, and the note found in between played on through the attack: the level
        // jumping to several times what it was two estimates ago is a pick too)
        if (fSurgePicks && !clicked && fOn && fClickTime < 0 && fEnvelope > kSurge * fLevels[static_cast<size_t>((fLevelPos - 2 + kLevels) % kLevels)]
            && fEnvelope > kSurge * fLevels[static_cast<size_t>((fLevelPos - 1 + kLevels) % kLevels)])
            clicked = true;
        // A click ends the note at once, but it's only a pick (that may start one) once the level rises after it,
        // or holds up: a mute clicks too, and then the level falls (and its tail mustn't start a note)
        if (clicked && fClickTime < 0)
        {
            fClickTime = fTime;
            fClickLevel = fAverage;
            fClickPeak = fEnvelope;
            // (the average level ripples with a low note's own wave: whether it fell is judged over a period of the
            // note the click came in)
            fClickWait = fOn && fRepeating && fHz > 0.0 ? std::min(static_cast<int64_t>(fSampleRate / fHz), fMaxClickWait) : 0;
            // (a note picked over and over, a tremolo, plays on through its picks: its pitch can't be found again
            // between them, a low one's not even once)
            if (fTime - fLastPick > fRepeatGap)
                fRepeating = false;
            fLastPick = fTime;
            if (fOn && fRepeating)
            {
                fHeldThrough = true;
            }
            else
            {
                if (fOn)
                    end(fTime, EndReason::Pick);
                fTracker.forget();
            }
            fCandidate = Candidate {};
        }
        bool picked = false;
        if (fClickTime >= 0)
        {
            const int64_t since = fTime - fClickTime;
            // (the average level, which a spike barely moves: the peak follower holds a mute's click for a while)
            // (past the first 12 ms, against the note's level before the click as well: the click may have come in
            // a trough of the wave, and then hum's ripple alone would pass for the note ringing on)
            const float held = since > fPickHoldUp ? std::max(fClickLevel, kClickPeakShare * fClickPeak) : fClickLevel;
            if (fAverage > kPickRise * fClickLevel || (since >= fPickHoldUp && fAverage >= kPickHold * held))
            {
                picked = true;
            }
            else if (since >= fPickHoldUp + fClickWait)
            {
                fClickTime = -1; // the level fell: a mute
                fMuted = true;
                fMuteLevel = fAverage;
                if (fOn && fHeldThrough && !heard())
                    end(fTime, EndReason::Mute);
                fHeldThrough = false;
            }
        }
        fTracker.process(in);
        const bool estimated = fTracker.estimates() != fEstimates;
        fEstimates = fTracker.estimates();

        Note& now = at(fTime);
        now = Note { fOn, fSteadyHz, fEnvelope, false, fVelocity, isBack() };
        if (fPickPending)
            fPickPeak = std::max(fPickPeak, fEnvelope);

        if (picked)
        {
            fPickPending = true;
            fPickTime = fClickTime;
            fClickTime = -1;
            fPickPeak = std::max(fClickLevel, fEnvelope);
            fMuted = false;
            if (fOn && fHeldThrough)
            {
                // the note played on through this pick: it starts afresh there, for what plays it
                fVelocity = fPickPeak;
                const int64_t from = std::max(fPickTime, fTime - fLookahead);
                for (int64_t t = from; t <= fTime; ++t)
                    at(t).velocity = fVelocity;
                if (fTime - fLastTrigger > milliseconds(kPickGapMs)) // (noise jumping about at -60 dB fired 22 in 90 ms)
                    trigger(from);
                fPeak = fEnvelope;
                fStartTime = fTime;
            }
        }
        // how loud the picked notes are lately (each counts half: one bright note doesn't make the rest faint)
        if (fOn && fPicked && fTime - fBeganTime == fLoudAge)
            fLoud = fLoud <= 0.0f ? fBeganLevel : 0.5f * (fLoud + fBeganLevel);
        if (fOn && fEnvelope < kMuteDrop * fRecent && !heard())
        {
            // falling far faster than a ringing string does: muted. Its tail mustn't start a note again.
            end(fTime, EndReason::Mute);
            fMuted = true;
            fMuteLevel = fAverage;
        }
        else if (fMuted && fAverage > 2.0f * fMuteLevel)
        {
            fMuted = false; // swelling back (a volume swell, a note from another string)
        }
        if (!fSounding)
        {
            if (fOn)
                end(fTime, EndReason::Gate);
            fCandidate = Candidate {};
            fPickPending = false;
            fMuted = false;
        }
        else if (estimated)
        {
            estimate(fTracker.voiced() ? fTracker.hz() : 0.0, fTracker.aperiodicity());
        }
        if (hearing().fresh())
        {
            hear();
            hearPick();
        }

        fOut = at(fTime - fLookahead);
        if (fLookahead == 0)
            fOut = Note { fOn, fSteadyHz, fEnvelope, now.onset, fVelocity, isBack() };
        if (fOut.hz <= 0.0)
            fOut.hz = fSteadyHz;
        return fOut;
    }

    const Note& note() const { return fOut; }

    // The playing note's pitch as the last estimate had it, clear or not (the pitch reported holds back from unclear
    // ones); no lookahead
    double trackedHz() const { return fHz; }

    // A note is playing and its pitch is clear right now: one note, not a chord (for the poly note finder)
    // (or held through its own harmonic's period: overtone())
    bool clear() const
    {
        return fOn && (fOvertoneHeld || (fTracker.voiced() && fTracker.ownPeriod() && fTracker.aperiodicity() < kSingle));
    }

    // A low note is playing that is being picked over and over (a tremolo), its own period with a fairly clean pitch:
    // one note, though not clear() between the picks (for the poly note finder: the 7-string's A1 picked fast grew
    // chords out of its harmonics). Not over 200 Hz, nor less clean: a triad strummed over and over on the high
    // strings reads as its top note repeated.
    bool repeating() const
    {
        return fOn && fRepeating && fHz < kRepeatSingleHz && fTracker.ownPeriod() && fTracker.voiced()
            && fTracker.aperiodicity() < kRepeatSingle;
    }

    // Why the last note ended (for tests)
    enum class EndReason { None, Pick, Mute, Gate, Unclear, OtherPitch };
    EndReason endReason() const { return fEndReason; }

private:
    struct Candidate {
        double hz = 0.0;
        int count = 0;
        int64_t start = 0;
        float clarity = 0.0f; // the least clear estimate's aperiodicity
    };

    static constexpr float kClear = 0.3f;     // aperiodicity a new note needs
    static constexpr float kSingle = 0.08f;   // ... and under this it's one note alone
    static constexpr float kMinGate = 0.0015f; // about -56 dBFS
    static constexpr float kFloorGate = 4.0f;  // a note starts 12 dB over the noise floor
    static constexpr float kPeakGate = 0.003f; // and ends 50 dB under its peak
    static constexpr float kMuteDrop = 0.1f;   // or 20 dB under the recent level (a mute)
    static constexpr double kRepeatWidth = 2.0; // semitones: a note picked again within this of its pitch is repeated (a
                                                // low string picked hard starts over a semitone sharp)
    static constexpr double kSharpAttackHz = 120.0; // a repeated note under this starts up to 2 semitones sharp at each
                                                    // pick (a bass's E1 read F#1 and G1 for 40-80 ms)
    static constexpr double kRepeatSingleHz = 200.0; // a repeated note under this, its pitch cleaner than
    static constexpr float kRepeatSingle = 0.12f;    // this, is one note alone (repeating())
    static constexpr double kOvertoneWidth = 1.5;    // semitones around an octave or two over a long-held note,
    static constexpr float kOvertoneRise = 1.1f;     // with the level not rising over this share of the last 32 ms',
    static constexpr float kOvertoneDecay = 0.5f;    // and 6 dB or more under its peak: its harmonics (overtone())
    static constexpr float kMuteFall = 0.35f;  // or 9 dB under its level 64 ms before, once it's 80 ms old (a mute)
    static constexpr int kMaxMisses = 4;       // other pitches in a row that end the note without a new one
    static constexpr float kDoubtful = 0.1f;   // a new note less clear than this needs another estimate,
    static constexpr double kHarmonicWidth = 0.4; // and so does one this near (semitones) a harmonic or subharmonic
    static constexpr double kFarJump = 12.5;   // of the note before, or this far from it
    static constexpr float kLegatoLevel = 0.5f; // a new note without a pick needs the level over this share of the
                                                // last 32 ms' (the string isn't being stopped)
    static constexpr double kSameWidth = 1.0;   // semitones from the last note: that note coming back
    static constexpr float kPullOffClear = 0.05f; // a pitch clearer than this may come at half the last 32 ms' level
    static constexpr float kSteady = 0.02f;       // the reported pitch follows estimates clearer than this,
    static constexpr float kNearClearest = 1.5f;  // or within this of the note's clearest lately,
    static constexpr float kClearestRise = 1.03f; // which creeps up this much an estimate
    static constexpr float kClearestStep = 0.0005f;
    static constexpr float kBelowLevel = 0.8f;  // ... one an octave or more below, over this share of 64 ms before
    static constexpr float kPickRise = 1.25f;  // a click is a pick once the level rises this much,
    static constexpr float kClickPeakShare = 0.5f; // a wave's average level at its crests, against its peaks
    static constexpr float kPickHold = 0.3f;   // or once it has held over this share of its level for 12 ms
    static constexpr float kFaint = 0.15f;    // a picked note under this share of the picked notes' level lately
    static constexpr double kFaintHoldMs = 40.0; // must hold its pitch this long (a pick touching the string)
    static constexpr float kSurge = 2.0f;     // the level jumping this much in two estimates is a pick the detectors missed
    // The note network's say (NoteHearing's shares: how sure it is of each note, or of none, 1 together)
    static constexpr float kAgrees = 0.8f;     // it hears the tracker's new pitch: that note starts sooner,
    static constexpr int kAgreedEstimates = 3; // after this many estimates
    static constexpr float kRefuses = 0.2f;    // it hears little there, though it's sure of what it does hear
    static constexpr float kDecided = 0.7f;    // (this sure): no note starts
    static constexpr float kHeard = 0.5f;      // it hears a note the tracker hasn't found, this surely
    static constexpr float kHeardOver = 1.5f;  // and this much more than the one playing: that starts too,
    static constexpr float kHeardAlone = 0.9f; // surer still where the tracker finds no pitch,
    static constexpr float kHeardOnset = -5.0f; // with a chance that it was picked lately (a logit)
    static constexpr float kHeardLevel = 0.7f; // and without a pick the level over this share of the last 60 ms'
    static constexpr float kPickedAgain = 3.0f;  // how sure it is of a pick (a logit) for the last note to be picked again
    static constexpr double kBackWidth = 0.8;    // semitones from the last note: that note again, not its neighbour
    static constexpr double kBackMs = 50.0;      // Note::back
    static constexpr double kLatePickMs = 40.0;  // it may hear a note's pick this long after the note started
    static constexpr double kPickGapMs = 45.0;   // a held note's picks are at least this far apart (16ths at 330 bpm)
    static constexpr double kNewPickGapMs = 60.0; // and one only the network hears comes this long after the last
    static constexpr float kStillHeard = 0.7f; // it hears the playing note: an unclear pitch or a dip doesn't end that
    static constexpr float kDoubtedStep = 0.05f;  // the pitch reported doesn't follow an estimate less clear than this
    static constexpr float kDoubtedShare = 0.5f;  // to a semitone it hears less than half as surely as the one before
    static constexpr double kHumWidth = 0.2;  // semitones around 50 and 60 Hz where a new note needs a pick (G1 is
                                               // 0.37 under 50 Hz, A#1 and B1 0.5 around 60 Hz)

    Note& at(int64_t time)
    {
        const auto size = static_cast<int64_t>(fRing.size());
        return fRing[static_cast<size_t>(((time % size) + size) % size)]; // (time is negative at the start)
    }

    static double semitones(double a, double b) { return std::fabs(12.0 * std::log2(a / b)); }

    void followLevel(float in)
    {
        const float a = std::fabs(in);
        fAverage += (a - fAverage) * fAverageCoef;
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

    // One estimate: a pitch, or 0 for none
    void estimate(double hz, float aperiodicity)
    {
        // the level over the last few estimates (a string being stopped falls fast)
        fLevels[fLevelPos] = fEnvelope;
        fLevelPos = (fLevelPos + 1) % kLevels;
        // A string rings down a few dB a second; a finger stops it within 50 to 100 ms (a bass's slower), its pitch
        // rising meanwhile: the note ends once the level has fallen 9 dB in 64 ms, and its tail starts no other.
        // (not between a repeated note's picks: each pick stops the string for a moment)
        if (fOn && !holding() && fTime - fStartTime > fMuteAge && fEnvelope < kMuteFall * fLevels[fLevelPos] && !heard())
        {
            end(fTime, EndReason::Mute);
            fMuted = true;
            fMuteLevel = fAverage;
            return;
        }
        if (fOn && hz > 0.0 && semitones(hz, fHz) < 0.6)
        {
            // the playing note: follow it (bends, vibrato), even when it's less clear
            fHz = hz;
            // (the pitch reported is the last clear estimate's; until the note has had one, the last one's)
            // (or one nearly as clear as its clearest lately: a note that stays less clear is followed again
            // within a few hundred ms)
            fClearest = std::min(aperiodicity, fClearest * kClearestRise + kClearestStep);
            // (and in a new note's first 60 ms all but the doubtful ones: a string picked hard starts sharp and settles)
            const bool steady = aperiodicity < std::max(kSteady, kNearClearest * fClearest)
                             || (fTime - fBeganTime < fSettleTime && aperiodicity < kDoubtful);
            // (nor one the network hears as the semitone it was)
            const bool doubted = aperiodicity > kDoubtedStep && shareOf(hz) < kDoubtedShare * shareOf(fSteadyHz);
            if ((steady && !doubted) || !fSteady)
                fSteadyHz = hz;
            fSteady = fSteady || steady;
            fLastVoiced = fTime;
            fMisses = 0;
            fCandidate = Candidate {};
            if (fHeldThrough && aperiodicity <= kClear && fClickTime < 0)
            {
                fHeldThrough = false; // found again after the pick it played through: the same note
                fPickPending = false;
            }
            return;
        }
        if (fOn && hz > 0.0 && overtone(hz))
        {
            // within a semitone and a half of a long-held note's octave or two octaves, without a pick, the note decayed
            // and its level not rising: the tracker taking the note's harmonics for its period as its fundamental
            // dies away (owner's recordings, bass-sustain: a low B after seven seconds wobbled between A#1 and C2
            // every 12 ms, each a new note). The note plays on.
            fLastVoiced = fTime;
            fMisses = 0;
            fCandidate = Candidate {};
            fOvertoneHeld = true;
            return;
        }
        fOvertoneHeld = false;
        if (hz <= 0.0 || aperiodicity > kClear)
        {
            // no clear pitch (a chord, a scrape, the decay): the note plays on, for a while
            // (a low note's pitch takes two of its periods to come back after a pick or a slide)
            const int64_t limit = std::max(fUnvoicedLimit, static_cast<int64_t>(2.5 * fSampleRate / std::max(fHz, 20.0)));
            if (fOn && !holding() && fTime - fLastVoiced > limit && !heard())
                end(std::max(fTime - fLookahead, fLastVoiced), EndReason::Unclear);
            return;
        }
        // a clear, different pitch: a candidate for the next note
        if (fOn && ++fMisses == 1)
            fFirstMiss = fTime;
        // (what the note network makes of this pitch)
        const float share = shareAround(hz);
        const bool agreed = share > kAgrees && (fClickTime < 0 || onsetAround(hz) > 0.0f);
        const bool refused = share < kRefuses && hearing().none() + hearing().share(hearing().lead()) > kDecided;
        if (!fMuted || agreed)
        {
            if (fCandidate.count > 0 && semitones(hz, fCandidate.hz) < 0.5)
            {
                fCandidate.hz = hz;
                ++fCandidate.count;
                fCandidate.clarity = std::max(fCandidate.clarity, aperiodicity);
            }
            else
            {
                fCandidate = Candidate { hz, 1, fTime, aperiodicity };
            }
        }
        // (at the mains' 50 or 60 Hz, between the notes, a new note needs a pick: after an amp the hum is loud
        // enough to start notes in the silence, now that the tracker goes down to a bass's low B)
        const bool hum = !fPickPending && !fOn
                      && (semitones(fCandidate.hz, 50.0) < kHumWidth || semitones(fCandidate.hz, 60.0) < kHumWidth);
        // (an octave or more below the playing note, without a pick, only while the level holds: a string being
        // stopped by a finger falls away at twice its period for a moment)
        const bool below = fOn && !fPickPending && fCandidate.hz < 0.6 * fHz
                        && fEnvelope < kBelowLevel * fLevels[static_cast<size_t>(fLevelPos)];
        // (a low note being repeated, just picked again, read up to 2 semitones sharp: its pick, not a new note)
        const bool sharpAttack = fOn && fHeldThrough && fHz < kSharpAttackHz && fCandidate.hz > fHz
                              && semitones(fCandidate.hz, fHz) < kRepeatWidth && fTime - fLastPick < fSharpAttack;
        // (Without a pick the level is judged over the last 60 ms, not 32: a string being stopped falls steadily, its
        // pitch sliding, and each step of the slide started a note. Not for the note that plays or just ended coming
        // back at its pitch, soon after a pick whose first note was another, or a very clear pitch: a pull-off's
        // level drops by half at once and stays.)
        const bool same = (fHz > 0.0 && (fOn || fTime - fEndTime < fRecentNote) && semitones(fCandidate.hz, fHz) < kSameWidth)
                       || fTime - fPickTime < fRecentNote || fCandidate.clarity < kPullOffClear;
        // (A pick touching the string before it plucks it: the string rings for 10 to 70 ms in two short pieces, a
        // clear pitch, often octaves up, at a tenth of the note's level. A picked note far quieter than the picked
        // notes lately must hold its pitch that long first.)
        const bool held = fTime - fCandidate.start >= fFaintHold || !faint(fCandidate.hz);
        const bool sure = agreed && held && fCandidate.count >= kAgreedEstimates && fTime - fCandidate.start >= fPickHold;
        const bool confirmed = sure || (!refused && !fMuted && !sharpAttack && fCandidate.count >= needed() && fTime - fCandidate.start >= fPickHold
                            && held
                            && fClickTime < 0 && (fPickPending || fEnvelope >= kLegatoLevel * recentLevel(same ? 8 : kLevels - 1)) && !hum
                            && !below);
        if (confirmed && fClickTime >= 0)
            pickHeard();
        if (fOn && (confirmed || (fMisses >= kMaxMisses && !holding() && !heard())))
            end(fFirstMiss - static_cast<int64_t>(0.004 * fSampleRate), EndReason::OtherPitch);
        if (confirmed)
            start();
    }

    // A note at this pitch would be a faint one picked out of silence, not the last one back
    bool faint(double hz) const
    {
        const bool back = fHz > 0.0 && fTime - fEndTime < fRecentNote && semitones(hz, fHz) < kSameWidth;
        return !fOn && !back && (fPickPending || fClickTime >= 0) && fEnvelope < kFaint * fLoud;
    }

    // The network's hearing, a hop (5.3 ms) at a time: a note it has been sure of for a few hops is started when no clear
    // pitch gives it, and one it is sure has stopped ends
    void hear()
    {
        const NoteHearing& h = hearing();
        const int lead = h.lead();
        const double playing = fOn ? noteOf(fHz) : -10.0;
        const float mine = fOn ? shareAround(fHz) : h.none();
        const bool enough = h.share(lead) > kHeard && h.share(lead) > kHeardOver * mine;
        fHeardRun = enough ? (lead == fHeard ? fHeardRun + 1 : 1) : 0;
        fHeard = lead;
        if (!fSounding || !enough || (fOn && std::fabs(playing - lead) < 1.5))
            return;
        const float onset = h.onset(lead);
        if (fOn && clear() && onset < 0.0f)
            return;
        // (nor while a string is being stopped, its level falling, unless it hears a pick)
        if (onset < 0.0f && fEnvelope < kHeardLevel * recentLevel(kLevels - 1))
            return;
        // (nor one long since picked; and where the tracker finds no pitch at all, it must be surer)
        if (onset < kHeardOnset || (fTracker.hz() <= 0.0 && h.share(lead) < kHeardAlone))
            return;
        const double centre = 440.0 * std::exp2((NoteHearing::kFirstNote + lead - 69) / 12.0), found = h.pitchOf(lead);
        const int64_t held = static_cast<int64_t>(fHeardRun) * h.hopSamples();
        if (held < fPickHold || (held < fFaintHold && faint(centre)))
            return;
        fCandidate = Candidate { found > 0.0 && semitones(found, centre) < 0.5 ? found : centre, 1, fTime, kDoubtful };
        if (fClickTime >= 0)
            pickHeard();
        if (fOn)
            end(fTime, EndReason::OtherPitch);
        start();
    }

    // The network heard a note picked while the level hadn't yet told a pick from a mute: a pick
    void pickHeard()
    {
        fPickPending = true;
        fPickTime = fClickTime;
        fClickTime = -1;
        fPickPeak = std::max(fClickLevel, fEnvelope);
        fMuted = false;
    }

    static double noteOf(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0) - NoteHearing::kFirstNote; }
    // How sure the network is of a note at this pitch, or a semitone from it
    float shareAround(double hz) const
    {
        const auto n = static_cast<int>(std::lround(noteOf(hz)));
        return n >= 0 && n < NoteHearing::kNotes ? hearing().shareAround(n) : 0.0f;
    }
    float shareOf(double hz) const
    {
        const auto n = static_cast<int>(std::lround(noteOf(hz)));
        return n >= 0 && n < NoteHearing::kNotes ? hearing().share(n) : 0.0f;
    }
    float onsetAround(double hz) const
    {
        const auto n = static_cast<int>(std::lround(noteOf(hz)));
        return n >= 0 && n < NoteHearing::kNotes ? hearing().onset(n) : -20.0f;
    }
    // The network hears the playing note
    bool heard() const { return fHz > 0.0 && shareAround(fHz) > kStillHeard; }
    const NoteHearing& hearing() const { return fGiven ? *fGiven : *fOwnHearing; }

    // A pitch near the 2nd or 4th harmonic of the playing note, held 500 ms and decayed 6 dB, with no pick and no
    // swell: its harmonics, not a note. (A note picked an octave up through a high-gain amp shows no pick and no
    // swell, but it comes at the note's full level.)
    bool overtone(double hz) const
    {
        if (fPickPending || fClickTime >= 0 || fTime - fStartTime < fOvertoneAge || hz < fHz
            || fEnvelope > kOvertoneDecay * fPeak || fEnvelope > kOvertoneRise * recentLevel())
            return false;
        const double interval = 12.0 * std::log2(hz / fHz);
        for (const double h : { 12.0, 24.0 })
            if (std::fabs(interval - h) < kOvertoneWidth)
                return true;
        return false;
    }

    // The highest level of the last 32 ms' estimates
    // A note being repeated, a pick not long ago: it plays on while its pitch can't be found between the picks
    bool holding() const { return fRepeating && fTime - fLastPick < fRepeatHold; }

    float recentLevel(int count = 8) const
    {
        float level = 0.0f;
        for (int k = 1; k <= count; ++k)
            level = std::max(level, fLevels[static_cast<size_t>((fLevelPos - k + kLevels) % kLevels)]);
        return level;
    }

    // How many estimates in a row a new note needs: three for a doubtful one
    int needed() const
    {
        int count = 2;
        // (less clear without a pick; after one, the strings left ringing make even the right pitch less clear)
        if (fCandidate.clarity > kDoubtful && !fPickPending)
            ++count;
        const double reference = fOn || fTime - fEndTime < fRecentNote ? fHz : 0.0;
        if (reference > 0.0)
        {
            const double interval = 12.0 * std::log2(fCandidate.hz / reference);
            const double size = std::fabs(interval);
            // a harmonic or subharmonic of the note before (2, 3 or 4 times, or a 2, 3 or 4th of it): what the
            // tracker finds while a pick or a finger stops the string
            bool harmonic = false;
            for (const double h : { 12.0, 19.02, 24.0 })
                harmonic = harmonic || std::fabs(size - h) < kHarmonicWidth;
            if (harmonic || size > kFarJump)
                ++count;
            // (between a repeated note's picks its harmonics show for longer)
            if (harmonic && holding())
                return 6;
        }
        return std::min(count, 3);
    }

    int64_t milliseconds(double ms) const { return static_cast<int64_t>(0.001 * ms * fSampleRate); }

    // The note was picked: Note::onset, which what plays once a note (a sampler, a drum) goes by
    void trigger(int64_t t)
    {
        at(t).onset = true;
        for (int64_t k = t; k <= fTime; ++k)
        {
            at(k).velocity = fVelocity;
            at(k).back = false;
        }
        fLastTrigger = fTime;
        fAwaitingPick = fBack = false;
    }

    bool isBack() const { return fOn && fBack && fTime - fBeganTime < milliseconds(kBackMs); }

    // A note that started with no pick heard: the network may hear it moments later (it needs the string to ring a little)
    void hearPick()
    {
        if (!fOn || !fAwaitingPick)
            return;
        if (fTime - fBeganTime > milliseconds(kLatePickMs))
        {
            fAwaitingPick = false;
        }
        else if (fTime > fBeganTime && onsetAround(fHz) > fPickNeeded && fTime - fLastTrigger > milliseconds(kNewPickGapMs))
        {
            fVelocity = std::max(fVelocity, fEnvelope);
            trigger(std::max(fBeganTime, fTime - fLookahead));
        }
    }

    // The candidate becomes the note
    void start()
    {
        // where the note began: at its pick, else about half an analysis window before its first estimate
        int64_t begin = fCandidate.start - static_cast<int64_t>(0.008 * fSampleRate);
        if (fPickPending)
            begin = fPickTime;
        begin = std::clamp<int64_t>(begin, fTime - fLookahead, fTime);
        // picked again at the pitch it had, soon after: a note being repeated, which plays on through its next picks.
        // (A low one back without a pick, after another pitch took over for a moment: still that note, its pick
        // read sharp; it went on losing its next picks.)
        const bool wasRepeating = fRepeating && fTime - fLastPick < fRepeatGap && fRepeatHz > 0.0 && fRepeatHz < kSharpAttackHz
                               && semitones(fCandidate.hz, fRepeatHz) < kRepeatWidth;
        fRepeating = (fPickPending && fEndReason != EndReason::Gate && fTime - fEndTime < fRepeatGap && fHz > 0.0
                      && semitones(fCandidate.hz, fHz) < kRepeatWidth)
                  || (!fPickPending && wasRepeating && fEndReason == EndReason::OtherPitch);
        if (!fRepeating)
            fRepeatHz = 0.0;
        else if (!wasRepeating)
            fRepeatHz = fCandidate.hz;
        const bool again = fHz > 0.0 && fTime - fEndTime < fRecentNote && semitones(fCandidate.hz, fHz) < kBackWidth;
        fHeldThrough = false;
        fOn = true;
        fStartTime = fTime;
        fMisses = 0;
        fHz = fSteadyHz = fCandidate.hz;
        fSteady = fCandidate.clarity < kSteady;
        fBeganTime = fTime;
        fClearest = fCandidate.clarity;
        fPeak = fEnvelope;
        fVelocity = fPickPending ? std::max(fPickPeak, fEnvelope) : fEnvelope;
        fPicked = fPickPending;
        fBeganLevel = fEnvelope;
        fLastVoiced = fTime;
        for (int64_t t = begin; t <= fTime; ++t)
        {
            Note& n = at(t);
            n.on = true;
            n.hz = fHz;
            n.onset = false;
            n.velocity = fVelocity;
            n.back = again;
        }
        // picked: at the pitch the last note had, moments after it, only if the network is sure of it (a finger stopping
        // the string clicks like a pick, and the note starts once more while it dies); at another, when either hears it
        const float heardPick = onsetAround(fCandidate.hz);
        fPickNeeded = again ? kPickedAgain : 0.0f;
        fAwaitingPick = true;
        fBack = again;
        if (fPickPending ? !again || heardPick > fPickNeeded : heardPick > fPickNeeded && fTime - fLastTrigger > milliseconds(kNewPickGapMs))
            trigger(begin);
        fPickPending = false;
        fCandidate = Candidate {};
    }

    // Ends the note from `from` (back to at most the lookahead)
    void end(int64_t from, EndReason reason)
    {
        fOvertoneHeld = false;
        fOn = false;
        fEndTime = fTime;
        fEndReason = reason;
        fHeldThrough = false;
        for (int64_t t = std::max(from, fTime - fLookahead + 1); t <= fTime; ++t)
            at(t).on = false;
    }

    double fSampleRate = 48000.0;
    PitchTracker fTracker;
    const NoteHearing* fGiven = nullptr;
    std::unique_ptr<NoteHearing> fOwnHearing;
    int fHeard = -1, fHeardRun = 0; // the network's note, and the hops in a row it has been sure of it
    OnsetDetector fOnsetDetector;
    Biquad fClickFilter;
    OnsetDetector fClickDetector;
    std::vector<Note> fRing;
    int fLookahead = 0;
    double fLookaheadMs = 0.0;
    float fPickMs = 0.0f;
    int64_t fPickHold = 0;
    int64_t fTime = 0;

    float fAttack = 1.0f, fRelease = 0.99f, fFloorFall = 0.001f, fFloorRise = 1.0f;
    float fRecentRelease = 0.999f;
    float fEnvelope = 0.0f, fFloor = 0.0003f, fPeak = 0.0f, fRecent = 0.0f, fHeldPeak = 0.0f;
    bool fMuted = false;
    int fHold = 0, fDefaultHold = 720;
    bool fSounding = false;

    bool fOn = false;
    double fHz = 0.0;
    double fSteadyHz = 0.0; // the pitch reported: the last clear estimate's
    bool fSteady = false;   // ... once the note has had one
    float fClearest = 1.0f; // the clearest of its estimates lately (their aperiodicity; it creeps up)
    int64_t fBeganTime = 0, fSettleTime = 2880; // when the note was found; how long its pitch may settle
    Candidate fCandidate;
    bool fPickPending = false;
    float fPickPeak = 0.0f, fVelocity = 0.0f;
    int64_t fPickTime = 0, fLastVoiced = 0, fStartTime = 0;
    int64_t fMuteAge = 3840;
    bool fRepeating = false;   // the note is being picked over and over
    bool fHeldThrough = false; // ... and is playing on through a pick, its pitch not found again yet
    double fRepeatHz = 0.0;    // ... at this pitch
    int64_t fSharpAttack = 4800, fOvertoneAge = 24000;
    bool fOvertoneHeld = false; // the last estimate was the playing note's harmonic (overtone())
    int64_t fLastPick = 0, fRepeatGap = 12000, fRepeatHold = 7200;
    int64_t fUnvoicedLimit = 1680;
    int fMisses = 0;
    int64_t fFirstMiss = 0;
    uint32_t fEstimates = 0;
    int64_t fLastTrigger = -1000000;
    float fPickNeeded = 0.0f;
    bool fAwaitingPick = false, fBack = false;
    int64_t fClickTime = -1, fPickHoldUp = 384;
    int64_t fClickWait = 0, fMaxClickWait = 2160; // how much longer a click waits for the level, in a low note
    float fClickLevel = 0.0f;
    float fClickPeak = 0.0f; // the level (the peaks') when the click came
    float fAverage = 0.0f, fAverageCoef = 0.007f;
    float fMuteLevel = 0.0f; // the average level when it was muted: a swell back over twice it unmutes
    Note fOut;
    EndReason fEndReason = EndReason::None;
    int64_t fEndTime = 0, fRecentNote = 7200;
    bool fSurgePicks = true;
    float fLoud = 0.0f;   // the picked notes' level lately (when they were found)
    float fBeganLevel = 0.0f;
    bool fPicked = false; // the playing note began with a pick
    int64_t fLoudAge = 3840, fFaintHold = 2400;
    static constexpr int kLevels = 16; // 64 ms of estimates
    std::array<float, kLevels> fLevels {};
    int fLevelPos = 0;
};

} // namespace lunarrig
