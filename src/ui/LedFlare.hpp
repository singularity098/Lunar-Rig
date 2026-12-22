// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "WebpImage.hpp"

namespace lunarrig {

// Where a lit LED or lamp is in a rendered gear part (owner, 2026-12-10: a flare so a lit LED looks switched on): a
// pedal's "<id>-glow" (its LED's light, white) or an amp's "<id>-on" (its lamp lit and switches on). The brightest
// spot's connected bright pixels: their centre and the radius of a disc of their area, as fractions of the image's
// width (x, r) and height (y), and their mean colour (0..1, the brightest channel 1). Plain C++, no DPF, so the tests
// can check it.
struct FlareSpot {
    bool found = false;
    float x = 0.0f, y = 0.0f, r = 0.0f;
    float red = 1.0f, green = 1.0f, blue = 1.0f;
};

FlareSpot findFlareSpot(const RgbaImage& image);

} // namespace lunarrig
