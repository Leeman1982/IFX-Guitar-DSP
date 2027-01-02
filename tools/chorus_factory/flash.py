"""What the flash wait states of the F405 add to m4.py's cycle counts.
Model of the ART accelerator (RM0090 3.5): 5 wait states, 64 lines of 16 bytes for code, next-line prefetch.
Data read from flash (tables) is not modelled.  Checked against a photo of a real board: 80s Clean Factory,
preset GLASS shows 59-60 %."""
from collections import OrderedDict
def stalls(trace, ws=5, size=64):
    """extra cycles per sample, and the same by 16-byte line"""
    cache, now, total, by, last, ready = OrderedDict(), 0, 0, {}, None, {}
    for block in trace:
        for a, c in block:
            for line in {a >> 4, a + 2 >> 4} if a & 2 else (a >> 4,):
                if line == last: continue
                if line in cache: cache.move_to_end(line); wait = 0
                else:
                    wait = max(0, ready.pop(line, now + ws) - now)
                    cache[line] = 1
                    if len(cache) > size: cache.popitem(last=False)
                now += wait; total += wait; by[line] = by.get(line, 0) + wait / 128; last = line
                if line + 1 not in cache: ready = {line + 1: now + ws + 1}      # one prefetch at a time
            now += c
    return total / 128, by
