// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// Behaviour tests for the compressor pedals (blocks/CompBlocks.*)

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/BlockRegistry.hpp"
#include "engine/blocks/CompBlocks.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
constexpr size_t kLength = 48000;

const BlockDescriptor* const kPedals[] = { &kDiodeBridgeBlockDescriptor, &kConsoleCompBlockDescriptor,
                                           &kOptoLevelerBlockDescriptor, &kOptoStompBlockDescriptor,
                                           &kFetLimiterBlockDescriptor,  &kSquashCompBlockDescriptor,
                                           &kMultiCompBlockDescriptor };

std::vector<std::vector<float>> sine(double hz, float amplitude, size_t length = kLength)
{
    std::vector<std::vector<float>> x(1, std::vector<float>(length));
    for (size_t i = 0; i < length; ++i)
        x[0][i] = amplitude * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
    return x;
}

// Amplitude of one frequency over the second half (a single-bin DFT with a Hann window)
double toneAt(const std::vector<float>& x, double hz)
{
    const size_t from = x.size() / 2, to = x.size();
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

struct Response {
    double gainDb;   // the fundamental, out against in, once settled
    double secondDb; // the 2nd and 3rd harmonics against the fundamental
    double thirdDb;
};

Response respond(Block& block, double hz, float amplitude)
{
    auto x = sine(hz, amplitude);
    block.reset();
    testing::runBlock(block, x);
    const double fundamental = toneAt(x[0], hz);
    return { 20.0 * std::log10(fundamental / amplitude), 20.0 * std::log10(toneAt(x[0], 2.0 * hz) / fundamental + 1e-12),
             20.0 * std::log10(toneAt(x[0], 3.0 * hz) / fundamental + 1e-12) };
}

std::unique_ptr<Block> make(const BlockDescriptor& type)
{
    return testing::createWithDefaults(type, kRate);
}

// The meter (gain reduction, dB) `afterMs` after a loud 220 Hz burst of `burstMs` stops
float reductionAfter(Block& block, double burstMs, double afterMs)
{
    const auto burst = static_cast<size_t>(burstMs * kRate / 1000.0);
    const auto after = static_cast<size_t>(afterMs * kRate / 1000.0);
    auto x = sine(220.0, 0.5f, burst + after);
    for (size_t i = burst; i < x[0].size(); ++i)
        x[0][i] = 0.0f;
    block.reset();
    testing::runBlock(block, x, 64);
    return block.meter();
}

} // namespace

TEST_CASE("the compressor pedals are dynamics blocks, near unity at their defaults, and turn loud playing down")
{
    for (const BlockDescriptor* type : kPedals)
    {
        CAPTURE(std::string(type->typeId));
        CHECK(type->category == Category::Dynamics);
        CHECK(BlockRegistry::builtin().find(type->typeId) == type);
        CHECK(type->meterName != nullptr);
        auto block = make(*type);
        // a guitar's level: -20 dBFS peaks
        for (const double hz : { 110.0, 440.0, 2000.0 })
        {
            CAPTURE(hz);
            const Response r = respond(*block, hz, 0.1f);
            CHECK(r.gainDb > -8.0);
            CHECK(r.gainDb < 8.0);
        }
        // and they compress: 30 dB more in is much less than 30 dB more out, and the meter shows it
        const double quiet = respond(*block, 220.0, 0.01f).gainDb;
        const double loud = respond(*block, 220.0, 0.316f).gainDb;
        CHECK(quiet - loud > 4.0);
        CHECK(block->meter() > 3.0f);
    }
}

TEST_CASE("the compressor pedals don't allocate, Mix or Blend at 0 is the dry signal, and half way doesn't cut the highs")
{
    struct Case {
        const BlockDescriptor* type;
        int mix;
    };
    for (const Case c : { Case { &kDiodeBridgeBlockDescriptor, kBridgeMix }, Case { &kConsoleCompBlockDescriptor, kConsoleMix },
                          Case { &kOptoLevelerBlockDescriptor, kLevelerMix }, Case { &kOptoStompBlockDescriptor, kOptoStompBlend },
                          Case { &kFetLimiterBlockDescriptor, kFetMix }, Case { &kSquashCompBlockDescriptor, kSquashBlend },
                          Case { &kMultiCompBlockDescriptor, kMultiBlend } })
    {
        CAPTURE(std::string(c.type->typeId));
        auto block = make(*c.type);
        block->setParam(c.mix, 0.0f);
        for (int i = 0; i < c.type->numParams; ++i) // the stomps' Level comes after the blend
            if (std::string(c.type->params[static_cast<size_t>(i)].name) == "Level" && c.type != &kConsoleCompBlockDescriptor)
                block->setParam(i, 0.0f);
        std::vector<std::vector<float>> x = { sine(220.0, 0.5f)[0], sine(330.0, 0.4f)[0] };
        const auto dry = x;
        int allocations = 0;
        testing::runBlock(*block, x, 128, &allocations);
        CHECK(allocations == 0);
        // its phase may turn (it goes through the wet side's filters), not its level, and nothing's added
        CHECK(toneAt(x[0], 220.0) == doctest::Approx(0.5).epsilon(0.001));
        CHECK(toneAt(x[1], 330.0) == doctest::Approx(0.4).epsilon(0.001));
        CHECK(toneAt(x[0], 660.0) < 1e-5);
        CHECK(respond(*block, 6000.0, 0.1f).gainDb == doctest::Approx(0.0).epsilon(0.01));

        // Half and half, too quiet to compress: the wet highs mustn't be out of phase with the dry (they were cut 15 dB at
        // 6 kHz). The Squash's wet side is darker by itself.
        block->setParam(c.mix, 50.0f);
        if (c.type != &kSquashCompBlockDescriptor)
        {
            const double low = respond(*block, 300.0, 0.0003f).gainDb;
            for (const double hz : { 3000.0, 6000.0, 9000.0, 12000.0 })
            {
                CAPTURE(hz);
                CHECK(respond(*block, hz, 0.0003f).gainDb > low - 1.0);
            }
        }
    }
}

TEST_CASE("diode bridge: the ratio steps, distortion that grows with the reduction, the limiter")
{
    auto bridge = make(kDiodeBridgeBlockDescriptor);
    bridge->setParam(kBridgeThreshold, -30.0f);
    bridge->setParam(kBridgeRecovery, 1.0f); // 400 ms
    bridge->setParam(kBridgeRatio, 0.0f);    // 1.5:1
    const Response gentle = respond(*bridge, 220.0, 0.316f);
    bridge->setParam(kBridgeRatio, 4.0f); // 6:1
    const Response firm = respond(*bridge, 220.0, 0.316f);
    // 20 dB over a -30 dB threshold: about 6.7 dB down at 1.5:1, 16.7 at 6:1 (less with the knee and the peaks)
    CHECK(gentle.gainDb < -3.0);
    CHECK(firm.gainDb < gentle.gainDb - 6.0);
    // the bridge colours as it works, mostly with the 3rd (it's balanced); at 1 kHz, above the transformers' iron
    const Response worked = respond(*bridge, 1000.0, 0.316f);
    CHECK(worked.thirdDb > -55.0);
    CHECK(worked.thirdDb < -35.0);
    CHECK(worked.secondDb < worked.thirdDb - 5.0);
    bridge->setParam(kBridgeThreshold, 0.0f);
    CHECK(respond(*bridge, 1000.0, 0.1f).thirdDb < worked.thirdDb - 20.0);

    // the limiter holds the peaks under Limit whatever the Gain
    bridge->setParam(kBridgeGain, 24.0f);
    bridge->setParam(kBridgeLimit, -12.0f);
    auto x = sine(220.0, 0.2f);
    bridge->reset();
    testing::runBlock(*bridge, x);
    float peak = 0.0f;
    for (size_t i = kLength / 2; i < kLength; ++i)
        peak = std::max(peak, std::fabs(x[0][i]));
    CHECK(20.0f * std::log10(peak) < -9.0f);
    CHECK(20.0f * std::log10(peak) > -16.0f);
}

TEST_CASE("diode bridge: Auto recovery lets go of short peaks faster than of long passages")
{
    auto bridge = make(kDiodeBridgeBlockDescriptor);
    bridge->setParam(kBridgeThreshold, -30.0f);
    bridge->setParam(kBridgeRecovery, 4.0f); // Auto 1
    const float afterShort = reductionAfter(*bridge, 60.0, 300.0);
    const float afterLong = reductionAfter(*bridge, 3000.0, 300.0);
    CHECK(afterLong > afterShort * 1.5f);
    // a fixed time recovers the same either way
    bridge->setParam(kBridgeRecovery, 1.0f); // 400 ms
    const float fixedShort = reductionAfter(*bridge, 60.0, 300.0);
    const float fixedLong = reductionAfter(*bridge, 3000.0, 300.0);
    CHECK(fixedLong < fixedShort * 1.3f);
    // and a short peak is turned down as far with Auto as with a fixed time
    const float fixedPeak = reductionAfter(*bridge, 60.0, 1.0);
    bridge->setParam(kBridgeRecovery, 4.0f);
    CHECK(reductionAfter(*bridge, 60.0, 1.0) == doctest::Approx(fixedPeak).epsilon(0.05));
}

TEST_CASE("console comp: Drive colours the preamp and keeps about its level; Attack lets the pick through")
{
    auto console = make(kConsoleCompBlockDescriptor);
    console->setParam(kConsoleLevel, 0.0f);
    console->setParam(kConsoleThreshold, 0.0f); // the compressor idle
    console->setParam(kConsoleDrive, 0.0f);
    const Response clean = respond(*console, 220.0, 0.2f);
    console->setParam(kConsoleDrive, 100.0f);
    const Response driven = respond(*console, 220.0, 0.2f);
    CHECK(std::fabs(clean.gainDb) < 1.0);
    CHECK(clean.secondDb < -45.0);
    CHECK(clean.thirdDb < -60.0);
    CHECK(driven.secondDb > clean.secondDb + 10.0);
    CHECK(driven.thirdDb > clean.thirdDb + 20.0);
    CHECK(std::fabs(driven.gainDb) < 9.0);

    // a slower attack lets more of a note's start through before it turns down
    const auto firstMsPeak = [&](float attack) {
        console->setParam(kConsoleDrive, 0.0f);
        console->setParam(kConsoleThreshold, -30.0f);
        console->setParam(kConsoleRatio, 4.0f);
        console->setParam(kConsoleAttack, attack);
        auto x = sine(1000.0, 0.5f, 4800);
        console->reset();
        testing::runBlock(*console, x);
        float peak = 0.0f;
        for (size_t i = 240; i < 960; ++i) // 5-20 ms in
            peak = std::max(peak, std::fabs(x[0][i]));
        return peak;
    };
    CHECK(firstMsPeak(2.0f) > firstMsPeak(0.0f) * 1.5f);
}

TEST_CASE("opto leveler: Limit holds harder, Emphasis listens to the treble, and the cell remembers")
{
    auto opto = make(kOptoLevelerBlockDescriptor);
    opto->setParam(kLevelerPeakReduction, 70.0f);
    const double compress = respond(*opto, 220.0, 0.316f).gainDb;
    opto->setParam(kLevelerMode, 1.0f);
    CHECK(respond(*opto, 220.0, 0.316f).gainDb < compress - 3.0);
    opto->setParam(kLevelerMode, 0.0f);

    const double treble = respond(*opto, 5000.0, 0.1f).gainDb;
    const double bass = respond(*opto, 100.0, 0.1f).gainDb;
    opto->setParam(kLevelerEmphasis, 100.0f);
    CHECK(respond(*opto, 5000.0, 0.1f).gainDb < treble - 3.0);
    CHECK(respond(*opto, 100.0, 0.1f).gainDb > bass - 1.0);
    opto->setParam(kLevelerEmphasis, 0.0f);

    // half lets go quickly; the rest more slowly the longer it has been working
    opto->setParam(kLevelerPeakReduction, 40.0f);
    const float shortStop = reductionAfter(*opto, 100.0, 0.0);
    const float longStop = reductionAfter(*opto, 5000.0, 0.0);
    CHECK(reductionAfter(*opto, 5000.0, 150.0) < longStop * 0.65f);
    CHECK(reductionAfter(*opto, 1000.0, 80.0) < reductionAfter(*opto, 1000.0, 0.0) * 0.55f); // half of it in 60 ms or so
    const float shortLeft = reductionAfter(*opto, 100.0, 1000.0) / shortStop;
    const float longLeft = reductionAfter(*opto, 5000.0, 1000.0) / longStop;
    CHECK(longLeft > shortLeft * 1.3f);
}

TEST_CASE("opto stomp: the pick gets through the slow cell, and the ratio stays gentle")
{
    auto opto = make(kOptoStompBlockDescriptor);
    opto->setParam(kOptoStompSustain, 100.0f);
    auto x = sine(1000.0, 0.3f, 24000);
    testing::runBlock(*opto, x);
    float start = 0.0f, settled = 0.0f;
    for (size_t i = 0; i < 96; ++i) // the first 2 ms
        start = std::max(start, std::fabs(x[0][i]));
    for (size_t i = 12000; i < 24000; ++i)
        settled = std::max(settled, std::fabs(x[0][i]));
    CHECK(start > settled * 2.0f);

    // 20 dB more in comes out between 3 and 12 dB louder: about 3:1, not a limiter
    const double soft = respond(*opto, 220.0, 0.03f).gainDb;
    const double loud = respond(*opto, 220.0, 0.3f).gainDb;
    CHECK(20.0 + loud - soft > 3.0);
    CHECK(20.0 + loud - soft < 12.0);
}

TEST_CASE("FET limiter: Input pushes it into the threshold with the level compensated; All over-compresses")
{
    auto fet = make(kFetLimiterBlockDescriptor);
    fet->setParam(kFetOutput, 0.0f);
    fet->setParam(kFetInput, 0.0f);
    CHECK(std::fabs(respond(*fet, 220.0, 0.1f).gainDb) < 0.5); // under the threshold: unity
    CHECK(fet->meter() < 0.1f);
    fet->setParam(kFetInput, 30.0f);
    const Response pushed = respond(*fet, 220.0, 0.1f);
    CHECK(fet->meter() > 12.0f);
    CHECK(pushed.gainDb < -12.0);
    CHECK(pushed.secondDb > -50.0); // the FET and the output stage add their grit

    // at 20:1 more in is barely more out; with all buttons in it comes out quieter
    fet->setParam(kFetInput, 20.0f);
    fet->setParam(kFetRatio, 3.0f);
    const double a = respond(*fet, 220.0, 0.1f).gainDb;
    const double b = respond(*fet, 220.0, 0.316f).gainDb;
    CHECK(10.0 + b - a < 2.0);
    CHECK(10.0 + b - a > -0.5);
    fet->setParam(kFetRatio, 4.0f);
    const double c = respond(*fet, 220.0, 0.1f).gainDb;
    const double d = respond(*fet, 220.0, 0.316f).gainDb;
    CHECK(10.0 + d - c < 0.0);

    // the release is the programme's: a long passage is let go more slowly than a short peak
    fet->setParam(kFetRatio, 0.0f);
    fet->setParam(kFetRelease, 100.0f);
    const float shortLeft = reductionAfter(*fet, 40.0, 250.0) / reductionAfter(*fet, 40.0, 0.0);
    const float longLeft = reductionAfter(*fet, 3000.0, 250.0) / reductionAfter(*fet, 3000.0, 0.0);
    CHECK(longLeft > shortLeft * 1.5f);
}

TEST_CASE("squash comp brings quiet notes up and holds loud ones")
{
    auto squash = make(kSquashCompBlockDescriptor);
    squash->setParam(kSquashLevel, 0.0f);
    squash->setParam(kSquashSustain, 70.0f);
    const double quiet = respond(*squash, 330.0, 0.003f).gainDb;
    const double loud = respond(*squash, 330.0, 0.3f).gainDb;
    CHECK(quiet > 15.0);
    CHECK(loud < 0.0);
    // 40 dB of difference in comes out as under 15
    CHECK(40.0 + loud - quiet < 15.0);
    squash->setParam(kSquashSustain, 0.0f);
    CHECK(std::fabs(respond(*squash, 330.0, 0.003f).gainDb) < 1.0);
}

TEST_CASE("squash comp: a dying note stays level until the sustain runs out, and the pick gets through")
{
    auto squash = make(kSquashCompBlockDescriptor);
    squash->setParam(kSquashSustain, 100.0f); // up to 36 dB
    squash->setParam(kSquashLevel, 0.0f);
    // a note that falls 12 dB a second, from -12 dBFS
    auto x = sine(220.0, 0.25f, 3 * kLength);
    for (size_t i = 0; i < x[0].size(); ++i)
        x[0][i] *= static_cast<float>(std::pow(10.0, -12.0 / 20.0 * static_cast<double>(i) / kRate));
    squash->reset();
    testing::runBlock(*squash, x);
    const auto level = [&](double from, double to) {
        return 20.0 * std::log10(testing::rms(x[0], static_cast<size_t>(from * kRate), static_cast<size_t>(to * kRate)));
    };
    CHECK(level(2.5, 2.9) > level(0.5, 0.9) - 1.0); // 24 dB down at the input
    // the first milliseconds, before the squeeze: the click of the pick
    CHECK(level(0.0, 0.004) > level(0.5, 0.9) + 5.0);

    // Slow lets more of it through
    const auto pick = [&](float attack) {
        squash->setParam(kSquashAttack, attack);
        auto y = sine(1000.0, 0.1f, 4800);
        squash->reset();
        testing::runBlock(*squash, y);
        return testing::rms(y[0], 240, 960); // 5-20 ms in
    };
    CHECK(pick(1.0f) > pick(0.0f) * 1.3);
}

TEST_CASE("multiband comp: the bands add up flat, and a loud low string doesn't turn the highs down")
{
    // nothing compressed: every pitch as loud as it was, wherever the splits are, with some of it clean too
    for (const float split : { 80.0f, 200.0f, 500.0f })
        for (const float blend : { 100.0f, 50.0f })
        {
            CAPTURE(split);
            CAPTURE(blend);
            auto block = make(kMultiCompBlockDescriptor);
            block->setParam(kMultiComp, 0.0f);
            block->setParam(kMultiLowSplit, split);
            block->setParam(kMultiHighSplit, 5.0f * split);
            block->setParam(kMultiBlend, blend);
            for (const double hz : { 41.0, 82.0, 196.0, 400.0, 1000.0, 2500.0, 8000.0 })
            {
                CAPTURE(hz);
                CHECK(std::fabs(respond(*block, hz, 0.001f).gainDb) < 0.1);
            }
        }

    // a quiet 4 kHz over a low E that's loud or not there: as loud either way, where the other compressors duck it
    const auto highs = [](const BlockDescriptor& type, float low) {
        auto block = make(type);
        auto x = sine(82.4, low);
        const auto top = sine(4000.0, 0.001f);
        for (size_t i = 0; i < x[0].size(); ++i)
            x[0][i] += top[0][i];
        testing::runBlock(*block, x);
        return 20.0 * std::log10(toneAt(x[0], 4000.0));
    };
    CHECK(std::fabs(highs(kMultiCompBlockDescriptor, 0.3f) - highs(kMultiCompBlockDescriptor, 0.0f)) < 0.5);
    CHECK(highs(kConsoleCompBlockDescriptor, 0.3f) < highs(kConsoleCompBlockDescriptor, 0.0f) - 4.0);
}

TEST_CASE("multiband comp: each band's level is its own, and a held low note isn't distorted")
{
    const struct {
        int param;
        double hz;
    } bands[] = { { kMultiLow, 60.0 }, { kMultiMid, 632.0 }, { kMultiHigh, 9000.0 } };
    for (const auto& turned : bands)
        for (const auto& heard : bands)
        {
            CAPTURE(turned.param);
            CAPTURE(heard.hz);
            auto block = make(kMultiCompBlockDescriptor);
            const double before = respond(*block, heard.hz, 0.001f).gainDb;
            block->setParam(turned.param, 9.0f);
            const double rise = respond(*block, heard.hz, 0.001f).gainDb - before;
            if (turned.param == heard.param)
                CHECK(rise == doctest::Approx(9.0).epsilon(0.02));
            else
                CHECK(std::fabs(rise) < 0.3);
        }

    auto block = make(kMultiCompBlockDescriptor);
    block->setParam(kMultiComp, 100.0f);
    block->setParam(kMultiRelease, 40.0f);
    const Response low = respond(*block, 41.2, 0.2f);
    CHECK(block->meter() > 12.0f);
    CHECK(low.secondDb < -60.0);
    CHECK(low.thirdDb < -60.0);

    // a hard hit out of silence, everything all the way up: the slow attack doesn't let it through with all the make-up on
    for (int p = 0; p < kMultiParamCount; ++p)
        block->setParam(p, kMultiCompBlockDescriptor.params[static_cast<size_t>(p)].max);
    block->reset();
    auto hit = sine(110.0, 0.5f);
    testing::runBlock(*block, hit);
    float peak = 0.0f;
    for (const float v : hit[0])
        peak = std::max(peak, std::fabs(v));
    CHECK(peak < 8.0f);
}

// The pedals' levels, harmonics and reduction at their defaults: LUNAR_RIG_COMP_LEVELS=1 ./build/lunar-rig-tests -tc="compressor pedal levels*"
TEST_CASE("compressor pedal levels at the defaults" * doctest::skip(std::getenv("LUNAR_RIG_COMP_LEVELS") == nullptr))
{
    for (const BlockDescriptor* type : kPedals)
    {
        auto block = make(*type);
        std::printf("%-12s", type->typeId);
        for (const float amplitude : { 0.01f, 0.03f, 0.1f, 0.3f })
        {
            const Response r = respond(*block, 220.0, amplitude);
            std::printf("  %4.0f dBFS: %+5.1f dB (h2 %+4.0f h3 %+4.0f, -%4.1f)", 20.0 * std::log10(amplitude), r.gainDb,
                        r.secondDb, r.thirdDb, static_cast<double>(block->meter()));
        }
        std::printf("\n");
    }
}
