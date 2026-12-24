#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Measures real violin, viola, cello, trumpet, flute, clarinet, saxophone and harmonica recordings and writes what those pedals play from
(resources/instruments/<id>.bin; src/engine/dsp/PerformedTone.hpp reads them).

The recordings are Versilian Studios' VSCO 2 Community Edition and (the saxophones) Versilian Community Sample
Library, both CC0 1.0 (public domain):

    git clone --depth 1 https://github.com/sgossner/vsco-2-ce
    python3 tools/prepare_instruments.py <that folder> violin bass viola cello trumpet piccolotrumpet harmon harmonlow straight straightlow straighttuba horn flugelhorn hornmute trombone \
        basstrombone tuba flute flutevib \
        piccolo altoflute bassflute clarinet clarinetplay altoclarinet bassclarinet
    git clone --depth 1 https://github.com/sgossner/VCSL
    python3 tools/prepare_instruments.py <that folder> tenor tenorvib alto baritone soprano sopranovib \
        harmonica harmonicavib chromatic chromaticvib
    git clone --depth 1 https://github.com/freepats/button-accordion-HN     # CC0 1.0 too
    python3 tools/prepare_instruments.py <that folder> accordion
    # (numpy, scipy, soundfile)

Nothing of the audio is kept. Each recorded note becomes: the mean level of each of its harmonics, and of the noise
around it; and, for the notes played by one player, its "motion": how the pitch, the loudness, the noise and each
harmonic's level moved, 100 times a second. (A bowed note's harmonics each swing by some 5 dB as vibrato moves them
over the body's resonances. That movement is most of what makes it sound like a violin; without it, it's a theremin.)

A recording is resampled so its every cycle has the same number of samples (from its pitch, tracked by
autocorrelation), so each harmonic falls on one FFT bin and what's halfway between two of them is noise.
"""
import glob
import os
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
import soundfile as sf
from scipy.ndimage import gaussian_filter1d, median_filter
from scipy.signal import fftconvolve, resample_poly
from scipy.sparse import coo_matrix, vstack
from scipy.sparse.linalg import lsqr

RATE = 100  # motion frames per second
MAX_HARMONICS = 80
TOP_HZ = 16000.0
BODY_LOW, BODY_STEP, BODY_COUNT = 60.0, 20.0, 490  # the body response's grid: Hz, cents
NOTES = {n: i for i, n in enumerate(["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"])}

# id: [(files, the note's place in the name (its layer's is the next, or with -1 the one before), the octave names' offset, how loud each layer is (0..1), motion?)], and
# the body: "fit" from the recordings, or another instrument's with its resonances moved by a ratio
V, T = "Strings/Solo Violin/Arco Vib/", "Brass/Trumpet/"
W, B = "Woodwinds/", "Brass/"
H = "Aerophones/Free Aerophones/Harmonica-Hohner-"
S, X = "Aerophones/Reed Aerophones/Tenor Saxophone/", "Aerophones/Reed Aerophones/Saxello/"
TAKES = {"var1": 0.5, "var2": 0.5, "var3": 0.5, "var4": 0.5}
SETS = {
    "violin": ([(V + "*.wav", 2, 1, {"p": 0.25, "f": 0.85}, True)], "fit"),
    # the cello's motion (there's no solo cello, and a violin's is too quick for it)
    "bass": ([("Strings/Solo Contrabass/SusVib/*.wav", 2, 2, {"v3": 0.85}, True)], "fit"),
    # sections: their mean harmonics only (the violin's motion plays the viola, the bass's the cello)
    "viola": ([("Strings/Viola Section/susvib/*.wav", 2, 2, {"v1": 0.25, "v2": 0.85}, False)], ("violin", 0.80)),
    "cello": ([("Strings/Cello Section/susvib/*.wav", 1, 2, {"v1": 0.25, "v3": 0.85}, False)], ("bass", 1.50)),
    "trumpet": ([(T + "sus/*.wav", 3, 2, {"v1": 0.15, "v3": 0.60}, True),   # (susvib's take is brighter than both)
                 (T + "susvib/*.wav", 3, 2, {"v2": 1.0}, False)], None),
    "harmon": ([(T + "harmonM-sus/*.wav", 3, 2, {"v1": 0.15, "v3": 0.95}, False)], None),
    "straight": ([(T + "straightM-sus/*.wav", 3, 2, {"v1": 0.15, "v3": 0.95}, False)], None),
    # the other brass; each one's middle layer is also its motion
    "horn": ([(B + "F Horn/sus/*.wav", 2, 2, {"v1": 0.10, "v3": 0.70}, False), (B + "F Horn/sus/*.wav", 2, 2, {"v2": 0.40}, True)], None),
    "hornmute": ([(B + "F Horn/mute/*.wav", 2, 2, {"v1": 0.15, "v2": 0.80}, False)], None),
    "trombone": ([(B + "Tenor Trombone/sus/*.wav", 2, 2, {"v1": 0.10, "v3": 0.70}, False),
                  (B + "Tenor Trombone/sus/*.wav", 2, 2, {"v2": 0.40}, True)], None),
    "tuba": ([(B + "Tuba/sus/*.wav", 2, 2, {"v1": 0.10, "v3": 0.75}, False), (B + "Tuba/sus/*.wav", 2, 2, {"v2": 0.45}, True)], None),
    # the saxophones: the tone from notes played straight, the motion from ones with vibrato
    "tenor": ([(S + "Non-Vibrato/*.wav", 3, 2, {"vl2": 0.25, "vl3": 0.90}, False)], None),
    "tenorvib": ([(S + "Vibrato/*.wav", 3, 2, TAKES, True)], None),
    "soprano": ([(X + "Non-Vibrato/*.wav", 3, 2, {"vl2": 0.25, "vl3": 0.90}, False)], None),
    "sopranovib": ([(X + "Vibrato/*.wav", 3, 2, {"vl2": 0.5}, True)], None),
    "flute": ([(W + "Flute/susNV/*.wav", 2, 2, {"v1": 0.25, "v2": 0.80, "v3": 0.90}, False)], None),
    "flutevib": ([(W + "Flute/susvib/*.wav", 2, 2, {"v1": 0.5}, True)], None),
    "clarinet": ([(W + "Clarinet/susLong/*.wav", 2, 2, {"v1": 0.15, "v2": 0.50, "v3": 0.90}, False)], None),
    "clarinetplay": ([(W + "Clarinet/susLong/*.wav", 2, 2, {"v2": 0.5}, True)], None),
    # the free reeds: a blues harp in C, a chromatic harmonica and a button accordion (their names an octave and two off)
    "harmonica": ([(H + "Special20-C/Sustains/*/*.wav", -1, 2, {"Soft": 0.15, "Normal": 0.55, "Vib": 0.95}, False)], None),
    "harmonicavib": ([(H + "Special20-C/Sustains/Vib/*.wav", -1, 2, {"Vib": 0.5}, True)], None),
    "chromatic": ([(H + "Super64/Sustains/*/*.wav", -1, 2, {"Normal": 0.35, "Accented": 0.90}, False)], None),
    "chromaticvib": ([(H + "Super64/Sustains/Vib/*.wav", -1, 2, {"Vib": 0.5}, True)], None),
    "accordion": ([("Button Accordion HN *.flac", -1, 0, {"HN": 0.5}, True)], None),
    # there's no alto or baritone: the tenor's horn made smaller or bigger, so its every note is the same some
    # semitones up or down; the same goes for the flutes and clarinets
    "alto": ("tenor", 5),
    "baritone": ("tenor", -7),
    "piccolo": ("flute", 12),
    "altoflute": ("flute", -5),
    "bassflute": ("flute", -12),
    "altoclarinet": ("clarinet", -7),
    "bassclarinet": ("clarinet", -12),
    # nor a small or a big trumpet, a flugelhorn (wide like a horn, as long as a trumpet), or a bass trombone; and only the
    # trumpet was recorded with the straight and Harmon mutes: a trombone's and a tuba's are its, bigger
    "piccolotrumpet": ("trumpet", 9),
    "flugelhorn": ("horn", 5),
    "basstrombone": ("trombone", -5),
    "harmonlow": ("harmon", -14),
    "straightlow": ("straight", -14),
    "straighttuba": ("straight", -24),
}


SQUEAKS = ("DCClar_susLong_F#5_",)  # takes with a fault in them, left out


def db(a):
    return 20.0 * np.log10(np.maximum(a, 1e-9))


def midi_of(name, offset):
    k = 2 if name[1:2] == "#" else 1
    return NOTES[name[:k]] + 12 * (int(name[k:]) + offset)


def track(x, sr, hz, hop=0.005):
    """The pitch every 5 ms near hz, from the autocorrelation some 8 ms of whole periods apart; its clarity; level"""
    h, width = int(hop * sr), int(max(0.02, 5.0 / hz) * sr)
    m = max(1, int(round(0.008 * hz)))
    span = 1.3 / 12.0 / (m if m > 2 else 1)
    lo, hi = int(m * sr / hz * 2.0 ** -span), int(m * sr / hz * 2.0 ** span) + 2
    n = (len(x) - width - hi - 1) // h
    f0, clarity, level = np.zeros(n), np.zeros(n), np.zeros(n)
    for i in range(n):
        at = i * h + 1
        a, b = x[at:at + width], x[at + lo - 1:at + width + hi]
        c = fftconvolve(b, a[::-1], "valid")
        s = np.cumsum(np.concatenate([[0.0], b * b]))
        r = c / np.sqrt((a @ a) * (s[width:] - s[:-width]) + 1e-20)
        j = int(np.argmax(r[1:-1])) + 1
        bend = r[j - 1] - 2.0 * r[j] + r[j + 1]
        d = np.clip((r[j - 1] - r[j + 1]) / (2.0 * bend), -0.5, 0.5) if bend < -1e-12 else 0.0
        f0[i], clarity[i], level[i] = m * sr / (lo - 1 + j + d), r[j], np.sqrt(a @ a / width)
    return (np.arange(n) * h + width / 2) / sr, f0, clarity, level


def harmonics(x, sr, hz, steady, cycles=4):
    """The harmonics' amplitudes A[t, n], the noise's N[t, n] around them, and the pitch, per cycle"""
    t, f0, clarity, level = track(x, sr, hz)
    good = clarity > 0.8
    if steady or good.sum() < 10:
        f0 = np.full(len(t), hz if steady else np.median(f0))
    else:
        f0 = median_filter(np.interp(t, t[good], f0[good]), 5)
    per = 2 ** int(np.ceil(np.log2(max(64, sr / hz))))
    times = np.arange(len(x)) / sr
    phase = np.concatenate([[0.0], np.cumsum(np.interp(times, t, f0)) / sr])[:-1]
    at = np.interp(np.arange(int(phase[-1] * per)) / per, phase, times)
    y = resample_poly(x, 4, 1)
    y = np.interp(at * sr * 4.0, np.arange(len(y)), y)
    size = cycles * per
    window = np.hanning(size + 1)[:-1]
    count = (len(y) - size) // per
    spectrum = np.abs(np.fft.rfft(y[np.arange(size)[None] + per * np.arange(count)[:, None]] * window)) / (window.sum() / 2)
    top = min(MAX_HARMONICS, int(min(TOP_HZ, 0.46 * sr) / hz))
    peaks = spectrum[:, cycles * np.arange(1, top + 1)]
    if steady:  # (a section's players are spread about the pitch: everything around the harmonic is it)
        near = [spectrum[:, cycles * np.arange(1, top + 1) + k] ** 2 for k in (-1, 0, 1)]
        peaks = np.sqrt(np.sum(near, axis=0) / 1.5)
    between = spectrum[:, cycles * np.arange(0, top + 1) + cycles // 2]
    noise = np.sqrt(0.5 * (between[:, :-1] ** 2 + between[:, 1:] ** 2))
    when = at[::per][:count] + 0.5 * cycles / hz
    return when, np.interp(when, t, f0), peaks, noise


def measure(job):
    path, midi, dynamic, motion = job
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    x, sr = sf.read(path, always_2d=True)
    x = x.mean(1)
    peak = np.abs(x).max()
    start = max(0, int(np.argmax(np.abs(x) > 0.03 * peak)) - int(0.01 * sr))
    x = x[start:start + int(7.0 * sr)]
    when, f0, peaks, noise = harmonics(x, sr, hz, not motion)
    frames = np.arange(int(min(6.0, when[-1] - 0.05) * RATE)) / RATE
    # (averaged as power over a frame, then read at the frames' times)
    width = max(0.5, hz / RATE / 2.5)
    at = lambda a: np.sqrt(np.apply_along_axis(lambda c: np.interp(frames, when, c), 0, gaussian_filter1d(a * a, width, axis=0)))
    a, n = at(peaks), at(noise)
    pitch = 1200.0 * np.log2(np.interp(frames, when, f0) / hz)
    loud = np.sqrt((a * a).sum(1))
    held = (frames > 0.4) & (loud > 0.2 * np.percentile(loud, 90))
    # (a high flute note ends before six seconds are up)
    last = int(np.where(held)[0][-1]) + 1
    if last < 0.97 * len(frames):
        last -= int(0.1 * RATE)
        a, n, pitch, held = a[:last], n[:last], pitch[:last], held[:last]
    return dict(midi=midi, dynamic=dynamic, motion=motion, a=a, n=n, pitch=pitch - np.median(pitch[held]), held=held, hz=hz,
                name=os.path.basename(path))


def fit_body(clips):
    """The body's response: what the harmonics' levels share as a function of their frequency, over every note, each
    of which also has a smooth spectrum of its own (the string's, the bow's)"""
    rows, columns, values, targets, r = [], [], [], [], 0
    for k, c in enumerate(clips):
        frames = np.where(c["held"])[0][::2]
        level, noise = db(c["a"][frames]), db(c["n"][frames])
        hz = c["hz"] * 2.0 ** (c["pitch"][frames] / 1200.0)
        for h in range(level.shape[1]):
            ok = np.where(level[:, h] > noise[:, h] + 6.0)[0]
            p = 1200.0 * np.log2((h + 1) * hz[ok] / BODY_LOW) / BODY_STEP
            q = np.clip(np.floor(p).astype(int), 0, BODY_COUNT - 2)
            row = r + np.arange(len(ok))
            rows += [row, row, row]
            columns += [q, q + 1, np.full(len(ok), BODY_COUNT + k * MAX_HARMONICS + h)]
            values += [1.0 - (p - q), p - q, np.ones(len(ok))]
            targets.append(level[ok, h])
            r += len(ok)
    size = BODY_COUNT + len(clips) * MAX_HARMONICS
    data = coo_matrix((np.concatenate(values), (np.concatenate(rows), np.concatenate(columns))), shape=(r, size))

    def curvature(first, count, weight):
        k = np.arange(count - 2)
        return coo_matrix((np.concatenate([weight, -2.0 * weight, weight]),
                           (np.tile(k, 3), first + np.concatenate([k, k + 1, k + 2]))), shape=(count - 2, size))

    smooth = [curvature(0, BODY_COUNT, np.full(BODY_COUNT - 2, 8.0)),
              coo_matrix((np.full(BODY_COUNT, 0.3), (np.arange(BODY_COUNT), np.arange(BODY_COUNT))), shape=(BODY_COUNT, size))]
    smooth += [curvature(BODY_COUNT + k * MAX_HARMONICS, MAX_HARMONICS, 40.0 * np.sqrt(np.arange(2, MAX_HARMONICS)))
               for k in range(len(clips))]
    system = vstack([data] + smooth).tocsr()
    y = np.concatenate(targets + [np.zeros(system.shape[0] - r)])
    body = lsqr(system, y, iter_lim=300)[0][:BODY_COUNT]
    # its resonances only: the slope is in the notes' own spectra
    return np.clip(body - gaussian_filter1d(body, 1200.0 / BODY_STEP * 0.8, mode="nearest"), -12.0, 12.0)


def i8(a, step):
    return np.clip(np.round(np.asarray(a) / step), -127, 127).astype(np.int8).tobytes()


def u8(a, step):
    return np.clip(np.round(np.asarray(a) / step), 0, 255).astype(np.uint8).tobytes()


def write(path, clips, body):
    out = [struct.pack("<4sHH", b"LRPT", 1, len(clips))]
    for c in clips:
        held, a, n = c["held"], c["a"], c["n"]
        mean = np.sqrt((a[held] ** 2).mean(0))
        total = np.sqrt((mean ** 2).sum())
        mean, a, n = mean / total, a / total, n / total
        noise = np.sqrt((n[held] ** 2).mean(0))
        frames = len(a) if c["motion"] else 0
        out.append(struct.pack("<BBBBHH", c["midi"], int(round(c["dynamic"] * 255)), len(mean), 0, frames, 0))
        out.append(u8(-db(mean), 0.5) + u8(-db(noise), 0.5))
        if frames:
            level = db(np.sqrt((a ** 2).sum(1)))
            own = db(a) - db(mean) - level[:, None]
            # only its quick movement: how a note swells or fades over a second is up to who plays the pedal, and with it
            # some notes came out 8 dB louder than others
            level = level - gaussian_filter1d(np.maximum(level, -8.0), 0.15 * RATE, mode="nearest")
            level[:20] *= np.linspace(0.0, 1.0, 20)  # (the pedal has its own attack)
            # a harmonic down in the noise only wobbles with it
            trust = np.clip((db(mean) - db(noise) - 3.0) / 9.0, 0.0, 1.0)
            hiss = db(np.sqrt((n ** 2).sum(1))) - db(np.sqrt((noise ** 2).sum()))
            out += [i8(c["pitch"], 0.5), i8(level, 0.25), i8(hiss, 0.25), i8(np.clip(own * trust, -20.0, 14.0), 0.25)]
    out.append(struct.pack("<H", 0 if body is None else len(body)))
    if body is not None:
        out.append(i8(body, 0.1))
    data = b"".join(out)
    with open(path, "wb") as f:
        f.write(data)
    print(f"{path}: {len(clips)} notes, {len(data) / 1024:.0f} KB")


def measure_all(source, groups):
    jobs = []
    for pattern, place, offset, layers, motion in groups:
        for path in sorted(glob.glob(os.path.join(source, pattern))):
            if os.path.basename(path).startswith(SQUEAKS):
                continue
            stem = os.path.splitext(os.path.basename(path))[0]
            parts = [p.strip() for p in stem.split("_" if "_" in stem else " ")]
            layer = parts[place - 1 if place < 0 else place + 1]
            if layer in layers and not path.endswith("_2.wav"):
                jobs.append((path, midi_of(parts[place], offset), layers[layer], motion))
    if not jobs:
        sys.exit(f"no recordings in {source}: is it the right library?")
    with ProcessPoolExecutor(3) as pool:
        return sorted(pool.map(measure, jobs), key=lambda c: (c["midi"], c["dynamic"]))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    source, wanted = sys.argv[1], sys.argv[2:]
    target = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "resources", "instruments")
    bodies, measured = {}, {}
    for name in wanted:
        groups, body = SETS[name]
        if isinstance(groups, str):
            if groups not in measured:
                sys.exit(f"{name} is made from {groups}: do {groups} first, in the same run")
            write(os.path.join(target, name + ".bin"), [dict(c, midi=c["midi"] + body, motion=False) for c in measured[groups]], None)
            continue
        clips = measured[name] = measure_all(source, groups)
        if body == "fit":
            body = bodies[name] = fit_body(clips)
        elif body is not None:
            if body[0] not in bodies:
                sys.exit(f"{name} needs the {body[0]}'s body: do {body[0]} first, in the same run")
            k = np.arange(BODY_COUNT) - 1200.0 * np.log2(body[1]) / BODY_STEP
            body = np.interp(k, np.arange(BODY_COUNT), bodies[body[0]], 0.0, 0.0)
        write(os.path.join(target, name + ".bin"), clips, body)


if __name__ == "__main__":
    main()
