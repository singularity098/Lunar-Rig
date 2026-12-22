# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The parts the amps and cabinets are built from (owner, 2026-12-22): textures, materials, geometry, the light and the
camera. gear_lineup.py has the lineup, puts the parts together, renders and installs them.

The coverings, cloths and brushed metal are generated (exact repeats, so no seams); the cloth is stretched over its own
baffle and lets the speakers behind it show faintly; corners are stamped caps with their screws, cut to the front's
opening; knobs are turned and fluted, jacks, toggles and the jewel lamp modelled; and the camera is a view camera: raised,
but its image plane parallel to the front, so the top and the handle show while knobs stay round and their pointers turn
in the image plane, as the plugin needs. Units: cm, the front facing -y.
"""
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


def croc(n=1536, cols=11, rows=16, seed=9):
    """A crocodile's belly: rows of rounded tiles, each row's joints its own, wrinkles across them"""
    rng = np.random.default_rng(seed)
    y, x = np.meshgrid((np.arange(n) + 0.5) / n, (np.arange(n) + 0.5) / n, indexing="ij")
    y = (y + (periodic_noise(n, 1, 7, seed + 1) - 0.5) * 0.045) * rows
    x = x + (periodic_noise(n, 1, 9, seed + 2) - 0.5) * 0.05
    r = np.floor(y).astype(int) % rows
    joints = np.sort((np.arange(cols)[None, :] + rng.uniform(-0.27, 0.27, (rows, cols)) + rng.random((rows, 1))) / cols % 1, 1)
    d = np.full((n, n), 9.0)
    for c in range(cols):
        q = np.abs(x - joints[r, c]) % 1
        d = np.minimum(d, np.minimum(q, 1 - q))
    fy = y - np.floor(y)
    e = np.minimum(d * cols * 1.4, np.minimum(fy, 1 - fy))
    h = np.clip(e / 0.2, 0, 1)
    h = np.sqrt(np.clip(1 - (1 - h) ** 2, 0, 1))
    return np.clip(0.86 * h + 0.3 * (periodic_noise(n, 20, 150, seed + 3) - 0.5), 0, 1)


def snake(n=1200, cols=30, rows=20):
    """Overlapping scales, each raised at its lower end"""
    y, x = np.meshgrid((np.arange(n) + 0.5) / n * rows, (np.arange(n) + 0.5) / n * cols, indexing="ij")
    best = np.zeros((n, n))
    for dy in range(-1, 3):
        r = np.floor(y) + dy
        sx = x + 0.5 * (r % 2)
        u = (sx - np.floor(sx) - 0.5) / 0.52
        w = (y - r) / 1.0      # from the scale's own top
        inside = np.abs(u) ** 1.7 + np.abs(w / 1.05) ** 2.2
        h = np.where((w > -1) & (inside < 1), (0.35 + 0.65 * np.clip((w + 1) / 2, 0, 1)) * np.clip(1 - inside, 0, 1) ** 0.22, 0)
        best = np.maximum(best, h)
    return np.clip(best + 0.12 * (periodic_noise(n, 80, 300, 61) - 0.5), 0, 1)


def quilt(n=1024, k=26):
    """The British combos' diamond vinyl: a fine lattice of pyramids"""
    y, x = np.meshgrid((np.arange(n) + 0.5) / n * k, (np.arange(n) + 0.5) / n * k, indexing="ij")
    a, b = np.abs((x + y) % 1 - 0.5), np.abs((x - y) % 1 - 0.5)
    h = 1 - np.maximum(a, b) * 2
    return np.clip(0.9 * np.clip(h * 1.8, 0, 1) + 0.15 * (periodic_noise(n, 60, 250, 71) - 0.5), 0, 1)


def lattice(n=1024, k=8):
    """The British combos' cloth: thin light diamonds over a dark weave"""
    c, h, o = weave([(0.017, 0.017, 0.018)] * 64, [(0.013, 0.013, 0.014)] * 64, jitter=0.2)
    y, x = np.meshgrid((np.arange(n) + 0.5) / n * k, (np.arange(n) + 0.5) / n * k, indexing="ij")
    d = np.minimum(np.abs((x + y * 0.5) % 1 - 0.5), np.abs((x - y * 0.5) % 1 - 0.5))
    line = np.clip((0.045 - d) / 0.02, 0, 1)[..., None]
    return srgb(c * (1 - line) + line * 0.075 * (0.3 + 0.7 * h[..., None])), h, o * (1 - line[..., 0])


def punched(n=1024, cols=14, rows=16):
    """A steel sheet with round holes, close packed: (colour, height, open)"""
    y, x = np.meshgrid((np.arange(n) + 0.5) / n * rows, (np.arange(n) + 0.5) / n * cols, indexing="ij")
    d = np.full((n, n), 9.0)
    for dy in (-1, 0, 1):
        r = np.floor(y) + dy
        sx = x - 0.5 * (r % 2)
        d = np.minimum(d, np.hypot(sx - np.floor(sx) - 0.5, (y - r - 0.5) * 0.875))
    rim = np.clip((d - 0.36) / 0.07, 0, 1)
    return np.full((n, n, 3), 0.27) * rim[..., None], rim, np.clip((0.375 - d) / 0.03, 0, 1)


def wire(n=1024, k=18):
    """Woven wire on the bias: (colour, height, open)"""
    y, x = np.meshgrid((np.arange(n) + 0.5) / n * k, (np.arange(n) + 0.5) / n * k, indexing="ij")
    u, w = x + y, x - y
    a, b = np.abs(u % 1 - 0.5), np.abs(w % 1 - 0.5)
    r = 0.17
    ha = np.sqrt(np.clip(1 - (a / r) ** 2, 0, 1)) * (0.7 + 0.3 * np.cos(np.pi * (np.floor(u) + w + 0.5)))
    hb = np.sqrt(np.clip(1 - (b / r) ** 2, 0, 1)) * (0.7 - 0.3 * np.cos(np.pi * (np.floor(w) + u + 0.5)))
    h = np.maximum(ha, hb)
    return np.repeat((0.12 + 0.2 * h)[..., None], 3, -1), h, np.clip((0.12 - h) / 0.12, 0, 1)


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

    # the coverings: heights only
    need("levant", lambda: (None, levant(), None))
    need("croc", lambda: (None, croc(), None))
    need("snake", lambda: (None, snake(), None))
    need("quilt", lambda: (None, quilt(), None))
    need("carpet", lambda: (None, np.clip(0.5 + 1.5 * (periodic_noise(1024, 70, 330, 31) - 0.5)
                                          + 0.6 * (periodic_noise(1024, 6, 40, 32) - 0.5), 0, 1), None))
    need("paint", lambda: (None, np.clip((periodic_noise(1024, 25, 90, 41) - 0.44) * 4, 0, 1), None))
    need("grain", lambda: (None, np.clip(0.5 + 1.2 * (periodic_noise(1024, 8, 300, 51, stretch=(1.0, 26.0)) - 0.5)
                                         + 0.5 * (periodic_noise(1024, 2, 9, 52, stretch=(1.0, 5.0)) - 0.5), 0, 1), None))
    # the cloths, black to charcoal (owner, 2026-12-22): linear colours of their threads
    v = lambda x: (x, x, x * 1.04)
    rng = np.random.default_rng(11)
    jut = [tuple(np.array(v(0.024)) * f) for f in rng.uniform(0.45, 1.7, 80)]
    need("jute", lambda: cloth(jut, jut[::-1], basket=1, jitter=0.35))
    need("ash", lambda: cloth([v(0.006)] * 112, [v(0.006)] * 112, basket=2, jitter=0.18,     # salt and pepper, burnt
                              dyed=[(0.22, v(0.006)), (0.42, v(0.03)), (0.36, v(0.105))]))
    need("graphite", lambda: cloth([v(0.075), v(0.075), v(0.03), v(0.075), v(0.075), v(0.012)] * 16,  # ribbed lurex
                                   [v(0.07), v(0.03)] * 48, basket=1, flecks=0.12, jitter=0.16))
    need("stripe", lambda: cloth(([v(0.012)] * 9 + [v(0.085)] * 2 + [v(0.012)] + [v(0.05)]) * 8, [v(0.013)] * 104,
                                 basket=1, jitter=0.16))
    need("basket", lambda: cloth([v(0.034)] * 72, [v(0.021)] * 72, basket=3, jitter=0.16))
    need("lattice", lambda: lattice())
    # what isn't cloth: a punched steel sheet, and woven wire
    need("punched", lambda: punched())
    need("wire", lambda: wire())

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


def vinyl(tex, color, tile=12.0, bump=0.8, name="levant", rough=(0.72, 0.36), depth=0.035, coat=0.0):
    """A covering: a colour over one of the generated heights, duller in its creases"""
    m = ra.principled("vinyl", hx(color), roughness=0.5, coat=coat)
    b, nt = ra.bsdf(m), m.node_tree
    b.inputs["Specular IOR Level"].default_value = 0.42
    t = tile_node(m, tex[name][1], tile)
    ra.bump_from(m, t.outputs["Color"], bump, depth)
    nt.links.new(ramp(nt, t.outputs["Color"], 0.1, 0.9, *rough), b.inputs["Roughness"])
    return m


def cloth_material(tex, name, tile, open_=0.10, holes=0.75, sheen=0.25, metal=False):
    """A grille cloth: its threads' colour and height, and see-through at its holes (and a little all over)"""
    m = ra.principled("cloth", (0, 0, 0), roughness=0.4 if metal else 0.72, metallic=1.0 if metal else 0.0)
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
        self.nickel = p("nickel", (0.26, 0.265, 0.28), metallic=1.0, roughness=0.15)       # black nickel: dark, bright edges
        self.gunmetal = p("gunmetal", (0.085, 0.088, 0.095), metallic=1.0, roughness=0.3)
        self.gasket = p("gasket", hx("7c7c7c"), roughness=0.85)
        self.black = p("black_plastic", hx("060606"), roughness=0.32, coat=0.2)
        self.satin = p("black_satin", hx("050505"), roughness=0.5)
        self.rubber = p("rubber", hx("080808"), roughness=0.75)
        self.hole = p("hole", (0.001, 0.001, 0.001), roughness=0.95)
        self.cone = p("cone", hx("626263"), roughness=0.8)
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
                         (r * 1.0, 0.05)], x, y, z, mats.nickel, cap1=False)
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


def knob(style, x, y, z, r, mats, tex, head, line="f2f2ee", cap="3c3d40"):
    """A knob, and its pointer, which the plugin turns"""
    ink = ra.principled("pointer", hx(line), roughness=0.45)
    if style == "capped":      # the British one: a fluted black body on a flared skirt, a spun metal cap
        top = 2.0
        lathe("knob", [(r * 1.0, 0.05), (r * 1.0, 0.3), (r * 0.92, 0.5), (r * 0.86, 0.7), (r * 0.82, 1.7),
                       (r * 0.78, 1.86), (r * 0.7, 1.9)], x, y, z, mats.black, flute=(28, 0.06, 0.6, 1.75), auto=40)
        cap = ra.spun_material("knob_cap", hx(cap), roughness=0.24)
        nt = cap.node_tree      # its rings about our lathe's axis, y (render_amp.py's cylinders have it along z)
        sep = next(n for n in nt.nodes if n.type == "SEPXYZ")
        comb = next(n for n in nt.nodes if n.type == "COMBXYZ")
        nt.links.new(sep.outputs["Z"], comb.inputs["Y"])
        lathe("knob_cap", [(r * 0.62, 1.84), (r * 0.62, 1.95), (r * 0.58, top)], 0, 0, 0, cap).location = (x, y, z)
        p0, p1, w = r * 0.12, r * 0.58, 0.14
    elif style == "skirted":   # the American one: a wide skirt, a slim fluted grip, a white line down both
        top = 1.95
        lathe("knob_skirt", [(r * 1.0, 0.08), (r * 1.0, 0.2), (r * 0.95, 0.3), (r * 0.7, 0.52), (r * 0.62, 0.62)],
              x, y, z, mats.black, auto=30)
        lathe("knob_grip", [(r * 0.6, 0.5), (r * 0.56, 1.7), (r * 0.53, 1.84), (r * 0.46, 1.92), (r * 0.44, 1.88)],
              x, y, z, mats.black, flute=(18, 0.09, 0.45, 1.75), auto=40)
        lathe("knob_disc", [(r * 0.44, 1.86), (r * 0.43, 1.9)], x, y, z, mats.gunmetal)
        # the line on the skirt; the pointer's own plane is the front of the disc
        p0, p1, w = r * 0.1, r * 0.5, 0.13
        ln = plate("pointer_skirt", 0.13, r * 0.3, 0.05, y - 0.3, y - 0.47, x, z + r * 0.79, ink, 0.01)
        ln.rotation_euler = (0, 0, 0)
    elif style == "metal":     # machined from the bar: a straight knurled side, a bright chamfer, a spun face
        top = 1.75
        lathe("knob", [(r * 0.98, 0.05), (r * 0.98, 1.6)], x, y, z, mats.gunmetal, flute=(48, 0.05, 0.25, 1.45), auto=40)
        lathe("knob_edge", [(r * 0.98, 1.58), (r * 0.9, 1.71)], x, y, z, mats.nickel, cap1=False)
        face = ra.spun_material("knob_face", hx("3a3c40"), roughness=0.3)
        nt = face.node_tree
        sep = next(n for n in nt.nodes if n.type == "SEPXYZ")
        comb = next(n for n in nt.nodes if n.type == "COMBXYZ")
        nt.links.new(sep.outputs["Z"], comb.inputs["Y"])
        lathe("knob_face", [(r * 0.9, 1.7), (r * 0.88, top)], 0, 0, 0, face).location = (x, y, z)
        p0, p1, w = r * 0.3, r * 0.82, 0.16
    elif style == "domed":     # a smooth soft-touch dome on a thin skirt
        top = 1.8
        lathe("knob", [(r, 0.05), (r, 0.22), (r * 0.93, 0.32), (r * 0.84, 0.4), (r * 0.8, 1.3), (r * 0.74, 1.6),
                       (r * 0.6, 1.74), (r * 0.3, 1.79)], x, y, z, mats.satin, auto=40)
        p0, p1, w = r * 0.16, r * 0.66, 0.17
    else:                      # "ribbed": a chunky black grip with a chrome ring at its foot, a painted line
        top = 1.9
        lathe("knob_ring", [(r * 1.02, 0.02), (r * 1.02, 0.28), (r * 0.96, 0.36)], x, y, z, mats.nickel)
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


# ---- a scene --------------------------------------------------------------------------------------------------------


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
                 mark_r=0.55, cap="3c3d40", label_ink=None):
        """The five knobs, evenly from x0 to x1, with their scales and names"""
        self.head.knob_radius = r
        label_z = label_z if label_z is not None else zc + r + 1.85
        for i, lab in enumerate(spec["labels"]):
            x = x0 + (x1 - x0) * i / 4
            knob(style, x, face, zc, r, self.m, self.tex, self.head, line=line or "f2f2ee", cap=cap)
            scale_marks(x, face - 0.004, zc, r + mark_r, self.label, ink, numbers)
            ra.text(lab, self.label, label_size, x, face - 0.004, label_z, label_ink or ink, spacing=1.08)

    def power(self, spec, xs, face, zc, ink, label_z, lamp_r=0.72, size=0.62):
        """The jewel, standby and power, at xs"""
        jewel(xs[0], face, zc, lamp_r, spec, self.m, self.head)
        for x, lab in zip(xs[1:], ("STANDBY", "POWER") if len(xs) > 2 else ("POWER",)):
            bat_toggle(x, face, zc, self.m, self.head)
            ra.text(lab, self.label, size, x, face - 0.004, label_z, ink, spacing=1.06)
        self.head.switch = ((xs[-1], face - 1.0, zc), 1.5)
        self.head.on_box = (xs[0] - 2.4, zc - 2.9, xs[-1] + 1.7, zc + 2.3)
        self.head.face_y = face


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
