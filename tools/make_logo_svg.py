#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Draws the logo's mark into resources/logo/lunar-rig.svg, -stacked.svg and -icon.svg, leaving their letters alone.

The mark (the owner's pick, 2026-12-23, "20C-2" of the mockups): a moon almost black but for a thin lit sliver at the
lower left, and a meteor striking its dark side from the upper right, whose flash lights the ground a little. It also
reads as a volume knob turned up, the meteor its pointer. It's in three groups, which tools/render_logo.js renders as
the plugin's layers: "moon" (the dark disc and its craters' shadows), "mark" (everything in the theme's colour: the
sliver, the flash, the craters' lit walls, the debris, the meteor's halo) and "meteor" (white).

Run from the repository root: python3 tools/make_logo_svg.py, then node tools/render_logo.js and
python3 tools/embed_logo.py
"""
import math
import pathlib
import re

DIR = pathlib.Path(__file__).resolve().parent.parent / "resources" / "logo"

# file: the moon's centre, and the drawing's scale (the moon is 2 * R across at 1). The meteor's tail reaches further up
# than the moon does, so each has room over it to match the room under the moon (owner, 2026-12-23: the top was too
# close); beside the name the moon sits a hair low on the letters for it
PLACES = {"lunar-rig": (67.3, 77.5, 0.86), "lunar-rig-stacked": (481.0, 208.0, 1.85), "lunar-rig-icon": (68.0, 76.0, 0.92)}

R = 62.0                 # the moon's radius; the drawing's origin is its centre
SLIVER = 5.5             # the lit rim where it's thickest
BLUE, PINK, VIOLET = "#7278fe", "#c688d6", "#a85eea"
STRIKE = 40.0            # how far from the centre the meteor lands, at half past one
LIGHT, REACH = 0.62, 62  # the flash: its strength and how far it reaches
CRATER_CONTRAST = 0.35   # (owner: flatter than the first drawing, which was 1)
# clock angle, distance from the centre, radius
CRATERS = [(218, 47, 8), (250, 49, 5.2), (196, 52, 4.6), (236, 32, 4.2), (268, 54, 3), (180, 53, 3), (330, 38, 6.5),
           (112, 42, 7), (300, 20, 4.6), (146, 24, 4), (18, 50, 4), (76, 52, 4.4), (5, 24, 3.2), (352, 54, 2.6),
           (130, 56, 2.6), (88, 20, 2.6), (305, 50, 3.6), (160, 43, 2.4), (285, 38, 2.2), (205, 20, 2.4), (38, 57, 2.2)]
# clock angle from the meteor's, length, width
DEBRIS = [(-62, 19, 1.8), (-38, 27, 2), (-20, 20, 1.5), (21, 22, 1.5), (40, 28, 2), (64, 18, 1.8)]


def at(clock, r):
    """The point r from the centre at a clock angle in degrees (0 up, 90 right)"""
    t = math.radians(clock)
    return r * math.sin(t), -r * math.cos(t)


def circle(c, r):
    return f"M{c[0] - r:.2f} {c[1]:.2f}a{r:.2f} {r:.2f} 0 1 0 {2 * r:.2f} 0a{r:.2f} {r:.2f} 0 1 0 {-2 * r:.2f} 0Z"


def drop(clock, tail, head, width, origin=(0, 0)):
    """A streak from a point at `tail` to a round head at `head`, both distances from origin"""
    ux, uy = at(clock, 1)
    h = width / 2

    def p(r, side):
        return f"{ux * r - uy * side + origin[0]:.2f} {uy * r + ux * side + origin[1]:.2f}"
    return f"M{p(tail, 0)}L{p(head, h)}A{h} {h} 0 0 {1 if tail > head else 0} {p(head, -h)}Z"


def stops(items):
    return "".join(f'<stop offset="{o}" stop-color="{c}"' + (f' stop-opacity="{a:.3g}"' if a < 1 else "") + "/>"
                   for o, c, a in items)


def linear(name, a, b, items):
    return (f'    <linearGradient id="{name}" gradientUnits="userSpaceOnUse" x1="{a[0]:.1f}" y1="{a[1]:.1f}" '
            f'x2="{b[0]:.1f}" y2="{b[1]:.1f}">{stops(items)}</linearGradient>')


def radial(name, c, r, items):
    return (f'    <radialGradient id="{name}" gradientUnits="userSpaceOnUse" cx="{c[0]:.1f}" cy="{c[1]:.1f}" '
            f'r="{r}">{stops(items)}</radialGradient>')


def mark(cx, cy, scale):
    """The defs and the three groups"""
    hit = at(45, STRIKE)
    defs, moon, tinted = [], [], []

    # the dark moon: a tenth of a violet moon's brightness
    defs.append(radial("ground", at(225, 34), 88, [(0, "#111119", 1), (0.3, "#0b0c19", 1), (0.55, "#0b0612", 1),
                                                   (0.8, "#07050d", 1), (1, "#06040a", 1)]))
    defs.append(radial("flash", hit, REACH, [(o, c, a * LIGHT) for o, c, a in (
        (0, "#ffe9fb", 1), (0.07, "#e9b4ea", 0.8), (0.18, PINK, 0.5), (0.36, VIOLET, 0.27), (0.62, "#6a3fb0", 0.11),
        (1, "#6a3fb0", 0))]))
    # the sliver fades out where the meteor comes in
    defs.append(linear("ring", at(225, R), at(45, R), [(0, BLUE, 1), (0.45, PINK, 1), (0.8, VIOLET, 1),
                                                       (1, VIOLET, 0)]))
    defs.append(linear("halo", at(45, R + 38), at(45, STRIKE), [(0, PINK, 0), (0.55, PINK, 0.45), (1, PINK, 0.6)]))
    defs.append(linear("tail", at(45, R + 34), at(45, STRIKE), [(0, "#f4f6fb", 0), (0.55, "#f4f6fb", 0.75),
                                                                (1, "#f4f6fb", 1)]))
    # (a little smaller than the sliver's edge, so no dark line shows round it)
    moon.append(f'<path d="{circle((0, 0), R - 0.6)}" fill="url(#ground)"/>')

    shadows, walls = [], []
    for clock, r, size in CRATERS:
        x, y = at(clock, r)
        dx, dy = x - hit[0], y - hit[1]
        near = max(0.0, 1 - math.hypot(dx, dy) / (REACH * 1.25)) ** 1.6 * LIGHT
        squash = max(0.38, math.sqrt(1 - (r / (R + 1)) ** 2)) # seen at a slant near the rim
        away = math.degrees(math.atan2(dx, -dy))              # the wall that catches the flash is the far one
        place = f'transform="translate({x:.2f} {y:.2f}) rotate({clock}) scale(1 {squash:.2f}) rotate({away - clock:.1f})"'
        dark = CRATER_CONTRAST * (0.45 + 0.3 * min(1, near * 2))
        lit = CRATER_CONTRAST * (0.10 + 0.85 * near)
        shadows.append(f'<circle {place} r="{size}" fill="#05040a" fill-opacity="{dark:.3f}"/>')
        k = f"{size * 1.3:.2f}"
        walls.append(f'<path {place} d="M{-size} 0A{size} {size} 0 0 1 {size} 0A{k} {k} 0 0 0 {-size} 0Z" '
                     f'fill="#e3b9ee" fill-opacity="{lit:.3f}"/>')
    moon += shadows
    # the flash doesn't reach into the craters as much as onto the ground
    defs.append(f'    <mask id="open" maskUnits="userSpaceOnUse" x="{-R}" y="{-R}" width="{2 * R}" height="{2 * R}">'
                f'<rect x="{-R}" y="{-R}" width="{2 * R}" height="{2 * R}" fill="white"/>'
                + "".join(s.replace("#05040a", "black") for s in shadows) + "</mask>")
    tinted.append(f'<path d="{circle((0, 0), R)}" fill="url(#flash)" mask="url(#open)"/>')
    tinted += walls
    inner = at(45, SLIVER / 2)
    tinted.append(f'<path d="{circle((0, 0), R)}{circle(inner, R - SLIVER / 2)}" fill="url(#ring)" fill-rule="evenodd"/>')
    for i, (turn, length, width) in enumerate(DEBRIS):
        a, b = (tuple(p + h for p, h in zip(at(45 + turn, d), hit)) for d in (length, 6))
        defs.append(linear(f"debris{i}", a, b, [(0, "#f3c6ea", 0), (0.55, "#f3c6ea", 0.75), (1, "#f3c6ea", 1)]))
        tinted.append(f'<path d="{drop(45 + turn, length, 6, width, hit)}" fill="url(#debris{i})"/>')
    tinted.append(f'<path d="{drop(45, R + 38, STRIKE, 13)}" fill="url(#halo)"/>')

    move = f'transform="translate({cx:g} {cy:g}) scale({scale:g})"' if scale != 1 else f'transform="translate({cx:g} {cy:g})"'

    def group(name, parts):
        return f'  <g id="{name}" {move}>\n    ' + "\n    ".join(parts) + "\n  </g>"
    return ("  <defs>\n" + "\n".join(defs) + "\n  </defs>",
            "\n".join([group("moon", moon), group("mark", tinted),
                       group("meteor", [f'<path d="{drop(45, R + 34, STRIKE, 7)}" fill="url(#tail)"/>'])]))


def main():
    for name, place in PLACES.items():
        path = DIR / f"{name}.svg"
        svg = path.read_text()
        head = re.match(r"<svg [^>]*>\s*<title>[^<]*</title>", svg).group(0)
        letters = re.search(r'  <g id="wordmark"[\s\S]*?</g>\n', svg)
        defs, groups = mark(*place)
        path.write_text(f"{head}\n{defs}\n{groups}\n{letters.group(0) if letters else ''}</svg>\n")
        print(path.relative_to(DIR.parent.parent))


if __name__ == "__main__":
    main()
