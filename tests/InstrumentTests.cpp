// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Trumpet, the Violin and the Piano made from recordings (2026-12-23): what they play from, how they play it, and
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
#include <cmath>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
constexpr const char* kIds[] = { "violin", "viola", "cello", "bass", "trumpet", "harmon", "straight" };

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

TEST_CASE("trumpet and violin stay in range and don't clip over the whole neck, whatever they play")
{
    for (const BlockDescriptor* type : { &kTrumpetBlockDescriptor, &kViolinBlockDescriptor })
    {
        CAPTURE(std::string(type->typeId));
        const int choice = type == &kTrumpetBlockDescriptor ? static_cast<int>(kTrumpetParamMute) : static_cast<int>(kViolinParamBody);
        for (int kind = 0; kind < 3; ++kind)
        {
            CAPTURE(kind);
            auto block = testing::createWithDefaults(*type, kRate);
            block->setParam(choice, static_cast<float>(kind));
            std::vector<guitar::Note> notes;
            double at = 0.05;
            for (int midi = 33; midi <= 85; midi += 4, at += 0.3)
                notes.push_back(pick(midi, at, 0.28));
            Signal x = played(notes, at + 0.6);
            x.push_back(x[0]);
            int allocations = 0;
            testing::runBlock(*block, x, 128, &allocations);
            CHECK(allocations == 0);
            CHECK(peakOf(x) < 1.0f);
            CHECK(testing::rms(x[0], ms(100), ms(at * 1000.0)) > 0.02);
            // silent once it's over (the room has died away)
            CHECK(testing::rms(x[0], x[0].size() - ms(50), x[0].size()) < 0.01);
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

TEST_CASE("trumpet and violin judge your picks against your own: a quiet guitar plays them as brightly")
{
    for (const BlockDescriptor* type : { &kTrumpetBlockDescriptor, &kViolinBlockDescriptor })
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
