// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "ui/AmpLight.hpp"

#include <doctest/doctest.h>

#include <cstdlib>

using namespace lunarrig;

TEST_CASE("an amp's light splits into its colour, to be tinted, and white; together they're the light again")
{
    constexpr unsigned own = 0x3fd0ff;
    const float colour[] = { 0x3f / 255.0f, 0xd0 / 255.0f, 1.0f };
    RgbaImage lights { 5, 1, {} };
    const auto add = [&](float level, float white) {
        for (const float c : colour)
            lights.pixels.push_back(static_cast<uint8_t>(level * c + white + 0.5f));
        lights.pixels.push_back(255);
    };
    add(0, 0), add(255, 0), add(100, 0), add(120, 100), add(0, 200); // dark, full, dim, a hot core, white
    const AmpLightParts parts = splitAmpLight(lights, own);
    REQUIRE(parts.colour.pixels.size() == lights.pixels.size());
    REQUIRE(parts.white.pixels.size() == lights.pixels.size());
    const int levels[] = { 0, 255, 100, 120, 0 }, whites[] = { 0, 0, 0, 100, 200 };
    for (size_t i = 0; i < 5; ++i)
        for (size_t c = 0; c < 3; ++c)
        {
            CAPTURE(i);
            CHECK(std::abs(parts.colour.pixels[i * 4 + c] - levels[i]) <= 1);
            CHECK(std::abs(parts.white.pixels[i * 4 + c] - whites[i]) <= 1);
            const float again = parts.colour.pixels[i * 4 + c] * colour[c] + parts.white.pixels[i * 4 + c];
            CHECK(std::abs(again - lights.pixels[i * 4 + c]) <= 2.0f);
        }
}

TEST_CASE("an amp's light deeper than its colour is all colour, and a white amp's all light")
{
    const RgbaImage deep { 1, 1, { 0, 0, 180, 255 } }, white { 1, 1, { 90, 90, 90, 255 } };
    CHECK(splitAmpLight(deep, 0x9fe8ff).colour.pixels[0] == 180);
    CHECK(splitAmpLight(deep, 0x9fe8ff).white.pixels[2] == 0);
    CHECK(splitAmpLight(white, 0xffffff).colour.pixels[1] == 90);
    CHECK(splitAmpLight(white, 0xffffff).white.pixels[1] == 0);
}
