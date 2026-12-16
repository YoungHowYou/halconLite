#!/usr/bin/env python3
"""End-to-end var_threshold acceptance: official vs HalconLite pixel-exact."""
import os
import random
import subprocess
import sys

HRUN = r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64\hrun.exe"
LITERUN = os.path.abspath("build/acceptance/bin/literun.exe")
OUT = "build/acceptance/standalone-test"

HDEV = """<?xml version="1.0" encoding="UTF-8"?>
<hdevelop file_version="1.2" version="24.11">
<procedure name="main">
<body>
<l>gen_image_const (I, 'byte', {w}, {h})</l>
<l>set_grayval (I, {rows}, {cols}, {vals})</l>
<l>MW := {masks}</l>
<l>SC := [0.0, 0.5, 1.0, 2.0, -0.5]</l>
<l>AB := [0, 5, 20, 100, 2.5]</l>
<l>MD := ['light', 'dark', 'equal', 'not_equal']</l>
<l>open_file ('{out}', 'output', fh)</l>
<l>for mi := 0 to |MW|-1 by 1</l>
<l>  for si := 0 to |SC|-1 by 1</l>
<l>    for ai := 0 to |AB|-1 by 1</l>
<l>      for di := 0 to |MD|-1 by 1</l>
<l>        var_threshold (I, R, MW[mi], MW[mi], SC[si], AB[ai], MD[di])</l>
<l>        get_region_points (R, RR, CC)</l>
<l>        fwrite_string (fh, mi + ' ' + si + ' ' + ai + ' ' + di + ' |')</l>
<l>        fwrite_string (fh, RR + ',')</l>
<l>        fwrite_string (fh, ';')</l>
<l>        fwrite_string (fh, CC + ',')</l>
<l>        fnew_line (fh)</l>
<l>      endfor</l>
<l>    endfor</l>
<l>  endfor</l>
<l>endfor</l>
<l>close_file (fh)</l>
</body>
</procedure>
</hdevelop>
"""

REAL_HDEV = """<?xml version="1.0" encoding="UTF-8"?>
<hdevelop file_version="1.2" version="24.11">
<procedure name="main">
<body>
<l>gen_image_const (I, 'real', {w}, {h})</l>
<l>set_grayval (I, {rows}, {cols}, {vals})</l>
<l>SC := [0.0, 0.5, 1.0, 2.0]</l>
<l>AB := [0, 5, 20, 2.5]</l>
<l>open_file ('{out}', 'output', fh)</l>
<l>for si := 0 to |SC|-1 by 1</l>
<l>  for ai := 0 to |AB|-1 by 1</l>
<l>    var_threshold (I, R, 5, 5, SC[si], AB[ai], 'light')</l>
<l>    get_region_points (R, RR, CC)</l>
<l>    fwrite_string (fh, si + ' ' + ai + ' |')</l>
<l>    fwrite_string (fh, RR + ',')</l>
<l>    fwrite_string (fh, ';')</l>
<l>    fwrite_string (fh, CC + ',')</l>
<l>    fnew_line (fh)</l>
<l>  endfor</l>
<l>endfor</l>
<l>close_file (fh)</l>
</body>
</procedure>
</hdevelop>
"""


def run_one(name, hdev, w, h, gray):
    rows = "[" + ",".join(str(r) for r in range(h) for c in range(w)) + "]"
    cols = "[" + ",".join(str(c) for r in range(h) for c in range(w)) + "]"
    vals = "[" + ",".join(
        (repr(float(gray[r][c])) if isinstance(gray[r][c], float) else str(gray[r][c]))
        for r in range(h) for c in range(w)) + "]"
    masks = "[5, 7, 4, 1]" if min(w, h) < 15 else "[5, 7, 15, 4, 1]"
    results = {}
    for tag, exe in (("off", HRUN), ("our", LITERUN)):
        outp = os.path.join(OUT, name + "." + tag + ".txt")
        if os.path.exists(outp):
            os.remove(outp)
        body = hdev.format(w=w, h=h, rows=rows, cols=cols, vals=vals, masks=masks,
                           out=os.path.abspath(outp).replace("\\", "/"))
        path = os.path.join(OUT, name + "." + tag + ".hdev")
        with open(path, "w") as fp:
            fp.write(body)
        r = subprocess.run([exe, os.path.abspath(path)],
                           capture_output=True, text=True, timeout=600)
        if r.returncode != 0:
            print("%s: %s FAILED:\n%s" % (name, tag, r.stderr[-800:]))
            return False
        with open(outp, encoding="utf-8", errors="replace") as fp:
            results[tag] = fp.read()
    if results["off"] == results["our"]:
        print("%s: MATCH" % name)
        return True
    off = results["off"].splitlines()
    our = results["our"].splitlines()
    n_diff = 0
    for lo, lr in zip(off, our):
        if lo != lr:
            n_diff += 1
            if n_diff <= 3:
                po = lo.split("|")
                pr = lr.split("|")
                por = po[1].split(",")[:-1] if len(po) > 1 else []
                poc = po[2].split(",")[:-1] if len(po) > 2 else []
                prr = pr[1].split(",")[:-1] if len(pr) > 1 else []
                prc = pr[2].split(",")[:-1] if len(pr) > 2 else []
                so = set(zip(por, poc))
                sr = set(zip(prr, prc))
                print("  DIFF %s: off-only %d px, our-only %d px" %
                      (po[0].strip(), len(so - sr), len(sr - so)))
    print("%s: DIFF in %d/%d combos" % (name, n_diff, len(off)))
    return False


def main():
    rnd = random.Random(97)
    for w, h in ((12, 12), (32, 24)):
        gray = [[rnd.randint(0, 255) for c in range(w)] for r in range(h)]
        run_one("vte_%dx%d" % (w, h), HDEV, w, h, gray)
    rnd = random.Random(98)
    gray = [[round(rnd.uniform(0, 255), 3) for c in range(16)] for r in range(16)]
    run_one("vte_real", REAL_HDEV, 16, 16, gray)
    rnd = random.Random(99)
    gray = [[rnd.randint(-32768, 32767) for c in range(16)] for r in range(16)]
    run_one("vte_int2", HDEV, 16, 16, gray)
    rnd = random.Random(100)
    gray = [[rnd.randint(0, 65535) for c in range(16)] for r in range(16)]
    run_one("vte_uint2", HDEV, 16, 16, gray)
    rnd = random.Random(101)
    gray = [[rnd.randint(-10**9, 10**9) for c in range(16)] for r in range(16)]
    run_one("vte_int4", HDEV, 16, 16, gray)


if __name__ == "__main__":
    main()
