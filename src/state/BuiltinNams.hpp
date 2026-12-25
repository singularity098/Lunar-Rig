// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <cstddef>
#include <span>

namespace lunarrig {

// The NAM models built into the plugin (resources/nam/, embedded at build time by cmake/EmbedNams.cmake). The library
// addresses them as "builtin:/<file name>" (Library.hpp). Never remove one that has shipped: projects and
// presets point at it by name; the first ones' earlier names are read as today's (builtinPathNow()).
struct BuiltinNam {
    const char* file; // "Magnetar 5420 Combo Green I.nam", "Nyan.flac"
    const unsigned char* data;
    size_t size;
};

std::span<const BuiltinNam> builtinNams();

// The Sampler's built-in sounds the same way (resources/sounds/, tools/prepare_sampler_sounds.py), at
// "builtin:/Sounds/<file name>" (owner, 2026-12-24). Never rename or remove one that has shipped.
std::span<const BuiltinNam> builtinSounds();

// The built-in presets' preset.json (resources/presets/, "Magnetar 5420 Clean.json"); Preset.hpp makes presets of them
std::span<const BuiltinNam> builtinPresetFiles();
// and those in resources/presets/Synth/, listed in the Synth folder
std::span<const BuiltinNam> builtinSynthPresetFiles();

} // namespace lunarrig
