# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The pedals' paint (owner, 2026-12-22, picked from twenty samples): eleven finishes (nine worn: hammertone looked like
leather, owner, 2026-12-23: "you don't ever see leather on pedals", and crinkle was "kinda ugly", 2026-12-25), all black to charcoal, some tinted very slightly
towards the glyph's colour. A finish is maps over the pedal's face (colour, roughness, metal, height), made
from the pedal's own seed, so no two pedals wear alike. Lengths are in cm of a stompbox (100 pixels), whatever the pedal's
real size, so the grain looks the same on every one."""
import math

import numpy as np
from scipy import ndimage as nd
from scipy.spatial import cKDTree

P = 130   # map pixels a cm
LACQUER = .0003   # a `smooth` pedal's grain, instead of the powder coat's


def ss(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


class Paint:
    def __init__(self, W, L, corner, seed, shade, tint, switch, cut=False, smooth=False):
        """`shade` darkens or lightens the paint, `tint` its colour (about 1 each), `switch` is where the footswitch is; `cut`: corners cut off straight;
        `smooth`: lacquer, with no powder coat's grain"""
        self.W, self.L, self.seed, self.shade, self.tint, self.switch = W, L, seed, shade, np.array(tint, np.float32), switch
        self.smooth = smooth
        self.w, self.h = int(W * P), int(L * P)
        Z, X = np.mgrid[0:self.h, 0:self.w].astype(np.float32)
        self.X, self.Z = (X + .5) / P - W / 2, (Z + .5) / P
        qx, qz = np.abs(self.X) - (W / 2 - corner), np.abs(self.Z - L / 2) - (L / 2 - corner)
        self.edge = -(np.hypot(np.maximum(qx, 0), np.maximum(qz, 0)) + np.minimum(np.maximum(qx, qz), 0) - corner)   # cm in
        if cut: self.edge = np.minimum(-np.maximum(qx, qz) + corner, (corner - qx - qz) / 2 ** .5)
        self.height = np.zeros((self.h, self.w), np.float32)
        self.metalled = np.zeros_like(self.height)   # where the paint is off: no tint there
        self.base()

    def rng(self, k): return np.random.default_rng([self.seed, k])

    def base(self, colour=.0052, rough=.42, metal=.35, powder=.0022):
        flat = lambda v: np.full((self.h, self.w), v, np.float32)
        self.colour, self.rough, self.metal = flat(colour), flat(rough), flat(metal)
        self.height = (min(powder, LACQUER) if self.smooth else powder) * self.noise(1, .05, 2)

    def noise(self, k, size, octaves=4, stretch=(1, 1)):
        """0..1, its lumps about `size` cm"""
        out, amp = 0, 1
        for o in range(octaves):
            g = self.rng(k * 31 + o).standard_normal((self.h, self.w)).astype(np.float32)
            s = [size * P / 2 ** o * v / 2.5 for v in (stretch[1], stretch[0])]
            q = max(1, int(min(s) / 4))   # wide blurs on a smaller grid
            if q > 1:
                g = nd.gaussian_filter(self.rng(k * 31 + o).standard_normal((self.h // q + 2, self.w // q + 2)).astype(np.float32), [v / q for v in s])
                g = nd.map_coordinates(g, [(self.Z * P / q)[:, :1].repeat(self.w, 1), ((self.X + self.W / 2) * P / q)], order=1, mode="nearest")
            else: g = nd.gaussian_filter(g, s, mode="wrap")
            out = out + amp * g / g.std()
            amp *= .55
        return np.clip(.5 + out / out.std() / 5, 0, 1)

    def cells(self, k, d):
        """Distances to the nearest and second nearest of points about d apart"""
        W, L, X, Z = self.W, self.L, self.X, self.Z
        r, n = self.rng(k), int(W * L / d / d * 1.25)
        pts = np.c_[r.uniform(-W / 2 - .5, W / 2 + .5, n), r.uniform(-.5, L + .5, n)]
        q = np.c_[X[::5, ::5].ravel(), Z[::5, ::5].ravel()]
        for _ in range(2):   # evened out
            i = cKDTree(pts).query(q)[1]
            c = np.bincount(i, minlength=n)
            for a in (0, 1): pts[c > 0, a] = np.bincount(i, q[:, a], n)[c > 0] / c[c > 0]
        e = cKDTree(pts).query(np.c_[X.ravel(), Z.ravel()], k=2)[0]
        return e[:, 0].reshape(X.shape), e[:, 1].reshape(X.shape)

    def bare(self, k, colour, rough, deep):
        """Down to the metal where k is 1"""
        self.colour = self.colour * (1 - k) + colour / self.shade * k
        self.rough = self.rough * (1 - k) + rough * k
        self.metal = self.metal * (1 - k) + k
        self.height = self.height - deep * k
        self.metalled = np.maximum(self.metalled, k)

    # ---- the finishes

    def hammertone(self):
        self.base(.0095, .32, .7)
        a, b = self.cells(2, .30)
        self.height += nd.gaussian_filter(.015 * ss(-.02, .20, b - a), 4) + .004 * self.noise(3, .4, 2)

    def crinkle(self):
        self.base(.0045, .48, .2)
        self.height += .013 * (1 - np.abs(self.noise(4, .20, 2) - .5) * 5).clip(0, 1)

    def grit(self):
        self.base(.0060, .62, .1)
        g = self.rng(7).random((self.h, self.w)) > .9985
        self.height += .013 * self.noise(5, .055, 2) + .004 * self.noise(6, .2, 2)
        self.colour += .2 * nd.gaussian_filter(g.astype(np.float32), .8)

    def flake(self):
        self.base(.0045, .24, .3)
        g = (self.rng(8).random((self.h, self.w)) > .992) * self.rng(9).random((self.h, self.w))
        k = np.clip(nd.gaussian_filter(g.astype(np.float32), .75) * 6, 0, 1)
        self.colour += .16 / self.shade * k
        self.metal += (1 - self.metal) * k

    def brushed(self):
        self.base(.018, .36, .95)
        n = self.noise(10, .02, 3, (60, 1))
        self.height += .0035 * n
        self.colour *= .55 + .9 * n

    def burst(self):
        self.base(.004, .30, .4)
        d = np.hypot(self.X / (self.W * .456), (self.Z - self.L * .508) / (self.L * .459))
        self.colour = (.0215 * (1 - ss(.35, 1.12, d)) + .0016).astype(np.float32) * (.94 + .12 * self.noise(11, .03, 2))

    def smoke(self):
        """A faint haze, a quarter as light as the sample's (owner, 2026-12-22: "darker", twice)"""
        self.base(.004, .30, .4, .0011)
        a, b, n = self.noise(23, 1.4, 2) - .5, self.noise(24, 1.4, 2) - .5, self.noise(25, 1.5, 5)
        n = nd.map_coordinates(n, [np.clip((self.Z + a * 3.2) * P, 0, self.h - 1), np.clip((self.X + self.W / 2 + b * 3.2) * P, 0, self.w - 1)], order=1)
        self.colour = (.0014 + .0058 * ss(.40, .82, n)).astype(np.float32)

    def halftone(self):
        self.base(.0045, .48, .2)
        s, X, Z = .27, self.X, self.Z
        u, v = (X + Z) / math.sqrt(2) / s, (X - Z) / math.sqrt(2) / s
        d = np.hypot(u - np.round(u), v - np.round(v)) * s
        r = .125 * (1 - ss(0, self.L * .59, Z))
        k = (1 - ss(r - .012, r + .008, d)) * ss(.010, .03, r)
        self.rough = self.rough * (1 - k) + .17 * k
        self.colour *= 1 + 2.4 * k

    def edgewear(self):
        n, big = self.noise(16, .22, 5), self.noise(30, 1.8, 2)
        corner = np.exp(-np.hypot(np.abs(self.X) - self.W / 2, np.abs(self.Z - self.L / 2) - self.L / 2) / .7)
        self.bare(.9 * ss(0, .03, .01 + .42 * (n - .5) + .28 * (big - .55) + .16 * corner - (self.edge - .05) * .8), .15, .36, .004)

    def scratches(self):
        """Hairlines (owner, 2026-12-22: "a little more subtle" than the sample's)"""
        self.base(.0045, .36, .35)
        area = self.W * self.L / 83
        k = self.lines(17, int(150 * area), .3, 1.8, 1)
        self.colour += .030 * k
        self.height -= .002 * k
        self.bare(.45 * self.lines(18, max(3, int(6 * area)), .5, 1.8, 2), .10, .4, .003)

    def lines(self, k, n, short, long, wide):
        from PIL import Image, ImageDraw
        r, im = self.rng(k), Image.new("L", (self.w * 2, self.h * 2))
        d = ImageDraw.Draw(im)
        for _ in range(n):
            x, z, a, l = r.uniform(0, self.w * 2), r.uniform(0, self.h * 2), r.normal(.9, .75), r.uniform(short, long) * P * 2
            b, c, s = r.normal(0, .06) * l, math.cos(a), math.sin(a)
            d.line([(x + c * l * t - s * b * 4 * t * (1 - t), z + s * l * t + c * b * 4 * t * (1 - t)) for t in np.linspace(0, 1, 14)],
                   fill=int(r.uniform(60, 255)), width=wide)
        return np.asarray(im.resize((self.w, self.h), Image.LANCZOS), np.float32) / 255

    def stage(self):
        """Polished and worn round the footswitch (owner, 2026-12-22: "a little more subtle" than the sample's)"""
        self.base(.0050, .48, .25)
        d = np.hypot((self.X - self.switch[0]) * 1.05, self.Z - self.switch[1])
        k = 1 - ss(-.35, .45, (d - 1.6) / 2.0 - (self.noise(21, .7, 5) - .5) * .7)
        self.rough -= .15 * k
        self.colour *= 1 + .6 * k
        self.bare(.45 * ss(0, .06, .03 + .4 * (self.noise(31, .22, 5) - .5) - (d - .95) * .8), .075, .38, .002)
        self.bare(.6 * ss(0, .04, -.01 + .34 * (self.noise(22, .22, 5) - .5) - self.edge), .11, .4, .002)

    def maps(self):
        """Colour (h, w, 3), roughness, metal, height (0..1) and the height's range in cm; row 0 at the bottom"""
        z = self.height - self.height.min()
        top = max(1e-6, float(z.max()))
        return (np.clip(self.colour * self.shade, .0005, 1)[..., None] * (self.tint + (1 - self.tint) * self.metalled[..., None]), np.clip(self.rough, .08, 1), np.clip(self.metal, 0, 1), z / top, top)


FINISHES = ["hammertone", "crinkle", "grit", "flake", "brushed", "burst", "smoke", "halftone", "edgewear", "scratches", "stage"]
