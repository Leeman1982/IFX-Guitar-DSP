#!/usr/bin/env python3
"""Rough 4x12 / V30-style cabinet IR (minimum phase) for evaluation renders only.
It approximates a typical close-mic'd 4x12 magnitude curve; it is NOT a measured cab.
usage: make_test_cab.py out.wav [rate]"""
import sys, numpy as np
from scipy.io import wavfile
rate = int(sys.argv[2]) if len(sys.argv) > 2 else 48000
N = 4096
f = np.fft.rfftfreq(N, 1 / rate)
pts = [(10, -40), (50, -18), (70, -6), (100, 2), (130, 1), (200, -1), (400, -3), (700, -2), (1000, -1),
       (1500, 0), (2000, 2), (2700, 4), (3300, 1), (4000, -2), (4800, -8), (5500, -16), (6500, -26),
       (8000, -36), (12000, -48), (24000, -60), (100000, -60)]
fx, gx = zip(*pts)
mag = 10 ** (np.interp(np.log10(np.maximum(f, 1)), np.log10(fx), gx) / 20)
# minimum phase via real cepstrum
logm = np.log(np.maximum(mag, 1e-6))
full = np.concatenate([logm, logm[-2:0:-1]])
cep = np.fft.ifft(full).real
w = np.zeros(len(full)); w[0] = 1; w[1:len(full)//2] = 2; w[len(full)//2] = 1
h = np.fft.ifft(np.exp(np.fft.fft(cep * w))).real[:2048]
h *= np.hanning(4096)[2048:]
h /= np.sqrt(np.sum(h ** 2)) * 1.0
wavfile.write(sys.argv[1], rate, h.astype(np.float32))
print("wrote", sys.argv[1])
