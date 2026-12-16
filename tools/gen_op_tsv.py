# -*- coding: utf-8 -*-
"""Regenerate baseline/operators_extra.tsv from the VisionExt def files.

One row per operator: name, HDevelop-order signature (I/O/i/o), and the four
arity counts. Consumed by tools/gen_help_num.py, which appends one arity line
per row to the venue help/operators_en_US.num (the HDevelop startup gate
expects 2312 + operator count lines).
"""
import io
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFS = [
    ROOT / "extension_package/def/Halcon_Math.def",
    ROOT / "extension_package/def/Halcon_OpenCV.def",
    ROOT / "extension_package/def/Halcon_OpenVino.def",
    ROOT / "extension_package/def/Halcon_TensorRT.def",
]
OUT = ROOT / "baseline/operators_extra.tsv"

OP_RE = re.compile(r"^([A-Za-z0-9_]+)<-\s*[A-Za-z0-9_]+\[([^\]]*)\]")


def count(section: str) -> int:
    section = section.strip()
    return 0 if not section else len([x for x in section.split(",") if x.strip()])


def main() -> int:
    rows = []
    for path in DEFS:
        for line in io.open(path, encoding="utf-8", errors="replace"):
            m = OP_RE.match(line.strip())
            if not m:
                continue
            name, sig = m.group(1), m.group(2)
            secs = sig.split(":")
            while len(secs) < 4:
                secs.append("")
            io_, oo, ic, oc = (count(s) for s in secs[:4])
            kinds = "I" * io_ + "O" * oo + "i" * ic + "o" * oc
            rows.append((name, kinds, "%d,%d,%d,%d" % (io_, oo, ic, oc)))
    out = [
        "# VisionExt package operators appended to the shipped 2312.",
        "# Columns (tab separated): name, signature (I/O/i/o in HDevelop call order),",
        "# in_obj,out_obj,in_ctrl,out_ctrl (comma separated). Regenerated from",
        "# extension_package/def/*.def by tools/gen_op_tsv.py.",
    ]
    out += ["\t".join(r) for r in rows]
    OUT.write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
    print("operators_extra.tsv: %d operators" % len(rows))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
