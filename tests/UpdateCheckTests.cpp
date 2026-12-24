// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "state/UpdateCheck.hpp"
#include "ui/HttpGet.hpp"

#include <chrono>
#include <condition_variable>
#include <filesystem>

using namespace lunarrig;

namespace {

// Answers with a fixed body; or, with block set, waits until cancelled
class FakeFetcher final : public HttpFetcher {
public:
    FakeFetcher(std::optional<std::string> body, bool block = false)
        : fBody(std::move(body))
        , fBlock(block)
    {
    }

    std::optional<std::string> get(const char* url, size_t) override
    {
        std::unique_lock lock(fMutex);
        fUrl = url;
        ++fCalls;
        if (fBlock)
        {
            fCv.wait(lock, [this] { return fCancelled; });
            return std::nullopt;
        }
        return fBody;
    }

    void cancel() override
    {
        std::lock_guard lock(fMutex);
        fCancelled = true;
        fCv.notify_all();
    }

    std::mutex fMutex;
    std::condition_variable fCv;
    std::optional<std::string> fBody;
    bool fBlock = false;
    bool fCancelled = false;
    std::string fUrl;
    int fCalls = 0;
};

std::filesystem::path testCacheDir()
{
    const auto dir = std::filesystem::temp_directory_path() / "lunar-rig-test-update";
    std::filesystem::remove_all(dir);
    return dir;
}

std::string buildJson(const char* version, int build, const char* channel)
{
    return std::string(R"({"version": ")") + version + R"(", "build": )" + std::to_string(build)
        + R"(, "commit": "abc", "channel": ")" + channel + "\"}";
}

void waitFor(UpdateChecker& checker)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (checker.busy() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
}

} // namespace

TEST_CASE("versions parse and compare")
{
    CHECK(parseVersion("1.2.3") == Version { 1, 2, 3 });
    CHECK(parseVersion("v0.10.0") == Version { 0, 10, 0 });
    CHECK(parseVersion("V2") == Version { 2, 0, 0 });
    CHECK(parseVersion("1.2") == Version { 1, 2, 0 });
    for (const char* bad : { "", "v", "1.", ".1", "1.2.3.4", "1.2.3-beta", "1.2a", "latest", "1..2", "-1",
                             "12345678" })
        CHECK_MESSAGE(!parseVersion(bad), bad);

    CHECK(isNewerVersion("0.2.0", "0.1.0"));
    CHECK(isNewerVersion("v1.0", "0.9.9"));
    CHECK(isNewerVersion("0.1.10", "0.1.9")); // numbers, not text
    CHECK(!isNewerVersion("0.1.0", "0.1.0"));
    CHECK(!isNewerVersion("0.1.0", "0.2.0"));
    CHECK(!isNewerVersion("garbage", "0.1.0"));
    CHECK(!isNewerVersion("", "0.1.0"));
    CHECK(parseVersion(kAppVersion)); // the build's own version is one
}

TEST_CASE("the About dialog's version line")
{
    CHECK(aboutVersion("0.1.0", 368, "dev") == "Version 0.1.0 \xc2\xb7 Build 368 \xc2\xb7 Dev");
    CHECK(aboutVersion("1.0.0", 412, "release") == "Version 1.0.0 \xc2\xb7 Build 412");
    CHECK(aboutVersion("0.1.0", 0, "local") == "Version 0.1.0 \xc2\xb7 Local build");
}

TEST_CASE("the channel and the check follow the build until the user picks")
{
    CHECK(channelFor("", "dev") == Channel::Dev);
    CHECK(channelFor("", "release") == Channel::Release);
    CHECK(channelFor("", "local") == Channel::Release);
    CHECK(channelFor("release", "dev") == Channel::Release);
    CHECK(channelFor("dev", "release") == Channel::Dev);
    CHECK(updateCheckOn(std::nullopt, "dev"));
    CHECK(updateCheckOn(std::nullopt, "release"));
    CHECK(!updateCheckOn(std::nullopt, "local"));
    CHECK(updateCheckOn(true, "local"));
    CHECK(!updateCheckOn(false, "dev"));
}

TEST_CASE("build.json is read for its own channel only")
{
    CHECK(publishedBuild(buildJson("1.2.0", 41, "release"), Channel::Release) == PublishedBuild { "1.2.0", 41 });
    CHECK(publishedBuild(buildJson("0.1.0", 7, "dev"), Channel::Dev) == PublishedBuild { "0.1.0", 7 });
    CHECK(!publishedBuild(buildJson("0.1.0", 7, "dev"), Channel::Release));
    CHECK(!publishedBuild(buildJson("0.1.0", 0, "dev"), Channel::Dev));
    CHECK(!publishedBuild(buildJson("0.1.0-rc1", 7, "dev"), Channel::Dev));
    CHECK(!publishedBuild(R"({"version": "0.1.0", "build": "7", "channel": "dev"})", Channel::Dev));
    CHECK(!publishedBuild(R"({"version": "0.1.0", "build": 1.5, "channel": "dev"})", Channel::Dev));
    CHECK(!publishedBuild("Not Found", Channel::Dev));
    CHECK(!publishedBuild("[1, 2]", Channel::Dev));
    CHECK(!publishedBuild("", Channel::Release));
}

TEST_CASE("the update cache round-trips and is due once a day")
{
    const UpdateCache cache { 1700000000, { "1.4.2", 30 } };
    CHECK(UpdateCache::fromJson(cache.toJson()) == cache);
    CHECK(UpdateCache::fromJson("nonsense") == UpdateCache {});
    CHECK(UpdateCache::fromJson(R"({"checkedAt": "x", "version": "<script>", "build": 3})") == UpdateCache {});

    const auto file = UpdateCache::path(testCacheDir(), Channel::Dev);
    CHECK(file != UpdateCache::path(testCacheDir(), Channel::Release));
    CHECK(UpdateCache::load(file) == UpdateCache {});
    REQUIRE(cache.save(file));
    CHECK(UpdateCache::load(file) == cache);

    CHECK(UpdateCache {}.checkDue(1700000000));
    CHECK(!cache.checkDue(cache.checkedAt + 60));
    CHECK(!cache.checkDue(cache.checkedAt + UpdateCache::kInterval - 1));
    CHECK(cache.checkDue(cache.checkedAt + UpdateCache::kInterval));
    CHECK(cache.checkDue(cache.checkedAt - 60)); // the clock went back
}

TEST_CASE("the banner offers later builds that weren't dismissed, never older ones")
{
    const UpdateCache cache { 1, { "0.3.0", 50 } };
    CHECK(updateToShow(cache, "0.3.0", 49, 0) == cache.latest); // the same version, a later build
    CHECK(!updateToShow(cache, "0.3.0", 50, 0));                // up to date
    CHECK(!updateToShow(cache, "0.2.0", 51, 0));                // never an older build
    CHECK(!updateToShow(cache, "0.2.0", 49, 50));               // dismissed
    CHECK(updateToShow(cache, "0.2.0", 40, 49) == cache.latest); // a later one than the dismissed one
    CHECK(updateToShow(cache, "0.2.0", 0, 0) == cache.latest);  // a local build goes by the version
    CHECK(!updateToShow(cache, "0.3.0", 0, 0));
    CHECK(!updateToShow(UpdateCache {}, "0.2.0", 1, 0));
}

TEST_CASE("the update checker checks when due and records the latest build")
{
    const auto dir = testCacheDir();
    const auto file = UpdateCache::path(dir, Channel::Dev);
    auto fake = std::make_unique<FakeFetcher>(buildJson("9.8.7", 65, "dev"));
    FakeFetcher* fetcher = fake.get();
    UpdateChecker checker(std::move(fake), dir);

    const int64_t now = 1800000000;
    REQUIRE(checker.start(now, Channel::Dev));
    waitFor(checker);
    CHECK(checker.poll());
    CHECK(!checker.poll()); // once
    CHECK(fetcher->fUrl == buildJsonUrl(Channel::Dev));
    CHECK(UpdateCache::load(file) == UpdateCache { now, { "9.8.7", 65 } });

    // not again within a day, and not by another instance either
    CHECK(!checker.start(now + 3600, Channel::Dev));
    UpdateChecker other(std::make_unique<FakeFetcher>(std::nullopt), dir);
    CHECK(!other.start(now + 3600, Channel::Dev));
    CHECK(fetcher->fCalls == 1);

    // a day later it checks again; a failed check keeps the last known build
    fetcher->fBody = std::nullopt;
    REQUIRE(checker.start(now + UpdateCache::kInterval, Channel::Dev));
    waitFor(checker);
    CHECK(checker.poll());
    CHECK(UpdateCache::load(file) == UpdateCache { now + UpdateCache::kInterval, { "9.8.7", 65 } });

    // the other channel has its own day
    CHECK(checker.start(now + 60, Channel::Release));
    waitFor(checker);
    CHECK(fetcher->fUrl == buildJsonUrl(Channel::Release));
}

TEST_CASE("a check the user asks for runs at once, however lately it was checked")
{
    const auto dir = testCacheDir();
    const auto file = UpdateCache::path(dir, Channel::Dev);
    auto fake = std::make_unique<FakeFetcher>(buildJson("0.1.0", 390, "dev"));
    FakeFetcher* fetcher = fake.get();
    UpdateChecker checker(std::move(fake), dir);

    const int64_t now = 1800000000;
    REQUIRE(checker.start(now, Channel::Dev));
    waitFor(checker);
    CHECK(checker.poll());
    CHECK(checker.succeeded());

    // a build published minutes later is found by asking, not by the daily check
    fetcher->fBody = buildJson("0.1.0", 391, "dev");
    CHECK(!checker.start(now + 300, Channel::Dev));
    REQUIRE(checker.start(now + 300, Channel::Dev, true));
    waitFor(checker);
    CHECK(checker.poll());
    CHECK(checker.succeeded());
    CHECK(UpdateCache::load(file) == UpdateCache { now + 300, { "0.1.0", 391 } });

    // no answer: said so, and the last known build stays
    fetcher->fBody = std::nullopt;
    REQUIRE(checker.start(now + 301, Channel::Dev, true));
    waitFor(checker);
    CHECK(checker.poll());
    CHECK(!checker.succeeded());
    CHECK(UpdateCache::load(file).latest.build == 391);
}

TEST_CASE("the update checker's destructor cancels a running check")
{
    const auto dir = testCacheDir();
    {
        UpdateChecker checker(std::make_unique<FakeFetcher>(std::nullopt, true), dir);
        REQUIRE(checker.start(1800000000, Channel::Release));
        CHECK(checker.busy());
    } // would hang here if the check weren't cancelled
    CHECK(UpdateCache::load(UpdateCache::path(dir, Channel::Release)).latest.build == 0);
}

TEST_CASE("HttpGet gives nothing for unreachable servers, non-HTTPS URLs and after cancel")
{
    HttpGet http;
    CHECK(!http.get("https://127.0.0.1:1/", 1024)); // nothing listens on port 1
    CHECK(!http.get("http://127.0.0.1:1/", 1024));
    http.cancel();
    CHECK(!http.get("https://127.0.0.1:1/", 1024));
}
