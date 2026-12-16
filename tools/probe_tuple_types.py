"""probe_tuple_types.py -- measure the result type of every tuple operator.

The shipped C entry points answer from a MIXED input container (that is how the
C binding builds a multi element tuple), while HDevelop passes a homogeneous
long / double / string tuple.  Both routes end in the same operator body, so the
*rule* is the same, but a probe has to keep the two apart.  This script drives
the shipped hrun (the HDevelop semantics) and reports `tuple_type` of the result
for four input shapes:

    long   [1,-2,3]      -> tuple_type 1
    double [1.5,-2.25]   -> tuple_type 2
    string ['ab','c']    -> tuple_type 4
    mixed  ['ab',1]      -> tuple_type 8

which is enough to tell the three implementation shapes apart:

    const N          -> the same type for every input
    input type       -> 1, 2, 4, 8
    promote table    -> 2, 2, 4, 8  (table[in | 2], unary)  or
                        1, 2, 4, 8 with a second input promoting

    python tools/probe_tuple_types.py [--engine path] [--write]
"""
from __future__ import annotations

import argparse
import io
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / "build" / "tuple-type-probe"

INPUTS = [
    ("long", "[1,-2,3]"),
    ("double", "[1.5,-2.25]"),
    ("string", "['ab','c']"),
    ("mixed", "['ab',1]"),
]
HEAD = ('<?xml version="1.0" encoding="utf-8"?>\n'
        '<hdevelop file_version="1.2" halcon_version="24.11.3.0">\n'
        '<procedure name="main">\n<interface/>\n<body>\n')


def arities():
    """operator name -> control input count, from the HProto.h declarations."""
    import re as _re
    txt = io.open(ROOT / "include" / "HProto.h", encoding="utf-8",
                  errors="replace").read()
    res = {}
    for full, params in _re.findall(
            r"LIntExport Herror (T_tuple_\w+)\(([^;]*)\);", txt):
        ps = [p.strip() for p in params.split(",")] if params.strip() else []
        # the dispatch table lists the logical name without the T_ prefix
        res[full[2:]] = sum(1 for p in ps if "*" not in p)
    return res


def run(exe: Path, hdev: Path):
    proc = subprocess.run([str(exe), "-d", str(hdev)], capture_output=True,
                          text=True, cwd=str(WORK))
    text = (proc.stdout or "") + (proc.stderr or "")
    if proc.returncode != 0:
        m = re.search(r"#(\d+)", text)
        return None, ("err " + m.group(1)) if m else "err"
    m = re.search(r"^T\s*:\s*(\S+)", text, re.M)
    return (m.group(1) if m else "?"), None


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--engine", default=str(ROOT / "bin" / "hrun.exe"))
    ap.add_argument("--write", action="store_true")
    args = ap.parse_args(argv)
    exe = Path(args.engine).resolve()
    WORK.mkdir(parents=True, exist_ok=True)

    rows = []
    for name, arity in sorted(arities().items()):
        if arity not in (1, 2):
            continue
        seen = []
        for tag, lit in INPUTS:
            if arity == 1:
                call = "%s (%s, R)" % (name, lit)
            else:
                call = "%s (%s, %s, R)" % (name, lit, lit)
            body = "<l>%s</l>\n<l>tuple_type (R, T)</l>\n" % call
            hdev = WORK / "p.hdev"
            io.open(hdev, "w", encoding="utf-8", newline="\n").write(HEAD + body +
                                                                   "</body>\n</procedure>\n</hdevelop>")
            t, err = run(exe, hdev)
            seen.append(err if err else t)
        rows.append((name, arity, seen))

    width = max(len(r[0]) for r in rows)
    for name, arity, seen in rows:
        print("%-*s %d  %-28s %s" % (width, name, arity,
                                     " ".join("%-6s" % s for s in seen),
                                     classify(seen)))
    if args.write:
        dest = ROOT / "baseline" / "tuple_type_probe.txt"
        with io.open(dest, "w", encoding="utf-8", newline="\n") as fh:
            fh.write("# result tuple_type per input shape, measured with the "
                     "shipped hrun (HDevelop semantics)\n")
            fh.write("# shapes: long [1,-2,3] / double [1.5,-2.25] / "
                     "string ['ab','c'] / mixed ['ab',1]\n")
            fh.write("# name\tarity\tlong\tdouble\tstring\tmixed\n")
            for name, arity, seen in rows:
                fh.write("%s\t%d\t%s\n" % (name, arity, "\t".join(seen)))
        print("wrote", dest)
    return 0


def classify(seen):
    if any(s.startswith("err") for s in seen):
        return "errors"
    if len(set(seen)) == 1:
        return "const %s" % seen[0]
    if seen[0] == "1" and seen[1] == "2":
        return "input type"
    if seen[0] == "2" and seen[1] == "2":
        return "promote in|2"
    return "other"


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))