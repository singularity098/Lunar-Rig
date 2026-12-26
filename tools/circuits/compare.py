#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Holds the drive pedals' circuits (src/engine/blocks/DriveCircuits.hpp) against ngspice.

  tools/circuits/compare.py                  the response to a tiny signal, ours less SPICE's, and the CPU
  tools/circuits/compare.py --table          the numbers tests/CircuitTests.cpp checks (drive 50%, tone 30%)
  tools/circuits/compare.py --clip FILE.wav [--from S]   a second of a guitar's DI (48 kHz) through both: the error,
                                             the best gain and delay taken out

Pedals can be named (--only face muff). Needs ngspice, g++, and Python's numpy, scipy and soundfile."""
import argparse
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

import numpy as np
import scipy.signal as ss

from pedals import MODELS, PEDALS

HERE = os.path.dirname(os.path.abspath(__file__))
RATE = 48000
OVER = 8  # SPICE's steps per sample
VOLTS = 4.36  # at digital full scale (kVoltsAtFullScale)
WORK = tempfile.TemporaryDirectory(prefix="lunar-rig-circuits-")


def knobs(name, drive, tone):
    return {} if name == "rangemaster" else {"drive": drive} if name in ("face", "bender") else {"drive": drive, "tone": tone}


def ngspice(netlist):
    folder = tempfile.mkdtemp(dir=WORK.name)
    out = os.path.join(folder, "out.txt")
    with open(os.path.join(folder, "n.cir"), "w") as f:
        f.write(netlist.replace("@OUT@", out).replace("@DIR@", folder))
    return folder, out


def run_ngspice(folder, out):
    r = subprocess.run(["ngspice", "-b", os.path.join(folder, "n.cir")], capture_output=True, text=True)
    if not os.path.exists(out):
        sys.exit(r.stdout[-2000:] + r.stderr[-2000:])
    return np.loadtxt(out, skiprows=1)


def response(name, drive, tone):
    """SPICE's small-signal response: Hz, dB"""
    folder, out = ngspice(f"* {name}\n{MODELS}\nVin in 0 dc 0 ac 1\n{PEDALS[name](**knobs(name, drive, tone))}\n"
                          ".control\nset wr_vecnames\nset wr_singlescale\nac dec 20 20 20480\nwrdata @OUT@ vm(out)\n"
                          "quit\n.endc\n.end\n")
    a = run_ngspice(folder, out)
    return a[:, 0], 20 * np.log10(a[:, 1] + 1e-12)


def spice(name, drive, tone, volts):
    """volts at 48 kHz through SPICE"""
    lead = int(0.35 * RATE)  # the coupling capacitors settle first
    x = np.concatenate([np.zeros(lead), volts])
    fine = ss.resample_poly(x, 4, 1)
    step, end = 1 / (RATE * OVER), len(x) / RATE
    folder, out = ngspice(f"* {name}\n{MODELS}\nAin %v([in]) source\n"
                          ".model source filesource(file=\"@DIR@/in.txt\" amploffset=[0] amplscale=[1] timeoffset=0 "
                          "timescale=1 timerelative=false amplstep=false)\n"
                          f"{PEDALS[name](**knobs(name, drive, tone))}\n"
                          ".options reltol=1e-4 abstol=1e-11 vntol=1e-6 method=gear maxord=2 itl4=100\n"
                          f".control\nset wr_vecnames\nset wr_singlescale\ntran {step:.6g} {end:.6g} 0 {step:.6g}\n"
                          "wrdata @OUT@ v(out)\nquit\n.endc\n.end\n")
    np.savetxt(os.path.join(folder, "in.txt"), np.c_[np.arange(len(fine)) / (4 * RATE), fine], fmt="%.9g")
    a = run_ngspice(folder, out)
    _, first = np.unique(a[:, 0], return_index=True)
    y = np.interp(np.arange(len(x) * OVER) * step, a[first, 0], a[first, 1])
    return ss.resample_poly(y, 1, OVER)[lead:]


def ours(name, drive, tone, volts):
    folder = tempfile.mkdtemp(dir=WORK.name)
    i, o = os.path.join(folder, "i"), os.path.join(folder, "o")
    np.asarray(volts, float).tofile(i)
    r = subprocess.run([os.path.join(WORK.name, "bench"), name, str(drive), str(tone), i, o],
                       capture_output=True, text=True, check=True)
    return np.fromfile(o), float(r.stdout)


def our_response(name, drive, tone, hz):
    x = np.zeros(1 << 16)
    x[24000] = 1e-6
    y, cpu = ours(name, drive, tone, x)
    h = 20 * np.log10(np.abs(np.fft.rfft(y * 1e6)) + 1e-9)
    return np.interp(hz, np.fft.rfftfreq(len(x), 1 / RATE), h), cpu


def error(reference, y):
    """dB of what's left of the reference once y's best gain and delay are taken out"""
    a, b, n, over = reference - reference.mean(), y - y.mean(), 1 << 18, 16
    fa, fb = np.fft.rfft(a, n), np.fft.rfft(b, n)
    c = np.fft.irfft(fa * np.conj(fb), n * over)
    lags = np.concatenate([c[:64 * over], c[-64 * over:]])
    k = int(np.argmax(np.abs(lags)))
    k = k if k < 64 * over else k - 128 * over
    z = np.fft.irfft(fb * np.exp(-2j * np.pi * np.fft.rfftfreq(n) * k / over), n)[:len(a)]
    g = np.dot(a, z) / np.dot(z, z)
    return 10 * np.log10(np.mean((a - g * z) ** 2) / np.mean(a ** 2)), -20 * np.log10(abs(g))


def show_response(name):
    hz = np.array([40, 82, 165, 330, 660, 1000, 1500, 2500, 4000, 6000, 10000])
    lines = []
    for drive in (0.2, 0.8) if name != "rangemaster" else (0.5,):
        f, db = response(name, drive, 0.3)
        s = np.interp(hz, f, db)
        o, cpu = our_response(name, drive, 0.3, hz)
        lines.append("%-12s %.1f  spice %s\n%s  ours - %s   cpu %.2f%%" % (
            name, drive, " ".join("%6.1f" % v for v in s), " " * 16, " ".join("%6.2f" % v for v in o - s), cpu))
    return "\n".join(lines)


def show_table(name):
    f, db = response(name, 0.5, 0.3)
    n, w = 24000, np.hanning(19200)
    t = np.arange(n) / RATE
    y = spice(name, 0.5, 0.3, 0.4 * np.sin(2 * np.pi * 220 * t))[-19200:]
    h = [20 * np.log10(abs(np.sum(w * y * np.exp(-2j * np.pi * 220 * k * t[-19200:]))) * 2 / w.sum() + 1e-9)
         for k in range(1, 6)]
    return '"%s": { %s }, { %s }' % (name, ", ".join("%.1f" % v for v in np.interp([82, 330, 1000, 2500, 6000], f, db)),
                                     ", ".join("%.1f" % v for v in h))


def show_clip(name, volts):
    lines = []
    for drive in (0.25, 0.8) if name != "rangemaster" else (0.5,):
        y, cpu = ours(name, drive, 0.5, volts)
        e, gain = error(spice(name, drive, 0.5, volts), y)
        lines.append("%-12s %.2f  error %6.1f dB, level %+.2f dB, cpu %.2f%%" % (name, drive, e, gain, cpu))
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--table", action="store_true")
    parser.add_argument("--clip")
    parser.add_argument("--from", dest="start", type=float, default=2.0)
    parser.add_argument("--only", nargs="+", choices=PEDALS, default=list(PEDALS))
    args = parser.parse_args()
    subprocess.run(["g++", "-std=c++20", "-O3", "-DNDEBUG", "-march=native", "-I", os.path.join(HERE, "../../src"),
                    os.path.join(HERE, "bench.cpp"), "-o", os.path.join(WORK.name, "bench")], check=True)
    if args.clip:
        import soundfile
        x, rate = soundfile.read(args.clip, start=int(args.start * RATE), frames=RATE, always_2d=True)
        assert rate == RATE, "48 kHz only"
        volts = x[:, 0] * VOLTS * np.minimum(1, np.minimum(np.arange(len(x)), np.arange(len(x))[::-1]) / 480)
        job = lambda name: show_clip(name, volts)
    else:
        job = show_table if args.table else show_response
    if not args.clip and not args.table:
        print(" " * 24 + " ".join("%6d" % h for h in [40, 82, 165, 330, 660, 1000, 1500, 2500, 4000, 6000, 10000]))
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        for text in pool.map(job, args.only):
            print(text, flush=True)


if __name__ == "__main__":
    main()
