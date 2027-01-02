"""Tubes, networks and filter fits for design.py and test.py.  Volts, amperes, ohms, farads.
Triode and pentode curves: N. Koren, "Improved vacuum tube models for SPICE simulations" [PUB]; grid current
smoothing is an estimate [EST]."""
import numpy as np
from scipy.optimize import least_squares
FS = 47991.07
#          MU    EX    KG1   KP   KVB
TRIODE = {"12AX7": (100, 1.4, 1060, 600, 300),        # [PUB] Koren
          "12AY7": (44, 1.234, 1400, 300, 300),       # [EST] set for mu 44, about 3 mA at 250 V, -4 V
          "12AT7": (60, 1.35, 460, 300, 300)}         # [PUB] Koren
#          MU    EX    KG1   KP    KVB
PENTODE = {"6L6": (8.7, 1.35, 1460, 48, 12),          # [PUB] Koren
           "EL34": (11, 1.35, 650, 60, 24),           # [PUB]
           "EL84": (21.29, 1.24, 401.7, 111.04, 17.9),# [EST] from memory
           "6V6": (10.7, 1.31, 1672, 41.16, 12.7)}    # [EST] from memory
def softplus(x): return np.logaddexp(0, x)
def ip(t, vg, vp):
    mu, ex, kg, kp, kvb = TRIODE[t]; vp = np.maximum(vp, 0); e = vp / kp * softplus(kp * (1 / mu + vg / np.sqrt(kvb + vp * vp))); return 2 * e ** ex / kg
def ig(vgk): return 0.1 * softplus(vgk / 0.1) / 2000.0   # Koren's 2 k grid resistor with a soft knee
def ipent(t, vg, vp, vs):
    mu, ex, kg, kp, kvb = PENTODE[t]; e = vs / kp * softplus(kp * (1 / mu + vg / vs)); return 2 * e ** ex / kg * np.arctan(np.maximum(vp, 0) / kvb)
def bisect(f, lo, hi, n=52):
    """root of a falling function"""
    lo = np.array(lo, float); hi = np.array(hi, float)
    for _ in range(n): m = 0.5 * (lo + hi); up = f(m) > 0; lo = np.where(up, m, lo); hi = np.where(up, hi, m)
    return 0.5 * (lo + hi)
def cathode_follower(B, Rk, t="12AX7"):
    """vk and grid current over the grid voltage"""
    vg = np.linspace(0, B, 2001); vk = bisect(lambda k: ip(t, vg - k, B - k) + ig(vg - k) - k / Rk, 0 * vg, 0 * vg + B); return vg, vk, ig(vg - vk)
def stage(B, Ra, Rk, t="12AX7", bypassed=True, Rs=68e3, cf=None, ra_to=None):
    """common-cathode stage.  Returns f(x) -> output volts relative to idle (x: open-circuit grid volts) and its data.
    cf: cathode resistor of a directly coupled follower"""
    F = cathode_follower(B, cf) if cf else None
    def plate(vgk):
        load = (lambda v: (B - v) / Ra - ip(t, vgk, v) - np.interp(v, F[0], F[2])) if cf else (lambda v: (B - v) / Ra - ip(t, vgk, v))
        return bisect(load, 0 * vgk, 0 * vgk + B)
    def solve(x, vk0):
        x = np.asarray(x, float)
        def g(vgk):
            vg = x - Rs * ig(vgk); i = ip(t, vgk, plate(vgk)) + ig(vgk); return vg - vgk - (vk0 if vk0 is not None else Rk * i)
        v = bisect(g, 0 * x - 400, 0 * x + 400); return v, plate(v)
    v0, p0 = solve(np.zeros(1), None); vk0 = -float(v0[0]); p0 = float(p0[0])
    out = lambda p: np.interp(p, F[0], F[1]) if cf else p
    def f(x): return out(solve(x, vk0 if bypassed else None)[1]) - out(p0)
    h = 1e-3; rp = 2 * h / (ip(t, -vk0, p0 + h) - ip(t, -vk0, p0 - h)); gm = (ip(t, -vk0 + h, p0) - ip(t, -vk0 - h, p0)) / (2 * h)
    full = f
    A = float((f(np.array([h])) - f(np.array([-h])))[0] / (2 * h)); mu = gm * rp
    z = Ra * (rp + (0 if bypassed else (mu + 1) * Rk)) / (Ra + rp + (0 if bypassed else (mu + 1) * Rk))
    if cf: z = 1 / (1 / cf + 1 / 620.0)                                             # follower, ampbooks: 615 ohm [PUB]
    return f, dict(vk=vk0, vp=p0, A=A, Zout=z, gmk=(mu + 1) / (Ra + rp), Ap=abs(A))
def power(tube, n, B, Raa, mA, pi, T, sag_note=None):
    """phase inverter + push-pull pentodes + resistive load, feedback loop (loop gain T) closed.  Returns f(x)->plate volts."""
    b = bisect(lambda u: ipent(tube, -u, B, B) - mA * 1e-3, 0.0, 120.0)
    def grid(v): return bisect(lambda g: v - b - g - 47e3 * ig(g), 0 * v - 400, 0 * v + 200)
    def push(a1, a2):
        g1, g2 = grid(a1), grid(a2); k = n / 2
        return bisect(lambda u: k * (ipent(tube, g1, B - u, B) - ipent(tube, g2, B + u, B)) * Raa / 4 - u, 0 * a1 - 1.5 * B, 0 * a1 + 1.5 * B)
    if pi[0] == "ltp":
        _, t, Bp, R1, R2, Rk, tail = pi
        pl = lambda vgk, vk, R: bisect(lambda v: (Bp - vk - v) / R - ip(t, vgk, v), 0 * vgk, 0 * vgk + Bp)
        cur = lambda vgk, vk, R: ip(t, vgk, pl(vgk, vk, R))
        vk0 = bisect(lambda k: sum(cur(-k * Rk / (Rk + tail), k, R) for R in (R1, R2)) - k / (Rk + tail), 0.0, Bp); vg0 = vk0 * tail / (Rk + tail)
        def split(x):
            xg = lambda k: bisect(lambda g: x - g - 47e3 * ig(vg0 + g - k), 0 * x - 600, 0 * x + 400)
            k = bisect(lambda k: cur(vg0 + xg(k) - k, k, R1) + cur(vg0 - k, k, R2) - k / (Rk + tail), 0 * x, 0 * x + Bp)
            return -R1 * (cur(vg0 + xg(k) - k, k, R1) - cur(vg0 - vk0 + 0 * x, vk0, R1)) * 0.69, -R2 * (cur(vg0 - k, k, R2) - cur(vg0 - vk0 + 0 * x, vk0, R2)) * 0.69   # 220k grid leaks load the plates
    else:                                                                           # cathodyne: +-0.9, limited by its supply
        lim = pi[1]; split = lambda x: (-lim * np.tanh(0.9 * x / lim), lim * np.tanh(0.9 * x / lim))
    e = np.r_[-np.geomspace(300, 1e-3, 260), 0, np.geomspace(1e-3, 300, 260)]; y = push(*split(e)); y -= y[260]; A = (y[261] - y[259]) / (e[261] - e[259]); beta = T / A
    xx = e + beta * y; return (lambda x: np.interp(x, xx, y)), dict(A=A / (1 + T), bias=float(b), vmax=float(np.abs(y).max()))

CELLS = 128
def table(f, lo, hi, straight=False):
    """cells {A, B, C} over about lo..hi with the idle point on a cell edge.  Outside: flat, or (upper end) straight on"""
    sc = (CELLS - 4) / (hi - lo); of = int(round(-lo * sc)) + 2; k = np.arange(CELLS + 1); x = (k - of) / sc
    y = f(x); y = y - y[of]; y[0] = y[1]; y[-1] = y[-1] if straight else y[-2]; d = np.diff(y) / 2; F = np.r_[0, np.cumsum(y[:-1] + d)]; F -= F[of]
    k = k[:-1] - of; y = y[:-1]; return np.stack([F[:-1] - y * k + d * k * k, y - 2 * d * k, d], 1), sc, of
def span(f, far=400.0, tol=0.004):
    """input range in which the curve still moves"""
    x = np.r_[-np.geomspace(far, 1e-2, 400), 0, np.geomspace(1e-2, far, 400)]; y = f(x); r = y.max() - y.min(); s = np.gradient(y, x); big = np.abs(s) > tol * np.abs(s).max()
    near = np.abs(y - y[0]) > 0.004 * r; lo = x[np.argmax(near)]; near = np.abs(y - y[-1]) > 0.012 * r; hi = x[len(x) - 1 - np.argmax(near[::-1])]
    return lo * 1.05 - 0.05, hi * 1.05 + 0.05

# ---- networks ----------------------------------------------------------------
def mna(parts, s, src="in", out="out"):
    """H(s) = V(out)/V(src).  parts: (kind, node, node, value), node "0" is ground.  Nodal analysis."""
    nodes = sorted(({n for p in parts for n in p[1:3]} | {p[3][0] for p in parts if p[0] in "AG"} | {p[3][1] for p in parts if p[0] == "G"}) - {"0", src}); ix = {n: i for i, n in enumerate(nodes)}; s = np.atleast_1d(s); N = len(nodes)
    Y = np.zeros((len(s), N, N), complex); I = np.zeros((len(s), N, 1), complex)
    for k, a, b, v in parts:
        if k in "AG":                                          # G: current gm (Va - Vb) out of node o, v = (o, o2, gm); A: op-amp a = +, b = -, v = (output, gain bandwidth or 0)
            if k == "G": o, o2, y = v; y = np.full(len(s), y, complex)
            else: o, o2 = v[0], "0"; y = -np.full(len(s), 1e7, complex) if not v[1] else -2 * np.pi * v[1] / s; Y[:, ix[o], ix[o]] += 1.0
            for q, sg in ((a, 1), (b, -1)):
                for n, so in ((o, 1), (o2, -1)):
                    if n in ix:
                        if q in ix: Y[:, ix[n], ix[q]] += sg * so * y
                        elif q == src: I[:, ix[n], 0] -= sg * so * y
            continue
        y = s * v if k == "C" else np.full(len(s), 1 / max(v, 1e-1), complex)
        for p, q in ((a, b), (b, a)):
            if p in ix:
                Y[:, ix[p], ix[p]] += y
                if q in ix: Y[:, ix[p], ix[q]] -= y
                elif q == src: I[:, ix[p], 0] += y
    return np.linalg.solve(Y, I)[:, ix[out], 0]
W0 = 2 * np.pi * 1000.0
def rational(parts, out="out", src="in", order=3):
    """numerator and denominator (rising powers of s/W0) of a network with `order` capacitors, from determinants.
    Scaled by all resistances, so that both are polynomials in every pot position."""
    nodes = sorted({n for p in parts for n in p[1:3]} - {"0", src}); ix = {n: i for i, n in enumerate(nodes)}; N = len(nodes); D, M = [], []
    pr = np.prod([v * 1e-5 for k_, _, _, v in parts if k_ == "R"])
    for s in np.exp(2j * np.pi * np.arange(8) / 8) * W0:
        Y = np.zeros((N, N), complex); I = np.zeros(N, complex)
        for k, a, b, v in parts:
            y = (s * v if k == "C" else 1 / v) * 1e5
            for p, q in ((a, b), (b, a)):
                if p in ix:
                    Y[ix[p], ix[p]] += y
                    if q in ix: Y[ix[p], ix[q]] -= y
                    elif q == src: I[ix[p]] += y
        D.append(pr * np.linalg.det(Y)); Y2 = Y.copy(); Y2[:, ix[out]] = I; M.append(pr * np.linalg.det(Y2))
    c = lambda v: (np.fft.fft(v) / 8).real[:order + 1]; return c(M), c(D)
STEP = 0.5
FGRID = np.geomspace(30, 15000, 90)
def response3(row, fs, f=FGRID): z = np.exp(-2j * np.pi * f / fs); return sum(c * z / (1 - a * z) for a, c in zip(row[:3], row[3:6])) + row[6]
def unit(row): return np.r_[row[:3], row[3:6] / (1 - row[:3]), row[6]]                          # the tables hold each pole's gain at DC: that interpolates well, zeros at DC stay exact
def ununit(row): return np.r_[row[:3], row[3:6] * (1 - row[:3]), row[6]]
def between(rows, h, pos, fs):
    """worst dB error halfway between the table positions, where the engine interpolates; silent ends left out"""
    e = [0.0]
    for j in range(1, len(pos) - 1):
        H = h(0.5 * (pos[j] + pos[j + 1]))(FGRID); G = response3(ununit(0.5 * (unit(rows[j]) + unit(rows[j + 1]))), fs); ok = np.abs(H) > 0.02 * np.abs(H).max(); d = 20 * np.log10(np.abs(G) / np.abs(H)); e.append(np.abs(d[ok]).max())
    return max(e)
def fit3(H, fs, start=(25.0, 600.0, 9000.0), f=FGRID):
    """three real poles in parallel plus a direct path, relative least squares.  Returns a[3], c[3], d, worst dB error"""
    z1 = np.exp(-2j * np.pi * f / fs); wt = 1 / (np.abs(H) + 0.03 * np.abs(H).max() + 1e-12)
    if np.abs(H).max() < 1e-9: return np.exp(-2 * np.pi * np.array(start) / fs), np.zeros(3), 0.0, 0.0, start
    def lin(q):                                                     # q: log of the lowest pole, steps to the others, and a delay of up to +-0.6 samples
        a = np.exp(-2 * np.pi * np.exp(np.cumsum(q[:3])) / fs); T = H * np.exp(2j * np.pi * f / fs * -q[3]); M = np.stack([z1 / (1 - v * z1) * (1 - v) for v in a] + [np.ones_like(z1)], 1) * wt[:, None]
        A = np.r_[M.real, M.imag]; b = np.r_[(T * wt).real, (T * wt).imag]; c, *_ = np.linalg.lstsq(A, b, rcond=1e-9); return a, c, A @ c - b
    # the steps keep the poles apart: near-equal poles need huge opposite residues, which cannot be interpolated
    lo, hi = np.r_[np.log(2.0), STEP, STEP, -0.6], np.r_[np.log(3000.0), 8, 8, 0.6]; l = np.log(np.minimum(start, fs * 0.45)); st = np.clip(np.r_[l[0], np.diff(l), 0.0], lo + 1e-6, hi - 1e-6)
    def cost(q): return np.r_[lin(q)[2], 0.1 * (q - st), 0.3 * max(0.0, q[:3].sum() - np.log(fs * 0.45))]
    r = least_squares(cost, st, bounds=(lo, hi)); a, c, _ = lin(r.x); G = sum(ci * (1 - v) * z1 / (1 - v * z1) for ci, v in zip(c, a)) + c[3]
    err = np.abs(20 * np.log10(np.abs(G) / np.abs(H)))[np.abs(H) > 0.02 * np.abs(H).max()].max(); return a, c[:3] * (1 - a), c[3], err, np.exp(np.cumsum(r.x[:3]))
