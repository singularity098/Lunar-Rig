// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunarrig::ink {

// How the highlight is painted: one colour, or 2-3 colours spread across the window (Smooth runs them left to right,
// Splotch in soft blobs)
enum class Mode : int { Solid = 0, Smooth = 1, Splotch = 2 };

struct Rgb
{
    uint8_t r = 0, g = 0, b = 0;

    bool operator==(const Rgb&) const = default;
};

// A theme (owner, 2026-11-08): a fixed look picked by name in Settings. Glacier is the default
// (owner, 2026-12-23; Iris, Lunar Rig's first look, was before); the others came from Kaia (the owner's drum sampler), all but
// its Default.
struct Theme
{
    std::string_view name;
    Mode mode = Mode::Splotch;
    std::vector<Rgb> colors;  // the highlight paint: outlines, fills, knobs, the logo's sliver (2 or 3)
    Rgb accent;               // the highlight where the paint can't go (text)
    Rgb text, textDim;
    uint32_t glowA = 0;       // faint glows over the background, top right and bottom left (0xAARRGGBB; 0 for none)
    uint32_t glowB = 0;
    // The logo's own colours, when the theme gives it some (Glacier; owner, 2026-12-09: "a lot more blue";
    // 2026-12-10: the wordmark white, the mark a paler blue): the wordmark and the moon's sliver; otherwise
    // the wordmark is white and the sliver takes the paint (Iris: the logo's own gradient)
    bool logoTint = false;
    Rgb logoText {}, logoMark {};
    // In the Dark, Normal, Light and Lighter bases (Look): the window's hue (OKLCH degrees; below 0 the two bases' own blue, Glacier's), and
    // the paint and accent, clearer on Dark's tinted glass (a little paler still in Normal) and deep on Light's pale
    double hue = -1.0;
    std::vector<Rgb> darkColors, lightColors;
    Rgb darkAccent {}, lightAccent {};
};

// How dark the window is (owner, 2026-12-28), picked beside the theme: Darker, the look Lunar Rig always had; Dark, a
// charcoal tinted in the theme's hue; Normal (owner, 2026-12-30), half way between Dark and Light, with light text; Light, a
// soft pale tone with dark text; Lighter, paler. Every theme comes in all five. The numbers are only this session's: what's
// saved is the names.
enum class Base : int { Darker = 0, Dark = 1, Normal = 2, Light = 3, Lighter = 4 };
// Their names, as Settings shows and stores them (Settings::themeBase): never rename one
inline constexpr std::array<std::string_view, 5> kBaseNames = { "Darker", "Dark", "Normal", "Light", "Lighter" };
// The base called `name`, or Darker for an unknown name
Base baseNamed(std::string_view name);

// A theme in a base: what the window is drawn from
struct Look
{
    Base base = Base::Darker;
    Mode mode = Mode::Splotch;
    std::vector<Rgb> colors;
    Rgb accent, text, textDim;
    // All but Darker: the background's colours from top to bottom, the glass of bars, panels and tiles over it, and
    // the hairlines round them (Darker: black glass and white lines over the background image as it is)
    Rgb from {}, to {}, glass {}, line {};
};
Look lookOf(const Theme& theme, Base base);
// Turns the window's background image (RGBA pixels) into another base's: its lights and darks as faint gray smoke, under
// the look's two colours running down it, a little to the right
void tintBackground(std::vector<uint8_t>& rgba, int width, int height, const Look& look);

// OKLCH: lightness 0..1, chroma, hue in degrees; to give a colour another hue at the same lightness
struct Lch
{
    double l = 0.0, c = 0.0, h = 0.0;
};
Lch toLch(Rgb color);
Rgb fromLch(Lch lch);

// The themes Settings offers, in the order they're shown; the first is the default. Their names are stored in
// the settings: never rename one.
const std::vector<Theme>& themes();
// The theme called `name`, or the default (Glacier) for an unknown name
const Theme& themeNamed(std::string_view name);

// The smallest relative luminance a colour may have (WCAG-style, 0..1): about 3:1 against the window's darkest
// background, so every colour reads as light. Colours below it are lifted toward white (lighten()).
constexpr double kMinLuminance = 0.12;

double relativeLuminance(Rgb color);
bool isLightEnough(Rgb color);
// The colour, or the nearest one toward white that is light enough
Rgb lighten(Rgb color);

// "#rrggbb" (the leading # is optional in the input)
std::string toHex(Rgb color);
std::optional<Rgb> parseHex(std::string_view text);

// Hue in degrees (0..360, red at 0), saturation and value (brightness) 0..1: the colour wheel's coordinates
struct Hsv
{
    double h = 0.0, s = 0.0, v = 1.0;
};
Hsv toHsv(Rgb color);
Rgb fromHsv(Hsv hsv);

// A plain-English name for a colour, shown as the picker moves: "pale indigo", "deep teal", "light grey"
std::string colorName(Rgb color);

// The texture the paint is drawn from: kTextureWidth x kTextureHeight RGBA pixels, stretched over the window.
// Smooth runs the colours left to right, slightly tilted; Splotch fills the window with soft, almost random blobs
// of them (fixed noise, so it looks the same every time). Solid is one colour.
constexpr int kTextureWidth = 128;
constexpr int kTextureHeight = 80;
std::vector<uint8_t> makeTexture(Mode mode, const std::vector<Rgb>& colors);

// The colour at t (0..1) along the colours, evenly spaced
Rgb sample(const std::vector<Rgb>& colors, double t);

} // namespace lunarrig::ink
