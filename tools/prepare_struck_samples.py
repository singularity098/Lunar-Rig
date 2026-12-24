#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Makes the samples of the Xylophone pedal's other instruments (resources/xylophone/<set>-<midi>-<layer>.mp3) and of the
Banjo's (resources/banjo/), from recordings that are all CC0 1.0 (public domain):

    git clone --depth 1 https://github.com/sgossner/VCSL              # marimba, vibes, glockenspiel, bells, balafon, harp, zither
    git clone --depth 1 https://github.com/sfzinstruments/ganjo       # banjo: a six-string one
    git clone --depth 1 https://github.com/freepats/ukulele1          # ukulele
    # mandolin: https://freesound.org/s/255837/ (Taku19810729, "mandolin-CDEFGABC"), saved as mandolin.flac
    python3 tools/prepare_struck_samples.py <the folder with these four> [set ...]    # numpy, scipy, soundfile; ffmpeg with libmp3lame

It prints each set's lines for src/engine/blocks/: midi, tuning in cents, each layer's level in dB. A set with one layer
is used for soft and hard notes alike (StruckSynth.hpp darkens the soft ones).

The mandolin's is one scale, each note a second long at most, over some noise. What's kept of it is measured: every
partial's level and how fast it dies, and the pick's click. Its samples are made from those (mandolin()), clean and as long as
the strings would have rung, over the instrument's whole range.
"""
import glob
import os
import re
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
import soundfile as sf
from scipy.signal import butter, sosfilt, sosfiltfilt

from prepare_piano_samples import NOTES, one_and_other, write_mp3

I, C = "VCSL/Idiophones/Struck Idiophones/", "VCSL/Chordophones/"
VIBES = ["F2", "C3", "G3", "D4", "A4", "E5"]
# set: (folder, files with {n} for the note, notes, how far they sound above their name, longest in seconds, the partial that
# gives the pitch)
SETS = {
    "marimba": ("xylophone", [I + "Marimba/*_{n}_soft_*.wav", I + "Marimba/*_{n}_loud_*.wav"],
                ["F1", "C2", "G2", "B2", "F3", "C4", "G4", "B4", "F5", "C6"], 12, 3.0, 1),
    "vibes0": ("xylophone", [I + "Vibraphone/Soft Mallets/*_{n}_v1_*.wav", I + "Vibraphone/Soft Mallets/*_{n}_v2_*.wav"], VIBES, 12, 6.0, 1),
    "vibes1": ("xylophone", [I + "Vibraphone/Hard Mallets/*_{n}_v2_*.wav", I + "Vibraphone/Hard Mallets/*_{n}_v3_*.wav"], VIBES, 12, 6.0, 1),
    "glock": ("xylophone", [I + "Glockenspiel/*_soft_{n}_*.wav", I + "Glockenspiel/*_loud_{n}_*.wav"], ["G4", "C5", "G5", "C6", "C7"], 12, 4.0, 1),
    # (a bell's note is one none of its partials is: an octave under its fourth)
    "bells": ("xylophone", [I + "Tubular Bells 1/*_{n}_p*_*.wav", I + "Tubular Bells 1/*_{n}_f*_*.wav"], ["C3", "E3", "G#3", "C4", "E4"], 12, 7.0, 2),
    "balafon": ("xylophone", [I + "Balafon/Traditional Mallet/*_{n}_vl1_*.wav", I + "Balafon/Traditional Mallet/*_{n}_vl3_*.wav"],
                ["C#3", "F3", "C4", "F4", "C5", "F5"], 12, 1.2, 1),
    "banjo": ("banjo", ["ganjo/Common/Banjo_Common - {n}.wav"],
              ["D#3", "F#3_2", "A3_2", "C#4", "E4", "G4", "A#4_9", "D#5_2", "G#5_2", "B5"], -12, 2.2, 1),
    "ukulele": ("banjo", ["ukulele1/samples/{n}.flac"], ["C4", "E4", "G4", "B4", "D#5", "G5", "C6"], 0, 3.2, 1),
    "harp": ("banjo", [C + "Composite Chordophones/Concert Harp/KSHarp_{n}_m*.wav", C + "Composite Chordophones/Concert Harp/KSHarp_{n}_f*.wav"],
             ["G1", "D2", "A2", "E3", "B3", "F4", "C5", "G5", "D6", "A6"], 0, 5.0, 1),
    "zither": ("banjo", [C + "Zithers/Dan Tranh/Normal/{n}_mf_1.wav", C + "Zithers/Dan Tranh/Normal/{n}_ff_1.wav"],
               ["B1", "D#2", "G#2", "C#3", "F#3", "B3", "D#4", "G#4"], 12, 4.5, 1),
}
MANDOLIN = [55, 59, 63, 67, 71, 75, 79, 83, 88]
SR = 44100


def settle(x, sr, hz):
    """A slack string plucked hard starts up to a semitone sharp and slides down over half a second: a zither does, and a melody
    on it is out of tune. Three quarters of the slide is taken out, by playing the recording that much slower there;
    and what it comes to rest at is put in tune, as a note's soft and hard plucks don't agree."""
    size, bins, mono = int(0.09 * sr), 1 << 18, x.mean(1)
    scan = np.arange(-150, 251, 3)
    times, cents = np.concatenate([np.arange(0.0, 0.6, 0.03), np.arange(0.6, 2.0, 0.2)]), []
    for t in times:
        z = mono[int(t * sr):int(t * sr) + size]
        if len(z) < size:
            break
        spectrum = np.abs(np.fft.rfft(z * np.hanning(size), bins))
        sums = [sum(spectrum[int(hz * h * 2 ** (c / 1200) / sr * bins)] / h for h in range(1, 5)) for c in scan]
        cents.append(scan[int(np.argmax(sums))])
    centres = times[:len(cents)] + 0.045
    slide = np.minimum.accumulate(np.array(cents, float))   # only ever down
    rest = float(np.median(cents[-4:]))
    slide = 0.75 * np.maximum(0.0, slide - rest)
    centres, slide = np.concatenate([[0.0], centres]), np.concatenate([[min(slide[0] * 1.25, 150.0)], slide]) + rest
    speed = 2.0 ** (-np.interp(np.arange(len(x)) / sr, centres, slide) / 1200)
    at = np.concatenate([[0.0], np.cumsum(speed)])
    at = at[at < len(x) - 1]
    return np.stack([np.interp(at, np.arange(len(x)), x[:, c]) for c in range(x.shape[1])], 1)


def level_of(y, sr):
    return 20 * np.log10(np.sqrt((y.mean(1)[:int(0.1 * sr)] ** 2).mean()))


def tuning(x, sr, hz):
    """How far the partial at hz is from it, in cents"""
    seg = x[int(0.12 * sr):int(1.62 * sr)]
    f = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 19))
    freq = np.arange(len(f)) * sr / (1 << 19)
    return 1200.0 * np.log2(freq[np.argmax(f * (np.abs(freq - hz) < 0.04 * hz))] / hz)


def finish(a, y, sr, name, midi, layer, seconds, part, target, quality=3):
    """Cut where it's 55 dB down or `seconds` in, faded out, encoded and measured"""
    size = int(0.03 * sr)
    steps = [np.sqrt((y[k:k + size] ** 2).mean()) for k in range(0, len(y) - size, size)]
    last = max(k for k, v in enumerate(steps) if v > max(steps) * 10 ** (-55 / 20)) + 1
    y = y[:min(last * size, int(seconds * sr))].copy()
    fade = int(0.35 * len(y))
    y[-fade:] *= (0.5 + 0.5 * np.cos(np.linspace(0.0, np.pi, fade)))[:, None]
    y *= 0.6 / np.abs(y).max()
    out = os.path.join(target, f"{name}-{midi:03d}-{layer}.mp3")
    write_mp3(y, sr, out, quality)
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    padded = np.concatenate([a, np.zeros(2 * sr)])
    cents = tuning(padded, sr, hz * part)
    return midi, layer, cents, level_of(y, sr), os.path.getsize(out)


def make(job):
    source, name, note, layer, target = job
    folder, patterns, _, up, seconds, part = SETS[name]
    found = sorted(glob.glob(glob.escape(source) + "/" + patterns[layer].replace("{n}", note)))
    if not found:
        sys.exit(f"{name}: no recording of {note} ({patterns[layer]})")
    x, sr = sf.read(found[0], always_2d=True)
    n = re.match(r"([A-G]#?)(\d)", note)
    midi = NOTES[n[1]] + 12 * (int(n[2]) + 1) + up
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    # the room's rumble, under the note
    x = sosfilt(butter(4, max(25.0, 0.55 * hz), "high", fs=sr, output="sos"), x, axis=0)
    level = np.abs(x).max(1)
    peak = int(np.argmax(level))
    before = np.where(level[:peak] < 0.03 * level[peak])[0]
    start = max(0, (int(before[-1]) if len(before) else 0) - int(0.002 * sr))
    x = x[start:]
    x[:int(0.001 * sr)] *= np.linspace(0.0, 1.0, int(0.001 * sr))[:, None]
    if name == "zither":
        x = settle(x, sr, hz)
    if x.shape[1] == 2:
        a, y = one_and_other(x, sr)
    else:
        a, y = x[:, 0], np.repeat(x, 2, 1)
    if folder == "banjo" and hz < 90:   # a low string's fundamental is weak: its octave gives its pitch
        part = 2
    return finish(a, y, sr, name, midi, layer, seconds, part, target)


# ---- the mandolin ------------------------------------------------------------------------------------------------------


def partials(x, sr, midi, start, end):
    """Each partial's level at the pick and its decay (dB a second), by fitting lines to its level over the note"""
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    size, hop = int(0.046 * sr), int(0.008 * sr)
    w = np.hanning(size)
    frames = np.array([np.abs(np.fft.rfft(x[k:k + size] * w, 8192)) * 2.0 / w.sum() for k in range(start, end - size, hop)])
    freq, t = np.arange(4097) * sr / 8192, np.arange(len(frames)) * hop / sr + 0.023
    # its own tuning first
    near = np.abs(freq - 2 * hz) < 2 * hz * 0.03
    f0 = freq[near][np.argmax(frames[4:12].mean(0)[near])] / 2
    out = []
    for n in range(1, 40):
        f = n * f0 * np.sqrt(1.0 + 4e-5 * n * n)
        if f > 12000:
            break
        near = np.abs(freq - f) < 0.35 * f0
        around = (np.abs(freq - f) > 0.35 * f0) & (np.abs(freq - f) < 0.65 * f0)
        level, floor = 20 * np.log10(frames[:, near].max(1) + 1e-9), 20 * np.log10(np.median(frames[:, around], 1) + 1e-9)
        ok = (level > floor + 9.0) & (np.arange(len(level)) >= 1)
        if ok.sum() < 5:
            out.append((f, level[1:4].mean() - 3.0, 120.0) if level[1:4].mean() > floor[1:4].mean() + 6 else (f, -120.0, 120.0))
            continue
        slope, at = np.polyfit(t[ok], level[ok], 1)
        out.append((f, at, float(np.clip(-slope, 8.0, 160.0))))
    return f0, out


def mandolin(source, target):
    x, sr = sf.read(os.path.join(source, "mandolin.flac"), always_2d=True)
    x = sosfiltfilt(butter(4, 170.0, "high", fs=sr, output="sos"), x.mean(1))
    # its picks, and what they're of
    notes = [(60, .87, 1.31), (62, 1.33, 1.82), (64, 1.84, 2.27), (65, 2.29, 2.72), (67, 2.74, 3.17), (69, 3.19, 3.62), (71, 3.64, 4.11), (72, 4.13, 4.55)]
    measured, clicks = [], []
    for midi, a, b in notes:
        seg = np.abs(x[int(a * sr):int(b * sr)])
        pick = int(a * sr) + int(np.argmax(seg > 0.35 * seg.max()))
        f0, parts = partials(x, sr, midi, pick, int(b * sr))
        measured.append((f0, parts))
        # the click: what's over 2.5 kHz in the first few ms, against the note's own level
        c = sosfilt(butter(2, 2500.0, "high", fs=sr, output="sos"), x)[pick - int(0.001 * sr):pick + int(0.030 * sr)]
        clicks.append(c * np.exp(-np.arange(len(c)) / (0.009 * sr)) / 10 ** (max(p[1] for p in parts) / 20))
    # what every note shares: the level by partial (the pick's place on the string) and by frequency (the body's), and the
    # decay by frequency
    rows = [(n, np.log2(f / 200.0), level - max(q[1] for q in parts), decay) for _, parts in measured
            for n, (f, level, decay) in enumerate(parts) if level > -110]
    n, octave, level, decay = map(np.array, zip(*rows))
    grid = np.linspace(0.0, 6.0, 25)
    body = np.array([np.average(level, weights=np.exp(-0.5 * ((octave - g) / 0.16) ** 2) + 1e-9) for g in grid])
    dying = np.array([np.average(decay, weights=np.exp(-0.5 * ((octave - g) / 0.35) ** 2) + 1e-9) for g in grid])
    rest = level - np.interp(octave, grid, body)
    pluck = np.array([np.average(rest, weights=np.exp(-0.5 * ((n - k) / 0.6) ** 2) + 1e-9) for k in range(40)])
    rnd = np.random.default_rng(29)
    done = []
    for i, midi in enumerate(MANDOLIN):
        hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
        for layer in (0, 1):
            seconds = float(np.interp(midi, [55, 72, 88], [3.4, 2.6, 1.5]))
            t = np.arange(int(seconds * SR)) / SR
            y = np.zeros((len(t), 2))
            for k in range(40):
                if (k + 1) * hz > 14000:
                    break
                for string in (0, 1):   # a course is two strings, never quite in tune, and never picked quite at once
                    f = (k + 1) * hz * 2 ** ((-1.6, 1.6)[string] / 1200.0) * np.sqrt(1.0 + 4e-5 * (k + 1) ** 2)
                    o = np.log2(f / 200.0)
                    db = np.interp(o, grid, body) + pluck[k] - (0.0 if layer else 0.45 * (k + 1) ** 0.8)
                    # a string's two ways of moving: one dies fast, the other rings on
                    fall = np.interp(o, grid, dying) * (hz / 370.0) ** 0.25
                    late = np.maximum(0.0, t - 0.0025 * string)
                    env = 0.75 * 10 ** (-fall * 1.25 * late / 20) + 0.25 * 10 ** (-fall * 0.45 * late / 20)
                    env *= np.clip((t - 0.0025 * string) / 0.0008, 0.0, 1.0)
                    wave = 10 ** (db / 20) * env * np.sin(2 * np.pi * f * late + rnd.uniform(-0.6, 0.6))
                    side = 0.35 * (1 if string else -1) * (1 if k % 2 else -1)
                    y += wave[:, None] * np.array([1.0 + side, 1.0 - side])
            c = clicks[i % len(clicks)] * (1.0 if layer else 0.6)
            y[:len(c)] += c[:, None]
            done.append(finish(y.mean(1), y, SR, "mandolin", midi, layer, seconds, 1, target))
    return done


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    source, wanted = sys.argv[1], sys.argv[2:] or [*SETS, "mandolin"]
    root = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "resources")
    os.makedirs(os.path.join(root, "banjo"), exist_ok=True)
    total = 0
    for name in wanted:
        if name == "mandolin":
            done = mandolin(source, os.path.join(root, "banjo"))
            layers = 2
        else:
            folder, patterns, notes, *_ = SETS[name]
            layers = len(patterns)
            jobs = [(source, name, note, layer, os.path.join(root, folder)) for note in notes for layer in range(layers)]
            with ProcessPoolExecutor(3) as pool:
                done = sorted(pool.map(make, jobs))
        total += sum(d[-1] for d in done)
        print(f"    // {name}: {len(done)} samples, {sum(d[-1] for d in done) / 1e3:.0f} KB")
        line = "   "
        for k in range(0, len(done), layers):
            midi, _, cents, soft, _ = done[k]
            line += f" {{ {midi}, {cents:.1f}f, {{ {soft:.1f}f, {done[k + layers - 1][3]:.1f}f }} }},"
        print(line)
    print(f"{total / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
