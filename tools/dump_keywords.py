"""dump_keywords.py -- operator keyword table from the shipped runtime.

T_get_keywords(OperatorName) answers for every registered operator, so the
whole table is collected in a single process.
"""
from __future__ import annotations
import ctypes, io, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    lib.F_destroy_tuple.argtypes = [P]
    lib.F_get_s.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.restype = ctypes.c_char_p

    names = []
    for line in (ROOT / 'baseline' / 'operators.txt').read_text(
            encoding='utf-8').splitlines():
        if line.startswith('#') or not line.strip():
            continue
        names.append(line.strip())

    fn = lib.T_get_keywords
    fn.restype = ctypes.c_uint32
    fn.argtypes = [P, P]

    rows = []
    errors = 0
    for name in names:
        q = Hctuple()
        lib.F_create_tuple_s(ctypes.byref(q), name.encode())
        out = Hctuple()
        err = fn(ctypes.byref(q), ctypes.byref(out))
        if err != 2:
            errors += 1
        else:
            kws = [(lib.F_get_s(ctypes.byref(out), i) or b'').decode('latin1')
                   for i in range(out.num)]
            rows.append((name, kws))
        lib.F_destroy_tuple(ctypes.byref(out))
        lib.F_destroy_tuple(ctypes.byref(q))

    out_path = ROOT / 'baseline' / 'keywords.txt'
    with open(out_path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('# operator keyword table from T_get_keywords (halconc.dll)\n')
        fh.write('# operator\tkeyword|keyword|...\n')
        for name, kws in rows:
            fh.write('%s\t%s\n' % (name, '|'.join(
                k.replace('\\', '\\\\').replace('\t', '\\t')
                 .replace('\n', '\\n').replace('\r', '\\r') for k in kws)))
    print('operators with keywords:', len(rows), 'errors:', errors, '->', out_path)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())