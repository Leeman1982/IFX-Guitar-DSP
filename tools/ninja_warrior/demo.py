#!/usr/bin/env python3
"""Plays a synthesised guitar through every factory preset into one WAV file.
  python3 demo.py out.wav [seconds of tail, default 1.5]"""
import sys, wave
from scipy import signal
from uflib import *
RNG = np.random.default_rng(7)
def pluck(midi, sec, mute=0.0, hard=0.6, bend=0.0, vib=0.0):
    """One string: Karplus-Strong with a fractional loop, picked near the bridge, heard by a pickup.  mute: palm, 0..1"""
    f = 440 * 2 ** ((midi - 69) / 12); n = int(sec * FS); L = FS / f; N = int(L - 0.5); frac = L - 0.5 - N
    b = RNG.uniform(-1, 1, N); b = signal.lfilter([1 - 0.55 * (1 - hard)], [1, -0.55 * (1 - hard)], b); p = max(int(0.13 * N), 1); b = b - np.roll(b, p); b -= b.mean()
    g = 0.9985 ** (f / 110) * (1 - 0.09 * mute); a = np.zeros(N + 2); lp = 0.06 + 0.5 * mute        # loss and damping per round
    num = g * np.convolve([1 - frac, frac], [0.5, 0.5]); num = np.convolve(num, [1 - lp, lp]); den = np.zeros(N + len(num)); den[0] = 1; den[N:N + len(num)] = -num
    x = np.zeros(n); x[:min(N, n)] = b[:n]; y = signal.lfilter([1], den, x); k = max(int(0.22 * N), 1); y[k:] -= 0.9 * y[:-k].copy()
    if bend or vib:                                     # bend up to the note, then vibrato
        t = np.arange(n) / FS; r = 2 ** ((-bend * np.clip(1 - t / 0.16, 0, 1) + vib * 0.35 * np.sin(2 * np.pi * 5.4 * t) * np.clip((t - 0.35) * 3, 0, 1)) / 12); y = np.interp(np.cumsum(r) - r[0], np.arange(n), y)
    y *= np.minimum(1, np.arange(n)[::-1] / 300); sos = signal.butter(2, 4200, fs=FS, output="sos"); return signal.sosfilt(sos, y) / (np.abs(y[:4000]).max() + 1e-9)
def score(ev, sec):
    y = np.zeros(int(sec * FS))
    for t, notes, d, kw in ev:
        kw = dict(kw); v = kw.pop("v", 1.0)
        for j, m in enumerate(notes):
            s = pluck(m, d, **kw); at = int((t + 0.009 * j) * FS); k = min(len(s), len(y) - at); y[at:at + k] += v * s[:max(k, 0)]
    y = signal.sosfilt(signal.butter(2, 60, "high", fs=FS, output="sos"), y); return y / np.abs(y).max()
def strum(b): return score([(i * b, c, 2.2 * b, {}) for i, c in enumerate(((45, 52, 57, 61, 64), (50, 57, 62, 66), (52, 59, 64, 68, 71)))], 3.2 * b)
def arpeggio(b): return score([(i * b / 2, [m], 1.6, dict(v=0.9)) for i, m in enumerate((45, 57, 61, 64, 69, 64, 61, 57, 42, 54, 57, 61, 66, 61))], 7.5 * b)
def rock(b): return score([(t * b, c, d * b, dict(hard=0.9)) for t, c, d in ((0, (45, 52, 57), 1), (1, (50, 57, 62), .5), (1.5, (45, 52, 57), 1), (2.5, (48, 55, 60), .5), (3, (50, 57, 62), 1), (4, (45, 52, 57), 2))], 6 * b)
def metal(b):
    e = []
    for bar in range(2):
        for i in range(8): e.append(((bar * 4 + i / 2) * b, (40, 47), 0.5 * b, dict(mute=0.0 if i in (3, 6) else 0.9, hard=1.0, v=0.9))) if i not in (3, 6) else e.append(((bar * 4 + i / 2) * b, ((43, 50), (46, 53))[i == 6], 0.5 * b, dict(hard=1.0)))
    return score(e + [(8 * b, (40, 47, 52), 2.2 * b, dict(hard=1.0))], 10 * b)
def lead(b): return score([(t * b, [m], d * b, k) for t, m, d, k in ((0, 69, 1.5, dict(bend=2, vib=1)), (1.5, 72, .5, {}), (2, 71, .5, {}), (2.5, 69, .5, {}), (3, 67, 1, dict(bend=1)), (4, 64, 1, dict(vib=1)), (5, 76, 2.6, dict(bend=2, vib=1)))], 7.6 * b)
def funk(b): return score([(i * b / 4, (57, 61, 64, 67), (0.22 if i % 3 else 0.5) * b, dict(mute=(0.9 if i % 3 else 0.1), hard=1.0)) for i in range(16)], 4.5 * b)
def bass(b): return score([(i * b / 2, [m], 0.48 * b, dict(hard=0.5)) for i, m in enumerate((28, 28, 40, 28, 31, 33, 28, 35, 28, 28, 40, 38, 33, 31))], 7.2 * b)
def swell(b): y = score([(0, (45, 52, 59, 61, 64), 4, {}), (3 * b, (42, 54, 57, 64), 4, {})], 6 * b); return y
RIFF = {"GLASS 84": (arpeggio, .5), "LA SESSION": (arpeggio, .55), "CHIME AC": (arpeggio, .5), "TWEED EDGE": (strum, 1.3), "PLEXI ROCK": (rock, .6), "BRIT 800": (rock, .5), "RECTO METAL": (metal, .42),
        "5150 TIGHT": (metal, .36), "SINGING SLO": (lead, .6), "MUFF LEAD": (lead, .65), "VIBE FUZZ": (rock, .7), "FUNK SNAP": (funk, .6), "ROTARY SOUL": (strum, 1.5), "AMBIENT PAD": (swell, .9), "BASS SOLID": (bass, .6), "FLAT DI": (strum, 1.0)}
def riff(i): fn, b = RIFF[name("preset", i)]; return (0.3 if fn in (strum, swell, rock, metal) else 0.22) * fn(b)
if __name__ == "__main__":
    tail = float(sys.argv[2]) if len(sys.argv) > 2 else 1.5; out = []; at = 0.0; lib.t_init()
    for i in range(PRESETS):
        lib.t_load(i); run(np.zeros(9600)); x = np.r_[riff(i), np.zeros(int((tail + (2.5 if "PAD" in name("preset", i) else 0)) * FS))]; y = np.stack(run(x), 1); f = int(0.3 * FS); y[-f:] *= np.linspace(1, 0, f)[:, None]
        print(f"{int(at // 60)}:{at % 60:04.1f}  {name('preset', i):12} peak {np.abs(y).max():.2f}"); out.append(y); at += len(y) / FS
    y = np.concatenate(out); y *= 0.89 / np.abs(y).max()
    with wave.open(sys.argv[1] if len(sys.argv) > 1 else "ultimate_demo.wav", "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000); w.writeframes((np.clip(y, -1, 1) * 32767).astype("<i2").tobytes())
