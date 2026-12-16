#!/usr/bin/env python3
"""Audit a PE image's imports against the DLLs that ship next to it.

pefile stops at 8192 export names on images that export more (halconcpp.dll
exports 14098), so DIRECTORY_ENTRY_EXPORT cannot be trusted for this.  This
script parses the export name table itself.

Usage:
    python tools/pe_import_audit.py bin/hdevelop.exe [--verbose]

Exit code 0 means every imported name was found in the sibling DLL.
"""
import os
import struct
import sys

import pefile


def export_names(path):
    """Every name in the export name table, or None when there is none."""
    pe = pefile.PE(path, fast_load=True)
    try:
        pe.parse_data_directories(
            directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_EXPORT"]])
    except Exception:
        return None
    data = bytes(pe.__data__)
    dd = pe.OPTIONAL_HEADER.DATA_DIRECTORY[0]
    if dd.VirtualAddress == 0 or dd.Size == 0:
        return None
    off = pe.get_offset_from_rva(dd.VirtualAddress)
    (_flags, _ts, _maj, _mnr, _name, _base, _nfunc, nnames,
     _addrfuncs, addrnames, _addrords) = struct.unpack_from("<IIHHIIIIIII", data, off)
    names = set()
    names_off = pe.get_offset_from_rva(addrnames)
    for i in range(nnames):
        rva = struct.unpack_from("<I", data, names_off + 4 * i)[0]
        o = pe.get_offset_from_rva(rva)
        end = data.find(b"\0", o)
        if o < 0 or end < 0:
            continue
        names.add(data[o:end].decode("ascii", "replace"))
    return names


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip())
        return 2
    target = os.path.abspath(argv[1])
    verbose = "--verbose" in argv
    bindir = os.path.dirname(target)

    pe = pefile.PE(target, fast_load=True)
    pe.parse_data_directories(
        directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])

    resolved = 0
    problems = []
    for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
        dll = entry.dll.decode()
        path = os.path.join(bindir, dll)
        if not os.path.exists(path):
            problems.append((dll, "<not next to the target; resolved from the system>"))
            continue
        names = export_names(path)
        if names is None:
            problems.append((dll, "<no export table>"))
            continue
        for imp in entry.imports:
            if imp.name is None:
                continue
            name = imp.name.decode()
            if name in names:
                resolved += 1
            else:
                problems.append((dll, name))

    print("resolved imports: %d" % resolved)
    for dll, name in problems:
        print("  %-28s %s" % (dll, name if verbose else name[:70]))
    if not problems:
        print("ALL IMPORTS RESOLVED FROM SIBLING DLLS")
        return 0
    print("%d unresolved" % len(problems))
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
