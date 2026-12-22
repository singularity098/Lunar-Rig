# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Renders the amp heads NAM amps show, in Blender, after how real gear looks (owner, 2026-12-08: the alien look is
gone): straight on, on a transparent background, lit like a studio product shot. The first maker is Darksun (a play
on a well-known British maker; nothing of theirs is copied), six heads in MODELS below.

    python3 tools/blender/render_amp.py [ids...] [--out DIR] [--samples N] [--preview] [--install]

Runs with Blender's Python module (pip install bpy; 5.x), with Pillow and fontTools (for the panel's lettering in
Jost, resources/fonts/). The textures are the owner's Krea-2 renders in tools/blender/textures/ (tolex, grille cloth,
brushed metal), made seamless here.

For each head it writes into --out:
    <id>.png          the head, knobs without their pointers, the lamp off and the power switch off
    <id>-pointer.png  one knob's pointer (whatever turns), pointing up, centred on the knob: the UI turns it
    <id>-on.png       the lamp lit and the switches on, a patch the UI lays over the head while the block is on
    <id>.json         where the knobs, the patch and the switch are, as fractions of <id>.png, and the C++ face
--install also writes the WebPs into resources/amps/ (the head, and its thumbnail in thumbs/) and resources/amps/parts/
(the pointer and the patch), and the faces into src/ui/PedalFaces.cpp (renderedAmpFaces(), allAmpSprites());
--faces-only writes the faces again from the JSONs in --out.

Units: 1 Blender unit = 1 cm. The head stands on the floor (z = 0), front facing -y; the camera is orthographic,
looking straight at the front, so a knob's pointer turns in the image plane.
"""
import argparse
import json
import math
import os
import sys

import bpy
import numpy as np
from mathutils import Vector
from bpy_extras.object_utils import world_to_camera_view

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
TEXTURES = os.path.join(HERE, "textures")
WIDTH_PX = 1800           # the head image's width
KNOB_TRAVEL = 270.0       # degrees, as the UI turns face knobs: 0 at -135°, 1 at +135°
DEEP = 0.2                # how much of the tolex photo's brightness stays (owner, 2026-12-09: was 0.55, too gray)


def hex_rgb(h):
    """sRGB hex -> linear RGB"""
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in c)


# ---- the lineup -----------------------------------------------------------------------------------------------------
#
# Every head: black tolex over a box with rounded edges, a recessed front with the grille cloth above and a control
# panel below, the Darksun badge on the grille. The panel, left to right: the model name (when there's room), the
# input jack, the five knobs the NAM block has (Input, Bass, Middle, Treble, Output, printed the way an amp would:
# GAIN ... VOLUME), the jewel lamp, the standby and power switches.
#
# knob styles: capped (black knurled, a spun aluminium cap with a black line), line (glossy black knurled, a painted
# line), chrome (chrome knurled, a black line), chicken (a chicken head on a round skirt)
# scale: dots or numbers around each knob

MODELS = {
    "darksun-1": dict(name="PENUMBRA 5", code="DS-5H", size=(42, 20, 21), panel_h=7.4, panel="black", ink="e8e8e8",
                      knob="capped", knob_r=1.15, scale="dots", piping="c8c8c8", corners="black", lamp="ff2a1a",
                      name_on_panel=False, labels=("GAIN", "BASS", "MIDDLE", "TREBLE", "VOLUME"),
                      style_tags="clean crunch"),
    "darksun-2": dict(name="CORONA 20", code="DS-20", size=(54, 23, 23), panel_h=8.0, panel="aluminium",
                      ink="141414", knob="line", knob_r=1.3, scale="numbers", piping="b8b8b8", corners="black",
                      lamp="ff2a1a", name_on_panel=True, labels=("GAIN", "BASS", "MIDDLE", "TREBLE", "VOLUME"),
                      line="f0f0f0", style_tags="clean crunch jazz"),
    "darksun-3": dict(name="ECLIPSE 50", code="DS-50", size=(62, 25, 25), panel_h=8.4, panel="black", ink="e8e8e8",
                      knob="capped", knob_r=1.35, scale="numbers", piping="c9c9c9", corners="black", lamp="ff2a1a",
                      name_on_panel=True, labels=("GAIN", "BASS", "MIDDLE", "TREBLE", "MASTER"),
                      style_tags="crunch highgain"),
    "darksun-4": dict(name="ECLIPSE 100", code="DS-100", size=(70, 26, 27), panel_h=8.8, panel="black",
                      ink="e8e8e8", knob="chrome", knob_r=1.4, scale="dots", piping="d0d0d0", corners="chrome",
                      lamp="ff2a1a", name_on_panel=True, labels=("GAIN", "BASS", "MIDDLE", "TREBLE", "MASTER"),
                      style_tags="highgain"),
    "darksun-5": dict(name="UMBRA", code="DS-232", size=(64, 25, 26), panel_h=8.4, panel="black", ink="d8d8d8",
                      accent="e0201a", knob="line", knob_r=1.35, scale="dots", piping="b01812", corners="black",
                      lamp="ff2a1a", name_on_panel=True, labels=("DRIVE", "LOW", "MID", "HIGH", "LEVEL"),
                      line="e8251c", style_tags="highgain extreme"),
    "darksun-6": dict(name="SOLSTICE 30", code="DS-A30", size=(58, 24, 25), panel_h=8.2, panel="gold", ink="161210",
                      knob="chicken", knob_r=1.0, scale="numbers", piping="c8a560", corners="chrome",
                      lamp="ffa21a", name_on_panel=True, labels=("GAIN", "BASS", "MIDDLE", "TREBLE", "VOLUME"),
                      style_tags="clean crunch jazz"),
}
NAM_KNOBS = ("Input", "Bass", "Middle", "Treble", "Output")


# ---- textures -------------------------------------------------------------------------------------------------------


def seamless(src, dst, period=None):
    """Makes a photo tile: blends it with itself shifted by half (rounded to whole periods of a weave, so the two
    agree), weighted to the original in the middle and the shifted copy, whose edges meet, at the edges"""
    from PIL import Image
    a = np.asarray(Image.open(src).convert("RGB")).astype(np.float32)
    h, w = a.shape[:2]
    sx, sy = w // 2, h // 2
    if period:
        sx = max(1, round(w / 2 / period[0])) * period[0]
        sy = max(1, round(h / 2 / period[1])) * period[1]
    shifted = np.roll(a, (sy, sx), axis=(0, 1))
    yy = np.abs(np.linspace(-1, 1, h))[:, None]
    xx = np.abs(np.linspace(-1, 1, w))[None, :]
    wgt = np.clip((1 - np.maximum(xx, yy)) / 0.35, 0, 1)[..., None]
    wgt = wgt * wgt * (3 - 2 * wgt)
    out = a * wgt + shifted * (1 - wgt)
    Image.fromarray(np.clip(out, 0, 255).astype(np.uint8)).save(dst)


def weave_period(path):
    """The weave's repeat in pixels, from the autocorrelation's first strong peak along each axis"""
    from PIL import Image
    a = np.asarray(Image.open(path).convert("L")).astype(np.float64)
    a -= a.mean()
    f = np.fft.fft2(a)
    ac = np.real(np.fft.ifft2(f * np.conj(f)))
    ac /= ac[0, 0]

    def first_peak(r):
        for i in range(8, len(r) // 3):
            if r[i] > r[i - 1] and r[i] > r[i + 1] and r[i] > 0.3:
                return i
        return None
    return first_peak(ac[0]), first_peak(ac[:, 0])


def crop_metal(src, dst):
    """The brushed metal photo, minus its notched edges; it is mapped once across a panel, so it needn't tile"""
    from PIL import Image
    im = Image.open(src).convert("RGB")
    w, h = im.size
    im.crop((int(w * 0.06), int(h * 0.06), int(w * 0.94), int(h * 0.94))).save(dst)


def prepare_textures(cache):
    os.makedirs(cache, exist_ok=True)
    out = {}
    tolex = os.path.join(cache, "tolex.png")
    grille = os.path.join(cache, "grille.png")
    metal = os.path.join(cache, "brushed.png")
    if not os.path.exists(tolex):
        seamless(os.path.join(TEXTURES, "tolex.webp"), tolex)
    if not os.path.exists(grille):
        src = os.path.join(TEXTURES, "grille.webp")
        px, py = weave_period(src)
        seamless(src, grille, (px, py) if px and py else None)
    if not os.path.exists(metal):
        crop_metal(os.path.join(TEXTURES, "brushed.webp"), metal)
    out["tolex"], out["grille"], out["metal"] = tolex, grille, metal
    return out


def jost(cache, weight):
    """A static instance of the repository's variable Jost at `weight`, for Blender (which reads only the default)"""
    path = os.path.join(cache, f"jost-{weight}.ttf")
    if not os.path.exists(path):
        from fontTools.ttLib import TTFont
        from fontTools.varLib import instancer
        font = TTFont(os.path.join(ROOT, "resources", "fonts", "Jost[wght].ttf"))
        instancer.instantiateVariableFont(font, {"wght": weight}, inplace=True)
        font.save(path)
    return bpy.data.fonts.load(path)


# ---- materials ------------------------------------------------------------------------------------------------------


def principled(name, color, metallic=0.0, roughness=0.5, coat=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Metallic"].default_value = metallic
    b.inputs["Roughness"].default_value = roughness
    if coat:
        b.inputs["Coat Weight"].default_value = coat
        b.inputs["Coat Roughness"].default_value = 0.12
    return m


def bsdf(m):
    return m.node_tree.nodes["Principled BSDF"]


def bump_from(m, socket, strength, distance):
    nt = m.node_tree
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = distance
    nt.links.new(socket, bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], bsdf(m).inputs["Normal"])


def image_node(m, path, colorspace="sRGB"):
    tex = m.node_tree.nodes.new("ShaderNodeTexImage")
    img = bpy.data.images.load(path, check_existing=True)
    img.colorspace_settings.name = colorspace
    tex.image = img
    tex.interpolation = "Cubic"
    return tex


def tolex_material(tex_path, tint=None, tile=11.0):
    """The owner's pebbled black vinyl, box-projected (one tile per `tile` cm), its brightness into a bump. Any
    covering photo works (gear_lineup.py: tweed, coloured vinyl, carpet, wood): `tint` multiplies it, DEEP by default
    (for the black vinyl), about 1 for a covering in its real colour"""
    m = principled("tolex", (0, 0, 0), roughness=0.55, coat=0.03)
    bsdf(m).inputs["Specular IOR Level"].default_value = 0.3   # vinyl's sheen, low: it grayed the black
    nt = m.node_tree
    coord = nt.nodes.new("ShaderNodeTexCoord")
    mapping = nt.nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (1 / tile, 1 / tile, 1 / tile)
    tex = image_node(m, tex_path)
    tex.projection = "BOX"
    tex.projection_blend = 0.25
    nt.links.new(coord.outputs["Object"], mapping.inputs["Vector"])
    nt.links.new(mapping.outputs["Vector"], tex.inputs["Vector"])
    dark = nt.nodes.new("ShaderNodeMix")
    dark.data_type = "RGBA"
    dark.blend_type = "MULTIPLY"
    dark.inputs["Factor"].default_value = 1.0
    dark.inputs["B"].default_value = (*(tint or (DEEP, DEEP, DEEP)), 1)  # owner, 2026-12-09: very deep blacks
    nt.links.new(tex.outputs["Color"], dark.inputs["A"])
    nt.links.new(dark.outputs["Result"], bsdf(m).inputs["Base Color"])
    bw = nt.nodes.new("ShaderNodeRGBToBW")
    nt.links.new(tex.outputs["Color"], bw.inputs["Color"])
    bump_from(m, bw.outputs["Val"], 0.55, 0.04)
    rng = nt.nodes.new("ShaderNodeMapRange")  # the pebbles' tops a little glossier
    rng.inputs["From Min"].default_value = 0.0
    rng.inputs["From Max"].default_value = 0.3
    rng.inputs["To Min"].default_value = 0.68
    rng.inputs["To Max"].default_value = 0.48
    nt.links.new(bw.outputs["Val"], rng.inputs["Value"])
    nt.links.new(rng.outputs["Result"], bsdf(m).inputs["Roughness"])
    return m


def grille_material(tex_path, width, height, tint=(0.42, 0.42, 0.42), tile=12.0):
    """The owner's black and silver basket weave, `tile` cm a tile, on a plane's UVs (or any grille cloth photo)"""
    m = principled("grille", (0, 0, 0), roughness=0.75)
    nt = m.node_tree
    b = bsdf(m)
    b.inputs["Sheen Weight"].default_value = 0.4
    b.inputs["Sheen Roughness"].default_value = 0.35
    uv = nt.nodes.new("ShaderNodeTexCoord")
    mapping = nt.nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (width / tile, height / tile, 1)
    tex = image_node(m, tex_path)
    nt.links.new(uv.outputs["UV"], mapping.inputs["Vector"])
    nt.links.new(mapping.outputs["Vector"], tex.inputs["Vector"])
    dark = nt.nodes.new("ShaderNodeMix")
    dark.data_type = "RGBA"
    dark.blend_type = "MULTIPLY"
    dark.inputs["Factor"].default_value = 1.0
    dark.inputs["B"].default_value = (*tint, 1)
    nt.links.new(tex.outputs["Color"], dark.inputs["A"])
    nt.links.new(dark.outputs["Result"], b.inputs["Base Color"])
    bw = nt.nodes.new("ShaderNodeRGBToBW")
    nt.links.new(tex.outputs["Color"], bw.inputs["Color"])
    bump_from(m, bw.outputs["Val"], 0.8, 0.06)
    return m


def metal_panel_material(name, tex_path, tint, roughness=0.32):
    """The owner's brushed aluminium mapped once across the panel's UVs, tinted (gold, or white for aluminium)"""
    m = principled(name, (1, 1, 1), metallic=1.0, roughness=roughness)
    nt = m.node_tree
    b = bsdf(m)
    uv = nt.nodes.new("ShaderNodeTexCoord")
    tex = image_node(m, tex_path)
    nt.links.new(uv.outputs["UV"], tex.inputs["Vector"])
    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    mix.blend_type = "MULTIPLY"
    mix.inputs["Factor"].default_value = 1.0
    mix.inputs["B"].default_value = (*tint, 1)
    nt.links.new(tex.outputs["Color"], mix.inputs["A"])
    nt.links.new(mix.outputs["Result"], b.inputs["Base Color"])
    bw = nt.nodes.new("ShaderNodeRGBToBW")
    nt.links.new(tex.outputs["Color"], bw.inputs["Color"])
    rng = nt.nodes.new("ShaderNodeMapRange")
    rng.inputs["From Min"].default_value = 0.45
    rng.inputs["From Max"].default_value = 0.75
    rng.inputs["To Min"].default_value = roughness * 1.25
    rng.inputs["To Max"].default_value = roughness * 0.8
    nt.links.new(bw.outputs["Val"], rng.inputs["Value"])
    nt.links.new(rng.outputs["Result"], b.inputs["Roughness"])
    bump_from(m, bw.outputs["Val"], 0.05, 0.004)
    return m


def spun_material(name, color, roughness=0.18):
    """Spun (concentrically machined) aluminium for knob caps: the rings are round, so the cap looks right unturned"""
    m = principled(name, color, metallic=1.0, roughness=roughness)
    nt = m.node_tree
    coord = nt.nodes.new("ShaderNodeTexCoord")
    sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(coord.outputs["Object"], sep.inputs["Vector"])
    # distance from the cap's axis (local y is the knob's axis after rotation: the cylinder's z)
    length = nt.nodes.new("ShaderNodeVectorMath")
    length.operation = "LENGTH"
    comb = nt.nodes.new("ShaderNodeCombineXYZ")
    nt.links.new(sep.outputs["X"], comb.inputs["X"])
    nt.links.new(sep.outputs["Y"], comb.inputs["Y"])
    nt.links.new(comb.outputs["Vector"], length.inputs[0])
    wave = nt.nodes.new("ShaderNodeTexNoise")
    wave.inputs["Scale"].default_value = 1.0
    wave.inputs["Detail"].default_value = 2
    mul = nt.nodes.new("ShaderNodeMath")
    mul.operation = "MULTIPLY"
    mul.inputs[1].default_value = 220.0
    nt.links.new(length.outputs["Value"], mul.inputs[0])
    sine = nt.nodes.new("ShaderNodeMath")
    sine.operation = "SINE"
    nt.links.new(mul.outputs[0], sine.inputs[0])
    bump_from(m, sine.outputs[0], 0.04, 0.002)
    return m


def badge_material(kind):
    """A maker's badge: chrome (satin, so it catches the lights whatever it faces), gold, or painted (#rrggbb)"""
    if kind == "gold":
        return principled("badge", hex_rgb("e8c26a"), metallic=1.0, roughness=0.22)
    if kind.startswith("#"):
        return principled("badge", hex_rgb(kind[1:]), roughness=0.4, coat=0.3)
    return principled("badge", (0.92, 0.92, 0.94), metallic=1.0, roughness=0.2)


def lamp_material(color, lit):
    m = bpy.data.materials.new("lamp")
    m.use_nodes = True
    b = bsdf(m)
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = 0.05
    b.inputs["Transmission Weight"].default_value = 0.9
    b.inputs["IOR"].default_value = 1.5
    if lit:
        b.inputs["Emission Color"].default_value = (*color, 1)
        b.inputs["Emission Strength"].default_value = 1.4
    else:
        b.inputs["Base Color"].default_value = (*[c * 0.35 for c in color], 1)
    return m


# ---- geometry helpers -----------------------------------------------------------------------------------------------


def named(name, mat=None):
    ob = bpy.context.object
    ob.name = name
    if mat:
        ob.data.materials.append(mat)
    return ob


def box(name, size, loc, radius, mat=None, segments=4, uv_unit=False):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    ob = named(name, mat)
    ob.scale = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    if radius > 0:
        mod = ob.modifiers.new("bevel", "BEVEL")
        mod.width = radius
        mod.segments = segments
        mod.limit_method = "NONE"
    bpy.ops.object.shade_smooth()
    return ob


def apply_mods(ob):
    bpy.context.view_layer.objects.active = ob
    for m in list(ob.modifiers):
        bpy.ops.object.modifier_apply(modifier=m.name)


def cyl(name, r, depth, x, y, z, mat, verts=64, bevel=0.0, smooth_angle=35):
    """A cylinder whose axis points out of the front (-y); y is its back face"""
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=depth, vertices=verts, location=(x, y - depth / 2, z),
                                        rotation=(math.pi / 2, 0, 0))
    ob = named(name, mat)
    if bevel:
        mod = ob.modifiers.new("bevel", "BEVEL")
        mod.width = bevel
        mod.segments = 3
        mod.limit_method = "ANGLE"
    bpy.ops.object.shade_auto_smooth(angle=math.radians(smooth_angle))
    return ob


def knurled(name, r, depth, x, y, z, mat, ridges=40):
    """A knob's grip: a cylinder whose rim alternates between two radii"""
    n = ridges * 2
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=depth, vertices=n, location=(x, y - depth / 2, z),
                                        rotation=(math.pi / 2, 0, 0))
    ob = named(name, mat)
    for v in ob.data.vertices:
        k = round(math.atan2(v.co.y, v.co.x) / (2 * math.pi / n))
        if k % 2:
            v.co.x *= 0.94
            v.co.y *= 0.94
    mod = ob.modifiers.new("bevel", "BEVEL")
    mod.width = 0.04
    mod.segments = 2
    mod.limit_method = "ANGLE"
    mod.angle_limit = math.radians(60)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(25))
    return ob


def text(body, font, size, x, y, z, mat, align="CENTER", extrude=0.0, bevel=0.0, spacing=1.0, name="text"):
    cu = bpy.data.curves.new(name, "FONT")
    cu.body = body
    cu.font = font
    cu.size = size
    cu.align_x = align
    cu.align_y = "CENTER"
    cu.extrude = extrude
    cu.bevel_depth = bevel
    cu.space_character = spacing
    ob = bpy.data.objects.new(name, cu)
    bpy.context.collection.objects.link(ob)
    ob.location = (x, y, z)
    ob.rotation_euler = (math.pi / 2, 0, 0)  # face the camera (-y)
    cu.materials.append(mat)
    return ob


def text_width(ob):
    bpy.context.view_layer.update()
    return ob.dimensions.x


def poly_curve(name, polylines, y, mat, bevel=0.0, fill=False, cyclic=True, extrude=0.0):
    """Polylines given in (x, z), in the plane y"""
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions = "2D" if fill else "3D"
    if fill:
        cu.fill_mode = "BOTH"
    cu.bevel_depth = bevel
    cu.bevel_resolution = 3
    cu.extrude = extrude
    for pts in polylines:
        sp = cu.splines.new("POLY")
        sp.points.add(len(pts) - 1)
        for p, (x, z) in zip(sp.points, pts):
            p.co = (x, z, 0, 1)
        sp.use_cyclic_u = cyclic
    ob = bpy.data.objects.new(name, cu)
    bpy.context.collection.objects.link(ob)
    ob.location = (0, y, 0)
    ob.rotation_euler = (math.pi / 2, 0, 0)
    cu.materials.append(mat)
    return ob


# ---- the head -------------------------------------------------------------------------------------------------------


class Head:
    """The scene for one model, with handles on what the passes change"""

    def __init__(self):
        self.pointers = []      # per knob: the objects that turn
        self.knob_centres = []  # world (x, y, z) of each knob's axis at the front of its cap
        self.knob_radius = 0.0  # outer radius of the knob, cm
        self.lamp = None
        self.lamp_light = None
        self.rockers = []       # (object, off rotation, on rotation)
        self.switch = None      # world centre and half height of the power rocker
        self.on_box = None      # world (x0, z0, x1, z1) of what the "on" pass changes
        self.treadle_axle = None  # a pedal's treadle: the world (x, y, z) its board turns about
        self.treadle_lift = 0.0   # and how far its board stands above the body
        self.camera_tilt = 0.0    # degrees the camera is lowered from straight above, toward the bottom (a treadle's)
        self.face_y = 0.0         # the face's plane, where the UI's knobs, names and LED box are projected from
        self.sliders = []         # a pedal with sliders (its pointers are their caps): each (x, top z, bottom z), cm


def build(spec, tex, cache):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    head = Head()
    W, D, H = spec["size"]
    FRONT = -D / 2
    EDGE, FRAME, RECESS = 1.3, 2.2, 1.6
    PANEL_H = spec["panel_h"]
    font_label = jost(cache, 620)
    font_bold = jost(cache, 700)
    font_logo = jost(cache, 600)

    tolex = tolex_material(tex[spec.get("tolex_tex", "tolex")], spec.get("tolex_tint"), spec.get("tolex_tile", 11.0))
    corner_black = principled("corner_black", hex_rgb("030303"), roughness=0.3, coat=0.25)
    chrome = principled("chrome", (0.92, 0.92, 0.94), metallic=1.0, roughness=0.06)
    # the badge satin rather than mirror, so it catches the lights whatever it faces (a mirror showed the dark room)
    badge = badge_material(spec.get("badge", "chrome"))
    piping = principled("piping", hex_rgb(spec["piping"] or "000000"), metallic=spec.get("piping_metal", 0.85),
                        roughness=0.28)
    ink = principled("ink", hex_rgb(spec["ink"]), roughness=0.45)
    accent = principled("accent", hex_rgb(spec.get("accent", spec["ink"])), roughness=0.45)
    hole = principled("hole", (0.002, 0.002, 0.002), roughness=0.9)
    knob_black = principled("knob_black", hex_rgb("040404"), roughness=0.3, coat=0.3)
    strap = principled("strap", hex_rgb("050505"), roughness=0.5, coat=0.15)
    if spec["panel"] == "aluminium":
        panel_mat = metal_panel_material("panel", tex["metal"], (0.9, 0.9, 0.92))
    elif spec["panel"] == "gold":
        panel_mat = metal_panel_material("panel", tex["metal"], hex_rgb("e2b867"), roughness=0.3)
    elif spec["panel"] == "chrome":
        panel_mat = metal_panel_material("panel", tex["metal"], (0.98, 0.98, 1.0), roughness=0.12)
    elif spec["panel"] == "brushed-black":
        panel_mat = metal_panel_material("panel", tex["metal"], (0.05, 0.05, 0.055), roughness=0.3)
    elif spec["panel"].startswith("#"):   # a painted panel: white, cream, silver...
        panel_mat = principled("panel", hex_rgb(spec["panel"][1:]), roughness=0.45, coat=0.2)
    else:
        panel_mat = principled("panel", hex_rgb("040405"), metallic=0.0, roughness=0.55)
        bsdf(panel_mat).inputs["Specular IOR Level"].default_value = 0.25

    # the cabinet, a recess cut into its front
    cab = box("cabinet", (W, D, H), (0, 0, H / 2), EDGE, tolex, segments=8)
    rw, rh = W - 2 * FRAME, H - 2 * FRAME
    cutter = box("cutter", (rw, RECESS * 2, rh), (0, FRONT, H / 2), 0.0)
    boo = cab.modifiers.new("recess", "BOOLEAN")
    boo.object = cutter
    boo.operation = "DIFFERENCE"
    boo.solver = "EXACT"
    apply_mods(cab)
    bpy.data.objects.remove(cutter)
    lip = cab.modifiers.new("lip", "BEVEL")
    lip.width = 0.32
    lip.segments = 4
    lip.limit_method = "ANGLE"
    lip.angle_limit = math.radians(50)
    lip.harden_normals = True
    cab.data.polygons.foreach_set("use_smooth", [True] * len(cab.data.polygons))
    cab.modifiers.new("wn", "WEIGHTED_NORMAL")

    back = FRONT + RECESS
    # the grille cloth over the upper part of the recess, edged with piping
    combo = spec.get("layout") == "combo"   # a combo: the panel along the top, the grille (speakers) below
    gz0, gz1 = (FRAME, H - FRAME - PANEL_H) if combo else (FRAME + PANEL_H, H - FRAME)
    gw, gh = rw, gz1 - gz0
    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, back - 0.01, (gz0 + gz1) / 2), rotation=(math.pi / 2, 0, 0))
    if spec.get("front") == "plate":   # a diamond plate in place of the cloth (the American high-gain heads)
        k = 0.75 / max(tex.get("mean:diamond-plate", 0.29), 1e-3)   # bright, polished
        front_mat = tolex_material(tex["diamond-plate"], spec.get("plate_tint", (k, k, k * 1.02)), 18.0)
        bsdf(front_mat).inputs["Roughness"].default_value = 0.22
        bsdf(front_mat).inputs["Metallic"].default_value = 1.0
    elif spec.get("front") == "steel":   # a brushed steel sheet in place of the cloth (the all-metal faces)
        front_mat = metal_panel_material("front_steel", tex["metal"], hex_rgb(spec.get("steel", "d8dade")),
                                         roughness=0.18)
    else:
        front_mat = grille_material(tex[spec.get("grille_tex", "grille")], gw, gh,
                                    spec.get("grille_tint", (0.42, 0.42, 0.42)), spec.get("grille_tile", 12.0))
    grille = named("grille", front_mat)
    grille.scale = (gw, gh, 1)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)  # UVs stay; the plate's projection
                                                                                # needs real sizes
    inset = 0.24
    if spec["piping"]:
        poly_curve("piping", [[(-gw / 2 + inset, gz0 + inset), (gw / 2 - inset, gz0 + inset),
                               (gw / 2 - inset, gz1 - inset), (-gw / 2 + inset, gz1 - inset)]], back - 0.2, piping,
                   bevel=spec.get("piping_r", 0.2))

    # the badge on the grille's upper left: an eclipsed sun in chrome and DARKSUN in chrome letters
    bh = min(2.2, gh * 0.2)                      # cap height of the letters
    bx, bz = -gw / 2 + 2.2, gz1 - 1.6 - bh * 0.6
    by = back - 0.35
    r_out = bh * 0.62
    cx = bx + r_out
    sun = spec.get("logo", "sun") == "sun"
    if sun:
        ring = []
        for i in range(48):
            a = 2 * math.pi * i / 48
            ring.append((cx + r_out * 0.78 * math.cos(a), bz + r_out * 0.78 * math.sin(a)))
        poly_curve("sun_ring", [ring], by, badge, bevel=r_out * 0.1)
        rays = []
        for i in range(12):
            a = 2 * math.pi * i / 12 + math.pi / 12
            a0, a1 = a - 0.11, a + 0.11
            rays.append([(cx + r_out * 0.95 * math.cos(a0), bz + r_out * 0.95 * math.sin(a0)),
                         (cx + r_out * 1.32 * math.cos(a), bz + r_out * 1.32 * math.sin(a)),
                         (cx + r_out * 0.95 * math.cos(a1), bz + r_out * 0.95 * math.sin(a1))])
        poly_curve("sun_rays", rays, by + 0.1, badge, fill=True, extrude=0.08)
        disk = []
        for i in range(48):
            a = 2 * math.pi * i / 48
            disk.append((cx + r_out * 0.66 * math.cos(a), bz + r_out * 0.66 * math.sin(a)))
        poly_curve("sun_disk", [disk], by + 0.05, knob_black, fill=True, extrude=0.06)
    if spec.get("brand_font", "").startswith("jost-"):
        font_logo = jost(cache, int(spec["brand_font"][5:]))
    elif spec.get("brand_font"):
        font_logo = bpy.data.fonts.load(os.path.join(HERE, "fonts", spec["brand_font"]), check_existing=True)
    bsize = bh * 1.38 * spec.get("badge_scale", 1.0)
    word = text(spec.get("brand", "DARKSUN"), font_logo, bsize, cx + r_out * 1.6 if sun else bx, by + 0.05, bz,
                badge, align="LEFT",
                extrude=0.12, bevel=0.025, spacing=spec.get("brand_spacing", 1.12), name="badge")
    if not sun and spec.get("badge_pos", "left") != "left":
        ww = text_width(word)
        word.location.x = (-ww / 2 if spec["badge_pos"] == "center" else gw / 2 - 2.2 - ww)
        if spec["badge_pos"] == "center":
            word.location.z = (gz0 + gz1) / 2 if spec.get("badge_mid") else bz

    # the control panel along the bottom of the recess
    pz0, pz1 = (H - FRAME - PANEL_H, H - FRAME) if combo else (FRAME, FRAME + PANEL_H)
    plate_t = 0.3
    bpy.ops.mesh.primitive_cube_add(size=1, location=(0, back - plate_t / 2, (pz0 + pz1) / 2))
    panel = named("panel", panel_mat)
    panel.scale = (rw - 0.3, plate_t, PANEL_H - 0.4)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    # UVs: the front face spans 0..1 (the metal is mapped once across)
    me = panel.data
    uvl = me.uv_layers.active.data
    for poly in me.polygons:
        for li in poly.loop_indices:
            v = me.vertices[me.loops[li].vertex_index].co
            uvl[li].uv = ((v.x + rw / 2) / rw, (v.z - pz0) / PANEL_H)
    bev = panel.modifiers.new("bevel", "BEVEL")
    bev.width = 0.06
    bev.segments = 2
    face = back - plate_t - 0.002       # the panel's front surface (printing sits on it)
    box("divider", (rw, 0.45, 0.3), (0, back - 0.22, (pz0 - 0.02) if combo else (pz1 + 0.02)), 0.1, piping, 2)

    zc = (pz0 + pz1) / 2 - 0.15 * PANEL_H / 8      # the knobs' centre line
    kr = spec["knob_r"]
    label_z = zc + kr + 1.15 + (0.4 if spec["scale"] == "numbers" else 0.0)
    label_size = 0.74
    small_size = 0.5

    # left: the model name, then the input jack
    x = -rw / 2 + 1.6
    if spec["name_on_panel"]:
        nm = text(spec["name"], font_bold, 0.95, x, face, zc + 0.75, accent, align="LEFT", spacing=1.05,
                  name="model")
        cd = text(f"{spec['code']}  ·  {spec.get('brand', 'DARKSUN')}", font_label, 0.45, x, face, zc - 0.45, ink, align="LEFT",
                  spacing=1.15, name="code")
        x += max(text_width(nm), text_width(cd)) + 1.8
    jx = x + 0.9
    cyl("jack_nut", 0.82, 0.42, jx, face, zc, chrome, verts=6, bevel=0.05, smooth_angle=20)
    cyl("jack_ring", 0.6, 0.65, jx, face, zc, chrome, bevel=0.05)
    cyl("jack_hole", 0.32, 0.66, jx, face - 0.004, zc, hole)
    text("INPUT", font_label, small_size * 1.15, jx, face, label_z, ink, spacing=1.2)

    # right: the lamp, then standby and power
    xr = rw / 2 - 1.6
    pw_x, sb_x, lamp_x = xr - 0.75, xr - 3.1, xr - 5.6
    for i, (rx, lab) in enumerate(((sb_x, "STANDBY"), (pw_x, "POWER"))):
        box(f"rocker_bezel{i}", (1.25, 0.32, 2.0), (rx, face - 0.16, zc), 0.12, chrome, 2)
        box(f"rocker_well{i}", (1.0, 0.34, 1.75), (rx, face - 0.17, zc), 0.08, hole, 2)
        rk = box(f"rocker{i}", (0.9, 0.55, 1.62), (rx, face - 0.36, zc), 0.14, knob_black, 3)
        rk.rotation_euler = (-0.2, 0, 0)  # off: the bottom pressed in
        head.rockers.append((rk, (-0.2, 0, 0), (0.2, 0, 0)))
        text(lab, font_label, small_size, rx, face, label_z, ink, spacing=1.15)
    head.switch = ((pw_x, face, zc), 1.0)
    cyl("lamp_bezel", 0.9, 0.55, lamp_x, face, zc, chrome, bevel=0.12)
    cyl("lamp_seat", 0.68, 0.6, lamp_x, face - 0.01, zc, hole)
    bpy.ops.mesh.primitive_ico_sphere_add(radius=0.66, subdivisions=2, location=(lamp_x, face - 0.55, zc))
    lamp = named("lamp", lamp_material(hex_rgb(spec["lamp"]), False))
    lamp.scale = (1, 0.75, 1)
    head.lamp = lamp
    ld = bpy.data.lights.new("lamp_light", "POINT")
    ld.energy = 0.0
    ld.color = hex_rgb(spec["lamp"])
    ld.shadow_soft_size = 0.4
    lo = bpy.data.objects.new("lamp_light", ld)
    lo.location = (lamp_x, face - 1.6, zc)
    bpy.context.collection.objects.link(lo)
    head.lamp_light = lo
    head.on_box = (lamp_x - 2.6, zc - 2.6, pw_x + 1.6, zc + 2.0)
    head.lamp_centre = ((lamp_x, face, zc), 0.9)

    # the knobs, evenly spread between the jack and the lamp
    k0, k1 = jx + 1.4 + kr + 1.2, lamp_x - 1.6 - kr - 1.0
    pitch = min((k1 - k0) / 4, 3.4 * kr + 2.2)    # not too far apart on the wide heads: the group centred
    k0 = (k0 + k1) / 2 - 2 * pitch
    head.knob_radius = kr
    for i, lab in enumerate(spec["labels"]):
        kx = k0 + pitch * i
        head.pointers.append(make_knob(spec, i, kx, face, zc, kr, chrome, knob_black))
        head.knob_centres.append((kx, face, zc))
        text(lab, font_label, label_size, kx, face, label_z, ink, spacing=1.12)
        # the scale printed around the knob, over the knob's 270° of travel
        rs = kr + 0.5
        for t in range(11):
            a = math.radians(-KNOB_TRAVEL / 2 + KNOB_TRAVEL * t / 10)
            px, pz = kx + rs * math.sin(a), zc + rs * math.cos(a)
            if spec["scale"] == "numbers":
                text(str(t), font_label, 0.36, kx + (rs + 0.18) * math.sin(a), face, zc + (rs + 0.18) * math.cos(a),
                     ink, name="num")
            else:
                cyl(f"dot{i}_{t}", 0.07 if t % 5 else 0.1, 0.01, px, face, pz, ink, verts=16)

    # the corners: black caps or chrome ones
    cmat = (principled("corner_chrome", (0.85, 0.85, 0.87), metallic=1.0, roughness=0.16)
            if spec["corners"] == "chrome" else corner_black)
    cs = 4.6
    for sx in ((-1, 1) if spec["corners"] != "none" else ()):
        for sy in (-1, 1):
            for top in (False, True):
                box("corner", (cs, cs, cs), (sx * (W / 2 - cs / 2 + 0.25), sy * (D / 2 - cs / 2 + 0.25),
                                              H - cs / 2 + 0.25 if top else cs / 2 - 0.25), 1.6, cmat, 6)
    # the handle on top, and feet
    if spec.get("handle") == "none":
        for sx in (-1, 1):
            cyl("foot", 1.4, 0.9, sx * (W / 2 - 5.5), -D / 2 + 4, 0.45, corner_black)
        return scene, head
    bpy.ops.mesh.primitive_cube_add(size=1)
    hd = named("handle", strap)
    hl = min(20.0, W * 0.34)
    hd.scale = (hl, 3.2, 0.85)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.subdivide(number_cuts=24)
    bpy.ops.object.mode_set(mode="OBJECT")
    for v in hd.data.vertices:
        t = v.co.x / (hl / 2)
        v.co.z += 2.0 * (1 - t * t)
    hb = hd.modifiers.new("bevel", "BEVEL")
    hb.width = 0.35
    hb.segments = 4
    hb.limit_method = "ANGLE"
    hd.location = (0, 0, H + 0.15)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(40))
    for sx in (-1, 1):
        box("handle_cap", (3.0, 4.2, 1.3), (sx * (hl / 2 + 0.6), 0, H + 0.55), 0.45, chrome, 4)
    for sx in (-1, 1):
        cyl("foot", 1.4, 0.9, sx * (W / 2 - 5.5), -D / 2 + 4, 0.45, corner_black)
    return scene, head


def make_knob(spec, i, kx, face, zc, r, chrome, knob_black):
    """A knob on the panel at (kx, zc); returns the objects that turn, built pointing up (the base pass hides them,
    the pointer pass shows the first knob's)"""
    style = spec["knob"]
    turning = []
    if style == "capped":
        knurled(f"knob{i}", r, 1.6, kx, face, zc, knob_black)
        cyl(f"knob_top{i}", r * 0.9, 1.85, kx, face, zc, knob_black, bevel=0.12)
        cap = spun_material(f"cap{i}", hex_rgb("9a9a9e"), roughness=0.26)
        cyl(f"cap{i}", r * 0.74, 1.98, kx, face, zc, cap, bevel=0.06)
        front = face - 1.98
        bpy.ops.mesh.primitive_cube_add(size=1, location=(kx, front - 0.012, zc + r * 0.4))
        p = named(f"pointer{i}", principled("pointer", hex_rgb("0a0a0a"), roughness=0.5))
        p.scale = (0.09, 0.03, r * 0.62)
        turning.append(p)
    elif style == "line":
        knurled(f"knob{i}", r, 1.55, kx, face, zc, knob_black)
        cyl(f"knob_top{i}", r * 0.93, 1.8, kx, face, zc, knob_black, bevel=0.22)
        front = face - 1.8
        bpy.ops.mesh.primitive_cube_add(size=1, location=(kx, front - 0.01, zc + r * 0.45))
        p = named(f"pointer{i}", principled("pointer", hex_rgb(spec.get("line", "f0f0f0")), roughness=0.4))
        p.scale = (0.11, 0.03, r * 0.7)
        turning.append(p)
    elif style == "chrome":
        satin = principled("knob_chrome", (0.62, 0.62, 0.65), metallic=1.0, roughness=0.17)
        knurled(f"knob{i}", r, 1.5, kx, face, zc, satin, ridges=48)
        cyl(f"knob_top{i}", r * 0.95, 1.7, kx, face, zc, satin, bevel=0.2)
        front = face - 1.7
        bpy.ops.mesh.primitive_cube_add(size=1, location=(kx, front - 0.01, zc + r * 0.48))
        p = named(f"pointer{i}", principled("pointer", hex_rgb("050505"), roughness=0.4))
        p.scale = (0.1, 0.03, r * 0.6)
        turning.append(p)
    else:  # chicken head: a round skirt stays, the head turns
        cream = principled("cream", hex_rgb("efe6cf"), roughness=0.35, coat=0.3)
        cyl(f"skirt{i}", r * 1.3, 0.45, kx, face, zc, knob_black, bevel=0.12)
        cyl(f"skirt_ring{i}", r * 1.12, 0.5, kx, face, zc, chrome, bevel=0.05)
        cyl(f"hub{i}", r * 0.62, 0.9, kx, face, zc, cream, bevel=0.1)
        # the head: a teardrop pointing up, extruded out of the panel
        pts = []
        for k in range(48):
            a = math.pi * 2 * k / 48
            rr = r * 0.74
            px, pz = rr * math.sin(a), rr * math.cos(a)
            if math.cos(a) > 0:  # stretch the top half into a point
                pz = pz * (1 + 1.45 * math.cos(a) ** 3)
                px *= (1 - 0.6 * math.cos(a) ** 2)
            pts.append((kx + px, zc - 0.3 * r + pz))
        body = poly_curve(f"chicken{i}", [pts], face - 0.5, cream, fill=True, extrude=0.55)
        body.data.bevel_depth = 0.18
        body.data.bevel_resolution = 4
        body.location.y = face - 1.1
        line = principled("chicken_line", hex_rgb("1a1612"), roughness=0.5)
        bpy.ops.mesh.primitive_cube_add(size=1, location=(kx, face - 1.86, zc + r * 0.75))
        p = named(f"pointer{i}", line)
        p.scale = (0.08, 0.03, r * 0.9)
        turning += [body, p]
    return turning


def studio(scene, head, width_cm, height_cm, centre, box=None):
    """Lights the scene and frames it with an orthographic camera, straight on; or, for a head with a camera_tilt (a
    treadle pedal: owner, 2026-12-10, so its rocking shows), lowered that many degrees toward the bottom (the player's
    side), framing `box` (world lo, hi; the scene's own extent if none) as seen from there"""
    def area(name, energy, loc, size, size_y=None, color=(1, 1, 1)):
        data = bpy.data.lights.new(name, "AREA")
        data.energy = energy
        data.color = color
        data.shape = "RECTANGLE"
        data.size = size
        data.size_y = size_y or size
        ob = bpy.data.objects.new(name, data)
        ob.location = loc
        bpy.context.collection.objects.link(ob)
        ob.rotation_euler = (Vector(centre) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()

    # a big soft key above front left, a fill from the right, a top light for the handle and a strip on each side
    area("key", 420000, (-80, -110, 120), 100, 70)
    area("fill", 120000, (120, -90, 30), 80)
    area("front", 25000, (0, -160, 10), 120, 30)
    area("top", 120000, (0, 10, 140), 110, 40)
    area("rim_l", 60000, (-100, 60, 40), 20, 80)
    area("rim_r", 60000, (100, 60, 40), 20, 80)
    world = bpy.data.worlds.new("studio")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.02, 0.02, 0.022, 1)

    cam = bpy.data.cameras.new("cam")
    cam.type = "ORTHO"
    cam.sensor_fit = "HORIZONTAL"
    wspan, hspan = width_cm + 2.0, height_cm + 2.0   # a centimetre of air all round
    cam.ortho_scale = wspan
    ob = bpy.data.objects.new("cam", cam)
    bpy.context.collection.objects.link(ob)
    ob.location = (centre[0], -400, centre[2])
    ob.rotation_euler = (math.pi / 2, 0, 0)
    tilt = math.radians(getattr(head, "camera_tilt", 0.0) or 0.0)
    if tilt:
        lo, hi = box if box is not None else scene_extent()
        look = Vector((0, math.cos(tilt), math.sin(tilt)))      # where it looks
        up = Vector((0, -math.sin(tilt), math.cos(tilt)))       # the image's up
        us = [up.dot(Vector((x, y, z))) for x in (lo.x, hi.x) for y in (lo.y, hi.y) for z in (lo.z, hi.z)]
        hspan = max(us) - min(us) + 2.0
        c = Vector((centre[0], 0, 0)) + up * ((max(us) + min(us)) / 2)
        ob.location = c - look * 400
        ob.rotation_euler = (math.pi / 2 + tilt, 0, 0)
    scene.camera = ob
    scene.render.resolution_x = WIDTH_PX
    scene.render.resolution_y = int(round(WIDTH_PX * hspan / wspan))
    return ob


def scene_extent():
    """The x and z extents of everything visible, in world units"""
    lo, hi = Vector((1e9, 1e9, 1e9)), Vector((-1e9, -1e9, -1e9))
    bpy.context.view_layer.update()
    for ob in bpy.context.scene.objects:
        if ob.type not in ("MESH", "CURVE", "FONT"):
            continue
        for c in ob.bound_box:
            p = ob.matrix_world @ Vector(c)
            lo = Vector(map(min, lo, p))
            hi = Vector(map(max, hi, p))
    return lo, hi


def to_px(scene, cam, p):
    v = world_to_camera_view(scene, cam, Vector(p))
    return v.x * scene.render.resolution_x, (1 - v.y) * scene.render.resolution_y


def set_border(scene, cam, x0, z0, x1, z1, y):
    a = world_to_camera_view(scene, cam, Vector((x0, y, z0)))
    b = world_to_camera_view(scene, cam, Vector((x1, y, z1)))
    r = scene.render
    r.use_border = True
    r.use_crop_to_border = False
    r.border_min_x, r.border_max_x = max(0, min(a.x, b.x)), min(1, max(a.x, b.x))
    r.border_min_y, r.border_max_y = max(0, min(a.y, b.y)), min(1, max(a.y, b.y))


def render(scene, path):
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def render_model(mid, spec, args, tex, cache, builder=None):
    """Renders the three passes of one model; `builder(spec, tex, cache)` makes its scene and Head (build(), a head, by
    default; render_gear.py's combos, half stacks and pedals pass theirs)"""
    scene, head = (builder or build)(spec, tex, cache)
    lo, hi = scene_extent()
    centre = ((lo.x + hi.x) / 2, 0, (lo.z + hi.z) / 2)
    cam = studio(scene, head, hi.x - lo.x, hi.z - lo.z, centre)
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 24 if args.preview else args.samples
    scene.cycles.use_denoising = True
    scene.render.film_transparent = True
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Punchy"
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "16"
    if args.preview:
        scene.render.resolution_percentage = 50
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    base_png = os.path.join(out, f"{mid}.png")
    on_png = os.path.join(out, f"{mid}-on-full.png")
    ptr_png = os.path.join(out, f"{mid}-pointer-full.png")

    # pass 1: the head, pointers hidden, the lamp off, the switches off
    for parts in head.pointers:
        for ob in parts:
            ob.hide_render = True
    render(scene, base_png)

    # pass 2: the lamp lit and the switches on, only around them (none for a pedal without an LED: a rocker)
    if head.lamp is None:
        on_png = None
        x0 = z0 = x1 = z1 = 0.0
    else:
        head.lamp.data.materials[0] = lamp_material(hex_rgb(spec["lamp"]), True)
        head.lamp_light.data.energy = 3.0
        for rk, _, on in head.rockers:
            rk.rotation_euler = on
        x0, z0, x1, z1 = head.on_box
        set_border(scene, cam, x0, z0, x1, z1, head.face_y)
        render(scene, on_png)
        head.lamp.data.materials[0] = lamp_material(hex_rgb(spec["lamp"]), False)
        head.lamp_light.data.energy = 0.0
        for rk, off, _ in head.rockers:
            rk.rotation_euler = off

    # pass 3: the first knob's pointer alone, everything else held out (none for a pedal without knobs: a rocker)
    if not head.knob_centres:
        ptr_png = None
    else:
        render_pointer(scene, cam, head, ptr_png)
    scene.render.use_border = False
    return finish_face(scene, cam, head, base_png, on_png, ptr_png, x0, z0, x1, z1)


def render_pointer(scene, cam, head, ptr_png):
    kx, ky = head.knob_centres[0][0], head.knob_centres[0][1]
    turning = set(head.pointers[0])
    for ob in scene.objects:
        if ob.type in ("MESH", "CURVE", "FONT"):
            ob.is_holdout = ob not in turning
    for ob in head.pointers[0]:
        ob.hide_render = False
    kz = head.knob_centres[0][2]
    reach = head.knob_radius * 2.3
    set_border(scene, cam, kx - reach, kz - reach, kx + reach, kz + reach, ky)
    render(scene, ptr_png)
    for ob in scene.objects:
        if ob.type in ("MESH", "CURVE", "FONT"):
            ob.is_holdout = False


def finish_face(scene, cam, head, base_png, on_png, ptr_png, x0, z0, x1, z1):
    # where things are, in the base image's pixels
    face = {"knobs": [], "pixels": [scene.render.resolution_x, scene.render.resolution_y]}
    sc = scene.render.resolution_percentage / 100
    for x, y, z in head.knob_centres:
        px, py = to_px(scene, cam, (x, y, z))
        face["knobs"].append((px * sc, py * sc))
    sx, sy = to_px(scene, cam, head.switch[0])
    face["switch"] = (sx * sc, sy * sc, head.switch[1] / cam.data.ortho_scale * scene.render.resolution_x * sc)
    if head.lamp is not None:
        lx, ly = to_px(scene, cam, head.lamp_centre[0])
        face["lamp"] = (lx * sc, ly * sc, head.lamp_centre[1] / cam.data.ortho_scale * scene.render.resolution_x * sc)
    else:
        face["lamp"] = (0.0, 0.0, 0.0)
    face["knob_radius_px"] = head.knob_radius / cam.data.ortho_scale * scene.render.resolution_x * sc
    if head.lamp is not None:
        a = to_px(scene, cam, (x0, head.face_y, z1))
        b = to_px(scene, cam, (x1, head.face_y, z0))
        face["on_box"] = (a[0] * sc, a[1] * sc, b[0] * sc, b[1] * sc)
    else:
        face["on_box"] = (0.0, 0.0, 0.0, 0.0)
    face["sliders"] = []   # (x, top y, bottom y) in pixels: where a slider's cap centre goes, full to empty
    for x, top, bottom in getattr(head, "sliders", []):
        a = to_px(scene, cam, (x, head.face_y, top))
        b = to_px(scene, cam, (x, head.face_y, bottom))
        face["sliders"].append((a[0] * sc, a[1] * sc, b[1] * sc))
    if getattr(head, "name_box", None):  # a pedal: where the UI prints the block's name (x0, z0, x1, z1)
        nx0, nz0, nx1, nz1 = head.name_box
        a = to_px(scene, cam, (nx0, head.face_y, nz1))
        b = to_px(scene, cam, (nx1, head.face_y, nz0))
        face["name_box"] = (a[0] * sc, a[1] * sc, b[0] * sc, b[1] * sc)
    return base_png, on_png, ptr_png, face


# ---- turning the passes into the app's images --------------------------------------------------------------------


def finish(mid, spec, base_png, on_png, ptr_png, face, out, install, kind="amp"):
    """Crops the head to its pixels, cuts the pointer and the "on" patch, writes WebPs and the face. kind "pedal" (
    render_gear.py): installed into resources/pedals/ (the thumbnail 384 px high), its knobs turning whatever the
    block's face knobs are (an empty name), and where the UI prints the block's name and in what ink"""
    from PIL import Image, ImageFilter

    def load(path):
        im = Image.open(path)
        a = np.asarray(im).astype(np.float32)
        a /= 65535.0 if a.max() > 255 else 255.0
        return a

    base = load(base_png)
    on = load(on_png) if on_png else None
    ptr = load(ptr_png) if ptr_png else None
    h, w = base.shape[:2]
    if on_png is None:   # no LED (a rocker): an empty "on" box in the middle
        ox0 = ox1 = w // 2
        oy0 = oy1 = h // 2
        patch = np.zeros((1, 1, 4), np.float32)
    else:
        # the "on" pass is the base outside its border; paste it in, with a glow around the lamp's brightest pixels
        ox0, oy0, ox1, oy1 = [int(round(v)) for v in face["on_box"]]
        ox0, oy0, ox1, oy1 = max(0, ox0), max(0, oy0), min(w, ox1), min(h, oy1)
        patch = on[oy0:oy1, ox0:ox1].copy()
        # the glow comes from what the lamp lit: the patch brighter than the base, within the lamp's bezel
        lx, ly, lr = face["lamp"]
        yy, xx = np.mgrid[oy0:oy1, ox0:ox1]
        disk = (np.hypot(xx + 0.5 - lx, yy + 0.5 - ly) <= lr * 1.05)
        lift = np.clip(patch[..., :3].max(axis=2) - base[oy0:oy1, ox0:ox1, :3].max(axis=2), 0, 1) * disk
        tint = np.array([int(spec["lamp"][i:i + 2], 16) / 255 for i in (0, 2, 4)], np.float32)
        bright = np.clip(lift * 2.0, 0, 1)[..., None] * tint
        glow_img = Image.fromarray((np.clip(bright, 0, 1) * 255).astype(np.uint8))
        glow = np.asarray(glow_img.filter(ImageFilter.GaussianBlur(radius=max(2, (oy1 - oy0) / 14)))).astype(np.float32)
        glow /= 255.0
        patch[..., :3] = 1 - (1 - patch[..., :3]) * (1 - glow * 0.9)  # screen
        patch[..., 3] = np.maximum(patch[..., 3], glow.max(axis=2) * 0.9)
        # feather the patch's edge: the base below is the same there
        ph, pw = patch.shape[:2]
        fy = np.minimum(np.arange(ph), np.arange(ph)[::-1])[:, None]
        fx = np.minimum(np.arange(pw), np.arange(pw)[::-1])[None, :]
        feather = np.clip(np.minimum(fx, fy) / 6.0, 0, 1)
        patch[..., 3] *= feather

    # crop everything to the head (a few pixels' margin)
    alpha = base[..., 3]
    ys, xs = np.nonzero(alpha > 0.002)
    cx0, cy0 = max(0, xs.min() - 4), max(0, ys.min() - 4)
    cx1, cy1 = min(w, xs.max() + 5), min(h, ys.max() + 5)
    head = base[cy0:cy1, cx0:cx1]
    hw, hh = head.shape[1], head.shape[0]
    # the patch inside the crop too (a lamp near the edge had it a few pixels past it)
    if ox0 < cx0 or oy0 < cy0 or ox1 > cx1 or oy1 > cy1:
        nx0, ny0, nx1, ny1 = max(ox0, cx0), max(oy0, cy0), min(ox1, cx1), min(oy1, cy1)
        patch = patch[ny0 - oy0:ny1 - oy0, nx0 - ox0:nx1 - ox0]
        ox0, oy0, ox1, oy1 = nx0, ny0, nx1, ny1

    def frac(px, py):
        return (px - cx0) / hw, (py - cy0) / hh

    # the pointer: a square around the first knob's centre (rounded to a pixel, the centre of an odd square)
    if face["knobs"]:
        kx, ky = face["knobs"][0]
        half = int(math.ceil(face["knob_radius_px"] * 2.05))
        ix, iy = int(round(kx)), int(round(ky))
        pointer = ptr[iy - half:iy + half + 1, ix - half:ix + half + 1]
    else:   # no knobs (a rocker): no pointer
        half, pointer = 0, None

    def save(arr, path, quality=96, lossless=False):
        im = Image.fromarray((np.clip(arr, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")
        im.save(path, "WEBP", quality=quality, lossless=lossless, method=6, exact=True)
        return im

    os.makedirs(out, exist_ok=True)
    head_im = save(head, os.path.join(out, f"{mid}.webp"))
    if pointer is not None:
        save(pointer, os.path.join(out, f"{mid}-pointer.webp"), lossless=True)
    save(patch, os.path.join(out, f"{mid}-on.webp"), lossless=True)
    if install:
        amps = os.path.join(ROOT, "resources", "amps")
        home = os.path.join(ROOT, "resources", "pedals") if kind == "pedal" else amps
        head_im.save(os.path.join(home, f"{mid}.webp"), "WEBP", quality=96, method=6, exact=True)
        if kind == "pedal" and hw > 2 * hh:   # a rack unit: 768 wide
            thumb = head_im.resize((768, max(1, round(768 * hh / hw))), Image.LANCZOS)
        elif kind == "pedal":
            thumb = head_im.resize((max(1, round(384 * hw / hh)), 384), Image.LANCZOS)
        else:
            thumb = head_im.resize((384, max(1, round(384 * hh / hw))), Image.LANCZOS)
        thumb.save(os.path.join(home, "thumbs", f"{mid}.webp"), "WEBP", quality=92, method=6, exact=True)
        os.makedirs(os.path.join(amps, "parts"), exist_ok=True)  # every render's parts, pedals' too
        if pointer is not None:
            save(pointer, os.path.join(amps, "parts", f"{mid}-pointer.webp"), lossless=True)
        save(patch, os.path.join(amps, "parts", f"{mid}-on.webp"), lossless=True)

    knobs = []
    names = ("",) * len(face["knobs"]) if kind == "pedal" else NAM_KNOBS
    for (px, py), name in zip(face["knobs"], names):
        fx_, fy_ = frac(round(px), round(py))  # the pointer turns about the pixel centre it was cut around
        knobs.append((name, fx_, fy_, face["knob_radius_px"] / hw))
    sx, sy, sr = face["switch"]
    sfx, sfy = frac(sx, sy)
    px0, py0 = frac(ox0, oy0)
    px1, py1 = frac(ox1, oy1)
    info = {
        "kind": kind,
        "id": mid, "name": spec["name"], "code": spec["code"], "size": [hw, hh],
        "knobs": knobs, "switch": [sfx, sfy, sr / hw],
        "pointer": {"half": (half + 0.5) / hw if pointer is not None else 0.0},
        "on": [px0, py0, px1 - px0, py1 - py0],
        "style_tags": spec["style_tags"],
    }
    if "name_box" in face:
        nx0, ny0 = frac(face["name_box"][0], face["name_box"][1])
        nx1, ny1 = frac(face["name_box"][2], face["name_box"][3])
        info["name_box"] = [nx0, ny0, nx1 - nx0, ny1 - ny0]
        info["ink"] = spec["ink"]
    sliders = []
    for px, ptop, pbottom in face.get("sliders", []):
        fx_, ft = frac(round(px), ptop)
        sliders.append(("", fx_, ft, frac(px, pbottom)[1], face["knob_radius_px"] / 0.62 / hw))
    info["sliders"] = sliders
    knob_cpp = ", ".join(f'{{ "{n}", {x:.4f}f, {y:.4f}f, {r:.4f}f }}' for n, x, y, r in knobs)
    if sliders:   # a slider pedal: its caps are no knobs
        knob_cpp = ""
    slider_cpp = ""
    if sliders:
        slider_cpp = ",\n  { " + ", ".join(f'{{ "{n}", {x:.4f}f, {t:.4f}f, {b:.4f}f, {w:.4f}f }}'
                                             for n, x, t, b, w in sliders) + " }"
    info["cpp_face"] = (f'{{ "{mid}",\n  {{ {knob_cpp} }},\n  {{}}, {{ {sfx:.4f}f, {sfy:.4f}f, {sr / hw:.4f}f }}, {{}}'
                        f'{slider_cpp} }},')
    extra = ""
    if "name_box" in face:
        nx0, ny0 = frac(face["name_box"][0], face["name_box"][1])
        nx1, ny1 = frac(face["name_box"][2], face["name_box"][3])
        extra = (f', {nx0:.4f}f, {ny0:.4f}f, {nx1 - nx0:.4f}f, {ny1 - ny0:.4f}f, 0x{spec["ink"]}u')
    info["cpp_sprites"] = (f'{{ "{mid}", {info["pointer"]["half"]:.5f}f, {px0:.4f}f, {py0:.4f}f, {px1 - px0:.4f}f, '
                           f'{py1 - py0:.4f}f{extra} }},')
    with open(os.path.join(out, f"{mid}.json"), "w") as f:
        json.dump(info, f, indent=1)
    return info


def write_faces(infos):
    """Puts the faces and sprites between the markers in src/ui/PedalFaces.cpp (renderedAmpFaces(), allAmpSprites();
    the pedals' in renderedPedalFaces()), keeping the entries of models not rendered this time"""
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")
    with open(path) as f:
        src = f.read()

    def replace(src, tag, key, infos):
        begin, end = f"// RENDERED-{tag}-BEGIN\n", f"// RENDERED-{tag}-END"
        i, j = src.index(begin) + len(begin), src.index(end)
        entries, current = {}, None
        for line in src[i:j].splitlines(keepends=True):  # the entries already there, by id
            if line.lstrip().startswith('{ "'):
                current = line.split('"')[1]
                entries[current] = ""
            if current:
                entries[current] += line
        for info in infos:
            entries[info["id"]] = "".join("        " + l + "\n" for l in info[key].splitlines())
        order = sorted(entries, key=lambda k: (k.rsplit("-", 1)[0], int(k.rsplit("-", 1)[1])))
        return src[:i] + "".join(entries[k] for k in order) + src[j:]

    amps = [i for i in infos if i.get("kind", "amp") != "pedal"]
    pedals = [i for i in infos if i.get("kind") == "pedal"]
    if amps:
        src = replace(src, "FACES", "cpp_face", amps)
        src = replace(src, "SPRITES", "cpp_sprites", amps)
    if pedals:
        src = replace(src, "PEDAL-FACES", "cpp_face", pedals)
        src = replace(src, "PEDAL-SPRITES", "cpp_sprites", pedals)
    with open(path, "w") as f:
        f.write(src)


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument("ids", nargs="*")
    ap.add_argument("--out", default="amp-renders")
    ap.add_argument("--samples", type=int, default=256)
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--install", action="store_true")
    ap.add_argument("--faces-only", action="store_true", help="write the faces from the JSONs in --out, no render")
    args = ap.parse_args(argv)
    if args.install:
        sys.exit("render_amp.py: history; gear_lineup.py makes and installs the plugin's amps and cabinets (2026-12-22)")
    if args.faces_only:
        infos = []
        for mid in args.ids or list(MODELS):
            with open(os.path.join(os.path.abspath(args.out), f"{mid}.json")) as f:
                infos.append(json.load(f))
        write_faces(infos)
        return
    cache = os.path.join(os.path.abspath(args.out), "cache")
    tex = prepare_textures(cache)
    infos = []
    for mid in args.ids or list(MODELS):
        spec = MODELS[mid]
        base_png, on_png, ptr_png, face = render_model(mid, spec, args, tex, cache)
        infos.append(finish(mid, spec, base_png, on_png, ptr_png, face, os.path.abspath(args.out),
                            args.install and not args.preview))
    if args.install and not args.preview:
        write_faces(infos)
    for info in infos:
        print(info["cpp_face"])
    for info in infos:
        print(info["cpp_sprites"])


if __name__ == "__main__":
    main()
