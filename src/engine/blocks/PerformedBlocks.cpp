// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Trumpet and the Violin (InstrumentBlocks.hpp): your notes played with what real players' notes are made of
// (dsp/PerformedTone.hpp).

#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/Fdn.hpp"
#include "engine/dsp/PerformedTone.hpp"

#include <algorithm>
#include <array>
#include <cmath>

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
        fHasRoom = config.is_object() && config.contains(kPerformedRoomKey);
        updateRoom();
        return TrackedSynth::configure(config);
    }

protected:
    static constexpr int kMaxPlayers = 5;
    static constexpr int kBlock = PerformedTone::kBlock;
    static constexpr float kFall = 9.0f; // dB a second

    // The note at a control update
    struct Moment {
        double hz = 220.0;
        float loudness = 0.0f;  // 0..1: how hard the note is played now
        float envelope = 0.0f;  // 0..1: its start and end
        float since = 0.0f;     // s since its pick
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
        fDip = 0.0f;
        fSince = 10.0f;
        fLevel = fPlayed = -60.0f;
        fWaiting.fill(-1);
    }

    void render(const Note& note, float& left, float& right) override
    {
        // (a pick heard only after its note was started isn't another one)
        const bool late = fSince < 0.045f && std::fabs(std::log2(note.target / fTarget)) < 0.5 / 12.0;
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

    void setRoom(float percent)
    {
        fRoomPercent = percent;
        updateRoom();
    }

    std::array<PerformedTone, kMaxPlayers> fPlayers;
    float fAttackMs = 40.0f, fReleaseMs = 150.0f, fGlideMs = 30.0f;
    float fRange = 14.0f; // dB between playing softly and hard
    float fOut = 0.1f;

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
            fDip = fresh ? 0.0f : 0.014f; // the bow turns, the tongue stops the air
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
        fEnvelope += (target - fEnvelope) * slew(fDip > 0.0f ? 5.0f : (target > fEnvelope ? fAttackMs / 2.5f : fReleaseMs / 3.0f));
        fSounding = note.on || fEnvelope > 0.0005f;
        if (!fSounding)
            fEnvelope = 0.0f;

        Moment now;
        now.hz = std::exp2(fPitch);
        now.loudness = std::clamp(1.0f + fPlayed / 32.0f, 0.0f, 1.0f);
        now.envelope = fEnvelope;
        now.since = fSince;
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
    bool fStroke = false, fWasOn = false, fSounding = false;
    double fTarget = 220.0, fPitch = 7.78; // Hz; log2 of Hz
    float fGlide = 8.0f, fEnvelope = 0.0f, fDip = 0.0f, fSince = 10.0f, fLevel = -60.0f, fPlayed = -60.0f;
    Fdn fRoom;
    float fRoomPercent = 0.0f, fRoomLevel = 0.0f;
    bool fHasRoom = true;
};

// ---------------------------------------------------------------------------------------------------------------------
// Trumpet

constexpr const char* kMuteNames[] = { "Open", "Harmon", "Straight" };
constexpr const char* kMuteIds[] = { "trumpet", "harmon", "straight" };

class TrumpetBlock : public PerformedSynth {
public:
    TrumpetBlock()
    {
        fRange = 13.0f;
        fOut = 0.065f;
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kTrumpetParamBright:  fBright = value / 100.0f; break;
        case kTrumpetParamGrowl:   fGrowl = value / 100.0f; break;
        case kTrumpetParamScoop:   fScoop = value; break;
        case kTrumpetParamVibrato: fVibrato = value / 100.0f; break;
        case kTrumpetParamMute:
            fMute = std::clamp(static_cast<int>(value), 0, 2);
            updateMute();
            break;
        case kTrumpetParamAttack: fAttackMs = value; break;
        case kTrumpetParamRelease:
            fReleaseMs = value;
            setRelease(value);
            break;
        case kTrumpetParamOctave: setOctave(value); break;
        case kTrumpetParamGlide:  fGlideMs = value; break;
        case kTrumpetParamMix:    setMix(value); break;
        case kTrumpetParamPickFilter: setPickFilter(value); break;
        case kTrumpetParamTrack:  setTrack(value); break;
        case kTrumpetParamRoom:   setRoom(value); break;
        }
    }

protected:
    void prepareVoice() override
    {
        PerformedSynth::prepareVoice();
        fPlayers[0].prepare(fSampleRate, 0.25f, true, 0x7a3u);
        updateMute();
    }

    void shape(const Moment& now, PerformedTone::Controls& controls) override
    {
        const auto dt = static_cast<float>(kBlock / fSampleRate);
        // the lips' vibrato, from a quarter second into the note: more in the loudness and the tone than a string's
        fVibratoPhase += 5.2f * dt * (1.0f + 0.06f * std::sin(kTwoPi * fWander));
        fVibratoPhase -= std::floor(fVibratoPhase);
        fWander += 0.31f * dt;
        fWander -= std::floor(fWander);
        const float depth = fVibrato * std::clamp((now.since - 0.25f) / 0.35f, 0.0f, 1.0f);
        const float wave = depth * std::sin(kTwoPi * fVibratoPhase);
        // the growl: the throat's flutter over the lips', hardest at the start of a hard note
        fGrowlPhase += (25.0f + 3.0f * std::sin(kTwoPi * fWander)) * dt;
        fGrowlPhase -= std::floor(fGrowlPhase);
        const float growl = fGrowl * (0.15f + 0.85f * std::exp(-now.since / 0.18f)) * now.loudness;
        const float flutter = growl * (0.5f + 0.5f * std::sin(kTwoPi * fGrowlPhase));

        const float cents = -fScoop * std::exp(-now.since / 0.04f) + 32.0f * wave - 12.0f * flutter;
        controls.hz *= std::exp2(cents / 1200.0f);
        // brass opens up as it speaks, and with how hard it's blown
        const float opening = now.envelope * now.envelope;
        controls.dynamic = std::clamp(now.loudness * (0.35f + 0.65f * opening) + 0.9f * (fBright - 0.6f) + 0.10f * wave - 0.35f * flutter,
                                      0.0f, 1.15f);
        controls.gain *= std::exp2(0.25f * wave - 1.1f * flutter);
        controls.noise = 1.0f + 5.0f * std::exp(-now.since / 0.012f) + 2.0f * growl; // the tongue
    }

private:
    void updateMute()
    {
        fPlayers[0].setInstrument(&PerformanceData::builtin(kMuteIds[fMute]), &PerformanceData::builtin("trumpet"));
    }

    float fBright = 0.6f, fGrowl = 0.0f, fScoop = 20.0f, fVibrato = 0.4f;
    int fMute = 0;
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
    }

    int fBody = 0;
    float fVibrato = 1.0f, fRate = 1.0f, fBow = 1.0f;
};

} // namespace

const BlockDescriptor kTrumpetBlockDescriptor = {
    "trumpet",
    "Trumpet",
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
};

} // namespace lunarrig
