"""probe_silent_failure.py -- measure which operator errors end an HDevelop run.

The shipped engine does not treat every failing statement the same way: a
missing dictionary key swallowed by get_dict_tuple lets the next statement run,
while the same code inside an expression ends the run with 21012.  This probe
builds the matrix.

For every (error, context) pair it runs one small script that puts a marker
statement *after* the failing one.  If the marker variable shows up in the
`-d` dump, the run continued; if not, the statement ended it.

    python tools/probe_silent_failure.py            # measure, print a table
    python tools/probe_silent_failure.py --write    # refresh the baseline
    python tools/probe_silent_failure.py --check    # compare against baseline
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHIPPED = ROOT / "bin" / "hrun.exe"
BASELINE = ROOT / "baseline" / "silent_failure.txt"
TMP_NAME = "_silent_probe.hdev"

HEAD = (
    '<?xml version="1.0" encoding="UTF-8"?>\n'
    '<hdevelop file_version="1.2" halcon_version="24.11.1.0">\n'
    '<procedure name="main">\n<interface/>\n<body>\n'
)
TAIL = '</body>\n<docu id="main">\n<parameters/>\n</docu>\n</procedure>\n</hdevelop>\n'

# Each case: (error label, statement that fails, extra setup lines).
# The probe appends `marker := 1` after the statement, so a defined marker means
# the run went on.
CASES = [
    ("file_not_found",
     "read_image (Img, 'no_such_file_xyz.png')",
     ""),
    ("dict_missing_key",
     "get_dict_tuple (D, 'zz', [], R)",
     "create_dict (D)\nset_dict_tuple (D, 'a', 1)\n"),
    ("dict_bad_key_type",
     "get_dict_tuple (D, 1.5, [], R)",
     "create_dict (D)\nset_dict_tuple (D, 'a', 1)\n"),
    ("dict_multi_key",
     "get_dict_tuple (D, ['a','b'], [], R)",
     "create_dict (D)\nset_dict_tuple (D, 'a', 1)\n"),
    ("dict_unknown_genparam",
     "get_dict_param (D, 'param_names', [], P)",
     "create_dict (D)\n"),
    ("dict_set_bad_key",
     "set_dict_tuple (D, 1.5, 15)",
     "create_dict (D)\n"),
    ("count_obj_on_tuple",
     "count_obj (NotAnObject, N)",
     "NotAnObject := 1\n"),
    ("count_obj_deleted",
     "count_obj (Reg, N)",
     "gen_rectangle1 (Reg, 1, 2, 3, 4)\nclear_obj (Reg)\n"),
    ("select_shape_bad_feature",
     "select_shape (Reg, Sel, 'no_such_feature', 'and', 1, 999)",
     "gen_rectangle1 (Reg, 1, 2, 3, 4)\n"),
    ("tuple_index_out_of_range",
     "V := T[9]",
     "T := [1, 2]\n"),
    ("tuple_index_negative",
     "V := T[-1]",
     "T := [1, 2]\n"),
    ("dict_expr_missing_key",
     "V := D.['zz']",
     "create_dict (D)\nset_dict_tuple (D, 'a', 1)\n"),
    ("arithmetic_string_fail",
     "V := 'abc' / 0",
     ""),
    ("wrong_par_count",
     "read_image (Img)",
     ""),
    ("window_missing",
     "dev_set_window (12345)",
     ""),
]

CONTEXTS = {
    "stmt": "{body}",
    "in_try": "try\n{body}\ncatch (Exc)\n  caught := Exc\nendtry",
}

MARKER = "marker := 1"


def classify(stdout: str, stderr: str, rc: int) -> dict:
    dumped = {}
    for line in stdout.splitlines():
        if ":" in line:
            name = line.split(":", 1)[0].strip()
            if name and name.replace("_", "").isalnum():
                dumped[name] = line.split(":", 1)[1].strip()
    blob = stdout + "\n" + stderr
    code = None
    for token in ("Error #", "Extended error #"):
        idx = blob.find(token)
        if idx >= 0:
            digits = ""
            for ch in blob[idx + len(token):]:
                if ch.isdigit():
                    digits += ch
                else:
                    break
            if digits and code is None:
                code = int(digits)
    # every variable is pre-declared, so "present" only means the statement
    # compiled.  The shipped hrun prints no dump at all when a run fails, ours
    # dumps what it has, so the reliable "did it continue" signal is whether an
    # error was reported, not whether the marker showed up.
    return {
        "rc": rc,
        "continued": code is None,
        "code": code,
        "caught": dumped.get("caught", "[]") not in ("[]", ""),
        "dump_keys": sorted(dumped),
    }


def run_case(exe: Path, setup: str, body: str, context: str) -> dict:
    inner = body + "\n" + MARKER
    text = setup + (CONTEXTS[context].format(body=inner)) + "\n"
    parts = []
    for ln in text.splitlines():
        if ln.strip():
            parts.append("<l>%s</l>" % ln.rstrip())
    script = HEAD + "\n".join(parts) + "\n" + TAIL
    tmp = ROOT / "tests" / "hdev" / TMP_NAME
    tmp.write_text(script, encoding="utf-8", newline="\n")
    try:
        proc = subprocess.run([str(exe), "-d", str(tmp)], capture_output=True,
                              text=True, cwd=str(ROOT / "bin"))
    finally:
        if tmp.exists():
            tmp.unlink()
    return classify(proc.stdout or "", proc.stderr or "", proc.returncode)


def measure(exe: Path) -> list:
    rows = []
    for label, stmt, setup in CASES:
        for context in CONTEXTS:
            r = run_case(exe, setup, stmt, context)
            rows.append({
                "error": label,
                "context": context,
                "continued": r["continued"],
                "code": r["code"],
                "caught": r["caught"],
            })
    return rows


def render(rows: list) -> str:
    out = ["# Which operator errors let the shipped HDevelop run continue",
           "# measured by tools/probe_silent_failure.py against bin/hrun.exe",
           "# error                        context  continued  code   caught"]
    for r in rows:
        out.append("%-30s %-8s %-10s %-6s %s" % (
            r["error"], r["context"], str(r["continued"]).lower(),
            str(r["code"]), str(r["caught"]).lower()))
    return "\n".join(out) + "\n"


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--compare", action="store_true",
                    help="measure the shipped and our engine, list the rows that differ")
    ap.add_argument("--engine", default=None,
                    help="measure our own hrun instead of the shipped one")
    args = ap.parse_args(argv)

    if args.compare:
        ours = ROOT / "build" / "vs2019-x64" / "out" / "bin" / "Release" / "hrun.exe"
        if not ours.exists():
            print("missing our engine: %s" % ours)
            return 2
        a = {(r["error"], r["context"]): r for r in measure(SHIPPED)}
        b = {(r["error"], r["context"]): r for r in measure(ours)}
        bad = 0
        print("%-30s %-8s %-24s %s" % ("error", "context", "shipped", "ours"))
        for key in sorted(a):
            x, y = a[key], b.get(key)
            if y is None:
                print("%-30s %-8s missing from our run" % key)
                bad += 1
                continue
            if (x["continued"], x["code"], x["caught"]) == (y["continued"], y["code"], y["caught"]):
                continue
            bad += 1
            print("%-30s %-8s cont=%-5s code=%-6s c=%-5s cont=%-5s code=%-6s c=%-5s"
                  % (key[0], key[1], x["continued"], x["code"], x["caught"],
                     y["continued"], y["code"], y["caught"]))
        print("\n%d of %d rows differ" % (bad, len(a)))
        return 0 if bad == 0 else 1

    exe = Path(args.engine) if args.engine else SHIPPED
    if not exe.exists():
        print("missing executable: %s" % exe)
        return 2
    rows = measure(exe)
    text = render(rows)
    if args.engine:
        print(text)
        return 0
    if args.write:
        BASELINE.parent.mkdir(parents=True, exist_ok=True)
        BASELINE.write_text(text, encoding="utf-8", newline="\n")
        print("written: %s" % BASELINE)
        return 0
    if args.check:
        if not BASELINE.exists():
            print("baseline missing, run with --write")
            return 1
        want = BASELINE.read_text(encoding="utf-8").replace("\r\n", "\n")
        if want == text:
            print("RESULT: OK (silent failure baseline is unchanged)")
            return 0
        import difflib
        diff = list(difflib.unified_diff(want.splitlines(), text.splitlines(),
                                         "baseline", "measured", lineterm=""))
        print("\n".join(diff[:60]))
        print("RESULT: FAILED (silent failure behaviour changed)")
        return 1
    print(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
