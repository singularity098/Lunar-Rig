# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Makes the note network's training data: composed scenes and the recordings themselves, as the features the plugin
computes (features.cpp: NoteFeatures.hpp) and targets.

    python3 tools/notenet/dataset.py OUTDIR --hours 3 [--hold CLIP ...] [--seed N]

--hold leaves clips out altogether (their notes out of the bank too), to test on them. Needs NumPy, SciPy and g++."""
import argparse
import os
import subprocess
import sys
from multiprocessing import Pool

import numpy as np

import recordings
import scenes
from recordings import NOTES, RATE

HERE = os.path.dirname(os.path.abspath(__file__))
COUNT = 1292                    # NoteFeatures::kCount
SECONDS = 12
G = {}


def tool(out):
    exe = os.path.join(out, "features")
    subprocess.run(["g++", "-std=c++20", "-O3", "-mavx2", "-mfma", "-mf16c", "-I" + os.path.join(recordings.ROOT, "src"), os.path.join(HERE, "features.cpp"), "-o", exe], check=True)
    return exe


def features(out, name, x):
    raw = os.path.join(out, name + ".f32")
    np.asarray(x, np.float32).tofile(raw)
    subprocess.run([os.path.join(out, "features"), raw, os.path.join(out, name + ".feat")], check=True)
    os.remove(raw)
    return os.path.getsize(os.path.join(out, name + ".feat")) // (2 * COUNT)


def save(out, name, x, targets):
    hops = features(out, name, x)
    a, o, m = (t[:hops] for t in targets)
    np.savez_compressed(os.path.join(out, name + ".npz"), active=a, onset=o, mono=m)
    return name, hops


def scene(job):
    out, seed, k = job
    r = np.random.default_rng([seed, k])
    kind = scenes.Modelled if r.random() < G["modelled"] else scenes.Player
    player = kind(G["bank"], r, "guitar" if r.random() < .7 else "bass", SECONDS)
    x, truth = player.perform()
    return save(out, f"scene-{k:05d}", scenes.colour(x, r), truth)


def real(job):
    """A clip as it is (take 0), or resampled up to two semitones and coloured"""
    out, seed, clip, take = job
    r = np.random.default_rng([seed, take, sum(map(ord, clip))])
    x, shift, speed = recordings.audio(clip), 0, 1.
    if take:
        shift = int(r.integers(-2, 3))
        speed = 2 ** ((shift + r.normal(0, .08)) / 12)
        x = scenes.colour(np.interp(np.arange(0, len(x) - 1, speed), np.arange(len(x)), x), r)
    return save(out, f"real-{clip}-{take}", x, recordings.targets(clip, len(x) // 256, speed, shift))


def setup(hold, modelled):
    G["bank"], G["modelled"] = recordings.bank([c for c in recordings.BANK if c not in hold]), modelled


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("out")
    p.add_argument("--hours", type=float, default=3)
    p.add_argument("--hold", nargs="*", default=[])
    p.add_argument("--takes", type=int, default=4)
    p.add_argument("--modelled", type=float, default=.2, help="the share of scenes on guitars made up of partials")
    p.add_argument("--threads", type=int, default=os.cpu_count())
    p.add_argument("--seed", type=int, default=1)
    a = p.parse_args()
    os.makedirs(a.out, exist_ok=True)
    tool(a.out)
    clips = [c for c in recordings.clips() if c not in a.hold]
    with Pool(a.threads, setup, (a.hold, a.modelled)) as pool:
        done = pool.map(real, [(a.out, a.seed, c, t) for t in range(a.takes) for c in clips], 1)
        done += pool.map(scene, [(a.out, a.seed, k) for k in range(int(a.hours * 3600 / SECONDS))], 4)
    with open(os.path.join(a.out, "index.txt"), "w") as f:
        for name, hops in done: f.write(f"{name}\t{hops}\n")
    print(len(done), "pieces,", round(sum(h for _, h in done) * 256 / RATE / 3600, 2), "hours")
