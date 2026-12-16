"""dump_dict_ops.py -- black box reference for the dict / handle container (P4.1).

Each probe runs in its own process: the shipped runtime prints a HALCON error
and then leaves the process when a call is invalid, so isolation keeps one bad
probe from hiding the rest.

    python tools/dump_dict_ops.py            # run every probe
    python tools/dump_dict_ops.py --one N    # internal
"""
from __future__ import annotations
import ctypes, json, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent

# (label, operator, [args]) where an argument 'D' means the fresh dict handle,
# 'K' the key "k" (already set to (1,-2,3)), and anything else is a literal.
PROBES = [
    ('pretty nested', 'dict_to_json', ['DNEST', 'S:compact_json', 'S:false']),
    ('pretty empty tuple', 'dict_to_json', ['DEMPTYT', 'S:compact_json', 'S:false']),
    ('pretty empty dict', 'dict_to_json', ['DEMPTY', 'S:compact_json', 'S:false']),
    ('pretty single', 'dict_to_json', ['DPREC1', 'S:compact_json', 'S:false']),
]


def one(idx: int) -> int:
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_create_tuple.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    lib.F_create_tuple_d.argtypes = [P, ctypes.c_double]
    lib.F_set_i.argtypes = [P, ctypes.c_int64, ctypes.c_int64]
    lib.F_destroy_tuple.argtypes = [P]
    lib.F_get_s.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.restype = ctypes.c_char_p
    lib.F_get_i.argtypes = [P, ctypes.c_int64]
    lib.F_get_i.restype = ctypes.c_int64
    lib.F_get_d.argtypes = [P, ctypes.c_int64]
    lib.F_get_d.restype = ctypes.c_double

    class HparU(ctypes.Union):
        _fields_ = [('l', ctypes.c_int64), ('d', ctypes.c_double),
                    ('s', ctypes.c_void_p), ('h', ctypes.c_void_p)]

    class HcparS(ctypes.Structure):
        _fields_ = [('par', HparU), ('type', ctypes.c_int)]

    def S(v):
        t = Hctuple(); lib.F_create_tuple_s(ctypes.byref(t), str(v).encode()); return t

    def D(v):
        t = Hctuple(); lib.F_create_tuple_d(ctypes.byref(t), v); return t

    def M(*vals):
        t = Hctuple(); lib.F_create_tuple(ctypes.byref(t), len(vals))
        for i, v in enumerate(vals):
            lib.F_set_i(ctypes.byref(t), v, i)
        return t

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
        if t.val.type == 16:
            return 'h(%d)' % t.num
        if t.val.type == 8:
            arr = ctypes.cast(t.elem.cpar, ctypes.POINTER(HcparS))
            parts = []
            for i in range(t.num):
                e = arr[i]
                if e.type == 1:
                    parts.append(str(e.par.l))
                elif e.type == 2:
                    parts.append(repr(e.par.d))
                elif e.type == 4:
                    parts.append((ctypes.cast(e.par.s, ctypes.c_char_p).value or b'').decode('latin1'))
                elif e.type == 16:
                    parts.append('h')
                else:
                    parts.append('?%d' % e.type)
            return 'mixed:' + '|'.join(parts)
        return 'type%d' % t.val.type

    fn_cache = {}

    def call(name, args, nout=1):
        fn = getattr(lib, 'T_' + name)
        fn.restype = ctypes.c_uint32
        fn.argtypes = [P] * (len(args) + nout)
        outs = [Hctuple() for _ in range(nout)]
        err = fn(*[ctypes.byref(a) for a in args], *[ctypes.byref(o) for o in outs])
        return err, outs

    label, opname, arg_specs = PROBES[idx]
    err, (d,) = call('create_dict', [])
    call('set_dict_tuple', [d, S('k'), M(1, -2, 3)], nout=0)

    def mkdict2():
        e2, (dd,) = call('create_dict', [])
        call('set_dict_tuple', [dd, S('k'), M(1, -2, 3)], nout=0)
        call('set_dict_tuple', [dd, S('s'), S('hi')], nout=0)
        return dd

    def mkempty():
        e2, (dd,) = call('create_dict', [])
        return dd

    def mknested():
        e2, (outer,) = call('create_dict', [])
        e3, (inner,) = call('create_dict', [])
        call('set_dict_tuple', [inner, S('x'), M(5)], nout=0)
        call('set_dict_tuple', [outer, S('sub'), inner], nout=0)
        return outer

    def mkord():
        e2, (dd,) = call('create_dict', [])
        call('set_dict_tuple', [dd, S('z'), M(1)], nout=0)
        call('set_dict_tuple', [dd, S('a'), M(2)], nout=0)
        call('set_dict_tuple', [dd, S('m'), M(3)], nout=0)
        return dd

    def mkreal():
        e2, (dd,) = call('create_dict', [])
        call('set_dict_tuple', [dd, S('r'), D(1.5)], nout=0)
        call('set_dict_tuple', [dd, S('big'), D(1e20)], nout=0)
        call('set_dict_tuple', [dd, S('small'), D(0.001)], nout=0)
        return dd

    def mkesc():
        e2, (dd,) = call('create_dict', [])
        call('set_dict_tuple', [dd, S('t'), S('a\tb')], nout=0)
        call('set_dict_tuple', [dd, S('q'), S('say "hi"')], nout=0)
        return dd

    def mkemptyt():
        e2, (dd,) = call('create_dict', [])
        e3, (et,) = call('create_dict', [])
        # an empty tuple value: build a zero element tuple via create_dict? use F_create_tuple(0)
        z = Hctuple(); lib.F_create_tuple(ctypes.byref(z), 0)
        call('set_dict_tuple', [dd, S('e'), z], nout=0)
        return dd

    def mkprec():
        e2, (dd,) = call('create_dict', [])
        for k, v in (('a', 1.23456789012345), ('b', 0.1 + 0.2), ('c', 1e-7),
                     ('d', 123456789012345.0), ('e', 3.0), ('f', -0.5),
                     ('g', 1e300), ('h', 0.1)):
            call('set_dict_tuple', [dd, S(k), D(v)], nout=0)
        call('set_dict_tuple', [dd, S('i'), M(9007199254740993)], nout=0)
        return dd

    def mkprec1():
        e2, (dd,) = call('create_dict', [])
        for k, v in (('n', 7), ('s', 'hi'), ('r', 1.5)):
            if isinstance(v, str):
                call('set_dict_tuple', [dd, S(k), S(v)], nout=0)
            elif isinstance(v, float):
                call('set_dict_tuple', [dd, S(k), D(v)], nout=0)
            else:
                call('set_dict_tuple', [dd, S(k), M(v)], nout=0)
        return dd

    special = {'DPREC1': mkprec1, 'DPREC': mkprec, 'D2': mkdict2, 'DEMPTY': mkempty, 'DNEST': mknested,
               'DORD': mkord, 'DREAL': mkreal, 'DESC': mkesc, 'DEMPTYT': mkemptyt}

    args = []
    for spec in arg_specs:
        if spec == 'D':
            args.append(d)
        elif spec in special:
            args.append(special[spec]())
        elif spec.startswith('S:'):
            args.append(S(spec[2:]))
        else:
            args.append(S(spec))

    e, outs = call(opname, args)
    print(json.dumps({'label': label, 'err': e,
                      'out': [desc(o) for o in outs]}, ensure_ascii=False), flush=True)
    return 0


if __name__ == '__main__':
    if '--one' in sys.argv:
        raise SystemExit(one(int(sys.argv[sys.argv.index('--one') + 1])))
    for i, (label, opname, specs) in enumerate(PROBES):
        p = subprocess.run([sys.executable, __file__, '--one', str(i)],
                           capture_output=True, text=True)
        out = (p.stdout or '').strip()
        err = [l for l in (p.stderr or '').splitlines() if 'HALCON error' in l]
        print('%-34s %s' % (label, out if out else '(no output, exit %d)' % p.returncode))
        for l in err:
            print('%-34s   ! %s' % ('', l))