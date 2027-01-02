#!/usr/bin/env python3
"""Plays synthesised plucked riffs through the amps and drives into one WAV file.   python3 demo.py out.wav"""
import sys, wave
from flib import *
RNG = np.random.default_rng(7)
def notes(ev, sec):
    y = np.zeros(int(sec * FS) + 5 * 48000)
    for t, fs, d in ev:
        for j, f in enumerate(fs):
            v = pluck(f, d, RNG); v[-480:] *= np.linspace(1, 0, 480); i = int((t + .012 * j) * FS); y[i:i + len(v)] += v
    y = pickup(y[:int(sec * FS)]); return y / np.abs(y).max()
E2, A2, D3, G3, B3, E4 = 82.41, 110., 146.83, 196., 246.94, 329.63
CLEAN = .25 * notes([(.28 * i, [f], 1.4) for i, f in enumerate((A2, A2 * 1.5, A2 * 2, 277.18, E4, 277.18, A2 * 2, E4))] + [(2.3, CHORDS[1], 2.2)], 4.5)
ROCK = .3 * notes([(t, [f, f * 1.5, f * 2], d) for t, f, d in ((0, A2, .45), (.5, A2, .2), (.75, D3, .45), (1.25, A2, .45), (1.75, 130.81, .2), (2, D3, .45), (2.5, E2, 1.6))], 4.2)
LEAD = .3 * notes([(t, [f], d) for t, f, d in ((0, 440, .5), (.45, 523.25, .4), (.8, 493.88, .3), (1.05, 440, .3), (1.3, 392, .6), (1.8, 440, 2.0))], 3.8)
#        title, riff, drive (type, gain, tone), amp, gain, cabinet
SCENES = [("CLEAN", CLEAN, None, 1, .35, 4), ("TWEED", CLEAN, None, 0, .6, 5), ("CHIME", CLEAN, None, 2, .45, 3), ("5E3", ROCK, None, 9, .7, 6), ("JTM45", ROCK, None, 10, .8, 1), ("HIWATT", ROCK, None, 11, .7, 2), ("PLEXI", ROCK, None, 3, .8, 1),
          ("JCM800", ROCK, None, 4, .65, 2), ("RECTIFIER", ROCK, None, 6, .6, 0), ("5150, TS808 IN FRONT", ROCK, (0, .2, .6), 7, .5, 0), ("SLO LEAD", LEAD, None, 5, .6, 0), ("MARK LEAD", LEAD, None, 8, .6, 7),
          ("TREBLE BOOSTER > AC30", ROCK, (6, .5, .5), 2, .6, 3), ("FUZZ FACE > PLEXI", LEAD, (5, .6, 1.), 3, .45, 1), ("BIG MUFF > HIWATT", LEAD, (4, .6, .5), 11, .35, 2), ("RAT > TWIN", ROCK, (2, .45, .4), 1, .3, 4), ("KLON > TWEED", CLEAN, (1, .45, .5), 0, .5, 5), ("DS-1 > TWIN", ROCK, (3, .5, .4), 1, .3, 4)]
if __name__ == "__main__":
    out = []; t = 0
    for title, riff, d, a, g, c in SCENES:
        fresh(); gate(1, -65, .5); amp(1, a, gain=g); cab(1, c, 70, 9000)
        if d: drive(1, *d)
        settle(15); y = run(15, np.r_[riff, np.zeros(int(.5 * FS))]); print(f"{t:6.1f} s  {title:24} peak {np.abs(y).max():.2f}  {loud(y) - loud(riff):+.1f} dB"); t += len(y) / FS; out.append(y)
    y = np.concatenate(out); assert np.abs(y).max() < 1
    with wave.open(sys.argv[1], "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000); w.writeframes((y * 32767).astype("<i2").tobytes())
