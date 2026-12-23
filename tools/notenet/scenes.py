# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Plays the owner's single notes (recordings.bank()) as fast runs, tremolos, hammer-ons, strums, chugs, arpeggios and
double stops, so that what sounds is known at every moment: what the recordings themselves can't give. The notes are real
(their picks, their decay, their mutes); what's made up is how they follow each other."""
import numpy as np
from scipy.signal import lfilter

from recordings import FIRST, NOTES, RATE

HOP = 256                       # 64 samples at 12 kHz
MASK = 2                        # a target that doesn't count

# chords for the six strings of standard tuning, frets low to high (x: not played), moved up the neck at random
SHAPES = """022100 022000 020100 022030 x02220 x02210 x02020 x02010 x02230 x32010 xx0232 xx0231 xx0212 320003 320033 x02120 x21222
022xxx x022xx xx023x 02xxxx x02xxx xx02xx xxx00x 022xxx x022xx 02xxxx x02xxx 0x2xxx x0x2xx xx0x3x xxx0x3 xxx232 xxx000 xxx212 xxx231 xxx210
xx222x xx221x xx020x xx010x xx01xx xx00xx xxx01x xxx02x xxxx03 xxxx00 xxxx01 xxxx02 x2x1xx xx0x2x xx0x1x xxx1x0 xxx0x0 02x1xx 0x21xx""".split()


class Player:
    def __init__(self, bank, rng, instrument, seconds):
        self.r, self.n = rng, int(seconds * RATE)
        self.guitar = instrument == "guitar"
        self.takes = {}         # (string, midi) -> notes
        per = {}
        for v in bank:
            if v["instrument"] != instrument: continue
            i = per[v["clip"]] = per.get(v["clip"], -1) + 1
            self.takes.setdefault((i // 13, v["midi"]), []).append(v)
        self.strings = [33, 40, 45, 50, 55, 59, 64] if self.guitar else [23, 28, 33, 38, 43]
        self.low = 0 if self.guitar else -2
        self.pickup = rng.random() < .3          # the guitar's bridge pickup, or the bass's pick
        self.tune = rng.normal(0, 10)            # cents
        self.out = np.zeros(self.n + 4 * RATE, np.float32)
        self.sounding = {}                       # string -> index of its event
        self.events = []
        self.t = rng.uniform(.05, .4)

    # ---- one note

    def lasting(self, x, pick, hz, seconds):
        """A note drawn out: its last steady part looped a whole number of periods at a time, dying away, its highs and
        (often) its fundamental first, as strings do"""
        r = self.r
        a, n = pick + int(.35 * RATE), int(.3 * RATE)
        if a + n + 4800 > len(x) or seconds * RATE < a + n: return x
        # the loop's length: where the note repeats best, near n
        period = int(RATE / hz) + 2
        w = x[a:a + 4096]
        lags = np.arange(n - period, n)
        if a + n + 4096 > len(x): return x
        score = [np.dot(w, x[a + l:a + l + 4096]) for l in lags]
        loop = int(lags[int(np.argmax(score))])
        fade = min(2048, loop // 2)
        body = x[a:a + loop + fade].copy()
        ramp = np.linspace(0, 1, fade, dtype=np.float32)
        out = np.zeros(int(seconds * RATE) + loop + fade, np.float32)
        out[:a + fade] = x[:a + fade] * np.r_[np.ones(a, np.float32), 1 - ramp]
        fall = min(1., np.abs(x[a + loop:a + loop + 2400]).max() / max(1e-9, np.abs(x[a:a + 2400]).max()))
        fall = max(fall, .9)
        body[:fade] *= ramp
        body[loop:] *= 1 - ramp
        i, g = a, 1.
        while i + loop + fade <= len(out):
            out[i:i + loop + fade] += body * g
            g *= fall
            i += loop
        out = out[:int(seconds * RATE)]
        mix = np.clip((np.arange(len(out)) - a) / (r.uniform(.8, 4) * RATE), 0, 1).astype(np.float32)
        d = np.exp(-2 * np.pi * hz * r.uniform(1.5, 8) / RATE)
        dull = lfilter([1 - d], [1, -d], out)
        if r.random() < .6:                      # the fundamental goes: 10 to 30 dB under
            w0, q = 2 * np.pi * hz / RATE, .8
            al, c, A = np.sin(w0) / (2 * q), np.cos(w0), 10 ** (r.uniform(-30, -10) / 40)
            dull = lfilter(np.array([1 + al * A, -2 * c, 1 - al * A]) / (1 + al / A), [1, -2 * c / (1 + al / A), (1 - al / A) / (1 + al / A)], dull)
        return (out * (1 - mix) + dull * mix).astype(np.float32)

    def take(self, string, midi):
        """A recording for a note: its own, or a neighbour's shifted; (note, semitones to shift)"""
        r = self.r
        found = []
        for d in (0, 1, -1, 2, -2, 3, -3, 5, -5, 7, -7):
            for s in (string, string - 1, string + 1):
                for v in self.takes.get((s, midi - d), []):
                    bright = "bridge" in v["clip"] or "pick" in v["clip"]
                    w = (1 if d == 0 else .5 if abs(d) == 1 else .25 if abs(d) == 2 else .05 / abs(d)) * (1 if s == string else .08)
                    found.append((v, d, w * (3 if bright == self.pickup else 1)))
            if len(found) > 6: break
        if not found: return None
        w = np.array([f[2] for f in found])
        v, d, _ = found[r.choice(len(found), p=w / w.sum())]
        return v, d

    def play(self, string, midi, t, stop=None, gain=0., fade=.004, legato=False, palm=None, bend=None, truth=True, dead=False, last=0.):
        """A note picked at t (s) on a string, which stops what it played. `stop`: when a finger stops it (None: rings on),
        over `fade`; `palm`: a palm mute's decay time; `bend`: semitones against the seconds since the pick"""
        got = self.take(string, midi)
        if got is None or t * RATE >= self.n - 480: return
        v, d = got
        r = self.r
        lead = min(v["pick"], 288 if r.random() < .5 else int(r.uniform(.006, .08) * RATE))   # the pick on the string before it
        x, pick = v["x"][v["pick"] - lead:], lead
        if last: x = self.lasting(x, pick, 440 * 2 ** ((v["midi"] - 69) / 12), last)
        if legato:                               # no pick: from past the attack
            skip = int(r.uniform(.03, .08) * RATE)
            x, pick = x[pick + skip:], 0
        n = min(len(x), self.n + RATE - int(t * RATE) + pick)
        speed = 2 ** ((d + self.tune / 100) / 12)
        if bend is not None:
            s = np.arange(int(n / speed)) / RATE - pick / RATE
            b = bend(s)
            pos = np.cumsum(speed * 2 ** (b / 12))
            x = np.interp(pos, np.arange(len(x)), x, right=0).astype(np.float32)
        elif abs(speed - 1) > 1e-5:
            x = np.interp(np.arange(0, n - 1, speed), np.arange(len(x)), x).astype(np.float32)
            pick = int(pick / speed)
        x = x.copy()
        s = (np.arange(len(x)) - pick) / RATE    # seconds since the pick
        env = np.full(len(x), 10 ** (gain / 20), np.float32)
        if legato:
            env *= np.clip(s / .003, 0, 1)
        if palm is not None:
            x = np.where(s < 0, x, x * np.exp(-np.maximum(s, 0) / palm)).astype(np.float32)
            a = np.exp(-2 * np.pi * r.uniform(500, 2500) / RATE)
            x = (lfilter([1 - a], [1, -a], x) * .8 + .2 * x * (s < .01)).astype(np.float32)
        if stop is not None:
            env *= np.clip(1 - (s - (stop - t)) / fade, 0, 1) ** 1.5
        event = dict(string=string, midi=midi, t=t, x=x, env=env, at=int(t * RATE) - pick, pick=pick, bend=bend, truth=truth, dead=dead, legato=legato)
        old = self.sounding.get(string)
        if old is not None: self.stop(self.events[old], t - (0 if legato else max(r.uniform(0, .015), min(pick / RATE, .03) if pick > 400 else 0)), r.uniform(.002, .007))
        self.sounding[string] = len(self.events)
        self.events.append(event)

    def stop(self, e, t, fade):
        s = (np.arange(len(e["x"])) + e["at"]) / RATE
        e["env"] *= np.clip(1 - (s - t) / fade, 0, 1)

    def hush(self, t, slow=.03):
        """Everything ringing is stopped at about t"""
        for e in [self.events[i] for i in self.sounding.values()]:
            self.stop(e, t + self.r.uniform(-.01, .02), self.r.uniform(.008, slow))
        self.sounding = {}

    # ---- phrases; each starts at self.t and moves it on

    def vel(self): return self.r.uniform(-8, 3)

    def frets(self, string):
        """The frets there are recordings for"""
        return 24 if self.guitar else 12

    def run(self):
        """Notes one after another, as fast as they come: scales, riffs, with legato and rests"""
        r = self.r
        gap = np.exp(r.uniform(np.log(.06), np.log(.42)))
        count = int(np.clip(r.uniform(.8, 3.5) / gap, 3, 28))
        scale = [[0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10], [0, 3, 5, 7, 10], [0, 3, 5, 6, 7, 10], [0, 1, 4, 5, 7, 8, 10], list(range(12))][r.integers(6)]
        root, fret = r.integers(12), r.integers(0, self.frets(0) - 4)
        string = r.integers(len(self.strings))
        spread = r.choice([1, 2, 3])
        ring = r.random() < .15
        overlap = r.uniform(-.25, .1)
        legato = r.choice([0, 0, .15, .5])
        rep = r.choice([0, 0, .2, .5])
        last = None
        for k in range(count):
            if last is None or r.random() >= rep:
                for _ in range(20):
                    s = int(np.clip(string + (r.integers(-spread, spread + 1) if r.random() < .4 else 0), 0, len(self.strings) - 1))
                    midi = self.strings[s] + int(np.clip(fret + r.integers(0, 5), 0, self.frets(s)))
                    if (midi - root) % 12 in scale and midi != last: break
                string = s
            else: midi = last
            t = self.t + r.normal(0, .004)
            length = gap * (r.uniform(.5, 1.0) if r.random() < .25 else 1)
            hammer = last is not None and midi != last and self.sounding.get(string) is not None and r.random() < legato
            stop = None if ring else t + max(.03, length - overlap * min(gap, .15))
            bend = self.bend() if gap > .25 and r.random() < .2 else None
            self.play(string, midi, t, stop, self.vel() - (3 if hammer else 0), r.uniform(.006, .05), hammer, bend=bend)
            last = midi
            self.t += gap * (r.choice([1, 1, 1, 1, 1, 2, .5]) if r.random() < .3 else 1)
        if ring and r.random() < .7: self.hush(self.t)

    def bend(self):
        r = self.r
        kind = r.integers(3)
        if kind == 0:                            # vibrato
            depth, rate, start = r.uniform(.1, .45), r.uniform(4, 7), r.uniform(.05, .2)
            return lambda s: depth * np.sin(2 * np.pi * rate * np.maximum(0, s - start)) * np.clip((s - start) / .1, 0, 1)
        if kind == 1:                            # a bend, perhaps let down again
            to, start, over, back = r.choice([.5, 1, 1, 2, 2]), r.uniform(.02, .3), r.uniform(.05, .25), r.choice([9, r.uniform(.4, .8)])
            return lambda s: to * (np.clip((s - start) / over, 0, 1) - np.clip((s - start - over - back) / over, 0, 1))
        to, start = r.choice([-5, -3, -2, -1, 1, 2, 3, 4, 5, 7]), r.uniform(.04, .3)      # a slide over the frets
        step = r.uniform(.008, .03)
        return lambda s: np.sign(to) * np.clip(np.ceil((s - start) / step), 0, abs(to))

    def tremolo(self):
        """One note picked over and over"""
        r = self.r
        s = r.integers(len(self.strings)) if r.random() < .5 else r.integers(3)
        midi = self.strings[s] + r.integers(0, 13)
        gap, count = r.uniform(.055, .25), r.integers(4, 20)
        palm = r.uniform(.03, .12) if r.random() < .4 else None
        for k in range(count):
            t = self.t + r.normal(0, .003)
            self.play(s, midi, t, t + gap * r.uniform(.6, 1.1) if r.random() < .4 else None, self.vel(), r.uniform(.006, .03), palm=palm)
            self.t += gap
            if r.random() < .06: midi = self.strings[s] + r.integers(0, 13)
        self.hush(self.t)

    def shape(self):
        """A chord: [(string, midi)] low to high"""
        r = self.r
        if not self.guitar:
            s, f = r.integers(0, 4), r.integers(0, 10)
            pairs = [(1, 0), (1, 2), (1, 2), (2, 2), (2, 2), (1, -1), (3, 1)]
            d, df = pairs[r.integers(len(pairs))]
            if s + d > 4: d, df = 1, 2
            return [(s, self.strings[s] + f), (s + d, self.strings[s + d] + int(np.clip(f + df, 0, 12)))]
        if r.random() < .12:                     # drop A
            f, n = r.integers(0, 13), r.choice([2, 3, 3])
            return [(s, self.strings[s] + f) for s in range(n)]
        frets = SHAPES[r.integers(len(SHAPES))]
        up = r.choice([0, r.integers(0, 13)]) if frets[:2] != "xx" else r.integers(0, 15)
        return [(s + 1, self.strings[s + 1] + int(c) + up) for s, c in enumerate(frets) if c != "x"]

    def strum(self, notes, t, palm=None, stop=None, slow=1., last=0.):
        r = self.r
        over = r.uniform(.002, .035) * slow
        order = notes if r.random() < .7 else notes[::-1]
        v = self.vel()
        for k, (s, m) in enumerate(order):
            at = t + over * k / max(1, len(order) - 1) + r.normal(0, .0007)
            self.play(s, m, max(at, t), None if stop is None else stop + r.uniform(-.01, .015), v + r.uniform(-4, 2), r.uniform(.008, .04), palm=palm, last=last)
        for s in list(self.sounding):            # strings the chord doesn't use are stopped
            if s not in [n[0] for n in notes] and self.events[self.sounding[s]]["t"] < t - .001:
                self.stop(self.events[self.sounding[s]], t + r.uniform(-.03, .01), .02)
                del self.sounding[s]

    def chords(self):
        """Chords, held or in rhythm"""
        r = self.r
        gap = np.exp(r.uniform(np.log(.1), np.log(2.5)))
        chord = self.shape()
        for k in range(int(np.clip(r.uniform(1, 5) / gap, 1, 12))):
            if r.random() < .35: chord = self.shape()
            self.strum(chord, self.t, stop=self.t + gap * r.uniform(.4, .95) if r.random() < .3 else None, slow=r.choice([1, 1, 2.5]), last=4. if gap > .8 else 0.)
            self.t += gap * (r.choice([.5, 1, 2]) if r.random() < .3 else 1)
        if r.random() < .6: self.hush(self.t, .06)

    def chugs(self):
        """Palm-muted chords or low notes in fast rhythm, with an open one now and then"""
        r = self.r
        gap = r.uniform(.08, .28)
        chord = self.shape()[:r.choice([1, 2, 2, 3])]
        palm = r.uniform(.03, .14)
        for k in range(r.integers(4, 18)):
            if r.random() < .15: chord = self.shape()[:len(chord)]
            opened = r.random() < .15
            self.strum(chord, self.t, None if opened else palm, stop=self.t + gap * r.uniform(.5, 1.0) if r.random() < .5 else None, slow=.5)
            self.t += gap * (r.choice([.5, 2]) if r.random() < .2 else 1)
        self.hush(self.t)

    def arpeggio(self):
        """A chord's strings one at a time, left ringing"""
        r = self.r
        gap = np.exp(r.uniform(np.log(.07), np.log(.6)))
        for _ in range(r.integers(1, 3)):
            chord = self.shape()
            order = list(r.permutation(len(chord))) if r.random() < .4 else list(range(len(chord))) + list(range(len(chord) - 2, 0, -1))
            for i in (order * 2)[:r.integers(len(chord), 2 * len(chord) + 1)]:
                self.play(chord[i][0], chord[i][1], self.t, None, self.vel())
                self.t += gap
        self.hush(self.t, .06)

    def held(self):
        """A note or two left to ring"""
        r = self.r
        s = r.integers(len(self.strings) - 1)
        long = r.random() < .5
        last = r.uniform(2, 9) if long else 0.
        self.play(s, self.strings[s] + r.integers(0, self.frets(s) + 1), self.t, None, self.vel(), bend=self.bend() if r.random() < .4 else None, last=last)
        if r.random() < .4: self.play(s + 1, self.strings[s + 1] + r.integers(0, 13), self.t + r.choice([0, r.uniform(0, .4)]), None, self.vel(), last=last)
        self.t += r.uniform(.5, 1.5) if not long else last * r.uniform(.6, 1.)
        self.hush(self.t, .08)

    def scrapes(self):
        """The pick or a finger touching a string: heard for a moment, and no note"""
        r = self.r
        for e in list(self.events):
            if e["truth"] and not e["legato"] and r.random() < .06:
                m = min(e["midi"] + r.choice([0, 12, 19, 24, 28, 1, -1, 7]), 88)
                got = self.take(6 if self.guitar else 4, m) or self.take(e["string"], m)
                if got is None: continue
                n, before = int(r.uniform(.008, .05) * RATE), int(r.uniform(.0, .03) * RATE)
                x = got[0]["x"][got[0]["pick"]:][:n] * np.hanning(n + 2)[1:-1][:n] * 10 ** (r.uniform(-28, -14) / 20)
                a = e["at"] + e["pick"] - n - before
                if a > 0: self.out[a:a + len(x)] += x.astype(np.float32)

    def perform(self):
        r = self.r
        kinds = ([self.run] * 9 + [self.tremolo] * 3 + [self.chords] * 6 + [self.chugs] * 4 + [self.arpeggio] * 4 + [self.held] * 2) if self.guitar else \
                ([self.run] * 10 + [self.tremolo] * 4 + [self.chords] * 2 + [self.held] * 3 + [self.arpeggio])
        while self.t * RATE < self.n:
            kinds[r.integers(len(kinds))]()
            if r.random() < .4:
                self.hush(self.t)
                self.t += r.uniform(.03, .6)
        for e in self.events:
            a, x = e["at"], e["x"] * e["env"]
            if a < 0: x, a = x[-a:], 0
            x = x[:max(0, len(self.out) - a)]
            self.out[a:a + len(x)] += x
        self.scrapes()
        return self.out[:self.n], self.truth()

    # ---- what sounds, a hop at a time

    def truth(self):
        """active, onset (hops, NOTES): 0, 1 or MASK; mono (hops): the note a single voice would play, NOTES for none, -1 for either"""
        hops = self.n // HOP
        active, onset = np.zeros((hops, NOTES), np.uint8), np.zeros((hops, NOTES), np.uint8)
        levels = np.zeros((hops, NOTES), np.float32)
        spans = []
        for e in self.events:
            x = np.abs(e["x"] * e["env"])
            # its level at each hop's end: the peak over the 40 ms before
            first = max(0, (e["at"] + e["pick"]) // HOP)
            pad = np.zeros(hops * HOP, np.float32)
            a = e["at"]
            y = x if a >= 0 else x[-a:]
            a = max(a, 0)
            y = y[:max(0, len(pad) - a)]
            pad[a:a + len(y)] = y
            peak = pad.reshape(-1, HOP).max(1)
            held = np.max([np.r_[np.zeros(k, np.float32), peak[:len(peak) - k]] for k in range(7 if e["midi"] < 45 else 4)], 0)
            held[:first] = 0
            top = held.max()
            if top <= 0: continue
            db = 20 * np.log10(held / top + 1e-9)
            hop = np.arange(hops)
            alive = (db > -34) & (hop >= first)
            on = np.where(alive)[0]
            if not len(on): continue
            # (up to the first time it's gone)
            gone = np.where((db < -34) & (hop > on[0] + 2))[0]
            stop = gone[0] if len(gone) else hops
            fade = np.where((db < -50) & (hop >= stop))[0]
            silent = fade[0] if len(fade) else hops
            pitch = np.full(hops, float(e["midi"]))
            if e["bend"] is not None: pitch += e["bend"]((hop + 1) * HOP / RATE - e["t"])
            spans.append((e, first, stop, pitch))
            for h in range(first, min(silent, hops)):
                n = int(round(pitch[h])) - FIRST
                near = pitch[h] - round(pitch[h])
                sounds = h < stop and not e["dead"]
                for m, sure in ((n, abs(near) < .35), (n + (1 if near > 0 else -1), abs(near) < .2)):
                    if not 0 <= m < NOTES: continue
                    if m == n:
                        active[h, m] = 1 if sounds and sure and active[h, m] != MASK or active[h, m] == 1 else MASK
                        levels[h, m] = max(levels[h, m], held[h])
                    elif not sure and active[h, m] == 0: active[h, m] = MASK
            if not e["legato"]:
                n = e["midi"] - FIRST
                if 0 <= n < NOTES: onset[first:min(hops, first + 8), n] = np.where(e["dead"], MASK, 1)
        # a note far under the loudest, or decayed: it may be heard or not
        loud = levels.max(1, keepdims=True)
        active[(active == 1) & (levels < loud * 10 ** (-28 / 20))] = MASK
        # one voice: the lowest of the notes last picked together, while it sounds
        mono = np.full(hops, NOTES, np.int16)
        spans.sort(key=lambda s: s[0]["t"])
        groups = []
        for s in spans:
            if groups and s[0]["t"] - groups[-1][0][0]["t"] < .04 and not s[0]["legato"]: groups[-1].append(s)
            else: groups.append([s])
        for g in groups:
            for e, first, stop, pitch in sorted(g, key=lambda s: -s[0]["midi"]):
                n = np.round(pitch[first:stop]).astype(int) - FIRST
                sure = (np.abs(pitch[first:stop] - np.round(pitch[first:stop])) < .35) & (n >= 0) & (n < NOTES)
                mono[first:stop] = np.where(sure, n, -1)
        # (once it has stopped while another still rings: either)
        latest = np.full(hops, -1)
        for i, g in enumerate(groups): latest[max(0, min(s[1] for s in g)):] = i
        for i, g in enumerate(groups):
            ends = max(s[2] for s in g)
            after = (latest == i) & (np.arange(hops) >= ends)
            mono[after & ((active == 1).any(1) | (active == MASK).any(1))] = -1
        return active, onset, mono


class Modelled(Player):
    """The same phrases on a guitar or bass that isn't the owner's: plucked strings made of their partials, each scene's
    with its own pick and pickup places, stiffness, decay and pick noise, so that the network doesn't only know his"""

    def __init__(self, bank, rng, instrument, seconds):
        super().__init__([], rng, instrument, seconds)
        r = rng
        self.pick_at, self.pickup_at, self.second = r.uniform(.04, .3), r.uniform(.05, .28), r.choice([0, r.uniform(.1, .3)])
        self.tilt, self.stiff = r.uniform(.4, 1.5), np.exp(r.uniform(np.log(2e-5), np.log(3e-4)))
        self.ring_for, self.dull, self.click = r.uniform(1.5, 7), r.uniform(.05, .6), 10 ** (r.uniform(-34, -10) / 20)
        self.made = {}

    def take(self, string, midi):
        if (string, midi) not in self.made: self.made[string, midi] = [self.note(string, midi) for _ in range(2)]
        return self.made[string, midi][self.r.integers(2)], 0

    def note(self, string, midi):
        r = self.r
        open_ = self.strings[string]
        hz, up = 440 * 2 ** ((midi - 69) / 12), 2 ** ((midi - open_) / 12)      # (a fretted string is that much shorter)
        lead, n = 960, int(4.5 * RATE)
        t = np.arange(n, dtype=np.float32) / RATE
        x = np.zeros(n, np.float32)
        b = self.stiff * up ** 2 * (2 if string < 3 else 1)
        p, q = min(.5, self.pick_at * up * r.uniform(.8, 1.25)), min(.5, self.pickup_at * up)
        sharp = r.uniform(0, .25) * np.exp(-t / .03) if midi < 50 else 0         # picked hard, a low string starts sharp
        phase = np.cumsum(2 * np.pi * hz / RATE * 2 ** (sharp / 12) * np.ones(n))
        life = self.ring_for * np.sqrt(82.4 / hz) * r.uniform(.7, 1.3)
        for h in range(1, 40):
            f = h * np.sqrt(1 + b * h * h)
            if f * hz > 6500: break
            level = np.sin(np.pi * h * p) * (np.sin(np.pi * h * q) + (np.sin(np.pi * h * min(.5, self.second * up)) if self.second else 0)) / h ** self.tilt
            level *= 10 ** (r.normal(0, 2.5) / 20)
            fall = life / (1 + self.dull * (h - 1)) * r.uniform(.6, 1.5)
            m = min(n, int(fall * 1.6 * RATE))
            x[:m] += (level * np.exp(-6.9 * t[:m] / fall) * np.sin(f * phase[:m] + r.uniform(0, 6.28) * (h > 1))).astype(np.float32)
        x *= np.clip(t / r.uniform(.0003, .002), 0, 1)
        x *= .15 / max(1e-6, np.abs(x[:4800]).max())
        c = int(r.uniform(.001, .006) * RATE)
        x[:c] += .15 * self.click * r.standard_normal(c).astype(np.float32) * np.linspace(1, 0, c, dtype=np.float32) * 3
        return dict(clip="modelled", instrument="", midi=midi, pick=lead, x=np.r_[np.zeros(lead, np.float32), x])


def colour(x, r, noise=True):
    """Another guitar, another input: tone, level, drive, hiss and hum"""
    for _ in range(r.integers(0, 4)):            # peaks and dips
        f, g, q = np.exp(r.uniform(np.log(80), np.log(5000))), r.uniform(-9, 9), r.uniform(.4, 1.5)
        a, w = 10 ** (g / 40), 2 * np.pi * f / RATE
        al, c = np.sin(w) / (2 * q), np.cos(w)
        x = lfilter(np.array([1 + al * a, -2 * c, 1 - al * a]) / (1 + al / a), [1, -2 * c / (1 + al / a), (1 - al / a) / (1 + al / a)], x)
    if r.random() < .12:
        drive = 10 ** (r.uniform(0, 26) / 20) / max(1e-4, np.abs(x).max())
        x = np.tanh(x * drive) / drive
    x = x * 10 ** (r.uniform(-10, 14) / 20)
    if noise and r.random() < .6:
        lv = 10 ** (r.uniform(-95, -64) / 20)
        t = np.arange(len(x)) / RATE
        mains = r.choice([50, 60])
        hum = sum(np.sin(2 * np.pi * mains * k * t + r.uniform(0, 6)) * r.uniform(0, 1) / k ** .5 for k in (1, 2, 3, 5))
        x = x + lv * (r.standard_normal(len(x)) * r.uniform(.2, 1) + r.choice([0, 1]) * hum)
    return np.asarray(x, np.float32)
