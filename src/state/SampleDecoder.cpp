// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/SampleDecoder.hpp"

#include "state/Paths.hpp"

#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>

namespace lunarrig {

namespace {

constexpr int kMaxChannels = 32;
constexpr size_t kChunkFrames = 1024;

bool startsWith(std::string_view bytes, const char* magic, size_t offset = 0)
{
    const size_t n = std::strlen(magic);
    return bytes.size() >= offset + n && bytes.compare(offset, n, magic) == 0;
}

// Reads chunks of interleaved frames with `read(buffer, frames)` (frames read, 0 at the end) and mixes them down,
// up to `maxFrames`
template <typename Read>
std::optional<MonoAudio> mixDown(int channels, double rate, double maxSeconds, const char* format, Read&& read)
{
    if (channels < 1 || channels > kMaxChannels || !(rate >= 8000.0 && rate <= 384000.0) || !(maxSeconds > 0.0))
        return std::nullopt;
    MonoAudio audio;
    audio.sampleRate = rate;
    audio.channels = channels;
    audio.format = format;
    const auto maxFrames = static_cast<size_t>(maxSeconds * rate);
    std::vector<float> chunk(kChunkFrames * static_cast<size_t>(channels));
    const float scale = 1.0f / static_cast<float>(channels);
    while (audio.pcm.size() < maxFrames)
    {
        const size_t want = std::min(kChunkFrames, maxFrames - audio.pcm.size());
        const size_t got = std::min(read(chunk.data(), want), want);
        if (got == 0)
            break;
        for (size_t i = 0; i < got; ++i)
        {
            float sum = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                sum += chunk[i * static_cast<size_t>(channels) + static_cast<size_t>(ch)];
            audio.pcm.push_back(sum * scale);
        }
    }
    if (audio.pcm.empty())
        return std::nullopt;
    return audio;
}

std::optional<MonoAudio> decodeWavLike(std::string_view bytes, double maxSeconds, const char* format)
{
    drwav wav;
    if (!drwav_init_memory(&wav, bytes.data(), bytes.size(), nullptr))
        return std::nullopt;
    auto audio = mixDown(wav.channels, wav.sampleRate, maxSeconds, format, [&](float* out, size_t frames) {
        return static_cast<size_t>(drwav_read_pcm_frames_f32(&wav, frames, out));
    });
    drwav_uninit(&wav);
    return audio;
}

std::optional<MonoAudio> decodeFlac(std::string_view bytes, double maxSeconds)
{
    drflac* flac = drflac_open_memory(bytes.data(), bytes.size(), nullptr);
    if (!flac)
        return std::nullopt;
    auto audio = mixDown(flac->channels, flac->sampleRate, maxSeconds, "FLAC", [&](float* out, size_t frames) {
        return static_cast<size_t>(drflac_read_pcm_frames_f32(flac, frames, out));
    });
    drflac_close(flac);
    return audio;
}

std::optional<MonoAudio> decodeMp3(std::string_view bytes, double maxSeconds)
{
    drmp3 mp3;
    if (!drmp3_init_memory(&mp3, bytes.data(), bytes.size(), nullptr))
        return std::nullopt;
    auto audio = mixDown(mp3.channels, mp3.sampleRate, maxSeconds, "MP3", [&](float* out, size_t frames) {
        return static_cast<size_t>(drmp3_read_pcm_frames_f32(&mp3, frames, out));
    });
    drmp3_uninit(&mp3);
    return audio;
}

} // namespace

std::optional<MonoAudio> decodeAudio(std::string_view bytes, double maxSeconds)
{
    std::optional<MonoAudio> audio;
    if (startsWith(bytes, "RIFF") || startsWith(bytes, "RIFX") || startsWith(bytes, "RF64") || startsWith(bytes, "riff"))
        audio = decodeWavLike(bytes, maxSeconds, "WAV");
    else if (startsWith(bytes, "FORM") && (startsWith(bytes, "AIFF", 8) || startsWith(bytes, "AIFC", 8)))
        audio = decodeWavLike(bytes, maxSeconds, "AIFF");
    else if (startsWith(bytes, "fLaC"))
        audio = decodeFlac(bytes, maxSeconds);
    else if (startsWith(bytes, "OggS"))
        audio = decodeFlac(bytes, maxSeconds); // FLAC in an Ogg (Vorbis and Opus aren't read)
    else
        audio = decodeMp3(bytes, maxSeconds); // "ID3", or MPEG frames from the start
    // nothing but finite samples leaves here
    if (audio)
        for (float& v : audio->pcm)
            if (!std::isfinite(v))
                v = 0.0f;
    return audio;
}

std::optional<std::string> readAudioFile(const std::string& utf8Path, size_t maxBytes)
{
    std::ifstream in(pathFromUtf8(utf8Path), std::ios::binary);
    if (!in)
        return std::nullopt;
    std::string bytes;
    std::array<char, 1 << 16> buffer {};
    while (bytes.size() < maxBytes && in)
    {
        in.read(buffer.data(), static_cast<std::streamsize>(std::min(buffer.size(), maxBytes - bytes.size())));
        bytes.append(buffer.data(), static_cast<size_t>(in.gcount()));
    }
    if (in.bad())
        return std::nullopt;
    return bytes;
}

} // namespace lunarrig
