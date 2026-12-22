# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The drawing kit of the pedals' decals (pedal_art.py): bold clean lines in two inks, bone and the pedal's colour, as
Shapely shapes drawn over one another. A picture lives in about -10..10 both ways, y up; a line is LINE wide. Each says
where the pedal's LED goes in it (Art.led), as the LED is always part of the picture."""
import math

import numpy as np
from shapely import affinity
from shapely.geometry import LineString, MultiPoint, Point, Polygon, box
from shapely.ops import unary_union

LINE = 0.29
INK, COL = 1, 2
pi = math.pi


def smooth(pts, closed=False, n=14):
    """A Catmull-Rom curve through points"""
    p = [np.array(q, float) for q in pts]
    if len(p) < 3:
        return [tuple(q) for q in p]
    q = [p[-1]] + p + [p[0], p[1]] if closed else [2 * p[0] - p[1]] + p + [2 * p[-1] - p[-2]]
    out = []
    for i in range(1, len(q) - 2):
        a, b, c, d = q[i - 1:i + 3]
        for k in range(n):
            t = k / n
            out.append(tuple(0.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t
                                    + (3 * b - a - 3 * c + d) * t ** 3)))
    if not closed:
        out.append(tuple(p[-1]))
    return out


def poly(pts): return Polygon(pts).buffer(0)
def blob(pts): return Polygon(smooth(pts, True)).buffer(0)
def circ(x, y, r): return Point(x, y).buffer(r, 48)
def ell(x, y, a, b, turn=0): return affinity.rotate(affinity.scale(circ(x, y, 1), a, b), turn)
def rect(x0, y0, x1, y1, r=0): return box(x0 + r, y0 + r, x1 - r, y1 - r).buffer(r, 16) if r else box(x0, y0, x1, y1)
def arc(x, y, r, a0, a1, n=48, ry=None):
    return [(x + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
             y + (ry or r) * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]
def at(x, y, r, a): return x + r * math.cos(math.radians(a)), y + r * math.sin(math.radians(a))
def mir(g): return affinity.scale(g, -1, 1, origin=(0, 0)) if hasattr(g, "geom_type") else [(-x, y) for x, y in g]
def both(g): return g.union(mir(g))
def rot(g, a, x=0, y=0): return affinity.rotate(g, a, origin=(x, y))
def mv(g, x, y): return affinity.translate(g, x, y)
def sc(g, k, x=0, y=0, ky=None): return affinity.scale(g, k, ky or k, origin=(x, y))
def ln(pts, w=LINE, s=False): return LineString(smooth(pts) if s else pts).buffer(w / 2, 8)
def star(x, y, R, r, n=5, a=90):
    return poly([at(x, y, R if i % 2 == 0 else r, a + 180 * i / n) for i in range(2 * n)])
def ngon(x, y, r, n, a=90): return poly([at(x, y, r, a + 360 * i / n) for i in range(n)])
def leaf(x0, y0, x1, y1, w, belly=0.45):
    """A pointed leaf from one point to another, w across"""
    dx, dy = x1 - x0, y1 - y0
    px, py = -dy, dx
    L = math.hypot(dx, dy)
    px, py = px / L * w / 2, py / L * w / 2
    side = [(x0 + dx * t + s * px * math.sin(pi * t ** (math.log(.5) / math.log(belly))), y0 + dy * t
             + s * py * math.sin(pi * t ** (math.log(.5) / math.log(belly)))) for s, ts in
            ((1, np.linspace(0, 1, 24)), (-1, np.linspace(1, 0, 24)[1:-1])) for t in ts]
    return poly(side)
def drop(x, y, r, h):
    """A drop: a ball of radius r at (x, y), its point h above"""
    return circ(x, y, r).union(poly([(x, y + h)] + [at(x, y, r, a) for a in (18, 162)])).buffer(-.12 * r).buffer(.12 * r)
def crescent(x, y, r, d, k=1.0, a=0): return circ(x, y, r).difference(circ(*at(x, y, d, a), r * k))
def spiral(x, y, r0, r1, turns, a0=0, n=160):
    return [at(x, y, r0 + (r1 - r0) * i / n, a0 + 360 * turns * i / n) for i in range(n + 1)]


class Art:
    def __init__(self):
        self.g = []        # (shape, ink), painted in order; ink 0 clears
        self.led = None

    def fill(self, g, c=INK): self.g.append((g, c)); return self
    def cut(self, g, m=0): self.g.append((g.buffer(m) if m else g, 0)); return self
    def obj(self, g, c=INK, w=LINE, gap=.0):
        """An object in front: hides what's behind it, its outline inside its edge"""
        self.cut(g, gap)
        self.g.append((g.difference(g.buffer(-w, join_style=1)), c)); return self
    def solid(self, g, c=INK, gap=.22):
        """A filled shape with a dark line round it"""
        self.cut(g, gap); self.g.append((g, c)); return self
    def line(self, pts, w=LINE, c=INK, s=False): self.g.append((ln(pts, w, s), c)); return self
    def lines(self, *many, w=LINE, c=INK, s=False):
        for p in many: self.line(p, w, c, s)
        return self
    def curve(self, pts, w=LINE, c=INK): return self.line(pts, w, c, True)
    def inside(self, clip, g, c=INK): self.g.append((g.intersection(clip), c)); return self
    def rays(self, x, y, r0, r1, n, w=LINE, c=INK, a0=90, r2=None, skip=()):
        for i in range(n):
            if i in skip: continue
            a = a0 + 360 * i / n
            self.line([at(x, y, r0, a), at(x, y, (r2 or r1) if i % 2 else r1, a)], w, c)
        return self
    def ring(self, x, y, r, w=LINE, c=INK): self.g.append((circ(x, y, r + w / 2).difference(circ(x, y, r - w / 2)), c)); return self
    def dot(self, x, y, r=.28, c=INK): return self.fill(circ(x, y, r), c)
    def dots(self, pts, r=.28, c=INK):
        for p in pts: self.dot(*p, r, c)
        return self
    def spark(self, x, y, r=.8, w=.17, c=INK): return self.lines([(x - r * .7, y), (x + r * .7, y)], [(x, y - r), (x, y + r)], w=w, c=c)
    def sky(self, *pts, c=INK):
        for i, (x, y) in enumerate(pts):
            self.spark(x, y, .62, .15, c) if i % 2 == 0 else self.dot(x, y, .16, c)
        return self
    def light(self, x, y, clear=1.25):
        """Where the LED is, the space round it clear"""
        self.led = (x, y); self.cut(circ(x, y, clear)); return self
    def layers(self):
        """The two inks as shapes: bone, colour"""
        out = {INK: Polygon(), COL: Polygon()}
        for g, c in self.g:
            for k in out:
                if k != c: out[k] = out[k].difference(g)
            if c: out[c] = out[c].union(g)
        return out[INK], out[COL]
    def bounds(self):
        g = unary_union([*self.layers()] + ([circ(*self.led, .95)] if self.led else []))
        return g.bounds
