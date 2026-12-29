# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The pedals (owner, 2026-12-22): dark enclosures in nine finishes (pedal_finishes.py), each with a glyph of its own in
a colour of its own (pedal_art.py, palette()), the glyph, the knobs' pointers and the dots round them lit while the block
is on. Stompboxes, square DI boxes, treadles, slider EQs and a rack unit; the enclosures, knobs, footswitches, LEDs and
jacks and where they sit are pedal_hardware.py's, mixed so that no two near each other are alike.
Units: cm; x right, z up, the face toward -y.

    python3 tools/blender/decal_pedals.py render OUTDIR [--only ID ...] [--samples N] [--skip-done] [--shard K/N]
    python3 tools/blender/decal_pedals.py install OUTDIR [--only ID ...]     # into resources/ and PedalFaces.cpp
    python3 tools/blender/decal_pedals.py picture OUTDIR --only ID ... [--samples N]   # one lit still each
    python3 tools/blender/decal_pedals.py paint OUTDIR [--only ID ...] [--shard K/N] [--skip-done]   # the paint layers
    python3 tools/blender/decal_pedals.py install-paint OUTDIR [--only ID ...]                        # into resources/paint/

An image is the pedal unlit, with no knob pointers and no names (the plugin prints those). Beside it go "-pointer" (a knob's
pointer, or an EQ's slider cap), "-glow" (what the LED adds) and "-lights" (what everything else lit adds), the last two
divided by the LED's colour, which the plugin multiplies back; and a treadle's rocking frames. The
boards of treadles have no glyph.

The Dark, Light and Lighter bases don't have pictures of their own (owner, 2026-12-28: they took too much of the binary):
the plugin repaints the dark one (src/ui/PedalPaint.hpp) with a small "paint layer", gray, twice the picture's height:
above, how a white pedal is shaded, with where the paint is as its alpha; below, where the glyph is (how strongly it's
printed), with the ticks round the knobs as its alpha. A change to a pedal needs both rendered. Needs bpy, Pillow, NumPy, SciPy, Shapely and fontTools.
"""
import argparse
import json
import math
import os
import random
import shutil
import sys

import bpy
import numpy as np
from scipy.ndimage import distance_transform_edt
from mathutils import Vector
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import pedal_art  # noqa: E402
import pedal_finishes  # noqa: E402
import pedal_hardware  # noqa: E402
import render_amp as ra  # noqa: E402
from pedal_hardware import fillet, hexnut, lathe, slab, thread  # noqa: E402

pi = math.pi
ROOT = ra.ROOT

# ---- the pedals ------------------------------------------------------------------------------------------------------

# every block type's pedal, apedal-<n> by its place here (never reorder): shape and knobs; the colours are palette()'s
TYPES = [r.split() for r in """
studiodi di 3|valvedi di 2|optodi ditall 3|hifipreamp diwide 7|tubepreamp di 5
britishpreamp diwide 7|driverdi diwide 6|dualdrive ditall 7|moderndrive diwide 9|crossoverdrive di 6
boost stomp 2|overdrive stomp 3|distortion stomp 3|fuzz stomp 2|gatedfuzz stomp 3
envdrive stomp 3|bitcrusher stomp 3|jawari stomp 3|compressor stomp 3|diodebridge stomp 3
consolecomp stomp 3|optoleveler stomp 3|optostomp stomp 2|fetlimiter stomp 3|squashcomp stomp 2
gate stomp 3|humeliminator stomp 2|volume volume 0|swell stomp 2|killswitch stomp 3
eq.graphic eq 3|eq.parametric eq 3|acoustic stomp 3|chorus stomp 3|flanger stomp 3
phaser stomp 1|barberpole stomp 3|modsweeper stomp 3|tremolo stomp 3|rotary stomp 3
doubler stomp 3|ringmod stomp 3|warble stomp 3|slicer stomp 3|swarm stomp 3
chaosmod stomp 3|reverb stomp 3|reverb.spring stomp 3|shimmer stomp 3|freeze stomp 2
bloomreverb stomp 3|gatedreverb stomp 3|sympathetic stomp 3|delay stomp 3|doppelganger stomp 3
tapeecho stomp 3|duckdelay stomp 3|reversedelay stomp 3|pitchdelay stomp 3|beatrepeat stomp 3
graincloud stomp 3|tapestop stomp 2|bouncedelay stomp 3|patterndelay stomp 3|looper stomp 2
octave stomp 2|polyoctave stomp 3|pitch stomp 3|whammy sidetreadle 2|laserwhammy sidetreadle 3
harmonizer stomp 3|strum stomp 3|hardtune stomp 3|detune stomp 3|retune stomp 2
sustainer stomp 3|arpeggiator stomp 3|organ stomp 3|synth stomp 3|supersaw stomp 3
fmsynth stomp 3|foldsynth stomp 3|acidsynth stomp 3|stringsynth stomp 3|chipsynth stomp 2
theremin stomp 2|synclead stomp 3|pdsynth stomp 3|wavetable stomp 3|subbass stomp 3
laser stomp 3|drone stomp 3|harmonicpainter stomp 3|trumpet stomp 3|violin stomp 3
piano stomp 3|drumtrigger stomp 3|fart stomp 3|midiout stomp 3|filter stomp 3
robotfilter stomp 3|wah treadle 0|autowah sidetreadle 3|talkbox sidetreadle 3|sampler stomp 3
eq.graphic10 eq10 3|eq.graphic15 rack 3|singlecoil stomp 3
saxophone stomp 3|xylophone stomp 3|banjo stomp 3|harmonica stomp 3|bass stomp 3
analogdelay stomp 3|chainsaw stomp 3|bender stomp 2|enhancer stomp 3|multicomp stomp 3|reversereverb stomp 3
""".strip().replace("\n", "|").split("|")]
LATER = {f"apedal-{i + 1}" for i in range(108, len(TYPES))}
GONE = {"drumtrigger"}   # removed block types (owner, 2026-12-23): they keep their places here, so the others keep their looks

# the spare ones, pedal-<n>, for NAM pedal captures
SPARE = [r.split() for r in """
stomp 3|stomp 3|stomp 2|stomp 2|stomp 3|stomp 3|stomp 3|stomp 3
stomp 2|stomp 3|stomp 3|stomp 3|stomp 3|stomp 3|stomp 3|stomp 3
stomp 3|stomp 3|stomp 3|stomp 3|stomp 3|stomp 2|stomp 3|stomp 3
stomp 3|stomp 3|stomp 2|stomp 3|stomp 3|stomp 3|stomp 3|stomp 3
stomp 3|stomp 3|stomp 3|stomp 3|stomp 3|stomp 3|stomp 3|stomp 3
stomp 3|stomp 3|stomp 3|stomp 3|stomp 3|stomp 2|stomp 3|stomp 3
stomp 2
""".strip().replace("\n", "|").split("|")]

# every block type's colour, picked for what it is (owner, 2026-12-22: no longer a hue per category, "everything is the same
# looking"; each EQ its own): neighbours in Add Block's lists, which go by category as these lines do, are never alike
COLOURS = {k: v for k, v in (p.split(":") for p in """
studiodi:ff5a4d valvedi:ffc04a optodi:9be15d hifipreamp:46c8ff tubepreamp:ff7a2e britishpreamp:5b8cff driverdi:ffd83d
dualdrive:c77dff moderndrive:35e0c0 crossoverdrive:ff6fa8
boost:ffd23f overdrive:3fd06a distortion:ff7f1f chainsaw:7fb6ff fuzz:ff4a3d bender:ffc24a gatedfuzz:b06bff envdrive:38c6e8 bitcrusher:a4f03c jawari:e8a13a
compressor:3aa8ff diodebridge:ff5f52 consolecomp:ffb84a optoleveler:6ee7a0 optostomp:ff8a5c fetlimiter:7f8cff squashcomp:ff78c0 multicomp:b6e84c
gate:4fe0d0 humeliminator:ffe14a volume:8fd0ff swell:b48cff killswitch:ff3b3b
eq.graphic:ff5fb0 eq.parametric:ffab3d eq.graphic10:3fd4f0 eq.graphic15:ff4a44 enhancer:a88cff singlecoil:7fe0a0 acoustic:e8c084
chorus:4ab0ff flanger:c06bff phaser:ff9430 barberpole:ff5a64 modsweeper:ffd84a tremolo:3fe0b0 rotary:e09a58 doubler:8a9bff
ringmod:ff6ad0 warble:5fe0e8 slicer:b5ee42 swarm:ffb52e chaosmod:9d7bff
reverb:5f9dff reverb.spring:5fe08c shimmer:ffe28a freeze:9fe8ff bloomreverb:ff86b8 gatedreverb:ff7048 reversereverb:c87bff sympathetic:34c9b4
delay:4fe08a doppelganger:b57aff tapeecho:ffae42 analogdelay:4fc8e0 duckdelay:ffd640 reversedelay:ff5c8c pitchdelay:7aa0ff beatrepeat:ff8438
graincloud:bcd8ff tapestop:ff4b42 bouncedelay:b4ee4a patterndelay:35d8d0 looper:e46bff
octave:d8a066 polyoctave:58b6ff pitch:f070d8 whammy:ff3d38 laserwhammy:62ff5a harmonizer:c68cff strum:ffbf45 hardtune:44e6e0
detune:ff8f7a retune:8fe36a sustainer:ff6a2a
arpeggiator:5ce0ff organ:d98a4a synth:ff5fae supersaw:7c8cff fmsynth:3fe0a8 foldsynth:ff9a56 acidsynth:d8f032 stringsynth:e8a0ff
chipsynth:6fdc5a theremin:ffcf70 synclead:ff4f4f pdsynth:b26cff wavetable:38b8ff subbass:6478ff laser:ff3a6a drone:ff8a3a
harmonicpainter:4ee8c8 bass:c45cff trumpet:ffc83a saxophone:5f8cff xylophone:ff5f6e banjo:c8e05a harmonica:58d8e8 violin:e07848 piano:efe6d0 drumtrigger:ff6b5a fart:a6c84a midiout:5ad0c0 sampler:ff8fd0
filter:6ec8ff robotfilter:8fe8d8 wah:ffcc33 autowah:ffa04a talkbox:ff5a7a
""".split())}
LOOKS = {"compressor": dict(finish="burst", shade=1.0, tint=0), "gate": dict(finish="edgewear", shade=.6, tint=0),
         "saxophone": dict(finish="burst", shade=.9, tint=0, smooth=True), "autowah": dict(finish="brushed", shade=1.0, tint=0),
         "banjo": dict(finish="burst", shade=.95, smooth=True), "harmonica": dict(finish="brushed", shade=.95, tint=0)}   # (owner, 2026-12-23: halftone "just doesn't work with the wah"; tinted, brushed metal looks like wood)
# Hammertone looked like leather (owner, 2026-12-23: "you don't ever see leather on pedals"): it's still dealt, so everyone
# else's finish stays, but no pedal wears it: these do instead, unlike their neighbours', and smooth, so that
# nothing of the leather is left on them. Only these: the owner liked the other pedals' finishes, grit included.
for _art, _finish in (p.split(":") for p in """tubepreamp:brushed overdrive:flake chorus:halftone reverb.spring:brushed duckdelay:flake
hardtune:halftone pdsynth:brushed laser:flake singlecoil:stage pedal-12:scratches pedal-20:stage pedal-31:brushed pedal-44:flake""".split()):
    LOOKS[_art] = dict(finish=_finish, smooth=True)
# Nor does any wear crinkle (owner, 2026-12-25, of the Sustainer, now Feedback: "it's kinda ugly. Can we do stage worn
# instead?"): it's still dealt too, and those pedals are stage worn, smooth, each in the shade it had.
NO_LONGER = {"crinkle": dict(finish="stage", smooth=True)}
# The pedals of 2026-12-26 whose dealt finish looked like leather, or was too coloured
LOOKS.update(analogdelay=dict(finish="burst", smooth=True), chainsaw=dict(finish="scratches", smooth=True), bender=dict(finish="flake", smooth=True),
             enhancer=dict(finish="brushed", shade=1.05, tint=.08))
# The EQs brushed charcoal, each its own shade (owner, 2026-12-23: near-black, as first asked, was "too dark"; "slightly
# different shades, so they're not all the same"; then halfway back to it)
EQS = {"eq.graphic": .98, "eq.parametric": 1.35, "eq.graphic10": 1.15, "eq.graphic15": .80}
for _art, _shade in EQS.items(): LOOKS[_art] = dict(finish="brushed", shade=_shade, tint=0)
SHADES = [.5, .7, .9, 1.1, 1.5, 1.9, 2.3]   # black to charcoal
LIGHTEST = dict(smoke=.7, burst=1.0, brushed=1.5)   # whose light parts are light already
SLIDERS = {"eq.graphic": 8, "eq.parametric": 8, "eq.graphic10": 11, "eq.graphic15": 16}  # instead of knobs

DI_FACES = {   # the DI boxes' faces: columns and rows, and where everything is in them (column, row; from the top left)
    # the knobs down one side
    "studiodi": dict(grid=(3, 3), r=.80, knobs=[(0, 0), (0, 1), (0, 2)], glyph=(1, 0, 2, 1), switch=(2, 2), led=(2, 1.42), name=(.8, 1.2, 2)),
    # one big knob, the glyph as tall as it can be
    "valvedi": dict(grid=(4, 4), r=.80, knobs=[(2.5, .30, 1.4), (2, 3)], glyph=(0, 0, 1, 2), switch=(3, 3), led=(3, 2), name=(0, 1, 3), toggles=[(2, 2)]),
    # the glyph over the knobs
    "optodi": dict(grid=(3, 4), r=.88, knobs=[(0, 2), (1, 2), (2, 2)], glyph=(0, 0, 1, 1), switch=(2, 3), led=(1.5, 3), name=(0, 1, 3), toggles=[(2, 0), (2, 1)]),
    # along the top and down the right
    "hifipreamp": dict(grid=(5, 4), r=.66, knobs=[(0, 0), (1, 0), (2, 0), (3, 0), (4, 0), (4, 1), (4, 2)], glyph=(0, 1, 2, 2), switch=(4, 3), led=(3, 3), name=(0, 2, 3), toggles=[(3, 1), (3, 2)]),
    # round the switch: di_arc()
    "tubepreamp": dict(r=.72),
    # two columns, the switch in one
    "britishpreamp": dict(grid=(5, 4), r=.64, knobs=[(0, 0), (1, 0), (0, 1), (1, 1), (0, 2), (1, 2), (0, 3)], glyph=(2, 0, 4, 2), switch=(1, 3), led=(1.6, 3), name=(2.7, 4, 3), toggles=[(2, 3)]),
    # three at the top right, three at the bottom left
    "driverdi": dict(grid=(5, 4), r=.66, knobs=[(2, 0), (3, 0), (4, 0), (0, 3), (1, 3), (2, 3)], glyph=(0, 1, 2, 2), switch=(4, 3), led=(3, 3), name=(0, 1, 0), toggles=[(4, 1), (4, 2)]),
    # along the top and down the left
    "dualdrive": dict(grid=(4, 4), r=.68, knobs=[(0, 0), (1, 0), (2, 0), (3, 0), (0, 1), (0, 2), (0, 3)], glyph=(1, 1, 3, 2), switch=(3, 3), led=(2.31, 3), name=(1, 1.69, 3)),
    # three by three
    "moderndrive": dict(grid=(5, 4), r=.64, knobs=[(c, k) for k in range(3) for c in (2, 3, 4)], glyph=(0, 0, 1, 1), switch=(0, 3), led=(1, 3), name=(0, 1, 2), toggles=[(2, 3), (3, 3), (4, 3)]),
    # a step
    "crossoverdrive": dict(grid=(5, 4), r=.66, knobs=[(0, 0), (1, 0), (2, 0), (2, 1), (3, 1), (4, 1)], glyph=(0, 2, 2, 3), switch=(4, 3), led=(4, 2), name=(3, 4, 0), toggles=[(0, 1), (1, 1)]),
}

SHAPES = {  # width, length, depth, the front edge's radius, corner radius, pixels a cm; a stompbox has one of pedal_hardware.BOXES
    "eq": (6.8, 12.2, 3.6, .40, .66, 100),
    "di": (12.0, 12.0, 4.6, .40, .60, 90), "diwide": (13.4, 11.6, 4.6, .40, .60, 88), "ditall": (11.4, 12.8, 4.6, .40, .60, 88),
    "volume": (9.0, 25.0, 6.0, .7, .9, 54), "treadle": (10.4, 25.0, 6.0, .7, .9, 54),
    "sidetreadle": (15.4, 25.0, 6.0, .7, .9, 54), "eq10": (11.6, 12.2, 3.9, .40, .60, 90), "rack": (48.3, 8.9, .5, .06, .12, 50),
}
TREADLES = ("volume", "treadle", "sidetreadle")
SIDE_TREADLE_W = 10.4                       # the board's part of a sidetreadle (the UI's Hit::Treadle knows it)
ROCK_FRAMES, ROCK_HEEL, ROCK_TOE = 9, 12.0, -7.0   # kRockFrames in BlockImages.hpp; degrees, positive toe up
WHITE = False                               # the paint layers: the same pedals in white (white_*() below)
TILT = 20.0                                 # treadles are seen from this much lower, from the heel (owner, 2026-12-10)


def oklch(l, c, h):
    """An sRGB hex colour, as strong as the screen can show it up to c"""
    while True:
        a, b = c * math.cos(math.radians(h)), c * math.sin(math.radians(h))
        L, M, S = ((l + p * a + q * b) ** 3 for p, q in ((.3963377774, .2158037573), (-.1055613458, -.0638541728), (-.0894841775, -1.2914855480)))
        rgb = (4.0767416621 * L - 3.3077115913 * M + .2309699292 * S, -1.2684380046 * L + 2.6097574011 * M - .3413193965 * S,
               -.0041960863 * L - .7034186147 * M + 1.7076147010 * S)
        if all(-.0005 <= v <= 1.0005 for v in rgb): break
        c -= .002
    return "".join(f"{round(255 * (12.92 * v if v <= .0031308 else 1.055 * v ** (1 / 2.4) - .055)):02x}" for v in (min(1, max(0, v)) for v in rgb))


def palette():
    """Every pedal's colour: the block types' from COLOURS, the spares round the hue circle; none twice"""
    out = {r[0]: COLOURS[r[0]] for r in TYPES}
    for i in range(len(SPARE)): out[f"pedal-{i + 1}"] = oklch(*((.71, .16), (.80, .13), (.64, .19), (.87, .09))[i % 4], 7 + i * 137.508)
    assert len(set(out.values())) == len(out)
    return out


def pedal_specs():
    out, last, bag, colours = {}, None, [], palette()
    rows = [(f"apedal-{i + 1}", *r) for i, r in enumerate(TYPES)] + [(f"pedal-{i + 1}", f"pedal-{i + 1}", *r) for i, r in enumerate(SPARE)]
    # types added since the spares were last rendered are dealt after them, so the spares keep their looks
    rows = [r for r in rows if r[0] not in LATER] + [r for r in rows if r[0] in LATER]
    for mid, art, shape, n in rows:
        rnd = random.Random(mid + "-glyph")
        fits = lambda f: f != last and not (f == "stage" and shape in TREADLES)
        while not any(fits(f) for f in bag): bag += rnd.sample(pedal_finishes.FINISHES, 11)
        finish = next(f for f in bag if fits(f))
        bag.remove(finish)
        last = finish
        spec = dict(art=art, type=art if mid[0] == "a" else None, shape=shape, n=int(n), led=colours[art], finish=finish,
                    shade=rnd.choice(SHADES), tint=rnd.choice([0, 0, 0, .14, .20, .27]), seed=rnd.randrange(1 << 30),
                    fs_side=rnd.choice([1, -1]), toggles=rnd.choice([1, 2, 2, 3]),
                    sliders=SLIDERS.get(art, 0))
        spec.update(LOOKS.get(art, NO_LONGER.get(finish, {})))
        if art not in EQS: spec["shade"] = min(spec["shade"], LIGHTEST.get(spec["finish"], 9))
        out[mid] = spec
    assert not any(s["finish"] in ("hammertone", *NO_LONGER) for s in out.values()), "give it another finish in LOOKS"
    pedal_hardware.outfit(out, SHAPES, TREADLES)
    return {m: s for m, s in out.items() if s["type"] not in GONE}


# ---- in white, for the Light base (owner, 2026-12-28: "more of a real white", of a first try that looked cream): the paint, the
# light and the picture's curve all neutral. Only for the paint layers' shading: the plugin colours it


def white_paint(paint, brushed):
    """A finish's maps in white: its marks faint in the paint, its bare metal grey"""
    c = paint.colour * paint.shade
    v = np.clip(c / np.median(c), .02, 4) ** (.13 if brushed else .09)
    v = np.clip(v / np.percentile(v, 90), .6, 1.08)
    bare, z = paint.metalled, paint.height - paint.height.min()
    top = max(1e-6, float(z.max()))
    rgb = (((.93 if brushed else .95) * v) * (1 - bare) + .20 * bare)[..., None].repeat(3, -1)
    return rgb, np.clip(paint.rough + .06, .1, 1), np.clip(bare * .9 + (.12 if brushed else 0), 0, 1), z / top, top


def white_curve(a):
    """The view transform holds white paint at about .83: this takes it to .95 and leaves the darks"""
    from scipy.interpolate import PchipInterpolator
    return np.clip(PchipInterpolator((0, .3, .5, .68, .83, .93, 1), (0, .295, .51, .755, .952, .99, 1))(a), 0, 1).astype(np.float32)


def light_of(led):
    """The light of an LED colour: its linear colour, purer"""
    c = [(v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4) for v in (int(led[i:i + 2], 16) / 255 for i in (0, 2, 4))]
    m = min(c) * .72
    top = max(c) - m
    return tuple((v - m) / top for v in c)


# ---- building one ----------------------------------------------------------------------------------------------------


class Pedal(pedal_hardware.Hardware):
    """One pedal's scene, and what the passes need: its pointers, its lit materials, where everything is"""

    def __init__(self, mid, spec):
        self.mid, self.spec = mid, spec
        self.W, self.L, self.T, self.edge, self.corner, self.px, self.make = spec["dims"]
        self.face = -self.T / 2
        self.light = light_of(spec["led"])
        self.glows, self.pointers, self.knobs, self.radii, self.sliders = [], [], [], [], []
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
        self.paint()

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

    def glow(self, name, strength):
        m = ra.principled(name, tuple(.02 + .10 * v for v in self.light), roughness=.4)
        b = ra.bsdf(m)
        b.inputs["Emission Color"].default_value = (*self.light, 1)
        b.inputs["Emission Strength"].default_value = strength
        self.glows.append(b)
        return m

    def materials(self):
        m = self.mat
        self.body = m("body", (.005, .005, .005), .35, .42)   # paint() finishes it
        self.steel = m("steel", (.62, .64, .68), 1, .20)
        self.satin = m("satin", (.50, .52, .56), 1, .33, aniso=.75)
        self.black = m("blackmetal", (.030, .032, .038), 1, .30)
        self.spun = m("spun", (.050, .055, .070), 1, .30, aniso=.85)
        self.gray = m("tick", (.03, .03, .035) if WHITE else (.30, .31, .33), 1, .3)
        self.dark = m("dark", (.004, .005, .008), 0, .55)
        self.rubber = m("rubber", (.0065, .0065, .0070), 0, .62)
        self.ptr = self.glow("ptr", 1.7)
        self.lens = self.glow("led", 1.9)
        ra.bsdf(self.lens).inputs["Coat Weight"].default_value = 1
        self.hardware_materials()

    def paint(self):
        """The body's finish: the maps over its face, seen from the front"""
        s, sp = self.px / 100, self.spec
        c = self.light
        tint = [(1 - sp["tint"] + sp["tint"] * v * 3 / sum(c)) * q for v, q in zip(c, (1, 1, 1.05))]
        x, _, z, _ = self.switch
        p = pedal_finishes.Paint(self.W * s, self.L * s, self.corner * s, sp["seed"], sp["shade"], tint, (x * s, z * s), "cut" in self.make, sp.get("smooth", False))
        getattr(p, sp["finish"])()
        colour, rough, metal, height, top = white_paint(p, sp["finish"] == "brushed") if WHITE else p.maps()
        nt, b = self.body.node_tree, ra.bsdf(self.body)
        N, link = lambda k: nt.nodes.new("ShaderNode" + k), nt.links.new
        co, sep, u, v, uv = N("TexCoord"), N("SeparateXYZ"), N("MapRange"), N("MapRange"), N("CombineXYZ")
        link(co.outputs["Object"], sep.inputs[0])
        for i, (q, axis, d) in enumerate(((u, "X", self.W / 2), (v, "Z", self.L / 2))):
            q.inputs["From Min"].default_value, q.inputs["From Max"].default_value = -d, d
            link(sep.outputs[axis], q.inputs[0])
            link(q.outputs[0], uv.inputs[i])
        def tex(name, a):
            a = np.repeat(a[..., None], 3, 2) if a.ndim == 2 else a
            im = bpy.data.images.new(name, a.shape[1], a.shape[0], float_buffer=True)
            im.colorspace_settings.name = "Non-Color"
            im.pixels.foreach_set(np.dstack([a, np.ones(a.shape[:2])]).astype(np.float32).ravel())
            im.update()
            im.pack()
            t = N("TexImage")
            t.image, t.extension = im, "EXTEND"
            link(uv.outputs[0], t.inputs[0])
            return t.outputs[0]
        for name, a, to in (("colour", colour, "Base Color"), ("rough", rough, "Roughness"), ("metal", metal, "Metallic")): link(tex(name, a), b.inputs[to])
        bump = N("Bump")
        bump.inputs["Strength"].default_value, bump.inputs["Distance"].default_value = 1, top / s
        link(tex("height", height), bump.inputs["Height"])
        link(bump.outputs[0], b.inputs["Normal"])

    # ---- parts

    DOTS = 1.266   # the dots round a knob, in its radii (the plugin scales them, and the pointer, by the knob's radius to the first's)

    def decal(self, box, scale=.27):
        """The glyph in the middle of `box` (x0, z0, x1, z1), as big as it fits, at most `scale` cm a unit"""
        name, y = self.spec["art"], self.face
        a = pedal_art.draw(name)
        x0, y0, x1, y1 = a.bounds()
        k = min(scale, (box[2] - box[0]) / (x1 - x0), (box[3] - box[1]) / (y1 - y0))
        w, h = (x1 - x0) * k, (y1 - y0) * k
        cx, cz = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
        masks = pedal_art.raster(a, 2.4 * self.px * k, (x0, y0, x1, y1), 3)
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
        paint(ink, [.004 + .055 * v for v in self.light], 0, .4, self.light, .14)   # the soft tone
        paint(col, [.005 + .16 * v for v in self.light], 0, .4, self.light, .62)
        self.glows += [ink, col]
        self.inks = (ink, col)
        for a, b in ((tex[0].outputs[0], m1.inputs[0]), (clear.outputs[0], m1.inputs[1]), (ink.outputs[0], m1.inputs[2]), (tex[1].outputs[0], m2.inputs[0]),
                     (m1.outputs[0], m2.inputs[1]), (col.outputs[0], m2.inputs[2]), (m2.outputs[0], o.inputs[0])): nt.links.new(a, b)
        ob.data.materials.append(m)

    def name(self, x, z, w, h=.58): self.name_box = (x - w / 2, z - h / 2, x + w / 2, z + h / 2)

    # ---- the shapes

    def row(self, n, z, pitch, x=0):
        for i in range(n): self.knob(x + (i - (n - 1) / 2) * pitch, z)

    def knob_group(self, top, room):
        """The knobs as the pedal's layout has them, `room` to each side of the middle, their dots below `top`; what turns
        the most important control first, unless they're alike. Returns how low they reach, their names too"""
        n, how, D, k, s = self.spec["n"], self.spec["layout"], self.DOTS, self.spec["ksize"], self.spec["side"]
        def row(r, gap=.12):   # as big as they fit, spread
            most = {2: 2.9, 3: 2.35}[n]
            while (2 * room - 2 * D * r) / (n - 1) < 2 * D * r + gap: r -= .01
            return r, min(most, (2 * room - 2 * D * r) / (n - 1))
        if n == 1:
            r = 1.0 * k
            at = [(0 if how == "solo" else -s * (room - D * r - .1), 0, r)]
        elif n == 2:
            if how == "hero": at = [(-s * (room - D * .92), 0, .92), (s * (room - D * .56 - .05), -.42, .56)]
            else:
                r, p = row(.68 * k)
                if how == "wide": p = 2 * (room - D * r)
                dz = .42 if how == "diag" else 0
                at = [(-p / 2, s * dz, r), (p / 2, -s * dz, r)]
        elif how in ("row", "arc", "vee"):
            r, p = row(.62 * k)
            dz = dict(row=0, arc=.42, vee=-.42)[how]
            at = [(-p, 0, r), (0, dz, r), (p, 0, r)]
        elif how == "crown":   # a big one between two small ones
            r = .54
            b = min(.86, (room - 2 * D * r - .06) / D)
            at = [(0, 0, b)] + [(q * (room - D * r), -.36, r) for q in (-1, 1)]
        elif how == "hero":    # a big one beside two small ones, one over the other
            b = min(.98, (2 * room - 2 * D * .54 - .1) / 2 / D)
            at = [(-s * (room - D * b), 0, b)] + [(s * (room - D * .54), q * 1.0, .54) for q in (1, -1)]
        else:                  # two over one, or one over two
            r, q = .60 * k, 1 if how == "tri" else -1
            p = min(1.55, room - D * r)
            at = [(-p, q * .93, r), (p, q * .93, r), (0, -q * .93, r)] if q > 0 else [(0, .93, r), (-p, -.93, r), (p, -.93, r)]
        z0 = top - max(z + D * r for _, z, r in at)
        self.kr = at[0][2]
        for x, z, r in at: self.knob(x, z0 + z, r)
        self.group = [(x, z0 + z, r) for x, z, r in at]
        return min(z0 + z - r * 1.625 - .2 * r / .62 for _, z, r in at)

    def stompbox(self):
        sp, W, L = self.spec, self.W, self.L
        self.case()
        self.jacks()
        flat = W / 2 - max(.42, self.edge + .06)   # half the flat of the face
        rs, name, place = self.SWITCH_R[sp["switch"]], sp["name_at"], sp["led_place"]
        low = max(.5, self.edge + .1)              # the lowest anything goes
        z = low + rs + (.12 if name != "bottom" else .72) + sp["drop"]
        if name == "bottom": self.name(0, low + .29, min(W - 1.4, 2 * flat))
        fx = sp["fs_x"]
        self.footswitch(fx, z)
        bottom = z + rs + .28
        if name == "over":
            self.name(0, bottom + .30, min(W - 1.4, 2 * flat))
            bottom += .78
        top = L - max(.72, self.edge + .22)
        if name == "top":
            self.name(0, top - .22, min(W - 1.4, 2 * flat))
            top -= .74
        under = self.knob_group(top, flat) - .2
        side = -math.copysign(1, fx) if fx else sp["side"]
        out = side * (rs + (flat - rs) * .60)                  # an LED beside the switch
        if fx: out = (side * flat + fx - math.copysign(rs, fx)) / 2
        if place == "under":
            self.led(0, under - .24)
            under -= .84
        elif place == "above":
            self.led(fx, bottom + .16)
            bottom += .70
        elif place == "between":
            x, zk, r = self.group[0]
            self.led(0 if len(self.group) > 1 else -x * .95, zk)
        else: self.led(out, z + (rs * .62 if place == "shoulder" else 0))
        half = W / 2 - max(.38, self.edge * .8)
        self.decal((-half, bottom + .06, half, under - .06))

    def di(self):
        """On a grid of its own (DI_FACES), so everything is evenly spaced however lopsided it is (owner, 2026-12-24: "more evenly
        spaced ... I actually liked the nontypical placements"): the same room from the knobs' dots to all four edges as
        between the columns, the rows evenly apart, and the glyph's sides in line with the knobs'"""
        f, W, L, D = DI_FACES[self.spec["art"]], self.W, self.L, self.DOTS
        self.case()
        self.jacks()
        self.kr = r = f["r"]
        if "grid" not in f: return self.di_arc()
        assert len(f["knobs"]) == self.spec["n"]
        cols, rows = f["grid"]
        R, d = self.SWITCH_R[self.spec["switch"]], D * r
        w, l = W - 2 * self.edge, L - 2 * self.edge
        p = (w + 2 * d) / (cols + 1)
        g = p - 2 * d
        reach = max([1.8 * k[2] if len(k) > 2 else 1.8 * r for k in f["knobs"] if k[1] == rows - 1] + [R if f["switch"][1] == rows - 1 else 0])
        q = (l - 2 * g - d - reach) / (rows - 1)
        X = lambda c: -w / 2 + g + d + c * p
        Z = lambda k: L - self.edge - g - d - k * q
        for c, k, *own in f["knobs"]: self.knob(X(c), Z(k), own[0] if own else r)
        self.kr = self.radii[0]
        self.footswitch(X(f["switch"][0]), Z(f["switch"][1]))
        self.led(X(f["led"][0]), Z(f["led"][1]))
        for i, (c, k) in enumerate(f.get("toggles", ())): self.toggle(X(c), Z(k), i % 2 == 0)
        c0, c1, k = f["name"]
        self.name((X(c0) + X(c1)) / 2, Z(k), X(c1) - X(c0) + 2 * d, .62)
        c0, k0, c1, k1 = f["glyph"]
        low, high = Z(k1) - d, Z(k0) + d
        if 0 < k0 and k1 < rows - 1:   # between two rows: as far from the one as from the other
            over = min([z - 1.8 * q for (x, _, z), q in zip(self.knobs, self.radii) if z > high and x < X(c1) + d])
            under = max([z + D * q for (x, _, z), q in zip(self.knobs, self.radii) if z < low and X(c0) - d < x < X(c1) + d]
                        + [self.name_box[3]] * (self.name_box[3] < low))
            low, high = under + .7, over - .7
        self.decal((X(c0) - d, low, X(c1) + d, high), scale=.6)

    def di_arc(self):
        """The knobs on a quarter circle round the switch in the lower corner, evenly apart, the toggles on a wider one outside
        it; the glyph between; the LED and the name in line with the switch"""
        r, d, R = self.kr, self.DOTS * self.kr, self.SWITCH_R[self.spec["switch"]]
        w, l = self.W - 2 * self.edge, self.L - 2 * self.edge
        g = 1.0
        x, z = -w / 2 + g + R, self.edge + g + 1.8 * r
        a, b = w / 2 - g - d - x, self.L - self.edge - g - d - z      # how far the knobs reach across, and up
        n = self.spec["n"]
        for i in range(n):
            t = pi / 2 * (1 - i / (n - 1))
            self.knob(x + a * math.cos(t), z + b * math.sin(t))
        self.footswitch(x, z)
        self.led(x + R + .62, z)
        for i in range(3):
            t = pi / 4 + (1 - i) * math.radians(9)
            self.toggle(x + (a + 2.3) * math.cos(t), z + (b + 2.3) * math.sin(t), i % 2 == 0)
        n0, n1 = x + R + 1.25, x + a - d - .4
        self.name((n0 + n1) / 2, z, n1 - n0, .62)
        self.decal((x + .55, z + .9, x + 4.85, z + 4.7), scale=.6)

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
            self.pointers.append(self.slider_cap(x, z, cw, ch, F))
            self.knobs.append((x, F - .66, z))
            self.radii.append(0)
            self.sliders.append((x, t0, t1))
        ticks = []
        for a, b in zip([at[0] - pitch] + at, at + [at[-1] + pitch]):
            x = (a + b) / 2
            if any(abs(x - d) < .3 for d in dividers): continue
            for k in range(5):
                z, h = t0 + (t1 - t0) * k / 4, min(.11, pitch * .15) * (1 if k == 2 else .55)
                ticks.append([(x - h, z - .018), (x + h, z - .018), (x + h, z + .018), (x - h, z + .018)])
        for d in dividers: ticks.append([(d - .02, bottom - .2), (d + .02, bottom - .2), (d + .02, top + .2), (d - .02, top + .2)])
        ra.poly_curve("ticks", ticks, F - .003, self.mat("scale", (.03, .03, .035) if WHITE else (.42, .42, .41), .1, .45), fill=True, extrude=.002)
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
        """A board end to end on its axle, a rubber pad ribbed from end to end on it (no glyph there: owner,
        2026-12-22, "they typically wouldn't be having something like that"); one with knobs has a column on the right:
        the knobs, the glyph, the name, the LED and a big footswitch"""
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
        rib = self.spec["rib"]
        ribs = int(2 * (rl - .55) / rib) + 1
        for k in range(ribs): parts.append(ra.box("rib", (2 * rw - .7, .16, .20), (x, top - .03, z + (k - (ribs - 1) / 2) * rib), .06, self.rubber, 3))
        for s in (-1, 1): ra.box("rail", (.35, .5 + lift, L - 1.6), (x + s * (hw + .05), F - .3 - lift / 2, z), .15, self.black, 3)
        axle = (x, f, .3 + (L - .6) * .36)
        ra.box("axle", (w + .3, .9, .9), (x, F - .2 - lift, axle[2]), .4, self.satin, 4)
        if side:
            cx = (-W / 2 + w + W / 2) / 2
            self.kr = .94
            z0, pitch = L - 2.6, 3.55
            for k in range(self.spec["n"]): self.knob(cx, z0 - k * pitch)
            self.decal((cx - 1.8, 8.8, cx + 1.8, z0 - (self.spec["n"] - 1) * pitch - 2.5))
            self.name(cx, 7.75, 4.2, .72)
            self.led(cx, 6.15, k=1.6)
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
            e.inputs[0].default_value = (.955, .98, 1, 1) if WHITE else (*col, 1)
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
        softbox((6, -60, -30), 60, 20, 11 if WHITE else 6, (.8, .88, 1)) # a low fill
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
        if WHITE: s.view_settings.exposure = .4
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
    a = np.clip(a, 0, 1)
    if WHITE: a[..., :3] = white_curve(a[..., :3])
    return a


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
    pad = 6 if SS == 1 else 4      # scaling down spreads the edge by 2 px a side: the same crop without it
    x0, y0, x1, y1 = max(0, xs.min() - pad), max(0, ys.min() - pad), min(size[0], xs.max() + pad + 1), min(size[1], ys.max() + pad + 1)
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
        ptr = np.pad(ptr, ((q, q), (q, q), (0, 0)))   # a big knob near the edge: the square may reach past the image
        eight(ptr[cy:cy + 2 * q + 1, cx:cx + 2 * q + 1], "RGBA").save(os.path.join(out, f"{mid}-pointer.webp"), "WEBP", lossless=True, method=6, exact=True)
        half = (q + .5) / w
        for k, r in zip(p.knobs, p.radii) if not p.sliders else ():
            x, y = (round(v) for v in p.at(*k))
            knobs.append(f'{{ "", {f(fx(x), fy(y), r * p.px / w)} }}')
        for (x, t, b), (_, y, _) in zip(p.sliders, p.knobs):
            (X, T), (_, B) = p.at(x, y, t), p.at(x, y, b)
            sliders.append(f'{{ "", {f(fx(round(X)), fy(T), fy(B), p.kr / .62 * p.px / w)} }}')
    sx, sy = p.at(*p.switch[:3])
    face = f'{{ "{mid}",\n  {{ {", ".join(knobs)} }},\n  {{ {f(fx(sx), fy(sy), p.switch[3] * p.px / w)} }}'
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
        eight((add * (1 - share))[y0:y1, x0:x1]).save(os.path.join(out, f"{mid}-lights.webp"), "WEBP", quality=92, method=6)
        glow = (fx(gx0), fy(gy0), (gx1 - gx0) / w, (gy1 - gy0) / h)
        (ax, ay), (bx, by) = p.at(p.name_box[0], p.face, p.name_box[3]), p.at(p.name_box[2], p.face, p.name_box[1])
        name, ink = (fx(ax), fy(ay), (bx - ax) / w, (by - ay) / h), "0xdedcd6u"
    sprites = f'{{ "{mid}", {half:.5f}f, {f(*glow)}, {f(*name)}, {ink}, 0x{spec["led"]}u'
    sprites += f", {p.kr * p.DOTS * p.px / w:.4f}f }}," if knobs else " },"
    with open(os.path.join(out, f"{mid}.json"), "w") as o:
        json.dump(dict(kind="pedal", id=mid, size=[w, h], cpp_face=face, cpp_sprites=sprites), o, indent=1)
    shutil.rmtree(os.path.join(raw, mid), ignore_errors=True)
    for v in os.listdir(raw):
        if v.startswith(mid + "-") and not KEEP: os.remove(os.path.join(raw, v))
    print("rendered", mid, w, h, flush=True)


def flat(name, colour):
    """A material that is just its colour, for the passes that say what is where"""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    e, o = nt.nodes.new("ShaderNodeEmission"), nt.nodes.new("ShaderNodeOutputMaterial")
    e.inputs[0].default_value = (*colour, 1)
    nt.links.new(e.outputs[0], o.inputs[0])
    return m


def layers(mid, spec, out):
    """A pedal's paint layer (and a treadle's frames'): see the module's docstring. Two passes: the white pedal without its
    glyph and ticks, for the shading; then red where the paint is, the glyph in green, the ticks in blue, and everything
    else a holdout"""
    global WHITE
    raw = os.path.join(out, "raw")
    os.makedirs(raw, exist_ok=True)
    p = Pedal(mid, spec)
    p.studio()
    s = p.scene
    size = tuple(round(v / SS) for v in (s.render.resolution_x, s.render.resolution_y))
    for q in p.pointers:
        for o in q: o.hide_render = True
    for b in p.glows: b.inputs["Emission Strength"].default_value = 0
    objects = [o for o in s.objects if o.type in ("MESH", "CURVE") and not o.name.startswith("softbox")]
    decals = [o for o in objects if o.name.startswith("decal")]
    ticks = [o for o in objects if o.name.startswith("tick")]
    frames = [None] + (list(range(ROCK_FRAMES)) if p.pivot else [])

    def pose(k):
        if p.pivot: p.rock(ROCK_HEEL if k is None else ROCK_HEEL + (ROCK_TOE - ROCK_HEEL) * k / (ROCK_FRAMES - 1))

    def passes(kind):
        files = {}
        for k in frames:
            pose(k)
            files[k] = os.path.join(raw, f"{mid}-{kind}{'' if k is None else k}.png")
            shoot(p, files[k])
        return files

    for o in decals + ticks: o.hide_render = True
    was = s.render.resolution_percentage, s.cycles.samples   # the shading is smooth: fewer pixels and rays do
    s.render.resolution_percentage, s.cycles.samples = round(100 / SS), 8
    shading = passes("shade")
    s.render.resolution_percentage, s.cycles.samples = was
    for o in decals + ticks: o.hide_render = False

    red, blue = flat("paint", (1, 0, 0)), flat("ticks", (0, 0, 1))
    for o in objects:
        if o in decals: continue
        if o in ticks: mat = blue
        elif any(slot.material == p.body for slot in o.material_slots): mat = red
        else:
            o.is_holdout = True
            continue
        for slot in o.material_slots: slot.material = mat
    for b, level in zip(p.inks if decals else (), (.45, 1.0)):
        for name, value in (("Base Color", (0, 0, 0, 1)), ("Specular IOR Level", 0), ("Roughness", 1), ("Emission Color", (0, 1, 0, 1)), ("Emission Strength", level)):
            b.inputs[name].default_value = value
    s.view_settings.view_transform, s.view_settings.look, s.view_settings.exposure = "Raw", "None", 0
    s.cycles.use_denoising, s.cycles.use_adaptive_sampling, s.cycles.samples = False, False, 16
    masks = passes("mask")

    # the crop of the dark picture, which this one must lie on to the pixel: its size, found by its outline
    dark = np.asarray(Image.open(os.path.join(ROOT, "resources", "pedals", f"{mid}.webp")).convert("RGBA"))[..., 3] / 255.0
    h, w = dark.shape
    off = load(shading[None], size)
    alpha = np.pad(off[..., 3], 16)
    ys, xs = np.nonzero(off[..., 3] > .002)
    at = min(((float(np.abs(alpha[16 + y:16 + y + h, 16 + x:16 + x + w] - dark).sum()), x, y)
              for y in range(max(0, ys.min() - 4) - 5, max(0, ys.min() - 4) + 6)
              for x in range(max(0, xs.min() - 4) - 5, max(0, xs.min() - 4) + 6)))
    _, x0, y0 = at
    crop = lambda a: np.pad(a, ((16, 16), (16, 16), (0, 0)))[16 + y0:16 + y0 + h, 16 + x0:16 + x0 + w]
    for k in frames:
        shade = crop(load(shading[k], size))
        WHITE = False                       # the masks are numbers, not pictures: no curve
        mask = crop(load(masks[k], size))
        WHITE = True
        a = mask[..., 3]
        cover = mask[..., :3] * a[..., None]  # premultiplied: red + green-ish + blue = what's paint
        ticked = np.clip(cover[..., 2], 0, 1)
        glyph = np.clip(cover[..., 1], 0, 1)
        gray = shade[..., :3] @ np.array((.2126, .7152, .0722), np.float32)
        # under the edges of what stands on the paint, the paint's shading, not the edge of the thing
        solid = (a > .99) & (cover[..., 2] < .01)
        if solid.any():
            _, (iy, ix) = distance_transform_edt(~solid, return_indices=True)
            gray = gray[iy, ix]
        def stepped(v): return np.round(np.clip((v - .03) / .94, 0, 1) * 16) / 16    # without the render's noise: far smaller
        a, glyph, ticked = stepped(a), stepped(glyph), stepped(ticked)
        top = np.dstack([gray, gray, gray, a])
        bottom = np.dstack([glyph, glyph, glyph, ticked])
        eight(np.concatenate([top, bottom]), "RGBA").save(os.path.join(out, f"{mid}{'' if k is None else f'-rock{k}'}.webp"), "WEBP",
                                                          quality=75, alpha_quality=100, method=6, exact=True)
    with open(os.path.join(out, f"{mid}.json"), "w") as o: json.dump(dict(kind="paint", id=mid, size=[w, h]), o)
    for v in os.listdir(raw):
        if v.startswith(mid + "-") and not KEEP: os.remove(os.path.join(raw, v))
    print("painted", mid, w, h, flush=True)


def install_paint(mids, out):
    paint, pedals = os.path.join(ROOT, "resources", "paint"), os.path.join(ROOT, "resources", "pedals")
    os.makedirs(os.path.join(paint, "thumbs"), exist_ok=True)
    for mid in mids:
        if not os.path.exists(os.path.join(out, f"{mid}.json")):
            print("not rendered:", mid)
            continue
        for k in [None, *range(ROCK_FRAMES)]:
            src = os.path.join(out, f"{mid}{'' if k is None else f'-rock{k}'}.webp")
            if not os.path.exists(src): continue
            name = f"{mid}{'' if k is None else f'-{k}'}.webp"
            shutil.copyfile(src, os.path.join(paint, name))
            # the thumbnail's size is the dark thumbnail's, to the pixel
            tw, th = Image.open(os.path.join(pedals, "thumbs" if k is None else os.path.join("rock", "thumbs"), name)).size
            im = Image.open(src).convert("RGBA")
            w, h = im.width, im.height // 2
            small = Image.new("RGBA", (tw, th * 2))
            for i in range(2):   # each channel on its own: the alphas are masks, not transparency
                half = im.crop((0, i * h, w, (i + 1) * h))
                small.paste(Image.merge("RGBA", [c.resize((tw, th), Image.LANCZOS) for c in half.split()]), (0, i * th))
            small.save(os.path.join(paint, "thumbs", name), "WEBP", quality=75, alpha_quality=100, method=6, exact=True)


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
        ra.text(("GAIN", "TONE", "LEVEL", "BASS", "MID", "TREB", "MIX", "DRIVE", "HIGH")[i], jost, .235 * p.radii[i] / .62, x, p.face - .004, z - p.radii[i] * 1.625, lab, spacing=1.2)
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
                rock = os.path.join(pedals, "rock")
                shutil.copyfile(a, os.path.join(rock, f"{mid}-{k}.webp"))
                thumb(a, os.path.join(rock, "thumbs", f"{mid}-{k}.webp"))
    ra.write_faces(infos)
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")   # which pedal each block type shows
    with open(path) as f: src = f.read()
    begin, end = "// ALIEN-TYPE-PEDALS-BEGIN\n", "// ALIEN-TYPE-PEDALS-END"
    i, j = src.index(begin) + len(begin), src.index(end)
    with open(path, "w") as f: f.write(src[:i] + "".join(f'        {{ "{s["type"]}", "{m}" }},\n' for m, s in pedal_specs().items() if s["type"]) + src[j:])


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=["render", "install", "paint", "install-paint", "picture"])
    ap.add_argument("out")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--samples", type=int, default=12)
    ap.add_argument("--scale", type=float, default=1.3, help="how much bigger than installed it renders")
    ap.add_argument("--threads", type=int, default=1)
    ap.add_argument("--shard", default="0/1", help="K/N: every Nth pedal from the Kth, to run N at once")
    ap.add_argument("--skip-done", action="store_true")
    ap.add_argument("--keep", action="store_true", help="keep the passes")
    args = ap.parse_args()
    WHITE = args.action == "paint"
    SAMPLES, SS, THREADS, KEEP = args.samples, args.scale, args.threads, args.keep
    OUT = os.path.abspath(args.out)
    CACHE = os.path.join(OUT, "cache")
    os.makedirs(CACHE, exist_ok=True)
    specs = pedal_specs()
    ids = [m for m, s in specs.items() if not args.only or m in args.only or s["art"] in args.only]
    if args.action == "install": install(ids, OUT)
    elif args.action == "install-paint": install_paint(ids, OUT)
    else:
        k, n = map(int, args.shard.split("/"))
        for m in ids[k::n]:
            if args.skip_done and os.path.exists(os.path.join(OUT, f"{m}.json")): continue
            {"render": render, "paint": layers, "picture": picture}[args.action](m, specs[m], OUT)
