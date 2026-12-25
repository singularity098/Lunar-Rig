// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The note network (NoteHearing: NoteFeatures into NoteNet), which NoteTracker and PolyNoteFinder listen to. How well
// they track with it is TrackingTests.cpp's, PolyTrackingTests.cpp's and RealTrackingTests.cpp's to say.

#include "GuitarSignals.hpp"
#include "TestSupport.hpp"

#include "engine/dsp/NoteHearing.hpp"

#include <doctest/doctest.h>

#include <vector>

using namespace lunarrig;

namespace {

// A few plucked harmonics that ring down, `rate` samples a second
float pluck(double hz, double seconds)
{
    if (seconds < 0.0)
        return 0.0f;
    double sum = 0.0;
    for (int h = 1; h <= 8; ++h)
        sum += std::sin(2.0 * M_PI * hz * h * seconds) / h * std::exp(-seconds * (0.8 + 0.5 * h));
    return static_cast<float>(0.15 * sum);
}

} // namespace

TEST_CASE("the note network hears a guitar's notes, one at a time and at any sample rate")
{
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        NoteHearing hearing;
        hearing.prepare(rate);
        int heard = 0, count = 0;
        for (int midi = 28; midi <= 76; midi += 6)
        {
            hearing.reset();
            const double hz = guitar::midiHz(midi);
            const int note = midi - NoteHearing::kFirstNote;
            for (int t = 0; t < static_cast<int>(0.5 * rate); ++t)
                hearing.process(pluck(hz, t / rate - 0.1));
            ++count;
            const bool right = hearing.lead() == note && hearing.share(note) > 0.5f && hearing.active(note) > 0.0f;
            CAPTURE(midi);
            CAPTURE(hearing.lead() + NoteHearing::kFirstNote);
            CHECK(right);
            heard += right ? 1 : 0;
            CHECK(std::fabs(12.0 * std::log2(hearing.pitchOf(note) / hz)) < 0.1);
        }
        CHECK(heard == count);
    }
}

TEST_CASE("the note network hears nothing in silence, and the same after a reset")
{
    NoteHearing hearing;
    hearing.prepare(48000.0);
    std::vector<float> first;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int t = 0; t < 24000; ++t)
            if (hearing.process(0.0f))
                for (int n = 0; n < NoteHearing::kNotes; ++n)
                    REQUIRE(hearing.active(n) < 0.0f);
        size_t i = 0;
        for (int t = 0; t < 24000; ++t)
            if (hearing.process(pluck(110.0, t / 48000.0)))
            {
                if (pass == 0)
                    first.push_back(hearing.active(45 - NoteHearing::kFirstNote));
                else
                    REQUIRE(hearing.active(45 - NoteHearing::kFirstNote) == first[i++]);
            }
        hearing.reset();
    }
}

TEST_CASE("a peek between two hops changes nothing of what the network hears after it")
{
    NoteHearing plain, peeks;
    plain.prepare(48000.0);
    peeks.prepare(48000.0);
    int hops = 0, looks = 0, sooner = 0;
    std::vector<bool> sounds(2, false);
    for (int t = 0; t < 48000; ++t)
    {
        const float in = pluck(82.4, t / 48000.0 - 0.1) + pluck(196.0, t / 48000.0 - 0.5);
        const bool hop = plain.process(in), look = peeks.process(in, true);
        if (hop)
        {
            ++hops;
            REQUIRE(look);
            REQUIRE_FALSE(peeks.peeking());
            for (int n = 0; n < NoteHearing::kNotes; ++n)
            {
                REQUIRE(peeks.active(n) == plain.active(n));
                REQUIRE(peeks.onset(n) == plain.onset(n));
                REQUIRE(peeks.share(n) == plain.share(n));
            }
        }
        else if (look)
        {
            ++looks;
            REQUIRE(peeks.peeking());
        }
        // (and it's for this: a note is likely in a peek before it is in a hop, now and then)
        if (look)
            for (size_t k = 0; k < 2; ++k)
            {
                const bool likely = peeks.active((k == 0 ? 40 : 55) - NoteHearing::kFirstNote) > 0.0f;
                sooner += likely && !sounds[k] && peeks.peeking() ? 1 : 0;
                sounds[k] = likely;
            }
    }
    CHECK(hops == 48000 / plain.hopSamples());
    CHECK(looks >= hops);
    CHECK(looks <= hops + 1);
    MESSAGE("notes heard first in a peek: " << sooner << " of 2");
}

TEST_CASE("the note network doesn't allocate, and its numbers stay finite whatever comes in")
{
    NoteHearing hearing;
    hearing.prepare(48000.0);
    uint32_t seed = 1;
    bool finite = true;
    testing::AllocationGuard guard;
    for (int t = 0; t < 48000; ++t)
    {
        seed = seed * 1664525u + 1013904223u;
        const float noise = static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
        const float in = t < 12000 ? noise : t < 24000 ? 1000.0f * noise : t < 36000 ? 1e-30f * noise : (t & 1) ? 1.0f : -1.0f;
        if (hearing.process(in, t % 3000 < 1500))
        {
            for (int n = 0; n < NoteHearing::kNotes; ++n)
                finite = finite && std::isfinite(hearing.active(n)) && std::isfinite(hearing.onset(n)) && std::isfinite(hearing.share(n));
            finite = finite && std::isfinite(hearing.none()) && std::isfinite(hearing.pitchOf(40));
        }
    }
    CHECK(guard.count() == 0);
    CHECK(finite);
}
