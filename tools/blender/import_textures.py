# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Brings the owner's Krea-2 textures (docs/RealGearTextures.md) into tools/blender/textures/ under their names.

    python3 tools/blender/import_textures.py DIR

DIR holds Krea-2's files as it names them, Krea-2_000NN_.png. The owner made them in the doc's order, so file NN is
the doc's item NN (2026-12-09: 1-19, 22-26, 28 and the five optional ones, 29-33; 20, 21 and 27 were dropped), and
34-62 are extras the owner made beside them, named here by what they show. Each is flattened (its lighting's slow
gradient divided out, so a tile doesn't show a bright corner when repeated) and saved as WebP. Needs Pillow and NumPy.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "textures")

NAMES = {
    1: "tolex-bronco-black", 2: "tolex-cream-rough", 3: "tolex-brown", 4: "tolex-oxblood", 5: "tolex-orange",
    6: "tolex-diamond-black", 7: "tolex-blue-check", 8: "tweed", 9: "carpet-black", 10: "duratex",
    11: "wood-walnut", 12: "grille-salt-pepper", 13: "grille-silver-sparkle", 14: "grille-wheat",
    15: "grille-oxblood", 16: "grille-tweed-stripe", 17: "grille-diamond-fawn", 18: "grille-beige-basket",
    19: "grille-black-jute", 22: "pedal-hammertone", 23: "pedal-sparkle", 24: "pedal-wrinkle",
    25: "pedal-raw-aluminium", 26: "pedal-powder", 28: "leather-black", 29: "tolex-red", 30: "tolex-rhino-blue",
    31: "anodized-black", 32: "grille-black-silver-stripe", 33: "tolex-snakeskin",
    # the owner's extras
    34: "brushed-steel", 36: "brushed-aluminium", 37: "brushed-black", 38: "diamond-plate",
    39: "grille-black-mesh", 42: "grille-gray-screen", 43: "grille-wire-mesh", 44: "brushed-dark-vertical",
    45: "matte-black", 46: "black-stone", 47: "tolex-croc-black", 48: "rubber-treadle", 50: "relic-rust",
    51: "pedal-flake-black", 52: "swirl-steel", 53: "anodized-red", 54: "brushed-red", 55: "satin-gray",
    56: "relic-bronze", 57: "brushed-iridescent", 58: "pedal-hammertone-gray", 59: "engine-turned",
    62: "anodized-gold",
}


def flatten(im):
    """Divides out the photo's lighting: the image over a heavy blur of itself, times its mean"""
    a = np.asarray(im).astype(np.float32)
    blur = np.asarray(im.filter(ImageFilter.GaussianBlur(radius=im.width / 10))).astype(np.float32)
    mean = a.reshape(-1, 3).mean(axis=0)
    out = a / np.maximum(blur, 1.0) * mean
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8))


def main():
    src = sys.argv[1]
    os.makedirs(OUT, exist_ok=True)
    for f in sorted(os.listdir(src)):
        if not (f.startswith("Krea-2_") and f.endswith(".png")):
            continue
        n = int(f[7:12])
        if n not in NAMES:
            print("skipped", f)
            continue
        im = flatten(Image.open(os.path.join(src, f)).convert("RGB"))
        im.save(os.path.join(OUT, NAMES[n] + ".webp"), "WEBP", quality=92, method=6)
        print(f, "->", NAMES[n])


if __name__ == "__main__":
    main()
