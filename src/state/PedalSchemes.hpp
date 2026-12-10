// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xythos::pedals {

// The pedals' colour schemes (owner, 2026-12-10): the rendered pedals (resources/pedals/rpedal-<n>) come with
// recolourable layers (resources/pedals/layers/; tools/blender/render_lineup.py), so the plugin paints them in any
// colours when it loads them (src/ui/PedalTint.*). A scheme says what colours each pedal gets. Settings::pedalScheme
// picks one by name: Match theme (the default: the scheme of the app's theme), Original (the colours each was
// designed in), Blackout, Neon Noir, Monochrome + Red, or one of the themes' schemes picked on its own. The names are
// stored in the settings: never rename one.
inline constexpr std::string_view kMatchTheme = "Match theme";
inline constexpr std::string_view kOriginal = "Original";
inline constexpr std::string_view kBlackout = "Blackout";
inline constexpr std::string_view kNeonNoir = "Neon Noir";
inline constexpr std::string_view kMonoRed = "Monochrome + Red";

// What a pedal is painted in (0xRRGGBB): its enclosure, its lettering (the maker's, and the names the UI prints), its
// graphics (the glyph), and its power LED
struct Colours
{
    uint32_t paint = 0, ink = 0, art = 0, led = 0;
};

// The schemes Settings offers, in order: Match theme, Original, Blackout, Neon Noir, Monochrome + Red, then a scheme
// per theme by the theme's name (ink::themes())
const std::vector<std::string>& schemeNames();

// The scheme a setting means with the app's theme `theme`: Match theme (or a name no scheme has) is the theme's own
std::string resolveScheme(std::string_view setting, std::string_view theme);

// A pedal's family of colours, by what it does: drives, dynamics, EQ, modulation, reverb, delay, pitch, synths,
// filters and wahs (kGroups of them)
inline constexpr int kGroups = 9;

// The colours a pedal gets in `scheme` (resolved, not Original): `group` (0..kGroups-1) what it does, `seed` (its
// number) which of the scheme's colours. Ink always reads on the paint; the LED is a clear, saturated colour.
Colours schemeColours(std::string_view scheme, int group, uint32_t seed);

// Relative luminance (0..1) of 0xRRGGBB
double luminance(uint32_t rgb);

} // namespace xythos::pedals
