"""example_sweep.py -- measure how far the shipped example corpus can run.

The 921 .hdev files under HALCONROOT/examples/hdevelop are the only honest
specification of "which operators matter". This tool answers three questions
without running anything:

  1. which operator names do the scripts actually call, and how many scripts
     call each of them
  2. which of those names HalconLite already implements (opid registered in
     source/hlib/system/opdispatch.c or source/hlib/tuple/tuple_register.c)
  3. how many scripts would run to completion if only operator coverage
     mattered (every operator that script calls is implemented)

`dev_*` names are counted separately: the engine skips an unknown operator
silently (hengine_exec.c EngCallOperator), so a missing `dev_*` never stops a
script -- it only drops the window side effects.

Names that HALCONROOT/procedures defines as an external procedure are tagged
`ext` and count as available: the engine loads <name>.hdvp from the procedure
path on first use (EngSetProcedurePath, measured against hrun.exe 0x1400022c0).
Procedures that only live inside a .hdpl library stay `unknown`, because that
library might use a statement this engine still rejects.

    python tools/example_sweep.py --write     # write baseline/example_sweep.txt
    python tools/example_sweep.py --check      # exit 1 when it drifts
    python tools/example_sweep.py              # print the summary only
"""
from __future__ import annotations

import argparse
import io
import os
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEST = ROOT / "baseline" / "example_sweep.txt"
DISPATCH = ROOT / "baseline" / "operator_dispatch.txt"

HALCON_ROOT = Path(os.environ.get(
    "HALCONROOT", r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady"))
EXAMPLES = HALCON_ROOT / "examples" / "hdevelop"

# HDevelop statement keywords that are followed by a parenthesis but are not
# operator calls.
KEYWORDS = {
    "if", "elseif", "while", "until", "for", "switch", "case", "catch",
    "else", "endif", "endfor", "endwhile", "endswitch", "endtry", "try",
    "return", "break", "continue", "global", "throw", "stop", "assign",
    "insert", "comment", "exit",
}

LINE_RE = re.compile(r"<l>(.*?)</l>", re.S)
PROC_RE = re.compile(r'<procedure\s+name="([^"]+)"')
COMMENT_RE = re.compile(r"<c>.*?</c>", re.S)
CALL_RE = re.compile(r"\b([A-Za-z_][A-Za-z0-9_]*)\s*\(")
ENTITIES = (("&lt;", "<"), ("&gt;", ">"), ("&quot;", '"'),
            ("&apos;", "'"), ("&amp;", "&"))


def unescape(text: str) -> str:
    for a, b in ENTITIES:
        text = text.replace(a, b)
    return text


def load_implemented() -> set[int]:
    """opids HalconLite registers at startup."""
    ids: set[int] = set()
    text = io.open(ROOT / "source/hlib/system/opdispatch.c",
                   encoding="utf-8", errors="replace").read()
    for m in re.finditer(r"g_dispatch\[(\d+)\]\.fn\s*=", text):
        ids.add(int(m.group(1)))

    macros: dict[str, int] = {}
    hdr = ROOT / "source/hlib/tuple/tuple_opid.h"
    for m in re.finditer(r"#define\s+(HTS_OPID_TUPLE_\w+)\s+(\d+)",
                         io.open(hdr, encoding="utf-8", errors="replace").read()):
        macros[m.group(1)] = int(m.group(2))
    reg = io.open(ROOT / "source/hlib/tuple/tuple_register.c",
                  encoding="utf-8", errors="replace").read()
    for m in re.finditer(r"REG\(\s*(HTS_OPID_TUPLE_\w+)", reg):
        if m.group(1) in macros:
            ids.add(macros[m.group(1)])
    return ids


def load_opid_names() -> tuple[dict[str, int], dict[int, str]]:
    by_name: dict[str, int] = {}
    by_id: dict[int, str] = {}
    for line in io.open(DISPATCH, encoding="utf-8", errors="replace"):
        if line.startswith("#") or not line.strip():
            continue
        parts = line.rstrip("\n").split("\t")
        if len(parts) < 2:
            continue
        opid = int(parts[0])
        by_name[parts[1]] = opid
        by_id[opid] = parts[1]
    return by_name, by_id


def scripts() -> list[Path]:
    return sorted(p for p in EXAMPLES.rglob("*.hdev"))


def scan() -> dict:
    stmt_calls: Counter = Counter()      # name -> scripts calling it as a statement
    expr_calls: Counter = Counter()      # name -> scripts calling it inside an expression
    total = 0
    per_script: list[tuple[str, set[str]]] = []

    for path in scripts():
        total += 1
        try:
            raw = io.open(path, encoding="utf-8", errors="replace").read()
        except OSError:
            continue
        procs = set(PROC_RE.findall(raw))
        body = COMMENT_RE.sub("", raw)
        seen_stmt: set[str] = set()
        seen_expr: set[str] = set()
        for line in LINE_RE.findall(body):
            text = unescape(line).strip()
            if not text:
                continue
            m = CALL_RE.match(text)
            if m and m.group(1) not in KEYWORDS:
                seen_stmt.add(m.group(1))
                rest = text[m.end():]
            else:
                rest = text
            for m2 in CALL_RE.finditer(rest):
                name = m2.group(1)
                if name in KEYWORDS or name in procs:
                    continue
                seen_expr.add(name)
        seen_stmt -= procs
        for name in seen_stmt:
            stmt_calls[name] += 1
        for name in seen_expr - seen_stmt:
            expr_calls[name] += 1
        per_script.append((path.name, seen_stmt | seen_expr))

    return {
        "total": total,
        "stmt": stmt_calls,
        "expr": expr_calls,
        "per_script": per_script,
    }


def load_external_procs() -> set[str]:
    """Procedure names HALCONROOT/procedures defines as a standalone .hdvp."""
    root = HALCON_ROOT / "procedures"
    if not root.is_dir():
        return set()
    return {p.stem for p in root.rglob("*.hdvp")}


def classify(name: str, by_name: dict[str, int], implemented: set[int],
             external: set[str]) -> tuple[int, bool]:
    if name in external:
        return -3, True
    if name.startswith("dev_"):
        return -1, False
    opid = by_name.get(name, -2)
    if opid == -2:
        return -2, False
    return opid, opid in implemented


def build() -> str:
    data = scan()
    by_name, _ = load_opid_names()
    implemented = load_implemented()
    external = load_external_procs()

    rows = []
    names = set(data["stmt"]) | set(data["expr"])
    for name in names:
        opid, impl = classify(name, by_name, implemented, external)
        rows.append((name, data["stmt"].get(name, 0), data["expr"].get(name, 0),
                     opid, impl))
    rows.sort(key=lambda r: (-r[1], -r[2], r[0]))

    out = [
        "# Operator coverage measured over the shipped example corpus.",
        "#",
        "# Generated by tools/example_sweep.py -- do not edit.",
        "# Source: %s (%d .hdev files)" % (EXAMPLES, data["total"]),
        "# `scripts` counts scripts that call the name as a statement, `expr` the",
        "# scripts that only use it inside an expression. `opid` -1 marks dev_*",
        "# (skipped silently by the engine), -2 a name nothing defines and -3 an",
        "# external procedure the engine loads from the procedure path.",
        "#",
        "# name\tscripts\texpr\topid\timplemented",
    ]

    # coverage summary
    need = {}
    for name, stmt, expr, opid, impl in rows:
        need[name] = impl

    full = 0
    for _script, used in data["per_script"]:
        if all(need.get(n, True) or n.startswith("dev_") for n in used):
            full += 1

    missing = [r for r in rows if not r[4] and not r[0].startswith("dev_")]
    out.append("# scripts=%d distinct_names=%d missing_names=%d "
               "scripts_operator_complete=%d"
               % (data["total"], len(rows), len(missing), full))
    out.append("")

    for name, stmt, expr, opid, impl in rows:
        if opid == -3:
            tag, opidtxt = "ext", "-3"
        elif name.startswith("dev_"):
            tag, opidtxt = "dev", "-1"
        elif opid == -2:
            tag, opidtxt = "unknown", "-2"
        else:
            tag, opidtxt = ("yes" if impl else "no"), str(opid)
        out.append("%s\t%d\t%d\t%s\t%s" % (name, stmt, expr, opidtxt, tag))

    return "\n".join(out) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    text = build()
    if args.check:
        old = io.open(DEST, encoding="utf-8").read()
        if old != text:
            print("%s is out of date" % DEST, file=sys.stderr)
            return 1
        print("[ok]   example sweep baseline is unchanged")
        return 0
    if args.write:
        io.open(DEST, "w", encoding="utf-8", newline="\n").write(text)
        print("wrote %s" % DEST)
        return 0
    for line in text.splitlines():
        if line.startswith("#") and "scripts=" in line:
            print(line)
    print(text.splitlines()[10])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())