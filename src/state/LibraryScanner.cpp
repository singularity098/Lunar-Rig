// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/LibraryScanner.hpp"

#include "state/Paths.hpp"

#include <cstdio>
#include <exception>

namespace lunarrig {

namespace {

std::vector<LibraryEntry> scanKind(const std::string& dir, LibraryKind kind, const std::atomic<bool>& cancel)
{
    if (dir.empty())
        return {};
    LibraryIndex index;
    index.load(LibraryIndex::defaultPath(kind));
    std::vector<LibraryEntry> entries = scanLibrary(pathFromUtf8(dir), kind, index, &cancel);
    if (!cancel)
        index.save(LibraryIndex::defaultPath(kind));
    return entries;
}

} // namespace

LibraryScanner::~LibraryScanner()
{
    stop();
}

void LibraryScanner::start(const std::string& namDir, const std::string& irDir)
{
    stop();
    fCancel = false;
    fBusy = true;
    fThread = std::thread([this, namDir, irDir] {
        // An exception that leaves a thread ends the whole host: whatever a folder holds, the worst it may cost is
        // this scan (the lists stay as they were)
        try
        {
            Result result;
            result.nam = scanKind(namDir, LibraryKind::Nam, fCancel);
            result.ir = scanKind(irDir, LibraryKind::Ir, fCancel);
            if (!fCancel)
            {
                const std::lock_guard<std::mutex> lock(fMutex);
                fResult = std::move(result);
            }
        }
        catch (const std::exception& e)
        {
            std::fprintf(stderr, "Lunar Rig: couldn't scan the libraries: %s\n", e.what());
        }
        fBusy = false;
    });
}

std::optional<LibraryScanner::Result> LibraryScanner::poll()
{
    const std::lock_guard<std::mutex> lock(fMutex);
    std::optional<Result> result = std::move(fResult);
    fResult.reset();
    return result;
}

void LibraryScanner::wait()
{
    if (fThread.joinable())
        fThread.join();
}

void LibraryScanner::stop()
{
    fCancel = true;
    wait();
}

} // namespace lunarrig
