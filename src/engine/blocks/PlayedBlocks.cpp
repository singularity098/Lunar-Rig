// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/PlayedBlocks.hpp"

#include "engine/blocks/NoteStarts.hpp"
#include "engine/blocks/PitchBlocks.hpp"
#include "engine/blocks/PitchVoices.hpp"
#include "engine/blocks/TrackedInput.hpp"
#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kKeyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

double hzToMidi(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

constexpr const char* kStrumChordNames[] = { "Diatonic", "Major", "Minor", "Power", "Sus4", "Dom7", "Maj7", "Min7",
                                             "Octaves" };
constexpr int kStrumChordCount = 9;
// The notes over the played one, for the fixed shapes (Diatonic: scale steps 2, 4, 7 and 9 over it)
constexpr int kStrumChords[kStrumChordCount][4] = {
    { 0, 0, 0, 0 },     // Diatonic (from the key)
    { 4, 7, 12, 16 },   // Major
    { 3, 7, 12, 15 },   // Minor
    { 7, 12, 19, 24 },  // Power
    { 5, 7, 12, 17 },   // Sus4
    { 4, 7, 10, 12 },   // Dom7
    { 4, 7, 11, 12 },   // Maj7
    { 3, 7, 10, 12 },   // Min7
    { 12, 24, -12, 19 }, // Octaves
};
constexpr int kDiatonicSteps[4] = { 2, 4, 7, 9 };
constexpr const char* kStrumScaleNames[] = { "Major", "Minor" };
constexpr const char* kStrumNoteNames[] = { "2", "3", "4" };
constexpr const char* kStrumDirectionNames[] = { "Down", "Up", "Alternate" };
constexpr int kMaxStrumVoices = 4;

constexpr double kMaxStrumMs = 80.0;
constexpr double kStrumLeadMs = 8.0;   // a string plays the pick at least this late, so it's known by then
constexpr double kStrumOpenMs = 1.5;   // and is let in this long before its pick
constexpr double kStrumLatestMs = 45.0; // a pick no longer ago than this is the note's; one without (a hammer-on) goes
constexpr double kStrumHammerMs = 20.0; // from this long ago
constexpr double kStrumCertainMs = 120.0; // a note corrected this soon was heard wrong; later, it's another note

// One string of the Strum Machine: the guitar played again a little later, at its own pitch, so it has a pick and a
// ring of its own
class StrumString {
public:
    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        fShifter.prepare(sampleRate);
        fShift.prepare(sampleRate / CapoVoices<1>::kChunk, 0.004);
        fCross = static_cast<float>(1.0 / (0.001 * kStrumOpenMs * sampleRate));
        reset();
    }

    void reset()
    {
        fShifter.reset();
        fGain = 0.0f;
        fOpenIn = fShiftIn = -1;
        fDelay = fOld = 1;
        fFade = 1.0f;
        fOpen = false;
        fShift.snap(0.0f);
    }

    // The string's turn comes `in` samples from now, when it plays what came in `delay` samples before
    void strike(int in, int delay)
    {
        fOpenIn = std::max(in, 0);
        fNext = delay;
        // silent, or it would play the new pick already, at its old turn: stopped there, as by the hand, and it listens
        // from its new place now
        if (!fOpen || delay > fDelay + static_cast<int>(0.001 * fSampleRate))
        {
            fOpen = false;
            move(delay);
        }
    }
    void stop()
    {
        fOpen = false;
        fOpenIn = -1;
    }
    // Its pitch: at its turn if that's still to come, now if `now`, else when it gets to where the note changed
    void tune(float semitones, bool now)
    {
        fWanted = semitones;
        if (fOpenIn < 0)
            fShiftIn = now ? 0 : std::max(0, fDelay - static_cast<int>(0.001 * kStrumHammerMs * fSampleRate));
    }
    float pitch() const { return fWanted; }

    // A chunk of it into out[ch][0, n); false: silent. It runs on while it's silent: the shifter needs some 40 ms of what
    // came before a pick to shift it from its first moment.
    bool run(const DelayLine* lines, uint32_t numChannels, uint32_t n, float (*out)[CapoVoices<1>::kChunk])
    {
        if (fOpenIn >= 0 && (fOpenIn -= static_cast<int>(n)) < 0)
        {
            fOpen = true;
            if (fNext != fDelay)
                move(fNext);
            fShift.snap(fWanted);
            fShiftIn = -1;
            fOpenIn = -1;
        }
        else if (fShiftIn >= 0 && (fShiftIn -= static_cast<int>(n)) < 0)
        {
            fShift.setTarget(fWanted);
            fShiftIn = -1;
        }
        for (uint32_t k = 0; k < n; ++k)
        {
            // sample k of the chunk is n - k samples before the last written
            const auto back = static_cast<size_t>(n - k);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float x = lines[ch].read(static_cast<size_t>(fDelay) + back);
                if (fFade < 1.0f)
                    x = lines[ch].read(static_cast<size_t>(fOld) + back) * (1.0f - fFade) + x * fFade;
                out[ch][k] = x;
            }
            fFade = std::min(1.0f, fFade + fCross);
        }
        fShifter.setRatio(movingRatio(fShift.next()));
        float* io[2] = { out[0], out[1] };
        fShifter.process(io, numChannels, n);
        return fOpen || fGain > 1e-5f;
    }
    float gain(float attack, float release)
    {
        fGain += fOpen ? (1.0f - fGain) * attack : -fGain * release;
        return fGain;
    }

private:
    void move(int delay)
    {
        fOld = fDelay;
        fDelay = delay;
        fFade = 0.0f;
    }

    double fSampleRate = 48000.0;
    CapoShifter fShifter;
    Smoother fShift;
    float fWanted = 0.0f, fGain = 0.0f, fFade = 1.0f, fCross = 0.01f;
    int fDelay = 1, fOld = 1, fNext = 1; // samples
    int fOpenIn = -1, fShiftIn = -1;     // samples until its turn, until its pitch changes; -1: none to come
    bool fOpen = false;
};

class StrumBlock : public Block {
public:
    StrumBlock()
    {
        fLevel.snap(0.8f);
        fDry.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fInput.prepare(sampleRate);
        fStarts.prepare(sampleRate);
        fLevel.prepare(sampleRate);
        fDry.prepare(sampleRate);
        for (StrumString& s : fStrings)
            s.prepare(sampleRate);
        const double longest = kMaxStrumVoices * kMaxStrumMs + kStrumLatestMs + kStrumOpenMs;
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>(std::ceil(longest / 1000.0 * sampleRate)) + kChunk + 8);
        fAttack = 1.0f - EnvelopeFollower::coef(sampleRate, 0.5);
        fRelease = 1.0f - EnvelopeFollower::coef(sampleRate, 80.0);
        fStopped = 1.0f - EnvelopeFollower::coef(sampleRate, 2.0);
        reset();
    }

    bool configure(const nlohmann::json& config) override
    {
        fInput.configure(config);
        return true;
    }

    uint32_t latency() const override { return fInput.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fInput.setRig(input, numChannels); }

    void setParam(int index, float value) override
    {
        const int choice = static_cast<int>(value);
        switch (index)
        {
        case kStrumParamChord:     fChord = std::clamp(choice, 0, kStrumChordCount - 1); fRetune = true; break;
        case kStrumParamKey:       fKey = std::clamp(choice, 0, 11); fRetune = true; break;
        case kStrumParamScale:     fScale = std::clamp(choice, 0, 1); fRetune = true; break;
        case kStrumParamNotes:     fNotes = std::clamp(choice, 0, 2) + 2; break;
        case kStrumParamStrum:     fStrumMs = std::min<float>(value, kMaxStrumMs); break;
        case kStrumParamDirection: fDirection = std::clamp(choice, 0, 2); break;
        case kStrumParamLevel:     fLevel.setTarget(value / 100.0f); break;
        case kStrumParamDry:       fDry.setTarget(value / 100.0f); break;
        case kStrumParamTrack:     fInput.setTrackRig(value); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        if (fSnap)
        {
            fSnap = false;
            fLevel.snap(fLevel.target());
            fDry.snap(fDry.target());
        }
        const float share = 1.0f / std::sqrt(static_cast<float>(fNotes));
        float out[2][kChunk];
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            for (uint32_t i = start; i < start + n; ++i)
            {
                // (io[..][i] is delayed by the lookahead from here on)
                const NoteTracker::Note& note = fInput.process(io, numChannels, i);
                const bool begins = fStarts.process(fInput.heard(), note);
                if (note.on && (fRetune || std::lround(hzToMidi(note.hz)) != fPlayed))
                {
                    const bool now = fRetune || fStarts.sinceStart() < static_cast<int>(kStrumCertainMs / 1000.0 * fSampleRate);
                    fRetune = false;
                    fPlayed = static_cast<int>(std::lround(hzToMidi(note.hz)));
                    for (int v = 0; v < kMaxStrumVoices; ++v)
                        fStrings[static_cast<size_t>(v)].tune(
                            static_cast<float>(strumChordNote(fChord, fKey, fScale, fPlayed, v)), now);
                }
                if (begins)
                    strum();
                // they all stop with the note
                fOff = note.on ? 0 : std::min(fOff + 1, 1 << 30);
                if (fStrumming && fOff > 0 && fStarts.sinceStart() > static_cast<int>(kStrumCertainMs / 1000.0 * fSampleRate))
                {
                    fStrumming = false;
                    for (StrumString& s : fStrings)
                        s.stop();
                }
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                    fLines[ch].write(io[ch][i]);
            }

            float level[kChunk], dry[kChunk];
            for (uint32_t k = 0; k < n; ++k)
            {
                level[k] = fLevel.next() * share;
                dry[k] = fDry.next();
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                for (uint32_t k = 0; k < n; ++k)
                    io[ch][start + k] *= dry[k];
            for (int v = 0; v < fNotes; ++v)
            {
                StrumString& s = fStrings[static_cast<size_t>(v)];
                if (!s.run(fLines, numChannels, n, out))
                    continue;
                for (uint32_t k = 0; k < n; ++k)
                {
                    const float gain = s.gain(fAttack, fStrumming ? fStopped : fRelease) * level[k];
                    for (uint32_t ch = 0; ch < numChannels; ++ch)
                        io[ch][start + k] += out[ch][k] * gain;
                }
            }
        }
    }

    void reset() override
    {
        fInput.reset();
        fStarts.reset();
        for (DelayLine& line : fLines)
            line.reset();
        for (StrumString& s : fStrings)
            s.reset();
        fStrumming = false;
        fUp = false;
        fPlayed = -1;
        fOff = 0;
        fRetune = true;
        fSnap = true;
    }

private:
    static constexpr uint32_t kChunk = CapoVoices<1>::kChunk;

    // A new note: the strings come in one after another, in order of pitch
    void strum()
    {
        const bool up = fDirection == 1 || (fDirection == 2 && fUp);
        fUp = !fUp;
        std::array<size_t, kMaxStrumVoices> order {};
        for (int v = 0; v < fNotes; ++v)
        {
            // (an insertion sort: at most four)
            auto k = static_cast<size_t>(v);
            const int pitch = strumChordNote(fChord, fKey, fScale, std::max(fPlayed, 0), v);
            const auto of = [&](size_t j) { return strumChordNote(fChord, fKey, fScale, std::max(fPlayed, 0), static_cast<int>(order[j])); };
            while (k > 0 && (up ? of(k - 1) < pitch : of(k - 1) > pitch))
            {
                order[k] = order[k - 1];
                --k;
            }
            order[k] = static_cast<size_t>(v);
        }
        const double ms = 0.001 * fSampleRate;
        // when the note was picked: each string plays from there
        const int picked = fStarts.sincePick() < static_cast<int>(kStrumLatestMs * ms) ? fStarts.sincePick()
                                                                                        : static_cast<int>(kStrumHammerMs * ms);
        const int opens = static_cast<int>(kStrumOpenMs * ms);
        const int lead = std::max(static_cast<int>(kStrumLeadMs * ms), picked + opens);
        const int gap = static_cast<int>(fStrumMs * ms);
        for (StrumString& s : fStrings)
            if (&s - fStrings.data() >= fNotes)
                s.stop();
        // Down: the played note is the lowest string, so the strum starts one gap after it; Up starts at the top
        for (int k = 0; k < fNotes; ++k)
        {
            const int delay = lead + (up ? k : k + 1) * gap;
            fStrings[order[static_cast<size_t>(k)]].strike(delay - opens - picked, delay);
        }
        fStrumming = true;
    }

    double fSampleRate = 48000.0;
    TrackedInput fInput;
    NoteStarts fStarts;
    int fChord = 0, fKey = 0, fScale = 0, fNotes = 3, fDirection = 0;
    float fStrumMs = 25.0f;
    Smoother fLevel, fDry;
    std::array<StrumString, kMaxStrumVoices> fStrings;
    DelayLine fLines[2];
    bool fStrumming = false, fUp = false, fRetune = true;
    int fPlayed = -1, fOff = 0;
    float fAttack = 0.01f, fRelease = 0.001f, fStopped = 0.01f;
    bool fSnap = true;
};

// ---------------------------------------------------------------------------------------------------------------------

constexpr const char* kTuneScaleNames[] = { "Chromatic", "Major", "Minor", "Major Pent.", "Minor Pent.", "Blues" };
constexpr int kTuneScaleCount = 6;
// Each scale's notes as a mask of the 12 pitch classes from the key
constexpr uint16_t kTuneScales[kTuneScaleCount] = {
    0xfff,                                                                        // chromatic
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 11), // major
    (1 << 0) | (1 << 2) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 10), // natural minor
    (1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9),                        // major pentatonic
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 7) | (1 << 10),                       // minor pentatonic
    (1 << 0) | (1 << 3) | (1 << 5) | (1 << 6) | (1 << 7) | (1 << 10),            // blues
};

class HardTuneBlock : public Block {
public:
    HardTuneBlock() { fMix.snap(1.0f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fInput.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fVoice.prepare(sampleRate);
        fReturn = 1.0 - EnvelopeFollower::coef(sampleRate, 50.0);
        updateSpeed();
        reset();
    }

    bool configure(const nlohmann::json& config) override
    {
        fInput.configure(config);
        return true;
    }

    uint32_t latency() const override { return fInput.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fInput.setRig(input, numChannels); }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kHardTuneParamKey:    fKey = std::clamp(static_cast<int>(value), 0, 11); break;
        case kHardTuneParamScale:  fScale = std::clamp(static_cast<int>(value), 0, kTuneScaleCount - 1); break;
        case kHardTuneParamSpeed:
            fSpeedMs = value;
            updateSpeed();
            break;
        case kHardTuneParamAmount: fAmount = value / 100.0f; break;
        case kHardTuneParamMix:    fMix.setTarget(value / 100.0f); break;
        case kHardTuneParamTrack:  fInput.setTrackRig(value); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
        }
        constexpr uint32_t kChunk = CapoVoices<1>::kChunk;
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            for (uint32_t i = start; i < start + n; ++i)
            {
                const NoteTracker::Note& note = fInput.process(io, numChannels, i);
                if (fInput.poly() && fInput.frameReady())
                    fChordError = chordError(fInput.frame());
                if (note.on)
                {
                    double error;
                    if (fInput.poly())
                    {
                        error = fChordError;
                    }
                    else
                    {
                        const double played = hzToMidi(note.hz);
                        error = nearestNote(played) - played;
                    }
                    fCorrection += (error * fAmount - fCorrection) * fSpeedCoef;
                }
                else
                {
                    fCorrection += (0.0 - fCorrection) * fReturn;
                }
            }
            // (never straight through while it corrects: a vibrato passes none twice a cycle)
            fVoice.run(0, io, numChannels, start, n, fRatio.next(fCorrection, fAmount == 0.0f), true);
            for (uint32_t k = 0; k < n; ++k)
            {
                const float mix = fMix.next();
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                {
                    float& x = io[ch][start + k];
                    x += (fVoice.out(0, ch, k) - x) * mix;
                }
            }
        }
    }

    double lateness(double before) const override
    {
        // (it corrects by less than a semitone: the tap at its nearest)
        return before + (fAmount > 0.0f && leads(fMix.target(), 1.0f - fMix.target())
                             ? CapoShifter::attackDelay(fSampleRate, 1.0 - 1e-9) : 0.0);
    }

    void reset() override
    {
        fInput.reset();
        fVoice.reset();
        fRatio.reset();
        fCorrection = 0.0;
        fChordError = 0.0;
        fSnap = true;
    }

    // Poly: one shift for the whole chord (a pitch shifter moves every note together): how far its notes are from
    // the nearest notes of the key and scale, on average, the louder notes counting more
    double chordError(const TrackedInput::Frame& f) const
    {
        double sum = 0.0, weights = 0.0;
        for (int b = 0; b < TrackedInput::kBands; ++b)
        {
            const auto k = static_cast<size_t>(b);
            if (!f.sounding[k])
                continue;
            const double hz = fInput.bandHz(b);
            if (hz <= 0.0)
                continue;
            const double played = hzToMidi(hz);
            const double weight = f.level[k];
            sum += (nearestNote(played) - played) * weight;
            weights += weight;
        }
        return weights > 0.0 ? sum / weights : 0.0;
    }

    // The nearest note of the key and scale to a played pitch (MIDI, fractional)
    double nearestNote(double midi) const
    {
        const uint16_t mask = kTuneScales[fScale];
        const auto base = static_cast<int>(std::floor(midi));
        double best = midi;
        double distance = 1e9;
        for (int n = base - 6; n <= base + 7; ++n)
        {
            const int pc = ((n - fKey) % 12 + 12) % 12;
            if (!(mask & (1u << pc)))
                continue;
            const double d = std::fabs(n - midi);
            if (d < distance)
            {
                distance = d;
                best = n;
            }
        }
        return best;
    }

private:
    void updateSpeed() { fSpeedCoef = fSpeedMs < 0.5f ? 1.0 : 1.0 - EnvelopeFollower::coef(fSampleRate, fSpeedMs); }

    double fSampleRate = 48000.0;
    TrackedInput fInput;
    int fKey = 0, fScale = 0;
    float fSpeedMs = 10.0f, fAmount = 1.0f;
    double fSpeedCoef = 1.0, fReturn = 0.001;
    double fCorrection = 0.0;
    double fChordError = 0.0;
    Smoother fMix;
    CapoVoices<1> fVoice;
    RestingRatio fRatio;
    bool fSnap = true;
};

} // namespace

int strumChordNote(int chord, int key, int scale, int playedMidi, int index)
{
    const int c = std::clamp(chord, 0, kStrumChordCount - 1);
    const int v = std::clamp(index, 0, kMaxStrumVoices - 1);
    if (c == 0)
        return harmonySemitones(playedMidi, key, scale, kDiatonicSteps[v]);
    return kStrumChords[c][v];
}

const BlockDescriptor kStrumBlockDescriptor = {
    "strum",
    "Strum Machine",
    Category::Pitch,
    kStrumParamCount,
    {
        ParamSpec { "Chord", "", 0.0f, static_cast<float>(kStrumChordCount - 1), 0.0f, ParamScale::Choice, kStrumChordNames },
        ParamSpec { "Key", "", 0.0f, 11.0f, 0.0f, ParamScale::Choice, kKeyNames },
        ParamSpec { "Scale", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kStrumScaleNames },
        ParamSpec { "Notes", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kStrumNoteNames },
        ParamSpec { "Strum", "ms", 0.0f, 80.0f, 25.0f, ParamScale::Linear },
        ParamSpec { "Direction", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kStrumDirectionNames },
        ParamSpec { "Level", "%", 0.0f, 100.0f, 80.0f, ParamScale::Linear },
        ParamSpec { "Dry", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Window", "ms", 15.0f, 100.0f, 40.0f, ParamScale::Log, nullptr, true },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new StrumBlock()); },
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

const BlockDescriptor kHardTuneBlockDescriptor = {
    "hardtune",
    "Hard Tune",
    Category::Pitch,
    kHardTuneParamCount,
    {
        ParamSpec { "Key", "", 0.0f, 11.0f, 0.0f, ParamScale::Choice, kKeyNames },
        ParamSpec { "Scale", "", 0.0f, static_cast<float>(kTuneScaleCount - 1), 1.0f, ParamScale::Choice, kTuneScaleNames },
        ParamSpec { "Speed", "ms", 0.0f, 300.0f, 10.0f, ParamScale::Linear },
        ParamSpec { "Amount", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Window", "ms", 10.0f, 60.0f, 25.0f, ParamScale::Log, nullptr, true },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new HardTuneBlock()); },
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
