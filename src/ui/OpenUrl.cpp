// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "OpenUrl.hpp"

#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <string>
#include <sys/wait.h>
extern char** environ;
#endif

namespace lunarrig {

void openUrl(const char* url)
{
    // web pages only: ShellExecute and xdg-open would open a file or a program too
    if (std::strncmp(url, "https://", 8) != 0 && std::strncmp(url, "http://", 7) != 0)
        return;
#ifdef _WIN32
    ShellExecuteA(nullptr, "open", url, nullptr, nullptr, SW_SHOWNORMAL);
#else
    // Through a shell that backgrounds xdg-open (macOS: open), so there's no child process left to wait for. The URL
    // is single-quoted, its own quotes escaped ('\''): links from TONE3000's API come from outside.
    std::string quoted;
    for (const char* c = url; *c != '\0'; ++c)
    {
        if (static_cast<unsigned char>(*c) < 32)
            return; // no control characters in a URL
        if (*c == '\'')
            quoted += "'\\''";
        else
            quoted += *c;
    }
#ifdef __APPLE__
    const std::string command = "open '" + quoted + "' >/dev/null 2>&1 &";
#else
    const std::string command = "xdg-open '" + quoted + "' >/dev/null 2>&1 &";
#endif
    const char* argv[] = { "sh", "-c", command.c_str(), nullptr };
    pid_t pid = 0;
    if (posix_spawnp(&pid, "sh", nullptr, nullptr, const_cast<char* const*>(argv), environ) == 0)
        waitpid(pid, nullptr, 0);
#endif
}

} // namespace lunarrig
