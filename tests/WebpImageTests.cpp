// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "ui/BackgroundImage.hpp"
#include "ui/LogoImage.hpp"
#include "ui/WebpImage.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

std::vector<unsigned char> readFile(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

} // namespace

TEST_CASE("every built-in cab image and thumbnail decodes, at its size")
{
    const std::filesystem::path images = LUNAR_RIG_CAB_IMAGES;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        CAPTURE(entry.path().filename().string());
        ++count;
        // all rendered (gear_space.py, "l<size>-<n>"), at their rendered size, at least 600
        // px long; their thumbnails 320 px on the long side
        const bool rendered = true;
        for (const auto& [path, longest] : { std::pair { entry.path(), 896u },
                                             std::pair { images / "thumbs" / entry.path().filename(), 320u } })
        {
            const std::vector<unsigned char> data = readFile(path);
            RgbaImage img;
            REQUIRE(decodeWebp(data.data(), data.size(), img));
            if (rendered && longest == 896u)
                CHECK(std::max(img.width, img.height) >= 600u);
            else
                CHECK(std::max(img.width, img.height) == longest);
            CHECK(std::min(img.width, img.height) > std::max(img.width, img.height) / 3);
        }
    }
    CHECK(count >= 42);
}

TEST_CASE("every built-in generic pedal image and thumbnail decodes, at its height")
{
    const std::filesystem::path images = LUNAR_RIG_PEDAL_IMAGES;
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(images))
    {
        if (entry.path().extension() != ".webp")
            continue;
        CAPTURE(entry.path().filename().string());
        ++count;
        // all rendered (gear_space.py), at their rendered size, at least 700 px
        // high, and some (the round and wide ones) about as wide; their thumbnails 384 px high
        // A rack unit (the 15-band EQ; owner, 2026-12-11) is the exception: 2U by 19 inches, at least 2000 px wide
        // and its thumbnail 768 px wide
        const std::string stem = entry.path().stem().string();
        bool rack = false;
        for (const auto& [path, height] : { std::pair { entry.path(), 1280u },
                                            std::pair { images / "thumbs" / entry.path().filename(), 384u } })
        {
            const std::vector<unsigned char> data = readFile(path);
            RgbaImage img;
            REQUIRE(decodeWebp(data.data(), data.size(), img));
            if (height == 1280u)
                rack = img.width > img.height * 4;
            if (rack)
            {
                CHECK(img.width < img.height * 7);
                CHECK(img.width >= (height == 1280u ? 2000u : 768u));
                if (height != 1280u)
                    CHECK(img.width == 768u);
                continue;
            }
            if (height == 1280u)
                CHECK(img.height >= (stem.starts_with("dspedal-") ? 960u : 700u));
            else
                CHECK(img.height == height);
            CHECK(img.width > std::min(img.height, height) / 3);
            CHECK(img.width < img.height * 5 / 4); // the widest is a DI box (their sizes vary; owner, 2026-12-22)
        }
    }
    CHECK(count >= 49);
}

TEST_CASE("the amps' and cabinets' white coverings are the dark pictures' size, so faces, pointers and lights fit them")
{
    const std::filesystem::path white = LUNAR_RIG_WHITE_IMAGES;
    const std::filesystem::path amps = LUNAR_RIG_AMP_IMAGES, cabs = LUNAR_RIG_CAB_IMAGES;
    const auto decode = [](const std::filesystem::path& path) {
        const std::vector<unsigned char> data = readFile(path);
        RgbaImage img;
        REQUIRE(decodeWebp(data.data(), data.size(), img));
        return img;
    };
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(white))
    {
        if (entry.path().extension() != ".webp")
            continue;
        const std::filesystem::path name = entry.path().filename();
        CAPTURE(name.string());
        ++count;
        std::filesystem::path dark;
        for (const std::filesystem::path& folder : { amps, cabs })
            if (std::filesystem::exists(folder / name))
                dark = folder;
        REQUIRE(!dark.empty());
        for (const char* sub : { "", "thumbs" })
        {
            const RgbaImage a = decode(white / sub / name), b = decode(dark / sub / name);
            CHECK(std::abs(int(a.width) - int(b.width)) <= 2);
            CHECK(std::abs(int(a.height) - int(b.height)) <= 2);
        }
    }
    CHECK(count >= 100);
    for (const auto& entry : std::filesystem::directory_iterator(cabs))
        if (entry.path().extension() == ".webp")
        {
            CAPTURE(entry.path().filename().string());
            CHECK(std::filesystem::exists(white / entry.path().filename()));
        }
}

TEST_CASE("every pedal and treadle frame has its paint layer, twice its height")
{
    const std::filesystem::path paint = LUNAR_RIG_PAINT_IMAGES, pedals = LUNAR_RIG_PEDAL_IMAGES;
    const auto decode = [](const std::filesystem::path& path) {
        const std::vector<unsigned char> data = readFile(path);
        RgbaImage img;
        REQUIRE(decodeWebp(data.data(), data.size(), img));
        return img;
    };
    int count = 0;
    for (const std::filesystem::path& folder : { pedals, pedals / "rock" })
        for (const auto& entry : std::filesystem::directory_iterator(folder))
        {
            if (entry.path().extension() != ".webp")
                continue;
            const std::filesystem::path name = entry.path().filename();
            CAPTURE(name.string());
            ++count;
            for (const char* sub : { "", "thumbs" })
            {
                const RgbaImage a = decode(folder / sub / name), b = decode(paint / sub / name);
                CHECK(b.width == a.width);
                CHECK(b.height == 2 * a.height);
            }
        }
    CHECK(count >= 150);
}

TEST_CASE("the background image decodes, and other data isn't taken for a WebP")
{
    RgbaImage img;
    REQUIRE(decodeWebp(kBackgroundImage, kBackgroundImageSize, img));
    CHECK(img.width > 1000);
    CHECK(img.height > 500);

    const unsigned char png[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 13 };
    CHECK_FALSE(isWebp(png, sizeof(png)));
    CHECK_FALSE(decodeWebp(png, sizeof(png), img));
    // a damaged WebP: the header, nothing after it
    CHECK_FALSE(decodeWebp(kBackgroundImage, 30, img));
    CHECK(img.pixels.empty());
}

TEST_CASE("the logo's layers decode, the same size, with their transparency")
{
    RgbaImage moon, mark, iris, meteor, wordmark, day;
    REQUIRE(decodeWebp(kLogoMoon, kLogoMoonSize, moon));
    REQUIRE(decodeWebp(kLogoMark, kLogoMarkSize, mark));
    REQUIRE(decodeWebp(kLogoMarkIris, kLogoMarkIrisSize, iris));
    REQUIRE(decodeWebp(kLogoMeteor, kLogoMeteorSize, meteor));
    REQUIRE(decodeWebp(kLogoWordmark, kLogoWordmarkSize, wordmark));
    REQUIRE(decodeWebp(kLogoDayMoon, kLogoDayMoonSize, day));
    // drawn over each other, so they line up
    for (const RgbaImage* layer : { &moon, &iris, &meteor, &wordmark, &day })
    {
        CHECK(layer->width == mark.width);
        CHECK(layer->height == mark.height);
        CHECK(layer->pixels[3] == 0); // a corner is clear, so the bar shows through
    }
    CHECK(mark.width > 3 * mark.height); // the moon beside the wordmark
    CHECK(mark.height >= 256);           // sharp at the top bar's size at 3-4x scaling
    REQUIRE(mark.pixels.size() == size_t(mark.width) * mark.height * 4);
    CHECK(mark.pixels[3] == 0);
    // the sliver is white, so tinting it gives the highlight colour; the wordmark has no moon
    const auto at = [](const RgbaImage& img, double x, double y) { // in lunar-rig.svg's viewBox, 152 units high
        const double scale = img.height / 152.0;
        return &img.pixels[(size_t(y * scale) * img.width + size_t(x * scale)) * 4];
    };
    constexpr double kRimX = 31.1, kRimY = 113.7;     // where the sliver is thickest, at the lower left
    constexpr double kStrikeX = 91.6, kStrikeY = 53.2; // where the meteor lands, on the dark side
    CHECK(at(mark, kRimX, kRimY)[3] > 200);
    CHECK(at(mark, kRimX, kRimY)[0] > 240);
    CHECK(at(mark, kRimX, kRimY)[2] > 240);
    CHECK(at(mark, 60, 100)[3] < 20);                                        // the ground far from the strike is dark
    CHECK(at(mark, kStrikeX - 8, kStrikeY + 8)[3] > at(mark, 60, 100)[3] + 30); // and lit near it
    CHECK(at(wordmark, kRimX, kRimY)[3] == 0);
    // the moon is solid and almost black
    CHECK(at(moon, 60, 100)[3] == 255);
    CHECK(int(at(moon, 60, 100)[0]) + at(moon, 60, 100)[1] + at(moon, 60, 100)[2] < 90);
    CHECK(at(moon, 200, 76)[3] == 0);
    // the moon by day is pale, in the same place, and has no wordmark or meteor
    CHECK(at(day, 60, 100)[3] > 200);
    CHECK(int(at(day, 60, 100)[0]) + at(day, 60, 100)[1] + at(day, 60, 100)[2] > 500);
    CHECK(at(day, 200, 76)[3] == 0);
    // the meteor is white, its head at the strike
    CHECK(at(meteor, kStrikeX, kStrikeY)[3] > 240);
    CHECK(at(meteor, kStrikeX, kStrikeY)[0] > 230);
    CHECK(at(meteor, 60, 100)[3] == 0);
    // the Iris theme's sliver, in its own gradient: blue where it's thickest
    CHECK(at(iris, kRimX, kRimY)[3] > 200);
    CHECK(at(iris, kRimX, kRimY)[2] > at(iris, kRimX, kRimY)[0] + 100);
}

TEST_CASE("a WebP that claims a huge size is refused before anything is allocated for it")
{
    // a lossless WebP's header alone: 14 bits each of width - 1 and height - 1
    const auto lossless = [](uint32_t width, uint32_t height) {
        const uint32_t bits = (width - 1) | ((height - 1) << 14);
        std::vector<unsigned char> data = { 'R', 'I', 'F', 'F', 26, 0, 0, 0, 'W', 'E', 'B', 'P', 'V', 'P', '8', 'L', 13, 0, 0, 0, 0x2f };
        for (int i = 0; i < 4; ++i)
            data.push_back(static_cast<unsigned char>(bits >> (8 * i)));
        data.resize(34, 0);
        return data;
    };
    for (const auto& [width, height] : { std::pair { 16383u, 16383u }, std::pair { 8000u, 8000u } })
    {
        const std::vector<unsigned char> data = lossless(width, height);
        RgbaImage img;
        CHECK_FALSE(decodeWebp(data.data(), data.size(), img));
        CHECK(img.pixels.capacity() == 0);
    }
}
