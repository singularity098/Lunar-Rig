// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// Behaviour tests for the Hum Eliminator (blocks/HumEliminatorBlock.*, dsp/HumField.hpp, dsp/HissReducer.hpp)

#include <doctest/doctest.h>

#include "TestSupport.hpp"
#include "engine/Engine.hpp"
#include "engine/blocks/HumEliminatorBlock.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/HissReducer.hpp"
#include "engine/dsp/HumField.hpp"
#include "state/ChainMigration.hpp"
#include "state/ChainState.hpp"
#include "state/HumProfiles.hpp"
#include "state/Paths.hpp"
#include "state/SampleDecoder.hpp"

#include <cmath>
#include <complex>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <utility>
#include <vector>

using namespace lunarrig;
using namespace ::testing;

namespace {

constexpr double kLearnTime = kHumLearnSeconds + 1.5; // s: a block that heard only hum this long has learnt it

// A single coil's buzz like the owner's (2026-11-14 recordings): harmonics of the mains up to ~12 kHz, the odd ones
// stronger, most of the energy between 2 and 10 kHz. The mains wanders by up to `drift` Hz over a few seconds, the
// level by 1 dB. About -72 dBFS RMS.
std::vector<float> buzz(double rate, double mains, size_t length, double drift = 0.01, unsigned seed = 1)
{
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> phaseDist(0.0, 2.0 * M_PI);
    const int harmonics = static_cast<int>(std::min(12000.0, 0.45 * rate) / mains);
    std::vector<std::complex<double>> part(harmonics + 1);
    for (int h = 1; h <= harmonics; ++h)
    {
        const double f = h * mains;
        const double band = f < 2000.0 ? 0.3 : (f < 10000.0 ? 1.0 : 0.4);
        part[h] = std::polar(2.2e-5 * band * (h % 2 == 1 ? 1.0 : 0.25), phaseDist(rng));
    }
    std::vector<float> y(length);
    double cycles = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        const double t = static_cast<double>(i) / rate;
        cycles += (mains + drift * std::sin(2.0 * M_PI * t / 6.0 + 1.0)) / rate;
        const double gain = std::pow(10.0, 0.05 * std::sin(2.0 * M_PI * t / 5.0) / 1.0);
        // (each harmonic's turn from the one before's: a sine for each took most of these tests' time)
        const std::complex<double> turn = std::polar(1.0, 2.0 * M_PI * std::fmod(cycles, 1.0));
        std::complex<double> at = turn;
        double s = 0.0;
        for (int h = 1; h <= harmonics; ++h, at *= turn)
            s += at.imag() * part[h].real() + at.real() * part[h].imag();
        y[i] = static_cast<float>(gain * s);
    }
    return y;
}

// Plucked notes: harmonics falling off with their number, dying away, muted at the end. {start s, length s, Hz}
struct Note {
    double start, length, hz;
};

std::vector<float> guitar(double rate, size_t length, std::initializer_list<Note> notes)
{
    std::vector<float> y(length, 0.0f);
    for (const Note& note : notes)
    {
        const auto from = static_cast<size_t>(note.start * rate);
        const auto to = std::min(length, static_cast<size_t>((note.start + note.length) * rate));
        for (size_t i = from; i < to; ++i)
        {
            const double t = static_cast<double>(i - from) / rate;
            const double left = static_cast<double>(to - i) / rate;
            const double env = 0.3 * std::exp(-t / 1.5) * std::min(1.0, left / 0.01) * std::min(1.0, t / 0.002);
            double s = 0.0;
            for (int k = 1; k <= 24 && k * note.hz < 0.45 * rate; ++k)
                s += std::sin(2.0 * M_PI * k * note.hz * t) / k * std::exp(-t * k * 0.4);
            y[i] += static_cast<float>(env * s);
        }
    }
    return y;
}

std::vector<float> noise(size_t length, double rms, unsigned seed = 2)
{
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist(0.0f, static_cast<float>(rms));
    std::vector<float> y(length);
    for (float& v : y)
        v = dist(rng);
    return y;
}

std::vector<float> sum(std::initializer_list<const std::vector<float>*> parts)
{
    std::vector<float> y((*parts.begin())->size(), 0.0f);
    for (const std::vector<float>* p : parts)
        for (size_t i = 0; i < y.size(); ++i)
            y[i] += (*p)[i];
    return y;
}

double rmsOf(const std::vector<float>& a, const std::vector<float>& b, double rate, double from, double to)
{
    const auto i0 = static_cast<size_t>(from * rate), i1 = std::min(a.size(), static_cast<size_t>(to * rate));
    double s = 0.0;
    for (size_t i = i0; i < i1; ++i)
    {
        const double d = static_cast<double>(a[i]) - (b.empty() ? 0.0 : b[i]);
        s += d * d;
    }
    return std::sqrt(s / static_cast<double>(i1 - i0));
}

double db(double ratio) { return 20.0 * std::log10(ratio); }

// A switching supply's whine like the one in the owner's recordings (2026-12-20): a carrier near 3.9 kHz, not a
// harmonic of the mains, with sidebands 60 and 180 Hz either side, and a 16 kHz whine where the rate allows
std::vector<float> whines(double rate, size_t length, double scale = 1.0)
{
    const double carrier = 3906.3;
    std::vector<std::pair<double, double>> tones = { { carrier - 180.0, 1.0e-5 }, { carrier - 60.0, 2.4e-5 },
        { carrier + 60.0, 2.6e-5 }, { carrier + 180.0, 1.2e-5 }, { 2.0 * carrier - 60.0, 1.2e-5 },
        { 2.0 * carrier + 60.0, 1.3e-5 } };
    if (rate > 40000.0)
        tones.push_back({ 16001.4, 1.1e-5 });
    std::vector<float> y(length, 0.0f);
    double phase = 0.3;
    for (const auto& [hz, amp] : tones)
    {
        phase += 1.7;
        for (size_t i = 0; i < length; ++i)
            y[i] += static_cast<float>(scale * amp * std::sin(2.0 * M_PI * hz * static_cast<double>(i) / rate + phase));
    }
    return y;
}

// Bursts of noise twice a mains cycle at the same points, a few tenths of a millisecond long, never the same twice
// and a little early or late each time, like a dimmer's (the owner's bridge single coil)
std::vector<float> bursts(double rate, double mains, size_t length, double rms, unsigned seed = 5)
{
    std::mt19937 rng(seed);
    std::normal_distribution<float> dist(0.0f, 1.0f);
    std::uniform_real_distribution<double> jitter(-3e-5, 3e-5);
    std::vector<float> y(length, 0.0f);
    const auto width = static_cast<size_t>(0.0003 * rate);
    for (double cycle = 0.0;; cycle += 1.0)
        for (const double at : { 0.3, 0.8 })
        {
            const auto start = static_cast<size_t>(((cycle + at) / mains + jitter(rng)) * rate);
            if (start + width >= length)
                return y;
            float last = 0.0f;
            for (size_t k = 0; k < width; ++k)
            {
                const float v = dist(rng);
                const float w = static_cast<float>(std::sin(M_PI * static_cast<double>(k) / static_cast<double>(width)));
                y[start + k] += static_cast<float>(rms) * w * (v - last); // mostly highs
                last = v;
            }
        }
}

// The power of a's highs (above 2 kHz) less b's, over [from, to)
double highRmsOf(const std::vector<float>& a, const std::vector<float>& b, double rate, double from, double to)
{
    Biquad hp1, hp2;
    hp1.setHighPass(rate, 2000.0);
    hp2.setHighPass(rate, 2000.0);
    const auto i0 = static_cast<size_t>(from * rate), i1 = std::min(a.size(), static_cast<size_t>(to * rate));
    double s = 0.0;
    for (size_t i = 0; i < i1; ++i)
    {
        const float d = hp2.process(hp1.process(a[i] - (b.empty() ? 0.0f : b[i])));
        if (i >= i0)
            s += double(d) * d;
    }
    return std::sqrt(s / static_cast<double>(i1 - i0));
}


// A block at its defaults, but for Hiss at 0: what's measured is what the subtraction leaves, against the hiss that was
// there (which Hiss would turn down)
std::unique_ptr<Block> subtractor(double rate)
{
    auto block = createWithDefaults(kHumEliminatorBlockDescriptor, rate);
    block->setParam(kHumParamHiss, 0.0f);
    return block;
}

// Runs it (Mains as given) over `in`, mono
std::vector<float> eliminate(const std::vector<float>& in, double rate, float mains = 0.0f, int* allocations = nullptr)
{
    auto block = subtractor(rate);
    block->setParam(kHumParamMains, mains);
    std::vector<std::vector<float>> io { in };
    runBlock(*block, io, 128, allocations);
    return io[0];
}

} // namespace

TEST_CASE("hum eliminator: takes a single coil's buzz away while nothing plays")
{
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        const size_t length = static_cast<size_t>(6.0 * rate);
        const std::vector<float> hum = buzz(rate, 60.0, length);
        const std::vector<float> hiss = noise(length, 3e-5); // -90 dB
        const std::vector<float> clean = hiss;
        const std::vector<float> in = sum({ &hum, &hiss });
        int allocations = 0;
        const std::vector<float> out = eliminate(in, rate, 0.0f, &allocations);
        CHECK(allocations == 0);
        const double before = rmsOf(hum, {}, rate, 2.0, 6.0);
        const double after = rmsOf(out, clean, rate, 2.0, 6.0);
        // learnt within a second
        CHECK(db(rmsOf(out, clean, rate, 1.0, 2.0) / rmsOf(hum, {}, rate, 1.0, 2.0)) < -12.0);
        CHECK(db(after / before) < -20.0);
    }
}

TEST_CASE("hum eliminator: 50 Hz mains, and the mains anywhere within a tenth of a hertz")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(6.0 * rate);
    for (const auto& [mains, choice] : { std::pair { 50.0, 1.0f }, std::pair { 60.0, 0.0f } })
        for (const double offset : { -0.08, 0.05 })
        {
            CAPTURE(mains);
            CAPTURE(offset);
            const std::vector<float> hum = buzz(rate, mains + offset, length, 0.005);
            const std::vector<float> hiss = noise(length, 3e-5);
            const std::vector<float> in = sum({ &hum, &hiss });
            const std::vector<float> out = eliminate(in, rate, choice);
            CHECK(db(rmsOf(out, hiss, rate, 3.0, 6.0) / rmsOf(hum, {}, rate, 3.0, 6.0)) < -15.0);
        }
}

TEST_CASE("hum eliminator: set to the wrong mains, it doesn't add hum")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(6.0 * rate);
    const std::vector<float> hum = buzz(rate, 50.0, length);
    const std::vector<float> hiss = noise(length, 3e-5);
    const std::vector<float> in = sum({ &hum, &hiss });
    const std::vector<float> out = eliminate(in, rate, 0.0f); // 60 Hz
    CHECK(db(rmsOf(out, hiss, rate, 1.0, 6.0) / rmsOf(hum, {}, rate, 1.0, 6.0)) < 1.0);
}

TEST_CASE("hum eliminator: leaves the guitar as it was")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(10.0 * rate);
    // B2 and E4 repeat at nearly the mains' period (123.5 Hz ~ 2 x 60, 329.6 Hz ~ 5.5 x 60), the A an octave
    // multiple of 55; a chord, then single notes with gaps
    const std::vector<float> notes = guitar(rate, length,
                                            { { 1.5, 2.5, 123.47 }, { 1.5, 2.5, 329.63 }, { 1.5, 2.5, 196.0 },
                                              { 4.2, 0.6, 110.0 }, { 5.0, 1.2, 82.41 }, { 6.5, 3.0, 246.94 } });
    const std::vector<float> hiss = noise(length, 3e-5);

    SUBCASE("with no hum, nothing changes")
    {
        const std::vector<float> in = sum({ &notes, &hiss });
        const std::vector<float> out = eliminate(in, rate);
        CHECK(db(rmsOf(out, in, rate, 0.0, 10.0) / rmsOf(in, {}, rate, 0.0, 10.0)) < -60.0);
    }

    SUBCASE("with hum, only the hum goes")
    {
        // the mains drifting up to 0.004 Hz/s, twice what the owner's recordings show
        const std::vector<float> hum = buzz(rate, 60.0, length, 0.004);
        const std::vector<float> in = sum({ &notes, &hum, &hiss });
        const std::vector<float> clean = sum({ &notes, &hiss });
        const std::vector<float> out = eliminate(in, rate);
        // what came out differs from the guitar by no more than the hum did, all through (under notes, where the
        // mains drifts out of step with what was learnt, within 2 dB, until the subtraction has faded out)
        for (double t = 0.5; t + 0.5 <= 10.0; t += 0.5)
        {
            CAPTURE(t);
            CHECK(rmsOf(out, clean, rate, t, t + 0.5) < 1.26 * rmsOf(hum, {}, rate, t, t + 0.5));
        }
        // and much less in the gaps and once the notes have gone
        CHECK(db(rmsOf(out, clean, rate, 0.8, 1.5) / rmsOf(hum, {}, rate, 0.8, 1.5)) < -12.0);
        CHECK(db(rmsOf(out, clean, rate, 4.0, 4.2) / rmsOf(hum, {}, rate, 4.0, 4.2)) < -6.0);
    }
}

TEST_CASE("hum eliminator: after a long note, the hum is found again at once")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(10.0 * rate);
    const std::vector<float> notes = guitar(rate, length, { { 2.0, 4.0, 146.83 } });
    const std::vector<float> hum = buzz(rate, 60.0, length, 0.012);
    const std::vector<float> hiss = noise(length, 3e-5);
    const std::vector<float> in = sum({ &notes, &hum, &hiss });
    const std::vector<float> clean = sum({ &notes, &hiss });
    const std::vector<float> out = eliminate(in, rate);
    // the mains has moved during the note, by many cycles of the high harmonics
    CHECK(db(rmsOf(out, clean, rate, 6.1, 6.6) / rmsOf(hum, {}, rate, 6.1, 6.6)) < -10.0);
    CHECK(db(rmsOf(out, clean, rate, 6.6, 8.0) / rmsOf(hum, {}, rate, 6.6, 8.0)) < -15.0);
}

TEST_CASE("hum eliminator: Amount scales what's taken away, and a stereo signal is handled per channel")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(4.0 * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length);
    const std::vector<float> other = buzz(rate, 60.0, length, 0.01, 9);
    auto block = subtractor(rate);
    block->setParam(kHumParamAmount, 50.0f);
    std::vector<std::vector<float>> io { hum, other };
    runBlock(*block, io, 64);
    // half of it left on both sides
    CHECK(rmsOf(io[0], {}, rate, 3.0, 4.0) / rmsOf(hum, {}, rate, 3.0, 4.0) == doctest::Approx(0.5).epsilon(0.08));
    CHECK(rmsOf(io[1], {}, rate, 3.0, 4.0) / rmsOf(other, {}, rate, 3.0, 4.0) == doctest::Approx(0.5).epsilon(0.08));
}

TEST_CASE("hum eliminator: starts from silence, and finds the phase again after being bypassed a while")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(16.0 * rate);
    std::vector<float> hum = buzz(rate, 60.0, length, 0.01);
    for (size_t i = 0; i < static_cast<size_t>(2.0 * rate); ++i)
        hum[i] = 0.0f; // digital silence, then the guitar's volume comes up
    // bypassed for any time, not just whole mains cycles (the owner, 2026-12-20: off and on again, it did next to
    // nothing): the engine says when it resumes, and without that, the misfit is noticed
    for (const double off : { 2.0, 0.41, 0.77, 1.3, 2.3 })
        for (const bool told : { true, false })
        {
            CAPTURE(off);
            CAPTURE(told);
            HumField field;
            field.prepare(rate);
            std::vector<float> out(length, 0.0f);
            bool was = false;
            for (size_t i = 0; i < length; ++i)
            {
                const double t = static_cast<double>(i) / rate;
                const bool bypassed = t >= 10.0 && t < 10.0 + off;
                if (bypassed)
                    out[i] = hum[i];
                else
                {
                    if (was && told)
                        field.resync();
                    out[i] = field.process(hum[i]);
                }
                was = bypassed;
            }
            CHECK(db(rmsOf(out, {}, rate, 8.0, 10.0) / rmsOf(hum, {}, rate, 8.0, 10.0)) < -20.0);
            const double back = 10.0 + off;
            CHECK(db(rmsOf(out, {}, rate, back + (told ? 0.1 : 1.5), 16.0)
                     / rmsOf(hum, {}, rate, back + (told ? 0.1 : 1.5), 16.0)) < -15.0);
            // and while it searches, it adds no hum (not told, it takes a moment to notice)
            CHECK(rmsOf(out, {}, rate, back, back + 0.1)
                  < (told ? 1.05 : 1.5) * rmsOf(hum, {}, rate, back, back + 0.1));
        }
}

TEST_CASE("hum eliminator: switched on, it learns from a clean slate; with Hold it keeps what it has")
{
    // (owner, 2026-12-21: each time it's switched on it learns afresh)
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(26.0 * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length);
    const std::vector<float> hiss = noise(length, 3e-5);
    for (const bool hold : { false, true })
    {
        CAPTURE(hold);
        std::vector<float> io = sum({ &hum, &hiss });
        auto block = subtractor(rate);
        float meterBefore = 0.0f, meterAfter = 0.0f;
        bool was = false;
        for (size_t i = 0; i + 128 <= length; i += 128)
        {
            const double t = static_cast<double>(i) / rate;
            if (hold && t >= 12.0 && t < 12.01)
                block->setParam(kHumParamLearning, 1.0f); // learned by now: Hold it
            const bool bypassed = t >= 13.0 && t < 14.0;
            if (t >= 12.9 && t < 12.91)
                meterBefore = block->meter();
            if (!bypassed)
            {
                if (was)
                    block->resume(); // as the engine does
                float* p[1] = { io.data() + i };
                block->process(p, 1, 128);
                if (was)
                    meterAfter = block->meter();
            }
            was = bypassed;
        }
        CHECK(meterBefore == doctest::Approx(100.0f));
        if (hold)
            CHECK(meterAfter == doctest::Approx(100.0f));
        else
            CHECK(meterAfter < 5.0f); // starting over
        CHECK(block->meter() == doctest::Approx(100.0f)); // and learned again by the end
        CHECK(db(rmsOf(io, hiss, rate, 23.0, 26.0) / rmsOf(hum, {}, rate, 23.0, 26.0)) < -15.0);
    }
}

TEST_CASE("the engine's Hum Eliminator: switched off and on, it learns the hum again")
{
    // (owner, 2026-12-21: the global pedal's on/off, as the bottom bar's button sets it)
    constexpr double rate = 48000.0;
    constexpr uint32_t buffer = 256;
    Engine engine { testing::testRegistry() };
    engine.prepare(rate, buffer);
    engine.setParameter(kParamLimiter, 0.0f);
    const int pedal = pedalSlot(kHumPedal);
    const uint32_t meter = slotMeterParam(pedal);
    const size_t length = static_cast<size_t>(25.0 * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length);
    const std::vector<float> hiss = noise(length, 3e-5);
    const std::vector<float> in = sum({ &hum, &hiss });
    std::vector<float> outL(buffer), outR(buffer);
    float before = 0.0f, after = 100.0f;
    engine.setParameter(slotBypassParam(pedal), 0.0f);
    for (size_t i = 0; i + buffer <= length; i += buffer)
    {
        const double t = static_cast<double>(i) / rate;
        engine.setParameter(slotBypassParam(pedal), t >= 13.0 && t < 13.5 ? 1.0f : 0.0f);
        const float* inputs[2] = { in.data() + i, in.data() + i };
        float* outputs[2] = { outL.data(), outR.data() };
        engine.process(inputs, outputs, buffer);
        if (t < 13.0)
            before = engine.getParameter(meter);
        else if (t >= 13.5 && t < 13.6)
            after = std::min(after, engine.getParameter(meter));
    }
    CHECK(before == doctest::Approx(100.0f));
    CHECK(after < 5.0f); // starting over
    CHECK(engine.getParameter(meter) == doctest::Approx(100.0f)); // and learned again
}

namespace {

// What a block learned from a hum (a profile's learnt part); learned once for all the tests
const nlohmann::json& learntFrom(double mains, unsigned seed)
{
    static std::map<std::pair<double, unsigned>, nlohmann::json> known;
    nlohmann::json& learnt = known[{ mains, seed }];
    if (learnt.is_null())
    {
        constexpr double rate = 48000.0;
        auto block = subtractor(rate);
        block->setParam(kHumParamMains, mains == 50.0 ? 1.0f : 0.0f);
        std::vector<std::vector<float>> io { buzz(rate, mains, static_cast<size_t>(kLearnTime * rate), 0.01, seed) };
        runBlock(*block, io, 128);
        learnt = block->learnt();
        REQUIRE(learnt.is_object());
    }
    return learnt;
}

// A Hum Eliminator hearing a hum that goes on for as long as it's asked to, on or off
struct HumRig {
    static constexpr double kRate = 48000.0;
    static constexpr int kFrames = 128;
    std::unique_ptr<Block> block;
    std::vector<float> hum;
    size_t at = 0;
    bool wasOff = true; // a project's pedal is off until it's switched on
    int allocations = 0;

    explicit HumRig(std::vector<float> h, std::unique_ptr<Block> b = subtractor(kRate))
        : block(std::move(b))
        , hum(std::move(h))
    {
    }

    void off(double seconds)
    {
        at += static_cast<size_t>(seconds * kRate);
        wasOff = true;
    }

    // Plays on, and says how far down the hum was over the last half of it, in dB
    double on(double seconds)
    {
        double in = 0.0, out = 0.0;
        const size_t end = std::min(hum.size(), at + static_cast<size_t>(seconds * kRate));
        const size_t half = at + (end - at) / 2;
        float buffer[kFrames];
        for (; at + kFrames <= end; at += kFrames)
        {
            std::copy_n(hum.begin() + static_cast<std::ptrdiff_t>(at), kFrames, buffer);
            float* io[1] = { buffer };
            {
                AllocationGuard guard;
                if (std::exchange(wasOff, false))
                    block->resume(); // as the engine does
                block->process(io, 1, kFrames);
                allocations += guard.count();
            }
            if (at >= half)
                for (int i = 0; i < kFrames; ++i)
                {
                    in += static_cast<double>(hum[at + i]) * hum[at + i];
                    out += static_cast<double>(buffer[i]) * buffer[i];
                }
        }
        return 10.0 * std::log10(out / in);
    }
};

} // namespace

TEST_CASE("hum eliminator: switched on, it takes the default profile at once and learns nothing")
{
    // (owner, 2026-12-24: "we are not going to relearn every time we turn the pedal on. It just loads that profile
    // right away and engages")
    const nlohmann::json& learnt = learntFrom(60.0, 1);
    for (const bool hold : { false, true })
    {
        CAPTURE(hold);
        HumRig rig(buzz(HumRig::kRate, 60.0, static_cast<size_t>(20.0 * HumRig::kRate)));
        rig.block->setParam(kHumParamLearning, hold ? 1.0f : 0.0f);
        rig.block->setDefaultLearnt(nullptr, 0); // as the engine makes it
        rig.block->setDefaultLearnt(learnt, 7);
        CHECK(rig.block->defaultInUse() == 0);
        CHECK(rig.block->meter() == 0.0f);

        rig.on(0.003); // the first buffer
        CHECK(rig.block->meter() == 100.0f);
        CHECK(rig.block->defaultInUse() == 7);
        CHECK(rig.on(0.6) < -15.0);
        const nlohmann::json held = rig.block->learnt();
        // and it's held as it was saved, with Learning on Auto too, however long nothing's played
        CHECK(rig.on(12.0) < -15.0);
        CHECK(rig.block->learnt() == held);
        for (int again = 0; again < 3; ++again)
        {
            rig.off(0.37);
            rig.on(0.003);
            CHECK(rig.block->meter() == 100.0f);
            CHECK(rig.on(0.6) < -15.0);
            CHECK(rig.block->learnt() == held);
        }
        CHECK(rig.allocations == 0);
    }
}

TEST_CASE("hum eliminator: what's learned with Learn stays when it's switched off and on, until there's another default")
{
    HumRig rig(buzz(HumRig::kRate, 60.0, static_cast<size_t>(45.0 * HumRig::kRate), 0.01, 3)); // another room's hum
    rig.block->setDefaultLearnt(nullptr, 0);
    rig.block->setDefaultLearnt(learntFrom(60.0, 1), 7);
    const double wrongRoom = rig.on(1.0);
    REQUIRE(rig.block->defaultInUse() == 7);

    // Learn, let go of halfway: the default again
    rig.block->setParam(kHumParamLearn, 1.0f);
    rig.block->setParam(kHumParamLearn, 0.0f);
    rig.on(4.0);
    CHECK(rig.block->defaultInUse() == 0);
    CHECK(rig.block->meter() > 5.0f);
    CHECK(rig.block->meter() < 90.0f);
    rig.off(0.5);
    rig.on(0.003);
    CHECK(rig.block->defaultInUse() == 7);
    CHECK(rig.block->meter() == 100.0f);

    // learned: it stays
    rig.block->setParam(kHumParamLearn, 1.0f);
    rig.block->setParam(kHumParamLearn, 0.0f);
    rig.on(kLearnTime);
    CHECK(rig.block->meter() == 100.0f);
    const double learned = rig.on(1.0);
    CHECK(learned < -15.0);
    CHECK(learned < wrongRoom - 6.0);
    rig.off(0.5);
    rig.on(0.003);
    CHECK(rig.block->defaultInUse() == 0);
    CHECK(rig.block->meter() == 100.0f);
    CHECK(rig.on(1.0) < -15.0);

    // the same default given again (its file saved anew) changes nothing; another one is what it takes next
    rig.block->setDefaultLearnt(learntFrom(60.0, 1), 7);
    rig.off(0.5);
    rig.on(0.1);
    CHECK(rig.block->defaultInUse() == 0);
    rig.block->setDefaultLearnt(learntFrom(60.0, 2), 8);
    rig.on(0.1);
    CHECK(rig.block->defaultInUse() == 0); // when it's switched on, not before
    rig.off(0.5);
    rig.on(0.1);
    CHECK(rig.block->defaultInUse() == 8);

    // Learn pressed while it's off: it learns when it's switched on
    rig.off(0.5);
    rig.block->setParam(kHumParamLearn, 1.0f);
    rig.block->setParam(kHumParamLearn, 0.0f);
    rig.on(0.1);
    CHECK(rig.block->defaultInUse() == 0);
    CHECK(rig.block->meter() < 5.0f);

    // no default any more: it learns when it's switched on, as before there were any
    rig.on(kLearnTime);
    REQUIRE(rig.block->meter() == 100.0f);
    rig.block->setDefaultLearnt(nullptr, 0);
    rig.off(0.5);
    rig.on(0.1);
    CHECK(rig.block->meter() < 5.0f);
    CHECK(rig.allocations == 0);
}

TEST_CASE("hum eliminator: a default that comes late, for the other mains, or that doesn't check out")
{
    // set while the pedal is learning for want of one: taken there and then
    HumRig late(buzz(HumRig::kRate, 60.0, static_cast<size_t>(8.0 * HumRig::kRate)));
    late.block->setDefaultLearnt(nullptr, 0);
    late.on(2.0);
    CHECK(late.block->meter() < 50.0f);
    late.block->setDefaultLearnt(learntFrom(60.0, 1), 7);
    late.on(0.003);
    CHECK(late.block->meter() == 100.0f);
    CHECK(late.block->defaultInUse() == 7);
    // Learning set to Auto by hand: it learns on from there
    late.block->setParam(kHumParamLearning, 1.0f);
    CHECK(late.block->defaultInUse() == 7);
    late.block->setParam(kHumParamLearning, 0.0f);
    CHECK(late.block->defaultInUse() == 0);
    CHECK(late.block->meter() == 100.0f);

    // one for 50 Hz, with Mains still at 60: the profile's counts, and Mains set to it then changes nothing
    HumRig europe(buzz(HumRig::kRate, 50.0, static_cast<size_t>(8.0 * HumRig::kRate)));
    europe.block->setDefaultLearnt(nullptr, 0);
    europe.block->setDefaultLearnt(learntFrom(50.0, 1), 9);
    CHECK(europe.on(1.0) < -15.0);
    europe.block->setParam(kHumParamMains, 1.0f);
    europe.on(0.003);
    CHECK(europe.block->defaultInUse() == 9);
    CHECK(europe.block->meter() == 100.0f);
    CHECK(europe.on(1.0) < -15.0);
    // but Mains changed by hand means something: the default isn't for that
    europe.block->setParam(kHumParamMains, 0.0f);
    europe.on(0.5);
    CHECK(europe.block->defaultInUse() == 0);
    CHECK(europe.block->meter() < 50.0f);

    // a file with nonsense in it is no default
    HumRig bad(buzz(HumRig::kRate, 60.0, static_cast<size_t>(2.0 * HumRig::kRate)));
    bad.block->setDefaultLearnt({ { "version", 2 }, { "mains", 60 }, { "channels", "none" } }, 5);
    bad.on(0.5);
    CHECK(bad.block->defaultInUse() == 0);
    CHECK(bad.block->meter() < 50.0f);
    CHECK(late.allocations + europe.allocations + bad.allocations == 0);
}

TEST_CASE("the engine's Hum Eliminator: its default profile, however it's switched on, and a profile picked by hand")
{
    constexpr double rate = 48000.0;
    constexpr uint32_t buffer = 256;
    Engine engine { testing::testRegistry() };
    engine.prepare(rate, buffer);
    engine.setParameter(kParamLimiter, 0.0f);
    engine.setParameter(kParamInstanceId, 1234.0f);
    const uint32_t bypass = slotBypassParam(pedalSlot(kHumPedal)), meter = slotMeterParam(pedalSlot(kHumPedal));
    const std::vector<float> hum = buzz(rate, 60.0, static_cast<size_t>(4.0 * rate));
    size_t at = 0;
    std::vector<float> outL(buffer), outR(buffer);
    const auto run = [&](double seconds) {
        for (size_t end = at + static_cast<size_t>(seconds * rate); at + buffer <= end; at += buffer)
        {
            const float* inputs[2] = { hum.data() + at % (hum.size() - buffer), hum.data() + at % (hum.size() - buffer) };
            float* outputs[2] = { outL.data(), outR.data() };
            engine.process(inputs, outputs, buffer);
        }
    };
    const auto switchOn = [&] {
        engine.setParameter(bypass, 1.0f);
        run(0.2);
        engine.setParameter(bypass, 0.0f);
        run(0.02);
    };
    const nlohmann::json& home = learntFrom(60.0, 1);
    const nlohmann::json& other = learntFrom(60.0, 2);

    run(0.1); // off, as it starts
    engine.setHumDefault(home, 7);
    CHECK(engine.getParameter(kParamHumDefault) == 0.0f);
    engine.setParameter(bypass, 0.0f); // the button, automation or a footswitch
    run(0.02);
    CHECK(engine.getParameter(kParamHumDefault) == 7.0f);
    CHECK(engine.getParameter(meter) == 100.0f);
    CHECK(engine.learntOf(pedalSlot(kHumPedal)).is_object()); // the project keeps it

    // a profile picked by hand in this instance stays, switched off and on...
    ChainState chain;
    chain.pedals[kHumPedal] = { { kLearntKey, other }, { kProfileKey, "Other" }, { kProfileStampKey, 1 },
                                { kProfileSessionKey, 1234 } };
    REQUIRE(engine.setChain(chain));
    run(0.3);
    switchOn();
    CHECK(engine.getParameter(kParamHumDefault) == 0.0f);
    CHECK(engine.getParameter(meter) == 100.0f);
    // ... but one a saved project had, picked in another instance, gives way to the default when it's switched on
    chain.pedals[kHumPedal][kProfileSessionKey] = 999;
    REQUIRE(engine.setChain(chain));
    run(0.3);
    CHECK(engine.getParameter(kParamHumDefault) == 0.0f); // it was on: as it was saved
    CHECK(engine.getParameter(meter) == 100.0f);
    switchOn();
    CHECK(engine.getParameter(kParamHumDefault) == 7.0f);

    // a new block (a rebuilt chain's) has the default too
    engine.forgetBlocks();
    REQUIRE(engine.setChain(ChainState {}));
    run(0.3);
    CHECK(engine.getParameter(kParamHumDefault) == 7.0f);

    engine.setHumDefault(nullptr, 0);
    switchOn();
    CHECK(engine.getParameter(kParamHumDefault) == 0.0f);
    CHECK(engine.getParameter(meter) < 5.0f); // it learns
}

TEST_CASE("hum eliminator: switched off and on, it takes the hum away again within a second")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(10.0 * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length);
    const std::vector<float> hiss = noise(length, 3e-5);
    std::vector<float> io = sum({ &hum, &hiss });
    auto block = subtractor(rate);
    bool was = false;
    for (size_t i = 0; i + 128 <= length; i += 128)
    {
        const double t = static_cast<double>(i) / rate;
        const bool bypassed = t >= 5.0 && t < 5.77;
        if (!bypassed)
        {
            if (was)
                block->resume(); // as the engine does
            float* p[1] = { io.data() + i };
            block->process(p, 1, 128);
        }
        was = bypassed;
    }
    CHECK(db(rmsOf(io, hiss, rate, 6.5, 10.0) / rmsOf(hum, {}, rate, 6.5, 10.0)) < -15.0);
}

namespace {

// Runs a block over in (mono), pressing Learn at the times given
void runPressing(Block& block, std::vector<float>& io, double rate, std::initializer_list<double> presses)
{
    for (size_t i = 0; i + 128 <= io.size(); i += 128)
    {
        const double t = static_cast<double>(i) / rate;
        bool down = false;
        for (const double at : presses)
            down = down || (t >= at && t < at + 0.05);
        block.setParam(kHumParamLearn, down ? 1.0f : 0.0f);
        float* p[1] = { io.data() + i };
        block.process(p, 1, 128);
    }
}

} // namespace

TEST_CASE("hum eliminator: Hold keeps what it learnt, Learn learns afresh")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(40.0 * rate);
    // the hum changes at 16 s (another spot in the room): another waveform
    const std::vector<float> first = buzz(rate, 60.0, length, 0.01, 1);
    const std::vector<float> second = buzz(rate, 60.0, length, 0.01, 7);
    const std::vector<float> hiss = noise(length, 3e-5);
    std::vector<float> hum(length);
    for (size_t i = 0; i < length; ++i)
        hum[i] = static_cast<double>(i) / rate < 16.0 ? first[i] : second[i];
    const std::vector<float> in = sum({ &hum, &hiss });

    auto run = [&](float learning, std::initializer_list<double> presses, float* meterAt13 = nullptr) {
        auto block = subtractor(rate);
        block->setParam(kHumParamLearning, learning);
        std::vector<float> io(in.begin(), in.begin() + static_cast<long>(13.0 * rate));
        runPressing(*block, io, rate, {});
        if (meterAt13)
            *meterAt13 = block->meter();
        std::vector<float> rest(in.begin() + static_cast<long>(13.0 * rate), in.end());
        runPressing(*block, rest, rate, presses);
        io.insert(io.end(), rest.begin(), rest.end());
        io.resize(length, 0.0f);
        return io;
    };
    float meter = 0.0f;
    const std::vector<float> autoOut = run(0.0f, {}, &meter);
    CHECK(meter == doctest::Approx(100.0f)); // learnt by now
    const std::vector<float> holdOut = run(1.0f, {});
    const std::vector<float> learnOut = run(1.0f, { 22.0 - 13.0 });
    // both take the first hum away (Hold a little less: this hum's level wanders by 1 dB, which it doesn't follow)
    CHECK(db(rmsOf(autoOut, hiss, rate, 14.0, 16.0) / rmsOf(hum, {}, rate, 14.0, 16.0)) < -20.0);
    CHECK(db(rmsOf(holdOut, hiss, rate, 14.0, 16.0) / rmsOf(hum, {}, rate, 14.0, 16.0)) < -14.0);
    // Auto follows the new one; Hold doesn't
    CHECK(db(rmsOf(autoOut, hiss, rate, 19.0, 22.0) / rmsOf(hum, {}, rate, 19.0, 22.0)) < -15.0);
    CHECK(db(rmsOf(holdOut, hiss, rate, 19.0, 22.0) / rmsOf(hum, {}, rate, 19.0, 22.0)) > -6.0);
    CHECK(db(rmsOf(holdOut, hiss, rate, 36.0, 40.0) / rmsOf(hum, {}, rate, 36.0, 40.0)) > -6.0);
    // until Learn is pressed: then it learns it, and holds that
    CHECK(db(rmsOf(learnOut, hiss, rate, 36.0, 40.0) / rmsOf(hum, {}, rate, 36.0, 40.0)) < -15.0);
}

TEST_CASE("hum eliminator: what it learnt is saved, and a new block takes it back at another rate")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(kLearnTime * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length);
    const std::vector<float> hiss = noise(length, 3e-5);
    std::vector<float> io = sum({ &hum, &hiss });
    auto block = subtractor(rate);
    CHECK(block->learnt().is_null()); // nothing yet
    runPressing(*block, io, rate, {});
    const nlohmann::json learnt = block->learnt();
    REQUIRE(learnt.is_object());
    // round trip through text, as a project saves it
    const nlohmann::json saved = nlohmann::json::parse(learnt.dump());

    for (const double rate2 : { 48000.0, 96000.0, 44100.0 })
    {
        CAPTURE(rate2);
        const size_t length2 = static_cast<size_t>(3.0 * rate2);
        const std::vector<float> hum2 = buzz(rate2, 60.0, length2, 0.01, 1);
        const std::vector<float> hiss2 = noise(length2, 3e-5);
        const std::vector<float> in2 = sum({ &hum2, &hiss2 });
        auto fresh = [&](bool withProfile, float* meter) {
            std::unique_ptr<Block> b = kHumEliminatorBlockDescriptor.create();
            b->prepare(rate2, 128);
            nlohmann::json config = nlohmann::json::object();
            if (withProfile)
                config[kLearntKey] = saved;
            b->configure(config);
            for (int p = 0; p < kHumEliminatorBlockDescriptor.numParams; ++p)
                b->setParam(p, kHumEliminatorBlockDescriptor.params[p].def);
            b->setParam(kHumParamHiss, 0.0f);
            b->setParam(kHumParamLearning, 1.0f); // Hold: only what was saved
            std::vector<std::vector<float>> out { in2 };
            int allocations = 0;
            runBlock(*b, out, 128, &allocations);
            CHECK(allocations == 0);
            *meter = b->meter();
            if (withProfile)
                CHECK(b->learnt().is_object()); // and it saves it again
            return out[0];
        };
        float meter = 0.0f;
        const std::vector<float> loaded = fresh(true, &meter);
        CHECK(meter == doctest::Approx(100.0f));
        // straight away (once the first quiet period has shown where in the cycle it is)
        CHECK(db(rmsOf(loaded, hiss2, rate2, 0.1, 3.0) / rmsOf(hum2, {}, rate2, 0.1, 3.0)) < -15.0);
        const std::vector<float> none = fresh(false, &meter);
        CHECK(meter < 100.0f);
        CHECK(rmsOf(loaded, hiss2, rate2, 0.05, 0.5) < 0.5 * rmsOf(none, hiss2, rate2, 0.05, 0.5));
    }
}

TEST_CASE("hum eliminator: a saved hum that doesn't check out is ignored")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(kLearnTime * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length);
    std::vector<float> io = hum;
    auto block = subtractor(rate);
    runPressing(*block, io, rate, {});
    const nlohmann::json good = block->learnt();
    REQUIRE(good.is_object());

    std::vector<nlohmann::json> bad;
    bad.push_back("nonsense");
    bad.push_back(nlohmann::json::array());
    for (const char* key : { "version", "mains", "channels" })
    {
        nlohmann::json j = good;
        j.erase(key);
        bad.push_back(j);
    }
    {
        nlohmann::json j = good;
        j["mains"] = 55;
        bad.push_back(j);
    }
    for (const char* key : { "hz", "harmonics", "whines", "shapes", "hiss" })
    {
        nlohmann::json j = good;
        j["channels"][0][key] = "AAAA";
        bad.push_back(j);
    }
    for (const char* key : { "spread", "peak", "data" })
    {
        nlohmann::json j = good;
        j["channels"][0]["shapes"][0][key] = "AAAA";
        bad.push_back(j);
    }
    {
        nlohmann::json j = good;
        std::string t = j["channels"][0]["shapes"][0]["data"];
        t[5] = '*';
        j["channels"][0]["shapes"][0]["data"] = t;
        bad.push_back(j);
    }
    for (const auto& [key, value] : { std::pair { "peak", 1e300 }, std::pair { "spread", -1.0 }, std::pair { "spread", 1e9 } })
    {
        nlohmann::json j = good;
        j["channels"][0]["shapes"][0][key] = value;
        bad.push_back(j);
    }
    for (const double value : { 0.0, 1e9 })
    {
        nlohmann::json j = good;
        j["channels"][0]["harmonics"] = value;
        bad.push_back(j);
    }
    {
        nlohmann::json j = good;
        j["channels"][0]["hiss"][0][0] = -1.0;
        bad.push_back(j);
    }
    {
        nlohmann::json j = good;
        j["version"] = 3;
        bad.push_back(j);
    }
    {
        nlohmann::json j = good;
        j["channels"].push_back(j["channels"][0]);
        j["channels"].push_back(j["channels"][0]);
        bad.push_back(j);
    }
    for (const nlohmann::json& j : bad)
    {
        CAPTURE(j.dump().substr(0, 120));
        std::unique_ptr<Block> b = kHumEliminatorBlockDescriptor.create();
        b->prepare(rate, 128);
        CHECK(b->configure({ { kLearntKey, j } }));
        CHECK(b->learnt().is_null());
    }
    // and one saved for 60 Hz isn't taken at 50
    std::unique_ptr<Block> b = kHumEliminatorBlockDescriptor.create();
    b->prepare(rate, 128);
    b->configure({ { kLearntKey, good } });
    for (int p = 0; p < kHumEliminatorBlockDescriptor.numParams; ++p)
        b->setParam(p, kHumEliminatorBlockDescriptor.params[p].def);
    b->setParam(kHumParamMains, 1.0f);
    std::vector<std::vector<float>> out { std::vector<float>(static_cast<size_t>(0.2 * rate), 0.0f) };
    runBlock(*b, out, 128);
    CHECK(b->meter() < 100.0f);
}

TEST_CASE("hum profiles: saved under a name, listed, loaded into another block, deleted")
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "lunar-rig-test-hum-profiles";
    fs::remove_all(dir);

    constexpr double rate = 48000.0;
    std::vector<float> io = buzz(rate, 60.0, static_cast<size_t>(kLearnTime * rate));
    auto learner = subtractor(rate);
    runPressing(*learner, io, rate, {});
    const nlohmann::json learnt = learner->learnt();
    REQUIRE(learnt.is_object());
    CHECK(humProfileMains(learnt) == 60.0);

    // names that can't be files are refused; spaces around one are trimmed
    CHECK_FALSE(humProfilePath(dir, ""));
    CHECK_FALSE(humProfilePath(dir, "   "));
    CHECK_FALSE(humProfilePath(dir, "../Neck"));
    CHECK_FALSE(humProfilePath(dir, "Neck."));
    const std::optional<fs::path> neck = humProfilePath(dir, "  Boden 7 Neck ");
    REQUIRE(neck);
    CHECK(neck->filename() == "Boden 7 Neck.json");
    REQUIRE(saveHumProfile(*neck, "Boden 7 Neck", learnt));
    REQUIRE(saveHumProfile(*humProfilePath(dir, "bridge"), "bridge", learnt));
    std::ofstream(dir / "notes.txt") << "not a profile";

    const std::vector<HumProfileEntry> profiles = listHumProfiles(dir);
    REQUIRE(profiles.size() == 2);
    CHECK(profiles[0].name == "Boden 7 Neck");
    CHECK(profiles[1].name == "bridge");

    // loaded into a new block, it takes the hum away at once, with nothing to learn
    const std::optional<std::string> text = readFile(*neck);
    REQUIRE(text);
    const std::optional<nlohmann::json> loaded = decodeHumProfile(*text);
    REQUIRE(loaded);
    CHECK(*loaded == learnt);
    auto other = subtractor(rate);
    REQUIRE(other->configure({ { kLearntKey, *loaded }, { kProfileKey, "Boden 7 Neck" }, { kProfileStampKey, 1 } }));
    std::vector<std::vector<float>> quiet { buzz(rate, 60.0, static_cast<size_t>(0.5 * rate), 0.01, 2) };
    runBlock(*other, quiet, 128);
    CHECK(other->meter() == doctest::Approx(100.0f));

    // by its name, and by the number that stands for its name in a host parameter
    CHECK(readHumProfile(dir, " Boden 7 Neck") == learnt);
    CHECK_FALSE(readHumProfile(dir, "Boden 6"));
    CHECK_FALSE(readHumProfile(dir, "../lunar-rig-test-hum-profiles/bridge"));
    CHECK_FALSE(readHumProfile(dir, ""));
    const int id = humProfileId("Boden 7 Neck");
    CHECK(id == humProfileId(" Boden 7 Neck "));
    CHECK(id != humProfileId("bridge"));
    CHECK(id >= 1);
    CHECK(static_cast<int>(static_cast<float>(id)) == id);
    CHECK(humProfileWithId(dir, id) == "Boden 7 Neck");
    CHECK(humProfileWithId(dir, 0).empty());
    CHECK(humProfileWithId(dir, id == 5 ? 6 : 5).empty());

    // a file that isn't a profile gives nothing
    CHECK_FALSE(decodeHumProfile("nonsense"));
    CHECK_FALSE(decodeHumProfile(R"({"format":"lunar-rig-hum-profile","version":2,"learnt":{}})"));
    CHECK_FALSE(decodeHumProfile(R"({"format":"other","version":1,"learnt":{}})"));
    CHECK_FALSE(decodeHumProfile(R"({"format":"lunar-rig-hum-profile","version":1,"learnt":[]})"));
    CHECK_FALSE(decodeHumProfile(std::string(kMaxHumProfileBytes + 1, ' ')));
    CHECK(humProfileMains(nlohmann::json { { "mains", 55 } }) == 0.0);

    // deleting: only profiles inside the folder
    CHECK_FALSE(deleteHumProfile(dir, pathToUtf8(dir / "notes.txt")));
    CHECK_FALSE(deleteHumProfile(dir / "elsewhere", pathToUtf8(*neck)));
    CHECK(deleteHumProfile(dir, pathToUtf8(*neck)));
    CHECK(listHumProfiles(dir).size() == 1);
    fs::remove_all(dir);
}

TEST_CASE("hum eliminator: a power supply's whine, not the mains', is found and taken away")
{
    for (const double rate : { 44100.0, 96000.0 })
    {
        CAPTURE(rate);
        const size_t length = static_cast<size_t>(8.0 * rate);
        const std::vector<float> hum = buzz(rate, 60.0, length, 0.004);
        const std::vector<float> whine = whines(rate, length);
        const std::vector<float> hiss = noise(length, 3e-5);
        int allocations = 0;
        const std::vector<float> out = eliminate(sum({ &hum, &whine, &hiss }), rate, 0.0f, &allocations);
        CHECK(allocations == 0);
        // found and learnt within a few seconds of quiet, hum and whine both
        const std::vector<float> both = sum({ &hum, &whine });
        CHECK(db(rmsOf(out, hiss, rate, 5.0, 8.0) / rmsOf(both, {}, rate, 5.0, 8.0)) < -18.0);
        // (the whine's share of what's left: the output less the output without the whine)
        const std::vector<float> without = eliminate(sum({ &hum, &hiss }), rate);
        CHECK(db(rmsOf(out, without, rate, 5.0, 8.0) / rmsOf(whine, {}, rate, 5.0, 8.0)) < -10.0);
    }
}

TEST_CASE("hum eliminator: a whine stays taken away under a note, and the note is left alone")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(11.0 * rate);
    // with a single coil's buzz too, which the whines go with
    const std::vector<float> hum = buzz(rate, 60.0, length, 0.004);
    const std::vector<float> whine = whines(rate, length);
    const std::vector<float> notes = guitar(rate, length, { { 7.0, 3.0, 220.0 } });
    const std::vector<float> hiss = noise(length, 3e-5);
    const std::vector<float> in = sum({ &hum, &whine, &notes, &hiss });
    // the whine's share of what comes out: the output less the output without the whine
    const std::vector<float> out = eliminate(in, rate);
    const std::vector<float> without = eliminate(sum({ &hum, &notes, &hiss }), rate);
    std::vector<float> left(length);
    for (size_t i = 0; i < length; ++i)
        left[i] = out[i] - without[i];
    // the first second and a half of the note: still taken away; then faded out, never more than it was
    CHECK(db(highRmsOf(left, {}, rate, 7.1, 8.4) / highRmsOf(whine, {}, rate, 7.1, 8.4)) < -10.0);
    for (double t = 7.0; t + 0.5 <= 11.0; t += 0.5)
    {
        CAPTURE(t);
        CHECK(highRmsOf(left, {}, rate, t, t + 0.5) < 1.26 * highRmsOf(whine, {}, rate, t, t + 0.5));
    }
}

TEST_CASE("hum eliminator: a long note on a quiet pickup isn't learnt as hum")
{
    // a humbucker: hardly any hum. A note held for six seconds, then nothing: what comes out after it is what went in
    // (the floor once rose fast under such a note, the note was learnt, and taken away after it ended, adding noise)
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(10.0 * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length, 0.005, 3);
    std::vector<float> faint(length);
    for (size_t i = 0; i < length; ++i)
        faint[i] = 0.02f * hum[i]; // -106 dB
    std::vector<float> notes(length, 0.0f);
    for (size_t i = static_cast<size_t>(1.0 * rate); i < static_cast<size_t>(7.0 * rate); ++i)
    {
        const double t = static_cast<double>(i) / rate - 1.0;
        const double env = 0.01 * std::exp(-t / 6.0) * std::min(1.0, (6.0 - t) / 0.01);
        notes[i] = static_cast<float>(env * (std::sin(2.0 * M_PI * 120.2 * t) + 0.3 * std::sin(2.0 * M_PI * 360.6 * t)));
    }
    const std::vector<float> hiss = noise(length, 3e-6);
    const std::vector<float> in = sum({ &faint, &notes, &hiss });
    const std::vector<float> clean = sum({ &notes, &hiss });
    const std::vector<float> out = eliminate(in, rate);
    // no more left than the faint hum itself (it added 10 dB over it)
    CHECK(rmsOf(out, clean, rate, 7.05, 9.0) < rmsOf(faint, {}, rate, 7.05, 9.0));
}

TEST_CASE("hum eliminator: under a long note whose highs have died away, the buzz is followed in its highs")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(10.0 * rate);
    const std::vector<float> notes = guitar(rate, length, { { 2.0, 6.0, 146.83 } });
    const std::vector<float> hum = buzz(rate, 60.0, length, 0.012);
    const std::vector<float> hiss = noise(length, 3e-5);
    const std::vector<float> in = sum({ &notes, &hum, &hiss });
    const std::vector<float> clean = sum({ &notes, &hiss });
    const std::vector<float> out = eliminate(in, rate);
    // well into the note, where it used to have faded the subtraction out
    CHECK(db(rmsOf(out, clean, rate, 4.0, 7.5) / rmsOf(hum, {}, rate, 4.0, 7.5)) < -6.0);
}

namespace {

// A guitar being turned about in the room: the hum's a changing mix of the field's directions, each its own waveform
// (the owner's recordings, 2026-12-24: 15 dB from its quietest to its loudest). level: how loud it is, against one of them
struct Turning {
    std::vector<float> hum, level;
};

Turning turning(double rate, size_t length, double drift = 0.003)
{
    const std::vector<float> field[3] = { buzz(rate, 60.0, length, drift, 1), buzz(rate, 60.0, length, drift, 7),
                                          buzz(rate, 60.0, length, drift, 13) };
    Turning t { std::vector<float>(length), std::vector<float>(length) };
    for (size_t i = 0; i < length; ++i)
    {
        const double at = static_cast<double>(i) / rate;
        const double w[3] = { std::sin(2.0 * M_PI * 0.23 * at + 0.5), 0.8 * std::sin(2.0 * M_PI * 0.31 * at + 2.0),
                              0.5 * std::sin(2.0 * M_PI * 0.47 * at + 4.0) };
        double s = 0.0, power = 0.0;
        for (int k = 0; k < 3; ++k)
        {
            s += w[k] * field[k][i];
            power += w[k] * w[k];
        }
        t.hum[i] = static_cast<float>(s);
        t.level[i] = static_cast<float>(std::sqrt(power));
    }
    return t;
}

} // namespace

TEST_CASE("hum eliminator: learnt while the guitar was turned about, the hum goes whichever way it points")
{
    // (owner, 2026-12-24: "kind of like how we calibrate a compass")
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(24.0 * rate);
    const Turning t = turning(rate, length);
    const std::vector<float> hiss = noise(length, 1e-5);
    const std::vector<float> notes = guitar(rate, length, { { 17.0, 2.5, 110.0 }, { 17.0, 2.5, 164.81 }, { 20.0, 1.5, 246.94 } });
    const std::vector<float> clean = sum({ &notes, &hiss });
    std::vector<float> io = sum({ &t.hum, &notes, &hiss });
    auto block = subtractor(rate);
    float meter = 0.0f;
    int allocations = 0;
    {
        AllocationGuard guard;
        for (size_t i = 0; i + 128 <= length; i += 128)
        {
            const double at = static_cast<double>(i) / rate;
            if (at >= 12.0 && meter == 0.0f)
            {
                meter = block->meter();
                block->setParam(kHumParamLearning, 1.0f); // from here on it learns nothing more
            }
            float* p[1] = { io.data() + i };
            block->process(p, 1, 128);
        }
        allocations = guard.count();
    }
    CHECK(allocations == 0);
    CHECK(meter == doctest::Approx(100.0f)); // turning it never stopped the learning
    for (double at = 12.0; at < 17.0; at += 0.5)
    {
        CAPTURE(at);
        CHECK(db(rmsOf(io, clean, rate, at, at + 0.5) / rmsOf(t.hum, {}, rate, at, at + 0.5)) < -10.0);
    }
    CHECK(db(rmsOf(io, clean, rate, 12.0, 17.0) / rmsOf(t.hum, {}, rate, 12.0, 17.0)) < -14.0);
    // and under notes, with the guitar still moving
    CHECK(db(rmsOf(io, clean, rate, 17.0, 22.0) / rmsOf(t.hum, {}, rate, 17.0, 22.0)) < -10.0);
    CHECK(db(rmsOf(io, clean, rate, 22.0, 24.0) / rmsOf(t.hum, {}, rate, 22.0, 24.0)) < -14.0);
}

TEST_CASE("hum eliminator: Hiss turns down what's left between notes, and leaves the notes alone")
{
    for (const double rate : { 48000.0, 96000.0 })
    {
        CAPTURE(rate);
        const size_t length = static_cast<size_t>(20.0 * rate);
        const Turning t = turning(rate, length);
        // noise that comes through the same coil: louder as the hum is, and in bursts at fixed points of the cycle
        std::vector<float> rush = noise(length, 6e-5, 21);
        const std::vector<float> crackle = bursts(rate, 60.0, length, 3e-4);
        for (size_t i = 0; i < length; ++i)
            rush[i] = t.level[i] * (rush[i] + crackle[i]);
        const std::vector<float> notes = guitar(rate, length, { { 15.0, 2.0, 196.0 }, { 15.0, 2.0, 246.94 } });
        const std::vector<float> in = sum({ &t.hum, &rush, &notes });
        auto run = [&](float amount) {
            auto block = createWithDefaults(kHumEliminatorBlockDescriptor, rate);
            block->setParam(kHumParamHiss, amount);
            std::vector<std::vector<float>> io { in };
            int allocations = 0;
            runBlock(*block, io, 128, &allocations);
            CHECK(allocations == 0);
            return io[0];
        };
        const std::vector<float> with = run(100.0f), without = run(0.0f);
        // between notes, wherever the guitar points
        for (double at = 11.0; at < 15.0; at += 0.5)
        {
            CAPTURE(at);
            CHECK(db(highRmsOf(with, {}, rate, at, at + 0.5) / highRmsOf(without, {}, rate, at, at + 0.5)) < -7.0);
        }
        // a note's attack as it was, and its highs as loud as they were for as long as they stand over the noise
        CHECK(highRmsOf(with, without, rate, 15.0, 15.2) < 0.02 * highRmsOf(notes, {}, rate, 15.0, 15.2));
        for (double at = 15.0; at < 16.0; at += 0.25)
        {
            CAPTURE(at);
            CHECK(std::abs(db(highRmsOf(with, {}, rate, at, at + 0.25) / highRmsOf(without, {}, rate, at, at + 0.25))) < 0.4);
        }
    }
}

TEST_CASE("hum eliminator: a humbucker's quiet counts as learned, and nothing it plays changes")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(18.0 * rate);
    std::vector<float> in = noise(length, 6e-6); // -104 dB: an interface's own
    // the guitar bumped now and then, as when it's turned about: low thumps
    for (const double at : { 2.0, 4.5, 7.0 })
        for (size_t i = 0; i < static_cast<size_t>(0.1 * rate); ++i)
        {
            const double x = static_cast<double>(i) / rate;
            in[static_cast<size_t>(at * rate) + i] += static_cast<float>(2e-5 * std::sin(2.0 * M_PI * 70.0 * x) * std::sin(M_PI * x / 0.1));
        }
    const std::vector<float> notes = guitar(rate, length, { { 14.0, 3.0, 120.0 }, { 14.0, 3.0, 180.0 } }); // (on the mains')
    in = sum({ &in, &notes });
    auto block = createWithDefaults(kHumEliminatorBlockDescriptor, rate);
    std::vector<float> io(in.begin(), in.begin() + static_cast<long>(13.0 * rate));
    runPressing(*block, io, rate, {});
    CHECK(block->meter() == doctest::Approx(100.0f));
    std::vector<float> rest(in.begin() + static_cast<long>(13.0 * rate), in.end());
    runPressing(*block, rest, rate, {});
    io.insert(io.end(), rest.begin(), rest.end());
    CHECK(io == in);
    CHECK(block->learnt().is_null()); // no hum to keep
}

TEST_CASE("hum eliminator: on the owner's recordings, turned every way (2026-12-24)")
{
    auto load = [](const char* name) {
        const auto file = readAudioFile(std::string(LUNAR_RIG_RECORDINGS) + "/hum/" + name + ".flac");
        REQUIRE(file.has_value());
        auto audio = decodeAudio(*file, 60.0);
        REQUIRE(audio.has_value());
        REQUIRE(audio->sampleRate == 48000.0);
        return audio->pcm;
    };
    const double rate = 48000.0;
    // from 100 Hz up: under 50 Hz the recordings hold a rumble that's no hum, most of it below 20 Hz
    auto audible = [rate](std::vector<float> y) {
        Biquad cut[2];
        for (Biquad& f : cut)
            f.setHighPass(rate, 100.0);
        for (float& v : y)
            v = cut[1].process(cut[0].process(v));
        return y;
    };
    // quiet and unplayed: the single coil's hum and hiss, while the guitar is moved about
    struct Pickup {
        const char *moving, *riff;
        double gap; // s: nothing sounds in the riff for 0.3 s from here (later, a string is touched before the first note)
    };
    for (const Pickup& p : { Pickup { "moving-bridge-single-coil", "riff-bridge-single-coil", 0.2 },
                             Pickup { "moving-neck-single-coil", "riff-neck-single-coil", 0.5 } })
    {
        CAPTURE(std::string(p.moving));
        const auto still = load(p.moving), riff = load(p.riff);
        std::vector<std::vector<float>> x(1, still);
        x[0].insert(x[0].end(), riff.begin(), riff.end());
        const std::vector<float> in = x[0];
        auto block = createWithDefaults(kHumEliminatorBlockDescriptor, rate);
        runBlock(*block, x);
        // learnt in the first seconds, and gone from then on, however the guitar is turned
        const double length = static_cast<double>(still.size()) / rate;
        const auto was = audible(in), is = audible(x[0]);
        CHECK(db(rmsOf(is, {}, rate, 13.0, length - 0.5) / rmsOf(was, {}, rate, 13.0, length - 0.5)) < -12.0);
        // the riff after it: its gaps as quiet, its notes as loud
        CHECK(db(rmsOf(is, {}, rate, length + p.gap, length + p.gap + 0.3)
                 / rmsOf(was, {}, rate, length + p.gap, length + p.gap + 0.3)) < -5.0);
        CHECK(std::fabs(db(rmsOf(x[0], {}, rate, length + 1.5, length + 4.0)
                           / rmsOf(in, {}, rate, length + 1.5, length + 4.0))) < 0.05);
    }
    // a humbucker, with nothing to take away, comes through bit for bit
    std::vector<std::vector<float>> x(1, load("moving-neck-humbucker"));
    const auto riff = load("riff-neck-humbucker");
    x[0].insert(x[0].end(), riff.begin(), riff.end());
    const std::vector<float> in = x[0];
    auto block = createWithDefaults(kHumEliminatorBlockDescriptor, rate);
    runBlock(*block, x);
    CHECK(x[0] == in);
}

TEST_CASE("hum eliminator: digital silence isn't learnt from")
{
    auto block = createWithDefaults(kHumEliminatorBlockDescriptor, 48000.0);
    std::vector<std::vector<float>> io { std::vector<float>(static_cast<size_t>(12.0 * 48000.0), 0.0f) };
    runBlock(*block, io, 128);
    CHECK(block->meter() == 0.0f);
}

TEST_CASE("hum eliminator: a profile from before 2026-12-24 still works")
{
    // version 1: one cycle of the hum, 1024 points, 16-bit in base64
    constexpr double rate = 48000.0;
    const std::vector<float> cycle = buzz(1024.0 * 60.0, 60.0, 1024, 0.0, 1);
    float peak = 0.0f;
    for (const float v : cycle)
        peak = std::max(peak, std::abs(v));
    std::string bytes;
    for (const float v : cycle)
    {
        const auto n = static_cast<uint16_t>(static_cast<int16_t>(std::lround(v / peak * 32767.0f)));
        bytes += static_cast<char>(n & 255);
        bytes += static_cast<char>(n >> 8);
    }
    const char* const digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    for (size_t i = 0; i < bytes.size(); i += 3)
    {
        uint32_t v = 0;
        for (size_t k = 0; k < 3; ++k)
            v = v << 8 | (i + k < bytes.size() ? static_cast<uint8_t>(bytes[i + k]) : 0u);
        for (size_t k = 0; k < 4; ++k)
            text += i + k > bytes.size() ? '=' : digits[v >> (18 - 6 * k) & 63];
    }
    const nlohmann::json old = { { "version", 1 }, { "mains", 60 },
        { "channels", { { { "hz", 60.0 }, { "peak", peak }, { "template", text }, { "tones", { { 3846.3, 2.4e-5 } } } } } } };
    CHECK(humLearntLayers(old) == 1);

    const size_t length = static_cast<size_t>(4.0 * rate);
    const std::vector<float> hum = buzz(rate, 60.0, length, 0.004, 1);
    const std::vector<float> hiss = noise(length, 3e-5);
    auto block = subtractor(rate);
    REQUIRE(block->configure({ { kLearntKey, old } }));
    block->setParam(kHumParamLearning, 1.0f);
    std::vector<std::vector<float>> io { sum({ &hum, &hiss }) };
    runBlock(*block, io, 128);
    CHECK(block->meter() == doctest::Approx(100.0f));
    CHECK(db(rmsOf(io[0], hiss, rate, 1.0, 4.0) / rmsOf(hum, {}, rate, 1.0, 4.0)) < -15.0);
    CHECK(block->learnt()["version"] == 2);
    // and one learnt now is joined to it
    const HumStack more = stackHumLearnt(old, block->learnt());
    CHECK(more.error == HumStack::Error::None);
    CHECK(more.joined == 1);
}

TEST_CASE("Hum Eliminator blocks are retired: the first one on gives the global pedal its settings")
{
    using namespace lunarrig;
    const BlockDescriptor& type = kHumEliminatorBlockDescriptor;
    auto humBlock = [&](int slot, float amount, bool bypass, const char* profile) {
        BlockState block;
        block.typeId = type.typeId;
        block.slot = slot;
        block.bypass = bypass;
        for (int p = 0; p < type.numParams; ++p)
            block.params[static_cast<size_t>(p)] = type.params[p].toNormalized(type.params[p].def);
        block.params[kHumParamAmount] = type.params[kHumParamAmount].toNormalized(amount);
        block.config = { { "profile", profile } };
        return block;
    };
    ChainState chain;
    BlockState gain;
    gain.typeId = "test.gain";
    gain.slot = 0;
    chain.blocks.push_back(gain);
    chain.blocks.push_back(humBlock(1, 40.0f, true, "off"));
    chain.blocks.push_back(humBlock(2, 70.0f, false, "first on"));
    chain.blocks.push_back(humBlock(3, 90.0f, false, "second on"));
    chain.midi.push_back({ 0, 20, slotBypassParam(2), false });
    chain.midi.push_back({ 0, 21, slotBypassParam(3), false }); // the same control once moved: dropped
    chain.midi.push_back({ 0, 22, slotParam(0, 0), false });

    const std::optional<RetiredPedal> retired = retireHumEliminators(chain);
    REQUIRE(retired);
    CHECK(retired->config["profile"] == "first on");
    const int pedal = pedalSlot(kHumPedal);
    bool sawBypass = false, sawAmount = false;
    for (const HostValue& v : retired->values)
    {
        if (v.param == slotBypassParam(pedal))
        {
            sawBypass = true;
            CHECK(v.value == 0.0f);
        }
        if (v.param == slotParam(pedal, kHumParamAmount))
        {
            sawAmount = true;
            CHECK(type.params[kHumParamAmount].toValue(v.value) == doctest::Approx(70.0f).epsilon(0.01));
        }
    }
    CHECK(sawBypass);
    CHECK(sawAmount);
    REQUIRE(chain.blocks.size() == 1);
    CHECK(chain.blocks[0].typeId == "test.gain");
    REQUIRE(chain.midi.size() == 2);
    CHECK(chain.midi[0].param == slotBypassParam(pedal));
    CHECK(chain.midi[1].param == slotParam(0, 0));

    ChainState none;
    none.blocks.push_back(gain);
    CHECK_FALSE(retireHumEliminators(none));
}

TEST_CASE("the global pedals' configs travel with the chain state")
{
    using namespace lunarrig;
    ChainState chain;
    chain.pedals[kHumPedal] = { { "profile", "Boden 7 Neck" } };
    const std::optional<ChainState> parsed = ChainState::fromJson(chain.toJson());
    REQUIRE(parsed);
    const ChainState& back = *parsed;
    CHECK(back.pedals[kHumPedal]["profile"] == "Boden 7 Neck");
    CHECK((back.pedals[kRetunePedal].is_null() || back.pedals[kRetunePedal].empty()));
}

namespace {

// What a block learns from `seconds` of a hum (a pickup's), with hiss
nlohmann::json learnHum(const std::vector<float>& hum, double rate, double seconds = kLearnTime)
{
    auto block = subtractor(rate);
    const std::vector<float> hiss = noise(hum.size(), 3e-5, 11);
    std::vector<float> io = sum({ &hum, &hiss });
    io.resize(static_cast<size_t>(seconds * rate));
    runPressing(*block, io, rate, {});
    return nlohmann::json::parse(block->learnt().dump()); // as a file keeps it
}

} // namespace

TEST_CASE("hum profiles: stacking another pickup's hum onto a profile")
{
    constexpr double rate = 48000.0;
    const size_t length = static_cast<size_t>(kLearnTime * rate);
    const nlohmann::json neck = learnHum(buzz(rate, 60.0, length, 0.01, 1), rate);
    const nlohmann::json bridge = learnHum(buzz(rate, 60.0, length, 0.01, 7), rate);
    REQUIRE(neck.is_object());
    REQUIRE(bridge.is_object());
    CHECK(humLearntLayers(neck) == 1);
    CHECK(humProfileLayers(neck) == 1);

    const HumStack both = stackHumLearnt(neck, bridge);
    REQUIRE(both.error == HumStack::Error::None);
    CHECK(both.layers == 2);
    CHECK(both.added == 1);
    CHECK(both.joined == 0);
    CHECK(humLearntLayers(both.learnt) == 2);
    CHECK(humProfileLayers(both.learnt) == 2);
    CHECK(humProfileMains(both.learnt) == 60.0);
    // the first layer stays where a single profile's hum is
    CHECK(both.learnt["channels"].size() == 1);

    // the same hum learnt again is joined to its layer instead of adding one
    const nlohmann::json neckAgain = learnHum(buzz(rate, 60.0, length, 0.01, 1), rate);
    const HumStack again = stackHumLearnt(both.learnt, neckAgain);
    REQUIRE(again.error == HumStack::Error::None);
    CHECK(again.layers == 2);
    CHECK(again.added == 0);
    CHECK(again.joined == 1);
    // a stacked profile onto another: each of its layers
    const nlohmann::json middle = learnHum(buzz(rate, 60.0, length, 0.01, 13), rate);
    const HumStack three = stackHumLearnt(middle, both.learnt);
    REQUIRE(three.error == HumStack::Error::None);
    CHECK(three.layers == 3);
    CHECK(three.added == 2);

    // a profile holds at most kHumMaxLayers
    nlohmann::json full = neck;
    for (unsigned seed = 20; humLearntLayers(full) < kHumMaxLayers; ++seed)
    {
        const HumStack more = stackHumLearnt(full, learnHum(buzz(rate, 60.0, length, 0.01, seed), rate));
        REQUIRE(more.error == HumStack::Error::None);
        full = more.learnt;
    }
    CHECK(stackHumLearnt(full, middle).error == HumStack::Error::Full);
    // and a block takes them all, and saves them all again
    {
        auto block = subtractor(rate);
        REQUIRE(block->configure({ { kLearntKey, full } }));
        CHECK(humLearntLayers(block->learnt()) == kHumMaxLayers);
    }

    // a 50 Hz hum onto a 60 Hz one: refused
    nlohmann::json fiftyLearnt;
    {
        auto block = subtractor(rate);
        block->setParam(kHumParamMains, 1.0f);
        std::vector<float> io = buzz(rate, 50.0, length, 0.01, 3);
        runPressing(*block, io, rate, {});
        fiftyLearnt = block->learnt();
    }
    REQUIRE(humProfileMains(fiftyLearnt) == 50.0);
    CHECK(stackHumLearnt(neck, fiftyLearnt).error == HumStack::Error::Mains);

    // anything that doesn't check out
    CHECK(stackHumLearnt(neck, nlohmann::json::object()).error == HumStack::Error::Invalid);
    CHECK(stackHumLearnt("nonsense", neck).error == HumStack::Error::Invalid);
    nlohmann::json badStack = both.learnt;
    badStack["stack"][0]["channels"][0]["shapes"][0]["data"] = "AAAA";
    CHECK(humLearntLayers(badStack) == 0);
    CHECK(stackHumLearnt(badStack, neck).error == HumStack::Error::Invalid);
    nlohmann::json tooMany = full;
    tooMany["stack"].push_back(tooMany["stack"][0]);
    CHECK(humLearntLayers(tooMany) == 0);
    {
        auto block = subtractor(rate);
        block->configure({ { kLearntKey, badStack } });
        CHECK(block->learnt().is_null());
    }
}

TEST_CASE("hum eliminator: a stacked profile takes away whichever pickup's hum it hears")
{
    constexpr double rate = 48000.0;
    const size_t learnLength = static_cast<size_t>(kLearnTime * rate);
    const nlohmann::json neck = learnHum(buzz(rate, 60.0, learnLength, 0.01, 1), rate);
    const nlohmann::json bridge = learnHum(buzz(rate, 60.0, learnLength, 0.01, 7), rate);
    const HumStack both = stackHumLearnt(neck, bridge);
    REQUIRE(both.error == HumStack::Error::None);

    // the pickup switched: neck, bridge, neck again, with notes between
    const size_t length = static_cast<size_t>(18.0 * rate);
    const std::vector<float> neckHum = buzz(rate, 60.0, length, 0.01, 1);
    const std::vector<float> bridgeHum = buzz(rate, 60.0, length, 0.01, 7);
    std::vector<float> hum(length);
    for (size_t i = 0; i < length; ++i)
    {
        const double t = static_cast<double>(i) / rate;
        hum[i] = t >= 6.0 && t < 12.0 ? bridgeHum[i] : neckHum[i];
    }
    const std::vector<float> hiss = noise(length, 3e-5);
    const std::vector<float> notes = guitar(rate, length, { { 3.0, 1.5, 110.0 }, { 9.0, 1.5, 196.0 }, { 15.0, 1.5, 147.0 } });
    const std::vector<float> in = sum({ &hum, &hiss, &notes });

    auto run = [&](const nlohmann::json& learnt) {
        auto block = subtractor(rate);
        REQUIRE(block->configure({ { kLearntKey, learnt } }));
        block->setParam(kHumParamLearning, 1.0f); // as loading a profile sets it
        std::vector<std::vector<float>> io { in };
        int allocations = 0;
        runBlock(*block, io, 128, &allocations);
        CHECK(allocations == 0);
        // (learning never changes a stacked profile)
        CHECK(humLearntLayers(block->learnt()) == humLearntLayers(learnt));
        return io[0];
    };
    const std::vector<float> stacked = run(both.learnt);
    const std::vector<float> single = run(neck);
    // the hum left, against the hum that came in, in quiet stretches a second or so after each switch
    auto left = [&](const std::vector<float>& out, double from, double to) {
        return db(rmsOf(out, hiss, rate, from, to) / rmsOf(hum, {}, rate, from, to));
    };
    for (const auto& [from, to] : { std::pair { 1.0, 3.0 }, std::pair { 7.0, 9.0 }, std::pair { 10.8, 12.0 },
                                    std::pair { 13.0, 15.0 }, std::pair { 17.0, 18.0 } })
    {
        CAPTURE(from);
        CHECK(left(stacked, from, to) < -15.0);
    }
    // the neck's profile alone does nothing for the bridge
    CHECK(left(single, 7.0, 9.0) > -6.0);
    CHECK(left(single, 1.0, 3.0) < -15.0);
    // and the notes come through as they were
    CHECK(db(rmsOf(stacked, sum({ &hiss, &notes }), rate, 3.0, 4.5) / rmsOf(notes, {}, rate, 3.0, 4.5)) < -20.0);
}

TEST_CASE("hum eliminator: a stacked profile doesn't keep a loud pickup's hum on a much quieter one")
{
    constexpr double rate = 48000.0;
    const size_t learnLength = static_cast<size_t>(kLearnTime * rate);
    // the second position's coils mostly cancel the hum: 12 dB quieter
    auto quieter = [](std::vector<float> v) {
        for (float& s : v)
            s *= 0.25f;
        return v;
    };
    const nlohmann::json loud = learnHum(buzz(rate, 60.0, learnLength, 0.01, 1), rate);
    const nlohmann::json quiet = learnHum(quieter(buzz(rate, 60.0, learnLength, 0.01, 7)), rate);
    const HumStack both = stackHumLearnt(loud, quiet);
    REQUIRE(both.error == HumStack::Error::None);
    REQUIRE(both.layers == 2);

    const size_t length = static_cast<size_t>(10.0 * rate);
    const std::vector<float> loudHum = buzz(rate, 60.0, length, 0.01, 1);
    const std::vector<float> quietHum = quieter(buzz(rate, 60.0, length, 0.01, 7));
    std::vector<float> hum(length);
    for (size_t i = 0; i < length; ++i)
        hum[i] = static_cast<double>(i) / rate < 4.0 ? loudHum[i] : quietHum[i];
    const std::vector<float> hiss = noise(length, 3e-5);
    const std::vector<float> in = sum({ &hum, &hiss });
    auto run = [&](const nlohmann::json& learnt) {
        auto block = subtractor(rate);
        REQUIRE(block->configure({ { kLearntKey, learnt } }));
        block->setParam(kHumParamLearning, 1.0f);
        std::vector<std::vector<float>> io { in };
        runBlock(*block, io, 128);
        return io[0];
    };
    const std::vector<float> stacked = run(both.learnt);
    const std::vector<float> loudOnly = run(loud);
    const std::vector<float> quietOnly = run(quiet);
    auto left = [&](const std::vector<float>& out, double from, double to) {
        return db(rmsOf(out, hiss, rate, from, to) / rmsOf(hum, {}, rate, from, to));
    };
    // the loud pickup's hum taken away
    CHECK(left(stacked, 2.0, 4.0) < -15.0);
    // on the quiet one, the loud pickup's hum doesn't stay to add to it (it only takes away as much of each shape as it
    // hears), and the quiet pickup's layer takes its hum away as well as its own profile does
    CHECK(left(loudOnly, 5.0, 10.0) < 0.5);
    CHECK(left(stacked, 5.0, 10.0) < -8.0);
    CHECK(left(stacked, 5.0, 10.0) < left(quietOnly, 5.0, 10.0) + 1.5);
}
