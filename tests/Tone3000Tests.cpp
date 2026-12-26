// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"
#include "state/Sha256.hpp"
#include "state/Tone3000.hpp"

#include <chrono>
#include <filesystem>
#include <thread>

using namespace lunarrig;
using namespace lunarrig::t3k;
namespace fs = std::filesystem;

namespace {

std::string hex(const std::array<uint8_t, 32>& digest)
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    for (const uint8_t b : digest)
    {
        out += kHex[b >> 4];
        out += kHex[b & 15];
    }
    return out;
}

// HTTP answered by a handler, every request logged
struct FakeHttp final : HttpTransport {
    struct Shared {
        std::mutex mutex;
        std::function<std::optional<HttpResponse>(const HttpRequest&)> handler;
        std::vector<HttpRequest> requests;
    };
    std::shared_ptr<Shared> shared;
    explicit FakeHttp(std::shared_ptr<Shared> s) : shared(std::move(s)) {}
    std::optional<HttpResponse> send(const HttpRequest& request) override
    {
        std::function<std::optional<HttpResponse>(const HttpRequest&)> handler;
        {
            std::lock_guard lock(shared->mutex);
            shared->requests.push_back(request);
            handler = shared->handler;
        }
        return handler ? handler(request) : std::nullopt;
    }
    void cancel() override {}
};

struct FakeStore final : TokenStore {
    std::shared_ptr<std::optional<std::string>> secret = std::make_shared<std::optional<std::string>>();
    std::optional<std::string> load() override { return *secret; }
    bool save(const std::string& value) override
    {
        *secret = value;
        return true;
    }
    void clear() override { secret->reset(); }
};

// The browser's redirect: whatever the test puts in `target`
struct FakeServer final : CallbackServer {
    struct Shared {
        std::mutex mutex;
        std::optional<std::string> target;
    };
    std::shared_ptr<Shared> shared;
    explicit FakeServer(std::shared_ptr<Shared> s) : shared(std::move(s)) {}
    bool listen() override { return true; }
    int port() const override { return 4321; }
    std::optional<std::string> wait(const std::function<bool()>& cancelled, int timeoutMs) override
    {
        for (int waited = 0; waited < timeoutMs && !cancelled(); waited += 5)
        {
            {
                std::lock_guard lock(shared->mutex);
                if (shared->target)
                    return std::exchange(shared->target, std::nullopt);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return std::nullopt;
    }
};

HttpResponse ok(std::string body) { return { 200, std::move(body), {}, -1 }; }
HttpResponse status(int code, std::string body = {}) { return { code, std::move(body), {}, -1 }; }

const char* kToneJson = R"({"id":117833,"user_id":"c5b78330-855e","title":"Friedman BE-100","description":"Drive",
  "images":["https://assets.tone3000.com/a.jpg"],"is_public":true,"license":"cc-by-nc-sa","models_count":2,
  "sizes":null,"a1_models_count":1,"a2_models_count":2,"custom_models_count":0,"irs_count":0,
  "makes":[{"id":1,"name":"Friedman BE-100 Deluxe"}],
  "user":{"id":"c5b78330","username":"amalgamaudio","avatar_url":"https://assets.tone3000.com/b.jpg",
          "display_name":"AmalgamAudio","is_verified":true,"url":"https://www.tone3000.com/amalgamaudio"},
  "url":"https://www.tone3000.com/tones/friedman-117833","format":"nam","gear":"amp-cab"})";

} // namespace

TEST_CASE("SHA-256 matches the standard's test vectors")
{
    CHECK(hex(sha256("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(hex(sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(hex(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))
          == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(hex(sha256(std::string(1000000, 'a'))) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("PKCE: base64url and the S256 challenge of RFC 7636's example")
{
    const uint8_t bytes[] = { 0xfb, 0xff, 0x01 };
    CHECK(base64Url(bytes, 3) == "-_8B");
    CHECK(base64Url(bytes, 2) == "-_8");
    CHECK(base64Url(bytes, 1) == "-w");
    CHECK(codeChallenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk") == "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM");
    const Pkce pkce = makePkce();
    CHECK(pkce.verifier.size() == 43);
    CHECK(pkce.challenge == codeChallenge(pkce.verifier));
    CHECK(makePkce().verifier != pkce.verifier);
}

TEST_CASE("the authorize URL asks for PKCE S256, the flow, and the catalog to show")
{
    AuthorizeRequest request;
    request.redirectUri = "http://127.0.0.1:4321/callback";
    request.challenge = "abc";
    request.state = "xyz";
    request.format = "nam";
    std::string url = authorizeUrl(request);
    CHECK(url.starts_with("https://www.tone3000.com/api/v1/oauth/authorize?client_id="));
    const auto query = parseQuery(url.substr(url.find('?') + 1));
    CHECK(query.at("redirect_uri") == "http://127.0.0.1:4321/callback");
    CHECK(query.at("response_type") == "code");
    CHECK(query.at("code_challenge") == "abc");
    CHECK(query.at("code_challenge_method") == "S256");
    CHECK(query.at("state") == "xyz");
    CHECK(query.at("prompt") == "select_tone");
    CHECK(query.at("format") == "nam");
    CHECK(query.at("architecture") == "2");
    CHECK(query.at("menubar") == "true");
    CHECK(query.at("preview") == "true");

    request.prompt = Prompt::LoadTone;
    request.toneId = "42";
    request.format = "ir";
    url = authorizeUrl(request);
    const auto load = parseQuery(url.substr(url.find('?') + 1));
    CHECK(load.at("prompt") == "load_tone");
    CHECK(load.at("tone_id") == "42");
    CHECK(load.count("architecture") == 0); // IRs have none
    CHECK(load.count("preview") == 0);
}

TEST_CASE("the loopback callback is read from the request's target")
{
    const std::optional<Callback> callback = parseCallback("/callback?code=c%2B1&state=s&tone_id=42");
    REQUIRE(callback);
    CHECK(callback->code == "c+1");
    CHECK(callback->state == "s");
    CHECK(callback->toneId == "42");
    CHECK_FALSE(callback->canceled);
    CHECK(parseCallback("/callback?canceled=true&state=s")->canceled);
    CHECK(parseCallback("/callback?error=access_denied")->error == "access_denied");
    CHECK_FALSE(parseCallback("/favicon.ico"));
    CHECK_FALSE(parseCallback("/callbackx?code=1"));
}

TEST_CASE("tokens: the token response, an hour by default, and stored as JSON")
{
    const std::optional<Tokens> tokens =
        parseTokenResponse(R"({"access_token":"a","refresh_token":"r","expires_in":120,"token_type":"bearer"})", 1000);
    REQUIRE(tokens);
    CHECK(tokens->access == "a");
    CHECK(tokens->refresh == "r");
    CHECK(tokens->expiresAt == 1120);
    CHECK(tokens->due(1061));
    CHECK_FALSE(tokens->due(1059));
    CHECK(parseTokenResponse(R"({"access_token":"a"})", 0)->expiresAt == 3600);
    CHECK_FALSE(parseTokenResponse(R"({"error":"invalid_grant"})", 0));
    CHECK_FALSE(parseTokenResponse("not json", 0));
    CHECK(Tokens::fromJson(tokens->toJson()) == tokens);
    CHECK_FALSE(Tokens::fromJson("{}"));
    CHECK(parseOAuthError(R"({"error":"invalid_grant","error_description":"expired"})").description == "expired");
}

TEST_CASE("tones, models and users are read leniently from the API's JSON")
{
    const std::optional<Tone> tone = parseTone(kToneJson);
    REQUIRE(tone);
    CHECK(tone->id == 117833);
    CHECK(tone->title == "Friedman BE-100");
    CHECK(tone->gear == "amp-cab");
    CHECK(tone->format == "nam");
    CHECK(tone->image() == "https://assets.tone3000.com/a.jpg");
    CHECK(tone->user.username == "amalgamaudio");
    CHECK(tone->user.name() == "AmalgamAudio");
    CHECK(tone->user.id == "c5b78330");
    CHECK(tone->makes == std::vector<std::string> { "Friedman BE-100 Deluxe" });
    CHECK(defaultArchitecture(*tone) == "2");
    CHECK(architecturesOf(*tone) == std::vector<std::string> { "2", "1" });

    const std::optional<Page<Tone>> feed = parseTones(std::string(R"({"data":[)") + kToneJson + R"(,{"id":"x"}]})");
    REQUIRE(feed);
    CHECK(feed->items.size() == 1); // the one without an id is left out
    CHECK(feed->totalPages == 1);
    const std::optional<Page<Tone>> paged =
        parseTones(std::string(R"({"data":[)") + kToneJson + R"(],"page":2,"page_size":25,"total":30,"total_pages":2})");
    REQUIRE(paged);
    CHECK(paged->page == 2);
    CHECK(paged->totalPages == 2);

    const std::optional<Page<Model>> models = parseModels(
        R"({"data":[{"id":5,"tone_id":117833,"name":"Drive 1","size":"standard","architecture_version":"2",
           "model_url":"https://www.tone3000.com/api/v1/models/5/download"},
           {"id":6,"name":"Evil","model_url":"file:///etc/passwd"}],"page":1,"total_pages":1})");
    REQUIRE(models);
    REQUIRE(models->items.size() == 2);
    CHECK(models->items[0].architecture == "2");
    CHECK(models->items[1].modelUrl.empty()); // https only

    CHECK(parseUser(R"({"id":"u1","username":"me","display_name":null,"avatar_url":"javascript:x"})")->avatarUrl.empty());
    CHECK_FALSE(parseUser("[]"));
}

TEST_CASE("TONE3000's labels for gear, format and licence")
{
    CHECK(gearLabel("amp-cab") == "Amp + Cab");
    CHECK(gearLabel("full-rig") == "Amp + Cab");
    CHECK(gearLabel("cab") == "Cabinet");
    CHECK(gearLabel("space") == "Spaces");
    CHECK(formatLabel("nam") == "NAM");
    CHECK(formatLabel("ir") == "IR");
    CHECK(licenseLabel("cc-by-nc-sa") == "CC BY-NC-SA");
    CHECK(licenseLabel("cco") == "CC0");
    CHECK(licenseLabel("t3k") == "T3K");
    CHECK(playableFormat("nam"));
    CHECK(playableFormat("ir"));
    CHECK_FALSE(playableFormat("proteus"));
    CHECK(listPath(List::Favorited, 2) == "/api/v1/tones/favorited?page=2&page_size=25");
    CHECK(listPath(List::Trending, 3) == "/api/v1/tones/trending");
    CHECK_FALSE(listPaged(List::Latest));
}

TEST_CASE("downloaded models get plain file names in the cache")
{
    CHECK(plainFileName("Drive / Lead: 1?") == "Drive _ Lead_ 1_");
    CHECK(plainFileName("..") == "model");
    CHECK(plainFileName("Aux") == "_Aux");
    CHECK(plainFileName(" .hidden. ") == "hidden");
    CHECK(plainFileName(std::string(300, 'x')).size() == 100);
    testing::setEnv("LUNAR_RIG_CACHE_DIR", pathToUtf8(fs::temp_directory_path() / "lunar-rig-t3k-cache"));
    Model model;
    model.id = 77;
    model.name = "../../evil";
    const fs::path file = modelFile(model, "nam");
    CHECK(file.parent_path() == modelsDir() / "77");
    CHECK(file.filename() == "_.._evil.nam");
    CHECK(modelFile(model, "ir").extension() == ".wav");
    CHECK(toneImageFile(77, "https://x/y.PNG").filename() == "tone.png");
    CHECK(toneImageFile(77, "https://x/y").filename() == "tone.jpg");
}

TEST_CASE("a block's TONE3000 origin round-trips through its config")
{
    const Tone tone = *parseTone(kToneJson);
    Model model;
    model.id = 5;
    model.name = "Drive 1";
    const BlockOrigin origin = BlockOrigin::of(tone, model);
    nlohmann::json config = { { "path", "/x.nam" }, { kConfigKey, origin.toJson() } };
    const std::optional<BlockOrigin> back = blockOrigin(config);
    REQUIRE(back);
    CHECK(back->toneId == 117833);
    CHECK(back->modelId == 5);
    CHECK(back->creator == "amalgamaudio");
    CHECK(back->creatorShown() == "AmalgamAudio");
    CHECK(back->license == "cc-by-nc-sa");
    CHECK(back->url == tone.url);
    CHECK_FALSE(blockOrigin(nlohmann::json { { "path", "/x.nam" } }));
    CHECK_FALSE(blockOrigin(nlohmann::json { { kConfigKey, { { "tone", 1 } } } }));
}

TEST_CASE("the session refreshes a token that's due, retries a 401 once, and signs out when the refresh is refused")
{
    auto shared = std::make_shared<FakeHttp::Shared>();
    FakeHttp http(shared);
    FakeStore store;
    int64_t now = 1000;
    store.save(Tokens { "old", "r1", 1030 }.toJson()); // due: within a minute of running out
    Session session(store, [&now] { return now; });
    REQUIRE(session.signedIn());

    shared->handler = [](const HttpRequest& request) -> std::optional<HttpResponse> {
        if (request.url.ends_with("/oauth/token"))
        {
            CHECK(request.method == "POST");
            CHECK(request.body.find("grant_type=refresh_token&refresh_token=r1") != std::string::npos);
            return ok(R"({"access_token":"new","refresh_token":"r2","expires_in":3600})");
        }
        return request.bearer == "new" ? ok("{}") : status(401);
    };
    CHECK(session.get(http, "/api/v1/user", 1000).ok());
    CHECK(Tokens::fromJson(**store.secret)->access == "new");
    CHECK(Tokens::fromJson(**store.secret)->refresh == "r2");

    // a 401 with a token that isn't due: one refresh, then the request again
    shared->requests.clear();
    int served = 0;
    shared->handler = [&served](const HttpRequest& request) -> std::optional<HttpResponse> {
        if (request.url.ends_with("/oauth/token"))
            return ok(R"({"access_token":"newer","refresh_token":"r3","expires_in":3600})");
        ++served;
        return request.bearer == "newer" ? ok("{}") : status(401);
    };
    CHECK(session.get(http, "/api/v1/user", 1000).ok());
    CHECK(served == 2);

    // the refresh refused (invalid_grant): signed out, tokens deleted
    now += 7200;
    shared->handler = [](const HttpRequest& request) -> std::optional<HttpResponse> {
        if (request.url.ends_with("/oauth/token"))
            return status(400, R"({"error":"invalid_grant"})");
        return ok("{}");
    };
    const Session::Result result = session.get(http, "/api/v1/user", 1000);
    CHECK(result.status == Session::Status::SignedOut);
    CHECK_FALSE(session.signedIn());
    CHECK_FALSE(store.secret->has_value());
}

TEST_CASE("the session keeps its tokens through a network failure and takes another instance's refresh")
{
    auto shared = std::make_shared<FakeHttp::Shared>();
    FakeHttp http(shared);
    FakeStore store;
    int64_t now = 1000;
    store.save(Tokens { "a", "r", 1010 }.toJson());
    Session session(store, [&now] { return now; });
    shared->handler = [](const HttpRequest&) -> std::optional<HttpResponse> { return std::nullopt; };
    CHECK(session.get(http, "/api/v1/user", 1000).status == Session::Status::Failed);
    CHECK(session.signedIn());

    // another instance refreshed meanwhile: its tokens are used, without refreshing again
    store.save(Tokens { "theirs", "r9", 5000 }.toJson());
    shared->requests.clear();
    shared->handler = [](const HttpRequest& request) -> std::optional<HttpResponse> {
        CHECK_FALSE(request.url.ends_with("/oauth/token"));
        return request.bearer == "theirs" ? ok("{}") : status(401);
    };
    CHECK(session.get(http, "/api/v1/user", 1000).ok());
}

TEST_CASE("redirects are followed with the token sent to TONE3000 only")
{
    auto shared = std::make_shared<FakeHttp::Shared>();
    FakeHttp http(shared);
    FakeStore store;
    store.save(Tokens { "tok", "r", 99999999999 }.toJson());
    Session session(store, [] { return int64_t(1000); });
    shared->handler = [](const HttpRequest& request) -> std::optional<HttpResponse> {
        if (request.url == "https://www.tone3000.com/api/v1/models/5/download")
        {
            CHECK(request.bearer == "tok");
            return HttpResponse { 302, {}, "https://storage.example.com/signed?x=1", -1 };
        }
        CHECK(request.url == "https://storage.example.com/signed?x=1");
        CHECK(request.bearer.empty());
        return ok("model");
    };
    const Session::Result result = session.get(http, "https://www.tone3000.com/api/v1/models/5/download", 1000);
    CHECK(result.ok());
    CHECK(result.response.body == "model");
    // and never to plain HTTP
    shared->handler = [](const HttpRequest&) -> std::optional<HttpResponse> {
        return HttpResponse { 302, {}, "http://insecure.example.com/x", -1 };
    };
    CHECK_FALSE(session.get(http, "/api/v1/models/5/download", 1000).ok());
    CHECK(session.fetch(http, "http://assets/x.jpg", 1000).status == Session::Status::Failed);
}

TEST_CASE("the session stays under the rate limit and waits out a 429")
{
    auto shared = std::make_shared<FakeHttp::Shared>();
    FakeHttp http(shared);
    FakeStore store;
    int64_t now = 1000;
    store.save(Tokens { "tok", "r", 99999999999 }.toJson());
    Session session(store, [&now] { return now; });
    session.sleepFor = [&now](int64_t seconds) { now += seconds; };
    shared->handler = [](const HttpRequest&) -> std::optional<HttpResponse> { return ok("{}"); };
    for (int i = 0; i < Session::kRequestsPerMinute; ++i)
        CHECK(session.get(http, "/api/v1/user", 100).ok());
    CHECK(session.waitedSeconds() == 0);
    CHECK(session.get(http, "/api/v1/user", 100).ok());
    CHECK(session.waitedSeconds() == 60); // the next minute

    int calls = 0;
    shared->handler = [&calls](const HttpRequest&) -> std::optional<HttpResponse> {
        return ++calls == 1 ? HttpResponse { 429, {}, {}, 7 } : ok("{}");
    };
    CHECK(session.get(http, "/api/v1/user", 100).ok());
    CHECK(session.waitedSeconds() == 67);
}

namespace {

struct ServiceFixture {
    std::shared_ptr<FakeHttp::Shared> http = std::make_shared<FakeHttp::Shared>();
    std::shared_ptr<FakeServer::Shared> server = std::make_shared<FakeServer::Shared>();
    std::shared_ptr<std::optional<std::string>> secret;
    std::vector<std::string> opened;
    std::unique_ptr<Service> service;

    explicit ServiceFixture(bool signedIn)
    {
        testing::setEnv("LUNAR_RIG_CACHE_DIR", pathToUtf8(fs::temp_directory_path() / "lunar-rig-t3k-service"));
        fs::remove_all(fs::temp_directory_path() / "lunar-rig-t3k-service");
        auto store = std::make_unique<FakeStore>();
        secret = store->secret;
        if (signedIn)
            store->save(Tokens { "tok", "r", 99999999999 }.toJson());
        http->handler = [](const HttpRequest& request) -> std::optional<HttpResponse> {
            if (request.url.ends_with("/api/v1/user"))
                return ok(R"({"id":"u1","username":"me","avatar_url":"https://assets.tone3000.com/me.jpg"})");
            return status(404);
        };
        Platform platform;
        platform.transport = [this] { return std::make_unique<FakeHttp>(http); };
        platform.callbackServer = [this] { return std::make_unique<FakeServer>(server); };
        platform.tokens = std::move(store);
        platform.openUrl = [this](const std::string& url) { opened.push_back(url); };
        service = std::make_unique<Service>(std::move(platform));
    }

    // Polls until `done` or about two seconds
    template <typename Done>
    bool until(Done done)
    {
        for (int i = 0; i < 400; ++i)
        {
            service->poll();
            if (done())
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }
};

} // namespace

TEST_CASE("signing in through the Select flow: the browser, the callback, the tokens and the tone picked")
{
    if (!available())
        return; // a build without a key never starts a flow (checked below)
    ServiceFixture fixture(false);
    Service& service = *fixture.service;
    CHECK(service.authState() == Service::AuthState::SignedOut);
    fixture.http->handler = [](const HttpRequest& request) -> std::optional<HttpResponse> {
        if (request.url.ends_with("/oauth/token"))
        {
            CHECK(request.body.find("grant_type=authorization_code&code=thecode&code_verifier=") != std::string::npos);
            CHECK(request.body.find("redirect_uri=http%3A%2F%2F127.0.0.1%3A4321%2Fcallback") != std::string::npos);
            return ok(R"({"access_token":"a","refresh_token":"r","expires_in":3600})");
        }
        if (request.url.ends_with("/api/v1/user"))
            return ok(R"({"id":"u1","username":"me"})");
        return status(404);
    };
    service.startFlow(Prompt::SelectTone, "nam");
    CHECK(service.authState() == Service::AuthState::Waiting);
    REQUIRE(fixture.until([&] { return !fixture.opened.empty(); }));
    const std::string& url = fixture.opened.front();
    const auto query = parseQuery(url.substr(url.find('?') + 1));
    {
        // a response to another request is ignored
        std::lock_guard lock(fixture.server->mutex);
        fixture.server->target = "/callback?code=thecode&state=forged&tone_id=42";
    }
    REQUIRE(fixture.until([&] { return service.authState() == Service::AuthState::SignedOut; }));
    CHECK(service.takeEvents().at(0).kind == Service::Event::Kind::Message);

    service.startFlow(Prompt::SelectTone, "nam");
    fixture.opened.clear();
    REQUIRE(fixture.until([&] { return !fixture.opened.empty(); }));
    const auto second = parseQuery(fixture.opened.front().substr(fixture.opened.front().find('?') + 1));
    CHECK(second.at("state") != query.at("state"));
    {
        std::lock_guard lock(fixture.server->mutex);
        fixture.server->target = "/callback?code=thecode&state=" + urlEncode(second.at("state")) + "&tone_id=42";
    }
    std::vector<Service::Event> events;
    REQUIRE(fixture.until([&] {
        for (Service::Event& event : service.takeEvents())
            events.push_back(event);
        return std::any_of(events.begin(), events.end(),
                           [](const Service::Event& e) { return e.kind == Service::Event::Kind::Selected; });
    }));
    CHECK(service.authState() == Service::AuthState::SignedIn);
    CHECK(Tokens::fromJson(**fixture.secret)->access == "a");
    const auto selected = std::find_if(events.begin(), events.end(),
                                       [](const Service::Event& e) { return e.kind == Service::Event::Kind::Selected; });
    CHECK(selected->toneId == 42);
    REQUIRE(fixture.until([&] { return service.user().has_value(); }));
    CHECK(service.user()->username == "me");
}

TEST_CASE("without a key, no flow starts")
{
    if (available())
        return;
    ServiceFixture fixture(false);
    fixture.service->startFlow(Prompt::SelectTone, "nam");
    CHECK(fixture.service->authState() == Service::AuthState::SignedOut);
    CHECK(fixture.service->takeEvents().at(0).kind == Service::Event::Kind::Message);
}

TEST_CASE("the lists, a tone's models and a model's download")
{
    ServiceFixture fixture(true);
    Service& service = *fixture.service;
    REQUIRE(service.authState() == Service::AuthState::SignedIn);
    REQUIRE(fixture.until([&] { return service.user().has_value(); }));
    fixture.http->handler = [](const HttpRequest& request) -> std::optional<HttpResponse> {
        CHECK(request.bearer == (request.url.starts_with("https://www.tone3000.com/") ? "tok" : ""));
        if (request.url.find("/api/v1/tones/favorited?page=1") != std::string::npos)
            return ok(std::string(R"({"data":[)") + kToneJson + R"(],"page":1,"total_pages":1,"total":1})");
        if (request.url.find("/api/v1/models?tone_id=117833") != std::string::npos)
        {
            CHECK(request.url.find("architecture=2") != std::string::npos);
            return ok(R"({"data":[{"id":5,"tone_id":117833,"name":"Drive 1","architecture_version":"2",
                         "model_url":"https://www.tone3000.com/api/v1/models/5/download"}],"page":1,"total_pages":1})");
        }
        if (request.url == "https://www.tone3000.com/api/v1/models/5/download")
            return ok(R"({"version":"0.5.4","architecture":"WaveNet"})");
        if (request.url == "https://assets.tone3000.com/a.jpg")
            return ok("\xff\xd8\xff\xe0 jpeg");
        return status(404);
    };
    service.loadList(List::Favorited);
    REQUIRE(fixture.until([&] { return !service.list(List::Favorited).loading; }));
    REQUIRE(service.list(List::Favorited).tones.size() == 1);
    const Tone tone = service.list(List::Favorited).tones[0];

    REQUIRE(fixture.until([&] { return service.tone(tone.id).models.size() == 1; }));
    const Model model = service.tone(tone.id).models[0];
    service.download(tone, model);
    CHECK(service.downloading(model.id));
    std::vector<Service::Event> events;
    REQUIRE(fixture.until([&] {
        events = service.takeEvents();
        return !events.empty();
    }));
    REQUIRE(events[0].kind == Service::Event::Kind::Downloaded);
    CHECK(readFile(pathFromUtf8(events[0].path)) == R"({"version":"0.5.4","architecture":"WaveNet"})");
    CHECK(events[0].hash == hashBytes(*readFile(pathFromUtf8(events[0].path))));
    CHECK(events[0].origin.toneId == tone.id);
    CHECK(events[0].origin.creator == "amalgamaudio");
    CHECK(fs::exists(toneImageFile(model.id, tone.image()))); // the block's image, beside the model

    // images are kept in memory
    CHECK(service.image(tone.image()) == nullptr);
    REQUIRE(fixture.until([&] { return service.image(tone.image()) != nullptr; }));

    // a private tone's model can't be had again on another computer
    BlockOrigin origin = events[0].origin;
    origin.modelId = 6;
    service.redownload(origin);
    REQUIRE(fixture.until([&] {
        events = service.takeEvents();
        return !events.empty();
    }));
    CHECK(events[0].kind == Service::Event::Kind::Failed);
    CHECK(events[0].status == 404);

    service.signOut();
    CHECK(service.authState() == Service::AuthState::SignedOut);
    CHECK_FALSE(fixture.secret->has_value());
    CHECK(service.list(List::Favorited).tones.empty());
}
