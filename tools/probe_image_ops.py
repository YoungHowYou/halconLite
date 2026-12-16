"""probe_image_ops.py -- can the shipped runtime answer image operators?

The whole of P4 depends on this: if the image domain runs without a license
feature (now that the error dialogs are suppressed) the operators can be
verified by differential testing instead of hand computed expectations.
"""
from __future__ import annotations
import ctypes, json, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent


def one(idx: int) -> int:
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_create_tuple.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    lib.F_destroy_tuple.argtypes = [P]
    lib.F_get_s.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.restype = ctypes.c_char_p
    lib.F_get_i.argtypes = [P, ctypes.c_int64]
    lib.F_get_i.restype = ctypes.c_int64
    lib.F_get_d.argtypes = [P, ctypes.c_int64]
    lib.F_get_d.restype = ctypes.c_double

    Hobject = ctypes.c_void_p

    def S(v):
        t = Hctuple(); lib.F_create_tuple_s(ctypes.byref(t), str(v).encode()); return t

    def I(v):
        t = Hctuple(); lib.F_create_tuple_i(ctypes.byref(t), v); return t

    def D(v):
        t = Hctuple(); lib.F_create_tuple_d(ctypes.byref(t), v); return t

    def desc(t):
        if t.num == 0:
            return '0:'
        if t.val.type == 4:
            return 's:' + '|'.join((lib.F_get_s(ctypes.byref(t), i) or b'').decode('latin1')
                                   for i in range(t.num))
        if t.val.type == 1:
            return 'i:' + '|'.join(str(lib.F_get_i(ctypes.byref(t), i)) for i in range(t.num))
        if t.val.type == 2:
            return 'd:' + '|'.join(repr(lib.F_get_d(ctypes.byref(t), i)) for i in range(t.num))
        return 'type%d(%d)' % (t.val.type, t.num)

    def image_const(typ, w, h):
        img = Hobject()
        fn = lib.T_gen_image_const
        fn.restype = ctypes.c_uint32
        fn.argtypes = [ctypes.POINTER(Hobject), P, P, P]
        err = fn(ctypes.byref(img), S(typ), I(w), I(h))
        return err, img

    rows = []
    # 1. build a 4x3 byte image, ask its size
    e, img = image_const('byte', 4, 3)
    rows.append(('gen_image_const(byte,4,3)', e, bool(img.value)))
    if e == 2:
        fn = lib.T_get_image_size
        fn.restype = ctypes.c_uint32
        fn.argtypes = [Hobject, P, P]
        w = Hctuple(); h = Hctuple()
        e2 = fn(img, ctypes.byref(w), ctypes.byref(h))
        rows.append(('get_image_size', e2, desc(w), desc(h)))

        # 2. write a pixel and read it back
        fset = lib.T_set_grayval
        fset.restype = ctypes.c_uint32
        fset.argtypes = [Hobject, P, P, P]
        fget = lib.T_get_grayval
        fget.restype = ctypes.c_uint32
        fget.argtypes = [Hobject, P, P, P]
        e3 = fset(img, I(1), I(2), I(77))
        st = Hobject()
        e4, st = image_const('byte', 4, 3)
        rows.append(('set_grayval(1,2,77)', e3))
        # threshold on a const image
        fth = lib.T_threshold
        fth.restype = ctypes.c_uint32
        fth.argtypes = [Hobject, ctypes.POINTER(Hobject), P, P]
        image2 = Hobject()
        fnc = lib.T_gen_image_const
        fnc.restype = ctypes.c_uint32
        fnc.argtypes = [ctypes.POINTER(Hobject), P, P, P]
        e5, image2 = image_const('byte', 4, 3)
        reg = Hobject()
        e6 = fth(image2, ctypes.byref(reg), I(1), I(100))
        rows.append(('threshold(const 0 image,1,100)', e6, bool(reg.value)))
        if e6 == 2:
            fr = lib.T_get_region_runs
            fr.restype = ctypes.c_uint32
            fr.argtypes = [Hobject, P, P, P]
            r = Hctuple(); cb = Hctuple(); ce = Hctuple()
            e7 = fr(reg, ctypes.byref(r), ctypes.byref(cb), ctypes.byref(ce))
            rows.append(('get_region_runs', e7, desc(r), desc(cb), desc(ce)))

        # 3. a rectangle
        frect = lib.T_gen_rectangle1
        frect.restype = ctypes.c_uint32
        frect.argtypes = [ctypes.POINTER(Hobject), P, P, P, P]
        rect = Hobject()
        e8 = frect(ctypes.byref(rect), I(1), I(1), I(2), I(3))
        rows.append(('gen_rectangle1(1,1,2,3)', e8, bool(rect.value)))
        if e8 == 2:
            fr = lib.T_get_region_runs
            fr.restype = ctypes.c_uint32
            fr.argtypes = [Hobject, P, P, P]
            r = Hctuple(); cb = Hctuple(); ce = Hctuple()
            e9 = fr(rect, ctypes.byref(r), ctypes.byref(cb), ctypes.byref(ce))
            rows.append(('  runs', e9, desc(r), desc(cb), desc(ce)))

    for row in rows:
        print(json.dumps(row, ensure_ascii=False, default=str), flush=True)
    return 0


if __name__ == '__main__':
    if '--one' in sys.argv:
        raise SystemExit(one(0))
    p = subprocess.run([sys.executable, __file__, '--one', '0'],
                       capture_output=True, text=True)
    print('exit', p.returncode)
    print(p.stdout.strip())
    for l in (p.stderr or '').splitlines():
        if 'HALCON error' in l:
            print('!', l)