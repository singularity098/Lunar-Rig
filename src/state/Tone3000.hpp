// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <nlohmann/json.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// TONE3000 (https://www.tone3000.com) integration (owner, 2026-12-07; it was dropped on 2026-10-23): sign in with a
// TONE3000 account, browse its NAM captures and IRs in TONE3000's own Select flow (in the browser) or the lists the
// API offers independent developers (Favorites, Created, Downloaded, Trending, Latest), pick a model and play it in a
// NAM or IR block. Everything here follows the API's terms and design requirements (tone3000.com/api, read on
// 2026-12-07; see docs/Architecture.md, "TONE3000"):
//  - OAuth 2.0 with PKCE (S256), state checked, the publishable key as client_id (never a secret key), a loopback
//    redirect (http://127.0.0.1:<port>/callback), tokens refreshed before they expire and kept in the system's
//    secure storage, a failed refresh (400/401) signs out.
//  - Only what the independent tier allows: the select_tone and load_tone flows, the bounded lists (favorited,
//    created, downloaded, trending, latest), and a tone's details and models (needed to play what was picked).
//    No search, no zip downloads, no favoriting.
//  - Models are downloaded only when the user picks one, per user, with their token; never bundled, mirrored or
//    redistributed (presets carry a tone's ids, not its files: loadable again through Load Tone).
//  - Creator names, tone metadata and licences are always shown, never altered; tones link to their page.
//  - Rate limits respected (100 requests a minute; we stay under 90 and honour 429's Retry-After).
// No DPF in here: the platform parts (HTTP, the loopback server, the token store, the browser) come in through the
// interfaces below (src/ui/Tone3000Platform.*), so the tests can drive it with fakes.

namespace lunarrig::t3k {

inline constexpr const char* kOrigin = "https://www.tone3000.com";
inline constexpr const char* kSiteUrl = "https://www.tone3000.com";
inline constexpr const char* kApiDocsUrl = "https://www.tone3000.com/api";

// The integration's publishable key (TONE3000 Settings > API Keys: t3k_pub_…), the OAuth client_id; it's meant to
// ship in apps. Set at build time (CMake LUNAR_RIG_TONE3000_CLIENT_ID); empty in a build without one, which then shows
// TONE3000 as unavailable.
const char* clientId();
inline bool available() { return clientId()[0] != '\0'; }

// --- encoding and PKCE ----------------------------------------------------------------------------------------------

// Base64url without padding (RFC 4648 section 5)
std::string base64Url(const uint8_t* data, size_t size);
// `bytes` random bytes from the system's secure source (std::random_device: /dev/urandom or getrandom on Linux,
// arc4random on macOS, RtlGenRandom on Windows), base64url-encoded
std::string randomToken(size_t bytes);

struct Pkce {
    std::string verifier;  // 32 random bytes, base64url: 43 characters
    std::string challenge; // base64url(SHA-256(verifier))
};
Pkce makePkce();
std::string codeChallenge(std::string_view verifier);

std::string urlEncode(std::string_view text);
std::string urlDecode(std::string_view text);
// "a=1&b=two%20words" -> {a: 1, b: two words}
std::map<std::string, std::string> parseQuery(std::string_view query);

// --- OAuth ----------------------------------------------------------------------------------------------------------

enum class Prompt { None, SelectTone, LoadTone };

struct AuthorizeRequest {
    std::string redirectUri;
    std::string challenge;
    std::string state;
    Prompt prompt = Prompt::SelectTone;
    std::string toneId;              // LoadTone: the tone to load
    std::string format;              // "nam" or "ir": the catalog shown; "" for every format
    std::string architecture = "2";  // NAM: "1" (A1), "2" (A2) or "custom"; passed explicitly, as the docs ask
    bool menubar = true;             // back/forward/refresh/close bar, so a closed flow comes back canceled
    bool preview = true;             // audition players in the Select flow
};
// The authorize URL to open in the browser
std::string authorizeUrl(const AuthorizeRequest& request);

// What TONE3000 sends to the redirect URI
struct Callback {
    std::string code;
    std::string state;
    std::string toneId;
    std::string error;
    std::string errorDescription;
    bool canceled = false;
};
// The callback in a loopback request's target ("/callback?code=…&state=…"), or nullopt for any other path (a
// browser's favicon request)
std::optional<Callback> parseCallback(std::string_view target);

struct Tokens {
    std::string access;
    std::string refresh;
    int64_t expiresAt = 0; // seconds since the epoch

    bool empty() const { return access.empty() && refresh.empty(); }
    // Refreshed this long before it runs out
    static constexpr int64_t kRefreshMargin = 60;
    bool due(int64_t now) const { return now + kRefreshMargin >= expiresAt; }

    std::string toJson() const;
    static std::optional<Tokens> fromJson(std::string_view json);
    bool operator==(const Tokens&) const = default;
};
// A token endpoint's success response; expires_in defaults to an hour if missing
std::optional<Tokens> parseTokenResponse(std::string_view json, int64_t now);

struct OAuthError {
    std::string error;       // "invalid_grant", ...
    std::string description; // error_description
};
OAuthError parseOAuthError(std::string_view json);

// --- the API's data -------------------------------------------------------------------------------------------------

struct User {
    std::string id;          // a number in the docs, a UUID in practice: kept as text
    std::string username;
    std::string displayName; // set only for verified creators
    std::string avatarUrl;
    std::string url;
    bool verified = false;
    // display_name only for verified creators, else the username (as the docs say to)
    const std::string& name() const { return displayName.empty() ? username : displayName; }
};

struct Tone {
    int64_t id = 0;
    std::string title;
    std::string description;
    std::string gear;    // amp, amp-cab, pedal, outboard, cab, space, experimental (full-rig and ir: older names)
    std::string format;  // nam, ir, aida-x, aa-snapshot, proteus
    std::string license; // t3k, cc-by, ...
    std::vector<std::string> images;
    std::vector<std::string> makes;
    User user;
    std::string url;     // its page
    int modelsCount = 0;
    int a1Models = 0, a2Models = 0, customModels = 0, irs = 0;
    int downloads = 0, favorites = 0;
    bool isPublic = true;

    std::string image() const { return images.empty() ? std::string() : images.front(); }
};

struct Model {
    int64_t id = 0;
    int64_t toneId = 0;
    std::string name;
    std::string size;         // standard, lite, feather, nano, custom
    std::string architecture; // "1", "2", "custom"; empty for IRs
    std::string modelUrl;     // download URL; needs the Bearer token
};

template <typename T>
struct Page {
    std::vector<T> items;
    int page = 1;
    int totalPages = 1;
    int total = 0;
};

std::optional<User> parseUser(std::string_view json);
std::optional<Tone> parseTone(std::string_view json);
std::optional<Model> parseModel(std::string_view json);
// A paginated list ({data, page, total_pages, ...}) or a feed ({data}) of tones / models
std::optional<Page<Tone>> parseTones(std::string_view json);
std::optional<Page<Model>> parseModels(std::string_view json);

// "Amp + Cab", "Amp", "Pedal", "Outboard", "Cabinet", "Spaces", "Experimental" (TONE3000's own names)
std::string gearLabel(std::string_view gear);
// "NAM", "IR", ...
std::string formatLabel(std::string_view format);
// "T3K", "CC BY-NC-SA", "CC0", ...
std::string licenseLabel(std::string_view license);
// Whether Lunar Rig can play a tone of this format: NAM and IR
bool playableFormat(std::string_view format);
// The architecture whose models a tone's details list first: A2 when it has any, else A1, else custom; "" for IRs
std::string defaultArchitecture(const Tone& tone);
// The architectures a NAM tone has models of, in the order shown (A2, A1, custom)
std::vector<std::string> architecturesOf(const Tone& tone);
std::string architectureLabel(std::string_view architecture); // "A2", "A1", "Custom"

// The bounded lists independent integrations may use
enum class List { Favorited, Created, Downloaded, Trending, Latest };
inline constexpr int kListCount = 5;
const char* listLabel(List list); // "Favorites", "Created", "Downloaded", "Trending", "Latest"
bool listPaged(List list);        // trending and latest are top-10 feeds
inline constexpr int kListPageSize = 25;
std::string listPath(List list, int page);

// Where a downloaded model is kept: cacheDir()/tone3000/models/<model id>/<its name, made a plain file name>.nam|.wav
std::filesystem::path modelsDir();
std::filesystem::path modelFile(const Model& model, std::string_view format);
// A model's name as a plain file name: no folders, no characters Windows refuses, not empty
std::string plainFileName(std::string_view name);
// The tone image of a loaded block, kept beside its model: <model's folder>/tone.<ext>
std::filesystem::path toneImageFile(int64_t modelId, std::string_view url);

// What a NAM or IR block loaded from TONE3000 keeps in its config, under "tone3000": where it came from (to show its
// origin, creator and licence, link to its page and get its model again on another computer)
struct BlockOrigin {
    int64_t toneId = 0;
    int64_t modelId = 0;
    std::string title;     // the tone's
    std::string modelName;
    std::string gear;
    std::string format;
    std::string creator;   // username
    std::string creatorName; // display name (verified creators), else empty
    std::string avatarUrl;
    std::string license;
    std::string imageUrl;
    std::string url;       // the tone's page

    nlohmann::json toJson() const;
    // Nullopt unless it has a tone and a model id
    static std::optional<BlockOrigin> fromJson(const nlohmann::json& json);
    static BlockOrigin of(const Tone& tone, const Model& model);
    const std::string& creatorShown() const { return creatorName.empty() ? creator : creatorName; }
};
inline constexpr const char* kConfigKey = "tone3000";
// A block config's origin, if it has one
std::optional<BlockOrigin> blockOrigin(const nlohmann::json& config);

// --- platform interfaces --------------------------------------------------------------------------------------------

struct HttpRequest {
    std::string method = "GET";
    std::string url;          // https only
    std::string contentType;  // for a body
    std::string body;
    std::string bearer;       // the access token, sent as Authorization: Bearer (never on the command line)
    size_t maxBytes = 4 << 20;
};

struct HttpResponse {
    int status = 0;
    std::string body;
    std::string location;  // a redirect's Location
    int retryAfter = -1;   // seconds, from a 429's Retry-After
};

// HTTPS for the session. Redirects are not followed (the session follows them, sending the token only to TONE3000).
class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    // Nullopt if no response came (no network, cancelled, too long)
    virtual std::optional<HttpResponse> send(const HttpRequest& request) = 0;
    // Makes a running send() (and every later one) return nullopt soon; from another thread
    virtual void cancel() = 0;
};

// The signed-in user's tokens, in the system's secure storage, shared by every instance
class TokenStore {
public:
    virtual ~TokenStore() = default;
    virtual std::optional<std::string> load() = 0;
    virtual bool save(const std::string& secret) = 0;
    virtual void clear() = 0;
};

// The loopback server the browser is redirected back to
class CallbackServer {
public:
    virtual ~CallbackServer() = default;
    // Listens on 127.0.0.1 on a free port; false if it can't
    virtual bool listen() = 0;
    virtual int port() const = 0;
    // Waits for a request to /callback and answers it; its target ("/callback?…"), or nullopt after `timeoutMs` or
    // once `cancelled()` says so (asked a few times a second)
    virtual std::optional<std::string> wait(const std::function<bool()>& cancelled, int timeoutMs) = 0;
};

struct Platform {
    std::function<std::unique_ptr<HttpTransport>()> transport;
    std::function<std::unique_ptr<CallbackServer>()> callbackServer;
    std::unique_ptr<TokenStore> tokens;
    std::function<void(const std::string& url)> openUrl;
    std::function<int64_t()> now; // seconds since the epoch
};

// --- the session: tokens and authenticated requests, from any thread -------------------------------------------------

class Session {
public:
    Session(TokenStore& store, std::function<int64_t()> now);

    bool signedIn() const;
    // Takes the stored tokens (another instance may have signed in or refreshed)
    void reload();
    void setTokens(const Tokens& tokens); // and stores them
    void signOut();                       // forgets and deletes them

    enum class Status { Ok, SignedOut, Failed, Cancelled };
    struct Result {
        Status status = Status::Failed;
        HttpResponse response;
        std::string error; // for the user, when not Ok
        bool ok() const { return status == Status::Ok; }
    };

    // The authorization code for tokens
    Result exchangeCode(HttpTransport& http, const std::string& code, const std::string& verifier,
                        const std::string& redirectUri);
    // An authenticated GET of an API path ("/api/v1/user") or a TONE3000 URL (a model_url): the token refreshed when
    // due, one retry after a refresh on 401, redirects followed (with the token only to TONE3000 itself), the rate
    // limit kept. Ok needs a 2xx.
    Result get(HttpTransport& http, const std::string& pathOrUrl, size_t maxBytes);
    // A public HTTPS GET without the token (a tone's image)
    Result fetch(HttpTransport& http, const std::string& url, size_t maxBytes);

    // Requests in the last minute are kept under this
    static constexpr int kRequestsPerMinute = 90;
    // How long the rate limit made us wait in all (tests)
    int64_t waitedSeconds() const { return fWaited; }
    // Called instead of sleeping (tests); `cancel` cuts a wait short
    std::function<void(int64_t seconds)> sleepFor;
    void cancelWaits() { fCancelled = true; }

private:
    Result send(HttpTransport& http, HttpRequest request, bool authenticated);
    bool refresh(HttpTransport& http, const Tokens& stale);
    void throttle();

    TokenStore& fStore;
    std::function<int64_t()> fNow;
    mutable std::mutex fMutex;   // fTokens
    std::mutex fRefreshMutex;    // one refresh at a time
    std::mutex fRateMutex;
    Tokens fTokens;
    std::deque<int64_t> fRecent; // request times, for the rate limit
    std::atomic<int64_t> fWaited { 0 };
    std::atomic<bool> fCancelled { false };
};

// --- background work ------------------------------------------------------------------------------------------------

// One thread running posted jobs in order
class TaskQueue {
public:
    TaskQueue();
    ~TaskQueue(); // drops jobs not started, waits for the running one
    TaskQueue(const TaskQueue&) = delete;
    TaskQueue& operator=(const TaskQueue&) = delete;
    void post(std::function<void()> job);
    void stop();

private:
    void run();
    std::thread fThread;
    std::mutex fMutex;
    std::condition_variable fWake;
    std::deque<std::function<void()>> fJobs;
    bool fStopping = false;
};

// --- the service the UI uses (UI thread only, but for the jobs it runs) ----------------------------------------------

class Service {
public:
    explicit Service(Platform platform);
    ~Service(); // cancels what's running and waits for it

    enum class AuthState { SignedOut, Waiting, SignedIn };
    AuthState authState() const { return fAuth; }
    const std::optional<User>& user() const { return fUser; }

    // Opens TONE3000 in the browser: the Select flow (signing in first if needed) for `format` ("nam", "ir"), or Load
    // Tone for `toneId`. The result comes back as an event. A flow already waiting is cancelled.
    void startFlow(Prompt prompt, const std::string& format = "nam", int64_t toneId = 0);
    void cancelFlow();
    void signOut();
    // The URL the waiting flow opened (shown to the user to open by hand if no browser came up)
    const std::string& flowUrl() const { return fFlowUrl; }

    struct ListState {
        std::vector<Tone> tones;
        int page = 0;          // pages loaded
        int totalPages = 1;
        bool loading = false;
        std::string error;
    };
    const ListState& list(List list) const { return fLists[static_cast<int>(list)]; }
    void loadList(List list, bool more = false); // the first page again, or the next one

    struct ToneState {
        std::optional<Tone> tone;
        std::string architecture;  // whose models are listed
        std::vector<Model> models;
        bool loading = false;
        bool modelsLoading = false;
        std::string error;
        int status = 0;            // the API's answer when it failed (403 private, 404 deleted)
    };
    // A tone's details and models: fetched once, then kept (`reload` fetches again)
    const ToneState& tone(int64_t id, bool reload = false);
    void setArchitecture(int64_t toneId, const std::string& architecture);
    // A tone seen in a list has its details already
    void rememberTone(const Tone& tone);

    // Downloads a model (when the user picks it), unless it was downloaded before; the result is an event
    void download(const Tone& tone, const Model& model);
    // Gets a block's model again (a preset or project from another computer): the model by its id, then its file
    void redownload(const BlockOrigin& origin);
    bool downloading(int64_t modelId) const { return fDownloading.count(modelId) != 0; }

    // A tone's image (or an avatar): its bytes once fetched (nullptr meanwhile, or if it failed). Kept in memory only
    // (at most kMaxImages), so browsing caches nothing on disk. `keepAs`, if given, also saves it there (a loaded
    // block's tone image, beside its model).
    const std::string* image(const std::string& url, const std::filesystem::path& keepAs = {});
    static constexpr size_t kMaxImages = 120;

    struct Event {
        enum class Kind { Selected, Downloaded, Failed, SignedIn, SignedOut, Message } kind;
        int64_t toneId = 0;
        int64_t modelId = 0;
        std::string path;      // Downloaded: the model's file
        std::string hash;      // Downloaded: its content hash
        BlockOrigin origin;    // Downloaded
        std::string message;   // Failed, Message: for the user
        int status = 0;        // Failed: the API's status (403, 404) when it answered
    };
    std::vector<Event> takeEvents() { return std::exchange(fEvents, {}); }

    // Runs what the background jobs finished; call often from the UI thread. True if anything changed.
    bool poll();

    Session& session() { return *fSession; }

private:
    void post(TaskQueue& queue, std::function<void(HttpTransport&)> job, HttpTransport& http);
    void toUi(std::function<void()> done);
    void fetchUser();
    void signedOut(const std::string& message);
    void fetchModels(int64_t toneId, const std::string& architecture);
    // On a job's thread: the model's file (downloaded unless it's there already) and the tone's image beside it
    Event fetchModelFile(HttpTransport& http, const Tone& tone, const Model& model);

    Platform fPlatform;
    std::unique_ptr<Session> fSession;
    std::unique_ptr<HttpTransport> fApiHttp, fImageHttp, fFlowHttp;
    // jobs: API calls and downloads; images; the browser flow (it waits minutes for the browser)
    std::unique_ptr<TaskQueue> fApi, fImages, fFlow;
    std::atomic<uint64_t> fFlowId { 0 }; // the flow waiting; a new one (or a cancel) moves it on
    std::atomic<bool> fStopping { false };

    std::mutex fDoneMutex;
    std::vector<std::function<void()>> fDone;

    AuthState fAuth = AuthState::SignedOut;
    std::optional<User> fUser;
    std::string fFlowUrl;
    ListState fLists[kListCount];
    std::map<int64_t, ToneState> fTones;
    std::map<int64_t, int> fDownloading;
    struct CachedImage {
        std::string bytes;
        bool loading = false;
        bool failed = false;
        uint64_t used = 0;
    };
    std::map<std::string, CachedImage> fImageCache;
    uint64_t fImageClock = 0;
    std::vector<Event> fEvents;
};

} // namespace lunarrig::t3k
