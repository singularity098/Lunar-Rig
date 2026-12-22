# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Amps and cabinets modelled part by part (owner, 2026-12-22: a head, a combo, a cabinet and a half stack redrawn), to
replace the ones gear_amps.py builds from boxes and photos:

    python3 tools/blender/gear_studio.py [head combo cab stack] [--out DIR] [--samples N] [--preview]

    head   Monarch Plexi 100           combo  Ventura Silverface, 2x12
    cab    Monarch 4x12, slanted       stack  Ironclad Dual Tyrant on a 4x12

What differs from render_amp.py's: the coverings, cloths and brushed metal are generated here (exact repeats, so no
seams) rather than photos; the cloth is stretched over its own baffle and lets the speakers behind it show faintly (black cloth; the bright ones hide them);
corners are stamped caps with their screws, cut to the front's opening; knobs are turned and fluted, jacks, toggles
and the jewel lamp modelled; and the camera is a view camera: raised, but its image plane parallel to the front, so the
top and the handle show while knobs stay round and their pointers turn in the image plane, as the plugin needs.

The passes and the files written are render_amp.py's (the head with its knobs' pointers left out, the pointer, the lit
patch, the face's JSON). Nothing is installed into resources/ yet: --out only. Units: cm, the front facing -y.
"""
import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Vector  # noqa: E402

import gear_common as gc  # noqa: E402
import render_amp as ra  # noqa: E402

hx = ra.hex_rgb
TAU = 2 * math.pi


# ---- generated textures ---------------------------------------------------------------------------------------------


def save_png(path, a):
    from PIL import Image
    Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)).save(path)


def periodic_noise(n, lo, hi, seed, stretch=(1.0, 1.0)):
    """Band-passed noise that tiles, 0..1: features between lo and hi cycles a tile; stretch squeezes x, y"""
    rng = np.random.default_rng(seed)
    f = np.fft.fft2(rng.standard_normal((n, n)))
    k = np.fft.fftfreq(n) * n
    r = np.hypot(k[None, :] * stretch[0], k[:, None] * stretch[1])
    f *= (r >= lo) * np.exp(-(r / hi) ** 2)
    a = np.real(np.fft.ifft2(f))
    a = (a - a.mean()) / a.std()
    return np.clip(a / 5 + 0.5, 0, 1)


def levant(n=1536, cells=46, seed=3):
    """A pebbled vinyl's height: irregular grains (a tiling Voronoi's F2 - F1) with creases between, fine pores on top"""
    rng = np.random.default_rng(seed)
    gx, gy = np.meshgrid(np.arange(cells), np.arange(cells))
    pts = np.stack([(gx + 0.5 + rng.uniform(-0.48, 0.48, gx.shape)) / cells,
                    (gy + 0.5 + rng.uniform(-0.48, 0.48, gx.shape)) / cells], -1)
    yy, xx = np.meshgrid((np.arange(n) + 0.5) / n, (np.arange(n) + 0.5) / n, indexing="ij")
    wob = (periodic_noise(n, 1, 60, seed + 1) - 0.5) * 0.012
    xx, yy = xx + wob, yy + np.roll(wob, n // 3, 0)
    ci, cj = np.floor(yy * cells).astype(int), np.floor(xx * cells).astype(int)
    f1, f2 = np.full((n, n), 9.0), np.full((n, n), 9.0)
    for di in range(-2, 3):
        for dj in range(-2, 3):
            i, j = ci + di, cj + dj
            p = pts[i % cells, j % cells]
            px, py = p[..., 0] + np.floor(j / cells), p[..., 1] + np.floor(i / cells)
            d = np.hypot((px - xx) * cells, (py - yy) * cells * 0.8)
            f2 = np.where(d < f1, f1, np.minimum(f2, d))
            f1 = np.minimum(f1, d)
    h = np.clip((f2 - f1) / 0.55, 0, 1)
    h = h * h * (3 - 2 * h)
    return np.clip(0.88 * h + 0.24 * (periodic_noise(n, 60, 260, seed + 2) - 0.5), 0, 1)


def weave(warp, weft, basket=1, px=16, flecks=0.0, seed=5, jitter=0.12, dyed=None):
    """A cloth from its threads' colours (linear RGB, one row a thread): over-under in `basket`-wide groups, each thread
    round. Returns the colour, the height, and how open it is (the holes between threads)"""
    rng = np.random.default_rng(seed)
    warp, weft = np.asarray(warp, float), np.asarray(weft, float)
    nw, nf = len(warp), len(weft)
    ys, xs = np.meshgrid(np.arange(nf * px), np.arange(nw * px), indexing="ij")
    i, j = xs // px, ys // px
    u, v = (xs % px + 0.5) / px * 2 - 1, (ys % px + 0.5) / px * 2 - 1
    over = ((i // basket + j // basket) % 2) == 0
    # where along its run over the other threads this pixel is: the crown of the float is highest
    run_v = ((ys / px) % basket) / basket * 2 - 1
    run_u = ((xs / px) % basket) / basket * 2 - 1
    hw = np.sqrt(np.clip(1 - u * u, 0, 1)) * (0.62 + 0.38 * np.cos(run_v * math.pi / 2))
    hf = np.sqrt(np.clip(1 - v * v, 0, 1)) * (0.62 + 0.38 * np.cos(run_u * math.pi / 2))
    top = np.where(over, hw, hf)
    under = np.where(over, hf, hw) * 0.35
    is_warp = np.where(top > under, over, ~over)
    h = np.maximum(top, under)
    j1 = 1 + rng.normal(0, jitter, (nf, nw))
    col = np.where(is_warp[..., None], warp[i], weft[j]) * j1[j, i][..., None]
    if dyed:   # yarn dyed in lengths: each float its own colour, [(share, colour)...]
        pick = rng.choice(len(dyed), (nf // basket + 1, nw // basket + 1), p=[q for q, _ in dyed])
        yarn = np.array([c for _, c in dyed])[pick[j // basket, i // basket]]
        col = np.where(is_warp[..., None] & (top > under)[..., None], yarn * j1[j, i][..., None], col)
    if flecks:   # metallic strands catching the light here and there
        lit = rng.random((nf, nw)) < flecks
        col = np.where((lit[j, i] & ~is_warp)[..., None], np.minimum(col * 2.6 + 0.1, 1.0), col)
    col = col * (0.25 + 0.75 * h)[..., None]
    hole = np.clip((np.abs(u) - 0.62) / 0.3, 0, 1) * np.clip((np.abs(v) - 0.62) / 0.3, 0, 1)
    return np.clip(col, 0, 1), h, hole


def srgb(a):
    return np.where(a <= 0.0031308, a * 12.92, 1.055 * np.clip(a, 0, None) ** (1 / 2.4) - 0.055)


def make_textures(cache):
    """Every generated texture: {name: (colour PNG or None, height PNG, open PNG or None)}"""
    os.makedirs(cache, exist_ok=True)
    out = {}

    def need(name, make):
        paths = [os.path.join(cache, f"s-{name}-{k}.png") for k in ("col", "hgt", "open")]
        if not os.path.exists(paths[1]):
            for p, a in zip(paths, make()):
                if a is not None:
                    save_png(p, a)
        out[name] = [p if os.path.exists(p) else None for p in paths]

    def cloth(*a, **kw):
        c, h, o = weave(*a, **kw)
        return srgb(c), h, o

    rng = np.random.default_rng(11)
    k, w, g = (0.014, 0.014, 0.015), (0.60, 0.57, 0.50), (0.17, 0.165, 0.15)
    need("levant", lambda: (None, levant(), None))
    # salt and pepper: black and bone threads two and two, each pair crossing in a basket
    need("pepper", lambda: cloth([k] * 112, [k] * 112, basket=2, jitter=0.18,
                                 dyed=[(0.04, k), (0.30, g), (0.66, w)]))
    # the American silver cloth: silver lurex ribs with turquoise strands between
    s, t, d = (0.44, 0.45, 0.46), (0.05, 0.24, 0.34), (0.20, 0.21, 0.225)
    need("silver", lambda: cloth([s, s, d, s, s, t] * 16, [s, d] * 48, basket=1, flecks=0.16, jitter=0.16))
    # black jute: coarse, its threads of uneven blacks
    jut = [tuple(np.array((0.024, 0.024, 0.025)) * f) for f in rng.uniform(0.45, 1.7, 80)]
    need("jute", lambda: cloth(jut, jut[::-1], basket=1, jitter=0.35))

    def brushed():
        a = periodic_noise(1024, 45, 460, 21, stretch=(55.0, 1.0))
        return None, np.clip(0.5 + (a - 0.5) * 1.4, 0, 1), None
    need("brushed", brushed)
    return out


# ---- materials ------------------------------------------------------------------------------------------------------


def math_node(nt, op, a, b=None):
    n = nt.nodes.new("ShaderNodeMath")
    n.operation = op
    for k, v in enumerate((a, b)):
        if v is None:
            continue
        if isinstance(v, (int, float)):
            n.inputs[k].default_value = v
        else:
            nt.links.new(v, n.inputs[k])
    return n.outputs[0]


def ramp(nt, value, lo, hi, a, b):
    n = nt.nodes.new("ShaderNodeMapRange")
    for key, v in (("From Min", lo), ("From Max", hi), ("To Min", a), ("To Max", b)):
        n.inputs[key].default_value = v
    nt.links.new(value, n.inputs["Value"])
    return n.outputs["Result"]


def tile_node(m, path, tile, box=True, colorspace="Non-Color"):
    """A tiling texture over world centimetres: projected from all sides, or straight on (x, z)"""
    nt = m.node_tree
    co = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (1 / tile, 1 / tile, 1 / tile)
    if not box:
        mp.vector_type = "POINT"
        mp.inputs["Rotation"].default_value = (-math.pi / 2, 0, 0)   # z becomes the picture's y
    nt.links.new(co.outputs["Object"], mp.inputs["Vector"])
    t = ra.image_node(m, path, colorspace)
    if box:
        t.projection = "BOX"
        t.projection_blend = 0.15
    nt.links.new(mp.outputs["Vector"], t.inputs["Vector"])
    return t


def vinyl(tex, color, tile=12.0, bump=0.8):
    m = ra.principled("vinyl", hx(color), roughness=0.5)
    b, nt = ra.bsdf(m), m.node_tree
    b.inputs["Specular IOR Level"].default_value = 0.42
    t = tile_node(m, tex["levant"][1], tile)
    ra.bump_from(m, t.outputs["Color"], bump, 0.035)
    nt.links.new(ramp(nt, t.outputs["Color"], 0.1, 0.9, 0.72, 0.36), b.inputs["Roughness"])
    return m


def cloth_material(tex, name, tile, open_=0.10, holes=0.75, sheen=0.25):
    """A grille cloth: its threads' colour and height, and see-through at its holes (and a little all over)"""
    m = ra.principled("cloth", (0, 0, 0), roughness=0.72)
    nt, b = m.node_tree, ra.bsdf(m)
    col, hgt, hol = tex[name]
    c = tile_node(m, col, tile, False, "sRGB")
    h = tile_node(m, hgt, tile, False)
    o = tile_node(m, hol, tile, False)
    nt.links.new(c.outputs["Color"], b.inputs["Base Color"])
    b.inputs["Sheen Weight"].default_value = sheen
    ra.bump_from(m, h.outputs["Color"], 0.7, 0.06)
    clear = nt.nodes.new("ShaderNodeBsdfTransparent")
    mix = nt.nodes.new("ShaderNodeMixShader")
    see = math_node(nt, "ADD", math_node(nt, "MULTIPLY", o.outputs["Color"], holes), open_)
    path = nt.nodes.new("ShaderNodeLightPath")   # the light gets through more easily than the eye: speakers show
    nt.links.new(math_node(nt, "MAXIMUM", see, math_node(nt, "MULTIPLY", path.outputs["Is Shadow Ray"], 0.88)),
                 mix.inputs[0])
    nt.links.new(b.outputs[0], mix.inputs[1])
    nt.links.new(clear.outputs[0], mix.inputs[2])
    nt.links.new(mix.outputs[0], nt.nodes["Material Output"].inputs["Surface"])
    return m


def brushed(tex, color, rough=0.34, tile=22.0, vary=0.08):
    """Metal brushed along x: the streaks in its tone and roughness, and the highlight drawn out across them"""
    m = ra.principled("brushed", hx(color), metallic=1.0, roughness=rough)
    nt, b = m.node_tree, ra.bsdf(m)
    t = tile_node(m, tex["brushed"][1], tile, False)
    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = "RGBA"
    mix.inputs["A"].default_value = (*[c * (1 - vary) for c in hx(color)], 1)
    mix.inputs["B"].default_value = (*[min(1, c * (1 + vary)) for c in hx(color)], 1)
    nt.links.new(t.outputs["Color"], mix.inputs["Factor"])
    nt.links.new(mix.outputs["Result"], b.inputs["Base Color"])
    nt.links.new(ramp(nt, t.outputs["Color"], 0.2, 0.8, rough * 1.2, rough * 0.85), b.inputs["Roughness"])
    b.inputs["Anisotropic"].default_value = 0.6
    ra.bump_from(m, t.outputs["Color"], 0.05, 0.004)
    return m


def lamp_material(color, lit):
    """The jewel: dark tinted glass, or lit from behind, hottest where it faces the eye"""
    m = ra.principled("lamp", [c * (0.5 if lit else 0.22) for c in color], roughness=0.06, coat=0.6)
    b, nt = ra.bsdf(m), m.node_tree
    if lit:
        lw = nt.nodes.new("ShaderNodeLayerWeight")
        lw.inputs["Blend"].default_value = 0.45
        b.inputs["Emission Color"].default_value = (*color, 1)
        nt.links.new(ramp(nt, lw.outputs["Facing"], 0.0, 0.7, 1.0, 0.22), b.inputs["Emission Strength"])
    return m


class Mats:
    def __init__(self):
        p = ra.principled
        self.chrome = p("chrome", (0.86, 0.87, 0.89), metallic=1.0, roughness=0.1)
        self.steel = p("steel", (0.62, 0.62, 0.64), metallic=1.0, roughness=0.26)
        self.zinc = p("zinc", (0.42, 0.42, 0.44), metallic=1.0, roughness=0.36)
        self.gasket = p("gasket", hx("837d73"), roughness=0.85)
        self.black = p("black_plastic", hx("060606"), roughness=0.32, coat=0.2)
        self.satin = p("black_satin", hx("050505"), roughness=0.5)
        self.rubber = p("rubber", hx("080808"), roughness=0.75)
        self.hole = p("hole", (0.001, 0.001, 0.001), roughness=0.95)
        self.cone = p("cone", hx("6a655d"), roughness=0.8)
        self.wood = p("baffle", hx("060505"), roughness=0.9)


# ---- geometry -------------------------------------------------------------------------------------------------------


def mesh(name, verts, faces, mat, smooth=True, auto=None):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(map(float, v)) for v in verts], [], faces)
    me.materials.append(mat)
    ob = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(ob)
    # the normals outwards, whichever way the loops ran
    import bmesh
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    if smooth:
        me.polygons.foreach_set("use_smooth", [True] * len(me.polygons))
        if auto is not None:
            bpy.context.view_layer.objects.active = ob
            for o in bpy.context.selected_objects:
                o.select_set(False)
            ob.select_set(True)
            bpy.ops.object.shade_auto_smooth(angle=math.radians(auto))
    return ob


def bridge(name, loops, mat, cap0=True, cap1=True, auto=None):
    """A skin over loops of the same number of points"""
    n = len(loops[0])
    verts = [p for lp in loops for p in lp]
    faces = []
    for a in range(len(loops) - 1):
        for i in range(n):
            j = (i + 1) % n
            faces.append((a * n + i, a * n + j, (a + 1) * n + j, (a + 1) * n + i))
    if cap0:
        faces.append(tuple(range(n)))
    if cap1:
        faces.append(tuple((len(loops) - 1) * n + i for i in range(n)))
    return mesh(name, verts, faces, mat, auto=auto)


def rrect(hw, hh, r, arc=10, side=1):
    """A rounded rectangle's outline (x, z) round the origin, `side` pieces along each straight"""
    r = min(r, hw, hh)
    pts = []
    corners = ((hw - r, hh - r, 0), (-hw + r, hh - r, 1), (-hw + r, -hh + r, 2), (hw - r, -hh + r, 3))
    for k, (cx, cz, q) in enumerate(corners):
        for i in range(arc + 1):
            a = (q + i / arc) * math.pi / 2
            pts.append((cx + r * math.cos(a), cz + r * math.sin(a)))
        nx, nz, nq = corners[(k + 1) % 4]
        a = nq * math.pi / 2
        p0, p1 = pts[-1], (nx + r * math.cos(a), nz + r * math.sin(a))
        pts += [(p0[0] + (p1[0] - p0[0]) * s / side, p0[1] + (p1[1] - p0[1]) * s / side) for s in range(1, side)]
    return pts


def plate(name, w, h, r, y0, y1, cx, cz, mat, edge=0.05, side=1, steps=4, back=True):
    """A rounded plate from y0 (its back) out to y1 (its front, nearer the camera), its front edge rounded"""
    loops = [[(cx + x, y0, cz + z) for x, z in rrect(w / 2, h / 2, r, side=side)]]
    for i in range(steps + 1):
        a = i / steps * math.pi / 2
        inset = edge * (1 - math.cos(a))
        y = y1 + edge * (1 - math.sin(a))
        loops.append([(cx + x, y, cz + z)
                      for x, z in rrect(w / 2 - inset, h / 2 - inset, max(r - inset, 0.01), side=side)])
    return bridge(name, loops, mat, cap0=back, auto=50)


def shell(W, D, H, z0, frame, recess, mat, edge=1.1, lip=0.35, side=12, frame_top=None, frame_bottom=None):
    """A cabinet: a box with rolled edges, its front opened to `recess` deep inside a frame; one skin, no boolean.
    Returns the opening's (width, height, centre z, floor y)"""
    F, B = -D / 2, D / 2
    ft, fb = frame_top or frame, frame_bottom or frame
    zc = z0 + H / 2
    oh, ozc = H - ft - fb, z0 + fb + (H - ft - fb) / 2
    steps = 8

    def outer(inset, y):
        return [(x, y, zc + z) for x, z in rrect(W / 2 - inset, H / 2 - inset, max(edge * 1.25 - inset, 0.05),
                                                 side=side)]

    def inner(grow, y):
        return [(x, y, ozc + z) for x, z in rrect(W / 2 - frame + grow, oh / 2 + grow, 0.5 + grow, side=side)]
    loops = []
    for i in range(steps + 1):
        a = i / steps * math.pi / 2
        loops.append(outer(edge * (1 - math.sin(a)), B - edge * (1 - math.cos(a))))
    for i in range(steps + 1):
        a = i / steps * math.pi / 2
        loops.append(outer(edge * (1 - math.cos(a)), F + edge * (1 - math.sin(a))))
    for i in range(5):
        a = i / 4 * math.pi / 2
        loops.append(inner(lip * (1 - math.sin(a)), F + lip * (1 - math.cos(a))))
    loops.append(inner(0, F + recess))
    ob = bridge("cabinet", loops, mat)
    return ob, (W - 2 * frame, oh, ozc, F + recess)


def tube_rect(name, w, h, r, y, cz, rad, mat, side=12, cx=0.0):
    """Piping: a round bead along a rounded rectangle"""
    pts = rrect(w / 2, h / 2, r, side=side)
    loops = []
    for i in range(10):
        a = TAU * i / 10
        k = rad * math.cos(a)
        loops.append([(cx + x, y - rad * math.sin(a), cz + z)
                      for x, z in rrect(w / 2 + k, h / 2 + k, max(r + k, 0.02), side=side)])
    loops.append(loops[0])
    assert len(pts) == len(loops[0])
    return bridge(name, loops, mat, False, False)


def lathe(name, profile, x, y, z, mat, n=72, flute=None, auto=35, cap0=False, cap1=True):
    """A turned part, its axis out of the front: profile [(radius, height above y)]. flute (count, depth, h0, h1): grooves
    between those heights"""
    loops = []
    if flute:
        n = flute[0] * 6
    for r, h in profile:
        lp = []
        for i in range(n):
            a = TAU * i / n
            rr = r
            if flute and flute[2] <= h <= flute[3]:
                rr = r - flute[1] * (0.5 - 0.5 * math.cos(a * flute[0])) ** 1.5
            lp.append((x + rr * math.sin(a), y - h, z + rr * math.cos(a)))
        loops.append(lp)
    return bridge(name, loops, mat, cap0, cap1, auto=auto)


def screw(x, y, z, r, mats, turn=0.4, mat=None):
    lathe("screw", [(r, 0), (r, r * 0.12), (r * 0.8, r * 0.34), (r * 0.4, r * 0.46)], x, y, z, mat or mats.zinc, n=28)
    for k in (0, 1):
        bpy.ops.mesh.primitive_cube_add(size=1, location=(x, y - r * 0.46, z), rotation=(0, turn + k * math.pi / 2, 0))
        s = ra.named("screw_slot", mats.hole)
        s.scale = (r * 1.0, r * 0.1, r * 0.2)


def corner_caps(W, D, H, z0, mat, mats, opening, reach=2.3, rad=3.1, edge=1.1, lift=0.14, screws=True, F=None):
    """Stamped corner covers: the cabinet's own rounded corner standing `lift` proud, cut round where a ball at each
    corner ends it, and cut back to the front's opening; a screw in each lobe"""
    ow, oh, ozc, _ = opening
    out = []
    bpy.ops.mesh.primitive_cube_add(size=1, location=(0, 0, z0 + H / 2))
    body = ra.named("cap_body", mat)
    body.scale = (W + 2 * lift, D + 2 * lift, H + 2 * lift)
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=True)
    bv = body.modifiers.new("b", "BEVEL")
    bv.width, bv.segments = edge * 1.15 + lift, 12
    ra.apply_mods(body)
    bpy.ops.mesh.primitive_cube_add(size=1, location=(0, -D / 2, ozc))
    cut = ra.named("cap_cut", mat)
    cut.scale = (ow + 0.35, D * 0.4, oh + 0.35)
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=True)
    for sx in (-1, 1):
        for sz in (-1, 1):
            c = Vector((sx * (W / 2 - reach), -D / 2 + reach, z0 + (H - reach if sz > 0 else reach)))
            bpy.ops.mesh.primitive_uv_sphere_add(radius=rad, segments=96, ring_count=48, location=c)
            ball = ra.named("cap", mat)
            bpy.ops.object.transform_apply(location=True)
            for other, op in ((body, "INTERSECT"), (cut, "DIFFERENCE")):
                mod = ball.modifiers.new("x", "BOOLEAN")
                mod.object, mod.operation, mod.solver = other, op, "EXACT"
            ra.apply_mods(ball)
            bv = ball.modifiers.new("round", "BEVEL")
            bv.width, bv.segments, bv.limit_method, bv.angle_limit = 0.08, 3, "ANGLE", math.radians(40)
            bpy.ops.object.shade_auto_smooth(angle=math.radians(40))
            out.append(ball)
    bpy.data.objects.remove(body)
    bpy.data.objects.remove(cut)
    if screws:
        lobe = min(1.25, (W - ow) / 4 + 0.15)
        for sx in (-1, 1):
            for top in (False, True):
                x = sx * (W / 2 - lobe)
                for along in (reach + 1.05,):
                    screw(x, -D / 2 - lift, z0 + (H - along if top else along), 0.36, mats, 0.3 + sx + top)
    return out


def foot(x, y, z, mats, r=1.7, h=1.5):
    """A rubber foot under a cabinet, z its top"""
    n = 40
    loops = [[(x + rr * math.cos(TAU * i / n), y + rr * math.sin(TAU * i / n), z - hh) for i in range(n)]
             for rr, hh in ((r * 1.05, 0), (r, 0.1), (r * 0.86, h - 0.15), (r * 0.78, h))]
    bridge("foot", loops, mats.rubber, auto=40)


def strap_handle(z, length, mats, strap, metal, depth=3.0, rise=2.7):
    """A moulded strap: thicker at the grip, stitched-looking edges, its ends going into two metal covers"""
    loops, n = [], 60
    for k in range(n + 1):
        t = k / n * 2 - 1
        x = t * length / 2
        zz = z + 0.45 + rise * (1 - abs(t) ** 2.4)
        slope = -rise * 2.4 * abs(t) ** 1.4 * (1 if t > 0 else -1) / (length / 2)
        nx, nz = -slope / math.hypot(1, slope), 1 / math.hypot(1, slope)
        grip = 1 / (1 + math.exp((abs(t) - 0.55) * 16))
        hw, ht = depth / 2 * (0.86 + 0.14 * grip), 0.26 + 0.42 * grip
        loops.append([(x + nx * b, a, zz + nz * b) for a, b in rrect(hw, ht, ht * 0.95, arc=6)])
    bridge("handle", loops, strap)
    for s in (-1, 1):
        cx = s * (length / 2 + 0.35)
        lo = [[(cx + a, b, z + h) for a, b in rrect(2.3 - i, 2.25 - i, max(0.9 - i, 0.1))]
              for h, i in ((0, 0), (0.55, 0.0), (0.95, 0.12), (1.22, 0.4), (1.32, 0.8))]
        bridge("handle_end", lo, metal, auto=45)


def speaker(x, y, z, r, mats, alu=False):
    """A guitar speaker seen from the front: gasket, rolled surround, ribbed cone, dust cap"""
    prof = [(r * 1.0, 0), (r, 0.5), (r * 0.93, 0.5), (r * 0.92, 0.2)]
    lathe("spk_ring", prof, x, y, z, mats.gasket, cap1=False)
    cone = []
    for i in range(9):   # the pleats
        t = i / 8
        cone.append((r * (0.92 - 0.12 * t), 0.2 + 0.22 * math.sin(t * math.pi * 4) ** 2))
    cone += [(r * 0.6, -1.4), (r * 0.31, -3.4)]
    lathe("spk_cone", cone, x, y, z, mats.cone, cap1=True)
    cap = [(r * 0.31 * math.cos(a), -3.4 + 1.6 * math.sin(a)) for a in np.linspace(0, math.pi / 2 * 0.97, 9)]
    lathe("spk_dust", cap, x, y, z, mats.steel if alu else mats.gasket)


def baffle(w, h, cz, y, cloth, mats, side=12, edge=0.55, speakers=(), r=0.4):
    """The cloth stretched over its board, a small gap to the cabinet round it, and the speakers behind"""
    plate("cloth", w, h, r, y, y - 1.0, 0, cz, cloth, edge=edge, side=side, steps=6, back=False)
    plate("board", w - 0.2, h - 0.2, r, y + 6.2, y + 6.0, 0, cz, mats.wood)
    for sx, sz, sr in speakers:
        speaker(sx, y + 2.2, sz, sr, mats)


def bat_toggle(x, y, z, mats, head):
    """A bat-handled toggle switch: nut, collar, lever; down is off"""
    lathe("tog_washer", [(0.82, 0), (0.82, 0.1), (0.76, 0.14)], x, y, z, mats.steel)
    lathe("tog_nut", [(0.66, 0.1), (0.66, 0.4), (0.6, 0.46)], x, y, z, mats.chrome, n=6, auto=25)
    lathe("tog_collar", [(0.44, 0.4), (0.44, 0.72), (0.38, 0.8), (0.26, 0.8), (0.24, 0.6)], x, y, z, mats.chrome)
    bat = [(0.15, 0), (0.2, 0.7), (0.29, 1.5), (0.33, 1.85), (0.3, 2.1), (0.18, 2.24), (0.05, 2.28)]
    lever = lathe("tog_bat", [(r, h) for r, h in bat], 0, 0, 0, mats.chrome, n=32)
    lever.location = (x, y - 0.55, z)
    tilt = 0.7
    lever.rotation_euler = (tilt, 0, 0)
    head.rockers.append((lever, (tilt, 0, 0), (-tilt, 0, 0)))


def jack(x, y, z, mats, metal=None):
    metal = metal or mats.chrome
    lathe("jack_washer", [(0.95, 0), (0.95, 0.1), (0.88, 0.15)], x, y, z, mats.steel, cap1=False)
    lathe("jack_nut", [(0.8, 0.1), (0.8, 0.42), (0.72, 0.5), (0.5, 0.5)], x, y, z, metal, n=6, auto=25, cap1=False)
    lathe("jack_barrel", [(0.54, 0.4), (0.54, 0.66), (0.48, 0.72), (0.36, 0.72), (0.34, 0.2)], x, y, z, metal,
          cap1=False)
    lathe("jack_hole", [(0.36, 0), (0.355, 0.3)], x, y, z, mats.hole)


def jewel(x, y, z, r, spec, mats, head):
    """A faceted jewel lamp in a chrome bezel"""
    lathe("lamp_bezel", [(r * 1.42, 0), (r * 1.42, 0.12), (r * 1.3, 0.34), (r * 1.12, 0.42), (r * 1.02, 0.36),
                         (r * 1.0, 0.05)], x, y, z, mats.chrome, cap1=False)
    lathe("lamp_seat", [(r * 1.02, 0.02), (r, 0.04)], x, y, z, mats.steel)
    rings = [(r * 0.99, 0.12), (r * 0.94, 0.42), (r * 0.66, 0.72), (r * 0.3, 0.86)]
    n, loops = 12, []
    for k, (rr, h) in enumerate(rings):
        loops.append([(x + rr * math.sin(TAU * (i + 0.5 * (k % 2)) / n), y - h,
                       z + rr * math.cos(TAU * (i + 0.5 * (k % 2)) / n)) for i in range(n)])
    verts = [p for lp in loops for p in lp]
    faces = [tuple(range(n)), tuple(3 * n + i for i in range(n))]
    for k in range(3):
        for i in range(n):
            j = (i + 1) % n
            a, b, c, d = k * n + i, k * n + j, (k + 1) * n + i, (k + 1) * n + j
            faces += [(a, b, c), (b, d, c)] if k % 2 == 0 else [(a, b, d), (a, d, c)]
    head.lamp = mesh("lamp", verts, faces, lamp_material(hx(spec["lamp"]), False), smooth=False)
    ld = bpy.data.lights.new("lamp_light", "POINT")
    ld.energy, ld.color, ld.shadow_soft_size = 0.0, hx(spec["lamp"]), 0.4
    head.lamp_light = bpy.data.objects.new("lamp_light", ld)
    head.lamp_light.location = (x, y - 1.7, z)
    bpy.context.collection.objects.link(head.lamp_light)
    head.lamp_centre = ((x, y - 0.4, z), r * 1.3)


def knob(style, x, y, z, r, mats, tex, head, line="f2f2ee"):
    """A knob, and its pointer, which the plugin turns"""
    ink = ra.principled("pointer", hx(line), roughness=0.45)
    if style == "capped":      # the British one: a fluted black body on a flared skirt, a spun metal cap
        top = 2.0
        lathe("knob", [(r * 1.0, 0.05), (r * 1.0, 0.3), (r * 0.92, 0.5), (r * 0.86, 0.7), (r * 0.82, 1.7),
                       (r * 0.78, 1.86), (r * 0.7, 1.9)], x, y, z, mats.black, flute=(28, 0.06, 0.6, 1.75), auto=40)
        cap = ra.spun_material("knob_cap", hx("d9b564"), roughness=0.24)
        nt = cap.node_tree      # its rings about our lathe's axis, y (render_amp.py's cylinders have it along z)
        sep = next(n for n in nt.nodes if n.type == "SEPXYZ")
        comb = next(n for n in nt.nodes if n.type == "COMBXYZ")
        nt.links.new(sep.outputs["Z"], comb.inputs["Y"])
        lathe("knob_cap", [(r * 0.62, 1.84), (r * 0.62, 1.95), (r * 0.58, top)], 0, 0, 0, cap).location = (x, y, z)
        p0, p1, w = r * 0.12, r * 0.58, 0.12
        ink = ra.principled("pointer", hx("0a0806"), roughness=0.5)
    elif style == "skirted":   # the American one: a wide skirt, a slim fluted grip, a white line down both
        top = 1.95
        lathe("knob_skirt", [(r * 1.0, 0.08), (r * 1.0, 0.2), (r * 0.95, 0.3), (r * 0.7, 0.52), (r * 0.62, 0.62)],
              x, y, z, mats.black, auto=30)
        lathe("knob_grip", [(r * 0.6, 0.5), (r * 0.56, 1.7), (r * 0.53, 1.84), (r * 0.46, 1.92), (r * 0.44, 1.88)],
              x, y, z, mats.black, flute=(18, 0.09, 0.45, 1.75), auto=40)
        lathe("knob_disc", [(r * 0.44, 1.86), (r * 0.43, 1.9)], x, y, z, mats.steel)
        # the line on the skirt; the pointer's own plane is the front of the disc
        p0, p1, w = r * 0.1, r * 0.5, 0.13
        ln = plate("pointer_skirt", 0.13, r * 0.3, 0.05, y - 0.3, y - 0.47, x, z + r * 0.79, ink, 0.01)
        ln.rotation_euler = (0, 0, 0)
    else:                      # "ribbed": a chunky black grip with a chrome ring at its foot, a painted line
        top = 1.9
        lathe("knob_ring", [(r * 1.02, 0.02), (r * 1.02, 0.28), (r * 0.96, 0.36)], x, y, z, mats.chrome)
        lathe("knob", [(r * 0.9, 0.3), (r * 0.88, 1.55), (r * 0.84, 1.78), (r * 0.74, 1.88), (r * 0.4, 1.9)],
              x, y, z, mats.black, flute=(20, 0.1, 0.25, 1.6), auto=40)
        p0, p1, w = r * 0.22, r * 0.82, 0.16
        ln = None
    pt = plate("pointer", w, p1 - p0, 0.04, y - top + 0.02, y - top - 0.02, x, z + (p0 + p1) / 2, ink, 0.008)
    head.pointers.append([pt] + ([ln] if style == "skirted" else []))
    head.knob_centres.append((x, y - top, z))


def scale_marks(x, y, z, r, font, ink, numbers=True, size=0.52, start=0):
    for t in range(11):
        a = math.radians(-135 + 27 * t)
        px, pz = x + r * math.sin(a), z + r * math.cos(a)
        if numbers:
            ra.text(str(t + start), font, size, px + 0.22 * math.sin(a), y, pz + 0.22 * math.cos(a), ink, name="num")
        else:
            big = t % 5 == 0
            m = plate("tick", 0.09, 0.42 if big else 0.26, 0.03, y + 0.01, y - 0.005, 0, 0, ink, 0.004)
            m.location = (px, 0, pz)
            m.rotation_euler = (0, a, 0)


def script_badge(body, font, size, x, y, z, face_mat, back_mat, extrude=0.16, grow=0.07, spacing=1.0, align="LEFT",
                 tilt=0.0, round_=0.03):
    """A moulded badge: its face standing on a wider metal edge"""
    a = ra.text(body, font, size, x, y - extrude * 1.6, z, face_mat, align=align, extrude=extrude * 0.6, bevel=round_,
                spacing=spacing, name="badge")
    a.data.offset, a.data.bevel_resolution = -round_ * 0.8, 4
    b = ra.text(body, font, size, x, y, z, back_mat, align=align, extrude=extrude, bevel=0.03, spacing=spacing,
                name="badge_edge")
    b.data.offset = grow
    for t in (a, b):
        t.rotation_euler = (math.pi / 2, -tilt, 0)
    return a, b


def lozenges(w, h, cx, cz, y, mat, pitch=2.1, length=1.75, width=0.5, high=0.13, clear=None):
    """Diamond plate: raised lozenges turned 45 degrees one way and the other, on a steel sheet"""
    verts, faces = [], []
    nr, nt = 4, 20
    cols, rows = int(w / pitch) + 3, int(h / pitch) + 3
    for i in range(cols):
        for j in range(rows):
            x0, z0 = cx + (i - (cols - 1) / 2) * pitch, cz + (j - (rows - 1) / 2) * pitch
            a = math.pi / 4 if (i + j) % 2 else -math.pi / 4
            if abs(x0 - cx) > w / 2 - 0.75 or abs(z0 - cz) > h / 2 - 0.75:
                continue
            if clear and abs(x0 - cx) < clear[0] / 2 + 0.7 and abs(z0 - cz) < clear[1] / 2 + 0.7:
                continue    # under the badge
            base = len(verts)
            for k in range(nr):
                t = k / (nr - 1)
                s, hh = 1 - 0.75 * t, high * math.sin(t * math.pi / 2)
                for m in range(nt):
                    b = TAU * m / nt
                    # a lens: its ends pointed
                    u, v = math.cos(b) * length / 2 * s, math.sin(b) * abs(math.sin(b)) ** 0.6 * width / 2 * s
                    verts.append((x0 + u * math.cos(a) - v * math.sin(a), y - hh, z0 + u * math.sin(a) + v * math.cos(a)))
            for k in range(nr - 1):
                for m in range(nt):
                    n = (m + 1) % nt
                    faces.append((base + k * nt + m, base + k * nt + n, base + (k + 1) * nt + n, base + (k + 1) * nt + m))
            faces.append(tuple(base + (nr - 1) * nt + m for m in range(nt)))
    mesh("lozenges", verts, faces, mat)


def slant(z_break, k, D):
    """Leans everything above z_break back, the front most and the back not at all (a slanted cabinet's upper half)"""
    bpy.context.view_layer.update()
    for ob in list(bpy.context.scene.objects):
        if ob.type not in ("MESH", "FONT", "CURVE"):
            continue
        for o in bpy.context.selected_objects:
            o.select_set(False)
        bpy.context.view_layer.objects.active = ob
        ob.select_set(True)
        if ob.modifiers or ob.type != "MESH":
            bpy.ops.object.convert(target="MESH")
            ob = bpy.context.object
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
        # cut across at the bend, so flat faces fold there instead of buckling
        import bmesh
        bm = bmesh.new()
        bm.from_mesh(ob.data)
        for dz in (-2.4, -1.2, -0.6, 0.0, 0.6, 1.2, 2.4):
            bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], dist=1e-5,
                                   plane_co=(0, 0, z_break + dz), plane_no=(0, 0, 1))
        bm.to_mesh(ob.data)
        bm.free()
        soft = 1.2
        for v in ob.data.vertices:
            d = v.co.z - z_break
            up = 0.5 * (d + math.sqrt(d * d + soft * soft))     # bends over a centimetre or so, not at a crease
            v.co.y += k * up * min(1.0, max(0.0, (D / 2 - v.co.y) / (D * 0.6)))


# ---- the four -------------------------------------------------------------------------------------------------------


class Bench:
    """A fresh scene with what the builders share"""

    def __init__(self, tex, cache):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        self.scene = bpy.context.scene
        self.tex, self.cache = tex, cache
        self.m = Mats()
        self.head = ra.Head()
        self.label = ra.jost(cache, 640)
        self.bold = ra.jost(cache, 760)

    def controls(self, spec, x0, x1, face, zc, r, style, ink, label_size=0.92, numbers=True, label_z=None, line=None,
                 mark_r=0.55):
        """The five knobs, evenly from x0 to x1, with their scales and names"""
        self.head.knob_radius = r
        label_z = label_z if label_z is not None else zc + r + 1.85
        for i, lab in enumerate(spec["labels"]):
            x = x0 + (x1 - x0) * i / 4
            knob(style, x, face, zc, r, self.m, self.tex, self.head, line=line or "f2f2ee")
            scale_marks(x, face - 0.004, zc, r + mark_r, self.label, ink, numbers)
            ra.text(lab, self.label, label_size, x, face - 0.004, label_z, ink, spacing=1.08)

    def power(self, spec, xs, face, zc, ink, label_z, lamp_r=0.72, size=0.62):
        """The jewel, standby and power, at xs"""
        jewel(xs[0], face, zc, lamp_r, spec, self.m, self.head)
        for x, lab in zip(xs[1:], ("STANDBY", "POWER")):
            bat_toggle(x, face, zc, self.m, self.head)
            ra.text(lab, self.label, size, x, face - 0.004, label_z, ink, spacing=1.06)
        self.head.switch = ((xs[2], face - 1.0, zc), 1.5)
        self.head.on_box = (xs[0] - 2.4, zc - 2.9, xs[2] + 1.7, zc + 2.3)
        self.head.face_y = face


HEAD = dict(name="PLEXI 100", code="M-1959", lamp="ff2a1a", ink="141008", style_tags="crunch highgain",
            labels=("PRESENCE", "BASS", "MIDDLE", "TREBLE", "VOLUME"), px=1600)
COMBO = dict(name="SILVERFACE", code="VS-212", lamp="ff2a1a", ink="1d4f86", style_tags="clean jazz",
             labels=("VOLUME", "BASS", "MIDDLE", "TREBLE", "REVERB"), px=1400)
CAB = dict(name="4x12", px=1100)
STACK = dict(name="DUAL TYRANT", code="IC-DT", lamp="ff2a1a", ink="e6e6e6", style_tags="highgain extreme",
             labels=("GAIN", "BASS", "MIDDLE", "TREBLE", "MASTER"), px=1200)


def monarch_badge(b, size, x, y, z):
    white = ra.principled("badge_white", hx("f3f1ea"), roughness=0.3, coat=0.4)
    gold = ra.principled("badge_gold", hx("d8ae58"), metallic=1.0, roughness=0.24)
    return script_badge("Monarch", gc.font(b.cache, "Satisfy-Regular.ttf"), size, x, y, z, white, gold)


def build_head(spec, tex, cache):
    b = Bench(tex, cache)
    m = b.m
    W, D, H, z0, F = 74, 26, 27.5, 1.4, -13
    skin = vinyl(tex, "060606")
    gold = brushed(tex, "e6bd66", 0.38)
    brass = ra.principled("brass", hx("d3a850"), metallic=1.0, roughness=0.22)
    piping = ra.principled("piping", hx("e9e4d4"), roughness=0.42, coat=0.2)
    _, op = shell(W, D, H, z0, 2.3, 3.4, skin)
    ow, oh, ozc, floor = op
    top, bot = ozc + oh / 2, ozc - oh / 2
    # the gold panel along the top, near the front so the lip barely shades it
    ph = 8.9
    face = F + 1.0
    plate("panel", ow - 0.12, ph, 0.12, floor, face, 0, top - ph / 2 - 0.05, gold, 0.06)
    ink = ra.principled("ink", hx(spec["ink"]), roughness=0.55)
    zc = top - ph / 2 - 0.85
    lz = zc + 3.45
    # printed lines round the panel, as the plexiglass ones had
    for zz in (top - 0.62, top - ph + 0.5):
        plate("rule", ow - 1.6, 0.09, 0.02, face + 0.01, face - 0.006, 0, zz, ink, 0.004)
    x = -ow / 2 + 2.0
    ra.text(spec["name"], b.bold, 1.25, x, face - 0.004, zc + 0.55, ink, align="LEFT", spacing=1.04)
    ra.text("SUPER LEAD  ·  M-1959", b.label, 0.62, x, face - 0.004, zc - 0.65, ink, align="LEFT", spacing=1.1)
    for k, (jx, lab) in enumerate(((-ow / 2 + 14.0, "I"), (-ow / 2 + 17.0, "II"))):
        jack(jx, face, zc, m)
        ra.text(lab, b.label, 0.62, jx, face - 0.004, zc - 1.75, ink)
    ra.text("INPUTS", b.label, 0.8, -ow / 2 + 15.5, face - 0.004, lz, ink, spacing=1.08)
    b.controls(spec, -12.6, 17.0, face, zc, 1.75, "capped", ink, label_z=lz)
    b.power(spec, (ow / 2 - 9.6, ow / 2 - 6.2, ow / 2 - 2.9), face, zc, ink, lz, size=0.68)
    # the cloth below, in white piping
    gh = oh - ph - 0.75
    gz = bot + gh / 2 + 0.1
    baffle(ow - 1.3, gh - 1.2, gz, F + 2.7, cloth_material(tex, "pepper", 15.0, 0.02, 0.3), m)
    tube_rect("piping", ow - 0.75, gh - 0.6, 0.55, F + 1.65, gz, 0.3, piping)
    tube_rect("panel_trim", ow - 0.4, ph - 0.2, 0.3, face + 0.03, top - ph / 2 - 0.05, 0.11, brass)
    monarch_badge(b, 6.6, -ow / 2 + 2.6, F + 1.55, gz + 1.6)
    corner_caps(W, D, H, z0, m.black, m, op)
    strap_handle(z0 + H, 21, m, vinyl(tex, "070707", 7.0, 0.4), brass)
    for sx in (-1, 1):
        foot(sx * (W / 2 - 6), F + 4.5, z0, m)
    return b.scene, b.head


def build_combo(spec, tex, cache):
    b = Bench(tex, cache)
    m = b.m
    W, D, H, z0, F = 67, 26, 50, 1.4, -13
    skin = vinyl(tex, "060607", 10.0)
    _, op = shell(W, D, H, z0, 2.0, 14.0, skin)    # deep enough for the speakers
    ow, oh, ozc, floor = op
    top, bot = ozc + oh / 2, ozc - oh / 2
    ph = 8.6
    face = F + 1.2
    alu = brushed(tex, "c9ccd0", 0.36)
    plate("panel", ow - 0.12, ph, 0.12, floor, face, 0, top - ph / 2 - 0.05, alu, 0.08)
    ink = ra.principled("ink", hx(spec["ink"]), roughness=0.5)
    zc = top - ph / 2 - 0.85
    lz = zc + 3.3
    x = -ow / 2 + 1.8
    ra.text("Silverface", gc.font(cache, "Yellowtail-Regular.ttf"), 2.3, x, face - 0.004, zc + 0.45, ink, align="LEFT")
    ra.text("DUAL TWELVE  ·  85 W", b.label, 0.55, x + 0.1, face - 0.004, zc - 1.25, ink, align="LEFT", spacing=1.08)
    for jx, lab in ((-ow / 2 + 12.2, "1"), (-ow / 2 + 15.0, "2")):
        jack(jx, face, zc, m)
        ra.text(lab, b.label, 0.62, jx, face - 0.004, zc - 1.75, ink)
    ra.text("INPUT", b.label, 0.8, -ow / 2 + 13.6, face - 0.004, lz, ink, spacing=1.08)
    b.controls(spec, -11.2, 15.0, face, zc, 1.65, "skirted", ink, label_z=lz, label_size=0.86)
    b.power(spec, (ow / 2 - 9.0, ow / 2 - 5.8, ow / 2 - 2.7), face, zc, ink, lz, size=0.62)
    # the cloth, in the aluminium trim silverfaces had
    gh = oh - ph - 0.6
    gz = bot + gh / 2 + 0.05
    r = 14.3
    baffle(ow - 1.5, gh - 1.4, gz, F + 3.0, cloth_material(tex, "silver", 13.0, 0.16, 0.6), m,
           speakers=[(-ow / 4 + 0.2, gz, r), (ow / 4 - 0.2, gz, r)])
    trim = ra.principled("trim", (0.78, 0.79, 0.81), metallic=1.0, roughness=0.22)
    tube_rect("trim", ow - 0.8, gh - 0.7, 0.5, F + 1.95, gz, 0.33, trim)
    # the script: chrome on black, its tail run under it
    bx, bz = -ow / 2 + 3.4, gz + gh / 2 - 5.4
    font = gc.font(cache, "Yellowtail-Regular.ttf")
    script_badge("Ventura", font, 7.4, bx, F + 1.75, bz, m.chrome, m.black, grow=0.1, tilt=0.1, extrude=0.2, round_=0.17)
    tail = []
    for k in range(40):
        t = k / 39
        tail.append((bx + 1.6 + 16.5 * t, bz - 2.75 + 1.75 * t + 0.5 * math.sin(t * math.pi), 0.24 * math.sin(
            math.pi * min(1, 0.08 + t * 0.92)) ** 0.6 + 0.02))
    for mat, grow, y in ((m.black, 0.1, F + 1.75), (m.chrome, 0.0, F + 1.45)):
        loops = []
        for tx, tz, tr in tail:
            loops.append([(tx, y - (0.1 if u > 0 else -0.1), tz + s * (tr + grow))
                          for s, u in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
        bridge("tail", loops, mat, auto=30)
    corner_caps(W, D, H, z0, m.chrome, m, op, reach=1.9, rad=2.8)
    strap_handle(z0 + H, 22, m, vinyl(tex, "080808", 7.0, 0.4), m.chrome)
    for sx in (-1, 1):
        foot(sx * (W / 2 - 6), F + 4.5, z0, m)
    return b.scene, b.head


def cabinet(b, W, D, H, z0, cloth, skin, piping, speakers_r, corner_mat, frame=2.6, mullion=False, cap=(2.4, 3.4)):
    """A 4x12's box, cloth, speakers, piping, corners and feet; returns the opening"""
    m, F = b.m, -D / 2
    _, op = shell(W, D, H, z0, frame, 13.0, skin, side=40)    # the speakers stand inside
    ow, oh, ozc, _ = op
    q = 0.247
    baffle(ow - 1.4, oh - 1.4, ozc, F + 2.4, cloth, m, side=40,
           speakers=[(sx * ow * q, ozc + sz * oh * q, speakers_r) for sx in (-1, 1) for sz in (-1, 1)])
    if piping:
        tube_rect("piping", ow - 0.7, oh - 0.7, 0.6, F + 1.35, ozc, 0.34, piping, side=40)
    corner_caps(W, D, H, z0, corner_mat, m, op, reach=cap[0], rad=cap[1])
    return op


def build_cab(spec, tex, cache):
    b = Bench(tex, cache)
    W, D, H, z0 = 76, 36, 74, 1.6
    piping = ra.principled("piping", hx("e9e4d4"), roughness=0.42, coat=0.2)
    op = cabinet(b, W, D, H, z0, cloth_material(tex, "pepper", 15.0, 0.12, 0.6), vinyl(tex, "060606"), piping, 14.6,
                 b.m.black)
    ow, oh, ozc, _ = op
    word, edge = monarch_badge(b, 9.6, 0, -D / 2 + 1.15, ozc + oh / 2 - 7.2)
    w = ra.text_width(edge)
    for t in (word, edge):
        t.location.x = -w / 2
    slant(z0 + H * 0.5, math.tan(math.radians(11)), D)
    for sx in (-1, 1):
        foot(sx * (W / 2 - 7), -D / 2 + 5, z0, b.m, 2.0, 1.7)
    return b.scene, None


def build_stack(spec, tex, cache):
    b = Bench(tex, cache)
    m = b.m
    W, D, H, z0 = 76, 36, 76, 5.2
    skin = vinyl(tex, "050505", 13.0, 1.0)
    jute = cloth_material(tex, "jute", 14.0, 0.11, 0.5, 0.1)
    op = cabinet(b, W, D, H, z0, jute, skin, None, 14.8, m.chrome, frame=3.0, cap=(2.5, 3.6))
    ow, oh, ozc, _ = op
    F = -D / 2

    letters = ra.principled("letters", hx("dfe1e4"), roughness=0.35, coat=0.3)

    def badge(cx, cz, w, h, y):   # an engraved steel plate held by two screws
        plate("badge_plate", w, h, 0.35, y + 0.25, y, cx, cz, brushed(tex, "c4c6ca", 0.26), 0.07)
        plate("badge_field", w - 0.5, h - 0.5, 0.2, y + 0.01, y - 0.012, cx, cz, m.satin, 0.004)
        ra.text("IRONCLAD", gc.font(cache, "BlackOpsOne-Regular.ttf"), h * 0.7, cx, y - 0.05, cz, letters,
                extrude=0.05, bevel=0.02, spacing=1.1)
        for s in (-1, 1):
            screw(cx + s * (w / 2 - 0.85), y - 0.012, cz, 0.3, m, 0.5 * s)
    badge(0, ozc + oh / 2 - 4.6, 21, 3.7, F + 1.1)
    for sx in (-1, 1):   # casters: a fork and a wheel each
        for y in (F + 6,):
            x = sx * (W / 2 - 7.5)
            bpy.ops.mesh.primitive_cylinder_add(radius=2.3, depth=1.9, vertices=64, location=(x, y, 2.3),
                                                rotation=(0, math.pi / 2, 0))
            w_ = ra.named("wheel", m.rubber)
            bv = w_.modifiers.new("b", "BEVEL")
            bv.width, bv.segments, bv.limit_method = 0.4, 4, "ANGLE"
            bpy.ops.object.shade_auto_smooth(angle=math.radians(40))
            for s in (-1, 1):
                plate("fork", 0.3, 3.4, 0.1, y + 1.4, y - 1.6, x + s * 1.25, z0 - 1.6, m.zinc, 0.05)
            plate("fork_top", 4.6, 0.4, 0.1, y + 2.4, y - 2.4, x, z0 - 0.15, m.zinc, 0.05)

    # the head: a steel tread plate across its front, vents above it, the black panel below
    hz = z0 + H + 1.5
    HW, HD, HH = 74, 27, 27.5
    HF = -HD / 2 - 1.0     # its front a little back from the cabinet's
    before = set(b.scene.objects)
    _, hop = shell(HW, HD, HH, hz, 2.4, 3.2, skin)
    hw, hh, hzc, floor = hop
    f = -HD / 2
    bot, top = hzc - hh / 2, hzc + hh / 2
    ph = 9.4
    face = f + 1.1
    panel = ra.principled("panel", hx("070707"), metallic=0.6, roughness=0.42)
    plate("panel", hw - 0.12, ph, 0.12, floor, face, 0, bot + ph / 2 + 0.05, panel, 0.07)
    ink = ra.principled("ink", hx(spec["ink"]), roughness=0.5)
    zc = bot + ph / 2 - 0.65
    lz = zc + 3.45
    x = -hw / 2 + 2.0
    red = ra.principled("accent", hx("d8231a"), roughness=0.45)
    ra.text("DUAL TYRANT", b.bold, 1.3, x, face - 0.004, zc + 0.55, ink, align="LEFT", spacing=1.05)
    ra.text("100 W  ·  ALL TUBE", b.label, 0.6, x, face - 0.004, zc - 0.7, red, align="LEFT", spacing=1.12)
    jack(-hw / 2 + 16.4, face, zc, m)
    ra.text("INPUT", b.label, 0.8, -hw / 2 + 16.4, face - 0.004, lz, ink, spacing=1.08)
    b.controls(spec, -13.0, 16.4, face, zc, 1.6, "ribbed", ink, numbers=False, label_z=lz)
    b.power(spec, (hw / 2 - 9.6, hw / 2 - 6.2, hw / 2 - 2.9), face, zc, ink, lz, size=0.66)
    # the tread plate, and a slotted vent strip along the top
    vh = 3.4
    sh = hh - ph - vh - 0.5
    sz = bot + ph + 0.3 + sh / 2
    steel = ra.principled("tread", (0.60, 0.61, 0.63), metallic=1.0, roughness=0.24)
    plate("sheet", hw - 0.12, sh, 0.12, floor, f + 1.0, 0, sz, steel, 0.08)
    lozenges(hw - 0.3, sh - 0.2, 0, sz, f + 1.0, steel, clear=(24, 4.4))
    vz = top - vh / 2 - 0.05
    plate("vent_back", hw - 0.2, vh, 0.1, floor, floor - 0.2, 0, vz, m.hole)
    nbar = 46
    for k in range(nbar):
        plate("vent_bar", 0.62, vh, 0.1, floor - 0.1, f + 1.2, (k - (nbar - 1) / 2) * hw / nbar, vz, m.satin, 0.12)
    # a black boss in the steel for the badge
    badge(0, sz, 24, 4.4, f + 0.55)
    corner_caps(HW, HD, HH, hz, m.chrome, m, hop, reach=2.2, rad=3.1)
    strap_handle(hz + HH, 21, m, vinyl(tex, "070707", 7.0, 0.4), m.chrome)
    for sx in (-1, 1):
        foot(sx * (HW / 2 - 6), f + 4.5, hz, m)
    dy = HF - f
    for ob in set(b.scene.objects) - before:
        ob.location.y += dy
    h = b.head
    h.knob_centres = [(x_, y_ + dy, z_) for x_, y_, z_ in h.knob_centres]
    h.switch = ((h.switch[0][0], h.switch[0][1] + dy, h.switch[0][2]), h.switch[1])
    h.lamp_centre = ((h.lamp_centre[0][0], h.lamp_centre[0][1] + dy, h.lamp_centre[0][2]), h.lamp_centre[1])
    h.face_y += dy
    return b.scene, h


# ---- the light and the camera ---------------------------------------------------------------------------------------


def studio(scene, head, width_cm, height_cm, centre, box=None):
    """In place of render_amp.py's: big soft lights near enough for metal to shade across, and the view camera"""
    lo, hi = ra.scene_extent()
    front, zc = lo.y, (lo.z + hi.z) / 2
    size = max(hi.x - lo.x, hi.z - lo.z)
    s = size / 76.0

    def area(name, energy, loc, at, w, h, color=(1, 1, 1)):
        d = bpy.data.lights.new(name, "AREA")
        d.energy, d.color, d.shape, d.size, d.size_y = energy * s * s, color, "RECTANGLE", w * s, h * s
        ob = bpy.data.objects.new(name, d)
        ob.location = Vector((loc[0] * s, front + loc[1] * s, zc + loc[2] * s))
        ob.rotation_euler = (Vector((at[0] * s, front, zc + at[2] * s)) - ob.location).to_track_quat(
            "-Z", "Y").to_euler()
        bpy.context.collection.objects.link(ob)
    area("key", 290000, (-75, -120, 66), (-4, 0, 0), 90, 70, (1.0, 0.98, 0.95))
    area("fill", 100000, (120, -110, 10), (10, 0, 0), 80, 110, (0.94, 0.97, 1.0))
    # from the raised camera a front mirrors what's before it and a little below: a wide card there, or metal goes black
    area("card", 78000, (-14, -150, -34), (0, 0, 0), 150, 62)
    area("floor", 30000, (0, -70, -95), (0, 0, -20), 150, 60)   # the light a floor throws back up
    area("top", 120000, (0, 26, 110), (0, 0, 20), 130, 50)
    area("rim_l", 90000, (-100, 30, 10), (-38, 0, 0), 24, 120)
    area("rim_r", 90000, (100, 30, 10), (38, 0, 0), 24, 120)
    world = bpy.data.worlds.new("studio")
    scene.world = world
    world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.028, 0.029, 0.032, 1)

    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.03
    scene.cycles.max_bounces, scene.cycles.diffuse_bounces, scene.cycles.glossy_bounces = 6, 2, 4

    # the camera stands above the gear's top, its back parallel to the front, the picture slid down onto it
    dist = 4.6 * size
    eye = Vector((0, front - dist, hi.z + 0.42 * size))
    bpy.context.view_layer.update()
    us, vs = [], []
    deps = bpy.context.evaluated_depsgraph_get()
    for ob in scene.objects:
        if ob.type not in ("MESH", "CURVE", "FONT"):
            continue
        ev = ob.evaluated_get(deps)
        for c in ev.bound_box:
            p = ob.matrix_world @ Vector(c)
            k = dist / (p.y - eye.y)
            us.append((p.x - eye.x) * k)
            vs.append((p.z - eye.z) * k)
    w, h = max(us) - min(us) + 2.0, max(vs) - min(vs) + 2.0
    cam = bpy.data.cameras.new("cam")
    cam.sensor_fit = "HORIZONTAL"
    cam.sensor_width = 36.0
    cam.lens = 36.0 * dist / w
    cam.shift_x = (max(us) + min(us)) / 2 / w
    cam.shift_y = (max(vs) + min(vs)) / 2 / w
    cam.clip_end = 5000
    cam.ortho_scale = w    # unused by a perspective camera: what render_amp.py's face sizes are measured by
    ob = bpy.data.objects.new("cam", cam)
    bpy.context.collection.objects.link(ob)
    ob.location = eye
    ob.rotation_euler = (math.pi / 2, 0, 0)
    scene.camera = ob
    scene.render.resolution_x = ra.WIDTH_PX
    scene.render.resolution_y = int(round(ra.WIDTH_PX * h / w))
    return ob


BUILDERS = {"head": (HEAD, build_head), "combo": (COMBO, build_combo), "cab": (CAB, build_cab),
            "stack": (STACK, build_stack)}


def compose(out, mid, bg=(10, 10, 12)):
    """What the plugin shows: the render, its pointers at a few settings, the lamp lit"""
    from PIL import Image
    im = Image.open(os.path.join(out, f"studio-{mid}.webp")).convert("RGBA")
    face = os.path.join(out, f"studio-{mid}.json")
    if os.path.exists(face):
        with open(face) as f:
            info = json.load(f)
        on = Image.open(os.path.join(out, f"studio-{mid}-on.webp")).convert("RGBA")
        x, y, w, h = info["on"] if "on" in info else info["on_box"]
        on = on.resize((max(1, round(w * im.width)), max(1, round(h * im.height))), Image.LANCZOS)
        im.alpha_composite(on, (round(x * im.width), round(y * im.height)))
        ptr = Image.open(os.path.join(out, f"studio-{mid}-pointer.webp")).convert("RGBA")
        size = round(2 * info["pointer"]["half"] * im.width)
        ptr = ptr.resize((size * 2, size * 2), Image.LANCZOS)
        for (_, fx, fy, _), v in zip(info["knobs"], (0.62, 0.5, 0.42, 0.66, 0.35)):
            p = ptr.rotate(135 - 270 * v, Image.BICUBIC).resize((size, size), Image.LANCZOS)
            im.alpha_composite(p, (round(fx * im.width - size / 2), round(fy * im.height - size / 2)))
    back = Image.new("RGBA", (im.width + 80, im.height + 80), (*bg, 255))
    back.alpha_composite(im, (40, 40))
    path = os.path.join(out, f"{mid}-shown.png")
    back.convert("RGB").save(path)
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("which", nargs="*")
    ap.add_argument("--out", default="studio-renders")
    ap.add_argument("--samples", type=int, default=48)
    ap.add_argument("--preview", action="store_true")
    args = ap.parse_args()
    out = args.out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    cache = os.path.join(out, "cache")
    tex = make_textures(cache)
    ra.studio, ra.lamp_material = studio, lamp_material
    for mid in args.which or list(BUILDERS):
        spec, build = BUILDERS[mid]
        ra.WIDTH_PX = spec["px"]
        name = f"studio-{mid}"
        if mid == "cab":
            import render_lineup as rl
            from PIL import Image
            scene, _ = build(spec, tex, cache)
            studio(scene, None, 0, 0, None)
            rl.setup_render(scene, args, 16)
            png = os.path.join(out, f"{name}.png")
            ra.render(scene, png)
            a = np.asarray(Image.open(png)).astype(np.float32)
            a /= 65535.0 if a.max() > 255 else 255.0
            ys, xs = np.nonzero(a[..., 3] > 0.002)
            a = a[ys.min():ys.max() + 1, xs.min():xs.max() + 1]
            Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA").save(
                os.path.join(out, f"{name}.webp"), "WEBP", quality=94, method=6, exact=True)
        else:
            base, on, ptr, face = ra.render_model(name, spec, args, tex, cache, build)
            ra.finish(name, spec, base, on, ptr, face, out, False, "amp")
        print("rendered", compose(out, mid), flush=True)


if __name__ == "__main__":
    main()
