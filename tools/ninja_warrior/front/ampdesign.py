"""Turns amps.py into what the engine needs: curves, three-pole networks, tone stack polynomials."""
import numpy as np, circuits as C
from amps import AMPS, aud, M, k, u, n, p
NPOS = 17
S1_2X = False
_cache = {}
def tube(s):
    key = (s["B"], s["Ra"], s["Rk"], s["ck"] is not None, s["t"], s["Rs"], s["cf"], s["extra"])
    if key not in _cache: _cache[key] = (*C.stage(s["B"], s["Ra"], s["Rk"], s["t"], s["ck"] is not None, s["Rs"], s["cf"]), key)
    return _cache[key]
def curve5150():
    """V2B > divider > V5B > V5A with feedback > , as one static curve [EST for the dividers]"""
    f1, i1 = C.stage(360, 220*k, 1.82*k, Rs=250*k); f2, i2 = C.stage(360, 220*k, 2.2*k, bypassed=False, Rs=90*k); f3, i3 = C.stage(360, 100*k, 2.2*k, bypassed=False, Rs=250*k)
    d1 = 91 / (91 + 1000 + 44.0); xs = np.r_[-np.geomspace(300, 1e-4, 400), 0, np.geomspace(1e-4, 300, 400)]; y2 = f2(d1 * f1(xs))
    # V5A: 1 M in, 1 M feedback, 1 M to ground: e = (y2 + yo)/3
    e = np.r_[-np.geomspace(200, 1e-4, 400), 0, np.geomspace(1e-4, 200, 400)]; yo = f3(e); src = 3 * e - yo; out = np.interp(y2, src, yo)
    return (lambda x: np.interp(x, xs, out)), i1, dict(Zout=620.0, A=(out[401] - out[399]) / 2e-4)
def source(a, i):
    """Zout of stage i's output, capacitor across plate and cathode"""
    s = a["st"][i]; return (20*k if s["extra"] else tube(s)[1]["Zout"]), s["cp"]
def cathode(s, info, w):
    """gain loss at low frequencies of a partly bypassed cathode, relative to the bypassed curve"""
    if not s["ck"] or s["extra"] and False: return 1.0
    t = 1j * w * s["Rk"] * s["ck"]; return (1 + t) / (1 + info["gmk"] * s["Rk"] + t)
def network(a, i, g):
    """exact small-signal response in front of stage i's curve (volts to volts), knob position g"""
    f = lambda w: None; s = a["st"][i]; info = tube(s)[1]; Cin = 2.3*p + 2.4*p * (1 + info["Ap"]) + 10*p          # 10 p: wiring [EST]
    def H(fr):
        w = 2 * np.pi * fr; sj = 1j * w
        if i == 0: h = 1 / (1 + sj * 68*k * Cin) * sj * 1*M * .1*u / (1 + sj * 1*M * .1*u)
        else:
            z, cp = source(a, i - 1)
            if a["ts"][1] == i: z = 40*k                                                                            # output of the tone stack, roughly [EST]
            h = C.mna(s["net"](g, z) + [("C", "g", "0", Cin)] + ([("C", "P", "0", cp)] if cp else []), sj, out="g")
        return h * cathode(s, info, w)
    return H
def stack(a, t, b, m):
    where = a["ts"][1]; i = len(a["st"]) - 1 if where == "pa" else where - 1; z, _ = source(a, i); return [("R", "in", "s", z)] + a["ts"][0](t, b, m)
def taper(a, j, x): return aud(x) if a["tap"][j] == "a" else x
def build(a):
    """everything the C tables hold, as a dict; volts inside"""
    o = dict(stages=[], err=0.0)
    for i, s in enumerate(a["st"]):
        fs = C.FS * (1 if i == 0 and not S1_2X else 2)
        if s["extra"] == "5150": f, info, _ = curve5150(); key = "5150"
        else: f, info, key = tube(s)
        lo, hi = C.span(f); best = hi
        for h in np.geomspace(1.5, 60, 40):                       # where does the curve become a straight line?
            if h < hi and abs(f(np.array([60.0]))[0] - f(np.array([h]))[0] - (60 - h) * (f(np.array([h]))[0] - f(np.array([h * .97]))[0]) / (.03 * h)) < .06 * (f(np.array([lo]))[0] - f(np.array([60.0]))[0]): best = h; break
        pos = np.linspace(0, 1, NPOS) if s["gain"] else [0.5]; start = (25.0, 600.0, 9000.0); nets = [None] * len(pos)
        for j in range(len(pos) - 1, -1, -1):
            A, c, d, e, st = C.fit3(network(a, i, pos[j])(C.FGRID), fs, start); start = st if c.any() else start
            nets[j] = (A, c, d); o["err"] = max(o["err"], e if pos[j] > 0.1 else 0)
        for j in range(len(pos)):                                 # silent positions borrow the poles next to them
            if not nets[j][1].any(): nets[j] = (nets[j + 1][0], *nets[j][1:])
        if s["gain"]: o["err"] = max(o["err"], C.between([np.r_[q[0], q[1], q[2]] for q in nets], lambda g: network(a, i, g), pos, fs))
        dt2 = 1 / C.FS; cc = s["C"]
        ka = 0.5 * dt2 / (cc * s["Rs"]) if cc and i else 0.0; kr = np.exp(-dt2 / (cc * (s["leak"] + s["Rs"]))) if cc and i else 0.0
        o["stages"].append(dict(f=f, lo=lo, hi=best, key=key, nets=nets, ka=ka, kr=kr, A=info["A"]))
    tube_, cnt, B, Raa, mA, pi, T = a["pa"]; f, info = C.power(tube_, cnt, B, Raa, mA, pi, T); lo, hi = C.span(f)
    o["pa"] = dict(f=f, lo=max(lo, -60), hi=min(hi, 60), key=("pa", a["name"]), T=T, **info)
    o["stack"] = np.array([[[np.r_[C.rational(stack(a, t, b, m))] for t in (0, .5, 1)] for b in (0, .5, 1)] for m in (0, .5, 1)])
    return o
