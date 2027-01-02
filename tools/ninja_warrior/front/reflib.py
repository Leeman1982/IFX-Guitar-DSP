"""Reference pedals (circuit solver, ngspice-checked) for numpy.  Model numbers as in ifx_bf_models.c."""
import ctypes, os, subprocess, tempfile, atexit, shutil
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); Z = HERE + "/../../../firmware/ZombiSS_MultiEffect"
_d = tempfile.mkdtemp(); atexit.register(shutil.rmtree, _d, True)
subprocess.check_call(["gcc", "-std=gnu11", "-O2", "-w", "-shared", "-fPIC", "-I", Z, HERE + "/ref_shim.c", *[Z + f"/ifx_{f}.c" for f in ("boost_factory", "bf_models", "bf_circuit", "bf_math")], "-lm", "-o", _d + "/r.so"])
_l = ctypes.CDLL(_d + "/r.so"); _f = ctypes.c_float; _p = lambda a: a.ctypes.data_as(ctypes.POINTER(_f)); FS = 48000.0
def select(m, drive, tone): _l.r_set(m, _f(drive), _f(tone))
def run(x): x = np.ascontiguousarray(x, np.float32); x = x[:len(x) // 64 * 64].copy(); y = np.zeros_like(x); _l.r_run(_p(x), _p(y), len(x)); return y.astype(float)
