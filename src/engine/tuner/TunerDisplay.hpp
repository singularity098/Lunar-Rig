// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <cmath>

namespace lunarrig {

// Where `cents` off the note sits on the tuner's arc, -1 to 1 for -50 to +50: even near the centre and closer together
// further out, so the last few cents, where the tuning happens, get most of the room (2 cents move the needle 2.4 times
// as far as on an even scale)
inline float tunerArc(float cents)
{
    constexpr float kEven = 8.0f; // cents either way that are nearly evenly spaced
    return std::asinh(std::clamp(cents, -50.0f, 50.0f) / kEven) / std::asinh(50.0f / kEven);
}

// What the tuner shows: the UI's readings (a frequency every now and then) made into a note, its cents and a needle
// (docs/Architecture.md 4.9). No DPF, so the tests and benchmarks can run it.
//
// One smoothing whose speed follows the pitch's own (a "one euro" filter): nearly still while a string rings, so the
// needle doesn't twitch, and quick while a peg is turned. Before 2026-12-25 it was a median of five readings, an
// average and the needle's easing one after another, always as slow: 170 ms behind the hand.
class TunerDisplay {
public:
    static constexpr double kHold = 1.0;           // seconds the last note stays after its last reading
    static constexpr double kStillHz = 0.7;        // the smoothing's cutoff while the pitch is still...
    static constexpr double kHzPerCent = 0.25;     // ...and what each cent per second of movement adds to it
    static constexpr double kSpeedHz = 2.5;        // the smoothing of that speed
    static constexpr double kFirstSpeed = 15.0;    // cents per second a new note starts from: it settles after the pick
    static constexpr double kNewNoteCents = 60.0;  // a reading this far off is another note, once the next one agrees
    static constexpr double kNoteMargin = 5.0;     // cents past the halfway point before the note's name changes
    static constexpr double kNeedleSeconds = 0.02; // the needle's easing between readings

    // A frequency in Hz (above 0) read at `now` (seconds, any clock)
    void reading(double frequency, double now)
    {
        const double pitch = 1200.0 * std::log2(frequency / 440.0);
        const bool wasActive = active(now);
        if (wasActive && std::fabs(pitch - fPitch) > kNewNoteCents)
        {
            // another note, unless it's one stray reading
            const bool agreed = fPending && std::fabs(pitch - fPendingPitch) < kNewNoteCents / 2;
            fPending = true;
            fPendingPitch = pitch;
            if (!agreed)
                return;
            start(pitch);
        }
        else if (!wasActive)
            start(pitch);
        else
        {
            const double dt = std::clamp(now - fSeenAt, 0.001, 0.25);
            fSpeed += ((pitch - fLastPitch) / dt - fSpeed) * share(kSpeedHz, dt);
            fPitch += (pitch - fPitch) * share(kStillHz + kHzPerCent * std::fabs(fSpeed), dt);
        }
        fPending = false;
        fLastPitch = pitch;
        fSeenAt = now;
        fSeen = true;
    }

    // Moves the needle; call it every frame
    void tick(double now)
    {
        const double dt = std::clamp(now - fTickedAt, 0.0, 0.1);
        fTickedAt = now;
        fNeedle += (fPitch - fNeedle) * (1.0 - std::exp(-dt / kNeedleSeconds));
    }

    bool active(double now) const { return fSeen && now - fSeenAt < kHold; }
    bool hasNote() const { return fSeen; }

    // The nearest note (MIDI) with A4 at `reference` Hz; it keeps its name a little past halfway to the next
    int note(double reference)
    {
        const double at = semitones(fPitch, reference);
        if (fNote < 0 || std::fabs(at - fNote) > 0.5 + kNoteMargin / 100.0)
            fNote = static_cast<int>(std::lround(at));
        return fNote;
    }
    double cents(double reference) { return 100.0 * (semitones(fPitch, reference) - note(reference)); }
    double needleCents(double reference) { return 100.0 * (semitones(fNeedle, reference) - note(reference)); }
    double frequency() const { return 440.0 * std::exp2(fPitch / 1200.0); }

private:
    static double share(double cutoff, double dt) { return 1.0 - std::exp(-2.0 * M_PI * cutoff * dt); }
    static double semitones(double pitch, double reference)
    {
        return 69.0 + pitch / 100.0 - 12.0 * std::log2(reference / 440.0);
    }
    // A new note shows at once, the needle too
    void start(double pitch)
    {
        fPitch = fNeedle = pitch;
        fSpeed = kFirstSpeed;
        fNote = -1;
    }

    double fPitch = 0.0, fNeedle = 0.0, fLastPitch = 0.0; // cents from 440 Hz
    double fSpeed = 0.0;                                  // cents per second, smoothed
    double fPendingPitch = 0.0;
    double fSeenAt = 0.0, fTickedAt = 0.0;
    int fNote = -1;
    bool fSeen = false, fPending = false;
};

} // namespace lunarrig
