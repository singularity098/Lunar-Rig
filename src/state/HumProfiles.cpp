// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/HumProfiles.hpp"

#include "state/ChainState.hpp"
#include "state/Paths.hpp"
#include "state/Preset.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace fs = std::filesystem;

namespace lunarrig {

namespace {

constexpr const char* kFormat = "lunar-rig-hum-profile";
constexpr const char* kExtension = ".json";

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

bool validName(const std::string& name)
{
    if (name.empty() || name == "." || name == ".." || name.back() == '.' || isWindowsDeviceName(name))
        return false;
    for (const unsigned char c : name)
    {
        if (c < 32 || std::string_view("<>:\"/\\|?*").find(static_cast<char>(c)) != std::string_view::npos)
            return false;
    }
    return true;
}

} // namespace

fs::path humProfilesDir()
{
    return configDir() / "hum-profiles";
}

std::vector<HumProfileEntry> listHumProfiles(const fs::path& dir)
{
    std::vector<HumProfileEntry> profiles;
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::directory_iterator(); it.increment(ec))
    {
        if (!it->is_regular_file(ec) || lowered(pathToUtf8(it->path().extension())) != kExtension
            || !isValidUtf8(pathToUtf8(it->path())))
            continue;
        profiles.push_back({ pathToUtf8(it->path().stem()), pathToUtf8(it->path()) });
    }
    std::sort(profiles.begin(), profiles.end(), [](const HumProfileEntry& a, const HumProfileEntry& b) {
        const std::string la = lowered(a.name), lb = lowered(b.name);
        return la != lb ? la < lb : a.name < b.name;
    });
    return profiles;
}

std::optional<fs::path> humProfilePath(const fs::path& dir, const std::string& name)
{
    const std::string fileName = trimmed(name);
    if (!validName(fileName))
        return std::nullopt;
    return dir / pathFromUtf8(fileName + kExtension);
}

std::string encodeHumProfile(const std::string& name, const nlohmann::json& learnt)
{
    const nlohmann::json file = { { "format", kFormat }, { "version", 1 }, { "name", name }, { "learnt", learnt } };
    return dumpJson(file, 1);
}

std::optional<nlohmann::json> decodeHumProfile(const std::string& text)
{
    if (text.size() > kMaxHumProfileBytes)
        return std::nullopt;
    nlohmann::json file = tryParseJson(text);
    if (file.is_discarded() || !file.is_object())
        return std::nullopt;
    const auto format = file.find("format");
    if (format == file.end() || !format->is_string() || format->get_ref<const std::string&>() != kFormat)
        return std::nullopt;
    if (jsonInt<int>(file, "version", 0) != 1)
        return std::nullopt;
    const auto learnt = file.find("learnt");
    if (learnt == file.end() || !learnt->is_object())
        return std::nullopt;
    return std::move(*learnt);
}

double humProfileMains(const nlohmann::json& learnt)
{
    if (!learnt.is_object())
        return 0.0;
    const auto it = learnt.find("mains");
    if (it == learnt.end())
        return 0.0;
    const float mains = jsonFloat(*it);
    return mains == 50.0f ? 50.0 : mains == 60.0f ? 60.0 : 0.0;
}

int humProfileLayers(const nlohmann::json& learnt)
{
    if (!learnt.is_object() || !learnt.contains("channels"))
        return 0;
    const auto it = learnt.find("stack");
    return it != learnt.end() && it->is_array() ? 1 + static_cast<int>(std::min<size_t>(it->size(), 1000)) : 1;
}

int humProfileId(const std::string& name)
{
    uint32_t hash = 2166136261u; // FNV-1a
    for (const char c : trimmed(name))
        hash = (hash ^ static_cast<unsigned char>(c)) * 16777619u;
    return 1 + static_cast<int>(hash % 16777215u);
}

std::string humProfileWithId(const fs::path& dir, int id)
{
    if (id > 0)
        for (const HumProfileEntry& entry : listHumProfiles(dir))
            if (humProfileId(entry.name) == id)
                return entry.name;
    return {};
}

std::optional<nlohmann::json> readHumProfile(const fs::path& dir, const std::string& name)
{
    const std::optional<fs::path> file = humProfilePath(dir, name);
    std::error_code ec;
    if (!file || !fs::is_regular_file(*file, ec) || fs::file_size(*file, ec) > kMaxHumProfileBytes || ec)
        return std::nullopt;
    const std::optional<std::string> text = readFile(*file);
    return text ? decodeHumProfile(*text) : std::nullopt;
}

bool saveHumProfile(const fs::path& file, const std::string& name, const nlohmann::json& learnt)
{
    if (!learnt.is_object())
        return false;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    return writeFileAtomic(file, encodeHumProfile(name, learnt));
}

bool deleteHumProfile(const fs::path& dir, const std::string& path)
{
    const fs::path file = pathFromUtf8(path);
    if (!isInsideDir(dir, file) || lowered(pathToUtf8(file.extension())) != kExtension)
        return false;
    std::error_code ec;
    return fs::remove(file, ec) && !ec;
}

fs::path learntExportFile(uint32_t instanceId)
{
    return cacheDir() / ("learnt-" + std::to_string(instanceId) + ".json");
}

} // namespace lunarrig
