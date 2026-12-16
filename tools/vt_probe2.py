#!/usr/bin/env python3
"""Phase-2b var_threshold probe: coarse+refine B recovery, wide A sweep."""
import math
import os
import subprocess
import sys

HRUN = r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64\hrun.exe"
OUT = "build/acceptance/standalone-test"

B_HDEV = """<?xml version="1.0" encoding="UTF-8"?>
<hdevelop file_version="1.2" version="24.11">
<procedure name="main">
<body>
<l>gen_image_const (I, 'byte', {w}, {h})</l>
<l>set_grayval (I, {rows}, {cols}, {vals})</l>
<l>open_file ('{out}', 'output', fh)</l>
<l>for ti := {tmin} to {tmax} by 1</l>
<l>  set_grayval (I, {r}, {c}, {g0} + {delta}*ti)</l>
<l>  bestl := -1</l>
<l>  bestd := -1</l>
<l>  for ai := 0 to 400 by 1</l>
<l>    var_threshold (I, Rl, {mw}, {mh}, 0, ai, 'light')</l>
<l>    get_region_points (Rl, RR, CC)</l>
<l>    if (|RR| > 0)</l>
<l>      D := sqrt((RR-{r})*(RR-{r}) + (CC-{c})*(CC-{c}))</l>
<l>      if (min(D) == 0)</l>
<l>        bestl := ai</l>
<l>      endif</l>
<l>    endif</l>
<l>    var_threshold (I, Rd, {mw}, {mh}, 0, ai, 'dark')</l>
<l>    get_region_points (Rd, RR2, CC2)</l>
<l>    if (|RR2| > 0)</l>
<l>      D2 := sqrt((RR2-{r})*(RR2-{r}) + (CC2-{c})*(CC2-{c}))</l>
<l>      if (min(D2) == 0)</l>
<l>        bestd := ai</l>
<l>      endif</l>
<l>    endif</l>
<l>  endfor</l>
<l>  rl := -1</l>
<l>  if (bestl >= 0)</l>
<l>    rl := bestl*1000</l>
<l>    for ai2 := 0 to 100 by 1</l>
<l>      Av := (bestl*100 + ai2)*0.01</l>
<l>      var_threshold (I, Rl2, {mw}, {mh}, 0, Av, 'light')</l>
<l>      get_region_points (Rl2, RR3, CC3)</l>
<l>      if (|RR3| > 0)</l>
<l>        D3 := sqrt((RR3-{r})*(RR3-{r}) + (CC3-{c})*(CC3-{c}))</l>
<l>        if (min(D3) == 0)</l>
<l>          rl := bestl*1000 + ai2*10</l>
<l>        endif</l>
<l>      endif</l>
<l>    endfor</l>
<l>    rlx := rl</l>
<l>    for ai3 := 1 to 10 by 1</l>
<l>      Av3 := (rl + ai3)*0.001</l>
<l>      var_threshold (I, Rl3, {mw}, {mh}, 0, Av3, 'light')</l>
<l>      get_region_points (Rl3, RR5, CC5)</l>
<l>      if (|RR5| > 0)</l>
<l>        D5 := sqrt((RR5-{r})*(RR5-{r}) + (CC5-{c})*(CC5-{c}))</l>
<l>        if (min(D5) == 0)</l>
<l>          rlx := rl + ai3</l>
<l>        endif</l>
<l>      endif</l>
<l>    endfor</l>
<l>    rl := rlx</l>
<l>  endif</l>
<l>  rd := -1</l>
<l>  if (bestd >= 0)</l>
<l>    rd := bestd*1000</l>
<l>    for ai4 := 0 to 100 by 1</l>
<l>      Av2 := (bestd*100 + ai4)*0.01</l>
<l>      var_threshold (I, Rd2, {mw}, {mh}, 0, Av2, 'dark')</l>
<l>      get_region_points (Rd2, RR4, CC4)</l>
<l>      if (|RR4| > 0)</l>
<l>        D4 := sqrt((RR4-{r})*(RR4-{r}) + (CC4-{c})*(CC4-{c}))</l>
<l>        if (min(D4) == 0)</l>
<l>          rd := bestd*1000 + ai4*10</l>
<l>        endif</l>
<l>      endif</l>
<l>    endfor</l>
<l>    rdx := rd</l>
<l>    for ai5 := 1 to 10 by 1</l>
<l>      Av4 := (rd + ai5)*0.001</l>
<l>      var_threshold (I, Rd4, {mw}, {mh}, 0, Av4, 'dark')</l>
<l>      get_region_points (Rd4, RR6, CC6)</l>
<l>      if (|RR6| > 0)</l>
<l>        D6 := sqrt((RR6-{r})*(RR6-{r}) + (CC6-{c})*(CC6-{c}))</l>
<l>        if (min(D6) == 0)</l>
<l>          rdx := rd + ai5</l>
<l>        endif</l>
<l>      endif</l>
<l>    endfor</l>
<l>    rd := rdx</l>
<l>  endif</l>
<l>  fwrite_string (fh, ti + ' ' + rl + ' ' + rd)</l>
<l>  fnew_line (fh)</l>
<l>endfor</l>
<l>close_file (fh)</l>
</body>
</procedure>
</hdevelop>
"""

A_HDEV = """<?xml version="1.0" encoding="UTF-8"?>
<hdevelop file_version="1.2" version="24.11">
<procedure name="main">
<body>
<l>gen_image_const (I, 'byte', {w}, {h})</l>
<l>set_grayval (I, {rows}, {cols}, {vals})</l>
<l>open_file ('{out}', 'output', fh)</l>
<l>for si := 1 to 800 by 1</l>
<l>  Sv := si*0.01</l>
<l>  var_threshold (I, Rl, {mw}, {mh}, Sv, 0, 'light')</l>
<l>  get_region_points (Rl, RR, CC)</l>
<l>  if (|RR| > 0)</l>
<l>    D := sqrt((RR-{r})*(RR-{r}) + (CC-{c})*(CC-{c}))</l>
<l>    ml := (min(D) == 0)</l>
<l>  else</l>
<l>    ml := 0</l>
<l>  endif</l>
<l>  var_threshold (I, Rd, {mw}, {mh}, Sv, 0, 'dark')</l>
<l>  get_region_points (Rd, RR2, CC2)</l>
<l>  if (|RR2| > 0)</l>
<l>    D2 := sqrt((RR2-{r})*(RR2-{r}) + (CC2-{c})*(CC2-{c}))</l>
<l>    md := (min(D2) == 0)</l>
<l>  else</l>
<l>    md := 0</l>
<l>  endif</l>
<l>  fwrite_string (fh, si + ' ' + ml + ' ' + md)</l>
<l>  fnew_line (fh)</l>
<l>endfor</l>
<l>close_file (fh)</l>
</body>
</procedure>
</hdevelop>
"""


def gray_init(w, h):
    import random
    rnd = random.Random(20261123)
    return [[rnd.randint(0, 255) for c in range(w)] for r in range(h)]


def run_hdev(name, body):
    path = os.path.join(OUT, name)
    with open(path, "w") as fp:
        fp.write(body)
    r = subprocess.run([HRUN, os.path.abspath(path)],
                       capture_output=True, text=True, timeout=900)
    if r.returncode != 0:
        sys.stderr.write("hrun failed %s:\n%s\n" % (name, r.stderr[-1500:]))
        sys.exit(1)


def main():
    w = h = 12
    mw = mh = int(sys.argv[1]) if len(sys.argv) > 1 else 5
    gray = gray_init(w, h)
    rows = "[" + ",".join(str(r) for r in range(h) for c in range(w)) + "]"
    cols = "[" + ",".join(str(c) for r in range(h) for c in range(w)) + "]"
    vals = "[" + ",".join(str(gray[r][c]) for r in range(h) for c in range(w)) + "]"

    rad = mw // 2
    pixels = [(r, c) for r in range(rad, 12 - rad) for c in range(rad, 12 - rad)]

    for r, c in pixels:
        g0 = gray[r][c]
        delta = mw * mh
        tmin = max(-6, math.ceil(-g0 / float(delta)))
        tmax = min(6, math.floor((255 - g0) / float(delta)))
        tag = "vtb7" if mw == 7 else "vtb"
        outp = os.path.abspath(os.path.join(OUT, "%s_%d_%d.txt" % (tag, r, c))).replace("\\", "/")
        if os.path.exists(outp):
            os.remove(outp)
        run_hdev("%s_%d_%d.hdev" % (tag, r, c), B_HDEV.format(
            w=w, h=h, rows=rows, cols=cols, vals=vals, out=outp,
            r=r, c=c, g0=g0, tmin=tmin, tmax=tmax, mw=mw, mh=mh, delta=delta))
        print("B done", r, c, flush=True)

    for r, c in pixels:
        outp = os.path.abspath(os.path.join(OUT, "vta_%d_%d.txt" % (r, c))).replace("\\", "/")
        if os.path.exists(outp):
            os.remove(outp)
        run_hdev("vta_%d_%d.hdev" % (r, c), A_HDEV.format(
            w=w, h=h, rows=rows, cols=cols, vals=vals, out=outp,
            r=r, c=c, mw=mw, mh=mh))
        print("A done", r, c, flush=True)


if __name__ == "__main__":
    main()
