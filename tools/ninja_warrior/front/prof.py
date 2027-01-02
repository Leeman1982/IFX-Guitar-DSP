"""python3 prof.py which 'setup' [knobs]: cycles per sample by address range"""
import sys, bisect; from cpu import *
def prof(which, setup, knobs="{.5f,.5f,.5f,.5f,.5f,.5f,.5f}"):
    m4.PROFILE = {}; print(cost(which, setup, knobs)[0]); s = sorted((a, n) for n, a in m4.SYM.items()); t = {}
    for a, c in m4.PROFILE.items(): n = s[bisect.bisect_right(s, (a, "~")) - 1]; t[n] = t.get(n, 0) + c
    for n, c in sorted(t.items(), key=lambda v: -v[1])[:14]: print(f"  {n[1]:28} {c:6.1f}")
    return m4.PROFILE
if __name__ == "__main__": prof(int(sys.argv[1]), sys.argv[2], *sys.argv[3:])
