// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/BlockRegistry.hpp"
#include "engine/Params.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"
#include "state/Preset.hpp"
#include "state/Tone3000.hpp"
#include "state/UserImages.hpp"

#include <miniz.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

using namespace lunarrig;
namespace fs = std::filesystem;

namespace {

struct PresetFixture {
    fs::path root = fs::temp_directory_path() / "lunar-rig-test-presets";
    std::string model, ir;

    PresetFixture()
    {
        fs::remove_all(root);
        fs::create_directories(root / "lib");
        testing::setEnv("LUNAR_RIG_CACHE_DIR", pathToUtf8(root / "cache"));
        testing::setEnv("LUNAR_RIG_CONFIG_DIR", pathToUtf8(root / "config"));
        model = pathToUtf8(root / "lib" / "Amp.nam");
        ir = pathToUtf8(root / "lib" / "Cab.wav");
        std::ofstream(pathFromUtf8(model), std::ios::binary) << "model bytes";
        std::ofstream(pathFromUtf8(ir), std::ios::binary) << "ir bytes";
    }

    Preset preset() const
    {
        Preset p;
        BlockState amp { "nam", 0 };
        amp.config = { { "path", model }, { "a2Size", 1.0 } };
        amp.params[0] = 0.75f;
        BlockState cab { "ir", 1 };
        cab.config = { { "path", ir } };
        cab.bypass = true;
        p.chain.blocks = { amp, cab, BlockState { "delay", 2 } };
        p.chain.setMidiMapping({ 0, 7, slotParam(0, 0) });
        p.globals = { { "input", 3.0f }, { "bass", -2.0f } };
        return p;
    }
};

} // namespace

TEST_CASE("presets round-trip through JSON, without the preset's own path")
{
    PresetFixture fixture;
    Preset preset = fixture.preset();
    preset.chain.preset = "/somewhere/else.lunar";
    const std::optional<Preset> back = Preset::fromJson(preset.toJson());
    REQUIRE(back);
    CHECK(back->chain.blocks == preset.chain.blocks);
    CHECK(back->chain.midi == preset.chain.midi);
    CHECK(back->chain.preset.empty());
    CHECK(back->globals == preset.globals);
    CHECK_FALSE(Preset::fromJson("{\"version\": 99, \"chain\": {}}"));
}

TEST_CASE("a saved preset loads with its files where they are, hashes added")
{
    PresetFixture fixture;
    const std::string file = pathToUtf8(fixture.root / "Clean.lunar");
    REQUIRE(savePresetFile(file, fixture.preset(), false));

    const std::optional<LoadedPreset> loaded = loadPresetFile(file, nullptr);
    REQUIRE(loaded);
    CHECK(loaded->preset.chain.preset == file);
    REQUIRE(loaded->sources.size() == 3);
    CHECK(loaded->sources[0] == FileSource::Original);
    CHECK(loaded->preset.chain.blocks[0].config["path"] == fixture.model);
    CHECK(loaded->preset.chain.blocks[0].config["hash"] == hashBytes("model bytes"));
    CHECK(loaded->preset.chain.blocks[1].bypass);
    CHECK(loaded->preset.globals.at("input") == 3.0f);
}

TEST_CASE("missing files come from the embedded copies, then the library, else stay missing")
{
    PresetFixture fixture;
    const std::string embedded = pathToUtf8(fixture.root / "Embedded.lunar");
    const std::string plain = pathToUtf8(fixture.root / "Plain.lunar");
    REQUIRE(savePresetFile(embedded, fixture.preset(), true));
    REQUIRE(savePresetFile(plain, fixture.preset(), false));

    // the files disappear
    fs::remove_all(fixture.root / "lib");

    SUBCASE("embedded copies are extracted")
    {
        const std::optional<LoadedPreset> loaded = loadPresetFile(embedded, nullptr);
        REQUIRE(loaded);
        CHECK(loaded->sources[0] == FileSource::Embedded);
        CHECK(loaded->sources[1] == FileSource::Embedded);
        const std::string path = loaded->preset.chain.blocks[0].config["path"];
        CHECK(readFile(pathFromUtf8(path)) == "model bytes");
        CHECK(fs::path(pathFromUtf8(path)).filename() == "Amp.nam");
    }

    SUBCASE("without embedded copies, a library file with the same content is used")
    {
        const std::string libraryCopy = "/library/Renamed Amp.nam";
        const std::optional<LoadedPreset> loaded = loadPresetFile(plain, [&](const std::string& hash) {
            return hash == hashBytes("model bytes") ? libraryCopy : std::string();
        });
        REQUIRE(loaded);
        CHECK(loaded->sources[0] == FileSource::Library);
        CHECK(loaded->preset.chain.blocks[0].config["path"] == libraryCopy);
        CHECK(loaded->sources[1] == FileSource::Missing);
        CHECK(loaded->preset.chain.blocks[1].config["path"] == fixture.ir); // kept, so the UI can show it
        CHECK(loaded->sources[2] == FileSource::Original);                  // no file
    }
}

TEST_CASE("embedding fails cleanly when a file can't be read; a non-preset file doesn't load")
{
    PresetFixture fixture;
    Preset preset = fixture.preset();
    preset.chain.blocks[0].config["path"] = pathToUtf8(fixture.root / "gone.nam");
    std::string error;
    CHECK_FALSE(savePresetFile(pathToUtf8(fixture.root / "x.lunar"), preset, true, &error));
    CHECK(error.find("gone.nam") != std::string::npos);

    CHECK_FALSE(loadPresetFile(fixture.model, nullptr, &error));
}

TEST_CASE("preset folder: paths from folder and name, listing, inside checks")
{
    const fs::path dir = fs::temp_directory_path() / "lunar-rig-test-preset-folder";
    fs::remove_all(dir);

    CHECK(presetPath(dir, "", "Clean") == dir / "Clean.lunar");
    CHECK(presetPath(dir, " Amps / Fender ", " Twin ") == dir / "Amps" / "Fender" / "Twin.lunar");
    CHECK(presetPath(dir, "Amps\\Fender", "Twin.lunar") == dir / "Amps" / "Fender" / "Twin.lunar");
    CHECK(presetPath(dir, "//", "Ünïcode") == dir / pathFromUtf8("Ünïcode.lunar"));
    CHECK_FALSE(presetPath(dir, "", "  "));
    CHECK_FALSE(presetPath(dir, "", "a/b"));
    CHECK_FALSE(presetPath(dir, "", "what?"));
    CHECK_FALSE(presetPath(dir, "..", "Escape"));
    CHECK_FALSE(presetPath(dir, "Amps/../..", "Escape"));
    // Windows' device names, on every system
    for (const char* name : { "CON", "con", "Aux.lunar", "nul.old", "PRN .x", "COM1", "lpt9", "COM\xc2\xb2", "CONIN$" })
    {
        CAPTURE(name);
        CHECK(isWindowsDeviceName(name));
        CHECK_FALSE(presetPath(dir, "", name));
        CHECK_FALSE(presetPath(dir, std::string("Amps/") + name, "Twin"));
        CHECK(withoutDeviceName(name) == std::string("_") + name);
    }
    for (const char* name : { "Console", "Auxiliary", "COM", "COM0", "COM10", "Com 1", "A CON", "Null", ".con" })
    {
        CAPTURE(name);
        CHECK_FALSE(isWindowsDeviceName(name));
        CHECK(presetPath(dir, "", name));
        CHECK(withoutDeviceName(name) == name);
    }
#ifndef _WIN32
    fs::create_directories(dir / "Aux"); // made before: still a folder to use
    CHECK(presetPath(dir, "Aux", "Twin") == dir / "Aux" / "Twin.lunar");
    CHECK(deletePresetFolder(dir, "Aux"));
#endif

    Preset preset;
    for (const auto& [folder, name] : { std::pair { "", "zeta" }, { "", "Alpha" }, { "Clean", "Twin" },
                                        { "Clean/Fender", "Deluxe" }, { "Lead", "Plexi" } })
        REQUIRE(savePresetFile(pathToUtf8(*presetPath(dir, folder, name)), preset, false));
    fs::create_directories(dir / "Empty");
    std::ofstream(dir / "notes.txt") << "not a preset";

    const std::vector<PresetEntry> presets = listPresets(dir);
    REQUIRE(presets.size() == 5);
    CHECK(presets[0].name == "Alpha");
    CHECK(presets[0].folder == "");
    CHECK(presets[1].name == "zeta");
    CHECK(presets[2].folder == "Clean");
    CHECK(presets[3].folder == "Clean/Fender");
    CHECK(presets[3].name == "Deluxe");
    CHECK(presets[4].folder == "Lead");
    CHECK(pathFromUtf8(presets[4].path) == dir / "Lead" / "Plexi.lunar");

    CHECK(listPresetFolders(dir) == std::vector<std::string> { "Clean", "Clean/Fender", "Empty", "Lead" });
    CHECK(listPresets(dir / "missing").empty());

    CHECK(isInsideDir(dir, dir / "Clean" / "Twin.lunar"));
    CHECK(isInsideDir(dir, dir / "New" / "Not yet.lunar"));
    CHECK_FALSE(isInsideDir(dir, dir));
    CHECK_FALSE(isInsideDir(dir, dir.parent_path() / "elsewhere.lunar"));
    CHECK_FALSE(isInsideDir(dir, dir / ".." / "elsewhere.lunar"));
}

TEST_CASE("deleting a preset: only preset files inside the preset folder")
{
    const fs::path root = fs::temp_directory_path() / "lunar-rig-test-preset-delete";
    fs::remove_all(root);
    const fs::path dir = root / "presets";
    Preset preset;
    const std::string twin = pathToUtf8(*presetPath(dir, "Clean", "Twin"));
    const std::string outside = pathToUtf8(root / "Outside.lunar");
    REQUIRE(savePresetFile(twin, preset, false));
    REQUIRE(savePresetFile(outside, preset, false));
    std::ofstream(dir / "notes.txt") << "not a preset";

    CHECK(deletePreset(dir, twin));
    CHECK_FALSE(fs::exists(pathFromUtf8(twin)));
    CHECK(listPresets(dir).empty());
    CHECK_FALSE(deletePreset(dir, twin)); // already gone

    CHECK_FALSE(deletePreset(dir, outside));
    CHECK(fs::exists(pathFromUtf8(outside)));
    CHECK_FALSE(deletePreset(dir, pathToUtf8(dir / "notes.txt")));
    CHECK(fs::exists(dir / "notes.txt"));
    CHECK_FALSE(deletePreset(dir, pathToUtf8(dir / "Clean"))); // a folder
    CHECK(fs::exists(dir / "Clean"));
    fs::remove_all(root);
}

TEST_CASE("presets with the old extension (.lunarrig) still work, and renaming moves them to .lunar")
{
    const fs::path dir = fs::temp_directory_path() / "lunar-rig-test-preset-old-extension";
    fs::remove_all(dir);
    CHECK(presetPath(dir, "", "Twin.lunarrig") == dir / "Twin.lunar");

    const std::string twin = pathToUtf8(dir / "Twin.lunarrig");
    const std::string plexi = pathToUtf8(dir / "Plexi.LunarRig");
    REQUIRE(savePresetFile(twin, Preset(), false));
    REQUIRE(savePresetFile(plexi, Preset(), false));
    const std::vector<PresetEntry> presets = listPresets(dir);
    REQUIRE(presets.size() == 2);
    CHECK(presets[0].name == "Plexi");
    CHECK(presets[1].name == "Twin");
    CHECK(readPresetFile(twin).has_value());

    // the same name moves it to the current extension, but never over a preset that has it already
    std::string renamed;
    CHECK(renamePreset(dir, twin, "Twin", &renamed) == RenameResult::Renamed);
    CHECK(pathFromUtf8(renamed) == dir / "Twin.lunar");
    CHECK_FALSE(fs::exists(pathFromUtf8(twin)));
    REQUIRE(savePresetFile(twin, Preset(), false));
    CHECK(renamePreset(dir, twin, "Twin") == RenameResult::Exists);

    CHECK(deletePreset(dir, twin));
    CHECK(deletePreset(dir, plexi));
    CHECK(listPresets(dir).size() == 1);
    fs::remove_all(dir);
}

TEST_CASE("renaming a preset: in its own folder, with a checked name, never over another preset")
{
    const fs::path root = fs::temp_directory_path() / "lunar-rig-test-preset-rename";
    fs::remove_all(root);
    const fs::path dir = root / "presets";
    Preset preset;
    const std::string twin = pathToUtf8(*presetPath(dir, "Clean", "Twin"));
    const std::string deluxe = pathToUtf8(*presetPath(dir, "Clean", "Deluxe"));
    const std::string outside = pathToUtf8(root / "Outside.lunar");
    REQUIRE(savePresetFile(twin, preset, false));
    REQUIRE(savePresetFile(deluxe, preset, false));
    REQUIRE(savePresetFile(outside, preset, false));

    std::string renamed;
    CHECK(renamePreset(dir, twin, "  Twin Reverb ", &renamed) == RenameResult::Renamed);
    CHECK(pathFromUtf8(renamed) == dir / "Clean" / "Twin Reverb.lunar");
    CHECK(fs::exists(pathFromUtf8(renamed)));
    CHECK_FALSE(fs::exists(pathFromUtf8(twin)));
    CHECK(readPresetFile(renamed).has_value()); // the same file, contents untouched

    // a name with the extension keeps it once; the same name changes nothing
    std::string same;
    CHECK(renamePreset(dir, renamed, "Twin Reverb.lunar", &same) == RenameResult::Renamed);
    CHECK(same == renamed);

    CHECK(renamePreset(dir, renamed, "Deluxe") == RenameResult::Exists);
    CHECK(fs::exists(pathFromUtf8(renamed)));
    CHECK(renamePreset(dir, renamed, "") == RenameResult::InvalidName);
    CHECK(renamePreset(dir, renamed, "   ") == RenameResult::InvalidName);
    CHECK(renamePreset(dir, renamed, "../Escape") == RenameResult::InvalidName);
    CHECK(renamePreset(dir, renamed, "a/b") == RenameResult::InvalidName);
    CHECK(renamePreset(dir, renamed, "What?") == RenameResult::InvalidName);
    CHECK(renamePreset(dir, renamed, "..") == RenameResult::InvalidName);
    CHECK(fs::exists(pathFromUtf8(renamed)));

    // only preset files inside the preset folder
    CHECK(renamePreset(dir, outside, "Moved") == RenameResult::Failed);
    CHECK(fs::exists(pathFromUtf8(outside)));
    CHECK(renamePreset(dir, twin, "Gone") == RenameResult::Failed); // no such file any more
    fs::remove_all(root);
}

TEST_CASE("moving a preset between the preset folder's folders, and making one")
{
    const fs::path root = fs::temp_directory_path() / "lunar-rig-test-preset-move";
    fs::remove_all(root);
    const fs::path dir = root / "presets";
    const std::string twin = pathToUtf8(*presetPath(dir, "", "Twin"));
    const std::string outside = pathToUtf8(root / "Outside.lunar");
    REQUIRE(savePresetFile(twin, Preset(), false));
    REQUIRE(savePresetFile(outside, Preset(), false));

    CHECK(createPresetFolder(dir, " Clean / Fender/") == "Clean/Fender");
    CHECK(createPresetFolder(dir, "Clean") == "Clean"); // there already
    CHECK(createPresetFolder(dir, "Clean Two") == "Clean Two");
    // a folder's subfolders come right after it
    CHECK(listPresetFolders(dir) == std::vector<std::string> { "Clean", "Clean/Fender", "Clean Two" });
    for (const char* bad : { "", " ", "/", "..", "../Escape", "Clean/../../Escape", "What?", "a:b" })
    {
        CAPTURE(bad);
        CHECK_FALSE(createPresetFolder(dir, bad).has_value());
    }
    CHECK_FALSE(fs::exists(root / "Escape"));

    std::string moved;
    CHECK(movePreset(dir, twin, "Clean/Fender", &moved) == RenameResult::Renamed);
    CHECK(pathFromUtf8(moved) == dir / "Clean" / "Fender" / "Twin.lunar");
    CHECK_FALSE(fs::exists(pathFromUtf8(twin)));
    CHECK(readPresetFile(moved).has_value());
    // to where it is: nothing changes
    std::string same;
    CHECK(movePreset(dir, moved, "Clean/Fender", &same) == RenameResult::Renamed);
    CHECK(same == moved);

    // never over another preset, into a folder that isn't there, or out of the preset folder
    REQUIRE(savePresetFile(twin, Preset(), false));
    CHECK(movePreset(dir, moved, "") == RenameResult::Exists);
    CHECK(movePreset(dir, moved, "Nowhere") == RenameResult::Failed);
    CHECK(movePreset(dir, moved, "..") == RenameResult::InvalidName);
    CHECK(movePreset(dir, moved, "Clean/../..") == RenameResult::InvalidName);
    CHECK(movePreset(dir, outside, "Clean") == RenameResult::Failed);
    CHECK(movePreset(dir, std::string(kFirstPreset), "Clean") == RenameResult::Failed); // a built-in one
    CHECK(fs::exists(pathFromUtf8(moved)));
    CHECK(fs::exists(pathFromUtf8(outside)));

    // back to the top
    REQUIRE(deletePreset(dir, twin));
    CHECK_FALSE(deletePresetFolder(dir, "Clean/Fender")); // only an empty folder can go
    CHECK(movePreset(dir, moved, "", &moved) == RenameResult::Renamed);
    CHECK(moved == twin);
    CHECK_FALSE(deletePresetFolder(dir, "Clean"));
    CHECK_FALSE(deletePresetFolder(dir, ""));
    CHECK_FALSE(deletePresetFolder(dir, "../presets/Clean Two"));
    CHECK(deletePresetFolder(dir, "Clean/Fender"));
    CHECK(deletePresetFolder(dir, "Clean"));
    CHECK(listPresetFolders(dir) == std::vector<std::string> { "Clean Two" });
    fs::remove_all(root);
}

TEST_CASE("exported presets carry the user's block images, which go into the library when loaded")
{
    PresetFixture fixture;
    const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + std::string(16, '\0') + "\x08 amp image";
    const std::string jpeg = "\xff\xd8\xff pedal image";
    REQUIRE(addUserImage(ImageKind::Amp, "My Amp.png", png) == "My Amp.png");
    REQUIRE(addUserImage(ImageKind::Pedal, "Delay.jpg", jpeg) == "Delay.jpg");
    Preset preset = fixture.preset();
    preset.chain.blocks[0].image = "My Amp.png";
    preset.chain.blocks[2].image = "Delay.jpg";
    const std::string embedded = pathToUtf8(fixture.root / "Embedded.lunar");
    const std::string plain = pathToUtf8(fixture.root / "Plain.lunar");
    REQUIRE(savePresetFile(embedded, preset, true));
    REQUIRE(savePresetFile(plain, preset, false));
    CHECK(readArchiveFile(embedded, "images/amps/My Amp.png") == png);
    CHECK(readArchiveFile(embedded, "images/pedals/Delay.jpg") == jpeg);
    CHECK_FALSE(readArchiveFile(plain, "images/amps/My Amp.png"));

    SUBCASE("the library has them: they're used as they are")
    {
        const std::optional<LoadedPreset> loaded = loadPresetFile(embedded, nullptr);
        REQUIRE(loaded);
        CHECK(loaded->preset.chain.blocks[0].image == "My Amp.png");
        CHECK(listUserImages(ImageKind::Amp).size() == 1);
    }

    SUBCASE("deleted: an embedded one comes back, a saved preset's block keeps the id and shows the stock image")
    {
        REQUIRE(deleteUserImage(ImageKind::Amp, "My Amp.png"));
        const std::optional<LoadedPreset> fromPlain = loadPresetFile(plain, nullptr);
        REQUIRE(fromPlain);
        CHECK(fromPlain->preset.chain.blocks[0].image == "My Amp.png");
        CHECK(userImagePath(ImageKind::Amp, "My Amp.png").empty());

        const std::optional<LoadedPreset> loaded = loadPresetFile(embedded, nullptr);
        REQUIRE(loaded);
        CHECK(loaded->preset.chain.blocks[0].image == "My Amp.png");
        CHECK(readFile(pathFromUtf8(userImagePath(ImageKind::Amp, "My Amp.png"))) == png);
    }

    SUBCASE("another image has the name: the embedded one is added under a new name")
    {
        REQUIRE(deleteUserImage(ImageKind::Amp, "My Amp.png"));
        const std::string other = png + " other";
        REQUIRE(addUserImage(ImageKind::Amp, "My Amp.png", other) == "My Amp.png");
        const std::optional<LoadedPreset> loaded = loadPresetFile(embedded, nullptr);
        REQUIRE(loaded);
        CHECK(loaded->preset.chain.blocks[0].image == "My Amp 2.png");
        CHECK(readFile(pathFromUtf8(userImagePath(ImageKind::Amp, "My Amp 2.png"))) == png);
        CHECK(loaded->preset.chain.blocks[2].image == "Delay.jpg");
    }
}

TEST_CASE("a preset's embedded files only go into the cache, under their real content hash")
{
    PresetFixture fixture;
    const fs::path outside = fixture.root / "outside";
    const std::string realHash = hashBytes("model bytes");

    // a preset written by hand: what its blocks say decides where an embedded file would be extracted
    auto presetWith = [&](const std::string& hash, const std::string& file, const std::string& entry) {
        const std::string path = pathToUtf8(fixture.root / "Hostile.lunar");
        Preset preset;
        BlockState amp { "nam", 0 };
        amp.config = { { "path", file }, { "hash", hash } };
        preset.chain.blocks = { amp };
        mz_zip_archive zip {};
        REQUIRE(mz_zip_writer_init_file(&zip, path.c_str(), 0));
        const std::string json = preset.toJson();
        REQUIRE(mz_zip_writer_add_mem(&zip, "preset.json", json.data(), json.size(), MZ_DEFAULT_COMPRESSION));
        REQUIRE(mz_zip_writer_add_mem(&zip, entry.c_str(), "model bytes", 11, MZ_DEFAULT_COMPRESSION));
        REQUIRE(mz_zip_writer_finalize_archive(&zip));
        mz_zip_writer_end(&zip);
        return loadPresetFile(path, nullptr);
    };

    SUBCASE("a hash that climbs out of the cache")
    {
        const std::string hash = "../../outside";
        const auto loaded = presetWith(hash, "/gone/Amp.nam", "files/" + hash + "/Amp.nam");
        REQUIRE(loaded);
        CHECK(loaded->sources[0] == FileSource::Missing);
        CHECK(!fs::exists(outside));
    }
    SUBCASE("an absolute path as the hash")
    {
        const std::string hash = pathToUtf8(outside);
        const auto loaded = presetWith(hash, "/gone/Amp.nam", "files/" + hash + "/Amp.nam");
        REQUIRE(loaded);
        CHECK(loaded->sources[0] == FileSource::Missing);
        CHECK(!fs::exists(outside));
    }
    SUBCASE("a file name that is a parent folder")
    {
        const auto loaded = presetWith(realHash, "/gone/..", "files/" + realHash + "/..");
        REQUIRE(loaded);
        CHECK(loaded->sources[0] == FileSource::Missing);
    }
    SUBCASE("bytes that don't match the hash they're stored under")
    {
        const std::string other = hashBytes("other bytes");
        const auto loaded = presetWith(other, "/gone/Amp.nam", "files/" + other + "/Amp.nam");
        REQUIRE(loaded);
        CHECK(loaded->sources[0] == FileSource::Missing);
        CHECK(!fs::exists(cacheDir() / "presets" / other));
    }
    SUBCASE("a well-formed one still loads")
    {
        const auto loaded = presetWith(realHash, "/gone/Amp.nam", "files/" + realHash + "/Amp.nam");
        REQUIRE(loaded);
        CHECK(loaded->sources[0] == FileSource::Embedded);
    }
}

TEST_CASE("an exported preset carries a model's sidecar image, which lands next to the extracted copy")
{
    PresetFixture fixture;
    const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + std::string(16, '\0') + "\x08 pixels";
    writeFileAtomic(fixture.root / "lib" / "Amp.PNG", png);
    const std::string embedded = pathToUtf8(fixture.root / "Sidecar.lunar");
    REQUIRE(savePresetFile(embedded, fixture.preset(), true));
    fs::remove_all(fixture.root / "lib");

    const std::optional<LoadedPreset> loaded = loadPresetFile(embedded, nullptr);
    REQUIRE(loaded);
    REQUIRE(loaded->sources[0] == FileSource::Embedded);
    const std::string path = loaded->preset.chain.blocks[0].config["path"];
    const std::string sidecar = findSidecarImage(path);
    CHECK(fs::path(pathFromUtf8(sidecar)).filename() == "Amp.png");
    CHECK(readFile(pathFromUtf8(sidecar)) == png);
    // the IR had none
    CHECK(findSidecarImage(loaded->preset.chain.blocks[1].config["path"]).empty());
}

TEST_CASE("an exported preset never embeds a model from TONE3000, but keeps where it came from")
{
    PresetFixture fixture;
    Preset preset = fixture.preset();
    t3k::BlockOrigin origin;
    origin.toneId = 42;
    origin.modelId = 7;
    origin.title = "Plexi";
    origin.creator = "someone";
    origin.format = "nam";
    preset.chain.blocks[0].config[t3k::kConfigKey] = origin.toJson();
    const std::string exported = pathToUtf8(fixture.root / "FromTone3000.lunar");
    REQUIRE(savePresetFile(exported, preset, true));
    fs::remove_all(fixture.root / "lib");

    const std::optional<LoadedPreset> loaded = loadPresetFile(exported, nullptr);
    REQUIRE(loaded);
    CHECK(loaded->sources[0] == FileSource::Missing); // not in the zip: it's got from TONE3000 again
    CHECK(loaded->sources[1] == FileSource::Embedded); // the IR, the user's own, is
    const std::optional<t3k::BlockOrigin> kept = t3k::blockOrigin(loaded->preset.chain.blocks[0].config);
    REQUIRE(kept);
    CHECK(kept->toneId == 42);
    CHECK(kept->modelId == 7);
    CHECK(kept->creator == "someone");

    // and a TONE3000 block whose model isn't on this computer doesn't stop an export
    preset.chain.blocks[0].config["path"] = "/nowhere/Plexi.nam";
    preset.chain.blocks.resize(1); // the IR's file is gone too now
    CHECK(savePresetFile(exported, preset, true));
}

TEST_CASE("the built-in presets load with their models, and can't be changed")
{
    PresetFixture fixture;
    const std::vector<PresetEntry>& presets = builtinPresets();
    // shipped: projects, the default and Program Changes point at these by name, so never rename or remove one
    for (const char* name : { "Magnetar 5420 Clean", "Magnetar 5420 Chugga", "Magnetar 5420 Dirty", "Arpeggi-Organ", "Chippy",
                              "Fart Blast", "Forest Flute", "MIDI Out", "Mega Chip-Saw", "Saxophone", "Theremin" })
        CHECK(std::count_if(presets.begin(), presets.end(), [&](const PresetEntry& p) { return p.name == name; }) == 1);
    REQUIRE(!presets.empty());
    CHECK(presets.front().path == kFirstPreset);
    // listed folder by folder, each once
    CHECK(std::is_sorted(presets.begin(), presets.end(),
                         [](const PresetEntry& a, const PresetEntry& b) { return a.folder < b.folder; }));

    for (const PresetEntry& entry : presets)
    {
        CAPTURE(entry.name);
        CHECK(isBuiltinPreset(entry.path));
        CHECK(entry.folder == (entry.name.starts_with("Magnetar 5420 ") ? "Magnetar 5420" : "Synth"));
        CHECK(entry.path == "builtin:/Presets/" + entry.name + ".lunar");
        std::string error;
        const std::optional<LoadedPreset> loaded = loadPresetFile(entry.path, nullptr, &error);
        CAPTURE(error);
        REQUIRE(loaded);
        CHECK(readPresetFile(entry.path));
        CHECK(loaded->preset.chain.preset == entry.path);
        CHECK(loaded->preset.chain.validate(BlockRegistry::builtin(), &error));
        CHECK(!loaded->preset.chain.blocks.empty());
        // no EQ in the amps' chains (owner, 2026-12-26: it didn't sound as good as first thought)
        for (const BlockState& block : loaded->preset.chain.blocks)
            CHECK_FALSE(block.typeId.starts_with("eq."));
        for (const FileSource source : loaded->sources)
            CHECK(source == FileSource::Original);
        // on every computer, and up to date: the models are built in, under today's names, with their hashes
        for (const BlockState& block : loaded->preset.chain.blocks)
            if (const std::string file = block.config.value("path", std::string()); !file.empty())
            {
                CHECK(isBuiltinPath(file));
                CHECK(builtinPathNow(file) == file);
                CHECK(hashLibraryFile(file) == block.config.value("hash", std::string()));
            }

        CHECK_FALSE(savePresetFile(entry.path, loaded->preset, false, &error));
        CHECK_FALSE(deletePreset(presetsDir(), entry.path));
        CHECK(renamePreset(presetsDir(), entry.path, "Mine") == RenameResult::Failed);
    }
    CHECK_FALSE(readPresetFile("builtin:/Presets/No Such.lunar"));
    CHECK_FALSE(isBuiltinPreset(pathToUtf8(presetsDir() / "Defaults" / "Mine.lunar")));
}

TEST_CASE("the next and previous preset are the ones beside it in its folder")
{
    const std::vector<PresetEntry> mine { { "/p/A.lunar", "", "A" }, { "/p/B.lunar", "", "B" }, { "/p/C.lunar", "", "C" },
                                          { "/p/Metal/One.lunar", "Metal", "One" } };
    CHECK(neighbourPreset(mine, "/p/A.lunar", 1) == "/p/B.lunar");
    CHECK(neighbourPreset(mine, "/p/C.lunar", 1) == "/p/A.lunar"); // round at the ends
    CHECK(neighbourPreset(mine, "/p/A.lunar", -1) == "/p/C.lunar");
    CHECK(neighbourPreset(mine, "/p/Metal/One.lunar", 1).empty()); // alone in its folder
    // the built-in ones: within Synth, never into the amps
    CHECK(neighbourPreset(mine, "builtin:/Presets/Theremin.lunar", 1) == "builtin:/Presets/Arpeggi-Organ.lunar");
    CHECK(neighbourPreset(mine, "builtin:/Presets/Arpeggi-Organ.lunar", -1) == "builtin:/Presets/Theremin.lunar");
    // a preset in no folder
    CHECK(neighbourPreset(mine, "", 1) == "/p/A.lunar");
    CHECK(neighbourPreset(mine, "/elsewhere/X.lunar", -1) == "/p/Metal/One.lunar");
    CHECK(neighbourPreset({}, "", 1) == kFirstPreset);
}

TEST_CASE("a new instance starts with the user's default preset, else the first built-in one")
{
    PresetFixture fixture;
    const std::string mine = pathToUtf8(fixture.root / "Mine.lunar");
    CHECK(startupPreset("") == kFirstPreset);
    CHECK(startupPreset(mine) == kFirstPreset); // not there
    REQUIRE(savePresetFile(mine, fixture.preset(), false));
    CHECK(startupPreset(mine) == mine);
    CHECK(startupPreset(builtinPresets().back().path) == builtinPresets().back().path);
    CHECK(startupPreset("builtin:/Presets/Gone.lunar") == kFirstPreset);
}

TEST_CASE("a preset exported on Windows finds its embedded files anywhere")
{
    PresetFixture fixture;
    const std::string file = pathToUtf8(fixture.root / "Windows.lunar");
    // as savePresetFile() writes it there: the path with backslashes, the entry by the file's name
    const std::string hash = hashBytes("model bytes");
    for (const char* folder : { "C:\\\\NAM\\\\Marsh!\\\\", "\\\\\\\\server\\\\NAM\\\\", "D:/NAM/" })
    {
        CAPTURE(folder);
        const std::string json = std::string(R"({"version": 1, "chain": {"version": 1, "blocks": [{"type": "nam", "slot": 0,
            "config": {"path": ")") + folder + R"(My Amp.nam", "hash": ")" + hash + R"("}}]}})";
        fs::remove(pathFromUtf8(file));
        mz_zip_archive zip {};
        REQUIRE(mz_zip_writer_init_file(&zip, file.c_str(), 0));
        const std::string bytes = "model bytes", entry = "files/" + hash + "/My Amp.nam";
        REQUIRE(mz_zip_writer_add_mem(&zip, "preset.json", json.data(), json.size(), MZ_DEFAULT_COMPRESSION));
        REQUIRE(mz_zip_writer_add_mem(&zip, entry.c_str(), bytes.data(), bytes.size(), MZ_DEFAULT_COMPRESSION));
        REQUIRE(mz_zip_writer_finalize_archive(&zip));
        mz_zip_writer_end(&zip);

        std::string error;
        const std::optional<LoadedPreset> loaded = loadPresetFile(file, nullptr, &error);
        CAPTURE(error);
        REQUIRE(loaded);
        REQUIRE(loaded->sources.size() == 1);
        CHECK(loaded->sources[0] == FileSource::Embedded);
        const std::string path = loaded->preset.chain.blocks[0].config["path"];
        CHECK(pathFromUtf8(path).filename() == "My Amp.nam");
        CHECK(readFile(pathFromUtf8(path)) == bytes);
    }
}

TEST_CASE("two copies of a file under different names in one exported preset both come back")
{
    PresetFixture fixture;
    const std::string copy = pathToUtf8(fixture.root / "lib" / "Amp copy.nam");
    std::ofstream(pathFromUtf8(copy), std::ios::binary) << "model bytes";
    std::ofstream(fixture.root / "lib" / "Amp.png", std::ios::binary) << "a picture";
    Preset preset;
    BlockState a { "nam", 0 }, b { "nam", 1 };
    a.config = { { "path", fixture.model } };
    b.config = { { "path", copy } };
    preset.chain.blocks = { a, b };
    const std::string file = pathToUtf8(fixture.root / "Twins.lunar");
    REQUIRE(savePresetFile(file, preset, true));
    fs::remove_all(fixture.root / "lib");
    const std::optional<LoadedPreset> loaded = loadPresetFile(file, nullptr);
    REQUIRE(loaded);
    for (int i : { 0, 1 })
    {
        CAPTURE(i);
        CHECK(loaded->sources[static_cast<size_t>(i)] == FileSource::Embedded);
        const std::string path = loaded->preset.chain.blocks[static_cast<size_t>(i)].config["path"];
        CHECK(pathFromUtf8(path).filename() == (i == 0 ? "Amp.nam" : "Amp copy.nam"));
        CHECK(readFile(pathFromUtf8(path)) == "model bytes");
    }
}
