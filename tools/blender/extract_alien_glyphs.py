# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Takes the glowing symbol off each old alien pedal photo, for the alien gear rendered in Blender (owner, 2026-12-10:
"using their images as the reference"; gear_alien.py).

    python3 tools/blender/extract_alien_glyphs.py

Reads resources/pedals/pedal-<n>.webp (the photos, before they're replaced by the renders: run it from a checkout
that still has them, `git show 56d0486:resources/pedals/pedal-<n>.webp`) and resources/blocks/<typeId>.webp, and
writes tools/blender/alien_glyphs/pedal-<n>.png (the symbol as a white mask on black) and alien_colours.json (each
photo's symbol colour, by image id or typeId). Needs Pillow, NumPy and SciPy.
"""
import json
import os
import sys

import numpy as np
from PIL import Image, ImageFilter
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(HERE, "alien_glyphs")

# photos whose symbol the defaults missed: (box: y0, y1, x0, x1 as fractions; threshold share; merge distance; floor)
OVERRIDES = {
    1: ((0.36, 0.82, 0.15, 0.85), 0.45, 14, 0.18),
    3: ((0.36, 0.82, 0.15, 0.85), 0.3, 14, 0.1),
    5: ((0.36, 0.82, 0.15, 0.85), 0.45, 14, 0.18),
    9: ((0.36, 0.82, 0.15, 0.85), 0.45, 14, 0.18),
    24: ((0.36, 0.82, 0.15, 0.85), 0.45, 14, 0.18),
    37: ((0.36, 0.82, 0.15, 0.85), 0.45, 14, 0.18),
    43: ((0.36, 0.82, 0.15, 0.85), 0.45, 14, 0.18),
}


def extract(path, box=(0.40, 0.80, 0.22, 0.78), k=0.45, dil=8, minthr=0.18):
    """The symbol in `box` of a photo: what stands out from the face's median colour, most of all in colour, the
    biggest such shape nearest the middle; returns (mask 0..1, mean colour 0..1) or None"""
    a = np.asarray(Image.open(path).convert("RGB")).astype(np.float32) / 255
    h, w = a.shape[:2]
    mx, mn = a.max(2), a.min(2)
    s = (mx - mn) / np.maximum(mx, 1e-3)
    y0, y1, x0, x1 = int(h * box[0]), int(h * box[1]), int(w * box[2]), int(w * box[3])
    A, S = a[y0:y1, x0:x1], s[y0:y1, x0:x1]
    med = np.median(A.reshape(-1, 3), 0)
    score = np.sqrt(((A - med) ** 2).sum(2)) * (0.4 + S)
    thr = max(minthr, np.percentile(score, 99) * k)
    m = ndimage.binary_opening(score > thr, iterations=1)
    lab, n = ndimage.label(ndimage.binary_dilation(m, iterations=dil))
    if n == 0:
        return None
    H, W = m.shape
    best = None
    for i in range(1, n + 1):
        comp = lab == i
        ys, xs = np.nonzero(comp)
        d = np.hypot(ys.mean() - H * 0.45, xs.mean() - W / 2) / max(H, W)
        val = (m & comp).sum() * (1.2 - d)
        if best is None or val > best[0]:
            best = (val, i)
    keep = lab == best[1]
    ys, xs = np.nonzero(m & keep)
    col = A[m & keep].mean(0)
    soft = np.clip((score - thr * 0.6) / (thr * 0.8), 0, 1) * ndimage.binary_dilation(keep, iterations=2)
    soft = np.asarray(Image.fromarray((soft * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(1.2)))
    soft = np.clip((soft.astype(np.float32) / 255 - 0.35) / 0.3, 0, 1)
    return soft[max(0, ys.min() - 4):ys.max() + 5, max(0, xs.min() - 4):xs.max() + 5], col


def main():
    os.makedirs(OUT, exist_ok=True)
    colours = {}
    pedals = os.path.join(ROOT, "resources", "pedals")
    for n in range(1, 100):
        path = os.path.join(pedals, f"pedal-{n}.webp")
        if not os.path.exists(path):
            break
        r = extract(path, *OVERRIDES[n]) if n in OVERRIDES else extract(path)
        if r is None:
            print("no symbol in", path, file=sys.stderr)
            continue
        mask, col = r
        Image.fromarray((mask * 255).astype(np.uint8), "L").save(os.path.join(OUT, f"pedal-{n}.png"), optimize=True)
        colours[f"pedal-{n}"] = "".join(f"{round(c * 255):02x}" for c in col)
    blocks = os.path.join(ROOT, "resources", "blocks")
    if os.path.isdir(blocks):
        for f in sorted(os.listdir(blocks)):
            if f.endswith(".webp"):
                r = extract(os.path.join(blocks, f), (0.25, 0.85, 0.15, 0.85))
                if r is not None:
                    colours[f[:-5]] = "".join(f"{round(c * 255):02x}" for c in r[1])
    # the amps, half stacks and cabinets: how light the covering is (the median brightness in the middle, linear) and
    # the colour of whatever glows on it (none when nothing stands out)
    for folder, prefix, box in (("amps", "amp-", (0.35, 0.8, 0.12, 0.88)), ("amps", "stack-", (0.3, 0.85, 0.2, 0.8)),
                                ("cabs", "", (0.2, 0.85, 0.12, 0.88))):
        d = os.path.join(ROOT, "resources", folder)
        for f in sorted(os.listdir(d)):
            if not (f.endswith(".webp") and f.startswith(prefix)) or (prefix == "" and not f[0].isdigit()):
                continue
            a = np.asarray(Image.open(os.path.join(d, f)).convert("RGB")).astype(np.float32) / 255
            h, w = a.shape[:2]
            c = a[int(h * box[0]):int(h * box[1]), int(w * box[2]):int(w * box[3])]
            mx, mn = c.max(2), c.min(2)
            sat = (mx - mn) / np.maximum(mx, 1e-3)
            glow = (sat > 0.55) & (mx > 0.55)
            entry = {"lum": round(float(np.median(c.mean(2))), 3)}
            if glow.mean() > 0.004:
                entry["glow"] = "".join(f"{round(v * 255):02x}" for v in c[glow].mean(0))
            colours[f[:-5]] = entry
    with open(os.path.join(OUT, "alien_colours.json"), "w") as f:
        json.dump(colours, f, indent=1, sort_keys=True)
    print(len(colours), "colours")


if __name__ == "__main__":
    main()
