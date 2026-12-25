// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/FeedbackBlock.hpp"

#include "engine/blocks/NoteStarts.hpp"
#include "engine/blocks/TrackedInput.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp" // dryGainForMix()
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>

namespace lunarrig {

namespace {

constexpr const char* kHarmonicNames[] = { "Octave", "Oct+5th", "2 Oct", "5th" };

// The harmonic as a multiple of the note, and the partial of the string it's kept in phase with: `partial` turns of the
// string's fundamental to `turns` of its own
struct Harmonic {
    double ratio;
    double turns; // the partial's phase over the tone's
};
constexpr Harmonic kHarmonics[] = { { 2.0, 1.0 }, { 3.0, 1.0 }, { 4.0, 1.0 }, { 1.5, 2.0 } };

constexpr float kMaxGainDb = 36.0f;   // Sustain at 100%: how far a fading note is brought back up
constexpr float kFloor = 0.001f;      // -60 dB: quieter than this, the note is let go
constexpr double kRiseDb = 45.0;      // a second: no string dies faster, but a palm mute does, and isn't held
constexpr double kLetGoDb = 60.0;     // a second: back to its own level once the note has ended
constexpr double kBodyMs = 90.0;      // from the pick until what sounds is the note's body, whose level is held
constexpr double kQuietDb = -48.0;    // the harmonic at the start of Bloom
constexpr double kPastDb = 6.0;       // ... and what it would have grown to by its end, but for the speaker's limit
constexpr double kDuckMs = 50.0;      // a pick heard, but no new note after this long: the harmonic comes back
constexpr float kToneLevel = 0.62f;   // the harmonic's peak over the note's: about as loud, a sine having no spikes
constexpr float kGiveWay = 0.8f;      // how much of the note the harmonic takes away, both at full

class FeedbackBlock : public Block {
public:
    FeedbackBlock() { fMix.snap(1.0f); }

    bool configure(const nlohmann::json& config) override
    {
        fHasTrack = config.is_object() && config.contains(kFeedbackTrackKey);
        fTracked.setTrackRig(fHasTrack ? fTrack : 1.0f);
        fTracked.configure(config);
        return true;
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fTracked.prepare(sampleRate);
        fStarts.prepare(sampleRate);
        fLevel.setWindow(sampleRate, 30.0);
        fMix.prepare(sampleRate);
        fHold.prepare(sampleRate, 0.004);
        fBody = static_cast<int>(kBodyMs / 1000.0 * sampleRate);
        fDuckFor = static_cast<int>(kDuckMs / 1000.0 * sampleRate);
        fRise = std::pow(10.0, kRiseDb / 20.0 / sampleRate);
        fFall = std::pow(10.0, -kLetGoDb / 20.0 / sampleRate);
        fFadeOut = 1.0f - EnvelopeFollower::coef(sampleRate, 6.0);
        fFadeIn = 1.0f - EnvelopeFollower::coef(sampleRate, 25.0);
        fGlide = 1.0 - std::exp(-1.0 / (0.015 * sampleRate));
        fListen = 1.0 - std::exp(-2.0 * M_PI * 18.0 / sampleRate);
        fPull = 1.0 - std::exp(-2.0 * M_PI * 4.0 / sampleRate);
        fWanderStep = 1.0 / sampleRate;
        updateTone();
        updateSustain();
        updateBloom();
        reset();
    }

    uint32_t latency() const override { return fTracked.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fTracked.setRig(input, numChannels); }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kFeedbackParamSustain:
            fSustain = value / 100.0f;
            updateSustain();
            break;
        case kFeedbackParamBloom:
            fBloomMs = value;
            updateBloom();
            break;
        case kFeedbackParamHarmonic: {
            const Harmonic& h = kHarmonics[std::clamp(static_cast<int>(value), 0, 3)];
            if (h.ratio != fHarmonic.ratio)
                fChanged = true; // the tone fades out and grows again as the new one
            fHarmonic = h;
            break;
        }
        case kFeedbackParamFeedback: fFeedback = value / 100.0f; break;
        case kFeedbackParamTone:
            fToneHz = value;
            updateTone();
            break;
        case kFeedbackParamMix: fMix.setTarget(value / 100.0f); break;
        case kFeedbackParamTrack:
            fTrack = value;
            fTracked.setTrackRig(fHasTrack ? value : 1.0f);
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            fMix.snap(fMix.target());
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            const NoteTracker::Note& note = fTracked.process(io, numChannels, i);
            const float mono = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
            const bool started = fStarts.process(fTracked.heard(), note);
            const float level = fLevel.process(std::fabs(mono));

            const float gain = hold(note, level);
            const float tone = harmonic(note, mono, started) * std::min(level * gain, fHeld) * kToneLevel;
            const float left = gain * (1.0f - kGiveWay * fShare);

            const float mix = fMix.next();
            const float dryGain = dryGainForMix(mix), wetGain = wetGainForMix(mix);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = io[ch][i];
                float wet = x * left + tone;
                if (fToneOn && ch < 2)
                    wet = fTone[ch].process(wet);
                io[ch][i] = x * dryGain + wet * wetGain;
            }
        }
    }

    void reset() override
    {
        fTracked.reset();
        fStarts.reset();
        fLevel.reset();
        for (Biquad& filter : fTone)
            filter.reset();
        fHeld = 0.0f;
        fGain = 1.0;
        fHold.snap(1.0f);
        fGrown = 0.0;
        fRestart = true;
        fShare = 0.0f;
        fHz = 0.0;
        fPhase = 0.0;
        fHeard = {};
        fWander = 0.0;
        fSnap = true;
    }

private:
    // The gain that holds the note at the level of its body, which goes up only slowly and comes down at once: a pick is
    // never louder than what is held
    float hold(const NoteTracker::Note& note, float level)
    {
        // only a jump in the level is a pick here: a hammer-on, or a string picked again as softly as it still rang, is held
        // at the level of the note before it, with no step down in it
        if (fStarts.sinceJump() < fBody)
            fHeld = level; // the pick, and what follows it, as they are
        else
            fHeld = std::max(level, fHeld * fHeldDecay);
        if (!note.on || level < kFloor)
            fGain = std::max(1.0, fGain * fFall);
        else
            fGain = std::min({ fGain * fRise, static_cast<double>(fMaxGain), static_cast<double>(fHeld / level) });
        fGain = std::max(fGain, 1.0);
        // (smoothed, but never over what keeps the note at its level)
        fHold.setTarget(static_cast<float>(fGain));
        const float smooth = fHold.next();
        const float most = level > 1e-6f ? std::max(1.0f, fHeld / level) : 1.0f;
        if (smooth > most)
            fHold.snap(most);
        return std::min(smooth, most);
    }

    // The harmonic, as loud as fShare says (0..1: how far it has grown, times Feedback)
    float harmonic(const NoteTracker::Note& note, float in, bool started)
    {
        if (started || fChanged)
        {
            fRestart = true; // once the last one has faded
            fChanged = false;
        }
        const bool ducked = fRestart || !note.on || fStarts.sincePick() < fDuckFor;
        if (note.on && !fRestart)
            fGrown = std::min(1.0, fGrown + fBloomStep);
        // even dB, and round the corner into the level the speaker can give
        const double x = std::pow(10.0, (kQuietDb + (kPastDb - kQuietDb) * fGrown) / 20.0);
        const auto grown = static_cast<float>(x / std::sqrt(1.0 + x * x));
        const float target = ducked ? 0.0f : grown * fFeedback;
        fShare += (target - fShare) * (target < fShare ? fFadeOut : fFadeIn);
        if (fRestart && fShare < 0.003f)
        {
            // silent: the tone starts over, at the new note
            fRestart = false;
            fGrown = 0.0;
            fHz = 0.0;
        }
        if (note.on && note.hz > 0.0 && !fRestart)
        {
            if (fHz <= 0.0)
            {
                fHz = note.hz;
                fHeard = {};
                fLocked = 0.0;
            }
            fHz += (note.hz - fHz) * fGlide;
        }
        if (fHz <= 0.0)
            return 0.0f;
        fPhase += fHz * fHarmonic.ratio / fSampleRate;
        fPhase -= std::floor(fPhase);

        // the string's partial, heard against the tone's phase: the tone is pulled into step with it (hard at first,
        // while it can't be heard)
        const double turn = 2.0 * M_PI * fPhase;
        const double c = std::cos(turn), s = std::sin(turn);
        const double pc = fHarmonic.turns == 2.0 ? c * c - s * s : c, ps = fHarmonic.turns == 2.0 ? 2.0 * s * c : s;
        fHeard += (std::complex<double>(in * pc, -in * ps) - fHeard) * fListen;
        const double size = std::abs(fHeard);
        if (size > 1e-5)
        {
            const double off = std::arg(fHeard) / (2.0 * M_PI * fHarmonic.turns);
            fLocked = std::min(1.0, fLocked + 10.0 / fSampleRate);
            fPhase += off * fPull * (fLocked < 1.0 ? 8.0 : 1.0);
        }

        // it never stands quite still: a slow drift of a decibel or so either way
        fWander += fWanderStep;
        if (fWander >= 3600.0)
            fWander = 0.0;
        const double drift = 1.0 + 0.07 * std::sin(2.0 * M_PI * 0.37 * fWander) + 0.05 * std::sin(2.0 * M_PI * 0.83 * fWander);
        // the speaker's own touch of second and third harmonic (sin 2x = 2 s c, sin 3x = s (3 - 4 s s))
        const double y = c + 0.05 * (2.0 * c * c - 1.0) + 0.03 * c * (4.0 * c * c - 3.0);
        return static_cast<float>(y * drift) * fShare;
    }

    void updateSustain()
    {
        fMaxGain = dbToGain(kMaxGainDb * fSustain);
        // how long the held level takes to let go: half a second at 0%, about 20 s at 100%
        const double seconds = 0.5 + 20.0 * fSustain * fSustain;
        fHeldDecay = static_cast<float>(std::exp(-1.0 / (seconds * fSampleRate)));
    }

    void updateBloom() { fBloomStep = 1.0 / (std::max(1.0f, fBloomMs) / 1000.0 * fSampleRate); }

    void updateTone()
    {
        fToneOn = fToneHz < 19900.0f;
        for (Biquad& filter : fTone)
            filter.setLowPass(fSampleRate, std::min<double>(fToneHz, 0.45 * fSampleRate));
    }

    double fSampleRate = 48000.0;
    TrackedInput fTracked;
    NoteStarts fStarts;
    PeakHold fLevel;
    float fTrack = 1.0f;
    bool fHasTrack = false;

    // the controls
    float fSustain = 0.6f, fBloomMs = 2000.0f, fFeedback = 0.7f, fToneHz = 8000.0f;
    Harmonic fHarmonic = kHarmonics[0];
    Smoother fMix;
    Biquad fTone[2];
    bool fToneOn = true;

    int fBody = 4320, fDuckFor = 2400;

    // the held level
    float fHeld = 0.0f, fHeldDecay = 1.0f, fMaxGain = 1.0f;
    double fGain = 1.0, fRise = 1.0, fFall = 1.0;
    Smoother fHold;

    // the harmonic
    bool fRestart = true, fChanged = false;
    double fGrown = 0.0, fBloomStep = 0.0;      // 0..1 over Bloom
    float fShare = 0.0f, fFadeOut = 1.0f, fFadeIn = 1.0f;
    double fHz = 0.0, fGlide = 1.0;
    double fPhase = 0.0;                        // turns
    std::complex<double> fHeard {};
    double fListen = 0.0, fPull = 0.0, fLocked = 0.0;
    double fWander = 0.0, fWanderStep = 0.0;    // seconds
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kFeedbackBlockDescriptor = {
    "sustainer",
    "Feedback",
    Category::Pitch,
    kFeedbackParamCount,
    {
        ParamSpec { "Sustain", "%", 0.0f, 100.0f, 60.0f, ParamScale::Linear },
        ParamSpec { "Bloom", "ms", 100.0f, 10000.0f, 2000.0f, ParamScale::Log },
        ParamSpec { "Harmonic", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kHarmonicNames },
        ParamSpec { "Feedback", "%", 0.0f, 100.0f, 70.0f, ParamScale::Linear },
        ParamSpec { "Tone", "Hz", 1000.0f, 20000.0f, 8000.0f, ParamScale::Log },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Track", "", 0.0f, 1.0f, 1.0f, ParamScale::Choice, TrackedInput::kTrackNames },
    },
    [] { return std::unique_ptr<Block>(new FeedbackBlock()); },
    -1,
    -1,
    false,
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true,  // lookahead
    false, // stereo
    true,  // poly
    "sustainer e-bow ebow infinite sustain", // alsoFoundBy
};

} // namespace lunarrig
