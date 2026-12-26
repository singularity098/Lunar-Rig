// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/blocks/NamBlock.hpp"
#include "state/ChainMigration.hpp"
#include "state/BuiltinNams.hpp"
#include "state/ChainState.hpp"
#include "state/Library.hpp"
#include "state/LibraryScanner.hpp"
#include "state/Paths.hpp"
#include "state/Preset.hpp"
#include "state/UserImages.hpp"
#include "ui/FileLooks.hpp"

#include <miniz.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

using namespace lunarrig;
namespace fs = std::filesystem;

namespace {

void writeText(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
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

const std::string kAmpA = R"({"version": "0.5.0", "metadata": {"gear_make": "Fender", "gear_model": "Deluxe",
                              "gear_type": "amp"}})";
const std::string kAmpB = R"({"version": "0.5.0", "metadata": {"name": "Pedal B", "gear_type": "pedal"}})";
const std::string kAmpC = R"({"version": "0.5.0"})";

// A library folder with a plain file, a file and an image (ignored) in a subfolder, and a zip with a file, an image
// and an IR
struct LibraryFixture {
    fs::path root = fs::temp_directory_path() / "lunar-rig-test-library";

    LibraryFixture()
    {
        fs::remove_all(root);
        testing::setEnv("LUNAR_RIG_CACHE_DIR", pathToUtf8(root / "cache"));
        writeText(root / "lib" / "A Amp.nam", kAmpA);
        writeText(root / "lib" / "sub" / "b.nam", kAmpB);
        writeText(root / "lib" / "sub" / "b.png", "png");
        writeText(root / "lib" / "notes.txt", "not a model");
        writeZip(root / "lib" / "Pack.zip", {
            { "Amps/c.nam", kAmpC },
            { "Amps/c.jpg", "jpg" },
            { "cab.wav", "RIFF" },
            { "__MACOSX/Amps/._c.nam", "junk" },
        });
    }
};

} // namespace

TEST_CASE("archive paths")
{
    CHECK_FALSE(splitArchivePath("/a/b.nam"));
    const auto split = splitArchivePath("/a/Pack.zip!/x/y.nam");
    REQUIRE(split);
    CHECK(split->archive == "/a/Pack.zip");
    CHECK(split->entry == "x/y.nam");
}

TEST_CASE("library scan finds files in folders and zips, with hashes and info")
{
    LibraryFixture fixture;
    const fs::path lib = fixture.root / "lib";
    LibraryIndex index;
    const std::vector<LibraryEntry> nam = scanLibrary(lib, LibraryKind::Nam, index);
    REQUIRE(nam.size() == 3);

    CHECK(nam[0].name == "A Amp");
    CHECK(nam[0].folder == "");
    CHECK(nam[0].hash == hashBytes(kAmpA));
    CHECK(nam[0].info == "Fender Deluxe");
    CHECK(nam[0].gearType == "amp");

    CHECK(nam[1].name == "c");
    CHECK(nam[1].folder == "Pack/Amps");
    CHECK(nam[1].path == pathToUtf8(lib / "Pack.zip") + "!/Amps/c.nam");
    CHECK(nam[1].hash == hashBytes(kAmpC));

    CHECK(nam[2].name == "b");
    CHECK(nam[2].folder == "sub");
    CHECK(nam[2].info == "Pedal B");
    CHECK(nam[2].gearType == "pedal");

    LibraryIndex irIndex;
    const std::vector<LibraryEntry> ir = scanLibrary(lib, LibraryKind::Ir, irIndex);
    REQUIRE(ir.size() == 1);
    CHECK(ir[0].name == "cab");
    CHECK(ir[0].folder == "Pack");
}

TEST_CASE("library scan follows linked folders, each folder once")
{
    LibraryFixture fixture;
    const fs::path lib = fixture.root / "lib", elsewhere = fixture.root / "elsewhere";
    writeText(elsewhere / "d.nam", kAmpA);
    writeText(elsewhere / "deep" / "e.nam", kAmpB);
    std::error_code ec;
    fs::create_directory_symlink(elsewhere, lib / "Linked", ec);
    if (ec)
        return; // (Windows, without the right to make links)
    fs::create_directory_symlink(elsewhere, lib / "sub" / "Again");       // the same folder twice
    fs::create_directory_symlink(elsewhere / "deep", lib / "Part");       // a folder in one that's linked too
    fs::create_directory_symlink(lib / "sub", elsewhere / "Back");        // back into the library
    fs::create_directory_symlink(elsewhere, elsewhere / "deep" / "Loop"); // round in a circle
    fs::create_directory_symlink(fixture.root, lib / "Up");               // the folder the library is in
    fs::create_directory_symlink(fixture.root / "gone", lib / "Broken");

    LibraryIndex index;
    for (const fs::path& root : { lib, lib / "" })
    {
        const std::vector<LibraryEntry> nam = scanLibrary(root, LibraryKind::Nam, index);
        REQUIRE(nam.size() == 5);
        CHECK(nam[0].name == "A Amp");
        CHECK(nam[1].folder == "Linked"); // under the link's name, at the link's path
        CHECK(nam[1].name == "d");
        CHECK(pathFromUtf8(nam[1].path) == lib / "Linked" / "d.nam");
        CHECK(nam[2].folder == "Linked/deep");
        CHECK(nam[2].name == "e");
        CHECK(nam[3].folder == "Pack/Amps");
        CHECK(nam[4].folder == "sub");
    }

    // a library that's a link itself
    fs::create_directory_symlink(lib, fixture.root / "library link");
    CHECK(scanLibrary(fixture.root / "library link", LibraryKind::Nam, index).size() == 5);
}

TEST_CASE("NAM gear types map to the categories, from NAM's trainer and TONE3000")
{
    CHECK(namGear("amp_cab") == NamGear::AmpCab);
    CHECK(namGear("amp-cab") == NamGear::AmpCab);
    CHECK(namGear("amp_pedal_cab") == NamGear::AmpCab);
    CHECK(namGear("full-rig") == NamGear::AmpCab);
    CHECK(namGear("amp") == NamGear::Amp);
    CHECK(namGear("pedal_amp") == NamGear::Amp);
    CHECK(namGear("preamp") == NamGear::Amp);
    CHECK(namGear("cab") == NamGear::Cab);
    CHECK(namGear("ir") == NamGear::Cab);
    CHECK(namGear("Pedal") == NamGear::Pedal);
    CHECK(namGear("outboard") == NamGear::Outboard);
    CHECK(namGear("studio") == NamGear::Outboard);
    CHECK(namGear("space") == NamGear::Space);
    CHECK(namGear("experimental") == NamGear::Experimental);
    CHECK(namGear("pedal_amp_cab") == NamGear::AmpCab);
    CHECK(namGear("") == NamGear::Unknown);
    CHECK(namGear("toaster") == NamGear::Unknown);
    CHECK(std::string(namGearName(NamGear::AmpCab)) == "Amp + Cab");
    CHECK(std::string(namGearName(NamGear::Amp)) == "Amp Head");
    CHECK(std::string(namGearName(NamGear::Cab)) == "Cabinet");
    CHECK(std::string(namGearName(NamGear::Space)) == "Spaces");
    CHECK(std::string(namGearName(NamGear::Unknown)).empty());
}

TEST_CASE("NAM file paths say whether a model is a full rig or the amp alone")
{
    // full rigs, by the file's name
    CHECK(rigInName("/nam/Marshall JCM800 Full Rig.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/jcm800_fullrig_g7.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Fender Deluxe Combo.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/vox_combos_ac15.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Plexi Half-Stack.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/5150 stack crunch.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Rectifier amp+cab.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Rectifier Amp + Cab.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Rectifier with cab.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Mesa 4x12 V30.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/AC30_2x12.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/JCM800 SM57.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/JCM800 Mic'd.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Marshall head into 4x12.nam") == RigInName::FullRig); // the cab wins over "head"
    // the amp alone
    CHECK(rigInName("/nam/Marshall JCM800 head.nam") == RigInName::Head);
    CHECK(rigInName("/nam/JCM800_DI.nam") == RigInName::Head);
    CHECK(rigInName("/nam/JCM800 amp only.nam") == RigInName::Head);
    CHECK(rigInName("/nam/JCM800 no cab.nam") == RigInName::Head);
    CHECK(rigInName("/nam/Combo amp, no cab.nam") == RigInName::Head); // said outright, it wins
    CHECK(rigInName("/nam/SLO Preamp.nam") == RigInName::Head);
    // nothing said
    CHECK(rigInName("/nam/Marshall JCM800.nam") == RigInName::Unknown);
    CHECK(rigInName("/nam/Kombo Headroom Stacker2x.nam") == RigInName::Unknown); // not words
    CHECK(rigInName("/nam/Model 1x120.nam") == RigInName::Unknown);
    CHECK(rigInName("") == RigInName::Unknown);
    // the folders, closest first; the file's name wins over them
    CHECK(rigInName("/home/me/NAM/Full Rigs/Marshall/JCM800.nam") == RigInName::FullRig);
    CHECK(rigInName("/home/me/NAM/Full Rigs/Heads/JCM800.nam") == RigInName::Head);
    CHECK(rigInName("/home/me/NAM/Heads/JCM800 4x12.nam") == RigInName::FullRig);
    CHECK(rigInName("C:\\NAM\\Combos\\Deluxe.nam") == RigInName::FullRig);
    CHECK(rigInName("/nam/Stacks.zip!/Marshall/JCM800.nam") == RigInName::FullRig);

    // the gear type: names count where the metadata says "amp" or nothing
    CHECK(namGear("amp", "/nam/JCM800 full rig.nam") == NamGear::AmpCab);
    CHECK(namGear("", "/nam/Combos/Deluxe.nam") == NamGear::AmpCab);
    CHECK(namGear("", "/nam/JCM800 head.nam") == NamGear::Amp);
    CHECK(namGear("", "/nam/JCM800.nam") == NamGear::Unknown);
    CHECK(namGear("amp", "/nam/JCM800.nam") == NamGear::Amp);
    CHECK(namGear("amp_cab", "/nam/JCM800 head.nam") == NamGear::AmpCab); // the metadata said so outright
    CHECK(namGear("pedal", "/nam/Combo Drive.nam") == NamGear::Pedal);
    CHECK(namGear("cab", "/nam/4x12 SM57.nam") == NamGear::Cab);
    CHECK(namGear("outboard", "/nam/Combo.nam") == NamGear::Outboard);
}

TEST_CASE("NAM files describe their architecture")
{
    auto wavenet = [](int a, int b) {
        return R"({"architecture": "WaveNet", "config": {"layers": [{"channels": )" + std::to_string(a) +
               R"(}, {"channels": )" + std::to_string(b) + "}]}}";
    };
    CHECK(describeNamFile(wavenet(16, 8)).arch == "A1 Standard");
    CHECK(describeNamFile(wavenet(12, 6)).arch == "A1 Lite");
    CHECK(describeNamFile(wavenet(8, 4)).arch == "A1 Feather");
    CHECK(describeNamFile(wavenet(4, 2)).arch == "A1 Nano");
    CHECK(describeNamFile(wavenet(20, 10)).arch == "A1");
    CHECK(describeNamFile(R"({"architecture": "SlimmableContainer", "config": {}})").arch == "A2");
    CHECK(describeNamFile(R"({"architecture": "WaveNet", "config": {"layers": [{"channels": 3, "slimmable": {}}]}})")
              .arch == "A2");
    CHECK(describeNamFile(R"({"architecture": "WaveNet", "config": {"layers": [{"channels": 8, "kernel_sizes": [3]}]}})")
              .arch == "A2");
    CHECK(describeNamFile(R"({"architecture": "LSTM", "config": {}})").arch == "LSTM");
    CHECK(describeNamFile("not json").arch.empty());

    const NamFileInfo info = describeNamFile(
        R"({"architecture": "LSTM", "metadata": {"name": "Plexi", "gear_type": "amp-cab"}})");
    CHECK(info.info == "Plexi");
    CHECK(info.gearType == "amp-cab");
    CHECK(info.sampleRate == 0);
    CHECK_FALSE(info.hasLoudness);
    CHECK(describeNamFile(R"({"architecture": "LSTM", "metadata": {"loudness": -18.2}})").hasLoudness);
    CHECK_FALSE(describeNamFile(R"({"architecture": "LSTM", "metadata": {"loudness": null}})").hasLoudness);
    CHECK_FALSE(describeNamFile(R"({"architecture": "LSTM", "metadata": {"loudness": "loud"}})").hasLoudness);

    CHECK(describeNamFile(R"({"architecture": "LSTM", "sample_rate": 48000.0})").sampleRate == 48000);
    CHECK(describeNamFile(R"({"architecture": "LSTM", "sample_rate": 44100})").sampleRate == 44100);
    CHECK(describeNamFile(R"({"architecture": "LSTM", "sample_rate": "48000"})").sampleRate == 0);
    CHECK(describeNamFile(R"({"architecture": "LSTM", "sample_rate": 1e300})").sampleRate == 0);
    CHECK(describeNamFile(R"({"architecture": "LSTM", "sample_rate": -48000})").sampleRate == 0);
}

#ifdef LUNAR_RIG_EXAMPLE_MODELS
TEST_CASE("NAM Core's example models' architectures")
{
    const fs::path dir = LUNAR_RIG_EXAMPLE_MODELS;
    auto arch = [&](const char* name) {
        const std::optional<std::string> bytes = readLibraryFile(pathToUtf8(dir / name));
        REQUIRE(bytes);
        return describeNamFile(*bytes).arch;
    };
    CHECK(arch("wavenet_a1_standard.nam") == "A1 Standard");
    CHECK(arch("A2.nam") == "A2");
    CHECK(arch("slimmable_wavenet.nam") == "A2");
    CHECK(arch("lstm.nam") == "LSTM");
}
#endif

TEST_CASE("library rescans reuse the index for unchanged files and rehash changed ones")
{
    LibraryFixture fixture;
    const fs::path lib = fixture.root / "lib";
    LibraryIndex index;
    std::vector<LibraryEntry> first = scanLibrary(lib, LibraryKind::Nam, index);
    REQUIRE(index.size() == 3);

    // the index round-trips through its file
    const fs::path indexPath = fixture.root / "cache" / "index.json";
    REQUIRE(index.save(indexPath));
    LibraryIndex loaded;
    loaded.load(indexPath);
    CHECK(loaded.size() == 3);

    // An index entry that still matches size and time is trusted (proves files aren't reread)
    LibraryEntry fake = first[0];
    fake.hash = "cached";
    loaded.put(fake);
    CHECK(scanLibrary(lib, LibraryKind::Nam, loaded)[0].hash == "cached");

    // A changed file is reread
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    writeText(lib / "A Amp.nam", kAmpA + " ");
    fs::last_write_time(lib / "A Amp.nam", fs::last_write_time(lib / "A Amp.nam") + std::chrono::seconds(2));
    CHECK(scanLibrary(lib, LibraryKind::Nam, loaded)[0].hash == hashBytes(kAmpA + " "));

    // A removed file leaves the index
    fs::remove(lib / "sub" / "b.nam");
    CHECK(scanLibrary(lib, LibraryKind::Nam, loaded).size() == 2);
    CHECK(loaded.size() == 2);
}

TEST_CASE("a cancelled scan leaves the index alone")
{
    LibraryFixture fixture;
    LibraryIndex index;
    LibraryEntry kept;
    kept.path = "/kept.nam";
    index.put(kept);
    const std::atomic<bool> cancel { true };
    scanLibrary(fixture.root / "lib", LibraryKind::Nam, index, &cancel);
    CHECK(index.size() == 1);
}

TEST_CASE("library files inside zips can be read, hashed and extracted")
{
    LibraryFixture fixture;
    const std::string zipped = pathToUtf8(fixture.root / "lib" / "Pack.zip") + "!/Amps/c.nam";
    CHECK(readLibraryFile(zipped) == kAmpC);
    CHECK(hashLibraryFile(zipped) == hashBytes(kAmpC));
    CHECK_FALSE(readLibraryFile(pathToUtf8(fixture.root / "lib" / "Pack.zip") + "!/missing.nam"));

    const std::optional<std::string> extracted = materializeLibraryFile(zipped);
    REQUIRE(extracted);
    CHECK(fs::path(pathFromUtf8(*extracted)).filename() == "c.nam");
    CHECK(readFile(pathFromUtf8(*extracted)) == kAmpC);
    CHECK(materializeLibraryFile(zipped) == extracted); // reused

    const std::string plain = pathToUtf8(fixture.root / "lib" / "A Amp.nam");
    CHECK(materializeLibraryFile(plain) == plain);
}

TEST_CASE("a NAM block loads a model from inside a zip")
{
    LibraryFixture fixture;
    const fs::path model = fs::path(LUNAR_RIG_EXAMPLE_MODELS) / "lstm.nam";
    const std::optional<std::string> bytes = readFile(model);
    REQUIRE(bytes);
    writeZip(fixture.root / "models.zip", { { "folder/lstm.nam", *bytes } });

    std::unique_ptr<Block> block = kNamBlockDescriptor.create();
    block->prepare(48000.0, 128);
    CHECK(block->configure({ { "path", pathToUtf8(fixture.root / "models.zip") + "!/folder/lstm.nam" } }));
}

TEST_CASE("the library scanner scans both folders in the background")
{
    LibraryFixture fixture;
    LibraryScanner scanner;
    scanner.start(pathToUtf8(fixture.root / "lib"), "");
    scanner.wait();
    CHECK_FALSE(scanner.busy());
    std::optional<LibraryScanner::Result> result = scanner.poll();
    REQUIRE(result);
    CHECK(result->nam.size() == 3);
    CHECK(result->ir.empty());
    CHECK_FALSE(scanner.poll()); // delivered once
    // the index was saved for the next scan
    LibraryIndex index;
    index.load(LibraryIndex::defaultPath(LibraryKind::Nam));
    CHECK(index.size() == 3);
}

TEST_CASE("the built-in NAM models are library files, under our own names")
{
    LibraryFixture fixture;
    const std::vector<LibraryEntry>& entries = builtinNamEntries();
    // shipped: projects and presets point at these by name, so never remove one, and one renamed must be found by its old name
    const std::vector<std::string> shipped = {
        "Magnetar 5420 Combo Green I", "Magnetar 5420 Combo Green II", "Magnetar 5420 Combo Green III",
        "Magnetar 5420 Combo Red I",   "Magnetar 5420 Combo Red II",   "Magnetar 5420 Combo Red III",
    };
    for (const std::string& name : shipped)
        CHECK(std::count_if(entries.begin(), entries.end(), [&](const LibraryEntry& e) { return e.name == name; }) == 1);

    const std::vector<std::string> combos = { "lcombo-1", "lcombo-13", "lcombo-29", "lcombo-30", "ltwin-29" };
    for (const LibraryEntry& entry : entries)
    {
        CAPTURE(entry.name);
        CHECK(entry.path == "builtin:/" + entry.name + ".nam");
        CHECK(entry.folder == kBuiltinFolder);
        CHECK(entry.info == "Magnetar 5420");
        CHECK(entry.arch == "A2");
        CHECK(entry.sampleRate == 48000);
        CHECK(entry.hasLoudness);
        CHECK(namGear(entry.gearType, entry.path) == NamGear::AmpCab);
        // their amp, its lamp and its face in the channel's colour
        CHECK(defaultStackImage(ampKeyOf(entry.path, entry.hash), combos, entry.name) == "ltwin-29"); // its 2x12 (owner, 2026-12-24)
        CHECK(ampChannelColour(entry.path) == (entry.name.find("Red") != std::string::npos ? 0xff2418u : 0x30e060u));
        CHECK(ampFaceColour({}, entry.path, 0x3fd0ff) == ampChannelColour(entry.path));

        CHECK(libraryFileExists(entry.path));
        CHECK(hashLibraryFile(entry.path) == entry.hash);
        CHECK(findSidecarImage(entry.path).empty());
        CHECK_FALSE(canWriteSidecar(entry.path));
        const std::optional<std::string> file = materializeLibraryFile(entry.path);
        REQUIRE(file);
        CHECK(readFile(pathFromUtf8(*file)) == readLibraryFile(entry.path));
    }

    // their earlier names still find them, and a chain saved then gets today's
    const char* const before[] = { "Regolith 3844", "Honeycomb 3844", "Magnetar 3844" };
    for (size_t i = 0; i < std::size(before) * entries.size(); ++i)
    {
        const LibraryEntry& entry = entries[i / std::size(before)];
        const std::string old = std::string("builtin:/") + before[i % std::size(before)]
                              + entry.name.substr(std::string("Magnetar 5420").size()) + ".nam";
        CAPTURE(old);
        CHECK(builtinPathNow(old) == entry.path);
        CHECK(readLibraryFile(old) == readLibraryFile(entry.path));
        ChainState chain;
        BlockState amp { "nam", 0 };
        amp.config = { { "path", old }, { "hash", "before" } };
        chain.blocks = { amp };
        migrateBlocks(chain);
        CHECK(chain.blocks[0].config["path"] == entry.path);
        CHECK(chain.blocks[0].config["hash"] == entry.hash);
    }
    CHECK(builtinPathNow("/home/me/Regolith 3844 Lead.nam") == "/home/me/Regolith 3844 Lead.nam");

    // only those names: nothing else is a built-in model, nor a way out of the cache
    for (const char* path : { "builtin:/", "builtin:/No Such.nam", "builtin:/../library-nam.json" })
    {
        CHECK_FALSE(libraryFileExists(path));
        CHECK_FALSE(readLibraryFile(path));
        CHECK_FALSE(materializeLibraryFile(path));
    }
}

TEST_CASE("every built-in NAM model loads and plays, Full and Lite")
{
    LibraryFixture fixture;
    for (const LibraryEntry& entry : builtinNamEntries())
        for (const double size : { 1.0, 0.0 })
        {
            CAPTURE(entry.name);
            std::unique_ptr<Block> block = kNamBlockDescriptor.create();
            block->prepare(48000.0, 256);
            REQUIRE(block->configure({ { "path", entry.path }, { "a2Size", size } }));
            double energy = 0.0;
            bool finite = true;
            for (int n = 0; n < 40; ++n)
            {
                std::vector<float> audio(256);
                for (size_t i = 0; i < audio.size(); ++i)
                    audio[i] = 0.1f * std::sin(0.02f * static_cast<float>(n * 256 + static_cast<int>(i)));
                float* io[] = { audio.data() };
                block->process(io, 1, 256);
                for (const float x : audio)
                {
                    finite = finite && std::isfinite(x);
                    energy += x * x;
                }
            }
            CHECK(finite);
            CHECK(energy > 0.1);
        }
}

TEST_CASE("a preset with a built-in NAM model finds it on any computer")
{
    LibraryFixture fixture;
    Preset preset;
    BlockState amp { "nam", 0 };
    amp.config = { { "path", builtinNamEntries().front().path } };
    preset.chain.blocks = { amp };
    const std::string file = pathToUtf8(fixture.root / "Builtin.lunar");
    REQUIRE(savePresetFile(file, preset, false));
    const std::optional<LoadedPreset> loaded = loadPresetFile(file, nullptr);
    REQUIRE(loaded);
    CHECK(loaded->sources.front() == FileSource::Original);
    CHECK(loaded->preset.chain.blocks.front().config["path"] == builtinNamEntries().front().path);
}

TEST_CASE("names that aren't UTF-8 don't stop a scan: zips' in the DOS code page are read as such, loose files' left out")
{
    CHECK(isValidUtf8("Vibro-King \xc3\xa9"));
    CHECK(isValidUtf8("\xf0\x9f\x8e\xb8"));
    for (const char* bad : { "caf\xe9", "\xc3", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\x80" })
        CHECK_FALSE(isValidUtf8(bad));
    CHECK(utf8FromCp437("caf\x82 \xe4\xff") == "caf\xc3\xa9 \xce\xa3\xc2\xa0");

    const fs::path root = fs::temp_directory_path() / "lunar-rig-test-names";
    fs::remove_all(root);
    testing::setEnv("LUNAR_RIG_CACHE_DIR", pathToUtf8(root / "cache"));
    writeZip(root / "lib" / "Old.zip", { { "Verst\x84rker/caf\x82.nam", kAmpA } });
#ifndef _WIN32 // names are any bytes only on Linux (macOS refuses to make this one)
    std::ofstream(root / "lib" / fs::path(std::string("caf\xe9.nam")), std::ios::binary) << kAmpB;
#endif
    writeText(root / "lib" / "Good.nam", kAmpC);

    LibraryIndex index;
    const std::vector<LibraryEntry> found = scanLibrary(root / "lib", LibraryKind::Nam, index);
    REQUIRE(found.size() == 2);
    CHECK(found[0].name == "Good");
    CHECK(found[1].name == "caf\xc3\xa9");
    CHECK(found[1].folder == "Old/Verst\xc3\xa4rker");
    REQUIRE(index.save(root / "index.json")); // threw, on a background thread, which ended the host
    LibraryIndex loaded;
    loaded.load(root / "index.json");
    CHECK(loaded.size() == 2);
    const LibraryEntry* old = loaded.findByHash(hashBytes(kAmpA));
    REQUIRE(old != nullptr);
    CHECK(readLibraryFile(old->path) == kAmpA);
    const std::optional<std::string> file = materializeLibraryFile(old->path);
    REQUIRE(file);
    CHECK(readFile(pathFromUtf8(*file)) == kAmpA);
}

TEST_CASE("a folder whose name ends in ! isn't an archive, and files that differ by case in a zip are two files")
{
    CHECK_FALSE(splitArchivePath("/amps/Loud!/a.nam"));
    const std::optional<ArchivePath> split = splitArchivePath("/amps/Loud!/Pack.ZIP!/x!/a.nam");
    REQUIRE(split);
    CHECK(split->archive == "/amps/Loud!/Pack.ZIP");
    CHECK(split->entry == "x!/a.nam");
    CHECK(splitArchivePath("/kits/Kit.xpn!/a.wav"));

    const fs::path root = fs::temp_directory_path() / "lunar-rig-test-loud";
    fs::remove_all(root);
    testing::setEnv("LUNAR_RIG_CACHE_DIR", pathToUtf8(root / "cache"));
    writeText(root / "Loud!" / "a.nam", kAmpA);
    CHECK(readLibraryFile(pathToUtf8(root / "Loud!" / "a.nam")) == kAmpA);

    writeZip(root / "Pack.zip", { { "Clean.nam", kAmpA }, { "clean.nam", kAmpB }, { "AC 30: Top?.nam", kAmpC } });
    const std::string zip = pathToUtf8(root / "Pack.zip") + "!/";
    CHECK(readLibraryFile(zip + "Clean.nam") == kAmpA);
    CHECK(readLibraryFile(zip + "clean.nam") == kAmpB);
    CHECK(readLibraryFile(zip + "CLEAN.nam").has_value()); // as Windows, and older projects, may write it
    // a name Windows can't have is extracted under one it can
    const std::optional<std::string> file = materializeLibraryFile(zip + "AC 30: Top?.nam");
    REQUIRE(file);
    CHECK(pathFromUtf8(*file).filename() == "AC 30_ Top_.nam");
    CHECK(readFile(pathFromUtf8(*file)) == kAmpC);
}

#ifndef _WIN32
TEST_CASE("a write to a full disk fails, and leaves the file it was to replace")
{
    const fs::path file = fs::temp_directory_path() / "lunar-rig-test-atomic.txt";
    REQUIRE(writeFileAtomic(file, "the old settings"));
    // A limit on file sizes stands in for the full disk: what's written fits the stream's buffer, so only flushing it
    // fails. (Nothing is printed meanwhile: that may go to a file too.)
    rlimit before {};
    REQUIRE(getrlimit(RLIMIT_FSIZE, &before) == 0);
    rlimit small = before;
    small.rlim_cur = 4;
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    const bool limited = setrlimit(RLIMIT_FSIZE, &small) == 0;
    const bool written = writeFileAtomic(file, "the new settings");
    setrlimit(RLIMIT_FSIZE, &before);
    std::signal(SIGXFSZ, handler);
    REQUIRE(limited);
    CHECK_FALSE(written);
    CHECK(readFile(file) == "the old settings");
    int left = 0;
    for (const auto& entry : fs::directory_iterator(file.parent_path()))
        left += pathToUtf8(entry.path().filename()).starts_with("lunar-rig-test-atomic.txt") ? 1 : 0;
    CHECK(left == 1); // no temporary file left behind
    fs::remove(file);
}
#endif
