// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The reverb pedals' engines (dsp/ReverbTank, Diffuser, EchoCloud, SpectralHold) and what each pedal should do with them:
// what a reverb is judged by, measured on its impulse response

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/TempoSync.hpp"
#include "engine/blocks/AmbientBlocks.hpp"
#include "engine/blocks/DelayBlock.hpp"
#include "engine/blocks/ResonatorBlocks.hpp"
#include "engine/blocks/ReverbBlock.hpp"
#include "engine/blocks/ReverseReverbBlock.hpp"
#include "engine/blocks/SpringReverbBlock.hpp"
#include "engine/TempoSync.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/EchoCloud.hpp"
#include "engine/dsp/ReverbTank.hpp"
#include "engine/dsp/SpectralHold.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
using Signal = std::vector<std::vector<float>>;

size_t ms(double milliseconds, double rate = kRate)
{
    return static_cast<size_t>(milliseconds * rate / 1000.0);
}

double db(double ratio)
{
    return 20.0 * std::log10(std::max(ratio, 1e-12));
}

Signal silence(double seconds, int channels = 1, double rate = kRate)
{
    return Signal(static_cast<size_t>(channels), std::vector<float>(ms(1000.0 * seconds, rate), 0.0f));
}

void addSine(Signal& x, double hz, float level, double fromMs, double toMs, double rate = kRate)
{
    for (auto& ch : x)
        for (size_t i = ms(fromMs, rate); i < std::min(ch.size(), ms(toMs, rate)); ++i)
            ch[i] += level * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / rate));
}

// A picked note: harmonics fading, the higher ones faster
void addPick(Signal& x, double hz, float level, double atMs, double seconds = 1.0, double rate = kRate)
{
    for (auto& ch : x)
        for (size_t i = ms(atMs, rate); i < ch.size(); ++i)
        {
            const double t = static_cast<double>(i - ms(atMs, rate)) / rate;
            double v = 0.0;
            for (int h = 1; h <= 6; ++h)
                v += std::sin(2.0 * M_PI * hz * h * t) / h * std::exp(-t * (1.0 + 0.3 * h) / seconds);
            ch[i] += static_cast<float>(level * v * (1.0 - std::exp(-t / 0.0007)));
        }
}

Signal band(const Signal& x, double hz, double q = 1.4)
{
    Signal y = x;
    for (auto& ch : y)
    {
        Biquad high, low;
        high.setHighPass(kRate, hz / 1.35, 0.9 * q);
        low.setLowPass(kRate, hz * 1.35, 0.9 * q);
        for (float& v : ch)
            v = low.process(high.process(v));
    }
    return y;
}

// RT60 from the energy left after each moment (Schroeder), between 5 and 30 dB down
double decayTime(const std::vector<float>& x, double rate = kRate)
{
    std::vector<double> left(x.size() + 1, 0.0);
    for (size_t i = x.size(); i-- > 0;)
        left[i] = left[i + 1] + static_cast<double>(x[i]) * x[i];
    const auto at = [&](double down) {
        const double limit = left[0] * std::pow(10.0, -down / 10.0);
        return static_cast<double>(std::find_if(left.begin(), left.end(), [limit](double v) { return v < limit; }) - left.begin());
    };
    return 60.0 / 25.0 * (at(30.0) - at(5.0)) / rate;
}

// How densely the echoes follow each other around a moment (Abel and Huang's normalized echo density): 1 is as dense as
// noise, a few clear echoes near 0
double echoDensity(const std::vector<float>& x, size_t centre, size_t window)
{
    double power = 0.0;
    const size_t from = centre - window / 2;
    for (size_t i = from; i < from + window; ++i)
        power += static_cast<double>(x[i]) * x[i];
    const double sigma = std::sqrt(power / static_cast<double>(window));
    size_t beyond = 0;
    for (size_t i = from; i < from + window; ++i)
        beyond += std::fabs(x[i]) > sigma ? 1 : 0;
    return static_cast<double>(beyond) / static_cast<double>(window) / 0.3173;
}

// The level of one frequency over time (a Hann window every 50 ms)
std::vector<double> levels(const std::vector<float>& x, double hz, double fromMs, double toMs, double windowMs = 200.0)
{
    std::vector<double> out;
    const size_t n = ms(windowMs);
    for (size_t start = ms(fromMs); start + n <= std::min(x.size(), ms(toMs)); start += ms(50.0))
    {
        std::complex<double> sum = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / static_cast<double>(n));
            const double angle = 2.0 * M_PI * hz * static_cast<double>(i) / kRate;
            sum += w * x[start + i] * std::complex<double>(std::cos(angle), -std::sin(angle));
        }
        out.push_back(4.0 * std::abs(sum) / static_cast<double>(n));
    }
    return out;
}

double meanOf(const std::vector<double>& v)
{
    double sum = 0.0;
    for (double x : v)
        sum += x;
    return sum / static_cast<double>(v.size());
}

// How much a level moves: its standard deviation in dB
double wobble(const std::vector<double>& v)
{
    double mean = 0.0, square = 0.0;
    for (double x : v)
        mean += db(x) / static_cast<double>(v.size());
    for (double x : v)
        square += (db(x) - mean) * (db(x) - mean) / static_cast<double>(v.size());
    return std::sqrt(square);
}

// What's above 3 kHz: a click in a low tone shows there
double clickPeak(const std::vector<float>& x, double fromMs, double toMs)
{
    Biquad first, second;
    first.setHighPass(kRate, 3000.0, 0.5412);
    second.setHighPass(kRate, 3000.0, 1.3066);
    float peak = 0.0f;
    for (size_t i = 0; i < std::min(x.size(), ms(toMs)); ++i)
    {
        const float v = second.process(first.process(x[i]));
        if (i >= ms(fromMs))
            peak = std::max(peak, std::fabs(v));
    }
    return db(peak);
}

std::unique_ptr<Block> make(const BlockDescriptor& descriptor, std::initializer_list<std::pair<int, float>> params, double rate = kRate)
{
    auto block = testing::createWithDefaults(descriptor, rate);
    for (const auto& [index, value] : params)
        block->setParam(index, value);
    return block;
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// The engines

TEST_CASE("reverb tank: every band decays in the time it's given, and it's dense from the start")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        ReverbTank tank;
        tank.prepare(rate, 130.0, 40.0);
        ReverbTank::Shape shape;
        shape.shortestMs = 30.0;
        shape.longestMs = 85.0;
        shape.diffusionMs = 20.0;
        tank.setShape(shape);
        ReverbTank::Decay decay;
        decay.low = 3.0;
        decay.mid = 2.0;
        decay.high = 0.8;
        tank.setDecay(decay);
        std::vector<float> left(ms(3500.0, rate)), right(left.size());
        {
            testing::AllocationGuard guard;
            for (size_t i = 0; i < left.size(); ++i)
                tank.process(i == 0 ? 1.0f : 0.0f, i == 0 ? 1.0f : 0.0f, left[i], right[i]);
            CHECK(guard.count() == 0);
        }
        const auto inBand = [&](double from, double to) {
            Biquad high, low;
            high.setHighPass(rate, from);
            low.setLowPass(rate, to);
            std::vector<float> y = left;
            for (float& v : y)
                v = low.process(high.process(v));
            return decayTime(y, rate);
        };
        CHECK(inBand(20.0, 90.0) == doctest::Approx(3.0).epsilon(0.12));
        CHECK(inBand(800.0, 1200.0) == doctest::Approx(2.0).epsilon(0.08));
        CHECK(inBand(7500.0, 9000.0) == doctest::Approx(0.8).epsilon(0.15));
        CHECK(echoDensity(left, ms(60.0, rate), ms(40.0, rate)) > 0.7); // (its level falls quickly there, which counts against it)
        CHECK(echoDensity(left, ms(500.0, rate), ms(40.0, rate)) > 0.93);

        // the sides have nothing in common
        double both = 0.0, l2 = 0.0, r2 = 0.0;
        for (size_t i = 0; i < left.size(); ++i)
        {
            both += static_cast<double>(left[i]) * right[i];
            l2 += static_cast<double>(left[i]) * left[i];
            r2 += static_cast<double>(right[i]) * right[i];
        }
        CHECK(std::fabs(both) / std::sqrt(l2 * r2) < 0.15);
    }
}

TEST_CASE("echo cloud: as loud whatever its length, along its envelope, and gone after it")
{
    double loudness[2] = {};
    int k = 0;
    for (double length : { 200.0, 2000.0 })
    {
        CAPTURE(length);
        EchoCloud cloud;
        cloud.prepare(kRate, 2500.0);
        cloud.set(length, [](double place) { return place; });
        std::vector<double> power(ms(2500.0));
        for (size_t i = 0; i < power.size(); ++i)
        {
            Diffuser::Channels out;
            const float x = i == 0 ? 1.0f : 0.0f;
            cloud.process(x, x, out);
            for (float v : out)
                power[i] += static_cast<double>(v) * v;
        }
        const auto sum = [&](double from, double to) {
            double s = 0.0;
            for (size_t i = ms(from * length); i < ms(to * length); ++i)
                s += power[i];
            return s;
        };
        loudness[k++] = sum(0.0, 1.01);
        CHECK(sum(0.5, 1.01) > 4.0 * sum(0.0, 0.5)); // rising: 7 to 1
        double after = 0.0;
        for (size_t i = ms(1.02 * length + 2.0); i < power.size(); ++i)
            after += power[i];
        CHECK(after == 0.0);
    }
    CHECK(loudness[0] == doctest::Approx(loudness[1]).epsilon(0.05));
}

TEST_CASE("spectral hold: a chord's partials, at their pitch and level for as long as you like")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        SpectralHold hold;
        hold.prepare(rate);
        hold.setFades(10.0, 100.0);
        const double notes[3] = { 82.41, 103.83, 123.47 }; // a third and a fifth, down low
        Signal x = silence(1.0, 1, rate);
        for (double hz : notes)
            addSine(x, hz, 0.1f, 0.0, 1000.0, rate);
        x[0].resize(ms(21000.0, rate), 0.0f);
        std::vector<float> left(x[0].size()), right(x[0].size());
        testing::AllocationGuard guard;
        const auto cut = static_cast<uint32_t>(ms(900.0, rate)), rest = static_cast<uint32_t>(x[0].size()) - cut;
        hold.process(x[0].data(), x[0].data(), left.data(), right.data(), cut);
        CHECK(hold.partials() == 0);
        hold.capture(false);
        hold.process(x[0].data() + cut, x[0].data() + cut, left.data() + cut, right.data() + cut, rest);
        CHECK(guard.count() == 0);
        CHECK(hold.pads() == 1);
        // twenty seconds on: each note's level, over two seconds (half a hertz apart)
        const size_t n = ms(2000.0, rate), from = left.size() - n;
        for (double hz : notes)
        {
            CAPTURE(hz);
            const auto at = [&](double f) {
                std::complex<double> sum = 0.0;
                for (size_t i = 0; i < n; ++i)
                {
                    const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i) / static_cast<double>(n));
                    const double angle = 2.0 * M_PI * f * static_cast<double>(i) / rate;
                    sum += w * left[from + i] * std::complex<double>(std::cos(angle), -std::sin(angle));
                }
                return 4.0 * std::abs(sum) / static_cast<double>(n);
            };
            CHECK(std::fabs(db(at(hz) / 0.1)) < 2.5);
            CHECK(at(hz) > at(hz * 1.004)); // within 4 cents
            CHECK(at(hz) > at(hz / 1.004));
        }
        hold.release();
        Signal y = silence(0.5, 1, rate);
        hold.process(y[0].data(), y[0].data(), left.data(), right.data(), static_cast<uint32_t>(y[0].size()));
        CHECK(hold.pads() == 0);
        CHECK(testing::rms(left, ms(300.0, rate), ms(500.0, rate)) == 0.0);
    }
}

TEST_CASE("spectral hold: silence holds nothing, and switched on and off quickly it keeps up")
{
    SpectralHold hold;
    hold.prepare(kRate);
    hold.setFades(10.0, 10000.0);
    std::vector<float> x(ms(500.0), 0.0f), left(x.size()), right(x.size());
    hold.capture(false);
    hold.process(x.data(), x.data(), left.data(), right.data(), static_cast<uint32_t>(x.size()));
    CHECK(hold.pads() == 0);
    CHECK(testing::rms(left, 0, left.size()) == 0.0);
    hold.release();

    // ten notes, each held for half a second: the last one is always there, though the ones before fade for 10 s
    for (int k = 0; k < 10; ++k)
    {
        const double hz = 200.0 + 37.0 * k;
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = 0.2f * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
        hold.process(x.data(), x.data(), left.data(), right.data(), static_cast<uint32_t>(x.size()));
        hold.capture(false);
        std::fill(x.begin(), x.end(), 0.0f);
        hold.process(x.data(), x.data(), left.data(), right.data(), static_cast<uint32_t>(x.size()));
        CHECK(hold.pads() <= SpectralHold::kPads);
        CAPTURE(hz);
        CHECK(meanOf(levels(left, hz, 250.0, 500.0)) > 0.1);
        hold.release();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Reverb

TEST_CASE("reverb types: a plate is dense at once, a room in a moment, a hall builds up; all ring for Decay")
{
    const auto impulse = [](ReverbType type) {
        auto block = make(kReverbBlockDescriptor, { { kReverbParamType, static_cast<float>(type) }, { kReverbParamDecay, 2.0f },
                                                    { kReverbParamPreDelay, 0.0f }, { kReverbParamDamping, 30.0f }, { kReverbParamMix, 100.0f } });
        Signal x = silence(3.5, 2);
        x[0][0] = x[1][0] = 1.0f;
        testing::runBlock(*block, x);
        return x;
    };
    const Signal room = impulse(ReverbType::Room), hall = impulse(ReverbType::Hall), plate = impulse(ReverbType::Plate);
    for (const Signal* x : { &room, &hall, &plate })
    {
        CHECK(decayTime(band(*x, 1000.0)[0]) == doctest::Approx(2.0).epsilon(0.1));
        CHECK(decayTime(band(*x, 250.0)[0]) == doctest::Approx(2.1).epsilon(0.15));
        CHECK(decayTime(band(*x, 6000.0)[0]) < 1.8);
        CHECK(echoDensity((*x)[0], ms(150.0), ms(40.0)) > 0.85);
    }
    // (they were at 0.24, 0.09 and 0.41 s before they were this dense)
    CHECK(echoDensity(plate[0], ms(25.0), ms(20.0)) > 0.8);
    CHECK(echoDensity(room[0], ms(50.0), ms(30.0)) > 0.75);
    // when each is at its loudest
    const auto peak = [](const Signal& x) {
        size_t best = 0;
        double most = 0.0;
        for (size_t k = 0; k < 30; ++k)
            if (const double r = testing::rms(x[0], ms(10.0 * k), ms(10.0 * (k + 1))); r > most)
            {
                most = r;
                best = k;
            }
        return 10.0 * static_cast<double>(best);
    };
    CHECK(peak(plate) <= 30.0);
    CHECK(peak(room) <= 30.0);
    CHECK(peak(hall) >= 40.0);
    CHECK(peak(hall) <= 120.0);
}

TEST_CASE("reverb keeps a held note steady, and Type, Pre-Delay, Decay and Damping change without a click")
{
    for (int type = 0; type < 3; ++type)
    {
        CAPTURE(type);
        auto block = make(kReverbBlockDescriptor, { { kReverbParamType, static_cast<float>(type) }, { kReverbParamMix, 100.0f } });
        Signal x = silence(8.0);
        addSine(x, 220.0, 0.2f, 0.0, 8000.0);
        testing::runBlock(*block, x);
        CHECK(wobble(levels(x[0], 220.0, 4000.0, 8000.0)) < 1.5); // (it was up to 5.5 dB)
    }
    for (const auto& [param, value] : { std::pair<int, float> { kReverbParamType, 2.0f }, { kReverbParamPreDelay, 40.0f },
                                        { kReverbParamDecay, 8.0f }, { kReverbParamDamping, 90.0f } })
    {
        CAPTURE(param);
        auto block = make(kReverbBlockDescriptor, { { kReverbParamMix, 100.0f } });
        Signal x = silence(3.0), y;
        addSine(x, 220.0, 0.2f, 0.0, 3000.0);
        y = { std::vector<float>(x[0].begin() + static_cast<long>(ms(2000.0)), x[0].end()) };
        x[0].resize(ms(2000.0));
        testing::runBlock(*block, x);
        block->setParam(param, value);
        testing::runBlock(*block, y);
        x[0].insert(x[0].end(), y[0].begin(), y[0].end());
        CHECK(clickPeak(x[0], 1990.0, 2500.0) < -52.0); // (Type's was at -18 dB, Pre-Delay's at -38)
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Spring

TEST_CASE("spring reverb: chirps that arrive after a crossing, lows first, nothing above the springs' limit")
{
    auto block = make(kSpringReverbBlockDescriptor, { { kSpringParamMix, 100.0f }, { kSpringParamDwell, 0.0f }, { kSpringParamTone, 16000.0f } });
    Signal x = silence(2.0);
    x[0][0] = 0.5f;
    testing::runBlock(*block, x);
    const double all = testing::rms(x[0], 0, ms(300.0));
    CHECK(all > 0.0001);
    // nothing before the first spring's crossing
    CHECK(testing::rms(x[0], 0, ms(20.0)) < 0.01 * all);
    // the lows arrive first: where each band is loudest over the first crossing
    const auto arrival = [&](double hz) {
        const Signal y = band(x, hz, 1.8);
        size_t best = 0;
        double most = 0.0;
        for (size_t k = 25; k < 90; ++k)
            if (const double r = testing::rms(y[0], ms(static_cast<double>(k)), ms(k + 3.0)); r > most)
            {
                most = r;
                best = k;
            }
        return static_cast<double>(best);
    };
    CHECK(arrival(3200.0) > arrival(800.0) + 3.0);
    // the mirror image of the chirps above the limit is gone
    std::vector<float> high = x[0];
    for (int k = 0; k < 4; ++k)
    {
        Biquad filter;
        filter.setHighPass(kRate, 10000.0, 0.7071);
        for (float& v : high)
            v = filter.process(v);
    }
    CHECK(testing::rms(high, ms(30.0), ms(500.0)) < 0.002 * testing::rms(x[0], ms(30.0), ms(500.0))); // (it was 0.05)
}

// ---------------------------------------------------------------------------------------------------------------------
// Shimmer

TEST_CASE("shimmer climbs by its interval, and holds the climbing notes steady")
{
    const double ratios[] = { 2.0, 1.5, 3.0, 4.0, 0.5 };
    for (int interval = 0; interval < 5; ++interval)
    {
        CAPTURE(interval);
        const double shifted = 262.0 * ratios[interval];
        double level[2];
        for (int on = 0; on < 2; ++on)
        {
            auto block = make(kShimmerBlockDescriptor, { { kShimmerParamMix, 100.0f }, { kShimmerParamShimmer, on * 50.0f }, { kShimmerParamDecay, 4.0f },
                                                         { kShimmerParamInterval, static_cast<float>(interval) }, { kShimmerParamLowCut, 20.0f },
                                                         { kShimmerParamTone, 16000.0f } });
            Signal x = silence(7.0, 2);
            addSine(x, 262.0, 0.2f, 0.0, 7000.0);
            testing::runBlock(*block, x);
            const std::vector<double> left = levels(x[0], shifted, 3000.0, 7000.0), right = levels(x[1], shifted, 3000.0, 7000.0);
            level[on] = std::hypot(meanOf(left), meanOf(right));
            if (on == 1 && interval != 4) // (an octave down lands on the loop's low cut)
                CHECK(std::min(wobble(left), wobble(right)) < 4.0); // (it was 5.6 dB and more)
        }
        CHECK(level[1] > 5.0 * level[0]);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Bloom and gated

TEST_CASE("bloom reverb is loudest where Bloom says, as loud whatever it says")
{
    std::vector<double> loudness;
    for (float bloom : { 400.0f, 1200.0f, 3000.0f })
    {
        CAPTURE(bloom);
        auto block = make(kBloomReverbBlockDescriptor, { { kBloomParamMix, 100.0f }, { kBloomParamBloom, bloom } });
        Signal x = silence(8.0);
        x[0][0] = 1.0f;
        testing::runBlock(*block, x);
        double most = 0.0, at = 0.0;
        for (double t = 0.0; t < 7800.0; t += 50.0)
            if (const double r = testing::rms(x[0], ms(t), ms(t + 100.0)); r > most)
            {
                most = r;
                at = t + 50.0;
            }
        CHECK(at > 0.7 * bloom);
        CHECK(at < 1.1 * bloom);
        loudness.push_back(db(testing::rms(x[0], 0, x[0].size())));
    }
    CHECK(std::fabs(loudness[0] - loudness[2]) < 2.0); // (it was 15 dB and more)
}

TEST_CASE("gated reverb: each sound gets its burst and then the cut, though the note is held")
{
    auto block = make(kGatedReverbBlockDescriptor, { { kGatedRevParamMix, 100.0f }, { kGatedRevParamHold, 200.0f }, { kGatedRevParamRelease, 40.0f } });
    Signal x = silence(3.0);
    addPick(x, 196.0, 0.2f, 100.0, 1.5);
    addPick(x, 247.0, 0.2f, 1500.0, 1.5);
    testing::runBlock(*block, x);
    const double burst = testing::rms(x[0], ms(130.0), ms(280.0)), held = testing::rms(x[0], ms(500.0), ms(1400.0));
    CHECK(burst > 0.01);
    CHECK(held < 0.35 * burst); // (the old gate stayed open as long as the note rang)
    CHECK(testing::rms(x[0], ms(1530.0), ms(1680.0)) > 0.6 * burst);

    // what's under the Threshold gets none
    auto quiet = make(kGatedReverbBlockDescriptor, { { kGatedRevParamMix, 100.0f }, { kGatedRevParamThreshold, -20.0f } });
    Signal y = silence(1.0);
    addPick(y, 196.0, 0.01f, 100.0);
    testing::runBlock(*quiet, y);
    CHECK(testing::rms(y[0], 0, y[0].size()) < 1e-5);
}

TEST_CASE("reverse reverb: a swell that climbs by Rise, is loudest at Time, brighter all the way, and then stops")
{
    const auto level = [](const Signal& x, double from, double to) { return db(testing::rms(x[0], ms(from), ms(to))); };
    for (const float time : { 150.0f, 500.0f, 1500.0f })
    {
        CAPTURE(time);
        auto block = make(kReverseReverbBlockDescriptor, { { kReverseRevParamMix, 100.0f }, { kReverseRevParamTime, time }, { kReverseRevParamLowCut, 20.0f } });
        Signal x = silence(2.5);
        x[0][0] = 1.0f;
        testing::runBlock(*block, x);
        double before = -200.0;
        for (int part = 1; part < 10; part += 2)
        {
            const double now = level(x, time * part / 10.0, time * (part + 1) / 10.0);
            CHECK(now > before + 1.5);
            before = now;
        }
        CHECK(before - level(x, time * 0.1, time * 0.2) > 20.0);
        CHECK(level(x, time + 100.0, time + 200.0) < before - 40.0); // (its Tail is 60 ms)

        // what's above 3 kHz against what's under 500 Hz
        Biquad highs[2], lows[2];
        Signal above = x, under = x;
        for (int stage = 0; stage < 2; ++stage)
        {
            highs[stage].setHighPass(kRate, 3000.0);
            lows[stage].setLowPass(kRate, 500.0);
            for (size_t i = 0; i < x[0].size(); ++i)
            {
                above[0][i] = highs[stage].process(above[0][i]);
                under[0][i] = lows[stage].process(under[0][i]);
            }
        }
        const auto brightness = [&](double from, double to) { return level(above, from, to) - level(under, from, to); };
        CHECK(brightness(time * 0.8, time) > brightness(time * 0.15, time * 0.35) + 4.0);
    }

    // synced, the top is on the beat; and what's held comes back about as loud
    auto block = make(kReverseReverbBlockDescriptor, { { kReverseRevParamMix, 100.0f }, { kReverseRevParamSync, 1.0f } });
    block->setTempo(100.0);
    const ParamSpec& spec = kReverseReverbBlockDescriptor.params[kReverseRevParamTime];
    double beat = 0.0;
    for (int note = 0; note < kDelayNoteCount; ++note)
        if (std::string(delayNoteName(note)) == "1/4")
        {
            block->setParam(kReverseRevParamTime, spec.toValue(static_cast<float>(kDelayNoteCount - 1 - note) / (kDelayNoteCount - 1)));
            beat = noteMs(note, 100.0, 2000.0);
        }
    CHECK(beat == doctest::Approx(600.0));
    Signal x = silence(1.5);
    x[0][0] = 1.0f;
    testing::runBlock(*block, x);
    CHECK(level(x, beat - 40.0, beat) > level(x, beat - 80.0, beat - 40.0));
    CHECK(level(x, beat - 40.0, beat) > level(x, beat + 20.0, beat + 60.0) + 6.0);
}

// ---------------------------------------------------------------------------------------------------------------------
// Freeze

TEST_CASE("freeze holds the note that's ringing, steadily, and not the one before it")
{
    auto block = make(kFreezeBlockDescriptor, { { kFreezeParamFadeIn, 20.0f }, { kFreezeParamTone, 20000.0f } });
    Signal x = silence(2.0);
    addPick(x, 196.0, 0.2f, 0.0, 0.25);
    std::fill(x[0].begin() + static_cast<long>(ms(1000.0)), x[0].end(), 0.0f); // (damped as the next is played)
    addPick(x, 233.08, 0.2f, 1000.0, 2.0);
    Signal before = { std::vector<float>(x[0].begin(), x[0].begin() + static_cast<long>(ms(1500.0))) };
    testing::runBlock(*block, before);
    block->setParam(kFreezeParamFreeze, 1.0f);
    Signal after = silence(6.0);
    std::copy(x[0].begin() + static_cast<long>(ms(1500.0)), x[0].begin() + static_cast<long>(ms(1600.0)), after[0].begin());
    int allocations = 0;
    testing::runBlock(*block, after, 128, &allocations);
    CHECK(allocations == 0);
    for (int h = 1; h <= 4; ++h)
    {
        CAPTURE(h);
        const auto held = levels(after[0], 233.08 * h, 1000.0, 6000.0);
        CHECK(meanOf(held) > 0.02 / h);
        CHECK(wobble(held) < 1.5); // (it was 3.5 to 6 dB)
    }
    CHECK(meanOf(levels(after[0], 196.0, 1000.0, 6000.0)) < 0.02 * meanOf(levels(after[0], 233.08, 1000.0, 6000.0)));
}

TEST_CASE("freeze holds its level for minutes: it neither fades nor grows")
{
    auto block = make(kFreezeBlockDescriptor, { { kFreezeParamFadeIn, 3000.0f }, { kFreezeParamLayer, 1.0f }, { kFreezeParamFreeze, 1.0f } });
    Signal x = silence(3.0);
    for (int k = 0; k < 6; ++k)
        addPick(x, 110.0 * std::exp2(k / 4.0), 0.15f, 100.0 + 450.0 * k, 0.4);
    testing::runBlock(*block, x);
    double first = 0.0;
    for (int tens = 0; tens < 12; ++tens)
    {
        Signal y = silence(10.0);
        testing::runBlock(*block, y);
        const double level = testing::rms(y[0], 0, y[0].size());
        if (tens == 1) // (faded in by then)
            first = level;
        if (tens > 1)
        {
            CAPTURE(tens);
            CHECK(std::fabs(db(level / first)) < 0.3);
        }
    }
    CHECK(first > 0.01);
}

TEST_CASE("freeze, just after the strings were muted, still holds what they played; Layer adds notes, each once")
{
    auto block = make(kFreezeBlockDescriptor, { { kFreezeParamFadeIn, 20.0f }, { kFreezeParamTone, 20000.0f }, { kFreezeParamLayer, 1.0f } });
    Signal x = silence(1.0);
    addPick(x, 146.83, 0.2f, 100.0, 2.0);
    std::fill(x[0].begin() + static_cast<long>(ms(800.0)), x[0].end(), 0.0f);
    testing::runBlock(*block, x);
    block->setParam(kFreezeParamFreeze, 1.0f);
    // 200 ms late; then two new notes, and the last again four times
    Signal y = silence(9.0);
    const Signal played = [&] {
        Signal p = silence(9.0);
        for (const auto& [hz, at] : { std::pair<double, double> { 220.0, 1000.0 }, { 174.61, 2000.0 } })
            addPick(p, hz, 0.2f, at, 0.3);
        for (int k = 0; k < 4; ++k)
            addPick(p, 174.61, 0.2f, 3000.0 + 700.0 * k, 0.3);
        return p;
    }();
    y = played;
    testing::runBlock(*block, y);
    for (size_t i = 0; i < y[0].size(); ++i)
        y[0][i] -= played[0][i];
    const double first = meanOf(levels(y[0], 146.83, 500.0, 1000.0));
    CHECK(first > 0.05);
    CHECK(meanOf(levels(y[0], 220.0, 500.0, 1000.0)) < 0.05 * first);
    for (double hz : { 146.83, 220.0, 174.61 })
    {
        CAPTURE(hz);
        CHECK(meanOf(levels(y[0], hz, 7000.0, 9000.0)) > 0.4 * first);
    }
    // the same note again and again doesn't pile up
    CHECK(testing::rms(y[0], ms(7000.0), ms(9000.0)) < 1.5 * testing::rms(y[0], ms(2500.0), ms(2950.0)));
}

// ---------------------------------------------------------------------------------------------------------------------
// Sympathetic Strings

TEST_CASE("sympathetic strings are in tune and ring for Decay, whatever the Damping")
{
    // key E, Drone: its lowest strings, E2 and B2, have no string whose harmonics fall on them
    for (float damping : { 0.0f, 40.0f, 100.0f })
        for (double hz : { 82.407, 123.471 })
        {
            CAPTURE(damping);
            CAPTURE(hz);
            auto block = make(kSympatheticBlockDescriptor, { { kSympParamDamping, damping }, { kSympParamLevel, 100.0f }, { kSympParamDecay, 3.0f } });
            Signal x = silence(5.0);
            x[0][0] = 0.5f;
            testing::runBlock(*block, x);
            const double early = meanOf(levels(x[0], hz, 300.0, 1300.0, 1000.0)), late = meanOf(levels(x[0], hz, 2300.0, 3300.0, 1000.0));
            CHECK(db(early / late) == doctest::Approx(40.0).epsilon(0.05)); // 60 dB in 3 s (it was 0.35 to 1 s when damped)
            // the peak, from the levels a hertz to either side (a Hann window's shape)
            const double below = meanOf(levels(x[0], hz - 0.5, 300.0, 1300.0, 1000.0)), above = meanOf(levels(x[0], hz + 0.5, 300.0, 1300.0, 1000.0));
            CHECK(std::fabs(db(above / below)) < 1.0); // under a tenth of a hertz: 2 cents
        }
}

TEST_CASE("sympathetic strings: Key and Tuning change without a click, and the old strings ring out")
{
    for (int param : { static_cast<int>(kSympParamKey), static_cast<int>(kSympParamTuning) })
    {
        CAPTURE(param);
        auto block = make(kSympatheticBlockDescriptor, { { kSympParamLevel, 100.0f }, { kSympParamDecay, 8.0f } });
        Signal x = silence(2.0), y = silence(1.0);
        addSine(x, 164.81, 0.3f, 0.0, 1500.0);
        testing::runBlock(*block, x);
        block->setParam(param, param == kSympParamKey ? 7.0f : 2.0f);
        testing::runBlock(*block, y);
        const auto start = static_cast<long>(ms(1900.0));
        std::vector<float> all(x[0].begin() + start, x[0].end());
        all.insert(all.end(), y[0].begin(), y[0].end());
        CHECK(clickPeak(all, 95.0, 1000.0) < -55.0);
        CHECK(testing::rms(y[0], ms(20.0), ms(60.0)) > 0.02);
        CHECK(testing::rms(y[0], ms(500.0), ms(1000.0)) < 0.1 * testing::rms(y[0], ms(20.0), ms(60.0)));
    }
}
