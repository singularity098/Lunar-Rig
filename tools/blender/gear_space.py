# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Mockups of amp heads and cabinets that belong with the pedals and the logo (owner, 2026-12-23: the amps don't "match the
subdued but definitely there kind of outer space and futuristic theme"). Not in the plugin: pictures for the owner to pick from.

    python3 tools/blender/gear_space.py render OUTDIR [--only NAME ...] [--stack] [--first] [--samples N] [--px N]
    python3 tools/blender/gear_space.py sheet OUTDIR PICTURE NAME ... [--stack] [--cols N] [--cell W H]

No tolex, piping, chrome corners, leather handles or script badges. A head is a plain dark enclosure with one idea out of
space, lit in one colour, as a pedal has its glyph; its cabinet has the same idea in dark metal, unlit (owner, 2026-12-22:
no highlight colours on cabinets). Built from gear_studio.py's parts, light and camera; what's lit gets a bloom afterwards.
Units: cm, the front facing -y.
"""
import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402

import gear_lineup as gl  # noqa: E402
import gear_studio as gs  # noqa: E402
import render_amp as ra  # noqa: E402
from mathutils import Matrix, Vector  # noqa: E402

hx, pi, TAU = ra.hex_rgb, math.pi, 2 * math.pi
NAMES = ("GAIN", "BASS", "MIDDLE", "TREBLE", "VOLUME")
VALUES = (.62, .5, .42, .66, .55)
CAB_W, CAB_H, CAB_D = 73.0, 70.0, 34.0
SPK = 14.6                                # a 12" speaker's radius
AT = [(sx * 17.0, sz * 16.4) for sz in (1, -1) for sx in (-1, 1)]    # the four of them, from the front's middle


# ---- shapes ---------------------------------------------------------------------------------------------------------


def outline(hw, hh, r, cut, arc=10, side=10):
    """gs.rrect(), or with its corners cut straight"""
    pts = gs.rrect(hw, hh, r, arc, side)
    if not cut: return pts
    n = len(pts) // 4
    for k in range(4):
        a, b = pts[k * n], pts[k * n + arc]
        for i in range(arc + 1): pts[k * n + i] = (a[0] + (b[0] - a[0]) * i / arc, a[1] + (b[1] - a[1]) * i / arc)
    return pts


def enclosure(W, D, H, z0, r, mat, frame=1.2, recess=2.0, cut=False, edge=.5, lip=.12, r_in=None):
    """A box with corners of radius r (or cut off), its front opened inside a thin frame: the opening's width, height, middle z"""
    F, B, zc = -D / 2, D / 2, z0 + H / 2
    slope = 2 - math.sqrt(2) if cut else 1      # how a corner shrinks as its outline moves in
    r_in = max(r - frame * slope, .15) if r_in is None else r_in
    def lp(i, y): return [(x, y, zc + z) for x, z in outline(W / 2 - i, H / 2 - i, max(r - i * slope, .05), cut)]
    def ip(g, y): return [(x, y, zc + z) for x, z in outline(W / 2 - frame + g, H / 2 - frame + g, r_in + g * slope, cut)]
    q = [i / 6 * pi / 2 for i in range(7)]
    loops = [lp(edge * (1 - math.sin(a)), B - edge * (1 - math.cos(a))) for a in q] + [lp(edge * (1 - math.cos(a)), F + edge * (1 - math.sin(a))) for a in q]
    loops += [ip(lip * (1 - math.sin(a)), F + lip * (1 - math.cos(a))) for a in q] + [ip(0, F + recess)]
    gs.bridge("enclosure", loops, mat, auto=40)
    return W - 2 * frame, H - 2 * frame, zc


def slab(w, h, r, y0, y1, cx, cz, mat, cut=False, edge=.08):
    """gs.plate(), with corners cut if asked"""
    sl = 2 - math.sqrt(2) if cut else 1
    loops = [[(cx + x, y0, cz + z) for x, z in outline(w / 2, h / 2, r, cut, side=1)]]
    for i in range(5):
        a = i / 4 * pi / 2
        k = edge * (1 - math.cos(a))
        loops.append([(cx + x, y1 + edge * (1 - math.sin(a)), cz + z) for x, z in outline(w / 2 - k, h / 2 - k, max(r - k * sl, .01), cut, side=1)])
    return gs.bridge("slab", loops, mat, auto=40)


def grid(xs, zs, y, mat, glow=None, smooth=True, keep=None):
    """A sheet over xs by zs at depth y[j, i], with what it glows; keep: which cells"""
    nx, nz = len(xs), len(zs)
    X, Z = np.meshgrid(xs, zs)
    v = np.stack([X, np.broadcast_to(y, X.shape), Z], -1).reshape(-1, 3)
    i, j = np.meshgrid(np.arange(nx - 1), np.arange(nz - 1))
    a = (j * nx + i).ravel()
    if keep is not None: a = a[keep[:-1, :-1].ravel()]
    f = np.stack([a, a + 1, a + nx + 1, a + nx], -1)
    return raw(v, f, mat, None if glow is None else glow.ravel(), smooth)


def raw(v, f, mat, glow=None, smooth=False):
    """A mesh straight from arrays (all faces with as many corners), `glow` a value a vertex"""
    f = np.asarray(f)
    me = bpy.data.meshes.new("raw")
    me.vertices.add(len(v)); me.vertices.foreach_set("co", np.asarray(v, np.float32).ravel())
    me.loops.add(f.size); me.loops.foreach_set("vertex_index", f.astype(np.int32).ravel())
    me.polygons.add(len(f)); me.polygons.foreach_set("loop_start", np.arange(0, f.size, f.shape[1], dtype=np.int32))
    me.update(calc_edges=True)
    me.validate()
    if smooth: me.polygons.foreach_set("use_smooth", [True] * len(me.polygons))
    if glow is not None: me.attributes.new("g", "FLOAT", "POINT").data.foreach_set("value", np.asarray(glow, np.float32))
    me.materials.append(mat)
    ob = bpy.data.objects.new("raw", me)
    bpy.context.collection.objects.link(ob)
    return ob


def ribbon(pts, w, y, mat, glow=1.0):
    """A flat line along (x, z) points: width and glow one value or one a point"""
    p = np.asarray(pts, float)
    n = len(p)
    d = np.gradient(p, axis=0)
    d /= np.maximum(np.hypot(d[:, 0], d[:, 1]), 1e-9)[:, None]
    off = np.stack([-d[:, 1], d[:, 0]], -1) * (np.broadcast_to(w, n) / 2)[:, None]
    q = np.concatenate([p + off, p - off])
    a = np.arange(n - 1)
    return raw(np.stack([q[:, 0], np.full(2 * n, y), q[:, 1]], -1), np.stack([a, a + 1, a + n + 1, a + n], -1), mat, np.tile(np.broadcast_to(glow, n), 2))


def discs(cx, cz, r, y, mat, glow=None, n=14):
    """Many small discs in one mesh"""
    cx, cz, r = (np.asarray(v, float) for v in (cx, cz, np.broadcast_to(r, np.shape(cx))))
    a = np.arange(n) / n * TAU
    v = np.stack([cx[:, None] + r[:, None] * np.cos(a), np.full((len(cx), n), y), cz[:, None] + r[:, None] * np.sin(a)], -1).reshape(-1, 3)
    return raw(v, np.arange(len(cx) * n).reshape(-1, n), mat, None if glow is None else np.repeat(glow, n))


def rod(pts, rad, mat): rods([pts], rad, mat)


def rods(lines, rad, mat):
    """Round wires, each along its (x, y, z) points, in one object"""
    cu = bpy.data.curves.new("rod", "CURVE")
    cu.dimensions, cu.bevel_depth, cu.bevel_resolution, cu.use_fill_caps = "3D", rad, 3, True
    for pts in lines:
        s = cu.splines.new("POLY")
        s.points.add(len(pts) - 1)
        s.points.foreach_set("co", np.column_stack([np.asarray(pts, float), np.ones(len(pts))]).ravel())
        s.use_smooth = True
    cu.materials.append(mat)
    ob = bpy.data.objects.new("rod", cu)
    bpy.context.collection.objects.link(ob)


def arc(x, z, r, a0, a1, n=120):
    """Points on a circle, by the clock: degrees from the top, clockwise"""
    t = np.radians(np.linspace(a0, a1, n))
    return np.stack([x + r * np.sin(t), z + r * np.cos(t)], -1)


def crater(X, Z, x, z, r, depth, rim):
    """A crater's height: a flat floor, steep walls, a sharp rim that falls away outside"""
    d = np.hypot(X - x, Z - z) / r
    return np.where(d < 1, -(depth + rim) * (1 - np.clip((d - .52) / .48, 0, 1) ** 1.7) + rim, rim * np.exp(-(d - 1) / .22))


def ground(X, Z, seed, n, small, big, rough=.10, avoid=()):
    """Moonland: craters of every size over each other, the small ones many, on slow swells; avoid (x, z, r): kept clear"""
    rng = np.random.default_rng(seed)
    x0, x1, z0, z1 = X.min(), X.max(), Z.min(), Z.max()
    h = np.zeros(X.shape)
    for _ in range(18):
        kx, kz, ph = rng.normal(0, .22), rng.normal(0, .22), rng.uniform(0, TAU)
        h += rough * np.sin(kx * X + kz * Z + ph)
    for r in np.sort(small * (big / small) ** (rng.random(n) ** 2.6))[::-1]:
        x, z = rng.uniform(x0, x1), rng.uniform(z0, z1)
        if any(math.hypot(x - a, z - b) < c + r * .8 for a, b, c in avoid): continue
        i0, i1 = np.searchsorted(X[0], (x - 2 * r, x + 2 * r)); j0, j1 = np.searchsorted(Z[:, 0], (z - 2 * r, z + 2 * r))
        q = np.s_[j0:j1, i0:i1]
        d = np.hypot(X[q] - x, Z[q] - z) / r
        h[q] = h[q] * np.clip((d - .9) / .5, .12, 1) + crater(X[q], Z[q], x, z, r, .22 * r ** .8, .075 * r ** .8)
    return h


# ---- a piece of gear ------------------------------------------------------------------------------------------------


class Rig(gs.Bench):
    def __init__(self, colour, tex, cache, channel="30e060"):
        super().__init__(tex, cache)
        p = ra.principled
        self.light, self.raking, self.channel = hx(colour), 1.0, channel
        self.thin, self.med = ra.jost(cache, 330), ra.jost(cache, 500)
        self.coat = self.grain("coat", (.0062, .0064, .0072), .46, .10)          # the enclosures' powder coat
        self.char = self.grain("char", (.0125, .0128, .0142), .50, .10)           # ... a shade up: charcoal
        self.face = p("face", (.0022, .0023, .0027), roughness=.40)
        ra.bsdf(self.face).inputs["Specular IOR Level"].default_value = .26
        self.cap = p("cap", (.030, .031, .035), metallic=1.0, roughness=.34)
        self.deep = p("deep", (.0016, .0016, .002), roughness=.7)
        self.plate = gs.brushed(tex, "2a2b2f", .38, vary=.10)
        self.fin = p("fin", (.05, .052, .057), metallic=1.0, roughness=.34)
        self.edge = p("edge", (.34, .35, .38), metallic=1.0, roughness=.24)
        self.trim = p("trim", (.16, .165, .18), metallic=1.0, roughness=.3)
        self.ink = p("ink", hx("b9b8b2"), roughness=.5)
        self.dim = p("dim", hx("6d6f75"), roughness=.5)
        self.lit, self.soft, self.hot = self.glow(1.25), self.glow(.4), self.glow(2.3, white=.55)

    def grain(self, name, col, rough, bump):
        m = ra.principled(name, col, roughness=rough)
        nt = m.node_tree
        ra.bsdf(m).inputs["Specular IOR Level"].default_value = .32
        c, n = nt.nodes.new("ShaderNodeTexCoord"), nt.nodes.new("ShaderNodeTexNoise")
        n.inputs["Scale"].default_value, n.inputs["Detail"].default_value = 9.0, 5
        nt.links.new(c.outputs["Object"], n.inputs["Vector"])
        ra.bump_from(m, n.outputs[0], bump, .05)
        return m

    def glow(self, strength, white=0.0, vary=False, unlit=None):
        """What's lit; vary: times the mesh's own `g`"""
        c = [v + (1 - v) * white for v in self.light]
        m = ra.principled("lit", unlit or [.01 + .06 * v for v in c], roughness=.7 if unlit else .45)
        b, nt = ra.bsdf(m), m.node_tree
        b.inputs["Emission Color"].default_value, b.inputs["Emission Strength"].default_value = (*c, 1), strength
        if vary:
            a = nt.nodes.new("ShaderNodeAttribute")
            a.attribute_name = "g"
            nt.links.new(gs.math_node(nt, "MULTIPLY", a.outputs["Fac"], strength), b.inputs["Emission Strength"])
        return m

    # ---- what every head has

    def dial(self, i, x, z, y, r=1.75, style="flat", label=True, below=False, name=None):
        """A knob with its lit line, the dots round it lit up to the value, and its name"""
        v, m = VALUES[i], self.m
        if style == "collar":
            gs.lathe("collar", [(r * 1.06, 0), (r * 1.06, .3), (r * 1.0, .34)], x, y, z, self.lit)
            gs.lathe("dial", [(r, .1), (r, 1.25), (r * .93, 1.42), (r * .3, 1.45)], x, y, z, m.satin)
            top = 1.45
        elif style == "knurl":
            gs.lathe("dial", [(r, .05), (r, 1.5), (r * .93, 1.62)], x, y, z, m.gunmetal, flute=(44, .06, .2, 1.4), auto=40)
            gs.lathe("dial_edge", [(r * .95, 1.58), (r * .87, 1.72)], x, y, z, m.nickel, cap1=False)
            gs.lathe("dial_top", [(r * .87, 1.7), (r * .86, 1.72)], x, y, z, m.satin)
            top = 1.72
        elif style == "dome":
            gs.lathe("dial", [(r, .05), (r * .98, .5)] + [(r * .96 * math.cos(a), .5 + .75 * math.sin(a)) for a in np.linspace(.15, 1.45, 8)], x, y, z, m.satin, auto=60)
            top = 1.27
        else:        # flat: a wide low disc, its edge catching the light
            gs.lathe("dial", [(r, .05), (r, .95)], x, y, z, m.black)
            gs.lathe("dial_edge", [(r, .92), (r * .95, 1.04)], x, y, z, m.steel, cap1=False)
            gs.lathe("dial_top", [(r * .95, 1.03), (r * .1, 1.05)], x, y, z, self.cap)
            top = 1.06
        a = -135 + 270 * v
        ribbon([arc(x, z, r * q, a, a, 1)[0] for q in (.32, .60, .88)], .17, y - top - .03, self.hot)
        for k in range(11):
            t = -135 + 27 * k
            dx, dz = arc(x, z, r * 1.36, t, t, 1)[0]
            discs([dx], [dz], .085, y - .012, self.lit if k <= v * 10 + .01 else self.dim)
        if label: ra.text(name or NAMES[i], self.med, .92, x, y - .01, z + (-1 if below else 1) * (r + 1.62), self.ink, spacing=1.22)

    def led(self, x, z, y, r=.42, label=True):
        """The channel light, in the colour the model's file names (owner, 2026-12-23): "green", "red", "amber", "blue"..."""
        gs.lathe("led_bezel", [(r * 1.75, 0), (r * 1.75, .14), (r * 1.55, .26), (r * 1.12, .26), (r * 1.05, .05)], x, y, z, self.m.nickel, cap1=False)
        c = hx(self.channel)
        m = ra.principled("led", [.02 + .3 * v for v in c], roughness=.12, coat=.6)
        ra.bsdf(m).inputs["Emission Color"].default_value, ra.bsdf(m).inputs["Emission Strength"].default_value = (*c, 1), 1.0
        gs.lathe("led", [(r * 1.05 * math.cos(a), .12 + .42 * math.sin(a)) for a in np.linspace(0, 1.5, 10)], x, y, z, m)
        if label: ra.text("CHANNEL", self.med, .72, x, y - .01, z + 2.4, self.ink, spacing=1.2)

    def power(self, x, z, y, r=.95, label=True, led=(-4.9, 0)):
        """A push button in a lit ring: the lamp and the switch in one; the channel light beside it"""
        if led: self.led(x + led[0], z + led[1], y, label=label)
        gs.lathe("bezel", [(r * 1.42, 0), (r * 1.42, .16), (r * 1.32, .26), (r * 1.22, .26)], x, y, z, self.m.nickel, cap1=False)
        gs.lathe("ring", [(r * 1.24, .16), (r * 1.02, .2)], x, y, z, self.lit)
        gs.lathe("button", [(r, .1), (r, .5), (r * .9, .6), (r * .1, .56)], x, y, z, self.cap)
        if label: ra.text("POWER", self.med, .72, x, y - .01, z + r * 1.42 + 1.05, self.ink, spacing=1.2)

    def input(self, x, z, y, label=True):
        gs.jack(x, y, z, self.m, self.m.nickel)
        if label: ra.text("INPUT", self.med, .72, x, y - .01, z + 2.05, self.ink, spacing=1.2)

    def name(self, body, x, z, y, size=1.4, align="LEFT", spacing=1.7, mat=None):
        return ra.text(body, self.thin, size, x, y - .02, z, mat or self.ink, align=align, spacing=spacing, extrude=.02)

    def rake(self, x, y, z, tx, tz, k=1.0):
        """A light nearly along the front"""
        ld = bpy.data.lights.new("rake", "AREA")
        ld.energy, ld.size = 30000 * k * self.raking, 9
        ob = bpy.data.objects.new("rake", ld)
        ob.location = (x, y, z)
        ob.rotation_euler = (Vector((tx, y + 9, tz)) - ob.location).to_track_quat("-Z", "Y").to_euler()
        bpy.context.collection.objects.link(ob)

    def feet(self, W, D, z0, r=2.1):
        for sx in (-1, 1):
            for y in (-D / 2 + 4, D / 2 - 4):
                n = 40
                gs.bridge("foot", [[(sx * (W / 2 - 8) + q * math.cos(TAU * i / n), y + q * math.sin(TAU * i / n), z) for i in range(n)]
                                   for q, z in ((r, z0), (r, z0 - .5), (r * .85, z0 - .55), (r * .85, z0 - 1.4))], self.m.gunmetal, auto=40)

    def drivers(self, zc, y, r=SPK):
        """The speakers behind a front: dark, their edges and dust caps just seen"""
        for m, v in ((self.m.cone, .012), (self.m.gasket, .022)): ra.bsdf(m).inputs["Base Color"].default_value = (v, v, v * 1.05, 1)
        for x, z in AT: gs.speaker(x, y, zc + z, r, self.m)

    def moon(self, mx, zc, y, s=1.0):
        """The logo's: a dark moon, its sliver, the meteor and its flash"""
        R, n = 8.7, 520      # drawn at this size, then scaled by s
        xs = np.linspace(-R, R, n)
        X, Z = np.meshgrid(xs, xs)
        rr = np.hypot(X, Z)
        h = np.sqrt(np.clip(1 - (rr / R) ** 2, 0, 1)) * 2.3 + ground(X, Z, 12, 130, .16, 2.3, .015) * .8 * np.clip((R - rr) / 1.6, 0, 1)
        # the sliver: a lit disc behind the moon, a little to the lower left
        k = .62
        gs.lathe("sliver", [((R + .02) * s, 0), ((R + .02) * s, .16 * s)], mx - k * .72 * s, y, zc - k * .72 * s, self.glow(1.9))
        t = np.linspace(0, 1, 90)
        # the moon: polar, so its rim is round
        a, q = np.linspace(0, TAU, 361), np.linspace(0, 1, 260) ** .8
        A, Q = np.meshgrid(a, q)
        px, pz = Q * R * np.sin(A), Q * R * np.cos(A)
        from scipy.ndimage import map_coordinates
        hh = map_coordinates(h, [(pz + R) / (2 * R) * (n - 1), (px + R) / (2 * R) * (n - 1)], order=1)
        hh[-1] = 0
        v = np.stack([mx + s * px, y - s * (.2 + hh), zc + s * pz], -1).reshape(-1, 3)
        i, j = np.meshgrid(np.arange(360), np.arange(259))
        c = (j * 361 + i).ravel()
        raw(v, np.stack([c, c + 1, c + 362, c + 361], -1), self.grain("moon", (.017, .0172, .020), .62, .12), smooth=True)
        # the meteor at the value: 45 degrees, as the logo has it, its tail past the rim
        d = np.array([math.sin(pi / 4), math.cos(pi / 4)])
        tail, tip = 13.2 * s, 5.3 * s
        p = np.array([mx, zc]) + d * (tail + (tip - tail) * t)[:, None]
        ym = y - 2.75 * s
        ribbon(p, s * (.03 + .52 * t ** 1.5), ym, self.glow(3.2, .75, True), .12 + .88 * t ** 1.3)
        hit = np.array([mx, zc]) + d * tip
        discs([hit[0]], [hit[1]], .34 * s, ym - .01, self.glow(4, .85), n=30)
        for g, l in ((-62, 1.7), (-38, 2.5), (-20, 1.9), (21, 2.0), (40, 2.6), (64, 1.6)):
            e = arc(hit[0], hit[1], 1, 45 + g, 45 + g, 1)[0] - hit
            ribbon([hit + e * q for q in np.linspace(.65 * s, l * s, 12)], s * np.linspace(.13, .02, 12), ym - .005, self.glow(2.0, .35, True), np.linspace(1, .15, 12))
        ld = bpy.data.lights.new("strike", "POINT")
        ld.energy, ld.color, ld.shadow_soft_size = 1500 * s * s, self.light, .3 * s
        ob = bpy.data.objects.new("strike", ld)
        ob.location = (hit[0], ym - 1.3 * s, hit[1])
        bpy.context.collection.objects.link(ob)
        self.keep_on = [ob]

    def blackhole(self, cz, y, R, discs_):
        """Its light bent over it, its disc edge on"""
        fine = self.glow(1.5, .03, True)
        t = np.linspace(0, TAU, 500)
        for k in range(7):      # the light bent over it and under it
            r = R * (1.12 + .072 * k)
            top = np.clip(np.cos(t), 0, 1) ** .6
            ribbon(np.stack([r * np.sin(t), cz + r * np.cos(t) * (1 + .012 * k)], -1), .023 * R, y - .012, fine, (.95 * top + .10 * (1 - top)) * (.95 - .105 * k))
        ribbon(arc(0, cz, R * 1.035, 0, 360, 400), .037 * R, y - .014, self.glow(2.6, .5), 1)
        ball = [(R * math.cos(a), 1.9 * R / 4.3 * math.sin(a)) for a in np.linspace(0, 1.5, 16)]
        gs.lathe("hole", ball, 0, y, cz, ra.principled("void", (.0008, .0008, .001), roughness=.16), n=128)
        for k in range(discs_):     # the disc, before it
            a = R * (1.55 + .56 * k)
            x = np.linspace(-a, a, 420)
            u = np.sqrt(np.clip(1 - (x / a) ** 2, 0, 1))
            near = y - 1.95 * R / 4.3 * np.sqrt(np.clip(1 - (x / (R * 1.02)) ** 2, 0, 1)) - .03 - .004 * k
            g = (.25 + .75 * np.exp(-((x + .7 * R) / (3 * R)) ** 2)) * (1 - .79 / discs_ * k) * np.clip(u * 2.4, 0, 1)
            for s in (-1, 1):
                z = cz - .058 * R + s * (.03 + .029 * R * k) * u ** .8 * (1 + .25 * (s < 0))
                w = .02 * R
                v = np.concatenate([np.stack([x, near, z + w / 2], -1), np.stack([x, near, z - w / 2], -1)])
                i = np.arange(419)
                raw(v, np.stack([i, i + 1, i + 421, i + 420], -1), fine, np.tile(g, 2))

    # ---- the heads: what fills a head's front. (z0: its underside)

    def umbra(self, z0):
        """The logo: the moon is the volume, the meteor its pointer"""
        W, D, H = 72, 26, 25
        ow, oh, zc = enclosure(W, D, H, z0, 5.0, self.coat, frame=.9, recess=2)
        y = -D / 2 + .55
        slab(ow - .1, oh - .1, 4.05, y + 1, y, 0, zc, self.face)
        R, mx = 8.7, W / 2 - 13.4
        self.moon(mx, zc, y)
        x0 = -W / 2 + 5.2
        self.name("UMBRA", x0 - .1, zc + oh / 2 - 3.2, y)
        self.input(x0 + .7, zc - 3.6, y)
        for i in range(4): self.dial(i, x0 + 9.2 + i * 7.6, zc - 3.6, y, 1.85)
        self.power(mx - R - 4.2, zc + 5.6, y, .85, label=False, led=(-3.6, 0))
        ra.text("VOLUME", self.med, .92, mx - R - 2.1, y - .01, zc - R + .6, self.ink, align="CENTER", spacing=1.22)
        return W, D, H

    def horizon(self, z0):
        """A planet's edge from orbit: air lit along it, stars over it, the knobs in line with it"""
        W, D, H = 72, 26, 24
        ow, oh, zc = enclosure(W, D, H, z0, 3.4, self.coat, frame=1.0, recess=4, cut=True)
        F = -D / 2
        sky, y = F + 2.6, F + .75
        slab(ow, oh, 2.8, sky + .4, sky, 0, zc, self.deep, cut=True)
        R, top = 82.0, zc + 3.6
        def limb(x, up=0): return top - R + np.sqrt((R + up) ** 2 - x ** 2)
        xs = np.linspace(-ow / 2 + .02, ow / 2 - .02, 400)
        fall = np.exp(-(np.abs(xs + 7) / 21) ** 2.2)
        ups = np.linspace(-.3, 7.5, 60)
        X, U = np.meshgrid(xs, ups)
        Z = limb(X, U)
        ok = Z < zc + oh / 2 - .1
        v = np.stack([X, np.full(X.shape, sky - .05), Z], -1).reshape(-1, 3)
        i, j = np.meshgrid(np.arange(399), np.arange(59))
        c = (j * 400 + i)[ok[1:, 1:]].ravel()
        u = np.clip(U, 0, None)
        raw(v, np.stack([c, c + 1, c + 401, c + 400], -1), self.glow(1.0, 0, True, (.0016, .0016, .002)), ((.55 * np.exp(-u / .42) + .085 * np.exp(-u / 1.5)) * np.clip(1 - u / 7.4, 0, 1) ** 1.5 * (.03 + .97 * fall)).ravel(), True)
        rng = np.random.default_rng(4)
        sx, sz = rng.uniform(-ow / 2 + 1, ow / 2 - 1, 260), rng.uniform(zc - 2, zc + oh / 2 - .5, 260)
        ok = (sz > limb(sx) + 1.4)
        discs(sx[ok], sz[ok], .035 + .07 * rng.random(ok.sum()) ** 5, sky - .06, self.glow(1.6, .8, True), .15 + .85 * rng.random(ok.sum()) ** 2, 10)
        # the planet, standing out from the sky, its edge the brightest line
        x = np.linspace(-ow / 2 + .02, ow / 2 - .02, 200)
        bottom = zc - oh / 2 + .02
        lo = np.maximum(bottom, bottom + np.abs(x) - (ow / 2 - 2.8))
        v = np.concatenate([np.stack([x, np.full(200, q), z], -1) for q, z in ((sky, limb(x)), (y + .12, limb(x)), (y, limb(x) - .12), (y, lo))])
        a = np.concatenate([np.arange(199) + k * 200 for k in range(3)])
        raw(v, np.stack([a, a + 1, a + 201, a + 200], -1), self.char)
        f = np.exp(-(np.abs(x + 7) / 19) ** 2.2)
        ribbon(np.stack([x, limb(x) + .02], -1), .07 + .22 * f, y - .02, self.glow(3.0, .5, True), .05 + .95 * f)
        self.name("HORIZON", -ow / 2 + 5.6, bottom + 1.5, y)
        for i, kx in enumerate(np.linspace(-19.6, 19.6, 5)): self.dial(i, kx, limb(kx) - 5.6, y, 1.9, below=True)
        self.input(-29.0, limb(-29.0) - 5.0, y, False); self.power(29.0, limb(29.0) - 5.0, y, .95, False)
        return W, D, H

    def ridges(self, w, z0, z1, n, y, step, height, mat, line, width, glow=None, floor=None):
        """Lines one before another, each hiding what's behind it"""
        x = np.linspace(-w / 2, w / 2, 520)
        for i in range(n):
            t = i / (n - 1)
            z = z1 + (z0 - z1) * t
            zz = z + height(x, z, i)
            yy = y - step * i
            raw(np.concatenate([np.stack([x, np.full(520, yy), zz], -1), np.stack([x, np.full(520, yy), np.full(520, z0 - .8 if floor is None else floor)], -1)]),
                np.stack([np.arange(519), np.arange(1, 520), np.arange(521, 1040), np.arange(520, 1039)], -1), mat)
            ribbon(np.stack([x, zz], -1), width, yy - .015, line, 1.0 if glow is None else glow(x, zz - z, i))

    def pulsar(self, z0):
        """The first pulsar's pulses, one over another"""
        W, D, H = 70, 26, 27
        ow, oh, zc = enclosure(W, D, H, z0, 1.6, self.coat, frame=1.0, recess=4.6)
        F, top, bot = -D / 2, zc + oh / 2, zc - oh / 2
        slab(ow, oh, .6, F + 4.6, F + 4.4, 0, zc, self.deep)
        ph = 9.4
        y = F + .8
        rng = np.random.default_rng(1919)
        def pulse(x, z, i):
            env = np.exp(-(np.abs(x) / 11.5) ** 3.2)
            h = sum(rng.uniform(.25, 1) ** 1.6 * np.exp(-((x - rng.uniform(-9.5, 9.5)) / rng.uniform(.5, 1.5)) ** 2) for _ in range(9))
            return 2.0 * env * h * (.72 + .28 * rng.random()) + .035 * np.convolve(rng.standard_normal(560), np.ones(9) / 3, "same")[20:540]
        self.ridges(ow - .3, bot + ph + .9, top - 3.6, 15, F + 3.9, .17, pulse, self.deep, self.glow(1.5, .1, True), .105,
                    lambda x, h, i: (.10 + .9 * np.clip(h / 1.3, 0, 1) ** .7) * np.clip((ow / 2 - np.abs(x)) / 9, .12, 1), floor=bot + ph - .4)
        slab(ow - .1, ph, .4, F + 3, y, 0, bot + ph / 2 + .05, self.coat)
        kz = bot + 3.9
        self.name("PULSAR", -ow / 2 + 2.4, bot + 1.9, y)
        self.input(-26.5, kz + .3, y)
        for i in range(5): self.dial(i, -16.4 + i * 8.2, kz, y, 1.85, "dome")
        self.power(26.5, kz + .3, y, .9)
        return W, D, H

    def bolts(self, pts, y, r=.36):
        for k, (x, z) in enumerate(pts):
            gs.lathe("bolt", [(r, 0), (r, r * .5), (r * .85, r * .65)], x, y, z, self.fin, n=24, auto=30)
            gs.lathe("bolt_hex", [(r * .5, r * .66), (r * .5, r * .67)], x, y, z, self.m.hole, n=6)

    def valve(self, x, y, z, h=8.6, r=1.75):
        """A power valve, seen through its window: glass, plates, the heater's glow"""
        n = 40
        self.anode = getattr(self, "anode", None) or ra.principled("anode", (.16, .155, .15), metallic=1.0, roughness=.42)
        glass = bpy.data.materials.new("glass")      # thin: clear, but for what its edges reflect
        glass.use_nodes = True
        nt = glass.node_tree
        clear, shine, mix, face = (nt.nodes.new("ShaderNode" + k) for k in ("BsdfTransparent", "BsdfGlossy", "MixShader", "LayerWeight"))
        shine.inputs["Roughness"].default_value, face.inputs["Blend"].default_value = .06, .22
        for q, i in ((face.outputs["Fresnel"], 0), (clear.outputs[0], 1), (shine.outputs[0], 2)): nt.links.new(q, mix.inputs[i])
        nt.links.new(mix.outputs[0], nt.nodes["Material Output"].inputs["Surface"])
        ring = lambda q, zz: [(x + q * math.cos(TAU * i / n), y + q * math.sin(TAU * i / n), zz) for i in range(n)]
        gs.bridge("glass", [ring(r * .8, z + .6), ring(r, z + 1.6), ring(r, z + h - 1.9)] + [ring(r * math.cos(a), z + h - 1.9 + 1.7 * math.sin(a)) for a in np.linspace(.2, 1.5, 8)], glass)
        gs.bridge("base", [ring(r * 1.05, z - .6), ring(r * 1.05, z + 1.0), ring(r * .9, z + 1.15)], self.m.black, auto=40)
        for s in (-1, 1): gs.plate("anode", .98, h - 4.6, .22, y + .3, y - .7, x + s * .60, z + 1.6 + (h - 4.0) / 2, self.anode, .12)
        gs.plate("getter", 1.7, .16, .05, y + .4, y - .4, x, z + h - 2.2, self.edge, .03)
        rod([(x, y - .45, z + 1.2), (x, y - .45, z + h - 2.6)], .13, self.glow(2.4, .05))
        ld = bpy.data.lights.new("heater", "POINT")
        ld.energy, ld.color, ld.shadow_soft_size = 420, self.light, .3
        ob = bpy.data.objects.new("heater", ld)
        ob.location = (x, y - .9, z + 1.5)
        bpy.context.collection.objects.link(ob)
        self.keep_on = getattr(self, "keep_on", []) + [ob]

    def lander(self, z0):
        """A spacecraft's hull: bolted plates, a port with the power valves alight behind it, grab rails"""
        W, D, H = 72, 28, 28
        ow, oh, zc = enclosure(W, D, H, z0, 4.2, self.char, frame=.8, recess=9, cut=True)
        F, top, bot = -D / 2, zc + oh / 2, zc - oh / 2
        y = F + .5
        seam = .16
        ph = 9.6
        ww, wh = 34.0, oh - ph - 3.2
        wz = top - wh / 2 - 1.5
        slab(ow, oh, 3.7, F + 8.8, F + 8.6, 0, zc, self.deep, cut=True)
        # plates: the control plate, one each side of the port, thin ones over and under it, a gap between them all
        slab(ow - .1, ph, 3.6, F + 3, y, 0, bot + ph / 2 + .05, self.coat, cut=True)
        sw = (ow - ww) / 2 - 1.5
        uh = oh - ph - seam
        for s in (-1, 1):
            cx = s * (ow / 2 - sw / 2 - .05)
            slab(sw, uh, 3.4, F + 3, y, cx, top - uh / 2 - .05, self.coat, cut=True)
            for k in range(7): slab(sw - 7.0, .5, .25, y + .1, y - .03, cx - s * .2, top - 3.7 - k * 1.25, self.m.hole, edge=.02)
            self.bolts([(cx + a * (sw / 2 - 1.15), top - uh / 2 + b * (uh / 2 - (3.6 if a * s > 0 else 1.15))) for a in (-1, 1) for b in (-1, 1)], y)
        # the port: a thick frame with bolts all round
        fw, fh = ww + 2.8, wh + 2.9
        gs.bridge("port", [[(x, q, wz + z) for x, z in outline(a, b, c, False)] for a, b, c, q in (
            (fw / 2, fh / 2, 3.2, F + 3), (fw / 2, fh / 2, 3.2, y - .1), (fw / 2 - .15, fh / 2 - .15, 3.05, y - .25), (ww / 2, wh / 2, 2.1, y - .25), (ww / 2 - .2, wh / 2 - .2, 1.9, y - .05), (ww / 2 - .2, wh / 2 - .2, 1.9, F + 4))],
            self.fin, False, False, auto=30)
        self.bolts([(sx * a, wz + sz * (fh / 2 - .74)) for a in (4.5, 11.5) for sx in (-1, 1) for sz in (-1, 1)] + [(sx * (fw / 2 - .72), wz) for sx in (-1, 1)], y - .24, .3)
        for i in range(6): self.valve(-13.25 + i * 5.3, F + 5.6, wz - wh / 2 + .2, wh + .4)
        kz = bot + 4.1
        self.input(-ow / 2 + 13.6, kz, y); self.power(ow / 2 - 13.6, kz, y, .9)
        self.name("LANDER", -ow / 2 + 4.2, bot + 2.1, y)
        for k in range(3): slab(1.9, .36, .1, y + .02, y - .012, ow / 2 - 5.2, kz + .7 - .7 * k, self.lit if k < 2 else self.dim, edge=.01)
        for i in range(5): self.dial(i, -15.2 + i * 7.6, kz, y, 1.8, "knurl")
        for s in (-1, 1):    # the rails
            x = s * (W / 2 + 1.7)
            a = np.linspace(0, pi / 2, 10)
            up = [(s * (W / 2 - .6), zc + 8)] + [(x - s * 1.2 * (1 - math.sin(q)), zc + 8 - 1.2 * (1 - math.cos(q))) for q in a]
            rod([(q, F + 5, z) for q, z in up + [(q, 2 * zc - z) for q, z in up[::-1]]], .55, self.fin)
        return W, D, H

    def orrery(self, z0):
        """Orbits round the power button; each knob is a planet on its own"""
        W, D, H = 72, 26, 24
        ow, oh, zc = enclosure(W, D, H, z0, 2.2, self.coat, frame=1.1, recess=2)
        y = -D / 2 + .7
        slab(ow - .1, oh - .1, 1.0, y + 1, y, 0, zc, self.face)
        sx, sz = -ow / 2 + 9.5, zc - 1.0
        hw, z1, z2 = ow / 2 - .5, zc - oh / 2 + .5, zc + oh / 2 - .5
        dim, bright = self.glow(.6, 0, True), self.glow(1.5, .15, True)
        spots = []
        for i, (r, clock) in enumerate(((11.0, 70), (19.6, 102), (28.2, 82), (36.8, 97.5), (45.4, 86))):
            p = arc(sx, sz, r, 0, 360, 1400)
            ok = (np.abs(p[:, 0]) < hw) & (p[:, 1] > z1) & (p[:, 1] < z2)
            cut = np.flatnonzero(np.diff(ok.astype(int)))
            for run in np.split(np.arange(1400), cut + 1):
                if ok[run[0]] and len(run) > 4: ribbon(p[run], .075, y - .012, dim, .5)
            kx, kz = arc(sx, sz, r, clock, clock, 1)[0]
            q = arc(sx, sz, r, clock - 1300 / r * .9, clock, 160)       # the way it came, fading
            ok = (np.abs(q[:, 0]) < hw) & (q[:, 1] > z1) & (q[:, 1] < z2)
            q, t = q[ok], np.linspace(0, 1, 160)[ok]
            ribbon(q, .06 + .15 * t ** 2, y - .016, bright, t ** 2.2)
            spots.append((kx, kz))
        for i, (kx, kz) in enumerate(spots):
            gs.lathe("clear", [(1.85 * 1.62, 0), (1.85 * 1.62, .025)], kx, y, kz, self.face)
            up = i % 2 == 1
            self.dial(i, kx, kz, y - .025, 1.85, below=not up, label=False)
            ra.text(NAMES[i], self.med, .92, kx + 3.05, y - .02, kz, self.ink, align="LEFT", spacing=1.16)
        for k in range(24):
            a = 15 * k
            ribbon([arc(sx, sz, q, a, a, 1)[0] for q in (2.5, 2.8, 3.1 if k % 2 else 3.5)], .07, y - .015, self.soft)
        self.power(sx, sz, y, 1.35, False, None); self.led(ow / 2 - 3.2, zc + oh / 2 - 3.2, y, label=False)
        self.input(-ow / 2 + 3.6, zc - oh / 2 + 3.2, y, False)
        self.name("ORRERY", ow / 2 - 1.8, zc - oh / 2 + 1.9, y, align="RIGHT")
        return W, D, H

    def regolith(self, z0):
        """The moon's own ground, cast in black, one crater still hot"""
        W, D, H = 72, 26, 27
        ow, oh, zc = enclosure(W, D, H, z0, 2.6, self.coat, frame=.8, recess=4)
        F, bot, top = -D / 2, zc - oh / 2, zc + oh / 2
        xs, zs = np.linspace(-ow / 2, ow / 2, 1300), np.linspace(bot, top, 480)
        X, Z = np.meshgrid(xs, zs)
        hot = (15.5, zc + 4.4, 5.2)
        h = ground(X, Z, 21, 420, .22, 5.0, .10, avoid=(hot,)) + crater(X, Z, *hot, 1.7, .62)
        d = np.hypot(X - hot[0], Z - hot[1]) / hot[2]
        rng = np.random.default_rng(8)       # cracks: where two of these points are as near, closer together near the middle
        rad, ang = 15 * rng.random(170) ** .62, rng.uniform(0, TAU, 170)
        P = np.stack([hot[0] + rad * np.cos(ang), hot[1] + rad * np.sin(ang)], -1)
        from scipy.ndimage import gaussian_filter
        from scipy.spatial import cKDTree
        wob = [gaussian_filter(rng.standard_normal(X.shape), 9) * 5 for _ in range(2)]
        near, _ = cKDTree(P).query(np.stack([X + wob[0], Z + wob[1]], -1).reshape(-1, 2), k=2)
        gap = (near[:, 1] - near[:, 0]).reshape(X.shape)
        wide = .17 * np.clip(1.2 - d / 2.4, 0, 1)
        crack = np.clip(1 - gap / np.maximum(wide, 1e-6), 0, 1) * (wide > 0)
        g = crack ** .7 * np.clip(1.15 - d / 2.1, 0, 1) ** 1.6 + .055 * np.clip(1 - d, 0, 1)
        h -= .30 * crack
        grid(xs, zs, F + 2.0 - h, self.grain("rock", (.021, .0213, .024), .66, .16), smooth=True)
        m = bpy.context.scene.objects[-1].data
        m.attributes.new("g", "FLOAT", "POINT").data.foreach_set("value", g.astype(np.float32).ravel())
        b, nt = ra.bsdf(m.materials[0]), m.materials[0].node_tree
        a = nt.nodes.new("ShaderNodeAttribute"); a.attribute_name = "g"
        b.inputs["Emission Color"].default_value = (*self.light, 1)
        nt.links.new(gs.math_node(nt, "MULTIPLY", a.outputs["Fac"], 2.6), b.inputs["Emission Strength"])
        self.rake(-W * .5, F - 9, zc + 26, 17, zc + 3)
        ph, y = 8.6, F + .15
        pz = bot + ph / 2 + 1.0
        slab(ow - 2.0, ph, 1.4, F + 3, y, 0, pz, self.face)
        kz = pz - .75
        self.name("REGOLITH", -ow / 2 + 2.9, bot + 2.6, y)
        self.input(-26.5, kz + .3, y)
        for i in range(5): self.dial(i, -16.4 + i * 8.2, kz, y, 1.85, "collar")
        self.power(26.5, kz + .3, y, .9)
        return W, D, H

    def singularity(self, z0):
        """A black hole: its disc edge on, and bent up over it"""
        W, D, H = 74, 26, 28
        ow, oh, zc = enclosure(W, D, H, z0, 7.5, self.coat, frame=.9, recess=2.4)
        y = -D / 2 + .9
        slab(ow - .1, oh - .1, 6.6, y + 1, y, 0, zc, self.face)
        self.blackhole(zc + 4.3, y, 4.3, 12)
        kz = zc - 7.4
        self.input(-27.6, kz, y); self.power(27.6, kz, y, .9)
        for i in range(5): self.dial(i, -17.2 + i * 8.6, kz, y, 1.85, "flat")
        self.name("SINGULARITY", 0, zc - oh / 2 + 1.7, y, 1.0, "CENTER")
        return W, D, H

    def galaxy(self, X, Z, cx, cz, k, stars=.015, seed=77):
        """How bright each hole at X, Z is: a tilted spiral, k times the first one's size"""
        X, Z = (X - cx) / k, (Z - cz) / k
        q = math.radians(-9)      # two arms, a bright middle, dust between
        u, v = X * math.cos(q) + Z * math.sin(q), (-X * math.sin(q) + Z * math.cos(q)) / .30
        r, a = np.hypot(u, v), np.arctan2(v, u)
        arms = (.5 + .5 * np.cos(2 * (a + 2.6 * np.log(r / 3 + .35)))) ** 2.2
        rng = np.random.default_rng(seed)
        b = 1.15 * np.exp(-(r / 3.4) ** 1.5) + arms * np.exp(-r / 12.5) * 1.0 + .10 * np.exp(-r / 14)
        b *= .72 + .5 * rng.random(len(r))
        far = rng.random(len(r))
        return np.clip(np.maximum(b, np.where(far > 1 - stars, rng.uniform(.15, .8, len(r)), 0)), .006, 1.25)

    def deepfield(self, z0):
        """A punched front with a galaxy shining through its holes"""
        W, D, H = 72, 26, 26
        ow, oh, zc = enclosure(W, D, H, z0, 1.4, self.char, frame=1.0, recess=3)
        F, bot, top = -D / 2, zc - oh / 2, zc + oh / 2
        y = F + .6
        slab(ow - .1, oh - .1, .4, F + 2.5, y, 0, zc, self.plate)
        ph = 8.4
        p = .50
        rows = int((oh - ph - 1.6) / (p * .866))
        X, Z = [], []
        for j in range(rows):
            x = np.arange(-ow / 2 + 1.3, ow / 2 - 1.2, p) + (j % 2) * p / 2
            X.append(x); Z.append(np.full(len(x), top - 1.2 - j * p * .866))
        X, Z = np.concatenate(X), np.concatenate(Z)
        gz = (top + bot + ph) / 2 + .1
        b = self.galaxy(X, Z, 4, gz, 1.0)
        discs(X, Z, .115 + .085 * np.clip(b, 0, 1) ** .6, y - .006, self.glow(1.7, .12, True), b, 12)
        kz = bot + 3.7
        ribbon([(x, bot + ph - .3) for x in np.linspace(-ow / 2 + 1.2, ow / 2 - 1.2, 80)], .05, y - .006, self.m.hole)
        self.name("DEEP FIELD", -ow / 2 + 2.5, bot + 1.9, y)
        self.input(-26.5, kz + .3, y)
        for i in range(5): self.dial(i, -16.4 + i * 8.2, kz, y, 1.85, "knurl")
        self.power(26.5, kz + .3, y, .9)
        return W, D, H

# ---- more like the first round's Umbra, Horizon and Orrery, which the owner liked the shape of (2026-12-23: "more stuff
    # kind of like that, just nothing too outrageous"): one clean face, one thin lit figure

    def plain(self, z0, W, H, r, cut=False, frame=.9):
        ow, oh, zc = enclosure(W, 26, H, z0, r, self.coat, frame=frame, recess=2, cut=cut)
        y = -13 + .6
        slab(ow - .1, oh - .1, max(r - frame * (2 - math.sqrt(2) if cut else 1), .15), y + 1, y, 0, zc, self.face, cut)
        return ow, oh, zc, y

    def fading(self, pts, w, g, y, strength=1.7, white=.15):
        ribbon(pts, w, y - .014, self.glow(strength, white, True), g)

    def transit(self, z0):
        """The knobs crossing the sun's disc, as planets do"""
        W, H = 72, 24
        ow, oh, zc = self.plain(z0, W, H, 6.0)[:3]
        y = -13 + .6
        R, kz = 9.2, zc - .2
        for k in (0, 1, 2):
            r = R + .75 * k
            a = np.linspace(0, 360, 1200)
            c = arc(0, kz, r, 0, 360, 1200)
            dz = c[:, 1] - kz
            away = np.clip((np.where(dz > 0, dz, -dz - 5.0) - .4) / 2.6, 0, 1)       # none where the knobs and their names are
            for part in (dz > .4, dz < -5.4):
                q = np.flatnonzero(part)
                q = np.roll(q, -(np.argmax(np.diff(q)) + 1)) if len(q) and np.diff(q).max() > 1 else q
                if k: self.fading(c[q], .06, .30 / k * away[q], y, 1.4, 0)
                else: self.fading(c[q], .10 + .10 * away[q], away[q] * (.55 + .45 * np.cos(np.radians(a[q] - 40))), y, 1.9, .2)
        for s in (-1, 1):
            x = np.linspace(s * 21.4, s * 27.6, 60)
            self.fading(np.stack([x, np.full(60, kz)], -1), .06, np.linspace(.5, .5, 60), y, 1.0, 0)
        for i in range(5): self.dial(i, -17.6 + i * 8.8, kz, y, 1.9, "flat", below=True)
        self.input(-30.2, kz, y, False); self.power(30.2, kz, y, .95, False, (0, 4.4))
        self.name("TRANSIT", -ow / 2 + 5.2, zc + oh / 2 - 3.0, y)
        return W, 26, H

    def perigee(self, z0):
        """One long orbit round the controls, the power button what it goes round; brightest and fastest nearest to it"""
        W, H = 74, 23.5
        ow, oh, zc, y = self.plain(z0, W, H, 9.0)
        a, b = ow / 2 - 3.4, oh / 2 - 3.6
        t = np.linspace(0, TAU, 700)
        x, z = a * np.cos(t), zc + b * np.sin(t)
        near = np.clip(.5 + .5 * x / a, 0, 1)
        self.fading(np.stack([x, z], -1), .07 + .13 * near ** 2, .14 + .86 * near ** 2.4, y)
        q = 1.02                                                    # the moonlet on it
        px, pz = a * math.cos(q), zc + b * math.sin(q)
        gs.lathe("moonlet", [(.95 * math.cos(v), .75 * math.sin(v)) for v in np.linspace(0, 1.5, 10)], px, y, pz, self.edge)
        kz = zc - .5
        for i in range(5): self.dial(i, -18.6 + i * 8.3, kz, y, 1.9, "flat")
        self.power(26.2, kz, y, 1.25, False)
        self.input(-26.6, kz, y, False)
        self.name("PERIGEE", -4, zc - b + 2.1, y, 1.25, "CENTER")
        return W, 26, H

    def aurora(self, z0):
        """Curtains of light, in fine upright lines"""
        W, H = 72, 25
        ow, oh, zc, y = self.plain(z0, W, H, 2.4)
        base, n = zc + .6, 150
        rng = np.random.default_rng(3)
        for k, x in enumerate(np.linspace(-ow / 2 + 3.2, ow / 2 - 3.2, n)):
            u = x / ow
            foot = base + 1.1 * math.sin(7.5 * u + .6) + .5 * math.sin(17 * u)
            hgt = (3.6 + 2.6 * math.sin(9 * u + 2.0) + 1.5 * math.sin(23 * u)) * (.85 + .3 * rng.random())
            hgt = min(max(hgt, .8), zc + oh / 2 - 1.1 - foot)
            g = (.30 + .70 * (.5 + .5 * math.sin(9 * u + 2.0)) ** 1.5) * min(1, (ow / 2 - abs(x)) / 9)
            t = np.linspace(0, 1, 14)
            self.streaks = getattr(self, "streaks", []) + [(np.stack([np.full(14, x), foot + hgt * t], -1), g * (1 - t) ** 1.5)]
        m = self.glow(1.7, .1, True)
        for pts, g in self.streaks: ribbon(pts, .13, y - .012, m, g)
        kz = zc - 6.4
        self.input(-28.4, kz, y, False); self.power(28.4, kz, y, .95, False)
        for i in range(5): self.dial(i, -17.2 + i * 8.6, kz, y, 1.85, "flat")
        self.name("AURORA", ow / 2 - 2.4, zc + oh / 2 - 2.4, y, 1.4, "RIGHT")
        return W, 26, H

    def comet(self, z0):
        """One comet over the controls, its two tails behind it"""
        W, H = 72, 24
        ow, oh, zc, y = self.plain(z0, W, H, 3.2, True)
        t = np.linspace(0, 1, 260)
        head = np.array([-18.0, zc + 2.7])
        for bend, w, g in ((4.6, .40, 1.0), (6.2, .14, .6), (3.2, .14, .6), (7.6, .09, .4), (2.0, .09, .4)):
            p = np.stack([head[0] + 48.5 * t, head[1] + bend * t ** 1.55], -1)
            ok = p[:, 1] < zc + oh / 2 - .5 - np.clip(p[:, 0] - (ow / 2 - 2.8), 0, None)
            ok &= p[:, 0] < ow / 2 - .4
            self.fading(p[ok], (w * (1 - .8 * t) + .02)[ok], (g * (1 - t) ** 1.5)[ok], y, 2.4, .35)
        discs([head[0]], [head[1]], .62, y - .03, self.glow(3.0, .7), n=40)
        kz = zc - 4.9
        self.input(-28.6, kz, y, False); self.power(28.6, kz, y, .95, False)
        for i in range(5): self.dial(i, -17.2 + i * 8.6, kz, y, 1.85, "flat")
        self.name("COMET", -ow / 2 + 4.6, zc + oh / 2 - 3.0, y)
        return W, 26, H

    # ---- the second round (owner, 2026-12-23: the first was "a little bit too out there, especially the cabinets"; heads
    # "about 50% closer to normal", cabinets "80-90%"): ordinary heads, a grille over a panel with its knobs in a row, the
    # idea one small lit thing on the grille; ordinary 4x12s, cloth or steel, that share only their head's shape and trim

    def cover(self, name):
        if name == "coat": return self.coat
        t, col, size, bump, rough, depth, coat = gl.SKINS[name]
        return gs.vinyl(self.tex, col, size, bump, t, rough, depth, coat)

    def cloth(self, name, open_=None, value=1.0):
        """A grille's material; value: how light its threads are"""
        t, tile, o, holes, metal = gl.CLOTHS[name]
        m = gs.cloth_material(self.tex, t, tile, o if open_ is None else open_, holes, .0 if metal else .12 * value, metal)
        if value != 1.0:
            nt, base = m.node_tree, ra.bsdf(m).inputs["Base Color"]
            hsv = nt.nodes.new("ShaderNodeHueSaturation")
            hsv.inputs["Value"].default_value = value
            nt.links.new(base.links[0].from_socket, hsv.inputs["Color"])
            nt.links.new(hsv.outputs[0], base)
        return m

    def rim(self, w, h, r, cut, y, cz, rad, mat):
        """A thin round trim along the grille's edge"""
        sl = 2 - math.sqrt(2) if cut else 1
        loops = []
        for i in range(11):
            a = TAU * i / 10
            k = rad * math.cos(a)
            loops.append([(x, y - rad * math.sin(a), cz + z) for x, z in outline(w / 2 + k, h / 2 + k, max(r + k * sl, .05), cut)])
        gs.bridge("rim", loops, mat, False, False)

    def grille(self, w, h, r, cut, y, cz, mat, speakers=(), tone=.02):
        """Cloth stretched over a board, or a steel sheet, the front at y"""
        sl = 2 - math.sqrt(2) if cut else 1
        loops = [[(x, y + .9, cz + z) for x, z in outline(w / 2, h / 2, r, cut)]]
        for i in range(7):
            a = i / 6 * pi / 2
            k = .5 * (1 - math.cos(a))
            loops.append([(x, y + .5 * (1 - math.sin(a)), cz + z) for x, z in outline(w / 2 - k, h / 2 - k, max(r - k * sl, .05), cut)])
        if mat: gs.bridge("cloth", loops, mat, False)
        else:        # a grate: round black bars across, two uprights behind them
            n = int((h - 1.2) / 1.75)
            bars = []
            for i in range(n + 1):
                z = (i - n / 2) * 1.75
                into = max(0, abs(z) - (h / 2 - r))       # how far into the corners
                x = w / 2 - .1 - (into if cut else r - math.sqrt(max(r * r - into * into, 0)))
                bars.append([(-x, y + .25, cz + z), (x, y + .25, cz + z)])
            rods(bars, .33, self.m.satin)
            rods([[(x, y + .8, cz - h / 2 + .3), (x, y + .8, cz + h / 2 - .3)] for x in (-w / 6, w / 6)], .3, self.m.satin)
        slab(w - .2, h - .2, r, y + 6.2, y + 6.0, 0, cz, self.deep, cut)
        if speakers:
            for m, v in ((self.m.cone, tone), (self.m.gasket, tone * 1.7)): ra.bsdf(m).inputs["Base Color"].default_value = (v, v, v, 1)
        for x, z in speakers: gs.speaker(x, y + 3.0, cz + z, SPK - .2, self.m)

    def amp(self, z0, look):
        """A head as heads are: covering, handle, a grille over the control panel. Returns the grille's box and front"""
        W, D, H = 70, 26, 26.5
        r, cut, fr = look["r"], look.get("cut", False), 1.7
        ow, oh, zc = enclosure(W, D, H, z0, r, self.cover(look["skin"]), frame=fr, recess=look.get("deep", 4), cut=cut, edge=.8, lip=.25)
        F, bot, top = -D / 2, zc - oh / 2, zc + oh / 2
        r_in = max(r - fr * (2 - math.sqrt(2) if cut else 1), .15)
        ph, y = 8.9, F + 1.0
        back = F + look.get("deep", 4)
        slab(ow, oh, r_in, back, back - .2, 0, zc, self.deep, cut)
        # the panel: the box's corners at its foot, square where it meets the grille
        sl = 2 - math.sqrt(2) if cut else 1
        def edge(k):
            foot = outline((ow - .1) / 2 - k, ph / 2 - k, max(min(r_in, 3) - k * sl, .02), cut, side=1)
            head = outline((ow - .1) / 2 - k, ph / 2 - k, max(.12 - k, .02), False, side=1)
            return [h if i < len(foot) // 2 else f for i, (f, h) in enumerate(zip(foot, head))]
        loops = [[(x, F + 3.5, bot + ph / 2 + .05 + z) for x, z in edge(0)]]
        for i in range(5):
            k = .08 * (1 - math.cos(i / 4 * pi / 2))
            loops.append([(x, y + .08 * (1 - math.sin(i / 4 * pi / 2)), bot + ph / 2 + .05 + z) for x, z in edge(k)])
        gs.bridge("panel", loops, self.plate if look.get("metal") else self.face, auto=40)
        kz = bot + 3.95
        self.input(-26.6, kz + .1, y)
        for i in range(5): self.dial(i, -16.4 + i * 8.2, kz, y, 1.85, look["knob"])
        self.power(26.8, kz + .1, y, .85, led=(-5.0, 0))
        gs.strap_handle(z0 + H, 18, self.m, gs.vinyl(self.tex, "060606", 7.0, .3), self.m.gunmetal, depth=2.6, rise=1.7)
        for sx in (-1, 1): gs.foot(sx * (W / 2 - 7), -D / 2 + 4.5, z0, self.m)
        self.size = (W, D, H)
        gb = bot + ph + .35
        return ow, gb, top, F + 1.6, r_in, cut

    def front(self, box, look, inset=.35):
        """The usual front of a head: its cloth or steel, a trim round it, the name very small in its corner"""
        ow, gb, top, y, r_in, cut = box
        h, cz = top - gb - inset, (top + gb) / 2
        steel = gl.CLOTHS[look["cloth"]][4]
        self.grille(ow - inset, h, .5, False, y, cz, self.cloth(look["cloth"], None if steel else .02))
        if look.get("trim"): self.rim(ow - .55, h - .2, .5, False, y - .15, cz, .13, self.trim)
        return cz

    def tag(self, body, box, x=None):
        """The name, as small as a serial plate's"""
        ow, gb, top, y, r_in, cut = box
        ra.text(body, self.med, 1.12, ow / 2 - 2.0 if x is None else x, y - .05, gb + 1.75, self.ink, align="RIGHT", spacing=1.4, extrude=.03)

    def tame_umbra(self, z0, look):
        box = self.amp(z0, look)
        cz = self.front(box, look)
        self.moon(-box[0] / 2 + 9.0, cz - .15, box[3] - .05, .40)
        self.tag("UMBRA", box)

    def tame_horizon(self, z0, look):
        """The panel's top edge a shallow curve, lit"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        self.front(box, look)
        R, up = 330.0, 2.1
        x = np.linspace(-ow / 2 + .02, ow / 2 - .02, 300)
        z = gb + up - R + np.sqrt(R * R - x * x)
        yy = y - .5
        lo = np.full(300, gb - .5)
        v = np.concatenate([np.stack([x, np.full(300, q), h], -1) for q, h in ((y + 1, z), (yy + .1, z), (yy, z - .1), (yy, lo))])
        a = np.concatenate([np.arange(299) + k * 300 for k in range(3)])
        raw(v, np.stack([a, a + 1, a + 301, a + 300], -1), self.face)
        f = np.exp(-(np.abs(x) / 17) ** 2.0)
        ribbon(np.stack([x, z], -1), .05 + .15 * f, yy - .02, self.glow(2.8, .45, True), .03 + .97 * f)
        ups = np.linspace(0, 2.2, 24)       # and the air over it, faint, on the cloth
        X, U = np.meshgrid(x, ups)
        grid_ = np.stack([X, np.full(X.shape, y - .06), z + U], -1).reshape(-1, 3)
        i, j = np.meshgrid(np.arange(299), np.arange(23))
        c = (j * 300 + i).ravel()
        self.air(grid_, np.stack([c, c + 1, c + 301, c + 300], -1), (.34 * np.exp(-U / .5) * (1 - U / 2.2) * f).ravel())
        self.tag("HORIZON", (ow, top - 3.4, top, y, 0, False))

    def air(self, v, f, g):
        """Light and nothing else: adds to what's behind it"""
        m = bpy.data.materials.new("air")
        m.use_nodes = True
        nt = m.node_tree
        a, e, t, s = (nt.nodes.new("ShaderNode" + k) for k in ("Attribute", "Emission", "BsdfTransparent", "AddShader"))
        a.attribute_name = "g"
        e.inputs["Color"].default_value = (*self.light, 1)
        nt.links.new(a.outputs["Fac"], e.inputs["Strength"])
        nt.links.new(e.outputs[0], s.inputs[0]); nt.links.new(t.outputs[0], s.inputs[1])
        nt.links.new(s.outputs[0], nt.nodes["Material Output"].inputs["Surface"])
        raw(v, f, m, g, True)

    def tame_pulsar(self, z0, look):
        """A few pulses across the middle of the cloth"""
        box = self.amp(z0, look)
        cz = self.front(box, look)
        rng = np.random.default_rng(1919)
        x = np.linspace(-11.5, 11.5, 420)
        y = box[3]
        for i in range(6):
            env = np.exp(-(np.abs(x) / 5.2) ** 3)
            h = sum(rng.uniform(.3, 1) ** 1.5 * np.exp(-((x - rng.uniform(-4.6, 4.6)) / rng.uniform(.3, .8)) ** 2) for _ in range(6))
            z = cz + 1.9 - i * .98 + 1.15 * env * h
            yy = y - .08 - .05 * i
            raw(np.concatenate([np.stack([x, np.full(420, yy), z], -1), np.stack([x, np.full(420, yy), np.maximum(z - 1.6 * env * np.clip(h, 0, 1), cz - 4.2)], -1)]),
                np.stack([np.arange(419), np.arange(1, 420), np.arange(421, 840), np.arange(420, 839)], -1), self.deep)
            ribbon(np.stack([x, z], -1), .105, yy - .012, self.glow(1.5, .1, True), np.clip((11.5 - np.abs(x)) / 6, 0, 1) * (.45 + .55 * np.clip(env * h, 0, 1)))
        self.tag("PULSAR", box)

    def tame_lander(self, z0, look):
        """A steel front with a small port, the power valves behind it"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h = (top + gb) / 2, top - gb - .3
        ww, wh = 23.0, h - 3.2
        w = (ow - ww) / 2 - .9
        for s in (-1, 1):
            cx = s * (ow / 2 - w / 2 - .15)
            slab(w, h, .5, y + 1, y, cx, cz, self.coat, edge=.1)
            slab(w - 5.0, h - 4.2, .4, y + .1, y - .03, cx, cz + .5, self.m.hole, edge=.02)
            for k in range(8): slab(w - 5.0, .55, .15, y + .1, y - .12, cx, cz + .5 + (k - 3.5) * (h - 4.2) / 8, self.coat, edge=.08)
            self.bolts([(cx + a * (w / 2 - 1.1), cz + b * (h / 2 - 1.1)) for a in (-1, 1) for b in (-1, 1)], y, .32)
        fw, fh = ww + 1.7, h - .1
        gs.bridge("port", [[(x, q, cz + z) for x, z in outline(a, b, c, False)] for a, b, c, q in (
            (fw / 2, fh / 2, .6, y + 1), (fw / 2, fh / 2, .6, y - .1), (fw / 2 - .12, fh / 2 - .12, .5, y - .22), (ww / 2, wh / 2, 1.3, y - .22), (ww / 2 - .15, wh / 2 - .15, 1.2, y), (ww / 2 - .15, wh / 2 - .15, 1.2, y + 2))],
            self.m.satin, False, False, auto=30)
        for i in range(4): self.valve(-8.4 + i * 5.6, y + 4.4, cz - wh / 2 + .2, wh + .4)
        for k in range(1, 4): rod([(-ww / 2, y + .5, cz - wh / 2 + wh * k / 4), (ww / 2, y + .5, cz - wh / 2 + wh * k / 4)], .10, self.m.gunmetal)
        ra.text("LANDER", self.med, 1.12, -ow / 2 + 2.6, y - .012, gb + 1.25, self.ink, align="LEFT", spacing=1.35)

    def tame_orrery(self, z0, look):
        """Three orbits and their planets, a badge's size"""
        box = self.amp(z0, look)
        cz = self.front(box, look)
        y = box[3] - .05
        dim, bright = self.glow(.55, 0, True), self.glow(1.6, .15, True)
        for r, clock in ((1.75, 50), (3.0, 205), (4.25, 318)):
            ribbon(arc(0, cz, r, 0, 360, 260), .085, y, dim, .6)
            t = np.linspace(0, 1, 120)
            ribbon(arc(0, cz, r, clock - 150, clock, 120), .07 + .1 * t, y - .01, bright, t ** 1.8)
            p = arc(0, cz, r, clock, clock, 1)[0]
            discs([p[0]], [p[1]], .34, y - .02, self.hot, n=30)
        discs([0], [cz], .62, y - .02, self.lit, n=40)
        self.tag("ORRERY", box)

    def tame_regolith(self, z0, look):
        """Where others have tread plate, a plate cast from the moon's ground; one thin lit line under it"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        w, h, cz = ow - .5, top - gb - .9, (top + gb) / 2 + .35
        xs, zs = np.linspace(-w / 2, w / 2, 1300), np.linspace(cz - h / 2, cz + h / 2, 260)
        X, Z = np.meshgrid(xs, zs)
        e = np.clip(np.minimum(w / 2 - np.abs(X), h / 2 - np.abs(Z - cz)) / .7, 0, 1)
        grid(xs, zs, y + .2 - .42 * ground(X, Z, 21, 420, .22, 3.6, .05) * e, self.grain("rock", (.011, .0112, .0126), .55, .10))
        x = np.linspace(-w / 2, w / 2, 200)
        ribbon(np.stack([x, np.full(200, gb + .18)], -1), .17, y - .45, self.glow(1.7, .1, True), np.exp(-(x / 24) ** 4))
        self.raking = .30
        self.rake(-35, y - 9, cz + 24, 12, cz)
        slab(10.6, 2.1, .2, y + .5, y - .62, ow / 2 - 6.9, gb + 2.0, self.face, edge=.05)
        ra.text("REGOLITH", self.med, 1.12, ow / 2 - 6.9, y - .64, gb + 2.0, self.ink, spacing=1.4)

    def tame_singularity(self, z0, look):
        box = self.amp(z0, look)
        cz = self.front(box, look)
        self.blackhole(cz, box[3] - .06, 2.05, 9)
        self.tag("SINGULARITY", box)

    def tame_deepfield(self, z0, look):
        """A punched steel front, a small galaxy behind some of its holes"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, p = (top + gb) / 2, top - gb - .35, .52
        slab(ow - .3, h, .4, y + 1, y, 0, cz, self.plate, edge=.12)
        X, Z = [], []
        n = int((h - 1.7) / (p * .866))
        for j in range(n + 1):
            x = np.arange(-ow / 2 + 1.3, ow / 2 - 1.3, p) + (j % 2) * p / 2
            X.append(x); Z.append(np.full(len(x), cz + (j - n / 2) * p * .866))
        X, Z = np.concatenate(X), np.concatenate(Z)
        b = self.galaxy(X, Z, 0, cz, .62, .006) * np.exp(-(np.hypot(X, Z - cz) / 15) ** 6)
        discs(X, Z, .165, y - .006, self.glow(1.5, .12, True, (.0016, .0016, .002)), b, 12)
        x = ow / 2 - 7.4
        slab(12.2, 2.1, .2, y + .1, y - .05, x, gb + 2.0, self.face, edge=.03)
        ra.text("DEEP FIELD", self.med, 1.12, x, y - .07, gb + 2.0, self.ink, spacing=1.35)

    def tame_cab(self, z0, look, name):
        """A 4x12 as they are, in its head's covering, corners and trim, no name on it"""
        W, D, H, fr = CAB_W - 1.5, CAB_D, CAB_H, 2.5
        r, cut = look["r"], look.get("cut", False)
        ow, oh, zc = enclosure(W, D, H, z0, r, self.cover(look["skin"]), frame=fr, recess=12, cut=cut, edge=.9, lip=.3)
        y = -D / 2 + 1.7
        r_in = max(r - fr * (2 - math.sqrt(2) if cut else 1), .15)
        c, light = look["cab"]
        at = [(x * .97, z * .97 - .8) for x, z in AT]     # (a little low: the camera looks down over the frame)
        self.grille(ow - .5, oh - .5, max(r_in, .4), cut, y, zc, FRONTS[light](self, c), at, TONES[light])
        if look.get("trim"): self.rim(ow - .7, oh - .7, max(r_in, .4), cut, y - .2, zc, .17, self.trim)
        if name == "horizon" and c:      # the head's curve, a thin bar across the top
            x = np.linspace(-ow / 2 + .5, ow / 2 - .5, 120)
            rod(np.stack([x, np.full(120, y - .12), zc + oh / 2 - 5.2 - 330 + np.sqrt(330 ** 2 - x * x)], -1), .16, self.trim)
        if name == "lander":       # bolts, and a bar down the middle
            slab(1.5, oh - .5, .2, y + .5, y - .35, 0, zc, self.coat)
            self.bolts([(0, zc + k * (oh / 2 - 2.2)) for k in (-1, 1)] + [(0, zc)], y - .35, .34)
        if name == "orrery":       # a ring round every speaker
            for x, z in at:
                u = arc(x, zc + z + .9, SPK + .1, 0, 360, 200)
                rod(np.stack([u[:, 0], np.full(200, y - .02), u[:, 1]], -1), .12, self.trim)
        for sx in (-1, 1): gs.foot(sx * (W / 2 - 7), -D / 2 + 5, z0, self.m, 2.0, 1.5)

    # ---- the cabinets

    def cab(self, z0, r, cut=False, mat=None, frame=1.4, recess=10):
        return enclosure(CAB_W, CAB_D, CAB_H, z0, r, mat or self.coat, frame=frame, recess=recess, cut=cut)

    def holed(self, w, h, r, y0, y1, cz, mat, holes, cut=False, bevel=.5):
        """A front plate with round holes, their edges rounded"""
        ob = slab(w, h, r, y0, y1, 0, cz, mat, cut)
        for x, z, q in holes:
            bpy.ops.mesh.primitive_cylinder_add(radius=q, depth=30, vertices=160, location=(x, y1, z), rotation=(pi / 2, 0, 0))
            c = bpy.context.object
            md = ob.modifiers.new("x", "BOOLEAN")
            md.object, md.operation, md.solver = c, "DIFFERENCE", "EXACT"
            ra.apply_mods(ob)
            bpy.data.objects.remove(c)
            gs.lathe("hole_edge", [(q + bevel, .0)] + [(q + bevel * (1 - math.sin(a)), bevel * .55 * math.sin(a * 2)) for a in np.linspace(.1, pi / 2, 7)] + [(q, -2)], x, y1, z, mat, n=160, cap1=False)
        return ob

    def dome(self, x, z, y, r, mat, high=1.3, pitch=.72, hole=.24):
        """A speaker's punched steel cover, bulging a little"""
        gs.lathe("dome", [(r, 0)] + [(r * math.cos(a), high * math.sin(a)) for a in np.linspace(.1, 1.52, 14)], x, y, z, mat, n=120)
        X, Z = np.meshgrid(np.arange(-r, r, pitch), np.arange(-r, r, pitch * .866))
        X = X + (np.arange(X.shape[0]) % 2)[:, None] * pitch / 2
        d = np.hypot(X, Z)
        ok = d < r - .5
        X, Z = X[ok], Z[ok]
        a = np.arange(10) / 10 * TAU
        px, pz = X[:, None] + hole * np.cos(a), Z[:, None] + hole * np.sin(a)
        py = y - high * np.sqrt(np.clip(1 - (px ** 2 + pz ** 2) / r ** 2, 0, 1)) - .015
        raw(np.stack([x + px, py, z + pz], -1).reshape(-1, 3), np.arange(px.size).reshape(-1, 10), self.m.hole)

    def cab_umbra(self, z0):
        """Four moons, each at another phase"""
        ow, oh, zc = self.cab(z0, 5.0, frame=.9, recess=3)
        y = -CAB_D / 2 + .55
        slab(ow - .1, oh - .1, 4.05, y + 1, y, 0, zc, self.face)
        silver = ra.principled("silver", (.52, .53, .58), metallic=1.0, roughness=.3)
        for (x, z), (dx, dz) in zip(AT, ((-.35, -.35), (-.62, -.62), (-.95, -.95), (.0, .0))):
            if dx: gs.lathe("sliver", [(SPK, 0), (SPK, .2), (SPK - .1, .26)], x + dx * .75, y, zc + z + dz * .75, silver, n=160)
            else: gs.lathe("sliver", [(SPK + .16, 0), (SPK + .16, .2), (SPK, .24)], x, y, zc + z, silver, n=160)
            self.dome(x, zc + z, y - .3, SPK - .02, self.m.gunmetal, 2.0)

    def cab_horizon(self, z0):
        """Curved blades, each a horizon"""
        ow, oh, zc = self.cab(z0, 3.4, True, frame=1.0)
        y = -CAB_D / 2 + 1.0
        self.drivers(zc, y + 4.5)
        slab(ow, oh, 2.8, y + 9, y + 8.8, 0, zc, self.deep, cut=True)
        R = 82.0
        x = np.linspace(-ow / 2 + .02, ow / 2 - .02, 160)
        lim = oh / 2 - np.clip(np.abs(x) - (ow / 2 - 2.8), 0, None)
        def f(z): return np.clip(z - R + np.sqrt(R * R - x * x), -lim, lim)
        c = -oh / 2 + .9
        k = 0
        while c < oh / 2 + 8:
            th = 1.18
            a, b = f(c + th), f(c)
            if (a - b).max() > .05:
                v = np.concatenate([np.stack([x, np.full(160, q), zc + z], -1) for q, z in ((y + 2.4, a), (y + .1, a), (y, a - np.minimum(.1, a - b)), (y + .5, b), (y + 2.4, b))])
                i = np.concatenate([np.arange(159) + j * 160 for j in range(4)])
                raw(v, np.stack([i, i + 1, i + 161, i + 160], -1), self.char if k != 24 else self.edge)
            c += 1.92; k += 1

    def cab_pulsar(self, z0):
        """The same lines, lifted where the speakers are"""
        ow, oh, zc = self.cab(z0, 1.6, frame=1.0)
        F, bot, top = -CAB_D / 2, zc - oh / 2, zc + oh / 2
        slab(ow, oh, .6, F + 9, F + 8.8, 0, zc, self.deep)
        rng = np.random.default_rng(5)
        def lift(x, z, i):
            h = np.zeros(len(x))
            for sx, sz in AT:
                d = np.hypot(x - sx, z + 1.5 - zc - sz) / SPK
                h = np.maximum(h, np.clip(1 - d ** 2, 0, 1) ** .5)
            n = np.convolve(rng.standard_normal(600), np.hanning(17) / 3, "same")[40:560]
            return h * (3.4 + .42 * n) + .02 * n
        self.ridges(ow - .1, bot + .7, top - 1.6, 36, F + 5.6, .13, lift, self.deep, ra.principled("line", (.17, .175, .19), metallic=1.0, roughness=.36), .15, floor=bot)

    def cab_lander(self, z0):
        """Four hatches in a bolted hull"""
        ow, oh, zc = self.cab(z0, 4.6, True, self.char, frame=.8)
        y = -CAB_D / 2 + .5
        slab(ow, oh, 4.1, y + 6, y + 5.8, 0, zc, self.deep, cut=True)
        g = .2
        for sx in (-1, 1):
            for sz in (-1, 1):
                w, h = ow / 2 - g / 2, oh / 2 - g / 2
                cx, cz = sx * (w / 2 + g / 2), zc + sz * (h / 2 + g / 2)
                slab(w - .1, h - .1, 4.0, y + 3, y, cx, cz, self.coat, cut=True)
                x, z = cx, cz
                R = SPK - .5
                gs.lathe("hatch", [(R + 1.9, -.2), (R + 1.9, .45), (R + 1.7, .62), (R + .35, .62), (R + .1, .4), (R, -.6)], x, y, z, self.fin, n=160, cap1=False)
                self.bolts([tuple(arc(x, z, R + 1.03, a, a, 1)[0]) for a in np.arange(15, 375, 30)], y - .6, .34)
                gs.lathe("back", [(R + .1, -.55), (R, -.5)], x, y, z, self.deep, n=120)
                p, comb = 2.15, []       # a honeycomb
                for j in range(-9, 10):
                    for i in range(-9, 10):
                        hx_, hz = (i + (j % 2) / 2) * p, j * p * .866
                        if math.hypot(hx_, hz) > R + .7: continue
                        q = [arc(hx_, hz, p / math.sqrt(3), a, a, 1)[0] for a in range(0, 181, 60)]
                        for a, b in zip(q, q[1:]):
                            if max(np.hypot(*a), np.hypot(*b)) < R + .05: comb.append([(x + a[0], y + .15, z + a[1]), (x + b[0], y + .15, z + b[1])])
                rods(comb, .17, self.m.gunmetal)
                self.bolts([(cx + a * (w / 2 - (3.0 if a == b else 1.6)), cz + b * (h / 2 - (3.0 if a == b else 1.6))) for a in (-1, 1) for b in (-1, 1)], y, .38)

    def cab_orrery(self, z0):
        """Orbits over every speaker, a planet on one"""
        ow, oh, zc = self.cab(z0, 2.2, frame=1.1)
        y = -CAB_D / 2 + .7
        holes = [(x, zc + z, SPK + .3) for x, z in AT]
        self.holed(ow - .1, oh - .1, 1.0, y + 2, y, zc, self.coat, holes)
        self.drivers(zc, y + 4.2)
        slab(ow, oh, .8, y + 8.6, y + 8.4, 0, zc, self.deep)
        for s, (x, z, R) in enumerate(holes):
            for k in range(9): gs.lathe("orbit", [(q + dq, h) for q in (1.7 + 1.55 * k,) for dq, h in ((.17, -.5), (.17, .0), (.08, .09), (-.08, .09), (-.17, 0), (-.17, -.5))], x, y + .4, z, self.fin, n=140, cap1=False)
            gs.lathe("sun", [(.9, -.5), (.9, .1), (.75, .25), (.2, .3)], x, y + .4, z, self.fin)
            for a in (45, 135, 225, 315):
                p, q = arc(x, z, .8, a, a, 1)[0], arc(x, z, R + .2, a, a, 1)[0]
                rod([(p[0], y + .95, p[1]), (q[0], y + .95, q[1])], .2, self.fin)
            for k, a, r in ((2 + s, 40 + 95 * s, .62), (7 - s % 2, 205 + 60 * s, .85)):
                p = arc(x, z, 1.7 + 1.55 * k, a, a, 1)[0]
                bpy.ops.mesh.primitive_uv_sphere_add(radius=r, segments=48, ring_count=24, location=(p[0], y + .2, p[1]))
                ra.named("planet", self.edge); bpy.ops.object.shade_smooth()

    def cab_regolith(self, z0):
        """The speakers are the craters"""
        ow, oh, zc = self.cab(z0, 2.6, frame=.8, recess=8)
        F = -CAB_D / 2
        xs, zs = np.linspace(-ow / 2, ow / 2, 1100), np.linspace(-oh / 2, oh / 2, 1060)
        X, Z = np.meshgrid(xs, zs)
        R = SPK - 1.6
        big = [(x, z, R + .7) for x, z in AT]
        h = ground(X, Z, 33, 620, .3, 5.5, .12, avoid=[(x, z, r - .3) for x, z, r in big])
        d = np.min([np.hypot(X - x, Z - z) for x, z, _ in big], 0) / (R + .7)
        h = h * np.clip((d - .96) / .12, 0, 1) + np.where(d < 1, -3.4 * (1 - d ** 5), 0) + 1.15 * np.exp(-((d - 1.02) / np.where(d < 1.02, .05, .16)) ** 2)
        grid(xs, zs + zc, F + 2.0 - h, self.grain("rock", (.021, .0213, .024), .66, .16))
        self.rake(-46, F - 13, zc + 52, 8, zc, 3.2)
        for x, z, _ in big: self.dome(x, zc + z, F + 3.9, R - .1, self.m.gunmetal, 1.6)

    def cab_singularity(self, z0):
        """Space as a net, pulled in round the middle"""
        ow, oh, zc = self.cab(z0, 7.5, frame=.9)
        y = -CAB_D / 2 + 1.0
        self.drivers(zc, y + 6.5)
        slab(ow, oh, 6.6, y + 10.6, y + 10.4, 0, zc, self.deep)
        R = 5.4
        def pull(x, z):      # further in and further back, the nearer the middle
            r = np.hypot(x, z) + 1e-6
            k = r / (1 + (13.0 / (r + 5)) ** 2.4)
            k = np.where(k < R, R + (k - R) * .02, k)
            inside = 6.6
            qx, qz = np.abs(x) - (ow / 2 - inside), np.abs(z) - (oh / 2 - inside)
            return x / r * k, 5.2 * np.exp(-((k - R) / 8.5)), z / r * k, (qx < 0) | (qz < 0) | (np.hypot(np.clip(qx, 0, None), np.clip(qz, 0, None)) < inside - .1)
        ext, self.wire = 1.0, ra.principled("wire", (.12, .124, .135), metallic=1.0, roughness=.32)
        for horiz in (0, 1):
            half, other = (oh / 2, ow / 2) if horiz else (ow / 2, oh / 2)
            n = int(half / 1.75)
            for i in range(-n, n + 1):
                c = i * 1.75 + (.875 if False else 0)
                t = np.linspace(-other * ext, other * ext, 260)
                x, z = (t, np.full(260, c)) if horiz else (np.full(260, c), t)
                a, b, q, ok = pull(x, z)
                p = np.stack([a, y + b + .12 * horiz, zc + q], -1)[ok & (np.hypot(a, q) > R * 1.002)]
                if len(p) < 3: continue
                gap = np.flatnonzero(np.hypot(*np.diff(p[:, [0, 2]], axis=0).T) > 3)
                for run in np.split(p, gap + 1):
                    if len(run) > 2: rod(run, .17, self.wire)
        gs.lathe("ring", [(R + .55, -5.2), (R + .55, -4.6), (R + .3, -4.4), (R, -4.6), (R, -5.4)], 0, y, zc, self.edge, n=140, cap1=False)
        gs.lathe("hole", [(R * math.cos(a), -5.2 + 3.4 * math.sin(a)) for a in np.linspace(0, 1.5, 18)], 0, y, zc, ra.principled("void", (.0008, .0008, .001), roughness=.16), n=140)

    def cab_deepfield(self, z0):
        """A moon in the size of the holes"""
        ow, oh, zc = self.cab(z0, 1.4, mat=self.char, frame=1.0, recess=3)
        y = -CAB_D / 2 + .6
        slab(ow - .1, oh - .1, .4, y + 2, y, 0, zc, gs.brushed(self.tex, "6e7077", .42, vary=.05))
        n, R = 900, 28.5
        xs = np.linspace(-34, 34, n)
        X, Z = np.meshgrid(xs, xs)
        rr = np.hypot(X, Z)
        h = np.sqrt(np.clip(R * R - rr ** 2, 0, None)) + 1.5 * ground(X, Z, 5, 150, 1.0, 7.5, .02)
        gz, gx = np.gradient(h, xs, xs)
        N = np.stack([-gx, -gz, np.ones_like(gx)], -1); N /= np.linalg.norm(N, axis=-1, keepdims=True)
        lamb = np.clip(N @ (np.array([-.78, .30, .55]) / np.linalg.norm([-.78, .30, .55])), 0, 1) * (rr < R)
        p = .92
        gxs, gzs = [], []
        for j in range(int((oh - 2.4) / (p * .866)) + 1):
            x = np.arange(-ow / 2 + 1.4, ow / 2 - 1.3, p) + (j % 2) * p / 2
            gxs.append(x[x < ow / 2 - 1.2]); gzs.append(np.full(len(gxs[-1]), -oh / 2 + 1.25 + j * p * .866))
        x, z = np.concatenate(gxs), np.concatenate(gzs)
        from scipy.ndimage import map_coordinates, gaussian_filter
        b = map_coordinates(gaussian_filter(lamb, 2.5), [(z + 34) / 68 * (n - 1), (x + 34) / 68 * (n - 1)], order=1, mode="nearest")
        discs(x, zc + z, .475 - .40 * np.clip(b * 1.15, 0, 1) ** .8, y - .006, self.m.hole, n=16)


COLOURS = {"umbra": "7f7cff", "horizon": "3fa9ff", "pulsar": "dfe6ff", "lander": "ff9a3c", "orrery": "4fe0b4", "regolith": "c566ff",
           "singularity": "ff5518", "deepfield": "4fd2ec"}


# a cabinet's front (owner, 2026-12-23: "some we should barely be able to see the speakers behind the cloth ... others may have
# black metal grate"): "night", cloth so dark the speakers are barely there; "dusk"; "day", where they show; "steel"; "grate", bars
TONES = {"night": .022, "dusk": .05, "day": .13, "steel": .020, "grate": .028}
FRONTS = {"night": lambda g, c: g.cloth(c, .05, .38), "dusk": lambda g, c: g.cloth(c, .08, .75), "day": lambda g, c: g.cloth(c, .14, 1.3),
          "steel": lambda g, c: g.cloth(c), "grate": lambda g, c: None}

# the second round: corner radius (or cut off), covering, grille, knobs, trim
LOOKS = {
    "umbra": dict(cab=("jute", "day"), r=3.4, skin="levant", cloth="jute", knob="flat", trim=True), "horizon": dict(cab=("basket", "night"), r=1.8, skin="coat", cloth="basket", knob="flat", trim=False),
    "pulsar": dict(cab=("stripe", "dusk"), r=1.2, skin="levant", cloth="stripe", knob="dome", trim=True), "lander": dict(cab=("punched", "steel"), r=2.6, cut=True, skin="paint", cloth="punched", knob="knurl", trim=False, deep=9),
    "orrery": dict(cab=("graphite", "day"), r=1.8, skin="charcoal", cloth="jute", knob="flat", trim=True), "regolith": dict(cab=("wire", "steel"), r=1.2, skin="paint", cloth="wire", knob="collar", trim=False),
    "singularity": dict(cab=("jute", "night"), r=4.6, skin="coat", cloth="basket", knob="flat", trim=True), "deepfield": dict(cab=("punched", "steel"), r=1.2, skin="coat", cloth="punched", knob="knurl", trim=False, metal=True),
    # on a face instead of a grille: `face` is the method that makes the head
    "face-umbra": dict(cab=("jute", "night"), face="umbra", r=5.0, skin="coat", cloth="jute", trim=True), "face-horizon": dict(cab=(None, "grate"), face="horizon", r=3.4, cut=True, skin="coat", cloth="basket", trim=False),
    "face-orrery": dict(cab=("jute", "dusk"), face="orrery", r=2.2, skin="coat", cloth="jute", trim=True), "transit": dict(cab=("basket", "day"), face="transit", r=6.0, skin="coat", cloth="basket", trim=True),
    "perigee": dict(cab=("wire", "steel"), face="perigee", r=6.5, skin="coat", cloth="punched", trim=False), "aurora": dict(cab=("stripe", "night"), face="aurora", r=2.4, skin="coat", cloth="stripe", trim=False),
    "comet": dict(cab=(None, "grate"), face="comet", r=3.2, cut=True, skin="coat", cloth="punched", trim=False),
}
COLOURS.update({"face-umbra": COLOURS["umbra"], "face-horizon": COLOURS["horizon"], "face-orrery": COLOURS["orrery"], "transit": "ffb648", "perigee": "ff5f7a",
                "aurora": "5fe88a", "comet": "8fc8ff"})


SMALL = .86      # the heads without a handle, on a cabinet (owner, 2026-12-23: "those styles tend to be a little smaller")
CHANNELS = {"green": "30e060", "amber": "ff9c1c", "red": "ff2418", "blue": "3a86ff"}


# ---- pictures -------------------------------------------------------------------------------------------------------


def render(name, stack, args, tex, out):
    from PIL import Image
    from scipy.ndimage import gaussian_filter
    rig = Rig(COLOURS[name], tex, os.path.join(out, "cache"), CHANNELS[args.channel])
    z = 1.4
    if stack:
        rig.raking = .42
        if args.first:
            getattr(rig, "cab_" + name)(z)
            rig.feet(CAB_W, CAB_D, z)
        else: rig.tame_cab(z, LOOKS[name], name.replace("face-", ""))
        z += CAB_H + 1.4
    before = set(rig.scene.objects)
    if args.first or "face" in LOOKS[name]:
        W, D, H = getattr(rig, name if args.first else LOOKS[name]["face"])(z)
        rig.feet(W, D, z)
    else:
        getattr(rig, "tame_" + name)(z, LOOKS[name])
        W, D, H = rig.size
    if stack:      # its front a little behind the cabinet's; the heads without a handle a little smaller than the rest, so narrower than it
        k = SMALL if not args.first and "face" in LOOKS[name] else 1.0
        put = Matrix.Translation((0, (D * k - CAB_D) / 2 + 1.2, z - 1.4)) @ Matrix.Scale(k, 4) @ Matrix.Translation((0, 0, 1.4 - z))
        for ob in set(rig.scene.objects) - before:
            if ob.parent is None: ob.matrix_basis = put @ ob.matrix_basis
    ra.WIDTH_PX = args.px
    gs.studio(rig.scene, None, 0, 0, None)
    s = rig.scene
    s.render.engine, s.cycles.device, s.cycles.samples, s.cycles.use_denoising = "CYCLES", "CPU", args.samples, True
    s.cycles.max_bounces, s.cycles.transmission_bounces, s.cycles.transparent_max_bounces = 8, 8, 8
    s.render.film_transparent = True
    if args.threads: s.render.threads_mode, s.render.threads = "FIXED", args.threads
    s.view_settings.view_transform, s.view_settings.look = "AgX", "AgX - Punchy"
    s.render.image_settings.file_format, s.render.image_settings.color_mode, s.render.image_settings.color_depth = "PNG", "RGBA", "16"
    base = os.path.join(out, name + ("-stack" if stack else "") + ("" if args.channel == "green" else "-" + args.channel))
    ra.render(s, base + ".png")
    # what's lit alone, for its bloom
    s.world.node_tree.nodes["Background"].inputs[1].default_value = 0
    for ob in s.objects:
        if ob.type == "LIGHT" and ob not in getattr(rig, "keep_on", []): ob.hide_render = True
    s.render.resolution_percentage, s.cycles.samples = 50, 12
    ra.render(s, base + "-light.png")
    im = Image.open(base + "-light.png").convert("RGBA")
    a = np.asarray(im).astype(np.float32) / 255
    a = a[..., :3] * a[..., 3:]
    a = np.clip(a - .06, 0, 1)
    k = args.px / 1500 * .5 * (1 if not stack else 1)
    g = sum(w * np.stack([gaussian_filter(a[..., c], q * k) for c in range(3)], -1) for q, w in ((4, .22), (14, .22), (42, .20)))
    Image.fromarray((np.clip(g, 0, 1) * 255 + .5).astype(np.uint8)).save(base + "-bloom.png")
    print("rendered", base, flush=True)


def shown(base, width=None, bg=(9, 10, 13)):
    """The render over the app's dark, with its bloom"""
    from PIL import Image
    a = Image.open(base + ".png")
    a = np.asarray(a).astype(np.float32)
    a /= 65535 if a.max() > 255 else 255
    pad = a.shape[1] // 40
    a = np.pad(a, ((pad, pad), (pad, pad), (0, 0)))
    b = Image.open(base + "-bloom.png").resize((a.shape[1] - 2 * pad, a.shape[0] - 2 * pad), Image.BICUBIC)
    b = np.pad(np.asarray(b).astype(np.float32) / 255, ((pad, pad), (pad, pad), (0, 0)))
    c = a[..., :3] * a[..., 3:] + np.array(bg) / 255 * (1 - a[..., 3:])
    im = Image.fromarray((np.clip(1 - (1 - c) * (1 - b), 0, 1) * 255 + .5).astype(np.uint8))
    return im if width is None else im.resize((width, round(im.height * width / im.width)), Image.LANCZOS)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=["render", "sheet"])
    ap.add_argument("out")
    ap.add_argument("names", nargs="*")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--stack", action="store_true", help="on its cabinet")
    ap.add_argument("--channel", choices=list(CHANNELS), default="green", help="the channel light's colour")
    ap.add_argument("--first", action="store_true", help="the first round, before it was toned down")
    ap.add_argument("--samples", type=int, default=48)
    ap.add_argument("--px", type=int, default=1500)
    ap.add_argument("--threads", type=int, default=0, help="to run several at once")
    ap.add_argument("--cols", type=int, default=2)
    ap.add_argument("--cell", type=int, nargs=2, default=(1100, 480))
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    os.makedirs(os.path.join(out, "cache"), exist_ok=True)
    if args.action == "render":
        tex = gs.make_textures(os.path.join(out, "cache"))
        for n in args.only or COLOURS: render(n, args.stack, args, tex, out)
        return
    from PIL import Image
    path, names, (cw, ch) = args.names[0], args.names[1:] or list(COLOURS), args.cell
    s = Image.new("RGB", (args.cols * cw, -(-len(names) // args.cols) * ch), (9, 10, 13))
    for i, n in enumerate(names):
        im = shown(os.path.join(out, n + ("-stack" if args.stack else "")))
        im.thumbnail((cw - 10, ch - 10), Image.LANCZOS)
        s.paste(im, (i % args.cols * cw + (cw - im.width) // 2, i // args.cols * ch + (ch - im.height) // 2))
    s.save(path)


if __name__ == "__main__":
    main()
