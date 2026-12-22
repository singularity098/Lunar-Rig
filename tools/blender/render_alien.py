# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Renders the alien gear (gear_alien.py; owner, 2026-12-10) with render_amp.py's passes, like the real lineup
(render_lineup.py): the plugin showed them until 2026-12-22, when decal_pedals.py took over. The base image with the knobs' pointers left out, the pointer, the LED or lamp lit.

    python3 tools/blender/render_alien.py [pedals heads combos cabs stacks] [--only ID ...] [--out DIR]
                                          [--samples N] [--preview] [--install] [--skip-done] [--faces-only]
                                          [--no-rock] [--sheets]

--faces-only --install copies what an earlier run rendered into --out instead of rendering.
--install writes resources/pedals/apedal-<n>.webp and pedal-<n>.webp (with their thumbnails), resources/amps/amp-<n>,
stack-<n>, acombo-<n>, resources/cabs/<size>-<n>, the parts in resources/amps/parts/ (a pedal's pointer and its LED's
glow, an amp's pointer and lamp lit), the treadles' rocking frames in resources/pedals/rock/, and the faces in
src/ui/PedalFaces.cpp (the pedals' among the rendered pedals', the amps' among the rendered amps'), with the table of
which alien pedal each block type shows. The alien pedals keep their own colours (no recolourable layers: the pedal
colour schemes are the real gear's). Runs with Blender's Python module (pip install bpy), Pillow, NumPy and fontTools.
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import render_amp as ra  # noqa: E402
import gear_common as gc  # noqa: E402
import gear_pedals as gp  # noqa: E402
import gear_alien as al  # noqa: E402
import render_lineup as rl  # noqa: E402

ROOT = ra.ROOT


def lens_spec(spec):
    """A pedal rendered with a neutral LED lens and a white light: the UI tints its glow with the LED's colour"""
    return dict(spec, led=rl.LENS, lamp="ffffff")


def render_pedal(mid, spec, args, tex, cache, out):
    ra.WIDTH_PX = gp.FAMILIES[spec["family"]]["px"]
    base_png, on_png, ptr_png, face = ra.render_model(mid, lens_spec(spec), args, tex, cache, al.build_pedal)
    install = args.install and not args.preview
    info = ra.finish(mid, lens_spec(spec), base_png, on_png, ptr_png, face, out, install, "pedal")
    B = rl._load(base_png)
    h, w = B.shape[:2]
    import numpy as np
    ys, xs = np.nonzero(B[..., 3] > 0.002)
    crop = (max(0, xs.min() - 4), max(0, ys.min() - 4), min(w, xs.max() + 5), min(h, ys.max() + 5))
    info["led"] = spec["led"]
    parts = os.path.join(ROOT, "resources", "amps", "parts")
    glow_path = os.path.join(out, f"{mid}-glow.webp")
    if on_png is None:
        info["glow"] = [0.0, 0.0, 0.0, 0.0]
    else:
        glow = rl.led_glow(B, on_png, face, crop, info)
        rl.save_webp(np.dstack([glow, np.ones(glow.shape[:2])]), glow_path, lossless=True)
    rl.sprites_line(info)
    with open(os.path.join(out, f"{mid}.json"), "w") as f:
        json.dump(info, f, indent=1)
    if install:
        import shutil
        for part in ("on", "glow"):
            p = os.path.join(parts, f"{mid}-{part}.webp")
            if os.path.exists(p):
                os.remove(p)
        if os.path.exists(glow_path):
            shutil.copyfile(glow_path, os.path.join(parts, f"{mid}-glow.webp"))
    return info


def render_rock(mid, spec, args, tex, cache, out):
    """A treadle's rocking frames (gear_pedals.ROCK_FRAMES, heel down to toe down), cut to its image's crop, as
    render_lineup.render_rock makes them but in the pedal's own colours only"""
    import numpy as np
    ra.WIDTH_PX = gp.FAMILIES[spec["family"]]["px"]
    s0 = lens_spec(spec)
    scene, head = al.build_pedal(s0, tex, cache)
    lo, hi = ra.scene_extent()
    lo, hi = lo.copy(), hi.copy()

    def still(s, path):
        scene, head = al.build_pedal(s, tex, cache)
        ra.studio(scene, head, hi.x - lo.x, hi.z - lo.z, ((lo.x + hi.x) / 2, 0, (lo.z + hi.z) / 2), box=(lo, hi))
        rl.setup_render(scene, args, 16)
        for parts in head.pointers:
            for ob in parts:
                ob.hide_render = True
        ra.render(scene, path)
        return rl._load(path)

    rock = os.path.join(out, "rock")
    os.makedirs(rock, exist_ok=True)
    B0 = still(s0, os.path.join(rock, f"{mid}-rest.png"))
    ys, xs = np.nonzero(B0[..., 3] > 0.002)
    h, w = B0.shape[:2]
    crop = (slice(max(0, ys.min() - 4), min(h, ys.max() + 5)), slice(max(0, xs.min() - 4), min(w, xs.max() + 5)))
    for k in range(gp.ROCK_FRAMES):
        angle = gp.ROCK_HEEL + (gp.ROCK_TOE - gp.ROCK_HEEL) * k / (gp.ROCK_FRAMES - 1)
        F = still(dict(s0, rock=angle), os.path.join(rock, f"{mid}-{k}.png"))[crop]
        rl.save_webp(F, os.path.join(rock, f"{mid}-{k}.webp"), quality=94)
        if args.install and not args.preview:
            home = os.path.join(ROOT, "resources", "pedals", "rock")
            os.makedirs(home, exist_ok=True)
            rl.save_webp(F, os.path.join(home, f"{mid}-{k}.webp"), quality=94)
            rock_thumb(os.path.join(home, f"{mid}-{k}.webp"), home)
        print("rock frame", mid, k, flush=True)


def rock_thumb(src, home):
    """A rocking frame's thumbnail (384 px high, like the pedals'), for the chain's tiles, which rock too (owner,
    2026-12-11): resources/pedals/rock/thumbs/"""
    from PIL import Image
    im = Image.open(src)
    s = 384 / im.height
    os.makedirs(os.path.join(home, "thumbs"), exist_ok=True)
    im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS).save(
        os.path.join(home, "thumbs", os.path.basename(src)), "WEBP", quality=92, method=6, exact=True)


def render_cab(mid, spec, args, tex, cache, out):
    import numpy as np
    from PIL import Image
    scene, _ = al.build_cab_scene(spec, tex, cache)
    lo, hi = ra.scene_extent()
    ra.WIDTH_PX = spec.get("px", 900)
    ra.studio(scene, None, hi.x - lo.x, hi.z - lo.z, ((lo.x + hi.x) / 2, 0, (lo.z + hi.z) / 2))
    rl.setup_render(scene, args, 16)
    png = os.path.join(out, f"{mid}.png")
    ra.render(scene, png)
    a = rl._load(png)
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
    """--faces-only --install: copies a model rendered earlier from --out into resources/ (its image, thumbnail, parts
    and rocking frames), as --install would have; False if it wasn't rendered"""
    import shutil
    import glob
    from PIL import Image
    if kind != "pedals":
        return rl.install_from_out(mid, kind, out)
    src = os.path.join(out, f"{mid}.webp")
    if not os.path.exists(src):
        return False
    home = os.path.join(ROOT, "resources", "pedals")
    parts = os.path.join(ROOT, "resources", "amps", "parts")
    shutil.copyfile(src, os.path.join(home, f"{mid}.webp"))
    im = Image.open(src)
    s = 384 / im.height
    im.resize((max(1, round(im.width * s)), max(1, round(im.height * s))), Image.LANCZOS).save(
        os.path.join(home, "thumbs", f"{mid}.webp"), "WEBP", quality=92, method=6, exact=True)
    for part in ("pointer", "glow"):
        p = os.path.join(out, f"{mid}-{part}.webp")
        if os.path.exists(p):
            shutil.copyfile(p, os.path.join(parts, f"{mid}-{part}.webp"))
    stale = os.path.join(parts, f"{mid}-on.webp")   # the glow's in its place
    if os.path.exists(stale):
        os.remove(stale)
    frames = sorted(glob.glob(os.path.join(out, "rock", f"{mid}-[0-9]*.webp")))
    if frames:
        os.makedirs(os.path.join(home, "rock"), exist_ok=True)
        for f in frames:
            shutil.copyfile(f, os.path.join(home, "rock", os.path.basename(f)))
            rock_thumb(os.path.join(home, "rock", os.path.basename(f)), os.path.join(home, "rock"))
    return True


def write_type_table(specs):
    """Which alien pedal each block type shows, between the ALIEN-TYPE-PEDALS markers in src/ui/PedalFaces.cpp"""
    path = os.path.join(ROOT, "src", "ui", "PedalFaces.cpp")
    with open(path) as f:
        src = f.read()
    begin, end = "// ALIEN-TYPE-PEDALS-BEGIN\n", "// ALIEN-TYPE-PEDALS-END"
    i, j = src.index(begin) + len(begin), src.index(end)
    rows = "".join(f'        {{ "{s["type"]}", "{mid}" }},\n' for mid, s in specs.items() if s.get("type"))
    with open(path, "w") as f:
        f.write(src[:i] + rows + src[j:])


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument("kinds", nargs="*")
    ap.add_argument("--only", nargs="*")
    ap.add_argument("--out", default="alien-renders")
    ap.add_argument("--samples", type=int, default=40)
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--install", action="store_true")
    ap.add_argument("--skip-done", action="store_true")
    ap.add_argument("--faces-only", action="store_true", help="write the faces from the JSONs in --out, no render")
    ap.add_argument("--no-rock", action="store_true")
    ap.add_argument("--rock-only", action="store_true")
    ap.add_argument("--sheets", action="store_true")
    args = ap.parse_args(argv)
    if args.install:   # the plugin's pedals are the decal pedals (owner, 2026-12-22)
        sys.exit("render_alien.py: these pedals aren't installed any more (decal_pedals.py makes the plugin's)")
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    cache = os.path.join(out, "cache")
    kinds = args.kinds or ["pedals"]
    # the plugin shows the real amps and cabinets (owner, 2026-12-10: render_lineup.py); the alien ones' textures and
    # emblems are gone
    if set(kinds) - {"pedals"}:
        sys.exit("render_alien.py: only the alien pedals are made now (real amps and cabinets: render_lineup.py)")
    tex = gc.prepare_textures(cache)
    al.CACHE = cache
    ra.jost(cache, 620)
    infos = []
    for kind in kinds:
        specs = al.pedal_specs() if kind == "pedals" else al.specs(kind)
        if args.sheets:
            print("sheet", rl.sheet(kind, list(specs), specs, out, cache))
            continue
        for mid in [m for m in specs if not args.only or m in args.only]:
            spec = specs[mid]
            done = os.path.join(out, f"{mid}.json" if kind != "cabs" else f"{mid}.webp")
            if args.faces_only or (args.skip_done and os.path.exists(done)):
                if kind != "cabs" and os.path.exists(done):
                    with open(done) as f:
                        infos.append(json.load(f))
                if args.faces_only and args.install and not install_from_out(mid, kind, out):
                    print("not rendered:", mid, flush=True)
                continue
            if kind == "cabs":
                render_cab(mid, spec, args, tex, cache, out)
            elif kind == "pedals":
                if not args.rock_only:
                    infos.append(render_pedal(mid, spec, args, tex, cache, out))
                if spec["family"] in gp.TREADLES and not args.no_rock:
                    render_rock(mid, spec, args, tex, cache, out)
            else:
                ra.WIDTH_PX = spec.get("px", 1400)
                base_png, on_png, ptr_png, face = ra.render_model(
                    mid, spec, args, tex, cache, lambda s, t, c, kind=kind: al.build(kind, s, t, c))
                infos.append(ra.finish(mid, spec, base_png, on_png, ptr_png, face, out,
                                       args.install and not args.preview, "amp"))
            print("rendered", mid, flush=True)
        if kind == "pedals" and (args.install or args.faces_only) and not args.preview:
            write_type_table(specs)
        print("sheet", rl.sheet(kind, list(specs), specs, out, cache))
    if (args.install or args.faces_only) and infos and not args.preview:
        ra.write_faces(infos)


if __name__ == "__main__":
    main()
