// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The pitch tracking benchmark: a synthetic guitar (GuitarSignals.hpp) played through the trackers the synths and
// pitch pedals use, counting notes missed, wrong notes and notes nobody played, and how late notes start.

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"

#include "engine/blocks/OrganBlock.hpp"
#include "engine/blocks/SynthBlock.hpp"
#include "engine/dsp/NoteTracker.hpp"
#include "engine/dsp/PolyNoteFinder.hpp"
#include "engine/dsp/PickFilter.hpp"
#include "engine/blocks/NoteThreshold.hpp"
#include "engine/dsp/PitchTracker.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

using namespace lunarrig;

namespace {

// What a tracker plays at one sample: on, at hz, at a level (the synths' amplitude, before Attack and Release)
struct Played {
    bool on = false;
    double hz = 0.0;
    float level = 0.0f;
};

struct Input {
    const std::vector<float>* block; // what reaches the pedal
    const std::vector<float>* rig;   // the clean guitar
};

// A tracker under test: fills `out` (one per sample) and returns its latency in samples
using Tracker = std::function<size_t(const Input&, std::vector<Played>&)>;

// The tracking of the synths up to now: PitchTracker, then the Pick Filter
Tracker legacyTracker(float pickMs)
{
    return [pickMs](const Input& in, std::vector<Played>& out) {
        PitchTracker tracker;
        PickFilter pick;
        tracker.prepare(guitar::kRate);
        pick.prepare(guitar::kRate);
        pick.setMs(pickMs);
        double hz = 0.0;
        out.resize(in.block->size());
        for (size_t t = 0; t < out.size(); ++t)
        {
            const bool estimated = tracker.process((*in.block)[t]);
            if (pick.process(tracker.sounding(), estimated ? tracker.hz() : 0.0))
                hz = pick.hz();
            const bool on = tracker.sounding() && pick.open() && hz > 0.0;
            out[t] = { on, hz, on ? std::min(1.0f, tracker.envelope() * 4.0f) : 0.0f };
        }
        return size_t { 0 };
    };
}

// The note tracker, tracking the pedal's input or the rig's
Tracker noteTracker(float pickMs, double lookaheadMs, bool rig)
{
    return [=](const Input& in, std::vector<Played>& out) {
        NoteTracker tracker;
        tracker.prepare(guitar::kRate);
        tracker.setPickFilter(pickMs);
        tracker.setLookahead(lookaheadMs);
        const std::vector<float>& x = rig ? *in.rig : *in.block;
        out.resize(x.size());
        const bool debug = std::getenv("LUNAR_RIG_TRACKING_ENDS") != nullptr;
        for (size_t t = 0; t < out.size(); ++t)
        {
            const bool was = t > 0 && out[t - 1].on;
            const NoteTracker::Note& n = tracker.process(x[t]);
            if (debug && was && !n.on)
                std::printf("    end at %.3f s (level %.4f)\n", t / guitar::kRate, n.envelope);
            out[t] = { n.on, n.hz, n.on ? std::min(1.0f, n.envelope * 4.0f) : 0.0f };
        }
        return static_cast<size_t>(tracker.latency());
    };
}

struct Score {
    int notes = 0;
    int missed = 0;
    double medianDelayMs = 0.0, worstDelayMs = 0.0;
    int wrong = 0;   // audible stretches at a wrong pitch (over half a semitone off) while a note is played
    int phantom = 0; // audible stretches while nothing is played
    double dropoutMs = 0.0; // silent while a note plays, after it was found
    double wrongMs = 0.0, phantomMs = 0.0;
};

constexpr float kAudible = 0.01f; // -40 dB of the synths' full level

Score score(const guitar::Performance& p, const std::vector<Played>& out, size_t latency)
{
    Score s;
    const size_t length = p.signal.size();
    auto played = [&](size_t t) -> const Played& {
        static const Played none;
        return t + latency < out.size() ? out[t + latency] : none;
    };
    auto right = [&](size_t t) {
        const Played& x = played(t);
        return x.on && x.level > 0.0f && std::fabs(12.0 * std::log2(x.hz / guitar::midiHz(p.midi[t]))) < 0.5;
    };

    // notes: found once played right for 5 ms in a row
    const auto run = static_cast<size_t>(0.005 * guitar::kRate);
    std::vector<double> delays;
    for (const guitar::Note& note : p.notes)
    {
        const auto from = static_cast<size_t>(note.start * guitar::kRate);
        const auto to = std::min(length, static_cast<size_t>((note.start + guitar::truthLength(note)) * guitar::kRate));
        ++s.notes;
        size_t streak = 0;
        bool found = false;
        for (size_t t = from; t < to; ++t)
        {
            if (p.truth[t] != guitar::Truth::Note)
                break;
            streak = right(t) ? streak + 1 : 0;
            if (streak >= run)
            {
                delays.push_back(1000.0 * static_cast<double>(t + 1 - run - from) / guitar::kRate);
                found = true;
                size_t gap = 0;
                for (size_t u = t; u < to && p.truth[u] == guitar::Truth::Note; ++u)
                {
                    if (!played(u).on)
                    {
                        s.dropoutMs += 1000.0 / guitar::kRate;
                        if (gap++ == 0 && std::getenv("LUNAR_RIG_TRACKING_DEBUG"))
                            std::printf("    dropout in %.1f at %.3f s (level %.4f)\n", note.midi, u / guitar::kRate,
                                        played(u).level);
                    }
                    else
                    {
                        gap = 0;
                    }
                }
                break;
            }
        }
        if (!found)
        {
            ++s.missed;
            if (std::getenv("LUNAR_RIG_TRACKING_DEBUG"))
                std::printf("    missed %.1f at %.3f s\n", note.midi, note.start);
        }
    }
    if (!delays.empty())
    {
        std::sort(delays.begin(), delays.end());
        s.medianDelayMs = delays[delays.size() / 2];
        s.worstDelayMs = delays.back();
    }

    // wrong and phantom stretches: at least 3 ms long, gaps under 5 ms joined
    const bool debug = std::getenv("LUNAR_RIG_TRACKING_DEBUG") != nullptr;
    auto midiOf = [](double hz) { return hz > 0.0 ? 69.0 + 12.0 * std::log2(hz / 440.0) : 0.0; };
    auto report = [&](size_t begin, size_t end, int& count) {
        ++count;
        if (debug)
            std::printf("    at %7.3f s for %5.1f ms: played %5.1f, truth %5.1f (%s)\n", begin / guitar::kRate,
                        1000.0 * static_cast<double>(end - begin) / guitar::kRate, midiOf(played(begin).hz),
                        p.truth[begin] == guitar::Truth::Note ? p.midi[begin] : 0.0,
                        p.truth[begin] == guitar::Truth::Note ? "note" : "silent");
    };
    auto stretches = [&](auto bad, int& count, double& ms) {
        const auto minimum = static_cast<size_t>(0.003 * guitar::kRate);
        const auto join = static_cast<size_t>(0.005 * guitar::kRate);
        size_t begin = 0, end = 0, total = 0;
        bool open = false;
        for (size_t t = 0; t <= length; ++t)
        {
            const bool b = t < length && bad(t);
            if (b)
            {
                if (!open || t > end + join)
                {
                    if (open && end - begin >= minimum)
                        report(begin, end, count);
                    begin = t;
                    open = true;
                }
                end = t + 1;
                ++total;
            }
        }
        if (open && end - begin >= minimum)
            report(begin, end, count);
        ms = 1000.0 * static_cast<double>(total) / guitar::kRate;
    };
    stretches(
        [&](size_t t) {
            return p.truth[t] == guitar::Truth::Note && played(t).on && played(t).level > kAudible && !right(t);
        },
        s.wrong, s.wrongMs);
    stretches([&](size_t t) { return p.truth[t] == guitar::Truth::Silent && played(t).on && played(t).level > kAudible; },
              s.phantom, s.phantomMs);
    return s;
}

struct Scene {
    const char* name;
    guitar::Performance performance;
    std::vector<float> amped; // through a high-gain amp
};

const std::vector<Scene>& scenes()
{
    static const std::vector<Scene> all = [] {
        std::vector<Scene> s;
        auto add = [&](const char* name, std::vector<guitar::Note> notes, double seconds) {
            guitar::Performance p = guitar::perform(notes, seconds);
            std::vector<float> amped = guitar::throughAmp(p.signal);
            s.push_back({ name, std::move(p), std::move(amped) });
        };
        add("single notes", guitar::singleNotes(), 12.5);
        add("fast run", guitar::fastRun(), 3.5);
        add("legato, repeats", guitar::legatoAndRepeats(), 5.0);
        add("ringing arpeggio", guitar::ringingArpeggio(), 4.5);
        add("palm mutes", guitar::palmMutes(), 6.5);
        add("bends, vibrato", guitar::bendsAndVibrato(), 6.5);
        add("long decay", guitar::longDecay(), 12.5);
        return s;
    }();
    return all;
}

// A 5-string bass, down to its low B (31 Hz), and a 7-string's drop A (55 Hz) on the way (owner, 2026-10-29)
const std::vector<Scene>& bassScenes()
{
    static const std::vector<Scene> all = [] {
        std::vector<Scene> s;
        auto add = [&](const char* name, std::vector<guitar::Note> notes, double seconds) {
            guitar::Performance p = guitar::perform(notes, seconds);
            std::vector<float> amped = guitar::throughAmp(p.signal);
            s.push_back({ name, std::move(p), std::move(amped) });
        };
        add("bass notes", guitar::bassNotes(), 15.0);
        add("bass line", guitar::bassLine(), 9.0);
        return s;
    }();
    return all;
}

// Runs every scene clean and through the amp (tracking the amp's output, or the clean rig input when `rig`)
std::vector<Score> bench(const char* name, const Tracker& tracker, bool amped, bool rig, bool print = true,
                         const std::vector<Scene>& list = scenes())
{
    std::vector<Score> scores;
    auto printf = [print](const char* format, auto... args) {
        if (print)
            std::printf(format, args...);
    };
    printf("\n%s%s\n", name, amped ? (rig ? " (after an amp, tracking the rig input)" : " (after an amp)") : "");
    printf("  %-18s %5s %6s %9s %9s %6s %8s %7s %9s %8s\n", "scene", "notes", "missed", "delay ms", "worst ms",
                "wrong", "wrong ms", "phantom", "phant. ms", "drop ms");
    Score total;
    for (const Scene& scene : list)
    {
        const std::vector<float>& block = amped ? scene.amped : scene.performance.signal;
        std::vector<Played> out;
        const size_t latency = tracker({ &block, &scene.performance.signal }, out);
        (void)rig;
        const Score s = score(scene.performance, out, latency);
        printf("  %-18s %5d %6d %9.1f %9.1f %6d %8.0f %7d %9.0f %8.0f\n", scene.name, s.notes, s.missed,
                    s.medianDelayMs, s.worstDelayMs, s.wrong, s.wrongMs, s.phantom, s.phantomMs, s.dropoutMs);
        scores.push_back(s);
        total.notes += s.notes;
        total.missed += s.missed;
        total.wrong += s.wrong;
        total.phantom += s.phantom;
        total.wrongMs += s.wrongMs;
        total.phantomMs += s.phantomMs;
        total.dropoutMs += s.dropoutMs;
    }
    printf("  %-18s %5d %6d %9s %9s %6d %8.0f %7d %9.0f %8.0f\n", "total", total.notes, total.missed, "", "",
                total.wrong, total.wrongMs, total.phantom, total.phantomMs, total.dropoutMs);
    scores.push_back(total);
    return scores;
}

} // namespace

TEST_CASE("tracking benchmark" * doctest::skip(std::getenv("LUNAR_RIG_TRACKING_BENCH") == nullptr))
{
    bench("legacy, pick filter off", legacyTracker(0.0f), false, false);
    bench("legacy, pick filter 15 ms", legacyTracker(15.0f), false, false);
    bench("legacy, pick filter 15 ms", legacyTracker(15.0f), true, false);
    bench("note tracker", noteTracker(0.0f, 0.0, false), false, false);
    bench("note tracker, pick filter 15 ms", noteTracker(15.0f, 0.0, false), false, false);
    bench("note tracker", noteTracker(0.0f, 0.0, false), true, false);
    bench("note tracker", noteTracker(0.0f, 0.0, true), true, true);
    bench("note tracker, lookahead 15 ms", noteTracker(0.0f, 15.0, false), false, false);
    bench("note tracker, lookahead 15 ms, pick filter 15 ms", noteTracker(15.0f, 15.0, false), false, false);
    bench("note tracker, bass", noteTracker(0.0f, 0.0, false), false, false, true, bassScenes());
    bench("note tracker, bass", noteTracker(0.0f, 0.0, false), true, false, true, bassScenes());
    bench("note tracker, bass, lookahead 15 ms", noteTracker(0.0f, 15.0, false), false, false, true, bassScenes());
}

TEST_CASE("tracking debug" * doctest::skip(std::getenv("LUNAR_RIG_TRACKING_DEBUG") == nullptr))
{
    bench("note tracker", noteTracker(0.0f, 0.0, false), false, false);
    bench("note tracker", noteTracker(0.0f, 0.0, false), true, false);
}

TEST_CASE("the note tracker plays the benchmark's notes with few wrong or phantom notes")
{
    // the scores before the note tracker (the pitch tracker and the Pick Filter, off): 165 wrong-pitch stretches,
    // 56 phantom ones (6.7 s), 1 missed note. Since the chirp rules (doubtful pitches need a third estimate,
    // 2026-10-24): 25 wrong, 4 missed (one more in the ringing arpeggio, where the strings left ringing blur it).
    // Since the pitch tracker's rework on the owner's 7-string and bass recordings (2026-11-09; PitchTracker.hpp): 10
    // missed and 37 wrong (3.0 s), 9 of the missed and 2.5 s of the wrong in the ringing arpeggio: with strings left
    // ringing the pitch is now the lowest note there (as for a chord), so a note picked above it isn't found. Without
    // that scene 1 missed and 27 wrong (0.5 s), and single notes are found in 12 ms with none wrong (was 2). On the
    // recordings, which count: 4.4% of the notes' time missing, was 25%.
    // 2026-11-17 (a click in a repeated low note waits a period more before it's a mute): one phantom, 7 ms, a
    // muted repeated note ending that much later.
    // 2026-12-23 (the note network, trained on the owner's recordings; NoteHearing.hpp): 3 missed (was 10), 53 wrong
    // (was 37; 2.9 s, was 3.0) and 19 phantoms, 0.4 s (was 1): in 14 of the 24 single notes the finger that stops the
    // string, a click here, starts the note once more for the 10 to 45 ms it takes to die. The recordings, which
    // count, show no such thing: on clips the network never heard 2.3 s less of wrong notes and 8.6 s less missing.
    // Asking for a surer pick after a click took the blips out here but cost 1 s of missing notes there, so it
    // stayed out (docs/Architecture.md 4.11, "The note network").
    // 2026-12-24 (the network leads; "The network leads" there): 5 missed (was 3) and 42 wrong but for the arpeggio's
    // (was 35), 2.9 s as before, 20 phantoms; on clips the network never heard 43% less missing and 26% less of wrong
    // notes. These bounds catch it getting worse.
    const std::vector<Score> clean = bench("note tracker", noteTracker(0.0f, 0.0, false), false, false, false);
    const Score& total = clean.back();
    CHECK(total.missed <= 5);
    CHECK(total.missed - clean[3].missed <= 2); // (all but the ringing arpeggio's)
    CHECK(total.wrong <= 56);
    CHECK(total.wrong - clean[3].wrong <= 42);
    CHECK(clean[0].wrong == 0); // single notes
    CHECK(total.phantom <= 21);
    CHECK(total.phantomMs <= 430.0);
    CHECK(clean[0].medianDelayMs <= 14.0); // single notes

    // after an amp, tracking the rig's input is as good as tracking the clean guitar
    const std::vector<Score> rig = bench("note tracker", noteTracker(0.0f, 0.0, true), true, true, false);
    CHECK(rig.back().wrong == total.wrong);

    // with lookahead, notes start (nearly) on time
    const std::vector<Score> ahead = bench("note tracker, lookahead 15 ms", noteTracker(0.0f, 15.0, false), false, false, false);
    CHECK(ahead[0].medianDelayMs <= 4.0);
    CHECK(ahead.back().wrong <= total.wrong);
    CHECK(ahead.back().missed <= 4);
}

TEST_CASE("a note says how long before its start it was picked, in Mono and in Poly")
{
    // (the synths count their attack from there)
    std::vector<guitar::Note> notes;
    for (int k = 0; k < 12; ++k)
        notes.push_back({ .midi = 40.0 + 3.0 * k, .start = 0.3 + 0.5 * k, .length = 0.35, .string = std::min(5, k / 2) });
    const guitar::Performance p = guitar::perform(notes, 6.5, { 0.0f, 0.0f });
    for (const bool poly : { false, true })
        for (const double lookahead : { 0.0, 15.0 })
        {
            CAPTURE(poly);
            CAPTURE(lookahead);
            NoteTracker tracker;
            tracker.prepare(guitar::kRate);
            tracker.setLookahead(lookahead);
            PolyNoteFinder finder;
            finder.prepare(guitar::kRate);
            finder.setLookahead(lookahead);
            std::vector<double> off;
            std::array<bool, 12> known {};
            for (size_t t = 0; t < p.signal.size(); ++t)
            {
                double late = -1.0, latency = 0.0;
                if (poly)
                {
                    latency = finder.latency();
                    if (finder.process(p.signal[t]))
                    {
                        const PolyNoteFinder::Frame& f = finder.playFrame();
                        for (size_t b = 0; b < f.start.size(); ++b)
                            if (f.start[b] && f.sounding[b])
                                late = std::max(late, static_cast<double>(f.late[b]));
                    }
                }
                else
                {
                    latency = tracker.latency();
                    const NoteTracker::Note& note = tracker.process(p.signal[t]);
                    if (note.on)
                        late = note.late;
                }
                const double at = (static_cast<double>(t) - latency) / guitar::kRate;
                const int k = static_cast<int>(std::floor((at - 0.295) / 0.5));
                if (late < 0.0 || k < 0 || k >= 12 || known[static_cast<size_t>(k)])
                    continue;
                known[static_cast<size_t>(k)] = true;
                off.push_back(std::fabs(late - 1000.0 * (at - notes[static_cast<size_t>(k)].start)));
            }
            std::sort(off.begin(), off.end());
            REQUIRE(off.size() >= 11);
            CHECK(off[off.size() / 2] < 4.0);
            CHECK(off[off.size() * 4 / 5] < 8.0);
        }
}

TEST_CASE("the note tracker says each note of a fast run was picked, once")
{
    // What plays once a note (the Sampler, the Fart, the Strum Machine) goes by Note::onset, which only the old pick
    // detectors gave until 2026-12-23: in fast runs composed from the owner's notes a third of them had one. With the
    // network's picks nearly nine in ten (docs/Architecture.md 4.11, "The note network").
    std::vector<guitar::Note> notes;
    const int run[] = { 57, 59, 60, 62, 64, 65, 67, 69, 67, 65, 64, 62, 60, 59, 57, 55 };
    const int strings[] = { 2, 2, 2, 3, 3, 3, 4, 4, 4, 3, 3, 3, 2, 2, 2, 2 };
    for (int k = 0; k < 16; ++k)
    {
        guitar::Note note;
        note.midi = run[k];
        note.start = 0.2 + 0.107 * k; // 16ths at 140 bpm
        note.length = 0.1;
        note.string = strings[k];
        notes.push_back(note);
    }
    const guitar::Performance p = guitar::perform(notes, 2.4, { 0.0f, 0.0f });
    for (const double lookahead : { 0.0, 15.0 })
    {
        CAPTURE(lookahead);
        NoteTracker tracker;
        tracker.prepare(guitar::kRate);
        tracker.setLookahead(lookahead);
        std::array<int, 16> picks {};
        int others = 0;
        testing::AllocationGuard guard;
        for (size_t t = 0; t < p.signal.size(); ++t)
        {
            const NoteTracker::Note& note = tracker.process(p.signal[t]);
            if (!note.on || !note.onset)
                continue;
            const double at = (static_cast<double>(t) - tracker.latency()) / guitar::kRate;
            const int k = static_cast<int>(std::floor((at - 0.195) / 0.107));
            if (k >= 0 && k < 16)
                ++picks[static_cast<size_t>(k)];
            else
                ++others;
        }
        CHECK(guard.count() == 0);
        int once = 0, extra = others;
        for (const int n : picks)
        {
            once += n > 0 ? 1 : 0;
            extra += std::max(0, n - 1);
        }
        CHECK(once >= 14);
        CHECK(extra <= 3);
    }
}

TEST_CASE("a finger stopping the string isn't taken for a pick, in Mono or in Poly")
{
    // (2026-12-24: Poly took half of them for one, so a sampler or a piano played every note twice; the network is never as
    // sure of one as of a pick)
    int stops[2] = {}, picks[2] = {}, notes = 0;
    for (const float velocity : { 0.5f, 1.0f })
        for (int midi = 40; midi < 76; midi += 3)
        {
            std::vector<guitar::Note> played;
            for (const double start : { 0.1, 0.7 })
            {
                guitar::Note note;
                note.midi = midi;
                note.start = start;
                note.length = 0.3;
                note.velocity = velocity;
                note.string = std::min(5, (midi - 40) / 5);
                played.push_back(note);
            }
            notes += 2;
            const guitar::Performance p = guitar::perform(played, 1.2, { 0.0f, 0.0f });
            NoteTracker mono;
            mono.prepare(guitar::kRate);
            PolyNoteFinder poly;
            poly.prepare(guitar::kRate);
            poly.setVoices(6);
            const auto count = [&](int which, size_t t) {
                const double at = std::fmod(static_cast<double>(t) / guitar::kRate - 0.1, 0.6);
                picks[which] += at < 0.1 ? 1 : 0;
                stops[which] += at > 0.295 ? 1 : 0;
            };
            for (size_t t = 0; t < p.signal.size(); ++t)
            {
                if (mono.process(p.signal[t]).onset)
                    count(0, t);
                if (poly.process(p.signal[t]))
                {
                    const PolyNoteFinder::Frame& frame = poly.playFrame();
                    for (size_t b = 0; b < frame.start.size(); ++b)
                        if (frame.sounding[b] && frame.start[b])
                        {
                            count(1, t);
                            break;
                        }
                }
            }
        }
    CAPTURE(notes);
    for (const int which : { 0, 1 })
    {
        CAPTURE(which);
        CHECK(picks[which] >= notes);
        CHECK(picks[which] <= notes + 2);
        CHECK(stops[which] <= 3);
    }
}

TEST_CASE("the one note to follow in Poly: a chord's root, a melody's note, and the lowest string left ringing, as in Mono")
{
    const auto follow = [](const std::vector<guitar::Note>& notes, double lookahead, double from, double to, int midi) {
        const guitar::Performance p = guitar::perform(notes, 2.0, { 0.0f, 0.0f });
        PolyNoteFinder poly;
        poly.prepare(guitar::kRate);
        poly.setVoices(6);
        poly.setLookahead(lookahead);
        int right = 0, all = 0;
        for (size_t t = 0; t < p.signal.size(); ++t)
        {
            if (!poly.process(p.signal[t]))
                continue;
            const PolyNoteFinder::Frame& frame = poly.playFrame();
            const bool sounds = std::find(frame.sounding.begin(), frame.sounding.end(), true) != frame.sounding.end();
            CHECK(sounds == (frame.lead >= 0));
            if (frame.lead >= 0)
                CHECK(frame.sounding[static_cast<size_t>(frame.lead)]);
            const double at = (static_cast<double>(t) - poly.latency()) / guitar::kRate;
            if (at < from || at > to)
                continue;
            ++all;
            right += frame.lead + PolyNoteFinder::kFirstNote == midi ? 1 : 0;
        }
        return static_cast<double>(right) / all;
    };
    const auto note = [](int midi, double start, double length, int string) {
        guitar::Note n;
        n.midi = midi;
        n.start = start;
        n.length = length;
        n.string = string;
        return n;
    };
    for (const double lookahead : { 0.0, 20.0 })
    {
        CAPTURE(lookahead);
        const std::vector<guitar::Note> melody { note(50, 0.1, 0.5, 2), note(57, 0.6, 0.5, 3), note(62, 1.1, 0.6, 4) };
        CHECK(follow(melody, lookahead, 0.2, 0.55, 50) > 0.9);
        CHECK(follow(melody, lookahead, 0.7, 1.05, 57) > 0.9);
        CHECK(follow(melody, lookahead, 1.2, 1.6, 62) > 0.9);
        // the first string left ringing on under the others
        const std::vector<guitar::Note> pedal { note(50, 0.1, 1.6, 2), note(57, 0.6, 1.1, 3), note(62, 1.1, 0.6, 4) };
        CHECK(follow(pedal, lookahead, 1.3, 1.6, 50) > 0.9);
        // an A minor chord strummed
        const std::vector<guitar::Note> chord { note(45, 0.1, 1.5, 1), note(52, 0.112, 1.5, 2), note(57, 0.124, 1.5, 3), note(60, 0.136, 1.5, 4) };
        CHECK(follow(chord, lookahead, 0.25, 1.4, 45) > 0.9);
    }
}

TEST_CASE("the note tracker plays a 5-string bass down to its low B")
{
    // (owner, 2026-10-29: a 7-string's drop A, 55 Hz, wasn't tracked at all: the tracker stopped at 60 Hz. Before
    // the range went down to 28 Hz, 37 of these 53 notes were missed. With the note network, 2026-12-23: 28 wrong and
    // 25 phantom, were 13 and 5, as for the guitar above; on the recordings' bass clips fewer of both.)
    const std::vector<Score> clean = bench("note tracker, bass", noteTracker(0.0f, 0.0, false), false, false, false,
                                           bassScenes());
    CHECK(clean.back().missed == 0);
    CHECK(clean.back().wrong <= 31);
    CHECK(clean.back().phantom <= 27);
    CHECK(clean[0].medianDelayMs <= 50.0); // a low note needs about two of its periods (B0's are 32 ms)
    const std::vector<Score> amped = bench("note tracker, bass", noteTracker(0.0f, 0.0, false), true, false, false,
                                           bassScenes());
    CHECK(amped.back().missed == 0);
}

TEST_CASE("the note tracker doesn't chirp when the pick stops the string")
{
    // As the pick meets the string to play the next note, the string stops and the tracker can find one of its
    // harmonics for a few ms (here its 4th, two octaves up), with the level falling fast; it used to play that.
    const double rate = guitar::kRate;
    const auto tone = [](double hz, double t, double level) {
        return static_cast<float>(level * (std::sin(2 * M_PI * hz * t) + 0.7 * std::sin(2 * M_PI * 2 * hz * t + 1.0)
                                           + 0.4 * std::sin(2 * M_PI * 3 * hz * t + 2.0)));
    };
    std::vector<float> x;
    for (int i = 0; i < static_cast<int>(0.25 * rate); ++i)
        x.push_back(tone(392.0, i / rate, 0.02));
    for (int i = 0; i < static_cast<int>(0.014 * rate); ++i)
    {
        const double t = i / rate;
        x.push_back(static_cast<float>(0.02 * std::exp(-t / 0.006) * std::sin(2 * M_PI * 1568.0 * t)));
    }
    for (int i = 0; i < static_cast<int>(0.2 * rate); ++i)
    {
        const double t = i / rate;
        x.push_back(tone(445.0, t, 0.03 * (1.0 - std::exp(-t / 0.0005))));
    }
    NoteTracker tracker;
    tracker.prepare(rate);
    double highest = 0.0, last = 0.0;
    for (const float v : x)
    {
        const NoteTracker::Note& note = tracker.process(v);
        if (note.on)
        {
            highest = std::max(highest, note.hz);
            last = note.hz;
        }
    }
    CHECK(highest < 460.0);
    CHECK(last == doctest::Approx(445.0).epsilon(0.01));
}

TEST_CASE("the note tracker doesn't play a pick scrape before the note")
{
    // A pick touching the string before it plucks it rings the string for a few tens of ms, a clear pitch, often a
    // harmonic, at about a tenth of the note's level (the owner's recordings, 2026-11-17: gtr-frets-bridge had 43
    // such blips). Here an A2 is picked and muted, then a G4 scrape at 8% of its level comes 30 ms before the A2 is
    // picked again (the pick's scratch heard as a click): only A2 may sound.
    const double rate = guitar::kRate;
    const auto pluck = [](double hz, double t, double level) {
        const double attack = 1.0 - std::exp(-t / 0.0005);
        return static_cast<float>(level * attack * std::exp(-t / 1.5)
                                  * (std::sin(2 * M_PI * hz * t) + 0.7 * std::sin(2 * M_PI * 2 * hz * t + 1.0)
                                     + 0.4 * std::sin(2 * M_PI * 3 * hz * t + 2.0)));
    };
    std::vector<float> x;
    for (int i = 0; i < static_cast<int>(0.4 * rate); ++i)
        x.push_back(pluck(110.0, i / rate, 0.1));
    x.resize(x.size() + static_cast<size_t>(0.4 * rate), 0.0f);
    for (int i = 0; i < static_cast<int>(0.03 * rate); ++i)
    {
        const double t = i / rate;
        // (the pick's scratch: a 2 ms click, which the tracker hears as a pick)
        x.push_back(static_cast<float>(0.008 * (1.0 - std::exp(-t / 0.0005)) * std::exp(-t / 0.02)
                                           * std::sin(2 * M_PI * 392.0 * t)
                                       + 0.02 * std::exp(-t / 0.0005) * std::sin(2 * M_PI * 5000.0 * t)));
    }
    for (int i = 0; i < static_cast<int>(0.4 * rate); ++i)
        x.push_back(pluck(110.0, i / rate, 0.1));
    NoteTracker tracker;
    tracker.prepare(rate);
    double highest = 0.0;
    bool second = false;
    const size_t secondPick = static_cast<size_t>(0.83 * rate);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const NoteTracker::Note& note = tracker.process(x[i]);
        if (note.on)
            highest = std::max(highest, note.hz);
        if (note.on && i > secondPick && std::fabs(12.0 * std::log2(note.hz / 110.0)) < 0.5)
            second = true;
    }
    CHECK(highest < 120.0);
    CHECK(second);
}

namespace {

// Sets a pitch-following block to pass only its dry signal
void dryOnly(const BlockDescriptor& type, Block& block)
{
    for (int p = 0; p < type.numParams; ++p)
    {
        const std::string name = type.params[static_cast<size_t>(p)].name;
        if (name == "Mix" || name == "Level" || name == "Level 1" || name == "Level 2" || name == "Sub 1"
            || name == "Sub 2" || name == "Up")
            block.setParam(p, 0.0f);
        if (name == "Dry")
            block.setParam(p, 100.0f);
        // (the Auto Wah's dry side is turned in phase to go with its filter: its Threshold, over every note, bypasses it)
        if (isNoteThreshold(type.params[static_cast<size_t>(p)]))
            block.setParam(p, kThresholdSpec.max);
    }
}

} // namespace

TEST_CASE("pitch-following blocks: lookahead delays the dry signal by the latency they report")
{
    int count = 0;
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        if (!type->lookahead)
            continue;
        ++count;
        CAPTURE(std::string(type->typeId));
        for (const bool poly : { false, true })
        {
            if (poly && !type->poly)
                continue;
            CAPTURE(poly);
            auto block = testing::createWithDefaults(*type, guitar::kRate);
            CHECK(block->latency() == 0);
            REQUIRE(block->configure({ { "lookahead", 15.0 }, { "poly", poly } }));
            // 720 samples (Poly works in whole hops of 5.3 ms)
            CHECK(std::abs(static_cast<int>(block->latency()) - 720) <= 128);
            for (int p = 0; p < type->numParams; ++p)
                block->setParam(p, type->params[static_cast<size_t>(p)].def);
            dryOnly(*type, *block);
            if (std::string(type->typeId) == "organ") // no Mix: its drawbars, and Dry
                for (int p = kOrganParamSub; p <= kOrganParamTwoOct; ++p)
                    block->setParam(p, 0.0f);

            const guitar::Performance p = guitar::perform(guitar::singleNotes(), 1.0);
            std::vector<std::vector<float>> x = { p.signal, p.signal };
            int allocations = 0;
            testing::runBlock(*block, x, 128, &allocations);
            CHECK(allocations == 0);
            const size_t latency = block->latency();
            double error = 0.0;
            for (size_t t = 24000; t < x[0].size(); ++t)
                error = std::max(error, static_cast<double>(std::fabs(x[0][t] - p.signal[t - latency])));
            CHECK(error < 1e-3);

            REQUIRE(block->configure({ { "lookahead", 0.0 }, { "poly", poly } }));
            CHECK(block->latency() == 0);
        }
    }
    CHECK(count == 35); // (with the Auto Wah and Talk Box, for their Threshold, 2026-12-30; with the Auto Whammy, 2026-12-27; with the Banjo, Harmonica and Organ, 2026-12-24, and Feedback and the Bass, 2026-12-25)
}

TEST_CASE("with lookahead, a synth's notes start with the pick")
{
    // where the synth first plays (relative to the pick, in the block's own timeline), with and without lookahead
    auto start = [](double lookaheadMs) {
        auto block = testing::createWithDefaults(kSynthBlockDescriptor, guitar::kRate);
        REQUIRE(block->configure({ { "lookahead", lookaheadMs } }));
        for (int p = 0; p < kSynthBlockDescriptor.numParams; ++p)
            block->setParam(p, kSynthBlockDescriptor.params[static_cast<size_t>(p)].def);
        block->setParam(kSynthParamAttack, 1.0f);
        guitar::Note note;
        note.midi = 57;
        note.start = 0.1;
        note.length = 0.5;
        const guitar::Performance p = guitar::perform({ note }, 0.8, { 0.0f, 0.0f });
        std::vector<std::vector<float>> x = { p.signal };
        testing::runBlock(*block, x);
        float peak = 0.0f;
        for (const float v : x[0])
            peak = std::max(peak, std::fabs(v));
        size_t t = 0;
        while (t < x[0].size() && std::fabs(x[0][t]) < 0.1f * peak)
            ++t;
        return 1000.0 * ((static_cast<double>(t) - block->latency()) / guitar::kRate - note.start);
    };
    const double late = start(0.0), onTime = start(20.0);
    CAPTURE(late);
    CAPTURE(onTime);
    CHECK(late > 6.0);
    CHECK(onTime < 3.0);
    CHECK(onTime > -1.0);
}

