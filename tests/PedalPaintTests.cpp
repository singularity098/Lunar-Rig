// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "ui/PedalPaint.hpp"

#include <doctest/doctest.h>

using namespace lunarrig;

namespace {

RgbaImage filled(unsigned w, unsigned h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    RgbaImage img { w, h, {} };
    for (unsigned i = 0; i < w * h; ++i)
        img.pixels.insert(img.pixels.end(), { r, g, b, a });
    return img;
}

// Four pixels: paint, glyph, tick, and something standing on the paint (a knob)
RgbaImage layerOfFour()
{
    RgbaImage layer = filled(4, 2, 0, 0, 0, 0);
    for (int i = 0; i < 3; ++i)
    {
        uint8_t* top = &layer.pixels[4 * i];
        top[0] = top[1] = top[2] = 242;
        top[3] = 255;
    }
    uint8_t* bottom = &layer.pixels[16];
    bottom[4] = bottom[5] = bottom[6] = 255; // the glyph at the second
    bottom[11] = 255;                        // a tick at the third
    return layer;
}

int sum(const uint8_t* p) { return p[0] + p[1] + p[2]; }

} // namespace

TEST_CASE("a pedal is repainted only where its paint is, in each base")
{
    const RgbaImage layer = layerOfFour();
    const uint32_t red = 0xd04030;
    for (const ink::Base base : { ink::Base::Darker, ink::Base::Dark, ink::Base::Normal, ink::Base::Light, ink::Base::Lighter })
    {
        CAPTURE(static_cast<int>(base));
        RgbaImage picture = filled(4, 1, 20, 20, 22, 255);
        REQUIRE(paintPedal(picture, layer, base, red));
        const uint8_t* p = picture.pixels.data();
        CHECK(sum(p + 12) == 62); // what stands on the paint is the dark picture's
        for (int i = 0; i < 4; ++i)
            CHECK(p[4 * i + 3] == 255);
        if (base == ink::Base::Darker)
            CHECK(sum(p) == 62);
        else if (base == ink::Base::Dark)
        {
            CHECK(sum(p) > 62); // a faint tint towards the glyph's colour
            CHECK(sum(p) < 100);
            CHECK(p[0] > p[2]);
        }
        else if (base == ink::Base::Normal)
        {
            CHECK(sum(p) > 200); // a mid tone of it
            CHECK(sum(p) < 420);
            CHECK(p[0] > p[2]);
            CHECK(sum(p + 4) < sum(p) - 100); // the glyph dark in it, for its light to be added to
        }
        else
        {
            CHECK(sum(p) > 450);
            CHECK(p[4] > p[5] + 40); // the glyph printed in its colour
            CHECK(sum(p + 8) < 150); // the ticks black
        }
    }
}

TEST_CASE("Light's paint is a pastel of the glyph's colour, Lighter's white")
{
    const RgbaImage layer = layerOfFour();
    RgbaImage light = filled(4, 1, 20, 20, 22, 255), lighter = light;
    REQUIRE(paintPedal(light, layer, ink::Base::Light, 0x3050d0));
    REQUIRE(paintPedal(lighter, layer, ink::Base::Lighter, 0x3050d0));
    CHECK(light.pixels[2] > light.pixels[0] + 10); // bluish
    CHECK(sum(light.pixels.data()) < sum(lighter.pixels.data()));
    CHECK(lighter.pixels[2] - lighter.pixels[0] <= 1);
}

TEST_CASE("a paint layer of another size is left alone")
{
    RgbaImage picture = filled(3, 1, 20, 20, 22, 255);
    CHECK_FALSE(paintPedal(picture, layerOfFour(), ink::Base::Lighter, 0xffffff));
    CHECK(picture.pixels[0] == 20);
}

TEST_CASE("an amp's white covering goes where its layer says: white in Lighter, tinted in Light, not in the dark bases")
{
    RgbaImage layer = filled(2, 1, 242, 242, 242, 255);
    layer.pixels[7] = 0; // the second pixel isn't covering
    for (const ink::Base base : { ink::Base::Darker, ink::Base::Dark, ink::Base::Normal, ink::Base::Light, ink::Base::Lighter })
    {
        CAPTURE(static_cast<int>(base));
        RgbaImage picture = filled(2, 1, 20, 20, 22, 255);
        REQUIRE(paintGear(picture, layer, base, 0x3050d0));
        const uint8_t* p = picture.pixels.data();
        CHECK(sum(p + 4) == 62);
        if (base == ink::Base::Darker || base == ink::Base::Dark)
            CHECK(sum(p) == 62);
        else if (base == ink::Base::Light || base == ink::Base::Normal)
        {
            CHECK(p[2] > p[0] + 10);
            CHECK((sum(p) < 420) == (base == ink::Base::Normal));
        }
        else
            CHECK(sum(p) == 726);
    }
    RgbaImage other = filled(3, 1, 20, 20, 22, 255);
    CHECK_FALSE(paintGear(other, layer, ink::Base::Lighter, 0));
}
