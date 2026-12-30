// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/WahBlocks.hpp"

#include "engine/TempoSync.hpp"
#include "engine/blocks/ThresholdGate.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/PeakHold.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"
#include "engine/dsp/WahCircuit.hpp"
#include "engine/dsp/Waveshapers.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

constexpr const char* kWahTypeNames[] = { "Classic", "Vox", "Wide", "Bass" };

// The types: what differs from a Cry Baby in the circuit (dsp/WahCircuit.hpp). gainDb makes each about as loud as
// bypass over its sweep, on the owner's recordings.
struct WahVoicing {
    double low, high; // Hz, heel and toe
    double resonance; // against a Cry Baby's (Q 8 at the heel, 2 at the toe)
    double coupling;  // F
    double lows;
    double gainDb;
};

constexpr WahVoicing kWahVoicings[] = {
    { 400.0, 2200.0, 1.0, 10e-9, 0.0, -4.5 },  // Classic: a Cry Baby GCB-95
    { 450.0, 1700.0, 0.8, 15e-9, 0.0, -5.0 },  // Vox: a V847, a shorter sweep, softer, with more of the lows
    { 250.0, 3200.0, 1.25, 10e-9, 0.0, -3.0 }, // Wide: further than either, sharper
    { 180.0, 1800.0, 0.8, 10e-9, 1.0, -1.0 },  // Bass: a 105Q's sweep, the lows going round it
};

WahCircuit::Voicing circuitVoicing(const WahVoicing& v, double sharper)
{
    // (a sharper peak is a higher one: most of how much louder that sounds is taken back)
    return { v.low, v.high, v.resonance * sharper, v.coupling, v.lows,
             std::pow(10.0, v.gainDb / 20.0) * std::pow(sharper, -0.3) };
}

class WahBlock : public Block {
public:
    WahBlock()
    {
        fPosition.snap(0.5f);
        fLevel.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fPosition.prepare(sampleRate, 0.015);
        fLevel.prepare(sampleRate);
        fCircuit.prepare(sampleRate);
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kWahParamPosition:
            fPosition.setTarget(value / 100.0f);
            break;
        case kWahParamType:
            fType = std::clamp(static_cast<int>(value), 0, 3);
            break;
        case kWahParamResonance:
            fResonance = value / 100.0f;
            break;
        case kWahParamLevel:
            fLevel.setTarget(dbToGain(value));
            break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        // half to double the type's own resonance
        fCircuit.setVoicing(circuitVoicing(kWahVoicings[fType], std::exp2(2.0 * (fResonance - 0.5))));
        if (fSnap)
        {
            fSnap = false;
            fPosition.snap(fPosition.target());
            fLevel.snap(fLevel.target());
            fCircuit.snap();
        }
        for (uint32_t i = 0; i < frames; ++i)
        {
            fCircuit.move(fPosition.next());
            const float level = fLevel.next();
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                io[ch][i] = fCircuit.process(ch, io[ch][i]) * level;
        }
    }

    void reset() override
    {
        fCircuit.reset();
        fSnap = true;
    }

private:
    int fType = 0;
    float fResonance = 0.5f;
    WahCircuit fCircuit;
    Smoother fPosition, fLevel;
    bool fSnap = true;
};

constexpr const char* kDirectionNames[] = { "Up", "Down" };
constexpr const char* kFilterNames[] = { "Wah", "Low-pass", "Band-pass", "High-pass" };
constexpr const char* kAutoWahTypeNames[] = { "Custom", "Classic", "Vox", "Wide", "Bass" };
constexpr const char* kAutoWahSourceNames[] = { "Envelope", "LFO", "Pedal" };

constexpr double kAutoWahAttackMs = 5.0;
constexpr float kAutoWahDefaultQ = 5.0f; // the Resonance knob's default: a type's own resonance

// The lamp: at 20 dB of Sensitivity it's off under -36 dBFS and full on at -20, where a guitar straight into an
// interface peaks. (Without the dark part a ringing note never lets the filter close.)
constexpr float kLampDrive = 1.2f, kLampOff = 0.2f;

// An envelope filter, after the first ones (a Mu-Tron III and its kind): the playing's level lights a lamp, dark until
// there's enough of it, and the light turns down a resistor, so the filter's frequency, not its octave, goes with the
// level. Filter Wah is a wah pedal's circuit in place of the state variable filter.
class AutoWahBlock : public Block {
public:
    AutoWahBlock()
    {
        fMix.snap(1.0f);
    }

    bool configure(const nlohmann::json& config) override
    {
        fGate.configure(config);
        return true;
    }

    uint32_t latency() const override { return fGate.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fGate.setRig(input, numChannels); }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fGate.prepare(sampleRate);
        fMix.prepare(sampleRate);
        fLfo.prepare(sampleRate);
        updateRate();
        updateEnvelope();
        // the filter position glides a little, so a fast envelope doesn't make the sweep buzz
        fPosition.prepare(sampleRate, 0.004);
        fPedalGlide.prepare(sampleRate, 0.015);
        for (Smoother* s : { &fLowOct, &fHighOct, &fSharp, &fWah, &fOut[0], &fOut[1], &fOut[2] })
            s->prepare(sampleRate, 0.01);
        fCircuit.prepare(sampleRate);
        for (Oversampler2x& dry : fDry)
            dry.prepare();
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kAutoWahParamSensitivity:
            fSensitivity = dbToGain(value);
            break;
        case kAutoWahParamDecay:
            fDecayMs = value;
            updateEnvelope();
            break;
        case kAutoWahParamLow:
            fLow = value;
            break;
        case kAutoWahParamHigh:
            fHigh = value;
            break;
        case kAutoWahParamResonance:
            fQ = value;
            break;
        case kAutoWahParamDirection:
            fDown = value >= 0.5f;
            break;
        case kAutoWahParamFilter:
            fFilterType = static_cast<AutoWahFilter>(std::clamp(static_cast<int>(value), 0, 3));
            break;
        case kAutoWahParamMix:
            fMix.setTarget(value / 100.0f);
            break;
        case kAutoWahParamType:
            fType = static_cast<AutoWahType>(std::clamp(static_cast<int>(value), 0, 4));
            break;
        case kAutoWahParamSource:
            fSource = static_cast<AutoWahSource>(std::clamp(static_cast<int>(value), 0, 2));
            break;
        case kAutoWahParamPosition:
            fPedalGlide.setTarget(std::clamp(value / 100.0f, 0.0f, 1.0f));
            break;
        case kAutoWahParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kAutoWahParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kAutoWahParamThreshold:
            fGate.setThreshold(value);
            break;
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
        // synced: lock the LFO to the song, so the sweep's bottom lands on the beat
        if (fSync)
        {
            const ParamSpec& spec = kAutoWahBlockDescriptor.params[kAutoWahParamRate];
            fLfo.syncTo(songPhase(beats, rateNoteBeats(rateNoteIndex(spec.toNormalized(fRateHz)))));
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        // a wah type sets the range, and Resonance scales its own resonance
        const double sharper = fQ / kAutoWahDefaultQ;
        WahVoicing v = kWahVoicings[0];
        if (fType != AutoWahType::Custom)
            v = kWahVoicings[static_cast<int>(fType) - 1];
        else
            v.low = fLow, v.high = fHigh;
        const double q = fType == AutoWahType::Custom ? fQ : v.resonance * fQ;
        fLowOct.setTarget(static_cast<float>(std::log2(v.low)));
        fHighOct.setTarget(static_cast<float>(std::log2(v.high)));
        fSharp.setTarget(static_cast<float>(std::log2(q)));
        fCircuit.setVoicing(circuitVoicing(v, sharper));
        fWah.setTarget(fFilterType == AutoWahFilter::Wah ? 1.0f : 0.0f);
        const float root = static_cast<float>(std::sqrt(q / kAutoWahDefaultQ));
        fOut[0].setTarget(fFilterType == AutoWahFilter::LowPass ? kLowGain : 0.0f);
        fOut[1].setTarget(fFilterType == AutoWahFilter::BandPass ? kBandGain / root : 0.0f);
        fOut[2].setTarget(fFilterType == AutoWahFilter::HighPass ? kHighGain / root : 0.0f);
        if (fSnap)
        {
            fSnap = false;
            for (Smoother* s : { &fMix, &fPedalGlide, &fLowOct, &fHighOct, &fSharp, &fWah, &fOut[0], &fOut[1], &fOut[2] })
                s->snap(s->target());
            fCircuit.snap();
            fPosition.snap(fSource == AutoWahSource::Pedal ? fPedalGlide.target() : fDown ? 1.0f : 0.0f);
        }
        const double ratio = v.high / v.low;
        const bool level = std::fabs(ratio - 1.0) < 1e-3; // (Low as High: nowhere to go)
        const double perOctave = level ? 0.0 : 1.0 / std::log(ratio);

        for (uint32_t i = 0; i < frames; ++i)
        {
            const float gate = fGate.process(io, numChannels, i);
            float in = std::fabs(io[0][i]);
            if (numChannels > 1)
                in = std::max(in, std::fabs(io[1][i]));
            // the envelope keeps following whatever the source, so switching to it doesn't start from silence
            const float lamp = shaper::medium(std::max(0.0f, fPeak.process(in) * fSensitivity * kLampDrive - kLampOff));
            fEnvelope += (lamp - fEnvelope) * (lamp > fEnvelope ? fAttack : fRelease);
            const double lfoPhase = fLfo.advance();
            const float pedal = fPedalGlide.next();
            float target;
            switch (fSource)
            {
            case AutoWahSource::Lfo:
                // a raised cosine from Low to High and back
                target = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * lfoPhase));
                break;
            case AutoWahSource::Pedal:
                target = pedal;
                break;
            default:
                // so many Hz above Low, as a position in octaves
                target = level ? fEnvelope : static_cast<float>(std::log(1.0 + (ratio - 1.0) * fEnvelope) * perOctave);
                break;
            }
            // (Down before the glide, or switching it would throw the filter across in one sample)
            fPosition.setTarget(fDown && fSource != AutoWahSource::Pedal ? 1.0f - target : target);
            const float position = fPosition.next();
            // (under the Threshold the treadle rests, unless it's your foot's)
            const float rest = fSource == AutoWahSource::Pedal ? position : fDown ? 1.0f : 0.0f;
            fShown = rest + (position - rest) * gate;
            const float mix = fMix.next(), wah = fWah.next();
            const float out[3] = { fOut[0].next(), fOut[1].next(), fOut[2].next() };
            const float low = fLowOct.next(), high = fHighOct.next(), sharp = fSharp.next();
            const bool circuit = wah > 1e-5f, svf = std::max({ out[0], out[1], out[2] }) > 1e-5f;
            if (circuit)
                fCircuit.move(position);
            if (svf)
            {
                const double freq = std::exp2(low + (high - low) * position), qNow = std::exp2(sharp);
                for (uint32_t ch = 0; ch < numChannels; ++ch)
                    fFilter[ch].set(fSampleRate, freq, qNow);
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float dry = io[ch][i];
                float x = dry, wet = 0.0f;
                if (svf)
                {
                    const Svf::Out f = fFilter[ch].process(x);
                    wet = f.low * out[0] + f.band * out[1] + f.high * out[2];
                }
                if (circuit)
                {
                    wet += fCircuit.process(ch, x) * wah;
                    // the circuit runs oversampled, which turns the highs a little: the dry sound beside it turns with
                    // them, or the two would cancel up there
                    if (mix < 0.9999f)
                        x += (fDry[ch].process(x, [](float y) { return y; }) - x) * wah;
                }
                io[ch][i] = dry + (x + (wet - x) * mix - dry) * gate;
            }
        }
    }

    void reset() override
    {
        fFilter[0].reset();
        fFilter[1].reset();
        fDry[0].reset();
        fDry[1].reset();
        fCircuit.reset();
        fGate.reset();
        fPeak.reset();
        fEnvelope = 0.0f;
        fLfo.reset();
        fSnap = true;
    }

    // Where the treadle is (0 heel .. 1 toe), whatever moves it: the UI rocks the pedal's treadle with it
    float meter() const override { return fShown; }

private:
    // each as loud as bypass, about, at the default Resonance
    static constexpr float kLowGain = 0.8f, kBandGain = 1.2f, kHighGain = 1.1f;

    void updateEnvelope()
    {
        // (the peak is held for a low note's period, so the filter doesn't flutter with the wave)
        fPeak.setWindow(fSampleRate, std::clamp(0.2 * fDecayMs, 6.0, 18.0));
        fAttack = 1.0f - EnvelopeFollower::coef(fSampleRate, kAutoWahAttackMs);
        // (the treadle is half way back after about Decay)
        fRelease = 1.0f - EnvelopeFollower::coef(fSampleRate, 0.6 * fDecayMs);
    }

    void updateRate()
    {
        const ParamSpec& spec = kAutoWahBlockDescriptor.params[kAutoWahParamRate];
        fLfo.setRate(fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : fRateHz);
    }

    double fSampleRate = 48000.0;
    float fSensitivity = 10.0f;
    float fDecayMs = 150.0f;
    float fLow = 300.0f;
    float fHigh = 2500.0f;
    float fQ = 5.0f;
    bool fDown = false;
    AutoWahFilter fFilterType = AutoWahFilter::Wah;
    AutoWahType fType = AutoWahType::Custom;
    AutoWahSource fSource = AutoWahSource::Envelope;
    float fRateHz = 1.0f;
    bool fSync = false;
    double fBpm = 120.0;
    ThresholdGate fGate;
    Svf fFilter[2];
    WahCircuit fCircuit;
    Oversampler2x fDry[2];
    PeakHold fPeak;
    float fEnvelope = 0.0f, fAttack = 1.0f, fRelease = 1.0f;
    Lfo fLfo;
    Smoother fPosition, fPedalGlide, fMix;
    Smoother fLowOct, fHighOct, fSharp; // log2 of Hz and Q
    Smoother fWah, fOut[3];             // how much of the wah circuit, and of the filter's low, band and high outputs
    float fShown = 0.0f;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kWahBlockDescriptor = {
    "wah",
    "Wah",
    Category::Wah,
    kWahParamCount,
    {
        ParamSpec { "Position", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kWahTypeNames },
        ParamSpec { "Resonance", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new WahBlock()); },
};

const BlockDescriptor kAutoWahBlockDescriptor = {
    "autowah",
    "Auto Wah",
    Category::Wah,
    kAutoWahParamCount,
    {
        ParamSpec { "Sensitivity", "dB", 0.0f, 40.0f, 20.0f, ParamScale::Linear },
        ParamSpec { "Decay", "ms", 20.0f, 1000.0f, 150.0f, ParamScale::Log },
        ParamSpec { "Low", "Hz", 100.0f, 1500.0f, 300.0f, ParamScale::Log },
        ParamSpec { "High", "Hz", 500.0f, 5000.0f, 2500.0f, ParamScale::Log },
        ParamSpec { "Resonance", "", 0.7f, 15.0f, 5.0f, ParamScale::Log },
        ParamSpec { "Direction", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kDirectionNames },
        ParamSpec { "Filter", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kFilterNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Type", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kAutoWahTypeNames },
        ParamSpec { "Source", "", 0.0f, 2.0f, 0.0f, ParamScale::Choice, kAutoWahSourceNames },
        ParamSpec { "Position", "%", 0.0f, 100.0f, 50.0f, ParamScale::Linear },
        ParamSpec { "Rate", "Hz", 0.05f, 10.0f, 1.0f, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        kThresholdSpec,
    },
    [] { return std::unique_ptr<Block>(new AutoWahBlock()); },
    kAutoWahParamSync,
    kAutoWahParamRate,
    true, // syncedIsRate
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true, // lookahead
};

} // namespace lunarrig
