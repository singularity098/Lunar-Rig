// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "WebpImage.hpp"

#include "RasterImage.hpp" // the size limits

#include "webp/decode.h"

#include <cstring>

namespace lunarrig {

bool isWebp(const unsigned char* data, size_t size)
{
    return data != nullptr && size >= 12 && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0;
}

bool decodeWebp(const unsigned char* data, size_t size, RgbaImage& out)
{
    int width = 0, height = 0;
    if (!isWebp(data, size) || !WebPGetInfo(data, size, &width, &height) || width <= 0 || height <= 0)
        return false;
    // a few bytes of WebP can claim 16383 x 16383, a gigabyte
    if (static_cast<unsigned>(width) > kMaxImageSide || static_cast<unsigned>(height) > kMaxImageSide ||
        static_cast<size_t>(width) * static_cast<size_t>(height) > kMaxImagePixels)
        return false;
    out.width = static_cast<unsigned>(width);
    out.height = static_cast<unsigned>(height);
    out.pixels.resize(static_cast<size_t>(width) * height * 4);
    const int stride = width * 4;
    if (WebPDecodeRGBAInto(data, size, out.pixels.data(), out.pixels.size(), stride) == nullptr)
    {
        out = {};
        return false;
    }
    return true;
}

} // namespace lunarrig
