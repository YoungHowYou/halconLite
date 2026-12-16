"""dump_image_ops.py -- differential baseline for the P4.2..P4.5 operators.

The shipped runtime answers image operators once the modal error dialogs are
suppressed (see probe_opinfo.load), so every representative operator of the four
algorithm batches can be verified against it instead of against hand computed
expectations.

Object results are rendered into text through the operators themselves:
  region  -> get_region_runs        "r:<l>:<cb>-<ce>|..."
  image   -> get_image_size + every pixel through get_grayval
so the dump is a plain text table that a C test can replay.

    python tools/dump_image_ops.py --write    # writes baseline/image_ops.txt
"""
from __future__ import annotations
import ctypes, io, json, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent

# A fixed 4x3 byte image: 10 20 30 40 / 50 60 70 80 / 90 100 110 120
PATTERN = [[10, 20, 30, 40], [50, 60, 70, 80], [90, 100, 110, 120]]

CASES = [
    'get_image_size', 'get_grayval', 'gen_rectangle1', 'crop_domain',
    'connection', 'binomial_filter', 'erosion_circle', 'gen_contour_region_xld',
    'distance_pp', 'angle_lx', 'select_shape',
    'hom_mat2d_identity', 'hom_mat2d_translate', 'affine_trans_point_2d',
    'reduce_domain', 'affine_trans_image', 'gray_histo', 'hom_mat2d_rotate',
]


def one(idx: int) -> int:
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    Hobject = ctypes.c_void_p
    lib.F_create_tuple.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_d.argtypes = [P, ctypes.c_double]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    lib.F_destroy_tuple.argtypes = [P]
    lib.F_get_s.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.restype = ctypes.c_char_p
    lib.F_get_i.argtypes = [P, ctypes.c_int64]
    lib.F_get_i.restype = ctypes.c_int64
    lib.F_get_d.argtypes = [P, ctypes.c_int64]
    lib.F_get_d.restype = ctypes.c_double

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
            return 'd:' + '|'.join('%.10g' % lib.F_get_d(ctypes.byref(t), i) for i in range(t.num))
        return 'type%d' % t.val.type

    def call(name, args, nout_ctrl=0, obj_in=(), nout_obj=0):
        fn = getattr(lib, 'T_' + name)
        fn.restype = ctypes.c_uint32
        n_in = len(args) + len(obj_in)
        fn.argtypes = [ctypes.c_void_p] * len(obj_in) + [P] * len(args) + \
                      [ctypes.POINTER(Hobject)] * nout_obj + [P] * nout_ctrl
        outs_o = [Hobject() for _ in range(nout_obj)]
        outs_c = [Hctuple() for _ in range(nout_ctrl)]
        cargs = [ctypes.byref(o) for o in args]
        oargs = [ctypes.byref(o) for o in outs_o]
        args_o = [ctypes.byref(o) for o in outs_c]
        iargs = list(obj_in)
        err = fn(*iargs, *cargs, *oargs, *args_o)
        return err, outs_o, outs_c

    # --- fixtures ---------------------------------------------------------
    def make_image():
        img = Hobject()
        fn = lib.T_gen_image_const
        fn.restype = ctypes.c_uint32
        fn.argtypes = [ctypes.POINTER(Hobject), P, P, P]
        e = fn(ctypes.byref(img), S('byte'), I(len(PATTERN[0])), I(len(PATTERN)))
        if e != 2:
            return e, None
        fset = lib.T_set_grayval
        fset.restype = ctypes.c_uint32
        fset.argtypes = [Hobject, P, P, P]
        for r, row in enumerate(PATTERN):
            for c, v in enumerate(row):
                fset(img, I(r), I(c), I(v))
        return 2, img

    def make_rect():
        rect = Hobject()
        fn = lib.T_gen_rectangle1
        fn.restype = ctypes.c_uint32
        fn.argtypes = [ctypes.POINTER(Hobject), P, P, P, P]
        e = fn(ctypes.byref(rect), I(1), I(1), I(2), I(3))
        return e, rect

    def region_text(o):
        fn = lib.T_get_region_runs
        fn.restype = ctypes.c_uint32
        fn.argtypes = [Hobject, P, P, P]
        r = Hctuple(); cb = Hctuple(); ce = Hctuple()
        e = fn(o, ctypes.byref(r), ctypes.byref(cb), ctypes.byref(ce))
        if e != 2:
            return 'ERR%d' % e
        if r.num == 0:
            return 'r:empty'
        return 'r:' + '|'.join('%d:%d-%d' % (lib.F_get_i(ctypes.byref(r), i),
                                             lib.F_get_i(ctypes.byref(cb), i),
                                             lib.F_get_i(ctypes.byref(ce), i))
                                for i in range(r.num))

    def image_text(o):
        fs = lib.T_get_image_size
        fs.restype = ctypes.c_uint32
        fs.argtypes = [Hobject, P, P]
        w = Hctuple(); h = Hctuple()
        e = fs(o, ctypes.byref(w), ctypes.byref(h))
        if e != 2:
            return 'ERR%d' % e
        width = lib.F_get_i(ctypes.byref(w), 0)
        height = lib.F_get_i(ctypes.byref(h), 0)
        fg = lib.T_get_grayval
        fg.restype = ctypes.c_uint32
        fg.argtypes = [Hobject, P, P, P]
        rows = []
        for r in range(height):
            for c in range(width):
                g = Hctuple()
                if fg(o, I(r), I(c), ctypes.byref(g)) == 2:
                    rows.append('%.10g' % lib.F_get_d(ctypes.byref(g), 0))
                else:
                    rows.append('?')
        return 'im:%dx%d:' % (width, height) + ','.join(rows)

    def obj_text(o, kind):
        return region_text(o) if kind == 'region' else image_text(o)

    case = CASES[idx]
    rows = []

    if case == 'get_image_size':
        e, img = make_image()
        e2, _, out = call('get_image_size', [], nout_ctrl=2, obj_in=(img,))
        rows.append((case, 'pattern', e2, desc(out[0]), desc(out[1])))
    elif case == 'get_grayval':
        e, img = make_image()
        e2, _, out = call('get_grayval', [I(1), I(2)], nout_ctrl=1, obj_in=(img,))
        rows.append((case, 'pattern(1,2)', e2, desc(out[0])))
        e3, _, out3 = call('get_grayval', [I(9), I(9)], nout_ctrl=1, obj_in=(img,))
        rows.append((case, 'pattern(9,9) out of range', e3, desc(out3[0])))
    elif case == 'gen_rectangle1':
        for args in ((1, 1, 2, 3), (0, 0, 0, 0), (2, 0, 1, 0), (1, 1, 0, 0)):
            e, rect = make_rect() if args == (1, 1, 2, 3) else (None, None)
            if e is None:
                rect = Hobject()
                fn = lib.T_gen_rectangle1
                fn.restype = ctypes.c_uint32
                fn.argtypes = [ctypes.POINTER(Hobject), P, P, P, P]
                e = fn(ctypes.byref(rect), *[I(a) for a in args])
            rows.append((case, str(args), e, region_text(rect) if e == 2 else '-'))
    elif case == 'crop_domain':
        e1, img = make_image()
        e2, _, _ = call('get_image_size', [], nout_ctrl=2, obj_in=(img,))
        e3, out, _ = call('crop_domain', [], nout_obj=1, obj_in=(img,))
        rows.append((case, 'pattern', e3, image_text(out[0]) if e3 == 2 else '-'))
    elif case == 'reduce_domain':
        e1, img = make_image()
        e2, rect = make_rect()
        e3, out, _ = call('reduce_domain', [], nout_obj=1, obj_in=(img, rect))
        rows.append((case, 'pattern+rect(1,1,2,3)', e3, image_text(out[0]) if e3 == 2 else '-'))
    elif case == 'connection':
        e1, img = make_image()
        e2, reg, _ = call('threshold', [I(55), I(200)], nout_obj=1, obj_in=(img,))
        if e2 != 2:
            rows.append((case, 'threshold', e2, '-'))
        else:
            e3, outs, _ = call('connection', [], nout_obj=1, obj_in=(reg,))
            rows.append((case, 'thr(55,200) -> connection', e3,
                         region_text(outs[0]) if e3 == 2 else '-'))
    elif case == 'binomial_filter':
        e1, img = make_image()
        for w, h in ((3, 3), (5, 5)):
            e2, out, _ = call('binomial_filter', [I(w), I(h)], nout_obj=1, obj_in=(img,))
            rows.append((case, 'pattern %dx%d' % (w, h), e2,
                         image_text(out[0]) if e2 == 2 else '-'))
    elif case == 'erosion_circle':
        e1, rect = make_rect()
        for r in ('1.5', '2.5'):
            e2, out, _ = call('erosion_circle', [D(float(r))], nout_obj=1, obj_in=(rect,))
            rows.append((case, 'rect(1,1,2,3) r=%s' % r, e2,
                         region_text(out[0]) if e2 == 2 else '-'))
    elif case == 'gen_contour_region_xld':
        e1, rect = make_rect()
        e2, out, _ = call('gen_contour_region_xld', [S('border')], nout_obj=1, obj_in=(rect,))
        rows.append((case, 'rect border', e2, 'xld' if e2 == 2 else '-'))
    elif case == 'distance_pp':
        e, _, out = call('distance_pp', [I(0), I(0), I(3), I(4)], nout_ctrl=1)
        rows.append((case, '(0,0)-(3,4)', e, desc(out[0])))
        e2, _, out2 = call('distance_pp', [I(1), I(1), I(1), I(1)], nout_ctrl=1)
        rows.append((case, '(1,1)-(1,1)', e2, desc(out2[0])))
    elif case == 'angle_lx':
        for a in ((0, 0, 1, 0), (0, 0, 0, 1), (0, 0, 1, 1), (0, 0, -1, 0)):
            e, _, out = call('angle_lx', [I(a[0]), I(a[1]), I(a[2]), I(a[3])], nout_ctrl=1)
            rows.append((case, str(a), e, desc(out[0])))
    elif case == 'select_shape':
        e1, img = make_image()
        e2, reg, _ = call('threshold', [I(55), I(200)], nout_obj=1, obj_in=(img,))
        e3, outs, _ = call('select_shape', [S('area'), S('and'), D(5), D(1000)],
                           nout_obj=1, obj_in=(reg,))
        rows.append((case, 'thr(55,200) area 5..1000', e3,
                     region_text(outs[0]) if e3 == 2 else '-'))
    elif case == 'hom_mat2d_identity':
        e, _, out = call('hom_mat2d_identity', [], nout_ctrl=1)
        rows.append((case, '-', e, desc(out[0])))
    elif case == 'hom_mat2d_translate':
        e0, _, h0 = call('hom_mat2d_identity', [], nout_ctrl=1)
        e, _, out = call('hom_mat2d_translate', [h0[0], D(10), D(20)], nout_ctrl=1)
        rows.append((case, 'identity then (10,20)', e, desc(out[0])))
    elif case == 'hom_mat2d_rotate':
        e0, _, h0 = call('hom_mat2d_identity', [], nout_ctrl=1)
        e, _, out = call('hom_mat2d_rotate', [h0[0], D(1.5707963267948966), D(0), D(0)],
                         nout_ctrl=1)
        rows.append((case, 'identity rotate 90deg about (0,0)', e, desc(out[0])))
    elif case == 'affine_trans_point_2d':
        e0, _, h0 = call('hom_mat2d_identity', [], nout_ctrl=1)
        e1, _, h1 = call('hom_mat2d_translate', [h0[0], D(10), D(20)], nout_ctrl=1)
        e, _, out = call('affine_trans_point_2d', [h1[0], D(1), D(2)], nout_ctrl=2)
        rows.append((case, 'translate(10,20) on (1,2)', e, desc(out[0]), desc(out[1])))
    elif case == 'affine_trans_image':
        e1, img = make_image()
        e0, _, h0 = call('hom_mat2d_identity', [], nout_ctrl=1)
        e1b, _, h1 = call('hom_mat2d_translate', [h0[0], D(1), D(0)], nout_ctrl=1)
        e2, out, _ = call('affine_trans_image', [h1[0], S('nearest_neighbor'), S('false')],
                          nout_obj=1, obj_in=(img,))
        rows.append((case, 'translate(1,0) nearest', e2,
                     image_text(out[0]) if e2 == 2 else '-'))
    elif case == 'gray_histo':
        e1, img = make_image()
        e2, _, out = call('gray_histo', [], nout_ctrl=2, obj_in=(img, img))
        rows.append((case, 'pattern absolute', e2, desc(out[0])[:200]))
        rows.append((case, 'pattern relative', e2, desc(out[1])[:200]))

    for row in rows:
        print('\t'.join(str(x) for x in row), flush=True)
    return 0


if __name__ == '__main__':
    if '--one' in sys.argv:
        raise SystemExit(one(int(sys.argv[sys.argv.index('--one') + 1])))
    lines = []
    for i, case in enumerate(CASES):
        p = subprocess.run([sys.executable, __file__, '--one', str(i)],
                           capture_output=True, text=True)
        if p.returncode != 0:
            lines.append('%s\tCRASH\t-\t-' % case)
            continue
        for line in (p.stdout or '').splitlines():
            lines.append(line)
    if '--write' in sys.argv:
        out = ROOT / 'baseline' / 'image_ops.txt'
        with open(out, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('# image operator reference answers from the shipped runtime\n')
            fh.write('# operator\tinputs\terr\toutput...\n')
            for line in lines:
                fh.write(line + '\n')
        print('wrote', out, len(lines), 'lines')
    else:
        for line in lines:
            print(line)