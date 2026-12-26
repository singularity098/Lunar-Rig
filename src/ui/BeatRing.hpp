// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
//
// The metronome page's ring of beats (owner, 2026-12-26: mockup 6 of ten): where each beat's arc lies, and which one a
// point is on. Angles are radians clockwise from the top, where the bar starts. No DPF here, so it can be tested.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace lunarrig {

struct BeatRing {
    static constexpr float kTurn = 6.28318530718f;

    int beats = 4;
    uint32_t groupStarts = 0; // bit i set = a group starts at beat i (0 = no grouping): a wider gap before it

    float sector() const { return kTurn / static_cast<float>(std::max(1, beats)); }

    // The gap before beat i (i = beats: the one after the last, which is the first beat's)
    float gapBefore(int i) const
    {
        const float gap = std::min(0.09f, sector() * 0.14f);
        const int beat = i % std::max(1, beats);
        return groupStarts != 0 && (groupStarts >> beat & 1u) != 0 ? gap * 2.4f : gap;
    }

    float start(int beat) const { return beat * sector() + gapBefore(beat) / 2; }
    float end(int beat) const { return (beat + 1) * sector() - gapBefore(beat + 1) / 2; }

    // The beat at (dx, dy) from the ring's centre (y down), or -1 when that's not between the two radii. The gaps
    // belong to the beats beside them, so no click between two beats is lost.
    int beatAt(float dx, float dy, float inner, float outer) const
    {
        const float distance = std::hypot(dx, dy);
        if (distance < inner || distance > outer || beats < 1)
            return -1;
        float angle = std::atan2(dx, -dy);
        if (angle < 0.0f)
            angle += kTurn;
        return std::clamp(static_cast<int>(angle / sector()), 0, beats - 1);
    }
};

} // namespace lunarrig
