#!/usr/bin/env python3
"""Chorus Factory filter design: analog component values -> cf_tables.c

  python3 design.py          rewrite ../../firmware/STM32F405_WeAct/chorus_factory/cf_tables.c
  python3 design.py --plot   print the -3 dB points and DC gains only

Two kinds of filter come out of here:
  * BBD anti-alias / reconstruction filters, as poles and residues of H(s)
    (they are evaluated at the BBD clock instants, not at the audio rate);
  * everything else (pre/de-emphasis, coupling high-passes, preamp shelves),
    as audio-rate biquads by the bilinear transform.

Each entry says where its values come from:
  [SCH] read off the service schematic      [PUB] published analysis
  [EST] no source found: an estimate, chosen by typical practice
"""
import sys, os
import numpy as np
from numpy.polynomial import polynomial as P
from scipy import signal

FS = 47991.07            # the F405's real sample rate (PLLI2S)
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                   "../../firmware/STM32F405_WeAct/chorus_factory/cf_tables.c")

# ---- analog building blocks: (num, den) in ascending powers of s ----------
def sk2(R1, R2, Cboot, Cgnd):
    """unity-gain Sallen-Key low-pass (emitter follower)"""
    return [1.0], [1.0, Cgnd * (R1 + R2), R1 * R2 * Cboot * Cgnd]

def sk3(R, C1, C2, C3):
    """3rd order, one follower: R - C1 to ground - R - C2 bootstrapped - R - C3 to ground"""
    return [1.0], [1.0, R * (3 * C3 + C1), 2 * R * R * C3 * (C1 + C2), R**3 * C1 * C2 * C3]

def butter(n, fc):
    b, a = signal.butter(n, 2 * np.pi * fc, analog=True)
    return [b[-1] / a[-1]], list(a[::-1] / a[-1])

def hp1(fc):
    w = 2 * np.pi * fc
    return [0.0, 1 / w], [1.0, 1 / w]

def lp1(fc):
    return [1.0], [1.0, 1 / (2 * np.pi * fc)]

def mul(*hs):
    n, d = [1.0], [1.0]
    for h in hs:
        n, d = P.polymul(n, h[0]), P.polymul(d, h[1])
    return n, d

def add(*hs):
    n, d = [0.0], [1.0]
    for h in hs:
        n = P.polyadd(P.polymul(n, h[1]), P.polymul(h[0], d)); d = P.polymul(d, h[1])
    return n, d

def inv(h): return h[1], h[0]
def gain(g): return [g], [1.0]
def series_rc_admittance(R, C): return [0.0, C], [1.0, R * C]
def adm(R=None, C=None):
    if R and C: return series_rc_admittance(R, C)
    return ([1 / R], [1.0]) if R else ([0.0, C], [1.0])

k, n, p = 1e3, 1e-9, 1e-12

# ---- BBD filters ------------------------------------------------------------
# Juno-60: poles/residues published by Holters & Parker, DAFx-18, table 1
J_IN = ([251589, -130428 - 4165j, -130428 + 4165j, 4634 - 22873j, 4634 + 22873j],
        [-46580, -55482 + 25082j, -55482 - 25082j, -26292 - 59437j, -26292 + 59437j])
J_OUT = ([5092, 11256 - 99566j, 11256 + 99566j, -13802 - 24606j, -13802 + 24606j],
         [-176261, -51468 + 21437j, -51468 - 21437j, -26276 - 59699j, -26276 + 59699j])

BBD = {
 # SDD-320 service notes, Oct 1979: R118-R123/C118-C121, R137-R143/C133-C137 [SCH]
 "DIM":   (mul(sk2(12*k, 12*k, 4.7*n, 330*p), sk2(12*k, 12*k, 1.8*n, 1.2*n)),
           mul(sk2(12*k, 12*k, 5.6*n, 330*p), sk3(12*k, 2.7*n, 4.7*n, 330*p))),
 # CE-2: 3x10k, 3n3 / 8n2 / 470p before and after the BBD [PUB, from the service schematic]
 "CE2":   (sk3(10*k, 3.3*n, 8.2*n, 470*p), sk3(10*k, 3.3*n, 8.2*n, 470*p)),
 # CE-1: 4th order around 5 kHz after the BBD [PUB]; input side [EST]
 "CE1":   (butter(2, 10000), butter(4, 5000)),
 "JUNO":  (J_IN, J_OUT),                                              # [PUB]
 "SCLONE":(butter(2, 8000), butter(3, 5500)),                         # [EST]
 "SCF":   (butter(4, 12000), butter(5, 12000)),                       # [EST]
 "ARION": (butter(3, 7000), butter(3, 7000)),                         # [EST]
 "TRI":   (butter(3, 9000), butter(4, 9000)),                         # [EST]
 # string ensembles: 2nd order, 12 kHz before the BBDs [PUB, Haible on the Solina]
 "STRING":(butter(2, 12000), butter(3, 9000)),                        # output side [EST]
}

# ---- audio-rate EQ, as lists of analog sections ------------------------------
# SDD-320 pre-emphasis (IC104): Zf = 22k, Zin = (3n3+47k) || (47n+220k)  [SCH]
dim_pre = mul(gain(22*k), add(adm(47*k, 3.3*n), adm(220*k, 47*n)))
# SDD-320 de-emphasis (IC110): Zin = 47k+47n, Yf = 1/680k + (330k+47n) + (47k+3n3) + 150p [SCH]
dim_de = mul(adm(47*k, 47*n), inv(add(adm(680*k), adm(330*k, 47*n), adm(47*k, 3.3*n), adm(C=150*p))))
# the schematic marks +4 dBm at 1 kHz at both ends of the wet path: unity there
dim_de = mul(gain(1 / abs(np.prod([P.polyval(2j*np.pi*1e3, h[0]) / P.polyval(2j*np.pi*1e3, h[1])
                                  for h in (dim_pre, dim_de)]))), dim_de)
# CE-2 pre-emphasis (IC1B): Zin = 47k || (6n8+10k), Zf = 47k || 100p     [PUB]
ce2_pre = mul(add(adm(47*k), adm(10*k, 6.8*n)), inv(add(adm(47*k), adm(C=100*p))))
ce2_de  = mul(gain(1/(47*k)), inv(add(adm(47*k), adm(10*k, 6.8*n), adm(C=100*p))))

EQ = {
 "FLAT": [],
 "DIM_PRE": [dim_pre],
 "DIM_DE":  [dim_de],
 # own-side wet: C150 15n into R152 22k, then C153 27n into R157 10k      [SCH]
 "DIM_OWN": [mul(hp1(1/(2*np.pi*15*n*22*k)), hp1(1/(2*np.pi*27*n*10*k)))],
 # cross wet: C162 100n into R158 10k                                     [SCH]
 "DIM_CROSS": [hp1(1/(2*np.pi*100*n*10*k))],
 # dry + bass lift: R159 47k / C154 15n low-pass, R162 47k into R166 10k   [SCH]
 "DIM_DRY": [add(gain(1.0), mul(gain(10/47), lp1(1/(2*np.pi*47*k*15*n))))],
 "CE2_PRE": [ce2_pre, hp1(48.0)],                       # C8 33n / R13 100k [PUB]
 "CE2_DE":  [ce2_de, hp1(14.6)],
 "CE2B_DE": [ce2_de, hp1(40.0)],                        # CE-2B wet high-pass [PUB]
 # CE-1 input stage IC1: 1 + 470k/(10k || (10k + 47n)), normalised at 1 kHz [PUB]
 "CE1_PRE": [mul(gain(1/48.0/1.903), add(gain(1.0), mul(gain(470*k), add(adm(10*k), adm(10*k, 47*n)))))],
}

def bilinear_sos(sections):
    out = []
    for num, den in sections:
        num, den = np.trim_zeros(np.array(num, float), 'b'), np.trim_zeros(np.array(den, float), 'b')
        bz, az = signal.bilinear(num[::-1], den[::-1], FS)
        for s in signal.tf2sos(bz, az): out.append(s)
    return out

def residues(h):
    """-> [real r, real p, pair1 (r,p), pair2 (r,p)], one member of each conjugate pair"""
    if isinstance(h[0], list) and np.iscomplexobj(np.array(h[0])):
        r, q = np.array(h[0], complex), np.array(h[1], complex)
        dc = -np.sum(r / q).real
        r = r / dc                                   # unity at DC; the mix sets the level
    else:
        r, q, kk = signal.residue(np.array(h[0], float)[::-1], np.array(h[1], float)[::-1])
        assert len(kk) == 0
    re = [(a, b) for a, b in zip(r, q) if abs(b.imag) < 1e-6 * abs(b)]
    cx = sorted([(a, b) for a, b in zip(r, q) if b.imag > 1e-6 * abs(b)], key=lambda t: abs(t[1]))
    # two real poles would not fit the 1 real + 2 pairs layout
    assert len(re) <= 1 and len(cx) <= 2, (re, cx)
    assert abs(-np.sum(r / q) - 1) < 1e-6
    re = re or [(0j, -1e5 + 0j)]
    while len(cx) < 2: cx.append((0j, -1e5 + 1e4j))
    return re[0], cx[0], cx[1]

def resp(h, f):
    s = 2j * np.pi * np.asarray(f, float)
    if isinstance(h[0], list) and np.iscomplexobj(np.array(h[0])):
        H = sum(r / (s - q) for r, q in zip(*h)); return H / (-sum(np.array(h[0]) / np.array(h[1])).real)
    return P.polyval(s, h[0]) / P.polyval(s, h[1])

def main():
    f = np.geomspace(20, 40000, 4000)
    for name, (hi, ho) in BBD.items():
        a = np.abs(resp(hi, f) * resp(ho, f)); print(f"{name:8} BBD path -3 dB at {f[np.argmax(a < 0.7071)]:7.0f} Hz, peak {20*np.log10(a.max()):+.1f} dB")
    for name, secs in EQ.items():
        if secs:
            a = np.prod([np.abs(resp(h, [1e2, 1e3, 1e4])) for h in secs], axis=0)
            print(f"{name:10} " + "  ".join(f"{fr}: {20*np.log10(x):+.1f} dB" for fr, x in zip(("100 Hz", "1 kHz", "10 kHz"), a)))
    if "--plot" in sys.argv: return
    L = ["/* Generated by tools/chorus_factory/design.py from component values. Do not edit. */",
         '#include "cf_internal.h"', "", "const cf_bbd_filter CF_BBD_FILTERS[CF_BF_COUNT] = {"]
    c = lambda z: f"{{ {z.real:.8e}f, {z.imag:.8e}f }}"
    for name, hh in BBD.items():
        for tag, h in zip(("in ", "out"), hh):
            (r0, p0), (r1, p1), (r2, p2) = residues(h)
            L.append(f"    [CF_BF_{name}_{tag.strip().upper()}] = {{ {r0.real:.8e}f, {p0.real:.8e}f, {c(r1)}, {c(p1)}, {c(r2)}, {c(p2)} }},")
    L += ["};", "", "const cf_eq_def CF_EQS[CF_EQ_COUNT] = {"]
    for name, secs in EQ.items():
        sos = bilinear_sos(secs); assert len(sos) <= 2, name
        rows = ", ".join("{ " + ", ".join(f"{v:.9e}f" for v in (s[0], s[1], s[2], s[4], s[5])) + " }" for s in sos)
        L.append(f"    [CF_EQ_{name}] = {{ {len(sos)}, {{ {rows or '{ 0 }'} }} }},")
    L += ["};", ""]
    open(OUT, "w").write("\n".join(L)); print("wrote", os.path.normpath(OUT))

if __name__ == "__main__": main()
