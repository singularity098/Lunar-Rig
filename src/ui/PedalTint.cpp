// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "ui/PedalTint.hpp"

#include <algorithm>
#include <cmath>

namespace xythos {

bool tintPedal(const RgbaImage& base, const RgbaImage& layers, uint32_t paint, uint32_t ink, uint32_t art,
               RgbaImage& out)
{
    const unsigned w = base.width, h = base.height;
    if (w == 0 || h == 0 || layers.width != w || layers.height / 4 < h
        || base.pixels.size() < size_t(w) * h * 4 || layers.pixels.size() < size_t(w) * layers.height * 4)
        return false;
    const unsigned strip = layers.height / 4; // a strip's height (the base's, or a pixel more after rounding)
    const auto unit = [](uint32_t rgb, int shift) { return float((rgb >> shift) & 0xffu) / 255.0f; };
    float c[3], quad[3], k[3], a[3];
    for (int i = 0; i < 3; ++i)
    {
        const int shift = 16 - 8 * i;
        c[i] = unit(paint, shift);
        quad[i] = c[i] * c[i];
        k[i] = unit(ink, shift);
        a[i] = unit(art, shift);
    }
    out.width = w;
    out.height = h;
    out.pixels.resize(size_t(w) * h * 4);
    const auto grey = [&](unsigned s, unsigned x, unsigned y) {
        return float(layers.pixels[(size_t(s) * strip * w + size_t(y) * w + x) * 4]) / 255.0f;
    };
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x)
        {
            const size_t p = (size_t(y) * w + x) * 4;
            const float dW = grey(0, x, y), dG = grey(1, x, y), dI = grey(2, x, y), dA = grey(3, x, y);
            const float lin = 4.0f * dG - dW, sq = 2.0f * dW - 4.0f * dG;
            for (int i = 0; i < 3; ++i)
            {
                const float v = float(base.pixels[p + i]) / 255.0f + c[i] * lin + quad[i] * sq + k[i] * dI + a[i] * dA;
                out.pixels[p + i] = static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
            }
            out.pixels[p + 3] = base.pixels[p + 3];
        }
    return true;
}

} // namespace xythos
