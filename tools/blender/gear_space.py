# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The amps NAM models show and the cabinets IRs show, out of the same space as the pedals and the logo (owner, 2026-12-23;
Architecture decisions log 62 to 64): heads, a combo (two 12s, or one) and a half stack of each, a full stack of a few, and cabinets in nine sizes.

    python3 tools/blender/gear_space.py render OUTDIR [--only ID ...] [--drafts] [--skip-done] [--shard K/N] [--samples N] [--scale S]
    python3 tools/blender/gear_space.py sheet OUTDIR PICTURE ID ... [--cols N] [--cell W H] [--channel green|amber|red|blue]
    python3 tools/blender/gear_space.py install OUTDIR [--only ID ...]

ids: lhead-<n>, lcombo-<n>, lstack-<n>, lfull-<n> (n: the amp's place in AMPS), l<size>-<n> (CABS). An amp is a plain dark enclosure with
one idea out of space, lit in one colour, as a pedal has its glyph; the first seven are one clean face without a handle, the
others a grille over a panel. The cabinets are nearly ordinary: cloth of every darkness, steel mesh, punched black sheet (no bars: owner); no light, no
name on them. Built from gear_studio.py's parts, light and camera.

An amp's image is the amp unlit, its knobs without their pointers. Its parts: "-lights" (all it lights, in its own colours,
which the UI adds while the block is on), "-glow" (the channel LED's light, in white, added in the channel's colour),
"-pointer" (the first knob's).
Units: cm, the front facing -y.
"""
import argparse
import json
import math
import os
import shutil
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
VALUES = (.62, .5, .42, .66, .55)      # where a sheet's knobs stand
KNOBS = ("Input", "Bass", "Middle", "Treble", "Output")      # what they turn on a NAM block
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
RADIUS = {"10": 12.2, "12": 14.4, "15": 18.2}      # a speaker's, by its inches
WHITE = (.86, .85, .82)      # the white amps: a little warm, and dull enough for a dark window
SEEN = .987      # how big it looks from the front, being a little behind it


def seen_at(x, z, depth, top, size):
    """Where a thing `depth` behind the front has to be to look as if it were at x, z on it (gear_studio.studio()'s camera, which
    looks down a little; top, size: the gear's height and longer side). So the margins round a speaker look even"""
    far, eye = 4.6 * size, top + .42 * size
    k = far / (far + depth)
    return x / k, eye + (z + .4 - eye) / k      # .4: the opening's foot is hidden a little by its frame


def opening(ow, R=RADIUS["12"], gap=4.0):
    """How high the front of two speakers side by side is, for the same margin over and under them as beside them (owner,
    2026-12-23: "if a speaker has 3 inches between its edge and the side of the cab, you'll have 3 inches on the top side too")"""
    r = R * SEEN
    return 2 * r + (ow - 4 * r - gap), r + gap / 2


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
    def __init__(self, colour, tex, cache):
        super().__init__(tex, cache)
        p = ra.principled
        self.light, self.raking = hx(colour), .42
        self.sockets, self.lamps = [], []      # what's lit: (emission strength socket, its strength), and the lights it throws
        self.knobs, self.pointers = [], []      # (x, y, z, radius); the objects that turn
        self.power_at = self.led_at = self.led_lit = None
        self.dot = .085      # the dots round the knobs, unlit
        self.low = 0.0      # a combo's: how much of the box is under what a head has
        self.up = False      # its controls on top, facing up
        self.dark = None      # how high the part is that its light doesn't reach, if any: no need to render it lit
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
        self.ink = self.tagink = p("ink", hx("b9b8b2"), roughness=.5)      # on the panel; on the front
        self.dim = p("dim", hx("6d6f75"), roughness=.5)
        self.off = p("off", (.045, .046, .05), roughness=.5)      # a dot that isn't lit
        self.lit, self.soft, self.hot = self.glow(1.25), self.glow(.4), self.glow(2.3, white=.55)
        c = [v + (1 - v) * .75 for v in self.light]
        self.black = p("plaque", (.004, .004, .0045), roughness=.45)
        self.gold = p("goldcap", hx("a68c5c"), metallic=1.0, roughness=.3)
        self.ptr = p("pointer", c, roughness=.5)
        ra.bsdf(self.ptr).inputs["Emission Color"].default_value, ra.bsdf(self.ptr).inputs["Emission Strength"].default_value = (*c, 1), .75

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
            out = gs.math_node(nt, "MULTIPLY", a.outputs["Fac"], strength)
            nt.links.new(out, b.inputs["Emission Strength"])
            self.sockets.append((out.node.inputs[1], strength))
        else: self.sockets.append((b.inputs["Emission Strength"], strength))
        return m

    # ---- what every head has

    def dial(self, i, x, z, y, r=1.75, style="flat", label=True, below=False, name=None):
        """A knob, its pointer (rendered by itself), the dots round it, which the UI lights up to the value, and its name"""
        if self.up: return
        m = self.m
        if style == "collar":
            gs.lathe("collar", [(r * 1.06, 0), (r * 1.06, .3), (r * 1.0, .34)], x, y, z, self.lit)
            gs.lathe("dial", [(r, .1), (r, 1.25), (r * .93, 1.42), (r * .3, 1.45)], x, y, z, m.satin)
            top = 1.45
        elif style == "knurl":
            gs.lathe("dial", [(r, .05), (r, 1.5), (r * .93, 1.62)], x, y, z, m.gunmetal, flute=(44, .06, .2, 1.4), auto=40)
            gs.lathe("dial_edge", [(r * .95, 1.58), (r * .87, 1.72)], x, y, z, m.nickel, cap1=False)
            gs.lathe("dial_top", [(r * .87, 1.7), (r * .86, 1.72)], x, y, z, m.satin)
            top = 1.72
        elif style == "gold":      # black, its top a gold disc
            gs.lathe("dial", [(r, .05), (r * .97, 1.3), (r * .9, 1.45)], x, y, z, m.black, flute=(36, .05, .2, 1.2), auto=40)
            gs.lathe("dial_top", [(r * .80, 1.42), (r * .80, 1.50), (r * .76, 1.54), (.02, 1.54)], x, y, z, self.gold)
            top = 1.55
        elif style == "dome":
            gs.lathe("dial", [(r, .05), (r * .98, .5)] + [(r * .96 * math.cos(a), .5 + .75 * math.sin(a)) for a in np.linspace(.15, 1.45, 8)], x, y, z, m.satin, auto=60)
            top = 1.27
        else:        # flat: a wide low disc, its edge catching the light
            gs.lathe("dial", [(r, .05), (r, .95)], x, y, z, m.black)
            gs.lathe("dial_edge", [(r, .92), (r * .95, 1.04)], x, y, z, m.steel, cap1=False)
            gs.lathe("dial_top", [(r * .95, 1.03), (r * .1, 1.05)], x, y, z, self.cap)
            top = 1.06
        self.knobs.append((x, y - top - .03, z, r))
        self.pointers.append([ribbon([(x, z + r * q) for q in (.32, .60, .88)], .17, y - top - .03, self.ptr)])
        for k in range(11):
            t = -135 + 27 * k
            dx, dz = arc(x, z, r * 1.36, t, t, 1)[0]
            discs([dx], [dz], self.dot, y - .012, self.off)
        if label: ra.text(name or NAMES[i], self.med, .92 if r > 1.6 else .76, x, y - .01, z + (-1 if below else 1) * (r + 1.62), self.ink, spacing=1.22)

    def led(self, x, z, y, r=.42, label=True):
        """The channel light: the UI lights it in the colour the model's file names (owner, 2026-12-23): "green", "red"..."""
        gs.lathe("led_bezel", [(r * 1.75, 0), (r * 1.75, .14), (r * 1.55, .26), (r * 1.12, .26), (r * 1.05, .05)], x, y, z, self.m.nickel, cap1=False)
        m = ra.principled("led", (.05, .052, .056), roughness=.12, coat=.6)
        self.led_at, self.led_lit = (x, y - .4, z, r), ra.bsdf(m).inputs["Emission Strength"]
        ra.bsdf(m).inputs["Emission Color"].default_value, self.led_lit.default_value = (1, 1, 1, 1), 0
        gs.lathe("led", [(r * 1.05 * math.cos(a), .12 + .42 * math.sin(a)) for a in np.linspace(0, 1.5, 10)], x, y, z, m)
        if label: ra.text("CHANNEL", self.med, .72, x, y - .01, z + 2.4, self.ink, spacing=1.2)

    def power(self, x, z, y, r=.95, label=True, led=(-4.9, 0)):
        """A push button in a lit ring: the lamp and the switch in one; the channel light beside it"""
        if self.up: return
        if led: self.led(x + led[0], z + led[1], y, label=label)
        self.power_at = (x, y - .5, z, r * 1.42)
        gs.lathe("bezel", [(r * 1.42, 0), (r * 1.42, .16), (r * 1.32, .26), (r * 1.22, .26)], x, y, z, self.m.nickel, cap1=False)
        gs.lathe("ring", [(r * 1.24, .16), (r * 1.02, .2)], x, y, z, self.lit)
        gs.lathe("button", [(r, .1), (r, .5), (r * .9, .6), (r * .1, .56)], x, y, z, self.cap)
        if label: ra.text("POWER", self.med, .72, x, y - .01, z + r * 1.42 + 1.05, self.ink, spacing=1.2)

    def input(self, x, z, y, label=True):
        if self.up: return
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
        # the meteor: where the logo has it, its tail past the rim
        at = 45
        d = np.array([math.sin(math.radians(at)), math.cos(math.radians(at))])
        tail, tip = 13.2 * s, 5.3 * s
        p = np.array([mx, zc]) + d * (tail + (tip - tail) * t)[:, None]
        ym = y - 2.75 * s
        ribbon(p, s * (.03 + .52 * t ** 1.5), ym, self.glow(3.2, .75, True), .12 + .88 * t ** 1.3)
        hit = np.array([mx, zc]) + d * tip
        discs([hit[0]], [hit[1]], .34 * s, ym - .01, self.glow(4, .85), n=30)
        for g, l in ((-62, 1.7), (-38, 2.5), (-20, 1.9), (21, 2.0), (40, 2.6), (64, 1.6)):
            e = arc(hit[0], hit[1], 1, at + g, at + g, 1)[0] - hit
            ribbon([hit + e * q for q in np.linspace(.65 * s, l * s, 12)], s * np.linspace(.13, .02, 12), ym - .005, self.glow(2.0, .35, True), np.linspace(1, .15, 12))
        ld = bpy.data.lights.new("strike", "POINT")
        ld.energy, ld.color, ld.shadow_soft_size = 1500 * s * s, self.light, .3 * s
        ob = bpy.data.objects.new("strike", ld)
        ob.location = (hit[0], ym - 1.3 * s, hit[1])
        bpy.context.collection.objects.link(ob)
        self.lamps.append(ob)

    # ---- the heads: what fills a head's front. (z0: its underside)

    def umbra(self, z0):
        """The logo's moon and meteor, small, before the name as in the logo (owner, 2026-12-23: the moon was the volume knob, "super
        clever", but "it looks weird in practice"; then, a picture as big as the front, "far too big")"""
        W, D, H = 72, 26, 25
        ow, oh, zc = self.box(W, D, H, z0, 5.0, self.coat, frame=.9, recess=2)
        y = -D / 2 + .55
        slab(ow - .1, oh - .1, 4.05, y + 1, y, 0, zc, self.face)
        s, kz = .34, zc - 4.4
        mx, mz = -27.4, zc + 5.4
        self.moon(mx, mz, y, s)
        self.name("UMBRA", mx + 6.4, mz, y, 2.1)
        self.input(-27.2, kz, y)
        for i in range(5): self.dial(i, -16.4 + i * 8.2, kz, y, 1.95)
        self.power(27.4, kz, y, .95, led=(-5.2, 0))
        return W, D, H

    def horizon(self, z0):
        """A planet's edge from orbit: air lit along it, stars over it, the knobs in line with it"""
        W, D, H = 72, 26, 15 if self.low else 24
        ow, oh, zc = self.box(W, D, H, z0, 3.4, self.coat, frame=1.0, recess=4, cut=True)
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
        # (owner, 2026-12-23: "the tubes look upside down": the base plain to see at the foot, the round top inside the window)
        foot, dome = z + .20 * h, z + h - r * .95
        wall = [(r * .74, foot), (r * .80, foot + .07 * h), (r, foot + .17 * h), (r, dome)] + [(r * math.cos(a), dome + .95 * r * math.sin(a)) for a in np.linspace(.15, 1.56, 12)]
        gs.bridge("glass", [ring(*q) for q in wall], glass)
        gs.bridge("base", [ring(r * .98, z - 1.5), ring(r * .98, foot - .25), ring(r * .90, foot), ring(r * .70, foot + .05)], ra.principled("bakelite", (.05, .038, .032), roughness=.35, coat=.3), auto=40)
        gs.bridge("collar", [ring(r * 1.01, foot - .75), ring(r * 1.01, foot - .45)], self.m.steel, auto=40)
        top = dome + .1 * r
        for s in (-1, 1): gs.plate("anode", .30 * r, top - foot - .16 * h, .2, y + .3, y - .5, x + s * .40 * r, (top + foot + .16 * h) / 2, self.anode, .1)
        gs.plate("mica", 1.25 * r, .12, .05, y + .4, y - .4, x, top + .1, self.anode, .03)
        rod([(x, y - .85, foot + .12 * h), (x, y - .85, top - .06 * h)], .10, self.glow(7, .12))
        line = np.array([(x - q, zz) for q, zz in wall] + [(x + q, zz) for q, zz in wall[::-1]])      # the glass's edge, catching it
        fade = np.clip((line[:, 1] - foot) / (.3 * h), .15, 1)
        ribbon(line, .07, y - r, self.glow(.55, .1, True), fade)
        a, q = np.meshgrid(np.linspace(0, TAU, 49), np.linspace(0, 1, 20))      # and the glow round it, brightest low in the glass
        i, j = np.meshgrid(np.arange(48), np.arange(19))
        c = (j * 49 + i).ravel()
        v = np.stack([x + 1.75 * r * q * np.cos(a), np.full(a.shape, y - r - .1), z + .47 * h + .56 * h * q * np.sin(a)], -1).reshape(-1, 3)
        self.air(v, np.stack([c, c + 1, c + 50, c + 49], -1), ((.55 * np.exp(-(q / .30) ** 2) + .36 * np.exp(-(q / .60) ** 2)) * (1 - q)).ravel())
        ld = bpy.data.lights.new("heater", "POINT")
        ld.energy, ld.color, ld.shadow_soft_size = 2600, self.light, .4
        for zz in (z + h * .34, z + h * .50, z + h * .64):      # all up the plates
            ob = bpy.data.objects.new("heater", ld)
            ob.location = (x, y - .72 * r, zz)
            bpy.context.collection.objects.link(ob)
            self.lamps.append(ob)

    def orrery(self, z0):
        """Orbits round the power button; each knob is a planet on its own"""
        W, D, H = 72, 26, 24
        ow, oh, zc = self.box(W, D, H, z0, 2.2, self.coat, frame=1.1, recess=2)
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

    def plain(self, z0, W, H, r, cut=False, frame=.9):
        ow, oh, zc = self.box(W, 26, H, z0, r, self.coat, frame=frame, recess=2, cut=cut)
        y = -13 + .6
        slab(ow - .1, oh - .1, min(max(r - frame * (2 - math.sqrt(2) if cut else 1), .15), oh / 2 - .2), y + 1, y, 0, zc, self.face, cut)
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

    def aurora(self, z0):
        """Curtains of light, in fine upright lines"""
        W, H = 72, 14.5 if self.low else 25
        ow, oh, zc, y = self.plain(z0, W, H, 2.4)
        base, n = zc + (3.2 - oh / 2 if self.low else .6), 150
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

    # ---- the second round (owner, 2026-12-23: the first was "a little bit too out there, especially the cabinets"; heads
    # "about 50% closer to normal", cabinets "80-90%"): ordinary heads, a grille over a panel with its knobs in a row, the
    # idea one small lit thing on the grille; ordinary 4x12s, cloth or steel, that share only their head's shape and trim

    def box(self, W, D, H, z0, r, mat, frame=1.2, recess=2.0, cut=False, edge=.5, lip=.12):
        """A head's enclosure, or in a combo one with its speakers under the head's front: the head's opening, either way"""
        if not self.low: return enclosure(W, D, H, z0, r, mat, frame, recess, cut, edge, lip)
        L, look, F = self.low, self.look, -D / 2
        enclosure(W, D, H + L, z0 - L, r, mat, frame, 12, cut, edge, lip)
        ow, oh, zc = W - 2 * frame, H - 2 * frame, z0 + H / 2
        slab(ow, frame + .3, .1, F + 11, F + .15, 0, z0 + frame / 2 - .1, mat, edge=.2)      # between them
        slab(ow, oh / 2, .1, F + max(recess, 2.8) + .6, F + max(recess, 2.8) + .4 if recess > 2 else F + 1.1, 0, zc - oh / 4, mat)      # behind the face's lower corners
        top, bot = z0 - .25, z0 - L + frame
        y, cz, h = F + 1.7, (top + bot) / 2, top - bot
        _, sx = opening(ow)
        at = [seen_at(k * sx, cz, 4.2, z0 + H, max(W, H + L)) for k in (-1, 1)]
        c, light = look["cab"]
        R = RADIUS["12"]
        q = max(r - frame * (2 - math.sqrt(2) if cut else 1), .5)      # the box's own corners
        self.grille(ow - .4, h - .3, q, cut, y, cz, FRONTS[light](self, c), [(a, b - cz) for a, b in at], TONES[light], R)
        if look.get("trim"): self.rim(ow - .7, h - .6, q, cut, y - .2, cz, .15, self.trim)
        if c and look.get("ring"):
            for a, b in at: self.ring(a, b + .4, y, R)
        return ow, oh, zc

    def ring(self, x, z, y, R):
        u = arc(x, z, R + .1, 0, 360, 200)
        rod(np.stack([u[:, 0], np.full(200, y - .02), u[:, 1]], -1), .12, self.trim)

    def cover(self, name):
        if name == "coat": return self.coat
        t, col, size, bump, rough, depth, coat = {**gl.SKINS, **SKINS}[name]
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

    def sheet(self, pitch=1.15, hole=.40):
        """Black sheet metal punched with round holes in staggered rows (owner, 2026-12-23: "black sheet of metal, perforated grill
        with holes", in place of bars)"""
        m = ra.principled("sheet", (.0135, .0137, .0145), roughness=.38, metallic=.35)
        nt = m.node_tree
        at, xyz = nt.nodes.new("ShaderNodeNewGeometry"), nt.nodes.new("ShaderNodeSeparateXYZ")
        nt.links.new(at.outputs["Position"], xyz.inputs[0])
        def to_hole(dx, dz):      # how far from the middle of the nearest hole of every other row
            a = [gs.math_node(nt, "PINGPONG", gs.math_node(nt, "ADD", xyz.outputs[k], 500 * step + off), step / 2) for k, step, off in (("X", pitch, dx), ("Z", pitch * math.sqrt(3), dz))]
            return gs.math_node(nt, "SQRT", gs.math_node(nt, "ADD", gs.math_node(nt, "MULTIPLY", a[0], a[0]), gs.math_node(nt, "MULTIPLY", a[1], a[1])))
        d = gs.math_node(nt, "MINIMUM", to_hole(0, 0), to_hole(pitch / 2, pitch * math.sqrt(3) / 2))
        # the holes' edges are rounded a little
        ra.bump_from(m, gs.ramp(nt, d, hole, hole + .09, 0, 1), .8, .06)
        clear, mix, path = (nt.nodes.new("ShaderNode" + k) for k in ("BsdfTransparent", "MixShader", "LightPath"))
        see = gs.math_node(nt, "LESS_THAN", d, hole)
        nt.links.new(gs.math_node(nt, "MAXIMUM", see, gs.math_node(nt, "MULTIPLY", path.outputs["Is Shadow Ray"], .88)), mix.inputs[0])
        nt.links.new(ra.bsdf(m).outputs[0], mix.inputs[1]); nt.links.new(clear.outputs[0], mix.inputs[2])
        nt.links.new(mix.outputs[0], nt.nodes["Material Output"].inputs["Surface"])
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

    def grille(self, w, h, r, cut, y, cz, mat, speakers=(), tone=.02, R=14.4):
        """Cloth stretched over a board, or a steel sheet, the front at y"""
        sl = 2 - math.sqrt(2) if cut else 1
        loops = [[(x, y + .9, cz + z) for x, z in outline(w / 2, h / 2, r, cut)]]
        for i in range(7):
            a = i / 6 * pi / 2
            k = .5 * (1 - math.cos(a))
            loops.append([(x, y + .5 * (1 - math.sin(a)), cz + z) for x, z in outline(w / 2 - k, h / 2 - k, max(r - k * sl, .05), cut)])
        gs.bridge("cloth", loops, mat, False)
        slab(w - .2, h - .2, r, y + 6.2, y + 6.0, 0, cz, self.deep, cut)
        if speakers:
            for m, v in ((self.m.cone, tone), (self.m.gasket, tone * 1.7)): ra.bsdf(m).inputs["Base Color"].default_value = (v, v, v, 1)
        for x, z in speakers: gs.speaker(x, y + 3.0, cz + z, R, self.m)

    def amp(self, z0, look):
        """A head as heads are: covering, handle, a grille over the control panel. Returns the grille's box and front"""
        if self.low: return self.combo_amp(z0, look)
        W, D, H = 70, 26, 26.5
        r, cut, fr = look["r"], look.get("cut", False), 1.7
        ow, oh, zc = self.box(W, D, H, z0, r, self.cover(look["skin"]), frame=fr, recess=look.get("deep", 4), cut=cut, edge=.8, lip=.25)
        F, bot, top = -D / 2, zc - oh / 2, zc + oh / 2
        r_in = max(r - fr * (2 - math.sqrt(2) if cut else 1), .15)
        ph, y = 8.9, F + 1.0
        back = F + look.get("deep", 4)
        slab(ow, oh, r_in, back, back - .2, 0, zc, self.deep, cut)
        self.panel(ow, bot + ph / 2 + .05, ph, F, y, r_in, cut, look)
        self.row(bot + 3.95, y, look)
        gs.strap_handle(z0 + H, 18, self.m, gs.vinyl(self.tex, "060606", 7.0, .3), self.m.gunmetal, depth=2.6, rise=1.7)
        for sx in (-1, 1): gs.foot(sx * (W / 2 - 7), -D / 2 + 4.5, z0, self.m)
        self.size = (W, D, H)
        gb = bot + ph + .35
        return ow, gb, top, F + 1.6, r_in, cut

    def panel(self, ow, cz, ph, F, y, r_in, cut, look, top=False):
        """The control panel: the box's corners at its foot (or its top), square where it meets the grille"""
        sl = 2 - math.sqrt(2) if cut else 1
        def edge(k):
            box = outline((ow - .1) / 2 - k, ph / 2 - k, max(min(r_in, ph / 2 - .2) - k * sl, .02), cut, side=1)
            grille = outline((ow - .1) / 2 - k, ph / 2 - k, max(.12 - k, .02), False, side=1)
            return [g if (i < len(box) // 2) != top else b for i, (b, g) in enumerate(zip(box, grille))]
        loops = [[(x, F + 3.5, cz + z) for x, z in edge(0)]]
        for i in range(5):
            k = .08 * (1 - math.cos(i / 4 * pi / 2))
            loops.append([(x, y + .08 * (1 - math.sin(i / 4 * pi / 2)), cz + z) for x, z in edge(k)])
        gs.bridge("panel", loops, self.plate if look.get("metal") else self.face, auto=40)

    def row(self, kz, y, look):
        """The controls: the jack, the knobs, the channel light and the power button"""
        xs, jack, power, led, r = self.places(look)
        self.input(jack, kz + .1, y)
        signs, self.kz = look.get("signs", False), (y, kz)
        for i, x in enumerate(xs):
            self.dial(i, x, kz, y, r, look.get("knob", "flat"), label=not signs)
            if signs: ra.text(NAMES[i], self.med, .62, x, y - .01, kz - 3.1, self.ink, spacing=1.2)
        self.power(power, kz + .1, y, .85, led=(led, 0))

    def places(self, look):
        """Along the panel: the knobs, the jack, the power button, how far from it the channel light is; a knob's radius"""
        if self.low and look.get("solo"): return [-10.6 + i * 4.9 for i in range(5)], -16.4, 16.9, -3.9, 1.55
        return [-16.4 + i * 8.2 for i in range(5)], -26.6, 26.8, -5.0, 1.85

    # ---- the combos (owner, 2026-12-23): "typically combo amps have their controls all the way at the top if they're on the
    # front, or they're on the top facing upwards, which would not be viewable from the front very well which is perfectly fine"

    def combo(self, z0, look):
        """The amp and two 12s in one box: its controls along the top of the front, or on top (`up`); under them its figure, on
        the speakers' own cloth or on a band over them"""
        self.up = look.get("up", False)
        if "face" in look and look.get("band"):      # its face, lower, over the speakers
            W, frame = {"horizon": (72, 1.0), "aurora": (72, .9)}[look["face"]]
            self.low = LOW = opening(W - 2 * frame)[0] + frame + .25
            W, D, H = getattr(self, look["face"])(z0 + LOW)
            H += LOW
            if self.up: self.led(*{"horizon": (W / 2 - 5.0, z0 + LOW + 2.6, -D / 2 + .75), "aurora": (-W / 2 + 3.6, z0 + H - 3.3, -D / 2 + .6)}[look["face"]], label=False)
            self.feet(W, D, z0)
        elif "face" in look:
            self.low = 1
            getattr(self, "combo_" + look["face"])(z0, look)
            W, D, H = self.size
            self.feet(W, D, z0)
        else:
            self.low = 1
            getattr(self, "front_" + look["front"])(z0, look)
            W, D, H = self.size
            for sx in (-1, 1): gs.foot(sx * (W / 2 - 7), -D / 2 + 4.5, z0, self.m)
        if self.up: self.controls_on_top(z0 + H, D, look)
        self.up = False
        self.size = (W, D, H)

    def combo_amp(self, z0, look):
        """A combo's box, panel and speakers, the speakers' front no higher than they need. Returns the place for its figure as
        amp() does its box: that front, or the plate over it"""
        solo = look.get("solo")      # one speaker: its front is square, the margin even all round
        W, D = 43 if solo else 70, 27
        face = "face" in look
        r, cut, fr = look["r"], look.get("cut", False), 1.0 if face else 1.7
        tall = look.get("tall", 0)      # the panel's part under its knobs, where its figure is
        ph, plate = 0 if self.up else 8.9 + tall, look.get("plate", 0)
        if plate is True: plate = 9.6
        h, sx = opening(W - 2 * fr) if not solo else (W - 2 * fr, 0)
        H = 2 * fr + ph + (.35 if ph else 0) + plate + h
        ow, oh, zc = enclosure(W, D, H, z0, r, self.cover(look["skin"]), frame=fr, recess=12, cut=cut, edge=.8, lip=.25)
        F, bot, top = -D / 2, zc - oh / 2, zc + oh / 2
        r_in = max(r - fr * (2 - math.sqrt(2) if cut else 1), .15)
        y, R = F + 1.6, RADIUS["12"]
        curve = 2.1 if look.get("brow") else 0      # the panel's lower edge a curve: it's this much shorter at the sides
        if ph:
            self.panel(ow, top - (ph - curve) / 2 - .05, ph - curve, F, F + 1.0, r_in, cut, look, top=True)
            self.row(top - 8.9 + 3.95, F + 1.0, look)
            self.below = top - ph, F + 1.0
        g, cz = bot + h, bot + h / 2      # the speakers' front: its top, its middle
        if "front" in look: self.dark = g - 16
        self.spots = [seen_at(k * sx, cz, 4.1, z0 + H, W) for k in ((0,) if solo else (-1, 1))]
        q, c, light = max(min(r_in, 6), .4), *look["cab"]
        self.grille(ow - .4, h + curve - .1, q, cut, y, cz + curve / 2, FRONTS[light](self, c), [(a, b - cz - curve / 2) for a, b in self.spots], TONES[light], R)
        slab(ow, oh, r_in, F + 10, F + 9.8, 0, zc, self.deep, cut)
        if look.get("trim") or look.get("piping"): self.rim(ow - .65, h - .35, q, cut, y - .15, cz, .22 if look.get("piping") else .14, self.trim)
        if not face and not self.up: gs.strap_handle(z0 + H, 18, self.m, gs.vinyl(self.tex, "060606", 7.0, .3), self.m.gunmetal, depth=2.6, rise=1.7)
        self.size = (W, D, H)
        if self.up and look.get("front") != "deepfield" and plate:      # on a small plate, as the name is
            slab(1.9, 1.9, .3, y + .3, y - .62, -ow / 2 + 1.9, g + 1.65, self.black, edge=.04)
            self.led(-ow / 2 + 1.9, g + 1.65, y - .62, .34, label=False)
        elif self.up: self.led(-ow / 2 + 3.4, (g if plate else bot) + 2.15, y - .02, label=False)
        return ow, g if plate else bot, g + plate, y, r_in, cut

    def controls_on_top(self, zt, D, look):
        """The panel let into the box's top, its knobs standing up: from the front, a row of them along the edge"""
        before, self.up = set(self.scene.objects), False
        led = self.led_at, self.led_lit
        xs, jack, power, _, r = self.places(look)
        slab(2 * power + 8.4 if not look.get("solo") else 38, 9.6, .8, 0, -.12, 0, 0, self.face)      # built upright, then laid down
        self.input(jack, 0, -.12)
        for i, x in enumerate(xs): self.dial(i, x, -.5, -.12, r, look.get("knob", "flat"))
        self.power(power, 0, -.12, .95, led=None)
        self.led_at, self.led_lit = led
        lay = Matrix.Translation((0, -D / 2 + 7.0, zt)) @ Matrix.Rotation(-pi / 2, 4, "X")
        for q in self.pointers:      # which way they point can't be seen from the front
            for o in q: bpy.data.objects.remove(o, do_unlink=True)
        for o in set(self.scene.objects) - before:
            if o.parent is None: o.matrix_basis = lay @ o.matrix_basis
        self.pointers = []
        self.knobs = [(*(lay @ Vector((x, -.8, z))), 1.05) for x, y, z, r in self.knobs]
        x, y, z, r = self.power_at
        self.power_at = (*(lay @ Vector((x, -.4, z))), 1.05)

    def combo_umbra(self, z0, look):
        """The moon small, in the corner (owner, 2026-12-23: over a speaker "it would block the sound")"""
        box = self.combo_amp(z0, look)
        self.moon(-box[0] / 2 + 5.0, box[2] - 4.9, box[3] - .05, .34)
        self.name("UMBRA", -box[0] / 2 + 6.0, box[1] + 2.15, box[3] - .05, 1.2)

    def combo_orrery(self, z0, look):
        """An orbit round each speaker, at its edge (owner, 2026-12-23: no others, "cutting through the speaker")"""
        ow, gb, top, y, *_ = self.combo_amp(z0, look)
        dim, bright = self.glow(.5, 0, True), self.glow(1.5, .15, True)
        r, t = 15.5, np.linspace(0, 1, 300)
        for (sx, sz), clock in zip(self.spots, (38, 218)):      # half a turn apart, about to fly by each other between them (owner)
            ribbon(arc(sx, sz, r, 0, 360, 700), .07, y - .05, dim, .45)
            ribbon(arc(sx, sz, r, clock - 1170 / r, clock, 300), .06 + .13 * t ** 2, y - .06, bright, t ** 2.2)
            px, pz = arc(sx, sz, r, clock, clock, 1)[0]
            discs([px], [pz], .42, y - .08, self.hot, n=30)
        self.name("ORRERY", ow / 2 - 2.4, top - 2.6, y - .05, 1.2, "RIGHT")

    def combo_transit(self, z0, look):
        """The sun coming up over the panel's lower edge, under the knobs"""
        ow, gb, top, *_ = self.combo_amp(z0, look)
        foot, y = self.below
        for k in range(3):
            c = arc(0, foot - 4.2, 9.4 + .75 * k, -90, 90, 900)
            c = c[c[:, 1] > foot + .12]
            t = np.linspace(-1, 1, len(c))
            g = np.clip((1 - np.abs(t)) / .25, 0, 1)
            if k: self.fading(c, .06, .30 / k * g, y, 1.4, 0)
            else: self.fading(c, .10 + .12 * (1 - np.abs(t)), g * (.35 + .65 * np.exp(-((t - .25) / .5) ** 2)), y, 1.9, .2)
        self.name("TRANSIT", -ow / 2 + 4.6, foot + 2.2, y, 1.2)

    def front(self, box, look, inset=.35):
        """The usual front of a head: its cloth or steel, a trim round it, the name very small in its corner"""
        if self.low: return (box[1] + box[2]) / 2      # the speakers' cloth is all of it
        ow, gb, top, y, r_in, cut = box
        h, cz = top - gb - inset, (top + gb) / 2
        steel = gl.CLOTHS[look["cloth"]][4]
        self.grille(ow - inset, h, .5, False, y, cz, self.cloth(look["cloth"], None if steel else .02))
        if look.get("trim"): self.rim(ow - .55, h - .2, .5, False, y - .15, cz, .13, self.trim)
        return cz

    def tag(self, body, box, x=None):
        """The name, as small as a serial plate's"""
        ow, gb, top, y, r_in, cut = box
        ra.text(body, self.med, 1.12, ow / 2 - 2.0 if x is None else x, y - .05, gb + 1.75, self.tagink, align="RIGHT", spacing=1.4, extrude=.03)

    def front_umbra(self, z0, look):
        box = self.amp(z0, look)
        cz = self.front(box, look)
        if not self.low: self.moon(-box[0] / 2 + 9.0, cz - .15, box[3] - .05, .40)       # none on the combo (owner, 2026-12-23)
        self.tag("UMBRA", box)

    def front_horizon(self, z0, look):
        """The panel's top edge a shallow curve, lit"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        self.front(box, look)
        R, up = 330.0, 2.1
        x = np.linspace(-ow / 2 + .02, ow / 2 - .02, 300)
        s, foot = (-1, top + up) if self.low else (1, gb)       # a combo's panel is over the cloth: its lower edge
        z = foot + s * (up - R + np.sqrt(R * R - x * x))
        yy = y - .5
        lo = np.full(300, foot - s * .5)
        v = np.concatenate([np.stack([x, np.full(300, q), h], -1) for q, h in ((y + 1, z), (yy + .1, z), (yy, z - s * .1), (yy, lo))])
        a = np.concatenate([np.arange(299) + k * 300 for k in range(3)])
        raw(v, np.stack([a, a + 1, a + 301, a + 300], -1), self.face)
        f = np.exp(-(np.abs(x) / 17) ** 2.0)
        ribbon(np.stack([x, z], -1), .05 + .15 * f, yy - .02, self.glow(2.8, .45, True), .03 + .97 * f)
        ups = np.linspace(0, 2.2, 24)       # and the air over it, faint, on the cloth
        X, U = np.meshgrid(x, ups)
        grid_ = np.stack([X, np.full(X.shape, y - .06), z + s * U], -1).reshape(-1, 3)
        i, j = np.meshgrid(np.arange(299), np.arange(23))
        c = (j * 300 + i).ravel()
        self.air(grid_, np.stack([c, c + 1, c + 301, c + 300], -1), (.34 * np.exp(-U / .5) * (1 - U / 2.2) * f).ravel())
        self.tag("HORIZON", (ow, gb if self.low else top - 3.4, top, y, 0, False))

    def air(self, v, f, g):
        """Light and nothing else: adds to what's behind it"""
        m = bpy.data.materials.new("air")
        m.use_nodes = True
        nt = m.node_tree
        a, e, t, s = (nt.nodes.new("ShaderNode" + k) for k in ("Attribute", "Emission", "BsdfTransparent", "AddShader"))
        a.attribute_name = "g"
        e.inputs["Color"].default_value = (*self.light, 1)
        out = gs.math_node(nt, "MULTIPLY", a.outputs["Fac"], 1.0)
        nt.links.new(out, e.inputs["Strength"])
        self.sockets.append((out.node.inputs[1], 1.0))
        nt.links.new(e.outputs[0], s.inputs[0]); nt.links.new(t.outputs[0], s.inputs[1])
        nt.links.new(s.outputs[0], nt.nodes["Material Output"].inputs["Surface"])
        raw(v, f, m, g, True)

    def pane(self, w, h, y, cz):
        """Smoked glass: what's behind it is hard to make out until it's lit (owner, 2026-12-23)"""
        m = bpy.data.materials.new("smoked")
        m.use_nodes = True
        nt = m.node_tree
        clear, body, shine, a, b = (nt.nodes.new("ShaderNode" + k) for k in ("BsdfTransparent", "BsdfDiffuse", "BsdfGlossy", "MixShader", "MixShader"))
        clear.inputs["Color"].default_value = (.42, .36, .32, 1)
        body.inputs["Color"].default_value = (.012, .011, .011, 1)
        shine.inputs["Roughness"].default_value = .22
        a.inputs[0].default_value, b.inputs[0].default_value = .36, .035
        for q, i in ((clear.outputs[0], a.inputs[1]), (body.outputs[0], a.inputs[2]), (a.outputs[0], b.inputs[1]), (shine.outputs[0], b.inputs[2]),
                     (b.outputs[0], nt.nodes["Material Output"].inputs["Surface"])): nt.links.new(q, i)
        raw([(-w / 2, y, cz - h / 2), (w / 2, y, cz - h / 2), (w / 2, y, cz + h / 2), (-w / 2, y, cz + h / 2)], [[0, 1, 2, 3]], m)

    def front_lander(self, z0, look):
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
        for i in range(4): self.valve(-8.4 + i * 5.6, y + 3.4, cz - wh / 2 - .35, wh - .35, min(1.9, wh * .27))
        self.pane(ww + .4, wh + .4, y + .9, cz)
        ra.text("LANDER", self.med, 1.12, -ow / 2 + 2.6, y - .012, gb + 1.25, self.ink, align="LEFT", spacing=1.35)

    def front_regolith(self, z0, look):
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
        self.rake(-35, y - 9, cz + 24, 12, cz, .72)
        slab(10.6, 2.1, .2, y + .5, y - .62, ow / 2 - 6.9, gb + 2.0, self.face, edge=.05)
        ra.text("REGOLITH", self.med, 1.12, ow / 2 - 6.9, y - .64, gb + 2.0, self.ink, spacing=1.4)

    def front_deepfield(self, z0, look):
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

    # ---- the third round (owner, 2026-12-23: twenty new heads to choose from; some white, one or two orange "like orange amps",
    # one or two "modelled after a Marshall"; of a first try, with planets, suns and star trails on them: "really odd", but for the
    # ones that are ordinary heads with one material for a front: "not every amp has to have literally outer space stuff on
    # it... just to look like space technology")

    def dress(self, look):
        """What a look changes for the whole amp: its shell, its panel and the ink on it, piping, handle"""
        p = ra.principled
        panel = look.get("panel")
        if panel == "white": self.face = self.grain("whiteface", tuple(v * .92 for v in WHITE), .45, .05)
        elif panel == "cream": self.face = p("cream", hx("b9ad92"), roughness=.42)
        elif panel == "gold": self.face = gs.brushed(self.tex, "9a8155", .36, vary=.12)
        if look.get("knob") == "gold":      # a dark line on the gold
            b = ra.bsdf(self.ptr)
            b.inputs["Base Color"].default_value, b.inputs["Emission Strength"].default_value = (.004, .004, .004, 1), 0
        if panel:
            self.dot = .13
            self.ink, self.off = p("dark_ink", hx("0b0b0c"), roughness=.5), p("dark_dot", (.004, .004, .005), roughness=.6)
        if look.get("piping"): self.trim = {"gold": p("gold", hx("a68a55"), metallic=1.0, roughness=.28), "white": p("piping", hx("b8b4a8"), roughness=.5),
                                            "black": p("piping", hx("0a0a0a"), roughness=.5)}[look["piping"]]

    def poly(self, pts, y0, y1, mat, bevel=.12, tilt=(0, 0)):
        """A plate of any outline (counterclockwise x, z), its front edge bevelled; tilt: its front leaning by x, z"""
        p = np.asarray(pts, float)
        if np.sum(p[:, 0] * np.roll(p[:, 1], -1) - np.roll(p[:, 0], -1) * p[:, 1]) < 0: p = p[::-1]
        d = np.roll(p, -1, 0) - p
        d /= np.hypot(*d.T)[:, None]
        n = np.stack([-d[:, 1], d[:, 0]], -1)      # inwards
        q = np.roll(n, 1, 0)
        m = p + bevel * (n + q) / (1 + np.sum(n * q, 1))[:, None]
        c = p.mean(0)
        def lp(v, y): return [(x, y + tilt[0] * (x - c[0]) + tilt[1] * (z - c[1]), z) for x, z in v]
        return gs.bridge("poly", [[(x, y0, z) for x, z in p], lp(p, y1 + bevel), lp(m, y1)], mat, auto=20)

    def lines(self, runs, y, mat):
        """Many ribbons in one mesh: (points, widths, glow) each"""
        V, F, G, at = [], [], [], 0
        for pts, w, g in runs:
            p = np.asarray(pts, float)
            n = len(p)
            if n < 2: continue
            d = np.gradient(p, axis=0)
            d /= np.maximum(np.hypot(d[:, 0], d[:, 1]), 1e-9)[:, None]
            off = np.stack([-d[:, 1], d[:, 0]], -1) * (np.broadcast_to(w, n) / 2)[:, None]
            q = np.concatenate([p + off, p - off])
            a = np.arange(n - 1) + at
            V.append(np.stack([q[:, 0], np.full(2 * n, y), q[:, 1]], -1)); F.append(np.stack([a, a + 1, a + n + 1, a + n], -1))
            G.append(np.tile(np.broadcast_to(g, n), 2)); at += 2 * n
        raw(np.concatenate(V), np.concatenate(F), mat, np.concatenate(G))

    def lamp(self, x, y, z, energy, size=.5):
        ld = bpy.data.lights.new("lamp", "POINT")
        ld.energy, ld.color, ld.shadow_soft_size = energy, self.light, size
        ob = bpy.data.objects.new("lamp", ld)
        ob.location = (x, y, z)
        bpy.context.collection.objects.link(ob)
        self.lamps.append(ob)

    def pipe(self, box):
        """Piping round the cloth and round the panel, as on the British heads"""
        ow, gb, top, y, r_in, cut = box
        F = y - 1.6
        self.rim(ow - .2, top - gb - .05, .5, False, y - .35, (top + gb) / 2, .24, self.trim)

    def signature(self, body, x, z, y, size, font="Yellowtail-Regular.ttf"):
        """The name in white script on the cloth, raised"""
        f = bpy.data.fonts.load(os.path.join(ROOT, "tools", "blender", "fonts", font))
        ra.text(body, f, size, x, y - .25, z, ra.principled("script", hx("c9c6bd"), roughness=.35), align="LEFT", extrude=.14, bevel=.03, spacing=1.02)

    def pictos(self, y, kz):
        """The controls as signs, as an orange amp has them, but the sky's: rays, a ringed planet, a half moon, a star, a sun"""
        ink = self.ink
        xs = [-16.4 + i * 8.2 for i in range(5)]
        z, s = kz + 3.75, .92
        ln = lambda pts, w=.13: ribbon(np.asarray(pts, float), w, y - .012, ink)
        c = lambda x, r, a0=0, a1=360, w=.13: ln(arc(x, z, r, a0, a1, 60), w)
        x = xs[0]
        for k in range(12): ln([arc(x, z, q, 30 * k, 30 * k, 1)[0] for q in (.35 * s, (1.0 if k % 2 == 0 else .68) * s)])
        x = xs[1]
        discs([x], [z], .50, y - .012, ink, n=30)
        t = np.linspace(0, TAU, 80)
        ln(np.stack([x + 1.12 * np.cos(t) * .94 - .26 * np.sin(t) * .34, z + 1.12 * np.cos(t) * .34 + .26 * np.sin(t) * .94], -1), .10)
        x = xs[2]
        c(x, .74)
        v = arc(x, z, .74, 0, 180, 30)
        raw([(p[0], y - .013, p[1]) for p in v], [list(range(30))], ink)
        x = xs[3]
        v = [arc(x, z, (1.02 if k % 2 == 0 else .26) * s, 45 * k, 45 * k, 1)[0] for k in range(8)]
        for k in range(8):
            a, b = v[k], v[(k + 1) % 8]
            raw([(x, y - .013, z), (a[0], y - .013, a[1]), (b[0], y - .013, b[1])], [[0, 1, 2]], ink)
        x = xs[4]
        discs([x], [z], .34, y - .012, ink, n=30)
        c(x, .62, w=.10); c(x, .92, w=.10)

    def front_array(self, z0, look):
        """Solar cells, glass over dark silicon; the sun just catching some"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .3, ow - .4
        slab(w, h, .4, y + 1, y + .2, 0, cz, self.fin, edge=.1)
        (kx, kz), gap = self.fit(box), .22
        cols, rows = round(14 * kx), max(1, round(3 * kz))
        cw, ch = (w - .9 + gap) / cols, (h - .9 + gap) / rows
        rng = np.random.default_rng(17)
        glass = []
        for c in ((.0030, .0042, .0105), (.0036, .0046, .0088), (.0026, .0038, .0125)):
            glass.append(ra.principled("cell", c, roughness=.30))
            ra.bsdf(glass[-1]).inputs["Specular IOR Level"].default_value = .30
        bus = ra.principled("bus", (.13, .135, .15), metallic=1.0, roughness=.35)
        fine, buses = [], []
        for r in range(rows):
            for c in range(cols):
                x, z = -w / 2 + .45 + (c + .5) * cw - gap / 2, cz - h / 2 + .45 + (r + .5) * ch - gap / 2
                a, b, q = (cw - gap) / 2, (ch - gap) / 2, .55
                pts = [(x + a - q, z + b), (x - a + q, z + b), (x - a, z + b - q), (x - a, z - b + q), (x - a + q, z - b), (x + a - q, z - b), (x + a, z - b + q), (x + a, z + b - q)]
                self.poly(pts, y + .3, y, glass[rng.integers(3)], .05, tuple(rng.normal(0, .006, 2)))
                s = (c - .614 * cols) * .82 + (r - (rows - 1) / 2) * 1.5      # a band of light, leaning across
                g = math.exp(-(s / 1.9) ** 2)
                for k in range(11):
                    zz = z - b + .38 + k * (2 * b - .76) / 10
                    fine.append(([(x - a + .28, zz), (x, zz), (x + a - .28, zz)], .035, .10 + .9 * g))
                for dx in (-a * .5, a * .5): buses.append(([(x + dx, z - b + .1), (x + dx, z), (x + dx, z + b - .1)], .11, 1.0)); fine.append(([(x + dx, z - b + .1), (x + dx, z), (x + dx, z + b - .1)], .07, g))
        self.lines(buses, y - .05, bus)
        self.lines([f for f in fine], y - .07, self.glow(1.15, .15, True, (.03, .032, .036)))
        self.plaque("ARRAY", box)

    @staticmethod
    def off_line(X, Z, a, b):
        """How far each point is from the piece of line between a and b"""
        a, b = np.array(a, float), np.array(b, float)
        d = b - a
        t = np.clip(((X - a[0]) * d[0] + (Z - a[1]) * d[1]) / max(d @ d, 1e-9), 0, 1)
        return np.hypot(X - a[0] - t * d[0], Z - a[1] - t * d[1])

    def front_lagrange(self, z0, look):
        """A telescope's mirror: dark hexagons, violet between them (owner, 2026-12-23: "purple instead of the gold")"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        from shapely.geometry import Polygon, box as rect
        cz, h, w = (top + gb) / 2, top - gb - .3, ow - .4
        room = rect(-w / 2, cz - h / 2, w / 2, cz + h / 2)
        rng = np.random.default_rng(12)
        s = h / 3 / math.sqrt(3) * 1.0      # three rows, the middle one whole
        gold = [ra.principled("mirror", (v, v, v * 1.05), metallic=1.0, roughness=.30) for v in (.034, .048, .064)]
        n = int(w / 3 / s) + 2
        for c in range(-n, n + 1):
            for r in range(-3, 4):
                x, z = c * 1.5 * s, cz + (r + .5 * (c % 2)) * math.sqrt(3) * s
                hexa = Polygon([(x + (s - .11) * math.cos(pi / 3 * k), z + (s - .11) * math.sin(pi / 3 * k)) for k in range(6)]).intersection(room)
                if hexa.is_empty or hexa.area < .35: continue
                pts = list(hexa.exterior.coords)[:-1]
                pts = [p for i, p in enumerate(pts) if math.dist(p, pts[i - 1]) > .05]
                if len(pts) < 3: continue
                self.poly(pts, y + 1, y, gold[rng.integers(3)], .09, tuple(rng.normal(0, .016, 2)))
        xs, zs = np.linspace(-w / 2, w / 2, 240), np.linspace(cz - h / 2, cz + h / 2, 60)
        X, Z = np.meshgrid(xs, zs)
        grid(xs, zs, y + .55, self.glow(1.7, .10, True, (.002, .002, .002)), .05 + .95 * np.exp(-(np.hypot(X + 11 * ow / 66.6, (Z - cz) * 1.3) / 13.5) ** 2))
        self.plaque("LAGRANGE", box, y=y - .06)

    def meteorite(self):
        """Iron from a meteorite, cut and etched: its crystals, in crossing bands"""
        path = os.path.join(self.cache, "meteorite.png")
        if not os.path.exists(path):
            from PIL import Image, ImageDraw, ImageFilter
            rng = np.random.default_rng(2)
            W, H = 2800, 700
            im = Image.new("L", (W, H), 90)
            d = ImageDraw.Draw(im)
            for _ in range(5200):
                a = math.radians((12, 71, 128, 160)[rng.choice(4, p=(.34, .3, .28, .08))] + rng.normal(0, .8))
                L, t = rng.lognormal(4.8, .55), rng.uniform(4, 15)
                x, y = rng.uniform(-50, W + 50), rng.uniform(-50, H + 50)
                u, v = (math.cos(a) * L / 2, math.sin(a) * L / 2), (-math.sin(a) * t / 2, math.cos(a) * t / 2)
                q = [(x + i * u[0] + j * v[0], y + i * u[1] + j * v[1]) for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
                d.polygon(q, fill=int(rng.uniform(35, 215)), outline=int(rng.uniform(10, 40)))
            im.filter(ImageFilter.GaussianBlur(.8)).save(path)
        m = ra.principled("meteorite", (.1, .1, .1), metallic=1.0, roughness=.3)
        nt, b = m.node_tree, ra.bsdf(m)
        co, mp = nt.nodes.new("ShaderNodeTexCoord"), nt.nodes.new("ShaderNodeMapping")
        mp.inputs["Scale"].default_value = (1 / 68, 1 / 17, 1 / 17)
        mp.inputs["Rotation"].default_value = (-pi / 2, 0, 0)
        nt.links.new(co.outputs["Object"], mp.inputs["Vector"])
        t = ra.image_node(m, path, "Non-Color")
        nt.links.new(mp.outputs["Vector"], t.inputs["Vector"])
        v = gs.ramp(nt, t.outputs["Color"], .1, .85, .028, .17)
        nt.links.new(v, b.inputs["Base Color"])
        nt.links.new(gs.ramp(nt, t.outputs["Color"], 0, 1, .44, .22), b.inputs["Roughness"])
        ra.bump_from(m, t.outputs["Color"], .35, .03)
        return m

    def front_gibeon(self, z0, look):
        """A front sawn from an iron meteorite, etched; a line of light under it"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        w, h, cz = ow - .5, top - gb - .95, (top + gb) / 2 + .35
        slab(w, h, .35, y + 1, y, 0, cz, self.meteorite(), edge=.16)
        x = np.linspace(-w / 2, w / 2, 200)
        self.lines([(np.stack([x, np.full(200, gb + .2)], -1), .2, np.exp(-(x / (.37 * w)) ** 4))], y - .35, self.glow(1.8, .15, True))
        i, j = np.meshgrid(np.arange(199), np.arange(15)); c = (j * 200 + i).ravel()
        X, U = np.meshgrid(x, np.linspace(0, 3, 16))
        self.air(np.stack([X, np.full(X.shape, y - .03), gb + .42 + U], -1).reshape(-1, 3), np.stack([c, c + 1, c + 201, c + 200], -1), (.30 * np.exp(-U / .7) * (1 - U / 3) * np.exp(-(X / 23) ** 4)).ravel())
        slab(9.2, 2.1, .2, y + .1, y - .10, ow / 2 - 6.2, gb + 2.6, ra.principled("plaque", (.004, .004, .005), roughness=.4), edge=.04)
        ra.text("GIBEON", self.med, 1.12, ow / 2 - 6.2, y - .12, gb + 2.6, self.tagink, spacing=1.4)

    def front_redshift(self, z0, look):
        """Upright fins, further and further apart, as light is from what's flying away; it's behind them"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .2, ow - .3
        x, step, at = -w / 2 + .45, .92, []
        while x < w / 2 - .3: at.append(x); x += step; step *= 1.048
        at = np.array(at); at = -w / 2 + .35 + (at - at[0]) * (w - .7) / (at[-1] - at[0])
        for x in at: slab(.55, h, .12, y + 4, y, x, cz, self.coat, edge=.1)
        xs, zs = np.linspace(-w / 2, w / 2, 300), np.linspace(cz - h / 2, cz + h / 2, 50)
        X, Z = np.meshgrid(xs, zs)
        u = (X + w / 2) / w
        g = (.10 + .90 * np.clip(u, 0, 1) ** 1.4) * np.exp(-((Z - cz) / (h * .40)) ** 4) * np.clip((1 - u) / .10, 0, 1) ** .6
        grid(xs, zs, y + 3.9, self.glow(.13, 0, True, (.003, .003, .003)), g)
        self.plaque("REDSHIFT", box, left=True)

    @staticmethod
    def fit(box):
        """How wide and how high a front is, by a head's: a combo's plate is lower, and with one speaker narrower"""
        return box[0] / 66.6, (box[2] - box[1]) / 13.85

    def plaque(self, body, box, w=None, left=False, up=0.0, y=None):
        """The name on a small black plate in the front's corner"""
        ow, gb = box[0], box[1]
        w = w or 2.6 + .98 * len(body)
        x = (-1 if left else 1) * (ow / 2 - .9 - w / 2)
        y = box[3] if y is None else y
        slab(w, 1.9, .18, y + .3, y - .10, x, gb + 1.65 + up, self.black, edge=.04)
        ra.text(body, self.med, 1.0, x, y - .12, gb + 1.65 + up, self.tagink, spacing=1.35)

    def screws(self, pts, y, r=.24):
        """Small countersunk screws"""
        for k, (x, z) in enumerate(pts):
            gs.lathe("screw", [(r, 0), (r, r * .25), (r * .8, r * .4), (r * .1, r * .4)], x, y, z, self.fin, n=20, auto=30)
            a = .7 * k
            ribbon([(x - r * .6 * math.cos(a), z - r * .6 * math.sin(a)), (x, z), (x + r * .6 * math.cos(a), z + r * .6 * math.sin(a))], r * .28, y - r * .42, self.m.hole)

    @staticmethod
    def inset(p, d):
        """An outline (counterclockwise x, z) moved in by d"""
        p = np.asarray(p, float)
        e = np.roll(p, -1, 0) - p
        e /= np.maximum(np.hypot(*e.T), 1e-9)[:, None]
        n = np.stack([-e[:, 1], e[:, 0]], -1)
        q = np.roll(n, 1, 0)
        return p + d * (n + q) / np.maximum(1 + np.sum(n * q, 1), .2)[:, None]

    def pockets(self, polys, room, wall, y, depth, mat):
        """A plate milled out into cells, the walls between them left: (x, z) outlines, cut off at the room's edge"""
        from shapely.geometry import Polygon
        V, F, at = [], [], 0
        flat = []
        for p in polys:
            c = Polygon(p).intersection(room)
            if c.is_empty or c.geom_type != "Polygon": continue
            o = np.array(c.exterior.coords)[:-1]
            o = np.array([v for i, v in enumerate(o) if math.dist(v, o[i - 1]) > 1e-3])
            if len(o) < 3: continue
            if np.sum(o[:, 0] * np.roll(o[:, 1], -1) - np.roll(o[:, 0], -1) * o[:, 1]) < 0: o = o[::-1]
            i = self.inset(o, wall / 2)
            hole = Polygon(i)
            if Polygon(o).buffer(-wall / 2).area < .06 or not hole.is_valid: flat.append(o); continue
            n = len(o)
            j = self.inset(o, wall / 2 + .02)
            for q, yy in ((o, y), (i, y), (j, y + .05), (j, y + depth)): V += [(a, yy, b) for a, b in q]
            for k in range(3): F += [[at + k * n + m, at + k * n + (m + 1) % n, at + (k + 1) * n + (m + 1) % n, at + (k + 1) * n + m] for m in range(n)]
            at += 4 * n
        raw(np.array(V), np.array(F), mat)
        for o in flat: raw([(a, y, b) for a, b in o], [list(range(len(o)))], mat)

    def behind(self, box, y, strength, g, unlit=(.002, .002, .0022)):
        """A lit sheet behind the front, g(x, z from the middle)"""
        ow, gb, top = box[:3]
        w, cz, h = ow - .4, (top + gb) / 2, top - gb - .3
        xs, zs = np.linspace(-w / 2, w / 2, 260), np.linspace(cz - h / 2, cz + h / 2, 70)
        X, Z = np.meshgrid(xs, zs)
        kx, kz = self.fit(box)
        grid(xs, zs, y, self.glow(strength, .05, True, unlit), np.broadcast_to(g(X / kx, (Z - cz) / kz), X.shape))      # g is a head's

    def stripe(self, box, y, z, strength=1.7, up=.9, reach=24, air=.30):
        """A line of light under the front, and what it throws on it (up < 0: from over it, down)"""
        ow, w = box[0], box[0] - .6
        reach *= self.fit(box)[0]
        x = np.linspace(-w / 2, w / 2, 200)
        self.lines([(np.stack([x, np.full(200, z)], -1), .17, np.exp(-(x / reach) ** 4))], y - .02, self.glow(strength, .15, True))
        i, j = np.meshgrid(np.arange(199), np.arange(15)); c = (j * 200 + i).ravel()
        X, U = np.meshgrid(x, np.linspace(0, up * 4, 16))
        self.air(np.stack([X, np.full(X.shape, y - .01), z + .12 * np.sign(up) + U], -1).reshape(-1, 3), np.stack([c, c + 1, c + 201, c + 200][::1 if up > 0 else -1], -1),
                 (air * np.exp(-U / up) * (1 - U / (up * 4)) * np.exp(-(X / (reach * .92)) ** 4)).ravel())

    def front_airlock(self, z0, look):
        """Two pressure doors, a hair's breadth of light between them"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .3, ow - .4
        t, b, L, R = cz + h / 2, cz - h / 2, -w / 2, w / 2
        kx, kz = self.fit(box)
        q = 2.6 * max(kx, .7)
        seam = [(q, t), (q, cz + 2.3 * kz), (-q, cz - 2.3 * kz), (-q, b)]
        g = .10
        doors = self.grain("door", (.0165, .017, .019), .42, .10)
        self.poly([(L, t), (L, b)] + [(x - g, z) for x, z in seam[::-1]], y + 1.6, y, doors, .20)
        self.poly([(R, b), (R, t)] + [(x + g, z) for x, z in seam], y + 1.6, y, doors, .20)
        self.lines([(np.stack([np.array(a), (np.array(a) + np.array(c)) / 2, np.array(c)]), .5, 1.0) for a, c in zip(seam[:-1], seam[1:])], y + .7, self.glow(1.9, .15, True))
        xs, zs = np.linspace(-11, 11, 160), np.linspace(b, t, 90)
        X, Z = np.meshgrid(xs, zs)
        d = np.min([self.off_line(X, Z, a, c) for a, c in zip(seam[:-1], seam[1:])], 0)
        i, j = np.meshgrid(np.arange(159), np.arange(89)); c = (j * 160 + i).ravel()
        self.air(np.stack([X, np.full(X.shape, y - .03), Z], -1).reshape(-1, 3), np.stack([c, c + 1, c + 161, c + 160], -1), (.13 * np.exp(-d / .4) + .025 * np.exp(-d / 1.8)).ravel())
        for s in (-1, 1):
            cx, vw = s * 19.6 * kx, 23.5 * kx
            slab(vw, h - 3.2 * kz, .9, y + .2, y - .20, cx, cz, doors, edge=.2)
            slab(vw - 1.8, h - 5.0 * kz, .6, y, y - .21, cx, cz, self.coat, edge=.01)
            for q in range(5): slab(vw - 3.3, .66 * kz, .3 * kz, y, y - .50, cx, cz + (q - 2) * 1.72 * kz, doors, edge=.18 * kz)
            self.screws([(cx + a * (vw / 2 - .55), cz + e * kz) for a in (-1, 1) for e in (-4.4, 0, 4.4)], y - .19, .27)
            for q in (-1, 1): slab(.9 * max(kx, .7), 2.6 * kz, .25, y, y - .5, s * 5.2 * (kx if kx == 1 else .72), cz + q * 3.6 * kz, self.fin, edge=.12)      # latches by the seam
        self.name("AIRLOCK", w / 2 - 1.0, b + .85 * max(kz, .75), y, .9 * max(kz, .75), align="RIGHT", spacing=1.5, mat=self.tagink)

    def front_avionics(self, z0, look):
        """A rack of flight boxes: vents, pull handles, quarter-turn screws, a small lamp on each"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h = (top + gb) / 2, top - gb - .3
        plate = [self.grain("unit", tuple(v * k for v in (.0150, .0155, .0172)), .46, .10) for k in (.8, 1.0, 1.35)]
        units = (("GUIDANCE", 10.6, "vent"), ("COMM 2", 8.0, "lamps"), ("PWR 28V", 12.4, "fuse"), ("INERTIAL", 10.6, "vent"), ("TELEM", 8.0, "lamps"), ("AVIONICS", 13.4, "keys"))
        kz = self.fit(box)[1]
        k = (ow - .5 - .16 * 5) / sum(u[1] for u in units)
        x = -ow / 2 + .25
        rng = np.random.default_rng(5)
        lit, dead = self.glow(1.7, .1), ra.principled("dead", (.030, .031, .034), roughness=.4)
        for n, (name, w, kind) in enumerate(units):
            w *= k
            cx = x + w / 2; x += w + .16
            slab(w, h, .22, y + 1.4, y, cx, cz, plate[(n * 2 + 1) % 3], edge=.10)
            self.screws([(cx + a * (w / 2 - .75), cz + b * (h / 2 - .75)) for a in (-1, 1) for b in (-1, 1)], y, .30)
            ra.text(name, self.med, .62, cx, y - .012, cz + h / 2 - .78, self.tagink if n == 5 else self.dim, spacing=1.2)
            if kind == "vent":
                for q in range(6): slab(w - 3.2, .42, .2, y + .1, y - .012, cx, cz + (2.9 - q * .92) * kz, self.m.hole, edge=.005)
                rod([(cx - w / 2 + 2.0, y, cz - 4.6 * kz), (cx - w / 2 + 2.0, y - 1.3, cz - 4.6 * kz), (cx + w / 2 - 2.0, y - 1.3, cz - 4.6 * kz), (cx + w / 2 - 2.0, y, cz - 4.6 * kz)], .24, self.m.gunmetal)
            elif kind == "lamps":
                for r in range(5):
                    for c in range(3):
                        on = rng.random() < .5
                        slab(1.05, .42 * kz, .1, y, y - .06, cx + (c - 1) * 1.6, cz + (3.0 - r * 1.05) * kz, lit if on else dead, edge=.02)
                gs.lathe("selector", [(1.15, 0), (1.15, .9), (1.05, 1.0), (.05, 1.0)], cx, y, cz - 4.1 * kz, self.m.satin, n=60)
                slab(.26, 2.0, .1, y - .98, y - 1.12, cx, cz - 4.1 * kz, self.edge, edge=.03)
            elif kind == "fuse":
                for q in range(4):
                    fx = cx + (q - 1.5) * 2.55
                    gs.lathe("fuse", [(.92, 0), (.92, .28), (.78, .36), (.78, .95), (.68, 1.05), (.05, 1.05)], fx, y, cz + 1.9 * kz, self.m.satin, flute=(24, .06, .4, .9), auto=40)
                    slab(1.5, .95, .12, y, y - .08, fx, cz - 1.0 * kz, self.black, edge=.02)
                    gs.lathe("bat", [(.42, 0), (.42, .3), (.2, .4), (.2, 1.4), (.05, 1.45)], fx, y, cz - 3.3 * kz, self.m.nickel, n=24)
                discs([cx + (q - 1.5) * 2.55 for q in range(4)], [cz - 1.0 * kz] * 4, .16, y - .09, lit)
            else: self.keypad(cx, cz, w, h, y, lit, dead)

    def keypad(self, cx, cz, w, h, y, lit, dead):
        """A guidance computer's face: two lines of lit figures over its keys (owner, 2026-12-23, of three round sockets: "awkward")"""
        kz = h / 13.55
        dw, dh, dz = w - 2.8, 3.5 * kz, cz + 2.95 * kz
        slab(dw, dh, .25, y + .1, y - .05, cx, dz, self.black, edge=.04)
        px, sz = dw / 7.6, 1.12 * kz      # a figure's place, its height
        segs = {"0": "abcdef", "1": "bc", "2": "abged", "3": "abgcd", "4": "fgbc", "5": "afgcd", "6": "afgedc", "7": "abc", "8": "abcdefg", "9": "abfgcd", "+": "gv", "-": "g"}
        a, b, e = .30 * sz, .5 * sz, .06 * sz
        at = {"a": ((-a + e, b), (a - e, b)), "b": ((a, b - e), (a, e)), "c": ((a, -e), (a, -b + e)), "d": ((-a + e, -b), (a - e, -b)), "e": ((-a, -e), (-a, -b + e)),
              "f": ((-a, b - e), (-a, e)), "g": ((-a + e, 0), (a - e, 0)), "v": ((0, .27 * sz), (0, -.27 * sz))}
        runs = []
        for r, line in enumerate(("+06417", "-00235")):
            for c, ch in enumerate(line):
                x, z = cx + (c - 2.5) * px, dz + (.5 - r) * 1.55 * kz
                runs += [(np.array([p, ((p[0] + q[0]) / 2, (p[1] + q[1]) / 2), q]) + np.array([x, z]), .12 * kz, 1.0) for p, q in (at[s] for s in segs[ch])]
        self.lines(runs, y - .07, lit)
        cols, rows, gap = 5, 3, .30
        kw, kh = (dw + gap) / cols - gap, 1.55 * kz
        cap = self.grain("key", (.026, .0265, .029), .5, .06)
        legend = (("VERB", "7", "8", "9", "CLR"), ("NOUN", "4", "5", "6", "PRO"), ("+", "1", "2", "3", "ENTR"))
        for r in range(rows):
            for c in range(cols):
                x, z = cx + (c - 2) * (kw + gap), cz - (.55 + r * 1.85) * kz
                slab(kw, kh, .2, y + .1, y - .42, x, z, cap, edge=.12)
                ra.text(legend[r][c], self.med, (.80 if len(legend[r][c]) == 1 else .40) * kz ** .5, x, y - .435, z, self.tagink, spacing=1.1)

    def front_apogee(self, z0, look):
        """The British head, as a ground station would have ordered it: gold panel and piping, a script name, a strip light under the cloth"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        if self.low:      # the speaker's cloth is all of it: the light under the panel, the name in the corner
            self.stripe(box, y - .06, top - .62, 1.5, -1.0, 26, .26)
            return self.signature("Apogee", -ow / 2 + 1.9, top - 5.0, y, 4.0)
        self.grille(ow - .35, top - gb - .35, .5, False, y, (top + gb) / 2, self.cloth(look["cloth"], .03, look.get("value", 1.0)))
        self.pipe(box)
        self.stripe(box, y - .06, gb + .62, 1.5, 1.0, 26, .26)
        self.signature("Apogee", -ow / 2 + 2.8, top - 4.3, y, 5.2)

    def front_facet(self, z0, look):
        """Flat black facets, as on an aircraft radar can't see; a line of light under them"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        from scipy.spatial import Delaunay
        rng = np.random.default_rng(41)
        cz, h, w = (top + gb) / 2 + .35, top - gb - .95, ow - .5
        P = [(-w / 2, cz - h / 2), (w / 2, cz - h / 2), (w / 2, cz + h / 2), (-w / 2, cz + h / 2)]
        for q in np.linspace(-w / 2, w / 2, round(11 * w / 66))[1:-1]: P += [(q + rng.normal(0, 1.0), cz - h / 2), (q + rng.normal(0, 1.0), cz + h / 2)]
        for q in np.linspace(-w / 2 + 3, w / 2 - 3, round(11 * w / 66)): P.append((q + rng.normal(0, .8), cz + rng.uniform(-.27, .27) * h))
        P = np.array(P)
        edge = (np.abs(P[:, 1] - cz) > h / 2 - .01) | (np.abs(P[:, 0]) > w / 2 - .01)
        yy = np.where(edge, y + .9, y - rng.uniform(.0, .55, len(P)))
        tri = Delaunay(P).simplices
        a, b, c = (P[tri[:, k]] for k in range(3))
        area = np.abs((b - a)[:, 0] * (c - a)[:, 1] - (b - a)[:, 1] * (c - a)[:, 0]) / 2
        tri = tri[area > .05]
        m = ra.principled("facets", (.030, .031, .035), metallic=.85, roughness=.33)
        V = np.stack([P[:, 0], yy, P[:, 1]], -1)[tri].reshape(-1, 3)
        raw(V, np.arange(len(V)).reshape(-1, 3), m)
        seen, wires = set(), []
        seen = set()
        for t in tri:
            for i, j in ((0, 1), (1, 2), (2, 0)):
                e = tuple(sorted((t[i], t[j])))
                if e in seen or (edge[e[0]] and edge[e[1]]): continue
                seen.add(e)
                rod([(P[q][0], yy[q] - .01, P[q][1]) for q in e], .03, self.m.hole)
        self.stripe(box, y - .12, gb + .2, 1.7, .8, 24, .22)
        self.plaque("FACET", box, up=.7, y=y - .2)

    def front_reentry(self, z0, look):
        """A shuttle's belly: black tiles in rows, each with its number, still hot along the bottom"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .3, ow - .4
        rng = np.random.default_rng(23)
        tiles = [ra.principled("tile", (v, v * 1.0, v * 1.06), roughness=r) for v, r in ((.010, .62), (.0135, .55), (.0175, .60), (.024, .66))]
        for t in tiles: ra.bsdf(t).inputs["Specular IOR Level"].default_value = .3
        from shapely.geometry import Polygon, box as rect
        room, d, gap = rect(-w / 2, cz - h / 2, w / 2, cz + h / 2), h / 4.0, .13      # d: across a tile's corners, half of it
        for r in range(-5, 6):
            for c in range(-20, 21):
                x, z = (c + .5 * (r % 2)) * 2 * d, cz + r * d
                t = Polygon([(x + d, z), (x, z + d), (x - d, z), (x, z - d)]).buffer(-gap / 2, join_style=2).intersection(room.buffer(-.02, join_style=2))
                if t.is_empty or t.area < .25: continue
                p = [q for i, q in enumerate(list(t.exterior.coords)[:-1])]
                self.poly(p, y + 1.2, y - rng.uniform(0, .07), tiles[rng.choice(4, p=(.35, .35, .2, .1))], .09)
                if t.area > 1.9 * d * d and rng.random() < .85:
                    ra.text(f"{rng.integers(100, 399)}-{rng.integers(10, 99)}", self.med, .46, x, y - .085, z - d * .42, self.dim, spacing=1.1)
        self.behind(box, y + .7, 1.5, lambda X, Z: np.exp(-((Z + h / 2) / 5.2) ** 2) * np.exp(-(X / 29) ** 6))
        self.plaque("REENTRY", box, y=y - .06)

    def front_radiator(self, z0, look):
        """Cooling fins lying down, a low light between them"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .3, ow - .4
        fins = self.grain("louvre", (.0150, .0155, .0170), .40, .08)
        n, end = round(9 * self.fit(box)[1]), 2.6 * max(self.fit(box)[0], .75)
        p = h / n
        for k in range(n):
            z = cz - h / 2 + (k + .5) * p
            slab(w - 2 * end, p * .50, .12, y + 3.2, y + .1, 0, z, fins, edge=.10)
        for s in (-1, 1):
            slab(end - .1, h, .25, y + 3.2, y - .1, s * (w / 2 - end / 2), cz, fins, edge=.14)
            self.screws([(s * (w / 2 - end / 2), cz + q * h / 5) for q in ((-2, -1, 0, 1, 2) if h > 9 else (-1.8, 0, 1.8))], y - .1, .34)
        for s in (-1, 1): slab(.5, h, .1, y + 3.2, y, s * w / 6.4, cz, fins, edge=.08)
        self.behind(box, y + 3.1, .34, lambda X, Z: np.exp(-(X / 21) ** 2) * (.65 + .35 * np.cos(Z / h * pi)))
        self.plaque("RADIATOR", (ow - 2 * end, gb, top, y))

    def front_telemetry(self, z0, look):
        """One sheet of black glass, five thin meters in it"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .5, ow - .6
        glass = ra.principled("glass", (.0022, .0023, .0026), roughness=.34)
        ra.bsdf(glass).inputs["Specular IOR Level"].default_value = .22
        slab(w, h, .5, y + 1, y, 0, cz, glass, edge=.10)
        on, off = self.glow(1.25, .05, True), ra.principled("unlit", (.0095, .010, .011), roughness=.5)
        rng = np.random.default_rng(2)
        kx, kz = self.fit(box)
        n, x0, x1 = round(84 * kx), -w / 2 + (8.4 if kx > .9 else 6.2), w / 2 - 3.0 * kx
        step = (x1 - x0) / n
        for r, (name, v) in enumerate((("BUS A", .72), ("BUS B", .66), ("CABIN", .41), ("FLOW", .55), ("TEMP", .30))):
            z = cz + (3.9 - r * 1.78) * kz
            ra.text(name, self.med, .66, -w / 2 + 2.2 * kx, y - .012, z, self.dim, align="LEFT", spacing=1.25)
            k = np.arange(n)
            for mat, pick in ((on, k < v * n), (off, k >= v * n)):
                V, F, G = [], [], []
                for q in k[pick]:
                    a = x0 + q * step; b = len(V)
                    hh = (.30 if q % 10 else .44) * kz ** .7
                    V += [(a, y - .012, z - hh), (a + step * .46, y - .012, z - hh), (a + step * .46, y - .012, z + hh), (a, y - .012, z + hh)]
                    F.append([b, b + 1, b + 2, b + 3]); G += [.30 + .70 * (q / (v * n)) ** 2.2] * 4
                raw(V, F, mat, G)
        self.name("TELEMETRY", w / 2 - 3.0 * kx, cz - h / 2 + 1.35 * kz, y, .8, align="RIGHT", spacing=1.45, mat=self.tagink)

    def carbon(self):
        """Carbon fibre: a two by two twill, each tow's strands catching the light across or along"""
        path = os.path.join(self.cache, "carbon.png")
        if not os.path.exists(path):
            from PIL import Image
            from scipy.ndimage import gaussian_filter1d
            n, k = 96, 8      # a tow's pixels; tows a tile
            rng = np.random.default_rng(1)
            i, j = np.meshgrid(np.arange(n * k), np.arange(n * k))
            c, r = i // n, j // n
            over = (c + r) % 4 < 2      # the upright tow is on top
            u, v = (i % n + .5) / n * 2 - 1, (j % n + .5) / n * 2 - 1
            strand = lambda: gaussian_filter1d(rng.standard_normal(n * k), 1.2, mode="wrap") * .9
            a, b = strand(), strand()
            across, along = np.where(over, u, v), np.where(over, ((c + r) % 4 + (j % n) / n) - 1, ((c + r) % 4 - 2 + (i % n) / n) - 1)
            tone = np.where(over, .72, .30) * (1 - .30 * across ** 2) * (1 - .34 * along ** 2) + .07 * np.where(over, a[i], b[j])
            tone *= np.clip((1 - np.abs(across)) / .07, .25, 1)
            Image.fromarray((np.clip(tone, 0, 1) * 255).astype(np.uint8), "L").save(path)
        m = ra.principled("carbon", (.02, .02, .022), metallic=.6, roughness=.30, coat=.12)
        nt, b = m.node_tree, ra.bsdf(m)
        t = gs.tile_node(m, path, 5.0, False)
        nt.links.new(gs.ramp(nt, t.outputs["Color"], .1, .8, .006, .062), b.inputs["Base Color"])
        ra.bump_from(m, t.outputs["Color"], .25, .03)
        return m

    def front_carbon(self, z0, look):
        """A carbon fibre panel, screwed on; a line of light under it"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        w, h, cz = ow - .5, top - gb - .95, (top + gb) / 2 + .35
        slab(w, h, .35, y + 1, y, 0, cz, self.carbon(), edge=.14)
        self.screws([(a * (w / 2 - 1.1), cz + b * (h / 2 - 1.1)) for a in (-1, 1) for b in (-1, 1)] + [(0, cz + b * (h / 2 - 1.1)) for b in (-1, 1)], y, .34)
        self.stripe(box, y - .02, gb + .2, 1.7, .8, 24, .22)
        self.plaque("CARBON", box, up=1.9)

    def front_rover(self, z0, look):
        """A lunar rover's wheel laid out flat: woven wire, titanium chevrons riveted across it"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .35, ow - .4
        self.grille(w, h, .4, False, y + .3, cz, self.cloth("wire"))
        self.behind(box, y + 2.4, .17, lambda X, Z: np.exp(-(X / 24) ** 4) * np.exp(-(Z / 5.6) ** 2))
        ti = [ra.principled("titanium", (v, v * .985, v * .96), metallic=1.0, roughness=.40) for v in (.060, .075, .092)]
        kx, kz = self.fit(box)
        a, t, reach = h / 2 - .55, 1.55 * kz ** .5, 3.9 * kz
        n = round(11 * kx / kz ** .5)
        rng = np.random.default_rng(8)
        for k in range(n):
            x = -w / 2 + 1.0 + (k + .0) * (w - reach - t - 2.0) / (n - 1)
            pts = [(x, cz - a), (x + t, cz - a), (x + t + reach, cz), (x + t, cz + a), (x, cz + a), (x + reach, cz)]
            self.poly(pts, y + .25, y - .12, ti[rng.integers(3)], .10)
            for q in ((-.82, -.40, .40, .82) if kz > .9 else (-.76, .76)):
                rx = x + t / 2 + reach * (1 - abs(q))
                gs.lathe("rivet", [(.27, 0), (.25, .10), (.14, .17), (.02, .19)], rx, y - .12, cz + q * a, self.fin, n=20)
        self.plaque("ROVER", box, y=y - .16)

    def front_ignition(self, z0, look):
        """The orange head: signs for names, and vent slots in black steel, warm behind"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        from shapely.geometry import box as rect
        cz, h, w = (top + gb) / 2, top - gb - .35, ow - .4
        steel = self.grain("steel", (.0135, .0138, .0150), .42, .06)
        rows, cols, sw, sh = int((h - 2.4) / 1.95), round(17 * ow / 66.6), 2.35, .52
        px, pz = (w - 3.0) / cols, 1.95
        polys = []
        V, F = [], []
        slots = []
        for r in range(rows):
            for c in range(cols - (r % 2)):
                x, z = (c - (cols - 1 - r % 2) / 2) * px, cz + (r - (rows - 1) / 2) * pz + .1
                slots.append((x, z))
        slab(w, h, .35, y + 1, y + .02, 0, cz, steel, edge=.12)
        lit = self.glow(1.05, .05, True, (.0018, .0018, .0018))
        for x, z in slots:
            g = math.exp(-(x / (.345 * ow)) ** 2) * (1 - .10 * abs(z - cz))
            loop = lambda k: [(x + a, z + b) for a, b in gs.rrect(sw / 2 + k, sh / 2 + k, sh / 2 + k, 8)]
            gs.bridge("lip", [[(a, y + .03, b) for a, b in loop(.16)], [(a, y - .05, b) for a, b in loop(.10)], [(a, y - .05, b) for a, b in loop(.05)], [(a, y + .01, b) for a, b in loop(0)]], steel, False, False, auto=40)
            o = loop(.01)
            n = len(o)
            # brighter along the slot's foot: it's lit from under
            raw([(a, y + .012, b) for a, b in o], [list(range(n))], lit, [g * (.95 if b < z else .28) for a, b in o])
        self.pipe(box)
        ra.text("IGNITION", self.med, .85, w / 2 - 1.6, y - .02, gb + 1.0, self.tagink, align="RIGHT", spacing=1.4)
        if not self.up: self.pictos(*self.kz)

    def front_honeycomb(self, z0, look):
        """A spacecraft's panel with its skin off: the honeycomb inside, light far down in the cells"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        from shapely.geometry import box as rect
        cz, h, w = (top + gb) / 2, top - gb - .35, ow - .4
        s, rim = .80, .85
        room = rect(-w / 2 + rim, cz - h / 2 + rim, w / 2 - rim, cz + h / 2 - rim)
        polys = []
        for c in range(int(w / (1.5 * s)) + 3):
            for r in range(int(h / (math.sqrt(3) * s)) + 3):
                x, z = -w / 2 + c * 1.5 * s, cz - h / 2 + (r + .5 * (c % 2)) * math.sqrt(3) * s
                polys.append([(x + s * math.cos(pi / 3 * k), z + s * math.sin(pi / 3 * k)) for k in range(6)])
        self.pockets(polys, room, .13, y + .1, 2.6, ra.principled("core", (.055, .057, .063), metallic=1.0, roughness=.38))
        frame = self.grain("frame", (.0135, .0138, .0150), .42, .06)
        gs.bridge("frame", [[(x, q, cz + z) for x, z in outline(w / 2 - a, h / 2 - a, max(.4 - a * .3, .1), False)] for a, q in ((0, y + 1), (0, y + .05), (.10, y - .1), (rim - .1, y - .1), (rim, y), (rim, y + 2.6))], frame, False, False, auto=30)
        self.behind(box, y + 2.65, .26, lambda X, Z: np.exp(-((X + 4) / 21) ** 2) * np.exp(-(Z / 6.5) ** 2))
        self.plaque("HONEYCOMB", box, up=.35, y=y - .1)

    def front_anechoic(self, z0, look):
        """The wall of a chamber satellites are tested in: black foam pyramids, a trace of light in the valleys"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .35, ow - .5
        rows = round(5 * self.fit(box)[1])
        p = h / rows; cols = round(w / p); q = w / cols
        V, F, G = [], [], []
        for r in range(rows):
            for c in range(cols):
                x, z = -w / 2 + (c + .5) * q, cz - h / 2 + (r + .5) * p
                g = math.exp(-((x - .075 * ow) / (.285 * ow)) ** 2)
                at = len(V)
                for k, d, gg in ((1.0, 2.9, g), (.94, 2.65, .30 * g), (.80, 2.1, .02 * g), (.04, -.1, 0)):
                    V += [(x + a * q / 2 * k, y + d, z + b * p / 2 * k) for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]; G += [gg] * 4
                for l in range(3): F += [[at + 4 * l + m, at + 4 * l + (m + 1) % 4, at + 4 * l + 4 + (m + 1) % 4, at + 4 * l + 4 + m] for m in range(4)]
                F.append([at + 12, at + 13, at + 14, at + 15])
        raw(V, F, self.glow(.42, .03, True, (.0135, .0138, .0155)), G)
        self.plaque("ANECHOIC", box, y=y - .1)

    def front_isogrid(self, z0, look):
        """The other British head: a rocket's skin, milled into triangles to save weight, in black"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        from shapely.geometry import box as rect
        cz, h, w = (top + gb) / 2, top - gb - .5, ow - .7
        rows = 3 if h > 11 else 2
        H = h / rows; s = H / (math.sqrt(3) / 2)
        polys, nodes = [], []
        for r in range(rows):
            zb = cz - h / 2 + r * H
            for c in range(-int(w / s) // 2 - 2, int(w / s) // 2 + 3):
                a = (c + .5 * (r % 2)) * s
                b = a + s / 2
                polys += [[(a, zb), (a + s, zb), (b, zb + H)], [(a + s, zb), (b + s, zb + H), (b, zb + H)]]
                nodes.append((a, zb)); nodes.append((b, zb + H))
        alu = ra.principled("milled", (.050, .052, .058), metallic=1.0, roughness=.36)
        self.pockets(polys, rect(-w / 2, cz - h / 2, w / 2, cz + h / 2), .46, y, 1.5, alu)
        for a, b in sorted({(round(a, 3), round(b, 3)) for a, b in nodes}):
            if abs(a) < w / 2 - .8 and abs(b - cz) < h / 2 - .8:
                gs.lathe("boss", [(.80, -.6), (.80, .04), (.74, .10), (.30, .10), (.28, -.3)], a, y, b, alu, n=40, cap1=False)
                gs.lathe("bore", [(.29, -.28), (.02, -.28)], a, y, b, self.m.hole, n=24)
        floor = self.grain("floor", (.0085, .0088, .0098), .5, .06)
        self.behind(box, y + 1.5, .09, lambda X, Z: np.exp(-((X - 6) / 20) ** 2) * (.45 + .55 * np.exp(-((Z + h / 2) / 7) ** 2)), (.0085, .0088, .0098))
        self.pipe(box)
        self.signature("Isogrid", -ow / 2 + 2.6, top - (4.4 if h > 11 else 3.9), y - .1, 5.0 if h > 11 else 4.4, "Satisfy-Regular.ttf")

    def front_hull(self, z0, look):
        """A station's outer skin: white panels, a vent, a hatch cover, stencils; one lit channel between them"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        w, b, t = ow - .4, gb + .15, top - .15
        h = t - b
        white = [self.grain("skin", tuple(v * k for v in WHITE), .48, .07) for k in (.80, .92, 1.0)]
        dark, channel = ra.principled("stencil", hx("26272a"), roughness=.6), b + h * .40
        slab(w, h, .1, y + 1.2, y + .7, 0, (b + t) / 2, self.m.hole)
        g = .16
        def panel(x0, x1, z0_, z1, k):
            slab(x1 - x0 - g, z1 - z0_ - g, .22, y + 1, y, (x0 + x1) / 2, (z0_ + z1) / 2, white[k], edge=.09)
            n = max(2, round((x1 - x0) / 2.6)); xs = np.linspace(x0 + .55, x1 - .55, n)
            discs(np.concatenate([xs, xs]), [z0_ + .52] * n + [z1 - .52] * n, .085, y - .012, dark, n=12)
        kx, kz = self.fit(box)
        wide = kx > .9
        X = [-w / 2 + w * f for f in ((0, .17, .37, .56, .80, 1.0) if wide else (0, .30, .62, 1.0))]
        for k, (a, c) in enumerate(zip(X[:-1], X[1:])): panel(a, c, channel + .32, t, (2, 0, 1, 2, 1)[k])
        Y = [-w / 2 + w * f for f in ((0, .27, .47, .72, 1.0) if wide else (0, .44, 1.0))]
        for k, (a, c) in enumerate(zip(Y[:-1], Y[1:])): panel(a, c, b, channel - .32, (1, 2, 0, 2)[k])
        x = np.linspace(-w / 2 + .2, w / 2 - .2, 200)
        self.lines([(np.stack([x, np.full(200, channel)], -1), .20, np.exp(-((x + 4) / 25) ** 4))], y + .25, self.glow(1.9, .15, True))
        zc, zh = (channel + .32 + t) / 2, t - channel - .32
        v, u = (1, 3) if wide else (0, 1)
        cx = (X[v] + X[v + 1]) / 2      # the vent
        for q in range(5): slab(X[v + 1] - X[v] - 4.2, .50 * kz, .25 * kz, y + .1, y - .012, cx, zc + (q - 2) * .98 * kz, self.m.hole, edge=.005)
        cx = (X[u] + X[u + 1]) / 2      # the hatch cover
        gs.lathe("hatch", [(3.15 * kz, -.2), (3.15 * kz, .10), (3.0 * kz, .22), (2.5 * kz, .26), (.02, .26)], cx, y, zc, white[2], n=90)
        gs.lathe("hatch_gap", [(3.36 * kz, .0), (3.36 * kz, .013), (3.12 * kz, .013)], cx, y, zc, self.m.hole, n=90, cap1=False)
        self.screws([(cx + 2.75 * kz * math.sin(TAU * k / 8), zc + 2.75 * kz * math.cos(TAU * k / 8)) for k in range(8)], y - .2, .17 * kz)
        slab(2.7 * kz, .62 * kz, .3 * kz, y, y - .75, cx, zc, self.m.gunmetal, edge=.2)
        stencil = lambda s, x, z, size=.55, al="LEFT": ra.text(s, self.med, size, x, y - .014, z, dark, align=al, spacing=1.2)
        if wide:
            stencil("NODE 2  FWD", X[0] + 1.0, t - 1.45); stencil("PORT 04", X[2] + 1.0, t - 1.45); stencil("NO STEP", X[4] + 1.0, t - 1.45)
            stencil("28 V DC", Y[1] + 1.0, b + 1.35, .5); stencil("EVA HANDHOLD", Y[0] + 1.0, b + 1.35, .5)
        else: stencil("NODE 2  FWD", X[2] + 1.0, t - 1.45)
        cz = (channel - .32 + b) / 2 + .2
        hx0 = Y[0] + (9.0 if wide else 5.0)
        rod([(hx0, y, cz), (hx0, y - 1.2, cz), (Y[1] - 2.0, y - 1.2, cz), (Y[1] - 2.0, y, cz)], .26, self.m.gunmetal)
        ra.text("HULL", self.med, 1.12, w / 2 - 1.3, y - .014, b + 1.35, dark, align="RIGHT", spacing=1.4)

    def front_ion(self, z0, look):
        """An ion engine's grid: a black sheet with holes that grow towards the bottom, where the light is"""
        box = self.amp(z0, look)
        ow, gb, top, y, *_ = box
        cz, h, w = (top + gb) / 2, top - gb - .35, ow - .4
        slab(w, h, .4, y + 1, y, 0, cz, self.grain("grid", (.0135, .0138, .0152), .42, .06), edge=.12)
        p = 1.02
        X, Z = [], []
        n = int((h - 1.4) / (p * .866))
        for j in range(n + 1):
            x = np.arange(-math.floor((w / 2 - 1.0) / p), math.floor((w / 2 - 1.0) / p) + 1) * p + (j % 2) * p / 2
            x = x[np.abs(x) < w / 2 - .8]
            X.append(x); Z.append(np.full(len(x), cz + (j - n / 2) * p * .866))
        X, Z = np.concatenate(X), np.concatenate(Z)
        u = np.clip((cz + h / 2 - Z) / h, 0, 1)
        keep = ~((X > w / 2 - 11.6) & (Z < gb + 3.2))
        X, Z, u = X[keep], Z[keep], u[keep]
        r = .10 + .31 * u ** 1.1
        discs(X, Z, r + .045, y - .004, self.m.hole, n=20)
        discs(X, Z - .06 * r, r * .92, y - .008, self.glow(1.0, .05, True, (.0014, .0014, .0016)), (.06 + .80 * u ** 2.0) * np.exp(-(X / (.375 * ow)) ** 4), 20)
        self.name("ION", w / 2 - 2.0, gb + 1.6, y, 1.12, align="RIGHT", spacing=1.6, mat=self.tagink)

    # ---- the cabinets

    def cabinet(self, z0, look, size, head=0, whole=0):
        """As cabinets are, in its amp's covering, corners and trim, no name on it. The margin round the speakers even. head: how
        high what's on it is; whole: all of a stack"""
        n, inch = size.split("x")
        n, R = int(n), RADIUS[inch]
        rows = {1: 1, 2: 2 if inch == "15" else 1, 4: 2, 8: 4}[n]
        cols, fr = n // rows, 2.5
        gap, edge = 3.4, 4.9 if n > 1 else 5.4
        p = 2 * R * SEEN + gap
        W, H = (q * p - gap + 2 * edge for q in (cols, rows))
        D = 34 if n > 1 else 29
        r, cut = min(look["r"], .09 * min(W, H)), look.get("cut", False)
        ow, oh, zc = enclosure(W, D, H, z0, r, self.cover(look["skin"]), frame=fr, recess=12, cut=cut, edge=.9, lip=.3)
        y = -D / 2 + 1.7
        r_in = max(r - fr * (2 - math.sqrt(2) if cut else 1), .15)
        c, light = look["cab"]
        at = [seen_at((i - (cols - 1) / 2) * p, zc + (j - (rows - 1) / 2) * p, 4.2, z0 + H + head, max(W, H + head, whole)) for j in range(rows) for i in range(cols)]
        at = [(x, z - zc) for x, z in at]
        self.grille(ow - .5, oh - .5, max(r_in, .4), cut, y, zc, FRONTS[light](self, c), at, TONES[light], R)
        if look.get("trim") or look.get("piping"): self.rim(ow - .7, oh - .7, max(r_in, .4), cut, y - .2, zc, .28 if look.get("piping") else .17, self.trim)
        if look.get("ring"):
            for x, z in at: self.ring(x, zc + z + .4, y, R)
        for sx in (-1, 1): gs.foot(sx * (W / 2 - 7), -D / 2 + 5, z0, self.m, 2.0, 1.5)
        return W, D, H, r


# a cabinet's front (owner, 2026-12-23: "some we should barely be able to see the speakers behind the cloth ... others may have
# black metal grate"): "night", cloth so dark the speakers are barely there; "dusk"; "day", where they show; "steel", a mesh; "sheet", punched
TONES = {"night": .022, "dusk": .05, "day": .13, "steel": .020, "sheet": .05, "silver": .22}
FRONTS = {"night": lambda g, c: g.cloth(c, .05, .38), "dusk": lambda g, c: g.cloth(c, .08, .75), "day": lambda g, c: g.cloth(c, .14, 1.3),
          "steel": lambda g, c: g.cloth(c), "sheet": lambda g, c: g.sheet(),
          "silver": lambda g, c: g.cloth(c, .03, 9.0)}      # for an all white amp

# the coverings gear_lineup.py hasn't
SKINS = {"white": ("levant", "f0ede4", 12.0, .8, (.70, .40), .035, 0), "orange": ("levant", "c2470a", 12.0, .8, (.70, .38), .035, 0)}

# The amps: the colour each lights in, its cabinet's front, its corners (radius, or cut off), covering, grille, knobs, trim. The
# first seven are a face (`face` the method that makes it), no grille and no handle. In a combo: `up`, its controls on top; `band`, its
# face, lower, over the speakers; `plate`, its figure on a plate of its own; `tall`, on the panel, so much
# taller: nothing goes on the speakers' cloth but a small thing in a corner (owner, 2026-12-23: "things in the middle of speaker grill cloth
# look wrong"). An amp's number is its place: never reorder.
AMPS = (
    dict(name="Umbra", colour="7f7cff", face="umbra", up=True, cab=("jute", "night"), r=5.0, skin="coat", trim=True),
    dict(name="Horizon", colour="3fa9ff", face="horizon", up=True, band=True, cab=(None, "sheet"), r=3.4, cut=True, skin="coat"),
    dict(name="Orrery", colour="4fe0b4", face="orrery", cab=("jute", "dusk"), r=2.2, skin="coat", trim=True, ring=True),
    dict(name="Transit", colour="ffb648", face="transit", tall=6.6, cab=("basket", "day"), r=6.0, skin="coat", trim=True),
    dict(gone=True, colour="ff5f7a", face="", cab=("wire", "steel"), r=6.5, skin="coat"),
    dict(name="Aurora", colour="5fe88a", face="aurora", up=True, band=True, cab=("stripe", "night"), r=2.4, skin="coat"),
    dict(gone=True, colour="8fc8ff", face="", cab=(None, "sheet"), r=3.2, cut=True, skin="coat"),
    dict(name="Umbra", colour="7f7cff", front="umbra", cab=("jute", "day"), r=3.4, skin="levant", cloth="jute", knob="flat", trim=True),
    dict(name="Horizon", colour="3fa9ff", front="horizon", cab=("basket", "night"), r=1.8, skin="coat", cloth="basket", knob="flat", brow=True),
    dict(gone=True, colour="dfe6ff", front="", cab=("stripe", "dusk"), r=1.2, skin="levant", cloth="stripe", knob="dome", trim=True),
    dict(name="Lander", colour="ff9a3c", front="lander", plate=True, cab=("punched", "steel"), r=2.6, cut=True, skin="paint", cloth="punched", knob="knurl", deep=9),
    dict(gone=True, colour="4fe0b4", front="", cab=("graphite", "day"), r=1.8, skin="charcoal", cloth="jute", knob="flat", trim=True, ring=True),
    dict(name="Regolith", colour="c566ff", front="regolith", plate=True, cab=("wire", "steel"), r=1.2, skin="paint", cloth="wire", knob="collar"),
    dict(name="Deep Field", colour="4fd2ec", front="deepfield", up=True, plate=True, cab=("punched", "steel"), r=1.2, skin="coat", cloth="punched", knob="knurl", metal=True),
    # drafts, for the owner to look at. A combo with one speaker is `solo`; a plate's height can be given
    dict(draft=True, name="Airlock", colour="ff4a36", front="airlock", solo=True, up=True, plate=8.8, cab=(None, "sheet"), r=2.6, cut=True, skin="paint", cloth="punched", knob="knurl"),
    dict(draft=True, name="Avionics", colour="ffc26a", front="avionics", plate=11.6, cab=("punched", "steel"), r=1.2, skin="paint", cloth="punched", knob="knurl"),
    dict(draft=True, name="Apogee", colour="ffc98a", front="apogee", solo=True, cab=("ash", "dusk"), r=1.8, skin="levant", cloth="ash", value=0.55, knob="gold", panel="gold", piping="gold"),
    dict(draft=True, name="Facet", colour="5fd0ff", front="facet", plate=True, cab=("jute", "night"), r=2.6, cut=True, skin="coat", cloth="jute", knob="flat"),
    dict(draft=True, name="Reentry", colour="ff6a22", front="reentry", plate=True, cab=("jute", "dusk"), r=2.6, skin="white", cloth="jute", knob="flat", panel="white"),
    dict(draft=True, name="Radiator", colour="5fe3a0", front="radiator", solo=True, plate=6.6, cab=("wire", "steel"), r=1.2, skin="coat", cloth="wire", knob="knurl", metal=True, deep=6),
    dict(draft=True, name="Array", colour="4a7dff", front="array", up=True, plate=True, cab=("stripe", "night"), r=1.2, skin="paint", cloth="stripe", knob="flat"),
    dict(draft=True, name="Telemetry", colour="9fe8ff", front="telemetry", solo=True, up=True, plate=8.8, cab=("basket", "night"), r=3.4, skin="white", cloth="jute", knob="flat"),
    dict(draft=True, name="Carbon", colour="ffb03a", front="carbon", solo=True, plate=6.6, cab=("graphite", "dusk"), r=1.8, skin="levant", cloth="jute", knob="dome"),
    dict(draft=True, name="Lagrange", colour="ae4dff", front="lagrange", plate=True, cab=("graphite", "dusk"), r=1.8, skin="levant", cloth="jute", knob="flat"),
    dict(draft=True, name="Rover", colour="b8a4ff", front="rover", up=True, plate=True, cab=("wire", "steel"), r=1.8, skin="charcoal", cloth="wire", knob="knurl", deep=6),
    dict(gone=True, colour="ff8a3a", front="", cab=("basket", "dusk"), r=1.8, skin="orange"),
    dict(draft=True, name="Ignition", colour="ffa040", front="ignition", plate=True, cab=("basket", "dusk"), r=1.8, skin="orange", cloth="basket", knob="dome", piping="white", signs=True),
    dict(draft=True, name="Gibeon", colour="5ff0b8", front="gibeon", plate=True, cab=("wire", "steel"), r=1.2, skin="levant", cloth="wire", knob="knurl"),
    dict(draft=True, name="Honeycomb", colour="3fd0ff", front="honeycomb", solo=True, up=True, plate=8.8, cab=("punched", "steel"), r=2.6, skin="coat", cloth="punched", knob="flat", deep=6),
    dict(draft=True, name="Anechoic", colour="c08cff", front="anechoic", solo=True, up=True, plate=8.8, cab=("jute", "night"), r=1.8, skin="paint", cloth="jute", knob="dome", deep=6),
    dict(draft=True, name="Isogrid", colour="ffe0a0", front="isogrid", plate=True, cab=("jute", "night"), r=1.8, skin="levant", cloth="jute", knob="gold", panel="gold", piping="white", deep=5),
    dict(draft=True, name="Redshift", colour="ff2a44", front="redshift", plate=True, cab=("stripe", "night"), r=1.2, skin="coat", cloth="stripe", knob="flat", deep=6),
    dict(draft=True, name="Hull", colour="35c8ff", front="hull", solo=True, up=True, plate=8.8, cab=("jute", "silver"), r=3.4, skin="white", cloth="jute", knob="flat", panel="white"),
    dict(draft=True, name="Ion", colour="6f8cff", front="ion", solo=True, plate=6.6, cab=("punched", "steel"), r=2.6, cut=True, skin="levant", cloth="punched", knob="collar"),
)
# The cabinets of each size: whose (an amp's number) each is like. Never reorder; new ones at the end
CABS = {"4x12": range(1, 15), "2x12": (8, 7, 6, 13, 3, 4, 14), "1x12": (8, 5, 1, 2, 10, 12), "4x10": (9, 11, 4, 7), "2x10": (3, 13, 8, 2),
        "1x10": (10, 14, 1), "8x10": (6, 11, 12), "1x15": (4, 2, 9), "2x15": (13, 8, 1)}
FULL = (15, 19, 24, 27)      # the amps with a full stack too: two 4x12s
SMALL = .86      # the heads without a handle, on a cabinet (owner, 2026-12-23: "those styles tend to be a little smaller")
CHANNELS = {"green": "30e060", "amber": "ff9c1c", "red": "ff2418", "blue": "3a86ff"}
PX = {"lhead": 1500, "lcombo": 1300, "lstack": 1050, "lfull": 800}      # how wide each is rendered; a cabinet's long side 900
CAB_4x12 = 73      # about how high a 4x12 is, its feet too
SAMPLES, SCALE, THREADS = 24, 1.0, 1


def ids(drafts=False):
    """Every image; a gone amp's number is never used again (what's left of it here is what its cabinets are covered in)"""
    amps = [n + 1 for n, a in enumerate(AMPS) if not a.get("gone") and bool(a.get("draft")) == drafts]
    of = [f"{k}-{n}" for k in PX for n in amps if k != "lfull" or n in FULL]
    return of if drafts else of + [f"l{s}-{n + 1}" for s, of in CABS.items() for n in range(len(of))]


# ---- rendering ------------------------------------------------------------------------------------------------------


def shoot(scene, path, samples=None, only=None):
    """only: just these pixels (x0, y0, x1, y1), the rest left empty"""
    s = scene
    s.render.use_border, s.render.use_crop_to_border = only is not None, False
    if only:
        w, h = s.render.resolution_x, s.render.resolution_y
        s.render.border_min_x, s.render.border_max_x = max(0, only[0] / w), min(1, only[2] / w)
        s.render.border_min_y, s.render.border_max_y = max(0, 1 - only[3] / h), min(1, 1 - only[1] / h)
    s.render.engine, s.cycles.device, s.cycles.samples, s.cycles.use_denoising = "CYCLES", "CPU", samples or SAMPLES, True
    s.cycles.max_bounces, s.cycles.transmission_bounces, s.cycles.transparent_max_bounces = 8, 8, 8
    s.render.film_transparent, s.render.resolution_percentage = True, 100
    s.render.threads_mode, s.render.threads = "FIXED", THREADS
    s.view_settings.view_transform, s.view_settings.look = "AgX", "AgX - Punchy"
    s.render.image_settings.file_format, s.render.image_settings.color_mode, s.render.image_settings.color_depth = "PNG", "RGBA", "16"
    ra.render(s, path)


def load(path, size=None):
    """RGBA, 0..1"""
    from PIL import Image
    im = Image.open(path).convert("RGBA")
    return np.asarray(im if size is None or im.size == tuple(size) else im.resize(size, Image.LANCZOS)).astype(np.float32) / 255


def blurred(a, sizes):
    """The light a lit part throws in the lens: itself, blurred at three sizes (pixels) with their shares"""
    from scipy.ndimage import gaussian_filter
    b = np.clip(a - .06, 0, 1)
    return sum(w * np.stack([gaussian_filter(b[..., c], q) for c in range(3)], -1) for q, w in sizes)


def save(a, path, mode="RGB", **kw):
    from PIL import Image
    Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8), mode).save(path, "WEBP", method=6, exact=True, **kw)


def crop_of(a):
    ys, xs = np.nonzero(a[..., 3] > .002)
    return tuple(int(v) for v in (max(0, xs.min() - 4), max(0, ys.min() - 4), min(a.shape[1], xs.max() + 5), min(a.shape[0], ys.max() + 5)))


def render_cab(mid, tex, out):
    size, n = mid[1:].split("-")
    look = AMPS[CABS[size][int(n) - 1] - 1]
    rig = Rig(look["colour"], tex, os.path.join(out, "cache"))
    W, D, H, r = rig.cabinet(1.4, look, size)
    if H < 50 and "front" in look:
        gs.strap_handle(1.4 + H, 18, rig.m, gs.vinyl(tex, "060606", 7.0, .3), rig.m.gunmetal, depth=2.6, rise=1.7)
    ra.WIDTH_PX = int(900 * SCALE * min(1, W / (H + 4)))
    gs.studio(rig.scene, None, 0, 0, None)
    png = os.path.join(out, f"{mid}-raw.png")
    shoot(rig.scene, png)
    a = load(png)
    x0, y0, x1, y1 = crop_of(a)
    save(a[y0:y1, x0:x1], os.path.join(out, f"{mid}.webp"), "RGBA", quality=94)
    os.remove(png)


def render_amp(mid, tex, out):
    kind, n = mid.rsplit("-", 1)
    look = AMPS[int(n) - 1]
    rig = Rig(look["colour"], tex, os.path.join(out, "cache"))
    s, rig.look, z = rig.scene, look, 1.4
    rig.dress(look)
    stack = kind in ("lstack", "lfull")
    for left in {"lstack": (0,), "lfull": (1, 0)}.get(kind, ()):      # from the floor up; left: how many more cabinets go on it
        CW, CD, CH, _ = rig.cabinet(z, look, "4x12", 27 + left * CAB_4x12, 27 + CAB_4x12 * (2 if kind == "lfull" else 1))
        z += CH + 1.4
        rig.dark = z - 16
    before = set(s.objects)
    if kind == "lcombo":
        rig.combo(z, look)
        W, D, H = rig.size
    elif "face" in look:
        W, D, H = getattr(rig, look["face"])(z)
        rig.feet(W, D, z)
    else:
        getattr(rig, "front_" + look["front"])(z, look)
        W, D, H = rig.size
    k, put = 1.0, Matrix()
    if stack:      # its front a little behind the cabinet's; a head without a handle narrower than it
        k = SMALL if "face" in look else 1.0
        put = Matrix.Translation((0, (D * k - CD) / 2 + 1.2, z - 1.4)) @ Matrix.Scale(k, 4) @ Matrix.Translation((0, 0, 1.4 - z))
        for ob in set(s.objects) - before:
            if ob.parent is None: ob.matrix_basis = put @ ob.matrix_basis
    ra.WIDTH_PX = int(PX[kind] * SCALE)
    cam = gs.studio(s, None, 0, 0, None)
    bpy.context.view_layer.update()
    size = (s.render.resolution_x, s.render.resolution_y)
    cm = s.render.resolution_x / cam.data.ortho_scale      # pixels a cm, at the front
    at = lambda p: ra.to_px(s, cam, put @ Vector(p[:3]))
    raw_ = {q: os.path.join(out, f"{mid}-{q}-raw.png") for q in ("off", "lights", "led", "pointer")}
    solid = [o for o in s.objects if o.type in ("MESH", "CURVE", "FONT")]
    lamps = [o for o in s.objects if o.type == "LIGHT" and o not in rig.lamps]
    world = s.world.node_tree.nodes["Background"].inputs[1]
    was_world = world.default_value
    turning = [o for q in rig.pointers for o in q]
    def hide(obs, v=True):
        for o in obs: o.hide_render = v
    def light(on, led=0.0):
        for sock, v in rig.sockets: sock.default_value = v if on else 0
        rig.led_lit.default_value = led
        hide(rig.lamps, not on)
    def room(on):
        hide(lamps, not on)
        world.default_value = was_world if on else 0
    # the amp unlit, no pointers
    hide(turning)
    light(False)
    shoot(s, raw_["off"])
    off = load(raw_["off"], size)
    x0, y0, x1, y1 = crop_of(off)
    w, h = x1 - x0, y1 - y0
    fx, fy = (lambda x: (x - x0) / w), (lambda y: (y - y0) / h)
    save(off[y0:y1, x0:x1], os.path.join(out, f"{mid}.webp"), "RGBA", quality=95)
    # the first knob's pointer: a square round its centre, an odd number of pixels
    half, kr = 0.0, rig.knobs[0][3]
    if rig.pointers:
        for o in solid: o.is_holdout = o not in rig.pointers[0]
        hide(rig.pointers[0], False)
        (cx, cy), q = (int(round(v)) for v in at(rig.knobs[0])), int(math.ceil(kr * k * cm * 1.15))
        shoot(s, raw_["pointer"], only=(cx - q - 2, cy - q - 2, cx + q + 3, cy + q + 3))
        ptr = load(raw_["pointer"], size)
        save(ptr[cy - q:cy + q + 1, cx - q:cx + q + 1], os.path.join(out, f"{mid}-pointer.webp"), "RGBA", lossless=True)
        half = (q + .5) / w
        for o in solid: o.is_holdout = False
        hide(rig.pointers[0])
    # what it lights, by itself: that's what the UI adds
    room(False)
    light(True)
    foot = size[1] if rig.dark is None else min(size[1], int(ra.to_px(s, cam, Vector((0, -13, rig.dark)))[1]))
    shoot(s, raw_["lights"], 32, None if foot == size[1] else (0, 0, size[0], foot))
    a = load(raw_["lights"], size)
    lit = a[..., :3] * a[..., 3:]
    if foot < size[1]: lit *= np.clip((foot - np.arange(size[1])) / (6 * cm), 0, 1)[:, None, None]
    u = cm * k / 20.0      # the lens's glow goes with the head's size
    lens = ((4 * u, .22), (14 * u, .22), (42 * u, .20))
    lit = np.clip(1 - (1 - lit) * (1 - blurred(lit, lens)), 0, 1) * off[..., 3:]
    save(lit[y0:y1, x0:x1], os.path.join(out, f"{mid}-lights.webp"), quality=92)
    # the channel LED's light, white
    light(False, 1.3)
    lx, ly, lr = *at(rig.led_at), rig.led_at[3] * k * cm
    b = int(round(lr * 9))
    gx0, gy0, gx1, gy1 = max(x0, int(lx) - b), max(y0, int(ly) - b), min(x1, int(lx) + b), min(y1, int(ly) + b)
    shoot(s, raw_["led"], 32, (gx0, gy0, gx1, gy1))
    a = load(raw_["led"], size)
    glow = (a[..., :3] * a[..., 3:]).max(-1, keepdims=True).repeat(3, -1)
    glow = np.clip(1 - (1 - glow) * (1 - blurred(glow, ((lr * .8, .35), (lr * 2.4, .30)))), 0, 1) * off[..., 3:]
    yy, xx = np.mgrid[0:size[1], 0:size[0]]
    glow *= np.clip((b - np.hypot(xx - lx, yy - ly)) / (b * .4), 0, 1)[..., None]
    save(glow[gy0:gy1, gx0:gx1], os.path.join(out, f"{mid}-glow.webp"), lossless=True)
    # where everything is, for PedalFaces.cpp
    f = lambda *v: ", ".join(f"{q:.4f}f" for q in v)
    knobs = [(name, fx(round(at(p)[0]) + .5), fy(round(at(p)[1]) + .5), p[3] * k * cm / w) for name, p in zip(KNOBS, rig.knobs)]
    sx, sy = at(rig.power_at)
    on = (fx(gx0), fy(gy0), (gx1 - gx0) / w, (gy1 - gy0) / h)
    face = f'{{ "{mid}",\n  {{ ' + ", ".join(f'{{ "{n}", {f(*v)} }}' for n, *v in knobs) + f' }},\n  {{}}, {{ {f(fx(sx), fy(sy), rig.power_at[3] * k * cm / w)} }}, {{}} }},'
    dots = kr * 1.36 * k * cm / w if rig.pointers else 0.0
    sprites = f'{{ "{mid}", {half:.5f}f, {f(*on)}, 0.0f, 0.0f, 0.0f, 0.0f, 0u, 0x{CHANNELS["green"]}u, {dots:.4f}f, 0x{look["colour"]}u }},'
    with open(os.path.join(out, f"{mid}.json"), "w") as o:
        json.dump(dict(kind="amp", id=mid, size=[w, h], knobs=knobs, half=half, on=on, dots=dots, colour=look["colour"], cpp_face=face, cpp_sprites=sprites), o, indent=1)
    for v in raw_.values():
        if os.path.exists(v): os.remove(v)


# ---- pictures, installing -------------------------------------------------------------------------------------------


def shown(mid, out, channel="green"):
    """What the plugin draws while the block is on, over its dark"""
    from PIL import Image
    im = Image.open(os.path.join(out, f"{mid}.webp")).convert("RGBA")
    W, H = im.size
    a = np.asarray(im).astype(np.float32) / 255
    a = np.dstack([a[..., :3] * a[..., 3:] + np.array((9, 10, 13)) / 255 * (1 - a[..., 3:])])
    if not os.path.exists(os.path.join(out, f"{mid}.json")): return Image.fromarray((a * 255 + .5).astype(np.uint8))
    with open(os.path.join(out, f"{mid}.json")) as f: info = json.load(f)
    part = lambda p, mode="RGB": Image.open(os.path.join(out, f"{mid}-{p}.webp")).convert(mode)
    def add(b, x, y, tint=(1, 1, 1)):
        b = np.asarray(b).astype(np.float32) / 255 * np.array(tint)
        q0, r0, q1, r1 = max(0, x), max(0, y), min(W, x + b.shape[1]), min(H, y + b.shape[0])
        a[r0:r1, q0:q1] += b[r0 - y:r1 - y, q0 - x:q1 - x]
    rgb = lambda c: [int(c[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    add(part("lights"), 0, 0)
    add(part("glow"), round(info["on"][0] * W), round(info["on"][1] * H), rgb(CHANNELS[channel]))
    yy, xx = np.mgrid[0:H, 0:W]
    ptr = part("pointer", "RGBA") if info["half"] else None
    for i, ((_, x, y, r), v) in enumerate(zip(info["knobs"], VALUES) if ptr else ()):
        x, y, turn = x * W, y * H, 135 - 270 * v
        p = np.asarray(ptr.rotate(turn, Image.BICUBIC)).astype(np.float32) / 255
        q0, r0 = round(x - p.shape[1] / 2), round(y - p.shape[0] / 2)
        c = a[r0:r0 + p.shape[0], q0:q0 + p.shape[1]]
        c[:] = c * (1 - p[..., 3:]) + p[..., :3] * p[..., 3:]
        for j in range(11):
            t = math.radians(-135 + 27 * j)
            if j <= v * 10 + .01:
                d = np.hypot(xx - x - info["dots"] * W * math.sin(t), yy - y + info["dots"] * W * math.cos(t))
                a += np.clip(info["dots"] * W * .045 - d + .5, 0, 1)[..., None] * np.array(rgb(info["colour"]))
    return Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8))


def install(out, only=()):
    """What's rendered into resources/, and the faces into PedalFaces.cpp; only: just these. What's no longer in ids() goes"""
    import re
    from PIL import Image
    amps, cabs = (os.path.join(ROOT, "resources", d) for d in ("amps", "cabs"))
    parts = os.path.join(amps, "parts")
    every = ids()
    new = [m for m in every if m in only] if only else every
    missing = [m for m in new if not os.path.exists(os.path.join(out, f"{m}.webp"))]
    if missing: sys.exit(f"not rendered: {missing}")
    of = lambda f: re.match(r"l\w+-\d+", f)
    for d in (amps, os.path.join(amps, "thumbs"), cabs, os.path.join(cabs, "thumbs"), parts, os.path.join(parts, "thumbs")):
        for f in os.listdir(d):      # the pedals' parts are there too: they're no l...-<n>
            if of(f) and (of(f)[0] in new or of(f)[0] not in every): os.remove(os.path.join(d, f))
    def thumb(src, dst, long):
        im = Image.open(src)
        k = long / (im.width if long == 384 else max(im.size))
        im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS).save(dst, "WEBP", quality=92, method=6, exact=True)
    infos = {}
    for m in new:
        src, cab = os.path.join(out, f"{m}.webp"), m.split("-")[0] not in PX
        home = cabs if cab else amps
        shutil.copyfile(src, os.path.join(home, f"{m}.webp"))
        thumb(src, os.path.join(home, "thumbs", f"{m}.webp"), 320 if cab else 384)
        if cab: continue
        with open(os.path.join(out, f"{m}.json")) as f: infos[m] = json.load(f)
        for p in ("lights", "glow", "pointer"):
            f = os.path.join(out, f"{m}-{p}.webp")
            if os.path.exists(f) and (p != "pointer" or infos[m]["half"]): shutil.copyfile(f, os.path.join(parts, f"{m}-{p}.webp"))
        thumb(os.path.join(out, f"{m}-lights.webp"), os.path.join(parts, "thumbs", f"{m}-lights.webp"), 384)
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")
    with open(path) as f: src = f.read()
    for tag, key in (("FACES", "cpp_face"), ("SPRITES", "cpp_sprites")):
        i, j = src.index(f"// RENDERED-{tag}-BEGIN\n") + len(f"// RENDERED-{tag}-BEGIN\n"), src.index(f"// RENDERED-{tag}-END")
        had = {re.match(r' *\{ "([^"]+)"', v)[1]: v for v in re.split(r'(?m)^(?= *\{ "l)', src[i:j]) if v.strip()}
        had = {m: v.rstrip(" ") for m, v in had.items()} | {m: "".join("        " + l + "\n" for l in v[key].splitlines()) for m, v in infos.items()}
        tail = src[i:j][len(src[i:j].rstrip(" ")):]
        src = src[:i] + "".join(had[m] for m in every if m in had) + tail + src[j:]
    with open(path, "w") as f: f.write(src)


def main():
    global SAMPLES, SCALE, THREADS
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=["render", "sheet", "install"])
    ap.add_argument("out")
    ap.add_argument("names", nargs="*")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--channel", choices=list(CHANNELS), default="green", help="a sheet's channel lights")
    ap.add_argument("--samples", type=int, default=SAMPLES)
    ap.add_argument("--scale", type=float, default=SCALE, help="smaller, for a quick look")
    ap.add_argument("--threads", type=int, default=THREADS)
    ap.add_argument("--shard", default="0/1", help="K/N: every Nth from the Kth, to run N at once")
    ap.add_argument("--skip-done", action="store_true")
    ap.add_argument("--drafts", action="store_true", help="the drafts, instead of the amps")
    ap.add_argument("--cols", type=int, default=2)
    ap.add_argument("--cell", type=int, nargs=2, default=(1100, 480))
    args = ap.parse_args()
    SAMPLES, SCALE, THREADS = args.samples, args.scale, args.threads
    out = os.path.abspath(args.out)
    os.makedirs(os.path.join(out, "cache"), exist_ok=True)
    if args.action == "install": return install(out, args.only or ())
    if args.action == "render":
        k, n = map(int, args.shard.split("/"))
        tex = gs.make_textures(os.path.join(out, "cache"))
        for m in [m for m in (ids(True) if args.drafts else ids()) + (ids(True) if args.only else []) if not args.only or m in args.only][k::n]:
            amp = m.split("-")[0] in PX
            if args.skip_done and os.path.exists(os.path.join(out, f"{m}.json" if amp else f"{m}.webp")): continue
            (render_amp if amp else render_cab)(m, tex, out)
            print("rendered", m, flush=True)
        return
    from PIL import Image, ImageDraw, ImageFont
    path, names, (cw, ch) = args.names[0], args.names[1:] or ids(), args.cell
    s = Image.new("RGB", (args.cols * cw, -(-len(names) // args.cols) * ch), (9, 10, 13))
    for i, m in enumerate(names):
        im = shown(m, out, args.channel)
        top = max(ch // 11, 18)     # the strip for its ID
        im.thumbnail((cw - 10, ch - top - 8), Image.LANCZOS)
        s.paste(im, (i % args.cols * cw + (cw - im.width) // 2, i // args.cols * ch + top + (ch - top - im.height) // 2))
        # its ID, as the plugin shows it (ampLabel() in FileLooks.cpp), and the amp's name
        kind, n = m.rsplit("-", 1)
        label = {"lhead": "H", "lcombo": "C", "lstack": "S", "lfull": "F"}.get(kind)
        if label: ImageDraw.Draw(s).text((i % args.cols * cw + 14, i // args.cols * ch + 4), f"{label}{n}  {AMPS[int(n) - 1].get('name', '')}",
                                         font=ImageFont.truetype(os.path.join(ROOT, "resources/fonts/Jost[wght].ttf"), max(ch // 16, 12)), fill=(235, 238, 245))
    s.save(path)


if __name__ == "__main__":
    main()
