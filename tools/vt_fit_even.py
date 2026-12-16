#!/usr/bin/env python3
"""mask-4 window geometry vote: offsets -1..+2 vs -2..+1 vs bumped 5x5."""
import math
import os
import sys

sys.path.insert(0, "tools")
import importlib.util
spec = importlib.util.spec_from_file_location("vf", "tools/vt_fit.py")
vf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(vf)

gray = vf.gray_init()
rad = 2
pixels = [(r, c) for r in range(rad, 12 - rad) for c in range(rad, 12 - rad)]


def mirror(i, n):
    while i < 0 or i >= n:
        i = -i if i < 0 else 2 * n - 2 - i
    return i


def window_sum(r, c, lo, hi):
    # square window offsets [lo..hi] in both dims (lo/hi >= 0; cols: c-lo..c+hi)
    S = 0
    n = 0
    for dr in range(-lo, hi + 1):
        for dc in range(-lo, hi + 1):
            S += gray[mirror(r + dr, 12)][mirror(c + dc, 12)]
            n += 1
    return S, n


def Bof(S, n, K=256):
    return math.floor(S / n * K + 0.5) / K


cands = {
    "-1..+2": lambda r, c: window_sum(r, c, 1, 2),
    "-2..+1": lambda r, c: window_sum(r, c, 2, 1),
    "5x5": lambda r, c: window_sum(r, c, 2, 2),
    "3x3": lambda r, c: window_sum(r, c, 1, 1),
    "1x1": lambda r, c: (gray[r][c], 1),
}
votes = {k: 0 for k in cands}
neither = []
for (r, c) in pixels:
    lo, hi = vf.recover_B(gray, r, c)
    hi += 0.001
    got = []
    for name, fn in cands.items():
        S, n = fn(r, c)
        b = Bof(S, n)
        if lo - 1e-6 <= b < hi - 1e-6:
            got.append(name)
            votes[name] += 1
    if not got:
        neither.append((r, c, lo, hi))
print("votes:", votes)
print("neither count:", len(neither))
for x in neither[:8]:
    print("  ", x)
