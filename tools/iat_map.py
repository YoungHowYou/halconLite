"""iat_map.py -- map IAT slots of a PE to imported symbol names.

Used to resolve `call qword ptr [rip + disp]` targets in the shipped binaries
back to the halcon.dll / halconc.dll export they bind to.

    python tools\iat_map.py bin\halconc.dll halcon.dll
    python tools\iat_map.py bin\halconc.dll halcon.dll 0x134520 0x134528 0x1343e0
"""

from __future__ import annotations

import struct
import sys

from pe_reader import PE


def slots(path: str, dll: str | None = None) -> dict[int, str]:
    pe = PE(path)
    data = pe.data
    width = 8 if pe.pe32plus else 4
    rva, _size = pe._dir(1)
    if not rva:
        return {}
    off = pe.rva_to_off(rva)
    result: dict[int, str] = {}
    while True:
        ilt, _ts, _fc, name_rva, iat = struct.unpack_from("<IIIII", data, off)
        if name_rva == 0:
            break
        name = pe._cstr(pe.rva_to_off(name_rva))
        if dll is None or name.lower() == dll.lower():
            thunk = pe.rva_to_off(ilt or iat)
            k = 0
            while True:
                value = struct.unpack_from("<Q" if pe.pe32plus else "<I", data, thunk)[0]
                if value == 0:
                    break
                if not (value >> (63 if pe.pe32plus else 31)):
                    result[iat + k * width] = pe._cstr(pe.rva_to_off(value & 0x7FFFFFFF) + 2)
                thunk += width
                k += 1
        off += 20
    return result


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print(__doc__)
        return 2
    path = argv[1]
    dll = argv[2] if len(argv) > 2 and not argv[2].startswith("0x") else None
    table = slots(path, dll)
    wanted = [int(a, 16) for a in argv[2:] if a.startswith("0x")]
    if wanted:
        for rva in wanted:
            print(f"0x{rva:x} -> {table.get(rva, '<unmapped>')}")
        return 0
    for rva in sorted(table):
        print(f"0x{rva:08x} {table[rva]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))