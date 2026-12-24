#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Makes the Piano pedal's samples (resources/piano/<midi>-<layer>.mp3) from the Steinway B of Versilian Studios'
VCSL, CC0 1.0 (public domain):

    git clone --depth 1 https://github.com/sgossner/vcsl
    python3 tools/prepare_piano_samples.py <that folder>       # numpy, scipy, soundfile; ffmpeg with libmp3lame

Every third or fourth semitone, struck softly (layer 0) and hard (layer 1), up to nine seconds of each. The two
microphones stand apart, so on high notes they partly cancel each other when they're added up, which is what a guitar
rig does before a mono amp. So a sample's left + right is one microphone alone, and what the other one adds is only
in their difference: the full sound in mono, and wide in stereo.
"""
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import soundfile as sf
from scipy.signal import correlate

NOTES = {n: i for i, n in enumerate(["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"])}
KEEP = ["A#0", "D1", "F#1", "A#1", "D2", "F#2", "A#2", "D3", "F#3", "A#3", "D4", "F#4", "A#4", "D5", "F#5", "A#5", "D6", "F#6", "A#6", "D7"]
LAYERS = {0: 2, 1: 4}
WIDTH = 0.5


def midi_of(name):
    k = 2 if name[1:2] == "#" else 1
    return NOTES[name[:k]] + 12 * (int(name[k:]) + 1)


def tuning(x, sr, hz):
    """How far the note's fundamental (or second partial, for low notes) is from hz, in cents"""
    part = 1 if hz > 100 else 2
    seg = x[int(0.15 * sr):int(1.65 * sr)]
    size = 1 << 19
    f = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), size))
    freq = np.arange(len(f)) * sr / size
    near = (freq > part * hz * 0.96) & (freq < part * hz * 1.04)
    return 1200.0 * np.log2(freq[np.argmax(f * near)] / (part * hz))


def one_and_other(x, sr, width=WIDTH):
    """The microphone heard in mono, and the stereo sound whose left + right is it alone"""
    n = min(sr, len(x))
    # the microphone with more of the note in its first second is the one heard in mono
    first = (x[:n] ** 2).sum(0)
    main, other = (0, 1) if first[0] >= first[1] else (1, 0)
    a, b = x[:, main], x[:, other]
    # the other one lined up with it (within 1 ms), less what they have in common
    reach = int(0.001 * sr)
    c = correlate(b[:n], a[:n], "full", "fft")[n - 1 - reach:n + reach]
    lag = int(np.argmax(np.abs(c))) - reach
    b = np.roll(b, -lag)
    side = b - a * (a[:n] @ b[:n]) / (a[:n] @ a[:n])
    side *= width * min(1.0, float(np.sqrt((a[:n] @ a[:n]) / (side[:n] @ side[:n] + 1e-12))))
    y = np.stack([a + side, a - side], 1)
    return a, y


def write_mp3(y, sr, out, quality=2):
    with tempfile.TemporaryDirectory() as folder:
        wav = os.path.join(folder, "x.wav")
        sf.write(wav, y, sr, subtype="PCM_24")
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", wav, "-map_metadata", "-1", "-c:a", "libmp3lame", "-q:a", str(quality),
                        "-id3v2_version", "0", out], check=True)


def make(job):
    path, name, layer, target = job
    x, sr = sf.read(path, always_2d=True)
    midi = midi_of(name)
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    seconds = float(np.interp(midi, [22, 60, 84, 98], [9.0, 8.0, 5.0, 3.0]))
    x = x[:int(seconds * sr)]
    a, y = one_and_other(x, sr)
    fade = int(0.3 * len(y))
    y[-fade:] *= (0.5 + 0.5 * np.cos(np.linspace(0.0, np.pi, fade)))[:, None]
    y *= 0.6 / np.abs(y).max() * 1.0
    out = os.path.join(target, f"{midi:03d}-{layer}.mp3")
    write_mp3(y, sr, out)
    mono = y.mean(1)
    loud = np.sqrt((mono[int(0.02 * sr):int(0.3 * sr)] ** 2).mean())
    return midi, layer, tuning(a, sr, hz), 20 * np.log10(loud), os.path.getsize(out)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = os.path.join(sys.argv[1], "Chordophones/Zithers/Grand Piano, Steinway B/Sus")
    target = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "resources", "piano")
    os.makedirs(target, exist_ok=True)
    jobs = [(os.path.join(folder, f"JHPiano_Sus_Close_{n}_vl{v}_rr1.wav"), n, layer, target) for n in KEEP for layer, v in LAYERS.items()]
    with ThreadPoolExecutor(4) as pool:
        done = sorted(pool.map(make, jobs))
    # for kPianoNotes (src/engine/blocks/PianoBlock.cpp): midi, each layer's tuning in cents and level in dB
    for (midi, _, t0, l0, _), (_, _, t1, l1, _) in zip(done[::2], done[1::2]):
        print(f"    {{ {midi}, {{ {t0:.1f}f, {t1:.1f}f }}, {{ {l0:.1f}f, {l1:.1f}f }} }},")
    print(f"{len(done)} samples, {sum(d[4] for d in done) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
