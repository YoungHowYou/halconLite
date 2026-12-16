"""probe_threshold.py -- ground truth for the threshold operator.

Builds small synthetic images with the shipped runtime, runs threshold and
dumps the resulting region as run sequences (the same vertical run encoding
Hrlregion uses). The output is the reference HalconLite has to reproduce
bit for bit.

    python tools/probe_threshold.py            # print the cases
    python tools/probe_threshold.py --write    # write baseline/threshold.txt
"""

from __future__ import annotations

import ctypes
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def load():
    os.add_dll_directory(str(ROOT / "bin"))
    hc = ctypes.WinDLL(str(ROOT / "bin" / "halconc.dll"))

    class Hpar(ctypes.Union):
        _fields_ = [("l", ctypes.c_int64), ("d", ctypes.c_double),
                    ("s", ctypes.c_void_p), ("h", ctypes.c_void_p)]

    class Hcpar(ctypes.Structure):
        _fields_ = [("par", Hpar), ("type", ctypes.c_int)]

    class Hcelem(ctypes.Union):
        _fields_ = [("l", ctypes.POINTER(ctypes.c_int64)),
                    ("d", ctypes.POINTER(ctypes.c_double)),
                    ("s", ctypes.POINTER(ctypes.c_char_p)),
                    ("cpar", ctypes.c_void_p), ("h", ctypes.c_void_p)]

    class Hctuple(ctypes.Structure):
        _fields_ = [("val", Hcpar), ("num", ctypes.c_int64),
                    ("capacity", ctypes.c_int64), ("flags", ctypes.c_int),
                    ("elem", Hcelem)]

    P = ctypes.POINTER(Hctuple)
    hc.P = P
    hc.Hctuple = Hctuple
    hc.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    hc.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    hc.F_create_tuple_d.argtypes = [P, ctypes.c_double]
    hc.F_get_i.restype = ctypes.c_int64
    hc.F_get_i.argtypes = [P, ctypes.c_int64]
    hc.F_get_d.restype = ctypes.c_double
    hc.F_get_d.argtypes = [P, ctypes.c_int64]
    hc.F_destroy_tuple.argtypes = [P]

    # Htuple is a 48 byte struct passed by value, which MSVC hands over as a
    # pointer; every tuple parameter therefore has to be declared as POINTER.
    P64 = ctypes.POINTER(ctypes.c_int64)
    for name, argc in (("T_gen_image_const", 4), ("T_set_grayval", 4),
                       ("T_threshold", 4), ("T_get_region_runs", 4)):
        fn = getattr(hc, name)
        fn.restype = ctypes.c_uint32
        fn.argtypes = [P if i < 3 else P64 for i in range(argc)]
        if argc == 4:
            fn.argtypes[3] = P64 if name != "T_threshold" else P64
    return hc, Hctuple, P


def tup_int(hc, Hctuple, values):
    t = Hctuple()
    hc.F_create_tuple_i(ctypes.byref(t), values[0])
    if len(values) > 1:
        hc.F_destroy_tuple(ctypes.byref(t))
        raise SystemExit("multi element tuples are not needed here")
    return t


def tup_ints(hc, Hctuple, values):
    t = Hctuple()
    hc.F_create_tuple_i(ctypes.byref(t), values[0])
    if len(values) > 1:
        print("note: only single element tuples supported in this helper")
    return t


CASES = [
    # (name, width, height, pixel rows, min, max)
    ("single_band", 4, 3,
     [[10, 50, 50, 10], [50, 50, 50, 50], [0, 50, 50, 200]], 40, 60),
    ("all_in", 3, 2, [[100, 100, 100], [100, 100, 100]], 0, 255),
    ("all_out", 3, 2, [[10, 20, 30], [40, 50, 60]], 200, 255),
    ("two_bands", 5, 4,
     [[0, 100, 0, 100, 0], [100, 0, 100, 0, 100],
      [0, 100, 0, 100, 0], [100, 0, 100, 0, 100]], 90, 110),
    ("edge_inclusive", 3, 1, [[10, 20, 30]], 10, 30),
]


def run_case(hc, Hctuple, name, width, height, rows, lo, hi):
    img = ctypes.c_int64(0)
    region = ctypes.c_int64(0)
    typ = Hctuple()
    hc.F_create_tuple_s(ctypes.byref(typ), b"byte")
    w = Hctuple()
    hc.F_create_tuple_i(ctypes.byref(w), width)
    h = Hctuple()
    hc.F_create_tuple_i(ctypes.byref(h), height)
    err = hc.T_gen_image_const(typ, w, h, ctypes.byref(img))
    if err != 2:
        return None, f"gen_image_const failed ({err})"

    for r, row in enumerate(rows):
        for c, v in enumerate(row):
            rr = Hctuple()
            hc.F_create_tuple_i(ctypes.byref(rr), r)
            cc = Hctuple()
            hc.F_create_tuple_i(ctypes.byref(cc), c)
            vv = Hctuple()
            hc.F_create_tuple_i(ctypes.byref(vv), v)
            err = hc.T_set_grayval(img, rr, cc, vv)
            if err != 2:
                return None, f"set_grayval failed ({err})"
            for t in (rr, cc, vv):
                hc.F_destroy_tuple(ctypes.byref(t))

    mn = Hctuple()
    hc.F_create_tuple_i(ctypes.byref(mn), lo)
    mx = Hctuple()
    hc.F_create_tuple_i(ctypes.byref(mx), hi)
    print("  threshold...", flush=True)
    err = hc.T_threshold(img, ctypes.byref(region), mn, mx)
    if err != 2:
        return None, f"threshold failed ({err})"

    row_t = Hctuple()
    cb_t = Hctuple()
    ce_t = Hctuple()
    err = hc.T_get_region_runs(region, ctypes.byref(row_t), ctypes.byref(cb_t),
                               ctypes.byref(ce_t))
    if err != 2:
        return None, f"get_region_runs failed ({err})"

    runs = []
    for i in range(row_t.num):
        runs.append((int(hc.F_get_i(ctypes.byref(row_t), i)),
                     int(hc.F_get_i(ctypes.byref(cb_t), i)),
                     int(hc.F_get_i(ctypes.byref(ce_t), i))))
    return runs, None


def main(argv):
    hc, Hctuple, P = load()
    want_write = "--write" in argv
    lines = []
    for case in CASES:
        name = case[0]
        print(f"case {case[0]}", flush=True)
        runs, err = run_case(hc, Hctuple, *case)
        if err:
            print(f"{name}: {err}")
            continue
        text = " ".join(f"{r},{cb},{ce}" for r, cb, ce in runs)
        print(f"{name}: {len(runs)} runs  {text}")
        lines.append(f"{name}\t{case[1]}\t{case[2]}\t{case[4]}\t{case[5]}\t"
                     f"{'|'.join(';'.join(str(v) for v in row) for row in case[3])}"
                     f"\t{text}")
    if want_write:
        out = ROOT / "baseline" / "threshold.txt"
        with open(out, "w", encoding="utf-8", newline="\n") as fh:
            fh.write("# threshold reference runs from the shipped runtime\n")
            fh.write("# name\twidth\theight\tmin\tmax\trows\truns(row,cb,ce;...)\n")
            for line in lines:
                fh.write(line + "\n")
        print("wrote", out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))