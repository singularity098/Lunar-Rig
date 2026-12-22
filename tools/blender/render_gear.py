# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Mockups of the rest of the real-gear look (owner, 2026-12-09): six compact pedals, six combos and six half stacks,
rendered like render_amp.py's Darksun heads (straight on, orthographic, transparent background, studio light) and laid
out on contact sheets. Mockups only: nothing is installed, no faces are written.

    python3 tools/blender/render_gear.py [pedals|combos|stacks ...] [--only ID ...] [--out DIR] [--samples N]
                                         [--preview]

Runs with Blender's Python module (pip install bpy; 5.x), Pillow and fontTools, like render_amp.py, whose builder,
materials and textures it reuses (the combos are its heads with the panel along the top and the grille below; the
half stacks its heads on a 4x12). Writes <id>.png per piece and <kind>-sheet.png per kind into --out.
"""
import argparse
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import render_amp as ra  # noqa: E402

hex_rgb = ra.hex_rgb
TOLEX_PHOTO = 0.03   # the tolex photo's mean albedo (linear): a coloured tolex divides by it


def tint(h, k=1.0):
    return tuple(c * k for c in hex_rgb(h))


def coloured_tolex(h):
    """A tint for tolex_material() that gives the vinyl the colour h"""
    return tuple(c / TOLEX_PHOTO for c in hex_rgb(h))


# ---- combos: render_amp's heads, taller, the panel along the top ---------------------------------------------------

LABELS = ("GAIN", "BASS", "MIDDLE", "TREBLE", "VOLUME")
COMBOS = {
    "dscombo-1": dict(name="HALO 30", code="DS-112", size=(58, 26, 46), panel_h=7.6, panel="black", ink="e8e8e8",
                    knob="line", knob_r=1.25, scale="numbers", piping="c8c8c8", corners="black", lamp="ff2a1a",
                    name_on_panel=True, labels=LABELS, line="f0f0f0", caption="1x12 combo, black, black panel"),
    "dscombo-2": dict(name="DAWN 15", code="DS-110", size=(42, 21, 36), panel_h=7.0, panel="aluminium", ink="141414",
                    knob="capped", knob_r=1.0, scale="dots", piping="b8b8b8", corners="none", lamp="ff2a1a",
                    name_on_panel=False, labels=LABELS, caption="1x10 practice combo, brushed panel"),
    "dscombo-3": dict(name="MERIDIAN 50", code="DS-212", size=(72, 27, 52), panel_h=8.2, panel="black", ink="e8e8e8",
                    knob="chrome", knob_r=1.35, scale="dots", piping="d0d0d0", corners="chrome", lamp="ff2a1a",
                    name_on_panel=True, labels=("GAIN", "BASS", "MIDDLE", "TREBLE", "MASTER"),
                    caption="2x12 combo, chrome corners"),
    "dscombo-4": dict(name="ZENITH 40", code="DS-C40", size=(62, 26, 48), panel_h=8.0, panel="gold", ink="161210",
                    knob="chicken", knob_r=1.0, scale="numbers", piping="c8a560", corners="none", lamp="ffa21a",
                    name_on_panel=True, labels=LABELS, tolex_tint=coloured_tolex("d6bf94"),
                    grille_tint=tint("c4492f", 1.7), logo="none", caption="1x12, cream tolex, oxblood grille"),
    "dscombo-5": dict(name="ABYSS 300", code="DS-115B", size=(60, 38, 62), panel_h=8.4, panel="black", ink="d8d8d8",
                    accent="e0201a", knob="line", knob_r=1.35, scale="dots", piping="9a9a9a", corners="black",
                    lamp="2a8cff", name_on_panel=True, labels=("GAIN", "LOW", "MID", "HIGH", "MASTER"),
                    line="e8251c", grille_tint=tint("6a6a6a"), caption="1x15 bass combo"),
    "dscombo-6": dict(name="EMBER 20", code="DS-R20", size=(56, 25, 45), panel_h=7.6, panel="aluminium",
                    ink="141414", knob="line", knob_r=1.2, scale="numbers", piping="c8c8c8", corners="chrome",
                    lamp="ff2a1a", name_on_panel=True, labels=LABELS, line="f0f0f0",
                    tolex_tint=coloured_tolex("7a0d10"), grille_tint=tint("3a3a3a"),
                    caption="1x12, red tolex, brushed panel"),
}
for _spec in COMBOS.values():
    _spec["layout"] = "combo"
    _spec["style_tags"] = ""


# ---- half stacks: a head on a 4x12 ----------------------------------------------------------------------------------

STACKS = {
    "dsstack-1": dict(head=dict(ra.MODELS["darksun-3"], size=(66, 25, 25)), cab=dict(size=(74, 36, 74)),
                    caption="Eclipse 50 on a black 4x12"),
    "dsstack-2": dict(head=dict(ra.MODELS["darksun-4"], size=(74, 26, 27)),
                    cab=dict(size=(76, 36, 76), corners="chrome"), caption="Eclipse 100, chrome corners"),
    "dsstack-3": dict(head=dict(ra.MODELS["darksun-5"], size=(70, 25, 26)),
                    cab=dict(size=(76, 36, 76), piping="b01812", grille_tint=tint("2a2a2a")),
                    caption="Umbra, red piping, black grille"),
    "dsstack-4": dict(head=dict(ra.MODELS["darksun-2"], size=(62, 23, 23)),
                    cab=dict(size=(66, 30, 62), corners="none", piping="b8b8b8"),
                    caption="Corona 20 on a 2x12"),
    "dsstack-5": dict(head=dict(ra.MODELS["darksun-6"], size=(64, 24, 25), tolex_tint=coloured_tolex("d6bf94"),
                              grille_tint=tint("c4492f", 1.7), corners="none", logo="none"),
                    cab=dict(size=(70, 34, 70), corners="none", piping="c8a560",
                             tolex_tint=coloured_tolex("d6bf94"), grille_tint=tint("c4492f", 1.7), logo="none"),
                    caption="Solstice 30, cream and oxblood"),
    "dsstack-6": dict(head=dict(ra.MODELS["darksun-3"], name="ABYSS 800", code="DS-800B", size=(70, 27, 26),
                              labels=("GAIN", "LOW", "MID", "HIGH", "MASTER"), lamp="2a8cff"),
                    cab=dict(size=(64, 40, 96), grille_tint=tint("6a6a6a"), bass=True),
                    caption="Abyss 800 bass head on an 8x10"),
}


def add_cab(cspec, tex, cache):
    """A speaker cabinet standing on the floor: tolex with a recessed front, grille cloth edged with piping, the badge
    centred near the top, corners and feet"""
    W, D, H = cspec["size"]
    FRONT = -D / 2
    FRAME, RECESS = 3.0, 1.4
    tolex = ra.tolex_material(tex["tolex"], cspec.get("tolex_tint"))
    chrome = ra.principled("cab_badge", (0.95, 0.95, 0.97), metallic=1.0, roughness=0.34)  # rough: it read dark
    piping = ra.principled("cab_piping", hex_rgb(cspec.get("piping", "c8c8c8")), metallic=0.85, roughness=0.28)
    black = ra.principled("cab_black", hex_rgb("030303"), roughness=0.3, coat=0.25)
    cab = ra.box("cab", (W, D, H), (0, 0, H / 2), 1.4, tolex, segments=8)
    rw, rh = W - 2 * FRAME, H - 2 * FRAME
    cutter = ra.box("cab_cutter", (rw, RECESS * 2, rh), (0, FRONT, H / 2), 0.0)
    boo = cab.modifiers.new("recess", "BOOLEAN")
    boo.object = cutter
    boo.operation = "DIFFERENCE"
    boo.solver = "EXACT"
    ra.apply_mods(cab)
    bpy.data.objects.remove(cutter)
    lip = cab.modifiers.new("lip", "BEVEL")
    lip.width = 0.35
    lip.segments = 4
    lip.limit_method = "ANGLE"
    lip.angle_limit = math.radians(50)
    lip.harden_normals = True
    cab.data.polygons.foreach_set("use_smooth", [True] * len(cab.data.polygons))
    cab.modifiers.new("wn", "WEIGHTED_NORMAL")
    back = FRONT + RECESS
    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, back - 0.01, H / 2), rotation=(math.pi / 2, 0, 0))
    grille = ra.named("cab_grille", ra.grille_material(tex["grille"], rw, rh,
                                                         cspec.get("grille_tint", (0.42, 0.42, 0.42))))
    grille.scale = (rw, rh, 1)
    inset = 0.3
    ra.poly_curve("cab_piping", [[(-rw / 2 + inset, FRAME + inset), (rw / 2 - inset, FRAME + inset),
                                  (rw / 2 - inset, H - FRAME - inset), (-rw / 2 + inset, H - FRAME - inset)]],
                  back - 0.24, piping, bevel=0.24)
    # the badge: the sun and DARKSUN, centred near the top
    font = ra.jost(cache, 600)
    bh = 3.0
    bz = H - FRAME - 3.2
    by = back - 0.4
    word = ra.text("DARKSUN", font, bh * 1.38, 0, by + 0.05, bz, chrome, extrude=0.14, bevel=0.03, spacing=1.12,
                   name="cab_badge")
    ww = ra.text_width(word)
    if cspec.get("logo", "sun") == "sun":
        r_out = bh * 0.62
        cx = -(ww + r_out * 2.6) / 2 + r_out
        word.location.x = cx + r_out * 1.6 + ww / 2
        ring = [(cx + r_out * 0.78 * math.cos(a), bz + r_out * 0.78 * math.sin(a))
                for a in (2 * math.pi * i / 48 for i in range(48))]
        ra.poly_curve("cab_sun_ring", [ring], by, chrome, bevel=r_out * 0.1)
        rays = []
        for i in range(12):
            a = 2 * math.pi * i / 12 + math.pi / 12
            a0, a1 = a - 0.11, a + 0.11
            rays.append([(cx + r_out * 0.95 * math.cos(a0), bz + r_out * 0.95 * math.sin(a0)),
                         (cx + r_out * 1.32 * math.cos(a), bz + r_out * 1.32 * math.sin(a)),
                         (cx + r_out * 0.95 * math.cos(a1), bz + r_out * 0.95 * math.sin(a1))])
        ra.poly_curve("cab_sun_rays", rays, by + 0.1, chrome, fill=True, extrude=0.08)
        disk = [(cx + r_out * 0.66 * math.cos(a), bz + r_out * 0.66 * math.sin(a))
                for a in (2 * math.pi * i / 48 for i in range(48))]
        ra.poly_curve("cab_sun_disk", [disk], by + 0.05, black, fill=True, extrude=0.06)
    corners = cspec.get("corners", "black")
    if corners != "none":
        cmat = (ra.principled("cab_corner_chrome", (0.85, 0.85, 0.87), metallic=1.0, roughness=0.16)
                if corners == "chrome" else black)
        cs = 6.0
        for sx in (-1, 1):
            for sy in (-1, 1):
                for top in (False, True):
                    ra.box("cab_corner", (cs, cs, cs), (sx * (W / 2 - cs / 2 + 0.3), sy * (D / 2 - cs / 2 + 0.3),
                                                        H - cs / 2 + 0.3 if top else cs / 2 - 0.3), 2.0, cmat, 6)
    for sx in (-1, 1):  # casters' wheels showing under the corners
        ra.cyl("cab_foot", 1.8, 1.6, sx * (W / 2 - 6), FRONT + 5, -0.6, black)
    return H


def build_stack(sspec, tex, cache):
    hspec = dict(sspec["head"])
    hspec.setdefault("style_tags", "")
    scene, head = ra.build(hspec, tex, cache)
    cspec = dict(sspec["cab"])
    for k in ("tolex_tint", "logo"):
        if k in hspec and k not in cspec:
            cspec[k] = hspec[k]
    lift = cspec["size"][2] + 0.95  # the head's feet stand on the cab
    for ob in list(scene.objects):
        ob.location.z += lift
    # and what the passes and the face know of the head
    head.knob_centres = [(x, y, z + lift) for x, y, z in head.knob_centres]
    (sx, sy, sz), sr = head.switch
    head.switch = ((sx, sy, sz + lift), sr)
    (lx, ly, lz), lr = head.lamp_centre
    head.lamp_centre = ((lx, ly, lz + lift), lr)
    x0, z0, x1, z1 = head.on_box
    head.on_box = (x0, z0 + lift, x1, z1 + lift)
    add_cab(cspec, tex, cache)
    return scene, head


# ---- pedals: compact die-cast boxes, standing up so the face looks at the camera (-y) ------------------------------

PEDALS = {
    "dspedal-1": dict(name="OVERDRIVE", paint="2f8f5b", ink="f4f4f0", knob="line", line="f0f0f0",
                    knobs=("DRIVE", "TONE", "LEVEL"), led="ff2a1a", caption="Overdrive, green"),
    "dspedal-2": dict(name="DISTORTION", paint="e8641c", ink="101010", knob="line", line="f0f0f0",
                    knobs=("DIST", "TONE", "LEVEL"), led="ff2a1a", caption="Distortion, orange"),
    "dspedal-3": dict(name="FUZZ", paint="b3161b", ink="f4f4f0", knob="capped", knobs=("VOLUME", "FUZZ"),
                    led="ff2a1a", knob_r=1.15, caption="Fuzz, red, spun caps"),
    "dspedal-4": dict(name="CHORUS", paint="6fb2dc", ink="0d1a26", knob="line", line="f0f0f0",
                    knobs=("RATE", "DEPTH"), led="ff2a1a", knob_r=1.1, caption="Chorus, sky blue"),
    "dspedal-5": dict(name="DELAY", paint="c4c8ce", metallic=0.85, ink="101010", knob="line", line="f0f0f0",
                    knobs=("TIME", "REPEATS", "MIX"), led="2a8cff", caption="Delay, silver"),
    "dspedal-6": dict(name="REVERB", paint="050505", ink="e8e8e8", knob="chrome", knobs=("DECAY", "TONE", "MIX"),
                    led="ffffff", caption="Reverb, deep black, chrome knobs"),
}


def cyl_x(name, r, length, x, y, z, mat, verts=48, bevel=0.0):
    """A cylinder along x, starting at x and reaching length further (negative: to the left)"""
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


def build_pedal(spec, cache, printed=True):
    """A pedal and its Head (render_amp.py's: what the passes change). printed: the knobs' names and the pedal's name
    printed on it (the mockups); without, the UI prints the names of whatever block shows it (owner, 2026-12-09: the
    knobs turn whatever the block's face knobs are)"""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    W, L, T = 7.2, 12.6, 3.4          # width (x), length (z), height off the floor (y, towards the camera)
    face = -T / 2
    font_label = ra.jost(cache, 620)
    font_bold = ra.jost(cache, 700)
    paint = ra.principled("paint", hex_rgb(spec["paint"]), metallic=spec.get("metallic", 0.25), roughness=0.42,
                          coat=0.7)
    if spec["paint"] == "050505":  # the deep black: matte, so it stays black
        paint = ra.principled("paint", hex_rgb("030303"), roughness=0.6, coat=0.15)
        ra.bsdf(paint).inputs["Specular IOR Level"].default_value = 0.3
    ink = ra.principled("ink", hex_rgb(spec["ink"]), roughness=0.45)
    chrome = ra.principled("chrome", (0.92, 0.92, 0.94), metallic=1.0, roughness=0.07)
    satin = ra.principled("satin", (0.75, 0.75, 0.78), metallic=1.0, roughness=0.22)
    knob_black = ra.principled("knob_black", hex_rgb("040404"), roughness=0.3, coat=0.3)
    hole = ra.principled("hole", (0.002, 0.002, 0.002), roughness=0.9)
    plastic = ra.principled("plastic", hex_rgb("080808"), roughness=0.5)

    # the enclosure: a die-cast box, its edges rounded, its top a little domed by the bevel
    ra.box("enclosure", (W, T, L), (0, 0, L / 2), 0.55, paint, segments=6)

    # knobs along the top
    head = ra.Head()
    names = spec["knobs"]
    n = len(names)
    kr = spec.get("knob_r", 0.8 if n > 2 else 1.0)
    zk = L - 2.4
    pitch = 2.25 if n > 2 else 3.3
    for i, lab in enumerate(names):
        kx = (i - (n - 1) / 2) * pitch
        kz = zk
        kspec = {"knob": spec["knob"], "line": spec.get("line", "f0f0f0")}
        head.pointers.append(ra.make_knob(kspec, i, kx, face, kz, kr, chrome, knob_black))
        head.knob_centres.append((kx, face, kz))
        if printed:
            ra.text(lab, font_label, 0.34, kx, face - 0.002, kz - kr - 0.5, ink, spacing=1.12, name="label")

    # the LED, the name, the maker
    led_z = zk - kr - 1.6
    led = hex_rgb(spec["led"])
    ra.cyl("led_bezel", 0.32, 0.25, 0, face, led_z, chrome, bevel=0.05)
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.22, location=(0, face - 0.22, led_z))
    lens = ra.named("led", ra.lamp_material(led, printed))
    lens.scale = (1, 0.8, 1)
    ld = bpy.data.lights.new("led_light", "POINT")
    ld.energy = 0.25 if printed else 0.0
    ld.color = led
    ld.shadow_soft_size = 0.2
    lo = bpy.data.objects.new("led_light", ld)
    lo.location = (0, face - 0.8, led_z)
    bpy.context.collection.objects.link(lo)
    name_z = led_z - 1.35
    if printed:
        name = ra.text(spec["name"], font_bold, 0.95, 0, face - 0.002, name_z, ink, spacing=1.08, name="name")
        if ra.text_width(name) > W - 1.2:
            name.data.size *= (W - 1.2) / ra.text_width(name)
    ra.text("DARKSUN", font_label, 0.32, 0, face - 0.002, led_z - 2.3, ink, spacing=1.6, name="maker")

    # the footswitch: a hex nut on a washer, the threaded bushing and the domed button
    fz = 2.7
    ra.cyl("fs_washer", 0.95, 0.06, 0, face, fz, satin, bevel=0.02)
    ra.cyl("fs_nut", 0.82, 0.32, 0, face - 0.06, fz, chrome, verts=6, bevel=0.06, smooth_angle=20)
    ra.cyl("fs_bush", 0.6, 0.62, 0, face - 0.06, fz, satin, verts=48)
    ra.cyl("fs_button", 0.5, 1.15, 0, face - 0.06, fz, chrome, bevel=0.2)

    # jacks: input on the right, output on the left (as pedals have them), the DC socket on top
    jz = L - 4.2
    for sx in (-1, 1):
        cyl_x("jack_nut", 0.62, sx * 0.3, sx * W / 2, 0, jz, chrome, verts=6, bevel=0.04)
        cyl_x("jack_ring", 0.45, sx * 0.55, sx * W / 2, 0, jz, chrome, bevel=0.04)
    ra.box("dc", (1.3, 1.3, 0.9), (0, 0, L + 0.35), 0.15, plastic, 2)
    ra.cyl("dc_hole", 0.32, 0.05, 0, 0, L + 0.3, hole)  # not seen head-on: the socket's opening faces up
    head.knob_radius = kr
    head.lamp = lens
    head.lamp_light = lo
    head.switch = ((0, face, fz), 0.95)
    head.lamp_centre = ((0, face, led_z), 0.32)
    head.on_box = (-1.3, led_z - 1.3, 1.3, led_z + 1.3)
    head.name_box = (-W / 2 + 0.6, name_z - 0.475, W / 2 - 0.6, name_z + 0.475)  # the name's font size high
    return scene, head


# ---- rendering ------------------------------------------------------------------------------------------------------

INFOS = []


def install(kind, mid, spec, args, tex, cache, out, width):
    """Renders a model's passes with render_amp.py's render_model() and installs them with its finish()"""
    ra.WIDTH_PX = width
    if kind == "pedals":
        spec = dict(spec, lamp=spec["led"], style_tags="", code="")

        def builder(s, t, c):
            return build_pedal(s, c, printed=False)
    elif kind == "stacks":
        spec = dict(spec, lamp=spec["head"]["lamp"], name=spec["head"]["name"], code=spec["head"]["code"],
                    style_tags="")

        def builder(s, t, c):
            return build_stack(s, t, c)
    else:
        builder = ra.build
    base_png, on_png, ptr_png, face = ra.render_model(mid, spec, args, tex, cache, builder)
    INFOS.append(ra.finish(mid, spec, base_png, on_png, ptr_png, face, out, not args.preview,
                           "pedal" if kind == "pedals" else "amp"))


def render_scene(scene, path, args, width_px):
    lo, hi = ra.scene_extent()
    centre = ((lo.x + hi.x) / 2, 0, (lo.z + hi.z) / 2)
    ra.WIDTH_PX = width_px
    ra.studio(scene, None, hi.x - lo.x, hi.z - lo.z, centre)
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 24 if args.preview else args.samples
    scene.cycles.use_denoising = True
    scene.render.film_transparent = True
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Punchy"
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "8"
    if args.preview:
        scene.render.resolution_percentage = 50
    ra.render(scene, path)


def sheet(kind, items, out, cache):
    """The renders side by side on the plugin's near-black, each scaled to its real size, with a caption"""
    from PIL import Image, ImageDraw, ImageFont
    ims = []
    for mid, spec, cm in items:
        im = Image.open(os.path.join(out, f"{mid}.png")).convert("RGBA")
        bb = im.getbbox()
        ims.append((im.crop(bb), spec["caption"], cm))
    target_h = 520 if kind != "stacks" else 900
    tallest = max(cm for _, _, cm in ims)
    scaled = []
    for im, cap, cm in ims:
        h = int(target_h * cm / tallest)
        scaled.append((im.resize((max(1, round(im.width * h / im.height)), h), Image.LANCZOS), cap))
    pad, cap_h = 60, 70
    cols = 3
    rows = [scaled[i:i + cols] for i in range(0, len(scaled), cols)]
    row_w = [sum(im.width for im, _ in r) + pad * (len(r) + 1) for r in rows]
    W = max(row_w)
    H = sum(max(im.height for im, _ in r) + cap_h + pad for r in rows) + pad
    canvas = Image.new("RGBA", (W, H), (10, 10, 12, 255))
    draw = ImageDraw.Draw(canvas)
    font = ImageFont.truetype(os.path.join(cache, "jost-620.ttf"), 26)
    y = pad
    for r, rw in zip(rows, row_w):
        rh = max(im.height for im, _ in r)
        x = (W - rw) // 2 + pad
        for im, cap in r:
            canvas.alpha_composite(im, (x, y + rh - im.height))
            tw = draw.textlength(cap, font=font)
            draw.text((x + (im.width - tw) / 2, y + rh + 22), cap, fill=(170, 170, 176, 255), font=font)
            x += im.width + pad
        y += rh + cap_h + pad
    path = os.path.join(out, f"{kind}-sheet.png")
    canvas.convert("RGB").save(path)
    return path


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument("kinds", nargs="*", default=["pedals", "combos", "stacks"])
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--out", default="gear-renders")
    ap.add_argument("--samples", type=int, default=192)
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--sheets-only", action="store_true")
    ap.add_argument("--install", action="store_true",
                    help="render the passes (knobs without pointers, the pointer, the lamp lit) and install them like "
                         "render_amp.py --install: resources/amps/ (combos, stacks), resources/pedals/, the parts in "
                         "resources/amps/parts/, the faces in src/ui/PedalFaces.cpp")
    args = ap.parse_args(argv)
    if args.install:
        sys.exit("render_gear.py: history; gear_lineup.py makes and installs the plugin's amps and cabinets (2026-12-22)")
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    cache = os.path.join(out, "cache")
    tex = ra.prepare_textures(cache)
    ra.jost(cache, 620)
    infos = []
    for kind in args.kinds or ["pedals", "combos", "stacks"]:
        table = {"pedals": PEDALS, "combos": COMBOS, "stacks": STACKS}[kind]
        items = []
        for mid, spec in table.items():
            if kind == "pedals":
                cm = 12.6
            elif kind == "combos":
                cm = spec["size"][2]
            else:
                cm = spec["cab"]["size"][2] + spec["head"]["size"][2] + 3
            items.append((mid, spec, cm))
            if args.sheets_only or (args.only and mid not in args.only):
                continue
            width = {"pedals": 760, "combos": 1400, "stacks": 1100}[kind]
            if args.install:
                install(kind, mid, spec, args, tex, cache, out, width)
                infos.append(INFOS[-1])
                print("installed", mid, flush=True)
                continue
            if kind == "pedals":
                scene, _ = build_pedal(spec, cache)
            elif kind == "combos":
                scene, _ = ra.build(spec, tex, cache)
            else:
                scene, _ = build_stack(spec, tex, cache)
            render_scene(scene, os.path.join(out, f"{mid}.png"), args, width)
            print("rendered", mid, flush=True)
        if not args.install and all(os.path.exists(os.path.join(out, f"{m}.png")) for m, _, _ in items):
            print("sheet", sheet(kind, items, out, cache))
    if args.install and infos and not args.preview:
        ra.write_faces(infos)


if __name__ == "__main__":
    main()
