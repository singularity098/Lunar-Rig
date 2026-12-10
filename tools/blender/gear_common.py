# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""What the lineup's builders share (gear_pedals.py, gear_amps.py): every texture in tools/blender/textures/ made
seamless, the invented makers' fonts, and materials for finishes and coverings. Builds on render_amp.py's helpers."""
import os

import bpy
import numpy as np

import render_amp as ra

HERE = ra.HERE
FONTS = os.path.join(HERE, "fonts")

# textures mapped once across a panel (not tiled)
METALS = ("brushed", "brushed-aluminium", "brushed-black", "brushed-steel", "brushed-dark-vertical", "brushed-red",
          "brushed-iridescent", "anodized-black", "anodized-red", "anodized-gold", "swirl-steel", "engine-turned")


def prepare_textures(cache):
    """Every texture, seamless, by name (and render_amp.py's tolex, grille and metal), with each one's mean brightness
    (linear) in tex["mean:<name>"]"""
    from PIL import Image
    tex = ra.prepare_textures(cache)
    for f in sorted(os.listdir(ra.TEXTURES)):
        name, ext = os.path.splitext(f)
        if ext not in (".webp", ".png"):
            continue
        dst = os.path.join(cache, f"t-{name}.png")
        if not os.path.exists(dst):
            src = os.path.join(ra.TEXTURES, f)
            if name.startswith("grille"):
                px, py = ra.weave_period(src)
                ra.seamless(src, dst, (px, py) if px and py else None)
            else:
                ra.seamless(src, dst)
        tex.setdefault(name, dst)
        if name in ("tolex", "grille"):
            continue
        tex[name] = dst
    for name in list(tex):
        if name.startswith("mean:"):
            continue
        a = np.asarray(Image.open(tex[name]).convert("L")).astype(np.float32) / 255.0
        tex["mean:" + name] = float(np.mean(np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)))
    return tex


def font(cache, name):
    """A badge font (tools/blender/fonts/), or Jost at a weight ("jost-700")"""
    if name.startswith("jost-"):
        return ra.jost(cache, int(name[5:]))
    return bpy.data.fonts.load(os.path.join(FONTS, name), check_existing=True)


def _box_coords(m, tile):
    nt = m.node_tree
    coord = nt.nodes.new("ShaderNodeTexCoord")
    mapping = nt.nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (1 / tile, 1 / tile, 1 / tile)
    nt.links.new(coord.outputs["Object"], mapping.inputs["Vector"])
    return mapping


# finish -> (texture, tintable, metallic, roughness, coat, tile cm, bump)
FINISHES = {
    "gloss": (None, True, 0.0, 0.28, 0.85, 0, 0),
    "satin": (None, True, 0.0, 0.45, 0.35, 0, 0),
    "matte": (None, True, 0.0, 0.7, 0.0, 0, 0),
    "metallic": (None, True, 0.65, 0.32, 0.6, 0, 0),
    "hammertone": ("pedal-hammertone", True, 0.55, 0.38, 0.4, 7.0, 0.5),
    "hammergray": ("pedal-hammertone-gray", True, 0.55, 0.38, 0.4, 7.0, 0.5),
    "sparkle": ("pedal-flake-black", True, 0.7, 0.3, 0.8, 5.0, 0.15),
    "flake": ("pedal-sparkle", True, 0.75, 0.3, 0.8, 4.0, 0.1),
    "wrinkle": ("pedal-wrinkle", True, 0.0, 0.62, 0.0, 5.0, 0.9),
    "powder": ("pedal-powder", True, 0.0, 0.52, 0.1, 5.0, 0.3),
    "stone": ("black-stone", False, 0.0, 0.5, 0.3, 10.0, 0.3),
    "raw": ("pedal-raw-aluminium", False, 1.0, 0.42, 0.0, 9.0, 0.1),
    "brushed": ("brushed-aluminium", False, 1.0, 0.3, 0.0, 14.0, 0.05),
    "brushedred": ("brushed-red", False, 0.9, 0.3, 0.3, 14.0, 0.05),
    "engine": ("engine-turned", False, 1.0, 0.28, 0.0, 9.0, 0.15),
    "swirl": ("swirl-steel", False, 1.0, 0.3, 0.0, 12.0, 0.05),
    "anodblack": ("anodized-black", False, 0.9, 0.35, 0.0, 14.0, 0.03),
    "anodred": ("anodized-red", False, 0.9, 0.32, 0.0, 14.0, 0.03),
    "anodgold": ("anodized-gold", False, 1.0, 0.3, 0.0, 14.0, 0.03),
    "iridescent": ("brushed-iridescent", False, 1.0, 0.25, 0.3, 14.0, 0.03),
    "rust": ("relic-rust", False, 0.3, 0.7, 0.0, 12.0, 0.4),
    "bronze": ("relic-bronze", False, 0.7, 0.5, 0.0, 12.0, 0.4),
    "plate": ("diamond-plate", False, 1.0, 0.25, 0.0, 10.0, 1.0),
    "walnut": ("wood-walnut", False, 0.0, 0.35, 0.7, 14.0, 0.05),
    "tweed": ("tweed", False, 0.0, 0.5, 0.4, 10.0, 0.4),
    "tolexbrown": ("tolex-brown", False, 0.0, 0.5, 0.1, 8.0, 0.5),
    "croc": ("tolex-croc-black", False, 0.0, 0.45, 0.2, 10.0, 0.8),
    "chrome": (None, True, 1.0, 0.08, 0.0, 0, 0),
    "plastic": ("pedal-powder", True, 0.0, 0.6, 0.0, 3.0, 0.15),
    # the metal finishes as anodized aluminium in any colour: the photo's grain around the paint's colour, for the
    # pedals' recolourable layers (owner, 2026-12-10: pedal colour schemes)
    "brushed_t": ("brushed-aluminium", True, 1.0, 0.3, 0.0, 14.0, 0.05),
    "raw_t": ("pedal-raw-aluminium", True, 1.0, 0.42, 0.0, 9.0, 0.1),
    "engine_t": ("engine-turned", True, 1.0, 0.28, 0.0, 9.0, 0.15),
    "swirl_t": ("swirl-steel", True, 1.0, 0.3, 0.0, 12.0, 0.05),
    "plate_t": ("diamond-plate", True, 1.0, 0.25, 0.0, 10.0, 1.0),
}

# What a finish that keeps its own colour (a photo: raw metal, wood, covering, relic) becomes in a pedal's recolourable
# layers, where any paint colour goes on it; the tintable ones stay as they are
TINTABLE_FINISH = {
    "stone": "powder", "raw": "raw_t", "brushed": "brushed_t", "brushedred": "brushed_t", "engine": "engine_t",
    "swirl": "swirl_t", "anodblack": "brushed_t", "anodred": "brushed_t", "anodgold": "brushed_t",
    "iridescent": "brushed_t", "rust": "hammertone", "bronze": "hammertone", "plate": "plate_t", "walnut": "gloss",
    "tweed": "satin", "tolexbrown": "satin", "croc": "satin",
}


def tintable_finish(finish):
    """The finish a pedal's recolourable layers are rendered in (TINTABLE_FINISH), and whether it's its own"""
    return TINTABLE_FINISH.get(finish, finish), finish not in TINTABLE_FINISH


def finish_material(name, color_hex, finish, tex, brightness=1.0):
    """A pedal's (or panel's) surface: a paint in colour_hex with the finish's texture (box-projected, its grain
    normalised so the paint keeps its colour), or a photo in its own colour (raw aluminium, wood, rust), which
    colour_hex then only tints when it isn't white"""
    path, tintable, metallic, rough, coat, tile, bump = FINISHES[finish]
    color = ra.hex_rgb(color_hex) if color_hex else (1, 1, 1)
    m = ra.principled(name, color, metallic=metallic, roughness=rough, coat=coat)
    if path is None:
        return m
    nt = m.node_tree
    b = ra.bsdf(m)
    mapping = _box_coords(m, tile)
    t = ra.image_node(m, tex[path])
    t.projection = "BOX"
    t.projection_blend = 0.3
    nt.links.new(mapping.outputs["Vector"], t.inputs["Vector"])
    mean = max(tex["mean:" + path], 1e-4)
    mul = nt.nodes.new("ShaderNodeMix")
    mul.data_type = "RGBA"
    mul.blend_type = "MULTIPLY"
    mul.inputs["Factor"].default_value = 1.0
    nt.links.new(t.outputs["Color"], mul.inputs["A"])
    if tintable:  # the grain around the paint's colour
        k = brightness / mean
        mul.inputs["B"].default_value = (color[0] * k, color[1] * k, color[2] * k, 1)
    else:
        mul.inputs["B"].default_value = (color[0] * brightness, color[1] * brightness, color[2] * brightness, 1)
    nt.links.new(mul.outputs["Result"], b.inputs["Base Color"])
    if bump:
        bw = nt.nodes.new("ShaderNodeRGBToBW")
        nt.links.new(t.outputs["Color"], bw.inputs["Color"])
        ra.bump_from(m, bw.outputs["Val"], bump, 0.03)
    return m


def plain(name, color_hex, roughness=0.45, metallic=0.0, coat=0.0):
    return ra.principled(name, ra.hex_rgb(color_hex), metallic=metallic, roughness=roughness, coat=coat)


def luminance(h):
    r, g, b = ra.hex_rgb(h)
    return 0.2126 * r + 0.7152 * g + 0.0722 * b
