#!/usr/bin/env python3
"""Renders every factory preset to stereo WAV files.   python3 demo.py out_dir [guitar.wav]
Without a recording it uses synthetic plucked chords.  A recording: 16-bit WAV, clean and dry."""
import os, sys, wave
from cllib import *
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
def save(name, l, r):
    with wave.open(f"{out}/{name}.wav", "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(48000); w.writeframes((np.clip(np.stack([l, r], 1), -1, 1) * 32767).astype("<i2").tobytes())
if len(sys.argv) > 2:
    with wave.open(sys.argv[2]) as w:
        assert w.getsampwidth() == 2, "16-bit WAV please"
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, w.getnchannels())[:, 0] / 32768.0; sr = w.getframerate()
    x = np.interp(np.arange(int(len(x) * FS / sr)) * sr / FS, np.arange(len(x)), x); x *= 0.3 / np.abs(x).max()
else: x = chord(6.0, 1.5)
x = np.r_[x, np.zeros(int(3 * FS))]; parts = [(0.505 * x, 0.505 * x)]; save("0 dry", *(3 * p for p in parts[0])); lib.t_init()
for i in range(lib.t_presets()):
    lib.t_load(i); run(np.zeros(int(2 * FS))); l, r = run(x); parts.append((l, r)); save(f"{i + 1} {lib.t_preset(i).decode().lower()}", 3 * l, 3 * r)
save("all presets, dry first", *(3 * np.concatenate([p[k] for p in parts]) for k in (0, 1)))
print("wrote", len(parts) + 1, "files to", out)
