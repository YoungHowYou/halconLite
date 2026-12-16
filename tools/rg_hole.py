#!/usr/bin/env python3
"""Domain-hole probe: which seed model? hole at a known seed pixel."""
import os
import subprocess
import sys

sys.path.insert(0, "tools")
from rg_probe import HRUN, OUT


def run_hole(hr1, hc1, hr2, hc2, tag):
    g = [[(r * 23 + c * 7 + 3) % 256 for c in range(24)] for r in range(24)]
    rows = "[" + ",".join(str(r) for r in range(24) for c in range(24)) + "]"
    cols = "[" + ",".join(str(c) for r in range(24) for c in range(24)) + "]"
    vals = "[" + ",".join(str(g[r][c]) for r in range(24) for c in range(24)) + "]"
    tpl = open(os.path.join(OUT, "hole_tpl.hdev")).read()
    out = os.path.abspath(os.path.join(OUT, tag + ".txt")).replace("\\", "/")
    open(os.path.join(OUT, tag + ".hdev"), "w").write(
        tpl.format(rows=rows, cols=cols, vals=vals,
                   hr1=hr1, hc1=hc1, hr2=hr2, hc2=hc2, out=out))
    if os.path.exists(out):
        os.remove(out)
    r = subprocess.run([HRUN, os.path.abspath(os.path.join(OUT, tag + ".hdev"))],
                       capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        print(tag, "FAILED", (r.stderr or r.stdout)[-300:])
        return None
    pts = set()
    for line in open(out):
        parts = line.strip().split(";")
        if len(parts) != 2:
            continue
        ra = [x for x in parts[0].split(",") if x]
        ca = [x for x in parts[1].split(",") if x]
        for a, b in zip(ra, ca):
            pts.add((int(a), int(b)))
    return pts


BASE = {(0, 1), (0, 7), (0, 10), (1, 18), (2, 4), (2, 14), (2, 17), (3, 8), (3, 14),
        (4, 0), (4, 4), (4, 10), (4, 19), (5, 15), (6, 2), (6, 11), (6, 12), (6, 18),
        (7, 4), (7, 17), (8, 8), (9, 10), (9, 13), (10, 5), (10, 15), (11, 1), (11, 7),
        (11, 20), (12, 1), (12, 4), (12, 10), (12, 17), (12, 20), (13, 8), (13, 14),
        (15, 5), (15, 11), (15, 14), (16, 7), (16, 20), (17, 1), (17, 17), (18, 1),
        (18, 17), (18, 20), (19, 8), (19, 14), (20, 5), (20, 11)}

if __name__ == "__main__":
    for (r1, c1, r2, c2, tag) in ((3, 0, 5, 2, "hole_s40"),      # covers seed (4,0)
                                  (0, 3, 2, 5, "hole_ns5"),      # no seed inside (rows0-2, cols3-5 has none... (2,4) IS a seed!
                                  (8, 8, 8, 8, "hole_s88")):    # single pixel hole at seed (8,8)
        h = run_hole(r1, c1, r2, c2, tag)
        print(tag, (r1, c1, r2, c2), ":", len(h) if h else None)
        if h:
            print("  gone:", sorted(BASE - h))
            print("  new: ", sorted(h - BASE))
