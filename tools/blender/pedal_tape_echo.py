# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The Tape Echo's pedal (apedal-56), modelled on its own rather than by gear_alien.py (owner, 2026-12-22): two tape reels
in a window, circuit traces that light, spun knobs with dots round them. Units: cm; x right, z up, the face toward -y.

    python3 tools/blender/pedal_tape_echo.py install OUTDIR [--samples N] [--compose]   # into the plugin
    python3 tools/blender/pedal_tape_echo.py front|hero OUT.png [--width PX] [--samples N]   # a picture to look at

install renders three passes at twice the size: everything unlit (the image), everything lit, and one knob's pointer
alone; what lighting adds, with its bloom, becomes the LED's "-glow" part and the "-lights" part (all the rest), divided
by the LED's colour, which the UI multiplies back. --compose only makes the images again from OUTDIR's passes.
Needs bpy, Pillow, NumPy and fontTools (pip install bpy pillow numpy fonttools).
"""
import argparse, math, os, sys
from types import SimpleNamespace
import bpy, bmesh
from mathutils import Vector
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import render_amp as ra

ap = argparse.ArgumentParser()
ap.add_argument("view", choices=["install", "front", "hero"])
ap.add_argument("out")
ap.add_argument("--width", type=int, default=700)
ap.add_argument("--samples", type=int, default=48)
ap.add_argument("--compose", action="store_true")
args = ap.parse_args()
VIEW, OUT, SAMPLES = args.view, os.path.abspath(args.out), args.samples
INSTALL = VIEW == "install"
MID, LED, INK = "apedal-56", "3aa8ff", "c8d8ec"
PX_CM = 100                      # the installed image's pixels per cm (rendered at twice that)
VIEW_W, VIEW_H = 8.6, 13.4       # what the front camera sees, cm
WIDTH = round(VIEW_W * PX_CM * 2) if INSTALL else args.width
os.makedirs(OUT if INSTALL else os.path.dirname(OUT), exist_ok=True)
CACHE = os.path.join(OUT if INSTALL else os.path.dirname(OUT), "cache"); os.makedirs(CACHE, exist_ok=True)
W, L, T = 6.8, 12.2, 3.6
FACE = -T / 2            # the enclosure's front
PLATE = FACE + 0.10      # the inset faceplate
CYAN = (0.0, 0.42, 1.0)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
pi = math.pi

# ---- materials
def mat(name, col, metal=0.0, rough=0.5, coat=0.0, aniso=0.0, bump=None, spec=0.5):
    m = ra.principled(name, col, metal, rough, coat)
    b, nt = ra.bsdf(m), m.node_tree
    b.inputs["Specular IOR Level"].default_value = spec
    if aniso:
        b.inputs["Anisotropic"].default_value = aniso
        t = nt.nodes.new("ShaderNodeTangent"); t.direction_type = "RADIAL"; t.axis = "Y"
        nt.links.new(t.outputs[0], b.inputs["Tangent"])
    if bump:
        scale, strength, dist, stretch = bump
        c = nt.nodes.new("ShaderNodeTexCoord"); mp = nt.nodes.new("ShaderNodeMapping")
        mp.inputs["Scale"].default_value = stretch
        n = nt.nodes.new("ShaderNodeTexNoise"); n.inputs["Scale"].default_value = scale
        n.inputs["Detail"].default_value = 4
        nt.links.new(c.outputs["Object"], mp.inputs[0]); nt.links.new(mp.outputs[0], n.inputs["Vector"])
        ra.bump_from(m, n.outputs[0], strength, dist)
    return m

GLOWS = []   # everything that lights

def glow(name, strength, col=CYAN):
    m = ra.principled(name, (0.012, 0.045, 0.075), roughness=0.4)
    b = ra.bsdf(m)
    b.inputs["Emission Color"].default_value = (*col, 1); b.inputs["Emission Strength"].default_value = strength
    GLOWS.append(b)
    return m

def pane(name):
    """Clear glass without refraction: see-through, with a faint reflection"""
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree; nt.nodes.clear()
    o, mix = nt.nodes.new("ShaderNodeOutputMaterial"), nt.nodes.new("ShaderNodeMixShader")
    tr, gl = nt.nodes.new("ShaderNodeBsdfTransparent"), nt.nodes.new("ShaderNodeBsdfGlossy")
    fr = nt.nodes.new("ShaderNodeFresnel"); fr.inputs[0].default_value = 1.35
    gl.inputs["Roughness"].default_value = 0.02
    for a, b in ((fr.outputs[0], mix.inputs[0]), (tr.outputs[0], mix.inputs[1]), (gl.outputs[0], mix.inputs[2]),
                 (mix.outputs[0], o.inputs[0])): nt.links.new(a, b)
    return m

coat_m  = mat("powder", (0.0028, 0.0045, 0.011), 0.25, 0.36, 0.35, bump=(26, 0.22, 0.012, (1, 1, 1)))
plate_m = mat("plate", (0.0085, 0.0155, 0.036), 0.9, 0.36, bump=(14, 0.16, 0.006, (22, 1, 0.35)))
edge_m  = mat("edge", (0.30, 0.42, 0.58), 1.0, 0.20)
steel   = mat("steel", (0.62, 0.64, 0.68), 1.0, 0.20)
satin   = mat("satin", (0.50, 0.52, 0.56), 1.0, 0.33, aniso=0.75)
black_m = mat("blackmetal", (0.030, 0.032, 0.038), 1.0, 0.30)
spun    = mat("spun", (0.050, 0.055, 0.070), 1.0, 0.30, aniso=0.85)
reel_m  = mat("reel", (0.46, 0.49, 0.54), 1.0, 0.30, aniso=0.8)
tape_m  = mat("tape", (0.040, 0.020, 0.012), 0.2, 0.30, 0.3, aniso=0.7)
dark    = mat("dark", (0.004, 0.005, 0.008), 0.0, 0.55)
rubber  = mat("rubber", (0.008, 0.008, 0.009), 0.0, 0.6)
ring_g, line_g, dot_g, ptr_g = glow("ring", 1.7), glow("line", .75), glow("dot", 1.3), glow("ptr", 1.7)
glass   = pane("glass")

# ---- geometry
def finish(bm, name, m, loc=(0, 0, 0), angle=38):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    ob = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(ob); ob.location = loc
    me.materials.append(m)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.select_all(action="DESELECT"); ob.select_set(True)
    bpy.ops.object.shade_auto_smooth(angle=math.radians(angle))
    return ob

def rrect(hw, hh, r, seg=14):
    r = min(r, hw, hh); pts = []
    for cx, cz, a in ((hw - r, hh - r, 0), (r - hw, hh - r, 90), (r - hw, r - hh, 180), (hw - r, r - hh, 270)):
        pts += [(cx + r * math.cos(math.radians(a + 90 * i / seg)), cz + r * math.sin(math.radians(a + 90 * i / seg)))
                for i in range(seg + 1)]
    return pts

def loft(name, rings, m, cx, cz, caps=(True, True), angle=38):
    """Rounded rectangles (half width, half height, corner radius, y) joined back to front"""
    bm = bmesh.new(); vs = [[bm.verts.new((x, y, z)) for x, z in rrect(w, h, r)] for w, h, r, y in rings]
    n = len(vs[0])
    for a, b in zip(vs, vs[1:]):
        for i in range(n): bm.faces.new((a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]))
    if caps[0]: bm.faces.new(vs[0])
    if caps[1]: bm.faces.new(vs[-1])
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    return finish(bm, name, m, (cx, 0, cz), angle)

def lathe(name, prof, m, x, y, z, n=128, axis="y", ripple=None, angle=38):
    """A profile of (radius, height above y toward the viewer) spun; ripple(h, k) scales the k-th column's radius"""
    bm = bmesh.new(); rows = []
    for r, h in prof:
        if r <= 1e-6: rows.append([bm.verts.new((0, -h, 0))]); continue
        row = []
        for k in range(n):
            q = r * (ripple(r, h, k) if ripple else 1); a = 2 * pi * k / n
            row.append(bm.verts.new((q * math.cos(a), -h, q * math.sin(a))))
        rows.append(row)
    for a, b in zip(rows, rows[1:]):
        for k in range(n):
            j = (k + 1) % n
            f = [a[k % len(a)], a[j % len(a)], b[j % len(b)], b[k % len(b)]]
            f = list(dict.fromkeys(f))
            if len(f) > 2: bm.faces.new(f)
    ob = finish(bm, name, m, (x, y, z), angle)
    if axis == "x+": ob.rotation_euler = (0, 0, pi / 2)
    if axis == "x-": ob.rotation_euler = (0, 0, -pi / 2)
    if axis == "z": ob.rotation_euler = (-pi / 2, 0, 0)
    return ob

def fillet(r0, h0, r1, h1, k=5):
    """A convex quarter round from (r0,h0) up and in to (r1,h1)"""
    return [(r1 + (r0 - r1) * math.cos(pi / 2 * i / k), h0 + (h1 - h0) * math.sin(pi / 2 * i / k)) for i in range(k + 1)]

def hexnut(name, R, h, m, x, y, z, axis="y", rot=0.0):
    """A nut with chamfered corners"""
    def rip(r, hh, k):
        a = 2 * pi * k / 120 + rot; s = pi / 3
        flat = math.cos(pi / 6) / math.cos((a % s) - pi / 6)
        return min(1.0, flat * R / r)
    return lathe(name, [(0, 0), (R, 0), (R, h * 0.90), (R * 0.955, h), (0, h)], m, x, y, z, 120, axis, rip, 25)

def line(pts, y, m, w, cyclic=False):
    ob = ra.poly_curve("line", [pts], y, m, bevel=w, cyclic=cyclic); ob.scale = (1, 1, 0.35); return ob

def trace(pts, w=0.022):
    line(pts, PLATE + w * .6, dark, w * 2.3); line(pts, PLATE - 0.004, line_g, w)

def arc(cx, cz, r, a0, a1, n=48):
    return [(cx + r * math.cos(a0 + (a1 - a0) * i / n), cz + r * math.sin(a0 + (a1 - a0) * i / n)) for i in range(n + 1)]

# ---- enclosure: one casting, its lip turned over into the inset faceplate
hw, hh, R = W / 2, L / 2, 0.62
rings = [(hw - .12, hh - .12, R - .1, T / 2), (hw, hh, R, T / 2 - .12), (hw, hh, R, FACE + .42)]
for i in range(1, 10):
    a = pi / 2 * i / 9; d = 0.34 * (1 - math.cos(a)); rings.append((hw - d, hh - d, R - d * .5, FACE + .42 - .42 * math.sin(a)))
rings += [(hw - .40, hh - .40, .42, FACE), (hw - .425, hh - .425, .40, FACE + .02)]
loft("body", rings, coat_m, 0, hh, (True, False))
loft("lip", [(hw - .422, hh - .422, .40, FACE + .012), (hw - .455, hh - .455, .37, FACE + .045)], edge_m, 0, hh, (False, False))
loft("lipwall", [(hw - .455, hh - .455, .37, FACE + .045), (hw - .455, hh - .455, .37, PLATE + .05)], dark, 0, hh, (False, False))

# the faceplate, with the window cut out of it
WX, WZ, WR, WC = 2.62, 1.30, 0.62, 5.28
cu = ra.poly_curve("plate", [[(x, z + hh) for x, z in rrect(hw - .47, hh - .47, .36)],
                             [(x, z + WC) for x, z in rrect(WX, WZ, WR)]], PLATE + .03, plate_m, fill=True, extrude=.03)

# ---- the window: bezel, the well behind it, reels, tape path, glass
loft("bezel", [(WX - .02, WZ - .02, WR - .02, PLATE + .25), (WX - .02, WZ - .02, WR - .02, PLATE - .05), (WX + .01, WZ + .01, WR, PLATE - .10),
               (WX + .10, WZ + .10, WR + .1, PLATE - .10), (WX + .145, WZ + .145, WR + .14, PLATE - .065),
               (WX + .145, WZ + .145, WR + .14, PLATE + .02)], black_m, 0, WC, (False, False), 25)
FLOOR = PLATE + 0.85
loft("well", [(WX, WZ, WR, PLATE + .05), (WX, WZ, WR, FLOOR - .1), (WX - .1, WZ - .1, WR - .1, FLOOR)], black_m, 0, WC, (False, True))
loft("glass", [(WX - .02, WZ - .02, WR, PLATE - .01), (WX - .03, WZ - .03, WR, PLATE - .02)], glass, 0, WC, (False, True))

RZ, RX, RR = WC + .17, 1.33, 1.02
def torus(R1, r, x, y, z, m):
    bpy.ops.mesh.primitive_torus_add(major_radius=R1, minor_radius=r, major_segments=128, minor_segments=14, location=(x, y, z),
                                     rotation=(pi / 2, 0, 0))
    o = ra.named("torus", m); bpy.ops.object.shade_smooth(); return o

def reel(x, pack, rot):
    torus(RR + .045, .030, x, FLOOR - .10, RZ, ring_g)
    lathe("back", [(0, 0), (RR, 0), (RR, .05), (0, .05)], black_m, x, FLOOR - .16, RZ)
    lathe("pack", [(0, 0), (pack, 0), (pack, .2), (.3, .2), (.3, 0)], tape_m, x, FLOOR - .21, RZ)
    for i in range(7):   # the wind isn't perfectly even
        r = .42 + (pack - .45) * (i + .5) / 7 + .02 * math.sin(i * 5 + x)
        torus(r, .006, x, FLOOR - .411, RZ, tape_m)
    out = [arc(0, 0, RR, 0, 2 * pi, 128)[:-1]]     # the flange: three big cut-outs and three small holes
    for k in range(3):
        a = rot + k * 2 * pi / 3; h = math.radians(41); ri, ro, c = .40, .86, .09
        q = arc(0, 0, ro, a - h + .10, a + h - .10, 24) + arc(0, 0, ro - c, a + h, a + h, 0 or 1) \
            + arc(0, 0, ri + c, a + h - .06, a + h - .06, 1) + arc(0, 0, ri, a + h - .26, a - h + .26, 16) \
            + arc(0, 0, ri + c, a - h + .06, a - h + .06, 1) + arc(0, 0, ro - c, a - h, a - h, 1)
        out.append(q)
        b = a + pi / 3
        out.append(arc(.70 * math.cos(b), .70 * math.sin(b), .055, 0, 2 * pi, 24)[:-1])
    f = ra.poly_curve("flange", out, FLOOR - .47, reel_m, bevel=.010, fill=True, extrude=.018)
    f.location.x, f.location.z = x, RZ
    lathe("hub", [(.33, 0)] + fillet(.33, .05, .30, .08, 3) + [(.20, .08), (.19, .06), (.19, .02), (0, .02)], black_m, x, FLOOR - .48, RZ)
    torus(.245, .012, x, FLOOR - .562, RZ, ptr_g)
    for k in range(3):   # the spindle's three lugs
        a = rot + pi / 3 + k * 2 * pi / 3
        b = ra.box("lug", (.055, .10, .13), (x + .125 * math.cos(a), FLOOR - .53, RZ + .125 * math.sin(a)), .015, steel, 2)
        b.rotation_euler = (0, pi / 2 - a, 0)
    lathe("spindle", [(.10, 0)] + fillet(.10, .08, .0, .13, 5), steel, x, FLOOR - .48, RZ, 48)
reel(-RX, .92, .42); reel(RX, .66, 1.13)

def roller(x, z, r=.115):
    lathe("roller", [(r, 0), (r, .30), (r + .03, .30), (r + .03, .35), (r * .6, .38), (0, .38)], steel, x, FLOOR - .1, z, 64)
GX, GZ = 2.32, WC - 1.0
roller(-GX, GZ); roller(GX, GZ)
def ribbon(pts, y0, y1, m):
    bm = bmesh.new(); vs = [[bm.verts.new((x, y, z)) for x, z in pts] for y in (y0, y1)]
    for i in range(len(pts) - 1): bm.faces.new((vs[0][i], vs[0][i + 1], vs[1][i + 1], vs[1][i]))
    ob = finish(bm, "ribbon", m); s = ob.modifiers.new("s", "SOLIDIFY"); s.thickness = .022; return ob
tape_edge = mat("tapeedge", (.10, .05, .03), .3, .3, .4)
base = GZ - .125
ribbon([(-RX - .915, RZ - .1), (-GX - .125, GZ + .1)] + arc(-GX, GZ, .125, pi, 1.5 * pi, 10) + [(-.5, base), (.5, base)]
       + arc(GX, GZ, .125, 1.5 * pi, 2 * pi, 10) + [(RX + .655, RZ - .1)], FLOOR - .26, FLOOR - .42, tape_edge)
# the heads, on their block between the reels
ra.box("block", (1.02, .22, .34), (0, FLOOR - .13, GZ + .13), .05, black_m, 3)
for i, x in enumerate((-.32, 0, .32)):
    lathe("head", [(0, 0), (.125, 0), (.125, .20)] + fillet(.125, .20, .105, .22, 3) + [(0, .22)], steel, x, FLOOR - .22, GZ + .07, 48)
    ra.box("gap", (.022, .02, .15), (x, FLOOR - .445, GZ + .06), 0, ptr_g if i == 1 else dark)
WELL = []
# a spot of light in the well, so what's in it reads
for x in (-RX, RX):
    d = bpy.data.lights.new("well", "POINT"); d.energy = 7; WELL.append(d); d.color = (.25, .7, 1); d.shadow_soft_size = .3
    o = bpy.data.objects.new("well", d); o.location = (x * .15, FLOOR - .62, WC + .95); bpy.context.collection.objects.link(o)

# ---- knobs
KZ, KX, KR = 10.52, (-1.87, 0, 1.87), .62
POINTERS = []
DOTS = KR + .165   # the radius the dots sit at (the UI lights them: AmpSprites::dots)
def knob(x, value):
    a = math.radians(225 - 270 * value)
    lathe("shadow", [(0, 0), (KR + .05, 0), (KR + .05, .015), (0, .015)], dark, x, PLATE, KZ)
    n = 288
    def knurl(r, h, k): return 1 - (.035 * (.5 + .5 * math.cos(2 * pi * k / 6)) if .10 < h < .93 and r > .5 else 0)
    lathe("knob", [(KR - .02, .03), (KR, .05), (KR, .085), (KR, .11), (KR, .92), (KR, .94)], black_m, x, PLATE, KZ, n, ripple=knurl, angle=22)
    lathe("chamfer", [(KR, .94), (KR, .955), (KR - .065, 1.02)], steel, x, PLATE, KZ, 160, angle=20)
    lathe("cap", [(KR - .065, 1.02), (KR - .09, 1.02), (KR - .105, 1.005), (.0, .985)], spun, x, PLATE, KZ, 160)
    if INSTALL and x == KX[0]: a = pi / 2   # the pointer part points up; the UI turns it
    p = ra.box("pointer", (.062, .03, .36), (x + .345 * math.cos(a), PLATE - 1.0, KZ + .345 * math.sin(a)), .012, ptr_g, 2)
    p.rotation_euler = (0, pi / 2 - a, 0); POINTERS.append(p)
    for i in range(11):
        t = math.radians(225 - 27 * i); r = DOTS
        on = not INSTALL and i / 10 <= value + .01
        big = i in (0, 5, 10)
        c = (x + r * math.cos(t), KZ + r * math.sin(t))
        lathe("tick", [(0, 0), (.034 if big else .024, 0), (.024 if big else .016, .012), (0, .012)],
              dot_g if on else edge_m, c[0], PLATE - .001, c[1], 20)
for x, v in zip(KX, (.62, .45, .35)): knob(x, v)

# ---- LED: a turned bezel and a lens with depth
LZ = 8.47
lathe("ledbezel", [(.25, 0), (.25, .05)] + fillet(.25, .05, .20, .10, 4) + [(.165, .10), (.15, .03)], steel, 0, PLATE, LZ)
led = glow("led", 1.9, (0.0, .36, 1.0)); ra.bsdf(led).inputs["Coat Weight"].default_value = 1
lathe("led", [(.15, .02)] + [(.15 * math.cos(pi / 2 * i / 10), .05 + .10 * math.sin(pi / 2 * i / 10)) for i in range(11)], led, 0, PLATE, LZ, 64)

# ---- footswitch
SZ = 2.50
lathe("washer", [(.93, 0), (.93, .04), (.90, .07), (.5, .07)], spun, 0, PLATE, SZ)
hexnut("nut", .80, .30, steel, 0, PLATE - .07, SZ, rot=pi / 6)
def thr(z0, z1, r, p=.055):
    out = []; h = z0
    while h < z1: out += [(r, h), (r - .02, h + p / 2)]; h += p
    return out
lathe("bush", thr(.36, .62, .50) + [(.50, .63), (.47, .66), (.38, .66)], steel, 0, PLATE, SZ, 96, angle=15)
lathe("stomp", [(.385, .60), (.385, 1.12)] + fillet(.385, 1.12, .33, 1.18, 6) + [(.20, 1.195), (0, 1.20)], satin, 0, PLATE, SZ, 128)
torus(1.10, .017, 0, PLATE - .002, SZ, line_g); torus(1.10, .045, 0, PLATE + .038, SZ, dark)

# ---- the traces: from the window down to the switch, and up beside the title
for s in (-1, 1):
    trace([(s * 1.10, SZ), (s * 1.62, SZ), (s * 2.12, SZ + .50), (s * 2.12, WC - WZ - .145)])
    trace([(s * 1.86, SZ - .42), (s * 2.42, SZ + .14), (s * 2.42, WC - WZ - .06)], .013)
    lathe("via", [(0, 0), (.06, 0), (.045, .015), (0, .015)], dot_g, s * 1.86, PLATE, SZ - .42, 24)
    trace([(s * .25, LZ), (s * 1.0, LZ), (s * 1.25, LZ + .25), (s * 1.87, LZ + .25)], .013)
    lathe("via", [(0, 0), (.06, 0), (.045, .015), (0, .015)], dot_g, s * 1.87, PLATE, LZ + .25, 24)

# ---- socket screws in the plate's corners
for x in (-1, 1):
    for z in (.88, L - .88):
        X = x * (hw - .84)
        lathe("sink", [(.185, 0), (.185, .006), (0, .006)], dark, X, PLATE, z, 48)
        lathe("screw", [(.155, 0), (.155, .05)] + fillet(.155, .05, .125, .08, 3) + [(.075, .08)], steel, X, PLATE, z, 48)
        hx = hexnut("socket", .082, .004, dark, X, PLATE - .078, z, rot=.3 + x)

# ---- jacks at the sides, the power socket on top
for s, ax in ((-1, "x-"), (1, "x+")):
    x0 = s * hw; z = 8.15
    lathe("jwasher", [(0, 0), (.62, 0), (.62, .05), (.58, .07), (0, .07)], satin, x0, 0, z, 96, ax)
    hexnut("jnut", .56, .20, steel, x0 + s * .07, 0, z, ax)
    lathe("jbush", [(0, .2)] + thr(.2, .46, .42) + [(.40, .48), (.25, .48), (.25, .2)], steel, x0, 0, z, 96, ax, angle=15)
lathe("dc", [(0, 0), (.62, 0), (.62, .06), (.52, .10), (.52, .34)] + fillet(.52, .34, .46, .40, 3) + [(.33, .40), (.33, 0)], rubber, 0, 0, L, 96, "z")

# ---- name, where the plugin prints it
jost = ra.jost(CACHE, 400)
ink = mat("ink", (.72, .82, .95), 0, .5); ra.bsdf(ink).inputs["Emission Color"].default_value = (.7, .85, 1, 1)
ra.bsdf(ink).inputs["Emission Strength"].default_value = .25
if not INSTALL: ra.text("TAPE ECHO", jost, .50, 0, PLATE - .003, 7.42, ink, spacing=1.32)
for x, t in zip(KX, ("TIME", "FDBK", "MIX") if not INSTALL else ()): ra.text(t, jost, .235, x, PLATE - .003, KZ - .92, ink, spacing=1.2)

# ---- light: softboxes with falloff, seen only in reflections
C = Vector((0, 0, L / 2))
def softbox(loc, w, h, strength, col=(1, 1, 1), aim=C):
    m = bpy.data.materials.new("soft"); m.use_nodes = True; nt = m.node_tree; nt.nodes.clear()
    o, e = nt.nodes.new("ShaderNodeOutputMaterial"), nt.nodes.new("ShaderNodeEmission")
    uv, g = nt.nodes.new("ShaderNodeTexCoord"), nt.nodes.new("ShaderNodeTexGradient"); g.gradient_type = "SPHERICAL"
    mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Location"].default_value = (-1, -1, 0); mp.inputs["Scale"].default_value = (2, 2, 0)
    mr = nt.nodes.new("ShaderNodeMapRange"); mr.inputs["To Min"].default_value = strength * .12; mr.inputs["To Max"].default_value = strength
    mr.inputs["From Max"].default_value = .8
    e.inputs[0].default_value = (*col, 1)
    for a, b in ((uv.outputs["UV"], mp.inputs[0]), (mp.outputs[0], g.inputs[0]), (g.outputs[1], mr.inputs[0]), (mr.outputs[0], e.inputs[1]),
                 (e.outputs[0], o.inputs[0])): nt.links.new(a, b)
    bpy.ops.mesh.primitive_plane_add(size=1, location=loc); ob = ra.named("softbox", m); ob.scale = (w, h, 1)
    ob.rotation_euler = (Vector(aim) - Vector(loc)).to_track_quat("Z", "Y").to_euler(); ob.visible_camera = False
    return ob
softbox((-30, -44, 44), 40, 30, 48, (1, .96, .91))         # key, high left
softbox((36, -20, 14), 12, 44, 30, (.74, .86, 1))          # cool strip, right
softbox((-34, -10, 4), 9, 46, 30, (.82, .9, 1))            # strip, left
softbox((0, 4, 48), 44, 14, 55)                            # the top edge
softbox((-14, -140, 34), 90, 60, 5.5, (.92, .95, 1))         # behind the camera: what flat metal facing it mirrors
softbox((6, -60, -30), 60, 20, 6, (.8, .88, 1))            # a low fill
scene.world = bpy.data.worlds.new("w"); scene.world.use_nodes = True
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (.012, .014, .02, 1)

# ---- camera
cam = bpy.data.cameras.new("cam"); co = bpy.data.objects.new("cam", cam); bpy.context.collection.objects.link(co); scene.camera = co
r = scene.render
if VIEW != "hero":
    cam.type = "ORTHO"; cam.sensor_fit = "HORIZONTAL"; w, h = VIEW_W, VIEW_H
    cam.ortho_scale = w; co.location = (0, -100, 6.3); co.rotation_euler = (pi / 2, 0, 0)
    r.film_transparent = True; r.resolution_x, r.resolution_y = WIDTH, round(WIDTH * h / w)
else:
    for ob, k in zip([o for o in scene.objects if o.name.startswith("softbox")], (.55, 1.3, .45, .8, .5, .6)):
        for n in ob.data.materials[0].node_tree.nodes:
            if n.type == "MAP_RANGE":
                n.inputs["To Min"].default_value *= k; n.inputs["To Max"].default_value *= k
    # lying on a dark table, seen from the player's side
    floor = mat("floor", (.0016, .0018, .0026), 0, .42, spec=.12, bump=(3, .12, .02, (1, 1, 1)))
    bpy.ops.mesh.primitive_plane_add(size=300, location=(0, T / 2 + .12, 0), rotation=(pi / 2, 0, 0)); ra.named("floor", floor)
    for x in (-2.6, 2.6):
        for z in (1, 11): lathe("foot", [(0, 0), (.5, 0), (.5, .13), (0, .13)], rubber, x, T / 2 + .13, z, 48)
    cam.lens = 97; co.location = (17, -31, -13); tgt = Vector((.35, -.1, 5.9))
    co.rotation_euler = (tgt - co.location).to_track_quat("-Z", "Y").to_euler()
    cam.dof.use_dof = True; cam.dof.focus_distance = (Vector((0, PLATE, 5.6)) - co.location).length; cam.dof.aperture_fstop = .9 * 5
    r.resolution_x, r.resolution_y = WIDTH, round(WIDTH * 1.2)

scene.render.engine = "CYCLES"; c = scene.cycles
c.samples = SAMPLES; c.use_denoising = True; c.sample_clamp_indirect = 6; c.max_bounces = 8
c.use_adaptive_sampling = True; c.adaptive_threshold = .015
scene.view_settings.view_transform = "AgX"; scene.view_settings.look = "AgX - Punchy"
r.image_settings.file_format = "PNG"; r.image_settings.color_mode = "RGBA"; r.image_settings.color_depth = "16"


def bloom(size, glow_rgb):
    """The light a lit part throws in the lens: the lights-only pass, blurred at three sizes"""
    import numpy as np
    from PIL import Image, ImageFilter
    im = Image.fromarray((np.clip(glow_rgb, 0, 1) * 255 + .5).astype(np.uint8), "RGB").resize(size, Image.LANCZOS)
    return sum(f * np.asarray(im.filter(ImageFilter.GaussianBlur(size[0] * s))).astype(np.float32) / 255
               for s, f in ((.005, .30), (.016, .28), (.045, .30)))

def load(path, size=None):
    """A 16-bit RGBA PNG, 0..1; scaled down with its colour premultiplied, so its edges stay clean"""
    import numpy as np
    from PIL import Image
    img = bpy.data.images.load(path, check_existing=False); img.colorspace_settings.name = "Non-Color"
    w, h = img.size; a = np.empty(w * h * 4, np.float32); img.pixels.foreach_get(a); a = a.reshape(h, w, 4)[::-1].copy()
    bpy.data.images.remove(img)
    if size and size != (w, h):
        a[..., :3] *= a[..., 3:]
        a = np.dstack([np.asarray(Image.fromarray(a[..., c]).resize(size, Image.LANCZOS)) for c in range(4)])
        a = np.clip(a, 0, 1); a[..., :3] = np.where(a[..., 3:] > 1e-4, a[..., :3] / np.maximum(a[..., 3:], 1e-4), 0)
    return np.clip(a, 0, 1)

def lights_only(path):
    """The pedal's own light and nothing else"""
    boxes = [o for o in scene.objects if o.name.startswith("softbox")]
    for o in boxes: o.hide_render = True
    bg = scene.world.node_tree.nodes["Background"].inputs[1]; bg.default_value = 0
    was = r.resolution_percentage, c.samples; r.resolution_percentage = 50; c.samples = max(12, SAMPLES // 4)
    ra.render(scene, path)
    r.resolution_percentage, c.samples = was; bg.default_value = 1
    for o in boxes: o.hide_render = False

def picture():
    import numpy as np
    from PIL import Image
    ra.render(scene, OUT); lights_only(OUT[:-4] + "-glow.png")
    b = load(OUT); g = load(OUT[:-4] + "-glow.png"); g = g[..., :3] * g[..., 3:]
    b[..., :3] = 1 - (1 - b[..., :3]) * (1 - np.clip(bloom((b.shape[1], b.shape[0]), g), 0, 1))
    Image.fromarray((np.clip(b, 0, 1) * 255 + .5).astype(np.uint8), "RGBA").save(OUT)

def passes():
    p = {k: os.path.join(OUT, f"{k}.png") for k in ("off", "on", "light", "pointer")}
    if args.compose: return p
    for o in POINTERS: o.hide_render = True
    ra.render(scene, p["on"]); lights_only(p["light"])
    was = [b.inputs["Emission Strength"].default_value for b in GLOWS]; well = [d.energy for d in WELL]
    for b in GLOWS: b.inputs["Emission Strength"].default_value = 0
    for d in WELL: d.energy = 0
    ra.render(scene, p["off"])
    for b, v in zip(GLOWS, was): b.inputs["Emission Strength"].default_value = v
    for d, v in zip(WELL, well): d.energy = v
    head = SimpleNamespace(pointers=[[POINTERS[0]]], knob_centres=[(KX[0], PLATE - 1.02, KZ)], knob_radius=KR)
    ra.render_pointer(scene, co, head, p["pointer"])
    return p

def install():
    import numpy as np
    from PIL import Image
    import render_lineup as rl
    p = passes()
    size = (r.resolution_x // 2, r.resolution_y // 2)
    off, on, ptr = load(p["off"], size), load(p["on"], size), load(p["pointer"], size)
    g = load(p["light"]); g = g[..., :3] * g[..., 3:]
    for name, a in (("base", off), ("ptr", ptr)):
        Image.fromarray((a * 255 + .5).astype(np.uint8), "RGBA").save(os.path.join(OUT, name + ".png"))
    def px(x, z): return ((x + VIEW_W / 2) * PX_CM, (6.3 + VIEW_H / 2 - z) * PX_CM)
    lx, ly = px(0, LZ); box = .75 * PX_CM
    face = {"knobs": [px(x, KZ) for x in KX], "pixels": list(size), "switch": (*px(0, SZ), .93 * PX_CM),
            "lamp": (lx, ly, .15 * PX_CM), "knob_radius_px": KR * PX_CM, "on_box": (0, 0, 0, 0), "sliders": [],
            "name_box": (*px(-2.6, 7.42 + .29), *px(2.6, 7.42 - .29))}
    spec = dict(name="", code="", style_tags="", ink=INK, led=LED, lamp="ffffff")
    info = ra.finish(MID, spec, os.path.join(OUT, "base.png"), None, os.path.join(OUT, "ptr.png"), face, OUT, True, "pedal")
    # what lighting adds, over the pedal only, as the UI adds it: times the LED's colour
    ys, xs = np.nonzero(load(os.path.join(OUT, "base.png"))[..., 3] > .002); h, w = off.shape[:2]
    x0, y0, x1, y1 = max(0, xs.min() - 4), max(0, ys.min() - 4), min(w, xs.max() + 5), min(h, ys.max() + 5)
    lit = 1 - (1 - on[..., :3]) * (1 - np.clip(bloom(size, g), 0, 1))
    add = np.clip(lit - off[..., :3], 0, 1) * off[..., 3:]
    add = np.clip(add / np.array([int(LED[i:i + 2], 16) / 255 for i in (0, 2, 4)], np.float32), 0, 1)
    yy, xx = np.mgrid[0:h, 0:w]   # the LED's share, faded into the rest's
    share = np.clip((.52 * PX_CM - np.hypot(xx + .5 - lx, yy + .5 - ly)) / (.2 * PX_CM), 0, 1)[..., None]
    gx0, gy0, gx1, gy1 = (int(round(v)) for v in (lx - box, ly - box, lx + box, ly + box))
    parts = os.path.join(ra.ROOT, "resources", "amps", "parts")
    def save(a, part, **kw):
        Image.fromarray((np.clip(a, 0, 1) * 255 + .5).astype(np.uint8), "RGB").save(
            os.path.join(parts, f"{MID}-{part}.webp"), "WEBP", method=6, **kw)
    save((add * share)[gy0:gy1, gx0:gx1], "glow", lossless=True)
    save((add * (1 - share))[y0:y1, x0:x1], "lights", quality=94)
    os.remove(os.path.join(parts, f"{MID}-on.webp"))
    info["glow"] = [(gx0 - x0) / (x1 - x0), (gy0 - y0) / (y1 - y0), (gx1 - gx0) / (x1 - x0), (gy1 - gy0) / (y1 - y0)]
    info["led"] = LED
    rl.sprites_line(info)
    info["cpp_sprites"] = info["cpp_sprites"].replace(" },", f", {DOTS * PX_CM / (x1 - x0):.4f}f }},")
    ra.write_faces([info])
    print(info["size"], info["cpp_sprites"])

install() if INSTALL else picture()
