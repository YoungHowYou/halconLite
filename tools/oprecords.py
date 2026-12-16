"""oprecords.py -- locate and read the operator record table of halcon.dll.

The introspection operators read a 0x130 byte record per operator; the name is
at +0x10. This tool finds the table through the global pointer used by
HOIGet_LogicalName and prints a few records so the metadata layout can be
mapped without guessing.
"""

from __future__ import annotations

import struct
import sys

sys.path.insert(0, 'tools')

from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from pe_reader import PE

PATH = 'bin/halcon.dll'
pe = PE(PATH)
d = pe.data
ib = struct.unpack_from('<Q', d, pe.opt + 0x18)[0]
md = Cs(CS_ARCH_X86, CS_MODE_64)


def q(va: int) -> int:
    off = pe.rva_to_off(va - ib)
    return struct.unpack_from('<Q', d, off)[0]


def cstr(va: int) -> str:
    off = pe.rva_to_off(va - ib)
    end = d.index(b'\0', off)
    return d[off:end].decode('latin1')


def globals_used(func_rva: int, count: int) -> list[tuple[int, int, str]]:
    off = pe.rva_to_off(func_rva)
    out = []
    for ins in md.disasm(d[off:off + count], ib + func_rva):
        if 'rip + ' in ins.op_str and 'qword ptr' in ins.op_str:
            disp = int(ins.op_str.split('rip + ')[1].rstrip(']'), 16)
            target = ins.address + ins.size + disp
            out.append((ins.address, target, ins.op_str))
    return out


for name, rva, cnt in (('HOIGet_LogicalName', 0x834700, 0x50),
                       ('HGVGet_NumOp', 0x834080, 0x10)):
    print('==', name)
    for addr, target, text in globals_used(rva, cnt):
        try:
            value = q(target)
        except Exception:
            value = None
        print(f'  {hex(addr)} -> slot {hex(target)} value {hex(value) if value else value}')