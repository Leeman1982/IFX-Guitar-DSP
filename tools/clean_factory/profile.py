#!/usr/bin/env python3
"""Cycles per sample by function, for the heaviest combination.   python3 profile.py [case number]"""
import sys, bisect, cpu as M
M.m4.PROFILE = {}; c = M.CASES[int(sys.argv[1]) if len(sys.argv) > 1 else 8]; M.one(c)
s = sorted((v & ~1, k) for k, v in M.m4.SYM.items()); ad = [a for a, _ in s]; by = {}
for a, n in M.m4.PROFILE.items(): f = s[bisect.bisect_right(ad, a) - 1][1]; by[f] = by.get(f, 0) + n
print(c[0], f"{sum(by.values()):.0f} cycles per sample")
for f, n in sorted(by.items(), key=lambda t: -t[1])[:16]: print(f"{n:7.0f}  {f}")
