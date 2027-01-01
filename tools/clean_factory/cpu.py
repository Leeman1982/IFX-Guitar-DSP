#!/usr/bin/env python3
"""Cortex-M4 check: every preset, and the heaviest combinations, on QEMU's STM32F405.
Compares the audio with the PC build and counts cycles (flash wait states not included).
  python3 cpu.py      needs qemu-system-arm and pedalflash's gcc"""
import os, sys, concurrent.futures as cf_
import cllib; from cllib import *
sys.path.insert(0, HERE + "/../chorus_factory"); import m4
def setup(**k): return " ".join(f"CL_Set(&cl, {P[n]}, {v});" for n, v in k.items())
HEAVY = dict(CMP_ON=1, CHO_ON=1, CHO_DEPTH=200, DLY_ON=1, DLY_TYPE=3, DLY_MOD=200, REV_ON=1)
CASES = [(lib.t_preset(i).decode(), dict(i=i)) for i in range(lib.t_presets())]
CASES += [(f"heavy: {c} {ch} {rv}", dict(HEAVY, CMP_TYPE=ci, CHO_TYPE=chi, REV_TYPE=ri)) for c, ci, ch, chi, rv, ri in
          (("dyna", 0, "DIM-D 2", 3, "hall", 1), ("dyna", 0, "TRISTEREO", 6, "hall", 1), ("1176", 2, "DIM-D 4", 5, "nonlin", 3), ("dbx", 1, "TC SCF", 7, "hall", 1))]
def one(case):
    nme, s = case; fl = [f"-DCASE={s['i']}"] if "i" in s else ["-DSETUP=" + setup(**s)]
    return m4.measure([HERE + "/m4_bench.c", *ENGINE], [*INC, "-I", m4.W + "/bsp", "-O3", *fl])      # -O3: as in pedalflash.json
if __name__ == "__main__":
    bad = peak = 0; x = 0.3 * np.sin(0.0327 * (np.arange(3840) % 2048))
    with cf_.ThreadPoolExecutor(os.cpu_count()) as ex: res = list(ex.map(one, CASES))
    for (nme, s), (cost, audio) in zip(CASES, res):
        lib.t_cold(); lib.t_load(s["i"]) if "i" in s else set_(**s)
        l, r = run(x); a = audio.reshape(60, 2, 64); err = max(np.abs(l - a[:, 0].ravel()).max(), np.abs(r - a[:, 1].ravel()).max())
        c, i, ic = cost[0]; peak = max(peak, c); ok = err < 2e-3 and abs(i / ic - 1) < 0.05 and c < 0.80 * m4.BUDGET; bad += not ok
        print(f"{'PASS' if ok else 'FAIL'}  {nme:30} {i:5.0f} instr/sample (icount {ic:5.0f})  {c:5.0f} cycles = {100*c/m4.BUDGET:4.1f} %   |M4 - PC| {err:.1e}")
    print(f"worst case {100*peak/m4.BUDGET:.0f} % before flash wait states; {bad} failure(s)"); sys.exit(bad)
