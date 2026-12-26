// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The circuit solver (dsp/Circuit.hpp), and the drive pedals' circuits (blocks/DriveCircuits.hpp) against ngspice

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/DriveCircuits.hpp"
#include "engine/dsp/Circuit.hpp"

#include <array>
#include <cmath>
#include <complex>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace lunarrig;
using namespace lunarrig::drives;

namespace {

constexpr double kRate = 192000.0;

double db(double x) { return 20.0 * std::log10(std::max(x, 1e-12)); }

// Amplitude of one frequency in x[from, to) (a single-bin DFT with a Hann window)
double amplitudeAt(const std::vector<double>& x, double hz, size_t from, size_t to)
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

// A sine through a circuit that has settled
std::vector<double> through(const std::function<double(double)>& circuit, double hz, double volts, double seconds)
{
    std::vector<double> y(static_cast<size_t>(seconds * kRate));
    for (size_t i = 0; i < y.size(); ++i)
        y[i] = circuit(volts * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
    return y;
}

} // namespace

TEST_CASE("circuit: exp() for the junctions is exp()")
{
    for (double x = -190.0; x <= 190.0; x += 0.37)
        REQUIRE(circuit::fastExp(x) == doctest::Approx(std::exp(x)).epsilon(1e-8));
    CHECK(std::isfinite(circuit::fastExp(1e9)));
    CHECK(circuit::fastExp(-1e9) >= 0.0);
}

TEST_CASE("circuit: a resistor and a capacitor are a low-pass")
{
    Netlist n;
    const int in = n.input(), out = n.node();
    n.resistor(in, out, 10e3);
    n.capacitor(out, 0, 10e-9); // 1592 Hz
    n.output(out);
    Circuit<1, 0> circuit;
    REQUIRE(circuit.design(n, kRate));
    for (const double hz : { 100.0, 1591.5, 8000.0 })
    {
        CAPTURE(hz);
        Circuit<1, 0>::State state;
        const auto y = through([&](double v) { return circuit.process(state, v); }, hz, 1.0, 0.1);
        const double expected = 1.0 / std::sqrt(1.0 + std::pow(hz / 1591.55, 2.0));
        CHECK(amplitudeAt(y, hz, y.size() / 2, y.size()) == doctest::Approx(expected).epsilon(0.01));
    }
}

TEST_CASE("circuit: an inductor and a capacitor resonate where they should")
{
    Netlist n;
    const int in = n.input(), a = n.node(), out = n.node();
    n.resistor(in, a, 100.0);
    n.inductor(a, out, 1.0);
    n.capacitor(out, 0, 25.33e-9); // 1 kHz, Q 63
    n.output(out);
    Circuit<2, 0> circuit;
    REQUIRE(circuit.design(n, kRate));
    Circuit<2, 0>::State state;
    const auto y = through([&](double v) { return circuit.process(state, v); }, 1000.0, 1.0, 0.5);
    CHECK(amplitudeAt(y, 1000.0, y.size() / 2, y.size()) == doctest::Approx(62.8).epsilon(0.03));
}

TEST_CASE("circuit: an op-amp amplifies by its resistors")
{
    Netlist n;
    const int in = n.input(), minus = n.node(), out = n.node();
    n.resistor(in, minus, 1e3);
    n.resistor(minus, out, 22e3);
    n.opAmp(0, minus, out);
    n.output(out);
    Circuit<0, 0> circuit;
    REQUIRE(circuit.design(n, kRate));
    Circuit<0, 0>::State state;
    CHECK(circuit.process(state, 0.1) == doctest::Approx(-2.2));
}

TEST_CASE("circuit: two diodes take the current their voltage says")
{
    Netlist n;
    const int in = n.input(), out = n.node();
    n.resistor(in, out, 1e3);
    n.diodes(out, 0, circuit::kSilicon, circuit::kSilicon);
    n.output(out);
    Circuit<0, 1> circuit;
    REQUIRE(circuit.design(n, kRate));
    for (const double volts : { 0.01, 0.4, 1.0, 9.0, -0.6, -5.0, 200.0 })
    {
        CAPTURE(volts);
        Circuit<0, 1>::State state;
        double v = 0.0;
        // the last step is taken by the curve's slope, so a second sample at the same voltage gets it exact
        for (int i = 0; i < 3; ++i)
            v = circuit.process(state, volts);
        const double nVt = 1.752 * circuit::kThermalVoltage;
        const double current = 2.52e-9 * (std::exp(v / nVt) - std::exp(-v / nVt));
        CHECK(current == doctest::Approx((volts - v) / 1e3).epsilon(1e-4));
    }
}

TEST_CASE("circuit: a netlist that doesn't fit is refused")
{
    Netlist n;
    const int in = n.input(), out = n.node();
    n.resistor(in, out, 1e3);
    n.capacitor(out, 0, 1e-9);
    n.output(out);
    Circuit<2, 0> circuit;
    CHECK_FALSE(circuit.design(n, kRate));
}

TEST_CASE("circuit: transistors rest where the textbooks say")
{
    // the treble booster's collector sits at -7 V, the Fuzz Face's second at -4.5 V
    Netlist n;
    const int in = n.input(), vcc = n.supply(-9.0);
    const int base = n.node(), collector = n.node(), emitter = n.node();
    n.capacitor(in, base, 5e-9);
    n.resistor(vcc, base, 470e3);
    n.resistor(base, 0, 68e3);
    n.transistor(collector, base, emitter, { 100e-9, 110.0, 10.0, true });
    n.resistor(emitter, 0, 3.9e3);
    n.capacitor(emitter, 0, 47e-6);
    n.resistor(collector, vcc, 10e3);
    n.output(collector);
    Circuit<2, 2> circuit;
    REQUIRE(circuit.design(n, kRate));
    Circuit<2, 2>::State state;
    const double collectorVolts = circuit.rest(n, kRate, state);
    CHECK(collectorVolts == doctest::Approx(-7.0).epsilon(0.05));
    // and it stays there
    double y = 0.0;
    for (int i = 0; i < 20000; ++i)
        y = circuit.process(state, 0.0);
    CHECK(y == doctest::Approx(collectorVolts).epsilon(1e-6));
}

namespace {

struct Reference {
    const char* name;
    std::function<double(double)> process;
    // ngspice, drive 50%, tone 30%: the response to a tiny signal at 82, 330, 1000, 2500 and 6000 Hz (dB), and the
    // first five harmonics of 220 Hz at 0.4 V (dBV; below -100: none). tools/circuits/compare.py --table prints them.
    std::array<double, 5> response, harmonics;
};

template <typename T>
std::function<double(double)> settled(T& circuit)
{
    circuit.rest();
    return [&circuit](double v) { return circuit.process(0, v); };
}

} // namespace

TEST_CASE("drive circuits are their schematics, as ngspice solves them")
{
    Screamer screamer;
    Bluesbreaker blues;
    Klon klon;
    Rat rat;
    Ds1 ds1;
    BigMuff muff;
    FuzzFace face;
    ToneBender bender;
    Rangemaster rangemaster;
    auto design = [&] {
        screamer.design(kRate, 0.5, 0.3);
        blues.design(kRate, 0.5, 0.3);
        klon.design(kRate, 0.5, 0.3);
        rat.design(kRate, 0.5, 0.3);
        ds1.design(kRate, 0.5, 0.3);
        muff.design(kRate, 0.5, 0.3);
        face.design(kRate, 0.5, 8.2e3);
        bender.design(kRate, 0.5, 8.2e3);
        rangemaster.design(kRate);
    };
    design();
    const Reference references[] = {
        { "Tube Screamer", settled(screamer), { 15.7, 26.3, 29.2, 24.6, 16.1 }, { -4.3, -147.9, -20.4, -150.5, -27.8 } },
        { "Bluesbreaker", settled(blues), { 8.8, 10.8, 10.3, 6.1, -0.4 }, { -4.5, -157.4, -22.8, -161.6, -34.8 } },
        { "Klon", settled(klon), { 17.1, 22.6, 23.3, 16.3, 5.9 }, { 6.6, -131.3, -13.9, -139.8, -25.9 } },
        { "RAT", settled(rat), { 26.0, 33.2, 40.4, 41.0, 31.9 }, { -2.1, -105.2, -12.1, -105.8, -17.3 } },
        { "DS-1", settled(ds1), { 30.3, 39.6, 37.0, 40.1, 40.4 }, { -9.7, -28.7, -27.3, -33.9, -36.1 } },
        { "Big Muff", settled(muff), { 53.7, 54.5, 43.6, 29.0, 12.1 }, { -3.1, -23.1, -16.9, -27.2, -25.9 } },
        { "Fuzz Face", settled(face), { 19.8, 19.3, 13.9, 6.6, -1.6 }, { -11.8, -21.0, -26.9, -23.4, -40.1 } },
        { "Tone Bender", settled(bender), { 27.2, 42.3, 41.4, 35.4, 27.4 }, { -12.9, -34.7, -21.0, -34.3, -25.7 } },
        { "Rangemaster", settled(rangemaster), { 6.4, 19.4, 31.0, 28.7, 19.7 }, { 6.9, -11.7, -21.4, -31.5, -37.6 } },
    };
    constexpr double kHz[] = { 82.0, 330.0, 1000.0, 2500.0, 6000.0 };
    for (const Reference& r : references)
    {
        CAPTURE(std::string(r.name));
        for (int k = 0; k < 5; ++k)
        {
            CAPTURE(kHz[k]);
            const auto y = through(r.process, kHz[k], 1e-5, 0.15);
            // (the Screamer's op-amp, ideal here, has a little less treble in SPICE)
            CHECK(std::fabs(db(amplitudeAt(y, kHz[k], y.size() / 2, y.size()) / 1e-5) - r.response[k]) < 1.3);
        }
        const auto y = through(r.process, 220.0, 0.4, 0.5);
        for (int k = 0; k < 5; ++k)
        {
            CAPTURE(k + 1);
            const double level = db(amplitudeAt(y, 220.0 * (k + 1), y.size() / 2, y.size()));
            if (r.harmonics[k] < -100.0)
                CHECK(level < -90.0);
            else
                CHECK(std::fabs(level - r.harmonics[k]) < 0.6);
        }
    }
}

namespace {

// Knobs jumping about under input no guitar makes: finite, bounded, and quiet again afterwards
template <typename T, typename Design>
void abuse(const char* name, Design&& design)
{
    CAPTURE(std::string(name));
    for (const double rate : { 176400.0, 768000.0 })
        for (const double volts : { 0.02, 4.36, 100.0 })
        {
            CAPTURE(rate);
            CAPTURE(volts);
            T circuit;
            std::mt19937 random(7);
            std::uniform_real_distribution<double> knob(0.0, 1.0);
            design(circuit, rate, 0.5, 0.5);
            circuit.rest();
            double peak = 0.0;
            bool finite = true;
            {
                testing::AllocationGuard guard;
                for (int i = 0; i < 20000; ++i)
                {
                    if (i % 128 == 0)
                        design(circuit, rate, knob(random), knob(random));
                    const double square = (i / 211) % 2 ? volts : -volts;
                    const double y = circuit.process(0, i % 3 ? square : volts * (2.0 * knob(random) - 1.0));
                    finite = finite && std::isfinite(y);
                    peak = std::max(peak, std::fabs(y));
                }
                CHECK(guard.count() == 0);
            }
            CHECK(finite);
            CHECK(peak < 40.0);
            double tail = 0.0;
            for (int i = 0; i < static_cast<int>(2.0 * rate); ++i)
            {
                const double y = circuit.process(0, 0.0);
                if (i > static_cast<int>(1.9 * rate))
                    tail = std::max(tail, std::fabs(y));
            }
            CHECK(tail < 0.01);
        }
}

} // namespace

TEST_CASE("drive circuits take any input and any knob movement")
{
    auto two = [](auto& c, double rate, double a, double b) { c.design(rate, a, b); };
    abuse<Screamer>("Screamer", two);
    abuse<Bluesbreaker>("Bluesbreaker", two);
    abuse<Klon>("Klon", two);
    abuse<Rat>("Rat", two);
    abuse<Ds1>("Ds1", two);
    abuse<Metal>("Metal", two);
    abuse<BigMuff>("BigMuff", two);
    abuse<FuzzFace>("FuzzFace", [](FuzzFace& c, double rate, double a, double b) { c.design(rate, a, 2.5e3 + 1e5 * b * b); });
    abuse<ToneBender>("ToneBender", [](ToneBender& c, double rate, double a, double b) { c.design(rate, a, 2.5e3 + 1e5 * b * b); });
    abuse<Chainsaw>("Chainsaw", [](Chainsaw& c, double rate, double a, double b) { c.design(rate, a, b, 1.0 - a * b); });
    abuse<GatedFuzz>("GatedFuzz", [](GatedFuzz& c, double rate, double a, double b) { c.design(rate, a, 8.2e3 + 2e5 * b * b); });
    abuse<OctaveFuzz>("OctaveFuzz", [](OctaveFuzz& c, double rate, double a, double) { c.design(rate, a); });
    abuse<Rangemaster>("Rangemaster", [](Rangemaster& c, double rate, double, double) { c.design(rate); });
}

TEST_CASE("a starved fuzz squaring hard never leaves its supply, whatever its Drive does")
{
    // Newton goes round in circles on one edge in many thousands; its last guess, taken for the answer, was a click of
    // up to 16 V (2026-12-25). Behind the output's 470 ohms there's never more than half a volt, twice that for the
    // coupling capacitor's charge.
    constexpr double kCollector = 21.4e3;
    for (const double volts : { 0.2, 0.87, 4.36 })
        for (const int seed : { 1, 2, 3 })
        {
            CAPTURE(volts);
            CAPTURE(seed);
            GatedFuzz circuit;
            std::mt19937 random(static_cast<unsigned>(seed));
            std::uniform_real_distribution<double> knob(0.0, 1.0);
            circuit.design(kRate, 0.5, kCollector);
            circuit.rest();
            double peak = 0.0;
            for (int i = 0; i < 192000; ++i)
            {
                if (i % 6400 == 0)
                    circuit.design(kRate, knob(random), kCollector);
                const double t = static_cast<double>(i) / kRate;
                peak = std::max(peak, std::fabs(circuit.process(0, std::sin(2.0 * M_PI * 110.0 * t) > 0.0 ? volts : -volts)));
            }
            CHECK(peak < 1.0);
        }
}

TEST_CASE("the Tone Bender squaring hard never leaves its supply either, whatever its knobs do")
{
    // its output, too, hangs behind 470 ohms of a 9 V supply
    for (const double volts : { 0.05, 0.4, 4.36 })
        for (const int seed : { 1, 2, 3 })
        {
            CAPTURE(volts);
            CAPTURE(seed);
            ToneBender circuit;
            std::mt19937 random(static_cast<unsigned>(seed));
            std::uniform_real_distribution<double> knob(0.0, 1.0);
            circuit.design(kRate, 0.5, 8.2e3);
            circuit.rest();
            double peak = 0.0;
            for (int i = 0; i < 192000; ++i)
            {
                if (i % 6400 == 0)
                    circuit.design(kRate, knob(random), 8.2e3);
                const double t = static_cast<double>(i) / kRate;
                peak = std::max(peak, std::fabs(circuit.process(0, std::sin(2.0 * M_PI * 110.0 * t) > 0.0 ? volts : -volts)));
            }
            CHECK(peak < 1.0);
        }
}

TEST_CASE("the chainsaw: 20 dB at the lows and round 1 kHz, flat in the middle, and scooped the other way")
{
    // to a tiny signal
    auto response = [](double low, double high, double hz) {
        Chainsaw saw;
        saw.design(kRate, 0.5, low, high);
        saw.rest();
        const auto y = through([&](double v) { return saw.process(0, v); }, hz, 1e-6, 0.3);
        return db(amplitudeAt(y, hz, y.size() / 2, y.size()) / 1e-6);
    };
    for (const double hz : { 87.0, 900.0, 1250.0 })
    {
        CAPTURE(hz);
        const double flat = response(0.5, 0.5, hz);
        CHECK(response(1.0, 1.0, hz) - flat == doctest::Approx(20.0).epsilon(0.08));
        CHECK(response(0.0, 0.0, hz) - flat == doctest::Approx(-20.0).epsilon(0.08));
    }
    // each knob its own
    CHECK(std::fabs(response(1.0, 0.5, 1000.0) - response(0.5, 0.5, 1000.0)) < 1.5);
    CHECK(std::fabs(response(0.5, 1.0, 87.0) - response(0.5, 0.5, 87.0)) < 1.5);
}

TEST_CASE("the chainsaw's equalizer clips too")
{
    // the sound of both knobs up: the diodes give it half a volt, and 20 dB more than that doesn't fit the supply
    Chainsaw saw;
    saw.design(kRate, 1.0, 1.0, 1.0);
    saw.rest();
    double peak = 0.0;
    for (const double v : through([&](double x) { return saw.process(0, x); }, 110.0, 0.4, 0.3))
        peak = std::max(peak, std::fabs(v));
    CHECK(peak > 3.4);
    CHECK(peak < 3.8);
}
