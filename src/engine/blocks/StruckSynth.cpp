// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/StruckSynth.hpp"

#include <dr_mp3.h>

#include <atomic>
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

StruckSamples::StruckSamples(int notes, Find find)
    : fSamples(static_cast<size_t>(notes * StruckNote::kLayers))
{
    std::atomic<int> next { 0 };
    const auto work = [&] {
        for (int k = next++; k < static_cast<int>(fSamples.size()); k = next++)
            decode(find(k / StruckNote::kLayers, k % StruckNote::kLayers), fSamples[static_cast<size_t>(k)]);
    };
    std::array<std::thread, 3> helpers;
    for (std::thread& helper : helpers)
        helper = std::thread(work);
    work();
    for (std::thread& helper : helpers)
        helper.join();
}

} // namespace lunarrig
