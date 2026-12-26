// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/UpdateCheck.hpp"

#include "state/Json.hpp"
#include "state/Paths.hpp"

#include <nlohmann/json.hpp>

namespace lunarrig {

using nlohmann::json;

std::optional<Version> parseVersion(std::string_view text)
{
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V'))
        text.remove_prefix(1);
    Version version {};
    size_t part = 0;
    size_t i = 0;
    while (true)
    {
        // one number: digits only, at most 6 of them
        const size_t start = i;
        int value = 0;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9' && i - start < 6)
            value = value * 10 + (text[i++] - '0');
        if (i == start)
            return std::nullopt;
        version[part++] = value;
        if (i == text.size())
            return version;
        if (text[i] != '.' || part == version.size())
            return std::nullopt;
        ++i;
    }
}

std::string versionString(const Version& version)
{
    return std::to_string(version[0]) + "." + std::to_string(version[1]) + "." + std::to_string(version[2]);
}

bool isNewerVersion(std::string_view latest, std::string_view current)
{
    const std::optional<Version> a = parseVersion(latest), b = parseVersion(current);
    return a && b && *a > *b;
}

std::string aboutVersion(std::string_view version, int build, std::string_view channel)
{
    std::string text = "Version " + std::string(version);
    if (build <= 0 || (channel != "release" && channel != "dev"))
        return text + " \xc2\xb7 Local build";
    text += " \xc2\xb7 Build " + std::to_string(build);
    if (channel == "dev")
        text += " \xc2\xb7 Dev";
    return text;
}

const char* channelName(Channel channel)
{
    return channel == Channel::Dev ? "dev" : "release";
}

const char* buildJsonUrl(Channel channel)
{
    return channel == Channel::Dev
        ? "https://github.com/singularity098/lunar-rig/releases/download/dev/build.json"
        : "https://github.com/singularity098/lunar-rig/releases/latest/download/build.json";
}

const char* releasePageUrl(Channel channel)
{
    return channel == Channel::Dev ? "https://github.com/singularity098/lunar-rig/releases/tag/dev"
                                   : "https://github.com/singularity098/lunar-rig/releases/latest";
}

Channel channelFor(std::string_view chosen, std::string_view buildChannel)
{
    if (chosen == "dev" || chosen == "release")
        return chosen == "dev" ? Channel::Dev : Channel::Release;
    return buildChannel == "dev" ? Channel::Dev : Channel::Release;
}

bool updateCheckOn(std::optional<bool> chosen, std::string_view buildChannel)
{
    return chosen.value_or(buildChannel != "local");
}

namespace {

constexpr int64_t kMaxBuild = 1000000000;

// A build number out of JSON: a whole number from 1 up, else 0
int buildNumber(const json& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number_integer())
        return 0;
    const int64_t value = it->get<int64_t>();
    return value > 0 && value <= kMaxBuild ? static_cast<int>(value) : 0;
}

std::optional<std::string> versionIn(const json& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_string())
        return std::nullopt;
    if (const std::optional<Version> version = parseVersion(it->get<std::string>()))
        return versionString(*version);
    return std::nullopt;
}

} // namespace

std::optional<PublishedBuild> publishedBuild(std::string_view text, Channel channel)
{
    try
    {
        const json root = parseJson(text);
        if (!root.is_object())
            return std::nullopt;
        const auto name = root.find("channel");
        if (name == root.end() || !name->is_string() || name->get<std::string>() != channelName(channel))
            return std::nullopt;
        const std::optional<std::string> version = versionIn(root, "version");
        const int build = buildNumber(root, "build");
        if (version && build > 0)
            return PublishedBuild { *version, build };
    }
    catch (const json::exception&)
    {
    }
    return std::nullopt;
}

std::string UpdateCache::toJson() const
{
    return dumpJson(json { { "checkedAt", checkedAt }, { "version", latest.version }, { "build", latest.build } }, 2);
}

UpdateCache UpdateCache::fromJson(std::string_view text)
{
    UpdateCache cache;
    try
    {
        const json root = parseJson(text);
        if (!root.is_object())
            return cache;
        if (const auto it = root.find("checkedAt"); it != root.end() && it->is_number_integer())
            cache.checkedAt = it->get<int64_t>();
        const std::optional<std::string> version = versionIn(root, "version");
        const int build = buildNumber(root, "build");
        if (version && build > 0)
            cache.latest = { *version, build };
    }
    catch (const json::exception&)
    {
    }
    return cache;
}

std::filesystem::path UpdateCache::path(const std::filesystem::path& dir, Channel channel)
{
    return dir / (channel == Channel::Dev ? "update-dev.json" : "update-release.json");
}

UpdateCache UpdateCache::load(const std::filesystem::path& file)
{
    const std::optional<std::string> text = readFile(file);
    return text ? fromJson(*text) : UpdateCache {};
}

bool UpdateCache::save(const std::filesystem::path& file) const
{
    return writeFileAtomic(file, toJson());
}

std::optional<PublishedBuild> updateToShow(const UpdateCache& cache, std::string_view version, int build,
                                           int dismissedBuild)
{
    const PublishedBuild& latest = cache.latest;
    if (latest.build <= 0 || latest.build <= dismissedBuild)
        return std::nullopt;
    if (build > 0 ? latest.build <= build : !isNewerVersion(latest.version, version))
        return std::nullopt;
    return latest;
}

UpdateChecker::UpdateChecker(std::unique_ptr<HttpFetcher> fetcher, std::filesystem::path cacheDirectory)
    : fFetcher(std::move(fetcher))
    , fCacheDir(std::move(cacheDirectory))
{
}

UpdateChecker::~UpdateChecker()
{
    stop();
}

bool UpdateChecker::start(int64_t now, Channel channel, bool asked)
{
    if (fBusy.load())
        return false;
    if (fThread.joinable())
        fThread.join(); // the last check's thread, already finished
    const std::filesystem::path file = UpdateCache::path(fCacheDir, channel);
    UpdateCache cache = UpdateCache::load(file);
    if (!asked && !cache.checkDue(now))
        return false;
    // claim this check, so other instances opening now don't make their own (a failed check waits a day too)
    cache.checkedAt = now;
    cache.save(file);
    fBusy = true;
    fThread = std::thread([this, now, channel, file] {
        // build.json is a few lines
        std::optional<PublishedBuild> latest;
        if (const std::optional<std::string> body = fFetcher->get(buildJsonUrl(channel), 1 << 16))
            latest = publishedBuild(*body, channel);
        if (latest)
            UpdateCache { now, *latest }.save(file);
        fSucceeded = latest.has_value();
        fFinished = true;
        fBusy = false;
    });
    return true;
}

void UpdateChecker::stop()
{
    if (!fThread.joinable())
        return;
    if (fBusy.load())
        fFetcher->cancel();
    fThread.join();
}

} // namespace lunarrig
