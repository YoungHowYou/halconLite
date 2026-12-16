"""op_strings.py -- every string a shipped operator implementation references.

Walks the RIP relative lea/mov operands of one operator body (window taken from
baseline/operator_dispatch.txt) and prints the unique strings it touches, with
the instruction address. Those are the GenParamName / error text literals and,
very usefully, the original source file path of the implementation.

    python tools/op_strings.py copy_dict --window 0x900
"""
from __future__ import annotations
import argparse, struct, sys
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


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('operator')
    ap.add_argument('--window', default='0x900')
    ap.add_argument('--all', action='store_true', help='also print non-string targets')
    args = ap.parse_args()

    from capstone import Cs, CS_ARCH_X86, CS_MODE_64
    from capstone.x86 import X86_OP_MEM, X86_REG_RIP

    data = DLL.read_bytes()
    e = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, e + 6)[0]
    opt_size = struct.unpack_from('<H', data, e + 20)[0]
    opt = e + 24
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

    table = load_dispatch()
    if args.operator not in table:
        print('unknown operator', args.operator)
        return 1
    rva = table[args.operator]
    window = int(args.window, 0)
    o = rva_to_off(rva)
    va0 = image_base + rva
    code = data[o:o + window]
    md = Cs(CS_ARCH_X86, CS_MODE_64)
    md.detail = True
    seen = {}
    for ins in md.disasm(code, va0):
        for op in ins.operands:
            if op.type != X86_OP_MEM or op.mem.base != X86_REG_RIP:
                continue
            target = ins.address + ins.size + op.mem.disp
            toff = rva_to_off(target - image_base)
            if toff is None:
                continue
            raw = data[toff:toff + 120]
            text = None
            if raw and 32 <= raw[0] < 127:
                s = raw.split(b'\0')[0]
                if len(s) >= 2 and all(32 <= c < 127 or c == 9 for c in s):
                    text = s.decode('latin1')
            if text is None:
                if args.all:
                    print('  0x%x  -> @0x%x' % (ins.address, target))
                continue
            if text not in seen:
                seen[text] = ins.address
    print('# %s rva=0x%x window=0x%x' % (args.operator, rva, window))
    for text, at in seen.items():
        print('  0x%x  "%s"' % (at, text))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())