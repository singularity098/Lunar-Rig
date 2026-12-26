// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/ChainExchange.hpp"

#include "state/Paths.hpp"

#include <system_error>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace lunarrig {

namespace fs = std::filesystem;

namespace {

enum class File { Running, Edit, Taken };

fs::path exchangeFile(uint32_t instanceId, File file)
{
    const char* ending = file == File::Running ? ".json" : file == File::Edit ? "-edit.json" : "-taken.json";
    return chainExchangeDir() / ("chain-" + std::to_string(instanceId) + ending);
}

} // namespace

fs::path chainExchangeDir()
{
    std::error_code ec;
    fs::path dir = fs::temp_directory_path(ec);
    if (ec)
        dir = ".";
#ifdef _WIN32
    return dir / "lunar-rig"; // the temporary folder is the user's own
#else
    return dir / ("lunar-rig-" + std::to_string(geteuid()));
#endif
}

bool writeChainExchange(uint32_t instanceId, const std::string& json)
{
    return writeFileAtomic(exchangeFile(instanceId, File::Running), json);
}

std::optional<std::string> readChainExchange(uint32_t instanceId)
{
    return readFile(exchangeFile(instanceId, File::Running));
}

bool writeChainEdit(uint32_t instanceId, const std::string& json)
{
    return writeFileAtomic(exchangeFile(instanceId, File::Edit), json);
}

std::optional<std::string> takeChainEdit(uint32_t instanceId, bool& busy)
{
    busy = false;
    const fs::path edit = exchangeFile(instanceId, File::Edit);
    const fs::path taken = exchangeFile(instanceId, File::Taken);
    std::error_code ec;
    fs::rename(edit, taken, ec); // an edit written from here on is another file
    if (ec)
    {
        busy = fs::exists(edit, ec);
        return std::nullopt;
    }
    return readFile(taken);
}

void finishChainEdit(uint32_t instanceId)
{
    std::error_code ec;
    fs::remove(exchangeFile(instanceId, File::Taken), ec);
}

void discardChainEdit(uint32_t instanceId)
{
    std::error_code ec;
    fs::remove(exchangeFile(instanceId, File::Edit), ec);
}

std::optional<std::string> readLatestChain(uint32_t instanceId)
{
    for (const File file : { File::Edit, File::Taken, File::Running })
        if (std::optional<std::string> json = readFile(exchangeFile(instanceId, file)))
            return json;
    return std::nullopt;
}

void removeChainExchange(uint32_t instanceId)
{
    std::error_code ec;
    for (const File file : { File::Edit, File::Taken, File::Running })
        fs::remove(exchangeFile(instanceId, file), ec);
}

} // namespace lunarrig
