// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "RealTracking.hpp"
#include "TestSupport.hpp"
#include "engine/Engine.hpp"
#include "engine/tuner/PitchDetector.hpp"
#include "engine/tuner/Tuner.hpp"
#include "engine/tuner/TunerDisplay.hpp"

#include <cmath>
#include <functional>
#include <random>
#include <thread>
#include <vector>

using namespace lunarrig;

namespace {

double cents(double f, double reference)
{
    return 1200.0 * std::log2(f / reference);
}

// A note with harmonics (falling as 1/h), slightly decaying, with some noise
std::vector<float> tone(double frequency, double sampleRate, size_t length, int harmonics, double noise,
                        double phase = 0.3, uint32_t seed = 1)
{
    std::mt19937 random(seed);
    std::normal_distribution<double> gaussian(0.0, noise);
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        const double t = static_cast<double>(i) / sampleRate;
        double v = 0.0;
        for (int h = 1; h <= harmonics; ++h)
        {
            if (frequency * h < sampleRate / 2)
                v += std::sin(2.0 * M_PI * frequency * h * t + phase * h) / h;
        }
        out[i] = static_cast<float>(0.3 * v * std::exp(-t * 0.5) + (noise > 0 ? gaussian(random) : 0.0));
    }
    return out;
}

} // namespace

// Accuracy target (docs/Requirements.md): within 0.1 cent from a 5-string bass's low B (31 Hz) to the 24th fret of
// a guitar's high E (1319 Hz)
TEST_CASE("the pitch detector is accurate to 0.1 cent from 31 Hz to 1319 Hz")
{
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        PitchDetector detector;
        uint32_t size = 1;
        while (size < 0.085 * rate)
            size <<= 1;
        detector.prepare(rate, size, 25.0, 1500.0);
        const uint32_t span = detector.maxSpan();

        double worst = 0.0;
        for (double f = 30.87; f < 1320.0; f *= 1.0293) // every half semitone from low B
        {
            CAPTURE(f);
            // a pure sine, a note rich in harmonics, and a noisy note with a weak fundamental (low notes on a bass)
            for (int variant = 0; variant < 3; ++variant)
            {
                CAPTURE(variant);
                std::vector<float> x = tone(f, rate, span, variant == 0 ? 1 : 8, variant == 2 ? 0.002 : 0.0, 0.3,
                                            static_cast<uint32_t>(f));
                if (variant == 2)
                {
                    const std::vector<float> fundamental = tone(f, rate, span, 1, 0.0);
                    for (uint32_t i = 0; i < span; ++i)
                        x[i] -= 0.85f * fundamental[i];
                }
                const PitchDetector::Result r = detector.detect(x.data(), span);
                REQUIRE(r.frequency > 0.0);
                const double error = std::fabs(cents(r.frequency, f));
                CHECK(error < 0.1);
                CHECK(r.clarity > 0.9);
                worst = std::max(worst, error);
            }
        }
        MESSAGE("worst error at " << rate << " Hz: " << worst << " cents");
    }
}

TEST_CASE("the pitch detector follows a note change within one window")
{
    const double rate = 48000.0;
    PitchDetector detector;
    detector.prepare(rate, 4096, 25.0, 1500.0);
    const uint32_t span = detector.maxSpan();
    const std::vector<float> a = tone(110.0, rate, span, 6, 0.0);
    const std::vector<float> d = tone(146.83, rate, span, 6, 0.0);
    std::vector<float> x(a.begin(), a.begin() + span - 4096);
    x.insert(x.end(), d.begin(), d.begin() + 4096);
    const PitchDetector::Result r = detector.detect(x.data(), span);
    CHECK(std::fabs(cents(r.frequency, 146.83)) < 0.5);
}

TEST_CASE("the tuner analyses pushed audio, gates silence and forgets old audio on restart")
{
    const double rate = 48000.0;
    Tuner tuner;
    tuner.prepare(rate);
    CHECK(tuner.analyze().frequency == 0.0);

    const std::vector<float> note = tone(82.41, rate, 32768, 6, 0.0);
    for (size_t i = 0; i + 256 <= note.size(); i += 256)
        tuner.push(note.data() + i, nullptr, 256);
    const PitchDetector::Result r = tuner.analyze();
    CHECK(std::fabs(cents(r.frequency, 82.41)) < 0.1);

    // stereo input is analysed as the sum; a very quiet note still works
    std::vector<float> quiet(note);
    for (float& v : quiet)
        v *= 0.002f; // about -60 dBFS
    tuner.restart();
    CHECK(tuner.analyze().frequency == 0.0);
    for (size_t i = 0; i + 256 <= quiet.size(); i += 256)
        tuner.push(quiet.data() + i, quiet.data() + i, 256);
    CHECK(std::fabs(cents(tuner.analyze().frequency, 82.41)) < 0.1);

    const std::vector<float> silence(4096 * 4, 0.0f);
    tuner.push(silence.data(), nullptr, static_cast<uint32_t>(silence.size()));
    CHECK(tuner.analyze().frequency == 0.0);
}

namespace {

// Pushes `signal` through a tuner in 256-sample buffers, analysing every 4 buffers (about 20 ms, as the plugin
// does), and returns the worst error of any reading and how many readings there were
std::pair<double, int> track(const std::vector<float>& signal, double frequency, double rate)
{
    Tuner tuner;
    tuner.prepare(rate);
    double worst = 0.0;
    int readings = 0;
    for (size_t b = 0; (b + 1) * 256 <= signal.size(); ++b)
    {
        tuner.push(signal.data() + b * 256, nullptr, 256);
        if (b % 4 != 3)
            continue;
        const PitchDetector::Result r = tuner.analyze();
        if (r.frequency > 0.0)
        {
            worst = std::max(worst, std::fabs(cents(r.frequency, frequency)));
            ++readings;
        }
    }
    return { worst, readings };
}

} // namespace

TEST_CASE("the tuner stays accurate through a note's start and end: unsteady audio gives no reading")
{
    const double rate = 48000.0;

    SUBCASE("a gated tone: 1% attack, 10% linear fade, 50 ms gap, repeated")
    {
        const double f = 111.0;
        const int toneLength = 45600, attack = toneLength / 100, decay = toneLength / 10;
        std::vector<float> x(48000 * 3, 0.0f);
        for (size_t i = 0; i < x.size(); ++i)
        {
            const int j = static_cast<int>(i % 48000);
            if (j >= toneLength)
                continue;
            double amp = 0.3;
            if (j < attack)
                amp *= j / static_cast<double>(attack);
            if (j >= toneLength - decay)
                amp *= (toneLength - j) / static_cast<double>(decay);
            x[i] = static_cast<float>(amp * std::sin(2.0 * M_PI * f / rate * j));
        }
        const auto [worst, readings] = track(x, f, rate);
        CHECK(readings > 100);
        CHECK(worst < 0.1);
    }

    SUBCASE("a plucked note: harmonics decaying faster the higher they are, from silence")
    {
        const double f = 146.83; // D3
        std::vector<float> x(48000 * 3, 0.0f);
        for (size_t i = 4800; i < x.size(); ++i)
        {
            const double t = (i - 4800) / rate;
            double v = 0.0;
            for (int h = 1; h <= 12; ++h)
                v += std::exp(-t * (0.8 + 0.6 * h)) * std::sin(2.0 * M_PI * f * h * t + h) / h;
            x[i] = static_cast<float>(0.5 * std::min(1.0, t / 0.002) * v);
        }
        const auto [worst, readings] = track(x, f, rate);
        CHECK(readings > 100);
        CHECK(worst < 0.1);
    }
}

namespace {

// Pushes `signal` in 240-sample buffers, analysing every 10 ms as the plugin does; calls back with the time and reading
void readings(const std::vector<float>& signal, double rate,
              const std::function<void(double, const PitchDetector::Result&)>& each)
{
    Tuner tuner;
    tuner.prepare(rate);
    for (size_t b = 0; (b + 1) * 240 <= signal.size(); ++b)
    {
        tuner.push(signal.data() + b * 240, nullptr, 240);
        if (b % 2 == 1)
            each(static_cast<double>((b + 1) * 240) / rate, tuner.analyze());
    }
}

} // namespace

// 2026-12-25: it waited for the full 85 ms window whatever the note
TEST_CASE("the tuner reads a new note as soon as a few of its periods have sounded")
{
    const double rate = 48000.0;
    for (const auto& [f, limit] : { std::pair { 329.63, 0.045 }, { 146.83, 0.045 }, { 82.41, 0.065 }, { 30.87, 0.12 } })
    {
        CAPTURE(f);
        const std::vector<float> note = tone(f, rate, 48000, 8, 0.0001);
        std::vector<float> x(4800, 0.0f);
        x.insert(x.end(), note.begin(), note.end());
        double first = 0.0, worst = 0.0;
        readings(x, rate, [&](double t, const PitchDetector::Result& r) {
            if (r.frequency <= 0.0)
                return;
            if (first == 0.0)
                first = t - 0.1;
            worst = std::max(worst, std::fabs(cents(r.frequency, f)));
        });
        CHECK(first > 0.0);
        CHECK(first < limit);
        CHECK(worst < 1.0);
    }
}

TEST_CASE("the tuner's reading keeps up with a peg being turned")
{
    const double rate = 48000.0;
    // still for a second, 30 cents up within the next, still again
    auto pitch = [](double t) { return 30.0 * std::clamp(t - 1.0, 0.0, 1.0); };
    std::vector<float> x(static_cast<size_t>(3 * rate));
    double phase = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        phase += 2.0 * M_PI * 110.0 * std::exp2(pitch(i / rate) / 1200.0) / rate;
        x[i] = static_cast<float>(0.2 * (std::sin(phase) + 0.6 * std::sin(2 * phase + 1) + 0.3 * std::sin(3 * phase + 2)));
    }
    TunerDisplay display;
    double behind = 0.0, needleBehind = 0.0, settled = 0.0;
    int count = 0;
    readings(x, rate, [&](double t, const PitchDetector::Result& r) {
        if (r.frequency > 0.0)
            display.reading(r.frequency, t);
        display.tick(t);
        const double c = cents(r.frequency, 110.0);
        if (t > 1.3 && t < 2.0)
        {
            behind += pitch(t) - c;
            needleBehind += pitch(t) - display.needleCents(440.0);
            ++count;
        }
        if (t > 2.2)
            settled = std::max(settled, std::fabs(display.needleCents(440.0) - 30.0));
    });
    CHECK(behind / count / 30.0 < 0.06);       // seconds; was 0.17
    CHECK(needleBehind / count / 30.0 < 0.09); // was 0.33
    CHECK(settled < 0.5);
}

TEST_CASE("the tuner keeps a ringing note's octave when its fundamental has died away, and hears a new note there")
{
    const double rate = 48000.0;
    // the odd partials die in under a second, the even ones ring on
    std::vector<float> x(static_cast<size_t>(8 * rate));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = i / rate;
        double v = 0.0;
        for (int h = 1; h <= 6; ++h)
            v += std::exp(-t * (h % 2 ? 1.8 : 0.2)) * std::sin(2.0 * M_PI * 82.41 * h * t + h) / h;
        x[i] = static_cast<float>(0.2 * v);
    }
    // then the 12th fret's harmonic is picked
    const size_t pick = static_cast<size_t>(6 * rate);
    for (size_t i = pick; i < x.size(); ++i)
    {
        const double t = (i - pick) / rate;
        x[i] = static_cast<float>(0.2 * std::exp(-t * 0.3) * (std::sin(2.0 * M_PI * 164.82 * t) + 0.3 * std::sin(4.0 * M_PI * 164.82 * t)));
    }
    // and with dropouts in the audio, after which it used to forget what was ringing (found in a real host)
    bool dropouts = false;
    SUBCASE("clean") {}
    SUBCASE("with dropouts") { dropouts = true; }
    for (size_t at = 20000; dropouts && at + 512 < x.size(); at += 31000)
        std::fill_n(x.begin() + static_cast<std::ptrdiff_t>(at), 512, 0.0f);
    double low = 0.0, high = 0.0;
    int readingsLow = 0, readingsHigh = 0;
    readings(x, rate, [&](double t, const PitchDetector::Result& r) {
        if (r.frequency <= 0.0)
            return;
        if (t < 6.0)
        {
            // in the first moments the short windows lean a little on partials that are dying this fast
            const double error = std::fabs(cents(r.frequency, 82.41));
            CHECK(error < (dropouts ? 50.0 : 1.0));
            if (t > 0.1)
                low = std::max(low, error);
            ++readingsLow;
        }
        else if (t > 6.1)
        {
            high = std::max(high, std::fabs(cents(r.frequency, 164.82)));
            ++readingsHigh;
        }
    });
    CHECK(readingsLow > (dropouts ? 400 : 550));
    CHECK(readingsHigh > (dropouts ? 130 : 180));
    CHECK(low < (dropouts ? 50.0 : 0.3));
    CHECK(high < (dropouts ? 50.0 : 0.3));
}

// What the synthetic notes didn't show (2026-12-25; docs/Architecture.md 4.9): the tuner before that day read these long
// notes an octave high for 58% (bass) and 7% (guitar) of their time, and took 95 ms (median, from the list's start of
// it, some 15 ms after the pick) to read a fretted note
TEST_CASE("the tuner on the owner's recordings")
{
    std::vector<double> firsts;
    int clipsHeard = 0;
    for (const realtracking::Clip& clip : realtracking::clips())
    {
        const bool sustain = clip.name == "gtr-sustain" || clip.name == "bass-sustain";
        if (!sustain && clip.name != "gtr-frets")
            continue;
        CAPTURE(clip.name);
        ++clipsHeard;
        // each note's stretch: lists split one where it may also sound as something else ("A1|A#1", "B0|B1")
        struct Played { double start, end; realtracking::Notes notes; };
        std::vector<Played> played;
        for (const auto& segment : clip.segments)
        {
            const realtracking::Notes notes = segment.groups.empty() ? segment.played : segment.groups.front();
            if (segment.any || notes.none())
                continue;
            if (!played.empty() && (played.back().notes & notes).any() && segment.start - played.back().end < 0.02)
            {
                played.back().end = segment.end;
                played.back().notes &= notes;
            }
            else
                played.push_back({ segment.start, segment.end, notes });
        }
        std::vector<double> first(played.size(), -1.0);
        int right = 0, wrong = 0;
        readings(clip.signal, realtracking::kRate, [&](double t, const PitchDetector::Result& r) {
            for (size_t i = 0; i < played.size(); ++i)
            {
                const Played& p = played[i];
                if (t <= p.start || t >= p.end || p.end - p.start < 0.35 || r.frequency <= 0.0)
                    continue;
                const bool ok = std::fabs(69.0 + 12.0 * std::log2(r.frequency / 440.0) - realtracking::lowestNote(p.notes)) < 0.8;
                if (ok && first[i] < 0.0)
                    first[i] = t - p.start;
                if (t > p.start + 0.2)
                    ++(ok ? right : wrong);
            }
        });
        CHECK(right > 1000);
        CHECK(wrong <= right / 200);
        if (!sustain)
            std::copy_if(first.begin(), first.end(), std::back_inserter(firsts), [](double f) { return f >= 0.0; });
    }
    if (clipsHeard == 0)
    {
        MESSAGE("no decoded recordings (tools/decode_recordings.sh): skipped");
        return;
    }
    if (firsts.empty())
        return;
    std::sort(firsts.begin(), firsts.end());
    MESSAGE("a fretted note's first reading: " << 1000.0 * firsts[firsts.size() / 2] << " ms after the list's start of it");
    CHECK(firsts[firsts.size() / 2] < 0.05);
}

TEST_CASE("the tuner's arc: the same either way, never backwards, the most room near the centre")
{
    CHECK(tunerArc(0.0f) == 0.0f);
    CHECK(tunerArc(50.0f) == doctest::Approx(1.0f));
    CHECK(tunerArc(80.0f) == doctest::Approx(1.0f)); // off the scale stays at its end
    for (int c = 1; c <= 50; ++c)
    {
        const float cents = static_cast<float>(c);
        CHECK(tunerArc(-cents) == doctest::Approx(-tunerArc(cents)));
        CHECK(tunerArc(cents) > tunerArc(cents - 1.0f));
    }
    CHECK(tunerArc(2.0f) > 2.0f * 2.0f / 50.0f); // over twice an even scale's
}

TEST_CASE("the tuner's display: still on a steady pitch, at once on a new note, unmoved by a stray reading")
{
    TunerDisplay d;
    CHECK(!d.hasNote());
    double t = 100.0;
    auto feed = [&](double f, int frames) {
        for (int i = 0; i < frames; ++i, t += 0.028)
        {
            d.reading(f, t);
            d.tick(t);
        }
    };
    feed(110.0 * std::exp2(7.0 / 1200.0), 1); // the first reading shows as it is, the needle too
    CHECK(d.note(440.0) == 45);
    CHECK(d.cents(440.0) == doctest::Approx(7.0));
    CHECK(d.needleCents(440.0) == doctest::Approx(7.0));

    // half a cent of noise from one reading to the next comes out as much less
    double low = 1e9, high = -1e9;
    for (int i = 0; i < 200; ++i)
    {
        feed(110.0 * std::exp2((7.0 + (i % 2 ? 0.25 : -0.25)) / 1200.0), 1);
        if (i < 100)
            continue;
        low = std::min(low, d.needleCents(440.0));
        high = std::max(high, d.needleCents(440.0));
    }
    CHECK(high - low < 0.25);

    // one stray reading changes nothing; two that agree are a new note
    feed(220.0, 1);
    CHECK(d.note(440.0) == 45);
    feed(110.0, 1);
    CHECK(d.note(440.0) == 45);
    feed(146.83, 2);
    CHECK(d.note(440.0) == 50);
    CHECK(std::fabs(d.needleCents(440.0)) < 0.1);

    // the note's name doesn't flicker halfway between two
    feed(146.83 * std::exp2(48.0 / 1200.0), 60);
    CHECK(d.note(440.0) == 50);
    feed(146.83 * std::exp2(52.0 / 1200.0), 60);
    CHECK(d.note(440.0) == 50);
    feed(146.83 * std::exp2(58.0 / 1200.0), 60);
    CHECK(d.note(440.0) == 51);

    // the reference pitch counts at once, and the last note goes after a second
    CHECK(d.cents(415.3) != doctest::Approx(d.cents(440.0)));
    CHECK(d.active(t + 0.5));
    CHECK(!d.active(t + 1.1));
}

TEST_CASE("engine: the tuner reads the dry input, and mutes the guitar while on")
{
    const double rate = 48000.0;
    const uint32_t buffer = 256;
    Engine engine { testing::testRegistry() };
    engine.prepare(rate, buffer);
    engine.setParameter(kParamLimiter, 0.0f);

    const std::vector<float> note = tone(196.0, rate, 48000, 6, 0.0);
    std::vector<float> outL(buffer), outR(buffer);
    auto run = [&](size_t& pos, int buffers) {
        for (int b = 0; b < buffers; ++b, pos += buffer)
        {
            const float* in[2] = { note.data() + pos % (note.size() - buffer), note.data() + pos % (note.size() - buffer) };
            float* out[2] = { outL.data(), outR.data() };
            engine.process(in, out, buffer);
        }
    };
    auto peak = [&] {
        float p = 0.0f;
        for (float v : outL)
            p = std::max(p, std::fabs(v));
        return p;
    };

    size_t pos = 0;
    run(pos, 40);
    engine.analyzeTuner();
    CHECK(engine.getParameter(kParamTunerFrequency) == 0.0f); // off
    CHECK(peak() > 0.1f);

    engine.setParameter(kParamTuner, 1.0f);
    {
        testing::AllocationGuard guard;
        run(pos, 80);
        CHECK(guard.count() == 0);
    }
    engine.analyzeTuner();
    CHECK(std::fabs(cents(engine.getParameter(kParamTunerFrequency), 196.0)) < 0.1);
    CHECK(engine.getParameter(kParamTunerClarity) > 0.9f);
    CHECK(peak() == 0.0f); // muted

    // muted in global bypass too
    engine.setParameter(kParamBypass, 1.0f);
    run(pos, 10);
    CHECK(peak() == 0.0f);
    engine.setParameter(kParamBypass, 0.0f);

    engine.setParameter(kParamTunerMute, 0.0f);
    run(pos, 10);
    CHECK(peak() > 0.1f);
}

TEST_CASE("engine: tuner analysis on another thread while audio runs")
{
    const double rate = 48000.0;
    Engine engine { testing::testRegistry() };
    engine.prepare(rate, 128);
    engine.setParameter(kParamTuner, 1.0f);
    const std::vector<float> note = tone(329.63, rate, 48000, 4, 0.0);

    std::atomic<bool> running { true };
    std::thread analyser([&] {
        while (running)
            engine.analyzeTuner();
    });
    std::vector<float> out(128);
    for (size_t pos = 0; pos + 128 <= note.size(); pos += 128)
    {
        const float* in[2] = { note.data() + pos, note.data() + pos };
        float* outs[2] = { out.data(), out.data() };
        engine.process(in, outs, 128);
    }
    running = false;
    analyser.join();
    engine.analyzeTuner();
    CHECK(std::fabs(cents(engine.getParameter(kParamTunerFrequency), 329.63)) < 0.1);
}
