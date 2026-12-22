# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The alien gear rebuilt in Blender (owner, 2026-12-10: "redo all of the old alien-themed pedals, amp heads, combos,
and cabinets with the new Blender 3D generated method"), for Settings' Gear type: Alien. Clean renders like the real
gear's (no smoke or fog, no coloured stage lights, no cables), the old Krea-2 photos the reference: their colours and,
on the pedals, their glowing symbols, which stay as colourful as they were (a lit neon decal). Knobs, LEDs, footswitches
and treadles are the real gear's (gear_pedals.py, render_amp.py): their pointers turn, their LEDs light, treadles rock.

The textures are the owner's (docs/AlienGearTexturePrompts.txt; import_textures.py --alien): the dark pedal finishes,
coverings and grille cloth in textures/, the amps' emblems in emblems/. The perforated metal grilles are made here
(perforation()): the generated ones' holes weren't even, so their photos give only the metal.

Ids (never renumbered: stored in settings) are the photos' own, so a pick stays: pedal-<n> (the spares NAM pedal
captures pick from), amp-<n> (heads), stack-<n> (half stacks), <size>-<n> (cabinets); new ones: apedal-<n>, each block
type's own (in the order of gear_pedal_table.PEDALS' types), and acombo-<n>, combos (the photos had none).
"""
import colorsys
import json
import math
import os
import random
import re

import bpy

import render_amp as ra
import gear_common as gc
import gear_pedals as gp
import gear_amps as ga
from gear_pedal_table import PEDALS

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = ra.ROOT
EMBLEMS = os.path.join(HERE, "emblems")
GLYPHS = os.path.join(HERE, "alien_glyphs")
hex_rgb = ra.hex_rgb

# ---- the owner's alien finishes ---------------------------------------------------------------------------------------
# finish -> (texture, tintable, metallic, roughness, coat, tile cm, bump), as gear_common.FINISHES
gc.FINISHES.update({
    "enamel": ("pedal-enamel-gloss", True, 0.0, 0.2, 0.9, 5.0, 0.03),
    "blacksteel": ("pedal-blackened-steel", False, 0.85, 0.42, 0.0, 10.0, 0.08),
    "smoked": ("pedal-smoked-acrylic", False, 0.0, 0.06, 1.0, 8.0, 0.0),
    "frosted": ("pedal-frosted-acrylic", True, 0.0, 0.55, 0.15, 5.0, 0.08),
    "marble": ("pedal-marble-black", False, 0.0, 0.16, 0.9, 10.0, 0.0),
    "blued": ("pedal-gunmetal-blued", False, 1.0, 0.3, 0.0, 10.0, 0.04),
    "veins": ("pedal-etched-veins", True, 0.8, 0.36, 0.0, 9.0, 0.35),
    "circuit": ("pedal-etched-circuit", True, 0.8, 0.36, 0.0, 9.0, 0.35),
    "hexetch": ("pedal-etched-hex", True, 0.8, 0.36, 0.0, 6.0, 0.35),
    "carbon": ("carbon-fibre", False, 0.2, 0.22, 0.9, 6.0, 0.08),
})

# the neon colours the symbols are lit in when a photo gives none
NEONS = ["2ae8ff", "ff3ad8", "a05aff", "9aff3a", "ff8a2a", "ff2a4a", "2affc0", "ffc83a", "ff6aa8", "3a8aff"]

# the dark finishes and their paint (a tintable one's colour; a photo's tint, white for none)
DARK = [("smoked", "ffffff"), ("blacksteel", "ffffff"), ("marble", "ffffff"), ("blued", "ffffff"),
        ("veins", "2a2a30"), ("circuit", "26282c"), ("hexetch", "2a2a2e"), ("carbon", "ffffff"),
        ("enamel", "0c0c0e"), ("enamel", "1a1030"), ("enamel", "0c1a20"), ("blacksteel", "ffffff")]
LIGHT = [("frosted", "e8e8ec"), ("enamel", "eae6f0"), ("frosted", "d8d0e8"), ("enamel", "f0f0f0")]


def refs():
    with open(os.path.join(GLYPHS, "alien_colours.json")) as f:
        return json.load(f)


def neon(hex_):
    """A photo's symbol colour as neon: its hue, saturated and at full brightness (a near-white stays white)"""
    r, g, b = (int(hex_[i:i + 2], 16) / 255 for i in (0, 2, 4))
    h, s, v = colorsys.rgb_to_hsv(r, g, b)
    if s < 0.18:
        return "e8f0ff"
    r, g, b = colorsys.hsv_to_rgb(h, max(s, 0.78), 1.0)
    return "".join(f"{round(c * 255):02x}" for c in (r, g, b))


PAINTED = False   # build_pedal() sets it for a light pedal: its symbol is paint, barely lit


def neon_material(name, hex_, strength=2.6):
    """A lit neon decal: dark glass that glows in its colour (the symbols, the frames, the emblems); on a light pedal
    (PAINTED) the colour as paint, a little lit"""
    if PAINTED:
        m = ra.principled(name, hex_rgb(hex_), roughness=0.35, coat=0.6)
        b = ra.bsdf(m)
        b.inputs["Emission Color"].default_value = (*hex_rgb(hex_), 1)
        b.inputs["Emission Strength"].default_value = min(strength, 0.35)
        return m
    m = ra.principled(name, (0.02, 0.02, 0.02), roughness=0.3, coat=0.5)
    b = ra.bsdf(m)
    b.inputs["Emission Color"].default_value = (*hex_rgb(hex_), 1)
    b.inputs["Emission Strength"].default_value = strength
    return m


def halo_material(name, hex_, alpha=0.22):
    """The faint light a neon decal throws on the face round it: its colour, mostly see-through"""
    m = neon_material(name, hex_, 1.0)
    nt = m.node_tree
    out = nt.nodes["Material Output"]
    mix = nt.nodes.new("ShaderNodeMixShader")
    tr = nt.nodes.new("ShaderNodeBsdfTransparent")
    mix.inputs["Fac"].default_value = alpha
    nt.links.new(tr.outputs[0], mix.inputs[1])
    nt.links.new(ra.bsdf(m).outputs[0], mix.inputs[2])
    nt.links.new(mix.outputs[0], out.inputs["Surface"])
    return m


def blurred(image_path, radius):
    """A mask blurred (its halo), next to it in the render cache"""
    from PIL import Image, ImageFilter
    import numpy as np
    dst = os.path.join(CACHE, os.path.basename(image_path)[:-4] + f"-halo{radius}.png")
    if not os.path.exists(dst):
        im = Image.open(image_path).convert("L")
        pad = radius * 3
        big = Image.new("L", (im.width + 2 * pad, im.height + 2 * pad))
        big.paste(im, (pad, pad))
        a = np.asarray(big.filter(ImageFilter.GaussianBlur(radius))).astype(np.float32)
        a = np.clip(a / max(a.max(), 1) * 1.6, 0, 1)
        Image.fromarray((a * 255).astype(np.uint8)).save(dst)
    return dst


CACHE = "/tmp"   # render_alien.py sets its cache folder


def masked_neon(name, image_path, hex_, strength=2.6, alpha=1.0):
    """A neon decal from a white-on-black mask: lit where the mask is, see-through elsewhere (a plane's UVs)"""
    m = neon_material(name, hex_, strength)
    nt = m.node_tree
    tex = ra.image_node(m, image_path, "Non-Color")
    uv = nt.nodes.new("ShaderNodeTexCoord")
    nt.links.new(uv.outputs["UV"], tex.inputs["Vector"])
    out = nt.nodes["Material Output"]
    b = ra.bsdf(m)
    mix = nt.nodes.new("ShaderNodeMixShader")
    tr = nt.nodes.new("ShaderNodeBsdfTransparent")
    if alpha < 1.0:
        k = nt.nodes.new("ShaderNodeMath")
        k.operation = "MULTIPLY"
        k.inputs[1].default_value = alpha
        nt.links.new(tex.outputs["Color"], k.inputs[0])
        nt.links.new(k.outputs[0], mix.inputs["Fac"])
    else:
        nt.links.new(tex.outputs["Color"], mix.inputs["Fac"])
    nt.links.new(tr.outputs[0], mix.inputs[1])
    nt.links.new(b.outputs[0], mix.inputs[2])
    nt.links.new(mix.outputs[0], out.inputs["Surface"])
    return m


def neon_image(name, path, colour, cx, y, cz, w, h, halo=True):
    """A lit decal from a mask and its halo behind it"""
    image_plane(name, path, masked_neon(name + "_neon", path, colour), cx, y, cz, w, h)
    if halo:
        from PIL import Image
        iw = Image.open(path).width
        r = max(4, iw // 40)
        hp = blurred(path, r)
        grow = 6 * r * w / iw   # the halo's image is padded 3r all round
        image_plane(name + "_halo", hp, masked_neon(name + "_halo", hp, colour, 1.0, 0.35), cx, y + 0.001, cz,
                    w + grow, h + grow)


def image_plane(name, image_path, mat, cx, y, cz, w, h):
    bpy.ops.mesh.primitive_plane_add(size=1, location=(cx, y, cz), rotation=(math.pi / 2, 0, 0))
    ob = ra.named(name, mat)
    ob.scale = (w, h, 1)
    return ob


def fit_image(path, box_w, box_h):
    from PIL import Image
    iw, ih = Image.open(path).size
    k = min(box_w / iw, box_h / ih)
    return iw * k, ih * k


# ---- perforated metal ------------------------------------------------------------------------------------------------


def perforation(cache, kind):
    """A seamless mask tile of a perforated sheet (white metal, black holes), 1 tile = PERF_TILE[kind] cm across"""
    import numpy as np
    from PIL import Image
    path = os.path.join(cache, f"perf-{kind}.png")
    if os.path.exists(path):
        return path
    s3 = math.sqrt(3)
    n = 1024
    if kind in ("hex", "round", "fine"):
        W, H = 1.0, s3                    # two rows of the hexagonal lattice
        r = {"hex": 0.4, "round": 0.36, "fine": 0.44}[kind]
    elif kind == "slot":
        W, H = 1.0, 0.5
    else:   # diamond: expanded metal
        W, H = 1.0, 0.6
    px, py = n, int(round(n * H / W))
    ss = 3
    ys, xs = np.mgrid[0:py * ss, 0:px * ss].astype(np.float32)
    x = (xs + 0.5) / (px * ss) * W
    y = (ys + 0.5) / (py * ss) * H
    if kind in ("hex", "round", "fine"):
        centres = [(0, 0), (1, 0), (0, H), (1, H), (0.5, H / 2)]
        d = np.full(x.shape, 9.0, np.float32)
        for cx, cy in centres:
            dx, dy = np.abs(x - cx), np.abs(y - cy)
            if kind == "round":
                dd = np.hypot(dx, dy)
            else:   # a hexagon, flat sides left and right
                dd = np.maximum(dx * s3 / 2 + dy / 2, dy) / (s3 / 2)
            d = np.minimum(d, dd)
        hole = d < r
    elif kind == "slot":
        hole = np.zeros(x.shape, bool)
        for cx, cy in ((0.0, 0.125), (1.0, 0.125), (0.5, 0.375)):
            dx = np.maximum(np.abs(x - cx) - 0.3, 0)
            hole |= np.hypot(dx, np.abs(y - cy)) < 0.07
    else:
        hole = np.zeros(x.shape, bool)
        for cx, cy in ((0, 0), (1, 0), (0, H), (1, H), (0.5, H / 2)):
            hole |= (np.abs(x - cx) / 0.42 + np.abs(y - cy) / (H * 0.4)) < 1
    m = (~hole).astype(np.float32).reshape(py, ss, px, ss).mean(axis=(1, 3))
    Image.fromarray((m * 255).astype(np.uint8), "L").save(path)
    return path


PERF_TILE = {"hex": 2.2, "round": 0.9, "fine": 0.7, "slot": 3.6, "diamond": 2.6}
PERF_RATIO = {"hex": math.sqrt(3), "round": math.sqrt(3), "fine": math.sqrt(3), "slot": 0.5, "diamond": 0.6}


def perforated_material(name, cache, kind, tex, metal="blacksteel", tint="ffffff", width=10.0, height=10.0):
    """A perforated sheet on a plane's UVs (width x height cm): the metal (a finish's texture), see-through holes"""
    tex_name, _, metallic, rough, coat, tile, bump = gc.FINISHES[metal]
    m = ra.principled(name, (1, 1, 1), metallic=metallic, roughness=rough, coat=coat)
    nt = m.node_tree
    b = ra.bsdf(m)
    uv = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    t = PERF_TILE[kind]
    mp.inputs["Scale"].default_value = (width / t, height / (t * PERF_RATIO[kind]), 1)
    nt.links.new(uv.outputs["UV"], mp.inputs["Vector"])
    mask = ra.image_node(m, perforation(os.path.dirname(tex[tex_name]), kind), "Non-Color")
    nt.links.new(mp.outputs["Vector"], mask.inputs["Vector"])
    mp2 = nt.nodes.new("ShaderNodeMapping")
    mp2.inputs["Scale"].default_value = (width / 14, height / 14, 1)
    nt.links.new(uv.outputs["UV"], mp2.inputs["Vector"])
    col = ra.image_node(m, tex[tex_name])
    nt.links.new(mp2.outputs["Vector"], col.inputs["Vector"])
    mul = nt.nodes.new("ShaderNodeMix")
    mul.data_type = "RGBA"
    mul.blend_type = "MULTIPLY"
    mul.inputs["Factor"].default_value = 1.0
    nt.links.new(col.outputs["Color"], mul.inputs["A"])
    mul.inputs["B"].default_value = (*hex_rgb(tint), 1)
    nt.links.new(mul.outputs["Result"], b.inputs["Base Color"])
    ra.bump_from(m, mask.outputs["Color"], 0.6, 0.05)   # the holes' edges catch the light
    out = nt.nodes["Material Output"]
    mix = nt.nodes.new("ShaderNodeMixShader")
    tr = nt.nodes.new("ShaderNodeBsdfTransparent")
    nt.links.new(mask.outputs["Color"], mix.inputs["Fac"])
    nt.links.new(tr.outputs[0], mix.inputs[1])
    nt.links.new(b.outputs[0], mix.inputs[2])
    nt.links.new(mix.outputs[0], out.inputs["Surface"])
    return m


# ---- speakers, tubes, emblems: what sits behind or on an alien front -------------------------------------------------


def speaker(name, cx, y, cz, R, tex, depth=0.8):
    """A speaker seen from the front: its basket's rim, the surround, the cone (the owner's cone paper) and the dust
    cap, pressed into `depth` cm (the camera looks straight on, so it can't tell)"""
    rim = ra.principled(f"{name}_rim", hex_rgb("1a1a1c"), metallic=0.8, roughness=0.4)
    rubber = ra.principled(f"{name}_surround", hex_rgb("0a0a0a"), roughness=0.6)
    cone = gc.finish_material(f"{name}_cone", "3a3a3e", "matte", tex)
    if "speaker-cone" in tex:
        cone = ra.tolex_material(tex["speaker-cone"], (0.42, 0.42, 0.44), 8.0)
    cap = ra.principled(f"{name}_cap", hex_rgb("2a2a2e"), roughness=0.6)
    ra.cyl(f"{name}_rim", R, depth * 0.15, cx, y, cz, rim, verts=96, bevel=0.15)
    bpy.ops.mesh.primitive_torus_add(major_radius=R * 0.97, minor_radius=R * 0.025, major_segments=96,
                                     minor_segments=12, location=(cx, y - depth * 0.2, cz), rotation=(math.pi / 2, 0, 0))
    ra.named(f"{name}_ring", ra.principled(f"{name}_ring", hex_rgb("8a8a92"), metallic=1.0, roughness=0.25))
    bpy.ops.object.shade_smooth()
    bpy.ops.mesh.primitive_torus_add(major_radius=R * 0.89, minor_radius=R * 0.06, major_segments=96,
                                     minor_segments=16, location=(cx, y - depth * 0.3, cz), rotation=(math.pi / 2, 0, 0))
    ob = ra.named(f"{name}_surround", rubber)
    ob.scale = (1, 1, 0.5)
    bpy.ops.object.shade_smooth()
    bpy.ops.mesh.primitive_cone_add(radius1=R * 0.84, radius2=R * 0.24, depth=depth * 0.6, vertices=96,
                                    location=(cx, y - depth * 0.1, cz), rotation=(-math.pi / 2, 0, 0))
    ra.named(f"{name}_cone", cone)
    bpy.ops.object.shade_smooth()
    bpy.ops.mesh.primitive_uv_sphere_add(radius=R * 0.2, location=(cx, y - depth * 0.35, cz))
    ob = ra.named(f"{name}_cap", cap)
    ob.scale = (1, 0.15, 1)
    bpy.ops.object.shade_smooth()


def tube(name, cx, y, cz, h, r):
    """A power valve glowing warm behind a grille, pressed flat like the speakers"""
    glass = ra.principled(f"{name}_glass", (0.6, 0.6, 0.62), roughness=0.05)
    ra.bsdf(glass).inputs["Transmission Weight"].default_value = 0.85
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=h, vertices=32, location=(cx, y, cz))
    ob = ra.named(f"{name}_glass", glass)
    ob.scale = (1, 0.3, 1)
    mod = ob.modifiers.new("bevel", "BEVEL")
    mod.width = r * 0.6
    mod.segments = 4
    bpy.ops.object.shade_smooth()
    plate = ra.principled(f"{name}_plate", hex_rgb("2a2622"), metallic=0.6, roughness=0.5)
    ra.box(f"{name}_plate", (r * 1.1, 0.05, h * 0.5), (cx, y - 0.02, cz + h * 0.05), 0.05, plate, 1)
    glow = neon_material(f"{name}_glow", "ff7a2a", 3.0)
    ra.box(f"{name}_glow", (r * 0.35, 0.04, h * 0.32), (cx, y - 0.1, cz + h * 0.05), 0.05, glow, 1)
    ra.cyl(f"{name}_base", r * 1.05, 0.2, cx, y + 0.1, cz - h / 2 - 0.25, ra.principled("base", hex_rgb("1a1714"),
                                                                                           roughness=0.5))


def emblem_plate(name, emblem, colour, cx, y, cz, w, h, plate=True):
    """One of the owner's emblems (emblems/<emblem>.png) lit in `colour`, as big as fits w x h, on a dark glass plate"""
    path = os.path.join(EMBLEMS, emblem + ".png")
    ew, eh = fit_image(path, w * 0.9, h * 0.8)
    if plate:
        glass = ra.principled(f"{name}_glass", hex_rgb("050507"), roughness=0.08, coat=1.0)
        ra.box(f"{name}_glass", (ew + 1.2, 0.3, eh + 1.0), (cx, y + 0.1, cz), 0.3, glass, 3)
        y -= 0.07
    neon_image(f"{name}_art", path, colour, cx, y, cz, ew, eh)


# ---- pedals ---------------------------------------------------------------------------------------------------------

KNOBS = ["chrome", "speed", "boss", "davies", "capped", "witch", "line", "speed", "chrome", "davies"]


def _draw_glyph(glyph, box, y, mat):
    """gear_pedals.draw_glyph, and a symbol taken from a photo: {"image": mask} drawn as a lit decal in the box"""
    if "image" not in glyph:
        return _vector_glyph(glyph, box, y, mat)
    x0, z0, x1, z1 = box
    w, h = fit_image(glyph["image"], (x1 - x0) * 0.92, (z1 - z0) * 0.92)
    neon_image("glyph_image", glyph["image"], glyph["colour"], (x0 + x1) / 2, y - 0.002, (z0 + z1) / 2, w, h)


_vector_glyph = gp.draw_glyph
gp.draw_glyph = _draw_glyph


def type_ids():
    """The block types with a pedal of their own, in the real table's order: apedal-<n> is the n-th of these"""
    return [p["type"] for p in PEDALS if p["type"]]


def painted(hex_):
    """A neon colour as paint on a light pedal: deeper, so it shows on the light face"""
    r, g, b = (int(hex_[i:i + 2], 16) / 255 for i in (0, 2, 4))
    h, s, v = colorsys.rgb_to_hsv(r, g, b)
    r, g, b = colorsys.hsv_to_rgb(h, max(s, 0.85) if s > 0.15 else 0.0, 0.62 if s > 0.15 else 0.12)
    return "".join(f"{round(c * 255):02x}" for c in (r, g, b))


def pedal_spec(mid, rnd, colour, glyph, family="compact", n=3, light=False):
    finish, paint = rnd.choice(LIGHT if light else DARK)
    if light:
        colour = painted(colour)
        if glyph and "image" in glyph:
            glyph = dict(glyph, colour=colour)
    knob = rnd.choice(KNOBS)
    spec = dict(type=None, maker="DARKSUN", family=family, paint=paint, finish=finish, knob=knob, n=n,
                ink="1a1a1e" if light else "d8dce8", led=colour, lamp=colour, art=None, glyph=glyph,
                art_color=colour, neon=colour, style_tags="", code="", name="", alien=True, light=light)
    if knob == "witch":
        spec["knob_color"] = "101012"
    if knob == "capped":
        spec["knob_color"] = "c8c8cc"
    spec["frame"] = rnd.random() < 0.45 and family not in gp.TREADLES   # a lit frame round the face, as many had
    return spec


# block types whose pedal the owner asked for in a particular look, over the random one: finish, paint, knob
TYPE_LOOKS = {
    "gate": dict(finish="satin", paint="0e0e10", knob="soft"),   # owner, 2026-12-11: black, not shiny like chrome
    "singlecoil": dict(finish="satin", paint="0e0e10", knob="soft", light=False),   # owner, 2026-12-21: black
    "eq.graphic15": dict(finish="blacksteel", paint="ffffff"),   # a rack panel: dark metal (the gloss caught a band of
                                                                  # light right across it)
}


# block types whose pedal is modelled by a script of its own, which render_alien.py leaves alone (owner, 2026-12-22)
OWN_SCRIPT = {"tapeecho": "pedal_tape_echo.py"}

# block types whose pedal has sliders instead of knobs (owner, 2026-12-11: the EQs, every band on the face), how many:
# one for each of the block's knobs, in the panel's order (genericFaceParams() in the UI)
SLIDERS = {"eq.graphic": 8, "eq.parametric": 8, "eq.graphic10": 11, "eq.graphic15": 16}
# and their enclosures: compact, but the 10-band's wider pedal and the 15-band's rack unit (owner, 2026-12-11)
SLIDER_FAMILIES = {"eq.graphic10": "eq10", "eq.graphic15": "rack"}


# the DI boxes and bass preamps (owner, 2026-12-11: they looked like any pedal): square boxes with more knobs
# (gear_pedals.DI_FAMILIES), how many by what each block has
DI_KNOBS = {"studiodi": 3, "valvedi": 2, "optodi": 3, "hifipreamp": 7, "tubepreamp": 5, "britishpreamp": 7,
            "driverdi": 6, "dualdrive": 7, "moderndrive": 9, "crossoverdrive": 6}


def di_look(spec, mid):
    """A DI box's enclosure and its variations: size, which side the footswitch is, mini toggles, a frame or not"""
    rnd = random.Random(mid + "-di")
    spec["family"] = rnd.choice(gp.DI_FAMILIES)
    spec["n"] = DI_KNOBS[spec["type"]]
    spec["fs_side"] = rnd.choice([1, -1])
    spec["toggles"] = rnd.choice([0, 1, 2, 2, 3])
    spec["toggle_flip"] = rnd.randrange(2)
    spec["frame"] = rnd.random() < 0.35


def pedal_specs():
    """Every alien pedal: apedal-<n> (each block type's: its glyph from BlockGlyphs.cpp in its old photo's colour) and
    pedal-<n> (the spares: the symbol off its photo)"""
    import render_lineup as rl
    glyphs = rl.load_glyphs()
    ref = refs()
    out = {}
    for i, p in enumerate(PEDALS):
        t = p["type"]
        if not t:
            continue
        mid = f"apedal-{len(out) + 1}"
        rnd = random.Random(mid)
        colour = neon(ref[t]) if isinstance(ref.get(t), str) else rnd.choice(NEONS)
        fam = p["family"] if p["family"] in gp.TREADLES else rnd.choice(["compact"] * 5 + ["barrow", "wedge"])
        n = p["n"] if p["family"] in gp.TREADLES else max(1, min(p["n"], 3))
        light = rnd.random() < 0.12
        light = TYPE_LOOKS.get(t, {}).get("light", light)   # a look that asks for a dark pedal gets its neon unpainted
        spec = pedal_spec(mid, rnd, colour, glyphs.get(t), fam, n, light=light)
        spec["type"] = t
        if t in DI_KNOBS:
            di_look(spec, mid)
        if t in TYPE_LOOKS:
            spec.update(TYPE_LOOKS[t])
            spec.pop("knob_color", None)
        if t in SLIDERS:
            spec["sliders"] = SLIDERS[t]
            spec["family"] = SLIDER_FAMILIES.get(t, "compact")
            if spec["family"] == "rack":
                spec["frame"] = False
        out[mid] = spec
    for k in range(1, 100):
        path = os.path.join(GLYPHS, f"pedal-{k}.png")
        if not os.path.exists(path):
            break
        mid = f"pedal-{k}"
        rnd = random.Random(mid)
        colour = neon(ref[mid]) if isinstance(ref.get(mid), str) else rnd.choice(NEONS)
        fam = rnd.choice(["compact"] * 6 + ["barrow", "wedge", "screamer"])
        out[mid] = pedal_spec(mid, rnd, colour, {"image": path, "colour": colour}, fam,
                              rnd.choice([2, 3, 3, 3]), light=rnd.random() < 0.1)
    return out


def build_pedal(spec, tex, cache):
    """gear_pedals.build_pedal, made alien: its symbol and frame lit, no maker's lettering; a treadle's symbol on its
    board, rocking with it"""
    global PAINTED
    PAINTED = bool(spec.get("light"))
    scene, head = gp.build_pedal(spec, tex, cache)
    lit = neon_material("neon", spec["neon"])
    halo = halo_material("neon_halo", spec["neon"], 0.06)
    for ob in list(scene.objects):
        base = ob.name.split(".")[0]
        if base in ("glyph_line", "glyph_cap", "glyph_dot"):
            ob.data.materials.clear()
            ob.data.materials.append(lit)
            if base == "glyph_line":   # its halo: the line, wider, faint, just behind it
                h = ob.copy()
                h.data = ob.data.copy()
                h.data.bevel_depth *= 2.4
                h.data.materials.clear()
                h.data.materials.append(halo)
                h.location.y += 0.002
                bpy.context.collection.objects.link(h)
        if base == "maker":
            bpy.data.objects.remove(ob)
        elif base.startswith("slider_line"):   # a slider cap's line, lit like the symbol
            ob.data.materials.clear()
            ob.data.materials.append(lit)
    if spec.get("frame"):
        F = gp.FAMILIES[spec["family"]]
        W, L, T = F["W"], F["L"], F["T"]
        d = 0.42 if spec["family"] != "barrow" else 0.6
        pts = []
        rr = 0.5
        for (cx, cz, a0) in ((W / 2 - d - rr, L - d - rr, 0), (-W / 2 + d + rr, L - d - rr, 90),
                             (-W / 2 + d + rr, d + rr, 180), (W / 2 - d - rr, d + rr, 270)):
            pts += [(cx + rr * math.cos(math.radians(a0 + 90 * t / 8)), cz + rr * math.sin(math.radians(a0 + 90 * t / 8)))
                    for t in range(9)]
        ob = ra.poly_curve("frame", [pts], -T / 2 - 0.003, lit, bevel=0.045, cyclic=True)
        ob.scale = (1, 1, 0.3)
    if spec["family"] in gp.TREADLES and spec.get("glyph"):
        treadle_glyph(scene, head, spec, lit)
    PAINTED = False
    return scene, head


def treadle_glyph(scene, head, spec, mat):
    """A treadle's symbol, lit on its rubber toward the toe, turned with the board when it rocks"""
    from mathutils import Matrix
    F = gp.FAMILIES[spec["family"]]
    W, L, T = F["W"], F["L"], F["T"]
    face = -T / 2
    side = spec["family"] == "sidetreadle"
    Wt = gp.SIDE_TREADLE_W if side else W
    xt = -W / 2 + Wt / 2 if side else 0.0
    tw = Wt - 0.9
    rw = tw - (2.0 if spec["family"] == "treadle" else 1.2)
    lift = head.treadle_lift
    y = face - 1.1 - lift - 0.153
    zt = L - 0.3
    box = (xt - rw / 2 + 0.7, zt - 9.5, xt + rw / 2 - 0.7, zt - 3.0)
    before = set(scene.objects)
    _draw_glyph(spec["glyph"], box, y, mat)
    new = [ob for ob in scene.objects if ob not in before]
    halo = halo_material("neon_halo_t", spec["neon"], 0.06)
    for ob in list(new):
        if ob.name.split(".")[0] == "glyph_line":
            h = ob.copy()
            h.data = ob.data.copy()
            h.data.bevel_depth *= 2.4
            h.data.materials.clear()
            h.data.materials.append(halo)
            h.location.y += 0.002
            bpy.context.collection.objects.link(h)
            new.append(h)
    piv = None
    for ob in scene.objects:
        if ob.name.split(".")[0] == "treadle_pivot":
            piv = ob
    if piv is None:
        return
    for ob in new:   # as if parented before the pivot turned
        ob.parent = piv
        ob.matrix_parent_inverse = Matrix.Translation(piv.location).inverted()
    bpy.context.view_layer.update()


# ---- amps -----------------------------------------------------------------------------------------------------------

COVERINGS = [("tolex-black-fleck", (0.45, 0.45, 0.45)), ("tolex-hex-scale", (0.4, 0.4, 0.4)),
             ("tolex-iridescent", (0.6, 0.6, 0.6)), ("carbon-fibre", (0.5, 0.5, 0.5)),
             ("tolex-black-fleck", (0.35, 0.35, 0.38)), ("tolex-hex-scale", (0.3, 0.3, 0.32))]
LIGHT_COVERINGS = [("tolex-white-smooth", (0.9, 0.9, 0.92)), ("tolex-silver", (0.85, 0.85, 0.88))]
FRONTS = ["perf:hex", "perf:round", "perf:slot", "perf:diamond", "perf:fine", "cloth:grille-black-violet",
          "cloth:grille-fine-hex-mesh", "perf:hex", "perf:round"]
EMBLEM_NAMES = ["emblem-eye", "emblem-horned-skull", "emblem-hex-chain", "emblem-wings", "emblem-barbed",
                "emblem-waveform", "emblem-serpent", "emblem-rings", "emblem-ribcage"]
PERF_METALS = [("blacksteel", "ffffff"), ("blued", "ffffff"), ("blacksteel", "c8c8d0"), ("circuit", "2a2a2e"),
               ("hexetch", "3a3a3e")]


def amp_styles():
    """The style tags FileLooks.cpp gives each old photo (kAmpImageStyles): an extreme amp's look is the strangest"""
    src = open(os.path.join(ROOT, "src", "ui", "FileLooks.cpp")).read()
    tags = {}
    for mid, flags in re.findall(r'\{ "((?:amp|stack)-\d+)", ([^}]*)\}', src):
        tags[mid] = " ".join(t.lower() for t in re.findall(r"kAmp(\w+)", flags))
    return tags


def amp_look(mid, ref, rnd, tags="", kind="head"):
    """An alien amp's look, from its photo (how light it was, what glowed on it) and its seed"""
    r = ref.get(mid, {}) if isinstance(ref.get(mid), dict) else {}
    light = r.get("lum", 0.1) > 0.33
    cover, tint = rnd.choice(LIGHT_COVERINGS if light else COVERINGS)
    colour = neon(r["glow"]) if r.get("glow") else rnd.choice(NEONS)
    extreme = "extreme" in tags
    clean = "clean" in tags or "jazz" in tags
    panel = rnd.choice(["black", "brushed-black", "#16161c", "chrome" if clean else "black"])
    spec = dict(
        brand="", logo="word", badge="chrome", panel=panel, ink="101010" if panel == "chrome" else "d8dce8",
        piping=rnd.choice([None, "8a8a96", "3a3a44"]), corners=rnd.choice(["black", "chrome", "none"]),
        knob=rnd.choice(["chrome", "capped", "line", "chrome"]), line="f0f0f0", scale=rnd.choice(["dots", "numbers"]),
        tolex_tex=cover, tolex_tint=tint, lamp=colour, neon=colour, style_tags=tags, alien=True,
        alien_front=rnd.choice(FRONTS), perf_metal=rnd.choice(PERF_METALS),
        emblem=rnd.choice(EMBLEM_NAMES) if (extreme or rnd.random() < 0.55) else None,
        tubes=rnd.random() < (0.5 if not extreme else 0.3),
        neon_frame=rnd.random() < 0.35,
    )
    if spec["emblem"] and spec["emblem"] in ("emblem-ribcage", "emblem-rings") and kind == "head":
        spec["emblem"] = "emblem-eye"   # the square ones don't fit a head's strip
    if extreme:
        spec["labels"] = ga.METAL5
    elif "highgain" in tags:
        spec["labels"] = ga.HG5
    else:
        spec["labels"] = ga.NAM5
    return spec


def head_spec(mid, ref, tags):
    rnd = random.Random(mid)
    spec = amp_look(mid, ref, rnd, tags)
    W = rnd.choice([66, 70, 72, 74])
    spec.update(maker="ALIEN", name=mid.upper(), code="", size=(W, rnd.choice([26, 27, 28]), rnd.choice([26, 27, 28])),
                panel_h=8.2, knob_r=1.2, name_on_panel=False, caption=mid, px=1500)
    return spec


def cab_size(mid):
    return mid.rsplit("-", 1)[0]


CAB_DIMS = {"1x10": (44, 26, 40), "2x10": (60, 28, 44), "4x10": (60, 36, 62), "1x12": (52, 28, 48),
            "2x12": (70, 30, 52), "4x12": (76, 36, 76)}


def cab_spec(mid, ref, tags="", size=None):
    rnd = random.Random(mid)
    spec = amp_look(mid, ref, rnd, tags, kind="cab")
    size = size or cab_size(mid)
    spec.update(maker="ALIEN", size_name=size, dims=CAB_DIMS[size], caption=mid, px=900,
                alien_front=rnd.choice([f for f in FRONTS if f.startswith("perf")]), emblem=None)
    return spec


def specs(kind):
    ref = refs()
    tags = amp_styles()
    if kind == "heads":
        return {f"amp-{n}": head_spec(f"amp-{n}", ref, tags.get(f"amp-{n}", "")) for n in range(1, 79)}
    if kind == "cabs":
        out = {}
        for f in sorted(os.listdir(os.path.join(ROOT, "resources", "cabs"))):
            m = re.match(r"^(\dx1[02])-(\d+)\.webp$", f)
            if m:
                out[f[:-5]] = cab_spec(f[:-5], ref)
        return dict(sorted(out.items(), key=lambda kv: (cab_size(kv[0]), int(kv[0].rsplit("-", 1)[1]))))
    if kind == "stacks":
        out = {}
        for n in range(1, 35):
            mid = f"stack-{n}"
            rnd = random.Random(mid)
            h = head_spec(mid, ref, tags.get(mid, ""))
            h["px"] = 1100
            c = cab_spec(mid, ref, size=rnd.choice(["4x12"] * 4 + ["2x12"]))
            c["dims"] = (h["size"][0] + 2, 36, 76) if c["size_name"] == "4x12" else (h["size"][0] + 2, 30, 54)
            for key in ("tolex_tex", "tolex_tint", "corners", "piping", "perf_metal"):   # the cab matches its head
                c[key] = h[key]
            out[mid] = dict(head=h, cab=c, name=mid.upper(), code="", lamp=h["lamp"], style_tags=h["style_tags"],
                            ink=h["ink"], px=1100, caption=mid)
        return out
    if kind == "combos":
        out = {}
        for n in range(1, 13):
            mid = f"acombo-{n}"
            rnd = random.Random(mid)
            h = head_spec(mid, ref, rnd.choice(["clean crunch", "crunch highgain", "highgain extreme", "clean jazz"]))
            h["layout"] = "combo"
            h["size"] = rnd.choice([(56, 26, 46), (66, 27, 50), (70, 28, 54), (52, 25, 44)])
            h["speakers"] = 2 if h["size"][0] >= 62 else 1
            h["alien_front"] = rnd.choice([f for f in FRONTS if f.startswith("perf")])
            h["px"] = 1300
            if h["emblem"] in ("emblem-ribcage", "emblem-rings"):
                h["emblem"] = None
            out[mid] = h
        return out
    raise ValueError(kind)


def _find(scene, name):
    for ob in scene.objects:
        if ob.name.split(".")[0] == name:
            return ob
    return None


def alien_front(spec, tex, cache, x0, z0, x1, z1, back, speakers=None, tubes=False, emblem=True):
    """What fills a recess (x0..x1, z0..z1, its floor at y=back): a black baffle, speakers or valves on it, and in
    front the perforated metal or the cloth; the emblem on top"""
    w, h = x1 - x0, z1 - z0
    cx, cz = (x0 + x1) / 2, (z0 + z1) / 2
    black = ra.principled("baffle", (0.004, 0.004, 0.005), roughness=0.85)
    bpy.ops.mesh.primitive_plane_add(size=1, location=(cx, back - 0.02, cz), rotation=(math.pi / 2, 0, 0))
    ra.named("baffle", black).scale = (w, h, 1)
    kind, what = spec["alien_front"].split(":")
    front_y = back - 1.0 if kind == "perf" else back - 0.05
    if speakers:
        for k, (sx, sz, R) in enumerate(speakers):
            speaker(f"spk{k}", sx, back - 0.04, sz, R, tex, depth=0.75 if kind == "perf" else 0.04)
    elif tubes and kind == "perf":
        n = 4 if w < 64 else 6
        for k in range(n):
            tube(f"tube{k}", cx + (k - (n - 1) / 2) * min(6.0, w / (n + 1)), back - 0.45, cz, min(7.5, h * 0.7), 1.3)
    if kind == "perf":
        metal, tint = spec.get("perf_metal", ("blacksteel", "ffffff"))
        mat = perforated_material("front_perf", cache, what, tex, metal, tint, w, h)
    else:
        mat = ra.grille_material(tex[what], w, h, (0.75, 0.75, 0.78), 12.0)
    bpy.ops.mesh.primitive_plane_add(size=1, location=(cx, front_y, cz), rotation=(math.pi / 2, 0, 0))
    ra.named("front_sheet", mat).scale = (w, h, 1)
    if spec.get("neon_frame"):   # a lit line round the front, as many of the photos had
        inset = 0.35
        ra.poly_curve("front_neon", [[(x0 + inset, z0 + inset), (x1 - inset, z0 + inset), (x1 - inset, z1 - inset),
                                      (x0 + inset, z1 - inset)]], front_y - 0.15, neon_material("front_neon",
                                                                                                spec["neon"]),
                      bevel=0.1)
    if emblem and spec.get("emblem"):
        emblem_plate("emblem", spec["emblem"], spec["neon"], cx, front_y - 0.05, cz, w * 0.8, h * 0.9, plate=False)


def build_head(spec, tex, cache):
    """render_amp.build, made alien: no maker's badge, its grille cloth replaced by alien_front()"""
    scene, head = ra.build(dict(spec, brand=" "), tex, cache)
    for name in ("badge",):
        ob = _find(scene, name)
        if ob:
            bpy.data.objects.remove(ob)
    grille = _find(scene, "grille")
    xs = [(grille.matrix_world @ v.co) for v in grille.data.vertices]
    x0, x1 = min(p.x for p in xs), max(p.x for p in xs)
    z0, z1 = min(p.z for p in xs), max(p.z for p in xs)
    back = grille.location.y + 0.01
    bpy.data.objects.remove(grille)
    speakers = None
    if spec.get("layout") == "combo":
        n = spec.get("speakers", 1)
        R = min((z1 - z0) * 0.44, (x1 - x0) / (2 * n) * 0.86)
        speakers = [(x0 + (x1 - x0) * (k + 0.5) / n, (z0 + z1) / 2, R) for k in range(n)]
    alien_front(spec, tex, cache, x0, z0, x1, z1, back, speakers, spec.get("tubes", False),
                emblem=spec.get("layout") != "combo")
    return scene, head


SPEAKER_LAYOUT = {"1x10": (1, 1, 12.7), "2x10": (2, 1, 12.7), "4x10": (2, 2, 12.7), "1x12": (1, 1, 15.2),
                  "2x12": (2, 1, 15.2), "4x12": (2, 2, 15.2)}


def add_cab(spec, tex, cache, z0=0.0):
    """gear_amps.add_cab, made alien: speakers behind perforated metal, no maker's badge"""
    H = ga.add_cab(dict(spec, brand=" "), tex, cache, z0)
    scene = bpy.context.scene
    for ob in list(scene.objects):
        if ob.name.split(".")[0] in ("cab_badge", "cab_piping"):
            bpy.data.objects.remove(ob)
    grille = None
    for ob in scene.objects:
        if ob.name.split(".")[0] == "cab_grille":
            grille = ob
    W = grille.scale.x
    Hh = grille.scale.y
    cx, cz = grille.location.x, grille.location.z
    back = grille.location.y + 0.01
    bpy.data.objects.remove(grille)
    cols, rows, R = SPEAKER_LAYOUT[spec["size_name"]]
    R = min(R, W / cols * 0.46, Hh / rows * 0.46)
    spk = [(cx + (i - (cols - 1) / 2) * W / cols, cz + (j - (rows - 1) / 2) * Hh / rows, R)
           for i in range(cols) for j in range(rows)]
    alien_front(spec, tex, cache, cx - W / 2, cz - Hh / 2, cx + W / 2, cz + Hh / 2, back, spk, emblem=False)
    return H


def build_cab_scene(spec, tex, cache):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    add_cab(spec, tex, cache)
    return bpy.context.scene, None


def build_stack(sspec, tex, cache):
    hspec = dict(sspec["head"])
    cspec = dict(sspec["cab"])
    scene, head = build_head(hspec, tex, cache)
    lift = cspec["dims"][2] + 0.95
    for ob in list(scene.objects):
        if ob.parent is None:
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


def build(kind, spec, tex, cache):
    if kind in ("heads", "combos"):
        return build_head(spec, tex, cache)
    if kind == "stacks":
        return build_stack(spec, tex, cache)
    raise ValueError(kind)
