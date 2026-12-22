# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The amps of the real-gear lineup (owner, 2026-12-09): heads, combos, speaker cabinets and half stacks by invented
makers, each inspired by a real one's look (none of their names, logos or signature details are used). Heads and
combos are render_amp.py's builder with a maker's covering, cloth, panel and badge; cabinets are built here; a half
stack is a head on one of its maker's cabinets.

Ids, never reordered or renumbered (stored in settings; add new ones at the end): head-<n>, combo-<n>, hstack-<n>, and
the cabinets r<size>-<n> (r4x12-1...), numbered per size.
"""
import math

import bpy
from mathutils import Vector

import render_amp as ra
import gear_common as gc

hex_rgb = ra.hex_rgb
NAM5 = ("GAIN", "BASS", "MIDDLE", "TREBLE", "VOLUME")
HG5 = ("GAIN", "BASS", "MIDDLE", "TREBLE", "MASTER")
METAL5 = ("PRE", "LOW", "MID", "HIGH", "POST")
BASS5 = ("GAIN", "LOW", "MID", "HIGH", "MASTER")
WHITE, CREAM = (1.0, 1.0, 1.0), (0.95, 0.95, 0.95)

# ---- the makers' looks ----------------------------------------------------------------------------------------------

MAKERS = {
    # British plexi and 800-series stacks: black levant, a gold panel along the top, a white script badge
    "Monarch": dict(brand="Monarch", brand_font="Satisfy-Regular.ttf", badge="#f4f4f0", badge_scale=1.9,
                    layout="combo", panel="gold", ink="141210", piping="e8e8e8", corners="black", knob="capped",
                    scale="numbers", grille_tex="grille-salt-pepper", grille_tint=(0.75, 0.75, 0.75),
                    lamp="ff2a1a"),
    # the British orange amps: orange vinyl, beige basket cloth in a white frame, a white panel along the top
    "Saffron": dict(brand="SAFFRON", brand_font="Righteous-Regular.ttf", badge="#1c140c", badge_scale=1.4,
                    badge_pos="center", layout="combo", panel="#ece6d6", ink="141210", piping="f4f4f0",
                    piping_metal=0.0, piping_r=0.35, corners="none", knob="line", line="f0f0f0", scale="dots",
                    tolex_tex="tolex-orange", tolex_tint=WHITE, grille_tex="grille-beige-basket",
                    grille_tint=(13.0, 11.2, 8.4), lamp="ff2a1a"),
    # the American high-gain heads that started a guitarist's sound: black, a wide black panel, block letters
    "TALON": dict(brand="TALON", brand_font="MetalMania-Regular.ttf", badge="chrome", badge_scale=1.6,
                  panel="black", ink="e8e8e8", accent="e0201a", piping=None, corners="black", knob="line",
                  line="f0f0f0", scale="dots", tolex_tex="tolex-bronco-black", tolex_tint=(0.35, 0.35, 0.35),
                  grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), lamp="ff2a1a"),
    # the guitar hero's own amp maker: black, white lettering
    "RIFT": dict(brand="RIFT", brand_font="BebasNeue-Regular.ttf", badge="#f4f4f4", badge_scale=1.7,
                 panel="black", ink="e8e8e8", piping="d8d8d8", corners="black", knob="line", line="f0f0f0",
                 scale="numbers", tolex_tex="tolex-bronco-black", tolex_tint=(0.35, 0.35, 0.35),
                 grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), lamp="2a8cff"),
    # the Californian high-gain maker: a diamond plate front, chrome corners
    "IRONCLAD": dict(brand="IRONCLAD", brand_font="BlackOpsOne-Regular.ttf", badge="chrome", badge_scale=1.1,
                     badge_pos="center", panel="black", ink="e8e8e8", piping=None, corners="chrome", knob="capped",
                     scale="dots", tolex_tex="tolex-bronco-black", tolex_tint=(0.35, 0.35, 0.35), front="plate",
                     lamp="ff2a1a"),
    # the German high-gain makers
    "STAHL": dict(brand="STAHL", brand_font="Oswald-VF.ttf", badge="chrome", badge_scale=1.3, brand_spacing=1.5,
                  panel="aluminium", ink="141414", piping="c8c8c8", corners="chrome", knob="chrome", scale="dots",
                  tolex_tex="tolex-bronco-black", tolex_tint=(0.35, 0.35, 0.35), grille_tex="grille-black-jute",
                  grille_tint=(0.8, 0.8, 0.8), lamp="2a8cff"),
    "FALKE": dict(brand="FALKE", brand_font="Cinzel-VF.ttf", badge="chrome", badge_scale=1.3, brand_spacing=1.35,
                  badge_pos="center", panel="black", ink="d8d8d8", accent="2a8cff", piping=None, corners="black",
                  knob="chrome", scale="dots", grille_tex="grille-black-silver-stripe", grille_tint=(0.8, 0.8, 0.8),
                  lamp="2a8cff"),
    # a chrome-faced Californian classic
    "AURUM": dict(brand="AURUM", brand_font="BebasNeue-Regular.ttf", badge="chrome", badge_scale=1.5,
                  brand_spacing=1.4, panel="chrome", ink="101010", piping="b8b8b8", corners="chrome", knob="line",
                  line="f0f0f0", scale="numbers", grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8),
                  lamp="ff2a1a"),
    # the Californian boutique with the snakeskin options: gold lettering, metal
    "WOLFRAM": dict(brand="WOLFRAM", brand_font="Cinzel-VF.ttf", badge="gold", badge_scale=1.2, brand_spacing=1.3,
                    panel="black", ink="e8d8a8", accent="e8c26a", piping="c8a560", corners="black", knob="capped",
                    scale="dots", tolex_tex="tolex-croc-black", tolex_tint=(0.5, 0.5, 0.5),
                    grille_tex="grille-black-mesh", grille_tint=(0.9, 0.9, 0.9), lamp="2a8cff"),
    # the modern British-voiced boutique: salt and pepper, a script badge
    "Harlan": dict(brand="Harlan", brand_font="KaushanScript-Regular.ttf", badge="#f4f4f0", badge_scale=1.5,
                   panel="black", ink="e8e8e8", piping="e8e8e8", corners="black", knob="line", line="f0f0f0",
                   scale="numbers", grille_tex="grille-salt-pepper", grille_tint=(0.7, 0.7, 0.7), lamp="ff2a1a"),
    # the American metal maker on carpet
    "RAMPART": dict(brand="RAMPART", brand_font="BlackOpsOne-Regular.ttf", badge="#c41a1a", badge_scale=1.2,
                    panel="black", ink="e8e8e8", accent="e0201a", piping="b01812", corners="black", knob="line",
                    line="e8251c", scale="dots", tolex_tex="carpet-black", tolex_tint=(0.6, 0.6, 0.6),
                    tolex_tile=14.0, grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), lamp="ff2a1a"),
    # the British high-power heads with the big panel
    "HAWKMOOR": dict(brand="HAWKMOOR", brand_font="Cinzel-VF.ttf", badge="#f2ece0", badge_scale=1.1,
                     brand_spacing=1.3, badge_pos="center", panel="#e6e0d0", ink="141210", piping="f2ece0",
                     piping_metal=0.0, corners="black", knob="line", line="f0f0f0", scale="numbers",
                     grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), lamp="ff2a1a"),
    # the overdrive specials of legend, hand built: snakeskin, wheat cloth, chicken heads
    "Oberon": dict(brand="Oberon", brand_font="GreatVibes-Regular.ttf", badge="gold", badge_scale=2.0,
                   panel="aluminium", ink="141414", piping="c8a560", corners="none", knob="chicken", scale="numbers",
                   tolex_tex="tolex-snakeskin", tolex_tint=(0.6, 0.6, 0.6), grille_tex="grille-wheat",
                   grille_tint=(0.95, 0.95, 0.95), lamp="ffa21a"),
    # the Californian clean boutique: silver sparkle, a silver panel
    "GRANITE": dict(brand="GRANITE", brand_font="Oswald-VF.ttf", badge="chrome", badge_scale=1.2, brand_spacing=1.5,
                    panel="aluminium", ink="141414", piping="d8d8d8", corners="chrome", knob="chrome",
                    scale="numbers", grille_tex="grille-silver-sparkle", grille_tint=(0.9, 0.9, 0.9),
                    lamp="ff2a1a"),
    # the big American maker: tweed, brown, blonde, black, silver
    "Ventura": dict(brand="Ventura", brand_font="Yellowtail-Regular.ttf", badge="chrome", badge_scale=1.9,
                    layout="combo", panel="chrome", ink="141414", piping=None, corners="none", knob="chicken",
                    scale="numbers", tolex_tex="tweed", tolex_tint=WHITE, tolex_tile=14.0,
                    grille_tex="grille-tweed-stripe", grille_tint=CREAM, grille_tile=16.0, lamp="ff2a1a"),
    # the British metal maker
    "HALVERN": dict(brand="HALVERN", brand_font="Teko-VF.ttf", badge="chrome", badge_scale=1.8, brand_spacing=1.4,
                    panel="brushed-black", ink="e8e8e8", accent="e0201a", piping="b01812", corners="black",
                    knob="line", line="e8251c", scale="dots", grille_tex="grille-black-jute",
                    grille_tint=(0.8, 0.8, 0.8), lamp="ff2a1a"),
    # the classic American bass maker: blue check, a silver panel, a script badge
    "Bastion": dict(brand="Bastion", brand_font="Lobster-Regular.ttf", badge="chrome", badge_scale=1.7,
                    panel="aluminium", ink="141414", piping="d8d8d8", corners="chrome", knob="line", line="f0f0f0",
                    scale="numbers", tolex_tex="tolex-blue-check", tolex_tint=WHITE,
                    grille_tex="grille-black-silver-stripe", grille_tint=(0.9, 0.9, 0.9), lamp="ff2a1a"),
    # the Californian bass heads in a metal sleeve
    "GALLEON": dict(brand="GALLEON", brand_font="RussoOne-Regular.ttf", badge="chrome", badge_scale=1.1,
                    brand_spacing=1.2, panel="aluminium", ink="141414", piping=None, corners="none", knob="line",
                    line="f0f0f0", scale="dots", tolex_tex="anodized-black", tolex_tint=(0.8, 0.8, 0.8),
                    tolex_tile=40.0, grille_tex="grille-wire-mesh", grille_tint=(0.7, 0.7, 0.7), handle="none",
                    lamp="2aff4a"),
    # the British chime combos: diamond vinyl, fawn cloth, a red-brown panel along the top
    "LYRA": dict(brand="LYRA", brand_font="jost-700", badge="chrome", badge_scale=1.2, brand_spacing=1.4,
                 badge_pos="center", layout="combo", panel="#5a1a14", ink="e8dcc0", piping="c8a560", corners="none",
                 knob="chicken", scale="numbers", tolex_tex="tolex-diamond-black", tolex_tint=(0.45, 0.45, 0.45),
                 grille_tex="grille-diamond-fawn", grille_tint=(1.05, 1.0, 0.95), grille_tile=18.0, lamp="ff2a1a"),
    # the Japanese clean solid-state combo
    "SORA": dict(brand="SORA", brand_font="Orbitron-VF.ttf", badge="chrome", badge_scale=1.2, brand_spacing=1.4,
                 layout="combo", panel="black", ink="e8e8e8", piping=None, corners="chrome", knob="line",
                 line="f0f0f0", scale="dots", grille_tex="grille-black-silver-stripe", grille_tint=(0.9, 0.9, 0.9),
                 lamp="ff2a1a"),
    # practice amps
    "PATRIOT": dict(brand="PATRIOT", brand_font="RussoOne-Regular.ttf", badge="#e8e8e8", badge_scale=1.0,
                    layout="combo", panel="black", ink="e8e8e8", piping=None, corners="black", knob="soft",
                    scale="dots", grille_tex="grille-wire-mesh", grille_tint=(0.6, 0.6, 0.6), grille_tile=10.0,
                    lamp="ff2a1a", knob_style="line"),
    # the Nordic bass boutique (cabinets)
    "ABYSSAL": dict(brand="ABYSSAL", brand_font="Oswald-VF.ttf", badge="#e8e8e8", badge_scale=1.0,
                    brand_spacing=1.5, piping=None, corners="black", tolex_tex="carpet-black",
                    tolex_tint=(0.6, 0.6, 0.6), tolex_tile=14.0, grille_tex="grille-wire-mesh",
                    grille_tint=(0.6, 0.6, 0.6)),
    # the metal makers (owner, 2026-12-10: "more black amplifiers and combos that look heavy metal focused, some
    # with metal faces like chrome plating"): all black, chrome or steel faces
    "HELLFORGE": dict(brand="HELLFORGE", brand_font="PirataOne-Regular.ttf", badge="chrome", badge_scale=1.3,
                      panel="chrome", ink="101010", accent="c41a1a", piping=None, corners="chrome", knob="chrome",
                      scale="dots", tolex_tex="tolex-bronco-black", tolex_tint=(0.3, 0.3, 0.3), front="plate",
                      grille_tex="grille-black-jute", grille_tint=(0.7, 0.7, 0.7), lamp="ff2a1a"),
    "MORTIS": dict(brand="MORTIS", brand_font="UnifrakturMaguntia-Book.ttf", badge="chrome", badge_scale=1.6,
                   panel="black", ink="e0e0e0", accent="c41a1a", piping=None, corners="black", knob="line",
                   line="e8251c", scale="dots", tolex_tex="tolex-bronco-black", tolex_tint=(0.25, 0.25, 0.25),
                   grille_tex="grille-black-mesh", grille_tint=(0.7, 0.7, 0.7), lamp="ff2a1a"),
    "RAVENSCAR": dict(brand="RAVENSCAR", brand_font="NewRocker-Regular.ttf", badge="chrome", badge_scale=1.3,
                      panel="brushed-black", ink="d8dce8", accent="4a7cff", piping="9aa4b8", corners="chrome",
                      knob="chrome", scale="dots", tolex_tex="tolex-croc-black", tolex_tint=(0.4, 0.4, 0.4),
                      grille_tex="grille-black-silver-stripe", grille_tint=(0.75, 0.75, 0.75), lamp="2a8cff"),
    "DARKSUN": dict(brand="DARKSUN", logo="sun", badge="chrome", piping="c8c8c8", corners="black"),
}


def look(maker, **kw):
    spec = dict(MAKERS[maker])
    spec.setdefault("logo", "word")
    if spec.get("knob") == "soft":
        spec["knob"] = "line"
    spec.update(kw)
    spec["maker"] = maker
    return spec


def head(maker, name, code, size, tags, **kw):
    spec = look(maker, name=name, code=code, size=size, style_tags=tags, **kw)
    spec.setdefault("panel_h", 8.2)
    spec.setdefault("knob_r", 1.25)
    spec.setdefault("labels", NAM5)
    spec.setdefault("name_on_panel", size[0] >= 52)
    spec.setdefault("caption", f"{maker} {name}")
    return spec


# ---- heads ----------------------------------------------------------------------------------------------------------

HEADS = [
    head("Monarch", "PLEXI 100", "M-1959", (74, 26, 28), "crunch highgain", labels=("PRESENCE", "BASS", "MIDDLE",
                                                                                   "TREBLE", "VOLUME")),
    head("Monarch", "SOVEREIGN 800", "M-2203", (74, 26, 28), "crunch highgain", labels=("GAIN", "BASS", "MIDDLE",
                                                                                       "TREBLE", "MASTER"),
         grille_tex="grille-black-silver-stripe", grille_tint=(0.9, 0.9, 0.9)),
    head("Monarch", "REGENT 4", "M-JV4", (76, 28, 30), "highgain extreme", panel="brushed-black", ink="e8e8e8",
         badge="gold", piping="c8a560", grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), knob="line",
         labels=HG5),
    head("Saffron", "OVERLORD 120", "SF-120", (66, 28, 30), "crunch highgain"),
    head("Saffron", "ROCKHOUND 50", "SF-50B", (60, 26, 28), "crunch highgain", tolex_tex="tolex-bronco-black",
         tolex_tint=(0.35, 0.35, 0.35), grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8),
         badge="#f08a1c", panel="#141414", ink="e8e8e8", piping="e8e8e8"),
    head("TALON", "6060", "TL-6060", (68, 27, 27), "highgain extreme", labels=METAL5),
    head("TALON", "6060 RED", "TL-6060R", (68, 27, 27), "highgain extreme", labels=METAL5,
         tolex_tex="tolex-red", tolex_tint=(0.8, 0.8, 0.8), badge="#101010", piping="101010"),
    head("RIFT", "III 100", "RF-3", (70, 27, 28), "highgain extreme", labels=HG5),
    head("IRONCLAD", "DUAL TYRANT", "IC-DT", (74, 27, 28), "highgain extreme", labels=HG5),
    head("IRONCLAD", "MARK 25", "IC-M25", (48, 24, 22), "clean crunch highgain", front="grille",
         tolex_tex="wood-walnut", tolex_tint=WHITE, tolex_tile=40.0, grille_tex="grille-black-jute",
         grille_tint=(0.8, 0.8, 0.8), corners="none", badge_pos="left"),
    head("STAHL", "INFERNO 100", "ST-100", (72, 27, 28), "highgain extreme", labels=HG5),
    head("FALKE", "VX4", "FK-4", (74, 28, 30), "highgain extreme", labels=HG5),
    head("AURUM", "SLX-100", "AU-100", (70, 26, 26), "highgain", labels=("PRE", "BASS", "MIDDLE", "TREBLE",
                                                                         "MASTER")),
    head("WOLFRAM", "UBERDRUCK", "WF-UD", (72, 27, 28), "highgain extreme", labels=METAL5),
    head("Harlan", "BE-100", "HB-100", (70, 26, 27), "crunch highgain", labels=HG5),
    head("RAMPART", "RX-120", "RP-120", (70, 28, 28), "highgain extreme", labels=METAL5),
    head("HAWKMOOR", "CUSTOM 100", "HM-103", (74, 28, 30), "clean crunch", panel_h=11.0, knob_r=1.35,
         grille_tint=(0.7, 0.7, 0.7)),
    head("Oberon", "OVERDRIVE SPECIAL", "OD-100", (66, 26, 26), "clean jazz crunch"),
    head("GRANITE", "CRYSTAL 50", "GR-50", (64, 26, 26), "clean jazz"),
    head("Ventura", "TWEED 50", "VT-50", (60, 25, 26), "clean crunch", piping=None),
    head("HALVERN", "IRONHEART", "HV-IH", (70, 27, 27), "highgain extreme", labels=METAL5),
    head("Bastion", "SVX 300", "BS-300", (66, 30, 28), "clean crunch", labels=BASS5, panel_h=9.0),
    head("GALLEON", "800 BASS", "GL-800", (48, 28, 14), "clean", labels=BASS5, panel_h=7.6, knob_r=0.95,
         name_on_panel=False),
    # the metal heads (2026-12-10)
    head("HELLFORGE", "FURNACE 150", "HF-150", (74, 28, 30), "highgain extreme", labels=METAL5, badge="#0c0c0c"),
    head("HELLFORGE", "CRUCIBLE 100", "HF-100", (72, 27, 28), "highgain extreme", labels=HG5, panel="brushed-black",
         ink="e8e8e8", front="grille", knob="line", line="e8251c"),
    head("MORTIS", "REQUIEM 120", "MO-120", (72, 28, 28), "highgain extreme", labels=METAL5),
    head("MORTIS", "REQUIEM CHROME", "MO-120C", (72, 28, 28), "highgain extreme", labels=METAL5, panel="chrome",
         ink="101010", front="steel", corners="chrome", knob="chrome", badge="#0c0c0c"),
    head("RAVENSCAR", "NIGHTFALL 100", "RV-100", (70, 27, 28), "highgain extreme", labels=HG5),
    head("STAHL", "STAHLWERK 7", "ST-7", (72, 27, 28), "highgain extreme", labels=METAL5, panel="chrome",
         front="steel", ink="101010", badge="#0c0c0c"),
    head("TALON", "6060 BLACKOUT", "TL-6060B", (68, 27, 27), "highgain extreme", labels=METAL5, badge="#2a2a2a",
         ink="9a9a9a", knob="line", line="5a5a5a", lamp="ff2a1a"),
    head("HALVERN", "IRONHEART CHROME", "HV-IHC", (70, 27, 27), "highgain extreme", labels=METAL5, panel="chrome",
         ink="101010", front="plate", corners="chrome", badge="#0c0c0c"),
]


def combo(maker, name, code, size, tags, **kw):
    spec = head(maker, name, code, size, tags, **kw)
    spec["layout"] = "combo"
    spec.setdefault("px", 1300)
    return spec


COMBOS = [
    combo("Ventura", "TWEED DELUXE", "VT-112", (52, 25, 46), "clean crunch jazz"),
    combo("Ventura", "TWEED BASSLINE", "VT-410", (60, 27, 60), "clean crunch", panel_h=7.6),
    combo("Ventura", "BROWNFACE", "VB-210", (64, 26, 48), "clean jazz", tolex_tex="tolex-brown",
          tolex_tint=WHITE, tolex_tile=11.0, grille_tex="grille-wheat", grille_tint=CREAM, grille_tile=12.0,
          panel="#5a3a26", ink="efe6cf", piping="d8c8a0", piping_metal=0.0),
    combo("Ventura", "BLONDE", "VW-212", (66, 27, 50), "clean jazz", tolex_tex="tolex-cream-rough",
          tolex_tint=WHITE, tolex_tile=11.0, grille_tex="grille-oxblood", grille_tint=CREAM, grille_tile=12.0,
          panel="#e2d8c0", ink="3a2416", piping="d8c8a0", piping_metal=0.0),
    combo("Ventura", "BLACKFACE REVERB", "VK-112", (60, 25, 44), "clean jazz crunch",
          tolex_tex="tolex-bronco-black", tolex_tint=(0.35, 0.35, 0.35), tolex_tile=11.0,
          grille_tex="grille-silver-sparkle", grille_tint=(0.9, 0.9, 0.9), grille_tile=12.0, panel="black",
          ink="e8e8e8", piping="d8d8d8", knob="line", line="f0f0f0"),
    combo("Ventura", "TWIN SIXTY", "VK-212", (68, 27, 50), "clean jazz", tolex_tex="tolex-bronco-black",
          tolex_tint=(0.35, 0.35, 0.35), tolex_tile=11.0, grille_tex="grille-silver-sparkle",
          grille_tint=(0.95, 0.95, 0.95), grille_tile=12.0, panel="black", ink="e8e8e8", piping="d8d8d8",
          knob="line", line="f0f0f0", corners="chrome"),
    combo("Ventura", "SILVERFACE", "VS-212", (66, 27, 50), "clean", tolex_tex="tolex-bronco-black",
          tolex_tint=(0.35, 0.35, 0.35), tolex_tile=11.0, grille_tex="grille-silver-sparkle",
          grille_tint=(1.1, 1.1, 1.15), grille_tile=12.0, panel="aluminium", ink="141414", piping="2a6ac8",
          piping_metal=0.3, knob="line", line="f0f0f0"),
    combo("LYRA", "LX30", "LX-212", (70, 27, 56), "clean crunch"),
    combo("LYRA", "LX15 RED", "LX-112", (60, 26, 48), "clean crunch", tolex_tex="tolex-red",
          tolex_tint=(0.75, 0.75, 0.75), tolex_tile=11.0, panel="#141414", ink="e8dcc0"),
    combo("SORA", "JX-120", "JX-212", (74, 28, 58), "clean jazz"),
    combo("IRONCLAD", "MARK V 25", "IC-112", (52, 26, 42), "highgain crunch", front="grille",
          tolex_tex="wood-walnut", tolex_tint=WHITE, tolex_tile=40.0, grille_tex="grille-black-jute",
          grille_tint=(0.8, 0.8, 0.8), corners="none", badge_pos="center"),
    combo("IRONCLAD", "TYRANT 212", "IC-212", (70, 28, 52), "highgain extreme", front="grille",
          grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), labels=HG5),
    combo("TALON", "6060 112", "TL-112", (56, 27, 46), "highgain extreme", labels=METAL5),
    combo("Monarch", "SOVEREIGN 112", "M-112", (58, 26, 48), "crunch highgain", labels=HG5),
    combo("Saffron", "ROCKHOUND 212", "SF-212", (68, 28, 54), "crunch highgain"),
    combo("HALVERN", "IRONHEART 112", "HV-112", (56, 27, 46), "highgain extreme", labels=METAL5),
    combo("PATRIOT", "BANDIT 10", "PT-110", (42, 22, 38), "clean crunch", knob_r=1.0, name_on_panel=False),
    combo("Bastion", "B-15 FLIP", "BS-115", (56, 36, 66), "clean", labels=BASS5),
    combo("GALLEON", "MB 410", "GL-410", (60, 38, 68), "clean", labels=BASS5, tolex_tex="carpet-black",
          tolex_tint=(0.6, 0.6, 0.6), tolex_tile=14.0, corners="black", handle=None),
    combo("Oberon", "OVERDRIVE 112", "OD-112", (60, 26, 48), "clean jazz crunch", tolex_tex="tolex-oxblood",
          tolex_tint=WHITE, tolex_tile=11.0),
    combo("WOLFRAM", "UBERDRUCK 212", "WF-212", (70, 28, 52), "highgain extreme", labels=METAL5),
    # the metal combos (2026-12-10)
    combo("HELLFORGE", "FURNACE 212", "HF-212", (70, 28, 52), "highgain extreme", labels=METAL5, front="grille",
          grille_tex="grille-wire-mesh", grille_tint=(0.75, 0.75, 0.78)),
    combo("MORTIS", "REQUIEM 212", "MO-212", (70, 28, 52), "highgain extreme", labels=METAL5),
    combo("RAVENSCAR", "NIGHTFALL 112", "RV-112", (58, 27, 46), "highgain extreme", labels=HG5),
    combo("STAHL", "INFERNO 212", "ST-212", (70, 28, 52), "highgain extreme", labels=HG5, panel="chrome",
          ink="101010"),
    combo("RAMPART", "RX 212", "RP-212", (70, 28, 52), "highgain extreme", labels=METAL5),
]

# ---- cabinets -------------------------------------------------------------------------------------------------------
#
# size: the speakers ("4x12"); dims: width, depth, height (cm); front: "recess" (cloth in a recessed frame, piping
# round it) or "baffle" (cloth over the whole front, a thin frame: the American combos' look); vents: a bass cab's
# ports along the bottom; plate: diamond plate strips top and bottom


def cab(maker, size, dims, caption, **kw):
    spec = look(maker, **kw)
    spec.update(size_name=size, dims=dims, caption=caption)
    spec.setdefault("px", 900)
    return spec


CABS = [
    cab("Monarch", "4x12", (76, 36, 76), "Monarch 4x12, salt and pepper"),
    cab("Monarch", "4x12", (76, 36, 76), "Monarch 4x12, black and silver",
        grille_tex="grille-black-silver-stripe", grille_tint=(0.9, 0.9, 0.9)),
    cab("Monarch", "4x12", (76, 36, 76), "Monarch 4x12, white", tolex_tex="tolex-cream-rough", tolex_tint=CREAM,
        grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), badge="gold", piping="c8a560"),
    cab("Saffron", "4x12", (76, 36, 76), "Saffron 4x12"),
    cab("TALON", "4x12", (76, 36, 76), "Talon 4x12"),
    cab("RIFT", "4x12", (76, 36, 76), "Rift 4x12"),
    cab("IRONCLAD", "4x12", (76, 36, 76), "Ironclad 4x12, diamond plate", front="recess",
        grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8), plate=True),
    cab("STAHL", "4x12", (76, 36, 76), "Stahl 4x12"),
    cab("FALKE", "4x12", (76, 36, 76), "Falke 4x12"),
    cab("WOLFRAM", "4x12", (76, 36, 76), "Wolfram 4x12, croc"),
    cab("HALVERN", "4x12", (76, 36, 76), "Halvern 4x12"),
    cab("RAMPART", "4x12", (76, 36, 76), "Rampart 4x12, carpet"),
    cab("HAWKMOOR", "4x12", (78, 36, 78), "Hawkmoor 4x12", grille_tint=(0.7, 0.7, 0.7)),
    cab("Harlan", "4x12", (76, 36, 76), "Harlan 4x12"),
    cab("AURUM", "4x12", (76, 36, 76), "Aurum 4x12"),
    cab("TALON", "4x12", (76, 36, 76), "Talon 4x12, red", tolex_tex="tolex-red", tolex_tint=(0.8, 0.8, 0.8),
        badge="#101010", piping="101010"),
    cab("Ventura", "2x12", (70, 26, 50), "Ventura 2x12, blackface", front="baffle", tolex_tex="tolex-bronco-black",
        tolex_tint=(0.35, 0.35, 0.35), tolex_tile=11.0, grille_tex="grille-silver-sparkle",
        grille_tint=(0.9, 0.9, 0.9), grille_tile=12.0, piping="d8d8d8"),
    cab("LYRA", "2x12", (70, 27, 52), "Lyra 2x12", front="baffle"),
    cab("Oberon", "2x12", (68, 28, 52), "Oberon 2x12"),
    cab("IRONCLAD", "2x12", (68, 28, 50), "Ironclad 2x12, walnut", front="recess", tolex_tex="wood-walnut",
        tolex_tint=WHITE, tolex_tile=40.0, grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8),
        corners="none"),
    cab("Monarch", "2x12", (70, 30, 54), "Monarch 2x12"),
    cab("TALON", "2x12", (70, 30, 54), "Talon 2x12"),
    cab("Ventura", "1x12", (50, 25, 44), "Ventura 1x12, tweed", front="baffle"),
    cab("IRONCLAD", "1x12", (50, 28, 46), "Ironclad 1x12, walnut", front="recess", tolex_tex="wood-walnut",
        tolex_tint=WHITE, tolex_tile=40.0, grille_tex="grille-black-jute", grille_tint=(0.8, 0.8, 0.8),
        corners="none"),
    cab("GRANITE", "1x12", (54, 28, 48), "Granite 1x12"),
    cab("Monarch", "1x12", (52, 28, 48), "Monarch 1x12"),
    cab("Saffron", "1x12", (52, 28, 48), "Saffron 1x12"),
    cab("Ventura", "2x10", (60, 25, 44), "Ventura 2x10, brownface", front="baffle", tolex_tex="tolex-brown",
        tolex_tint=WHITE, tolex_tile=11.0, grille_tex="grille-wheat", grille_tint=CREAM, grille_tile=12.0,
        piping="d8c8a0", piping_metal=0.0),
    cab("SORA", "2x10", (60, 27, 44), "Sora 2x10"),
    cab("GALLEON", "2x10", (56, 36, 44), "Galleon 2x10", tolex_tex="carpet-black", tolex_tint=(0.6, 0.6, 0.6),
        tolex_tile=14.0, corners="black", vents=True),
    cab("Bastion", "4x10", (62, 38, 66), "Bastion 4x10", vents=True),
    cab("GALLEON", "4x10", (60, 40, 66), "Galleon 4x10", tolex_tex="carpet-black", tolex_tint=(0.6, 0.6, 0.6),
        tolex_tile=14.0, corners="black", vents=True),
    cab("Ventura", "4x10", (60, 27, 60), "Ventura 4x10, tweed", front="baffle"),
    cab("DARKSUN", "4x10", (62, 38, 66), "Darksun 4x10", grille_tint=(0.6, 0.6, 0.6), vents=True),
    cab("PATRIOT", "1x10", (42, 22, 36), "Patriot 1x10"),
    cab("Ventura", "1x10", (44, 22, 38), "Ventura 1x10, tweed", front="baffle"),
    cab("Bastion", "8x10", (64, 42, 104), "Bastion 8x10", vents=True),
    cab("ABYSSAL", "8x10", (62, 42, 102), "Abyssal 8x10", vents=True),
    cab("Bastion", "1x15", (60, 40, 66), "Bastion 1x15", vents=True),
    cab("GALLEON", "1x15", (58, 40, 62), "Galleon 1x15", tolex_tex="duratex", tolex_tint=(0.25, 0.25, 0.26),
        tolex_tile=14.0, corners="black", vents=True),
    cab("Bastion", "2x15", (66, 42, 96), "Bastion 2x15", vents=True),
    # the metal makers' cabinets (2026-12-10)
    cab("HELLFORGE", "4x12", (76, 36, 76), "Hellforge 4x12, diamond plate", front="recess", plate=True),
    cab("MORTIS", "4x12", (76, 36, 76), "Mortis 4x12"),
    cab("RAVENSCAR", "4x12", (76, 36, 76), "Ravenscar 4x12, croc"),
    cab("MORTIS", "2x12", (70, 30, 54), "Mortis 2x12"),
]


def stack(head_i, cab_i, caption):
    return dict(head=head_i, cab=cab_i, caption=caption)


# half stacks: (HEADS index, CABS index)
STACKS = [
    stack(0, 0, "Monarch Plexi on a 4x12"), stack(1, 1, "Monarch Sovereign on a 4x12"),
    stack(2, 2, "Monarch Regent on a white 4x12"), stack(3, 3, "Saffron Overlord on a 4x12"),
    stack(5, 4, "Talon 6060 on a 4x12"), stack(6, 4, "Talon 6060 Red on a 4x12"),
    stack(7, 5, "Rift III on a 4x12"), stack(8, 6, "Ironclad Dual Tyrant on a 4x12"),
    stack(9, 19, "Ironclad Mark on a walnut 2x12"), stack(10, 7, "Stahl Inferno on a 4x12"),
    stack(11, 8, "Falke VX4 on a 4x12"), stack(12, 14, "Aurum SLX on a 4x12"),
    stack(13, 9, "Wolfram Uberdruck on a croc 4x12"), stack(14, 13, "Harlan BE-100 on a 4x12"),
    stack(15, 11, "Rampart RX on a carpet 4x12"), stack(16, 12, "Hawkmoor Custom on a 4x12"),
    stack(17, 18, "Oberon on a 2x12"), stack(18, 24, "Granite on a 1x12"),
    stack(20, 10, "Halvern Ironheart on a 4x12"), stack(21, 36, "Bastion SVX on an 8x10"),
    stack(22, 31, "Galleon 800 on a 4x10"),
    # the metal half stacks (2026-12-10)
    stack(23, 41, "Hellforge Furnace on a diamond plate 4x12"), stack(25, 42, "Mortis Requiem on a 4x12"),
    stack(26, 42, "Mortis Requiem Chrome on a 4x12"), stack(27, 43, "Ravenscar Nightfall on a croc 4x12"),
    stack(28, 7, "Stahlwerk 7 on a 4x12"), stack(29, 15, "Talon 6060 Blackout on a blackout 4x12"),
    stack(30, 10, "Halvern Ironheart Chrome on a 4x12"),
]


def specs(kind):
    if kind == "heads":
        return {f"head-{i + 1}": dict(s, px=s.get("px", 1500)) for i, s in enumerate(HEADS)}
    if kind == "combos":
        return {f"combo-{i + 1}": s for i, s in enumerate(COMBOS)}
    if kind == "cabs":
        out, count = {}, {}
        for s in CABS:
            count[s["size_name"]] = count.get(s["size_name"], 0) + 1
            out[f"r{s['size_name']}-{count[s['size_name']]}"] = s
        return out
    if kind == "stacks":
        out = {}
        for i, s in enumerate(STACKS):
            h = HEADS[s["head"]]
            out[f"hstack-{i + 1}"] = dict(s, name=h["name"], code=h["code"], lamp=h["lamp"], style_tags=h["style_tags"],
                                          ink=h["ink"], px=1100)
        return out
    raise ValueError(kind)


# ---- building -------------------------------------------------------------------------------------------------------


def build(kind, spec, tex, cache):
    if kind in ("heads", "combos"):
        return ra.build(spec, tex, cache)
    if kind == "stacks":
        return build_stack(spec, tex, cache)
    raise ValueError(kind)


def build_cab_scene(spec, tex, cache):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    add_cab(spec, tex, cache)
    return bpy.context.scene, None


def add_cab(spec, tex, cache, z0=0.0):
    """A speaker cabinet standing at height z0: its covering, the cloth (recessed in a frame with piping round it, or
    over the whole front), its maker's badge, corners, a bass cab's ports"""
    W, D, H = spec["dims"]
    FRONT = -D / 2
    baffle = spec.get("front") == "baffle"
    FRAME, RECESS = (1.6, 0.5) if baffle else (3.0, 1.4)
    if spec.get("vents"):
        FRAME_B = FRAME + 6.0
    else:
        FRAME_B = FRAME
    tolex = ra.tolex_material(tex[spec.get("tolex_tex", "tolex")], spec.get("tolex_tint"), spec.get("tolex_tile", 11.0))
    black = ra.principled("cab_black", hex_rgb("030303"), roughness=0.3, coat=0.25)
    hole = ra.principled("cab_hole", (0.002, 0.002, 0.002), roughness=0.9)
    rw, rh = W - 2 * FRAME, H - FRAME - FRAME_B
    rz = z0 + FRAME_B + rh / 2
    # the recess: a boolean, which the exact solver sometimes leaves undone without a word (some sizes kept their
    # front face over the cloth), so checked, and tried again with the other solvers and a nudged cutter
    for attempt, solver in enumerate(("EXACT", "MANIFOLD", "FLOAT", "EXACT")):
        cabinet = ra.box("cab", (W, D, H), (0, 0, z0 + H / 2), 1.4, tolex, segments=8)
        cutter = ra.box("cab_cutter", (rw, RECESS * 2 + 0.013 * attempt, rh), (0, FRONT - 0.007 * attempt, rz), 0.0)
        boo = cabinet.modifiers.new("recess", "BOOLEAN")
        boo.object = cutter
        boo.operation = "DIFFERENCE"
        boo.solver = solver
        ra.apply_mods(cabinet)
        bpy.data.objects.remove(cutter)
        bpy.context.view_layer.update()
        deps = bpy.context.evaluated_depsgraph_get()
        hit, loc, *_ = bpy.context.scene.ray_cast(deps, Vector((rw * 0.13, FRONT - 100, rz + rh * 0.11)),
                                                  Vector((0, 1, 0)))
        if hit and loc.y > FRONT + RECESS * 0.5:
            break
        print("cab recess not cut with", solver, "- trying again", flush=True)
        bpy.data.objects.remove(cabinet)
    lip = cabinet.modifiers.new("lip", "BEVEL")
    lip.width = min(0.35, RECESS * 0.4)   # wider than that on a baffle's shallow recess, it closed some over
    lip.segments = 4
    lip.limit_method = "ANGLE"
    lip.angle_limit = math.radians(50)
    lip.harden_normals = True
    cabinet.data.polygons.foreach_set("use_smooth", [True] * len(cabinet.data.polygons))
    cabinet.modifiers.new("wn", "WEIGHTED_NORMAL")
    bpy.context.view_layer.update()
    hit, loc, *_ = bpy.context.scene.ray_cast(bpy.context.evaluated_depsgraph_get(),
                                              Vector((rw * 0.13, FRONT - 100, rz + rh * 0.11)), Vector((0, 1, 0)))
    if hit and loc.y < FRONT + RECESS * 0.5:   # the bevel closed the recess anyway: without it
        print("cab lip closed the recess - left out", flush=True)
        cabinet.modifiers.remove(lip)
    back = FRONT + RECESS
    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, back - 0.01, rz), rotation=(math.pi / 2, 0, 0))
    grille = ra.named("cab_grille", ra.grille_material(tex[spec.get("grille_tex", "grille")], rw, rh,
                                                         spec.get("grille_tint", (0.42, 0.42, 0.42)),
                                                         spec.get("grille_tile", 12.0)))
    grille.scale = (rw, rh, 1)
    if spec.get("piping"):
        piping = ra.principled("cab_piping", hex_rgb(spec["piping"]), metallic=spec.get("piping_metal", 0.85),
                               roughness=0.28)
        inset = 0.3
        ra.poly_curve("cab_piping", [[(-rw / 2 + inset, rz - rh / 2 + inset), (rw / 2 - inset, rz - rh / 2 + inset),
                                      (rw / 2 - inset, rz + rh / 2 - inset), (-rw / 2 + inset, rz + rh / 2 - inset)]],
                      back - 0.24, piping, bevel=spec.get("piping_r", 0.24))
    if spec.get("vents"):   # ports along the bottom: dark slots with rounded ends
        vz = z0 + FRAME + 2.6
        n = 2 if W < 70 else 3
        for k in range(n):
            vx = (k - (n - 1) / 2) * (W - 2 * FRAME) / n
            ra.box("cab_vent", ((W - 2 * FRAME) / n - 4.0, 0.5, 3.2), (vx, FRONT + 0.1, vz), 1.5, hole, 6)
    if spec.get("plate"):   # diamond plate strips along the top and bottom of the front
        k = 0.75 / max(tex.get("mean:diamond-plate", 0.29), 1e-3)
        plate = ra.tolex_material(tex["diamond-plate"], (k, k, k * 1.02), 18.0)
        ra.bsdf(plate).inputs["Metallic"].default_value = 1.0
        for zz in (z0 + 1.6, z0 + H - 1.6):
            ra.box("cab_plate", (W - 0.6, 0.3, 2.6), (0, FRONT - 0.1, zz), 0.1, plate, 2)
    # the badge
    font = gc.font(cache, MAKERS_FONT(spec))
    bh = 3.0 * (W / 76) ** 0.5
    bz = rz + rh / 2 - 3.4 * (W / 76) ** 0.5
    by = back - 0.4
    badge = ra.badge_material(spec.get("badge", "chrome"))
    if spec.get("logo") == "sun":
        word = ra.text("DARKSUN", font, bh * 1.38, 0, by + 0.05, bz, badge, extrude=0.14, bevel=0.03, spacing=1.12,
                       name="cab_badge")
    else:
        word = ra.text(spec["brand"], font, bh * 1.38 * spec.get("badge_scale", 1.0) / 1.25, 0, by + 0.05, bz, badge,
                       extrude=0.14, bevel=0.03, spacing=spec.get("brand_spacing", 1.12), name="cab_badge")
    if ra.text_width(word) > rw * 0.6:
        word.data.size *= rw * 0.6 / ra.text_width(word)
    if spec.get("badge_pos") == "left" or (spec.get("layout") == "combo" and spec["maker"] in ("Monarch",)):
        word.location.x = -rw / 2 + 3.0 + ra.text_width(word) / 2
    corners = spec.get("corners", "black")
    if corners != "none":
        cmat = (ra.principled("cab_corner_chrome", (0.85, 0.85, 0.87), metallic=1.0, roughness=0.16)
                if corners == "chrome" else black)
        cs = 6.0 if H > 50 else 4.6
        for sx in (-1, 1):
            for sy in (-1, 1):
                for top in (False, True):
                    ra.box("cab_corner", (cs, cs, cs), (sx * (W / 2 - cs / 2 + 0.3), sy * (D / 2 - cs / 2 + 0.3),
                                                        z0 + (H - cs / 2 + 0.3 if top else cs / 2 - 0.3)), 2.0, cmat, 6)
    for sx in (-1, 1):
        ra.cyl("cab_foot", 1.8, 1.6, sx * (W / 2 - 6), FRONT + 5, z0 - 0.6, black)
    return H


def MAKERS_FONT(spec):
    return spec.get("brand_font") or "jost-600"


def build_stack(sspec, tex, cache):
    hspec = dict(HEADS[sspec["head"]])
    cspec = dict(CABS[sspec["cab"]])
    hspec["px"] = 1100
    scene, head = ra.build(hspec, tex, cache)
    lift = cspec["dims"][2] + 0.95
    for ob in list(scene.objects):
        ob.location.z += lift
    head.knob_centres = [(x, y, z + lift) for x, y, z in head.knob_centres]
    (sx, sy, sz), sr = head.switch
    head.switch = ((sx, sy, sz + lift), sr)
    (lx, ly, lz), lr = head.lamp_centre
    head.lamp_centre = ((lx, ly, lz + lift), lr)
    x0, z0, x1, z1 = head.on_box
    head.on_box = (x0, z0 + lift, x1, z1 + lift)
    add_cab(cspec, tex, cache)
    return scene, head
