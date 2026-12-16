"""example_run.py -- run the shipped example corpus and count what really works.

example_sweep.py answers "would it run if operator coverage were the only
limit". This one actually runs every script through our hrun and records what
happened, which is the only number that decides where to work next.

Each script is launched as `<hrun> -d <script>` from the script's own directory,
with HALCONROOT/procedures on the procedure path, and classified by what came
back:

  ok            exit 0 and no error line
  parse         our parser rejected the file (a syntax gap)
  missing_op    the run asked for an operator we do not implement
  runtime       an operator we do have failed (wrong result or unsupported case)
  file          the script needs an image or data file the tree does not ship
  other         anything else, with the message kept for classification

The result is the honest progress metric, so it is a baseline that may improve
but must not silently regress:

    python tools/example_run.py --write      # baseline/example_run.txt
    python tools/example_run.py --check      # exit 1 when a script stops running
    python tools/example_run.py              # print the summary table
    python tools/example_run.py --limit 50   # quick sample
"""
from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEST = ROOT / "baseline" / "example_run.txt"
HALCON_ROOT = Path(os.environ.get(
    "HALCONROOT", r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady"))
EXAMPLES = HALCON_ROOT / "examples" / "hdevelop"
PROCEDURES = HALCON_ROOT / "procedures"

ERR_RE = re.compile(r"Error #(\d+)")
OP_RE = re.compile(r"(?:operator|built in function) '([^']+)'")
CALL_RE = re.compile(r"line (\d+), ([A-Za-z_][A-Za-z0-9_]*):")


def _reason(blob: str, first: str) -> str:
    """The operator and the message text, which is what decides the priority."""
    op = ""
    m = CALL_RE.search(first) or CALL_RE.search(blob)
    if m:
        op = m.group(2)
    if not op:
        m = OP_RE.search(blob)
        if m:
            op = m.group(1)
    msg = ""
    for line in blob.splitlines():
        s = line.strip()
        if not s or s.startswith("Error #"):
            continue
        if "in procedure:" in s:
            continue
        if s.startswith("--stderr--"):
            continue
        msg = s
        break
    return (op + ": " if op else "") + msg[:120]


def scripts() -> list[Path]:
    if not EXAMPLES.exists():
        return []
    return sorted(EXAMPLES.rglob("*.hdev"))


# Pointer values land in the error tuple of an exception (handle_to_integer or
# a raw address), so two runs of the same script disagree on them.  Replacing
# long digit runs keeps the baseline about behaviour rather than about the
# allocator.
_LONG_NUMBER = __import__("re").compile(r"\b\d{7,}\b")


def _denoise(text: str) -> str:
    return _LONG_NUMBER.sub("<n>", text)


def classify(proc: subprocess.CompletedProcess) -> tuple[str, str]:
    out = proc.stdout or ""
    err = proc.stderr or ""
    blob = out + "\n" + err
    if proc.returncode == 0 and "Error #" not in blob:
        return "ok", ""
    # Windows reports a structured exception as its NTSTATUS in returncode.
    status = proc.returncode & 0xFFFFFFFF if proc.returncode < 0 else proc.returncode
    if status >= 0xC0000000:
        return "crash", "0x%08X" % status
    first = ""
    for line in blob.splitlines():
        if line.strip():
            first = line.strip()
            break
    first = _denoise(first)
    if "procedure" in blob and "line " in blob and "unexpected" in blob:
        return "parse", first[:110]
    if "unexpected token" in blob or "without endif" in blob:
        return "parse", first[:110]
    if "is not in the table" in blob or "is not available" in blob:
        m = OP_RE.search(blob)
        return "missing_op", (m.group(1) if m else "?")
    if "File not found" in blob or "file not found" in blob:
        return "file", first[:110]
    code = ERR_RE.search(blob)
    if code:
        return "runtime", _denoise("#%s %s" % (code.group(1), _reason(blob, first)))
    return "other", first[:110]


def _snapshot(directory: Path) -> set:
    try:
        return set(directory.rglob("*"))
    except OSError:
        return set()


def _drop_extras(directory: Path, before: set) -> None:
    """Remove what the run created in the script's directory.

    hrun runs a script with the script's own directory as the current
    directory (measured), so an example that creates a directory or writes an
    .omc leaves it inside the HALCON installation.  The shipped runner does the
    same, which is why the corpus has to clean up after itself instead of
    assuming the examples are read only.
    """
    try:
        after = set(directory.rglob("*"))
    except OSError:
        return
    for path in sorted(after - before, key=lambda p: len(p.parts), reverse=True):
        try:
            if path.is_dir() and not path.is_symlink():
                path.rmdir()
            elif path.exists() or path.is_symlink():
                path.unlink()
        except OSError:
            pass


def run_one(exe: Path, script: Path, timeout: int) -> tuple[str, str]:
    cmd = [str(exe), "-d"]
    if PROCEDURES.exists():
        cmd += ["-p", str(PROCEDURES)]
    cmd.append(str(script))
    before = _snapshot(script.parent)
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              encoding="utf-8", errors="replace",
                              cwd=str(script.parent), timeout=timeout)
    except subprocess.TimeoutExpired:
        _drop_extras(script.parent, before)
        return "other", "timeout"
    _drop_extras(script.parent, before)
    return classify(proc)


def measure(exe: Path, limit: int, timeout: int) -> list[tuple[str, str, str]]:
    rows = []
    for p in scripts():
        if limit and len(rows) >= limit:
            break
        kind, detail = run_one(exe, p, timeout)
        rel = str(p.relative_to(EXAMPLES)).replace("\\", "/")
        rows.append((rel, kind, detail))
    return rows


def summarise(rows) -> str:
    kinds = Counter(r[1] for r in rows)
    total = len(rows)
    lines = ["# real runs of the shipped example corpus (tools/example_run.py)",
             "# script  status  detail"]
    for rel, kind, detail in rows:
        lines.append("%s\t%s\t%s" % (rel, kind, detail))
    lines.append("")
    lines.append("# summary: %d scripts" % total)
    for kind in ("ok", "missing_op", "runtime", "file", "parse", "crash", "other"):
        n = kinds.get(kind, 0)
        pct = (100.0 * n / total) if total else 0.0
        lines.append("#   %-11s %4d  %5.1f%%" % (kind, n, pct))
    missing = Counter(r[2] for r in rows if r[1] == "missing_op")
    if missing:
        lines.append("# top missing operators:")
        for name, n in missing.most_common(25):
            lines.append("#   %-34s %d scripts" % (name, n))
    reasons = Counter(r[2].split(":")[0] for r in rows if r[1] == "runtime")
    if reasons:
        lines.append("# top failing operators (run time):")
        for name, n in reasons.most_common(30):
            lines.append("#   %-34s %d scripts" % (name, n))
    return "\n".join(lines) + "\n"


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--timeout", type=int, default=60)
    ap.add_argument("--engine", default=None)
    args = ap.parse_args(argv)

    exe = Path(args.engine) if args.engine else (
        ROOT / "build" / "vs2019-x64" / "out" / "bin" / "Release" / "literun.exe")
    if not exe.exists():
        print("missing engine: %s" % exe)
        return 2
    if not EXAMPLES.exists():
        print("missing corpus: %s" % EXAMPLES)
        return 2

    rows = measure(exe, args.limit, args.timeout)
    text = summarise(rows)
    if args.write:
        DEST.parent.mkdir(parents=True, exist_ok=True)
        DEST.write_text(text, encoding="utf-8", newline="\n")
        print(text[text.index("# summary"):])
        print("written: %s" % DEST)
        return 0
    if args.check:
        if not DEST.exists():
            print("baseline missing, run with --write")
            return 1
        want = {}
        for line in DEST.read_text(encoding="utf-8").splitlines():
            if line.startswith("#") or not line.strip():
                continue
            rel, kind, _ = line.split("\t", 2)
            want[rel] = kind
        lost = []
        for rel, kind, _ in rows:
            if want.get(rel) == "ok" and kind != "ok":
                lost.append((rel, kind))
        if lost:
            for rel, kind in lost:
                print("REGRESSED %-60s %s" % (rel, kind))
            print("RESULT: FAILED (%d scripts stopped running)" % len(lost))
            return 1
        print("RESULT: OK (no script that used to run stopped running)")
        return 0
    print(text[text.index("# summary"):])
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
