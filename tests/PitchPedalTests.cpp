// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Pitch pedals as reworked on 2026-12-25: the Auto Whammy's moves, the Feedback (once the Sustainer), the chord
// shifter's voices, the note starts they go by, and the Strum Machine's strings. (Their older tests are in
// PedalTests.cpp, MorePedalTests.cpp and ThirdSetTests.cpp.)

#include <doctest/doctest.h>

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"
#include "engine/blocks/FeedbackBlock.hpp"
#include "engine/blocks/LaserWhammyBlock.hpp"
#include "engine/blocks/NoteStarts.hpp"
#include "engine/blocks/PitchBlocks.hpp"
#include "engine/blocks/PlayedBlocks.hpp"
#include "engine/blocks/TalkBoxBlock.hpp"
#include "engine/blocks/ThresholdGate.hpp"
#include "engine/blocks/WahBlocks.hpp"
#include "engine/dsp/ChordShifter.hpp"
#include "state/ChainMigration.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;

size_t ms(double t) { return static_cast<size_t>(t * 0.001 * kRate); }

std::unique_ptr<Block> make(const BlockDescriptor& type)
{
    auto block = type.create();
    block->prepare(kRate, 512);
    for (int p = 0; p < type.numParams; ++p)
        block->setParam(p, type.params[p].def);
    return block;
}

// A picked string at each time (s), dying away slowly
std::vector<float> plucks(const std::vector<std::pair<double, double>>& notes, double seconds, float level = 0.15f)
{
    std::vector<float> x(static_cast<size_t>(seconds * kRate), 0.0f);
    for (size_t k = 0; k < notes.size(); ++k)
    {
        const size_t from = ms(1000.0 * notes[k].first);
        const size_t to = k + 1 < notes.size() ? ms(1000.0 * notes[k + 1].first) : x.size();
        for (size_t i = from; i < to; ++i)
        {
            const double t = static_cast<double>(i - from) / kRate;
            double v = 0.0;
            for (int h = 1; h <= 8; ++h)
                v += std::exp(-t * (0.4 + 0.3 * h)) / h * std::sin(2.0 * M_PI * notes[k].second * h * t + h);
            const double left = static_cast<double>(to - i) / kRate;
            x[i] = level * static_cast<float>(v * std::min(1.0, t / 0.001) * std::min(1.0, left / 0.002));
        }
    }
    return x;
}

// Amplitude near one frequency in x[from, to): the strongest within 40 cents (a Hann window)
double levelAt(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    double best = 0.0;
    for (double cents = -40.0; cents <= 40.0; cents += 10.0)
    {
        const double w = 2.0 * M_PI * hz * std::exp2(cents / 1200.0) / kRate;
        double re = 0.0, im = 0.0, sum = 0.0;
        for (size_t i = from; i < to; ++i)
        {
            const double u = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - from) / static_cast<double>(to - from));
            re += u * x[i] * std::cos(w * static_cast<double>(i));
            im += u * x[i] * std::sin(w * static_cast<double>(i));
            sum += u;
        }
        best = std::max(best, 2.0 * std::hypot(re, im) / sum);
    }
    return best;
}

int modeIndex(const char* name)
{
    for (int m = 0; m < laserModeCount(); ++m)
        if (std::string(laserMode(m).name) == name)
            return m;
    FAIL("no such mode");
    return 0;
}

// An Auto Whammy as the UI makes one: the mode picked, with the settings it comes with
std::unique_ptr<Block> laser(const char* mode)
{
    auto block = make(kLaserWhammyBlockDescriptor);
    const int index = modeIndex(mode);
    block->setParam(kLaserWhammyParamMode, static_cast<float>(index));
    for (const auto& [param, value] : laserModeSettings(index))
        block->setParam(param, value);
    return block;
}

std::vector<float> through(Block& block, std::vector<float> x)
{
    std::vector<std::vector<float>> io(1, std::move(x));
    int allocations = 0;
    testing::runBlock(block, io, 128, &allocations);
    CHECK(allocations == 0);
    return io[0];
}

constexpr double kE4 = 329.63;

} // namespace

TEST_CASE("auto whammy: Dive Bomb starts on the note played and dives from there, Liftoff comes up to it")
{
    const std::vector<float> x = plucks({ { 0.1, kE4 }, { 3.0, kE4 * 1.5 } }, 4.0);
    auto dive = laser("Dive Bomb");
    const std::vector<float> down = through(*dive, x);
    CHECK(levelAt(down, kE4, ms(105), ms(165)) > 0.6 * levelAt(x, kE4, ms(105), ms(165)));
    CHECK(levelAt(down, kE4 / 8.0, ms(2200), ms(2700)) > 5.0 * levelAt(down, kE4, ms(2200), ms(2700)));
    // the next note starts on itself too, out of the dive
    CHECK(levelAt(down, kE4 * 1.5, ms(3005), ms(3065)) > 0.6 * levelAt(x, kE4 * 1.5, ms(3005), ms(3065)));

    auto liftoff = laser("Liftoff");
    const std::vector<float> up = through(*liftoff, x);
    CHECK(levelAt(up, kE4, ms(120), ms(200)) < 0.2 * levelAt(x, kE4, ms(120), ms(200)));
    CHECK(levelAt(up, kE4, ms(1600), ms(2000)) > 0.7 * levelAt(x, kE4, ms(1600), ms(2000)));

    // turned over, each is the other
    dive->reset();
    dive->setParam(kLaserWhammyParamDirection, 1.0f);
    const std::vector<float> turned = through(*dive, x);
    CHECK(levelAt(turned, kE4, ms(120), ms(200)) < 0.2 * levelAt(x, kE4, ms(120), ms(200)));
    CHECK(levelAt(turned, kE4, ms(2200), ms(2700)) > 0.7 * levelAt(x, kE4, ms(2200), ms(2700)));
}

TEST_CASE("auto whammy: Dips waits, then dips below the note at intervals and comes back to it")
{
    const std::vector<float> x = plucks({ { 0.1, kE4 } }, 5.0);
    auto block = laser("Dips");
    block->setParam(kLaserWhammyParamWait, 1.0f);
    block->setParam(kLaserWhammyParamTime, 300.0f);
    block->setParam(kLaserWhammyParamRate, 1.0f);
    block->setParam(kLaserWhammyParamRandom, 0.0f);
    // where the pedal is (0: on the note, 1: a semitone under it), every 10 ms
    std::vector<float> pedal;
    std::vector<float> y = x;
    for (size_t t = 0; t + 480 <= y.size(); t += 480)
    {
        float* io[1] = { y.data() + t };
        block->process(io, 1, 480);
        pedal.push_back(block->meter());
    }
    const auto highest = [&](double from, double to) {
        return *std::max_element(pedal.begin() + static_cast<long>(from * 100.0), pedal.begin() + static_cast<long>(to * 100.0));
    };
    CHECK(highest(0.0, 1.05) < 0.02f);  // waiting
    CHECK(highest(1.15, 1.4) > 0.95f);  // the first dip, in the middle of its 300 ms
    CHECK(highest(1.5, 2.05) < 0.02f);  // back on the note
    CHECK(highest(2.15, 2.4) > 0.95f);  // a second later
    CHECK(highest(3.15, 3.4) > 0.95f);
    CHECK(levelAt(y, kE4, ms(300), ms(1000)) > 0.9 * levelAt(x, kE4, ms(300), ms(1000)));
    CHECK(levelAt(y, kE4, ms(1600), ms(2000)) > 0.9 * levelAt(x, kE4, ms(1600), ms(2000)));
    CHECK(levelAt(y, kE4 * std::exp2(-1.0 / 12.0), ms(1210), ms(1290)) > 0.7 * levelAt(x, kE4, ms(1210), ms(1290)));

    // Random: no two alike, and none deeper than the plain ones
    block->reset();
    block->setParam(kLaserWhammyParamRandom, 100.0f);
    std::vector<int> starts;
    float deepest = 0.0f, last = 0.0f;
    y = plucks({ { 0.1, kE4 } }, 9.0);
    for (size_t t = 0; t + 480 <= y.size(); t += 480)
    {
        float* io[1] = { y.data() + t };
        block->process(io, 1, 480);
        const float now = block->meter();
        if (now > 0.05f && last <= 0.05f)
            starts.push_back(static_cast<int>(t / 480));
        deepest = std::max(deepest, now);
        last = now;
    }
    CHECK(deepest <= 1.0f);
    REQUIRE(starts.size() >= 4);
    std::vector<int> gaps;
    for (size_t k = 1; k < starts.size(); ++k)
        gaps.push_back(starts[k] - starts[k - 1]);
    CHECK(*std::max_element(gaps.begin(), gaps.end()) - *std::min_element(gaps.begin(), gaps.end()) >= 10); // 0.1 s
}

TEST_CASE("auto whammy: Flutter shakes about the note at Rate, first down, and settles on it")
{
    const std::vector<float> x = plucks({ { 0.1, kE4 } }, 3.0);
    auto block = laser("Flutter");
    block->setParam(kLaserWhammyParamRandom, 0.0f);
    std::vector<float> pedal; // every millisecond: 0.5 on the note, 0 and 1 the ends of Depth
    std::vector<float> y = x;
    for (size_t t = 0; t + 48 <= y.size(); t += 48)
    {
        float* io[1] = { y.data() + t };
        block->process(io, 1, 48);
        pedal.push_back(block->meter());
    }
    // still until the bar is flicked, 120 ms after the pick
    for (size_t k = 50; k < 215; ++k)
        CHECK(std::fabs(pedal[k] - 0.5f) < 0.02f);
    const auto lowest = std::min_element(pedal.begin(), pedal.end()), highest = std::max_element(pedal.begin(), pedal.end());
    CHECK(*lowest < 0.1f);
    CHECK(*highest > 0.85f);
    CHECK(lowest < highest); // down first
    // 22 times a second: through the middle, going down, that often in the half second from the flick
    int turns = 0;
    for (size_t k = 221; k < 721; ++k)
        turns += pedal[k - 1] >= 0.5f && pedal[k] < 0.5f;
    CHECK(turns >= 10);
    CHECK(turns <= 12);
    // it dies away, and then the note is as it was
    CHECK(*std::max_element(pedal.begin() + 620, pedal.begin() + 700) < 0.62f);
    for (size_t k = 960; k < 1500; ++k)
        CHECK(std::fabs(pedal[k] - 0.5f) < 0.005f);
    CHECK(levelAt(y, kE4, ms(1100), ms(1600)) > 0.9 * levelAt(x, kE4, ms(1100), ms(1600)));
    // Rate is how fast it shakes, whatever Sync says
    CHECK_FALSE(laserUses(kLaserWhammyParamSync, modeIndex("Flutter"), kLaserSourcePick));
    CHECK(laserUses(kLaserWhammyParamRate, modeIndex("Flutter"), kLaserSourcePick));
}

TEST_CASE("auto whammy: a move that comes after a wait bends the ringing note without a splice")
{
    // The voice gets on its tap in the pick. Getting there at the first movement was a jump of 1.5 ms in the middle of the
    // note: half a turn of an E4. Here its phase against the guitar's must never move faster than the bend itself does.
    const std::vector<float> x = plucks({ { 0.1, kE4 } }, 2.0);
    for (const char* mode : { "Dips", "Flutter", "Vibrato", "Scream" })
    {
        CAPTURE(mode);
        auto block = laser(mode);
        const std::vector<float> y = through(*block, x);
        const size_t window = static_cast<size_t>(4.0 * kRate / kE4), hop = 96;
        const auto phase = [&](const std::vector<float>& v, size_t from) {
            double re = 0.0, im = 0.0;
            for (size_t i = from; i < from + window; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos(2.0 * M_PI * static_cast<double>(i - from) / static_cast<double>(window));
                re += w * v[i] * std::cos(2.0 * M_PI * kE4 * static_cast<double>(i) / kRate);
                im -= w * v[i] * std::sin(2.0 * M_PI * kE4 * static_cast<double>(i) / kRate);
            }
            return std::atan2(im, re) / (2.0 * M_PI);
        };
        // from 60 ms into the note until the move has begun
        const double wait = laserModeSettings(modeIndex(mode))[0].second;
        double fastest = 0.0, last = phase(y, ms(160)) - phase(x, ms(160));
        for (size_t from = ms(160) + hop; from < ms(100 + 1000.0 * wait + 40); from += hop)
        {
            const double now = phase(y, from) - phase(x, from);
            fastest = std::max(fastest, std::fabs(now - last - std::round(now - last)));
            last = now;
        }
        // (a semitone is 19 Hz here: 0.04 turns in 2 ms)
        CHECK(fastest < 0.05);
    }
}

TEST_CASE("auto whammy: every mode's shot, rise and vibrato end on the note, and Mix 0 is the guitar")
{
    const std::vector<float> x = plucks({ { 0.1, kE4 } }, 3.0);
    for (const char* mode : { "Laser", "Zap", "Scoop", "Flutter", "Vibrato", "Tractor Beam", "Liftoff" })
    {
        CAPTURE(mode);
        auto block = laser(mode);
        const std::vector<float> y = through(*block, x);
        CHECK(levelAt(y, kE4, ms(2000), ms(2400)) > 0.5 * levelAt(x, kE4, ms(2000), ms(2400)));
    }
    auto off = laser("Droid");
    off->setParam(kLaserWhammyParamMix, 0.0f);
    off->reset();
    CHECK(through(*off, x) == x);
}

TEST_CASE("auto whammy: a block saved before the moves keeps its mode and its source")
{
    ChainState chain;
    BlockState old;
    old.typeId = kLaserWhammyBlockDescriptor.typeId;
    old.slot = 0;
    old.params[kLaserWhammyParamMode] = 11.0f / 15.0f; // the old list's Dive Bomb, which rose to the note
    old.params[kLaserWhammyParamSource] = 0.0f;        // ... Envelope
    old.params[kLaserWhammyParamMix] = 0.7f;
    chain.blocks.push_back(old);
    BlockState fresh = old;
    fresh.slot = 1;
    markMigrated(fresh);
    chain.blocks.push_back(fresh);
    const auto migrated = migrateBlocks(chain);
    REQUIRE(migrated.size() == 3); // the moves, the Threshold, then its lower notes
    CHECK(migrated[0].slot == 0);
    CHECK(migrated[1].slot == 0);
    const BlockState& now = chain.blocks[0];
    const auto value = [&](const BlockState& block, int p) {
        return kLaserWhammyBlockDescriptor.params[p].toValue(block.params[static_cast<size_t>(p)]);
    };
    // (the Envelope moves a heel and a toe, which the Dive Bomb still has: 0 to -36)
    CHECK(static_cast<int>(value(now, kLaserWhammyParamMode)) == modeIndex("Dive Bomb"));
    CHECK(static_cast<int>(value(now, kLaserWhammyParamSource)) == kLaserSourceEnvelope);
    CHECK(value(now, kLaserWhammyParamDepth) == doctest::Approx(100.0f));
    CHECK(now.params[kLaserWhammyParamMix] == 0.7f);
    // Rate's range went from 10 to 40 Hz: it keeps its speed, or, synced, its note value (its place among them)
    for (const bool synced : { false, true })
    {
        ChainState one;
        old.params[kLaserWhammyParamRate] = std::log(4.0f / 0.05f) / std::log(10.0f / 0.05f); // it was 4 Hz
        old.params[kLaserWhammyParamSync] = synced ? 1.0f : 0.0f;
        one.blocks.push_back(old);
        migrateBlocks(one);
        if (synced)
            CHECK(one.blocks[0].params[kLaserWhammyParamRate] == old.params[kLaserWhammyParamRate]);
        else
            CHECK(value(one.blocks[0], kLaserWhammyParamRate) == doctest::Approx(4.0f).epsilon(0.001));
    }
    CHECK(now.config.contains(kLaserMovesKey));
    CHECK(chain.blocks[1].params == fresh.params);
    CHECK(migrateBlocks(chain).empty());

    // every old mode's name, and what the DSP makes of the old values until the UI has sent the new ones: the same sound
    const char* const names[] = { "Laser", "Pew Pew", "Ray Gun", "Tractor Beam", "Sci-Fi", "Zap", "Warp", "Robot", "Ring Low",
                                  "Ring High", "Scream", "Dive Bomb", "Octave Up", "Octave Down", "Fifth Up", "Doubler" };
    const std::vector<float> x = plucks({ { 0.05, kE4 } }, 0.4);
    for (int m = 0; m < 16; ++m)
    {
        CAPTURE(m);
        for (int s = 0; s < 3; ++s)
        {
            std::array<float, kParamsPerSlot> params {};
            for (int p = 0; p < kLaserWhammyParamCount; ++p)
                params[static_cast<size_t>(p)] = kLaserWhammyBlockDescriptor.params[p].toNormalized(kLaserWhammyBlockDescriptor.params[p].def);
            params[kLaserWhammyParamMode] = static_cast<float>(m) / 15.0f;
            params[kLaserWhammyParamSource] = static_cast<float>(s) / 2.0f;
            for (int p = kLaserWhammyParamWait; p <= kLaserWhammyParamRandom; ++p)
                params[static_cast<size_t>(p)] = 0.0f; // as saved: unused
            const auto run = [&](const std::array<float, kParamsPerSlot>& values, const nlohmann::json& config) {
                auto block = kLaserWhammyBlockDescriptor.create();
                block->prepare(kRate, 512);
                for (int p = 0; p < kLaserWhammyParamCount; ++p)
                    block->setParam(p, kLaserWhammyBlockDescriptor.params[p].toValue(values[static_cast<size_t>(p)]));
                block->configure(config);
                block->reset();
                return through(*block, x);
            };
            const std::vector<float> before = run(params, nlohmann::json::object());
            BlockState block;
            block.typeId = "laserwhammy";
            block.params = params;
            ChainState one;
            one.blocks.push_back(block);
            migrateBlocks(one);
            const auto& brought = one.blocks[0].params;
            CHECK(laserMode(static_cast<int>(kLaserWhammyBlockDescriptor.params[kLaserWhammyParamMode].toValue(brought[kLaserWhammyParamMode]))).name == std::string(names[m]));
            CHECK(static_cast<int>(kLaserWhammyBlockDescriptor.params[kLaserWhammyParamSource].toValue(brought[kLaserWhammyParamSource])) == s + 1);
            CHECK(run(brought, one.blocks[0].config) == before);
        }
    }
}

TEST_CASE("auto whammy: the controls shown are the ones that do something")
{
    CHECK(kLaserWhammyParamCount <= kParamsPerSlot);
    const int dips = modeIndex("Dips"), hold = modeIndex("Octave Up"), dive = modeIndex("Dive Bomb");
    CHECK(laserUses(kLaserWhammyParamRate, dips, kLaserSourcePick));
    CHECK(laserUses(kLaserWhammyParamSensitivity, dips, kLaserSourcePick)); // the Threshold
    CHECK(std::string(laserSpec(kLaserWhammyParamSensitivity, kLaserSourcePick).name) == "Threshold");
    CHECK(std::string(laserSpec(kLaserWhammyParamSensitivity, kLaserSourceEnvelope).name) == "Sensitivity");
    CHECK_FALSE(laserUses(kLaserWhammyParamSensitivity, dips, kLaserSourceLfo));
    CHECK(laserUses(kLaserWhammyParamSensitivity, dips, kLaserSourceEnvelope));
    CHECK_FALSE(laserUses(kLaserWhammyParamWait, dips, kLaserSourcePedal));
    CHECK_FALSE(laserUses(kLaserWhammyParamRate, dive, kLaserSourcePick));
    CHECK_FALSE(laserUses(kLaserWhammyParamTime, hold, kLaserSourcePick));
    for (int m = 0; m < laserModeCount(); ++m)
        for (int s = 0; s < 4; ++s)
            for (const int p : { kLaserWhammyParamMode, kLaserWhammyParamSource, kLaserWhammyParamMix, kLaserWhammyParamDepth })
                CHECK(laserUses(p, m, s));
    // the settings a mode comes with are ones the controls can hold, and never the ones that are yours
    for (int m = 0; m < laserModeCount(); ++m)
        for (const auto& [param, value] : laserModeSettings(m))
        {
            const ParamSpec& spec = kLaserWhammyBlockDescriptor.params[param];
            CAPTURE(laserMode(m).name);
            CAPTURE(spec.name);
            CHECK(value >= spec.min);
            CHECK(value <= spec.max);
            CHECK(param != kLaserWhammyParamSource);
            CHECK(param != kLaserWhammyParamLevel);
        }
}

namespace {

// The Threshold at a MIDI note (0: Off), in its slot's unit
float thresholdAt(int note)
{
    const float steps = kThresholdSpec.max;
    return kLaserWhammyBlockDescriptor.params[kLaserWhammyParamSensitivity].max * (note ? static_cast<float>(note - kThresholdFirstNote + 1) : 0.0f) / steps;
}

double midiHz(double note) { return 440.0 * std::exp2((note - 69.0) / 12.0); }

} // namespace

TEST_CASE("auto whammy: the Threshold's notes")
{
    CHECK(thresholdText(0) == "Off");
    CHECK(thresholdText(1) == "A0"); // a 5-string bass's lowest string in drop A
    CHECK(thresholdText(3) == "B0");
    CHECK(thresholdText(20) == "E2");
    CHECK(thresholdText(35) == "G3");
    CHECK(thresholdText(static_cast<int>(kThresholdSpec.max)) == "E6");
    // no mode comes with one, Slam neither (owner, 2026-12-30; it had the open G's)
    for (int m = 0; m < laserModeCount(); ++m)
    {
        const float n = laserDefault(kLaserWhammyParamSensitivity, m, kLaserSourcePick);
        CHECK(thresholdText(static_cast<int>(kThresholdSpec.toValue(n))) == "Off");
    }
}

TEST_CASE("the Threshold's steps from E2, as saved until 2026-12-31, keep their notes")
{
    CHECK(kThresholdOldSteps == 49);
    struct Pedal {
        const BlockDescriptor* type;
        int threshold;
        nlohmann::json config; // as saved then
    };
    const Pedal pedals[] = {
        { &kAutoWahBlockDescriptor, kAutoWahParamThreshold, { { kAutoWahSourceKey, true } } },
        { &kTalkBoxBlockDescriptor, kTalkParamThreshold, { { kTalkHumanKey, true } } },
        { &kLaserWhammyBlockDescriptor, kLaserWhammyParamSensitivity, { { kLaserMovesKey, true }, { kLaserThresholdKey, true } } },
    };
    for (const Pedal& pedal : pedals)
    {
        const std::string name = pedal.type->typeId;
        CAPTURE(name);
        const auto slot = static_cast<size_t>(pedal.threshold);
        for (int step = 0; step <= 49; ++step)
        {
            CAPTURE(step);
            ChainState chain;
            BlockState old;
            old.typeId = name;
            old.config = pedal.config;
            for (int p = 0; p < pedal.type->numParams; ++p)
                old.params[static_cast<size_t>(p)] = pedal.type->params[p].toNormalized(pedal.type->params[p].def);
            old.params[slot] = static_cast<float>(step) / 49.0f;
            chain.blocks.push_back(old);
            REQUIRE(migrateBlocks(chain).size() == 1);
            BlockState& now = chain.blocks[0];
            const int note = step == 0 ? 0 : 39 + step; // 1 was E2
            CHECK(thresholdNote(static_cast<int>(kThresholdSpec.toValue(now.params[slot]))) == note);
            // only the once, and nothing else of it
            CHECK(migrateBlocks(chain).empty());
            now.params[slot] = old.params[slot];
            CHECK(now.params == old.params);
            // what the DSP makes of a host's old value until the window has been opened (its control's nearest step)
            const float heard = pedal.type->params[slot].toValue(old.params[slot]) / pedal.type->params[slot].max;
            CHECK(thresholdNote(thresholdStepFromE2(heard)) == note);
        }
    }

    // the Auto Whammy's Sensitivity, in the same slot, isn't one
    for (const int source : { kLaserSourceEnvelope, kLaserSourceLfo, kLaserSourcePedal })
    {
        ChainState chain;
        BlockState old;
        old.typeId = "laserwhammy";
        old.config = pedals[2].config;
        old.params[kLaserWhammyParamSource] = static_cast<float>(source) / 3.0f;
        old.params[kLaserWhammyParamSensitivity] = 0.375f;
        chain.blocks.push_back(old);
        migrateBlocks(chain);
        CHECK(chain.blocks[0].params == old.params);
    }

    // and they sound the same: old values read as they are, and brought up to date, whichever comes first
    const std::vector<float> x = plucks({ { 0.1, midiHz(45) }, { 0.6, midiHz(55) }, { 1.1, midiHz(54) } }, 1.6);
    for (const Pedal& pedal : pedals)
    {
        const std::string name = pedal.type->typeId;
        CAPTURE(name);
        BlockState old;
        old.typeId = name;
        old.config = pedal.config;
        for (int p = 0; p < pedal.type->numParams; ++p)
            old.params[static_cast<size_t>(p)] = pedal.type->params[p].toNormalized(pedal.type->params[p].def);
        old.params[static_cast<size_t>(pedal.threshold)] = 16.0f / 49.0f; // G3
        ChainState chain;
        chain.blocks.push_back(old);
        migrateBlocks(chain);
        const auto run = [&](const BlockState& state, bool configFirst) {
            auto block = pedal.type->create();
            block->prepare(kRate, 512);
            if (configFirst)
                block->configure(state.config);
            for (int p = 0; p < pedal.type->numParams; ++p)
                block->setParam(p, pedal.type->params[p].toValue(state.params[static_cast<size_t>(p)]));
            if (!configFirst)
                block->configure(state.config);
            block->reset();
            return through(*block, x);
        };
        const std::vector<float> before = run(old, true);
        CHECK(before != x); // the G plays it
        for (size_t i = 0; i < ms(600); ++i)
            REQUIRE(before[i] == x[i]); // the low A doesn't
        CHECK(run(old, false) == before);
        CHECK(run(chain.blocks[0], true) == before);
        CHECK(run(chain.blocks[0], false) == before);
    }
}

TEST_CASE("the Threshold on a bass: between its low strings")
{
    // a 5-string's low B, its open A, the B again; the Threshold at the low E
    const std::vector<float> x = plucks({ { 0.1, midiHz(23) }, { 0.9, midiHz(33) }, { 1.7, midiHz(23) } }, 2.5);
    auto block = make(kAutoWahBlockDescriptor);
    block->setParam(kAutoWahParamThreshold, static_cast<float>(28 - kThresholdFirstNote + 1));
    block->reset();
    const std::vector<float> y = through(*block, x);
    for (size_t i = 0; i < ms(900); ++i)
        REQUIRE(y[i] == x[i]);
    double changed = 0.0;
    for (size_t i = ms(1100); i < ms(1650); ++i)
        changed = std::max(changed, static_cast<double>(std::fabs(y[i] - x[i])));
    CHECK(changed > 0.01);
    for (size_t i = ms(2000); i < x.size(); ++i)
        REQUIRE(y[i] == x[i]);
}

TEST_CASE("auto whammy: Slam leaves the low notes alone, slams at the Threshold and comes back under it")
{
    // F#3, just under it, the open G, another high note, a low A, a mute and a low E
    const std::vector<std::pair<double, double>> notes { { 0.1, midiHz(45) }, { 0.6, midiHz(54) }, { 1.1, midiHz(55) },
                                                         { 1.6, midiHz(64) }, { 2.1, midiHz(45) }, { 2.6, midiHz(40) } };
    const std::vector<float> x = plucks(notes, 3.1);
    auto block = laser("Slam");
    block->setParam(kLaserWhammyParamSensitivity, thresholdAt(55));
    std::vector<float> y = x, pedal;
    for (size_t t = 0; t + 48 <= y.size(); t += 48)
    {
        float* io[1] = { y.data() + t };
        block->process(io, 1, 48);
        pedal.push_back(block->meter());
    }
    // not a sample of the riff is touched
    for (size_t i = 0; i < ms(1100); ++i)
        REQUIRE(y[i] == x[i]);
    // the open G slams, an octave up, and it stays down through the next note
    CHECK(*std::min_element(pedal.begin() + 1220, pedal.begin() + 2100) > 0.98f);
    CHECK(levelAt(y, midiHz(67), ms(1250), ms(1550)) > 3.0 * levelAt(y, midiHz(55), ms(1250), ms(1550)));
    CHECK(levelAt(y, midiHz(76), ms(1650), ms(2050)) > 3.0 * levelAt(y, midiHz(64), ms(1650), ms(2050)));
    // back for the low A as soon as it's known, and then untouched again
    CHECK(pedal[2150] < 0.01f);
    for (size_t i = ms(2160); i < x.size(); ++i)
        REQUIRE(y[i] == x[i]);

    // without a Threshold every note slams, and it comes up when the strings stop
    std::vector<float> z = plucks({ { 0.1, midiHz(45) } }, 1.0);
    z.resize(ms(2000), 0.0f);
    block->reset();
    block->setParam(kLaserWhammyParamSensitivity, 0.0f);
    float down = 0.0f;
    for (size_t t = 0; t + 48 <= z.size(); t += 48)
    {
        float* io[1] = { z.data() + t };
        block->process(io, 1, 48);
        if (t == ms(600))
            down = block->meter();
    }
    CHECK(down > 0.98f);
    CHECK(block->meter() < 0.01f);
}

TEST_CASE("auto whammy: with any mode, notes under the Threshold go through as they are")
{
    const std::vector<float> x = plucks({ { 0.1, midiHz(45) }, { 0.6, midiHz(64) }, { 1.3, midiHz(43) } }, 1.9);
    for (int m = 0; m < laserModeCount(); ++m)
    {
        const char* const mode = laserMode(m).name;
        CAPTURE(mode);
        auto block = laser(mode);
        block->setParam(kLaserWhammyParamWait, 0.0f);
        block->setParam(kLaserWhammyParamSensitivity, thresholdAt(55));
        const std::vector<float> y = through(*block, x);
        bool low = true, high = false;
        for (size_t i = 0; i < x.size(); ++i)
        {
            if (i < ms(600) || i > ms(1360))
                low = low && y[i] == x[i];
            else if (i > ms(700) && i < ms(1250))
                high = high || std::fabs(y[i] - x[i]) > 0.01f;
        }
        CHECK(low);
        CHECK(high);
    }
}

TEST_CASE("auto whammy: a block saved before the Threshold sounds as it did")
{
    const std::vector<float> x = plucks({ { 0.05, midiHz(45) }, { 0.4, kE4 } }, 0.8);
    const auto& specs = kLaserWhammyBlockDescriptor.params;
    for (int m = 0; m < 23; ++m)
        for (const int source : { kLaserSourcePick, kLaserSourceEnvelope })
        {
            CAPTURE(m);
            CAPTURE(source);
            BlockState old;
            old.typeId = "laserwhammy";
            for (int p = 0; p < kLaserWhammyParamCount; ++p)
                old.params[static_cast<size_t>(p)] = specs[static_cast<size_t>(p)].toNormalized(specs[static_cast<size_t>(p)].def);
            old.params[kLaserWhammyParamMode] = static_cast<float>(m) / 22.0f;
            old.params[kLaserWhammyParamSource] = static_cast<float>(source) / 3.0f;
            old.params[kLaserWhammyParamSensitivity] = 15.0f / 40.0f;
            old.config = nlohmann::json::object();
            old.config[kLaserMovesKey] = true;
            const auto run = [&](const BlockState& state) {
                auto block = kLaserWhammyBlockDescriptor.create();
                block->prepare(kRate, 512);
                for (int p = 0; p < kLaserWhammyParamCount; ++p)
                    block->setParam(p, specs[static_cast<size_t>(p)].toValue(state.params[static_cast<size_t>(p)]));
                block->configure(state.config);
                block->reset();
                return through(*block, x);
            };
            ChainState chain;
            chain.blocks.push_back(old);
            REQUIRE(migrateBlocks(chain).size() == 2);
            const BlockState& now = chain.blocks[0];
            CHECK(static_cast<int>(specs[kLaserWhammyParamMode].toValue(now.params[kLaserWhammyParamMode])) == m);
            CHECK(now.params[kLaserWhammyParamSensitivity] == (source == kLaserSourcePick ? 0.0f : 15.0f / 40.0f));
            CHECK(run(now) == run(old));
        }
}

TEST_CASE("feedback: turned all the way up, a new note is the guitar's own until the harmonic has had time to bloom")
{
    // owner, 2026-12-25: "the notes sound 'fake' before the sustainer even had a chance to 'bloom' in"
    const std::vector<float> x = plucks({ { 0.1, kE4 }, { 1.6, kE4 * std::exp2(3.0 / 12.0) }, { 3.1, kE4 * std::exp2(-2.0 / 12.0) } }, 5.5);
    auto block = make(kFeedbackBlockDescriptor);
    block->setParam(kFeedbackParamSustain, 100.0f);
    block->setParam(kFeedbackParamFeedback, 100.0f);
    block->setParam(kFeedbackParamBloom, 1500.0f);
    const std::vector<float> y = through(*block, x);
    // the harmonic is an octave over the note: against the guitar's own there
    for (const auto& [at, hz] : { std::pair { 1600.0, kE4 * std::exp2(3.0 / 12.0) }, std::pair { 3100.0, kE4 * std::exp2(-2.0 / 12.0) } })
    {
        CAPTURE(at);
        const double own = levelAt(x, 2.0 * hz, ms(at + 5), ms(at + 105)), now = levelAt(y, 2.0 * hz, ms(at + 5), ms(at + 105));
        CHECK(now < 1.3 * own);
        // no louder than it was picked
        float loudest = 0.0f, picked = 0.0f;
        for (size_t i = ms(at); i < ms(at + 60); ++i)
        {
            loudest = std::max(loudest, std::fabs(y[i]));
            picked = std::max(picked, std::fabs(x[i]));
        }
        CHECK(loudest < 1.2f * picked);
    }
    // and by the end it's nearly all harmonic
    const double last = kE4 * std::exp2(-2.0 / 12.0);
    CHECK(levelAt(y, 2.0 * last, ms(4900), ms(5300)) > 2.0 * levelAt(y, last, ms(4900), ms(5300)));
}

TEST_CASE("feedback: a Sustainer saved before it had a Track follows the rig's input, as new ones do")
{
    ChainState chain;
    BlockState old;
    old.typeId = "sustainer";
    chain.blocks.push_back(old);
    REQUIRE(migrateBlocks(chain).size() == 1);
    const ParamSpec& track = kFeedbackBlockDescriptor.params[kFeedbackParamTrack];
    CHECK(chain.blocks[0].params[kFeedbackParamTrack] == doctest::Approx(track.toNormalized(track.def)));
    CHECK(std::string(kFeedbackBlockDescriptor.displayName) == "Feedback");
}

TEST_CASE("note starts: each pick once, soon; not the finger on the string before it")
{
    std::vector<float> x = plucks({ { 0.2, 110.0 }, { 0.7, 146.8 }, { 1.2, 146.8 }, { 1.7, 220.0 } }, 2.5);
    // a finger, 45 ms before the third pick
    for (size_t i = 0; i < ms(8); ++i)
        x[ms(1155) + i] += 0.002f * static_cast<float>(std::sin(0.7 * static_cast<double>(i)));
    NoteTracker tracker;
    tracker.prepare(kRate);
    NoteStarts starts;
    starts.prepare(kRate);
    std::vector<double> found;
    {
        const testing::AllocationGuard guard;
        double times[32];
        size_t count = 0;
        for (size_t i = 0; i < x.size(); ++i)
            if (starts.process(x[i], tracker.process(x[i])) && count < 32)
                times[count++] = 1000.0 * static_cast<double>(i) / kRate;
        CHECK(guard.count() == 0);
        testing::gCountAllocations = false;
        found.assign(times, times + count);
    }
    REQUIRE(found.size() == 4);
    const double picked[] = { 200.0, 700.0, 1200.0, 1700.0 };
    for (size_t k = 0; k < 4; ++k)
    {
        CAPTURE(k);
        CHECK(found[k] >= picked[k]);
        CHECK(found[k] < picked[k] + 25.0);
    }
}

TEST_CASE("chord shifter: a voice sounds the same whatever the others do, and an unused one is silent")
{
    std::vector<float> x(ms(1200));
    for (size_t i = 0; i < x.size(); ++i)
        for (const double hz : { 110.0, 164.8, 220.0, 277.2 })
            x[i] += 0.06f * static_cast<float>(std::sin(2.0 * M_PI * hz * static_cast<double>(i) / kRate + hz)
                                               + 0.4 * std::sin(4.0 * M_PI * hz * static_cast<double>(i) / kRate));
    const auto run = [&](auto& shifter, int voice, bool others) {
        shifter.prepare(kRate);
        std::vector<float> y(x.size());
        for (size_t start = 0; start < x.size(); start += 32)
        {
            const auto n = static_cast<uint32_t>(std::min<size_t>(32, x.size() - start));
            const float* const io[1] = { x.data() + start };
            shifter.set(0, 0.5, voice == 0 || others);
            shifter.set(1, 2.0, voice == 1 || others);
            shifter.set(2, 0.25, voice == 2 || others);
            shifter.set(3, 1.0, false);
            shifter.run(io, 1, 0, n);
            for (uint32_t k = 0; k < n; ++k)
            {
                y[start + k] = shifter.out(voice, 0, k);
                REQUIRE(shifter.out(3, 0, k) == 0.0f);
            }
        }
        return y;
    };
    for (int voice = 0; voice < 3; ++voice)
    {
        CAPTURE(voice);
        auto alone = std::make_unique<ChordShifter<4>>(), together = std::make_unique<ChordShifter<4>>();
        const std::vector<float> a = run(*alone, voice, false), b = run(*together, voice, true);
        // (the analysis they share may start earlier for one that wants it sooner: not bit for bit, but the same notes)
        const double ratio = voice == 0 ? 0.5 : voice == 1 ? 2.0 : 0.25;
        for (const double hz : { 110.0, 277.2 })
            CHECK(levelAt(a, hz * ratio, ms(600), ms(1100)) == doctest::Approx(levelAt(b, hz * ratio, ms(600), ms(1100))).epsilon(0.12));
    }
}

TEST_CASE("chord shifter: a chord an octave down is clean, where splices alone leave a warble")
{
    // steady partials, so anything between them is the shifter's
    const std::vector<double> chord { 110.0, 138.6, 174.6 };
    std::vector<float> x(ms(2000));
    for (size_t i = 0; i < x.size(); ++i)
        for (const double hz : chord)
            for (int h = 1; h <= 5; ++h)
                x[i] += 0.05f / static_cast<float>(h) * static_cast<float>(std::sin(2.0 * M_PI * hz * h * static_cast<double>(i) / kRate + hz * h));
    // how much of the second second is left once the partials are taken out
    const auto left = [&](std::vector<float> y) {
        const size_t from = ms(900), count = ms(1000);
        std::vector<double> rest(y.begin() + static_cast<long>(from), y.begin() + static_cast<long>(from + count));
        double before = 0.0, after = 0.0;
        for (const double v : rest)
            before += v * v;
        for (int pass = 0; pass < 3; ++pass)
            for (const double hz : chord)
                for (int h = 1; h <= 5; ++h)
                {
                    const double w = 2.0 * M_PI * 0.5 * hz * h / kRate;
                    double re = 0.0, im = 0.0;
                    for (size_t i = 0; i < count; ++i)
                    {
                        re += rest[i] * std::cos(w * static_cast<double>(i));
                        im += rest[i] * std::sin(w * static_cast<double>(i));
                    }
                    re *= 2.0 / static_cast<double>(count);
                    im *= 2.0 / static_cast<double>(count);
                    for (size_t i = 0; i < count; ++i)
                        rest[i] -= re * std::cos(w * static_cast<double>(i)) + im * std::sin(w * static_cast<double>(i));
                }
        for (const double v : rest)
            after += v * v;
        return 10.0 * std::log10(after / before);
    };
    auto poly = make(kPitchShifterBlockDescriptor);
    poly->setParam(kPitchParamShift1, -12.0f);
    poly->setParam(kPitchParamDry, 0.0f);
    const double clean = left(through(*poly, x));
    CapoShifter capo;
    capo.prepare(kRate);
    capo.setRatio(0.5);
    std::vector<float> spliced = x;
    for (size_t start = 0; start < spliced.size(); start += 32)
    {
        float* io[1] = { spliced.data() + start };
        capo.process(io, 1, static_cast<uint32_t>(std::min<size_t>(32, spliced.size() - start)));
    }
    const double warbling = left(spliced);
    CAPTURE(clean);
    CAPTURE(warbling);
    CHECK(clean < -8.0);
    CHECK(clean < warbling - 6.0);
}

TEST_CASE("strum machine: every string has a pick of its own, in its turn")
{
    const std::vector<float> x = plucks({ { 0.1, 220.0 } }, 1.0);
    auto block = make(kStrumBlockDescriptor);
    block->setParam(kStrumParamChord, 1.0f); // Major
    block->setParam(kStrumParamNotes, 0.0f); // 2 strings
    block->setParam(kStrumParamStrum, 80.0f);
    block->setParam(kStrumParamDry, 0.0f);
    const std::vector<float> y = through(*block, x);
    // nothing until a gap after the pick, then the attack: the level in 2 ms steps rises from nothing to full at once
    const auto level = [&](double t) { return testing::rms(y, ms(t), ms(t + 5)); };
    CHECK(level(150) < 0.02 * level(200));
    const double first = 100 + 8 + 80, second = first + 80;
    CHECK(level(first - 8) < 0.02 * level(first + 6));
    const double third = 220.0 * std::exp2(4.0 / 12.0), fifth = 220.0 * std::exp2(7.0 / 12.0);
    CHECK(levelAt(y, third, ms(first + 5), ms(first + 75)) > 3.0 * levelAt(y, fifth, ms(first + 5), ms(first + 75)));
    // the second one's pick: as strong as the played note's was, not a fade
    CHECK(levelAt(y, fifth, ms(second + 5), ms(second + 65)) > 0.75 * levelAt(y, fifth, ms(second + 100), ms(second + 160)));
}

TEST_CASE("the Threshold of the auto wah and the talk box: bypassed under the note, the pedal from it up, all of it when Off")
{
    // a low A, the E above the open G, a low G
    const std::vector<float> x = plucks({ { 0.1, midiHz(45) }, { 0.6, midiHz(64) }, { 1.3, midiHz(43) } }, 1.9);
    struct Pedal {
        const BlockDescriptor* type;
        int threshold, source;
    };
    for (const Pedal& pedal : { Pedal { &kAutoWahBlockDescriptor, kAutoWahParamThreshold, kAutoWahParamSource },
                                Pedal { &kTalkBoxBlockDescriptor, kTalkParamThreshold, kTalkParamSource } })
    {
        const std::string name = pedal.type->displayName;
        CAPTURE(name);
        const ParamSpec& spec = pedal.type->params[static_cast<size_t>(pedal.threshold)];
        CHECK(isNoteThreshold(spec));
        CHECK(spec.def == 0.0f);
        CHECK(spec.toValue(0.0f) == 0.0f); // what a block saved before it has there
        CHECK(pedal.type->lookahead);
        for (int source = 0; source < 3; ++source)
        {
            CAPTURE(source);
            const auto run = [&](float threshold, double lookahead) {
                auto block = testing::createWithDefaults(*pedal.type, kRate);
                block->configure({ { TrackedInput::kConfigKey, lookahead }, { kThresholdLowKey, true } });
                block->setParam(pedal.source, static_cast<float>(source));
                block->setParam(pedal.threshold, threshold);
                block->reset();
                return std::pair { through(*block, x), block->latency() };
            };
            const std::vector<float> off = run(0.0f, 0.0).first;
            const std::vector<float> on = run(static_cast<float>(55 - kThresholdFirstNote + 1), 0.0).first;
            const auto differs = [&](const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to) {
                double sum = 0.0, all = 0.0;
                for (size_t i = from; i < to; ++i)
                    sum += (a[i] - b[i]) * (a[i] - b[i]), all += b[i] * b[i];
                return std::sqrt(sum / all);
            };
            // Off, even a low note goes through the pedal
            CHECK(differs(off, x, ms(150), ms(550)) > 0.1);
            // under it, not a sample is touched
            for (size_t i = 0; i < ms(600); ++i)
                REQUIRE(on[i] == x[i]);
            for (size_t i = ms(1370); i < x.size(); ++i)
                REQUIRE(on[i] == x[i]);
            // over it, it's the pedal as it is without one: it ran all along
            CHECK(differs(on, off, ms(680), ms(1280)) < 1e-4);
            // no click as it comes and goes: nothing jumps more than either sound does
            float step = 0.0f, most = 0.0f;
            for (size_t i = 1; i < x.size(); ++i)
            {
                step = std::max(step, std::fabs(on[i] - on[i - 1]));
                most = std::max({ most, std::fabs(x[i] - x[i - 1]), std::fabs(off[i] - off[i - 1]) });
            }
            CHECK(step < 1.2f * most);

            // with Lookahead, the same, later, and the high note's start dry for less long
            const auto [ahead, latency] = run(static_cast<float>(55 - kThresholdFirstNote + 1), 10.0);
            REQUIRE(latency > 0);
            for (size_t i = 0; i < ms(600); ++i)
                REQUIRE(ahead[i + latency] == x[i]);
            const auto dryFor = [&](const std::vector<float>& y, size_t late) {
                size_t i = ms(600);
                while (i < ms(1300) && y[i + late] == x[i])
                    ++i;
                return i - ms(600);
            };
            CHECK(dryFor(ahead, latency) < dryFor(on, 0));
        }
    }
}
