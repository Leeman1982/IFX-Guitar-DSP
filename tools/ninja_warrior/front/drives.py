"""The eight drive pedals reduced to  pre filter > clipper (> filter > clipper) > post filter,  from the same schematic
values as the netlists in firmware/ZombiSS_MultiEffect/ifx_bf_models.c [SCH].  The transistor curves of the
Fuzz Face and the treble booster are fitted to those models [EST]; the clean boost is a design of its own."""
import numpy as np, circuits as C
from scipy.optimize import least_squares
k, M, u, n, p = 1e3, 1e6, 1e-6, 1e-9, 1e-12; VT = 0.02585
la = lambda x: (np.exp(4.39444915 * x) - 1) / 80.0                                      # audio taper of the reference
DI = {"si": (2.52e-9, 1.752), "ge": (2.0e-7, 1.3)}
def diodes(R, kind):
    """v over x = open-circuit volts behind R, antiparallel pair across the output"""
    Is, nn = DI[kind]
    return lambda x: np.sign(x) * C.bisect(lambda v: np.abs(x) - v - 2 * R * Is * np.sinh(np.minimum(v / (nn * VT), 60)), 0 * x, np.abs(x) + 1e-12)
def soft(Lp, Ln, h): return lambda x: x / (1 + np.where(x > 0, np.abs(x) / Lp, np.abs(x) / Ln) ** h) ** (1 / h)
def P(a, w, b, R, x): return [("R", a, w, R * x + 1), ("R", w, b, R * (1 - x) + 1)]       # as POT_(a, w, b): R(a-w) = R x
W = lambda f: 2j * np.pi * f
def npn(c, b, e, Ic, bf, nf=1.0): gm = Ic / (nf * VT); return [("G", b, e, (c, e, gm)), ("R", b, e, bf / gm)]
def bias(Rc, Re, bf):                                                                        # 470k feedback, 100k to ground, 9 V
    Ic = 3e-4
    for _ in range(50): vb = 0.62 + VT * np.log(Ic / 3e-4) + Ic * Re; Ic = 0.5 * Ic + 0.5 * (9 - vb - 470*k * (vb / (100*k) + Ic / bf)) / Rc
    return Ic
TS_RF = 551*k
def ts_scale(g):                                                                             # clip level with this feedback resistor relative to the largest
    R = 51*k + 500*k * la(g) + 1; x = np.array([R * 3e-4]); x0 = np.array([TS_RF * 3e-4]); return float(diodes(R, "si")(x)[0] / diodes(TS_RF, "si")(x0)[0])
def ts_pre(g):
    R = 51*k + 500*k * la(g) + 1; s = lambda f: W(f); return lambda f: s(f) * 10*k * 1*u / (1 + s(f) * 10*k * 1*u) * s(f) * 47*n / (1 + s(f) * 47*n * 4.7*k) * R / (1 + s(f) * R * 51*p) / ts_scale(g)
def ts_post(t): return lambda f: C.mna([("R", "in", "3", 1*k), ("C", "3", "0", 220*n), ("R", "3", "0", 10*k), ("A", "3", "4", ("7", 0))] + P("3", "5", "4", 20*k, t) +
    [("C", "5", "6", 220*n), ("R", "6", "0", 220), ("R", "4", "7", 1*k), ("C", "7", "8", 1*u), ("R", "8", "out", 1*k), ("R", "out", "0", 100*k)], W(f))
def klon_pre(g): return lambda f: C.mna([("C", "in", "4", 100*n), ("R", "4", "5", 10*k), ("C", "4", "5", 68*n)] + P("5", "0", "8", 100*k, g) + [("R", "8", "9", 2*k), ("R", "9", "10", 15*k),
    ("C", "9", "10", 82*n), ("A", "5", "10", ("11", 3e6)), ("R", "10", "11", 422*k), ("C", "10", "11", 390*p), ("C", "11", "12", 1*u), ("R", "12", "out", 1*k), ("R", "out", "0", 47*k)], W(f))
def klon_sum(g, clip):
    a, b = ("in", "0") if clip else ("x", "in")
    parts = [("R", "3", "6", 5.1*k), ("C", "3", "6", 68*n), ("R", "6", "0", 1.5*k), ("C", "6", "7", 390*n), ("R", "7", "0", 1*k)] + P("6", "16", "0", 100*k, g) + [("C", "13", "14", 1*u), ("R", "14", "15", 47*k),
        ("C", "14", "18", 2.2*n), ("R", "18", "16", 22*k), ("R", "3", "17", 1.5*k), ("C", "17", "0", 1*u), ("R", "17", "15", 15*k), ("R", "15", "16", 27*k), ("C", "15", "19", 27*n), ("R", "19", "16", 12*k),
        ("A", "0", "15", ("20", 0)), ("R", "15", "20", 392*k), ("C", "15", "20", 820*p)]
    m = {"13": "in", "3": "0"} if clip else {"3": "in", "13": "0"}; r = lambda q: m.get(q, q)
    return lambda f: C.mna([(e[0], r(e[1]), r(e[2]), e[3]) for e in parts if r(e[1]) != r(e[2])], W(f), out="20")
def klon_post(t): return lambda f: C.mna([("R", "in", "3", 100*k), ("A", "0", "3", ("4", 0)), ("R", "3", "4", 100*k), ("R", "in", "5", 1.8*k)] + P("7", "6", "5", 10*k, t) + [("C", "6", "3", 3.9*n), ("R", "7", "4", 4.7*k),
    ("C", "4", "8", 4.7*u), ("R", "8", "9", 560), ("R", "9", "0", 10*k)], W(f), out="9")
def rat_pre(g): return lambda f: C.mna([("C", "in", "3", 22*n), ("R", "3", "0", 1*M), ("R", "3", "4", 1*k), ("C", "4", "0", 1*n), ("A", "4", "5", ("6", 1e6)), ("R", "6", "5", 100*k * la(g) + 1), ("C", "5", "6", 100*p), ("R", "5", "7", 47),
    ("C", "7", "0", 2.2*u), ("R", "5", "8", 560), ("C", "8", "0", 4.7*u)], W(f), out="6")
def rat_post(t): return lambda f: C.mna([("R", "in", "5", 100*k * la(1 - t) + 1501), ("C", "5", "0", 3.3*n), ("C", "5", "6", 22*n), ("R", "6", "0", 1*M)], W(f), out="6")
def ds_pre(g): return lambda f: C.mna([("R", "in", "9", 1*k), ("C", "9", "4", 47*n), ("R", "4", "0", 470*k), ("A", "4", "5", ("5", 0)), ("C", "5", "6", 47*n), ("R", "6", "0", 100*k), ("R", "6", "7", 470*k), ("C", "6", "7", 250*p), ("R", "7", "0", 10*k)] +
    npn("7", "6", "e", bias(10*k, 22, 1122), 1122, 1.271) + [("R", "e", "0", 22), ("C", "7", "3", 470*n), ("R", "3", "0", 100*k), ("R", "3", "10", 47*k), ("C", "10", "0", 1*p), ("A", "10", "n", ("o", 0)), ("R", "n", "q", 100*k)] + P("o", "q", "r", 100*k, g) +
    [("C", "o", "q", 250*p), ("R", "r", "s", 4.7*k), ("C", "s", "0", 1*u), ("R", "o", "t", 2.2*k), ("C", "t", "out", 470*n), ("C", "out", "0", 10*n), ("R", "out", "0", 20*k)], W(f))
def ds_post(t): return lambda f: C.mna([("R", "in", "5", 6.8*k), ("C", "5", "0", 100*n), ("C", "in", "6", 22*n), ("R", "6", "7", 2.2*k), ("R", "7", "0", 6.8*k)] + P("5", "8", "7", 25*k, t) + [("R", "8", "0", 100*k)], W(f), out="8")
def fbamp(i, b, c, e, Rin, Rc, Rl=None): return [("R", i, b, Rin), ("R", b, "0", 100*k), ("R", b, c, 470*k), ("C", b, c, 470*p), ("R", c, "0", Rc), ("R", e, "0", 100)] + npn(c, b, e, bias(Rc, 100, 416), 416)
def muff_pre(g): return lambda f: C.mna([("R", "in", "3", 33*k), ("C", "3", "4", 100*n)] + [x for x in fbamp("4", "4b", "5", "6", 1, 15*k)] + [("C", "5", "s", 100*n)] + P("w0", "w", "s", 100*k, g) + [("R", "w0", "0", 820), ("C", "w", "i", 100*n)] +
    fbamp("i", "b2", "c2", "e2", 8.2*k, 10*k) + [("C", "c2", "x", 1*p), ("R", "x", "0", 1*M)], W(f), out="c2")
def muff_mid(_): return lambda f: C.mna([("C", "in", "i", 100*n)] + fbamp("i", "b2", "c2", "e2", 8.2*k, 15*k), W(f), out="c2")
def muff_post(t):
    Ic = 0.45e-3
    return lambda f: C.mna([("R", "in", "s", 7*k), ("R", "s", "9", 33*k), ("C", "9", "0", 10*n), ("C", "s", "10", 3.9*n), ("R", "10", "0", 33*k)] + P("9", "11", "10", 100*k, t) + [("C", "11", "b", 100*n), ("R", "b", "0", 1 / (1 / (390*k) + 1 / (100*k)))] +
        npn("c", "b", "e", Ic, 416) + [("R", "e", "0", 2.7*k), ("R", "c", "0", 12*k), ("C", "c", "out", 100*n), ("R", "out", "0", 100*k)], W(f)) * (W(f) + 950) / (W(f) + 520)   # last factor: matches the lows of the reference [EST]
def clean_post(t): return lambda f: 1 / shelf(f, 10 ** ((.5 - t) * -24 / 20), 2000.) * 10 ** ((t - .5) * 24 / 20)      # treble -12..+12 dB around 2 kHz
one = lambda f: np.ones(len(f), complex)
# ---- measured on the reference: small-signal response, then the shape of the curve
def measured(model, g, t, fr, a=None):
    """gain of the reference at the given frequencies, one weak sine each"""
    import reflib as R
    a = a or {5: 3e-5, 7: 1e-4, 3: 5e-5}.get(model, 3e-4); N = 12000; out = []; R.select(model, g, t)
    for f in fr:
        kk = max(1, int(round(f * N / 48000))); i = np.arange(2 * N); z = np.exp(-2j * np.pi * kk * i[:N] / N) * 2 / N; y = [R.run(sg * a * np.sin(2 * np.pi * kk * i / N))[-N:] for sg in (1, -1)]; out.append(1j * np.sum(0.5 * (y[0] - y[1]) * z) / a)
    return np.array(out)
def shift(x, c, xc):                                                                         # steady offset that the charge of the rectified peaks builds up
    return float(C.bisect(lambda b: c * np.maximum(x - b - xc, 0).mean() - b, 0.0, np.abs(x).max() + 1e-9))
def fit_curve(model, settings, start, levels=(.03, .1, .2, .4), f0=220.0):
    """corner volts up and down, hardness, charge, charge threshold"""
    import reflib as R
    from signals import db
    N = 48000; jobs = []; h = np.arange(1, 9)
    for g, t in settings:
        H = measured(model, g, t, [f0])
        for a in levels:
            kk = int(f0); x = a * np.sin(2 * np.pi * kk * np.arange(2 * N) / N); R.select(model, g, t); y = R.run(x)[-N:]; jobs.append((a * abs(H[0]), np.abs(np.fft.rfft(y))[kk * h] * 2 / N))
    ph = np.sin(2 * np.pi * np.arange(512) / 512)
    def sim(q, a): Lp, Ln, hh, c, xc = np.exp(q); x = a * ph; y = soft(Lp, Ln, hh)(x - shift(x, c, xc)); return np.abs(np.fft.rfft(y))[1:9] * 2 / 512
    def cost(q): return np.concatenate([(db(sim(q, a) + 3e-3 * r[0]) - db(r + 3e-3 * r[0])) * np.r_[2, 1, 1, .7, .7, .5, .5, .5] for a, r in jobs])
    r = least_squares(cost, np.log(start), bounds=(np.log(np.r_[.02, .02, .7, .01, 1e-3]), np.log(np.r_[9, 9, 12, 60, 5]))); return np.exp(r.x), float(np.sqrt(np.mean(r.fun ** 2)))
FR = C.FGRID
LAT = {}
def table_of(model, g, t):
    """measured response without the reference's own latency (the delay that leaves the best three-pole fit)"""
    h = measured(model, g, t, FR)
    if model not in LAT: LAT[model] = min(np.arange(0, 12, .25), key=lambda d: C.fit3(h * np.exp(2j * np.pi * FR / 48000 * d), 2 * C.FS)[3])
    h = h * np.exp(2j * np.pi * FR / 48000 * LAT[model]); return lambda f: np.interp(f, FR, h.real) + 1j * np.interp(f, FR, h.imag)
def shelf(f, K, f0): return (W(f) + 2 * np.pi * f0 * K ** .5) / (W(f) + 2 * np.pi * f0 / K ** .5)
def fitted(d):
    """Fuzz Face, treble booster: everything in units of the digital full scale of the reference"""
    if d["fit"] == 7:                                                                       # silicon; tone: treble cut behind it, an addition
        q, e = fit_curve(7, ((.3, 1.), (.6, 1.), (.9, 1.)), (.26, .16, 3, 4, .1)); d["pre"] = lambda g: (lambda h: lambda f: h(f) / 1.5)(table_of(7, g, 1.)); d["post"] = lambda t: lambda f: 1 / (1 + 1j * f / (1000 * 16 ** t)); tau = .1
    else:                                                                                   # tone: size of the input capacitor, in the middle stock; gain: input level +-12 dB
        q, e = fit_curve(8, ((.5, 1.), (.8, 1.), (1., 1.)), (2.2, 1.1, 4, 2.5, .5)); h = table_of(8, .5, 1.); d["swap"] = True; d["pre"] = lambda t: lambda f: h(f) / 1.5 * shelf(f, 10 ** ((.5 - t) * 24 / 20), 700.); d["post"] = lambda t: one
        d["gin"] = lambda g: 10 ** ((24 * g - 12) / 20); tau = .18
    f = soft(*q[:3]); dt2 = 1 / C.FS; kr = np.exp(-dt2 / tau); d["curves"] = [(d["name"], f, (-8 * q[1], 8 * q[0]))]; d["shift"] = (q[3] * (1 - kr) / 2, kr, q[4]); d["fiterr"] = e; return d
# name, pre(g), curves, mid, mix ("none", "gain" or "filter"), post(t), per-gain output scale
dt2 = 1 / C.FS; DS_C, DS_XC = 1.5, 4.0                                                     # booster transistor: charge of its input capacitor, fitted to the reference [EST]
DS_SHIFT = (DS_C * (1 - np.exp(-dt2 / .03)) / 2, np.exp(-dt2 / .03), DS_XC)
DRIVES = [
 dict(name="TS808", pre=ts_pre, curves=[("ts", diodes(TS_RF, "si"), (-12, 12))], mix=lambda g: 1.0, post=ts_post, out=ts_scale, ref=0),
 dict(name="KLON", pre=klon_pre, curves=[("klon", diodes(1*k, "ge"), (-3, 3))], dry=lambda g: lambda f: klon_sum(g, False)(f) / klon_sum(.5, True)(f) * (abs(klon_sum(.5, True)(np.array([1000.]))[0]) / abs(klon_sum(g, True)(np.array([1000.]))[0])),
      out=lambda g: abs(klon_sum(g, True)(np.array([1000.]))[0]) / abs(klon_sum(.5, True)(np.array([1000.]))[0]), post=lambda t: lambda f: klon_sum(.5, True)(f) * klon_post(t)(f), ref=1),
 dict(name="RAT", pre=rat_pre, curves=[("rat", diodes(1*k, "si"), (-3.4, 3.4))], post=rat_post, ref=3),
 dict(name="DS-1", pre=ds_pre, curves=[("ds1", diodes(2.2*k, "si"), (-3.4, 3.1))], shift=DS_SHIFT, post=ds_post, ref=4),
 dict(name="BIG MUFF", pre=muff_pre, curves=[("muff", diodes(470*k, "si"), (-12, 12)), ("muff", None, None)], mid=muff_mid, post=muff_post, ref=5),
 dict(name="FUZZ FACE", fit=7, settings=((.3, 1.), (.6, 1.), (.9, 1.)), ref=7),
 dict(name="TREBLE BST", fit=8, ref=8),
 dict(name="CLEAN BST", pre=lambda g: lambda f: 10 ** (24 * g / 20) * W(f) / (W(f) + 2 * np.pi * 15), curves=[("clean", soft(3.9, 3.9, 6.0), (-7, 7))], post=clean_post, ref=None)]
