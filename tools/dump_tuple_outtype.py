"""dump_tuple_outtype.py -- recover the output tuple type of every tuple operator.

Each shipped tuple operator prepares its result with one call to the internal
"prepare output tuple" function at halcon.dll rva 0x756580:

    HPrepOut(proc_handle, par, type, num, &out)

and the third argument decides the type of the result.  Three shapes occur, and
all of them are read straight from the instruction that loads r8d:

    mov  r8d, N                                 -> fixed type N
    mov  r8d, dword ptr [rax + 0x18]            -> the input type (descriptor[3])
    mov  r8d, dword ptr [reg + rax*4 + TABLE]   -> TABLE[promoted index], with
                                                   the index built from the input
                                                   types (or / or-never)

TABLE is the promotion table at rva 0x40fe320:

    index 0 1 2 3 4 5 6 7 8 ..15 16
    value 0 1 2 2 4 4 4 4 8 .. 8 16

i.e. long|double -> double, string wins over numbers, MIXED (8) wins over
everything, handle (16) wins over MIXED.

    python tools/dump_tuple_outtype.py [--write]
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import capstone

from pedis import Pe

ROOT = Path(__file__).resolve().parent.parent
PREP_RVA = 0x756580
TABLE_RVA = 0x40FE320


def load_dispatch():
    rows = []
    for line in (ROOT / "baseline" / "operator_dispatch.txt").read_text(
            encoding="utf-8").splitlines():
        parts = line.split("\t")
        if len(parts) == 4 and parts[1].startswith("tuple_"):
            rows.append((int(parts[0]), parts[1], int(parts[2], 16)))
    return rows


def main(argv) -> int:
    pe = Pe(str(ROOT / "bin" / "halcon.dll"))
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    img = pe.image_base
    prep = img + PREP_RVA
    table = img + TABLE_RVA

    out = []
    stats = {}
    for opid, name, rva in load_dispatch():
        off = pe.rva_to_off(rva)
        seq = list(md.disasm(pe.data[off:off + 0x200], img + rva))
        idx = None
        for i, ins in enumerate(seq):
            if ins.mnemonic == "call" and ins.op_str.startswith("0x") \
                    and int(ins.op_str, 16) == prep:
                idx = i
                break
        if idx is None:
            out.append((opid, name, rva, "no_prep", ""))
            stats["no_prep"] = stats.get("no_prep", 0) + 1
            continue
        load = None
        for j in range(idx - 1, max(-1, idx - 14), -1):
            ins = seq[j]
            if ins.mnemonic == "mov" and ins.op_str.startswith("r8d,"):
                load = ins
                load_i = j
                break
        if load is None:
            out.append((opid, name, rva, "unknown", ""))
            stats["unknown"] = stats.get("unknown", 0) + 1
            continue
        op = load.op_str.split(",", 1)[1].strip()
        # "mov r8d, edx" moves the type in from another register; follow that
        # register to the instruction that produced it.
        follow = re.fullmatch(r"(e|r)(ax|bx|cx|dx|si|di|8|9|10|11|12|13|14|15)", op)
        if follow:
            want = ("r" if op.startswith("r") and op[1:].isdigit() else "e") + follow.group(2)
            for j in range(load_i - 1, max(-1, load_i - 12), -1):
                ins = seq[j]
                dst = ins.op_str.split(",", 1)[0].strip() if "," in ins.op_str else ""
                if dst in (want, "r" + follow.group(2) + "d") and ins.mnemonic in ("mov", "lea", "or", "xor", "and"):
                    op = ins.op_str.split(",", 1)[1].strip()
                    load_i = j
                    break
        if re.fullmatch(r"0x[0-9a-f]+|\d+", op):
            kind, detail = "const", str(int(op, 16)) if op.startswith("0x") else op
        elif re.search(r"\+\s*0x40fe320\]", op):
            # promotion table: describe how the index is built
            # cos: mov eax,[rsp+0x48] / or eax,2 / movsxd rax,eax
            # add: mov eax,[rsp+0x5c] / or eax,[rsp+0x58] / movsxd rax,eax
            built = []
            for j in range(load_i - 1, max(-1, load_i - 16), -1):
                ins = seq[j]
                dst = ins.op_str.split(",", 1)[0].strip() if "," in ins.op_str else ""
                if ins.mnemonic in ("or", "and") and dst == "eax":
                    built.append("%s %s" % (ins.mnemonic, ins.op_str))
                elif ins.mnemonic == "mov" and dst == "eax":
                    built.append("in %s" % ins.op_str.split(",", 1)[1].strip())
                    break
            kind = "table"
            detail = " ; ".join(reversed(built))
        elif "dword ptr [" in op:
            kind, detail = "input", op
        else:
            kind, detail = "other", op
        stats[kind] = stats.get(kind, 0) + 1
        out.append((opid, name, rva, kind, detail))

    width = max(len(n) for _, n, _, _, _ in out)
    for opid, name, rva, kind, detail in out:
        print("%-5d %-*s 0x%08x  %-7s %s" % (opid, width, name, rva, kind, detail))
    print()
    print("operators: %d" % len(out))
    for k in sorted(stats):
        print("  %-8s %d" % (k, stats[k]))

    if "--write" in argv:
        dest = ROOT / "baseline" / "tuple_outtype.txt"
        with open(dest, "w", encoding="utf-8", newline="\n") as fh:
            fh.write("# tuple operator output type, recovered from the "
                     "HPrepOut call (rva 0x756580)\n")
            fh.write("# opid\tname\trva\tkind\tdetail\n")
            for opid, name, rva, kind, detail in out:
                fh.write("%d\t%s\t0x%x\t%s\t%s\n" % (opid, name, rva, kind, detail))
        print("wrote", dest)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))