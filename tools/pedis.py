"""pedis.py -- minimal PE reader + x86-64 disassembler for verification work.

REA/Ghidra is the primary reverse engineering route for this project, but it
needs a running Ghidra backend and times out on halcon.dll (85 MB). This script
covers the narrow case "what does this exported function call", which is enough
to confirm a forwarding body against the shipped binary.

Usage:
    python tools/pedis.py exports   <dll> [substring ...]
    python tools/pedis.py disasm    <dll> <symbol> [instruction count]
    python tools/pedis.py calls     <dll> <symbol> [byte limit]

`calls` decodes only direct `call rel32` / `jmp rel32` and the two RIP relative
forms (`call qword ptr [rip+x]`, `jmp qword ptr [rip+x]`), then resolves each
target through the export table and the import table. That answers "who does
this function delegate to" without a full analysis pass.

Only the standard library and capstone are required.
"""
from __future__ import annotations

import struct
import sys

import capstone


class Pe:
    def __init__(self, path: str):
        self.data = open(path, "rb").read()
        self.path = path
        pe_off = struct.unpack_from("<I", self.data, 0x3C)[0]
        if self.data[pe_off:pe_off + 4] != b"PE\0\0":
            raise ValueError("not a PE file")

        nsec = struct.unpack_from("<H", self.data, pe_off + 6)[0]
        opt = pe_off + 24
        magic = struct.unpack_from("<H", self.data, opt)[0]
        if magic != 0x20B:
            raise ValueError("not PE32+ (x64)")
        self.image_base = struct.unpack_from("<Q", self.data, opt + 24)[0]
        self.size_of_headers = struct.unpack_from("<I", self.data, opt + 60)[0]

        self.sections = []
        sec_off = opt + 240
        for i in range(nsec):
            o = sec_off + i * 40
            name = self.data[o:o + 8].rstrip(b"\0").decode("ascii", "replace")
            vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII",
                                                               self.data, o + 8)
            self.sections.append((name, vaddr, vsize, rawptr, rawsize))

        dirs = opt + 112
        self.export_rva = struct.unpack_from("<I", self.data, dirs)[0]
        self.import_rva = struct.unpack_from("<I", self.data, dirs + 8)[0]
        self.exports = self._read_exports()
        self.by_rva = {rva: name for name, rva in self.exports.items()}
        self.imports = self._read_imports()

    # -- address translation ------------------------------------------------
    def rva_to_off(self, rva: int):
        for _name, vaddr, vsize, rawptr, rawsize in self.sections:
            if vaddr <= rva < vaddr + max(vsize, rawsize):
                return rawptr + (rva - vaddr)
        return None

    def va_to_rva(self, va: int) -> int:
        return va - self.image_base

    # -- export table -------------------------------------------------------
    def _read_exports(self) -> dict[str, int]:
        out: dict[str, int] = {}
        if not self.export_rva:
            return out
        eo = self.rva_to_off(self.export_rva)
        if eo is None:
            return out
        nfun, nnam = struct.unpack_from("<II", self.data, eo + 20)
        addr_rva, name_rva, ord_rva = struct.unpack_from("<III",
                                                         self.data, eo + 28)
        aoff, noff, ooff = (self.rva_to_off(addr_rva), self.rva_to_off(name_rva),
                            self.rva_to_off(ord_rva))
        for i in range(nnam):
            nrva = struct.unpack_from("<I", self.data, noff + i * 4)[0]
            o = self.rva_to_off(nrva)
            end = self.data.index(b"\0", o)
            name = self.data[o:end].decode("ascii", "replace")
            idx = struct.unpack_from("<H", self.data, ooff + i * 2)[0]
            frva = struct.unpack_from("<I", self.data, aoff + idx * 4)[0]
            out[name] = frva
        return out

    # -- import table -------------------------------------------------------
    def _read_imports(self) -> dict[int, str]:
        """slot RVA -> "DLL!name"."""
        out: dict[int, str] = {}
        if not self.import_rva:
            return out
        o = self.rva_to_off(self.import_rva)
        if o is None:
            return out
        while True:
            ilt, _ts, _fwd, name_rva, iat = struct.unpack_from(
                "<IIIII", self.data, o)
            if name_rva == 0:
                break
            no = self.rva_to_off(name_rva)
            end = self.data.index(b"\0", no)
            dll = self.data[no:end].decode("ascii", "replace")
            thunk = ilt or iat
            k = 0
            while True:
                to = self.rva_to_off(thunk + k * 8)
                val = struct.unpack_from("<Q", self.data, to)[0]
                if val == 0:
                    break
                if not (val >> 63):  # imported by name
                    hint_off = self.rva_to_off((val & 0x7FFFFFFF) + 2)
                    if hint_off is not None:
                        e = self.data.index(b"\0", hint_off)
                        out[iat + k * 8] = "%s!%s" % (
                            dll, self.data[hint_off:e].decode("ascii", "replace"))
                k += 1
            o += 20
        return out

    # -- lookup -------------------------------------------------------------
    def resolve(self, va: int) -> str:
        rva = self.va_to_rva(va)
        if rva in self.by_rva:
            return "EXPORT " + self.by_rva[rva]
        if rva in self.imports:
            return "IAT    " + self.imports[rva]
        for _n, vaddr, vsize, _rp, _rs in self.sections:
            if vaddr <= rva < vaddr + vsize:
                return "local  +0x%X" % (rva - vaddr)
        return "0x%X" % va


def disasm(pe: Pe, va: int, count: int = 40):
    rva = pe.va_to_rva(va)
    off = pe.rva_to_off(rva)
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    md.detail = True
    code = pe.data[off:off + 512]
    rows = []
    for ins in md.disasm(code, va):
        target = None
        text = "%s %s" % (ins.mnemonic, ins.op_str)
        # direct rel32 call/jmp
        if ins.mnemonic in ("call", "jmp") and ins.op_str.startswith("0x"):
            try:
                target = int(ins.op_str, 16)
            except ValueError:
                target = None
        # rip relative memory operand
        if target is None:
            for op in ins.operands:
                if op.type == capstone.x86.X86_OP_MEM and \
                        op.mem.base == capstone.x86.X86_REG_RIP:
                    slot = ins.address + ins.size + op.mem.disp
                    if slot - pe.image_base in pe.imports:
                        target = slot
                    break
        note = pe.resolve(target) if target is not None else ""
        rows.append((ins.address, text, note))
        if len(rows) >= count:
            break
    return rows


def main(argv: list[str]) -> int:
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd, path = argv[1], argv[2]
    pe = Pe(path)
    if cmd == "exports":
        pats = argv[3:]
        hits = [(n, r) for n, r in pe.exports.items()
                if not pats or any(p.lower() in n.lower() for p in pats)]
        print("%d export(s), %d matching" % (len(pe.exports), len(hits)))
        for n, r in sorted(hits)[:200]:
            print("  %-70s 0x%X" % (n, r))
        return 0
    if cmd in ("disasm", "calls"):
        if len(argv) < 4:
            print("need a symbol name or an RVA")
            return 2
        want = argv[3]
        rva = pe.exports.get(want)
        if rva is None:
            try:
                rva = int(want, 0) - pe.image_base if want.lower().startswith(
                    "0x1") else int(want, 0)
            except ValueError:
                print("symbol %r not exported; pass an RVA instead" % want)
                return 2
        count = int(argv[4]) if len(argv) > 4 else (200 if cmd == "calls" else 40)
        for addr, text, note in disasm(pe, pe.image_base + rva, count):
            if cmd == "calls" and not note:
                continue
            print("  0x%X  %-46s %s" % (addr, text, note))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
