// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/DriveBlocks.hpp"
#include "engine/dsp/Oversampler.hpp"
#include "state/ChainMigration.hpp"

#include <cmath>
#include <complex>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;

std::vector<std::vector<float>> sine(double hz, float amplitude, size_t length)
{
    std::vector<std::vector<float>> x(1, std::vector<float>(length));
    for (size_t i = 0; i < length; ++i)
        x[0][i] = amplitude * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
    return x;
}

// Amplitude of one frequency in x[from, to) (a single-bin DFT with a Hann window)
double amplitudeAt(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    std::complex<double> sum = 0.0;
    const double n = static_cast<double>(to - from);
    for (size_t i = from; i < to; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - from) / n);
        sum += w * x[i] * std::polar(1.0, -2.0 * M_PI * hz * static_cast<double>(i) / kRate);
    }
    return 4.0 * std::abs(sum) / n;
}

double db(double x)
{
    return 20.0 * std::log10(std::max(x, 1e-12));
}

std::unique_ptr<Block> make(const BlockDescriptor& type)
{
    return testing::createWithDefaults(type, kRate);
}

} // namespace

TEST_CASE("half-band filters: flat passband, deep stopband")
{
    // through the 4x oversampler with an identity function: flat up to near Nyquist
    for (const double hz : { 100.0, 5000.0, 18000.0, 22000.0 })
    {
        Oversampler4x os;
        os.prepare();
        auto x = sine(hz, 0.5f, 24000);
        for (float& v : x[0])
            v = os.process(v, [](float s) { return s; });
        CAPTURE(hz);
        CHECK(testing::rms(x[0], 12000, 24000) == doctest::Approx(0.5 / std::sqrt(2.0)).epsilon(0.005));
    }
    // a cubic distortion of 15 kHz makes 45 kHz, which would alias to 3 kHz without oversampling
    Oversampler4x os;
    os.prepare();
    auto x = sine(15000.0, 0.9f, 48000);
    for (float& v : x[0])
        v = os.process(v, [](float s) { return s * s * s; });
    CHECK(db(amplitudeAt(x[0], 3000.0, 24000, 48000)) < -100.0);
}

TEST_CASE("drives add harmonics, more with more drive")
{
    for (const auto* type : { &kOverdriveBlockDescriptor, &kDistortionBlockDescriptor, &kFuzzBlockDescriptor, &kBenderBlockDescriptor })
    {
        CAPTURE(type->typeId);
        auto block = make(*type);
        block->setParam(0, 10.0f);
        auto low = sine(220.0, 0.3f, 48000);
        testing::runBlock(*block, low);
        block->setParam(0, 100.0f);
        auto high = sine(220.0, 0.3f, 48000);
        testing::runBlock(*block, high);
        // the second to eighth harmonics relative to the fundamental
        auto harmonics = [](const std::vector<float>& x) {
            double sum = 0.0;
            for (int k = 2; k <= 8; ++k)
                sum += amplitudeAt(x, 220.0 * k, 24000, 48000);
            return sum / amplitudeAt(x, 220.0, 24000, 48000);
        };
        CHECK(harmonics(high[0]) > 0.1);
        CHECK(harmonics(high[0]) > harmonics(low[0]));
    }
}

TEST_CASE("drives keep aliasing low")
{
    // 4.7 kHz through maximum distortion: harmonics at 14.1 kHz, 23.5 kHz...; aliases land between them. Measure a
    // few alias frequencies against the fundamental.
    auto block = make(kDistortionBlockDescriptor);
    block->setParam(kDistParamDrive, 100.0f);
    block->setParam(kDistParamTone, 100.0f);
    auto x = sine(4700.0, 0.5f, 48000);
    testing::runBlock(*block, x);
    const double fundamental = amplitudeAt(x[0], 4700.0, 24000, 48000);
    // 5th harmonic 23.5 kHz is below Nyquist; the 7th (32.9 kHz) would alias to 15.1 kHz, the 9th (42.3 kHz) to
    // 5.7 kHz, the 11th (51.7 kHz) to 3.7 kHz
    for (const double alias : { 15100.0, 5700.0, 3700.0 })
    {
        CAPTURE(alias);
        CHECK(db(amplitudeAt(x[0], alias, 24000, 48000) / fundamental) < -60.0);
    }
}

TEST_CASE("drives don't leave DC, whatever their type")
{
    struct Case {
        const BlockDescriptor* type;
        int typeParam;
        int types;
    };
    for (const Case& c : { Case { &kOverdriveBlockDescriptor, kOdParamType, 3 },
                           Case { &kDistortionBlockDescriptor, kDistParamType, 3 },
                           Case { &kFuzzBlockDescriptor, kFuzzParamType, 3 },
                           Case { &kChainsawBlockDescriptor, kSawParamDrive, 1 },
                           Case { &kBenderBlockDescriptor, kBenderParamAttack, 1 },
                           Case { &kBoostBlockDescriptor, kBoostParamType, 3 } })
    {
        for (int t = 0; t < c.types; ++t)
        {
            CAPTURE(c.type->typeId);
            CAPTURE(t);
            auto block = make(*c.type);
            block->setParam(c.typeParam, static_cast<float>(t));
            block->setParam(0, c.type->params[0].max);
            auto x = sine(110.0, 0.5f, 96000);
            testing::runBlock(*block, x);
            double mean = 0.0;
            for (size_t i = 48000; i < 96000; ++i)
                mean += x[0][i];
            mean /= 48000.0;
            CHECK(std::fabs(mean) < 0.01);
        }
    }
}

TEST_CASE("octave fuzz doubles the frequency")
{
    auto block = make(kFuzzBlockDescriptor);
    block->setParam(kFuzzParamType, static_cast<float>(FuzzType::Octave));
    block->setParam(kFuzzParamTone, 100.0f);
    auto x = sine(220.0, 0.3f, 48000);
    testing::runBlock(*block, x);
    CHECK(amplitudeAt(x[0], 440.0, 24000, 48000) > 2.0 * amplitudeAt(x[0], 220.0, 24000, 48000));
}

TEST_CASE("octave fuzz has its octave at any playing level, and more fuzz isn't quieter")
{
    // (it was only there on signals hotter than a guitar's until 2026-12-24)
    auto play = [](float fuzz, double hz, float amplitude) {
        auto block = make(kFuzzBlockDescriptor);
        block->setParam(kFuzzParamType, static_cast<float>(FuzzType::Octave));
        block->setParam(kFuzzParamTone, 100.0f);
        block->setParam(kFuzzParamFuzz, fuzz);
        auto x = sine(hz, amplitude, 48000);
        testing::runBlock(*block, x);
        return x[0];
    };
    for (const float fuzz : { 10.0f, 60.0f, 100.0f })
        for (const float amplitude : { 0.01f, 0.05f, 0.15f })
        {
            CAPTURE(fuzz);
            CAPTURE(amplitude);
            const auto x = play(fuzz, 220.0, amplitude);
            CHECK(amplitudeAt(x, 440.0, 24000, 48000) > 1.4 * amplitudeAt(x, 220.0, 24000, 48000));
            CHECK(testing::rms(x, 24000, 48000) > 0.7 * amplitude / std::sqrt(2.0));
        }
}

TEST_CASE("starved fuzz gates small signals and lets loud ones through")
{
    auto level = [](float bias, float amplitude) {
        auto block = make(kFuzzBlockDescriptor);
        block->setParam(kFuzzParamBias, bias);
        auto x = sine(220.0, amplitude, 48000);
        testing::runBlock(*block, x);
        return db(testing::rms(x[0], 24000, 48000));
    };
    // 0.01 is a note's tail; 0.15 a loud pick
    CHECK(level(0.0f, 0.01f) < level(50.0f, 0.01f) - 30.0);
    CHECK(level(0.0f, 0.15f) > level(50.0f, 0.15f) - 6.0);
}

TEST_CASE("overdrive's Mix doesn't comb: the dry share is in step with the wet")
{
    // at 5.5 kHz the oversampler is half a period late, which used to notch a half dry mix
    for (int type = 0; type < 3; ++type)
    {
        CAPTURE(type);
        auto level = [type](float mix) {
            auto block = make(kOverdriveBlockDescriptor);
            block->setParam(kOdParamType, static_cast<float>(type));
            block->setParam(kOdParamTone, 100.0f);
            block->setParam(kOdParamMix, mix);
            auto x = sine(5500.0, 0.001f, 48000);
            testing::runBlock(*block, x);
            return amplitudeAt(x[0], 5500.0, 24000, 48000);
        };
        const double dry = level(0.0f), wet = level(100.0f);
        CHECK(dry == doctest::Approx(0.001).epsilon(0.02));
        // the wet's own phase turns some, but the two never cancel
        CHECK(level(50.0f) > 0.7 * std::max(dry, wet) * 0.5);
    }
}

TEST_CASE("changing a drive's type fades over, without a click")
{
    for (const auto* type : { &kOverdriveBlockDescriptor, &kDistortionBlockDescriptor, &kFuzzBlockDescriptor })
    {
        CAPTURE(type->typeId);
        auto block = make(*type);
        for (int t = 1; t <= 3; ++t)
        {
            auto part = sine(110.0, 0.0f, 9600); // silence: whatever comes out is the change's own
            block->setParam(3, static_cast<float>(t % 3));
            testing::runBlock(*block, part);
            for (const float v : part[0])
                REQUIRE(std::fabs(v) < 1e-5f);
        }
    }
}

TEST_CASE("treble boost has the Rangemaster's peak, not a shelf")
{
    auto level = [](double hz) {
        auto block = make(kBoostBlockDescriptor);
        block->setParam(kBoostParamType, static_cast<float>(BoostType::Treble));
        block->setParam(kBoostParamGain, 24.0f);
        auto x = sine(hz, 0.0001f, 48000);
        testing::runBlock(*block, x);
        return db(amplitudeAt(x[0], hz, 24000, 48000) / 0.0001);
    };
    const double peak = level(1500.0);
    CHECK(peak > 25.0);
    CHECK(peak < 34.0);
    CHECK(level(165.0) < peak - 17.0);
    CHECK(level(6000.0) < peak - 8.0);
}

TEST_CASE("drives sound the same at any sample rate")
{
    struct Case {
        const BlockDescriptor* type;
        int typeParam, choice;
    };
    for (const Case& c : { Case { &kOverdriveBlockDescriptor, kOdParamType, 0 },
                           Case { &kDistortionBlockDescriptor, kDistParamType, 0 },
                           Case { &kDistortionBlockDescriptor, kDistParamType, 2 },
                           Case { &kFuzzBlockDescriptor, kFuzzParamType, 0 },
                           Case { &kFuzzBlockDescriptor, kFuzzParamType, 1 },
                           Case { &kChainsawBlockDescriptor, kSawParamLow, 100 },
                           Case { &kBenderBlockDescriptor, kBenderParamBias, 50 },
                           Case { &kGatedFuzzBlockDescriptor, kGatedFuzzParamGate, 0 } })
    {
        CAPTURE(c.type->typeId);
        CAPTURE(c.choice);
        auto levels = [&c](double rate) {
            auto block = testing::createWithDefaults(*c.type, rate);
            block->setParam(c.typeParam, static_cast<float>(c.choice));
            const size_t length = static_cast<size_t>(rate);
            std::vector<std::vector<float>> x(1, std::vector<float>(length));
            for (size_t i = 0; i < length; ++i)
                x[0][i] = 0.1f * static_cast<float>(std::sin(2.0 * M_PI * 200.0 * static_cast<double>(i) / rate));
            testing::runBlock(*block, x);
            std::vector<double> result;
            for (const int k : { 1, 3, 9 }) // amplitudeAt() counts in 48 kHz samples
                result.push_back(db(amplitudeAt(x[0], 200.0 * k * kRate / rate, length / 2, length)));
            return result;
        };
        const auto at48 = levels(48000.0);
        for (const double rate : { 44100.0, 96000.0 })
        {
            CAPTURE(rate);
            const auto other = levels(rate);
            for (size_t k = 0; k < other.size(); ++k)
                CHECK(std::fabs(other[k] - at48[k]) < 0.5);
        }
    }
}

TEST_CASE("clean boost is clean and adds its gain")
{
    auto block = make(kBoostBlockDescriptor);
    block->setParam(kBoostParamGain, 12.0f);
    auto x = sine(1000.0, 0.1f, 48000);
    testing::runBlock(*block, x);
    CHECK(db(amplitudeAt(x[0], 1000.0, 24000, 48000) / 0.1) == doctest::Approx(12.0).epsilon(0.02));
    CHECK(db(amplitudeAt(x[0], 3000.0, 24000, 48000) / 0.1) < -80.0);
}

TEST_CASE("Blend keeps a bass's lows: clean at 0, and in between the two never cancel")
{
    struct Case {
        const BlockDescriptor* type;
        int blendParam, typeParam, choice;
    };
    for (const Case& c : { Case { &kDistortionBlockDescriptor, kDistParamBlend, kDistParamType, 0 },
                           Case { &kDistortionBlockDescriptor, kDistParamBlend, kDistParamType, 1 },
                           Case { &kDistortionBlockDescriptor, kDistParamBlend, kDistParamType, 2 },
                           Case { &kFuzzBlockDescriptor, kFuzzParamBlend, kFuzzParamType, 0 },
                           Case { &kFuzzBlockDescriptor, kFuzzParamBlend, kFuzzParamType, 1 },
                           Case { &kFuzzBlockDescriptor, kFuzzParamBlend, kFuzzParamType, 2 },
                           Case { &kGatedFuzzBlockDescriptor, kGatedFuzzParamBlend, -1, 0 },
                           Case { &kEnvDriveBlockDescriptor, kEnvDriveParamBlend, -1, 0 },
                           Case { &kChainsawBlockDescriptor, kSawParamBlend, -1, 0 },
                           Case { &kBenderBlockDescriptor, kBenderParamBlend, -1, 0 } })
    {
        CAPTURE(c.type->typeId);
        CAPTURE(c.choice);
        auto through = [&c](float blend, double hz) {
            auto block = make(*c.type);
            if (c.typeParam >= 0)
                block->setParam(c.typeParam, static_cast<float>(c.choice));
            block->setParam(0, 100.0f); // the most drive
            block->setParam(c.blendParam, blend);
            auto x = sine(hz, 0.1f, 48000);
            testing::runBlock(*block, x);
            return std::pair { db(amplitudeAt(x[0], hz, 24000, 48000) / 0.1), db(amplitudeAt(x[0], 3.0 * hz, 24000, 48000) / 0.1) };
        };
        for (const double hz : { 41.0, 82.0, 440.0, 3000.0 })
        {
            CAPTURE(hz);
            const auto [first, third] = through(0.0f, hz);
            CHECK(std::fabs(first) < 0.1);
            CHECK(third < -70.0);
        }
        // a bass's low strings, up to where a guitar's start: at worst 6 dB down (Metal lost 21, before the clean side's
        // phase went with the circuit's), and there's dirt
        for (const double hz : { 41.0, 55.0, 82.0, 110.0, 165.0 })
        {
            CAPTURE(hz);
            const auto [first, third] = through(50.0f, hz);
            CHECK(first > -6.0);
            CHECK(first < 4.0);
            CHECK(third > -45.0);
        }
    }
}

TEST_CASE("a drive saved before it had a Blend stays all driven")
{
    for (const auto& [type, param] : { std::pair { &kDistortionBlockDescriptor, static_cast<int>(kDistParamBlend) },
                                       std::pair { &kFuzzBlockDescriptor, static_cast<int>(kFuzzParamBlend) },
                                       std::pair { &kGatedFuzzBlockDescriptor, static_cast<int>(kGatedFuzzParamBlend) },
                                       std::pair { &kEnvDriveBlockDescriptor, static_cast<int>(kEnvDriveParamBlend) } })
    {
        CAPTURE(type->typeId);
        // its slot's unused parameter was saved as 0
        auto run = [&](const nlohmann::json& config, float blend) {
            auto block = type->create();
            block->prepare(kRate, 64);
            for (int p = 0; p < type->numParams; ++p)
                block->setParam(p, type->params[static_cast<size_t>(p)].def);
            block->setParam(param, blend);
            REQUIRE(block->configure(config));
            auto x = sine(110.0, 0.1f, 24000);
            testing::runBlock(*block, x);
            return x[0];
        };
        const auto old = run(nlohmann::json::object(), 0.0f), now = run({ { kDriveBlendKey, true } }, 100.0f);
        CHECK(old == now);
        CHECK(old != run({ { kDriveBlendKey, true } }, 0.0f));

        // and the window's version of the chain gets the default
        ChainState chain;
        BlockState block;
        block.typeId = type->typeId;
        block.params[static_cast<size_t>(param)] = 0.0f;
        chain.blocks.push_back(block);
        CHECK(migrateBlocks(chain).size() == 1);
        CHECK(chain.blocks[0].params[static_cast<size_t>(param)] == 1.0f);
        CHECK(migrateBlocks(chain).empty());
    }
}

TEST_CASE("the Gated Fuzz's gate leaves the clean side alone")
{
    auto level = [](float blend) {
        auto block = make(kGatedFuzzBlockDescriptor);
        block->setParam(kGatedFuzzParamGate, 100.0f); // -20 dB
        block->setParam(kGatedFuzzParamBlend, blend);
        auto x = sine(82.0, 0.02f, 48000);
        testing::runBlock(*block, x);
        return db(testing::rms(x[0], 24000, 48000));
    };
    CHECK(level(100.0f) < -90.0);
    CHECK(level(50.0f) == doctest::Approx(db(0.02 / std::sqrt(2.0))).epsilon(0.1));
}

TEST_CASE("the Chainsaw's and the Bender's defaults are as loud as the other distortions'")
{
    auto level = [](const BlockDescriptor& type) {
        auto block = make(type);
        auto x = sine(110.0, 0.06f, 48000);
        for (const double hz : { 220.0, 330.0, 550.0, 880.0, 1760.0 }) // a string's harmonics
            for (size_t i = 0; i < x[0].size(); ++i)
                x[0][i] += static_cast<float>(0.06 * 110.0 / hz * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate + hz));
        testing::runBlock(*block, x);
        return db(testing::rms(x[0], 24000, 48000));
    };
    const double distortion = level(kDistortionBlockDescriptor);
    CHECK(std::fabs(level(kChainsawBlockDescriptor) - distortion) < 6.0);
    CHECK(std::fabs(level(kBenderBlockDescriptor) - distortion) < 6.0);
}
