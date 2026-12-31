// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "state/Library.hpp"
#include "state/Paths.hpp"
#include "state/Settings.hpp"
#include "engine/Block.hpp"

#include <algorithm>
#include <filesystem>

using namespace lunarrig;

TEST_CASE("settings round-trip through JSON and a file")
{
    Settings settings;
    settings.namDir = "/home/me/NAM models/ünïcode";
    settings.irDir = "C:\\IRs";
    settings.a2Lite = true;
    settings.normalize = false;
    settings.parallel = false;
    settings.namLevel = -22.0f;
    settings.irLevel = 3.0f;
    settings.theme = "Abyss";
    settings.themeBase = "Light";
    settings.instrument = "bass5";
    settings.tunings = { { "bass5", { 21, 28, 33, 38, 43 } }, { "guitar7", { 33, 40, 45, 50, 55, 59, 64 } } };
    settings.favorites = { "00112233445566778899aabbccddeeff", "ffeeddccbbaa99887766554433221100" };
    settings.embedFiles = false;
    settings.recentPresets = { "/a.lunar", "/b.lunar" };
    settings.defaultPreset = "/presets/Clean/Twin.lunar";
    settings.defaultHumProfile = "Boden 7";
    settings.updateCheck = false;
    settings.updateChannel = "dev";
    settings.touchMode = true;
    settings.tone3000 = false;
    settings.dismissedBuild = 120;
    settings.cabImages = { { "00112233445566778899aabbccddeeff", "4x12-3" }, { "/irs/no hash.wav", "1x10-1" } };
    settings.pedalImages = { { "ffeeddccbbaa99887766554433221100", "pedal-7" } };
    settings.ampImages = { { "ffeeddccbbaa99887766554433221100", "amp-12" } };
    settings.ampColours = { { "kraken", "purple" } };
    settings.blockDefaults = { { "looper", { { "Latency", 14.0f }, { "BPM", 96.0f } } }, { "delay", { { "Mix", 30.5f } } } };
    settings.programPresets = { { 0, "/presets/Clean.lunar" }, { 127, "/presets/Lead/Solo.lunar" } };

    CHECK(Settings::fromJson(settings.toJson()) == settings);

    const auto path = std::filesystem::temp_directory_path() / "lunar-rig-test-settings" / "settings.json";
    std::filesystem::remove_all(path.parent_path());
    REQUIRE(settings.save(path));
    CHECK(Settings::load(path) == settings);
}

TEST_CASE("a default Threshold from before its steps began at A0 keeps its note")
{
    const std::string defaults = R"("blockDefaults": {"autowah": {"Threshold": 16, "Mix": 50}, "talkbox": {"Threshold": 0},
        "laserwhammy": {"Threshold": 49, "Sensitivity": 20}, "compressor": {"Threshold": -20}})";
    const Settings old = Settings::fromJson("{\"version\": 1, " + defaults + "}");
    CHECK(old.blockDefaults.at("autowah").at("Threshold") == 35.0f); // G3
    CHECK(old.blockDefaults.at("autowah").at("Mix") == 50.0f);
    CHECK(old.blockDefaults.at("talkbox").at("Threshold") == 0.0f); // Off
    CHECK(old.blockDefaults.at("laserwhammy").at("Threshold") == 68.0f); // E6
    CHECK(old.blockDefaults.at("laserwhammy").at("Sensitivity") == 20.0f);
    CHECK(old.blockDefaults.at("compressor").at("Threshold") == -20.0f);
    CHECK(Settings::fromJson(old.toJson()) == old); // once
    CHECK(Settings::fromJson("{" + defaults + "}") == old);
    CHECK(Settings::fromJson("{\"version\": 2, " + defaults + "}").blockDefaults.at("autowah").at("Threshold") == 16.0f);
}

TEST_CASE("the instrument and its tuning")
{
    for (const Instrument& instrument : instruments())
        for (const Tuning& tuning : instrument.tunings)
        {
            CHECK(validStrings(instrument, tuning.strings));
            CHECK(tuningName(instrument, tuning.strings) == tuning.name);
        }

    Settings settings;
    CHECK(settings.openStrings() == OpenStrings { 40, 45, 50, 55, 59, 64 });
    settings.setOpenStrings({ 38, 45, 50, 55, 59, 64 });
    CHECK(tuningName(instrumentNamed(settings.instrument), settings.openStrings()) == "Drop D");
    settings.setOpenStrings({ 38, 45, 50, 55, 59 }); // a string short
    CHECK(settings.openStrings().front() == 38);

    // each instrument keeps its own tuning
    settings.instrument = "bass4";
    CHECK(settings.openStrings() == OpenStrings { 28, 33, 38, 43 });
    settings.setOpenStrings({ 28, 33, 38, 44 });
    CHECK(tuningName(instrumentNamed("bass4"), settings.openStrings()) == "Custom");
    settings.instrument = "guitar6";
    CHECK(settings.openStrings().front() == 38);

    // broken values: the 6-string, and standard tuning
    const Settings broken = Settings::fromJson(
        R"({"instrument": "banjo", "tunings": {"guitar6": [1, 2], "guitar7": "x", "bass4": [28, 33, 38, 500], "bass5": [21, 28, 33, 38, 43]}})");
    CHECK(broken.instrument == "guitar6");
    CHECK(broken.tunings.size() == 1);
    CHECK(broken.openStrings() == instruments().front().standard());
    CHECK(Settings::fromJson(R"({"instrument": 7, "tunings": [3]})") == Settings::fromJson("{}"));
}

TEST_CASE("settings fall back to defaults for missing or broken values")
{
    CHECK(Settings::fromJson("") == Settings {});
    CHECK(Settings::fromJson("not json") == Settings {});
    CHECK(Settings::fromJson("[1, 2]") == Settings {});
    CHECK(Settings::load(std::filesystem::temp_directory_path() / "lunar-rig-no-such-settings.json") == Settings {});

    const Settings partial = Settings::fromJson(R"({"namDir": "/nam", "theme": 7, "a2Lite": true})");
    CHECK(partial.namDir == "/nam");
    CHECK(partial.a2Lite);
    CHECK(partial.theme == "Glacier"); // wrong type: default
    CHECK(partial.normalize);

    // levels are clamped to their ranges; a wrong type keeps the default
    const Settings levels = Settings::fromJson(R"({"namLevel": -100, "irLevel": 1e39})");
    CHECK(levels.namLevel == Settings::kNamLevelMin);
    CHECK(levels.irLevel == Settings::kIrLevelMax);
    CHECK(Settings::fromJson(R"({"namLevel": "loud", "irLevel": null})").namLevel == -18.0f);
    CHECK(Settings {}.namLevel == NormalizeLevels {}.namDb);
    CHECK(Settings {}.irLevel == NormalizeLevels {}.irDb);
}

TEST_CASE("the tour shows by itself only to someone who never had settings")
{
    CHECK_FALSE(Settings {}.tourSeen);
    CHECK_FALSE(Settings::load(std::filesystem::temp_directory_path() / "lunar-rig-no-such-settings.json").tourSeen);
    CHECK(Settings::fromJson(R"({"version": 1, "namDir": "/nam"})").tourSeen); // from before the tour

    // changed while the tour is still open (its folder step): not seen yet
    Settings settings;
    settings.namDir = "/nam";
    CHECK_FALSE(Settings::fromJson(settings.toJson()).tourSeen);
    settings.tourSeen = true;
    CHECK(Settings::fromJson(settings.toJson()).tourSeen);
}

TEST_CASE("paths convert to and from UTF-8")
{
    const std::string text = "/tmp/ämp — 1.nam";
    CHECK(pathToUtf8(pathFromUtf8(text)) == text);
}

TEST_CASE("paths show the home folder as ~")
{
    const std::string home = "/home/me";
    CHECK(shortenHomePath("/home/me/NAM", home) == "~/NAM");
    CHECK(shortenHomePath("/home/me/NAM/amps.zip!/inner/a.nam", home) == "~/NAM/amps.zip!/inner/a.nam");
    CHECK(shortenHomePath("/home/me", home) == "~");
    CHECK(shortenHomePath("/home/me/NAM", "/home/me/") == "~/NAM");
    CHECK(shortenHomePath("/home/me2/NAM", home) == "/home/me2/NAM");
    CHECK(shortenHomePath("/opt/NAM", home) == "/opt/NAM");
    CHECK(shortenHomePath("/opt/NAM", "/") == "/opt/NAM");
    CHECK(shortenHomePath("", home).empty());

    CHECK(expandHomePath("~/NAM", home) == "/home/me/NAM");
    CHECK(expandHomePath("~", home) == "/home/me");
    CHECK(expandHomePath("~other/NAM", home) == "~other/NAM");
    CHECK(expandHomePath("/opt/~/NAM", home) == "/opt/~/NAM");
    CHECK(expandHomePath(shortenHomePath("/home/me/IRs", home), home) == "/home/me/IRs");
}

TEST_CASE("recent presets: most recent first, no duplicates, bounded")
{
    Settings settings;
    for (int i = 0; i < 12; ++i)
        settings.addRecentPreset("/p" + std::to_string(i));
    settings.addRecentPreset("/p5");
    REQUIRE(settings.recentPresets.size() == Settings::kMaxRecentPresets);
    CHECK(settings.recentPresets[0] == "/p5");
    CHECK(settings.recentPresets[1] == "/p11");
    CHECK(std::count(settings.recentPresets.begin(), settings.recentPresets.end(), "/p5") == 1);
}

TEST_CASE("a Program Change loads one preset, and a preset answers one Program Change")
{
    Settings settings;
    settings.assignProgram("/p/A.lunar", 3);
    settings.assignProgram("/p/B.lunar", 4);
    CHECK(settings.programFor("/p/A.lunar") == 3);
    CHECK(settings.programFor("/p/C.lunar") == -1);

    settings.assignProgram("/p/B.lunar", 3); // takes 3 from A, gives up 4
    CHECK(settings.programFor("/p/A.lunar") == -1);
    CHECK(settings.programFor("/p/B.lunar") == 3);
    CHECK(settings.programPresets.size() == 1);

    settings.assignProgram("/p/B.lunar", -1);
    CHECK(settings.programPresets.empty());
    settings.assignProgram("/p/B.lunar", 128); // out of range: nothing
    CHECK(settings.programPresets.empty());

    // a hand-edited file: what's wrong is left out, the rest kept
    const Settings read = Settings::fromJson(R"({ "programPresets": [ { "program": 5, "path": "/ok.lunar" },
        { "program": 200, "path": "/x" }, { "program": -1, "path": "/x" }, { "program": 6 }, "junk",
        { "program": 1e30, "path": "/x" }, { "program": 7, "path": 3 } ], "parallel": false })");
    CHECK(read.programPresets == std::map<int, std::string> { { 5, "/ok.lunar" } });
    CHECK_FALSE(read.parallel);
}

TEST_CASE("what was picked for the built-in models under their old name follows them to the new one")
{
    const Settings settings = Settings::fromJson(R"({
        "favorites": ["2597caaaae90bf1363cbc4e75cbc35c1", "0123"],
        "ampImages": { "magnetar3844": "lhead-3", "kraken": "lhead-4" }, "ampColours": { "magnetar3844": "Blue" } })");
    const std::vector<LibraryEntry>& models = builtinNamEntries();
    const auto clean = std::find_if(models.begin(), models.end(), [](const LibraryEntry& e) { return e.name == "Magnetar 5420 Combo Green II"; });
    REQUIRE(clean != models.end());
    CHECK(settings.favorites == std::set<std::string> { clean->hash, "0123" });
    CHECK(settings.ampImages == std::map<std::string, std::string> { { "magnetar5420", "lhead-3" }, { "kraken", "lhead-4" } });
    CHECK(settings.ampColours == std::map<std::string, std::string> { { "magnetar5420", "Blue" } });
}
