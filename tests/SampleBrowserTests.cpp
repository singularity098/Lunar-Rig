// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Sampler's sample browser: folders, zips and MPC expansions (.xpn) listed a level at a time, and a picked sample
// heard at once (its audition stamp)

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/SamplerBlock.hpp"
#include "state/AudioFile.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"
#include "state/SampleBrowser.hpp"

#include <miniz.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace lunarrig;
namespace fs = std::filesystem;

namespace {

std::string wavBytes(double hz, double seconds)
{
    std::vector<float> pcm(static_cast<size_t>(seconds * 48000.0));
    for (size_t i = 0; i < pcm.size(); ++i)
        pcm[i] = static_cast<float>(0.5 * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / 48000.0));
    return encodeWav(pcm.data(), pcm.data(), pcm.size(), 48000, false);
}

void writeFile(const fs::path& path, const std::string& bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

void writeZip(const fs::path& path, const std::vector<std::pair<std::string, std::string>>& files)
{
    fs::create_directories(path.parent_path());
    mz_zip_archive zip {};
    REQUIRE(mz_zip_writer_init_file(&zip, pathToUtf8(path).c_str(), 0));
    for (const auto& [name, data] : files)
        REQUIRE(mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION));
    REQUIRE(mz_zip_writer_finalize_archive(&zip));
    mz_zip_writer_end(&zip);
}

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int count = 0;
        path = fs::temp_directory_path() / ("lunar-rig-browser-test-" + std::to_string(++count));
        fs::remove_all(path);
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

std::vector<std::string> names(const std::vector<SampleBrowserItem>& items)
{
    std::vector<std::string> out;
    for (const SampleBrowserItem& item : items)
        out.push_back(item.name);
    return out;
}

} // namespace

TEST_CASE("sample browser: natural order, and which files it shows")
{
    CHECK(naturalLess("Kick 2", "Kick 10"));
    CHECK(naturalLess("kick 02", "Kick 3"));
    CHECK_FALSE(naturalLess("Snare", "kick"));
    CHECK(naturalLess("a", "a1"));
    CHECK(isSampleFileName("Kick.WAV"));
    CHECK(isSampleFileName("pad.aiff"));
    CHECK(isSampleFileName("x.flac"));
    CHECK(isSampleFileName("x.mp3"));
    CHECK_FALSE(isSampleFileName("Program.xpm"));
    CHECK_FALSE(isSampleFileName(".wav"));
    CHECK(isSampleArchiveName("Drums.xpn"));
    CHECK(isSampleArchiveName("pack.ZIP"));
    CHECK_FALSE(isSampleArchiveName("pack.rar"));
}

TEST_CASE("sample browser lists a folder: folders and archives first, then samples")
{
    TempDir dir;
    const std::string wav = wavBytes(220.0, 0.2);
    writeFile(dir.path / "Kick 10.wav", wav);
    writeFile(dir.path / "Kick 2.wav", wav);
    writeFile(dir.path / ".hidden.wav", wav);
    writeFile(dir.path / "notes.txt", "hi");
    writeFile(dir.path / "Snares" / "Snare 1.flac", "x");
    writeZip(dir.path / "Pack.xpn", { { "Samples/Hat.wav", wav } });
    const std::string root = pathToUtf8(dir.path);

    const auto items = listSampleLocation(root);
    REQUIRE(items);
    CHECK(names(*items) == std::vector<std::string> { "Pack.xpn", "Snares", "Kick 2.wav", "Kick 10.wav" });
    CHECK((*items)[0].kind == SampleBrowserItem::Kind::Archive);
    CHECK((*items)[0].location == pathToUtf8(dir.path / "Pack.xpn") + "!/");
    CHECK((*items)[1].kind == SampleBrowserItem::Kind::Folder);
    CHECK((*items)[2].location == pathToUtf8(dir.path / "Kick 2.wav"));

    // a trailing slash means the same folder; one that isn't there can't be listed
    CHECK(listSampleLocation(root + "/"));
    CHECK_FALSE(listSampleLocation(pathToUtf8(dir.path / "gone")));
    CHECK(sampleLocationTitle(root) == pathToUtf8(dir.path.filename()));
}

TEST_CASE("sample browser opens zips and MPC expansions a level at a time")
{
    TempDir dir;
    const std::string wav = wavBytes(220.0, 0.2);
    const fs::path xpn = dir.path / "Drums.xpn";
    writeZip(xpn, { { "Expansion.xml", "<expansion/>" },
                    { "Drums.xpm", "<program/>" },
                    { "Preview.mp3", "x" },
                    { "Samples/Kicks/Kick 1.wav", wav },
                    { "Samples/Kicks/Kick 12.wav", wav },
                    { "Samples/Kicks/Kick 3.wav", wav },
                    { "Samples/Snare.wav", wav },
                    { "__MACOSX/Samples/._Snare.wav", "junk" },
                    { "Samples/._Snare.wav", "junk" },
                    { "Inner.zip", "x" } });
    const std::string top = pathToUtf8(xpn) + "!/";

    // a path to the archive opens its top
    CHECK(normalizeSampleLocation(pathToUtf8(xpn)) == top);
    const auto atTop = listSampleLocation(pathToUtf8(xpn));
    REQUIRE(atTop);
    CHECK(names(*atTop) == std::vector<std::string> { "Samples", "Preview.mp3" }); // no archives in archives
    CHECK((*atTop)[0].location == top + "Samples");

    const auto samples = listSampleLocation(top + "Samples");
    REQUIRE(samples);
    CHECK(names(*samples) == std::vector<std::string> { "Kicks", "Snare.wav" });
    CHECK((*samples)[1].location == top + "Samples/Snare.wav");

    const auto kicks = listSampleLocation(top + "Samples/Kicks/");
    REQUIRE(kicks);
    CHECK(names(*kicks) == std::vector<std::string> { "Kick 1.wav", "Kick 3.wav", "Kick 12.wav" });
    CHECK(sampleLocationTitle(top + "Samples/Kicks") == "Drums.xpn › Samples › Kicks");

    // up: inside, out to the top, out to the folder holding it
    CHECK(parentSampleLocation(top + "Samples/Kicks") == top + "Samples");
    CHECK(parentSampleLocation(top + "Samples") == top);
    CHECK(parentSampleLocation(top) == pathToUtf8(dir.path));
    CHECK(sampleLocationOf(top + "Samples/Kicks/Kick 3.wav") == top + "Samples/Kicks");
    CHECK(sampleLocationOf(top + "Preview.mp3") == top);

    // stepping through the samples beside one, wrapping round
    CHECK(stepSample(top + "Samples/Kicks/Kick 1.wav", 1) == top + "Samples/Kicks/Kick 3.wav");
    CHECK(stepSample(top + "Samples/Kicks/Kick 1.wav", -1) == top + "Samples/Kicks/Kick 12.wav");
    CHECK_FALSE(stepSample(top + "Samples/Snare.wav", 1)); // the only one there

    // a sample in it loads as it is
    const auto sample = loadSamplerSample(top + "Samples/Kicks/Kick 3.wav");
    REQUIRE(sample);
    CHECK(sample->pcm.size() > 1000);

    // something that isn't a zip
    writeFile(dir.path / "Broken.xpn", "not a zip");
    CHECK_FALSE(listSampleLocation(pathToUtf8(dir.path / "Broken.xpn")));
}

TEST_CASE("the Sampler's built-in sounds: listed, stepped through, and every one loads; the Nyan's note is found")
{
    const std::string location(kBuiltinSounds);
    const auto items = listSampleLocation(location);
    REQUIRE(items.has_value());
    // never rename or remove one that has shipped: projects point at them by name
    for (const char* name : { "Burp", "Cat", "Cat 2", "Clown Horn", "Cow", "Dog", "Duck", "Goat", "Jaw Harp", "Kazoo", "Kitten",
                              "Mouth Pop", "Nya", "Nyan", "Puppy", "Rooster", "Rubber Chicken", "Squeaky Toy" })
    {
        CAPTURE(std::string(name));
        const auto it = std::find_if(items->begin(), items->end(), [&](const SampleBrowserItem& item) { return item.name == name; });
        REQUIRE(it != items->end());
        CHECK(it->location == location + "/" + name + ".flac");
        CHECK(libraryFileExists(it->location));
        CHECK(sampleLocationOf(it->location) == location);
        const auto sample = loadSamplerSample(it->location);
        REQUIRE(sample != nullptr);
        CHECK(sample->seconds > 0.1);
        CHECK(sample->seconds < 3.0);
    }
    CHECK(loadSamplerSample(location + "/Nyan.flac")->hz == doctest::Approx(353.0).epsilon(0.03));
    CHECK(stepSample(location + "/Nya.flac", 1) == location + "/Nyan.flac");
    CHECK(parentSampleLocation(location) == location);
    // only ours
    CHECK_FALSE(libraryFileExists(location + "/../Nyan.flac"));
    CHECK_FALSE(libraryFileExists(location));
    CHECK_FALSE(materializeLibraryFile(location + "/None.flac").has_value());
    CHECK_FALSE(libraryFileExists("builtin:/SoundsNyan.flac"));
}

TEST_CASE("sampler plays a sample just picked once, and stays quiet for an old pick")
{
    TempDir dir;
    const fs::path file = dir.path / "tone.wav";
    writeFile(file, wavBytes(220.0, 0.3));

    const auto run = [&](long long stamp) {
        auto block = kSamplerBlockDescriptor.create();
        block->prepare(48000.0, 256);
        block->configure({ { "path", pathToUtf8(file) }, { kSamplerAuditionKey, stamp } });
        for (int p = 0; p < kSamplerBlockDescriptor.numParams; ++p)
            block->setParam(p, kSamplerBlockDescriptor.params[p].def);
        // silence in, a second of it
        std::vector<float> left(256), right(256);
        float* io[] = { left.data(), right.data() };
        float peak = 0.0f, lastPeak = 0.0f;
        for (int b = 0; b < 200; ++b)
        {
            std::fill(left.begin(), left.end(), 0.0f);
            std::fill(right.begin(), right.end(), 0.0f);
            {
                testing::AllocationGuard guard;
                block->process(io, 2, 256);
                REQUIRE(guard.count() == 0);
            }
            for (float v : left)
            {
                REQUIRE(std::isfinite(v));
                peak = std::max(peak, std::fabs(v));
                if (b >= 150)
                    lastPeak = std::max(lastPeak, std::fabs(v));
            }
        }
        return std::make_pair(peak, lastPeak);
    };

    const auto [fresh, freshTail] = run(samplerAuditionStamp());
    CHECK(fresh > 0.2f);
    CHECK(freshTail == 0.0f); // once: 0.3 s, then quiet
    CHECK(run(samplerAuditionStamp() - 60000).first == 0.0f);
    CHECK(run(samplerAuditionStamp() + 60000).first == 0.0f);
}
