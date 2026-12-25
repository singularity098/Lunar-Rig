// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Bass (InstrumentBlocks.hpp): real basses' samples (resources/bass/) plucked by your notes, a bowed one (dsp/PerformedTone.hpp),
// and the synthesized ones of electronic music; then an amp.

#include "engine/TempoSync.hpp"
#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/StruckSynth.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Oscillator.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/PerformedTone.hpp"

#include <iterator>

namespace lunarrig {

namespace {

constexpr float kIntoAmp = 0.30f; // a hard pick's level, where the amp starts from
constexpr const char* kBassOctaveNames[] = { "-2", "-1", "0", "+1" };
constexpr double kTwoPi = 6.283185307179586;

// The notes sampled, from tools/prepare_bass_samples.py
constexpr StruckNote kStudioNotes[] = {
    { 24, 0.0f, { -18.5f, -16.9f } }, { 29, 0.0f, { -18.4f, -17.2f } }, { 32, 0.0f, { -15.3f, -17.8f } },
    { 38, 0.0f, { -13.9f, -18.8f } }, { 44, 0.0f, { -13.3f, -21.1f } }, { 47, 0.0f, { -13.2f, -18.0f } },
    { 53, 0.0f, { -12.4f, -17.9f } }, { 59, 0.0f, { -12.7f, -18.2f } },
};
constexpr StruckNote kRockNotes[] = {
    { 23, 0.0f, { -16.1f, -15.9f } }, { 28, 0.0f, { -14.9f, -16.4f } }, { 33, 0.0f, { -14.8f, -16.4f } },
    { 38, 0.0f, { -13.5f, -15.2f } }, { 43, 0.0f, { -12.6f, -14.9f } }, { 48, 0.0f, { -12.9f, -16.1f } },
    { 54, 0.0f, { -11.9f, -15.0f } }, { 60, 0.0f, { -12.1f, -13.2f } },
};
constexpr StruckNote kMetalNotes[] = {
    { 25, 0.0f, { -20.6f, -20.0f } }, { 28, 0.0f, { -17.6f, -18.6f } }, { 33, 0.0f, { -20.1f, -19.1f } },
    { 39, 0.0f, { -17.6f, -18.3f } }, { 42, 0.0f, { -19.3f, -17.9f } }, { 48, 0.0f, { -17.8f, -20.9f } },
    { 54, 0.0f, { -18.1f, -19.5f } }, { 60, 0.0f, { -14.6f, -18.7f } },
};
constexpr StruckNote kVintageNotes[] = {
    { 24, 0.0f, { -20.2f, -18.3f } }, { 27, 0.0f, { -22.3f, -19.2f } }, { 33, 0.0f, { -19.8f, -22.5f } },
    { 38, 0.0f, { -18.6f, -16.7f } }, { 42, 0.0f, { -16.3f, -19.7f } }, { 48, 0.0f, { -16.4f, -16.4f } },
    { 54, 0.0f, { -15.2f, -14.4f } }, { 60, 0.0f, { -14.2f, -16.1f } },
};
constexpr StruckNote kSlapNotes[] = {
    { 25, 0.0f, { -19.5f, -22.1f } }, { 28, 0.0f, { -18.1f, -18.9f } }, { 33, 0.0f, { -20.6f, -23.0f } },
    { 39, 0.0f, { -18.1f, -19.7f } }, { 42, 0.0f, { -21.0f, -22.4f } }, { 48, 0.0f, { -17.9f, -21.9f } },
    { 54, 0.0f, { -18.7f, -20.7f } }, { 60, 0.0f, { -16.9f, -19.5f } },
};
constexpr StruckNote kMutedNotes[] = {
    { 25, 0.0f, { -15.7f, -17.4f } }, { 28, 0.0f, { -15.0f, -17.1f } }, { 34, 0.0f, { -13.5f, -14.5f } },
    { 37, 0.0f, { -14.4f, -14.8f } }, { 43, 0.0f, { -15.5f, -17.1f } }, { 49, 0.0f, { -14.2f, -15.5f } },
    { 55, 0.0f, { -15.9f, -18.1f } }, { 61, 0.0f, { -12.8f, -15.0f } },
};
constexpr StruckNote kFretlessNotes[] = {
    { 25, 0.0f, { -17.9f, -19.3f } }, { 28, 0.0f, { -15.5f, -17.3f } }, { 33, 0.0f, { -15.9f, -17.5f } },
    { 39, 0.0f, { -15.0f, -17.4f } }, { 42, 0.0f, { -14.6f, -16.1f } }, { 48, 0.0f, { -12.8f, -12.7f } },
    { 54, 0.0f, { -11.9f, -13.3f } }, { 60, 0.0f, { -10.6f, -12.7f } },
};
constexpr StruckNote kUprightNotes[] = {
    { 24, 0.0f, { -13.1f, -13.4f } }, { 27, 0.0f, { -14.9f, -16.4f } }, { 33, 0.0f, { -14.6f, -14.1f } },
    { 39, 0.0f, { -12.8f, -14.0f } }, { 42, 0.0f, { -18.3f, -17.8f } }, { 48, 0.0f, { -13.9f, -16.5f } },
    { 54, 0.0f, { -16.2f, -15.0f } }, { 60, 0.0f, { -15.1f, -16.8f } },
};
constexpr StruckNote kAcousticNotes[] = {
    { 25, 0.0f, { -16.1f, -17.7f } }, { 28, 0.0f, { -16.4f, -17.7f } }, { 34, 0.0f, { -15.7f, -16.8f } },
    { 37, 0.0f, { -15.9f, -17.3f } }, { 43, 0.0f, { -14.6f, -17.0f } }, { 49, 0.0f, { -15.3f, -16.4f } },
    { 55, 0.0f, { -14.2f, -15.3f } }, { 61, 0.0f, { -14.3f, -17.5f } },
};

template <size_t N>
constexpr StruckSet setOf(const char* id, const StruckNote (&notes)[N])
{
    return { id, notes, static_cast<int>(N), true };
}

constexpr StruckSet kSets[] = {
    setOf("studio", kStudioNotes), setOf("rock", kRockNotes),         setOf("metal", kMetalNotes),
    setOf("vintage", kVintageNotes), setOf("slap", kSlapNotes),       setOf("muted", kMutedNotes),
    setOf("fretless", kFretlessNotes), setOf("upright", kUprightNotes), setOf("acoustic", kAcousticNotes),
};

enum class Amp {
    Tube, // one stage, for everything that isn't Metal
    Cab,  // ... with a cabinet's top end after it
    Split // Metal's: the lows clean, the rest through far more gain
};

// How a synthesized bass's notes go
enum class Shape {
    Held,  // for as long as your string rings
    Pluck, // dying in their own time; a hammer-on plucks again
    Boom   // ... but a slide or hammer-on only bends it (the 808)
};

struct BassType {
    const char* name;
    int set;       // of kSets; -1: not sampled
    float db;      // brings it to the others' loudness, after the amp (measured on the owner's recordings)
    float drive;   // what the Drive knob's middle stands for, 0..1
    float motion;  // ... and Motion's
    Amp amp = Amp::Tube;
    Shape shape = Shape::Held;
    bool stereo = false;
};

constexpr BassType kTypes[] = {
    { "Studio", 0, 2.2f, 0.14f, 0.0f },
    { "Rock", 1, 2.4f, 0.55f, 0.0f, Amp::Cab },
    { "Metal", 2, -0.6f, 0.62f, 0.0f, Amp::Split },
    { "Vintage", 3, 3.6f, 0.25f, 0.0f },
    { "Slap", 4, 3.0f, 0.18f, 0.0f },
    { "Muted", 5, 3.0f, 0.15f, 0.0f },
    { "Fretless", 6, 2.6f, 0.08f, 0.0f },
    { "Upright", 7, 3.3f, 0.0f, 0.0f },
    { "Bowed", -1, -7.6f, 0.0f, 0.4f },
    { "Acoustic", 8, 1.5f, 0.0f, 0.0f },
    { "808", -1, -6.1f, 0.42f, 0.0f, Amp::Tube, Shape::Boom },
    { "Sub", -1, -8.8f, 0.10f, 0.0f },
    { "Analog", -1, -8.8f, 0.20f, 0.0f },
    { "Acid", -1, -9.3f, 0.38f, 0.0f },
    { "FM", -1, -6.4f, 0.10f, 0.0f },
    { "Reese", -1, -6.1f, 0.30f, 0.5f, Amp::Tube, Shape::Held, true },
    { "Wobble", -1, -7.9f, 0.50f, 0.85f },
    { "Growl", -1, -7.4f, 0.30f, 0.85f },
    { "House", -1, -4.5f, 0.15f, 0.0f, Amp::Tube, Shape::Pluck },
    { "Pluck", -1, -7.0f, 0.25f, 0.0f, Amp::Tube, Shape::Pluck },
    { "Donk", -1, -6.1f, 0.30f, 0.0f, Amp::Tube, Shape::Pluck },
    { "Future", -1, -6.8f, 0.15f, 0.5f, Amp::Tube, Shape::Held, true },
    { "8-Bit", -1, -8.3f, 0.0f, 0.0f },
};
constexpr int kTypeCount = static_cast<int>(std::size(kTypes));
// (as in kTypes)
enum Which {
    kBowed = 8,
    k808 = 10,
    kSub,
    kAnalog,
    kAcid,
    kFm,
    kReese,
    kWobble,
    kGrowl,
    kHouse,
    kPluck,
    kDonk,
    kFuture,
    k8Bit
};
constexpr const char* kTypeNames[] = { "Studio", "Rock",   "Metal", "Vintage", "Slap",   "Muted", "Fretless", "Upright",
                                       "Bowed",  "Acoustic", "808", "Sub",     "Analog", "Acid",  "FM",       "Reese",
                                       "Wobble", "Growl",  "House", "Pluck",   "Donk",   "Future", "8-Bit" };
static_assert(std::size(kTypeNames) == std::size(kTypes) && k8Bit == kTypeCount - 1);

// A knob's value for a type, 0..1: its own (`itsOwn`) where the knob is in the middle, 0 and 1 at the ends
float natural(float percent, float itsOwn)
{
    const float x = std::clamp(percent / 100.0f, 0.0f, 1.0f);
    return x <= 0.5f ? 2.0f * x * itsOwn : itsOwn + (1.0f - itsOwn) * (2.0f * x - 1.0f);
}

float sine(double phase) { return static_cast<float>(std::sin(kTwoPi * phase)); }

class BassBlock : public StruckSynth {
public:
    BassBlock()
    {
        fOut = kIntoAmp;
        fEven = -17.0f;
        fTop = 60;
        fSlope = 0.1f;
        fShelfHz = 1100.0f;
        fHammerMs = 9.0f;
        fDecay = fLongest = 6.0f; // (they ring on past the samples' ends: StruckSet::ringsOn)
        fDampMs = 40.0f;
        fBends = true;
        setOctave(1.0f);
        setMix(100.0f);
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kBassParamType:
            fWanted = std::clamp(static_cast<int>(value), 0, kTypeCount - 1);
            // (a block's first settings, before it plays: nothing to fade)
            if (fOwn.fresh)
                changeOver();
            break;
        case kBassParamDrive: fDrivePercent = value; break;
        case kBassParamTone:
            fBright = value;
            fTone = std::exp2((value - 50.0f) / 25.0f);
            updateTone();
            fBowTone.setHighShelf(fSampleRate, 700.0, (value - 50.0) / 50.0 * 10.0);
            break;
        case kBassParamPunch:
            fPunch = value / 50.0f;
            fHammer = std::max(-0.9f, (value - 50.0f) / 50.0f * 1.8f);
            break;
        case kBassParamDecay:
            fDecayKnob = (value - 50.0f) / 50.0f;
            // a sampled string: as it was recorded in the middle; below, it dies sooner, and above it's held up
            fDecay = fLongest * std::exp2(std::min(0.0f, fDecayKnob) * 5.0f);
            fHoldUp = 5.0f * std::max(0.0f, fDecayKnob);
            fDecayScale = std::exp2(2.0f * fDecayKnob);
            updateDecay();
            break;
        case kBassParamSub:    fSub = value / 100.0f; break;
        case kBassParamMotion: fMotionPercent = value; break;
        case kBassParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kBassParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kBassParamGlide: setGlide(value); break;
        case kBassParamRelease:
            fDampMs = value;
            updateLevel();
            break;
        case kBassParamOctave:     setOctave(value); break;
        case kBassParamMix:        setMix(value); break;
        case kBassParamPickFilter: setPickFilter(value); break;
        case kBassParamTrack:      setTrack(value); break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateRate();
        }
    }

    void setSongPosition(double beats) override
    {
        // synced: the wobble is locked to the song, open on the beat
        if (fSync)
        {
            fLfo.syncTo(songPhase(beats, rateNoteBeats(rateNote())));
            fSongPlays = true;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        TrackedSynth::process(io, numChannels, frames);
        fSongPlays = false; // (told again before the next buffer, while it does)
    }

protected:
    void prepareVoice() override
    {
        static std::weak_ptr<const StruckSamples> kept; // about 45 MB decoded
        fSamples = StruckSamples::shared(kept, kSets, static_cast<int>(std::size(kSets)), &builtinBassSample);
        StruckSynth::prepareVoice();
        fBow.prepare(fSampleRate, 0.12f, false, 0xba55u);
        fBow.setInstrument(&PerformanceData::builtin("bass"), &PerformanceData::builtin("bass"));
        fBowTone.setHighShelf(fSampleRate, 700.0, (fBright - 50.0) / 50.0 * 10.0);
        fUp = 1.0f - EnvelopeFollower::coef(fSampleRate, 2.0);
        fDown = 1.0f - EnvelopeFollower::coef(fSampleRate, 70.0);
        updateLevel();
        fLfo.prepare(fSampleRate);
        updateRate();
        for (Oversampler4x& o : fOversampler)
            o.prepare();
        for (OnePole& f : fDc)
            f.setLowPass(fSampleRate, 8.0);
        for (int ch = 0; ch < 2; ++ch)
        {
            for (Svf& f : fCab[ch])
                f.set(fSampleRate, 4200.0, 0.8);
            fFizz[ch].set(fSampleRate, 5000.0, 0.8);
            fCross[ch].set(fSampleRate, 260.0, 0.5);
        }
        fDrive.prepare(fSampleRate);
        fDip = 0.0f;
        fDipStep = static_cast<float>(1.0 / (0.005 * fSampleRate));
        applyType();
    }

    void resetVoice() override
    {
        resetSound();
        fOwn.sub = 0.0f;
        fOwn.restart = false;
        fOwn.fresh = true;
        changeOver();
        fDip = 0.0f;
        fLfo.reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            fOversampler[ch].reset();
            fDc[ch].reset();
            fCab[ch][0].reset();
            fCab[ch][1].reset();
            fFizz[ch].reset();
            fCross[ch].reset();
        }
    }

    // A voice in Poly plays the type the pedal has got to, wobbles with it and gives it its sub
    void shareWith(TrackedSynth& voice) const override { static_cast<BassBlock&>(voice).fShared = &fOwn; }

    bool ringing() const override { return StruckSynth::ringing() || fHeld > 1e-5f; }

    void render(const Note& note, float& left, float& right) override
    {
        if (fShared->type != fType)
            applyType();
        follow(note);
        const BassType& type = kTypes[fType];
        if (type.set >= 0)
        {
            StruckSynth::render(note, left, right);
            const float snap = this->snap();
            left *= snap;
            right *= snap;
        }
        else
        {
            left = right = 0.0f;
            if (fHeld <= 1e-5f)
                return;
            // (a hammer-on or a slide goes there at Glide's speed)
            fDt = std::min(note.dt, 0.2);
            const float level = kIntoAmp * loudness(note);
            if (fType == kBowed)
                bowed(note, 0.55f * level, left, right);
            else
            {
                synth(left, right);
                const float held = level * fHeld * (fType == kSub || fType == k8Bit ? snap() : 1.0f);
                left *= held;
                right *= held;
            }
        }
        if (fSub > 0.0f)
        {
            advancePhase(fSubPhase, std::min(note.dt, 0.2));
            fShared->sub += 0.45f * fSub * loudness(note) * fHeld * sine(fSubPhase);
        }
    }

    // On the sum of the voices, as an amp is
    void finish(float& left, float& right) override
    {
        fOwn.fresh = false;
        // another type: down, over to it, and up again
        if (fWanted != fOwn.type)
        {
            fDip += fDipStep;
            if (fDip >= 1.0f)
            {
                changeOver();
                for (int ch = 0; ch < 2; ++ch)
                    fOversampler[ch].reset();
            }
        }
        else if (fDip > 0.0f)
            fDip = std::max(0.0f, fDip - fDipStep);
        if (fOwn.restart && !(fSync && fSongPlays))
            fLfo.reset(); // each note opens afresh, but to the song's beat
        fOwn.restart = false;
        fOwn.lfo = 0.5f + 0.5f * static_cast<float>(std::cos(kTwoPi * fLfo.advance()));

        const BassType& type = kTypes[fOwn.type];
        const float up = 1.0f - fDip;
        fDrive.setTarget(natural(fDrivePercent, type.drive));
        const float drive = fDrive.next();
        // the amp hears every guitar as loud as it is against your hard picks
        const float lead = std::min(reference(), 0.25f) / kFirstReference;
        const float in = up / (kIntoAmp * lead), out = kIntoAmp * lead * fLevel;
        left = amplify(0, left * in, drive, type) * out;
        right = type.stereo ? amplify(1, right * in, drive, type) * out : left;
        const float sub = fOwn.sub * up;
        fOwn.sub = 0.0f;
        left = fDc[0].highPass(left) + sub;
        right = type.stereo ? fDc[1].highPass(right) + sub : left;
    }

private:
    // What the voices share
    struct Shared {
        int type = 0;         // the one that plays (fWanted once it has faded over)
        float lfo = 1.0f;     // 0..1
        float sub = 0.0f;     // this sample's, from all of them
        bool restart = false; // a note started
        bool fresh = true;    // nothing played yet
    };

    void changeOver()
    {
        fOwn.type = fWanted;
        fLevel = std::exp2(kTypes[fWanted].db / 6.02f);
    }

    void applyType()
    {
        fType = fShared->type;
        const BassType& type = kTypes[fType];
        if (type.set >= 0)
            setNotes(kSets[type.set].notes, kSets[type.set].count, fSamples ? fSamples->first(type.set) : 0);
        resetSound();
    }

    void resetSound()
    {
        StruckSynth::resetVoice();
        fBow.reset();
        fBowTone.reset();
        fBowCount = 0;
        fBowEnvelope = fBowDip = 0.0f;
        fBowStart = false;
        for (size_t k = 0; k < fPhase.size(); ++k)
            fPhase[k] = k == 0 ? 0.0 : std::fmod(0.31 * static_cast<double>(k), 1.0);
        fSubPhase = 0.0;
        for (Svf& f : fFilter)
            f.reset();
        fHeld = fHit = fAmp = 0.0f;
        fSnap = 1.0f;
        fPlaying = false;
        fSince = fGap = 10.0f;
        fLastMod = 0.0f;
    }

    void updateLevel() { fLetGo = 1.0f - EnvelopeFollower::coef(fSampleRate, std::max(2.0f, fDampMs)); }

    int rateNote() const { return rateNoteIndex(kBassBlockDescriptor.params[kBassParamRate].toNormalized(fRateHz)); }
    void updateRate() { fLfo.setRate(fSync ? rateNoteHz(rateNote(), fBpm) : fRateHz); }

    // Your notes' starts, how hard they're picked, and how loud they are now
    void follow(const Note& note)
    {
        fSince += static_cast<float>(1.0 / fSampleRate);
        const float relative = std::min(1.0f, note.envelope / note.reference);
        const bool on = note.on && (fPlaying || !note.back);
        // (the tracker hears some picks twice: StruckSynth::render())
        const bool late = fPlaying && fSince < (fGap > 0.2f ? 0.075f : 0.045f);
        const bool moved = kTypes[fType].shape == Shape::Pluck && fSince > 0.045f && std::fabs(std::log2(note.target / fPlucked)) > 0.8 / 12.0;
        if (on && (!fPlaying || (note.onset && !late) || moved))
        {
            if (fSince > 0.045f)
                fGap = fSince;
            fSince = 0.0f;
            fHit = 0.0f;
            fPlucked = note.target;
            fShared->restart = true;
            fBowStart = true;
        }
        if (late && fSince < 0.045f)
            fPlucked = note.target; // (its pitch only found now)
        fPlaying = on;
        if (fSince < 0.012f)
            fHit = std::max(fHit, std::clamp(1.0f + std::log2(std::max(1e-3f, relative)) / 6.0f, 0.05f, 1.0f));
        // evened out, as a bass is: half the dB the string moves, less with Decay up; and down, it stops by itself
        float target = !on ? 0.0f : fDecayKnob > 0.0f ? std::pow(relative, 0.5f - 0.3f * fDecayKnob) : std::sqrt(relative);
        if (fDecayKnob < 0.0f && kTypes[fType].shape == Shape::Held)
            target *= std::exp(8.0f * fDecayKnob * fSince);
        fHeld += (target - fHeld) * (!on ? fLetGo : target > fHeld ? fUp : fDown);
        if (!on && fHeld < 1e-5f)
            fHeld = 0.0f;
    }

    float fall(float seconds) const { return std::exp(-fSince / seconds); }

    // A note's own envelope over the string's: up over a millisecond or two, whatever the wave was doing, or each pick clicks
    float amp(float target)
    {
        fAmp += (target - fAmp) * fUp;
        return fAmp;
    }

    // Punch, where there's no filter to open: the note's first moments louder, or softer
    float snap()
    {
        const float knob = fPunch - 1.0f;
        fSnap += (1.0f + (knob > 0.0f ? 1.2f : 0.65f) * knob * fall(0.030f) - fSnap) * fUp;
        return fSnap;
    }

    // Two two-pole filters: a synth's 24 dB low-pass, the resonance on the second
    float lowPass(int k, float x, double hz, double q)
    {
        const double cutoff = std::clamp(hz, 30.0, 0.42 * fSampleRate);
        Svf* f = &fFilter[static_cast<size_t>(2 * k)];
        f[0].set(fSampleRate, cutoff, 0.6);
        f[1].set(fSampleRate, cutoff, q);
        return f[1].process(f[0].process(x).low).low;
    }

    float saw(size_t k, double ratio)
    {
        const double dt = std::min(fDt * ratio, 0.45);
        advancePhase(fPhase[k], dt);
        return blepSaw(fPhase[k], dt);
    }

    float pulse(size_t k, double ratio, double width)
    {
        const double dt = std::min(fDt * ratio, 0.45);
        advancePhase(fPhase[k], dt);
        return blepPulse(fPhase[k], dt, width);
    }

    double step(size_t k, double ratio)
    {
        advancePhase(fPhase[k], std::min(fDt * ratio, 0.45));
        return fPhase[k];
    }

    // The synthesized ones, each peaking about 1 at its loudest
    void synth(float& left, float& right)
    {
        const double hz = fDt * fSampleRate;
        // a filter's cutoff goes half way with the note, so high notes stay as bright and low ones as fat
        const double keyed = std::sqrt(std::max(0.25, hz / 55.0)) * fTone;
        const float hit = 0.4f + 0.6f * fHit, motion = natural(fMotionPercent, kTypes[fType].motion);
        const double wide = motion;
        float y = 0.0f;
        switch (fType)
        {
        case k808: {
            // a drum machine's kick, tuned: the pitch falls in on it, and it booms. (Tone: the click and the harmonics)
            const double p = step(0, 1.0 + 1.6 * fPunch * fall(0.016f) * hit);
            const float s = sine(p);
            y = (s + 0.10f * std::min(2.0f, fTone) * sine(2.0 * p) + 0.12f * fPunch * hit * fall(0.004f) * sine(23.0 * p))
              * amp(fall(1.3f * fDecayScale) * hit);
            break;
        }
        case kSub: {
            // a sine, and just enough over it to be heard on something small
            const double p = step(0, 1.0 + 0.5 * std::max(0.0f, fPunch - 1.0f) * fall(0.012f));
            y = sine(p) + std::min(0.5f, 0.10f * fTone) * sine(2.0 * p) + std::min(0.4f, 0.05f * fTone) * sine(3.0 * p);
            break;
        }
        case kAnalog: {
            // three oscillators into a ladder: two at the note, one an octave up
            const float x = 0.5f * saw(0, 1.0) + 0.45f * pulse(1, 1.0035, 0.46) + 0.25f * saw(2, 1.9975);
            const float env = fall(0.26f * fDecayScale);
            y = lowPass(0, x, 190.0 * keyed * std::exp2(3.4f * fPunch * hit * env), 1.5) * 1.3f;
            break;
        }
        case kAcid: {
            const float x = saw(0, 1.0);
            const float env = fall(0.17f * fDecayScale);
            y = std::tanh(1.3f * lowPass(0, x, 210.0 * keyed * std::exp2(3.3f * fPunch * hit * env), 7.0 + 4.0 * hit));
            break;
        }
        case kFm: {
            // two modulators: one at the note, which is its body, one well above for the pick
            const float index = std::min(9.0f, (0.55f + 2.6f * hit * fall(0.30f * fDecayScale)) * std::sqrt(fTone));
            const float tick = 1.3f * fPunch * hit * fall(0.035f);
            const float mod = static_cast<float>(std::sin(kTwoPi * step(1, 1.0) + 0.7 * fLastMod));
            fLastMod = mod;
            y = static_cast<float>(std::sin(kTwoPi * step(0, 1.0) + index * mod + tick * sine(step(2, 7.0)))) * (0.45f + 0.55f * fall(1.1f * fDecayScale));
            break;
        }
        case kReese: {
            // saws that drift against each other, the lows in the middle
            const double cents = 2.0 + 30.0 * wide;
            const float a = saw(0, std::exp2(-cents / 1200.0)), b = saw(1, 1.0), c = saw(2, std::exp2(0.94 * cents / 1200.0));
            const double cutoff = 520.0 * keyed * std::exp2(1.2f * fPunch * hit * fall(0.12f * fDecayScale));
            const float l = lowPass(0, 0.55f * a + 0.35f * b, cutoff, 1.1), r = lowPass(1, 0.55f * c + 0.35f * b, cutoff, 1.1);
            const float middle = 0.5f * (l + r), side = 0.5f * (l - r);
            const float high = side - fFilter[4].process(side).low;
            const float under = 0.5f * sine(step(3, 1.0));
            fFilter[4].set(fSampleRate, 180.0, 0.7);
            left = middle + high + under;
            right = middle - high + under;
            return;
        }
        case kWobble: {
            // the filter opens and shuts with the LFO
            const float x = 0.45f * saw(0, 1.0) + 0.4f * pulse(1, 1.004, 0.5) + 0.3f * saw(2, 1.996);
            const float open = 1.0f - motion * (1.0f - fShared->lfo);
            const double cutoff = 75.0 * keyed * std::exp2(5.0f * open + 0.8f * (fPunch - 1.0f) * fall(0.08f));
            y = lowPass(0, x, cutoff, 2.6) + 0.45f * sine(step(3, 1.0));
            break;
        }
        case kGrowl: {
            // FM, torn up, then two formants that open like a mouth, from "oo" to "aah", with the LFO. (Torn up before them: the
            // amp's distortion after a shut mouth would open it again)
            const float open = 1.0f - motion * (1.0f - fShared->lfo);
            const float mod = static_cast<float>(std::sin(kTwoPi * step(1, 1.0) + 0.9 * fLastMod));
            fLastMod = mod;
            const float index = 0.8f + 4.8f * open;
            const float x = std::tanh(2.6f * static_cast<float>(std::sin(kTwoPi * step(0, 1.0) + index * mod + 0.8 * open * sine(step(2, 2.0)))));
            fFilter[5].set(fSampleRate, 300.0 * std::exp2(1.3f * open), 4.0);
            fFilter[6].set(fSampleRate, 700.0 * std::exp2(1.7f * open + 0.4f * (fPunch - 1.0f) * fall(0.08f)), 5.0);
            const float one = fFilter[5].process(x).band * fFilter[5].k(), two = fFilter[6].process(x).band * fFilter[6].k();
            y = 0.8f * lowPass(0, 0.4f * x + one + 1.6f * open * two, 330.0 * fTone * std::exp2(3.4f * open), 0.9) + 0.4f * sine(step(3, 1.0));
            break;
        }
        case kHouse: {
            // an organ's lowest drawbars, struck: the hollow bass of 90s house
            const double p = step(0, 1.0);
            const float click = 0.5f * fPunch * hit * fall(0.018f);
            y = (0.75f * sine(p) + 0.5f * sine(2.0 * p) + 0.22f * fTone * sine(3.0 * p) + 0.12f * fTone * sine(4.0 * p) + click * sine(6.0 * p))
              * amp((0.35f + 0.65f * fall(0.22f * fDecayScale)) * fall(1.6f * fDecayScale) * hit);
            break;
        }
        case kPluck: {
            const float x = 0.55f * pulse(0, 1.0, 0.5) + 0.35f * saw(1, 1.003) + 0.25f * saw(2, 2.003);
            const float env = fall(0.055f * fDecayScale);
            y = (lowPass(0, x, 110.0 * keyed * std::exp2(4.8f * fPunch * hit * env), 1.3) + 0.4f * sine(step(3, 1.0)))
              * amp(1.2f * fall(0.42f * fDecayScale) * hit);
            break;
        }
        case kDonk: {
            // a struck pipe: FM at an odd ratio for an instant, the pitch dropping in
            const double bent = 1.0 + 0.9 * fPunch * hit * fall(0.010f);
            const float index = std::min(8.0f, 3.6f * hit * std::sqrt(fTone) * fall(0.045f * fDecayScale));
            const float ring = 1.4f * hit * fall(0.022f) * sine(step(2, 2.76));
            const float mod = sine(step(1, 2.0 * bent));
            y = static_cast<float>(std::sin(kTwoPi * step(0, bent) + index * mod + ring)) * amp(1.2f * fall(0.20f * fDecayScale) * hit);
            break;
        }
        case kFuture: {
            // a stack of saws, wide, over a sub
            static constexpr double kSpread[5] = { -1.0, -0.52, 0.03, 0.47, 1.0 };
            const double cents = 24.0 * wide;
            float l = 0.0f, r = 0.0f;
            for (size_t k = 0; k < 5; ++k)
            {
                const float s = saw(k, (k == 2 ? 1.0 : 2.0) * std::exp2(kSpread[k] * cents / 1200.0));
                l += s * static_cast<float>(1.0 - 0.8 * kSpread[k]);
                r += s * static_cast<float>(1.0 + 0.8 * kSpread[k]);
            }
            const double cutoff = 1300.0 * keyed * std::exp2(1.5f * fPunch * hit * fall(0.09f * fDecayScale));
            const float under = 0.6f * sine(step(5, 1.0));
            left = 0.24f * lowPass(0, l, cutoff, 0.9) + under;
            right = 0.24f * lowPass(1, r, cutoff, 0.9) + under;
            return;
        }
        case k8Bit: {
            // a games console's triangle: 32 steps a cycle of 16 levels
            const double p = step(0, 1.0 + 0.5 * std::max(0.0f, fPunch - 1.0f) * fall(0.015f)) * 32.0;
            const double fraction = p - std::floor(p), slope = std::min(0.45, fDt * 32.0);
            const int at = static_cast<int>(p) & 31;
            const float up = at < 16 ? 1.0f : -1.0f; // the way to the next step
            const auto levelAt = [](int k) { return static_cast<float>(k < 16 ? k : 31 - k) / 7.5f - 1.0f; };
            y = levelAt(at);
            // (each step smoothed; there's none where it turns)
            if (at != 0 && at != 16 && fraction < slope)
                y += up / 15.0f * static_cast<float>(polyBlep(fraction, slope));
            else if (at != 15 && at != 31 && fraction > 1.0 - slope)
                y += up / 15.0f * static_cast<float>(polyBlep(fraction, slope));
            const float square = 0.35f * pulse(1, 1.0, 0.25) * std::max(0.0f, std::min(1.0f, std::log2(std::max(1.0f, fTone))));
            y = lowPass(0, y + square, 9000.0 * std::min(1.0f, fTone), 0.7);
            break;
        }
        default: break;
        }
        left = right = y;
    }

    // A double bass played with a bow: what a real one's notes were measured to be made of (the Violin's Cello moves as it does)
    void bowed(const Note& note, float level, float& left, float& right)
    {
        if (fBowCount == 0)
        {
            const auto dt = static_cast<float>(PerformedTone::kBlock / fSampleRate);
            const auto slew = [dt](float seconds) { return 1.0f - std::exp(-dt / seconds); };
            const float motion = natural(fMotionPercent, kTypes[kBowed].motion);
            const float dynamic = std::clamp(0.25f + 0.65f * fHit * std::min(1.0f, 0.4f + fHeld), 0.0f, 1.0f);
            if (fBowStart)
            {
                fBowStart = false;
                fBowDip = fBowEnvelope < 0.05f ? 0.0f : 0.014f; // the bow turns
                fBowWaits = true;
            }
            if (fBowDip > 0.0f)
                fBowDip -= dt;
            else if (fBowWaits)
            {
                fBowWaits = false;
                fBow.start(note.hz, dynamic);
            }
            const float target = !fPlaying ? 0.0f : fBowDip > 0.0f ? 0.3f : 1.0f;
            fBowEnvelope += (target - fBowEnvelope) * slew(!fPlaying ? 0.03f : fBowDip > 0.0f ? 0.005f : 0.028f / std::max(0.35f, fPunch));
            PerformedTone::Controls c;
            c.hz = note.hz;
            c.gain = level * fBowEnvelope * (fPlaying ? fHeld : std::max(fHeld, 0.0f));
            c.dynamic = dynamic;
            c.vibrato = 4.0f * motion * std::clamp((fSince - 0.15f) / 0.4f, 0.0f, 1.0f);
            c.noise = 1.0f + 2.0f * fPunch * std::exp(-fSince / 0.035f);
            fBow.update(c);
        }
        fBowCount = (fBowCount + 1) % PerformedTone::kBlock;
        fBow.render(left, right);
        // (mono: a bass goes down the middle)
        left = right = fBowTone.process(0.5f * (left + right));
    }

    // The amp: x about 1 at its peaks, comes out about as loud however hard it's driven
    float amplify(int ch, float x, float drive, const BassType& type)
    {
        // where most of a note is, below its pick: far for a plucked string, less for an oscillator
        const float most = type.set >= 0 ? 0.11f : 0.33f;
        if (type.amp == Amp::Split)
        {
            const Svf::Out band = fCross[ch].process(x);
            const float gain = std::exp2(8.0f * drive);
            const float clipped = fOversampler[ch].process(band.high * gain, [](float v) {
                const float c = v + 0.18f; // a little lopsided, or it's all odd harmonics
                return c / std::sqrt(1.0f + c * c) - 0.177153f;
            });
            const float dirty = fFizz[ch].process(clipped).low;
            const float even = std::sqrt(1.0f + most * gain * most * gain) / gain;
            const float mix = std::min(1.0f, 5.0f * drive);
            const float low = std::tanh(band.low * (1.0f + drive)) / (1.0f + 0.5f * drive);
            // (the high half turned over: two two-pole halves add up that way)
            return low - (band.high * (1.0f - mix) + even * dirty * mix);
        }
        const float gain = std::exp2(5.5f * drive), bias = 0.25f * drive;
        const float offset = std::tanh(bias);
        const float driven = fOversampler[ch].process(x * gain, [bias, offset](float v) { return std::tanh(v + bias) - offset; });
        const float even = most / std::tanh(most * gain);
        const float mix = std::min(1.0f, 6.0f * drive);
        const float y = fLate[ch] * (1.0f - mix) + driven * even * mix;
        fLate[ch] = x;
        if (type.amp == Amp::Tube)
            return y;
        const float cab = fCab[ch][1].process(fCab[ch][0].process(y).low).low;
        return y + (cab - y) * mix;
    }

    int fWanted = 0, fType = 0;
    float fDrivePercent = 50.0f, fMotionPercent = 50.0f, fTone = 1.0f, fPunch = 1.0f;
    float fDecayKnob = 0.0f, fDecayScale = 1.0f, fSub = 0.0f;
    mutable Shared fOwn;
    Shared* fShared = &fOwn;

    // the note
    bool fPlaying = false;
    float fSince = 10.0f, fGap = 10.0f; // s, since it started, and between it and the one before
    float fHit = 0.0f;                  // how hard it was picked, 0..1
    float fHeld = 0.0f;                 // how loud it is now, 0..1
    double fPlucked = 110.0;            // Hz, where it started
    float fSnap = 1.0f;                 // Punch's, on the ones without a filter to open
    float fAmp = 0.0f;                  // the plucked ones' own envelope
    float fUp = 0.01f, fDown = 0.001f, fLetGo = 0.001f;

    // the oscillators and filters
    double fDt = 0.0;
    std::array<double, 6> fPhase {};
    double fSubPhase = 0.0;
    std::array<Svf, 7> fFilter;
    float fLastMod = 0.0f;
    PerformedTone fBow;
    Biquad fBowTone;
    int fBowCount = 0;
    float fBowEnvelope = 0.0f, fBowDip = 0.0f;
    bool fBowStart = false, fBowWaits = false;

    // the pedal's
    Lfo fLfo;
    float fRateHz = 4.0f;
    double fBpm = 120.0;
    bool fSync = false, fSongPlays = false;
    Smoother fDrive;
    float fLevel = 1.0f;                 // the type's
    float fDip = 0.0f, fDipStep = 0.01f; // 0..1: how far down it is for another type
    Oversampler4x fOversampler[2];
    float fLate[2] {};
    Svf fCab[2][2], fFizz[2], fCross[2];
    OnePole fDc[2];
};

} // namespace

bool bassUses(int param, int type)
{
    switch (param)
    {
    case kBassParamMotion: return type == kBowed || type == kReese || type == kWobble || type == kGrowl || type == kFuture;
    case kBassParamRate:
    case kBassParamSync:   return type == kWobble || type == kGrowl;
    case kBassParamGlide:  return type >= 0 && type < kTypeCount && kTypes[type].set < 0; // (a string bends as yours does)
    default:               return true;
    }
}

const BlockDescriptor kBassBlockDescriptor = {
    "bass",
    "Bass",
    Category::Synth,
    kBassParamCount,
    {
        ParamSpec { "Type", "", 0.0f, kTypeCount - 1.0f, 0.0f, ParamScale::Choice, kTypeNames },
        ParamSpec { "Drive", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Tone", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Punch", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Decay", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Sub", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Motion", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 0.2f, 16.0f, 4.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Glide", "ms", 1.0f, 500.0f, 15.0f, ParamScale::Log },
        ParamSpec { "Release", "ms", 5.0f, 1000.0f, 40.0f, ParamScale::Log },
        ParamSpec { "Octave", "", 0.0f, 3.0f, 1.0f, ParamScale::Choice, kBassOctaveNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Pick Filter", "ms", 0.0f, 60.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new Voiced<BassBlock>()); },
    kBassParamSync,
    kBassParamRate,
    true,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,
    false,
    true, // poly
    "studio rock metal vintage flatwound motown slap funk muted palm fretless upright double standup contrabass bowed arco acoustic guitar "
    "808 trap sub analog moog synth acid 303 fm reese jungle wobble dubstep growl house organ pluck donk future 8-bit chip edm finger picked",
    true, // sampled: what it opens on, and the real ones; the others are synths
};

} // namespace lunarrig
