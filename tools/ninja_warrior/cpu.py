#!/usr/bin/env python3
"""Cortex-M4 check: every preset, every type and the heaviest combinations, on QEMU's STM32F405.
Compares the audio with the PC build and counts cycles (flash wait states not included).
  python3 cpu.py             all cases; needs qemu-system-arm and pedalflash's gcc
  python3 cpu.py profile [case name]      cycles by function"""
import os, sys, bisect, subprocess, concurrent.futures as cf_
import uflib; from uflib import *
sys.path.insert(0, HERE + "/../chorus_factory"); import m4
OFF = dict(GATE_ON=0, CMP_ON=0, DRV_ON=0, AMP_ON=0, CAB_ON=0, MOD_ON=0, DLY_ON=0, REV_ON=0)
MINE = 1600                                           # cycles for everything but gate, drive, amp and cabinet
CASES = {}
def case(n, limit=0.80 * m4.BUDGET, out=0, freeze=0, **k): CASES[n] = (limit, out, freeze, k)
for i in range(PRESETS): case(f"preset {name('preset', i)}", i=i)
case("stereo half: all off", MINE, **OFF)
ST = dict(OFF, CMP_ON=1, CMP_TYPE=0, MOD_ON=1, MOD_TYPE=2, MOD_DEPTH=200, DLY_ON=1, DLY_TYPE=5, DLY_MOD=200, DLY_MIX=100, REV_ON=1, REV_TYPE=1, REV_MIX=100)
for i in range(MODS): case(f"stereo half: {name('mod', i)}", MINE, **dict(ST, MOD_TYPE=i))
for i in range(ECHOES): case(f"stereo half: {name('echo', i)}", MINE, **dict(ST, DLY_TYPE=i))
for i in range(VERBS): case(f"stereo half: {name('verb', i)}", MINE, **dict(ST, REV_TYPE=i))
case("stereo half: frozen spring", MINE, freeze=1, **dict(ST, REV_TYPE=4))
case("stereo half: frozen hall", MINE, freeze=1, **ST)
FULL = dict(ST, GATE_ON=1, DRV_ON=1, AMP_ON=1, CAB_ON=1, REV_TYPE=4, DLY_TYPE=6)
for i in range(AMPS): case(f"all on: {name('amp', i)}", **dict(FULL, AMP_TYPE=i, DRV_TYPE=4))
for i in range(DRIVES): case(f"all on: {name('drive', i)}", **dict(FULL, AMP_TYPE=5, DRV_TYPE=i))
case("all on, split output", out=2, **dict(FULL, AMP_TYPE=5, DRV_TYPE=4))
OBJ = []
def objects():                                        # the engine is compiled once, only the bench differs
    def cc(f):
        o = f"{uflib._d}/{os.path.basename(f)}.o"; subprocess.check_call([m4.GCC, "-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard", "-O3", "-ffunction-sections", "-fdata-sections", "-DSTM32F405xx", "-w", *INC, "-I", m4.W + "/bsp", "-c", f, "-o", o]); return o
    with cf_.ThreadPoolExecutor(os.cpu_count()) as ex: OBJ[:] = ex.map(cc, ENGINE)
def one(n):
    lim, out, fr, k = CASES[n]; k = dict(k); fl = [f"-DCASE={k.pop('i')}"] if "i" in k else []
    fl += [f"-DOUT={out}", *(["-DFREEZE"] if fr else []), "-DPARAMS=" + ",".join("{%d,%d}" % (P[a], b) for a, b in k.items())]
    return m4.measure([HERE + "/m4_bench.c", *OBJ], [*INC, "-I", m4.W + "/bsp", "-O3", "-w", *fl])      # -O3: as in pedalflash.json
if __name__ == "__main__":
    objects()
    only = sys.argv[2] if len(sys.argv) > 2 else None
    if "profile" in sys.argv:
        n = [c for c in CASES if only.lower() in c.lower()][0]; m4.PROFILE = {}; one(n)
        s = sorted((v & ~1, k) for k, v in m4.SYM.items()); ad = [a for a, _ in s]; by = {}
        for a, c in m4.PROFILE.items(): f = s[bisect.bisect_right(ad, a) - 1][1]; by[f] = by.get(f, 0) + c
        print(n, f"{sum(by.values()):.0f} cycles per sample")
        for f, c in sorted(by.items(), key=lambda t: -t[1])[:20]: print(f"{c:7.0f}  {f}")
        sys.exit()
    run_ = [c for c in CASES if len(sys.argv) < 2 or sys.argv[1].lower() in c.lower()]
    bad = 0; peak = [0, 0]; x = 0.3 * np.sin(0.0327 * (np.arange(7680) % 2048))
    with cf_.ThreadPoolExecutor(os.cpu_count()) as ex: res = list(ex.map(one, run_))
    for n, (cost, audio) in zip(run_, res):
        lim, out, fr, k = CASES[n]; lib.t_init(); k = dict(k)
        if "i" in k: lib.t_load(k.pop("i"))
        set_(**k); lib.t_out(out)
        if fr: a = run(x[:3840]); lib.t_freeze(1); b = run(x[3840:]); lib.t_freeze(0); l, r = np.r_[a[0], b[0]], np.r_[a[1], b[1]]
        else: l, r = run(x)
        a = audio.reshape(120, 2, 64); err = max(np.abs(l - a[:, 0].ravel()).max(), np.abs(r - a[:, 1].ravel()).max())
        c, i, ic = cost[0]; w = n.startswith("stereo"); peak[w] = max(peak[w], c); ok = err < 2e-3 and abs(i / ic - 1) < 0.05 and c < lim; bad += not ok
        print(f"{'PASS' if ok else 'FAIL'}  {n:30} {i:5.0f} instr/sample (icount {ic:5.0f})  {c:5.0f} cycles = {100*c/m4.BUDGET:4.1f} %   |M4 - PC| {err:.1e}")
    print(f"worst: whole pedal {100*peak[0]/m4.BUDGET:.0f} %, stereo half {peak[1]:.0f} of {MINE} cycles, before flash wait states; {bad} failure(s)"); sys.exit(bad)
