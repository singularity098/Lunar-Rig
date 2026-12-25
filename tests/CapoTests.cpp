// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/Engine.hpp"
#include "engine/blocks/RetuneBlock.hpp"
#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/DelayLine.hpp"
#include "engine/dsp/PickDetector.hpp"
#include "engine/dsp/PitchShifter.hpp"
#include "engine/dsp/SincReader.hpp"
#include "state/ChainMigration.hpp"
#include "state/Preset.hpp"

#include <algorithm>

#include <cmath>
#include <random>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;

// A guitar-like note: harmonics with a little inharmonicity, each decaying (a slower decay than a real string, so the
// sustain is long enough to measure)
std::vector<float> pluck(double hz, double seconds, double start = 0.0, double gain = 0.3, uint32_t seed = 1)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> phase(0.0, 2.0 * M_PI);
    std::vector<float> x(static_cast<size_t>(seconds * kRate));
    for (int h = 1; h <= 24 && h * hz < 12000.0; ++h)
    {
        const double f = h * hz * std::sqrt(1.0 + 1e-4 * h * h), a = gain / h, tau = 4.0 / (1.0 + 0.2 * h);
        const double p = phase(rng);
        for (size_t i = static_cast<size_t>(start * kRate); i < x.size(); ++i)
        {
            const double t = static_cast<double>(i) / kRate - start;
            x[i] += static_cast<float>(a * std::exp(-t / tau) * std::min(t / 0.002, 1.0) * std::sin(2.0 * M_PI * f * t + p));
        }
    }
    return x;
}

std::vector<float> chord(std::initializer_list<int> midiNotes, double seconds)
{
    std::vector<float> x(static_cast<size_t>(seconds * kRate));
    uint32_t seed = 1;
    for (const int note : midiNotes)
    {
        const auto n = pluck(440.0 * std::exp2((note - 69) / 12.0), seconds, 0.0, 0.12, seed++);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += n[i];
    }
    return x;
}

void runCapo(CapoShifter& capo, std::vector<float>& x, uint32_t buffer = 128)
{
    for (size_t i = 0; i < x.size(); i += buffer)
    {
        float* io[1] = { x.data() + i };
        capo.process(io, 1, static_cast<uint32_t>(std::min<size_t>(buffer, x.size() - i)));
    }
}

// The amplitude of the component at `hz` over [from, to) (a Hann-windowed DFT bin)
double toneAt(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    double re = 0.0, im = 0.0;
    const auto n = static_cast<double>(to - from);
    for (size_t i = from; i < to; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - from) / n);
        const double angle = 2.0 * M_PI * hz * static_cast<double>(i) / kRate;
        re += w * x[i] * std::cos(angle);
        im -= w * x[i] * std::sin(angle);
    }
    return 4.0 * std::sqrt(re * re + im * im) / n;
}

// How much a note's level wobbles: the spread (dB) of the component at `hz` over 100 ms frames (every 50 ms) from
// `from` to `to`, after taking out its steady decay (a straight-line fit in dB)
double wobbleDb(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    const size_t frame = 4800;
    std::vector<double> db;
    for (size_t i = from; i + frame <= to; i += frame / 2)
        db.push_back(20.0 * std::log10(toneAt(x, hz, i, i + frame) + 1e-12));
    const double n = static_cast<double>(db.size());
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    for (size_t k = 0; k < db.size(); ++k)
    {
        sx += k;
        sy += db[k];
        sxx += static_cast<double>(k) * k;
        sxy += k * db[k];
    }
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), offset = (sy - slope * sx) / n;
    double spread = 0.0;
    for (size_t k = 0; k < db.size(); ++k)
        spread += std::pow(db[k] - (offset + slope * k), 2.0);
    return std::sqrt(spread / n);
}

double midiHz(int note)
{
    return 440.0 * std::exp2((note - 69) / 12.0);
}

} // namespace

TEST_CASE("capo at 0 passes the input straight through, with no delay")
{
    CapoShifter capo;
    capo.prepare(kRate);
    auto x = chord({ 40, 47, 52 }, 0.5);
    const auto input = x;
    runCapo(capo, x);
    for (size_t i = 0; i < x.size(); ++i)
        REQUIRE(x[i] == input[i]);
    CHECK_FALSE(capo.shifting());
}

TEST_CASE("capo shifts single notes and chords to the right pitch")
{
    for (const int semitones : { -1, -2, -5, 2, 12, -12 })
    {
        CAPTURE(semitones);
        CapoShifter capo;
        capo.prepare(kRate);
        capo.setRatio(std::exp2(semitones / 12.0));
        auto x = pluck(196.0, 1.5);
        runCapo(capo, x);
        const double target = 196.0 * std::exp2(semitones / 12.0);
        const double shifted = toneAt(x, target, 24000, 72000), original = toneAt(x, 196.0, 24000, 72000);
        CHECK(shifted > 0.15);
        if (semitones != -12) // an octave down, the old fundamental is the new second harmonic
            CHECK(shifted > 10.0 * original);
    }
}

TEST_CASE("capo doesn't warble on low notes or chords, as the old shifter did")
{
    // single notes and chords, each note's fundamental (the chords' lowest three) watched for wobble
    const std::vector<std::vector<int>> cases = {
        { 40 }, { 33 }, { 43 }, { 48 },                                   // low E, drop A, G2, C3
        { 40, 47, 52 }, { 33, 40, 45 }, { 42, 49, 54 }, { 48, 55, 60 },  // power chords
        { 48, 52, 55, 60, 64 }, { 40, 47, 52, 56, 59, 64 }, { 45, 52, 57, 60, 64 }, // open C, E, A minor
    };
    double total = 0.0, oldTotal = 0.0;
    for (const std::vector<int>& notes : cases)
    {
        std::vector<float> input;
        if (notes.size() == 1)
            input = pluck(midiHz(notes[0]), 2.5);
        else
        {
            input.assign(static_cast<size_t>(2.5 * kRate), 0.0f);
            uint32_t seed = 1;
            for (const int note : notes)
            {
                const auto n = pluck(midiHz(note), 2.5, 0.0, 0.12, seed++);
                for (size_t i = 0; i < input.size(); ++i)
                    input[i] += n[i];
            }
        }
        for (const int semitones : { -1, -2, 2 })
        {
            CAPTURE(notes[0]);
            CAPTURE(notes.size());
            CAPTURE(semitones);
            const double ratio = std::exp2(semitones / 12.0);
            CapoShifter capo;
            capo.prepare(kRate);
            capo.setRatio(ratio);
            auto x = input;
            runCapo(capo, x);

            // the old Capo: a delay-line voice with its two taps half of a 50 ms window apart
            DelayLine line;
            line.prepare(static_cast<size_t>(0.12 * kRate) + 8);
            PitchVoice voice;
            const auto window = static_cast<float>(0.05 * kRate);
            voice.reset(window);
            auto old = input;
            for (float& s : old)
            {
                line.write(s);
                s = voice.read(line, ratio, window);
            }
            for (size_t k = 0; k < std::min<size_t>(3, notes.size()); ++k)
            {
                const double hz = midiHz(notes[k]) * ratio;
                const double wobble = wobbleDb(x, hz, 19200, 115200), oldWobble = wobbleDb(old, hz, 19200, 115200);
                total += wobble;
                oldTotal += oldWobble;
                if (notes.size() == 1)
                    CHECK(wobble < 0.2); // a single note is a clean resampling between in-phase splices
            }
        }
    }
    MESSAGE("each note's wobble, all together: ", total, " dB (the old shifter: ", oldTotal, " dB)");
    CHECK(total < 0.65 * oldTotal);
}

TEST_CASE("capo shifting down: a new note's attack comes through within a few milliseconds")
{
    // a note that rings long enough for the delay to grow, then a pause, then a new note
    for (const int semitones : { -1, -2, -5 })
    {
        CAPTURE(semitones);
        std::vector<float> x = pluck(110.0, 1.2);
        for (size_t i = static_cast<size_t>(0.9 * kRate); i < x.size(); ++i)
            x[i] = 0.0f;
        const auto second = pluck(146.8, 1.6, 1.2);
        x.resize(second.size(), 0.0f);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += second[i];
        CapoShifter capo;
        capo.prepare(kRate);
        capo.setRatio(std::exp2(semitones / 12.0));
        runCapo(capo, x);
        const auto attack = static_cast<size_t>(1.2 * kRate);
        size_t heard = attack;
        while (heard < x.size() && std::fabs(x[heard]) < 0.05f)
            ++heard;
        const double lateMs = static_cast<double>(heard - attack) / kRate * 1000.0;
        CAPTURE(lateMs);
        CHECK(lateMs < 5.0);
    }
}

TEST_CASE("the taps read between samples without losing highs or folding any back")
{
    SincReader reader;
    reader.prepare();
    // what's left of a sine at `hz` read `ratio` times as fast, and what's wrong with it, against the sine itself
    auto read = [&](double hz, double ratio) {
        reader.setRatio(ratio);
        std::vector<float> x(4096);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate));
        double level = 0.0, wrong = 0.0;
        int count = 0;
        for (double at = SincReader::kHalf; at + SincReader::kHalf + 1 < 4096.0; at += ratio, ++count)
        {
            const double whole = std::floor(at);
            const float y = reader.read(x.data() + static_cast<size_t>(whole) - (SincReader::kHalf - 1),
                                        static_cast<float>(at - whole));
            level += 2.0 * y * y;
            wrong += 2.0 * std::pow(y - std::sin(2.0 * M_PI * hz * at / kRate), 2.0);
        }
        return std::pair<double, double> { std::sqrt(level / count), std::sqrt(wrong / count) };
    };
    for (const double ratio : { 0.5, 0.749, 0.944 })
        for (const double hz : { 82.4, 1000.0, 8000.0, 16000.0 })
        {
            CAPTURE(ratio);
            CAPTURE(hz);
            CHECK(read(hz, ratio).second < 0.002);
        }
    // shifting up: what still fits comes through, what doesn't is filtered out
    CHECK(read(1000.0, 1.5).second < 0.002);
    CHECK(read(12000.0, 1.5).second < 0.03);
    CHECK(read(20000.0, 1.5).first < 0.03); // (30 kHz: would sound at 18)
    CHECK(read(18000.0, 2.0).first < 0.03);
    CHECK(read(8000.0, 8.0).first < 0.03);
}

TEST_CASE("picks are found at once, also over ringing strings, and a steady low note has none")
{
    for (const bool keen : { false, true })
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(keen);
        CAPTURE(rate);
        PickDetector picks;
        picks.prepare(rate, keen);
        // a drop A string ringing on, its overtones dying down as a string's do; at 1 s a quieter one is picked over it
        // (a string let go moves with its edge first: its overtones start together)
        std::vector<double> found;
        for (int i = 0; i < static_cast<int>(2.0 * rate); ++i)
        {
            const double t = i / rate - 0.1;
            double x = 0.0;
            for (int h = 1; h <= 60; ++h)
            {
                const double hz = h * 55.0;
                if (t > 0.0)
                    x += 0.2 / h * std::min(t / 0.001, 1.0) * std::exp(-t * (0.5 + 0.2 * h)) * std::cos(2.0 * M_PI * hz * t);
                if (t > 0.9)
                    x += 0.06 / h * std::min((t - 0.9) / 0.001, 1.0) * std::exp(-(t - 0.9) * (0.5 + 0.2 * h))
                         * std::cos(2.0 * M_PI * 3.0 * hz * (t - 0.9));
            }
            if (picks.process(static_cast<float>(x)))
                found.push_back(i / rate);
        }
        REQUIRE(found.size() == 2);
        CHECK(found[0] == doctest::Approx(0.1015).epsilon(0.02));
        CHECK(found[1] - 1.0 < 0.003);
        CHECK(found[1] >= 1.0);
    }
}

namespace {

// A low A picked every 55 ms: each pick is little brighter than the one before still was up to 40 ms ago, but it's sudden,
// with the pick's own scratch, as on the owner's recordings
std::vector<float> fastPicking(double rate, int picks)
{
    std::vector<float> x(static_cast<size_t>((0.1 + 0.055 * picks) * rate));
    std::mt19937 rng(9);
    std::uniform_real_distribution<double> any(0.0, 2.0 * M_PI);
    for (int n = 0; n < picks; ++n)
    {
        const double at = 0.1 + 0.055 * n;
        for (int h = 1; h <= 90; ++h)
        {
            const double phase = any(rng), hz = h * 55.0 * std::sqrt(1.0 + 5e-5 * h * h);
            for (auto i = static_cast<size_t>(std::ceil(at * rate)); i < x.size(); ++i)
            {
                const double t = static_cast<double>(i) / rate - at;
                if (t > 0.058)
                    break; // (the next pick stops it)
                x[i] += static_cast<float>(0.15 / h * std::min(t / 0.0003, 1.0) * std::min((0.058 - t) / 0.003, 1.0)
                                           * std::exp(-(4.0 + 0.15 * h) * t) * std::sin(2.0 * M_PI * hz * t + phase));
            }
        }
        std::normal_distribution<double> scratch(0.0, 0.012);
        for (auto i = static_cast<size_t>(std::ceil(at * rate)); i < static_cast<size_t>((at + 0.006) * rate); ++i)
            x[i] += static_cast<float>(scratch(rng) * std::exp(-(static_cast<double>(i) / rate - at) / 0.0012));
    }
    return x;
}

} // namespace

TEST_CASE("fast picking: a keen detector finds picks hardly brighter than the last")
{
    constexpr int kPicks = 12;
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        const std::vector<float> x = fastPicking(rate, kPicks);
        int found[2] = {}, strays = 0;
        for (const bool keen : { false, true })
        {
            PickDetector picks;
            picks.prepare(rate, keen);
            for (size_t i = 0; i < x.size(); ++i)
                if (picks.process(x[i]))
                {
                    const double since = std::fmod(static_cast<double>(i) / rate - 0.1 + 1e-9, 0.055);
                    if (since < 0.003)
                        ++found[keen ? 1 : 0];
                    else if (keen)
                        ++strays;
                }
        }
        CAPTURE(found[0]);
        CAPTURE(found[1]);
        CHECK(found[1] >= kPicks * 3 / 4);
        CHECK(found[0] <= kPicks / 3); // (what the plain one makes of it, or this tests nothing)
        CHECK(strays == 0);
    }
}

TEST_CASE("capo: fast picking doesn't fall behind")
{
    // (35 ms of waveform always reach back over the last pick, so nothing matched, and it waited for the end of its
    // range: 18 to 30 ms behind here on average, 56 at worst)
    constexpr int kPicks = 20;
    const std::vector<float> picked = fastPicking(kRate, kPicks);
    for (const int semitones : { -7, -5, -2 })
    {
        CAPTURE(semitones);
        CapoShifter capo;
        capo.prepare(kRate);
        capo.setRatio(std::exp2(semitones / 12.0));
        std::vector<float> x = picked;
        double sum = 0.0, longest = 0.0;
        int next = 1;
        for (size_t i = 0; i < x.size(); ++i)
        {
            float* io[1] = { x.data() + i };
            capo.process(io, 1, 1);
            const double delay = capo.delay() / kRate * 1000.0;
            longest = std::max(longest, delay);
            // 4 ms into each pick but the first
            if (next < kPicks && static_cast<double>(i) / kRate >= 0.104 + 0.055 * next)
            {
                sum += delay;
                ++next;
            }
        }
        const double mean = sum / (kPicks - 1);
        CAPTURE(mean);
        CAPTURE(longest);
        REQUIRE(next == kPicks);
        CHECK(mean < 8.0);
        CHECK(longest < 45.0);
    }
}

TEST_CASE("capo: a note picked over strings that still ring comes through at once too")
{
    // (until 2026-12-24 it was 5 ms late shifting down, 28 to 33 shifting up)
    for (const int semitones : { -7, -5, -2, 2, 5 })
    {
        CAPTURE(semitones);
        std::vector<float> x = chord({ 40, 47, 52 }, 1.5);
        const auto second = pluck(midiHz(76), 1.5, 1.0, 0.2, 4);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += second[i];
        CapoShifter capo;
        capo.prepare(kRate);
        capo.setRatio(std::exp2(semitones / 12.0));
        runCapo(capo, x);
        // the new note's octave, where the chord has nothing left to speak of
        const double hz = 4.0 * midiHz(76) * std::sqrt(1.0 + 16e-4) * std::exp2(semitones / 12.0);
        const double settled = toneAt(x, hz, 52800, 55200);
        size_t heard = 47000;
        while (heard < 52800 && toneAt(x, hz, heard - 240, heard + 240) < 0.5 * settled)
            heard += 24;
        const double lateMs = (static_cast<double>(heard) - 48000.0) / kRate * 1000.0;
        CAPTURE(lateMs);
        CHECK(lateMs < (semitones < 0 ? 4.5 : 15.0));
        CHECK(lateMs > -3.0);
    }
}

TEST_CASE("capo sweeping fast up and down never runs out of room")
{
    // a splice made on the way down still crossfades when the pitch goes up: its fade must not outlast the tap's room
    for (const double hz : { 0.7, 2.0, 8.0 })
        for (const double depth : { 2.0, 12.0, 24.0 })
        {
            CAPTURE(hz);
            CAPTURE(depth);
            CapoShifter capo;
            capo.prepare(kRate);
            auto x = chord({ 33, 45, 52 }, 3.0);
            double closest = 1e9;
            for (size_t i = 0; i + 32 <= x.size(); i += 32)
            {
                capo.setRatio(std::exp2(depth / 12.0 * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate)));
                float* io[1] = { x.data() + i };
                capo.process(io, 1, 32);
                if (capo.delay() != 0.0)
                    closest = std::min(closest, capo.delay());
            }
            CHECK(closest > 4.0);
            for (const float s : x)
                REQUIRE(std::fabs(s) < 2.0f);
        }
}

TEST_CASE("capo keeps stereo channels together, stays quiet for silence and doesn't allocate")
{
    CapoShifter capo;
    capo.prepare(kRate);
    capo.setRatio(std::exp2(-2.0 / 12.0));
    auto left = chord({ 40, 47, 52, 56, 59, 64 }, 1.0);
    auto right = left;
    {
        testing::AllocationGuard guard;
        for (size_t i = 0; i < left.size(); i += 64)
        {
            float* io[2] = { left.data() + i, right.data() + i };
            capo.process(io, 2, 64);
        }
        CHECK(guard.count() == 0);
    }
    for (size_t i = 0; i < left.size(); ++i)
        REQUIRE(left[i] == right[i]);
    for (const float s : left)
        REQUIRE(std::isfinite(s));

    CapoShifter quiet;
    quiet.prepare(kRate);
    quiet.setRatio(std::exp2(3.0 / 12.0));
    std::vector<float> silence(48000, 0.0f);
    runCapo(quiet, silence);
    for (const float s : silence)
        REQUIRE(s == 0.0f);
}

TEST_CASE("capo shifts steady low notes, down to a 5-string's low B and drop A")
{
    // a steady note with six harmonics: a low note's sharp edge once a period was taken for a pick (each jumping to the
    // newest input), and 10 ms of waveform matched spots a fraction of a bass note's period away; either undid the
    // shift, and an 82 Hz low E came out at its own pitch (2026-12-20)
    for (const double hz : { 27.5, 30.87, 41.2, 55.0, 82.4, 110.0 })
        for (const int semitones : { -5, -2, -1, 1, 2, 7, 12 })
        {
            CAPTURE(hz);
            CAPTURE(semitones);
            CapoShifter capo;
            capo.prepare(kRate);
            const double ratio = std::exp2(semitones / 12.0);
            capo.setRatio(ratio);
            std::vector<float> x(96000);
            for (size_t i = 0; i < x.size(); ++i)
            {
                double v = 0.0;
                for (int h = 1; h <= 6; ++h)
                    v += 0.15 / h * std::sin(2.0 * M_PI * hz * h * static_cast<double>(i) / kRate + h);
                x[i] = static_cast<float>(v);
            }
            runCapo(capo, x, 32);
            CHECK(toneAt(x, hz * ratio, 48000, 96000) > 4.0 * toneAt(x, hz, 48000, 96000));
        }
}

TEST_CASE("capo shifting up keeps its delay when no splice matches (a moving ratio, a broken waveform)")
{
    // a whammy's sweep up to an octave, starting where the sine restarts out of phase: splices forced one after another
    // once each lost the crossfade's length, until the delay went below zero (2026-12-20)
    for (const double toe : { 12.0, 24.0 })
    {
        CAPTURE(toe);
        CapoShifter shifter;
        shifter.prepare(kRate);
        std::vector<float> x(96000);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * 440.0 * static_cast<double>(i % 48000) / kRate));
        const double coeff = 1.0 - std::exp(-1.0 / (0.02 * kRate));
        double position = 0.0;
        double lowest = 1e9;
        for (size_t start = 0; start < x.size(); start += 32)
        {
            if (start >= 48000)
                for (int k = 0; k < 32; ++k)
                    position += (1.0 - position) * coeff;
            const double semitones = toe * position;
            shifter.setRatio(std::fabs(semitones) < 0.005 ? 1.0 : std::exp2(semitones / 12.0));
            float* io[1] = { x.data() + start };
            shifter.process(io, 1, 32);
            if (start >= 49000)
                lowest = std::min(lowest, shifter.delay());
        }
        CHECK(lowest >= 2.0);
        const double target = 440.0 * std::exp2(toe / 12.0);
        CHECK(toneAt(x, target, 72000, 96000) > 10.0 * toneAt(x, 440.0, 72000, 96000));
    }
}

TEST_CASE("capo back to 0 returns to the dry input with no delay")
{
    CapoShifter capo;
    capo.prepare(kRate);
    capo.setRatio(std::exp2(-2.0 / 12.0));
    auto x = pluck(110.0, 1.0);
    runCapo(capo, x);
    CHECK(capo.shifting());
    capo.setRatio(1.0);
    auto y = pluck(110.0, 0.2, 0.0, 0.3, 9);
    const auto input = y;
    runCapo(capo, y);
    CHECK_FALSE(capo.shifting());
    for (size_t i = 1000; i < y.size(); ++i) // after the crossfade
        REQUIRE(y[i] == input[i]);
}

TEST_CASE("capo at other sample rates")
{
    for (const double rate : { 44100.0, 96000.0, 192000.0 })
    {
        CAPTURE(rate);
        CapoShifter capo;
        capo.prepare(rate);
        capo.setRatio(std::exp2(-2.0 / 12.0));
        std::vector<float> x(static_cast<size_t>(rate));
        for (size_t i = 0; i < x.size(); ++i)
            x[i] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * 220.0 * static_cast<double>(i) / rate));
        for (size_t i = 0; i < x.size(); i += 256)
        {
            float* io[1] = { x.data() + i };
            capo.process(io, 1, static_cast<uint32_t>(std::min<size_t>(256, x.size() - i)));
        }
        // the shifted tone, by counting zero crossings over the second half
        size_t crossings = 0;
        for (size_t i = x.size() / 2 + 1; i < x.size(); ++i)
            crossings += (x[i - 1] < 0.0f) != (x[i] < 0.0f);
        const double hz = static_cast<double>(crossings) / 2.0 / 0.5;
        CHECK(hz == doctest::Approx(220.0 * std::exp2(-2.0 / 12.0)).epsilon(0.02));
    }
}

TEST_CASE("the engine's Retune: the chain hears the shift, the tuner the guitar")
{
    Engine engine { testing::testRegistry() };
    constexpr uint32_t buffer = 256;
    engine.prepare(kRate, buffer);
    engine.setParameter(kParamLimiter, 0.0f);
    const int retune = pedalSlot(kRetunePedal);
    engine.setParameter(slotBypassParam(retune), 0.0f);
    engine.setParameter(slotParam(retune, kRetuneParamShift),
                        kRetuneBlockDescriptor.params[kRetuneParamShift].toNormalized(-12.0f));
    engine.setParameter(kParamTuner, 1.0f);
    engine.setParameter(kParamTunerMute, 0.0f);
    std::vector<float> in(buffer * 188), outL(in.size()), outR(in.size());
    for (size_t i = 0; i < in.size(); ++i)
        in[i] = static_cast<float>(0.3 * std::sin(2.0 * M_PI * 440.0 * static_cast<double>(i) / kRate));
    for (size_t i = 0; i < in.size(); i += buffer)
    {
        const float* inputs[2] = { in.data() + i, in.data() + i };
        float* outputs[2] = { outL.data() + i, outR.data() + i };
        engine.process(inputs, outputs, buffer);
    }
    CHECK(toneAt(outL, 220.0, 24000, 48000) > 10.0 * toneAt(outL, 440.0, 24000, 48000));
    engine.analyzeTuner();
    CHECK(engine.getParameter(kParamTunerFrequency) == doctest::Approx(440.0).epsilon(0.01));
}

TEST_CASE("Capo blocks are retired: the first one on gives Retune its shift")
{
    const ParamSpec shift { "Shift", "st", -12.0f, 12.0f, -1.0f, ParamScale::Stepped };
    const ParamSpec fine { "Fine", "ct", -50.0f, 50.0f, 0.0f, ParamScale::Linear };
    auto capoBlock = [&](int slot, float semitones, float cents, bool bypass) {
        BlockState block;
        block.typeId = kRetiredCapoType;
        block.slot = slot;
        block.bypass = bypass;
        block.params[0] = shift.toNormalized(semitones);
        block.params[1] = fine.toNormalized(cents);
        return block;
    };

    ChainState chain;
    BlockState gain;
    gain.typeId = "test.gain";
    gain.slot = 0;
    chain.blocks.push_back(gain);
    chain.blocks.push_back(capoBlock(1, -2.0f, 0.0f, true));
    chain.blocks.push_back(capoBlock(2, -3.0f, 10.0f, false));
    chain.blocks.push_back(capoBlock(3, 5.0f, 0.0f, false));
    chain.midi.push_back({ 0, 20, slotParam(2, 0), false });
    chain.midi.push_back({ 0, 21, slotParam(2, 1), false });
    chain.midi.push_back({ 0, 22, slotParam(2, 2), false }); // its Dry: gone
    chain.midi.push_back({ 0, 23, slotBypassParam(2), false });
    chain.midi.push_back({ 0, 24, slotParam(0, 0), false });

    const std::optional<CapoSettings> settings = retireCapos(chain);
    REQUIRE(settings);
    CHECK(settings->semitones == -3.0f);
    CHECK(settings->cents == doctest::Approx(10.0f));
    REQUIRE(chain.blocks.size() == 1);
    CHECK(chain.blocks[0].typeId == "test.gain");
    REQUIRE(chain.midi.size() == 3);
    CHECK(chain.midi[0].param == slotParam(pedalSlot(kRetunePedal), kRetuneParamShift));
    CHECK(chain.midi[1].param == slotParam(pedalSlot(kRetunePedal), kRetuneParamFine));
    CHECK(chain.midi[2].param == slotParam(0, 0));
    CHECK(chain.validate(testing::testRegistry()));

    // a bypassed one alone gives 0, as it sounded; no Capo, nothing
    ChainState off;
    off.blocks.push_back(capoBlock(4, -2.0f, 0.0f, true));
    const std::optional<CapoSettings> zero = retireCapos(off);
    REQUIRE(zero);
    CHECK(zero->semitones == 0.0f);
    CHECK(off.blocks.empty());
    ChainState none;
    none.blocks.push_back(gain);
    CHECK_FALSE(retireCapos(none));
}

TEST_CASE("Retune is a MIDI-mappable global pedal, not in presets")
{
    const int retune = pedalSlot(kRetunePedal);
    const uint32_t shift = slotParam(retune, kRetuneParamShift);
    const uint32_t fine = slotParam(retune, kRetuneParamFine);
    CHECK(isMidiMappable(shift));
    CHECK(isMidiMappable(fine));
    CHECK(isMidiMappable(slotBypassParam(retune)));
    CHECK_FALSE(isMidiMappable(kParamCapo)); // the old capo's, hidden and unused
    CHECK(std::string(globalParamSpec(shift).name) == "Retune");
    CHECK(globalParamSpec(shift).def
          == doctest::Approx(kRetuneBlockDescriptor.params[kRetuneParamShift].toNormalized(0.0f)));
    const std::vector<uint32_t>& inPresets = presetGlobalParams();
    for (uint32_t param = kParamPedalBase; param < kParamCount; ++param)
        CHECK(std::find(inPresets.begin(), inPresets.end(), param) == inPresets.end());
}
