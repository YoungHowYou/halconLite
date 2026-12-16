"""probe_gaps.py -- close the gaps of the P4.2..P4.5 implementations.

Every case here corresponds to a place where HalconLite currently relies on the
documented HALCON semantics instead of a measured reference answer:
  * gen_rectangle1 with reversed / degenerate corners
  * get_grayval out of range
  * select_shape with features other than 'area'
  * hom_mat2d_rotate about a centre other than (0,0)
  * connection on a disjoint region (several output objects)
"""
import ctypes, json, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))


def run(case):
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    Hobject = ctypes.c_void_p
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_d.argtypes = [P, ctypes.c_double]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    lib.F_destroy_tuple.argtypes = [P]
    lib.F_get_i.argtypes = [P, ctypes.c_int64]; lib.F_get_i.restype = ctypes.c_int64
    lib.F_get_d.argtypes = [P, ctypes.c_int64]; lib.F_get_d.restype = ctypes.c_double
    lib.F_get_s.argtypes = [P, ctypes.c_int64]; lib.F_get_s.restype = ctypes.c_char_p

    def I(v):
        t = Hctuple(); lib.F_create_tuple_i(ctypes.byref(t), v); return t
    def D(v):
        t = Hctuple(); lib.F_create_tuple_d(ctypes.byref(t), v); return t
    def S(v):
        t = Hctuple(); lib.F_create_tuple_s(ctypes.byref(t), str(v).encode()); return t

    def mkimg(vals, w, h):
        img = Hobject()
        fn = lib.T_gen_image_const; fn.restype = ctypes.c_uint32
        fn.argtypes = [ctypes.POINTER(Hobject), P, P, P]
        e = fn(ctypes.byref(img), S('byte'), I(w), I(h))
        if e != 2:
            return e, None
        fset = lib.T_set_grayval; fset.restype = ctypes.c_uint32
        fset.argtypes = [Hobject, P, P, P]
        for r in range(h):
            for c in range(w):
                fset(img, I(r), I(c), I(vals[r][c]))
        return 2, img

    def rect(r1, c1, r2, c2):
        o = Hobject()
        fn = lib.T_gen_rectangle1; fn.restype = ctypes.c_uint32
        fn.argtypes = [ctypes.POINTER(Hobject), P, P, P, P]
        e = fn(ctypes.byref(o), I(r1), I(c1), I(r2), I(c2))
        return e, o

    def runs(o):
        fr = lib.T_get_region_runs; fr.restype = ctypes.c_uint32
        fr.argtypes = [Hobject, P, P, P]
        r = Hctuple(); cb = Hctuple(); ce = Hctuple()
        e = fr(o, ctypes.byref(r), ctypes.byref(cb), ctypes.byref(ce))
        if e != 2:
            return 'ERR%d' % e
        if r.num == 0:
            return 'empty'
        return '|'.join('%d:%d-%d' % (lib.F_get_i(ctypes.byref(r), i),
                                      lib.F_get_i(ctypes.byref(cb), i),
                                      lib.F_get_i(ctypes.byref(ce), i)) for i in range(r.num))

    def count(o):
        fc = lib.T_count_obj; fc.restype = ctypes.c_uint32
        fc.argtypes = [Hobject, P]
        n = Hctuple()
        e = fc(o, ctypes.byref(n))
        return (e, lib.F_get_i(ctypes.byref(n), 0)) if e == 2 else (e, -1)

    PATTERN = [[10,20,30,40],[50,60,70,80],[90,100,110,120]]

    if case == 'rect_reversed':
        for args in ((1,1,2,3), (2,3,1,1), (2,0,1,0), (0,3,0,1), (1,1,1,1)):
            e, o = rect(*args)
            print('rect%s err=%d runs=%s' % (str(args), e, runs(o) if e == 2 else '-'), flush=True)
    elif case == 'grayval_range':
        e, img = mkimg(PATTERN, 4, 3)
        fg = lib.T_get_grayval; fg.restype = ctypes.c_uint32
        fg.argtypes = [Hobject, P, P, P]
        for r, c in ((0,0), (2,3), (3,0), (0,4), (-1,0)):
            g = Hctuple()
            ee = fg(img, I(r), I(c), ctypes.byref(g))
            val = lib.F_get_d(ctypes.byref(g), 0) if ee == 2 else None
            print('get_grayval(%d,%d) err=%d val=%s' % (r, c, ee, val), flush=True)
    elif case == 'setgrayval_range':
        e, img = mkimg(PATTERN, 4, 3)
        fset = lib.T_set_grayval; fset.restype = ctypes.c_uint32
        fset.argtypes = [Hobject, P, P, P]
        for r, c in ((0,0), (3,0), (0,4)):
            ee = fset(img, I(r), I(c), I(1))
            print('set_grayval(%d,%d) err=%d' % (r, c, ee), flush=True)
    elif case == 'select_shape_features':
        e, img = mkimg(PATTERN, 4, 3)
        fth = lib.T_threshold; fth.restype = ctypes.c_uint32
        fth.argtypes = [Hobject, ctypes.POINTER(Hobject), P, P]
        reg = Hobject(); fth(img, ctypes.byref(reg), I(55), I(200))
        print('threshold runs=%s' % runs(reg), flush=True)
        # area=7, rows 1..2, cols 0..3
        for feat, lo, hi in (('area',5,1000), ('area',50,1000),
                             ('row',1.5,1.6), ('column',1.7,1.8),
                             ('row',1.57,1.58), ('column',1.71,1.72),
                             ('row',1.6,2.0), ('column',1.0,1.4), ('width',1,3),
                             ('width',4,5), ('height',1,1), ('height',2,3),
                             ('row1',1,1), ('row2',2,2), ('column1',0,0),
                             ('column2',3,3)):
            fs = lib.T_select_shape; fs.restype = ctypes.c_uint32
            fs.argtypes = [Hobject, ctypes.POINTER(Hobject), P, P, P, P]
            out = Hobject()
            ee = fs(reg, ctypes.byref(out), S(feat), S('and'), D(float(lo)), D(float(hi)))
            print('select_shape(%s,%s,%s) err=%d runs=%s' % (feat, lo, hi, ee,
                                                             runs(out) if ee == 2 else '-'), flush=True)
    elif case == 'rotate_centre':
        f0 = lib.T_hom_mat2d_identity; f0.restype = ctypes.c_uint32
        f0.argtypes = [P]
        h0 = Hctuple(); f0(ctypes.byref(h0))
        f1 = lib.T_hom_mat2d_rotate; f1.restype = ctypes.c_uint32
        f1.argtypes = [P, P, P, P, P]
        for phi, px, py in ((1.5707963267948966, 10.0, 20.0),
                            (0.0, 10.0, 20.0),
                            (1.5707963267948966, 0.0, 0.0)):
            out = Hctuple()
            ee = f1(ctypes.byref(h0), D(phi), D(px), D(py), ctypes.byref(out))
            vals = '|'.join('%.10g' % lib.F_get_d(ctypes.byref(out), i) for i in range(out.num)) if ee == 2 else '-'
            print('rotate(%.4f,%g,%g) err=%d %s' % (phi, px, py, ee, vals), flush=True)
    elif case == 'connection_disjoint':
        # two separate 2x2 blocks: rows 0..1 cols 0..1 and rows 0..1 cols 5..6
        vals = [[255,255,0,0,0,255,255],
                [255,255,0,0,0,255,255],
                [0,0,0,0,0,0,0]]
        e, img = mkimg(vals, 7, 3)
        fth = lib.T_threshold; fth.restype = ctypes.c_uint32
        fth.argtypes = [Hobject, ctypes.POINTER(Hobject), P, P]
        reg = Hobject(); ee = fth(img, ctypes.byref(reg), I(128), I(255))
        print('threshold err=%d runs=%s' % (ee, runs(reg)), flush=True)
        fc = lib.T_connection; fc.restype = ctypes.c_uint32
        fc.argtypes = [Hobject, ctypes.POINTER(Hobject)]
        out = Hobject(); e2 = fc(reg, ctypes.byref(out))
        print('connection err=%d count=%s' % (e2, count(out) if e2 == 2 else '-'), flush=True)
        if e2 == 2:
            print('  merged runs=%s' % runs(out), flush=True)

CASES = ['rect_reversed', 'grayval_range', 'setgrayval_range',
         'select_shape_features', 'rotate_centre', 'connection_disjoint']

if '--one' in sys.argv:
    run(CASES[int(sys.argv[sys.argv.index('--one') + 1])])
else:
    for i, c in enumerate(CASES):
        p = subprocess.run([sys.executable, __file__, '--one', str(i)], capture_output=True, text=True)
        print('==', c, 'exit', p.returncode)
        for l in (p.stdout or '').splitlines():
            print('  ', l)
        for l in (p.stderr or '').splitlines():
            if 'HALCON error' in l:
                print('   !', l)