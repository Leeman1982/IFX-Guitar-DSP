#!/usr/bin/env python3
"""Synthesise a test guitar DI (extended Karplus-Strong, bridge humbucker-ish).

Not a substitute for a real DI recording: it is a repeatable test signal with
palm-muted chugs, power chords, a single-note run and silence for the gate.
usage: make_di.py out.wav [rate]
"""
import sys, wave, struct
import numpy as np

rate = int(sys.argv[2]) if len(sys.argv) > 2 else 48000
rng = np.random.default_rng(7)

def string(freq, dur, mute=False, vel=1.0):
    n = int(dur * rate)
    N = rate / freq
    L = int(N)
    frac = N - L
    # pluck: filtered noise burst, pick position comb (bridge pickup, pick near bridge)
    exc = rng.uniform(-1, 1, L)
    exc = np.convolve(exc, [0.5, 0.5], 'same')
    p = max(1, int(L * 0.13))
    exc = exc - np.roll(exc, p)
    buf = np.zeros(n + L + 2)
    buf[:L] = exc * vel
    damp = 0.40 if mute else 0.4985
    decay = 0.985 if mute else 0.9996
    # allpass fractional tuning
    a = (1 - frac) / (1 + frac)
    prev_in = 0.0; prev_out = 0.0
    out = np.zeros(n)
    for i in range(n):
        x = buf[i]
        y = decay * (damp * x + (1 - damp) * buf[i + 1]) if True else 0
        ap = a * y + prev_in - a * prev_out
        prev_in, prev_out = y, ap
        buf[i + L] += ap
        out[i] = x
    # pickup: slight resonance ~3.5 kHz, lowpass beyond
    return out

def note(midi): return 440.0 * 2 ** ((midi - 69) / 12)

def chord(roots, dur, mute=False, vel=1.0, strum=0.006):
    n = int(dur * rate); out = np.zeros(n)
    for k, m in enumerate(roots):
        off = int(k * strum * rate)
        s = string(note(m), dur - k * strum, mute, vel * (0.9 + 0.2 * rng.random()))
        out[off:off + len(s)] += s[:n - off]
    return out

E2, A2, D3, G2, F2, Bb2 = 40, 45, 50, 43, 41, 46
bpm = 190; s16 = 60 / bpm / 4
parts = []
# 1) palm-muted 16th chugs on low E with accents (power chord E5)
for bar in range(2):
    for i in range(16):
        if i in (6, 14):
            parts.append(chord([E2 + 3, E2 + 10], s16 * 2 if False else s16, mute=False, vel=1.0))
        else:
            parts.append(chord([E2, E2 + 7], s16, mute=True, vel=0.85 if i % 4 else 1.0))
# 2) open power chords ringing
for r in (E2, G2 + 0, A2, F2):
    parts.append(chord([r, r + 7, r + 12], s16 * 8, vel=1.0))
# 3) single-note run
for m in [52, 55, 57, 58, 57, 55, 52, 50, 52, 55, 57, 59, 60, 59, 57, 55]:
    parts.append(chord([m], s16, vel=0.9))
parts.append(chord([64, 71], s16 * 10, vel=1.0))
# 4) silence (gate / noise test)
parts.append(np.zeros(int(1.2 * rate)))
x = np.concatenate(parts)
# humbucker voicing: resonant lowpass ~3.2 kHz, plus a little hum + hiss as a real DI has
from scipy.signal import butter, lfilter, iirpeak
# Shape toward a typical bridge-humbucker DI balance: energy peaks 100-250 Hz,
# ~ -6 dB/oct above ~500 Hz, pickup resonance bump near 3 kHz, gone by 8 kHz.
b, a = butter(1, 650 / (rate / 2)); x = lfilter(b, a, x)
b, a = iirpeak(3000 / (rate / 2), 1.6); x = x + 1.2 * lfilter(b, a, x)
b, a = butter(2, 6000 / (rate / 2)); x = lfilter(b, a, x)
b, a = butter(1, 60 / (rate / 2), 'high'); x = lfilter(b, a, x)
t = np.arange(len(x)) / rate
x = x / np.max(np.abs(x)) * 10 ** (-9 / 20)                      # peaks at -9 dBFS
x += 10 ** (-72 / 20) * rng.standard_normal(len(x))               # pickup/interface hiss
x += 10 ** (-70 / 20) * (np.sin(2 * np.pi * 50 * t) + 0.5 * np.sin(2 * np.pi * 150 * t))
with wave.open(sys.argv[1], 'wb') as w:
    w.setnchannels(1); w.setsampwidth(3); w.setframerate(rate)
    pcm = np.clip(np.round(x * 8388607), -8388608, 8388607).astype(np.int32)
    w.writeframes(b''.join(struct.pack('<i', int(v))[:3] for v in pcm))
print(f"wrote {sys.argv[1]}: {len(x)/rate:.1f}s @ {rate} Hz")
