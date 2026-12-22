// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "LedFlare.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace lunarrig {

FlareSpot findFlareSpot(const RgbaImage& image)
{
    FlareSpot spot;
    const size_t w = image.width, h = image.height;
    if (w == 0 || h == 0 || image.pixels.size() < w * h * 4)
        return spot;
    // a pixel's brightness: its brightest channel, times its alpha (the parts are cut out on transparency)
    std::vector<float> bright(w * h);
    size_t peak = 0;
    for (size_t i = 0; i < w * h; ++i)
    {
        const uint8_t* p = &image.pixels[i * 4];
        bright[i] = static_cast<float>(std::max({ p[0], p[1], p[2] })) * static_cast<float>(p[3]) / (255.0f * 255.0f);
        if (bright[i] > bright[peak])
            peak = i;
    }
    if (bright[peak] < 0.3f)
        return spot; // nothing lit
    // the bright patches, each pixel's connected neighbours at least half the brightest's; the light is the patch with
    // the most coloured light (a lit lamp or LED), not a chrome highlight that happens to be brighter (owner,
    // 2026-12-10: the flare sat on a Darksun head's switch, not its red lamp)
    const float threshold = bright[peak] * 0.5f;
    std::vector<uint8_t> seen(w * h, 0);
    double bestScore = -1.0, sum = 0.0, sx = 0.0, sy = 0.0, sr = 0.0, sg = 0.0, sb = 0.0;
    size_t area = 0;
    std::vector<size_t> stack;
    for (size_t start = 0; start < w * h; ++start)
    {
        if (seen[start] != 0 || bright[start] < threshold)
            continue;
        seen[start] = 1;
        stack.assign(1, start);
        double pSum = 0.0, pX = 0.0, pY = 0.0, pR = 0.0, pG = 0.0, pB = 0.0, score = 0.0;
        size_t pArea = 0;
        while (!stack.empty())
        {
            const size_t i = stack.back();
            stack.pop_back();
            const size_t x = i % w, y = i / w;
            const double weight = bright[i];
            const uint8_t* p = &image.pixels[i * 4];
            const double top = std::max({ p[0], p[1], p[2] }), bottom = std::min({ p[0], p[1], p[2] });
            const double saturation = top > 0.0 ? (top - bottom) / top : 0.0;
            score += weight * (0.1 + saturation);
            pSum += weight;
            pX += weight * (static_cast<double>(x) + 0.5);
            pY += weight * (static_cast<double>(y) + 0.5);
            pR += weight * p[0];
            pG += weight * p[1];
            pB += weight * p[2];
            ++pArea;
            const auto visit = [&](size_t j) {
                if (seen[j] == 0 && bright[j] >= threshold)
                {
                    seen[j] = 1;
                    stack.push_back(j);
                }
            };
            if (x > 0)
                visit(i - 1);
            if (x + 1 < w)
                visit(i + 1);
            if (y > 0)
                visit(i - w);
            if (y + 1 < h)
                visit(i + w);
        }
        if (score > bestScore)
        {
            bestScore = score;
            sum = pSum, sx = pX, sy = pY, sr = pR, sg = pG, sb = pB, area = pArea;
        }
    }
    spot.found = true;
    spot.x = static_cast<float>(sx / sum / static_cast<double>(w));
    spot.y = static_cast<float>(sy / sum / static_cast<double>(h));
    spot.r = static_cast<float>(std::sqrt(static_cast<double>(area) / 3.14159265358979) / static_cast<double>(w));
    const double top = std::max({ sr, sg, sb, 1e-9 });
    spot.red = static_cast<float>(sr / top);
    spot.green = static_cast<float>(sg / top);
    spot.blue = static_cast<float>(sb / top);
    return spot;
}

} // namespace lunarrig
