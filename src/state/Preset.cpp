// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/Preset.hpp"

#include "engine/Params.hpp"
#include "state/BuiltinNams.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"
#include "state/Tone3000.hpp"
#include "state/UserImages.hpp"

#include <miniz.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string_view>
#include <system_error>

namespace lunarrig {

using nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr const char* kPresetEntry = "preset.json";

bool fail(std::string* error, std::string message)
{
    if (error)
        *error = std::move(message);
    return false;
}

// A file or folder name that works on Linux and Windows
bool validName(const std::string& name)
{
    if (name.empty() || name == "." || name == ".." || name.back() == '.')
        return false;
    for (const unsigned char c : name)
    {
        if (c < 32 || std::string_view("<>:\"/\\|?*").find(static_cast<char>(c)) != std::string_view::npos)
            return false;
    }
    return true;
}

// A file name that stays in the folder it's put in: no separators, not "." or ".."
bool isPlainFileName(const std::string& name)
{
#ifdef _WIN32
    constexpr std::string_view kSeparators = "/\\:";
#else
    constexpr std::string_view kSeparators = "/";
#endif
    return !name.empty() && name != "." && name != ".." && name.find_first_of(kSeparators) == std::string::npos;
}

// 32 lowercase hex digits, as hashBytes() writes them
bool isContentHash(const std::string& text)
{
    return text.size() == 32 && text.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::string fileName(const std::string& path)
{
    if (const std::optional<ArchivePath> archive = splitArchivePath(path))
    {
        const size_t slash = archive->entry.find_last_of('/');
        return slash == std::string::npos ? archive->entry : archive->entry.substr(slash + 1);
    }
    // a path from Windows in a preset opened on Linux or macOS ("C:\NAM\Amp.nam", "\\server\NAM\Amp.nam"), where
    // backslashes are no separators
    const bool drive = path.size() > 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':' && path[2] == '\\';
    if (drive || path.starts_with("\\\\"))
        return path.substr(path.find_last_of("/\\") + 1);
    return pathToUtf8(pathFromUtf8(path).filename());
}

// The bytes of the file a preset (`archive`, its file) embeds with this content hash. It's under files/<hash>/, by the
// name it had in the first block that used it: `name`, or another when two blocks have copies of one file under
// different names. `entry` gets where it was. The bytes must match the hash, as extracted copies are shared between
// presets by hash.
std::optional<std::string> embeddedFile(const std::string& archive, const std::string& hash, const std::string& name,
                                        std::string& entry)
{
    const std::string dir = "files/" + hash + "/";
    const auto matches = [&](const std::string& candidate) -> std::optional<std::string> {
        std::optional<std::string> bytes = readArchiveFile(archive, candidate);
        if (!bytes || hashBytes(*bytes) != hash)
            return std::nullopt;
        entry = candidate;
        return bytes;
    };
    if (std::optional<std::string> bytes = matches(dir + name))
        return bytes;
    int tried = 0;
    for (const std::string& candidate : listArchiveFiles(archive, 10000).value_or(std::vector<std::string> {}))
        if (candidate.starts_with(dir) && ++tried <= 8) // (one, and its sidecar image)
            if (std::optional<std::string> bytes = matches(candidate))
                return bytes;
    return std::nullopt;
}

bool exists(const std::string& path)
{
    if (isBuiltinPath(path))
        return libraryFileExists(path);
    std::error_code ec;
    const std::optional<ArchivePath> archive = splitArchivePath(path);
    if (!archive)
        return fs::is_regular_file(pathFromUtf8(path), ec);
    return readLibraryFile(path).has_value();
}

// "Magnetar 5420 Clean.json" -> "builtin:/Presets/Magnetar 5420 Clean.lunar"
std::string builtinPresetPath(const BuiltinNam& file)
{
    const std::string_view name = file.file;
    return std::string(kBuiltinPresets) + std::string(name.substr(0, name.rfind('.'))) + Preset::kExtension;
}

// The folder a built-in preset is listed in: its amp, which its name starts with
std::string builtinPresetFolder(std::string_view name)
{
    for (const std::string_view amp : kBuiltinPresetAmps)
        if (name.size() > amp.size() && name.starts_with(amp) && name[amp.size()] == ' ')
            return std::string(amp);
    return {};
}

// Zip writing through miniz's heap writer, saved atomically at the end
class ZipWriter {
public:
    ZipWriter() { fOk = mz_zip_writer_init_heap(&fZip, 0, 0); }
    ~ZipWriter() { mz_zip_writer_end(&fZip); }

    bool add(const std::string& name, const std::string& data)
    {
        return fOk && mz_zip_writer_add_mem(&fZip, name.c_str(), data.data(), data.size(), MZ_DEFAULT_COMPRESSION);
    }

    bool save(const fs::path& path)
    {
        void* buffer = nullptr;
        size_t size = 0;
        if (!fOk || !mz_zip_writer_finalize_heap_archive(&fZip, &buffer, &size))
            return false;
        // the finished archive belongs to us now
        const std::string data(static_cast<const char*>(buffer), size);
        mz_free(buffer);
        return writeFileAtomic(path, data);
    }

private:
    mz_zip_archive fZip {};
    bool fOk = false;
};

// Where a block's own image is in a preset file: images/<amps|cabs|pedals>/<id>
// The name a model's sidecar image has in a preset file, next to the model under files/<hash>/: the model's name with
// the image's extension (lowercase), so it's the extracted copy's sidecar too
std::string sidecarEntryName(const std::string& modelName, const std::string& ext)
{
    const size_t dot = modelName.find_last_of('.');
    return (dot == std::string::npos ? modelName : modelName.substr(0, dot)) + ext;
}

constexpr const char* kSidecarEntryExtensions[] = { ".png", ".jpg", ".webp" };

std::string imageEntry(ImageKind kind, const std::string& id)
{
    return "images/" + pathToUtf8(userImagesDir(kind).filename()) + "/" + id;
}

// A preset's preset.json: from its file, or a built-in one's
std::optional<std::string> readPresetJson(const std::string& path)
{
    if (!isBuiltinPreset(path))
        return readArchiveFile(path, kPresetEntry);
    for (const auto files : { builtinPresetFiles(), builtinSynthPresetFiles() })
        for (const BuiltinNam& file : files)
            if (path == builtinPresetPath(file))
                return std::string(reinterpret_cast<const char*>(file.data), file.size);
    return std::nullopt;
}

} // namespace

const std::vector<uint32_t>& presetGlobalParams()
{
    static const std::vector<uint32_t> params = {
        kParamInputMode, kParamInput, kParamOutput, kParamLimiter, // the global tone controls went on 2026-12-21
        kParamMergeBalance, kParamMergeLevelA, kParamMergeLevelB, kParamMergePanA, kParamMergePanB,
        kParamMergeInvertA, kParamMergeInvertB, kParamMergeAlign,
    };
    return params;
}

std::string Preset::toJson() const
{
    json root {
        { "version", kVersion },
        { "chain", parseJson(chain.toJson()) },
        { "globals", globals },
    };
    root["chain"].erase("preset"); // where a preset was loaded from isn't part of it
    return dumpJson(root, 2);
}

std::optional<Preset> Preset::fromJson(std::string_view text, std::string* error)
{
    try
    {
        const json root = parseJson(text);
        const int version = jsonInt(root, "version", 0);
        if (version < 1 || version > kVersion)
        {
            fail(error, "unsupported preset version " + std::to_string(version));
            return std::nullopt;
        }
        std::optional<ChainState> chain = ChainState::fromJson(dumpJson(root.at("chain")), error);
        if (!chain)
            return std::nullopt;
        Preset preset;
        preset.chain = std::move(*chain);
        if (const auto globals = root.find("globals"); globals != root.end() && !globals->is_null())
        {
            if (!globals->is_object())
                throw json::type_error::create(302, "globals isn't an object", nullptr);
            for (const auto& [symbol, value] : globals->items())
                preset.globals[symbol] = jsonFloat(value);
        }
        return preset;
    }
    catch (const json::exception& e)
    {
        fail(error, e.what());
        return std::nullopt;
    }
}

bool savePresetFile(const std::string& path, const Preset& preset, bool embedFiles, std::string* error)
{
    if (isBuiltinPath(path))
        return fail(error, "the built-in presets can't be changed");
    Preset saved = preset;
    ZipWriter zip;

    std::set<std::string> written;
    for (BlockState& block : saved.chain.blocks)
    {
        const std::string file = block.config.value("path", std::string());
        if (file.empty())
            continue;
        // a model from TONE3000 is never embedded (their API terms: no redistributing their content); the preset
        // carries where it came from instead, and whoever opens it gets it from TONE3000 (Get from TONE3000)
        const bool fromTone3000 = t3k::blockOrigin(block.config).has_value();
        // the content hash lets a missing file be found again (embedded copy or library match)
        const std::optional<std::string> bytes = readLibraryFile(file);
        if (!bytes)
        {
            if (embedFiles && !fromTone3000)
                return fail(error, "can't read " + file);
            continue;
        }
        const std::string hash = hashBytes(*bytes);
        block.config["hash"] = hash;
        if (!embedFiles || fromTone3000 || !written.insert(hash).second)
            continue;

        const std::string dir = "files/" + hash + "/";
        if (!zip.add(dir + fileName(file), *bytes))
            return fail(error, "can't write the preset");
        // its sidecar image goes with it, next to it (owner, 2026-12-07)
        if (const std::string sidecar = findSidecarImage(file); !sidecar.empty())
        {
            const std::optional<std::string> image = readLibraryFile(sidecar);
            const std::string ext = image ? sidecarExtension(*image) : std::string();
            if (!ext.empty() && !zip.add(dir + sidecarEntryName(fileName(file), ext), *image))
                return fail(error, "can't write the preset");
        }
    }

    // the user's own block images; one the library no longer has is left out (the block shows its stock image)
    if (embedFiles)
    {
        for (const BlockState& block : saved.chain.blocks)
        {
            if (block.image.empty())
                continue;
            const std::string entry = imageEntry(imageKindFor(block.typeId), block.image);
            const std::string image = userImagePath(imageKindFor(block.typeId), block.image);
            if (image.empty() || !written.insert(entry).second)
                continue;
            if (const std::optional<std::string> bytes = readFile(pathFromUtf8(image)))
            {
                if (!zip.add(entry, *bytes))
                    return fail(error, "can't write the preset");
            }
        }
    }

    if (!zip.add(kPresetEntry, saved.toJson()))
        return fail(error, "can't write the preset");
    if (!zip.save(pathFromUtf8(path)))
        return fail(error, "can't save " + path);
    return true;
}

std::optional<Preset> readPresetFile(const std::string& path, std::string* error)
{
    const std::optional<std::string> text = readPresetJson(path);
    if (!text)
    {
        fail(error, "not a Lunar Rig preset: " + path);
        return std::nullopt;
    }
    std::optional<Preset> preset = Preset::fromJson(*text, error);
    if (preset)
        preset->chain.preset = path;
    return preset;
}

std::optional<LoadedPreset> loadPresetFile(const std::string& path,
                                           const std::function<std::string(const std::string& hash)>& findByHash,
                                           std::string* error)
{
    const std::optional<std::string> text = readPresetJson(path);
    if (!text)
    {
        fail(error, "not a Lunar Rig preset: " + path);
        return std::nullopt;
    }
    std::optional<Preset> preset = Preset::fromJson(*text, error);
    if (!preset)
        return std::nullopt;

    LoadedPreset loaded;
    for (BlockState& block : preset->chain.blocks)
    {
        const std::string file = block.config.value("path", std::string());
        const std::string hash = block.config.value("hash", std::string());
        FileSource source = FileSource::Original;
        if (!file.empty() && !exists(file))
        {
            source = FileSource::Missing;
            const std::string name = fileName(file);
            // Only a real content hash and a plain file name make the path it's extracted to: the preset may come
            // from anyone, and "../" or an absolute path there would write anywhere.
            std::string entry;
            const std::optional<std::string> bytes =
                isContentHash(hash) && isPlainFileName(name) ? embeddedFile(path, hash, name, entry) : std::nullopt;
            if (bytes)
            {
                // extracted under the content hash, so presets share copies
                const std::string file = withoutDeviceName(name);
                const fs::path target = cacheDir() / "presets" / hash / pathFromUtf8(file);
                std::error_code ec;
                if (!fs::exists(target, ec))
                    writeFileAtomic(target, *bytes);
                if (fs::exists(target, ec))
                {
                    block.config["path"] = pathToUtf8(target);
                    source = FileSource::Embedded;
                    // the model's sidecar image, if the preset carries one, next to the copy so it shows
                    for (const char* ext : kSidecarEntryExtensions)
                    {
                        const std::string sidecarName = sidecarEntryName(file, ext);
                        const fs::path sidecar = target.parent_path() / pathFromUtf8(sidecarName);
                        if (fs::exists(sidecar, ec))
                            break;
                        const std::optional<std::string> image = readArchiveFile(path, sidecarEntryName(entry, ext));
                        if (image && sidecarExtension(*image) == ext)
                        {
                            writeFileAtomic(sidecar, *image);
                            break;
                        }
                    }
                }
            }
            if (source == FileSource::Missing && !hash.empty() && findByHash)
            {
                const std::string match = findByHash(hash);
                if (!match.empty())
                {
                    block.config["path"] = match;
                    source = FileSource::Library;
                }
            }
        }
        loaded.sources.push_back(source);

        // an embedded image of the user's goes into their library (where an identical one is reused, and one with
        // the same name but other content gets a new name)
        if (!block.image.empty())
        {
            const ImageKind kind = imageKindFor(block.typeId);
            if (const std::optional<std::string> bytes = readArchiveFile(path, imageEntry(kind, block.image)))
            {
                if (const std::optional<std::string> id = addUserImage(kind, block.image, *bytes))
                    block.image = *id;
            }
        }
    }
    preset->chain.preset = path;
    loaded.preset = std::move(*preset);
    return loaded;
}

namespace {

std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

std::string trimmed(const std::string& text)
{
    const size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

std::string relativeFolder(const fs::path& dir, const fs::path& folder)
{
    std::error_code ec;
    const fs::path relative = fs::relative(folder, dir, ec);
    if (ec || relative == ".")
        return {};
    std::string text = pathToUtf8(relative);
    std::replace(text.begin(), text.end(), '\\', '/');
    return text;
}

} // namespace

// By its name: the current extension or the old one
static bool isPresetFile(const fs::path& file)
{
    const std::string ext = lowered(pathToUtf8(file.extension()));
    return ext == Preset::kExtension || ext == Preset::kOldExtension;
}

fs::path presetsDir()
{
    return configDir() / "presets";
}

bool isBuiltinPreset(std::string_view path)
{
    return path.starts_with(kBuiltinPresets);
}

const std::vector<PresetEntry>& builtinPresets()
{
    static const std::vector<PresetEntry> presets = [] {
        std::vector<PresetEntry> list;
        for (const BuiltinNam& file : builtinPresetFiles()) // by name
        {
            const std::string path = builtinPresetPath(file);
            const std::string_view name = file.file;
            const std::string stem(name.substr(0, name.rfind('.')));
            PresetEntry entry { path, builtinPresetFolder(stem), stem };
            list.insert(path == kFirstPreset ? list.begin() : list.end(), std::move(entry));
        }
        const auto synths = list.size();
        for (const BuiltinNam& file : builtinSynthPresetFiles())
        {
            const std::string_view name = file.file;
            list.push_back({ builtinPresetPath(file), std::string(kBuiltinSynthFolder),
                             std::string(name.substr(0, name.rfind('.'))) });
        }
        std::sort(list.begin() + static_cast<std::ptrdiff_t>(synths), list.end(),
                  [](const PresetEntry& a, const PresetEntry& b) { return lowered(a.name) < lowered(b.name); });
        return list;
    }();
    return presets;
}

std::string neighbourPreset(const std::vector<PresetEntry>& mine, const std::string& current, int delta)
{
    for (const std::vector<PresetEntry>* list : { &mine, &builtinPresets() })
    {
        const auto at = std::find_if(list->begin(), list->end(),
                                     [&](const PresetEntry& preset) { return preset.path == current; });
        if (at == list->end())
            continue;
        std::vector<const PresetEntry*> folder;
        size_t index = 0;
        for (const PresetEntry& preset : *list)
        {
            if (&preset == &*at)
                index = folder.size();
            if (preset.folder == at->folder)
                folder.push_back(&preset);
        }
        const size_t n = folder.size();
        return n < 2 ? std::string() : folder[(index + (delta > 0 ? 1 : n - 1)) % n]->path;
    }
    const std::vector<PresetEntry>& list = mine.empty() ? builtinPresets() : mine;
    return list.empty() ? std::string() : delta > 0 ? list.front().path : list.back().path;
}

std::string startupPreset(const std::string& userDefault)
{
    std::error_code ec;
    const bool found = isBuiltinPreset(userDefault)
        ? std::any_of(builtinPresets().begin(), builtinPresets().end(),
                      [&](const PresetEntry& preset) { return preset.path == userDefault; })
        : !userDefault.empty() && fs::is_regular_file(pathFromUtf8(userDefault), ec);
    return found ? userDefault : std::string(kFirstPreset);
}

std::vector<PresetEntry> listPresets(const fs::path& dir)
{
    std::vector<PresetEntry> presets;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
    {
        if (!it->is_regular_file(ec) || !isPresetFile(it->path()) || !isValidUtf8(pathToUtf8(it->path())))
            continue; // (a name that isn't UTF-8 can't go in the settings, as the default or a footswitch's)
        presets.push_back({ pathToUtf8(it->path()), relativeFolder(dir, it->path().parent_path()),
                            pathToUtf8(it->path().stem()) });
    }
    std::sort(presets.begin(), presets.end(), [](const PresetEntry& a, const PresetEntry& b) {
        const std::string fa = lowered(a.folder), fb = lowered(b.folder);
        return fa != fb ? fa < fb : lowered(a.name) < lowered(b.name);
    });
    return presets;
}

std::vector<std::string> listPresetFolders(const fs::path& dir)
{
    std::vector<std::string> folders;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
    {
        if (it->is_directory(ec) && isValidUtf8(pathToUtf8(it->path())))
            folders.push_back(relativeFolder(dir, it->path()));
    }
    // each folder followed by its subfolders: the separator sorts before anything a name can have ("A/x" before "A b")
    const auto key = [](const std::string& folder) {
        std::string text = lowered(folder);
        std::replace(text.begin(), text.end(), '/', '\x01');
        return text;
    };
    std::sort(folders.begin(), folders.end(),
              [&](const std::string& a, const std::string& b) { return key(a) < key(b); });
    return folders;
}

std::optional<fs::path> presetPath(const fs::path& dir, const std::string& folder, const std::string& name)
{
    const std::string fileName = trimmed(name);
    if (!validName(fileName) || isWindowsDeviceName(fileName))
        return std::nullopt;
    fs::path path = dir;
    size_t pos = 0;
    while (pos <= folder.size())
    {
        const size_t end = std::min(folder.find_first_of("/\\", pos), folder.size());
        const std::string part = trimmed(folder.substr(pos, end - pos));
        if (!part.empty())
        {
            if (!validName(part))
                return std::nullopt;
            path /= pathFromUtf8(part);
            // (a folder "Aux" made on Linux or a Mac before this was checked goes on working there)
            std::error_code ec;
            if (isWindowsDeviceName(part) && !fs::is_directory(path, ec))
                return std::nullopt;
        }
        pos = end + 1;
    }
    // a name that already ends in the extension keeps it once; the old extension becomes the current one
    std::string file = fileName;
    if (lowered(file).ends_with(Preset::kOldExtension))
        file.resize(file.size() - std::string_view(Preset::kOldExtension).size());
    if (!lowered(file).ends_with(Preset::kExtension))
        file += Preset::kExtension;
    return path / pathFromUtf8(file);
}

bool deletePreset(const fs::path& dir, const std::string& path)
{
    const fs::path file = pathFromUtf8(path);
    std::error_code ec;
    if (!isPresetFile(file) || !isInsideDir(dir, file) || !fs::is_regular_file(file, ec))
        return false;
    return fs::remove(file, ec) && !ec;
}

RenameResult renamePreset(const fs::path& dir, const std::string& path, const std::string& newName,
                          std::string* newPath)
{
    const fs::path file = pathFromUtf8(path);
    std::error_code ec;
    if (!isPresetFile(file) || !isInsideDir(dir, file) || !fs::is_regular_file(file, ec))
        return RenameResult::Failed;
    // presetPath() checks the name; the folder is the file's own, which is inside `dir`
    const std::optional<fs::path> named = presetPath(file.parent_path(), std::string(), newName);
    if (!named)
        return RenameResult::InvalidName;
    const fs::path target = *named;
    if (target != file)
    {
        // a name that differs only in case is the same file on Windows and macOS: that's a rename, not a clash
        if (fs::exists(target, ec) && !fs::equivalent(target, file, ec))
            return RenameResult::Exists;
        fs::rename(file, target, ec);
        if (ec)
            return RenameResult::Failed;
    }
    if (newPath)
        *newPath = pathToUtf8(target);
    return RenameResult::Renamed;
}

RenameResult movePreset(const fs::path& dir, const std::string& path, const std::string& folder, std::string* newPath)
{
    const fs::path file = pathFromUtf8(path);
    std::error_code ec;
    if (!isPresetFile(file) || !isInsideDir(dir, file) || !fs::is_regular_file(file, ec))
        return RenameResult::Failed;
    // presetPath() checks the folder's names; any preset name does for that
    const std::optional<fs::path> checked = presetPath(dir, folder, "preset");
    if (!checked)
        return RenameResult::InvalidName;
    const fs::path target = checked->parent_path() / file.filename();
    if (!fs::is_directory(target.parent_path(), ec) || !isInsideDir(dir, target))
        return RenameResult::Failed;
    if (fs::equivalent(target.parent_path(), file.parent_path(), ec))
    {
        if (newPath)
            *newPath = path;
        return RenameResult::Renamed;
    }
    if (fs::exists(target, ec))
        return RenameResult::Exists;
    fs::rename(file, target, ec);
    if (ec)
        return RenameResult::Failed;
    if (newPath)
        *newPath = pathToUtf8(target);
    return RenameResult::Renamed;
}

std::optional<std::string> createPresetFolder(const fs::path& dir, const std::string& folder)
{
    const std::optional<fs::path> checked = presetPath(dir, folder, "preset");
    if (!checked || checked->parent_path() == dir || !isInsideDir(dir, *checked))
        return std::nullopt;
    const fs::path target = checked->parent_path();
    std::error_code ec;
    fs::create_directories(target, ec);
    if (!fs::is_directory(target, ec))
        return std::nullopt;
    return relativeFolder(dir, target);
}

bool deletePresetFolder(const fs::path& dir, const std::string& folder)
{
    const std::optional<fs::path> checked = presetPath(dir, folder, "preset");
    if (!checked || checked->parent_path() == dir || !isInsideDir(dir, *checked))
        return false;
    const fs::path target = checked->parent_path();
    std::error_code ec;
    // (remove() refuses a directory with something in it, too)
    if (!fs::is_directory(target, ec) || !fs::is_empty(target, ec) || ec)
        return false;
    return fs::remove(target, ec) && !ec;
}

bool isInsideDir(const fs::path& dir, const fs::path& path)
{
    std::error_code ec;
    const fs::path relative = fs::weakly_canonical(path, ec).lexically_relative(fs::weakly_canonical(dir, ec));
    return !ec && !relative.empty() && *relative.begin() != ".." && relative != ".";
}

} // namespace lunarrig
