# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The owner's recordings (tests/recordings, decoded by tools/decode_recordings.sh) for training the note network: their
note lists as targets, and the single-note clips cut into a bank of notes for scenes.py to play."""
import os
import re

import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
WAVS = os.environ.get("LUNAR_RIG_RECORDINGS", os.path.join(ROOT, "build", "recordings"))
LISTS = os.path.join(ROOT, "tests", "recordings")
RATE = 48000
FIRST, NOTES = 21, 68           # A0 to E6, as NoteFeatures.hpp
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]

# clips of one note after another, each let ring about a second: the bank, with the instrument
BANK = {"gtr-frets": "guitar", "gtr-frets-bridge": "guitar", "gtr-custom-high-frets": "guitar", "bass-frets": "bass", "bass-frets-pick": "bass",
        "bass-custom-drop-a-string-walk-finger": "bass", "bass-custom-drop-a-string-walk-pick": "bass"}


def clips():
    return sorted(f[:-6] for f in os.listdir(LISTS) if f.endswith(".notes"))


def midi(name):
    m = re.match(r"([A-G]#?)(-?\d)$", name)
    return NAMES.index(m[1]) + 12 * (int(m[2]) + 1)


def audio(clip):
    """The float WAV tools/decode_recordings.sh writes"""
    data = open(os.path.join(WAVS, clip + ".wav"), "rb").read()
    i = 12
    while data[i:i + 4] != b"data": i += 8 + int.from_bytes(data[i + 4:i + 8], "little")
    n = min(int.from_bytes(data[i + 4:i + 8], "little"), len(data) - i - 8) // 4 * 4
    return np.frombuffer(data[i + 8:i + 8 + n], np.float32).copy()


def segments(clip):
    """(start, end, played, maybe, groups, anything) as tests/RealTracking.hpp reads them"""
    out = []
    for line in open(os.path.join(LISTS, clip + ".notes")):
        if line.startswith("#"): continue
        t = line.split(" #")[0].split()
        if len(t) < 2: continue
        played, maybe, groups, anything = set(), set(), [], False
        for x in t[2:]:
            if x == "*": anything = True
            elif x[0] == "?": maybe.add(midi(x[1:]))
            elif "|" in x: groups.append({midi(y) for y in x.split("|")})
            else: played.add(midi(x))
        out.append((float(t[0]), float(t[1]), played, maybe, groups, anything))
    return out


def level(x, ms=1.0):
    """The signal's peak in each ms"""
    n = int(RATE * ms / 1000)
    return np.abs(x[:len(x) // n * n]).reshape(-1, n).max(1)


def pick_time(x, t):
    """Where the pick at about t lets the string go: the level's rise, to the ms"""
    a = max(0, int((t - .045) * RATE))
    env = level(x[a:int((t + .035) * RATE)])
    if len(env) < 20: return t
    top = env.max()
    first = np.argmax(env > .3 * top)
    while first > 0 and env[first - 1] > .12 * top: first -= 1
    return a / RATE + first / 1000


def bank(only=None):
    """Every note of the bank's clips: dict(clip, instrument, midi, x (from up to 80 ms before its pick to its end), pick (sample))"""
    out = []
    for clip, instrument in BANK.items():
        if only is not None and clip not in only: continue
        x, notes, last = audio(clip), [], None
        for s in segments(clip):
            must = s[2] | set().union(*s[4]) if (s[2] or s[4]) else set()
            if must and (last is None or s[0] - last > .001): notes.append([s[0], s[1], {}])
            if must:
                for m in must: notes[-1][2][m] = notes[-1][2].get(m, 0) + (s[1] - s[0]) * (2 if m in s[2] else 1)
            if must or s[3]: last = s[1]
            if notes and (must or s[3]): notes[-1][1] = s[1]
            if s[5] and not must: last = None
        before = 0.
        for a, b, m in notes:
            quiet, before = before + .02, b
            if b - a < .15: continue
            pick = pick_time(x, a)
            # (from up to 80 ms before the pick, where nothing else sounds: the pick touching the string)
            start = max(0, int(min(pick - .006, max(quiet, pick - .08)) * RATE))
            out.append(dict(clip=clip, instrument=instrument, midi=max(m, key=m.get), x=x[start:int((b + .06) * RATE)], pick=int(pick * RATE) - start, at=a))
    return out


def targets(clip, hops, speed=1., shift=0):
    """What a clip's list says of each hop, as scenes.Player.truth(): active, onset, mono. `speed` and `shift` (semitones):
    how the audio was resampled"""
    MASK, HOP = 2, 256
    active, onset, mono = np.zeros((hops, NOTES), np.uint8), np.zeros((hops, NOTES), np.uint8), np.full(hops, NOTES, np.int16)
    tail = np.zeros((hops, NOTES), bool)
    at = lambda s: int(np.clip(np.ceil(s / speed * RATE / HOP - 1), 0, hops))      # the first hop that ends at s or later
    idx = lambda notes: [n - FIRST + shift for n in notes if 0 <= n - FIRST + shift < NOTES]
    segs = segments(clip)
    last = {}                                    # note -> (its latest start, when it was last there)
    for k, (a, b, played, maybe, groups, anything) in enumerate(segs):
        i, j = at(a), at(b)
        every = played | maybe | set().union(set(), *groups)
        if anything:
            active[i:j], onset[i:j], mono[i:j] = MASK, MASK, -1
        active[i:j, idx(maybe | set().union(set(), *groups))] = MASK
        active[i:j, idx(played)] = 1
        tail[j:at(b + .04), idx(every)] = True
        onset[i:j, idx(every)] = MASK
        for n in every:
            fresh = n not in last or a - last[n][1] > .001
            last[n] = (a if fresh else last[n][0], b)
            if fresh and n in played and 0 <= n - FIRST + shift < NOTES: onset[i:min(i + 8, max(j, i + 1)), n - FIRST + shift] = 1
        if anything: continue
        if not every: continue
        if len(played) == 1 and not groups: mono[i:j] = (idx(played) + [-1])[0]
        elif played and not groups:              # the lowest of the notes picked last together
            newest = max(last[n][0] for n in played)
            mono[i:j] = (idx([min(n for n in played if last[n][0] > newest - .04)]) + [-1])[0]
        else: mono[i:j] = -1
    active[(active == 0) & tail] = MASK
    onset[(onset == 0) & tail] = MASK
    mono[(mono == NOTES) & tail.any(1)] = -1
    return active, onset, mono


if __name__ == "__main__":
    from collections import Counter
    b = bank()
    for c in BANK:
        n = [v for v in b if v["clip"] == c]
        print(c, len(n), "notes", min(v["midi"] for v in n), max(v["midi"] for v in n), "length %.2f..%.2f" % (min(len(v["x"]) for v in n) / RATE, max(len(v["x"]) for v in n) / RATE),
              "pick before the list by ms:", np.percentile([1000 * (v["at"] - 0) - 0 for v in n], 0).round(0), "level", np.round(20 * np.log10(np.median([np.abs(v["x"]).max() for v in n])), 1))
        print("   ", [v["midi"] for v in n])
