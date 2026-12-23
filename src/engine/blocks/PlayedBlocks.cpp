// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/PlayedBlocks.hpp"

#include "engine/blocks/PitchBlocks.hpp"
#include "engine/blocks/TrackedInput.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/PitchShifter.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kKeyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
constexpr double kMaxWindowMs = 100.0;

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
        fLevel.prepare(sampleRate);
        fDry.prepare(sampleRate);
        for (Smoother& s : fShift)
            s.prepare(sampleRate, 0.01);
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>(std::ceil(kMaxWindowMs / 1000.0 * sampleRate)) + 8);
        fMaxWindow = static_cast<float>(kMaxWindowMs / 1000.0 * sampleRate);
        fAttack = 1.0f - EnvelopeFollower::coef(sampleRate, 3.0);
        fRelease = 1.0f - EnvelopeFollower::coef(sampleRate, 80.0);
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
        case kStrumParamStrum:     fStrumMs = value; break;
        case kStrumParamDirection: fDirection = std::clamp(choice, 0, 2); break;
        case kStrumParamLevel:     fLevel.setTarget(value / 100.0f); break;
        case kStrumParamDry:       fDry.setTarget(value / 100.0f); break;
        case kStrumParamWindow:    fWindowMs = std::min<float>(value, kMaxWindowMs); break;
        case kStrumParamTrack:     fInput.setTrackRig(value); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fLevel.snap(fLevel.target());
            fDry.snap(fDry.target());
        }
        const float baseWindow = std::min(fMaxWindow, static_cast<float>(fWindowMs / 1000.0 * fSampleRate));
        for (uint32_t i = 0; i < frames; ++i)
        {
            // (io[..][i] is delayed by the lookahead from here on)
            const NoteTracker::Note& note = fInput.process(io, numChannels, i);
            if (note.on && (fRetune || std::lround(hzToMidi(note.hz)) != fPlayed))
            {
                fRetune = false;
                fPlayed = static_cast<int>(std::lround(hzToMidi(note.hz)));
                for (int v = 0; v < kMaxStrumVoices; ++v)
                    fShift[v].setTarget(static_cast<float>(strumChordNote(fChord, fKey, fScale, fPlayed, v)));
            }
            if (note.onset)
                strum();
            if (!note.on)
                fStrumming = false;
            else
                ++fSinceStrum;

            const float window = pitchSyncWindow(baseWindow, note.hz > 0.0 ? fSampleRate / note.hz : 0.0, fMaxWindow);
            const float level = fLevel.next(), dry = fDry.next();
            double ratios[kMaxStrumVoices];
            float gains[kMaxStrumVoices];
            for (int v = 0; v < kMaxStrumVoices; ++v)
            {
                ratios[v] = semitonesToRatio(fShift[v].next());
                // each string comes in at its turn in the strum, and they all stop with the note
                const bool open = fStrumming && v < fNotes && fSinceStrum >= fStartAt[v];
                const float target = open ? 1.0f : 0.0f;
                fGain[v] += (target - fGain[v]) * (target > fGain[v] ? fAttack : fRelease);
                gains[v] = fGain[v] * level;
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                fLines[ch].write(x);
                float wet = 0.0f;
                for (int v = 0; v < kMaxStrumVoices; ++v)
                    if (gains[v] > 1e-5f)
                        wet += fVoices[ch][v].read(fLines[ch], ratios[v], window) * gains[v];
                    else
                        fVoices[ch][v].read(fLines[ch], ratios[v], window);
                io[ch][i] = x * dry + wet * (1.0f / std::sqrt(static_cast<float>(fNotes)));
            }
        }
    }

    void reset() override
    {
        fInput.reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            for (int v = 0; v < kMaxStrumVoices; ++v)
                fVoices[ch][v].reset(fWindowMs / 1000.0f * static_cast<float>(fSampleRate), 0.25 * v);
        }
        for (float& g : fGain)
            g = 0.0f;
        fStrumming = false;
        fUp = false;
        fPlayed = -1;
        fRetune = true;
        fSnap = true;
    }

private:
    // A new pick: the strings come in one after another, in order of pitch
    void strum()
    {
        const bool up = fDirection == 1 || (fDirection == 2 && fUp);
        fUp = !fUp;
        std::array<int, kMaxStrumVoices> order {};
        for (int v = 0; v < fNotes; ++v)
        {
            // (an insertion sort: at most four)
            int k = v;
            const float pitch = fShift[v].target();
            while (k > 0 && (up ? fShift[order[k - 1]].target() < pitch : fShift[order[k - 1]].target() > pitch))
            {
                order[k] = order[k - 1];
                --k;
            }
            order[k] = v;
        }
        const auto gap = static_cast<int64_t>(fStrumMs / 1000.0f * fSampleRate);
        // Down: the played note is the lowest string, so the strum starts one gap after it; Up starts at the top
        for (int k = 0; k < fNotes; ++k)
            fStartAt[order[k]] = (up ? k : k + 1) * gap;
        fSinceStrum = 0;
        fStrumming = true;
    }

    double fSampleRate = 48000.0;
    TrackedInput fInput;
    int fChord = 0, fKey = 0, fScale = 0, fNotes = 3, fDirection = 0;
    float fStrumMs = 25.0f, fWindowMs = 40.0f;
    Smoother fLevel, fDry;
    std::array<Smoother, kMaxStrumVoices> fShift;
    DelayLine fLines[2];
    PitchVoice fVoices[2][kMaxStrumVoices];
    float fMaxWindow = 4800.0f;
    std::array<float, kMaxStrumVoices> fGain {};
    std::array<int64_t, kMaxStrumVoices> fStartAt {};
    int64_t fSinceStrum = 0;
    bool fStrumming = false, fUp = false, fRetune = true;
    int fPlayed = -1;
    float fAttack = 0.01f, fRelease = 0.001f;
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
        for (DelayLine& line : fLines)
            line.prepare(static_cast<size_t>(std::ceil(kMaxWindowMs / 1000.0 * sampleRate)) + 8);
        fMaxWindow = static_cast<float>(kMaxWindowMs / 1000.0 * sampleRate);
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
        case kHardTuneParamWindow: fWindowMs = std::min<float>(value, kMaxWindowMs); break;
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
        const float baseWindow = std::min(fMaxWindow, static_cast<float>(fWindowMs / 1000.0 * fSampleRate));
        for (uint32_t i = 0; i < frames; ++i)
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
            const double ratio = semitonesToRatio(fCorrection);
            const float window = pitchSyncWindow(baseWindow, note.hz > 0.0 ? fSampleRate / note.hz : 0.0, fMaxWindow);
            const float mix = fMix.next();
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                fLines[ch].write(x);
                const float tuned = fVoices[ch].read(fLines[ch], ratio, window);
                io[ch][i] = x + (tuned - x) * mix;
            }
        }
    }

    void reset() override
    {
        fInput.reset();
        for (int ch = 0; ch < 2; ++ch)
        {
            fLines[ch].reset();
            fVoices[ch].reset(fWindowMs / 1000.0f * static_cast<float>(fSampleRate));
        }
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
    float fSpeedMs = 10.0f, fAmount = 1.0f, fWindowMs = 25.0f;
    double fSpeedCoef = 1.0, fReturn = 0.001;
    double fCorrection = 0.0;
    double fChordError = 0.0;
    Smoother fMix;
    DelayLine fLines[2];
    PitchVoice fVoices[2];
    float fMaxWindow = 4800.0f;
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
        ParamSpec { "Window", "ms", 15.0f, 100.0f, 40.0f, ParamScale::Log },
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
        ParamSpec { "Window", "ms", 10.0f, 60.0f, 25.0f, ParamScale::Log },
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
