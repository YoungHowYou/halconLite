"""pe_slice.py -- wrap a virtual-address window of a PE into a minimal PE.

Windows Ghidra only admits native PE images (or raw 6502), so a headerless
slice of the 85 MB shipped halcon.dll cannot be opened directly. This tool cuts
the requested window and rebuilds a small but legal PE around it, keeping the
original ImageBase and the original virtual address of the slice. Ghidra then
maps the slice where it really lives, so RIP relative references and absolute
immediates inside the window resolve exactly as in the full image.

Every function of interest is declared in an export table, because that is how
Ghidra learns a function entry inside a stripped section.

    python tools/pe_slice.py bin/halcon.dll --rva 0xd60000 --size 0xf000 ^
        --export write_message=0xd69380 --export read_message=0xd6a680 ^
        --entry 0xd60000 -o build/dictmsg.dll

Add `--entry <rva>` whenever the window does not start on a function boundary.
Without it Ghidra starts one procedure at AddressOfEntryPoint and swallows every
export that lives inside that range.

The result is an analysis aid, never a runnable binary: there is no import
table, no exception directory and no relocations.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pe_reader import PE

IMAGE_BASE = 0x180000000
FILE_ALIGN = 0x200
SECT_ALIGN = 0x1000


def align(value: int, to: int) -> int:
    return (value + to - 1) // to * to


def build_edata(base_rva: int, exports) -> bytes:
    """Export directory for (name, func_rva) pairs."""
    names = sorted(exports, key=lambda kv: kv[0])
    count = len(names)
    dir_size = 40
    funcs_off = dir_size
    nameptr_off = funcs_off + 4 * count
    ord_off = nameptr_off + 4 * count
    str_off = ord_off + 2 * count

    strings = bytearray()
    name_rvas = []
    for name, _ in names:
        name_rvas.append(base_rva + str_off + len(strings))
        strings += name.encode("ascii") + b"\0"

    out = bytearray()
    # Export Directory Table
    out += struct.pack("<IIHHIIIIIII",
                       0,                       # Characteristics
                       0,                       # TimeDateStamp
                       0, 0,                    # Major/Minor version
                       base_rva + str_off,      # Name (library name)
                       1,                       # Base
                       count,                   # NumberOfFunctions
                       count,                   # NumberOfNames
                       base_rva + funcs_off,    # AddressOfFunctions
                       base_rva + nameptr_off,  # AddressOfNames
                       base_rva + ord_off)      # AddressOfNameOrdinals
    for _, func_rva in names:
        out += struct.pack("<I", func_rva)
    for rva in name_rvas:
        out += struct.pack("<I", rva)
    for i in range(count):
        out += struct.pack("<H", i)
    out += strings
    out += b"slice.dll\0"
    return bytes(out)


def build(src: PE, rva: int, size: int, exports, entry=None) -> bytes:
    if rva % SECT_ALIGN:
        raise SystemExit("rva must be section aligned (0x%x)" % SECT_ALIGN)
    off = src.rva_to_off(rva)
    if off < 0:
        raise SystemExit("rva 0x%x is not mapped" % rva)
    body = src.data[off:off + size]
    if len(body) != size:
        raise SystemExit("window runs past the file")

    text_raw = align(size, FILE_ALIGN)
    edata = build_edata(align(rva + size, SECT_ALIGN), exports) if exports else b""
    edata_rva = align(rva + size, SECT_ALIGN)
    edata_raw = align(len(edata), FILE_ALIGN)

    headers = bytearray(0x200)
    headers[0:2] = b"MZ"
    struct.pack_into("<I", headers, 0x3C, 0x40)
    headers[0x40:0x44] = b"PE\0\0"
    coff = 0x44
    nsect = 2 if edata else 1
    struct.pack_into("<HHIIIHH", headers, coff, 0x8664, nsect, 0, 0, 0, 240, 0x0002)
    opt = coff + 20
    struct.pack_into("<H", headers, opt, 0x20B)
    struct.pack_into("<I", headers, opt + 4, text_raw + edata_raw)      # SizeOfCode
    struct.pack_into("<I", headers, opt + 16, rva if entry is None else entry)  # EntryPoint
    struct.pack_into("<I", headers, opt + 20, rva)                      # BaseOfCode
    struct.pack_into("<Q", headers, opt + 24, IMAGE_BASE)
    struct.pack_into("<I", headers, opt + 32, SECT_ALIGN)
    struct.pack_into("<I", headers, opt + 36, FILE_ALIGN)
    struct.pack_into("<H", headers, opt + 40, 10)
    struct.pack_into("<H", headers, opt + 48, 10)
    size_of_image = align(edata_rva + edata_raw, SECT_ALIGN) if edata else align(rva + size, SECT_ALIGN)
    struct.pack_into("<I", headers, opt + 56, size_of_image)
    struct.pack_into("<I", headers, opt + 60, 0x200)
    struct.pack_into("<H", headers, opt + 68, 3)                        # CONSOLE
    struct.pack_into("<I", headers, opt + 108, 16)                      # data dirs
    if edata:
        struct.pack_into("<II", headers, opt + 112, edata_rva, len(edata))

    sect = opt + 240
    headers[sect:sect + 8] = b".text\0\0\0"
    struct.pack_into("<IIII", headers, sect + 8, size, rva, text_raw, 0x200)
    struct.pack_into("<I", headers, sect + 36, 0x60000020)
    if edata:
        # the second section header lives inside the reserved 0x200 header area
        struct.pack_into("<8sIIII", headers, sect + 40, b".edata\0\0",
                         len(edata), edata_rva, edata_raw, 0x200 + text_raw)
        struct.pack_into("<I", headers, sect + 40 + 36, 0x40000040)
    raw = bytes(headers) + body + b"\0" * (text_raw - size)
    if edata:
        raw += edata + b"\0" * (edata_raw - len(edata))
    return raw


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("dll")
    ap.add_argument("--rva", required=True)
    ap.add_argument("--size", required=True)
    ap.add_argument("--export", action="append", default=[],
                    help="name=rva, repeatable")
    ap.add_argument("--entry", default=None,
                    help="rva to record as AddressOfEntryPoint (default: --rva). "
                         "Point it away from the window when the first bytes are "
                         "not the start of a function, otherwise Ghidra treats the "
                         "whole window as one entry procedure and never creates "
                         "the exported functions.")
    ap.add_argument("-o", "--out", required=True)
    args = ap.parse_args()
    exports = []
    for item in args.export:
        name, _, addr = item.partition("=")
        exports.append((name, int(addr, 16)))
    src = PE(args.dll)
    entry = int(args.entry, 16) if args.entry is not None else None
    data = build(src, int(args.rva, 16), int(args.size, 16), exports, entry)
    Path(args.out).write_bytes(data)
    print("wrote %s (%d bytes), %d exports" % (args.out, len(data), len(exports)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())