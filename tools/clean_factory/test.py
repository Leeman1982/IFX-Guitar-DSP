#!/usr/bin/env python3
"""Checks the 80s Clean Factory on the PC.  Needs gcc, numpy.   python3 test.py"""
import sys
from cllib import *
from ctypes import c_float as cllib_f
fails = 0
def check(ok, what, info=""):
    global fails; fails += not ok; print(f"{'PASS' if ok else 'FAIL'}  {what:64} {info}")
db = lambda x: 20 * np.log10(np.abs(x) + 1e-12)
rms = lambda x: 20 * np.log10(np.sqrt(np.mean(np.square(x))) + 1e-12)
sine = lambda f, a, sec, fs=FS: a * np.sin(2 * np.pi * f * np.arange(int(sec * fs)) / fs)
DYNA, DBX, U76 = 0, 1, 2
gain = lambda t, a, lvl, f=400: rms(comp(t, a, sine(f, 10 ** (lvl / 20), 3))[-24000:]) - lvl + 3.01

# ---- compressors against the schematic / published figures
trim = 20 * np.log10(0.833 * 0.25 * 2)
for a, rs in ((1.0, 27e3), (0.0, 527e3)):                # 9 V - two diode drops into 27k + pot; OTA gm = Iabc / 52 mV
    want = 20 * np.log10(2 / 17 * (9 - 1.3) / rs / 0.0517 * 150e3); got = gain(DYNA, a, -65) - trim
    check(abs(got - want) < 0.7, f"Dyna Comp gain, Sensitivity {'max' if a else 'min'}", f"{got:.1f} dB, schematic {want:.1f}")
r = [gain(DYNA, 1.0, -65, f) - gain(DYNA, 1.0, -65, 400) for f in (100, 1000, 4000)]
check(abs(r[0]) < 1.6 and abs(r[1]) < 0.5 and abs(r[2]) < 1.5, "Dyna Comp: treble boost and cut cancel", f"{r[0]:+.1f} / {r[1]:+.1f} / {r[2]:+.1f} dB at 100 / 1k / 4k")
o = [gain(DYNA, 1.0, l) + l for l in (-40, -12)]
check(abs(o[1] - o[0]) < 1.5, "Dyna Comp: 28 dB of input becomes a flat output", f"{o[1]-o[0]:+.2f} dB")
x = np.concatenate([sine(400, 0.5, 1), sine(400, 0.002, 3)]); y = comp(DYNA, 1.0, x); e = [rms(y[int(s * FS):int(s * FS) + 1200]) for s in (1.02, 1.1, 1.2, 1.5, 2.5)]
check(e[4] - e[0] > 10 and e[3] > e[2] > e[1], "Dyna Comp: slow release through 150k and 10u", f"gain returns {e[1]-e[0]:.1f} dB in 0.1 s, {e[4]-e[0]:.1f} dB in 1.5 s")

def dbx_time(step):
    """time to reach 63 % of the gain change after a level step, far above threshold"""
    lo = 10 ** (-32 / 20); hi = lo * 10 ** (step / 20); n1 = int(1.0 * FS) // 16 * 16
    c = np.concatenate([np.full(n1, lo), np.full(n1, hi)]); g = db(comp(DBX, 1.0, c) / c); a, b = g[n1 - 200], g[-1]
    return 1e3 * np.argmax(g[n1:] <= a + 0.632 * (b - a)) / FS
for step, want in ((10, 15), (20, 5), (30, 3)):
    got = dbx_time(step); check(abs(got - want) < 2.0, f"dbx 160X attack, {step} dB step", f"{got:.1f} ms, manual {want} ms")
n1 = int(FS) // 16 * 16; c = np.concatenate([np.full(n1, 0.9), np.full(n1, 0.003)]); g = db(comp(DBX, 1.0, c) / c); i = n1 + np.array([1200, 3600])
rate = (g[i[1]] - g[i[0]]) / (2400 / FS) / 0.75
check(abs(rate - 125) < 8, "dbx 160X release rate", f"{rate:.0f} dB/s, manual 125 dB/s")
s = (gain(DBX, 1.0, -8) + -8 - gain(DBX, 1.0, -28) + 28) / 20
check(abs(1 / s - 4) < 0.15, "dbx 160X ratio", f"{1/s:.2f}:1")
s = (gain(U76, 0.6, -6) + -6 - gain(U76, 0.6, -20) + 20) / 14
check(3.2 < 1 / s < 5.0, "1176 ratio", f"{1/s:.2f}:1, button 4:1")
c = np.concatenate([np.full(n1, 0.05), np.full(n1, 0.5), np.full(2 * n1, 0.05)]); g = db(comp(U76, 0.6, c) / c)
a, b = g[n1 - 50], g[2 * n1 - 50]; ta = np.argmax(g[n1:] <= a + 0.632 * (b - a)) / FS; tr = np.argmax(g[2 * n1:] >= b + 0.632 * (a - b)) / FS
check(20e-6 <= ta <= 800e-6 and 0.05 < tr < 1.1, "1176 attack and release inside the original's range", f"{ta*1e6:.0f} us (20..800), {tr*1e3:.0f} ms (50..1100)")
for t, nme in enumerate(("Dyna Comp", "dbx 160X", "1176")):
    y = [np.abs(comp(t, a, 0.99 * np.sign(sine(200, 1, 1)))).max() for a in (0, .5, 1)]; check(np.isfinite(y).all() and max(y) <= 1.11, f"{nme}: full-scale square wave stays inside the output stage", f"peak {max(y):.1f}")

# ---- delays
EN = ("DD-2", "SDE-3000", "DM-2", "PINGPONG", "DUAL")
for t, nme in enumerate(EN):
    T = 400.0; x = np.zeros(int(3.2 * FS2)); w = np.hanning(64); x[:64] = 0.5 * w; l, r = echo(t, T, 0.6, 0.0, x)
    seg = lambda y, ms: np.abs(y[int((ms - 40) * 1e-3 * FS2):int((ms + 40) * 1e-3 * FS2)])
    pos = lambda y, ms: (np.argmax(seg(y, ms)) - 32) / FS2 * 1e3 + ms - 40; lev = lambda y, ms: seg(y, ms).max()
    err = pos(l, T) - T
    if t == 3: ok = lev(l, 400) > 0.3 and lev(r, 400) < 0.01 and lev(r, 800) > 0.15 and lev(l, 800) < 0.01; what = "echoes alternate left, right"
    elif t == 4: ok = lev(r, 300) > 0.3 and lev(l, 300) < 0.01 and lev(l, 400) > 0.3; what = "right plays 3/4 of left"
    else: ok = np.allclose(l, r); what = "centred"
    check(ok and abs(err) < 0.6, f"{nme}: delay time; {what}", f"{T:.0f} ms {err:+.2f} ms")
    if t < 3:
        q = [lev(l, T * (k + 1)) for k in range(4)]; check(0.3 < q[2] / q[1] < 0.66, f"{nme}: feedback 0.6, each repeat duller", " ".join(f"{v:.3f}" for v in q))
    y = echo(t, T, 0.0, 0.0, 0.2 * np.sin(2 * np.pi * np.cumsum(np.linspace(20, 11500, 120000)) / FS2))[0]; D = int(T * 1e-3 * FS2)
    f = np.linspace(20, 11500, 120000); e = np.array([rms(y[D + i:D + i + 1000]) for i in range(0, 100000, 250)]); fc = f[np.arange(0, 100000, 250) + 500]; ref = e[(fc > 800) & (fc < 1200)].mean()
    bw = fc[(e < ref - 3) & (fc > 1000)]; bw = bw[0] if len(bw) else 99999; want = {0: 7000, 2: 2800}.get(t)
    check(want is None or abs(bw / want - 1) < 0.08, f"{nme}: -3 dB treble limit", (f"{bw/1000:.1f} kHz" if bw < 99999 else "above 10.9 kHz") + (f", target {want/1000:.1f}" if want else ""))
    rng = np.random.default_rng(1); y = echo(t, 300, 0.95, 1.0, np.concatenate([rng.uniform(-1, 1, 24000), np.zeros(int(60 * FS2))]))[0]
    check(np.abs(y).max() < 2 and np.abs(y[-2000:]).max() < 2e-3, f"{nme}: maximum feedback never runs away and dies out", f"peak {np.abs(y).max():.2f}, tail {np.abs(y[-2000:]).max():.0e}")

# ---- reverbs
def rt60(h):
    e = np.cumsum((h ** 2)[::-1])[::-1]; d = 10 * np.log10(e / e[0] + 1e-15); return 3 * (np.argmax(d < -25) - np.argmax(d < -5)) / FS2
for t, nme in enumerate(("PLATE", "HALL", "ROOM")):
    res = []
    for s in (0.8, 1.5, 3.0, 6.0) if t < 2 else (0.5, 1.0, 2.0):
        x = np.zeros(int(FS2 * (1.3 * s + 0.5))); x[:240] = np.random.default_rng(0).uniform(-.5, .5, 240); l, r = verb(t, s, 10000, 0, x); res.append((s, rt60(l)))
    check(all(abs(b / a - 1) < 0.15 for a, b in res), f"{nme}: decay time follows the knob", " ".join(f"{a}:{b:.2f}" for a, b in res) + " s")
    check(abs(np.corrcoef(l, r)[0, 1]) < 0.15, f"{nme}: left and right are independent", f"correlation {np.corrcoef(l, r)[0,1]:+.2f}")
    d = verb(t, 2.0, 1500, 0, np.r_[np.random.default_rng(0).uniform(-.5, .5, 240), np.zeros(60000)])[0]; S = lambda a: np.abs(np.fft.rfft(a * np.hanning(len(a)))) ** 2
    hi = lambda a: 10 * np.log10(S(a)[int(3000 * len(a) / FS2):].sum() / S(a)[:int(1000 * len(a) / FS2)].sum())
    check(hi(d[24000:32000]) < hi(d[2000:10000]) - 10, f"{nme}: treble dies first", f"{hi(d[2000:10000]):.0f} -> {hi(d[24000:32000]):.0f} dB")
    y = verb(t, 9.9, 10000, 0, np.r_[np.random.default_rng(2).uniform(-1, 1, int(5 * FS2)), np.zeros(int(30 * FS2))])[0]
    check(np.abs(y).max() < 8 and np.abs(y[-4000:]).max() < 2e-3, f"{nme}: longest decay is stable and ends", f"peak {np.abs(y).max():.2f}, after 30 s {np.abs(y[-4000:]).max():.0e}")
for s, g in ((1.0, 100), (2.4, 240), (4.0, 400)):
    x = np.zeros(30000); x[:240] = np.random.default_rng(0).uniform(-.5, .5, 240); l, r = verb(3, s, 10000, 0, x); e = lambda a, b: rms(l[int(a * 1e-3 * FS2):int(b * 1e-3 * FS2)])
    lvl, aft = e(g * 0.6, g * 0.95), e(g + 90, g + 140); check(e(10, g * 0.3) - lvl < 8 and lvl - aft > 20, f"NONLIN: level for {g} ms, then gone", f"start {e(10, g*0.3):.0f}, end {lvl:.0f}, after {aft:.0f} dB")
x = np.zeros(20000); x[0] = 0.5
d = [np.argmax(np.abs(verb(0, 1, 10000, p, x)[0]) > 1e-3) / FS2 * 1e3 for p in (0, 50, 100)]
check(abs(d[1] - d[0] - 50) < 0.2 and abs(d[2] - d[0] - 100) < 0.2, "pre-delay", f"{d[1]-d[0]:.1f}, {d[2]-d[0]:.1f} ms")

# ---- the whole pedal
g = chord(6.0); lib.t_init(); OFF = dict(CMP_ON=0, CHO_ON=0, DLY_ON=0, REV_ON=0)
set_(**OFF); run(np.zeros(48000)); l, r = run(g); u = g[:len(l)] * 0.505
check(np.abs(l - u).max() < 1e-4 and np.allclose(l, r), "all four off: clean signal at unity gain", f"error {np.abs(l-u).max():.0e}")
levels = []
for i in range(lib.t_presets()):
    lib.t_flags(0, 0); lib.t_load(i); run(np.zeros(24000)); l, r = run(g); lib.t_flags(0, 1); run(np.zeros(48000)); ml, mr = run(g)
    lev = 10 * np.log10((np.mean(l ** 2) + np.mean(r ** 2)) / 2) - rms(u); mono = rms(ml) - rms(u); levels.append(lev)
    nme = lib.t_preset(i).decode()
    check(abs(lev) < 3.0 and max(np.abs(l).max(), np.abs(r).max()) < 0.95, f"{nme}: loudness close to bypass, no clipping", f"{lev:+.1f} dB, peak {max(np.abs(l).max(), np.abs(r).max()):.2f}")
    check(np.allclose(ml, mr) and abs(mono - lev) < 3.0, f"{nme}: mono output keeps the level", f"{mono - lev:+.1f} dB against stereo")
lib.t_flags(0, 0)
check(max(levels) - min(levels) < 3.0, "presets are matched in loudness", f"spread {max(levels)-min(levels):.1f} dB")

lib.t_load(0); lib.t_flags(0, 0); run(np.zeros(24000)); run(g); lib.t_flags(1, 0); l, r = run(g); u = 0.505 * g[:len(l)]
check(np.abs(l[-48000:] - u[-48000:]).max() < 2e-3, "bypass: clean signal once the tails are gone", f"{np.abs(l[-48000:]-u[-48000:]).max():.0e}")
lib.t_load(5); lib.t_flags(0, 0); run(np.zeros(48000)); run(g); lib.t_flags(1, 0); l, r = run(np.zeros(48000)); check(rms(l[12000:24000]) > -55, "bypass: echoes and reverb ring out", f"{rms(l[12000:24000]):.0f} dB after 0.3 s")

def click(fn, label):
    """high-passed jump during a switch, against the steady signal: a 110 Hz tone has nothing up there"""
    x = sine(110, 0.15, 1.0); run(x); a, _ = run(x); fn(); b, _ = run(x); s, _ = run(x); hp = lambda y: np.abs(np.diff(y, 3))[100:]
    jump, st = hp(b).max(), max(hp(a).max(), hp(s).max()); check(jump < 1.5 * st + 4e-4, f"no click: {label}", f"{jump:.1e}, steady {st:.1e}")
lib.t_init(); lib.t_load(0)
for sec in ("CMP", "CHO", "DLY", "REV"):
    for v in (0, 1): click(lambda: set_(**{sec + "_ON": v}), f"{sec} {'on' if v else 'off'}")
click(lambda: lib.t_flags(1, 0), "bypass"); click(lambda: lib.t_flags(0, 0), "effect on")
for i in (1, 2, 3, 5, 6, 7, 0): click(lambda: lib.t_load(i), f"change preset to {lib.t_preset(i).decode()}")
click(lambda: set_(DLY_MS=700), "delay time moved"); click(lambda: set_(REV_PRE=90), "pre-delay moved"); click(lambda: set_(CMP_AMT=200), "compression moved")

lib.t_init(); set_(**OFF); set_(REV_ON=1, REV_TYPE=1, REV_MIX=200); wet = lambda: np.std(run(g)[0] - 0.505 * g)
g = g[:len(g) // 64 * 64]; a = wet(); lib.t_report(cllib_f(0.99), 9); lib.t_report(cllib_f(0.5), 1); b = wet(); click(lambda: lib.t_report(cllib_f(0.99), 10), "reverb dropped on overload"); run(np.zeros(48000)); c = wet(); set_(REV_MIX=200); d = wet()
check(abs(b / a - 1) < 0.05 and c < 1e-4 and abs(d / a - 1) < 0.05, "overload: ten bad blocks drop the reverb, the next edit restores it", f"wet {a:.3f} {b:.3f} {c:.0e} {d:.3f}")

rng = np.random.default_rng(3); lib.t_init(); worst = 0; x = 0.9 * np.sign(sine(97, 1, 0.25))      # every control at random, loud input
for k in range(150):
    for p in range(len(NAMES)): lib.t_set(p, int(rng.integers(lib.t_range(p, 0), lib.t_range(p, 1) + 1)))
    l, r = run(x); worst = max(worst, np.abs(l).max(), np.abs(r).max()) if np.isfinite(l).all() and np.isfinite(r).all() else 99
check(worst <= 1.0, "150 random settings at full input: output stays inside the DAC", f"peak {worst:.2f}")
print(f"{fails} failure(s)"); sys.exit(fails)
