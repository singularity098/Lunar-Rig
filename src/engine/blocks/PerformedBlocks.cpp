// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Brass, the Violin, the Woodwinds and the Harmonica & Accordion (InstrumentBlocks.hpp): your notes played with
// what real players' notes are made of (dsp/PerformedTone.hpp).

#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/Fdn.hpp"
#include "engine/dsp/PerformedTone.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

namespace lunarrig {

namespace {

constexpr const char* kOctaveNames[] = { "-2", "-1", "0", "+1" };
constexpr float kTwoPi = 6.2831853f;
constexpr float kDefaultRoom = 25.0f; // %

// What they share: turning your picks into strokes or breaths. A pick starts a note afresh; a new pitch without one (a
// hammer-on, a slide) carries the note over to it. The note is held while your string rings, fading far less than the
// string does; how hard you pick, against how hard you've been picking, is how loud and bright it's played.
class PerformedSynth : public TrackedSynth {
public:
    bool configure(const nlohmann::json& config) override
    {
        // a block saved before Room was there has 0 in its slot, until the window opens: the default instead
        fHasRoom = fAlwaysRoom || (config.is_object() && config.contains(kPerformedRoomKey));
        updateRoom();
        return TrackedSynth::configure(config);
    }

protected:
    static constexpr int kMaxPlayers = 5;
    static constexpr int kBlock = PerformedTone::kBlock;
    static constexpr float kFall = 9.0f; // dB a second
    static constexpr float kCut = 0.009f; // s: the bow turns, the tongue stops the air (as deep in 0.014 until 2026-12-25)
    static constexpr float kQuicker = 0.4f; // the attack's time while it catches up with the pick
    static constexpr float kMostBreath = 0.04f; // a start's breath against its note: 14 dB under it (power)

    // The note at a control update
    struct Moment {
        double hz = 220.0;
        float loudness = 0.0f;  // 0..1: how hard the note is played now
        float envelope = 0.0f;  // 0..1: its start and end
        float since = 0.0f;     // s since its pick
        float speaking = 0.0f;  // s since the note before it was cut short and it could start (under 0: not yet)
        bool again = false;     // picked while another sounded

        // The burst of air a note starts with, 0..1, gone after some `seconds`. Never over the note before: that one is
        // still at its full level when the pick comes, and the burst on it was a harsh crack.
        float burst(float seconds) const
        {
            if (speaking < 0.0f)
                return 0.0f;
            // (a note out of silence brings its own rise)
            return std::exp(-speaking / seconds) * (again ? 1.0f - std::exp(-speaking / 0.0025f) : 1.0f);
        }
    };

    // The pedal's say in how a player plays the moment
    virtual void shape(const Moment& now, PerformedTone::Controls& controls) = 0;

    void prepareVoice() override
    {
        fRoom.prepare(fSampleRate, 1.0);
        fRoom.setSize(0.42);
        fRoom.setDecay(0.7);
        fRoom.setDamping(4500.0);
    }

    void resetVoice() override
    {
        for (PerformedTone& player : fPlayers)
            player.reset();
        fRoom.reset();
        fCount = 0;
        fStroke = fWasOn = fSounding = false;
        fEnvelope = 0.0f;
        fDip = fHead = 0.0f;
        fAgain = false;
        fSince = fGap = 10.0f; // since the last pick, and between it and the one before
        fLevel = fPlayed = -60.0f;
        fWaiting.fill(-1);
    }

    void render(const Note& note, float& left, float& right) override
    {
        // (a pick heard only after its note was started isn't another one; nor, after a note on its own, is one so soon
        // after it that it could only be a tremolo's: the tracker hears some picks twice, 55 to 65 ms apart)
        const bool late = fSince < (fGap > 0.2f ? 0.075f : 0.045f) && std::fabs(std::log2(note.target / fTarget)) < 0.5 / 12.0;
        fStroke = fStroke || (note.on && ((note.onset && !(fWasOn && late)) || !fWasOn));
        fWasOn = note.on;
        left = right = 0.0f;
        if (!note.on && !fSounding)
            return;
        if (fCount == 0)
            control(note);
        fCount = (fCount + 1) % kBlock;
        for (int p = 0; p < fPlaying; ++p)
        {
            float l, r;
            fPlayers[static_cast<size_t>(p)].render(l, r);
            left += l * fPlayerLeft[static_cast<size_t>(p)];
            right += r * fPlayerRight[static_cast<size_t>(p)];
        }
        left *= fOut;
        right *= fOut;
    }

    void finish(float& left, float& right) override
    {
        if (fRoomLevel <= 0.0f)
            return;
        float l, r;
        fRoom.process(left, right, l, r);
        left += l * fRoomLevel;
        right += r * fRoomLevel;
    }

    // One player in the middle, or a section
    void setPlayers(int count)
    {
        static constexpr float kPan[kMaxPlayers] = { 0.0f, -0.7f, 0.7f, -0.35f, 0.4f };
        fPlaying = count;
        for (size_t p = 0; p < kMaxPlayers; ++p)
        {
            const float gain = count > 1 ? 1.2f / std::sqrt(static_cast<float>(count)) : 1.0f;
            const float pan = count > 1 ? kPan[p] : 0.0f;
            fPlayerLeft[p] = gain * std::sqrt(1.0f - pan);
            fPlayerRight[p] = gain * std::sqrt(1.0f + pan);
        }
    }

    int players() const { return fPlaying; }

    void setRoom(float percent)
    {
        fRoomPercent = percent;
        updateRoom();
    }

    std::array<PerformedTone, kMaxPlayers> fPlayers;
    float fAttackMs = 40.0f, fReleaseMs = 150.0f, fGlideMs = 30.0f;
    float fRange = 14.0f; // dB between playing softly and hard
    float fOut = 0.1f;
    bool fAlwaysRoom = false; // Room was there from the start

private:
    void updateRoom() { fRoomLevel = 0.016f * (fHasRoom ? fRoomPercent : kDefaultRoom); }

    void control(const Note& note)
    {
        const auto dt = static_cast<float>(kBlock / fSampleRate);
        const auto slew = [dt](float ms) { return 1.0f - std::exp(-dt / (std::max(0.5f, ms) * 0.001f)); };
        const float level = 20.0f * std::log10(std::max(1e-6f, note.envelope) / note.reference);
        fSince += dt;
        if (fStroke)
        {
            const bool fresh = fEnvelope < 0.03f;
            fStroke = false;
            fTarget = note.target;
            fGlide = 8.0f;
            if (fresh)
            {
                fPitch = std::log2(fTarget);
                fEnvelope = 0.0f;
            }
            if (fSince > 0.045f)
                fGap = fSince;
            fAgain = !fresh;
            // (the note was picked `late` ms ago: the attack catches up with where it would be by now, as TrackedSynth's CatchUp)
            fHead = 1.0f - std::exp(-std::max(0.0f, std::min(60.0f, note.late) - (fresh ? 0.0f : 1000.0f * kCut)) / (fAttackMs / 2.5f));
            fDip = fresh ? 0.0f : kCut;
            fSince = 0.0f;
            fLevel = std::max(level, fresh ? -60.0f : fLevel - 6.0f);
            for (int p = 0; p < fPlaying; ++p)
                fWaiting[static_cast<size_t>(p)] = p * 5; // a section doesn't start as one: 3 ms apart
        }
        else if (note.on)
        {
            // carried over to another note, or the string's own small movements
            if (std::fabs(std::log2(note.target / fTarget)) > 0.7 / 12.0)
                fGlide = fGlideMs;
            else if (fSince > 0.1f && std::fabs(std::log2(note.target) - fPitch) < 0.3 / 12.0)
                fGlide = 25.0f;
            fTarget = note.target;
        }
        fPitch += (std::log2(fTarget) - fPitch) * slew(fGlide / 2.0f);
        if (note.on)
            fLevel += (level - fLevel) * slew(level > fLevel ? (fSince < 0.06f ? 6.0f : 40.0f) : 90.0f);
        // the player holds the note: it falls off by kFall at most, however fast the string does
        fPlayed = fSince < 0.12f ? fLevel : std::max(fLevel, fPlayed - kFall * dt);

        float target = note.on ? 1.0f : 0.0f;
        if (fDip > 0.0f)
        {
            fDip -= dt;
            target = 0.3f;
        }
        if (fDip <= 0.0f && fEnvelope >= fHead)
            fHead = 0.0f;
        fEnvelope += (target - fEnvelope) * slew(fDip > 0.0f ? 3.2f : target > fEnvelope ? (fHead > 0.0f ? kQuicker : 1.0f) * fAttackMs / 2.5f : fReleaseMs / 3.0f);
        fSounding = note.on || fEnvelope > 0.0005f;
        if (!fSounding)
            fEnvelope = 0.0f;

        Moment now;
        now.hz = std::exp2(fPitch);
        now.loudness = std::clamp(1.0f + fPlayed / 32.0f, 0.0f, 1.0f);
        now.envelope = fEnvelope;
        now.since = fSince;
        now.again = fAgain;
        now.speaking = fAgain ? fSince - kCut : fSince;
        // held far longer than the string holds it, but a volume pedal turned down still turns it down
        const float gate = std::clamp((fLevel + 52.0f) / 14.0f, 0.0f, 1.0f);
        const float gain = loudness(note) * fEnvelope * gate * std::exp2((now.loudness - 1.0f) * fRange / 6.02f);
        for (int p = 0; p < fPlaying; ++p)
        {
            const auto i = static_cast<size_t>(p);
            if (fWaiting[i] == 0)
                fPlayers[i].start(now.hz, now.loudness);
            if (fWaiting[i] >= 0)
                --fWaiting[i];
            static constexpr double kDetune[kMaxPlayers] = { 0.0, -7.0, 6.0, 11.0, -10.0 }; // cents
            PerformedTone::Controls controls;
            controls.hz = now.hz * std::exp2((fPlaying > 1 ? kDetune[i] : 0.0) / 1200.0);
            controls.gain = gain;
            controls.dynamic = now.loudness;
            shape(now, controls);
            if (fPlaying > 1)
                controls.rate *= 1.0f + 0.05f * static_cast<float>(p % 3 - 1);
            fPlayers[i].update(controls);
        }
    }

    int fPlaying = 1;
    std::array<float, kMaxPlayers> fPlayerLeft { 1, 1, 1, 1, 1 }, fPlayerRight { 1, 1, 1, 1, 1 };
    std::array<int, kMaxPlayers> fWaiting {};
    int fCount = 0;
    bool fStroke = false, fWasOn = false, fSounding = false, fAgain = false;
    double fTarget = 220.0, fPitch = 7.78; // Hz; log2 of Hz
    float fGlide = 8.0f, fEnvelope = 0.0f, fDip = 0.0f, fHead = 0.0f, fSince = 10.0f, fGap = 10.0f, fLevel = -60.0f, fPlayed = -60.0f;
    Fdn fRoom;
    float fRoomPercent = 0.0f, fRoomLevel = 0.0f;
    bool fHasRoom = true;
};

// ---------------------------------------------------------------------------------------------------------------------
// Brass

constexpr const char* kMuteNames[] = { "Open", "Harmon", "Straight" };

// A knob's value for a type: its natural one where the knob is at its default, 0 and 100 the same for all
float natural(float value, float def, float itsOwn)
{
    return value <= def ? itsOwn * value / def : itsOwn + (100.0f - itsOwn) * (value - def) / (100.0f - def);
}

struct Horn {
    const char* name;
    const char* tone;
    const char* motion;
    const char* muted[2];   // with a Harmon and a straight mute (a horn's player has a hand or a mute in the bell)
    float out;              // the level
    float speak;            // how many times longer than a trumpet's its notes take to speak
    float lips, rate;       // its players' vibrato at the knob's default: cents, Hz
    // what the knobs' defaults stand for (natural()), so a type sounds right as soon as it's picked, %
    float bright, room;
    int octave = 0;         // up from the note played, so that it's in its range on a guitar
};

// (the Trumpet first: blocks from before there was a Type have a 0 there)
constexpr Horn kHorns[] = {
    { "Trumpet", "trumpet", "trumpet", { "harmon", "straight" }, 0.065f, 1.0f, 12.8f, 5.2f, 60.0f, 25.0f },
    { "Piccolo Trumpet", "piccolotrumpet", "trumpet", { "harmon", "straight" }, 0.055f, 0.8f, 10.0f, 5.6f, 60.0f, 30.0f, 1 },
    { "Flugelhorn", "flugelhorn", "horn", { "harmon", "straight" }, 0.075f, 1.3f, 12.0f, 4.9f, 55.0f, 30.0f },
    { "French Horn", "horn", "horn", { "hornmute", "hornmute" }, 0.075f, 1.7f, 4.0f, 4.6f, 58.0f, 45.0f },
    { "Trombone", "trombone", "trombone", { "harmonlow", "straightlow" }, 0.07f, 1.3f, 14.0f, 5.0f, 60.0f, 25.0f, -1 },
    { "Bass Trombone", "basstrombone", "trombone", { "harmonlow", "straightlow" }, 0.075f, 1.5f, 11.0f, 4.8f, 60.0f, 25.0f, -1 },
    { "Tuba", "tuba", "tuba", { "straighttuba", "straighttuba" }, 0.07f, 1.8f, 5.0f, 4.6f, 60.0f, 25.0f, -1 },
};
constexpr int kHornCount = static_cast<int>(std::size(kHorns));
constexpr const char* kHornNames[] = { "Trumpet", "Piccolo Trumpet", "Flugelhorn", "French Horn", "Trombone", "Bass Trombone", "Tuba" };
static_assert(std::size(kHornNames) == std::size(kHorns));
constexpr float kHornBright = 60.0f, kHornVibrato = 40.0f;

class TrumpetBlock : public PerformedSynth {
public:
    TrumpetBlock()
    {
        fRange = 13.0f;
        updateType();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kTrumpetParamType:
            fType = std::clamp(static_cast<int>(value), 0, kHornCount - 1);
            updateType();
            break;
        case kTrumpetParamSection:
            fSection = value >= 0.5f;
            setPlayers(fSection ? kMaxPlayers : 1);
            updateType();
            break;
        case kTrumpetParamBright:
        case kTrumpetParamVibrato:
        case kTrumpetParamRoom:
        case kTrumpetParamOctave:
        case kTrumpetParamAttack:
            fKnobs[static_cast<size_t>(index)] = value;
            updateKnobs();
            break;
        case kTrumpetParamGrowl:   fGrowl = value / 100.0f; break;
        case kTrumpetParamScoop:   fScoop = value; break;
        case kTrumpetParamMute:
            fMute = std::clamp(static_cast<int>(value), 0, 2);
            updateType();
            break;
        case kTrumpetParamRelease:
            fReleaseMs = value;
            setRelease(value);
            break;
        case kTrumpetParamGlide:  fGlideMs = value; break;
        case kTrumpetParamMix:    setMix(value); break;
        case kTrumpetParamPickFilter: setPickFilter(value); break;
        case kTrumpetParamTrack:  setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        PerformedSynth::prepareVoice();
        for (size_t p = 0; p < kMaxPlayers; ++p)
            fPlayers[p].prepare(fSampleRate, 0.25f, true, 0x7a3u + 91u * static_cast<uint32_t>(p));
        updateType();
    }

    void shape(const Moment& now, PerformedTone::Controls& controls) override
    {
        const Horn& horn = kHorns[fType];
        // (once a control update, though a section's players each ask)
        const float dt = static_cast<float>(kBlock / fSampleRate) / static_cast<float>(players());
        // the lips' vibrato (a trombone's is the slide's), from a quarter second into the note: more in the loudness and the
        // tone than a string's
        fVibratoPhase += horn.rate * dt * (1.0f + 0.06f * std::sin(kTwoPi * fWander));
        fVibratoPhase -= std::floor(fVibratoPhase);
        fWander += 0.31f * dt;
        fWander -= std::floor(fWander);
        const float depth = std::clamp((now.since - 0.25f) / 0.35f, 0.0f, 1.0f) / kHornVibrato * 100.0f * fVibrato;
        const float wave = depth * std::sin(kTwoPi * fVibratoPhase);
        const float swell = 0.4f * wave * std::min(1.0f, horn.lips / 12.0f);
        // the growl: the throat's flutter over the lips', hardest at the start of a hard note
        fGrowlPhase += (25.0f + 3.0f * std::sin(kTwoPi * fWander)) * dt;
        fGrowlPhase -= std::floor(fGrowlPhase);
        const float growl = fGrowl * (0.15f + 0.85f * std::exp(-now.since / 0.18f)) * now.loudness;
        const float flutter = growl * (0.5f + 0.5f * std::sin(kTwoPi * fGrowlPhase));

        const float cents = -fScoop * std::exp(-now.since / 0.04f) + horn.lips * wave - 12.0f * flutter;
        controls.hz *= std::exp2(cents / 1200.0f);
        // brass opens up as it speaks, and with how hard it's blown
        const float opening = now.envelope * now.envelope;
        controls.dynamic = std::clamp(now.loudness * (0.35f + 0.65f * opening) + 0.9f * (fBright - 0.6f) + 0.10f * swell - 0.35f * flutter,
                                      0.0f, 1.15f);
        controls.gain *= std::exp2(0.25f * swell - 1.1f * flutter);
        controls.noise = 1.0f + 2.0f * growl;
        controls.burst = 1.0f + 5.0f * now.burst(0.012f); // the tongue
        controls.mostNoise = kMostBreath;
    }

private:
    void updateType()
    {
        const Horn& horn = kHorns[fType];
        // (the low brass's straight mute is a small one's, made bigger, and peaky; so is a section of them)
        const bool low = horn.octave < 0;
        fOut = horn.out * (low && fMute == 2 ? 0.7f : 1.0f) * (low && fSection ? 0.82f : 1.0f);
        const char* tone = fMute == 0 ? horn.tone : horn.muted[fMute - 1];
        for (PerformedTone& player : fPlayers)
            player.setInstrument(&PerformanceData::builtin(tone), &PerformanceData::builtin(horn.motion));
        updateKnobs();
    }

    void updateKnobs()
    {
        const Horn& horn = kHorns[fType];
        const auto knob = [this](int index) { return fKnobs[static_cast<size_t>(index)]; };
        fBright = natural(knob(kTrumpetParamBright), kHornBright, horn.bright) / 100.0f;
        fVibrato = knob(kTrumpetParamVibrato) / 100.0f;
        fAttackMs = knob(kTrumpetParamAttack) * horn.speak;
        setRoom(natural(knob(kTrumpetParamRoom), kDefaultRoom, horn.room));
        setOctave(knob(kTrumpetParamOctave) + static_cast<float>(horn.octave));
    }

    int fType = 0, fMute = 0;
    bool fSection = false;
    std::array<float, kTrumpetParamCount> fKnobs { kHornBright, 0.0f, 0.0f, kHornVibrato, 0.0f, 25.0f, 0.0f, 2.0f,
                                                   0.0f, 0.0f, 0.0f, 0.0f, kDefaultRoom }; // as set (TrumpetParam)
    float fBright = 0.6f, fGrowl = 0.0f, fScoop = 20.0f, fVibrato = 0.4f;
    float fVibratoPhase = 0.0f, fGrowlPhase = 0.0f, fWander = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// Violin

constexpr const char* kViolinBodyNames[] = { "Violin", "Viola", "Cello" };
constexpr const char* kViolinBodyIds[] = { "violin", "viola", "cello" };

class ViolinBlock : public PerformedSynth {
public:
    ViolinBlock()
    {
        fRange = 19.0f;
        fOut = 0.1f;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kViolinParamBody:
            fBody = std::clamp(static_cast<int>(value), 0, 2);
            updateBody();
            break;
        case kViolinParamVibrato: fVibrato = value / 50.0f; break;
        case kViolinParamRate:    fRate = value / 5.0f; break; // (the recorded players' own is about 5 Hz)
        case kViolinParamBow:     fBow = value / 30.0f; break;
        case kViolinParamEnsemble: setPlayers(value >= 0.5f ? kMaxPlayers : 1); break;
        case kViolinParamAttack:  fAttackMs = value; break;
        case kViolinParamRelease:
            fReleaseMs = value;
            setRelease(value);
            break;
        case kViolinParamOctave:  setOctave(value); break;
        case kViolinParamGlide:   fGlideMs = value; break;
        case kViolinParamMix:     setMix(value); break;
        case kViolinParamPickFilter: setPickFilter(value); break;
        case kViolinParamTrack:   setTrack(value); break;
        case kViolinParamRoom:    setRoom(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        PerformedSynth::prepareVoice();
        for (size_t p = 0; p < kMaxPlayers; ++p)
            fPlayers[p].prepare(fSampleRate, 0.45f, false, 0xb0e5u + 77u * static_cast<uint32_t>(p));
        updateBody();
    }

    void shape(const Moment& now, PerformedTone::Controls& controls) override
    {
        // the vibrato comes in once the note is there, as a player's does
        // (the cello's motion is a double bass's, whose vibrato is narrower and whose bow is quieter)
        const bool cello = fBody == 2;
        controls.vibrato = (cello ? 1.9f : 1.0f) * fVibrato * (0.25f + 0.75f * std::clamp((now.since - 0.1f) / 0.3f, 0.0f, 1.0f));
        controls.rate = fRate;
        controls.noise = (cello ? 1.9f : 1.0f) * fBow * (1.0f + 2.0f * std::exp(-now.since / 0.035f)); // the bow's bite
        // a stroke takes hold of the string at once and then swells as the bow gets moving: without it, the judge of
        // these sounds (docs/Architecture.md 4.11) hears a saxophone
        controls.gain *= std::exp2(-1.35f * std::exp(-now.since / (0.0022f * fAttackMs)));
        controls.dynamic = std::min(1.1f, now.loudness + 0.15f * std::exp(-now.since / 0.06f));
    }

private:
    void updateBody()
    {
        for (PerformedTone& player : fPlayers)
            player.setInstrument(&PerformanceData::builtin(kViolinBodyIds[fBody]), &PerformanceData::builtin(fBody == 2 ? "bass" : "violin"));
        // (a dB or so less on the bigger two since their attacks come sooner, on their loudest low notes: 2026-12-25)
        fOut = fBody == 2 ? 0.087f : fBody == 1 ? 0.094f : 0.1f;
    }

    int fBody = 0;
    float fVibrato = 1.0f, fRate = 1.0f, fBow = 1.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// The woodwinds, all in the Woodwinds pedal: saxophones, flutes and clarinets. One player, three families: they differ
// in what they play from and in how much of each habit is a player's own.

struct Wind {
    float out, range;    // the level, and dB between playing softly and hard
    float vibrato;       // the recorded vibrato's depth at 100 % ...
    float lips;          // ... and, for a player recorded without one, cents of our own
    float breath;        // the recorded breath's level at 100 %
    float chiff;         // how much more of it a note starts with
    float opening;       // how much of the tone comes with the note's swell
    // what the knobs' defaults stand for (natural()), so a type sounds right as soon as it's picked, % (Breath's is
    // kWindBreath, no longer its default)
    float bright, breathy, scooped, vibrating, room;
};

constexpr Wind kSaxophone { 0.07f, 15.0f, 4.0f, 0.0f, 2.86f, 5.0f, 0.55f, 65.0f, 25.0f, 15.0f, 45.0f, 25.0f };
constexpr Wind kFlute { 0.075f, 13.0f, 3.0f, 0.0f, 4.0f, 7.0f, 0.4f, 40.0f, 45.0f, 5.0f, 50.0f, 25.0f };
constexpr Wind kClarinet { 0.08f, 17.0f, 0.0f, 40.0f, 3.0f, 4.0f, 0.55f, 45.0f, 25.0f, 2.5f, 10.0f, 40.0f };

struct WindType {
    const char* name;
    const Wind* wind;
    const char* tone;
    const char* motion;
    int octave = 0; // up from the note played, so that it's in its range on a guitar
};

// (a family's from the smallest to the biggest)
constexpr WindType kWindTypes[] = {
    { "Soprano Sax", &kSaxophone, "soprano", "sopranovib" },
    { "Alto Sax", &kSaxophone, "alto", "tenorvib" },
    { "Tenor Sax", &kSaxophone, "tenor", "tenorvib" },
    { "Baritone Sax", &kSaxophone, "baritone", "tenorvib" },
    { "Piccolo", &kFlute, "piccolo", "flutevib", 1 },
    { "Flute", &kFlute, "flute", "flutevib", 1 },
    { "Alto Flute", &kFlute, "altoflute", "flutevib" },
    { "Bass Flute", &kFlute, "bassflute", "flutevib" },
    { "Clarinet", &kClarinet, "clarinet", "clarinetplay" },
    { "Alto Clarinet", &kClarinet, "altoclarinet", "clarinetplay" },
    { "Bass Clarinet", &kClarinet, "bassclarinet", "clarinetplay" },
};
constexpr int kWindTypeCount = static_cast<int>(std::size(kWindTypes));
constexpr int kTenor = 2;
constexpr const char* kWindNames[] = { "Soprano Sax", "Alto Sax", "Tenor Sax", "Baritone Sax", "Piccolo", "Flute",
                                       "Alto Flute", "Bass Flute", "Clarinet", "Alto Clarinet", "Bass Clarinet" };
static_assert(std::size(kWindNames) == std::size(kWindTypes));
// the knobs' defaults, %: the tenor's. (Breath's is 0 since 2026-12-24, the owner's call: "it actually just doesn't sound
// very good"; kWindBreath is where the player's own is, so blocks saved before sound as they did)
constexpr float kWindBright = 65.0f, kWindBreath = 25.0f, kWindScoop = 15.0f, kWindVibrato = 45.0f;
constexpr float kScoopCents = 200.0f; // at 100 %

class WindBlock : public PerformedSynth {
public:
    WindBlock()
    {
        fAlwaysRoom = true;
        updateType();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kWindParamType:
            fType = std::clamp(static_cast<int>(value), 0, kWindTypeCount - 1);
            updateType();
            break;
        case kWindParamBright:
        case kWindParamBreath:
        case kWindParamScoop:
        case kWindParamVibrato:
        case kWindParamRoom:
        case kWindParamOctave:
            fKnobs[static_cast<size_t>(index)] = value;
            updateKnobs();
            break;
        case kWindParamGrowl:   fGrowl = value / 100.0f; break;
        case kWindParamSection: setPlayers(value >= 0.5f ? kMaxPlayers : 1); break;
        case kWindParamAttack:  fAttackMs = value; break;
        case kWindParamRelease:
            fReleaseMs = value;
            setRelease(value);
            break;
        case kWindParamGlide:   fGlideMs = value; break;
        case kWindParamMix:     setMix(value); break;
        case kWindParamPickFilter: setPickFilter(value); break;
        case kWindParamTrack:   setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        PerformedSynth::prepareVoice();
        for (size_t p = 0; p < kMaxPlayers; ++p)
            fPlayers[p].prepare(fSampleRate, 0.25f, true, 0x5a8u + 91u * static_cast<uint32_t>(p));
        updateType();
    }

    void resetVoice() override
    {
        PerformedSynth::resetVoice();
        fRasp = 0.0f;
    }

    void render(const Note& note, float& left, float& right) override
    {
        PerformedSynth::render(note, left, right);
        if (fRasp < 1e-4f)
            return;
        // the growl: the player sings into the instrument, and the reed (or the flute's jet of air) moves with the
        // voice as well as with the note
        fVoice += fVoiceStep;
        fVoice -= std::floor(fVoice);
        const float s = 0.5f + 0.5f * std::sin(kTwoPi * fVoice);
        const float gain = 1.0f + fRasp * (0.6f - 1.6f * s * s);
        left *= gain;
        right *= gain;
    }

    void shape(const Moment& now, PerformedTone::Controls& controls) override
    {
        const float growl = fGrowl * (0.55f + 0.45f * std::exp(-now.since / 0.25f)) * (0.4f + 0.6f * now.loudness);
        // the jaw's vibrato comes once the note is there
        const float depth = fVibrato * (0.1f + 0.9f * std::clamp((now.since - 0.2f) / 0.4f, 0.0f, 1.0f));
        advance(now, growl);
        const float wave = fWind->lips > 0.0f ? depth * std::sin(kTwoPi * fPulse) : 0.0f;

        controls.hz *= std::exp2((fWind->lips * wave - fScoop * std::exp(-now.since / 0.045f)) / 1200.0f);
        controls.vibrato = fWind->lips > 0.0f ? 1.0f : fWind->vibrato * depth;
        controls.gain *= std::exp2(0.15f * wave);
        const float opening = 1.0f - fWind->opening + fWind->opening * now.envelope * now.envelope;
        controls.dynamic = std::clamp(now.loudness * opening + 0.9f * (fBright - 0.5f) + 0.1f * wave + 0.25f * growl, 0.0f, 1.15f);
        // the tongue lets the air go
        controls.noise = fBreath + 1.5f * growl;
        controls.burst = 1.0f + fWind->chiff * now.burst(0.013f);
        controls.mostNoise = kMostBreath;
    }

private:
    // Once a control update, though a section's players each ask: the voice and the vibrato they share
    void advance(const Moment& now, float growl)
    {
        const float dt = static_cast<float>(kBlock / fSampleRate) / static_cast<float>(players());
        fWander += 0.37f * dt;
        fWander -= std::floor(fWander);
        fPulse += (5.1f + 0.4f * std::sin(kTwoPi * fWander)) * dt;
        fPulse -= std::floor(fPulse);
        fRasp += (0.75f * growl - fRasp) * (1.0f - std::exp(-dt / 0.013f));
        // sung low, near the note some octaves down but never quite on it
        const double sung = now.hz * std::exp2(-std::ceil(std::log2(now.hz / 130.0))) * (1.02 + 0.03 * std::sin(kTwoPi * fWander));
        fVoiceStep = static_cast<float>(sung / fSampleRate);
    }

    void updateType()
    {
        const WindType& type = kWindTypes[fType];
        fWind = type.wind;
        fRange = fWind->range;
        fOut = fWind->out;
        // a section's others play the family's next sizes up and down, for its breadth
        static constexpr int kStep[kMaxPlayers] = { 0, -1, 0, 1, 0 };
        for (size_t p = 0; p < kMaxPlayers; ++p)
        {
            const int other = fType + kStep[p];
            const WindType& its = other >= 0 && other < kWindTypeCount && kWindTypes[other].wind == fWind ? kWindTypes[other] : type;
            fPlayers[p].setInstrument(&PerformanceData::builtin(its.tone), &PerformanceData::builtin(its.motion));
        }
        updateKnobs();
    }

    void updateKnobs()
    {
        const auto knob = [this](int index) { return fKnobs[static_cast<size_t>(index)]; };
        fBright = natural(knob(kWindParamBright), kWindBright, fWind->bright) / 100.0f;
        fBreath = natural(knob(kWindParamBreath), kWindBreath, fWind->breathy) / 100.0f * fWind->breath;
        fScoop = natural(knob(kWindParamScoop), kWindScoop, fWind->scooped) / 100.0f * kScoopCents;
        fVibrato = natural(knob(kWindParamVibrato), kWindVibrato, fWind->vibrating) / 100.0f;
        setRoom(natural(knob(kWindParamRoom), kDefaultRoom, fWind->room));
        setOctave(knob(kWindParamOctave) + static_cast<float>(kWindTypes[fType].octave));
    }

    int fType = kTenor;
    const Wind* fWind = &kSaxophone;
    std::array<float, kWindParamCount> fKnobs { 0.0f, kWindBright, 0.0f, 0.0f, kWindScoop, kWindVibrato, 0.0f, 0.0f,
                                                0.0f, 2.0f, 0.0f, kDefaultRoom }; // as set (WindParam)
    float fBright = 0.5f, fBreath = 0.0f, fGrowl = 0.0f, fScoop = 0.0f, fVibrato = 0.4f;
    float fRasp = 0.0f, fVoice = 0.0f, fVoiceStep = 0.0f, fWander = 0.0f, fPulse = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
// The free reeds, all in the Harmonica & Accordion pedal: a blues harp, a chromatic harmonica and an accordion

struct Reeds {
    const char* name;
    const char* tone;
    const char* motion;
    float out, range;
    float vibrato;       // the recorded vibrato's depth at 100 %
    // what the knobs' defaults stand for (natural()), so a type sounds right as soon as it's picked, %
    float bright, hands, bend, room;
    int octave;          // up from the note played, so that it's in its range on a guitar
};
constexpr Reeds kReeds[] = {
    { "Harmonica", "harmonica", "harmonicavib", 0.065f, 13.0f, 2.0f, 70.0f, 40.0f, 25.0f, 25.0f, 1 },
    { "Chromatic", "chromatic", "chromaticvib", 0.065f, 13.0f, 2.0f, 70.0f, 15.0f, 5.0f, 35.0f, 1 },
    // (its bellows hold every reed alike: nothing bends, and there are no hands round it)
    { "Accordion", "accordion", "accordion", 0.065f, 9.0f, 2.5f, 50.0f, 0.0f, 0.0f, 30.0f, 0 },
};
constexpr int kReedCount = static_cast<int>(std::size(kReeds));
constexpr const char* kReedNames[] = { "Harmonica", "Chromatic", "Accordion" };
static_assert(std::size(kReedNames) == std::size(kReeds));
constexpr float kReedHands = 40.0f, kReedBend = 25.0f, kReedVibrato = 40.0f;

class HarmonicaBlock : public PerformedSynth {
public:
    HarmonicaBlock()
    {
        fAlwaysRoom = true;
        updateType();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kHarpParamType:
            fType = std::clamp(static_cast<int>(value), 0, kReedCount - 1);
            updateType();
            break;
        case kHarpParamBright:
        case kHarpParamHands:
        case kHarpParamBend:
        case kHarpParamVibrato:
        case kHarpParamRoom:
        case kHarpParamOctave:
            fKnobs[static_cast<size_t>(index)] = value;
            updateKnobs();
            break;
        case kHarpParamBreath:  fBreath = value / 25.0f; break; // (25%: as recorded; 0 by default, owner, 2026-12-24)
        case kHarpParamGrit:    fGrit = value / 100.0f; break;
        case kHarpParamMusette: setPlayers(value >= 0.5f ? 3 : 1); break;
        case kHarpParamAttack:  fAttackMs = value; break;
        case kHarpParamRelease:
            fReleaseMs = value;
            setRelease(value);
            break;
        case kHarpParamGlide:   fGlideMs = value; break;
        case kHarpParamMix:     setMix(value); break;
        case kHarpParamPickFilter: setPickFilter(value); break;
        case kHarpParamTrack:   setTrack(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        PerformedSynth::prepareVoice();
        for (size_t p = 0; p < kMaxPlayers; ++p)
            fPlayers[p].prepare(fSampleRate, 0.2f, true, 0x4a2u + 91u * static_cast<uint32_t>(p));
        const auto pole = [this](double hz) { return 1.0f - std::exp(-kTwoPi * static_cast<float>(hz / fSampleRate)); };
        fShelfCoef = pole(1700.0);
        fCupCoef = pole(1000.0);
        fMicLow = pole(220.0);
        fMicHigh = pole(4200.0);
        updateType();
    }

    void resetVoice() override
    {
        PerformedSynth::resetVoice();
        fFilters = {};
        fClosed = fClosedStep = 0.0f;
    }

    void render(const Note& note, float& left, float& right) override
    {
        PerformedSynth::render(note, left, right);
        fLoud = loudness(note);
        fClosed += fClosedStep;
        const auto shape = [this](float x, Filters& f) {
            // Bright, and the hands: closed round the harp they're a small box, dull and hollow, with a hum of its own
            f.shelf += (x - f.shelf) * fShelfCoef;
            const float y = f.shelf + (x - f.shelf) * fTilt;
            f.cup += (y - f.cup) * fCupCoef;
            f.cup2 += (f.cup - f.cup2) * fCupCoef;
            const float closed = 1.7f * f.cup - 0.5f * f.cup2;
            return y + (closed - y) * fClosed;
        };
        left = shape(left, fFilters[0]);
        right = shape(right, fFilters[1]);
    }

    void finish(float& left, float& right) override
    {
        // Grit: a cheap microphone in the player's hands, into a small amp turned up. What's under and over its voice goes,
        // and it's driven the same however hot your guitar is
        if (fGrit > 0.0f)
        {
            const float rest = std::tanh(0.25f);
            const float drive = 4.0f + 36.0f * fGrit * fGrit, scale = std::max(0.02f, fLoud);
            const auto amp = [&](float x, Filters& f) {
                f.low += (x - f.low) * fMicLow;
                const float in = (x - f.low) / scale * drive;
                const float hot = std::tanh(in + 0.25f) - rest; // (a tube's: one side goes first)
                f.high += (hot - f.high) * fMicHigh;
                f.high2 += (f.high - f.high2) * fMicHigh;
                const float wet = f.high2 * scale * 0.9f / std::pow(drive, 0.62f);
                return x + (wet - x) * std::min(1.0f, 2.5f * fGrit);
            };
            left = amp(left, fFilters[0]);
            right = amp(right, fFilters[1]);
        }
        PerformedSynth::finish(left, right);
    }

    void shape(const Moment& now, PerformedTone::Controls& controls) override
    {
        // (once a control update, though Musette's reeds each ask)
        const float dt = static_cast<float>(kBlock / fSampleRate) / static_cast<float>(players());
        fWander += 0.37f * dt;
        fWander -= std::floor(fWander);
        fFlutter += (5.3f + 0.7f * std::sin(kTwoPi * fWander)) * dt;
        fFlutter -= std::floor(fFlutter);
        // the hands open as the note starts (wah), and flutter once it's held
        const float held = std::clamp((now.since - 0.35f) / 0.5f, 0.0f, 1.0f);
        const float closed = std::max(std::exp(-now.since / 0.10f), held * (0.35f - 0.35f * std::cos(kTwoPi * fFlutter)));
        fClosedStep = (std::min(1.0f, 1.3f * fHands) * closed - fClosed) / (6.0f * kBlock); // (eased: hands take a moment)

        const float depth = fVibrato * (0.15f + 0.85f * std::clamp((now.since - 0.2f) / 0.4f, 0.0f, 1.0f));
        controls.hz *= std::exp2(-fBend * std::exp(-now.since / 0.055f) / 1200.0f);
        controls.vibrato = kReeds[fType].vibrato * depth;
        const float opening = 0.6f + 0.4f * now.envelope * now.envelope;
        controls.dynamic = std::clamp(now.loudness * opening + 0.4f * (fBright - 0.5f), 0.0f, 1.1f);
        controls.noise = fBreath;
        controls.burst = 1.0f + 3.0f * now.burst(0.015f);
        controls.mostNoise = kMostBreath;
    }

private:
    struct Filters {
        float shelf = 0.0f, cup = 0.0f, cup2 = 0.0f, low = 0.0f, high = 0.0f, high2 = 0.0f;
    };

    void updateType()
    {
        const Reeds& reeds = kReeds[fType];
        fRange = reeds.range;
        fOut = reeds.out;
        for (PerformedTone& player : fPlayers)
            player.setInstrument(&PerformanceData::builtin(reeds.tone), &PerformanceData::builtin(reeds.motion));
        updateKnobs();
    }

    void updateKnobs()
    {
        const Reeds& reeds = kReeds[fType];
        const auto knob = [this](int index) { return fKnobs[static_cast<size_t>(index)]; };
        fBright = natural(knob(kHarpParamBright), 50.0f, reeds.bright) / 100.0f;
        fTilt = std::exp2(2.4f * (fBright - 0.5f));
        fHands = natural(knob(kHarpParamHands), kReedHands, reeds.hands) / 100.0f;
        fBend = 2.0f * natural(knob(kHarpParamBend), kReedBend, reeds.bend); // cents: 200 at 100 %
        fVibrato = knob(kHarpParamVibrato) / 100.0f;
        setRoom(natural(knob(kHarpParamRoom), kDefaultRoom, reeds.room));
        setOctave(knob(kHarpParamOctave) + static_cast<float>(reeds.octave));
    }

    int fType = 0;
    std::array<float, kHarpParamCount> fKnobs { 0.0f, 50.0f, 0.0f, kReedHands, kReedBend, kReedVibrato, 0.0f, 0.0f,
                                                0.0f, 0.0f, 2.0f, 0.0f, kDefaultRoom }; // as set (HarmonicaParam)
    float fBright = 0.5f, fBreath = 0.0f, fHands = 0.4f, fBend = 50.0f, fVibrato = 0.4f, fGrit = 0.0f;
    float fTilt = 1.0f, fShelfCoef = 0.2f, fCupCoef = 0.1f, fMicLow = 0.03f, fMicHigh = 0.4f;
    float fClosed = 0.0f, fClosedStep = 0.0f, fFlutter = 0.0f, fWander = 0.0f, fLoud = 1.0f;
    std::array<Filters, 2> fFilters {};
};

} // namespace

const BlockDescriptor kTrumpetBlockDescriptor = {
    "trumpet",
    "Brass",
    Category::Synth,
    kTrumpetParamCount,
    {
        ParamSpec { "Bright", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Growl", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Scoop", "ct", 0.0f, 150.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Vibrato", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Mute", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kMuteNames },
        ParamSpec { "Attack", "ms", 1.0f, 500.0f, 25.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 2000.0f, 120.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 25.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
        ParamSpec { "Room", "%", 0.0f, 100.0f, kDefaultRoom, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, kHornCount - 1.0f, 0.0f, ParamScale::Choice, kHornNames },
        ParamSpec { "Section", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
    },
    [] { return std::unique_ptr<Block>(new Voiced<TrumpetBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "trumpet piccolo french horn bass trombone tuba flugelhorn cornet",
    true, // sampled
};

const BlockDescriptor kViolinBlockDescriptor = {
    "violin",
    "Violin",
    Category::Synth,
    kViolinParamCount,
    {
        ParamSpec { "Body", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kViolinBodyNames },
        ParamSpec { "Vibrato", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 3.0f, 8.0f, 5.5f, ParamScale::Linear },
        ParamSpec { "Bow", "%", 0.0f, 100.0f, 30.0f, ParamScale::Linear },
        ParamSpec { "Ensemble", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Attack", "ms", 1.0f, 2000.0f, 60.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 3000.0f, 250.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 40.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
        ParamSpec { "Room", "%", 0.0f, 100.0f, kDefaultRoom, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new Voiced<ViolinBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "viola cello strings",
    true, // sampled
};

const BlockDescriptor kSaxophoneBlockDescriptor = {
    "saxophone",
    "Woodwinds",
    Category::Synth,
    kWindParamCount,
    {
        ParamSpec { "Type", "", 0.0f, kWindTypeCount - 1.0f, kTenor, ParamScale::Choice, kWindNames },
        ParamSpec { "Bright", "%", 0.0f, 100.0f, kWindBright, ParamScale::Linear },
        ParamSpec { "Breath", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Growl", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Scoop", "%", 0.0f, 100.0f, kWindScoop, ParamScale::Linear },
        ParamSpec { "Vibrato", "%", 0.0f, 100.0f, kWindVibrato, ParamScale::Linear },
        ParamSpec { "Section", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Attack", "ms", 1.0f, 500.0f, 18.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 2000.0f, 120.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Room", "%", 0.0f, 100.0f, kDefaultRoom, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<WindBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "saxophone flute piccolo clarinet soprano alto tenor baritone bass",
    true, // sampled
};

const BlockDescriptor kHarmonicaBlockDescriptor = {
    "harmonica",
    "Harmonica & Accordion",
    Category::Synth,
    kHarpParamCount,
    {
        ParamSpec { "Type", "", 0.0f, kReedCount - 1.0f, 0.0f, ParamScale::Choice, kReedNames },
        ParamSpec { "Bright", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Breath", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Hands", "%", 0.0f, 100.0f, kReedHands, ParamScale::Linear },
        ParamSpec { "Bend", "%", 0.0f, 100.0f, kReedBend, ParamScale::Linear },
        ParamSpec { "Vibrato", "%", 0.0f, 100.0f, kReedVibrato, ParamScale::Linear },
        ParamSpec { "Grit", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Musette", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Attack", "ms", 1.0f, 500.0f, 18.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 10.0f, 2000.0f, 100.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 2.0f, ParamScale::Choice, kOctaveNames },
        ParamSpec { "Glide", "ms", 0.1f, 500.0f, 15.0f, ParamScale::Log },
        ParamSpec { "Room", "%", 0.0f, 100.0f, kDefaultRoom, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<HarmonicaBlock>()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "blues harp mouth organ chromatic squeezebox reeds",
    true, // sampled
};

} // namespace lunarrig
