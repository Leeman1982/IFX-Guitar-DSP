#!/usr/bin/env python3
"""Sets the amp Level of every factory preset so that all are equally loud, 1 dB above bypass.
  python3 level.py       show       python3 level.py -w       write into uf_presets.c
Run it again whenever a drive, amp or cabinet table changes, then test.py levels."""
import re, sys
from uflib import *
g = level_guitar(); base = loud(0.505 * g, 0.505 * g); new = {}; lib.t_init()
for i in range(PRESETS):
    if not lib.t_preset(i, P["AMP_ON"]): continue
    old = k = lib.t_preset(i, P["AMP_LVL"]); best = (k, 99.0)
    for _ in range(6):
        lib.t_load(i); lib.t_set(P["AMP_LVL"], int(k)); run(np.zeros(24000)); v = loud(*run(g)) - base
        if abs(v - 1) < abs(best[1] - 1): best = (k, v)
        k = int(np.clip(4 * round(k * 10 ** ((1 - v) / 40) / 4), 4, 200))      # the knob is a square law
    new[i] = best[0]; print(f"{name('preset', i):12} level {old:3} -> {best[0]:3}   {best[1]:+.1f} dB")
if "-w" in sys.argv:
    f = SRC + "/uf_presets.c"; h, b = open(f).read().split("const uf_preset UF_PRESET", 1); part = b.split('    { "')
    for i, k in new.items(): part[i + 1] = re.sub(r"(AMP\(ON, [^)]*, )\d+\)", lambda m: f"{m[1]}{k})", part[i + 1], count=1)
    open(f, "w").write(h + "const uf_preset UF_PRESET" + '    { "'.join(part))
