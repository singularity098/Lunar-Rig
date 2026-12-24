// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// Behaviour tests for the DI category: the bass DI boxes and preamps (blocks/DiBlocks.*)

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/BlockRegistry.hpp"
#include "engine/blocks/DiBlocks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
constexpr size_t kLength = 48000;

std::vector<std::vector<float>> sine(double hz, float amplitude)
{
    std::vector<std::vector<float>> x(1, std::vector<float>(kLength));
    for (size_t i = 0; i < kLength; ++i)
        x[0][i] = amplitude * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
    return x;
}

// Amplitude of one frequency over the second half (a single-bin DFT with a Hann window)
double toneAt(const std::vector<float>& x, double hz)
{
    const size_t from = kLength / 2, to = kLength;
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
    double gainDb;  // the fundamental, out against in
    double thirdDb; // the 3rd harmonic against the fundamental
    double secondDb;
};

Response respond(Block& block, double hz, float amplitude)
{
    auto x = sine(hz, amplitude);
    block.reset();
    testing::runBlock(block, x);
    const double fundamental = toneAt(x[0], hz);
    return { 20.0 * std::log10(fundamental / amplitude), 20.0 * std::log10(toneAt(x[0], 3.0 * hz) / fundamental + 1e-12),
             20.0 * std::log10(toneAt(x[0], 2.0 * hz) / fundamental + 1e-12) };
}

std::unique_ptr<Block> make(const BlockDescriptor& type)
{
    return testing::createWithDefaults(type, kRate);
}

} // namespace

TEST_CASE("the DI boxes are in their own category and near unity gain at their defaults")
{
    int count = 0;
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        if (type->category != Category::Di)
            continue;
        ++count;
        const std::string id = type->typeId;
        CAPTURE(id);
        auto block = make(*type);
        // a bass DI's level: -20 dBFS peaks
        for (const double hz : { 82.0, 330.0, 1000.0 })
        {
            CAPTURE(hz);
            const Response r = respond(*block, hz, 0.1f);
            CHECK(r.gainDb > -10.0);
            CHECK(r.gainDb < 10.0);
        }
    }
    CHECK(count == 10);
    CHECK(std::string(categoryName(Category::Di)) == "DI");
}

TEST_CASE("studio DI: clean and flat without Iron, Iron saturates the lows and not the highs")
{
    auto di = make(kStudioDiBlockDescriptor);
    di->setParam(kStudioDiIron, 0.0f);
    for (const double hz : { 60.0, 500.0, 5000.0 })
    {
        CAPTURE(hz);
        const Response r = respond(*di, hz, 0.3f);
        CHECK(std::fabs(r.gainDb) < 0.5);
        CHECK(r.thirdDb < -60.0);
    }
    di->setParam(kStudioDiIron, 100.0f);
    const Response low = respond(*di, 50.0, 0.5f);
    const Response high = respond(*di, 2000.0, 0.5f);
    CHECK(low.thirdDb > -30.0);  // the core saturates on the lows
    CHECK(low.secondDb > -60.0); // with a little asymmetry
    CHECK(high.thirdDb < -50.0); // the highs stay clean
}

TEST_CASE("studio DI: Low Cut takes out the lowest lows")
{
    auto di = make(kStudioDiBlockDescriptor);
    di->setParam(kStudioDiIron, 0.0f);
    di->setParam(kStudioDiLowCut, 3.0f); // 100 Hz
    CHECK(respond(*di, 40.0, 0.1f).gainDb < -10.0);
    CHECK(respond(*di, 1000.0, 0.1f).gainDb > -0.5);
}

TEST_CASE("crossover drive keeps the lows clean and drives the highs")
{
    auto x = make(kCrossoverDriveBlockDescriptor);
    x->setParam(kXoverFreq, 300.0f);
    x->setParam(kXoverDrive, 100.0f);
    const Response low = respond(*x, 50.0, 0.3f);
    const Response high = respond(*x, 1500.0, 0.3f);
    CHECK(low.thirdDb < -35.0);
    CHECK(high.thirdDb > -25.0);
    CHECK(std::fabs(low.gainDb) < 1.0); // Lows at 0 dB
}

TEST_CASE("crossover drive's bands sum back flat")
{
    // with the drive lowest, a quiet signal (where the drive stays linear) comes through about flat, at the
    // crossover too; with the highs turned down, only the lows are left
    auto x = make(kCrossoverDriveBlockDescriptor);
    x->setParam(kXoverDrive, 0.0f);
    x->setParam(kXoverTone, 100.0f);
    for (const double hz : { 50.0, 220.0, 1000.0 })
    {
        CAPTURE(hz);
        CHECK(std::fabs(respond(*x, hz, 0.02f).gainDb) < 1.5);
    }
    x->setParam(kXoverHighs, -24.0f);
    CHECK(respond(*x, 50.0, 0.02f).gainDb > -0.5);
    CHECK(respond(*x, 2000.0, 0.02f).gainDb < -20.0);
}

TEST_CASE("blend at 0 is the clean bass")
{
    auto driver = make(kDriverDiBlockDescriptor);
    driver->setParam(kDriverBlend, 0.0f);
    driver->setParam(kDriverDrive, 100.0f);
    auto modern = make(kModernDriveBlockDescriptor);
    modern->setParam(kModernBlend, 0.0f);
    modern->setParam(kModernDrive, 100.0f);
    for (Block* block : { driver.get(), modern.get() })
        for (const double hz : { 80.0, 1000.0, 4000.0 })
        {
            CAPTURE(hz);
            const Response r = respond(*block, hz, 0.3f);
            CHECK(std::fabs(r.gainDb) < 0.5);
            CHECK(r.thirdDb < -60.0);
        }
}

TEST_CASE("driven boxes distort when driven")
{
    struct Case {
        const BlockDescriptor* type;
        int drive;
    };
    for (const Case c : { Case { &kDriverDiBlockDescriptor, kDriverDrive }, Case { &kModernDriveBlockDescriptor, kModernDrive },
                          Case { &kDualDriveBlockDescriptor, kDualDrive }, Case { &kTubePreampBlockDescriptor, kTubePreGain } })
    {
        CAPTURE(c.type->typeId);
        auto block = make(*c.type);
        block->setParam(c.drive, 0.0f);
        const double clean = respond(*block, 220.0, 0.2f).thirdDb;
        block->setParam(c.drive, 100.0f);
        const double driven = respond(*block, 220.0, 0.2f).thirdDb;
        CHECK(driven > clean + 6.0);
    }
}

TEST_CASE("tube preamp: Ultra Hi lifts the top, Ultra Lo scoops the mids")
{
    auto pre = make(kTubePreampBlockDescriptor);
    pre->setParam(kTubePreGain, 0.0f);
    const double top = respond(*pre, 9000.0, 0.02f).gainDb;
    const double mid = respond(*pre, 500.0, 0.02f).gainDb;
    pre->setParam(kTubePreUltraHi, 1.0f);
    CHECK(respond(*pre, 9000.0, 0.02f).gainDb > top + 4.0);
    pre->setParam(kTubePreUltraLo, 1.0f);
    CHECK(respond(*pre, 500.0, 0.02f).gainDb < mid - 7.0);
}

TEST_CASE("british preamp: Pre Shape scoops, the graphic's bands boost where they say")
{
    auto pre = make(kBritishPreampBlockDescriptor);
    pre->setParam(kBritGain, 0.0f);
    const double mid = respond(*pre, 400.0, 0.05f).gainDb;
    pre->setParam(kBritPreShape, 1.0f);
    CHECK(respond(*pre, 400.0, 0.05f).gainDb < mid - 7.0);
    pre->setParam(kBritPreShape, 0.0f);
    const double at600 = respond(*pre, 600.0, 0.05f).gainDb;
    pre->setParam(kBrit600, 12.0f);
    CHECK(respond(*pre, 600.0, 0.05f).gainDb > at600 + 10.0);
}

TEST_CASE("dual drive mixes its channels and Color scoops the distortion")
{
    auto dual = make(kDualDriveBlockDescriptor);
    dual->setParam(kDualClean, 0.0f);
    dual->setParam(kDualDist, -30.0f);
    const Response clean = respond(*dual, 220.0, 0.2f);
    CHECK(std::fabs(clean.gainDb) < 1.0);
    dual->setParam(kDualClean, -30.0f);
    dual->setParam(kDualDist, 0.0f);
    const double mid = respond(*dual, 500.0, 0.01f).gainDb;
    dual->setParam(kDualColor, 1.0f);
    CHECK(respond(*dual, 500.0, 0.01f).gainDb < mid - 4.0);
}

TEST_CASE("valve DI's voicings shape the tone")
{
    auto valve = make(kValveDiBlockDescriptor);
    valve->setParam(kValveDiWarmth, 0.0f);
    const double flatLow = respond(*valve, 50.0, 0.05f).gainDb;
    const double flatTop = respond(*valve, 8000.0, 0.05f).gainDb;
    CHECK(std::fabs(flatLow) < 1.0);
    valve->setParam(kValveDiCharacter, 1.0f); // Deep
    CHECK(respond(*valve, 50.0, 0.05f).gainDb > flatLow + 3.0);
    valve->setParam(kValveDiCharacter, 5.0f); // Vintage
    CHECK(respond(*valve, 8000.0, 0.05f).gainDb < flatTop - 6.0);
}

TEST_CASE("opto DI turns loud playing down and shows it, and leaves quiet playing alone")
{
    auto opto = make(kOptoDiBlockDescriptor);
    opto->setParam(kOptoPeakReduction, 80.0f);
    const Response loud = respond(*opto, 110.0, 0.5f);
    CHECK(opto->meter() > 6.0f);
    CHECK(loud.gainDb < -6.0);
    const Response quiet = respond(*opto, 110.0, 0.002f);
    CHECK(opto->meter() < 0.5f);
    CHECK(std::fabs(quiet.gainDb) < 0.5);
    // Mix at 0: the dry signal
    opto->setParam(kOptoMix, 0.0f);
    CHECK(std::fabs(respond(*opto, 110.0, 0.5f).gainDb) < 1.5); // (the output stage rounds off the peaks a little)
}

TEST_CASE("hi-fi preamp's compressor is off at 0 and evens out loud playing")
{
    auto hifi = make(kHiFiPreampBlockDescriptor);
    hifi->setParam(kHiFiGain, 0.0f);
    hifi->setParam(kHiFiComp, 0.0f);
    respond(*hifi, 110.0, 0.5f);
    CHECK(hifi->meter() == 0.0f);
    hifi->setParam(kHiFiComp, 100.0f);
    const double loud = respond(*hifi, 110.0, 0.5f).gainDb;
    const double quiet = respond(*hifi, 110.0, 0.005f).gainDb;
    CHECK(hifi->meter() < 1.0f);
    CHECK(quiet - loud > 10.0);
    // the mid sweeps
    hifi->setParam(kHiFiComp, 0.0f);
    hifi->setParam(kHiFiMid, 12.0f);
    hifi->setParam(kHiFiMidFreq, 200.0f);
    const double at200 = respond(*hifi, 200.0, 0.02f).gainDb;
    const double at900 = respond(*hifi, 900.0, 0.02f).gainDb;
    CHECK(at200 > at900 + 6.0);
}

namespace {

double dB(double ratio)
{
    return 20.0 * std::log10(ratio + 1e-12);
}

} // namespace

TEST_CASE("a DI box's driven side and the clean bass add up, never cancel")
{
    struct Case {
        const BlockDescriptor* type;
        int clean, driven;        // Blend twice, or the two channels' levels
        float off;                // what turns a channel off
    };
    const Case cases[] = { { &kDriverDiBlockDescriptor, kDriverBlend, kDriverBlend, 0.0f },
                           { &kModernDriveBlockDescriptor, kModernBlend, kModernBlend, 0.0f },
                           { &kDualDriveBlockDescriptor, kDualClean, kDualDist, -30.0f } };
    // (at 96 kHz a tone comes in at half its frequency, in the test's 48 kHz)
    for (const double rate : { 48000.0, 96000.0 })
        for (const Case& c : cases)
        {
            CAPTURE(c.type->typeId);
            CAPTURE(rate);
            const bool blend = c.clean == c.driven;
            auto both = testing::createWithDefaults(*c.type, rate), clean = testing::createWithDefaults(*c.type, rate),
                 driven = testing::createWithDefaults(*c.type, rate);
            both->setParam(c.clean, blend ? 50.0f : 0.0f);
            clean->setParam(c.driven, c.off);
            driven->setParam(c.clean, blend ? 100.0f : c.off);
            for (const double hz : { 31.0, 41.0, 62.0, 98.0, 200.0, 500.0, 1200.0, 2500.0, 4000.0 })
            {
                CAPTURE(hz);
                const double at = hz * kRate / rate;
                const auto level = [&](Block& block) { return std::pow(10.0, respond(block, at, 0.05f).gainDb / 20.0); };
                const double sum = (level(*clean) + level(*driven)) * (blend ? 0.5 : 1.0);
                CHECK(dB(level(*both) / sum) > -1.0);
            }
        }
}

TEST_CASE("the DI boxes' tone knobs give their dB at the frequency they name")
{
    struct Case {
        const BlockDescriptor* type;
        int param;
        double hz;
    };
    const Case cases[] = {
        { &kTubePreampBlockDescriptor, kTubePreBass, 40.0 },      { &kTubePreampBlockDescriptor, kTubePreTreble, 4000.0 },
        { &kHiFiPreampBlockDescriptor, kHiFiBass, 60.0 },         { &kHiFiPreampBlockDescriptor, kHiFiTreble, 4000.0 },
        { &kDriverDiBlockDescriptor, kDriverBass, 80.0 },         { &kDriverDiBlockDescriptor, kDriverTreble, 5000.0 },
        { &kModernDriveBlockDescriptor, kModernBass, 80.0 },      { &kModernDriveBlockDescriptor, kModernTreble, 5000.0 },
        { &kDualDriveBlockDescriptor, kDualBass, 80.0 },          { &kDualDriveBlockDescriptor, kDualTreble, 3500.0 },
        { &kModernDriveBlockDescriptor, kModernLoMid, 500.0 },    { &kModernDriveBlockDescriptor, kModernHiMid, 1500.0 },
        { &kBritishPreampBlockDescriptor, kBrit63, 63.0 },        { &kBritishPreampBlockDescriptor, kBrit5k, 5000.0 },
    };
    for (const Case& c : cases)
    {
        CAPTURE(c.type->typeId);
        CAPTURE(c.type->params[c.param].name);
        auto block = make(*c.type);
        const double flat = respond(*block, c.hz, 0.003f).gainDb;
        for (const float gain : { 12.0f, -12.0f })
        {
            block->setParam(c.param, gain);
            CHECK(std::fabs(respond(*block, c.hz, 0.003f).gainDb - flat - gain) < 2.0);
        }
    }
}

TEST_CASE("the DI boxes' switches don't click")
{
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        if (type->category != Category::Di)
            continue;
        for (int p = 0; p < type->numParams; ++p)
        {
            const ParamSpec& spec = type->params[static_cast<size_t>(p)];
            if (spec.scale != ParamScale::Toggle && spec.scale != ParamScale::Choice)
                continue;
            CAPTURE(type->typeId);
            CAPTURE(spec.name);
            auto block = make(*type);
            auto x = sine(80.0, 0.1f);
            const size_t step = kLength / 10;
            for (size_t i = 0, k = 0; i < kLength; i += step, ++k)
            {
                block->setParam(p, k % 2 == 0 ? spec.min : spec.max);
                for (size_t j = i; j < i + step; j += 240)
                {
                    float* io[1] = { x[0].data() + j };
                    block->process(io, 1, 240);
                }
            }
            // what's left of it far above the note: its fourth difference
            double peak = 0.0, click = 0.0;
            for (size_t i = kLength / 10; i < kLength; ++i)
            {
                const auto& y = x[0];
                peak = std::max(peak, std::fabs(static_cast<double>(y[i])));
                click = std::max(click, std::fabs(y[i] - 4.0 * y[i - 1] + 6.0 * y[i - 2] - 4.0 * y[i - 3] + y[i - 4]) / 16.0);
            }
            CHECK(dB(click / peak) < -30.0);
        }
    }
}

TEST_CASE("the DI compressors settle without overshooting, and turn both channels down alike")
{
    struct Case {
        const BlockDescriptor* type;
        int amount;
    };
    for (const Case c : { Case { &kOptoDiBlockDescriptor, kOptoPeakReduction }, Case { &kHiFiPreampBlockDescriptor, kHiFiComp } })
    {
        CAPTURE(c.type->typeId);
        auto block = make(*c.type);
        block->setParam(c.amount, 80.0f);
        // quiet, then 40 dB louder: the reduction rises to where it stays, not past it
        std::vector<std::vector<float>> x(2, std::vector<float>(kLength));
        for (size_t i = 0; i < kLength; ++i)
        {
            x[0][i] = (i < kLength / 4 ? 0.003f : 0.3f) * static_cast<float>(std::sin(2.0 * M_PI * 1000.0 * static_cast<double>(i) / kRate));
            x[1][i] = 0.01f * static_cast<float>(std::sin(2.0 * M_PI * 1000.0 * static_cast<double>(i) / kRate));
        }
        float highest = 0.0f, before = 0.0f;
        for (size_t i = 0; i < kLength; i += 48)
        {
            if (i == kLength / 4)
                before = block->meter();
            float* io[2] = { x[0].data() + i, x[1].data() + i };
            block->process(io, 2, 48);
            highest = std::max(highest, block->meter());
        }
        const float steady = block->meter();
        CHECK(steady > before + 6.0f);
        CHECK(highest < steady + 0.5f);
        // the quiet channel is turned down as much as the loud one
        const double left = toneAt(x[0], 1000.0) / 0.3, right = toneAt(x[1], 1000.0) / 0.01;
        CHECK(std::fabs(dB(left / right)) < 2.0); // (the tube rounds the loud one off a little)
    }
}

TEST_CASE("the DI boxes' tubes keep their even harmonics when they're driven")
{
    struct Case {
        const BlockDescriptor* type;
        int drive;
    };
    for (const Case c : { Case { &kValveDiBlockDescriptor, kValveDiWarmth }, Case { &kTubePreampBlockDescriptor, kTubePreGain },
                          Case { &kDriverDiBlockDescriptor, kDriverDrive } })
    {
        CAPTURE(c.type->typeId);
        auto block = make(*c.type);
        block->setParam(c.drive, 100.0f);
        for (const float amplitude : { 0.03f, 0.1f, 0.25f, 0.5f })
        {
            CAPTURE(amplitude);
            CHECK(respond(*block, 110.0, amplitude).secondDb > -36.0);
        }
    }
}

TEST_CASE("studio DI: the transformer fills up with low, loud notes")
{
    auto di = make(kStudioDiBlockDescriptor);
    di->setParam(kStudioDiIron, 40.0f);
    // the same level an octave up: far less distortion; the same note louder: more
    const double low = respond(*di, 41.0, 0.2f).thirdDb;
    CHECK(respond(*di, 82.0, 0.2f).thirdDb < low - 8.0);
    CHECK(respond(*di, 41.0, 0.05f).thirdDb < low - 10.0);
    // and a five-string's low B comes through when it isn't pushed
    di->setParam(kStudioDiIron, 0.0f);
    CHECK(respond(*di, 31.0, 0.1f).gainDb > -0.5);
}

TEST_CASE("a DI box's channel turned all the way down is off")
{
    auto dual = make(kDualDriveBlockDescriptor);
    dual->setParam(kDualClean, -30.0f);
    dual->setParam(kDualDist, -30.0f);
    CHECK(respond(*dual, 220.0, 0.3f).gainDb < -100.0);
    auto xover = make(kCrossoverDriveBlockDescriptor);
    xover->setParam(kXoverLows, -24.0f);
    xover->setParam(kXoverHighs, -24.0f);
    CHECK(respond(*xover, 220.0, 0.3f).gainDb < -100.0);
}


// The boxes' levels and 3rd harmonic at their defaults, for a -20 dBFS bass: LUNAR_RIG_DI_LEVELS=1 ./build/lunar-rig-tests -tc="DI levels*"
TEST_CASE("DI levels at the defaults" * doctest::skip(std::getenv("LUNAR_RIG_DI_LEVELS") == nullptr))
{
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        if (type->category != Category::Di)
            continue;
        auto block = make(*type);
        std::printf("%-16s", type->typeId);
        for (const double hz : { 41.0, 82.0, 330.0, 1000.0, 3000.0, 8000.0 })
        {
            const Response r = respond(*block, hz, 0.1f);
            std::printf(" %5.0f: %+5.1f dB (h3 %+4.0f)", hz, r.gainDb, r.thirdDb);
        }
        std::printf("\n");
    }
}
