// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/StruckSynth.hpp"

#include <dr_mp3.h>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

namespace lunarrig {

namespace {

void decode(const EmbeddedFile& file, StruckSample& sample)
{
    drmp3 mp3;
    if (!file.data || !drmp3_init_memory(&mp3, file.data, file.size, nullptr))
        return;
    if (mp3.channels == 2)
    {
        constexpr size_t kChunk = 44100;
        sample.rate = mp3.sampleRate;
        sample.pcm.reserve(2 * kChunk * 10);
        for (;;)
        {
            const size_t at = sample.pcm.size();
            sample.pcm.resize(at + 2 * kChunk);
            const auto got = static_cast<size_t>(drmp3_read_pcm_frames_s16(&mp3, kChunk, sample.pcm.data() + at));
            sample.pcm.resize(at + 2 * got);
            if (got < kChunk)
                break;
        }
        sample.pcm.shrink_to_fit();
        sample.frames = sample.pcm.size() / 2;
    }
    drmp3_uninit(&mp3);
}

} // namespace

StruckSamples::StruckSamples(const StruckSet* sets, int count, Find find)
{
    std::vector<std::string> ids;
    for (int set = 0; set < count; ++set)
    {
        fFirst.push_back(static_cast<int>(ids.size()) / StruckNote::kLayers);
        for (int k = 0; k < sets[set].count; ++k)
            for (int layer = 0; layer < StruckNote::kLayers; ++layer)
            {
                char id[64];
                std::snprintf(id, sizeof(id), "%s%s%03d-%d", sets[set].id, *sets[set].id ? "-" : "", sets[set].notes[k].midi, layer);
                ids.emplace_back(id);
            }
    }
    fSamples.resize(ids.size());
    std::atomic<size_t> next { 0 };
    const auto work = [&] {
        for (size_t k = next++; k < ids.size(); k = next++)
            decode(find(ids[k].c_str()), fSamples[k]);
    };
    std::array<std::thread, 3> helpers;
    for (std::thread& helper : helpers)
        helper = std::thread(work);
    work();
    for (std::thread& helper : helpers)
        helper.join();
}

std::shared_ptr<const StruckSamples> StruckSamples::shared(std::weak_ptr<const StruckSamples>& kept, const StruckSet* sets, int count, Find find)
{
    static std::mutex mutex;
    const std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const StruckSamples> samples = kept.lock();
    if (!samples)
    {
        samples = std::make_shared<const StruckSamples>(sets, count, find);
        kept = samples;
    }
    return samples;
}

} // namespace lunarrig
