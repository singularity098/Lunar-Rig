// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "state/Ink.hpp"
#include "state/Settings.hpp"

#include <algorithm>
#include <cstdlib>

using namespace lunarrig;
using namespace lunarrig::ink;

TEST_CASE("every theme's paint, accent and text are light enough to read on the window")
{
    for (const Theme& theme : themes())
    {
        CAPTURE(theme.name);
        CHECK(theme.colors.size() >= 2);
        CHECK(theme.colors.size() <= 3);
        // the paint's colours are lifted when drawn; what the text uses must be light as it is
        for (const Rgb color : theme.colors)
            CHECK(isLightEnough(lighten(color)));
        CHECK(isLightEnough(theme.accent));
        CHECK(isLightEnough(theme.text));
    }
}

TEST_CASE("the themes offered, in order: Glacier first (the default), Iris, then Kaia's")
{
    const auto& list = themes();
    const std::vector<std::string_view> names = { "Glacier", "Iris", "Abyss", "Phosphor", "Aurora", "Blood Moon" };
    REQUIRE(list.size() == names.size());
    for (size_t i = 0; i < names.size(); ++i)
        CHECK(list[i].name == names[i]);
    // Iris is the look Lunar Rig always had: Splotchy in the owner's colours, white accent
    const Theme& iris = list[1];
    CHECK(iris.mode == Mode::Splotch);
    CHECK(toHex(iris.colors[0]) == "#7278fe");
    CHECK(toHex(iris.colors[1]) == "#c688d6");
    CHECK(toHex(iris.colors[2]) == "#a85eea");
    CHECK(toHex(iris.accent) == "#ffffff");
    CHECK(toHex(iris.text) == "#e6e6ea");
    CHECK(toHex(iris.textDim) == "#8a8a94");
    CHECK(iris.glowA == 0);
    CHECK(themeNamed("Blood Moon").name == "Blood Moon");
    for (const char* gone : { "Ember", "Synthwave", "Gold Leaf", "Graphite", "Oxide" }) // (owner, 2026-12-28)
        CHECK(themeNamed(gone).name == "Glacier");
    CHECK(themeNamed("Default").name == "Glacier"); // unknown names get the default
    CHECK(themeNamed("").name == "Glacier");
    // Glacier's wordmark is white and its logo's ring blue, light enough; the others' isn't tinted
    const Theme& glacier = list[0];
    CHECK(glacier.logoTint);
    CHECK(toHex(glacier.logoText) == "#ffffff");
    CHECK(glacier.logoMark.b > glacier.logoMark.r + 0x60);
    CHECK(isLightEnough(glacier.logoText));
    CHECK(isLightEnough(glacier.logoMark));
    CHECK_FALSE(iris.logoTint);
}

TEST_CASE("dark colours are lifted toward white, light ones are kept")
{
    CHECK(isLightEnough(Rgb { 0xff, 0xff, 0xff }));
    CHECK_FALSE(isLightEnough(Rgb { 0x00, 0x00, 0x00 }));
    CHECK_FALSE(isLightEnough(Rgb { 0x20, 0x10, 0x60 }));

    const Rgb light { 0x7b, 0x5c, 0xff };
    CHECK(lighten(light) == light);

    for (const Rgb dark : { Rgb { 0, 0, 0 }, Rgb { 0x20, 0x10, 0x60 }, Rgb { 0, 0, 0x30 }, Rgb { 0x10, 0x40, 0 } })
    {
        const Rgb lifted = lighten(dark);
        CHECK(isLightEnough(lifted));
        // Lifted toward white: no channel goes down
        CHECK(lifted.r >= dark.r);
        CHECK(lifted.g >= dark.g);
        CHECK(lifted.b >= dark.b);
    }
}

TEST_CASE("hex colours parse and format")
{
    CHECK(toHex(Rgb { 0xff, 0x6a, 0x3d }) == "#ff6a3d");
    CHECK(parseHex("#ff6a3d") == Rgb { 0xff, 0x6a, 0x3d });
    CHECK(parseHex("FF6A3D") == Rgb { 0xff, 0x6a, 0x3d });
    CHECK_FALSE(parseHex("#ff6a3").has_value());
    CHECK_FALSE(parseHex("#ff6a3g").has_value());
    CHECK_FALSE(parseHex("").has_value());
}

TEST_CASE("sampling interpolates evenly spaced colours")
{
    const std::vector<Rgb> colors { { 0, 0, 0 }, { 255, 0, 0 }, { 255, 255, 255 } };
    CHECK(sample(colors, 0.0) == Rgb { 0, 0, 0 });
    CHECK(sample(colors, 0.5) == Rgb { 255, 0, 0 });
    CHECK(sample(colors, 1.0) == Rgb { 255, 255, 255 });
    CHECK(sample(colors, 0.25).r == 128);
    CHECK(sample(colors, 2.0) == Rgb { 255, 255, 255 });
    CHECK(sample({ { 9, 8, 7 } }, 0.7) == Rgb { 9, 8, 7 });
}

TEST_CASE("the smooth texture runs from the first colour to the last")
{
    const std::vector<Rgb> colors { { 0xff, 0x6a, 0x3d }, { 0xff, 0x2e, 0x88 }, { 0x7b, 0x5c, 0xff } };
    const auto pixels = makeTexture(Mode::Smooth, colors);
    REQUIRE(pixels.size() == static_cast<size_t>(kTextureWidth * kTextureHeight * 4));
    // Top-left is the first colour, the bottom-right corner the last (the tilt puts the top-right at about 0.9)
    const auto left = pixels.begin();
    const auto right = pixels.begin() + ((kTextureHeight - 1) * kTextureWidth + kTextureWidth - 1) * 4;
    CHECK(left[0] == 0xff);
    CHECK(left[1] < 0x90);
    CHECK(right[2] >= 0xf0); // t is about 0.996 at the very corner
    for (size_t i = 3; i < pixels.size(); i += 4)
        CHECK(pixels[i] == 255);
}

TEST_CASE("the splotch texture uses every colour and is the same every time")
{
    const std::vector<Rgb> colors { { 0xff, 0x6a, 0x3d }, { 0x00, 0xd2, 0xff }, { 0x6f, 0x5c, 0xff } };
    const auto first = makeTexture(Mode::Splotch, colors);
    const auto second = makeTexture(Mode::Splotch, colors);
    CHECK(first == second);

    bool hasFirst = false, hasLast = false;
    for (size_t i = 0; i < first.size(); i += 4)
    {
        const Rgb pixel { first[i], first[i + 1], first[i + 2] };
        hasFirst = hasFirst || pixel == colors.front();
        hasLast = hasLast || pixel == colors.back();
    }
    CHECK(hasFirst);
    CHECK(hasLast);
}

TEST_CASE("the theme setting round-trips and defaults to Glacier")
{
    Settings defaults;
    CHECK(defaults.theme == "Glacier");

    Settings settings;
    settings.theme = "Phosphor";
    CHECK(Settings::fromJson(settings.toJson()).theme == "Phosphor");

    // its base, Darker as the window always was (owner, 2026-12-28), also for settings saved before there were bases
    CHECK(defaults.themeBase == "Darker");
    CHECK(Settings::fromJson(R"({"theme": "Iris"})").themeBase == "Darker");
    settings.themeBase = "Light";
    CHECK(Settings::fromJson(settings.toJson()).themeBase == "Light");
    CHECK(baseNamed("Light") == Base::Light);
    CHECK(baseNamed("Dark") == Base::Dark);
    CHECK(baseNamed("Normal") == Base::Normal);
    CHECK(baseNamed("Lighter") == Base::Lighter);
    CHECK(baseNamed("Darker") == Base::Darker);
    CHECK(baseNamed("Black") == Base::Darker); // unknown names get the default

    // the accent and highlight keys it replaced are ignored
    const Settings old = Settings::fromJson(
        R"({"accent": 2, "accentColor": "#b8bcff", "highlightStyle": 0, "highlightColors": ["#ff6a3d", "#ff2e88"]})");
    defaults.tourSeen = true; // (an old file: its user has no need of the tour)
    CHECK(old == defaults);
    CHECK(old.toJson().find("highlight") == std::string::npos);
}

TEST_CASE("OKLCH converts both ways")
{
    for (const Rgb color : { Rgb { 0, 0, 0 }, Rgb { 255, 255, 255 }, Rgb { 0x5a, 0xa9, 0xff }, Rgb { 0x15, 0x1f, 0x2d }, Rgb { 200, 40, 30 } })
    {
        const Rgb back = fromLch(toLch(color));
        CHECK(std::abs(back.r - color.r) <= 1);
        CHECK(std::abs(back.g - color.g) <= 1);
        CHECK(std::abs(back.b - color.b) <= 1);
    }
}

TEST_CASE("every theme in every base: text and highlight read on the background, and Darker is the theme as it was")
{
    const auto contrast = [](Rgb a, Rgb b) {
        const double x = relativeLuminance(a), y = relativeLuminance(b);
        return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
    };
    for (const Theme& theme : themes())
    {
        CAPTURE(theme.name);
        const Look darker = lookOf(theme, Base::Darker);
        CHECK(darker.colors == theme.colors);
        CHECK(darker.mode == theme.mode);
        CHECK(darker.accent == theme.accent);
        CHECK(darker.text == theme.text);
        CHECK(darker.textDim == theme.textDim);
        for (const Base base : { Base::Dark, Base::Normal, Base::Light, Base::Lighter })
        {
            CAPTURE(kBaseNames[static_cast<size_t>(base)]);
            const Look look = lookOf(theme, base);
            CHECK(look.base == base);
            REQUIRE(!look.colors.empty());
            // on both ends of the background, and on the glass over it
            for (const Rgb behind : { look.from, look.to, look.glass })
            {
                CAPTURE(toHex(behind));
                CHECK(contrast(look.text, behind) >= (base == Base::Normal ? 4.5 : 6.0)); // (a mid tone leaves less room)
                CHECK(contrast(look.textDim, behind) >= 3.0);
            }
            CHECK(contrast(look.accent, look.glass) >= 3.0);
            for (const Rgb color : look.colors)
                CHECK(contrast(color, look.glass) >= 2.5);
            CHECK((relativeLuminance(look.from) > 0.3) == (base == Base::Light || base == Base::Lighter));
        }
        // Normal is between Dark and Light, and Light between Dark and Lighter
        const auto top = [&](Base b) { return relativeLuminance(lookOf(theme, b).from); };
        CHECK(top(Base::Light) > top(Base::Dark) + 0.2);
        CHECK(top(Base::Normal) > 1.5 * top(Base::Dark));
        CHECK(top(Base::Normal) < 0.5 * top(Base::Light));
        CHECK(top(Base::Light) < top(Base::Lighter) - 0.15);
    }
}

TEST_CASE("Dark's and Light's background: the image's lights and darks, in the look's colours")
{
    constexpr int w = 64, h = 48;
    std::vector<uint8_t> image(w * h * 4, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 4; ++c)
                image[static_cast<size_t>((y * w + x) * 4 + c)] = static_cast<uint8_t>(c == 3 ? 255 : x < w / 2 ? 4 : 30);
    const auto level = [&](const std::vector<uint8_t>& pixels, int x, int y) {
        const size_t i = static_cast<size_t>((y * w + x) * 4);
        return int(pixels[i]) + pixels[i + 1] + pixels[i + 2];
    };
    for (const Base base : { Base::Dark, Base::Normal, Base::Light })
    {
        const Look look = lookOf(themes().front(), base);
        std::vector<uint8_t> tinted = image;
        tintBackground(tinted, w, h, look);
        CHECK(level(tinted, w - 4, 4) > level(tinted, 4, 4) + 20); // bright stays bright, dark dark
        const Rgb brightest { tinted[static_cast<size_t>((w - 1) * 4)], tinted[static_cast<size_t>((w - 1) * 4 + 1)], tinted[static_cast<size_t>((w - 1) * 4 + 2)] };
        CHECK(std::abs(brightest.b - look.from.b) < 30); // full brightness at the top is nearly the top's colour
    }
    // nothing to work on: nothing happens
    std::vector<uint8_t> none;
    tintBackground(none, 0, 0, lookOf(themes().front(), Base::Dark));
    tintBackground(none, 8, 8, lookOf(themes().front(), Base::Dark));
    CHECK(none.empty());
}

TEST_CASE("HSV converts both ways")
{
    CHECK(fromHsv({ 0.0, 1.0, 1.0 }) == Rgb { 255, 0, 0 });
    CHECK(fromHsv({ 120.0, 1.0, 1.0 }) == Rgb { 0, 255, 0 });
    CHECK(fromHsv({ 240.0, 1.0, 1.0 }) == Rgb { 0, 0, 255 });
    CHECK(fromHsv({ 360.0, 1.0, 1.0 }) == Rgb { 255, 0, 0 });
    CHECK(fromHsv({ 77.0, 0.0, 0.5 }) == Rgb { 128, 128, 128 });
    const Hsv red = toHsv(Rgb { 255, 0, 0 });
    CHECK(red.h == doctest::Approx(0.0));
    CHECK(red.s == doctest::Approx(1.0));
    CHECK(red.v == doctest::Approx(1.0));
    CHECK(toHsv(Rgb { 0, 0, 0 }).s == 0.0);
    // every colour survives the round trip
    for (int r = 0; r < 256; r += 15)
        for (int g = 0; g < 256; g += 15)
            for (int b = 0; b < 256; b += 15)
            {
                const Rgb color { static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b) };
                CHECK(fromHsv(toHsv(color)) == color);
            }
}

TEST_CASE("colours get plain-English names")
{
    CHECK(colorName(Rgb { 0xb8, 0xbc, 0xff }) == "pale indigo");
    CHECK(colorName(Rgb { 0x72, 0x78, 0xfe }) == "light indigo");
    CHECK(colorName(Rgb { 0xff, 0x00, 0x00 }) == "vivid red");
    CHECK(colorName(Rgb { 0xff, 0xff, 0xff }) == "white");
    CHECK(colorName(Rgb { 0x00, 0x00, 0x00 }) == "black");
    CHECK(colorName(Rgb { 0x80, 0x80, 0x80 }) == "grey");
    CHECK(colorName(Rgb { 0x8b, 0x45, 0x13 }) == "brown");
    CHECK(colorName(Rgb { 0x80, 0x80, 0x00 }) == "olive");
    CHECK(colorName(Rgb { 0xff, 0xc8, 0xa8 }) == "pale peach");
    CHECK(colorName(Rgb { 0x00, 0x60, 0x50 }) == "deep teal");
    CHECK(colorName(Rgb { 0x08, 0x10, 0x40 }) == "dark blue");
    // every colour gets a name
    for (int h = 0; h < 360; h += 5)
        for (const double s : { 0.05, 0.3, 0.5, 0.9 })
            for (const double v : { 0.1, 0.5, 0.9 })
                CHECK_FALSE(colorName(fromHsv({ static_cast<double>(h), s, v })).empty());
}
