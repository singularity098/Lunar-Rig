// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/dsp/Resampler.hpp"

#include <cmath>
#include <vector>

using namespace lunarrig;

namespace {

// There and back again as the NAM block does it (host -> model -> host, an identity in between), a buffer at a time.
// Returns the output and the round trip's latency in host samples.
std::vector<float> roundTrip(uint32_t host, uint32_t model, const std::vector<float>& in, uint32_t buffer,
                             uint32_t* latency = nullptr, int* allocations = nullptr)
{
    const double ratio = static_cast<double>(host) / model;
    const double wa = Resampler::halfWidth(host, model);
    const double wb = Resampler::halfWidth(model, host);
    const auto delay = static_cast<uint32_t>(std::ceil(wa + (wb + 1.0) * ratio - 1e-9));
    const auto modelFrames = static_cast<uint32_t>(std::ceil(buffer / ratio)) + 2;
    Resampler down, up;
    down.prepare(host, model, wa, buffer);
    up.prepare(model, host, (delay - wa) / ratio, modelFrames);
    std::vector<float> mid(modelFrames), out(in.size());
    for (size_t at = 0; at < in.size(); at += buffer)
    {
        const auto n = static_cast<uint32_t>(std::min<size_t>(buffer, in.size() - at));
        testing::AllocationGuard guard;
        down.push(in.data() + at, n);
        const uint32_t made = down.pull(mid.data(), modelFrames);
        up.push(mid.data(), made);
        const uint32_t back = up.pull(out.data() + at, n);
        if (allocations)
            *allocations += guard.count();
        REQUIRE(back == n); // never short: the latency covers it
    }
    if (latency)
        *latency = delay;
    return out;
}

std::vector<float> sine(double freq, double rate, size_t n, double amp = 0.5)
{
    std::vector<float> x(n);
    for (size_t i = 0; i < n; ++i)
        x[i] = static_cast<float>(amp * std::sin(2.0 * M_PI * freq * static_cast<double>(i) / rate));
    return x;
}

// the error against the input `delay` samples back, in dB below the signal, after the start
double errorDb(const std::vector<float>& in, const std::vector<float>& out, uint32_t delay, size_t from)
{
    double signal = 0.0, error = 0.0;
    for (size_t i = from; i < out.size(); ++i)
    {
        const double ref = in[i - delay];
        signal += ref * ref;
        error += (out[i] - ref) * (out[i] - ref);
    }
    return 10.0 * std::log10(signal / std::max(error, 1e-30));
}

} // namespace

TEST_CASE("resampler round trips come back clean, exactly the reported latency late, without allocating")
{
    struct Case {
        uint32_t host, model;
    };
    for (const Case c : { Case { 96000, 48000 }, Case { 44100, 48000 }, Case { 88200, 48000 }, Case { 192000, 48000 },
                          Case { 48000, 44100 }, Case { 32000, 48000 } })
    {
        CAPTURE(c.host);
        CAPTURE(c.model);
        // up to 0.3 of the lower rate (12 kHz at 44.1 or 48 kHz; the band's edge is tested below)
        for (const double share : { 0.002, 0.02, 0.1, 0.25, 0.3 })
        {
            const double freq = share * std::min(c.host, c.model);
            CAPTURE(freq);
            const std::vector<float> in = sine(freq, c.host, c.host / 2);
            uint32_t delay = 0;
            int allocations = 0;
            const std::vector<float> out = roundTrip(c.host, c.model, in, 128, &delay, &allocations);
            CHECK(allocations == 0);
            // under 1 ms (about 0.6 between the usual rates; 0.84 ms for a 48 kHz model in a 32 kHz host)
            CHECK(static_cast<double>(delay) / c.host < 0.001);
            CHECK(errorDb(in, out, delay, 4096) > 60.0);
        }
    }
}

TEST_CASE("resampler works with any buffer size, odd ones and single samples included")
{
    const std::vector<float> in = sine(440.0, 96000.0, 20000);
    uint32_t delay = 0;
    const std::vector<float> ref = roundTrip(96000, 48000, in, 256, &delay);
    for (const uint32_t buffer : { 1u, 7u, 64u, 333u, 1024u })
    {
        CAPTURE(buffer);
        const std::vector<float> out = roundTrip(96000, 48000, in, buffer);
        for (size_t i = 0; i < in.size(); ++i)
            REQUIRE(out[i] == doctest::Approx(ref[i]).epsilon(1e-6));
    }
}

TEST_CASE("resampler down to a lower rate removes what's above its Nyquist instead of folding it down")
{
    // 30 kHz at 96 kHz would fold to 18 kHz at 48 kHz
    const std::vector<float> in = sine(30000.0, 96000.0, 48000);
    Resampler down;
    down.prepare(96000, 48000, Resampler::halfWidth(96000, 48000), static_cast<uint32_t>(in.size()));
    down.push(in.data(), static_cast<uint32_t>(in.size()));
    std::vector<float> out(in.size());
    const uint32_t made = down.pull(out.data(), static_cast<uint32_t>(out.size()));
    REQUIRE(made > 20000);
    double sum = 0.0;
    for (uint32_t i = 2000; i < made; ++i)
        sum += static_cast<double>(out[i]) * out[i];
    const double rmsDb = 10.0 * std::log10(sum / (made - 2000) / (0.5 * 0.5 / 2));
    CHECK(rmsDb < -60.0);
}

TEST_CASE("resampler passes DC at unity and silence as silence")
{
    std::vector<float> in(9600, 0.25f);
    uint32_t delay = 0;
    std::vector<float> out = roundTrip(96000, 48000, in, 128, &delay);
    for (size_t i = 2000; i < out.size(); ++i)
        REQUIRE(out[i] == doctest::Approx(0.25f).epsilon(1e-3));

    std::fill(in.begin(), in.end(), 0.0f);
    out = roundTrip(44100, 48000, in, 100);
    for (const float x : out)
        REQUIRE(x == 0.0f);
}

TEST_CASE("resampler reset starts it over")
{
    const std::vector<float> in = sine(1000.0, 96000.0, 512);
    Resampler down;
    down.prepare(96000, 48000, Resampler::halfWidth(96000, 48000), 512);
    std::vector<float> a(512), b(512);
    down.push(in.data(), 512);
    const uint32_t first = down.pull(a.data(), 512);
    down.reset();
    down.push(in.data(), 512);
    const uint32_t second = down.pull(b.data(), 512);
    REQUIRE(first == second);
    for (uint32_t i = 0; i < first; ++i)
        REQUIRE(a[i] == b[i]);
}

TEST_CASE("resampler keeps the top of the band: through 48 kHz and back, within 0.1 dB to 18 kHz")
{
    for (const double freq : { 16000.0, 18000.0 })
    {
        CAPTURE(freq);
        const std::vector<float> in = sine(freq, 96000.0, 48000);
        const std::vector<float> out = roundTrip(96000, 48000, in, 128);
        double a = 0.0, b = 0.0;
        for (size_t i = 8000; i < in.size(); ++i)
        {
            a += static_cast<double>(in[i]) * in[i];
            b += static_cast<double>(out[i]) * out[i];
        }
        const double gainDb = 10.0 * std::log10(b / a);
        MESSAGE(freq << " Hz: " << gainDb << " dB");
        CHECK(gainDb > -0.1);
        CHECK(gainDb < 0.1);
    }
}
