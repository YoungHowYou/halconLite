"""hdev_diff.py -- compare HalconLite's script engine against the shipped hrun.

    python tools/hdev_diff.py tests/hdev/smoke.hdev
    python tools/hdev_diff.py --engine <path-to-hrun_lite.exe> script.hdev

Both sides are launched with `-d`, which makes hrun dump every tuple variable
as "name : value" after the run. The two dumps are compared line by line; a
missing, extra or different value fails.

The variables are compared after normalisation: the shipped runtime prints
tuples as "[1, 2, 3]" and ints as "3", the engine uses the same text, and
numbers are matched numerically so 3 and 3.0 are the same value.
"""
from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LINE = re.compile(r"^(\w+)\s*:\s*(.*)$")


def run(exe: Path, script: Path, cwd: Path,
        procedure_paths: list[Path] | None = None) -> dict[str, str]:
    cmd = [str(exe), "-d"]
    for p in procedure_paths or []:
        cmd += ["-p", str(p)]
    cmd.append(str(script))
    proc = subprocess.run(cmd, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", cwd=str(cwd))
    out: dict[str, str] = {}
    for line in (proc.stdout or "").splitlines():
        m = LINE.match(line)
        if m:
            out[m.group(1)] = m.group(2).strip()
    if proc.returncode != 0:
        print("%s failed (%d): %s" % (exe.name, proc.returncode,
                                      (proc.stderr or "").strip()))
    return out


def normalise(text: str):
    text = text.strip()
    # f6ac4569 de-branded user-facing error text HALCON -> LITE; the shipped
    # oracle still says HALCON, so both wordings compare equal
    text = text.replace("LITE operator error", "HALCON operator error")
    # handles are opaque addresses: compare them as "a handle", not by value
    if re.fullmatch(r"H[0-9A-Fa-f]+", text):
        return ("scalar", ("<handle>",))
    if text.startswith("[") and text.endswith("]"):
        body = text[1:-1].strip()
        if not body:
            return ("list", ())
        parts = [p.strip().strip('"') for p in body.split(",")]
        return ("list", tuple(parts))
    return ("scalar", (text.strip('"'),))


def same(a, b) -> bool:
    if a[0] != b[0]:
        return False
    if a[0] == "scalar":
        x, y = a[1][0], b[1][0]
        if x == y:
            return True
        try:
            fx, fy = float(x), float(y)
        except ValueError:
            return False
        return abs(fx - fy) <= 1e-9 * max(1.0, abs(fx))
    if len(a[1]) != len(b[1]):
        return False
    for x, y in zip(a[1], b[1]):
        if x == y:
            continue
        try:
            if abs(float(x) - float(y)) > 1e-9 * max(1.0, abs(float(x))):
                return False
        except ValueError:
            return False
    return True


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("script")
    ap.add_argument("--engine", default=None,
                    help="our hrun build (default: build/tests/hrun_lite.exe)")
    ap.add_argument("--procedure-path", action="append", default=[],
                    help="add a directory to the external procedure search "
                         "path of both runs (repeatable)")
    args = ap.parse_args(argv)

    script = Path(args.script).resolve()
    engine = Path(args.engine) if args.engine else ROOT / "build" / "tests" / "hrun_lite.exe"
    if not engine.exists():
        print("engine not found: %s (build it first, or pass --engine)" % engine)
        return 2
    shipped_exe = ROOT / "bin" / "hrun.exe"
    if not shipped_exe.exists():
        print("the shipped hrun.exe is missing from bin/")
        return 2

    # both sides run from the directory of the script: the shipped hrun
    # resolves file names relative to the script (measured with read_dict) and
    # finds its DLLs next to the executable, not in the working directory
    workdir = script.parent
    paths = [Path(p).resolve() for p in args.procedure_path]
    shipped = run(shipped_exe, script, workdir, paths)
    ours = run(engine, script, workdir, paths)

    if not shipped:
        print("the shipped hrun produced no dump")
        return 1

    bad = 0
    for name in sorted(set(shipped) | set(ours)):
        if name not in ours:
            print("MISSING %-12s shipped %s" % (name, shipped[name]))
            bad += 1
        elif name not in shipped:
            print("EXTRA   %-12s ours %s" % (name, ours[name]))
            bad += 1
        elif not same(normalise(shipped[name]), normalise(ours[name])):
            print("DIFF    %-12s shipped %-20s ours %s"
                  % (name, shipped[name], ours[name]))
            bad += 1
        else:
            print("ok      %-12s %s" % (name, shipped[name]))
    print("compared %d variables, differing %d" % (len(shipped), bad))
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))