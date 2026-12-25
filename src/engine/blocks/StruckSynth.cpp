// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/StruckSynth.hpp"

#include <dr_mp3.h>

#include <algorithm>
#include <atomic>
#include <cmath>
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
    if (mp3.channels == 1 || mp3.channels == 2)
    {
        constexpr size_t kChunk = 44100;
        const size_t channels = mp3.channels;
        sample.channels = static_cast<int>(channels);
        sample.rate = mp3.sampleRate;
        sample.pcm.reserve(channels * kChunk * 10);
        for (;;)
        {
            const size_t at = sample.pcm.size();
            sample.pcm.resize(at + channels * kChunk);
            const auto got = static_cast<size_t>(drmp3_read_pcm_frames_s16(&mp3, kChunk, sample.pcm.data() + at));
            sample.pcm.resize(at + channels * got);
            if (got < kChunk)
                break;
        }
        sample.pcm.shrink_to_fit();
        sample.frames = sample.pcm.size() / channels;
    }
    drmp3_uninit(&mp3);
}

// Where a mono sample can go round: well into its ring and before its end's fade (the last third: tools/prepare_bass_samples.py), over a
// stretch after which its waveform is the most like it was
void findLoop(StruckSample& sample)
{
    const auto at = [&](double seconds) { return static_cast<size_t>(seconds * sample.rate); };
    const size_t end = sample.frames * 6 / 10, window = at(StruckSample::kLoopFade);
    const size_t longest = std::min(at(0.9), end / 2);
    if (sample.channels != 1 || longest < 2 * window)
        return;
    const int16_t* x = sample.pcm.data();
    // (looked for on every 4th sample at every 3rd length, then exactly)
    const auto alike = [&](size_t length, size_t step) {
        double both = 0.0, now = 1.0, then = 1.0;
        for (size_t k = 1; k <= window; k += step)
        {
            const double a = x[end - k], b = x[end - length - k];
            both += a * b;
            now += a * a;
            then += b * b;
        }
        return both / std::sqrt(now * then);
    };
    double best = -2.0;
    size_t length = 0;
    const auto look = [&](size_t from, size_t to, size_t by, size_t step) {
        best = -2.0;
        for (size_t n = from; n <= to; n += by)
            if (const double score = alike(n, step); score > best)
            {
                best = score;
                length = n;
            }
    };
    look(longest * 6 / 10, longest, 3, 4);
    look(length - 3, length + 3, 1, 1);
    double now = 1.0, then = 1.0;
    for (size_t k = 1; k <= 2 * window; ++k)
    {
        now += static_cast<double>(x[end - k]) * x[end - k];
        then += static_cast<double>(x[end - length - k]) * x[end - length - k];
    }
    sample.loopEnd = end;
    sample.loopLength = length;
    sample.loopFall = static_cast<float>(std::clamp(std::sqrt(now / then), 0.25, 1.0));
}

} // namespace

StruckSamples::StruckSamples(const StruckSet* sets, int count, Find find)
{
    std::vector<std::string> ids;
    std::vector<bool> ringsOn;
    for (int set = 0; set < count; ++set)
    {
        fFirst.push_back(static_cast<int>(ids.size()) / StruckNote::kLayers);
        for (int k = 0; k < sets[set].count; ++k)
            for (int layer = 0; layer < StruckNote::kLayers; ++layer)
            {
                char id[64];
                std::snprintf(id, sizeof(id), "%s%s%03d-%d", sets[set].id, *sets[set].id ? "-" : "", sets[set].notes[k].midi, layer);
                ids.emplace_back(id);
                ringsOn.push_back(sets[set].ringsOn);
            }
    }
    fSamples.resize(ids.size());
    std::atomic<size_t> next { 0 };
    const auto work = [&] {
        for (size_t k = next++; k < ids.size(); k = next++)
        {
            decode(find(ids[k].c_str()), fSamples[k]);
            if (ringsOn[k])
                findLoop(fSamples[k]);
        }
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
