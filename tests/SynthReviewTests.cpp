// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The synths against what they're modelled on (2026-12-25; docs/Architecture.md 4.11, "The Synths, reviewed"): each of these
// failed on the synths before

#include "TestSupport.hpp"

#include "engine/blocks/MoreSynthBlocks.hpp"
#include "engine/blocks/SynthBlock.hpp"
#include "engine/blocks/SynthBlocks.hpp"
#include "engine/blocks/TrackedSynth.hpp"
#include "engine/dsp/Biquad.hpp"
#include "state/ChainMigration.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

using namespace lunarrig;

namespace {

constexpr double kRate = 48000.0;
using Signal = std::vector<std::vector<float>>;

size_t ms(double milliseconds) { return static_cast<size_t>(milliseconds / 1000.0 * kRate); }
double db(double ratio) { return 20.0 * std::log10(std::max(1e-12, ratio)); }

// A picked string at `peak`, six partials, dying away (0: held)
std::vector<float> string(double hz, double peak, double seconds, double decaySeconds = 0.0)
{
    std::vector<float> x(static_cast<size_t>(seconds * kRate));
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double t = static_cast<double>(i) / kRate;
        double y = 0.0;
        for (int h = 1; h <= 6; ++h)
            y += std::sin(2.0 * M_PI * hz * h * t + 0.9 * h) / h;
        x[i] = static_cast<float>(0.55 * peak * y * (decaySeconds > 0.0 ? std::exp(-t / decaySeconds) : 1.0));
    }
    return x;
}

// Runs a block of this type with these controls (by name; real values) on `x`
Signal play(const BlockDescriptor& type, std::vector<float> x, const std::map<std::string, float>& controls, bool poly = false, int channels = 1)
{
    auto block = testing::createWithDefaults(type, kRate);
    BlockState fresh;
    fresh.typeId = type.typeId;
    markMigrated(fresh);
    nlohmann::json config = fresh.config.is_object() ? fresh.config : nlohmann::json::object();
    config["poly"] = poly;
    block->configure(config);
    size_t found = 0;
    for (int p = 0; p < type.numParams; ++p)
        if (const auto it = controls.find(type.params[static_cast<size_t>(p)].name); it != controls.end())
        {
            block->setParam(p, it->second);
            ++found;
        }
    REQUIRE(found == controls.size());
    Signal signal(static_cast<size_t>(channels), x);
    int allocations = 0;
    testing::runBlock(*block, signal, 128, &allocations);
    CHECK(allocations == 0);
    return signal;
}

// The spectrum of x[from, from + 2^15) through a window whose own skirts are below -100 dB: the level at a frequency
struct Spectrum {
    std::vector<double> window;
    const std::vector<float>& x;
    size_t from, n;

    Spectrum(const std::vector<float>& signal, size_t start, size_t length) : window(length), x(signal), from(start), n(length)
    {
        // (a five-term cosine window)
        static constexpr double a[] = { 0.3635819, 0.4891775, 0.1365995, 0.0106411 };
        double sum = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            const double t = 2.0 * M_PI * static_cast<double>(i) / static_cast<double>(n);
            window[i] = a[0] - a[1] * std::cos(t) + a[2] * std::cos(2.0 * t) - a[3] * std::cos(3.0 * t);
            sum += window[i];
        }
        for (double& w : window)
            w *= 2.0 / sum;
    }

    double at(double hz) const
    {
        const double w = 2.0 * M_PI * hz / kRate, c = std::cos(w), s = std::sin(w);
        double re = 0.0, im = 0.0, pc = 1.0, ps = 0.0;
        for (size_t i = 0; i < n; ++i)
        {
            const double v = window[i] * x[from + i];
            re += v * pc;
            im += v * ps;
            const double next = pc * c - ps * s;
            ps = ps * c + pc * s;
            pc = next;
        }
        return std::sqrt(re * re + im * im);
    }
};

// How much of x[from, to) is above `hz`
double highShare(const std::vector<float>& x, double hz, size_t from, size_t to)
{
    Biquad filter[2];
    for (auto& f : filter)
        f.setHighPass(kRate, hz);
    std::vector<float> high(x);
    for (float& v : high)
        v = filter[1].process(filter[0].process(v));
    return testing::rms(high, from, to) / testing::rms(x, from, to);
}

} // namespace

TEST_CASE("the synths' waves don't fold back: nothing between a high note's harmonics")
{
    struct Bright {
        const BlockDescriptor* type;
        std::map<std::string, float> controls;
    };
    const std::vector<Bright> synths {
        { &kSynthBlockDescriptor, { { "Cutoff", 8000.0f }, { "Wave", 1.0f } } },
        { &kAcidSynthBlockDescriptor, { { "Cutoff", 3000.0f }, { "Octave", 2.0f }, { "Resonance", 30.0f } } },
        { &kStringSynthBlockDescriptor, { { "Ensemble", 0.0f }, { "Tone", 12000.0f } } },
        { &kChipSynthBlockDescriptor, { { "Crush", 0.0f }, { "Vibrato", 0.0f } } },
        { &kSyncLeadBlockDescriptor, { { "Env", 0.0f }, { "Sync", 3.0f }, { "Tone", 16000.0f } } },
        { &kPdSynthBlockDescriptor, { { "Detune", 0.0f }, { "Amount", 100.0f } } },
        { &kLaserBlockDescriptor, { { "Dive", 0.0f }, { "Echo", 0.0f } } },
    };
    // (E6, whose 18th harmonic is the last below Nyquist)
    const double hz = 1318.51;
    for (const Bright& synth : synths)
    {
        CAPTURE(std::string(synth.type->typeId));
        const Signal y = play(*synth.type, string(hz, 0.2, 1.2), synth.controls);
        const Spectrum spectrum(y[0], ms(400), 1 << 14);
        double own = 0.0, stray = 0.0;
        for (int h = 1; h <= 4; ++h)
            own = std::max(own, spectrum.at(hz * h));
        for (double f = 100.0; f < 12000.0; f += 11.0)
        {
            // (half the note's harmonics too: an octave down is some synths' own)
            const double nearest = std::round(f / (hz / 2.0)) * hz / 2.0;
            if (std::fabs(f - nearest) > 30.0)
                stray = std::max(stray, spectrum.at(f));
        }
        CHECK(db(stray / own) < -55.0);
    }
}

TEST_CASE("a synth's attack counts from the pick, not from when its note was recognised")
{
    // how a note's amplitude rises to `level` when it was picked `late` ms before it was known
    const auto rise = [](float attackMs, float late, float level) {
        CatchUp catchUp;
        catchUp.prepare(kRate, attackMs);
        catchUp.start(late);
        const float attack = 1.0f - EnvelopeFollower::coef(kRate, attackMs);
        std::vector<float> amp(ms(300.0));
        float now = 0.0f;
        for (float& a : amp)
            a = now += (level - now) * catchUp.step(now, level, attack);
        return amp;
    };
    for (const float attackMs : { 1.0f, 5.0f, 30.0f, 200.0f, 2000.0f })
    {
        CAPTURE(attackMs);
        const auto prompt = rise(attackMs, 0.0f, 0.5f), late = rise(attackMs, 20.0f, 0.5f);
        // known at once, it's the plain attack
        const double expected = 0.5 * (1.0 - std::exp(-50.0 / attackMs));
        CHECK(prompt[ms(50.0)] == doctest::Approx(expected).epsilon(0.02));
        // known 20 ms late, it's where it would have been by then within 10 ms, and goes on from there as it was, never ahead
        CHECK(late[ms(10.0)] > 0.97f * prompt[ms(20.0)]);
        bool ahead = false;
        for (size_t i = 0; i < ms(200.0); ++i)
            ahead = ahead || late[i] > prompt[i + ms(20.0)] + 1e-4f;
        CHECK_FALSE(ahead);
        CHECK(late[ms(100.0)] > 0.98f * prompt[ms(116.0)]);
        // without a jump
        float step = 0.0f;
        for (size_t i = 1; i < late.size(); ++i)
            step = std::max(step, late[i] - late[i - 1]);
        CHECK(step <= 0.5f * (1.0f - EnvelopeFollower::coef(kRate, 1.0)) * 1.001f);
    }

    // and in a synth: half way up Attack x 0.69 after the pick, though the note is only known 10 to 20 ms after it
    const size_t pick = ms(300.0);
    std::vector<float> x(ms(900.0), 0.0f);
    const std::vector<float> note = string(196.0, 0.12, 0.6);
    std::copy(note.begin(), note.begin() + static_cast<std::ptrdiff_t>(x.size() - pick), x.begin() + static_cast<std::ptrdiff_t>(pick));
    for (const bool poly : { false, true })
    {
        CAPTURE(poly);
        const Signal y = play(kSuperSawBlockDescriptor, x, { { "Attack", 100.0f }, { "Mix", 100.0f }, { "Detune", 0.0f } }, poly);
        const double full = testing::rms(y[0], pick + ms(450.0), pick + ms(550.0));
        size_t half = pick;
        while (testing::rms(y[0], half, half + ms(10.2)) < 0.5 * full)
            half += 48;
        const double after = 1000.0 * static_cast<double>(half + ms(5.1) - pick) / kRate;
        CHECK(after > 50.0);
        CHECK(after < 80.0);
    }
}

TEST_CASE("synth: Resonance changes the sound, not the loudness")
{
    // (over a scale: the peak lands on some notes' harmonics and between others')
    std::vector<float> x;
    for (const double hz : { 146.83, 164.81, 174.61, 196.0, 220.0, 246.94, 261.63, 293.66 })
    {
        const std::vector<float> note = string(hz, 0.2, 0.3);
        x.insert(x.end(), note.begin(), note.end());
    }
    double softest = 1e9, loudest = 0.0;
    for (const float q : { 0.5f, 2.0f, 6.0f, 15.0f })
    {
        const Signal y = play(kSynthBlockDescriptor, x, { { "Resonance", q }, { "Cutoff", 600.0f }, { "Env", 0.0f } });
        const double level = testing::rms(y[0], ms(100), x.size());
        softest = std::min(softest, level);
        loudest = std::max(loudest, level);
    }
    CAPTURE(db(loudest / softest));
    CHECK(db(loudest / softest) < 5.0);
}

TEST_CASE("the synths' filters open to your playing, whatever the guitar's level")
{
    for (const BlockDescriptor* type : { &kSynthBlockDescriptor, &kSuperSawBlockDescriptor, &kFoldSynthBlockDescriptor,
                                         &kSubBassBlockDescriptor })
    {
        CAPTURE(std::string(type->typeId));
        // a guitar straight into an interface, and one 18 dB hotter
        const Signal quiet = play(*type, string(196.0, 0.06, 1.2), {}), hot = play(*type, string(196.0, 0.48, 1.2), {});
        const double a = highShare(quiet[0], 1000.0, ms(400), ms(1000)), b = highShare(hot[0], 1000.0, ms(400), ms(1000));
        CAPTURE(db(a));
        CAPTURE(db(b));
        CHECK(std::fabs(db(a / b)) < 2.0);
        // ... and it's still that much louder
        CHECK(db(testing::rms(hot[0], ms(400), ms(1000)) / testing::rms(quiet[0], ms(400), ms(1000))) > 9.0);
    }
}

TEST_CASE("fm and phase distortion: a hard pick is brighter than a soft one")
{
    for (const BlockDescriptor* type : { &kFmSynthBlockDescriptor, &kPdSynthBlockDescriptor })
    {
        CAPTURE(std::string(type->typeId));
        // a hard note, then one 14 dB softer, each dying away the same
        std::vector<float> x = string(196.0, 0.3, 1.0, 0.5);
        const std::vector<float> soft = string(196.0, 0.06, 1.0, 0.5);
        x.insert(x.end(), ms(300), 0.0f);
        x.insert(x.end(), soft.begin(), soft.end());
        const Signal y = play(*type, x, {});
        const double hard = highShare(y[0], 600.0, ms(40), ms(160)), softer = highShare(y[0], 600.0, ms(1340), ms(1460));
        CHECK(hard > 1.25 * softer);
    }
}

TEST_CASE("acid synth: the filter rings at its cutoff, even up high")
{
    for (const float cutoff : { 400.0f, 1500.0f })
    {
        CAPTURE(cutoff);
        const Signal y = play(kAcidSynthBlockDescriptor, string(110.0, 0.2, 1.2),
                              { { "Octave", 2.0f }, { "Env Mod", 0.0f }, { "Accent", 0.0f }, { "Drive", 0.0f }, { "Resonance", 100.0f }, { "Cutoff", cutoff } });
        const Spectrum spectrum(y[0], ms(500), 1 << 14);
        double most = 0.0, at = 0.0;
        for (double f = 220.0; f < 6000.0; f += 110.0)
            if (const double level = spectrum.at(f) * f; level > most) // (against a saw's own slope)
            {
                most = level;
                at = f;
            }
        CHECK(at > 0.85 * cutoff);
        CHECK(at < 1.15 * cutoff);
    }
}

TEST_CASE("acid synth: accents close together climb")
{
    std::vector<float> x;
    for (int k = 0; k < 6; ++k)
    {
        const std::vector<float> pick = string(110.0, 0.3, 0.16, 0.12);
        x.insert(x.end(), pick.begin(), pick.end());
    }
    const auto share = [&](float accent) {
        const Signal y = play(kAcidSynthBlockDescriptor, x, { { "Accent", accent }, { "Octave", 2.0f } });
        return highShare(y[0], 1200.0, ms(5 * 160), ms(6 * 160 - 10)) / highShare(y[0], 1200.0, ms(10), ms(150));
    };
    CHECK(share(100.0f) > 1.25 * share(0.0f));
}

TEST_CASE("string machine: a held key, while the guitar's string dies away")
{
    const std::vector<float> x = string(196.0, 0.3, 3.0, 1.0);
    const Signal y = play(kStringSynthBlockDescriptor, x, { { "Ensemble", 0.0f } });
    const double fell = db(testing::rms(x, ms(2700), ms(2900)) / testing::rms(x, ms(700), ms(900)));
    CHECK(fell < -15.0);
    CHECK(db(testing::rms(y[0], ms(2700), ms(2900)) / testing::rms(y[0], ms(700), ms(900))) > 0.3 * fell);
}

TEST_CASE("sub bass: nothing under what a speaker can play")
{
    // low E, an octave down: the sine under that would be at 20.6 Hz
    const Signal y = play(kSubBassBlockDescriptor, string(82.41, 0.2, 2.0), {});
    const Spectrum spectrum(y[0], ms(600), 1 << 15);
    CHECK(spectrum.at(20.6) < 0.1 * spectrum.at(41.2));
    // where there's room for it, it's there
    const Signal z = play(kSubBassBlockDescriptor, string(164.81, 0.2, 2.0), {});
    const Spectrum higher(z[0], ms(600), 1 << 15);
    CHECK(higher.at(41.2) > 0.3 * higher.at(82.41));
}

TEST_CASE("wavetable: the Vocal table's formants stay where they are")
{
    // halfway: an A, its formants at 800 and 1150 Hz
    for (const double hz : { 110.0, 220.0, 330.0 })
    {
        CAPTURE(hz);
        const Signal y = play(kWavetableBlockDescriptor, string(hz, 0.2, 1.2), { { "Env", 0.0f }, { "Position", 50.0f } });
        const Spectrum spectrum(y[0], ms(400), 1 << 14);
        double most = 0.0, at = 0.0;
        for (int h = 2; h * hz < 5000.0; ++h)
            if (const double level = spectrum.at(h * hz); level > most)
            {
                most = level;
                at = h * hz;
            }
        CHECK(at > 640.0);
        CHECK(at < 1200.0);
    }
}

TEST_CASE("harmonic painter: highs on a low string too")
{
    const Signal y = play(kHarmonicPainterBlockDescriptor, string(82.41, 0.2, 1.2), { { "Tilt", -6.0f }, { "Shimmer", 0.0f }, { "Spread", 0.0f } });
    const Spectrum spectrum(y[0], ms(400), 1 << 14);
    // a saw's: the 60th harmonic, 4.9 kHz, a 60th of the first (there were 32)
    CHECK(std::fabs(db(60.0 * spectrum.at(60 * 82.41) / spectrum.at(82.41))) < 2.5);
}

TEST_CASE("drone keeper: as loud as you play")
{
    const auto drone = [](double peak) {
        const std::vector<float> x = string(110.0, peak, 5.0);
        Signal y = play(kDroneBlockDescriptor, x, { { "Root", 10.0f }, { "Motion", 0.0f } });
        for (size_t i = 0; i < x.size(); ++i)
            y[0][i] -= x[i];
        return db(testing::rms(y[0], ms(4000), ms(4900)) / testing::rms(x, ms(4000), ms(4900)));
    };
    const double quiet = drone(0.06), hot = drone(0.3);
    CHECK(std::fabs(quiet - hot) < 2.0); // (was 14 dB apart)
    CHECK(quiet > -9.0);
    CHECK(quiet < 4.0);
}

TEST_CASE("theremin: the vibrato waits until the note is reached")
{
    // zero crossings' distances, some 40 ms after the note starts and once it's been held
    const Signal y = play(kThereminBlockDescriptor, string(330.0, 0.2, 2.0),
                          { { "Vibrato", 100.0f }, { "Wobble", 0.0f }, { "Timbre", 0.0f }, { "Attack", 1.0f }, { "Glide", 1.0f } });
    const auto swing = [&](size_t from, size_t to) {
        double low = 1e9, high = 0.0, last = -1.0;
        for (size_t i = from; i < to; ++i)
            if (y[0][i - 1] < 0.0f && y[0][i] >= 0.0f)
            {
                const double at = static_cast<double>(i) - y[0][i] / (y[0][i] - y[0][i - 1]);
                if (last > 0.0)
                {
                    low = std::min(low, at - last);
                    high = std::max(high, at - last);
                }
                last = at;
            }
        return 1200.0 * std::log2(high / low);
    };
    const double early = swing(ms(70), ms(160)), late = swing(ms(1200), ms(1800));
    CHECK(late > 70.0);
    CHECK(early < 0.6 * late);
}

TEST_CASE("laser: turning the echo's time doesn't bend it")
{
    // one short zap, then the time jumps while its echo sounds
    auto block = testing::createWithDefaults(kLaserBlockDescriptor, kRate);
    block->configure(nlohmann::json { { "poly", false } });
    block->setParam(kLaserParamDive, 0.0f);
    block->setParam(kLaserParamWave, 0.0f);
    block->setParam(kLaserParamEcho, 100.0f);
    block->setParam(kLaserParamTime, 500.0f);
    block->setParam(kLaserParamRelease, 10.0f);
    std::vector<float> x = string(440.0, 0.3, 0.45);
    x.resize(ms(1500), 0.0f);
    Signal first { std::vector<float>(x.begin(), x.begin() + static_cast<long>(ms(700))) };
    testing::runBlock(*block, first);
    block->setParam(kLaserParamTime, 400.0f);
    Signal rest { std::vector<float>(x.begin() + static_cast<long>(ms(700)), x.begin() + static_cast<long>(ms(900))) };
    testing::runBlock(*block, rest);
    // every whole cycle in the 120 ms after is at the note's pitch, but for the 30 ms of the crossfade
    const std::vector<float>& y = rest[0];
    double last = -1.0;
    int cycles = 0, bent = 0;
    for (size_t i = ms(35); i < ms(120); ++i)
        if (y[i - 1] < 0.0f && y[i] >= 0.0f)
        {
            const double at = static_cast<double>(i) - y[i] / (y[i] - y[i - 1]);
            if (last > 0.0)
            {
                ++cycles;
                bent += std::fabs(kRate / (at - last) - 440.0) > 12.0 ? 1 : 0;
            }
            last = at;
        }
    CHECK(cycles > 20);
    CHECK(bent <= 1);
}

// ---------------------------------------------------------------------------------------------------------------------
// What the Chip Synth got (owner, 2026-12-25: "it could be fun to give it some extra features")

#ifndef LUNAR_RIG_OLD_SYNTHS

namespace {
// Plain: a square, nothing moving
std::map<std::string, float> chip(std::map<std::string, float> more)
{
    std::map<std::string, float> all { { "Wave", 2.0f }, { "Crush", 0.0f }, { "Vibrato", 0.0f } };
    for (const auto& [name, value] : more)
        all[name] = value;
    return all;
}

std::vector<float> chordOf(const std::vector<double>& notes, double seconds)
{
    std::vector<float> x(static_cast<size_t>(seconds * kRate));
    for (const double hz : notes)
    {
        const std::vector<float> one = string(hz, 0.12, seconds);
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += one[i];
    }
    return x;
}
} // namespace

TEST_CASE("chip synth: every wave is on the note, as loud as the others, and none has a DC thump")
{
    double softest = 1e9, loudest = 0.0;
    for (int wave = 0; wave < kChipWaveCount; ++wave)
    {
        CAPTURE(wave);
        const Signal y = play(kChipSynthBlockDescriptor, string(220.0, 0.2, 1.2), chip({ { "Wave", static_cast<float>(wave) } }));
        const double level = testing::rms(y[0], ms(400), ms(1000));
        softest = std::min(softest, level);
        loudest = std::max(loudest, level);
        const Spectrum spectrum(y[0], ms(400), 1 << 14);
        CHECK(spectrum.at(220.0) > 0.01);
        CHECK(spectrum.at(233.0) < 0.1 * spectrum.at(220.0));
        double mean = 0.0;
        for (size_t i = ms(400); i < ms(1000); ++i)
            mean += y[0][i];
        CHECK(std::fabs(mean / static_cast<double>(ms(600))) < 0.05 * level);
    }
    CHECK(db(loudest / softest) < 6.0);
}

TEST_CASE("chip synth: duty moves a pulse's width")
{
    // a square has no second harmonic; a thinner pulse has one
    const auto second = [](float duty, size_t from, size_t length) {
        const Signal y = play(kChipSynthBlockDescriptor, string(440.0, 0.2, 2.5), chip({ { "Duty", duty } }));
        const Spectrum spectrum(y[0], from, length);
        return spectrum.at(880.0) / spectrum.at(440.0);
    };
    CHECK(second(kChipDutySteady, ms(400), 1 << 14) < 0.02);
    CHECK(second(kChipDutyPick, ms(400), 1 << 14) < 0.02);
    // (Step: four frames of each, 67 ms)
    double least = 1e9, most = 0.0;
    for (int k = 0; k < 16; ++k)
    {
        const double h2 = second(kChipDutyStep, ms(400 + 17 * k), ms(25));
        least = std::min(least, h2);
        most = std::max(most, h2);
    }
    CHECK(least < 0.15);
    CHECK(most > 0.5);
    CHECK(second(kChipDutySweep, ms(200), 1 << 16) > 0.05);
}

TEST_CASE("chip synth: the second voice")
{
    const auto at = [](float voice, double hz) {
        const Signal y = play(kChipSynthBlockDescriptor, string(440.0, 0.2, 1.2), chip({ { "2nd Voice", voice }, { "Wave", 3.0f } }));
        return Spectrum(y[0], ms(400), 1 << 15).at(hz);
    };
    CHECK(at(kChipSecondOctave, 880.0) > 5.0 * at(kChipSecondOff, 880.0));
    CHECK(at(kChipSecondFifth, 659.26) > 20.0 * at(kChipSecondOff, 659.26));
    CHECK(at(kChipSecondBass, 220.0) > 20.0 * at(kChipSecondOff, 220.0));
    CHECK(at(kChipSecondDetune, 440.0 * 1.0057) > 0.4 * at(kChipSecondDetune, 440.0));
    // in stereo, neither side silent
    const Signal y = play(kChipSynthBlockDescriptor, string(440.0, 0.2, 1.2), chip({ { "2nd Voice", 2.0f } }), false, 2);
    CHECK(y[0] != y[1]);
    CHECK(std::fabs(db(testing::rms(y[0], ms(400), ms(1000)) / testing::rms(y[1], ms(400), ms(1000)))) < 6.0);
}

TEST_CASE("chip synth: a note slides in")
{
    const auto early = [](float slide) {
        const Signal y = play(kChipSynthBlockDescriptor, string(440.0, 0.2, 1.2), chip({ { "Slide", slide } }));
        size_t start = 0;
        while (std::fabs(y[0][start]) < 0.01f)
            ++start;
        int crossings = 0;
        for (size_t i = start + 1; i < start + ms(50); ++i)
            crossings += y[0][i - 1] < 0.0f && y[0][i] >= 0.0f ? 1 : 0;
        const Spectrum spectrum(y[0], ms(700), 1 << 14);
        CHECK(spectrum.at(440.0) > 5.0 * spectrum.at(466.16)); // it gets there
        return crossings * 20.0;
    };
    const double none = early(0.0f);
    CHECK(early(24.0f) > 1.5 * none);
    CHECK(early(-24.0f) < 0.75 * none);
}

TEST_CASE("chip synth: the chip's own envelopes")
{
    const std::vector<float> x = string(220.0, 0.3, 2.0, 0.6);
    const auto level = [&](float envelope, double from, double to) {
        const Signal y = play(kChipSynthBlockDescriptor, x, chip({ { "Envelope", envelope } }));
        return testing::rms(y[0], ms(from), ms(to));
    };
    // Follow falls with the string; Hold doesn't; Pluck is gone in under a second, Blip in an instant; Swell comes up
    CHECK(level(kChipEnvelopeFollow, 1200, 1400) < 0.4 * level(kChipEnvelopeFollow, 150, 250));
    CHECK(level(kChipEnvelopeHold, 1200, 1400) > 0.9 * level(kChipEnvelopeHold, 150, 250));
    CHECK(level(kChipEnvelopePluck, 100, 200) > 0.02);
    CHECK(level(kChipEnvelopePluck, 900, 1100) < 0.001);
    CHECK(level(kChipEnvelopeBlip, 30, 100) > 0.02);
    CHECK(level(kChipEnvelopeBlip, 250, 400) < 0.001);
    CHECK(level(kChipEnvelopeSwell, 500, 600) > 2.5 * level(kChipEnvelopeSwell, 60, 120));
}

TEST_CASE("chip synth: noise on the pick, and an echo in time")
{
    const std::vector<float> held = string(110.0, 0.2, 1.2);
    const auto share = [&](float noise, double from, double to) {
        const Signal y = play(kChipSynthBlockDescriptor, held, chip({ { "Noise", noise }, { "Wave", 3.0f } }));
        return highShare(y[0], 3000.0, ms(from), ms(to));
    };
    CHECK(share(100.0f, 20, 120) > 4.0 * share(0.0f, 20, 120));
    CHECK(share(100.0f, 600, 900) == doctest::Approx(share(0.0f, 600, 900)).epsilon(0.05)); // only on the pick

    // a blip at 120 BPM: again after 187.5 ms, on the right first, then at 375 ms, on the left
    const std::map<std::string, float> blip = chip({ { "Envelope", static_cast<float>(kChipEnvelopeBlip) }, { "Echo", 100.0f } });
    std::vector<float> x = string(440.0, 0.3, 0.06);
    x.resize(ms(1000), 0.0f);
    const Signal y = play(kChipSynthBlockDescriptor, x, blip, false, 2);
    size_t start = 0;
    while (std::fabs(y[0][start]) < 0.01f)
        ++start;
    const auto level = [&](int side, double from) { return testing::rms(y[static_cast<size_t>(side)], start + ms(from), start + ms(from + 40)); };
    CHECK(level(1, 187.5) > 0.3 * level(1, 0.0));
    CHECK(level(1, 187.5) > 3.0 * level(0, 187.5));
    CHECK(level(0, 375.0) > 3.0 * level(1, 375.0));
    CHECK(level(0, 145.0) < 0.02 * level(0, 0.0)); // nothing between
}

TEST_CASE("chip synth: Chord plays the notes you hold on one channel, one after another")
{
    const std::vector<double> notes { 220.0, 277.18, 329.63 };
    const std::vector<float> x = chordOf(notes, 2.0);
    const std::map<std::string, float> arp = chip({ { "Arp", static_cast<float>(kChipArpChord) }, { "Arp Rate", 20.0f }, { "Envelope", 1.0f } });
    const Signal y = play(kChipSynthBlockDescriptor, x, arp, true);
    const Spectrum spectrum(y[0], ms(900), 1 << 15);
    for (const double hz : notes)
    {
        CAPTURE(hz);
        double around = 0.0; // (its sidebands: it comes and goes)
        for (double f = hz - 9.0; f <= hz + 9.0; f += 1.5)
            around = std::max(around, spectrum.at(f));
        CHECK(around > 0.02);
    }
    // One square at a time is always at one level or the other, so its RMS is its peak; three at once are far from it
    const auto flat = [](const std::vector<float>& s) {
        float peak = 0.0f;
        for (size_t i = ms(900); i < ms(1800); ++i)
            peak = std::max(peak, std::fabs(s[i]));
        return testing::rms(s, ms(900), ms(1800)) / peak;
    };
    CHECK(flat(y[0]) > 0.75);
    std::map<std::string, float> chord = arp;
    chord["Arp"] = 0.0f;
    CHECK(flat(play(kChipSynthBlockDescriptor, x, chord, true)[0]) < 0.7);
}

TEST_CASE("chip synth: a block saved before sounds as it did, and gets the new controls at rest")
{
    for (int wave = 0; wave < 4; ++wave)
        for (int arp = 0; arp < 5; ++arp)
        {
            CAPTURE(wave);
            CAPTURE(arp);
            ChainState chain;
            BlockState old;
            old.typeId = kChipSynthBlockDescriptor.typeId;
            old.params[kChipParamWave] = static_cast<float>(wave) / 3.0f;
            old.params[kChipParamArp] = static_cast<float>(arp) / 4.0f;
            chain.insert(Section::Pre, 0, old);
            CHECK(migrateBlocks(chain).size() == 1);
            const BlockState& block = chain.blocks[0];
            const auto value = [&](int p) { return kChipSynthBlockDescriptor.params[static_cast<size_t>(p)].toValue(block.params[static_cast<size_t>(p)]); };
            CHECK(value(kChipParamWave) == wave);
            CHECK(value(kChipParamArp) == arp);
            CHECK(value(kChipParamSlide) == 0.0f);
            CHECK(value(kChipParamDuty) == 0.0f);
            CHECK(value(kChipParamEcho) == 0.0f);
            CHECK(block.config.contains(kChipChannelsKey));
            CHECK(migrateBlocks(chain).empty()); // once
        }

    // the DSP before the UI has done that: the host's values are the old lists', and the slots of the new controls are 0
    auto before = testing::createWithDefaults(kChipSynthBlockDescriptor, kRate), after = testing::createWithDefaults(kChipSynthBlockDescriptor, kRate);
    before->configure(nlohmann::json { { "poly", false } });
    after->configure(nlohmann::json { { "poly", false }, { kChipChannelsKey, true } });
    const auto set = [](Block& block, int p, float normalized) { block.setParam(p, kChipSynthBlockDescriptor.params[static_cast<size_t>(p)].toValue(normalized)); };
    set(*before, kChipParamWave, 1.0f);           // Triangle, the last of four
    set(*before, kChipParamArp, 0.5f);            // Major, the third of five
    set(*before, kChipParamSlide, 0.0f);          // (-24)
    after->setParam(kChipParamWave, static_cast<float>(kChipWaveTriangle));
    after->setParam(kChipParamArp, static_cast<float>(kChipArpMajor));
    Signal a { string(220.0, 0.2, 0.5) }, b = a;
    testing::runBlock(*before, a);
    testing::runBlock(*after, b);
    CHECK(a == b);
}

TEST_CASE("chip synth: everything at once, in Poly, without an allocation or a wild sample")
{
    const Signal y = play(kChipSynthBlockDescriptor, chordOf({ 110.0, 164.81, 220.0, 277.18 }, 1.5),
                          { { "Duty", 3.0f }, { "2nd Voice", 1.0f }, { "Slide", 12.0f }, { "Noise", 100.0f }, { "Echo", 100.0f }, { "Crush", 100.0f },
                            { "Vibrato", 100.0f }, { "Arp", 3.0f }, { "Quantize", 1.0f } }, true, 2);
    for (const std::vector<float>& side : y)
        for (const float v : side)
            REQUIRE(std::fabs(v) < 2.0f);
}

#endif
