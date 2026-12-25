// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Oversampler.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace lunarrig {

// The circuit nearly every wah pedal since 1967 has, solved as a circuit (Cry Baby, Vox V847). The guitar comes through
// 68k and a small capacitor onto the base of a transistor, where an inductor and a capacitor to ground ring; the
// transistor amplifies what's there about 30 times; and the pedal's pot hands some of that, through a follower, to the
// capacitor's other end, which makes it act up to 30 times its size and pulls the resonance down: heel down 400 Hz, toe
// down 2.2 kHz with nothing handed back. Out of that come, by themselves, the things a plain resonant filter hasn't: a
// peak that's sharp at the heel (Q 8) and broad at the toe (Q 2), lows that thin out below it, highs that never quite
// go, and a transistor that growls when it's played hard, the peak giving way a little with it.
//
// Three states (two capacitors, the inductor), the trapezoidal rule, and one equation in the base's voltage to solve,
// which only ever rises, so a Newton step or two find it. The states are voltages and currents: any part can change
// while it plays, the pot every sample (Circuit.hpp, the drives' solver, would have to design its stage again each time).
// It runs at 2x the sample rate.
class WahCircuit {
public:
    struct Voicing {
        double low = 400.0, high = 2200.0; // Hz, heel and toe
        double resonance = 1.0;            // 1: a Cry Baby's; twice that is twice as sharp
        double coupling = 10e-9;           // F, the input capacitor: a bigger one lets more of the lows in
        double lows = 0.0;                 // 1: the lows go round the filter, as in a bass wah
        double gain = 1.0;
    };

    // Non-RT
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        for (Channel& c : fChannels)
            c.oversampler.prepare();
        fGlide = 1.0 - std::exp(-1.0 / (0.012 * sampleRate));
        fBelowG = std::tan(M_PI * kBelowHz / sampleRate);
        snap();
        reset();
    }

    // RT. The circuit glides there over some 30 ms.
    void setVoicing(const Voicing& v)
    {
        // the heel may be above the toe (the Auto Wah's Low and High): the pot then works the other way round
        fTarget = { std::log2(v.low), std::log2(v.high), std::log2(v.resonance), std::log2(v.coupling), v.lows, v.gain };
    }

    void snap()
    {
        fNow = fTarget;
        design();
    }

    void reset()
    {
        for (Channel& c : fChannels)
        {
            c.input = c.coil = c.sweep = c.base = c.stage = c.below = 0.0;
            c.slope = 1.0;
            c.oversampler.reset();
        }
    }

    // RT. Once a frame, before process(): 0 heel .. 1 toe, evenly in octaves
    void move(double position)
    {
        if (fNow != fTarget)
        {
            bool arrived = true;
            for (size_t i = 0; i < fNow.size(); ++i)
            {
                fNow[i] += (fTarget[i] - fNow[i]) * fGlide;
                arrived = arrived && std::fabs(fTarget[i] - fNow[i]) < 1e-4;
            }
            if (arrived)
                fNow = fTarget;
            design();
            fPosition = -1.0;
        }
        if (position != fPosition)
        {
            fPosition = position;
            const double octaves = fNow[1] + (fNow[0] - fNow[1]) * (1.0 - position);
            // how much of the output the pot hands back, for the capacitor to act (top / f)^2 times its size
            fBack = std::max(0.0, std::exp2(2.0 * (fTop - octaves)) - 1.0);
        }
    }

    // RT. One sample of channel `channel` (0 or 1). The oversampling turns the highs' phase: a dry sound to be mixed with
    // this one has to go through an Oversampler2x too, doing nothing in between.
    float process(uint32_t channel, float x)
    {
        Channel& c = fChannels[channel];
        const float wet = c.oversampler.process(x, [&](float v) { return static_cast<float>(step(c, v)); });
        if (fNow[4] <= 0.0)
            return wet;
        return wet + static_cast<float>(below(c.below, x) * fNow[4]);
    }

private:
    // The parts, a Cry Baby GCB-95's: ohms and henries, in the order of the text above. The coil's losses (kCoilOhms in
    // series, kAcross beside it, in siemens) are those that give the resonance measured on a real one.
    static constexpr double kSource = 68e3, kBaseLoad = 360e3, kVocal = 1.5e3, kFollower = 90.0;
    static constexpr double kCoil = 0.5, kCoilOhms = 62.0, kAcross = 1.0 / 22e3;
    static constexpr double kLosses = 17e-6;   // S, what the source and the base take: Resonance can't change that part
    static constexpr double kCoilTop = 2250.0; // Hz, where 0.5 H and 10 nF ring; another toe gets another coil
    static constexpr double kStage = 34.0;  // the transistor stage's gain
    static constexpr double kSwing = 0.108; // V at the base that would swing the collector all the way
    static constexpr double kBias = 0.37;   // where on its curve it sits: the 2nd harmonic of a real one
    static constexpr double kRest = 0.99536872011480404; // (1 + kBias^4)^(-1/4)
    static constexpr double kVolts = 4.36;  // what 0 dBFS is, coming from a guitar: as for the drives (DriveCircuits.hpp)
    static constexpr double kStageTop = 0.66 * kSwing, kStageBottom = -1.41 * kSwing; // more than stage() gives
    static constexpr double kCloseEnough = 2e-3, kSlack = 1e-6 * kSwing;
    static constexpr int kMostSteps = 24;
    static constexpr double kBelowHz = 350.0;

    struct Channel {
        Oversampler2x oversampler;
        double input = 0.0, coil = 0.0, sweep = 0.0; // the input capacitor, the inductor, the sweep capacitor
        double base = 0.0, stage = 0.0, slope = 1.0; // the last solution, where the next one starts
        double below = 0.0;
    };

    // The transistor stage: unit slope at 0, a little asymmetric, flat once the collector has nowhere left to go
    static double stage(double v, double& slope)
    {
        constexpr double kAt = kBias * kRest, kSlope = kRest * kRest * kRest * kRest * kRest;
        const double x = v / kSwing + kBias;
        const double r = 1.0 / std::sqrt(std::sqrt(1.0 + square(square(x))));
        slope = square(square(r)) * r / kSlope;
        return (x * r - kAt) * kSwing / kSlope;
    }

    static double square(double x) { return x * x; }

    // The lows that go round the filter. A slope this gentle and this high up is what adds up with what the circuit
    // still lets through: within 1 dB of flat under 110 Hz, and no hole below the peak, wherever the pedal is.
    double below(double& state, double x) const
    {
        const double v = (x - state) * fBelowG / (1.0 + fBelowG), y = v + state;
        state = y + v;
        return y;
    }

    void design()
    {
        fTop = std::max(fNow[0], fNow[1]);
        const double high = std::exp2(fTop), sharp = std::exp2(fNow[2]);
        const double half = 0.5 / (2.0 * fSampleRate); // half a step
        const double coil = kCoil * kCoilTop / high, sweep = 1.0 / (coil * square(2.0 * M_PI * high));
        const double ohms = kCoilOhms * coil / kCoil / sharp;
        const double across = std::max(1e-6, (kAcross + kLosses) / sharp - kLosses);
        const double gCoil = half / coil;
        fCoilG = 1.0 / (1.0 + gCoil * ohms);
        fCoilStep = 2.0 * gCoil;
        fCoilOhms = ohms;
        const double coilG = gCoil * fCoilG;
        fInStep = 2.0 * half / std::exp2(fNow[3]);
        fInG = 1.0 / (kSource + 0.5 * fInStep);
        fSweepStep = 2.0 * half / sweep;
        fSweepG = 1.0 / (kFollower + 0.5 * fSweepStep);
        fCoilX = coilG;
        fTank = 1.0 / (1.0 / kVocal + across + coilG + fSweepG);
        fA = fInG + 1.0 / kBaseLoad + (1.0 - fTank / kVocal) / kVocal;
        fB = fSweepG * fTank / kVocal;
        fOut = fNow[5] * kStage / kVolts;
    }

    double step(Channel& c, double x)
    {
        const double in = (x * kVolts - c.input) * fInG;
        const double coil = c.coil * fCoilG;
        const double tank = fSweepG * c.sweep - coil;
        const double want = in + tank * fTank / kVocal, back = fB * fBack;
        // fA v + back stage(v) = want, from where the last sample left it. It has one answer, between these two; a step
        // that leaves them (from one side of the clipped wave to the other and back, for good) is halved instead.
        double low = (want - back * kStageTop) / fA, high = (want - back * kStageBottom) / fA;
        double v = c.base, y = c.stage, slope = c.slope;
        for (int k = 0; k < kMostSteps; ++k)
        {
            const double left = want - fA * v - back * y;
            (left > 0.0 ? low : high) = v;
            const double newton = v + left / (fA + back * slope);
            const bool inside = newton > low - kSlack && newton < high + kSlack; // (rounding isn't leaving)
            const double next = inside ? newton : 0.5 * (low + high), move = next - v;
            v = next;
            y = stage(v, slope);
            if (inside && std::fabs(move) < kCloseEnough * kSwing) // (what's left is about its square)
                break;
        }
        const double x1 = (v / kVocal + tank - fSweepG * fBack * y) * fTank; // the coil's end
        const double coilNow = coil + fCoilX * x1, sweepNow = (x1 + fBack * y - c.sweep) * fSweepG;
        const double inNow = in - v * fInG;
        c.input += fInStep * inNow;
        c.coil += fCoilStep * (x1 - fCoilOhms * coilNow);
        c.sweep += fSweepStep * sweepNow;
        c.base = v;
        c.stage = y;
        c.slope = slope;
        return y * fOut;
    }

    double fSampleRate = 48000.0;
    Channel fChannels[2];
    // log2 low, high, resonance, coupling; lows, gain
    std::array<double, 6> fNow { 8.64, 11.1, 0.0, -26.6, 0.0, 1.0 }, fTarget = fNow;
    double fGlide = 0.1, fPosition = -1.0, fBack = 0.0, fTop = 11.1, fBelowG = 0.01;
    double fCoilG = 1.0, fCoilStep = 0.0, fCoilOhms = 0.0, fCoilX = 0.0, fInStep = 0.0, fInG = 0.0, fSweepStep = 0.0, fSweepG = 0.0;
    double fTank = 0.0, fA = 1.0, fB = 0.0, fOut = 1.0;
};

} // namespace lunarrig
