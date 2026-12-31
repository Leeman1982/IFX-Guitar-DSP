#!/usr/bin/env python3
"""Chorus Factory tests.  Needs gcc, numpy, scipy.   python3 test.py
Delay, rate and response are measured from the audio, then compared with the
hardware figures, so a wrong clock, filter or LFO shows up here."""
import sys, zlib
import numpy as np
from scipy import signal
import cflib as cf, design

FS, U = cf.FS, cf.names()
fails = 0
def check(ok, what, val=""):
    global fails; fails += not ok
    print(f"{'PASS' if ok else 'FAIL'}  {what:62} {val}")
ID = {n: u for u, m, n, _ in U}
G = 0.505

def delay_track(y, f0):
    """instantaneous delay (ms) of a tone at f0, from its phase"""
    n = np.arange(len(y)); z = y * np.exp(-2j * np.pi * f0 * n / FS)
    z = signal.sosfiltfilt(signal.butter(4, 150, fs=FS, output="sos"), z)
    ph = np.unwrap(np.angle(z)); return -ph / (2 * np.pi * f0) * 1e3

def analog(u, f):
    """linear response of a unit's wet path (without delay), from design.py"""
    fam = {"CE-1": "CE1", "JC-120": "CE1", "CE-2": "CE2", "DIM-D": "DIM", "JUNO": "JUNO", "SMALLCLONE": "SCLONE",
           "TC SCF": "SCF", "SCH-1": "ARION", "TRI-STEREO": "TRI", "RS-202": "STRING", "RS-505": "STRING"}[u]
    H = design.resp(design.BBD[fam][0], f) * design.resp(design.BBD[fam][1], f)
    for e in {"CE-1": ["CE1_PRE"], "CE-2": ["CE2_PRE", "CE2_DE"]}.get(u, []):
        for h in design.EQ[e]: H = H * design.resp(h, f)
    return H

# ---- 1. frequency response of the wet path at a fixed clock ------------------
worst = 0
for u, m, nu, nm in U:
    if m or nu in ("UNI-VIBE", "DIM-D", "TC SCF"): continue
    i = cf.info(u, m); mid = 2/(1/i["lo"]+1/i["hi"]) if i["law"] else (i["lo"]+i["hi"])/2
    f = np.array([200, 500, 1000, 2000, 4000, 6000, 8000.]); errs = []
    for fr in f:
        t = np.arange(24000) / FS; cf.open_(u, m, depth=0.0, effect=0.5, wet=1)
        l, _ = cf.run(0.02 * np.sin(2*np.pi*fr*t)); s = l[8000:]; tt = t[8000:]
        A = 2 * abs(np.mean(s * np.exp(-2j*np.pi*fr*tt) * np.hanning(len(s)) * 2)) / 0.02 / G / cf.TRIM(u)
        tick = mid * 1e-3 / (i["stages"] / 2)
        errs.append(20*np.log10(A / (abs(analog(nu, np.array([fr]))[0]) * np.sinc(fr * tick))))
    worst = max(worst, np.max(np.abs(errs)))
    check(np.max(np.abs(errs)) < 0.8, f"{nu}: response = circuit's, 200 Hz-8 kHz", "max error %.2f dB" % np.max(np.abs(errs)))

# ---- 2. measured delay sweep and LFO rate ------------------------------------
for u, m, nu, nm in U:
    i = cf.info(u, m)
    if nu == "UNI-VIBE": continue
    # Dimension and the companded units need their own-line signal too; the matrix units expose line 1
    if nu == "DIM-D": continue
    k = 1.0 if i["pot"] else 0.5
    rk = 0.0 if i["rhi"] > i["rlo"] else 0.5
    rate = i["rlo"]
    if nu in ("RS-202", "RS-505", "TRI-STEREO"): secs = 2.2 / min(rate, 1) if rate > 0.2 else 14
    else: secs = max(2.5 / rate, 1.2)
    t = np.arange(int(secs * FS)) / FS
    cf.open_(u, m, rate=rk, depth=k, wet=1); l, _ = cf.run(0.05 * np.sin(2*np.pi*700*t))
    d = delay_track(l, 700.0)[4800:-4800]
    slow = signal.sosfiltfilt(signal.butter(2, min(3 * rate + 1.0, 60) if i["fast"] else 100, fs=FS, output="sos"), d)
    sw = np.ptp(slow); want = i["hi"] - i["lo"]
    if (nu, nm) == ("RS-202", "FAST"): want = 2 * i["fast"]; sw = np.ptp(d)
    tc = slow - np.mean(slow)
    z = np.where((tc[:-1] < 0) & (tc[1:] >= 0))[0]
    r = FS / np.mean(np.diff(z)) if len(z) > 1 else np.nan
    wr = 6.25 if (nu, nm) == ("RS-202", "FAST") else rate
    if (nu, nm) == ("RS-202", "FAST"):
        tc = d - np.mean(d); z = np.where((tc[:-1] < 0) & (tc[1:] >= 0))[0]; r = FS / np.mean(np.diff(z))
    check(abs(sw / want - 1) < 0.07 and abs(r / wr - 1) < 0.03, f"{nu} {nm}: delay swing and LFO rate",
          f"{sw:.2f} ms (want {want:.2f})  {r:.3f} Hz (want {wr:.3f})")

# absolute delay, from the envelope of a short burst
for nu in ("CE-1", "CE-2", "JUNO", "SMALLCLONE", "RS-505"):
    u = ID[nu]; i = cf.info(u, 0); mid = 2/(1/i["lo"]+1/i["hi"]) if i["law"] else (i["lo"]+i["hi"])/2
    x = np.zeros(4096); n = np.arange(-200, 201); x[1000+n] = 0.1*np.exp(-(n/60.)**2)*np.cos(2*np.pi*800*n/FS)
    cf.open_(u, 0, depth=0.0, wet=1); l, _ = cf.run(x); env = np.abs(signal.hilbert(l))
    got = (np.sum(env**2*np.arange(4096))/np.sum(env**2) - 1000)/FS*1e3
    f = np.array([790., 810.]); gd = -np.diff(np.unwrap(np.angle(analog(nu, f))))[0]/(2*np.pi*20)*1e3
    want = mid + gd + mid/(i["stages"]/2)/2
    check(abs(got - want) < 0.08, f"{nu}: absolute delay incl. filter lag", f"{got:.2f} ms (want {want:.2f})")

# ---- 3. Dimension D: modes and mix network -----------------------------------
u = ID["DIM-D"]
cf.open_(u, 0, depth=0.0, effect=0.0); t = np.arange(24000)/FS
l, r = cf.run(0.1*np.sin(2*np.pi*1000*t)); check(np.max(np.abs(l-r)) < 1e-6, "DIM-D: effect at 0 leaves only dry, identical L/R")
for m, per in ((0, 4.0), (2, 2.0)):
    t = np.arange(int(9*FS))/FS; cf.open_(u, m); l, r = cf.run(0.05*np.sin(2*np.pi*900*t))
    e = signal.sosfiltfilt(signal.butter(2, 30, fs=FS, output="sos"), (l-r)**2)[9600:-9600]
    a = np.correlate(e-e.mean(), e[:int(4.4*FS)]-e.mean(), "valid"); lag0, lag1 = int((per-0.3)*FS), int(min((per+0.3)*FS, len(a)-1))
    p = (lag0 + np.argmax(a[lag0:lag1]))/FS
    check(abs(p - per) < 0.06, f"DIM-D MODE {m+1}: LFO period from the schematic", f"{p:.2f} s (want {per:.0f})")
def side(m):
    cf.open_(u, m); rng = np.random.default_rng(1); x = signal.sosfilt(signal.butter(2, [300, 4000], "band", fs=FS, output="sos"), rng.normal(size=int(4*FS)))*.05
    l, r = cf.run(x); return np.std(l-r)/np.std(l+r)
a, b = side(2), side(3); check(b < a, "DIM-D MODE 4: padded own-side wet narrows the L-R part", f"{a:.2f} -> {b:.2f}")

# ---- 4. every mode: stable, sane level, stereo, mono, bypass -----------------
rng = np.random.default_rng(0)
for u, m, nu, nm in U:
    tag = f"{nu} {nm}"
    cf.open_(u, m, rate=1.0, depth=1.0, effect=1.0); x = rng.uniform(-1, 1, int(1.0*FS))
    l, r = cf.run(x); pk = max(np.abs(l).max(), np.abs(r).max())
    ok = np.isfinite(l).all() and np.isfinite(r).all() and pk < 6
    l, r = cf.run(np.zeros(int(1.0*FS))); tail = max(np.abs(l[-4800:]).max(), np.abs(r[-4800:]).max())
    g = rng.normal(size=int(1.5*FS)); g = signal.sosfilt(signal.butter(2, [100, 3000], "band", fs=FS, output="sos"), g)*.1
    cf.open_(u, m); l, r = cf.run(g); lev = 10*np.log10((np.mean(l**2)+np.mean(r**2))/2/np.mean((G*g)**2))
    st = np.std(l-r)/np.std(l+r); mono = nm.endswith("I+II") or nm in ("VIBRATO", "PITCH", "WET ONLY")
    cf.lib.t_flags(0, 1); cf.run(g); ml, mr = cf.run(g); lm = 10*np.log10(np.mean(ml**2)/np.mean((G*g)**2))
    cf.lib.t_flags(1, 0); cf.run(g[:9600]); bl, br = cf.run(g[:9600])
    ok = ok and tail < 1e-4 and -6 < lev < 3 and -6 < lm < 4 and np.array_equal(ml, mr)
    ok = ok and np.max(np.abs(bl - G*g[:9600])) < 1e-6 and ((st < 1e-4) if mono else (st > 0.15))
    check(ok, f"{tag}: stable, level, stereo, mono, bypass", f"peak {pk:.1f}  tail {tail:.0e}  level {lev:+.1f} dB (mono {lm:+.1f})  S/M {st:.2f}")

# ---- 5. switching models and bypass does not click ---------------------------
t = np.arange(int(0.25*FS))/FS; x = 0.3*np.sin(2*np.pi*150*t); worst = 0
hp = signal.butter(4, 6000, "high", fs=FS, output="sos")
cf.open_(0, 0); cf.run(x)
for u, m, nu, nm in U:
    cf.lib.t_select(u, m); k = cf.info(u, m)["knob"]; cf.lib.t_knobs(*[cf._f(v) for v in k])
    l, r = cf.run(x); worst = max(worst, np.abs(signal.sosfilt(hp, np.r_[l, l])[2000:len(l)]).max())
check(worst < 0.01, "switching through all modes on a tone: no clicks (>6 kHz)", f"{worst:.4f}")

# ---- 6. bucket overload, hiss, table file ------------------------------------
u = ID["CE-2"]; t = np.arange(24000)/FS
def thd(a):
    cf.open_(u, 0, depth=0.0, wet=1); l, _ = cf.run(a*np.sin(2*np.pi*1000*t)); s = np.abs(np.fft.rfft(l[8000:]*np.blackman(16000)))
    p = lambda f: s[int(f*16000/FS)-6:int(f*16000/FS)+7].max(); return p(3000)/p(1000)*100
a, b = thd(0.05), thd(0.6); check(a < 0.1 and 0.3 < b < 12, "CE-2: clean when quiet, BBD distortion when driven", f"3rd harmonic {a:.3f}% -> {b:.1f}%")
cf.open_(u, 0, hiss=1.0); l, _ = cf.run(np.zeros(24000)); n1 = 20*np.log10(np.std(l[9000:])/G/0.707)
cf.open_(u, 0, hiss=0.0); l, _ = cf.run(np.zeros(24000)); check(-100 < n1 < -70 and np.abs(l).max() == 0, "hiss: datasheet-like when on, silent when off", f"{n1:.0f} dBFS")
print(f"\n{len(U)} modes, state {cf.lib.t_size()} bytes, {fails} failure(s)"); sys.exit(fails)
