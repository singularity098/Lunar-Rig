# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""The drive pedals as ngspice netlists, whole, from their schematics: what src/engine/blocks/DriveCircuits.hpp is held
to. Each function takes its knobs (0..1) and returns the netlist's body between nodes `in` (the guitar, volts) and `out`
(the volume knob all the way up)."""
MODELS = """
.model D4148 D(IS=2.52n N=1.752 RS=0.568 CJO=4p TT=0)
.model D34A D(IS=2u N=1.6 RS=7 CJO=1p)
.model QSI NPN(IS=10f BF=350 BR=2)
.model QBC NPN(IS=10f BF=590 BR=1)
.model QGE1 PNP(IS=100n BF=80 BR=20)
.model QGE2 PNP(IS=100n BF=120 BR=20)
.model QOC44 PNP(IS=100n BF=110 BR=10)
.model QOC75 PNP(IS=1u BF=70 BR=10)
.model QLAST PNP(IS=1u BF=110 BR=10)
* op-amp: one pole, slew limit, rails; p n o, params in units of 1 V/us and MHz
.subckt OPAMP p n o hi lo gbw=3e6 sr=1.5e6
Bg 0 x I = {sr*1e-9}*tanh({2*3.14159265*gbw/sr}*(V(p)-V(n)))
Cx x 0 1n
Rx x 0 1e9
Dh x hi DCL
Dl lo x DCL
Eo o1 0 x 0 1
Ro o1 o 50
.model DCL D(IS=1e-12 N=0.05)
.ends
"""
def supply(hi=8.2, lo=0.9): return f"Vcc vcc 0 9\nVb vb 0 4.5\nVhi hi 0 {hi}\nVlo lo 0 {lo}\n"

def screamer(drive=.5, tone=.5):
    rd = 51e3 + 500e3*drive
    t = min(max(tone,.001),.999)
    return supply() + f"""
Rs in i1 1k
Ci i1 b 20n
Rb b vb 510k
Eb e 0 b 0 1
C2 e p 1u
R5 p vb 10k
X1 p n c hi lo OPAMP
R4 n z 4.7k
Cz z vb 47n
Rf n c {rd}
Cf n c 51p
D1 n c D4148
D2 c n D4148
R7 c t 1k
C4 t vb 220n
R11 t vb 10k
X2 t m o hi lo OPAMP
Rt1 m w {20e3*(1-t)}
Rt2 w t {20e3*t}
C5 w w2 220n
R8 w2 vb 220
Rfb m o 1k
Co o out 1u
Rv out 0 100k
"""
def blues(drive=.5, tone=.5):   # Marshall Bluesbreaker
    d=min(max(drive,.001),.999); t=min(max(tone,.001),.999)
    return supply() + f"""
Rg in 0 2.2meg
C1 in a 10n
R1 a vb 1meg
X1 a n x hi lo OPAMP
R2 n g1 33k
C2 g1 g2 10n
C3 g2 vb 10n
R3 n g2 27k
C4 x n 100p
Rd1 x n {100e3*d}
Rd2 x d {100e3*(1-d)}
C5 d d2 100n
R4 d2 s 10k
R5 k s 6.8k
R6 s y 220k
X2 vb s y hi lo OPAMP
D1 k q1 D4148
D2 q1 y D4148
D3 y q2 D4148
D4 q2 k D4148
R7 y r 1k
Rt1 r w {25e3*(1-t)}
Rt2 w u {25e3*t}
C6 u vb 10n
C7 vb o2 10n
R9 o2 w 6.8k
Rl o2 vb 100k
C8 o2 out 100n
Rout out 0 1meg
"""
def klon(drive=.5, tone=.5):
    g=min(max(drive,.001),.999); t=min(max(tone,.001),.999)
    return f"""Vcc vcc 0 9
Vb vb 0 4.5
Vhi hi 0 8.2
Vlo lo 0 0.9
Vhh hh 0 17
Vll ll 0 -8
R1 in i1 10k
C1 i1 b 0.1u
R2 b vb 1meg
Eb a 0 b 0 1
C3 a c 0.1u
R6 c p 10k
C5 c p 68n
Rga1 p vb {100e3*g+1}
Rga0 vb q {100e3*(1-g)+1}
R10 q q2 2k
R11 q2 n 15k
C7 q2 n 82n
R12 n o1 422k
C8 n o1 390p
X1 p n o1 hi lo OPAMP gbw=3e6 sr=13e6
C9 o1 o2 1u
R13 o2 k 1k
D2 k vb0 D34A
D3 vb0 k D34A
Vb0 vb0 0 0
C10 k k2 1u
R16 k2 s 47k
C11 k2 k3 2.2n
R15 k3 f 22k
R17 s f 27k
C12 s s2 27n
R18 s2 f 12k
R7 c m 1.5k
C16 m 0 1u
R19 m s 15k
R5 a h 5.1k
C4 a h 68n
R8 h vb 1.5k
C6 h h2 390n
R9 h2 vb 1k
Rgb1 h f {100e3*g+1}
Rgb2 f vb {100e3*(1-g)+1}
X2 vb s y hh ll OPAMP gbw=3e6 sr=13e6
R20 s y 392k
C13 s y 820p
R21 y t1 1.8k
Rt1 t1 tw {10e3*(1-t)}
Rt2 tw t2 {10e3*t}
R23 t2 o3 4.7k
R22 y tn 100k
C14 tw tn 3.9n
R24 tn o3 100k
X3 vb tn o3 hh ll OPAMP gbw=3e6 sr=13e6
C15 o3 o4 4.7u
R25 o4 out 560
Rl out 0 10k
"""
def rat(drive=.5, tone=.5):
    filt=tone
    # Distortion: 100k log; Filter: 100k log, up is bright here
    rd = 1 + 100e3*(10**(2*drive)-1)/99
    rf = 1 + 100e3*(10**(2*(1-filt))-1)/99
    return supply(8.3,0.7) + f"""
Ri in 0 1meg
C8 in a 22n
R8 a vb 1meg
R9 a p 1k
C9 p 0 1n
X1 p n o hi lo OPAMP gbw=1e6 sr=0.3e6
R2 n g1 560
C2 g1 0 4.7u
R3 n g2 47
C3 g2 0 2.2u
Rd n o {rd}
C1 n o 100p
C4 o o2 4.7u
R5 o2 k 1k
D1 k 0 D4148
D2 0 k D4148
R6 k f {rf+1.5e3}
C5 f 0 3.3n
C6 f gg 22n
R1 gg 0 1meg
Eb s 0 gg 0 1
C7 s out 1u
Rv out 0 100k
"""
def ds1(drive=.5, tone=.5):
    d=min(max(drive,.001),.999); t=min(max(tone,.001),.999)
    return supply() + f"""
R1 in i1 1k
C1 i1 b1 47n
R2 b1 vb 470k
Q1 vcc b1 e1 QSI
R3 e1 0 10k
C2 e1 b2x 470n
Rb2 b2x 0 100k
C3x b2x b2 47n
R6 b2 c2 470k
C4 b2 c2 250p
R7 vcc c2 10k
Q2 c2 b2 e2 QSI
R8 e2 0 22
Rb3 b2 0 100k
C5 c2 a 68n
R10 a vb 100k
X1 a n o hi lo OPAMP
R13 n n1 4.7k
C8 n1 vb 470n
Rd n o {100e3*d+1}
C7 n o 100p
C9 o o2 1u
R14 o2 k 2.2k
D4 k 0 D4148
D5 0 k D4148
C10 k 0 10n
R16 k l 6.8k
C12 l 0 100n
C11 k h 22n
R17 h 0 6.8k
Rt1 l w {20e3*t}
Rt2 w h {20e3*(1-t)}
Rv w v 1
Rvol v 0 100k
C13 v b3 47n
Rb4 b3 vb 1meg
Q3 vcc b3 e3 QSI
R19 e3 0 10k
C14 e3 out 1u
Rl out 0 100k
"""
def muff(drive=.5, tone=.5):
    d=min(max(drive,.001),.999); t=min(max(tone,.001),.999)
    def clip(i,o,a):
        return f"""R7{a} {i} b{a} 10k
R8{a} b{a} 0 100k
Q2{a} {o} b{a} e{a} QBC
R9{a} e{a} 0 150
C5{a} {o} b{a} 470p
R10{a} {o} b{a} 470k
D1{a} x{a} {o} D4148
D2{a} {o} x{a} D4148
C6{a} x{a} b{a} 1u
R11{a} vcc {o} 10k
"""
    return supply() + f"""
R1 in i1 39k
C1 i1 b1 1u
R2 b1 0 47k
Q1 c1 b1 e1 QBC
R3 e1 0 100
R4 c1 b1 470k
C2 c1 b1 470p
R5 vcc c1 10k
C3 c1 s 1u
Rs1 s sw {100e3*(1-d)}
Rs2 sw s0 {100e3*d}
R6 s0 0 1k
C4 sw d1 100n
""" + clip('d1','ca','a') + "C7 ca d2 100n\n" + clip('d2','cb','b') + f"""
R17 cb l 39k
C10 l 0 10n
C11 cb h 4n
R18 h 0 22k
Rt1 h w {100e3*(1-t)}
Rt2 w l {100e3*t}
C12 w b4 1u
R19 b4 0 100k
R20 vcc b4 430k
Q4 c4 b4 e4 QBC
R21 e4 0 3.3k
R22 vcc c4 15k
C13 c4 out 100n
Rv out 0 100k
"""
def face(drive=.5, tone=1.0, rc=8.2e3, pickup=True):
    f=min(max(drive,.0001),.9999)
    src = "Rp in ip 7.5k\nLp ip i0 2.5\n" if pickup else "Rp in i0 1\n"
    return "Vcc vcc 0 -9\n" + src + f"""
C1 i0 b1 2.2u
R1 e2 b1 100k
R2 vcc c1 33k
R3 v2 c2 {rc}
R4 vcc v2 470
C2 v2 out 10n
Rf1 e2 w {1e3*(1-f)}
Rf2 w 0 {1e3*f}
C3 w 0 20u
Rvol out 0 500k
Q1 c1 b1 0 QGE1
Q2 c2 c1 e2 QGE2
Ccb1 c1 b1 100p
Ccb2 c2 c1 100p
"""
def rangemaster(pickup=True):
    src = "Rp in ip 7.5k\nLp ip i0 2.5\n" if pickup else "Rp in i0 1\n"
    return "Vcc vcc 0 -9\n" + src + """
C1 i0 b 5n
R1 vcc b 470k
R2 b 0 68k
Q1 c b e QOC44
R3 e 0 3.9k
C3 e 0 47u
R4 c vcc 10k
C2 c out 10n
Rl out 0 500k
"""
def bender(drive=.5, rc=8.2e3, pickup=True):   # Tone Bender MkII, OC75 version
    a=min(max(drive,.001),.999)
    src = "Rp in ip 7.5k\nLp ip i0 2.5\n" if pickup else "Rp in i0 1\n"
    return "Vcc vcc 0 -9\n" + src + f"""
C2 i0 b1 4.7u
R1 b1 0 10k
Rleak c1 b1 470k
Q1 c1 b1 0 QOC75
R2 vcc c1 10k
C3 c1 b2 100n
Q2 c2 b2 0 QOC75
R3 vcc c2 47k
Q3 c3 c2 e3 QLAST
R4 e3 b2 100k
R5 v3 c3 {rc}
R6 vcc v3 470
C5 v3 out 10n
Ra1 e3 w {1e3*(1-a)}
Ra2 w 0 {1e3*a}
C4 w 0 4.7u
Rvol out 0 100k
Ccb1 c1 b1 100p
Ccb2 c2 b2 100p
Ccb3 c3 c2 100p
"""
PEDALS = dict(screamer=screamer, blues=blues, klon=klon, rat=rat, ds1=ds1, muff=muff, face=face, bender=bender, rangemaster=rangemaster)
