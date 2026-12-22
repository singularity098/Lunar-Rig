// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "ui/LedFlare.hpp"

#include <doctest/doctest.h>

#include <cmath>

using namespace lunarrig;

namespace {

RgbaImage blank(unsigned w, unsigned h)
{
    RgbaImage image;
    image.width = w;
    image.height = h;
    image.pixels.assign(static_cast<size_t>(w) * h * 4, 0);
    return image;
}

void disc(RgbaImage& image, float cx, float cy, float r, uint8_t red, uint8_t green, uint8_t blue)
{
    for (unsigned y = 0; y < image.height; ++y)
        for (unsigned x = 0; x < image.width; ++x)
            if (std::hypot(x + 0.5f - cx, y + 0.5f - cy) <= r)
            {
                uint8_t* p = &image.pixels[(static_cast<size_t>(y) * image.width + x) * 4];
                p[0] = red, p[1] = green, p[2] = blue, p[3] = 255;
            }
}

} // namespace

TEST_CASE("a lit LED's flare is centred on its brightest spot, in its colour")
{
    RgbaImage image = blank(200, 100);
    disc(image, 150.0f, 40.0f, 6.0f, 255, 60, 30);   // the lamp
    disc(image, 40.0f, 60.0f, 10.0f, 90, 90, 90);    // a dimmer lit switch
    const FlareSpot spot = findFlareSpot(image);
    REQUIRE(spot.found);
    CHECK(spot.x == doctest::Approx(0.75).epsilon(0.01));
    CHECK(spot.y == doctest::Approx(0.40).epsilon(0.02));
    CHECK(spot.r * 200.0f == doctest::Approx(6.0).epsilon(0.1));
    CHECK(spot.red == doctest::Approx(1.0));
    CHECK(spot.green < 0.3f);
}

TEST_CASE("nothing lit, or nothing at all, has no flare")
{
    CHECK_FALSE(findFlareSpot(blank(32, 32)).found);
    RgbaImage dim = blank(32, 32);
    disc(dim, 16.0f, 16.0f, 5.0f, 40, 40, 40);
    CHECK_FALSE(findFlareSpot(dim).found);
    CHECK_FALSE(findFlareSpot(RgbaImage {}).found);
}

TEST_CASE("a lamp's flare goes on the lamp, not on a brighter chrome highlight")
{
    // a Darksun head's lit part: a small white highlight on a switch, brighter than the big red lamp
    RgbaImage image = blank(300, 150);
    disc(image, 60.0f, 40.0f, 5.0f, 255, 250, 250);
    disc(image, 90.0f, 65.0f, 20.0f, 245, 105, 75);
    const FlareSpot spot = findFlareSpot(image);
    REQUIRE(spot.found);
    CHECK(spot.x * 300.0f == doctest::Approx(90.0).epsilon(0.02));
    CHECK(spot.y * 150.0f == doctest::Approx(65.0).epsilon(0.02));
    CHECK(spot.red == doctest::Approx(1.0));
    CHECK(spot.green < 0.5f);
}
