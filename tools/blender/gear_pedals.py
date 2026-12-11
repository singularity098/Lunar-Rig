# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The pedals of the real-gear lineup (owner, 2026-12-09): one of its own for every built-in pedal type, and spares
for NAM pedal captures and to pick from, by invented makers inspired by the real ones (none of their names, logos or
signature details are used; Darksun was the first, after a British amp maker).

Every pedal stands up facing the camera (-y), 1 unit = 1 cm, built from a family's enclosure (FAMILIES), a finish
(gear_common.FINISHES), a knob style (pedal_knob()), graphics (draw_art()) and its maker's lettering. Its knobs turn
whatever the block's face controls are, and the plugin prints the knobs' names and the block's name where name_box
says, in the pedal's ink: so nothing on a pedal says what it does but its maker.
"""
import math

import bpy

import render_amp as ra
import gear_common as gc

hex_rgb = ra.hex_rgb

# ---- the makers -----------------------------------------------------------------------------------------------------
#
# name: what's printed; font: tools/blender/fonts/ (or jost-<weight>); size: of the lettering, relative; and what
# each is inspired by (for us only: never printed).
MAKERS = {
    "KAZE": dict(font="RussoOne-Regular.ttf", size=0.85, spacing=1.05),            # the big Japanese compact maker
    "BRANDT": dict(font="Oswald-VF.ttf", size=0.9, spacing=1.1),                   # the plastic budget boxes
    "ARATA": dict(font="Cinzel-VF.ttf", size=0.85, spacing=1.15),                  # the green overdrive's maker
    "NARWHAL": dict(font="Teko-VF.ttf", size=1.0, spacing=1.25),                   # the etched-art boutique
    "NUMERA": dict(font="Orbitron-VF.ttf", size=0.75, spacing=1.1),                # the digital whammy maker
    "BARROW": dict(font="BlackOpsOne-Regular.ttf", size=0.85, spacing=1.05),       # the small-box and wah maker
    "Ventura": dict(font="Yellowtail-Regular.ttf", size=1.3, spacing=1.0),         # the American guitar and amp maker
    "HUDSON": dict(font="AlfaSlabOne-Regular.ttf", size=0.85, spacing=1.05),       # the New York big-box maker
    "STRATA": dict(font="Audiowide-Regular.ttf", size=0.75, spacing=1.15),         # the big-box digital boutique
    "TREMOR": dict(font="Righteous-Regular.ttf", size=0.9, spacing=1.05),          # the colourful Ohio boutique
    "VERMIN": dict(font="BlackOpsOne-Regular.ttf", size=1.0, spacing=1.05),        # the rodent distortion
    "Zyvex": dict(font="KaushanScript-Regular.ttf", size=1.1, spacing=1.0),        # the hand-painted fuzz boutique
    "MINIMO": dict(font="BebasNeue-Regular.ttf", size=0.9, spacing=1.2),           # the micro pedals
    "OBSIDIAN": dict(font="PirataOne-Regular.ttf", size=1.15, spacing=1.05),       # the modern metal boutiques
    "Hellion": dict(font="UnifrakturMaguntia-Book.ttf", size=1.2, spacing=1.0),    # the Swedish chainsaw, metal zones
    "TERRA": dict(font="Righteous-Regular.ttf", size=0.8, spacing=1.15),           # the Danish compact maker
    "Monarch": dict(font="Satisfy-Regular.ttf", size=1.25, spacing=1.0),           # the British amp maker's pedals
    "IRONCLAD": dict(font="BlackOpsOne-Regular.ttf", size=0.8, spacing=1.1),       # the Californian high-gain maker
    "SORA": dict(font="Orbitron-VF.ttf", size=0.7, spacing=1.25),                  # the Japanese synth maker
    "ROTUNDA": dict(font="Lobster-Regular.ttf", size=1.15, spacing=1.0),           # the round British fuzz
    "ABYSSAL": dict(font="Oswald-VF.ttf", size=0.85, spacing=1.35),                # the Nordic bass boutique
    "TALON": dict(font="MetalMania-Regular.ttf", size=1.1, spacing=1.0),           # the American metal amp maker
    "RIFT": dict(font="BebasNeue-Regular.ttf", size=1.0, spacing=1.3),             # the guitar hero's amp maker
    "STAHL": dict(font="Oswald-VF.ttf", size=0.9, spacing=1.4),                    # the German high-gain maker
    "FALKE": dict(font="Cinzel-VF.ttf", size=0.8, spacing=1.3),                    # the other German high-gain maker
    "LYRA": dict(font="jost-700", size=0.85, spacing=1.3),                         # the British chime maker's wah
    "DARKSUN": dict(font="jost-600", size=0.7, spacing=1.6),
}

# ---- the enclosures -------------------------------------------------------------------------------------------------
#
# W wide (x), L long (z, up the image), T thick (towards the camera); bevel: the edges' radius; px: the render's
# width in pixels
FAMILIES = {
    "compact": dict(W=6.8, L=12.2, T=3.6, bevel=0.55, px=760),
    "wedge": dict(W=6.8, L=12.2, T=3.6, bevel=0.12, px=760),
    "mini": dict(W=4.4, L=9.6, T=3.2, bevel=0.45, px=560),
    "barrow": dict(W=6.1, L=11.2, T=3.2, bevel=0.6, px=700),
    "plate": dict(W=7.3, L=12.9, T=5.0, bevel=0.5, px=780),
    "plastic": dict(W=7.8, L=13.4, T=5.2, bevel=1.1, px=800),
    "screamer": dict(W=7.4, L=12.4, T=4.4, bevel=0.9, px=780),
    "big": dict(W=12.0, L=15.0, T=4.8, bevel=0.5, px=1000),
    "wide": dict(W=9.6, L=12.2, T=3.9, bevel=0.5, px=900),
    "round": dict(W=15.0, L=15.0, T=5.5, bevel=0.0, px=1000),
    "treadle": dict(W=10.4, L=25.0, T=6.0, bevel=0.8, px=640),
    "volume": dict(W=9.0, L=25.0, T=6.0, bevel=0.8, px=600),
    # a treadle with its knobs, LED and footswitch in a column on its right (owner, 2026-12-10: the whammy; rockers
    # have no knobs at the heel)
    "sidetreadle": dict(W=15.4, L=25.0, T=6.0, bevel=0.8, px=900),
    # DI boxes and bass preamps (owner, 2026-12-11: "a little bigger and square shaped ... with more knobs", after a
    # photo of an MXR Bass DI): square boxes, a row or two of smaller knobs, the footswitch to one side with the LED
    # over it, the glyph beside it, and a few mini toggles on some
    "di": dict(W=12.0, L=12.0, T=4.6, bevel=0.45, px=1000),
    "diwide": dict(W=13.4, L=11.6, T=4.6, bevel=0.45, px=1060),
    "ditall": dict(W=11.4, L=12.8, T=4.6, bevel=0.45, px=980),
    # sliders (owner, 2026-12-11): the 10-band EQ's wider pedal, and the 15-band's 2U rack unit (19 inches with its
    # ears; build_rack())
    "eq10": dict(W=11.6, L=12.2, T=3.9, bevel=0.5, px=1000),
    "rack": dict(W=48.3, L=8.9, T=0.5, bevel=0.08, px=2600),
}
DI_FAMILIES = ("di", "diwide", "ditall")
TREADLES = ("treadle", "volume", "sidetreadle")
SIDE_TREADLE_W = 10.4   # the treadle part of a sidetreadle
TREADLE_LIFT = 1.9       # how far a treadle's board stands above the body, cm: room to rock (heel down, toe down)
TREADLE_AXLE = 0.36      # where the axle is, as a share of the board's length from the heel
ROCK_HEEL, ROCK_TOE = 12.0, -7.0  # the board's angle heel down and toe down, degrees (positive: toe up)
TREADLE_TILT = 20.0      # treadle pedals are seen from this many degrees lower than straight above, from the heel
                         # (owner, 2026-12-10: so the rocking is plain, not only a change of shading)
ROCK_FRAMES = 9          # the frames of the rocking treadle, heel down to toe down (render_lineup.py, the UI)
SIDE_SWITCH_SCALE = 1.4  # a sidetreadle's stomp switch, bigger than a stompbox's: the foot finds it beside the treadle
# sliders in place of knobs (owner, 2026-12-11: the EQ pedals, every band on the face, like a GE-7): spec["sliders"]
# of them across the top, the LED above them; their caps are the parts that move (render_amp.py's "pointer" pass)
SLIDER_TOP = 1.4         # the tracks' top below the enclosure's top, cm
SLIDER_LEN = 3.3         # the tracks' length, cm
SLIDER_CAP = (0.5, 0.3)  # a cap's width and height, cm (at most the pitch less a gap)

KNOB_ROWS = {  # knobs per row, by family and count
    "compact": {1: [1], 2: [2], 3: [3], 4: [2, 2], 5: [3, 2], 6: [3, 3]},
    "wide": {1: [1], 2: [2], 3: [3], 4: [4], 5: [3, 2], 6: [3, 3]},
    "big": {1: [1], 2: [2], 3: [3], 4: [4], 5: [3, 2], 6: [3, 3]},
    "plate": {1: [1], 2: [2], 3: [3], 4: [4]},
    "barrow": {1: [1], 2: [2], 3: [3], 4: [2, 2]},
    "mini": {1: [1], 2: [2]},
    "screamer": {1: [1], 2: [2], 3: [3]},
    "treadle": {1: [1], 2: [2], 3: [3]},
    "sidetreadle": {1: [1], 2: [1, 1], 3: [1, 1, 1]},
    "round": {1: [1], 2: [2], 3: [3]},
}
for _f in DI_FAMILIES:
    KNOB_ROWS[_f] = {1: [1], 2: [2], 3: [3], 4: [4], 5: [3, 2], 6: [3, 3], 7: [4, 3], 8: [4, 4], 9: [5, 4]}
MAX_KNOBS = {f: max(r) for f, r in KNOB_ROWS.items()}
MAX_KNOBS.update(wedge=6, plastic=4, volume=1)


def knob_radius(family, rows, W):
    n = max(rows) if rows else 1
    base = {"sidetreadle": 1.0, "compact": 1.0, "wedge": 1.0, "wide": 1.0, "big": 1.35, "plate": 0.68, "plastic": 0.72, "barrow": 1.15,
            "mini": 0.62, "screamer": 0.8, "treadle": 0.7, "volume": 0.75, "round": 1.15,
            "di": 1.2, "diwide": 1.2, "ditall": 1.2, "eq10": 1.0, "rack": 1.0}[family]
    fit = (W - 1.2) / (n * 2.75)       # room for the knob and its name beside the next
    return min(base, fit)


# ---- knobs ----------------------------------------------------------------------------------------------------------


def pedal_knob(spec, i, kx, face, kz, r, mats):
    """A knob whose body is round (drawn unturned) and whose pointer turns; returns the objects that turn"""
    style = spec.get("knob", "line")
    if style in ("line", "capped", "chrome", "chicken"):
        return ra.make_knob({"knob": style, "line": spec.get("line", "f0f0f0")}, i, kx, face, kz, r, mats["chrome"],
                            mats["knob_black"])
    turning = []

    def pointer(color, length, width, front, offset=0.45):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(kx, front - 0.012, kz + r * offset))
        p = ra.named(f"pointer{i}", ra.principled("pointer", hex_rgb(color), roughness=0.4))
        p.scale = (width, 0.03, r * length)
        turning.append(p)

    if style == "davies":   # a black knurled knob on a skirt, a white line across the top
        ra.cyl(f"skirt{i}", r * 1.18, 0.5, kx, face, kz, mats["knob_black"], bevel=0.1)
        ra.knurled(f"knob{i}", r * 0.86, 1.7, kx, face, kz, mats["knob_black"], ridges=24)
        ra.cyl(f"top{i}", r * 0.8, 1.85, kx, face, kz, mats["knob_black"], bevel=0.15)
        pointer(spec.get("line", "f4f4f4"), 0.72, 0.1, face - 1.85, 0.42)
        bpy.ops.mesh.primitive_cube_add(size=1, location=(kx, face - 0.51, kz + r * 1.0))
        p = ra.named(f"skirtline{i}", ra.principled("pointer", hex_rgb(spec.get("line", "f4f4f4")), roughness=0.4))
        p.scale = (0.08, 0.03, r * 0.3)
        turning.append(p)
    elif style == "cream":  # cream plastic, a black line
        cream = gc.plain("cream", spec.get("knob_color", "eee4cc"), 0.35, coat=0.4)
        ra.knurled(f"knob{i}", r, 1.6, kx, face, kz, cream, ridges=30)
        ra.cyl(f"top{i}", r * 0.92, 1.8, kx, face, kz, cream, bevel=0.22)
        pointer("161210", 0.7, 0.1, face - 1.8)
    elif style == "witch":  # a witch hat in a colour, a chrome cap, a white line down its side
        col = gc.plain("witch", spec.get("knob_color", "b3161b"), 0.25, coat=0.6)
        bpy.ops.mesh.primitive_cone_add(radius1=r, radius2=r * 0.5, depth=1.7, vertices=64,
                                        location=(kx, face - 0.85, kz), rotation=(math.pi / 2, 0, 0))
        ob = ra.named(f"knob{i}", col)
        bpy.ops.object.shade_auto_smooth(angle=math.radians(40))
        ra.cyl(f"skirt{i}", r * 1.1, 0.35, kx, face, kz, col, bevel=0.1)
        ra.cyl(f"cap{i}", r * 0.42, 1.78, kx, face, kz, mats["chrome"], bevel=0.08)
        pointer("f4f4f4", 0.5, 0.09, face - 1.4, 0.72)
    elif style == "colorcap":  # black knurled, a coloured cap, a white line on the cap
        ra.knurled(f"knob{i}", r, 1.5, kx, face, kz, mats["knob_black"])
        cap = gc.plain("cap", spec.get("knob_color", "c8a560"), 0.3, metallic=0.6, coat=0.4)
        ra.cyl(f"cap{i}", r * 0.78, 1.75, kx, face, kz, cap, bevel=0.12)
        pointer("f8f8f8", 0.6, 0.09, face - 1.75, 0.38)
    elif style == "speed":  # knurled metal, a flat top, a dot
        metal = gc.plain("speed", spec.get("knob_color", "c8c8cc"), 0.22, metallic=1.0)
        ra.knurled(f"knob{i}", r, 1.4, kx, face, kz, metal, ridges=36)
        ra.cyl(f"top{i}", r * 0.9, 1.55, kx, face, kz, metal, bevel=0.1)
        bpy.ops.mesh.primitive_cylinder_add(radius=r * 0.13, depth=0.05, vertices=24,
                                            location=(kx, face - 1.57, kz + r * 0.62), rotation=(math.pi / 2, 0, 0))
        turning.append(ra.named(f"pointer{i}", gc.plain("dot", "060606", 0.5)))
    elif style == "soft":  # a rubbery domed knob, a white dot
        rub = gc.plain("soft", spec.get("knob_color", "151517"), 0.75)
        ra.cyl(f"knob{i}", r, 1.3, kx, face, kz, rub, bevel=r * 0.35)
        bpy.ops.mesh.primitive_cylinder_add(radius=r * 0.12, depth=0.05, vertices=24,
                                            location=(kx, face - 1.31, kz + r * 0.5), rotation=(math.pi / 2, 0, 0))
        turning.append(ra.named(f"pointer{i}", gc.plain("dot", spec.get("line", "f4f4f4"), 0.5)))
    elif style == "boss":  # black knurled, a satin ring and a black top with a white line
        ra.knurled(f"knob{i}", r, 1.55, kx, face, kz, mats["knob_black"], ridges=28)
        ra.cyl(f"ring{i}", r * 0.92, 1.62, kx, face, kz, mats["satin"], bevel=0.05)
        ra.cyl(f"top{i}", r * 0.8, 1.68, kx, face, kz, mats["knob_black"], bevel=0.08)
        pointer("f4f4f4", 0.66, 0.09, face - 1.68, 0.4)
    else:
        raise ValueError(style)
    return turning


# ---- graphics -------------------------------------------------------------------------------------------------------


def circle_pts(cx, cz, r, n=64, a0=0.0, a1=2 * math.pi):
    return [(cx + r * math.cos(a0 + (a1 - a0) * k / n), cz + r * math.sin(a0 + (a1 - a0) * k / n)) for k in range(n)]


def clip_x(poly, x0, x1):
    """A polygon [(x, z)...] cut to x0 <= x <= x1 (Sutherland-Hodgman, one edge at a time)"""
    def cut(pts, inside, cross):
        out = []
        for i, p in enumerate(pts):
            q = pts[i - 1]
            if inside(p):
                if not inside(q):
                    out.append(cross(q, p))
                out.append(p)
            elif inside(q):
                out.append(cross(q, p))
        return out

    def at(xc):
        return lambda q, p: (xc, q[1] + (p[1] - q[1]) * (xc - q[0]) / (p[0] - q[0]))

    poly = cut(poly, lambda p: p[0] >= x0, at(x0))
    return cut(poly, lambda p: p[0] <= x1, at(x1)) if poly else poly


def draw_art(art, box, y, mat, W, L, fs):
    """Graphics in `box` (x0, z0, x1, z1) on the face plane y: the pedal's look besides its colour. fs: where the
    footswitch is ((x, z), r), which some graphics frame"""
    if not art or art == "none":
        return
    x0, z0, x1, z1 = box
    w, h = x1 - x0, z1 - z0
    cx, cz = (x0 + x1) / 2, (z0 + z1) / 2
    fill = []
    lines = []
    if art == "border":
        lines.append(([(-W / 2 + 0.45, 0.45), (W / 2 - 0.45, 0.45), (W / 2 - 0.45, L - 0.45), (-W / 2 + 0.45, L - 0.45)],
                      0.06, True))
    elif art == "pinstripe":
        for d in (0.4, 0.62):
            lines.append(([(-W / 2 + d, d), (W / 2 - d, d), (W / 2 - d, L - d), (-W / 2 + d, L - d)], 0.025, True))
    elif art == "stripes":
        for k in range(3):
            zz = z0 + h * (0.2 + 0.25 * k)
            fill.append([(-W / 2 + 0.05, zz), (W / 2 - 0.05, zz), (W / 2 - 0.05, zz + h * 0.1), (-W / 2 + 0.05, zz + h * 0.1)])
    elif art == "band":
        fill.append([(-W / 2 + 0.05, z0 + h * 0.3), (W / 2 - 0.05, z0 + h * 0.3), (W / 2 - 0.05, z0 + h * 0.7),
                     (-W / 2 + 0.05, z0 + h * 0.7)])
    elif art == "diagonal":   # one bold stripe corner to corner
        t = 0.9
        fill.append([(x0, z0 + h * 0.15), (x0, z0 + h * 0.15 + t), (x1, z1 - h * 0.15 + t), (x1, z1 - h * 0.15)])
    elif art == "barber":
        for k in range(-3, 6):
            a = x0 + k * 1.6
            band = clip_x([(a, z0), (a + 0.7, z0), (a + 0.7 + h * 0.6, z1), (a + h * 0.6, z1)], x0, x1)
            if len(band) >= 3:   # kept inside the box (they ran off the pedal's sides)
                fill.append(band)
    elif art == "chevron":
        for k in range(3):
            zz = z0 + h * (0.25 + 0.25 * k)
            fill.append([(x0 + 0.3, zz), (cx, zz + h * 0.14), (x1 - 0.3, zz), (x1 - 0.3, zz + 0.35), (cx, zz + h * 0.14 + 0.35),
                         (x0 + 0.3, zz + 0.35)])
    elif art == "bolt":
        s = min(w, h) * 0.5
        fill.append([(cx + 0.15 * s, cz + s), (cx - 0.45 * s, cz - 0.05 * s), (cx - 0.02 * s, cz - 0.05 * s),
                     (cx - 0.25 * s, cz - s), (cx + 0.45 * s, cz + 0.12 * s), (cx + 0.04 * s, cz + 0.12 * s)])
    elif art == "claws":   # three slashes: metal
        for k in range(3):
            a = cx - w * 0.3 + k * w * 0.28
            fill.append([(a, z1 - 0.1), (a + 0.38, z1 - 0.1), (a - w * 0.18 + 0.12, z0 + 0.1), (a - w * 0.18, z0 + 0.25)])
    elif art == "spikes":
        n = 7
        for k in range(n):
            a = x0 + w * k / n
            fill.append([(a, z0), (a + w / n, z0), (a + w / (2 * n), z0 + h * 0.75)])
    elif art == "flames":
        pts = [(x0, z0)]
        n = 6
        for k in range(n):
            a = x0 + w * k / n
            pts += [(a + w / (2 * n), z0 + h * (0.55 + 0.4 * ((k * 37) % 5) / 5)), (a + w / n, z0 + h * 0.2)]
        pts.append((x1, z0))
        fill.append(pts)
    elif art == "waves":
        for k in range(3):
            zz = z0 + h * (0.25 + 0.25 * k)
            pts = [(x0 + w * t / 40, zz + 0.3 * math.sin(t / 40 * 4 * math.pi)) for t in range(41)]
            lines.append((pts, 0.05, False))
    elif art == "rings":
        (fx, fz), fr = fs
        for k in range(1, 4):
            lines.append((circle_pts(fx, fz, fr + 0.55 * k), 0.035, True))
    elif art == "sunburst":
        for k in range(16):
            a = 2 * math.pi * k / 16
            rr = min(w, h) * 0.48
            fill.append([(cx + 0.35 * math.cos(a - 0.06), cz + 0.35 * math.sin(a - 0.06)),
                         (cx + rr * math.cos(a), cz + rr * math.sin(a)),
                         (cx + 0.35 * math.cos(a + 0.06), cz + 0.35 * math.sin(a + 0.06))])
    elif art == "halftone":
        for i in range(9):
            for j in range(5):
                rr = 0.06 + 0.16 * (j / 4)
                fill.append(circle_pts(x0 + w * (i + 0.5) / 9, z0 + h * (j + 0.5) / 5, rr, 16))
    elif art == "grid":
        for i in range(1, 8):
            lines.append(([(x0 + w * i / 8, z0), (x0 + w * i / 8, z1)], 0.015, False))
        for j in range(1, 5):
            lines.append(([(x0, z0 + h * j / 5), (x1, z0 + h * j / 5)], 0.015, False))
    elif art == "mountains":
        fill.append([(x0, z0), (x0 + w * 0.2, z0 + h * 0.55), (x0 + w * 0.35, z0 + h * 0.3), (x0 + w * 0.55, z0 + h * 0.85),
                     (x0 + w * 0.75, z0 + h * 0.4), (x0 + w * 0.85, z0 + h * 0.6), (x1, z0 + h * 0.2), (x1, z0)])
    elif art == "keys":
        n = 7
        for k in range(n):
            a = x0 + w * k / n
            lines.append(([(a, z0), (a, z1)], 0.02, False))
            if k % 7 not in (0, 3):
                fill.append([(a - 0.18, z1), (a + 0.18, z1), (a + 0.18, z0 + h * 0.4), (a - 0.18, z0 + h * 0.4)])
        lines.append(([(x0, z0), (x1, z0), (x1, z1), (x0, z1)], 0.03, True))
    elif art == "diamond":
        lines.append(([(cx, z1), (x1, cz), (cx, z0), (x0, cz)], 0.06, True))
    elif art == "arrows":
        for k in range(3):
            a = x0 + w * (0.2 + 0.3 * k)
            fill.append([(a + 0.6, cz + 0.6), (a, cz), (a + 0.6, cz - 0.6), (a + 0.6, cz - 0.25), (a + 0.3, cz),
                         (a + 0.6, cz + 0.25)])
    else:
        raise ValueError(art)
    if fill:
        ra.poly_curve("art", fill, y, mat, fill=True, extrude=0.004)
    for pts, width, cyclic in lines:
        ob = ra.poly_curve("art_line", [pts], y, mat, bevel=width, cyclic=cyclic)
        ob.data.bevel_resolution = 1


GLYPH_SCALE = 0.042     # cm per glyph unit below which the lines thin with the glyph (a box too small for it)
GLYPH_MAX = 0.075       # cm per glyph unit at most: a big pedal's glyph no bigger than a compact's
GLYPH_LINE = 0.105      # half the width of its lines, cm: thick, the same on every pedal
GLYPH_INSET = 0.15      # the margin kept inside the glyph's box, cm


def draw_glyph(glyph, box, y, mat):
    """A block type's glyph (src/ui/BlockGlyphs.cpp, dumped to glyphs.json by dump_glyphs.cpp) as a flat printed decal
    (owner, 2026-12-10: flat, black, thick lines) centred in `box` (x0, z0, x1, z1) on the face plane y, as big as the
    box allows (owner, 2026-12-10: number 13 of the glyph experiments, filling the space between the name and the
    footswitch) up to GLYPH_MAX, its lines the same width on every pedal: its strokes as thick lines with round ends,
    its dots as discs. The glyphs fill about x 26..98, y 74..122 of a 124x200 frame, y down."""
    x0, z0, x1, z1 = box
    w, h = x1 - x0, z1 - z0
    if w <= 0.5 or h <= 0.5:
        return
    xs = [p[0] for st in glyph["strokes"] for p in st] + [d[0] for d in glyph["dots"]]
    ys = [p[1] for st in glyph["strokes"] for p in st] + [d[1] for d in glyph["dots"]]
    gx0, gx1, gy0, gy1 = min(xs), max(xs), min(ys), max(ys)
    room = 2 * (GLYPH_INSET + GLYPH_LINE)
    k = min(GLYPH_MAX, (w - room) / max(gx1 - gx0, 1e-3), (h - room) / max(gy1 - gy0, 1e-3))
    width = GLYPH_LINE * min(1.0, k / GLYPH_SCALE)
    cx, cz, gcx, gcy = (x0 + x1) / 2, (z0 + z1) / 2, (gx0 + gx1) / 2, (gy0 + gy1) / 2

    def at(px, py):
        return (cx + (px - gcx) * k, cz - (py - gcy) * k)

    for st in glyph["strokes"]:
        if len(st) < 2:
            continue
        closed = len(st) > 2 and abs(st[0][0] - st[-1][0]) < 1e-3 and abs(st[0][1] - st[-1][1]) < 1e-3
        pts = [at(*p) for p in (st[:-1] if closed else st)]
        ob = ra.poly_curve("glyph_line", [pts], y, mat, bevel=width, cyclic=closed)
        ob.data.bevel_resolution = 4
        ob.data.use_fill_caps = True
        ob.scale = (1, 1, 0.04)   # the tube pressed flat onto the face: a printed line
        if not closed:            # round ends
            for px, pz in (pts[0], pts[-1]):
                cap = ra.poly_curve("glyph_cap", [circle_pts(px, pz, width, 24)], y, mat, fill=True, extrude=0.002)
    discs = [circle_pts(*at(d[0], d[1]), max(d[2] * k, width * 1.25), 28) for d in glyph["dots"]]
    for disc in discs:   # one object each: overlapping discs in one curve would cut holes
        ra.poly_curve("glyph_dot", [disc], y, mat, fill=True, extrude=0.002)


# ---- the pedal ------------------------------------------------------------------------------------------------------


DI_ZONE = 4.6     # a DI box's zone at the bottom: its footswitch with the LED over it, the glyph beside them
GLYPH_ROOM = 2.2   # the height kept for the glyph decal between the name and the footswitch, gaps included


def fit_knob_radius(fam, kr, nrows, L, top_margin, name_h, glyph=False):
    """Shrinks the knobs so their rows, their names, the LED and the block's name fit above the footswitch (two rows
    of knobs on a short enclosure pushed the name onto it), and the glyph decal too (two rows left it no room)"""
    led = 0.35 + 0.6 + 0.45          # the gap above the LED, the LED, the gap below it
    if fam in TREADLES + ("plate", "plastic"):
        return kr                    # knobs at the heel / the plate's switch fits itself to what's left
    if fam in DI_FAMILIES:
        below = DI_ZONE + 0.4 + name_h + 0.35   # the footswitch, LED and glyph's zone, the name, the gaps
    elif fam == "screamer":
        below = 5.0 + 0.3 + 0.35 + name_h
    elif fam == "round":
        below = 3.4 + 0.95 + 1.0 + 0.3 + name_h
    else:
        fz = {"big": 2.9, "mini": 2.1, "barrow": 2.4}.get(fam, 2.6)
        below = fz + 0.95 + 0.5 + name_h + (0.0 if fam == "big" else led) + (GLYPH_ROOM - 0.5 if glyph else 0.0)
    room = L - top_margin - below
    return min(kr, room / (3.05 + 3.5 * (nrows - 1)))


def build_pedal(spec, tex, cache):
    """A pedal and its render_amp.Head (what the passes change: the pointers, the LED; the footswitch and name box)"""
    if spec["family"] == "rack":
        return build_rack(spec, tex, cache)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    fam = spec["family"]
    F = FAMILIES[fam]
    W, L, T = F["W"], F["L"], F["T"]
    face = -T / 2
    maker = MAKERS[spec["maker"]]
    mats = dict(
        chrome=ra.principled("chrome", (0.92, 0.92, 0.94), metallic=1.0, roughness=0.07),
        satin=ra.principled("satin", (0.75, 0.75, 0.78), metallic=1.0, roughness=0.22),
        knob_black=ra.principled("knob_black", hex_rgb("040404"), roughness=0.3, coat=0.3),
    )
    paint = gc.finish_material("paint", spec["paint"], spec.get("finish", "gloss"), tex, spec.get("bright", 1.0))
    ink = gc.plain("ink", spec["ink"], 0.45)
    art_mat = gc.plain("artink", spec.get("art_color", spec["ink"]), 0.4, metallic=0.5 if spec.get("art_metal") else 0)
    rubber = gc.finish_material("rubber", "1a1a1a", "matte", tex)
    hole = ra.principled("hole", (0.002, 0.002, 0.002), roughness=0.9)
    plastic = gc.plain("plastic", "080808", 0.5)
    head = ra.Head()
    printed = face - 0.003

    # ---- the enclosure
    if fam == "round":
        R = W / 2
        bpy.ops.mesh.primitive_cylinder_add(radius=R, depth=T, vertices=128, location=(0, 0, R),
                                            rotation=(math.pi / 2, 0, 0))
        body = ra.named("enclosure", paint)
        mod = body.modifiers.new("bevel", "BEVEL")
        mod.width = 0.8
        mod.segments = 6
        bpy.ops.object.shade_auto_smooth(angle=math.radians(30))
        ra.cyl("rim", R + 0.05, 0.3, 0, T / 2 - 0.6, R, mats["chrome"], verts=128, bevel=0.1)
    else:
        ra.box("enclosure", (W, T, L), (0, 0, L / 2), F["bevel"], paint, segments=6)

    nsl = spec.get("sliders", 0)
    if spec["n"] == 0 or nsl:
        rows = []   # a rocker: no knobs (owner, 2026-12-10); sliders instead of knobs
    else:
        rows = KNOB_ROWS.get(fam, KNOB_ROWS["compact"])[spec["n"]] if fam not in ("wedge", "plastic", "volume") else \
            KNOB_ROWS[{"wedge": "compact", "plastic": "plate", "volume": "treadle"}[fam]][spec["n"]]
    side = fam == "sidetreadle"
    Wt = SIDE_TREADLE_W if side else W      # the treadle's part of the width, and its centre
    xt = -W / 2 + Wt / 2 if side else 0.0
    xs = (W / 2 + (-W / 2 + Wt)) / 2        # a sidetreadle's column
    kfam = fam
    kr = spec.get("knob_r") or knob_radius(kfam, rows, W if fam != "round" else W * 0.62)
    top_margin = {"di": 1.1, "diwide": 1.1, "ditall": 1.1, "plate": 0.95, "plastic": 1.1, "big": 1.3, "round": 3.6, "treadle": 0, "volume": 0}.get(fam, 1.0)
    kr = fit_knob_radius(fam, kr, len(rows), L, top_margin, spec.get("name_h") or min(0.95, W * 0.13),
                         bool(spec.get("glyph")) and fam not in ("round", "sidetreadle"))

    # ---- the layout, top down: knobs, their names (the UI's), the LED, the name (the UI's), graphics, footswitch
    knob_rows_z = []
    if side:
        z = L - 3.2 - kr
        for k in range(len(rows)):
            knob_rows_z.append(z)
            z -= kr * 3.7
    elif fam in TREADLES:
        knob_rows_z = [4.3] if rows else []
    else:
        z = L - top_margin - kr
        for k in range(len(rows)):
            knob_rows_z.append(z)
            z -= kr * 3.5
    labels_bottom = knob_rows_z[-1] - kr * 2.05 if knob_rows_z else L
    sliders_at = []
    if nsl:
        # the tracks across the top, their names (the UI's) under them; the LED goes above them (led_pos "top"), so
        # the room the layout below keeps for it under the controls is theirs
        pitch = (W - 1.0) / nsl
        st = L - SLIDER_TOP
        sb = st - SLIDER_LEN
        sliders_at = [((k - (nsl - 1) / 2) * pitch, st, sb) for k in range(nsl)]
        labels_bottom = sb - 0.6 + (0.35 + 2 * 0.3 + 0.45)
    name_h = spec.get("name_h") or min(0.95, W * 0.13)
    led_r = 0.3
    fs_r = 0.95
    led_at = None
    if fam in ("plate", "plastic"):
        name_z = labels_bottom - 0.25 - name_h / 2
        led_at = (-W / 2 + 0.85, name_z)
        name_box = (-W / 2 + 1.5, W / 2 - 0.7)
        plate_top = name_z - name_h / 2 - 0.35
        fs_at = ((0, plate_top / 2 + 0.2), min(W / 2 - 0.6, plate_top / 2 - 0.3))
        art_box = (-W / 2 + 0.75, 3.8, W / 2 - 0.75, plate_top - 0.4)
    elif fam in DI_FAMILIES:
        # the name under the knobs; below it the footswitch to one side (spec["fs_side"], 1 right, -1 left) with the
        # LED over it, the glyph across from them, and spec["toggles"] mini toggles in a column at the outer edge
        sd = spec.get("fs_side", 1)
        name_z = labels_bottom - 0.35 - name_h / 2
        name_box = (-W / 2 + 0.6, W / 2 - 0.6)
        zone_top = name_z - name_h / 2 - 0.4
        fx, fz = sd * (W / 2 - 2.1), 2.4
        fs_at = ((fx, fz), fs_r)
        led_at = (fx, min(fz + fs_r + 1.0, zone_top - 0.45))
        inner = fx - sd * 1.75
        ntog = min(spec.get("toggles", 0), max(0, int((zone_top - 0.9) / 1.25)))
        outer = -sd * (W / 2 - (2.0 if ntog else 0.6))
        art_box = (min(inner, outer), 0.9, max(inner, outer), zone_top)
        toggles_at = [(-sd * (W / 2 - 1.15), zone_top - 0.55 - k * 1.25) for k in range(ntog)]
    elif fam == "screamer":
        led_at = (-W / 2 + 1.05, L - 0.85)
        name_z = labels_bottom - 0.35 - name_h / 2
        name_box = (-W / 2 + 0.7, W / 2 - 0.7)
        fs_at = ((0, 2.6), 2.0)
        art_box = (-W / 2 + 0.6, 5.0, W / 2 - 0.6, name_z - name_h / 2 - 0.3)
    elif side:
        # the column (owner, 2026-12-10, after a real Whammy's photo): the knobs, the name, and near the bottom a big
        # stomp switch with the LED just above it (the treadle runs the whole length, so the name left the heel)
        name_h = 0.62
        name_z = labels_bottom - 0.45 - name_h / 2
        name_box = (xs - (W - Wt) / 2 + 0.6, xs + (W - Wt) / 2 - 0.6)
        fs_at = ((xs, 3.6), fs_r * SIDE_SWITCH_SCALE)
        led_at = (xs, 3.6 + fs_r * SIDE_SWITCH_SCALE + 1.0)
        art_box = None
    elif fam in TREADLES:
        # a rocker: the LED and the name on the heel plate; the toe is the switch
        led_at = (0, 4.65)
        name_z = 2.5
        name_h = 0.62
        name_box = (-W / 2 + 1.0, W / 2 - 1.0)
        fs_at = ((0, L - 5.5), 3.2)
        art_box = None
    elif fam == "round":
        R = W / 2
        name_z = labels_bottom - 0.3 - name_h / 2
        name_box = (-R * 0.55, R * 0.55)
        fs_at = ((0, 3.4), fs_r)
        led_at = (0, (name_z - name_h / 2 + fs_at[0][1] + fs_r) / 2 + 0.1)
        art_box = None
    else:
        led_at = (0, labels_bottom - 0.35 - led_r)
        name_z = led_at[1] - led_r - 0.45 - name_h / 2
        name_box = (-W / 2 + 0.6, W / 2 - 0.6)
        fz = {"big": 2.9, "mini": 2.1, "barrow": 2.4}.get(fam, 2.6)
        fs_at = ((0, fz), fs_r)
        art_box = (-W / 2 + 0.5, fz + fs_r + 0.55, W / 2 - 0.5, name_z - name_h / 2 - 0.35)
        if fam == "big":
            led_at = (W / 2 - 1.6, fz)
    if (spec.get("led_pos") == "top" or nsl) and fam not in ("plate", "plastic", "round") + TREADLES:
        led_at = (0, L - 0.75)
    if spec.get("knob_offset"):
        knob_rows_z = [zz - spec["knob_offset"] for zz in knob_rows_z]

    # knobs
    i = 0
    for zk, n in zip(knob_rows_z, rows):
        span = W - 1.2 if fam != "round" else W * 0.62
        pitch = min(span / n, kr * 3.1)
        for k in range(n):
            kx = (k - (n - 1) / 2) * pitch if not side else xs
            kz = zk
            if fam == "round" and n == 3 and k == 1:
                kz += 0.8
            kface = face - 0.18 if fam in ("treadle", "volume") else face   # on the heel plate
            head.pointers.append(pedal_knob(spec, i, kx, kface, kz, kr, mats))
            head.knob_centres.append((kx, kface, kz))
            i += 1
    head.knob_radius = kr

    # sliders
    if sliders_at:
        build_sliders(spec, head, sliders_at, pitch, face, printed, mats, plastic, hole, ink)

    # the panel under the plate pedals' knobs is the body; the plate itself
    if fam in ("plate", "plastic"):
        pw = W - 0.55
        ph = plate_top - 0.3
        plate_mat = paint if fam == "plate" else gc.finish_material("plate", spec.get("plate", spec["paint"]),
                                                                    spec.get("plate_finish", "satin"), tex)
        ra.box("plate", (pw, 0.6, ph), (0, face - 0.25, 0.3 + ph / 2), 0.35 if fam == "plate" else 0.7, plate_mat, 4)
        ra.box("plate_gap", (pw + 0.12, 0.2, 0.12), (0, face - 0.02, plate_top), 0.04, hole, 2)
        ra.box("pad", (pw - 1.2, 0.3, 1.5), (0, face - 0.6, 1.5), 0.25, rubber, 3)
        ribs = []
        for k in range(5):
            zz = 0.95 + k * 0.28
            ribs.append([(-pw / 2 + 0.85, zz), (pw / 2 - 0.85, zz), (pw / 2 - 0.85, zz + 0.1), (-pw / 2 + 0.85, zz + 0.1)])
        ra.poly_curve("ribs", ribs, face - 0.76, plastic, fill=True, extrude=0.02)
        plate_face = face - 0.55
    elif fam == "screamer":
        (sx, sz), _ = fs_at
        ra.box("switch_frame", (5.6, 0.4, 3.9), (sx, face - 0.1, sz), 0.4, hole, 3)
        ra.box("switch", (5.2, 0.7, 3.5), (sx, face - 0.3, sz), 0.45,
               gc.finish_material("switch", spec.get("switch_color", spec["paint"]), "satin", tex, 0.8), 4)
        for k in range(6):
            ra.box("switch_rib", (4.2, 0.06, 0.08), (sx, face - 0.66, sz - 1.2 + k * 0.48), 0.02, hole, 1)
    elif fam in TREADLES:
        # the treadle runs the whole length, end to end (owner, 2026-12-10, with photos of a real wah and Whammy: the
        # blank heel looked strange), its axle about a third of the way up (was at the board's lower end); one with
        # knobs at its heel keeps the heel plate showing
        heel_knobs = bool(rows) and not side
        tw, tz0, tz1 = Wt - 0.9, 6.0 if heel_knobs else 0.3, L - (0.7 if heel_knobs else 0.3)
        axle_z = tz0 + 1.6 if heel_knobs else tz0 + (tz1 - tz0) * TREADLE_AXLE
        lift = 0.0 if heel_knobs else TREADLE_LIFT
        head.treadle_axle = (xt, face - 0.05 - lift, axle_z)
        head.treadle_lift = lift
        tmat = paint if not spec.get("treadle_chrome") else mats["chrome"]
        ra.box("treadle", (tw, 1.0, tz1 - tz0), (xt, face - 0.55 - lift, (tz0 + tz1) / 2), 0.5, tmat, 4)
        rw = tw - (2.0 if fam == "treadle" else 1.2)
        rub = ra.tolex_material(tex["rubber-treadle"], (0.9, 0.9, 0.9), 6.0)
        ra.box("rubber", (rw, 0.3, tz1 - tz0 - 4.4), (xt, face - 1.1 - lift, (tz0 + tz1) / 2 - 0.6), 0.3, rub, 3)
        for sx in (-1, 1):   # the rails the treadle rocks on, showing along its sides
            ra.box("rail", (0.35, 0.5 + lift, tz1 - tz0 - 1.0), (xt + sx * (tw / 2 + 0.05), face - 0.3 - lift / 2,
                                                                (tz0 + tz1) / 2), 0.15,
                   mats["chrome"], 3)
        ra.box("axle", (Wt + 0.3, 0.9, 0.9), (xt, face - 0.2 - lift, axle_z), 0.4, mats["chrome"], 4)
        ra.box("heel", (Wt - 0.8, 0.2, 5.4), (xt, face - 0.08, 3.0), 0.2,
               gc.finish_material("heel", spec.get("heel", "1a1a1c"), "satin", tex), 2)

    # graphics: the block type's glyph from the alien look as a decal (owner, 2026-12-10), in the graphics' place (a
    # frame, border or pinstripe, stays round it); else the pedal's own graphics
    frame_art = spec.get("art") in ("border", "pinstripe")
    if art_box and spec.get("glyph"):
        y_art = (plate_face - 0.003) if fam in ("plate", "plastic") else printed
        draw_glyph(spec["glyph"], art_box, y_art, art_mat)
        if frame_art:
            draw_art(spec["art"], (0, 0, 0, 0), printed, art_mat, W, L, fs_at)
    elif art_box and spec.get("art"):
        y_art = (plate_face - 0.003) if fam in ("plate", "plastic") else printed
        draw_art(spec["art"], art_box, y_art, art_mat, W, L if fam not in ("plate", "plastic") else plate_top, fs_at)
    elif spec.get("art") in ("border", "pinstripe") and fam not in ("round",):
        draw_art(spec["art"], (0, 0, 0, 0), printed, art_mat, W, L, fs_at)

    # a DI box's mini toggles (for looks: pad, ground lift, ...), each a hex nut, a bushing and a bat flipped up or down
    if fam in DI_FAMILIES:
        for k, (tx, tz) in enumerate(toggles_at):
            ra.cyl("toggle_nut", 0.42, 0.22, tx, face, tz, mats["chrome"], verts=6, bevel=0.04, smooth_angle=20)
            ra.cyl("toggle_bush", 0.26, 0.42, tx, face - 0.22, tz, mats["satin"], verts=32)
            up = 1 if (k + spec.get("toggle_flip", 0)) % 2 == 0 else -1
            bpy.ops.mesh.primitive_cylinder_add(radius=0.09, depth=1.0, vertices=24,
                                                location=(tx, face - 0.64 - 0.45, tz + up * 0.21),
                                                rotation=(math.pi / 2 - up * math.radians(25), 0, 0))
            ra.named("toggle_bat", mats["chrome"])
            bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
            bpy.ops.mesh.primitive_uv_sphere_add(radius=0.13, location=(tx, face - 0.64 - 0.9, tz + up * 0.42))
            ra.named("toggle_tip", mats["chrome"])
            bpy.ops.object.shade_smooth()

    # the LED (none on a rocker, owner 2026-12-10: just the treadle)
    rocker = fam in ("treadle", "volume") and spec["n"] == 0
    led = hex_rgb(spec.get("led", "ff2a1a"))
    if rocker:
        head.lamp = None
        head.on_box = None
    else:
        lx, lz = led_at
        ly = face - (0.18 if fam in ("treadle", "volume") else 0)   # a rocker's on its heel plate
        lr = led_r * (1.5 if spec.get("led_style") == "jewel" else 1.0)
        if spec.get("led_style") == "jewel":
            ra.cyl("led_bezel", lr, 0.35, lx, ly, lz, mats["chrome"], bevel=0.08)
            bpy.ops.mesh.primitive_ico_sphere_add(radius=lr * 0.78, subdivisions=2, location=(lx, ly - 0.35, lz))
        else:
            ra.cyl("led_bezel", lr, 0.25, lx, ly, lz, mats["chrome"], bevel=0.05)
            bpy.ops.mesh.primitive_uv_sphere_add(radius=lr * 0.7, location=(lx, ly - 0.22, lz))
        lens = ra.named("led", ra.lamp_material(led, False))
        lens.scale = (1, 0.8, 1)
        ld = bpy.data.lights.new("led_light", "POINT")
        ld.energy = 0.0
        ld.color = led
        ld.shadow_soft_size = 0.2
        lo = bpy.data.objects.new("led_light", ld)
        lo.location = (lx, ly - 0.8, lz)
        bpy.context.collection.objects.link(lo)
        head.lamp = lens
        head.lamp_light = lo
        head.lamp_centre = ((lx, ly, lz), lr)
        head.on_box = (lx - 1.3, lz - 1.3, lx + 1.3, lz + 1.3)

    # the footswitch
    (fx, fz), fr = fs_at
    if fam not in ("plate", "plastic", "screamer", "treadle", "volume"):   # (a sidetreadle's in its column)
        style = spec.get("switch", "stomp")
        spots = [fx]
        if spec.get("second_switch") and fam in ("wide", "big"):   # a second one, for looks; the right one works
            fx = W / 2 - 2.0
            spots = [-fx, fx]
            fs_at = ((fx, fz), fr)
        for k, sx in enumerate(spots):
            if style == "soft":   # a big rubber cap over the switch
                ra.cyl(f"fs_washer{k}", 1.0, 0.06, sx, face, fz, mats["satin"], bevel=0.02)
                ra.cyl(f"fs_cap{k}", 0.9, 1.0, sx, face - 0.06, fz, gc.plain("fs_rubber", "121212", 0.8), bevel=0.35)
            else:
                q = SIDE_SWITCH_SCALE if side else 1.0   # a sidetreadle's bigger stomp switch
                ra.cyl(f"fs_washer{k}", 0.95 * q, 0.06, sx, face, fz, mats["satin"], bevel=0.02)
                ra.cyl(f"fs_nut{k}", 0.82 * q, 0.32 * q, sx, face - 0.06, fz, mats["chrome"], verts=6, bevel=0.06 * q,
                       smooth_angle=20)
                ra.cyl(f"fs_bush{k}", 0.6 * q, 0.62 * q, sx, face - 0.06, fz, mats["satin"], verts=48)
                ra.cyl(f"fs_button{k}", 0.5 * q, 1.15 * q, sx, face - 0.06, fz, mats["chrome"], bevel=0.2 * q)
    head.switch = ((fx, face, fz), fr)

    # the maker's lettering
    mfont = gc.font(cache, maker["font"])
    msize = 0.6 * maker["size"] * (Wt / 6.8) ** 0.5
    if fam in ("plate", "plastic"):
        mz, my = 3.1, plate_face - 0.003
        mx = -W / 2 + 0.95
        word = ra.text(spec["maker"], mfont, msize, mx, my, mz, ink, align="LEFT", spacing=maker["spacing"],
                       name="maker")
    elif fam == "screamer":   # top right, across from the LED: the middle is the glyph's (owner, 2026-12-10)
        word = ra.text(spec["maker"], mfont, msize * 0.8, W / 2 - 0.75, printed, L - 0.85, ink, align="RIGHT",
                       spacing=maker["spacing"], name="maker")
    elif fam in TREADLES:
        word = ra.text(spec["maker"], mfont, msize * 1.5, xt, face - 1.1 - head.treadle_lift, L - 2.6, ink, extrude=0.04,
                       spacing=maker["spacing"], name="maker")
    elif fam == "round":
        word = ra.text(spec["maker"], mfont, msize * 1.6, 0, printed, W - 1.6, ink, spacing=maker["spacing"],
                       name="maker")
    else:
        mz = (fs_at[0][1] - fs_r) / 2 + 0.05 if fam != "big" else 1.1
        word = ra.text(spec["maker"], mfont, msize, 0, printed, max(mz, 0.75), ink, spacing=maker["spacing"],
                       name="maker")
    if ra.text_width(word) > Wt * 0.6:
        word.data.size *= Wt * 0.6 / ra.text_width(word)

    # jacks on the sides and the DC socket on top (pedals that have them showing)
    if fam not in ("round",) + TREADLES:
        jz = L - 4.2
        for sx in (-1, 1):
            _cyl_x("jack_nut", 0.62, sx * 0.3, sx * W / 2, 0, jz, mats["chrome"], verts=6, bevel=0.04)
            _cyl_x("jack_ring", 0.45, sx * 0.55, sx * W / 2, 0, jz, mats["chrome"], bevel=0.04)
        ra.box("dc", (1.3, 1.3, 0.9), (0, 0, L + 0.35), 0.15, plastic, 2)

    # a treadle rocked (spec["rock"], degrees, positive toe up: render_lineup.py's frames): the board, its rubber and
    # its lettering turn about the axle; heel down unless told (the pedal's own image: the toe at its highest, so the
    # image's crop holds every frame)
    head.face_y = face
    if fam in TREADLES:
        head.camera_tilt = TREADLE_TILT
    rock = spec.get("rock", ROCK_HEEL if head.treadle_lift else 0.0)
    if rock and head.treadle_axle:
        piv = bpy.data.objects.new("treadle_pivot", None)
        bpy.context.collection.objects.link(piv)
        piv.location = head.treadle_axle
        bpy.context.view_layer.update()
        for ob in list(scene.objects):
            if ob.name.split(".")[0] in ("treadle", "rubber", "maker"):
                mw = ob.matrix_world.copy()
                ob.parent = piv
                ob.matrix_world = mw
        piv.rotation_euler = (math.radians(rock), 0, 0)
        bpy.context.view_layer.update()

    nx0, nx1 = name_box
    head.name_box = None if rocker else (nx0, name_z - name_h / 2, nx1, name_z + name_h / 2)
    return scene, head


def build_sliders(spec, head, sliders_at, pitch, face, printed, mats, plastic, hole, ink, cap=SLIDER_CAP,
                  plate=0.34, dividers=()):
    """Sliders (x, top z, bottom z of each track): a black plate with the slot in it, ticks between them, and the cap
    (which moves: the UI draws it where the control is, from the "pointer" pass; head.sliders gets each cap centre's
    travel, top to bottom). `dividers`: x of printed lines splitting the bank (the rack's Level from its bands)"""
    cw, ch = min(cap[0], pitch - 0.2), cap[1]
    white = gc.plain("slider_line", spec.get("line", "f4f4f4"), 0.4)
    head.sliders = []
    ticks = []
    for k, (sx, st, sb) in enumerate(sliders_at):
        h = st - sb
        cz = (st + sb) / 2
        ra.box(f"slider_plate{k}", (plate, 0.08, h + 0.3), (sx, face - 0.02, cz), plate * 0.35, plastic, 3)
        ra.box(f"slider_slot{k}", (plate * 0.32, 0.05, h), (sx, face - 0.04, cz), 0.04, hole, 2)
        capob = ra.box(f"slider_cap{k}", (cw, 0.62, ch), (sx, face - 0.41, cz), min(0.07, ch * 0.2),
                       mats["knob_black"], 3)
        line = ra.box(f"slider_line{k}", (cw * 0.84, 0.03, max(0.05, ch * 0.16)), (sx, face - 0.735, cz), 0.0, white)
        head.pointers.append([capob, line])
        head.knob_centres.append((sx, face - 0.72, cz))
        top, bottom = st - ch / 2 - 0.05, sb + ch / 2 + 0.05
        head.sliders.append((sx, top, bottom))
        gap = sliders_at[k + 1][0] - sx if k + 1 < len(sliders_at) else pitch
        prev = sx - sliders_at[k - 1][0] if k > 0 else pitch
        for edge in ((-1, 1) if k == 0 else (1,)):   # the scale, between the tracks and at both ends
            tx = sx + edge * (gap if edge > 0 else prev) / 2
            if k == 0 and edge == -1:
                tx = sx - pitch / 2 + 0.05
            if k == len(sliders_at) - 1:
                tx = min(tx, sx + pitch / 2 - 0.05)
            if any(abs(tx - d) < 0.3 for d in dividers):
                continue
            tick = min(0.11, pitch * 0.15)
            for t in range(5):
                tz = top + (bottom - top) * t / 4
                half = tick if t == 2 else tick * 0.55
                ticks.append([(tx - half, tz - 0.018), (tx + half, tz - 0.018), (tx + half, tz + 0.018),
                              (tx - half, tz + 0.018)])
    for d in dividers:
        z0, z1 = sliders_at[0][2] - 0.2, sliders_at[0][1] + 0.2
        ticks.append([(d - 0.02, z0), (d + 0.02, z0), (d + 0.02, z1), (d - 0.02, z1)])
    ra.poly_curve("slider_ticks", ticks, printed, ink, fill=True, extrude=0.002)
    head.knob_radius = cw * 0.62   # the cap's square: the pointer pass cuts 2.05x this round its centre


RACK_EAR = 1.9   # a rack unit's ears, each side, cm


def build_rack(spec, tex, cache):
    """A 2U rack unit (owner, 2026-12-11: the 15-band EQ): a 19-inch front panel with its ears and screws, on the left
    the glyph over the block's name (the UI's) with the LED and the bypass button beside them, and spec["sliders"]
    sliders across the rest, the last (Level) set apart"""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    F = FAMILIES["rack"]
    W, L, T = F["W"], F["L"], F["T"]
    face = -T / 2
    printed = face - 0.003
    mats = dict(
        chrome=ra.principled("chrome", (0.92, 0.92, 0.94), metallic=1.0, roughness=0.07),
        satin=ra.principled("satin", (0.75, 0.75, 0.78), metallic=1.0, roughness=0.22),
        knob_black=ra.principled("knob_black", hex_rgb("040404"), roughness=0.3, coat=0.3),
    )
    paint = gc.finish_material("paint", spec["paint"], spec.get("finish", "gloss"), tex, spec.get("bright", 1.0))
    ink = gc.plain("ink", spec["ink"], 0.45)
    art_mat = gc.plain("artink", spec.get("art_color", spec["ink"]), 0.4)
    hole = ra.principled("hole", (0.002, 0.002, 0.002), roughness=0.9)
    plastic = gc.plain("plastic", "080808", 0.5)
    head = ra.Head()

    # the panel, a chassis behind it (its edge shows), the ears' seams, the screws in their slots
    ra.box("enclosure", (W, T, L), (0, 0, L / 2), F["bevel"], paint, segments=3)
    ra.box("chassis", (W - 2 * RACK_EAR - 0.4, 6.0, L - 0.4), (0, T / 2 + 3.0, L / 2), 0.1,
           ra.principled("chassis", (0.03, 0.03, 0.035), metallic=0.6, roughness=0.5), 2)
    for sx in (-1, 1):
        ex = sx * (W / 2 - RACK_EAR)
        ra.box("ear_seam", (0.05, 0.04, L - 0.3), (ex, face - 0.005, L / 2), 0.0, hole)
        for zz in (1.27, L - 1.27):
            hx = sx * (W / 2 - RACK_EAR / 2)
            ra.box("rack_slot", (0.95, 0.06, 0.62), (hx, face - 0.01, zz), 0.3, hole, 4)
            ra.cyl("rack_screw", 0.42, 0.22, hx + sx * 0.12, face - 0.02, zz, mats["chrome"], bevel=0.12)
            ra.box("screw_cross", (0.5, 0.04, 0.08), (hx + sx * 0.12, face - 0.25, zz), 0.0, hole)
            ra.box("screw_cross", (0.08, 0.04, 0.5), (hx + sx * 0.12, face - 0.25, zz), 0.0, hole)

    # the left zone: the glyph, the name under it; the LED over the bypass button beside them
    x0 = -W / 2 + RACK_EAR + 0.6
    zone_r = x0 + 6.0
    bx = zone_r + 1.1
    name_h = 0.75
    name_box = (x0, 1.1, zone_r, 1.1 + name_h)
    if spec.get("glyph"):
        draw_glyph(spec["glyph"], (x0, 2.4, zone_r, L - 0.7), printed, art_mat)
    lz, fz, fr, lr = 6.6, 3.0, 0.75, 0.3
    ra.cyl("fs_washer", fr * 1.25, 0.06, bx, face, fz, mats["satin"], bevel=0.02)
    ra.cyl("fs_button", fr, 0.55, bx, face - 0.06, fz, mats["chrome"], bevel=0.2)
    head.switch = ((bx, face, fz), fr * 1.1)
    ra.cyl("led_bezel", lr, 0.25, bx, face, lz, mats["chrome"], bevel=0.05)
    bpy.ops.mesh.primitive_uv_sphere_add(radius=lr * 0.7, location=(bx, face - 0.22, lz))
    led = hex_rgb(spec.get("led", "ff2a1a"))
    lens = ra.named("led", ra.lamp_material(led, False))
    lens.scale = (1, 0.8, 1)
    ld = bpy.data.lights.new("led_light", "POINT")
    ld.energy = 0.0
    ld.color = led
    ld.shadow_soft_size = 0.2
    lo = bpy.data.objects.new("led_light", ld)
    lo.location = (bx, face - 0.8, lz)
    bpy.context.collection.objects.link(lo)
    head.lamp, head.lamp_light = lens, lo
    head.lamp_centre = ((bx, face, lz), lr)
    head.on_box = (bx - 1.3, lz - 1.3, bx + 1.3, lz + 1.3)
    ra.box("zone_seam", (0.04, 0.03, L - 1.6), (bx + 1.4, printed, L / 2), 0.0, ink)

    # the sliders: the bands, then Level a little apart
    n = spec["sliders"]
    s0, s1 = bx + 2.4, W / 2 - RACK_EAR - 0.9
    pitch = (s1 - s0) / (n - 1 + 0.6)
    st, sb = L - 0.9, 1.75
    xs = [s0 + pitch * k for k in range(n - 1)] + [s1]
    sliders_at = [(x, st, sb) for x in xs]
    build_sliders(spec, head, sliders_at, pitch, face, printed, mats, plastic, hole, ink, cap=(0.9, 0.5),
                  plate=0.5, dividers=((xs[-2] + xs[-1]) / 2,))
    head.face_y = face
    head.name_box = (name_box[0], name_box[1], name_box[2], name_box[3])
    return scene, head


def _cyl_x(name, r, length, x, y, z, mat, verts=48, bevel=0.0):
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=abs(length), vertices=verts,
                                        location=(x + length / 2, y, z), rotation=(0, math.pi / 2, 0))
    ob = ra.named(name, mat)
    if bevel:
        mod = ob.modifiers.new("bevel", "BEVEL")
        mod.width = bevel
        mod.segments = 2
        mod.limit_method = "ANGLE"
    bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
    return ob
