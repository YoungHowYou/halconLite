"""check_decomp.py -- verify the docs/decomp archive is self consistent.

Every target under docs/decomp has an `_index.tsv` whose last column is the page
this symbol was written to (empty for a data symbol, which gets no page).  The
archive is generated, so the only way it can rot is a half finished run -- a
killed `--all` leaves pages that no index points at, or index rows whose page is
missing.  Both are cheap to detect and expensive to notice by hand across
20k files.

Usage
-----
    python tools/check_decomp.py [--root docs/decomp] [-v]

Exit code 0 means every target is consistent, 1 means at least one is not, and
2 means there is nothing to check (no archive at all).
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

TARGETS = ("halcon.dll", "halconc.dll", "halconcpp.dll", "hdevenginecpp.dll",
           "hrun.exe")


def check_target(root: Path, name: str, verbose: bool) -> tuple[bool, str]:
    d = root / name
    if not d.is_dir():
        return True, "absent (not archived yet)"
    index = d / "_index.md"
    tsv = d / "_index.tsv"
    for need in (index, tsv):
        if not need.exists():
            return False, "%s is missing" % need.name

    listed: set[str] = set()
    rows = 0
    for line in tsv.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("name\t"):
            continue
        parts = line.split("\t")
        if len(parts) < 7:
            return False, "malformed row: %r" % line[:60]
        rows += 1
        rel = parts[6].strip()
        if rel:
            listed.add(rel)

    missing = [r for r in listed if not (d / r).exists()]
    on_disk = {p.relative_to(d).as_posix() for p in d.rglob("*.md")
               if p.name != "_index.md"
               # recovered/ holds hand written reconstructions, not
               # generated pages, so it is not part of the inventory
               and "recovered/" not in p.relative_to(d).as_posix()}
    orphan = sorted(on_disk - listed)

    if missing:
        return False, ("%d index rows point at a page that does not exist, "
                       "e.g. %s" % (len(missing), missing[0]))
    if orphan:
        return False, ("%d page(s) are not in the index, e.g. %s"
                       % (len(orphan), orphan[0]))
    if verbose:
        print("       rows=%d pages=%d" % (rows, len(on_disk)))
    return True, "%d symbols, %d pages" % (rows, len(on_disk))


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default="docs/decomp")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args(argv)

    root = Path(args.root)
    if not root.is_dir():
        print("%s does not exist; nothing to check" % root)
        return 2

    present = [t for t in TARGETS if (root / t).is_dir()]
    if not present:
        print("%s holds no target; nothing to check" % root)
        return 2

    failed = 0
    for name in TARGETS:
        ok, detail = check_target(root, name, args.verbose)
        print("  %-18s %-4s %s" % (name, "ok" if ok else "FAIL", detail))
        if not ok:
            failed += 1
    print("RESULT: %s" % ("all consistent" if not failed
                          else "%d target(s) inconsistent" % failed))
    return 0 if not failed else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
