// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <string>
#include <vector>

namespace lunarrig {

struct BuiltinImage
{
    const unsigned char* data;
    unsigned int size;
};

// The built-in images (WebP bytes, decodeWebp()), each { nullptr, 0 } for an unknown id, with their small copies for
// the tiles and lists; generated at build time by cmake/EmbedBlockImages.cmake.

// The built-in speaker cabinet images, which IR blocks show (FileLooks.hpp, defaultCabImage()), by image id: "l<size>-<n>",
// e.g. "l4x12-3". CabImages.cpp is generated from resources/cabs/ (tools/blender/gear_space.py).
BuiltinImage builtinCabImage(const char* id);
BuiltinImage builtinCabThumb(const char* id);
const std::vector<std::string>& builtinCabIds();

// The built-in generic pedal images, which NAM pedal captures and pedals without their own photo show (FileLooks.hpp,
// defaultPedalImage()), by image id: "pedal-<n>". PedalImages.cpp is generated the same way, from resources/pedals/
// (tools/blender/decal_pedals.py).
BuiltinImage builtinPedalImage(const char* id);
BuiltinImage builtinPedalThumb(const char* id);
const std::vector<std::string>& builtinPedalIds();

// The built-in amp images, which NAM amp models show (FileLooks.hpp, defaultAmpImage(), defaultStackImage()), by image id:
// "lhead-<n>", "lcombo-<n>", "lstack-<n>", "lfull-<n>", "ltwin-<n>". AmpImages.cpp is generated the same way, from resources/amps/
// (tools/blender/gear_space.py).
BuiltinImage builtinAmpImage(const char* id);
BuiltinImage builtinAmpThumb(const char* id);
const std::vector<std::string>& builtinAmpIds();

// What moves and lights on the rendered amps and pedals (PedalFaces.hpp, AmpSprites), by name: "<id>-pointer",
// "<id>-glow", "<id>-lights"... AmpPartImages.cpp is generated the same way, from resources/amps/parts/
// (tools/blender/gear_space.py, decal_pedals.py); only the "<id>-lights" have thumbnails.
BuiltinImage builtinAmpPartImage(const char* name);
BuiltinImage builtinAmpPartThumb(const char* name);
const std::vector<std::string>& builtinAmpPartIds();

// The treadles' rocking frames (owner, 2026-12-10), "<id>-<k>", k from 0 (heel down) to kRockFrames - 1 (toe down),
// each the whole pedal cut like its own image: PedalRockImages.cpp (resources/pedals/rock/), generated the same way
// (tools/blender/decal_pedals.py), with thumbnails for the chain's tiles.
inline constexpr int kRockFrames = 9; // decal_pedals.ROCK_FRAMES
BuiltinImage builtinPedalRockImage(const char* name);
BuiltinImage builtinPedalRockThumb(const char* name);
const std::vector<std::string>& builtinPedalRockIds();

// The amps and cabinets in white (owner, 2026-12-28), which the Light and Lighter bases show in place of the dark ones, by
// the same ids: WhiteImages.cpp (resources/white/), generated the same way. Only the pictures: they lie just where the dark
// ones do, so their faces, pointers and lights are those. The ones that are white or orange anyway have none.
BuiltinImage builtinWhiteImage(const char* id);
BuiltinImage builtinWhiteThumb(const char* id);
const std::vector<std::string>& builtinWhiteIds();

// The pedals' paint layers (with their treadles' frames'), which repaint the dark pictures for the other bases
// (PedalPaint.hpp): PaintImages.cpp (resources/paint/), generated the same way (tools/blender/decal_pedals.py)
BuiltinImage builtinPaintImage(const char* id);
BuiltinImage builtinPaintThumb(const char* id);
const std::vector<std::string>& builtinPaintIds();

} // namespace lunarrig
