// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Enhancer against what it's made after: the BBE's bands and their delays, the exciter's harmonics

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/EnhancerBlock.hpp"

#include <cmath>
#include <complex>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
using Signal = std::vector<std::vector<float>>;

Signal sine(double hz, float level, size_t length = 48000)
{
    Signal x(1, std::vector<float>(length));
    for (size_t i = 0; i < length; ++i)
        x[0][i] = level * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
    return x;
}

// One frequency over the second half (a Hann window)
std::complex<double> toneAt(const std::vector<float>& x, double hz)
{
    std::complex<double> sum = 0.0;
    const size_t from = x.size() / 2;
    const double n = static_cast<double>(x.size() - from);
    for (size_t i = from; i < x.size(); ++i)
        sum += (0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - from) / n)) * x[i]
               * std::polar(1.0, -2.0 * M_PI * hz * static_cast<double>(i) / kRate);
    return sum * 4.0 / n;
}

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

std::unique_ptr<Block> make(float lowContour, float process, float harmonics)
{
    auto block = testing::createWithDefaults(kEnhancerBlockDescriptor, kRate);
    block->setParam(kEnhancerParamLowContour, lowContour);
    block->setParam(kEnhancerParamProcess, process);
    block->setParam(kEnhancerParamHarmonics, harmonics);
    block->setParam(kEnhancerParamLevel, 0.0f);
    return block;
}

// Out against in, at one frequency
std::complex<double> respond(Block& block, double hz, float level = 0.05f)
{
    Signal x = sine(hz, level);
    const std::complex<double> in = toneAt(x[0], hz);
    block.reset();
    testing::runBlock(block, x);
    return toneAt(x[0], hz) / in;
}

} // namespace

TEST_CASE("enhancer: with nothing turned up it changes no level, and the lows come 2.4 ms after the highs")
{
    auto block = make(0.0f, 0.0f, 0.0f);
    for (const double hz : { 31.0, 82.0, 250.0, 900.0, 3000.0, 10000.0 })
    {
        CAPTURE(hz);
        CHECK(std::fabs(db(std::abs(respond(*block, hz)))) < 0.05);
    }
    // the delay, from how the phase turns between two pitches near each other
    const auto late = [&](double hz) {
        return -std::arg(respond(*block, hz * 1.02) / respond(*block, hz)) / (2.0 * M_PI * hz * 0.02) * 1000.0;
    };
    CHECK(late(35.0) == doctest::Approx(2.3).epsilon(0.05));
    CHECK(late(424.0) == doctest::Approx(0.47).epsilon(0.1));
    CHECK(late(8000.0) < 0.02);
}

TEST_CASE("enhancer: Low Contour turns up the lows, Process the highs, more of them where there are few")
{
    auto low = make(100.0f, 0.0f, 0.0f);
    CHECK(db(std::abs(respond(*low, 41.0))) > 9.0);
    CHECK(std::fabs(db(std::abs(respond(*low, 3000.0)))) < 1.0);

    // a quiet 5 kHz over a string that's loud, against one that's as loud as it
    const auto highs = [](float string) {
        auto block = make(0.0f, 100.0f, 0.0f);
        Signal x = sine(500.0, string);
        const Signal top = sine(5000.0, 0.002f);
        for (size_t i = 0; i < x[0].size(); ++i)
            x[0][i] += top[0][i];
        testing::runBlock(*block, x);
        return db(std::abs(toneAt(x[0], 5000.0)) / 0.002);
    };
    CHECK(highs(0.1f) > 11.0);
    CHECK(highs(0.002f) < 7.0);
    CHECK(highs(0.002f) > 3.0);
}

TEST_CASE("enhancer: Harmonics adds the same share of them to soft playing as to loud, from above Tune, and none to silence")
{
    const auto second = [](double hz, float level, float tune) {
        auto block = make(0.0f, 0.0f, 100.0f);
        block->setParam(kEnhancerParamTune, tune);
        Signal x = sine(hz, level);
        testing::runBlock(*block, x);
        CHECK(std::fabs(db(std::abs(toneAt(x[0], hz)) / level)) < 0.8); // the tone itself stays
        return db(std::abs(toneAt(x[0], 2.0 * hz)) / level);
    };
    const double loud = second(3000.0, 0.3f, 1500.0f);
    CHECK(loud > -14.0);
    CHECK(loud < -8.0);
    CHECK(std::fabs(second(3000.0, 0.01f, 1500.0f) - loud) < 1.0);
    CHECK(second(400.0, 0.3f, 1500.0f) < loud - 15.0);
    CHECK(second(3000.0, 0.3f, 6000.0f) < loud - 8.0);
    CHECK(second(3000.0, 0.00001f, 1500.0f) < loud - 15.0); // hiss
}

TEST_CASE("enhancer: both sides are turned up alike, and nothing allocates")
{
    auto block = make(50.0f, 100.0f, 0.0f);
    Signal x = sine(5000.0, 0.1f);
    x.push_back(sine(5000.0, 0.01f)[0]);
    int allocations = 0;
    testing::runBlock(*block, x, 128, &allocations);
    CHECK(allocations == 0);
    CHECK(std::abs(toneAt(x[0], 5000.0)) / std::abs(toneAt(x[1], 5000.0)) == doctest::Approx(10.0).epsilon(0.01));
}
