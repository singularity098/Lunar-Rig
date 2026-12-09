// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Sampler: the user's sample, its pitch found, played at each note at its own speed

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"

#include "engine/blocks/SamplerBlock.hpp"
#include "state/AudioFile.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <vector>

using namespace xythos;

namespace {

constexpr double kRate = 48000.0;

// A plucked tone: three harmonics, decaying, `seconds` long at `rate`
std::vector<float> tone(double hz, double seconds, double rate)
{
    std::vector<float> x(static_cast<size_t>(seconds * rate));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = static_cast<double>(i) / rate, w = 2.0 * M_PI * hz * t;
        const double env = std::exp(-1.5 * t) * std::min(1.0, t / 0.003);
        x[i] = static_cast<float>(0.5 * env * (std::sin(w) + 0.5 * std::sin(2.0 * w) + 0.25 * std::sin(3.0 * w)));
    }
    return x;
}

// A WAV in its own temporary folder, removed with it
struct TempWav {
    std::filesystem::path dir, file;
    TempWav(const std::vector<float>& pcm, uint32_t rate, const std::string& name = "sample.wav")
    {
        static int count = 0;
        dir = std::filesystem::temp_directory_path() / ("xythos-sampler-test-" + std::to_string(++count));
        std::filesystem::create_directories(dir);
        file = dir / name;
        const std::string bytes = encodeWav(pcm.data(), pcm.data(), pcm.size(), rate, false);
        std::ofstream(file, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    ~TempWav()
    {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

std::unique_ptr<Block> sampler(const std::string& path, bool poly = false)
{
    auto block = kSamplerBlockDescriptor.create();
    block->prepare(kRate, 128);
    nlohmann::json config = nlohmann::json::object();
    if (!path.empty())
        config["path"] = path;
    if (poly)
        config["poly"] = true;
    block->configure(config);
    for (int p = 0; p < kSamplerBlockDescriptor.numParams; ++p)
        block->setParam(p, kSamplerBlockDescriptor.params[p].def);
    return block;
}

// One picked note on the synthetic guitar, muted after `seconds`
std::vector<std::vector<float>> picked(double midi, double seconds, double total)
{
    guitar::Note note;
    note.midi = midi;
    note.start = 0.05;
    note.length = seconds;
    note.string = 2;
    const guitar::Performance p = guitar::perform({ note }, total, { 0.0f, 0.0f });
    return { p.signal };
}

std::pair<double, double> soundingSpan(const std::vector<float>& x, float floor)
{
    size_t first = x.size(), last = 0;
    for (size_t i = 0; i < x.size(); ++i)
        if (std::abs(x[i]) > floor)
        {
            first = std::min(first, i);
            last = i;
        }
    return first < x.size() ? std::make_pair(first / kRate, last / kRate) : std::make_pair(0.0, 0.0);
}

double cents(double hz, double reference) { return 1200.0 * std::log2(hz / reference); }

} // namespace

TEST_CASE("sampler finds a sample's pitch, and none in noise")
{
    for (const double hz : { 41.2, 110.0, 220.0, 659.3 })
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            CAPTURE(hz);
            CAPTURE(rate);
            const std::vector<float> x = tone(hz, 1.5, rate);
            CHECK(std::abs(cents(analyzeSample(x.data(), x.size(), rate), hz)) < 3.0);
        }
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> uniform(-0.5f, 0.5f);
    std::vector<float> noise(48000);
    for (float& v : noise)
        v = uniform(rng);
    CHECK(analyzeSample(noise.data(), noise.size(), 48000.0) == 0.0);
    CHECK(analyzeSample(nullptr, 0, 48000.0) == 0.0);
    CHECK(noteName(110.0) == "A2");
    CHECK(noteName(261.63) == "C4");
}

TEST_CASE("sampler loads a WAV once, and rejects what isn't one")
{
    const TempWav wav(tone(220.0, 1.0, 44100.0), 44100);
    const auto sample = loadSamplerSample(wav.file.string());
    REQUIRE(sample);
    CHECK(sample->sampleRate == 44100.0);
    CHECK(sample->seconds == doctest::Approx(1.0).epsilon(0.01));
    CHECK(std::abs(cents(sample->hz, 220.0)) < 3.0);
    CHECK(loadSamplerSample(wav.file.string()) == sample); // one copy while it's held

    CHECK_FALSE(loadSamplerSample((wav.dir / "missing.wav").string()));
    const std::filesystem::path junk = wav.dir / "junk.wav";
    std::ofstream(junk, std::ios::binary) << "RIFF not really a wave file at all";
    CHECK_FALSE(loadSamplerSample(junk.string()));
}

TEST_CASE("sampler plays the sample at the note, its length unchanged")
{
    const TempWav wav(tone(220.0, 1.0, 44100.0), 44100); // A3, a second long, at another rate than the host's
    struct Played {
        double start, end, hz;
    };
    auto play = [&](double midi) {
        auto block = sampler(wav.file.string());
        auto x = picked(midi, 0.3, 2.0);
        int allocations = 0;
        testing::runBlock(*block, x, 128, &allocations);
        CHECK(allocations == 0);
        const auto [start, end] = soundingSpan(x[0], 1e-3f);
        const size_t from = static_cast<size_t>((start + 0.4) * kRate);
        return Played { start, end, analyzeSample(x[0].data() + from, static_cast<size_t>(0.4 * kRate), kRate) };
    };
    const Played same = play(57.0), fifth = play(64.0), down = play(45.0);
    CAPTURE(same.end - same.start);
    CAPTURE(fifth.end - fifth.start);
    CAPTURE(down.end - down.start);
    CHECK(std::abs(cents(same.hz, 220.0)) < 10.0);
    CHECK(std::abs(cents(fifth.hz, 329.63)) < 10.0);
    CHECK(std::abs(cents(down.hz, 110.0)) < 10.0);
    // a second, whatever the note: not sped up or slowed down
    CHECK(same.end - same.start == doctest::Approx(1.0).epsilon(0.05));
    CHECK(fifth.end - fifth.start == doctest::Approx(1.0).epsilon(0.05));
    CHECK(down.end - down.start == doctest::Approx(1.0).epsilon(0.05));
}

TEST_CASE("sampler: Tune corrects the found pitch, and without a sample it's silent")
{
    const TempWav wav(tone(220.0, 1.0, 48000.0), 48000);
    auto block = sampler(wav.file.string());
    block->setParam(kSamplerParamTune, 12.0f); // taken as A4: an A3 plays it an octave down
    auto x = picked(57.0, 0.3, 1.5);
    testing::runBlock(*block, x);
    const auto [start, end] = soundingSpan(x[0], 1e-3f);
    REQUIRE(end > start + 0.5);
    const size_t from = static_cast<size_t>((start + 0.3) * kRate);
    CHECK(std::abs(cents(analyzeSample(x[0].data() + from, static_cast<size_t>(0.4 * kRate), kRate), 110.0)) < 10.0);

    for (const std::string path : { std::string(), (wav.dir / "missing.wav").string() })
    {
        auto none = sampler(path);
        auto y = picked(57.0, 0.3, 1.0);
        int allocations = 0;
        testing::runBlock(*none, y, 128, &allocations);
        CHECK(allocations == 0);
        CHECK(testing::rms(y[0], 0, y[0].size()) == 0.0);
    }
}

TEST_CASE("sampler in Poly: each note of a chord plays the sample")
{
    const TempWav wav(tone(220.0, 1.0, 48000.0), 48000);
    auto block = sampler(wav.file.string(), true);
    guitar::Note low, high;
    low.midi = 45.0;
    low.string = 5;
    high.midi = 57.0;
    high.string = 3;
    low.start = high.start = 0.05;
    low.length = high.length = 0.6;
    auto x = std::vector<std::vector<float>> { guitar::perform({ low, high }, 2.0, { 0.0f, 0.0f }).signal };
    testing::runBlock(*block, x);
    CHECK(testing::rms(x[0], static_cast<size_t>(0.4 * kRate), static_cast<size_t>(0.8 * kRate)) > 0.01);
}
