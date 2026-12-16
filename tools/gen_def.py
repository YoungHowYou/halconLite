"""gen_def.py -- write the .def files the DLLs export through.

    python tools/gen_def.py

The export lists already exist as baseline/<dll>.exports.txt (produced by
tools/make_baseline.py from the shipped DLLs). A .def is the same list in
linker syntax, so the build can express "export exactly these symbols" instead
of relying on __declspec(dllexport), which would put the HALCON/C++ objects
into both halconcpp.dll and hdevenginecpp.dll.
"""
from __future__ import annotations

import io
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# The build passes its own binary dir so the .def lands where CMake looks.
OUT_DIR = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "def")

TARGETS = ["halconcpp"]

# hdevenginecpp re-exports 735 symbols it shares with halconcpp. The shipped DLL
# statically contains the HALCON/C++ classes; this build links halconcpp.lib and
# forwards those symbols instead, so the export table stays at exactly 1065.
FORWARD_FROM = {"hdevenginecpp": "halconcpp"}

# The standalone runtime deliberately carries no HALCON name. These values must
# match the OUTPUT_NAME properties in the CMake targets.
RENAMED_RUNTIME = {
    "halcon": "litecore",
    "halconc": "litecapi",
    "halconcpp": "litecpp",
    "hdevenginecpp": "litedevengine",
}


def runtime_name(dll: str) -> str:
    return RENAMED_RUNTIME.get(dll, dll)


def emit(dll: str) -> int:
    src = os.path.join(ROOT, "baseline", "%s.exports.txt" % dll)
    dst = os.path.join(OUT_DIR, "%s.def" % dll)
    names = []
    for line in io.open(src, encoding="utf-8", errors="replace"):
        line = line.rstrip("\r\n")
        if not line.strip() or line.lstrip().startswith("#"):
            continue
        names.append(line.strip())
    os.makedirs(OUT_DIR, exist_ok=True)
    body = ["LIBRARY %s" % runtime_name(dll), "EXPORTS"] + ["  " + n for n in names]
    io.open(dst, "w", encoding="ascii", newline="\n").write("\n".join(body) + "\n")
    print("%-16s %5d symbols -> %s" % (dll, len(names), dst))
    return len(names)


def emit_forwarding(dll: str, source: str) -> int:
    """Symbols listed in source's baseline are forwarded to that DLL."""
    provided = set()
    src_list = os.path.join(ROOT, "baseline", "%s.exports.txt" % source)
    for line in io.open(src_list, encoding="utf-8", errors="replace"):
        line = line.strip()
        if line and not line.startswith("#"):
            provided.add(line)

    own = os.path.join(ROOT, "baseline", "%s.exports.txt" % dll)
    # Special members not declared in the stock SDK header: the compiler
    # emits the ones it can implicitly, and the rest are never odr-used.
    skip = {
        "??0HDevEngine@HDevEngineCpp@@QEAA@$$QEAV01@@Z",
        "??4HDevEngine@HDevEngineCpp@@QEAAAEAV01@$$QEAV01@@Z",
        "??4HDevEngine@HDevEngineCpp@@QEAAAEAV01@AEBV01@@Z",
    } if dll == "hdevenginecpp" else set()
    forward, plain = [], []
    for line in io.open(own, encoding="utf-8", errors="replace"):
        line = line.strip()
        if not line or line.startswith("#") or line in skip:
            continue
        (forward if line in provided else plain).append(line)

    dst = os.path.join(OUT_DIR, "%s.def" % dll)
    os.makedirs(OUT_DIR, exist_ok=True)
    body = ["LIBRARY %s" % runtime_name(dll), "EXPORTS"]
    body += ["  %s = %s.%s" % (n, runtime_name(source), n) for n in forward]
    body += ["  " + n for n in plain]
    io.open(dst, "w", encoding="ascii", newline="\n").write("\n".join(body) + "\n")
    print("%-16s %5d forwarded + %4d own -> %s"
          % (dll, len(forward), len(plain), dst))
    return len(forward) + len(plain)


def main() -> int:
    total = 0
    for dll in TARGETS:
        total += emit(dll)
    for dll, source in FORWARD_FROM.items():
        total += emit_forwarding(dll, source)
    print("total exports declared: %d" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
