"""Aliasing: strongest product that is no harmonic, dB below the strongest harmonic.   python3 alias.py"""
from flib import *
CASES = ((.5, 1200), (.5, 5000), (1., 1200), (1., 5000))                 # gain, Hz; input -10 dB below full scale
def amps(i): return [(fresh(), amp(1, i, gain=g, level=.3), settle(AMP), aliases(lambda x: run(AMP, x), f, .3)[0])[-1] for g, f in CASES]
def drives(i): return [(fresh(), drive(1, i, g, .5, .3), settle(DRIVE), aliases(lambda x: run(DRIVE, x), f, .3)[0])[-1] for g, f in CASES]
if __name__ == "__main__":
    for n, f in ((AMPS, amps), (DRIVES, drives)):
        for i, a in enumerate(n): print(f"{a:11}", np.round(f(i), 1))
