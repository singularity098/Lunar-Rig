// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"
#include "engine/blocks/TrackedInput.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace lunarrig {

// The pitch a synth plays for the pitch it's told every few milliseconds. What the tracking measures of a steady string
// wavers by a few cents (a chord's notes and a bass's low ones by more), which a synth's clean waveform shows as a gravelly
// edge where the guitar has none: small movements are smoothed (some 20 ms), a bend or your vibrato followed at once, and
// another note is another note. Then Glide, as an analog synth's: in pitch, so an octave up and an octave down take
// the same path (in Hz, a glide down hurried at first and hung sharp at the end).
class NotePitch {
public:
    void prepare(double sampleRate) { fSampleRate = sampleRate; }

    // Starts at this pitch, no glide
    void jump(double hz)
    {
        fAim = fSteady = fNow = std::log2(hz);
        fHz = hz;
    }

    // The pitch measured now; `young`: the note has only just started, and its pitch is still being found
    void aim(double hz, bool young)
    {
        fAim = std::log2(hz);
        const double off = std::fabs(fAim - fSteady) * 1200.0;
        if (off > 60.0)
        {
            fSteady = fAim;
            return;
        }
        const double ms = (young ? 6.0 : 20.0) / (1.0 + off * off / 36.0);
        fSteadyCoef = 1.0 - std::exp(-1000.0 / (std::max(1.0, ms) * fSampleRate));
    }

    // Once a sample: the pitch to play, Hz
    double next(double glideCoef)
    {
        fSteady += (fAim - fSteady) * fSteadyCoef;
        const double gap = fSteady - fNow;
        if (std::fabs(gap) > 1e-7)
        {
            fNow += gap * glideCoef;
            fHz = std::exp2(fNow);
        }
        return fHz;
    }

    double hz() const { return fHz; }

private:
    double fSampleRate = 48000.0;
    double fAim = 6.78, fSteady = 6.78, fNow = 6.78, fHz = 110.0; // (octaves above 1 Hz)
    double fSteadyCoef = 1.0;
};

// An amplitude's attack that began at the pick (2026-12-25). A note is only known some 10 to 40 ms after it was picked, so a
// synth that starts its attack then is that much later still. This one catches up with where the attack would have been by
// then, quickly (but no faster than a third of the attack, so nothing clicks), and goes on from there as slowly as it's set.
class CatchUp {
public:
    void prepare(double sampleRate, float attackMs)
    {
        fAttackMs = std::max(1.0f, attackMs);
        fMore = EnvelopeFollower::coef(sampleRate, fAttackMs) - EnvelopeFollower::coef(sampleRate, std::clamp(fAttackMs / 3.0f, 1.0f, 3.0f));
    }
    // A note starts that was picked `late` ms ago
    void start(float late) { fHead = 1.0f - std::exp(-std::min(late, kMostMs) / fAttackMs); }
    void reset() { fHead = 0.0f; }
    // The step from `now` towards the note's level, which is higher: the attack's, or a bigger one while it's behind
    float step(float now, float target, float attack)
    {
        if (fHead <= 0.0f)
            return attack;
        if (now >= fHead * target)
        {
            fHead = 0.0f;
            return attack;
        }
        return attack + fMore * (fHead * target - now) / (target - now);
    }

private:
    static constexpr float kMostMs = 60.0f;
    float fAttackMs = 5.0f, fMore = 0.0f, fHead = 0.0f;
};

// What the synths share: the note tracker (TrackedInput: Track From, the Pick Filter and Lookahead) with glide and
// the octave, and an amplitude that follows your playing with Attack and Release. A synth renders one stereo sample
// per call from the current note.
//
// Poly tracking (the "poly" config; owner, 2026-11-10): the notes of chords (PolyNoteFinder) each get a voice, up to
// six. A voice is another instance of the same synth (Voiced<> below makes them and passes them every control), so
// each note has its own oscillators, filters and envelopes, rendered from its own Note: its pitch (with glide from
// the note it took over, if any, and the octave), and its level in the chord as its envelope. A note that starts a
// semitone or two from one that just ended (a bend or slide) carries on that voice, and for a synth of one line
// (oneLine()) so does a melody's next note, wherever it is. Mix, Attack and Release are the
// block's.
class TrackedSynth : public Block {
public:
    static constexpr int kVoices = PolyNoteFinder::kMaxVoices;

    void prepare(double sampleRate, uint32_t maxFrames) override
    {
        fSampleRate = sampleRate;
        fMaxFrames = maxFrames;
        fInput.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fDry.prepare(sampleRate);
        fReferenceRise = 1.0f - EnvelopeFollower::coef(sampleRate, 40.0);
        fReferenceFall = static_cast<float>(std::pow(10.0, -0.5 / 20.0 / sampleRate));
        fPlayRise = 1.0f - EnvelopeFollower::coef(sampleRate, 1.5);
        fPlayFall = 1.0f - EnvelopeFollower::coef(sampleRate, 18.0);
        fHandOver = 1.0f - EnvelopeFollower::coef(sampleRate, 12.0);
        fPitch.prepare(sampleRate);
        for (PolyVoice& voice : fPolyVoices)
            voice.pitch.prepare(sampleRate);
        updateAmp();
        updateGlide();
        prepareVoice();
        for (int v = 1; v < kVoices; ++v)
            if (fVoiceSynths[static_cast<size_t>(v)])
                fVoiceSynths[static_cast<size_t>(v)]->prepare(sampleRate, maxFrames);
        reset();
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fDry.snap(fDry.target());
        }
        if (fInput.poly())
        {
            processPoly(io, numChannels, frames);
            return;
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            // (io[..][i] is the dry signal from here on: delayed by the lookahead, if any)
            const NoteTracker::Note& tracked = fInput.process(io, numChannels, i);
            fTouch.since += tracked.onset ? -fTouch.since : 1.0 / fSampleRate;
            if (tracked.hz > 0.0 && tracked.hz != fTrackedHz)
            {
                const bool first = fTrackedHz <= 0.0;
                fTrackedHz = tracked.hz;
                fTargetHz = targetHz(tracked.hz);
                // (Glide has nowhere to start from at the first note)
                if (first)
                    fPitch.jump(fTargetHz);
                fPitch.aim(fTargetHz, fTouch.since < kYoung);
            }
            Note note;
            note.onset = tracked.onset;
            note.back = tracked.back;
            note.hz = std::min(fPitch.next(fGlideCoef) * fOctaveRatio, 0.45 * fSampleRate);
            note.target = std::min(fTargetHz * fOctaveRatio, 0.45 * fSampleRate);
            note.dt = note.hz / fSampleRate;
            note.envelope = tracked.envelope;
            note.on = tracked.on;
            followPicks(note.envelope, note.on);
            note.reference = fReference;
            touch(fTouch, note, i);
            // the guitar's envelope, with Attack as a swell at the start of each note and Release as its tail
            if (note.on && (note.onset || !fWasOn))
                fCatchUp.start(tracked.late);
            fWasOn = note.on;
            note.late = tracked.late;
            const float target = note.on ? fTouch.level : 0.0f;
            fAmp += (target - fAmp) * (target > fAmp ? fCatchUp.step(fAmp, target, fAmpAttack) : fAmpRelease);
            note.amp = fAmp;

            float left, right;
            render(note, left, right);
            finish(left, right);
            output(io, numChannels, i, left, right);
        }
    }

    void reset() override
    {
        fInput.reset();
        fTrackedHz = 0.0;
        fTargetHz = 110.0;
        fPitch.jump(110.0);
        fTouch = Touch {};
        fAmp = 0.0f;
        fCatchUp.reset();
        fWasOn = false;
        fReference = kFirstReference;
        resetVoice();
        for (PolyVoice& voice : fPolyVoices)
        {
            voice = PolyVoice {};
            voice.pitch.prepare(fSampleRate);
        }
        updateAmp();
        fSinceStart = 1e9;
        for (int v = 1; v < kVoices; ++v)
            if (fVoiceSynths[static_cast<size_t>(v)])
                fVoiceSynths[static_cast<size_t>(v)]->resetVoice();
        fSnap = true;
    }

protected:
    // -24 dBFS, a guitar straight into an interface, until you've played; and never under -50, noise
    static constexpr float kFirstReference = 0.063f, kLeastReference = 0.003f;

    struct Note {
        double hz = 110.0;   // with glide and octave
        double target = 110.0; // the tracked note (with the octave), without glide
        double dt = 0.0;     // phase step per sample
        float envelope = 0.0f; // the guitar's level
        float amp = 0.0f;    // the amplitude to play at (0..1)
        bool on = false;     // a note is sounding
        bool onset = false;  // a new pick, this sample
        bool back = false;   // the last note again, with no pick heard (NoteTracker::Note)
        float reference = 0.06f; // the envelope of your hard picks lately: how hard a note is played is its
                                 // envelope against it, whatever the guitar's output or the input's gain
        float play = 0.0f;       // the envelope against it now, smoothed (a filter that follows it doesn't buzz): 1 at a
                                 // hard pick and down as the note dies away, at most kHardest
        float hard = 0.0f;       // how hard this note was picked: the highest that was in its first moments
        float full = 0.25f;      // the amp of a hard pick (or of this note, if it's harder than any lately)
        float late = 0.0f;       // how long before its start (or its last onset) it was picked, ms: `amp`'s attack counts from there
    };
    static constexpr float kHardest = 1.25f;

    // For instruments that play a note by how hard it's picked against your hard picks: how loud the whole instrument is
    // for a guitar this hot, so it's as loud as the guitar and what's before the block still turns it up and down (1
    // for a guitar straight into an interface; like the other synths, no louder from -12 dBFS up)
    static float loudness(const Note& note) { return std::min(note.reference, 0.25f) / kFirstReference; }

    virtual void prepareVoice() {}
    virtual void resetVoice() {}
    virtual void render(const Note& note, float& left, float& right) = 0;
    // The pitch to play for a tracked pitch (the chip synth snaps it to semitones)
    virtual double targetHz(double tracked) { return tracked; }
    // After the voices are added up (or the one, in Mono), on this synth alone: what they share, such as a room
    virtual void finish(float& /*left*/, float& /*right*/) {}
    // Poly: true while the synth still sounds after its note's Release (a ringing piano string, a one-shot sample, an
    // echo), so its voice plays on, as it does in Mono
    virtual bool ringing() const { return false; }
    // Poly: another instance of the synth, for a voice (Voiced<> makes them)
    virtual std::unique_ptr<TrackedSynth> makeVoice() const { return nullptr; }
    // Poly: gives a voice (an instance made by makeVoice(), never configured itself) what this synth's configure()
    // read, such as the Sampler's sample; called for every voice on each configure()
    virtual void shareWith(TrackedSynth& /*voice*/) const {}
    // Poly: true when the synth plays one sound at a time across all its voices (the Fart's Overlap Single): of the
    // notes starting together, only the lowest starts, none within kSingleWindow of the last start (a strum gives
    // one), and a start silences the other voices (stopSounds())
    virtual bool singleSound() const { return false; }
    // Poly, Single: fades out whatever this voice is playing, quickly
    virtual void stopSounds() {}
    // Poly: true for a synth that plays one line, not chords (a theremin, a mono bass synth), when a melody moves on: the next
    // note is the same voice's, so the last one doesn't hang on under it for its Release. Notes that ring together
    // still each have a voice.
    virtual bool oneLine() const { return false; }
    // Poly: true when the synth plays a chord's notes on one oscillator (the Chip Synth's Arp, Chord): the notes there are,
    // lowest first, those that ended dying away among them, are all handed to renderChord() instead of render()
    virtual bool oneChannel() const { return false; }
    virtual void renderChord(const Note* /*notes*/, int /*count*/, float& left, float& right) { left = right = 0.0f; }

    // RT. Passes a control on to the voices (Voiced<> calls it from setParam())
    void forwardParam(int index, float value)
    {
        if (index < 0 || index >= kParamsPerSlot)
            return;
        fParamValues[static_cast<size_t>(index)] = value;
        fParamSet[static_cast<size_t>(index)] = true;
        for (int v = 1; v < kVoices; ++v)
            if (fVoiceSynths[static_cast<size_t>(v)])
                fVoiceSynths[static_cast<size_t>(v)]->setParam(index, value);
    }

    void setOctave(float choice) { fOctaveRatio = std::exp2(std::clamp(static_cast<int>(choice), 0, 4) - 2); }
    void setMix(float percent) { fMix.setTarget(percent / 100.0f); }
    // The guitar besides the synth, whatever the mix (the Organ's Dry)
    void setDry(float percent) { fDry.setTarget(percent / 100.0f); }
    // The level of your hard picks lately (Note::reference), for finish()
    float reference() const { return fReference; }

    void setAttack(float ms)
    {
        fAttackMs = ms;
        updateAmp();
    }

    void setRelease(float ms)
    {
        fReleaseMs = ms;
        updateAmp();
    }

    void setGlide(float ms)
    {
        fGlideMs = ms;
        updateGlide();
    }

    // How a note's level follows the string's: at 1 (the default) as it dies away, at 0 held like a key, as loud however
    // it was picked, until the string can't be heard; between, in between (0.35: 20 dB down on the string is 7 dB here).
    // For what sounds as long as it's held: a string machine, a theremin's left hand.
    void setFollow(float follow) { fFollow = follow; }

    void setPickFilter(float ms) { fInput.setPickFilter(ms); }
    void setTrack(float choice) { fInput.setTrackRig(choice); }

public:
    bool configure(const nlohmann::json& config) override
    {
        fInput.configure(config);
        // Poly: the voices (the first is this synth itself)
        fVoiceSynths[0] = nullptr;
        for (int v = 1; v < kVoices; ++v)
        {
            std::unique_ptr<TrackedSynth>& synth = fVoiceSynths[static_cast<size_t>(v)];
            if (!fInput.poly())
            {
                synth.reset();
                continue;
            }
            if (!synth)
            {
                synth = makeVoice();
                if (!synth)
                    continue;
                synth->prepare(fSampleRate, fMaxFrames);
                for (int p = 0; p < kParamsPerSlot; ++p)
                    if (fParamSet[static_cast<size_t>(p)])
                        synth->setParam(p, fParamValues[static_cast<size_t>(p)]);
            }
            shareWith(*synth);
        }
        reset();
        return true;
    }

    uint32_t latency() const override { return fInput.latency(); }

    double lateness(double before) const override
    {
        if (!leads(fMix.target(), 1.0f - fMix.target() + fDry.target()))
            return before;
        return fInput.tracksRig() ? std::max(before, fInput.noteDelay()) : before + fInput.noteDelay();
    }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fInput.setRig(input, numChannels); }

protected:

    double fSampleRate = 48000.0;

private:
    // How a note is played (Note::play and hard), and the level it's to be heard at
    struct Touch {
        double since = 1e9; // s since the note's onset
        float play = 0.0f, hard = 0.0f, peak = 0.0f, level = 0.0f;
    };
    static constexpr double kYoung = 0.06, kPick = 0.045; // s

    // `i`: the sample's number in its buffer (the held level is worked out every eighth)
    void touch(Touch& t, Note& note, uint32_t i)
    {
        const float now = std::min(kHardest, note.envelope / note.reference);
        if (note.onset)
            t.hard = t.peak = 0.0f;
        t.peak = std::max(t.peak, note.envelope);
        // (the reference takes a while to rise to a guitar that's hotter than it was, which these notes shouldn't wait for)
        const float hardest = std::max(note.reference, t.peak);
        note.full = 4.0f * std::min(hardest, 0.25f);
        t.play += (now - t.play) * (now > t.play ? fPlayRise : fPlayFall);
        if (t.since < kPick)
            t.hard = std::max(t.hard, now);
        note.play = t.play;
        note.hard = t.hard;
        if (fFollow == 1.0f)
            t.level = std::min(1.0f, note.envelope * 4.0f);
        else if (note.onset || (i & 7) == 0)
            t.level = note.full * std::pow(std::max(1e-4f, note.envelope / hardest), fFollow)
                    * std::clamp((now - 0.002f) * 125.0f, 0.0f, 1.0f); // (55 dB under a hard pick: gone)
    }

    // A voice in Poly
    struct PolyVoice {
        int band = -1;     // the band (semitone) it plays, or -1 once released
        int lastBand = -1; // ... and the last it played
        bool on = false;
        bool onset = false; // a new note: the next sample's Note has its onset
        double trackedHz = 0.0, targetHz = 110.0;
        NotePitch pitch;
        Touch touch;
        int from = -1;         // the voice of the melody's note before, which it glided on from
        bool handed = false;   // its melody went on to another voice: it's gone at once, not over Release (oneLine())
        float carried = 0.0f;  // ... and that one takes up its level as fast, whatever the Attack
        CatchUp catchUp;
        float late = 0.0f;     // how long before its last start its note was picked, ms
        double since = 1e9;    // seconds since its note started, or ended
        bool together = false; // its note played along with others: a chord's, not a melody's
        float level = 0.0f; // its note's level in the chord
        float amp = 0.0f;
    };

    // a band's level to the envelope a single note of it would have (a note's peaks are higher than its
    // fundamental's level; measured on the synths, so a single note in Poly plays about as loud as in Mono)
    static constexpr float kPolyEnvelope = 1.5f;
    // the voices' sum, so a chord isn't that many times louder than a single note (a single note in Poly is 85% of
    // its Mono level; a triad about 1.5 times it)
    static constexpr float kPolyLevel = 0.85f;

    // Poly: a melody's next note starts while the one before still plays or up to this long after it (seconds), and at least
    // this long after that one started (a strum's notes come closer together)
    static constexpr double kMelodyGap = 0.15, kMelodyNote = 0.05;

    TrackedSynth* voiceSynth(int v)
    {
        return v == 0 ? this : fVoiceSynths[static_cast<size_t>(v)].get();
    }

    void output(float* const* io, uint32_t numChannels, uint32_t i, float left, float right)
    {
        const float mix = fMix.next(), dry = 1.0f - mix + fDry.next();
        if (numChannels == 1)
        {
            io[0][i] = io[0][i] * dry + 0.5f * (left + right) * mix;
        }
        else
        {
            io[0][i] = io[0][i] * dry + left * mix;
            io[1][i] = io[1][i] * dry + right * mix;
        }
    }

    // Single: how long after a start other notes' starts are ignored, in seconds
    static constexpr double kSingleWindow = 0.08;

    void processPoly(float* const* io, uint32_t numChannels, uint32_t frames)
    {
        for (uint32_t i = 0; i < frames; ++i)
        {
            // (io[..][i] is the dry signal from here on: delayed by the lookahead, if any)
            fInput.process(io, numChannels, i);
            if (fInput.frameReady())
                takeFrame(fInput.frame());
            if (fSinceStart < 1e9)
                fSinceStart += 1.0 / fSampleRate;
            if (singleSound())
                singleStarts();
            const float gain = fInput.polyGain();
            const bool channel = oneChannel();
            Note chord[kVoices];
            int chordNotes = 0;
            float left = 0.0f, right = 0.0f, loudest = 0.0f;
            for (int v = 0; v < kVoices; ++v)
            {
                PolyVoice& voice = fPolyVoices[static_cast<size_t>(v)];
                TrackedSynth* synth = voiceSynth(v);
                voice.since += 1.0 / fSampleRate;
                if (!synth || (!voice.on && voice.amp == 0.0f && (channel || !synth->ringing())))
                    continue;
                Note note;
                note.onset = voice.onset;
                voice.touch.since += voice.onset ? -voice.touch.since : 1.0 / fSampleRate;
                voice.onset = false;
                note.hz = std::min(voice.pitch.next(fGlideCoef) * fOctaveRatio, 0.45 * fSampleRate);
                note.target = std::min(voice.targetHz * fOctaveRatio, 0.45 * fSampleRate);
                note.dt = note.hz / fSampleRate;
                note.envelope = voice.level * kPolyEnvelope * gain;
                note.on = voice.on;
                note.reference = fReference;
                if (note.on)
                    loudest = std::max(loudest, note.envelope);
                touch(voice.touch, note, i);
                const float target = note.on ? voice.touch.level : 0.0f;
                voice.amp += (target - voice.amp) * (target > voice.amp ? (voice.amp < voice.carried ? fHandOver : voice.catchUp.step(voice.amp, target, fAmpAttack))
                                                               : voice.handed ? fHandOver : fAmpRelease);
                if (!voice.on && voice.amp < 1e-5f)
                    voice.amp = 0.0f;
                note.amp = voice.amp;
                note.late = voice.late;
                if (channel)
                {
                    // (kept in order of pitch: there are six at most)
                    int k = chordNotes++;
                    for (; k > 0 && chord[k - 1].target > note.target; --k)
                        chord[k] = chord[k - 1];
                    chord[k] = note;
                    continue;
                }
                float l, r;
                synth->render(note, l, r);
                left += l;
                right += r;
            }
            if (channel && (chordNotes > 0 || ringing()))
                renderChord(chord, chordNotes, left, right);
            followPicks(loudest, loudest > 0.0f);
            left *= kPolyLevel;
            right *= kPolyLevel;
            finish(left, right);
            output(io, numChannels, i, left, right);
        }
    }

    // Single: keeps the lowest of the notes starting now (if it's not too soon after the last start) and silences the
    // other voices for it
    void singleStarts()
    {
        int start = -1;
        for (int v = 0; v < kVoices; ++v)
        {
            PolyVoice& voice = fPolyVoices[static_cast<size_t>(v)];
            if (!voice.onset || !voiceSynth(v))
                continue;
            if (start < 0 || voice.targetHz < fPolyVoices[static_cast<size_t>(start)].targetHz)
                start = v;
        }
        if (start < 0)
            return;
        const bool tooSoon = fSinceStart < kSingleWindow;
        for (int v = 0; v < kVoices; ++v)
        {
            if (v == start && !tooSoon)
                continue;
            fPolyVoices[static_cast<size_t>(v)].onset = false;
            if (!tooSoon)
                if (TrackedSynth* synth = voiceSynth(v))
                    synth->stopSounds();
        }
        if (!tooSoon)
            fSinceStart = 0.0;
    }

    // The voices take up a frame of notes: new notes get a voice, ended ones release theirs
    void takeFrame(const TrackedInput::Frame& f)
    {
        for (PolyVoice& voice : fPolyVoices)
        {
            if (voice.band >= 0 && !f.sounding[static_cast<size_t>(voice.band)])
            {
                voice.on = false;
                voice.since = 0.0;
                voice.lastBand = voice.band;
                voice.band = -1;
                // the melody's next note had started already: that one has the line now
                if (oneLine())
                    for (PolyVoice& next : fPolyVoices)
                        if (next.on && next.since < kMelodyGap && next.from == static_cast<int>(&voice - fPolyVoices.data()))
                        {
                            voice.handed = true;
                            next.carried = voice.amp;
                        }
            }
        }
        int playing = 0;
        for (const PolyVoice& voice : fPolyVoices)
            playing += voice.on && voice.since > kMelodyNote ? 1 : 0;
        if (playing > 1)
            for (PolyVoice& voice : fPolyVoices)
                voice.together = voice.together || voice.on;
        for (int b = 0; b < TrackedInput::kBands; ++b)
        {
            const auto k = static_cast<size_t>(b);
            if (!f.sounding[k])
                continue;
            int v = findVoice(b);
            bool fresh = false;
            if (v < 0)
            {
                v = takeVoice(b, fresh);
                if (v < 0)
                    continue;
            }
            PolyVoice& voice = fPolyVoices[static_cast<size_t>(v)];
            const int before = fresh ? melodyVoice() : -1;
            if (voice.band != b || f.start[k])
            {
                voice.onset = true;
                voice.late = f.late[k];
                voice.catchUp.start(voice.late);
            }
            if (voice.band != b)
            {
                voice.since = 0.0;
                voice.together = false;
                voice.handed = false;
                voice.carried = 0.0f;
                voice.from = before;
            }
            voice.band = b;
            voice.on = true;
            voice.level = f.level[k];
            const double hz = fInput.bandHz(b);
            if (hz > 0.0 && (hz != voice.trackedHz || fresh))
            {
                voice.trackedHz = hz;
                voice.targetHz = voiceSynth(v)->targetHz(hz);
                if (fresh)
                {
                    // (its own last note may be the one before, taken up again)
                    const double from = before >= 0 ? fPolyVoices[static_cast<size_t>(before)].pitch.hz() : voice.targetHz;
                    voice.pitch.jump(from);
                }
                voice.pitch.aim(voice.targetHz, voice.onset || voice.touch.since < kYoung);
            }
        }
    }

    int findVoice(int band) const
    {
        for (int v = 0; v < kVoices; ++v)
            if (fPolyVoices[static_cast<size_t>(v)].band == band)
                return v;
        return -1;
    }

    // The voice a new note's glides on from: that of the one note before it in a melody, still playing or just ended, so that
    // Glide works on single notes as it does in Mono. -1 (it starts at its own pitch) after a rest, among other notes, or
    // as part of a strum
    int melodyVoice() const
    {
        const PolyVoice* before = nullptr;
        for (const PolyVoice& voice : fPolyVoices)
        {
            if (voice.on ? voice.since < kMelodyNote || (before && before->on) : voice.since > kMelodyGap)
            {
                if (voice.on)
                    return -1;
                continue;
            }
            if (!before || voice.on || (!before->on && voice.since < before->since))
                before = &voice;
        }
        return before && !before->together ? static_cast<int>(before - fPolyVoices.data()) : -1;
    }

    // A voice for a new note: one that just ended a semitone or two away carries on (a bend or slide: it glides
    // there, and it's `fresh` = false); else a silent one, else the quietest released one
    int takeVoice(int band, bool& fresh)
    {
        int best = -1;
        for (int v = 0; v < kVoices; ++v)
        {
            const PolyVoice& voice = fPolyVoices[static_cast<size_t>(v)];
            if (!voiceSynth(v) || voice.band >= 0 || voice.amp <= 0.0f || std::abs(voice.lastBand - band) > 2)
                continue;
            if (best < 0 || voice.amp > fPolyVoices[static_cast<size_t>(best)].amp)
                best = v;
        }
        // ... or, for a synth of one line, the melody's last note, if it has ended
        if (best < 0 && oneLine())
            if (const int before = melodyVoice(); before >= 0 && fPolyVoices[static_cast<size_t>(before)].band < 0
                                                  && fPolyVoices[static_cast<size_t>(before)].amp > 0.0f)
                best = before;
        if (best >= 0)
        {
            fresh = false;
            return best;
        }
        for (int v = 0; v < kVoices; ++v)
        {
            const PolyVoice& voice = fPolyVoices[static_cast<size_t>(v)];
            if (!voiceSynth(v) || voice.band >= 0)
                continue;
            if (best < 0 || voice.amp < fPolyVoices[static_cast<size_t>(best)].amp)
                best = v;
        }
        fresh = true;
        return best;
    }

    // The level of your hard picks: up to a louder one in some 40 ms, down half a dB a second while you play
    void followPicks(float envelope, bool on)
    {
        if (!on)
            return;
        fReference = envelope > fReference ? fReference + (envelope - fReference) * fReferenceRise
                                           : std::max(kLeastReference, fReference * fReferenceFall);
    }

    void updateAmp()
    {
        fAmpAttack = 1.0f - EnvelopeFollower::coef(fSampleRate, std::max(1.0f, fAttackMs));
        fAmpRelease = 1.0f - EnvelopeFollower::coef(fSampleRate, std::max(1.0f, fReleaseMs));
        fCatchUp.prepare(fSampleRate, fAttackMs);
        for (PolyVoice& voice : fPolyVoices)
            voice.catchUp.prepare(fSampleRate, fAttackMs);
    }

    void updateGlide() { fGlideCoef = 1.0 - EnvelopeFollower::coef(fSampleRate, std::max(0.1f, fGlideMs)); }

    TrackedInput fInput;
    double fTrackedHz = 0.0;
    double fSinceStart = 1e9; // Poly, Single: seconds since the last start
    Smoother fMix, fDry;
    double fOctaveRatio = 1.0;
    float fAttackMs = 5.0f, fReleaseMs = 30.0f, fGlideMs = 10.0f;
    double fTargetHz = 110.0;
    NotePitch fPitch;
    Touch fTouch;
    float fFollow = 1.0f;
    double fGlideCoef = 1.0;
    float fAmp = 0.0f;
    CatchUp fCatchUp;
    bool fWasOn = false;
    float fAmpAttack = 1.0f, fAmpRelease = 1.0f, fHandOver = 1.0f;
    float fPlayRise = 1.0f, fPlayFall = 1.0f;
    float fReference = kFirstReference, fReferenceRise = 0.001f, fReferenceFall = 1.0f;
    bool fSnap = true;
    uint32_t fMaxFrames = 0;
    std::array<PolyVoice, kVoices> fPolyVoices {};
    std::array<std::unique_ptr<TrackedSynth>, kVoices> fVoiceSynths {}; // [0] unused: the first voice is this synth
    std::array<float, kParamsPerSlot> fParamValues {};
    std::array<bool, kParamsPerSlot> fParamSet {};
};

// The synth as a block: its controls also go to its voices in Poly, which are more of the same synth. Every synth's
// descriptor makes a Voiced<ItsBlock>.
template <class Synth>
class Voiced final : public Synth {
public:
    void setParam(int index, float value) override
    {
        Synth::setParam(index, value);
        this->forwardParam(index, value);
    }

protected:
    std::unique_ptr<TrackedSynth> makeVoice() const override { return std::make_unique<Synth>(); }
};

} // namespace lunarrig
