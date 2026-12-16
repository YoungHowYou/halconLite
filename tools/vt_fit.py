#!/usr/bin/env python3
"""Fit candidate fixed-point formulas to recovered var_threshold B/A."""
import math
import os
import sys
from fractions import Fraction

OUT = "build/acceptance/standalone-test"
W = H = 12
import os
MW = MH = int(os.environ.get('VT_MASK', '5'))


def gray_init():
    import random
    rnd = random.Random(20261123)
    return [[rnd.randint(0, 255) for c in range(W)] for r in range(H)]


def mirror(i, n):
    if i < 0:
        i = -i
    elif i >= n:
        i = 2 * n - 2 - i
    return i


def window_vals(gray, r, c):
    vals = []
    rad = MW // 2
    for dr in range(-rad, rad + 1):
        for dc in range(-rad, rad + 1):
            vals.append(gray[mirror(r + dr, H)][mirror(c + dc, W)])
    return vals


def stats(gray, r, c):
    v = window_vals(gray, r, c)
    n = len(v)
    S = sum(v)
    Q = sum(x * x for x in v)
    m = Fraction(S, n)
    var = Fraction(Q, n) - m * m
    return S, Q, n, m, var


def recover_B(gray, r, c):
    g0 = gray[r][c]
    n = MW * MH
    delta = n
    slope = delta * (1.0 - 1.0 / n)
    path = os.path.join(OUT, "vtb_%d_%d.txt" % (r, c))
    lo = -1e9
    hi = 1e9
    with open(path) as fp:
        for line in fp:
            ti, rl, rd = line.split()
            ti = int(ti)
            rl = int(rl)
            rd = int(rd)
            if rl >= 0:
                a = rl * 0.001
                # light: g0+25t >= B0 + 25t/n + a  ->  B0 <= g0 + slope*t - a
                hi = min(hi, g0 + slope * ti - a)
            if rd >= 0:
                a = rd * 0.001
                # dark: g0+25t <= B0 + 25t/n - a  ->  B0 >= g0 + slope*t + a
                lo = max(lo, g0 + slope * ti + a)
    return lo, hi


def recover_A(gray, r, c, B0):
    g0 = gray[r][c]
    d = g0 - B0
    path = os.path.join(OUT, "vta_%d_%d.txt" % (r, c))
    maxs_l = None
    maxs_d = None
    with open(path) as fp:
        for line in fp:
            si, ml, md = line.split()
            s = int(si) * 0.01
            if ml == "1":
                maxs_l = s
            if md == "1":
                maxs_d = s
    if d > 0.25 and maxs_l is not None:
        return 2.0 * d / maxs_l, "light"
    if d < -0.25 and maxs_d is not None:
        return 2.0 * (-d) / maxs_d, "dark"
    return None, None


def trunc_div(x, K):
    return math.trunc(x * K) / K


def round_half_up(x, K):
    return math.floor(x * K + 0.5) / K


def main():
    gray = gray_init()
    pixels = [(r, c) for r in range(2, 10) for c in range(2, 10)]

    Bs = {}
    print("== B recovery ==")
    for r, c in pixels:
        lo, hi = recover_B(gray, r, c)
        # grid semantics: value in [lo, hi+0.001)
        Bs[(r, c)] = (lo + hi + 0.001) / 2.0
        width = hi + 0.001 - lo
        flag = "" if lo <= hi else "  INCONSISTENT"
        if width > 0.03:
            flag += "  wide(%.3f)" % width
        if flag:
            print("  B(%d,%d) = [%.4f, %.4f)%s" % (r, c, lo, hi + 0.01, flag))
    print("B midpoints in [%.4f, %.4f]" % (min(Bs.values()), max(Bs.values())))

    # K grid identification for B: B*K should be near-integer
    print("\n== B fixed-point grid fit ==")
    for K in [8, 16, 32, 64, 128, 256, 512, 1024, 2048]:
        worst = 0.0
        for (r, c), b in Bs.items():
            frac = abs(b * K - round(b * K))
            worst = max(worst, frac)
        print("  K=%4d  max|frac|=%.4f %s" % (K, worst, "  <-- exact" if worst < 0.02 else ""))

    # trunc vs round of true mean, for plausible K; per-pixel vote
    print("\n== B formula fit (max err over pixels) ==")
    for K in [32, 64, 128, 256, 512]:
        for name, fn in [("trunc", trunc_div), ("round", round_half_up)]:
            worst = 0.0
            for (r, c) in pixels:
                S, Q, n, m, var = stats(gray, r, c)
                pred = fn(float(m), K)
                worst = max(worst, abs(pred - Bs[(r, c)]))
            print("  K=%4d %s  maxerr=%.5f %s" % (K, name, worst, "  <==" if worst < 0.006 else ""))

    # rounding mode discrimination with interval containment
    print("\n== B rounding-mode vote (K=256) ==")
    votes = {"trunc": 0, "round": 0, "both": 0, "neither": 0}
    details = []
    for (r, c) in pixels:
        S, Q, n, m, var = stats(gray, r, c)
        lo, hi = recover_B(gray, r, c)
        hi = hi + 0.001
        t = trunc_div(float(m), 256)
        rd = round_half_up(float(m), 256)
        ct = lo - 1e-6 <= t < hi - 1e-6
        cr = lo - 1e-6 <= rd < hi - 1e-6
        if ct and cr:
            votes["both"] += 1
        elif ct:
            votes["trunc"] += 1
        elif cr:
            votes["round"] += 1
        else:
            votes["neither"] += 1
            details.append((r, c, float(m), t, rd, lo, hi))
    print("  votes:", votes)
    for rr, cc, mm, tt, rd2, lo2, hi2 in details[:12]:
        print("   NEITHER (r,c)=(%d,%d) mean=%.6f trunc=%.6f round=%.6f interval=[%.6f,%.6f)" % (rr, cc, mm, tt, rd2, lo2, hi2))

    Arec = {}
    for r, c in pixels:
        a, mode = recover_A(gray, r, c, Bs[(r, c)])
        if a is not None and abs(gray[r][c] - Bs[(r, c)]) >= 3.0:
            Arec[(r, c)] = a
    print("recovered A for %d/%d pixels (|g-B|>=3)" % (len(Arec), len(pixels)))

    def s_true(r, c):
        S, Q, n, m, var = stats(gray, r, c)
        return math.sqrt(float(var)) if var > 0 else 0.0

    def s_qmean(r, c):
        S, Q, n, m, var = stats(gray, r, c)
        mq = math.floor(float(m) * 100 + 0.5) / 100
        v = window_vals(gray, r, c)
        return math.sqrt(sum((x - mq) ** 2 for x in v) / n)

    def s_q256(r, c):
        S, Q, n, m, var = stats(gray, r, c)
        mq = math.floor(float(m) * 256 + 0.5) / 256
        v = window_vals(gray, r, c)
        return math.sqrt(sum((x - mq) ** 2 for x in v) / n)

    for sname, sfn in [("s_true", s_true), ("s_qmean", s_qmean), ("s_q256", s_q256)]:
        for factor in [1.0, 2.0]:
            for K in [1, 16, 64, 100, 256, 512, 1024]:
                for name, fn in [("trunc", trunc_div), ("round", round_half_up)]:
                    worst_rel = 0.0
                    n_ok = 0
                    for (r, c), a in Arec.items():
                        s = sfn(r, c)
                        pred = fn(factor * s, K)
                        if pred == 0:
                            if a < 0.02:
                                n_ok += 1
                            else:
                                worst_rel = 9.9
                            continue
                        rel = abs(pred - a) / pred
                        worst_rel = max(worst_rel, rel)
                        if rel < 0.02:
                            n_ok += 1
                    if worst_rel < 0.02 or n_ok > len(Arec) * 0.9:
                        print("  A=%.0fs(%s) K=%4d %s  maxrel=%.4f ok=%d/%d%s" % (
                            factor, sname, K, name, worst_rel, n_ok, len(Arec),
                            "  <--" if worst_rel < 0.02 else ""))
    print("(only near-miss rows printed)")


if __name__ == "__main__":
    main()
