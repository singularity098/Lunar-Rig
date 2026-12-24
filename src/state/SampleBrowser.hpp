// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunarrig {

// The Sampler's sample browser (owner, 2026-12-13): a folder, a .zip or an Akai MPC expansion (.xpn, which is a zip)
// explored a level at a time, its samples picked with a click. A location is one of:
//   a folder:                 "/home/me/Samples"
//   the top of an archive:    "/home/me/Packs/Drums.xpn!/"
//   a folder in an archive:   "/home/me/Packs/Drums.xpn!/Samples/Kicks"
//   the sounds that come with the plugin: "builtin:/Sounds" (kBuiltinSounds, Library.hpp; owner, 2026-12-24)
// A sample inside an archive is a library path ("Drums.xpn!/Samples/Kick.wav", Library.hpp), which the Sampler loads
// as it is. Archives inside archives aren't opened.
struct SampleBrowserItem {
    enum class Kind { Folder, Archive, Sample };
    Kind kind = Kind::Sample;
    std::string name;     // as shown: the file or folder name
    std::string location; // Folder and Archive: the location it opens; Sample: its path
};

// The most items a location lists (the rest are left out), so a huge folder or a hostile zip can't stall the UI
constexpr size_t kMaxSampleBrowserItems = 5000;

// A file name the Sampler can play, by its extension: .wav, .wave, .aif, .aiff, .aifc, .flac, .mp3
bool isSampleFileName(std::string_view name);
// A file name the browser opens like a folder: .zip, .xpn
bool isSampleArchiveName(std::string_view name);

// What a location holds: its folders and archives first, then its samples, each in natural order ("Kick 2" before
// "Kick 10"); hidden files and macOS's resource forks left out. nullopt if it can't be read (gone, not a folder, a
// broken archive).
std::optional<std::vector<SampleBrowserItem>> listSampleLocation(const std::string& location);

// The location a sample is in ("Drums.xpn!/Samples" for "Drums.xpn!/Samples/Kick.wav", the folder for a plain path)
std::string sampleLocationOf(const std::string& samplePath);

// The location above this one (the folder holding an archive for the top of one); the same location at the top of the
// file system
std::string parentSampleLocation(const std::string& location);

// A location as the browser opens it: a path to an archive becomes the top of it, a folder loses its trailing slash
std::string normalizeSampleLocation(const std::string& location);

// The sample `delta` places after this one in its location (wrapping round), or nullopt if there's none other
std::optional<std::string> stepSample(const std::string& samplePath, int delta);

// The location's name as the browser's title shows it: "Drums.xpn › Samples › Kicks", "Samples"
std::string sampleLocationTitle(const std::string& location);

// Natural order, case ignored: runs of digits compare as numbers
bool naturalLess(std::string_view a, std::string_view b);

} // namespace lunarrig
