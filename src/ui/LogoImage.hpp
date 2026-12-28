// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

namespace lunarrig {

// The logo in the top bar, in layers of the same size (WebP bytes with alpha, decodeWebp()), drawn in this order: the
// dark moon; its lit sliver and the light of the meteor's strike in white, tinted with the highlight colour when drawn,
// or the same in its own colours, for the Iris theme; the meteor; and the wordmark.
// LogoImage.cpp is generated from resources/logo/ by tools/embed_logo.py.
extern const unsigned char kLogoMoon[];
extern const unsigned int kLogoMoonSize;
extern const unsigned char kLogoMark[];
extern const unsigned int kLogoMarkSize;
extern const unsigned char kLogoMarkIris[];
extern const unsigned int kLogoMarkIrisSize;
extern const unsigned char kLogoMeteor[];
extern const unsigned int kLogoMeteorSize;
extern const unsigned char kLogoWordmark[];
extern const unsigned int kLogoWordmarkSize;
// The moon by day, in place of the first four on the Light base (owner, 2026-12-28)
extern const unsigned char kLogoDayMoon[];
extern const unsigned int kLogoDayMoonSize;

} // namespace lunarrig
