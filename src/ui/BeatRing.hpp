// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
//
// The metronome page's ring of beats (owner, 2026-12-26: mockup 6 of ten): where each beat's piece of the band lies, and which one a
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

    float gap = 5.0f;         // between two beats, in pixels: the same all the way in, so its sides are parallel

    float sector() const { return kTurn / static_cast<float>(std::max(1, beats)); }

    // The gap before beat i (i = beats: the one after the last, which is the first beat's)
    float gapBefore(int i) const
    {
        const int beat = i % std::max(1, beats);
        return groupStarts != 0 && (groupStarts >> beat & 1u) != 0 ? gap * 2.4f : gap;
    }

    // Where beat i's sides are at a distance from the centre: half a gap off the straight line between it and its
    // neighbour. Joining a side's angles at two radii gives a line parallel to that one.
    float start(int beat, float radius) const { return beat * sector() + offset(gapBefore(beat), radius); }
    float end(int beat, float radius) const { return (beat + 1) * sector() - offset(gapBefore(beat + 1), radius); }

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

private:
    // Never more than a fifth of the beat, however small the ring
    float offset(float width, float radius) const
    {
        return std::min(std::asin(std::min(1.0f, width / 2 / std::max(1.0f, radius))), sector() * 0.2f);
    }
};

} // namespace lunarrig
