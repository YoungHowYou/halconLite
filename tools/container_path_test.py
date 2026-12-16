"""container_path_test.py -- differential test for read_dict/read_message naming.

The shipped runtime appends ".hdict"/".hmsg" only when the literal name does not
open and the trailing extension is not already the wanted one.  This script
builds a set of container files with the local engine, then runs both the
shipped bin/hrun.exe and our build on the same script and compares the observable
outcome: the value read back, or the HALCON error number.

    python tools/container_path_test.py --engine build/vs2019-x64/out/bin/Release/hrun.exe
"""
from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / "build" / "container-path"
ERR = re.compile(r"#(\d+)")
VAL = re.compile(r"V\s*:\s*(\S+)")

HEAD = ('<?xml version="1.0" encoding="utf-8"?>\n'
        '<hdevelop file_version="1.2" halcon_version="24.11.3.0">\n'
        '<procedure name="main">\n<interface/>\n<body>\n')


def script(path: Path, body: str) -> Path:
    path.write_text(HEAD + body + '</body>\n</procedure>\n</hdevelop>',
                    encoding="utf-8", newline="\n")
    return path


def run(exe: Path, hdev: Path):
    proc = subprocess.run([str(exe), "-d", str(hdev)],
                          capture_output=True, text=True, cwd=str(WORK))
    text = (proc.stdout or "") + (proc.stderr or "")
    m = ERR.search(text)
    if m:
        return "err " + m.group(1)
    m = VAL.search(text)
    return "ok " + (m.group(1) if m else "?")


def write_container(engine: Path, kind: str, target: Path, key: int) -> None:
    if kind == "message":
        body = ("<l>create_message (M)</l>\n"
                "<l>set_message_tuple (M, 'k', %d)</l>\n"
                "<l>write_message (M, '%s', [], [])</l>\n"
                % (key, str(target).replace("\\", "/")))
    else:
        body = ("<l>create_dict (M)</l>\n"
                "<l>set_dict_tuple (M, 'k', %d)</l>\n"
                "<l>write_dict (M, '%s', [], [])</l>\n"
                % (key, str(target).replace("\\", "/")))
    hdev = script(WORK / "gen.hdev", body)
    subprocess.run([str(engine), "-d", str(hdev)], capture_output=True,
                   text=True, cwd=str(WORK))


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--engine", required=True)
    ap.add_argument("--shipped", default=str(ROOT / "bin" / "hrun.exe"))
    args = ap.parse_args(argv)
    engine = Path(args.engine).resolve()
    shipped = Path(args.shipped).resolve()

    shutil.rmtree(WORK, ignore_errors=True)
    WORK.mkdir(parents=True)
    P = lambda n: WORK / n

    # files carrying the read-back value
    write_container(engine, "message", P("plain.hmsg"), 11)
    write_container(engine, "message", P("both"), 41)
    write_container(engine, "message", P("both.hmsg"), 42)
    write_container(engine, "message", P("zhmsg.hmsg"), 51)
    write_container(engine, "message", P("ext.hms.hmsg"), 52)
    write_container(engine, "message", P("dotted.hmsg"), 53)
    write_container(engine, "dict", P("d.hdict"), 61)
    write_container(engine, "dict", P("dx.hms.hdict"), 62)
    write_container(engine, "dict", P("dictmsg.hdict"), 63)
    (WORK / "junk.hmsg").write_bytes(b"not a container at all")
    (WORK / "junk.hdict").write_bytes(b"not a container at all")

    # (operator, file name to pass, expectation source: shipped runtime)
    cases = [
        ("read_message", "plain",           "extension appended"),
        ("read_message", "plain.hmsg",      "literal name opens"),
        ("read_message", "both",            "literal name wins over .hmsg"),
        ("read_message", "zhmsg",           "name ends in hmsg but has no dot"),
        ("read_message", "ext.hms",         "other extension still gets .hmsg"),
        ("read_message", "dotted.hmsg",     "already .hmsg"),
        ("read_message", "dictmsg.hdict",   "dict content is 2893"),
        ("read_message", "junk",            "garbage is 2893"),
        ("read_message", "absent",          "missing file is 5200"),
        ("read_dict",    "d",               "extension appended"),
        ("read_dict",    "d.hdict",         "literal name opens"),
        ("read_dict",    "dx.hms",          "other extension still gets .hdict"),
        ("read_dict",    "dictmsg.hdict",   "literal name opens"),
        ("read_dict",    "junk",            "garbage is 5238"),
        ("read_dict",    "absent",          "missing file is 5200"),
    ]

    bad = 0
    for op, name, note in cases:
        getter = "get_dict_tuple" if op == "read_dict" else "get_message_tuple"
        hdev = script(WORK / "probe.hdev",
                      "<l>%s ('%s', [], [], D)</l>\n<l>%s (D, 'k', V)</l>\n"
                      % (op, str(P(name)).replace("\\", "/"), getter))
        want = run(shipped, hdev)
        got = run(engine, hdev)
        flag = "ok  " if want == got else "DIFF"
        if want != got:
            bad += 1
        print("%s %-13s %-14s shipped %-9s ours %-9s %s"
              % (flag, op, name, want, got, note))
    print("compared %d cases, differing %d" % (len(cases), bad))
    shutil.rmtree(WORK, ignore_errors=True)
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))