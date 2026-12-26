// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace lunarrig {

// The NAM and IR library: scanning folders (also inside .zip files), content hashes.
//
// A file inside a zip is addressed as "<archive path>!/<path inside the archive>", e.g.
// "/home/me/NAM/Pack.zip!/Amps/Clean.nam". Blocks can use such paths directly: they're extracted to the cache
// directory when loaded.

enum class LibraryKind { Nam, Ir };

// What a NAM model captures, from its metadata's gear_type: NAM's trainer writes amp, pedal, pedal_amp, amp_cab,
// amp_pedal_cab, preamp and studio; TONE3000 amp, amp-cab, pedal, outboard, cab, space and experimental (and, in older
// files, full-rig and ir). Unknown when the file doesn't say.
enum class NamGear { Unknown, AmpCab, Amp, Cab, Pedal, Outboard, Space, Experimental };

NamGear namGear(std::string_view gearType);
// What a NAM file's path says about the rig it captures, for files whose metadata doesn't (owner, 2026-11-03: A1
// files often say only "amp", or nothing): the file name first, then its folders from the closest out. FullRig for an
// amp with its cab ("full rig", "combo", "stack", "amp+cab", "with cab", a cab size like "4x12", a mic like "SM57" or
// "mic'd"), Head for the amp alone ("head", "amp only", "no cab", "DI", "direct", "preamp"), else Unknown. When a
// name says both, "no cab" and the like win over the full rig's words, which win over "head".
enum class RigInName { Unknown, Head, FullRig };
RigInName rigInName(std::string_view path);

// What a NAM file captures, from its metadata's gear type and, where that leaves it open, its path: a model that says
// it's an amp (or says nothing) is an Amp + Cab when its path says it's a full rig, and an Amp Head when its path says
// it's the amp alone. Other gear types are taken as written.
NamGear namGear(std::string_view gearType, std::string_view path);

// "Amp + Cab", "Amp Head", "Cabinet", "Pedal", "Outboard", "Spaces", "Experimental"; "" for Unknown
const char* namGearName(NamGear gear);

// What a .nam file says about itself
struct NamFileInfo {
    std::string info;     // "make model", or the model's name
    std::string gearType; // metadata gear_type as written (namGear() reads it)
    std::string arch;     // "A1 Standard" (Lite, Feather, Nano; "A1" for other sizes), "A2", "LSTM", ...; "" if unreadable
    int sampleRate = 0;   // the rate it was trained at (its "sample_rate"), Hz; 0 if it doesn't say
    bool hasLoudness = false; // its metadata gives a loudness, which Normalize levels it by
};

NamFileInfo describeNamFile(std::string_view bytes);

constexpr std::string_view kArchiveSeparator = "!/";

struct ArchivePath {
    std::string archive; // the .zip file
    std::string entry;   // path inside it, '/'-separated
};

// Splits "a.zip!/b/c.nam" (or "a.xpn!/..."); nullopt for a plain path, one with a folder called "Loud!" included
std::optional<ArchivePath> splitArchivePath(const std::string& path);

// The files in a zip (any extension: .zip, .xpn...), '/'-separated, their names as UTF-8, directories left out; at most
// `maxEntries` of them. nullopt if it isn't a zip that can be read.
std::optional<std::vector<std::string>> listArchiveFiles(const std::string& archivePath, size_t maxEntries);

// One file of a zip, by the name listArchiveFiles() gives it, whatever the archive is called (a preset)
std::optional<std::string> readArchiveFile(const std::string& archivePath, const std::string& entry);

struct LibraryEntry {
    std::string path;   // absolute (UTF-8); see the zip form above
    std::string name;   // file name without extension
    std::string folder; // folder relative to the library root ('/'-separated, a zip counts as a folder), "" at the top
    std::string hash;   // content hash: XXH3-128 of the file's bytes, 32 hex digits
    std::string info;   // short description from the file's metadata, e.g. "Fender Deluxe"
    std::string gearType; // NAM: metadata gear_type, as written (namGear())
    std::string arch;     // NAM: the architecture, e.g. "A1 Standard" or "A2" (describeNamFile())
    int sampleRate = 0;   // NAM: the rate it was trained at, 0 if unknown (describeNamFile())
    bool hasLoudness = false; // NAM: its metadata gives a loudness (describeNamFile())
    uint64_t size = 0;  // bytes
    int64_t mtime = 0;  // modification time (of the archive, for zip entries)

    bool operator==(const LibraryEntry&) const = default;
};

// The models built into the plugin (state/BuiltinNams.hpp) are library files too, at "builtin:/<file name>": the same
// path on every computer. Everything below that takes a path takes these.
constexpr std::string_view kBuiltinPrefix = "builtin:/";
// The Sampler's built-in sounds are in this folder of them ("builtin:/Sounds/Nyan.flac"); SampleBrowser lists it
constexpr std::string_view kBuiltinSounds = "builtin:/Sounds";
// The folder the NAM library lists them in, and the name it's shown by, "Defaults" (owner, 2026-12-25; was "Included with
// Lunar Rig"). They differ so that a folder of the user's own called Defaults stays theirs.
constexpr const char* kBuiltinFolder = "builtin:";
constexpr const char* kDefaultsTitle = "Defaults";

bool isBuiltinPath(std::string_view path);

// A built-in model's path under today's name, "Magnetar 5420 ..." (owner, 2026-12-25): they were "Regolith 3844 ...",
// "Honeycomb 3844 ..." and "Magnetar 3844 ..." before, and what was saved then still finds them. Other paths as they are
std::string builtinPathNow(std::string_view path);

// The built-in models as library entries, in kBuiltinFolder. Described once, when first asked for (some 10 ms).
const std::vector<LibraryEntry>& builtinNamEntries();

// Whether a library file exists (for a file inside a zip: whether the zip does)
bool libraryFileExists(const std::string& path);

// XXH3-128 of `bytes`, as 32 lowercase hex digits
std::string hashBytes(std::string_view bytes);

// Reads a whole library file, also from inside a zip
std::optional<std::string> readLibraryFile(const std::string& path);

// The content hash of a library file
std::optional<std::string> hashLibraryFile(const std::string& path);

// A path that can be opened directly: a plain path is returned as is; a file inside a zip is extracted to the
// cache directory first (and reused while it's there), and so is a built-in model. Non-RT; may take a while for large files.
std::optional<std::string> materializeLibraryFile(const std::string& path);

// Cache of hashes and metadata from the last scan, so a rescan only reads new or changed files.
// One index per library kind, stored as JSON in the cache directory.
class LibraryIndex {
public:
    static std::filesystem::path defaultPath(LibraryKind kind);

    void load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path) const;

    // The cached entry for `path`, if its size and modification time still match
    const LibraryEntry* find(const std::string& path, uint64_t size, int64_t mtime) const;
    // A file with this content hash from the last scan, if any (it may have gone since)
    const LibraryEntry* findByHash(const std::string& hash) const;
    void put(const LibraryEntry& entry) { fEntries[entry.path] = entry; }
    void clear() { fEntries.clear(); }
    size_t size() const { return fEntries.size(); }

private:
    std::unordered_map<std::string, LibraryEntry> fEntries;
};

// Scans `root` recursively, also inside .zip files, for one kind of file (.nam or .wav). Unchanged files take
// their hash and metadata from `index`, which is then replaced by exactly the files found. Sorted by folder, then
// name. Stops early (returning what it has) when `cancel` becomes true.
std::vector<LibraryEntry> scanLibrary(const std::filesystem::path& root, LibraryKind kind, LibraryIndex& index,
                                      const std::atomic<bool>* cancel = nullptr);

} // namespace lunarrig
