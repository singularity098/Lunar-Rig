// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace lunarrig {

// The update check: at most once a day, the UI reads build.json from the chosen channel's GitHub release and shows a
// banner when it describes a newer build than this one. Nothing is downloaded or installed; the banner opens the
// release page. Off in Settings (and off to start with in a local build). Settings' Check Now checks at once, however
// lately it was done and with the daily check off too (owner, 2026-12-24: several builds a day).

// This build: the project version in CMakeLists.txt, the CI run number (0 for a local build) and "release", "dev" or
// "local"
inline constexpr const char* kAppVersion = LUNAR_RIG_VERSION;
inline constexpr int kAppBuild = LUNAR_RIG_BUILD;
inline constexpr const char* kAppChannel = LUNAR_RIG_CHANNEL;

// What the About dialog says: "Version 0.1.0 · Build 368 · Dev", "Version 1.0.0 · Build 412" for a release,
// "Version 0.1.0 · Local build"
std::string aboutVersion(std::string_view version, int build, std::string_view channel);

// The channels builds are published on
enum class Channel { Release, Dev };
const char* channelName(Channel channel);         // "release", "dev": as in build.json and the settings
const char* buildJsonUrl(Channel channel);        // what the check reads
const char* releasePageUrl(Channel channel);      // what the banner opens
// The channel to check: the one picked in Settings ("release" or "dev"), else the build's own (release for a local one)
Channel channelFor(std::string_view chosen, std::string_view buildChannel);
// Whether to check at all: what Settings says, else on, except in a local build
bool updateCheckOn(std::optional<bool> chosen, std::string_view buildChannel);

// major.minor.patch; "v1.2" and "1.2.0" are the same version. Anything else (pre-release suffixes, other text) is not
// a version, so it never shows a banner.
using Version = std::array<int, 3>;
std::optional<Version> parseVersion(std::string_view text);
std::string versionString(const Version& version);
// Whether latest is a newer version than current (false if either isn't a version)
bool isNewerVersion(std::string_view latest, std::string_view current);

struct PublishedBuild {
    std::string version;
    int build = 0;

    bool operator==(const PublishedBuild&) const = default;
};

// The build a channel's build.json describes, or nothing for anything unexpected (another channel's included)
std::optional<PublishedBuild> publishedBuild(std::string_view json, Channel channel);

// The last check of one channel, shared by every instance: a small JSON file per channel in cacheDir()
struct UpdateCache {
    int64_t checkedAt = 0; // seconds since the epoch; also set when a check starts, so instances don't all check
    PublishedBuild latest; // build 0 until a check succeeds

    static constexpr int64_t kInterval = 24 * 60 * 60;
    bool checkDue(int64_t now) const { return now - checkedAt >= kInterval || now < checkedAt; }

    std::string toJson() const;
    static UpdateCache fromJson(std::string_view json);
    static std::filesystem::path path(const std::filesystem::path& dir, Channel channel);
    static UpdateCache load(const std::filesystem::path& file);
    bool save(const std::filesystem::path& file) const;

    bool operator==(const UpdateCache&) const = default;
};

// The build the banner offers, if any: a later one than this (by build number; a local build has none, so there by a
// higher version) and not dismissed
std::optional<PublishedBuild> updateToShow(const UpdateCache& cache, std::string_view version, int build,
                                           int dismissedBuild);

// An HTTPS GET that another thread can cancel (the platform's, in src/ui/HttpGet.cpp; tests use their own)
class HttpFetcher {
public:
    virtual ~HttpFetcher() = default;
    // The response body if the server answered 200, up to maxBytes
    virtual std::optional<std::string> get(const char* url, size_t maxBytes) = 0;
    // Makes a running get() (or the next one) return nothing soon; called from another thread
    virtual void cancel() = 0;
};

// Runs a due check on a background thread and records the result in the cache file
class UpdateChecker {
public:
    explicit UpdateChecker(std::unique_ptr<HttpFetcher> fetcher, std::filesystem::path cacheDirectory);
    ~UpdateChecker(); // cancels a running check and waits for it

    UpdateChecker(const UpdateChecker&) = delete;
    UpdateChecker& operator=(const UpdateChecker&) = delete;

    // Starts a check of the channel if its cache says one is due (or whatever it says: `asked`, the user's own) and none
    // is running; true if it started
    bool start(int64_t now, Channel channel, bool asked = false);
    // True once after a check finished (whether it found anything or not): time to reload the cache
    bool poll() { return fFinished.exchange(false); }
    bool busy() const { return fBusy.load(); }
    // Whether the last finished check got the channel's build (not without a connection, or a build published there)
    bool succeeded() const { return fSucceeded.load(); }
    // Stops a running check, if any, and waits for its thread
    void stop();

private:
    std::unique_ptr<HttpFetcher> fFetcher;
    std::filesystem::path fCacheDir;
    std::thread fThread;
    std::atomic<bool> fBusy { false };
    std::atomic<bool> fFinished { false };
    std::atomic<bool> fSucceeded { false };
};

} // namespace lunarrig
