// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Sampler: the user's sample, its pitch found, played at each note at its own speed

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"

#include "engine/blocks/SamplerBlock.hpp"
#include "state/AudioFile.hpp"
#include "state/SampleDecoder.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace lunarrig;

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
        dir = std::filesystem::temp_directory_path() / ("lunar-rig-sampler-test-" + std::to_string(++count));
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

std::unique_ptr<Block> sampler(const std::string& path, bool poly = true)
{
    auto block = kSamplerBlockDescriptor.create();
    block->prepare(kRate, 128);
    nlohmann::json config = nlohmann::json::object();
    if (!path.empty())
        config["path"] = path;
    config["poly"] = poly;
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
    for (const bool poly : { true, false }) // (longer than the note and its Release in both)
    {
        CAPTURE(poly);
        auto play = [&](double midi) {
            auto block = sampler(wav.file.string(), poly);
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
}

TEST_CASE("sampler's notes are in tune however far they are from the sample's pitch")
{
    // F4 and a bit: no note is at a tidy ratio of it, as an octave or a fifth is, where any grains join in phase
    const TempWav wav(tone(352.6, 1.0, 44100.0), 44100);
    for (const double midi : { 45.0, 48.0, 52.0, 55.0, 57.0, 60.0, 62.0, 64.0, 67.0, 70.0, 74.0 })
    {
        auto block = sampler(wav.file.string());
        auto x = picked(midi, 0.3, 1.5);
        testing::runBlock(*block, x, 128);
        const size_t from = static_cast<size_t>((soundingSpan(x[0], 1e-3f).first + 0.2) * kRate);
        const double hz = analyzeSample(x[0].data() + from, static_cast<size_t>(0.6 * kRate), kRate);
        CAPTURE(midi);
        CAPTURE(hz);
        CHECK(std::abs(cents(hz, 440.0 * std::exp2((midi - 69.0) / 12.0))) < 6.0);
    }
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

    for (const std::string& path : { std::string(), (wav.dir / "missing.wav").string() })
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

namespace {

// An AIFF (16-bit, big-endian), written by hand: COMM with its 80-bit rate, then SSND
std::string aiff(const std::vector<float>& left, const std::vector<float>& right, uint32_t rate)
{
    auto be = [](std::string& out, uint64_t v, int bytes) {
        for (int i = bytes - 1; i >= 0; --i)
            out.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
    };
    const auto frames = static_cast<uint32_t>(left.size());
    std::string comm = "COMM";
    be(comm, 18, 4);
    be(comm, 2, 2);
    be(comm, frames, 4);
    be(comm, 16, 2);
    int exponent = 0;
    while ((uint64_t { 1 } << (exponent + 1)) <= rate)
        ++exponent;
    be(comm, static_cast<uint64_t>(16383 + exponent), 2);
    be(comm, static_cast<uint64_t>(rate) << (63 - exponent), 8);
    std::string ssnd = "SSND";
    be(ssnd, 8 + frames * 4u, 4);
    be(ssnd, 0, 4);
    be(ssnd, 0, 4);
    for (uint32_t i = 0; i < frames; ++i)
        for (const float v : { left[i], right[i] })
            be(ssnd, static_cast<uint16_t>(static_cast<int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f))), 2);
    std::string file = "FORM";
    be(file, 4 + comm.size() + ssnd.size(), 4);
    return file + "AIFF" + comm + ssnd;
}

std::string fileBytes(const std::string& name)
{
    const std::optional<std::string> bytes = readAudioFile(std::string(LUNAR_RIG_TEST_SAMPLES) + "/" + name);
    REQUIRE(bytes);
    return *bytes;
}

} // namespace

TEST_CASE("sampler reads WAV, AIFF, FLAC (native or in Ogg) and MP3")
{
    const std::vector<float> a3 = tone(220.0, 1.0, 48000.0), silent(a3.size(), 0.0f);
    struct Case {
        std::string name, bytes, format;
        double rate;
    };
    const std::vector<Case> cases = {
        { "WAV 24-bit", encodeWav(a3.data(), a3.data(), a3.size(), 48000, false), "WAV", 48000.0 },
        { "WAV float", encodeWav(a3.data(), a3.data(), a3.size(), 48000, true), "WAV", 48000.0 },
        { "FLAC", encodeFlac(a3.data(), a3.data(), a3.size(), 48000), "FLAC", 48000.0 },
        { "AIFF", aiff(a3, a3, 48000), "AIFF", 48000.0 },
        { "MP3", fileBytes("a3-tone.mp3"), "MP3", 44100.0 },
        { "Ogg FLAC", fileBytes("a3-tone.oga"), "FLAC", 48000.0 },
    };
    for (const Case& c : cases)
    {
        CAPTURE(c.name);
        const std::optional<MonoAudio> audio = decodeAudio(c.bytes, 30.0);
        REQUIRE(audio);
        CHECK(std::string(audio->format) == c.format);
        CHECK(audio->sampleRate == c.rate);
        // a second (an MP3 carries its encoder's padding)
        CHECK(static_cast<double>(audio->pcm.size()) / audio->sampleRate == doctest::Approx(1.0).epsilon(0.06));
        CHECK(std::abs(cents(analyzeSample(audio->pcm.data(), audio->pcm.size(), audio->sampleRate), 220.0)) < 5.0);
    }

    // stereo mixed down to the channels' mean, and at most maxSeconds of it
    const std::string half = encodeWav(a3.data(), silent.data(), a3.size(), 48000, true);
    const std::optional<MonoAudio> mixed = decodeAudio(half, 0.25);
    REQUIRE(mixed);
    CHECK(mixed->channels == 2);
    CHECK(mixed->pcm.size() == 12000);
    CHECK(mixed->pcm[100] == doctest::Approx(0.5f * a3[100]).epsilon(1e-4));
}

TEST_CASE("sampler's decoders take junk and cut files without harm")
{
    CHECK_FALSE(decodeAudio("", 30.0));
    CHECK_FALSE(decodeAudio("RIFF", 30.0));
    CHECK_FALSE(decodeAudio("fLaC\0\0\0\0", 30.0));
    CHECK_FALSE(decodeAudio("OggS this is not a stream", 30.0));
    CHECK_FALSE(decodeAudio(fileBytes("a3-tone.ogg"), 30.0)); // Ogg Vorbis isn't read (stb_vorbis failed fuzzing)
    CHECK_FALSE(decodeAudio("FORM\0\0\0\4AIFF", 30.0));
    std::mt19937 rng(3);
    std::string noise(20000, '\0');
    for (char& c : noise)
        c = static_cast<char>(rng());
    (void)decodeAudio(noise, 30.0); // may find "frames" in noise, as an MP3 decoder will; must not crash
    for (const char* magic : { "RIFF", "fLaC", "OggS", "ID3\3" })
        (void)decodeAudio(magic + noise, 30.0);

    // a file cut short decodes as far as it goes (not the Ogg FLAC: its second of audio is one Ogg page, whose
    // checksum a cut breaks)
    const std::vector<float> a3 = tone(220.0, 1.0, 48000.0);
    for (const std::string& whole : { encodeFlac(a3.data(), a3.data(), a3.size(), 48000), fileBytes("a3-tone.mp3"),
                                      encodeWav(a3.data(), a3.data(), a3.size(), 48000, false) })
    {
        CAPTURE(whole.substr(0, 4));
        const std::optional<MonoAudio> cut = decodeAudio(std::string_view(whole).substr(0, whole.size() * 3 / 4), 30.0);
        REQUIRE(cut);
        const double seconds = static_cast<double>(cut->pcm.size()) / cut->sampleRate;
        CHECK(seconds > 0.3);
        CHECK(seconds < 0.95);
        for (const float v : cut->pcm)
            REQUIRE(std::isfinite(v));
    }
}

TEST_CASE("sampler plays an MP3 sample")
{
    const std::optional<std::string> mp3 = readAudioFile(std::string(LUNAR_RIG_TEST_SAMPLES) + "/a3-tone.mp3");
    REQUIRE(mp3);
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "lunar-rig-sampler-mp3";
    std::filesystem::create_directories(dir);
    const std::filesystem::path file = dir / "a3 tone.mp3";
    std::ofstream(file, std::ios::binary).write(mp3->data(), static_cast<std::streamsize>(mp3->size()));
    const auto sample = loadSamplerSample(file.string());
    REQUIRE(sample);
    CHECK(std::abs(cents(sample->hz, 220.0)) < 5.0);
    auto block = sampler(file.string());
    auto x = picked(64.0, 0.3, 1.5);
    testing::runBlock(*block, x);
    CHECK(testing::rms(x[0], static_cast<size_t>(0.3 * kRate), static_cast<size_t>(0.8 * kRate)) > 0.01);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}
