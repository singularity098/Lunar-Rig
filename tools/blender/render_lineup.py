# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Renders the real-gear lineup (owner, 2026-12-09): a pedal for every built-in pedal type and spares, amp heads,
combos, speaker cabinets and half stacks, by invented makers inspired by the real ones, with the owner's Krea-2
textures (tools/blender/textures/, docs/RealGearTextures.md).

    python3 tools/blender/render_lineup.py [pedals heads combos cabs stacks] [--only ID ...] [--out DIR]
                                           [--samples N] [--preview] [--install] [--sheets] [--faces-only]
                                           [--rock-only] [--no-rock]

Pedals: gear_pedals.py, gear_pedal_table.py. Heads, combos, cabinets, half stacks: gear_amps.py. Each model is
rendered with render_amp.py's passes (the base image with the knobs' pointers left out, the pointer, the lamp lit)
and installed like the Darksun heads: --install writes resources/pedals/rpedal-<n>.webp, resources/amps/
head-<n>, combo-<n>, hstack-<n>, resources/cabs/r<size>-<n> (cabinets: one pass, no parts), the parts in
resources/amps/parts/, and the faces in src/ui/PedalFaces.cpp, with the table of which pedal each block type shows.
Treadle pedals also get their rocking frames (render_rock(); resources/pedals/rock/), unless --no-rock;
--rock-only renders only those. --sheets lays the renders in --out out on contact sheets. Runs with Blender's Python module (pip install bpy),
Pillow, NumPy and fontTools.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import render_amp as ra  # noqa: E402
import gear_common as gc  # noqa: E402
import gear_pedals as gp  # noqa: E402
from gear_pedal_table import PEDALS  # noqa: E402

ROOT = ra.ROOT


# The power LEDs' colours (owner, 2026-12-10: "varying colours for the power LEDs"): a pedal whose table entry has the
# usual red gets one of these, picked by its number, never one close to its paint's hue (a red LED on a red pedal)
LED_COLOURS = ["ff2a1a", "2aff4a", "2a8cff", "ffa21a", "ffffff", "b07aff", "2affe0", "ff3aa8", "ffe02a"]


def _hue(hex_):
    import colorsys
    r, g, b = (int(hex_[i:i + 2], 16) / 255 for i in (0, 2, 4))
    h, l, sat = colorsys.rgb_to_hls(r, g, b)
    return h * 360, sat * (1 - abs(2 * l - 1))   # the hue and how coloured it looks


def led_colour(i, p):
    if p["led"] != "ff2a1a":
        return p["led"]
    ph, pc = _hue(p["paint"]) if p["paint"] != "ffffff" else (0, 0)
    for k in range(len(LED_COLOURS)):
        c = LED_COLOURS[(i * 5 + k) % len(LED_COLOURS)]
        ch, cc = _hue(c)
        if pc < 0.25 or cc < 0.2 or min(abs(ph - ch), 360 - abs(ph - ch)) > 40:
            return c
    return "ffffff"


def load_glyphs():
    """The block types' glyphs (src/ui/BlockGlyphs.cpp) as glyphs.json next to this script makes them: built with
    tools/blender/dump_glyphs.cpp (its header says how), run with every typeId of gear_pedal_table.py"""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "glyphs.json")
    with open(path) as f:
        return json.load(f)


def pedal_specs():
    out = {}
    glyphs = load_glyphs()
    for i, p in enumerate(PEDALS):
        led = led_colour(i, p)
        spec = dict(p, led=led, lamp=led, style_tags="", code="", name=p["maker"])
        if p.get("type") in glyphs:
            spec["glyph"] = glyphs[p["type"]]
        # the glyph's colour on the original pedal: black (owner, 2026-12-10), except on a paint too dark for it
        # (its lettering's colour: a dark tone of the paint barely showed); a pedal without a glyph keeps its
        # graphics' colour; decal_color overrides (the Gated Fuzz's black, the owner's call)
        if "glyph" in spec:
            spec["art_color"] = p.get("decal_color") or (
                "141414" if not too_dark(p["paint"], p.get("finish")) else p["ink"])
        else:
            spec["art_color"] = p.get("art_color") or tone_of(p["paint"])
        out[f"rpedal-{i + 1}"] = spec
    return out


def too_dark(paint, finish):
    """Whether a black glyph would vanish on the paint (photo finishes judged by their look: metal is light)"""
    if finish in ("raw", "brushed", "engine", "swirl", "plate", "anodgold", "iridescent", "brushedred", "bronze"):
        return False
    if finish in ("anodblack", "stone", "croc"):
        return True
    def lin(c):
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    r, g, b = (lin(int(paint[i:i + 2], 16) / 255) for i in (0, 2, 4))
    lum = 0.2126 * r + 0.7152 * g + 0.0722 * b
    return (lum + 0.05) / (0.007 + 0.05) < 2.2


def tone_of(hex_):
    """A darker tone of a light colour, a lighter one of a dark one: graphics that sit quietly on the paint"""
    import colorsys
    r, g, b = (int(hex_[i:i + 2], 16) / 255 for i in (0, 2, 4))
    h, l, sat = colorsys.rgb_to_hls(r, g, b)
    l = l - 0.24 if l > 0.5 else l + 0.2
    r, g, b = colorsys.hls_to_rgb(h, min(max(l, 0.0), 1.0), sat)
    return "".join(f"{round(v * 255):02x}" for v in (r, g, b))


# ---- the pedals' recolourable layers (owner, 2026-12-10: pedal colour schemes) ----------------------------------------
#
# Each pedal is rendered five times: its paint black, white and mid gray, its lettering white and its graphics white
# (the rest black). What a colour does to the paint is then known: with B the black pass and W, G the white and gray
# ones less B, a paint c (0..1 a channel, as displayed) gives B + c (4G - W) + c^2 (2W - 4G), the curve through the
# three; the lettering and graphics add their colour times theirs. The plugin (src/ui/PedalTint.*) does that sum when it
# loads a pedal, for any colour scheme. The unlit LED lens is neutral and its glow white, tinted when drawn.
LENS = "8c8c8c"
PASSES = {   # pass: paint, ink, graphics
    "W": ("ffffff", "000000", "000000"),
    "G": ("808080", "000000", "000000"),
    "I": ("000000", "ffffff", "000000"),
    "A": ("000000", "000000", "ffffff"),
}


def pass_spec(spec, paint, ink, art):
    fin, _ = gc.tintable_finish(spec.get("finish", "gloss"))
    return dict(spec, paint=paint, ink=ink, art_color=art, led=LENS, lamp="ffffff", bright=1.0, finish=fin)


def render_still(mid, spec, args, tex, cache, out, name):
    """One full pass of a pedal (its knobs' pointers left out, the LED off): out/<mid>-<name>.png"""
    scene, head = gp.build_pedal(spec, tex, cache)
    lo, hi = ra.scene_extent()
    centre = ((lo.x + hi.x) / 2, 0, (lo.z + hi.z) / 2)
    ra.studio(scene, head, hi.x - lo.x, hi.z - lo.z, centre)
    setup_render(scene, args, 16)
    for parts in head.pointers:
        for ob in parts:
            ob.hide_render = True
    path = os.path.join(out, f"{mid}-{name}.png")
    ra.render(scene, path)
    return path


def render_pedal(mid, spec, args, tex, cache, out):
    """A pedal's passes and its images: the original look (out/<mid>.webp), the black pass and the layers
    (out/layers/<mid>.webp, <mid>-tint.webp), the pointer and the LED's glow (out/<mid>-pointer.webp, -glow.webp)"""
    ra.WIDTH_PX = gp.FAMILIES[spec["family"]]["px"]
    black = pass_spec(spec, "000000", "000000", "000000")
    base_png, on_png, ptr_png, face = ra.render_model(mid, black, args, tex, cache, gp.build_pedal)
    info = ra.finish(mid, dict(spec, lamp="ffffff"), base_png, on_png, ptr_png, face, out, False, "pedal")
    pngs = {k: render_still(mid, pass_spec(spec, *v), args, tex, cache, out, k) for k, v in PASSES.items()}
    _, own = gc.tintable_finish(spec.get("finish", "gloss"))
    if not own:   # a finish of its own colour (metal, wood...): the original rendered as it is
        pngs["O"] = render_still(mid, dict(spec, led=LENS, lamp="ffffff"), args, tex, cache, out, "O")
    compose_pedal(mid, spec, base_png, on_png, pngs, face, info, out)
    return info


def render_rock(mid, spec, args, tex, cache, out):
    """A treadle's rocking frames (owner, 2026-12-10: the panel shows the treadle where the block has it, and the auto
    pedals rock theirs as they play): gear_pedals.ROCK_FRAMES of them, heel down to toe down, each the whole pedal
    with its layers like the pedal's own image, from the same camera and cut to the same crop, so the UI draws one
    over the other: out/rock/<mid>-<k>.webp and out/rock/layers/<mid>-<k>.webp, <mid>-<k>-tint.webp"""
    import numpy as np
    ra.WIDTH_PX = gp.FAMILIES[spec["family"]]["px"]
    black = ("000000", "000000", "000000")
    scene, head = gp.build_pedal(pass_spec(spec, *black), tex, cache)
    lo, hi = ra.scene_extent()
    lo, hi = lo.copy(), hi.copy()

    def still(s, path):
        scene, head = gp.build_pedal(s, tex, cache)
        ra.studio(scene, head, hi.x - lo.x, hi.z - lo.z, ((lo.x + hi.x) / 2, 0, (lo.z + hi.z) / 2), box=(lo, hi))
        setup_render(scene, args, 16)
        for parts in head.pointers:
            for ob in parts:
                ob.hide_render = True
        ra.render(scene, path)
        return path

    rock_dir = os.path.join(out, "rock")
    os.makedirs(os.path.join(rock_dir, "layers"), exist_ok=True)
    # the crop of the pedal's own image: its black pass (heel down, as the image is)
    B0 = _load(still(pass_spec(spec, *black), os.path.join(rock_dir, f"{mid}-rest.png")))
    ys, xs = np.nonzero(B0[..., 3] > 0.002)
    h, w = B0.shape[:2]
    crop = (slice(max(0, ys.min() - 4), min(h, ys.max() + 5)), slice(max(0, xs.min() - 4), min(w, xs.max() + 5)))
    q = lambda x: np.round(np.clip(x, 0, 1) * 255) / 255
    _, own = gc.tintable_finish(spec.get("finish", "gloss"))
    for k in range(gp.ROCK_FRAMES):
        angle = gp.ROCK_HEEL + (gp.ROCK_TOE - gp.ROCK_HEEL) * k / (gp.ROCK_FRAMES - 1)
        B = _load(still(dict(pass_spec(spec, *black), rock=angle), os.path.join(rock_dir, f"{mid}-{k}-B.png")))
        Bc = q(B[crop])
        layer = {}
        for name, colours in PASSES.items():
            P = _load(still(dict(pass_spec(spec, *colours), rock=angle), os.path.join(rock_dir, f"{mid}-{k}-{name}.png")))
            layer[name] = q((P[crop][..., :3] - B[crop][..., :3]).mean(axis=2))
        if not own:
            orig = _load(still(dict(spec, led=LENS, lamp="ffffff", rock=angle),
                               os.path.join(rock_dir, f"{mid}-{k}-O.png")))[crop]
        else:
            orig = tint_layers(Bc, layer["W"], layer["G"], layer["I"], layer["A"], spec["paint"], spec["ink"],
                               spec["art_color"])
        save_webp(orig, os.path.join(rock_dir, f"{mid}-{k}.webp"), quality=94)
        save_webp(Bc, os.path.join(rock_dir, "layers", f"{mid}-{k}.webp"), quality=92)
        strips = np.concatenate([layer[n] for n in ("W", "G", "I", "A")], axis=0)
        save_webp(np.dstack([strips] * 3), os.path.join(rock_dir, "layers", f"{mid}-{k}-tint.webp"), "RGB", quality=92)
        print("rock frame", mid, k, flush=True)


def save_webp(arr, path, mode="RGBA", **kw):
    import numpy as np
    from PIL import Image
    im = Image.fromarray((np.clip(arr, 0, 1) * 255 + 0.5).astype(np.uint8), mode)
    im.save(path, "WEBP", method=6, exact=True, **kw)
    return im


def install_rock(mid, out):
    """Copies a treadle's rocking frames from --out into resources/pedals/rock/ (and layers/)"""
    import shutil
    home = os.path.join(ROOT, "resources", "pedals", "rock")
    os.makedirs(os.path.join(home, "layers"), exist_ok=True)
    for k in range(gp.ROCK_FRAMES):
        shutil.copyfile(os.path.join(out, "rock", f"{mid}-{k}.webp"), os.path.join(home, f"{mid}-{k}.webp"))
        for suffix in ("", "-tint"):
            name = f"{mid}-{k}{suffix}.webp"
            shutil.copyfile(os.path.join(out, "rock", "layers", name), os.path.join(home, "layers", name))


def _load(path):
    import numpy as np
    from PIL import Image
    a = np.asarray(Image.open(path)).astype(np.float32)
    return a / (65535.0 if a.max() > 255 else 255.0)


def hex01(h):
    import numpy as np
    return np.array([int(h[i:i + 2], 16) / 255 for i in (0, 2, 4)], np.float32)


def tint_layers(B, dW, dG, dI, dA, paint, ink, art):
    """What the plugin does (PedalTint.cpp): the black pass with the colours' layers added"""
    import numpy as np
    c, k, a = hex01(paint), hex01(ink), hex01(art)
    rgb = B[..., :3] + c * (4 * dG - dW)[..., None] + (c * c) * (2 * dW - 4 * dG)[..., None] \
        + k * dI[..., None] + a * dA[..., None]
    return np.dstack([np.clip(rgb, 0, 1), B[..., 3]])


def compose_pedal(mid, spec, base_png, on_png, pngs, face, info, out):
    import numpy as np
    from PIL import Image, ImageFilter
    B = _load(base_png)
    h, w = B.shape[:2]
    ys, xs = np.nonzero(B[..., 3] > 0.002)   # the crop finish() made
    cx0, cy0 = max(0, xs.min() - 4), max(0, ys.min() - 4)
    cx1, cy1 = min(w, xs.max() + 5), min(h, ys.max() + 5)
    crop = (slice(cy0, cy1), slice(cx0, cx1))
    q = lambda x: np.round(np.clip(x, 0, 1) * 255) / 255
    Bc = q(B[crop])
    layer = {k: q((_load(p)[crop][..., :3] - B[crop][..., :3]).mean(axis=2)) for k, p in pngs.items() if k != "O"}
    if "O" in pngs:
        orig = _load(pngs["O"])[crop]
    else:
        orig = tint_layers(Bc, layer["W"], layer["G"], layer["I"], layer["A"], spec["paint"], spec["ink"],
                           spec["art_color"])

    hw, hh = cx1 - cx0, cy1 - cy0
    info["led"] = spec["led"]
    info["tint"] = True
    if on_png is None:   # no LED (a rocker): no glow
        info["glow"] = [0.0, 0.0, 0.0, 0.0]
        glow = None
    else:
        glow = led_glow(B, on_png, face, (cx0, cy0, cx1, cy1), info)
    write_pedal(mid, orig, Bc, layer, glow, info, out)


def led_glow(B, on_png, face, crop_box, info):
    """The LED's glow: what lighting it added (white), with a soft bloom round the lens, cut to the "on" box"""
    import numpy as np
    from PIL import Image, ImageFilter
    cx0, cy0, cx1, cy1 = crop_box
    on = _load(on_png)
    ox0, oy0, ox1, oy1 = [int(round(v)) for v in face["on_box"]]
    ox0, oy0, ox1, oy1 = max(ox0, cx0), max(oy0, cy0), min(ox1, cx1), min(oy1, cy1)
    lift = np.clip(on[oy0:oy1, ox0:ox1, :3] - B[oy0:oy1, ox0:ox1, :3], 0, 1)
    lx, ly, lr = face["lamp"]
    yy, xx = np.mgrid[oy0:oy1, ox0:ox1]
    disk = np.hypot(xx + 0.5 - lx, yy + 0.5 - ly) <= lr * 1.05
    core = np.clip(lift.max(axis=2) * 2.0, 0, 1) * disk
    bloom = np.asarray(Image.fromarray((core * 255).astype(np.uint8)).filter(
        ImageFilter.GaussianBlur(radius=max(2, (oy1 - oy0) / 14)))).astype(np.float32) / 255
    glow = np.clip(lift + bloom[..., None] * 0.75, 0, 1)
    ph, pw = glow.shape[:2]
    fy = np.minimum(np.arange(ph), np.arange(ph)[::-1])[:, None]
    fx = np.minimum(np.arange(pw), np.arange(pw)[::-1])[None, :]
    glow *= np.clip(np.minimum(fx, fy) / 4.0, 0, 1)[..., None]
    hw, hh = cx1 - cx0, cy1 - cy0
    info["glow"] = [(ox0 - cx0) / hw, (oy0 - cy0) / hh, (ox1 - ox0) / hw, (oy1 - oy0) / hh]
    return glow


def write_pedal(mid, orig, Bc, layer, glow, info, out):
    import numpy as np
    from PIL import Image

    def save(arr, path, mode="RGBA", **kw):
        im = Image.fromarray((np.clip(arr, 0, 1) * 255 + 0.5).astype(np.uint8), mode)
        im.save(path, "WEBP", method=6, exact=True, **kw)
        return im

    os.makedirs(os.path.join(out, "layers"), exist_ok=True)
    save(orig, os.path.join(out, f"{mid}.webp"), quality=96)
    save(Bc, os.path.join(out, "layers", f"{mid}.webp"), quality=94)
    strips = np.concatenate([layer[k] for k in ("W", "G", "I", "A")], axis=0)
    save(np.dstack([strips] * 3), os.path.join(out, "layers", f"{mid}-tint.webp"), "RGB", quality=94)
    glow_path = os.path.join(out, f"{mid}-glow.webp")
    if glow is not None:
        save(np.dstack([glow, np.ones(glow.shape[:2])]), glow_path, lossless=True)
    elif os.path.exists(glow_path):
        os.remove(glow_path)
    sprites_line(info)
    with open(os.path.join(out, f"{mid}.json"), "w") as f:
        json.dump(info, f, indent=1)


def sprites_line(info):
    """The pedal's AmpSprites entry: as finish() writes it, with its LED's colour and where its glow goes"""
    gx, gy, gw, gh = info["glow"]
    line = info["cpp_sprites"]
    head, tail = line.split('"', 2)[:2], line.split('"', 2)[2]
    parts = [p.strip() for p in tail.strip().lstrip(",").rstrip("},").split(",")]
    if len(parts) < 10:   # no name box (a rocker): no name printed, no ink
        parts = parts[:5] + ["0.0000f"] * 4 + ["0x000000u"]
    parts[1:5] = [f"{gx:.4f}f", f"{gy:.4f}f", f"{gw:.4f}f", f"{gh:.4f}f"]   # the "on" box is the glow's
    info["cpp_sprites"] = f'{{ "{info["id"]}", ' + ", ".join(parts) + f', 0x{info["led"]}u }},'


def install_pedal(mid, out):
    """Copies a pedal's images from --out into resources/: the original look and its thumbnail, the layers and theirs,
    the pointer and the glow"""
    import shutil
    from PIL import Image
    home = os.path.join(ROOT, "resources", "pedals")
    parts = os.path.join(ROOT, "resources", "amps", "parts")
    for sub in ("thumbs", os.path.join("layers", "thumbs")):
        os.makedirs(os.path.join(home, sub), exist_ok=True)
    im = Image.open(os.path.join(out, f"{mid}.webp"))
    shutil.copyfile(os.path.join(out, f"{mid}.webp"), os.path.join(home, f"{mid}.webp"))
    tw = max(1, round(384 * im.width / im.height))
    im.resize((tw, 384), Image.LANCZOS).save(os.path.join(home, "thumbs", f"{mid}.webp"), "WEBP", quality=92,
                                             method=6, exact=True)
    base = Image.open(os.path.join(out, "layers", f"{mid}.webp"))
    shutil.copyfile(os.path.join(out, "layers", f"{mid}.webp"), os.path.join(home, "layers", f"{mid}.webp"))
    base.resize((tw, 384), Image.LANCZOS).save(os.path.join(home, "layers", "thumbs", f"{mid}.webp"), "WEBP",
                                               quality=92, method=6, exact=True)
    tint = Image.open(os.path.join(out, "layers", f"{mid}-tint.webp")).convert("L")
    shutil.copyfile(os.path.join(out, "layers", f"{mid}-tint.webp"), os.path.join(home, "layers", f"{mid}-tint.webp"))
    sh = tint.height // 4
    small = [tint.crop((0, k * sh, tint.width, (k + 1) * sh)).resize((tw, 384), Image.LANCZOS) for k in range(4)]
    strip = Image.new("L", (tw, 384 * 4))
    for k, s in enumerate(small):
        strip.paste(s, (0, 384 * k))
    strip.convert("RGB").save(os.path.join(home, "layers", "thumbs", f"{mid}-tint.webp"), "WEBP", quality=92,
                              method=6, exact=True)
    for part in ("pointer", "glow"):
        src = os.path.join(out, f"{mid}-{part}.webp")
        if os.path.exists(src):
            shutil.copyfile(src, os.path.join(parts, f"{mid}-{part}.webp"))
        elif os.path.exists(os.path.join(parts, f"{mid}-{part}.webp")):
            os.remove(os.path.join(parts, f"{mid}-{part}.webp"))
    old_on = os.path.join(parts, f"{mid}-on.webp")
    if os.path.exists(old_on):
        os.remove(old_on)


def amp_specs(kind):
    import gear_amps as ga
    return ga.specs(kind)


def write_type_table(specs):
    """The table of which rendered pedal each block type shows, between the markers in src/ui/PedalFaces.cpp"""
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")
    with open(path) as f:
        src = f.read()
    begin, end = "// RENDERED-TYPE-PEDALS-BEGIN\n", "// RENDERED-TYPE-PEDALS-END"
    i, j = src.index(begin) + len(begin), src.index(end)
    rows = "".join(f'        {{ "{s["type"]}", "{mid}" }},\n' for mid, s in specs.items() if s.get("type"))
    with open(path, "w") as f:
        f.write(src[:i] + rows + src[j:])


def maker_name(maker):
    """A maker as the dialogs list it: "TALON" is "Talon", "Monarch" stays"""
    return maker.title() if maker.isupper() else maker


def write_maker_table():
    """The table of each rendered head's, combo's, cabinet's and half stack's maker, between the
    markers in src/ui/PedalFaces.cpp (the Amp and Cab Image dialogs group them by maker; owner, 2026-12-10; a NAM
    model naming a real maker gets one of ours after it, FileLooks' makerInPath())"""
    import gear_amps as ga
    rows = []
    for kind in ("heads", "combos", "cabs", "stacks"):
        for mid, s in ga.specs(kind).items():
            maker = ga.HEADS[s["head"]]["maker"] if kind == "stacks" else s["maker"]
            rows.append(f'        {{ "{mid}", "{maker_name(maker)}" }},\n')
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")
    with open(path) as f:
        src = f.read()
    begin, end = "// RENDERED-MAKERS-BEGIN\n", "// RENDERED-MAKERS-END"
    i, j = src.index(begin) + len(begin), src.index(end)
    with open(path, "w") as f:
        f.write(src[:i] + "".join(rows) + src[j:])


def render_cab(mid, spec, args, tex, cache, out):
    """A cabinet: one pass (no knobs, no lamp), cropped; installed into resources/cabs/ with its thumbnail"""
    import gear_amps as ga
    from PIL import Image
    import numpy as np
    scene, _ = ga.build_cab_scene(spec, tex, cache)
    lo, hi = ra.scene_extent()
    centre = ((lo.x + hi.x) / 2, 0, (lo.z + hi.z) / 2)
    ra.WIDTH_PX = spec.get("px", 900)
    ra.studio(scene, None, hi.x - lo.x, hi.z - lo.z, centre)
    setup_render(scene, args, 16)
    png = os.path.join(out, f"{mid}.png")
    ra.render(scene, png)
    a = np.asarray(Image.open(png)).astype(np.float32)
    a /= 65535.0 if a.max() > 255 else 255.0
    ys, xs = np.nonzero(a[..., 3] > 0.002)
    a = a[max(0, ys.min() - 4):ys.max() + 5, max(0, xs.min() - 4):xs.max() + 5]
    im = Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA")
    im.save(os.path.join(out, f"{mid}.webp"), "WEBP", quality=94, method=6, exact=True)
    if args.install and not args.preview:
        home = os.path.join(ROOT, "resources", "cabs")
        im.save(os.path.join(home, f"{mid}.webp"), "WEBP", quality=94, method=6, exact=True)
        s = 320 / max(im.size)
        im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS).save(
            os.path.join(home, "thumbs", f"{mid}.webp"), "WEBP", quality=92, method=6, exact=True)


def install_from_out(mid, kind, out):
    """--faces-only: copies a model rendered earlier from --out into resources/ (its image, thumbnail and parts), as
    --install would have"""
    import shutil
    from PIL import Image
    src = os.path.join(out, f"{mid}.webp")
    if not os.path.exists(src):
        return False
    amps = os.path.join(ROOT, "resources", "amps")
    home = {"cabs": os.path.join(ROOT, "resources", "cabs"), "pedals": os.path.join(ROOT, "resources", "pedals")}.get(
        kind, amps)
    shutil.copyfile(src, os.path.join(home, f"{mid}.webp"))
    im = Image.open(src)
    if kind == "cabs":
        s = 320 / max(im.size)
    elif kind == "pedals":
        s = 384 / im.height
    else:
        s = 384 / im.width
    im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS).save(
        os.path.join(home, "thumbs", f"{mid}.webp"), "WEBP", quality=92, method=6, exact=True)
    if kind != "cabs":
        os.makedirs(os.path.join(amps, "parts"), exist_ok=True)
        for part in ("pointer", "on"):
            shutil.copyfile(os.path.join(out, f"{mid}-{part}.webp"), os.path.join(amps, "parts", f"{mid}-{part}.webp"))
    return True


def setup_render(scene, args, depth):
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 16 if args.preview else args.samples
    scene.cycles.use_denoising = True
    scene.render.film_transparent = True
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Punchy"
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = str(depth)
    if args.preview:
        scene.render.resolution_percentage = 50


def emulate(mid, im, out, cache, title):
    """What the plugin draws over a render: the pointers (at noon) and, on a pedal, the block's name in its ink"""
    from PIL import Image, ImageDraw, ImageFont
    path = os.path.join(out, f"{mid}.json")
    if not os.path.exists(path):
        return im
    with open(path) as f:
        info = json.load(f)
    ptr_path = os.path.join(out, f"{mid}-pointer.webp")
    if os.path.exists(ptr_path):
        ptr = Image.open(ptr_path).convert("RGBA")
        half = info["pointer"]["half"] * im.width
        size = max(1, round(2 * half))
        ptr = ptr.resize((size, size), Image.LANCZOS)
        for _, fx, fy, _ in info["knobs"]:
            im.alpha_composite(ptr, (round(fx * im.width - size / 2), round(fy * im.height - size / 2)))
    if "name_box" in info and title:
        x, y, w, h = info["name_box"]
        draw = ImageDraw.Draw(im)
        px = max(6, int(h * im.height * 1.0))
        font = ImageFont.truetype(os.path.join(cache, "jost-620.ttf"), px)
        text = title.upper()
        while draw.textlength(text, font=font) > w * im.width and px > 6:
            px -= 1
            font = ImageFont.truetype(os.path.join(cache, "jost-620.ttf"), px)
        ink = tuple(int(info["ink"][i:i + 2], 16) for i in (0, 2, 4)) + (255,)
        draw.text(((x + w / 2) * im.width, (y + h / 2) * im.height), text, fill=ink, font=font, anchor="mm")
    return im


def load_names():
    """Block types' display names, from a file of "typeId<TAB>name" lines next to this script if it's there"""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "block_names.tsv")
    names = {}
    if os.path.exists(path):
        for line in open(path):
            parts = line.rstrip("\n").split("\t")
            if len(parts) >= 2:
                names[parts[0]] = parts[1]
    return names


def sheet(kind, ids, specs, out, cache, per_row=8, cell=300):
    """The renders side by side on the plugin's near-black, as the plugin draws them, with their ids"""
    from PIL import Image, ImageDraw, ImageFont
    names = load_names()
    ims = []
    for mid in ids:
        path = os.path.join(out, f"{mid}.webp")
        if os.path.exists(path):
            sp = specs[mid]
            title = names.get(sp.get("type") or "", "Overdrive" if kind == "pedals" else "")
            ims.append((mid, emulate(mid, Image.open(path).convert("RGBA"), out, cache, title)))
    if not ims:
        return None
    rows = (len(ims) + per_row - 1) // per_row
    cap = 40
    canvas = Image.new("RGBA", (per_row * cell, rows * (cell + cap)), (10, 10, 12, 255))
    draw = ImageDraw.Draw(canvas)
    font = ImageFont.truetype(os.path.join(cache, "jost-620.ttf"), 16)
    for k, (mid, im) in enumerate(ims):
        s = min((cell - 16) / im.width, (cell - 16) / im.height)
        im = im.resize((max(1, int(im.width * s)), max(1, int(im.height * s))), Image.LANCZOS)
        x, y = (k % per_row) * cell, (k // per_row) * (cell + cap)
        canvas.alpha_composite(im, (x + (cell - im.width) // 2, y + (cell - im.height) // 2))
        sp = specs[mid]
        label = f"{mid}  {sp.get('type') or sp.get('caption') or 'spare'}"
        draw.text((x + 8, y + cell + 4), label, fill=(170, 170, 176, 255), font=font)
    path = os.path.join(out, f"{kind}-sheet.jpg")
    canvas.convert("RGB").save(path, quality=88)
    return path


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument("kinds", nargs="*")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--out", default="lineup-renders")
    ap.add_argument("--samples", type=int, default=40)
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--install", action="store_true")
    ap.add_argument("--sheets", action="store_true", help="only lay out the contact sheets from --out")
    ap.add_argument("--faces-only", action="store_true",
                    help="write the faces from the JSONs in --out, no render (with --install, copy the renders in too)")
    ap.add_argument("--rock-only", action="store_true", help="only the treadles' rocking frames")
    ap.add_argument("--no-rock", action="store_true", help="not the treadles' rocking frames")
    ap.add_argument("--skip-done", action="store_true", help="skip models whose JSON (or cab WebP) is in --out")
    args = ap.parse_args(argv)
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    cache = os.path.join(out, "cache")
    kinds = args.kinds or ["heads", "combos", "cabs", "stacks"]
    if args.install or args.faces_only:
        sys.exit("render_lineup.py: history; gear_lineup.py makes and installs the plugin's amps and cabinets (2026-12-22)")
    # the plugin's pedals are others (owner, 2026-12-10, 2026-12-22: decal_pedals.py); these are for looking at
    if "pedals" in kinds and (args.install or args.faces_only):
        sys.exit("render_lineup.py: the lineup's pedals aren't installed any more (decal_pedals.py makes them)")
    tex = gc.prepare_textures(cache)
    ra.jost(cache, 620)
    infos = []
    for kind in kinds:
        specs = pedal_specs() if kind == "pedals" else amp_specs(kind)
        ids = [m for m in specs if not args.only or m in args.only]
        if args.sheets:
            print("sheet", sheet(kind, list(specs), specs, out, cache))
            continue
        for mid in ids:
            spec = specs[mid]
            if args.faces_only or (args.skip_done and os.path.exists(os.path.join(
                    out, f"{mid}.json" if kind != "cabs" else f"{mid}.webp"))):
                done = os.path.exists(os.path.join(out, f"{mid}.json" if kind != "cabs" else f"{mid}.webp"))
                if args.faces_only and args.install and done and not args.preview:
                    if kind == "pedals":
                        install_pedal(mid, out)
                    else:
                        install_from_out(mid, kind, out)
                if kind != "cabs" and done:
                    with open(os.path.join(out, f"{mid}.json")) as f:
                        infos.append(json.load(f))
                continue
            if kind == "cabs":
                render_cab(mid, spec, args, tex, cache, out)
                print("rendered", mid, flush=True)
                continue
            if kind == "pedals":
                if not args.rock_only:
                    infos.append(render_pedal(mid, spec, args, tex, cache, out))
                    if args.install and not args.preview:
                        install_pedal(mid, out)
                if spec["family"] in gp.TREADLES and not args.no_rock:
                    render_rock(mid, spec, args, tex, cache, out)
                    if args.install and not args.preview:
                        install_rock(mid, out)
                print("rendered", mid, flush=True)
                continue
            else:
                import gear_amps as ga
                ra.WIDTH_PX = spec.get("px", 1400)

                def builder(s, t, c, kind=kind):
                    return ga.build(kind, s, t, c)
            base_png, on_png, ptr_png, face = ra.render_model(mid, spec, args, tex, cache, builder)
            infos.append(ra.finish(mid, spec, base_png, on_png, ptr_png, face, out,
                                   args.install and not args.preview, "pedal" if kind == "pedals" else "amp"))
            print("rendered", mid, flush=True)
        print("sheet", sheet(kind, list(specs), specs, out, cache))
        if kind == "pedals" and (args.install or args.faces_only) and not args.preview:
            write_type_table(specs)
    if (args.install or args.faces_only) and infos and not args.preview:
        ra.write_faces(infos)
    if (args.install or args.faces_only) and not args.preview:
        write_maker_table()


if __name__ == "__main__":
    main()
