#!/usr/bin/env python3
"""Black-box probe for official var_threshold internals.

Recovers per-pixel B (mean buffer) and A (deviation buffer) by exploiting the
verified selection rule (light mode): g >= B + lim, lim = max(Abs, A*0.5*scale).

Pass 1 (scale=0):   lim = Abs        -> sweep Abs, selected iff g >= B + Abs
Pass 2 (Abs=0):     lim = A*0.5*scale -> sweep scale, selected iff g >= B + A*0.5*scale

Output: probe images (png via official? no - use hdev gen_image_const + set_grayval)
and per-pixel recovered B/A dumped as text for hypothesis fitting.
"""
import os
import subprocess
import sys

HRUN = r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64\hrun.exe"
OUT = "build/acceptance/standalone-test"

HDEV_TMPL = """<?xml version="1.0" encoding="UTF-8"?>
<hdevelop file_version="1.2" version="24.11">
<procedure name="main">
<body>
<l>gen_image_const (I, 'byte', {w}, {h})</l>
<l>set_grayval (I, {rows}, {cols}, {vals})</l>
<l>Vals := {sweep}</l>
<l>for idx := 0 to |Vals|-1 by 1</l>
<l>  var_threshold (I, R, {mw}, {mh}, {fixed}, Vals[idx], '{mode}')</l>
<l>  get_region_points (R, RR, CC)</l>
<l>  open_file ('{tag}_' + idx$'03d' + '.txt', 'output', fh)</l>
<l>  fwrite_string (fh, RR + ';')</l>
<l>  fnew_line (fh)</l>
<l>  fwrite_string (fh, CC + ';')</l>
<l>  fnew_line (fh)</l>
<l>  close_file (fh)</l>
<l>endfor</l>
</body>
</procedure>
</hdevelop>
"""


def write_image_hdev(path, w, h, gray):
    rows, cols, vals = [], [], []
    for r in range(h):
        for c in range(w):
            rows.append(r)
            cols.append(c)
            vals.append(gray[r][c])
    return HDEV_TMPL.format(
        w=w, h=h,
        rows="[" + ",".join(map(str, rows)) + "]",
        cols="[" + ",".join(map(str, cols)) + "]",
        vals="[" + ",".join(map(str, vals)) + "]",
        sweep="{SWEEP}", fixed="{FIXED}", mw="{MW}", mh="{MH}",
        tag=os.path.abspath(os.path.join(OUT, "{TAG}")).replace("\\", "/"),
    )


def fmt_tuple(vals):
    def f(v):
        s = repr(float(v))
        return s
    return "[" + ",".join(f(v) for v in vals) + "]"


def run_probe(tag, w, h, gray, mw, mh, sweep, fixed, mode="light"):
    path = os.path.join(OUT, "vtp_%s.hdev" % tag)
    rows, cols, vals = [], [], []
    for r in range(h):
        for c in range(w):
            rows.append(r)
            cols.append(c)
            vals.append(gray[r][c])
    body = HDEV_TMPL.format(
        w=w, h=h,
        rows="[" + ",".join(map(str, rows)) + "]",
        cols="[" + ",".join(map(str, cols)) + "]",
        vals="[" + ",".join(map(str, vals)) + "]",
        sweep=fmt_tuple(sweep), fixed=repr(float(fixed)),
        mw=mw, mh=mh, mode=mode,
        tag=os.path.abspath(os.path.join(OUT, "vtp_" + tag)).replace("\\", "/"),
    )
    with open(path, "w") as fp:
        fp.write(body)
    for i in range(len(sweep)):
        p = os.path.join(OUT, "vtp_%s_%03d.txt" % (tag, i))
        if os.path.exists(p):
            os.remove(p)
    r = subprocess.run([HRUN, os.path.abspath(path)],
                       capture_output=True, text=True, timeout=300)
    if r.returncode != 0:
        sys.stderr.write("hrun failed: %s\n%s\n" % (tag, r.stderr[-2000:]))
        sys.exit(1)
    sel = []
    for i in range(len(sweep)):
        p = os.path.join(OUT, "vtp_%s_%03d.txt" % (tag, i))
        with open(p) as fp:
            lines = fp.read().splitlines()
        rr = [int(x) for x in lines[0].split(";") if x != ""]
        cc = [int(x) for x in lines[1].split(";") if x != ""]
        sel.append(set(zip(rr, cc)))
    return sel


def recover_b(gray, sel_light, sel_dark, sweep):
    h = len(gray)
    w = len(gray[0])
    Blo = [[None] * w for _ in range(h)]
    Bhi = [[None] * w for _ in range(h)]
    for r in range(h):
        for c in range(w):
            g = gray[r][c]
            maxl = None
            for a, s in zip(sweep, sel_light):
                if (r, c) in s:
                    maxl = a
            maxd = None
            for a, s in zip(sweep, sel_dark):
                if (r, c) in s:
                    maxd = a
            # light: selected iff g >= B + a  ->  B <= g - a
            # dark:  selected iff g <= B - a  ->  B >= g + a
            hi = (g - maxl) if maxl is not None else None
            lo = (g + maxd) if maxd is not None else None
            Blo[r][c] = lo
            Bhi[r][c] = hi
    return Blo, Bhi


def recover_a(gray, B, sel_scale, sweep):
    h = len(gray)
    w = len(gray[0])
    A = [[None] * w for _ in range(h)]
    for r in range(h):
        for c in range(w):
            g = gray[r][c]
            b = B[r][c]
            if b is None:
                continue
            d = g - b
            ms = None
            for s, sel in zip(sweep, sel_scale):
                if (r, c) in sel:
                    ms = s
            if ms is None or ms == 0:
                A[r][c] = 0.0 if d <= 0 else None
            else:
                A[r][c] = 2.0 * d / ms
    return A


def main():
    w = h = 12
    gray = [[min(255, max(0, 100 + 5 * c - 7 * r + ((r * c) % 3))) for c in range(w)]
            for r in range(h)]
    mw = mh = 5

    abs_sweep = [round(0.05 * i, 2) for i in range(0, 81)]
    sel = run_probe("abs", w, h, gray, mw, mh, abs_sweep, 0.0)
    seld = run_probe("absd", w, h, gray, mw, mh, abs_sweep, 0.0, mode="dark")
    Blo, Bhi = recover_b(gray, sel, seld, abs_sweep)

    # per-pixel B estimate: midpoint of [lo, hi] bracket
    B = [[None if Blo[r][c] is None or Bhi[r][c] is None
          else (Blo[r][c] + Bhi[r][c]) / 2.0 for c in range(w)] for r in range(h)]

    scale_sweep = [round(0.05 * i, 2) for i in range(1, 81)]
    sel2 = run_probe("scale", w, h, gray, mw, mh, scale_sweep, 0.0)
    A = recover_a(gray, B, sel2, scale_sweep)

    import io
    with io.open(os.path.join(OUT, "vt_recovered.txt"), "w", encoding="utf-8") as fp:
        fp.write("gray:\n")
        for row in gray:
            fp.write(" ".join("%3d" % v for v in row) + "\n")
        fp.write("\nB bracket [lo,hi] (midpoint = estimate):\n")
        for r in range(h):
            fp.write("  ".join(
                ("[%6.2f,%6.2f]" % (Blo[r][c], Bhi[r][c]))
                if Blo[r][c] is not None and Bhi[r][c] is not None
                else "(lo=%s hi=%s)" % (Blo[r][c], Bhi[r][c])
                for c in range(w)) + "\n")
        fp.write("\nB (midpoint):\n")
        for row in B:
            fp.write(" ".join(("%6.2f" % v) if v is not None else "  None" for v in row) + "\n")
        fp.write("\nA (recovered, 2*(g-B)/max selected scale):\n")
        for row in A:
            fp.write(" ".join(("%6.2f" % v) if v is not None else "  None" for v in row) + "\n")

    print("recovered ->", os.path.join(OUT, "vt_recovered.txt"))


if __name__ == "__main__":
    main()
