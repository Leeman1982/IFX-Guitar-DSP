"""Builds the guitar side for the PC and wraps it for numpy."""
import ctypes, os, subprocess, tempfile, atexit, shutil, glob
import numpy as np
from signals import *
HERE = os.path.dirname(os.path.abspath(__file__)); W = os.path.normpath(HERE + "/../../../firmware/STM32F405_WeAct"); SRC = W + "/ninja_warrior"
ENGINE = [SRC + f"/uf_{f}.c" for f in ("gate", "drive", "amp", "cab", "tuner")] + sorted(glob.glob(SRC + "/uf_front_tables*.c"))
INC = ["-I", SRC, "-I", W + "/../ZombiSS_MultiEffect"]
_d = tempfile.mkdtemp(); atexit.register(shutil.rmtree, _d, True)
subprocess.check_call(["gcc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-DUF_HOST", "-shared", "-fPIC", *INC, HERE + "/shim.c", *ENGINE, "-lm", "-o", _d + "/f.so"])
lib = ctypes.CDLL(_d + "/f.so"); lib.t_name.restype = lib.t_user_name.restype = ctypes.c_char_p; lib.t_tuner.restype = ctypes.c_float
_f = ctypes.c_float; _p = lambda a: a.ctypes.data_as(ctypes.POINTER(_f))
GATE, DRIVE, AMP, CAB = 1, 2, 4, 8
KNOBS = ("gain", "bass", "mid", "treble", "presence", "master", "level"); DEF = dict.fromkeys(KNOBS, 0.5)
DRIVES, AMPS, CABS = ([lib.t_name(w, i).decode() for i in range(n)] for w, n in ((0, 8), (1, 12), (2, 8)))
def gate(on, dB=-60, rel=0.5): lib.t_gate(on, _f(dB), _f(rel))
def drive(on, t=0, g=0.5, tone=0.5, l=0.5): lib.t_drive(on, t, _f(g), _f(tone), _f(l))
def amp(on, t=0, **k): a = np.array([{**DEF, **k}[n] for n in KNOBS], np.float32); lib.t_amp(on, t, _p(a))
def cab(on, t=0, lo=0, hi=0): lib.t_cab(on, t, _f(lo), _f(hi))
def run(which, x, block=64):
    x = np.ascontiguousarray(np.asarray(x, np.float32)[:len(x) // block * block]); y = np.zeros_like(x); lib.t_run(which, _p(x), _p(y), len(x), block); return y.astype(float)
def settle(which, sec=0.3): run(which, np.zeros(int(sec * FS)))
def fresh(): lib.t_init()
def response(which, f, a=1e-4, n=32768):
    """small-signal complex gain at the given frequencies (snapped to FFT bins), from an impulse"""
    x = np.zeros(n); x[0] = a; y = run(which, x); H = np.fft.rfft(y) / a; k = np.round(np.asarray(f) * n / FS).astype(int); return k * FS / n, H[k]
def tune(x):
    """tuner reading after each block of 64"""
    x = np.ascontiguousarray(x, np.float32); o = np.zeros(len(x) // 64 + 2, np.float32); lib.t_tuner(_p(x), len(x), _p(o), 1); return o[:len(x) // 64].astype(float)
def cents(a, f): return 1200 * np.log2(np.maximum(a, 1e-3) / f)
