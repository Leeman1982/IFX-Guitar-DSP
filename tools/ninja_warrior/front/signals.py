"""Test signals and measures shared by the scripts here."""
import numpy as np
from scipy import signal as sg
FS = 47991.07
db = lambda x: 20 * np.log10(np.abs(x) + 1e-12)
rms = lambda x: 20 * np.log10(np.sqrt(np.mean(np.square(x))) + 1e-12)
def sine(f, a, sec, fs=FS): return a * np.sin(2 * np.pi * f * np.arange(int(sec * fs)) / fs)
def pluck(f, sec, rng, bright=0.55, t60=5.0, fs=FS):
    """One string: Karplus-Strong loop in the frequency domain of a comb filter (exact pitch), picked at 1/8."""
    n = int(sec * fs); t = np.arange(n) / fs; y = np.zeros(n); k = np.arange(1, int(9000 / f) + 1)
    B = 4e-5 * (f / 110.0)                                     # stiffness
    fk = f * k * np.sqrt(1 + B * k * k); amp = np.sin(np.pi * k / 8) / k ** 1.3 * np.exp(-k * f / (9000 * bright))
    tau = t60 / 6.9 / (1 + (fk / 1800) ** 1.1) * (110 / f) ** 0.35; ph = rng.uniform(-0.3, 0.3, len(k))
    for a, fq, ta, p in zip(amp, fk, tau, ph):
        if fq < 10000: y += a * np.exp(-t / ta) * np.sin(2 * np.pi * fq * t + p)
    return y * (1 - np.exp(-t / 0.0008))
def pickup(x, pos=0.18, f0=82.4, fs=FS):
    """single coil: its own position comb is left to the plucks, resonance at 3.5 kHz, Q 2"""
    w = 2 * np.pi * 3500; b, a = sg.bilinear([w * w], [1, w / 2.0, w * w], fs); hp = sg.butter(1, 60, "high", fs=fs)
    return sg.lfilter(*hp, sg.lfilter(b, a, x))
CHORDS = [(82.41, 123.47, 164.81, 207.65, 246.94, 329.63), (110.0, 164.81, 220.0, 277.18, 329.63), (146.83, 220.0, 293.66, 369.99), (98.0, 123.47, 146.83, 196.0, 246.94, 392.0)]
def guitar(sec=4.0, peak=0.25, gap=1.0, seed=1):
    """strummed open chords with a few single notes, as a clean strat gives them"""
    rng = np.random.default_rng(seed); n = int(sec * FS); y = np.zeros(n + int(4 * FS))
    for c in range(int(np.ceil(sec / gap))):
        at = int(c * gap * FS)
        for s, f in enumerate(CHORDS[c % 4]):
            o = pluck(f, min(gap * 1.5, 3.0), rng); i = at + int(0.011 * s * FS); y[i:i + len(o)] += o * rng.uniform(0.7, 1.0)
        for j in range(2):
            f = CHORDS[c % 4][-1] * 2 ** (rng.integers(0, 8) / 12); i = at + int((0.5 + 0.25 * j) * gap * FS); o = pluck(f, gap * 0.6, rng); y[i:i + len(o)] += 1.3 * o
    y = pickup(y[:n]); return peak * y / np.abs(y).max()
def kweight(x):
    """BS.1770 weighting (48 kHz coefficients)"""
    x = sg.lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585], x)
    return sg.lfilter([1, -2, 1], [1, -1.99004745483398, 0.99007225036621], x)
def loud(x):
    """gated loudness, dB"""
    p = kweight(x) ** 2; n = int(0.4 * FS); b = np.array([p[i:i + n].mean() for i in range(0, max(1, len(p) - n), n // 4)]) + 1e-14
    b = b[b > 1e-7] if (b > 1e-7).any() else b; b = b[b > 0.1 * b.mean()]; return 10 * np.log10(b.mean()) - 0.691
def aliases(run, f, a, n=1 << 16, f0=40.0, f1=16000.0):
    """strongest product that is no harmonic, 40 Hz to 16 kHz, dB below the strongest harmonic; also the sum of all such products"""
    k = int(round(f * n / FS)) | 1; x = a * np.sin(2 * np.pi * k * np.arange(n + 24000) / n); y = run(x)[-n:]; S = np.abs(np.fft.rfft(y)) ** 2; h = np.arange(1, n // 2 // k + 1) * k
    top = S[h].max(); S[:int(f0 * n / FS)] = 0; S[int(f1 * n / FS):] = 0; S[h] = 0; return 10 * np.log10(S.max() / top + 1e-16), 10 * np.log10(S.sum() / top + 1e-16)
