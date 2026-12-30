// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
//
// A rendered pedal in the Dark, Normal, Light and Lighter bases, repainted from the dark picture (owner, 2026-12-28: a whole set of
// pictures for each took too much of the binary). Its paint layer (tools/blender/decal_pedals.py, resources/paint/) is twice
// the picture's height: above, how the paint is shaded, with where it is as the alpha; below, where the glyph is, with the
// ticks round the knobs as the alpha. Everything else (knobs, switches, jacks, rubber) is the dark picture's. No DPF here,
// so it can be tested.
//
// An amp or cabinet in the Normal, Light and Lighter bases is the same idea (tools/blender/gear_space.py --white,
// resources/white/): its layer, of the picture's own size, is how a white covering is shaded, with where the covering is as
// the alpha.
#pragma once

#include "WebpImage.hpp"

#include "state/Ink.hpp"

#include <cstdint>

namespace lunarrig {

// Repaints a dark pedal picture for a base, its paint tinted towards its glyph's colour `led` (0xrrggbb): Dark very faintly,
// Normal a muted mid tone of it with the glyph dark in it (its light is added over that, as in the dark bases), Light a pastel of it, Lighter white with the glyph printed in it. Darker leaves it as it is. False (and the picture
// untouched) if the layer isn't the picture's.
bool paintPedal(RgbaImage& picture, const RgbaImage& layer, ink::Base base, uint32_t led);

// Lays a white covering over a dark amp or cabinet picture: white in Lighter, in Light and (much darker) Normal tinted towards `colour` (0xrrggbb,
// the amp's). Darker and Dark leave it as it is. False (and the picture untouched) if the layer isn't the picture's.
bool paintGear(RgbaImage& picture, const RgbaImage& layer, ink::Base base, uint32_t colour);

} // namespace lunarrig
