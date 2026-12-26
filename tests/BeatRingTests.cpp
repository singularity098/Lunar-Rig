// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
#include "ui/BeatRing.hpp"

#include <doctest/doctest.h>

using lunarrig::BeatRing;

TEST_CASE("beat ring: the middle of every beat's arc is that beat")
{
    for (int beats = 1; beats <= 16; ++beats)
        for (const uint32_t groups : { 0u, 0b10101u })
        {
            const BeatRing ring { beats, groups };
            for (int i = 0; i < beats; ++i)
            {
                CAPTURE(beats);
                CAPTURE(i);
                CHECK(ring.end(i) > ring.start(i));
                if (i > 0)
                    CHECK(ring.start(i) > ring.end(i - 1));
                const float angle = (ring.start(i) + ring.end(i)) / 2;
                CHECK(ring.beatAt(100.0f * std::sin(angle), -100.0f * std::cos(angle), 90.0f, 110.0f) == i);
            }
            CHECK(ring.end(beats - 1) < BeatRing::kTurn);
        }
}

TEST_CASE("beat ring: only the ring itself answers")
{
    const BeatRing ring { 4, 0 };
    CHECK(ring.beatAt(0.0f, 0.0f, 90.0f, 110.0f) == -1);
    CHECK(ring.beatAt(50.0f, 50.0f, 90.0f, 110.0f) == -1);
    CHECK(ring.beatAt(100.0f, 100.0f, 90.0f, 110.0f) == -1);
    // the quarters, clockwise from the top
    CHECK(ring.beatAt(70.0f, -70.0f, 90.0f, 110.0f) == 0);
    CHECK(ring.beatAt(70.0f, 70.0f, 90.0f, 110.0f) == 1);
    CHECK(ring.beatAt(-70.0f, 70.0f, 90.0f, 110.0f) == 2);
    CHECK(ring.beatAt(-70.0f, -70.0f, 90.0f, 110.0f) == 3);
}

TEST_CASE("beat ring: groups stand apart")
{
    const BeatRing ring { 7, 0b0010101 }; // 2+2+3
    CHECK(ring.gapBefore(2) > ring.gapBefore(1));
    CHECK(ring.gapBefore(4) > ring.gapBefore(3));
    CHECK(ring.gapBefore(7) == ring.gapBefore(0));
}
