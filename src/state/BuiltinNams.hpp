// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <cstddef>
#include <span>

namespace lunarrig {

// The NAM models built into the plugin (resources/nam/, embedded at build time by cmake/EmbedNams.cmake). The library
// addresses them as "builtin:/<file name>" (Library.hpp). Never rename or remove one that has shipped: projects and
// presets point at it by name.
struct BuiltinNam {
    const char* file; // "Regolith 3844 Combo Green I.nam"
    const unsigned char* data;
    size_t size;
};

std::span<const BuiltinNam> builtinNams();

} // namespace lunarrig
