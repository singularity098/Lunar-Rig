// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <cmath>
#include <cstdint>

namespace lunarrig {

// What an LV2 host's tempo counts. LV2 gives the position in the time signature's beats (eighths in 6/8) and the
// tempo in "beats" a minute, which the spec takes for the same ones, but Ardour's are quarter notes (or whatever note
// its tempo is set in), qtractor's the signature's beats. The host doesn't say, so it's found from how fast its
// position moves: from two stretches of playing in a row that agree, a tenth of a second at 120. Until then a tempo
// counts quarter notes, as in the other formats. Used by our patch to DPF's LV2 wrapper (patches/dpf/0004).
class HostBeatRate {
public:
    // A position the host sent. `beat`: the signature's beats since the start of the song; `clock`: where in the
    // audio it is, in seconds, counted by us; `speed`: the transport's (0: stopped).
    void position(double beat, double clock, double bpm, double beatUnit, double beatsPerBar, double speed)
    {
        const Position now { beat, clock, bpm, beatUnit, beatsPerBar, speed };
        const Position from = fFrom;
        if (!(speed > 0.0 && bpm > 0.0 && beatUnit > 0.0))
        {
            fFrom = Position {};
            fSeen = 0.0;
            return;
        }
        if (from.speed != speed || from.bpm != bpm || from.beatUnit != beatUnit || from.beatsPerBar != beatsPerBar)
        {
            fFrom = now;
            fSeen = 0.0;
            return;
        }
        const double told = (clock - from.clock) * bpm * speed / 60.0;
        if (told < kStretch)
            return;
        fFrom = now;
        const double seen = nearest((beat - from.beat) / told);
        if (seen > 0.0 && seen == fSeen)
            learn(seen, beatUnit);
        fSeen = seen; // (0 after a jump: a loop, a locate)
    }

    // The signature's beats for each one the host's tempo counts
    double beats(double beatUnit) const
    {
        if (!(beatUnit > 0.0))
            return 1.0;
        return fSignature ? 1.0 : beatUnit / fTempoUnit;
    }

    // Quarter notes for each one the host's tempo counts
    double quarters(double beatUnit) const { return beatUnit > 0.0 ? beats(beatUnit) * 4.0 / beatUnit : 1.0; }

private:
    struct Position {
        double beat = 0.0, clock = 0.0, bpm = 0.0, beatUnit = 0.0, beatsPerBar = 0.0, speed = 0.0;
    };

    static constexpr double kStretch = 0.1; // of the host's beats: positions come in ticks, a 960th or so

    // The ratio two note values can have, dotted ones included (a tempo in dotted quarters in 6/8: 3); 0 if none is near
    static double nearest(double ratio)
    {
        for (const double known : { 0.125, 0.25, 0.5, 1.0, 1.5, 2.0, 3.0, 4.0, 6.0, 8.0 })
            if (std::fabs(ratio - known) < 0.08 * known)
                return known;
        return 0.0;
    }

    void learn(double ratio, double beatUnit)
    {
        if (ratio == beats(beatUnit))
            return; // as we have it
        // the signature's own beats, or a note value; where the signature's beat is a quarter, both are the same
        fSignature = ratio == 1.0 && beatUnit != 4.0;
        fTempoUnit = beatUnit / ratio;
    }

    Position fFrom;
    double fSeen = 0.0;
    bool fSignature = false;  // the tempo counts the time signature's beats, whatever they are
    double fTempoUnit = 4.0;  // else this note value: 4 a quarter, 8 an eighth
};

} // namespace lunarrig
