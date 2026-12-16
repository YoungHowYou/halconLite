"""dump_message_ops.py -- black box reference for the message container (P4.1).

The shipped runtime puts create_message and the message accessors in
source/hlib/container/CDict.c (identical to the dict code) and the queue in
source/hlib/system/CMessageQueue.c -- recovered with tools/op_strings.py.
Every probe runs in its own process: an invalid call leaves the process.
"""
from __future__ import annotations
import ctypes, json, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent

PROBES = [
    ('queue+msg+set+enqueue', 'enq', 2, []),
    ('... + dequeue', 'enq_deq', 2, []),
    ('... + deq + get', 'enq_deq_get', 2, []),
]


def one(idx: int) -> int:
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_create_tuple.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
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
                else:
                    parts.append('?%d' % e.type)
            return 'mixed:' + '|'.join(parts)
        return 'type%d' % t.val.type

    def call(name, args, nout=1):
        fn = getattr(lib, 'T_' + name)
        fn.restype = ctypes.c_uint32
        fn.argtypes = [P] * (len(args) + nout)
        outs = [Hctuple() for _ in range(nout)]
        err = fn(*[ctypes.byref(a) for a in args], *[ctypes.byref(o) for o in outs])
        return err, outs

    label, job = PROBES[idx][0], PROBES[idx][1]
    rows = []
    if job == 'enq':
        e, (q,) = call('create_message_queue', [])
        rows.append(('create_queue', e, desc(q)))
        e1, (m,) = call('create_message', [])
        rows.append(('create_message', e1, desc(m)))
        call('set_message_tuple', [m, S('k'), M(1, 2)], nout=0)
        for gen, val in (('timeout', 'infinite'), ('', '')):
            e2, _ = call('enqueue_message', [q, m, S(gen), S(val)], nout=0)
            rows.append(('enqueue_message(%r,%r)' % (gen, val), e2))
            if e2 == 2:
                break
    elif job == 'enq_deq':
        e, (q,) = call('create_message_queue', [])
        e1, (m,) = call('create_message', [])
        call('set_message_tuple', [m, S('k'), M(1, 2)], nout=0)
        e2, _ = call('enqueue_message', [q, m, S('timeout'), S('infinite')], nout=0)
        rows.append(('enqueue', e2))
        e3, (msg,) = call('dequeue_message', [q, S('timeout'), S('infinite')])
        rows.append(('dequeue', e3, desc(msg[0]) if msg else '-',
                     int(msg[0].val.type) if msg else -1))
    elif job == 'enq_deq_get':
        e, (q,) = call('create_message_queue', [])
        e1, (m,) = call('create_message', [])
        call('set_message_tuple', [m, S('k'), M(1, 2)], nout=0)
        e2, _ = call('enqueue_message', [q, m, S('timeout'), S('infinite')], nout=0)
        e3, (msg,) = call('dequeue_message', [q, S('timeout'), S('infinite')])
        rows.append(('dequeue', e3, desc(msg[0]) if msg else '-'))
        if e3 == 2 and msg:
            e4, (v,) = call('get_message_tuple', [msg[0], S('k')])
            rows.append(('get_message_tuple(k)', e4, desc(v[0]) if v else '-'))
    elif job == 'msg_set':
        e, (m,) = call('create_message', [])
        rows.append(('create', e, desc(m), int(m.val.type)))
        e1, _ = call('set_message_tuple', [m, S('k'), M(1, 2)], nout=0)
        rows.append(('set_message_tuple(k,(1,2))', e1))
    elif job == 'msg_get':
        e, (m,) = call('create_message', [])
        rows.append(('create', e, desc(m)))
        e1, (v,) = call('get_message_tuple', [m, S('k')])
        rows.append(('get_message_tuple(k)', e1, desc(v[0]) if v else '-'))
    elif job == 'msg_param':
        e, (m,) = call('create_message', [])
        rows.append(('create', e, desc(m)))
        e1, (v,) = call('get_message_param', [m, S('key_exists'), S('k')])
        rows.append(('get_message_param(key_exists,k)', e1, desc(v[0]) if v else '-'))
    elif job == 'msg_setget':
        e, (m,) = call('create_message', [])
        e1, _ = call('set_message_tuple', [m, S('k'), M(1, 2)], nout=0)
        e2, (v,) = call('get_message_tuple', [m, S('k')])
        rows.append(('set+get', e1, e2, desc(v[0]) if v else '-'))
    elif job == 'create_only':
        e, (m,) = call('create_message', [])
        rows.append(('create_message', e, desc(m), int(m.val.type), int(m.num)))
    elif job == 'create_clear':
        e, (m,) = call('create_message', [])
        rows.append(('create_message', e, desc(m), int(m.val.type)))
        e2, _ = call('clear_message', [m], nout=0)
        rows.append(('clear_message', e2))
    elif job == 'queue_only':
        e, (q,) = call('create_message_queue', [])
        rows.append(('create_message_queue', e, desc(q), int(q.val.type)))
    elif job == 'create_message':
        e, (m,) = call('create_message', [])
        rows.append((label, e, desc(m), int(m.val.type)))
        e2, (k,) = call('get_message_param', [m, S('key_exists'), S('x')])
        rows.append(('  key_exists on empty message', e2, desc(k[0]) if k else '-'))
    elif job == 'create_message_queue':
        e, (q,) = call('create_message_queue', [])
        rows.append((label, e, desc(q), int(q.val.type)))
    elif job == 'message_roundtrip':
        e, (m,) = call('create_message', [])
        e1, _ = call('set_message_tuple', [m, S('k'), M(1, -2, 3)], nout=0)
        e2, (v,) = call('get_message_tuple', [m, S('k')])
        rows.append(('set/get message tuple', e1, e2, desc(v)))
        e3, (v3,) = call('get_message_tuple', [m, S('s')])
        rows.append(('  missing key', e3, desc(v3)))
    elif job == 'message_param':
        e, (m,) = call('create_message', [])
        call('set_message_tuple', [m, S('k'), M(1, -2, 3)], nout=0)
        for g in ('key_exists', 'key_data_type'):
            e1, (v,) = call('get_message_param', [m, S(g), S('k')])
            rows.append(('get_message_param(' + g + ')', e1, desc(v[0]) if v else '-'))
        e1, _ = call('set_message_param', [m, S('key'), S('k'), M(7)], nout=0)
        e2, (v,) = call('get_message_tuple', [m, S('k')])
        rows.append(('set_message_param(key,k,(7))', e1, 'k ->', e2, desc(v[0]) if v else '-'))
    elif job == 'queue_param':
        e, (q,) = call('create_message_queue', [])
        for g in ('message_count', 'size', 'max_size', 'num', 'count', 'closed'):
            e1, (v,) = call('get_message_queue_param', [q, S(g)])
            rows.append(('get_message_queue_param(' + g + ')', e1,
                         desc(v[0]) if v else '-'))
    elif job == 'queue_roundtrip':
        e, (q,) = call('create_message_queue', [])
        e0, (m,) = call('create_message', [])
        call('set_message_tuple', [m, S('k'), M(42)], nout=0)
        e1, _ = call('enqueue_message', [q, m, S('timeout'), S('infinite')], nout=0)
        rows.append(('enqueue_message(timeout=infinite)', e1))
        e2, (msg,) = call('dequeue_message', [q, S('timeout'), S('infinite')])
        rows.append(('dequeue_message(timeout=infinite)', e2, desc(msg[0]) if msg else '-',
                     int(msg[0].val.type) if msg else -1))
        if e2 == 2 and msg:
            e3, (v,) = call('get_message_tuple', [msg[0], S('k')])
            rows.append(('  dequeued k', e3, desc(v[0]) if v else '-'))
    elif job == 'message_file':
        e, (m,) = call('create_message', [])
        call('set_message_tuple', [m, S('k'), M(1, -2, 3)], nout=0)
        path = 'C:/temp/hl_msg_probe.hmsg'
        e1, _ = call('write_message', [m, S(path), S(''), S('')], nout=0)
        rows.append(('write_message(' + path + ')', e1))
        e2, (m2,) = call('read_message', [S(path), S(''), S('')])
        rows.append(('read_message', e2, desc(m2[0]) if m2 else '-'))
        if e2 == 2 and m2:
            e3, (v,) = call('get_message_tuple', [m2[0], S('k')])
            rows.append(('  read k', e3, desc(v[0]) if v else '-'))

    for row in rows:
        print(json.dumps(row, ensure_ascii=False, default=str), flush=True)
    return 0


if __name__ == '__main__':
    if '--one' in sys.argv:
        raise SystemExit(one(int(sys.argv[sys.argv.index('--one') + 1])))
    for i, probe in enumerate(PROBES):
        p = subprocess.run([sys.executable, __file__, '--one', str(i)],
                           capture_output=True, text=True)
        print('==', probe[0], '(exit %d)' % p.returncode)
        for line in (p.stdout or '').splitlines():
            print('  ', line)
        for line in (p.stderr or '').splitlines():
            if 'HALCON error' in line:
                print('   !', line)