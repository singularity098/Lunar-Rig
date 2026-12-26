// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The delay pedals against how they should work: on time, in tune, at a steady level, and no clicks from their knobs
// (the review of 2026-12-25; docs/Architecture.md, decisions log 88). Each of these failed before it.

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/TempoSync.hpp"
#include "engine/blocks/AnalogDelayBlock.hpp"
#include "engine/blocks/CloudBlocks.hpp"
#include "engine/blocks/DelayBlock.hpp"
#include "engine/blocks/DelayFxBlocks.hpp"
#include "engine/blocks/DoppelgangerBlock.hpp"
#include "engine/blocks/EchoBlocks.hpp"
#include "engine/blocks/TimeFxBlocks.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/EchoParts.hpp"

#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
using Signal = std::vector<std::vector<float>>;

size_t ms(double t) { return static_cast<size_t>(std::lround(t * kRate / 1000.0)); }

Signal silence(double lengthMs, int channels = 1) { return Signal(channels, std::vector<float>(ms(lengthMs), 0.0f)); }

Signal sine(double hz, float level, double lengthMs, double soundsMs = 1e9)
{
    Signal x = silence(lengthMs);
    for (size_t i = 0; i < std::min(x[0].size(), ms(std::min(soundsMs, lengthMs))); ++i)
        x[0][i] = level * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
    return x;
}

Signal noise(float level, double lengthMs, int channels = 1)
{
    Signal x = silence(lengthMs, channels);
    uint32_t seed = 7;
    for (size_t i = 0; i < x[0].size(); ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        for (auto& channel : x)
            channel[i] = 2.0f * level * (static_cast<float>(seed >> 8) / 16777216.0f - 0.5f);
    }
    return x;
}

// Runs `x` through the block in buffers of 128, calling `before(sample)` ahead of each
void run(Block& block, Signal& x, const std::function<void(size_t)>& before = nullptr)
{
    for (size_t t = 0; t < x[0].size(); t += 128)
    {
        if (before)
            before(t);
        float* io[2] = { x[0].data() + t, x[x.size() > 1 ? 1 : 0].data() + t };
        block.process(io, static_cast<uint32_t>(x.size()), static_cast<uint32_t>(std::min<size_t>(128, x[0].size() - t)));
    }
}

std::unique_ptr<Block> make(const BlockDescriptor& type, std::initializer_list<std::pair<int, float>> params = {})
{
    std::unique_ptr<Block> block = testing::createWithDefaults(type, kRate);
    for (const auto& [index, value] : params)
        block->setParam(index, value);
    return block;
}

double toneAt(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    double re = 0.0, im = 0.0, sum = 0.0;
    for (size_t i = from; i < to; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - from) / static_cast<double>(to - from));
        const double a = 2.0 * M_PI * hz * static_cast<double>(i) / kRate;
        re += w * x[i] * std::cos(a);
        im += w * x[i] * std::sin(a);
        sum += w;
    }
    return 2.0 * std::hypot(re, im) / sum;
}

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-9)); }

// How much the level moves over a stretch, in dB, measured every 10 ms
double wavers(const std::vector<float>& x, size_t from, size_t to)
{
    double lo = 1e9, hi = 0.0;
    for (size_t t = from; t + ms(10) <= to; t += ms(10))
    {
        const double level = testing::rms(x, t, t + ms(10));
        lo = std::min(lo, level);
        hi = std::max(hi, level);
    }
    return db(hi) - db(lo);
}

// The loudest thing above 2.5 kHz: a click, if what's played has nothing there
double clickAt(const std::vector<float>& x, size_t from, size_t to)
{
    Biquad first, second;
    first.setHighPass(kRate, 2500.0);
    second.setHighPass(kRate, 2500.0);
    double peak = 0.0;
    for (size_t i = from > ms(20) ? from - ms(20) : 0; i < to; ++i)
    {
        const float y = second.process(first.process(x[i]));
        if (i >= from)
            peak = std::max<double>(peak, std::fabs(y));
    }
    return peak;
}

// Where the sound passes `level`, once per 20 ms
std::vector<size_t> hits(const std::vector<float>& x, float level)
{
    std::vector<size_t> found;
    for (size_t i = 0; i < x.size(); ++i)
        if (std::fabs(x[i]) > level && (found.empty() || i > found.back() + ms(20)))
            found.push_back(i);
    return found;
}

int noteNamed(const char* name)
{
    for (int i = 0; i < kDelayNoteCount; ++i)
        if (std::strcmp(delayNoteName(i), name) == 0)
            return i;
    return -1;
}

// The value of a synced time knob for a note
float knobFor(const ParamSpec& spec, const char* note)
{
    return spec.toValue(static_cast<float>(kDelayNoteCount - 1 - noteNamed(note)) / (kDelayNoteCount - 1));
}

} // namespace

TEST_CASE("a note that's too long for a delay is halved until it fits, so it stays on the beat")
{
    CHECK(noteMs(noteNamed("1/4"), 120.0, 2000.0) == doctest::Approx(500.0));
    CHECK(noteMs(noteNamed("1/1"), 90.0, 2000.0) == doctest::Approx(4000.0 / 3.0));
    CHECK(noteMs(noteNamed("1/1"), 60.0, 1000.0) == doctest::Approx(1000.0));
    CHECK(noteMs(noteNamed("1/2."), 90.0, 1000.0) == doctest::Approx(1000.0));

    // the Tape Echo's quarter at 90 BPM: 667 ms (it was cut off at 600)
    auto block = make(kTapeEchoBlockDescriptor, { { kTapeParamMix, 100.0f }, { kTapeParamWow, 0.0f }, { kTapeParamFeedback, 0.0f },
                                                  { kTapeParamTone, 20000.0f }, { kTapeParamSync, 1.0f } });
    block->setParam(kTapeParamTime, knobFor(kTapeEchoBlockDescriptor.params[kTapeParamTime], "1/4"));
    block->setTempo(90.0);
    Signal x = silence(1500.0);
    x[0][0] = 0.5f;
    run(*block, x);
    const auto found = hits(x[0], 0.1f);
    REQUIRE(found.size() == 1);
    CHECK(static_cast<double>(found[0]) == doctest::Approx(static_cast<double>(ms(666.7))).epsilon(0.002));
}

TEST_CASE("DelayTime: a small move glides, a big one fades, and both land on the exact time")
{
    DelayTime time;
    time.prepare(kRate);
    time.setMs(400.0);
    time.snap();
    CHECK(time.now() == 19200.0);

    time.setMs(410.0);
    double fastest = 0.0, before = time.now();
    for (int i = 0; i < 96000; ++i)
    {
        time.advance();
        fastest = std::max(fastest, std::fabs(time.now() - before));
        before = time.now();
    }
    CHECK(time.now() == 19680.0);
    CHECK(fastest > 0.0);
    CHECK(fastest <= DelayTime::kMaxBend);

    // half a second further: two reads, equal power, never anything in between
    time.setMs(910.0);
    for (int i = 0; i < 4800; ++i)
    {
        time.advance();
        time.read([](double at) {
            CHECK_UNARY(at == 19680.0 || at == 43680.0);
            return 0.0f;
        });
    }
    CHECK(time.now() == 43680.0);
}

TEST_CASE("turning Time a long way doesn't race the pitch, and the echo ends up in time")
{
    for (const BlockDescriptor* type : { &kDelayBlockDescriptor, &kDuckingDelayBlockDescriptor })
    {
        CAPTURE(type->typeId);
        const bool plain = type == &kDelayBlockDescriptor;
        const int timeParam = plain ? static_cast<int>(kDelayParamTime) : static_cast<int>(kDuckParamTime);
        const int mixParam = plain ? static_cast<int>(kDelayParamMix) : static_cast<int>(kDuckParamMix);
        auto block = make(*type, { { mixParam, 100.0f }, { timeParam, 400.0f } });
        Signal x = sine(440.0, 0.2f, 3000.0);
        run(*block, x, [&](size_t t) { block->setParam(timeParam, t < ms(1500) ? 400.0f : 800.0f); });
        // (it went from 440 Hz to 752, then down to 61)
        const double before = toneAt(x[0], 440.0, ms(1200), ms(1450));
        for (double t = 1540.0; t < 2800.0; t += 100.0)
        {
            CAPTURE(t);
            CHECK(toneAt(x[0], 440.0, ms(t), ms(t + 100.0)) > 0.4 * before);
        }
    }

    auto block = make(kDelayBlockDescriptor, { { kDelayParamMix, 100.0f }, { kDelayParamFeedback, 0.0f }, { kDelayParamTime, 1000.0f } });
    Signal x = silence(6000.0);
    x[0][ms(3000)] = 1.0f;
    run(*block, x, [&](size_t t) { block->setParam(kDelayParamTime, t < ms(500) ? 1000.0f : 2000.0f); });
    const auto found = hits(x[0], 0.2f);
    REQUIRE(found.size() == 1);
    CHECK(found[0] == ms(5000)); // (23 samples off, however long it had)
}

TEST_CASE("Delay: Spread stays the same from repeat to repeat, and low notes keep their lows")
{
    auto spread = make(kDelayBlockDescriptor, { { kDelayParamMix, 100.0f }, { kDelayParamFeedback, 80.0f }, { kDelayParamTime, 300.0f },
                                                { kDelayParamMode, static_cast<float>(DelayMode::Stereo) }, { kDelayParamSpread, 30.0f } });
    Signal x = silence(1300.0, 2);
    x[0][0] = x[1][0] = 1.0f;
    run(*spread, x);
    const auto left = hits(x[0], 0.05f), right = hits(x[1], 0.05f);
    REQUIRE(left.size() == 4);
    REQUIRE(right.size() == 4);
    for (size_t k = 0; k < 4; ++k)
    {
        CAPTURE(k);
        CHECK(static_cast<double>(left[k]) == doctest::Approx(static_cast<double>(ms(300.0 * (k + 1)))).epsilon(0.001));
        CHECK(static_cast<double>(right[k]) == doctest::Approx(static_cast<double>(ms(300.0 * (k + 1) + 30.0))).epsilon(0.001));
    }

    // a low E on a bass (41 Hz): four repeats at 80% lose 7.8 dB; they lost 19
    auto low = make(kDelayBlockDescriptor, { { kDelayParamMix, 100.0f }, { kDelayParamFeedback, 80.0f }, { kDelayParamTime, 500.0f },
                                             { kDelayParamTone, 20000.0f } });
    Signal y = sine(41.2, 0.2f, 3000.0, 400.0);
    run(*low, y);
    const double lost = db(testing::rms(y[0], ms(600), ms(800))) - db(testing::rms(y[0], ms(2600), ms(2800)));
    CHECK(lost > 7.0);
    CHECK(lost < 11.0);
}

TEST_CASE("Doppelganger: its echoes are the Delay's in level, whatever the effects do")
{
    const auto level = [](float flangeMix, float regen, float chorusMix) {
        auto block = make(kDoppelgangerBlockDescriptor, { { kDoppelParamMix, 100.0f }, { kDoppelParamFeedback, 45.0f }, { kDoppelParamTone, 20000.0f },
                                                          { kDoppelParamFlangeMix, flangeMix }, { kDoppelParamFlangeRegen, regen },
                                                          { kDoppelParamChorusMix, chorusMix } });
        Signal x = noise(0.2f, 6000.0);
        run(*block, x);
        return db(testing::rms(x[0], ms(2000), ms(6000)));
    };
    const double plain = level(0.0f, 0.0f, 0.0f);
    CHECK(std::fabs(level(100.0f, 0.0f, 0.0f) - plain) < 1.0);
    CHECK(std::fabs(level(100.0f, 70.0f, 0.0f) - plain) < 1.5);
    CHECK(std::fabs(level(0.0f, 0.0f, 100.0f) - plain) < 1.0);
}

TEST_CASE("Tape Echo: Feedback feeds itself at the top, and dies away at the middle, whatever the heads")
{
    const auto tail = [](float feedback, float heads) {
        auto block = make(kTapeEchoBlockDescriptor, { { kTapeParamMix, 100.0f }, { kTapeParamFeedback, feedback }, { kTapeParamHeads, heads } });
        Signal x = sine(330.0, 0.1f, 12000.0, 300.0);
        run(*block, x);
        double loudest = 0.0;
        for (const float v : x[0])
            loudest = std::max<double>(loudest, std::fabs(v));
        CHECK(loudest < 1.0);
        return db(testing::rms(x[0], ms(11000), ms(12000)));
    };
    for (const float heads : { 0.0f, 6.0f })
    {
        CAPTURE(heads);
        CHECK(tail(100.0f, heads) > -30.0); // (one head died away at any setting)
        CHECK(tail(60.0f, heads) < -60.0);
    }
}

TEST_CASE("Tape Echo: a turn of Time bends the pitch as the motor changes speed, and Wow is the tape's, not Time's")
{
    // the pitch seen, from the phase of the 440 Hz, in cents
    const auto pitch = [](const std::vector<float>& x, size_t from, size_t length) {
        size_t first = 0, last = 0;
        int count = 0;
        for (size_t i = from + 1; i < from + length; ++i)
            if (x[i - 1] < 0.0f && x[i] >= 0.0f)
            {
                if (count++ == 0)
                    first = i;
                last = i;
            }
        return count > 2 ? 1200.0 * std::log2((count - 1) * kRate / static_cast<double>(last - first) / 440.0) : -9999.0;
    };
    auto block = make(kTapeEchoBlockDescriptor, { { kTapeParamMix, 100.0f }, { kTapeParamWow, 0.0f }, { kTapeParamFeedback, 0.0f }, { kTapeParamTime, 300.0f } });
    Signal x = sine(440.0, 0.1f, 6000.0);
    run(*block, x, [&](size_t t) { block->setParam(kTapeParamTime, t < ms(1000) ? 300.0f : 500.0f); });
    CHECK(std::fabs(pitch(x[0], ms(700), ms(100))) < 3.0);
    double lowest = 0.0;
    for (double t = 1000.0; t < 3000.0; t += 50.0)
        lowest = std::min(lowest, pitch(x[0], ms(t), ms(50)));
    CHECK(lowest < -300.0); // slower: down, by no more than the change of speed (three to five: 884 cents)
    CHECK(lowest > -900.0);
    CHECK(std::fabs(pitch(x[0], ms(5500), ms(100))) < 3.0); // ... and back when all of it was recorded at that speed

    // full Wow, at a short and a long time: it was 6 cents at one and 300 at the other
    for (const auto& [time, heads] : { std::pair { 60.0f, 0.0f }, std::pair { 600.0f, 2.0f } })
    {
        CAPTURE(time);
        auto wow = make(kTapeEchoBlockDescriptor, { { kTapeParamMix, 100.0f }, { kTapeParamWow, 100.0f }, { kTapeParamFeedback, 0.0f },
                                                    { kTapeParamTime, time }, { kTapeParamHeads, heads } });
        Signal y = sine(440.0, 0.1f, 9000.0);
        run(*wow, y);
        double most = 0.0;
        for (double t = 2500.0; t < 8900.0; t += 50.0)
            most = std::max(most, std::fabs(pitch(y[0], ms(t), ms(50))));
        CHECK(most > 5.0);
        CHECK(most < 60.0);
    }
}

TEST_CASE("Analog Delay: the repeats come when Time says, whatever the chip, its clock and its filters")
{
    for (const float type : { 0.0f, 1.0f, 2.0f })
        for (const float time : { 50.0f, 300.0f, 700.0f })
        {
            CAPTURE(type);
            CAPTURE(time);
            auto block = make(kAnalogDelayBlockDescriptor, { { kAnalogParamMix, 100.0f }, { kAnalogParamMod, 0.0f }, { kAnalogParamFeedback, 0.0f },
                                                             { kAnalogParamType, type }, { kAnalogParamTime, time } });
            // a short burst of 500 Hz, found again by its likeness
            Signal x = silence(time + 100.0);
            std::vector<float> burst(ms(8));
            for (size_t i = 0; i < burst.size(); ++i)
                burst[i] = static_cast<float>(0.1 * std::sin(2.0 * M_PI * 500.0 * static_cast<double>(i) / kRate)
                                              * (0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / static_cast<double>(burst.size()))));
            std::copy(burst.begin(), burst.end(), x[0].begin());
            run(*block, x);
            size_t best = 0;
            double most = 0.0;
            for (size_t at = ms(time * 0.5); at + burst.size() < x[0].size(); ++at)
            {
                double like = 0.0;
                for (size_t i = 0; i < burst.size(); ++i)
                    like += x[0][at + i] * burst[i];
                if (like > most)
                {
                    most = like;
                    best = at;
                }
            }
            CHECK(std::fabs(static_cast<double>(best) - time * kRate / 1000.0) < kRate * 0.0005);
        }
}

TEST_CASE("Analog Delay: every repeat is darker than the one before, and a longer Time darkens them all")
{
    // the first and the third repeat of a tone, less the same at 400 Hz
    const auto repeat = [](float type, float time, double hz, int which) {
        const auto level = [&](double tone) {
            auto block = make(kAnalogDelayBlockDescriptor, { { kAnalogParamMix, 100.0f }, { kAnalogParamMod, 0.0f }, { kAnalogParamFeedback, 60.0f },
                                                             { kAnalogParamType, type }, { kAnalogParamTime, time }, { kAnalogParamDrive, 0.0f } });
            Signal x = sine(tone, 0.05f, time * 4.0, time * 0.6);
            run(*block, x);
            return db(toneAt(x[0], tone, ms(time * (which + 0.2)), ms(time * (which + 0.55))));
        };
        return level(hz) - level(400.0);
    };
    for (const float type : { 0.0f, 1.0f, 2.0f })
    {
        CAPTURE(type);
        CHECK(repeat(type, 300.0f, 3500.0, 1) < -5.0);
        CHECK(repeat(type, 300.0f, 1500.0, 1) > -4.0);
        CHECK(repeat(type, 300.0f, 2500.0, 3) < repeat(type, 300.0f, 2500.0, 1) - 3.0);
    }
    CHECK(repeat(0.0f, 600.0f, 1500.0, 1) < repeat(0.0f, 120.0f, 1500.0, 1) - 8.0);
    // Memory is the brightest, Carbon the darkest
    CHECK(repeat(1.0f, 300.0f, 3000.0, 1) > repeat(0.0f, 300.0f, 3000.0, 1) + 6.0);
    CHECK(repeat(0.0f, 300.0f, 3000.0, 1) > repeat(2.0f, 300.0f, 3000.0, 1) + 6.0);
}

TEST_CASE("Analog Delay: Feedback feeds itself at the top, no louder than playing, and dies away at the middle")
{
    const auto tail = [](float type, float feedback, float time) {
        auto block = make(kAnalogDelayBlockDescriptor, { { kAnalogParamMix, 100.0f }, { kAnalogParamFeedback, feedback }, { kAnalogParamType, type },
                                                         { kAnalogParamTime, time } });
        Signal x = sine(330.0, 0.1f, 12000.0, 300.0);
        run(*block, x);
        double loudest = 0.0;
        for (const float v : x[0])
            loudest = std::max<double>(loudest, std::fabs(v));
        CHECK(loudest < 0.7);
        return db(testing::rms(x[0], ms(11000), ms(12000)));
    };
    for (const float type : { 0.0f, 1.0f, 2.0f })
        for (const float time : { 40.0f, 300.0f, 700.0f })
        {
            CAPTURE(type);
            CAPTURE(time);
            CHECK(tail(type, 100.0f, time) > -30.0);
            CHECK(tail(type, 60.0f, time) < -45.0);
        }
}

TEST_CASE("Analog Delay: a turn of Time bends the pitch until what was in the chip is out, and Drive grits it")
{
    auto block = make(kAnalogDelayBlockDescriptor, { { kAnalogParamMix, 100.0f }, { kAnalogParamMod, 0.0f }, { kAnalogParamFeedback, 0.0f }, { kAnalogParamTime, 300.0f } });
    Signal x = sine(440.0, 0.1f, 2500.0);
    run(*block, x, [&](size_t t) { block->setParam(kAnalogParamTime, t < ms(1000) ? 300.0f : 200.0f); });
    CHECK(toneAt(x[0], 440.0, ms(700), ms(900)) > 0.08);
    CHECK(toneAt(x[0], 660.0, ms(1120), ms(1220)) > 0.035); // a clock half as fast again: a fifth up
    CHECK(toneAt(x[0], 440.0, ms(2000), ms(2200)) > 0.08);

    const auto dirt = [](float drive, float level) {
        auto driven = make(kAnalogDelayBlockDescriptor, { { kAnalogParamMix, 100.0f }, { kAnalogParamMod, 0.0f }, { kAnalogParamFeedback, 0.0f }, { kAnalogParamDrive, drive } });
        Signal y = sine(220.0, level, 2000.0);
        run(*driven, y);
        double harmonics = 0.0;
        for (const int k : { 2, 3, 5 })
            harmonics += toneAt(y[0], 220.0 * k, ms(1000), ms(2000));
        return harmonics / toneAt(y[0], 220.0, ms(1000), ms(2000));
    };
    CHECK(dirt(0.0f, 0.05f) < 0.02);
    CHECK(dirt(100.0f, 0.2f) > 0.1);
    CHECK(dirt(40.0f, 0.3f) > 2.0 * dirt(40.0f, 0.05f));
}

TEST_CASE("Ducking Delay: ducks for a guitar straight in, and Release takes as long after a soft note as after a loud one")
{
    const auto ducking = [](float level, double* release) {
        auto block = make(kDuckingDelayBlockDescriptor);
        Signal x = sine(196.0, level, 3000.0, 1000.0);
        float most = 0.0f;
        size_t back = 0;
        run(*block, x, [&](size_t t) {
            most = std::max(most, block->meter());
            if (t > ms(1000) && block->meter() > 1.5f) // a tenth of Duck's 15 dB
                back = t;
        });
        *release = static_cast<double>(back) / kRate * 1000.0 - 1000.0;
        return most;
    };
    double soft = 0.0, loud = 0.0;
    CHECK(ducking(0.05f, &soft) > 14.0f); // -26 dBFS
    CHECK(ducking(0.5f, &loud) > 14.0f);
    CHECK(soft == doctest::Approx(320.0).epsilon(0.2));
    CHECK(loud == doctest::Approx(soft).epsilon(0.1)); // (85 ms and 776)
}

TEST_CASE("Reverse Delay: every note comes back once, at its level, and every repeat of it is backwards")
{
    auto block = make(kReverseDelayBlockDescriptor, { { kRevDelayParamMix, 100.0f }, { kRevDelayParamTime, 400.0f }, { kRevDelayParamFeedback, 0.0f },
                                                      { kRevDelayParamTone, 20000.0f } });
    Signal x = silence(8000.0);
    const std::vector<double> at = { 500.0, 1900.0, 2030.0, 3777.0, 5200.0, 6400.0 };
    for (const double t : at)
        x[0][ms(t)] = 1.0f;
    const Signal dry = x;
    run(*block, x);
    const auto found = hits(x[0], 0.05f);
    CHECK(found.size() == at.size()); // (each came back twice)
    for (const size_t i : found)
        CHECK(std::fabs(x[0][i]) > 0.9);
    // the first after a silence is where a slice starts: two Times later. A second one 130 ms on comes that much sooner
    REQUIRE(found.size() == at.size());
    CHECK(static_cast<double>(found[0]) / 48.0 == doctest::Approx(1300.0).epsilon(0.003));
    CHECK(static_cast<double>(found[1]) / 48.0 == doctest::Approx(2030.0 + 800.0 - 260.0).epsilon(0.003));
    CHECK(static_cast<double>(found[2]) / 48.0 == doctest::Approx(1900.0 + 800.0).epsilon(0.003));

    // a rising sweep: it falls in every repeat (every other one rose)
    auto again = make(kReverseDelayBlockDescriptor, { { kRevDelayParamMix, 100.0f }, { kRevDelayParamTime, 400.0f }, { kRevDelayParamFeedback, 90.0f },
                                                      { kRevDelayParamTone, 20000.0f } });
    Signal y = silence(3000.0);
    double phase = 0.0;
    for (size_t i = 0; i < ms(300); ++i)
    {
        const double t = static_cast<double>(i) / static_cast<double>(ms(300));
        phase += 2.0 * M_PI * 400.0 * std::exp2(2.0 * t) / kRate; // 400 to 1600 Hz
        y[0][i + ms(200)] = 0.2f * static_cast<float>(std::sin(phase) * std::sin(M_PI * t));
    }
    run(*again, y);
    // its reverse sounds from 200 + 800 - 300 ms on, then every 400 ms
    for (int k = 0; k < 4; ++k)
    {
        CAPTURE(k);
        const double from = 700.0 + 400.0 * k;
        const auto part = [&](double a, double hz) { return toneAt(y[0], hz, ms(from + a), ms(from + a + 40.0)); };
        // near its start the highs, near its end the lows
        CHECK(part(55.0, 1130.0) + part(55.0, 1000.0) > 2.0 * (part(55.0, 565.0) + part(55.0, 500.0)));
        CHECK(part(205.0, 565.0) + part(205.0, 500.0) > 2.0 * (part(205.0, 1130.0) + part(205.0, 1000.0)));
    }
}

TEST_CASE("Reverse Delay: synced, the slices follow the song, and a note a little early is still whole")
{
    auto block = make(kReverseDelayBlockDescriptor, { { kRevDelayParamMix, 100.0f }, { kRevDelayParamFeedback, 0.0f }, { kRevDelayParamTone, 20000.0f },
                                                      { kRevDelayParamSync, 1.0f } });
    block->setParam(kRevDelayParamTime, knobFor(kReverseDelayBlockDescriptor.params[kRevDelayParamTime], "1/4"));
    // 120 BPM, a beat every 500 ms; the song starts 0.3 beats in, over a hum, so no note finds a silence
    Signal x = sine(100.0, 0.02f, 8000.0);
    const auto beat = [](int n) { return 500.0 * n - 150.0; };
    x[0][ms(beat(4))] += 1.0f;          // on the beat
    x[0][ms(beat(8) - 15.0)] += 1.0f;   // 15 ms early
    x[0][ms(beat(12) + 100.0)] += 1.0f; // well after it
    run(*block, x, [&](size_t t) {
        block->setTempo(120.0);
        block->setSongPosition(0.3 + static_cast<double>(t) / kRate * 2.0);
    });
    const auto found = hits(x[0], 0.4f);
    REQUIRE(found.size() == 3);
    CHECK(static_cast<double>(found[0]) / 48.0 == doctest::Approx(beat(6)).epsilon(0.001));
    CHECK(static_cast<double>(found[1]) / 48.0 == doctest::Approx(beat(10) + 15.0).epsilon(0.001));
    CHECK(static_cast<double>(found[2]) / 48.0 == doctest::Approx(beat(14) - 100.0).epsilon(0.001));
}

TEST_CASE("Pitch Delay: the repeats are in tune, steady and on time")
{
    for (const float shift : { 12.0f, 7.0f, -5.0f, -12.0f })
    {
        CAPTURE(shift);
        auto block = make(kPitchDelayBlockDescriptor, { { kPitchDelayParamMix, 100.0f }, { kPitchDelayParamShift, shift }, { kPitchDelayParamTime, 400.0f },
                                                        { kPitchDelayParamFeedback, 0.0f }, { kPitchDelayParamTone, 20000.0f } });
        Signal x = sine(330.0, 0.1f, 1800.0, 1200.0);
        run(*block, x);
        CHECK(db(toneAt(x[0], 330.0 * std::exp2(shift / 12.0), ms(600), ms(1500)) / 0.1) > -1.0); // (an octave up: -53)
        CHECK(wavers(x[0], ms(600), ms(1500)) < 3.0);                                            // (6 to 16 dB)
    }

    // plucks: the first repeat of each within a few ms of 400
    for (const float shift : { 12.0f, -12.0f })
    {
        CAPTURE(shift);
        auto block = make(kPitchDelayBlockDescriptor, { { kPitchDelayParamMix, 100.0f }, { kPitchDelayParamShift, shift }, { kPitchDelayParamTime, 400.0f },
                                                        { kPitchDelayParamFeedback, 0.0f }, { kPitchDelayParamTone, 20000.0f } });
        Signal x = silence(5000.0);
        std::vector<double> at;
        for (double t = 100.0; t < 4000.0; t += 430.0)
        {
            at.push_back(t);
            for (size_t i = 0; i < ms(150); ++i)
            {
                const double s = static_cast<double>(i) / kRate;
                for (int h = 1; h <= 6; ++h)
                    x[0][ms(t) + i] += static_cast<float>(0.1 / h * std::exp(-s / 0.03) * std::sin(2.0 * M_PI * 196.0 * h * s + h));
            }
        }
        run(*block, x);
        double late = 0.0;
        for (const double t : at)
        {
            size_t i = ms(t + 380.0);
            while (i < ms(t + 440.0) && std::fabs(x[0][i]) < 0.03f)
                ++i;
            late += static_cast<double>(i) / 48.0 - t - 400.0;
        }
        CHECK(std::fabs(late / static_cast<double>(at.size())) < 5.0); // (10 to 13)
    }
}

TEST_CASE("Beat Repeat: the repeats run into each other, and Slice can change while they do")
{
    // noise, held for ten repeats: as loud at the seams as between them
    auto block = make(kBeatRepeatBlockDescriptor, { { kRepeatParamSlice, 100.0f } });
    Signal x = noise(0.3f, 1600.0);
    const double level = testing::rms(x[0], 0, x[0].size());
    run(*block, x, [&](size_t t) { block->setParam(kRepeatParamRepeat, t >= ms(500) && t < ms(1500) ? 1.0f : 0.0f); });
    for (int k = 1; k < 9; ++k)
    {
        CAPTURE(k);
        const size_t seam = ms(500) + 128 * 0 + ms(100.0 * k);
        CHECK(db(testing::rms(x[0], seam - ms(8), seam + ms(4)) / level) > -2.0);
    }
    // each repeat is the same 100 ms
    for (size_t i = ms(620); i < ms(680); ++i)
        CHECK_UNARY(std::fabs(x[0][i] - x[0][i + ms(100)]) < 1e-4f);

    // a click 30 ms before the press: every 100 ms, then, once Slice is turned down, every 50
    auto turned = make(kBeatRepeatBlockDescriptor, { { kRepeatParamSlice, 100.0f } });
    Signal y = silence(1600.0);
    y[0][24064 - ms(30)] = 0.8f;
    run(*turned, y, [&](size_t t) {
        turned->setParam(kRepeatParamRepeat, t >= 24064 && t < ms(1500) ? 1.0f : 0.0f);
        turned->setParam(kRepeatParamSlice, t < ms(850) ? 100.0f : 50.0f);
    });
    const auto found = hits(y[0], 0.4f);
    REQUIRE(found.size() > 10);
    CHECK(found[2] - found[1] == ms(100));
    CHECK(found[found.size() - 1] - found[found.size() - 2] == ms(50));
}

TEST_CASE("Beat Repeat: pressed again right after a release, it repeats what was played, cleanly")
{
    auto block = make(kBeatRepeatBlockDescriptor, { { kRepeatParamSlice, 125.0f } });
    Signal x = sine(331.0, 0.2f, 3000.0);
    run(*block, x, [&](size_t t) {
        block->setParam(kRepeatParamRepeat, (t >= ms(1000) && t < ms(1500)) || (t >= ms(1540) && t < ms(2500)) ? 1.0f : 0.0f);
    });
    CHECK(db(clickAt(x[0], ms(1560), ms(2500)) / 0.2) < -40.0); // (-10)
}

TEST_CASE("Grain Cloud: about as loud as what's played, and Freeze doesn't click")
{
    for (const auto& [density, size] : { std::pair { 15.0f, 80.0f }, std::pair { 60.0f, 80.0f }, std::pair { 60.0f, 300.0f } })
    {
        CAPTURE(density);
        CAPTURE(size);
        auto block = make(kGrainCloudBlockDescriptor, { { kGrainParamMix, 100.0f }, { kGrainParamDensity, density }, { kGrainParamSize, size } });
        Signal x = noise(0.2f, 6000.0, 2);
        const double level = testing::rms(x[0], ms(2000), ms(6000));
        run(*block, x);
        CHECK(std::fabs(db(testing::rms(x[0], ms(2000), ms(6000)) / level)) < 3.0); // (-8)
    }
    // unscattered grains add up in step
    auto still = make(kGrainCloudBlockDescriptor, { { kGrainParamMix, 100.0f }, { kGrainParamDensity, 60.0f }, { kGrainParamSize, 200.0f },
                                                    { kGrainParamSpray, 0.0f }, { kGrainParamReverse, 0.0f }, { kGrainParamWidth, 0.0f } });
    Signal s = sine(220.0, 0.2f, 3000.0);
    const double level = testing::rms(s[0], ms(1000), ms(3000));
    run(*still, s);
    CHECK(std::fabs(db(testing::rms(s[0], ms(1000), ms(3000)) / level)) < 2.0);

    auto block = make(kGrainCloudBlockDescriptor, { { kGrainParamMix, 100.0f }, { kGrainParamReverse, 50.0f } });
    Signal x = sine(220.0, 0.2f, 6000.0);
    run(*block, x, [&](size_t t) { block->setParam(kGrainParamFreeze, (t / ms(700)) % 2 == 1 ? 1.0f : 0.0f); });
    CHECK(db(clickAt(x[0], ms(600), ms(6000)) / 0.2) < -40.0); // (-11)
}

TEST_CASE("Tape Stop: let go before it has stopped, it doesn't click")
{
    for (const double hold : { 100.0, 200.0, 400.0, 700.0 })
        for (const float start : { 0.0f, 300.0f })
        {
            CAPTURE(hold);
            CAPTURE(start);
            auto block = make(kTapeStopBlockDescriptor, { { kTapeStopParamStartTime, start } });
            Signal x = sine(220.0, 0.2f, 3000.0);
            const Signal dry = x;
            run(*block, x, [&](size_t t) { block->setParam(kTapeStopParamStop, t >= ms(500) && t < ms(500.0 + hold) ? 1.0f : 0.0f); });
            CHECK(db(clickAt(x[0], ms(490), ms(3000)) / 0.2) < -40.0); // (-5)
            // and it's back on what's being played
            for (size_t i = ms(2000); i < ms(3000); ++i)
                CHECK_UNARY(x[0][i] == dry[0][i]);
        }
}

TEST_CASE("Bouncing Ball: Rise always builds up to its last bounce, Time after the one before")
{
    auto block = make(kBounceDelayBlockDescriptor, { { kBounceParamMix, 100.0f }, { kBounceParamGravity, 0.0f }, { kBounceParamBounces, 5.0f },
                                                     { kBounceParamTime, 1000.0f }, { kBounceParamDirection, 1.0f }, { kBounceParamTone, 16000.0f },
                                                     { kBounceParamSpread, 0.0f } });
    Signal x = silence(12000.0);
    x[0][0] = 1.0f;
    run(*block, x);
    const auto found = hits(x[0], 0.02f);
    REQUIRE(found.size() >= 2);
    CHECK(static_cast<double>(found.back() - found[found.size() - 2]) / 48.0 == doctest::Approx(1000.0).epsilon(0.005));
    CHECK(std::fabs(x[0][found.back()]) > 0.55f); // (the last ones had been cut off: a quarter of that)
}

TEST_CASE("Pattern Delay: the pitched taps are on the grid too, in tune and steady")
{
    for (const float pitch : { 1.0f, 2.0f, 3.0f })
    {
        CAPTURE(pitch);
        const double ratio = pitch == 1.0f ? 2.0 : (pitch == 2.0f ? 0.5 : std::exp2(7.0 / 12.0));
        auto block = make(kPatternDelayBlockDescriptor, { { kPatternParamMix, 100.0f }, { kPatternParamTime, 200.0f }, { kPatternParamFeedback, 0.0f },
                                                          { kPatternParamPitch, pitch }, { kPatternParamTone, 16000.0f }, { kPatternParamSpread, 0.0f } });
        for (int k = 0; k < kPatternTaps; ++k)
            block->setParam(kPatternParamTap1 + k, k == 1 ? 100.0f : 0.0f);
        Signal x = sine(330.0, 0.1f, 2000.0);
        run(*block, x);
        CHECK(db(toneAt(x[0], 330.0 * ratio, ms(700), ms(1900)) / 0.1) > -1.5);
        CHECK(wavers(x[0], ms(700), ms(1900)) < 3.0); // (6 to 8 dB)
        size_t start = 0;
        while (std::fabs(x[0][start]) < 0.02f)
            ++start;
        CHECK(std::fabs(static_cast<double>(start) / 48.0 - 400.0) < 8.0); // (11 to 15 late)
    }
}

TEST_CASE("the delay pedals' knobs don't click")
{
    for (const BlockDescriptor* type : { &kDelayBlockDescriptor, &kDoppelgangerBlockDescriptor, &kTapeEchoBlockDescriptor, &kAnalogDelayBlockDescriptor, &kDuckingDelayBlockDescriptor,
                                         &kReverseDelayBlockDescriptor, &kGrainCloudBlockDescriptor, &kBounceDelayBlockDescriptor,
                                         &kPatternDelayBlockDescriptor })
        for (int p = 0; p < type->numParams; ++p)
        {
            CAPTURE(type->typeId);
            const std::string name = type->params[p].name;
            CAPTURE(name);
            const ParamSpec& spec = type->params[p];
            auto block = make(*type);
            // in stereo, the sides different
            Signal x = sine(220.0, 0.2f, 3000.0);
            x.push_back(sine(330.0, 0.1f, 3000.0)[0]);
            // between a third and two thirds of its way (a choice or a switch: its first and its next)
            const bool steps = spec.scale == ParamScale::Choice || spec.scale == ParamScale::Toggle;
            const float a = steps ? spec.min : spec.toValue(0.35f), b = steps ? spec.min + 1.0f : spec.toValue(0.65f);
            run(*block, x, [&](size_t t) { block->setParam(p, t < ms(1500) || (t > ms(1900) && t < ms(2300)) ? a : b); });
            for (const auto& side : x)
                CHECK(db(clickAt(side, ms(1480), ms(3000)) / 0.2) < -28.0); // (-13 to +4 dB, the worst of them)
        }
}
