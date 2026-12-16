#!/usr/bin/env python3
"""Disassemble a range of halcon.dll (.text RVA-based) with Capstone."""
import struct
import sys

from capstone import Cs, CS_ARCH_X86, CS_MODE_64

PATH = "bin/halcon.dll"


def sections(data):
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    optsz = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    out = []
    for i in range(nsec):
        name, vsize, vaddr, rawsize, rawptr = struct.unpack_from(
            "<8sIIII", data, opt + optsz + i * 40)
        out.append((name.rstrip(b"\0").decode(), vaddr, vsize, rawptr, rawsize))
    return out


def main():
    rva = int(sys.argv[1], 16) if not sys.argv[1].startswith("0x") else int(sys.argv[1], 16)
    count = int(sys.argv[2]) if len(sys.argv) > 2 else 800
    data = open(PATH, "rb").read()
    for name, vaddr, vsize, rawptr, rawsize in sections(data):
        if name == ".text" and vaddr <= rva < vaddr + rawsize:
            off = rawptr + (rva - vaddr)
            code = data[off:off + count * 16]
            break
    else:
        raise SystemExit("rva not in .text")
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    addr = 0x180000000 + rva
    n = 0
    for ins in md.disasm(code, addr):
        print("0x%x: %-10s %s %s" % (ins.address, ins.bytes.hex(), ins.mnemonic, ins.op_str))
        n += 1
        if n >= count:
            break


main()
