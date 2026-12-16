#!/usr/bin/env python3
"""expand_line end-to-end acceptance: official vs HalconLite pixel-exact."""
import os
import random
import subprocess
import sys

HRUN = r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64\hrun.exe"
LITERUN = os.path.abspath("build/acceptance/bin/literun.exe")
OUT = "build/acceptance/standalone-test"
TPL = open(os.path.join(OUT, "el5.hdev")).read()


def run(exe, setvals, coord, rc, thr, tag):
    rows = "[" + ",".join(str(r) for (r, c, v) in setvals) + "]"
    cols = "[" + ",".join(str(c) for (r, c, v) in setvals) + "]"
    vals = "[" + ",".join(str(v) for (r, c, v) in setvals) + "]"
    out = os.path.abspath(os.path.join(OUT, "ac_%s.txt" % tag)).replace("\\", "/")
    body = TPL.format(rows=rows, cols=cols, vals=vals, coord=coord, rc=rc,
                      thr=str(thr), out=out)
    path = os.path.join(OUT, "ac_%s.hdev" % tag)
    open(path, "w").write(body)
    if os.path.exists(out):
        os.remove(out)
    r = subprocess.run([exe, os.path.abspath(path)], capture_output=True,
                       text=True, timeout=120)
    if not os.path.exists(out):
        return "ERR:" + (r.stderr or "")[-100:]
    regs = []
    for line in open(out):
        parts = [x for x in line.strip().split("|") if x]
        m = len(parts) // 3
        rr = [int(x) for x in parts[:m]]
        cb = [int(x) for x in parts[m:2 * m]]
        ce = [int(x) for x in parts[2 * m:3 * m]]
        pts = set()
        for r0, a, b in zip(rr, cb, ce):
            for c in range(a, b + 1):
                pts.add((r0, c))
        regs.append(pts)
    return regs


def compare(name, setvals, coord, rc, thr):
    off = run(HRUN, setvals, coord, rc, thr, name + "_off")
    our = run(LITERUN, setvals, coord, rc, thr, name + "_our")
    if isinstance(off, str) or isinstance(our, str):
        ok = off == our
        print("%-22s %s (off=%s our=%s)" % (name, "MATCH-ERR" if ok else "DIFF-ERR",
                                            off[:40], our[:40] if isinstance(our, str) else "ok"))
        return ok
    offset = [frozenset(x) for x in off]
    ourset = [frozenset(x) for x in our]
    ok = sorted(offset) == sorted(ourset)
    if ok:
        print("%-22s MATCH (%d regions)" % (name, len(off)))
    else:
        po = set().union(*off) if off else set()
        pu = set().union(*our) if our else set()
        print("%-22s DIFF off=%dregs/%dpx our=%dregs/%dpx offonly=%d ouronly=%d"
              % (name, len(off), len(po), len(our), len(pu),
                 len(po - pu), len(pu - po)))
    return ok


def line(row, c0, c1, v=200):
    return [(row, c, v) for c in range(c0, c1 + 1)]


def main():
    rnd = random.Random(7)
    allok = True
    cases = []
    # single lines, coord matrix
    for coord in (0, 5, 10, 12, 25, 31):
        cases.append(("row_c%d" % coord, line(10, 5, 15), coord, "row", 10))
    # line at various rows
    for lr in (0, 5, 20, 31):
        cases.append(("line_at_%d" % lr, line(lr, 5, 15), 10, "row", 10))
    # threshold sweep
    for thr in (0, 5, 10, 50, 100, 150, 199, 200, 255):
        cases.append(("thr_%d" % thr, line(10, 5, 15), 10, "row", thr))
    # gradient lines
    cases.append(("grad30", line(10, 5, 15, 30), 10, "row", 10))
    cases.append(("grad5", line(10, 5, 15, 5), 10, "row", 10))
    # multi-line
    cases.append(("two_lines", line(8, 5, 15) + line(16, 10, 20), 12, "row", 10))
    cases.append(("two_same_row", line(10, 2, 8) + line(10, 20, 27), 10, "row", 10))
    cases.append(("full_width", line(10, 0, 31), 10, "row", 10))
    # column mode
    cases.append(("col_base", [(r, 7, 200) for r in range(5, 16)], 7, "column", 10))
    cases.append(("col_c12", [(r, 7, 200) for r in range(5, 16)], 12, "column", 10))
    cases.append(("col_hline", line(10, 5, 15), 7, "column", 10))
    # noise background
    sv = [(r, c, 3) for r in range(32) for c in range(32) if (r * 7 + c) % 3 == 0]
    cases.append(("noise_bg", sv + line(10, 5, 15), 10, "row", 10))
    # random blobs
    sv = [(rnd.randint(0, 31), rnd.randint(0, 31), rnd.choice((50, 200)))
          for _ in range(60)]
    cases.append(("random_pts", sv, 10, "row", 10))

    for (name, sv, coord, rc, thr) in cases:
        # dedupe set_grayval pixels (later wins)
        d = {}
        for (r, c, v) in sv:
            d[(r, c)] = v
        sv2 = [(r, c, v) for (r, c), v in sorted(d.items())]
        if not compare(name, sv2, coord, rc, thr):
            allok = False
    print("ALL MATCH" if allok else "SOME DIFF")


if __name__ == "__main__":
    main()
