// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

// Lunar Magma's logo (who makes Lunar Rig), shown in the About dialog: the moon in strips, "Lunar" and "Magma", as path
// commands so the UI can paint it in the theme's colours. LunarMagma.cpp is generated from
// resources/logo/lunar-magma-dark.svg by tools/embed_lunar_magma.py.

namespace lunarrig {

// One path command, its numbers in hundredths of the artwork's units: M x y; L x y; Q (control) x y, x y; A (half a
// circle) centre x y, radius, 1 over the top from left to right or 0 back underneath; Z closes a solid contour, H a hole
struct LogoCommand
{
    char type;
    int a, b, c, d;
};

extern const LogoCommand kLunarMagmaMoon[];
extern const unsigned int kLunarMagmaMoonSize;
extern const LogoCommand kLunarMagmaLunar[];
extern const unsigned int kLunarMagmaLunarSize;
extern const LogoCommand kLunarMagmaMagma[];
extern const unsigned int kLunarMagmaMagmaSize;

// The artwork's box, and where the word "Magma" starts and ends across it
inline constexpr float kLunarMagmaLeft = 16.0f, kLunarMagmaTop = 16.0f;
inline constexpr float kLunarMagmaWidth = 332.6f, kLunarMagmaHeight = 139.7f;
inline constexpr float kLunarMagmaWordLeft = 158.3f, kLunarMagmaWordRight = 348.6f;

} // namespace lunarrig
