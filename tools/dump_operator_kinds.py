"""dump_operator_kinds.py -- chapter of every operator (get_param_num's Type)."""
from __future__ import annotations
import collections, ctypes, io, sys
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
    lib.F_get_i.argtypes = [P, ctypes.c_int64]
    lib.F_get_i.restype = ctypes.c_int64

    names = [l.strip() for l in (ROOT / 'baseline' / 'operators.txt').read_text(
        encoding='utf-8').splitlines() if l.strip() and not l.startswith('#')]

    fn = lib.T_get_param_num
    fn.restype = ctypes.c_uint32
    fn.argtypes = [P] + [P] * 6

    rows = []
    errors = 0
    for idx, name in enumerate(names):
        q = Hctuple()
        lib.F_create_tuple_s(ctypes.byref(q), name.encode())
        outs = [Hctuple() for _ in range(6)]
        err = fn(ctypes.byref(q), *[ctypes.byref(t) for t in outs])
        if err != 2:
            errors += 1
            rows.append((idx, name, 'unknown', -1, -1, -1, -1))
        else:
            kind = (lib.F_get_s(ctypes.byref(outs[5]), 0) or b'?').decode('latin1')
            rows.append((idx, name, kind,
                         lib.F_get_i(ctypes.byref(outs[1]), 0),
                         lib.F_get_i(ctypes.byref(outs[2]), 0),
                         lib.F_get_i(ctypes.byref(outs[3]), 0),
                         lib.F_get_i(ctypes.byref(outs[4]), 0)))
        for t in outs:
            lib.F_destroy_tuple(ctypes.byref(t))
        lib.F_destroy_tuple(ctypes.byref(q))

    out_path = ROOT / 'baseline' / 'operator_kinds.txt'
    with open(out_path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('# operator chapter (get_param_num Type) from halconc.dll\n')
        fh.write('# opid\tname\tkind\tin_obj\tout_obj\tin_ctrl\tout_ctrl\n')
        for r in rows:
            fh.write('%d\t%s\t%s\t%d\t%d\t%d\t%d\n' % r)

    counts = collections.Counter(r[2] for r in rows)
    print('operators:', len(rows), 'errors:', errors)
    for k, v in counts.most_common():
        print('  %-24s %d' % (k, v))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())