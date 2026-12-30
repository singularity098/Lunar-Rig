// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/Ink.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace lunarrig::ink {

const std::vector<Theme>& themes()
{
    using M = Mode;
    // name, style, the paint's colours, accent, text, dim text, glows (top right, bottom left), the logo's
    // own colours (wordmark, ring) if any; then for the other bases the hue, the paint in each, the accent in each
    static const std::vector<Theme> list = {
        // the default (owner, 2026-12-23, and from 2026-12-09 to 10); the owner's (2026-12-09; owner, 2026-12-10: its blue clearer, the wordmark white again, the circle a
        // paler blue; 2026-12-21: its palest blues bluer, they read as white), Kaia's colours otherwise
        { "Glacier", M::Splotch, { { 0xbc, 0xdc, 0xff }, { 0x92, 0xc2, 0xff }, { 0x6e, 0xa8, 0xf4 } },
          { 0x92, 0xc2, 0xff }, { 0xe6, 0xee, 0xf7 }, { 0x87, 0x96, 0xa8 }, 0x0faad2ff, 0x08ffffff, true,
          { 0xff, 0xff, 0xff }, { 0x6c, 0xb0, 0xff },
          -1.0, { { 0x92, 0xc2, 0xff } },
          { { 0x0f, 0x65, 0xc4 } }, { 0x92, 0xc2, 0xff }, { 0x0f, 0x65, 0xc4 } },
        // Lunar Rig's first look (the default until 2026-12-23): the owner's colours (2026-10-30), Splotchy; the text and
        // accent as they've always been
        { "Iris", M::Splotch, { { 0x72, 0x78, 0xfe }, { 0xc6, 0x88, 0xd6 }, { 0xa8, 0x5e, 0xea } },
          { 0xff, 0xff, 0xff }, { 0xe6, 0xe6, 0xea }, { 0x8a, 0x8a, 0x94 }, 0, 0, false, {}, {},
          292.0, { { 0x8a, 0x8f, 0xfe }, { 0xc6, 0x88, 0xd6 }, { 0xb2, 0x72, 0xee } },
          { { 0x4a, 0x4f, 0xe0 }, { 0xa0, 0x44, 0x9a }, { 0x7a, 0x2e, 0xd6 } }, { 0xff, 0xff, 0xff }, { 0x5a, 0x35, 0xc8 } },
        // Kaia's themes (its inkA, inkB, inkC; colours too dark for the window are lifted when drawn, ink::lighten()). Ember,
        // Synthwave, Gold Leaf, Graphite and Oxide went when the bases came (owner, 2026-12-28); settings that name one
        // get the default
        { "Abyss", M::Splotch, { { 0x7f, 0xf5, 0xe0 }, { 0x2e, 0xc8, 0xe8 }, { 0x3a, 0x7b, 0xff } },
          { 0x7f, 0xf5, 0xe0 }, { 0xd8, 0xea, 0xf0 }, { 0x7f, 0x99, 0xa5 }, 0x1200c8dc, 0x0f285aff, false, {}, {},
          212.0, { { 0x7f, 0xf5, 0xe0 }, { 0x3f, 0xd0, 0xea }, { 0x5b, 0x95, 0xff } },
          { { 0x0a, 0x8a, 0x8f }, { 0x0a, 0x76, 0xa8 }, { 0x24, 0x56, 0xd6 } }, { 0x7f, 0xf5, 0xe0 }, { 0x08, 0x6b, 0x80 } },
        { "Phosphor", M::Splotch, { { 0xb8, 0xff, 0xc8 }, { 0x4d, 0xff, 0x88 }, { 0x22, 0xd3, 0x6a } },
          { 0xb8, 0xff, 0xc8 }, { 0x9c, 0xf0, 0xb0 }, { 0x5f, 0x9c, 0x6c }, 0x123cff78, 0, false, {}, {},
          150.0, { { 0xb8, 0xff, 0xc8 }, { 0x4d, 0xff, 0x88 }, { 0x22, 0xd3, 0x6a } },
          { { 0x1a, 0x8a, 0x42 }, { 0x0f, 0x72, 0x36 }, { 0x0a, 0x80, 0x60 } }, { 0xb8, 0xff, 0xc8 }, { 0x0f, 0x72, 0x36 } },
        { "Aurora", M::Splotch, { { 0x8d, 0xff, 0xc3 }, { 0x2f, 0xd6, 0xc3 }, { 0x9a, 0x6b, 0xff } },
          { 0x8d, 0xff, 0xc3 }, { 0xdc, 0xef, 0xe8 }, { 0x82, 0x98, 0x8f }, 0x123cffaa, 0x14965aff, false, {}, {},
          178.0, { { 0x8d, 0xff, 0xc3 }, { 0x3f, 0xdc, 0xcb }, { 0xab, 0x85, 0xff } },
          { { 0x0a, 0x8a, 0x66 }, { 0x0a, 0x82, 0x90 }, { 0x6a, 0x3b, 0xd6 } }, { 0x8d, 0xff, 0xc3 }, { 0x08, 0x70, 0x5a } },
        { "Blood Moon", M::Splotch, { { 0xff, 0x9a, 0xa4 }, { 0xe0, 0x26, 0x3f }, { 0xa3, 0x12, 0x3a } },
          { 0xff, 0x9a, 0xa4 }, { 0xee, 0xdc, 0xde }, { 0x9b, 0x82, 0x85 }, 0x1ac81428, 0x0f780028, false, {}, {},
          12.0, { { 0xff, 0x9a, 0xa4 }, { 0xf2, 0x4a, 0x60 }, { 0xdc, 0x44, 0x78 } },
          { { 0xd0, 0x26, 0x3f }, { 0xa3, 0x12, 0x3a }, { 0xb8, 0x24, 0x6a } }, { 0xff, 0x9a, 0xa4 }, { 0xb0, 0x18, 0x2f } },
    };
    return list;
}

const Theme& themeNamed(std::string_view name)
{
    for (const Theme& theme : themes())
        if (theme.name == name)
            return theme;
    return themes().front();
}

namespace {

double linear(uint8_t channel)
{
    const double c = channel / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

// A small hash of an integer lattice point, in 0..1
double lattice(int x, int y)
{
    uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xffffffu) / 16777215.0;
}

// Smooth value noise over the plane, in 0..1
double valueNoise(double x, double y)
{
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    double fx = x - x0, fy = y - y0;
    fx = fx * fx * (3.0 - 2.0 * fx);
    fy = fy * fy * (3.0 - 2.0 * fy);
    const double top = lattice(x0, y0) + (lattice(x0 + 1, y0) - lattice(x0, y0)) * fx;
    const double bottom = lattice(x0, y0 + 1) + (lattice(x0 + 1, y0 + 1) - lattice(x0, y0 + 1)) * fx;
    return top + (bottom - top) * fy;
}

} // namespace

double relativeLuminance(Rgb color)
{
    return 0.2126 * linear(color.r) + 0.7152 * linear(color.g) + 0.0722 * linear(color.b);
}

bool isLightEnough(Rgb color)
{
    return relativeLuminance(color) >= kMinLuminance;
}

Rgb lighten(Rgb color)
{
    if (isLightEnough(color))
        return color;
    // Mixing toward white only ever raises the luminance, so bisect the mix amount
    auto mix = [&color](double t) {
        auto channel = [t](uint8_t c) { return static_cast<uint8_t>(std::lround(c + (255.0 - c) * t)); };
        return Rgb { channel(color.r), channel(color.g), channel(color.b) };
    };
    double low = 0.0, high = 1.0;
    for (int i = 0; i < 24; ++i)
    {
        const double middle = (low + high) / 2.0;
        if (isLightEnough(mix(middle)))
            high = middle;
        else
            low = middle;
    }
    return mix(high);
}

Lch toLch(Rgb color)
{
    const double r = linear(color.r), g = linear(color.g), b = linear(color.b);
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double a = 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s;
    const double bb = 0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s;
    return { 0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s, std::hypot(a, bb),
             std::atan2(bb, a) * 180.0 / 3.14159265358979 };
}

Rgb fromLch(Lch lch)
{
    const double h = lch.h * 3.14159265358979 / 180.0;
    const double a = lch.c * std::cos(h), b = lch.c * std::sin(h);
    const double l = std::pow(lch.l + 0.3963377774 * a + 0.2158037573 * b, 3.0);
    const double m = std::pow(lch.l - 0.1055613458 * a - 0.0638541728 * b, 3.0);
    const double s = std::pow(lch.l - 0.0894841775 * a - 1.291485548 * b, 3.0);
    const auto channel = [](double v) {
        v = v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055;
        return static_cast<uint8_t>(std::lround(255.0 * std::clamp(v, 0.0, 1.0)));
    };
    return { channel(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s),
             channel(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
             channel(-0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s) };
}

Base baseNamed(std::string_view name)
{
    for (size_t i = 0; i < kBaseNames.size(); ++i)
        if (kBaseNames[i] == name)
            return static_cast<Base>(i);
    return Base::Darker;
}

Look lookOf(const Theme& theme, Base base)
{
    Look look { base, theme.mode, theme.colors, theme.accent, theme.text, theme.textDim };
    if (base == Base::Darker)
        return look;
    // The mock-ups the owner picked (Light added between them, 2026-12-28), in Glacier's blue: from, to, glass, lines, text, dim text. Another theme keeps
    // their lightness and takes its own hue. Dark has 55% of its mock-up's colour in its surfaces (owner, 2026-12-28:
    // "closer to a colored charcoal"), and the text about half that much less.
    constexpr Rgb kDark[] = { { 0x28, 0x52, 0x7f }, { 0x0d, 0x1f, 0x36 }, { 0x04, 0x0d, 0x18 },
                              { 0x8f, 0xc0, 0xf5 }, { 0xe9, 0xf2, 0xfc }, { 0x92, 0xab, 0xc6 } };
    // Normal, between Dark's and Light's: light enough to be a colour of its own, dark enough for light text
    constexpr Rgb kNormal[] = { { 0x57, 0x74, 0x92 }, { 0x3b, 0x54, 0x6e }, { 0x28, 0x3b, 0x50 },
                                { 0xb4, 0xd3, 0xf4 }, { 0xf6, 0xfa, 0xff }, { 0xc6, 0xd6, 0xe7 } };
    constexpr Rgb kMid[] = { { 0xa6, 0xc5, 0xe4 }, { 0x82, 0xa6, 0xcc }, { 0xdc, 0xec, 0xfc },
                             { 0x16, 0x3f, 0x68 }, { 0x03, 0x10, 0x1f }, { 0x17, 0x2f, 0x4a } };
    constexpr Rgb kLighter[] = { { 0xd3, 0xe8, 0xfd }, { 0xa6, 0xcf, 0xf5 }, { 0xff, 0xff, 0xff },
                               { 0x2b, 0x62, 0x99 }, { 0x0f, 0x2c, 0x49 }, { 0x47, 0x68, 0x87 } };
    constexpr double kSofter = 0.55;
    const bool light = base == Base::Light || base == Base::Lighter;
    Rgb* const into[] = { &look.from, &look.to, &look.glass, &look.line, &look.text, &look.textDim };
    for (int i = 0; i < 6; ++i)
    {
        Lch lch = toLch(base == Base::Normal ? kNormal[i] : base == Base::Light ? kMid[i] : base == Base::Lighter ? kLighter[i] : kDark[i]);
        if (base == Base::Dark)
            lch.c *= i < 3 ? kSofter : i == 3 ? 1.0 : (1.0 + kSofter) / 2.0;
        if (theme.hue >= 0.0)
            lch.h = theme.hue;
        *into[i] = fromLch(lch);
    }
    look.colors = light ? theme.lightColors : theme.darkColors;
    look.accent = light ? theme.lightAccent : theme.darkAccent;
    // nearer the middle a colour has less to stand out from: Light's deep ones are deeper still, Normal's clear ones paler
    if (base == Base::Light || base == Base::Normal)
    {
        const auto further = [base](Rgb c) {
            Lch lch = toLch(c);
            if (base == Base::Light)
                lch.l -= 0.09;
            else
                lch.l = std::max(std::min(lch.l + 0.06, 0.93), 0.78);
            return fromLch(lch);
        };
        for (Rgb& c : look.colors)
            c = further(c);
        look.accent = further(look.accent);
    }
    if (look.colors.size() < 2)
        look.mode = Mode::Solid;
    return look;
}

void tintBackground(std::vector<uint8_t>& rgba, int width, int height, const Look& look)
{
    const size_t count = static_cast<size_t>(std::max(width, 0)) * static_cast<size_t>(std::max(height, 0));
    if (count == 0 || rgba.size() < count * 4)
        return;
    const auto gray = [&](size_t i) {
        return (299 * rgba[4 * i] + 587 * rgba[4 * i + 1] + 114 * rgba[4 * i + 2]) / 1000;
    };
    // the image is very dark: what it has between its darkest hundredth and its brightest few pixels is stretched
    std::array<size_t, 256> histogram {};
    for (size_t i = 0; i < count; ++i)
        ++histogram[static_cast<size_t>(gray(i))];
    const auto percentile = [&](double share) {
        size_t seen = 0;
        for (size_t v = 0; v < histogram.size(); ++v)
            if (seen += histogram[v]; static_cast<double>(seen) >= share * static_cast<double>(count))
                return static_cast<double>(v);
        return 255.0;
    };
    const double low = percentile(0.01), high = std::max(percentile(0.997), low + 1.0);
    std::array<double, 256> smoke {};
    for (size_t v = 0; v < smoke.size(); ++v)
    {
        const double t = std::clamp((static_cast<double>(v) - low) / (high - low), 0.0, 1.0);
        smoke[v] = (90.0 + 165.0 * std::pow(t, 0.8)) / 255.0;
        if (look.base == Base::Lighter) // half as much of it
            smoke[v] += (1.0 - smoke[v]) * 0.533;
        else if (look.base == Base::Light || look.base == Base::Normal)
            smoke[v] += (1.0 - smoke[v]) * 0.45;
    }
    const double dx = std::sin(160.0 * 3.14159265358979 / 180.0), dy = -std::cos(160.0 * 3.14159265358979 / 180.0);
    const double length = width * std::fabs(dx) + height * std::fabs(dy);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
            const double t = std::clamp(((x - width / 2.0) * dx + (y - height / 2.0) * dy) / length + 0.5, 0.0, 1.0);
            const double k = smoke[static_cast<size_t>(gray(i))];
            // a little noise, the same every time, or so slow a gradient shows its steps
            const double dither = lattice(x, y) - 0.5;
            const auto channel = [&](uint8_t a, uint8_t b) {
                return static_cast<uint8_t>(std::lround(std::clamp((a + (b - a) * t) * k + dither, 0.0, 255.0)));
            };
            rgba[4 * i] = channel(look.from.r, look.to.r);
            rgba[4 * i + 1] = channel(look.from.g, look.to.g);
            rgba[4 * i + 2] = channel(look.from.b, look.to.b);
            rgba[4 * i + 3] = 255;
        }
}

std::string toHex(Rgb color)
{
    char text[8];
    std::snprintf(text, sizeof(text), "#%02x%02x%02x", color.r, color.g, color.b);
    return text;
}

std::optional<Rgb> parseHex(std::string_view text)
{
    if (!text.empty() && text.front() == '#')
        text.remove_prefix(1);
    if (text.size() != 6)
        return std::nullopt;
    unsigned value = 0;
    for (const char c : text)
    {
        value <<= 4;
        if (c >= '0' && c <= '9')
            value |= static_cast<unsigned>(c - '0');
        else if (c >= 'a' && c <= 'f')
            value |= static_cast<unsigned>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F')
            value |= static_cast<unsigned>(c - 'A' + 10);
        else
            return std::nullopt;
    }
    return Rgb { static_cast<uint8_t>(value >> 16), static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value) };
}

Rgb sample(const std::vector<Rgb>& colors, double t)
{
    if (colors.empty())
        return Rgb { 255, 255, 255 };
    if (colors.size() == 1)
        return colors.front();
    const double position = std::clamp(t, 0.0, 1.0) * static_cast<double>(colors.size() - 1);
    const size_t index = std::min(static_cast<size_t>(position), colors.size() - 2);
    const double f = position - static_cast<double>(index);
    const Rgb& a = colors[index];
    const Rgb& b = colors[index + 1];
    auto channel = [f](uint8_t x, uint8_t y) { return static_cast<uint8_t>(std::lround(x + (y - x) * f)); };
    return Rgb { channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b) };
}

Hsv toHsv(Rgb color)
{
    const double r = color.r / 255.0, g = color.g / 255.0, b = color.b / 255.0;
    const double high = std::max({ r, g, b }), low = std::min({ r, g, b }), span = high - low;
    Hsv hsv { 0.0, high > 0.0 ? span / high : 0.0, high };
    if (span > 0.0)
    {
        if (high == r)
            hsv.h = 60.0 * std::fmod((g - b) / span + 6.0, 6.0);
        else if (high == g)
            hsv.h = 60.0 * ((b - r) / span + 2.0);
        else
            hsv.h = 60.0 * ((r - g) / span + 4.0);
    }
    return hsv;
}

Rgb fromHsv(Hsv hsv)
{
    // a drag's maths never gives NaN or infinity, but they'd make the conversion to int below undefined
    if (!std::isfinite(hsv.h))
        hsv.h = 0.0;
    if (std::isnan(hsv.s))
        hsv.s = 0.0;
    if (std::isnan(hsv.v))
        hsv.v = 0.0;
    const double h = std::fmod(std::fmod(hsv.h, 360.0) + 360.0, 360.0) / 60.0;
    const double s = std::clamp(hsv.s, 0.0, 1.0), v = std::clamp(hsv.v, 0.0, 1.0);
    const double c = v * s, x = c * (1.0 - std::fabs(std::fmod(h, 2.0) - 1.0)), m = v - c;
    double r = 0.0, g = 0.0, b = 0.0;
    switch (static_cast<int>(h))
    {
    case 0: r = c, g = x; break;
    case 1: r = x, g = c; break;
    case 2: g = c, b = x; break;
    case 3: g = x, b = c; break;
    case 4: r = x, b = c; break;
    default: r = c, b = x; break;
    }
    auto channel = [m](double value) { return static_cast<uint8_t>(std::lround((value + m) * 255.0)); };
    return Rgb { channel(r), channel(g), channel(b) };
}

std::string colorName(Rgb color)
{
    const Hsv hsv = toHsv(color);
    // greys first: too little colour to name a hue
    if (hsv.s < 0.1 || (hsv.s < 0.18 && hsv.v < 0.3))
    {
        if (hsv.v > 0.94)
            return "white";
        if (hsv.v > 0.75)
            return "light grey";
        if (hsv.v > 0.45)
            return "grey";
        if (hsv.v > 0.18)
            return "dark grey";
        return "black";
    }
    // hues by where they start, in degrees
    static constexpr std::pair<double, const char*> hues[] = {
        { 0, "red" },        { 10, "scarlet" },  { 20, "orange" },     { 38, "amber" },  { 48, "yellow" },
        { 64, "chartreuse" }, { 85, "green" },   { 140, "emerald" },   { 160, "teal" },  { 175, "cyan" },
        { 195, "azure" },    { 215, "blue" },    { 235, "indigo" },    { 255, "violet" }, { 275, "purple" },
        { 290, "magenta" },  { 315, "rose" },    { 345, "red" },
    };
    std::string hue = "red";
    for (const auto& [start, name] : hues)
        if (hsv.h >= start)
            hue = name;
    // dark oranges are browns, dark yellows olives: they take no "deep"
    const bool earthy = (hue == "orange" || hue == "amber" || hue == "scarlet") ? hsv.v < 0.6
                        : (hue == "yellow" || hue == "chartreuse")             ? hsv.v < 0.6
                                                                               : false;
    if (earthy)
        hue = hue == "yellow" || hue == "chartreuse" ? "olive" : "brown";
    // and pale oranges are peach
    if ((hue == "orange" || hue == "scarlet") && hsv.v > 0.8 && hsv.s < 0.6)
        return hsv.s < 0.35 ? "pale peach" : "peach";

    std::string shade;
    if (hsv.v < 0.35)
        shade = "dark";
    else if (hsv.v < 0.6 && !earthy)
        shade = hsv.s > 0.5 ? "deep" : "dusky";
    else if (hsv.v > 0.8 && hsv.s < 0.35)
        shade = "pale";
    else if (hsv.v > 0.8 && hsv.s < 0.6)
        shade = "light";
    else if (hsv.s < 0.35)
        shade = "muted";
    else if (hsv.s > 0.85 && hsv.v > 0.85)
        shade = "vivid";
    return shade.empty() ? hue : shade + " " + hue;
}

std::vector<uint8_t> makeTexture(Mode mode, const std::vector<Rgb>& colors)
{
    std::vector<double> field(static_cast<size_t>(kTextureWidth) * kTextureHeight, 0.0);
    for (int y = 0; y < kTextureHeight; ++y)
    {
        for (int x = 0; x < kTextureWidth; ++x)
        {
            const double u = (x + 0.5) / kTextureWidth, v = (y + 0.5) / kTextureHeight;
            double t = u * 0.9 + v * 0.1;
            if (mode == Mode::Splotch)
            {
                // Two octaves of value noise, fixed; the field is stretched to the full range below
                t = 0.65 * valueNoise(u * 3.0, v * 2.0) + 0.35 * valueNoise(u * 6.0 + 17.0, v * 4.0 + 5.0);
            }
            field[static_cast<size_t>(y) * kTextureWidth + x] = t;
        }
    }
    if (mode == Mode::Splotch)
    {
        const auto [low, high] = std::minmax_element(field.begin(), field.end());
        const double low_value = *low, span = std::max(*high - *low, 1e-9);
        for (double& t : field)
            t = (t - low_value) / span;
    }

    std::vector<uint8_t> pixels(field.size() * 4);
    for (size_t i = 0; i < field.size(); ++i)
    {
        const Rgb color = sample(colors, field[i]);
        pixels[i * 4 + 0] = color.r;
        pixels[i * 4 + 1] = color.g;
        pixels[i * 4 + 2] = color.b;
        pixels[i * 4 + 3] = 255;
    }
    return pixels;
}

} // namespace lunarrig::ink
