"""Drives against the component-level reference: response and harmonics."""
from flib import *; import reflib as R, drives as D
def compare(i, g, t, levels=(.03, .1, .3)):
    m = D.DRIVES[i]["ref"]; f = np.array([80, 160, 320, 640, 1250, 2500, 5000., 9000]); rt, t = (1., {7: 1., 8: .5}[m]) if m in (7, 8) else (t, t); q = {5: 3e-5, 3: 5e-5}.get(m, 1e-4); H = D.measured(m, g, rt, f)
    G = []
    fresh(); drive(1, i, g, t, .5); settle(DRIVE)
    for fr in f: n = 12000; kk = round(fr * n / FS); x = q * np.sin(2 * np.pi * kk * np.arange(3 * n) / n); y = run(DRIVE, x); w = min(n, len(y)); G.append(abs(np.sum(y[-n:] * np.exp(-2j * np.pi * kk * np.arange(n) / n))) * 2 / n / q)
    r = db(np.array(G)) - db(H); off = r.mean(); out = []
    for a in levels:
        n = 24000; kk = 110; x = a * np.sin(2 * np.pi * kk * np.arange(4 * n) / n); h = np.arange(1, 9) * kk
        fresh(); drive(1, i, g, t, .5); settle(DRIVE); y = np.abs(np.fft.rfft(run(DRIVE, x)[-n:]))[h]; R.select(m, g, rt); z = np.abs(np.fft.rfft(R.run(x)[-n:]))[h]
        out.append((db(y[0] / z[0]) - off, db(y[1:] / y[0]), db(z[1:] / z[0])))
    return r - off, out
if __name__ == "__main__":
    for i in range(7):
        for g, t in ((.25, .5), (.5, .5), (.9, .5)):
            r, o = compare(i, g, t); print(f"{DRIVES[i]:10} {g} {t} resp", np.round(r, 1))
            for l, a, b in o: print("      lvl %5.1f"%l, np.round(a).astype(int), np.round(b).astype(int), "rms (audible, > -50 dB) %.1f" % np.sqrt(np.mean((np.maximum(a, -50) - np.maximum(b, -50)) ** 2)))
