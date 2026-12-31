// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// Behaviour tests for the pedal blocks: dynamics, EQ, modulation and wah

#include <doctest/doctest.h>

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"
#include "engine/BlockRegistry.hpp"
#include "engine/TempoSync.hpp"
#include "engine/blocks/AmbientBlocks.hpp"
#include "engine/blocks/BitcrusherBlock.hpp"
#include "engine/blocks/ChorusBlock.hpp"
#include "engine/blocks/DelayBlock.hpp"
#include "engine/blocks/DoublerBlock.hpp"
#include "engine/blocks/EchoBlocks.hpp"
#include "engine/blocks/EqBlocks.hpp"
#include "engine/blocks/FilterBlock.hpp"
#include "engine/blocks/FlangerBlock.hpp"
#include "engine/blocks/FeedbackBlock.hpp"
#include "engine/blocks/GateBlock.hpp"
#include "engine/blocks/LaserWhammyBlock.hpp"
#include "engine/TapTempo.hpp"
#include "engine/blocks/LooperBlock.hpp"
#include "engine/blocks/ModSweeperBlock.hpp"
#include "engine/blocks/OctaveBlock.hpp"
#include "engine/blocks/PhaserBlock.hpp"
#include "engine/blocks/PickupSwapBlock.hpp"
#include "engine/blocks/PitchBlocks.hpp"
#include "engine/blocks/ReverbBlock.hpp"
#include "engine/blocks/RingModBlock.hpp"
#include "engine/blocks/RotaryBlock.hpp"
#include "engine/blocks/SpringReverbBlock.hpp"
#include "engine/blocks/SynthBlock.hpp"
#include "engine/blocks/TremoloBlock.hpp"
#include "engine/blocks/VolumeBlocks.hpp"
#include "engine/blocks/WahBlocks.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/ChordShifter.hpp"
#include "engine/dsp/PitchShifter.hpp"
#include "engine/dsp/PitchTracker.hpp"
#include "engine/dsp/ResonantFilter.hpp"
#include "state/ChainMigration.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <random>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;

std::vector<std::vector<float>> sine(double hz, float amplitude, size_t length, int channels = 1)
{
    std::vector<std::vector<float>> x(channels, std::vector<float>(length));
    for (auto& ch : x)
        for (size_t i = 0; i < length; ++i)
            ch[i] = amplitude * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
    return x;
}

// Steady-state gain in dB of a block for a sine
double sineGainDb(Block& block, double hz, float amplitude = 0.1f, int channels = 1, int channel = 0)
{
    auto x = sine(hz, amplitude, 48000, channels);
    testing::runBlock(block, x);
    const double out = testing::rms(x[channel], 24000, 48000);
    return 20.0 * std::log10(out / (amplitude / std::sqrt(2.0)));
}

std::unique_ptr<Block> make(const BlockDescriptor& type)
{
    return testing::createWithDefaults(type, kRate);
}

// RMS level over windows of `window` samples
std::vector<double> envelope(const std::vector<float>& x, size_t window)
{
    std::vector<double> result;
    for (size_t t = 0; t + window <= x.size(); t += window)
        result.push_back(testing::rms(x, t, t + window));
    return result;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Noise gate

TEST_CASE("gate passes signals over the threshold and cuts those under it")
{
    auto block = make(kGateBlockDescriptor);
    block->setParam(kGateParamThreshold, -40.0f);
    block->setParam(kGateParamReduction, 60.0f);
    CHECK(sineGainDb(*block, 200.0, 0.1f) == doctest::Approx(0.0).epsilon(0.01)); // -20 dB peak: open
    CHECK(block->meter() < 0.1f);
    CHECK(sineGainDb(*block, 200.0, 0.001f) < -55.0); // -60 dB peak: closed
    CHECK(block->meter() == doctest::Approx(60.0f).epsilon(0.01));
}

TEST_CASE("gate holds, then releases after the signal drops")
{
    auto block = make(kGateBlockDescriptor);
    block->setParam(kGateParamThreshold, -40.0f);
    block->setParam(kGateParamHold, 100.0f);
    block->setParam(kGateParamRelease, 10.0f);
    auto x = sine(200.0, 0.1f, 48000);
    for (size_t i = 12000; i < x[0].size(); ++i)
        x[0][i] *= 0.003f; // -50 dB below the open level: under the threshold
    testing::runBlock(*block, x);
    const double open = testing::rms(x[0], 6000, 12000);
    // the detector takes a little while to fall, then 100 ms hold: still open 60 ms after the drop
    CHECK(testing::rms(x[0], 14400, 14880) / 0.003 == doctest::Approx(open / 1.0).epsilon(0.1));
    // well after hold + release: closed
    CHECK(testing::rms(x[0], 24000, 48000) < open * 0.003 * 0.01);
}

TEST_CASE("gate lets the pick through as it opens, and shuts as soon after a loud note as after a soft one")
{
    auto block = make(kGateBlockDescriptor);
    auto x = sine(1000.0, 0.1f, 48000);
    std::fill(x[0].begin(), x[0].begin() + 24000, 0.0f);
    const auto in = x[0];
    testing::runBlock(*block, x);
    // the first 5 ms of a note, from 80 dB down
    CHECK(testing::rms(x[0], 24000, 24240) > testing::rms(in, 24000, 24240) * 0.8);

    // the tightest settings: shut within 40 ms of a chug's end, on noise 10 dB under the threshold
    block->setParam(kGateParamHold, 0.0f);
    block->setParam(kGateParamRelease, 5.0f);
    for (const float loud : { 0.03f, 0.9f })
    {
        CAPTURE(loud);
        auto y = sine(110.0, loud, 24000);
        for (size_t i = 12000; i < y[0].size(); ++i)
            y[0][i] = i % 2 ? 0.0005f : -0.0005f;
        testing::runBlock(*block, y);
        CHECK(testing::rms(y[0], 12000 + 1920, 24000) < 0.0005 * 0.01);
    }
}

TEST_CASE("expander never turns anything up")
{
    auto block = make(kGateBlockDescriptor);
    block->setParam(kGateParamType, static_cast<float>(GateType::Expander));
    block->setParam(kGateParamThreshold, -40.0f);
    block->setParam(kGateParamHysteresis, 12.0f);
    // from silence up into the hysteresis: under the threshold, over where it closes (it was 2 dB up for every one of those)
    for (const float db : { -51.0f, -46.0f, -41.0f })
    {
        CAPTURE(db);
        block->reset();
        CHECK(sineGainDb(*block, 200.0, std::pow(10.0f, db / 20.0f)) == doctest::Approx(0.0).epsilon(0.05));
    }
}

TEST_CASE("gate can listen to the rig input instead of its own")
{
    auto block = make(kGateBlockDescriptor);
    block->setParam(kGateParamThreshold, -40.0f);
    block->setParam(kGateParamKey, static_cast<float>(GateKey::Rig));
    auto x = sine(200.0, 0.5f, 24000);
    std::vector<float> rig(24000, 0.0f); // the guitar is silent; the block's input is loud (e.g. amp hiss)
    for (size_t t = 0; t < 24000; t += 120)
    {
        float* io[1] = { x[0].data() + t };
        const float* key[1] = { rig.data() + t };
        block->setRigInput(key, 1);
        block->process(io, 1, 120);
    }
    CHECK(testing::rms(x[0], 12000, 24000) < 1e-4);
}

TEST_CASE("expander attenuates in proportion to how far under the threshold the signal is")
{
    auto block = make(kGateBlockDescriptor);
    block->setParam(kGateParamType, static_cast<float>(GateType::Expander));
    block->setParam(kGateParamThreshold, -30.0f);
    block->setParam(kGateParamHysteresis, 0.0f);
    // a square keeps the peak detector steady: 10 dB under the threshold -> 20 dB of attenuation (ratio 3)
    std::vector<std::vector<float>> x(1, std::vector<float>(48000));
    for (size_t i = 0; i < x[0].size(); ++i)
        x[0][i] = (i / 48) % 2 ? 0.01f : -0.01f; // -40 dB
    testing::runBlock(*block, x);
    CHECK(block->meter() == doctest::Approx(20.0f).epsilon(0.02));
}

// ---------------------------------------------------------------------------------------------------------------------
// EQ

TEST_CASE("graphic EQ boosts and cuts its bands")
{
    auto block = make(kGraphicEqBlockDescriptor);
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(0.0).epsilon(0.01));
    block->setParam(3, 12.0f); // 800 Hz
    block->setParam(6, -12.0f); // 6.4 kHz
    CHECK(sineGainDb(*block, 800.0) == doctest::Approx(12.0).epsilon(0.03));
    CHECK(sineGainDb(*block, 6400.0) == doctest::Approx(-12.0).epsilon(0.03));
    CHECK(std::fabs(sineGainDb(*block, 100.0)) < 0.5);
    block->setParam(kGraphicEqParamLevel, -6.0f);
    CHECK(sineGainDb(*block, 100.0) == doctest::Approx(-6.0).epsilon(0.1));
}

TEST_CASE("10-band EQ covers the spectrum from 31 Hz to 16 kHz")
{
    auto block = make(kGraphicEq10BlockDescriptor);
    for (const double f : { 40.0, 300.0, 1500.0, 6000.0, 14000.0 })
        CHECK(std::fabs(sineGainDb(*block, f)) < 0.05);
    block->setParam(0, 12.0f);  // 31 Hz
    block->setParam(5, -12.0f); // 1 kHz
    block->setParam(9, 9.0f);   // 16 kHz
    CHECK(sineGainDb(*block, 31.5) == doctest::Approx(12.0).epsilon(0.05));
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(-12.0).epsilon(0.03));
    CHECK(sineGainDb(*block, 16000.0) == doctest::Approx(9.0).epsilon(0.05));
    CHECK(std::fabs(sineGainDb(*block, 250.0)) < 0.5);
    block->setParam(kGraphicEq10ParamLevel, -6.0f);
    CHECK(sineGainDb(*block, 250.0) == doctest::Approx(-6.0).epsilon(0.1));
}

TEST_CASE("15-band EQ: narrower 2/3-octave bands from 25 Hz to 16 kHz")
{
    auto block = make(kGraphicEq15BlockDescriptor);
    CHECK(kGraphicEq15BlockDescriptor.numParams == 16); // every slot parameter
    for (const double f : { 30.0, 500.0, 2000.0, 12000.0 })
        CHECK(std::fabs(sineGainDb(*block, f)) < 0.05);
    block->setParam(0, 12.0f);   // 25 Hz
    block->setParam(12, -12.0f); // 6.3 kHz
    CHECK(sineGainDb(*block, 25.0) == doctest::Approx(12.0).epsilon(0.05));
    CHECK(sineGainDb(*block, 6300.0) == doctest::Approx(-12.0).epsilon(0.03));
    // narrow: an octave from the cut band hardly moves (the 7-band's octave-wide bands would leave about -3 dB there)
    CHECK(std::fabs(sineGainDb(*block, 3150.0)) < 1.5);
    CHECK(std::fabs(sineGainDb(*block, 1000.0)) < 0.3);
    block->setParam(kGraphicEq15ParamLevel, 4.0f);
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(4.0).epsilon(0.1));
}

namespace {

// A block's response in dB at each frequency, from an impulse (the block must be linear)
std::vector<double> responseDb(Block& block, double rate, const std::vector<double>& hz)
{
    std::vector<std::vector<float>> x(1, std::vector<float>(static_cast<size_t>(rate)));
    x[0][0] = 1.0f;
    testing::runBlock(block, x);
    std::vector<double> db;
    for (const double f : hz)
    {
        std::complex<double> sum = 0.0, turn = 1.0;
        const std::complex<double> step = std::polar(1.0, -2.0 * M_PI * f / rate);
        for (const float v : x[0])
        {
            sum += static_cast<double>(v) * turn;
            turn *= step;
        }
        db.push_back(20.0 * std::log10(std::abs(sum)));
    }
    return db;
}

// An analog peak's response in dB (the audio EQ cookbook's prototype)
double analogPeakDb(double hz, double centre, double gainDb, double q)
{
    const double boost = std::pow(10.0, gainDb / 20.0), u = (hz / centre - centre / hz) * q;
    return 10.0 * std::log10((boost + u * u) / (1.0 / boost + u * u));
}

} // namespace

TEST_CASE("graphic EQs: the curve goes through the sliders, whatever the ones beside them do")
{
    struct Eq {
        const BlockDescriptor* type;
        const float* freqs;
        int bands;
        float most;
    };
    std::mt19937 rng(5);
    for (const Eq& eq : { Eq { &kGraphicEqBlockDescriptor, kGraphicEqFreqs, kGraphicEqBands, 15.0f },
                          Eq { &kGraphicEq10BlockDescriptor, kGraphicEq10Freqs, kGraphicEq10Bands, 15.0f },
                          Eq { &kGraphicEq15BlockDescriptor, kGraphicEq15Freqs, kGraphicEq15Bands, 12.0f } })
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
            for (int curve = 0; curve < 5; ++curve)
            {
                CAPTURE(eq.type->typeId);
                CAPTURE(rate);
                CAPTURE(curve);
                auto block = testing::createWithDefaults(*eq.type, rate);
                std::vector<float> sliders;
                std::vector<double> hz;
                for (int b = 0; b < eq.bands; ++b)
                {
                    float v = 0.0f;
                    switch (curve)
                    {
                    case 0: v = eq.most; break;                                 // all up (it made 24 dB)
                    case 1: v = b % 2 ? eq.most : -eq.most; break;              // a zigzag
                    case 2: v = b == 2 || b == 3 ? eq.most : 0.0f; break;       // two neighbours
                    case 3: v = b == 3 ? -eq.most : eq.most; break;             // a hole
                    case 4: v = std::uniform_real_distribution<float>(-eq.most, eq.most)(rng); break;
                    }
                    sliders.push_back(v);
                    hz.push_back(eq.freqs[b]);
                    block->setParam(b, v);
                }
                const std::vector<double> db = responseDb(*block, rate, hz);
                for (int b = 0; b < eq.bands; ++b)
                {
                    CAPTURE(hz[b]);
                    CHECK(std::fabs(db[b] - sliders[b]) < 0.35);
                }
            }
}

TEST_CASE("graphic EQs: no ripple to speak of between sliders at the same height, and bands past Nyquist left out")
{
    auto block = make(kGraphicEqBlockDescriptor);
    for (int b = 0; b < kGraphicEqBands; ++b)
        block->setParam(b, 10.0f);
    std::vector<double> hz;
    for (double f = 100.0; f < 6400.0; f *= 1.05)
        hz.push_back(f);
    for (const double db : responseDb(*block, kRate, hz))
        CHECK(std::fabs(db - 10.0) < 1.2);

    // at 22.05 kHz there's nothing at 16 kHz to turn up
    auto low = testing::createWithDefaults(kGraphicEq15BlockDescriptor, 22050.0);
    for (int b = 0; b < kGraphicEq15Bands; ++b)
        low->setParam(b, 12.0f);
    for (const double db : responseDb(*low, 22050.0, { 100.0, 1000.0, 6300.0, 10900.0 }))
    {
        CHECK(std::isfinite(db));
        CHECK(db < 13.0);
    }
}

TEST_CASE("matched filters keep the analog shape up to the top of the spectrum")
{
    for (const double rate : { 44100.0, 48000.0 })
        for (const double gain : { 15.0, -15.0, 6.0 })
        {
            CAPTURE(rate);
            CAPTURE(gain);
            auto block = testing::createWithDefaults(kParametricEqBlockDescriptor, rate);
            block->setParam(kParEqParamMidFreq, 6000.0f);
            block->setParam(kParEqParamMid, static_cast<float>(gain));
            const std::vector<double> hz = { 100.0, 1000.0, 3000.0, 6000.0, 9000.0, 12000.0, 15000.0 };
            const std::vector<double> db = responseDb(*block, rate, hz);
            for (size_t i = 0; i < hz.size(); ++i)
            {
                CAPTURE(hz[i]);
                CHECK(std::fabs(db[i] - analogPeakDb(hz[i], 6000.0, gain, 1.0)) < 0.4);
            }
        }
    // High Cut: 12 dB an octave, not a brick wall below Nyquist (it was 5 dB too low at 15 kHz)
    auto block = make(kParametricEqBlockDescriptor);
    block->setParam(kParEqParamHighCut, 8000.0f);
    const std::vector<double> hz = { 1000.0, 5000.0, 8000.0, 12000.0, 15000.0 };
    const std::vector<double> db = responseDb(*block, kRate, hz);
    for (size_t i = 0; i < hz.size(); ++i)
    {
        CAPTURE(hz[i]);
        CHECK(std::fabs(db[i] + 10.0 * std::log10(1.0 + std::pow(hz[i] / 8000.0, 4.0))) < 0.4);
    }
}

TEST_CASE("parametric EQ: the cuts switch on and off at the ends of their ranges without a click")
{
    // a low E, and nothing else: whatever is up high in the output is a click
    for (const int param : { kParEqParamLowCut, kParEqParamHighCut })
    {
        CAPTURE(param);
        auto block = make(kParametricEqBlockDescriptor);
        const float off = kParametricEqBlockDescriptor.params[param].def, on = param == kParEqParamLowCut ? 25.0f : 15000.0f;
        auto x = sine(41.2, 0.5f, 96000);
        double worst = 0.0;
        float before[2] = {};
        for (size_t t = 0; t < 96000; t += 480)
        {
            block->setParam(param, (t / 9600) % 2 ? on : off);
            float* io[1] = { x[0].data() + t };
            block->process(io, 1, 480);
            for (size_t i = t; i < t + 480; ++i)
            {
                if (t > 4800)
                    worst = std::max<double>(worst, std::fabs(x[0][i] - 2.0f * before[1] + before[0]));
                before[0] = before[1];
                before[1] = x[0][i];
            }
        }
        CHECK(worst < 3e-5); // the sine's own is 1.5e-5
    }
}

TEST_CASE("the EQs allocate nothing while every control moves")
{
    for (const BlockDescriptor* type : { &kGraphicEqBlockDescriptor, &kGraphicEq10BlockDescriptor,
                                         &kGraphicEq15BlockDescriptor, &kParametricEqBlockDescriptor })
    {
        CAPTURE(type->typeId);
        auto block = make(*type);
        std::vector<float> l(256, 0.1f), r(256, -0.1f);
        float* io[2] = { l.data(), r.data() };
        block->process(io, 2, 256);
        testing::AllocationGuard guard;
        for (int k = 0; k < 40; ++k)
        {
            for (int p = 0; p < type->numParams; ++p)
                block->setParam(p, k % 2 ? type->params[p].max : type->params[p].min);
            block->process(io, 2, 256);
        }
        CHECK(guard.count() == 0);
    }
}

TEST_CASE("parametric EQ: mid band, cuts off at the ends of their ranges, and cutting")
{
    auto block = make(kParametricEqBlockDescriptor);
    CHECK(std::fabs(sineGainDb(*block, 30.0)) < 0.05);
    CHECK(std::fabs(sineGainDb(*block, 15000.0)) < 0.05);
    block->setParam(kParEqParamMidFreq, 1000.0f);
    block->setParam(kParEqParamMid, 9.0f);
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(9.0).epsilon(0.03));
    block->setParam(kParEqParamLowCut, 300.0f);
    CHECK(sineGainDb(*block, 50.0) < -25.0);
    block->setParam(kParEqParamHighCut, 3000.0f);
    CHECK(sineGainDb(*block, 15000.0) < -25.0);
}

// ---------------------------------------------------------------------------------------------------------------------
// Single Coil

namespace {

// The analog model the block follows, in dB: a single coil's resonance over a humbucker's, the mids' level, the low shelf
double pickupSwapDb(const PickupPair& pair, double hz)
{
    auto lowpassDb = [hz](double f0, double q) {
        const double r = hz / f0;
        return -10.0 * std::log10((1.0 - r * r) * (1.0 - r * r) + (r / q) * (r / q));
    };
    const std::complex<double> s(0.0, hz / pair.lowFreq);
    const double a = std::pow(10.0, pair.lows / 40.0), damp = std::sqrt(a) / pair.lowQ;
    const double lows = 20.0 * std::log10(std::abs(a * (s * s + damp * s + a) / (a * s * s + damp * s + 1.0)));
    return lowpassDb(pair.singleFreq, pair.singleQ) - lowpassDb(pair.humFreq, pair.humQ) + pair.mids + lows;
}

} // namespace

TEST_CASE("single coil: flat at Amount 0, a single coil's response over the humbucker's at 100%")
{
    auto block = make(kPickupSwapBlockDescriptor);
    // the default Output included: the lows and mids both well down, and the peak where a guitar speaker still passes it
    // (2026-12-25: with the lows kept and the peak at 6.7 kHz the pedal hardly did anything through an amp)
    CHECK(std::fabs(sineGainDb(*block, 70.0) + 5.7) < 1.0);
    CHECK(std::fabs(sineGainDb(*block, 700.0) + 7.0) < 1.0);
    CHECK(std::fabs(sineGainDb(*block, 4000.0) - 4.4) < 1.0);
    CHECK(std::fabs(sineGainDb(*block, 5000.0) - 8.1) < 1.0);
    block->setParam(kPickupSwapParamOutput, 0.0f);
    // the bilinear transform runs up to about 0.8 dB hot between the resonances' prewarped frequencies at 48 kHz
    for (const double hz : { 100.0, 1000.0, 3000.0, 6000.0, 9000.0 })
    {
        CAPTURE(hz);
        CHECK(std::fabs(sineGainDb(*block, hz) - pickupSwapDb(kPickupPairs[0], hz)) < 1.0);
    }
    block->setParam(kPickupSwapParamPickup, 1.0f); // Neck
    CHECK(std::fabs(sineGainDb(*block, 6000.0) - pickupSwapDb(kPickupPairs[1], 6000.0)) < 1.0);

    block->setParam(kPickupSwapParamAmount, 0.0f);
    for (const double hz : { 100.0, 1000.0, 3000.0, 6000.0, 12000.0 })
    {
        CAPTURE(hz);
        CHECK(std::fabs(sineGainDb(*block, hz)) < 0.05);
    }
}

TEST_CASE("single coil: Bite moves the peak, Glass sharpens it, Body works on the low mids")
{
    auto block = make(kPickupSwapBlockDescriptor);
    block->setParam(kPickupSwapParamOutput, 0.0f);
    const double plain250 = sineGainDb(*block, 250.0);
    const double plain4k = sineGainDb(*block, 4000.0), plain10k = sineGainDb(*block, 10000.0);
    // the treble above the peak goes with it: 12 dB an octave of its move
    block->setParam(kPickupSwapParamBite, -100.0f);
    CHECK(sineGainDb(*block, 10000.0) < plain10k - 5.0);
    block->setParam(kPickupSwapParamBite, 100.0f);
    CHECK(sineGainDb(*block, 10000.0) > plain10k + 4.0);
    block->setParam(kPickupSwapParamBite, 0.0f);

    const double peak = sineGainDb(*block, kPickupPairs[0].singleFreq);
    block->setParam(kPickupSwapParamGlass, 100.0f);
    CHECK(sineGainDb(*block, kPickupPairs[0].singleFreq) > peak + 3.0);
    block->setParam(kPickupSwapParamGlass, 0.0f);
    CHECK(sineGainDb(*block, 10000.0) == doctest::Approx(plain10k).epsilon(0.01).scale(1.0));

    block->setParam(kPickupSwapParamBody, -6.0f);
    CHECK(sineGainDb(*block, 250.0) - plain250 == doctest::Approx(-6.0).epsilon(0.03));
    CHECK(std::fabs(sineGainDb(*block, 4000.0) - plain4k) < 0.5);
}

TEST_CASE("single coil: steady at 44.1 and 96 kHz and allocates nothing")
{
    for (const double rate : { 44100.0, 96000.0 })
    {
        CAPTURE(rate);
        auto block = testing::createWithDefaults(kPickupSwapBlockDescriptor, rate);
        block->setParam(kPickupSwapParamBite, 100.0f);
        block->setParam(kPickupSwapParamGlass, 100.0f);
        std::vector<std::vector<float>> x(2, std::vector<float>(8192));
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> noise(-0.5f, 0.5f);
        for (auto& ch : x)
            for (float& v : ch)
                v = noise(rng);
        int allocations = 0;
        testing::runBlock(*block, x, 128, &allocations);
        CHECK(allocations == 0);
        for (const auto& ch : x)
            for (const float v : ch)
                CHECK_MESSAGE(std::isfinite(v), "non-finite");
        CHECK(testing::rms(x[0], 0, x[0].size()) < 4.0); // white noise (0.29 RMS) gets the whole treble lift
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Tremolo

TEST_CASE("tremolo modulates the level at its rate and depth")
{
    auto block = make(kTremoloBlockDescriptor);
    block->setParam(kTremParamRate, 4.0f);
    block->setParam(kTremParamDepth, 100.0f);
    auto x = sine(2000.0, 0.5f, 48000);
    testing::runBlock(*block, x);
    // 4 Hz: one cycle per 12000 samples; with 480-sample windows, 25 windows per cycle
    const auto env = envelope(x[0], 480);
    const double peak = *std::max_element(env.begin(), env.end());
    const double dip = *std::min_element(env.begin(), env.end());
    CHECK(peak == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.05));
    CHECK(dip < peak * 0.05);
    // the loudest windows repeat every 25 windows
    const size_t first = std::max_element(env.begin(), env.begin() + 25) - env.begin();
    const size_t second = std::max_element(env.begin() + 25, env.begin() + 50) - env.begin();
    CHECK(second - first == 25);
}

TEST_CASE("tremolo follows the host tempo when synced")
{
    auto block = make(kTremoloBlockDescriptor);
    const ParamSpec& rate = kTremoloBlockDescriptor.params[kTremParamRate];
    // pick 1/4 at 120 BPM: 2 Hz
    float n = 0.0f;
    while (std::string(rateNoteName(rateNoteIndex(n))) != "1/4")
        n += 0.01f;
    block->setParam(kTremParamRate, rate.toValue(n));
    block->setParam(kTremParamSync, 1.0f);
    block->setParam(kTremParamDepth, 100.0f);
    block->setTempo(120.0);
    auto x = sine(2000.0, 0.5f, 48000);
    testing::runBlock(*block, x);
    const auto env = envelope(x[0], 480); // 50 windows per cycle at 2 Hz
    const size_t first = std::max_element(env.begin(), env.begin() + 50) - env.begin();
    const size_t second = std::max_element(env.begin() + 50, env.begin() + 100) - env.begin();
    CHECK(second - first == 50);
}

TEST_CASE("harmonic tremolo at zero depth and pan's power are flat")
{
    auto block = make(kTremoloBlockDescriptor);
    block->setParam(kTremParamType, static_cast<float>(TremoloType::Harmonic));
    block->setParam(kTremParamDepth, 0.0f);
    CHECK(std::fabs(sineGainDb(*block, 300.0)) < 0.01);
    CHECK(std::fabs(sineGainDb(*block, 3000.0)) < 0.01);

    block->setParam(kTremParamType, static_cast<float>(TremoloType::Pan));
    block->setParam(kTremParamDepth, 100.0f);
    auto x = sine(1000.0, 0.5f, 48000, 2);
    testing::runBlock(*block, x);
    const auto left = envelope(x[0], 480), right = envelope(x[1], 480);
    for (size_t w = 0; w < left.size(); ++w)
        CHECK(left[w] * left[w] + right[w] * right[w] == doctest::Approx(2 * 0.125).epsilon(0.05));
}

// ---------------------------------------------------------------------------------------------------------------------
// Chorus, flanger, phaser, doubler

TEST_CASE("chorus at zero mix is dry, and vibrato keeps the level")
{
    auto block = make(kChorusBlockDescriptor);
    block->setParam(kChorusParamMix, 0.0f);
    auto x = sine(440.0, 0.5f, 24000);
    const auto dry = x;
    testing::runBlock(*block, x);
    for (size_t i = 0; i < x[0].size(); ++i)
        REQUIRE(x[0][i] == doctest::Approx(dry[0][i]).epsilon(1e-5));

    block->setParam(kChorusParamType, static_cast<float>(ChorusType::Vibrato));
    block->setParam(kChorusParamTone, 20000.0f);
    CHECK(std::fabs(sineGainDb(*block, 440.0)) < 0.2);
}

TEST_CASE("flanger without sweep is a comb filter at the Manual delay")
{
    auto block = make(kFlangerBlockDescriptor);
    block->setParam(kFlangerParamDepth, 0.0f);
    block->setParam(kFlangerParamManual, 1.0f);
    block->setParam(kFlangerParamFeedback, 0.0f);
    block->setParam(kFlangerParamMix, 50.0f);
    // 1 ms: notches at 500 Hz, 1500 Hz...; peaks at 1 kHz, 2 kHz... (3 dB up, what the notches take, and 0.7 more for a
    // guitar)
    CHECK(sineGainDb(*block, 500.0) < -30.0);
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(3.7).epsilon(0.02));
}

TEST_CASE("phaser without sweep notches where its stages reach 180 degrees")
{
    auto block = make(kPhaserBlockDescriptor);
    block->setParam(kPhaserParamDepth, 0.0f);
    block->setParam(kPhaserParamCenter, 1000.0f);
    block->setParam(kPhaserParamFeedback, 0.0f);
    block->setParam(kPhaserParamMix, 50.0f);
    // four first-order allpasses at 1 kHz: -180 degrees total at 1000 * tan(22.5 deg) and 1000 * tan(67.5 deg)
    CHECK(sineGainDb(*block, 1000.0 * std::tan(M_PI / 8.0)) < -30.0);
    CHECK(sineGainDb(*block, 1000.0 * std::tan(3.0 * M_PI / 8.0)) < -30.0);
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(3.7).epsilon(0.02)); // as the flanger's peaks
}

TEST_CASE("doubler pans a delayed take out to one side")
{
    auto block = make(kDoublerBlockDescriptor);
    block->setParam(kDoublerParamDrift, 0.0f);
    block->setParam(kDoublerParamTone, 20000.0f);
    std::vector<std::vector<float>> x(2, std::vector<float>(4800, 0.0f));
    x[0][0] = x[1][0] = 1.0f;
    testing::runBlock(*block, x);
    // 18 ms = 864 samples: on the right only (width 100%)
    double leftLate = 0.0, rightLate = 0.0;
    for (size_t i = 800; i < 1000; ++i)
    {
        leftLate += std::fabs(x[0][i]);
        rightLate += std::fabs(x[1][i]);
    }
    CHECK(leftLate < 1e-3);
    CHECK(rightLate > 0.5);
    CHECK(x[0][0] == doctest::Approx(1.0f)); // dry stays at full level at 50% mix
}

// ---------------------------------------------------------------------------------------------------------------------
// Modulation sweeper

namespace {

std::vector<std::vector<float>> noise(size_t length, uint32_t seed = 7)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);
    std::vector<std::vector<float>> x(1, std::vector<float>(length));
    for (float& v : x[0])
        v = dist(rng);
    return x;
}

// The lag (0..400 samples) at which `out` best matches `in` over [from, to)
int bestLag(const std::vector<float>& out, const std::vector<float>& in, size_t from, size_t to)
{
    int best = -1;
    double bestCorr = 0.0;
    for (int lag = 0; lag <= 400; ++lag)
    {
        double corr = 0.0;
        for (size_t i = from; i < to; ++i)
            corr += static_cast<double>(out[i]) * in[i - lag];
        if (corr > bestCorr)
        {
            bestCorr = corr;
            best = lag;
        }
    }
    return best;
}

// A sweeper whose effects are plain delays, so each one can be told apart by its lag: with no depth, no feedback
// and full mix the vibrato delays by 5 ms (239 samples), the flanger by 1.5 ms (72) and the chorus by 7 ms (335)
std::unique_ptr<Block> sweeperOfDelays(SweeperEffect e1, SweeperEffect e2, int e3, SweeperPattern pattern)
{
    auto block = make(kModSweeperBlockDescriptor);
    block->setParam(kSweeperParamEffect1, static_cast<float>(e1));
    block->setParam(kSweeperParamEffect2, static_cast<float>(e2));
    block->setParam(kSweeperParamEffect3, static_cast<float>(e3));
    block->setParam(kSweeperParamPattern, static_cast<float>(pattern));
    block->setParam(kSweeperParamSweepRate, 1.0f);
    block->setParam(kSweeperParamGlide, 0.0f);
    block->setParam(kSweeperParamDepth, 0.0f);
    block->setParam(kSweeperParamMix, 100.0f);
    block->setParam(kSweeperParamFeedback, 0.0f);
    return block;
}

// The lag in the middle of each one-second step
std::vector<int> stepLags(Block& block, int steps)
{
    auto x = noise(static_cast<size_t>(steps) * 48000);
    const auto dry = x;
    testing::runBlock(block, x);
    std::vector<int> lags;
    for (int s = 0; s < steps; ++s)
        lags.push_back(bestLag(x[0], dry[0], s * 48000 + 12000, s * 48000 + 36000));
    return lags;
}

} // namespace

TEST_CASE("modulation sweeper at zero mix is dry all through its sweep, and doesn't allocate")
{
    auto block = make(kModSweeperBlockDescriptor);
    block->setParam(kSweeperParamEffect3, 3.0f); // phaser
    block->setParam(kSweeperParamSweepRate, 4.0f);
    block->setParam(kSweeperParamMix, 0.0f);
    auto x = sine(440.0, 0.5f, 48000);
    const auto dry = x;
    int allocations = 0;
    testing::runBlock(*block, x, 128, &allocations);
    CHECK(allocations == 0);
    for (size_t i = 0; i < x[0].size(); ++i)
        REQUIRE(x[0][i] == doctest::Approx(dry[0][i]).epsilon(1e-4));
}

TEST_CASE("modulation sweeper steps between two effects")
{
    auto block = sweeperOfDelays(SweeperEffect::Vibrato, SweeperEffect::Flanger, 0, SweeperPattern::BackAndForth);
    CHECK(stepLags(*block, 4) == std::vector<int> { 239, 72, 239, 72 });
}

TEST_CASE("modulation sweeper patterns with three effects")
{
    const int chorus = static_cast<int>(SweeperEffect::Chorus) + 1;
    auto backAndForth =
        sweeperOfDelays(SweeperEffect::Vibrato, SweeperEffect::Flanger, chorus, SweeperPattern::BackAndForth);
    CHECK(stepLags(*backAndForth, 6) == std::vector<int> { 239, 72, 335, 72, 239, 72 });
    auto cycle = sweeperOfDelays(SweeperEffect::Vibrato, SweeperEffect::Flanger, chorus, SweeperPattern::Cycle);
    CHECK(stepLags(*cycle, 6) == std::vector<int> { 239, 72, 335, 239, 72, 335 });
}

TEST_CASE("modulation sweeper glides between effects")
{
    // at 100% glide, halfway through a step the two effects are mixed equally
    auto block = sweeperOfDelays(SweeperEffect::Vibrato, SweeperEffect::Flanger, 0, SweeperPattern::BackAndForth);
    block->setParam(kSweeperParamGlide, 100.0f);
    auto x = noise(48000);
    const auto dry = x;
    testing::runBlock(*block, x);
    double a = 0.0, b = 0.0, energy = 0.0;
    for (size_t i = 23000; i < 25000; ++i)
    {
        a += static_cast<double>(x[0][i]) * dry[0][i - 239];
        b += static_cast<double>(x[0][i]) * dry[0][i - 72];
        energy += static_cast<double>(dry[0][i]) * dry[0][i];
    }
    CHECK(a / energy == doctest::Approx(0.5).epsilon(0.1));
    CHECK(b / energy == doctest::Approx(0.5).epsilon(0.1));
}

TEST_CASE("synced modulation sweeper moves on the beat")
{
    auto block = sweeperOfDelays(SweeperEffect::Vibrato, SweeperEffect::Flanger, 0, SweeperPattern::BackAndForth);
    const ParamSpec& rate = kModSweeperBlockDescriptor.params[kSweeperParamSweepRate];
    float n = 0.0f;
    while (std::string(rateNoteName(rateNoteIndex(n))) != "1/4")
        n += 0.01f;
    block->setParam(kSweeperParamSweepRate, rate.toValue(n));
    block->setParam(kSweeperParamSync, 1.0f);
    block->setTempo(120.0);
    // the song starts 0.3 beats in: beat 1 (the flanger's step) is at 0.7 beats = 0.35 s = sample 16800
    auto x = noise(48000);
    const auto dry = x;
    const double beatsPerSample = 120.0 / 60.0 / kRate;
    for (size_t t = 0; t < x[0].size(); t += 128)
    {
        block->setSongPosition(0.3 + static_cast<double>(t) * beatsPerSample);
        float* io[1] = { x[0].data() + t };
        block->process(io, 1, 128);
    }
    CHECK(bestLag(x[0], dry[0], 12000, 16000) == 239);
    CHECK(bestLag(x[0], dry[0], 17600, 28000) == 72);
    CHECK(bestLag(x[0], dry[0], 41600, 48000) == 239); // beat 2
}

// ---------------------------------------------------------------------------------------------------------------------
// Wah

TEST_CASE("wah: toe down brings the highs up")
{
    auto block = make(kWahBlockDescriptor);
    block->setParam(kWahParamPosition, 0.0f);
    const double heel = sineGainDb(*block, 2000.0);
    block->setParam(kWahParamPosition, 100.0f);
    const double toe = sineGainDb(*block, 2000.0);
    CHECK(toe - heel > 15.0);
}

TEST_CASE("auto wah opens up with louder playing")
{
    auto block = make(kAutoWahBlockDescriptor);
    block->setParam(kAutoWahParamSensitivity, 20.0f);
    const double quiet = sineGainDb(*block, 2000.0, 0.002f);
    const double loud = sineGainDb(*block, 2000.0, 0.2f);
    CHECK(loud - quiet > 10.0);
    // Down: the other way round
    block->setParam(kAutoWahParamDirection, 1.0f);
    CHECK(sineGainDb(*block, 2000.0, 0.002f) - sineGainDb(*block, 2000.0, 0.2f) > 10.0);
}

TEST_CASE("auto wah: Pedal follows Position, whatever the playing")
{
    auto block = make(kAutoWahBlockDescriptor);
    block->setParam(kAutoWahParamSource, static_cast<float>(AutoWahSource::Pedal));
    block->setParam(kAutoWahParamPosition, 0.0f);
    const double heelQuiet = sineGainDb(*block, 2000.0, 0.002f);
    const double heelLoud = sineGainDb(*block, 2000.0, 0.2f);
    block->setParam(kAutoWahParamPosition, 100.0f);
    const double toe = sineGainDb(*block, 2000.0, 0.002f);
    CHECK(heelLoud == doctest::Approx(heelQuiet).epsilon(0.05));
    CHECK(toe - heelQuiet > 10.0);
}

TEST_CASE("auto wah and auto whammy report where their treadle is, for the UI to rock it")
{
    // the auto wah: heel down in silence, toward the toe with loud playing; at Position with Pedal
    auto wah = make(kAutoWahBlockDescriptor);
    wah->setParam(kAutoWahParamSensitivity, 20.0f);
    auto quiet = sine(2000.0, 0.0f, 48000);
    testing::runBlock(*wah, quiet);
    CHECK(wah->meter() < 0.05f);
    auto loud = sine(2000.0, 0.3f, 48000);
    testing::runBlock(*wah, loud);
    CHECK(wah->meter() > 0.5f);
    wah->setParam(kAutoWahParamSource, static_cast<float>(AutoWahSource::Pedal));
    wah->setParam(kAutoWahParamPosition, 30.0f);
    testing::runBlock(*wah, loud);
    CHECK(wah->meter() == doctest::Approx(0.3f).epsilon(0.01));

    // the auto whammy with Pedal: at Position
    auto laser = make(kLaserWhammyBlockDescriptor);
    laser->setParam(kLaserWhammyParamSource, static_cast<float>(kLaserSourcePedal));
    laser->setParam(kLaserWhammyParamPosition, 70.0f);
    testing::runBlock(*laser, loud);
    CHECK(laser->meter() == doctest::Approx(0.7f).epsilon(0.01));
}

TEST_CASE("auto wah: the LFO sweeps by itself")
{
    auto block = make(kAutoWahBlockDescriptor);
    block->setParam(kAutoWahParamSource, static_cast<float>(AutoWahSource::Lfo));
    block->setParam(kAutoWahParamRate, 2.0f);
    auto x = sine(2000.0, 0.01f, 48000);
    testing::runBlock(*block, x);
    const std::vector<double> env = envelope(x[0], 1200); // 25 ms windows, one cycle is 20 of them
    const auto [lo, hi] = std::minmax_element(env.begin() + 20, env.end());
    CHECK(20.0 * std::log10(*hi / *lo) > 10.0);
}

TEST_CASE("auto wah: a wah type sets the range in place of Low and High")
{
    auto block = make(kAutoWahBlockDescriptor);
    block->setParam(kAutoWahParamSource, static_cast<float>(AutoWahSource::Pedal));
    block->setParam(kAutoWahParamPosition, 100.0f);
    block->setParam(kAutoWahParamLow, 300.0f);
    block->setParam(kAutoWahParamHigh, 600.0f); // Custom: the toe is at 600 Hz
    const double custom = sineGainDb(*block, 2200.0);
    block->setParam(kAutoWahParamType, static_cast<float>(AutoWahType::Classic)); // the toe at 2200 Hz
    const double classic = sineGainDb(*block, 2200.0);
    CHECK(classic - custom > 10.0);
    // Bass tops out at 1800 Hz (a 105Q's; 1200 until 2026-12-25)
    block->setParam(kAutoWahParamType, static_cast<float>(AutoWahType::Bass));
    CHECK(sineGainDb(*block, 1800.0) - sineGainDb(*block, 3600.0) > 6.0);
}

TEST_CASE("auto wah: blocks from before Type and Source sound as they did")
{
    // their later controls hold 0, as the host saved their unused slots
    auto block = make(kAutoWahBlockDescriptor);
    const double before = sineGainDb(*block, 2000.0, 0.2f);
    for (int p = kAutoWahParamType; p <= kAutoWahParamSync; ++p)
        block->setParam(p, kAutoWahBlockDescriptor.params[p].toValue(0.0f));
    CHECK(sineGainDb(*block, 2000.0, 0.2f) == doctest::Approx(before).epsilon(0.02));
}

TEST_CASE("auto wah: old blocks get Type and Source at their defaults, new ones keep theirs")
{
    ChainState chain;
    BlockState old;
    old.typeId = kAutoWahBlockDescriptor.typeId;
    old.slot = 0;
    chain.blocks.push_back(old);
    BlockState fresh = old;
    fresh.slot = 1;
    markMigrated(fresh);
    fresh.params[kAutoWahParamRate] = 0.9f;
    chain.blocks.push_back(fresh);
    const auto migrated = migrateBlocks(chain);
    REQUIRE(migrated.size() == 2); // Type to Sync, then the Threshold's lower notes
    CHECK(migrated[0].slot == 0);
    const ParamSpec& rate = kAutoWahBlockDescriptor.params[kAutoWahParamRate];
    CHECK(chain.blocks[0].params[kAutoWahParamRate] == doctest::Approx(rate.toNormalized(rate.def)));
    CHECK(chain.blocks[0].config.contains(kAutoWahSourceKey));
    CHECK(chain.blocks[1].params[kAutoWahParamRate] == 0.9f);
}

// ---------------------------------------------------------------------------------------------------------------------
// Octave, volume, swell, ring mod, bitcrusher, rotary

namespace {

// Amplitude of one frequency in x[from, to) (a single-bin DFT with a Hann window)
double toneAt(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    double re = 0.0, im = 0.0;
    const double n = static_cast<double>(to - from);
    for (size_t i = from; i < to; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - from) / n);
        const double angle = 2.0 * M_PI * hz * static_cast<double>(i) / kRate;
        re += w * x[i] * std::cos(angle);
        im -= w * x[i] * std::sin(angle);
    }
    return 4.0 * std::sqrt(re * re + im * im) / n;
}

// Level in a band around `hz` (+-6%): delay-line pitch shifting spreads a tone into sidebands at the grain rate,
// so a single DFT bin misses most of it
double bandAt(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    double power = 0.0;
    for (double f = hz * 0.94; f <= hz * 1.06; f += 2.0)
    {
        const double a = toneAt(x, f, from, to);
        power += a * a;
    }
    return std::sqrt(power);
}

} // namespace

TEST_CASE("octave divides by two and four, and rectifies up")
{
    struct Case {
        int param;
        double hz;
    };
    for (const Case c : { Case { kOctParamSub1, 110.0 }, Case { kOctParamSub2, 55.0 }, Case { kOctParamUp, 440.0 } })
    {
        CAPTURE(c.param);
        auto block = make(kOctaveBlockDescriptor);
        block->setParam(kOctParamSub1, 0.0f);
        block->setParam(kOctParamDry, 0.0f);
        block->setParam(c.param, 100.0f);
        auto x = sine(220.0, 0.3f, 48000);
        testing::runBlock(*block, x);
        // the new octave is the strongest component
        CHECK(toneAt(x[0], c.hz, 24000, 48000) > 2.0 * toneAt(x[0], 220.0, 24000, 48000));
    }
}

TEST_CASE("volume pedal tapers")
{
    auto block = make(kVolumeBlockDescriptor);
    block->setParam(kVolumeParamVolume, 50.0f);
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(-30.0).epsilon(0.01));
    block->setParam(kVolumeParamTaper, 1.0f);
    CHECK(sineGainDb(*block, 1000.0) == doctest::Approx(-6.02).epsilon(0.01));
    block->setParam(kVolumeParamVolume, 0.0f);
    auto x = sine(1000.0, 0.5f, 24000);
    testing::runBlock(*block, x);
    CHECK(testing::rms(x[0], 12000, 24000) == 0.0);
}

TEST_CASE("volume pedal: Envelope and LFO move the treadle themselves")
{
    // Envelope: quiet before you play, up to Volume once you do; Down turns it over
    {
        auto block = make(kVolumeBlockDescriptor);
        block->setParam(kVolumeParamSource, 1.0f);
        block->setParam(kVolumeParamAttack, 200.0f);
        block->reset(); // from the heel, as when the plugin starts
        auto x = sine(220.0, 0.3f, 48000);
        testing::runBlock(*block, x);
        CHECK(testing::rms(x[0], 0, 960) < 0.3 * 0.707 * 0.1);       // the first 20 ms: still swelling in
        CHECK(testing::rms(x[0], 36000, 48000) == doctest::Approx(0.3 * 0.707).epsilon(0.05)); // then full
        CHECK(block->meter() == doctest::Approx(1.0f).epsilon(0.01));

        auto ducker = make(kVolumeBlockDescriptor);
        ducker->setParam(kVolumeParamSource, 1.0f);
        ducker->setParam(kVolumeParamDirection, 1.0f);
        ducker->setParam(kVolumeParamDepth, 50.0f);
        auto y = sine(220.0, 0.3f, 48000);
        testing::runBlock(*ducker, y);
        CHECK(ducker->meter() == doctest::Approx(0.5f).epsilon(0.01));
        CHECK(testing::rms(y[0], 36000, 48000) == doctest::Approx(0.3 * 0.707 * volumeTaper(0.5f)).epsilon(0.05));
    }
    // LFO: the level goes up and down at Rate, between Depth below the toe and the toe
    {
        auto block = make(kVolumeBlockDescriptor);
        block->setParam(kVolumeParamSource, 2.0f);
        block->setParam(kVolumeParamRate, 2.0f);
        block->setParam(kVolumeParamTaper, 1.0f);
        block->setParam(kVolumeParamDepth, 80.0f);
        auto x = sine(1000.0, 0.5f, 48000);
        {
            testing::AllocationGuard guard;
            testing::runBlock(*block, x);
        }
        double lo = 1.0, hi = 0.0;
        for (size_t w = 0; w + 480 <= x[0].size(); w += 480)
        {
            const double r = testing::rms(x[0], w, w + 480) / (0.5 * 0.707);
            lo = std::min(lo, r);
            hi = std::max(hi, r);
        }
        CHECK(lo == doctest::Approx(0.2).epsilon(0.1));
        CHECK(hi == doctest::Approx(1.0).epsilon(0.05));
    }
}

TEST_CASE("volume pedal: Envelope opens for a guitar straight into an interface, and takes Attack to")
{
    auto block = make(kVolumeBlockDescriptor);
    block->setParam(kVolumeParamSource, 1.0f);
    // -20 dBFS peaks open it all the way; notes dying away 10 dB under Sensitivity's level are still heard
    CHECK(sineGainDb(*block, 220.0, 0.1f) == doctest::Approx(0.0).epsilon(0.1));
    CHECK(sineGainDb(*block, 220.0, 0.018f) > -16.0);
    CHECK(sineGainDb(*block, 220.0, 0.0003f) < -50.0); // and noise isn't

    block->setParam(kVolumeParamAttack, 300.0f);
    block->reset();
    auto x = sine(220.0, 0.1f, 14400);
    testing::runBlock(*block, x);
    CHECK(block->meter() == doctest::Approx(1.0 - std::exp(-1.0)).epsilon(0.02)); // 300 ms in: 63% of the way
}

TEST_CASE("volume pedal: old blocks get the auto controls at their defaults")
{
    ChainState chain;
    BlockState old;
    old.typeId = kVolumeBlockDescriptor.typeId;
    old.slot = 0;
    old.params[kVolumeParamVolume] = 0.7f;
    chain.blocks.push_back(old);
    const auto migrated = migrateBlocks(chain);
    REQUIRE(migrated.size() == 1);
    const ParamSpec& depth = kVolumeBlockDescriptor.params[kVolumeParamDepth];
    CHECK(chain.blocks[0].params[kVolumeParamDepth] == doctest::Approx(depth.toNormalized(depth.def)));
    CHECK(chain.blocks[0].params[kVolumeParamSource] == 0.0f); // Pedal, as they were
    CHECK(chain.blocks[0].params[kVolumeParamVolume] == 0.7f);
    CHECK(chain.blocks[0].config.contains(kVolumeAutoKey));
}

TEST_CASE("auto swell fades each new note in")
{
    auto block = make(kSwellBlockDescriptor);
    block->setParam(kSwellParamAttack, 300.0f);
    // a note, a pause, then another note
    auto x = sine(220.0, 0.3f, 72000);
    for (size_t i = 24000; i < 36000; ++i)
        x[0][i] = 0.0f;
    testing::runBlock(*block, x);
    const double full = 0.3 / std::sqrt(2.0);
    CHECK(testing::rms(x[0], 0, 2400) < 0.1 * full);         // the first 50 ms: barely started
    CHECK(testing::rms(x[0], 16800, 24000) > 0.95 * full);   // after the swell: full level
    CHECK(testing::rms(x[0], 36000, 38400) < 0.1 * full);    // the next note swells again
    CHECK(testing::rms(x[0], 52800, 60000) > 0.95 * full);
}

TEST_CASE("auto swell starts over when a ringing note is picked again as loud as it was")
{
    auto block = make(kSwellBlockDescriptor);
    block->setParam(kSwellParamAttack, 100.0f);
    // a ringing note, damped as the pick lands on the string, then picked: its click and highs, no louder
    auto x = sine(110.0, 0.1f, 48000);
    for (size_t i = 23040; i < 24720; ++i)
        x[0][i] *= i < 24000 ? static_cast<float>(1.0 - 0.9 * static_cast<double>(i - 23040) / 960.0) : 0.1f;
    for (size_t i = 24720; i < x[0].size(); ++i)
    {
        const double t = static_cast<double>(i - 24720) / kRate;
        x[0][i] += static_cast<float>(0.05 * std::exp(-t / 0.02) * std::sin(2.0 * M_PI * 4400.0 * t));
    }
    const auto in = x[0];
    testing::runBlock(*block, x);
    CHECK(testing::rms(x[0], 19200, 23000) > 0.95 * testing::rms(in, 19200, 23000)); // swelled in
    CHECK(testing::rms(x[0], 24720 + 240, 24720 + 960) < 0.1 * testing::rms(in, 24720 + 240, 24720 + 960)); // starts over
    CHECK(testing::rms(x[0], 36000, 48000) > 0.95 * testing::rms(in, 36000, 48000));
}

TEST_CASE("ring mod makes sum and difference tones")
{
    auto block = make(kRingModBlockDescriptor);
    block->setParam(kRingParamFrequency, 300.0f);
    auto x = sine(1000.0, 0.5f, 48000);
    testing::runBlock(*block, x);
    // 3 dB under the input each, so together as loud as it
    CHECK(toneAt(x[0], 700.0, 24000, 48000) == doctest::Approx(0.5 * std::sqrt(0.5)).epsilon(0.02));
    CHECK(toneAt(x[0], 1300.0, 24000, 48000) == doctest::Approx(0.5 * std::sqrt(0.5)).epsilon(0.02));
    CHECK(toneAt(x[0], 1000.0, 24000, 48000) < 0.005);
}

TEST_CASE("bitcrusher quantizes and holds")
{
    // the bits cover the input's own peak, so the same playing crumbles the same at any level
    for (const float peak : { 0.02f, 0.9f })
    {
        CAPTURE(peak);
        auto block = make(kBitcrusherBlockDescriptor);
        block->setParam(kCrushParamBits, 2.0f);    // steps of half the peak
        block->setParam(kCrushParamRate, 2000.0f); // hold each value for 24 samples
        block->setParam(kCrushParamTone, 20000.0f);
        auto x = sine(100.0, peak, 9600);
        testing::runBlock(*block, x);
        // away from the steps' edges, which ring a little (nothing over half the sample rate is left in them)
        int onLevel = 0, total = 0;
        double largest = 0.0;
        for (size_t i = 4800; i < x[0].size(); ++i, ++total)
        {
            const double level = x[0][i] / (0.5 * peak);
            onLevel += std::fabs(level - std::round(level)) < 0.03 ? 1 : 0;
            largest = std::max(largest, std::fabs(std::round(level)));
        }
        CHECK(onLevel > 0.7 * total);
        CHECK(largest == 2.0);
    }
}

TEST_CASE("bitcrusher's aliasing is its own, whatever the host's sample rate")
{
    // 1 kHz held at 7 kHz: images at 7 k +- 1 k and so on, and nothing else. Sampling only on the host's samples
    // left other tones 20 dB down
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        auto block = testing::createWithDefaults(kBitcrusherBlockDescriptor, rate);
        block->setParam(kCrushParamBits, 16.0f);
        block->setParam(kCrushParamRate, 7000.0f);
        block->setParam(kCrushParamTone, 20000.0f);
        const size_t length = static_cast<size_t>(rate);
        std::vector<std::vector<float>> x(1, std::vector<float>(length));
        for (size_t i = 0; i < length; ++i)
            x[0][i] = 0.2f * static_cast<float>(std::sin(2.0 * M_PI * 1000.0 * static_cast<double>(i) / rate));
        testing::runBlock(*block, x);
        const double toHere = kRate / rate; // toneAt() counts in 48 kHz samples
        const double image = toneAt(x[0], 6000.0 * toHere, length / 2, length);
        CHECK(image > 0.02);
        for (const double hz : { 900.0, 2300.0, 3500.0, 4100.0, 5000.0, 9100.0 })
        {
            CAPTURE(hz);
            CHECK(toneAt(x[0], hz * toHere, length / 2, length) < 1e-3 * image);
        }
    }
}

TEST_CASE("rotary speeds up gradually and its mix at zero is dry")
{
    auto block = make(kRotaryBlockDescriptor);
    block->setParam(kRotaryParamWidth, 0.0f);
    auto x = sine(3000.0, 0.3f, 48000 * 6);
    // a little settle at slow, then switch to fast
    std::vector<std::vector<float>> first(1, std::vector<float>(x[0].begin(), x[0].begin() + 4800));
    testing::runBlock(*block, first);
    block->setParam(kRotaryParamSpeed, 1.0f);
    testing::runBlock(*block, x);

    // count the horn's level swings per second, early and late
    auto swings = [&](size_t from) {
        const auto env = envelope(std::vector<float>(x[0].begin() + from, x[0].begin() + from + 48000), 240);
        const double low = *std::min_element(env.begin(), env.end());
        const double range = *std::max_element(env.begin(), env.end()) - low;
        // (from under a third of its range to over two thirds: what the walls send back ripples it in between)
        int count = 0;
        bool quiet = false;
        for (double e : env)
        {
            if (e < low + range / 3.0)
                quiet = true;
            else if (quiet && e > low + range * 2.0 / 3.0)
            {
                quiet = false;
                ++count;
            }
        }
        return count;
    };
    const int early = swings(0);
    const int late = swings(48000 * 5);
    CHECK(early < late);
    CHECK(late == doctest::Approx(6.7).epsilon(0.16));

    block->setParam(kRotaryParamMix, 0.0f);
    auto dry = sine(500.0, 0.3f, 24000);
    const auto reference = dry;
    testing::runBlock(*block, dry);
    CHECK(dry[0][23999] == doctest::Approx(reference[0][23999]).epsilon(1e-4));
}

// ---------------------------------------------------------------------------------------------------------------------
// Pitch, reverbs and echoes

TEST_CASE("pitch shifter moves a tone by its interval")
{
    for (const float shift : { 12.0f, -12.0f, 7.0f })
    {
        CAPTURE(shift);
        auto block = make(kPitchShifterBlockDescriptor);
        block->setParam(kPitchParamShift1, shift);
        block->setParam(kPitchParamDry, 0.0f);
        auto x = sine(440.0, 0.3f, 48000);
        testing::runBlock(*block, x);
        const double target = 440.0 * std::exp2(shift / 12.0);
        CHECK(bandAt(x[0], target, 24000, 48000) > 4.0 * bandAt(x[0], 440.0, 24000, 48000));
        CHECK(testing::rms(x[0], 24000, 48000) == doctest::Approx(0.3 / std::sqrt(2.0)).epsilon(0.1));
    }
}

TEST_CASE("whammy bends from no shift to its interval")
{
    auto block = make(kWhammyBlockDescriptor); // +1 Oct
    auto x = sine(440.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(toneAt(x[0], 440.0, 24000, 48000) > 0.25);
    block->setParam(kWhammyParamPosition, 100.0f);
    auto y = sine(440.0, 0.3f, 48000);
    testing::runBlock(*block, y);
    CHECK(bandAt(y[0], 880.0, 24000, 48000) > 4.0 * bandAt(y[0], 440.0, 24000, 48000));
}

namespace {

int laserModeIndex(const char* name)
{
    for (int m = 0; m < laserModeCount(); ++m)
        if (std::string(laserMode(m).name) == name)
            return m;
    FAIL("no such mode");
    return 0;
}

} // namespace

TEST_CASE("auto whammy: the modes match their names, and every choice has one")
{
    const ParamSpec& spec = kLaserWhammyBlockDescriptor.params[kLaserWhammyParamMode];
    REQUIRE(static_cast<int>(spec.max) + 1 == laserModeCount());
    for (int m = 0; m < laserModeCount(); ++m)
    {
        CHECK(std::string(spec.choices[m]) == laserMode(m).name);
        if (laserMode(m).ringAtHeel > 0.0f || laserMode(m).ringAtToe > 0.0f)
            CHECK((laserMode(m).ringHeel > 0.0f && laserMode(m).ringToe > 0.0f));
    }
    // the defaults: Dive Bomb (owner, 2026-12-27), with the settings picking it would give, played by the notes; Sensitivity
    // 15 dB (owner, 2026-12-11)
    CHECK(static_cast<int>(spec.def) == laserModeIndex("Dive Bomb"));
    CHECK(static_cast<int>(kLaserWhammyBlockDescriptor.params[kLaserWhammyParamSource].def) == kLaserSourcePick);
    for (const auto& [param, value] : laserModeSettings(static_cast<int>(spec.def)))
        CHECK(kLaserWhammyBlockDescriptor.params[param].def == value);
    // (under Pick the slot is the Threshold, Off)
    const int dive = static_cast<int>(spec.def);
    const ParamSpec& sensitivity = kLaserWhammyBlockDescriptor.params[kLaserWhammyParamSensitivity];
    CHECK(sensitivity.toValue(laserDefault(kLaserWhammyParamSensitivity, dive, kLaserSourceEnvelope)) == doctest::Approx(15.0f));
    CHECK(laserDefault(kLaserWhammyParamSensitivity, dive, kLaserSourcePick) == 0.0f);
}

TEST_CASE("auto whammy: the pedal position from the source")
{
    CHECK(laserPedalPosition(0.0f, 0.0f, false) == 0.0f);
    CHECK(laserPedalPosition(0.0f, 1.0f, false) == 1.0f);
    CHECK(laserPedalPosition(0.4f, 0.0f, false) == doctest::Approx(0.4f));
    CHECK(laserPedalPosition(0.4f, 0.5f, false) == doctest::Approx(0.7f));
    // Down: resting at the toe, playing brings it back to Position
    CHECK(laserPedalPosition(0.0f, 0.0f, true) == 1.0f);
    CHECK(laserPedalPosition(0.0f, 1.0f, true) == 0.0f);
}

TEST_CASE("auto whammy: Pedal bends from heel to toe")
{
    auto block = make(kLaserWhammyBlockDescriptor);
    block->setParam(kLaserWhammyParamMode, static_cast<float>(laserModeIndex("Scream"))); // +2 oct at the toe
    block->setParam(kLaserWhammyParamSource, static_cast<float>(kLaserSourcePedal));
    auto x = sine(440.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(toneAt(x[0], 440.0, 24000, 48000) > 0.25);
    block->setParam(kLaserWhammyParamPosition, 100.0f);
    auto y = sine(440.0, 0.3f, 48000);
    testing::runBlock(*block, y);
    CHECK(bandAt(y[0], 1760.0, 24000, 48000) > 4.0 * bandAt(y[0], 440.0, 24000, 48000));
}

TEST_CASE("auto whammy: Envelope fires on loud playing, Reverse the other way")
{
    for (const bool down : { false, true })
    {
        CAPTURE(down);
        auto block = make(kLaserWhammyBlockDescriptor);
        block->setParam(kLaserWhammyParamMode, static_cast<float>(laserModeIndex("Scream")));
        block->setParam(kLaserWhammyParamSource, static_cast<float>(kLaserSourceEnvelope));
        block->setParam(kLaserWhammyParamSensitivity, 15.0f); // as the UI sets it with the source
        block->setParam(kLaserWhammyParamDirection, down ? 1.0f : 0.0f);
        auto quiet = sine(440.0, 0.0005f, 48000);
        testing::runBlock(*block, quiet);
        auto loud = sine(440.0, 0.3f, 48000);
        testing::runBlock(*block, loud);
        const bool quietShifted = bandAt(quiet[0], 1760.0, 24000, 48000) > 4.0 * bandAt(quiet[0], 440.0, 24000, 48000);
        const bool loudShifted = bandAt(loud[0], 1760.0, 24000, 48000) > 4.0 * bandAt(loud[0], 440.0, 24000, 48000);
        const bool loudDry = bandAt(loud[0], 440.0, 24000, 48000) > 4.0 * bandAt(loud[0], 1760.0, 24000, 48000);
        if (down)
        {
            CHECK(quietShifted);
            CHECK(loudDry);
        }
        else
        {
            CHECK_FALSE(quietShifted);
            CHECK(loudShifted);
        }
    }
}

TEST_CASE("auto whammy: the ring modes make sidebands")
{
    auto block = make(kLaserWhammyBlockDescriptor);
    block->setParam(kLaserWhammyParamMode, static_cast<float>(laserModeIndex("Ray Gun"))); // 80 Hz at the heel
    block->setParam(kLaserWhammyParamSource, static_cast<float>(kLaserSourcePedal));
    auto x = sine(1000.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(toneAt(x[0], 920.0, 24000, 48000) > 0.15);
    CHECK(toneAt(x[0], 1080.0, 24000, 48000) > 0.15);
    CHECK(toneAt(x[0], 1000.0, 24000, 48000) < 0.03);
    // about as loud as what went in
    CHECK(testing::rms(x[0], 24000, 48000) == doctest::Approx(0.3 / std::sqrt(2.0)).epsilon(0.15));
}

TEST_CASE("auto whammy: the LFO moves the pedal by itself")
{
    auto block = make(kLaserWhammyBlockDescriptor);
    block->setParam(kLaserWhammyParamMode, static_cast<float>(laserModeIndex("Scream")));
    block->setParam(kLaserWhammyParamSource, static_cast<float>(kLaserSourceLfo));
    block->setParam(kLaserWhammyParamShape, 4.0f); // square: half a cycle at rest, half at the toe
    block->setParam(kLaserWhammyParamRate, 1.0f);
    auto x = sine(440.0, 0.3f, 96000);
    testing::runBlock(*block, x);
    // the square's first half (from 0 rising) is at the toe, the second at rest
    CHECK(bandAt(x[0], 1760.0, 52000, 71000) > 4.0 * bandAt(x[0], 440.0, 52000, 71000));
    CHECK(bandAt(x[0], 440.0, 76000, 95000) > 4.0 * bandAt(x[0], 1760.0, 76000, 95000));
}

TEST_CASE("poly octave adds an octave down")
{
    auto block = make(kPolyOctaveBlockDescriptor);
    block->setParam(kPolyOctParamDry, 0.0f);
    block->setParam(kPolyOctParamSub1, 100.0f);
    auto x = sine(440.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(bandAt(x[0], 220.0, 24000, 48000) > 4.0 * bandAt(x[0], 440.0, 24000, 48000));
}

TEST_CASE("spring reverb decays at about its set time")
{
    auto block = make(kSpringReverbBlockDescriptor);
    block->setParam(kSpringParamMix, 100.0f);
    block->setParam(kSpringParamDecay, 2.0f);
    std::vector<std::vector<float>> x(1, std::vector<float>(48000 * 3, 0.0f));
    for (size_t i = 0; i < 480; ++i)
        x[0][i] = 0.5f * static_cast<float>(std::sin(i * 0.3));
    testing::runBlock(*block, x);
    const double early = testing::rms(x[0], 24000, 36000);
    const double late = testing::rms(x[0], 72000, 84000);
    // 2 s RT60: 30 dB per second, one second apart; the damping takes the highs down faster
    const double drop = 20.0 * std::log10(early / late);
    CHECK(drop > 20.0);
    CHECK(drop < 50.0);
}

TEST_CASE("shimmer's tail climbs an octave")
{
    auto run = [](float shimmer) {
        auto block = make(kShimmerBlockDescriptor);
        block->setParam(kShimmerParamShimmer, shimmer);
        block->setParam(kShimmerParamMix, 100.0f);
        block->setParam(kShimmerParamTone, 16000.0f);
        auto x = sine(440.0, 0.3f, 48000 * 4);
        std::fill(x[0].begin() + 48000, x[0].end(), 0.0f);
        testing::runBlock(*block, x);
        return bandAt(x[0], 880.0, 48000 * 3, 48000 * 4) / bandAt(x[0], 440.0, 48000 * 3, 48000 * 4);
    };
    CHECK(run(100.0f) > 10.0 * run(0.0f));
}

TEST_CASE("freeze holds the sound until it's turned off")
{
    auto block = make(kFreezeBlockDescriptor);
    block->setParam(kFreezeParamFadeOut, 500.0f);
    auto x = sine(440.0, 0.3f, 48000);
    testing::runBlock(*block, x); // the tank listens
    block->setParam(kFreezeParamFreeze, 1.0f);
    std::vector<std::vector<float>> held(1, std::vector<float>(48000 * 6, 0.0f));
    testing::runBlock(*block, held);
    const double start = testing::rms(held[0], 48000, 96000);
    const double end = testing::rms(held[0], 48000 * 5, 48000 * 6);
    CHECK(start > 0.01);
    CHECK(end > 0.8 * start);

    block->setParam(kFreezeParamFreeze, 0.0f);
    std::vector<std::vector<float>> after(1, std::vector<float>(48000 * 2, 0.0f));
    testing::runBlock(*block, after);
    CHECK(testing::rms(after[0], 48000, 96000) < 0.001 * start);
}

TEST_CASE("tape echo plays its heads at 1x, 2x and 3x the time")
{
    auto block = make(kTapeEchoBlockDescriptor);
    block->setParam(kTapeParamTime, 100.0f);
    block->setParam(kTapeParamWow, 0.0f);
    block->setParam(kTapeParamFeedback, 0.0f);
    block->setParam(kTapeParamTone, 20000.0f);
    block->setParam(kTapeParamMix, 35.0f);
    block->setParam(kTapeParamHeads, 6.0f); // 1+2+3
    std::vector<std::vector<float>> x(1, std::vector<float>(19200, 0.0f));
    x[0][0] = 0.5f;
    testing::runBlock(*block, x);
    for (const size_t at : { 4800u, 9600u, 14400u })
    {
        CAPTURE(at);
        double around = 0.0;
        for (size_t i = at - 10; i < at + 10; ++i)
            around += std::fabs(x[0][i]);
        CHECK(around > 0.1);
    }
    double between = 0.0;
    for (size_t i = 6000; i < 8400; ++i)
        between += std::fabs(x[0][i]);
    CHECK(between < 0.05);
}

TEST_CASE("ducking delay turns the repeats down while playing")
{
    auto block = make(kDuckingDelayBlockDescriptor);
    block->setParam(kDuckParamTime, 400.0f);
    block->setParam(kDuckParamMix, 100.0f); // wet only
    block->setParam(kDuckParamFeedback, 0.0f);
    block->setParam(kDuckParamThreshold, -40.0f);
    block->setParam(kDuckParamDuck, 20.0f);
    block->setParam(kDuckParamRelease, 50.0f);
    auto x = sine(440.0, 0.3f, 48000);
    std::fill(x[0].begin() + 24000, x[0].end(), 0.0f);
    testing::runBlock(*block, x, 128);
    // the echo starts at 400 ms while the note still plays: 20 dB down
    const double ducked = testing::rms(x[0], 20000, 24000);
    CHECK(block->meter() < 0.1f);
    // from 250 ms after the note stops, the echo is free
    const double free = testing::rms(x[0], 24000 + 12000, 24000 + 19000);
    CHECK(20.0 * std::log10(free / ducked) == doctest::Approx(20.0).epsilon(0.1));
}

TEST_CASE("synth follows the played note")
{
    for (const double hz : { 82.4, 196.0, 440.0 })
    {
        CAPTURE(hz);
        auto block = make(kSynthBlockDescriptor);
        block->setParam(kSynthParamWave, static_cast<float>(SynthWave::Square));
        block->setParam(kSynthParamCutoff, 8000.0f);
        block->setParam(kSynthParamResonance, 0.7f);
        // a guitar-like tone: fundamental plus strong harmonics
        std::vector<std::vector<float>> x(1, std::vector<float>(48000));
        for (size_t i = 0; i < x[0].size(); ++i)
        {
            const double t = static_cast<double>(i) / kRate;
            x[0][i] = static_cast<float>(0.2 * std::sin(2 * M_PI * hz * t) + 0.15 * std::sin(2 * M_PI * 2 * hz * t + 1.0)
                                         + 0.1 * std::sin(2 * M_PI * 3 * hz * t + 2.0));
        }
        testing::runBlock(*block, x);
        // a square at the note: strong fundamental and third harmonic, no second
        const double fundamental = toneAt(x[0], hz, 24000, 48000);
        CHECK(fundamental > 0.05);
        CHECK(toneAt(x[0], 3 * hz, 24000, 48000) > 0.2 * fundamental);
        CHECK(toneAt(x[0], 2 * hz, 24000, 48000) < 0.05 * fundamental);
    }
}

TEST_CASE("synth octave and silence")
{
    auto block = make(kSynthBlockDescriptor);
    block->setParam(kSynthParamOctave, 1.0f); // -1
    block->setParam(kSynthParamCutoff, 8000.0f);
    auto x = sine(220.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(toneAt(x[0], 110.0, 24000, 48000) > 0.05);

    std::vector<std::vector<float>> quiet(1, std::vector<float>(48000, 0.0f));
    testing::runBlock(*block, quiet);
    CHECK(testing::rms(quiet[0], 24000, 48000) < 1e-4);
}

// ---------------------------------------------------------------------------------------------------------------------
// Looper

namespace {

void press(Block& block, int param)
{
    block.setParam(param, 1.0f);
    block.setParam(param, 0.0f);
}

LooperStatus looperStatus(const Block& block)
{
    return LooperStatus::decode(block.meter());
}

} // namespace

TEST_CASE("looper status survives the trip through a float")
{
    LooperStatus s;
    s.state = LooperState::Overdubbing;
    s.lengthTenths = 600;
    s.progress = 99;
    const LooperStatus back = LooperStatus::decode(s.encode());
    CHECK(back.state == s.state);
    CHECK(back.lengthTenths == 600);
    CHECK(back.progress == 99);
}

TEST_CASE("looper records, plays back, overdubs, stops and clears")
{
    auto block = make(kLooperBlockDescriptor);
    block->setParam(kLooperParamLatency, 0.0f); // no round trip to make up for (the latency tests below)
    // record 0.5 s of a tone
    press(*block, kLooperParamRecDub);
    auto take = sine(440.0, 0.3f, 24000);
    int allocations = 0;
    testing::runBlock(*block, take, 128, &allocations);
    CHECK(looperStatus(*block).state == LooperState::Recording);
    press(*block, kLooperParamRecDub);

    // silence in: the loop plays the tone back, over and over
    std::vector<std::vector<float>> out(1, std::vector<float>(48000, 0.0f));
    testing::runBlock(*block, out, 128, &allocations);
    CHECK(allocations == 0);
    CHECK(looperStatus(*block).state == LooperState::Playing);
    CHECK(looperStatus(*block).lengthTenths == 5);
    CHECK(testing::rms(out[0], 1000, 23000) == doctest::Approx(0.3 / std::sqrt(2.0)).epsilon(0.02));
    CHECK(testing::rms(out[0], 25000, 47000) == doctest::Approx(0.3 / std::sqrt(2.0)).epsilon(0.02));
    // the loop is sample-exact: the second pass matches the first
    CHECK(out[0][30000] == doctest::Approx(out[0][6000]).epsilon(1e-5));

    // overdub the same tone in phase: twice as loud afterwards
    press(*block, kLooperParamRecDub);
    auto dub = sine(440.0, 0.3f, 24000);
    testing::runBlock(*block, dub);
    CHECK(looperStatus(*block).state == LooperState::Overdubbing);
    press(*block, kLooperParamRecDub);
    std::vector<std::vector<float>> twice(1, std::vector<float>(24000, 0.0f));
    testing::runBlock(*block, twice);
    CHECK(testing::rms(twice[0], 1000, 23000) == doctest::Approx(0.6 / std::sqrt(2.0)).epsilon(0.03));

    // stop: silent (after the fade); play again
    press(*block, kLooperParamPlayStop);
    std::vector<std::vector<float>> stopped(1, std::vector<float>(4800, 0.0f));
    testing::runBlock(*block, stopped);
    CHECK(looperStatus(*block).state == LooperState::Stopped);
    CHECK(testing::rms(stopped[0], 2400, 4800) < 1e-4);
    press(*block, kLooperParamPlayStop);
    std::vector<std::vector<float>> again(1, std::vector<float>(4800, 0.0f));
    testing::runBlock(*block, again);
    CHECK(testing::rms(again[0], 2400, 4800) > 0.3);

    // clear
    press(*block, kLooperParamClear);
    std::vector<std::vector<float>> cleared(1, std::vector<float>(4800, 0.0f));
    testing::runBlock(*block, cleared);
    CHECK(looperStatus(*block).state == LooperState::Empty);
    CHECK(testing::rms(cleared[0], 0, 4800) == 0.0);
}

TEST_CASE("looper buttons act on presses, not releases")
{
    auto block = make(kLooperBlockDescriptor);
    block->setParam(kLooperParamRecDub, 1.0f);
    block->setParam(kLooperParamRecDub, 1.0f); // held: still one press
    std::vector<std::vector<float>> x(1, std::vector<float>(4800, 0.1f));
    testing::runBlock(*block, x);
    CHECK(looperStatus(*block).state == LooperState::Recording);
    block->setParam(kLooperParamRecDub, 0.0f); // release: nothing
    testing::runBlock(*block, x);
    CHECK(looperStatus(*block).state == LooperState::Recording);
}

TEST_CASE("looper blocks saved before Count In stay in Free mode")
{
    // no "countIn" in the config (createWithDefaults() configures an empty one): recording starts at once
    auto block = make(kLooperBlockDescriptor);
    press(*block, kLooperParamRecDub);
    std::vector<std::vector<float>> x(1, std::vector<float>(4800, 0.1f));
    testing::runBlock(*block, x);
    CHECK(looperStatus(*block).state == LooperState::Recording);
}

namespace {

// A looper made since Count In existed, in Count In mode at 120 BPM (0.5 s a beat) in 4/4
std::unique_ptr<Block> countInLooper(int countIn, int measures, int loops)
{
    auto block = make(kLooperBlockDescriptor);
    block->configure({ { kLooperCountInKey, true } });
    block->setParam(kLooperParamMode, 0.0f);
    block->setParam(kLooperParamBpm, 120.0f);
    block->setParam(kLooperParamBeats, 4.0f);
    block->setParam(kLooperParamCountIn, static_cast<float>(countIn));
    block->setParam(kLooperParamMeasures, static_cast<float>(measures));
    block->setParam(kLooperParamLoops, static_cast<float>(loops));
    block->setParam(kLooperParamClick, 100.0f);
    block->setParam(kLooperParamLatency, 0.0f);
    return block;
}

// Where the clicks start: the first sample of each burst after silence
std::vector<size_t> clickStarts(const std::vector<float>& x)
{
    std::vector<size_t> starts;
    size_t quiet = 1000000;
    for (size_t i = 0; i < x.size(); ++i)
    {
        if (std::abs(x[i]) > 1e-4f)
        {
            if (quiet > 4800)
                starts.push_back(i);
            quiet = 0;
        }
        else
            ++quiet;
    }
    return starts;
}

} // namespace

TEST_CASE("looper count in: clicks four, records the bars with the click, then plays without it")
{
    CHECK(kLooperBlockDescriptor.params[kLooperParamMode].def == 0.0f); // Count In is the default (owner)
    auto block = countInLooper(4, 1, 1);
    press(*block, kLooperParamRecDub);

    // silence in: only the clicks come out, on every beat (24000 samples) from the press, 4 counting in + 4 recorded
    std::vector<std::vector<float>> first(1, std::vector<float>(24000 * 4 - 100, 0.0f));
    int allocations = 0;
    testing::runBlock(*block, first, 128, &allocations);
    CHECK(looperStatus(*block).state == LooperState::CountIn);
    CHECK(looperStatus(*block).progress == 4);
    std::vector<std::vector<float>> second(1, std::vector<float>(24000 * 4 - 200, 0.0f));
    testing::runBlock(*block, second, 128, &allocations);
    CHECK(looperStatus(*block).state == LooperState::Recording);
    std::vector<std::vector<float>> third(1, std::vector<float>(24000 * 4 + 300, 0.0f));
    testing::runBlock(*block, third, 128, &allocations);
    CHECK(allocations == 0);
    // the loop closed itself after one bar: playing, and the clicks never went into it
    CHECK(looperStatus(*block).state == LooperState::Playing);
    CHECK(looperStatus(*block).lengthTenths == 20);

    std::vector<float> all = first[0];
    all.insert(all.end(), second[0].begin(), second[0].end());
    all.insert(all.end(), third[0].begin(), third[0].end());
    const std::vector<size_t> starts = clickStarts(all);
    REQUIRE(starts.size() == 8);
    for (size_t k = 0; k < starts.size(); ++k)
    {
        // (a click's first sample is 0: it fades in)
        CHECK(starts[k] >= k * 24000);
        CHECK(starts[k] <= k * 24000 + 2);
    }
    // the accents: the first count-in click and the recording's first beat
    const auto peak = [&all](size_t from) {
        float p = 0.0f;
        for (size_t i = from; i < from + 2400; ++i)
            p = std::max(p, std::abs(all[i]));
        return p;
    };
    CHECK(peak(0) > peak(24000) * 1.1f);
    CHECK(peak(4 * 24000) > peak(5 * 24000) * 1.1f);
    CHECK(testing::rms(all, 8 * 24000, all.size()) == 0.0);
}

TEST_CASE("looper count in records only during the bars, and overdubs the extra loops")
{
    auto block = countInLooper(2, 1, 2);
    block->setParam(kLooperParamClick, 0.0f);
    press(*block, kLooperParamRecDub);
    // count-in (1 s): the tone isn't recorded; then the bar (2 s) is, and a second pass (2 s) overdubs it
    auto tone = sine(440.0, 0.2f, 48000 * 5);
    testing::runBlock(*block, tone);
    CHECK(looperStatus(*block).state == LooperState::Overdubbing);
    CHECK(looperStatus(*block).lengthTenths == 20);

    // played back: the tone twice over (in phase: a whole number of cycles a beat)
    std::vector<std::vector<float>> out(1, std::vector<float>(96000, 0.0f));
    testing::runBlock(*block, out);
    CHECK(looperStatus(*block).state == LooperState::Playing);
    CHECK(testing::rms(out[0], 2000, 90000) == doctest::Approx(0.4 / std::sqrt(2.0)).epsilon(0.03));
}

TEST_CASE("looper count in: a second press calls it off, and Free mode records at once")
{
    auto block = countInLooper(4, 1, 1);
    press(*block, kLooperParamRecDub);
    std::vector<std::vector<float>> x(1, std::vector<float>(4800, 0.0f));
    testing::runBlock(*block, x);
    CHECK(looperStatus(*block).state == LooperState::CountIn);
    press(*block, kLooperParamRecDub);
    testing::runBlock(*block, x);
    CHECK(looperStatus(*block).state == LooperState::Empty);

    block->setParam(kLooperParamMode, 1.0f);
    press(*block, kLooperParamRecDub);
    std::vector<std::vector<float>> quiet(1, std::vector<float>(48000, 0.0f));
    testing::runBlock(*block, quiet);
    CHECK(looperStatus(*block).state == LooperState::Recording);
    CHECK(testing::rms(quiet[0], 0, 48000) == 0.0); // no click
}

TEST_CASE("looper defaults: two bars of count-in, a loud click")
{
    // owner, 2026-10-31: 8 clicks (two bars of 4/4), and a click loud enough to hear while playing
    CHECK(kLooperBlockDescriptor.params[kLooperParamCountIn].def == 8.0f);
    CHECK(kLooperBlockDescriptor.params[kLooperParamClick].def >= 100.0f);
    CHECK(kLooperBlockDescriptor.params[kLooperParamClick].max == 200.0f);
}

TEST_CASE("looper Tap sets the count-in tempo")
{
    // taps every 0.4 s: 150 BPM, so one bar of 4 is 1.6 s
    auto block = countInLooper(0, 1, 1);
    block->setParam(kLooperParamClick, 0.0f);
    std::vector<std::vector<float>> gap(1, std::vector<float>(19200, 0.0f));
    for (int t = 0; t < 4; ++t)
    {
        press(*block, kLooperParamTap);
        testing::runBlock(*block, gap);
    }
    press(*block, kLooperParamRecDub);
    std::vector<std::vector<float>> bar(1, std::vector<float>(48000 * 2, 0.0f));
    testing::runBlock(*block, bar);
    CHECK(looperStatus(*block).state == LooperState::Playing);
    CHECK(looperStatus(*block).lengthTenths == 16);
}

TEST_CASE("looper latency: a count-in loop played a round trip late comes round on the clicks")
{
    // 10 ms (480 samples) round trip: the player hears each click and their note arrives 480 samples after it
    CHECK(kLooperBlockDescriptor.params[kLooperParamLatency].def == 10.0f);
    auto block = countInLooper(4, 1, 1);
    block->setParam(kLooperParamClick, 0.0f);
    block->setParam(kLooperParamLatency, 10.0f);
    press(*block, kLooperParamRecDub);

    // a note on each beat of the recorded bar (beats 4..7 from the press), and on the next downbeat (8), late by the
    // round trip; a held tone under them, so the seam has something to cut
    constexpr size_t beat = 24000, late = 480;
    std::vector<std::vector<float>> in(1, std::vector<float>(beat * 8 + late, 0.0f));
    for (size_t t = beat * 4; t < in[0].size(); ++t)
        in[0][t] = 0.1f;
    for (size_t k = 4; k < 8; ++k)
        in[0][k * beat + late] = 0.6f;
    int allocations = 0;
    testing::runBlock(*block, in, 128, &allocations);
    CHECK(looperStatus(*block).state == LooperState::Playing);
    CHECK(looperStatus(*block).lengthTenths == 20);

    // from here on silence in: the notes come back exactly on the grid (beats 9, 10, 11 and 12), at full strength
    std::vector<std::vector<float>> out(1, std::vector<float>(beat * 4 + 3000, 0.0f));
    testing::runBlock(*block, out, 128, &allocations);
    CHECK(allocations == 0);
    const size_t start = beat * 8 + late; // where `out` starts
    for (size_t k = 9; k <= 12; ++k)
    {
        const size_t at = k * beat - start;
        CHECK(out[0][at] == doctest::Approx(0.6f).epsilon(0.01));
        CHECK(std::abs(out[0][at - 1]) < 0.2f);
        CHECK(std::abs(out[0][at + 1]) < 0.2f);
    }
    // the held tone has no gap or click at the seam (beat 12, where the loop starts again)
    float worst = 0.0f;
    for (size_t t = 12 * beat - start - 2000; t < 12 * beat - start + 2000; ++t)
        if (t != 12 * beat - start)
            worst = std::max(worst, std::abs(out[0][t] - 0.1f));
    CHECK(worst < 0.02f);
}

TEST_CASE("looper latency: the first repeat comes round on the downbeat, attack and all")
{
    // owner, 2026-10-31: a pause before the first repeat. The loop waited for the round trip after the bar line and
    // then played on from that far in, so the first repeat's downbeat lost its attack.
    auto block = countInLooper(4, 1, 1);
    block->setParam(kLooperParamClick, 0.0f);
    block->setParam(kLooperParamLatency, 10.0f); // 480 samples
    press(*block, kLooperParamRecDub);
    constexpr size_t beat = 24000, late = 480;
    // a sharp note on the recorded bar's downbeat (beat 4 from the press), a round trip late; a held tone to the end
    // of the bar, its last round trip arriving after the next downbeat
    std::vector<std::vector<float>> in(1, std::vector<float>(beat * 8 + late, 0.0f));
    for (size_t t = beat * 4; t < in[0].size(); ++t)
        in[0][t] = 0.1f;
    in[0][beat * 4 + late] = 0.6f;
    // up to the next downbeat (beat 8)
    std::vector<std::vector<float>> before(1, std::vector<float>(in[0].begin(), in[0].begin() + beat * 8));
    testing::runBlock(*block, before, 128);
    CHECK(looperStatus(*block).state == LooperState::Recording);
    std::vector<std::vector<float>> after(1, std::vector<float>(in[0].begin() + beat * 8, in[0].end()));
    after[0].resize(beat * 4 + 1000, 0.0f);
    int allocations = 0;
    testing::runBlock(*block, after, 128, &allocations);
    CHECK(allocations == 0);
    CHECK(looperStatus(*block).state == LooperState::Playing);
    // the loop came round exactly on beat 8 with the downbeat (0.6) and played the held tone after it
    CHECK(after[0][0] == doctest::Approx(0.6f + 0.1f).epsilon(0.01)); // and the live tone's last moment
    CHECK(after[0][100] == doctest::Approx(0.1f + 0.1f).epsilon(0.01)); // the loop's tone plus the live one
    // the bar's last round trip, which arrived after the loop came round, is in the loop's end: the tone runs on into
    // the seam at beat 12 with no gap, and the downbeat comes round again on it
    float worst = 0.0f;
    for (size_t t = beat * 4 - 2000; t < beat * 4; ++t)
        worst = std::max(worst, std::abs(after[0][t] - 0.1f));
    CHECK(worst < 0.02f);
    CHECK(after[0][beat * 4] == doctest::Approx(0.6f).epsilon(0.01));
}

TEST_CASE("looper latency: overdubs land where the playback was a round trip earlier")
{
    auto block = make(kLooperBlockDescriptor); // Free mode
    block->setParam(kLooperParamLatency, 10.0f); // 480 samples
    press(*block, kLooperParamRecDub);
    std::vector<std::vector<float>> silence(1, std::vector<float>(24000, 0.0f));
    testing::runBlock(*block, silence);
    press(*block, kLooperParamRecDub); // closed: playing from the start
    press(*block, kLooperParamRecDub); // overdub
    std::vector<std::vector<float>> dub(1, std::vector<float>(24000, 0.0f));
    dub[0][5000] = 0.5f;
    testing::runBlock(*block, dub);
    press(*block, kLooperParamRecDub); // back to playing, at the loop's start again
    std::vector<std::vector<float>> out(1, std::vector<float>(24000, 0.0f));
    testing::runBlock(*block, out);
    CHECK(out[0][4520] == doctest::Approx(0.5f));
    CHECK(std::abs(out[0][5000]) < 1e-6f);
}

TEST_CASE("TapTempo averages the taps and starts over after a pause")
{
    TapTempo taps;
    CHECK(taps.tap(10.0) == 0.0);
    CHECK(taps.tap(10.5) == doctest::Approx(120.0));
    CHECK(taps.tap(11.0) == doctest::Approx(120.0));
    CHECK(taps.tap(11.6) == doctest::Approx(60.0 / (1.6 / 3.0)));
    CHECK(taps.tap(20.0) == 0.0); // a pause: starts over
    CHECK(taps.tap(21.0) == doctest::Approx(60.0));
}

TEST_CASE("looper clicks go to the engine's click bus when it gives one")
{
    auto block = countInLooper(4, 1, 1);
    std::vector<float> click(128, 0.0f);
    std::vector<float> io(128, 0.0f);
    float* channels[1] = { io.data() };
    press(*block, kLooperParamRecDub);
    block->setClickOutput(click.data());
    block->process(channels, 1, 128);
    float peak = 0.0f;
    for (float v : click)
        peak = std::max(peak, std::abs(v));
    CHECK(peak > 0.01f);
    CHECK(testing::rms(io, 0, io.size()) == 0.0);
}

TEST_CASE("harmonizer intervals follow the scale")
{
    // C major (key 0, scale 0): a third above C (60) is E (+4), above D (62) is F (+3), above B (71) is D (+3)
    CHECK(harmonySemitones(60, 0, 0, 2) == 4);
    CHECK(harmonySemitones(62, 0, 0, 2) == 3);
    CHECK(harmonySemitones(71, 0, 0, 2) == 3);
    // a fifth above B in C major is F (a diminished fifth: +6); an octave is 12; a third below E is C (-4)
    CHECK(harmonySemitones(71, 0, 0, 4) == 6);
    CHECK(harmonySemitones(64, 0, 0, 7) == 12);
    CHECK(harmonySemitones(64, 0, 0, -2) == -4);
    CHECK(harmonySemitones(60, 0, 0, -7) == -12);
    // A minor (key 9, scale 1): a third above A is C (+3)
    CHECK(harmonySemitones(69, 9, 1, 2) == 3);
    // a note outside the scale (C# in C major) takes C's interval
    CHECK(harmonySemitones(61, 0, 0, 2) == 4);
}

TEST_CASE("harmonizer adds a diatonic third")
{
    auto block = make(kHarmonizerBlockDescriptor); // C major, a third above
    block->setParam(kHarmParamDry, 0.0f);
    // D (293.66 Hz): a minor third above is F (349.23 Hz)
    auto x = sine(293.66, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(bandAt(x[0], 349.23, 24000, 48000) > 4.0 * bandAt(x[0], 293.66, 24000, 48000));
    // E (329.63 Hz): a minor third above is G (392 Hz)
    auto e = sine(329.63, 0.3f, 48000);
    testing::runBlock(*block, e);
    CHECK(bandAt(e[0], 392.0, 24000, 48000) > 4.0 * bandAt(e[0], 329.63, 24000, 48000));
}

TEST_CASE("filter types, and its sweep")
{
    auto block = make(kFilterBlockDescriptor);
    block->setParam(kFilterParamDepth, 0.0f);
    block->setParam(kFilterParamCutoff, 1000.0f);
    block->setParam(kFilterParamResonance, 0.7071f);
    CHECK(sineGainDb(*block, 100.0) == doctest::Approx(0.0).epsilon(0.05));
    CHECK(sineGainDb(*block, 8000.0) < -30.0);
    block->setParam(kFilterParamType, 2.0f); // high-pass
    CHECK(sineGainDb(*block, 100.0) < -30.0);
    block->setParam(kFilterParamType, 3.0f); // notch
    CHECK(sineGainDb(*block, 1000.0) < -30.0);
    CHECK(std::fabs(sineGainDb(*block, 100.0)) < 0.5);

    // swept low-pass: a high tone comes and goes
    block->setParam(kFilterParamType, 0.0f);
    block->setParam(kFilterParamDepth, 100.0f);
    block->setParam(kFilterParamRate, 2.0f);
    auto x = sine(3000.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    const auto env = envelope(x[0], 480);
    CHECK(*std::max_element(env.begin(), env.end()) > 10.0 * *std::min_element(env.begin(), env.end()));
}

TEST_CASE("filter: Resonance changes the sound, not the loudness, and Type neither")
{
    // a low A's harmonics, falling as a string's do, through the default sweep
    std::vector<std::vector<float>> note(1, std::vector<float>(96000));
    for (size_t i = 0; i < note[0].size(); ++i)
        for (int h = 1; h <= 40; ++h)
            note[0][i] += static_cast<float>(0.03 / h * std::sin(2.0 * M_PI * 110.0 * h * static_cast<double>(i) / kRate + h * h));
    double lowest = 1e9, highest = -1e9;
    for (const float type : { 0.0f, 1.0f })
        for (const float q : { 1.0f, 4.0f, 15.0f })
        {
            auto block = make(kFilterBlockDescriptor);
            block->setParam(kFilterParamType, type);
            block->setParam(kFilterParamResonance, q);
            auto x = note;
            testing::runBlock(*block, x);
            const double db = 20.0 * std::log10(testing::rms(x[0], 0, 96000) / testing::rms(note[0], 0, 96000));
            lowest = std::min(lowest, db);
            highest = std::max(highest, db);
        }
    CAPTURE(lowest);
    CAPTURE(highest);
    CHECK(highest - lowest < 6.0); // was 25
    CHECK(highest < 4.0);
}

TEST_CASE("filter: the resonance sings on quiet notes and doesn't shoot out on loud ones")
{
    auto peakDb = [](float amplitude) {
        auto block = make(kFilterBlockDescriptor);
        block->setParam(kFilterParamDepth, 0.0f);
        block->setParam(kFilterParamCutoff, 800.0f);
        block->setParam(kFilterParamResonance, 15.0f);
        return sineGainDb(*block, 800.0, amplitude);
    };
    CHECK(peakDb(0.001f) > 16.0);
    CHECK(peakDb(0.1f) < 12.0);
    CHECK(peakDb(1.0f) < 3.0);
}

TEST_CASE("filter: jumps are quick at any rate, and nothing clicks")
{
    // a low A and nothing else: whatever is above 5 kHz in the output is a click
    const auto low = sine(110.0, 0.1f, 96000);
    auto clickDb = [&](int param, float before, float after, float shape, float rate) {
        auto block = make(kFilterBlockDescriptor);
        block->setParam(kFilterParamShape, shape);
        block->setParam(kFilterParamRate, rate);
        block->setParam(param, before);
        auto x = low;
        std::vector<std::vector<float>> first { { x[0].begin(), x[0].begin() + 48000 } };
        std::vector<std::vector<float>> second { { x[0].begin() + 48000, x[0].end() } };
        testing::runBlock(*block, first);
        block->setParam(param, after);
        testing::runBlock(*block, second);
        std::copy(first[0].begin(), first[0].end(), x[0].begin());
        std::copy(second[0].begin(), second[0].end(), x[0].begin() + 48000);
        Biquad cut[3];
        float loudest = 0.0f;
        for (size_t i = 0; i < x[0].size(); ++i)
        {
            float v = x[0][i];
            for (Biquad& b : cut)
            {
                if (i == 0)
                    b.setHighPass(kRate, 5000.0);
                v = b.process(v);
            }
            if (i > 4800)
                loudest = std::max(loudest, std::fabs(v));
        }
        return 20.0 * std::log10(std::max(1e-9f, loudest));
    };
    for (const float shape : { 2.0f, 3.0f, 4.0f, 5.0f })
    {
        CAPTURE(shape);
        CHECK(clickDb(kFilterParamRate, 4.0f, 4.0f, shape, 4.0f) < -90.0); // Saw Down was at -51
    }
    CHECK(clickDb(kFilterParamType, 0.0f, 2.0f, 0.0f, 1.0f) < -90.0);
    CHECK(clickDb(kFilterParamResonance, 1.0f, 15.0f, 0.0f, 1.0f) < -90.0);

    // Square at one cycle in five seconds: from open to shut in a few milliseconds (it took 390)
    auto block = make(kFilterBlockDescriptor);
    block->setParam(kFilterParamShape, 4.0f);
    block->setParam(kFilterParamRate, 0.2f);
    block->setParam(kFilterParamResonance, 0.7071f);
    auto x = sine(3000.0, 0.1f, 144000);
    testing::runBlock(*block, x);
    const double open = testing::rms(x[0], 96000, 119000), shut = testing::rms(x[0], 121000, 144000);
    CHECK(open > 5.0 * shut);
    CHECK(testing::rms(x[0], 119000, 119900) > 0.9 * open);
    CHECK(testing::rms(x[0], 120480, 120960) < 1.2 * shut);
}

TEST_CASE("the resonant filter against the analog one, and against abuse")
{
    // a whisper, where the diodes don't conduct: the analog prototype's low, band and high-pass
    for (const double q : { 0.7071, 4.0, 15.0 })
        for (const double ratio : { 0.5, 1.0, 2.0 })
        {
            CAPTURE(q);
            CAPTURE(ratio);
            ResonantFilter filter;
            filter.set(kRate, 800.0, static_cast<float>(1.0 / q));
            ResonantFilter::History history;
            std::vector<float> out[3];
            for (int i = 0; i < 48000; ++i)
            {
                const auto y = filter.process(
                    0.0005f * static_cast<float>(std::sin(2.0 * M_PI * 800.0 * ratio * i / kRate)), history);
                out[0].push_back(y.low);
                out[1].push_back(y.band);
                out[2].push_back(y.high);
            }
            const std::complex<double> s(0.0, ratio), d = s * s + s / q + 1.0;
            const std::complex<double> analog[] = { 1.0 / d, s / d, s * s / d };
            for (int k = 0; k < 3; ++k)
                CHECK(std::fabs(20.0 * std::log10(testing::rms(out[k], 24000, 48000) * std::sqrt(2.0) / 0.0005
                                                  / std::abs(analog[k]))) < 0.2);
        }

    // noise 20 dB over full scale, the cutoff and Q elsewhere every sample: bounded, and quiet after
    ResonantFilter filter;
    ResonantFilter::History history;
    const auto hits = noise(96000);
    float highest = 0.0f;
    for (size_t i = 2; i < hits[0].size(); ++i)
    {
        const float where = 2.0f * std::fabs(hits[0][i - 1]), sharp = 2.0f * std::fabs(hits[0][i - 2]);
        filter.set(kRate, 20.0 * std::pow(900.0, where), 1.0f / (0.5f + 14.5f * sharp));
        const float in = std::clamp(10.0f * hits[0][i], -10.0f, 10.0f);
        const auto y = filter.process(in, history);
        highest = std::max({ highest, std::fabs(y.low), std::fabs(y.band), std::fabs(y.high) });
    }
    CHECK(highest < 100.0f);
    filter.set(kRate, 200.0, 1.0f / 15.0f);
    float last = 1.0f;
    for (int i = 0; i < 96000; ++i)
        last = filter.process(0.0f, history).low;
    CHECK(std::fabs(last) < 1e-5f);
}

TEST_CASE("pitch shifting a single note puts it on the shifted harmonics")
{
    // a guitar-like note with six harmonics, a fifth up. The fixed Window's splices spread each harmonic a little
    // (owner, 2026-12-20: that sounded more consistent than splices fitted to the note), but it lands on the shifted
    // ones, at the input's level
    for (const double hz : { 82.4, 196.0, 329.6 })
    {
        CAPTURE(hz);
        auto block = make(kPitchShifterBlockDescriptor);
        block->setParam(kPitchParamShift1, 7.0f);
        block->setParam(kPitchParamDry, 0.0f);
        std::vector<std::vector<float>> x(1, std::vector<float>(96000));
        for (size_t i = 0; i < x[0].size(); ++i)
        {
            double v = 0.0;
            for (int h = 1; h <= 6; ++h)
                v += 0.15 / h * std::sin(2.0 * M_PI * hz * h * static_cast<double>(i) / kRate + h);
            x[0][i] = static_cast<float>(v);
        }
        const double inputRms = testing::rms(x[0], 48000, 96000);
        testing::runBlock(*block, x);
        CHECK(testing::rms(x[0], 48000, 96000) == doctest::Approx(inputRms).epsilon(0.15));
        double shifted = 0.0, original = 0.0;
        for (int h = 1; h <= 2; ++h) // not 3: the original's third is the fifth's second
        {
            shifted += bandAt(x[0], hz * std::exp2(7.0 / 12.0) * h, 48000, 96000);
            original += bandAt(x[0], hz * h, 48000, 96000);
        }
        CHECK(shifted > 4.0 * original);
    }
}

TEST_CASE("poly octave shifts chords too")
{
    // an open E chord, an octave down, at the original level: the low E's sub octave (41 Hz, nothing in the input)
    // is there, as loud as the chord's other partials
    const double notes[] = { 82.41, 123.47, 164.81, 207.65, 246.94, 329.63 };
    auto block = make(kPolyOctaveBlockDescriptor);
    block->setParam(kPolyOctParamDry, 0.0f);
    block->setParam(kPolyOctParamSub1, 100.0f);
    std::vector<std::vector<float>> x(1, std::vector<float>(96000));
    for (size_t i = 0; i < x[0].size(); ++i)
    {
        double v = 0.0;
        for (const double hz : notes)
            for (int h = 1; h <= 4; ++h)
                v += 0.1 / h * std::sin(2.0 * M_PI * hz * h * static_cast<double>(i) / kRate + h);
        x[0][i] = static_cast<float>(v);
    }
    const double inputRms = testing::rms(x[0], 48000, 96000);
    const double inputSub = bandAt(x[0], 41.2, 48000, 96000);
    testing::runBlock(*block, x);
    CHECK(testing::rms(x[0], 48000, 96000) == doctest::Approx(inputRms).epsilon(0.1));
    const double sub = bandAt(x[0], 41.2, 48000, 96000);
    CHECK(sub > 10.0 * inputSub);
    CHECK(sub > 0.5 * bandAt(x[0], 61.7, 48000, 96000)); // the B's sub octave
}

namespace {

// x through one voice of the chord shifter, in place
void chordShifted(std::vector<float>& x, double ratio)
{
    ChordShifter<1> shifter;
    shifter.prepare(kRate);
    for (size_t start = 0; start < x.size(); start += 32)
    {
        const auto n = static_cast<uint32_t>(std::min<size_t>(32, x.size() - start));
        const float* const io[1] = { x.data() + start };
        shifter.set(0, ratio);
        shifter.run(io, 1, 0, n);
        for (uint32_t k = 0; k < n; ++k)
            x[start + k] = shifter.out(0, 0, k);
    }
}

} // namespace

TEST_CASE("pitch blocks shift with the chord shifter")
{
    // a Pitch Shifter's one voice is exactly a ChordShifter's at its ratio (2026-12-25; a CapoShifter's before, and
    // before 2026-12-20 a delay line's, which warbled)
    auto block = make(kPitchShifterBlockDescriptor);
    block->setParam(kPitchParamShift1, -1.0f);
    block->setParam(kPitchParamDry, 0.0f);
    std::vector<std::vector<float>> x(1, std::vector<float>(48000));
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> noise(-0.05f, 0.05f);
    for (size_t i = 0; i < x[0].size(); ++i)
    {
        // a note that changes pitch halfway, with some noise
        const double hz = i < 24000 ? 110.0 : 196.0;
        x[0][i] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate)) + noise(rng);
    }
    std::vector<float> expected = x[0];
    testing::runBlock(*block, x);

    chordShifted(expected, std::exp2(-1.0 / 12.0));
    double maxError = 0.0;
    for (size_t i = 0; i < expected.size(); ++i)
        maxError = std::max(maxError, static_cast<double>(std::abs(x[0][i] - expected[i])));
    CHECK(maxError < 1e-5);

    // so is an Auto Whammy's at the toe of Scream (two octaves up, no ring modulator, no dry note), even though its
    // pedal moves every sample: the shift follows it a chunk at a time
    auto laser = make(kLaserWhammyBlockDescriptor);
    laser->setParam(kLaserWhammyParamMode, static_cast<float>(laserModeIndex("Scream")));
    laser->setParam(kLaserWhammyParamSource, static_cast<float>(kLaserSourcePedal)); // Pedal
    laser->setParam(kLaserWhammyParamPosition, 100.0f);
    std::vector<std::vector<float>> y(1, std::vector<float>(48000));
    for (size_t i = 0; i < y[0].size(); ++i)
        y[0][i] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * 196.0 * static_cast<double>(i) / kRate)) + noise(rng);
    std::vector<float> up = y[0];
    testing::runBlock(*laser, y);
    chordShifted(up, 4.0);
    double laserError = 0.0;
    for (size_t i = 0; i < up.size(); ++i)
        laserError = std::max(laserError, static_cast<double>(std::abs(y[0][i] - up[i])));
    CHECK(laserError < 1e-5);
}

TEST_CASE("the capo-shifter pitch blocks report no latency and hide the Window")
{
    // every block that shifts the guitar live (decisions log 44)
    for (const BlockDescriptor* type :
         { &kPitchShifterBlockDescriptor, &kWhammyBlockDescriptor, &kPolyOctaveBlockDescriptor,
           &kDetuneBlockDescriptor, &kLaserWhammyBlockDescriptor, &kHarmonizerBlockDescriptor,
           &kArpeggiatorBlockDescriptor, &kFeedbackBlockDescriptor })
    {
        CAPTURE(type->typeId);
        auto block = make(*type);
        CHECK(block->latency() == 0);
        for (int p = 0; p < type->numParams; ++p)
            if (std::string(type->params[p].name) == "Window")
                CHECK(type->params[p].retired);
    }
    // the Pitch Shifter's Tone and the Harmonizer's Track keep their slots after the retired Window
    CHECK(std::string(kPitchShifterBlockDescriptor.params[kPitchParamTone].name) == "Tone");
    CHECK(std::string(kHarmonizerBlockDescriptor.params[kHarmParamTrack].name) == "Track");
    CHECK(kHarmonizerBlockDescriptor.params[kHarmParamWindow].retired);
}

TEST_CASE("whammy at the heel passes the guitar straight through, and dives three octaves at the toe")
{
    auto block = make(kWhammyBlockDescriptor);
    auto x = sine(440.0, 0.3f, 48000);
    const auto input = x;
    testing::runBlock(*block, x);
    for (size_t i = 0; i < x[0].size(); ++i)
        REQUIRE(x[0][i] == input[0][i]);

    auto dive = make(kWhammyBlockDescriptor);
    dive->setParam(kWhammyParamInterval, 10.0f); // Dive
    dive->setParam(kWhammyParamPosition, 100.0f);
    auto y = sine(880.0, 0.3f, 48000);
    testing::runBlock(*dive, y);
    CHECK(bandAt(y[0], 110.0, 24000, 48000) > 4.0 * bandAt(y[0], 880.0, 24000, 48000));
}

TEST_CASE("auto whammy's Zap reaches three octaves up on the capo's shifter")
{
    // the capo's shifter took ratios up to 4 until the Auto Whammy moved to it (2026-12-20); Zap's toe is +36
    auto block = make(kLaserWhammyBlockDescriptor);
    block->setParam(kLaserWhammyParamMode, static_cast<float>(laserModeIndex("Zap")));
    block->setParam(kLaserWhammyParamSource, static_cast<float>(kLaserSourcePedal)); // Pedal
    block->setParam(kLaserWhammyParamPosition, 100.0f);
    block->setParam(kLaserWhammyParamMix, 100.0f);
    auto x = sine(220.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(bandAt(x[0], 1760.0, 24000, 48000) > 4.0 * bandAt(x[0], 880.0, 24000, 48000));
}

TEST_CASE("pitch blocks shift by their interval")
{
    for (const float shift : { 12.0f, -12.0f, 7.0f })
    {
        CAPTURE(shift);
        auto block = make(kPitchShifterBlockDescriptor);
        block->setParam(kPitchParamShift1, shift);
        block->setParam(kPitchParamDry, 0.0f);
        auto x = sine(440.0, 0.3f, 48000);
        testing::runBlock(*block, x);
        const double target = 440.0 * std::exp2(shift / 12.0);
        CHECK(bandAt(x[0], target, 24000, 48000) > 4.0 * bandAt(x[0], 440.0, 24000, 48000));
    }
    auto octave = make(kPolyOctaveBlockDescriptor);
    octave->setParam(kPolyOctParamDry, 0.0f);
    octave->setParam(kPolyOctParamSub1, 100.0f);
    auto x = sine(440.0, 0.3f, 48000);
    testing::runBlock(*octave, x);
    CHECK(bandAt(x[0], 220.0, 24000, 48000) > 4.0 * bandAt(x[0], 440.0, 24000, 48000));
}

TEST_CASE("the pitch blocks have no Sync control")
{
    for (const BlockDescriptor* type : { &kPitchShifterBlockDescriptor, &kWhammyBlockDescriptor,
                                         &kPolyOctaveBlockDescriptor, &kDetuneBlockDescriptor })
    {
        CAPTURE(type->typeId);
        for (int p = 0; p < type->numParams; ++p)
            CHECK(std::string(type->params[p].name) != "Sync");
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Pitch tracking on plucked strings

namespace {

// A Karplus-Strong pluck (picked at a fifth of the string). Its true pitch is rate / (length + 0.5).
std::vector<float> pluck(double nominalHz, size_t length, uint32_t seed, double* trueHz)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    const auto period = static_cast<size_t>(std::lround(kRate / nominalHz));
    *trueHz = kRate / (static_cast<double>(period) + 0.5);
    std::vector<float> string(period);
    for (float& v : string)
        v = noise(rng);
    const size_t pick = period / 5;
    std::vector<float> picked(period);
    for (size_t i = 0; i < period; ++i)
        picked[i] = string[i] - string[(i + period - pick) % period];
    std::vector<float> out(length);
    size_t p = 0;
    float previous = 0.0f;
    for (size_t i = 0; i < length; ++i)
    {
        const float v = picked[p];
        picked[p] = 0.996f * 0.5f * (v + previous);
        previous = v;
        p = (p + 1) % period;
        out[i] = 0.3f * v;
    }
    return out;
}

} // namespace

TEST_CASE("pitch tracker follows plucked strings to a fraction of a cent")
{
    for (const double nominal : { 82.41, 110.0, 146.83, 196.0, 246.94, 329.63, 659.26 })
    {
        double hz = 0.0;
        const auto x = pluck(nominal, 48000, static_cast<uint32_t>(nominal), &hz);
        CAPTURE(hz);
        PitchTracker tracker;
        tracker.prepare(kRate);
        int found = -1;
        double worst = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            tracker.process(x[i]);
            const double cents = tracker.hz() > 0.0 ? 1200.0 * std::log2(tracker.hz() / hz) : 1e9;
            if (found < 0 && std::fabs(cents) < 10.0)
                found = static_cast<int>(i);
            if (i > 4800 && tracker.sounding())
                worst = std::max(worst, std::fabs(cents));
        }
        CHECK(found >= 0);
        CHECK(found < 1500); // within about 30 ms
        CHECK(worst < 1.0);
    }
}

TEST_CASE("synth plays the plucked note")
{
    double hz = 0.0;
    auto x = std::vector<std::vector<float>>(1, pluck(110.0, 24000, 3, &hz));
    auto block = make(kSynthBlockDescriptor);
    block->setParam(kSynthParamWave, static_cast<float>(SynthWave::Square));
    block->setParam(kSynthParamCutoff, 8000.0f);
    block->setParam(kSynthParamResonance, 0.7f);
    testing::runBlock(*block, x);
    const double fundamental = toneAt(x[0], hz, 4800, 14400);
    CHECK(fundamental > 3.0 * toneAt(x[0], 2.0 * hz, 4800, 14400));
    CHECK(toneAt(x[0], 3.0 * hz, 4800, 14400) > 0.2 * fundamental); // a square's third harmonic
}

TEST_CASE("rate sync goes down to four bars")
{
    CHECK(std::string(rateNoteName(rateNoteIndex(0.0f))) == "4 bars");
    CHECK(rateNoteHz(rateNoteIndex(0.0f), 120.0) == doctest::Approx(0.125));
    CHECK(std::string(rateNoteName(rateNoteIndex(1.0f))) == "1/32");
    CHECK(rateNoteHz(rateNoteIndex(1.0f), 120.0) == doctest::Approx(16.0));
}

TEST_CASE("synced tremolo locks to the song position")
{
    auto block = make(kTremoloBlockDescriptor);
    const ParamSpec& rate = kTremoloBlockDescriptor.params[kTremParamRate];
    float n = 0.0f;
    while (std::string(rateNoteName(rateNoteIndex(n))) != "1/4")
        n += 0.01f;
    block->setParam(kTremParamRate, rate.toValue(n));
    block->setParam(kTremParamSync, 1.0f);
    block->setParam(kTremParamDepth, 100.0f);
    block->setTempo(120.0);
    // the song starts 0.3 beats in; feed the position before each buffer, as the engine does
    auto x = sine(3000.0, 0.5f, 48000);
    const double beatsPerSample = 120.0 / 60.0 / kRate;
    for (size_t t = 0; t < x[0].size(); t += 128)
    {
        block->setSongPosition(0.3 + static_cast<double>(t) * beatsPerSample);
        float* io[1] = { x[0].data() + t };
        block->process(io, 1, 128);
    }
    // loudest on the beats: beat 1 is at (1 - 0.3) beats = 0.35 s = sample 16800, then every 24000
    const auto env = envelope(x[0], 240);
    const size_t peak = std::max_element(env.begin() + 40, env.begin() + 140) - env.begin(); // 0.2..0.7 s
    CHECK(std::abs(static_cast<int>(peak * 240 + 120) - 16800) < 480);
}

TEST_CASE("new delays and reverbs sit behind the guitar, all about as loud as the owner's presets have them")
{
    // (owner, 2026-12-25: "a little too drowning"; his presets have the Delay's Mix at 8% and the Reverb's at 16%)
    CHECK(kDelayBlockDescriptor.params[kDelayParamMix].def == 8.0f);
    CHECK(kReverbBlockDescriptor.params[kReverbParamMix].def == 16.0f);

    // an arpeggio through an amp, as these pedals mostly come after one, with room for the tail
    const guitar::Performance playing = guitar::perform(guitar::ringingArpeggio(), 8.0);
    std::vector<float> dry = guitar::throughAmp(playing.signal);
    dry.resize(dry.size() + 3 * 48000);
    const auto wetDb = [&](const char* typeId) {
        const BlockDescriptor* type = BlockRegistry::builtin().find(typeId);
        REQUIRE(type);
        auto block = testing::createWithDefaults(*type, 48000.0);
        if (type == &kDuckingDelayBlockDescriptor)
            block->setParam(kDuckParamDuck, 0.0f); // its echoes as they are between phrases
        std::vector<std::vector<float>> signal { dry, dry };
        testing::runBlock(*block, signal);
        for (std::vector<float>& channel : signal)
            for (size_t i = 0; i < dry.size(); ++i)
                channel[i] -= dry[i]; // (the dry side is at full level up to a Mix of 50%)
        const double l = testing::rms(signal[0], 0, dry.size()), r = testing::rms(signal[1], 0, dry.size());
        return 20.0 * std::log10(std::sqrt((l * l + r * r) / 2.0) / testing::rms(dry, 0, dry.size()));
    };
    const double reverb = wetDb("reverb"), delay = wetDb("delay");
    for (const char* typeId : { "reverb.spring", "shimmer", "bloomreverb", "gatedreverb", "reversereverb" })
    {
        CAPTURE(std::string(typeId));
        CHECK(std::abs(wetDb(typeId) - reverb) < 6.0); // (the gated one, its tail cut off, is that much less in all)
    }
    for (const char* typeId : { "doppelganger", "tapeecho", "analogdelay", "duckdelay", "reversedelay", "pitchdelay", "graincloud", "bouncedelay", "patterndelay" })
    {
        CAPTURE(std::string(typeId));
        CHECK(std::abs(wetDb(typeId) - delay) < 4.5);
    }
}

TEST_CASE("looper: an overdub at half speed comes back as loud as it was played")
{
    for (const bool half : { false, true })
    {
        CAPTURE(half);
        auto block = make(kLooperBlockDescriptor);
        block->setParam(kLooperParamLatency, 0.0f);
        // a silent loop of half a second, then a tone over one time round it, and it played back
        press(*block, kLooperParamRecDub);
        std::vector<std::vector<float>> silence(1, std::vector<float>(24000, 0.0f));
        testing::runBlock(*block, silence);
        press(*block, kLooperParamRecDub);
        if (half)
            press(*block, kLooperParamHalf), block->setParam(kLooperParamHalf, 1.0f);
        press(*block, kLooperParamRecDub);
        const int around = half ? 48000 : 24000;
        auto dub = sine(220.0, 0.3f, around);
        testing::runBlock(*block, dub);
        press(*block, kLooperParamRecDub);
        std::vector<std::vector<float>> out(1, std::vector<float>(static_cast<size_t>(around), 0.0f));
        testing::runBlock(*block, out);
        CHECK(testing::rms(out[0], 1000, static_cast<size_t>(around) - 1000) == doctest::Approx(0.3 / std::sqrt(2.0)).epsilon(0.03));
    }
}
