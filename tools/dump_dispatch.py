"""dump_dispatch.py -- dump the shipped operator dispatch table.

halcon.dll builds its operator tables on the heap at run time, so they cannot be
read from the file. This tool loads the shipped runtime, initialises it (one
operator call does that), then reads the two tables through the globals that
CCallHProc and HOIGet_LogicalName use:

    halcon.dll + 0x4AA5298  ->  dispatch table, 16 bytes per entry
                                [+0x00] function pointer, [+0x08] status
    halcon.dll + 0x4AA5290  ->  record table, 0x130 bytes per entry
                                [+0x10] logical name

    python tools/dump_dispatch.py

Writes baseline/operator_dispatch.txt:
    opid \t name \t fn_rva \t status
"""

from __future__ import annotations

import ctypes
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from probe_opinfo import load  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent

SLOT_DISPATCH = 0x4AA5298
SLOT_RECORDS = 0x4AA5290
RECORD_SIZE = 0x130


def main() -> int:
    lib, hal, Hctuple = load()
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.GetModuleHandleW.restype = ctypes.c_void_p
    base = k32.GetModuleHandleW(ctypes.c_wchar_p("halcon.dll"))
    if not base:
        print("halcon.dll is not loaded")
        return 1

    pattern = Hctuple()
    names = Hctuple()
    lib.F_create_tuple_s(ctypes.byref(pattern), b"")
    if lib.T_get_operator_name(ctypes.byref(pattern), ctypes.byref(names)) != 2:
        print("initialisation failed")
        return 1
    count = names.num

    def u64(a):
        return ctypes.cast(a, ctypes.POINTER(ctypes.c_uint64))[0]

    def u32(a):
        return ctypes.cast(a, ctypes.POINTER(ctypes.c_uint32))[0]

    dispatch = u64(base + SLOT_DISPATCH)
    records = u64(base + SLOT_RECORDS)
    print(f"base {hex(base)} dispatch {hex(dispatch)} records {hex(records)}")

    out = ROOT / "baseline" / "operator_dispatch.txt"
    outside = 0
    with open(out, "w", encoding="utf-8", newline="\n") as fh:
        fh.write("# operator dispatch table read from the running halcon.dll\n")
        fh.write("# opid\tname\tfn_rva\tstatus\n")
        for i in range(count):
            fn = u64(dispatch + i * 16)
            status = u32(dispatch + i * 16 + 8)
            name_ptr = u64(records + i * RECORD_SIZE + 0x10)
            name = ctypes.string_at(name_ptr).decode("latin1") if name_ptr else ""
            rva = fn - base if base <= fn < base + 0x6000000 else 0
            if rva == 0:
                outside += 1
            fh.write(f"{i}\t{name}\t0x{rva:x}\t{status}\n")
    print("wrote", out, "entries with fn outside the module:", outside)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())