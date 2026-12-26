# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The glyphs of the pedals (owner, 2026-12-22: "simpler, colored glyphs"; the Compressor's pinched lines "really great",
"every pedal has a unique glyph which has some relationship to what the pedal does"): abstract drawings in one colour, in
two tones (COL bright, INK dim), about -7..7 both ways. The styles are the ones the owner picked from: fine lines, bold,
tapered, dashes, angular, dots, net, bars, two-tone, porthole, waves, rings. One for every block type, by its id, and for
the spare pedals NAM captures show ("pedal-<n>"). draw(name) gives a pedal_art_kit.Art; preview:
python3 pedal_art.py OUT.png [name ...]"""
import math
import random
import sys

import numpy as np

from pedal_art_kit import *  # noqa: F401,F403

ART = {}
B, S = COL, INK   # bright, soft
sin, cos, exp, hyp = math.sin, math.cos, math.exp, math.hypot


def art(*names):
    def add(f):
        for n in names:
            assert n not in ART, n
            ART[n] = f
        return f
    return add


def span(a, b, n): return [a + (b - a) * k / (n - 1) for k in range(n)]
def fn(f, x0=-7, x1=7, n=90): return [(x, f(x)) for x in span(x0, x1, n)]
def par(f, t0=0, t1=1, n=140): return [f(t) for t in span(t0, t1, n)]
def pol(f, n=200, x=0, y=0, a0=0, a1=360): return par(lambda t: at(x, y, f(t), t), a0, a1, n)
def bell(x, w): return exp(-(x / w) ** 2)
def step(x, k=1.5): return 1 / (1 + exp(max(-60, min(60, -x * k))))
def saw(t): return 2 * (t - math.floor(t + .5))
def tri(t): return 2 * abs(saw(t)) - 1
def taper(pts, w0, w1=None, f=None):
    """A line whose width goes from w0 to w1 along it, or follows f(t)"""
    f = f or (lambda t: w0 + (w1 - w0) * t)
    p, n = [np.array(q, float) for q in pts], len(pts)
    left, right = [], []
    for i, q in enumerate(p):
        d = p[min(i + 1, n - 1)] - p[max(i - 1, 0)]
        d = d / (np.hypot(*d) or 1) * max(.04, f(i / (n - 1))) / 2
        left.append((q[0] - d[1], q[1] + d[0])); right.append((q[0] + d[1], q[1] - d[0]))
    return poly(left + right[::-1])
def bar(a, x, y0, y1, w=.75, c=B): a.fill(rect(x - w / 2, min(y0, y1), x + w / 2, max(y0, y1), min(w / 2, abs(y1 - y0) / 2) * .98), c)
def hbar(a, y, x0, x1, w=.75, c=B): a.fill(rect(min(x0, x1), y - w / 2, max(x0, x1), y + w / 2, min(w / 2, abs(x1 - x0) / 2) * .98), c)
def ringg(a, x, y, r, w=.45, c=B, k=None):
    """A ring; an ellipse with k"""
    g = circ(x, y, r + w / 2).difference(circ(x, y, r - w / 2)) if k is None else ell(x, y, r + w / 2, r * k + w / 2).difference(ell(x, y, r - w / 2, max(.01, r * k - w / 2)))
    a.fill(g, c)
def shut(pts): return pts + [pts[0]]
def turn(pts, d, x=0, y=0): return [(x + (p - x) * cos(math.radians(d)) - (q - y) * sin(math.radians(d)), y + (p - x) * sin(math.radians(d)) + (q - y) * cos(math.radians(d))) for p, q in pts]
def clipped(a, g, *many, w=.45, c=B):
    for p in many: a.inside(g, ln(p, w), c)
def sq(x, y, r, d=45): return shut([at(x, y, r, d + 90 * k) for k in range(4)])
def reg(x, y, r, n, d=90): return shut([at(x, y, r, d + 360 * k / n) for k in range(n)])


# ---- DI boxes and preamps

@art("studiodi")
def _(a):   # a microphone's capsule in lines
    g = rect(-3.4, -1.6, 3.4, 6.4, 3.4)
    for y in span(-1.1, 5.9, 7): a.inside(g, ln([(-4, y), (4, y)], .55), B)
    for r, c in ((4.7, B), (6.0, S)): a.line([(-r, 1.6)] + arc(0, 1.6, r, 180, 360, 40), .5, c)
    a.line([(0, -4.5), (0, -6.4)], .6, B)

@art("valvedi")
def _(a):   # a valve's glass, one inside another, its heater in the middle
    for k, c in ((1, B), (.76, S), (.52, B)):
        a.line([(-4.2 * k, -5.2)] + [(-4.2 * k, 1.6 * k)] + arc(0, 1.6 * k, 4.2 * k, 180, 0, 40) + [(4.2 * k, -5.2)], .5, c)
    a.line([(-.9, -5.2), (-.9, -.6), (0, .7), (.9, -.6), (.9, -5.2)], .5, B)
    for x in span(-3.2, 3.2, 5): a.dot(x, -6.5, .34, B)

@art("optodi")
def _(a):   # light through a slit
    for y in span(-6, 6, 9): a.line([(-7, y), (-.9, y * .10)], .34, S if abs(y) > 4 else B)
    for y in span(-3.6, 3.6, 7): a.line([(1.0, y * .16), (7, y)], .5, B)
    for s in (1, -1): bar(a, 0, s * 1.3, s * 6.4, .8)

@art("hifipreamp")
def _(a):   # a record, its grooves catching the light
    ringg(a, 0, 0, 6.6, .5); ringg(a, 0, 0, 1.9, .5); a.dot(0, 0, .5, B)
    for i, r in enumerate(span(2.8, 5.8, 5)):
        for d in (45, 225): a.line(arc(0, 0, r, d - 42 + i * 4, d + 42 - i * 4), .42, B)
        for d in (135, 315): a.line(arc(0, 0, r, d - 30, d + 30), .3, S)

@art("tubepreamp")
def _(a):   # warmth rising off a filament
    for i, y in enumerate((-4.6, -2.2, .2, 2.6, 5.0)):
        k = 1 - i * .16
        a.fill(taper(fn(lambda x: y + 1.0 * k * sin(x * 1.35 + i * .9), -6.6 * k, 6.6 * k), 0, f=lambda t: (1.0 - i * .13) * sin(pi * t) ** .6), B)
    hbar(a, -6.6, -4, 4, .6, S)

@art("britishpreamp")
def _(a):   # beams crossing in a porthole
    c = circ(0, 0, 6.6)
    for d, w in ((0, 1.7), (90, 1.7), (33, .6), (147, .6)): a.inside(c, ln([at(0, 0, 8, d), at(0, 0, 8, d + 180)], w), B)
    a.cut(ln([(-8, 0), (8, 0)], .5)); a.cut(ln([(0, -8), (0, 8)], .5)); ringg(a, 0, 0, 6.6, .45, S)

@art("driverdi")
def _(a):   # a cog that won't slip
    for k in range(10): a.fill(poly([at(0, 0, 4.9, 36 * k - 11), at(0, 0, 6.9, 36 * k - 7), at(0, 0, 6.9, 36 * k + 7), at(0, 0, 4.9, 36 * k + 11)]), B)
    ringg(a, 0, 0, 4.7, 1.0); ringg(a, 0, 0, 3.0, .4, S); a.fill(ngon(0, 0, 1.7, 6), B)

@art("dualdrive")
def _(a):   # two drives wound round each other
    for p, c in ((0, B), (pi, S)):
        for d in (-.9, 0, .9): a.line(fn(lambda x: 3.6 * sin(x * .9 + p) + d), .42, c)

@art("moderndrive")
def _(a):   # hard-edged and tight
    for i, r in enumerate((6.6, 5.2, 3.8, 2.4)): a.line(reg(0, 0, r, 6, 0), .55, B if i % 2 == 0 else S)
    a.fill(ngon(0, 0, 1.2, 6, 0), B)

@art("crossoverdrive")
def _(a):   # lows and highs crossing over
    for i in range(4):
        a.line(fn(lambda x: 4.8 - i * 1.15 - (8.6 - i * .9) * step(x + .4, 1.1)), .5, B)
        a.line(fn(lambda x: 4.8 - i * 1.15 - (8.6 - i * .9) * step(-x + .4, 1.1)), .4, S)

# ---- distortion

@art("boost")
def _(a):   # rising
    for i, y in enumerate((-6.2, -3.6, -.7, 2.6)):
        w = 2.4 + i * 1.25; a.line([(-w, y), (0, y + w * .62), (w, y)], .35 + i * .27, B if i else S)

@art("overdrive")
def _(a):   # waves with their tops rounded off
    for i in range(-2, 3): a.line(fn(lambda x: i * 2.35 + 1.45 * math.tanh(2.4 * sin(x * 1.35))), .62, B)

@art("distortion")
def _(a):   # clipped square
    def sqr(y, h, w=.55, c=B):
        p, x, s = [], -7, 1
        while x < 6.9: p += [(x, y + s * h), (x + 2.33, y + s * h)]; x += 2.333; s = -s
        a.line(p, w, c)
    for y, h, c in ((4.4, 1.2, S), (0, 1.5, B), (-4.4, 1.2, S)): sqr(y, h, .85 if c == B else .55, c)

@art("fuzz")
def _(a):   # a ball of fuzz
    r = random.Random(4)
    for k in range(46):
        d = k * 360 / 46; a.line([at(0, 0, 2.6, d), at(0, 0, 4.2 + 2.6 * r.random(), d)], .3, B)
    a.dot(0, 0, 1.7, B)

@art("gatedfuzz")
def _(a):   # fuzz chopped off at the gate
    r = random.Random(9)
    for x in span(-6.6, 6.6, 23):
        if -2.6 < x < -1.3 or 1.9 < x < 3.4: hbar(a, 0, x - .1, x + .1, .3, S); continue
        h = 2.4 + 3.6 * r.random(); bar(a, x, -h, h, .32)

@art("envdrive")
def _(a):   # the harder it's hit, the rougher
    env = lambda x: 5.6 * (step(x + 5.6, 4)) * exp(-max(0, x + 4.6) / 5.2)
    for k, c in ((1, B), (.62, B), (.28, S)): a.line(fn(lambda x: k * env(x) * (tri(x * .95) if x > -6 else 0), -7, 7, 260), .4, c)

@art("bitcrusher")
def _(a):   # a wave in blocks
    for k in range(-6, 7):
        y = round(4.2 * sin(k * .52)) * 1.12
        for j in range(3):
            q = y - j * 1.12
            a.fill(rect(k * 1.12 - .46, q - .46, k * 1.12 + .46, q + .46), B if j == 0 else S)

@art("jawari")
def _(a):   # a string buzzing on its bridge
    for i in range(-3, 4): a.line(fn(lambda x: i * (.12 + .27 * step(x + 1.5, .8) * 2.6) + .35 * i * sin(x * 3.2) * step(x - 0, 1.2) * .55), .36, B if i % 2 == 0 else S)
    a.fill(poly([(-7, -2.2)] + arc(-4.6, -3.2, 2.4, 155, 25, 20) + [(-2.2, -2.2), (-2.2, -5), (-7, -5)]), B)

# ---- dynamics

@art("compressor")
def _(a):   # the owner's pick (2026-12-22): lines pinched together
    for i in range(-3, 4): a.line(fn(lambda x: i * 2 * (1 - .74 * bell(x, 2.7)), -7.2, 7.2), .44, B)

@art("diodebridge")
def _(a):   # four diodes in a ring
    a.line(sq(0, 0, 6.6, 0), .5, S); a.line(sq(0, 0, 2.0, 0), .5, B)
    for k in range(4):
        x, y = at(0, 0, 4.67, 45 + 90 * k); g = poly([(-1.35, -1.2), (1.0, 0), (-1.35, 1.2)]).union(rect(1.0, -1.25, 1.45, 1.25))
        a.solid(mv(rot(g, (135, 45, 135, 45)[k] - (180 if k in (1, 2) else 0) + (180 if k == 0 else 0)), x, y), B, .3)

@art("consolecomp")
def _(a):   # a meter's needle swinging back
    for i, d in enumerate(span(150, 30, 13)): a.line([at(0, -4.6, 7.4, d), at(0, -4.6, 9.6 if i % 3 == 0 else 8.7, d)], .5 if i % 3 == 0 else .34, B)
    for i, d in enumerate((62, 74, 86, 98)): a.line([at(0, -4.6, 1.6, d), at(0, -4.6, 6.4, d)], .28 + .14 * i, S if i < 3 else B)
    a.dot(0, -4.6, .9, B)

@art("optoleveler")
def _(a):   # an eye, half closed by lines
    for i, k in enumerate((5.4, 3.9, 2.4)):
        for s in (1, -1): a.line(fn(lambda x: s * k * (1 - (x / 7.2) ** 2), -7.2, 7.2), .5, B if i % 2 == 0 else S)
    a.cut(circ(0, 0, 2.5)); ringg(a, 0, 0, 2.0, .5); a.dot(0, 0, .95, B)

@art("optostomp")
def _(a):   # the sun going down into slats
    g = circ(0, 0, 6.2)
    for i, y in enumerate(span(5.4, -5.6, 8)): a.inside(g, ln([(-8, y), (8, y)], 1.45 - i * .165), B)

@art("fetlimiter")
def _(a):   # peaks stopped at a ceiling
    a.line([(-7, 2.6), (7, 2.6)], .75, B); h = (2.2, 4.6, 7.4, 9.4, 6.2, 8.4, 10.4, 7.2, 3.8)
    for x, v in zip(span(-6, 6, 9), h):
        bar(a, x, -5.6, min(1.6, -5.6 + v), .8)
        if v > 7: bar(a, x, 3.6, 4.4 + (v - 7) * .8, .8, S)

@art("squashcomp")
def _(a):   # something round, sat on
    for r, c in ((6.2, B), (4.6, S), (3.0, B), (1.4, B)): ringg(a, 0, 0, r, .5, c, .5)
    for s in (1, -1): hbar(a, s * 4.4, -5.2, 5.2, 1.0); hbar(a, s * 6.2, -2.6, 2.6, .5, S)

@art("gate")
def _(a):   # hiss on one side, silence on the other
    r = random.Random(3)
    for i in range(7):
        for j in range(5):
            y = (i - 3) * 1.85; a.dot(-6.7 + j * 1.05, y + (r.random() - .5) * 1.1, .16 + .26 * r.random(), S if (i + j) % 2 else B)
    for x in (-1.0, .4): bar(a, x, -6.4, 6.4, .62)
    hbar(a, 0, 2.2, 7, .62)

@art("humeliminator")
def _(a):   # the hum and, dashed, its inverse that cancels it: its icon in the bottom bar (owner, 2026-12-25)
    wave = lambda k, x0=-7.2, x1=7.2, n=360: fn(lambda x: k * 3.6 * sin((x + 7.2) / 14.4 * 3 * pi), x0, x1, n)
    for i in range(3):   # three dashes in every half wave, evenly along it, clear of the solid one
        half = LineString(wave(-1, -7.2 + 4.8 * i, -2.4 + 4.8 * i, 120))
        for t in (.25, .5, .75): m = half.length * t; a.fill(ln([half.interpolate(m + d).coords[0] for d in span(-.6, .6, 9)], .72), S)
    a.line(wave(1), .85, B)

@art("swell")
def _(a):   # opening out of nothing
    for i in range(-3, 4): a.fill(taper(fn(lambda x: i * 1.95 * step(x - .3, .75)), .1, 1.0), B)

@art("killswitch")
def _(a):   # cut
    for i, y in enumerate(span(-5.4, 5.4, 7)):
        x = y * .45; a.line([(-7, y), (x - 1.25, y)], .6, B); a.line([(x + 1.25, y), (7, y)], .6, B)
    a.line([(-3.1, -7), (3.1, 7)], .4, S)

# ---- EQ (the slider ones have room for a wide, low glyph; nothing like sliders in it, which would clash with the real
# ones above; owner, 2026-12-22)

@art("eq.graphic")
def _(a):   # from the lowest note to the highest
    f = lambda x: sin(2 * pi * 5.2 * ((x + 9.5) / 19) ** 2.3 + .4)
    for k, w, c in ((.35, .34, S), (.68, .34, S), (1, .62, B)): a.line(fn(lambda x: 3.2 * k * f(x), -9.5, 9.5, 400), w, c)

@art("eq.parametric")
def _(a):   # one bell, turned up and down
    for k, c in ((3.6, B), (2.4, B), (1.2, S), (-1.2, S), (-2.4, B), (-3.6, B)): a.line(fn(lambda x: k * bell(x, 3.0), -9.5, 9.5), .4, c)
    a.line([(-9.5, 0), (9.5, 0)], .4, B)

@art("eq.graphic10")
def _(a):   # ten bands, each running into the next
    X = span(-11.7, 11.7, 10)
    for i, x in enumerate(X):
        for r, c in ((2.6, B), (1.3, S)): a.line(arc(x, -1.4, r, 0, 180, 40), .36, c)
    a.line([(-14.3, -2.3), (14.3, -2.3)], .4, B)

@art("eq.graphic15")
def _(a):   # a whole spectrum, ridge behind ridge
    f = lambda x, s: 3.6 * bell(x + 4 - s, 1.7) + 2.4 * bell(x - .6 - s * .5, 1.3) + 3.0 * bell(x - 5 + s, 1.5)
    for i in range(4, -1, -1):
        p = fn(lambda x: -4.5 + i * 1.5 + f(x, i * .5) * (1 - i * .1), -8.5, 8.5); a.cut(poly(p + [(8.5, -6), (-8.5, -6)])); a.line(p, .42, B if i % 2 == 0 else S)

@art("singlecoil")
def _(a):   # windings round six poles
    for i, k in enumerate((0, .85, 1.7)): g = rect(-6.9 + k, -3.6 + k, 6.9 - k, 3.6 - k, 3.55 - k); a.fill(g.difference(g.buffer(-.38)), B if i != 1 else S)
    for x in span(-3.9, 3.9, 6): a.dot(x, 0, .52, B)

@art("acoustic")
def _(a):   # strings over a soundhole
    ringg(a, 0, 0, 6.6, .5); ringg(a, 0, 0, 5.5, .35, S); ringg(a, 0, 0, 4.6, .5)
    for i, x in enumerate(span(-2.75, 2.75, 6)): a.cut(ln([(x, -7.4), (x, 7.4)], .85)); a.line([(x, -7.2), (x, 7.2)], .52 - i * .055, B)

# ---- modulation

@art("chorus")
def _(a):   # one voice, then three, a little apart
    for i, c in ((-2, S), (-1, B), (0, B), (1, B), (2, S)): a.line(fn(lambda x: 3.6 * sin(x * .92 + i * .34) + i * .75), .5, c)

@art("flanger")
def _(a):   # a jet going over
    for i in range(8): r = 2.0 + i * 1.35 + i * i * .06; a.line(arc(-6.6, -5.8, r, 4, 86, 50), .22 + i * .075, B if i % 2 else S)

@art("phaser")
def _(a):   # rings out of step with themselves
    for r in span(1.0, 6.4, 5): a.line(arc(0, .0, r, 90, 270), .55, B)
    for r in span(1.7, 7.1, 5)[:-1]: a.line(arc(.55, 0, r, -90, 90), .55, B)

@art("barberpole")
def _(a):   # stripes that never stop climbing
    g = rect(-2.7, -5.6, 2.7, 5.6, .5)
    for y in span(-9, 7, 7): a.inside(g, poly([(-3, y), (3, y + 3.2), (3, y + 4.7), (-3, y + 1.5)]), B)
    for s in (1, -1): hbar(a, s * 6.6, -3.4, 3.4, .75)
    for s in (1, -1): a.line([(s * 4.6, -4.4), (s * 4.6, 4.4)], .35, S)

@art("modsweeper")
def _(a):   # a sweep going round
    for k in range(18): d = 90 - k * 17; a.line([at(0, 0, 1.5, d), at(0, 0, 6.6, d)], .95 * (1 - k / 19) + .1, B if k < 11 else S)
    a.dot(0, 0, .6, B)

@art("tremolo")
def _(a):   # louder, quieter, louder
    for x in span(-7, 7, 22): h = .35 + 5.2 * sin(x * pi / 4.67 + pi / 2) ** 2; bar(a, x, -h, h, .36)

@art("rotary")
def _(a):   # a horn spinning
    for k in range(6): a.fill(taper(par(lambda t: at(0, 0, 1.0 + 5.6 * t, 60 * k + 95 * t), 0, 1, 40), .25, 1.75), B if k % 2 == 0 else S)
    a.dot(0, 0, .7, B)

@art("doubler")
def _(a):   # the same thing twice
    for r in (4.4, 3.2, 2.0): ringg(a, -2.1, 0, r, .5, S)
    for r in (4.4, 3.2, 2.0): a.cut(circ(2.1, 0, r + .5).difference(circ(2.1, 0, r - .5))); ringg(a, 2.1, 0, r, .5, B)

@art("ringmod")
def _(a):   # two rings linked
    for r in (4.1, 3.0): ringg(a, -2.6, 0, r, .55, B)
    over = rect(-3, 0, 7.5, 8)
    for r in (4.1, 3.0):
        g = circ(2.6, 0, r + .28).difference(circ(2.6, 0, r - .28)); a.cut(g.intersection(over).buffer(.25)); a.fill(g.intersection(over), S)
        a.fill(g.difference(over).difference(circ(-2.6, 0, 4.6).difference(circ(-2.6, 0, 2.5))), S)

@art("warble")
def _(a):   # wobbling
    for i, r in enumerate((1.2, 2.6, 4.0, 5.4)): a.line(pol(lambda t: r + .16 * r * sin(math.radians(t * 5) + i * .5)), .5, B if i % 2 else S)

@art("slicer")
def _(a):   # a disc in slices
    for i, y in enumerate(span(-4.95, 4.95, 6)):
        dx = (-1, 1)[i % 2] * 1.25; a.fill(mv(circ(0, 0, 5.9).intersection(rect(-7, y - .72, 7, y + .72)), dx, 0), B)

@art("swarm")
def _(a):   # everything flying round the same nothing
    r = random.Random(12)
    for k in range(74):
        d, q = r.uniform(0, 360), 1.6 + 5.2 * math.sqrt(r.random()); x, y = at(0, 0, q, d); e = d + 90 + r.uniform(-22, 22)
        a.fill(taper([at(x, y, .85, e), at(x, y, -.85, e)], .55, .12), B if k % 3 else S)

@art("chaosmod")
def _(a):   # an attractor
    x, y, z, p = .1, 0, 20, []
    for k in range(5200):
        dx, dy, dz = 10 * (y - x), x * (28 - z) - y, x * y - 8 / 3 * z; x += dx * .004; y += dy * .004; z += dz * .004
        if k > 1500 and k % 4 == 0: p.append((x * .36, (z - 25) * .29))
    a.line(p, .2, B)

# ---- reverb

@art("reverb")
def _(a):   # rings spreading over water
    for i, r in enumerate((1.2, 2.7, 4.2, 5.7, 7.0)): ringg(a, 0, 0, r, .8 - i * .14, B if i < 3 else S, .55)
    a.dot(0, 0, .4, B)

@art("reverb.spring")
def _(a):   # a spring
    for y, c in ((2.6, B), (-2.6, S)): a.line(par(lambda t: (-6.2 + 12.4 * t + 1.1 * sin(t * 2 * pi * 9), y + 2.0 * cos(t * 2 * pi * 9)), 0, 1, 420), .36, c)

@art("shimmer")
def _(a):   # light going up
    for x, y, r in ((0, -3.6, 2.9), (-3.4, .6, 2.1), (3.2, 1.6, 1.8), (-.4, 3.2, 1.5), (-2.8, 5.4, 1.0), (2.4, 5.7, .9), (5.3, 5.0, .55), (-5.6, 4.3, .55)):
        a.fill(poly([at(x, y, r if k % 2 == 0 else r * .26, 90 + 45 * k) for k in range(8)]), B if r > 1.2 else S)

@art("freeze")
def _(a):   # a snowflake
    for k in range(6):
        d = 90 + 60 * k; a.line([(0, 0), at(0, 0, 6.8, d)], .5, B)
        for r, q in ((2.6, 1.5), (4.3, 1.9)):
            for s in (1, -1): a.line([at(0, 0, r, d), at(*at(0, 0, r, d), q, d + s * 55)], .42, B if r > 3 else S)

@art("bloomreverb")
def _(a):   # opening like a flower
    for R, w, n, o, c in ((6.8, 3.0, 8, 0, S), (5.0, 2.4, 8, 22.5, B), (3.0, 1.5, 8, 0, B)):
        for k in range(n): g = leaf(*at(0, 0, .8, o + 45 * k), *at(0, 0, R, o + 45 * k), w, .6); a.cut(g); a.fill(g.difference(g.buffer(-.34)), c)
    a.dot(0, 0, .75, B)

@art("gatedreverb")
def _(a):   # spreading, then shut
    g = rect(-8, -7, 2.6, 7)
    for i, r in enumerate(span(1.6, 9.4, 6)): a.inside(g, ln(arc(-6.4, 0, r, -62, 62), .62), B if i % 2 == 0 else S)
    a.dot(-6.2, 0, .55, B); bar(a, 4.2, -6.4, 6.4, 1.0); a.dots([(6.2, -3.4), (6.2, 0), (6.2, 3.4)], .22, S)

@art("sympathetic")
def _(a):   # strings ringing by themselves
    for n, y in ((1, 5.0), (2, 1.7), (3, -1.7), (4, -5.0)):
        for s in (1, -1): a.line(fn(lambda x: y + s * 1.25 * sin((x + 7) / 14 * pi * n)), .4, B if s > 0 else S)

# ---- delay

@art("delay")
def _(a):   # again, again, again
    for i, x in enumerate((-4.4, .2, 3.4, 5.6, 7.0)): r = (3.0, 2.1, 1.4, .85, .45)[i]; ringg(a, x, 0, r, .75 - i * .1, B if i < 3 else S); 
    a.dot(-4.4, 0, 1.2, B)

@art("doppelganger")
def _(a):   # a figure and its double
    for s, c in ((-1, B), (1, S)):
        for r in (1.7, .8): ringg(a, s * 3.7, 3.7, r, .45, c)
        for r in (2.8, 1.9, 1.0): a.line([(s * 3.7 - r, -5.6), (s * 3.7 - r, -2.6)] + arc(s * 3.7, -2.6, r, 180, 0, 30) + [(s * 3.7 + r, -5.6)], .45, c)
    for y in span(-5.6, 5.6, 9): a.dot(0, y, .22, B)

@art("tapeecho")
def _(a):   # two reels
    for s in (1, -1):
        for r, c in ((3.0, B), (2.2, S)): ringg(a, s * 3.6, 1.4, r, .45, c)
        for k in range(3): a.line([at(s * 3.6, 1.4, .7, 90 + 120 * k), at(s * 3.6, 1.4, 1.7, 90 + 120 * k)], .6, B)
    a.line([(-6.4, .1), (-3.4, -4.6), (3.4, -4.6), (6.4, .1)], .45, B)
    for x in (-1.6, 0, 1.6): a.solid(rect(x - .45, -5.6, x + .45, -3.7, .2), B)

@art("duckdelay")
def _(a):   # echoes ducking under the note
    a.dot(0, 3.2, 2.3, B)
    for i in range(5): a.line(fn(lambda x: 3.4 - i * 1.75 - (4.6 - i * .95) * bell(x, 2.9)), .5, B if i < 3 else S)
    a.cut(circ(0, 3.2, 2.75).difference(circ(0, 3.2, 2.3)))

@art("reversedelay")
def _(a):   # swelling backwards
    for i, x in enumerate(span(6.4, -5.0, 6)): h = .9 + i * 1.05; a.line([(x + h * .42, h), (x - h * .28, 0), (x + h * .42, -h)], .26 + i * .13, B if i > 1 else S)

@art("pitchdelay")
def _(a):   # each repeat a step up
    for i in range(6): x = -6.0 + i * 2.35; w = 1.0 - i * .1; a.fill(rect(x - w, -5.4 + i * 1.85 - .38, x + w, -5.4 + i * 1.85 + .38, .36), B); a.line([(x, -6.4 + i * 1.85 + .1), (x, -6.6)], .22, S) if i else None

@art("beatrepeat")
def _(a):   # one beat stuck
    on = {(0, 3), (1, 3), (2, 3), (3, 3), (0, 1), (2, 1), (1, 0), (3, 2)}
    for i in range(4):
        for j in range(4):
            x, y = (i - 1.5) * 3.2, (j - 1.5) * 3.2; g = rect(x - 1.2, y - 1.2, x + 1.2, y + 1.2, .3); a.fill(g if (i, j) in on else g.difference(g.buffer(-.3)), B if (i, j) in on else S)

@art("graincloud")
def _(a):   # a cloud of grains
    r = random.Random(21); g = circ(-3.2, -.6, 2.9).union(circ(.4, 1.5, 3.7)).union(circ(4.0, -.8, 2.6)).union(rect(-3.2, -3.5, 4.0, -.5)); pts = []
    for _ in range(4000):
        x, y, q = r.uniform(-7, 7), r.uniform(-5, 6), r.choice((.18, .28, .42, .6))
        if g.contains(Point(x, y)) and all(hyp(x - u, y - v) > q + w + .16 for u, v, w in pts): pts.append((x, y, q))
    for x, y, q in pts: a.dot(x, y, q, B if q > .2 else S)

@art("tapestop")
def _(a):   # slowing to nothing
    for i, c in ((1, S), (0, B), (-1, S)): a.line(fn(lambda x: i * 2.7 + (3.0 - abs(i) * 1.2) * sin(13 * (1 - exp(-(x + 7) / 4.6)) * 1.6) * exp(-(x + 7) / 9), -7, 4.4, 300), .5, c)
    a.fill(rect(5.0, -1.1, 7.2, 1.1, .2), B)

@art("bouncedelay")
def _(a):   # a ball losing height
    x = -7.0
    for i, (w, h) in enumerate(((4.6, 8.8), (3.6, 5.6), (2.6, 3.3), (1.8, 1.8), (1.2, .9))):
        a.line([(x + w * t, -4.6 + h * 4 * t * (1 - t)) for t in span(0, 1, 40)], .55 - i * .05, B if i < 3 else S); x += w
    a.dot(-4.7, 4.9, 1.1, B); hbar(a, -5.6, -7, 7, .45, S)

@art("patterndelay")
def _(a):   # a rhythm on a wheel
    ringg(a, 0, 0, 5.4, .3, S); hits = (0, 3, 6, 8, 11, 14)
    for k in range(16): x, y = at(0, 0, 5.4, 90 - 22.5 * k); a.solid(circ(x, y, 1.0 if k in hits else .32), B if k in hits else S, .3)
    a.line(shut([at(0, 0, 3.6, 90 - 22.5 * k) for k in hits]), .4, B)

@art("looper")
def _(a):   # round and round
    for k, c in ((1, B), (.80, S), (.60, B)): a.line(par(lambda t: (6.9 * k * cos(t) / (1 + sin(t) ** 2) * 1.0, 9.0 * k * sin(t) * cos(t) / (1 + sin(t) ** 2)), 0, 2 * pi, 220), .55, c)

# ---- pitch

@art("octave")
def _(a):   # one wave, and the same twice as slow
    a.line(fn(lambda x: 4.6 + 1.7 * sin((x + 7) * 2 * pi / 3.5)), .55, S); a.line(fn(lambda x: -2.6 + 3.2 * sin((x + 7) * pi / 3.5)), 1.1, B)

@art("polyoctave")
def _(a):   # halves inside halves
    for r, c in ((6.6, B), (3.3, B), (1.65, S), (.82, B)): ringg(a, 0, -6.6 + r, r, .28 + r * .07, c)
    for r in (4.95, 2.45): ringg(a, 0, -6.6 + r, r, .24, S)

@art("pitch")
def _(a):   # shifted up in one step
    for i in range(6): y = -6.2 + i * 1.65; a.line([(-7, y), (-1.6, y), (1.6, y + 4.0), (7, y + 4.0)], .55, B if i % 2 else S)



@art("harmonizer")
def _(a):   # voices moving together
    for i, (d, c) in enumerate(((3.6, S), (0, B), (-3.6, S))):
        a.fill(taper(fn(lambda x: d + 1.9 * sin(x * .8 - .3) + .5 * sin(x * 1.7)), 0, f=lambda t: .45 + .7 * sin(pi * 2 * t) ** 2), c if c == S else B)

@art("strum")
def _(a):   # a hand across the strings
    for i, y in enumerate(span(5.2, -5.2, 6)): x = -3.6 + i * 1.2; a.line(fn(lambda q: y + .55 * sin((q - x) * 3.0) * exp(-max(0, q - x) / 3.0) * (q > x)), .44, B)
    a.line([(-5.2, 6.8), (3.6, -6.8)], .7, S)

@art("hardtune")
def _(a):   # snapped to the grid
    f = lambda x: 4.4 * sin(x * .62)
    a.line(fn(f), .4, S); p = []
    for k in range(8): x = -7 + k * 1.75; y = round(f(x + .87) / 1.7) * 1.7; p += [(x, y), (x + 1.75, y)]
    a.line(p, .85, B)

@art("detune")
def _(a):   # two of the same, a hair apart
    g = circ(0, 0, 6.5)
    for x in span(-6, 6, 9): a.inside(g, ln(turn([(x, -8), (x, 8)], 7), .5), S)
    for x in span(-6, 6, 9): a.inside(g, ln(turn([(x, -8), (x, 8)], -7), .5), B)

@art("retune")
def _(a):   # higher, lower: its icon in the bottom bar (owner, 2026-12-25, number 19 of twenty; was a tuning fork, the tuner's)
    for x, k, c in ((-3.2, 1, S), (3.2, -1, B)):
        a.line([(x, -5.2 * k), (x, 6.4 * k)], .86, c); a.line([(x - 2.5, 3.9 * k), (x, 6.4 * k), (x + 2.5, 3.9 * k)], .86, c)

@art("sustainer")
def _(a):   # a note that won't end
    for i, y in enumerate(span(-4.8, 4.8, 5)): a.fill(taper([(-7 + abs(i - 2) * 1.6, y), (7, y)], .16, 1.25 - abs(i - 2) * .28), B if i in (1, 2, 3) else S)
    a.fill(poly(arc(7, 0, .62, -90, 90, 16)), B)

@art("arpeggiator")
def _(a):   # notes up and down in a line
    p = list(zip(span(-6.6, 6.6, 7), (-5, -1.7, 1.7, 5, 1.7, -1.7, -5))); a.line(p, .35, S)
    for x, y in p: a.solid(circ(x, y, 1.05), B, .3)

@art("organ")
def _(a):   # pipes
    for x, h in zip(span(-6, 6, 7), (4.0, 6.6, 9.4, 12.0, 9.4, 6.6, 4.0)):
        g = rect(x - .72, -6, x + .72, -6 + h, .1).union(circ(x, -6 + h, .72)); a.fill(g.difference(g.buffer(-.36)), B); a.fill(rect(x - .3, -4.4, x + .3, -3.6, .1), S)

# ---- synth

@art("synth")
def _(a):   # sine, triangle, square
    a.line(fn(lambda x: 4.4 + 1.4 * sin(x * 2 * pi / 4.67)), .6, B); a.line([(x, 1.4 * (0, 1, 0, -1)[k % 4]) for k, x in enumerate(span(-7, 7, 13))], .6, B)
    p = []
    for k in range(6): x = -7 + k * 2.333; y = -4.4 + 1.4 * (-1) ** k; p += [(x, y), (x + 2.333, y)]
    a.line(p, .6, B)

@art("supersaw")
def _(a):   # saws on saws
    for i in range(5): a.line([q for k in range(4) for q in ((-7 + k * 3.3 + i * .33, -4.6 + i * 1.15), (-3.7 + k * 3.3 + i * .33, .2 + i * 1.15))][: 8], .34 + (i == 2) * .5, B if i % 2 == 0 else S)

@art("fmsynth")
def _(a):   # a wave inside a wave
    for i, c in ((3.9, S), (0, B), (-3.9, S)): a.line(fn(lambda x: i + (2.0 if c == B else 1.3) * sin(x * 2.0 + 3.4 * sin(x * .9)), n=300), .5, c)

@art("foldsynth")
def _(a):   # folded paper
    for i in range(5): d = i * 1.3; a.line([(-7, -4.2 + d), (-4.2, -.2 + d), (-1.4, -4.2 + d), (1.4, -.2 + d), (4.2, -4.2 + d), (7, -.2 + d)], .5, B if i % 2 == 0 else S)
    for x in (-4.2, 1.4): a.line([(x, -.2), (x, 5.0)], .3, S)

@art("acidsynth")
def _(a):   # squelch: a filter squeezed to a peak
    for i in range(6): k = i / 5; a.line(fn(lambda x: -5.0 + 3.6 * step(-(x - 3.0 + 5.2 * k), 1.6) + (3.0 + 6.4 * k) * bell(x - 2.4 + 5.2 * k, .95)), .42, B if i % 2 else S)

@art("stringsynth")
def _(a):   # a harp of light
    c = lambda t: (-6 + 12 * t, 5.6 - 6.8 * t + 2.2 * sin(t * pi))
    for i, t in enumerate(span(.02, .98, 12)): x, y = c(t); a.line([(x, y), (x * .86 - .4, -6)], .3, B if i % 2 == 0 else S)
    a.line(par(c, 0, 1, 40), .75, B); a.line([(-6.1, -6.2), (5.1, -6.2)], .75, B)

@art("chipsynth")
def _(a):   # a note in eight bits
    rows = ("...#####", "...#####", "...#...#", "...#...#", "...#...#", ".###.###", "####.###", ".##...#.")
    for j, r in enumerate(rows):
        for i, ch in enumerate(r):
            x, y = (i - 3.5) * 1.6, (3.5 - j) * 1.6
            if ch == "#": a.fill(rect(x - .7, y - .7, x + .7, y + .7), B)
            elif (i + j) % 2 == 0: a.fill(rect(x - .2, y - .2, x + .2, y + .2), S)

@art("theremin")
def _(a):   # the air round an antenna
    a.line([(0, -6.8), (0, 6.6)], .75, B)
    for i, r in enumerate((1.6, 3.1, 4.6, 6.1)):
        for s in (1, -1): a.line(par(lambda t: (s * r * sin(t), 1.0 + 5.4 * cos(t) * (1 - i * .08)), .32 + i * .06, pi - .32 - i * .06, 50), .55 - i * .07, B if i < 2 else S)

@art("synclead")
def _(a):   # started over before it's done
    p, q = [], []
    for k in range(3):
        x = -7 + k * 4.667
        for j in range(3):
            w = (1.9, 1.9, .867)[j]; u = x + (0, 1.9, 3.8)[j]; p += [(u, -3.6), (u + w, -3.6 + 7.2 * w / 1.9)]
        q.append(x)
    a.line(p, .55, B)
    for x in q + [7]: a.line([(x, -6.2), (x, 6.2)], .3, S)

@art("pdsynth")
def _(a):   # a sine pushed over, further and further
    for i in range(6):
        k = .5 - i * .085; ph = lambda t: .5 * t / k if t < k else .5 + .5 * (t - k) / (1 - k)
        a.line(par(lambda t: (-7 + 14 * t, 4.9 * sin(2 * pi * ph(t))), 0, 1, 160), .3 + .06 * i, S if i < 3 else B)

@art("wavetable")
def _(a):   # one shape turning into another
    for i in range(8, -1, -1):
        k = i / 8; f = lambda x: (2.9 * (1 - k) * bell(x, 1.5) + 2.3 * k * (bell(x + 2.8, 1.0) + bell(x - 2.8, 1.0))) + .22 * sin(x * 3 + i)* bell(x, 4.5)
        p = [(x + (i - 4) * .22, y) for x, y in fn(lambda x: -5.8 + i * 1.15 + f(x), -6, 6)]; a.cut(poly(p + [(p[-1][0], -7), (p[0][0], -7)])); a.line(p, .36, B if i % 2 == 0 else S)

@art("subbass")
def _(a):   # something very low moving
    a.line(fn(lambda x: 2.4 + 3.0 * cos(x * pi / 7)), 1.7, B)
    for i, w in enumerate((1.0, .62, .34)): a.line(fn(lambda x: -1.4 - i * 1.7 + (2.2 - i * .6) * cos(x * pi / 7)), w, B if i == 0 else S)

@art("laser")
def _(a):   # one beam split by a prism
    a.line([(-7.2, -1.8), (-1.7, .3)], .55, B); a.line(reg(0, -.4, 3.9, 3), .55, B)
    for i, d in enumerate(span(6, -34, 6)): a.fill(taper([(1.5, .4), at(1.5, .4, 6.2, d)], .15, .62), B if i % 2 == 0 else S)

@art("drone")
def _(a):   # a horizon
    a.fill(circ(0, 1.6, 3.6).difference(rect(-9, -9, 9, -.2)), B)
    for i, y in enumerate((-1.3, -2.5, -3.8, -5.2, -6.7)): hbar(a, y, -7 + i * .9, 7 - i * .9, .34 + i * .13, B if i % 2 == 0 else S)

@art("harmonicpainter")
def _(a):   # partials brushed in
    r = random.Random(6)
    for i, y in enumerate(span(-5.8, 5.8, 8)):
        x = -7 + r.random() * 1.2
        while x < 6.2: L = r.uniform(1.0, 4.6) * (1 - i * .07); e = min(7, x + L); a.fill(taper([(x + (e - x) * t, y + .15 * sin(pi * t)) for t in span(0, 1, 24)], 0, f=lambda t: .18 + (1.0 - i * .06) * sin(pi * min(1, t * .95 + .05)) ** .7), B if r.random() > .3 else S); x = e + r.uniform(.5, 1.3)

@art("trumpet")
def _(a):   # a bell flaring
    for i in range(-3, 4): a.line(fn(lambda x: i * (.34 + 1.75 * max(0, (x + 3.0) / 9.6) ** 2.6), -7, 6.4), .42, B if i % 2 else S)
    a.fill(ell(6.4, 0, .85, 5.0).difference(ell(6.4, 0, .42, 4.5)), B)

@art("saxophone")
def _(a):   # a horn curling round, its keys along it
    p = smooth([(-6.4, 4.6), (-4.6, 6.2), (-2.8, 5.0), (-1.9, 1.6), (-1.0, -2.8), (1.2, -5.6), (4.0, -4.4), (5.0, -1.0), (5.4, 2.6)])
    a.fill(taper(p, 0, f=lambda t: .55 + 4.6 * t ** 2.4), B)
    a.line([(2.6, 2.95), (8.3, 2.25)], .8, B)
    for x, y, r in ((.7, 4.4, .62), (1.0, 2.2, .72), (1.5, -.1, .82)): ringg(a, x, y, r, .36, S)

@art("xylophone")
def _(a):   # bars, one of them just struck
    for i, x in enumerate(span(-6.2, 6.2, 7)):
        h = 6.2 - i * .62; g = rect(x - .72, -h, x + .72, h, .28)
        a.fill(g if i == 4 else g.difference(g.buffer(-.36)), B if i % 2 == 0 else S)
        for y in (1, -1):
            if i == 4: a.cut(circ(x, y * h * .56, .26))
            else: a.dot(x, y * h * .56, .24, B if i % 2 == 0 else S)

@art("violin")
def _(a):   # sound holes and strings
    for s in (1, -1):
        p = [(s * x, y) for x, y in ((5.6, 4.0), (5.0, 5.7), (3.9, 5.2), (3.8, 2.6), (4.2, 0), (4.6, -2.6), (4.5, -5.2), (3.4, -5.7), (2.8, -4.0))]; a.fill(taper(smooth(p), 0, f=lambda t: .3 + .85 * sin(pi * t) ** 2), B)
        a.dot(s * 5.5, 3.9, .6, B); a.dot(s * 2.9, -3.9, .6, B); hbar(a, 0, s * 3.4, s * 5.0, .35)
    for x in (-1.35, -.45, .45, 1.35): a.line([(x, -6.8), (x, 6.8)], .28, S)

@art("banjo")
def _(a):   # the head with its hooks, the strings over the bridge and up the neck
    ringg(a, 0, -2.6, 4.4, .6, B); ringg(a, 0, -2.6, 3.4, .26, S)
    for d in span(0, 330, 12): a.line([at(0, -2.6, 5.3, d + 15), at(0, -2.6, 5.7, d + 15)], .6, B)
    for x in (-.96, -.32, .32, .96): a.line([(x, -4.6), (x * .8, 7.6)], .27, B)
    a.solid(rect(-1.9, -4.7, 1.9, -4.0, .3), B, .3)
    for y in (4.0, 5.3, 6.5): hbar(a, y, -1.6, 1.6, .3, S)

@art("bass")
def _(a):   # the clef of the low notes, on its staff
    for y in span(-5.6, 5.6, 5): hbar(a, y, -7.2, 7.2, .28, S)
    p = smooth([(-2.6, 2.6), (-4.6, 2.2), (-4.7, 4.9), (-1.8, 6.6), (1.7, 5.4), (2.6, 2.0), (1.2, -2.2), (-2.0, -5.2), (-5.6, -7.0)], n=24)
    a.solid(taper(p, 0, f=lambda t: .35 + 1.5 * sin(pi * min(1, t * .98 + .02)) ** 1.6), B, .35)
    a.solid(circ(-3.2, 2.9, 1.35), B, .35)
    for y in (4.2, 1.4): a.solid(circ(5.3, y, .85), B, .35)

@art("harmonica")
def _(a):   # the holes, a row of them, and the breath through one
    g = rect(-7.4, -2.5, 7.4, 2.5, 1.2); a.fill(g.difference(g.buffer(-.55)), B)
    X = span(-5.4, 5.4, 7)
    for i, x in enumerate(X): h = rect(x - .55, -1.05, x + .55, 1.05, .2); a.fill(h if i in (2, 3, 4) else h.difference(h.buffer(-.3)), B if i in (2, 3, 4) else S)
    for x, top, c in ((X[3], 7.0, B), (X[2], 5.9, S), (X[4], 5.9, S)):
        for s in (1, -1): a.line([(x + .5 * sin(y * 1.5) * (1 if s > 0 else -1), s * y) for y in span(3.5, top, 40)], .5, c)

@art("piano")
def _(a):   # keys
    X = span(-6, 6, 7)
    for i, x in enumerate(X): g = rect(x - .88, -6, x + .88, 5.6, .3); a.fill(g.difference(g.buffer(-.36)), B) if i != 4 else a.fill(g, S)
    for i in (0, 1, 3, 4, 5): x = (X[i] + X[i + 1]) / 2; a.solid(rect(x - .6, -.8, x + .6, 5.6, .2), B, .32)

@art("drumtrigger")
def _(a):   # hit
    ringg(a, 0, -2.4, 5.4, .55, B, .36); a.line([(-5.4, -2.4), (-5.4, -5.0)] + [(5.4 * cos(t), -5.0 + 1.95 * sin(t)) for t in span(pi, 2 * pi, 40)] + [(5.4, -2.4)], .55, B); ringg(a, 0, -2.4, 2.6, .35, S, .36); a.dot(0, -2.4, .55, B)
    for d in (90, 65, 115, 40, 140): a.fill(taper([at(0, -2.0, 2.9, d), at(0, -2.0, 8.4 - abs(d - 90) * .04, d)], .2, .75), B if d in (90, 40, 140) else S)

@art("fart")
def _(a):   # a puff
    for x, y, r, d in ((3.6, .8, 3.0, 200), (-.6, -1.0, 2.0, 170), (-3.6, -.2, 1.3, 190), (-5.8, .5, .7, 180)): a.line([at(x, y, r * (1 - t * .8), d + 560 * t) for t in span(0, 1, 90)], .35 + r * .12, B)
    for y, x0 in ((-4.6, -4.4), (4.4, -3.8)): a.line(fn(lambda x: y + .4 * sin(x * 2), x0, x0 + 5.5), .4, S)

@art("midiout")
def _(a):   # the socket
    a.line(arc(0, 0, 6.3, -76, 256, 90), .65, B); a.fill(rect(-1.1, -6.8, 1.1, -5.2, .3), B)
    for d in (0, 45, 90, 135, 180): a.dot(*at(0, 0, 3.7, d), .85, B)
    for r in (1.9,): a.line(arc(0, 0, r, 0, 180), .35, S)

@art("sampler")
def _(a):   # a sound between two marks
    r = random.Random(8)
    for i, x in enumerate(span(-6.8, 6.8, 21)): h = .4 + 4.2 * abs(sin(i * .62)) * (.55 + .45 * r.random()); bar(a, x, -h, h, .38, B if abs(x) < 3.9 else S)
    for s in (1, -1): a.line([(s * 2.9, 6.4), (s * 4.45, 6.4), (s * 4.45, -6.4), (s * 2.9, -6.4)], .55, B); 

# ---- filter and wah

@art("filter")
def _(a):   # closing down
    for i in range(6): a.line(fn(lambda x: 4.4 - 9.6 * step(x - 4.6 + i * 1.75, 1.35) + 1.5 * bell(x - 3.0 + i * 1.75, 1.0)), .3 + i * .07, B if i % 2 else S)

@art("robotfilter")
def _(a):   # a face in straight lines
    for i, k in enumerate((0, 1.0)): g = rect(-5.6 + k, -4.8 + k, 5.6 - k, 4.6 - k, .5); a.fill(g.difference(g.buffer(-.42)), B if i == 0 else S)
    for s in (1, -1): a.fill(rect(s * 2.0 - 1.0, .5, s * 2.0 + 1.0, 2.1, .1), B); bar(a, s * 6.6, -1.4, 1.6, .7)
    for x in span(-2.6, 2.6, 6): bar(a, x, -2.6, -1.0, .4)
    a.line([(0, 4.6), (0, 6.2)], .5, B); a.dot(0, 6.7, .65, B)





# ---- the spare pedals, by number: emblems of their own

SPARES = []


def spare(f):
    SPARES.append(f)
    art(f"pedal-{len(SPARES)}")(f)
    return f

@spare
def _(a):   # sunburst
    for k in range(24): a.fill(taper([at(0, 0, 2.6, k * 15), at(0, 0, 6.8 if k % 2 == 0 else 5.0, k * 15)], .95, .12), B if k % 2 == 0 else S)
    ringg(a, 0, 0, 1.6, .5)
@spare
def _(a):   # ridges
    for i in range(5, -1, -1):
        r = random.Random(i + 40); q = [(-7, 0)] + [(x + r.uniform(-.5, .5), r.uniform(.4, 3.6) * (1 - abs(x) / 9)) for x in span(-5.6, 5.6, 7)] + [(7, 0)]; p = [(x, y - 5.6 + i * 1.6) for x, y in q]
        a.cut(poly(p + [(7, -7), (-7, -7)])); a.line(p, .42, B if i % 2 == 0 else S)
@spare
def _(a):   # triangles in triangles, turning
    for i in range(6): a.line(turn(reg(0, 0, 7.0 * .74 ** i, 3), i * 13), .55 - i * .04, B if i % 2 == 0 else S)
@spare
def _(a):   # a cube in hatching
    c = [at(0, 0, 6.4, 90 + 60 * k) for k in range(6)]
    for i in range(7):
        t = i / 6; m = lambda p, q, t=t: (p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t)
        a.line([m(c[1], c[2]), m((0, 0), c[3])], .4, B); a.line([m(c[0], c[1]), m(c[5], (0, 0))], .4, S)
        if i in (0, 6): a.line([m((0, 0), c[5]), m(c[3], c[4])], .4, B)
    a.line([(0, 0), c[3], c[4], c[5], (0, 0)], .4, B)
@spare
def _(a):   # a great wave
    for i in range(6): r = 6.4 - i * 1.05; a.line(par(lambda t: at(.6 + i * .25, -.6, r * (1 - .32 * t), 205 - 235 * t), 0, 1, 70), .75 - i * .07, B if i % 2 == 0 else S)
    a.line(fn(lambda x: -6.2 + .5 * sin(x * 1.6)), .5, B)
@spare
def _(a):   # a square spiral
    p, x, y, L, d = [(0, 0)], 0, 0, 1.55, 0
    for k in range(15): x += L * (1, 0, -1, 0)[d]; y += L * (0, 1, 0, -1)[d]; p.append((x, y)); d = (d + 1) % 4; L += .775 if k % 1 == 0 else 0
    xs, ys = [q[0] for q in p], [q[1] for q in p]; mx, my = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2; a.line([((u - mx) * .98, (v - my) * .98) for u, v in p], .7, B)
@spare
def _(a):   # a nova
    for k in range(4): a.fill(poly([at(0, 0, 6.9 if j % 2 == 0 else .75, 45 * j / 1 * .5 * 2 + k * 90 / 4) for j in range(8)][:8]).difference(circ(0, 0, 1.6)), B if k == 0 else S) if k in (0, 2) else None
    ringg(a, 0, 0, 1.1, .4); ringg(a, 0, 0, 4.4, .25, S)
@spare
def _(a):   # honeycomb
    for q in range(-2, 3):
        for r in range(-2, 3):
            if abs(q + r) <= 2: x, y = 2.55 * (q + r / 2), 2.2 * r; g = ngon(x, y, 1.28, 6); k = max(abs(q), abs(r), abs(q + r)); a.fill(g if k < 1 or k == 2 and (q - r) % 3 == 0 else g.difference(g.buffer(-.32)), B if k < 2 or (q - r) % 3 == 0 else S)
@spare
def _(a):   # a trefoil
    for k, c in ((1.0, B), (.82, S), (.64, B)): a.line(par(lambda t: (2.25 * k * (sin(t) + 2 * sin(2 * t)), 2.25 * k * (cos(t) - 2 * cos(2 * t))), 0, 2 * pi, 240), .42, c)
@spare
def _(a):   # a scope's figure
    a.line(par(lambda t: (6.6 * sin(3 * t + .5), 6.2 * sin(4 * t)), 0, 2 * pi, 420), .4, B)
@spare
def _(a):   # a rose window
    for k, c in ((6.8, S), (5.0, B), (3.2, B)): a.line(pol(lambda t: k * abs(cos(math.radians(t * 2.5))) + .02, 500), .4, c)
@spare
def _(a):   # a flame
    for i, k in enumerate((1, .72, .44)): a.line(smooth([(x * k, -6.4 + (y + 6.4) * k) for x, y in ((0, -6.4), (3.9, -4.4), (4.3, -.6), (2.4, 1.8), (2.2, 4.2), (.4, 6.8), (-.6, 3.4), (-3.0, 1.4), (-4.4, -1.6), (-3.6, -5.0))], True) + [(0, -6.4)], .6, B if i != 1 else S)
@spare
def _(a):   # one filled bolt in a ring (never two or more thin bolts side by side: that is a hate symbol)
    bolt = [(1.9, 6.4), (-3.3, -.9), (-.5, -.9), (-1.9, -6.4), (3.3, 1.2), (.5, 1.2)]
    a.fill(circ(0, 0, 6.3).difference(circ(0, 0, 5.8)).difference(poly(bolt).buffer(.9)), S)
    a.fill(poly(bolt), B)
@spare
def _(a):   # the moon's month
    for i, x in enumerate(span(-5.8, 5.8, 5)): r = 1.35; g = circ(x, 0, r); a.fill(g if i == 2 else g.difference(circ(x + (i - 2) * -.62 * (1.6 if abs(i - 2) == 1 else .75) * -1, 0, r)), B); 
    for s in (1, -1): a.line(arc(0, s * -7.0, 10.6, s * 90 - 33, s * 90 + 33, 50), .45, B); a.line(arc(0, s * -7.0, 11.8, s * 90 - 26, s * 90 + 26, 50), .32, S)
@spare
def _(a):   # a ringed planet
    g = circ(0, 0, 3.7)
    for y in span(-3.2, 3.2, 6): a.inside(g, ln(turn([(-5, y), (5, y)], 18), .55), B)
    for r, c in ((6.9, B), (5.7, S)): h = rot(ell(0, 0, r + .22, r * .3 + .22).difference(ell(0, 0, r - .22, r * .3 - .22)), 18); f = h.intersection(rot(rect(-9, -9, 9, 0), 18)); a.cut(f.buffer(.28)); a.fill(f, c); a.fill(h.difference(g.buffer(.3)), c)
@spare
def _(a):   # fletching
    a.line([(0, -6.8), (0, 6.6)], .5, B)
    for i, y in enumerate(span(-5.6, 4.4, 7)):
        for s in (1, -1): w = 4.6 - abs(i - 2.2) * .62; a.fill(taper([(0, y), (s * w, y + w * .62)], .85, .15), B if i % 2 == 0 else S)
@spare
def _(a):   # scales
    for j in range(5):
        for i in range(-3, 4):
            x, y = i * 2.4 + (j % 2) * 1.2, -4.6 + j * 2.1
            if abs(x) < 6.2:
                for r in (1.15, .6): a.line(arc(x, y, r, 0, 180, 20), .38, B if r > 1 else S)
@spare
def _(a):   # diamonds, linked
    for x in (-3.4, 3.4, 0):
        for r in (4.0, 2.9): g = poly(sq(x, 0, r, 0)[:-1]); h = g.difference(g.buffer(-.42, join_style=2)); a.cut(h.buffer(.24)) if x == 0 else None; a.fill(h, B if x == 0 else S)
    a.fill(poly(sq(0, 0, 1.5, 0)[:-1]), B)
@spare
def _(a):   # a bulging checkerboard
    w = lambda x, y: (lambda r: (x * (1.32 - .32 * r * r), y * (1.32 - .32 * r * r)))(min(1.25, hyp(x, y) / 6))
    for i in range(-4, 4):
        for j in range(-4, 4):
            if (i + j) % 2 == 0 and hyp(i + .5, j + .5) < 4.4: e = [(i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1)]; a.fill(poly([w((e[k][0] + (e[(k + 1) % 4][0] - e[k][0]) * t) * 1.45, (e[k][1] + (e[(k + 1) % 4][1] - e[k][1]) * t) * 1.45) for k in range(4) for t in span(0, .8, 5)]), B)
@spare
def _(a):   # a globe
    ringg(a, 0, 0, 6.4, .5)
    for k in (.36, .74): a.fill(ell(0, 0, 6.4 * k + .18, 6.4).difference(ell(0, 0, 6.4 * k - .18, 6.36)), B)
    for y in (-3.8, 0, 3.8): q = math.sqrt(6.4 ** 2 - y * y); a.line(fn(lambda x: y - .10 * y * (1 - (x / q) ** 2) * 1.6, -q, q), .34, S)
@spare
def _(a):   # a spirograph
    a.line(par(lambda t: (3.9 * cos(t) + 2.8 * cos(3.6 * t), 3.9 * sin(t) - 2.8 * sin(3.6 * t)), 0, 10 * pi, 900), .28, B)
@spare
def _(a):   # an hourglass, stepped
    for i, y in enumerate(span(-6.2, 6.2, 11)): w = .5 + abs(y) * .92; hbar(a, y, -w, w, .62, B if i % 2 == 0 else S)
@spare
def _(a):   # a storm's eye
    for k in range(3): a.fill(taper(par(lambda t: at(0, 0, 1.1 + 5.8 * t, 120 * k + 250 * t), 0, 1, 80), .3, 1.25), B if k else S)
    ringg(a, 0, 0, .7, .4)
@spare
def _(a):   # a paper fan
    for k in range(13): d = 18 + 12 * k; a.fill(taper([at(0, -5.2, 1.2, d), at(0, -5.2, 10.4, d)], .2, 1.45), B if k % 2 == 0 else S)
    a.cut(circ(0, -5.2, 5.3).difference(circ(0, -5.2, 4.7))); a.dot(0, -5.2, .8, B)
@spare
def _(a):   # a crown
    for x, h in zip(span(-6, 6, 9), (8.4, 5.2, 7.2, 5.6, 11, 5.6, 7.2, 5.2, 8.4)): bar(a, x, -4.0, -4.6 + h, .66); a.dot(x, -4.6 + h + 1.1, .42, B) if h > 6 else None
    hbar(a, -5.6, -6.4, 6.4, .8)
@spare
def _(a):   # a shield
    for i, k in enumerate((1, .76, .52, .28)): a.line(shut(smooth([(-5.6 * k, 5.6 * k), (0, 6.4 * k), (5.6 * k, 5.6 * k)]) + smooth([(5.4 * k, 0), (3.6 * k, -3.9 * k), (0, -6.8 * k)]) + smooth([(-3.6 * k, -3.9 * k), (-5.4 * k, 0), (-5.6 * k, 5.6 * k)])), .55, B if i % 2 == 0 else S)
@spare
def _(a):   # a leaf's veins
    g = leaf(-5.6, -5.6, 6.2, 6.2, 8.2, .5); a.fill(g.difference(g.buffer(-.42)), B); a.line([(-6.8, -6.8), (5.4, 5.4)], .5, B)
    for t in span(-3.8, 3.4, 6): a.inside(g, ln([(t, t), (t + .6, t + 5.4)], .36), S); a.inside(g, ln([(t, t), (t + 5.4, t + .6)], .36), S)
@spare
def _(a):   # a skull, barely
    a.line([(-2.9, -2.6), (-4.0, -1.8), (-5.2, 1.0)] + arc(0, 1.4, 5.2, 180, 0, 50) + [(5.2, 1.0), (4.0, -1.8), (2.9, -2.6)], .65, B)
    for s in (1, -1): a.fill(ell(s * 2.2, .8, 1.45, 1.6, s * 12), B)
    for x in span(-2.9, 2.9, 5): bar(a, x, -6.2, -2.7, .55)
    a.fill(poly([(0, -.6), (.7, -1.8), (-.7, -1.8)]), S)
@spare
def _(a):   # plus signs, growing
    for i in range(-2, 3):
        for j in range(-2, 3): r = 1.2 * (1 - .28 * max(abs(i), abs(j))); x, y = i * 2.9, j * 2.9; a.lines([(x - r, y), (x + r, y)], [(x, y - r), (x, y + r)], w=.62 * r + .1, c=B if max(abs(i), abs(j)) < 2 else S)
@spare
def _(a):   # quarter turns
    r = random.Random(17)
    for i in range(4):
        for j in range(4):
            x, y = (i - 2) * 3.2, (j - 2) * 3.2; q = r.random() > .5
            for cx, cy, d in (((0, 0, 0), (3.2, 3.2, 180)) if q else ((3.2, 0, 90), (0, 3.2, 270))): a.line(arc(x + cx, y + cy, 1.6, d, d + 90, 16), .62, B)
@spare
def _(a):   # squares turning in on themselves
    for i in range(9): a.line(sq(0, 0, 8.4 * .81 ** i, 45 + i * 11), .46 - i * .02, B if i % 2 == 0 else S)
@spare
def _(a):   # a pyramid of triangles
    def t(x, y, r, n):
        if n == 0: a.fill(ngon(x, y, r * .9, 3), B if y < 1 else S if y < 0 else B); return
        for k in range(3): t(*at(x, y, r / 2, 90 + 120 * k), r / 2, n - 1)
    t(0, -1.4, 7.6, 3)
@spare
def _(a):   # a sunflower's seeds
    for k in range(1, 92): a.dot(*at(0, 0, .70 * math.sqrt(k), k * 137.508), .13 + .0034 * k, B if k % 3 else S)
@spare
def _(a):   # a round meter
    for k in range(36): h = 1.4 + 2.6 * abs(sin(k * .52)) * (1 if k % 3 else .6); d = k * 10; a.line([at(0, 0, 2.6, d), at(0, 0, 2.6 + h, d)], .42, B if k % 3 else S)
@spare
def _(a):   # orbits
    for k in range(3): a.fill(rot(ell(0, 0, 6.8, 2.5).difference(ell(0, 0, 6.4, 2.1)), 60 * k + 30), B if k != 1 else S)
    a.dot(0, 0, 1.1, B); a.dots([at(0, 0, 6.6, 30), at(0, 0, 6.6, 150), at(0, 0, 6.6, 270)], .6, B)
@spare
def _(a):   # wings
    for s in (1, -1):
        for i in range(6): a.fill(taper([(s * x, y) for x, y in smooth([(.7, 1.6 - i * .9), (3.4, 2.6 - i * 1.25), (6.9 - i * .75, 5.2 - i * 1.9)])], .3, .95 - i * .06), B if i % 2 == 0 else S)
    bar(a, 0, -5.6, 3.0, .7)
@spare
def _(a):   # a tornado
    for i, y in enumerate(span(6.0, -6.2, 9)): r = 6.4 * (1 - i / 9.4) ** 1.25; x = .9 * sin(i * .8); a.line([(x + r * cos(t), y + r * .2 * sin(t)) for t in span(pi * .82, pi * 2.35, 50)], .62 - i * .03, B if i % 2 == 0 else S)
@spare
def _(a):   # a comet
    a.dot(3.9, 3.9, 2.0, B); ringg(a, 3.9, 3.9, 2.75, .3, S)
    for i, d in enumerate((-2.0, -1.0, 0, 1.0, 2.0)): L = 11.6 - abs(d) * 2.0; a.fill(taper([(3.4 + d * 1.05 - 1.5, 3.4 - d * 1.05 - 1.5), (3.4 + d * 1.2 - L * .7, 3.4 - d * 1.2 - L * .7)], .85, .1), B if i % 2 == 0 else S)
@spare
def _(a):   # a butterfly's curve
    a.line(par(lambda t: (sin(t) * (exp(cos(t)) - 2 * cos(4 * t) - sin(t / 12) ** 5) * 1.95, cos(t) * (exp(cos(t)) - 2 * cos(4 * t) - sin(t / 12) ** 5) * 1.95 - 1.6), 0, 6 * pi, 900), .3, B)
@spare
def _(a):   # horns
    for s in (1, -1):
        for i, k in enumerate((1, .74, .48)): a.fill(taper([(s * x * k, -4.4 + (y + 4.4) * k) for x, y in smooth([(0, -4.4), (3.6, -4.0), (6.2, -.8), (6.3, 3.0), (4.4, 6.2)])], 1.1 * k + .2, .15), B if i != 1 else S)
    a.dot(0, -6.2, .7, B)
@spare
def _(a):   # a web
    d = [k * 45 + 10 for k in range(8)]
    for q in d: a.line([(0, 0), at(0, 0, 7.0, q)], .34, S)
    for r in (1.7, 3.3, 4.9, 6.5):
        for k in range(8): p, q = at(0, 0, r, d[k]), at(0, 0, r, d[k] + 45); m = at(0, 0, r * .78, d[k] + 22.5); a.curve([p, m, q], .4, B)
@spare
def _(a):   # a shell
    a.line(par(lambda t: at(-1.0, -.6, .34 * exp(.168 * t), math.degrees(t)), 0, 5.75 * pi, 260), .5, B)
    for k in range(17): t = 2 * pi + k * .69; r = .34 * exp(.168 * t); q = r * exp(-.168 * 2 * pi); a.line([at(-1.0, -.6, q + .1, math.degrees(t)), at(-1.0, -.6, r - .1, math.degrees(t) + 7)], .3, S)
@spare
def _(a):   # a helix
    for k in span(-6.4, 6.4, 13): w = 3.3 * sin(k * .72); a.line([(-w, k), (w, k)], .34, S)
    for s in (1, -1): a.line([(s * 3.3 * sin(y * .72), y) for y in span(-6.8, 6.8, 90)], .75, B)
@spare
def _(a):   # a cut stone
    t = [(-3.6, 4.6), (3.6, 4.6)]; m = [(-6.6, 1.4), (-2.6, 1.4), (2.6, 1.4), (6.6, 1.4)]; b = (0, -6.4)
    a.line([m[0], t[0], t[1], m[3], b, m[0]], .55, B); a.line([m[0], m[3]], .5, B); a.lines([m[1], b], [m[2], b], w=.4, c=B); a.lines([t[0], m[1], (0, 4.6), m[2], t[1]], w=.36, c=S)
@spare
def _(a):   # a tide coming in
    for i in range(6): a.fill(taper(fn(lambda x: -5.6 + i * 2.2 + (1.5 - i * .2) * sin(x * (.7 + i * .16) + i)), 0, f=lambda t: .15 + (1.05 - i * .1) * abs(sin(pi * (t * 2 + i * .3)))), B if i % 2 == 0 else S)
@spare
def _(a):   # a target, pulled aside
    for i in range(6): r = 6.6 - i * 1.15; ringg(a, i * .62 * .8, i * .5 * .8, r, .55 - i * .03, B if i % 2 == 0 else S)
@spare
def _(a):   # an arch of bricks
    for r, n, o in ((6.3, 9, 0), (4.6, 7, 0), (2.9, 5, 0)):
        for k in range(n): d = 180 * k / n; a.fill(poly(arc(0, -4.4, r + .62, d + 2.2, d + 180 / n - 2.2, 8) + arc(0, -4.4, r - .62, d + 180 / n - 2.8, d + 2.8, 8)), B if (k + int(r)) % 2 == 0 else S)
    hbar(a, -5.4, -6.9, 6.9, .6)
@spare
def _(a):   # a needle and thread of light
    for i in range(9): x = -6.4 + i * 1.6; a.line([(x, -6.2), (6.4 - i * 1.6, 6.2)], .34, B if i % 2 == 0 else S)
    for s in (1, -1): hbar(a, s * 6.6, -6.8, 6.8, .5)
@spare
def _(a):   # curtains of light
    for i, x in enumerate(span(-6.6, 6.6, 15)): y = 1.6 * sin(x * .8); bar(a, x, -4.0 + y - 1.0 * cos(x), 3.4 + y * 1.1 + 1.4 * sin(x * 1.7 + 1), .42, B if i % 3 else S)

# ---- treadles with knobs: beside the board, in the column under the knobs (the plain ones have no glyph)

@art("whammy")
def _(a):   # dive and climb
    for i in range(7): a.fill(taper(par(lambda t: (-6.0 + 11.6 * t - i * .0 + i * .22, -8.6 + i * .75 + (17 - i * 1.7) * t ** (2.6 - i * .1)), 0, 1, 60), .22, .95), B if i % 2 == 0 else S)
@art("laserwhammy")
def _(a):   # a beam bent upward
    for i, d in enumerate(span(100, 20, 7)): a.fill(taper([(-5.4, -7.5), at(-5.4, -7.5, 15.5 - abs(i - 2) * 1.2, d)], .15, .85), B if i % 2 == 0 else S)
    ringg(a, -5.4, -7.5, 1.3, .4); 
@art("autowah")
def _(a):   # the peak sweeping on its own
    for i in range(6): k = i / 5; a.line(fn(lambda x: -8.2 + i * 2.2 + (4.2 + 1.4 * sin(k * pi)) * bell(x + 4.0 - 8 * k, 1.35)), .5, B if i % 2 == 0 else S)
@art("talkbox")
def _(a):   # lips, talking
    up = lambda x, k: k * (1 - (x / 7.2) ** 2) - 1.1 * k / 3.4 * bell(x, 1.1)
    for k, c in ((4.6, B), (3.3, S), (2.0, B)):
        a.line(fn(lambda x: up(x, k), -7.1, 7.1), .55, c); a.line(fn(lambda x: -k * 1.12 * (1 - (x / 7.2) ** 2), -7.1, 7.1), .55, c)
    for x in span(-3.4, 3.4, 7): h = .95 * (1 - (x / 5.4) ** 2); bar(a, x, -h, h, .4)


# added 2026-12-26

@art("chainsaw")
def _(a):   # the saw: its body, two handles, the chain round its bar (owner, 2026-12-26: the bar alone looked like an amoeba)
    t = 28; x0, nose, R = -.9, 7.85, 1.75; L = nose - x0; run = 2 * L + pi * R; n = 11
    def on(s, d):   # a place `s` along the bar's edge from the body and round the nose, `d` out from it
        if s < L: return x0 + s, R + d
        if s < L + pi * R: return at(nose, 0, R + d, 90 - (s - L) / R * 180 / pi)
        return nose - (s - L - pi * R), -R - d
    for i in range(n):
        s = .9 + i * (run - 1.8) / n; k = .62 * run / n
        a.fill(rot(poly([on(s, 0), on(s + k / 2, 0), on(s + k, 0), on(s + 1.05 * k, 1.75)]), t), B)
    a.line(turn([on(k * run / 120, 0) for k in range(121)], t), .55, B); a.line(turn([(.6, 0), (nose - .2, 0)], t), .5, S)
    for handle in (rect(-5.7, 0, -1.2, 5.3, 1.1), rect(-10, -2.9, -5, 1.6, 1.1)):
        a.fill(rot(handle.difference(handle.buffer(-.75)), t), B)
    body = rect(-7.4, -3.4, -.4, 2.7, 1.1)
    a.cut(rot(body, t)); a.fill(rot(body, t), B); a.cut(rot(circ(-3.9, -.35, 1.7), t)); a.fill(rot(circ(-3.9, -.35, .75), t), S)

@art("bender")
def _(a):   # a square wave, bent round
    pts, n = [], 7
    for i in range(2 * n - 1):
        d0, d1 = 212 - i * 244 / (2 * n - 1), 212 - (i + 1) * 244 / (2 * n - 1); r = 6.9 if i % 2 == 0 else 4.4
        pts += arc(0, -1.6, r, d0, d1, 10)
    a.line(pts, .8, B); a.line(arc(0, -1.6, 2.5, 212, -32), .55, S)

@art("multicomp")
def _(a):   # three bands, each pinched by itself
    for x, w, d, r, c in ((-4.7, .85, .82, 1.75, B), (.1, .55, .55, 1.45, S), (4.6, .36, .7, 1.15, B)):
        for i in (-1, 0, 1): a.line([(x + i * r * (1 - d * bell(y, 2.6)), y) for y in span(-6.6, 6.6, 70)], w, c)

@art("enhancer")
def _(a):   # the highs first, the lows last
    for x, y, w, f, h, c in ((-4.4, 4.8, 2.6, 1.55, .45, B), (-1.2, .9, 4.2, .72, .62, S), (1.6, -4.4, 5.6, .34, .9, B)):
        a.line(fn(lambda u: y + 2.1 * bell(u - x, w * .48) * cos((u - x) * f * pi), x - w, x + w, 240), h, c)

@art("reversereverb")
def _(a):   # a swell, about to break
    for i in range(4):
        k = i / 3; mix = lambda p, q: (p[0] + (q[0] - p[0]) * k, p[1] + (q[1] - p[1]) * k)
        run = [mix((-7.6, -6.2), (.6, -6.2)), mix((-4.4, -4.6), (.2, -4.4)), mix((-1.9, -1.0), (.7, -2.6)), mix((-.2, 3.0), (1.9, -.8)),
               mix((2.6, 5.9), (3.7, .2)), mix((5.9, 5.0), (5.3, .3)), mix((7.3, 1.9), (6.6, -.3))]
        a.fill(taper(smooth(run), 0, f=lambda t: .12 + (1.15 - .2 * i) * sin(pi * t) ** .7), B if i % 2 == 0 else S)

@art("analogdelay")
def _(a):   # handed down from bucket to bucket, a little less in each
    for i in range(4):
        x, y, w, h = -5.2 + i * 3.47, 4.4 - i * 2.95, 1.65, 3.7; k = (.8, .56, .36, .2)[i]
        cup = poly([(x - w, y + h / 2), (x - w * .66, y - h / 2), (x + w * .66, y - h / 2), (x + w, y + h / 2)])
        a.inside(cup, rect(x - 3, y - h, x + 3, y - h / 2 + h * k), B if i < 3 else S); a.line([(x - w, y + h / 2), (x - w * .66, y - h / 2), (x + w * .66, y - h / 2), (x + w, y + h / 2)], .5, B)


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
        im = Image.new("RGB", ink.size, (17, 17, 19)); h = hues[i % 6]; im.paste(tuple(v * 45 // 100 for v in h), (0, 0), ink); im.paste(hues[i % 6], (0, 0), col)
        x, y = i % cols * cell + 12, i // cols * (cell + 18) + 16; c.paste(im, (x, y)); ImageDraw.Draw(c).text((x, y - 14), n, fill=(150, 150, 150))
    c.save(path)


if __name__ == "__main__":
    sheet(sys.argv[1], sys.argv[2:] or list(ART))
