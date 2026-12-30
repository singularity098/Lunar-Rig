// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "PedalPaint.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

namespace {

constexpr float kShade = 0.95f; // how bright the layer's flat paint is

struct Colour {
    float r, g, b; // 0..255
};

Colour colourOf(ink::Rgb c) { return { static_cast<float>(c.r), static_cast<float>(c.g), static_cast<float>(c.b) }; }

// What a base paints with: the paint itself, the glyph printed on it, the ticks; in Dark only a faint light added to the
// dark paint
struct Paints {
    Colour paint, ink, tick;
    float add = 0.0f;
};

ink::Lch lchOf(uint32_t rgb)
{
    return ink::toLch({ static_cast<uint8_t>(rgb >> 16), static_cast<uint8_t>(rgb >> 8), static_cast<uint8_t>(rgb) });
}

constexpr float kWhiteCovering = 242.0f; // the white layer's flat covering

Paints paintsFor(ink::Base base, uint32_t led)
{
    const ink::Lch own = lchOf(led);
    const Colour tick { 31.0f, 31.0f, 36.0f };
    switch (base)
    {
    case ink::Base::Darker:
    case ink::Base::Dark:
        return { colourOf(ink::fromLch({ 0.62, 0.11, own.h })), {}, {}, 0.07f };
    case ink::Base::Normal:
        return { colourOf(ink::fromLch({ 0.50, std::min(own.c, 0.055), own.h })), colourOf(ink::fromLch({ 0.24, std::min(own.c, 0.05), own.h })),
                 { 200.0f, 202.0f, 208.0f } };
    case ink::Base::Light:
        return { colourOf(ink::fromLch({ 0.80, 0.045, own.h })), colourOf(ink::fromLch({ 0.48, std::min(own.c, 0.16), own.h })), tick };
    case ink::Base::Lighter:
        break;
    }
    return { { 242.0f, 242.0f, 243.0f }, colourOf(ink::fromLch({ std::min(own.l, 0.60), own.c, own.h })), tick };
}

uint8_t byte(float v) { return static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f)); }

} // namespace

bool paintPedal(RgbaImage& picture, const RgbaImage& layer, ink::Base base, uint32_t led)
{
    const size_t count = static_cast<size_t>(picture.width) * picture.height;
    if (count == 0 || layer.width != picture.width || layer.height != 2u * picture.height || picture.pixels.size() < count * 4
        || layer.pixels.size() < count * 8)
        return false;
    if (base == ink::Base::Darker)
        return true;
    const Paints paints = paintsFor(base, led);
    for (size_t i = 0; i < count; ++i)
    {
        const uint8_t* const top = &layer.pixels[4 * i];
        const uint8_t* const bottom = &layer.pixels[4 * (count + i)];
        if (top[3] == 0)
            continue;
        uint8_t* const out = &picture.pixels[4 * i];
        const float a = static_cast<float>(top[3]) / 255.0f;
        const float shade = static_cast<float>(top[0]) / (255.0f * kShade);
        // of the paint here, how much the glyph and the ticks have
        const float glyph = std::min(1.0f, static_cast<float>(bottom[0]) / (255.0f * a));
        const float tick = std::min(1.0f, static_cast<float>(bottom[3]) / (255.0f * a));
        if (paints.add > 0.0f)
        {
            const float k = a * (1.0f - glyph) * (1.0f - tick) * paints.add * std::min(shade, 1.1f);
            out[0] = byte(out[0] + k * paints.paint.r);
            out[1] = byte(out[1] + k * paints.paint.g);
            out[2] = byte(out[2] + k * paints.paint.b);
            continue;
        }
        const std::array<float, 3> paint { paints.paint.r, paints.paint.g, paints.paint.b };
        const std::array<float, 3> printed { paints.ink.r, paints.ink.g, paints.ink.b };
        const std::array<float, 3> dot { paints.tick.r, paints.tick.g, paints.tick.b };
        for (size_t c = 0; c < 3; ++c)
        {
            float v = paint[c] * shade * (1.0f - glyph) + printed[c] * std::min(shade, 1.0f) * glyph;
            v = std::min(255.0f, v * (1.0f - tick) + dot[c] * tick);
            out[c] = byte(static_cast<float>(out[c]) * (1.0f - a) + v * a);
        }
    }
    return true;
}

bool paintGear(RgbaImage& picture, const RgbaImage& layer, ink::Base base, uint32_t colour)
{
    const size_t count = static_cast<size_t>(picture.width) * picture.height;
    if (count == 0 || layer.width != picture.width || layer.height != picture.height || picture.pixels.size() < count * 4
        || layer.pixels.size() < count * 4)
        return false;
    if (base == ink::Base::Darker || base == ink::Base::Dark)
        return true;
    std::array<float, 3> tint { 1.0f, 1.0f, 1.0f };
    if (base != ink::Base::Lighter)
    {
        const ink::Lch own = lchOf(colour);
        const Colour paint = colourOf(ink::fromLch({ base == ink::Base::Normal ? 0.50 : 0.80, std::min(own.c, 0.045), own.h }));
        tint = { paint.r / kWhiteCovering, paint.g / kWhiteCovering, paint.b / kWhiteCovering };
    }
    for (size_t i = 0; i < count; ++i)
    {
        const uint8_t* const white = &layer.pixels[4 * i];
        if (white[3] == 0)
            continue;
        uint8_t* const out = &picture.pixels[4 * i];
        const float a = static_cast<float>(white[3]) / 255.0f;
        for (size_t c = 0; c < 3; ++c)
            out[c] = byte(static_cast<float>(out[c]) * (1.0f - a) + static_cast<float>(white[0]) * tint[c] * a);
    }
    return true;
}

} // namespace lunarrig
