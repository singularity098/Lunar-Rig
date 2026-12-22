// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "ui/Tone3000Platform.hpp"

#include <atomic>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace lunarrig;
using namespace lunarrig::t3k_platform;

TEST_CASE("curl's output: the response's status, Location, Retry-After and body, past a proxy's CONNECT")
{
    const std::optional<t3k::HttpResponse> plain =
        parseCurlOutput("HTTP/2 200 \r\ncontent-type: application/json\r\n\r\n{\"a\":1}");
    REQUIRE(plain);
    CHECK(plain->status == 200);
    CHECK(plain->body == "{\"a\":1}");

    const std::optional<t3k::HttpResponse> proxied = parseCurlOutput(
        "HTTP/1.1 200 Connection established\r\n\r\nHTTP/1.1 100 Continue\r\n\r\n"
        "HTTP/2 302\r\nLocation: https://storage.example.com/x\r\nRetry-After: 5\r\n\r\n");
    REQUIRE(proxied);
    CHECK(proxied->status == 302);
    CHECK(proxied->location == "https://storage.example.com/x");
    CHECK(proxied->retryAfter == 5);
    CHECK(proxied->body.empty());

    // a body that itself starts like a response stays the body
    const std::optional<t3k::HttpResponse> tricky = parseCurlOutput("HTTP/2 200\r\n\r\nHTTP/1.1 500 no");
    REQUIRE(tricky);
    CHECK(tricky->status == 200);
    CHECK(tricky->body == "HTTP/1.1 500 no");
    CHECK_FALSE(parseCurlOutput(""));
    CHECK_FALSE(parseCurlOutput("garbage"));
}

TEST_CASE("values in curl's config are quoted and escaped, on one line")
{
    CHECK(curlConfigValue("Authorization: Bearer abc") == "\"Authorization: Bearer abc\"");
    CHECK(curlConfigValue("a\"b\\c\nd") == "\"a\\\"b\\\\cd\"");
}

TEST_CASE("the loopback server answers the browser's callback on 127.0.0.1")
{
    std::unique_ptr<t3k::CallbackServer> server = makeCallbackServer();
    REQUIRE(server->listen());
    const int port = server->port();
    CHECK(port > 0);
    std::atomic<bool> stop { false };
    std::thread browser([port] {
        const auto request = [port](const std::string& target) {
#ifdef _WIN32
            SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#else
            int s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#endif
            sockaddr_in address {};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = htons(static_cast<uint16_t>(port));
            std::string answer;
            if (connect(s, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0)
            {
                const std::string get = "GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n";
                send(s, get.data(), static_cast<int>(get.size()), 0);
                char buffer[4096];
                for (;;)
                {
                    const auto n = recv(s, buffer, sizeof(buffer), 0);
                    if (n <= 0)
                        break;
                    answer.append(buffer, static_cast<size_t>(n));
                }
            }
#ifdef _WIN32
            closesocket(s);
#else
            close(s);
#endif
            return answer;
        };
        CHECK(request("/favicon.ico").starts_with("HTTP/1.1 404"));
        CHECK(request("/callback?code=abc&state=xyz").starts_with("HTTP/1.1 200"));
    });
    const std::optional<std::string> target = server->wait([&stop] { return stop.load(); }, 5000);
    browser.join();
    REQUIRE(target);
    CHECK(*target == "/callback?code=abc&state=xyz");
    // and nothing more comes: it times out
    CHECK_FALSE(server->wait([] { return false; }, 300));
}
