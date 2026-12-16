"""probe_cvttype.py -- convert_image_type pixel answers from one halcon.dll.

Both the shipped runtime and this build can be measured, but never in the same
process: the two binaries share a module name, so the loader reuses whichever
was opened first. Run this once per directory and compare the two outputs.

    python tools/probe_cvttype.py --bin bin
    python tools/probe_cvttype.py --bin build/tests
"""
from __future__ import annotations
import argparse
import ctypes
import os
from pathlib import Path

VALS = [-5.0, -0.5, 0.5, 1.5, 2.5, 254.6, 300.0, 0.4999, -0.4999]
TYPES = ["byte", "int1", "int2", "uint2", "int4", "int8", "real",
         "direction", "cyclic"]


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


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--bin", required=True, help="directory holding halcon.dll")
    ap.add_argument("--source", default="real")
    args = ap.parse_args()

    d = Path(args.bin).resolve()
    os.add_dll_directory(str(d))
    hc = ctypes.WinDLL(str(d / "halconc.dll"))
    ctypes.WinDLL(str(d / "halcon.dll"))

    P = ctypes.POINTER(Hctuple)
    Hobj = ctypes.c_void_p
    hc.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    hc.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    hc.F_create_tuple_d.argtypes = [P, ctypes.c_double]
    hc.F_get_i.argtypes = [P, ctypes.c_int64]
    hc.F_get_i.restype = ctypes.c_int64
    hc.F_get_d.argtypes = [P, ctypes.c_int64]
    hc.F_get_d.restype = ctypes.c_double

    def S(v):
        t = Hctuple()
        hc.F_create_tuple_s(ctypes.byref(t), str(v).encode())
        return t

    def I(v):
        t = Hctuple()
        hc.F_create_tuple_i(ctypes.byref(t), v)
        return t

    def D(v):
        t = Hctuple()
        hc.F_create_tuple_d(ctypes.byref(t), v)
        return t

    img = Hobj()
    f = hc.T_gen_image_const
    f.restype = ctypes.c_uint32
    f.argtypes = [ctypes.POINTER(Hobj), P, P, P]
    rc = f(ctypes.byref(img), S(args.source), I(len(VALS)), I(1))
    if rc != 2:
        print("gen_image_const rc=%d" % rc)
        return 1
    fs = hc.T_set_grayval
    fs.restype = ctypes.c_uint32
    fs.argtypes = [Hobj, P, P, P]
    for i, v in enumerate(VALS):
        fs(img, I(0), I(i), D(v))

    fc = hc.T_convert_image_type
    fc.restype = ctypes.c_uint32
    fc.argtypes = [Hobj, ctypes.POINTER(Hobj), P]
    fg = hc.T_get_grayval
    fg.restype = ctypes.c_uint32
    fg.argtypes = [Hobj, P, P, P]

    for tgt in TYPES:
        out = Hobj()
        rc = fc(img, ctypes.byref(out), S(tgt))
        if rc != 2:
            print("%-10s rc=%d" % (tgt, rc))
            continue
        got = []
        for i in range(len(VALS)):
            vv = Hctuple()
            rc2 = fg(out, ctypes.byref(I(0)), ctypes.byref(I(i)),
                     ctypes.byref(vv))
            if rc2 != 2 or vv.num == 0:
                got.append("rc%d" % rc2)
                continue
            if vv.val.type == 1:
                got.append("%d" % hc.F_get_i(ctypes.byref(vv), 0))
            elif vv.val.type == 2:
                got.append("%.10g" % hc.F_get_d(ctypes.byref(vv), 0))
            else:
                got.append("type%d" % vv.val.type)
        print("%-10s %s" % (tgt, " ".join(got)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())