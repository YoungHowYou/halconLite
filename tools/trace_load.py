"""Walk a DLL's static import graph, loading each module the way the host does
(LOAD_WITH_ALTERED_SEARCH_PATH, so its own folder is the base) and report the
first module that actually fails to load.

Usage: python tools/trace_load.py <start.dll> [<cwd-for-loader>]
The working directory matters because the host finds a few of its own libraries
(pluginsystem.dll etc.) through it.
"""

import os
import subprocess
import sys

DUMPBIN = (r"C:\Program Files (x86)\Microsoft Visual Studio\2019\Community"
           r"\VC\Tools\MSVC\14.29.30133\bin\Hostx64\x64\dumpbin.exe")
PROBE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "pkglprobe.exe")


def imports(dll):
    out = subprocess.run([DUMPBIN, "/nologo", "/dependents", dll],
                         capture_output=True, text=True, errors="ignore").stdout
    names, section = [], None
    for line in out.splitlines():
        low = line.strip().lower()
        if low.startswith("image has the following dependencies"):
            section = "static"
            continue
        if low.startswith("summary"):
            section = None
            continue
        if section and low.endswith(".dll"):
            names.append(low)
    return names


def try_load(path, cwd):
    if not os.path.exists(path):
        return None
    r = subprocess.run([PROBE, path], cwd=cwd, capture_output=True, text=True,
                       errors="ignore")
    return r.returncode


def walk(dll, cwd, seen, depth=0):
    for name in imports(dll):
        base = os.path.dirname(dll)
        cand = os.path.join(base, name)
        if not os.path.exists(cand):
            cand = os.path.join(cwd, name)
        if not os.path.exists(cand):
            cand = os.path.join(r"C:\Windows\System32", name)
        if not os.path.exists(cand):
            cand = os.path.join(r"C:\Windows\System32\downlevel", name)
        if not os.path.exists(cand):
            print("  " * depth + "NOT FOUND: " + name + "  (imported by " +
                  os.path.basename(dll) + ")")
            continue
        key = os.path.basename(cand).lower()
        if key in seen:
            continue
        seen.add(key)
        rc = try_load(cand, cwd)
        if rc == 1:
            print("  " * depth + "LOAD FAIL: " + cand)
            walk(cand, cwd, seen, depth + 1)


def main():
    start = os.path.abspath(sys.argv[1])
    cwd = os.path.abspath(sys.argv[2]) if len(sys.argv) > 2 else os.path.dirname(start)
    print("start:", start)
    print("cwd  :", cwd)
    walk(start, cwd, {os.path.basename(start).lower()})


if __name__ == "__main__":
    main()
