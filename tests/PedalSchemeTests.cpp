// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "state/Ink.hpp"
#include "state/PedalSchemes.hpp"
#include "ui/FileLooks.hpp"
#include "ui/PedalFaces.hpp"
#include "ui/PedalTint.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <string>

using namespace xythos;

namespace {

double contrast(uint32_t a, uint32_t b)
{
    const double la = pedals::luminance(a), lb = pedals::luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// How coloured a colour is (0 grey .. 1 pure)
double chroma(uint32_t rgb)
{
    const double r = (rgb >> 16 & 0xff) / 255.0, g = (rgb >> 8 & 0xff) / 255.0, b = (rgb & 0xff) / 255.0;
    return std::max({ r, g, b }) - std::min({ r, g, b });
}

} // namespace

TEST_CASE("pedal schemes: the names, Match theme first, every theme's own")
{
    const auto& names = pedals::schemeNames();
    REQUIRE(names.size() == 5 + ink::themes().size());
    CHECK(names[0] == pedals::kMatchTheme);
    CHECK(names[1] == pedals::kOriginal);
    CHECK(std::set<std::string>(names.begin(), names.end()).size() == names.size());
    for (const ink::Theme& theme : ink::themes())
        CHECK(std::find(names.begin(), names.end(), std::string(theme.name)) != names.end());
}

TEST_CASE("pedal schemes: Match theme follows the theme; a scheme picked stays")
{
    CHECK(pedals::resolveScheme(pedals::kMatchTheme, "Blood Moon") == "Blood Moon");
    CHECK(pedals::resolveScheme("no such scheme", "Synthwave") == "Synthwave");
    CHECK(pedals::resolveScheme(pedals::kMatchTheme, "no such theme") == "Glacier");
    CHECK(pedals::resolveScheme(pedals::kNeonNoir, "Ember") == pedals::kNeonNoir);
    CHECK(pedals::resolveScheme(pedals::kOriginal, "Ember") == pedals::kOriginal);
    CHECK(pedals::resolveScheme("Gold Leaf", "Glacier") == "Gold Leaf");
}

TEST_CASE("pedal schemes: lettering reads on the paint, LEDs are clear colours, pedals vary")
{
    for (const std::string& scheme : pedals::schemeNames())
    {
        if (scheme == pedals::kMatchTheme || scheme == pedals::kOriginal)
            continue;
        CAPTURE(scheme);
        std::set<uint32_t> paints;
        for (int group = 0; group < pedals::kGroups; ++group)
            for (uint32_t seed = 1; seed <= 40; ++seed)
            {
                const pedals::Colours c = pedals::schemeColours(scheme, group, seed);
                CAPTURE(group);
                CAPTURE(seed);
                CHECK(contrast(c.ink, c.paint) >= 3.0);
                CHECK((c.led == 0xffffffu || chroma(c.led) >= 0.6));
                paints.insert(c.paint);
            }
        CHECK(paints.size() >= 4);
    }
}

TEST_CASE("pedal tint: the black pass plus the curve through the paint passes, the lettering and the graphics")
{
    RgbaImage base, layers, out;
    base.width = layers.width = 2;
    base.height = 1;
    layers.height = 4;
    base.pixels = { 10, 20, 30, 255, 0, 0, 0, 128 };
    // strips: W (white paint added), G (grey paint added), I (white lettering added), A (white graphics added)
    const uint8_t W = 200, G = 60, I = 40, A = 20;
    for (uint8_t v : { W, W, G, G, I, I, A, A })
        for (int k = 0; k < 4; ++k)
            layers.pixels.push_back(k < 3 ? v : 255);
    const uint32_t paint = 0x804020u, ink = 0xffffffu, art = 0x000000u;
    REQUIRE(tintPedal(base, layers, paint, ink, art, out));
    REQUIRE(out.width == 2);
    REQUIRE(out.height == 1);
    const float w = W / 255.0f, g = G / 255.0f, i = I / 255.0f;
    const float cs[3] = { 0x80 / 255.0f, 0x40 / 255.0f, 0x20 / 255.0f };
    for (int ch = 0; ch < 3; ++ch)
    {
        const float c = cs[ch];
        const float expect = base.pixels[ch] / 255.0f + c * (4 * g - w) + c * c * (2 * w - 4 * g) + i;
        CHECK(std::abs(out.pixels[ch] - std::clamp(expect, 0.0f, 1.0f) * 255.0f) <= 1.0f);
    }
    CHECK(out.pixels[3] == 255);
    CHECK(out.pixels[7] == 128); // the alpha is the base's

    // white paint gives the white pass, black the black one
    REQUIRE(tintPedal(base, layers, 0xffffffu, 0, 0, out));
    CHECK(std::abs(out.pixels[0] - (10 + W)) <= 1);
    REQUIRE(tintPedal(base, layers, 0, 0, 0, out));
    CHECK(out.pixels[0] == 10);

    // layers that don't fit the base
    layers.height = 3;
    CHECK_FALSE(tintPedal(base, layers, paint, ink, art, out));
}

TEST_CASE("pedal tint: every recolourable rendered pedal has its layers and its LED's glow")
{
    namespace fs = std::filesystem;
    const fs::path pedalsDir = XYTHOS_PEDAL_IMAGES;
    const fs::path parts = fs::path(XYTHOS_PEDAL_IMAGES).parent_path() / "amps" / "parts";
    for (const AmpSprites& sprites : allAmpSprites())
    {
        // the alien gear is always drawn in its own colours (no scheme), so it has no layers
        if (sprites.led == 0 || !imageInLook(sprites.id, GearLook::Real))
            continue;
        const std::string id = sprites.id;
        CAPTURE(id);
        CHECK(fs::exists(pedalsDir / "layers" / (id + ".webp")));
        CHECK(fs::exists(pedalsDir / "layers" / (id + "-tint.webp")));
        CHECK(fs::exists(pedalsDir / "layers" / "thumbs" / (id + ".webp")));
        CHECK(fs::exists(pedalsDir / "layers" / "thumbs" / (id + "-tint.webp")));
        // its LED's glow, if it has an LED (rockers have none)
        CHECK(fs::exists(parts / (id + "-glow.webp")) == (sprites.onW > 0.0f));
    }
}
