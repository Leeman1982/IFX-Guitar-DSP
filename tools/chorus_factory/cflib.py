"""Builds the shim and wraps it for numpy."""
import ctypes, os, subprocess, tempfile, atexit, shutil
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "../../firmware/STM32F405_WeAct/chorus_factory")
FS = 47991.07
_dir = tempfile.mkdtemp(); atexit.register(shutil.rmtree, _dir, True)
_so = os.path.join(_dir, "cf.so")
subprocess.check_call(["gcc", "-O2", "-Wall", "-Wextra", "-Wno-missing-field-initializers", "-shared", "-fPIC", "-I", SRC,
                       os.path.join(HERE, "shim.c"), SRC + "/cf_models.c", SRC + "/cf_tables.c", "-lm", "-o", _so])
lib = ctypes.CDLL(_so)
lib.t_name.restype = ctypes.c_char_p
_f = ctypes.c_float
lib.t_trim.restype = _f
TRIM = lambda u: lib.t_trim(u)
def open_(u, m, rate=None, depth=None, effect=None, wet=0, hiss=0.0):
    k = info(u, m)["knob"]
    lib.t_open(u, m, _f(k[0] if rate is None else rate), _f(k[1] if depth is None else depth),
               _f(k[2] if effect is None else effect), wet, _f(hiss))
def run(x):
    x = np.ascontiguousarray(x, np.float32); l, r = np.zeros_like(x), np.zeros_like(x)
    p = lambda a: a.ctypes.data_as(ctypes.POINTER(_f))
    lib.t_run(p(x), p(l), p(r), len(x)); return l.astype(float), r.astype(float)
def info(u, m):
    o = (_f * 12)(); lib.t_mode(u, m, o)
    return dict(lo=o[0], hi=o[1], rlo=o[2], rhi=o[3], pot=bool(o[4]), stages=int(o[5]), knob=list(o[6:9]), law=int(o[9]), fast=o[10], comp=bool(o[11]))
def names():
    return [(u, m, lib.t_name(u, -1).decode(), lib.t_name(u, m).decode()) for u in range(lib.t_units()) for m in range(lib.t_modes(u))]
