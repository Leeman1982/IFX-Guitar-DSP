#!/usr/bin/env python3
"""Objective DSP checks. usage: dsp_tests.py <render-binary> <workdir>"""
import sys, os, subprocess, time, numpy as np
from scipy.io import wavfile
R, W = sys.argv[1], sys.argv[2]
OFF = ["Gate On=0", "Screamer On=0", "Amp On=0", "EQ On=0", "Chorus On=0", "Delay On=0"]
def run(x, rate, *args):
    i, o = os.path.join(W, "t_in.wav"), os.path.join(W, "t_out.wav")
    wavfile.write(i, rate, x.astype(np.float32))
    t = time.perf_counter(); subprocess.run([R, i, o, *args], check=True); dt = time.perf_counter() - t
    return wavfile.read(o)[1].astype(np.float64), dt
def inharmonic(y, f, rate):
    y = y[len(y)//2:]; from scipy.signal.windows import blackmanharris
    X = np.abs(np.fft.rfft(y*blackmanharris(len(y))))**2; fr = np.fft.rfftfreq(len(y), 1/rate)
    keep = fr < 20
    for k in range(1, 400):
        if k*f > rate/2: break
        keep |= np.abs(fr - k*f) < 12
    band = fr < 20000
    return 10*np.log10(X[band & ~keep].sum() / X[band].sum())
fails = 0
def check(name, ok, detail):
    global fails; fails += 0 if ok else 1
    print(f"[{'PASS' if ok else 'FAIL'}] {name}: {detail}")

# 1. aliasing, amp at full gain and default, 44.1 & 48 kHz
for rate in (44100, 48000):
    # realistic: fundamentals up to ~1.3 kHz at hot-pickup level, upper partials at lower level
    for gain, limit in ((6.5, -80), (10, -48)):
        worst = -999
        for f, a in ((110, 0.4), (330, 0.4), (997, 0.3), (1319, 0.3), (2503, 0.05), (4001, 0.03)):
            t = np.arange(rate) / rate
            y, _ = run(a*np.sin(2*np.pi*f*t), rate, "Gate On=0", f"Amp Gain={gain}")
            worst = max(worst, inharmonic(y, f, rate))
        check(f"aliasing {rate} Hz gain {gain}", worst < limit, f"worst inharmonic energy {worst:.1f} dB (v1 firmware: -32..-51, -0.4 dB at 6 kHz)")
    t = np.arange(rate) / rate
    y, _ = run(0.3*np.sin(2*np.pi*6007*t), rate, "Gate On=0", "Amp Gain=10")
    print(f"[INFO] abuse case 6 kHz 0.3 V, gain 10 @ {rate}: {inharmonic(y, 6007, rate):.1f} dB")

# 2. latency: onset of a band-limited click, everything off vs full rig (pure delay only)
for rate in (44100, 48000, 96000, 192000):
    x = np.zeros(rate // 4); x[1000] = 0.5
    for label, args in (("all off", OFF), ("screamer+amp clean", ["Gate On=0", "Amp Gain=0", "Screamer Drive=0"])):
        y, _ = run(x, rate, *args)
        onset = np.argmax(np.abs(y) > 0.1 * np.max(np.abs(y))) - 1000
        check(f"latency {rate} {label}", onset <= 8, f"onset {onset} samples = {onset/rate*1000:.3f} ms")

# 3. gate: silence floor after notes with DI noise at -70 dBFS
rate = 48000; rng = np.random.default_rng(1); t = np.arange(3*rate)/rate
x = 10**(-70/20)*rng.standard_normal(len(t)); x[:rate] += 0.25*np.sin(2*np.pi*110*t[:rate])*np.exp(-t[:rate]*3)
y, _ = run(x, rate)
fl = 20*np.log10(np.sqrt(np.mean(y[2*rate:]**2))+1e-12)
yo, _ = run(x, rate, "Gate On=0"); flo = 20*np.log10(np.sqrt(np.mean(yo[2*rate:]**2))+1e-12)
check("gate floor", fl < -90, f"gate on {fl:.1f} dBFS, gate off {flo:.1f} dBFS")

# 4. bypass is bit-transparent at steady state
x = 0.2*rng.standard_normal(rate); y, _ = run(x, rate, "Bypass=1")
# dry path is delayed by the reported latency (5 samples at 48k) so bypass stays sample-aligned
L = 5; d = np.max(np.abs(y[L+4800:] - x[4800:-L].astype(np.float32)))
check("bypass", d < 1e-5, f"max diff vs input delayed {L} smp: {d:.2e}")

# 5. CPU (everything on) at 48k and 44.1k
for rate in (44100, 48000, 96000):
    x = 0.2*rng.standard_normal(rate*20)
    _, dt = run(x, rate, "EQ On=1", "Chorus On=1", "Delay On=1")
    check(f"cpu {rate}", dt < (2.0 if rate < 90000 else 3.0), f"{dt/20*100:.2f}% of one core (incl. file I/O)")

# 6. stability: hot input, all on, max settings, no NaN / runaway
x = 1.0*np.sign(rng.standard_normal(rate*5))
y, _ = run(x, 48000, "EQ On=1", "Chorus On=1", "Delay On=1", "Delay Feedback=10", "Amp Gain=10",
           "Screamer Drive=10", "Screamer Level=10", "Amp Bass=10", "Amp Presence=10", "Input Trim=12", "Output Level=12")
check("stability", np.all(np.isfinite(y)) and np.max(np.abs(y)) < 40, f"peak {np.max(np.abs(y)):.2f}")
# Screamer clip modes: TS must stay symmetric (no even harmonics); SD must add them
# (SD-1 captures measure H2 -18..-36 dBc) and roll off the top above ~5 kHz.
rate = 48000; t = np.arange(rate) / rate
def harm(y, f):
    seg = y[rate//2:]; X = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))); fr = np.fft.rfftfreq(len(seg), 1/rate)
    a = [X[np.abs(fr - k*f) < 3].max() for k in (1, 2, 3)]
    return 20*np.log10(a[1]/a[0] + 1e-15), 20*np.log10(a[2]/a[0] + 1e-15)
ts_args = ["Gate On=0", "Amp On=0", "EQ On=0", "Screamer On=1", "Screamer Drive=6", "Screamer Tone=5"]
yt, _ = run(0.1*np.sin(2*np.pi*220*t), rate, *ts_args, "Screamer Clip=0")
ys, _ = run(0.1*np.sin(2*np.pi*220*t), rate, *ts_args, "Screamer Clip=1")
h2t, _ = harm(yt, 220); h2s, h3s = harm(ys, 220)
check("screamer TS symmetric", h2t < -90, f"H2 {h2t:.1f} dBc")
check("screamer SD asymmetric", -40 < h2s < -10, f"H2 {h2s:.1f} dBc, H3 {h3s:.1f} dBc")
noise = np.random.default_rng(3).standard_normal(2*rate) * 0.003
def hf_ratio(y):
    F = np.abs(np.fft.rfft(y[rate//2:]))**2; fr = np.fft.rfftfreq(len(y) - rate//2, 1/rate)
    return 10*np.log10(F[(fr > 8000) & (fr < 16000)].sum() / F[(fr > 500) & (fr < 2000)].sum())
d = hf_ratio(run(noise, rate, *ts_args, "Screamer Clip=1")[0]) - hf_ratio(run(noise, rate, *ts_args, "Screamer Clip=0")[0])
check("screamer SD roll-off", -20 < d < -4, f"8-16 kHz vs 0.5-2 kHz, SD minus TS: {d:.1f} dB")

print("FAILURES:", fails); sys.exit(1 if fails else 0)
