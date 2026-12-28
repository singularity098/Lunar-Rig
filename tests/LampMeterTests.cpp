// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
#include "ui/LampMeter.hpp"

#include <doctest/doctest.h>

using lunarrig::HeldPeak;
using lunarrig::LampMeter;

TEST_CASE("lamp meter: dark at the floor, full at 0 dBFS, filling one lamp after the other")
{
    for (const float width : { 28.0f, 50.0f, 80.0f })
    {
        const LampMeter meter = LampMeter::fitting(width);
        CHECK(width / (meter.lamps + 1) > 4.5f); // lamps are 3.3 px across: never touching
        for (int i = 0; i < meter.lamps; ++i)
        {
            CHECK(meter.lit(i, -60.0f) == 0.0f);
            CHECK(meter.lit(i, 0.0f) == doctest::Approx(1.0f));
            CHECK(meter.lit(i, 6.0f) == 1.0f);
            CHECK(meter.lit(i, meter.startDb(i)) == doctest::Approx(0.0f).epsilon(0.001));
        }
        for (float db = -70.0f; db <= 6.0f; db += 0.5f)
            for (int i = 1; i < meter.lamps; ++i)
                if (meter.lit(i, db) > 0.001f)
                    CHECK(meter.lit(i - 1, db) == doctest::Approx(1.0f));
    }
}

TEST_CASE("lamp meter: orange from -12 dB up, at every width")
{
    for (int lamps = 5; lamps <= 16; ++lamps)
    {
        const LampMeter meter { lamps };
        for (int i = 0; i < lamps; ++i)
        {
            const bool hot = meter.tone(i) != LampMeter::Tone::Plain;
            CHECK(hot == (meter.startDb(i) >= LampMeter::kHotDb - 0.01f));
        }
    }
    const LampMeter wide = LampMeter::fitting(80.0f);
    CHECK(wide.tone(wide.lamps - 3) == LampMeter::Tone::Plain);
    CHECK(wide.tone(wide.lamps - 2) == LampMeter::Tone::Hot);
    CHECK(wide.tone(wide.lamps - 1) == LampMeter::Tone::Hotter);
}

TEST_CASE("lamp meter: the smallest window's still has an orange lamp")
{
    // 58 px less the name's 30
    const LampMeter meter = LampMeter::fitting(28.0f);
    CHECK(meter.tone(meter.lamps - 1) != LampMeter::Tone::Plain);
}

TEST_CASE("lamp meter: a peak's lamp is the last one it lights")
{
    const LampMeter meter { 13 };
    CHECK(meter.lampAt(-60.0f) == -1);
    CHECK(meter.lampAt(-90.0f) == -1);
    CHECK(meter.lampAt(-59.0f) == 0);
    CHECK(meter.lampAt(0.0f) == 12);
    CHECK(meter.lampAt(6.0f) == 12);
}

TEST_CASE("held peak: stays while the level falls, then goes and says so once")
{
    using std::chrono::milliseconds;
    const HeldPeak::Clock::time_point start = HeldPeak::Clock::now();
    HeldPeak peak;
    CHECK(peak.db() == LampMeter::kFloorDb);
    CHECK_FALSE(peak.expired(start));
    peak.level(-10.0f, start);
    peak.level(-30.0f, start + milliseconds(500));
    CHECK(peak.db() == -10.0f);
    CHECK_FALSE(peak.expired(start + milliseconds(1100)));
    CHECK(peak.expired(start + milliseconds(1200)));
    CHECK_FALSE(peak.expired(start + milliseconds(1300)));
    CHECK(peak.db() == LampMeter::kFloorDb);

    // a louder one takes over at once, a softer one once the hold is over
    peak.level(-20.0f, start + milliseconds(2000));
    peak.level(-6.0f, start + milliseconds(2100));
    CHECK(peak.db() == -6.0f);
    peak.level(-25.0f, start + milliseconds(3400));
    CHECK(peak.db() == -25.0f);
}
