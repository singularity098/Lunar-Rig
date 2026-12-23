# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The amps NAM models show and the cabinets IRs show, out of the same space as the pedals and the logo (owner, 2026-12-23;
Architecture decisions log 62, 63): fourteen heads, a combo and a half stack of each, and cabinets in nine sizes.

    python3 tools/blender/gear_space.py render OUTDIR [--only ID ...] [--skip-done] [--shard K/N] [--samples N] [--scale S]
    python3 tools/blender/gear_space.py sheet OUTDIR PICTURE ID ... [--cols N] [--cell W H] [--channel green|amber|red|blue]
    python3 tools/blender/gear_space.py install OUTDIR

ids: lhead-<n>, lcombo-<n>, lstack-<n> (n: the amp's place in AMPS), l<size>-<n> (CABS). An amp is a plain dark enclosure with
one idea out of space, lit in one colour, as a pedal has its glyph; the first seven are one clean face without a handle, the
others a grille over a panel. The cabinets are nearly ordinary: cloth of every darkness, steel mesh, punched black sheet (no bars: owner); no light, no
name on them. Built from gear_studio.py's parts, light and camera.

An amp's image is the amp unlit, its knobs without their pointers. Its parts: "-lights" (all it lights, in its own colours,
which the UI adds while the block is on), "-glow" (the channel LED's light, in white, added in the channel's colour),
"-pointer" (the first knob's), and the Umbra's "-meteor", its big volume knob's pointer (light too, added).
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
        self.knobs, self.pointers, self.meteor = [], [], []      # (x, y, z, radius); the objects that turn
        self.power_at = self.led_at = self.led_lit = None
        self.low = 0.0      # a combo's: how much of the box is under what a head has
        self.up = False      # its controls on top, facing up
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
        self.off = p("off", (.045, .046, .05), roughness=.5)      # a dot that isn't lit
        self.lit, self.soft, self.hot = self.glow(1.25), self.glow(.4), self.glow(2.3, white=.55)
        c = [v + (1 - v) * .75 for v in self.light]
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
            discs([dx], [dz], .085, y - .012, self.off)
        if label: ra.text(name or NAMES[i], self.med, .92, x, y - .01, z + (-1 if below else 1) * (r + 1.62), self.ink, spacing=1.22)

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

    def moon(self, mx, zc, y, s=1.0, turns=False):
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
        # the meteor: where the logo has it, its tail past the rim; or pointing up, to turn with the volume
        at = 0 if turns else 45
        before = set(self.scene.objects)
        d = np.array([math.sin(math.radians(at)), math.cos(math.radians(at))])
        tail, tip = (11.4 if turns else 13.2) * s, 5.3 * s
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
        if turns:
            self.meteor = list(set(self.scene.objects) - before)
            self.knobs.append((mx, y - .2, zc, R))

    # ---- the heads: what fills a head's front. (z0: its underside)

    def umbra(self, z0):
        """The logo: the moon is the volume, the meteor its pointer"""
        W, D, H = 72, 26, 25
        ow, oh, zc = self.box(W, D, H, z0, 5.0, self.coat, frame=.9, recess=2)
        y = -D / 2 + .55
        slab(ow - .1, oh - .1, 4.05, y + 1, y, 0, zc, self.face)
        R, mx = 8.7, W / 2 - 13.4
        x0 = -W / 2 + 5.2
        self.name("UMBRA", x0 - .1, zc + oh / 2 - 3.2, y)
        self.input(x0 + .7, zc - 3.6, y)
        for i in range(4): self.dial(i, x0 + 9.2 + i * 7.6, zc - 3.6, y, 1.85)
        self.moon(mx, zc, y, turns=True)
        self.power(mx - R - 4.2, zc + 5.6, y, .85, label=False, led=(-3.6, 0))
        ra.text("VOLUME", self.med, .92, mx - R - 2.1, y - .01, zc - R + .6, self.ink, align="CENTER", spacing=1.22)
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

    def perigee(self, z0):
        """One long orbit round the controls, the power button what it goes round; brightest and fastest nearest to it"""
        W, H = 74, 17.0 if self.low else 23.5
        ow, oh, zc, y = self.plain(z0, W, H, 7.0 if self.low else 9.0)
        a, b = ow / 2 - (2.4 if self.low else 3.4), oh / 2 - (1.3 if self.low else 3.6)
        t = np.linspace(0, TAU, 700)
        x, z = a * np.cos(t), zc + b * np.sin(t)
        near = np.clip(.5 + .5 * x / a, 0, 1)
        self.fading(np.stack([x, z], -1), .07 + .13 * near ** 2, .14 + .86 * near ** 2.4, y)
        q = 1.02                                                    # the moonlet on it
        px, pz = a * math.cos(q), zc + b * math.sin(q)
        gs.lathe("moonlet", [(.95 * math.cos(v), .75 * math.sin(v)) for v in np.linspace(0, 1.5, 10)], px, y, pz, self.edge)
        kz = zc + (.5 if self.low else -.5)
        for i in range(5): self.dial(i, -18.6 + i * 8.3, kz, y, 1.9, "flat")
        self.power(26.2, kz, y, 1.25, False)
        self.input(-26.6, kz, y, False)
        self.name("PERIGEE", -4, zc - b + (1.75 if self.low else 2.1), y, 1.25, "CENTER")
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

    def comet(self, z0):
        """One comet over the controls, its two tails behind it"""
        W, H = 72, 19 if self.low else 24
        ow, oh, zc, y = self.plain(z0, W, H, 3.2, True)
        t = np.linspace(0, 1, 260)
        head = np.array([-18.0, zc + (-5.6 if self.low else 2.7)])      # a combo's knobs are at the top, over it
        for bend, w, g in ((4.6, .40, 1.0), (6.2, .14, .6), (3.2, .14, .6), (7.6, .09, .4), (2.0, .09, .4)):
            p = np.stack([head[0] + 48.5 * t, head[1] + bend * (.5 if self.low else 1) * t ** 1.55], -1)
            ok = p[:, 1] < zc + oh / 2 - .5 - np.clip(p[:, 0] - (ow / 2 - 2.8), 0, None)
            ok &= p[:, 0] < ow / 2 - .4
            self.fading(p[ok], (w * (1 - .8 * t) + .02)[ok], (g * (1 - t) ** 1.5)[ok], y, 2.4, .35)
        discs([head[0]], [head[1]], .62, y - .03, self.glow(3.0, .7), n=40)
        kz = zc + (oh / 2 - 5.2 if self.low else -4.9)
        self.input(-28.6, kz, y, False); self.power(28.6, kz, y, .95, False)
        for i in range(5): self.dial(i, -17.2 + i * 8.6, kz, y, 1.85, "flat")
        self.name("COMET", -ow / 2 + 4.6, zc + (1.9 - oh / 2 if self.low else oh / 2 - 3.0), y)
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
        self.input(-26.6, kz + .1, y)
        for i in range(5): self.dial(i, -16.4 + i * 8.2, kz, y, 1.85, look.get("knob", "flat"))
        self.power(26.8, kz + .1, y, .85, led=(-5.0, 0))

    # ---- the combos (owner, 2026-12-23): "typically combo amps have their controls all the way at the top if they're on the
    # front, or they're on the top facing upwards, which would not be viewable from the front very well which is perfectly fine"

    def combo(self, z0, look):
        """The amp and two 12s in one box: its controls along the top of the front, or on top (`up`); under them its figure, on
        the speakers' own cloth or on a band over them"""
        self.up = look.get("up", False)
        if "face" in look and look.get("band"):      # its face, lower, over the speakers
            W, frame = {"horizon": (72, 1.0), "perigee": (74, .9), "aurora": (72, .9), "comet": (72, .9)}[look["face"]]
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
        W, D = 70, 27
        face = "face" in look
        r, cut, fr = look["r"], look.get("cut", False), 1.0 if face else 1.7
        tall = look.get("tall", 0)      # the panel's part under its knobs, where its figure is
        ph, plate = 0 if self.up else 8.9 + tall, 9.6 if look.get("plate") else 0
        h, sx = opening(W - 2 * fr)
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
        self.spots = [seen_at(k * sx, cz, 4.1, z0 + H, W) for k in (-1, 1)]
        q, c, light = max(min(r_in, 6), .4), *look["cab"]
        self.grille(ow - .4, h + curve - .1, q, cut, y, cz + curve / 2, FRONTS[light](self, c), [(a, b - cz - curve / 2) for a, b in self.spots], TONES[light], R)
        slab(ow, oh, r_in, F + 10, F + 9.8, 0, zc, self.deep, cut)
        if look.get("trim"): self.rim(ow - .65, h - .35, q, cut, y - .15, cz, .14, self.trim)
        if not face and not self.up: gs.strap_handle(z0 + H, 18, self.m, gs.vinyl(self.tex, "060606", 7.0, .3), self.m.gunmetal, depth=2.6, rise=1.7)
        self.size = (W, D, H)
        if self.up: self.led(-ow / 2 + 3.4, (g if plate else bot) + 2.15, y - .02, label=False)
        return ow, g if plate else bot, g + plate, y, r_in, cut

    def controls_on_top(self, zt, D, look):
        """The panel let into the box's top, its knobs standing up: from the front, a row of them along the edge"""
        before, self.up = set(self.scene.objects), False
        led = self.led_at, self.led_lit
        slab(62, 9.6, .8, 0, -.12, 0, 0, self.face)      # built upright, then laid down
        self.input(-26.6, 0, -.12)
        for i in range(5): self.dial(i, -16.4 + i * 8.2, -.5, -.12, 1.85, look.get("knob", "flat"))
        self.power(26.8, 0, -.12, .95, led=None)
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
        ra.text(body, self.med, 1.12, ow / 2 - 2.0 if x is None else x, y - .05, gb + 1.75, self.ink, align="RIGHT", spacing=1.4, extrude=.03)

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

    def front_pulsar(self, z0, look):
        """A few pulses across the middle of a head's cloth, on a combo's face"""
        box = self.amp(z0, look)
        cz, y, k, behind = self.front(box, look), box[3], 1.0, self.deep
        if self.low: cz, y, k, behind = self.below[0] + 4.1, self.below[1] + .03, .78, self.face
        rng = np.random.default_rng(1919)
        x = np.linspace(-11.5, 11.5, 420)
        for i in range(6):
            env = np.exp(-(np.abs(x) / 5.2) ** 3)
            h = sum(rng.uniform(.3, 1) ** 1.5 * np.exp(-((x - rng.uniform(-4.6, 4.6)) / rng.uniform(.3, .8)) ** 2) for _ in range(6))
            z = cz + k * (1.9 - i * .98 + 1.15 * env * h)
            yy = y - .08 - .05 * i
            raw(np.concatenate([np.stack([x, np.full(420, yy), z], -1), np.stack([x, np.full(420, yy), np.maximum(z - k * 1.6 * env * np.clip(h, 0, 1), cz - 4.2 * k)], -1)]),
                np.stack([np.arange(419), np.arange(1, 420), np.arange(421, 840), np.arange(420, 839)], -1), behind)
            ribbon(np.stack([x, z], -1), .105, yy - .012, self.glow(1.5, .1, True), np.clip((11.5 - np.abs(x)) / 6, 0, 1) * (.45 + .55 * np.clip(env * h, 0, 1)))
        self.tag("PULSAR", box)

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

    def front_orrery(self, z0, look):
        """Three orbits and their planets, a badge's size; none on a combo's cloth (owner, 2026-12-23)"""
        box = self.amp(z0, look)
        self.tag("ORRERY", box)
        if self.low: return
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

    # ---- the cabinets

    def cabinet(self, z0, look, size, head=0):
        """As cabinets are, in its amp's covering, corners and trim, no name on it. The margin round the speakers even. head: how
        high what's on it is"""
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
        at = [seen_at((i - (cols - 1) / 2) * p, zc + (j - (rows - 1) / 2) * p, 4.2, z0 + H + head, max(W, H + head)) for j in range(rows) for i in range(cols)]
        at = [(x, z - zc) for x, z in at]
        self.grille(ow - .5, oh - .5, max(r_in, .4), cut, y, zc, FRONTS[light](self, c), at, TONES[light], R)
        if look.get("trim"): self.rim(ow - .7, oh - .7, max(r_in, .4), cut, y - .2, zc, .17, self.trim)
        if look.get("ring"):
            for x, z in at: self.ring(x, zc + z + .4, y, R)
        for sx in (-1, 1): gs.foot(sx * (W / 2 - 7), -D / 2 + 5, z0, self.m, 2.0, 1.5)
        return W, D, H, r


# a cabinet's front (owner, 2026-12-23: "some we should barely be able to see the speakers behind the cloth ... others may have
# black metal grate"): "night", cloth so dark the speakers are barely there; "dusk"; "day", where they show; "steel", a mesh; "sheet", punched
TONES = {"night": .022, "dusk": .05, "day": .13, "steel": .020, "sheet": .05}
FRONTS = {"night": lambda g, c: g.cloth(c, .05, .38), "dusk": lambda g, c: g.cloth(c, .08, .75), "day": lambda g, c: g.cloth(c, .14, 1.3),
          "steel": lambda g, c: g.cloth(c), "sheet": lambda g, c: g.sheet()}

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
    dict(name="Perigee", colour="ff5f7a", face="perigee", band=True, cab=("wire", "steel"), r=6.5, skin="coat"),
    dict(name="Aurora", colour="5fe88a", face="aurora", up=True, band=True, cab=("stripe", "night"), r=2.4, skin="coat"),
    dict(name="Comet", colour="8fc8ff", face="comet", band=True, cab=(None, "sheet"), r=3.2, cut=True, skin="coat"),
    dict(name="Umbra", colour="7f7cff", front="umbra", cab=("jute", "day"), r=3.4, skin="levant", cloth="jute", knob="flat", trim=True),
    dict(name="Horizon", colour="3fa9ff", front="horizon", cab=("basket", "night"), r=1.8, skin="coat", cloth="basket", knob="flat", brow=True),
    dict(name="Pulsar", colour="dfe6ff", front="pulsar", tall=6.6, cab=("stripe", "dusk"), r=1.2, skin="levant", cloth="stripe", knob="dome", trim=True),
    dict(name="Lander", colour="ff9a3c", front="lander", plate=True, cab=("punched", "steel"), r=2.6, cut=True, skin="paint", cloth="punched", knob="knurl", deep=9),
    dict(name="Orrery", colour="4fe0b4", front="orrery", up=True, cab=("graphite", "day"), r=1.8, skin="charcoal", cloth="jute", knob="flat", trim=True, ring=True),
    dict(name="Regolith", colour="c566ff", front="regolith", plate=True, cab=("wire", "steel"), r=1.2, skin="paint", cloth="wire", knob="collar"),
    dict(name="Deep Field", colour="4fd2ec", front="deepfield", up=True, plate=True, cab=("punched", "steel"), r=1.2, skin="coat", cloth="punched", knob="knurl", metal=True),
)
# The cabinets of each size: whose (an amp's number) each is like. Never reorder; new ones at the end
CABS = {"4x12": range(1, 15), "2x12": (8, 7, 6, 13, 3, 4, 14), "1x12": (8, 5, 1, 2, 10, 12), "4x10": (9, 11, 4, 7), "2x10": (3, 13, 8, 2),
        "1x10": (10, 14, 1), "8x10": (6, 11, 12), "1x15": (4, 2, 9), "2x15": (13, 8, 1)}
SMALL = .86      # the heads without a handle, on a cabinet (owner, 2026-12-23: "those styles tend to be a little smaller")
CHANNELS = {"green": "30e060", "amber": "ff9c1c", "red": "ff2418", "blue": "3a86ff"}
PX = {"lhead": 1500, "lcombo": 1300, "lstack": 1050}      # how wide each is rendered; a cabinet's long side 900
SAMPLES, SCALE, THREADS = 24, 1.0, 1


def ids():
    return [f"{k}-{n + 1}" for k in PX for n in range(len(AMPS))] + [f"l{s}-{n + 1}" for s, of in CABS.items() for n in range(len(of))]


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
    if kind == "lstack":
        CW, CD, CH, _ = rig.cabinet(z, look, "4x12", 27)
        z += CH + 1.4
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
    if kind == "lstack":      # its front a little behind the cabinet's; a head without a handle narrower than it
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
    raw_ = {q: os.path.join(out, f"{mid}-{q}-raw.png") for q in ("off", "lights", "led", "pointer", "meteor")}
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
    hide(turning + rig.meteor)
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
    hide([o for o in rig.lamps if o in rig.meteor])
    shoot(s, raw_["lights"], 32)
    a = load(raw_["lights"], size)
    lit = a[..., :3] * a[..., 3:]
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
    # the moon's meteor, straight up
    big = 0.0
    if rig.meteor:
        light(True)
        # what else is lit is left out: only the meteor's own materials and its flash
        hide([o for o in solid if o not in rig.meteor and any(m and m.name.startswith("lit") for m in o.data.materials)])
        hide(rig.meteor, False)
        hide([o for o in rig.lamps if o not in rig.meteor])
        mx, my = (int(round(v)) for v in at(rig.knobs[4]))
        q = int(round(12.4 * k * cm))
        shoot(s, raw_["meteor"], 48, (mx - q, my - q, mx + q + 1, my + q + 1))
        a = load(raw_["meteor"], size)
        met = a[..., :3] * a[..., 3:]
        met = np.clip(1 - (1 - met) * (1 - blurred(met, lens)), 0, 1)
        met = np.pad(met, ((q, q), (q, q), (0, 0)))[my:my + 2 * q + 1, mx:mx + 2 * q + 1]
        yy, xx = np.mgrid[-q:q + 1, -q:q + 1]
        save(met * np.clip((q - np.hypot(xx, yy)) / (q * .08), 0, 1)[..., None], os.path.join(out, f"{mid}-meteor.webp"), quality=94)
        big = (q + .5) / w
    # where everything is, for PedalFaces.cpp
    f = lambda *v: ", ".join(f"{q:.4f}f" for q in v)
    knobs = [(name, fx(round(at(p)[0]) + .5), fy(round(at(p)[1]) + .5), p[3] * k * cm / w) for name, p in zip(KNOBS, rig.knobs)]
    sx, sy = at(rig.power_at)
    on = (fx(gx0), fy(gy0), (gx1 - gx0) / w, (gy1 - gy0) / h)
    face = f'{{ "{mid}",\n  {{ ' + ", ".join(f'{{ "{n}", {f(*v)} }}' for n, *v in knobs) + f' }},\n  {{}}, {{ {f(fx(sx), fy(sy), rig.power_at[3] * k * cm / w)} }}, {{}} }},'
    dots = kr * 1.36 * k * cm / w if rig.pointers else 0.0
    sprites = f'{{ "{mid}", {half:.5f}f, {f(*on)}, 0.0f, 0.0f, 0.0f, 0.0f, 0u, 0x{CHANNELS["green"]}u, {dots:.4f}f, 0x{look["colour"]}u, {big:.4f}f }},'
    with open(os.path.join(out, f"{mid}.json"), "w") as o:
        json.dump(dict(kind="amp", id=mid, size=[w, h], knobs=knobs, half=half, on=on, big=big, dots=dots, colour=look["colour"], cpp_face=face, cpp_sprites=sprites), o, indent=1)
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
        if info["big"] and i == 4:
            m = part("meteor").rotate(turn, Image.BICUBIC)
            add(m, round(x - m.width / 2), round(y - m.height / 2))
            continue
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


def install(out):
    """All of it into resources/, in place of what's there, and the faces into PedalFaces.cpp"""
    from PIL import Image
    amps, cabs = (os.path.join(ROOT, "resources", d) for d in ("amps", "cabs"))
    parts = os.path.join(amps, "parts")
    every, missing = ids(), [m for m in ids() if not os.path.exists(os.path.join(out, f"{m}.webp"))]
    if missing: sys.exit(f"not rendered: {missing}")
    for d in (amps, os.path.join(amps, "thumbs"), cabs, os.path.join(cabs, "thumbs"), parts, os.path.join(parts, "thumbs")):
        for f in os.listdir(d):
            if f.endswith(".webp") and not f.startswith(("pedal-", "apedal-")): os.remove(os.path.join(d, f))      # the pedals' parts are there too
    def thumb(src, dst, long):
        im = Image.open(src)
        k = long / (im.width if long == 384 else max(im.size))
        im.resize((max(1, round(im.width * k)), max(1, round(im.height * k))), Image.LANCZOS).save(dst, "WEBP", quality=92, method=6, exact=True)
    infos = []
    for m in every:
        src, cab = os.path.join(out, f"{m}.webp"), m.split("-")[0] not in PX
        home = cabs if cab else amps
        shutil.copyfile(src, os.path.join(home, f"{m}.webp"))
        thumb(src, os.path.join(home, "thumbs", f"{m}.webp"), 320 if cab else 384)
        if cab: continue
        with open(os.path.join(out, f"{m}.json")) as f: infos.append(json.load(f))
        for p in ("lights", "glow", "pointer", "meteor"):
            f = os.path.join(out, f"{m}-{p}.webp")
            if os.path.exists(f) and (p != "pointer" or infos[-1]["half"]): shutil.copyfile(f, os.path.join(parts, f"{m}-{p}.webp"))
        thumb(os.path.join(out, f"{m}-lights.webp"), os.path.join(parts, "thumbs", f"{m}-lights.webp"), 384)
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")
    with open(path) as f: src = f.read()
    for tag, key in (("FACES", "cpp_face"), ("SPRITES", "cpp_sprites")):
        i, j = src.index(f"// RENDERED-{tag}-BEGIN\n") + len(f"// RENDERED-{tag}-BEGIN\n"), src.index(f"// RENDERED-{tag}-END")
        src = src[:i] + "".join("        " + l + "\n" for v in infos for l in v[key].splitlines()) + src[j:]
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
    ap.add_argument("--cols", type=int, default=2)
    ap.add_argument("--cell", type=int, nargs=2, default=(1100, 480))
    args = ap.parse_args()
    SAMPLES, SCALE, THREADS = args.samples, args.scale, args.threads
    out = os.path.abspath(args.out)
    os.makedirs(os.path.join(out, "cache"), exist_ok=True)
    if args.action == "install": return install(out)
    if args.action == "render":
        k, n = map(int, args.shard.split("/"))
        tex = gs.make_textures(os.path.join(out, "cache"))
        for m in [m for m in ids() if not args.only or m in args.only][k::n]:
            amp = m.split("-")[0] in PX
            if args.skip_done and os.path.exists(os.path.join(out, f"{m}.json" if amp else f"{m}.webp")): continue
            (render_amp if amp else render_cab)(m, tex, out)
            print("rendered", m, flush=True)
        return
    from PIL import Image
    path, names, (cw, ch) = args.names[0], args.names[1:] or ids(), args.cell
    s = Image.new("RGB", (args.cols * cw, -(-len(names) // args.cols) * ch), (9, 10, 13))
    for i, m in enumerate(names):
        im = shown(m, out, args.channel)
        im.thumbnail((cw - 10, ch - 10), Image.LANCZOS)
        s.paste(im, (i % args.cols * cw + (cw - im.width) // 2, i // args.cols * ch + (ch - im.height) // 2))
    s.save(path)


if __name__ == "__main__":
    main()
