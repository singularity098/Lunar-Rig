// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
//
// The bottom bar's IN and OUT meters (owner, 2026-12-28: number 1 of sixteen mockups): a row of small lamps per channel, like the
// knobs' rings, which of them are lit and in which colour, and the last peak held for a moment. No DPF here, so it can be tested.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>

namespace lunarrig {

struct LampMeter {
    static constexpr float kFloorDb = -60.0f; // nothing lit; the last lamp before the clip light is full at 0 dBFS
    static constexpr float kHotDb = -12.0f;   // lamps that start here or above are orange
    static constexpr float kPitch = 5.4f;     // between two lamps, or a little less in the smallest window

    enum class Tone { Plain, Hot, Hotter };

    int lamps = 13; // without the clip light

    // As many as fit in a width, the clip light beside them; at least five, so that one starts at kHotDb
    static LampMeter fitting(float width) { return { std::max(5, static_cast<int>(width / kPitch) - 1) }; }

    // How lit lamp i is at a level, 0..1: the lamps fill one after the other
    float lit(int i, float db) const { return std::clamp(position(db) - static_cast<float>(i), 0.0f, 1.0f); }

    // The lamp a held peak is on, or -1 below them all
    int lampAt(float db) const
    {
        const float at = position(db);
        return at <= 0.0f ? -1 : std::min(lamps - 1, static_cast<int>(std::ceil(at)) - 1);
    }

    // Orange from kHotDb up, the last of several a deeper one
    Tone tone(int i) const
    {
        if (startDb(i) < kHotDb - 0.01f)
            return Tone::Plain;
        return i == lamps - 1 && startDb(i - 1) >= kHotDb - 0.01f ? Tone::Hotter : Tone::Hot;
    }

    // The level lamp i starts to light at
    float startDb(int i) const { return kFloorDb * (1.0f - static_cast<float>(i) / static_cast<float>(lamps)); }

private:
    float position(float db) const { return (db - kFloorDb) / -kFloorDb * static_cast<float>(lamps); }
};

// A meter's last peak, held for a moment, then gone
class HeldPeak {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kHold = std::chrono::milliseconds(1200);

    void level(float db, Clock::time_point now)
    {
        if (db >= fDb || now - fAt >= kHold)
        {
            fDb = db;
            fAt = now;
            fShown = db > LampMeter::kFloorDb;
        }
    }

    float db() const { return fShown ? fDb : LampMeter::kFloorDb; }

    // True once, when the hold is over: the meter needs drawing even if its level stands still
    bool expired(Clock::time_point now)
    {
        if (!fShown || now - fAt < kHold)
            return false;
        fShown = false;
        fDb = LampMeter::kFloorDb;
        return true;
    }

private:
    float fDb = LampMeter::kFloorDb;
    Clock::time_point fAt {};
    bool fShown = false;
};

} // namespace lunarrig
