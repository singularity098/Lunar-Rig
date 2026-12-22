// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/Engine.hpp"
#include "engine/blocks/NamBlock.hpp"

#include "NAM/get_dsp.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
constexpr uint32_t kBuffer = 128;

std::string exampleModel(const char* name)
{
    return std::string(LUNAR_RIG_EXAMPLE_MODELS) + "/" + name;
}

// Processes a 220 Hz sine through the block and returns the output. If `allocations` is given, it receives the
// number of heap allocations made inside process().
std::vector<float> render(Block& block, uint32_t buffers = 40, int* allocations = nullptr)
{
    std::vector<float> out;
    out.reserve(static_cast<size_t>(buffers) * kBuffer); // so only the block's own allocations are counted
    std::vector<float> buf(kBuffer);
    uint32_t t = 0;
    for (uint32_t b = 0; b < buffers; ++b)
    {
        for (uint32_t i = 0; i < kBuffer; ++i, ++t)
            buf[i] = 0.3f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * t / kRate));
        float* io[2] = { buf.data(), buf.data() };
        {
            testing::AllocationGuard guard;
            block.process(io, 1, kBuffer);
            if (allocations)
                *allocations += guard.count();
        }
        out.insert(out.end(), buf.begin(), buf.end());
    }
    return out;
}

float rms(const std::vector<float>& x, size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * x[i];
    return static_cast<float>(std::sqrt(sum / static_cast<double>(x.size() - from)));
}

std::unique_ptr<Block> loadBlock(const std::string& path, double a2Size = 1.0, bool tone = true)
{
    std::unique_ptr<Block> block = kNamBlockDescriptor.create();
    block->prepare(kRate, kBuffer);
    nlohmann::json config = { { "path", path }, { "a2Size", a2Size } };
    if (tone)
        config[kNamToneKey] = true;
    if (!block->configure(config))
        return nullptr;
    for (int p = 0; p < kNamBlockDescriptor.numParams; ++p)
        block->setParam(p, kNamBlockDescriptor.params[p].def);
    return block;
}

} // namespace

TEST_CASE("NAM block loads A1 and A2 models and processes audio without allocating")
{
    for (const char* name : { "wavenet_a1_standard.nam", "A2.nam", "lstm.nam" })
    {
        CAPTURE(name);
        std::unique_ptr<Block> block = loadBlock(exampleModel(name));
        REQUIRE(block);

        int allocations = 0;
        const std::vector<float> out = render(*block, 40, &allocations);
        CHECK(allocations == 0);

        bool finite = true;
        for (float v : out)
            finite &= std::isfinite(v);
        CHECK(finite);
        CHECK(rms(out, out.size() / 2) > 1e-4f);
    }
}

TEST_CASE("NAM block switches an A2 model between Full and Lite")
{
    std::unique_ptr<Block> full = loadBlock(exampleModel("slimmable_wavenet.nam"), 1.0);
    std::unique_ptr<Block> lite = loadBlock(exampleModel("slimmable_wavenet.nam"), 0.0);
    REQUIRE(full);
    REQUIRE(lite);
    const std::vector<float> a = render(*full);
    const std::vector<float> b = render(*lite);
    CHECK(a != b);
}

TEST_CASE("NAM block rejects missing and invalid files")
{
    CHECK_FALSE(loadBlock(exampleModel("does-not-exist.nam")));
    CHECK_FALSE(loadBlock(""));
    CHECK_FALSE(loadBlock(std::string(LUNAR_RIG_EXAMPLE_MODELS) + "/../README.md"));
}

TEST_CASE("NAM block output level follows its parameters")
{
    std::unique_ptr<Block> block = loadBlock(exampleModel("wavenet_a1_standard.nam"));
    REQUIRE(block);
    block->setParam(kNamParamNormalize, 0.0f);
    // long enough for the 20 ms gain smoothing to settle
    const float base = rms(render(*block, 200), 12800);
    block->setParam(kNamParamOutput, -6.0f);
    const float quieter = rms(render(*block, 200), 12800);
    CHECK(20.0f * std::log10(quieter / base) == doctest::Approx(-6.0f).epsilon(0.02));
}

// Settings > Normalized levels: a model's stored loudness (wavenet.nam: -20.0 dB) is brought to the level asked for
TEST_CASE("NAM block normalizes to the level the settings give, and follows a change")
{
    std::unique_ptr<Block> block = loadBlock(exampleModel("wavenet.nam"));
    REQUIRE(block);
    block->setParam(kNamParamNormalize, 0.0f);
    const float raw = rms(render(*block, 200), 12800);
    block->setParam(kNamParamNormalize, 1.0f);
    const float normalized = rms(render(*block, 200), 12800);
    CHECK(20.0f * std::log10(normalized / raw) == doctest::Approx(-18.0f + 20.02f).epsilon(0.02));

    int allocations = 0;
    block->setNormalizeLevels({ -24.0f, 0.0f });
    render(*block, 1, &allocations);
    CHECK(allocations == 0);
    const float quieter = rms(render(*block, 200), 12800);
    CHECK(20.0f * std::log10(quieter / normalized) == doctest::Approx(-6.0f).epsilon(0.02));

    // without Normalize the setting does nothing
    block->setParam(kNamParamNormalize, 0.0f);
    CHECK(rms(render(*block, 200), 12800) == doctest::Approx(raw).epsilon(0.001));
}

TEST_CASE("NAM block tone controls shape the output; blocks from before them stay flat")
{
    for (const bool tone : { true, false })
    {
        CAPTURE(tone);
        std::unique_ptr<Block> block = loadBlock(exampleModel("wavenet_a1_standard.nam"), 1.0, tone);
        REQUIRE(block);
        block->setParam(kNamParamNormalize, 0.0f);
        const float base = rms(render(*block, 200), 12800);
        block->setParam(kNamParamBass, 12.0f); // a shelf at 120 Hz: the model's 220 Hz fundamental rises a little
        int allocations = 0;
        const std::vector<float> out = render(*block, 200, &allocations);
        CHECK(allocations == 0);
        const float boosted = rms(out, 12800);
        if (tone)
            CHECK(20.0f * std::log10(boosted / base) > 0.5f);
        else
            CHECK(boosted == doctest::Approx(base).epsilon(1e-4));
    }
}

TEST_CASE("NAM block in the engine, including through the plugin's state format")
{
    Engine engine;
    engine.prepare(kRate, kBuffer);
    ChainState chain;
    BlockState block;
    block.typeId = "nam";
    block.slot = 0;
    block.config = { { "path", exampleModel("A2.nam") } };
    chain.blocks.push_back(block);
    for (int p = 0; p < kNamBlockDescriptor.numParams; ++p)
        engine.setParameter(slotParam(0, p), kNamBlockDescriptor.params[p].toNormalized(kNamBlockDescriptor.params[p].def));

    const std::optional<ChainState> parsed = ChainState::fromJson(chain.toJson());
    REQUIRE(parsed);
    std::vector<int> failed;
    REQUIRE(engine.setChain(*parsed, nullptr, &failed));
    CHECK(failed.empty());

    std::vector<float> in(kBuffer, 0.0f), out(kBuffer, 0.0f);
    for (uint32_t i = 0; i < kBuffer; ++i)
        in[i] = 0.3f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * i / kRate));
    const float* ins[2] = { in.data(), in.data() };
    float* outs[2] = { out.data(), out.data() };
    float energy = 0.0f;
    {
        testing::AllocationGuard guard;
        for (int b = 0; b < 50; ++b)
        {
            engine.process(ins, outs, kBuffer);
            energy += std::fabs(out[kBuffer / 2]);
        }
        CHECK(guard.count() == 0);
    }
    CHECK(energy > 0.0f);
}

TEST_CASE("two NAM amps in a split, panned hard in stereo mode, each reach only their own side")
{
    // the owner heard no difference between the speakers; each side must be exactly its amp alone
    auto renderChain = [](const ChainState& chain, bool parallel) {
        Engine engine;
        engine.setParallelProcessing(parallel);
        engine.prepare(kRate, kBuffer);
        engine.setParameter(kParamInputMode, 1.0f);
        engine.setParameter(kParamLimiter, 0.0f);
        engine.setParameter(kParamMergePanA, -100.0f);
        engine.setParameter(kParamMergePanB, 100.0f);
        for (int slot = 0; slot < 2; ++slot)
            for (int p = 0; p < kNamBlockDescriptor.numParams; ++p)
                engine.setParameter(slotParam(slot, p),
                                    kNamBlockDescriptor.params[p].toNormalized(kNamBlockDescriptor.params[p].def));
        REQUIRE(engine.setChain(chain));

        std::vector<float> in(kBuffer), left, right, outL(kBuffer), outR(kBuffer);
        uint32_t t = 0;
        for (int b = 0; b < 100; ++b)
        {
            for (uint32_t i = 0; i < kBuffer; ++i, ++t)
                in[i] = 0.3f * static_cast<float>(std::sin(2.0 * M_PI * 110.0 * t / kRate));
            const float* ins[2] = { in.data(), in.data() };
            float* outs[2] = { outL.data(), outR.data() };
            engine.process(ins, outs, kBuffer);
            left.insert(left.end(), outL.begin(), outL.end());
            right.insert(right.end(), outR.begin(), outR.end());
        }
        return std::pair { left, right };
    };
    auto amp = [](int slot, const char* model, int branch) {
        BlockState block;
        block.typeId = "nam";
        block.slot = slot;
        block.branch = branch;
        block.config = { { "path", exampleModel(model) }, { "tone", true } };
        return block;
    };

    ChainState split;
    split.blocks = { amp(0, "lstm.nam", kBranchA), amp(1, "wavenet.nam", kBranchB) };
    split.split = SplitState { 0, 2 };
    ChainState onlyA, onlyB;
    onlyA.blocks = { amp(0, "lstm.nam", kBranchA) };
    onlyB.blocks = { amp(1, "wavenet.nam", kBranchA) };

    for (const bool parallel : { false, true })
    {
        CAPTURE(parallel);
        const auto [left, right] = renderChain(split, parallel);
        const auto [aLeft, aRight] = renderChain(onlyA, parallel);
        const auto [bLeft, bRight] = renderChain(onlyB, parallel);
        const size_t from = left.size() / 2;
        std::vector<float> diffA(left.size()), diffB(right.size()), sides(left.size());
        for (size_t i = 0; i < left.size(); ++i)
        {
            diffA[i] = left[i] - aLeft[i];
            diffB[i] = right[i] - bRight[i];
            sides[i] = left[i] - right[i];
        }
        CHECK(rms(left, from) > 1e-3f);
        CHECK(rms(right, from) > 1e-3f);
        CHECK(rms(diffA, from) < 1e-4f); // the merge gains settle smoothly
        CHECK(rms(diffB, from) < 1e-4f);
        CHECK(rms(sides, from) > 1e-3f);
    }
}

TEST_CASE("NAM block removes DC from the model output")
{
    std::unique_ptr<Block> block = loadBlock(exampleModel("wavenet_a1_standard.nam"));
    REQUIRE(block);
    std::vector<float> silence(kBuffer, 0.0f);
    float* io[2] = { silence.data(), silence.data() };
    for (int b = 0; b < 2000; ++b) // ~5 s
    {
        std::fill(silence.begin(), silence.end(), 0.0f);
        block->process(io, 1, kBuffer);
    }
    double mean = 0.0;
    for (float v : silence)
        mean += v;
    CHECK(std::fabs(mean / kBuffer) < 1e-4);
}

TEST_CASE("a model file with fewer weights than its config needs fails to load instead of reading past them")
{
    // patches/nam/: NAM Core's loaders read weights unchecked; a short file read past the end of the vector
    for (const char* name : { "lstm.nam", "wavenet.nam", "slimmable_wavenet.nam" })
    {
        CAPTURE(name);
        std::ifstream in(exampleModel(name));
        nlohmann::json config = nlohmann::json::parse(in);
        auto& weights = config.at("weights");
        REQUIRE(weights.size() > 2);
        for (const size_t keep : { weights.size() / 2, weights.size() - 1, size_t(0) })
        {
            CAPTURE(keep);
            nlohmann::json shorter = config;
            shorter["weights"] = nlohmann::json(std::vector<float>(weights.begin(), weights.begin() + keep));
            CHECK_THROWS_AS(nam::get_dsp(shorter), std::runtime_error);
        }
    }
}

TEST_CASE("a model config with a missing key or impossible sizes fails to load instead of reading out of bounds")
{
    // patches/nam/: NAM Core read required keys with operator[] on a const json (undefined for a missing key), and
    // trusted the LSTM's sizes (no layers read layer -1)
    std::ifstream in(exampleModel("lstm.nam"));
    const nlohmann::json lstm = nlohmann::json::parse(in);
    for (const char* key : { "num_layers", "input_size", "hidden_size" })
    {
        CAPTURE(key);
        nlohmann::json missing = lstm;
        missing["config"].erase(key);
        CHECK_THROWS(nam::get_dsp(missing));
        for (const int size : { 0, -1 })
        {
            nlohmann::json bad = lstm;
            bad["config"][key] = size;
            CHECK_THROWS(nam::get_dsp(bad));
        }
    }
    nlohmann::json noVersion = lstm;
    noVersion.erase("version");
    CHECK_THROWS(nam::get_dsp(noVersion));
    CHECK_NOTHROW(nam::get_dsp(lstm));
}

TEST_CASE("every NAM Core example model still loads with our patches")
{
    // patches/nam/ refuses impossible configs; none of NAM Core's own models may be among them
    int loaded = 0;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_EXAMPLE_MODELS))
    {
        if (entry.path().extension() != ".nam")
            continue;
        CAPTURE(entry.path().filename().string());
        CHECK_NOTHROW(CHECK(nam::get_dsp(entry.path()) != nullptr));
        ++loaded;
    }
    CHECK(loaded >= 9);
}

TEST_CASE("a WaveNet whose layer arrays don't fit together fails to load instead of reading out of bounds")
{
    // patches/nam/: the arrays' sizes must chain (matrix products are unchecked in release builds)
    std::ifstream in(exampleModel("wavenet.nam"));
    const nlohmann::json wavenet = nlohmann::json::parse(in);
    REQUIRE(wavenet["config"]["layers"].size() >= 2);
    const std::vector<std::pair<int, const char*>> changes = {
        { 0, "input_size" }, { 1, "input_size" }, { 0, "condition_size" }, { 0, "head_size" }, { 1, "channels" }
    };
    for (const auto& [array, key] : changes)
    {
        CAPTURE(array);
        CAPTURE(key);
        for (const int delta : { 1, -100 })
        {
            nlohmann::json bad = wavenet;
            auto& value = bad["config"]["layers"][array][key];
            value = value.get<int>() + delta;
            CHECK_THROWS(nam::get_dsp(bad));
        }
    }
    CHECK_NOTHROW(nam::get_dsp(wavenet));
}

namespace {

// A 220 Hz sine through a NAM block prepared at `rate`, `seconds` long
std::vector<float> renderAt(Block& block, double rate, double seconds, uint32_t buffer, int* allocations = nullptr)
{
    const auto total = static_cast<size_t>(seconds * rate);
    std::vector<float> out(total);
    std::vector<float> buf(buffer);
    for (size_t at = 0; at < total; at += buffer)
    {
        const auto n = static_cast<uint32_t>(std::min<size_t>(buffer, total - at));
        for (uint32_t i = 0; i < n; ++i)
            buf[i] = 0.3f * static_cast<float>(std::sin(2.0 * M_PI * 220.0 * static_cast<double>(at + i) / rate));
        float* io[2] = { buf.data(), buf.data() };
        testing::AllocationGuard guard;
        block.process(io, 1, n);
        if (allocations)
            *allocations += guard.count();
        std::copy(buf.begin(), buf.begin() + n, out.begin() + static_cast<std::ptrdiff_t>(at));
    }
    return out;
}

std::unique_ptr<Block> loadBlockAt(const std::string& path, double rate, uint32_t buffer)
{
    std::unique_ptr<Block> block = kNamBlockDescriptor.create();
    block->prepare(rate, buffer);
    if (!block->configure({ { "path", path }, { "a2Size", 1.0 }, { kNamToneKey, true } }))
        return nullptr;
    for (int p = 0; p < kNamBlockDescriptor.numParams; ++p)
        block->setParam(p, kNamBlockDescriptor.params[p].def);
    return block;
}

} // namespace

TEST_CASE("NAM block runs a model at the rate it was trained at, whatever the host's, and reports the latency")
{
    for (const char* name : { "wavenet_a2_feature_test.nam", "A2.nam", "lstm.nam" })
    {
        CAPTURE(name);
        // at the model's own rate (48 kHz) there's nothing to convert
        std::unique_ptr<Block> native = loadBlockAt(exampleModel(name), 48000.0, kBuffer);
        REQUIRE(native);
        CHECK(native->latency() == 0);
        const std::vector<float> ref = renderAt(*native, 48000.0, 1.0, kBuffer);

        // at 96 kHz the block sounds as it does at 48 kHz, a little later
        std::unique_ptr<Block> block = loadBlockAt(exampleModel(name), 96000.0, 256);
        REQUIRE(block);
        const uint32_t latency = block->latency();
        CHECK(latency > 0);
        CHECK(latency <= 60); // about 0.6 ms
        int allocations = 0;
        const std::vector<float> out = renderAt(*block, 96000.0, 1.0, 256, &allocations);
        CHECK(allocations == 0);

        double signal = 0.0, error = 0.0;
        for (size_t i = 24000; i < ref.size() && 2 * i + latency < out.size(); ++i)
        {
            const double a = ref[i], b = out[2 * i + latency];
            signal += a * a;
            error += (a - b) * (a - b);
        }
        REQUIRE(signal > 0.0);
        const double errorDb = 10.0 * std::log10(error / signal);
        MESSAGE("error against 48 kHz: " << errorDb << " dB");
        CHECK(errorDb < -30.0);
    }
}

TEST_CASE("NAM block's conversion follows the host's rate when it changes, and the engine reports its latency")
{
    std::unique_ptr<Block> block = loadBlockAt(exampleModel("A2.nam"), 48000.0, kBuffer);
    REQUIRE(block);
    CHECK(block->latency() == 0);
    block->prepare(44100.0, 512);
    CHECK(block->latency() > 0);
    int allocations = 0;
    std::vector<float> out = renderAt(*block, 44100.0, 0.5, 512, &allocations);
    CHECK(allocations == 0);
    CHECK(rms(out, out.size() / 2) > 1e-4f);
    block->prepare(48000.0, 64);
    CHECK(block->latency() == 0);
    out = renderAt(*block, 48000.0, 0.2, 64);
    CHECK(rms(out, out.size() / 2) > 1e-4f);

    // a model that doesn't say its rate runs at the host's
    std::unique_ptr<Block> unknown = loadBlockAt(exampleModel("wavenet_a1_standard.nam"), 96000.0, kBuffer);
    REQUIRE(unknown);
    CHECK(unknown->latency() == 0);
}

TEST_CASE("a NAM block converting rates in the engine: the host is told its latency")
{
    Engine engine;
    engine.prepare(96000.0, 256);
    ChainState chain;
    BlockState block;
    block.typeId = "nam";
    block.slot = 0;
    block.config = { { "path", exampleModel("A2.nam") } };
    chain.blocks.push_back(block);
    REQUIRE(engine.setChain(chain));
    std::vector<float> in(256, 0.0f), out(256, 0.0f);
    const float* ins[2] = { in.data(), in.data() };
    float* outs[2] = { out.data(), out.data() };
    for (int b = 0; b < 4; ++b)
        engine.process(ins, outs, 256);
    const uint32_t latency = engine.latency();
    CHECK(latency > 0);
    CHECK(latency <= 60);

    engine.prepare(48000.0, 256); // the host switches to the model's rate
    CHECK(engine.latency() == 0);
}
