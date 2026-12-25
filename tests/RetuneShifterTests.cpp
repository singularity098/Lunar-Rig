// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/RetuneBlock.hpp"
#include "engine/dsp/RetuneShifter.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <random>
#include <vector>

using namespace lunarrig;

namespace {

double noteHz(int midi)
{
    return 440.0 * std::exp2((midi - 69) / 12.0);
}

struct Chord {
    std::vector<float> samples;
    std::vector<double> partials; // Hz
};

// Strings picked together at `start`, each its own partials, slightly inharmonic, dying away
Chord strum(const std::vector<int>& notes, double seconds, double rate = 48000.0, double start = 0.05)
{
    Chord chord;
    chord.samples.assign(static_cast<size_t>(seconds * rate), 0.0f);
    std::mt19937 rng(5);
    std::uniform_real_distribution<double> phase(0.0, 2.0 * M_PI);
    for (const int note : notes)
        for (int h = 1; h <= 25; ++h)
        {
            const double hz = h * noteHz(note) * std::sqrt(1.0 + 6e-5 * h * h);
            if (hz > 6000.0)
                break;
            chord.partials.push_back(hz);
            const double level = 0.1 / std::pow(h, 0.9), decay = (1.0 + 0.05 * h) / 2.5, at = phase(rng);
            for (size_t i = static_cast<size_t>(start * rate); i < chord.samples.size(); ++i)
            {
                const double t = static_cast<double>(i) / rate - start;
                chord.samples[i] += static_cast<float>(level * std::min(t / 0.0015, 1.0) * std::exp(-t * decay)
                                                       * std::sin(2.0 * M_PI * hz * t + at));
            }
        }
    return chord;
}

template <class Shifter>
std::vector<float> shifted(Shifter& shifter, std::vector<float> x, uint32_t buffer = 64)
{
    for (size_t i = 0; i < x.size(); i += buffer)
    {
        float* io[1] = { x.data() + i };
        shifter.process(io, 1, static_cast<uint32_t>(std::min<size_t>(buffer, x.size() - i)));
    }
    return x;
}

// How much of the last `count` samples isn't at the partials times the ratio: dB, under 7 kHz. What's at the partials
// is fitted (their frequencies are known) and taken out
double unclean(const std::vector<float>& y, const std::vector<double>& partials, double ratio, size_t count,
               double rate = 48000.0)
{
    const size_t from = y.size() - count;
    std::vector<double> window(count), left(count);
    double before = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        window[i] = 0.5 - 0.5 * std::cos(2.0 * M_PI * (static_cast<double>(i) + 0.5) / static_cast<double>(count));
        left[i] = y[from + i];
        before += window[i] * left[i] * left[i];
    }
    for (int pass = 0; pass < 4; ++pass)
        for (const double hz : partials)
        {
            // (level and decay: a sine and one that grows, a few times over)
            const std::complex<double> step = std::polar(1.0, 2.0 * M_PI * hz * ratio / rate);
            for (int part = 0; part < 2; ++part)
            {
                std::complex<double> sum = 0.0, turn = 1.0;
                double weight = 0.0;
                auto shape = [&](size_t i) { return part == 0 ? 1.0 : 2.0 * static_cast<double>(i) / count - 1.0; };
                for (size_t i = 0; i < count; ++i, turn *= step)
                {
                    sum += window[i] * shape(i) * left[i] * std::conj(turn);
                    weight += window[i] * shape(i) * shape(i);
                }
                sum *= 2.0 / weight;
                turn = 1.0;
                for (size_t i = 0; i < count; ++i, turn *= step)
                    left[i] -= shape(i) * (sum * turn).real();
            }
        }
    double after = 0.0;
    for (size_t i = 0; i < count; ++i)
        after += window[i] * left[i] * left[i];
    return 10.0 * std::log10(after / before + 1e-12);
}

} // namespace

TEST_CASE("Retune shifts ringing chords partial by partial, far cleaner than splices")
{
    // (no two partials within a few Hz of each other: those beat, and are one to anyone)
    const std::vector<std::vector<int>> chords = { { 40, 46, 55 }, { 33, 40, 45 }, { 45, 49, 56 } };
    for (const std::vector<int>& notes : chords)
        for (const int semitones : { -5, -2, 2 })
        {
            CAPTURE(notes[0]);
            CAPTURE(semitones);
            const Chord chord = strum(notes, 1.0);
            const double ratio = std::exp2(semitones / 12.0);
            RetuneShifter poly;
            poly.prepare(48000.0);
            poly.setRatio(ratio);
            CapoShifter spliced;
            spliced.prepare(48000.0);
            spliced.setRatio(ratio);
            const double now = unclean(shifted(poly, chord.samples), chord.partials, ratio, 24000);
            const double before = unclean(shifted(spliced, chord.samples), chord.partials, ratio, 24000);
            MESSAGE("chord on ", notes[0], ", ", semitones, " st: ", now, " dB unclean, spliced ", before);
            CHECK(poly.takeovers() >= 1);
            CHECK(now < -20.0);
            CHECK(now < before - 3.0);
        }
}

TEST_CASE("Retune's model takes over without a click")
{
    // a chord with nothing over 1.5 kHz: any corner at the change shows above 5 kHz
    const double ratio = std::exp2(-2.0 / 12.0);
    std::vector<float> x(48000);
    for (const double hz : { 82.4, 116.5, 196.0, 247.7, 350.1, 588.9, 1201.3 })
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += static_cast<float>(0.08 * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / 48000.0 + hz)
                                       * std::min(static_cast<double>(i) / 4800.0, 1.0));
    RetuneShifter shifter;
    shifter.prepare(48000.0);
    shifter.setRatio(ratio);
    std::vector<bool> model(x.size());
    for (size_t i = 0; i < x.size(); ++i)
    {
        float* io[1] = { x.data() + i };
        shifter.process(io, 1, 1);
        model[i] = shifter.modelPlays();
    }
    REQUIRE(shifter.takeovers() == 1);
    const auto at = static_cast<size_t>(std::find(model.begin(), model.end(), true) - model.begin());
    REQUIRE(at + 4800 < x.size());
    double corner = 0.0;
    for (size_t i = at - 100; i < at + 400; ++i)
        corner = std::max(corner, std::fabs(static_cast<double>(x[i + 1]) - 3.0 * x[i] + 3.0 * x[i - 1] - x[i - 2]));
    double usual = 0.0;
    for (size_t i = at + 1000; i < at + 4800; ++i)
        usual = std::max(usual, std::fabs(static_cast<double>(x[i + 1]) - 3.0 * x[i] + 3.0 * x[i - 1] - x[i - 2]));
    CHECK(corner < 2.0 * usual);
}

TEST_CASE("Retune: a new chord comes through at once while the model plays the last")
{
    const Chord first = strum({ 40, 46, 55 }, 1.3), second = strum({ 45, 49, 56 }, 1.3, 48000.0, 1.0);
    std::vector<float> x(first.samples.size());
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = 0.3f * first.samples[i] + second.samples[i];
    for (const int semitones : { -5, -2 })
    {
        CAPTURE(semitones);
        RetuneShifter shifter;
        shifter.prepare(48000.0);
        shifter.setRatio(std::exp2(semitones / 12.0));
        const std::vector<float> y = shifted(shifter, x);
        CHECK(shifter.takeovers() >= 1);
        float quiet = 0.0f;
        for (size_t i = 40000; i < 48000; ++i)
            quiet = std::max(quiet, std::fabs(y[i]));
        size_t heard = 48000;
        while (heard < y.size() && std::fabs(y[heard]) < 1.5f * quiet)
            ++heard;
        size_t played = 48000;
        while (played < x.size() && std::fabs(x[played]) < 1.5f * quiet)
            ++played;
        const double late = static_cast<double>(heard) / 48.0 - static_cast<double>(played) / 48.0;
        CAPTURE(late);
        CHECK(late < 6.0);
    }
}

TEST_CASE("Retune's Classic mode is the CapoShifter, and 0 passes straight through in both")
{
    const Chord chord = strum({ 40, 47, 52 }, 0.6);
    RetuneShifter classic;
    classic.prepare(48000.0);
    classic.setPoly(false);
    classic.setRatio(std::exp2(-3.0 / 12.0));
    CapoShifter capo;
    capo.prepare(48000.0);
    capo.setRatio(std::exp2(-3.0 / 12.0));
    CHECK(shifted(classic, chord.samples) == shifted(capo, chord.samples));
    CHECK(classic.takeovers() == 0);
    // ... also when a pick is found while a crossfade runs (one that ended within a chunk of 32 lost it, until 2026-12-25)
    std::vector<float> picked = chord.samples;
    for (int n = 1; n < 30; ++n)
    {
        const Chord next = strum({ 45 + n % 7 }, 0.6, 48000.0, 0.05 + 0.0137 * n);
        for (size_t i = 0; i < picked.size(); ++i)
            picked[i] += next.samples[i];
    }
    for (const int semitones : { -5, -2, 2 })
    {
        CAPTURE(semitones);
        classic.reset();
        capo.reset();
        classic.setRatio(std::exp2(semitones / 12.0));
        capo.setRatio(std::exp2(semitones / 12.0));
        CHECK(shifted(classic, picked) == shifted(capo, picked));
    }

    RetuneShifter through;
    through.prepare(48000.0);
    CHECK(shifted(through, chord.samples) == chord.samples);
    CHECK_FALSE(through.shifting());

    // back to 0 from the model: the dry input after a crossfade
    RetuneShifter back;
    back.prepare(48000.0);
    back.setRatio(std::exp2(-2.0 / 12.0));
    (void)shifted(back, strum({ 40, 46, 55 }, 1.0).samples);
    CHECK(back.modelPlays());
    CHECK(back.shifting());
    back.setRatio(1.0);
    const std::vector<float> y = shifted(back, chord.samples);
    CHECK_FALSE(back.shifting());
    for (size_t i = 1000; i < y.size(); ++i)
        REQUIRE(y[i] == chord.samples[i]);
}

TEST_CASE("Retune: stereo stays together, both sides are shifted, nothing allocates")
{
    const Chord a = strum({ 40, 46, 55 }, 1.0), b = strum({ 45, 49, 56 }, 1.0);
    for (const bool same : { true, false })
    {
        CAPTURE(same);
        RetuneShifter shifter;
        shifter.prepare(48000.0);
        shifter.setRatio(std::exp2(-2.0 / 12.0));
        std::vector<float> left = a.samples, right = same ? a.samples : b.samples;
        {
            testing::AllocationGuard guard;
            for (size_t i = 0; i + 64 <= left.size(); i += 64)
            {
                float* io[2] = { left.data() + i, right.data() + i };
                shifter.process(io, 2, 64);
            }
            CHECK(guard.count() == 0);
        }
        CHECK(shifter.takeovers() >= 1);
        if (same)
            CHECK(left == right);
        else
        {
            const double ratio = std::exp2(-2.0 / 12.0);
            CHECK(unclean(left, a.partials, ratio, 19200) < -15.0);
            CHECK(unclean(right, b.partials, ratio, 19200) < -15.0);
        }
    }
}

TEST_CASE("Retune stays bounded whatever it's given, and recovers from bad samples")
{
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> any(-1.0f, 1.0f);
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        CAPTURE(rate);
        RetuneShifter shifter;
        shifter.prepare(rate);
        const Chord chord = strum({ 40, 46, 55 }, 0.7, rate);
        std::vector<float> x = chord.samples;
        const size_t n = x.size();
        for (size_t i = n / 2; i < n / 2 + n / 10; ++i)
            x[i] = any(rng);
        for (size_t i = 0; i + 100 <= n; i += 100)
        {
            if (i % 5000 == 0)
                shifter.setRatio(std::exp2(any(rng))); // while it plays
            if (i % 30000 == 20000)
                shifter.setPoly(!(i % 60000 == 20000));
            float* io[1] = { x.data() + i };
            shifter.process(io, 1, 100);
        }
        for (const float s : x)
        {
            REQUIRE(std::isfinite(s));
            REQUIRE(std::fabs(s) < 6.0f);
        }
        // a chord after it is shifted as usual, at every rate
        shifter.reset();
        shifter.setPoly(true);
        const double ratio = std::exp2(-2.0 / 12.0);
        shifter.setRatio(ratio);
        CHECK(unclean(shifted(shifter, chord.samples), chord.partials, ratio, static_cast<size_t>(0.3 * rate), rate)
              < -18.0);
        CHECK(shifter.takeovers() >= 1);
    }

    PartialModel model;
    model.prepare(48000.0);
    model.setRatio(0.9);
    model.listen(true);
    const Chord chord = strum({ 40, 46, 55 }, 0.5);
    for (size_t i = 0; i < chord.samples.size(); ++i)
    {
        if (i == 5000)
            model.align(100.0);
        const float bad = i == 9000 ? std::numeric_limits<float>::quiet_NaN()
                        : i == 9500 ? std::numeric_limits<float>::infinity()
                        : i == 9900 ? 1e30f : chord.samples[i];
        REQUIRE(std::isfinite(model.process(bad)));
    }
}

TEST_CASE("Retune's Mode: Poly by default, also in projects from before it")
{
    const ParamSpec& mode = kRetuneBlockDescriptor.params[kRetuneParamMode];
    CHECK(mode.def == static_cast<float>(kRetunePoly));
    CHECK(mode.toValue(0.0f) == static_cast<float>(kRetunePoly)); // an unused control was saved as 0
    CHECK(mode.toValue(1.0f) == static_cast<float>(kRetuneClassic));
}

TEST_CASE("Retune's Timbre keeps the guitar as bright as it was, and changes nothing at 0")
{
    std::vector<float> noise(96000);
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> any(-0.2f, 0.2f);
    for (float& s : noise)
        s = any(rng);
    auto run = [&](float shift, float timbre) {
        auto block = kRetuneBlockDescriptor.create();
        block->setParam(kRetuneParamShift, shift);
        block->setParam(kRetuneParamFine, 0.0f);
        block->setParam(kRetuneParamTimbre, timbre);
        block->setParam(kRetuneParamMode, static_cast<float>(kRetuneClassic));
        block->prepare(48000.0, 64);
        std::vector<float> y = noise;
        testing::AllocationGuard guard;
        for (size_t i = 0; i + 64 <= y.size(); i += 64)
        {
            float* io[2] = { y.data() + i, nullptr };
            block->process(io, 1, 64);
        }
        CHECK(guard.count() == 0);
        return y;
    };
    // the level around `hz` (many bins of it), dB
    auto level = [](const std::vector<float>& y, double hz) {
        double sum = 0.0;
        for (int k = 0; k < 60; ++k)
        {
            const std::complex<double> step = std::polar(1.0, -2.0 * M_PI * (hz + 4.0 * k) / 48000.0);
            std::complex<double> bin = 0.0, turn = 1.0;
            for (size_t i = 24000; i < y.size(); ++i, turn *= step)
                bin += static_cast<double>(y[i]) * turn;
            sum += std::norm(bin);
        }
        return 10.0 * std::log10(sum);
    };
    CHECK(run(0.0f, 100.0f) == noise);
    CHECK(run(0.0f, 0.0f) == noise);
    const auto plainDown = run(-5.0f, 0.0f), keptDown = run(-5.0f, 100.0f);
    const auto plainUp = run(5.0f, 0.0f), keptUp = run(5.0f, 100.0f);
    for (const double hz : { 200.0, 6000.0 })
    {
        CAPTURE(hz);
        const double down = level(keptDown, hz) - level(plainDown, hz), up = level(keptUp, hz) - level(plainUp, hz);
        CAPTURE(down);
        CAPTURE(up);
        CHECK(down == doctest::Approx(hz < 1000.0 ? 0.0 : 4.8).epsilon(0.1).scale(4.0)); // (12 dB an octave: 5 semitones of it)
        CHECK(up == doctest::Approx(hz < 1000.0 ? 0.0 : -4.8).epsilon(0.1).scale(4.0));
    }
}
