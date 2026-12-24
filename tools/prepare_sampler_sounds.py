#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Makes the Sampler's built-in sounds (resources/sounds/<Name>.flac) from freesound.org recordings, every one CC0 1.0 (public
domain): resources/sounds/README.md lists them.

    python3 tools/prepare_sampler_sounds.py <a folder with the recordings, named <freesound id>.<ext>>   # numpy, scipy, soundfile, ffmpeg

Of each, the sound itself is kept, cut where it starts and ends, faded, and brought to the same loudness. The sung ones
("flat") are also put on one steady note, the recording sped up and slowed down along its own pitch: a voice slides about,
and a melody played with it would sound out of tune.
"""
import glob
import os
import subprocess
import sys

import numpy as np
import soundfile as sf
from scipy.ndimage import median_filter
from scipy.signal import butter, sosfiltfilt

SR = 44100
# name: (id, which of its sounds (0 the loudest, else seconds near it), longest in seconds, flat?)
SOUNDS = {
    "Nyan": (625317, 0, 0.42, True),
    "Nya": (336012, 0, 0.40, True),
    "Cat": (262312, 0, 1.2, False),
    "Cat 2": (338275, 0, 1.2, False),
    "Kitten": (461551, 0, 1.0, False),
    "Dog": (273689, 0, 0.6, False),
    "Puppy": (427167, 0, 0.6, False),
    "Duck": (242664, 0, 0.6, False),
    "Goat": (188182, 0, 1.6, False),
    "Cow": (233133, 0, 1.6, False),
    "Rooster": (435508, 0, 2.2, False),
    "Rubber Chicken": (521706, 0, 1.6, False),
    "Squeaky Toy": (448817, 0, 1.2, False),
    "Clown Horn": (482657, 0, 0.9, False),
    "Kazoo": (506307, 0, 1.6, False),
    "Jaw Harp": (626482, 0, 1.6, False),
    "Mouth Pop": (258269, 0, 0.4, False),
    "Burp": (399758, 0, 1.6, False),
}


def load(source, number):
    path = [f for f in glob.glob(os.path.join(source, f"{number}.*")) if not f.endswith(".txt")]
    if not path:
        sys.exit(f"no {number}.* in {source}")
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path[0], "-ac", "1", "-ar", str(SR), "-f", "f32le", "-"], capture_output=True, check=True)
    x = np.frombuffer(raw.stdout, np.float32).astype(float)
    return sosfiltfilt(butter(2, 60.0, "high", fs=SR, output="sos"), x)


def cut(x, at, longest):
    size = int(0.01 * SR)
    level = np.array([np.sqrt((x[k:k + size] ** 2).mean()) for k in range(0, len(x) - size, size)])
    smooth = np.convolve(level, np.ones(5) / 5, "same")
    top = int(np.argmax(smooth)) if at == 0 else int(at * 100)
    floor = smooth[top] * 10 ** (-32 / 20)
    a = b = top
    while a > 0 and smooth[a - 1:a].max(initial=0) > floor:
        a -= 1
    while b < len(smooth) - 1 and smooth[b + 1:b + 5].max(initial=0) > floor:
        b += 1
    a = max(0, a * size - int(0.004 * SR))
    y = x[a:min(len(x), (b + 1) * size, a + int(longest * SR))].copy()
    y[:int(0.003 * SR)] *= np.linspace(0, 1, int(0.003 * SR))
    fade = min(int(0.06 * SR), len(y) // 4)
    y[-fade:] *= 0.5 + 0.5 * np.cos(np.linspace(0, np.pi, fade))
    return y


def pitches(x, low=90, high=1300):
    """(seconds, Hz, clarity) every 5 ms"""
    n, out = int(0.03 * SR), []
    for k in range(0, max(1, len(x) - n), int(0.005 * SR)):
        w = x[k:k + n] - x[k:k + n].mean()
        r = np.fft.irfft(np.abs(np.fft.rfft(w, 4 * n)) ** 2)[:n]
        e = np.cumsum(w * w)
        lags = np.arange(1, SR // low)
        r = r[lags] / np.sqrt(e[n - 1 - lags] * (e[-1] - e[lags - 1]) + 1e-12)
        r[:SR // high] = 0
        ok = np.where(r > 0.88 * r.max())[0]
        j = ok[0]
        while j + 1 < len(r) and r[j + 1] > r[j]:
            j += 1
        out.append(((k + n / 2) / SR, SR / lags[j], r[j] if np.sqrt((w * w).mean()) > 0.03 * np.abs(x).max() else 0.0))
    return np.array(out).T


def flatten(x):
    t, hz, clear = pitches(x)
    good = clear > 0.75
    note = np.median(hz[good])
    good &= np.abs(np.log2(hz / note)) < 0.6
    track = median_filter(np.interp(t, t[good], hz[good]), 7)
    speed = np.interp(np.arange(len(x)) / SR, t, note / track)
    # where in the recording each output sample is
    at = np.concatenate([[0.0], np.cumsum(speed)])
    at = at[at < len(x) - 1]
    return np.interp(np.arange(int(len(at))), np.arange(len(at)), np.interp(at, np.arange(len(x)), x))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    target = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "resources", "sounds")
    os.makedirs(target, exist_ok=True)
    total = 0
    for name, (number, at, longest, flat) in SOUNDS.items():
        y = cut(load(sys.argv[1], number), at, longest)
        if flat:
            y = flatten(y)
        n = int(0.05 * SR)
        loud = max(np.sqrt((y[k:k + n] ** 2).mean()) for k in range(0, max(1, len(y) - n), n // 2))
        y *= min(0.24 / loud, 0.95 / np.abs(y).max())
        path = os.path.join(target, name + ".flac")
        sf.write(path, y, SR, "PCM_16")
        t, hz, clear = pitches(y)
        ok = clear > 0.7
        spread = 1200 * np.log2(hz[ok] / np.median(hz[ok])) if ok.sum() else np.array([0.0])
        total += os.path.getsize(path)
        print(f"{name:15s} {len(y) / SR:.2f} s {os.path.getsize(path) / 1e3:5.0f} KB  {np.median(hz[ok]) if ok.sum() else 0:5.0f} Hz +-{np.percentile(np.abs(spread), 80):4.0f} ct  voiced {ok.mean():.0%}")
    print(f"{total / 1e6:.2f} MB")


if __name__ == "__main__":
    main()
