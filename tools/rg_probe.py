#!/usr/bin/env python3
"""regiongrowing black-box probes: seed grid, connectivity, mean rule, MinSize.

Runs the official hrun on a generated .hdev that calls regiongrowing with the
given parameters and dumps every output region's runs. The analyzer (caller)
reconstructs the label map and answers the probe question.
"""
import os
import subprocess

HRUN = r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64\hrun.exe"
OUT = "build/acceptance/standalone-test"

HDEV = """<?xml version="1.0" encoding="UTF-8"?>
<hdevelop file_version="1.2" version="24.11">
<procedure name="main">
<body>
<l>gen_image_const (I, 'byte', {w}, {h})</l>
<l>set_grayval (I, {rows}, {cols}, {vals})</l>
<l>regiongrowing (I, R, {row}, {col}, {tol}, {minsize})</l>
<l>count_obj (R, N)</l>
<l>open_file ('{out}', 'output', fh)</l>
<l>for i := 1 to N by 1</l>
<l>  select_obj (R, Ri, i)</l>
<l>  get_region_runs (Ri, RR, CB, CE)</l>
<l>  fwrite_string (fh, i + ':')</l>
<l>  fwrite_string (fh, RR + ',')</l>
<l>  fwrite_string (fh, ';')</l>
<l>  fwrite_string (fh, CB + ',')</l>
<l>  fwrite_string (fh, ';')</l>
<l>  fwrite_string (fh, CE + ',')</l>
<l>  fnew_line (fh)</l>
<l>endfor</l>
<l>close_file (fh)</l>
</body>
</procedure>
</hdevelop>
"""


def run(gray, row, col, tol, minsize, tag):
    h = len(gray)
    w = len(gray[0])
    rows = "[" + ",".join(str(r) for r in range(h) for c in range(w)) + "]"
    cols = "[" + ",".join(str(c) for r in range(h) for c in range(w)) + "]"
    vals = "[" + ",".join(str(gray[r][c]) for r in range(h) for c in range(w)) + "]"
    out = os.path.abspath(os.path.join(OUT, "rgp_" + tag + ".txt")).replace("\\", "/")
    body = HDEV.format(w=w, h=h, rows=rows, cols=cols, vals=vals,
                       row=row, col=col, tol=repr(float(tol)), minsize=minsize, out=out)
    path = os.path.join(OUT, "rgp_" + tag + ".hdev")
    with open(path, "w") as fp:
        fp.write(body)
    if os.path.exists(out):
        os.remove(out)
    r = subprocess.run([HRUN, os.path.abspath(path)],
                       capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        raise RuntimeError("hrun failed: %s" % r.stderr[-500:])
    regions = []
    with open(out) as fp:
        for line in fp:
            line = line.strip()
            if not line:
                continue
            segs = line.split(";")
            rr = [int(x) for x in segs[0].split(":")[1].split(",") if x != ""]
            cb = [int(x) for x in segs[1].split(",") if x != ""]
            ce = [int(x) for x in segs[2].split(",") if x != ""]
            pts = set()
            for r0, c0, c1 in zip(rr, cb, ce):
                for c in range(c0, c1 + 1):
                    pts.add((r0, c))
            regions.append(pts)
    return regions


def show(regions, h, w):
    grid = [["." for c in range(w)] for r in range(h)]
    chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    for i, reg in enumerate(regions):
        ch = chars[i % len(chars)]
        for (r, c) in reg:
            grid[r][c] = ch
    return "\n".join(" ".join(row) for row in grid)


if __name__ == "__main__":
    # P1: seed grid + connectivity + competition with Tol=0 on a two-level image
    g = [[50] * 10 for _ in range(10)]
    for r in range(10):
        for c in range(10):
            if (r // 3 + c // 3) % 2 == 0:
                g[r][c] = 50
            else:
                g[r][c] = 100
    regs = run(g, 2, 2, 0, 1, "p1")
    print("P1 checkerboard 3-blocks, Row=Col=2, Tol=0, MinSize=1: %d regions" % len(regs))
    print(show(regs, 10, 10))
