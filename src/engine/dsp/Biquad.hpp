// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>

namespace lunarrig {

// Biquad filter (transposed direct form II) with RBJ cookbook designs
class Biquad {
public:
    void setLowShelf(double sampleRate, double freq, double gainDb, double slope = 1.0)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = angle(sampleRate, freq);
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / 2.0 * std::sqrt((a + 1.0 / a) * (1.0 / slope - 1.0) + 2.0);
        const double sa = 2.0 * std::sqrt(a) * alpha;
        set(a * ((a + 1) - (a - 1) * cw + sa),
            2 * a * ((a - 1) - (a + 1) * cw),
            a * ((a + 1) - (a - 1) * cw - sa),
            (a + 1) + (a - 1) * cw + sa,
            -2 * ((a - 1) + (a + 1) * cw),
            (a + 1) + (a - 1) * cw - sa);
    }

    void setHighShelf(double sampleRate, double freq, double gainDb, double slope = 1.0)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = angle(sampleRate, freq);
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / 2.0 * std::sqrt((a + 1.0 / a) * (1.0 / slope - 1.0) + 2.0);
        const double sa = 2.0 * std::sqrt(a) * alpha;
        set(a * ((a + 1) + (a - 1) * cw + sa),
            -2 * a * ((a - 1) + (a + 1) * cw),
            a * ((a + 1) + (a - 1) * cw - sa),
            (a + 1) - (a - 1) * cw + sa,
            2 * ((a - 1) - (a + 1) * cw),
            (a + 1) - (a - 1) * cw - sa);
    }

    void setPeak(double sampleRate, double freq, double gainDb, double q)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = angle(sampleRate, freq);
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / (2.0 * q);
        set(1 + alpha * a, -2 * cw, 1 - alpha * a, 1 + alpha / a, -2 * cw, 1 - alpha / a);
    }

    void setHighPass(double sampleRate, double freq, double q = M_SQRT1_2)
    {
        const double w = angle(sampleRate, freq);
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / (2.0 * q);
        set((1 + cw) / 2, -(1 + cw), (1 + cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
    }

    void setLowPass(double sampleRate, double freq, double q = M_SQRT1_2)
    {
        const double w = angle(sampleRate, freq);
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / (2.0 * q);
        set((1 - cw) / 2, 1 - cw, (1 - cw) / 2, 1 + alpha, -2 * cw, 1 - alpha);
    }

    // Flat, but turns the phase: with q 0.7071 it does what two such low-passes (or high-passes) in a row do to it
    void setAllPass(double sampleRate, double freq, double q = M_SQRT1_2)
    {
        const double w = angle(sampleRate, freq);
        const double cw = std::cos(w);
        const double alpha = std::sin(w) / (2.0 * q);
        set(1 - alpha, -2 * cw, 1 + alpha, 1 + alpha, -2 * cw, 1 - alpha);
    }

    // A peak like setPeak()'s that keeps its analog shape near the top of the spectrum. The bilinear transform behind
    // the cookbook squeezes everything towards Nyquist: at 44.1 kHz a one-octave 8 kHz band at +15 dB is 2.7 dB short
    // at 16 kHz. Here the poles are the analog ones (impulse invariance) and the zeros are solved so that the
    // response is the analog one at DC, at the centre and a little below it (after M. Vicanek, "Matched Second Order
    // Digital Filters", 2016, with that third point in place of his): within 0.2 dB up to 12 kHz. A cut is the boost
    // turned upside down.
    void setPeakMatched(double sampleRate, double freq, double gainDb, double q)
    {
        const double w = angle(sampleRate, freq);
        // low down the two are the same, and the solving below loses its precision
        if (w < 0.1)
            return setPeak(sampleRate, freq, gainDb, q);
        const double a = std::pow(10.0, std::fabs(gainDb) / 40.0);
        const Poles p = matchedPoles(w, a * q);
        const double qq = q * q, aa = a * a;
        // the numerator's |B|^2 over sin^2(w/2) at a frequency, less what DC gives it
        auto need = [&](double at, double s) {
            const double u = at - 1.0 / at;
            const double h = (aa + u * u * qq) / (1.0 / aa + u * u * qq);
            return (p.power(s) * h - p.dc * (1.0 - s)) / s;
        };
        constexpr double kBelow = 0.55;
        const double s0 = square(std::sin(0.5 * w)), s1 = square(std::sin(0.5 * w * kBelow));
        const double r0 = need(1.0, s0), r1 = need(kBelow, s1);
        const double n2 = (r0 - r1) / (4.0 * (s1 - s0));
        const double n1 = std::max(0.0, r0 - 4.0 * n2 * (1.0 - s0));
        const double sum = std::sqrt(p.dc), diff = std::sqrt(n1); // B(1) and B(-1)
        const double half = 0.5 * (sum + diff);
        const double b0 = 0.5 * (half + std::sqrt(std::max(0.0, half * half + n2)));
        const double b1 = 0.5 * (sum - diff), b2 = -n2 / (4.0 * b0);
        if (gainDb >= 0.0)
            set(b0, b1, b2, 1.0, p.a1, p.a2);
        else
            set(1.0, p.a1, p.a2, b0, b1, b2);
    }

    // A low-pass like setLowPass()'s without its extra roll-off towards Nyquist (Vicanek's matched low-pass)
    void setLowPassMatched(double sampleRate, double freq, double q = M_SQRT1_2)
    {
        const double w = angle(sampleRate, freq);
        if (w < 0.1)
            return setLowPass(sampleRate, freq, q);
        const Poles p = matchedPoles(w, q);
        const double s = square(std::sin(0.5 * w));
        const double n1 = std::max(0.0, (p.power(s) * q * q - p.dc * (1.0 - s)) / s);
        const double sum = std::sqrt(p.dc), b0 = 0.5 * (sum + std::sqrt(n1));
        set(b0, sum - b0, 0.0, 1.0, p.a1, p.a2);
    }

    // What a filter has heard and said, kept outside it: one design can then serve several channels
    struct History {
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    };

    // Direct form I, for filters whose controls sweep. process() below keeps partial sums made with the coefficients
    // of the moment, so each new set of them steps the output (a high cut swept over a held note ticked every 32
    // samples); these are plain samples, which mean the same to any set.
    float process(float x, History& h) const
    {
        const double y = fB0 * x + fB1 * h.x1 + fB2 * h.x2 - fA1 * h.y1 - fA2 * h.y2;
        h.x2 = h.x1;
        h.x1 = x;
        h.y2 = h.y1;
        h.y1 = y;
        return static_cast<float>(y);
    }

    float process(float x)
    {
        const double y = fB0 * x + fZ1;
        fZ1 = fB1 * x - fA1 * y + fZ2;
        fZ2 = fB2 * x - fA2 * y;
        return static_cast<float>(y);
    }

    void reset() { fZ1 = fZ2 = 0.0; }

    // Any analog second-order section, (b2 s^2 + b1 s + b0) / (a2 s^2 + a1 s + a0) with s in rad/s, through the
    // bilinear transform with s = c (1 - z^-1) / (1 + z^-1); c = 2 * sampleRate, or prewarped by the caller
    void setAnalog(double c, double b2, double b1, double b0, double a2, double a1, double a0)
    {
        const double c2 = c * c;
        set(b2 * c2 + b1 * c + b0, 2.0 * (b0 - b2 * c2), b2 * c2 - b1 * c + b0,
            a2 * c2 + a1 * c + a0, 2.0 * (a0 - a2 * c2), a2 * c2 - a1 * c + a0);
    }

private:
    // Radians a sample. A frequency past what the sample rate holds (a treble at 5 kHz in an 8 kHz project) counts as the
    // top of it: designed up there, the filter would run away.
    static double angle(double sampleRate, double freq) { return 2.0 * M_PI * std::min(freq / sampleRate, 0.49); }

    static double square(double x) { return x * x; }

    // An analog resonance's poles in z, and the denominator's power |A|^2 against s = sin^2(w/2)
    struct Poles {
        double a1, a2, dc, nyquist;
        double power(double s) const { return dc * (1.0 - s) + nyquist * s - 16.0 * a2 * s * (1.0 - s); }
    };
    static Poles matchedPoles(double w, double q)
    {
        const double d = 0.5 / q, decay = std::exp(-d * w);
        const double turn = d <= 1.0 ? std::cos(std::sqrt(1.0 - d * d) * w) : std::cosh(std::sqrt(d * d - 1.0) * w);
        const double a1 = -2.0 * decay * turn, a2 = decay * decay;
        return { a1, a2, square(1.0 + a1 + a2), square(1.0 - a1 + a2) };
    }

    void set(double b0, double b1, double b2, double a0, double a1, double a2)
    {
        fB0 = b0 / a0;
        fB1 = b1 / a0;
        fB2 = b2 / a0;
        fA1 = a1 / a0;
        fA2 = a2 / a0;
    }

    double fB0 = 1.0, fB1 = 0.0, fB2 = 0.0, fA1 = 0.0, fA2 = 0.0;
    double fZ1 = 0.0, fZ2 = 0.0;
};

} // namespace lunarrig
