// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/PedalSchemes.hpp"

#include "state/Ink.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace xythos::pedals {

namespace {

struct Hls
{
    double h = 0.0, l = 0.0, s = 0.0; // hue 0..1, lightness and saturation 0..1
};

double channel(uint32_t rgb, int shift) { return ((rgb >> shift) & 0xffu) / 255.0; }

Hls toHls(uint32_t rgb)
{
    const double r = channel(rgb, 16), g = channel(rgb, 8), b = channel(rgb, 0);
    const double hi = std::max({ r, g, b }), lo = std::min({ r, g, b });
    Hls out;
    out.l = (hi + lo) / 2.0;
    if (hi - lo < 1e-9)
        return out;
    const double d = hi - lo;
    out.s = out.l > 0.5 ? d / (2.0 - hi - lo) : d / (hi + lo);
    if (hi == r)
        out.h = (g - b) / d + (g < b ? 6.0 : 0.0);
    else if (hi == g)
        out.h = (b - r) / d + 2.0;
    else
        out.h = (r - g) / d + 4.0;
    out.h /= 6.0;
    return out;
}

double hueChannel(double p, double q, double t)
{
    t -= std::floor(t);
    if (t < 1.0 / 6.0)
        return p + (q - p) * 6.0 * t;
    if (t < 0.5)
        return q;
    if (t < 2.0 / 3.0)
        return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    return p;
}

uint32_t fromHls(Hls c)
{
    c.l = std::clamp(c.l, 0.0, 1.0);
    c.s = std::clamp(c.s, 0.0, 1.0);
    double r = c.l, g = c.l, b = c.l;
    if (c.s > 0.0)
    {
        const double q = c.l < 0.5 ? c.l * (1.0 + c.s) : c.l + c.s - c.l * c.s;
        const double p = 2.0 * c.l - q;
        r = hueChannel(p, q, c.h + 1.0 / 3.0);
        g = hueChannel(p, q, c.h);
        b = hueChannel(p, q, c.h - 1.0 / 3.0);
    }
    const auto byte = [](double v) { return static_cast<uint32_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); };
    return byte(r) << 16 | byte(g) << 8 | byte(b);
}

uint32_t pack(ink::Rgb c) { return uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b; }

// How coloured a colour looks (0 grey .. 1 pure)
double chroma(uint32_t rgb)
{
    const Hls c = toHls(rgb);
    return c.s * (1.0 - std::fabs(2.0 * c.l - 1.0));
}

// The same hue at lightness l, its saturation no more than maxS
uint32_t shade(uint32_t rgb, double l, double maxS)
{
    Hls c = toHls(rgb);
    c.l = l;
    c.s = std::min(c.s, maxS);
    return fromHls(c);
}

// A quiet tone of the paint for its graphics: lighter on a dark paint, darker on a light one
uint32_t toneOf(uint32_t paint)
{
    Hls c = toHls(paint);
    c.l = c.l > 0.5 ? c.l - 0.26 : c.l + 0.22;
    c.s = std::min(1.0, c.s * 1.1);
    return fromHls(c);
}


// A colour as an LED: its hue, saturated and bright (a grey's is white)
uint32_t asLed(uint32_t rgb)
{
    if (chroma(rgb) < 0.06)
        return 0xffffffu;
    Hls c = toHls(rgb);
    c.s = 1.0;
    c.l = 0.56;
    return fromHls(c);
}

// The colour each group reads as in Blackout: drives red, dynamics silver, EQ yellow, modulation blue, reverb teal,
// delay amber, pitch violet, synths green, filters pink
constexpr std::array<uint32_t, kGroups> kGroupInk { 0xe8392au, 0xd8d8dcu, 0xf0d040u, 0x4aa8ffu, 0x3ad0c8u,
                                                    0xf0a020u, 0xc86affu, 0x8aff5au, 0xff5ab4u };

constexpr std::array<uint32_t, 5> kNeon { 0xff3aa8u, 0xff6a1au, 0x3af0ffu, 0xb85affu, 0x9aff2au };

constexpr std::array<uint32_t, 9> kMono { 0x101010u, 0x2a2a2cu, 0xe8e8e6u, 0x8a8c90u, 0x1a1a1cu,
                                          0x3a3a3cu, 0xc8ccd0u, 0xf0f0eeu, 0x5a5c60u };

Colours blackout(int group, uint32_t seed)
{
    constexpr std::array<uint32_t, 5> paints { 0x0c0c0du, 0x0a0a0au, 0x111113u, 0x0b0b0eu, 0x0e0d0cu };
    const uint32_t ink = kGroupInk[static_cast<size_t>(group)];
    return { paints[seed % paints.size()], ink, shade(ink, 0.3, 0.6), asLed(ink) };
}

Colours neonNoir(int group, uint32_t seed)
{
    const uint32_t neon = kNeon[(static_cast<uint32_t>(group) * 2u + seed) % kNeon.size()];
    return { shade(neon, 0.05, 0.5), neon, neon, asLed(neon) };
}

double contrast(uint32_t a, uint32_t b)
{
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// The lettering on a paint: whichever of the light and the dark one stands out more
uint32_t inkOn(uint32_t paint, uint32_t light, uint32_t dark)
{
    return contrast(light, paint) >= contrast(dark, paint) ? light : dark;
}

constexpr uint32_t kGlyphBlack = 0x141414u;

Colours monoRed(int group, uint32_t seed)
{
    const uint32_t paint = kMono[(static_cast<uint32_t>(group) * 4u + seed * 7u) % kMono.size()];
    constexpr uint32_t red = 0xe01a1au;
    const uint32_t plain = inkOn(paint, 0xe8e8e8u, 0x101010u);
    // red lettering where it reads (on black or white), else plain
    const uint32_t ink = seed % 2 == 0 && contrast(red, paint) >= 3.0 ? red : plain;
    return { paint, ink, red, 0xff2a1au };
}

// A theme's scheme: its colours as paints in four depths (deep, dark, mid, pale), picked by what the pedal does and
// its number; the theme's text on dark paints; a tone of the paint for the glyph; LEDs in the theme's hues
Colours themed(const ink::Theme& theme, int group, uint32_t seed)
{
    std::vector<uint32_t> hues;
    for (const ink::Rgb& c : theme.colors)
        if (chroma(pack(c)) >= 0.08)
            hues.push_back(pack(c));
    if (theme.logoTint && chroma(pack(theme.logoMark)) >= 0.08)
        hues.push_back(pack(theme.logoMark));
    constexpr std::array<double, 4> depths { 0.14, 0.26, 0.40, 0.68 };
    const uint32_t g = static_cast<uint32_t>(group);
    const double depth = depths[(g * 3u + seed) % depths.size()];
    uint32_t paint = 0, led = 0xffffffu;
    if (hues.empty())
    {
        // a theme without colour (Graphite): greys, white LEDs
        constexpr std::array<double, 4> greys { 0.08, 0.18, 0.34, 0.72 };
        const uint8_t v = static_cast<uint8_t>(std::lround(greys[(g * 3u + seed) % greys.size()] * 255.0));
        paint = uint32_t(v) << 16 | uint32_t(v) << 8 | v;
    }
    else
    {
        const uint32_t hue = hues[(g + seed) % hues.size()];
        paint = shade(hue, depth, depth > 0.6 ? 0.5 : 0.62);
        led = asLed(hues[(g + seed + 1u) % hues.size()]);
    }
    const uint32_t light = pack(theme.text);
    return { paint, inkOn(paint, light, 0x16181eu), toneOf(paint), led };
}

} // namespace

double luminance(uint32_t rgb)
{
    const auto lin = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(channel(rgb, 16)) + 0.7152 * lin(channel(rgb, 8)) + 0.0722 * lin(channel(rgb, 0));
}

const std::vector<std::string>& schemeNames()
{
    static const std::vector<std::string> names = [] {
        std::vector<std::string> out { std::string(kMatchTheme), std::string(kOriginal), std::string(kBlackout),
                                       std::string(kNeonNoir), std::string(kMonoRed) };
        for (const ink::Theme& theme : ink::themes())
            out.emplace_back(theme.name);
        return out;
    }();
    return names;
}

std::string resolveScheme(std::string_view setting, std::string_view theme)
{
    const std::vector<std::string>& names = schemeNames();
    if (setting != kMatchTheme && std::find(names.begin(), names.end(), setting) != names.end())
        return std::string(setting);
    return std::string(ink::themeNamed(theme).name);
}

Colours schemeColours(std::string_view scheme, int group, uint32_t seed)
{
    group = std::clamp(group, 0, kGroups - 1);
    Colours c;
    if (scheme == kBlackout)
        c = blackout(group, seed);
    else if (scheme == kNeonNoir)
        return neonNoir(group, seed); // neon glyphs on black
    else if (scheme == kMonoRed)
        c = monoRed(group, seed);
    else
        c = themed(ink::themeNamed(scheme), group, seed);
    // the glyph is black (owner, 2026-12-10: "I would favor the color black for the decal"), unless the paint is
    // too dark for it to show; then the scheme's own
    if (contrast(kGlyphBlack, c.paint) >= 2.2)
        c.art = kGlyphBlack;
    return c;
}

} // namespace xythos::pedals
