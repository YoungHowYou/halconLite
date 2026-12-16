"""dump_operator_types.py -- dump the authoritative parameter types.

HOIGet_InpCtrlParType / HOIGet_OutpCtrlParType do not agree with what the
get_param_types operator (1111) actually returns (e.g. gen_contour_nurbs_xld
reports no output control parameters through HOIGet but the operator answers
three "real tuple" entries). Since the operator is what T_get_param_types
exposes, its answers are the contract we have to reproduce, so this tool dumps
them directly for all 2312 operators.

    python tools/dump_operator_types.py

Writes baseline/operator_types.txt:
    opid \t name \t in_type_names \t out_type_names      ('|' separated)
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
    f = lib.T_get_param_types
    f.restype = ctypes.c_uint32
    f.argtypes = [P, P, P]

    pattern = Hctuple()
    names = Hctuple()
    lib.F_create_tuple_s(ctypes.byref(pattern), b"")
    if lib.T_get_operator_name(ctypes.byref(pattern), ctypes.byref(names)) != 2:
        print("T_get_operator_name failed")
        return 1
    count = names.num
    print("operators:", count)

    def name_at(i: int) -> str:
        return lib.F_get_s(ctypes.byref(names), i).decode("latin1")

    def types_of(opname: str):
        t = Hctuple()
        lib.F_create_tuple_s(ctypes.byref(t), opname.encode())
        ic = Hctuple()
        oc = Hctuple()
        err = f(ctypes.byref(t), ctypes.byref(ic), ctypes.byref(oc))
        lib.F_destroy_tuple(ctypes.byref(t))
        if err != 2:
            return err, [], []
        ins = [lib.F_get_s(ctypes.byref(ic), i).decode("latin1")
               for i in range(ic.num)]
        outs = [lib.F_get_s(ctypes.byref(oc), i).decode("latin1")
                for i in range(oc.num)]
        return err, ins, outs

    out = ROOT / "baseline" / "operator_types.txt"
    bad = 0
    with open(out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# operator parameter types as reported by get_param_types (1111)\n")
        fh.write("# opid\tname\tin_type_names\tout_type_names\n")
        for i in range(count):
            opname = name_at(i)
            err, ins, outs = types_of(opname)
            if err != 2:
                bad += 1
            fh.write(f"{i}\t{opname}\t{'|'.join(ins)}\t{'|'.join(outs)}\n")
            if i and i % 500 == 0:
                print("  ...", i)
    print("wrote", out, "failed operators:", bad)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())