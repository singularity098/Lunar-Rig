// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The latency reported to the host: the blocks' own (Block::latency()) and how late their sounds come by themselves
// (Block::lateness()), as the controls are

#include <doctest/doctest.h>

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"
#include "engine/BlockRegistry.hpp"
#include "engine/Engine.hpp"
#include "engine/dsp/CapoShifter.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
constexpr uint32_t kBuffer = 256;

struct Rig {
    Engine engine { BlockRegistry::builtin() };
    std::vector<float> in = std::vector<float>(kBuffer, 0.0f), outL = in, outR = in;

    Rig()
    {
        engine.prepare(kRate, kBuffer);
        engine.setParallelProcessing(false);
    }

    void run(int buffers)
    {
        const float* inputs[2] = { in.data(), in.data() };
        float* outputs[2] = { outL.data(), outR.data() };
        for (int i = 0; i < buffers; ++i)
            engine.process(inputs, outputs, kBuffer);
    }

    // What it reports once it has settled
    uint32_t latency(double seconds = 0.4)
    {
        run(static_cast<int>(seconds * kRate / kBuffer) + 1);
        CHECK(engine.getParameter(kParamLatencySamples) == static_cast<float>(engine.latency()));
        CHECK(engine.getParameter(kParamLatencyMs) == doctest::Approx(engine.latency() * 1000.0 / kRate));
        return engine.latency();
    }

    void set(int slot, const char* typeId, const std::string& name, float value)
    {
        const BlockDescriptor* type = BlockRegistry::builtin().find(typeId);
        REQUIRE(type != nullptr);
        for (int p = 0; p < type->numParams; ++p)
        {
            const ParamSpec& spec = type->params[static_cast<size_t>(p)];
            if (spec.name == name)
            {
                engine.setParameter(slotParam(slot, p), spec.toNormalized(value));
                return;
            }
        }
        FAIL("no control called " << name);
    }

    // A block of this type in the next slot, its controls at their defaults
    void add(ChainState& chain, const char* typeId, nlohmann::json config = nlohmann::json::object())
    {
        const int slot = static_cast<int>(chain.blocks.size());
        BlockState block;
        block.typeId = typeId;
        block.slot = slot;
        block.config = std::move(config);
        chain.blocks.push_back(block);
        const BlockDescriptor* type = BlockRegistry::builtin().find(typeId);
        REQUIRE(type != nullptr);
        for (int p = 0; p < type->numParams; ++p)
        {
            const ParamSpec& spec = type->params[static_cast<size_t>(p)];
            engine.setParameter(slotParam(slot, p), spec.toNormalized(spec.def));
        }
    }
};

const double ms = kRate / 1000.0;

} // namespace

TEST_CASE("the reported latency follows Retune, once it holds still")
{
    Rig rig;
    CHECK(rig.latency() == 0);
    const int slot = pedalSlot(kRetunePedal);
    rig.set(slot, "retune", "Shift", -2.0f);
    {
        testing::AllocationGuard guard;
        rig.run(4);
        CHECK(guard.count() == 0);
    }
    CHECK(rig.engine.latency() == 0); // not while it may still be turning
    const uint32_t down = rig.latency();
    CHECK(down == static_cast<uint32_t>(std::lround(CapoShifter::attackDelay(kRate, std::exp2(-2.0 / 12.0)))));
    CHECK(down > 1.0 * ms);
    CHECK(down < 4.0 * ms);
    rig.set(slot, "retune", "Shift", 12.0f);
    const uint32_t up = rig.latency();
    CHECK(up > down);

    // a knob that keeps moving changes nothing until it stops
    for (int i = 0; i < 100; ++i)
    {
        rig.set(slot, "retune", "Shift", i % 2 ? -3.0f : 5.0f);
        rig.run(4);
        CHECK(rig.engine.latency() == up);
    }
    rig.set(slot, "retune", "Shift", 12.0f);

    // started again by the host, it's right at once
    rig.engine.prepare(kRate, kBuffer);
    CHECK(rig.engine.latency() == up);

    rig.engine.setParameter(slotBypassParam(slot), 1.0f);
    CHECK(rig.latency() == 0);
    rig.engine.setParameter(slotBypassParam(slot), 0.0f);
    CHECK(rig.latency() == up);
    rig.engine.setParameter(kParamBypass, 1.0f);
    CHECK(rig.latency() == 0);
}

TEST_CASE("a synth's latency is the time to hear a note, unless the guitar plays along")
{
    for (const char* typeId : { "piano", "bass", "chipsynth", "saxophone", "sampler" })
    {
        CAPTURE(typeId);
        Rig rig;
        ChainState chain;
        rig.add(chain, typeId);
        REQUIRE(rig.engine.setChain(chain));
        CHECK(rig.latency() == doctest::Approx(15.0 * ms));
        rig.set(0, typeId, "Mix", 40.0f);
        CHECK(rig.latency() == 0);
        rig.set(0, typeId, "Mix", 100.0f);
        CHECK(rig.latency() == doctest::Approx(15.0 * ms));
    }

    // Lookahead delays everything, and the notes are the nearer to their picks for it
    for (const bool poly : { false, true })
    {
        CAPTURE(poly);
        Rig rig;
        ChainState chain;
        rig.add(chain, "piano", { { "lookahead", 20.0 }, { "poly", poly } });
        REQUIRE(rig.engine.setChain(chain));
        CHECK(rig.latency() > 21.0 * ms);
        CHECK(rig.latency() < 28.0 * ms);
    }
}

TEST_CASE("latencies add up along the chain, but not for synths that track the rig's input")
{
    Rig rig;
    ChainState chain;
    rig.add(chain, "piano");
    rig.add(chain, "chipsynth");
    REQUIRE(rig.engine.setChain(chain));
    CHECK(rig.latency() == doctest::Approx(15.0 * ms));
    rig.set(1, "chipsynth", "Track", 0.0f); // what comes out of the piano
    CHECK(rig.latency() == doctest::Approx(30.0 * ms));

    // Retune is before the rig's input
    rig.set(1, "chipsynth", "Track", 1.0f);
    rig.set(pedalSlot(kRetunePedal), "retune", "Shift", -2.0f);
    CHECK(rig.latency() == doctest::Approx(15.0 * ms + CapoShifter::attackDelay(kRate, std::exp2(-2.0 / 12.0))).epsilon(0.002));
}

TEST_CASE("a split is as late as the branch that's first")
{
    Rig rig;
    ChainState chain;
    rig.add(chain, "piano");
    rig.add(chain, "boost");
    chain.blocks[0].branch = kBranchA;
    chain.blocks[1].branch = kBranchB;
    chain.split = SplitState { 0, 2 };
    REQUIRE(rig.engine.setChain(chain));
    CHECK(rig.latency() == 0);
    rig.engine.setParameter(kParamMergeBalance, -100.0f); // only the piano's
    CHECK(rig.latency() == doctest::Approx(15.0 * ms));
    rig.engine.setParameter(kParamMergeBalance, 100.0f);
    CHECK(rig.latency() == 0);
}

TEST_CASE("the pitch pedals report what comes late, if it's louder than the guitar")
{
    struct Case {
        const char* typeId;
        std::vector<std::pair<const char*, float>> late;
    };
    const std::vector<Case> cases = {
        { "pitch", { { "Dry", 0.0f } } },
        { "polyoctave", { { "Dry", 0.0f } } },
        { "harmonizer", { { "Dry", 0.0f } } },
        { "detune", { { "Mix", 100.0f } } },
        { "chorus", { { "Type", 3.0f } } },
        { "flanger", { { "Mix", 100.0f } } },
    };
    for (const Case& c : cases)
    {
        CAPTURE(c.typeId);
        Rig rig;
        ChainState chain;
        rig.add(chain, c.typeId);
        REQUIRE(rig.engine.setChain(chain));
        CHECK(rig.latency() == 0);
        for (const auto& [name, value] : c.late)
            rig.set(0, c.typeId, name, value);
        CHECK(rig.latency() > 0.5 * ms);
        CHECK(rig.engine.latency() < 10.0 * ms);
    }
}

TEST_CASE("the Whammy's latency is where its treadle is left, not every push")
{
    Rig rig;
    ChainState chain;
    rig.add(chain, "whammy");
    REQUIRE(rig.engine.setChain(chain));
    CHECK(rig.latency() == 0);
    rig.set(0, "whammy", "Position", 100.0f);
    CHECK(rig.latency(1.0) == 0);
    CHECK(rig.latency(1.5) > 2.0 * ms);
    rig.set(0, "whammy", "Position", 0.0f);
    CHECK(rig.latency(1.0) > 2.0 * ms);
    CHECK(rig.latency(1.5) == 0);
}

TEST_CASE("plucked notes come through as late as reported")
{
    // spaced notes, and when each is first heard at a third of its level, in and out
    std::vector<guitar::Note> notes;
    for (int k = 0; k < 10; ++k)
        notes.push_back({ .midi = 45.0 + 2.0 * k, .start = 0.3 + 0.6 * k, .length = 0.4 });
    const std::vector<float> x = guitar::perform(notes, 6.5).signal;
    auto lateness = [&](const std::vector<float>& y) {
        std::vector<double> late;
        for (const guitar::Note& note : notes)
        {
            auto heardAt = [&](const std::vector<float>& s) {
                const auto from = static_cast<size_t>((note.start - 0.005) * kRate), to = from + static_cast<size_t>(0.15 * kRate);
                float peak = 0.0f;
                for (size_t i = from; i < to; ++i)
                    peak = std::max(peak, std::fabs(s[i]));
                size_t i = from;
                while (i < to && std::fabs(s[i]) < 0.33f * peak)
                    ++i;
                return static_cast<double>(i);
            };
            late.push_back(heardAt(y) - heardAt(x));
        }
        std::sort(late.begin(), late.end());
        return late[late.size() / 2];
    };
    struct Case {
        const char* typeId;
        const char* control;
        float value;
        double tolerance; // ms
    };
    for (const Case& c : { Case { "retune", "Shift", -2.0f, 2.0 }, Case { "retune", "Shift", -5.0f, 2.0 }, Case { "retune", "Shift", 12.0f, 2.5 },
                           Case { "pitch", "Dry", 0.0f, 3.0 }, Case { "piano", "Mix", 100.0f, 8.0 }, Case { "xylophone", "Mix", 100.0f, 8.0 } })
    {
        CAPTURE(c.typeId);
        CAPTURE(c.value);
        const BlockDescriptor* type = BlockRegistry::builtin().find(c.typeId);
        REQUIRE(type != nullptr);
        const auto block = testing::createWithDefaults(*type, kRate);
        for (int p = 0; p < type->numParams; ++p)
            if (std::string(type->params[static_cast<size_t>(p)].name) == c.control)
                block->setParam(p, c.value);
        std::vector<float> left = x, right = x;
        for (size_t at = 0; at + 128 <= x.size(); at += 128)
        {
            const float* rig[2] = { x.data() + at, x.data() + at };
            float* io[2] = { left.data() + at, right.data() + at };
            block->setRigInput(rig, 2);
            block->process(io, 2, 128);
        }
        CHECK(std::fabs(lateness(left) - block->lateness(0.0)) / ms < c.tolerance);
    }
}
