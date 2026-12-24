#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Makes src/engine/dsp/GuitarBodies.hpp, the Acoustic Sim's guitar bodies (needs NumPy; a few seconds).

A guitar's body is a set of resonances. The low ones are few, strong and known: the air in the body moving through the
soundhole (about 100 Hz on a dreadnought), the top moving with it (about 200), the back, and the first ways the top moves
in halves and thirds. Above 400 Hz or so there are one or two in every 100 Hz, Q 20 to 60 (Richardson; Rossing and
Fletcher), too many to name and different on every guitar, so here they're dealt out at random at that density. What they
add up to does have a shape: dips either side of the two big ones, a scoop from 400 to 900 Hz, and a rise into the treble.

BODIES gives each guitar its low resonances (Hz, Q) and that shape (Hz, dB). The script picks the resonances' signs, deals
out the high ones from many seeds, sets every gain so that the sum follows the shape, and keeps the best.

The dreadnought's shape is a few rounded readings of how a steel-string's microphone differs from the pickup under the same
strings, averaged over 40 performances of GuitarSet (Xi, Bittner, Pauwels, Ye and Bello, ISMIR 2018; CC BY 4.0); none of its
audio is used, here or in the plugin. The others are that shape moved: a jumbo's resonances lower and stronger, a parlor's
higher with its middle left in, a classical's without the steel strings' treble. docs/Architecture.md 4.11, "The Acoustic
Sim's body".

    python3 tools/make_guitar_bodies.py            writes the header
    python3 tools/make_guitar_bodies.py --show     prints each body's response against its shape too
"""
import itertools
import pathlib
import sys

import numpy as np

MODES = 64          # a multiple of 8 (AVX)
DIRECT = 4800.0     # Hz: above it the resonances run together, and the strings come straight through
OUT = pathlib.Path(__file__).resolve().parent.parent / "src/engine/dsp/GuitarBodies.hpp"

BODIES = [
    ("Dreadnought", [(103, 11), (196, 13), (232, 20), (300, 25), (352, 25), (394, 25)],
     [(55, -16), (80, -7), (103, 9), (145, -3), (196, 11.5), (232, 4), (285, -3.5), (350, -1.5), (500, -5.5),
      (800, -5.5), (1100, 1), (1500, 0), (2000, 4), (3500, 5), (5000, 8), (9000, 10), (17000, 10)]),
    ("Jumbo", [(92, 10), (176, 12), (210, 18), (268, 25), (320, 25), (372, 25)],
     [(55, -12), (72, -5), (92, 10.5), (130, -2), (176, 12.5), (210, 5), (260, -3), (320, -2), (450, -6.5),
      (800, -7), (1100, 0), (1500, -1), (2000, 3), (3500, 5.5), (5000, 8), (9000, 10), (17000, 10)]),
    ("Parlor", [(126, 12), (238, 14), (285, 20), (355, 25), (420, 25), (478, 25)],
     [(55, -22), (95, -9), (126, 6), (175, -4), (238, 10.5), (285, 5), (345, -1), (430, 1), (600, -1), (900, 0),
      (1200, 2), (1700, 2), (2300, 5), (3500, 6), (5000, 7), (9000, 7.5), (17000, 7.5)]),
    ("Classical", [(98, 12), (204, 13), (238, 20), (292, 27), (368, 25), (425, 25)],
     [(55, -17), (78, -8), (98, 8.5), (142, -3), (204, 11.5), (238, 5.5), (290, -1), (370, 0), (500, -3), (800, -4),
      (1200, -1), (1700, -1), (2300, 0), (3500, -0.5), (5000, -1), (9000, -2), (17000, -2)]),
]

GRID = np.geomspace(55.0, 17000.0, 1600)
STEP = np.log2(GRID[1] / GRID[0])


def band_pass(f, centre, q):
    return 1.0 / (1.0 + 1j * q * (f / centre - centre / f))


def high_pass(f, corner):
    s = 1j * f / corner
    return s * s / (s * s + s * np.sqrt(2.0) + 1.0)


def smoothed(power, octaves):
    kernel = np.ones(max(1, int(round(octaves / STEP))))
    return np.convolve(power, kernel, "same") / np.convolve(np.ones_like(power), kernel, "same")


def design(low, shape, seed, signs, modes=MODES, rounds=50):
    rng = np.random.default_rng(seed)
    f, q = [a for a, _ in low], [b for _, b in low]
    x = float(f[-1])
    while len(f) < modes:
        x += 46.0 * (1.0 + x / 3000.0) * rng.uniform(0.5, 1.5)
        f.append(x)
        q.append(rng.uniform(22.0, 40.0) * min(1.0, (2500.0 / x) ** 0.5))
    f, q = np.array(f, float), np.array(q, float)
    first = len(low)
    sign = np.where(rng.random(modes) < 0.5, -1.0, 1.0)
    sign[:first] = signs
    # to one side of the guitar and the other: the low ones radiate all round, the rest as they like
    side = np.where(f > 270.0, np.where(rng.random(modes) < 0.5, -1.0, 1.0), 0.0)

    at, db = np.log2([a for a, _ in shape]), [b for _, b in shape]
    target = 10.0 ** (np.interp(np.log2(GRID), at, db) / 10.0)
    direct_gain = 10.0 ** (np.interp(np.log2(9000.0), at, db) / 20.0)
    each, direct = band_pass(GRID[None], f[:, None], q[:, None]), direct_gain * high_pass(GRID, DIRECT)
    gain = 10.0 ** (np.interp(np.log2(f), at, db) / 20.0)
    gain[first:] *= 0.5
    index = np.searchsorted(GRID, f).clip(0, len(GRID) - 1)
    is_low = np.arange(modes) < first
    for _ in range(rounds):
        power = np.abs(direct + (sign * gain) @ each) ** 2
        want = np.where(is_low, (smoothed(target, 1 / 8) / smoothed(power, 1 / 8))[index],
                        (smoothed(target, 1 / 3) / smoothed(power, 1 / 3))[index])
        gain = np.clip(gain * want ** 0.2, 0.02, 20.0)
    power = np.abs(direct + (sign * gain) @ each) ** 2
    miss = 10.0 * np.log10(smoothed(power, 1 / 6) / smoothed(target, 1 / 6))
    low_part, high_part = (GRID > 70) & (GRID < 450), GRID >= 450
    dip = np.max((10.0 * np.log10(smoothed(power, 1 / 3) / power))[high_part])
    worst = np.max(np.abs(miss[high_part]))
    return dict(worst=worst, f=f, q=q, gain=sign * gain, side=side * gain, direct=direct_gain, power=power, target=target,
                low=np.sqrt(np.mean(miss[low_part] ** 2)), high=np.sqrt(np.mean(miss[high_part] ** 2)), dip=dip)


def best(low, shape):
    signs = min(itertools.product((1.0, -1.0), repeat=len(low) - 1),
                key=lambda s: design(low, shape, 3, (1.0,) + s, modes=24, rounds=25)["low"])
    tries = [design(low, shape, seed, (1.0,) + signs) for seed in range(150)]
    return min(tries, key=lambda d: d["low"] + d["high"] + d["worst"] / 3.0 + d["dip"] / 15.0)


def main():
    out = ["// SPDX-License-Identifier: MIT", "// Copyright (c) 2026 singularity098", "//",
           "// Made by tools/make_guitar_bodies.py, which says what this is. Don't edit it by hand.", "",
           "#pragma once", "", "namespace lunarrig {", "",
           "// One resonance: where, how sharp, its level (its sign is its phase), and its part in the difference between two",
           "// microphones either side of the guitar", "struct BodyMode {", "    float hz, q, gain, side;", "};", "",
           f"constexpr int kBodyModes = {MODES};", f"constexpr float kBodyDirectHz = {DIRECT:.1f}f;", "",
           "struct GuitarBody {", "    float direct; // the strings straight through, above kBodyDirectHz",
           "    int low;      // how many of the modes are the low ones, placed by hand", "    BodyMode modes[kBodyModes];",
           "};", "", f"constexpr GuitarBody kGuitarBodies[{len(BODIES)}] = {{"]
    for name, low, shape in BODIES:
        d = best(low, shape)
        print(f"{name}: {d['low']:.1f} dB RMS from its shape below 450 Hz, {d['high']:.1f} above (worst {d['worst']:.1f}), deepest dip {d['dip']:.1f} dB,"
              f" top resonance {d['f'][-1]:.0f} Hz")
        if "--show" in sys.argv:
            for hz in (62, 80, 90, 103, 125, 145, 176, 196, 232, 270, 330, 400, 500, 700, 1000, 1500, 2000, 3500, 5000, 9000):
                got, want = (10 * np.log10(np.interp(hz, GRID, smoothed(d[k], 1 / 6))) for k in ("power", "target"))
                print(f"    {hz:5d} Hz {got:6.1f} dB, meant {want:6.1f}")
        out.append(f"    // {name}")
        out.append(f"    {{ {d['direct']:.4f}f, {len(low)}, {{")
        cells = [f"{{ {a:.1f}f, {b:.1f}f, {c:.4f}f, {e + 0.0:.4f}f }}" for a, b, c, e in zip(d["f"], d["q"], d["gain"], d["side"])]
        out += ["        " + ", ".join(cells[i:i + 2]) + "," for i in range(0, MODES, 2)]
        out.append("    } },")
    out += ["};", "", "} // namespace lunarrig", ""]
    OUT.write_text("\n".join(out))


if __name__ == "__main__":
    main()
