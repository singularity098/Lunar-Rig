// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <cstddef>

namespace lunarrig {

struct EmbeddedFile {
    const unsigned char* data;
    size_t size;
};

// Files embedded at build time by cmake/EmbedSamples.cmake, by id (the file's name without its extension).
// {nullptr, 0} for an id that isn't there.
EmbeddedFile builtinInstrument(const char* id);  // resources/instruments/ (tools/prepare_instruments.py)
EmbeddedFile builtinPianoSample(const char* id); // resources/piano/ (tools/prepare_piano_samples.py)
EmbeddedFile builtinXylophoneSample(const char* id); // resources/xylophone/ (tools/prepare_xylophone_samples.py, prepare_struck_samples.py)
EmbeddedFile builtinBanjoSample(const char* id);     // resources/banjo/ (tools/prepare_struck_samples.py)
EmbeddedFile builtinBassSample(const char* id);      // resources/bass/ (tools/prepare_bass_samples.py)

} // namespace lunarrig
