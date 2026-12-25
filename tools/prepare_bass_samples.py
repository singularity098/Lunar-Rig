#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Makes the Bass pedal's samples (resources/bass/<bass>-<midi>-<layer>.mp3) from Karoryfer Samples' bass guitars and double
bass, all CC0 1.0 (public domain). In one folder:

    for r in black-and-blue-basses fashionbass growlybass meatbass pastabass swagbass; do
        git clone --depth 1 https://github.com/sfzinstruments/karoryfer.$r; done
    python3 tools/prepare_bass_samples.py <that folder> [bass ...]     # numpy, scipy, soundfile; ffmpeg with libmp3lame

Eight notes of each, a fourth or so apart, soft (layer 0) and hard (1), mono (a bass goes down the middle), up to five
seconds, each put in tune (a string played hard is sharp, by up to a third of a semitone on the lowest). It prints each set's lines
for src/engine/blocks/BassBlock.cpp: midi, tuning in cents (0), each layer's level in dB.

Six are the recordings, with their dead spots evened out (RING): the pedal does the amp. Three are basses nobody has recorded for
everyone to use, made from ones somebody has:

- slap: the Jazz bass, played hard enough that its strings hit the frets, which is what a slap is; its middle scooped, its attack
  up and its highs ringing on, as new strings do.
- fretless: the same bass, played less hard. A fretless string buzzes along the bare board, so a note opens after it's plucked
  ("mwah") where a fretted one only gets darker: the filter opens over the first fifth of a second.
- acoustic: a short-scale bass's round wound strings, heard through a wooden body: its air, its top and back, and some
  seventy resonances above them.
"""
import os
import re
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
import soundfile as sf
from scipy.signal import butter, fftconvolve, istft, resample, sosfilt, stft

from prepare_piano_samples import write_mp3

NOTES = {"c": 0, "db": 1, "d": 2, "eb": 3, "e": 4, "f": 5, "gb": 6, "g": 7, "ab": 8, "a": 9, "bb": 10, "b": 11}
WANTED = [23, 28, 33, 38, 43, 48, 54, 60]
# bass: (files with {n} for the note, {l} for the layer; its soft and hard layers; how far the notes sound from their names (some
# are named as a bass is written, an octave up); longest in seconds)
BB, PASTA = "karoryfer.black-and-blue-basses/Samples/", "karoryfer.pastabass/samples/"
SETS = {
    "studio": ("karoryfer.fashionbass/notes/{n}_{l}_rr1.wav", ("p", "f"), 0, 5.0),
    "rock": (BB + "babyblue/reg/babyblue_{n}_{l}_rr1.wav", ("f", "ff"), -12, 5.0),
    "metal": ("karoryfer.growlybass/sustain/{n}_{l}_rr1.wav", ("f", "ff"), -12, 5.0),
    "vintage": ("karoryfer.swagbass/notes/{n}_{l}_rr1.wav", ("f", "fff"), -12, 3.5),
    "muted": (PASTA + "tagliatelle/{n}_{l}_rr1.wav", ("vl1", "vl3"), -12, 2.0),
    "slap": ("karoryfer.growlybass/sustain/{n}_{l}_rr2.wav", ("f", "ff"), -12, 4.0),
    "fretless": ("karoryfer.growlybass/sustain/{n}_{l}_rr3.wav", ("p", "f"), -12, 5.0),
    "upright": ("karoryfer.meatbass/Samples/pizz/{n}_{l}_rr1.wav", ("vl2", "vl4"), 0, 3.5),
    "acoustic": (PASTA + "spaghetti/{n}_{l}_rr1.wav", ("vl1", "vl3"), -12, 4.5),
}


def shaped(x, sr, gain):
    """x with gain(f, t) dB on it: f in Hz by t in seconds since its start"""
    size = 1024
    f, t, z = stft(x, sr, nperseg=size, noverlap=size * 7 // 8)
    z *= 10 ** (gain(np.maximum(f, 20.0)[:, None], np.maximum(t, 0.0)[None, :]) / 20)
    return istft(z, sr, nperseg=size, noverlap=size * 7 // 8)[1][:len(x)]


def hump(f, centre, octaves):
    return np.exp(-0.5 * (np.log2(f / centre) / octaves) ** 2)


def above(f, corner):
    """0 well under the corner, 1 well over it"""
    return 1.0 / (1.0 + (corner / f) ** 2)


def slap(x, sr, hz):
    return shaped(x, sr, lambda f, t: 6.0 * hump(f, 75.0, 0.9) - 8.0 * hump(f, 450.0, 0.7) + 2.0 * above(f, 2500.0)
                  + 4.0 * np.exp(-t / 0.012) * above(f, 900.0) + 5.0 * np.minimum(t, 0.9) * above(f, 900.0))


def fretless(x, sr, hz):
    def gain(f, t):
        opened = 1.0 - np.exp(-t / 0.07)
        corner = 260.0 + 1500.0 * opened * np.exp(-t / 2.5) + 2.0 * hz
        # (its two-pole low-pass; the hump that rides up with it; and the harmonics the buzzing board keeps alive)
        return (-10.0 * np.log10(1.0 + (f / corner) ** 4) + 9.0 * opened * np.exp(-t / 1.2) * hump(f, 350.0 + 550.0 * opened, 0.6)
                + 9.0 * np.minimum(t, 0.8) * hump(f, 900.0, 1.0))
    return shaped(x, sr, gain)


def acoustic(x, sr, hz):
    rnd = np.random.default_rng(5)
    t = np.arange(int(0.5 * sr)) / sr
    # the air in it, its top, its back; then more and more, closer and closer together, dying sooner (each about 1 in 25 a cycle)
    modes = [(68.0, 7.0, 1.0), (128.0, 13.0, 0.9), (171.0, 16.0, 0.6), (236.0, 18.0, 0.5), (305.0, 20.0, 0.45)]
    modes += [(f * rnd.uniform(0.98, 1.02), rnd.uniform(20.0, 34.0), rnd.uniform(0.25, 0.6)) for f in np.geomspace(370.0, 7500.0, 70)]
    body = np.zeros(len(t))
    for f, q, level in modes:
        body += level * (f / 300.0) ** 0.25 * np.pi * f / q * np.exp(-np.pi * f / q * t) * np.sin(2 * np.pi * f * t + rnd.choice([0.0, np.pi]))
    y = 0.55 * x + 0.9 * fftconvolve(x, body / sr)[:len(x)]
    # bronze strings, close to a microphone
    return shaped(y, sr, lambda f, t: 9.0 * above(f, 1800.0) + 4.0 * np.exp(-t / 0.015) * above(f, 1200.0))


MADE = {"slap": slap, "fretless": fretless, "acoustic": acoustic}

# How long a note has to ring: dB it may lose soon after the pluck, and then a second. Real necks have dead spots, a low E among them
RING = {"studio": (5.0, 2.5), "rock": (6.0, 3.0), "metal": (6.0, 2.5), "vintage": (7.0, 4.0), "slap": (6.0, 2.5), "muted": (8.0, 6.0),
        "fretless": (5.0, 2.5), "upright": (8.0, 5.5), "acoustic": (6.0, 3.0)}


def evened(x, sr, name):
    """x with its level held up where it dies away sooner than RING says, by up to 12 dB"""
    soon, then = RING[name]
    size = int(0.05 * sr)
    power = np.convolve(x ** 2, np.ones(2 * size) / (2 * size), "same")[::size]
    t = np.arange(len(power)) * size / sr
    level = 10 * np.log10(power + 1e-12)
    start = level[(t >= 0.05) & (t <= 0.25)].max()
    wanted = start - soon * (1 - np.exp(-np.maximum(0, t - 0.15) / 0.5)) - then * np.maximum(0, t - 0.15)
    up = np.clip(wanted - level, 0, 12) * np.clip((t - 0.15) / 0.2, 0, 1)
    up = np.convolve(np.pad(up, 3, "edge"), np.hanning(9)[1:-1] / np.hanning(9).sum(), "valid")
    return x * 10 ** (np.interp(np.arange(len(x)) / sr, t, up) / 20)


def tuning(x, sr, midi):
    """How far the note is from midi, in cents, by its partials together: a low string's fundamental says little, and may be weak"""
    seg = x[int(0.12 * sr):int(1.62 * sr)]
    size = 1 << 19
    spectrum = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), size))
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    scan = np.arange(-90.0, 90.0, 0.5)
    sums = [sum(np.sqrt(spectrum[int(hz * h * 2 ** (c / 1200) / sr * size)]) for h in range(1, 6)) for c in scan]
    return float(scan[int(np.argmax(sums))])


def make(job):
    source, name, note, midi, layer, target = job
    pattern, layers, _, seconds = SETS[name]
    x, sr = sf.read(os.path.join(source, pattern.format(n=note, l=layers[layer])), always_2d=True)
    x = x[:, 0]
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    x = sosfilt(butter(2, max(18.0, 0.6 * hz), "high", fs=sr, output="sos"), x)  # the room's rumble
    level = np.abs(x)
    peak = int(np.argmax(level[:int(0.5 * sr)]))
    before = np.where(level[:peak] < 0.03 * level[peak])[0]
    start = max(0, (int(before[-1]) if len(before) else 0) - int(0.002 * sr))
    # (its first quiet samples may be a crossing of zero within the note: the first of the run before the peak that stays loud)
    size = int(0.004 * sr)
    loud = [level[k:k + size].max() > 0.04 * level[peak] for k in range(0, peak, size)]
    first = len(loud)
    while first > 0 and loud[first - 1]:
        first -= 1
    start = max(0, min(start, first * size) - int(0.001 * sr))
    x = x[start:]
    cents = tuning(np.concatenate([x, np.zeros(2 * sr)]), sr, midi)
    x = np.concatenate([x, np.zeros(sr)])
    x = resample(x, int(round(len(x) * 2 ** (cents / 1200))))[:len(x) - sr]
    if name in MADE:
        x = MADE[name](x, sr, hz)
    x = evened(x, sr, name)
    x[:int(0.001 * sr)] *= np.linspace(0.0, 1.0, int(0.001 * sr))
    x = x[:int(np.interp(midi, [23, 40, 62], [1.0, 0.95, 0.75]) * seconds * sr)]
    steps = np.array([np.sqrt((x[k:k + size * 8] ** 2).mean()) for k in range(0, len(x) - size * 8, size * 8)])
    y = x[:(int(np.max(np.where(steps > steps.max() * 10 ** (-52 / 20))[0])) + 1) * size * 8].copy()
    fade = int(0.35 * len(y))
    y[-fade:] *= 0.5 + 0.5 * np.cos(np.linspace(0.0, np.pi, fade))
    y *= 0.7 / np.abs(y).max()
    out = os.path.join(target, f"{name}-{midi:03d}-{layer}.mp3")
    write_mp3(y, sr, out, 5)
    # (as loud as it's heard: under 60 Hz less, so that the low notes aren't turned down for what's felt)
    heard = sosfilt(butter(1, 60.0, "high", fs=sr, output="sos"), y)[:int(0.2 * sr)]
    return midi, layer, 20 * np.log10(np.sqrt((heard ** 2).mean())), os.path.getsize(out), len(y) / sr


def notes_of(source, name):
    """The recorded notes nearest the wanted ones"""
    pattern, layers, moved, _ = SETS[name]
    folder, file = os.path.split(os.path.join(source, pattern))
    found = {}
    for f in os.listdir(folder):
        m = re.fullmatch(file.format(n=r"([a-g]b?)(\d)", l=layers[0]), f)
        if m:
            found[NOTES[m[1]] + 12 * (int(m[2]) + 1) + moved] = m[1] + m[2]
    if not found:
        sys.exit(f"{name}: no recordings in {folder}")
    return sorted({(m, found[m]) for m in (min(found, key=lambda k: (abs(k - w), k)) for w in WANTED)})


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    source = os.path.abspath(sys.argv[1])
    target = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "resources", "bass")
    os.makedirs(target, exist_ok=True)
    total, seconds = 0, 0.0
    with ProcessPoolExecutor(4) as pool:
        for name in sys.argv[2:] or SETS:
            done = sorted(pool.map(make, [(source, name, note, midi, layer, target) for midi, note in notes_of(source, name) for layer in (0, 1)]))
            total += sum(d[3] for d in done)
            seconds += sum(d[4] for d in done)
            print(f"    // {name}: {len(done)} samples, {sum(d[3] for d in done) / 1e3:.0f} KB")
            line = "   "
            for soft, hard in zip(done[::2], done[1::2]):
                line += f" {{ {soft[0]}, 0.0f, {{ {soft[2]:.1f}f, {hard[2]:.1f}f }} }},"
            print(line)
    print(f"{total / 1e6:.1f} MB, {seconds:.0f} s")


if __name__ == "__main__":
    main()
