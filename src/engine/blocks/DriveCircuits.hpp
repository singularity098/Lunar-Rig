// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Circuit.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

// The drive pedals' circuits, from their schematics, for dsp/Circuit.hpp to solve. Voltages are volts at the guitar's
// real level (kVoltsAtFullScale), the volume knob all the way up, and signal ground stands for the op-amp pedals' 4.5 V
// bias. A pedal is cut into stages where an op-amp's or a collector's output drives the next one, which changes nothing
// (an op-amp's output doesn't notice its load) or next to nothing (a collector then gets the next stage's input as its
// load). Left out: emitter followers, and coupling capacitors whose corner is under 10 Hz.
//
// Each has design() (RT-safe: knobs 0..1, `rate` the oversampled one), rest() (RT-safe: the state it sits in with no
// signal) and process() (one sample at that rate, one channel). tools/circuits/ has the same pedals as SPICE netlists
// and compares the two (docs/Architecture.md 4.11, "The drives, from their schematics").
namespace drives {

using circuit::kGermanium;
using circuit::kNoDiode;
using circuit::kSilicon;
using circuit::kTwoSilicon;

// What a full-scale sample is in volts: an instrument input's usual +12 dBu at 0 dBFS. The owner's guitar then peaks at
// 0.2 to 0.9 V, as a guitar does.
constexpr double kVoltsAtFullScale = 4.36;

// How far an op-amp on 9 V swings either side of its 4.5 V
constexpr double kRailLow = -3.6, kRailHigh = 3.7;

// An audio-taper pot's resistance from its end, 0..1
inline double audioTaper(double position)
{
    return (std::pow(10.0, 2.0 * std::clamp(position, 0.0, 1.0)) - 1.0) / 99.0;
}

// ---------------------------------------------------------------------------------------------------------------------
// Overdrives

// Tube Screamer (TS808): two diodes in the op-amp's feedback, so what they clip rides on the clean guitar; it amplifies
// from 720 Hz up, and the tone stage takes the top off again: the mid hump.
class Screamer {
public:
    void design(double rate, double drive, double tone)
    {
        {
            Netlist n;
            const int in = n.input(), plus = n.node(), minus = n.node(), out = n.node();
            n.capacitor(in, plus, 1e-6);
            n.resistor(plus, 0, 10e3);
            n.opAmp(plus, minus, out);
            n.series(minus, 0, 4.7e3, 47e-9);
            n.resistor(minus, out, 51e3 + 500e3 * drive);
            n.capacitor(minus, out, 51e-12);
            n.diodes(minus, out, kSilicon, kSilicon);
            n.output(out);
            fClip.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), plus = n.node(), minus = n.node(), out = n.node(), wiper = n.node();
            n.resistor(in, plus, 1e3);
            n.capacitor(plus, 0, 220e-9);
            n.resistor(plus, 0, 10e3);
            n.opAmp(plus, minus, out);
            n.pot(minus, wiper, plus, 20e3, tone);
            n.series(wiper, 0, 220.0, 220e-9);
            n.resistor(minus, out, 1e3);
            n.output(out);
            fTone.design(n, rate);
        }
    }

    void rest()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fClipState[ch] = {};
            fToneState[ch] = {};
        }
    }

    double process(int ch, double in)
    {
        const double clipped = circuit::railed(fClip.process(fClipState[ch], in), kRailLow, kRailHigh);
        return fTone.process(fToneState[ch], clipped);
    }

private:
    Circuit<3, 1> fClip;
    Circuit<2, 0> fTone;
    Circuit<3, 1>::State fClipState[2];
    Circuit<2, 0>::State fToneState[2];
};

// Marshall Bluesbreaker: a clean gain stage, then one with four diodes and a resistor in its feedback, which only ever
// round the wave off: open and flat, and it cleans up with the playing.
class Bluesbreaker {
public:
    void design(double rate, double drive, double tone)
    {
        const double d = std::clamp(drive, 0.001, 0.999);
        {
            Netlist n;
            const int in = n.input(), plus = n.node(), minus = n.node(), legs = n.node();
            const int out = n.input();
            n.capacitor(in, plus, 10e-9);
            n.resistor(plus, 0, 1e6);
            n.series(minus, legs, 33e3, 10e-9);
            n.resistor(minus, legs, 27e3);
            n.capacitor(legs, 0, 10e-9);
            n.capacitor(minus, out, 100e-12);
            n.resistor(minus, out, 100e3 * d);
            n.output(plus, minus);
            fGain.setOpAmp(kRailLow, kRailHigh);
            fGain.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), a = n.node(), sum = n.node(), out = n.node(), k = n.node();
            n.resistor(in, a, 100e3 * (1.0 - d) + 10e3);
            n.capacitor(a, sum, 100e-9);
            n.opAmp(0, sum, out);
            n.resistor(sum, out, 220e3);
            n.resistor(sum, k, 6.8e3);
            n.diodes(k, out, kTwoSilicon, kTwoSilicon);
            const int r = n.node(), wiper = n.node(), low = n.node(), end = n.node();
            n.resistor(out, r, 1e3);
            n.pot(r, wiper, low, 25e3, tone);
            n.capacitor(low, 0, 10e-9);
            n.resistor(wiper, end, 6.8e3);
            n.capacitor(end, 0, 10e-9);
            n.resistor(end, 0, 91e3);
            n.output(end);
            fClip.design(n, rate);
        }
    }

    void rest()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fGainState[ch] = {};
            fClipState[ch] = {};
        }
    }

    double process(int ch, double in)
    {
        fGain.process(fGainState[ch], &in, nullptr);
        return -fClip.process(fClipState[ch], fGainState[ch].out);
    }

private:
    OpAmpStage<4, 1, 0> fGain;
    Circuit<3, 1> fClip;
    OpAmpStage<4, 1, 0>::State fGainState[2];
    Circuit<3, 1>::State fClipState[2];
};

// Klon Centaur: the clean guitar takes two ways round the gain stage and its germanium diodes, and all three meet at the
// summing op-amp. Turning Gain up turns the gain stage up and one of the clean ways down.
class Klon {
public:
    void design(double rate, double drive, double tone)
    {
        const double g = std::clamp(drive, 0.001, 0.999);
        {
            Netlist n;
            const int in = n.input(), c = n.node(), plus = n.node(), q = n.node(), minus = n.node(), bass = n.node();
            const int out = n.input();
            n.capacitor(in, c, 0.1e-6);
            n.resistor(c, plus, 10e3);
            n.capacitor(c, plus, 68e-9);
            n.resistor(plus, 0, 100e3 * g);
            n.resistor(q, 0, 100e3 * (1.0 - g) + 2e3);
            n.resistor(q, minus, 15e3);
            n.capacitor(q, minus, 82e-9);
            n.resistor(minus, out, 422e3);
            n.capacitor(minus, out, 390e-12);
            n.resistor(c, bass, 1.5e3);
            n.capacitor(bass, 0, 1e-6);
            n.resistor(bass, 0, 15e3);
            n.output(bass);
            n.output(plus, minus);
            fGain.setOpAmp(kRailLow, kRailHigh);
            fGain.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), driven = n.input(), bass = n.input();
            const int a = n.node(), k = n.node(), k2 = n.node(), sum = n.node(), f = n.node(), h = n.node();
            const int out = n.node();
            n.capacitor(driven, a, 1e-6);
            n.resistor(a, k, 1e3);
            n.diodes(k, 0, kGermanium, kGermanium);
            n.capacitor(k, k2, 1e-6);
            n.resistor(k2, sum, 47e3);
            n.series(k2, f, 22e3, 2.2e-9);
            n.resistor(sum, f, 27e3);
            n.series(sum, f, 12e3, 27e-9);
            n.resistor(bass, sum, 15e3);
            n.resistor(in, h, 5.1e3);
            n.capacitor(in, h, 68e-9);
            n.resistor(h, 0, 1.5e3);
            n.series(h, 0, 1e3, 390e-9);
            n.resistor(h, f, 100e3 * g);
            n.resistor(f, 0, 100e3 * (1.0 - g));
            n.opAmp(0, sum, out);
            n.resistor(sum, out, 392e3);
            n.capacitor(sum, out, 820e-12);
            n.output(out);
            fSum.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), top = n.node(), wiper = n.node(), low = n.node(), minus = n.node(), out = n.node();
            n.resistor(in, top, 1.8e3);
            n.pot(top, wiper, low, 10e3, tone);
            n.resistor(low, out, 4.7e3);
            n.resistor(in, minus, 100e3);
            n.capacitor(wiper, minus, 3.9e-9);
            n.resistor(minus, out, 100e3);
            n.opAmp(0, minus, out);
            n.output(out);
            fTreble.design(n, rate);
        }
    }

    void rest()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fGainState[ch] = {};
            fSumState[ch] = {};
            fTrebleState[ch] = {};
        }
    }

    double process(int ch, double in)
    {
        double u[3] = { in, 0.0, 0.0 };
        fGain.process(fGainState[ch], &in, &u[2]);
        u[1] = fGainState[ch].out;
        double sum = 0.0;
        fSum.process(fSumState[ch], u, &sum);
        // these op-amps run on 18 and -9 V; then into the volume pot through 560 ohms
        sum = circuit::railed(sum, -12.5, 12.5);
        return circuit::railed(fTreble.process(fTrebleState[ch], sum), -12.5, 12.5) * (10e3 / 10.56e3);
    }

private:
    OpAmpStage<5> fGain;
    Circuit<7, 1, 3> fSum;
    Circuit<1, 0> fTreble;
    OpAmpStage<5>::State fGainState[2];
    Circuit<7, 1, 3>::State fSumState[2];
    Circuit<1, 0>::State fTrebleState[2];
};

// ---------------------------------------------------------------------------------------------------------------------
// Distortions

// ProCo RAT: an LM308 asked for up to 67 dB, which it's far too slow for: its gain falls off above and its output can't
// move faster than 0.3 V per microsecond, so loud highs turn to triangles before the diodes clip them. Two legs to
// ground give the upper mids most of the gain.
class Rat {
public:
    // filter: 1 is open (the pedal's own knob goes the other way)
    void design(double rate, double drive, double filter)
    {
        {
            Netlist n;
            const int in = n.input(), a = n.node(), plus = n.node(), minus = n.node();
            const int out = n.input();
            n.capacitor(in, a, 22e-9);
            n.resistor(a, 0, 1e6);
            n.resistor(a, plus, 1e3);
            n.capacitor(plus, 0, 1e-9);
            n.series(minus, 0, 560.0, 4.7e-6);
            n.series(minus, 0, 47.0, 2.2e-6);
            n.resistor(minus, out, 1.0 + 100e3 * audioTaper(drive));
            n.capacitor(minus, out, 100e-12);
            n.output(plus, minus);
            fGain.setOpAmp(-3.8, 3.8, 1e6, 0.3e6);
            fGain.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), a = n.node(), k = n.node(), f = n.node(), out = n.node();
            n.capacitor(in, a, 4.7e-6);
            n.resistor(a, k, 1e3);
            n.diodes(k, 0, kSilicon, kSilicon);
            n.resistor(k, f, 1.5e3 + 100e3 * audioTaper(1.0 - filter));
            n.capacitor(f, 0, 3.3e-9);
            n.capacitor(f, out, 22e-9);
            n.resistor(out, 0, 1e6);
            n.output(out);
            fClip.design(n, rate);
        }
    }

    void rest()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fGainState[ch] = {};
            fClipState[ch] = {};
        }
    }

    double process(int ch, double in)
    {
        fGain.process(fGainState[ch], &in, nullptr);
        return fClip.process(fClipState[ch], fGainState[ch].out);
    }

private:
    OpAmpStage<5, 1, 0> fGain;
    Circuit<3, 1> fClip;
    OpAmpStage<5, 1, 0>::State fGainState[2];
    Circuit<3, 1>::State fClipState[2];
};

// Boss DS-1: a transistor booster (35 dB) that clips one side of the wave before the other, an op-amp stage up to 27 dB
// more, two diodes to ground, and a tone control that mixes a low-pass and a high-pass, with a hole between them.
class Ds1 {
public:
    void design(double rate, double drive, double tone)
    {
        fRate = rate;
        fBooster.design(booster(), rate);
        {
            Netlist n;
            const int in = n.input(), minus = n.node();
            const int out = n.input();
            n.series(minus, 0, 4.7e3, 470e-9);
            n.resistor(minus, out, 100e3 * drive + 1.0);
            n.capacitor(minus, out, 100e-12);
            n.output(in, minus);
            fGain.setOpAmp(kRailLow, kRailHigh);
            fGain.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), a = n.node(), k = n.node(), low = n.node(), high = n.node(), wiper = n.node();
            n.capacitor(in, a, 1e-6);
            n.resistor(a, k, 2.2e3);
            n.diodes(k, 0, kSilicon, kSilicon);
            n.capacitor(k, 0, 10e-9);
            n.resistor(k, low, 6.8e3);
            n.capacitor(low, 0, 100e-9);
            n.capacitor(k, high, 22e-9);
            n.resistor(high, 0, 6.8e3);
            n.pot(high, wiper, low, 20e3, tone);
            n.resistor(wiper, 0, 91e3);
            n.output(wiper);
            fClip.design(n, rate);
        }
    }

    void rest()
    {
        fBooster.rest(booster(), fRate, fBoosterState[0]);
        fBoosterState[1] = fBoosterState[0];
        for (int ch = 0; ch < 2; ++ch)
        {
            fGainState[ch] = {};
            fClipState[ch] = {};
        }
    }

    double process(int ch, double in)
    {
        const double boosted = fBooster.process(fBoosterState[ch], in);
        fGain.process(fGainState[ch], &boosted, nullptr);
        return -fClip.process(fClipState[ch], fGainState[ch].out);
    }

private:
    static Netlist booster()
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(9.0);
        const int a = n.node(), base = n.node(), collector = n.node(), emitter = n.node(), out = n.node();
        n.capacitor(in, a, 470e-9);
        n.resistor(a, 0, 100e3);
        n.capacitor(a, base, 47e-9);
        n.resistor(base, 0, 100e3);
        n.resistor(base, collector, 470e3);
        n.capacitor(base, collector, 250e-12);
        n.resistor(vcc, collector, 10e3);
        n.resistor(emitter, 0, 22.0);
        n.transistor(collector, base, emitter, { 1e-14, 350.0, 2.0, false });
        n.capacitor(collector, out, 68e-9);
        n.resistor(out, 0, 100e3);
        n.output(out);
        return n;
    }

    double fRate = 192000.0;
    Circuit<4, 2> fBooster;
    OpAmpStage<2, 1, 0> fGain;
    Circuit<4, 1> fClip;
    Circuit<4, 2>::State fBoosterState[2];
    OpAmpStage<2, 1, 0>::State fGainState[2];
    Circuit<4, 1>::State fClipState[2];
};

// High-gain metal, after the Boss Metal Zone's plan (not its schematic): a hump at 1 kHz before the clipping, so chords
// stay tight and leads cut; two clipping stages; then peaks at 105 Hz and 4.9 kHz, which leave the scooped middle.
class Metal {
public:
    void design(double rate, double drive, double tone)
    {
        {
            Netlist n;
            const int in = n.input(), plus = n.node(), minus = n.node(), out = n.node(), a = n.node(), b = n.node();
            n.capacitor(in, plus, 22e-9);
            n.resistor(plus, 0, 100e3);
            n.opAmp(plus, minus, out);
            n.resistor(minus, out, 22e3);
            n.resistor(minus, 0, 10e3);
            n.resistor(minus, a, 1.8e3);
            n.inductor(a, b, 0.54);
            n.capacitor(b, 0, 47e-9);
            n.output(out);
            fPre.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), minus = n.node();
            const int out = n.input();
            n.series(minus, 0, 2.2e3, 150e-9);
            n.resistor(minus, out, 1e3 + 100e3 * audioTaper(drive));
            n.capacitor(minus, out, 100e-12);
            n.output(in, minus);
            fGain.setOpAmp(kRailLow, kRailHigh);
            fGain.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), a = n.node(), k = n.node(), minus = n.node(), out = n.node(), end = n.node();
            n.capacitor(in, a, 1e-6);
            n.resistor(a, 0, 47e3);
            n.resistor(a, k, 2.2e3);
            n.diodes(k, 0, kSilicon, kSilicon);
            n.capacitor(k, 0, 4.7e-9);
            n.opAmp(k, minus, out);
            n.series(minus, 0, 4.7e3, 100e-9);
            n.resistor(minus, out, 22e3);
            n.resistor(out, end, 2.2e3);
            n.diodes(end, 0, kSilicon, kSilicon);
            n.capacitor(end, 0, 10e-9);
            n.output(end);
            fClip.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), minus = n.node(), out = n.node(), a = n.node(), b = n.node(), c = n.node();
            const int d = n.node(), e = n.node();
            n.opAmp(in, minus, out);
            n.resistor(minus, out, 10e3);
            n.resistor(minus, a, 2.2e3);
            n.inductor(a, b, 2.3);
            n.capacitor(b, 0, 1e-6);
            n.resistor(minus, c, 2.2e3);
            n.inductor(c, d, 48e-3);
            n.capacitor(d, 0, 22e-9);
            n.resistor(out, e, 2.2e3);
            n.capacitor(e, 0, 10e-9);
            n.output(e);
            fPost.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), top = n.node(), wiper = n.node(), low = n.node(), minus = n.node(), out = n.node();
            n.resistor(in, top, 2.2e3);
            n.pot(top, wiper, low, 20e3, tone);
            n.resistor(low, out, 2.2e3);
            n.resistor(in, minus, 22e3);
            n.capacitor(wiper, minus, 10e-9);
            n.resistor(minus, out, 22e3);
            n.opAmp(0, minus, out);
            n.output(out);
            fTreble.design(n, rate);
        }
    }

    void rest()
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            fPreState[ch] = {};
            fGainState[ch] = {};
            fClipState[ch] = {};
            fPostState[ch] = {};
            fTrebleState[ch] = {};
        }
    }

    double process(int ch, double in)
    {
        const double lifted = circuit::railed(fPre.process(fPreState[ch], in), kRailLow, kRailHigh);
        fGain.process(fGainState[ch], &lifted, nullptr);
        const double clipped = fClip.process(fClipState[ch], fGainState[ch].out);
        return -fTreble.process(fTrebleState[ch], fPost.process(fPostState[ch], clipped));
    }

private:
    Circuit<3, 0> fPre;
    OpAmpStage<2, 1, 0> fGain;
    Circuit<4, 2> fClip;
    Circuit<5, 0> fPost;
    Circuit<1, 0> fTreble;
    Circuit<3, 0>::State fPreState[2];
    OpAmpStage<2, 1, 0>::State fGainState[2];
    Circuit<4, 2>::State fClipState[2];
    Circuit<5, 0>::State fPostState[2];
    Circuit<1, 0>::State fTrebleState[2];
};

// Swedish death metal's chainsaw, after the Boss HM-2's plan (not its schematic): a transistor booster, an op-amp whose
// diodes clip one side sooner than the other, two germanium diodes the sound must push through (they swallow whatever is
// near zero: a crossover distortion, and a gate of sorts), two more diodes to ground, and then the part that makes it: an
// equalizer after all the clipping, up to 20 dB at 87 Hz and at 900 and 1250 Hz together, strong enough to clip its own
// op-amp all over again. All the way up, that's the sound.
class Chainsaw {
public:
    // low, high: the colour knobs, flat in the middle
    void design(double rate, double drive, double low, double high)
    {
        fRate = rate;
        fBooster.design(booster(), rate);
        {
            Netlist n;
            const int in = n.input(), minus = n.node(), out = n.node();
            n.opAmp(in, minus, out);
            n.series(minus, 0, 2.2e3, 150e-9);
            n.resistor(minus, out, 4.7e3 + 220e3 * audioTaper(drive));
            n.capacitor(minus, out, 100e-12);
            n.diodes(minus, out, kSilicon, kTwoSilicon);
            n.output(out);
            fGain.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), a = n.node(), b = n.node(), k = n.node(), out = n.node();
            n.capacitor(in, a, 1e-6);
            n.resistor(a, b, 1e3);
            n.diodes(b, k, kGermanium, kGermanium);
            n.resistor(k, 0, 22e3);
            n.diodes(k, 0, kSilicon, kSilicon);
            n.resistor(k, out, 4.7e3);
            n.capacitor(out, 0, 6.8e-9);
            n.output(out);
            fClip.design(n, rate);
        }
        {
            Netlist n;
            const int in = n.input(), plus = n.node(), minus = n.node(), end = n.node(), l = n.node(), h = n.node();
            const int out = n.input();
            n.resistor(in, plus, 10e3);
            n.resistor(minus, out, 10e3);
            // a wiper at the inverting input boosts, at the other one cuts
            n.pot(minus, l, plus, 50e3, low);
            n.pot(minus, h, plus, 50e3, high);
            resonance(n, l, 87.0, 3.2, 1.0e3);
            resonance(n, h, 900.0, 0.42, 1.5e3);
            resonance(n, h, 1250.0, 0.34, 1.5e3);
            n.resistor(out, end, 2.2e3);
            n.capacitor(end, 0, 15e-9);
            n.output(end);
            n.output(plus, minus);
            fColour.setOpAmp(kRailLow, kRailHigh);
            fColour.design(n, rate);
        }
    }

    void rest()
    {
        fBooster.rest(booster(), fRate, fBoosterState[0]);
        fBoosterState[1] = fBoosterState[0];
        for (int ch = 0; ch < 2; ++ch)
        {
            fGainState[ch] = {};
            fClipState[ch] = {};
            fColourState[ch] = {};
        }
    }

    double process(int ch, double in)
    {
        const double boosted = fBooster.process(fBoosterState[ch], in);
        const double driven = circuit::railed(fGain.process(fGainState[ch], boosted), kRailLow, kRailHigh);
        const double clipped = fClip.process(fClipState[ch], driven);
        return -fColour.process(fColourState[ch], clipped);
    }

private:
    // An inductor, a capacitor and what the inductor (a transistor that plays one) loses, to ground
    static void resonance(Netlist& n, int from, double hz, double henries, double ohms)
    {
        const double w = 2.0 * M_PI * hz;
        const int a = n.node(), b = n.node();
        n.resistor(from, a, ohms);
        n.inductor(a, b, henries);
        n.capacitor(b, 0, 1.0 / (w * w * henries));
    }

    static Netlist booster()
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(9.0);
        const int base = n.node(), collector = n.node(), emitter = n.node(), out = n.node();
        n.capacitor(in, base, 47e-9);
        n.resistor(base, 0, 100e3);
        n.resistor(base, collector, 470e3);
        n.capacitor(base, collector, 220e-12);
        n.resistor(vcc, collector, 10e3);
        n.resistor(emitter, 0, 47.0);
        n.transistor(collector, base, emitter, { 1e-14, 350.0, 2.0, false });
        n.capacitor(collector, out, 68e-9);
        n.resistor(out, 0, 100e3);
        n.output(out);
        return n;
    }

    double fRate = 192000.0;
    Circuit<3, 2> fBooster;
    Circuit<2, 1> fGain;
    Circuit<2, 2> fClip;
    OpAmpStage<7> fColour;
    Circuit<3, 2>::State fBoosterState[2];
    Circuit<2, 1>::State fGainState[2];
    Circuit<2, 2>::State fClipState[2];
    OpAmpStage<7>::State fColourState[2];
};

// ---------------------------------------------------------------------------------------------------------------------
// Fuzzes

// Big Muff Pi: a transistor booster into two transistor stages with diodes in their feedback, each worth over 30 dB:
// fuzz that holds a note until it's gone. Small capacitors round the stages keep it dark and smooth, and the tone
// control has a hole at 1 kHz.
class BigMuff {
public:
    void design(double rate, double sustain, double tone)
    {
        fRate = rate;
        fSustain = std::clamp(sustain, 0.001, 0.999);
        fTone = tone;
        fBooster.design(booster(), rate);
        fFirst.design(first(), rate);
        fSecond.design(second(), rate);
    }

    void rest()
    {
        fBooster.rest(booster(), fRate, fBoosterState[0]);
        const double collector = fFirst.rest(first(), fRate, fFirstState[0]);
        fSecond.rest(second(), fRate, fSecondState[0], collector);
        fBoosterState[1] = fBoosterState[0];
        fFirstState[1] = fFirstState[0];
        fSecondState[1] = fSecondState[0];
    }

    double process(int ch, double in)
    {
        const double a = fBooster.process(fBoosterState[ch], in);
        const double b = fFirst.process(fFirstState[ch], a);
        // the last transistor only makes up what the tone control loses: 15k over 3.3k and its own 80 ohms, less what
        // the volume pot takes
        return -3.8 * fSecond.process(fSecondState[ch], b);
    }

private:
    static constexpr circuit::Transistor kBc239 { 1e-14, 590.0, 1.0, false };

    Netlist booster() const
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(9.0);
        const int a = n.node(), base = n.node(), collector = n.node(), emitter = n.node(), out = n.node();
        n.resistor(in, a, 39e3);
        n.capacitor(a, base, 1e-6);
        n.resistor(base, 0, 47e3);
        n.transistor(collector, base, emitter, kBc239);
        n.resistor(emitter, 0, 100.0);
        n.resistor(collector, base, 470e3);
        n.capacitor(collector, base, 470e-12);
        n.resistor(vcc, collector, 10e3);
        n.capacitor(collector, out, 1e-6);
        // the Sustain pot, with the next stage hanging on its wiper
        const double top = 100e3 * (1.0 - fSustain), bottom = 100e3 * fSustain + 1e3;
        n.resistor(out, 0, top + 1.0 / (1.0 / bottom + 1.0 / kNextStage));
        n.output(out);
        return n;
    }

    // One clipping stage, from node `in` to its collector, which it returns
    static int clipping(Netlist& n, int in)
    {
        const int vcc = n.supply(9.0);
        const int a = n.node(), base = n.node(), collector = n.node(), emitter = n.node(), d = n.node();
        n.capacitor(in, a, 100e-9);
        n.resistor(a, base, 10e3);
        n.resistor(base, 0, 100e3);
        n.transistor(collector, base, emitter, kBc239);
        n.resistor(emitter, 0, 150.0);
        n.capacitor(collector, base, 470e-12);
        n.resistor(collector, base, 470e3);
        n.diodes(collector, d, kSilicon, kSilicon);
        n.capacitor(d, base, 1e-6);
        n.resistor(vcc, collector, 10e3);
        return collector;
    }

    Netlist first() const
    {
        Netlist n;
        const int in = n.input(), wiper = n.node();
        n.resistor(in, wiper, 100e3 * (1.0 - fSustain));
        n.resistor(wiper, 0, 100e3 * fSustain + 1e3);
        const int out = clipping(n, wiper);
        n.series(out, 0, kNextStage, 100e-9);
        n.output(out);
        return n;
    }

    Netlist second() const
    {
        Netlist n;
        const int in = n.input();
        const int out = clipping(n, in);
        const int low = n.node(), high = n.node(), wiper = n.node(), end = n.node();
        n.resistor(out, low, 39e3);
        n.capacitor(low, 0, 10e-9);
        n.capacitor(out, high, 4e-9);
        n.resistor(high, 0, 22e3);
        n.pot(high, wiper, low, 100e3, fTone);
        n.capacitor(wiper, end, 1e-6);
        n.resistor(end, 0, 79e3);
        n.output(end);
        return n;
    }

    // What a clipping stage's input looks like to what drives it: its 10k, and a base its feedback holds still
    static constexpr double kNextStage = 11e3;

    double fRate = 192000.0;
    double fSustain = 0.5, fTone = 0.5;
    Circuit<3, 2> fBooster;
    Circuit<4, 3> fFirst;
    Circuit<6, 3> fSecond;
    Circuit<3, 2>::State fBoosterState[2];
    Circuit<4, 3>::State fFirstState[2];
    Circuit<6, 3>::State fSecondState[2];
};

// What a guitar's pickup is to a pedal with a low input impedance: its coil's resistance and inductance in series.
// An interface's input has already let go of it, but the Fuzz Face and the treble booster load it, and that's much of
// how they sound (the reason they dislike a buffer in front).
constexpr double kPickupOhms = 7.5e3, kPickupHenries = 2.5;

// Fuzz Face: two germanium transistors, the second's emitter feeding back to the first's base. It clips one side first
// and the other harder, loads the pickup (warm, dark) and cleans up when it's played softly.
class FuzzFace {
public:
    // What drives it, a pickup unless it's told otherwise: ohms and henries in series. Before design()
    void setSource(double ohms, double henries)
    {
        fOhms = ohms;
        fHenries = henries;
    }

    // `collector`: the second transistor's collector resistor, 8.2k on the pedal. More of it starves that transistor
    // until only the loud parts of a wave get through; the output is levelled for it.
    void design(double rate, double fuzz, double collector)
    {
        fRate = rate;
        fFuzz = std::clamp(fuzz, 0.001, 0.999);
        fCollector = collector;
        fLevel = (collector + 470.0) / (8.2e3 + 470.0);
        fCircuit.design(netlist(), rate);
    }

    void rest()
    {
        fCircuit.rest(netlist(), fRate, fState[0]);
        fState[1] = fState[0];
    }

    double process(int ch, double in) { return fLevel * fCircuit.process(fState[ch], in); }

private:
    Netlist netlist() const
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(-9.0);
        const int p = n.node(), a = n.node(), base = n.node(), c1 = n.node(), c2 = n.node(), e2 = n.node();
        const int out = n.node(), tap = n.node(), wiper = n.node();
        n.resistor(in, p, fOhms);
        n.inductor(p, a, fHenries);
        n.capacitor(a, base, 2.2e-6);
        n.resistor(e2, base, 100e3);
        n.resistor(vcc, c1, 33e3);
        n.transistor(c1, base, 0, { 100e-9, 80.0, 20.0, true });
        n.transistor(c2, c1, e2, { 100e-9, 120.0, 20.0, true });
        // an AC128's own capacitance, which takes the edge off
        n.capacitor(c1, base, 100e-12);
        n.capacitor(c2, c1, 100e-12);
        n.resistor(vcc, tap, 470.0);
        n.resistor(tap, c2, fCollector);
        n.capacitor(tap, out, 10e-9);
        n.resistor(out, 0, 500e3);
        n.resistor(e2, wiper, 1e3 * (1.0 - fFuzz));
        n.resistor(wiper, 0, 1e3 * fFuzz);
        n.capacitor(wiper, 0, 20e-6);
        n.output(out);
        return n;
    }

    double fRate = 192000.0;
    double fFuzz = 0.5, fCollector = 8.2e3, fLevel = 1.0;
    double fOhms = kPickupOhms, fHenries = kPickupHenries;
    Circuit<6, 4> fCircuit;
    Circuit<6, 4>::State fState[2];
};

// Gated fuzz, after the Fuzz Factory's plan (not its schematic): a silicon booster driving a germanium pair like the
// Fuzz Face's, which can be starved until it sputters.
class GatedFuzz {
public:
    void design(double rate, double drive, double collector)
    {
        fRate = rate;
        fDrive = std::clamp(drive, 0.001, 0.999);
        fBooster.design(booster(), rate);
        fPair.setSource(22e3, 1e-3);
        fPair.design(rate, drive, collector);
    }

    void rest()
    {
        fBooster.rest(booster(), fRate, fBoosterState[0]);
        fBoosterState[1] = fBoosterState[0];
        fPair.rest();
    }

    double process(int ch, double in) { return -fPair.process(ch, fBooster.process(fBoosterState[ch], in)); }

private:
    Netlist booster() const
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(9.0);
        const int base = n.node(), collector = n.node(), emitter = n.node(), out = n.node();
        n.capacitor(in, base, 100e-9);
        n.resistor(base, 0, 100e3);
        n.resistor(collector, base, 470e3);
        n.capacitor(collector, base, 100e-12);
        n.resistor(vcc, collector, 5.1e3);
        n.transistor(collector, base, emitter, { 1e-14, 200.0, 2.0, false });
        // Drive lets its feedback go, from 1.72k down to 220 ohms, behind a capacitor: the transistor rests where it did,
        // or turning the knob would thump as loud as a note
        const double feedback = 220.0 + 1.5e3 * (1.0 - fDrive);
        n.resistor(emitter, 0, kEmitter);
        n.series(emitter, 0, 1.0 / (1.0 / feedback - 1.0 / kEmitter), 47e-6);
        n.capacitor(collector, out, 1e-6);
        n.resistor(out, 0, 22e3);
        n.output(out);
        return n;
    }

    static constexpr double kEmitter = 1.72e3;

    double fRate = 192000.0;
    double fDrive = 0.7;
    Circuit<4, 2> fBooster;
    Circuit<4, 2>::State fBoosterState[2];
    FuzzFace fPair;
};

// Octave fuzz, after the Octavia's plan (not its schematic): a transistor fuzz whose last transistor drives a small
// transformer, and two germanium diodes that take whichever end of its winding is up. The fold doubles the note; the
// transformer can't hold a squared-off wave up, which is what still leaves an octave of a hard fuzz.
class OctaveFuzz {
public:
    void design(double rate, double fuzz)
    {
        fRate = rate;
        fFuzz = std::clamp(fuzz, 0.001, 0.999);
        fBooster.design(booster(), rate);
        fDriver.design(driver(), rate);
        {
            Netlist n;
            const int up = n.input(), down = n.input(), a = n.node(), b = n.node(), out = n.node();
            n.resistor(up, a, 1e3);
            n.resistor(down, b, 1e3);
            n.diodes(a, out, kGermanium, kNoDiode);
            n.diodes(b, out, kGermanium, kNoDiode);
            n.resistor(out, 0, 22e3);
            n.capacitor(out, 0, 2.2e-9);
            const int end = n.node();
            n.capacitor(out, end, 100e-9);
            n.resistor(end, 0, 100e3);
            n.output(end);
            fFold.design(n, rate);
        }
    }

    void rest()
    {
        const double collector = fBooster.rest(booster(), fRate, fBoosterState[0]);
        fDriver.rest(driver(), fRate, fDriverState[0], collector);
        fBoosterState[1] = fBoosterState[0];
        fDriverState[1] = fDriverState[0];
        fFoldState[0] = {};
        fFoldState[1] = {};
    }

    double process(int ch, double in)
    {
        const double a = fBooster.process(fBoosterState[ch], in);
        // the winding's two halves
        const double half = 0.5 * fDriver.process(fDriverState[ch], a);
        const double ends[2] = { half, -half };
        double out = 0.0;
        fFold.process(fFoldState[ch], ends, &out);
        return out;
    }

private:
    Netlist booster() const
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(9.0);
        const int a = n.node(), base = n.node(), collector = n.node(), emitter = n.node(), foot = n.node();
        n.capacitor(in, a, 100e-9);
        n.resistor(a, base, 10e3);
        n.resistor(base, 0, 100e3);
        n.resistor(collector, base, 470e3);
        n.capacitor(collector, base, 100e-12);
        n.resistor(vcc, collector, 10e3);
        n.transistor(collector, base, emitter, { 1e-14, 350.0, 2.0, false });
        // the Fuzz pot lets the emitter's feedback go
        n.resistor(emitter, foot, 47.0);
        n.resistor(foot, 0, 1e3 * (1.0 - fFuzz) + 1.0);
        n.output(collector);
        return n;
    }

    Netlist driver() const
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(9.0);
        const int a = n.node(), base = n.node(), collector = n.node(), emitter = n.node();
        n.capacitor(in, a, 100e-9);
        n.resistor(a, base, 10e3);
        n.resistor(vcc, base, 470e3);
        n.resistor(base, 0, 100e3);
        n.transistor(collector, base, emitter, { 1e-14, 350.0, 2.0, false });
        n.resistor(emitter, 0, 1e3);
        n.inductor(vcc, collector, 3.0);
        n.resistor(vcc, collector, 4.7e3);
        n.capacitor(vcc, collector, 1e-9);
        n.output(collector, vcc);
        return n;
    }

    double fRate = 192000.0;
    double fFuzz = 0.5;
    Circuit<2, 2> fBooster;
    Circuit<3, 2> fDriver;
    Circuit<2, 2, 2> fFold;
    Circuit<2, 2>::State fBoosterState[2];
    Circuit<3, 2>::State fDriverState[2];
    Circuit<2, 2, 2>::State fFoldState[2];
};

// ---------------------------------------------------------------------------------------------------------------------
// Boost

// Dallas Rangemaster: one germanium transistor behind a tiny input capacitor, which with the pickup's own inductance
// lifts the upper mids and highs by some 30 dB and leaves the lows. Hit hard it rounds one side of the wave off.
class Rangemaster {
public:
    void design(double rate)
    {
        fRate = rate;
        fCircuit.design(netlist(), rate);
    }

    void rest()
    {
        fCircuit.rest(netlist(), fRate, fState[0]);
        fState[1] = fState[0];
    }

    double process(int ch, double in) { return -fCircuit.process(fState[ch], in); }

private:
    static Netlist netlist()
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(-9.0);
        const int p = n.node(), a = n.node(), base = n.node(), collector = n.node(), emitter = n.node(), out = n.node();
        n.resistor(in, p, kPickupOhms);
        n.inductor(p, a, kPickupHenries);
        n.capacitor(a, base, 5e-9);
        n.resistor(vcc, base, 470e3);
        n.resistor(base, 0, 68e3);
        n.transistor(collector, base, emitter, { 100e-9, 110.0, 10.0, true });
        n.resistor(emitter, 0, 3.9e3);
        n.capacitor(emitter, 0, 47e-6);
        n.resistor(collector, vcc, 10e3);
        n.capacitor(collector, out, 10e-9);
        n.resistor(out, 0, 500e3);
        n.output(out);
        return n;
    }

    double fRate = 192000.0;
    Circuit<4, 2> fCircuit;
    Circuit<4, 2>::State fState[2];
};

// Tone Bender Professional MkII (Sola Sound, 1966), the OC75 version: a germanium transistor in front of a Fuzz Face's
// pair, so there's far more fuzz, thinner in the lows and with more bite. Nothing biases the first transistor but its own
// leakage, so it hardly conducts at rest: soft playing sputters and dies away sooner than on a Fuzz Face. All three are
// solved as one circuit: the pair's input is no plain load to cut the first one off at.
class ToneBender {
public:
    // `collector`: the last transistor's collector resistor, 8.2k on the pedal (see FuzzFace)
    void design(double rate, double attack, double collector)
    {
        fRate = rate;
        fAttack = std::clamp(attack, 0.001, 0.999);
        fCollector = collector;
        fLevel = (collector + 470.0) / (8.2e3 + 470.0);
        fCircuit.design(netlist(), rate);
    }

    void rest()
    {
        fCircuit.rest(netlist(), fRate, fState[0]);
        fState[1] = fState[0];
    }

    double process(int ch, double in) { return -fLevel * fCircuit.process(fState[ch], in); }

private:
    static constexpr circuit::Transistor kOc75 { 1e-6, 70.0, 10.0, true };
    static constexpr circuit::Transistor kLast { 1e-6, 110.0, 10.0, true };

    Netlist netlist() const
    {
        Netlist n;
        const int in = n.input(), vcc = n.supply(-9.0);
        const int p = n.node(), a = n.node(), b1 = n.node(), c1 = n.node();
        n.resistor(in, p, kPickupOhms);
        n.inductor(p, a, kPickupHenries);
        n.capacitor(a, b1, 4.7e-6);
        n.resistor(b1, 0, 10e3);
        n.transistor(c1, b1, 0, kOc75);
        n.resistor(c1, b1, 470e3); // the leakage
        n.capacitor(c1, b1, 100e-12);
        n.resistor(vcc, c1, 10e3);

        const int b2 = n.node(), c2 = n.node(), c3 = n.node(), e3 = n.node();
        const int out = n.node(), tap = n.node(), wiper = n.node();
        n.capacitor(c1, b2, 100e-9);
        n.resistor(e3, b2, 100e3);
        n.resistor(vcc, c2, 47e3);
        n.transistor(c2, b2, 0, kOc75);
        n.transistor(c3, c2, e3, kLast);
        n.capacitor(c2, b2, 100e-12);
        n.capacitor(c3, c2, 100e-12);
        n.resistor(vcc, tap, 470.0);
        n.resistor(tap, c3, fCollector);
        n.capacitor(tap, out, 10e-9);
        n.resistor(out, 0, 100e3);
        n.resistor(e3, wiper, 1e3 * (1.0 - fAttack));
        n.resistor(wiper, 0, 1e3 * fAttack);
        n.capacitor(wiper, 0, 4.7e-6);
        n.output(out);
        return n;
    }

    double fRate = 192000.0;
    double fAttack = 0.5, fCollector = 8.2e3, fLevel = 1.0;
    Circuit<8, 6> fCircuit;
    Circuit<8, 6>::State fState[2];
};

} // namespace drives

} // namespace lunarrig
