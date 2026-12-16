"""Disassemble exported functions of a PE image by symbol name or address.

Reverse engineering aid, not a build dependency. It exists because the shipped
halcon.dll (85 MB) does not fit inside Ghidra's default startup budget, while a
targeted linear sweep of one exported function is instant. Names, addresses and
section layout come from the same zero dependency reader as the baseline tools;
only the disassembler needs Capstone:

    python -m pip install capstone
    python tools/disasm_exports.py bin/halcon.dll HctGetL
    python tools/disasm_exports.py bin/halcon.dll --address 0x180876140 --count 80
    python tools/disasm_exports.py bin/halcon.dll HctSetS --raw > set_s.asm

Output is the raw instruction listing; nothing is normalised or interpreted.
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pe_reader import PE


def export_rvas(pe: PE) -> dict:
    rva, size = pe._dir(0)
    if not rva:
        return {}
    off = pe.rva_to_off(rva)
    (_flags, _ts, _maj, _min, _name, _base, _nfuncs, nnames,
     afuncs, anames, aords) = struct.unpack_from("<IIHHIIIIIII", pe.data, off)
    if not nnames:
        return {}
    fn_tbl = pe.rva_to_off(afuncs)
    nm_tbl = pe.rva_to_off(anames)
    or_tbl = pe.rva_to_off(aords)
    out = {}
    for i in range(nnames):
        name = pe._cstr(pe.rva_to_off(struct.unpack_from("<I", pe.data, nm_tbl + 4 * i)[0]))
        ordinal = struct.unpack_from("<H", pe.data, or_tbl + 2 * i)[0]
        out[name] = struct.unpack_from("<I", pe.data, fn_tbl + 4 * ordinal)[0]
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("dll")
    ap.add_argument("symbol", nargs="?")
    ap.add_argument("--address", help="virtual address, e.g. 0x180876140")
    ap.add_argument("--count", type=int, default=4000, help="source bytes to sweep")
    ap.add_argument("--image-base", default="0x180000000")
    args = ap.parse_args()

    try:
        from capstone import Cs, CS_ARCH_X86, CS_MODE_64
    except ImportError:
        print("capstone is required: python -m pip install capstone", file=sys.stderr)
        return 2

    pe = PE(args.dll)
    base = int(args.image_base, 16)

    if args.address:
        rva = int(args.address, 16) - base
        label = args.address
    elif args.symbol:
        table = export_rvas(pe)
        if args.symbol not in table:
            print("%s is not exported by %s" % (args.symbol, args.dll), file=sys.stderr)
            return 1
        rva = table[args.symbol]
        label = "%s (rva 0x%x)" % (args.symbol, rva)
    else:
        print("need a symbol or --address", file=sys.stderr)
        return 1

    off = pe.rva_to_off(rva)
    code = pe.data[off:off + args.count]
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    print("; %s in %s" % (label, args.dll))
    for ins in md.disasm(code, base + rva):
        print("  0x%x  %-8s %s" % (ins.address, ins.mnemonic, ins.op_str))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())