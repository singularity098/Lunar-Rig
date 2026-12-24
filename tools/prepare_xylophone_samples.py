#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Makes the Xylophone pedal's samples (resources/xylophone/<mallet>-<midi>-<layer>.mp3) from the xylophone of
Versilian Studios' VCSL, CC0 1.0 (public domain):

    git clone --depth 1 https://github.com/sgossner/VCSL
    python3 tools/prepare_xylophone_samples.py <that folder>       # numpy, scipy, soundfile; ffmpeg with libmp3lame

Every C and G from G4 to C8 as it sounds (a xylophone sounds an octave above what's written, which is what the files are
named after, two octaves below), struck softly (layer 0) and hard (layer 1) with soft (0), medium (1) and hard (2)
mallets, until each has died away.
"""
import glob
import os
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import soundfile as sf
from scipy.signal import resample

from prepare_piano_samples import midi_of, one_and_other, tuning, write_mp3

MALLETS = ["Soft", "Medium", "Hard"]
LAYERS = {"pp": 0, "ff": 1}
WRONG_BAR = "Xylo_Hard_G3_pp"  # this take is the F# beside it: played a semitone faster


def make(job):
    path, mallet, midi, layer, target = job
    x, sr = sf.read(path, always_2d=True)
    if os.path.basename(path).startswith(WRONG_BAR):
        x = resample(x, int(round(len(x) / 2.0 ** (1.0 / 12.0))))
    level = np.abs(x).max(1)
    start = max(0, int(np.argmax(level > 0.02 * level.max())) - int(0.001 * sr))
    # until it's 55 dB down
    size = int(0.03 * sr)
    steps = [np.sqrt((x[k:k + size] ** 2).mean()) for k in range(start, len(x) - size, size)]
    last = max(k for k, v in enumerate(steps) if v > max(steps) * 10 ** (-55 / 20)) + 1
    x = x[start:start + min(last * size, int(2.6 * sr))]
    a, y = one_and_other(x, sr)
    fade = int(0.25 * len(y))
    y[-fade:] *= (0.5 + 0.5 * np.cos(np.linspace(0.0, np.pi, fade)))[:, None]
    y *= 0.6 / np.abs(y).max()
    out = os.path.join(target, f"{mallet}-{midi:03d}-{layer}.mp3")
    write_mp3(y, sr, out, quality=0)
    loud = np.sqrt((y.mean(1)[:int(0.1 * sr)] ** 2).mean())
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    padded = np.concatenate([a, np.zeros(2 * sr)])
    return mallet, midi, layer, tuning(padded, sr, hz), 20 * np.log10(loud), os.path.getsize(out)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = os.path.join(sys.argv[1], "Idiophones/Struck Idiophones/Xylophone")
    target = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "resources", "xylophone")
    os.makedirs(target, exist_ok=True)
    jobs = []
    for k, mallet in enumerate(MALLETS):
        for path in glob.glob(os.path.join(folder, mallet + " Mallets", "*.wav")):
            _, _, name, layer, *_ = os.path.basename(path).split("_")
            jobs.append((path, k, midi_of(name) + 12, LAYERS[layer], target))
    with ThreadPoolExecutor(4) as pool:
        done = sorted(pool.map(make, jobs))
    # for kXyloNotes (src/engine/blocks/XylophoneBlock.cpp): midi, tuning in cents, each layer's level in dB
    for (mallet, midi, _, cents, soft, _), (_, _, _, _, hard, _) in zip(done[::2], done[1::2]):
        print(f"    {{ {midi}, {cents:.1f}f, {{ {soft:.1f}f, {hard:.1f}f }} }}, // {MALLETS[mallet]}")
    print(f"{len(done)} samples, {sum(d[-1] for d in done) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
