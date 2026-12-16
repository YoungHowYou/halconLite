"""dump_operator_cnames.py -- dump the per operator implementation names.

T_get_param_num (operator 1112) answers with the C function name of the
operator implementation plus the parameter counts and the operator kind:

    CName    -> ['CSIPThreshold']        (one element)
    InpObj   -> [1]  OutpObj -> [1]  InpCtrl -> [2]  OutpCtrl -> [0]
    Type     -> ['system']

    python tools/dump_operator_cnames.py

Writes baseline/operator_cnames.txt:
    opid \t name \t cname \t num_in_obj \t num_out_obj \t num_in_ctrl
         \t num_out_ctrl \t kind
"""

from __future__ import annotations

import ctypes
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from probe_opinfo import load  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_get_s.restype = ctypes.c_char_p
    lib.F_get_s.argtypes = [P, ctypes.c_int64]
    lib.F_get_i.restype = ctypes.c_int64
    lib.F_get_i.argtypes = [P, ctypes.c_int64]

    pattern = Hctuple()
    names = Hctuple()
    lib.F_create_tuple_s(ctypes.byref(pattern), b"")
    if lib.T_get_operator_name(ctypes.byref(pattern), ctypes.byref(names)) != 2:
        print("T_get_operator_name failed")
        return 1
    count = names.num
    print("operators:", count)

    f = lib.T_get_param_num
    f.restype = ctypes.c_uint32
    f.argtypes = [P] * 7

    def s0(t) -> str:
        if t.num == 0 or t.val.type != 4:
            return ""
        return lib.F_get_s(ctypes.byref(t), 0).decode("latin1")

    def i0(t) -> int:
        if t.num == 0:
            return -1
        return int(lib.F_get_i(ctypes.byref(t), 0))

    out = ROOT / "baseline" / "operator_cnames.txt"
    bad = 0
    with open(out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# operator implementation names from get_param_num (1112)\n")
        fh.write("# opid\tname\tcname\tnum_in_obj\tnum_out_obj\tnum_in_ctrl"
                 "\tnum_out_ctrl\tkind\n")
        for i in range(count):
            opname = lib.F_get_s(ctypes.byref(names), i).decode("latin1")
            t = Hctuple()
            lib.F_create_tuple_s(ctypes.byref(t), opname.encode())
            a = Hctuple()
            b = Hctuple()
            c = Hctuple()
            d = Hctuple()
            e = Hctuple()
            g = Hctuple()
            err = f(ctypes.byref(t), ctypes.byref(a), ctypes.byref(b),
                    ctypes.byref(c), ctypes.byref(d), ctypes.byref(e),
                    ctypes.byref(g))
            lib.F_destroy_tuple(ctypes.byref(t))
            if err != 2:
                bad += 1
            fh.write(f"{i}\t{opname}\t{s0(a)}\t{i0(b)}\t{i0(c)}\t{i0(d)}"
                     f"\t{i0(e)}\t{s0(g)}\n")
            if i and i % 500 == 0:
                print("  ...", i)
    print("wrote", out, "failed operators:", bad)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())