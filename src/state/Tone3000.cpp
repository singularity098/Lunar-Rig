// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/Tone3000.hpp"

#include "state/ChainState.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"
#include "state/Sha256.hpp"
#include "state/UserImages.hpp"

#include <algorithm>
#include <cctype>
#include <random>
#include <system_error>

namespace lunarrig::t3k {

namespace fs = std::filesystem;
using json = nlohmann::json;

const char* clientId()
{
#ifdef LUNAR_RIG_TONE3000_CLIENT_ID
    return LUNAR_RIG_TONE3000_CLIENT_ID;
#else
    return "";
#endif
}

// ---------------------------------------------------------------------------------------------------------------------
// Encoding and PKCE

std::string base64Url(const uint8_t* data, size_t size)
{
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3)
    {
        const uint32_t n = (uint32_t(data[i]) << 16) | (i + 1 < size ? uint32_t(data[i + 1]) << 8 : 0u)
                         | (i + 2 < size ? uint32_t(data[i + 2]) : 0u);
        out += kAlphabet[(n >> 18) & 63];
        out += kAlphabet[(n >> 12) & 63];
        if (i + 1 < size)
            out += kAlphabet[(n >> 6) & 63];
        if (i + 2 < size)
            out += kAlphabet[n & 63];
    }
    return out;
}

std::string randomToken(size_t bytes)
{
    std::random_device device;
    std::vector<uint8_t> data(bytes);
    for (size_t i = 0; i < bytes; i += 4)
    {
        const uint32_t word = device();
        for (size_t j = 0; j < 4 && i + j < bytes; ++j)
            data[i + j] = static_cast<uint8_t>(word >> (8 * j));
    }
    return base64Url(data.data(), data.size());
}

std::string codeChallenge(std::string_view verifier)
{
    const std::array<uint8_t, 32> digest = sha256(verifier);
    return base64Url(digest.data(), digest.size());
}

Pkce makePkce()
{
    Pkce pkce;
    pkce.verifier = randomToken(32);
    pkce.challenge = codeChallenge(pkce.verifier);
    return pkce;
}

std::string urlEncode(std::string_view text)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text)
    {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
            out += static_cast<char>(c);
        else
        {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
    return out;
}

std::string urlDecode(std::string_view text)
{
    const auto hex = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    };
    std::string out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '+')
            out += ' ';
        else if (text[i] == '%' && i + 2 < text.size() && hex(text[i + 1]) >= 0 && hex(text[i + 2]) >= 0)
        {
            out += static_cast<char>(hex(text[i + 1]) * 16 + hex(text[i + 2]));
            i += 2;
        }
        else
            out += text[i];
    }
    return out;
}

std::map<std::string, std::string> parseQuery(std::string_view query)
{
    std::map<std::string, std::string> values;
    size_t start = 0;
    while (start <= query.size())
    {
        const size_t end = std::min(query.find('&', start), query.size());
        const std::string_view pair = query.substr(start, end - start);
        if (!pair.empty())
        {
            const size_t eq = pair.find('=');
            const std::string key = urlDecode(pair.substr(0, eq));
            if (!key.empty() && !values.count(key))
                values[key] = eq == std::string_view::npos ? std::string() : urlDecode(pair.substr(eq + 1));
        }
        start = end + 1;
    }
    return values;
}

// ---------------------------------------------------------------------------------------------------------------------
// OAuth

std::string authorizeUrl(const AuthorizeRequest& request)
{
    std::string url = std::string(kOrigin) + "/api/v1/oauth/authorize";
    std::vector<std::pair<std::string, std::string>> params {
        { "client_id", clientId() },
        { "redirect_uri", request.redirectUri },
        { "response_type", "code" },
        { "code_challenge", request.challenge },
        { "code_challenge_method", "S256" },
        { "state", request.state },
    };
    if (request.prompt != Prompt::None)
    {
        params.push_back({ "prompt", request.prompt == Prompt::SelectTone ? "select_tone" : "load_tone" });
        if (request.prompt == Prompt::LoadTone)
            params.push_back({ "tone_id", request.toneId });
        if (!request.format.empty())
            params.push_back({ "format", request.format });
        // the architecture filter is for NAM; IR tones have no architecture
        if (request.format != "ir" && !request.architecture.empty())
            params.push_back({ "architecture", request.architecture });
        if (request.prompt == Prompt::SelectTone && request.preview)
            params.push_back({ "preview", "true" });
    }
    if (request.menubar)
        params.push_back({ "menubar", "true" });
    char separator = '?';
    for (const auto& [key, value] : params)
    {
        url += separator;
        url += key + "=" + urlEncode(value);
        separator = '&';
    }
    return url;
}

std::optional<Callback> parseCallback(std::string_view target)
{
    const size_t question = target.find('?');
    const std::string_view path = target.substr(0, question);
    if (path != "/callback")
        return std::nullopt;
    const std::map<std::string, std::string> query =
        parseQuery(question == std::string_view::npos ? std::string_view() : target.substr(question + 1));
    const auto value = [&query](const char* key) {
        const auto it = query.find(key);
        return it == query.end() ? std::string() : it->second;
    };
    Callback callback;
    callback.code = value("code");
    callback.state = value("state");
    callback.toneId = value("tone_id");
    callback.error = value("error");
    callback.errorDescription = value("error_description");
    callback.canceled = value("canceled") == "true";
    return callback;
}

std::string Tokens::toJson() const
{
    return json { { "access_token", access }, { "refresh_token", refresh }, { "expires_at", expiresAt } }.dump();
}

std::optional<Tokens> Tokens::fromJson(std::string_view text)
{
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object())
        return std::nullopt;
    try
    {
        Tokens tokens;
        tokens.access = j.value("access_token", std::string());
        tokens.refresh = j.value("refresh_token", std::string());
        tokens.expiresAt = jsonInt<int64_t>(j, "expires_at", int64_t(0));
        if (tokens.empty())
            return std::nullopt;
        return tokens;
    }
    catch (const json::exception&)
    {
        return std::nullopt;
    }
}

std::optional<Tokens> parseTokenResponse(std::string_view text, int64_t now)
{
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object())
        return std::nullopt;
    try
    {
        Tokens tokens;
        tokens.access = j.value("access_token", std::string());
        tokens.refresh = j.value("refresh_token", std::string());
        // an hour if it doesn't say (as TONE3000's own example client does)
        const int64_t expiresIn = std::clamp<int64_t>(jsonInt<int64_t>(j, "expires_in", int64_t(3600)), 0,
                                                      int64_t(10) * 365 * 24 * 3600);
        tokens.expiresAt = now + expiresIn;
        if (tokens.access.empty())
            return std::nullopt;
        return tokens;
    }
    catch (const json::exception&)
    {
        return std::nullopt;
    }
}

OAuthError parseOAuthError(std::string_view text)
{
    const json j = json::parse(text, nullptr, false);
    OAuthError error;
    if (j.is_object())
    {
        if (const auto it = j.find("error"); it != j.end() && it->is_string())
            error.error = it->get<std::string>();
        if (const auto it = j.find("error_description"); it != j.end() && it->is_string())
            error.description = it->get<std::string>();
    }
    return error;
}

// ---------------------------------------------------------------------------------------------------------------------
// The API's data. Read leniently: a field of an unexpected type is left empty rather than failing the whole tone.

namespace {

std::string text(const json& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end())
        return {};
    if (it->is_string())
        return it->get<std::string>();
    if (it->is_number_integer())
        return std::to_string(it->get<int64_t>());
    return {};
}

int64_t integer(const json& object, const char* key)
{
    const auto it = object.find(key);
    if (it == object.end())
        return 0;
    try
    {
        if (it->is_number())
            return jsonInt<int64_t>(*it);
        if (it->is_string())
            return std::stoll(it->get<std::string>());
    }
    catch (...)
    {
    }
    return 0;
}

bool flag(const json& object, const char* key, bool fallback)
{
    const auto it = object.find(key);
    return it != object.end() && it->is_boolean() ? it->get<bool>() : fallback;
}

// http(s) URLs only: anything else (javascript:, file:) is dropped
std::string url(const json& object, const char* key)
{
    std::string value = text(object, key);
    return value.starts_with("https://") || value.starts_with("http://") ? value : std::string();
}

User userFrom(const json& j)
{
    User user;
    if (!j.is_object())
        return user;
    user.id = text(j, "id");
    user.username = text(j, "username");
    user.displayName = text(j, "display_name");
    user.avatarUrl = url(j, "avatar_url");
    user.url = url(j, "url");
    user.verified = flag(j, "is_verified", false);
    return user;
}

std::optional<Tone> toneFrom(const json& j)
{
    if (!j.is_object())
        return std::nullopt;
    Tone tone;
    tone.id = integer(j, "id");
    if (tone.id <= 0)
        return std::nullopt;
    tone.title = text(j, "title");
    tone.description = text(j, "description");
    tone.gear = text(j, "gear");
    tone.format = text(j, "format");
    if (tone.format.empty())
        tone.format = text(j, "platform"); // the older name
    tone.license = text(j, "license");
    if (const auto it = j.find("images"); it != j.end() && it->is_array())
        for (const json& image : *it)
            if (image.is_string() && (image.get<std::string>().starts_with("https://")))
                tone.images.push_back(image.get<std::string>());
    if (const auto it = j.find("makes"); it != j.end() && it->is_array())
        for (const json& make : *it)
            if (make.is_object() && !text(make, "name").empty())
                tone.makes.push_back(text(make, "name"));
    if (const auto it = j.find("user"); it != j.end())
        tone.user = userFrom(*it);
    tone.url = url(j, "url");
    tone.modelsCount = static_cast<int>(integer(j, "models_count"));
    tone.a1Models = static_cast<int>(integer(j, "a1_models_count"));
    tone.a2Models = static_cast<int>(integer(j, "a2_models_count"));
    tone.customModels = static_cast<int>(integer(j, "custom_models_count"));
    tone.irs = static_cast<int>(integer(j, "irs_count"));
    tone.downloads = static_cast<int>(integer(j, "downloads_count"));
    tone.favorites = static_cast<int>(integer(j, "favorites_count"));
    tone.isPublic = flag(j, "is_public", true);
    return tone;
}

std::optional<Model> modelFrom(const json& j)
{
    if (!j.is_object())
        return std::nullopt;
    Model model;
    model.id = integer(j, "id");
    if (model.id <= 0)
        return std::nullopt;
    model.toneId = integer(j, "tone_id");
    model.name = text(j, "name");
    model.size = text(j, "size");
    model.architecture = text(j, "architecture_version");
    model.modelUrl = text(j, "model_url");
    if (!model.modelUrl.starts_with("https://"))
        model.modelUrl.clear();
    return model;
}

template <typename T, typename From>
std::optional<Page<T>> pageFrom(std::string_view text, From from)
{
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object())
        return std::nullopt;
    const auto data = j.find("data");
    if (data == j.end() || !data->is_array())
        return std::nullopt;
    Page<T> page;
    for (const json& item : *data)
        if (std::optional<T> value = from(item))
            page.items.push_back(std::move(*value));
    page.page = std::max<int>(1, static_cast<int>(integer(j, "page")));
    page.totalPages = std::max<int>(page.page, static_cast<int>(integer(j, "total_pages")));
    page.total = static_cast<int>(integer(j, "total"));
    return page;
}

} // namespace

std::optional<User> parseUser(std::string_view text)
{
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object())
        return std::nullopt;
    User user = userFrom(j);
    if (user.username.empty())
        return std::nullopt;
    return user;
}

std::optional<Tone> parseTone(std::string_view text) { return toneFrom(json::parse(text, nullptr, false)); }
std::optional<Model> parseModel(std::string_view text) { return modelFrom(json::parse(text, nullptr, false)); }
std::optional<Page<Tone>> parseTones(std::string_view text) { return pageFrom<Tone>(text, toneFrom); }
std::optional<Page<Model>> parseModels(std::string_view text) { return pageFrom<Model>(text, modelFrom); }

std::string gearLabel(std::string_view gear)
{
    if (gear == "amp-cab" || gear == "full-rig")
        return "Amp + Cab";
    if (gear == "amp")
        return "Amp";
    if (gear == "pedal")
        return "Pedal";
    if (gear == "outboard")
        return "Outboard";
    if (gear == "cab" || gear == "ir")
        return "Cabinet";
    if (gear == "space")
        return "Spaces";
    if (gear == "experimental")
        return "Experimental";
    return std::string(gear);
}

std::string formatLabel(std::string_view format)
{
    if (format == "nam")
        return "NAM";
    if (format == "ir")
        return "IR";
    if (format == "aida-x")
        return "AIDA-X";
    if (format == "aa-snapshot")
        return "AA Snapshot";
    if (format == "proteus")
        return "Proteus";
    return std::string(format);
}

std::string licenseLabel(std::string_view license)
{
    if (license == "t3k")
        return "T3K";
    if (license == "cco" || license == "cc0")
        return "CC0";
    if (license.starts_with("cc-"))
    {
        std::string label = "CC";
        size_t start = 3;
        char separator = ' ';
        while (start <= license.size())
        {
            const size_t end = std::min(license.find('-', start), license.size());
            std::string part(license.substr(start, end - start));
            for (char& c : part)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            label += separator + part;
            separator = '-';
            start = end + 1;
        }
        return label;
    }
    std::string label(license);
    for (char& c : label)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return label;
}

bool playableFormat(std::string_view format) { return format == "nam" || format == "ir"; }

std::vector<std::string> architecturesOf(const Tone& tone)
{
    std::vector<std::string> out;
    if (tone.format != "nam")
        return out;
    if (tone.a2Models > 0)
        out.push_back("2");
    if (tone.a1Models > 0)
        out.push_back("1");
    if (tone.customModels > 0)
        out.push_back("custom");
    return out;
}

std::string defaultArchitecture(const Tone& tone)
{
    if (tone.format != "nam")
        return {};
    const std::vector<std::string> archs = architecturesOf(tone);
    return archs.empty() ? std::string("2") : archs.front();
}

std::string architectureLabel(std::string_view architecture)
{
    if (architecture == "1")
        return "A1";
    if (architecture == "2")
        return "A2";
    if (architecture == "custom")
        return "Custom";
    return std::string(architecture);
}

const char* listLabel(List list)
{
    switch (list)
    {
    case List::Favorited:  return "Favorites";
    case List::Created:    return "Created";
    case List::Downloaded: return "Downloaded";
    case List::Trending:   return "Trending";
    case List::Latest:     break;
    }
    return "Latest";
}

bool listPaged(List list) { return list != List::Trending && list != List::Latest; }

std::string listPath(List list, int page)
{
    switch (list)
    {
    case List::Favorited:
    case List::Created:
    case List::Downloaded: {
        const char* name = list == List::Favorited ? "favorited" : list == List::Created ? "created" : "downloaded";
        return std::string("/api/v1/tones/") + name + "?page=" + std::to_string(std::max(1, page))
             + "&page_size=" + std::to_string(kListPageSize);
    }
    case List::Trending:
        return "/api/v1/tones/trending";
    case List::Latest:
        break;
    }
    return "/api/v1/tones/latest";
}

fs::path modelsDir() { return cacheDir() / "tone3000" / "models"; }

std::string plainFileName(std::string_view name)
{
    std::string out;
    for (const char c : name)
    {
        const auto u = static_cast<unsigned char>(c);
        if (u < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
            out += '_';
        else
            out += c;
    }
    // no leading or trailing dots and spaces (".." and Windows' trimming), at most 100 bytes
    while (!out.empty() && (out.back() == '.' || out.back() == ' '))
        out.pop_back();
    while (!out.empty() && (out.front() == '.' || out.front() == ' '))
        out.erase(out.begin());
    if (out.size() > 100)
    {
        out.resize(100);
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80)
            out.pop_back(); // not in the middle of a UTF-8 character
        if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0)
            out.pop_back();
    }
    return out.empty() ? std::string("model") : out;
}

fs::path modelFile(const Model& model, std::string_view format)
{
    return modelsDir() / std::to_string(model.id) / pathFromUtf8(plainFileName(model.name) + (format == "ir" ? ".wav" : ".nam"));
}

fs::path toneImageFile(int64_t modelId, std::string_view url)
{
    std::string ext = ".jpg";
    const size_t dot = url.find_last_of('.');
    if (dot != std::string_view::npos)
    {
        std::string candidate(url.substr(dot));
        for (char& c : candidate)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (candidate == ".png" || candidate == ".webp" || candidate == ".jpeg")
            ext = candidate;
    }
    return modelsDir() / std::to_string(modelId) / ("tone" + ext);
}

json BlockOrigin::toJson() const
{
    return json {
        { "tone", toneId },        { "model", modelId },   { "title", title },
        { "modelName", modelName }, { "gear", gear },       { "format", format },
        { "creator", creator },    { "creatorName", creatorName }, { "avatar", avatarUrl },
        { "license", license },    { "image", imageUrl },  { "url", url },
    };
}

std::optional<BlockOrigin> BlockOrigin::fromJson(const json& j)
{
    if (!j.is_object())
        return std::nullopt;
    BlockOrigin origin;
    origin.toneId = integer(j, "tone");
    origin.modelId = integer(j, "model");
    if (origin.toneId <= 0 || origin.modelId <= 0)
        return std::nullopt;
    origin.title = text(j, "title");
    origin.modelName = text(j, "modelName");
    origin.gear = text(j, "gear");
    origin.format = text(j, "format");
    origin.creator = text(j, "creator");
    origin.creatorName = text(j, "creatorName");
    origin.avatarUrl = t3k::url(j, "avatar");
    origin.license = text(j, "license");
    origin.imageUrl = t3k::url(j, "image");
    origin.url = t3k::url(j, "url");
    return origin;
}

BlockOrigin BlockOrigin::of(const Tone& tone, const Model& model)
{
    BlockOrigin origin;
    origin.toneId = tone.id;
    origin.modelId = model.id;
    origin.title = tone.title;
    origin.modelName = model.name;
    origin.gear = tone.gear;
    origin.format = tone.format;
    origin.creator = tone.user.username;
    origin.creatorName = tone.user.displayName;
    origin.avatarUrl = tone.user.avatarUrl;
    origin.license = tone.license;
    origin.imageUrl = tone.image();
    origin.url = tone.url;
    return origin;
}

std::optional<BlockOrigin> blockOrigin(const json& config)
{
    if (!config.is_object())
        return std::nullopt;
    const auto it = config.find(kConfigKey);
    return it == config.end() ? std::nullopt : BlockOrigin::fromJson(*it);
}

// ---------------------------------------------------------------------------------------------------------------------
// Session

namespace {

bool isTone3000Url(const std::string& url)
{
    const std::string origin = std::string(kOrigin) + "/";
    return url.compare(0, origin.size(), origin) == 0;
}

// "https://host/path" + "/other" or a full URL
std::string resolveLocation(const std::string& base, const std::string& location)
{
    if (location.starts_with("https://") || location.starts_with("http://"))
        return location;
    if (location.starts_with("/"))
    {
        const size_t host = base.find("://");
        const size_t path = host == std::string::npos ? std::string::npos : base.find('/', host + 3);
        return base.substr(0, path) + location;
    }
    return {};
}

std::string describeStatus(int status)
{
    switch (status)
    {
    case 403: return "TONE3000 says this is private (or not available to you)";
    case 404: return "TONE3000 doesn't have it (anymore)";
    case 429: return "TONE3000 asked us to slow down; try again in a minute";
    default: break;
    }
    if (status >= 500)
        return "TONE3000 had a problem (" + std::to_string(status) + "); try again later";
    return "TONE3000 answered " + std::to_string(status);
}

} // namespace

Session::Session(TokenStore& store, std::function<int64_t()> now)
    : fStore(store), fNow(std::move(now))
{
    reload();
}

bool Session::signedIn() const
{
    std::lock_guard lock(fMutex);
    return !fTokens.empty();
}

void Session::reload()
{
    std::optional<Tokens> stored;
    if (const std::optional<std::string> secret = fStore.load())
        stored = Tokens::fromJson(*secret);
    std::lock_guard lock(fMutex);
    fTokens = stored.value_or(Tokens {});
}

void Session::setTokens(const Tokens& tokens)
{
    {
        std::lock_guard lock(fMutex);
        fTokens = tokens;
    }
    fStore.save(tokens.toJson());
}

void Session::signOut()
{
    {
        std::lock_guard lock(fMutex);
        fTokens = {};
    }
    fStore.clear();
}

void Session::throttle()
{
    std::unique_lock lock(fRateMutex);
    for (;;)
    {
        const int64_t now = fNow();
        while (!fRecent.empty() && fRecent.front() <= now - 60)
            fRecent.pop_front();
        if (static_cast<int>(fRecent.size()) < kRequestsPerMinute || fCancelled)
        {
            fRecent.push_back(now);
            return;
        }
        const int64_t wait = std::max<int64_t>(1, fRecent.front() + 60 - now);
        fWaited += wait;
        lock.unlock();
        if (sleepFor)
            sleepFor(wait);
        else
            for (int64_t i = 0; i < wait * 10 && !fCancelled; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
        lock.lock();
    }
}

bool Session::refresh(HttpTransport& http, const Tokens& stale)
{
    std::lock_guard refreshing(fRefreshMutex);
    // another thread (or instance) may have refreshed meanwhile
    {
        std::optional<Tokens> stored;
        if (const std::optional<std::string> secret = fStore.load())
            stored = Tokens::fromJson(*secret);
        std::lock_guard lock(fMutex);
        if (stored && stored->access != stale.access && !stored->due(fNow()))
        {
            fTokens = *stored;
            return true;
        }
        if (fTokens.access != stale.access && !fTokens.due(fNow()))
            return true;
        if (stored && !stored->refresh.empty())
            fTokens = *stored;
    }
    Tokens current;
    {
        std::lock_guard lock(fMutex);
        current = fTokens;
    }
    if (current.refresh.empty())
    {
        signOut();
        return false;
    }
    HttpRequest request;
    request.method = "POST";
    request.url = std::string(kOrigin) + "/api/v1/oauth/token";
    request.contentType = "application/x-www-form-urlencoded";
    request.body = "grant_type=refresh_token&refresh_token=" + urlEncode(current.refresh)
                 + "&client_id=" + urlEncode(clientId());
    throttle();
    const std::optional<HttpResponse> response = http.send(request);
    if (!response)
        return false; // no network: keep the tokens
    if (response->status == 200)
    {
        if (const std::optional<Tokens> fresh = parseTokenResponse(response->body, fNow()))
        {
            Tokens tokens = *fresh;
            if (tokens.refresh.empty())
                tokens.refresh = current.refresh;
            setTokens(tokens);
            return true;
        }
        return false;
    }
    if (response->status == 400 || response->status == 401)
    {
        // the session is over, unless another instance rotated the refresh token under us
        std::optional<Tokens> stored;
        if (const std::optional<std::string> secret = fStore.load())
            stored = Tokens::fromJson(*secret);
        if (stored && !stored->refresh.empty() && stored->refresh != current.refresh)
        {
            std::lock_guard lock(fMutex);
            fTokens = *stored;
            return !stored->due(fNow());
        }
        signOut();
    }
    return false; // a 5xx: keep the tokens, try again later
}

Session::Result Session::send(HttpTransport& http, HttpRequest request, bool authenticated)
{
    Result result;
    bool retried401 = false, retried429 = false;
    for (int redirects = 0; redirects <= 5;)
    {
        const bool withToken = authenticated && isTone3000Url(request.url);
        if (withToken)
        {
            Tokens tokens;
            {
                std::lock_guard lock(fMutex);
                tokens = fTokens;
            }
            if (tokens.empty())
            {
                result.status = Status::SignedOut;
                result.error = "Not signed in to TONE3000";
                return result;
            }
            if (tokens.due(fNow()))
            {
                refresh(http, tokens);
                if (!signedIn())
                {
                    result.status = Status::SignedOut;
                    result.error = "Your TONE3000 sign-in has run out: sign in again";
                    return result;
                }
            }
            std::lock_guard lock(fMutex);
            request.bearer = fTokens.access;
        }
        else
            request.bearer.clear();
        if (isTone3000Url(request.url))
            throttle();
        if (fCancelled)
        {
            result.status = Status::Cancelled;
            return result;
        }
        const std::optional<HttpResponse> response = http.send(request);
        if (!response)
        {
            result.status = fCancelled ? Status::Cancelled : Status::Failed;
            result.error = "Couldn't reach TONE3000 (no connection?)";
            return result;
        }
        result.response = *response;
        const int status = response->status;
        if (status == 401 && withToken && !retried401)
        {
            retried401 = true;
            Tokens used;
            {
                std::lock_guard lock(fMutex);
                used = fTokens;
            }
            if (!refresh(http, used))
            {
                if (!signedIn())
                {
                    result.status = Status::SignedOut;
                    result.error = "Your TONE3000 sign-in has run out: sign in again";
                    return result;
                }
                break;
            }
            continue;
        }
        if (status == 401 && withToken)
        {
            signOut();
            result.status = Status::SignedOut;
            result.error = "Your TONE3000 sign-in has run out: sign in again";
            return result;
        }
        if (status == 429 && !retried429 && response->retryAfter >= 0 && response->retryAfter <= 60)
        {
            retried429 = true;
            fWaited += response->retryAfter;
            if (sleepFor)
                sleepFor(response->retryAfter);
            else
                for (int i = 0; i < response->retryAfter * 10 && !fCancelled; ++i)
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }
        if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
            && !response->location.empty())
        {
            const std::string next = resolveLocation(request.url, response->location);
            if (!next.starts_with("https://"))
                break;
            request.url = next;
            if (status == 303)
            {
                request.method = "GET";
                request.body.clear();
                request.contentType.clear();
            }
            ++redirects;
            continue;
        }
        break;
    }
    const int status = result.response.status;
    if (status >= 200 && status < 300)
        result.status = Status::Ok;
    else
    {
        result.status = Status::Failed;
        result.error = describeStatus(status);
    }
    return result;
}

Session::Result Session::exchangeCode(HttpTransport& http, const std::string& code, const std::string& verifier,
                                      const std::string& redirectUri)
{
    HttpRequest request;
    request.method = "POST";
    request.url = std::string(kOrigin) + "/api/v1/oauth/token";
    request.contentType = "application/x-www-form-urlencoded";
    request.body = "grant_type=authorization_code&code=" + urlEncode(code) + "&code_verifier=" + urlEncode(verifier)
                 + "&redirect_uri=" + urlEncode(redirectUri) + "&client_id=" + urlEncode(clientId());
    Result result = send(http, request, false);
    if (!result.ok())
    {
        const OAuthError error = parseOAuthError(result.response.body);
        if (!error.error.empty())
            result.error = "TONE3000 didn't sign you in: "
                         + (error.description.empty() ? error.error : error.description);
        return result;
    }
    const std::optional<Tokens> tokens = parseTokenResponse(result.response.body, fNow());
    if (!tokens)
    {
        result.status = Status::Failed;
        result.error = "TONE3000's answer to the sign-in made no sense to us";
        return result;
    }
    setTokens(*tokens);
    return result;
}

Session::Result Session::get(HttpTransport& http, const std::string& pathOrUrl, size_t maxBytes)
{
    HttpRequest request;
    request.url = pathOrUrl.starts_with("/") ? std::string(kOrigin) + pathOrUrl : pathOrUrl;
    request.maxBytes = maxBytes;
    if (!request.url.starts_with("https://"))
        return { Status::Failed, {}, "not an HTTPS address" };
    return send(http, request, true);
}

Session::Result Session::fetch(HttpTransport& http, const std::string& url, size_t maxBytes)
{
    HttpRequest request;
    request.url = url;
    request.maxBytes = maxBytes;
    if (!request.url.starts_with("https://"))
        return { Status::Failed, {}, "not an HTTPS address" };
    return send(http, request, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// TaskQueue

TaskQueue::TaskQueue()
{
    // started once the members it uses (declared after it) exist
    fThread = std::thread([this] { run(); });
}

TaskQueue::~TaskQueue() { stop(); }

void TaskQueue::post(std::function<void()> job)
{
    {
        std::lock_guard lock(fMutex);
        if (fStopping)
            return;
        fJobs.push_back(std::move(job));
    }
    fWake.notify_one();
}

void TaskQueue::stop()
{
    {
        std::lock_guard lock(fMutex);
        fStopping = true;
        fJobs.clear();
    }
    fWake.notify_one();
    if (fThread.joinable())
        fThread.join();
}

void TaskQueue::run()
{
    for (;;)
    {
        std::function<void()> job;
        {
            std::unique_lock lock(fMutex);
            fWake.wait(lock, [this] { return fStopping || !fJobs.empty(); });
            if (fStopping)
                return;
            job = std::move(fJobs.front());
            fJobs.pop_front();
        }
        job();
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Service

Service::Service(Platform platform)
    : fPlatform(std::move(platform))
{
    if (!fPlatform.now)
        fPlatform.now = [] {
            return static_cast<int64_t>(
                std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
                    .count());
        };
    fSession = std::make_unique<Session>(*fPlatform.tokens, fPlatform.now);
    fApiHttp = fPlatform.transport();
    fImageHttp = fPlatform.transport();
    fFlowHttp = fPlatform.transport();
    fApi = std::make_unique<TaskQueue>();
    fImages = std::make_unique<TaskQueue>();
    fFlow = std::make_unique<TaskQueue>();
    if (fSession->signedIn())
    {
        fAuth = AuthState::SignedIn;
        fetchUser();
    }
}

Service::~Service()
{
    fStopping = true;
    ++fFlowId;
    fSession->cancelWaits();
    fApiHttp->cancel();
    fImageHttp->cancel();
    fFlowHttp->cancel();
    fApi.reset();
    fImages.reset();
    fFlow.reset();
}

void Service::post(TaskQueue& queue, std::function<void(HttpTransport&)> job, HttpTransport& http)
{
    queue.post([job = std::move(job), &http] { job(http); });
}

void Service::toUi(std::function<void()> done)
{
    std::lock_guard lock(fDoneMutex);
    fDone.push_back(std::move(done));
}

bool Service::poll()
{
    std::vector<std::function<void()>> done;
    {
        std::lock_guard lock(fDoneMutex);
        done.swap(fDone);
    }
    for (auto& callback : done)
        callback();
    return !done.empty();
}

void Service::signedOut(const std::string& message)
{
    const bool was = fAuth == AuthState::SignedIn;
    if (fAuth != AuthState::Waiting)
        fAuth = AuthState::SignedOut;
    fUser.reset();
    for (ListState& list : fLists)
        list = {};
    if (was)
        fEvents.push_back({ Event::Kind::SignedOut, 0, 0, {}, {}, {}, message, 0 });
}

void Service::fetchUser()
{
    post(*fApi, [this](HttpTransport& http) {
        const Session::Result result = fSession->get(http, "/api/v1/user", 1 << 20);
        std::optional<User> user = result.ok() ? parseUser(result.response.body) : std::nullopt;
        toUi([this, result, user] {
            if (result.status == Session::Status::SignedOut)
                signedOut(result.error);
            else if (user)
                fUser = user;
        });
    }, *fApiHttp);
}

void Service::startFlow(Prompt prompt, const std::string& format, int64_t toneId)
{
    if (!available())
    {
        fEvents.push_back({ Event::Kind::Message, 0, 0, {}, {}, {}, "This build of Lunar Rig has no TONE3000 key", 0 });
        return;
    }
    const uint64_t flow = ++fFlowId;
    fAuth = AuthState::Waiting;
    fFlowUrl.clear();
    fFlow->post([this, flow, prompt, format, toneId] {
        const auto cancelled = [this, flow] { return fFlowId != flow || fStopping; };
        const auto fail = [this, flow](const std::string& message) {
            toUi([this, flow, message] {
                if (fFlowId != flow)
                    return;
                fAuth = fSession->signedIn() ? AuthState::SignedIn : AuthState::SignedOut;
                fFlowUrl.clear();
                if (!message.empty())
                    fEvents.push_back({ Event::Kind::Message, 0, 0, {}, {}, {}, message, 0 });
            });
        };
        std::unique_ptr<CallbackServer> server = fPlatform.callbackServer();
        if (!server || !server->listen())
        {
            fail("Couldn't start the TONE3000 sign-in (no local port to come back to)");
            return;
        }
        const std::string redirectUri = "http://127.0.0.1:" + std::to_string(server->port()) + "/callback";
        const Pkce pkce = makePkce();
        AuthorizeRequest request;
        request.redirectUri = redirectUri;
        request.challenge = pkce.challenge;
        request.state = randomToken(16);
        request.prompt = prompt;
        request.format = format;
        if (prompt == Prompt::LoadTone)
            request.toneId = std::to_string(toneId);
        const std::string url = authorizeUrl(request);
        toUi([this, flow, url] {
            if (fFlowId != flow)
                return;
            fFlowUrl = url;
            if (fPlatform.openUrl)
                fPlatform.openUrl(url);
        });

        // ten minutes to sign in and pick
        const std::optional<std::string> target = server->wait(cancelled, 10 * 60 * 1000);
        if (!target)
        {
            fail(cancelled() ? std::string() : "The TONE3000 window timed out");
            return;
        }
        const std::optional<Callback> callback = parseCallback(*target);
        if (!callback || callback->state != request.state)
        {
            // a response we didn't ask for (CSRF protection)
            fail("TONE3000's answer didn't match the request, so it was ignored");
            return;
        }
        if (!callback->error.empty())
        {
            fail(callback->error == "access_denied" ? "TONE3000 sign-in was declined"
                                                    : "TONE3000 sign-in failed: "
                                                          + (callback->errorDescription.empty()
                                                                 ? callback->error
                                                                 : callback->errorDescription));
            return;
        }
        if (callback->code.empty())
        {
            fail({}); // closed before signing in
            return;
        }
        const Session::Result result = fSession->exchangeCode(*fFlowHttp, callback->code, pkce.verifier, redirectUri);
        if (!result.ok())
        {
            fail(result.error);
            return;
        }
        int64_t selected = 0;
        if (!callback->canceled && !callback->toneId.empty())
        {
            try
            {
                selected = std::stoll(callback->toneId);
            }
            catch (...)
            {
                selected = 0;
            }
        }
        toUi([this, flow, selected] {
            if (fFlowId != flow)
                return;
            const bool wasSignedIn = fUser.has_value();
            fAuth = AuthState::SignedIn;
            fFlowUrl.clear();
            fetchUser();
            if (!wasSignedIn)
            {
                for (int i = 0; i < kListCount; ++i)
                    fLists[i] = {};
                fEvents.push_back({ Event::Kind::SignedIn, 0, 0, {}, {}, {}, {}, 0 });
            }
            if (selected > 0)
            {
                fTones.erase(selected); // fresh details
                fEvents.push_back({ Event::Kind::Selected, selected, 0, {}, {}, {}, {}, 0 });
            }
        });
    });
}

void Service::cancelFlow()
{
    ++fFlowId;
    fAuth = fSession->signedIn() ? AuthState::SignedIn : AuthState::SignedOut;
    fFlowUrl.clear();
}

void Service::signOut()
{
    ++fFlowId;
    fSession->signOut();
    fAuth = AuthState::SignedOut;
    fUser.reset();
    fFlowUrl.clear();
    for (ListState& list : fLists)
        list = {};
    fTones.clear();
    fImageCache.clear();
    fEvents.push_back({ Event::Kind::SignedOut, 0, 0, {}, {}, {}, {}, 0 });
}

void Service::loadList(List which, bool more)
{
    ListState& state = fLists[static_cast<int>(which)];
    if (state.loading || fAuth != AuthState::SignedIn)
        return;
    if (more && (!listPaged(which) || state.page >= state.totalPages))
        return;
    const int page = more ? state.page + 1 : 1;
    state.loading = true;
    state.error.clear();
    post(*fApi, [this, which, page, more](HttpTransport& http) {
        const Session::Result result = fSession->get(http, listPath(which, page), 8 << 20);
        std::optional<Page<Tone>> tones = result.ok() ? parseTones(result.response.body) : std::nullopt;
        toUi([this, which, page, more, result, tones] {
            ListState& state = fLists[static_cast<int>(which)];
            state.loading = false;
            if (result.status == Session::Status::SignedOut)
            {
                signedOut(result.error);
                return;
            }
            if (!tones)
            {
                state.error = result.ok() ? "TONE3000's list made no sense to us" : result.error;
                return;
            }
            if (!more)
                state.tones.clear();
            for (const Tone& tone : tones->items)
            {
                rememberTone(tone);
                state.tones.push_back(tone);
            }
            state.page = page;
            state.totalPages = listPaged(which) ? tones->totalPages : 1;
        });
    }, *fApiHttp);
}

void Service::rememberTone(const Tone& tone)
{
    ToneState& state = fTones[tone.id];
    if (!state.loading)
        state.tone = tone;
}

const Service::ToneState& Service::tone(int64_t id, bool reload)
{
    ToneState& state = fTones[id];
    if (fAuth != AuthState::SignedIn || id <= 0)
        return state;
    if ((!state.tone || reload) && !state.loading && (state.error.empty() || reload))
    {
        state.loading = true;
        state.error.clear();
        post(*fApi, [this, id](HttpTransport& http) {
            const Session::Result result = fSession->get(http, "/api/v1/tones/" + std::to_string(id) + "?architecture=2",
                                                         2 << 20);
            std::optional<Tone> tone = result.ok() ? parseTone(result.response.body) : std::nullopt;
            toUi([this, id, result, tone] {
                ToneState& state = fTones[id];
                state.loading = false;
                if (result.status == Session::Status::SignedOut)
                {
                    signedOut(result.error);
                    return;
                }
                if (!tone)
                {
                    state.error = result.ok() ? "TONE3000's tone made no sense to us" : result.error;
                    state.status = result.response.status;
                    return;
                }
                state.tone = tone;
                state.status = 0;
                state.models.clear();
                state.architecture.clear();
            });
        }, *fApiHttp);
    }
    if (state.tone && !state.loading && !state.modelsLoading && state.models.empty() && state.error.empty()
        && playableFormat(state.tone->format) && state.architecture.empty())
    {
        state.architecture = defaultArchitecture(*state.tone);
        fetchModels(id, state.architecture);
    }
    return state;
}

void Service::setArchitecture(int64_t toneId, const std::string& architecture)
{
    ToneState& state = fTones[toneId];
    if (state.architecture == architecture || state.modelsLoading)
        return;
    state.architecture = architecture;
    state.models.clear();
    fetchModels(toneId, architecture);
}

void Service::fetchModels(int64_t toneId, const std::string& architecture)
{
    ToneState& state = fTones[toneId];
    state.modelsLoading = true;
    post(*fApi, [this, toneId, architecture](HttpTransport& http) {
        std::vector<Model> models;
        Session::Result result;
        for (int page = 1; page <= 5; ++page)
        {
            std::string path = "/api/v1/models?tone_id=" + std::to_string(toneId) + "&page=" + std::to_string(page)
                             + "&page_size=100";
            if (!architecture.empty())
                path += "&architecture=" + urlEncode(architecture);
            result = fSession->get(http, path, 8 << 20);
            const std::optional<Page<Model>> list = result.ok() ? parseModels(result.response.body) : std::nullopt;
            if (!list)
                break;
            models.insert(models.end(), list->items.begin(), list->items.end());
            if (page >= list->totalPages)
                break;
        }
        toUi([this, toneId, architecture, result, models] {
            ToneState& state = fTones[toneId];
            state.modelsLoading = false;
            if (state.architecture != architecture)
                return; // another architecture was picked meanwhile
            if (result.status == Session::Status::SignedOut)
            {
                signedOut(result.error);
                return;
            }
            if (!result.ok())
            {
                state.error = result.error;
                state.status = result.response.status;
                return;
            }
            state.models = models;
        });
    }, *fApiHttp);
}

Service::Event Service::fetchModelFile(HttpTransport& http, const Tone& tone, const Model& model)
{
    Event event { Event::Kind::Failed, tone.id, model.id, {}, {}, BlockOrigin::of(tone, model), {}, 0 };
    const fs::path file = modelFile(model, tone.format);
    std::error_code ec;
    std::optional<std::string> bytes;
    if (fs::is_regular_file(file, ec) && fs::file_size(file, ec) > 0)
        bytes = readFile(file);
    if (!bytes)
    {
        if (model.modelUrl.empty())
        {
            event.message = "TONE3000 gave no file for " + model.name;
            return event;
        }
        const Session::Result result = fSession->get(http, model.modelUrl, size_t(64) << 20);
        if (!result.ok())
        {
            event.message = result.error;
            event.status = result.response.status;
            if (result.status == Session::Status::SignedOut)
                event.status = 401;
            return event;
        }
        const std::string& body = result.response.body;
        const bool looksRight = tone.format == "ir" ? body.compare(0, 4, "RIFF") == 0
                                                    : !body.empty() && body.find('{') < 16;
        if (!looksRight)
        {
            event.message = "What TONE3000 sent for " + model.name + " isn't a " + formatLabel(tone.format) + " file";
            return event;
        }
        if (!writeFileAtomic(file, body))
        {
            event.message = "Couldn't save " + model.name + " in " + pathToUtf8(file.parent_path());
            return event;
        }
        bytes = body;
    }
    // the tone's image beside it, for the block
    if (const std::string image = tone.image(); !image.empty())
    {
        const fs::path imageFile = toneImageFile(model.id, image);
        if (!fs::exists(imageFile, ec))
        {
            const Session::Result result = fSession->fetch(http, image, 16 << 20);
            if (result.ok() && isUsableImage(result.response.body))
                writeFileAtomic(imageFile, result.response.body);
        }
    }
    event.kind = Event::Kind::Downloaded;
    event.path = pathToUtf8(file);
    event.hash = hashBytes(*bytes);
    return event;
}

void Service::download(const Tone& tone, const Model& model)
{
    if (fDownloading.count(model.id))
        return;
    if (!playableFormat(tone.format))
    {
        fEvents.push_back({ Event::Kind::Message, tone.id, model.id, {}, {}, {},
                            "Lunar Rig plays NAM and IR tones only; this one is " + formatLabel(tone.format), 0 });
        return;
    }
    fDownloading[model.id] = 1;
    post(*fApi, [this, tone, model](HttpTransport& http) {
        Event event = fetchModelFile(http, tone, model);
        toUi([this, event] {
            fDownloading.erase(event.modelId);
            if (event.status == 401 && !fSession->signedIn())
                signedOut(event.message);
            fEvents.push_back(event);
        });
    }, *fApiHttp);
}

void Service::redownload(const BlockOrigin& origin)
{
    if (fDownloading.count(origin.modelId))
        return;
    fDownloading[origin.modelId] = 1;
    post(*fApi, [this, origin](HttpTransport& http) {
        Tone tone;
        tone.id = origin.toneId;
        tone.title = origin.title;
        tone.gear = origin.gear;
        tone.format = origin.format;
        tone.license = origin.license;
        tone.url = origin.url;
        tone.user.username = origin.creator;
        tone.user.displayName = origin.creatorName;
        tone.user.avatarUrl = origin.avatarUrl;
        if (!origin.imageUrl.empty())
            tone.images.push_back(origin.imageUrl);
        Model model;
        model.id = origin.modelId;
        model.toneId = origin.toneId;
        model.name = origin.modelName;
        Event event { Event::Kind::Failed, origin.toneId, origin.modelId, {}, {}, origin, {}, 0 };
        // there already (downloaded before on this computer)?
        std::error_code ec;
        if (fs::is_regular_file(modelFile(model, tone.format), ec))
            event = fetchModelFile(http, tone, model);
        else
        {
            const Session::Result result = fSession->get(http, "/api/v1/models/" + std::to_string(origin.modelId), 1 << 20);
            if (const std::optional<Model> fresh = result.ok() ? parseModel(result.response.body) : std::nullopt)
            {
                model.modelUrl = fresh->modelUrl;
                if (!fresh->name.empty())
                    model.name = fresh->name;
                event = fetchModelFile(http, tone, model);
            }
            else
            {
                event.message = result.ok() ? "TONE3000's model made no sense to us" : result.error;
                event.status = result.status == Session::Status::SignedOut ? 401 : result.response.status;
            }
        }
        toUi([this, event] {
            fDownloading.erase(event.modelId);
            if (event.status == 401 && !fSession->signedIn())
                signedOut(event.message);
            fEvents.push_back(event);
        });
    }, *fApiHttp);
}

const std::string* Service::image(const std::string& url, const fs::path& keepAs)
{
    if (!url.starts_with("https://"))
        return nullptr;
    auto it = fImageCache.find(url);
    if (it != fImageCache.end())
    {
        it->second.used = ++fImageClock;
        if (it->second.bytes.empty())
            return nullptr;
        std::error_code ec;
        if (!keepAs.empty() && !fs::exists(keepAs, ec))
            writeFileAtomic(keepAs, it->second.bytes);
        return &it->second.bytes;
    }
    CachedImage& cached = fImageCache[url];
    cached.loading = true;
    cached.used = ++fImageClock;
    post(*fImages, [this, url, keepAs](HttpTransport& http) {
        const Session::Result result = fSession->fetch(http, url, 16 << 20);
        const bool ok = result.ok() && isUsableImage(result.response.body);
        std::string bytes = ok ? result.response.body : std::string();
        if (ok && !keepAs.empty())
        {
            std::error_code ec;
            if (!fs::exists(keepAs, ec))
                writeFileAtomic(keepAs, bytes);
        }
        toUi([this, url, bytes = std::move(bytes)]() mutable {
            auto found = fImageCache.find(url);
            if (found == fImageCache.end())
                return;
            found->second.loading = false;
            found->second.failed = bytes.empty();
            found->second.bytes = std::move(bytes);
            // the least recently asked for go, beyond kMaxImages
            while (fImageCache.size() > kMaxImages)
            {
                auto oldest = fImageCache.end();
                for (auto i = fImageCache.begin(); i != fImageCache.end(); ++i)
                    if (!i->second.loading && (oldest == fImageCache.end() || i->second.used < oldest->second.used))
                        oldest = i;
                if (oldest == fImageCache.end())
                    break;
                fImageCache.erase(oldest);
            }
        });
    }, *fImageHttp);
    return nullptr;
}

} // namespace lunarrig::t3k
