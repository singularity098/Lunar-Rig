// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/NoteHearing.hpp"
#include "engine/dsp/NoteTracker.hpp"
#include "engine/dsp/OnsetDetector.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lunarrig {

// Finds the notes of chords (the pitch-following pedals' Poly tracking, blocks/TrackedInput.hpp, and the MIDI Out's
// Poly mode), A0..E6: a 5-string bass in drop A up to the top of a 24-fret guitar.
//
// Which notes sound is the note network's to say (NoteHearing.hpp, NoteNet.hpp; owner, 2026-12-23: chords and fast
// playing were full of mistakes); the rules that told a note from a harmonic before it, peak by peak, needed 50 to 150
// ms of a chord and lost most of a chugged one (docs/Architecture.md 4.11, "The note network"). Every 5.3 ms (a hop):
// - A note starts once how sure the network is that it sounds, added up hop after hop, comes to kSureSum: at once when it's
//   very sure, a few hops later when it's barely surer than not (a blip never gets there). It ends when the network is fairly
//   sure it doesn't sound.
// - A note a semitone from one that is just fading, with no pick heard in it, is that one bent: it moves there, and
//   isn't a new note.
// - A playing note the network hears picked again starts afresh, if it's sure of that, or of a note that plays with it (a
//   strum's strings vouch for each other). A finger stopping the string sounds like a pick too, but never as surely.
// - Its pitch is the peak nearest it in the spectrum that suits it, or the single-note tracker's while that plays it
//   (NoteTracker.hpp, which runs alongside: it follows a bend sooner than a 171 ms window can).
// - Its level is its harmonics' together, shared out among the notes from the lowest up; in its first 100 ms, while
//   the windows still fill, at least its share of the input's.
// - One note alone, its period clear to the single-note tracker, holds as long as it does there, and others need more
//   to start beside it; so does a harmonic of a playing note, a note nothing picked, and most of all one that's both, of a
//   note that has played a while. A long note fading into the noise that drops out for a moment comes back as itself.
// - Focus moves how sure the network must be of a new note at a harmonic of one that plays.
// - The one note to follow, for the pedals that follow one (Frame::lead): of the note the single-note tracker plays (or the
//   newest) and those picked along with it, the lowest. So it's a chord's root, a melody's note, and the lowest string
//   left ringing under one, as in Mono.
// - The Pick Filter: over 15 ms, a new note sounds once heard for that much longer. Voices: the least sure go.
//
// Each hop's result is a Frame. With lookahead the frames are played that many whole hops later, and a new note is
// written back over the time it took to hear, so it starts on time.
class PolyNoteFinder {
public:
    static constexpr int kFirstNote = NoteHearing::kFirstNote; // A0 (MIDI)
    static constexpr int kBands = NoteHearing::kNotes;
    static constexpr int kLastNote = kFirstNote + kBands - 1; // E6
    static constexpr int kMaxVoices = 6;
    static constexpr double kMaxLookaheadMs = 30.0;

    struct Frame {
        std::array<float, kBands> level {};     // each note's level (a band is a semitone)
        std::array<double, kBands> measured {}; // its pitch, as a phase step per sample (0: not measured)
        std::array<bool, kBands> sounding {};   // a note plays in it
        std::array<bool, kBands> start {};      // ... and starts in this frame
        std::array<float, kBands> velocity {};  // the starting note's level (when its start is set)
        std::array<float, kBands> late {};      // ... and how long before that it was picked, ms
        int lead = -1;                          // the band of the one note to follow, for what follows one (-1: none sounds)
    };

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fHearing.prepare(sampleRate);
        fHop = fHearing.hopSamples();
        fHopMs = 1000.0f * static_cast<float>(fHop / sampleRate);
        fFrames.assign(static_cast<size_t>(std::ceil(kMaxLookaheadMs / fHopMs)) + 2, Frame {});
        for (int b = 0; b < kBands; ++b)
            fBandStep[static_cast<size_t>(b)] = 440.0 * std::exp2((kFirstNote + b - 69) / 12.0) / sampleRate;
        fMono.useHearing(&fHearing);
        fMono.prepare(sampleRate);
        fOnset.prepare(sampleRate);
        fClick.prepare(sampleRate);
        fClick.setThreshold(0.002f);
        fClickFilter.setHighPass(sampleRate, 2000.0);
        fEnvAttack = 1.0f - EnvelopeFollower::coef(sampleRate, 0.3);
        fEnvRelease = EnvelopeFollower::coef(sampleRate, 4.0);
        fEnvHold = static_cast<int>(sampleRate / 30.0);
        fYoungHops = hops(100.0);
        fRepickHops = hops(60.0);
        fRecentHops = hops(45.0);
        fStruckHops = hops(kStruckMs);
        fOvertoneHops = hops(kOvertoneMs);
        fTogetherHops = hops(kTogetherMs);
        setLookahead(fLookaheadMs);
        reset();
    }

    // Non-RT (it changes the latency)
    void setLookahead(double ms)
    {
        fLookaheadMs = std::clamp(ms, 0.0, kMaxLookaheadMs);
        if (!fFrames.empty())
            // (whole hops, and never more than kMaxLookaheadMs: the blocks size their delay lines for that)
            fDelayHops = std::clamp(static_cast<int>(std::lround(fLookaheadMs / fHopMs)), 0,
                                    std::min(static_cast<int>(fFrames.size()) - 2, static_cast<int>(kMaxLookaheadMs / fHopMs)));
    }

    uint32_t latency() const { return static_cast<uint32_t>(fDelayHops * fHop); }
    void setPickFilter(float ms) { fPickMs = ms; }
    // How easily a harmonic of a playing note passes for a note of its own: 3 by default (Focus 70%), higher is harder
    void setFocus(float ratio) { fFocus = kFocusWeight * std::log2(std::clamp(ratio, 0.125f, 8.0f) / kUsualFocus); }
    void setVoices(int voices) { fVoices = std::clamp(voices, 1, kMaxVoices); }

    // How many picks it has heard (for tests)
    int picks() const { return fPicks; }

    // The phase step per sample of a band's own semitone
    double bandStep(int b) const { return fBandStep[static_cast<size_t>(b)]; }

    void reset()
    {
        fHearing.reset();
        fMono.reset();
        fOnset.reset();
        fClick.reset();
        fClickFilter.reset();
        for (Track& track : fTracks)
            track = Track {};
        fEnvelope = fHeldPeak = 0.0f;
        fHold = 0;
        fPicks = 0;
        fPicked = fWaiting = false;
        fSincePick = fSureHops = kLongAgo;
        fSamplesSincePick = 1 << 30;
        std::fill(fFrames.begin(), fFrames.end(), Frame {});
        fHopCount = 0;
    }

    // One input sample; true when a new frame is ready to play (playFrame())
    bool process(float in)
    {
        followLevel(in);
        bool picked = fOnset.process(std::fabs(in));
        picked = fClick.process(std::fabs(fClickFilter.process(in))) || picked;
        ++fSamplesSincePick;
        if (picked)
        {
            fSamplesSincePick = 0;
            fPicked = true;
            ++fPicks;
        }
        // (with lookahead the notes are written back in time anyway: no peeks)
        const bool hop = fHearing.process(in, fDelayHops == 0 && (fMono.eager() || fWaiting));
        fMono.process(in);
        if (!hop)
            return false;
        if (fHearing.peeking())
            return peek();
        findNotes();
        return true;
    }

    // The frame to play now (the newest, or the one the lookahead behind)
    const Frame& playFrame() { return frame(fHopCount - 1 - fDelayHops); }

private:
    static constexpr float kOn = 0.0f;       // a new note: this sure that it sounds (a logit),
    static constexpr float kOff = -1.0f;     // a playing one ends under this
    static constexpr float kPicked = 1.5f;   // surer than this that a playing note was picked lately: picked again,
    static constexpr float kNotPicked = -1.0f; // once it was under this since,
    static constexpr float kPickedSurely = 3.0f; // and surer than this of it, or of one that plays with it
    static constexpr float kPickedAmong = 2.5f;  // (less with several playing)
    static constexpr float kGate = 0.0009f;  // the input's level that anything needs to start (-61 dBFS)
    static constexpr float kKeepGate = 0.0006f;
    static constexpr float kSureSum = 2.0f;  // a new note's sureness over that, summed over hops in a row, starts it
    static constexpr float kSureHarmonic = 3.0f; // (a playing note's harmonic: more)
    static constexpr float kSingleStarts = 1.0f; // the single-note tracker's note, alone: this much surer to start,
    static constexpr float kSingleHolds = 20.0f; // it plays as long as that one does,
    static constexpr float kNotAlone = 1.0f;     // and any other needs this much more
    static constexpr double kReturnAgeMs = 500.0; // a note that had sounded for this long (a fading one, in the noise)
    static constexpr double kReturnMs = 300.0;   // and ended no longer ago than this,
    static constexpr float kReturnLevel = 0.8f;  // its level at least this share of what it was then (so not a mute),
    static constexpr float kSingleReturns = 6.0f; // comes back this much more easily, as the note it was
    static constexpr float kStruck = -3.0f;      // less sure than this that a note was picked
    static constexpr double kStruckMs = 60.0;    // for this long: it needs a little more to start,
    static constexpr float kUnstruck = 2.0f;
    static constexpr double kOvertoneMs = 150.0; // and much more as a harmonic of a note this old, whose octave stays
    static constexpr float kOvertone = 6.0f;     // when its fundamental dies away (a bass's low E after three seconds)
    static constexpr double kTogetherMs = 50.0;  // notes picked this close together are one strum
    static constexpr float kSurePeek = 2.5f; // half a hop early a new note starts only if it's this sure there and then
    static constexpr float kEarly = -3.0f;   // with lookahead, a note goes back to where it was first this sure
    static constexpr float kUsualFocus = 2.3f; // (Focus 70%)
    static constexpr float kFocusWeight = 1.0f;
    static constexpr float kPickMs = 15.0f;  // the Pick Filter up to here is what the network does by itself
    static constexpr int kPartials = 12;
    static constexpr double kTopHz = 5000.0;
    static constexpr float kPrior = 3.0f;    // a note's harmonic is up to this many times its fundamental
    static constexpr float kLatestPickMs = 60.0f; // a note that starts was picked at the last click, if that was this lately
    static constexpr float kYoungVelocity = 0.4f; // a young note's velocity against the input's level
    // ... and its level, as it reads once the windows are full: medians of the owner's single notes, 0.64 up to E3, 0.85 at E5
    static float youngLevel(int b) { return std::clamp(0.64f + 0.01f * static_cast<float>(b - 28), 0.64f, 0.88f); }
    static constexpr int kLongAgo = 1 << 20;

    struct Track {
        bool sounding = false;
        double hz = 0.0;
        float level = 0.0f, velocity = 0.0f;
        int age = 0;           // hops since it started
        int waited = 0;        // hops the network has been sure of it, while the Pick Filter holds it
        float sum = 0.0f;      // how sure the network has been of it, not yet sounding, in the hops since it was likelier than not
        int early = 0;         // hops in a row it has been likely at all (kEarly)
        int since = kLongAgo;  // hops since its last start or pick
        int ended = kLongAgo;  // hops since it ended
        float endLevel = 0.0f; // the level then
        int struck = kLongAgo; // hops since the network last thought it might have been picked
        bool settled = false;  // not heard as just picked since the last start
    };

    int hops(double ms) const { return static_cast<int>(std::lround(ms / fHopMs)); }

    // The input's level: a peak follower holding for a low B's period, then falling fast to the highest peak since
    void followLevel(float in)
    {
        const float a = std::fabs(in);
        if (a > fEnvelope)
        {
            fEnvelope += (a - fEnvelope) * fEnvAttack;
            fHold = fEnvHold;
            fHeldPeak = 0.0f;
            return;
        }
        fHeldPeak = std::max(fHeldPeak, a);
        if (fHold > 0)
        {
            --fHold;
        }
        else if (fEnvelope * fEnvRelease <= fHeldPeak)
        {
            fEnvelope = std::max(fHeldPeak, fEnvelope * fEnvRelease);
            fHold = fEnvHold;
            fHeldPeak = 0.0f;
        }
        else
        {
            fEnvelope *= fEnvRelease;
        }
    }

    Frame& frame(int64_t hop)
    {
        const auto size = static_cast<int64_t>(fFrames.size());
        return fFrames[static_cast<size_t>(((hop % size) + size) % size)];
    }

    // A harmonic (2nd to 8th) of a note that has played for that many hops
    bool harmonicOfPlaying(int b, int age = 0) const
    {
        for (const int d : { 12, 19, 24, 28, 31, 34, 36 })
            if (b >= d && fTracks[static_cast<size_t>(b - d)].sounding && fTracks[static_cast<size_t>(b - d)].age >= age)
                return true;
        return false;
    }

    // Half a hop early: a note that is sure by now starts in the last frame, which plays again; nothing ends and no time is
    // counted
    bool peek()
    {
        std::array<bool, kBands> starts {};
        bool any = false;
        const int single = singleNote();
        const bool alone = single >= 0 && fMono.clear();
        const int wait = static_cast<int>(std::ceil(std::max(0.0f, fPickMs - kPickMs) / fHopMs));
        int playing = 0;
        for (const Track& track : fTracks)
            playing += track.sounding ? 1 : 0;
        for (int b = 0; b < kBands && wait == 0 && fEnvelope >= kGate; ++b)
        {
            const auto i = static_cast<size_t>(b);
            Track& track = fTracks[i];
            if (track.sounding || playing >= fVoices)
                continue;
            const float onset = fHearing.onset(b);
            const float active = fHearing.active(b) + (b != single ? (alone ? -kNotAlone : 0.0f) : kSingleStarts);
            const float over = active - neededFor(b, onset > kStruck ? 0 : track.struck);
            if (over <= kSurePeek || track.sum + over < (harmonicOfPlaying(b) ? kSureHarmonic : kSureSum) || bentFrom(b, active, onset) >= 0)
                continue;
            track.sum = 0.0f;
            track.waited = 0;
            track.sounding = starts[i] = any = true;
            track.age = 0;
            track.settled = false;
            ++playing;
        }
        if (!any)
            return false;
        measure();
        --fHopCount;
        writeFrame(starts);
        ++fHopCount;
        return true;
    }

    // One note alone, its period clear: that one sounds, though its fundamental may be all but gone; or the single-note
    // tracker's while the network is sure of nothing else. -1 for none
    int singleNote() const
    {
        int single = fMono.note().on && fMono.trackedHz() > 0.0 ? static_cast<int>(std::lround(69.0 + 12.0 * std::log2(fMono.trackedHz() / 440.0))) - kFirstNote : -1;
        if (single >= 0 && !fMono.clear())
            for (int b = 0; b < kBands; ++b)
                if (std::abs(b - single) > 1 && fHearing.active(b) > kOn)
                    single = -1;
        return single;
    }

    // How sure the network must be of a new note, `struck` hops after it was last thought to have been picked
    float neededFor(int b, int struck) const
    {
        return kOn + (fFocus != 0.0f && harmonicOfPlaying(b) ? fFocus : 0.0f)
             + (struck > fStruckHops ? kUnstruck + (harmonicOfPlaying(b, fOvertoneHops) ? kOvertone : 0.0f) : 0.0f);
    }

    // The note a semitone away that this one is, bent: fading or just ended, no pick heard; -1 for none
    int bentFrom(int b, float active, float onset) const
    {
        int from = -1;
        for (const int d : { -1, 1 })
        {
            const int n = b + d;
            if (n < 0 || n >= kBands || onset > 0.0f)
                continue;
            const Track& near = fTracks[static_cast<size_t>(n)];
            if ((near.sounding && fHearing.active(n) < active) || (!near.sounding && near.ended < fRecentHops))
                from = n;
        }
        return from;
    }

    void findNotes()
    {
        fSincePick = fPicked ? 0 : std::min(fSincePick + 1, kLongAgo);
        fPicked = false;

        // which notes sound
        const int wait = static_cast<int>(std::ceil(std::max(0.0f, fPickMs - kPickMs) / fHopMs));
        std::array<bool, kBands> starts {};
        std::array<int, kBands> from {}; // the band a bent note came from, or -1
        from.fill(-1);
        const int single = singleNote();
        const bool alone = single >= 0 && fMono.clear();
        fWaiting = false;
        // (a pick surely heard, of any note that plays)
        fSureHops = std::min(fSureHops + 1, kLongAgo);
        int playing = 0;
        for (int b = 0; b < kBands; ++b)
            playing += fTracks[static_cast<size_t>(b)].sounding ? 1 : 0;
        for (int b = 0; b < kBands; ++b)
            if (fTracks[static_cast<size_t>(b)].sounding && fHearing.onset(b) > (playing > 1 ? kPickedAmong : kPickedSurely))
                fSureHops = 0;
        for (int b = 0; b < kBands; ++b)
        {
            const auto i = static_cast<size_t>(b);
            Track& track = fTracks[i];
            // (one that had rung for a while and just ended, its level as it was: faded into the noise, not stopped)
            const bool returning = track.age * fHopMs > kReturnAgeMs && track.ended * fHopMs < kReturnMs
                                && fEnvelope > kReturnLevel * track.endLevel;
            const float active = fHearing.active(b)
                               + (b != single ? (alone ? -kNotAlone : 0.0f) : track.sounding ? kSingleHolds : returning ? kSingleReturns : kSingleStarts);
            const float onset = fHearing.onset(b);
            track.since = std::min(track.since + 1, kLongAgo);
            track.struck = onset > kStruck ? 0 : std::min(track.struck + 1, kLongAgo);
            track.early = active > kEarly ? std::min(track.early + 1, kLongAgo) : 0;
            if (track.sounding)
            {
                ++track.age;
                track.settled = track.settled || onset < kNotPicked;
                if (active < kOff || fEnvelope < kKeepGate)
                {
                    track.sounding = false;
                    track.ended = 0;
                    track.endLevel = fEnvelope;
                    track.waited = 0;
                }
                else if (track.settled && onset > kPicked && track.since >= fRepickHops && fSureHops < fRecentHops)
                {
                    starts[i] = true; // picked again
                }
                continue;
            }
            track.ended = std::min(track.ended + 1, kLongAgo);
            const float needed = neededFor(b, track.struck);
            if (active <= needed || fEnvelope < kGate)
            {
                track.waited = 0;
                track.sum = 0.0f;
                continue;
            }
            track.sum += active - needed;
            if (track.sum < (harmonicOfPlaying(b) ? kSureHarmonic : kSureSum) || ++track.waited <= wait)
            {
                fWaiting = true;
                continue;
            }
            track.sum = 0.0f;
            from[i] = bentFrom(b, active, onset);
            const bool same = returning && onset < 0.0f; // (the note that faded, no new one)
            starts[i] = from[i] < 0 && !same;
            track.sounding = true;
            track.age = same ? track.age : 0;
            track.settled = false;
        }
        for (int b = 0; b < kBands; ++b)
        {
            const auto i = static_cast<size_t>(b);
            if (from[i] < 0)
                continue;
            Track& old = fTracks[static_cast<size_t>(from[i])];
            fTracks[i].age = old.age;
            fTracks[i].since = old.since;
            if (old.sounding)
            {
                old.sounding = false;
                old.ended = 0;
                old.waited = 0;
            }
        }
        // no more notes than voices: the least sure go
        for (;;)
        {
            int count = 0, least = -1;
            for (int b = 0; b < kBands; ++b)
            {
                if (!fTracks[static_cast<size_t>(b)].sounding)
                    continue;
                ++count;
                if (least < 0 || fHearing.active(b) < fHearing.active(least))
                    least = b;
            }
            if (count <= fVoices)
                break;
            fTracks[static_cast<size_t>(least)].sounding = false;
            starts[static_cast<size_t>(least)] = false;
        }

        measure();
        writeFrame(starts);
        ++fHopCount;
    }

    // The playing notes' pitches and levels
    void measure()
    {
        const NoteTracker::Note& mono = fMono.note();
        const double single = mono.on && mono.hz > 0.0 ? 69.0 + 12.0 * std::log2(mono.hz / 440.0) - kFirstNote : -100.0;
        std::array<double, 64> claimedHz {};
        std::array<float, 64> claimed {};
        int claims = 0, count = 0;
        for (const Track& track : fTracks)
            count += track.sounding ? 1 : 0;
        for (int b = 0; b < kBands; ++b)
        {
            Track& track = fTracks[static_cast<size_t>(b)];
            if (!track.sounding)
                continue;
            if (std::fabs(single - b) < 0.8)
            {
                track.hz = mono.hz;
            }
            else
            {
                const double hz = fHearing.pitchOf(b);
                const double own = bandStep(b) * fSampleRate;
                // (young, the long windows still hold what was there before)
                if (hz > 0.0 && track.age > 0 && std::fabs(12.0 * std::log2(track.hz / own)) < 1.0)
                    track.hz += (hz - track.hz) * 0.5;
                else
                    track.hz = hz > 0.0 ? hz : own;
            }
            // its harmonics' levels, less what the notes under it have of them
            float first = 0.0f;
            double sum = 0.0;
            for (int k = 1; k <= kPartials && k * track.hz < kTopHz; ++k)
            {
                const double hz = k * track.hz;
                const int s = NoteHearing::spectrumFor(hz);
                float level = fHearing.levelIn(s, hz);
                if (track.age < fYoungHops)
                    level = std::max(level, fHearing.levelIn(2, hz));
                for (int c = 0; c < claims; ++c)
                    if (std::fabs(claimedHz[static_cast<size_t>(c)] - hz) < 0.02 * hz)
                        level = std::max(0.3f * level, level - claimed[static_cast<size_t>(c)]);
                if (k == 1)
                    first = level;
                else
                    level = std::min(level, kPrior * std::max(first, 1e-5f) * 2.0f);
                sum += static_cast<double>(level) * level;
                if (claims < static_cast<int>(claimed.size()))
                {
                    claimedHz[static_cast<size_t>(claims)] = hz;
                    claimed[static_cast<size_t>(claims++)] = level;
                }
            }
            float level = static_cast<float>(std::sqrt(sum));
            // (a young note's isn't in the windows yet: its share of the input's, as it will be there. Until 2026-12-25 that was
            // kYoungVelocity, and a note rose to its level over 25 ms; what velocities are made for is still that)
            const float share = fEnvelope / std::sqrt(static_cast<float>(count));
            track.velocity = std::min(track.age < fYoungHops ? std::max(level, kYoungVelocity * share) : level, 1.5f * fEnvelope);
            if (track.age < fYoungHops)
                level = std::max(level, youngLevel(b) * share);
            track.level = std::min(level, 1.5f * fEnvelope); // (a stopped note rings on in the windows)
        }
    }

    // The one note to follow (Frame::lead)
    int lead() const
    {
        const NoteTracker::Note& mono = fMono.note();
        int with = mono.on && mono.hz > 0.0 ? static_cast<int>(std::lround(69.0 + 12.0 * std::log2(mono.hz / 440.0))) - kFirstNote : -1;
        if (with < 0 || with >= kBands || !fTracks[static_cast<size_t>(with)].sounding)
        {
            with = -1;
            for (int b = 0; b < kBands; ++b)
                if (const Track& track = fTracks[static_cast<size_t>(b)];
                    track.sounding && (with < 0 || track.since < fTracks[static_cast<size_t>(with)].since))
                    with = b;
        }
        for (int b = 0; b < with; ++b)
            if (const Track& track = fTracks[static_cast<size_t>(b)];
                track.sounding && std::abs(track.since - fTracks[static_cast<size_t>(with)].since) <= fTogetherHops)
                return b;
        return with;
    }

    void writeFrame(const std::array<bool, kBands>& starts)
    {
        Frame& now = frame(fHopCount);
        now = Frame {};
        std::array<int64_t, kBands> firsts {}; // the starting notes' first hops
        for (int b = 0; b < kBands; ++b)
        {
            const auto i = static_cast<size_t>(b);
            Track& track = fTracks[i];
            if (!track.sounding)
                continue;
            now.level[i] = track.level;
            now.measured[i] = track.hz / fSampleRate;
            now.sounding[i] = true;
            if (!starts[i])
                continue;
            track.since = 0;
            track.settled = false;
            // with lookahead the note starts where it was picked, or was first likely: back in the frames not yet played
            const int back = std::min(fDelayHops, fSincePick < fRecentHops ? fSincePick : track.early);
            int64_t first = fHopCount;
            if (track.age > 0)
            {
                first -= back; // (picked again: it plays there already)
                while (first < fHopCount && !frame(first).sounding[i])
                    ++first;
            }
            for (int k = 1; k <= back && track.age == 0; ++k)
            {
                Frame& past = frame(fHopCount - k);
                if (past.sounding[i])
                    break;
                past.sounding[i] = true;
                past.lead = past.lead < 0 ? b : past.lead;
                past.level[i] = track.level;
                past.measured[i] = now.measured[i];
                first = fHopCount - k;
            }
            frame(first).start[i] = true;
            frame(first).velocity[i] = track.velocity;
            const float sincePick = 1000.0f * static_cast<float>(static_cast<double>(fSamplesSincePick) / fSampleRate);
            const float late = sincePick < kLatestPickMs ? sincePick : fHopMs * static_cast<float>(track.early);
            frame(first).late[i] = std::max(0.0f, late - fHopMs * static_cast<float>(fHopCount - first));
            firsts[i] = first;
        }
        now.lead = lead();
        if (now.lead >= 0 && starts[static_cast<size_t>(now.lead)])
            for (int64_t k = firsts[static_cast<size_t>(now.lead)]; k < fHopCount; ++k)
                frame(k).lead = now.lead;
    }

    double fSampleRate = 48000.0;
    int fHop = 256;
    float fHopMs = 5.33f;
    float fPickMs = 15.0f;
    float fFocus = 0.0f;
    int fVoices = 4;
    double fLookaheadMs = 0.0;
    int fDelayHops = 0;

    NoteHearing fHearing;
    NoteTracker fMono;
    std::array<Track, kBands> fTracks {};
    std::array<double, kBands> fBandStep {};
    std::vector<Frame> fFrames;
    int64_t fHopCount = 0;

    OnsetDetector fOnset, fClick;
    Biquad fClickFilter;
    int fPicks = 0;
    bool fPicked = false;
    bool fWaiting = false; // a note is likely, but not yet sure
    int fSureHops = kLongAgo; // hops since a pick was surely heard
    int fSincePick = kLongAgo;
    int64_t fSamplesSincePick = 1 << 30;
    int fYoungHops = 19, fRepickHops = 11, fRecentHops = 8, fStruckHops = 11, fOvertoneHops = 28, fTogetherHops = 9;
    float fEnvelope = 0.0f, fHeldPeak = 0.0f;
    float fEnvAttack = 1.0f, fEnvRelease = 0.99f;
    int fHold = 0, fEnvHold = 1600;
};

} // namespace lunarrig
