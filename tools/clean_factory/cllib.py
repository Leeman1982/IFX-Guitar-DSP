"""Builds the 80s Clean Factory for the PC and wraps it for numpy."""
import ctypes, os, subprocess, tempfile, atexit, shutil
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); W = HERE + "/../../firmware/STM32F405_WeAct"
SRC, CHO, ZOM = W + "/clean_factory", W + "/chorus_factory", W + "/../ZombiSS_MultiEffect"
ENGINE = [SRC + f"/{f}.c" for f in ("clean_factory", "cl_comp", "cl_echo", "cl_verb")] + [CHO + f"/{f}.c" for f in ("chorus_factory", "cf_models", "cf_tables")] + [ZOM + "/ifx_bf_math.c"]
INC = ["-I", SRC, "-I", CHO, "-I", ZOM]
FS = 47991.07; FS2 = FS / 2
_d = tempfile.mkdtemp(); atexit.register(shutil.rmtree, _d, True)
subprocess.check_call(["gcc", "-O2", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-shared", "-fPIC", *INC, HERE + "/shim.c", *ENGINE, "-lm", "-o", _d + "/cl.so"])
lib = ctypes.CDLL(_d + "/cl.so"); lib.t_preset.restype = ctypes.c_char_p
_f = ctypes.c_float; _p = lambda a: a.ctypes.data_as(ctypes.POINTER(_f))
NAMES = "CMP_ON CMP_TYPE CMP_AMT CMP_LVL CHO_ON CHO_TYPE CHO_RATE CHO_DEPTH CHO_MIX DLY_ON DLY_TYPE DLY_MS DLY_NOTE DLY_FB DLY_MOD DLY_MIX REV_ON REV_TYPE REV_DECAY REV_TONE REV_PRE REV_MIX".split()
P = {n: i for i, n in enumerate(NAMES)}
def _x(x, m): x = np.asarray(x, np.float32); return np.ascontiguousarray(x[:len(x) // m * m])
def set_(**k): [lib.t_set(P[n], int(v)) for n, v in k.items()]
def run(x):
    x = _x(x, 64); l, r = np.zeros_like(x), np.zeros_like(x); lib.t_run(_p(x), _p(l), _p(r), len(x)); return l.astype(float), r.astype(float)
def comp(t, amt, x): x = _x(x, 16); y = np.zeros_like(x); lib.t_comp(t, _f(amt), _p(x), _p(y), len(x)); return y.astype(float)
def echo(t, ms, fb, mod, x): x = _x(x, 8); l, r = np.zeros_like(x), np.zeros_like(x); lib.t_echo(t, _f(ms), _f(fb), _f(mod), _p(x), _p(l), _p(r), len(x)); return l.astype(float), r.astype(float)
def verb(t, sec, tone, pre, x): x = _x(x, 8); l, r = np.zeros_like(x), np.zeros_like(x); lib.t_verb(t, _f(sec), _f(tone), _f(pre), _p(x), _p(l), _p(r), len(x)); return l.astype(float), r.astype(float)
def chord(sec=4.0, gap=1.0, peak=0.3, seed=1):
    """plucked open chords (Karplus-Strong), a stand-in for a clean guitar"""
    rng = np.random.default_rng(seed); n = int(sec * FS); y = np.zeros(n)
    for c in range(int(sec / gap)):
        for s, f in enumerate((82.4, 123.5, 164.8, 207.7, 246.9, 329.6)):
            N = int(FS / f); b = rng.uniform(-1, 1, N); b = np.convolve(b, np.ones(4) / 4, "same"); at = int((c * gap + 0.012 * s) * FS); m = min(n - at, int(3 * FS)); o = np.empty(m + N)
            o[:N] = b
            for i in range(N, m + N, N - 1):
                j = min(N - 1, m + N - i); o[i:i + j] = 0.998 * 0.5 * (o[i - N:i - N + j] + o[i - N + 1:i - N + 1 + j]) if i - N + 1 + j <= i else 0
            y[at:at + m] += o[:m]
    return peak * y / np.abs(y).max()
