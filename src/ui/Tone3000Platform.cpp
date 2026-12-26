// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "Tone3000Platform.hpp"

#include "OpenUrl.hpp"
#include "state/Paths.hpp"
#include "state/UpdateCheck.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <mutex>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#endif

namespace lunarrig {

namespace fs = std::filesystem;
using namespace t3k;

namespace t3k_platform {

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
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

const char* kCallbackPage =
    "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Lunar Rig</title></head>"
    "<body style=\"background:#0b0b10;color:#e8e8f0;font-family:sans-serif;text-align:center;padding-top:15vh\">"
    "<h2 style=\"font-weight:300\">Back to Lunar Rig</h2>"
    "<p>You can close this tab and go back to Lunar Rig.</p>"
    "<p style=\"color:#888;font-size:13px\">Powered by <a style=\"color:#aab\" href=\"https://www.tone3000.com\">"
    "TONE3000</a></p></body></html>";

} // namespace

std::optional<HttpResponse> parseCurlOutput(const std::string& output)
{
    size_t pos = 0;
    for (;;)
    {
        if (output.compare(pos, 5, "HTTP/") != 0)
            return std::nullopt;
        size_t end = output.find("\r\n\r\n", pos);
        size_t sep = 4;
        if (end == std::string::npos)
        {
            end = output.find("\n\n", pos);
            sep = 2;
        }
        if (end == std::string::npos)
            return std::nullopt;
        const std::string head = output.substr(pos, end - pos);
        const size_t lineEnd = head.find('\n');
        const std::string statusLine = head.substr(0, lineEnd);
        const size_t space = statusLine.find(' ');
        if (space == std::string::npos)
            return std::nullopt;
        int status = 0;
        try
        {
            status = std::stoi(statusLine.substr(space + 1, 3));
        }
        catch (...)
        {
            return std::nullopt;
        }
        pos = end + sep;
        const bool proxy = lowered(statusLine).find("connection established") != std::string::npos;
        if ((status >= 100 && status < 200) || (proxy && output.compare(pos, 5, "HTTP/") == 0))
            continue;
        HttpResponse response;
        response.status = status;
        size_t line = lineEnd == std::string::npos ? head.size() : lineEnd + 1;
        while (line < head.size())
        {
            const size_t next = std::min(head.find('\n', line), head.size());
            const std::string header = head.substr(line, next - line);
            const size_t colon = header.find(':');
            if (colon != std::string::npos)
            {
                const std::string name = lowered(trimmed(header.substr(0, colon)));
                const std::string value = trimmed(header.substr(colon + 1));
                if (name == "location")
                    response.location = value;
                else if (name == "retry-after")
                {
                    try
                    {
                        response.retryAfter = std::stoi(value);
                    }
                    catch (...)
                    {
                    }
                }
            }
            line = next + 1;
        }
        response.body = output.substr(pos);
        return response;
    }
}

std::string curlConfigValue(const std::string& value)
{
    std::string out = "\"";
    for (const char c : value)
    {
        if (c == '\\' || c == '"')
            out += '\\';
        if (c == '\n' || c == '\r')
            continue;
        out += c;
    }
    return out + "\"";
}

namespace {

#ifdef _WIN32

std::wstring widen(const std::string& text)
{
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring wide(size > 0 ? size - 1 : 0, L'\0');
    if (size > 1)
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), size);
    return wide;
}

std::string narrow(const std::wstring& text)
{
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(size > 0 ? size - 1 : 0, '\0');
    if (size > 1)
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
    return out;
}

class WinHttpTransport final : public HttpTransport {
public:
    std::optional<HttpResponse> send(const HttpRequest& request) override
    {
        const std::wstring wideUrl = widen(request.url);
        URL_COMPONENTS parts {};
        parts.dwStructSize = sizeof(parts);
        parts.dwHostNameLength = static_cast<DWORD>(-1);
        parts.dwUrlPathLength = static_cast<DWORD>(-1);
        parts.dwExtraInfoLength = static_cast<DWORD>(-1);
        if (!WinHttpCrackUrl(wideUrl.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS)
            return std::nullopt;
        const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
        std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
        if (parts.lpszExtraInfo != nullptr)
            path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);

        const std::wstring agent = widen(std::string("LunarRig/") + kAppVersion);
        HINTERNET session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                        WINHTTP_NO_PROXY_BYPASS, 0);
        if (session == nullptr)
            session = WinHttpOpen(agent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
        if (session == nullptr)
            return std::nullopt;
        WinHttpSetTimeouts(session, 15000, 15000, 30000, 60000);
        HINTERNET connection = WinHttpConnect(session, host.c_str(), parts.nPort, 0);
        const std::wstring method = widen(request.method);
        HINTERNET handle = connection == nullptr
            ? nullptr
            : WinHttpOpenRequest(connection, method.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        {
            std::lock_guard lock(fMutex);
            if (fCancelled && handle != nullptr)
            {
                WinHttpCloseHandle(handle);
                handle = nullptr;
            }
            fRequest = handle;
        }

        std::optional<HttpResponse> result;
        if (handle != nullptr)
        {
            // the session follows redirects itself, to send the token to TONE3000 only
            DWORD feature = WINHTTP_DISABLE_REDIRECTS;
            WinHttpSetOption(handle, WINHTTP_OPTION_DISABLE_FEATURE, &feature, sizeof(feature));
            std::wstring headers = L"Accept: application/json\r\n";
            if (!request.bearer.empty())
                headers += L"Authorization: Bearer " + widen(request.bearer) + L"\r\n";
            if (!request.contentType.empty())
                headers += L"Content-Type: " + widen(request.contentType) + L"\r\n";
            void* body = request.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(request.body.data());
            const DWORD bodySize = static_cast<DWORD>(request.body.size());
            if (WinHttpSendRequest(handle, headers.c_str(), static_cast<DWORD>(-1), body, bodySize, bodySize, 0)
                && WinHttpReceiveResponse(handle, nullptr))
            {
                HttpResponse response;
                DWORD status = 0, size = sizeof(status);
                WinHttpQueryHeaders(handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
                response.status = static_cast<int>(status);
                wchar_t buffer[2048];
                size = sizeof(buffer);
                if (WinHttpQueryHeaders(handle, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, buffer, &size,
                                        WINHTTP_NO_HEADER_INDEX))
                    response.location = narrow(std::wstring(buffer, size / sizeof(wchar_t)));
                DWORD retry = 0;
                size = sizeof(retry);
                if (WinHttpQueryHeaders(handle, WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &retry, &size, WINHTTP_NO_HEADER_INDEX))
                    response.retryAfter = static_cast<int>(retry);
                std::vector<char> chunk(65536);
                bool ok = true;
                for (;;)
                {
                    DWORD read = 0;
                    if (!WinHttpReadData(handle, chunk.data(), static_cast<DWORD>(chunk.size()), &read))
                    {
                        ok = false;
                        break;
                    }
                    if (read == 0)
                        break;
                    response.body.append(chunk.data(), read);
                    if (response.body.size() > request.maxBytes)
                    {
                        ok = false;
                        break;
                    }
                }
                if (ok)
                    result = std::move(response);
            }
        }
        {
            std::lock_guard lock(fMutex);
            if (fRequest != nullptr)
                WinHttpCloseHandle(fRequest);
            fRequest = nullptr;
            if (fCancelled)
                result.reset();
        }
        if (connection != nullptr)
            WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return result;
    }

    void cancel() override
    {
        std::lock_guard lock(fMutex);
        fCancelled = true;
        if (fRequest != nullptr)
            WinHttpCloseHandle(fRequest);
        fRequest = nullptr;
    }

private:
    std::mutex fMutex;
    bool fCancelled = false;
    HINTERNET fRequest = nullptr;
};

using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
void closeSocket(Socket s) { closesocket(s); }

struct WinsockInit {
    bool ok = false;
    WinsockInit()
    {
        WSADATA data;
        ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
    ~WinsockInit()
    {
        if (ok)
            WSACleanup();
    }
};

#else

// Writes all of it to a pipe, or stops where the reader's gone. That raises SIGPIPE, which ends the host: it's held back
// for this thread meanwhile, and taken, rather than ignored for the whole process, whose signals are the host's.
void writeAll(int fd, const std::string& data)
{
    sigset_t brokenPipe, before, pending;
    sigemptyset(&brokenPipe);
    sigaddset(&brokenPipe, SIGPIPE);
    sigpending(&pending);
    const bool wasPending = sigismember(&pending, SIGPIPE) == 1;
    pthread_sigmask(SIG_BLOCK, &brokenPipe, &before);
    size_t written = 0;
    while (written < data.size())
    {
        const ssize_t n = write(fd, data.data() + written, data.size() - written);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        written += static_cast<size_t>(n);
    }
    sigpending(&pending);
    if (!wasPending && sigismember(&pending, SIGPIPE) == 1)
    {
        int taken = 0;
        sigwait(&brokenPipe, &taken);
    }
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
}

// Runs a program with `input` on its standard input; its standard output (up to maxBytes), if it exits 0 within
// `timeoutSeconds`. `pidOut` gets its pid while it runs (for cancelling).
std::optional<std::string> run(const std::vector<std::string>& args, const std::string& input, size_t maxBytes,
                               int timeoutSeconds, std::mutex* pidMutex = nullptr, int* pidOut = nullptr,
                               const bool* cancelled = nullptr, bool needSuccess = true)
{
    int out[2], in[2];
    if (pipe(out) != 0)
        return std::nullopt;
    if (pipe(in) != 0)
    {
        close(out[0]);
        close(out[1]);
        return std::nullopt;
    }
    for (const int fd : { out[0], out[1], in[0], in[1] })
        fcntl(fd, F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, in[0], STDIN_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    std::vector<char*> argv;
    for (const std::string& arg : args)
        argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    int spawned = -1;
    {
        std::unique_lock<std::mutex> lock;
        if (pidMutex)
            lock = std::unique_lock(*pidMutex);
        if (!(cancelled && *cancelled))
            spawned = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ);
        if (spawned == 0 && pidOut)
            *pidOut = pid;
    }
    posix_spawn_file_actions_destroy(&actions);
    close(out[1]);
    close(in[0]);
    if (spawned != 0)
    {
        close(out[0]);
        close(in[1]);
        return std::nullopt;
    }
    // the input is small (a config or a secret): it fits the pipe's buffer
    writeAll(in[1], input);
    close(in[1]);

    std::string data;
    char buffer[65536];
    bool tooLong = false, timedOut = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
    for (;;)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (left.count() <= 0)
        {
            timedOut = true;
            break;
        }
        pollfd fd { out[0], POLLIN, 0 };
        const int ready = poll(&fd, 1, static_cast<int>(std::min<int64_t>(left.count(), 1000)));
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready == 0)
            continue;
        const ssize_t n = read(out[0], buffer, sizeof(buffer));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        data.append(buffer, static_cast<size_t>(n));
        if (data.size() > maxBytes)
        {
            tooLong = true;
            break;
        }
    }
    close(out[0]);
    bool wasCancelled = false;
    {
        std::unique_lock<std::mutex> lock;
        if (pidMutex)
            lock = std::unique_lock(*pidMutex);
        if (pidOut)
            *pidOut = 0;
        wasCancelled = cancelled && *cancelled;
        if (tooLong || timedOut)
            kill(pid, SIGKILL);
    }
    int status = 0;
    pid_t waited;
    do
        waited = waitpid(pid, &status, 0);
    while (waited < 0 && errno == EINTR);
    if (wasCancelled || tooLong || timedOut)
        return std::nullopt;
    if (needSuccess && waited == pid && !(WIFEXITED(status) && WEXITSTATUS(status) == 0))
        return std::nullopt;
    return data;
}

class CurlTransport final : public HttpTransport {
public:
    std::optional<HttpResponse> send(const HttpRequest& request) override
    {
        if (!request.url.starts_with("https://"))
            return std::nullopt;
#ifdef __APPLE__
        const std::string curl = "/usr/bin/curl";
#else
        const std::string curl = "curl";
#endif
        // everything but the fixed options goes in through the config on curl's standard input, so the token and
        // the body never show in the process list
        std::string config = "url = " + curlConfigValue(request.url) + "\n";
        config += "header = \"Accept: application/json\"\n";
        if (!request.bearer.empty())
            config += "header = " + curlConfigValue("Authorization: Bearer " + request.bearer) + "\n";
        if (request.method != "GET")
            config += "request = " + curlConfigValue(request.method) + "\n";
        if (!request.contentType.empty())
            config += "header = " + curlConfigValue("Content-Type: " + request.contentType) + "\n";
        if (!request.body.empty())
            config += "data-binary = " + curlConfigValue(request.body) + "\n";
        const std::string agent = std::string("LunarRig/") + kAppVersion;
        const std::vector<std::string> args { curl, "-sS", "--max-time", "120", "--connect-timeout", "15", "--proto",
                                              "=https", "-D", "-", "-A", agent, "-K", "-" };
        const std::optional<std::string> output =
            run(args, config, request.maxBytes + 65536, 130, &fMutex, &fPid, &fCancelled);
        if (!output)
            return std::nullopt;
        std::optional<HttpResponse> response = parseCurlOutput(*output);
        if (response && response->body.size() > request.maxBytes)
            return std::nullopt;
        return response;
    }

    void cancel() override
    {
        std::lock_guard lock(fMutex);
        fCancelled = true;
        if (fPid > 0)
            kill(fPid, SIGKILL);
    }

private:
    std::mutex fMutex;
    bool fCancelled = false;
    int fPid = 0;
};

using Socket = int;
constexpr Socket kNoSocket = -1;
void closeSocket(Socket s) { close(s); }

#endif

class LoopbackServer final : public CallbackServer {
public:
    ~LoopbackServer() override
    {
        if (fSocket != kNoSocket)
            closeSocket(fSocket);
    }

    bool listen() override
    {
#ifdef _WIN32
        if (!fWinsock.ok)
            return false;
#endif
        fSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fSocket == kNoSocket)
            return false;
        sockaddr_in address {};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // 127.0.0.1 only: nothing outside this computer reaches it
        address.sin_port = 0;                             // any free port
        if (bind(fSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0
            || ::listen(fSocket, 4) != 0)
            return false;
        socklen_t length = sizeof(address);
        if (getsockname(fSocket, reinterpret_cast<sockaddr*>(&address), &length) != 0)
            return false;
        fPort = ntohs(address.sin_port);
        return fPort > 0;
    }

    int port() const override { return fPort; }

    std::optional<std::string> wait(const std::function<bool()>& cancelled, int timeoutMs) override
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (!cancelled() && std::chrono::steady_clock::now() < deadline)
        {
            if (!readable(fSocket, 200))
                continue;
            const Socket client = accept(fSocket, nullptr, nullptr);
            if (client == kNoSocket)
                continue;
            // the request line, within a couple of seconds and 16 KB
            std::string request;
            char buffer[4096];
            const auto requestDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384
                   && std::chrono::steady_clock::now() < requestDeadline)
            {
                if (!readable(client, 200))
                    continue;
                const auto n = recv(client, buffer, sizeof(buffer), 0);
                if (n <= 0)
                    break;
                request.append(buffer, static_cast<size_t>(n));
            }
            std::string target;
            if (request.compare(0, 4, "GET ") == 0)
            {
                const size_t end = request.find(' ', 4);
                if (end != std::string::npos)
                    target = request.substr(4, end - 4);
            }
            const bool callback = parseCallback(target).has_value();
            const std::string body = callback ? kCallbackPage : "Not found";
            const std::string response = std::string(callback ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 404 Not Found\r\n")
                                       + "Content-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
                                       + "Connection: close\r\nContent-Length: " + std::to_string(body.size())
                                       + "\r\n\r\n" + body;
            // a browser that has closed the connection already mustn't raise SIGPIPE, which would end the host
#if defined(MSG_NOSIGNAL)
            constexpr int kSendFlags = MSG_NOSIGNAL;
#else
            constexpr int kSendFlags = 0;
#endif
#if defined(SO_NOSIGPIPE)
            const int noSignal = 1;
            setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
#endif
            send(client, response.data(), static_cast<int>(response.size()), kSendFlags);
            closeSocket(client);
            if (callback)
                return target;
        }
        return std::nullopt;
    }

private:
    static bool readable(Socket s, int timeoutMs)
    {
        fd_set set;
        FD_ZERO(&set);
        FD_SET(s, &set);
        timeval timeout { timeoutMs / 1000, (timeoutMs % 1000) * 1000 };
        return select(static_cast<int>(s + 1), &set, nullptr, nullptr, &timeout) > 0;
    }

#ifdef _WIN32
    WinsockInit fWinsock;
#endif
    Socket fSocket = kNoSocket;
    int fPort = 0;
};

// --- token stores -----------------------------------------------------------------------------------------------------

#if defined(_WIN32)

// DPAPI: encrypted for this Windows user, in the config directory
class DpapiStore final : public TokenStore {
public:
    std::optional<std::string> load() override
    {
        const std::optional<std::string> sealed = readFile(path());
        if (!sealed || sealed->empty())
            return std::nullopt;
        DATA_BLOB in { static_cast<DWORD>(sealed->size()), reinterpret_cast<BYTE*>(const_cast<char*>(sealed->data())) };
        DATA_BLOB out {};
        if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            return std::nullopt;
        std::string secret(reinterpret_cast<char*>(out.pbData), out.cbData);
        SecureZeroMemory(out.pbData, out.cbData);
        LocalFree(out.pbData);
        return secret;
    }
    bool save(const std::string& secret) override
    {
        DATA_BLOB in { static_cast<DWORD>(secret.size()), reinterpret_cast<BYTE*>(const_cast<char*>(secret.data())) };
        DATA_BLOB out {};
        if (!CryptProtectData(&in, L"Lunar Rig TONE3000", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            return false;
        const std::string sealed(reinterpret_cast<char*>(out.pbData), out.cbData);
        LocalFree(out.pbData);
        return writeFileAtomic(path(), sealed);
    }
    void clear() override
    {
        std::error_code ec;
        fs::remove(path(), ec);
    }

private:
    static fs::path path() { return configDir() / "tone3000-tokens.bin"; }
};

#elif defined(__APPLE__)

// The login Keychain: a generic password
class KeychainStore final : public TokenStore {
public:
    std::optional<std::string> load() override
    {
        CFMutableDictionaryRef query = baseQuery();
        CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
        CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
        CFTypeRef data = nullptr;
        const OSStatus status = SecItemCopyMatching(query, &data);
        CFRelease(query);
        if (status != errSecSuccess || data == nullptr)
            return std::nullopt;
        std::string secret(reinterpret_cast<const char*>(CFDataGetBytePtr(static_cast<CFDataRef>(data))),
                           static_cast<size_t>(CFDataGetLength(static_cast<CFDataRef>(data))));
        CFRelease(data);
        return secret;
    }
    bool save(const std::string& secret) override
    {
        CFDataRef data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(secret.data()),
                                      static_cast<CFIndex>(secret.size()));
        CFMutableDictionaryRef query = baseQuery();
        CFMutableDictionaryRef update = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                                  &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(update, kSecValueData, data);
        OSStatus status = SecItemUpdate(query, update);
        if (status == errSecItemNotFound)
        {
            CFDictionarySetValue(query, kSecValueData, data);
            CFDictionarySetValue(query, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlock);
            status = SecItemAdd(query, nullptr);
        }
        CFRelease(update);
        CFRelease(query);
        CFRelease(data);
        return status == errSecSuccess;
    }
    void clear() override
    {
        CFMutableDictionaryRef query = baseQuery();
        SecItemDelete(query);
        CFRelease(query);
    }

private:
    static CFMutableDictionaryRef baseQuery()
    {
        CFMutableDictionaryRef query = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                                 &kCFTypeDictionaryValueCallBacks);
        CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
        CFDictionarySetValue(query, kSecAttrService, CFSTR("Lunar Rig TONE3000"));
        CFDictionarySetValue(query, kSecAttrAccount, CFSTR("tokens"));
        return query;
    }
};

#else

// The Secret Service (GNOME Keyring, KWallet) through libsecret's secret-tool, else a file only the user can read
class LinuxStore final : public TokenStore {
public:
    std::optional<std::string> load() override
    {
        if (const std::optional<std::string> secret =
                run({ "secret-tool", "lookup", "service", "lunar-rig-tone3000", "account", "tokens" }, {}, 65536, 20);
            secret && !secret->empty())
            return secret;
        if (std::optional<std::string> file = readFile(path()); file && !file->empty())
            return file;
        return std::nullopt;
    }
    bool save(const std::string& secret) override
    {
        if (run({ "secret-tool", "store", "--label=Lunar Rig TONE3000", "service", "lunar-rig-tone3000", "account", "tokens" },
                secret, 65536, 20)
            && run({ "secret-tool", "lookup", "service", "lunar-rig-tone3000", "account", "tokens" }, {}, 65536, 20)
                   == secret)
        {
            std::error_code ec;
            fs::remove(path(), ec); // only in one place
            return true;
        }
        // no Secret Service: a file only this user can read or write (0600)
        const fs::path file = path();
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        const fs::path temp = file.parent_path() / (file.filename().string() + ".tmp");
        const int fd = open(temp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, S_IRUSR | S_IWUSR);
        if (fd < 0)
            return false;
        fchmod(fd, S_IRUSR | S_IWUSR);
        bool ok = true;
        size_t written = 0;
        while (written < secret.size())
        {
            const ssize_t n = write(fd, secret.data() + written, secret.size() - written);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0)
            {
                ok = false;
                break;
            }
            written += static_cast<size_t>(n);
        }
        ok = close(fd) == 0 && ok;
        if (!ok)
        {
            fs::remove(temp, ec);
            return false;
        }
        fs::rename(temp, file, ec);
        return !ec;
    }
    void clear() override
    {
        run({ "secret-tool", "clear", "service", "lunar-rig-tone3000", "account", "tokens" }, {}, 65536, 20, nullptr,
            nullptr, nullptr, false);
        std::error_code ec;
        fs::remove(path(), ec);
    }

private:
    static fs::path path() { return configDir() / "tone3000-tokens.json"; }
};

#endif

} // namespace

std::unique_ptr<HttpTransport> makeHttpTransport()
{
#ifdef _WIN32
    return std::make_unique<WinHttpTransport>();
#else
    return std::make_unique<CurlTransport>();
#endif
}

std::unique_ptr<CallbackServer> makeCallbackServer() { return std::make_unique<LoopbackServer>(); }

std::unique_ptr<TokenStore> makeTokenStore()
{
#if defined(_WIN32)
    return std::make_unique<DpapiStore>();
#elif defined(__APPLE__)
    return std::make_unique<KeychainStore>();
#else
    return std::make_unique<LinuxStore>();
#endif
}

} // namespace t3k_platform

Platform makeTone3000Platform()
{
    Platform platform;
    platform.transport = t3k_platform::makeHttpTransport;
    platform.callbackServer = t3k_platform::makeCallbackServer;
    platform.tokens = t3k_platform::makeTokenStore();
    platform.openUrl = [](const std::string& url) { openUrl(url.c_str()); };
    return platform;
}

} // namespace lunarrig
