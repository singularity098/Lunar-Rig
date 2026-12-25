// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/AcousticBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/GuitarBodies.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr uint32_t kUpdateInterval = 32; // samples between filter redesigns while a control moves

constexpr const char* kBodyNames[] = { "Dreadnought", "Jumbo", "Parlor", "Classical" };
constexpr const char* kPickupNames[] = { "Single Coil", "Humbucker", "Neutral" };

// A body's resonances, as state-variable band-passes (exact in single precision down to the lowest at any rate), eight
// at a time. One set per channel.
class BodyBank {
public:
    void prepare(double sampleRate, const GuitarBody& body)
    {
        for (int m = 0; m < kBodyModes; ++m)
        {
            const BodyMode& mode = body.modes[m];
            const double g = std::tan(M_PI * std::min<double>(mode.hz, 0.45 * sampleRate) / sampleRate);
            const double k = 1.0 / mode.q, a1 = 1.0 / (1.0 + g * (g + k));
            Eight& e = fModes[m / kLanes];
            const int l = m % kLanes;
            e.a1[l] = static_cast<float>(a1);
            e.a2[l] = static_cast<float>(g * a1);
            e.a3[l] = static_cast<float>(g * g * a1);
            // (the band-pass is 1 at its middle)
            fGain[m] = e.mid[l] = static_cast<float>(mode.gain * k);
            e.side[l] = static_cast<float>(mode.side * k);
        }
        fLow = body.low;
    }

    // The low resonances louder or softer than the body's own
    void setLow(float gain)
    {
        for (int m = 0; m < fLow; ++m)
            fModes[m / kLanes].mid[m % kLanes] = fGain[m] * gain;
    }

    void process(float x, float& mid, float& side)
    {
        float sumMid[kLanes] = {}, sumSide[kLanes] = {};
        for (Eight& e : fModes)
        {
            for (int l = 0; l < kLanes; ++l)
            {
                const float v3 = x - e.s2[l];
                const float v1 = e.a1[l] * e.s1[l] + e.a2[l] * v3;
                const float v2 = e.s2[l] + e.a2[l] * e.s1[l] + e.a3[l] * v3;
                e.s1[l] = 2.0f * v1 - e.s1[l];
                e.s2[l] = 2.0f * v2 - e.s2[l];
                sumMid[l] += e.mid[l] * v1;
                sumSide[l] += e.side[l] * v1;
            }
        }
        mid = side = 0.0f;
        for (int l = 0; l < kLanes; ++l)
        {
            mid += sumMid[l];
            side += sumSide[l];
        }
    }

    void reset()
    {
        for (Eight& e : fModes)
            for (int l = 0; l < kLanes; ++l)
                e.s1[l] = e.s2[l] = 0.0f;
    }

private:
    static constexpr int kLanes = 8;
    static_assert(kBodyModes % kLanes == 0);

    struct alignas(32) Eight {
        float a1[kLanes] = {}, a2[kLanes] = {}, a3[kLanes] = {}, mid[kLanes] = {}, side[kLanes] = {};
        float s1[kLanes] = {}, s2[kLanes] = {};
    };
    Eight fModes[kBodyModes / kLanes];
    float fGain[kBodyModes] = {};
    int fLow = 0;
};

// What stands between the strings and the output of a pickup: its resonance, a low-pass (log2 Hz, log2 Q). It's divided
// out down to a much higher one's. A humbucker's is the owner's two on average (kPickupPairs, PickupSwapBlock.hpp); a
// single coil's is an ordinary one's with a cable on it, brighter to begin with, so most of what goes is its peak.
struct PickupTone {
    float hz, q, toHz, toQ;
};
constexpr PickupTone kPickupTones[3] = {
    { 5500.0f, 1.6f, 6500.0f, 0.65f }, // Single Coil
    { 3500.0f, 0.6f, 6300.0f, 0.7f }, // Humbucker
    { 7000.0f, 0.7f, 7000.0f, 0.7f }, // Neutral: nothing
};

// Each body's level, so the pedal is as loud as the guitar without it (a humbucker's DI, by loudness)
constexpr float kBodyLevelDb[4] = { -0.5f, 0.5f, -1.2f, 0.0f };
constexpr double kReflectionsMs[3] = { 1.3, 2.9, 4.7 };
constexpr float kLowBoostDb = 12.0f; // the low resonances per 100% of Resonance over 100%

class AcousticBlock : public Block {
public:
    AcousticBlock()
    {
        for (int p = 0; p < kAcousticParamCount; ++p)
            setParam(p, kAcousticBlockDescriptor.params[p].def);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother* s : controls())
            s->prepare(sampleRate / kUpdateInterval, 0.03);
        for (Smoother* s : { &fWidth, &fMix, &fLevel })
            s->prepare(sampleRate);
        fFadeStep = static_cast<float>(1.0 / (0.02 * sampleRate));
        fLine.prepare(static_cast<size_t>(kReflectionsMs[2] / 1000.0 * sampleRate) + 8);
        for (int k = 0; k < 3; ++k)
            fReflections[k] = std::max<size_t>(1, static_cast<size_t>(kReflectionsMs[k] / 1000.0 * sampleRate));
        reset();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kAcousticParamBody: fBody = std::clamp(static_cast<int>(value), 0, 3); break;
        case kAcousticParamPickup:
        {
            const PickupTone& tone = kPickupTones[std::clamp(static_cast<int>(value), 0, 2)];
            fHz.setTarget(std::log2(tone.hz));
            fQ.setTarget(std::log2(tone.q));
            fToHz.setTarget(std::log2(tone.toHz));
            fToQ.setTarget(std::log2(tone.toQ));
            break;
        }
        case kAcousticParamResonance: fResonance.setTarget(value / 100.0f); break;
        case kAcousticParamTop:       fTop.setTarget(value); break;
        case kAcousticParamBass:      fBass.setTarget(value); break;
        case kAcousticParamWidth:     fWidth.setTarget(value / 100.0f); break;
        case kAcousticParamMix:       fMix.setTarget(value / 100.0f); break;
        case kAcousticParamLevel:     fLevel.setTarget(dbToGain(value)); break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother* s : controls())
                s->snap(s->target());
            for (Smoother* s : { &fWidth, &fMix, &fLevel })
                s->snap(s->target());
            fSounding = fBody;
            loadBody(fNow);
            updateFilters();
        }
        // another body: its resonances start from rest as the old ones fade
        if (fBody != fSounding && fFade >= 1.0f)
        {
            fSounding = fBody;
            fNow ^= 1;
            loadBody(fNow);
            updateResonance();
            fFade = 0.0f;
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fCounter >= kUpdateInterval)
            {
                fCounter = 0;
                bool moving = false;
                for (Smoother* s : controls())
                    moving |= s->advance();
                if (moving)
                    updateFilters();
            }
            const float width = fWidth.next(), mix = fMix.next(), level = fLevel.next();
            const bool fading = fFade < 1.0f;
            if (fading)
                fFade = std::min(1.0f, fFade + fFadeStep);

            float mid[2] = {}, side[2] = {}, treble = 0.0f;
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float x = fTone.process(ch, io[ch][i]);
                const float direct = fDirect.process(ch, x);
                body(fNow, ch, x, direct, mid[ch], side[ch]);
                if (fading)
                {
                    float oldMid, oldSide;
                    body(fNow ^ 1, ch, x, direct, oldMid, oldSide);
                    mid[ch] = oldMid + (mid[ch] - oldMid) * fFade;
                    side[ch] = oldSide + (side[ch] - oldSide) * fFade;
                }
                // what there is without a body: the strings alone, as bright as the body would leave them
                mid[ch] = mid[ch] * fBodyGain + fString.process(ch, x) * fStringGain;
                side[ch] *= fBodyGain;
                treble += direct;
            }
            if (numChannels > 1)
            {
                // the treble's difference between the two sides: the room's first reflections of it
                float direct = fDirectGain[fNow] * fBodyTrim[fNow];
                if (fading)
                {
                    const float old = fDirectGain[fNow ^ 1] * fBodyTrim[fNow ^ 1];
                    direct = old + (direct - old) * fFade;
                }
                fLine.write(0.5f * treble * direct * fBodyGain);
                const float around = 0.35f * fLine.read(fReflections[0]) - 0.25f * fLine.read(fReflections[1])
                                     + 0.18f * fLine.read(fReflections[2]);
                mid[0] += (side[0] + around) * width;
                mid[1] -= (side[1] + around) * width;
            }
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                const float y = fBassShelf.process(ch, fTopShelf.process(ch, mid[ch]));
                io[ch][i] = (io[ch][i] + (y - io[ch][i]) * mix) * level;
            }
        }
    }

    void reset() override
    {
        for (Filter* f : { &fTone, &fDirect, &fString, &fTopShelf, &fBassShelf })
            f->heard[0] = f->heard[1] = {};
        for (auto& banks : fBanks)
            for (BodyBank& bank : banks)
                bank.reset();
        fLine.reset();
        fFade = 1.0f;
        fSnap = true;
    }

private:
    // One response, both channels
    struct Filter {
        Biquad filter;
        Biquad::History heard[2];
        float process(uint32_t ch, float x) { return filter.process(x, heard[ch]); }
    };

    std::array<Smoother*, 7> controls() { return { &fHz, &fQ, &fToHz, &fToQ, &fResonance, &fTop, &fBass }; }

    void body(int which, uint32_t ch, float x, float direct, float& mid, float& side)
    {
        fBanks[which][ch].process(x, mid, side);
        mid = (mid + direct * fDirectGain[which]) * fBodyTrim[which];
        side *= fBodyTrim[which];
    }

    void loadBody(int which)
    {
        const GuitarBody& body = kGuitarBodies[fSounding];
        for (BodyBank& bank : fBanks[which])
        {
            bank.prepare(fSampleRate, body);
            bank.reset();
        }
        fDirectGain[which] = body.direct;
        fBodyTrim[which] = dbToGain(kBodyLevelDb[fSounding]);
    }

    void updateResonance()
    {
        const float r = fResonance.value();
        fBodyGain = std::min(1.0f, r);
        fStringGain = 1.0f - fBodyGain;
        const float low = dbToGain(std::max(0.0f, r - 1.0f) * kLowBoostDb);
        for (auto& banks : fBanks)
            for (BodyBank& bank : banks)
                bank.setLow(low);
    }

    void updateFilters()
    {
        // the pickup's resonance divided out: (s²/w² + s/(w Q) + 1) over the same for the one it goes to (as in the
        // Single Coil, the other way round)
        const double c = 2.0 * fSampleRate, limit = 0.42 * fSampleRate;
        auto warp = [&](const Smoother& hz) {
            return c * std::tan(M_PI * std::min(std::exp2(static_cast<double>(hz.value())), limit) / fSampleRate);
        };
        const double w = warp(fHz), to = warp(fToHz);
        const double q = std::exp2(static_cast<double>(fQ.value())), toQ = std::exp2(static_cast<double>(fToQ.value()));
        fTone.filter.setAnalog(c, 1.0 / (w * w), 1.0 / (w * q), 1.0, 1.0 / (to * to), 1.0 / (to * toQ), 1.0);
        fDirect.filter.setHighPass(fSampleRate, std::min<double>(kBodyDirectHz, limit));
        fString.filter.setHighShelf(fSampleRate, std::min(2500.0, limit), 8.0);
        fTopShelf.filter.setHighShelf(fSampleRate, std::min(6000.0, limit), fTop.value());
        fBassShelf.filter.setLowShelf(fSampleRate, 150.0, fBass.value());
        updateResonance();
    }

    double fSampleRate = 48000.0;
    int fBody = 0, fSounding = 0;
    Smoother fHz, fQ, fToHz, fToQ, fResonance, fTop, fBass, fWidth, fMix, fLevel;
    Filter fTone, fDirect, fString, fTopShelf, fBassShelf;
    BodyBank fBanks[2][2]; // the body sounding and the one before it, while they change over; per channel
    float fDirectGain[2] = {}, fBodyTrim[2] = { 1.0f, 1.0f };
    int fNow = 0;
    float fFade = 1.0f, fFadeStep = 0.001f;
    float fBodyGain = 1.0f, fStringGain = 0.0f;
    DelayLine fLine;
    size_t fReflections[3] = { 60, 140, 220 };
    uint32_t fCounter = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kAcousticBlockDescriptor = {
    "acoustic",
    "Acoustic Sim",
    Category::Eq,
    kAcousticParamCount,
    {
        ParamSpec { "Body", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kBodyNames },
        ParamSpec { "Pickup", "", 0.0f, 2.0f, 1.0f, ParamScale::Choice, kPickupNames },
        ParamSpec { "Resonance", "%", 0.0f, 150.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Top", "dB", -6.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Bass", "dB", -12.0f, 6.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Width", "%", 0.0f, 100.0f, 40.0f, ParamScale::Linear },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -24.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new AcousticBlock()); },
};

} // namespace lunarrig
