// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace xythos {

// Global per-user settings and favorites, shared by every plugin instance: one JSON file in configDir().
// Every open UI reloads it when it changes on disk.
struct Settings {
    static constexpr int kVersion = 1;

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
    // The look (ink::themes(); owner, 2026-11-08): a theme's name, Iris to start. It replaced the accent colour and the
    // highlight style and colours ("accent", "accentColor", "highlightStyle", "highlightColors", "savedColors"),
    // which are ignored now.
    std::string theme = "Glacier";
    // The gear's look (owner, 2026-12-09: "Gear type: Normal or Alien"): false shows the gear rendered after real makers'
    // (tools/blender/render_lineup.py), true the alien Krea-2 photos from before, for every block
    bool alienGear = false;
    // The rendered pedals' colours (owner, 2026-12-10; pedals::schemeNames()): "Match theme" (the theme's scheme),
    // "Original", "Blackout", "Neon Noir", "Monochrome + Red", or a theme's scheme by its name
    std::string pedalScheme = "Match theme";
    std::set<std::string> favorites; // content hashes (XXH3-128, hex)
    bool embedFiles = true;      // exported presets carry the files they use (saved ones never do)
    std::string defaultPreset;   // loaded into new plugin instances; empty for none
    std::vector<std::string> recentPresets; // most recent first
    bool checkUpdates = true;    // ask GitHub once a day for a newer release (src/state/UpdateCheck.hpp)
    // Touch mode (owner, 2026-11-08: a touchscreen on the pedalboard): a long press acts as a right-click (or shows the
    // help), dragging scrolls the chain and lists, taps reach controls a little outside them, no hover help
    bool touchMode = false;
    // TONE3000 in Add Block and Settings (owner, 2026-12-07; on by default, off hides it)
    bool tone3000 = true;
    std::string dismissedUpdate; // the release whose banner was closed: it and older ones stay hidden
    std::map<std::string, std::string> cabImages; // IR content hash -> the built-in cab image the user picked for it
    // NAM pedal content hash -> the generic pedal image picked for it; also "type:<typeId>" -> the rendered pedal a
    // block type shows in the Real look (owner, 2026-12-09: alternates to pick from)
    std::map<std::string, std::string> pedalImages;
    std::map<std::string, std::string> ampImages;   // NAM amp content hash -> the amp head image picked for it
    // The user's own defaults for new blocks (the block panel's Set as Default; owner, 2026-10-31): block typeId ->
    // control name -> value, in the control's units. Controls not listed keep the type's default.
    std::map<std::string, std::map<std::string, float>> blockDefaults;
    // MIDI Program Change -> preset (Manage Presets; owner, 2026-11-02): a footswitch sending Program Change n loads
    // the preset at programPresets[n] (a path, UTF-8), on any MIDI channel, with or without the plugin window open.
    // Programs are 0..127 as sent; at most one preset per program. A Program Change learned onto a control in the
    // chain's MIDI map wins over this.
    std::map<int, std::string> programPresets;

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

} // namespace xythos
