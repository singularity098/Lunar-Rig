// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Brass, the Violin, the Woodwinds, the Piano and the Mallets made from recordings (2026-12-23): what they play from, how they play it, and
// blocks saved before them. (ThirdSetTests.cpp has the pedals' first tests: they play the note you play.)

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"

#include "engine/BlockRegistry.hpp"
#include "engine/Params.hpp"
#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/InstrumentFiles.hpp"
#include "engine/dsp/PerformedTone.hpp"
#include "state/ChainMigration.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
constexpr const char* kIds[] = { "violin", "viola", "cello", "bass", "trumpet", "harmon", "straight",
                                  "tenor", "tenorvib", "alto", "baritone", "soprano", "sopranovib", "flute", "flutevib", "piccolo",
                                  "altoflute", "bassflute", "clarinet", "clarinetplay", "altoclarinet", "bassclarinet", "harmonica", "harmonicavib", "chromatic", "chromaticvib", "accordion", "piccolotrumpet", "flugelhorn",
                                  "horn", "hornmute", "trombone", "basstrombone", "tuba", "harmonlow", "straightlow", "straighttuba" };
constexpr int kTenorSax = 2, kPiccolo = 4, kFlute = 5, kClarinet = 8; // of the Woodwinds' types

using Signal = std::vector<std::vector<float>>;

size_t ms(double milliseconds) { return static_cast<size_t>(milliseconds / 1000.0 * kRate); }

double midiHz(double midi) { return 440.0 * std::exp2((midi - 69.0) / 12.0); }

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

Signal played(const std::vector<guitar::Note>& notes, double total, float level = 1.0f)
{
    Signal x { guitar::perform(notes, total, { 0.0f, 0.0f }).signal };
    for (float& v : x[0])
        v *= level;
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

// Share of x[from, to)'s level above `hz`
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

float peakOf(const Signal& x)
{
    float peak = 0.0f;
    for (const auto& ch : x)
        for (const float v : ch)
            peak = std::max(peak, std::fabs(v));
    return peak;
}

double toDb(double gain) { return 20.0 * std::log10(std::max(1e-12, gain)); }

} // namespace

TEST_CASE("the instruments' measurements load, and broken files give nothing or something harmless")
{
    for (const char* id : kIds)
    {
        CAPTURE(std::string(id));
        const EmbeddedFile file = builtinInstrument(id);
        REQUIRE(file.size > 0);
        const PerformanceData& built = PerformanceData::builtin(id);
        REQUIRE_FALSE(built.empty());
        for (size_t c = 1; c < built.clips().size(); ++c)
            CHECK(built.clips()[c].midi >= built.clips()[c - 1].midi);

        // cut short anywhere: nothing
        for (size_t size : { size_t { 0 }, size_t { 5 }, size_t { 12 }, size_t { 100 }, file.size / 2, file.size - 1 })
        {
            const std::vector<unsigned char> cut(file.data, file.data + std::min(size, file.size));
            PerformanceData data;
            data.load(cut.data(), cut.size());
            CHECK(data.empty());
        }
    }
    // damaged: whatever loads can be asked for any tone
    const EmbeddedFile file = builtinInstrument("viola");
    uint32_t state = 77;
    const auto next = [&state] { return (state = state * 1664525u + 1013904223u) >> 8; };
    for (int k = 0; k < 300; ++k)
    {
        std::vector<unsigned char> bytes(file.data, file.data + file.size);
        for (int hits = 0; hits < 4; ++hits)
            bytes[(k % 2 ? next() % 64 : next()) % bytes.size()] = static_cast<unsigned char>(next());
        PerformanceData data;
        data.load(bytes.data(), bytes.size());
        std::array<float, PerformanceData::kMaxHarmonics> tone, noise;
        for (const double midi : { 0.0, 47.3, 60.0, 127.0 })
        {
            data.tone(midi, 0.7f, PerformanceData::kMaxHarmonics, tone.data(), noise.data());
            for (size_t h = 0; h < tone.size(); ++h)
                REQUIRE((std::isfinite(tone[h]) && std::isfinite(noise[h])));
        }
    }
}

TEST_CASE("the played instruments stay in range and don't clip over the whole neck, whatever they play")
{
    for (const BlockDescriptor* type : { &kTrumpetBlockDescriptor, &kViolinBlockDescriptor, &kSaxophoneBlockDescriptor })
    {
        CAPTURE(std::string(type->typeId));
        const int choice = type == &kTrumpetBlockDescriptor ? static_cast<int>(kTrumpetParamMute)
            : type == &kViolinBlockDescriptor               ? static_cast<int>(kViolinParamBody)
                                                            : static_cast<int>(kWindParamType);
        for (int kind = 0; kind <= static_cast<int>(type->params[static_cast<size_t>(choice)].max); ++kind)
        {
            CAPTURE(kind);
            auto block = testing::createWithDefaults(*type, kRate);
            block->setParam(choice, static_cast<float>(kind));
            // every note picked as loud as an interface can take it (all as one, the low ones came to 20 dB over that)
            double at = 0.05;
            const double total = at + 14 * 0.3 + 0.6;
            Signal x { std::vector<float>(static_cast<size_t>(total * kRate), 0.0f) };
            for (int midi = 33; midi <= 85; midi += 4, at += 0.3)
            {
                const Signal one = played({ pick(midi, at, 0.28) }, total);
                const float level = 0.95f / peakOf(one);
                for (size_t t = 0; t < std::min(x[0].size(), one[0].size()); ++t)
                    x[0][t] += level * one[0][t];
            }
            x.push_back(x[0]);
            int allocations = 0;
            testing::runBlock(*block, x, 128, &allocations);
            CHECK(allocations == 0);
            CHECK(peakOf(x) < 1.0f);
            CHECK(testing::rms(x[0], ms(100), ms(at * 1000.0)) > 0.02);
            // silent once it's over (the room has died away)
            CHECK(testing::rms(x[0], x[0].size() - ms(50), x[0].size()) < 0.012);
        }
    }
}

TEST_CASE("violin: a note is held while the string dies away, and hammer-ons stay on the same bow")
{
    auto block = testing::createWithDefaults(kViolinBlockDescriptor, kRate);
    Signal x = played({ pick(69.0, 0.05, 2.2) }, 2.6);
    const double guitarFell = toDb(testing::rms(x[0], ms(300), ms(600)) / testing::rms(x[0], ms(1700), ms(2000)));
    testing::runBlock(*block, x);
    const double violinFell = toDb(testing::rms(x[0], ms(300), ms(600)) / testing::rms(x[0], ms(1700), ms(2000)));
    CAPTURE(guitarFell);
    CAPTURE(violinFell);
    CHECK(violinFell < 0.6 * guitarFell + 2.0);
    CHECK(toneAt(x[0], midiHz(69.0), ms(500), ms(1500)) > 0.005);
}

TEST_CASE("the played instruments judge your picks against your own: a quiet guitar plays them as brightly")
{
    for (const BlockDescriptor* type : { &kTrumpetBlockDescriptor, &kViolinBlockDescriptor, &kSaxophoneBlockDescriptor })
    {
        CAPTURE(std::string(type->typeId));
        const auto brightness = [&](float level, float lastVelocity) {
            auto block = testing::createWithDefaults(*type, kRate);
            std::vector<guitar::Note> notes;
            for (int k = 0; k < 6; ++k)
                notes.push_back(pick(67.0, 0.05 + 0.5 * k, 0.45, k == 5 ? lastVelocity : 1.0f));
            Signal x = played(notes, 3.2, level);
            testing::runBlock(*block, x);
            return std::make_pair(highShare(x[0], 2500.0, ms(2650), ms(2950)), testing::rms(x[0], ms(2650), ms(2950)));
        };
        const auto loud = brightness(1.0f, 1.0f), quiet = brightness(0.2f, 1.0f), soft = brightness(1.0f, 0.2f);
        CHECK(toDb(quiet.first / loud.first) == doctest::Approx(0.0).epsilon(0.01).scale(200.0)); // 2 dB
        // ... though what's before the pedal still turns it down (by up to 14 dB, as it finds out how hot the guitar is)
        CHECK(toDb(quiet.second / loud.second) < -4.0);
        CHECK(toDb(quiet.second / loud.second) > -16.0);
        // a soft pick among hard ones is darker and quieter
        CHECK(soft.first < 0.85 * loud.first);
        CHECK(soft.second < 0.7 * loud.second);
    }
}

TEST_CASE("trumpet and violin saved before Room get its default, until the window opens and after")
{
    for (const auto& [type, room] : { std::pair { &kTrumpetBlockDescriptor, static_cast<int>(kTrumpetParamRoom) },
                                      std::pair { &kViolinBlockDescriptor, static_cast<int>(kViolinParamRoom) } })
    {
        CAPTURE(std::string(type->typeId));
        ChainState chain;
        BlockState old;
        old.typeId = type->typeId;
        old.slot = 2;
        old.config = nlohmann::json::object();
        chain.blocks.push_back(old);
        const auto changed = migrateBlocks(chain);
        REQUIRE(changed.size() == 1);
        const ParamSpec& spec = type->params[static_cast<size_t>(room)];
        CHECK(spec.toValue(chain.blocks[0].params[static_cast<size_t>(room)]) == doctest::Approx(spec.def));
        CHECK(migrateBlocks(chain).empty());

        // the DSP on its own: 0 from an old block's slot is ignored, from a new one's isn't
        const auto tail = [&](const nlohmann::json& config) {
            auto block = testing::createWithDefaults(*type, kRate);
            block->configure(config);
            block->setParam(room, 0.0f);
            Signal x = played({ pick(69.0, 0.05, 0.5) }, 1.6);
            block->setParam(type == &kViolinBlockDescriptor ? static_cast<int>(kViolinParamRelease) : static_cast<int>(kTrumpetParamRelease), 20.0f);
            testing::runBlock(*block, x);
            return testing::rms(x[0], ms(800), ms(1000));
        };
        CHECK(tail(old.config) > 10.0 * tail({ { kPerformedRoomKey, true } }));
    }
}

TEST_CASE("piano: harder picks are brighter, and it plays at any sample rate without allocating")
{
    for (const double rate : { 44100.0, 96000.0 })
    {
        auto block = testing::createWithDefaults(kPianoBlockDescriptor, rate);
        Signal x(2, std::vector<float>(static_cast<size_t>(rate)));
        for (size_t i = 0; i < x[0].size(); ++i)
        {
            const double t = static_cast<double>(i) / rate;
            x[0][i] = x[1][i] = static_cast<float>(0.2 * std::exp(-2.0 * t) * (std::sin(2 * M_PI * 220.0 * t) + 0.6 * std::sin(2 * M_PI * 440.0 * t)
                                                                              + 0.4 * std::sin(2 * M_PI * 660.0 * t)));
        }
        int allocations = 0;
        testing::runBlock(*block, x, 128, &allocations);
        CHECK(allocations == 0);
        // A3 at this rate (toneAt() thinks in 48 kHz)
        const double at = 220.0 * kRate / rate;
        const auto from = static_cast<size_t>(0.2 * rate), to = static_cast<size_t>(0.8 * rate);
        CHECK(toneAt(x[0], at, from, to) > 0.01);
        CHECK(toneAt(x[0], at, from, to) > 5.0 * toneAt(x[0], at * std::exp2(1.0 / 12.0), from, to));
    }
    const auto brightness = [](float velocity) {
        auto block = testing::createWithDefaults(kPianoBlockDescriptor, kRate);
        std::vector<guitar::Note> notes;
        for (int k = 0; k < 4; ++k)
            notes.push_back(pick(60.0, 0.05 + 0.6 * k, 0.5, k == 3 ? velocity : 1.0f));
        Signal x = played(notes, 2.6);
        testing::runBlock(*block, x);
        return highShare(x[0], 1500.0, ms(1870), ms(2100));
    };
    CHECK(brightness(0.2f) < 0.85 * brightness(1.0f));
}

TEST_CASE("piano in Poly: with Sustain a chord rings on after the strings are damped")
{
    const auto after = [](bool sustain) {
        auto block = testing::createWithDefaults(kPianoBlockDescriptor, kRate);
        block->configure({ { "poly", true } });
        block->setParam(kPianoParamSustain, sustain ? 1.0f : 0.0f);
        guitar::Note low = pick(48.0, 0.05, 0.8), mid = pick(55.0, 0.05, 0.8), high = pick(64.0, 0.05, 0.8);
        low.string = 1;
        mid.string = 3;
        high.string = 5;
        Signal x = played({ low, mid, high }, 2.4);
        testing::runBlock(*block, x);
        return testing::rms(x[0], ms(1600), ms(2200));
    };
    const double held = after(true), damped = after(false);
    CHECK(held > 0.005);
    CHECK(damped < 0.1 * held);
}

TEST_CASE("woodwinds play the note you play, the flute and piccolo an octave above it")
{
    const ParamSpec& type = kSaxophoneBlockDescriptor.params[kWindParamType];
    CHECK(std::string(type.choices[kTenorSax]) == "Tenor Sax");
    CHECK(static_cast<int>(type.def) == kTenorSax);
    CHECK(std::string(type.choices[kPiccolo]) == "Piccolo");
    CHECK(std::string(type.choices[kFlute]) == "Flute");
    CHECK(std::string(type.choices[kClarinet]) == "Clarinet");
    for (int kind = 0; kind <= static_cast<int>(type.max); ++kind)
    {
        CAPTURE(std::string(type.choices[kind]));
        auto block = testing::createWithDefaults(kSaxophoneBlockDescriptor, kRate);
        block->setParam(kWindParamType, static_cast<float>(kind));
        Signal x = played({ pick(64.0, 0.05, 1.2) }, 1.5);
        testing::runBlock(*block, x);
        const double hz = midiHz(kind == kFlute || kind == kPiccolo ? 76.0 : 64.0);
        const double at = toneAt(x[0], hz, ms(500), ms(1100));
        CHECK(at > 0.005); // (a low note's fundamental is a small part of it)
        CHECK(at > 4.0 * toneAt(x[0], hz * std::exp2(1.0 / 12.0), ms(500), ms(1100)));
        CHECK(at > 4.0 * toneAt(x[0], 0.5 * hz, ms(500), ms(1100)));
    }
}

TEST_CASE("a pick over a note still sounding starts the next one with a breath, not a crack")
{
    // the owner, 2026-12-24: "this harsh kind of distortion in the pick attack", a flute after a distortion: its sustain
    // keeps each note loud up to the next pick, and the tongue's burst of air came on top of it; low notes started with
    // breath as loud as the note, too
    struct Case {
        const BlockDescriptor* type;
        int param, kind;
    };
    for (const Case& c : { Case { &kSaxophoneBlockDescriptor, kWindParamType, kFlute },
                           Case { &kSaxophoneBlockDescriptor, kWindParamType, kPiccolo },
                           Case { &kSaxophoneBlockDescriptor, kWindParamType, kClarinet },
                           Case { &kTrumpetBlockDescriptor, kTrumpetParamType, 0 },
                           Case { &kTrumpetBlockDescriptor, kTrumpetParamType, 4 } })
    {
        CAPTURE(std::string(c.type->params[static_cast<size_t>(c.param)].choices[c.kind]));
        for (const double midi : { 43.0, 55.0, 67.0 })
        {
            CAPTURE(midi);
            std::vector<guitar::Note> notes;
            for (int k = 0; k < 8; ++k)
                notes.push_back(pick(midi, 0.05 + 0.25 * k, 0.25));
            const Signal clean = played(notes, 2.2);
            Signal x = clean;
            for (float& v : x[0])
                v = 0.6f * std::tanh(40.0f * v);
            auto block = testing::createWithDefaults(*c.type, kRate);
            block->setParam(c.param, static_cast<float>(c.kind));
            if (c.type == &kSaxophoneBlockDescriptor)
                block->setParam(kWindParamBreath, 25.0f); // (off by default)
            for (size_t i = 0; i + 128 <= x[0].size(); i += 128)
            {
                float* io[1] = { x[0].data() + i };
                const float* rig[2] = { clean[0].data() + i, clean[0].data() + i };
                block->setRigInput(rig, 2);
                block->process(io, 1, 128);
            }
            CHECK(peakOf(x) < 1.0f);
            Biquad filter[2];
            for (auto& f : filter)
                f.setHighPass(kRate, 3000.0);
            std::vector<float> high(x[0]);
            for (float& v : high)
                v = filter[1].process(filter[0].process(v));
            for (int k = 1; k < 8; ++k)
            {
                CAPTURE(k);
                const double at = 50.0 + 250.0 * k;
                const auto highs = [&](double from, double to) {
                    double most = 0.0;
                    for (double t = from; t < to; t += 1.0)
                        most = std::max(most, testing::rms(high, ms(t), ms(t + 3.0)));
                    return toDb(most / testing::rms(x[0], ms(at + 90.0), ms(at + 230.0)));
                };
                // well under the note, or no more than the note's own (a piccolo's tone is all highs)
                CHECK(highs(at, at + 45.0) < std::max(-10.0, highs(at + 90.0, at + 230.0) + 3.0));
            }
        }
    }
}

TEST_CASE("woodwinds sound different from each other, are as loud, and can be changed while a note plays")
{
    const auto run = [](int kind, bool change) {
        auto block = testing::createWithDefaults(kSaxophoneBlockDescriptor, kRate);
        block->setParam(kWindParamType, static_cast<float>(kind));
        Signal x = played({ pick(64.0, 0.05, 1.5) }, 1.8);
        x.push_back(x[0]);
        testing::AllocationGuard guard;
        for (size_t i = 0; i + 256 <= x[0].size(); i += 256)
        {
            if (change && i / 256 % 40 == 39)
                block->setParam(kWindParamType, static_cast<float>(i / 256 / 40 % 11));
            float* io[2] = { x[0].data() + i, x[1].data() + i };
            block->process(io, 2, 256);
        }
        CHECK(guard.count() == 0);
        CHECK(peakOf(x) < 1.0f);
        return x[0];
    };
    const auto sax = run(kTenorSax, false), flute = run(kFlute, false), clarinet = run(kClarinet, false);
    run(kTenorSax, true);
    for (const auto* other : { &flute, &clarinet })
        CHECK(std::fabs(toDb(testing::rms(*other, ms(400), ms(1300)) / testing::rms(sax, ms(400), ms(1300)))) < 6.0);
    // a clarinet's second harmonic is weak, being closed at one end; a sax's isn't
    const auto second = [](const std::vector<float>& x) {
        return toneAt(x, midiHz(76.0), ms(500), ms(1100)) / toneAt(x, midiHz(64.0), ms(500), ms(1100));
    };
    CHECK(second(clarinet) < 0.4 * second(sax));
}

TEST_CASE("woodwinds: Growl roughens a note, Section widens it, and neither clips")
{
    for (const int kind : { kTenorSax, kFlute, kClarinet })
    {
        CAPTURE(kind);
        const auto run = [&](int param, float value) {
            auto block = testing::createWithDefaults(kSaxophoneBlockDescriptor, kRate);
            block->setParam(kWindParamType, static_cast<float>(kind));
            block->setParam(kWindParamRoom, 0.0f);
            block->setParam(param, value);
            Signal x = played({ pick(64.0, 0.05, 1.5) }, 1.8);
            x.push_back(x[0]);
            int allocations = 0;
            testing::runBlock(*block, x, 128, &allocations);
            CHECK(allocations == 0);
            CHECK(peakOf(x) < 1.0f);
            return x;
        };
        // how much the level moves from one 5 ms to the next
        const auto rough = [](const Signal& x) {
            double sum = 0.0;
            for (size_t at = ms(400); at < ms(1300); at += ms(5))
                sum += std::fabs(toDb(testing::rms(x[0], at + ms(5), at + ms(10)) / testing::rms(x[0], at, at + ms(5))));
            return sum;
        };
        const auto width = [](const Signal& x) {
            std::vector<float> side(x[0].size());
            for (size_t i = 0; i < side.size(); ++i)
                side[i] = 0.5f * (x[0][i] - x[1][i]);
            return testing::rms(side, ms(400), ms(1300)) / testing::rms(x[0], ms(400), ms(1300));
        };
        const Signal plain = run(kWindParamGrowl, 0.0f);
        CHECK(rough(run(kWindParamGrowl, 80.0f)) > 2.0 * rough(plain));
        CHECK(width(run(kWindParamSection, 1.0f)) > 1.2 * width(plain));
    }
}

TEST_CASE("a pick heard twice, 60 ms apart, plays one note; a tremolo's picks each play")
{
    // (the tracker hears some of a real guitar's picks twice)
    const auto strokes = [](const BlockDescriptor& type, const std::vector<double>& at) {
        auto block = testing::createWithDefaults(type, kRate);
        std::vector<guitar::Note> notes;
        for (size_t k = 0; k < at.size(); ++k)
            notes.push_back(pick(64.0, at[k], (k + 1 < at.size() ? at[k + 1] - at[k] : 0.8) - 0.002));
        Signal x = played(notes, at.back() + 1.0);
        testing::runBlock(*block, x);
        return x[0];
    };
    // a piano strikes the string again: its level jumps. One pick, and the same with another 60 ms on: no louder later
    const auto one = strokes(kPianoBlockDescriptor, { 0.05, 0.65 });
    const auto twice = strokes(kPianoBlockDescriptor, { 0.05, 0.65, 0.71 });
    CHECK(std::fabs(toDb(testing::rms(twice, ms(760), ms(1100)) / testing::rms(one, ms(700), ms(1040)))) < 2.5);
}

TEST_CASE("xylophone strikes a bar an octave up, lets it ring, and Roll keeps striking it while the note lasts")
{
    const auto run = [](const std::vector<std::pair<int, float>>& settings, double midi = 60.0) {
        auto block = testing::createWithDefaults(kXylophoneBlockDescriptor, kRate);
        for (const auto& [param, value] : settings)
            block->setParam(param, value);
        Signal x = played({ pick(midi, 0.05, 1.5) }, 2.6);
        int allocations = 0;
        testing::runBlock(*block, x, 128, &allocations);
        CHECK(allocations == 0);
        CHECK(peakOf(x) < 1.0f);
        return x[0];
    };
    for (int mallets = 0; mallets < 3; ++mallets)
    {
        CAPTURE(mallets);
        for (const double midi : { 45.0, 60.0, 76.0 })
        {
            CAPTURE(midi);
            const auto x = run({ { kXyloParamMallets, static_cast<float>(mallets) } }, midi);
            const double hz = midiHz(midi + 12.0);
            CHECK(toneAt(x, hz, ms(100), ms(300)) > 0.005);
            CHECK(toneAt(x, hz, ms(100), ms(300)) > 5.0 * toneAt(x, hz * std::exp2(1.0 / 12.0), ms(100), ms(300)));
        }
    }
    const auto once = run({}), roll = run({ { kXyloParamRoll, 1.0f } });
    // struck once it dies away; rolled it doesn't, until the string stops
    CHECK(testing::rms(once, ms(1200), ms(1500)) < 0.2 * testing::rms(once, ms(60), ms(300)));
    CHECK(testing::rms(roll, ms(1200), ms(1500)) > 4.0 * testing::rms(once, ms(1200), ms(1500)));
    CHECK(testing::rms(roll, ms(2300), ms(2600)) < 0.1 * testing::rms(roll, ms(1200), ms(1500)));
    // Decay cuts the ring short
    CHECK(testing::rms(run({ { kXyloParamDecay, 0.15f } }), ms(300), ms(500)) < 0.4 * testing::rms(once, ms(300), ms(500)));
    // hard mallets click more
    CHECK(highShare(run({ { kXyloParamMallets, 2.0f } }), 4000.0, ms(60), ms(100))
          > 1.5 * highShare(run({ { kXyloParamMallets, 0.0f } }), 4000.0, ms(60), ms(100)));
}

namespace {

// Plays a note on a struck or blown instrument of the given type, checking what every one must do
Signal playType(const BlockDescriptor& type, int typeParam, int which, double midi, std::vector<std::pair<int, float>> settings = {},
                double length = 1.2)
{
    auto block = testing::createWithDefaults(type, kRate);
    block->setParam(typeParam, static_cast<float>(which));
    for (const auto& [param, value] : settings)
        block->setParam(param, value);
    Signal x = played({ pick(midi, 0.05, length) }, 1.6);
    int allocations = 0;
    testing::runBlock(*block, x, 128, &allocations);
    CHECK(allocations == 0);
    // (0.3 dB over full scale: a tuba's tone is spikes, and where they pile up hangs on the sample the note starts at. A
    // section of them reached 1.03 on an A2 before 2026-12-24 too, and 1.02 on this test's E3 since the tracking changed.)
    CHECK(peakOf(x) < 1.035f);
    return x;
}

int choicesOf(const BlockDescriptor& type, int param) { return static_cast<int>(type.params[param].max) + 1; }

// How much of [from, to) is at `hz`'s first four harmonics, against a semitone above them: well over 1 plays that note
double inTune(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    double on = 0.0, off = 0.0;
    for (int h = 1; h <= 4; ++h)
    {
        on += toneAt(x, hz * h, from, to);
        off += toneAt(x, hz * h * std::exp2(1.0 / 12.0), from, to);
    }
    return on / std::max(1e-9, off);
}

} // namespace

TEST_CASE("brass: every horn plays your note, in its own octave, about as loudly")
{
    REQUIRE(choicesOf(kTrumpetBlockDescriptor, kTrumpetParamType) == 7);
    const int octave[] = { 0, 1, 0, 0, -1, -1, -1 };
    std::vector<double> levels;
    for (int which = 0; which < 7; ++which)
    {
        CAPTURE(which);
        for (const double midi : { 52.0, 64.0 })
        {
            CAPTURE(midi);
            const Signal x = playType(kTrumpetBlockDescriptor, kTrumpetParamType, which, midi, { { kTrumpetParamVibrato, 0.0f } });
            CHECK(inTune(x[0], midiHz(midi + 12 * octave[which]), ms(400), ms(1000)) > 4.0);
            levels.push_back(toDb(testing::rms(x[0], ms(400), ms(1000))));
        }
    }
    CHECK(*std::max_element(levels.begin(), levels.end()) - *std::min_element(levels.begin(), levels.end()) < 13.0);
    // a mute on the low horns, and a section, stay in tune and in range
    for (const int which : { 4, 6 })
        for (const auto& extra : { std::pair<int, float> { kTrumpetParamMute, 1.0f }, std::pair<int, float> { kTrumpetParamMute, 2.0f },
                                   std::pair<int, float> { kTrumpetParamSection, 1.0f } })
        {
            CAPTURE(which);
            CAPTURE(extra.first);
            CAPTURE(extra.second);
            CHECK(inTune(playType(kTrumpetBlockDescriptor, kTrumpetParamType, which, 52.0, { extra })[0], midiHz(40.0), ms(400), ms(1000)) > 2.0);
        }
}

TEST_CASE("mallets: every instrument strikes your note; the vibraphone's Motor throbs, its bars ring longest")
{
    REQUIRE(choicesOf(kXylophoneBlockDescriptor, kXyloParamType) == 6);
    const int octave[] = { 1, 0, 0, 2, 0, 1 }; // each in its own range with Octave at its default
    for (int which = 0; which < 6; ++which)
    {
        CAPTURE(which);
        for (const double midi : { 48.0, 60.0, 71.0 })
        {
            CAPTURE(midi);
            const Signal x = playType(kXylophoneBlockDescriptor, kXyloParamType, which, midi);
            CHECK(testing::rms(x[0], ms(80), ms(300)) > 0.002);
            if (which == 4)
                continue; // a tubular bell's strike note is heard, not there to measure
            const double hz = midiHz(midi + 12 * octave[which]);
            CHECK(toneAt(x[0], hz, ms(100), ms(300)) > 3.0 * toneAt(x[0], hz * std::exp2(1.0 / 12.0), ms(100), ms(300)));
        }
    }
    const auto ring = [](int which) {
        const Signal x = playType(kXylophoneBlockDescriptor, kXyloParamType, which, 60.0);
        return testing::rms(x[0], ms(900), ms(1200)) / testing::rms(x[0], ms(60), ms(300));
    };
    CHECK(ring(2) > 3.0 * ring(0));
}

TEST_CASE("plucked strings: every instrument plucks your note; Tremolo keeps picking, and Ring lets it ring on")
{
    REQUIRE(choicesOf(kBanjoBlockDescriptor, kBanjoParamType) == 5);
    const int octave[] = { 0, 1, 1, 0, 0 }; // each in its own range
    for (int which = 0; which < 5; ++which)
    {
        CAPTURE(which);
        for (const double midi : { 45.0, 57.0, 69.0 })
        {
            CAPTURE(midi);
            CHECK(inTune(playType(kBanjoBlockDescriptor, kBanjoParamType, which, midi)[0], midiHz(midi + 12 * octave[which]), ms(100), ms(400)) > 3.0);
        }
    }
    const auto late = [](std::vector<std::pair<int, float>> settings, double length, double from, double to) {
        const Signal x = playType(kBanjoBlockDescriptor, kBanjoParamType, 1, 57.0, std::move(settings), length);
        return testing::rms(x[0], ms(from), ms(to)) / testing::rms(x[0], ms(60), ms(200));
    };
    CHECK(late({ { kBanjoParamTremolo, 1.0f } }, 1.4, 900, 1300) > 2.0 * late({}, 1.4, 900, 1300));
    CHECK(late({ { kBanjoParamRing, 1.0f } }, 0.3, 700, 1000) > 2.0 * late({}, 0.3, 700, 1000));
}

TEST_CASE("harmonica and accordion: each plays your note; Hands close over it, Grit and Musette change it, none clips")
{
    REQUIRE(choicesOf(kHarmonicaBlockDescriptor, kHarpParamType) == 3);
    const int octave[] = { 0, 1, 0 };
    for (int which = 0; which < 3; ++which)
    {
        CAPTURE(which);
        for (const double midi : { 57.0, 69.0 })
        {
            CAPTURE(midi);
            const Signal x = playType(kHarmonicaBlockDescriptor, kHarpParamType, which, midi, { { kHarpParamVibrato, 0.0f } });
            CHECK(inTune(x[0], midiHz(midi + 12 * octave[which]), ms(400), ms(1000)) > 3.0);
        }
    }
    const auto bright = [](float hands) {
        const Signal x = playType(kHarmonicaBlockDescriptor, kHarpParamType, 0, 64.0, { { kHarpParamHands, hands } });
        return highShare(x[0], 2000.0, ms(100), ms(1000));
    };
    CHECK(bright(100.0f) < bright(0.0f));
    for (const auto& extra : { std::pair<int, float> { kHarpParamGrit, 100.0f }, std::pair<int, float> { kHarpParamMusette, 1.0f },
                               std::pair<int, float> { kHarpParamBend, 100.0f } })
        CHECK(testing::rms(playType(kHarmonicaBlockDescriptor, kHarpParamType, 0, 64.0, { extra })[0], ms(400), ms(1000)) > 0.003);
}

TEST_CASE("a Drum Trigger (removed) goes, with its MIDI mappings, and the rest of the chain stays")
{
    ChainState saved;
    BlockState drums;
    drums.typeId = kRetiredDrumTriggerType;
    drums.slot = 4;
    BlockState piano;
    piano.typeId = kPianoBlockDescriptor.typeId;
    piano.slot = 1;
    saved.blocks = { drums, piano, drums };
    saved.blocks[2].slot = 7;
    saved.midi.push_back({ 0, 20, slotParam(4, 2) });
    saved.midi.push_back({ 0, 21, slotParam(1, 0) });
    saved.midi.push_back({ 0, 22, slotBypassParam(7) });
    std::optional<ChainState> chain = ChainState::fromJson(saved.toJson());
    REQUIRE(chain);
    CHECK_FALSE(chain->validate(BlockRegistry::builtin()));
    CHECK(retireDrumTriggers(*chain));
    CHECK(chain->validate(BlockRegistry::builtin()));
    REQUIRE(chain->blocks.size() == 1);
    CHECK(chain->blocks[0].slot == 1);
    REQUIRE(chain->midi.size() == 1);
    CHECK(chain->midi[0].param == slotParam(1, 0));
    CHECK_FALSE(retireDrumTriggers(*chain));
}

TEST_CASE("the instrument families are named after the family, and Add Block's search finds each instrument in them")
{
    struct Family {
        const BlockDescriptor* type;
        const char* name;
        int choice;
    };
    for (const Family& family : { Family { &kTrumpetBlockDescriptor, "Brass", kTrumpetParamType },
                                  Family { &kSaxophoneBlockDescriptor, "Woodwinds", kWindParamType },
                                  Family { &kHarmonicaBlockDescriptor, "Harmonica & Accordion", kHarpParamType },
                                  Family { &kViolinBlockDescriptor, "Violin", kViolinParamBody },
                                  Family { &kBanjoBlockDescriptor, "Plucked Strings", kBanjoParamType },
                                  Family { &kXylophoneBlockDescriptor, "Mallets", kXyloParamType },
                                  Family { &kBassBlockDescriptor, "Bass", kBassParamType } })
    {
        CHECK(std::string(family.type->displayName) == family.name);
        const auto lower = [](std::string text) {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        };
        const std::string words = lower(std::string(family.type->displayName) + " " + family.type->alsoFoundBy);
        const ParamSpec& spec = family.type->params[static_cast<size_t>(family.choice)];
        for (int kind = 0; kind <= static_cast<int>(spec.max); ++kind)
        {
            const std::string name = lower(spec.choices[kind]);
            CAPTURE(name);
            for (size_t at = 0; at < name.size();)
            {
                const size_t end = std::min(name.find(' ', at), name.size());
                CHECK(words.find(name.substr(at, end - at)) != std::string::npos);
                at = end + 1;
            }
        }
    }
}

TEST_CASE("woodwinds, harmonica and accordion: Breath is off by default, and a block saved with it at 25% keeps the air it had")
{
    struct Case {
        const BlockDescriptor* type;
        int typeParam, kind, breathParam, vibratoParam, roomParam;
        double midi; // as it sounds
    };
    const auto wind = [](int kind, double midi) {
        return Case { &kSaxophoneBlockDescriptor, kWindParamType, kind, kWindParamBreath, kWindParamVibrato, kWindParamRoom, midi };
    };
    const auto reed = [](int kind, double midi) {
        return Case { &kHarmonicaBlockDescriptor, kHarpParamType, kind, kHarpParamBreath, kHarpParamVibrato, kHarpParamRoom, midi };
    };
    for (const Case& c : { wind(kTenorSax, 64.0), wind(kFlute, 76.0), wind(kClarinet, 64.0), reed(0, 76.0), reed(1, 76.0), reed(2, 64.0) })
    {
        CAPTURE(std::string(c.type->params[static_cast<size_t>(c.typeParam)].choices[c.kind]));
        CHECK(c.type->params[static_cast<size_t>(c.breathParam)].def == 0.0f);
        // the noise between a long note's harmonics
        const auto air = [&](float breath) {
            auto block = testing::createWithDefaults(*c.type, kRate);
            block->setParam(c.typeParam, static_cast<float>(c.kind));
            block->setParam(c.vibratoParam, 0.0f);
            block->setParam(c.roomParam, 0.0f);
            if (c.type == &kHarmonicaBlockDescriptor)
                block->setParam(kHarpParamHands, 0.0f); // (they flutter on a long note)
            if (breath >= 0.0f)
                block->setParam(c.breathParam, breath);
            Signal x = played({ pick(64.0, 0.05, 1.8) }, 2.0);
            testing::runBlock(*block, x);
            CHECK(std::isfinite(peakOf(x)));
            CHECK(testing::rms(x[0], ms(600), ms(1600)) > 0.01);
            double sum = 0.0;
            for (int h = 2; h < 10; ++h)
                sum += toneAt(x[0], midiHz(c.midi) * (h + 0.5), ms(600), ms(1600));
            return sum;
        };
        const double off = air(0.0f), player = air(25.0f);
        CAPTURE(off);
        CAPTURE(player);
        CHECK(air(-1.0f) == off);
        CHECK(player > 2.0 * off);
    }
}
