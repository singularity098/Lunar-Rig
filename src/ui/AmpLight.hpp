// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "WebpImage.hpp"

namespace lunarrig {

// The light of a rendered amp (its "-lights", in its own colour) in two parts, so the UI can show it in another (owner,
// 2026-12-24: "can we apply this trick to any highlight colored amp?"), with no image but the one there is: what's of the
// amp's colour `own` (0xRRGGBB) in white, to be tinted with any, and the white in it (a lamp's hot core, the Umbra's
// meteor), which stays white. Each pixel is colour * own + white, both at least 0. Plain C++, no DPF, so the tests can check it.
struct AmpLightParts {
    RgbaImage colour, white;
};

AmpLightParts splitAmpLight(const RgbaImage& lights, unsigned own);

} // namespace lunarrig
