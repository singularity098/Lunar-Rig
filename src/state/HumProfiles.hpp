// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace lunarrig {

// The Hum Eliminator's profiles (owner, 2026-12-20: "I save one and call it 'Boden 7 Neck'"): what a block has learnt
// (Block::learnt(), the hum of a guitar and room) saved under a name, one file each in hum-profiles/ in the config dir, to
// be loaded into any Hum Eliminator later. A file is
//   { "format": "lunar-rig-hum-profile", "version": 1, "name": "Boden 7 Neck", "learnt": { ...Block::learnt()... } }
// A stacked profile (2026-12-21) holds several hums, another guitar's or room's: its learnt part has the others under
// "stack".
// The learnt part is checked by the block when it takes it (stackFromJson() in HumEliminatorBlock.cpp).

std::filesystem::path humProfilesDir();

struct HumProfileEntry {
    std::string name; // the file's stem, which is the profile's name
    std::string path; // UTF-8
};

// Every profile in `dir`, sorted by name (ignoring case)
std::vector<HumProfileEntry> listHumProfiles(const std::filesystem::path& dir);

// The file for a profile called `name` (trimmed) in `dir`; nullopt for a name that can't be a file name on Linux and
// Windows (empty, "..", ends with a dot, or one of < > : " / \ | ? *)
std::optional<std::filesystem::path> humProfilePath(const std::filesystem::path& dir, const std::string& name);

// The file's text for `learnt` (an object) under `name`
std::string encodeHumProfile(const std::string& name, const nlohmann::json& learnt);

// What a profile file holds: its learnt part, or nullopt if it isn't a profile. Hostile until checked: only the
// envelope is checked here (the block checks the rest).
std::optional<nlohmann::json> decodeHumProfile(const std::string& text);

// The mains frequency (50 or 60) a learnt part was learnt at, or 0 if it doesn't say
double humProfileMains(const nlohmann::json& learnt);

// How many hums a learnt part holds: 1, more for a stacked profile (owner, 2026-12-21; its "stack", the
// layers after the first: stackHumLearnt() in HumEliminatorBlock.hpp), 0 if it has no hum. The envelope only, for
// showing; the block checks the rest.
int humProfileLayers(const nlohmann::json& learnt);

// A number for the profile called `name` (trimmed), which a host parameter can carry (1..16777215, exact in a float):
// how the plugin tells the UI which profile the Hum Eliminator took as its default (kParamHumDefault)
int humProfileId(const std::string& name);

// The profile in `dir` with that number, "" if there's none
std::string humProfileWithId(const std::filesystem::path& dir, int id);

// The learnt part of the profile called `name` in `dir`, or nullopt if it isn't there, can't be read or isn't a profile
std::optional<nlohmann::json> readHumProfile(const std::filesystem::path& dir, const std::string& name);

// Writes and deletes a profile file inside `dir` (a path elsewhere is refused)
bool saveHumProfile(const std::filesystem::path& file, const std::string& name, const nlohmann::json& learnt);
bool deleteHumProfile(const std::filesystem::path& dir, const std::string& path);

// Where the plugin puts what a block has learnt when the UI asks for it to save a profile (Hum Profile Export)
std::filesystem::path learntExportFile(uint32_t instanceId);

// Profile files bigger than this aren't read (a hum is about 17 KB, a stereo stack of six about 200)
constexpr size_t kMaxHumProfileBytes = 256 * 1024;

} // namespace lunarrig
