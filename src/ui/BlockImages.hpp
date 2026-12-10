// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <string>
#include <vector>

namespace xythos {

struct BuiltinImage
{
    const unsigned char* data;
    unsigned int size;
};

// The built-in images (WebP bytes, decodeWebp()), each { nullptr, 0 } for an unknown id, with their small copies for
// the tiles and lists; generated at build time by cmake/EmbedBlockImages.cmake.

// The built-in speaker cabinet images, which IR blocks show (FileLooks.hpp, defaultCabImage()), by image id: "<size>-<n>",
// e.g. "4x12-3". CabImages.cpp is generated from resources/cabs/ (tools/blender/render_alien.py, render_lineup.py).
BuiltinImage builtinCabImage(const char* id);
BuiltinImage builtinCabThumb(const char* id);
const std::vector<std::string>& builtinCabIds();

// The built-in generic pedal images, which NAM pedal captures and pedals without their own photo show (FileLooks.hpp,
// defaultPedalImage()), by image id: "pedal-<n>". PedalImages.cpp is generated the same way, from resources/pedals/
// (tools/prepare_pedal_images.py).
BuiltinImage builtinPedalImage(const char* id);
BuiltinImage builtinPedalThumb(const char* id);
const std::vector<std::string>& builtinPedalIds();

// The built-in amp head images, which NAM amp models show (FileLooks.hpp, defaultAmpImage()), by image id: "amp-<n>".
// AmpImages.cpp is generated the same way, from resources/amps/ (tools/prepare_amp_images.py).
BuiltinImage builtinAmpImage(const char* id);
BuiltinImage builtinAmpThumb(const char* id);
const std::vector<std::string>& builtinAmpIds();

// The rendered heads' moving parts (PedalFaces.hpp, AmpSprites), by name: "<id>-pointer", "<id>-on". AmpPartImages.cpp
// is generated the same way, from resources/amps/parts/ (tools/blender/render_amp.py --install); no thumbnails.
BuiltinImage builtinAmpPartImage(const char* name);
BuiltinImage builtinAmpPartThumb(const char* name);
const std::vector<std::string>& builtinAmpPartIds();

// The rendered pedals' recolourable layers (PedalTint.hpp; the pedal colour schemes), by name: "rpedal-<n>", the pedal
// with its paint, lettering and graphics black, and "rpedal-<n>-tint", its four grey layers. PedalLayerImages.cpp is
// generated the same way, from resources/pedals/layers/ (tools/blender/render_lineup.py --install).
BuiltinImage builtinPedalLayerImage(const char* name);
BuiltinImage builtinPedalLayerThumb(const char* name);
const std::vector<std::string>& builtinPedalLayerIds();

// The treadles' rocking frames (owner, 2026-12-10), "<id>-<k>", k from 0 (heel down) to kRockFrames - 1 (toe down),
// each the whole pedal cut like its own image: PedalRockImages.cpp as rendered (resources/pedals/rock/), and
// PedalRockLayerImages.cpp its layers, "<id>-<k>" and "<id>-<k>-tint" (resources/pedals/rock/layers/); generated the
// same way (tools/blender/render_lineup.py --install); no thumbnails.
inline constexpr int kRockFrames = 9; // gear_pedals.ROCK_FRAMES
BuiltinImage builtinPedalRockImage(const char* name);
BuiltinImage builtinPedalRockThumb(const char* name);
const std::vector<std::string>& builtinPedalRockIds();
BuiltinImage builtinPedalRockLayerImage(const char* name);
BuiltinImage builtinPedalRockLayerThumb(const char* name);
const std::vector<std::string>& builtinPedalRockLayerIds();

} // namespace xythos
