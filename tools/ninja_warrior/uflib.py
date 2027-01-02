"""Builds Ultimate Factory for the PC and wraps it for numpy."""
import ctypes, glob, os, re, subprocess, tempfile, atexit, shutil
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); W = os.path.normpath(HERE + "/../../firmware/STM32F405_WeAct")
SRC, CLE, CHO, ZOM = W + "/ninja_warrior", W + "/clean_factory", W + "/chorus_factory", os.path.normpath(W + "/../ZombiSS_MultiEffect")
_d = tempfile.mkdtemp(); atexit.register(shutil.rmtree, _d, True)
if os.environ.get("UF_STUB"):          # leave out the guitar side
    os.mkdir(_d + "/ultimate")
    for f in ["uf_front.h", "uf_engine.h", "uf_util.h", "uf_presets.c", "ultimate.c", "ultimate.h", "uf_comp.c"] + [f"uf_{m}.{e}" for m in ("mod", "echo", "verb") for e in "ch"]: shutil.copy(f"{SRC}/{f}", _d + "/ultimate")
    for f in glob.glob(HERE + "/stub/*"): shutil.copy(f, _d + "/ultimate")
    os.symlink(W + "/clean_factory", _d + "/clean_factory"); SRC = _d + "/ultimate"
ENGINE = sorted(glob.glob(SRC + "/uf_*.c")) + [SRC + "/ultimate.c"]
# uf_comp.c takes in the Clean Factory compressors
ENGINE += [CHO + f"/{f}.c" for f in ("chorus_factory", "cf_models", "cf_tables")]
INC = ["-I", SRC, "-I", CHO, "-I", ZOM]
FS = 47991.07; FS2 = FS / 2
def build():
    subprocess.check_call(["gcc", "-O2", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-DUF_HOST", *(["-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=address"] if os.environ.get("UF_SAN") else []), "-shared", "-fPIC", *INC, HERE + "/shim.c", *ENGINE, "-lm", "-o", _d + "/uf.so"])
build(); lib = ctypes.CDLL(_d + "/uf.so"); lib.t_name.restype = ctypes.c_char_p
_f = ctypes.c_float; _p = lambda a: a.ctypes.data_as(ctypes.POINTER(_f))
for n in ("t_peak", "t_rate", "t_tunerhz", "t_echomax"): getattr(lib, n).restype = _f
lib.t_level.argtypes = lib.t_input.argtypes = [_f]; lib.t_report.argtypes = [_f, ctypes.c_int]
NAMES = [n[2:] for n in re.findall(r"\bP_[A-Z_]+", re.search(r"enum \{ P_GATE_ON.*?\}", open(SRC + "/ultimate.h").read(), re.S)[0]) if n != "P_COUNT"]
P = {n: i for i, n in enumerate(NAMES)}
name = lambda kind, i: lib.t_name("preset comp drive amp cab mod echo verb".split().index(kind), i).decode()
PRESETS, DRIVES, AMPS, CABS, MODS, ECHOES, VERBS = 16, 8, 12, 8, 12, 7, 6
def _x(x, m): x = np.asarray(x, np.float32); return np.ascontiguousarray(x[:len(x) // m * m])
def set_(**k): [lib.t_set(P[n], int(v)) for n, v in k.items()]
def run(x, lazy=1):
    x = _x(x, 64); l, r = np.zeros_like(x), np.zeros_like(x); lib.t_run(_p(x), _p(l), _p(r), len(x), lazy); return l.astype(float), r.astype(float)
def mod(t, x, rate=None, depth=None, mix=None, warm=60):
    """one modulation unit alone: left, right, mono"""
    o = (ctypes.c_int * 3)(); lib.t_stock(max(t, 0), o); k = [s / 200 if v is None else v for v, s in zip((rate, depth, mix), o)]
    x = _x(x, 64); y = [np.zeros_like(x) for _ in range(3)]; lib.t_mod(t, *map(_f, k), _p(x), *map(_p, y), len(x), warm); return [a.astype(float) for a in y]
def echo(t, ms, fb, md, x, hold=-1): x = _x(x, 8); l, r = np.zeros_like(x), np.zeros_like(x); lib.t_echo(t, _f(ms), _f(fb), _f(md), _p(x), _p(l), _p(r), len(x), hold); return l.astype(float), r.astype(float)
def verb(t, sec, tone, pre, x, hold=-1): x = _x(x, 8); l, r = np.zeros_like(x), np.zeros_like(x); lib.t_verb(t, _f(sec), _f(tone), _f(pre), _p(x), _p(l), _p(r), len(x), hold); return l.astype(float), r.astype(float)
def chord(sec=4.0, gap=1.0, peak=0.3, seed=1, notes=(82.4, 123.5, 164.8, 207.7, 246.9, 329.6)):
    """plucked open chords (Karplus-Strong), a stand-in for a clean guitar"""
    rng = np.random.default_rng(seed); n = int(sec * FS); y = np.zeros(n)
    for c in range(int(sec / gap)):
        for s, f in enumerate(notes):
            N = int(FS / f); b = np.convolve(rng.uniform(-1, 1, N), np.ones(4) / 4, "same"); at = int((c * gap + 0.012 * s) * FS); m = min(n - at, int(3 * FS)); o = np.empty(m + N)
            o[:N] = b
            for i in range(N, m + N, N - 1):
                j = min(N - 1, m + N - i); o[i:i + j] = 0.998 * 0.5 * (o[i - N:i - N + j] + o[i - N + 1:i - N + 1 + j])
            y[at:at + m] += o[:m]
    y = y - np.convolve(y, np.ones(2401) / 2401, "same"); return peak * y / np.abs(y).max()
def loud(l, r):
    """loudness, ITU-R BS.1770 weighting: an equaliser or distortion moves energy to where the ear is sharper"""
    from scipy import signal
    b1, a1 = [1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, 0.73248077421585]; b2, a2 = [1, -2, 1], [1, -1.99004745483398, 0.99007225036621]
    return 10 * np.log10(sum(np.mean(signal.lfilter(b2, a2, signal.lfilter(b1, a1, v))[24000:] ** 2) for v in (l, r)) / 2)
def level_guitar(): return chord(5, peak=0.35, gap=1.25)
