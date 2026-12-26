// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Modulation pedals against the circuits they're after (docs/Architecture.md 4.11, "The Modulation pedals,
// reviewed"): the faults the review found stay gone

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/BarberPoleBlock.hpp"
#include "engine/blocks/ChorusBlock.hpp"
#include "engine/blocks/CloudBlocks.hpp"
#include "engine/blocks/DoublerBlock.hpp"
#include "engine/blocks/FlangerBlock.hpp"
#include "engine/dsp/ModVoices.hpp"
#include "engine/blocks/PhaserBlock.hpp"
#include "engine/blocks/RhythmBlocks.hpp"
#include "engine/blocks/RingModBlock.hpp"
#include "engine/blocks/RotaryBlock.hpp"
#include "engine/blocks/TextureBlocks.hpp"
#include "engine/blocks/TremoloBlock.hpp"
#include "engine/blocks/WarbleBlock.hpp"
#include "engine/dsp/Biquad.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <initializer_list>
#include <random>
#include <utility>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
using Signal = std::vector<std::vector<float>>;
using Knobs = std::initializer_list<std::pair<int, float>>;

std::unique_ptr<Block> make(const BlockDescriptor& type, Knobs knobs, double rate = kRate)
{
    auto block = testing::createWithDefaults(type, rate);
    for (const auto& [index, value] : knobs)
        block->setParam(index, value);
    return block;
}

Signal tone(double hz, float amplitude, double seconds, int channels = 1, double rate = kRate)
{
    Signal x(channels, std::vector<float>(static_cast<size_t>(seconds * rate)));
    for (auto& ch : x)
        for (size_t i = 0; i < ch.size(); ++i)
            ch[i] = amplitude * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / rate));
    return x;
}

Signal noise(float amplitude, double seconds, int channels = 1)
{
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> dist(-amplitude, amplitude);
    Signal x(1, std::vector<float>(static_cast<size_t>(seconds * kRate)));
    for (float& v : x[0])
        v = dist(rng);
    x.resize(static_cast<size_t>(channels), x[0]);
    return x;
}

double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

double level(const std::vector<float>& x, double fromSeconds, double toSeconds)
{
    return testing::rms(x, static_cast<size_t>(fromSeconds * kRate), static_cast<size_t>(toSeconds * kRate));
}

// A standing effect's gain in dB at frequencies evenly apart in pitch, from its impulse response
std::vector<double> response(Block& block, double low, double high, int points)
{
    Signal x(1, std::vector<float>(24000, 0.0f));
    x[0][0] = 0.01f;
    testing::runBlock(block, x);
    std::vector<double> gains;
    for (int p = 0; p < points; ++p)
    {
        const double hz = low * std::pow(high / low, static_cast<double>(p) / (points - 1));
        const std::complex<double> turn = std::polar(1.0, -2.0 * M_PI * hz / kRate);
        std::complex<double> at = 1.0, sum = 0.0;
        for (float v : x[0])
        {
            sum += static_cast<double>(v) * at;
            at *= turn;
        }
        gains.push_back(db(std::abs(sum) / 0.01));
    }
    return gains;
}

// A tone's level and frequency every cycle, from where it crosses zero going up
struct Cycle {
    double seconds, hz, peak;
};

std::vector<Cycle> cycles(const std::vector<float>& x)
{
    std::vector<Cycle> result;
    double last = -1.0;
    float peak = 0.0f;
    for (size_t i = 1; i < x.size(); ++i)
    {
        peak = std::max(peak, std::fabs(x[i]));
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double at = static_cast<double>(i) - x[i] / static_cast<double>(x[i] - x[i - 1]);
            if (last >= 0.0)
                result.push_back({ at / kRate, kRate / (at - last), peak });
            last = at;
            peak = 0.0f;
        }
    }
    return result;
}

// What's left of a signal at `hz` with a Hann window over all of it
std::complex<double> spectrumAt(const std::vector<float>& x, size_t from, double hz)
{
    const size_t length = x.size() - from;
    const std::complex<double> turn = std::polar(1.0, -2.0 * M_PI * hz / kRate);
    const std::complex<double> windowTurn = std::polar(1.0, 2.0 * M_PI / static_cast<double>(length));
    std::complex<double> at = 1.0, window = 1.0, sum = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        sum += static_cast<double>(x[from + i]) * (0.5 - 0.5 * window.real()) * at;
        at *= turn;
        window *= windowTurn;
    }
    return sum * 4.0 / static_cast<double>(length);
}

} // namespace

TEST_CASE("flanger and phaser are heard, and as loud, at any Feedback")
{
    // With only the feedback turned over below zero, the peaks filled the notches: at -65% nothing was left of either
    for (float feedback = -90.0f; feedback <= 90.0f; feedback += 15.0f)
    {
        CAPTURE(feedback);
        for (const bool phaser : { false, true })
        {
            CAPTURE(phaser);
            auto block = phaser ? make(kPhaserBlockDescriptor, { { kPhaserParamDepth, 0.0f }, { kPhaserParamFeedback, feedback } })
                                : make(kFlangerBlockDescriptor, { { kFlangerParamDepth, 0.0f }, { kFlangerParamFeedback, feedback } });
            auto gains = response(*block, 100.0, 5000.0, 120);
            double power = 0.0;
            for (double g : gains)
                power += std::pow(10.0, g / 10.0) / 120.0;
            std::sort(gains.begin(), gains.end());
            CHECK(gains[115] - gains[4] > 10.0);
            CHECK(std::fabs(0.5 * db(power)) < 2.0);
            // and the lows and the highs stay
            CHECK(response(*block, 40.0, 60.0, 2)[0] > -9.0);
            if (phaser)
                CHECK(response(*block, 9000.0, 12000.0, 2)[0] > -9.0);
        }
    }
}

TEST_CASE("flanger at full Feedback holds a loud note back instead of clipping it")
{
    auto block = make(kFlangerBlockDescriptor, { { kFlangerParamDepth, 0.0f }, { kFlangerParamFeedback, 95.0f } });
    // right at a peak of the comb; it came out 3.7 dB over full scale
    auto x = tone(2000.0 / 3.0, 0.2f, 1.0);
    testing::runBlock(*block, x);
    CHECK(level(x[0], 0.5, 1.0) < 0.4);
    CHECK(level(x[0], 0.5, 1.0) > 0.2);
}

TEST_CASE("phaser's resonance is where its notches are, and nowhere else")
{
    // A sample's delay in the feedback made it ring at 6 to 10 kHz as well, as loud as the real peak
    for (const PhaserType type : { PhaserType::Stages4, PhaserType::Stages6, PhaserType::Stages8, PhaserType::Stages12 })
    {
        CAPTURE(static_cast<int>(type));
        auto block = make(kPhaserBlockDescriptor, { { kPhaserParamDepth, 0.0f },
                                                    { kPhaserParamFeedback, 90.0f },
                                                    { kPhaserParamType, static_cast<float>(type) } });
        const auto mids = response(*block, 200.0, 2000.0, 200);
        const auto highs = response(*block, 5500.0, 15000.0, 100);
        const double resonance = *std::max_element(mids.begin(), mids.end());
        CHECK(resonance > 10.0);
        CHECK(*std::max_element(highs.begin(), highs.end()) < resonance - 6.0);
    }
}

TEST_CASE("vibrato's pitch swings smoothly instead of jumping between two notes")
{
    auto block = make(kChorusBlockDescriptor, { { kChorusParamType, static_cast<float>(ChorusType::Vibrato) },
                                                { kChorusParamRate, 5.0f },
                                                { kChorusParamTone, 20000.0f } });
    auto x = tone(1000.0, 0.3f, 2.0);
    testing::runBlock(*block, x);
    double most = 0.0;
    std::vector<double> bends;
    for (const Cycle& c : cycles(x[0]))
        if (c.seconds > 1.0)
            bends.push_back(std::fabs(1200.0 * std::log2(c.hz / 1000.0)));
    for (double b : bends)
        most = std::max(most, b);
    CHECK(most > 40.0);
    const auto far = std::count_if(bends.begin(), bends.end(), [&](double b) { return b > 0.8 * most; });
    // a sine spends 41% of its time that far out; the triangle's slopes were there 96% of it
    CHECK(static_cast<double>(far) / static_cast<double>(bends.size()) < 0.5);
}

TEST_CASE("chorus: Dimension never cancels itself, and Tri is wide")
{
    // its two lines met in opposite phase once a sweep, and the wet side was gone
    for (const double hz : { 200.0, 440.0, 1000.0, 2300.0 })
    {
        CAPTURE(hz);
        auto block = make(kChorusBlockDescriptor, { { kChorusParamType, static_cast<float>(ChorusType::Dimension) },
                                                    { kChorusParamMix, 100.0f },
                                                    { kChorusParamDepth, 100.0f },
                                                    { kChorusParamTone, 20000.0f } });
        auto x = tone(hz, 0.3f, 3.0);
        testing::runBlock(*block, x);
        double lowest = 1.0;
        for (const Cycle& c : cycles(x[0]))
            if (c.seconds > 0.5)
                lowest = std::min(lowest, c.peak / 0.3);
        CHECK(lowest > 0.3);
    }
    auto block = make(kChorusBlockDescriptor, { { kChorusParamType, static_cast<float>(ChorusType::Tri) }, { kChorusParamMix, 100.0f } });
    auto x = noise(0.3f, 3.0, 2);
    testing::runBlock(*block, x);
    double both = 0.0, left = 0.0, right = 0.0;
    for (size_t i = 24000; i < x[0].size(); ++i)
    {
        both += x[0][i] * x[1][i];
        left += x[0][i] * x[0][i];
        right += x[1][i] * x[1][i];
    }
    CHECK(both / std::sqrt(left * right) < 0.6);
}

TEST_CASE("barber pole: deep notches in every octave, one past each pitch a cycle, the way it says")
{
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        for (int stages = 0; stages < 3; ++stages)
        {
            CAPTURE(stages);
            for (const double hz : { 110.0, 330.0, 990.0, 2970.0, 7000.0 })
            {
                CAPTURE(hz);
                auto block = make(kBarberPoleBlockDescriptor, { { kBarberParamRate, 1.0f },
                                                                { kBarberParamFeedback, 0.0f },
                                                                { kBarberParamStages, static_cast<float>(stages) } }, rate);
                auto x = tone(hz, 0.3f, 3.0, 1, rate);
                testing::runBlock(*block, x);
                // the tone's level every 20 ms from half a second on: how many times it dips, and how far
                const auto window = static_cast<size_t>(0.02 * rate);
                double deepest = 1.0;
                int dips = 0;
                bool in = false;
                for (size_t t = 25 * window; t + window <= x[0].size(); t += window)
                {
                    const double now = testing::rms(x[0], t, t + window) / (0.3 / std::sqrt(2.0));
                    deepest = std::min(deepest, now);
                    if (now < 0.5 && !in)
                        ++dips;
                    in = now < 0.5 || (in && now < 0.8);
                }
                CHECK(deepest < 0.12);
                CHECK(dips >= 2);
                CHECK(dips <= 3);
            }
        }
    }
    // Up: a notch comes to a low note before a higher one close by; Down: after
    for (const bool down : { false, true })
    {
        CAPTURE(down);
        double when[2] {};
        for (int k = 0; k < 2; ++k)
        {
            auto block = make(kBarberPoleBlockDescriptor, { { kBarberParamRate, 0.5f },
                                                            { kBarberParamFeedback, 0.0f },
                                                            { kBarberParamDirection, down ? 1.0f : 0.0f } });
            auto x = tone(k == 0 ? 500.0 : 600.0, 0.3f, 4.0);
            testing::runBlock(*block, x);
            double least = 1.0;
            for (size_t t = 24000; t < 24000 + 96000; t += 480)
            {
                const double now = testing::rms(x[0], t, t + 480);
                if (now < least)
                {
                    least = now;
                    when[k] = static_cast<double>(t) / 96000.0; // in cycles of the sweep
                }
            }
        }
        double after = when[1] - when[0];
        after -= std::round(after);
        CHECK((down ? -after : after) > 0.02);
    }
}

TEST_CASE("tremolo: Square is as sharp at any Rate, and Opto drops fast and comes back slower")
{
    const auto gains = [](TremoloType type, float hz) {
        auto block = make(kTremoloBlockDescriptor, { { kTremParamType, static_cast<float>(type) },
                                                     { kTremParamRate, hz },
                                                     { kTremParamDepth, 100.0f } });
        Signal x(1, std::vector<float>(static_cast<size_t>(3.0 * kRate / hz), 1.0f));
        testing::runBlock(*block, x);
        return x[0];
    };
    // the time it takes between 10 and 90%, down and up, in ms
    const auto edges = [](const std::vector<float>& g) {
        std::pair<double, double> ms { 0.0, 0.0 };
        size_t high = 0, low = 0;
        for (size_t i = g.size() / 3; i < g.size(); ++i)
        {
            if (g[i] > 0.9f)
            {
                if (low > high)
                    ms.second = static_cast<double>(i - low) / kRate * 1000.0;
                high = i;
            }
            else if (g[i] < 0.1f)
            {
                if (high > low)
                    ms.first = static_cast<double>(i - high) / kRate * 1000.0;
                low = i;
            }
        }
        return ms;
    };
    // it took a fixed share of the cycle: 128 ms at 0.5 Hz
    for (const float hz : { 0.5f, 2.0f, 8.0f })
    {
        CAPTURE(hz);
        const auto square = edges(gains(TremoloType::Square, hz));
        CHECK(square.first > 1.0);
        CHECK(square.first < 6.0);
        CHECK(square.second < 6.0);
    }
    // the lamp lights the photocell, which shorts the signal to ground at once and lets go slowly
    const auto g = gains(TremoloType::Opto, 4.0f);
    const auto opto = edges(g);
    CHECK(opto.first > 0.5);
    CHECK(opto.first < 25.0);
    CHECK(opto.second > 1.3 * opto.first);
    CHECK(*std::max_element(g.begin() + 12000, g.end()) > 0.95f);
}

TEST_CASE("slicer: a step at 0% is silent, and the edges don't click")
{
    auto block = make(kSlicerBlockDescriptor, { { kSlicerParamStep1, 100.0f },
                                                { kSlicerParamStep1 + 1, 0.0f },
                                                { kSlicerParamSteps, 0.0f }, // two steps
                                                { kSlicerParamTime, 200.0f },
                                                { kSlicerParamSmooth, 50.0f },
                                                { kSlicerParamDepth, 100.0f } });
    auto x = tone(200.0, 0.3f, 2.0);
    testing::runBlock(*block, x);
    // the gate is open or shut for at least a third of each step
    double quietest = 1.0, loudest = 0.0;
    for (size_t t = 48000; t + 2400 <= x[0].size(); t += 480)
    {
        const double now = testing::rms(x[0], t, t + 2400);
        quietest = std::min(quietest, now);
        loudest = std::max(loudest, now);
    }
    CHECK(quietest < 1e-6);
    CHECK(loudest == doctest::Approx(0.3 / std::sqrt(2.0)).epsilon(0.02));
}

TEST_CASE("rotary: loudest as the horn comes past, between its sharpest and its flattest")
{
    // a rotor is loudest facing you, and there it's neither coming nor going; ours was loudest at its flattest
    for (const double hz : { 200.0, 3000.0 })
    {
        CAPTURE(hz);
        auto block = make(kRotaryBlockDescriptor, { { kRotaryParamSpeed, 1.0f }, { kRotaryParamWidth, 0.0f } });
        auto x = tone(hz, 0.3f, 4.0);
        testing::runBlock(*block, x);
        // the turn's part of the level and of the pitch
        const double turn = hz < 800.0 ? 6.7 * 0.85 : 6.7;
        std::complex<double> loud = 0.0, sharp = 0.0;
        double meanPeak = 0.0;
        const auto all = cycles(x[0]);
        for (const Cycle& c : all)
            meanPeak += c.peak / static_cast<double>(all.size());
        for (const Cycle& c : all)
        {
            if (c.seconds < 1.0)
                continue;
            const std::complex<double> at = std::polar(1.0, -2.0 * M_PI * turn * c.seconds);
            loud += (c.peak - meanPeak) * at;
            sharp += (c.hz - hz) * at;
        }
        const double apart = std::arg(loud / sharp) * 180.0 / M_PI;
        CHECK(std::fabs(std::fabs(apart) - 90.0) < 20.0);
    }
}

TEST_CASE("rotary: the horn is up to speed in a second or two, the drum in five or so, and Drive adds no level")
{
    const auto fastAfter = [](double hz) {
        auto block = make(kRotaryBlockDescriptor, { { kRotaryParamWidth, 0.0f } });
        auto settle = tone(hz, 0.3f, 0.5);
        testing::runBlock(*block, settle);
        block->setParam(kRotaryParamSpeed, 1.0f);
        auto x = tone(hz, 0.3f, 10.0);
        testing::runBlock(*block, x);
        // when the pitch first swings as far as it does at full speed: it grows with the speed
        double most = 0.0;
        const auto all = cycles(x[0]);
        for (const Cycle& c : all)
            if (c.seconds > 9.0)
                most = std::max(most, std::fabs(c.hz - hz));
        for (const Cycle& c : all)
            if (c.seconds > 0.02 && std::fabs(c.hz - hz) > 0.9 * most)
                return c.seconds;
        return 10.0;
    };
    const double horn = fastAfter(3000.0), drum = fastAfter(200.0);
    CHECK(horn > 0.6);
    CHECK(horn < 2.2);
    CHECK(drum > 2.5);
    CHECK(drum < 7.0);

    double levels[2];
    for (int k = 0; k < 2; ++k)
    {
        auto block = make(kRotaryBlockDescriptor, { { kRotaryParamDrive, k * 100.0f } });
        auto x = noise(0.08f, 3.0);
        testing::runBlock(*block, x);
        levels[k] = level(x[0], 0.5, 3.0);
    }
    CHECK(std::fabs(db(levels[1] / levels[0])) < 3.0); // was 10 dB louder
}

TEST_CASE("doubler: a single take leaves both sides as loud, and a stereo sound its sides")
{
    for (const float width : { 0.0f, 50.0f, 100.0f })
    {
        CAPTURE(width);
        auto block = make(kDoublerBlockDescriptor, { { kDoublerParamWidth, width }, { kDoublerParamTone, 20000.0f } });
        auto x = noise(0.3f, 3.0, 2);
        testing::runBlock(*block, x);
        CHECK(std::fabs(db(level(x[0], 0.5, 3.0) / level(x[1], 0.5, 3.0))) < 1.2); // the right was 4 dB louder
    }
    // what's only on the sides has no mono sum, so no doubles: it goes through as it is
    auto block = make(kDoublerBlockDescriptor, {});
    auto x = tone(500.0, 0.3f, 0.5, 2);
    for (float& v : x[1])
        v = -v;
    const auto in = x;
    testing::runBlock(*block, x);
    for (size_t i = 0; i < x[0].size(); i += 97)
    {
        CHECK(x[0][i] == doctest::Approx(in[0][i]).epsilon(1e-4));
        CHECK(x[1][i] == doctest::Approx(in[1][i]).epsilon(1e-4));
    }
}

TEST_CASE("ring mod: as loud as what comes in, and no tones but the sums and differences")
{
    for (const float wave : { 0.0f, 1.0f })
    {
        CAPTURE(wave);
        for (const float mix : { 50.0f, 100.0f })
        {
            auto block = make(kRingModBlockDescriptor, { { kRingParamWave, wave }, { kRingParamMix, mix } });
            auto x = noise(0.3f, 2.0);
            const auto in = x;
            testing::runBlock(*block, x);
            CHECK(std::fabs(db(level(x[0], 0.5, 2.0) / level(in[0], 0.5, 2.0))) < 0.6);
        }
    }
    // a square carrier's harmonics past half the sample rate folded back, 27 dB under the note
    auto block = make(kRingModBlockDescriptor, { { kRingParamWave, 1.0f }, { kRingParamFrequency, 2931.0f } });
    auto x = tone(440.0, 0.3f, 2.0);
    testing::runBlock(*block, x);
    double stray = 0.0;
    for (int k = 9; k < 40; k += 2) // where the harmonics from the 9th up fold to
    {
        for (const double side : { -440.0, 440.0 })
        {
            const double hz = k * 2931.0 + side;
            const double folded = std::fabs(hz - kRate * std::round(hz / kRate));
            if (hz > kRate / 2.0 && folded < 20000.0)
                stray = std::max(stray, std::abs(spectrumAt(x[0], 48000, folded)));
        }
    }
    CHECK(db(stray / 0.3) < -55.0);
}

TEST_CASE("warble: Drive changes the sound, not the loudness")
{
    double levels[3];
    for (int k = 0; k < 3; ++k)
    {
        auto block = make(kWarbleBlockDescriptor, { { kWarbleParamDrive, 50.0f * static_cast<float>(k) }, { kWarbleParamTone, 20000.0f } });
        auto x = tone(220.0, 0.12f * static_cast<float>(std::sqrt(2.0)), 2.0);
        testing::runBlock(*block, x);
        levels[k] = level(x[0], 0.5, 2.0);
    }
    CHECK(std::fabs(db(levels[1] / levels[0])) < 1.5);
    CHECK(std::fabs(db(levels[2] / levels[0])) < 1.5);
}

TEST_CASE("swarm: Drift bends the voices by about the cents it says")
{
    // they bent by a tenth of them, and by less the smaller the Spread
    for (const float drift : { 15.0f, 40.0f })
    {
        for (const float spread : { 2.0f, 30.0f })
        {
            CAPTURE(drift);
            CAPTURE(spread);
            auto block = make(kSwarmBlockDescriptor, { { kSwarmParamDrift, drift },
                                                       { kSwarmParamSpread, spread },
                                                       { kSwarmParamSpeed, 2.0f },
                                                       { kSwarmParamBuzz, 0.0f },
                                                       { kSwarmParamTone, 20000.0f },
                                                       { kSwarmParamMix, 100.0f } });
            auto x = tone(1000.0, 0.3f, 5.0);
            testing::runBlock(*block, x);
            // how far the tone's energy lies from 1 kHz: the voices' mean square bend
            double energy = 0.0, square = 0.0;
            for (double hz = 940.0; hz <= 1060.0; hz += 0.5)
            {
                const double power = std::norm(spectrumAt(x[0], 48000, hz));
                const double cents = 1200.0 * std::log2(hz / 1000.0);
                energy += power;
                square += power * cents * cents;
            }
            const double bend = std::sqrt(square / energy); // the most they bend is about twice this
            CHECK(2.0 * bend > 0.6 * drift);
            CHECK(2.0 * bend < 1.4 * drift);
        }
    }
}

TEST_CASE("chaos mod: Width is heard from the first seconds on")
{
    // the two sides' attractors started a hair apart and took ten seconds to part, minutes at a slow Speed
    for (const float width : { 0.0f, 100.0f })
    {
        CAPTURE(width);
        auto block = make(kChaosModBlockDescriptor, { { kChaosParamWidth, width }, { kChaosParamFilter, 100.0f } });
        auto x = noise(0.3f, 4.0, 2);
        testing::runBlock(*block, x);
        double apart = 0.0;
        for (double t = 0.5; t < 3.9; t += 0.1)
            apart = std::max(apart, std::fabs(db(level(x[0], t, t + 0.1) / level(x[1], t, t + 0.1))));
        CHECK((width > 0.0f ? apart > 3.0 : apart < 0.01));
    }
}

TEST_CASE("chorus and flanger: Dry Lows leaves a bass's low notes alone, and the highs in the effect")
{
    // how far a held tone's level swings while the effect goes round, dB
    auto swing = [](const BlockDescriptor& type, int dryLows, float hz, double note) {
        auto block = make(type, { { dryLows, hz }, { 0, 2.0f } }); // Rate 2 Hz
        auto x = tone(note, 0.1f, 2.5);
        testing::runBlock(*block, x);
        double low = 1e9, high = 0.0;
        for (size_t from = 24000; from + 2400 <= x[0].size(); from += 1200)
        {
            const double level = testing::rms(x[0], from, from + 2400);
            low = std::min(low, level);
            high = std::max(high, level);
        }
        return std::pair { db(high) - db(low), db(high) - db(0.1 / std::sqrt(2.0)) };
    };
    for (const auto& [type, param] : { std::pair { &kChorusBlockDescriptor, static_cast<int>(kChorusParamDryLows) },
                                       std::pair { &kFlangerBlockDescriptor, static_cast<int>(kFlangerParamDryLows) } })
    {
        CAPTURE(type->typeId);
        // low E on a bass: still, and at its own level
        const auto [low, level] = swing(*type, param, 300.0f, 41.2);
        CHECK(low < 0.6);
        CHECK(std::fabs(level) < 0.7);
        // two octaves over the knob the effect is as it was
        const double off = swing(*type, param, DryLows::kOffHz, 1200.0).first, on = swing(*type, param, 300.0f, 1200.0).first;
        CHECK(off > 3.0);
        CHECK(on > 0.6 * off);
    }
}

TEST_CASE("the modulation pedals are dry at Mix 0")
{
    const std::pair<const BlockDescriptor*, int> pedals[] = {
        { &kChorusBlockDescriptor, kChorusParamMix },         { &kFlangerBlockDescriptor, kFlangerParamMix },
        { &kPhaserBlockDescriptor, kPhaserParamMix },         { &kBarberPoleBlockDescriptor, kBarberParamMix },
        { &kRotaryBlockDescriptor, kRotaryParamMix },         { &kDoublerBlockDescriptor, kDoublerParamMix },
        { &kRingModBlockDescriptor, kRingParamMix },          { &kWarbleBlockDescriptor, kWarbleParamMix },
        { &kSwarmBlockDescriptor, kSwarmParamMix },           { &kChaosModBlockDescriptor, kChaosParamMix },
    };
    for (const auto& pedal : pedals)
    {
        CAPTURE(pedal.first->typeId);
        auto block = make(*pedal.first, { { pedal.second, 0.0f } });
        if (pedal.first == &kChorusBlockDescriptor)
            block->setParam(kChorusParamDryLows, 200.0f);
        if (pedal.first == &kFlangerBlockDescriptor)
            block->setParam(kFlangerParamDryLows, 200.0f);
        auto x = noise(0.3f, 0.5, 2);
        const auto in = x;
        testing::runBlock(*block, x);
        float most = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (size_t i = 0; i < x[0].size(); ++i)
                most = std::max(most, std::fabs(x[ch][i] - in[ch][i]));
        CHECK(most < 1e-5f);
    }
}

TEST_CASE("turning a modulation pedal's knobs doesn't click")
{
    struct Turn {
        const BlockDescriptor* type;
        int param;
        float from, to;
    };
    const Turn turns[] = {
        { &kChorusBlockDescriptor, kChorusParamType, 0.0f, 3.0f },
        { &kChorusBlockDescriptor, kChorusParamType, 1.0f, 2.0f },
        { &kChorusBlockDescriptor, kChorusParamTone, 1000.0f, 20000.0f },
        { &kChorusBlockDescriptor, kChorusParamDryLows, 20.0f, 400.0f },
        { &kFlangerBlockDescriptor, kFlangerParamDryLows, 400.0f, 20.0f },
        { &kPhaserBlockDescriptor, kPhaserParamType, 3.0f, 0.0f },
        { &kPhaserBlockDescriptor, kPhaserParamType, 0.0f, 4.0f },
        { &kBarberPoleBlockDescriptor, kBarberParamStages, 0.0f, 2.0f },
        { &kBarberPoleBlockDescriptor, kBarberParamDirection, 0.0f, 1.0f },
        { &kDoublerBlockDescriptor, kDoublerParamVoices, 0.0f, 1.0f },
        { &kDoublerBlockDescriptor, kDoublerParamTone, 20000.0f, 1000.0f },
        { &kWarbleBlockDescriptor, kWarbleParamTone, 1000.0f, 20000.0f },
        { &kSwarmBlockDescriptor, kSwarmParamVoices, 0.0f, 3.0f },
        { &kSwarmBlockDescriptor, kSwarmParamSpread, 2.0f, 40.0f },
        { &kSwarmBlockDescriptor, kSwarmParamDrift, 0.0f, 60.0f },
        { &kChaosModBlockDescriptor, kChaosParamFilter, 100.0f, 0.0f },
        { &kChaosModBlockDescriptor, kChaosParamCutoff, 200.0f, 8000.0f },
        { &kChaosModBlockDescriptor, kChaosParamVolume, 0.0f, 100.0f },
    };
    for (const Turn& turn : turns)
    {
        CAPTURE(turn.type->typeId);
        CAPTURE(turn.param);
        CAPTURE(turn.from);
        auto block = make(*turn.type, { { turn.param, turn.from } });
        auto before = tone(200.0, 0.3f, 1.0), after = before;
        testing::runBlock(*block, before);
        block->setParam(turn.param, turn.to);
        testing::runBlock(*block, after); // (the tone goes on: a whole number of cycles)
        std::vector<float> x = before[0];
        x.insert(x.end(), after[0].begin(), after[0].end());
        // what a 200 Hz tone has no business with: everything above 6 kHz
        Biquad high[3];
        for (Biquad& filter : high)
            filter.setHighPass(kRate, 6000.0);
        float worst = 0.0f;
        for (size_t i = 0; i < x.size(); ++i)
        {
            float v = x[i];
            for (Biquad& filter : high)
                v = filter.process(v);
            if (i > 47000 && i < 60000)
                worst = std::max(worst, std::fabs(v));
        }
        CHECK(db(worst) < -55.0);
    }
}
