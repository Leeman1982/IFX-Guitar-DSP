#!/usr/bin/env python3
"""Ultimate Factory tests, stereo half and whole chain.  Needs gcc, numpy, scipy.
  python3 test.py [section ...]      sections run side by side; UF_STUB=1 leaves the guitar side out.
With the sanitizers:  UF_SAN=1 LD_PRELOAD="$(gcc -print-file-name=libasan.so) $(gcc -print-file-name=libubsan.so)" ASAN_OPTIONS=detect_leaks=0 python3 test.py"""
import io, os, sys, contextlib, multiprocessing as mp
import numpy as np
from scipy import signal
from uflib import *

fails = 0
def check(ok, what, val=""):
    global fails; fails += not ok; print(f"{'PASS' if ok else 'FAIL'}  {what:66} {val}")
dB = lambda x: 20 * np.log10(np.maximum(np.abs(x), 1e-12))
rms = lambda x: dB(np.sqrt(np.mean(np.square(x))))
tone = lambda f, sec, a=0.1, fs=FS: a * np.sin(2 * np.pi * f * np.arange(int(sec * fs)) / fs)
def envelope(y, f, bw=150, fs=FS):
    """complex amplitude of the tone at f"""
    z = y * np.exp(-2j * np.pi * f * np.arange(len(y)) / fs); return signal.sosfiltfilt(signal.butter(4, bw, fs=fs, output="sos"), z)
def delay_ms(y, f): return -np.unwrap(np.angle(envelope(y, f))) / (2 * np.pi * f) * 1e3
def rate_of(d, fs=FS):
    d = d - (d.max() + d.min()) / 2; s = np.sign(np.where(np.abs(d) < 0.1 * np.ptp(d), 0, d)); i = np.flatnonzero(s); z = i[1:][(s[i[1:]] > 0) & (s[i[:-1]] < 0)]
    return fs / np.mean(np.diff(z)) if len(z) > 1 else np.nan
def knob_for(t, hz): return min(range(201), key=lambda k: abs(np.log(lib.t_rate(t, k) / hz)))
CE1, CE2, DIMD, TRIS, SCF, VIBE, FLANGER, P90, STONE, OPTO, HARM, ROTARY = range(12)
DD2, SDE, DM2, PING, DUAL, TAPE, REV = range(7)
PLATE, HALL, ROOM, NONLIN, SPRING, SHIMMER = range(6)

# ------------------------------------------------------------------ modulation
def mod_bbd():
    """units 0..4 against the Chorus Factory, which computes every clock tick"""
    sys.path.insert(0, HERE + "/../chorus_factory"); import cflib as cf
    ids = {n: u for u, m, n, _ in cf.names()}
    for t, nu, m in ((CE1, "CE-1", 0), (CE2, "CE-2", 0), (DIMD, "DIM-D", 2), (TRIS, "TRI-STEREO", 0), (SCF, "TC SCF", 0)):
        u = ids[nu]; fr = np.array([150, 300, 700, 1500, 3000, 5000, 7000.])
        # response of the whole unit standing still, which also compares delay and mix through its comb
        x = np.zeros(16384); x[4000] = 0.05; o = []
        # the companded units follow the level, so let a steady tone hold the level: small-signal response from a sweep of tones
        for f in fr:
            s = tone(f, 0.5, 0.05); k = 0.5
            a = mod(t, s, k, 0.0, 0.5); cf.open_(u, m, k, 0.0, 0.5); b = cf.run(s)
            o.append([[abs(np.mean(v[12000:] * np.exp(-2j * np.pi * f * np.arange(len(v) - 12000) / FS))) for v in w] for w in (a[:2], b)])
        o = np.array(o); q = dB(o[:, 0] / o[:, 1]); q -= np.median(q); big = o[:, 1] > 0.15 * o[:, 1].max()
        e = np.abs(q[big]).max(); check(e < 1.0, f"{name('mod', t)}: response standing still = tick-by-tick model, 150 Hz-7 kHz", f"max difference {e:.2f} dB")
        # moving: the wet signal alone, as the phase and level of a tone
        rate = 0.5; hz = lib.t_rate(t, int(rate * 200)); sec = min(max(2.2 / hz, 1.5), 12)
        for f in (700, 3000):
            s = tone(f, sec, 0.05); mx = 0.5
            ch = int(t == CE1); a = mod(t, s, rate, 0.5, mx)[ch] - mod(t, s, rate, 0.5, 0.0)[ch]
            cf.open_(u, m, rate, 0.5, mx); b = cf.run(s)[ch]; cf.open_(u, m, rate, 0.5, 0.0); b = b - cf.run(s)[ch]
            b = b[:len(a)]; A, C = envelope(a, f, 300)[4000:-4000:16], envelope(b, f, 300)[4000:-4000:16]; best = (9, 0)
            for lag in range(0, 200):                     # the two start their LFO at slightly different times
                n = len(A) - lag
                for p, q_, l in ((A[lag:], C[:n], lag), (A[:n], C[lag:], -lag)):
                    g = np.vdot(p, q_) / np.vdot(p, p); r = np.sqrt(np.mean(np.abs(q_ - g * p) ** 2) / np.mean(np.abs(q_) ** 2))
                    if r < best[0]: best = (r, l)
            check(best[0] < (0.12 if f < 1000 else 0.3), f"{name('mod', t)}: moving wet signal at {f} Hz, phase and level", f"rest {dB(best[0]):.0f} dB (LFO shift {best[1]*16/FS*1e3:+.0f} ms)")
            if f == 700 and t != DIMD:
                da, db_ = [np.ptp(np.unwrap(np.angle(v))) / (2 * np.pi * f) * 1e3 for v in (A, C)]
                check(abs(da / db_ - 1) < 0.05, f"{name('mod', t)}: delay swing", f"{da:.2f} ms, tick-by-tick {db_:.2f} ms")

def ir(t, rate, depth, mix, warm, n=2048):
    x = np.zeros(n); x[0] = 0.01; l, r, m = mod(t, x, rate, depth, mix, warm); return [np.fft.rfft(v, 65536) / 0.01 for v in (l, r, m)]
FAX = np.fft.rfftfreq(65536, 1 / FS)
def notches(H, lo=20, hi=12000):
    a = np.abs(H); i = np.flatnonzero((a[1:-1] < a[:-2]) & (a[1:-1] < a[2:])) + 1; return [FAX[k] for k in i if lo < FAX[k] < hi and a[k] < 0.5 * a.max()]
def mod_phase():
    wp = lambda f: FS / np.pi * np.tan(np.pi * f / FS)
    for t, cap, lo, hi, src in ((P90, 1, 1 / (2*np.pi*47e-9*24e3), (1/24e3 + 1/1750) / (2*np.pi*47e-9), "47 nF, 24k || JFET"), (STONE, 0, 40, 2500, "published 40..2500 Hz")):
        hz = lib.t_rate(t, 20); per = FS / hz / 64; seen = []
        for w in np.linspace(0, per, 97):
            seen.append(notches(ir(t, 0.1, 1.0, 0.5, int(w) + 10, 8192)[0], lo=12))
        two = [s for s in seen if len(s) == 2]; ratio = np.median([b / a for a, b in two])
        check(len(two) > 40 and abs(ratio / 5.828 - 1) < 0.06, f"{name('mod', t)}: two notches, ratio tan 67.5 / tan 22.5", f"{ratio:.2f} (5.83)")
        up = [s[-1] for s in two]; check(abs(max(up) / (hi * 2.414) - 1) < 0.1 , f"{name('mod', t)}: upper notch, top of the sweep ({src})", f"{max(up):.0f} Hz, circuit {hi*2.414:.0f}")
        lw = [s[-1] for s in two] if t == P90 else [s[-1] for s in seen if s]; check(abs(min(lw) / (lo * 2.414) - 1) < 0.15, f"{name('mod', t)}: upper notch, bottom of the sweep", f"{min(lw):.0f} Hz, circuit {lo*2.414:.0f}")
    H = ir(P90, 0.3, 0.0, 0.5, 20); n = notches(H[0]); f0 = (1/24e3 + 0.5/1750) / (2*np.pi*47e-9)
    check(len(n) == 2 and abs(n[0]/(f0*0.4142) - 1) < 0.02 and abs(n[1]/(f0*2.414) - 1) < 0.02, "PHASE 90: notches at rest against the circuit", f"{n[0]:.0f}, {n[1]:.0f} Hz; circuit {f0*.4142:.0f}, {f0*2.414:.0f}")
    # Uni-Vibe at rest: response from the parts
    H = ir(VIBE, 0.3, 0.0, 0.5, 20, 8192); s = 2j * np.pi * FAX; A = 1
    for C, R in zip((15e-9, 220e-9, 470e-12, 4.7e-9), (12.7e3, 6.86e3, 7.69e3, 6.22e3)): rc = C * (4.7e3 + R * 60 ** 0.5); A = A * (1 - s * rc) / (1 + s * rc)
    for k, sg in ((0, 1), (1, -1)):
        b = (FAX > 40) & (FAX < 5000); w = np.abs(1 + sg * A); tr = np.median(np.abs(H[k][b]) / np.maximum(w[b], 1e-3)); q = b & (w > 0.3); e = np.abs(dB(np.abs(H[k][q]) / tr / w[q])).max()
        check(e < 0.7, f"UNI-VIBE: response at rest = four RC stages, {'dry + wet' if sg > 0 else 'dry - wet'}", f"max {e:.2f} dB, 40 Hz-5 kHz")
def mod_rest():
    for t, d in ((FLANGER, None),):
        k = knob_for(t, 0.5); s = tone(500, 5, 0.05); w = mod(t, s, k / 200, 1.0, 0.1)[0] - mod(t, s, k / 200, 1.0, 0.0)[0]
        e = -np.unwrap(np.angle(envelope(w, 500, 200)))[6000:-6000] / (2 * np.pi * 500) * 1e3; r = rate_of(e)
        check(11 < np.ptp(e) < 13 and abs(r / lib.t_rate(t, k) - 1) < 0.03, "FLANGER: delay sweep and rate", f"{np.ptp(e):.1f} ms (1..13), {r:.3f} Hz (want {lib.t_rate(t, k):.3f})")
    for hz in (3.5, 8):
        k = knob_for(OPTO, hz); y = mod(OPTO, tone(1000, 3), k / 200, 1.0, 1.0)[0]; a = np.abs(envelope(y, 1000, 80))[8000:-8000]; r = rate_of(a)
        check(abs(r / lib.t_rate(OPTO, k) - 1) < 0.03 and 12 < dB(a.max() / a.min()) < 26, f"OPTO TREM: rate and full depth at {hz} Hz", f"{r:.2f} Hz (want {lib.t_rate(OPTO, k):.2f}), {dB(a.max()/a.min()):.0f} dB")
    y = mod(OPTO, tone(1000, 2), 0.5, 0.0, 1.0)[0]; a = np.abs(envelope(y, 1000, 80))[8000:-8000]; check(dB(a.max() / a.min()) < 0.05, "OPTO TREM: depth 0 stands still")
    k = 80; lo, hi = [np.abs(envelope(mod(HARM, tone(f, 3), k / 200, 1.0, 1.0)[0], f, 30))[8000:-8000] for f in (90, 6000)]; r = rate_of(hi)
    c = np.corrcoef(lo, hi)[0, 1]; check(c < -0.9 and abs(r / lib.t_rate(HARM, k) - 1) < 0.03, "HARM TREM: lows and highs swell in turn", f"correlation {c:+.2f}, {r:.2f} Hz (want {lib.t_rate(HARM, k):.2f})")
    for hz, rpm in ((0.8, 48), (6.667, 400)):
        k = knob_for(ROTARY, hz); s = tone(3000, 4); y = mod(ROTARY, s, k / 200, 1.0, 1.0)[0]; d = -np.unwrap(np.angle(envelope(y, 3000, 400)))[20000:-9000] / (2 * np.pi * 3000) * FS
        f = np.abs(np.fft.rfft((d - d.mean()) * np.hanning(len(d)), 1 << 20)); r = np.argmax(f) * FS / (1 << 20)
        check(abs(r * 60 / rpm - 1) < 0.08 and 30 < np.ptp(d) < 75, f"ROTARY: horn at {rpm} rpm, Doppler", f"{r*60:.0f} rpm, path moves {np.ptp(d):.0f} samples")
    y = mod(ROTARY, tone(150, 9), 1.0, 1.0, 1.0)[0]; a = np.abs(envelope(y, 150, 15))[190000:-9000]; r = rate_of(a); check(abs(r * 60 / 340 - 1) < 0.05, "ROTARY: drum, fast", f"{r*60:.0f} rpm (want 340)")
    g = chord(4)
    for t in range(MODS):
        l, r, m = mod(t, g); v = [rms(q) - rms(g) for q in (l, r, m)]; mid = rms((l + r) / 2) - rms(g)
        check(all(abs(q) < 2.0 for q in v[:2]) and abs(v[2]) < 2.0, f"{name('mod', t)}: loudness of left, right, mono against bypass", f"{v[0]:+.1f} {v[1]:+.1f} {v[2]:+.1f} dB (plain L + R {mid:+.1f})")
        i = abs(mod(t, g, mix=0.0)[2]).max(); check(0.1 < i < 0.6, f"{name('mod', t)}: Mix 0 keeps the guitar", f"peak {i:.2f}")
        dc = [np.abs(np.mean(q[-96000:])) for q in (l, r)]; check(max(dc) < 2e-3, f"{name('mod', t)}: no DC", f"{max(dc):.0e}")

# ------------------------------------------------------------------ delay
def echoes():
    def pulse(T, n=3.0): x = np.zeros(int(n * FS2)); x[2000:2048] = 0.4 * np.hanning(48); return x
    for t in range(ECHOES):
        nm = name("echo", t); top = lib.t_echomax(t)
        for T in (20 if t != REV else 60, 305, int(top / 5) * 5):
            l, r = echo(t, T, 0.0, 0.0, pulse(T)); y = np.abs(l) + np.abs(r)
            if t == REV: continue
            a = l if t == PING else np.abs(l); c = np.sum(l**2 * np.arange(len(l))) / np.sum(l**2); err = (c - 2023.5) / FS2 * 1e3 - T
            check(abs(err) < 0.6, f"{nm}: time {T} ms", f"{err:+.2f} ms")
        x = np.random.default_rng(1).normal(0, 0.1, int(4 * FS2)); x[int(FS2):] = 0
        l, r = echo(t, min(300, top), 0.95, 1.0, np.r_[x, np.zeros(int(56 * FS2))]); y = np.maximum(np.abs(l), np.abs(r))
        check(y.max() < 1.5 and y[-4000:].max() < 3e-3, f"{nm}: longest feedback stays calm and ends", f"peak {y.max():.2f}, after a minute {y[-4000:].max():.0e}")
        if t in (DD2, SDE, DM2, TAPE):
            l = echo(t, 300, 0.57, 0.0, pulse(300))[0]; c = [dict(p=np.abs(s := l[int((300 * k - 8) / 1e3 * FS2) + 2000:int((300 * k + 20) / 1e3 * FS2) + 2000]).max(), s=s) for k in (1, 2, 3)]
            sp = [np.sum(np.abs(np.fft.rfft(k["s"], 1024))[200:]) / np.sum(np.abs(np.fft.rfft(k["s"], 1024))[10:60]) for k in c]
            check(0.3 < c[1]["p"] / c[0]["p"] < 0.75 and sp[2] <= sp[0] * 1.02, f"{nm}: repeats fall and get duller", " ".join(f"{k['p']:.3f}" for k in c) + f", treble x{sp[2]/sp[0]:.2f}")
    l, r = echo(PING, 300, 0.5, 0, pulse(300)); a = lambda y, k: np.abs(y[int(0.3 * k * FS2) + 1900:int(0.3 * k * FS2) + 2300]).max()
    check(a(l, 1) > 5 * a(r, 1) and a(r, 2) > 5 * a(l, 2), "PINGPONG: left, right, left", f"{a(l,1):.2f}/{a(r,1):.2f}, {a(l,2):.2f}/{a(r,2):.2f}")
    l, r = echo(DUAL, 400, 0, 0, pulse(300)); d = (np.argmax(np.abs(r)) - np.argmax(np.abs(l))) / FS2 * 1e3; check(abs(abs(d) - 100) < 2, "DUAL: two times 3:4", f"{d:+.1f} ms apart at 400 ms")
    # tape: wow and flutter as frequency deviation
    x = tone(1000, 12, 0.3, FS2); y = echo(TAPE, 300, 0, 0.5, x)[0][30000:-5000]; d = delay_ = -np.unwrap(np.angle(envelope(y, 1000, 100, FS2)))[3000:-3000] / (2 * np.pi * 1000)
    dev = np.diff(d) * FS2 * 100; check(0.03 < np.std(dev) < 0.6, "TAPE: wow and flutter at Mod 5", f"{np.std(dev):.2f} % rms, {np.abs(dev).max():.2f} % peak")
    # reverse: a decaying note comes back swelling
    n = int(0.4 * FS2); x = np.zeros(int(3 * FS2)); q = np.arange(n); s0 = 2 * n; x[s0:s0 + n] = 0.4 * np.exp(-q / (0.07 * FS2)) * np.sin(2 * np.pi * 440 * q / FS2)
    y = echo(REV, 400, 0, 0, x)[0]; e = np.convolve(y ** 2, np.ones(200) / 200, "same"); k = np.argmax(e); up, dn = np.sum(e[:k]), np.sum(e[k:]); check(up > 2 * dn and e.max() > 1e-4, "REVERSE: a struck note swells", f"energy before/after its peak {up/dn:.1f}")

# ------------------------------------------------------------------ reverb
def rt(y):
    e = np.cumsum((y ** 2)[::-1])[::-1]; e = 10 * np.log10(e / e[0] + 1e-15); i, j = np.argmax(e < -5), np.argmax(e < -30); return (j - i) / FS2 * 60 / 25
def verbs():
    sys.path.insert(0, HERE + "/../clean_factory"); import cllib
    g = chord(4)[::2]
    for t in range(4):
        a, b = verb(t, 2.0, 5000, 20, g), cllib.verb(t, 2.0, 5000, 20, g); q = np.dot(a[0], b[0]) / np.dot(b[0], b[0]); e = max(rms(a[k] - q * b[k][:len(a[k])]) for k in (0, 1)) - rms(a[0])
        check(e < -50, f"{name('verb', t)}: same sound as the Clean Factory's", f"difference {e:.0f} dB")
    rng = np.random.default_rng(3)
    for t in (PLATE, HALL, ROOM, SPRING, SHIMMER):
        res = []
        for T in ((0.5, 1, 2) if t == ROOM else (1, 2, 4, 8)):
            x = np.zeros(int((1 + 1.5 * T) * FS2)); x[:4800] = rng.normal(0, 0.1, 4800); l, r = verb(t, T, 10000, 0, x); b = signal.sosfilt(signal.butter(2, (300, 1200), "band", fs=FS2, output="sos"), l); res.append((T, rt(b[4800:])))
        lim = 0.35 if t == SHIMMER else 0.2
        check(all(abs(b / a - 1) < lim for a, b in res), f"{name('verb', t)}: decay time, 300-1200 Hz", " ".join(f"{a}:{b:.2f}" for a, b in res) + " s")
        x = np.zeros(int(6 * FS2)); x[:4800] = rng.normal(0, 0.1, 4800); l, r = verb(t, 3, 5000, 0, x); c = np.corrcoef(l, r)[0, 1]; check(abs(c) < (0.8 if t == SPRING else 0.2), f"{name('verb', t)}: left and right differ", f"correlation {c:+.2f}")
    for t in range(VERBS):
        x = np.r_[rng.normal(0, 0.3, int(2 * FS2)), np.zeros(int(58 * FS2))]; l, r = verb(t, 9.9, 10000, 100, x); y = np.maximum(np.abs(l), np.abs(r))
        check(y.max() < 8 and y[-4000:].max() < 2e-3, f"{name('verb', t)}: longest decay is stable and ends", f"peak {y.max():.2f}, after a minute {y[-4000:].max():.0e}")
        l, r = verb(t, 2, 5000, 20, g); v = [rms(q) - rms(g) for q in (l, r)]; check(all(0 < q < 3.5 for q in v), f"{name('verb', t)}: level of the wet signal", f"{v[0]:+.1f} {v[1]:+.1f} dB")
        d = []
        for p in (0, 50, 100): x = np.zeros(20000); x[100] = 0.5; l, _ = verb(t, 1, 10000, p, x); d.append(np.argmax(np.abs(l) > 0.1 * np.abs(l).max()) / FS2 * 1e3)
        check(abs(d[1] - d[0] - 50) < 2 and abs(d[2] - d[0] - 100) < 2, f"{name('verb', t)}: pre-delay", f"{d[1]-d[0]:.1f}, {d[2]-d[0]:.1f} ms")
    # spring: arrival by frequency, first echo of each spring (left is mostly spring 1)
    x = np.zeros(int(2 * FS2)); x[100] = 0.9; l, r = verb(SPRING, 3, 10000, 0, x); arr = []
    for y, want in ((l, 33), (r, 41)):
        f, tt, S = signal.stft(y, FS2, nperseg=192, noverlap=184, nfft=1024); S = np.abs(S)
        q = [tt[:][np.argmax(S[np.argmin(np.abs(f - fr))][:np.argmin(np.abs(tt - 0.085))])] * 1e3 - 4.2 for fr in (400, 1000, 2000, 2800)]; arr.append(q)
        check(abs(q[0] - want) < 5, f"SPRING: first arrival, {want} ms spring", f"{q[0]:.0f} ms at 400 Hz"); check(q[3] > q[1] + 5 and q[2] > q[0], "SPRING: high notes arrive later (the drip)", " ".join(f"{v:.0f}" for v in q) + " ms at 400, 1000, 2000, 2800 Hz")
    x = np.zeros(int(4 * FS2)); n = int(1 * FS2); x[:n] = tone(440, 1, 0.2, FS2)[:n] * np.hanning(n); l, r = verb(SHIMMER, 6, 10000, 0, x); S = np.abs(np.fft.rfft((l * 1.0)[n:] * np.hanning(len(l) - n), 1 << 18)); F = np.fft.rfftfreq(1 << 18, 1 / FS2); p = [S[np.abs(F - k) < 25].max() for k in (440, 880, 1760)]
    check(p[1] > 0.1 * p[0] and p[2] > 0.01 * p[0], "SHIMMER: octaves grow above the note", f"+12: {dB(p[1]/p[0]):.0f} dB, +24: {dB(p[2]/p[0]):.0f} dB")

# ------------------------------------------------------------------ freeze
BARE = dict(GATE_ON=0, CMP_ON=0, DRV_ON=0, AMP_ON=0, CAB_ON=0, MOD_ON=0, DLY_ON=0, REV_ON=0)
def start(**k): lib.t_init(); set_(**dict(BARE, **k)); run(np.zeros(9600))
def hp(x): return np.abs(signal.sosfilt(signal.butter(4, 9000, "high", fs=FS, output="sos"), x))
def freeze_case(a):
    kind, t = a; buf = io.StringIO(); global fails; fails = 0
    with contextlib.redirect_stdout(buf):
        nm = name("verb" if kind else "echo", t); g = chord(3)
        if kind: start(REV_ON=1, REV_TYPE=t, REV_DECAY=30, REV_MIX=200)
        else: start(DLY_ON=1, DLY_TYPE=t, DLY_MS=400, DLY_FB=80, DLY_MIX=200)
        run(g); lib.t_freeze(1); y = run(np.zeros(int(61 * FS))); sec = [rms(np.r_[y[0][int(s * FS):int((s + 4) * FS)], y[1][int(s * FS):int((s + 4) * FS)]]) for s in (1, 14, 28, 42, 56)]
        check(max(sec) - min(sec) < 1.0 and sec[0] > -50, f"{nm}: frozen for a minute, level holds", " ".join(f"{v:.1f}" for v in sec) + " dBFS")
        j = max(hp(y[0]).max(), hp(y[1]).max()); ref = max(hp(run(g)[0]).max(), 1e-3); check(j < 1.3 * ref, f"{nm}: freezing makes no click", f"{j:.1e}, playing {ref:.1e}")
        run(np.zeros(48000)); a = run(np.zeros(96000)); r0 = rms(a[0])
        b = run(np.r_[chord(1.5), np.zeros(96000)]); b = run(np.zeros(96000)); check(abs(rms(b[0]) - r0) < 1.0, f"{nm}: playing over it is not added", f"{rms(b[0]) - r0:+.2f} dB")
        lib.t_freeze(0); y = run(np.zeros(int(20 * FS))); check(np.abs(y[0][-4800:]).max() < 2e-3 and hp(y[0]).max() < 1.3 * ref, f"{nm}: released, it dies away without a click", f"{np.abs(y[0][-4800:]).max():.0e}")
    return fails, buf.getvalue()

# ------------------------------------------------------------------ chain
def levels():
    g = level_guitar(); start(); d = run(g); ref = rms(d[0]); lv = []
    check(np.abs(d[0] - 0.505 * g[:len(d[0])]).max() < 1e-5 and np.allclose(d[0], d[1]), "everything off: the input, at unity gain from jack to jack", f"error {np.abs(d[0] - 0.505 * g[:len(d[0])]).max():.0e}")
    base = loud(*d)
    for i in range(PRESETS):
        lib.t_out(0); lib.t_load(i); run(np.zeros(24000)); l, r = run(g); v = loud(l, r) - base; lv.append(v); pk = max(np.abs(l).max(), np.abs(r).max())
        lib.t_out(1); run(np.zeros(9600)); ml, mr = run(g); mo = loud(ml, mr) - base
        check(pk < 0.95 and np.array_equal(ml, mr) and abs(mo - v) < 3, f"{name('preset', i)}: no clipping, mono output keeps the level", f"{v:+.1f} dB against bypass, mono {mo:+.1f}, peak {pk:.2f}")
    check(max(lv) - min(lv) < 2.0, "presets are matched in loudness", f"{min(lv):+.1f} .. {max(lv):+.1f} dB, spread {max(lv)-min(lv):.1f}"); lib.t_out(0)
def outputs():
    g = chord(3); start(MOD_ON=1, MOD_TYPE=CE1, MOD_MIX=100, CAB_ON=1, REV_ON=1, REV_TYPE=HALL)
    lib.t_out(3); run(np.zeros(24000)); a = run(g); set_(CAB_ON=0); lib.t_out(0); run(np.zeros(96000)); 
    lib.t_out(2); set_(CAB_ON=1); run(np.zeros(96000)); s = run(g); set_(CAB_ON=0); run(np.zeros(96000)); q = run(g)
    w = lambda y: (lambda f, p: np.sum(p[f > 7000]) / np.sum(p))(*signal.welch(y, FS, nperseg=2048))
    check(w(s[0]) < 0.3 * w(s[1]), "SPLIT: left through the cabinet, right without", f"treble share {dB(w(s[0]))/2:.0f} / {dB(w(s[1]))/2:.0f} dB"); check(abs(rms(s[1]) - rms(q[1])) < 0.5 and np.array_equal(q[0], q[1]), "SPLIT: cabinet off, both alike")
    check(abs(rms(s[1]) - rms(a[0])) < 3.5, "SPLIT: the amp side is as loud as NO CAB", f"{rms(s[1]) - rms(a[0]):+.1f} dB"); check(rms(a[0] - a[1]) > rms(a[0]) - 12, "NO CAB stays stereo")
    for m in range(4):
        start(CAB_ON=1); lib.t_out(m); run(np.zeros(24000)); y = run(g); check(np.isfinite(y[0]).all() and rms(y[0]) > -40, f"output mode {m}: dry signal level", f"{rms(y[0]) - rms(0.505*g):+.1f} {rms(y[1]) - rms(0.505*g):+.1f} dB")
    for i in range(MODS):                                 # modulation must survive in mono
        start(MOD_ON=1, MOD_TYPE=i, MOD_MIX=100, MOD_DEPTH=120); lib.t_out(1); run(np.zeros(24000)); y = run(g)[0]; k = np.dot(y, g[:len(y)]) / np.dot(g[:len(y)], g[:len(y)]); d = rms(y - k * g[:len(y)]) - rms(y); check(d > -25, f"{name('mod', i)}: audible in mono", f"moving part {d:.0f} dB")
def bypass():
    g = chord(3)
    for i in (0, 2, 8, 13):
        lib.t_init(); lib.t_load(i); run(np.zeros(9600)); run(g); lib.t_bypass(1); run(np.zeros(int(25 * FS))); y = run(g); e = max(np.abs(y[k] - 0.505 * g[:len(y[k])]).max() for k in (0, 1))
        check(e < 2e-4, f"{name('preset', i)}: bypass is transparent", f"error {e:.0e}"); lib.t_level(-20); run(np.zeros(9600)); y = run(g); check(abs(rms(y[0]) - rms(0.505 * g)) < 0.1, "bypass does not depend on the output level"); lib.t_level(0)
    lib.t_init(); lib.t_load(2); run(np.zeros(9600)); run(g); lib.t_bypass(1); y = run(np.zeros(48000))[0]; check(rms(y[9600:24000]) > -60, "bypass: echoes and reverb ring out", f"{rms(y[9600:24000]):.0f} dBFS")
def silence(part):
    for i in range(part, PRESETS, 4):
        lib.t_init(); lib.t_load(i); run(np.zeros(9600)); run(chord(1.5)); y = run(np.zeros(int(70 * FS))); e = max(np.abs(v[-48000:]).max() for v in y); z = int(np.abs(np.round(y[0][-48000:] * 8388607)).max()); check(z == 0, f"{name('preset', i)}: silence ends in digital zero", f"{e:.0e}")
def clicks():
    """4.5 kHz and up after each switch, against the same guitar without one"""
    N = 72000; x = 0.15 * np.sin(2 * np.pi * 165 * np.arange(N) / N) + 0.1 * np.sin(2 * np.pi * 220 * np.arange(N) / N)      # whole periods: repeats without a seam
    def go(label, a, b, setup):
        setup(); run(x); s0 = run(x); a(); y = run(x); s1 = run(x); b(); y2 = run(x); st = max(hp(v)[4000:].max() for v in (*s0, *s1)); j = max(hp(np.r_[s, v])[len(s):].max() for s, v in zip((*s0, *s1), (*y, *y2))); check(j < 1.5 * st + 6e-4, f"no click: {label}", f"{j:.1e}, steady {st:.1e}")
    full = lambda: start(MOD_ON=1, MOD_TYPE=CE2, DLY_ON=1, DLY_TYPE=SDE, REV_ON=1, REV_TYPE=HALL, CMP_ON=1)
    for s in ("GATE_ON", "CMP_ON", "DRV_ON", "AMP_ON", "CAB_ON", "MOD_ON", "DLY_ON", "REV_ON"): go(s, lambda: set_(**{s: 1 - lib.t_get(P[s])}), lambda: set_(**{s: 1 - lib.t_get(P[s])}), full)
    for s, n in (("CMP_TYPE", 3), ("DRV_TYPE", DRIVES), ("AMP_TYPE", AMPS), ("CAB_TYPE", CABS), ("MOD_TYPE", MODS), ("DLY_TYPE", ECHOES), ("REV_TYPE", VERBS)):
        def each(n=n, s=s): [(set_(**{s: k}), run(x[:9600 // 64 * 64])) for k in range(n)]
        sec = dict(CMP="CMP_ON", DRV="DRV_ON", AMP="AMP_ON", CAB="CAB_ON", MOD="MOD_ON", DLY="DLY_ON", REV="REV_ON")[s[:3]]
        worst, st = 0, 0
        full(); set_(**{sec: 1}); run(x)
        for k in list(range(1, n)) + [0]:
            s0 = run(x[:28800]); set_(**{s: k}); y = run(x[28800:57600]); s1 = run(np.r_[x[57600:], x[:14400]])
            j = max(hp(np.r_[a, b])[len(a):].max() for a, b in zip(s0, y)); q = max(max(hp(v)[4000:20000].max() for v in s0), max(hp(v)[2000:12000].max() for v in s1)); worst, st = max((worst, st), (j, q), key=lambda p: p[0] / (1.5 * p[1] + 6e-4))
        check(worst < 1.5 * st + 6e-4, f"no click: every {s}", f"{worst:.1e}, steady {st:.1e}")
    for m in range(1, 4): go(f"output mode {m}", lambda: lib.t_out(m), lambda: lib.t_out(0), full)
    go("bypass", lambda: lib.t_bypass(1), lambda: lib.t_bypass(0), full); go("tuner", lambda: lib.t_tuner(1), lambda: lib.t_tuner(0), full); go("level", lambda: lib.t_level(-20), lambda: lib.t_level(0), full)
    go("freeze", lambda: lib.t_freeze(1), lambda: lib.t_freeze(0), full); go("overload", lambda: lib.t_report(1.2, 30 + 60), lambda: set_(REV_MIX=80), full)
    for i in range(PRESETS):
        go(f"preset {name('preset', i)} -> next", lambda: lib.t_load((i + 1) % PRESETS), lambda: lib.t_load(i), lambda: (lib.t_init(), lib.t_load(i), run(np.zeros(9600))))
def robust():
    g = chord(2); lib.t_init(); lib.t_load(0); run(np.zeros(9600)); ok = []
    for i in range(PRESETS):
        lib.t_load(i); run(np.zeros(9600)); x = g[:9600].copy(); x[1000] = np.nan; x[2000] = np.inf; x[3000] = -np.inf; x[4000] = 1e20; y = run(x); z = run(g); ok.append(all(np.isfinite(v).all() for v in (*y, *z)) and rms(z[0]) > -45)
    check(all(ok), "NaN, inf and 1e20 at the input: plays on", f"{sum(ok)} of {PRESETS} presets")
    lib.t_sick(); run(np.zeros(9600)); y = run(g); check(np.isfinite(y[0]).all() and rms(y[0]) > -45, "guitar side restarted by the main loop")
    full = dict(BARE, MOD_ON=1, DLY_ON=1, REV_ON=1, REV_MIX=200)
    start(**full); ref = run(g); lib.t_report(1.2, 9); lib.t_report(0.5, 1); check(lib.t_shed() == 0, "overload: nine bad blocks change nothing")
    lib.t_report(1.2, 10); a = lib.t_shed(); run(g); lib.t_report(1.2, 15); b = lib.t_shed(); lib.t_report(1.2, 20); c = lib.t_shed(); run(g); y = run(g); check((a, b, c) == (1, 1, 2), "overload: reverb first, then modulation", f"{a} {b} {c}")
    set_(REV_MIX=200); run(np.zeros(9600)); z = run(g); check(lib.t_shed() == 0 and abs(rms(z[0]) - rms(ref[0])) < 1.5, "overload: the next edit restores both", f"{rms(z[0]) - rms(ref[0]):+.1f} dB")
    lib.t_init(); lib.t_peak(); run(0.5 * np.ones(640)); p = lib.t_peak(); lib.t_input(6); run(np.zeros(9600)); lib.t_peak(); run(0.25 * np.ones(640)); q = lib.t_peak(); check(abs(p - 0.5) < 1e-3 and abs(q - 0.499) < 5e-3, "input meter and trim", f"{p:.3f} {q:.3f}"); lib.t_input(0)
    start(); lib.t_tuner(1); run(g); y = run(tone(110, 1.5, 0.3)); hz = lib.t_tunerhz(); check(np.abs(y[0]).max() == 0, "tuner mutes the output")
    if not os.environ.get("UF_STUB"): run(tone(110, 2, 0.3)); hz = lib.t_tunerhz(); check(abs(hz / 110 - 1) < 6e-4, "tuner reads 110 Hz through the chain", f"{hz:.2f}")
    lib.t_tuner(0); run(np.zeros(9600)); y = run(g); check(abs(rms(y[0]) - rms(0.505 * g)) < 0.1, "tuner off: sound is back")
    # the main loop may be slow: presets and edits must still arrive, and hold no half-set state
    lib.t_init(); ok = True
    for i in range(32): lib.t_load(i % 16); y = run(g[:19200], lazy=37); ok &= np.isfinite(y[0]).all()
    check(ok and all(lib.t_get(p) == lib.t_preset(15, p) for p in range(len(NAMES))), "main loop called only every 50 ms: presets still load")
def extremes():
    lib.t_init(); g = np.r_[chord(0.3, peak=1.0), np.sign(tone(97, 0.2, 1))]; pk, bad = 0, []
    for base in (0, 8, 13):
        for i, n in enumerate(NAMES):
            for w in (0, 1):
                lib.t_load(base); run(g[:3200]); lib.t_set(i, lib.t_range(i, w)); y = run(g); p = max(np.abs(v).max() for v in y); pk = max(pk, p)
                if not (np.isfinite(y[0]).all() and np.isfinite(y[1]).all() and p <= 1.0): bad.append((n, w))
    check(not bad, "every parameter at both ends, full-scale playing: output inside the DAC", f"peak {pk:.3f} {bad[:4]}")
def fuzz(seed):
    rng = np.random.default_rng(seed); lib.t_init(); ok, pk = True, 0; g = chord(4, peak=1.0, seed=seed)
    for k in range(700):
        for _ in range(rng.integers(1, 6)): i = int(rng.integers(len(NAMES))); lib.t_set(i, int(rng.integers(lib.t_range(i, 0), lib.t_range(i, 1) + 1)))
        q = rng.integers(40)
        if q == 0: lib.t_load(int(rng.integers(PRESETS)))
        elif q == 1: lib.t_out(int(rng.integers(4)))
        elif q == 2: lib.t_bypass(int(rng.integers(2)))
        elif q == 3: lib.t_freeze(int(rng.integers(2)))
        elif q == 4: lib.t_tuner(int(rng.integers(3) == 0))
        elif q == 5: lib.t_report(1.3, 12)
        elif q == 6: lib.t_level(float(rng.uniform(-40, 6)))
        a = int(rng.integers(0, len(g) - 9600)); y = run(g[a:a + 64 * int(rng.integers(1, 40))], lazy=int(rng.integers(1, 9))); p = max(np.abs(v).max() for v in y); pk = max(pk, p); ok &= bool(np.isfinite(y[0]).all() and np.isfinite(y[1]).all() and p <= 1.0)
    lib.t_freeze(0); lib.t_bypass(0); lib.t_tuner(0); lib.t_out(0); lib.t_level(0); lib.t_load(15); run(np.zeros(int(3 * FS))); y = run(chord(1)); e = np.abs(y[0] - 0.505 * chord(1)[:len(y[0])]).max()
    check(ok and e < 1e-4, f"random turning of everything while playing, {seed}", f"peak {pk:.3f}; FLAT DI afterwards exact to {e:.0e}")
def sizes():
    s = [lib.t_sizes(i) for i in range(4)]; check(s[0] <= 32768, "engine state fits 32 KB of CCM (PC pointers are larger)", f"{s[0]} bytes"); check(s[1] + s[2] <= 107 * 1024, "echo + reverb fit 107 KB of SRAM", f"{s[1]} + {s[2]} = {s[1]+s[2]} bytes")
    bad = [(name('preset', i), n) for i in range(PRESETS) for p, n in enumerate(NAMES) if not lib.t_range(p, 0) <= lib.t_preset(i, p) <= lib.t_range(p, 1) or (lib.t_preset(i, p) - lib.t_range(p, 0)) % lib.t_range(p, 2)]; check(not bad, "preset values are on the menu's steps", str(bad[:3] or ""))
    names = [name(k, i) for k, n in (("preset", 16), ("mod", MODS), ("echo", ECHOES), ("verb", VERBS), ("amp", AMPS), ("drive", DRIVES), ("cab", CABS + 4)) for i in range(n)]; check(max(map(len, names)) <= 11, "names fit the display")

SECTIONS = dict(sizes=sizes, mod_bbd=mod_bbd, mod_phase=mod_phase, mod_rest=mod_rest, echoes=echoes, verbs=verbs, levels=levels, outputs=outputs, bypass=bypass, clicks=clicks, robust=robust, extremes=extremes,
                **{f"silence{k}": (lambda k=k: silence(k)) for k in range(4)}, **{f"fuzz{s}": (lambda s=s: fuzz(s)) for s in range(1, 5)}, **{f"freeze verb {t}": (1, t) for t in range(VERBS)}, **{f"freeze echo {t}": (0, t) for t in range(ECHOES)})
def one(n):
    import time; t = time.time(); r = one_(n); return r[0] + f"  ({time.time() - t:.0f} s)", *r[1:]
def one_(n):
    global fails; f = SECTIONS[n]
    if isinstance(f, tuple): return (n, *freeze_case(f))
    fails = 0; buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        try: f()
        except Exception:
            import traceback; fails += 1; print("FAIL ", n, traceback.format_exc())
    return n, fails, buf.getvalue()
if __name__ == "__main__":
    import time; t0 = time.time(); want = [n for n in SECTIONS if len(sys.argv) < 2 or any(a in n for a in sys.argv[1:])]; total = 0
    order = sorted(want, key=lambda n: -{"bypass": 9, "mod_bbd": 8, "verbs": 2, "echoes": 2, "clicks": 7}.get(n, 5 if n[:7] == "silence" else 0))
    with mp.get_context("fork").Pool(os.cpu_count()) as pool:
        for n, f, text in pool.imap(one, order, 1): print(f"--- {n}\n{text}", end=""); total += f
    print(f"\n{total} failure(s), {time.time() - t0:.0f} s"); sys.exit(total > 0)
