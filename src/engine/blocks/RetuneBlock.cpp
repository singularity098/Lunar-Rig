// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/RetuneBlock.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/RetuneShifter.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lunarrig {

namespace {

// Timbre (after Hypertune's; the Capo block had it until 2026-12-20): at each pick attack the dry signal's highs are
// mixed in for a few milliseconds, too short to hear as out of tune, and the shifted voice dips a little under them
constexpr double kTimbreHz = 1000.0;   // the dry highs mixed in at an attack, and what the detector listens to
constexpr float kTimbreDuck = 0.3f;    // how far the shifted voice dips under a full attack at 100%
constexpr float kTimbreFloor = 1e-4f;  // -80 dBFS: quieter than this is no attack
const char* const kModes[] = { "Poly", "Classic" };

constexpr uint32_t kChunk = 32;        // the dry highs are lined up with the shifted voice once a chunk

class RetuneBlock : public Block {
public:
    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fShifter.prepare(sampleRate);
        fTimbre.prepare(sampleRate);
        fTimbre.snap(fTimbre.target());
        for (Biquad& hp : fHighs)
            hp.setHighPass(sampleRate, kTimbreHz);
        fDetectHp.setHighPass(sampleRate, kTimbreHz);
        fFast.prepare(sampleRate, 0.3, 8.0);    // follows the attack
        fSlow.prepare(sampleRate, 15.0, 120.0); // the level it rises from
        // the dry highs and the attack, kept as long as the shifter's longest delay (about 100 ms)
        size_t size = 1;
        while (size < static_cast<size_t>(0.25 * sampleRate))
            size <<= 1;
        for (std::vector<float>& ring : fRing)
            ring.assign(size, 0.0f);
        fAttackRing.assign(size, 0.0f);
        fMask = size - 1;
        fWrite = 0;
        updateRatio();
    }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kRetuneParamShift: fShift = std::round(value); updateRatio(); break;
        case kRetuneParamFine: fFine = value; updateRatio(); break;
        case kRetuneParamTimbre: fTimbre.setTarget(std::clamp(value / 100.0f, 0.0f, 1.0f)); break;
        case kRetuneParamMode: fShifter.setPoly(std::lround(value) == kRetunePoly); break;
        default: break;
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        // (unshifted there's no attack to give back: Timbre would only add highs)
        const bool timbre = (fTimbre.target() > 0.0f || fTimbre.value() > 1e-4f)
                            && (fShifter.ratio() != 1.0 || fShifter.shifting());
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            // the dry highs and how much of an attack each sample is, before the shift
            if (timbre)
            {
                for (uint32_t i = 0; i < n; ++i)
                {
                    const size_t w = (fWrite + i) & fMask;
                    float mono = 0.0f;
                    for (uint32_t ch = 0; ch < numChannels; ++ch)
                    {
                        const float x = io[ch][start + i];
                        fRing[ch][w] = fHighs[ch].process(x);
                        mono += x;
                    }
                    fAttackRing[w] = attackAmount(mono / static_cast<float>(numChannels));
                }
            }
            float* chunk[2] = { io[0] + start, numChannels > 1 ? io[1] + start : nullptr };
            fShifter.process(chunk, numChannels, n);
            if (timbre)
            {
                // mixed in as late as the shifted voice is (the tap's delay), so the attack lands with its note
                const auto delay = static_cast<size_t>(std::max(0.0, std::round(fShifter.delay())));
                for (uint32_t i = 0; i < n; ++i)
                {
                    const size_t r = (fWrite + i - std::min(delay, fMask)) & fMask;
                    const float attack = fTimbre.next() * fAttackRing[r];
                    for (uint32_t ch = 0; ch < numChannels; ++ch)
                        chunk[ch][i] = chunk[ch][i] * (1.0f - kTimbreDuck * attack) + fRing[ch][r] * attack;
                }
            }
            fWrite = (fWrite + n) & fMask;
        }
    }

    void reset() override
    {
        fShifter.reset();
        for (Biquad& hp : fHighs)
            hp.reset();
        fDetectHp.reset();
        fFast.reset();
        fSlow.reset();
        for (std::vector<float>& ring : fRing)
            std::fill(ring.begin(), ring.end(), 0.0f);
        std::fill(fAttackRing.begin(), fAttackRing.end(), 0.0f);
    }

private:
    void updateRatio() { fShifter.setRatio(std::exp2((fShift + fFine / 100.0) / 12.0)); }

    // 0..1: how much of an attack this sample is, from how far the highs' fast envelope stands over their slow one
    // (full at 3x, about 10 dB)
    float attackAmount(float mono)
    {
        const float h = fDetectHp.process(mono);
        const float fast = fFast.process(h);
        const float slow = fSlow.process(h);
        if (fast < kTimbreFloor)
            return 0.0f;
        const float rise = fast / (slow + 1e-9f);
        return std::clamp((rise - 1.2f) / 1.8f, 0.0f, 1.0f);
    }

    RetuneShifter fShifter;
    double fShift = 0.0, fFine = 0.0;
    Smoother fTimbre;
    Biquad fHighs[2];
    Biquad fDetectHp;
    EnvelopeFollower fFast, fSlow;
    std::vector<float> fRing[2];
    std::vector<float> fAttackRing;
    size_t fMask = 0, fWrite = 0;
};

} // namespace

const BlockDescriptor kRetuneBlockDescriptor = {
    "retune",
    "Retune",
    Category::Pitch,
    kRetuneParamCount,
    {
        ParamSpec { "Shift", "st", -12.0f, 12.0f, 0.0f, ParamScale::Stepped }, // whole semitones
        ParamSpec { "Fine", "ct", -50.0f, 50.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Timbre", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Mode", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kModes },
    },
    [] { return std::unique_ptr<Block>(new RetuneBlock()); },
};

} // namespace lunarrig
