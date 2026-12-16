"""Minimal PE export/import reader.

Reads the export name table and the import descriptor table of a PE32/PE32+
image without third party dependencies. Used by the baseline tooling so that
symbol comparisons never depend on a disassembler being available.
"""

from __future__ import annotations

import struct
from typing import Dict, List


class PE:
    def __init__(self, path: str) -> None:
        with open(path, "rb") as fh:
            self.data = fh.read()
        if self.data[:2] != b"MZ":
            raise ValueError(f"{path}: not an MZ image")
        e_lfanew = struct.unpack_from("<I", self.data, 0x3C)[0]
        if self.data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
            raise ValueError(f"{path}: missing PE signature")
        self.coff = e_lfanew + 4
        self.machine = struct.unpack_from("<H", self.data, self.coff)[0]
        nsec = struct.unpack_from("<H", self.data, self.coff + 2)[0]
        opt_size = struct.unpack_from("<H", self.data, self.coff + 16)[0]
        self.opt = self.coff + 20
        self.pe32plus = struct.unpack_from("<H", self.data, self.opt)[0] == 0x20B
        self.dd = self.opt + (112 if self.pe32plus else 96)
        self.sections = []
        base = self.opt + opt_size
        for i in range(nsec):
            off = base + 40 * i
            vsize, vaddr, rsize, raw = struct.unpack_from("<IIII", self.data, off + 8)
            self.sections.append((vaddr, max(vsize, rsize), raw))

    def rva_to_off(self, rva: int) -> int:
        for vaddr, size, raw in self.sections:
            if vaddr <= rva < vaddr + size:
                return raw + (rva - vaddr)
        raise ValueError(f"rva 0x{rva:x} is outside every section")

    def _cstr(self, off: int) -> str:
        end = self.data.index(b"\0", off)
        return self.data[off:end].decode("latin1")

    def _dir(self, index: int) -> tuple:
        return struct.unpack_from("<II", self.data, self.dd + 8 * index)

    def has_clr(self) -> bool:
        rva, size = self._dir(14)
        return rva != 0 and size != 0

    def exports(self) -> List[str]:
        rva, size = self._dir(0)
        if not rva:
            return []
        off = self.rva_to_off(rva)
        (_flags, _ts, _maj, _min, _name, _base, nfuncs,
         nnames, _afuncs, anames, _aords) = struct.unpack_from("<IIHHIIIIIII", self.data, off)
        if not anames:
            return []
        table = self.rva_to_off(anames)
        names = []
        for i in range(nnames):
            name_rva = struct.unpack_from("<I", self.data, table + 4 * i)[0]
            names.append(self._cstr(self.rva_to_off(name_rva)))
        return names

    def image_base(self) -> int:
        return struct.unpack_from("<Q" if self.pe32plus else "<I",
                                  self.data, self.opt + (24 if self.pe32plus else 28))[0]

    def export_rvas(self) -> Dict[str, int]:
        """Export name -> RVA. Unlike exports() this keeps the address, so a
        caller can feed a disassembler with the entry points by name."""
        rva, size = self._dir(0)
        if not rva:
            return {}
        off = self.rva_to_off(rva)
        (_flags, _ts, _maj, _min, _name, _base, nfuncs,
         nnames, afuncs, anames, aords) = struct.unpack_from("<IIHHIIIIIII", self.data, off)
        if not anames:
            return {}
        table = self.rva_to_off(anames)
        funcs = self.rva_to_off(afuncs)
        ords = self.rva_to_off(aords)
        result: Dict[str, int] = {}
        for i in range(nnames):
            name_rva = struct.unpack_from("<I", self.data, table + 4 * i)[0]
            ordinal = struct.unpack_from("<H", self.data, ords + 2 * i)[0]
            if ordinal >= nfuncs:
                continue
            result[self._cstr(self.rva_to_off(name_rva))] = \
                struct.unpack_from("<I", self.data, funcs + 4 * ordinal)[0]
        return result

    def imports(self) -> Dict[str, List[str]]:
        rva, size = self._dir(1)
        if not rva:
            return {}
        result: Dict[str, List[str]] = {}
        off = self.rva_to_off(rva)
        while True:
            ilt, _ts, _fc, name_rva, iat = struct.unpack_from("<IIIII", self.data, off)
            if name_rva == 0:
                break
            dll = self._cstr(self.rva_to_off(name_rva))
            funcs: List[str] = []
            thunk = self.rva_to_off(ilt or iat)
            width = 8 if self.pe32plus else 4
            while True:
                value = struct.unpack_from("<Q" if self.pe32plus else "<I", self.data, thunk)[0]
                if value == 0:
                    break
                if not (value >> (63 if self.pe32plus else 31)):
                    funcs.append(self._cstr(self.rva_to_off(value & 0x7FFFFFFF) + 2))
                thunk += width
            result[dll] = funcs
            off += 20
        return result
