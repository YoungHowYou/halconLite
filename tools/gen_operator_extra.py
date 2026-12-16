"""Parse the Halcon_SoftwarePackage DEF files and (re)generate
baseline/operators_extra.tsv mechanically, so the name lists and the
in/out object/control split always match the DEF signatures.

    python tools/gen_operator_extra.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEF_DIR = Path(r"C:/Users/haoyu.yang/Desktop/source/Halcon_Extension/Halcon_SoftwarePackage/def")
DEFS = [
    "Halcon_Math.def",
    "Halcon_OpenCV.def",
    "Halcon_OpenVino.def",
    "Halcon_TensorRT.def",
]
OUT = ROOT / "baseline" / "operators_extra.tsv"

SIG = re.compile(r"^([A-Za-z_][A-Za-z0-9_]*)<-+\s*C[A-Za-z0-9_]+\[([^\]]*)\]")

# Legacy aliases in the OpenVino def (old Halcon_YouloBe compat names) are out
# of scope for the port; OpenvinoLoadModel is also already in the shipped
# operator tables.
SKIP = {"PNGIn", "PNGOut", "OpenvinoLoadModel"}


def parse_def(path: Path):
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        m = SIG.match(line.strip())
        if not m:
            continue
        name = m.group(1)
        if name in SKIP:
            continue
        parts = m.group(2).split(":")
        while len(parts) < 4:
            parts.append("")
        in_obj, out_obj, in_ctrl, out_ctrl = (p.strip() for p in parts[:4])

        def names(s):
            s = s.strip()
            return [x.strip() for x in s.split(",")] if s else []

        io, oo, ic, oc = names(in_obj), names(out_obj), names(in_ctrl), names(out_ctrl)
        sig = "I" * len(io) + "O" * len(oo) + "i" * len(ic) + "o" * len(oc)
        rows.append((name, sig, io, oo, ic, oc))
    return rows


def main() -> int:
    lines = [
        "# HALCON extension operators appended to the shipped 2312.",
        "# Columns (tab separated): name, signature (I/O/i/o in HDevelop call order),",
        "# in_obj, out_obj, in_ctrl, out_ctrl (comma separated). Regenerated from the",
        "# Halcon_SoftwarePackage DEF files by tools/gen_operator_extra.py -- do not edit.",
        "# opid = 2312 + row index; keep order stable, append new rows at the end.",
    ]
    total = 0
    for d in DEFS:
        for name, sig, io, oo, ic, oc in parse_def(DEF_DIR / d):
            lines.append("\t".join([name, sig, ",".join(io), ",".join(oo),
                                    ",".join(ic), ",".join(oc)]))
            total += 1
    OUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print("wrote %s (%d operators)" % (OUT, total))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
