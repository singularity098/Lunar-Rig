# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Renders the real-gear lineup (owner, 2026-12-09): a pedal for every built-in pedal type and spares, amp heads,
combos, speaker cabinets and half stacks, by invented makers inspired by the real ones, with the owner's Krea-2
textures (tools/blender/textures/, docs/RealGearTextures.md).

    python3 tools/blender/render_lineup.py [pedals heads combos cabs stacks] [--only ID ...] [--out DIR]
                                           [--samples N] [--preview] [--install] [--sheets] [--faces-only]

Pedals: gear_pedals.py, gear_pedal_table.py. Heads, combos, cabinets, half stacks: gear_amps.py. Each model is
rendered with render_amp.py's passes (the base image with the knobs' pointers left out, the pointer, the lamp lit)
and installed like the Darksun heads: --install writes resources/pedals/rpedal-<n>.webp, resources/amps/
head-<n>, combo-<n>, hstack-<n>, resources/cabs/r<size>-<n> (cabinets: one pass, no parts), the parts in
resources/amps/parts/, and the faces in src/ui/PedalFaces.cpp, with the table of which pedal each block type shows.
--sheets lays the renders in --out out on contact sheets. Runs with Blender's Python module (pip install bpy),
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


def pedal_specs():
    out = {}
    for i, p in enumerate(PEDALS):
        spec = dict(p, lamp=p["led"], style_tags="", code="", name=p["maker"])
        out[f"rpedal-{i + 1}"] = spec
    return out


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
    ap.add_argument("--skip-done", action="store_true", help="skip models whose JSON (or cab WebP) is in --out")
    args = ap.parse_args(argv)
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    cache = os.path.join(out, "cache")
    kinds = args.kinds or ["pedals", "heads", "combos", "cabs", "stacks"]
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
                ra.WIDTH_PX = gp.FAMILIES[spec["family"]]["px"]

                def builder(s, t, c):
                    return gp.build_pedal(s, t, c)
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


if __name__ == "__main__":
    main()
