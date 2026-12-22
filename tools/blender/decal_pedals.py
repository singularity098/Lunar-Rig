# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The pedals (owner, 2026-12-22): dark neutral enclosures, each with a decal of its own in bold lines, bone and one
colour (pedal_art.py), the colour, the knobs' pointers and the dots round them lit while the block is on. The shapes are
the alien pedals' before them: stompboxes of four kinds, square DI boxes, treadles, slider EQs and a rack unit.
Units: cm; x right, z up, the face toward -y.

    python3 tools/blender/decal_pedals.py render OUTDIR [--only ID ...] [--samples N] [--skip-done] [--shard K/N]
    python3 tools/blender/decal_pedals.py install OUTDIR [--only ID ...]     # into resources/ and PedalFaces.cpp
    python3 tools/blender/decal_pedals.py picture OUTDIR --only ID ... [--samples N]   # one lit still each

An image is the pedal unlit, with no knob pointers and no names (the plugin prints those). Beside it go "-pointer" (a knob's
pointer, or an EQ's slider cap), "-glow" (what the LED adds) and "-lights" (what everything else lit adds), the last two
divided by the LED's colour, which the plugin multiplies back; and a treadle's rocking frames. The colour in a treadle's
decal is always lit, since it moves with the board. Needs bpy, Pillow, NumPy, SciPy, Shapely and fontTools.
"""
import argparse
import json
import math
import os
import random
import shutil
import sys

import bpy
import bmesh  # noqa: E402  (after bpy, which brings it)
import numpy as np
from mathutils import Vector
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pedal_art  # noqa: E402
import render_amp as ra  # noqa: E402

pi = math.pi
ROOT = ra.ROOT

# ---- the pedals ------------------------------------------------------------------------------------------------------

# LED colours; the light a colour throws is worked out from it (light_of())
HUES = dict(blue="3aa8ff", lime="b4f03c", violet="a070ff", orange="ff8a2c", pink="ff4f9a", teal="2fe6c0", red="ff3b3b",
            gold="ffc23a", ice="9fe4ff", magenta="e65cff", green="4fe66a", cobalt="4f74ff")

# every block type's pedal, apedal-<n> by its place here (never reorder): shape, knobs, colour
TYPES = [r.split() for r in """
studiodi di 3 red|valvedi di 2 orange|optodi ditall 3 gold|hifipreamp diwide 7 violet|tubepreamp di 5 orange
britishpreamp diwide 7 magenta|driverdi diwide 6 red|dualdrive ditall 7 blue|moderndrive diwide 9 lime|crossoverdrive di 6 gold
boost compact 2 orange|overdrive compact 3 orange|distortion wedge 3 red|fuzz compact 2 magenta|gatedfuzz compact 3 green
envdrive barrow 3 red|bitcrusher compact 3 lime|jawari compact 3 gold|compressor compact 3 blue|diodebridge compact 3 ice
consolecomp wedge 3 red|optoleveler compact 3 violet|optostomp compact 2 gold|fetlimiter compact 3 red|squashcomp compact 2 orange
gate compact 3 cobalt|humeliminator compact 2 teal|volume volume 0 lime|swell compact 2 blue|killswitch compact 3 red
eq.graphic compact 3 gold|eq.parametric compact 3 teal|acoustic wedge 3 gold|chorus wedge 3 blue|flanger compact 3 violet
phaser compact 1 orange|barberpole compact 3 red|modsweeper compact 3 magenta|tremolo wedge 3 teal|rotary compact 3 gold
doubler wedge 3 pink|ringmod compact 3 orange|warble compact 3 gold|slicer compact 3 lime|swarm wedge 3 gold
chaosmod compact 3 magenta|reverb compact 3 violet|reverb.spring compact 3 lime|shimmer compact 3 ice|freeze compact 2 ice
bloomreverb compact 3 pink|gatedreverb compact 3 red|sympathetic compact 3 violet|delay compact 3 blue|doppelganger barrow 3 teal
tapeecho compact 3 blue|duckdelay compact 3 gold|reversedelay compact 3 orange|pitchdelay barrow 3 ice|beatrepeat compact 3 pink
graincloud compact 3 violet|tapestop compact 2 pink|bouncedelay compact 3 lime|patterndelay compact 3 teal|looper barrow 2 green
octave compact 2 violet|polyoctave compact 3 cobalt|pitch compact 3 red|whammy sidetreadle 2 orange|laserwhammy sidetreadle 3 lime
harmonizer compact 3 gold|strum compact 3 teal|hardtune compact 3 blue|detune compact 3 magenta|retune compact 2 cobalt
sustainer wedge 3 orange|arpeggiator compact 3 lime|organ compact 3 violet|synth compact 3 green|supersaw compact 3 red
fmsynth compact 3 teal|foldsynth compact 3 pink|acidsynth compact 3 lime|stringsynth compact 3 ice|chipsynth compact 2 red
theremin compact 2 violet|synclead compact 3 orange|pdsynth compact 3 magenta|wavetable compact 3 teal|subbass compact 3 gold
laser barrow 3 red|drone barrow 3 violet|harmonicpainter compact 3 pink|trumpet wedge 3 gold|violin compact 3 orange
piano barrow 3 blue|drumtrigger compact 3 red|fart wedge 3 lime|midiout compact 3 green|filter wedge 3 orange
robotfilter compact 3 red|wah treadle 0 cobalt|autowah sidetreadle 3 green|talkbox sidetreadle 3 pink|sampler compact 3 orange
eq.graphic10 eq10 3 green|eq.graphic15 rack 3 red|singlecoil compact 3 blue
""".strip().replace("\n", "|").split("|")]

# the spare ones, pedal-<n>, for NAM pedal captures
SPARE = [r.split() for r in """
compact 3 violet|screamer 3 orange|screamer 2 red|barrow 2 red|screamer 3 blue|compact 3 pink|compact 3 green|screamer 3 violet
compact 2 red|compact 3 gold|barrow 3 magenta|screamer 3 orange|compact 3 ice|barrow 3 orange|wedge 3 gold|compact 3 teal
wedge 3 red|screamer 3 gold|compact 3 red|compact 3 cobalt|compact 3 ice|compact 2 lime|screamer 3 gold|barrow 3 red
compact 3 violet|barrow 3 lime|wedge 2 teal|barrow 3 green|compact 3 blue|compact 3 gold|screamer 3 magenta|screamer 3 teal
barrow 3 green|compact 3 red|compact 3 orange|compact 3 violet|compact 3 orange|compact 3 teal|screamer 3 ice|barrow 3 lime
screamer 3 blue|compact 3 green|screamer 3 orange|compact 3 blue|compact 3 teal|compact 2 gold|compact 3 orange|compact 3 red
compact 2 violet
""".strip().replace("\n", "|").split("|")]

# paint: near-black to charcoal and gray, none lighter (owner, 2026-12-22: "a bit darker" than a sample's .023):
# colour, metallic, roughness, texture
BODIES = [
    ((.0022, .0022, .0024), .35, .34, "powder"),
    ((.0058, .0058, .0062), .35, .42, "powder"),
    ((.0105, .0106, .0112), .35, .42, "powder"),
    ((.0030, .0030, .0031), .15, .55, "powder"),
    ((.0130, .0131, .0138), .75, .40, "brushed"),
    ((.0070, .0070, .0076), .80, .36, "brushed"),
    ((.0120, .0118, .0118), .25, .50, "powder"),
    ((.0040, .0041, .0045), .60, .30, "satin"),
]
KNOBS = ["black", "silver", "black"]
TYPE_LOOKS = {  # the ones the owner has settled: the four samples, and the satin black Noise Gate and Single Coil
    "tapeecho": dict(body=((.0060, .0060, .0064), .35, .42, "powder"), knob="black"),
    "reverb.spring": dict(body=((.0022, .0022, .0024), .35, .34, "powder"), knob="silver"),
    "optoleveler": dict(body=((.0120, .0121, .0128), .35, .40, "powder"), knob="black"),
    "tubepreamp": dict(body=((.0026, .0025, .0026), .35, .36, "powder"), knob="silver", fs_side=-1),
    "gate": dict(body=((.0024, .0024, .0025), .1, .50, "satin"), knob="black"),
    "singlecoil": dict(body=((.0024, .0024, .0025), .1, .50, "satin"), knob="black"),
}
# decals kept as masks, from the samples the owner approved (180 px/cm): scale, centre x and z, and the LED's x and z
MASKS = {"tapeecho": (1, 0, 5.95, 0, 8.30), "reverb.spring": (.93, 0, 5.92, 0, 8.88), "optoleveler": (1, 0, 6.35, 0, 6.35),
         "tubepreamp": (1.13, 0, 5.86, 0, 8.50)}
SLIDERS = {"eq.graphic": 8, "eq.parametric": 8, "eq.graphic10": 11, "eq.graphic15": 16}  # instead of knobs

SHAPES = {  # width, length, depth, the front edge's radius, corner radius, pixels a cm
    "compact": (6.8, 12.2, 3.6, .40, .66, 100), "wedge": (6.8, 12.2, 3.6, .14, .30, 100),
    "barrow": (6.1, 11.2, 3.2, .55, .95, 104), "screamer": (7.4, 12.4, 4.4, .75, .95, 100),
    "di": (12.0, 12.0, 4.6, .40, .60, 90), "diwide": (13.4, 11.6, 4.6, .40, .60, 88), "ditall": (11.4, 12.8, 4.6, .40, .60, 88),
    "volume": (9.0, 25.0, 6.0, .7, .9, 54), "treadle": (10.4, 25.0, 6.0, .7, .9, 54),
    "sidetreadle": (15.4, 25.0, 6.0, .7, .9, 54), "eq10": (11.6, 12.2, 3.9, .40, .60, 90), "rack": (48.3, 8.9, .5, .06, .12, 50),
}
TREADLES = ("volume", "treadle", "sidetreadle")
SIDE_TREADLE_W = 10.4                       # the board's part of a sidetreadle (the UI's Hit::Treadle knows it)
ROCK_FRAMES, ROCK_HEEL, ROCK_TOE = 9, 12.0, -7.0   # kRockFrames in BlockImages.hpp; degrees, positive toe up
TILT = 20.0                                 # treadles are seen from this much lower, from the heel (owner, 2026-12-10)


def pedal_specs():
    out, last = {}, None
    rows = [(f"apedal-{i + 1}", *r) for i, r in enumerate(TYPES)] + [(f"pedal-{i + 1}", f"pedal-{i + 1}", *r) for i, r in enumerate(SPARE)]
    for mid, art, shape, n, hue in rows:
        rnd = random.Random(mid + "-decal")
        body = rnd.choice([b for b in BODIES if b is not last])
        last = body
        spec = dict(art=art, type=art if mid[0] == "a" else None, shape=shape, n=int(n), led=HUES[hue], body=body,
                    knob=rnd.choice(KNOBS), fs_side=rnd.choice([1, -1]), toggles=rnd.choice([1, 2, 2, 3]),
                    sliders=SLIDERS.get(art, 0))
        spec.update(TYPE_LOOKS.get(art, {}))
        out[mid] = spec
    return out


def light_of(led):
    """The light of an LED colour: its linear colour, purer"""
    c = [(v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4) for v in (int(led[i:i + 2], 16) / 255 for i in (0, 2, 4))]
    m = min(c) * .72
    top = max(c) - m
    return tuple((v - m) / top for v in c)


# ---- building one ----------------------------------------------------------------------------------------------------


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
    """Rounded rectangles (half width, half height, corner radius, y) joined back to front"""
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


def hexnut(name, R, h, m, x, y, z, axis="y", rot=0.0):
    def rip(r, hh, k):
        a = 2 * pi * k / 120 + rot
        return min(1.0, math.cos(pi / 6) / math.cos((a % (pi / 3)) - pi / 6) * R / r)
    return lathe(name, [(0, 0), (R, 0), (R, h * .90), (R * .955, h), (0, h)], m, x, y, z, 120, axis, rip, 25)


def thread(z0, z1, r, p=.055):
    out, h = [], z0
    while h < z1:
        out += [(r, h), (r - .02, h + p / 2)]
        h += p
    return out


class Pedal:
    """One pedal's scene, and what the passes need: its pointers, its lit materials, where everything is"""

    def __init__(self, mid, spec):
        self.mid, self.spec = mid, spec
        self.W, self.L, self.T, self.edge, self.corner, self.px = SHAPES[spec["shape"]]
        self.face = -self.T / 2
        self.light = light_of(spec["led"])
        self.glows, self.pointers, self.knobs, self.sliders = [], [], [], []
        self.led_at = self.switch = self.name_box = self.pivot = None
        self.kr = .62
        bpy.ops.wm.read_factory_settings(use_empty=True)
        self.scene = bpy.context.scene
        self.materials()
        shape = spec["shape"]
        if shape == "rack": self.rack()
        elif shape in TREADLES: self.treadle()
        elif spec["sliders"]: self.eq()
        elif shape.startswith("di"): self.di()
        else: self.stompbox()

    # ---- materials

    def mat(self, name, col, metal=0.0, rough=.5, coat=0.0, aniso=0.0, bump=None, spec=.5):
        m = ra.principled(name, col, metal, rough, coat)
        b, nt = ra.bsdf(m), m.node_tree
        b.inputs["Specular IOR Level"].default_value = spec
        if aniso:
            b.inputs["Anisotropic"].default_value = aniso
            t = nt.nodes.new("ShaderNodeTangent")
            t.direction_type, t.axis = "RADIAL", "Y"
            nt.links.new(t.outputs[0], b.inputs["Tangent"])
        if bump:
            scale, strength, dist, stretch = bump
            c, mp, n = (nt.nodes.new("ShaderNode" + k) for k in ("TexCoord", "Mapping", "TexNoise"))
            mp.inputs["Scale"].default_value = stretch
            n.inputs["Scale"].default_value, n.inputs["Detail"].default_value = scale, 4
            nt.links.new(c.outputs["Object"], mp.inputs[0])
            nt.links.new(mp.outputs[0], n.inputs["Vector"])
            ra.bump_from(m, n.outputs[0], strength, dist)
        return m

    def glow(self, name, strength, always=False):
        m = ra.principled(name, tuple(.02 + .10 * v for v in self.light), roughness=.4)
        b = ra.bsdf(m)
        b.inputs["Emission Color"].default_value = (*self.light, 1)
        b.inputs["Emission Strength"].default_value = strength
        if not always: self.glows.append(b)
        return m

    def materials(self):
        col, metal, rough, tex = self.spec["body"]
        bump = {"powder": (34, .20, .010, (1, 1, 1)), "brushed": (14, .16, .006, (22, 1, .35)), "satin": None}[tex]
        m = self.mat
        self.body = m("body", col, metal, rough, bump=bump)
        self.steel = m("steel", (.62, .64, .68), 1, .20)
        self.satin = m("satin", (.50, .52, .56), 1, .33, aniso=.75)
        self.black = m("blackmetal", (.030, .032, .038), 1, .30)
        self.spun = m("spun", (.050, .055, .070), 1, .30, aniso=.85)
        self.gray = m("tick", (.30, .31, .33), 1, .3)
        self.dark = m("dark", (.004, .005, .008), 0, .55)
        self.rubber = m("rubber", (.0065, .0065, .0070), 0, .62)
        self.ptr = self.glow("ptr", 1.7)
        self.lens = self.glow("led", 1.9)
        ra.bsdf(self.lens).inputs["Coat Weight"].default_value = 1

    # ---- parts

    def case(self):
        r, e, hw, hh, F = [], self.edge, self.W / 2, self.L / 2, self.face
        r = [(hw - .12, hh - .12, self.corner - .1, self.T / 2), (hw, hh, self.corner, self.T / 2 - .12)]
        for a in np.linspace(0, pi / 2, 14):
            d = e * (1 - math.cos(a))
            r.append((hw - d, hh - d, self.corner - d * .6, F + e * (1 - math.sin(a))))
        loft("body", r, self.body, 0, hh)

    def jacks(self):
        for s, ax in ((-1, "x-"), (1, "x+")):
            x, z, y = s * self.W / 2, self.L - 4.05, 0
            lathe("jwasher", [(0, 0), (.62, 0), (.62, .05), (.58, .07), (0, .07)], self.satin, x, y, z, 96, ax)
            hexnut("jnut", .56, .20, self.steel, x + s * .07, y, z, ax)
            lathe("jbush", [(0, .2)] + thread(.2, .46, .42) + [(.40, .48), (.25, .48), (.25, .2)], self.steel, x, y, z, 96, ax, angle=15)
        lathe("dc", [(0, 0), (.62, 0), (.62, .06), (.52, .10), (.52, .34)] + fillet(.52, .34, .46, .40, 3) + [(.33, .40), (.33, 0)],
              self.rubber, 0, 0, self.L, 96, "z")

    def knob(self, x, z, face=None):
        F, R = self.face if face is None else face, self.kr
        k = R / .62
        style = self.spec["knob"]
        side, cap = self.satin if style == "silver" else self.black, self.spun
        def at(pr): return [(r * k, h * k) for r, h in pr]
        lathe("shadow", at([(0, 0), (.67, 0), (.67, .015), (0, .015)]), self.dark, x, F, z)
        def knurl(r, h, i): return 1 - (.035 * (.5 + .5 * math.cos(2 * pi * i / 6)) if .10 * k < h < .93 * k and r > .5 * k else 0)
        lathe("knob", at([(.60, .03), (.62, .05), (.62, .085), (.62, .11), (.62, .92), (.62, .94)]), side, x, F, z, 288, ripple=knurl, angle=22)
        lathe("chamfer", at([(.62, .94), (.62, .955), (.555, 1.02)]), self.steel, x, F, z, 160, angle=20)
        lathe("cap", at([(.555, 1.02), (.53, 1.02), (.515, 1.005), (0, .985)]), cap, x, F, z, 160)
        self.pointers.append([ra.box("pointer", (.062 * k, .03, .36 * k), (x, F - 1.0 * k, z + .345 * R), .012, self.ptr, 2)])
        self.knobs.append((x, F - 1.02 * k, z))
        for i in range(11):   # unlit: the UI lights them up to the value (AmpSprites::dots)
            t = math.radians(225 - 27 * i)
            q = (.034 if i in (0, 5, 10) else .024) * k
            lathe("tick", [(0, 0), (q, 0), (q * .7, .012), (0, .012)], self.gray, x + self.dots * math.cos(t), F - .001, z + self.dots * math.sin(t), 20)

    @property
    def dots(self): return self.kr * 1.266

    def led(self, x, z, face=None, k=1.0):
        F = self.face if face is None else face
        def at(pr): return [(r * k, h * k) for r, h in pr]
        lathe("ledbezel", at([(.25, 0), (.25, .05)] + fillet(.25, .05, .20, .10, 4) + [(.165, .10), (.15, .03)]), self.steel, x, F, z)
        lathe("led", at([(.15, .02)] + [(.15 * math.cos(pi / 2 * i / 10), .05 + .10 * math.sin(pi / 2 * i / 10)) for i in range(11)]), self.lens, x, F, z, 64)
        self.led_at, self.led_r = (x, F, z), .15 * k

    def footswitch(self, x, z, k=1.0):
        F = self.face
        def at(pr): return [(r * k, h * k) for r, h in pr]
        lathe("washer", at([(.93, 0), (.93, .04), (.90, .07), (.5, .07)]), self.spun, x, F, z)
        hexnut("nut", .80 * k, .30 * k, self.steel, x, F - .07 * k, z, rot=pi / 6)
        lathe("bush", at(thread(.36, .62, .50) + [(.50, .63), (.47, .66), (.38, .66)]), self.steel, x, F, z, 96, angle=15)
        lathe("stomp", at([(.385, .60), (.385, 1.12)] + fillet(.385, 1.12, .33, 1.18, 6) + [(.20, 1.195), (0, 1.20)]), self.satin, x, F, z)
        self.switch = (x, F, z, .93 * k)

    def decal(self, box, y=None, always=False, scale=.33):
        """The decal, as big as `box` (x0, z0, x1, z1) lets it; returns where its LED goes, if it has a place for one"""
        name, y = self.spec["art"], self.face if y is None else y
        if name in MASKS:
            s, cx, cz, lx, lz = MASKS[name]
            masks = [Image.open(os.path.join(HERE, "decals", f"{name}-{k}.png")).convert("L") for k in ("ink", "col")]
            w, h = masks[0].width * s / 180, masks[0].height * s / 180
            led = (lx, lz)
        else:
            a = pedal_art.draw(name)
            x0, y0, x1, y1 = a.bounds()
            k = min(scale, (box[2] - box[0]) / (x1 - x0), (box[3] - box[1]) / (y1 - y0))
            w, h = (x1 - x0) * k, (y1 - y0) * k
            cx, cz = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
            masks = pedal_art.raster(a, 2.4 * self.px * k, (x0, y0, x1, y1), 3)
            led = a.led and (cx + (a.led[0] - (x0 + x1) / 2) * k, cz + (a.led[1] - (y0 + y1) / 2) * k)
        bpy.ops.mesh.primitive_plane_add(size=1, location=(cx, y - .004, cz), rotation=(pi / 2, 0, 0))
        ob = bpy.context.object
        ob.name, ob.scale = "decal", (w, h, 1)
        m = bpy.data.materials.new("decal")
        m.use_nodes = True
        nt = m.node_tree
        nt.nodes.clear()
        N = lambda k: nt.nodes.new("ShaderNode" + k)
        o, clear, ink, col, m1, m2 = N("OutputMaterial"), N("BsdfTransparent"), N("BsdfPrincipled"), N("BsdfPrincipled"), N("MixShader"), N("MixShader")
        tex = []
        for i, im in enumerate(masks):
            path = os.path.join(CACHE, f"{self.mid}-{i}.png")
            im.save(path)
            t = N("TexImage")
            t.image = bpy.data.images.load(path)
            t.image.colorspace_settings.name = "Non-Color"
            t.interpolation = "Cubic"
            t.extension = "CLIP"
            tex.append(t)
        def paint(b, base, metal, rough, light, strength):
            for k, v in (("Base Color", (*base, 1)), ("Metallic", metal), ("Roughness", rough), ("Emission Color", (*light, 1)), ("Emission Strength", strength)):
                b.inputs[k].default_value = v
        paint(ink, (.60, .59, .56), .25, .38, (1, .98, .93), .085)
        paint(col, [.02 + .35 * v for v in self.light], 0, .4, self.light, 1.0)
        if not always: self.glows.append(col)
        for a, b in ((tex[0].outputs[0], m1.inputs[0]), (clear.outputs[0], m1.inputs[1]), (ink.outputs[0], m1.inputs[2]), (tex[1].outputs[0], m2.inputs[0]),
                     (m1.outputs[0], m2.inputs[1]), (col.outputs[0], m2.inputs[2]), (m2.outputs[0], o.inputs[0])): nt.links.new(a, b)
        ob.data.materials.append(m)
        self.decal_ob = ob
        return led

    def name(self, x, z, w, h=.58): self.name_box = (x - w / 2, z - h / 2, x + w / 2, z + h / 2)

    # ---- the shapes

    def row(self, n, z, pitch, x=0):
        for i in range(n): self.knob(x + (i - (n - 1) / 2) * pitch, z)

    def stompbox(self):
        shape, n, W, L = self.spec["shape"], self.spec["n"], self.W, self.L
        self.case()
        self.jacks()
        self.kr = {1: .80, 2: .68, 3: .62}[n] * (.93 if shape == "barrow" else 1)
        kz = L - 1.68 + (.08 if shape == "barrow" else 0)
        top = kz - self.kr * 1.625 - .36
        if shape == "screamer":   # a square pad for a switch
            slab("padgap", 0, 2.72, 2.62, 1.50, self.face + .1, self.face - .03, .02, .42, self.dark)
            slab("pad", 0, 2.72, 2.52, 1.40, self.face, self.face - .55, .22, .40, self.black)
            for k in range(6): ra.box("rib", (3.9, .07, .09), (0, self.face - .56, 1.82 + k * .36), .03, self.rubber, 2)
            self.switch = (0, self.face, 2.72, 1.45)
            box = (-3.25, 4.55, 3.25, top)
            self.name(0, .74, 5.6)
        else:
            z = 2.42 if shape != "barrow" else 2.36
            self.footswitch(0, z)
            half = W / 2 - .38
            box = (-half, z + 1.22, half, top)
            self.name(0, .80, W - 1.4)
        led = self.decal(box, scale=.31)
        self.led(*led)
        self.row(n, kz, {1: 0, 2: 2.6, 3: 1.87 if shape != "barrow" else 1.72}[n])

    def di(self):
        n, W, L, sd = self.spec["n"], self.W, self.L, self.spec["fs_side"]
        self.case()
        self.jacks()
        rows = [n] if n <= 6 else [(n + 1) // 2, n // 2]
        self.kr = {1: .76, 2: .60}[len(rows)] if n < 6 or len(rows) == 2 else .68
        pitch = min((W - 1.5) / max(rows), 2.6)
        z = L - 1.25 - self.kr * .55
        for q in rows:
            self.row(q, z, pitch)
            z -= self.kr * 3.35
        top = z + self.kr * (3.35 - 1.625) - .42
        self.footswitch(sd * (W / 2 - 1.8), 2.05)
        if self.spec["art"] in MASKS:   # the picture across the middle, the name beside the switch
            self.name(-sd * .75, 2.05, 6.4, .8)
            led = self.decal(None)
        else:   # the picture beside the switch, the toggles over it, the name under it
            x0, x1 = -W / 2 + .7, W / 2 - 3.45
            box = (x0, 1.85, x1, top) if sd > 0 else (-x1, 1.85, -x0, top)
            led = self.decal(box, scale=.36)
            self.name((box[0] + box[2]) / 2, 1.02, x1 - x0 - .2, .72)
            tz0, tz1 = 3.95, top - .3
            for k in range(min(self.spec["toggles"], int((tz1 - tz0) / 1.25) + 1)): self.toggle(sd * (W / 2 - 1.8), tz1 - k * 1.3, k % 2 == 0)
        self.led(*led)

    def toggle(self, x, z, up):
        F, s = self.face, 1 if up else -1
        hexnut("tognut", .40, .20, self.steel, x, F, z)
        lathe("togbush", [(0, .2)] + thread(.2, .42, .26) + [(.24, .44), (0, .44)], self.steel, x, F, z, 64, angle=15)
        ob = lathe("bat", [(.075, 0), (.10, .75)] + fillet(.10, .75, 0, .88, 6), self.satin, x, F - .40, z, 48)
        ob.rotation_euler = (s * math.radians(-26), 0, 0)

    def slider_bank(self, at, top, bottom, cap, plate, dividers=()):
        F, pitch = self.face, at[1] - at[0]
        cw, ch = cap
        t0, t1 = top - ch / 2 - .05, bottom + ch / 2 + .05
        for i, x in enumerate(at):
            slab("track", x, (top + bottom) / 2, plate / 2, (top - bottom) / 2 + .15, F + .05, F - .05, .02, plate * .35, self.dark)
            ra.box("slot", (plate * .30, .05, top - bottom), (x, F - .045, (top + bottom) / 2), .02, self.mat("slot", (.0005, .0005, .0005), 0, .9), 2)
            z = (top + bottom) / 2
            body = slab("cap", x, z, cw / 2, ch / 2, F - .10, F - .66, .06, .08, self.black)
            line = ra.box("capline", (cw * .84, .03, max(.05, ch * .16)), (x, F - .665, z), 0, self.ptr)
            self.pointers.append([body, line])
            self.knobs.append((x, F - .66, z))
            self.sliders.append((x, t0, t1))
        ticks = []
        for a, b in zip([at[0] - pitch] + at, at + [at[-1] + pitch]):
            x = (a + b) / 2
            if any(abs(x - d) < .3 for d in dividers): continue
            for k in range(5):
                z, h = t0 + (t1 - t0) * k / 4, min(.11, pitch * .15) * (1 if k == 2 else .55)
                ticks.append([(x - h, z - .018), (x + h, z - .018), (x + h, z + .018), (x - h, z + .018)])
        for d in dividers: ticks.append([(d - .02, bottom - .2), (d + .02, bottom - .2), (d + .02, top + .2), (d - .02, top + .2)])
        ra.poly_curve("ticks", ticks, F - .003, self.mat("scale", (.42, .42, .41), .1, .45), fill=True, extrude=.002)
        self.kr = cw * .62   # the pointer pass cuts 2.05 times this round a cap's centre

    def eq(self):
        n, W, L = self.spec["sliders"], self.W, self.L
        self.case()
        self.jacks()
        self.footswitch(0, 2.42)
        self.name(0, .80, 5.4)
        self.led(0, L - .75)
        pitch = (W - 1.0) / n
        at = [(k - (n - 1) / 2) * pitch for k in range(n)]
        self.slider_bank(at, L - 1.4, L - 4.7, (min(.5, pitch - .2), .3), .34)
        self.decal((-W / 2 + .45, 3.75, W / 2 - .45, L - 5.65), scale=.30)

    def rack(self):
        W, L, F, ear = self.W, self.L, self.face, 1.9
        self.case()
        ra.box("chassis", (W - 2 * ear - .4, 6, L - .4), (0, self.T / 2 + 3, L / 2), .1, self.dark, 2)
        for s in (-1, 1):
            ra.box("seam", (.05, .04, L - .3), (s * (W / 2 - ear), F - .005, L / 2), 0, self.dark)
            for z in (1.27, L - 1.27):
                x = s * (W / 2 - ear / 2)
                slab("slot", x, z, .48, .31, F + .1, F - .02, .01, .30, self.dark)
                lathe("screw", [(.42, 0), (.42, .16)] + fillet(.42, .16, .30, .26, 5) + [(0, .26)], self.steel, x + s * .1, F, z)
                hexnut("socket", .20, .004, self.dark, x + s * .1, F - .258, z)
        x0 = -W / 2 + ear + .6
        x1, bx = x0 + 7.0, x0 + 8.2
        self.name((x0 + x1) / 2, 1.35, 6.6, .85)
        self.decal((x0, 2.2, x1, L - .6), scale=.37)
        self.led(bx, 6.6, k=1.3)
        self.footswitch(bx, 3.0, .9)
        n = self.spec["sliders"]
        s0, s1 = bx + 2.4, W / 2 - ear - .9
        pitch = (s1 - s0) / (n - .4)
        at = [s0 + pitch * k for k in range(n - 1)] + [s1]
        ra.box("seam", (.04, .03, L - 1.6), (bx + 1.35, F - .003, L / 2), 0, self.gray)
        self.slider_bank(at, L - .9, 1.75, (.9, .5), .5, ((at[-2] + at[-1]) / 2,))

    def treadle(self):
        """A board end to end on its axle, a rubber pad with the decal on it; one with knobs has them in a column on the right,
        over a big footswitch"""
        shape, W, L, F = self.spec["shape"], self.W, self.L, self.face
        self.case()
        side = shape == "sidetreadle"
        w = SIDE_TREADLE_W if side else W
        x, lift = -W / 2 + w / 2 if side else 0, 1.9
        hw, hl, z = (w - .9) / 2, (L - .6) / 2, L / 2
        f = F - .05 - lift
        parts = [slab("board", x, z, hw, hl, f, f - 1.0, .32, .8, self.body)]
        rw, rl = hw - (.75 if shape != "volume" else .6), hl - 1.0
        parts.append(slab("rubberpad", x, z, rw, rl, f - .9, f - 1.22, .12, .5, self.rubber))
        top = f - 1.22
        art = 2 * rw - .5
        for s in (-1, 1):   # ribs at both ends, the picture between them
            for k in range(9): parts.append(ra.box("rib", (2 * rw - .7, .16, .20), (x, top - .03, z + s * (rl - .55 - k * .46)), .06, self.rubber, 3))
        always = True
        self.decal((x - art / 2, z - 5.9, x + art / 2, z + 5.9), y=top, always=always, scale=.42)
        parts.append(self.decal_ob)
        for s in (-1, 1): ra.box("rail", (.35, .5 + lift, L - 1.6), (x + s * (hw + .05), F - .3 - lift / 2, z), .15, self.black, 3)
        axle = (x, f, .3 + (L - .6) * .36)
        ra.box("axle", (w + .3, .9, .9), (x, F - .2 - lift, axle[2]), .4, self.satin, 4)
        if side:
            cx = (-W / 2 + w + W / 2) / 2
            self.kr = 1.2
            z0 = L - 4.2
            for k in range(self.spec["n"]): self.knob(cx, z0 - k * 4.3)
            self.name(cx, z0 - (self.spec["n"] - 1) * 4.3 - 3.4, 4.0, .72)
            self.led(cx, 6.1, k=1.6)
            self.footswitch(cx, 3.5, 1.4)
        else: self.switch = (0, F, L - 5.5, 3.2)
        self.pivot = bpy.data.objects.new("pivot", None)
        bpy.context.collection.objects.link(self.pivot)
        self.pivot.location = axle
        bpy.context.view_layer.update()
        for ob in parts:
            mw = ob.matrix_world.copy()
            ob.parent = self.pivot
            ob.matrix_world = mw
        self.rock(ROCK_HEEL)   # its own image: the toe at its highest, so its crop holds every frame

    def rock(self, degrees):
        self.pivot.rotation_euler = (math.radians(degrees), 0, 0)
        bpy.context.view_layer.update()

    # ---- light and camera

    def studio(self):
        """Softboxes with falloff, seen only in reflections, as big as the pedal asks; an orthographic camera straight on (a
        treadle from TILT degrees lower)"""
        k, C = max(self.W, self.L) / 12.2, Vector((0, 0, self.L / 2))
        def softbox(loc, w, h, strength, col=(1, 1, 1)):
            m = bpy.data.materials.new("soft")
            m.use_nodes = True
            nt = m.node_tree
            nt.nodes.clear()
            o, e, uv, g, mp, mr = (nt.nodes.new("ShaderNode" + q) for q in ("OutputMaterial", "Emission", "TexCoord", "TexGradient", "Mapping", "MapRange"))
            g.gradient_type = "SPHERICAL"
            mp.inputs["Location"].default_value, mp.inputs["Scale"].default_value = (-1, -1, 0), (2, 2, 0)
            mr.inputs["To Min"].default_value, mr.inputs["To Max"].default_value, mr.inputs["From Max"].default_value = strength * .12, strength, .8
            e.inputs[0].default_value = (*col, 1)
            for a, b in ((uv.outputs["UV"], mp.inputs[0]), (mp.outputs[0], g.inputs[0]), (g.outputs[1], mr.inputs[0]), (mr.outputs[0], e.inputs[1]),
                         (e.outputs[0], o.inputs[0])): nt.links.new(a, b)
            at = C + (Vector(loc) - Vector((0, 0, 6.1))) * k
            bpy.ops.mesh.primitive_plane_add(size=1, location=at)
            ob = ra.named("softbox", m)
            ob.scale = (w * k, h * k, 1)
            ob.rotation_euler = (C - at).to_track_quat("Z", "Y").to_euler()
            ob.visible_camera = False
        softbox((-30, -44, 44), 40, 30, 48, (1, .96, .91))          # key, high left
        softbox((36, -20, 14), 12, 44, 30, (.74, .86, 1))           # cool strip, right
        softbox((-34, -10, 4), 9, 46, 30, (.82, .9, 1))             # strip, left
        softbox((0, 4, 48), 44, 14, 55)                             # the top edge
        softbox((-14, -140, 34), 90, 60, 4.0, (.92, .95, 1))        # behind the camera: what flat metal mirrors
        softbox((6, -60, -30), 60, 20, 6, (.8, .88, 1))             # a low fill
        s = self.scene
        s.world = bpy.data.worlds.new("w")
        s.world.use_nodes = True
        s.world.node_tree.nodes["Background"].inputs[0].default_value = (.012, .014, .02, 1)
        tilt = math.radians(TILT if self.pivot else 0)
        up, look = Vector((0, -math.sin(tilt), math.cos(tilt))), Vector((0, math.cos(tilt), math.sin(tilt)))
        us, xs = [], []
        bpy.context.view_layer.update()
        for ob in s.objects:
            if ob.type in ("MESH", "CURVE") and not ob.name.startswith("softbox"):
                for c in ob.bound_box:
                    p = ob.matrix_world @ Vector(c)
                    us.append(up.dot(p))
                    xs.append(p.x)
        w, h = max(xs) - min(xs) + .5, max(us) - min(us) + .5
        cam = bpy.data.cameras.new("cam")
        cam.type, cam.sensor_fit, cam.ortho_scale = "ORTHO", "HORIZONTAL", w
        co = bpy.data.objects.new("cam", cam)
        bpy.context.collection.objects.link(co)
        co.location = Vector(((max(xs) + min(xs)) / 2, 0, 0)) + up * (max(us) + min(us)) / 2 - look * 400
        co.rotation_euler = (pi / 2 + tilt, 0, 0)
        s.camera = self.cam = co
        r, c = s.render, s.cycles
        r.film_transparent = True
        r.resolution_x, r.resolution_y = round(w * self.px * SS), round(h * self.px * SS)
        r.engine = "CYCLES"
        c.samples, c.use_denoising, c.sample_clamp_indirect, c.max_bounces = SAMPLES, True, 6, 6
        c.use_adaptive_sampling, c.adaptive_threshold = True, .015
        r.threads_mode, r.threads = "FIXED", THREADS
        s.view_settings.view_transform, s.view_settings.look = "AgX", "AgX - Punchy"
        r.image_settings.file_format, r.image_settings.color_mode, r.image_settings.color_depth = "PNG", "RGBA", "16"
        bpy.context.view_layer.update()

    def at(self, x, y, z):
        """A point's pixel in the finished size"""
        px, py = ra.to_px(self.scene, self.cam, (x, y, z))
        return px / SS, py / SS


# ---- passes and pictures ---------------------------------------------------------------------------------------------


def load(path, size=None):
    """A 16-bit RGBA PNG, 0..1; scaled down with its colour premultiplied, so its edges stay clean"""
    img = bpy.data.images.load(path, check_existing=False)
    img.colorspace_settings.name = "Non-Color"
    w, h = img.size
    a = np.empty(w * h * 4, np.float32)
    img.pixels.foreach_get(a)
    a = a.reshape(h, w, 4)[::-1].copy()
    bpy.data.images.remove(img)
    if size and size != (w, h):
        a[..., :3] *= a[..., 3:]
        a = np.clip(np.dstack([np.asarray(Image.fromarray(a[..., c]).resize(size, Image.LANCZOS)) for c in range(4)]), 0, 1)
        a[..., :3] = np.where(a[..., 3:] > 1e-4, a[..., :3] / np.maximum(a[..., 3:], 1e-4), 0)
    return np.clip(a, 0, 1)


def eight(a, mode="RGB"): return Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8), mode)


def bloom(size, light, px):
    """The light a lit part throws in the lens: the lights alone, blurred at three sizes (`px`: pixels a cm)"""
    im = eight(light).resize(size, Image.LANCZOS)
    return sum(f * np.asarray(im.filter(ImageFilter.GaussianBlur(px * s))).astype(np.float32) / 255
               for s, f in ((.043, .30), (.138, .28), (.387, .30)))


def shoot(p, path): ra.render(p.scene, path)


def lit_and_lights(p, on, light):
    shoot(p, on)
    s = p.scene
    boxes = [o for o in s.objects if o.name.startswith("softbox")]
    for o in boxes: o.hide_render = True
    bg = s.world.node_tree.nodes["Background"].inputs[1]
    bg.default_value = 0
    s.render.resolution_percentage, s.cycles.samples = 50, 8
    shoot(p, light)
    s.render.resolution_percentage, s.cycles.samples = 100, SAMPLES
    bg.default_value = 1
    for o in boxes: o.hide_render = False


def lit(p, off, on, light):
    size = (off.shape[1], off.shape[0])
    g = load(light)
    return 1 - (1 - on[..., :3]) * (1 - np.clip(bloom(size, g[..., :3] * g[..., 3:], p.px), 0, 1))


def render(mid, spec, out):
    raw = os.path.join(out, "raw")
    os.makedirs(raw, exist_ok=True)
    p = Pedal(mid, spec)
    p.studio()
    path = {k: os.path.join(raw, f"{mid}-{k}.png") for k in ("off", "on", "light", "pointer")}
    size = tuple(round(v / SS) for v in (p.scene.render.resolution_x, p.scene.render.resolution_y))
    for q in p.pointers:
        for o in q: o.hide_render = True
    has_led = p.led_at is not None
    if has_led: lit_and_lights(p, path["on"], path["light"])
    was = [b.inputs["Emission Strength"].default_value for b in p.glows]
    for b in p.glows: b.inputs["Emission Strength"].default_value = 0
    shoot(p, path["off"])
    off = load(path["off"], size)
    ys, xs = np.nonzero(off[..., 3] > .002)
    x0, y0, x1, y1 = max(0, xs.min() - 4), max(0, ys.min() - 4), min(size[0], xs.max() + 5), min(size[1], ys.max() + 5)
    w, h = int(x1 - x0), int(y1 - y0)
    fx, fy = (lambda x: (x - x0) / w), (lambda y: (y - y0) / h)
    if p.pivot:   # the rocking frames, in the same crop
        for k in range(ROCK_FRAMES):
            p.rock(ROCK_HEEL + (ROCK_TOE - ROCK_HEEL) * k / (ROCK_FRAMES - 1))
            f = os.path.join(raw, f"{mid}-rock{k}.png")
            shoot(p, f)
            eight(load(f, size)[y0:y1, x0:x1], "RGBA").save(os.path.join(out, f"{mid}-rock{k}.webp"), "WEBP", quality=94, method=6, exact=True)
        p.rock(ROCK_HEEL)
    for b, v in zip(p.glows, was): b.inputs["Emission Strength"].default_value = v
    eight(off[y0:y1, x0:x1], "RGBA").save(os.path.join(out, f"{mid}.webp"), "WEBP", quality=96, method=6, exact=True)
    f = lambda *v: ", ".join(f"{q:.4f}f" for q in v)
    # the pointer: a square round the first knob's centre, an odd number of pixels
    half, knobs, sliders = 0.0, [], []
    if p.pointers:
        for o in p.scene.objects:
            if o.type in ("MESH", "CURVE"): o.is_holdout = o not in p.pointers[0]
        for o in p.pointers[0]: o.hide_render = False
        kx, ky, kz = p.knobs[0]
        reach = p.kr * 2.3
        ra.set_border(p.scene, p.cam, kx - reach, kz - reach, kx + reach, kz + reach, ky)
        shoot(p, path["pointer"])
        p.scene.render.use_border = False
        ptr = load(path["pointer"], size)
        cx, cy = (int(round(v)) for v in p.at(kx, ky, kz))
        q = int(math.ceil(p.kr * p.px * 2.05))
        eight(ptr[cy - q:cy + q + 1, cx - q:cx + q + 1], "RGBA").save(os.path.join(out, f"{mid}-pointer.webp"), "WEBP", lossless=True, method=6, exact=True)
        half = (q + .5) / w
        for k in p.knobs if not p.sliders else ():
            x, y = (round(v) for v in p.at(*k))
            knobs.append(f'{{ "", {f(fx(x), fy(y), p.kr * p.px / w)} }}')
        for (x, t, b), (_, y, _) in zip(p.sliders, p.knobs):
            (X, T), (_, B) = p.at(x, y, t), p.at(x, y, b)
            sliders.append(f'{{ "", {f(fx(round(X)), fy(T), fy(B), p.kr / .62 * p.px / w)} }}')
    sx, sy = p.at(*p.switch[:3])
    face = f'{{ "{mid}",\n  {{ {", ".join(knobs)} }},\n  {{}}, {{ {f(fx(sx), fy(sy), p.switch[3] * p.px / w)} }}, {{}}'
    face += f',\n  {{ {", ".join(sliders)} }} }},' if sliders else " },"
    glow, name, ink = (0, 0, 0, 0), (0, 0, 0, 0), "0x000000u"
    if has_led:
        on = load(path["on"], size)
        add = np.clip(lit(p, off, on, path["light"]) - off[..., :3], 0, 1) * off[..., 3:]
        add = np.clip(add / np.array([max(.12, int(spec["led"][i:i + 2], 16) / 255) for i in (0, 2, 4)], np.float32), 0, 1)
        lx, ly = p.at(*p.led_at)
        k, box = p.led_r / .15, .75 * p.px * p.led_r / .15
        yy, xx = np.mgrid[0:size[1], 0:size[0]]   # the LED's share, faded into the rest's
        share = np.clip((.52 * k * p.px - np.hypot(xx + .5 - lx, yy + .5 - ly)) / (.2 * k * p.px), 0, 1)[..., None]
        gx0, gy0, gx1, gy1 = max(x0, int(round(lx - box))), max(y0, int(round(ly - box))), min(x1, int(round(lx + box))), min(y1, int(round(ly + box)))
        eight((add * share)[gy0:gy1, gx0:gx1]).save(os.path.join(out, f"{mid}-glow.webp"), "WEBP", lossless=True, method=6)
        if not p.pivot: eight((add * (1 - share))[y0:y1, x0:x1]).save(os.path.join(out, f"{mid}-lights.webp"), "WEBP", quality=92, method=6)
        glow = (fx(gx0), fy(gy0), (gx1 - gx0) / w, (gy1 - gy0) / h)
        (ax, ay), (bx, by) = p.at(p.name_box[0], p.face, p.name_box[3]), p.at(p.name_box[2], p.face, p.name_box[1])
        name, ink = (fx(ax), fy(ay), (bx - ax) / w, (by - ay) / h), "0xdedcd6u"
    sprites = f'{{ "{mid}", {half:.5f}f, {f(*glow)}, {f(*name)}, {ink}, 0x{spec["led"] if has_led else "000000"}u'
    sprites += f", {p.dots * p.px / w:.4f}f }}," if knobs else " },"
    with open(os.path.join(out, f"{mid}.json"), "w") as o:
        json.dump(dict(kind="pedal", id=mid, size=[w, h], cpp_face=face, cpp_sprites=sprites), o, indent=1)
    shutil.rmtree(os.path.join(raw, mid), ignore_errors=True)
    for v in os.listdir(raw):
        if v.startswith(mid + "-") and not KEEP: os.remove(os.path.join(raw, v))
    print("rendered", mid, w, h, flush=True)


def picture(mid, spec, out):
    """A still with everything lit, the knobs' names and the pedal's printed as the plugin would"""
    p = Pedal(mid, spec)
    p.studio()
    path = {k: os.path.join(out, f"{mid}-{k}-raw.png") for k in ("on", "light")}
    jost = ra.jost(CACHE, 400)
    lab = p.mat("label", (.62, .61, .58), .1, .45)
    b = ra.bsdf(lab)
    b.inputs["Emission Color"].default_value, b.inputs["Emission Strength"].default_value = (1, .98, .93, 1), .13
    if p.name_box:
        x0, z0, x1, z1 = p.name_box
        t = ra.text((spec["type"] or "Clean Screamer").upper(), jost, z1 - z0, (x0 + x1) / 2, p.face - .004, (z0 + z1) / 2, lab, spacing=1.2)
        if ra.text_width(t) > x1 - x0: t.data.size *= (x1 - x0) / ra.text_width(t)
    for i, (x, y, z) in enumerate(p.knobs if not p.sliders else ()):
        ra.text(("GAIN", "TONE", "LEVEL", "BASS", "MID", "TREB", "MIX", "DRIVE", "HIGH")[i], jost, .235 * p.kr / .62, x, p.face - .004, z - p.kr * 1.625, lab, spacing=1.2)
    p.scene.camera = p.cam
    lit_and_lights(p, path["on"], path["light"])
    size = tuple(round(v / SS) for v in (p.scene.render.resolution_x, p.scene.render.resolution_y))
    on = load(path["on"], size)
    on[..., :3] = lit(p, on, on, path["light"])
    eight(on, "RGBA").save(os.path.join(out, f"{mid}.png"))
    for v in path.values(): os.remove(v)


def install(mids, out):
    pedals, parts = os.path.join(ROOT, "resources", "pedals"), os.path.join(ROOT, "resources", "amps", "parts")
    infos = []
    def thumb(src, dst):
        im = Image.open(src)
        w, h = im.size
        s = 768 / w if w > 2 * h else 384 / h
        im.resize((max(1, round(w * s)), max(1, round(h * s))), Image.LANCZOS).save(dst, "WEBP", quality=92, method=6, exact=True)
    for mid in mids:
        if not os.path.exists(os.path.join(out, f"{mid}.json")):
            print("not rendered:", mid)
            continue
        with open(os.path.join(out, f"{mid}.json")) as f: infos.append(json.load(f))
        src = os.path.join(out, f"{mid}.webp")
        shutil.copyfile(src, os.path.join(pedals, f"{mid}.webp"))
        thumb(src, os.path.join(pedals, "thumbs", f"{mid}.webp"))
        for part in ("pointer", "glow", "lights", "on"):
            a, b = os.path.join(out, f"{mid}-{part}.webp"), os.path.join(parts, f"{mid}-{part}.webp")
            if os.path.exists(a): shutil.copyfile(a, b)
            elif os.path.exists(b): os.remove(b)
            if part == "lights":   # and small, for the tiles and lists
                c = os.path.join(parts, "thumbs", f"{mid}-lights.webp")
                os.makedirs(os.path.dirname(c), exist_ok=True)
                if os.path.exists(a): thumb(a, c)
                elif os.path.exists(c): os.remove(c)
        for k in range(ROCK_FRAMES):
            a = os.path.join(out, f"{mid}-rock{k}.webp")
            if os.path.exists(a):
                shutil.copyfile(a, os.path.join(pedals, "rock", f"{mid}-{k}.webp"))
                thumb(a, os.path.join(pedals, "rock", "thumbs", f"{mid}-{k}.webp"))
    ra.write_faces(infos)
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")   # which pedal each block type shows
    with open(path) as f: src = f.read()
    begin, end = "// ALIEN-TYPE-PEDALS-BEGIN\n", "// ALIEN-TYPE-PEDALS-END"
    i, j = src.index(begin) + len(begin), src.index(end)
    with open(path, "w") as f: f.write(src[:i] + "".join(f'        {{ "{s["type"]}", "{m}" }},\n' for m, s in pedal_specs().items() if s["type"]) + src[j:])


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=["render", "install", "picture"])
    ap.add_argument("out")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--samples", type=int, default=12)
    ap.add_argument("--scale", type=float, default=1.3, help="how much bigger than installed it renders")
    ap.add_argument("--threads", type=int, default=1)
    ap.add_argument("--shard", default="0/1", help="K/N: every Nth pedal from the Kth, to run N at once")
    ap.add_argument("--skip-done", action="store_true")
    ap.add_argument("--keep", action="store_true", help="keep the passes")
    args = ap.parse_args()
    SAMPLES, SS, THREADS, KEEP = args.samples, args.scale, args.threads, args.keep
    OUT = os.path.abspath(args.out)
    CACHE = os.path.join(OUT, "cache")
    os.makedirs(CACHE, exist_ok=True)
    specs = pedal_specs()
    ids = [m for m, s in specs.items() if not args.only or m in args.only or s["art"] in args.only]
    if args.action == "install": install(ids, OUT)
    else:
        k, n = map(int, args.shard.split("/"))
        for m in ids[k::n]:
            if args.skip_done and os.path.exists(os.path.join(OUT, f"{m}.json")): continue
            (render if args.action == "render" else picture)(m, specs[m], OUT)
