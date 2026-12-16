"""dump_error_text.py -- error code -> message table from the shipped runtime.

get_error_text answers for every code in 1..LIMIT; codes without a message
return the generic "No error message available for this error code (N)" text,
which is dropped so that only the real table remains.
"""
from __future__ import annotations
import ctypes, io, re, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent
LIMIT = 14100

def main() -> int:
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.restype = ctypes.c_char_p
    fn = lib.T_get_error_text
    fn.restype = ctypes.c_uint32
    fn.argtypes = [P, P]

    rows = []
    for code in range(1, LIMIT + 1):
        t = Hctuple()
        lib.F_create_tuple_i(ctypes.byref(t), code)
        out = Hctuple()
        err = fn(ctypes.byref(t), ctypes.byref(out))
        if err != 2 or out.num == 0:
            continue
        s = lib.F_get_s(ctypes.byref(out), 0)
        if s is None:
            continue
        txt = s.decode('latin1')
        if txt.startswith('No error message available for this error code'):
            continue
        rows.append((code, txt.replace('\\', '\\\\').replace('\r', '\\r')
                      .replace('\n', '\\n').replace('\t', '\\t')))
    out_path = ROOT / 'baseline' / 'error_text.txt'
    with open(out_path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('# error code -> message text from T_get_error_text (halconc.dll)\n')
        fh.write('# code\ttext\n')
        for code, txt in sorted(rows):
            fh.write('%d\t%s\n' % (code, txt))
    print('messages:', len(rows), '->', out_path)
    return 0

if __name__ == '__main__':
    raise SystemExit(main())