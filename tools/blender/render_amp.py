# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Renders a guitar amp head in Blender, modelled on how real gear looks (owner, 2026-12-08: the alien look is gone),
on a transparent background, lit like a studio product shot.

    python3 tools/blender/render_amp.py [--style modern] [--view three-quarter|front] [--out DIR] [--samples N]
                                        [--preview] [--tolex FILE] [--grille FILE]

Runs with Blender's Python module (pip install bpy; 5.x). Everything is procedural; --tolex and --grille take
seamless square texture photos (e.g. from Krea-2) in place of the procedural tolex grain and grille weave.
Units: 1 Blender unit = 1 cm. The head stands on the floor (z = 0), front facing -y.
"""
import argparse
import math
import os
import sys

import bpy
import numpy as np
from mathutils import Vector

# ---- the head's dimensions (cm): a 1x12-class head, ~60 x 25 x 24 -----------------------------------------------
W, D, H = 60.0, 24.0, 25.0
EDGE = 1.4            # radius of the cabinet's rounded edges
FRAME = 2.4           # tolex border around the front recess
RECESS = 1.6          # how deep the front baffle sits
PANEL_H = 8.2         # height of the control panel at the bottom of the recess
FRONT = -D / 2


def hex_rgb(h):
    """sRGB hex -> linear RGB"""
    c = [int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return tuple(v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in c)


# ---- materials -----------------------------------------------------------------------------------------------------


def principled(name, color, metallic=0.0, roughness=0.5, coat=0.0, aniso=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Metallic"].default_value = metallic
    b.inputs["Roughness"].default_value = roughness
    if coat:
        b.inputs["Coat Weight"].default_value = coat
        b.inputs["Coat Roughness"].default_value = 0.15
    if aniso:
        b.inputs["Anisotropic"].default_value = aniso
    return m


def bump_from(m, height_socket, strength, distance=0.02):
    nt = m.node_tree
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = strength
    bump.inputs["Distance"].default_value = distance
    nt.links.new(height_socket, bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], nt.nodes["Principled BSDF"].inputs["Normal"])
    return bump


def tolex_material(image_path=None):
    """Black vinyl with a fine pebbled grain (Bronco/levant style), satin sheen"""
    m = principled("tolex", hex_rgb("0d0d0e"), roughness=0.55, coat=0.08)
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    coord = nt.nodes.new("ShaderNodeTexCoord")
    if image_path:
        tex = nt.nodes.new("ShaderNodeTexImage")
        tex.image = bpy.data.images.load(image_path)
        tex.projection = "BOX"
        tex.projection_blend = 0.3
        mapping = nt.nodes.new("ShaderNodeMapping")
        mapping.inputs["Scale"].default_value = (1 / 12, 1 / 12, 1 / 12)  # one tile per 12 cm
        nt.links.new(coord.outputs["Object"], mapping.inputs["Vector"])
        nt.links.new(mapping.outputs["Vector"], tex.inputs["Vector"])
        nt.links.new(tex.outputs["Color"], b.inputs["Base Color"])
        bw = nt.nodes.new("ShaderNodeRGBToBW")
        nt.links.new(tex.outputs["Color"], bw.inputs["Color"])
        bump_from(m, bw.outputs["Val"], 0.5, 0.03)
        return m
    vor = nt.nodes.new("ShaderNodeTexVoronoi")
    vor.feature = "SMOOTH_F1"
    vor.inputs["Scale"].default_value = 9.0   # grains about 1 mm across
    vor.inputs["Randomness"].default_value = 1.0
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 1.2
    noise.inputs["Detail"].default_value = 4
    nt.links.new(coord.outputs["Object"], vor.inputs["Vector"])
    nt.links.new(coord.outputs["Object"], noise.inputs["Vector"])
    mix = nt.nodes.new("ShaderNodeMath")
    mix.operation = "MULTIPLY_ADD"
    mix.inputs[1].default_value = 0.25
    nt.links.new(noise.outputs["Fac"], mix.inputs[0])
    nt.links.new(vor.outputs["Distance"], mix.inputs[2])
    bump_from(m, mix.outputs[0], 0.45, 0.02)
    # roughness varies a little with the grain: the tops of the pebbles catch the light
    rng = nt.nodes.new("ShaderNodeMapRange")
    rng.inputs["To Min"].default_value = 0.42
    rng.inputs["To Max"].default_value = 0.68
    nt.links.new(vor.outputs["Distance"], rng.inputs["Value"])
    nt.links.new(rng.outputs["Result"], b.inputs["Roughness"])
    return m


def weave_image(size=512, pairs=16):
    """A tileable basket weave: dark threads with a faint lighter fleck, as a colour image and a height image"""
    y, x = np.mgrid[0:size, 0:size] / size * pairs
    fx, fy = x % 1.0, y % 1.0
    over = ((np.floor(x) + np.floor(y)) % 2 == 0)
    # each cell shows the warp (vertical threads) or the weft, rounded across the thread
    warp = np.sin(np.pi * ((x * 3) % 1.0)) ** 0.7   # three threads per cell
    weft = np.sin(np.pi * ((y * 3) % 1.0)) ** 0.7
    along_w = np.sin(np.pi * fy) ** 0.35             # threads dip where they go under
    along_f = np.sin(np.pi * fx) ** 0.35
    height = np.where(over, warp * along_w, weft * along_f)
    rng = np.random.default_rng(7)
    fleck = np.where(over, rng.random(int(pairs * 3))[np.floor(x * 3).astype(int) % int(pairs * 3)],
                     rng.random(int(pairs * 3))[np.floor(y * 3).astype(int) % int(pairs * 3)])
    base = 0.012 + 0.028 * height + np.where(fleck > 0.82, 0.05 * height, 0.0)
    rgba = np.zeros((size, size, 4), np.float32)
    rgba[..., 0] = base
    rgba[..., 1] = base
    rgba[..., 2] = base * 1.06
    rgba[..., 3] = 1
    col = bpy.data.images.new("weave_col", size, size, float_buffer=True)
    col.pixels.foreach_set(rgba.ravel())
    h = np.zeros_like(rgba)
    h[..., 0] = h[..., 1] = h[..., 2] = height
    h[..., 3] = 1
    hi = bpy.data.images.new("weave_h", size, size, float_buffer=True)
    hi.colorspace_settings.name = "Non-Color"
    hi.pixels.foreach_set(h.ravel())
    return col, hi


def grille_material(width, height, image_path=None):
    m = principled("grille", (0.02, 0.02, 0.02), roughness=0.85)
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Sheen Weight"].default_value = 0.6
    b.inputs["Sheen Roughness"].default_value = 0.4
    uv = nt.nodes.new("ShaderNodeTexCoord")
    mapping = nt.nodes.new("ShaderNodeMapping")
    tile = 3.0  # cm per tile
    mapping.inputs["Scale"].default_value = (width / tile, height / tile, 1)
    nt.links.new(uv.outputs["UV"], mapping.inputs["Vector"])
    col = nt.nodes.new("ShaderNodeTexImage")
    col.interpolation = "Cubic"
    if image_path:
        col.image = bpy.data.images.load(image_path)
        nt.links.new(mapping.outputs["Vector"], col.inputs["Vector"])
        nt.links.new(col.outputs["Color"], b.inputs["Base Color"])
        bw = nt.nodes.new("ShaderNodeRGBToBW")
        nt.links.new(col.outputs["Color"], bw.inputs["Color"])
        bump_from(m, bw.outputs["Val"], 0.6, 0.03)
        return m
    ci, hi = weave_image()
    col.image = ci
    ht = nt.nodes.new("ShaderNodeTexImage")
    ht.image = hi
    ht.interpolation = "Cubic"
    nt.links.new(mapping.outputs["Vector"], col.inputs["Vector"])
    nt.links.new(mapping.outputs["Vector"], ht.inputs["Vector"])
    nt.links.new(col.outputs["Color"], b.inputs["Base Color"])
    bump_from(m, ht.outputs["Color"], 0.7, 0.04)
    return m


def brushed_material(name, color, roughness=0.3):
    """Brushed metal: noise stretched along x into the roughness and a faint bump"""
    m = principled(name, color, metallic=1.0, roughness=roughness)
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    coord = nt.nodes.new("ShaderNodeTexCoord")
    mapping = nt.nodes.new("ShaderNodeMapping")
    mapping.inputs["Scale"].default_value = (0.5, 60, 60)
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 3.0
    noise.inputs["Detail"].default_value = 12
    nt.links.new(coord.outputs["Object"], mapping.inputs["Vector"])
    nt.links.new(mapping.outputs["Vector"], noise.inputs["Vector"])
    rng = nt.nodes.new("ShaderNodeMapRange")
    rng.inputs["To Min"].default_value = roughness * 0.7
    rng.inputs["To Max"].default_value = roughness * 1.3
    nt.links.new(noise.outputs["Fac"], rng.inputs["Value"])
    nt.links.new(rng.outputs["Result"], b.inputs["Roughness"])
    bump_from(m, noise.outputs["Fac"], 0.08, 0.005)
    return m


def emission_material(name, color, strength):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Emission Color"].default_value = (*color, 1)
    b.inputs["Emission Strength"].default_value = strength
    b.inputs["Roughness"].default_value = 0.1
    b.inputs["Transmission Weight"].default_value = 0.6
    return m


# ---- geometry helpers ---------------------------------------------------------------------------------------------


def obj(name, mat=None):
    ob = bpy.context.object
    ob.name = name
    if mat:
        ob.data.materials.append(mat)
    return ob


def rounded_box(name, size, loc, radius, mat=None, segments=6):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    ob = obj(name, mat)
    ob.scale = size
    bpy.ops.object.transform_apply(scale=True)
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


def cylinder_y(name, r, depth, x, y, z, mat, verts=64, bevel=0.0):
    """A cylinder whose axis points out of the front (-y); y is its back face"""
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=depth, vertices=verts,
                                        location=(x, y - depth / 2, z), rotation=(math.pi / 2, 0, 0))
    ob = obj(name, mat)
    if bevel:
        mod = ob.modifiers.new("bevel", "BEVEL")
        mod.width = bevel
        mod.segments = 3
        mod.limit_method = "ANGLE"
    bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
    return ob


def knurled_skirt(name, r, depth, x, y, z, mat, ridges=36):
    """The knob's grip: a cylinder whose rim alternates between two radii"""
    n = ridges * 2
    bpy.ops.mesh.primitive_cylinder_add(radius=r, depth=depth, vertices=n,
                                        location=(x, y - depth / 2, z), rotation=(math.pi / 2, 0, 0))
    ob = obj(name, mat)
    me = ob.data
    for v in me.vertices:
        a = math.atan2(v.co.y, v.co.x)
        k = round(a / (2 * math.pi / n))
        if k % 2:
            rr = math.hypot(v.co.x, v.co.y)
            if rr > 1e-6:
                v.co.x *= 0.93
                v.co.y *= 0.93
    mod = ob.modifiers.new("bevel", "BEVEL")
    mod.width = 0.05
    mod.segments = 2
    mod.limit_method = "ANGLE"
    mod.angle_limit = math.radians(60)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(25))
    return ob


# ---- styles ------------------------------------------------------------------------------------------------------

STYLES = {
    # A modern British high-gain head: black tolex, a black woven grille edged in silver piping, black corners,
    # a satin black control panel along the bottom with black knurled knobs topped by bright metal caps.
    "modern": {
        "piping": "c9c9c9",
        "panel": "121214",
        "panel_metallic": 0.35,
        "cap": "d8d8da",
        "pointer": "f2f2f2",
        "lamp": "ff2a1a",
        "knobs": [0.55, 0.62, 0.48, 0.7, 0.5, 0.66, 0.4, 0.58],   # where each knob points, 0..1 of its 300° travel
    },
}


def build(style, tolex_path, grille_path):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene

    tolex = tolex_material(tolex_path)
    corner_mat = principled("corners", hex_rgb("0a0a0a"), roughness=0.32, coat=0.2)
    chrome = principled("chrome", (0.9, 0.9, 0.92), metallic=1.0, roughness=0.08)
    piping = principled("piping", hex_rgb(style["piping"]), metallic=0.8, roughness=0.3)
    panel = brushed_material("panel", hex_rgb(style["panel"]), 0.38)
    panel.node_tree.nodes["Principled BSDF"].inputs["Metallic"].default_value = style["panel_metallic"]
    knob_mat = principled("knob", hex_rgb("0c0c0c"), roughness=0.38)
    cap_mat = brushed_material("cap", hex_rgb(style["cap"]), 0.16)
    pointer_mat = principled("pointer", hex_rgb(style["pointer"]), roughness=0.4)
    jack_hole = principled("hole", (0.002, 0.002, 0.002), roughness=0.9)
    strap = principled("strap", hex_rgb("101010"), roughness=0.5, coat=0.15)

    # cabinet with a recess cut into its front
    cab = rounded_box("cabinet", (W, D, H), (0, 0, H / 2), EDGE, tolex, segments=8)
    rw, rh = W - 2 * FRAME, H - 2 * FRAME
    cutter = rounded_box("cutter", (rw, RECESS * 2, rh), (0, FRONT, H / 2), 0.0)
    cutter.modifiers.clear()
    boo = cab.modifiers.new("recess", "BOOLEAN")
    boo.object = cutter
    boo.operation = "DIFFERENCE"
    boo.solver = "EXACT"
    apply_mods(cab)
    bpy.data.objects.remove(cutter)
    lip = cab.modifiers.new("lip", "BEVEL")  # soften the recess's lip, where the tolex wraps in
    lip.width = 0.35
    lip.segments = 4
    lip.limit_method = "ANGLE"
    lip.angle_limit = math.radians(50)
    lip.harden_normals = True
    cab.data.polygons.foreach_set("use_smooth", [True] * len(cab.data.polygons))
    tolex_uv = cab.modifiers.new("wn", "WEIGHTED_NORMAL")

    back = FRONT + RECESS  # the baffle's face
    # grille: the upper part of the recess
    gz0, gz1 = FRAME + PANEL_H, H - FRAME
    gw, gh = rw, gz1 - gz0
    bpy.ops.mesh.primitive_plane_add(size=1, location=(0, back - 0.01, (gz0 + gz1) / 2), rotation=(math.pi / 2, 0, 0))
    grille = obj("grille", grille_material(gw, gh, grille_path))
    grille.scale = (gw, gh, 1)
    # piping around the grille
    inset = 0.25
    pts = [(-gw / 2 + inset, gz0 + inset), (gw / 2 - inset, gz0 + inset), (gw / 2 - inset, gz1 - inset),
           (-gw / 2 + inset, gz1 - inset)]
    cu = bpy.data.curves.new("piping", "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = 0.22
    cu.bevel_resolution = 4
    sp = cu.splines.new("POLY")
    sp.points.add(len(pts) - 1)
    for p, (x, z) in zip(sp.points, pts):
        p.co = (x, back - 0.2, z, 1)
    sp.use_cyclic_u = True
    pob = bpy.data.objects.new("piping", cu)
    bpy.context.collection.objects.link(pob)
    cu.materials.append(piping)

    # control panel: a plate along the bottom of the recess, a little proud of the baffle
    pz0, pz1 = FRAME, FRAME + PANEL_H
    plate_t = 0.35
    rounded_box("panel", (rw - 0.4, plate_t, PANEL_H - 0.5), (0, back - plate_t / 2, (pz0 + pz1) / 2), 0.08, panel, 2)
    face = back - plate_t
    # a thin divider between the panel and the grille
    rounded_box("divider", (rw, 0.5, 0.35), (0, back - 0.25, pz1 + 0.05), 0.1, piping, 2)

    zc = (pz0 + pz1) / 2 + 0.2
    # left: input jack and two mini toggles (channel, boost)
    x = -rw / 2 + 3.2
    cylinder_y("jack_nut", 0.85, 0.45, x, face, zc, chrome, verts=6, bevel=0.06)
    cylinder_y("jack_ring", 0.62, 0.7, x, face, zc, chrome, bevel=0.05)
    cylinder_y("jack_hole", 0.33, 0.71, x, face - 0.005, zc, jack_hole)
    for i, xx in enumerate((x + 3.3, x + 6.0)):
        cylinder_y(f"tog_nut{i}", 0.5, 0.35, xx, face, zc, chrome, verts=6, bevel=0.04)
        cylinder_y(f"tog_ring{i}", 0.32, 0.55, xx, face, zc, chrome)
        bpy.ops.mesh.primitive_cylinder_add(radius=0.13, depth=1.6, location=(xx, face - 1.2, zc + 0.35),
                                            rotation=(math.pi / 2 - 0.45 * (1 if i == 0 else -1), 0, 0))
        obj(f"tog_bat{i}", chrome)
        bpy.ops.object.shade_smooth()
    # knobs
    knobs = style["knobs"]
    kx0, kx1 = x + 9.6, rw / 2 - 10.8
    for i, v in enumerate(knobs):
        kx = kx0 + (kx1 - kx0) * i / (len(knobs) - 1)
        knurled_skirt(f"knob{i}", 1.35, 1.7, kx, face, zc, knob_mat)
        cylinder_y(f"knob_top{i}", 1.2, 1.95, kx, face, zc, knob_mat, bevel=0.15)
        cylinder_y(f"cap{i}", 1.0, 2.15, kx, face, zc, cap_mat, bevel=0.08)
        a = math.radians(-150 + 300 * v)  # 0 = straight up, clockwise
        bpy.ops.mesh.primitive_cube_add(size=1, location=(0, 0, 0))
        pt = obj(f"pointer{i}", pointer_mat)
        pt.scale = (0.12, 0.05, 0.7)
        pt.rotation_euler = (0, a, 0)
        pt.location = (kx + 0.55 * math.sin(a), face - 2.16, zc + 0.55 * math.cos(a))
        # tick dots around the knob, printed on the panel
        for t in range(11):
            ta = math.radians(-150 + 30 * t)
            r = 1.75
            cylinder_y(f"tick{i}_{t}", 0.05, 0.02, kx + r * math.sin(ta), face, zc + r * math.cos(ta), pointer_mat,
                       verts=12)
    # right: jewel lamp and power and standby switches
    xr = rw / 2 - 2.6
    cylinder_y("lamp_bezel", 0.85, 0.5, xr - 4.4, face, zc, chrome, bevel=0.1)
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.62, location=(xr - 4.4, face - 0.45, zc), segments=24,
                                         ring_count=12)
    lamp = obj("lamp", emission_material("lamp", hex_rgb(style["lamp"]), 6.0))
    lamp.scale = (1, 0.7, 1)
    bpy.ops.object.shade_smooth()
    for i, xx in enumerate((xr - 2.0, xr)):
        rounded_box(f"rocker_bezel{i}", (1.3, 0.3, 2.0), (xx, face - 0.15, zc), 0.12, chrome, 2)
        rb = rounded_box(f"rocker{i}", (0.95, 0.6, 1.6), (xx, face - 0.35, zc), 0.12, knob_mat, 3)
        rb.rotation_euler = (0.22, 0, 0)

    # corners: rounded black caps over all eight corners
    for sx in (-1, 1):
        for sy in (-1, 1):
            for sz in (0, 1):
                c = rounded_box("corner", (5.0, 5.0, 5.0),
                                (sx * (W / 2 - 1.9), sy * (D / 2 - 1.9), 1.9 if sz == 0 else H - 1.9), 1.9, corner_mat,
                                6)
    # handle: a strap on top with metal end caps
    bpy.ops.mesh.primitive_cube_add(size=1, location=(0, 0, 0))
    hd = obj("handle", strap)
    hd.scale = (20, 3.4, 0.9)
    bpy.ops.object.transform_apply(scale=True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.subdivide(number_cuts=24)
    bpy.ops.object.mode_set(mode="OBJECT")
    for v in hd.data.vertices:  # arch it: up in the middle, down at the ends
        t = v.co.x / 10
        v.co.z += 2.3 * (1 - t * t)
    bev = hd.modifiers.new("bevel", "BEVEL")
    bev.width = 0.4
    bev.segments = 4
    bev.limit_method = "ANGLE"
    hd.location = (0, 0, H + 0.2)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(40))
    for sx in (-1, 1):
        rounded_box("handle_cap", (3.2, 4.4, 1.4), (sx * 11.0, 0, H + 0.6), 0.5, chrome, 4)
    # feet
    for sx in (-1, 1):
        for sy in (-1, 1):
            cylinder_y("foot", 1.4, 1.0, sx * (W / 2 - 5), sy * (D / 2 - 4), 0, corner_mat)
    return scene


def lights_and_camera(scene, view):
    def area(name, energy, loc, size, color=(1, 1, 1), shape="RECTANGLE", size_y=None):
        data = bpy.data.lights.new(name, "AREA")
        data.energy = energy
        data.color = color
        data.shape = shape
        data.size = size
        data.size_y = size_y or size
        ob = bpy.data.objects.new(name, data)
        ob.location = loc
        bpy.context.collection.objects.link(ob)
        ob.rotation_euler = (Vector((0, 0, H * 0.45)) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
        return ob

    # studio: a big soft key from above-left front, a fill from the right, a strip light behind for the edges
    area("key", 380000, (-70, -90, 110), 90, shape="RECTANGLE", size_y=60)
    area("fill", 110000, (110, -70, 30), 70, color=(0.95, 0.97, 1.0))
    area("top", 120000, (0, 10, 130), 100, size_y=40)
    area("rim_l", 70000, (-90, 70, 40), 20, shape="RECTANGLE", size_y=80)
    area("rim_r", 70000, (90, 70, 40), 20, shape="RECTANGLE", size_y=80)

    world = bpy.data.worlds.new("studio")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.16, 0.16, 0.17, 1)
    bg.inputs["Strength"].default_value = 1.0

    cam = bpy.data.cameras.new("cam")
    cam.lens = 85
    cam.sensor_width = 36
    ob = bpy.data.objects.new("cam", cam)
    bpy.context.collection.objects.link(ob)
    scene.camera = ob
    if view == "front":
        loc, target = Vector((0, -200, 22)), Vector((0, 0, H * 0.5 + 1.5))
    else:
        loc, target = Vector((-92, -165, 62)), Vector((0, 0, H * 0.5 + 1))
    ob.location = loc
    ob.rotation_euler = (target - loc).to_track_quat("-Z", "Y").to_euler()
    return ob


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument("--style", default="modern", choices=sorted(STYLES))
    ap.add_argument("--view", default="three-quarter", choices=["three-quarter", "front"])
    ap.add_argument("--out", default=".")
    ap.add_argument("--samples", type=int, default=256)
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--tolex")
    ap.add_argument("--grille")
    args = ap.parse_args(argv)

    scene = build(STYLES[args.style], args.tolex, args.grille)
    lights_and_camera(scene, args.view)
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 32 if args.preview else args.samples
    scene.cycles.use_denoising = True
    scene.render.film_transparent = True
    scene.render.resolution_x, scene.render.resolution_y = (1000, 640) if args.preview else (2000, 1280)
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "16"
    os.makedirs(args.out, exist_ok=True)
    path = os.path.join(os.path.abspath(args.out), f"amp-{args.style}-{args.view}.png")
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    print(path)


if __name__ == "__main__":
    main()
