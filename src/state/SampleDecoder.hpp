// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunarrig {

// 128 MB: half a minute of anything a sample would be, 32-bit float at 192 kHz in 5.1 included
constexpr size_t kMaxAudioFileBytes = size_t { 128 } << 20;

// Audio decoded for the Sampler: mono (the channels' mean), at the file's rate
struct MonoAudio {
    std::vector<float> pcm;
    double sampleRate = 0.0;
    int channels = 0;           // the file's
    const char* format = "";    // "WAV", "AIFF", "FLAC", "MP3"
};

// Decodes WAV (PCM, float, A-law, mu-law, ADPCM; RF64 and Wave64 too), AIFF, FLAC (native or in Ogg) and MP3, told
// apart by their first bytes (an unknown start is tried as MP3), at most `maxSeconds` of it. nullopt if
// it isn't one of those or holds no audio, or its rate (8-384 kHz) or channels (1-32) are out of range. The bytes are
// hostile: decoding stops at the limit, so a file can't make it allocate more than that.
std::optional<MonoAudio> decodeAudio(std::string_view bytes, double maxSeconds);

// Reads a file for decodeAudio(): its first `maxBytes` (a truncated file decodes as far as it goes); nullopt if it
// can't be read. Not real-time safe.
std::optional<std::string> readAudioFile(const std::string& utf8Path, size_t maxBytes = kMaxAudioFileBytes);

} // namespace lunarrig
