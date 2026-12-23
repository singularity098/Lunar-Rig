# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Fast playing composed from the owner's single notes (scenes.py), as clips for the tracking benchmark: a WAV and a
note list each, in the recordings' own format (tests/recordings/README.md).

    python3 tools/notenet/fast_clips.py OUTDIR [--clips CLIP ...]     # (only the notes of these clips)
"""
import argparse
import os
import struct

import numpy as np

import recordings
import scenes
from recordings import FIRST, NAMES, NOTES, RATE

SECONDS = 16


def runs(p, bpm, legato=0., overlap=0., repeat=0.):
    """16th notes, up and down a scale in one position"""
    r, gap = p.r, 15 / bpm
    while p.t < SECONDS - .5:
        root, fret, ladder = r.integers(12), r.integers(0, 13 if p.guitar else 8), []
        scale = [[0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10], [0, 3, 5, 7, 10]][r.integers(3)]
        for s, o in enumerate(p.strings):
            ladder += [(s, o + f) for f in range(fret, fret + 5) if (o + f - root) % 12 in scale and f <= p.frets(s) and (not ladder or o + f > ladder[-1][1])]
        i, step = r.integers(len(ladder)), 1
        for _ in range(16):
            if r.random() >= repeat:
                if r.random() < .2: step = -step
                if not 0 <= i + step < len(ladder): step = -step
                i += step
            s, m = ladder[i]
            old = p.sounding.get(s)
            hammer = old is not None and p.events[old]["midi"] != m and r.random() < legato
            p.play(s, m, p.t + r.normal(0, .003), p.t + gap * (1 + overlap), p.vel() / 2 - (3 if hammer else 0), .012, hammer)
            p.t += gap
        p.hush(p.t)
        p.t += .25


def strums(p, bpm, palm=None, size=6):
    """8th notes: chords, a new one every four"""
    gap = 30 / bpm
    while p.t < SECONDS - .5:
        chord = p.shape()[:size]
        for _ in range(4):
            p.strum(chord, p.t, palm, stop=p.t + gap * .85)
            p.t += gap
        if p.r.random() < .25:
            p.hush(p.t)
            p.t += .3


def arpeggios(p, bpm):
    gap = 15 / bpm
    while p.t < SECONDS - 1:
        chord = p.shape()
        for i in (list(range(len(chord))) + list(range(len(chord) - 2, 0, -1))) * 2:
            p.play(chord[i][0], chord[i][1], p.t, None, p.vel() / 2)
            p.t += gap
        p.hush(p.t, .05)
        p.t += .1


CLIPS = {}
for bpm in (100, 140, 180, 220): CLIPS[f"gtr-run-{bpm}"] = ("guitar", lambda p, b=bpm: runs(p, b))
for bpm in (100, 140, 180): CLIPS[f"bass-run-{bpm}"] = ("bass", lambda p, b=bpm: runs(p, b))
CLIPS |= {
    "gtr-run-legato-140": ("guitar", lambda p: runs(p, 140, legato=.6)), "gtr-run-ringing-120": ("guitar", lambda p: runs(p, 120, overlap=.5)),
    "gtr-run-repeats-160": ("guitar", lambda p: runs(p, 160, repeat=.6)), "bass-run-legato-120": ("bass", lambda p: runs(p, 120, legato=.6)),
    "gtr-strums-100": ("guitar", lambda p: strums(p, 100)), "gtr-strums-160": ("guitar", lambda p: strums(p, 160)),
    "gtr-chugs-120": ("guitar", lambda p: strums(p, 120, .07, 3)), "gtr-chugs-200": ("guitar", lambda p: strums(p, 200, .05, 3)),
    "gtr-arpeggios-80": ("guitar", lambda p: arpeggios(p, 80)), "gtr-arpeggios-140": ("guitar", lambda p: arpeggios(p, 140)),
    "gtr-double-stops-120": ("guitar", lambda p: strums(p, 120, None, 2)),
}


def lists(truth):
    """The truth as a note list's lines"""
    active, onset, _ = truth
    name = lambda n: NAMES[(n + FIRST) % 12] + str((n + FIRST) // 12 - 1)
    # (a note picked again while it rings starts a new line, a hair later)
    fresh = (onset[1:] == 1) & (onset[:-1] != 1)
    change = np.where((active[1:] != active[:-1]).any(1) | fresh.any(1))[0] + 1
    out = []
    for a, b in zip(np.r_[0, change], np.r_[change, len(active)]):
        notes = [name(n) for n in range(NOTES) if active[a, n] == 1] + ["?" + name(n) for n in range(NOTES) if active[a, n] == 2]
        if notes: out.append("%.4f %.4f %s" % ((a + 1) * 256 / RATE - .0053 * 0, (b + 1) * 256 / RATE, " ".join(notes)))
    return out


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--clips", nargs="*")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    bank = recordings.bank(a.clips)
    for k, (clip, (instrument, make)) in enumerate(CLIPS.items()):
        r = np.random.default_rng([77, k])
        p = scenes.Player(bank, r, instrument, SECONDS)
        p.tune = 0.
        make(p)
        for e in p.events:
            x = e["x"] * e["env"]
            i = max(0, e["at"])
            x = x[i - e["at"]:][:max(0, len(p.out) - i)]
            p.out[i:i + len(x)] += x
        x = p.out[:p.n]
        with open(os.path.join(a.out, clip + ".wav"), "wb") as f:
            f.write(b"RIFF" + struct.pack("<I", 36 + 4 * len(x)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 1, RATE, RATE * 4, 4, 32) + b"data" + struct.pack("<I", 4 * len(x)) + x.tobytes())
        open(os.path.join(a.out, clip + ".notes"), "w").write("\n".join(lists(p.truth())) + "\n")
    print(len(CLIPS), "clips")
