// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/SampleBrowser.hpp"

#include "state/BuiltinNams.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>

namespace lunarrig {

namespace fs = std::filesystem;

namespace {

std::string lowerCase(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return std::tolower(c); });
    return out;
}

bool endsWithAny(std::string_view name, std::initializer_list<std::string_view> extensions)
{
    const std::string lower = lowerCase(name);
    for (std::string_view ext : extensions)
        if (lower.size() > ext.size() && lower.ends_with(ext))
            return true;
    return false;
}

// A name the browser leaves out: hidden files, macOS's resource forks and its __MACOSX folder in zips
bool hiddenName(std::string_view name)
{
    return name.empty() || name.front() == '.' || name == "__MACOSX";
}

// An entry name in a zip that's safe to use as a path inside it: '/'-separated, no empty, "." or ".." parts, no
// backslashes, not absolute. (The archive comes from anyone; its names are shown and looked up, and the Sampler
// extracts a picked one under its file name, which must be a plain name.)
bool plainEntryName(const std::string& name)
{
    if (name.empty() || name.front() == '/' || name.find('\\') != std::string::npos || name.find(':') != std::string::npos)
        return false;
    size_t start = 0;
    while (start <= name.size())
    {
        const size_t slash = std::min(name.find('/', start), name.size());
        const std::string_view part(name.data() + start, slash - start);
        if (part.empty() || part == "." || part == "..")
            return false;
        start = slash + 1;
    }
    return true;
}

void sortItems(std::vector<SampleBrowserItem>& items)
{
    std::stable_sort(items.begin(), items.end(), [](const SampleBrowserItem& a, const SampleBrowserItem& b) {
        const bool aSample = a.kind == SampleBrowserItem::Kind::Sample, bSample = b.kind == SampleBrowserItem::Kind::Sample;
        if (aSample != bSample)
            return !aSample;
        return naturalLess(a.name, b.name);
    });
}

std::optional<std::vector<SampleBrowserItem>> listArchive(const ArchivePath& at)
{
    // the whole archive's names, cut to the ones under `at.entry`
    const std::optional<std::vector<std::string>> names = listArchiveFiles(at.archive, 100000);
    if (!names)
        return std::nullopt;
    const std::string prefix = at.entry.empty() ? std::string() : at.entry + "/";
    const std::string top = at.archive + std::string(kArchiveSeparator);
    std::vector<SampleBrowserItem> items;
    std::set<std::string> folders;
    for (const std::string& name : *names)
    {
        if (items.size() >= kMaxSampleBrowserItems)
            break;
        if (!name.starts_with(prefix) || !plainEntryName(name))
            continue;
        const std::string rest = name.substr(prefix.size());
        const size_t slash = rest.find('/');
        const std::string first = rest.substr(0, slash);
        if (hiddenName(first))
            continue;
        if (slash != std::string::npos)
        {
            if (folders.insert(first).second)
                items.push_back({ SampleBrowserItem::Kind::Folder, first, top + prefix + first });
        }
        else if (isSampleFileName(first))
        {
            items.push_back({ SampleBrowserItem::Kind::Sample, first, top + name });
        }
    }
    sortItems(items);
    return items;
}

std::optional<std::vector<SampleBrowserItem>> listFolder(const std::string& location)
{
    const fs::path folder = pathFromUtf8(location);
    std::error_code ec;
    if (!fs::is_directory(folder, ec))
        return std::nullopt;
    fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec);
    if (ec)
        return std::nullopt;
    std::vector<SampleBrowserItem> items;
    for (const fs::directory_iterator end; it != end && items.size() < kMaxSampleBrowserItems; it.increment(ec))
    {
        if (ec)
            break;
        const std::string name = pathToUtf8(it->path().filename());
        if (hiddenName(name))
            continue;
        const std::string path = pathToUtf8(it->path());
        if (!isValidUtf8(path))
            continue; // a project couldn't say which file it is
        std::error_code typeEc;
        if (it->is_directory(typeEc))
            items.push_back({ SampleBrowserItem::Kind::Folder, name, path });
        else if (!it->is_regular_file(typeEc))
            continue;
        else if (isSampleArchiveName(name))
            items.push_back({ SampleBrowserItem::Kind::Archive, name, path + std::string(kArchiveSeparator) });
        else if (isSampleFileName(name))
            items.push_back({ SampleBrowserItem::Kind::Sample, name, path });
    }
    sortItems(items);
    return items;
}

} // namespace

bool isSampleFileName(std::string_view name)
{
    return endsWithAny(name, { ".wav", ".wave", ".aif", ".aiff", ".aifc", ".flac", ".mp3" });
}

bool isSampleArchiveName(std::string_view name)
{
    return endsWithAny(name, { ".zip", ".xpn" });
}

bool naturalLess(std::string_view a, std::string_view b)
{
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size())
    {
        const auto ca = static_cast<unsigned char>(a[i]), cb = static_cast<unsigned char>(b[j]);
        if (std::isdigit(ca) && std::isdigit(cb))
        {
            // compare the numbers: without leading zeros, the longer is larger; then digit by digit
            size_t ia = i, jb = j;
            while (ia < a.size() && a[ia] == '0')
                ++ia;
            while (jb < b.size() && b[jb] == '0')
                ++jb;
            size_t ea = ia, eb = jb;
            while (ea < a.size() && std::isdigit(static_cast<unsigned char>(a[ea])))
                ++ea;
            while (eb < b.size() && std::isdigit(static_cast<unsigned char>(b[eb])))
                ++eb;
            if (ea - ia != eb - jb)
                return ea - ia < eb - jb;
            const int order = a.substr(ia, ea - ia).compare(b.substr(jb, eb - jb));
            if (order != 0)
                return order < 0;
            i = ea;
            j = eb;
            continue;
        }
        const int la = std::tolower(ca), lb = std::tolower(cb);
        if (la != lb)
            return la < lb;
        ++i;
        ++j;
    }
    if (a.size() - i != b.size() - j)
        return a.size() - i < b.size() - j;
    return a < b; // the same but for case or zeros: a fixed order all the same
}

std::string normalizeSampleLocation(const std::string& location)
{
    if (isBuiltinPath(location))
        return std::string(kBuiltinSounds);
    if (const std::optional<ArchivePath> at = splitArchivePath(location))
    {
        std::string entry = at->entry;
        while (!entry.empty() && entry.back() == '/')
            entry.pop_back();
        return at->archive + std::string(kArchiveSeparator) + entry;
    }
    if (location.empty())
        return location;
    fs::path path = pathFromUtf8(location);
    std::error_code ec;
    if (isSampleArchiveName(location) && fs::is_regular_file(path, ec))
        return location + std::string(kArchiveSeparator);
    std::string text = location;
    while (text.size() > 1 && (text.back() == '/' || text.back() == '\\') && pathFromUtf8(text) != path.root_path())
        text.pop_back();
    return text;
}

std::optional<std::vector<SampleBrowserItem>> listSampleLocation(const std::string& location)
{
    const std::string normal = normalizeSampleLocation(location);
    if (normal.empty())
        return std::nullopt;
    if (isBuiltinPath(normal))
    {
        std::vector<SampleBrowserItem> items;
        for (const BuiltinNam& sound : builtinSounds())
            items.push_back({ SampleBrowserItem::Kind::Sample, pathToUtf8(pathFromUtf8(sound.file).stem()), normal + "/" + sound.file });
        return items;
    }
    if (const std::optional<ArchivePath> at = splitArchivePath(normal))
        return listArchive(*at);
    return listFolder(normal);
}

std::string sampleLocationOf(const std::string& samplePath)
{
    if (isBuiltinPath(samplePath))
        return std::string(kBuiltinSounds);
    if (const std::optional<ArchivePath> at = splitArchivePath(samplePath))
    {
        const size_t slash = at->entry.find_last_of('/');
        return at->archive + std::string(kArchiveSeparator) + (slash == std::string::npos ? std::string() : at->entry.substr(0, slash));
    }
    return pathToUtf8(pathFromUtf8(samplePath).parent_path());
}

std::string parentSampleLocation(const std::string& location)
{
    const std::string normal = normalizeSampleLocation(location);
    if (isBuiltinPath(normal))
        return normal;
    if (const std::optional<ArchivePath> at = splitArchivePath(normal))
    {
        if (at->entry.empty())
            return pathToUtf8(pathFromUtf8(at->archive).parent_path());
        const size_t slash = at->entry.find_last_of('/');
        return at->archive + std::string(kArchiveSeparator) + (slash == std::string::npos ? std::string() : at->entry.substr(0, slash));
    }
    const fs::path path = pathFromUtf8(normal);
    return path.has_parent_path() ? pathToUtf8(path.parent_path()) : normal;
}

std::optional<std::string> stepSample(const std::string& samplePath, int delta)
{
    const std::optional<std::vector<SampleBrowserItem>> items = listSampleLocation(sampleLocationOf(samplePath));
    if (!items)
        return std::nullopt;
    std::vector<const SampleBrowserItem*> samples;
    for (const SampleBrowserItem& item : *items)
        if (item.kind == SampleBrowserItem::Kind::Sample)
            samples.push_back(&item);
    if (samples.empty())
        return std::nullopt;
    const auto n = static_cast<int>(samples.size());
    int at = -1;
    for (int i = 0; i < n; ++i)
        if (samples[static_cast<size_t>(i)]->location == samplePath)
            at = i;
    const int next = at < 0 ? (delta >= 0 ? 0 : n - 1) : (((at + delta) % n) + n) % n;
    if (next == at)
        return std::nullopt;
    return samples[static_cast<size_t>(next)]->location;
}

std::string sampleLocationTitle(const std::string& location)
{
    const std::string normal = normalizeSampleLocation(location);
    if (isBuiltinPath(normal))
        return kDefaultsTitle;
    if (const std::optional<ArchivePath> at = splitArchivePath(normal))
    {
        std::string title = pathToUtf8(pathFromUtf8(at->archive).filename());
        size_t start = 0;
        while (start < at->entry.size())
        {
            const size_t slash = std::min(at->entry.find('/', start), at->entry.size());
            title += " › " + at->entry.substr(start, slash - start);
            start = slash + 1;
        }
        return title;
    }
    const std::string name = pathToUtf8(pathFromUtf8(normal).filename());
    return name.empty() ? normal : name;
}

} // namespace lunarrig
