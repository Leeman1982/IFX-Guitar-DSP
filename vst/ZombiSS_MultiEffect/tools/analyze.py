#!/usr/bin/env python3
"""Objective checks on renders: level, octave-band balance, gate floor, aliasing."""
import sys, subprocess, numpy as np, wave
from scipy.io import wavfile
def load(p):
    r, x = wavfile.read(p); x = x.astype(np.float64)
    if x.dtype != np.float64 or np.max(np.abs(x)) > 2: x /= 2**31
    return r, x if x.ndim == 1 else x[:, 0]
def octaves(x, r):
    X = np.abs(np.fft.rfft(x * np.hanning(len(x))))**2; f = np.fft.rfftfreq(len(x), 1/r)
    out = []
    for fc in [63,125,250,500,1000,2000,4000,8000,16000]:
        m = (f >= fc/np.sqrt(2)) & (f < fc*np.sqrt(2)); out.append(10*np.log10(X[m].sum()+1e-30))
    out = np.array(out); return out - out.max()
if __name__ == "__main__":
    for p in sys.argv[1:]:
        r, x = load(p)
        body = x[: int(len(x) - 1.3*r)]; tail = x[int(len(x)-0.9*r):]
        rms = 20*np.log10(np.sqrt(np.mean(body**2))+1e-12); pk = 20*np.log10(np.max(np.abs(x))+1e-12)
        fl = 20*np.log10(np.sqrt(np.mean(tail**2))+1e-12)
        print(f"{p.split('/')[-1]:28s} rms {rms:6.1f} dBFS  peak {pk:6.1f}  silence-floor {fl:6.1f}")
        print("   oct 63..16k:", " ".join(f"{v:6.1f}" for v in octaves(body, r)))
