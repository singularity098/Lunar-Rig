# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The decals of the pedals (owner, 2026-12-22: "sticking with decals ... look really good and improved from before in
terms of detail and artistic touch", then the bold line style of three, "A is really great"): a picture of its own for
every block type, after its name or what it does, and for the spare pedals NAM pedal captures show. draw(name) gives a
pedal_art_kit.Art; preview: python3 pedal_art.py OUT.png [name ...]"""
import math
import random
import sys

import numpy as np

from pedal_art_kit import *  # noqa: F401,F403

ART = {}


def art(*names):
    def add(f):
        for n in names: ART[n] = f
        return f
    return add


# ---- DI boxes and preamps

@art("studiodi")
def microphone(a):
    a.rays(0, 3.2, 6.2, 8.4, 16, r2=7.3, c=COL, skip=(6, 7, 8, 9, 10))
    head = rect(-3.6, -2.2, 3.6, 8.2, 3.6); a.obj(head, w=.34, gap=.3)
    for x in (-2.1, 2.1): a.inside(head.buffer(-.9), ln([(x, 9), (x, 4.2)]))
    for y in (6.6, 5.4): a.inside(head.buffer(-.9), ln([(-4, y), (4, y)]))
    a.solid(rect(-3.6, 1.9, 3.6, 3.2), gap=.2)
    for x in (-2.0, 0, 2.0): a.inside(head.buffer(-.7), ln([(x, -.9 if x else -1.3), (x, 1.3)], .34), COL)
    a.curve([(-5.2, 1.4), (-5.0, -2), (-2.8, -4.2), (0, -4.8), (2.8, -4.2), (5, -2), (5.2, 1.4)], .42)
    a.line([(0, -4.8), (0, -8.4)], .5); a.solid(rect(-3, -9.4, 3, -8.3, .5)); a.light(0, 5.0, 1.4)

@art("valvedi")
def valve(a):
    a.rays(0, 1.5, 7.0, 8.8, 14, c=COL, r2=7.8, skip=(5, 6, 7, 8, 9))
    env = rect(-3.6, -4.6, 3.6, 7.6, 3.4).union(blob([(-1, 7), (-.4, 8.6), (0, 9.2), (.4, 8.6), (1, 7)])); a.obj(env, w=.34, gap=.3)
    a.obj(rect(-2.2, -2.2, 2.2, 4.6, .4)); a.lines([(-2.9, 5.6), (2.9, 5.6)], [(-2.9, -3.2), (2.9, -3.2)])
    a.lines([(-1.2, 5.6), (-1.2, 4.6)], [(1.2, 5.6), (1.2, 4.6)], [(-1.2, -2.2), (-1.2, -3.2)], [(1.2, -2.2), (1.2, -3.2)])
    a.line([(-1.1, -2.0), (-1.1, 2.6), (0, 4.0), (1.1, 2.6), (1.1, -2.0)], .36, COL); a.light(0, 1.0, 1.0)
    a.solid(rect(-3.4, -6.6, 3.4, -4.9, .4), gap=.2)
    for x in (-2.4, -1.2, 0, 1.2, 2.4): a.line([(x, -6.9), (x, -8.6)], .36)

@art("optodi")
def lighthouse(a):
    for s in (1, -1):
        a.fill(poly([(s * 2.6, 6.3), (s * 10, 9.0), (s * 10, 7.4)]), COL); a.fill(poly([(s * 2.6, 5.5), (s * 10, 6.0), (s * 10, 4.2)]), COL); a.fill(poly([(s * 2.6, 4.7), (s * 10, 2.7), (s * 10, 1.0)]), COL)
    t = poly([(-1.9, 3.4), (1.9, 3.4), (3.0, -7), (-3.0, -7)]); a.obj(t, w=.32)
    for y in (1.3, -2.1, -5.5): a.inside(t, poly([(-4, y), (4, y + .5), (4, y - 1.2), (-4, y - 1.7)]))
    a.obj(rect(-1.9, 3.7, 1.9, 7.2)); a.solid(rect(-2.7, 3.1, 2.7, 3.7)); a.solid(poly([(-2.4, 7.3), (2.4, 7.3), (0, 9.6)])); a.light(0, 5.45, 1.3)
    for i, y in enumerate((-7.2, -8.2, -9.2)): a.curve([(x, y + .28 * math.sin(x * 1.3 + i * 2)) for x in np.linspace(-9 + i * 1.6, 9 - i * 1.6, 24)], .3)

@art("hifipreamp")
def turntable(a):
    a.obj(circ(-1, 0, 8.4), w=.42)
    for r, s in ((7.2, 20), (6.2, 200), (5.2, 60)):
        for k in (0, 180): a.line(arc(-1, 0, r, s + k, s + k + 125))
    a.fill(circ(-1, 0, 3.6), COL); a.cut(circ(-1, 0, 2.2)); a.ring(-1, 0, 1.7, .22, COL); a.light(-1, 0, 1.35)
    a.cut(ln([(7.6, 7.0), (6.6, -1.2), (3.6, -4.8)], 1.3)); a.obj(circ(7.6, 7.0, 1.7)); a.dot(7.6, 7.0, .55)
    a.line([(7.5, 5.6), (6.6, -1.2), (3.9, -4.4)], .42); a.solid(rot(rect(2.3, -5.9, 4.0, -3.7, .2), -42, 3.2, -4.8))

@art("britishpreamp")
def crown(a):
    p = poly([(-8, 4.2), (-6.4, -4), (6.4, -4), (8, 4.2), (4, .4), (0, 6.6), (-4, .4)]); a.obj(p, w=.42)
    a.dots([(-8, 5.0), (8, 5.0)], .95); a.obj(circ(0, 7.6, 1.1), COL)
    for x in (-4.6, 4.6): a.obj(circ(x, 1.0 + .3, .01).buffer(.01)); a.solid(ngon(x, -1.2, 1.0, 4), COL)
    a.light(0, 0.6, 1.4); a.ring(0, .6, 1.55, .26, COL)
    a.obj(rect(-6.8, -6.8, 6.8, -4.2, .5), w=.36)
    for i, x in enumerate(np.linspace(-5.2, 5.2, 7)): a.dot(x, -5.5, .52, COL if i % 2 == 0 else INK)
    a.rays(0, 1, 9.0, 10.4, 24, c=INK, skip=tuple(range(7, 18)))

@art("driverdi")
def ram(a):
    for s in (1, -1):
        h = [(s * 1.6, 5.2), (s * 4.6, 7.6), (s * 8.2, 5.6), (s * 9.0, 1.2), (s * 6.6, -2.2), (s * 3.8, -1.0), (s * 4.2, 2.0), (s * 6.0, 2.2)]
        c = smooth(h); w = np.linspace(1.5, .25, len(c)); g = unary_union([circ(x, y, r) for (x, y), r in zip(c, w)]); a.obj(g, w=.32)
        for k in range(12, len(c) - 8, 9):
            (x0, y0), (x1, y1) = c[k], c[k + 1]; L = math.hypot(x1 - x0, y1 - y0); nx, ny = -(y1 - y0) / L, (x1 - x0) / L; r = w[k] * .86
            a.line([(x0 - nx * r, y0 - ny * r), (x0 + nx * r, y0 + ny * r)], .24)
    f = blob([(0, 6.0), (2.2, 5.0), (2.7, 2), (2.0, -2.2), (1.7, -5.8), (0, -7.2), (-1.7, -5.8), (-2.0, -2.2), (-2.7, 2), (-2.2, 5.0)]); a.obj(f, w=.36, gap=.25)
    for s in (1, -1):
        a.solid(leaf(s * .8, .6, s * 2.3, 1.9, .9), COL, gap=0); a.solid(leaf(s * .35, -5.4, s * 1.2, -4.6, .55), gap=0)
    a.line([(0, -1.6), (0, -6.2)], .22); a.light(0, 3.4, 1.15)

@art("dualdrive")
def daggers(a):
    for s in (1, -1):
        th = -42 * s
        a.cut(rot(rect(-1.4, -9, 1.4, 9), th))
        a.obj(rot(poly([(-1.1, -2.5), (-1.1, 6.5), (0, 9.8), (1.1, 6.5), (1.1, -2.5)]), th), w=.32); a.fill(rot(rect(-.13, 2.4, .13, 7.4), th), COL)
        a.solid(rot(rect(-3, -3.5, 3, -2.5, .45), th)); a.obj(rot(rect(-.75, -7.4, .75, -3.7), th))
        for y in (-4.6, -5.5, -6.4): a.fill(rot(rect(-.6, y - .15, .6, y + .15), th))
        a.solid(rot(circ(0, -8.2, .95), th), COL)
    a.light(0, 0, 1.5); a.ring(0, 0, 1.75, .3, COL); a.sky((0, 7.2), (-1.4, 5.4), (7.8, 0), (-7.8, 0), (0, -7.2))

@art("moderndrive")
def pistons(a):
    for s in (1, -1):
        th = -38 * s
        rod = poly([(-.9, -6), (-.6, 3.4), (.6, 3.4), (.9, -6)]); a.obj(rot(rod, th), gap=.2)
        a.obj(rot(rect(-2.7, 3.2, 2.7, 8.4, .5), th), w=.36, gap=.2)
        for y in (7.2, 6.2): a.fill(rot(rect(-2.5, y - .16, 2.5, y + .16), th), COL)
        a.ring(*at(0, 0, 4.8, 90 + th), .6, .26); a.obj(rot(circ(0, -6.6, 1.7), th), w=.36, gap=.2); a.fill(rot(circ(0, -6.6, .7), th))
    a.light(0, 0, 1.5); a.rays(0, 0, 1.9, 2.9, 8, w=.32, c=COL, a0=0)

@art("crossoverdrive")
def hourglass(a):
    for y in (8.2, -8.2): a.solid(rect(-6, y - .65, 6, y + .65, .5))
    for x in (-5.1, 5.1): a.line([(x, -7.4), (x, 7.4)], .42)
    g = blob([(-4, 7.4), (4, 7.4), (3.7, 4.2), (1.0, .9), (1.0, -.9), (3.7, -4.2), (4, -7.4), (-4, -7.4), (-3.7, -4.2), (-1.0, -.9), (-1.0, .9), (-3.7, 4.2)]); a.obj(g, w=.32)
    i = g.buffer(-.7); a.inside(i, rect(-5, 0, 5, 4.6), COL); a.inside(i, blob([(-6, -8), (-3, -5.8), (0, -3.6), (3, -5.8), (6, -8)]), COL)
    a.dots([(0, -2.0), (0, -2.9)], .2, COL); a.light(0, 0, 1.2)

# ---- drives

@art("boost")
def rocket(a):
    b = blob([(0, 9.4), (2.0, 6.4), (2.7, 2.6), (2.2, -2.6), (-2.2, -2.6), (-2.7, 2.6), (-2.0, 6.4)])
    for s in (1, -1): a.obj(poly([(s * 2.2, .6), (s * 5.0, -2.6), (s * 5.0, -5.4), (s * 2.0, -2.8)]), w=.34)
    a.obj(b, w=.38, gap=.2); a.inside(b, rect(-4, 6.0, 4, 10)); a.solid(rect(-1.6, -3.8, 1.6, -2.8, .2)); a.light(0, 3.2, 1.2); a.ring(0, 3.2, 1.35, .3)
    a.line([(0, -.4), (0, -2.2)], .3)
    a.solid(blob([(-1.4, -4.2), (1.4, -4.2), (1.5, -6), (0, -9.6), (-1.5, -6)]), COL); a.cut(blob([(-.6, -4.6), (.6, -4.6), (.5, -5.8), (0, -7), (-.5, -5.8)]))
    for x, y0, y1 in ((-3.4, -6.4, -8.6), (3.4, -6.4, -8.6), (-6.6, -3, -6), (6.6, -3, -6)): a.line([(x, y0), (x, y1)], .3, COL if abs(x) < 5 else INK)
    a.sky((-6.4, 5.6), (-4.6, 8.0), (6.2, 7.0), (5.2, 2.8), (-6.0, 1.6))

@art("overdrive")
def bonfire(a):
    f = blob([(0, 9.6), (1.2, 6.2), (3.6, 4.0), (3.4, 6.2), (5.6, 1.2), (4.6, -3.2), (0, -5.2), (-4.6, -3.2), (-5.4, .6), (-3.8, 3.4), (-3.2, 1.8), (-2.0, 5.2)]); a.obj(f, COL, w=.42)
    a.solid(blob([(.2, 4.6), (1.6, 1.8), (2.8, -.6), (2.0, -3.2), (0, -4.2), (-2.0, -3.2), (-2.7, -.8), (-1.2, 1.2)]), COL); a.cut(blob([(0, 1.4), (1.4, -1.0), (1.2, -2.8), (0, -3.6), (-1.2, -2.8), (-1.4, -1.0)])); a.light(0, -1.5, 1.2)
    for s in (1, -1):
        a.obj(rot(rect(-7, -7.6, 7, -5.8, .9), 13 * s, 0, -6.7), w=.36, gap=.2); x, y = at(0, -6.7, 6.0, 180 - 13 * -s if s < 0 else 13); a.ring(x, y, .38, .2)
    a.dots([(-5.4, 6.2), (5.8, 7.4), (-3.6, 8.6), (3.8, 8.9)], .24, COL)

@art("distortion")
def skull(a):
    h = blob([(0, 8.6), (4.6, 7.2), (6.4, 3.2), (5.8, -.8), (3.6, -2.8), (3.3, -5.0), (-3.3, -5.0), (-3.6, -2.8), (-5.8, -.8), (-6.4, 3.2), (-4.6, 7.2)]); a.obj(h, w=.42)
    for s in (1, -1): a.solid(blob([(s * 1.1, .6), (s * 3.0, 2.0), (s * 4.7, 1.0), (s * 4.2, -1.2), (s * 1.9, -1.6)]), COL, gap=0)
    a.fill(poly([(0, -.9), (.9, -2.9), (0, -2.5), (-.9, -2.9)]))
    for x in (-2.0, -.7, .7, 2.0): a.line([(x, -3.9), (x, -5.0)], .26)
    j = blob([(-3.2, -5.9), (3.2, -5.9), (2.7, -8.2), (0, -8.9), (-2.7, -8.2)]); a.obj(j, w=.38)
    for x in (-1.6, 0, 1.6): a.line([(x, -5.9), (x, -7.0)], .26)
    a.line([(3.2, 7.4), (2.4, 5.8), (3.3, 5.0), (2.6, 3.6)], .26); a.light(0, 5.0, 1.2)
    for s in (1, -1): a.lines([(s * 7.6, 5), (s * 9.4, 5.9)], [(s * 7.9, 2.4), (s * 9.9, 2.4)], [(s * 7.4, -.4), (s * 9.2, -1.2)], c=COL)

@art("fuzz")
def furball(a):
    n = 34; g = poly([at(0, .4, (8.2 if i % 2 == 0 else 6.4) + .5 * math.sin(i * 2.7), 90 + 180 * i / n) for i in range(2 * n)]); 
    for s in (1, -1): a.obj(poly([(s * 2.6, 5.4), (s * 5.4, 10.2), (s * 5.6, 4.6)]), COL)
    for s in (1, -1): a.solid(ell(s * 2.6, -7.8, 1.9, .9))
    a.obj(g, w=.36)
    for r, m, o in ((5.4, 15, 0),):
        for i in range(m): x, y = at(0, .4, r, 360 * i / m + o); x1, y1 = at(0, .4, r - 1.0, 360 * i / m + o + 9); a.line([(x, y), (x1, y1)], .24)
    a.obj(circ(0, 1.6, 2.9), w=.4, gap=.2); a.fill(circ(0, 1.6, 2.0), COL); a.light(0, 1.6, 1.25)
    m = blob([(-3, -2.6), (0, -2.9), (3, -2.6), (1.9, -4.6), (0, -5.1), (-1.9, -4.6)]); a.solid(m)
    for x in (-1.5, 1.5): a.cut(poly([(x - .5, -2.5), (x + .5, -2.5), (x, -3.7)]))

@art("gatedfuzz")
def flytrap(a):
    for s in (1, -1):
        c = blob([(s * .3, -3.4), (s * 4.0, -3.0), (s * 7.4, .6), (s * 7.6, 4.8), (s * 5.0, 3.2), (s * 1.8, .4)]); a.obj(c, w=.4)
        e = smooth([(s * 1.2, .2), (s * 3.2, 1.8), (s * 5.2, 3.4), (s * 7.4, 4.8)]); 
        for k in range(3, len(e), 6): x, y = e[k]; a.line([(x, y), (x - s * 1.6, y + 2.2)], .34)
        a.dots([(s * 4.0, -.6), (s * 5.6, 1.2), (s * 2.6, -1.8)], .36, COL)
    a.line([(0, -3.2), (.2, -6), (-.2, -9.2)], .5, s=True)
    for s in (1, -1): l = leaf(0, -8.6, s * 6.4, -5.8, 2.2); a.obj(l, COL); a.line([(s * .8, -8.2), (s * 5, -6.4)], .2, COL)
    a.light(0, 5.6, 1.1)
    for s in (1, -1): a.obj(leaf(s * .8, 6.0, s * 3.2, 7.8, 1.4)); a.line([(s * .4, 6.5), (s * .9, 7.6)], .2)

@art("envdrive")
def envelope(a):
    a.obj(rect(-8, -5.4, 8, 5.4, .5), w=.42); a.lines([(-7.6, -5.0), (-1.8, .4)], [(7.6, -5.0), (1.8, .4)], w=.32); a.cut(poly([(-8, 5.4), (0, -1.4), (8, 5.4)]).buffer(-.05)); a.line([(-7.6, 5.0), (0, -1.6), (7.6, 5.0), (-7.6, 5.0)], .42)
    s = unary_union([circ(*at(0, -.6, 2.0, 36 * i), .78) for i in range(10)] + [circ(0, -.6, 2.1)]); a.solid(s, COL); a.light(0, -.6, 1.4)
    for i, x in enumerate((-6, -3, 0, 3, 6)): a.line([(x, 6.8), (x, 8.8 if i % 2 == 0 else 7.9)], c=COL); a.line([(x, -6.8), (x, -8.8 if i % 2 == 0 else -7.9)], c=COL)

@art("bitcrusher")
def pixels(a):
    M = ["..#######..", ".#########.", "###########", "#oo#####oo#", "#oo##.##oo#", "####...####", ".#########.", "..#.#.#.#..", "..#.#.#.#.."]; k = 1.3
    for j, r in enumerate(M):
        for i, ch in enumerate(r):
            x, y = (i - 5.5) * k, 5.8 - j * k
            if ch != ".": a.fill(rect(x + .09, y - k + .09, x + k - .09, y - .09), COL if ch == "o" else INK)
    for x, y in ((-6.6, -6.0), (-2.6, -8.2), (1.6, -7.4), (5.6, -7.6), (-8.8, -2.8), (7.8, -4.4), (-5.4, -8.6), (3.4, -9.2)): a.fill(rect(x, y, x + .85, y + .85), COL)
    a.light(0, 7.8, 1.2); a.lines([(-1.7, 7.8), (-3.4, 7.8)], [(1.7, 7.8), (3.4, 7.8)], c=COL)

@art("jawari")
def sitar(a):
    t = 0
    a.obj(rect(-.8, -3, .8, 8.8, .2), w=.3); 
    for y in np.linspace(-1.6, 7.0, 9): a.line([(-1.2, y), (1.2, y)], .24)
    a.solid(poly([(-.8, 8.7), (.8, 8.7), (.5, 10), (-.5, 10)]))
    for i, y in enumerate((8.0, 6.6, 5.2, 3.8)): s = 1 if i % 2 else -1; a.line([(s * .8, y), (s * 2.6, y + .3)], .3); a.dot(s * 2.9, y + .35, .45)
    g = blob([(0, -1.6), (3.6, -3.2), (4.6, -6.0), (3.0, -8.8), (0, -9.8), (-3.0, -8.8), (-4.6, -6.0), (-3.6, -3.2)]); a.obj(g, w=.42, gap=.2)
    a.light(0, -4.5, 1.2); a.ring(0, -4.5, 1.6, .26, COL); a.solid(rect(-1.7, -7.7, 1.7, -7.0, .2), gap=0)
    for s in (1, -1):
        for r in (2.0, 3.2, 4.4): a.line(arc(s * 4.2, -4.8, r, 0 if s > 0 else 180, 48 if s > 0 else 132, 16), .28, COL)
        for r in (2.0, 3.2, 4.4): a.line(arc(s * 4.2, -4.8, r, 0 if s > 0 else 180, -30 if s > 0 else 210, 16), .28, COL)

# ---- dynamics

@art("compressor")
def anvil(a):
    v = poly([(-8.4, .6), (-4.2, -1.8), (-2.2, -2.2), (-2.6, -5.4), (-4.6, -6.6), (-4.6, -8), (4.6, -8), (4.6, -6.6), (2.6, -5.4), (2.2, -2.2), (5.6, -1.6), (6.4, .6)]).buffer(-.3).buffer(.3); a.obj(v, w=.42); a.line([(-6.6, -.3), (5.8, -.3)], .24)
    a.obj(rot(rect(-1.0 + 2, 6.2 - .5, 9.6, 7.0), 24, 1, 5), w=.34); hd = rot(rect(-2.4, 3.4, 1.6, 8.4, .4), 24, 0, 5.6); a.solid(hd, gap=.25)
    a.light(-1.2, 1.9, 1.05)
    for ang in (165, 140, 40, 15): a.line([at(-1.2, 1.9, 1.7, ang), at(-1.2, 1.9, 3.6 if ang in (165, 15) else 2.6, ang)], .32, COL)
    a.dots([(-6.0, 4.6), (-4.6, 6.4), (4.0, 3.0)], .24, COL)

@art("diodebridge")
def bridge(a):
    a.ring(0, 6.2, 2.4, .36, COL); a.light(0, 6.2, 1.3); a.rays(0, 6.2, 3.1, 4.0, 12, c=COL, skip=(6,))
    d = poly([(-9.6, -1.0)] + arc(0, -9.0, 12.4, 140, 40, 40) + [(9.6, -1.0), (9.6, -5.4), (-9.6, -5.4)]); d = poly([(-9.6, -.6), (-6, .9), (-3, 1.7), (0, 2.0), (3, 1.7), (6, .9), (9.6, -.6), (9.6, -5.6), (-9.6, -5.6)])
    a.obj(d, w=.38)
    for x, r in ((-6.0, 1.9), (0, 2.6), (6.0, 1.9)): h = circ(x, -3.6, r).union(rect(x - r, -6, x + r, -3.6)); a.cut(h); a.inside(d, h.buffer(.34).difference(h))
    a.curve([(-9.2, -1.8 + .3), (-6, -.05), (0, .95), (6, -.05), (9.2, -1.5)], .22)
    for i, y in enumerate((-6.6, -7.7, -8.8)):
        L = 8.6 - i * 2; a.lines([(-L, y), (-1.9 + i * .3, y)], [(1.9 - i * .3, y), (L, y)]); a.line([(-1.1 + i * .15, y), (1.1 - i * .15, y)], c=COL)

@art("consolecomp")
def clamp(a):
    for s in (1, -1):
        a.solid(rect(-3.4, s * 3.2 - .7, 3.4, s * 3.2 + .7, .35)); a.obj(rect(-1.0, min(s * 4, s * 7.6), 1.0, max(s * 4, s * 7.6)))
        for y in (4.8, 5.7, 6.6): a.line([(-.9, s * y - .3), (.9, s * y + .3)], .24)
        a.solid(rect(-4, s * 8.3 - .5, 4, s * 8.3 + .5, .5))
    a.line([(3.4, 8.3), (8, 8.3), (8, -8.3), (3.4, -8.3)], .55); a.line([(-3.4, 8.3), (-8, 8.3), (-8, -8.3), (-3.4, -8.3)], .55)
    a.obj(ell(0, 0, 3.6, 2.3), COL, w=.38); a.light(0, 0, 1.25)
    for s in (1, -1): a.lines([(s * 4.4, 0), (s * 6.4, 0)], [(s * 4.1, 1.3), (s * 5.8, 2.1)], [(s * 4.1, -1.3), (s * 5.8, -2.1)], c=COL)

@art("optostomp")
def bulb(a):
    g = circ(0, 2.2, 5.0).union(blob([(-3.9, .2), (-2.2, -4.0), (2.2, -4.0), (3.9, .2), (0, 2)])).buffer(.4).buffer(-.4); a.obj(g, w=.4)
    a.rays(0, 2.2, 6.3, 8.4, 14, r2=7.4, c=COL, skip=(6, 7, 8))
    a.line([(-1.1, -3.8), (-1.6, -.2), (-2.2, 1.6)], .28); a.line([(1.1, -3.8), (1.6, -.2), (2.2, 1.6)], .28); a.line([(-2.2, 1.6), (-1.4, 2.9), (0, 2.4), (1.4, 2.9), (2.2, 1.6)], .34, COL, True); a.light(0, 2.4, 1.15)
    for y in (-5.0, -6.1, -7.2): a.solid(rect(-2.3, y - .36, 2.3, y + .36, .34), gap=.1)
    a.solid(blob([(-1.4, -7.9), (1.4, -7.9), (0, -9.2)]), gap=.1)

@art("fetlimiter")
def bull(a):
    for s in (1, -1):
        a.solid(blob([(s * 3.0, 4.6), (s * 6.4, 4.6), (s * 8.4, 7.0), (s * 8.4, 9.6), (s * 9.8, 6.4), (s * 8.4, 3.2), (s * 5, 2.0), (s * 3.0, 2.4)])); a.obj(leaf(s * 3.4, 2.0, s * 7.6, .2, 2.0), w=.34)
    h = blob([(0, 5.6), (3.4, 5.0), (4.2, 1.6), (3.0, -2.4), (2.9, -5.2), (0, -6.4), (-2.9, -5.2), (-3.0, -2.4), (-4.2, 1.6), (-3.4, 5.0)]); a.obj(h, w=.42, gap=.2)
    for s in (1, -1): a.solid(leaf(s * 1.4, .6, s * 3.2, 1.7, .95), COL, gap=0); a.solid(ell(s * 1.2, -4.3, .62, .42, 30 * s), gap=0)
    a.curve([(-3.0, -2.6), (0, -2.0), (3.0, -2.6)], .28); a.lines([(0, 4.6), (0, 2.4)], [(-1.2, 4.2), (-.5, 2.8)], [(1.2, 4.2), (.5, 2.8)], w=.26)
    a.ring(0, -7.2, 1.55, .42, COL); a.light(0, -7.4, 1.05); a.line(arc(0, -7.2, 1.55, 40, 140), .42, COL)

@art("squashcomp")
def pumpkin(a):
    for s in (1, -1): a.obj(ell(s * 5.0, -1.4, 3.8, 5.2), w=.38)
    for s in (1, -1): a.obj(ell(s * 2.7, -1.6, 3.6, 5.8), w=.36)
    a.obj(ell(0, -1.6, 2.9, 6.0), w=.36)
    a.solid(blob([(-1, 4.0), (1, 4.0), (.9, 5.8), (2.4, 7.8), (.9, 7.9), (-.6, 6.2)])); a.curve([(1.4, 5.0), (3.8, 6.6), (5.4, 5.6), (4.6, 4.6), (3.9, 5.6), (5.6, 7.4)], .28, COL)
    face = [poly([(s * 1.6, .4), (s * 5.2, 1.2), (s * 3.8, 3.0)]) for s in (1, -1)] + [poly([(-5.8, -2.4), (-3.6, -3.6), (-2.6, -2.7), (-1.4, -3.9), (0, -3.0), (1.4, -3.9), (2.6, -2.7), (3.6, -3.6), (5.8, -2.4), (3.8, -5.8), (2.6, -5.0), (1.4, -6.3), (0, -5.4), (-1.4, -6.3), (-2.6, -5.0), (-3.8, -5.8)])]
    for f in face: a.solid(f, COL, gap=.2)
    a.light(0, -.9, 1.1)

@art("gate")
def castle(a):
    for s in (1, -1):
        t = rect(min(s * 4.6, s * 8.6), -8.4, max(s * 4.6, s * 8.6), 5.2); a.obj(t, w=.4)
        for x in (5.05, 6.6, 8.15): a.solid(rect(s * x - .55, 5.1, s * x + .55, 6.7), gap=0)
        a.solid(rect(s * 6.6 - .45, 1.2, s * 6.6 + .45, 3.2, .4), COL, gap=0); a.lines([(s * 5.1, -2), (s * 6.4, -2)], [(s * 6.8, -4), (s * 8.1, -4)], [(s * 5.1, -6), (s * 6.6, -6)], w=.22)
    a.obj(rect(-4.6, -8.4, 4.6, 3.0), w=.36)
    for x in (-3.4, -1.13, 1.13, 3.4): a.solid(rect(x - .62, 3.0, x + .62, 4.3), gap=0)
    g = circ(0, -2.8, 3.3).union(rect(-3.3, -8.4, 3.3, -2.8)); a.obj(g, w=.36)
    for x in (-2.0, 0, 2.0): a.inside(g, ln([(x, 2), (x, -7.0)], .3), COL); a.inside(g, poly([(x - .42, -6.8), (x + .42, -6.8), (x, -8.0)]), COL)
    for y in (-2.0, -4.2, -6.2): a.inside(g.buffer(-.2), ln([(-4, y), (4, y)], .26), COL)
    a.light(0, 7.2, 1.15); a.rays(0, 7.2, 1.7, 2.6, 8, c=COL, a0=0, skip=(5, 6, 7))

@art("humeliminator")
def hummingbird(a):
    for k, (x, y, w) in enumerate(((7.6, 9.4, 2.4), (9.2, 6.6, 2.3), (9.0, 3.6, 2.0))): a.obj(leaf(-.2, 1.6, x, y, w, .6), w=.32)
    a.obj(leaf(-.4, 1.8, 3.4, 9.6, 2.4, .6), w=.32)
    for x, y in ((3.4, -8.6), (1.6, -9.4), (5.0, -7.2)): a.obj(leaf(.2, -2.6, x, y, 1.3, .6), COL, w=.3)
    b = blob([(-3.4, 4.0), (-2.2, 4.9), (-.9, 4.2), (.6, 2.0), (1.6, -.6), (1.4, -3.4), (-.2, -3.2), (-2.0, -.8), (-2.8, 1.8)]); a.obj(b, w=.4, gap=.2)
    a.inside(b, blob([(-3.4, 3.0), (-1.0, 3.0), (-.4, 1.6), (-2.2, .2), (-3.6, 1.6)]).buffer(-.2), COL)
    a.line([(-3.2, 4.1), (-8.0, 5.4)], .26); a.dot(-2.2, 4.1, .28)
    a.curve([(-8.6, -9.4), (-7.8, -5), (-8.4, .8)], .32)
    for an in (60, 100, 140, 200, 240, 300, 0): x, y = at(-8.2, 2.4, 2.4, an); 
    a.obj(leaf(-7.9, -5.4, -4.2, -6.6, 1.6), w=.28)
    for an in (90, 45, 135, 0, 180, 225, 315): a.obj(leaf(*at(-8.2, 3.0, 1.0, an), *at(-8.2, 3.0, 2.9, an), 1.3), COL, w=.28)
    a.light(-8.2, 3.0, 1.1)

@art("volume")
def gramophone(a):
    a.obj(rect(-5.6, -9.2, 5.6, -5.4, .4), w=.42); a.solid(rect(-6.6, -10.0, 6.6, -9.1, .4)); a.line([(-4.2, -7.3), (4.2, -7.3)], .26, COL)
    a.solid(ell(-.6, -5.0, 4.0, .55), gap=.15); a.curve([(3.2, -5.0), (4.2, -3.0), (2.6, -1.4), (.4, -1.0)], .6)
    h = blob([(.8, -1.6), (-.6, -.8), (-3.4, 3.0), (-7.4, 5.6), (-4.6, 9.4), (.6, 10.2), (5.6, 8.0), (7.4, 3.4), (3.6, 2.6), (1.4, .2)])
    a.obj(h, w=.42, gap=.2)
    for x, y in ((-5.4, 8.4), (-1.8, 9.8), (2.6, 9.5), (6.2, 7.0)): a.line([(.2, .4), (x, y)], .26, COL)
    a.obj(ell(.2, 7.0, 6.9, 2.6, -14), w=.36); a.obj(ell(.2, 6.9, 2.0, .8, -14), COL)

@art("swell")
def wave(a):
    a.light(4.8, 6.2, 1.2); a.ring(4.8, 6.2, 1.8, .3, COL); a.rays(4.8, 6.2, 2.5, 3.5, 12, c=COL)
    w = blob([(-9.6, -5.4), (-8.0, -1.0), (-5.0, 3.6), (-.8, 5.8), (2.6, 4.4), (3.8, 1.4), (2.4, .2), (1.9, 2.0), (.2, 2.6), (-1.6, .6), (-1.0, -2.8), (2.6, -4.8), (9.6, -5.4), (9.6, -8), (-9.6, -8)]); a.obj(w, w=.44, gap=.3)
    for k in (1.1, 2.2, 3.3): c = LineString(smooth([(-9.6 + k * .9, -5.6), (-7.6 + k * .8, -1.4), (-4.8 + k * .6, 2.8 - k * .4), (-1.6 + k * .2, 4.6 - k * .7)])); a.inside(w.buffer(-.5), c.buffer(.14), COL if k == 2.2 else INK)
    for k in (1.0, 2.0): a.inside(w.buffer(-.4), LineString(smooth([(-3.2 - k, -7.0), (-2.6 - k * .6, -2.6 - k * .3), (1.6 - k, -5.6 - k * .5), (9, -5.9 - k * .6)])).buffer(.13), INK)
    a.dots([(4.4, -.2), (3.2, -1.2), (5.2, 1.4), (1.6, -1.0)], .3); a.line([(-8.6, -9.2), (8.6, -9.2)], .3, COL)

@art("killswitch")
def reaper(a):
    a.curve([(6.6, -9.4), (5.8, 0), (6.2, 8.6)], .5); bl = blob([(6.6, 9.0), (2.0, 9.8), (-3.2, 8.0), (-6.4, 4.4), (-2.4, 6.8), (2.4, 7.6), (6.6, 7.2)]); a.solid(bl, COL)
    c = blob([(-1.4, 5.4), (1.2, 4.0), (2.4, .6), (4.4, -3.0), (4.6, -9.2), (0, -9.2), (-6.6, -9.2), (-6.0, -3.0), (-4.6, .8), (-3.6, 4.0)]); a.obj(c, w=.44, gap=.3)
    f = blob([(-1.3, 3.6), (.6, 1.8), (.7, -.8), (-1.0, -2.2), (-2.9, -.8), (-3.0, 1.8)]); a.obj(f, w=.32); a.light(-1.15, .6, 1.15)
    for p in ([(-3.8, -3.4), (-4.4, -8.8)], [(-1.6, -3.6), (-1.4, -8.8)], [(1.0, -3.0), (1.8, -8.8)]): a.line(p, .28)
    a.obj(blob([(2.0, -1.2), (6.0, -1.6), (6.4, -3.0), (2.8, -3.6)]), w=.36); a.solid(rect(5.1, -3.0, 6.9, -1.6, .5), gap=.12)

# ---- EQ, pickups, acoustic

@art("eq.graphic")
def skyline(a):
    hs = [3.0, 5.6, 4.2, 7.6, 5.0, 9.2, 6.4, 4.0, 7.0, 3.4]; x = -14.6
    for i, h in enumerate(hs):
        w = 2.92; g = rect(x + .12, -4.6, x + w - .12, -4.6 + h); a.obj(g, w=.3)
        for r in range(int((h - .8) / 1.25)):
            for q in (0, 1): a.fill(rect(x + .72 + q * .95, -5.6 + h - r * 1.25 - .35, x + 1.24 + q * .95, -5.6 + h - r * 1.25 + .3), COL if (i * 7 + r * 3 + q * 5) % 4 == 0 else INK)
        x += w
    a.line([(-15.4, -4.8), (15.4, -4.8)], .4); a.sky((-10, 3.6), (-12.8, 1.4), (8.4, 4.2), (12.8, 2.0))

@art("eq.parametric")
def seaserpent(a):
    for x, r in ((-9.4, 1.5), (-4.4, 2.4), (1.6, 3.2)):
        g = circ(x, -2.2, r).difference(circ(x, -2.2, r - 1.5)).intersection(rect(-20, -2.2, 20, 9)); a.obj(g, w=.32)
        for an in (35, 62, 90, 118, 145): px, py = at(x, -2.2, r, an); qx, qy = at(x, -2.2, r + .85, an); a.fill(poly([at(x, -2.2, r + .12, an - 10), at(x, -2.2, r + .12, an + 10), (qx, qy)]), COL)
    n = blob([(6.0, -2.2), (6.4, .8), (7.6, 3.6), (9.8, 4.8), (12.4, 4.0), (13.4, 2.8), (12.6, 2.1), (10.0, 2.2), (9.0, .4), (8.8, -2.2)]); a.obj(n, w=.34); a.dot(10.4, 3.7, .3, COL); a.fill(poly([(8.4, 4.5), (9.8, 4.9), (8.6, 6.0)]), COL)
    a.cut(rect(-20, -4, 20, -2.3))
    for i, y in enumerate((-2.4, -3.5, -4.6)): a.curve([(x, y + .22 * math.sin(x * 1.2 + i * 2)) for x in np.linspace(-14 + i * 1.6, 14.4 - i * 1.6, 44)], .3)

@art("eq.graphic10")
def pines(a):
    xs = np.linspace(-17.5, 17.5, 10); hs = [5.2, 7.4, 6.0, 9.4, 7.0, 8.6, 10.4, 6.6, 8.0, 5.4]
    for i in list(range(0, 10, 2)) + list(range(1, 10, 2)):
        x, h = xs[i], hs[i]; a.line([(x, -5.6), (x, -4.2)], .5); c = COL if i % 3 == 1 else INK
        for k in range(3): t = h * (1 - .30 * k); g = poly([(x - 2.0 + .42 * k, -4.4 + h * .29 * k), (x + 2.0 - .42 * k, -4.4 + h * .29 * k), (x, -4.4 + h * .29 * k + h * .42)]); a.obj(g, c, w=.32)
    a.line([(-20.5, -5.8), (20.5, -5.8)], .36)

@art("eq.graphic15")
def balance(a):
    a.line([(0, 7), (0, -7.6)], .6); a.solid(rect(-3.6, -8.8, 3.6, -7.6, .4)); a.dot(0, 7.6, 1.0, COL); a.line([(-7, 5.0), (7, 5.0)], .5)
    for s in (1, -1): a.lines([(s * 6.6, 5), (s * 9.4, -1.6)], [(s * 6.6, 5), (s * 3.8, -1.6)]); a.solid(poly(arc(s * 6.6, -1.6, 3.2, 180, 360, 24)), COL)

@art("singlecoil")
def snail(a):
    b = blob([(-8.8, -5.8), (-4, -4.6), (3.6, -4.8), (5.8, -2.6), (6.4, .8), (8.2, 2.2), (9.6, .6), (9.2, -2.4), (7.4, -5.2), (4, -6.6), (-6, -6.8)]); a.obj(b, w=.42)
    for x in (8.0, 9.6): a.line([(x - .4, 2.2), (x + .4, 5.0)], .3); a.dot(x + .45, 5.3, .42)
    a.dot(8.4, .6, .28); a.obj(circ(-.8, .8, 6.1), w=.44, gap=.2)
    a.curve(spiral(-.8, .8, 1.7, 5.9, 2.15, 80), .42, COL); a.light(-.8, .8, 1.3); a.line([(-9.4, -7.8), (9.4, -7.8)])

@art("acoustic")
def acoustic(a):
    a.obj(rect(-.95, 1, .95, 7.6, .1), w=.3)
    for y in (3.6, 4.7, 5.8, 6.9): a.line([(-.9, y), (.9, y)], .22)
    a.solid(poly([(-1.1, 7.6), (1.1, 7.6), (1.5, 10), (-1.5, 10)]))
    for s in (1, -1): a.dots([(s * 2.1, 8.3), (s * 2.2, 9.4)], .36)
    g = blob([(0, 2.6), (3.2, 2.6), (4.0, .2), (3.2, -1.8), (4.9, -4.2), (4.7, -7.8), (2.2, -9.6), (0, -9.8), (-2.2, -9.6), (-4.7, -7.8), (-4.9, -4.2), (-3.2, -1.8), (-4.0, .2), (-3.2, 2.6)]); a.obj(g, w=.44, gap=.15)
    a.solid(rect(-.95, 0, .95, 3), gap=.1); a.ring(0, -2.6, 1.9, .5, COL); a.light(0, -2.6, 1.25); a.solid(rect(-2.2, -7.4, 2.2, -6.6, .2), gap=0)
    for x in (-.5, 0, .5): a.line([(x, -4.8), (x, -6.6)], .13)
    for s in (1, -1):
        for r in (6.4, 7.7, 9.0): a.line(arc(0, -4, r, 90 - s * 90 + 18, 90 - s * 90 - 18, 14), .3, COL)

# ---- modulation

@art("chorus")
def fish(a):
    def f(x, y, k, c):
        b = leaf(x - 2.6 * k, y, x + 2.8 * k, y, 2.7 * k); t = poly([(x - 2.2 * k, y), (x - 4.2 * k, y + 1.5 * k), (x - 3.6 * k, y), (x - 4.2 * k, y - 1.5 * k)])
        a.solid(t, c, gap=.1); a.obj(b, c, w=.34); a.dot(x + 1.5 * k, y + .25 * k, .24, c); a.line(arc(x + .9 * k, y, 1.1 * k, 140, 220, 10), .24, c); a.line([(x - .2 * k, y), (x - 1.4 * k, y)], .24, c)
    f(2.6, 7.4, .9, INK); f(-4.4, 4.7, 1.0, INK); f(5.4, 3.2, .95, INK); f(-5.0, -3.2, 1.0, INK); f(4.6, -4.4, .95, INK); f(-1.0, -7.2, .9, INK)
    b = leaf(-4.6, 0, 5.2, 0, 4.8); a.solid(poly([(-3.8, 0), (-7.4, 2.8), (-6.4, 0), (-7.4, -2.8)]), COL); a.obj(b, COL, w=.42, gap=.2); a.light(2.0, .1, 1.1)
    for x in (.2, -1.2, -2.5): a.line(arc(x + .4, 0, 1.5 - .15 * (1 - x), 130, 230, 12), .3, COL)
    a.dots([(8.6, .6), (9.3, 1.7), (8.9, 6.2), (-9, -.2), (-8.6, 7.4)], .24)

@art("flanger")
def jet(a):
    sw = [poly(smooth([(-9.8, -9.0 + k * 1.5), (-4, -8.4 + k * 1.4), (.6 - k * .4, -4.4 + k * 1.1)]) + smooth([(1.0 - k * .4, -4.0 + k * 1.1), (-4, -7.8 + k * 1.4), (-9.8, -8.6 + k * 1.5)])) for k in range(3)]
    for g in sw: a.fill(g.buffer(.12), COL)
    T = lambda g: rot(g, -42)
    b = blob([(0, 10), (1.0, 7), (1.25, 2), (1.1, -4.8), (0, -6.4), (-1.1, -4.8), (-1.25, 2), (-1.0, 7)])
    w = poly([(0, 3.4), (8.6, -1.6), (8.6, -3.2), (0, -.6), (-8.6, -3.2), (-8.6, -1.6)]); t = poly([(0, -3.6), (3.4, -5.8), (3.4, -6.9), (0, -5.6), (-3.4, -6.9), (-3.4, -5.8)])
    a.obj(T(w), w=.38, gap=.25); a.obj(T(t), w=.34, gap=.25); a.obj(T(b), w=.4, gap=.15)
    for s in (1, -1): a.solid(T(rect(s * 4.2 - .5, -1.6, s * 4.2 + .5, 1.4, .4)))
    x, y = at(0, 0, 1.0, 48); a.light(x, y, 1.1); a.inside(T(b).buffer(-.5), T(rect(-1, 6.6, 1, 7.6))); a.sky((-6.4, 5.4), (-3.6, 8.2), (7.4, -6.6), (4.6, -8.4))

@art("phaser")
def nautilus(a):
    k = math.log(3.05) / (2 * pi); R = lambda t: .72 * math.exp(k * t); P = lambda t, f=1: (R(t) * f * math.cos(t + 2.4) + .8, R(t) * f * math.sin(t + 2.4) - .6)
    T = 4.32 * pi; out = [P(t) for t in np.linspace(T - 2 * pi, T, 90)]; g = poly(out + [P(T - 2 * pi)]); a.obj(g, w=.44)
    a.line([P(t) for t in np.linspace(3.0, T, 160)], .42)
    for t in np.arange(T - .9, 5.2, -.42): p, q = P(t), P(t - 2 * pi); m = P(t - .20, .5 * (1 + 1 / 3.05)); a.line([p, m, q], .28, COL if t > T - 2 * pi else INK, True)
    a.light(.8, -.6, 1.15)

@art("barberpole")
def barber(a):
    t = rect(-2.8, -5.8, 2.8, 5.0); a.obj(t, w=.4); i = t.buffer(-.75)
    for k in range(-3, 5): y = k * 2.9 - 1; a.inside(i, poly([(-3, y), (3, y + 3.2), (3, y + 4.5), (-3, y + 1.3)]), COL if k % 2 else INK)
    for y in (5.6, -6.4): a.solid(rect(-3.8, y - .6, 3.8, y + .6, .5), gap=.12)
    a.obj(circ(0, 8.0, 1.9), w=.36); a.light(0, 8.0, 1.2); a.obj(poly(arc(0, -7.1, 2.8, 180, 360, 24)), w=.36); a.dot(0, -9.9, .4)
    for s in (1, -1): a.line([(s * 3.8, 5.6), (s * 5.6, 5.6), (s * 5.6, -6.4), (s * 3.8, -6.4)], .4); a.lines([(s * 3.2, 8.6), (s * 4.6, 9.2)], [(s * 3.3, 7.6), (s * 5.0, 7.6)], c=COL)

@art("modsweeper")
def broom(a):
    T = lambda g: rot(g, -38); a.ring(3.6, 3.8, 5.0, .34, COL); a.cut(T(rect(-3.4, -9.6, 3.4, 9.6)), 0)
    a.obj(T(rect(-.5, -1.2, .5, 10.4, .4)), w=.32); b = T(blob([(-1.0, -1.6), (1.0, -1.6), (2.6, -4.4), (3.1, -9.4), (0, -9.0), (-3.1, -9.4), (-2.6, -4.4)])); a.obj(b, w=.42)
    for x0, x1 in ((-.5, -1.7), (0, 0), (.5, 1.7)): a.line(list(T(LineString([(x0, -4.6), (x1, -8.4)])).coords), .28)
    a.solid(T(rect(-1.5, -2.9, 1.5, -1.5, .4)), COL)
    a.light(5.6, -4.6, 1.1); a.spark(5.6, -4.6, 2.4, .26, COL); a.cut(circ(5.6, -4.6, 1.15)); a.sky((8.0, -1.4), (3.0, -7.6), (8.6, -7.4), (-1.6, 7.2), (-7.0, 3.4), (-4.4, 5.6))

@art("tremolo")
def jellyfish(a):
    for i, x in enumerate((-4.2, -2.5, -.85, .85, 2.5, 4.2)): a.curve([(x + .75 * math.sin(t * 1.25 + i * 1.1) * min(1, t / 2), .6 - t) for t in np.linspace(0, 9.4 if i in (2, 3) else 7.6 - (i in (0, 5)) * 1.4, 18)], .34, COL if i % 2 == 0 else INK)
    b = poly(arc(0, 1.6, 6.4, 0, 180, 40, 7.2) + [(-5.4, .4), (-4.2, 1.2), (-3.1, .2), (-2.0, 1.2), (-1.0, .1), (0, 1.1), (1.0, .1), (2.0, 1.2), (3.1, .2), (4.2, 1.2), (5.4, .4)]); a.obj(b, w=.44, gap=.2)
    a.line(arc(0, 2.4, 4.9, 20, 160, 30, 5.0), .28, COL); a.light(0, 4.4, 1.2)
    for s in (1, -1): a.dots([(s * 2.4, 3.4), (s * 3.7, 2.6)], .34); a.lines(arc(0, 2, 8.0, 90 - s * 90 + s * 6, 90 - s * 90 + s * 34, 12), arc(0, 2, 9.3, 90 - s * 90 + s * 10, 90 - s * 90 + s * 30, 12), w=.28)

@art("rotary")
def windmill(a):
    t = poly([(-2.0, 1.6), (2.0, 1.6), (3.4, -9), (-3.4, -9)]); a.obj(t, w=.42); a.obj(rect(-.9, -9, .9, -6.2, .0).union(circ(0, -6.2, .9))); a.solid(rect(-.5, -3.6, .5, -2.4)); a.solid(poly(arc(0, 1.7, 2.3, 0, 180, 24)))
    for k in range(4):
        th = 45 + 90 * k + 8; g = rot(rect(.3, 2.2, 2.5, 9.6), th); a.obj(g, COL if k % 2 else INK, w=.32, gap=.2); a.line([at(0, 0, 1.2, 90 + th), at(0, 0, 9.7, 90 + th)], .36)
        for y in (3.7, 5.2, 6.7, 8.2): a.fill(rot(rect(.4, y - .13, 2.4, y + .13), th), COL if k % 2 else INK)
    a.light(0, 0, 1.3); a.line([(-8.4, -9.2), (8.4, -9.2)], .36)

@art("doubler")
def cherries(a):
    a.curve([(-4.0, -1.0), (-3.0, 3.2), (.8, 7.8)], .42); a.curve([(4.2, -1.6), (3.6, 3.2), (.8, 7.8)], .42); a.solid(rot(rect(-.2, 7.4, 2.0, 8.6, .3), 20, .8, 7.8))
    l = leaf(1.2, 8.0, 9.4, 6.0, 3.4); a.obj(l, w=.36); a.line([(2.2, 7.8), (7.8, 6.4)], .24); a.lines([(4.0, 7.4), (4.8, 8.4)], [(5.4, 7.0), (6.2, 7.8)], [(4.0, 7.4), (4.4, 6.2)], [(5.4, 7.0), (5.8, 5.8)], w=.22)
    for x, y in ((-4.2, -4.6), (4.4, -5.2)): a.obj(circ(x, y, 3.9), COL, w=.46, gap=.2); a.line(arc(x, y, 2.8, 110, 165, 14), .36, COL)
    a.light(-4.0, -4.9, 1.1); a.fill(circ(4.6, -5.5, 1.0), COL)

@art("ringmod")
def saturn(a):
    p = circ(0, 0, 5.0); a.obj(p, w=.44)
    for y, h in ((2.6, .9), (-3.0, .8)): a.inside(p.buffer(-.7), rot(rect(-6, y, 6, y + h), 22))
    for A, B, c in ((9.6, 2.9, COL), (7.6, 2.0, INK)):
        r = ell(0, 0, A, B).difference(ell(0, 0, A - (.75 if c == COL else .34), B - (.55 if c == COL else .30))); front = r.intersection(rect(-12, -9, 12, 0)); back = r.intersection(rect(-12, 0, 12, 9))
        a.fill(rot(back, 22).difference(p.buffer(.25)), c); f = rot(front, 22); a.cut(f, .22); a.fill(f, c)
    a.light(-.6, 1.3, 1.05); a.sky((-7.4, 6.2), (-3.4, 8.2), (7.2, -6.6), (3.6, -8.4), (8.4, 8.0), (-8.0, -6.8))

@art("warble")
def songbird(a):
    a.curve([(-9.4, -6.0), (-3, -5.2), (3, -6.0), (9.4, -5.0)], .55); a.solid(leaf(5.8, -5.2, 8.6, -2.6, 1.7)); a.solid(leaf(-6.4, -5.8, -8.8, -8.4, 1.6)); a.line([(-6.8, -5.6), (-8.6, -3.6)], .3); a.solid(leaf(-8.2, -4.2, -9.4, -1.8, 1.2))
    a.obj(poly([(-4.2, -1.2), (-9.0, -.4), (-8.6, 1.4), (-3.4, 1.6)]), w=.36)
    b = blob([(-4.6, -.4), (-3.6, -3.4), (-.4, -4.6), (2.8, -3.0), (4.2, .4), (5.0, 3.4), (4.0, 5.8), (1.6, 6.0), (.2, 4.2), (-1.4, 2.0)]); a.obj(b, w=.44, gap=.15)
    a.solid(poly([(4.7, 4.8), (7.2, 5.6), (4.9, 4.0)]), COL, gap=.05); a.solid(poly([(4.9, 3.8), (6.8, 3.4), (4.9, 3.2)]), COL, gap=.05); a.dot(3.0, 4.6, .36)
    a.obj(leaf(1.6, 1.2, -5.6, -2.2, 3.0), COL, w=.36); a.lines([(.2, .4), (-3.6, -1.4)], w=.24, c=COL)
    for x in (-.6, 1.0): a.line([(x, -4.4), (x, -5.4)], .3)
    a.light(8.2, 8.0, 1.05); a.line([(9.2, 7.8), (9.2, 9.9)], .01); a.curve([(-6, 6.6), (-3.6, 7.6), (-1.4, 6.6), (.6, 7.8)], .3, COL); a.curve([(-7, 4.8), (-5, 5.7), (-3.2, 4.9)], .3, COL)

@art("slicer")
def katana(a):
    T = lambda g, dx=0, dy=0: rot(mv(g, dx, dy), 38); h1 = circ(0, 0, 5.4).intersection(rect(-9, 0, 9, 9)); h2 = circ(0, 0, 5.4).intersection(rect(-9, -9, 9, 0))
    for g, d in ((h1, 1.4), (h2, -1.4)):
        a.obj(T(g, d * .5, d), COL, w=.46); s = 1 if d > 0 else -1
        for an in (30, 62, 90, 118, 150): a.line(list(T(LineString([at(0, 0, 1.0, s * an), at(0, 0, 4.4, s * an)]), d * .5, d).coords), .32, COL)
    b = poly([(-10, 0), (-9, .55), (5, .55), (5, -.55), (-8.6, -.55)]); a.solid(T(b), gap=.35); a.solid(T(rect(5.0, -1.4, 5.7, 1.4, .3))); a.obj(T(rect(5.9, -.7, 10.6, .7, .3)), w=.3)
    for x in (7, 8.2, 9.4): a.fill(T(ngon(x, 0, .42, 4)))
    a.light(-4.8, 5.6, 1.05); a.dots([(-7.2, 3.4), (-6.6, 7.6), (5.2, -6.6), (7, -4.2)], .28, COL)

@art("swarm")
def honeycomb(a):
    cs = [at(0, 0, 4.7, 60 * k) for k in range(6)]
    for i, (x, y) in enumerate(cs): a.obj(ngon(x, y, 2.55, 6, 0 + 30), w=.36) if i % 3 else a.fill(ngon(x, y, 2.2, 6, 30), COL)
    a.obj(ngon(0, 0, 2.55, 6, 30), COL, w=.42); a.light(0, 0, 1.2)
    def bee(x, y, t):
        T = lambda g: rot(mv(g, x, y), t, x, y)
        for s in (1, -1): a.obj(T(ell(s * 1.05, .5, 1.15, .62, s * 32)), w=.22)
        b = ell(0, 0, .8, 1.35); a.solid(T(b), COL, gap=.12); [a.cut(T(b.intersection(rect(-2, q, 2, q + .34)))) for q in (-.1, -.8)]; a.solid(T(circ(0, 1.45, .5)), gap=.05)
    for x, y, t in ((0, 8.5, -60), (8.0, 5.8, -130), (8.2, -5.2, 150), (0, -8.6, 100), (-8.1, -5.4, 40), (-8.0, 5.6, -20)): bee(x, y, t)

@art("chaosmod")
def attractor(a):
    x, y, z = .1, 0, 20.; P = []
    for i in range(9400):
        dx, dy, dz = 10 * (y - x), x * (28 - z) - y, x * y - 8 / 3 * z; x += dx * .004; y += dy * .004; z += dz * .004
        if i > 5200 and i % 4 == 0: P.append((x * .48, (z - 24.5) * .42))
    n = len(P); a.line(P[:n // 2], .2); a.line(P[n // 2:], .2, COL); a.light(4.1, 1.0, 1.25); a.cut(circ(-4.1, 1.0, .9)); a.dot(-4.1, 1.0, .5)

# ---- reverb

@art("reverb")
def cathedral(a):
    for s in (1, -1): x0, x1 = sorted((s * 4.0, s * 7.8)); a.obj(rect(x0, -9, x1, 4.4), w=.38); a.obj(poly([(x0 - .3, 4.4), (x1 + .3, 4.4), (s * 5.9, 10)]), w=.38); a.solid(rect(s * 5.9 - .65, .4, s * 5.9 + .65, 2.6).union(circ(s * 5.9, 2.6, .65)), COL, gap=0); a.solid(rect(s * 5.9 - .65, -4.6, s * 5.9 + .65, -2.4).union(circ(s * 5.9, -2.4, .65)), COL, gap=0)
    a.obj(poly([(-4, -9), (4, -9), (4, 3.2), (0, 7.4), (-4, 3.2)]), w=.38); a.obj(circ(0, 1.6, 2.9), w=.36)
    for k in range(8): a.fill(leaf(*at(0, 1.6, 1.3, 45 * k), *at(0, 1.6, 2.5, 45 * k), .75), COL)
    a.light(0, 1.6, 1.15); d = poly([(-2.0, -9), (-2.0, -5.0), (0, -2.6), (2.0, -5.0), (2.0, -9)]); a.obj(d, w=.36); a.line([(0, -3.6), (0, -9)], .26); a.line([(-9.2, -9.1), (9.2, -9.1)], .42)

@art("shimmer")
def crystals(a):
    def cr(x, h, w, t, c):
        g = poly([(x - w, -6), (x - w, h - 2.2 * w), (x, h), (x + w, h - 2.2 * w), (x + w, -6)]); f = rot(g, t, x * .3, -7); a.obj(f, c, w=.36, gap=.2)
        for p in ([(x - w * .3, -5.6), (x - w * .3, h - 2.6 * w), (x, h)], [(x - w, h - 2.2 * w), (x - w * .3, h - 2.6 * w), (x + w, h - 2.2 * w)]): a.line(list(rot(LineString(p), t, x * .3, -7).coords), .24, c)
    cr(-4.6, 2.2, 1.3, 26, INK); cr(4.8, 1.4, 1.3, -28, INK); cr(-2.4, 5.0, 1.5, 12, COL); cr(2.8, 4.2, 1.5, -13, COL); cr(0, 8.6, 2.1, 0, INK)
    a.cut(rect(-9, -9, 9, -5.4)); a.solid(blob([(-8.2, -6.0), (-5, -5.0), (0, -4.6), (5, -5.0), (8.2, -6.0), (6, -8.2), (-6, -8.2)])); a.light(.5, .8, 1.15)
    for x, y, r in ((-6.6, 6.4, 1.3), (6.8, 6.8, 1.0), (8.6, 2.2, .8), (-8.8, 1.8, .8)): a.spark(x, y, r, .22, COL)

@art("freeze")
def snowflake(a):
    for k in range(6):
        t = 90 + 60 * k; a.line([at(0, 0, 1.4, t), at(0, 0, 9.4, t)], .42)
        for r, l in ((3.6, 1.9), (5.6, 2.3), (7.4, 1.5)):
            for s in (1, -1): x, y = at(0, 0, r, t); a.line([(x, y), at(x, y, l, t + s * 52)], .36, COL if r == 5.6 else INK)
        a.dot(*at(0, 0, 9.4, t), .42, COL)
        a.fill(ngon(*at(0, 0, 4.4, t + 30), .55, 4, t + 30), COL)
    a.obj(ngon(0, 0, 2.2, 6), w=.36, gap=0); a.light(0, 0, 1.2)

@art("bloomreverb")
def lotus(a):
    for x, y, w in ((9.4, 1.2, 3.4), (7.6, 4.6, 3.6), (4.6, 7.0, 3.6)):
        for s in (1, -1): a.obj(leaf(0, -4.4, s * x, y, w, .6), w=.38)
    a.obj(leaf(0, -4.4, 0, 8.6, 4.4, .6), COL, w=.42)
    for s in (1, -1): a.obj(leaf(0, -4.6, s * 5.8, .6, 3.2, .6), COL, w=.4)
    a.obj(leaf(0, -4.8, 0, 3.6, 3.6, .55), COL, w=.4); a.light(0, -1.0, 1.15)
    for i, L in enumerate((8.4, 6.0, 3.4)): y = -6.0 - i * 1.2; a.line([(-L, y), (L, y)], .32)
    a.dots([(0, 9.9), (-2.4, 9.2), (2.4, 9.2)], .22)

@art("gatedreverb")
def torii(a):
    a.fill(circ(0, 1.6, 4.4), COL); a.light(0, 1.6, 1.4); a.ring(0, 1.6, 5.4, .28, COL)
    a.solid(poly(smooth([(-9.6, 8.4), (-5, 7.3), (0, 7.0), (5, 7.3), (9.6, 8.4)]) + smooth([(8.8, 6.2), (5, 5.5), (0, 5.3), (-5, 5.5), (-8.8, 6.2)])), gap=.3); a.solid(rect(-7.6, 3.4, 7.6, 4.5, .1), gap=.3); a.solid(rect(-.6, 4.4, .6, 5.6), gap=0)
    for s in (1, -1): a.solid(poly([(s * 4.6, 5.4), (s * 6.0, 5.4), (s * 6.7, -8), (s * 5.1, -8)]), gap=.3)
    for i, (y, L) in enumerate(((-5.0, 3.6), (-6.4, 4.0), (-7.8, 4.4))): a.line([(-L, y), (L, y)], .32, COL if i == 0 else INK)
    a.line([(-9.2, -9.0), (9.2, -9.0)], .4)

@art("sympathetic")
def harp(a):
    B = [(-5.6, 6.8), (-2.0, 8.4), (2.0, 6.0), (6.2, 8.2)]; c = smooth(B)
    for i, t in enumerate(np.linspace(.10, .93, 9)):
        x, y = c[int(t * (len(c) - 1))]; f = (x + 5.6) / 11.8; yb = -8.0 + f * 12.0; a.line([(x, y), (x, yb + .5)], .2, COL if i % 2 == 0 else INK)
    a.line([(-5.6, 7.6), (-5.6, -8.4)], .8); a.line(B, .85, INK, True); a.line([(-5.6, -8.2), (6.6, 7.4)], 1.2); a.cut(ln([(-4.9, -6.8), (6.0, 6.9)], .35)); a.solid(rect(-7.4, -9.4, -2.6, -8.2, .5))
    a.dot(-5.6, 8.3, .95); a.light(6.9, 8.4, 1.0)
    for r in (2.0, 3.2): a.line(arc(1.2, -5.8, r, -55, 35, 14), .3, COL)

# ---- delay and time

@art("delay")
def pocketwatch(a):
    a.ring(0, 8.6, 1.25, .42); a.solid(rect(-.8, 6.2, .8, 7.5, .2)); a.obj(circ(0, -1.4, 7.6), w=.5, gap=.2); a.ring(0, -1.4, 6.3, .24)
    for k in range(12): a.line([at(0, -1.4, 5.7, 30 * k), at(0, -1.4, 4.5 if k % 3 == 0 else 5.0, 30 * k)], .4 if k % 3 == 0 else .28, COL if k % 3 == 0 else INK)
    a.solid(poly([at(0, -1.4, .7, 215), at(0, -1.4, 4.4, 125), at(0, -1.4, .7, 35)]), gap=0); a.solid(poly([at(0, -1.4, .7, 300), at(0, -1.4, 4.9, 30), at(0, -1.4, .7, 120)]), COL, gap=0); a.light(0, -1.4, 1.2)
    for s in (1, -1): a.lines(arc(0, -1.4, 9.0, 90 - s * 90 - 22, 90 - s * 90 + 22, 16), arc(0, -1.4, 10.1, 90 - s * 90 - 14, 90 - s * 90 + 14, 16), c=COL)

@art("doppelganger")
def faces(a):
    f = [(9.4, 8.8), (5.6, 9.4), (2.9, 7.4), (2.6, 4.6), (2.9, 3.6), (1.3, .9), (2.3, .2), (1.8, -1.2), (2.4, -1.8), (1.9, -3.2), (2.6, -4.8), (4.8, -5.2), (5.4, -9.2), (9.4, -9.2)]
    pts = [(9.4, 8.8), (5.6, 9.2)] + smooth(f[2:12]) + [(5.4, -9.2), (9.4, -9.2)]
    for s, c in ((1, INK), (-1, COL)):
        a.line([(s * x, y) for x, y in pts[:-1]], .46, c); a.curve([(s * 3.9, 3.4), (s * 4.9, 3.9), (s * 6.2, 3.2)], .3, c); a.solid(leaf(s * 3.9, 2.0, s * 6.0, 2.0, 1.1), c, gap=0)
        for k in range(3): a.line(arc(s * 9.6, 2.4, 1.6 + k * 1.3, 90 if s > 0 else -90, 270 if s > 0 else 90, 20), .28, c)
    a.light(0, 3.8, 1.2); a.rays(0, 3.8, 1.5, 2.1, 8, w=.24, c=COL, a0=22.5, skip=(1, 2, 5, 6)); a.lines([(0, 7), (0, 9.2)], [(0, -4.4), (0, -9)], w=.26)

@art("duckdelay")
def duck(a):
    b = blob([(-7.0, 2.0), (-4.2, .4), (.2, .6), (1.8, 2.6), (1.2, 4.8), (2.0, 7.0), (4.4, 7.6), (6.2, 6.0), (6.0, 3.6), (5.4, 1.4), (5.6, -1.8), (3.0, -4.0), (-3.6, -4.0), (-6.4, -1.8)]); a.obj(b, w=.46)
    a.solid(blob([(5.9, 5.4), (8.8, 5.2), (9.2, 4.4), (8.0, 3.9), (5.9, 4.0)]), COL); a.dot(4.4, 5.8, .4); a.obj(blob([(-4.2, -.6), (-.6, .2), (2.4, -.6), (1.0, -2.6), (-2.4, -2.8)]), COL, w=.36); a.line([(-2.6, -1.4), (.6, -1.2)], .24, COL)
    a.cut(rect(-9, -9, 9, -3.4))
    for i, (L, c) in enumerate(((8.6, INK), (7.0, COL), (5.2, INK), (3.2, COL))): a.curve([(x, -3.6 - i * 1.35 + .24 * math.sin(x * 1.5 + i)) for x in np.linspace(-L, L, 30)], .34, c)
    a.light(-5.8, 6.4, 1.15); a.ring(-5.8, 6.4, 1.7, .28, COL)

@art("reversedelay")
def crab(a):
    for s in (1, -1):
        for i, (y, q) in enumerate(((-1.8, -3.4), (-3.0, -5.6), (-4.0, -7.8))): a.line([(s * 4.6, y), (s * (8.2 - i * .7), y + .8), (s * (9.2 - i * 1.3), q)], .46)
        a.line([(s * 4.8, .8), (s * 7.4, 2.4), (s * 7.0, 4.4)], .7); cl = blob([(s * 6.2, 4.2), (s * 4.4, 6.6), (s * 5.0, 9.4), (s * 7.0, 7.4), (s * 6.8, 9.8), (s * 9.4, 7.6), (s * 8.6, 4.6)]); a.obj(cl, COL, w=.42, gap=.1)
        a.line([(s * 1.6, 2.6), (s * 1.8, 4.6)], .36); a.dot(s * 1.8, 5.0, .62)
    a.obj(blob([(-6.2, .4), (-4, 2.8), (0, 3.4), (4, 2.8), (6.2, .4), (4.4, -3.8), (0, -5.0), (-4.4, -3.8)]), w=.46, gap=.15); a.light(0, 0, 1.2); a.line(arc(0, .4, 3.6, 200, 340, 24), .3); a.dots([(-3.6, 1.2), (3.6, 1.2), (-2.4, 2.0), (2.4, 2.0)], .26, COL)

@art("pitchdelay")
def ladder(a):
    m = crescent(3.4, 5.6, 3.7, 1.9, .82, 40); a.obj(m, COL, w=.4); a.light(4.6, 6.6, 1.1)
    p0, p1 = (-6.4, -9.4), (.4, 3.4); q0, q1 = (-3.4, -9.4), (2.2, 2.6); a.lines([p0, p1], [q0, q1], w=.46)
    for t in np.linspace(.08, .92, 9): a.line([(p0[0] + (p1[0] - p0[0]) * t, p0[1] + (p1[1] - p0[1]) * t), (q0[0] + (q1[0] - q0[0]) * t, q0[1] + (q1[1] - q0[1]) * t)], .34, COL if t > .6 else INK)
    for x, y, k in ((5.4, -5.4, 1), (-6.2, 3.4, .8)): c = unary_union([circ(x - 2.0 * k, y, 1.2 * k), circ(x, y + .7 * k, 1.8 * k), circ(x + 2.1 * k, y, 1.2 * k), rect(x - 2.0 * k, y - 1.2 * k, x + 2.1 * k, y)]); a.obj(c, w=.36)
    a.sky((-3.0, 8.4), (8.6, 1.0), (6.0, -1.0), (-8.2, 7.4), (8.8, 9.0), (-8.6, -2.0))

@art("beatrepeat")
def heart(a):
    H = lambda k, y=0: poly([(k * 16 * math.sin(t) ** 3, y + k * (13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t))) for t in np.linspace(0, 2 * pi, 120)])
    for k, w, c in ((.58, .26, INK), (.485, .32, INK), (.39, .4, INK)): g = H(k); a.obj(g, c, w=w)
    a.fill(H(.285), COL); a.light(0, .8, 1.35); a.cut(ln([(-10, -1.9), (10, -1.9)], .01))
    p = [(-10, -3.0), (-3.4, -3.0), (-2.4, -1.2), (-1.2, -5.4), (.4, -.6 - .3), (1.4, -4.2), (2.2, -3.0), (10, -3.0)]; a.cut(ln(p, .95)); a.line(p, .42)

@art("graincloud")
def grain(a):
    c = unary_union([circ(-4.4, 4.4, 2.5), circ(-.8, 6.0, 3.3), circ(3.4, 5.2, 2.7), circ(5.8, 3.8, 1.9), rect(-4.4, 1.9, 5.8, 4)]); a.obj(c, w=.44); a.light(-.4, 5.0, 1.2)
    for x, y in ((-5.4, .2), (-3.0, -.8), (-.8, .4), (1.6, -.8), (4.0, .2), (6.0, -.8), (-4.2, -2.4), (.4, -2.2), (3.0, -2.6)): a.fill(rot(ell(x, y, .28, .6), -14, x, y), COL)
    for x, t in ((-5.4, 8), (0, 0), (5.4, -8)):
        T = lambda g: rot(g, t, x, -9.4); a.fill(T(ln([(x, -9.6), (x, -4.4)], .3)))
        for k in range(3):
            for s in (1, -1): a.solid(T(leaf(x + s * .15, -7.0 + k * 1.1, x + s * 1.3, -5.6 + k * 1.1, .85)), gap=.06)
        a.solid(T(leaf(x, -3.9, x, -2.2, .85)), gap=.06)

@art("tapestop")
def cassette(a):
    a.obj(rect(-9, -5.8, 9, 5.8, .9), w=.46); a.obj(rect(-7.6, -2.6, 7.6, 4.6, .5), w=.3); a.fill(rect(-7.6, 3.0, 7.6, 3.7), COL); a.fill(rect(-7.6, 1.7, 7.6, 2.2), COL)
    a.obj(rect(-5.6, -2.0, 5.6, 1.2, 1.5), w=.36, gap=.25)
    for s in (1, -1):
        a.ring(s * 3.8, -.4, 1.05, .36); a.rays(s * 3.8, -.4, .45, .85, 6, w=.26)
    a.light(0, -.4, 1.15); a.obj(poly([(-5.2, -5.8), (-4.4, -3.4), (4.4, -3.4), (5.2, -5.8)]), w=.32); a.dots([(-2.9, -4.7), (2.9, -4.7)], .36); a.dots([(-8.1, 4.9), (8.1, 4.9), (-8.1, -4.9), (8.1, -4.9)], .24)
    for s in (1, -1): a.lines([(s * 1.4, 7.4), (s * 1.4, 9.4)], [(s * 3.6, 7.4), (s * 3.6, 8.7)], [(s * 1.4, -7.4), (s * 1.4, -9.4)], [(s * 3.6, -7.4), (s * 3.6, -8.7)], w=.34, c=COL)
    a.fill(rect(-.0, 7.4, .0, 7.4))

@art("bouncedelay")
def ball(a):
    y0 = -7.0; x = -9.0
    for h, w in ((11.5, 6.6), (6.6, 4.8), (3.4, 3.4), (1.4, 2.2)): a.line([(x + w * t, y0 + h * 4 * t * (1 - t)) for t in np.linspace(.03, .97, 30)], .34, COL); x += w
    a.line([(-9.6, y0 - .9), (9.6, y0 - .9)], .46); a.lines(*[[(q, y0 - 1.5), (q - .9, y0 - 2.6)] for q in np.linspace(-8.4, 9.2, 9)], w=.26)
    a.obj(circ(-5.7, 6.2, 3.4), w=.46, gap=.35); a.light(-5.7, 6.2, 1.1)
    for an in (0, 90, 180, 270): a.line([at(-5.7, 6.2, 1.3, an + 20), at(-5.7, 6.2, 3.2, an + 20)], .28)
    for s in (1, -1): cx, cy = at(-5.7, 6.2, 4.4, 20 + 45 + (0 if s > 0 else 180)); a.inside(circ(-5.7, 6.2, 3.2), circ(cx, cy, 2.6).difference(circ(cx, cy, 2.32)))
    a.ring(.0, y0 + 6.8, .9, .3); a.ring(4.1, y0 + 3.6, .7, .28)

@art("patterndelay")
def web(a):
    n = 8; R = 9.4
    for k in range(n): a.line([at(0, 1, 1.4, 45 * k + 22.5), at(0, 1, R, 45 * k + 22.5)], .28)
    for r in (2.8, 4.6, 6.4, 8.2):
        for k in range(n): A, B = at(0, 1, r, 45 * k + 22.5), at(0, 1, r, 45 * k + 67.5); m = at(0, 1, r * .82, 45 * k + 45); a.curve([A, m, B], .28, COL if r in (2.8, 6.4) else INK)
    a.light(0, 1, 1.15); x, y = 4.6, -5.6
    a.cut(ell(x, y, 2.9, 3.2)); 
    for s in (1, -1):
        for y0, dy in ((.7, 2.0), (.35, .8), (-.1, -.6), (-.5, -1.9)): a.line([(x + s * .6, y + y0), (x + s * 1.9, y + y0 + dy * .75 + .3), (x + s * 2.6, y + y0 + dy)], .28)
    a.solid(ell(x, y - .7, 1.15, 1.5), COL, gap=.1); a.solid(circ(x, y + .95, .75), gap=.08)

@art("looper")
def ouroboros(a):
    c = [at(0, 0, 6.6, t) for t in np.linspace(70, -262, 120)]; w = np.interp(np.linspace(0, 1, 120), [0, .08, .16, .7, 1], [1.15, 1.45, 1.35, 1.15, .12]); g = unary_union([LineString(c[i:i + 2]).buffer(w[i]) for i in range(119)]); a.obj(g, w=.42)
    for i in range(16, 104, 6): t = np.linspace(70, -262, 120)[i]; k = w[i]; a.fill(poly([at(0, 0, 6.6 + k * .55, t), at(0, 0, 6.6, t + 4.4), at(0, 0, 6.6 - k * .55, t), at(0, 0, 6.6, t - 4.4)]), COL)
    h = rot(blob([(-1.7, 0), (-1.5, 1.7), (.2, 2.0), (2.4, 1.0), (2.9, 0), (2.4, -1.0), (.2, -2.0), (-1.5, -1.7)]), 170, 0, 0); x, y = at(0, 0, 6.6, 77); a.obj(mv(rot(h, 0), x + .4, y), w=.42, gap=.2)
    for s in (1, -1): a.dot(x + .1, y + s * .8, .34, COL)
    a.light(0, 0, 1.3); a.rays(0, 0, 1.9, 3.4, 12, c=COL, r2=2.7)

# ---- pitch

@art("octave")
def octopus(a):
    for i, (p, c) in enumerate((([(2.6, -.6), (6.2, -.4), (8.6, 2.4), (7.4, 5.0), (5.9, 3.8)], INK), ([(2.4, -1.4), (6.4, -2.6), (9.2, -1.2), (9.6, -3.6)], COL), ([(1.8, -2.0), (4.6, -5.0), (7.8, -5.0), (8.6, -7.4), (6.8, -8.2)], INK), ([(.7, -2.2), (1.8, -6.0), (4.4, -8.0), (3.2, -9.6), (1.8, -8.6)], COL))):
        for f in (lambda q: q, mir):
            q = smooth(f(p)); w = np.linspace(1.0, .28, len(q)); g = unary_union([LineString(q[k:k + 2]).buffer(w[k]) for k in range(len(q) - 1)]); a.obj(g, c, w=.3, gap=.12)
    b = blob([(0, 8.8), (4.0, 7.2), (4.8, 3.4), (3.0, .4), (3.2, -2.0), (0, -2.8), (-3.2, -2.0), (-3.0, .4), (-4.8, 3.4), (-4.0, 7.2)]); a.obj(b, w=.46, gap=.15)
    for s in (1, -1): a.solid(ell(s * 1.7, .6, .8, 1.0), COL, gap=0); a.cut(circ(s * 1.7, .6, .3))
    a.light(0, 4.8, 1.2); a.dots([(2.6, 6.0), (-2.6, 6.0), (3.2, 4.2), (-3.2, 4.2)], .26)

@art("polyoctave")
def dolls(a):
    """Nesting dolls: one shape in three sizes, an octave apart"""
    def doll(x, y, k, c, w):   # x its middle, y its foot
        P = lambda u, v: (x + u * k, y + v * k)
        body = blob([P(*q) for q in ((0, 0), (2.7, .15), (3.5, 2.8), (3.0, 5.4), (2.05, 7.2), (2.2, 9.0), (1.4, 10.9), (0, 11.5), (-1.4, 10.9), (-2.2, 9.0), (-2.05, 7.2), (-3.0, 5.4), (-3.5, 2.8), (-2.7, .15))])
        a.obj(body, w=w, gap=.35)
        a.obj(circ(*P(0, 9.0), 1.45 * k), c, w=w * .8)
        for u in (-.5, .5): a.dot(*P(u, 9.1), .16 + .05 * k)
        a.inside(body, ln([P(-1.9, 6.6), P(0, 6.0), P(1.9, 6.6)], w * .8, True), INK)
        for t in range(6): a.fill(circ(*at(*P(0, 3.1), 1.15 * k, 60 * t + 30), .62 * k), c)
        a.cut(circ(*P(0, 3.1), .62 * k))
        return P(0, 3.1)
    doll(3.9, -9.4, .92, COL, .42); doll(-4.0, -9.4, 1.55, COL, .46); doll(8.2, -9.4, .54, COL, .36)
    a.light(-4.0, -9.4 + 3.1 * 1.55, 1.1); a.line([(-10.0, -9.6), (10.6, -9.6)], .42)

@art("pitch")
def balloon(a):
    b = blob([(0, 9.6), (4.8, 7.8), (6.0, 3.6), (3.6, -.8), (1.7, -3.0), (-1.7, -3.0), (-3.6, -.8), (-6.0, 3.6), (-4.8, 7.8)]); a.obj(b, w=.46)
    m = blob([(0, 9.4), (2.0, 7.4), (2.3, 3.4), (.8, -3.0), (-.8, -3.0), (-2.3, 3.4), (-2.0, 7.4)]).intersection(b.buffer(-.35)); a.obj(m, COL, w=.36); a.light(0, 4.4, 1.2)
    for s in (1, -1): a.line([(s * 1.5, -3.2), (s * 1.3, -6.2)], .26)
    a.obj(rect(-1.8, -9.0, 1.8, -6.2, .4), w=.38); a.lines([(-1.6, -7.2), (1.6, -7.2)], [(-1.6, -8.1), (1.6, -8.1)], w=.22)
    for x, y in ((-7.4, -4.4), (6.8, -6.6)): a.line(arc(x - .9, y, .9, 0, 180, 12) + arc(x + .9, y, .9, 180, 0, 12), .3)
    a.lines([(7.9, 3), (7.9, 6)], [(-7.9, 3), (-7.9, 6)], c=COL); a.lines([(7.1, 5.2), (7.9, 6), (8.7, 5.2)], [(-7.1, 5.2), (-7.9, 6), (-8.7, 5.2)], c=COL)

@art("whammy")
def phoenix(a):
    for s in (1, -1):
        for i, (x, y, w) in enumerate(((3.6, 9.6, 1.7), (5.8, 8.6, 1.9), (7.6, 6.6, 2.0), (8.6, 4.0, 2.0), (8.4, 1.2, 1.9))): a.obj(leaf(s * .8, 1.0 - i * .35, s * x, y, w, .6), COL if i % 2 else INK, w=.34)
    for x, y, c in ((-3.8, -8.4, COL), (3.8, -8.4, COL), (-1.9, -9.8, INK), (1.9, -9.8, INK), (0, -10.2, COL)): a.obj(leaf(0, -2.4, x, y, 1.6, .7), c, w=.34)
    a.obj(blob([(0, 4.6), (1.5, 2.6), (1.9, 0), (0, -3.6), (-1.9, 0), (-1.5, 2.6)]), w=.42, gap=.15); a.solid(blob([(-.8, 4.0), (-.7, 5.8), (.5, 6.4), (1.2, 5.6), (2.6, 5.0), (1.0, 4.6), (.8, 3.8)]), gap=.1)
    a.lines([(-.4, 6.4), (-1.6, 8.2)], [(0, 6.5), (-.4, 8.5)], w=.24, c=COL); a.obj(drop(0, -.4, .8, 2.0), COL, w=.3)

@art("laserwhammy")
def ufo(a):
    b = poly([(-2.6, 1.2), (2.6, 1.2), (6.4, -9.6), (-6.4, -9.6)]); a.fill(b.difference(b.buffer(-.34)), COL)
    for y in (-1.4, -3.6, -5.8, -8.0): a.inside(b, rect(-9, y - .2, 9, y + .2), COL)
    a.cut(ell(0, -4.4, 2.0, 1.3)); a.solid(ell(0, -4.8, 1.8, .85), gap=.1); a.solid(ell(1.9, -4.2, .7, .55), gap=.05)
    for x in (-1.1, -.4, .6, 1.2): a.line([(x, -5.2), (x + .1, -6.6)], .26)
    d = poly(arc(0, 3.6, 3.4, 0, 180, 30, 4.2)); a.obj(d, w=.4); a.curve([(-1.9, 4.6), (-1.2, 6.2), (0, 6.7)], .28, COL)
    a.obj(ell(0, 2.8, 8.6, 2.3), w=.46, gap=.1); a.dots([(-5.6, 2.8), (-2.8, 2.2), (0, 2.0), (2.8, 2.2), (5.6, 2.8)], .5, COL); a.sky((-7.4, 8.0), (-5.2, 6.6), (7.0, 8.6), (5.2, 6.4))

@art("harmonizer")
def angel(a):
    for s in (1, -1):
        for i, (x, y) in enumerate(((8.8, 7.4), (9.0, 4.4), (8.2, 1.6), (6.6, -.8))): a.obj(leaf(s * 1.0, 1.6 - i * .5, s * x, y, 2.3, .62), COL if i % 2 == 0 else INK, w=.34)
    r = blob([(0, 3.4), (1.8, 2.2), (2.2, -1.0), (4.4, -8.8), (0, -9.6), (-4.4, -8.8), (-2.2, -1.0), (-1.8, 2.2)]); a.obj(r, w=.44, gap=.15); a.lines([(-1.0, -3), (-1.8, -8.4)], [(1.0, -3), (1.8, -8.4)], [(0, -4), (0, -8.8)], w=.26)
    a.obj(circ(0, 5.2, 1.9), w=.42, gap=.1); a.obj(ell(0, 8.6, 2.6, .85), COL, w=.36, gap=.1); a.light(0, .6, 1.15)
    for s in (1, -1): a.line([(s * 1.8, 1.0), (s * 1.2, -1.2), (0, -1.6)], .32)

@art("strum")
def pick(a):
    p = blob([(0, 8.4), (5.2, 7.6), (7.4, 5.0), (6.0, .6), (2.4, -5.8), (0, -8.6), (-2.4, -5.8), (-6.0, .6), (-7.4, 5.0), (-5.2, 7.6)]); a.obj(p, w=.5)
    for i, y in enumerate((-9 + 1.0, 5.6, 3.6, 1.6)): pass
    q = p.buffer(-1.0); a.fill(q.difference(q.buffer(-.28)), COL); a.light(0, 3.2, 1.2)
    a.rays(0, 3.2, 1.9, 3.4, 10, c=INK); a.fill(poly([(-1.5, -1.2), (1.5, -1.2), (0, -5.4)]), COL)
    for i, x in enumerate((-8.8, -6.6, 6.6, 8.8)): a.curve([(x + .3 * math.sin(t * 2.2), -1.6 - t) for t in np.linspace(0, 7, 16)], .28)

@art("hardtune")
def robotbird(a):
    a.line([(0, 6.4), (0, 8.2)], .36); a.light(0, 8.9, 1.05)
    a.obj(rect(-5.6, -1.8, 5.6, 6.4, 1.3), w=.46); a.solid(rect(-4.2, 2.0, 4.2, 4.6, .9), COL, gap=0); a.cut(circ(-2.2, 3.3, .75)); a.cut(circ(2.2, 3.3, .75)); a.dots([(-2.2, 3.3), (2.2, 3.3)], .36)
    for i, x in enumerate((-3.0, -1.8, -.6, .6, 1.8, 3.0)): h = (.4, .9, 1.4, .8, 1.2, .5)[i]; a.line([(x, .1 - h / 2), (x, .1 + h / 2)], .36)
    for s in (1, -1): a.solid(rect(min(s * 5.8, s * 7), 1.2, max(s * 5.8, s * 7), 4.0, .4)); a.lines([(s * 8.0, 2.6), (s * 9.6, 2.6)], [(s * 7.9, 4.2), (s * 9.2, 5.0)], [(s * 7.9, 1.0), (s * 9.2, .2)], c=COL)
    a.solid(rect(-1.5, -3.2, 1.5, -2.0)); a.obj(poly([(-6.6, -8.8), (-5.6, -3.4), (5.6, -3.4), (6.6, -8.8)]), w=.44, gap=.1)
    a.curve([(-4.4, -6.2), (-3, -4.9), (-1.5, -6.2), (0, -7.4), (1.5, -6.2), (3, -4.9), (4.4, -6.2)], .36, COL)

@art("detune")
def tuningfork(a):
    f = ln([(-2.4, 9.4), (-2.4, 1.6)], 1.3).union(ln([(2.4, 9.4), (2.4, 1.6)], 1.3)).union(ln(arc(0, 1.6, 2.4, 180, 360, 30), 1.3)).union(ln([(0, -.8), (0, -7.4)], 1.2)); a.obj(f, w=.38); a.solid(circ(0, -8.4, 1.1), COL)
    a.light(0, 3.6, 1.15)
    for s in (1, -1):
        for i, r in enumerate((4.4, 5.9, 7.4)): a.curve([(s * (r + .35 * math.sin(t * 1.6 + i)), 5.6 + t * (1 - .13 * i)) for t in np.linspace(-4.2, 4.2, 16)], .32, COL if i != 1 else INK)

@art("retune")
def anchor(a):
    a.ring(0, 7.8, 1.6, .5, COL); a.light(0, 7.8, 1.1)
    f = ln(arc(0, -.6, 7.2, 198, 342, 40), 1.5).union(rect(-.75, -8.0, .75, 5.6))
    for s in (1, -1): f = f.union(poly([(s * 8.9, .8), (s * 4.7, -1.6), (s * 8.4, -4.2)]))
    f = f.union(poly([(-1.4, -7.4), (1.4, -7.4), (0, -9.6)])); a.obj(f.buffer(-.1).buffer(.1), w=.46); a.obj(rect(-4.4, 3.4, 4.4, 4.9, .7), w=.42, gap=.12)
    r = [(-6.8, 6.8), (-2.6, 1.6), (2.8, .8), (.6, -2.4), (-3.0, -3.6), (-.6, -5.4), (3.4, -4.4)]; a.cut(ln(r, 1.05, True)); a.line(r, .6, COL, True)

@art("sustainer")
def infinity(a):
    q = [(8.6 * math.cos(t) / (1 + math.sin(t) ** 2), 9.2 * math.sin(t) * math.cos(t) / (1 + math.sin(t) ** 2)) for t in np.linspace(-pi / 2, 1.5 * pi, 140)]
    for A, B, c in ((0, 72, INK), (68, 140, COL)): g = LineString(q[A:B]).buffer(1.15); a.obj(g, c, w=.44, gap=.2); a.line(q[A + 6:B - 6], .24, c)
    a.light(0, 0, 1.4)
    for s in (1, -1): a.rays(0, s * 6.0, .5, 1.7, 8, w=.26, c=COL if s > 0 else INK)
    a.lines([(-2.6, 6.0), (-4.2, 6.0)], [(2.6, 6.0), (4.2, 6.0)], [(-2.6, -6.0), (-4.2, -6.0)], [(2.6, -6.0), (4.2, -6.0)])

# ---- synths

@art("arpeggiator")
def cascade(a):
    for i in range(6):
        x, y = -7.6 + i * 3.0, -7.4 + (i if i < 4 else 6.4 - i + .6 * (i - 3)) * 3.0; w = 1.25
        a.obj(rect(x - w, -9, x + w, y + .6), COL if i == 3 else INK, w=.38)
        for t in np.arange(-8, y - .4, 1.1): a.line([(x - .6, t), (x + .6, t)], .2, COL if i == 3 else INK)
    a.light(1.4, 4.9, 1.1); a.rays(1.4, 4.9, 1.6, 3.0, 9, c=COL, a0=90, r2=2.4, skip=(4, 5)); a.sky((-6.6, 4.4), (-4.8, 7.2), (7.8, 6.8), (-8.4, 8.4))

@art("organ")
def pipes(a):
    for i, x in enumerate(np.linspace(-7.8, 7.8, 9)):
        h = 9.0 - abs(i - 4) * 1.5; c = COL if i % 2 == 0 else INK; g = poly([(x - .75, h), (x + .75, h), (x + .75, -2.4), (x, -4.6), (x - .75, -2.4)]); a.obj(g, c, w=.34); a.fill(poly([(x - .5, -1.6), (x + .5, -1.6), (x, -.6)]), c)
    a.cut(circ(0, 3.0, 1.5)); a.light(0, 3.0, 1.2); a.solid(rect(-9.6, -5.8, 9.6, -4.7, .3), gap=.1); a.obj(rect(-7.6, -9.4, 7.6, -5.8, .3), w=.4)
    for x in np.linspace(-5.8, 5.8, 9): a.line([(x, -6.2), (x, -9.2)], .2)
    for i, x in enumerate(np.linspace(-5.8, 5.8, 9)):
        if i % 7 not in (2, 6): a.fill(rect(x - .32, -7.9, x + .32, -6.2))

@art("synth")
def medusa(a):
    for an, L in ((90, 9.2), (62, 9.4), (118, 9.4), (34, 9.4), (146, 9.4), (8, 9.0), (172, 9.0), (-18, 8.6), (198, 8.6)):
        q = [];
        for t in np.linspace(0, 1, 22): r = 3 + (L - 3) * t; q.append(at(0, .6, r, an + 13 * math.sin(t * 6.0) * (1 if an <= 90 else -1)))
        a.obj(ln(q, 1.05, True), COL if (an // 28) % 2 == 0 else INK, w=.3, gap=.1); x, y = q[-1]; a.solid(circ(x, y, .82), COL if (an // 28) % 2 == 0 else INK, gap=.08)
    f = blob([(0, 5.0), (3.4, 3.8), (4.0, .4), (2.8, -4.2), (0, -7.2), (-2.8, -4.2), (-4.0, .4), (-3.4, 3.8)]); a.obj(f, w=.46, gap=.2)
    for s in (1, -1): a.solid(leaf(s * .7, .1, s * 3.0, .6, 1.1), gap=0); a.curve([(s * .6, 1.2), (s * 1.8, 1.9), (s * 3.1, 1.5)], .26)
    a.lines([(0, .2), (-.6, -2.4), (.4, -2.5)], w=.24); a.solid(leaf(-1.4, -4.2, 1.4, -4.2, .8), COL, gap=0); a.light(0, 3.1, 1.05)

@art("supersaw")
def sawblade(a):
    n = 14; p = []
    for i in range(n): p += [at(0, 0, 6.6, 360 * i / n), at(0, 0, 9.2, 360 * i / n + 4), at(0, 0, 7.0, 360 * i / n + 14)]
    g = poly(p); a.obj(g, w=.46); a.ring(0, 0, 5.2, .28)
    for k in range(7): a.fill(rot(poly([(-.8, 2.6), (.6, 2.6), (1.4, 4.3), (-.2, 4.3)]), 360 * k / 7), COL)
    a.ring(0, 0, 1.75, .36); a.light(0, 0, 1.25)

@art("fmsynth")
def atom(a):
    for t, c in ((90, INK), (30, COL), (150, INK)): r = rot(ell(0, 0, 9.4, 3.3).difference(ell(0, 0, 9.0, 2.9)), t); a.cut(r, .16); a.fill(r, c)
    for t, an, c in ((90, 40, COL), (30, 200, INK), (150, 320, COL)): x, y = 9.2 * math.cos(math.radians(an)), 3.1 * math.sin(math.radians(an)); q = rot(Point(x, y), t); a.solid(circ(q.x, q.y, .85), c, gap=.2)
    a.ring(0, 0, 1.85, .4, COL); a.light(0, 0, 1.35)

@art("foldsynth")
def crane(a):
    a.obj(poly([(0, .6), (-6.8, 8.6), (-3.2, -1.6)]), w=.4); a.obj(poly([(0, .6), (5.2, 9.2), (2.8, -1.6)]), w=.4)
    a.line([(-3.2, -1.6), (-3.4, 4.6)], .24); a.line([(2.8, -1.6), (3.0, 5.2)], .24)
    a.obj(poly([(-2.4, -1.0), (-9.6, 2.6), (-3.2, -4.4)]), COL, w=.4, gap=.12); a.obj(poly([(2.4, -1.0), (8.0, 5.0), (7.6, 3.0), (3.2, -4.4)]), COL, w=.4, gap=.12); a.solid(poly([(8.0, 5.0), (9.9, 2.4), (7.6, 3.4)]), COL, gap=.05)
    a.obj(poly([(0, 1.8), (3.6, -2.2), (0, -7.6), (-3.6, -2.2)]), w=.44, gap=.15); a.lines([(-3.4, -2.2), (0, -3.6), (3.4, -2.2)], [(0, -3.6), (0, -7.2)], w=.26); a.light(0, -1.2, 1.05)

@art("acidsynth")
def flask(a):
    f = poly([(-1.5, 9.0), (1.5, 9.0), (1.5, 3.6), (6.6, -6.6), (5.4, -8.4), (-5.4, -8.4), (-6.6, -6.6), (-1.5, 3.6)]).buffer(.3); a.obj(f, w=.46); a.solid(rect(-2.4, 8.6, 2.4, 9.7, .4), gap=0)
    i = f.buffer(-.85); a.inside(i, blob([(-9, -1.2), (-3.4, -1.0), (-1, -2.0), (1.6, -1.0), (4, -1.8), (9, -1.2), (9, -12), (-9, -12)]), COL)
    a.cut(circ(0, -5.0, 2.35)); a.ring(0, -5.0, 2.1, .3, COL); a.light(0, -5.0, 1.2)
    for x, y, r in ((-3.2, -3.4, .55), (3.4, -4.0, .65), (-4.0, -6.2, .4), (4.2, -6.6, .4)): a.cut(circ(x, y, r))
    for x, y, r in ((0, 1.2, .6), (.5, 3.4, .42), (-.4, 5.4, .5), (3.6, 7.2, .6), (5.0, 4.6, .42), (-3.8, 5.6, .5)): a.ring(x, y, r, .24, COL)

@art("stringsynth")
def moonbow(a):
    a.obj(crescent(-1.4, .4, 8.6, 4.4, .82, 20), w=.46); x0, y0 = -3.8, 7.6
    tips = [(at(-1.4, .4, 8.1, t)) for t in (62, 74, 87)]
    for i, (x, L) in enumerate(((-.6, 5.4), (1.4, 8.6), (3.4, 3.8), (5.4, 9.6), (7.4, 6.6))): top = 7.4 - .0 * i; a.line([(x, 9.4), (x, 9.4 - L)], .24); (a.solid(star(x, 9.4 - L - 1.0, 1.25, .55), COL, gap=.15) if i != 1 else None)
    a.light(1.4, -.4, 1.15)
    for t in (150, 175, 200, 225): x, y = at(-1.4, .4, 6.6, t); a.dot(x, y, .3, COL)

@art("chipsynth")
def joystick(a):
    a.obj(poly([(-6.8, -3.4), (6.8, -3.4), (8.2, -8.6), (-8.2, -8.6)]).buffer(.3), w=.46); a.solid(rect(-9.2, -9.8, 9.2, -8.7, .3), gap=.1); a.obj(ell(-1.8, -4.4, 2.8, .95), w=.34)
    a.obj(poly([(-2.3, -4.2), (-1.3, -4.2), (-.6, 3.4), (-1.6, 3.4)]), w=.32, gap=.1); a.obj(circ(-1.0, 5.6, 3.1), COL, w=.48, gap=.15); a.light(-1.0, 5.6, 1.2); a.line(arc(-1.0, 5.6, 2.1, 110, 160, 10), .3, COL)
    a.solid(ell(4.0, -5.2, 1.2, .6), COL, gap=0); a.solid(ell(5.0, -7.0, 1.2, .6), gap=0)
    for x, y in ((5.4, 2.6), (6.7, 2.6), (6.7, 3.9), (8.0, 3.9), (-6.6, 1.4), (-7.9, 1.4), (-7.9, 2.7), (6.7, .2), (-6.0, 7.4)): a.fill(rect(x, y, x + 1.1, y + 1.1), COL if x in (6.7, -7.9) else INK)

@art("theremin")
def ghosthand(a):
    for i, r in enumerate((3.0, 4.8, 6.6, 8.4)): a.line(arc(5.6, 3.6, r, 118, 242, 26), .3, COL if i % 2 == 0 else INK)
    h = unary_union([ln([(-3.8, -1.4), (-1.2 + .3, 2.0)], 1.5), ln([(-4.8, -.4), (-3.0, 3.8)], 1.5), ln([(-6.1, 0), (-5.2, 4.2)], 1.5), ln([(-7.4, -.6), (-7.4, 3.2)], 1.4), ln([(-3.6, -3.4), (-.2, -2.2)], 1.5), blob([(-8.0, -.4), (-3.6, -.6), (-2.9, -3.0), (-4.2, -5.0), (-7.6, -5.0), (-8.4, -2.6)])]); a.obj(h, w=.42, gap=.3)
    a.solid(rot(rect(-8.0, -7.0, -3.9, -5.4, .3), 0), gap=.1); a.line([(5.6, 7.6), (5.6, -5.4)], .5); a.light(5.6, 8.4, 1.05); a.obj(rect(2.0, -9.0, 9.2, -5.4, .5), w=.44, gap=.1); a.dots([(4.0, -7.2), (5.6, -7.2), (7.2, -7.2)], .45, COL)

@art("synclead")
def gears(a):
    def gear(x, y, r, n, o, c, h):
        p = []
        for i in range(n):
            t = 360 * i / n + o; d = 360 / n
            p += [at(x, y, r - .55, t - d * .30), at(x, y, r + .7, t - d * .17), at(x, y, r + .7, t + d * .17), at(x, y, r - .55, t + d * .30)]
        a.obj(poly(p), c, w=.44, gap=.1)
        if h: a.ring(x, y, r * .55, .3, c)
    gear(-2.8, 1.8, 5.2, 14, 0, INK, True); gear(5.0, -4.6, 3.6, 10, 9, COL, False); gear(5.8, 5.6, 2.6, 8, 10, COL, False); a.dot(5.8, 5.6, .8, COL); a.ring(5.0, -4.6, 1.5, .34, COL); a.dot(5.0, -4.6, .5, COL)
    for k in range(5): a.fill(rot(rect(-2.8 - .22, 4.6, -2.8 + .22, 6.2), 72 * k, -2.8, 1.8))
    a.light(-2.8, 1.8, 1.35)

@art("pdsynth")
def prism(a):
    a.obj(poly([(0, 7.0), (6.6, -5.2), (-6.6, -5.2)]), w=.52); a.line([(-10, -1.6), (-3.2, .8)], .4)
    for i, (y, c) in enumerate(((2.4, INK), (.9, COL), (-.6, COL), (-2.1, COL), (-3.6, INK))): a.fill(poly([(2.7 + i * .42, 1.4 - i * .72), (10, y + .42), (10, y - .42), (2.9 + i * .42, .9 - i * .72)]), c)
    a.fill(poly([(-2.6, .9), (2.4, 1.2), (3.6, -1.6)]).intersection(rect(-9, -9, 9, 9)).difference(poly([(-1.6, .75), (2.2, .95), (3.0, -.9)])), INK); a.light(0, .3, 1.15); a.sky((-6.4, 5.8), (-4.0, 8.6), (6.8, 7.4), (-7.6, -7.6), (5.2, -8.2))

@art("wavetable")
def surfer(a):
    b = rot(leaf(0, -9.6, 0, 9.6, 5.4, .55), -28); a.obj(b, w=.48); a.line(list(rot(LineString([(0, -8.8), (0, 9.0)]), -28).coords), .24)
    for i, y in enumerate((5.4, 4.1, -5.2)): a.inside(b.buffer(-.8), rot(rect(-4, y, 4, y + .7), -28), COL)
    for k in range(5): a.solid(rot(ell(0, 1.15, .62, 1.0), 72 * k + 10), COL, gap=.12)
    a.light(0, 0, .95)
    for s in (1, -1):
        for i in range(3): y = (5.2 - i * 1.5) * s; x = (4.6 + i * .9) * -s; a.curve([(x - 2.0 + t, y + .35 * math.sin(t * 2.4)) for t in np.linspace(-1.2, 2.6, 14)], .3, COL if i == 1 else INK)

@art("subbass")
def submarine(a):
    a.obj(blob([(-8.4, 0), (-6.6, 2.8), (0, 3.3), (6, 2.8), (8.8, .2), (6, -2.6), (0, -3.2), (-6.6, -2.6)]), w=.5); a.obj(poly([(-2.6, 3.1), (-2.0, 6.0), (1.8, 6.0), (2.4, 3.1)]), w=.42); a.line([(.6, 6), (.6, 8.6), (2.4, 8.6)], .46)
    a.light(4.4, .2, 1.15); a.ring(4.4, .2, 1.4, .3, COL)
    for x in (.8, -2.2, -5.0): a.ring(x, .2, .9, .34, COL); a.dot(x, .2, .3, COL)
    for s in (1, -1): a.solid(leaf(-8.8, 0, -9.6, s * 2.8, 1.0), gap=.05)
    a.solid(poly([(-6.4, 2.9), (-7.8, 4.9), (-4.8, 3.2)]), gap=0)
    for i, y in enumerate((-5.4, -6.8, -8.2)): L = 7.6 - i * 2.2; a.curve([(x, y + .3 * math.sin(x * 1.3 + i)) for x in np.linspace(-L, L, 30)], .32, COL if i == 1 else INK)
    a.dots([(-6.6, 6.6), (-5.6, 8.2), (6.0, 6.2), (7.2, 8.0)], .32)

@art("laser")
def raygun(a):
    a.obj(blob([(-6.8, 2.6), (-3.6, 4.8), (1.2, 4.0), (3.6, 2.4), (1.2, .6), (-3.8, .2)]), w=.46); a.obj(poly([(-4.8, .4), (-1.6, .4), (-3.4, -7.4), (-6.6, -6.8)]).buffer(.2), w=.44, gap=.1); a.line(arc(-.9, -.4, 1.5, 190, 360, 14), .34)
    for y in (-1.8, -3.4, -5.0): a.line([(-4.6 - (-y) * .14, y), (-2.8 - (-y) * .14, y - .3)], .26)
    for x, r in ((3.0, 1.5), (4.2, 1.25), (5.3, 1.0)): a.solid(rect(x - .3, 2.4 - r, x + .3, 2.4 + r, .28), COL, gap=.1)
    a.light(-2.2, 2.6, 1.1); a.solid(poly([(-4.4, 4.7), (-6.4, 7.8), (-1.8, 4.9)]), gap=.05)
    a.line([(6.4, 2.4), (10, 2.4)], .5, COL); a.lines([(6.8, 3.8), (9.2, 5.6)], [(6.8, 1.0), (9.2, -.8)], c=COL); a.sky((2.6, 7.6), (5.4, 8.8), (3.6, -4.0), (6.8, -5.6), (1.6, -7.6))

@art("drone")
def monolith(a):
    a.line(arc(0, 1.2, 7.4, 8, 172, 50), .34, COL); a.line(arc(0, 1.2, 8.9, 18, 162, 50), .28, COL)
    a.fill(rect(-9.6, -6.3, 9.6, -5.9)); 
    for x, w, h, c in ((-6.4, 1.0, 4.6, INK), (6.4, 1.0, 4.2, INK), (-3.5, 1.1, 7.0, INK), (3.5, 1.1, 6.6, INK), (0, 1.5, 10.4, INK)): a.obj(poly([(x - w, -6.2), (x - w * .85, -6.2 + h), (x + w * .85, -5.8 + h), (x + w, -6.2)]), c, w=.42, gap=.15)
    a.light(0, 1.4, 1.0); a.line([(0, -.2), (0, -5.2)], .28, COL)
    for i, y in enumerate((-7.3, -8.5, -9.6)): L = 7.6 - i * 2.2; a.line([(-L, y), (L, y)], .3)

@art("harmonicpainter")
def palette(a):
    p = blob([(-7.8, 1.6), (-4.8, 6.4), (1.0, 7.4), (6.4, 4.8), (7.8, .4), (5.2, -2.0), (2.4, -2.2), (2.2, -5.4), (-1.6, -7.4), (-6.4, -4.4)]); a.obj(p, w=.48); a.cut(circ(-.2, -4.4, 1.3)); a.ring(-.2, -4.4, 1.15, .34)
    for x, y, r, c in ((-5.0, -1.0, 1.1, INK), (-4.6, 2.6, 1.2, COL), (-1.6, 5.0, 1.15, INK), (5.2, 1.6, 1.15, COL)): a.fill(circ(x, y, r), c)
    a.light(2.2, 4.6, 1.15); T = lambda g: rot(g, -40, 4.6, -5.0)
    a.obj(T(rect(4.2, -10.4, 5.0, .4, .3)), w=.28, gap=.3); a.solid(T(rect(3.9, .5, 5.3, 1.9)), gap=.12); a.solid(T(leaf(4.6, 2.0, 4.6, 5.0, 1.7, .35)), COL, gap=.12)

# ---- instruments

@art("trumpet")
def trumpet(a):
    T = lambda g: rot(g, 20); L = lambda p, w=.5, c=INK: a.fill(T(ln(p, w)), c)
    loop = rect(-4.4, -3.6, 3.8, 1.4, 2.2); a.fill(T(loop.difference(loop.buffer(-.55))))
    L([(-8.8, 1.1), (4.0, 1.1)], .6); a.solid(T(poly([(-9.9, 2.1), (-8.8, 1.5), (-8.8, .7), (-9.9, .1)])), gap=0)
    a.obj(T(poly(smooth([(3.0, 1.45), (5.4, 1.9), (7.4, 3.2), (8.8, 5.6)]) + smooth([(8.8, -3.4), (7.4, -1.0), (5.4, .3), (3.0, .75)]))), w=.48, gap=.1)
    for x in (-2.3, -.3, 1.7): a.obj(T(rect(x - .7, -4.6, x + .7, 2.6, .3)), COL, w=.38, gap=.14); L([(x, 2.6), (x, 4.0)], .3, COL); a.fill(T(rect(x - .7, 3.9, x + .7, 4.5, .25)), COL)
    a.light(-6.4, 5.2, 1.1); a.rays(-6.4, 5.2, 1.7, 2.8, 8, c=COL); a.sky((4.4, -5.6), (7.4, -3.0), (-7.2, -6.0))

@art("violin")
def violin(a):
    b = blob([(0, 3.4), (2.6, 2.8), (3.2, 1.0), (2.0, -1.0), (2.0, -2.6), (3.8, -4.4), (3.6, -7.6), (0, -9.0), (-3.6, -7.6), (-3.8, -4.4), (-2.0, -2.6), (-2.0, -1.0), (-3.2, 1.0), (-2.6, 2.8)]); T = lambda g: rot(g, 18); a.obj(T(b), w=.48)
    a.solid(T(poly([(-.55, -1.6), (.55, -1.6), (.42, 7.6), (-.42, 7.6)])), gap=.1); a.line(list(T(LineString(spiral(0, 8.4, .95, .15, 1.3, -90))).coords), .34)
    for s in (1, -1): a.line(list(T(LineString([(s * .5, 7.0), (s * 1.7, 7.4)])).coords), .4); a.line(list(T(LineString(smooth([(s * 1.2, -2.6), (s * 1.9, -3.4), (s * 1.5, -4.6), (s * 2.1, -5.4)]))).coords), .28, COL)
    a.solid(T(rect(-1.1, -4.9, 1.1, -4.4)), gap=0); a.solid(T(poly([(-.7, -8.3), (.7, -8.3), (.4, -5.4), (-.4, -5.4)])), gap=0)
    p = [(-8.8, -5.8), (9.0, 1.0)]; a.cut(ln(p, .9)); a.line(p, .42, COL); a.line([(-8.2, -6.4), (8.6, 0)], .16, COL); a.solid(circ(-8.9, -5.9, .6), COL, gap=0)
    a.light(6.4, 6.4, 1.1); a.rays(6.4, 6.4, 1.7, 2.7, 8, c=COL)

@art("piano")
def grandpiano(a):
    a.obj(poly(smooth([(-8.4, 0), (-7.0, 4.0), (-3.0, 7.6), (1.6, 8.8), (4.8, 8.0)]) + [(6.6, .6)]), w=.44); a.line([(3.6, 1.0), (2.8, 6.2)], .32)
    a.lines(*[[(x, .8), (x - .5 + x * .12, .8 + h)] for x, h in ((-5.6, 1.6), (-4.0, 3.2), (-2.4, 4.0), (-.8, 4.6), (.8, 4.9))], w=.22, c=COL)
    a.obj(poly([(-9.0, .6), (7.4, .6), (8.6, -2.2), (8.6, -3.8), (-9.0, -3.8)]), w=.48, gap=.1); a.fill(rect(-1.6, -3.4, 8.2, -1.6))
    for x in np.linspace(-.4, 7.0, 7): a.cut(rect(x - .11, -3.4, x + .11, -1.6))
    for x in np.linspace(-.4, 7.0, 7)[[0, 1, 3, 4, 5]]: a.cut(rect(x - .34, -2.6, x + .34, -1.6))
    a.light(-5.4, -1.6, 1.1)
    for x in (-7.6, 7.2, -.4): a.solid(poly([(x - .7, -3.9), (x + .7, -3.9), (x + .35, -8.6), (x - .35, -8.6)]), gap=0); a.ring(x, -9.0, .4, .26)
    a.sky((-7.6, 7.4), (-5.0, 9.0), (8.0, 6.4), (7.6, 3.4), c=COL)

@art("drumtrigger")
def drum(a):
    s = poly([(-7.0, 1.0), (7.0, 1.0), (7.0, -6.4)] + arc(0, -6.4, 7.0, 0, -180, 30, 2.4) + [(-7.0, 1.0)]); a.obj(s, w=.48)
    for i in range(6): x = -7 + i * 2.33; a.lines([(x + .3, -1.4 - .5 * math.sin(i / 6 * pi)), (x + 1.16, -6.6 - 1.6 * math.sin((i + .5) / 6 * pi)), (x + 2.0, -1.4 - .5 * math.sin((i + 1) / 6 * pi))], w=.3, c=COL)
    a.obj(ell(0, 1.0, 7.4, 2.5), w=.5, gap=.1); a.light(0, 1.0, 1.1); a.line(arc(0, 1.0, 3.4, 0, 360, 40, 1.2), .24, COL)
    a.light(0, 1.0, 1.1)
    for q in (1, -1): p = [(q * 2.0, 2.0), (q * 8.6, 8.8)]; a.cut(ln(p, 1.1)); a.line(p, .5); a.solid(ell(q * 1.9, 1.9, .95, .65, q * 46), gap=.1)
    for x, h in ((-1.4, 6.0), (0, 6.6), (1.4, 6.0)): a.line([(x, 4.8), (x * 1.6, h + 1.4)], .32, COL)

@art("fart")
def skunk(a):
    q = smooth([(3.4, -4.4), (6.6, -3.0), (7.6, 1.6), (5.6, 6.2), (1.6, 7.6), (-.6, 5.4), (1.2, 3.4)]); w = np.interp(np.linspace(0, 1, len(q)), [0, .3, .7, 1], [.7, 1.7, 2.0, .9]); t = unary_union([LineString(q[k:k + 2]).buffer(w[k]) for k in range(len(q) - 1)]); a.obj(t, w=.46); a.line(q[8:-10], .7, COL)
    b = blob([(-5.0, -2.0), (-1.6, .2), (2.4, -.4), (4.6, -3.4), (4.4, -7.2), (-3.6, -7.2), (-5.2, -5.0)]); a.obj(b, w=.46, gap=.12); a.inside(b.buffer(-.7), blob([(-4.6, -1.4), (-1.4, -.4), (2.4, -1.0), (4.6, -3.8), (3.4, -4.4), (1.4, -2.6), (-2.0, -2.2)]), COL)
    a.obj(blob([(-9.4, -3.8), (-7.6, -1.0), (-6.6, 1.2), (-4.6, 1.0), (-3.6, -1.2), (-4.4, -3.6), (-7.0, -4.8)]), w=.44, gap=.12); a.dot(-6.4, -1.4, .38); a.solid(circ(-9.3, -3.9, .6), gap=0)
    for x in (-3.0, -.8, 1.6, 3.6): a.solid(rect(x - .5, -8.6, x + .5, -7.0, .3), gap=0)
    a.light(-4.2, 6.6, 1.1)
    for i, (x, y) in enumerate(((-8.2, 4.2), (-6.6, 6.6))): a.curve([(x + .5 * math.sin(k * 1.7), y + k - .4) for k in np.linspace(-.6, 2.6, 12)], .32, COL)

# ---- the rest

@art("midiout")
def bottle(a):
    T = lambda g: rot(g, -24); b = poly([(-2.6, -7.0), (2.6, -7.0), (2.6, 2.0), (1.2, 4.6), (1.2, 7.0), (-1.2, 7.0), (-1.2, 4.6), (-2.6, 2.0)]).buffer(.4); a.obj(T(b), w=.48); a.solid(T(rect(-1.1, 7.6, 1.1, 9.2, .2)), gap=.1)
    a.obj(T(rect(-1.7, -5.8, 1.7, 1.8, .5)), COL, w=.34); c = T(Point(0, -2.0)); a.light(c.x, c.y, 1.1); a.lines(list(T(LineString([(-.9, .6), (.9, .6)])).coords), list(T(LineString([(-.9, -4.6), (.9, -4.6)])).coords), w=.28, c=COL)
    a.cut(rect(-11, -12, 11, -6.2).intersection(blob([(-10, -6.2), (-5, -5.2), (0, -6.2), (5, -5.4), (10, -6.2), (10, -12), (-10, -12)])))
    for i, y in enumerate((-6.0, -7.4, -8.8)): L = 9.4 - i * 2; a.curve([(x, y + .4 * math.sin(x * 1.1 + i * 1.5)) for x in np.linspace(-L, L, 34)], .36, COL if i == 1 else INK)
    a.sky((-7, 5.4), (-4.6, 8.0), (8.2, 2.0), (-7.4, 1.2))

@art("filter")
def funnel(a):
    a.obj(poly([(-8.0, 4.0), (8.0, 4.0), (1.4, -3.0), (1.4, -6.4), (-1.4, -5.2), (-1.4, -3.0)]).buffer(.2), w=.48); a.obj(ell(0, 4.2, 8.2, 1.7), w=.48, gap=.05); a.light(0, 0, 1.15); a.line(arc(0, 2.2, 5.2, 200, 340, 20, 1.2), .26)
    for x, y in ((-4.4, 7.6), (-1.6, 8.8), (1.4, 7.4), (4.2, 8.8), (0, 6.6)): (a.fill(circ(x, y, .7), COL) if x in (-1.6, 1.4) else a.fill(rot(rect(x - .6, y - .6, x + .6, y + .6), 20, x, y)) if x != 0 else None)
    for y in (-7.4, -9.2): a.fill(drop(0, y, .5, 1.1), COL)
    a.lines([(-7.4, -1.6), (-5.4, -3.6)], [(7.4, -1.6), (5.4, -3.6)])

@art("robotfilter")
def robot(a):
    a.obj(rect(-6.4, -5.6, 6.4, 5.0, .8), w=.5); a.line([(0, 5.0), (0, 7.0)], .4); a.light(0, 8.0, 1.05); a.line([(-1.6, 8), (-2.8, 8)], c=COL); a.line([(1.6, 8), (2.8, 8)], c=COL)
    for s in (1, -1): a.obj(circ(s * 2.9, 1.6, 1.9), w=.42); a.fill(circ(s * 2.9, 1.6, .95), COL); a.solid(rect(min(s * 6.7, s * 7.9), -2.2, max(s * 6.7, s * 7.9), 1.8, .3), gap=0); a.line([(s * 8.0, -.2), (s * 9.4, -.2)], .6)
    a.obj(rect(-4.2, -4.2, 4.2, -1.8, .3), w=.36); a.lines(*[[(x, -2.0), (x, -4.0)] for x in (-2.8, -1.4, 0, 1.4, 2.8)], w=.3)
    a.solid(rect(-2.6, -7.0, 2.6, -5.9), gap=.1); a.line([(-6.8, -9.4), (-5.4, -7.8), (5.4, -7.8), (6.8, -9.4)], .46); a.dots([(-5.4, 4.1), (5.4, 4.1), (-5.4, -4.7), (5.4, -4.7)], .24)

@art("wah")
def cryingeye(a):
    e = poly(smooth([(-9, 2.6), (-5, 5.8), (0, 7.0), (5, 5.8), (9, 2.6)]) + smooth([(9, 2.6), (5, 0), (0, -1.0), (-5, 0), (-9, 2.6)])[1:]); a.obj(e, w=.5)
    a.obj(circ(0, 3.2, 3.2), COL, w=.44, gap=0); a.fill(circ(0, 3.2, 1.5)); a.cut(circ(.6, 3.9, .5))
    for x, y, x1, y1 in ((-7.0, 6.0, -8.4, 7.8), (-3.8, 7.6, -4.6, 9.7), (0, 8.2, 0, 10.4), (3.8, 7.6, 4.6, 9.7), (7.0, 6.0, 8.4, 7.8)): a.line([(x, y), (x1, y1)], .42)
    for x, y, r, h in ((0, -5.4, 1.6, 3.8), (-4.0, -3.8, .9, 2.2), (4.0, -3.8, .9, 2.2)): a.obj(drop(x, y, r, h), COL, w=.38); 
    a.fill(drop(0, -8.8, .5, 1.1), COL)

@art("autowah")
def baby(a):
    """a mouth that opens by itself: a singing crocodile"""
    a.obj(poly([(-8.8, 1.0), (-7.4, 5.0), (-4.6, 6.6), (-2.6, 5.4), (1.0, 5.2), (6.6, 7.6), (8.6, 6.8), (8.4, 5.4), (0, 1.4)]).buffer(-.3).buffer(.3), w=.48)
    a.obj(poly([(-8.8, .8), (0, 1.0), (8.0, -3.4), (8.6, -5.0), (7.0, -5.6), (-1.0, -4.4), (-6.6, -5.0)]).buffer(-.3).buffer(.3), w=.48, gap=0)
    for i in range(5): t = .14 + i * .19; x, y = 0 + 8.4 * t, 1.4 + 4.0 * t; a.fill(poly([(x, y + .1), (x + 1.2, y + .65), (x + 1.0, y - 1.2)])); x, y = 0 + 8.0 * t, 1.0 - 4.4 * t; a.fill(poly([(x, y - .1), (x + 1.2, y - .75), (x + 1.0, y + 1.0)]))
    a.solid(circ(-4.6, 4.4, 1.15), COL, gap=0); a.cut(ell(-4.6, 4.4, .25, .8)); a.dot(7.4, 6.4, .3)
    for x, y in ((-6.6, -1.4), (-4.4, -2.6), (-2.2, -1.4), (-4.4, -.4), (-.2, -2.8)): a.fill(ngon(x, y, .62, 4), COL)
    for r in (2.4, 4.0): a.line(arc(5.0, .6, r, -24, 24, 14), .36, COL)

@art("talkbox")
def lips(a):
    u = blob([(-8.2, .6), (-4.4, 3.8), (-1.6, 5.0), (0, 4.0), (1.6, 5.0), (4.4, 3.8), (8.2, .6), (4.2, -4.0), (0, -5.4), (-4.2, -4.0)]); a.obj(u, COL, w=.6); m = blob([(-6.4, .7), (-2.6, 2.4), (0, 1.9), (2.6, 2.4), (6.4, .7), (3.0, -2.2), (0, -2.9), (-3.0, -2.2)]); a.obj(m, COL, w=.42, gap=0)
    i = m.buffer(-.42); a.inside(i, rect(-8, .7, 8, 4)); [a.cut(rect(x - .11, .5, x + .11, 3)) for x in (-3.6, -2.2, -.75, .75, 2.2, 3.6)]
    a.inside(i, ell(0, -2.9, 2.6, 1.5), COL); a.lines([(-1.6, 7.0), (-2.6, 9.2)], [(1.6, 7.0), (2.6, 9.2)], [(-4.8, 5.8), (-6.8, 7.4)], [(4.8, 5.8), (6.8, 7.4)], [(-1.6, -7.0), (-2.6, -9.2)], [(1.6, -7.0), (2.6, -9.2)], [(-4.8, -5.8), (-6.8, -7.4)], [(4.8, -5.8), (6.8, -7.4)], w=.36)

@art("sampler")
def butterflynet(a):
    """a specimen under glass: a butterfly in a jar"""
    a.obj(rect(-6.0, -9.0, 6.0, 6.4, 1.8), w=.48); a.solid(rect(-5.0, 6.8, 5.0, 8.6, .4), gap=.1); a.line([(-4.4, 4.6), (-4.4, 1.0)], .3)
    for s in (1, -1):
        a.obj(blob([(s * .3, -.6), (s * 2.0, 2.6), (s * 4.3, 2.8), (s * 4.4, .2), (s * 2.0, -1.4)]), COL, w=.38); a.obj(blob([(s * .3, -1.4), (s * 2.8, -1.9), (s * 3.9, -3.8), (s * 2.4, -5.6), (s * .8, -3.8)]), COL, w=.38)
        a.dot(s * 3.1, 1.4, .45, COL); a.dot(s * 2.4, -3.8, .4, COL); a.curve([(s * .1, .8), (s * .7, 2.8), (s * 1.6, 4.4)], .22)
    a.solid(ell(0, -1.8, .55, 3.0), gap=.1); a.line([(-4.4, -7.6), (4.4, -7.6)], .34); a.light(0, 4.6, 1.05) if False else None
    a.light(0, -.6, 1.0)


# ---- the spare pedals, by number

SPARES = {}


def spare(n):
    def add(f):
        SPARES[n] = f
        ART[f"pedal-{n}"] = f
        return f
    return add


@spare(1)
def raven(a):
    a.fill(circ(1.4, 2.6, 5.6).difference(circ(1.4, 2.6, 5.2)), COL)
    b = blob([(-7.0, 5.0), (-4.4, 7.2), (-1.8, 6.4), (.4, 3.4), (4.0, -.6), (8.6, -6.4), (5.0, -4.6), (1.6, -4.8), (-2.6, -2.6), (-4.0, .8), (-4.2, 3.8)]); a.solid(b, gap=.3); a.light(-3.4, 5.5, .95)
    a.solid(poly([(-4.6, 6.6), (-8.8, 4.6), (-4.4, 4.5)]).buffer(.15), gap=.0)
    for i in range(3): a.cut(ln([(-1.8 + i * .9, 2.6 - i * .9), (1.0 + i * 1.1, -.2 - i * 1.0), (3.8 + i * 1.1, -3.4 - i * .7)], .26, True))
    for x in (.2, 1.8): a.line([(x, -4.2), (x, -7.0), (x - 1.0, -7.6)], .34)
    a.curve([(-9.0, -7.8), (-2, -7.4), (4, -8.0), (9.0, -7.6)], .5); a.line([(4.0, -7.9), (6.6, -9.6)], .34); a.line([(-6.4, -7.7), (-8.0, -5.6)], .34)

@spare(2)
def wolf(a):
    f = poly([(-6.6, 9.0), (-3.2, 5.4), (3.2, 5.4), (6.6, 9.0), (6.4, 2.6), (8.0, -1.2), (4.6, -3.0), (2.2, -7.4), (0, -8.6), (-2.2, -7.4), (-4.6, -3.0), (-8.0, -1.2), (-6.4, 2.6)]).buffer(-.2).buffer(.2); a.obj(f, w=.48)
    for s in (1, -1): a.solid(poly([(s * 5.4, 7.2), (s * 3.6, 5.0), (s * 5.4, 3.4)]), gap=0); a.solid(leaf(s * 1.3, .4, s * 4.2, 2.0, 1.3), COL, gap=0); a.line([(s * 6.0, -1.4), (s * 3.0, -1.6), (s * 1.3, -5.0)], .3)
    a.solid(poly([(-1.3, -5.6), (1.3, -5.6), (.6, -7.2), (-.6, -7.2)]).buffer(.15), gap=0); a.line([(0, -.4), (0, -4.6)], .26); a.light(0, 3.4, 1.05)

@spare(3)
def scorpion(a):
    for s in (1, -1):
        for y0, x1, y1, x2, y2 in ((.6, 4.6, 1.0, 6.2, -1.0), (-.6, 4.8, -1.2, 6.0, -3.4), (-1.8, 4.4, -3.4, 5.0, -5.6)): a.line([(s * 1.2, y0), (s * x1, y1), (s * x2, y2)], .42)
        a.line([(s * 1.2, 2.2), (s * 3.8, 3.4), (s * 4.4, 5.2)], .6); a.obj(blob([(s * 3.6, 5.0), (s * 3.0, 7.4), (s * 4.2, 9.6), (s * 4.9, 7.4), (s * 6.0, 9.2), (s * 6.8, 7.0), (s * 5.6, 5.0)]), COL, w=.42, gap=.08)
    a.obj(blob([(0, 4.0), (1.9, 2.8), (1.9, 0), (1.2, -3.0), (-1.2, -3.0), (-1.9, 0), (-1.9, 2.8)]), w=.46, gap=.12)
    q = smooth([(0, -3.2), (.4, -5.4), (-1.4, -7.4), (-4.6, -7.4), (-7.0, -5.2), (-7.4, -2.2)])
    for k in range(0, len(q) - 6, 9): a.solid(circ(*q[k], .95 - k * .004), gap=.14)
    a.solid(poly([(-8.2, -2.4), (-6.6, -2.4), (-6.0, 1.0)]).buffer(.2), COL, gap=.1); a.light(0, 1.6, 1.0); a.lines([(-1.2, -1.2), (1.2, -1.2)], w=.26)

@spare(4)
def spade(a):
    a.obj(rect(-6.4, -9.0, 6.4, 9.0, 1.2), w=.48); s = blob([(0, 5.6), (1.8, 3.0), (4.4, .4), (3.6, -2.4), (.8, -1.8), (-.8, -1.8), (-3.6, -2.4), (-4.4, .4), (-1.8, 3.0)]); a.obj(s, COL, w=.48); a.solid(poly([(0, -1.6), (1.6, -5.0), (-1.6, -5.0)]), COL, gap=0); a.light(0, .6, 1.15)
    for k in (1, -1): a.fill(rot(ln([(-5.1, 5.6), (-4.4, 7.8), (-3.7, 5.6)], .3).union(ln([(-4.9, 6.3), (-3.9, 6.3)], .26)), 0 if k > 0 else 180, 0, 0))

@spare(5)
def shipwheel(a):
    for k in range(8): t = 45 * k + 90; a.line([at(0, 0, 1.6, t), at(0, 0, 9.4, t)], .5); a.solid(rot(rect(-.6, 7.4, .6, 9.8, .5), 45 * k), COL if k % 2 else INK, gap=.1)
    r = circ(0, 0, 6.6).difference(circ(0, 0, 4.9)); a.cut(r); a.ring(0, 0, 6.4, .42); a.ring(0, 0, 5.0, .34)
    for k in range(8): a.dot(*at(0, 0, 5.7, 45 * k + 22.5), .3, COL)
    a.obj(circ(0, 0, 2.0), w=.42, gap=0); a.light(0, 0, 1.2)

@spare(6)
def rose(a):
    a.line([(0, -.4), (.4, -5), (-.4, -9.8)], .5, s=True)
    for s, y, x, y1 in ((1, -6.6, 6.0, -3.8), (-1, -7.6, -6.2, -5.2)): l = leaf(0, y, x, y1, 2.8); a.obj(l, w=.38); a.line([(s * 1.2, y + (y1 - y) * .2), (x * .8, y + (y1 - y) * .8)], .24)
    for r, n, o, c, w in ((5.4, 5, 0, COL, .44), (3.8, 5, 36, COL, .4)):
        for k in range(n): a.obj(circ(*at(0, 4.2, r * .42, 72 * k + o + 90), r * .62), c, w=w)
    a.cut(circ(0, 4.2, 2.6)); a.line(spiral(0, 4.2, 1.45, 2.7, 1.5, 40), .36, COL); a.light(0, 4.2, 1.1)

@spare(7)
def cobra(a):
    h = blob([(0, 9.2), (2.4, 8.0), (5.6, 4.6), (5.6, .8), (2.8, -2.8), (2.0, -5.4), (-2.0, -5.4), (-2.8, -2.8), (-5.6, .8), (-5.6, 4.6), (-2.4, 8.0)]); 
    for y, L in ((-8.4, 7.2), (-6.4, 5.6)): a.obj(rect(-L, y - 1.1, L, y + 1.1, 1.05), w=.44, gap=.1)
    a.obj(h, w=.48, gap=.1); i = h.buffer(-1.0); b = rect(-1.5, -6, 1.5, 4.8); 
    for y in (-4.4, -3.2, -2.0, -.8, .4, 1.6): a.inside(i, ln([(-1.3, y), (1.3, y)], .36), COL)
    for s in (1, -1): a.solid(leaf(s * 2.7, .4, s * 3.7, 4.4, 1.4), COL, gap=0); a.solid(leaf(s * .5, 6.2, s * 1.7, 7.0, .7), gap=0)
    a.light(0, 4.2, 1.05); a.line([(0, 9.2), (0, 9.3)], .01)

@spare(8)
def coffin(a):
    g = poly([(-2.8, 9.4), (2.8, 9.4), (5.4, 4.6), (3.4, -9.4), (-3.4, -9.4), (-5.4, 4.6)]); a.obj(g, w=.5); q = g.buffer(-1.05, join_style=2); a.fill(q.difference(q.buffer(-.26, join_style=2)))
    a.solid(rect(-.5, -4.4, .5, 6.6, .2), COL, gap=0); a.solid(rect(-2.4, 2.4, 2.4, 3.4, .2), COL, gap=0); a.light(0, 2.9, 1.2)
    for x, y in ((-7.4, 7.6), (7.6, 5.4)):
        a.fill(blob([(x, y + .5), (x + .7, y + .9), (x + 2.0, y + .8), (x + 1.4, y - .5), (x + .6, y - .1), (x, y - .8), (x - .6, y - .1), (x - 1.4, y - .5), (x - 2.0, y + .8), (x - .7, y + .9)]))

@spare(9)
def dice(a):
    for x, y, t, p in ((-3.8, 3.2, 14, ((-1.9, 1.9), (1.9, -1.9), (1.9, 1.9), (-1.9, -1.9))), (3.8, -4.2, -20, ((-1.9, 1.9), (1.9, -1.9)))):
        a.obj(rot(rect(x - 4.0, y - 4.0, x + 4.0, y + 4.0, 1.1), t), w=.48, gap=.3)
        for dx, dy in p: q = affinity.rotate(Point(x + dx, y + dy), t, origin=(x, y)); a.dot(q.x, q.y, .75, COL)
    a.light(-3.8, 3.2, 1.05); a.dot(3.8, -4.2, .75, COL); a.lines([(3.0, 7.6), (4.6, 9.4)], [(4.6, 5.8), (6.8, 7.2)], [(-4.6, -5.4), (-6.8, -6.8)], [(-3.0, -7.2), (-4.4, -9.0)])

@spare(10)
def cactus(a):
    a.fill(circ(5.4, 5.6, 2.4).difference(circ(5.4, 5.6, 2.05)), COL); a.light(5.4, 5.6, 1.1)
    g = ln([(0, -8), (0, 7.0)], 3.6).union(ln([(0, -2.4), (-5.0, -2.4), (-5.0, 2.6)], 2.3)).union(ln([(0, -4.6), (4.6, -4.6), (4.6, -.4)], 2.3)); a.obj(g, w=.48, gap=.2)
    for x in (-.7, .7): a.line([(x, -7.4), (x, 7.2)], .24)
    a.lines([(-5, -1.6), (-5, 2.4)], [(4.6, -3.8), (4.6, -.6)], w=.24)
    for x, y, t in ((0, 9.0, 0), (-5, 4.0, 10), (4.6, 1.0, -10)):
        for k in (-40, 0, 40): a.solid(leaf(x, y - .3, *at(x, y - .3, 1.7, 90 + k), .8), COL, gap=.04)
    a.fill(rect(-9, -9.4, 9, -8.6, .4)); a.lines([(-7.4, -7.2), (-7.0, -8.6)], [(7.0, -7.0), (6.6, -8.6)], [(7.8, -7.6), (7.4, -8.6)])

@spare(11)
def bat(a):
    w = poly(smooth([(0, 2.6), (3.0, 4.2), (6.0, 7.4), (9.8, 6.0)]) + smooth([(9.8, 6.0), (9.4, 1.0), (8.6, -3.2)])[1:] + smooth([(8.6, -3.2), (6.8, -.8), (5.0, -3.6)])[1:] + smooth([(5.0, -3.6), (3.4, -1.4), (1.4, -4.6)])[1:] + [(0, -3)]); a.obj(both(w), w=.48)
    for s in (1, -1): a.lines([(s * 6.0, 6.6), (s * 8.3, -2.2)], [(s * 5.8, 6.4), (s * 5.0, -2.8)], [(s * 5.6, 6.2), (s * 1.9, -1.0)], w=.28, c=COL)
    a.obj(blob([(0, 3.6), (1.5, 1.6), (1.4, -2.4), (0, -5.4), (-1.4, -2.4), (-1.5, 1.6)]), w=.44, gap=.12); a.obj(poly([(-2.0, 7.2), (-1.0, 5.4), (1.0, 5.4), (2.0, 7.2), (1.9, 3.8), (0, 2.4), (-1.9, 3.8)]).buffer(.15), w=.42, gap=.1); a.dots([(-.75, 4.4), (.75, 4.4)], .32, COL); a.light(0, -.6, 1.0)

@spare(12)
def volcano(a):
    m = poly([(-9.4, -8), (-2.8, 2.4), (-1.2, 1.6), (0, 2.6), (1.3, 1.6), (2.8, 2.4), (9.4, -8)]); a.obj(m, w=.5)
    a.solid(poly(smooth([(-2.4, 2.4), (-2.6, -1.0), (-3.0, -3.6), (-1.9, -3.8), (-1.2, -1.4)]) + smooth([(-.6, -1.2), (-.4, -5.2), (.7, -5.4), (.8, -1.4)]) + smooth([(1.4, -1.0), (2.2, -2.6), (3.2, -2.4), (2.4, 2.4)])).buffer(.1), COL, gap=.15)
    for p in ([(-1.2, 3.8), (-2.4, 6.4), (-4.8, 6.6)], [(1.2, 3.8), (2.4, 6.4), (4.8, 6.6)]): a.line(p, .5, COL, True)
    a.light(0, 6.0, 1.15); a.line([(0, 3.4), (0, 4.6)], .5, COL); a.dots([(-6.0, 5.6), (6.0, 5.6), (-3.2, 8.6), (3.2, 8.6), (0, 8.8)], .42, COL); a.lines([(-6.6, -6.6), (-4.6, -4.0)], [(6.6, -6.6), (5.0, -4.4)])

@spare(13)
def mountains(a):
    a.obj(circ(3.8, 5.6, 2.9), COL, w=.42); a.light(3.8, 5.6, 1.15)
    for x, y, w, c in ((5.0, 3.4, 5.4, INK), (-3.0, 7.6, 7.2, INK)):
        g = poly([(x - w, -6), (x, y), (x + w, -6)]); a.obj(g, c, w=.48, gap=.2); h = (y + 6) * .34; q = w * .34; a.solid(poly([(x, y - .35), (x + q, y - h), (x + q * .45, y - h * .8), (x + .1, y - h * 1.25), (x - q * .45, y - h * .8), (x - q, y - h)]).intersection(g.buffer(-.2)), gap=0)
    a.cut(rect(-11, -7, 11, -5.8)); a.line([(-9.6, -5.9), (9.6, -5.9)], .46)
    for i, y in enumerate((-7.3, -8.6)): L = 7.4 - 2.4 * i; a.line([(-L, y), (L, y)], .34, COL if i == 0 else INK)

@spare(14)
def compass(a):
    a.obj(circ(0, 0, 9.0), w=.5); a.ring(0, 0, 7.4, .26)
    for k in range(4): a.solid(rot(poly([(0, 1), (.9, 1.6), (0, 5.0), (-.9, 1.6)]), 45 + 90 * k), gap=0)
    for k in range(4): g = rot(poly([(0, 7.0), (1.7, 1.7), (0, 0), (-1.7, 1.7)]), 90 * k); a.obj(g, COL if k % 2 == 0 else INK, w=.36, gap=.1); a.fill(rot(poly([(0, 7.0), (1.7, 1.7), (0, 0)]), 90 * k), COL if k % 2 == 0 else INK)
    for k in range(24): a.line([at(0, 0, 7.8, 15 * k), at(0, 0, 8.4, 15 * k)], .2)
    a.light(0, 0, 1.25)

@spare(15)
def keyart(a):
    T = lambda g: rot(g, -38); a.obj(T(circ(0, 5.4, 3.9)), w=.52); 
    a.obj(T(rect(-.8, -9.0, .8, 1.8, .3)), w=.44, gap=.05); a.solid(T(rect(-1.5, .6, 1.5, 1.7, .3)), COL, gap=.12)
    a.obj(T(poly([(.7, -4.4), (3.4, -4.4), (3.4, -5.8), (2.3, -5.8), (2.3, -6.8), (3.4, -6.8), (3.4, -8.4), (.7, -8.4)])), COL, w=.42, gap=0)
    p = T(Point(0, 5.4)); a.light(p.x, p.y, 1.2); a.ring(p.x, p.y, 2.2, .3, COL); a.sky((-6.4, 3.4), (-4.0, 6.4), (5.4, -3.0), (7.6, -6.4), (-7.8, -1.0))

@spare(16)
def dragonfly(a):
    for s in (1, -1): a.obj(leaf(s * .5, 4.0, s * 9.6, 6.6, 2.7, .62), w=.42); a.obj(leaf(s * .5, 2.9, s * 8.8, .6, 2.9, .6), COL, w=.42); a.line([(s * 1.8, 4.3), (s * 8.0, 6.1)], .24); a.line([(s * 1.8, 2.6), (s * 7.2, 1.1)], .24, COL); a.solid(circ(s * .85, 7.0, .85), COL, gap=.05)
    a.obj(ell(0, 3.6, 1.35, 2.5), w=.44, gap=.1)
    for i in range(8): a.solid(rect(-.55 + .02 * i, .4 - i * 1.25 - .5, .55 - .02 * i, .4 - i * 1.25 + .5, .25), INK if i % 3 else COL, gap=.05)
    a.light(0, 3.8, .95)

@spare(17)
def mushroom(a):
    a.obj(poly(smooth([(-1.8, .4), (-1.6, -3.6), (-2.6, -8.0)]) + smooth([(2.6, -8.0), (1.6, -3.6), (1.8, .4)])), w=.48)
    a.obj(poly(arc(0, .4, 7.6, 0, 180, 40, 7.8) + smooth([(-7.6, .4), (-4, -.8), (0, -1.1), (4, -.8), (7.6, .4)])), w=.5, gap=.1); a.light(0, 4.4, 1.2)
    for x, y, r in ((-4.0, 2.6, 1.1), (4.0, 2.8, 1.2), (-2.4, 6.2, .75), (2.7, 6.2, .6), (0, 1.0, .7)): a.solid(circ(x, y, r), COL, gap=0)
    g = poly(arc(5.6, -5.0, 2.6, 0, 180, 24, 2.8)); a.obj(rect(5.0, -8.2, 6.2, -4.8), w=.36); a.obj(g, COL, w=.42, gap=.1); a.line([(-8, -8.4), (8.6, -8.4)], .44); a.lines([(-5.6, -8.2), (-6.4, -6.2)], [(-4.8, -8.2), (-4.6, -5.8)], w=.34)

@spare(18)
def candle(a):
    f = blob([(0, 9.8), (1.4, 7.4), (1.9, 5.2), (0, 3.4), (-1.9, 5.2), (-1.4, 7.4)]); a.obj(f, COL, w=.46); a.light(0, 5.6, 1.05)
    a.rays(0, 5.6, 3.4, 5.2, 12, c=COL, r2=4.4, skip=(5, 6, 7)); a.line([(0, 3.2), (0, 2.0)], .32)
    a.obj(rect(-2.4, -6.4, 2.4, 1.8, .4), w=.48); a.solid(poly([(-2.3, 1.7), (2.3, 1.7), (2.3, -1.6), (1.5, -1.6), (1.5, -.2), (.5, -.2), (.5, -3.0), (-.4, -3.0), (-.4, 0), (-1.4, 0), (-1.4, -.9), (-2.3, -.9)]).buffer(-.12).buffer(.12), gap=0)
    a.obj(poly([(-6.2, -5.4), (6.2, -5.4), (4.0, -8.4), (-4.0, -8.4)]).buffer(.2).difference(rect(-2.6, -6, 2.6, -5)), w=.44, gap=.1); a.ring(7.4, -6.2, 1.2, .42); a.line([(-3, -9.3), (3, -9.3)], .5)

@spare(19)
def hotpepper(a):
    b = smooth([(-3.8, 5.4), (0, 5.8), (4.0, 3.4), (5.4, -1.6), (2.8, -6.0), (-2.8, -8.8)]); w = np.interp(np.linspace(0, 1, len(b)), [0, .15, .45, .8, 1], [1.6, 2.5, 2.4, 1.2, .12]); a.obj(unary_union([LineString(b[k:k + 2]).buffer(w[k]) for k in range(len(b) - 1)]), COL, w=.5)
    a.line([(1.6, 6.2), (4.4, 4.2), (5.9, 1.0)], .34, COL, True); a.solid(blob([(-5.4, 7.6), (-2.8, 7.8), (-2.2, 5.4), (-3.2, 3.2), (-5.6, 3.6), (-6.2, 5.6)]), gap=.1); a.line([(-5.6, 6.0), (-7.6, 7.2), (-8.0, 9.6)], .7, s=True); a.light(2.0, 2.2, 1.1)
    for x, y in ((-6.6, -1.6), (-4.0, -1.0), (-1.4, -2.4)): a.curve([(x + .5 * math.sin(k * 1.6), y + k) for k in np.linspace(-3.6, 0, 14)], .32)

@spare(20)
def ship(a):
    a.obj(blob([(-8.6, -2.6), (-6.0, -3.2), (6.0, -3.2), (9.2, -1.8), (6.8, -6.6), (-6.4, -6.6)]), w=.5)
    for x in (-4.8, -1.8, 1.2, 4.2): a.dot(x, -4.8, .5, COL)
    a.lines([(-3.6, -3.2), (-3.6, 7.6)], [(2.6, -3.2), (2.6, 8.8)], w=.44)
    for x, y0, y1, w, c in ((-3.6, 2.2, 6.6, 2.5, INK), (-3.6, -2.4, 1.6, 2.9, COL), (2.6, 3.2, 7.8, 2.6, COL), (2.6, -2.4, 2.6, 3.0, INK)): a.obj(poly([(x - w, y0)] + smooth([(x - w, y0), (x - w * .55, (y0 + y1) / 2), (x - w * .8, y1)]) + [(x + w * .8, y1)] + smooth([(x + w * .8, y1), (x + w * 1.2, (y0 + y1) / 2), (x + w, y0)])), c, w=.38, gap=.08)
    a.solid(poly([(2.8, 8.4), (5.2, 9.2), (2.8, 10)]), gap=0); a.light(2.7, .2, 1.05); a.lines([(5.6, -1.6), (8.8, 3.4)])
    a.cut(rect(-11, -9, 11, -6.0))
    for i, y in enumerate((-6.2, -7.6, -9.0)): L = 9.4 - i * 2; a.curve([(x, y + .36 * math.sin(x * 1.3 + i * 1.7)) for x in np.linspace(-L, L, 36)], .36, COL if i == 1 else INK)

@spare(21)
def shark(a):
    a.obj(poly(smooth([(-7.8, -8.6), (-6.4, -2.4), (-3.2, 5.0), (0, 9.4), (3.2, 5.0), (6.4, -2.4), (7.8, -8.6)])), w=.5); m = blob([(0, 1.6), (3.6, -1.0), (5.0, -6.6), (0, -8.2), (-5.0, -6.6), (-3.6, -1.0)]); a.cut(rect(-9, -11, 9, -8.2)); a.obj(m, w=.42, gap=0)
    for k in range(9):
        t = np.linspace(168, 12, 9)[k]; x, y = 3.9 * math.cos(math.radians(t)), -4.8 + 5.5 * math.sin(math.radians(t)); d = math.atan2(-4.8 - y, -x); a.fill(poly([(x + .75 * math.cos(d + pi / 2), y + .75 * math.sin(d + pi / 2)), (x - .75 * math.cos(d + pi / 2), y - .75 * math.sin(d + pi / 2)), (x + 1.7 * math.cos(d), y + 1.7 * math.sin(d))]))
    for x in np.linspace(-3.4, 3.4, 6): a.fill(poly([(x - .6, -7.6), (x + .6, -7.6), (x, -6.0)]))
    a.light(0, -3.4, 1.15); a.ring(0, -3.4, 1.5, .32, COL)
    for s in (1, -1): a.dot(s * 2.9, 2.4, .48, COL); a.lines([(s * 7.8, 3), (s * 7.8, 6)], [(s * 9.4, 0), (s * 9.4, 3.4)], c=COL)

@spare(22)
def horseshoe(a):
    o = LineString([(4.6, -7.4), (5.4, -4.0)] + arc(0, 1.8, 6.4, -28, 208, 50) + [(-5.4, -4.0), (-4.6, -7.4)]); a.obj(o.buffer(1.75, cap_style=2), w=.5)
    for t in (-10, 20, 50, 130, 160, 190): a.solid(rot(rect(-.32, -.6, .32, .6), t - 90, 0, 0).buffer(0) if False else mv(rot(rect(-.32, -.6, .32, .6), t, 0, 0), *at(0, 1.8, 6.4, t)), COL, gap=0)
    for s in (1, -1): a.solid(rect(min(s * 3.0, s * 6.4), -8.8, max(s * 3.0, s * 6.4), -7.6, .3), gap=.05)
    a.light(0, 1.6, 1.15)
    for k in range(4): a.solid(rot(leaf(0, 3.0, 0, 5.2, 1.7), 45 + 90 * k, 0, 1.6), COL, gap=.05)

@spare(23)
def bolt(a):
    a.obj(poly([(2.4, 9.8), (-5.0, -.4), (-.8, -.4), (-2.8, -9.8), (5.4, 1.8), (1.0, 1.8), (4.4, 9.8)]), COL, w=.54); a.light(.1, .7, 1.05)
    for s in (1, -1):
        for y, x0, x1 in ((4.4, 6.0, 8.6), (1.8, 7.0, 9.8), (-.8, 6.4, 8.8)): a.line([(s * x0, y * s), (s * x1, y * s)], .36)
    a.lines([(-6.4, -6.4), (-4.8, -4.8)], [(6.8, 7.8), (5.4, 6.4)])

@spare(24)
def crossedbones(a):
    for t in (40, -40): g = unary_union([rect(-6.6, -.75, 6.6, .75), circ(-7.2, 1.0, 1.35), circ(-7.2, -1.0, 1.35), circ(7.2, 1.0, 1.35), circ(7.2, -1.0, 1.35)]).buffer(-.15).buffer(.15); a.obj(rot(g, t), w=.46, gap=.2)
    a.cut(circ(0, 0, 2.9)); a.obj(circ(0, 0, 2.7), COL, w=.48, gap=0); a.light(0, 0, 1.25)
    a.sky((0, 7.4), (0, 5.4), (0, -7.4), (0, -5.4), c=COL)

@spare(25)
def cat(a):
    a.obj(crescent(1.0, 1.2, 8.4, 3.6, .84, 30), COL, w=.44)
    b = blob([(-3.8, 4.2), (-1.2, 4.0), (.4, 1.0), (1.4, -2.6), (.6, -7.2), (-5.4, -7.2), (-5.4, -3.0), (-4.6, .6)]); b = b.union(blob([(-5.4, 6.0), (-2.6, 7.0), (0, 6.0), (.2, 3.6), (-2.6, 2.2), (-5.6, 3.6)])).union(poly([(-5.4, 5.0), (-5.5, 9.0), (-3.0, 6.6)])).union(poly([(.1, 5.0), (.2, 9.0), (-2.3, 6.6)])); a.solid(b, gap=.3)
    a.line([(.2, -6.8), (3.8, -6.4), (4.6, -3.4), (3.0, -2.4)], .8, s=True)
    for x in (-4.0, -1.3): a.cut(ell(x, 4.7, .62, .8)); a.fill(ell(x, 4.7, .22, .6), COL)
    a.light(4.4, 3.2, 1.1); a.line([(-8, -7.6), (7, -7.6)], .5)

@spare(26)
def frog(a):
    b = blob([(0, 4.4), (6.0, 3.4), (8.2, -.6), (6.0, -4.6), (0, -6.0), (-6.0, -4.6), (-8.2, -.6), (-6.0, 3.4)]); 
    for s in (1, -1): a.obj(circ(s * 4.4, 4.8, 2.6), w=.48); a.fill(ell(s * 4.4, 5.0, 1.5, .62), COL)
    a.obj(b, w=.5, gap=0); a.fill(rect(-1.5, 4.0, 1.5, 4.6)) if False else None
    for s in (1, -1): a.cut(ell(s * 4.4, 4.4, 1.7, 1.2)); a.fill(ell(s * 4.4, 4.9, 1.4, .6), COL); a.dot(s * 1.0, 1.0 + .6, .24)
    a.curve([(-6.4, -.8), (-3.4, -2.6), (0, -3.1), (3.4, -2.6), (6.4, -.8)], .42); a.light(0, 7.4, 1.05) if False else None
    a.line([(0, -2.9), (.6, -6.4), (-1.6, -8.8)], .9, COL, True); a.light(0, -.4, 1.0)
    for s in (1, -1): a.dots([(s * 5.6, 1.2), (s * 4.4, .2), (s * 6.4, -.2)], .3, COL)

@spare(27)
def scarab(a):
    a.obj(ell(0, 7.6, 2.5, 2.3), COL, w=.44); a.light(0, 7.8, 1.05)
    for s in (1, -1):
        for p in ([(2.4, 2.4), (5.4, 4.2), (5.2, 7.2)], [(3.6, -1.6), (7.0, -1.4), (8.2, -3.6)], [(3.0, -4.6), (5.8, -6.4), (5.4, -9.0)]): a.line([(s * x, y) for x, y in p], .5)
    a.obj(blob([(0, 5.0), (2.6, 3.8), (3.0, 2.0), (-3.0, 2.0), (-2.6, 3.8)]), w=.46, gap=.1)
    b = blob([(0, 2.0), (3.8, .8), (4.4, -3.2), (2.2, -7.4), (0, -8.4), (-2.2, -7.4), (-4.4, -3.2), (-3.8, .8)]); a.obj(b, w=.5, gap=.1); a.line([(0, 1.6), (0, -8.0)], .34)
    for s in (1, -1):
        for x in (1.5, 2.9): a.inside(b.buffer(-.9), ln([(s * x * .8, 2), (s * x, -3), (s * x * .6, -8)], .3, True), COL)

@spare(28)
def dragonclaw(a):
    """a serpent dragon's head"""
    a.obj(blob([(-8.8, .6), (-7.4, 3.0), (-3.6, 3.4), (-1.6, 5.8), (2.0, 6.0), (5.4, 3.2), (6.8, -1.6), (5.6, -8.6), (1.4, -8.6), (.8, -4.4), (-1.4, -2.2), (-5.6, -1.4)]), w=.5)
    for p in ([(1.2, 6.0), (5.2, 9.6), (3.6, 5.0)], [(4.0, 4.4), (8.4, 6.2), (5.8, 2.6)], [(5.9, 1.8), (9.6, 1.6), (6.7, -.8)], [(6.6, -2.4), (9.4, -4.4), (6.4, -5.0)]): a.solid(poly(p), COL, gap=.05)
    a.solid(leaf(-3.2, 2.0, -.2, 3.2, 1.2), COL, gap=0); a.dot(-7.6, 1.4, .35); a.curve([(-8.4, -.2), (-4.6, .2), (-1.8, -.6)], .3)
    for x in (-7.0, -5.6, -4.2): a.fill(poly([(x - .4, -.1), (x + .5, 0), (x, -1.1)]))
    a.light(2.8, .8, 1.1)
    for y in (-3.6, -5.4, -7.2): a.line([(1.6, y), (3.2, y - .5)], .28)
    a.curve([(-9.4, -2.4), (-7.2, -3.6), (-7.4, -5.6), (-4.6, -6.6), (-4.8, -8.8)], .46, COL); a.curve([(-9.8, -4.8), (-8.8, -6.4), (-7.4, -8.2)], .38, COL)

@spare(29)
def bow(a):
    T = lambda g: rot(g, -45); L = lambda p, w=.4, c=INK: a.fill(T(ln(p, w)), c)
    a.fill(T(ln([(-6.6, -1.0), (-6.0, 2.0), (-2.6, 4.4), (0, 4.8), (2.6, 4.4), (6.0, 2.0), (6.6, -1.0), (7.6, -1.4)], .85, True)).union(T(ln([(-6.6, -1.0), (-7.6, -1.4)], .7)))); L([(-6.6, -1.0), (0, -6.0), (6.6, -1.0)], .24)
    a.cut(T(ln([(0, -7), (0, 9)], .9))); L([(0, -8.6), (0, 7.4)], .4); a.solid(T(poly([(0, 10), (1.6, 6.8), (0, 7.5), (-1.6, 6.8)])), COL, gap=0)
    for y in (-6.6, -7.6, -8.6): L([(-1.3, y - 1.0), (0, y), (1.3, y - 1.0)], .34, COL)
    c = T(Point(0, 0)); a.light(c.x, c.y, 1.1); a.ring(c.x, c.y, 1.6, .3, COL)

@spare(30)
def sunface(a):
    for k in range(16): t = 22.5 * k; a.obj(rot(poly([(-1.3, 5.4), (1.3, 5.4), (0, 9.8 if k % 2 == 0 else 8.4)]), t), COL if k % 2 == 0 else INK, w=.4, gap=.05)
    a.obj(circ(0, 0, 5.4), w=.5, gap=.1)
    for s in (1, -1): a.line(arc(s * 2.1, .2, 1.1, 200, 340, 12), .38); a.line(arc(s * 2.1, 1.0, 1.4, 40, 140, 12), .32); a.dot(s * 3.6, -1.2, .5, COL)
    a.lines([(0, .4), (0, -1.0)], w=.3); a.line(arc(0, -1.6, 1.9, 205, 335, 14), .42); a.light(0, 3.0, 1.05)

@spare(31)
def openhand(a):
    f = unary_union([ln([(-2.3, -1), (-2.5, 6.0)], 2.0), ln([(0, -1), (0, 7.8)], 2.0), ln([(2.3, -1), (2.5, 6.0)], 2.0), blob([(-3.2, .4), (-5.4, 2.4), (-6.8, 1.4), (-5.2, -3.0), (-3.4, -5.6), (-3.2, -2)]), blob([(3.2, .4), (5.4, 2.4), (6.8, 1.4), (5.2, -3.0), (3.4, -5.6), (3.2, -2)]), blob([(-3.3, 1.2), (3.3, 1.2), (3.8, -4.4), (0, -7.4), (-3.8, -4.4)])]); a.obj(f, w=.5)
    for x, y in ((-1.2, 1.0), (1.2, 1.0)): a.line([(x, y), (x, 5.4)], .3)
    a.obj(leaf(-3.0, -2.4, 3.0, -2.4, 3.3), COL, w=.44, gap=.1); a.light(0, -2.4, 1.05)
    for x, y in ((-2.5, 6.0), (0, 7.8), (2.5, 6.0)): a.dot(x, y, .42, COL)
    a.lines([(-1.6, -8.4), (-2.2, -9.8)], [(0, -8.6), (0, -10)], [(1.6, -8.4), (2.2, -9.8)], c=COL)

@spare(32)
def feather(a):
    f = blob([(0, 9.8), (3.8, 7.8), (4.6, 3.6), (2.8, -1.6), (0, -5.2), (-2.8, -1.6), (-4.6, 3.6), (-3.8, 7.8)]); T = lambda g: rot(g, -16); a.obj(T(f), w=.48)
    for k in range(5): y = -3.2 + k * 1.35; [a.fill(T(ln([(0, y), (s * (1.2 + k * .42), y + 1.6)], .28))) for s in (1, -1)]
    a.fill(T(ln([(0, 3.0), (0, -9.8)], .44)))
    c = T(Point(0, 5.2)); a.solid(T(ell(0, 5.2, 2.7, 3.2)), COL, gap=.2); a.cut(T(ell(0, 5.2, 2.1, 2.6)).difference(T(ell(0, 5.1, 1.8, 2.0)))); a.light(c.x, c.y, 1.25)
    a.sky((-6.8, 6.6), (-5.6, 8.4), (6.6, -3.0), (5.2, -5.4), (-6.2, -3.6))

@spare(33)
def tree(a):
    a.fill(poly(smooth([(-1.0, 2.0), (-1.2, -2.6), (-3.4, -5.4)]) + [(0, -4.4)] + smooth([(3.4, -5.4), (1.2, -2.6), (1.0, 2.0)])))
    for s in (1, -1):
        a.line([(0, -1.4), (s * 3.2, 1.6), (s * 5.4, 2.0)], .6, s=True); a.line([(0, .6), (s * 2.0, 4.0), (s * 4.0, 5.2)], .55, s=True); a.line([(0, 2.4), (s * .9, 5.4), (s * 1.6, 7.6)], .5, s=True)
        for p in ([(0, -4.6), (4.0, -6.2), (7.2, -5.8)], [(0, -4.6), (2.4, -7.4), (5.0, -8.8)], [(0, -4.6), (.7, -7.4), (1.3, -9.8)]): a.line([(s * x, y) for x, y in p], .42, s=True)
    for i, (x, y) in enumerate(((5.8, 2.0), (7.2, 3.4), (7.2, .8), (4.4, 5.4), (6.0, 6.0), (4.8, 7.4), (1.8, 8.0), (3.4, 8.8), (4.0, 3.2), (2.6, 5.9))):
        for s in (1, -1): a.solid(leaf(s * x, y - .7, s * (x + .5), y + 1.2, 1.1), COL if i % 2 == 0 else INK, gap=.05)
    a.solid(leaf(0, 7.8, 0, 9.9, 1.2), gap=0); a.light(0, 3.4, 1.1)

@spare(34)
def chalice(a):
    a.obj(poly(smooth([(-5.0, 5.4), (-4.6, 1.2), (-1.0, -2.0)]) + smooth([(1.0, -2.0), (4.6, 1.2), (5.0, 5.4)])), w=.5); a.obj(ell(0, 5.4, 5.1, 1.2), COL, w=.44, gap=0); a.obj(poly([(-.7, -2), (.7, -2), (.8, -6.6), (-.8, -6.6)]), w=.36, gap=0); a.solid(ell(0, -3.8, 1.6, .9), COL, gap=.1); a.obj(poly(smooth([(-.8, -6.2), (-1.6, -7.4), (-4.2, -8.6)]) + smooth([(4.2, -8.6), (1.6, -7.4), (.8, -6.2)])), w=.46, gap=0)
    a.light(0, 1.6, 1.15); a.rays(0, 1.6, 1.6, 2.3, 8, w=.26, c=COL)
    for s in (1, -1): a.line([(s * 4.9, 4.4), (s * 7.4, 3.6), (s * 6.6, .8), (s * 3.8, .2)], .42, s=True)
    a.dots([(-1.8, 7.8), (.4, 9.0), (2.0, 7.6)], .4, COL)

@spare(35)
def lantern(a):
    a.line(arc(0, 6.2, 3.4, 10, 170, 24), .5); a.solid(poly([(-4.0, 4.6), (4.0, 4.6), (2.0, 6.8), (-2.0, 6.8)]), gap=.08); a.obj(poly([(-4.0, 4.2), (4.0, 4.2), (4.8, -5.4), (-4.8, -5.4)]), w=.5, gap=0); a.solid(rect(-5.6, -7.2, 5.6, -5.6, .4), gap=.05)
    for x in (-2.4, 2.4): a.line([(x * .9, 4.2), (x * 1.1, -5.4)], .28)
    f = blob([(0, 3.0), (1.3, .6), (1.7, -1.8), (0, -3.6), (-1.7, -1.8), (-1.3, .6)]); a.cut(f, .1); a.obj(f, COL, w=.44, gap=.1); a.light(0, -1.4, 1.0)
    for s in (1, -1): a.lines([(s * 6.2, 1.8), (s * 8.8, 3.0)], [(s * 6.4, -.6), (s * 9.4, -.6)], [(s * 6.2, -3.0), (s * 8.8, -4.2)], c=COL)

@spare(36)
def padlock(a):
    a.fill(LineString([(-3.6, 1), (-3.6, 4.6)] + arc(0, 4.6, 3.6, 180, 0, 30) + [(3.6, 1)]).buffer(.95, cap_style=2).difference(LineString([(-3.6, 1), (-3.6, 4.6)] + arc(0, 4.6, 3.6, 180, 0, 30) + [(3.6, 1)]).buffer(.5, cap_style=2)))
    a.obj(rect(-6.4, -8.4, 6.4, 1.8, 1.2), w=.5); a.light(0, -2.0, 1.15); a.ring(0, -2.0, 1.55, .4, COL); a.fill(poly([(-.55, -3.6), (.55, -3.6), (1.0, -6.4), (-1.0, -6.4)]), COL); a.dots([(-5.0, .4), (5.0, .4), (-5.0, -7.0), (5.0, -7.0)], .34)
    for s in (1, -1): a.lines([(s * 7.8, -.6), (s * 9.6, .2)], [(s * 7.8, -3.4), (s * 9.8, -3.4)], [(s * 7.8, -6.2), (s * 9.6, -7.0)], c=COL)

@spare(37)
def bomb(a):
    a.obj(circ(-1.2, -2.4, 6.4), w=.54); a.solid(rot(rect(1.6, 3.0, 5.0, 5.0, .2), -40, 3.3, 4.0), gap=.08); a.line([(4.0, 5.0), (5.4, 7.2), (7.4, 6.4)], .4, s=True)
    a.light(8.0, 6.2, .95) if False else None
    a.rays(7.8, 6.6, .9, 2.4, 8, c=COL, r2=1.7); a.line(arc(-1.2, -2.4, 4.8, 120, 175, 14), .4)
    a.light(-1.2, -2.4, 1.15); a.ring(-1.2, -2.4, 2.0, .34, COL)
    for t in (0, 90, 180, 270): a.line([at(-1.2, -2.4, 1.6, t), at(-1.2, -2.4, 3.2, t)], .34, COL)

@spare(38)
def trident(a):
    a.line([(0, -9.8), (0, 5.4)], .7); a.solid(poly([(0, 10), (1.5, 6.4), (.4, 7.0), (.4, 5), (-.4, 5), (-.4, 7.0), (-1.5, 6.4)]), COL, gap=0)
    for s in (1, -1): a.line([(0, .6), (s * 3.6, 1.2), (s * 4.6, 5.0)], .7, s=True); a.solid(poly([(s * 4.8, 9.2), (s * 6.2, 5.4), (s * 5.0, 6.0), (s * 4.9, 4.4), (s * 4.1, 4.5), (s * 4.3, 6.1), (s * 3.2, 5.7)]), COL, gap=0)
    a.light(0, .2, 1.1); a.ring(0, .2, 1.55, .36)
    for s in (1, -1):
        q = [(s * 1.4, -9.0), (s * -1.6, -7.2), (s * 1.6, -5.2), (s * -1.0, -3.4)]
    a.cut(ln([(2.2, -9.0), (-2.2, -7.0), (2.2, -4.8), (-2.0, -2.8)], .7, True)); a.line([(2.2, -9.0), (-2.2, -7.0), (2.2, -4.8), (-2.0, -2.8)], .42, COL, True)
    for s in (1, -1): a.curve([(s * (5.0 + .3 * math.sin(k * 2)), -8 + k) for k in np.linspace(0, 5.4, 14)], .32)

@spare(39)
def telescope(a):
    T = lambda g: rot(g, 32, 0, 1)
    a.lines([(0, 0), (-4.4, -9.2)], [(0, 0), (4.4, -9.2)], [(0, 0), (0, -9.0)], w=.5); a.solid(circ(0, -.2, .9), gap=.1)
    a.obj(T(rect(2.2, -.6, 8.2, 3.4, .3)), w=.5, gap=.1); a.solid(T(rect(8.0, -1.0, 9.0, 3.8, .2)), gap=.06); a.obj(T(rect(-3.4, 0, 2.4, 2.8, .2)), COL, w=.44, gap=.1); a.obj(T(rect(-7.0, .5, -3.2, 2.3, .2)), w=.42, gap=.1)
    a.light(-5.2, 6.2, 1.05); a.spark(-5.2, 6.2, 2.6, .28, COL); a.cut(circ(-5.2, 6.2, 1.1)); a.sky((-1.6, 8.6), (-7.8, 3.0), (7.4, -1.6), (-8.4, 9.0), (6.4, -4.4))

@spare(40)
def alien(a):
    h = blob([(0, 9.0), (4.8, 7.6), (6.6, 3.2), (4.6, -2.0), (1.6, -6.8), (-1.6, -6.8), (-4.6, -2.0), (-6.6, 3.2), (-4.8, 7.6)]); a.obj(h, w=.52)
    for s in (1, -1): a.solid(blob([(s * .9, .6), (s * 2.4, 3.2), (s * 5.0, 3.8), (s * 5.0, 1.6), (s * 3.2, -.8), (s * 1.2, -1.0)]), COL, gap=0); a.fill(leaf(s * .3, -3.0, s * .5, -2.0, .3))
    a.line([(-1.1, -4.6), (1.1, -4.6)], .32); a.light(0, 6.0, 1.05)
    for s in (1, -1): a.line([(s * 7.6, 7.6), (s * 8.8, 8.6)], .34); a.line([(s * 8.2, 4.6), (s * 9.8, 4.8)], .34)
    a.lines([(-2.6, -8.0), (-5.6, -9.4)], [(2.6, -8.0), (5.6, -9.4)], w=.44)

@spare(41)
def astronaut(a):
    a.obj(circ(0, 1.6, 7.4), w=.52); a.obj(rect(-5.6, -1.8, 5.6, 5.4, 3.2), COL, w=.48, gap=0); a.line(arc(-1.6, 2.4, 2.9, 110, 165, 12), .4, COL); a.light(1.4, 1.4, 1.15); a.sky((-2.6, .2), (4.0, 3.4))
    for s in (1, -1): a.solid(rect(min(s * 7.2, s * 9.0), -.4, max(s * 7.2, s * 9.0), 3.6, .6), gap=.08)
    a.obj(poly([(-5.6, -5.6), (5.6, -5.6), (7.4, -9.4), (-7.4, -9.4)]).buffer(.2), w=.46, gap=.1); a.dots([(-2.4, -7.6), (0, -7.6), (2.4, -7.6)], .5, COL); a.line([(8.2, 3.8), (8.2, 8.6)], .34); a.dot(8.2, 9.0, .5, COL)

@spare(42)
def helix(a):
    w = pi / 5.4
    f = lambda t, s: 3.9 * s * math.sin(t * w)
    for t in np.arange(-9.0, 9.1, 1.2):
        if abs(f(t, 1)) > 1.2: a.line([(f(t, 1), t), (f(t, -1), t)], .3, COL if round((t + 9) / 1.2) % 2 else INK)
    def strand(s, y0, y1): return [(f(t, s), t) for t in np.linspace(y0, y1, max(2, int((y1 - y0) * 8)))]
    a.line(strand(-1, -9.6, 9.6), .84, COL); a.cut(ln(strand(1, -9.6, 9.6), 1.4)); a.line(strand(1, -9.6, 9.6), .84)
    for k in (-1, 1): y = 5.4 * k; a.cut(ln(strand(-1, y - 1.0, y + 1.0), 1.4)); a.line(strand(-1, y - 1.5, y + 1.5), .84, COL)
    a.light(0, 0, 1.2)

@spare(43)
def viking(a):
    for s in (1, -1): a.obj(blob([(s * 5.0, 3.0), (s * 7.6, 3.6), (s * 8.4, 6.0), (s * 7.6, 9.6), (s * 10.0, 6.4), (s * 9.6, 2.4), (s * 7.4, .4), (s * 5.4, .4)]), COL, w=.46)
    a.obj(poly(arc(0, .6, 5.9, 0, 180, 40, 7.4)), w=.5, gap=.1); a.obj(rect(-1.0, .6, 1.0, 7.8), w=.36, gap=0); a.obj(rect(-6.6, -1.0, 6.6, 1.2, .3), w=.46, gap=.08)
    a.dots([(-5.2, .1), (-2.8, .1), (2.8, .1), (5.2, .1)], .38, COL); a.light(0, .1, 1.1)
    for s in (1, -1): a.solid(poly([(s * 6.2, -1.3), (s * 3.0, -1.3), (s * 3.6, -5.4), (s * 5.4, -6.8)]), gap=.05)
    a.solid(poly([(-.8, -1.4), (.8, -1.4), (.5, -5.0), (-.5, -5.0)]), gap=.05)
    for x in (-2.0, 0, 2.0): a.curve([(x, -6.0), (x * .8 + .3, -7.6), (x * .5, -9.4)], .4, COL)

@spare(44)
def whale(a):
    b = blob([(-8.4, .6), (-5.6, 3.8), (-1.0, 3.6), (3.0, .6), (6.0, .6), (7.4, 3.6), (8.2, .4), (6.0, -2.6), (2.0, -4.2), (-5.0, -4.2), (-8.0, -2.2)]); a.obj(b, w=.52); a.obj(blob([(7.2, 3.0), (4.6, 5.2), (5.6, 6.8), (7.6, 5.4), (9.8, 6.8), (10, 5.0)]), w=.46, gap=.05)
    for k in (.0, .9, 1.8): a.inside(b.buffer(-.7), ln([(-9, -1.4 - k), (-5, -1.8 - k * .9), (-1.0, -1.0 - k)], .28, True), COL)
    a.dot(-4.8, .8, .4); a.obj(leaf(-1.6, -2.6, 2.2, -6.4, 2.0), w=.42, gap=.1)
    a.light(-3.2, 6.4, 1.05); a.line([(-3.2, 4.2), (-3.2, 5.0)], .4, COL)
    for s in (1, -1): a.line([(-3.2 + s * 1.2, 7.4), (-3.2 + s * 2.6, 8.6), (-3.2 + s * 3.8, 7.0)], .44, COL, True)
    a.curve([(x, -7.6 + .36 * math.sin(x * 1.3)) for x in np.linspace(-8.6, 8.6, 34)], .38); a.curve([(x, -9.0 + .36 * math.sin(x * 1.3 + 1.6)) for x in np.linspace(-6, 6, 28)], .38, COL)

@spare(45)
def turtle(a):
    for s in (1, -1): a.obj(leaf(s * 3.0, 3.0, s * 8.4, 7.6, 2.8), w=.46); a.obj(leaf(s * 3.0, -4.0, s * 6.8, -8.0, 2.4), w=.46)
    a.obj(ell(0, 7.6, 1.8, 2.3), w=.46); a.dots([(-.8, 8.2), (.8, 8.2)], .26); a.solid(poly([(-.6, -6.6), (.6, -6.6), (0, -9.2)]), gap=0)
    b = ell(0, -.4, 5.6, 6.6); a.obj(b, w=.52, gap=.12); i = b.buffer(-.75)
    h = ngon(0, -.4, 2.7, 6); a.obj(h, COL, w=.44, gap=0)
    for k in range(6): a.inside(i, ln([at(0, -.4, 2.7, 60 * k + 30), at(0, -.4, 8, 60 * k + 30)], .4), COL)
    a.light(0, -.4, 1.15)

@spare(46)
def teapotgenie(a):
    """a genie's lamp"""
    a.obj(blob([(-9.4, 1.2), (-6.4, -.4), (-3.4, 1.2), (2.6, 1.2), (5.2, -.8), (3.4, -4.4), (-1.0, -5.4), (-4.4, -3.8), (-7.0, -.8)]), w=.5); a.obj(poly(smooth([(-3.0, 1.4), (-2.0, 2.8), (0, 3.2), (2.0, 2.8), (2.6, 1.4)])), w=.42, gap=0); a.dot(0, 3.9, .55, COL)
    a.line([(4.6, .4), (7.6, 1.4), (8.0, -1.6), (4.4, -2.6)], .6, s=True); a.solid(poly([(-2.0, -5.4), (1.0, -5.4), (2.4, -7.2), (-3.4, -7.2)]), gap=0); a.solid(rect(-4.4, -8.4, 3.4, -7.3, .3), gap=.08)
    a.light(-.4, -1.6, 1.1); a.line([(-9.0, 2.2), (-9.4, 4.6), (-6.0, 5.6), (-5.6, 8.0), (-1.4, 8.8), (1.4, 7.2), (4.2, 9.0)], .5, COL, True); a.line([(-7.8, 2.4), (-7.4, 4.0), (-3.6, 4.6), (-3.0, 6.4), (.4, 6.4)], .34, COL, True); a.sky((6.4, 5.8), (4.4, 4.0), (8.4, 8.0))

@spare(47)
def fox(a):
    f = poly([(-7.6, 9.2), (-3.4, 4.8), (3.4, 4.8), (7.6, 9.2), (7.4, 1.6), (0, -8.4), (-7.4, 1.6)]).buffer(-.25).buffer(.25); a.obj(f, w=.52)
    for s in (1, -1): a.solid(poly([(s * 6.5, 7.0), (s * 4.4, 4.8), (s * 6.4, 3.0)]), COL, gap=0); a.solid(poly([(s * 6.5, 1.3), (s * 3.4, .2), (s * .8, -6.4)]), COL, gap=0); a.solid(leaf(s * 1.6, .9, s * 3.8, 2.2, .95), gap=0)
    a.solid(circ(0, -6.8, 1.0), gap=.1); a.light(0, 3.0, 1.05); a.line([(0, 1.0), (0, -4.6)], .28)

@spare(48)
def wingedwheel(a):
    for s in (1, -1):
        for i, (x, y, w) in enumerate(((9.8, 6.4, 2.0), (9.6, 3.8, 1.9), (8.8, 1.4, 1.8), (7.6, -.8, 1.6))): a.obj(leaf(s * 2.4, -.4 - i * .7, s * x, y, w, .6), COL if i % 2 == 0 else INK, w=.38)
    a.obj(circ(0, -2.0, 5.2), w=.62, gap=.15); a.ring(0, -2.0, 3.8, .3)
    for k in range(8): a.line([at(0, -2.0, 1.5, 45 * k), at(0, -2.0, 3.8, 45 * k)], .32)
    a.light(0, -2.0, 1.15); a.solid(star(0, 7.0, 2.0, .85), gap=0); a.lines([(-4, -8.6), (4, -8.6)], [(-2, -9.8), (2, -9.8)])

@spare(49)
def spider(a):
    a.line([(0, 10), (0, 4)], .3)
    for s in (1, -1):
        for p in ([(1.2, 2.6), (4.6, 6.4), (6.6, 2.6)], [(1.6, 1.8), (6.2, 3.0), (8.8, -1.6)], [(1.6, .8), (6.0, -.8), (7.6, -6.0)], [(1.2, .2), (4.0, -3.2), (4.2, -8.8)]): a.line([(s * x, y) for x, y in p], .44)
    a.obj(circ(0, 1.8, 2.0), w=.48, gap=.12); a.obj(ell(0, -3.6, 3.2, 3.9), COL, w=.52, gap=.12); a.dots([(-.7, 2.5), (.7, 2.5)], .3, COL); a.light(0, -3.6, 1.1); a.fill(poly([(-1.1, -5.2), (1.1, -5.2), (0, -6.6)]), COL)


def draw(name):
    a = Art()
    ART[name](a)
    return a


def raster(a, px, bounds=None, ss=3):
    """The two inks as masks (0..255), px pixels a unit, over `bounds` (x0, y0, x1, y1)"""
    from PIL import Image, ImageDraw
    x0, y0, x1, y1 = bounds or a.bounds()
    W, H = max(1, round((x1 - x0) * px)), max(1, round((y1 - y0) * px))
    out = []
    for g in a.layers():
        im = Image.new("L", (W * ss, H * ss))
        d = ImageDraw.Draw(im)
        for p in getattr(g, "geoms", [g]):
            if p.geom_type != "Polygon" or p.is_empty: continue
            one = lambda ring: [((x - x0) * px * ss, (y1 - y) * px * ss) for x, y in ring.coords]
            if p.interiors:   # a shape with holes on its own, so what's drawn in its holes stays
                m = Image.new("L", im.size); q = ImageDraw.Draw(m); q.polygon(one(p.exterior), fill=255)
                for r in p.interiors: q.polygon(one(r), fill=0)
                im.paste(255, (0, 0), m)
            else: d.polygon(one(p.exterior), fill=255)
        out.append(im.resize((W, H), Image.BOX))
    return out


def sheet(path, names, cols=8, cell=300):
    from PIL import Image, ImageDraw
    c = Image.new("RGB", (cols * cell, -(-len(names) // cols) * (cell + 18)), (17, 17, 19))
    hues = [(58, 168, 255), (180, 240, 60), (170, 120, 255), (255, 138, 44), (255, 70, 150), (50, 230, 200)]
    for i, n in enumerate(names):
        a = draw(n); k = (cell - 24) / 20.4
        ink, col = raster(a, k, (-10.2, -10.2, 10.2, 10.2), 2)
        im = Image.new("RGB", ink.size, (17, 17, 19)); im.paste((205, 205, 200), (0, 0), ink); im.paste(hues[i % 6], (0, 0), col)
        if a.led: d = ImageDraw.Draw(im); x, y = (a.led[0] + 10.2) * k, (10.2 - a.led[1]) * k; r = .95 * k; d.ellipse((x - r, y - r, x + r, y + r), fill=hues[i % 6], outline=(255, 255, 255), width=2)
        x, y = i % cols * cell + 12, i // cols * (cell + 18) + 16; c.paste(im, (x, y)); ImageDraw.Draw(c).text((x, y - 14), n, fill=(150, 150, 150))
    c.save(path)


if __name__ == "__main__":
    sheet(sys.argv[1], sys.argv[2:] or list(ART))
