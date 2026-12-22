// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace lunarrig {

// SHA-256 (FIPS 180-4), for TONE3000's sign-in (the PKCE code challenge is a SHA-256 of the verifier). Small and
// self-contained, so the plugin links no crypto library for it.
std::array<uint8_t, 32> sha256(std::string_view data);

} // namespace lunarrig
