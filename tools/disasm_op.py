"""disasm_op.py -- focused disassembly of one shipped operator implementation.

The operator bodies live inside halcon.dll and are reachable through
baseline/operator_dispatch.txt (opid -> fn_rva). This tool maps the RVA to a
file offset, disassembles a bounded window with Capstone and annotates every
RIP relative memory operand with the string it points at.

    python tools/disasm_op.py get_dict_param
    python tools/disasm_op.py copy_dict --count 120
"""
from __future__ import annotations
import argparse, io, struct, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent
DLL = ROOT / 'bin' / 'halcon.dll'


def load_dispatch():
    table = {}
    for line in (ROOT / 'baseline' / 'operator_dispatch.txt').read_text(
            encoding='utf-8').splitlines():
        if line.startswith('#') or not line.strip():
            continue
        f = line.split('\t')
        if len(f) >= 4:
            table[f[1]] = int(f[2], 16)
    return table


def pe_mapper(data: bytes):
    """Return rva -> file offset using the PE section table."""
    e_lfanew = struct.unpack_from('<I', data, 0x3c)[0]
    machine = struct.unpack_from('<H', data, e_lfanew + 4)[0]
    nsec = struct.unpack_from('<H', data, e_lfanew + 6)[0]
    opt_size = struct.unpack_from('<H', data, e_lfanew + 20)[0]
    opt = e_lfanew + 24
    image_base = struct.unpack_from('<Q', data, opt + 24)[0]
    secs = []
    off = opt + opt_size
    for i in range(nsec):
        base = off + i * 40
        vsize, vaddr, rsize, raddr = struct.unpack_from('<IIII', data, base + 8)
        secs.append((vaddr, max(vsize, rsize), raddr))
    def rva_to_off(rva):
        for vaddr, vsize, raddr in secs:
            if vaddr <= rva < vaddr + vsize:
                return raddr + (rva - vaddr)
        return None
    return rva_to_off, image_base


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('operator')
    ap.add_argument('--count', type=int, default=200)
    args = ap.parse_args()

    from capstone import Cs, CS_ARCH_X86, CS_MODE_64

    table = load_dispatch()
    if args.operator not in table:
        print('unknown operator', args.operator)
        return 1
    rva = table[args.operator]
    data = DLL.read_bytes()
    rva_to_off, image_base = pe_mapper(data)
    off = rva_to_off(rva)
    if off is None:
        print('rva not mapped')
        return 1
    va0 = image_base + rva
    code = data[off:off + 16 * args.count]
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    print('# %s  rva=0x%x  va=0x%x' % (args.operator, rva, va0))
    for ins in md.disasm(code, va0):
        note = ''
        for op in ins.operands:
            if op.type == 3 and op.mem.base in (41, 0) and op.mem.index == 0:
                if op.mem.base == 41:  # RIP
                    target = ins.address + ins.size + op.mem.disp
                    toff = rva_to_off(target - image_base)
                    if toff is not None:
                        raw = data[toff:toff + 96]
                        if raw and 32 <= raw[0] < 127:
                            s = raw.split(b'\0')[0]
                            if all(32 <= c < 127 or c in (9,) for c in s) and len(s) >= 2:
                                note = '   ; "%s"' % s.decode('latin1')
                            else:
                                note = '   ; @0x%x' % target
                        else:
                            note = '   ; @0x%x' % target
        print('  0x%x: %-8s %s%s' % (ins.address, ins.mnemonic, ins.op_str, note))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())