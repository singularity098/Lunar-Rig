// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Wah and the Auto Wah against a real wah pedal's circuit (dsp/WahCircuit.hpp; docs/Architecture.md 4.11, "The Wah
// pedals against the real ones"); more on both in PedalTests.cpp

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/WahBlocks.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <random>
#include <vector>

using namespace lunarrig;

namespace {

std::vector<float> sine(double hz, double amplitude, size_t length, double rate = 48000.0)
{
    std::vector<float> x(length);
    for (size_t i = 0; i < length; ++i)
        x[i] = static_cast<float>(amplitude * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / rate));
    return x;
}

// How much of `hz` is in x from sample `from` on (amplitude; Hann window)
double toneAt(const std::vector<float>& x, double hz, size_t from, double rate = 48000.0)
{
    std::complex<double> sum = 0.0;
    double weight = 0.0;
    for (size_t i = from; i < x.size(); ++i)
    {
        const double t = static_cast<double>(i - from) / static_cast<double>(x.size() - from);
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * t);
        sum += w * x[i] * std::exp(std::complex<double>(0.0, -2.0 * M_PI * hz * static_cast<double>(i) / rate));
        weight += w;
    }
    return 2.0 * std::abs(sum) / weight;
}

std::unique_ptr<Block> wah(WahType type, float position, double rate = 48000.0)
{
    auto block = testing::createWithDefaults(kWahBlockDescriptor, rate);
    block->setParam(kWahParamType, static_cast<float>(type));
    block->setParam(kWahParamPosition, position);
    return block;
}

// The response to something quiet, in dB, at `hz`
struct Response {
    std::vector<float> h;
    double rate;

    Response(Block& block, double sampleRate) : rate(sampleRate)
    {
        std::vector<std::vector<float>> x(1, std::vector<float>(static_cast<size_t>(sampleRate / 4)));
        x[0][0] = 0.001f;
        testing::runBlock(block, x);
        h = x[0];
    }
    double at(double hz) const
    {
        std::complex<double> sum = 0.0;
        const std::complex<double> step = std::exp(std::complex<double>(0.0, -2.0 * M_PI * hz / rate));
        std::complex<double> turn = 1.0;
        for (const float v : h)
        {
            sum += static_cast<double>(v) * turn;
            turn *= step;
        }
        return 20.0 * std::log10(std::abs(sum) / 0.001);
    }
};

struct Peak {
    double hz, db, q;
};

Peak peakOf(const Response& r)
{
    constexpr double kStep = 1.01;
    Peak p { 0.0, -200.0, 0.0 };
    for (double f = 100.0; f < 5000.0; f *= kStep)
        if (const double db = r.at(f); db > p.db)
            p = { f, db, 0.0 };
    double below = p.hz, above = p.hz;
    while (r.at(below) > p.db - 3.0)
        below /= kStep;
    while (r.at(above) > p.db - 3.0)
        above *= kStep;
    p.q = p.hz / (above - below);
    return p;
}

} // namespace

TEST_CASE("wah: sweeps like a Cry Baby, sharp at the heel and broad at the toe, at any sample rate")
{
    // J. O. Smith's fit to a real one: 450 Hz with Q 8 at the heel, 2.2 kHz with Q 2 at the toe
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        const Peak heel = peakOf(Response(*wah(WahType::Classic, 0.0f, rate), rate));
        const Peak middle = peakOf(Response(*wah(WahType::Classic, 50.0f, rate), rate));
        const Peak toe = peakOf(Response(*wah(WahType::Classic, 100.0f, rate), rate));
        CHECK(heel.hz == doctest::Approx(400.0).epsilon(0.03));
        CHECK(middle.hz == doctest::Approx(938.0).epsilon(0.03));
        CHECK(toe.hz == doctest::Approx(2200.0).epsilon(0.03));
        CHECK(heel.q == doctest::Approx(7.5).epsilon(0.2));
        CHECK(middle.q == doctest::Approx(4.2).epsilon(0.2));
        CHECK(toe.q == doctest::Approx(2.1).epsilon(0.2));
    }
}

TEST_CASE("wah: the lows thin out and the highs stay, as the circuit's solved response has them")
{
    // against the peak; the figures are a nodal analysis of the pedal's schematic
    const Response toe(*wah(WahType::Classic, 100.0f), 48000.0);
    const double peak = peakOf(toe).db;
    CHECK(toe.at(82.0) - peak == doctest::Approx(-29.1).epsilon(0.07));
    CHECK(toe.at(500.0) - peak == doctest::Approx(-17.3).epsilon(0.07));
    CHECK(toe.at(8000.0) - peak == doctest::Approx(-15.0).epsilon(0.07));
}

TEST_CASE("wah: Resonance goes from half to twice as sharp")
{
    auto q = [](float resonance) {
        auto block = wah(WahType::Classic, 50.0f);
        block->setParam(kWahParamResonance, resonance);
        return peakOf(Response(*block, 48000.0)).q;
    };
    const double own = q(50.0f);
    CHECK(q(0.0f) < 0.65 * own);
    CHECK(q(100.0f) > 1.6 * own);
}

TEST_CASE("wah: Bass sweeps lower and lets the fundamentals through wherever the pedal is")
{
    CHECK(peakOf(Response(*wah(WahType::Bass, 0.0f), 48000.0)).hz == doctest::Approx(185.0).epsilon(0.08));
    for (const float position : { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f })
    {
        CAPTURE(position);
        const Response bass(*wah(WahType::Bass, position), 48000.0);
        for (const double hz : { 31.0, 41.0, 55.0, 82.0, 98.0 })
            CHECK(std::fabs(bass.at(hz)) < 1.5);
    }
    CHECK(Response(*wah(WahType::Classic, 100.0f), 48000.0).at(41.0) < -15.0);
}

TEST_CASE("wah: the transistor warms a hard note and leaves a soft one clean")
{
    auto second = [](double amplitude, int harmonic) {
        auto block = wah(WahType::Classic, 50.0f);
        std::vector<std::vector<float>> x { sine(938.0, amplitude, 48000) };
        testing::runBlock(*block, x);
        return toneAt(x[0], 938.0 * harmonic, 24000) / toneAt(x[0], 938.0, 24000);
    };
    CHECK(second(0.1, 2) > 0.003);
    CHECK(second(0.1, 2) < 0.04);
    CHECK(second(0.1, 2) > second(0.1, 3)); // even first
    CHECK(second(0.005, 2) < 0.001);
}

TEST_CASE("wah: whatever goes in, it stays bounded, and is itself again right after")
{
    auto block = wah(WahType::Wide, 0.0f);
    block->setParam(kWahParamResonance, 100.0f);
    std::mt19937 random(1);
    std::uniform_real_distribution<float> any(-20.0f, 20.0f);
    for (int k = 0; k < 40; ++k)
    {
        block->setParam(kWahParamPosition, k % 2 == 0 ? 100.0f : 0.0f);
        std::vector<std::vector<float>> x(2, std::vector<float>(1200));
        for (auto& ch : x)
            for (float& v : ch)
                v = any(random);
        testing::runBlock(*block, x);
        for (const auto& ch : x)
            for (const float v : ch)
                REQUIRE(std::fabs(v) < 60.0f);
    }
    block->setParam(kWahParamPosition, 50.0f);
    std::vector<std::vector<float>> after { sine(900.0, 0.01, 48000) }, fresh = after;
    testing::runBlock(*block, after);
    auto other = wah(WahType::Wide, 50.0f);
    other->setParam(kWahParamResonance, 100.0f);
    testing::runBlock(*other, fresh);
    CHECK(testing::rms(after[0], 24000, 48000) == doctest::Approx(testing::rms(fresh[0], 24000, 48000)).epsilon(0.01));
}

TEST_CASE("wah and auto wah: switching over a held note doesn't click")
{
    // the most above 6 kHz (what's left after three differences) in the 100 ms after the switch, against the note
    auto click = [](const BlockDescriptor& type, int param, float from, float to) {
        auto block = testing::createWithDefaults(type, 48000.0);
        block->setParam(param, from);
        std::vector<std::vector<float>> before { sine(110.0, 0.1, 24000) }, after { std::vector<float>(4800) };
        for (size_t i = 0; i < 4800; ++i)
            after[0][i] = static_cast<float>(0.1 * std::sin(2.0 * M_PI * 110.0 * static_cast<double>(24000 + i) / 48000.0));
        testing::runBlock(*block, before);
        block->setParam(param, to);
        testing::runBlock(*block, after);
        double worst = 0.0, note = 0.0;
        const auto& y = after[0];
        for (size_t i = 3; i < y.size(); ++i)
            worst = std::max(worst, std::fabs(static_cast<double>(y[i]) - 3.0 * y[i - 1] + 3.0 * y[i - 2] - y[i - 3]));
        for (const float v : before[0])
            note = std::max(note, std::fabs(static_cast<double>(v)));
        return 20.0 * std::log10(worst / note);
    };
    CHECK(click(kWahBlockDescriptor, kWahParamType, 0.0f, 3.0f) < -60.0);
    CHECK(click(kWahBlockDescriptor, kWahParamType, 1.0f, 2.0f) < -60.0);
    CHECK(click(kAutoWahBlockDescriptor, kAutoWahParamFilter, 0.0f, 1.0f) < -60.0);
    CHECK(click(kAutoWahBlockDescriptor, kAutoWahParamFilter, 0.0f, 2.0f) < -60.0);
    CHECK(click(kAutoWahBlockDescriptor, kAutoWahParamType, 0.0f, 4.0f) < -60.0);
    CHECK(click(kAutoWahBlockDescriptor, kAutoWahParamDirection, 0.0f, 1.0f) < -40.0);
}

TEST_CASE("auto wah: a guitar straight into an interface opens it, a dying note closes it, and Decay is how long that takes")
{
    auto block = testing::createWithDefaults(kAutoWahBlockDescriptor, 48000.0);
    auto settle = [&](double amplitude) {
        std::vector<std::vector<float>> x { sine(110.0, amplitude, 48000) };
        testing::runBlock(*block, x);
        return block->meter();
    };
    CHECK(settle(0.1) > 0.85f);   // -20 dBFS
    CHECK(settle(0.03) > 0.3f);
    CHECK(settle(0.03) < 0.75f);
    CHECK(settle(0.01) < 0.02f);  // -40: closed, though the note still rings
    for (const float decay : { 60.0f, 150.0f, 500.0f })
    {
        CAPTURE(decay);
        block->setParam(kAutoWahParamDecay, decay);
        const float open = settle(0.1);
        int ms = 0;
        for (; ms < 2000 && block->meter() > 0.5f * open; ++ms)
        {
            std::vector<std::vector<float>> silence(1, std::vector<float>(48));
            testing::runBlock(*block, silence);
        }
        CHECK(ms > 0.6 * decay);
        CHECK(ms < 1.3 * decay);
    }
}

TEST_CASE("auto wah: a low note doesn't make the filter flutter, and stereo that's out of phase still moves it")
{
    auto block = testing::createWithDefaults(kAutoWahBlockDescriptor, 48000.0);
    block->setParam(kAutoWahParamDecay, 50.0f);
    std::vector<std::vector<float>> x { sine(82.4, 0.05, 48000), sine(82.4, -0.05, 48000) };
    float low = 1.0f, high = 0.0f;
    for (size_t t = 0; t < 48000; t += 64)
    {
        float* io[2] = { x[0].data() + t, x[1].data() + t };
        block->process(io, 2, 64);
        if (t > 24000)
        {
            low = std::min(low, block->meter());
            high = std::max(high, block->meter());
        }
    }
    CHECK(high > 0.5f);
    CHECK(high - low < 0.03f);
}

TEST_CASE("auto wah: half dry, the highs don't cancel")
{
    auto block = testing::createWithDefaults(kAutoWahBlockDescriptor, 48000.0);
    block->setParam(kAutoWahParamSource, static_cast<float>(AutoWahSource::Pedal));
    block->setParam(kAutoWahParamMix, 50.0f);
    for (const float position : { 0.0f, 100.0f })
    {
        CAPTURE(position);
        block->setParam(kAutoWahParamPosition, position);
        const Response half(*block, 48000.0);
        for (const double hz : { 4000.0, 6000.0, 9000.0, 12000.0 })
            CHECK(half.at(hz) > -8.0); // the dry half alone is -6
    }
}

TEST_CASE("auto wah: Low above High sweeps downwards, and the same as High stands still")
{
    auto block = testing::createWithDefaults(kAutoWahBlockDescriptor, 48000.0);
    block->setParam(kAutoWahParamSource, static_cast<float>(AutoWahSource::Pedal));
    block->setParam(kAutoWahParamLow, 1500.0f);
    block->setParam(kAutoWahParamHigh, 500.0f);
    block->setParam(kAutoWahParamPosition, 0.0f);
    CHECK(peakOf(Response(*block, 48000.0)).hz == doctest::Approx(1500.0).epsilon(0.04));
    block->setParam(kAutoWahParamPosition, 100.0f);
    std::vector<std::vector<float>> settle(1, std::vector<float>(24000));
    testing::runBlock(*block, settle);
    CHECK(peakOf(Response(*block, 48000.0)).hz == doctest::Approx(500.0).epsilon(0.04));
    block->setParam(kAutoWahParamLow, 500.0f);
    block->setParam(kAutoWahParamSource, static_cast<float>(AutoWahSource::Envelope));
    std::vector<std::vector<float>> x { sine(200.0, 0.1, 24000) };
    testing::runBlock(*block, x);
    for (const float v : x[0])
        REQUIRE(std::isfinite(v));
}
