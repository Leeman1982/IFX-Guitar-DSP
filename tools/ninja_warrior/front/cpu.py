#!/usr/bin/env python3
"""Cortex-M4 cost of the guitar side (QEMU's STM32F405, instruction timings of ../../chorus_factory/m4.py), and
a check that the M4 and the PC give the same audio.  Flash wait states are not counted: a cabinet reads up to
8 KB of spectra from flash per block, about 50 cycles per sample more on the real chip."""
import sys, os, concurrent.futures as cf
from flib import *
sys.path.insert(0, HERE + "/../../chorus_factory"); import m4
KN = "{.5f,.5f,.5f,.5f,.5f,.5f,.5f}"; LIMIT = 1300
def cost(which, setup="", knobs=KN, extra=()):
    c, a = m4.measure([HERE + "/m4_bench.c", *ENGINE], [*INC, "-I", m4.W + "/bsp", "-O3", f"-DWHICH={which}", "-DSETUP=" + setup, "-DKNOBS=" + knobs, *extra]); return c[0], a
if __name__ == "__main__":
    bad = 0; x = 0.3 * np.sin(0.0327 * (np.arange(120 * 64) % 2048)).astype(np.float32); ex = cf.ThreadPoolExecutor(os.cpu_count())
    jobs = [("drive", DRIVE, i, f"uf_drive_set(&drv,true,{i},.5f,.5f,.5f)") for i in range(8)] + [("amp", AMP, i, f"uf_amp_set(&amp,true,{i},&k)") for i in range(12)] + \
           [("cab", CAB, i, f"uf_cab_set(&cab,true,{i},80.0f,8000.0f)") for i in range(8)] + [("gate", GATE, 0, "uf_gate_set(&gate,true,-10.0f,.5f)")]
    top = {}
    for (w, bit, i, s), ((c, ins, ic), a) in zip(jobs, ex.map(lambda j: cost(j[1], j[3]), jobs)):
        fresh(); {"drive": lambda: drive(1, i), "amp": lambda: amp(1, i), "cab": lambda: cab(1, i, 80, 8000), "gate": lambda: gate(1, -10, .5)}[w](); e = np.abs(run(bit, x) - a).max(); ok = e < 2e-3 and abs(ins / ic - 1) < .05; bad += not ok
        print(f"{'PASS' if ok else 'FAIL'}  {w:5} {dict(drive=DRIVES, amp=AMPS, cab=CABS, gate=['gate'])[w][i]:11} {c:5.0f} cycles/sample   |M4 - PC| {e:.1e}")
        if c > top.get(w, (0,))[0]: top[w] = (c, i)
    d, a, c = top["drive"][1], top["amp"][1], top["cab"][1]; s = f"uf_gate_set(&gate,true,-60.0f,.5f);uf_drive_set(&drv,true,{d},.5f,.5f,.5f);uf_amp_set(&amp,true,{a},&k);uf_cab_set(&cab,true,{c},80.0f,8000.0f)"
    (t, *_), _ = cost(15, s); ok = t <= LIMIT; bad += not ok; print(f"{'PASS' if ok else 'FAIL'}  worst combination {DRIVES[d]} > {AMPS[a]} > {CABS[c]}: {t:.0f} cycles/sample = {100 * t / (168e6 / FS):.0f} % of the F405 (agreed limit {LIMIT})")
    (t2, *_), _ = cost(15, s + ";for(int i=0;i<1;i++)", extra=("-DBLOCKS=6",)); print(f"      the same while knobs glide: {t2:.0f}"); sys.exit(bad)
