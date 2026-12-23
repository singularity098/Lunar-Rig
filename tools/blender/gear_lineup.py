# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""History since 2026-12-23: gear_space.py makes the plugin's amps and cabinets now (Architecture decisions log 63), with this
file's coverings and cloths (SKINS, CLOTHS). What follows is as it was.

The amps and cabinets (owner, 2026-12-22: "a black/dark/charcoal aesthetic with some highlight colors"): every head,
combo, half stack and cabinet the plugin shows, built from gear_studio.py's parts.

    python3 tools/blender/gear_lineup.py render OUTDIR [--only ID ...] [--samples N] [--preview] [--skip-done] [--shard K/N]
    python3 tools/blender/gear_lineup.py install OUTDIR [--only ID ...]   # into resources/, PedalFaces.cpp
    python3 tools/blender/gear_lineup.py sheet OUTDIR [--only ID ...]     # contact sheets, as the plugin draws them

The owner's rules: everything black to charcoal; cabinets without any colour; some heads and combos have a little of one
(ACCENTS: a thin strip along the panel, the piping, the knobs' lines, a line of lettering), the others none. The names,
sizes, makers and ids are gear_amps.py's, render_amp.py's (Darksun heads) and render_gear.py's (Darksun combos and half
stacks), whose own colours and builders are history; the ids are in users' settings, so new gear gets new numbers.
"""
import argparse
import json
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402

import gear_amps as ga  # noqa: E402
import gear_common as gc  # noqa: E402
import gear_studio as gs  # noqa: E402
import render_amp as ra  # noqa: E402
import render_gear as rg  # noqa: E402

hx = ra.hex_rgb
BONE, ASH = "cfccc2", "8d9096"

# ---- the looks ------------------------------------------------------------------------------------------------------
#
# skin: the covering (SKINS); panel: PANELS; cloth: CLOTHS; layout: the panel along the "top" or the "bottom" of the
# front; front: what fills a bottom panel's upper part ("cloth", "tread", "steel", "vents"); piping: a colour or a
# metal's name; corners, handle: Mats' names; badge: script, block or plate, and its face (BADGES)

SKINS = {   # texture, colour, tile (cm), bump, roughness in the creases and on the grain, depth, coat
    "levant": ("levant", "09090a", 12.0, .8, (.72, .36), .035, 0), "coarse": ("levant", "0d0d0e", 19.0, 1.0, (.75, .4), .06, 0),
    "charcoal": ("levant", "17181a", 13.0, .9, (.75, .42), .04, 0), "croc": ("croc", "0a0a0b", 30.0, 1.0, (.6, .2), .09, .25),
    "snake": ("snake", "0d0d0e", 17.0, 1.0, (.7, .3), .07, .1), "quilt": ("quilt", "0a0a0b", 11.0, .9, (.7, .36), .04, 0),
    "carpet": ("carpet", "151516", 13.0, 1.0, (.95, .85), .09, 0), "paint": ("paint", "0c0c0d", 15.0, .8, (.62, .5), .035, 0),
    "wood": ("grain", "0d0c0c", 34.0, .55, (.6, .34), .03, .25),
}
PANELS = {   # colour, roughness (brushed), or None: painted
    "satin": None, "gunmetal": ("363638", .37), "graphite": ("56575a", .35), "blackchrome": ("29292b", .17), "bronze": ("3b3733", .37),
}
CLOTHS = {   # texture, tile, see-through all over, at its holes, metal
    "jute": ("jute", 14.0, .11, .5, False), "ash": ("ash", 15.0, .07, .5, False), "graphite": ("graphite", 13.0, .08, .5, False),
    "stripe": ("stripe", 16.0, .09, .5, False), "basket": ("basket", 13.0, .09, .5, False), "lattice": ("lattice", 21.0, .08, .4, False),
    "punched": ("punched", 13.0, 0, 1.0, True), "wire": ("wire", 14.0, 0, 1.0, True),
}
BADGES = {"bone": ("bone", "gunmetal"), "steel": ("steel", "satin"), "black": ("gunmetal", "nickel"), "plate": None}

LOOKS = {
    "Monarch": dict(skin="levant", panel="gunmetal", cloth="ash", layout="top", piping="b9b5a9", corners="black", knob="capped", badge="bone", handle="nickel"),
    "Saffron": dict(skin="coarse", panel="satin", cloth="basket", layout="top", piping="34363a", corners=None, knob="domed", badge="bone", pos="center", numbers=False),
    "TALON": dict(skin="coarse", panel="satin", cloth="punched", corners="black", knob="ribbed", badge="steel", numbers=False),
    "RIFT": dict(skin="levant", panel="satin", cloth="jute", piping="8b8d92", corners="black", knob="skirted", badge="bone"),
    "IRONCLAD": dict(skin="coarse", panel="satin", cloth="jute", front="tread", corners="nickel", knob="ribbed", badge="plate", pos="center", numbers=False, handle="nickel"),
    "STAHL": dict(skin="paint", panel="graphite", cloth="punched", piping="gunmetal", corners="nickel", knob="metal", badge="steel", numbers=False, handle="nickel"),
    "FALKE": dict(skin="levant", panel="blackchrome", cloth="stripe", corners="black", knob="metal", badge="steel", pos="center", numbers=False),
    "AURUM": dict(skin="levant", panel="blackchrome", cloth="jute", piping="gunmetal", corners="nickel", knob="skirted", badge="steel", handle="nickel"),
    "WOLFRAM": dict(skin="croc", panel="satin", cloth="wire", piping="gunmetal", corners="black", knob="capped", badge="steel", numbers=False),
    "Harlan": dict(skin="levant", panel="satin", cloth="ash", layout="top", piping="b9b5a9", corners="black", knob="skirted", badge="bone"),
    "RAMPART": dict(skin="carpet", panel="satin", cloth="wire", corners="black", knob="ribbed", badge="steel", numbers=False, handle="black"),
    "HAWKMOOR": dict(skin="charcoal", panel="gunmetal", cloth="basket", piping="77797e", corners="black", knob="domed", badge="bone", pos="center"),
    "Oberon": dict(skin="snake", panel="bronze", cloth="ash", layout="top", piping="6a6256", corners=None, knob="domed", badge="steel", handle="nickel"),
    "GRANITE": dict(skin="paint", panel="graphite", cloth="graphite", piping="nickel", corners="nickel", knob="metal", badge="steel", handle="nickel"),
    "Ventura": dict(skin="charcoal", panel="gunmetal", cloth="graphite", layout="top", piping="gunmetal", corners=None, knob="skirted", badge="steel", handle="nickel"),
    "HALVERN": dict(skin="coarse", panel="gunmetal", cloth="jute", corners="black", knob="metal", badge="steel", numbers=False),
    "Bastion": dict(skin="paint", panel="graphite", cloth="stripe", piping="nickel", corners="nickel", knob="skirted", badge="steel", handle="nickel"),
    "GALLEON": dict(skin="carpet", panel="graphite", cloth="punched", corners="black", knob="metal", badge="steel", numbers=False, handle="black"),
    "LYRA": dict(skin="quilt", panel="satin", cloth="lattice", layout="top", piping="8a8478", corners=None, knob="domed", badge="steel", pos="center"),
    "SORA": dict(skin="paint", panel="gunmetal", cloth="stripe", layout="top", corners="nickel", knob="metal", badge="steel", numbers=False, handle="nickel"),
    "PATRIOT": dict(skin="carpet", panel="satin", cloth="wire", layout="top", corners="black", knob="domed", badge="bone", numbers=False),
    "ABYSSAL": dict(skin="carpet", panel="satin", cloth="wire", corners="black", knob="ribbed", badge="bone"),
    "HELLFORGE": dict(skin="coarse", panel="blackchrome", cloth="jute", front="tread", corners="nickel", knob="metal", badge="plate", pos="center", numbers=False, handle="nickel"),
    "MORTIS": dict(skin="levant", panel="satin", cloth="wire", corners="black", knob="ribbed", badge="steel", numbers=False),
    "RAVENSCAR": dict(skin="croc", panel="gunmetal", cloth="stripe", piping="77797e", corners="nickel", knob="metal", badge="steel", numbers=False, handle="nickel"),
    "DARKSUN": dict(skin="levant", panel="satin", cloth="jute", piping="8b8d92", corners="black", knob="skirted", badge="steel", handle="nickel"),
}

# a little colour on some of the heads and combos (never on a cabinet): the colour, and where: "strip" a thin line between
# panel and cloth, "piping", "lines" the knobs' pointers, "text" the small lettering
ACCENTS = {
    "head-1": ("d99a35", "strip text"), "head-3": ("c8201a", "strip"), "head-4": ("f0701a", "strip lines"), "head-5": ("f0701a", "text lines"),
    "head-7": ("d01c17", "piping strip lines"), "head-8": ("dcdcd8", "strip"), "head-9": ("d8231a", "text"), "head-11": ("2d86ff", "strip text"),
    "head-12": ("28c4e6", "strip lines"), "head-14": ("8f5cff", "strip lines"), "head-16": ("7ad62e", "strip lines"), "head-18": ("d99a35", "text"),
    "head-21": ("d8231a", "strip lines"), "head-22": ("2f6fe0", "strip"), "head-23": ("25d0a0", "lines"), "head-24": ("ff5a1a", "strip text"),
    "head-25": ("d01c17", "strip lines"), "head-27": ("a81612", "strip"), "head-28": ("4a7cff", "strip lines"), "head-31": ("d8231a", "text lines"),
    "darksun-3": ("7d78ff", "strip text"), "darksun-5": ("d01c17", "piping lines"), "darksun-6": ("d99a35", "strip"),
    "combo-2": ("d99a35", "strip"), "combo-5": ("3f8fe0", "text"), "combo-7": ("8fd4ff", "strip text"), "combo-9": ("d01c17", "strip piping"),
    "combo-10": ("28c4b8", "strip"), "combo-12": ("d8231a", "strip text"), "combo-13": ("d8231a", "lines strip"), "combo-15": ("f0701a", "strip lines"),
    "combo-16": ("d8231a", "strip lines"), "combo-18": ("2f6fe0", "strip"), "combo-20": ("d99a35", "text"), "combo-21": ("8f5cff", "strip lines"),
    "combo-22": ("ff5a1a", "strip"), "combo-24": ("4a7cff", "strip lines"), "combo-25": ("2d86ff", "text"), "combo-26": ("7ad62e", "strip lines"),
    "dscombo-3": ("7d78ff", "strip"), "dscombo-4": ("d99a35", "strip"), "dscombo-5": ("d01c17", "lines strip"), "dscombo-6": ("d0342a", "piping"),
    "dsstack-6": ("2d86ff", "strip lines"),
}

# what one differs from its maker's look in (only cloth-fronted cabinets slant: tilted steel throws the light back); names that said a colour it no longer has are changed
OWN = {
    "head-2": dict(cloth="stripe", panel="graphite"), "head-3": dict(cloth="jute", panel="satin", knob="ribbed", piping="gunmetal", badge="steel"),
    "head-5": dict(skin="levant", cloth="jute", piping=None), "head-10": dict(skin="wood", front="cloth", badge="steel", pos="left", corners=None),
    "head-12": dict(front="vents"), "head-13": dict(front="cloth"), "head-20": dict(name="SUPER 50", skin="levant", cloth="basket", panel="bronze"),
    "head-23": dict(skin="paint", corners=None), "head-25": dict(panel="gunmetal", front="cloth", knob="ribbed"),
    "head-27": dict(name="REQUIEM II", panel="blackchrome", front="steel", corners="nickel", knob="metal"),
    "head-29": dict(front="steel", panel="gunmetal"), "head-30": dict(badge="black", ink="5c5e63", knob="ribbed", line="5c5e63"),
    "head-31": dict(name="IRONHEART II", panel="blackchrome", front="tread", badge="plate", pos="center", corners="nickel"),
    "combo-1": dict(name="DELUXE 112", skin="levant", cloth="basket", panel="bronze"), "combo-2": dict(name="BASSLINE 410", skin="levant", cloth="ash"),
    "combo-3": dict(name="VIBRO 210", panel="bronze", cloth="ash"), "combo-4": dict(name="SHOWCASE 212", skin="coarse", cloth="stripe", panel="graphite"),
    "combo-5": dict(skin="levant", panel="satin"), "combo-6": dict(skin="levant", panel="satin", corners="nickel"),
    "combo-7": dict(name="COLDFACE", skin="levant", panel="graphite", corners="nickel"), "combo-9": dict(name="LX15 RED", panel="gunmetal"),
    "combo-11": dict(skin="wood", corners=None, badge="steel"), "combo-14": dict(cloth="stripe", panel="graphite"),
    "combo-19": dict(cloth="punched"), "combo-23": dict(cloth="punched"), "combo-25": dict(panel="blackchrome"),
    "r4x12-1": dict(slant=True), "r4x12-2": dict(cloth="stripe"), "r4x12-3": dict(skin="charcoal", cloth="jute", badge="steel", piping="gunmetal"),
    "r4x12-7": dict(plate=True), "r4x12-10": dict(cloth="jute"), "r4x12-11": dict(slant=True),
    "r4x12-14": dict(slant=True), "r4x12-15": dict(cloth="basket"), "r4x12-16": dict(skin="paint", cloth="wire", badge="black"),
    "r4x12-17": dict(plate=True), "r4x12-19": dict(slant=True),
    "r2x12-4": dict(skin="wood", corners=None), "r2x12-5": dict(cloth="jute", piping="gunmetal"), "r1x12-1": dict(skin="levant", cloth="basket"),
    "r1x12-2": dict(skin="wood", corners=None), "r1x12-4": dict(cloth="stripe"), "r2x10-1": dict(cloth="ash"), "r4x10-3": dict(skin="levant", cloth="basket"),
    "r1x10-2": dict(skin="levant", cloth="ash"), "r1x15-2": dict(skin="paint"), "r8x10-1": dict(cloth="stripe"),
    "darksun-1": dict(knob="capped", numbers=False), "darksun-2": dict(panel="graphite", knob="ribbed", cloth="ash"), "darksun-3": dict(knob="capped"),
    "darksun-4": dict(knob="metal", corners="nickel", numbers=False), "darksun-5": dict(cloth="wire", numbers=False, knob="ribbed"),
    "darksun-6": dict(panel="bronze", cloth="basket", knob="domed", corners="nickel"),
    "dscombo-2": dict(panel="graphite", knob="capped", numbers=False, corners=None), "dscombo-3": dict(knob="metal", corners="nickel", cloth="graphite", numbers=False),
    "dscombo-4": dict(skin="charcoal", panel="bronze", cloth="ash", corners=None, knob="domed"), "dscombo-5": dict(cloth="punched", knob="ribbed", numbers=False),
    "dscombo-6": dict(panel="graphite", corners="nickel", cloth="basket"),
}
LAMPS = {"Monarch": "ff2a1a", "RIFT": "2a8cff"}   # else gear_amps' own, or the accent's hue where a lamp can have it
SPEAKERS = {"dscombo-1": (1, 12), "dscombo-2": (1, 10), "dscombo-3": (2, 12), "dscombo-4": (1, 12), "dscombo-5": (1, 15), "dscombo-6": (1, 12)}


def dress(mid, spec, maker):
    """A spec of the old lineup in its dark look"""
    out = {k: spec[k] for k in ("name", "code", "size", "dims", "labels", "style_tags", "caption", "size_name", "vents", "lamp", "brand", "brand_font",
                                "brand_spacing", "panel_h") if k in spec}
    out.update(layout="bottom", front="cloth", piping=None, pos="left", handle="black", numbers=True, ink=BONE, line="e6e4dc", maker=maker)
    if maker == "DARKSUN": out["brand"] = "DARKSUN"
    out.update(LOOKS[maker])
    out.update(OWN.get(mid, {}))
    accent, where = ACCENTS.get(mid, (None, ""))
    out.update(accent=accent, where=where.split())
    if accent and "lines" in out["where"]: out["line"] = accent
    if accent and "piping" in out["where"]: out["piping"] = accent
    out.setdefault("labels", ga.NAM5)
    if "lamp" in out: out["lamp"] = LAMPS.get(maker, accent if accent and accent != "dcdcd8" else out["lamp"])
    return out


RADIUS = {8: 9.6, 10: 12.0, 12: 14.4, 15: 18.2}   # a speaker's, by its size in inches
BETWEEN = 3.5       # cm between two speakers
MARGIN = 4.6        # ... and from the outer ones to the edge of the front
BEHIND = 3.2        # how far the speakers are behind the middle of the frame's edge
PORTS, PLATE = 5.6, 6.2     # how much taller a bass cabinet is for its ports, and a tread plate's height


def rows_of(n, w, h): return n if n == 1 or (n == 2 and h > w * 1.2) else n // 2


def block(speakers, w, h):
    """The speakers together, edge to edge: width, height"""
    n, r = speakers[0], RADIUS[speakers[1]]
    rows = rows_of(n, w, h)
    cols = n // rows
    return cols * 2 * r + (cols - 1) * BETWEEN, rows * 2 * r + (rows - 1) * BETWEEN


def frame_of(h): return 2.7 if h > 50 else 2.3


def fit_cab(s, least=0.0):
    """A cabinet as large as its speakers need, the same margin round them on every side (owner, 2026-12-23: some had "a
    lot of wasted space between the edge of a speaker and the top of the cab or the side of it"); `least` its least
    width, a head's that stands on it. A plain 4x12 keeps its size: the usual one's margins are even as it is."""
    w, d, h = s["dims"]
    if s["speakers"] == (4, 12) and not s.get("plate"): return
    bw, bh = block(s["speakers"], w, h)
    fr = frame_of(bh + 2 * MARGIN + 5)
    margin = max(MARGIN, (least - 2 * fr - bw) / 2)
    s["dims"] = (bw + 2 * margin + 2 * fr, d, bh + 2 * margin + 2 * fr + (PORTS if s.get("vents") else 0) + (2 * PLATE if s.get("plate") else 0))


def fit_combo(s):
    """... and a combo: as high as its speakers need under the panel, and as wide, but for a single speaker, beside which
    the panel's five knobs need some room"""
    w, d, h = s["size"]
    single = s["speakers"][0] == 1
    margin = 5.0 if single else 4.0
    bw, bh = block(s["speakers"], w - 4, h - 13)
    least = 48 if s["speakers"][1] > 10 else 41
    grille, panel = bh + 2 * margin + .7, s.get("panel_h", 8.2) + .3
    s["size"] = (max(bw + 2 * margin + 4, least), d, max(grille + panel, grille / .76 if grille / .76 * .24 < panel else 0) + 4)


def specs():
    """Every image: {id: (kind, spec)}"""
    out = {}
    for mid, s in ra.MODELS.items(): out[mid] = ("head", dict(dress(mid, s, "DARKSUN"), px=1600))
    heads = ga.specs("heads")
    for mid, s in heads.items(): out[mid] = ("head", dict(dress(mid, s, s["maker"]), px=1500))
    for mid, s in rg.COMBOS.items(): out[mid] = ("combo", dict(dress(mid, s, "DARKSUN"), px=1300, speakers=SPEAKERS[mid]))
    for mid, s in ga.specs("combos").items():
        d = re.search(r"-(\d)(\d\d)$", s["code"])
        out[mid] = ("combo", dict(dress(mid, s, s["maker"]), px=1300, speakers=(int(d[1]), int(d[2]))))
    cabs = ga.specs("cabs")
    for mid, s in cabs.items():
        n, inch = s["size_name"].split("x")
        out[mid] = ("cab", dict(dress(mid, s, s["maker"]), px=900, speakers=(int(n), int(inch))))
        fit_cab(out[mid][1])
    cab_ids = list(cabs)   # by size; STACKS counts in gear_amps.CABS' own order
    of = {id(s): m for m, s in cabs.items()}
    for i, s in enumerate(ga.STACKS):
        h, c = f"head-{s['head'] + 1}", of[id(ga.CABS[s["cab"]])]
        cab = dict(out[c][1])
        if cab["speakers"][0] == 1: cab["speakers"] = (2, 12)      # (a head is too wide for one speaker's cabinet)
        fit_cab(cab, out[h][1]["size"][0] + 1.5)
        out[f"hstack-{i + 1}"] = ("stack", dict(out[h][1], px=1100, cab=cab, caption=s["caption"]))
    assert len(cab_ids) == len(ga.CABS)
    for mid, s in rg.STACKS.items():
        i = int(mid[-1]) - 1
        base = ("darksun-3", "darksun-4", "darksun-5", "darksun-2", "darksun-6", "darksun-3")[i]
        head = dict(out[base][1])
        head.update({k: s["head"][k] for k in ("name", "code", "size", "labels")})
        if mid in ACCENTS:
            head.update(accent=ACCENTS[mid][0], where=ACCENTS[mid][1].split(), line=ACCENTS[mid][0], lamp=ACCENTS[mid][0])
        if i == 5: head["size"] = (64, *head["size"][1:])      # (no wider than its 8x10)
        size = s["cab"]["size"]
        cab = dress(f"{mid}-cab", dict(brand="DARKSUN", dims=size, vents=s["cab"].get("bass")), "DARKSUN")
        cab.update({k: head[k] for k in ("skin", "corners", "cloth") if k in head}, speakers=((8, 10) if i == 5 else (2, 12) if i == 3 else (4, 12)))
        if i == 5: cab.update(cloth="punched")
        fit_cab(cab, head["size"][0] + 1.5)
        out[mid] = ("stack", dict(head, px=1100, cab=cab, caption=s["caption"]))
    for kind, s in out.values():
        if kind == "combo": fit_combo(s)
    return out


# ---- putting one together --------------------------------------------------------------------------------------------


class Gear(gs.Bench):
    def __init__(self, spec, tex, cache):
        super().__init__(tex, cache)
        self.m.bone = ra.principled("bone", hx("cdc9bd"), roughness=.32, coat=.3)
        self.dy = 0.0

    def skin(self, name, tile=1.0):
        t, col, size, bump, rough, depth, coat = SKINS[name]
        return gs.vinyl(self.tex, col, size * tile, bump, t, rough, depth, coat)

    def cloth(self, name, open_=None):
        t, tile, o, holes, metal = CLOTHS[name]
        return gs.cloth_material(self.tex, t, tile, o if open_ is None else open_, holes, .0 if metal else .12, metal)

    def metal(self, name): return getattr(self.m, name)

    def trim(self, v):
        """A piping's material: a metal's name or a colour"""
        if hasattr(self.m, v): return self.metal(v)
        return ra.principled("piping", hx(v), roughness=.42, coat=.2)

    def panel_mat(self, name):
        if PANELS[name] is None: return ra.principled("panel", hx("08080a"), metallic=.5, roughness=.42)
        c, rough = PANELS[name]
        return gs.brushed(self.tex, c, rough, vary=.10)

    def badge(self, s, x, y, z, wmax, hmax, align="LEFT"):
        """The maker's name, as large as the room allows: a moulded script or letters, or an engraved plate"""
        m, brand = self.m, s["brand"]
        if brand == "DARKSUN":
            # an eclipse: a ring, brighter at the upper right, beside the name
            r = min(hmax * .5, wmax * .1)
            font, sp = self.bold, 1.45
            size = r * 1.35
            face = m.steel
            t = ra.text("DARKSUN", font, size, 0, y - .22, z, face, align="LEFT", extrude=.16, bevel=.03, spacing=sp, name="badge")
            w = ra.text_width(t)
            total = 2 * r + r * .7 + w
            x0 = x if align == "LEFT" else x - total / 2
            t.location.x = x0 + 2 * r + r * .7
            gs.lathe("badge_ring", [(r, 0), (r, .3), (r * .95, .42), (r * .8, .42), (r * .75, .3), (r * .75, 0)], x0 + r, y, z, face, n=96, cap1=False)
            return total
        font, sp = gc.font(self.cache, s["brand_font"]), s.get("brand_spacing", 1.0)
        if s["badge"] == "plate":
            h = min(hmax, 4.4)
            t = ra.text(brand, font, h * .68, 0, y - .05, z, m.bone, extrude=.05, bevel=.02, spacing=min(sp, 1.15), name="badge")
            w = ra.text_width(t)
            k = min(1, (wmax - 3.4) / w)
            t.data.size *= k
            pw = w * k + 3.4
            cx = x if align == "CENTER" else x + pw / 2
            t.location.x = cx
            gs.plate("badge_plate", pw, h, .35, y + .25, y, cx, z, gs.brushed(self.tex, "8a8d93", .26), .07)
            gs.plate("badge_field", pw - .5, h - .5, .2, y + .01, y - .012, cx, z, m.satin, .004)
            for q in (-1, 1): gs.screw(cx + q * (pw / 2 - .8), y - .012, z, .28, m, .5 * q)
            return pw
        face, edge = (getattr(m, v) for v in BADGES[s["badge"]])
        size = hmax * 1.25
        a, b = gs.script_badge(brand, font, size, 0, y, z, face, edge, grow=.05, spacing=sp, extrude=.17, round_=.05)
        w = ra.text_width(b)
        h = b.dimensions.y or 1
        k = min(1, wmax / w, hmax / h)
        for t in (a, b):
            t.data.size *= k
            t.location.x = x if align == "LEFT" else x - w * k / 2
        # by its ink's middle, not its line's
        bpy.context.view_layer.update()
        mid = sum(v[1] for v in b.bound_box) / 8
        for t in (a, b): t.location.z = z - mid
        return w * k

    def panel(self, s, ow, cz, ph, face, floor, brand=False):
        """The control panel: the name, the inputs, five knobs, the lamp and its switches"""
        m = self.m
        gs.plate("panel", ow - .12, ph, .12, floor, face, 0, cz, self.panel_mat(s["panel"]), .07)
        ink = ra.principled("ink", hx(s["ink"]), roughness=.5)
        accent = ra.principled("accent", hx(s["accent"]), roughness=.42) if s["accent"] else ink
        small = accent if "text" in s["where"] else ink
        k = min(1.0, max(.70, ow / 69.4))
        ls = k ** .6
        zc = cz - min(.8, ph * .09)
        lz = min(zc + 3.85 * (.5 + .5 * k) * min(1, ph / 8.6), cz + ph / 2 - .72)
        x = -ow / 2 + 1.9 * k
        if brand:   # a low head: its maker's name on the panel
            x += self.badge(s, x, face, zc, 11.5, 2.3) + 2.2
        elif ow >= 49:
            t = ra.text(s["name"], self.bold, 1.25 * ls, x, face - .004, zc + .55, ink, align="LEFT", spacing=1.04)
            room = 10.6 * k
            if ra.text_width(t) > room: t.data.size *= room / ra.text_width(t)
            ra.text(s["code"], self.label, .62 * ls, x, face - .004, zc - .7, small, align="LEFT", spacing=1.1)
            x += min(room, ra.text_width(t)) + 2.6 * k
        two = ow >= 62 and not brand
        jacks = [x + .3, x + 3.3 * k + .3] if two else [x + .5]
        for jx in jacks: gs.jack(jx, face, zc, m, m.nickel)
        ra.text("INPUTS" if two else "INPUT", self.label, .8 * ls, sum(jacks) / len(jacks), face - .004, lz, ink, spacing=1.08)
        if ow >= 49: xs = (ow / 2 - 9.6 * k, ow / 2 - 6.1 * k, ow / 2 - 2.75 * k)
        else: xs = (ow / 2 - 5.7 * k, ow / 2 - 2.5 * k)
        x0, x1 = jacks[-1] + 4.9 * k, xs[0] - 5.4 * k
        step = (x1 - x0) / 4
        r = min(1.75, step * .27, ph * .2)
        self.controls(s, x0, x1, face, zc, r, s["knob"], ink, label_size=min(.92 * ls, step * .155), numbers=s["numbers"] and step > 5.9,
                      label_z=lz, line=s["line"], mark_r=.45)
        self.power(s, xs, face, zc, ink, lz, lamp_r=.72 * ls, size=.66 * ls)

    def strip(self, s, w, z, y, h=.34):
        if s["accent"] and "strip" in s["where"]:
            gs.plate("strip", w, h, .1, y + .6, y, 0, z, ra.principled("strip", hx(s["accent"]), roughness=.3, coat=.6), .08)

    def fittings(self, s, W, D, H, z0, op, handle=True, feet=True):
        m = self.m
        if s["corners"]: gs.corner_caps(W, D, H, z0, self.metal(s["corners"]), m, op, reach=min(2.2, H * .09), rad=min(3.1, H * .125))
        if handle: gs.strap_handle(z0 + H, min(21, W * .36), m, gs.vinyl(self.tex, "070707", 7.0, .4), self.metal(s["handle"]))
        if feet:
            for sx in (-1, 1): gs.foot(sx * (W / 2 - 6), -D / 2 + 4.5, z0, m)

    def head_box(self, s, z0):
        W, D, H = s["size"]
        F, m = -D / 2, self.m
        low = H < 18
        fr = 1.6 if low else 2.3
        _, op = gs.shell(W, D, H, z0, fr, 3.4, self.skin(s["skin"]))
        ow, oh, ozc, floor = op
        top, bot = ozc + oh / 2, ozc - oh / 2
        face = F + 1.05
        if low:
            self.panel(s, ow, ozc, oh - .1, face, floor, brand=True)
            if s["accent"]: self.strip(dict(s, where=["strip"]), ow - .2, bot + .35, face - .12)
            self.fittings(s, W, D, H, z0, op, handle=False)
            return
        ph = min(s.get("panel_h", 8.2) + .7, oh * .47)
        gh = oh - ph - .7
        above = s["layout"] == "bottom"
        pz = bot + ph / 2 + .05 if above else top - ph / 2 - .05
        gz = top - gh / 2 - .1 if above else bot + gh / 2 + .1
        self.panel(s, ow, pz, ph, face, floor)
        self.strip(s, ow - .2, pz + (ph / 2 + .28) * (1 if above else -1), face - .1)
        centre = s["pos"] == "center"
        front, by = s["front"], F + 1.55
        if front == "cloth":
            inset = 1.3 if s["piping"] else .5
            gs.baffle(ow - inset, gh - inset + .1, gz, F + 2.7, self.cloth(s["cloth"], .02), m)
            if CLOTHS[s["cloth"]][4]: gs.plate("behind", ow, gh, .1, floor, floor - .05, 0, gz, m.hole)
            if s["piping"]: gs.tube_rect("piping", ow - .75, gh - .6, .55, F + 1.65, gz, .3, self.trim(s["piping"]))
        elif front == "vents":
            gs.plate("vent_back", ow - .2, gh, .1, floor, floor - .2, 0, gz, m.hole)
            n = max(5, int(gh / 1.55))
            for i in range(n):
                sl = gs.plate("slat", ow - .2, .95, .2, F + 2.6, F + 1.3, 0, gz + (i - (n - 1) / 2) * gh / n, m.gunmetal, .18)
            by = F + 1.25
        else:
            sheet = gs.brushed(self.tex, "323231", .32, vary=.12) if front == "steel" else ra.principled("tread", (.105, .106, .11), metallic=1.0, roughness=.27)
            vh = min(3.2, gh * .24)       # a slotted vent along the top
            vz = gz + gh / 2 - vh / 2
            sz, sh = gz - vh / 2 - .1, gh - vh - .2
            gs.plate("vent_back", ow - .2, vh, .1, floor, floor - .2, 0, vz, m.hole)
            n = int(ow / 1.5)
            for i in range(n): gs.plate("vent_bar", .62, vh, .1, floor - .1, F + 1.2, (i - (n - 1) / 2) * ow / n, vz, m.satin, .12)
            gs.plate("sheet", ow - .12, sh, .12, floor, F + 1.0, 0, sz, sheet, .08)
            if front == "tread": gs.lozenges(ow - .3, sh - .2, 0, sz, F + 1.0, sheet, clear=(26, min(sh, 5)))
            else:
                for sx in (-1, 1):
                    for q in (-1, 1): gs.screw(sx * (ow / 2 - 1.5), F + 1.0, sz + q * (sh / 2 - 1.2), .42, m, .4 + sx * q, m.nickel)
            gz, gh, centre, by = sz, sh, True, F + .95
        wide = min(ow * .36, 25)
        self.badge(s, 0 if centre else -ow / 2 + 2.6, by, gz, wide, min(gh * .5, 5.6), "CENTER" if centre else "LEFT")
        self.fittings(s, W, D, H, z0, op)

    def speaker_tone(self, s):
        """Behind cloth the speakers are pale, or they'd not show; behind a steel grille, seen as they are, black"""
        if CLOTHS[s["cloth"]][4]:
            for mat, v in ((self.m.cone, .022), (self.m.gasket, .04)): ra.bsdf(mat).inputs["Base Color"].default_value = (v, v, v, 1)

    def speakers(self, s, ow, oh, ozc):
        """Where a cabinet's speakers go: (x, z, radius)..."""
        n, inch = s["speakers"]
        r = RADIUS[inch]
        rows = rows_of(n, ow, oh)
        cols = n // rows
        r = min(r, ow / cols / 2 * .965, oh / rows / 2 * .965)
        px = max(min(ow / cols, 2 * r + BETWEEN), 2 * r + .5)
        pz = max(min(oh / rows, 2 * r + BETWEEN), 2 * r + .5)
        # (the camera stands over the gear, so what's behind the cloth shows higher against the frame than it is: lower by that)
        top, size = getattr(self, "seen", (ozc, 1e9))
        down = lambda z: BEHIND * (top + .42 * size - z) / (4.6 * size)
        zs = [ozc + (j - (rows - 1) / 2) * pz for j in range(rows)]
        return [((i - (cols - 1) / 2) * px, z - down(z), r) for i in range(cols) for z in zs]

    def cab_box(self, s, z0, slant=False, W=None):
        w, D, H = s["dims"]
        W, F, m = W or w, -D / 2, self.m
        fr = frame_of(H - (PORTS if s.get("vents") else 0))
        fb = fr + PORTS if s.get("vents") else fr
        side = 40 if slant else 12
        self.speaker_tone(s)
        _, op = gs.shell(W, D, H, z0, fr, 13.0, self.skin(s["skin"]), side=side, frame_bottom=fb)
        ow, oh, ozc, _ = op
        inset = 1.4 if s["piping"] else .6
        gs.baffle(ow - inset, oh - inset, ozc, F + (2.4 if s["piping"] else 2.0), self.cloth(s["cloth"]), m, side=side, speakers=self.speakers(s, ow, oh, ozc))
        if s["piping"]: gs.tube_rect("piping", ow - .7, oh - .7, .6, F + 1.35, ozc, .32, self.trim(s["piping"]), side=side)
        if fb > fr:   # a bass cabinet's ports
            pw, ph, pz = (ow - 4) / 2 - 1.5, 3.1, z0 + fb / 2 - .1
            for sx in (-1, 1):
                cx = sx * (pw / 2 + 1.5)
                gs.plate("port", pw, ph, .9, F + .4, F - .012, cx, pz, m.hole, .01)
                gs.tube_rect("port_rim", pw, ph, .9, F, pz, .2, m.gunmetal, cx=cx)
        if s.get("plate"):   # tread plate along the top and the bottom
            t = ra.principled("tread", (.105, .106, .11), metallic=1.0, roughness=.27)
            for z in (ozc + oh / 2 - PLATE / 2, ozc - oh / 2 + PLATE / 2):
                gs.plate("sheet", ow - .2, PLATE - .2, .2, F + 2, F + .7, 0, z, t, .08)
                gs.lozenges(ow - .6, PLATE - .4, 0, z, F + .7, t, clear=(26, 5) if z > ozc else None)
        hmax = min(6.4, H * .085) * (1.15 if s["badge"] != "plate" else .72)
        top = ozc + oh / 2
        small = s["size_name"] in ("1x10", "1x12", "2x10") if "size_name" in s else False
        if s.get("plate"): x, z, al = 0, top - PLATE / 2, "CENTER"
        elif s["pos"] == "center" or H > 90: x, z, al = 0, top - hmax * .5 - 2.6, "CENTER"
        elif small: x, z, al = -ow / 2 + 2.6, top - hmax * .5 - 2.4, "LEFT"
        elif s["maker"] in ("Monarch", "Harlan", "HALVERN", "MORTIS"): x, z, al = 0, top - hmax * .5 - 3.2, "CENTER"
        else: x, z, al = -ow / 2 + 3.2, top - hmax * .5 - 3.0, "LEFT"
        self.badge(s, x, F + (.62 if s.get("plate") else 1.1 if s["piping"] else .75), z, min(ow * .42, 26), hmax, al)
        if s["corners"]: gs.corner_caps(W, D, H, z0, self.metal(s["corners"]), m, op, reach=min(2.4, H * .05), rad=min(3.5, H * .07))
        if slant: gs.slant(z0 + H * .5, math.tan(math.radians(11)), D)
        if s["dims"][2] < 58 and s["speakers"] != (1, 15) and not slant and not getattr(self, "stacked", False):
            gs.strap_handle(z0 + H, 19, m, gs.vinyl(self.tex, "070707", 7.0, .4), self.metal(s["handle"]))
        return op

    def casters(self, W, D, z0):
        for sx in (-1, 1):
            x, y, m = sx * (W / 2 - 7.5), -D / 2 + 6, self.m
            bpy.ops.mesh.primitive_cylinder_add(radius=2.3, depth=1.9, vertices=64, location=(x, y, 2.3), rotation=(0, math.pi / 2, 0))
            w = ra.named("wheel", m.rubber)
            bv = w.modifiers.new("b", "BEVEL")
            bv.width, bv.segments, bv.limit_method = .4, 4, "ANGLE"
            bpy.ops.object.shade_auto_smooth(angle=math.radians(40))
            for q in (-1, 1): gs.plate("fork", .3, 3.4, .1, y + 1.4, y - 1.6, x + q * 1.25, z0 - 1.6, m.gunmetal, .05)
            gs.plate("fork_top", 4.6, .4, .1, y + 2.4, y - 2.4, x, z0 - .15, m.gunmetal, .05)

    def combo_box(self, s, z0):
        W, D, H = s["size"]
        F, m = -D / 2, self.m
        self.speaker_tone(s)
        _, op = gs.shell(W, D, H, z0, 2.0, 13.0, self.skin(s["skin"]))
        ow, oh, ozc, floor = op
        top, bot = ozc + oh / 2, ozc - oh / 2
        ph = min(s.get("panel_h", 8.2) + .3, oh * .24)
        face = F + 1.2
        self.panel(s, ow, top - ph / 2 - .05, ph, face, floor)
        self.strip(s, ow - .2, top - ph - .3, face - .1)
        gh = oh - ph - .7
        gz = bot + gh / 2 + .05
        inset = 1.5 if s["piping"] else .6
        gs.baffle(ow - inset, gh - inset + .1, gz, F + 2.9, self.cloth(s["cloth"]), m, speakers=self.speakers(s, ow, gh, gz))
        if s["piping"]: gs.tube_rect("trim", ow - .8, gh - .7, .5, F + 1.95, gz, .31, self.trim(s["piping"]))
        hmax = min(5.6, gh * .15)
        centre = s["pos"] == "center"
        self.badge(s, 0 if centre else -ow / 2 + 3.0, F + 1.75, gz + gh / 2 - hmax / 2 - 2.6, min(ow * .4, 25), hmax * (.72 if s["badge"] == "plate" else 1), "CENTER" if centre else "LEFT")
        self.fittings(s, W, D, H, z0, op)


def build(kind, s, tex, cache):
    b = Gear(s, tex, cache)
    if kind == "head": b.head_box(s, 1.4)
    elif kind == "combo":
        W, D, H = s["size"]
        b.seen = (H + 8, max(W, H + 8))
        b.combo_box(s, 1.4)
    elif kind == "cab":
        W, D, H = s["dims"]
        rolls = H >= 60 and not s.get("slant") and s["corners"] == "nickel" or H > 90
        z0 = 5.2 if rolls else 1.6
        high = z0 + H + (6 if H < 58 else 0)
        b.seen = (high, max(W, high))
        b.cab_box(s, z0, s.get("slant", False))
        if rolls: b.casters(W, D, z0)
        else:
            for sx in (-1, 1): gs.foot(sx * (W / 2 - 7), -D / 2 + 5, z0, b.m, 2.0, 1.7)
        return b.scene, None
    else:
        c, (HW, HD, HH) = s["cab"], s["size"]
        W, D, H = c["dims"]
        W = max(W, HW + 1.5)
        b.stacked = True
        z0 = 5.2
        b.seen = (z0 + H + HH + 7, max(W, z0 + H + HH + 7))
        b.cab_box(c, z0, W=W)
        b.casters(W, D, z0)
        before = set(b.scene.objects)
        b.head_box(s, z0 + H + 1.5)
        dy = -1.0 if HD < D else 0.0     # its front near the cabinet's: flush but for a centimetre
        dy = (-D / 2 + 3.5) - (-HD / 2)
        for ob in set(b.scene.objects) - before: ob.location.y += dy
        h = b.head
        h.knob_centres = [(x, y + dy, z) for x, y, z in h.knob_centres]
        (sx, sy, sz), sr = h.switch
        (lx, ly, lz), lr = h.lamp_centre
        h.switch, h.lamp_centre = ((sx, sy + dy, sz), sr), ((lx, ly + dy, lz), lr)
        h.face_y += dy
    return b.scene, b.head


# ---- rendering, installing -------------------------------------------------------------------------------------------


def render_cab(mid, s, args, tex, cache, out):
    """A cabinet: one pass, cropped"""
    import render_lineup as rl
    from PIL import Image
    scene, _ = build("cab", s, tex, cache)
    ra.WIDTH_PX = s["px"]
    gs.studio(scene, None, 0, 0, None)
    rl.setup_render(scene, args, 16)
    png = os.path.join(out, f"{mid}.png")
    ra.render(scene, png)
    a = np.asarray(Image.open(png)).astype(np.float32)
    a /= 65535.0 if a.max() > 255 else 255.0
    ys, xs = np.nonzero(a[..., 3] > 0.002)
    a = a[max(0, ys.min() - 4):ys.max() + 5, max(0, xs.min() - 4):xs.max() + 5]
    Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA").save(os.path.join(out, f"{mid}.webp"), "WEBP", quality=94, method=6, exact=True)


def shown(mid, out):
    """What the plugin draws: the render, its pointers at a few settings, the lamp lit"""
    from PIL import Image
    im = Image.open(os.path.join(out, f"{mid}.webp")).convert("RGBA")
    face = os.path.join(out, f"{mid}.json")
    if not os.path.exists(face): return im
    with open(face) as f: info = json.load(f)
    on = Image.open(os.path.join(out, f"{mid}-on.webp")).convert("RGBA")
    x, y, w, h = info["on"]
    on = on.resize((max(1, round(w * im.width)), max(1, round(h * im.height))), Image.LANCZOS)
    im.alpha_composite(on, (round(x * im.width), round(y * im.height)))
    ptr = Image.open(os.path.join(out, f"{mid}-pointer.webp")).convert("RGBA")
    size = round(2 * info["pointer"]["half"] * im.width)
    ptr = ptr.resize((size * 2, size * 2), Image.LANCZOS)
    for (_, fx, fy, _), v in zip(info["knobs"], (.62, .5, .42, .66, .35)):
        im.alpha_composite(ptr.rotate(135 - 270 * v, Image.BICUBIC).resize((size, size), Image.LANCZOS),
                           (round(fx * im.width - size / 2), round(fy * im.height - size / 2)))
    return im


def sheet(ids, out, path, per_row=6, cell=(420, 300)):
    from PIL import Image, ImageDraw
    c = Image.new("RGBA", (per_row * cell[0], (len(ids) + per_row - 1) // per_row * cell[1]), (12, 12, 14, 255))
    d = ImageDraw.Draw(c)
    for i, mid in enumerate(ids):
        im = shown(mid, out)
        im.thumbnail((cell[0] - 16, cell[1] - 28), Image.LANCZOS)
        x, y = i % per_row * cell[0], i // per_row * cell[1]
        c.alpha_composite(im, (x + (cell[0] - im.width) // 2, y + (cell[1] - 20 - im.height) // 2))
        d.text((x + 8, y + cell[1] - 16), mid, fill=(120, 122, 128, 255))
    c.convert("RGB").save(path, quality=92)
    print("sheet", path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("action", choices=["render", "install", "sheet"])
    ap.add_argument("out")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--samples", type=int, default=32)
    ap.add_argument("--threads", type=int, default=0)
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--skip-done", action="store_true")
    ap.add_argument("--shard", default="0/1", help="K/N: every Nth from the Kth, to run N at once")
    args = ap.parse_args()
    out = args.out = os.path.abspath(args.out)
    cache = os.path.join(out, "cache")
    os.makedirs(cache, exist_ok=True)
    every = specs()
    ids = [m for m in every if not args.only or m in args.only]
    done = lambda m: os.path.exists(os.path.join(out, f"{m}.webp" if every[m][0] == "cab" else f"{m}.json"))
    if args.action == "sheet":
        for kind, cell, n in (("head", (420, 230), 6), ("combo", (400, 390), 7), ("cab", (330, 400), 8), ("stack", (330, 480), 8)):
            some = [m for m in ids if every[m][0] == kind and done(m)]
            if some: sheet(some, out, os.path.join(out, f"sheet-{kind}.jpg"), min(n, len(some)), cell)
        return
    if args.action == "install":
        sys.exit("gear_lineup.py: history; gear_space.py makes and installs the plugin's amps and cabinets (2026-12-23)")
        import render_lineup as rl
        infos = []
        for m in ids:
            if not done(m):
                print("not rendered:", m)
                continue
            rl.install_from_out(m, "cabs" if every[m][0] == "cab" else "amps", out)
            if every[m][0] != "cab":
                with open(os.path.join(out, f"{m}.json")) as f: infos.append(json.load(f))
        ra.write_faces(infos)
        rl.write_maker_table()
        return
    tex = gs.make_textures(cache)
    ra.studio, ra.lamp_material = gs.studio, gs.lamp_material
    plain = ra.render

    def with_threads(scene, path):
        if args.threads: scene.render.threads_mode, scene.render.threads = "FIXED", args.threads
        plain(scene, path)
    ra.render = with_threads
    k, n = map(int, args.shard.split("/"))
    for m in ids[k::n]:
        if args.skip_done and done(m): continue
        kind, s = every[m]
        if kind == "cab": render_cab(m, s, args, tex, cache, out)
        else:
            ra.WIDTH_PX = s["px"]
            base, on, ptr, face = ra.render_model(m, s, args, tex, cache, lambda s_, t, c, kind=kind: build(kind, s_, t, c))
            ra.finish(m, s, base, on, ptr, face, out, False, "amp")
        for f in (f"{m}.png", f"{m}-on-full.png", f"{m}-pointer-full.png"):
            if os.path.exists(os.path.join(out, f)): os.remove(os.path.join(out, f))
        print("rendered", m, flush=True)


if __name__ == "__main__":
    main()
