// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Bass: every type plays your note an octave down, about as loudly, and each control does what its help says.

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"

#include "engine/BlockRegistry.hpp"
#include "engine/TempoSync.hpp"
#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/InstrumentFiles.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
constexpr const char* kNames[] = { "Studio", "Rock",   "Metal", "Vintage", "Slap",   "Muted", "Fretless", "Upright",
                                   "Bowed",  "Acoustic", "808", "Sub",     "Analog", "Acid",  "FM",       "Reese",
                                   "Wobble", "Growl",  "House", "Pluck",   "Donk",   "Future", "8-Bit" };
constexpr int kCount = 23;

using Signal = std::vector<std::vector<float>>;
using Settings = std::vector<std::pair<int, float>>;

int typeNamed(const std::string& name)
{
    for (int k = 0; k < kCount; ++k)
        if (name == kNames[k])
            return k;
    FAIL("no such type");
    return 0;
}

size_t ms(double milliseconds) { return static_cast<size_t>(milliseconds / 1000.0 * kRate); }
double midiHz(double midi) { return 440.0 * std::exp2((midi - 69.0) / 12.0); }
double toDb(double gain) { return 20.0 * std::log10(std::max(1e-12, gain)); }

guitar::Note pick(double midi, double start, double length, float velocity = 1.0f)
{
    guitar::Note note;
    note.midi = midi;
    note.start = start;
    note.length = length;
    note.string = midi < 45 ? 0 : (midi < 55 ? 1 : (midi < 64 ? 3 : 5));
    note.velocity = velocity;
    return note;
}

Signal guitarOf(const std::vector<guitar::Note>& notes, double total, float level = 0.2f)
{
    // (stereo; as loud as a guitar straight into an interface)
    std::vector<float> x = guitar::perform(notes, total, { 0.0f, 0.0f }).signal;
    for (float& v : x)
        v *= level;
    return { x, x };
}

Signal play(const std::string& type, Signal x, const Settings& settings = {}, bool poly = false,
            const std::function<void(Block&, size_t)>& during = {})
{
    auto block = kBassBlockDescriptor.create();
    REQUIRE(block->configure({ { "poly", poly } }));
    for (int p = 0; p < kBassParamCount; ++p)
        block->setParam(p, kBassBlockDescriptor.params[static_cast<size_t>(p)].def);
    block->setParam(kBassParamType, static_cast<float>(typeNamed(type)));
    for (const auto& [param, value] : settings)
        block->setParam(param, value);
    block->prepare(kRate, 128);
    block->reset();
    int allocations = 0;
    const Signal rig = x;
    for (size_t t = 0; t < x[0].size(); t += 128)
    {
        const auto n = static_cast<uint32_t>(std::min<size_t>(128, x[0].size() - t));
        if (during)
            during(*block, t);
        float* io[2] = { x[0].data() + t, x[1].data() + t };
        const float* in[2] = { rig[0].data() + t, rig[1].data() + t };
        testing::AllocationGuard guard;
        block->setRigInput(in, 2);
        block->process(io, 2, n);
        allocations += guard.count();
    }
    CHECK(allocations == 0);
    for (const auto& ch : x)
        for (const float v : ch)
            if (!std::isfinite(v) || std::fabs(v) > 1.5f)
            {
                CHECK(std::isfinite(v));
                CHECK(std::fabs(v) <= 1.5f);
                return x;
            }
    return x;
}

double toneAt(const std::vector<float>& x, double hz, size_t from, size_t to)
{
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

// How much of [from, to) is at `hz`'s first six harmonics, against halfway between them: well over 1 plays that note, or its octave
double inTune(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    double on = 0.0, off = 0.0;
    for (int h = 1; h <= 6; ++h)
    {
        on += toneAt(x, hz * h, from, to);
        off += toneAt(x, hz * (h - 0.5), from, to);
    }
    return on / std::max(1e-9, off);
}

double highShare(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    Biquad filter[2];
    for (auto& f : filter)
        f.setHighPass(kRate, hz);
    std::vector<float> high(x);
    for (float& v : high)
        v = filter[1].process(filter[0].process(v));
    return testing::rms(high, from, to) / std::max(1e-12, testing::rms(x, from, to));
}

} // namespace

TEST_CASE("bass: every type plays your note exactly an octave down, about as loudly as the others")
{
    const ParamSpec& type = kBassBlockDescriptor.params[kBassParamType];
    REQUIRE(static_cast<int>(type.max) + 1 == kCount); // (never to change: saved projects hold its position in the list)
    CHECK(std::string(kBassBlockDescriptor.params[kBassParamOctave].choices[1]) == "-1");
    CHECK(kBassBlockDescriptor.params[kBassParamOctave].def == 1.0f);
    std::vector<double> levels;
    for (int which = 0; which < kCount; ++which)
    {
        const std::string name = kNames[which];
        CAPTURE(name);
        CHECK(std::string(type.choices[which]) == name);
        double level = 0.0;
        for (const double midi : { 40.0, 50.0, 62.0 })
        {
            CAPTURE(midi);
            const Signal x = play(name, guitarOf({ pick(midi, 0.05, 1.2) }, 1.7), { { kBassParamMotion, 0.0f } });
            const double hz = midiHz(midi - 12.0);
            CHECK(inTune(x[0], hz, ms(120), ms(520)) > 4.0);
            // its own octave, not the guitar's: the odd harmonics are there (the lowest alone where there's little else)
            CHECK(toneAt(x[0], hz, ms(120), ms(520)) + toneAt(x[0], 3.0 * hz, ms(120), ms(520))
                  > 0.12 * (toneAt(x[0], 2.0 * hz, ms(120), ms(520)) + toneAt(x[0], 4.0 * hz, ms(120), ms(520))));
            // ... and gone when you stop
            CHECK(testing::rms(x[0], ms(1550), ms(1700)) < 0.06 * testing::rms(x[0], ms(80), ms(300)));
            level += testing::rms(x[0], ms(80), ms(500)) / 3.0;
        }
        levels.push_back(toDb(level));
    }
    CHECK(*std::max_element(levels.begin(), levels.end()) - *std::min_element(levels.begin(), levels.end()) < 12.0);
}

TEST_CASE("bass: Octave goes two down to one up")
{
    for (const char* name : { "Studio", "Bowed", "Analog", "808" })
        for (int octave = 0; octave < 4; ++octave)
        {
            CAPTURE(std::string(name));
            CAPTURE(octave);
            const Signal x = play(name, guitarOf({ pick(52.0, 0.05, 1.2) }, 1.0), { { kBassParamOctave, static_cast<float>(octave) } });
            const double hz = midiHz(52.0 + 12.0 * (octave - 2));
            CHECK(inTune(x[0], hz, ms(150), ms(650)) > 3.0);
            if (octave > 0)
                CHECK(toneAt(x[0], hz / 2.0, ms(150), ms(650)) < 0.2 * testing::rms(x[0], ms(150), ms(650)));
        }
}

TEST_CASE("bass: Drive, Tone, Punch, Decay and Sub")
{
    const Signal guitar = guitarOf({ pick(45.0, 0.05, 1.7) }, 2.0);
    for (const char* name : { "Studio", "Upright", "Metal", "Analog", "Acid", "FM", "Growl", "Pluck", "Reese" })
    {
        CAPTURE(std::string(name));
        const auto run = [&](Settings settings) { return play(name, guitar, settings)[0]; };
        const auto level = [&](const std::vector<float>& x, double from, double to) { return testing::rms(x, ms(from), ms(to)); };
        // driven, it has more highs (but Metal, whose strings are as bright by themselves) and is about as loud
        const auto clean = run({ { kBassParamDrive, 0.0f } }), driven = run({ { kBassParamDrive, 100.0f } });
        if (std::string(name) != "Metal")
            CHECK(highShare(driven, 1500.0, ms(80), ms(600)) > 1.3 * highShare(clean, 1500.0, ms(80), ms(600)));
        CHECK(std::fabs(toDb(level(driven, 80, 500) / level(clean, 80, 500))) < 6.0);
        const auto dark = run({ { kBassParamTone, 10.0f } }), bright = run({ { kBassParamTone, 90.0f } });
        CHECK(highShare(bright, 700.0, ms(80), ms(600)) > 1.4 * highShare(dark, 700.0, ms(80), ms(600)));
        // shorter, as it comes, longer
        const auto stay = [&](float decay) {
            const auto x = run({ { kBassParamDecay, decay }, { kBassParamMotion, 0.0f } });
            return level(x, 1100, 1600) / level(x, 70, 250);
        };
        const double shorter = stay(10.0f), as = stay(50.0f), longer = stay(90.0f);
        CHECK(shorter < 0.6 * as);
        CHECK(longer > std::min(1.1 * as, 0.8)); // (a synth into its amp hardly dies away as it is)
        // the sine under it
        const double hz = midiHz(33.0);
        const auto under = run({ { kBassParamSub, 100.0f } }), without = run({ { kBassParamSub, 0.0f } });
        std::vector<float> added(under.size());
        for (size_t t = 0; t < added.size(); ++t)
            added[t] = under[t] - without[t];
        CHECK(toneAt(added, hz, ms(150), ms(900)) > 0.03);
        CHECK(highShare(added, 200.0, ms(200), ms(900)) < 0.1);
    }
    // Punch: more of the pick
    for (const char* name : { "Studio", "Upright", "Analog", "Pluck", "808" })
    {
        CAPTURE(std::string(name));
        const auto attack = [&](float punch) {
            const auto x = play(name, guitar, { { kBassParamPunch, punch } })[0];
            return highShare(x, 500.0, ms(50), ms(110)) * testing::rms(x, ms(50), ms(110));
        };
        CHECK(attack(100.0f) > 1.4 * attack(0.0f));
    }
}

TEST_CASE("bass: a held string rings on past its sample's end, dying away evenly; Decay up, it hardly does")
{
    // (a guitar's low E for 8 s, as loud to its end as the tracker needs)
    std::vector<float> guitar(static_cast<size_t>(8.5 * kRate), 0.0f);
    for (size_t i = ms(50); i < ms(8000); ++i)
    {
        const double t = static_cast<double>(i - ms(50)) / kRate;
        for (int h = 1; h <= 12; ++h)
            guitar[i] += static_cast<float>(0.05 / h * std::exp(-t * (0.1 + 0.1 * h)) * std::sin(2.0 * M_PI * midiHz(40.0) * h * t + h) * std::min(1.0, t / 0.002));
    }
    for (const char* name : { "Studio", "Rock", "Muted", "Upright", "Acoustic" })
    {
        CAPTURE(std::string(name));
        for (const float decay : { 50.0f, 100.0f })
        {
            CAPTURE(decay);
            const auto x = play(name, { guitar, guitar }, { { kBassParamDecay, decay } })[0];
            double before = toDb(testing::rms(x, ms(1500), ms(1700)));
            for (double at = 1700; at < 7700; at += 200)
            {
                CAPTURE(at);
                const double now = toDb(testing::rms(x, ms(at), ms(at + 200)));
                // never louder by more than its harmonics beat, never gone (a real string's 15 dB a second at the very most)
                REQUIRE(now < before + 2.5);
                REQUIRE(now > before - 4.5);
                before = now;
            }
            if (decay > 50.0f)
                CHECK(toDb(testing::rms(x, ms(7000), ms(7700)) / testing::rms(x, ms(300), ms(1000))) > -12.0); // (an upright's pluck is 8 of them)
            CHECK(testing::rms(x, ms(8300), ms(8450)) < 1e-3); // ... and it stops when you do
        }
    }
}

TEST_CASE("bass: the wobble goes at Rate, and Sync locks it to the song, open on the beat")
{
    const Signal guitar = guitarOf({ pick(45.0, 0.05, 2.9) }, 3.0);
    const auto highs = [](const std::vector<float>& x, size_t from, size_t to) {
        Biquad filter[2];
        for (auto& f : filter)
            f.setHighPass(kRate, 800.0);
        std::vector<float> high(x);
        for (float& v : high)
            v = filter[1].process(filter[0].process(v));
        return testing::rms(high, from, to);
    };
    for (const char* name : { "Wobble", "Growl" })
    {
        CAPTURE(std::string(name));
        // 2 Hz, open at the pick (as soon as it's heard): shut a quarter of a second on
        const auto x = play(name, guitar, { { kBassParamRate, 2.0f } })[0];
        for (int k = 1; k < 5; ++k)
        {
            CAPTURE(k);
            const double open = 80.0 + 500.0 * k, shut = open + 250.0;
            CHECK(highs(x, ms(open - 40), ms(open + 40)) > 3.0 * highs(x, ms(shut - 40), ms(shut + 40)));
        }
        // no Motion: it stays open
        const auto still = play(name, guitar, { { kBassParamRate, 2.0f }, { kBassParamMotion, 0.0f } })[0];
        CHECK(highs(still, ms(540), ms(620)) < 1.6 * highs(still, ms(790), ms(870)));

        // synced to quarter notes at 120 BPM, the song at 0.3 of a beat when it starts: open on each beat
        const float quarter = kBassBlockDescriptor.params[kBassParamRate].toValue(0.0f);
        float rate = quarter;
        for (float n = 0.0f; n <= 1.0f; n += 0.01f)
            if (std::fabs(rateNoteBeats(rateNoteIndex(n)) - 1.0) < 1e-6)
                rate = kBassBlockDescriptor.params[kBassParamRate].toValue(n);
        const auto synced = play(name, guitar, { { kBassParamRate, rate }, { kBassParamSync, 1.0f } }, false, [](Block& block, size_t t) {
            block.setTempo(120.0);
            block.setSongPosition(0.3 + static_cast<double>(t) / kRate * 2.0);
        })[0];
        for (int beat = 1; beat < 5; ++beat)
        {
            CAPTURE(beat);
            const double open = (beat - 0.3) * 500.0, shut = open + 250.0;
            CHECK(highs(synced, ms(open - 40), ms(open + 40)) > 3.0 * highs(synced, ms(shut - 40), ms(shut + 40)));
        }
    }
}

TEST_CASE("bass: another type fades over without a click, and plays from there")
{
    // (what's above 5 kHz where it changes, against the note's own pick)
    const Signal guitar = guitarOf({ pick(45.0, 0.05, 1.9) }, 2.0);
    const auto change = [&](const char* from, const char* to) {
        return play(from, guitar, {}, false, [&](Block& block, size_t t) {
            if (t == 128 * 300) // 0.8 s
                block.setParam(kBassParamType, static_cast<float>(typeNamed(to)));
        })[0];
    };
    for (const auto& [from, to] : { std::pair { "Sub", "FM" }, std::pair { "Analog", "Sub" }, std::pair { "808", "Upright" }, std::pair { "Studio", "Sub" } })
    {
        CAPTURE(std::string(from));
        CAPTURE(std::string(to));
        const auto x = change(from, to);
        Biquad filter[2];
        for (auto& f : filter)
            f.setHighPass(kRate, 5000.0);
        std::vector<float> high(x);
        for (float& v : high)
            v = filter[1].process(filter[0].process(v));
        CHECK(testing::rms(high, ms(790), ms(830)) < 0.004 * testing::rms(x, ms(80), ms(300)));
    }
    // a synth goes on with the note that's held
    CHECK(testing::rms(change("Studio", "Sub"), ms(1000), ms(1300)) > 0.01);
}

TEST_CASE("bass: in Poly a chord's notes each sound; a soft guitar plays as it does loud")
{
    std::vector<guitar::Note> strings { pick(45.0, 0.05, 1.4), pick(52.0, 0.06, 1.4) };
    strings[1].string = 2;
    const Signal chord = guitarOf(strings, 1.6);
    for (const char* name : { "Acoustic", "Sub", "Analog" })
    {
        CAPTURE(std::string(name));
        const auto x = play(name, chord, {}, true)[0];
        const double level = testing::rms(x, ms(300), ms(900));
        CHECK(toneAt(x, midiHz(33.0), ms(300), ms(900)) + toneAt(x, midiHz(45.0), ms(300), ms(900)) > 0.15 * level);
        CHECK(toneAt(x, midiHz(40.0), ms(300), ms(900)) + toneAt(x, midiHz(52.0), ms(300), ms(900)) > 0.15 * level);
    }
    // the amp hears the playing, not the interface's gain
    for (const char* name : { "Rock", "Metal", "Acid" })
    {
        CAPTURE(std::string(name));
        const std::vector<guitar::Note> riff { pick(45.0, 0.05, 0.4), pick(45.0, 0.5, 0.4), pick(45.0, 0.95, 0.4), pick(45.0, 1.4, 0.5) };
        const auto loud = play(name, guitarOf(riff, 2.0, 0.4f))[0], soft = play(name, guitarOf(riff, 2.0, 0.1f))[0];
        const double a = highShare(loud, 700.0, ms(1450), ms(1800)), b = highShare(soft, 700.0, ms(1450), ms(1800));
        CHECK(std::fabs(toDb(a / b)) < 2.5);
        CHECK(testing::rms(loud, ms(1450), ms(1800)) > 1.8 * testing::rms(soft, ms(1450), ms(1800)));
    }
}

TEST_CASE("bass: its samples are all there, and the panel shows only the controls a type uses")
{
    for (const char* set : { "studio", "rock", "metal", "vintage", "slap", "muted", "fretless", "upright", "acoustic" })
    {
        CAPTURE(std::string(set));
        int found = 0;
        for (int midi = 0; midi < 128; ++midi)
            for (int layer = 0; layer < 2; ++layer)
            {
                char id[64];
                std::snprintf(id, sizeof id, "%s-%03d-%d", set, midi, layer);
                found += builtinBassSample(id).size > 0;
            }
        CHECK(found == 16);
    }
    CHECK(builtinBassSample("nothing-040-0").size == 0);

    CHECK_FALSE(bassUses(kBassParamMotion, typeNamed("Studio")));
    CHECK(bassUses(kBassParamMotion, typeNamed("Bowed")));
    CHECK_FALSE(bassUses(kBassParamGlide, typeNamed("Rock")));
    CHECK(bassUses(kBassParamGlide, typeNamed("Acid")));
    for (int which = 0; which < kCount; ++which)
    {
        const std::string name = kNames[which];
        const bool wobbles = name == "Wobble" || name == "Growl";
        CHECK(bassUses(kBassParamRate, which) == wobbles);
        CHECK(bassUses(kBassParamSync, which) == wobbles);
        for (const int param : { kBassParamType, kBassParamDrive, kBassParamTone, kBassParamPunch, kBassParamDecay, kBassParamSub, kBassParamRelease,
                                 kBassParamOctave, kBassParamMix, kBassParamPickFilter, kBassParamTrack })
            CHECK(bassUses(param, which));
    }
}
