// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "state/Tone3000.hpp"

namespace lunarrig {

// The platform parts of the TONE3000 integration (src/state/Tone3000.hpp), kept out of LunarRigUI.cpp so <windows.h>
// and the socket headers stay out of the DPF code:
//  - HTTPS: WinHTTP on Windows (the system's proxy settings), the curl command on macOS and Linux (as the update
//    check does), with the token and request body handed to curl on its standard input, never on its command line.
//  - The loopback server TONE3000 redirects the browser back to (127.0.0.1 only, a free port; RFC 8252 section 7.3).
//  - The token store: the Keychain on macOS, DPAPI (encrypted for the user) on Windows, the Secret Service
//    (secret-tool, libsecret's command) on Linux, else a file only the user can read in the config directory.
//  - The browser: openUrl().
t3k::Platform makeTone3000Platform();

namespace t3k_platform {

// The parts, for the tests
std::unique_ptr<t3k::HttpTransport> makeHttpTransport();
std::unique_ptr<t3k::CallbackServer> makeCallbackServer();
std::unique_ptr<t3k::TokenStore> makeTokenStore();

// curl's response (-D - output: the header blocks, then the body) as status, Location, Retry-After and body;
// a proxy's "Connection established" block and 1xx blocks are skipped. Nullopt if it isn't one.
std::optional<t3k::HttpResponse> parseCurlOutput(const std::string& output);
// A value for curl's config file (-K): in double quotes, with \ and " escaped and no line breaks
std::string curlConfigValue(const std::string& value);

} // namespace t3k_platform

} // namespace lunarrig
