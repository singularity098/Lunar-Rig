// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "ui/WebpImage.hpp"

#include <cstdint>

namespace xythos {

// Paints a rendered pedal in any colours (owner, 2026-12-10: pedal colour schemes; src/state/PedalSchemes.*) from its
// layers (resources/pedals/layers/, tools/blender/render_lineup.py): `base`, the pedal rendered with its paint,
// lettering and graphics black, and `layers`, four grey strips of its size stacked top to bottom: what a white paint
// added to it (W), what a mid grey paint added (G), what white lettering added (I) and what white graphics added (A).
// A paint c (0..1 a channel, as displayed) gives base + c (4G - W) + c^2 (2W - 4G), the curve through the three
// passes; the lettering and the graphics add their colours times theirs. Plain C++, no DPF, so the tests can check it.
// False if the images don't fit together.
bool tintPedal(const RgbaImage& base, const RgbaImage& layers, uint32_t paint, uint32_t ink, uint32_t art,
               RgbaImage& out);

} // namespace xythos
