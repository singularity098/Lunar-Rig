// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/ResonatorBlocks.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kKeyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
constexpr const char* kTuningNames[] = { "Drone", "Major", "Minor", "Sitar", "Open" };
constexpr int kStrings = 12;
// Each tuning's strings, in semitones from the key's note in the third octave (C3..B3); the doubled strings are
// detuned a little (kDetune), so they shimmer against each other as real courses do
constexpr int kTunings[5][kStrings] = {
    { -12, -5, 0, 0, 7, 12, 12, 19, 24, 24, 31, 36 },   // Drone: root and fifth over four octaves
    { -12, -8, -5, 0, 4, 7, 12, 16, 19, 24, 28, 31 },  // Major
    { -12, -9, -5, 0, 3, 7, 12, 15, 19, 24, 27, 31 },  // Minor
    { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19 },      // Sitar: the sympathetic strings tuned to a raga's scale
    { -12, -7, -2, 3, 7, 12, 0, 5, 10, 15, 19, 24 },   // Open: a guitar's open strings (the key is the low string), twice
};
constexpr float kDetune[kStrings] = { 0.0f, 0.0f, -2.0f, 2.5f, 0.0f, -1.5f, 2.0f, 0.0f, -2.0f, 1.5f, 0.0f, 1.0f };
constexpr double kMinHz = 55.0;

// Twelve strings that nothing plucks: what you play shakes them, and each answers to its own note and harmonics.
//
// A string is a loop one period long: a delay in whole samples, an allpass for the rest of the period (it takes nothing
// from the string's highs, as reading between samples does) and a low-pass for what the wire loses, the highs first.
// The low-pass's own delay is taken off the loop's and its loss at the string's note off the loop's gain, so a string is
// in tune and rings for Decay whatever the Damping (2026-12-24: it was up to 6 cents sharp, and rang for a third of a
// second of the three set).
class SympatheticBlock : public Block {
public:
    SympatheticBlock() { fLevel.snap(0.5f); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fLevel.prepare(sampleRate);
        fWidth.prepare(sampleRate);
        fExcite.prepare(sampleRate);
        fGlide = static_cast<float>(1.0 - std::exp(-kChunk / (0.04 * sampleRate)));
        fRingOut = static_cast<float>(1.0 / (0.3 * sampleRate));
        for (Bank& bank : fBanks)
            for (String& string : bank.strings)
                string.line.prepare(static_cast<size_t>(sampleRate / kMinHz) + 8);
        fHighPass.setHighPass(sampleRate, 60.0);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kSympParamKey:     fKey = std::clamp(static_cast<int>(value), 0, 11); break;
        case kSympParamTuning:  fTuning = std::clamp(static_cast<int>(value), 0, 4); break;
        case kSympParamDecay:   fDecayTo = std::log(std::max(0.05f, value)); break;
        case kSympParamDamping: fDampingTo = value / 100.0f; break;
        case kSympParamExcite:  fExcite.setTarget(0.4f * std::exp2(6.0f * value / 100.0f - 3.0f)); break;
        case kSympParamWidth:   fWidth.setTarget(value / 100.0f); break;
        case kSympParamLevel:   fLevel.setTarget(value / 100.0f); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (fChunk == 0)
                control();
            fChunk = (fChunk + 1) % kChunk;

            const float mono = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
            const float drive = fHighPass.process(mono) * fExcite.next();
            float mid, side;
            ring(fBanks[fPlaying], drive, mid, side);
            if (fLeaving > 0.0f)
            {
                // the strings from before the key or tuning changed ring out
                float oldMid, oldSide;
                ring(fBanks[1 - fPlaying], 0.0f, oldMid, oldSide);
                mid += oldMid * fLeaving * fLeaving;
                side += oldSide * fLeaving * fLeaving;
                fLeaving = std::max(0.0f, fLeaving - fRingOut);
            }
            const float level = fLevel.next();
            side *= fWidth.next();
            // the strings never clip, however hard they ring
            const float left = std::tanh(mid + side) * level;
            const float right = std::tanh(mid - side) * level;
            if (numChannels == 1)
            {
                io[0][i] += 0.5f * (left + right);
            }
            else
            {
                io[0][i] += left;
                io[1][i] += right;
            }
        }
    }

    void reset() override
    {
        for (Bank& bank : fBanks)
            clear(bank);
        fHighPass.reset();
        fLeaving = 0.0f;
        fChunk = 0;
        fSnap = true;
    }

private:
    static constexpr int kChunk = 32; // samples between updates of the strings while a knob moves
    static constexpr float kLoudness = 1.6f;

    struct String {
        DelayLine line;
        int delay = 100;       // the loop's whole samples,
        float allpass = 0.0f;  // ... the rest,
        float loss = 0.0f;     // ... its low-pass (a pole; 0 passes everything)
        float feedback = 0.0f; // ... and its gain
        float turned = 0.0f, low = 0.0f; // the two filters' states
        float excite = 0.0f;
    };
    struct Bank {
        std::array<String, kStrings> strings;
        int key = -1, tuning = -1;
    };

    static void clear(Bank& bank)
    {
        for (String& string : bank.strings)
        {
            string.line.reset();
            string.turned = string.low = 0.0f;
        }
    }

    static void ring(Bank& bank, float drive, float& mid, float& side)
    {
        float even = 0.0f, odd = 0.0f; // (every other string on either side)
        for (size_t s = 0; s < kStrings; s += 2)
        {
            even += turn(bank.strings[s], drive);
            odd += turn(bank.strings[s + 1], drive);
        }
        mid = 0.5f * (even + odd);
        side = 0.5f * (even - odd);
    }

    static float turn(String& string, float drive)
    {
        const float back = string.allpass * (string.line.read(string.delay) - string.turned) + string.line.read(string.delay + 1);
        string.turned = back;
        string.low = back + (string.low - back) * string.loss;
        const float y = string.feedback * string.low;
        string.line.write(y + drive * string.excite);
        return y;
    }

    void control()
    {
        if (fSnap)
        {
            fSnap = false;
            fLevel.snap(fLevel.target());
            fWidth.snap(fWidth.target());
            fExcite.snap(fExcite.target());
            fDecay = fDecayTo;
            fDamping = fDampingTo;
            fBanks[fPlaying].key = fKey;
            fBanks[fPlaying].tuning = fTuning;
            tune(fBanks[fPlaying]);
            return;
        }
        if ((fKey != fBanks[fPlaying].key || fTuning != fBanks[fPlaying].tuning) && fLeaving <= 0.0f)
        {
            fPlaying = 1 - fPlaying;
            fLeaving = 1.0f;
            clear(fBanks[fPlaying]);
            fBanks[fPlaying].key = fKey;
            fBanks[fPlaying].tuning = fTuning;
            tune(fBanks[fPlaying]);
        }
        if (std::fabs(fDecayTo - fDecay) > 1e-3f || std::fabs(fDampingTo - fDamping) > 1e-3f)
        {
            fDecay += (fDecayTo - fDecay) * fGlide;
            fDamping += (fDampingTo - fDamping) * fGlide;
            tune(fBanks[fPlaying]);
        }
    }

    void tune(Bank& bank)
    {
        const double decay = std::exp(fDecay);
        for (size_t s = 0; s < kStrings; ++s)
        {
            String& string = bank.strings[s];
            const double midi = 48 + bank.key + kTunings[bank.tuning][s] + kDetune[s] / 100.0;
            const double hz = std::max(kMinHz, 440.0 * std::exp2((midi - 69.0) / 12.0));
            const double w = 2.0 * M_PI * hz / fSampleRate, cosW = std::cos(w);
            // what's left of the note after each turn, for it to be 60 dB down after Decay
            const double left = std::pow(0.001, 1.0 / (decay * hz));

            // the low-pass, from wide open down to about the 3rd harmonic; but no more than takes four fifths of what the
            // note itself may lose, or it couldn't ring that long
            const double wanted = std::exp(-2.0 * M_PI * hz * std::exp2(7.0 * (1.0 - fDamping) + 1.5) / fSampleRate);
            const double g = std::pow(left, 1.6), b = 1.0 - g * cosW; // (g: that much, squared)
            const double most = (b - std::sqrt(std::max(0.0, b * b - (1.0 - g) * (1.0 - g)))) / (1.0 - g);
            const double p = std::min(wanted, most);
            string.loss = static_cast<float>(p);
            const double passed = (1.0 - p) / std::sqrt(1.0 - 2.0 * p * cosW + p * p);
            string.feedback = static_cast<float>(left / passed);

            // the loop is a period long at the string's note: the low-pass's delay, whole samples, and the allpass's
            const double delay = fSampleRate / hz - std::atan2(p * std::sin(w), 1.0 - p * cosW) / w;
            string.delay = std::max(1, static_cast<int>(delay - 0.5));
            const double rest = delay - string.delay;
            string.allpass = static_cast<float>(std::sin(0.5 * (1.0 - rest) * w) / std::sin(0.5 * (1.0 + rest) * w));

            // A long ring takes in less of each sample: half way between as loud for a held note whatever the Decay (it
            // builds up for longer) and as loud for a pick
            const double atThree = std::pow(0.001, 1.0 / (3.0 * hz));
            string.excite = kLoudness * static_cast<float>(std::sqrt((1.0 - left) * (1.0 - atThree)) * std::pow(hz / 165.0, 0.25));
        }
    }

    double fSampleRate = 48000.0;
    int fKey = 4, fTuning = 0;
    float fDecayTo = 1.0986f, fDecay = 1.0986f; // log s
    float fDampingTo = 0.4f, fDamping = 0.4f;
    float fGlide = 1.0f, fRingOut = 0.0f;
    float fLeaving = 0.0f; // the other bank's fade
    size_t fPlaying = 0;
    int fChunk = 0;
    bool fSnap = true;
    Smoother fLevel, fWidth, fExcite;
    Biquad fHighPass;
    std::array<Bank, 2> fBanks;
};

// ---------------------------------------------------------------------------------------------------------------------

class JawariBlock : public Block {
public:
    JawariBlock()
    {
        fMix.snap(1.0f);
        fLevel.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fMix.prepare(sampleRate);
        fLevel.prepare(sampleRate);
        for (int ch = 0; ch < 2; ++ch)
        {
            fOversampler[ch].prepare();
            fEnvelope[ch].prepare(sampleRate, 1.0, 150.0);
        }
        fPeakRelease = EnvelopeFollower::coef(sampleRate, 1500.0);
        for (OnePole& filter : fCoupling)
            filter.setLowPass(sampleRate, 20.0);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kJawariParamBuzz:  fBuzz = value / 100.0f; break;
        case kJawariParamBloom: fBloom = value / 100.0f; break;
        case kJawariParamColor: fColor = value; break;
        case kJawariParamMix:   fMix.setTarget(value / 100.0f); break;
        case kJawariParamLevel: fLevel.setTarget(dbToGain(value)); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
            fLevel.snap(fLevel.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const float mix = fMix.next(), level = fLevel.next();
            fGlide = (fGlide + 1) % kGlideInterval;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                const float env = fEnvelope[ch].process(x);
                // the note's peak, held and let go slowly: how far the note has faded
                fPeak[ch] = env > fPeak[ch] ? env : fPeak[ch] * fPeakRelease;
                const float faded = fPeak[ch] > 1e-6f ? 1.0f - std::min(1.0f, env / fPeak[ch]) : 0.0f;
                // where the swing meets the bridge, as a share of the level: lower with Buzz, and lower still as the
                // note fades with Bloom
                const float contact = std::clamp(1.0f - fBuzz * (0.45f + 0.5f * fBloom * faded), 0.08f, 1.0f);
                const float bridge = std::max(1e-5f, env * contact);
                const float folded = fOversampler[ch].process(x, [bridge](float v) {
                    // past the bridge the string folds back off its curve: this is only what the fold changes (taken
                    // from x out here instead, the oversampler's own phase shift would count as buzz)
                    return v <= bridge ? 0.0f : -1.7f * (v - bridge);
                });
                // with Bloom the buzz also grows louder as the note fades
                const float buzz = fCoupling[ch].highPass(folded * (1.0f + 1.5f * fBloom * faded));
                // and the pitch it rings at slides down, as the string comes to rest further along the bridge
                if (fGlide == 0)
                    tuneResonance(ch, faded);
                const float wet = x + 1.6f * buzz + 2.5f * fResonance[ch].process(buzz).band;
                io[ch][i] = (x + (wet - x) * mix) * level;
            }
        }
    }

    void reset() override
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fOversampler[ch].reset();
            fEnvelope[ch].reset();
            fResonance[ch].reset();
            fCoupling[ch].reset();
            fPeak[ch] = 0.0f;
            tuneResonance(ch, 0.0f);
        }
        fSnap = true;
    }

private:
    static constexpr int kGlideInterval = 32;

    // Color is where a note half faded rings; at 100% Bloom it starts most of an octave above and ends as far below
    void tuneResonance(uint32_t ch, float faded)
    {
        const double hz = fColor * std::exp2(fBloom * (0.8 - 1.6 * faded));
        fResonance[ch].set(fSampleRate, std::min(hz, 0.45 * fSampleRate), 2.5);
    }

    double fSampleRate = 48000.0;
    float fBuzz = 0.6f, fBloom = 0.5f, fColor = 2500.0f;
    float fPeakRelease = 0.9999f;
    Smoother fMix, fLevel;
    Oversampler4x fOversampler[2];
    EnvelopeFollower fEnvelope[2];
    Svf fResonance[2];
    OnePole fCoupling[2]; // folding one side of the wave leaves DC
    int fGlide = 0;
    float fPeak[2] = { 0.0f, 0.0f };
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kSympatheticBlockDescriptor = {
    "sympathetic",
    "Sympathetic Strings",
    Category::Reverb,
    kSympParamCount,
    {
        ParamSpec { "Key", "", 0.0f, 11.0f, 4.0f, ParamScale::Choice, kKeyNames },
        ParamSpec { "Tuning", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kTuningNames },
        ParamSpec { "Decay", "s", 0.3f, 10.0f, 3.0f, ParamScale::Log },
        ParamSpec { "Damping", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Excite", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Level", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new SympatheticBlock()); },
};

const BlockDescriptor kJawariBlockDescriptor = {
    "jawari",
    "Jawari",
    Category::Distortion,
    kJawariParamCount,
    {
        ParamSpec { "Buzz", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Bloom", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Color", "Hz", 500.0f, 8000.0f, 2500.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new JawariBlock()); },
};

} // namespace lunarrig
