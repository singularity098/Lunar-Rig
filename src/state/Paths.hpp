// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace lunarrig {

// Per-user directories. Linux: $XDG_CONFIG_HOME/lunar-rig (~/.config/lunar-rig) and $XDG_CACHE_HOME/lunar-rig
// (~/.cache/lunar-rig). Windows: %APPDATA%\Lunar Rig and %LOCALAPPDATA%\Lunar Rig\Cache.
// LUNAR_RIG_CONFIG_DIR and LUNAR_RIG_CACHE_DIR override them (used by the tests).
std::filesystem::path configDir();
std::filesystem::path cacheDir();

// Paths travel as UTF-8 strings (state, JSON); these convert without going through the system code page
std::filesystem::path pathFromUtf8(const std::string& utf8);
std::string pathToUtf8(const std::filesystem::path& path);

// File names on Linux are any bytes, and those in zips often in the DOS code page: names that go into JSON (projects,
// presets, settings) must be valid UTF-8
bool isValidUtf8(std::string_view text);
std::string utf8FromCp437(std::string_view text);

// Names Windows keeps for devices, whatever their extension or case: "CON", "nul.lunar", "COM1.nam". A file or folder
// can't have one there, so nothing we make has one on any system. withoutDeviceName() puts a "_" before one.
bool isWindowsDeviceName(std::string_view name);
std::string withoutDeviceName(std::string name);

// Paths as the UI shows them: the home folder as "~" ("/home/me/NAM" -> "~/NAM"), and back for paths typed that
// way. With `home` empty they use the user's home folder ($HOME, else %USERPROFILE%).
std::string shortenHomePath(const std::string& utf8, const std::string& home = {});
std::string expandHomePath(const std::string& utf8, const std::string& home = {});

// Writes through a temporary file and a rename, so readers never see a half-written file
bool writeFileAtomic(const std::filesystem::path& path, const std::string& contents);
std::optional<std::string> readFile(const std::filesystem::path& path);

} // namespace lunarrig
