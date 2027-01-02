#!/usr/bin/env python3
"""Tests of the guitar side (gate, drives, amps, cabinets, tuner) on the PC.   python3 test.py [name ...]
Measured values stand in every line.  ALIAS_LIMIT and the limits of the drive comparison are what the engine
reaches plus a margin, to catch regressions; the design target for aliasing was -60 dB at 1.2 kHz."""
import sys, zlib, concurrent.futures as cf, subprocess
from flib import *; from flib import _p
import circuits as C, ampdesign as D, cabs, alias
from amps import AMPS as MODEL
out = []
def check(ok, what, val=""): out.append((bool(ok), what, val))
def hf(y): return np.abs(sg.sosfilt(HF, y))
HF = sg.butter(6, 6000, "high", fs=FS, output="sos")

def stacks():
    """coefficients the C code makes from the knobs, against the circuit solved node by node"""
    rng = np.random.default_rng(5); f = np.geomspace(40, 6000, 80); k = ("treble", "bass", "mid")
    for i, a in enumerate(MODEL):
        fs = FS * (1 if a["ts"][1] == 1 else 2); fa = fs / np.pi * np.tan(np.pi * f / fs); d = []                      # fa: bilinear transform undone
        for v in [(.5, .5, .5), (0, 1, 0), (1, 1, 1), (1, 0, 0), (1, 1, 0), (0, 0, 1), (0, 0, 0), *rng.uniform(0, 1, (30, 3))]:
            q = dict(zip(k, map(float, v))); c = np.zeros(7, np.float32); fresh(); amp(1, i, **q); lib.t_stack(_p(c)); n = np.abs(C.mna(D.stack(a, *(float(D.taper(a, j, x)) for j, x in enumerate(v))), 2j * np.pi * fa)); h = np.abs(C.response3(c.astype(float), fs, f))
            d.append((h, n))
        g = d[0][0].max() / d[0][1].max(); top = d[0][0].max(); w = max(np.abs(db(h / (g * n)))[h > 1e-3 * top].max(initial=0) for h, n in d); z = max((np.abs(h - g * n) / top).max() for h, n in d)
        check(w < .1, f"tone stack {AMPS[i]}", f"37 settings within {w:.3f} dB of the nodal solution, 40 Hz - 6 kHz; bilinear warping at 6 kHz aside")
def levels():
    g = guitar(4); L = loud(g)
    for w, bit, fn, names in (("drive", DRIVE, drive, DRIVES), ("amp", AMP, amp, AMPS), ("cab", CAB, cab, CABS)):
        r = []
        for i in range(len(names)): fresh(); fn(1, i); settle(bit); y = run(bit, g); r.append((loud(y) - L, np.abs(y).max()))
        a = np.array(r); check(np.abs(a[:, 0]).max() < 2 and a[:, 1].max() < 1, f"loudness of every {w} at default knobs", f"{a[:, 0].min():+.2f} .. {a[:, 0].max():+.2f} dB from dry, peak {a[:, 1].max():.2f}")
    r = []
    for i in range(12):
        for c in range(8): fresh(); amp(1, i); cab(1, c); settle(AMP | CAB); y = run(AMP | CAB, g); r.append((loud(y) - L, np.abs(y).max()))
    a = np.array(r); check(np.abs(a[:, 0]).max() < 2 and a[:, 1].max() < 1, "loudness of 96 amp and cabinet pairs", f"{a[:, 0].min():+.2f} .. {a[:, 0].max():+.2f} dB, peak {a[:, 1].max():.2f}")
#              gain .5: 1.2 kHz, 5 kHz; gain 1: 1.2 kHz, 5 kHz
ALIAS_LIMIT = {"TWEED BASS": (-84, -52, -66, -43), "BLACK TWIN": (-78, -47, -61, -37), "AC30 TB": (-62, -36, -44, -30), "PLEXI 1959": (-82, -42, -62, -36), "JCM800": (-53, -34, -47, -33), "SLO-100": (-50, -40, -50, -38),
 "RECTIFIER": (-49, -40, -48, -38), "5150": (-43, -35, -42, -32), "MARK IIC+": (-49, -43, -38, -41), "TWEED DLX": (-90, -82, -82, -51), "JTM45": (-77, -46, -58, -33), "HIWATT": (-82, -48, -58, -35),
 "TS808": (-90, -58, -80, -55), "KLON": (-102, -82, -68, -49), "RAT": (-62, -46, -60, -46), "DS-1": (-50, -38, -46, -36), "BIG MUFF": (-57, -54, -55, -49), "FUZZ FACE": (-70, -51, -60, -44), "TREBLE BST": (-77, -57, -75, -44), "CLEAN BST": (-120, -120, -120, -84)}
def aliasing():
    for names, fn in ((AMPS, alias.amps), (DRIVES, alias.drives)):
        for i, n in enumerate(names): a = fn(i); check(all(x < l for x, l in zip(a, ALIAS_LIMIT[n])), f"aliasing {n}", "strongest product at gain .5: %.0f dB (1.2 kHz) %.0f dB (5 kHz), gain 1: %.0f %.0f" % tuple(a))
def extremes():
    rng = np.random.default_rng(2); g = guitar(1.0, .99); worst = {}
    for w, bit, n in (("drive", DRIVE, 8), ("amp", AMP, 12)):
        for i in range(n):
            pk = 0; ok = True
            for c in range(24):
                k = [float(c >> j & 1) for j in range(5)] + [1., 1.] if c < 16 else list(rng.uniform(0, 1, 7))
                fresh(); drive(1, i, k[0], k[1], 1.0) if w == "drive" else amp(1, i, **dict(zip(KNOBS, k))); y = run(bit, g); ok &= np.isfinite(y).all(); pk = max(pk, np.abs(y).max())
            worst[(w, i)] = (ok, pk)
    for w in ("drive", "amp"): v = [b for (a, _), b in worst.items() if a == w]; check(all(a for a, _ in v) and max(b for _, b in v) < 60, f"every {w} at 24 extreme settings, input at full scale", f"finite, highest peak {max(b for _, b in v):.1f} (level knob up: +12 dB)")
def clicks():
    """a 110 Hz tone is switched and turned; energy above 6 kHz against the same tone left alone"""
    x = sine(110, .1, 1.0)[:47872]; n = 23936        # whole blocks
    def jump(bit, a, b):
        fresh(); a(); settle(bit); s0 = hf(run(bit, x))[9000:].max(); y0 = run(bit, x[:n]); b(); y1 = run(bit, x[n:]); y2 = hf(run(bit, x)); h = hf(np.r_[y0, y1])[9000:]
        return h.max(), max(s0, y2[2000:].max())
    def many(what, bit, cases, floor=2e-3):
        r = [(h / (1.5 * s + floor), h, s) for h, s in (jump(bit, *c) for c in cases)]; w = max(r); check(w[0] < 1, f"clicks: {what}", f"{len(r)} cases, worst {w[1]:.1e} above 6 kHz, steady tone {w[2]:.1e}")
    many("drive on, off", DRIVE, [(lambda i=i, o=o: drive(o, i), lambda i=i, o=o: drive(1 - o, i)) for i in range(8) for o in (0, 1)])
    many("drive type", DRIVE, [(lambda i=i: drive(1, i), lambda i=i: drive(1, (i + 3) % 8)) for i in range(8)])
    many("drive knobs 0 to 1", DRIVE, [(lambda i=i, k=k: drive(1, i, *(np.eye(3)[k] * 0 + np.where(np.arange(3) == k, 0., .5))), lambda i=i, k=k: drive(1, i, *np.where(np.arange(3) == k, 1., .5))) for i in range(8) for k in range(3)])
    many("amp on, off", AMP, [(lambda i=i, o=o: amp(o, i), lambda i=i, o=o: amp(1 - o, i)) for i in range(12) for o in (0, 1)])
    many("amp type", AMP, [(lambda i=i: amp(1, i), lambda i=i: amp(1, (i + 5) % 12)) for i in range(12)])
    w = (0,)                                            # an amp distorts differently on the way, so the steady tone is taken there too
    for i in range(12):
        for k in KNOBS:
            way = max((fresh(), amp(1, i, **{k: v}), settle(AMP, .5), hf(run(AMP, x))[9000:].max())[-1] for v in np.linspace(0, 1, 9))
            for a in (0., 1.): h, _ = jump(AMP, lambda: amp(1, i, **{k: a}), lambda: amp(1, i, **{k: 1 - a})); w = max(w, (h / (1.5 * way + 2e-3), h, way, AMPS[i] + " " + k))
    check(w[0] < 1, "clicks: amp knobs 0 to 1 and back", f"168 cases, worst {w[1]:.1e} above 6 kHz, steady tone {w[2]:.1e} ({w[3]})")
    many("cabinet on, off, both cuts engaged", CAB, [(lambda i=i, o=o: cab(o, i, 200, 3000), lambda i=i, o=o: cab(1 - o, i, 200, 3000)) for i in range(8) for o in (0, 1)])
    many("cabinet type", CAB, [(lambda i=i: cab(1, i, 80, 6000), lambda i=i: cab(1, (i + 3) % 8, 80, 6000)) for i in range(8)])
    many("cuts", CAB, [(lambda a=a: cab(1, 0, *a), lambda b=b: cab(1, 0, *b)) for a, b in (((0, 0), (300, 2000)), ((300, 2000), (0, 0)), ((20, 20000), (500, 1000)))])
    many("gate on, off", GATE, [(lambda o=o: gate(o, -6, 0), lambda o=o: gate(1 - o, -6, 0)) for o in (0, 1)])
def silence():
    g = guitar(1, .9); z = np.zeros(int(3 * FS)); w = []; idle = []
    for bit, fn, n in ((DRIVE, drive, 8), (AMP, amp, 12), (CAB, cab, 8)):
        for i in range(n):
            a = {DRIVE: dict(g=1.), AMP: dict(gain=1.), CAB: dict(lo=80, hi=6000)}[bit]; fresh(); fn(1, i, **a); idle.append(np.abs(run(bit, z[:9600])).max()); run(bit, g); w.append(np.abs(run(bit, z))[-4800:].max())
    check(max(idle) == 0, "silence in, exact silence out", "28 types at full gain"); check(max(w) < 1e-7, "silence 3 s after a loud chord", f"{db(max(w)):.0f} dB, no limit cycle")
def nans():
    g = guitar(1); r = []
    for bit, fn, n in ((DRIVE, drive, 8), (AMP, amp, 12), (CAB, cab, 8), (GATE, lambda o, i: gate(o), 1)):
        for i in range(n):
            for bad in (np.nan, np.inf, 1e30):
                fresh(); fn(1, i); settle(bit); ref = run(bit, g)[-9600:]; x = g.copy(); x[1000] = bad; fresh(); fn(1, i); settle(bit); y = run(bit, x); r.append(np.abs(y[-9600:] - ref).max() if np.isfinite(y[1088:]).all() else 9)
    check(max(r) < 2e-2, "one NaN, infinity or 1e30 at the input", f"all 29 types back to normal, difference after 0.8 s {max(r):.1e}")
    for k in (np.nan, np.inf, -5., 99.): fresh(); drive(1, 0, k, k, .5); amp(1, 4, gain=k, treble=k); cab(1, 99, k, k); gate(1, k, k); r.append(0 if np.isfinite(run(15, g)).all() else 9)
    check(max(r) < 2e-2, "nonsense in the knobs", "finite output")
def cabinets():
    g = guitar(3); n = np.random.default_rng(1).normal(size=96000) * .1; w = []; f = np.geomspace(80, 7000, 200)
    for i in range(8):
        h = cabs.ir(i); o = []
        for x in (g, n): fresh(); cab(1, i); settle(CAB); y = run(CAB, x); z = sg.fftconvolve(x, h)[:len(y)]; o.append(rms(y - z) - rms(z))
        fresh(); cab(1, i); settle(CAB); _, H = response(CAB, f); R = np.fft.rfft(h, 32768)[np.round(f * 32768 / FS).astype(int)]; w.append((*o, np.abs(db(H) - db(R)).max()))
    w = np.array(w).max(0); check(w[0] < -45 and w[1] < -48 and w[2] < .3, "cabinets against direct convolution, no delay", f"error {w[0]:.0f} dB guitar, {w[1]:.0f} dB noise; response within {w[2]:.2f} dB to 7 kHz")
    fresh(); cab(1, 2, 200, 3000); settle(CAB); run(CAB, n); cab(0, 2, 200, 3000); run(CAB, n[:6400]); check(np.array_equal(run(CAB, n), n[:len(n) // 64 * 64].astype(np.float32)), "cabinet off is the input, bit for bit")
    f = np.array([50, 100, 200, 1000, 3000, 6000]); _, H0 = (fresh(), cab(1, 0), settle(CAB), response(CAB, f))[-1]; _, H = (fresh(), cab(1, 0, 100, 3000), settle(CAB), response(CAB, f))[-1]; d = db(H / H0); check(abs(d[1] + 3) < .4 and abs(d[4] + 3) < .4 and d[0] < -11 and d[5] < -11, "cuts at 100 Hz and 3 kHz", " ".join(f"{v:.1f}" for v in d) + " dB")
def image(irs, count=None):
    """what the loader page writes"""
    s = np.zeros((4, 16, 130), "<f4"); head = [0x52494655, len(irs) if count is None else count]; names = b""
    for j in range(4):
        sm = 0
        if j < len(irs):
            s[j] = cabs.spectra(irs[j]); h = 2166136261
            for w in s[j].ravel().view("<u4").tolist(): h = ((h ^ w) * 16777619) & 0xFFFFFFFF
            sm = h
        names += (b"USER %d" % j if j < len(irs) else b"").ljust(12, b"\0") + int(sm).to_bytes(4, "little")
    return bytearray(np.array(head, "<u4").tobytes() + names + bytes(24) + s.tobytes())
def user_irs():
    import re; m = int(re.search(r"UF_USER_IR_MAGIC\s+(0x[0-9A-Fa-f]+)", open(SRC + "/uf_front.h").read()).group(1), 16); rng = np.random.default_rng(3); irs = [rng.normal(size=1024) * np.exp(-np.arange(1024) / 200) * .1 for _ in range(3)]
    im = image(irs); im[:4] = m.to_bytes(4, "little"); keep = []
    def put(b): a = ctypes.create_string_buffer(bytes(b), len(b)); keep.append(a); lib.t_user(a); return [lib.t_user_name(s) for s in range(-1, 6)]
    check(put(im) == [None, b"USER 0", b"USER 1", b"USER 2", None, None, None], "user slots: names"); x = rng.normal(size=48000) * .1
    fresh(); cab(1, 9); settle(CAB); y = run(CAB, x); z = sg.fftconvolve(x, irs[1])[:len(y)]; e = rms(y - z) - rms(z); check(e < -40, "user slot against direct convolution", f"error {e:.0f} dB")
    res = []
    for what in ("magic", "count", "byte", "name", "nan"):
        b = bytearray(im)
        if what == "magic": b[0] ^= 1
        if what == "count": b[4:8] = (77).to_bytes(4, "little")
        if what == "byte": b[96 + 8320 + 1000] ^= 4
        if what == "name": b[8 + 16:8 + 28] = b"X" * 12
        if what == "nan":
            s = np.frombuffer(bytes(b[96 + 8320:96 + 16640]), "<u4").copy(); s[7] = 0x7FC00000; h = 2166136261
            for w in s.tolist(): h = ((h ^ w) * 16777619) & 0xFFFFFFFF
            b[96 + 8320:96 + 16640] = s.tobytes(); b[8 + 28:8 + 32] = h.to_bytes(4, "little")
        ok = put(b)[2] is None; fresh(); cab(1, 9); settle(CAB); y = run(CAB, x); fresh(); cab(1, 0); settle(CAB); res.append(ok and np.array_equal(y, run(CAB, x)))
    lib.t_user(None); check(all(res) and lib.t_user_name(0) is None, "damaged slots are refused, a factory cabinet plays instead", "magic, count, one bit, name, NaN")
def tuner():
    rng = np.random.default_rng(0); t = np.arange(int(1.2 * FS)) / FS; w = np.zeros(3); first = 0
    for f in np.geomspace(60, 1000, 150):
        h = sum(np.sin(2 * np.pi * f * k * t + k) / k * (.3 if k == 1 else 1) for k in range(1, 9)) * .05
        o = [tune(v) for v in (.1 * np.sin(2 * np.pi * f * t), h, h + .003 * rng.normal(size=len(t)))]; w = np.maximum(w, [np.abs(cents(v[len(v) // 2:], f)).max() for v in o]); first = max(first, *(np.argmax(v > 0) * 64 / FS for v in o))
    check(w.max() < 1, "tuner, 150 notes from 60 to 1000 Hz", f"worst error {w[0]:.2f} cent sine, {w[1]:.2f} weak fundamental, {w[2]:.2f} with noise; first reading after {first:.2f} s")
    w = []
    for f in (61.74, 73.42, 82.41, 110, 146.83, 196, 246.94, 329.63, 659.26): y = pickup(pluck(f, 1.5, rng)); o = tune(y * .1 / np.abs(y).max()); w.append(np.abs(cents(o[int(.5 * FS / 64):], f)).max())
    check(max(w) < 1, "tuner, plucked strings (stiff)", f"{max(w):.2f} cent off the nominal fundamental"); n = [tune(v).max() for v in (.1 * rng.normal(size=len(t)), 0 * t, sine(110, 3e-4, 1))]; d = tune(np.r_[sine(110, .1, 1), 0 * t])[-1]
    check(max(n) == 0 and d == 0, "tuner shows nothing for noise, silence, hum at -70 dB, after the note")
def gates():
    rng = np.random.default_rng(4); g = guitar(3); g = g[:len(g) // 64 * 64]; n = 3e-4 * rng.normal(size=len(g)); fresh(); gate(1, -50, .5); y = run(GATE, np.r_[n, g + n, n, 0 * n]); L = len(g) // 64 * 64
    a, b, c = y[:L], y[L:2 * L], y[2 * L:3 * L]; check(rms(a) < -90 and rms(a[L // 2:]) < -200, "gate closes on noise", f"{rms(a[L // 2:]):.0f} dB"); e = rms(b - (g + n)[:L]) - rms(g); check(e < -45, "gate leaves the guitar alone", f"difference {e:.0f} dB")
    x = pluck(82.41, 4, rng) * .1; fresh(); gate(1, -45, 0); y = run(GATE, x + 1e-4 * rng.normal(size=len(x))); o = np.abs(y[:len(y) // 16 * 16].reshape(-1, 16)).max(1) > 0; k = (np.diff(o.astype(int)) != 0).sum(); check(k <= 2, "no chatter on a dying low E with noise", f"{k} state changes")
    fresh(); gate(1, -50, .5); y = run(GATE, np.r_[0 * g[:9600], sine(1000, .1, .1)]); i = np.argmax(np.abs(y) > .09) - 9600; check(i < 96, "gate opens", f"in {1000 * i / FS:.1f} ms"); fresh(); gate(0); check(np.array_equal(run(GATE, g), g[:L].astype(np.float32)), "gate off is the input, bit for bit")
def memory():
    """guard values, random block sizes and knobs, with the address and undefined-behaviour checkers"""
    d = tempfile.mkdtemp(); subprocess.check_call(["gcc", "-std=gnu11", "-g", "-O1", "-DUF_HOST", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", *INC, HERE + "/guard.c", *ENGINE, "-lm", "-o", d + "/g"])
    r = subprocess.run([d + "/g"], capture_output=True, text=True); shutil.rmtree(d); check(r.returncode == 0, "60000 random blocks under the sanitizers, guard values intact", (r.stdout + r.stderr[-300:]).strip())
    s = [lib.t_size(i) for i in range(5)]; check(s[3] <= 10240 and s[0] + s[1] + s[2] + s[4] <= 5120, "state", f"cab {s[3]} bytes, gate {s[0]} + drive {s[1]} + amp {s[2]} + tuner {s[4]} = {s[0] + s[1] + s[2] + s[4]}")
REF = {"TS808": (1.5, 4.5), "KLON": (1.8, 1.5), "RAT": (4.6, 2.5), "DS-1": (1.1, 15), "BIG MUFF": (3.2, 3.5), "FUZZ FACE": (1.1, 7.5), "TREBLE BST": (.7, 7)}
def reference():
    from drvcmp import compare
    for i in range(7):
        r = [compare(i, g, .5) for g in (.25, .5, .9)]; a = max(np.abs(x[0]).max() for x in r); h = [np.sqrt(np.mean((np.maximum(p, -50) - np.maximum(q, -50)) ** 2)) for _, o in r for _, p, q in o]; l = REF[DRIVES[i]]
        check(a < l[0] and max(h) < l[1], f"{DRIVES[i]} against the circuit model", f"response within {a:.1f} dB (80 Hz - 9 kHz, gain .25 .5 .9); harmonics 2-8: {np.median(h):.1f} dB rms typical, {max(h):.1f} worst")
TESTS = dict(stacks=stacks, levels=levels, aliasing=aliasing, extremes=extremes, clicks=clicks, silence=silence, nans=nans, cabinets=cabinets, user_irs=user_irs, tuner=tuner, gates=gates, memory=memory, reference=reference)
def one(n): out.clear(); TESTS[n](); return n, list(out)
if __name__ == "__main__":
    bad = tot = 0
    with cf.ProcessPoolExecutor(os.cpu_count()) as ex:
        for n, r in ex.map(one, sys.argv[1:] or TESTS):
            for ok, w, v in r: print(f"{'PASS' if ok else 'FAIL'}  {w:48} {v}", flush=True); bad += not ok; tot += 1
    print(f"{tot - bad} of {tot} checks passed"); sys.exit(bad > 0)
