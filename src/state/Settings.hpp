// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "state/Instrument.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lunarrig {

// Global per-user settings and favorites, shared by every plugin instance: one JSON file in configDir().
// Every open UI reloads it when it changes on disk.
struct Settings {
    static constexpr int kVersion = 2; // 2: the Thresholds in blockDefaults are steps from A0 (NoteThreshold.hpp)

    std::string namDir;          // library folders (UTF-8), empty if not set
    std::string irDir;
    bool a2Lite = false;         // default A2 size for new NAM blocks
    bool normalize = true;       // default normalization for new NAM and IR blocks
    // The levels normalized blocks are brought to, in dB (owner, 2026-11-25), for every block in every project on
    // this computer: a NAM model's stored loudness becomes namLevel (-30..-6), an IR plays at irLevel on a guitar
    // amp's spectrum (-12..+12). The defaults are NormalizeLevels' (src/engine/Block.hpp).
    float namLevel = -18.0f;
    float irLevel = 0.0f;
    static constexpr float kNamLevelMin = -30.0f, kNamLevelMax = -6.0f;
    static constexpr float kIrLevelMin = -12.0f, kIrLevelMax = 12.0f;
    bool parallel = true;        // run split branch B on a second core
    // The look (ink::themes(); owner, 2026-11-08): a theme's name, Glacier to start (owner, 2026-12-23). It replaced the accent colour and the
    // highlight style and colours ("accent", "accentColor", "highlightStyle", "highlightColors", "savedColors"),
    // which are ignored now.
    std::string theme = "Glacier";
    // How dark the window is (ink::kBaseNames; owner, 2026-12-28): Darker, as it always was, to Lighter
    std::string themeBase = "Darker";
    // (The gear type, "alienGear", and the pedal colour schemes, "pedalScheme", are gone, owner 2026-12-10: alien
    // pedals with real amps and cabinets only; their keys are ignored.)
    // What the user plays (an Instrument's id), and each instrument's tuning, by id; one without an entry is in its
    // standard tuning. A display setting: the fretboard's strings.
    std::string instrument = "guitar6";
    std::map<std::string, OpenStrings> tunings;
    std::set<std::string> favorites; // content hashes (XXH3-128, hex)
    bool embedFiles = true;      // exported presets carry the files they use (saved ones never do)
    std::string defaultPreset;   // loaded into new plugin instances; empty: the first built-in one (startupPreset())
    // The hum profile (its name in hum-profiles/) the Hum Eliminator takes whenever it's switched on, in every
    // project, instead of learning the hum afresh (owner, 2026-12-24); empty for none
    std::string defaultHumProfile;
    std::vector<std::string> recentPresets; // most recent first
    // The daily update check (src/state/UpdateCheck.hpp): on or off, unset until the user picks (then on, except in a
    // local build), and its channel, "release" or "dev", empty to follow the build's own
    std::optional<bool> updateCheck;
    std::string updateChannel;
    // Touch mode (owner, 2026-11-08: a touchscreen on the pedalboard): a long press acts as a right-click (or shows the
    // help), dragging scrolls the chain and lists, taps reach controls a little outside them, no hover help
    bool touchMode = false;
    // TONE3000 in Add Block and Settings (owner, 2026-12-07; on by default, off hides it)
    bool tone3000 = true;
    // The tour of the plugin (owner, 2026-12-26) was shown and closed: it opens by itself only until then. Settings saved
    // before there was one count as shown: that user knows the plugin.
    bool tourSeen = false;
    int dismissedBuild = 0;      // the build whose update notice was closed: it and older ones stay hidden
    std::map<std::string, std::string> cabImages; // IR content hash -> the built-in cab image the user picked for it
    // NAM pedal content hash -> the generic pedal image picked for it; also "type:<typeId>" -> the rendered pedal a
    // block type shows in the Real look (owner, 2026-12-09: alternates to pick from)
    std::map<std::string, std::string> pedalImages;
    std::map<std::string, std::string> ampImages;   // the amp a NAM file is of -> the image picked for it (pickAmpImage())
    // ... -> the colour picked for its face's light (owner, 2026-12-24): kAmpColours or kAmpColourOwn (ampFaceColour()); none: automatic
    std::map<std::string, std::string> ampColours;
    // The user's own defaults for new blocks (the block panel's Set as Default; owner, 2026-10-31): block typeId ->
    // control name -> value, in the control's units. Controls not listed keep the type's default.
    std::map<std::string, std::map<std::string, float>> blockDefaults;
    // MIDI Program Change -> preset (Manage Presets; owner, 2026-11-02): a footswitch sending Program Change n loads
    // the preset at programPresets[n] (a path, UTF-8), on any MIDI channel, with or without the plugin window open.
    // Programs are 0..127 as sent; at most one preset per program. A Program Change learned onto a control in the
    // chain's MIDI map wins over this.
    std::map<int, std::string> programPresets;

    // The open strings of the instrument that's played, lowest first
    const OpenStrings& openStrings() const;
    // Tunes it; anything that can't be its strings is ignored
    void setOpenStrings(const OpenStrings& strings);

    // The program a preset answers to, or -1
    int programFor(const std::string& presetPath) const;
    // Assigns `program` (0..127) to the preset, taking it from any other preset and replacing the preset's old one;
    // -1 removes the preset's assignment
    void assignProgram(const std::string& presetPath, int program);

    static constexpr size_t kMaxRecentPresets = 8;
    void addRecentPreset(const std::string& path);

    std::string toJson() const;
    // Missing or invalid fields keep their defaults
    static Settings fromJson(std::string_view json);

    static std::filesystem::path defaultPath();
    static Settings load(const std::filesystem::path& path = defaultPath());
    bool save(const std::filesystem::path& path = defaultPath()) const;

    bool operator==(const Settings&) const = default;
};

} // namespace lunarrig
