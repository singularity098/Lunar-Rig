#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Draws resources/logo/lunar-rig-day.png: the logo's moon as it looks by day, for the Light base (owner, 2026-12-28: "more
like the moon actually looks in real life in the daytime sky", the shaded one of three; no meteor).

The seas and the rayed craters are where the real ones are; it's pale and low in contrast, lit from the lower left as the dark
one's sliver is, its far side fading into the sky. The same size as the logo's other layers, the moon in the same place
(lunar-rig.svg's viewBox: its centre at 67.3, 77.5 of 152 units).

Needs Pillow and NumPy. Run from the repository root, then python3 tools/embed_logo.py
"""
import math
import pathlib

import numpy as np
from PIL import Image

LOGO = pathlib.Path(__file__).resolve().parent.parent / "resources" / "logo"
S = 1000    # drawn this large, then scaled down
UNITS, CENTRE, RADIUS = 152, (67.3, 77.5), 62 * .86

# latitude, longitude, radius (degrees), how dark
SEAS = [(33, -16, 19, .85), (28, 17, 11.5, .95), (8.5, 31, 13, 1), (17, 59, 7.5, .95), (-7, 51, 11, .85), (-15, 35, 6, .85), (18, -57, 16, .85),
        (4, -50, 14, .8), (30, -48, 12, .7), (-8, -42, 13, .75), (-10, -23, 12, .8), (-21, -17, 11, .8), (-24, -39, 7, .95), (13, 4, 5, .7),
        (4, -8, 9, .6), (55, -25, 8, .55), (56, 5, 9, .5), (55, 25, 8, .45), (38, 30, 5, .5), (12, -22, 9, .55), (0, 18, 7, .5)]
# ... how bright, how many rays
CRATERS = [(-43, -11, 3, 1, 15), (10, -20, 3.2, .75, 12), (8, -38, 1.7, .6, 9), (24, -47, 1.6, .8, 8), (-9, 61, 2.4, .55, 10)]

y, x = np.mgrid[0:S, 0:S]
X, Y = ((x + .5) / S * 2 - 1) * 1.02, (1 - (y + .5) / S * 2) * 1.02
r = np.hypot(X, Y)
Z = np.sqrt(np.clip(1 - r * r, 0, 1))


def noise(base, seed, octaves=6):
    q, o = np.random.default_rng(seed), np.zeros((S, S))
    for k in range(octaves):
        n = base * 2 ** k
        o += np.asarray(Image.fromarray((q.random((n + 2, n + 2)) * 255).astype("uint8")).resize((S, S), Image.BICUBIC)).astype(float) / 255 * .55 ** k
    return (o - o.mean()) / o.std()


def smooth(a, b, t):
    q = np.clip((t - a) / (b - a), 0, 1)
    return q * q * (3 - 2 * q)


def at(lat, lon):
    a, b = math.radians(lat), math.radians(lon)
    return math.cos(a) * math.sin(b), math.sin(a), math.cos(a) * math.cos(b)


def angle(p, q, s): return np.degrees(np.arccos(np.clip(p[0] * q[0] + p[1] * q[1] + p[2] * s, -1, 1)))


# the seas, their shores ragged
U, V = X + noise(9, 1) * .022, Y + noise(9, 2) * .022
W = np.sqrt(np.clip(1 - U * U - V * V, 0, 1))
sea = np.zeros((S, S))
for lat, lon, R, k in SEAS:
    a, b, c = at(lat, lon)
    sea = np.maximum(sea, k * (1 - smooth(R * .55, R * 1.22, np.degrees(np.arccos(np.clip(U * a + V * b + W * c, -1, 1))))))
sea = np.clip(sea * (.92 + .10 * noise(14, 5)), 0, 1)
bright = np.zeros((S, S))
for lat, lon, R, k, n in CRATERS:
    a, b, c = at(lat, lon)
    d = np.degrees(np.arccos(np.clip(X * a + Y * b + Z * c, -1, 1)))
    turn, q = np.arctan2(Y - b, X - a), np.random.default_rng(int(abs(lat * 10)))
    rays = sum(np.maximum(0, np.cos((turn - q.uniform(-3.1, 3.1)) / 2)) ** 300 * q.uniform(.4, 1) for _ in range(n))
    bright = np.maximum(bright, k * np.clip(np.exp(-(d / R / 1.2) ** 2) + .5 * np.exp(-d / (R * 3)) + .55 * np.clip(rays, 0, 1) * np.exp(-d / (R * 6)), 0, 1))
land = 1 + .045 * noise(22, 7) + .02 * noise(90, 8, 3)
t = np.clip(sea * .95 - bright * .55, 0, 1)[..., None]
colour = (np.array([226, 229, 233.]) * (1 - t) + np.array([158, 168, 182.]) * t) * (.955 + .045 * land)[..., None] + bright[..., None] * 4
colour *= (1 - .10 * (1 - Z) ** 1.5)[..., None]
edge = np.clip((1 - r) * S / 2.04 + .5, 0, 1)
sun = np.array([-.55, -.5, .67])
sun /= np.linalg.norm(sun)
lit = smooth(-.35, .75, X * sun[0] + Y * sun[1] + Z * sun[2])[..., None]
colour = colour * (.35 + .65 * lit) + np.array([176, 188, 204.]) * .65 * (1 - lit)
moon = Image.fromarray(np.dstack([np.clip(colour, 0, 255), edge * (.55 + .45 * lit[..., 0]) * 255]).round().astype("uint8"))

like = Image.open(LOGO / "lunar-rig-moon.png").size
k = 4 * like[1] / UNITS     # placed on a canvas four times as large, so it lies where it should to a quarter pixel
size = round(2 * RADIUS * k * 1.02)
out = Image.new("RGBA", (like[0] * 4, like[1] * 4))
out.alpha_composite(moon.resize((size, size), Image.LANCZOS), (round(CENTRE[0] * k - size / 2), round(CENTRE[1] * k - size / 2)))
out.resize(like, Image.LANCZOS).save(LOGO / "lunar-rig-day.png", optimize=True)
