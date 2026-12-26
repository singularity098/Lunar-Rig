// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/Library.hpp"

#include "state/BuiltinNams.hpp"
#include "state/Paths.hpp"

#include <miniz.h>
#include "state/ChainState.hpp" // jsonInt()

#include <nlohmann/json.hpp>

#define XXH_INLINE_ALL
#include <xxhash.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <memory>
#include <set>
#include <system_error>

namespace lunarrig {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

// 2: NAM files' gear type and architecture
constexpr int kIndexVersion = 4; // 3: NAM sample rates, 4: whether they give a loudness


std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

bool hasExtension(const std::string& name, std::string_view ext)
{
    return name.size() >= ext.size() && lower(name.substr(name.size() - ext.size())) == ext;
}

std::string_view extensionFor(LibraryKind kind)
{
    return kind == LibraryKind::Nam ? ".nam" : ".wav";
}

int64_t modificationTime(const fs::path& path)
{
    std::error_code ec;
    const auto time = fs::last_write_time(path, ec);
    return ec ? 0 : static_cast<int64_t>(time.time_since_epoch().count());
}

// Name without extension, from a '/'-separated or native path
std::string stem(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

// A zip archive opened for reading. miniz opens files through stdio; on Windows we open them ourselves so
// non-ASCII paths work.
// The largest file read from inside a zip (NAM models are a few MB, IRs tens at most)
constexpr uint64_t kMaxZipEntryBytes = 512ull << 20;

class Zip {
public:
    explicit Zip(const fs::path& path)
    {
#ifdef _WIN32
        if (_wfopen_s(&fFile, path.c_str(), L"rb") != 0)
            fFile = nullptr;
#else
        fFile = std::fopen(path.c_str(), "rb");
#endif
        if (fFile == nullptr)
            return;
        std::error_code ec;
        const auto size = fs::file_size(path, ec);
        fOpen = !ec && mz_zip_reader_init_cfile(&fZip, fFile, size, 0);
    }

    ~Zip()
    {
        if (fOpen)
            mz_zip_reader_end(&fZip);
        if (fFile)
            std::fclose(fFile);
    }

    Zip(const Zip&) = delete;
    Zip& operator=(const Zip&) = delete;

    bool isOpen() const { return fOpen; }
    mz_uint count() { return mz_zip_reader_get_num_files(&fZip); }

    bool stat(mz_uint index, mz_zip_archive_file_stat& st) { return mz_zip_reader_file_stat(&fZip, index, &st); }

    // By the name name() gives. Case counts, as two files may differ by it alone ("Clean.nam" and "clean.nam")
    int find(const std::string& entry)
    {
        const int exact = mz_zip_reader_locate_file(&fZip, entry.c_str(), nullptr, MZ_ZIP_FLAG_CASE_SENSITIVE);
        if (exact >= 0)
            return exact;
        if (std::any_of(entry.begin(), entry.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; }))
        {
            mz_zip_archive_file_stat st;
            for (mz_uint i = 0; i < count(); ++i)
                if (stat(i, st) && name(st) == entry)
                    return static_cast<int>(i);
        }
        return mz_zip_reader_locate_file(&fZip, entry.c_str(), nullptr, 0);
    }

    // An entry's name as UTF-8: old zip programs (and Windows' own) write names in the DOS code page
    static std::string name(const mz_zip_archive_file_stat& st)
    {
        const std::string raw = st.m_filename;
        return isValidUtf8(raw) ? raw : utf8FromCp437(raw);
    }

    std::optional<std::string> read(mz_uint index)
    {
        mz_zip_archive_file_stat st;
        if (!stat(index, st) || st.m_is_directory)
            return std::nullopt;
        // The size comes from the archive, which may come from anyone (presets): a tiny file claiming gigabytes
        // must not make us allocate them. Deflate packs at most ~1032:1; nothing we read comes near the cap.
        if (st.m_uncomp_size > kMaxZipEntryBytes || st.m_uncomp_size > st.m_comp_size * 1032 + 1024)
            return std::nullopt;
        std::string data(static_cast<size_t>(st.m_uncomp_size), '\0');
        if (!mz_zip_reader_extract_to_mem(&fZip, index, data.data(), data.size(), 0))
            return std::nullopt;
        return data;
    }

private:
    FILE* fFile = nullptr;
    mz_zip_archive fZip {};
    bool fOpen = false;
};

// A WaveNet's architecture name: A2 has one layer array (kernel sizes per layer, or slimmable channels); A1 has two,
// and its sizes (the trainer's Standard, Lite, Feather and Nano) differ by their channels
std::string waveNetArchitecture(const json& config)
{
    const auto layers = config.find("layers");
    if (layers == config.end() || !layers->is_array() || layers->empty())
        return "WaveNet";
    for (const json& layer : *layers)
    {
        if (layer.is_object() && (layer.contains("slimmable") || layer.contains("kernel_sizes")))
            return "A2";
    }
    if (layers->size() != 2)
        return "WaveNet";
    const int first = (*layers)[0].is_object() ? jsonInt((*layers)[0], "channels", 0) : 0;
    const int second = (*layers)[1].is_object() ? jsonInt((*layers)[1], "channels", 0) : 0;
    static constexpr struct {
        int first, second;
        const char* name;
    } kSizes[] = { { 16, 8, "A1 Standard" }, { 12, 6, "A1 Lite" }, { 8, 4, "A1 Feather" }, { 4, 2, "A1 Nano" } };
    for (const auto& size : kSizes)
    {
        if (first == size.first && second == size.second)
            return size.name;
    }
    return "A1";
}

void describe(LibraryKind kind, std::string_view bytes, LibraryEntry& entry)
{
    if (kind != LibraryKind::Nam)
        return;
    NamFileInfo nam = describeNamFile(bytes);
    entry.info = std::move(nam.info);
    entry.gearType = std::move(nam.gearType);
    entry.arch = std::move(nam.arch);
    entry.sampleRate = nam.sampleRate;
    entry.hasLoudness = nam.hasLoudness;
}

// The name an archive's entry gets on disk: its own, but for what a file's name can't have on Windows. ("AC 30: Top
// Boost.nam", from a Mac, would be written into a stream of a file called "AC 30".)
std::string extractedName(const std::string& entry)
{
    std::string name = entry.substr(entry.find_last_of('/') + 1); // (npos + 1 is 0)
    for (char& c : name)
        if (static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"\\|?*").find(c) != std::string_view::npos)
            c = '_';
    return name.empty() || name == "." || name == ".." ? "_" : withoutDeviceName(std::move(name));
}

std::string relativeFolder(const fs::path& root, const fs::path& dir)
{
    // as the scan came to it, not where it really is: a linked folder is listed where its link is
    const fs::path rel = dir.lexically_relative(root);
    if (rel.empty() || rel == ".")
        return "";
    const std::u8string text = rel.generic_u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

bool isInOrAt(const fs::path& path, const fs::path& dir)
{
    return std::mismatch(dir.begin(), dir.end(), path.begin(), path.end()).first == dir.end();
}

// Calls `visit` with everything in `root` and its subfolders, linked ones (symbolic links, Windows' junctions)
// included, until it returns false. Each folder is visited once, however many links lead to it, so links that go
// round in circles end; real folders come before links, and a link to a folder the library is in is left out (it
// would bring in everything around the library).
template <class Visit>
void walkFolders(const fs::path& root, Visit visit)
{
    struct Folder {
        fs::path path, real; // `real`: without links
    };
    std::error_code ec;
    const fs::path realRoot = fs::canonical(root, ec);
    if (ec)
        return;
    std::vector<Folder> folders { { root, realRoot } };
    std::vector<fs::path> links;
    std::set<fs::path> visited;
    while (!folders.empty() || !links.empty())
    {
        if (folders.empty())
        {
            // the first by name, so that of two links to one folder it's always the same one that counts
            const auto first = std::min_element(links.begin(), links.end());
            Folder linked { *first, fs::canonical(*first, ec) };
            links.erase(first);
            if (!ec && !isInOrAt(realRoot, linked.real))
                folders.push_back(std::move(linked));
            continue;
        }
        const Folder folder = std::move(folders.back());
        folders.pop_back();
        if (!visited.insert(folder.real).second)
            continue;
        fs::directory_iterator it(folder.path, fs::directory_options::skip_permission_denied, ec);
        for (; !ec && it != fs::directory_iterator(); it.increment(ec))
        {
            if (!visit(*it))
                return;
            std::error_code typeEc;
            if (!it->is_directory(typeEc))
                continue;
            if (it->symlink_status(typeEc).type() == fs::file_type::directory)
                folders.push_back({ it->path(), folder.real / it->path().filename() });
            else
                links.push_back(it->path());
        }
    }
}

} // namespace

NamGear namGear(std::string_view gearType)
{
    std::string type = lower(std::string(gearType));
    std::replace(type.begin(), type.end(), '-', '_');
    static constexpr struct {
        const char* type;
        NamGear gear;
    } kTypes[] = {
        { "amp_cab", NamGear::AmpCab },   { "amp_pedal_cab", NamGear::AmpCab },
        { "full_rig", NamGear::AmpCab },  { "amp", NamGear::Amp },
        { "pedal_amp", NamGear::Amp },    { "amp_pedal", NamGear::Amp },
        { "preamp", NamGear::Amp },       { "cab", NamGear::Cab },
        { "ir", NamGear::Cab },           { "pedal", NamGear::Pedal },
        { "outboard", NamGear::Outboard }, { "studio", NamGear::Outboard },
        { "space", NamGear::Space },      { "spaces", NamGear::Space },
        { "experimental", NamGear::Experimental },
    };
    for (const auto& known : kTypes)
    {
        if (type == known.type)
            return known.gear;
    }
    // others by their parts, like a future "pedal_amp_cab"
    bool amp = false, cab = false;
    size_t start = 0;
    while (start <= type.size())
    {
        const size_t end = std::min(type.find('_', start), type.size());
        const std::string_view part = std::string_view(type).substr(start, end - start);
        amp = amp || part == "amp" || part == "preamp";
        cab = cab || part == "cab";
        start = end + 1;
    }
    return amp && cab ? NamGear::AmpCab : cab ? NamGear::Cab : amp ? NamGear::Amp : NamGear::Unknown;
}

namespace {

// A path component lowered, its separators ('_', '-', '.', several spaces) made single spaces and apostrophes
// dropped ("Mic'd" -> "micd"), with a space at each end so words can be matched as " word "
std::string rigWords(std::string_view part)
{
    std::string out = " ";
    for (const char c : part)
    {
        if (c == '\'' || c == '`')
            continue;
        const char lc = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        const bool space = lc == ' ' || lc == '_' || lc == '-' || lc == '.' || lc == '(' || lc == ')' || lc == '['
                        || lc == ']' || lc == ',';
        if (space)
        {
            if (out.back() != ' ')
                out += ' ';
        }
        else
            out += lc;
    }
    if (out.back() != ' ')
        out += ' ';
    return out;
}

bool isLetter(char c)
{
    return c >= 'a' && c <= 'z';
}

bool isNumber(char c)
{
    return c >= '0' && c <= '9';
}

// `word` in `text` with no letter right before it, nor right after it unless `prefix` ("combos" for "combo"); digits
// count as a boundary, so "sm57" is found in "jcm800 sm57"
bool hasRigWord(const std::string& text, std::string_view word, bool prefix = false)
{
    for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
    {
        const size_t end = at + word.size();
        if ((at == 0 || !isLetter(text[at - 1])) && (prefix || end >= text.size() || !isLetter(text[end])))
            return true;
    }
    return false;
}

// A cab size: "4x12", "2x10", "1x15", "8x10" (not inside a longer number)
bool hasCabSize(const std::string& text)
{
    for (size_t at = text.find('x'); at != std::string::npos; at = text.find('x', at + 1))
    {
        if (at == 0 || !isNumber(text[at - 1]) || (at >= 2 && isNumber(text[at - 2])))
            continue;
        size_t end = at + 1;
        while (end < text.size() && isNumber(text[end]))
            ++end;
        const std::string size = text.substr(at + 1, end - at - 1);
        if ((size == "8" || size == "10" || size == "12" || size == "15") && (end >= text.size() || !isNumber(text[end])))
            return true;
    }
    return false;
}

RigInName rigInPart(std::string_view part)
{
    const std::string text = rigWords(part);
    const auto any = [&text](std::initializer_list<std::string_view> words, bool prefix = false) {
        for (const std::string_view word : words)
            if (hasRigWord(text, word, prefix))
                return true;
        return false;
    };
    // the amp alone, said outright: wins over a cab named with it ("no cab", "4x12 DI")
    if (any({ "no cab", "nocab", "no cabinet", "without cab", "wo cab", "no ir", "noir", "amp only", "amponly",
              "head only", "headonly", "di", "direct", "line out", "lineout", "pre cab", "precab" }))
        return RigInName::Head;
    // an amp with its cab
    if (any({ "full rig", "fullrig", "full rigs", "halfstack", "fullstack", "amp+cab",
              "amp + cab", "amp cab", "ampcab", "amp and cab", "amp & cab", "amp&cab", "with cab", "w cab", "wcab",
              "with cabinet", "cab sim", "cabsim", "cabbed", "micd", "miced", "miked", "mic", "mics",
              "sm57", "sm 57", "md421", "md 421", "r121", "r 121", "e906", "e609", "m160", "u87", "c414", "royer",
              "sennheiser", "shure" })
        || any({ "stack", "stacks", "stacked" }) || any({ "combo" }, true) || hasCabSize(text))
        return RigInName::FullRig;
    // the amp alone, by the gear's name
    if (any({ "head", "heads", "preamp", "pre amp", "power amp", "poweramp" }))
        return RigInName::Head;
    return RigInName::Unknown;
}

} // namespace

RigInName rigInName(std::string_view path)
{
    // components from the last (the file) to the first; "pack.zip!/inner" splits at the '!' too
    std::vector<std::string_view> parts;
    size_t start = 0;
    for (size_t i = 0; i <= path.size(); ++i)
    {
        if (i == path.size() || path[i] == '/' || path[i] == '\\' || path[i] == '!')
        {
            if (i > start)
                parts.push_back(path.substr(start, i - start));
            start = i + 1;
        }
    }
    for (size_t n = parts.size(); n-- > 0;)
    {
        std::string_view part = parts[n];
        if (n + 1 == parts.size())
        {
            // the file's name without its extension
            if (const size_t dot = part.rfind('.'); dot != std::string_view::npos && dot > 0)
                part = part.substr(0, dot);
        }
        else if (part.size() > 4 && (part.substr(part.size() - 4) == ".zip" || part.substr(part.size() - 4) == ".ZIP"))
            part = part.substr(0, part.size() - 4);
        if (const RigInName rig = rigInPart(part); rig != RigInName::Unknown)
            return rig;
    }
    return RigInName::Unknown;
}

NamGear namGear(std::string_view gearType, std::string_view path)
{
    const NamGear gear = namGear(gearType);
    if (gear != NamGear::Unknown && gear != NamGear::Amp)
        return gear;
    switch (rigInName(path))
    {
    case RigInName::FullRig:
        return NamGear::AmpCab;
    case RigInName::Head:
        return NamGear::Amp;
    case RigInName::Unknown:
        break;
    }
    return gear;
}

const char* namGearName(NamGear gear)
{
    switch (gear)
    {
    case NamGear::AmpCab: return "Amp + Cab";
    case NamGear::Amp: return "Amp Head";
    case NamGear::Cab: return "Cabinet";
    case NamGear::Pedal: return "Pedal";
    case NamGear::Outboard: return "Outboard";
    case NamGear::Space: return "Spaces";
    case NamGear::Experimental: return "Experimental";
    case NamGear::Unknown: break;
    }
    return "";
}

NamFileInfo describeNamFile(std::string_view bytes)
{
    NamFileInfo result;
    try
    {
        const json root = parseJson(bytes);
        if (!root.is_object())
            return result;
        const std::string arch = root.value("architecture", std::string());
        if (arch == "SlimmableContainer")
            result.arch = "A2";
        else if (arch == "WaveNet")
            result.arch = waveNetArchitecture(root.value("config", json::object()));
        else
            result.arch = arch;
        if (const auto rate = root.find("sample_rate"); rate != root.end() && rate->is_number())
        {
            const double hz = rate->get<double>();
            if (std::isfinite(hz) && hz >= 1000.0 && hz <= 1e6)
                result.sampleRate = static_cast<int>(std::lround(hz));
        }

        const auto meta = root.find("metadata");
        if (meta == root.end() || !meta->is_object())
            return result;
        auto field = [&meta](const char* key) {
            const auto it = meta->find(key);
            return it != meta->end() && it->is_string() ? it->get<std::string>() : std::string();
        };
        std::string gear = field("gear_make");
        const std::string model = field("gear_model");
        if (!model.empty())
            gear += (gear.empty() ? "" : " ") + model;
        if (gear.empty())
            gear = field("name");
        result.info = std::move(gear);
        result.gearType = field("gear_type");
        // as NAM Core reads it (get_dsp.cpp): a number, not null
        if (const auto loudness = meta->find("loudness"); loudness != meta->end() && loudness->is_number())
            result.hasLoudness = std::isfinite(loudness->get<double>());
    }
    catch (const json::exception&)
    {
    }
    return result;
}

std::optional<ArchivePath> splitArchivePath(const std::string& path)
{
    // only after an archive's name: "/home/me/Loud!/amp.nam" is a file in a folder called "Loud!"
    for (size_t at = path.find(kArchiveSeparator); at != std::string::npos; at = path.find(kArchiveSeparator, at + 1))
    {
        const std::string archive = path.substr(0, at);
        if (hasExtension(archive, ".zip") || hasExtension(archive, ".xpn"))
            return ArchivePath { archive, path.substr(at + kArchiveSeparator.size()) };
    }
    return std::nullopt;
}

std::optional<std::vector<std::string>> listArchiveFiles(const std::string& archivePath, size_t maxEntries)
{
    Zip zip(pathFromUtf8(archivePath));
    if (!zip.isOpen())
        return std::nullopt;
    std::vector<std::string> names;
    for (mz_uint i = 0; i < zip.count() && names.size() < maxEntries; ++i)
    {
        mz_zip_archive_file_stat st;
        if (zip.stat(i, st) && !st.m_is_directory && st.m_filename[0] != '\0')
            names.push_back(Zip::name(st));
    }
    return names;
}

namespace {

// A built-in model's or sound's bytes, by its path; empty if there's none of that name
std::string_view builtinBytes(std::string_view path)
{
    if (!isBuiltinPath(path))
        return {};
    if (path.starts_with(kBuiltinSounds) && path.size() > kBuiltinSounds.size() && path[kBuiltinSounds.size()] == '/')
    {
        const std::string_view name = path.substr(kBuiltinSounds.size() + 1);
        for (const BuiltinNam& sound : builtinSounds())
            if (name == sound.file)
                return { reinterpret_cast<const char*>(sound.data), sound.size };
        return {};
    }
    const std::string now = builtinPathNow(path);
    const std::string_view file = std::string_view(now).substr(kBuiltinPrefix.size());
    for (const BuiltinNam& model : builtinNams())
        if (file == model.file)
            return { reinterpret_cast<const char*>(model.data), model.size };
    return {};
}

} // namespace

bool isBuiltinPath(std::string_view path)
{
    return path.starts_with(kBuiltinPrefix);
}

std::string builtinPathNow(std::string_view path)
{
    std::string result(path);
    if (isBuiltinPath(path))
        for (const std::string_view before : { "Regolith 3844 ", "Honeycomb 3844 ", "Magnetar 3844 " })
            if (path.substr(kBuiltinPrefix.size()).starts_with(before))
                result.replace(kBuiltinPrefix.size(), before.size(), "Magnetar 5420 ");
    return result;
}

const std::vector<LibraryEntry>& builtinNamEntries()
{
    static const std::vector<LibraryEntry> entries = [] {
        std::vector<LibraryEntry> list;
        for (const BuiltinNam& model : builtinNams())
        {
            LibraryEntry entry;
            entry.path = std::string(kBuiltinPrefix) + model.file;
            entry.name = stem(model.file);
            entry.folder = kBuiltinFolder;
            entry.size = model.size;
            const std::string_view bytes = builtinBytes(entry.path);
            entry.hash = hashBytes(bytes);
            describe(LibraryKind::Nam, bytes, entry);
            list.push_back(std::move(entry));
        }
        return list;
    }();
    return entries;
}

bool libraryFileExists(const std::string& path)
{
    if (isBuiltinPath(path))
        return !builtinBytes(path).empty();
    std::error_code ec;
    const std::optional<ArchivePath> archive = splitArchivePath(path);
    return fs::exists(pathFromUtf8(archive ? archive->archive : path), ec);
}

std::string hashBytes(std::string_view bytes)
{
    const XXH128_hash_t hash = XXH3_128bits(bytes.data(), bytes.size());
    char text[33];
    std::snprintf(text, sizeof(text), "%016llx%016llx", static_cast<unsigned long long>(hash.high64),
                  static_cast<unsigned long long>(hash.low64));
    return text;
}

std::optional<std::string> readLibraryFile(const std::string& path)
{
    if (isBuiltinPath(path))
    {
        const std::string_view bytes = builtinBytes(path);
        return bytes.empty() ? std::nullopt : std::optional<std::string>(bytes);
    }
    if (const std::optional<ArchivePath> archive = splitArchivePath(path))
        return readArchiveFile(archive->archive, archive->entry);
    return readFile(pathFromUtf8(path));
}

std::optional<std::string> readArchiveFile(const std::string& archivePath, const std::string& entry)
{
    Zip zip(pathFromUtf8(archivePath));
    if (!zip.isOpen())
        return std::nullopt;
    const int index = zip.find(entry);
    if (index < 0)
        return std::nullopt;
    return zip.read(static_cast<mz_uint>(index));
}

std::optional<std::string> hashLibraryFile(const std::string& path)
{
    const std::optional<std::string> bytes = readLibraryFile(path);
    if (!bytes)
        return std::nullopt;
    return hashBytes(*bytes);
}

std::optional<std::string> materializeLibraryFile(const std::string& path)
{
    if (isBuiltinPath(path))
    {
        // the name is one of ours (builtinBytes() found it), so it's a plain one, or one in Sounds/
        const std::string_view bytes = builtinBytes(path);
        if (bytes.empty())
            return std::nullopt;
        const fs::path target =
            cacheDir() / "builtin" / hashBytes(bytes).substr(0, 16) / pathFromUtf8(path.substr(kBuiltinPrefix.size()));
        std::error_code ec;
        if ((!fs::exists(target, ec) || fs::file_size(target, ec) != bytes.size())
            && !writeFileAtomic(target, std::string(bytes)))
            return std::nullopt;
        return pathToUtf8(target);
    }
    const std::optional<ArchivePath> archive = splitArchivePath(path);
    if (!archive)
        return path;

    Zip zip(pathFromUtf8(archive->archive));
    if (!zip.isOpen())
        return std::nullopt;
    const int index = zip.find(archive->entry);
    mz_zip_archive_file_stat st;
    if (index < 0 || !zip.stat(static_cast<mz_uint>(index), st))
        return std::nullopt;

    // One folder per archive entry (and archive version), keeping the original file name
    const std::string key = hashBytes(path + "|" + std::to_string(modificationTime(pathFromUtf8(archive->archive))));
    const fs::path target = cacheDir() / "extracted" / key.substr(0, 16) / pathFromUtf8(extractedName(archive->entry));
    std::error_code ec;
    if (fs::exists(target, ec) && fs::file_size(target, ec) == st.m_uncomp_size)
        return pathToUtf8(target);

    const std::optional<std::string> bytes = zip.read(static_cast<mz_uint>(index));
    if (!bytes || !writeFileAtomic(target, *bytes))
        return std::nullopt;
    return pathToUtf8(target);
}

fs::path LibraryIndex::defaultPath(LibraryKind kind)
{
    return cacheDir() / (kind == LibraryKind::Nam ? "library-nam.json" : "library-ir.json");
}

void LibraryIndex::load(const fs::path& path)
{
    fEntries.clear();
    const std::optional<std::string> text = readFile(path);
    if (!text)
        return;
    try
    {
        const json root = parseJson(*text);
        if (jsonInt(root, "version", 0) != kIndexVersion)
            return; // made by an older version, without what's read from files since: rescan them all
        for (const json& item : root.at("entries"))
        {
            LibraryEntry entry;
            entry.path = item.at("path").get<std::string>();
            entry.hash = item.at("hash").get<std::string>();
            entry.info = item.value("info", std::string());
            entry.gearType = item.value("gearType", std::string());
            entry.arch = item.value("arch", std::string());
            entry.sampleRate = jsonInt(item, "sampleRate", 0);
            entry.hasLoudness = item.value("hasLoudness", false);
            entry.size = jsonInt<uint64_t>(item.at("size"));
            entry.mtime = jsonInt<int64_t>(item.at("mtime"));
            fEntries[entry.path] = std::move(entry);
        }
    }
    catch (const json::exception&)
    {
        fEntries.clear(); // a broken cache only costs a full rescan
    }
}

bool LibraryIndex::save(const fs::path& path) const
{
    json entries = json::array();
    for (const auto& [key, entry] : fEntries)
    {
        entries.push_back({ { "path", entry.path },
                            { "hash", entry.hash },
                            { "info", entry.info },
                            { "gearType", entry.gearType },
                            { "arch", entry.arch },
                            { "sampleRate", entry.sampleRate },
                            { "hasLoudness", entry.hasLoudness },
                            { "size", entry.size },
                            { "mtime", entry.mtime } });
    }
    return writeFileAtomic(path, dumpJson(json { { "version", kIndexVersion }, { "entries", entries } }));
}

const LibraryEntry* LibraryIndex::findByHash(const std::string& hash) const
{
    if (hash.empty())
        return nullptr;
    for (const auto& [path, entry] : fEntries)
    {
        if (entry.hash == hash)
            return &entry;
    }
    return nullptr;
}

const LibraryEntry* LibraryIndex::find(const std::string& path, uint64_t size, int64_t mtime) const
{
    const auto it = fEntries.find(path);
    if (it == fEntries.end() || it->second.size != size || it->second.mtime != mtime)
        return nullptr;
    return &it->second;
}

std::vector<LibraryEntry> scanLibrary(const fs::path& root, LibraryKind kind, LibraryIndex& index,
                                      const std::atomic<bool>* cancel)
{
    std::vector<LibraryEntry> found;
    const std::string_view ext = extensionFor(kind);
    auto cancelled = [cancel] { return cancel && cancel->load(std::memory_order_relaxed); };

    // Fills in hash and info, from the index when the file is unchanged
    auto complete = [&](LibraryEntry& entry, auto readBytes) {
        if (const LibraryEntry* cached = index.find(entry.path, entry.size, entry.mtime))
        {
            entry.hash = cached->hash;
            entry.info = cached->info;
            entry.gearType = cached->gearType;
            entry.arch = cached->arch;
            entry.sampleRate = cached->sampleRate;
            entry.hasLoudness = cached->hasLoudness;
            return true;
        }
        const std::optional<std::string> bytes = readBytes();
        if (!bytes)
            return false;
        entry.hash = hashBytes(*bytes);
        describe(kind, *bytes, entry);
        return true;
    };

    walkFolders(root, [&](const fs::directory_entry& file) {
        if (cancelled())
            return false;
        std::error_code fileEc;
        if (!file.is_regular_file(fileEc))
            return true;
        const std::string name = pathToUtf8(file.path().filename());
        const std::string path = pathToUtf8(file.path());
        if (!isValidUtf8(path))
            return true; // (Linux: a name in another encoding) a project or preset couldn't say which file it is

        if (hasExtension(name, ext))
        {
            LibraryEntry entry;
            entry.path = path;
            entry.name = stem(name);
            entry.folder = relativeFolder(root, file.path().parent_path());
            entry.size = file.file_size(fileEc);
            entry.mtime = modificationTime(file.path());
            if (complete(entry, [&] { return readFile(file.path()); }))
                found.push_back(std::move(entry));
            return true;
        }

        if (!hasExtension(name, ".zip"))
            return true;
        Zip zip(file.path());
        if (!zip.isOpen())
            return true;
        const int64_t mtime = modificationTime(file.path());
        std::string zipFolder = relativeFolder(root, file.path().parent_path());
        zipFolder += (zipFolder.empty() ? "" : "/") + stem(name);
        for (mz_uint i = 0; i < zip.count() && !cancelled(); ++i)
        {
            mz_zip_archive_file_stat st;
            if (!zip.stat(i, st) || st.m_is_directory)
                continue;
            const std::string entryName = Zip::name(st);
            if (!hasExtension(entryName, ext) || entryName.find("__MACOSX") != std::string::npos)
                continue;

            LibraryEntry entry;
            entry.path = path + std::string(kArchiveSeparator) + entryName;
            entry.name = stem(entryName);
            const size_t slash = entryName.find_last_of('/');
            entry.folder = zipFolder + (slash == std::string::npos ? "" : "/" + entryName.substr(0, slash));
            entry.size = st.m_uncomp_size;
            entry.mtime = mtime;
            if (!complete(entry, [&] { return zip.read(i); }))
                continue;

            found.push_back(std::move(entry));
        }
        return true;
    });

    std::sort(found.begin(), found.end(), [](const LibraryEntry& a, const LibraryEntry& b) {
        const std::string fa = lower(a.folder), fb = lower(b.folder);
        if (fa != fb)
            return fa < fb;
        return lower(a.name) < lower(b.name);
    });

    if (!cancelled())
    {
        index.clear();
        for (const LibraryEntry& entry : found)
            index.put(entry);
    }
    return found;
}

} // namespace lunarrig
