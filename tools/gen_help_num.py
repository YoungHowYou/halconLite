"""Build the venue help database (build/acceptance/bin/help).

HDevelop's startup gate (decompiled, docs/HDEVELOP-HLI-CONTRACT.md):

    lines(help/operators_<lang>.num) == HGVGet_NumSysOp()

The runtime now reports 2389 (2312 shipped + 77 ported extension operators),
so the venue .num = the official 2312 lines + one arity line per extension
operator in registration order (baseline/operators_extra.tsv).

The other four help files (.ref/.idx/.key/.sta) stay the official copies:
extension operators are callable and validated, they just have no F1 page
until the official .def sources exist to rebuild a merged index.

    python tools/gen_help_num.py
"""

from __future__ import annotations

import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OFFICIAL_HELP = Path(r"C:/Program Files/MVTec/HALCON-24.11-Progress-Steady/help")
VENUE_HELP = ROOT / "build" / "acceptance" / "bin" / "help"
TSV = ROOT / "baseline" / "operators_extra.tsv"


def main() -> int:
    VENUE_HELP.mkdir(parents=True, exist_ok=True)
    for suffix in (".idx", ".key", ".ref", ".sta"):
        shutil.copyfile(OFFICIAL_HELP / f"operators_en_US{suffix}",
                        VENUE_HELP / f"operators_en_US{suffix}")

    lines = (OFFICIAL_HELP / "operators_en_US.num").read_text(
        encoding="ascii").splitlines()
    shipped = len(lines)

    extra = []
    for row in TSV.read_text(encoding="utf-8").splitlines():
        row = row.strip()
        if not row or row.startswith("#"):
            continue
        f = row.split("\t")
        sig = f[1]
        extra.append("%d %d %d %d" % (sig.count("I"), sig.count("O"),
                                      sig.count("i"), sig.count("o")))
    out = lines + extra
    (VENUE_HELP / "operators_en_US.num").write_text(
        "\n".join(out) + "\n", encoding="ascii", newline="\n")
    print("shipped lines: %d, extension lines: %d, total: %d (HGVGet_NumSysOp)"
          % (shipped, len(extra), len(out)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
