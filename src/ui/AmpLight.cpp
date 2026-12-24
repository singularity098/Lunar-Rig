// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "AmpLight.hpp"

#include <algorithm>

namespace lunarrig {

AmpLightParts splitAmpLight(const RgbaImage& lights, unsigned own)
{
    // the colour at full brightness, so a dark one's light doesn't come out brighter in another
    const int channels[] = { static_cast<int>(own >> 16 & 0xff), static_cast<int>(own >> 8 & 0xff), static_cast<int>(own & 0xff) };
    const auto [ownLow, ownHigh] = std::minmax({ channels[0], channels[1], channels[2] });
    const float range = ownHigh > ownLow ? 1.0f - static_cast<float>(ownLow) / ownHigh : 0.0f; // 0: white itself

    AmpLightParts parts { lights, lights };
    for (size_t i = 0; i + 3 < lights.pixels.size(); i += 4)
    {
        const auto [low, high] = std::minmax({ lights.pixels[i], lights.pixels[i + 1], lights.pixels[i + 2] });
        const float colour = range > 0.0f ? std::min<float>(high, (high - low) / range) : high;
        const auto level = static_cast<uint8_t>(colour + 0.5f);
        for (size_t c = 0; c < 3; ++c)
        {
            parts.colour.pixels[i + c] = level;
            parts.white.pixels[i + c] = static_cast<uint8_t>(high - level);
        }
    }
    return parts;
}

} // namespace lunarrig
