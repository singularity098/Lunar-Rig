# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The pedals' hardware (owner, 2026-12-22: "a handful of unique looking stomp switches, unique knobs, and all of the things
I've mentioned, and just mixing it up a bit throughout all of the pedals, and altering their locations a bit"): enclosures,
knobs, footswitches, LEDs, jacks and power inlets in several makes, where they sit, and dealing them out so that pedals near
each other differ (deal()). decal_pedals.py's Pedal is a Hardware. Units: cm; x right, z up, the face toward -y."""
import math
import os
import random
import sys

import bpy
import bmesh  # noqa: E402  (after bpy, which brings it)
import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import render_amp as ra  # noqa: E402

pi = math.pi

# ---- what there is -----------------------------------------------------------------------------------------------------

BOXES = {  # a stompbox's width, length, depth, the front edge's radius, corner radius, how its edge and corners are made
    "classic": (6.8, 12.2, 3.6, .40, .66, ""), "sharp": (6.9, 12.0, 3.6, .14, .30, ""), "small": (6.1, 11.2, 3.2, .55, .95, ""),
    "pillow": (7.4, 12.4, 4.4, .75, 1.05, ""), "broad": (8.7, 11.4, 3.6, .32, .50, ""), "squat": (8.0, 10.7, 3.4, .45, .80, ""),
    "tall": (6.7, 13.6, 3.6, .30, .45, ""), "slim": (5.7, 12.5, 3.4, .42, .75, ""), "cut": (7.1, 12.1, 3.6, .22, .95, "cut"),
    "bevel": (7.5, 12.6, 3.9, .42, .50, "bevel"), "round": (7.4, 12.0, 3.6, .30, 1.75, ""), "gem": (7.7, 11.5, 3.8, .40, .85, "cut bevel"),
}
KNOBS = ["knurl", "chicken", "dome", "fluted", "silver", "skirt", "bar", "collar", "steel", "facet"]
SWITCHES = ["dome", "mushroom", "dish", "topper", "button", "collar", "lobed", "pad"]
LEDS = ["bezel", "bare", "jewel", "bar", "sunk", "square"]
JACKS = ["hex", "plastic", "low", "black"]
JACK_PLACES = ["sides", "top", "low", "stagger", "high"]
INLETS = ["round", "metal", "block"]
CAPS = ["line", "fader", "round"]
LAYOUTS = {1: ["solo", "aside"], 2: ["row", "wide", "diag", "hero"], 3: ["row", "arc", "vee", "crown", "hero", "tri", "peak"]}
LED_PLACES = ["under", "beside", "above", "shoulder", "between"]
NAMES = ["bottom", "top", "bottom", "over"]


def dealer(seed):
    """Deals from shuffled decks, one per list: never what the two before got if something else fits"""
    rng, decks, before = random.Random(seed), {}, {}
    def deal(key, items, fits=lambda v: True):
        bag, last = decks.setdefault(key, []), before.setdefault(key, [])
        ok = [v for v in items if fits(v)]
        new = [v for v in ok if v not in last] or ok
        while not any(v in new for v in bag): bag += rng.sample(items, len(items))
        v = next(v for v in bag if v in new)
        bag.remove(v)
        before[key] = (last + [v])[-2:]
        return v
    return deal


def outfit(specs, shapes, treadles):
    """Gives every pedal its hardware: `specs` {id: spec} in order, the block types' and the spares' dealt apart, so a new
    type at the end of its table changes no other pedal"""
    dealers = {"a": dealer("types"), "p": dealer("spares")}
    for mid, sp in specs.items():
        deal, rnd, shape, n = dealers[mid[0]], random.Random(mid + "-hardware"), sp["shape"], sp["n"]
        stomp = shape == "stomp"
        if stomp:
            box = sp["box"] = deal("box", list(BOXES), lambda v: sp["finish"] != "edgewear" or "bevel" not in BOXES[v][5])   # a bevel worn all over is too light
            W, L, T, edge, corner, make = BOXES[box]
            W, L, px = W + rnd.uniform(-.12, .12), L + rnd.uniform(-.2, .2), 100
        else:
            W, L, T, edge, corner, px = shapes[shape]
            make = ""
            if shape.startswith("di"):
                W, L = W * rnd.uniform(.94, 1.05), L * rnd.uniform(.96, 1.05)
                edge, corner, make = deal("dibox", [(.40, .60, ""), (.16, .25, ""), (.45, 1.3, ""), (.40, .8, "cut bevel"), (.42, .5, "bevel")], lambda v: sp["finish"] != "edgewear" or "bevel" not in v[2])
            elif shape in treadles: L += rnd.uniform(-.6, 1.0)
            elif sp["type"] == "eq.graphic": W, L, edge, corner, make = 7.7, 11.9, .20, .35, ""
            elif sp["type"] == "eq.parametric": W, L, edge, corner = 6.9, 13.1, .30, 1.2
            elif shape == "eq10": make, corner = "cut", .8
        sp["dims"] = (W, L, T, edge, corner, px, make)
        sp["knob"], sp["ksize"] = deal("knob", KNOBS), rnd.choice([.92, 1, 1, 1.08])
        sp["switch"] = deal("switch", SWITCHES, lambda v: v != "pad" or (stomp and W > 6.6 and L > 11.2))
        sp["ledkind"], sp["jack"], sp["inlet"] = deal("led", LEDS), deal("jack", JACKS), deal("inlet", INLETS)
        sp["jackat"] = deal("jackat", JACK_PLACES)
        sp["inletx"] = rnd.choice([0, 0, -.27, .27]) if sp["jackat"] != "top" else 0
        sp["cap"], sp["rib"], sp["side"] = deal("cap", CAPS), rnd.choice([.40, .46, .56]), rnd.choice([-1, 1])
        sp["drop"], sp["fs_x"], sp["name_at"] = rnd.uniform(0, .25), 0, "bottom"
        if not stomp: continue
        pad = sp["switch"] == "pad"
        sp["layout"] = deal(f"layout{n}", LAYOUTS[n], lambda v: (v not in ("hero", "crown", "tri", "peak") or W > 6.5 or n < 3)
                            and (v not in ("hero", "tri", "peak") or n < 3 or (L > 11.8 and not pad)))
        big = n == 3 and sp["layout"] in ("hero", "tri", "peak")
        if W > 7.3 and not pad: sp["fs_x"] = rnd.choice([0, 1, 1]) * sp["side"] * (W / 2 - 2.35)
        sp["led_place"] = deal("ledat", LED_PLACES, lambda v: (v == "under" and not big and not sp["fs_x"]) if pad or (v == "under") else
                               v == "between" and (sp["layout"] in ("wide", "aside")) or v in ("beside", "shoulder") and W > 5.9
                               or v == "above" and not big) if not pad else "under"
        sp["name_at"] = deal("name", NAMES, lambda v: v == "bottom" or (not pad and not big and L > 11.2 and not (v == "over" and sp["led_place"] == "above")))


# ---- shapes ------------------------------------------------------------------------------------------------------------


def fillet(r0, h0, r1, h1, k=5):
    """A convex quarter round from (r0, h0) up and in to (r1, h1)"""
    return [(r1 + (r0 - r1) * math.cos(pi / 2 * i / k), h0 + (h1 - h0) * math.sin(pi / 2 * i / k)) for i in range(k + 1)]


def finish(bm, name, m, loc=(0, 0, 0), angle=38):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(ob)
    ob.location = loc
    me.materials.append(m)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(angle))
    return ob


def loft(name, rings, m, cx, cz, caps=(True, True), angle=38, seg=14):
    """Rounded rectangles (half width, half height, corner radius, y) joined back to front; seg 1 cuts the corners off"""
    def rrect(hw, hh, r):
        r = max(1e-3, min(r, hw, hh))
        return [(x + r * math.cos(math.radians(a + 90 * i / seg)), z + r * math.sin(math.radians(a + 90 * i / seg)))
                for x, z, a in ((hw - r, hh - r, 0), (r - hw, hh - r, 90), (r - hw, r - hh, 180), (hw - r, r - hh, 270))
                for i in range(seg + 1)]
    bm = bmesh.new()
    vs = [[bm.verts.new((x, y, z)) for x, z in rrect(w, h, r)] for w, h, r, y in rings]
    n = len(vs[0])
    for a, b in zip(vs, vs[1:]):
        for i in range(n):
            bm.faces.new((a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]))
    if caps[0]: bm.faces.new(vs[0])
    if caps[1]: bm.faces.new(vs[-1])
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    return finish(bm, name, m, (cx, 0, cz), angle)


def slab(name, x, z, hw, hh, back, front, edge, corner, m):
    """A rounded box from y `back` to `front`, its front edge rounded"""
    rings = [(hw, hh, corner, back)] + [(hw - edge * (1 - math.cos(a)), hh - edge * (1 - math.cos(a)), corner - edge * .6 * (1 - math.cos(a)),
             front + edge * (1 - math.sin(a))) for a in np.linspace(0, pi / 2, 10)]
    return loft(name, rings, m, x, z)


def lathe(name, prof, m, x, y, z, n=128, axis="y", ripple=None, angle=38):
    """A profile of (radius, height above y toward the viewer) spun; ripple(r, h, k) scales the k-th column's radius"""
    bm = bmesh.new()
    rows = []
    for r, h in prof:
        if r <= 1e-6:
            rows.append([bm.verts.new((0, -h, 0))])
            continue
        rows.append([bm.verts.new((r * q * math.cos(2 * pi * k / n), -h, r * q * math.sin(2 * pi * k / n)))
                     for k in range(n) for q in ((ripple(r, h, k) if ripple else 1),)])
    for a, b in zip(rows, rows[1:]):
        for k in range(n):
            j = (k + 1) % n
            f = list(dict.fromkeys([a[k % len(a)], a[j % len(a)], b[j % len(b)], b[k % len(b)]]))
            if len(f) > 2: bm.faces.new(f)
    ob = finish(bm, name, m, (x, y, z), angle)
    ob.rotation_euler = {"y": (0, 0, 0), "x+": (0, 0, pi / 2), "x-": (0, 0, -pi / 2), "z": (-pi / 2, 0, 0)}[axis]
    return ob


def hexnut(name, R, h, m, x, y, z, axis="y", rot=0.0, sides=6):
    q = 2 * pi / sides
    def rip(r, hh, k):
        a = 2 * pi * k / 120 + rot
        return min(1.0, math.cos(q / 2) / math.cos((a % q) - q / 2) * R / r)
    return lathe(name, [(0, 0), (R, 0), (R, h * .90), (R * .955, h), (0, h)], m, x, y, z, 120, axis, rip, 25)


def thread(z0, z1, r, p=.055):
    out, h = [], z0
    while h < z1:
        out += [(r, h), (r - .02, h + p / 2)]
        h += p
    return out


def prism(name, pts, m, x, y0, y1, z, bevel=.03):
    """An outline (x, z) standing from y0 to y1 (toward the viewer), its front edge bevelled"""
    bm = bmesh.new()
    a, b = [bm.verts.new((u, y0, v)) for u, v in pts], [bm.verts.new((u, y1 + bevel, v)) for u, v in pts]
    c = [bm.verts.new((u * (1 - bevel / max(.05, math.hypot(u, v))), y1, v * (1 - bevel / max(.05, math.hypot(u, v))))) for u, v in pts]
    n = len(pts)
    for p, q in ((a, b), (b, c)):
        for i in range(n): bm.faces.new((p[i], p[(i + 1) % n], q[(i + 1) % n], q[i]))
    bm.faces.new(a)
    bm.faces.new(c)
    return finish(bm, name, m, (x, 0, z), 30)


# ---- the parts ---------------------------------------------------------------------------------------------------------


class Hardware:
    """What Pedal puts on its case. Each part records what the passes and the plugin need of it"""

    def hardware_materials(self):
        m = self.mat
        self.plastic = m("plastic", (.0075, .0075, .0082), 0, .24, .3)
        self.soft = m("soft", (.011, .011, .012), 0, .58)
        self.gun = m("gunmetal", (.125, .13, .142), 1, .28, aniso=.6)
        self.collar = self.glow("collar", .9)

    # ---- the case

    def case(self):
        e, hw, hh, F, make = self.edge, self.W / 2, self.L / 2, self.face, self.make
        r = [(hw - .12, hh - .12, self.corner - .1, self.T / 2), (hw, hh, self.corner, self.T / 2 - .12)]
        if "bevel" in make: r += [(hw, hh, self.corner, F + e), (hw - .03, hh - .03, self.corner - .012, F + e - .03), (hw - e, hh - e, self.corner - e * .6, F)]
        else:
            for a in np.linspace(0, pi / 2, 14):
                d = e * (1 - math.cos(a))
                r.append((hw - d, hh - d, self.corner - d * .6, F + e * (1 - math.sin(a))))
        loft("body", r, self.body, 0, hh, seg=1 if "cut" in make else 14, angle=30 if make else 38)

    def jacks(self):
        W, L, at, kind = self.W, self.L, self.spec["jackat"], self.spec["jack"]
        if at == "top": spots = [(s * W * .29, L, 0, "z") for s in (-1, 1)]
        else:
            zs = {"sides": (4.05, 4.05), "low": (5.6, 5.6), "high": (2.5, 2.5), "stagger": (3.0, 5.0)}[at]
            zs = zs if self.spec["side"] > 0 else zs[::-1]
            spots = [(s * W / 2, L - d, s, ax) for s, ax, d in ((-1, "x-", zs[0]), (1, "x+", zs[1]))]
        for x, z, s, ax in spots:
            def put(prof, m, off=0, angle=38, n=96, ripple=None):
                p = [(r, h + off) for r, h in prof]
                return lathe("jack", p, m, x, 0, z, n, ax, ripple, angle)
            if kind == "low": put([(0, 0), (.60, 0), (.60, .10)] + fillet(.60, .10, .52, .16, 4) + [(.28, .16), (.28, .02)], self.gun)
            elif kind == "plastic":
                put([(0, 0), (.66, 0), (.66, .16)] + fillet(.66, .16, .60, .22, 4) + [(0, .22)], self.plastic)
                put([(.52, .22), (.52, .44), (.47, .50), (.26, .50), (.26, .2)], self.plastic, n=240, angle=20,
                    ripple=lambda r, h, k: 1 - .06 * (k % 12 < 5) if r > .5 else 1)
            else:
                nut, bush = (self.steel, self.steel) if kind == "hex" else (self.black, self.gun)
                put([(0, 0), (.62, 0), (.62, .05), (.58, .07), (0, .07)], self.satin if kind == "hex" else self.black)
                q = pi / 3
                put([(0, .07), (.56, .07), (.56, .25), (.535, .27), (0, .27)], nut, n=120, angle=25,
                    ripple=lambda r, h, k: min(1, math.cos(q / 2) / math.cos((2 * pi * k / 120) % q - q / 2) * .56 / r) if r else 1)
                put([(0, .2)] + thread(.2, .46, .42) + [(.40, .48), (.25, .48), (.25, .2)], bush, angle=15)
        x, kind = self.spec["inletx"] * W, self.spec["inlet"]
        if kind == "block":
            slab_ = ra.box("dc", (1.15, 1.0, .34), (x, 0, L + .15), .08, self.plastic, 3)
        elif kind == "metal":
            lathe("dc", [(0, 0), (.50, 0), (.50, .12), (.46, .16), (0, .16)], self.gun, x, 0, L, 96, "z")
            lathe("dc", [(0, .16)] + thread(.16, .34, .40) + [(.36, .36), (.30, .36), (.30, .1)], self.steel, x, 0, L, 96, "z", angle=15)
        else:
            lathe("dc", [(0, 0), (.62, 0), (.62, .06), (.52, .10), (.52, .34)] + fillet(.52, .34, .46, .40, 3) + [(.33, .40), (.33, 0)],
                  self.rubber, x, 0, L, 96, "z")

    # ---- knobs: each about .62 round and 1 high before scaling; what turns goes in self.pointers

    def knob(self, x, z, r=None, face=None):
        F, R = self.face if face is None else face, r or self.kr
        k, style = R / .62, self.spec["knob"]
        def at(pr): return [(a * k, h * k) for a, h in pr]
        def spin(name, prof, m, n=160, ripple=None, angle=38): return lathe(name, at(prof), m, x, F, z, n, ripple=ripple, angle=angle)
        def flutes(count, depth, lo, hi, sharp=1.0):   # a column's share of the radius, `count` of them round
            def f(a, h, i): return 1 - depth * (.5 + .5 * math.cos(2 * pi * i * count / 288)) ** sharp if lo * k < h < hi * k and a > .3 * k else 1
            return f
        def line(length, mid, h, w=.062): return ra.box("pointer", (w * k, .03, length * k), (x, F - h * k, z + mid * k), .012, self.ptr, 2)
        spin("shadow", [(0, 0), (.67, 0), (.67, .015), (0, .015)], self.dark)
        top = 1.0
        if style in ("knurl", "silver"):
            spin("knob", [(.60, .03), (.62, .05), (.62, .085), (.62, .11), (.62, .92), (.62, .94)], self.satin if style == "silver" else self.black, 288, flutes(48, .035, .10, .93), 22)
            spin("chamfer", [(.62, .94), (.62, .955), (.555, 1.02)], self.steel, angle=20)
            spin("cap", [(.555, 1.02), (.53, 1.02), (.515, 1.005), (0, .985)], self.spun)
            turn = [line(.36, .345, 1.0)]
        elif style == "chicken":
            spin("knob", [(.62, .02), (.62, .16)] + fillet(.62, .16, .52, .26, 5) + [(.40, .30), (.36, .5), (0, .5)], self.plastic)
            arc = [(.30 * math.cos(t), .30 * math.sin(t)) for t in np.linspace(math.radians(158), math.radians(382), 25)]
            nose = [(.075, .60), (.05, .635), (-.05, .635), (-.075, .60)]
            turn = [prism("chicken", [(a * k, b * k) for a, b in arc + nose], self.plastic, x, F - .28 * k, F - .98 * k, z, .05 * k), line(.44, .38, .99, .05)]
        elif style == "dome":
            spin("knob", [(.61, .02), (.62, .08), (.585, .55)] + fillet(.585, .55, .30, .97, 12) + [(.12, 1.0), (0, 1.0)], self.soft)
            turn = [line(.30, .24, 1.0), ra.box("pointer", (.062 * k, .03, .26 * k), (x, F - .87 * k, z + .47 * k), .012, self.ptr, 2)]
            turn[1].rotation_euler = (math.radians(-52), 0, 0)
        elif style == "fluted":
            spin("skirt", [(.62, .02), (.62, .10), (.59, .15), (.50, .17)], self.plastic)
            spin("knob", [(.55, .15), (.545, .2), (.53, .86), (.50, .95), (.44, .99), (.30, .985), (0, .97)], self.plastic, 288, flutes(12, .13, .1, .97, 2.0), 40)
            turn = [line(.30, .33, .99)]
        elif style == "skirt":
            spin("skirt", [(.62, .02), (.62, .12), (.60, .15), (.44, .30)], self.gun, angle=25)
            spin("knob", [(.42, .28), (.42, .90)] + fillet(.42, .90, .35, .98, 4) + [(0, .98)], self.black, 288, flutes(24, .05, .3, .9), 22)
            turn = [line(.22, .25, .985), line(.15, .53, .245, .05)]
            turn[1].rotation_euler = (math.radians(-43), 0, 0)
        elif style == "steel":
            spin("knob", [(.60, .03), (.62, .05), (.62, .9)] + fillet(.62, .9, .57, .97, 4), self.gun)
            spin("cap", [(.57, .97), (.55, .97), (.40, .90), (.38, .905), (.25, .88), (.23, .885), (0, .87)], self.spun, angle=60)
            turn = [lathe("pointer", at([(0, 0), (.062, 0), (.062, .05), (.04, .07), (0, .07)]), self.ptr, x, F - .90 * k, z + .44 * k, 32)]
        elif style == "bar":
            spin("knob", [(.62, .02), (.62, .32)] + fillet(.62, .32, .54, .42, 5) + [(0, .42)], self.black, 288, flutes(60, .025, .05, .32), 22)
            w, l = .135, .585
            pts = [(q * w * math.cos(t) if abs(math.cos(t)) > 1e-6 else 0, q * w * math.sin(t) + q * 0 + (l - w) * (1 if math.sin(t) >= 0 else -1)) for q in (1,) for t in np.linspace(0, 2 * pi, 33)[:-1]]
            turn = [prism("bar", [(a * k, b * k) for a, b in pts], self.plastic, x, F - .40 * k, F - .98 * k, z, .035 * k), line(.40, .33, .99, .055)]
        elif style == "collar":   # a thin ring of the pedal's colour round its foot
            spin("collar", [(.60, .02), (.60, .07), (.585, .085), (.545, .085)], self.collar)
            spin("knob", [(.545, .06), (.545, .9)] + fillet(.545, .9, .48, .98, 5) + [(0, .98)], self.soft)
            turn = [line(.28, .31, .985)]
        else:   # facet
            q = 2 * pi / 10
            spin("knob", [(.62, .03), (.62, .84), (.52, .97), (0, .97)], self.gun, 160, lambda a, h, i: math.cos(q / 2) / math.cos((2 * pi * i / 160 + q / 2) % q - q / 2), 12)
            turn = [line(.34, .29, .975)]
        self.pointers.append(turn)
        self.knobs.append((x, F - 1.02 * k, z))
        self.radii.append(R)
        dots = R * self.DOTS
        for i in range(11):   # unlit: the UI lights them up to the value (AmpSprites::dots)
            t = math.radians(225 - 27 * i)
            q = (.034 if i in (0, 5, 10) else .024) * k
            lathe("tick", [(0, 0), (q, 0), (q * .7, .012), (0, .012)], self.gray, x + dots * math.cos(t), F - .001, z + dots * math.sin(t), 20)

    # ---- LEDs

    def led(self, x, z, k=1.0):
        F, kind = self.face, self.spec["ledkind"]
        def spin(name, prof, m, n=96, ripple=None, angle=38): return lathe(name, [(r * k, h * k) for r, h in prof], m, x, F, z, n, ripple=ripple, angle=angle)
        def dome(r, h0, h1): return [(r, h0 - .03)] + [(r * math.cos(pi / 2 * i / 10), h0 + (h1 - h0) * math.sin(pi / 2 * i / 10)) for i in range(11)]
        self.led_r = .15 * k
        if kind == "bare":
            spin("ledhole", [(0, 0), (.17, 0), (.17, .006), (0, .006)], self.dark)
            spin("led", dome(.135, .06, .19), self.lens)
        elif kind == "jewel":
            spin("ledbezel", [(.36, 0), (.36, .07)] + fillet(.36, .07, .29, .14, 4) + [(.24, .14), (.23, .05)], self.steel)
            q = 2 * pi / 8
            spin("led", [(.23, .06), (.23, .12), (.12, .23), (0, .23)], self.lens, 96, lambda r, h, i: math.cos(q / 2) / math.cos((2 * pi * i / 96) % q - q / 2), 10)
            self.led_r = .21 * k
        elif kind == "bar":
            slab("ledbezel", x, z, .36 * k, .145 * k, F + .05, F - .05 * k, .03, .10 * k, self.black)
            slab("led", x, z, .28 * k, .075 * k, F, F - .075 * k, .02, .06 * k, self.lens)
            self.led_r = .17 * k
        elif kind == "sunk":
            spin("ledbezel", [(.34, 0), (.34, .03), (.31, .05), (.17, .015), (.16, .012)], self.black)
            spin("led", dome(.15, .02, .07), self.lens)
        elif kind == "square":
            slab("ledbezel", x, z, .235 * k, .235 * k, F + .05, F - .07 * k, .04, .05 * k, self.gun)
            slab("led", x, z, .15 * k, .15 * k, F, F - .10 * k, .03, .03 * k, self.lens)
        else:
            spin("ledbezel", [(.25, 0), (.25, .05)] + fillet(.25, .05, .20, .10, 4) + [(.165, .10), (.15, .03)], self.steel)
            spin("led", dome(.15, .05, .15), self.lens)
        self.led_at = (x, F, z)

    # ---- footswitches

    SWITCH_R = dict(dome=.93, mushroom=.86, dish=.90, topper=1.0, button=.80, collar=1.04, lobed=.98, pad=1.45)

    def footswitch(self, x, z, k=1.0):
        F, kind = self.face, self.spec["switch"]
        def spin(name, prof, m, n=128, ripple=None, angle=38): return lathe(name, [(r * k, h * k) for r, h in prof], m, x, F, z, n, ripple=ripple, angle=angle)
        def scallop(count, depth, lo=0, hi=9):
            return lambda r, h, i: 1 - depth * (.5 + .5 * math.cos(2 * pi * i * count / 288)) if lo * k < h < hi * k and r > .3 * k else 1
        if kind == "pad":   # a wide plate, ribbed
            hw = min(2.52, self.W / 2 - .95)
            slab("padgap", x, z, hw + .1, 1.50, F + .1, F - .03, .02, .42, self.dark)
            slab("pad", x, z, hw, 1.40, F, F - .55, .22, .40, self.black)
            for i in range(6): ra.box("rib", (2 * hw - 1.1, .07, .09), (x, F - .56, z - .90 + i * .36), .03, self.rubber, 2)
        elif kind == "mushroom":
            spin("washer", [(.86, 0), (.86, .05), (.82, .09), (.4, .09)], self.black)
            spin("neck", [(.40, .05), (.40, .55)], self.steel)
            spin("stomp", [(.58, .50), (.66, .54), (.68, .60)] + [(.68 * math.cos(t), .60 + .34 * math.sin(t)) for t in np.linspace(.12, pi / 2, 14)[:-1]] + [(0, .94)], self.satin)
        elif kind == "dish":
            spin("nut", [(.90, 0), (.90, .24), (.86, .29), (.5, .29)], self.gun, 288, scallop(36, .035, .02, .27), 22)
            spin("bush", thread(.29, .52, .52) + [(.52, .54), (.46, .56)], self.steel, 96, angle=15)
            spin("stomp", [(.46, .5), (.46, 1.0), (.44, 1.04), (.40, 1.04), (.36, 1.0), (.2, .965), (0, .955)], self.satin)
        elif kind == "topper":
            spin("skirt", [(.80, 0), (.80, .3)], self.dark)
            rings = [(r, .62 - (.03 if i % 2 else 0)) for i, r in enumerate(np.linspace(.86, .28, 13))]
            spin("stomp", [(.97, .30), (1.0, .34), (1.0, .54), (.93, .62)] + rings + [(.22, .62), (0, .62)], self.black, 160, angle=25)
        elif kind == "button":
            spin("ring", [(.80, 0), (.80, .10)] + fillet(.80, .10, .66, .20, 6) + [(.60, .20), (.57, .08)], self.steel)
            spin("stomp", [(.55, .05), (.55, .26)] + fillet(.55, .26, .44, .34, 5) + [(.2, .33), (0, .325)], self.soft)
        elif kind == "collar":
            spin("ring", [(1.04, 0), (1.04, .06), (.70, .34), (.62, .36), (.56, .30), (.54, .1)], self.gun, 160, angle=25)
            spin("stomp", [(.46, .1), (.46, .72)] + fillet(.46, .72, .38, .82, 6) + [(.2, .85), (0, .86)], self.steel)
        elif kind == "lobed":
            spin("skirt", [(.72, 0), (.72, .3)], self.dark)
            spin("stomp", [(.90, .22), (.98, .28), (.98, .62)] + fillet(.98, .62, .84, .74, 6) + [(.62, .72), (.60, .69), (0, .68)], self.spun, 288, scallop(8, .11), 40)
        else:
            spin("washer", [(.93, 0), (.93, .04), (.90, .07), (.5, .07)], self.spun)
            hexnut("nut", .80 * k, .30 * k, self.steel, x, F - .07 * k, z, rot=pi / 6)
            spin("bush", thread(.36, .62, .50) + [(.50, .63), (.47, .66), (.38, .66)], self.steel, 96, angle=15)
            spin("stomp", [(.385, .60), (.385, 1.12)] + fillet(.385, 1.12, .33, 1.18, 6) + [(.20, 1.195), (0, 1.20)], self.satin)
        self.switch = (x, F, z, self.SWITCH_R[kind] * k)

    def slider_cap(self, x, z, cw, ch, F):
        """An EQ slider's cap: the parts that move"""
        kind = self.spec["cap"]
        if kind == "fader":   # a ridged console fader's
            body = [slab("cap", x, z, cw / 2, ch / 2, F - .10, F - .52, .04, .04, self.gun)]
            body += [ra.box("ridge", (cw * .9, .10, ch * .12), (x, F - .55, z + s * ch * .36), .01, self.black, 2) for s in (-1, 1)]
            return body + [ra.box("capline", (cw * .84, .03, max(.05, ch * .16)), (x, F - .53, z), 0, self.ptr)]
        if kind == "round": body = slab("cap", x, z, cw / 2, ch / 2, F - .10, F - .60, .12, ch / 2 - .01, self.soft)
        else: body = slab("cap", x, z, cw / 2, ch / 2, F - .10, F - .66, .06, .08, self.black)
        return [body, ra.box("capline", (cw * (.62 if kind == "round" else .84), .03, max(.05, ch * .16)), (x, F - (.605 if kind == "round" else .665), z), 0, self.ptr)]
