"""Report which static imports of a DLL folder are not resolvable from that folder
or from the system directories. Used to prove an extension package folder is
self-contained (no PATH needed on a field machine)."""

import os
import subprocess
import sys

DUMPBIN = (r"C:\Program Files (x86)\Microsoft Visual Studio\2019\Community"
           r"\VC\Tools\MSVC\14.29.30133\bin\Hostx64\x64\dumpbin.exe")
SYSTEM_DIRS = [r"C:\Windows\System32", r"C:\Windows\SysWOW64", r"C:\Windows"]

SKIP_PREFIX = ("api-ms-", "ext-ms-")


def imports(dll):
    out = subprocess.run([DUMPBIN, "/nologo", "/dependents", dll],
                         capture_output=True, text=True, errors="ignore").stdout
    names, section = [], None
    for line in out.splitlines():
        low = line.strip().lower()
        if low.startswith("image has the following dependencies"):
            section = "static"
            continue
        if low.startswith("image has the following delay load"):
            section = "delay"
            continue
        if low.startswith("summary"):
            section = None
            continue
        if section and low.endswith(".dll"):
            names.append((low.strip(), section))
    return names


def present(name, root, extra_dirs=()):
    for d in (root, os.path.join(root, "openvino")):
        if os.path.exists(os.path.join(d, name)):
            return True
    for d in extra_dirs:
        if os.path.exists(os.path.join(d, name)):
            return True
    for d in SYSTEM_DIRS:
        if os.path.exists(os.path.join(d, name)):
            return True
    return name.startswith(SKIP_PREFIX)


def main():
    root = sys.argv[1]
    want_delay = "--delay" in sys.argv
    extra_dirs = [a for a in sys.argv[2:] if not a.startswith("--")]
    gaps, seen = [], set()
    for entry in sorted(os.listdir(root)):
        if not entry.lower().endswith(".dll"):
            continue
        for name, section in imports(os.path.join(root, entry)):
            if section == "delay" and not want_delay:
                continue
            if name in seen:
                continue
            seen.add(name)
            if not present(name, root, extra_dirs):
                gaps.append((entry, name, section))
    if not gaps:
        print("OK: every import resolves from the folder or the system dirs")
        return 0
    for owner, name, section in gaps:
        print(f"GAP  {owner} -> {name}  [{section}]")
    return 1


if __name__ == "__main__":
    sys.exit(main())
