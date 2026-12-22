// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

namespace lunarrig {

// The logo in the top bar, in layers of the same size (WebP bytes with alpha, decodeWebp()): the open ring in white,
// tinted with the highlight colour when drawn, the ring in its own gradient, for the Iris theme, and the wordmark.
// LogoImage.cpp is generated from resources/logo/ by tools/embed_logo.py.
extern const unsigned char kLogoMark[];
extern const unsigned int kLogoMarkSize;
extern const unsigned char kLogoMarkIris[];
extern const unsigned int kLogoMarkIrisSize;
extern const unsigned char kLogoWordmark[];
extern const unsigned int kLogoWordmarkSize;

} // namespace lunarrig
