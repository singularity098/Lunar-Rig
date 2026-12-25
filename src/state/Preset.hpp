// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "state/ChainState.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunarrig {

// A preset: the chain (blocks, values, MIDI map) plus the global controls that belong to a sound.
//
// File (.lunar): a zip with preset.json and, when saved with "embed files", every file the chain uses
// (NAM models and IRs) under files/<content hash>/<file name>, and the user's own block images it uses under
// images/<amps|cabs|pedals>/<id>, so it can be shared.
struct Preset {
    static constexpr int kVersion = 1;
    static constexpr const char* kExtension = ".lunar";
    // What presets were saved as for a while on 2026-12-22: still opened, listed and saved in place;
    // new files get kExtension, and renaming a preset moves it to that
    static constexpr const char* kOldExtension = ".lunarrig";

    ChainState chain;
    std::map<std::string, float> globals; // by parameter symbol (see presetGlobalParams)

    std::string toJson() const;
    static std::optional<Preset> fromJson(std::string_view json, std::string* error = nullptr);
};

// The global parameters a preset stores: input mode, input, bass, middle, treble, output, limiter and the
// split's merge controls
const std::vector<uint32_t>& presetGlobalParams();

bool savePresetFile(const std::string& path, const Preset& preset, bool embedFiles, std::string* error = nullptr);

// How a block's file was found when loading a preset
enum class FileSource { Original, Embedded, Library, Missing };

struct LoadedPreset {
    Preset preset;
    std::vector<FileSource> sources; // one per block (Original for blocks without a file)
};

// Loads a preset file and resolves each block's file: the original path if it still exists, else the embedded
// copy (extracted to the cache directory), else a library file with the same content hash (`findByHash` returns
// its path or ""), else the block keeps its path and is reported Missing. Embedded block images are added to the
// user's image libraries (UserImages.hpp), and the blocks take their ids there.
std::optional<LoadedPreset> loadPresetFile(const std::string& path,
                                           const std::function<std::string(const std::string& hash)>& findByHash,
                                           std::string* error = nullptr);

// Only a preset file's preset.json, nothing extracted or resolved (the global values of a preset the DSP loaded)
std::optional<Preset> readPresetFile(const std::string& path, std::string* error = nullptr);

// The user's preset folder, presets/ in configDir(). Save keeps presets here, in subfolders if wanted, without the
// files they use; Export writes a copy anywhere, with the files embedded so it can be shared.
std::filesystem::path presetsDir();

// The presets that come with Lunar Rig (resources/presets/; owner, 2026-12-25), at "builtin:/Presets/<name>.lunar": loaded
// by the functions above like any other, never saved over, renamed or deleted. The first one listed is kFirstPreset.
constexpr std::string_view kBuiltinPresets = "builtin:/Presets/";
constexpr std::string_view kFirstPreset = "builtin:/Presets/Magnetar 5420 Clean.lunar";
bool isBuiltinPreset(std::string_view path);
// The amps the built-in presets are for, each a folder in Defaults (owner, 2026-12-25). A preset's name starts with its
// amp's; the folder is only how they're listed, not part of their path (so no two built-in presets share a name).
constexpr std::string_view kBuiltinPresetAmps[] = { "Magnetar 5420" };
// The folder after them: the synths and instruments (resources/presets/Synth/; owner, 2026-12-25)
constexpr std::string_view kBuiltinSynthFolder = "Synth";

// The preset a new plugin instance starts with: the user's default (Settings::defaultPreset), or kFirstPreset if there's
// none or its file is gone
std::string startupPreset(const std::string& userDefault);

struct PresetEntry {
    std::string path;   // UTF-8
    std::string folder; // relative to the preset folder, '/'-separated; "" at the top
    std::string name;   // file name without the extension
};

// The built-in presets, folder by folder: their amp's name (kBuiltinPresetAmps), then kBuiltinSynthFolder
const std::vector<PresetEntry>& builtinPresets();

// The preset after (delta > 0) or before `current` in its own folder, going round at the ends, in the order the preset
// menu lists them (`mine` is listPresets()'). From a preset that's in no folder (none, or a file opened from elsewhere):
// the user's first or last one, or a built-in one if they have none. "" when there's no other in the folder.
std::string neighbourPreset(const std::vector<PresetEntry>& mine, const std::string& current, int delta);

// Every preset under `dir`, sorted by folder and then name (ignoring case)
std::vector<PresetEntry> listPresets(const std::filesystem::path& dir);

// Every subfolder of `dir`, relative and '/'-separated, sorted (ignoring case)
std::vector<std::string> listPresetFolders(const std::filesystem::path& dir);

// The file for a preset called `name` in `folder` ('/'-separated, relative to `dir`; "" for the top). Spaces around
// the name and each folder are trimmed. Nullopt for an empty name, or a name or folder that can't be a file name on
// Linux and Windows ("..", or one of < > : " / \ | ? *).
std::optional<std::filesystem::path> presetPath(const std::filesystem::path& dir, const std::string& folder,
                                                const std::string& name);

// Deletes the preset file `path` (UTF-8), which must be a preset somewhere inside `dir` (Manage Presets). False,
// with nothing deleted, for anything else or when the file can't be removed.
bool deletePreset(const std::filesystem::path& dir, const std::string& path);

// Renames the preset file `path` (UTF-8), a preset somewhere inside `dir`, to `newName` in the same folder (Manage
// Presets; owner, 2026-11-08). The name is trimmed and checked like presetPath()'s. On Renamed, *newPath (if given)
// is the file's new path (UTF-8); the same name is Renamed with nothing changed. Nothing is changed otherwise.
enum class RenameResult { Renamed, InvalidName, Exists, Failed };
RenameResult renamePreset(const std::filesystem::path& dir, const std::string& path, const std::string& newName,
                          std::string* newPath = nullptr);

// Moves the preset file `path` (UTF-8), a preset somewhere inside `dir`, to `folder` ('/'-separated, relative to `dir`;
// "" for the top), which must be there already (Manage Presets; owner, 2026-12-25). Never over another preset. On
// Renamed, *newPath (if given) is the file's new path; its own folder is Renamed with nothing changed.
RenameResult movePreset(const std::filesystem::path& dir, const std::string& path, const std::string& folder,
                        std::string* newPath = nullptr);

// Makes the folder `folder` ('/'-separated, relative to `dir`), with the folders above it, its names checked like
// presetPath()'s. The folder as listPresetFolders() has it, also when it was there already; nullopt otherwise.
std::optional<std::string> createPresetFolder(const std::filesystem::path& dir, const std::string& folder);

// Removes the folder `folder` (as listPresetFolders() has it) if there's nothing in it at all. False, with nothing
// removed, otherwise.
bool deletePresetFolder(const std::filesystem::path& dir, const std::string& folder);

// Whether `path` is somewhere inside `dir`
bool isInsideDir(const std::filesystem::path& dir, const std::filesystem::path& path);

} // namespace lunarrig
