#!/usr/bin/env python3
"""Render audio through the Chorus Factory models, exactly as the pedal computes it.

  python3 demo.py out_dir               built-in plucked chord: dry, then every unit
  python3 demo.py out_dir guitar.wav    your own recording (first channel; 48 kHz is best)

Writes one stereo WAV per unit and mode, plus all_units.wav with the default modes in a row.
"""
import os, sys, wave
import numpy as np
import cflib as cf
FS = 48000

def pluck(f, n, rng, bright=0.5):
    """Karplus-Strong string"""
    N = FS / f; L = int(N - 0.5); a = N - 0.5 - L; c = (1 - a) / (1 + a)
    b = rng.uniform(-1, 1, L); b = bright * b + (1 - bright) * np.roll(b, 1); b -= b.mean()
    y = np.zeros(n); buf = list(b); x1 = y1 = p1 = 0.0
    for i in range(n):
        v = buf[i % L]; lp = 0.498 * (v + x1); x1 = v
        ap = c * lp + p1 - c * y1; p1 = lp; y1 = ap
        buf[i % L] = ap; y[i] = v
    return y

def riff():
    rng = np.random.default_rng(3); x = np.zeros(int(4.6 * FS))
    notes = [(0, 110.0), (.25, 164.81), (.5, 220.0), (.75, 277.18), (1.0, 329.63), (1.25, 440.0),
             (2.0, 146.83), (2.03, 220.0), (2.06, 293.66), (2.09, 369.99), (2.12, 440.0)]
    for t, f in notes:
        i = int(t * FS); x[i:] += pluck(f, len(x) - i, rng)
    x *= np.minimum(1, (len(x) - np.arange(len(x))) / (0.4 * FS))
    return 0.35 * x / np.abs(x).max()

def write(name, l, r):
    y = np.clip(np.stack([l, r], 1) / 0.505, -1, 1)          # undo the converter unity-gain factor
    with wave.open(name, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(FS); w.writeframes((y * 32767).astype("<i2").tobytes())

if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    out = sys.argv[1]; os.makedirs(out, exist_ok=True)
    if len(sys.argv) > 2:
        with wave.open(sys.argv[2]) as w:
            assert w.getsampwidth() == 2, "16-bit WAV please"
            x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, w.getnchannels())[:, 0] / 32768.0
    else: x = riff()
    allp = [(x * 0.505,) * 2]
    for u, m, nu, nm in cf.names():
        cf.open_(u, m); l, r = cf.run(x)
        write(f"{out}/{u+1:02d}_{nu}_{nm}.wav".replace(" ", "").replace(":", "-").replace("+", "p"), l, r)
        if m == 0: allp.append((l, r))
    write(f"{out}/all_units.wav", *(np.concatenate([a[i] for a in allp]) for i in (0, 1)))
    print(f"{len(cf.names())} files + all_units.wav ({len(x)/FS:.1f} s each: dry, then units 1-12) in {out}")
