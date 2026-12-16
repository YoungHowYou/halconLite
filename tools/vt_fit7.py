#!/usr/bin/env python3
"""7x7-mask B vote: K=100 vs K=256."""
import math
import sys
from fractions import Fraction

sys.path.insert(0, "tools")
import importlib.util
spec = importlib.util.spec_from_file_location("vf", "tools/vt_fit.py")
vf = importlib.util.module_from_spec(spec)
spec.loader.exec_module(vf)

gray = vf.gray_init()
rad = 3
pixels = [(r, c) for r in range(rad, 12 - rad) for c in range(rad, 12 - rad)]
MW = MH = 7
vf.MW = vf.MH = 7

Ks = [40, 50, 64, 80, 100, 125, 128, 160, 200, 250, 256]
votes = {("K%d" % K): 0 for K in Ks}
votes["neither"] = 0
for (r, c) in pixels:
    S, Q, n, m, var = vf.stats(gray, r, c)
    lo, hi = vf.recover_B(gray, r, c)
    hi += 0.001
    c100 = round_half_up_ = None
    t100 = vf.trunc_div(float(m), 100)
    r100 = vf.round_half_up(float(m), 100)
    t256 = vf.trunc_div(float(m), 256)
    r256 = vf.round_half_up(float(m), 256)
    oks = {}
    for K in Ks:
        tt = vf.trunc_div(float(m), K)
        rr = vf.round_half_up(float(m), K)
        oks[K] = (lo - 1e-6 <= tt < hi - 1e-6) or (lo - 1e-6 <= rr < hi - 1e-6)
    good = [K for K in Ks if oks[K]]
    if not good:
        votes["neither"] += 1
    else:
        for K in good:
            votes["K%d" % K] += 1
        if votes["neither"] <= 6:
            print("  NEITHER (%d,%d) mean=%.6f S=%d interval=[%.6f,%.6f) t100=%.6f r100=%.6f t256=%.6f r256=%.6f"
                  % (r, c, float(m), S, lo, hi, t100, r100, t256, r256))
print("7x7 votes:", votes)
