"""dump_system_ops.py -- black box reference for the system_* operators (P4.1)."""
from __future__ import annotations
import ctypes, io, json, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent

JOBS = []
for k in ['version', 'thread_num', 'clip_region', 'int_zooming', 'do_low_error',
          'parallelize_operators', 'image_cache_capacity', 'template_cache_capacity',
          'clip_region_reverse', 'border_shape_models', 'allocate_new',
          'width', 'height', 'bits_per_channel', 'neighbour_flag', 'no_object_result',
          'empty_region_result', 'clip_region_output', 'store_empty_region',
          'flush_graphix_serialized_objects', 'no_gpulib']:
    JOBS.append(('T_get_system', [k]))
for c in [1, 2, 12, 1000, 5000, 9055, 5200, 4056, 1013]:
    JOBS.append(('T_get_error_text', [c]))
JOBS.append(('T_count_seconds', []))
JOBS.append(('T_get_system_time', []))
JOBS.append(('T_get_current_hthread_id', []))
for slot in ['description', 'sem_type', 'type_list', 'parameter_class', 'default_type',
             'default_value', 'values', 'value_min', 'value_max', 'value_number',
             'value_list', 'modified', 'multivalue', 'multiinstance', 'channels',
             'parallel_costs', 'file_ext', 'assertion', 'step_rec', 'step_min',
             'value_function', 'mixed_type', 'multichannel', 'parallel_postproc', 'bogus']:
    JOBS.append(('T_get_operator_info', ['threshold', slot]))
for op in ['threshold', 'read_image', 'tuple_length', 'get_system']:
    JOBS.append(('T_get_keywords', [op]))
    JOBS.append(('T_get_param_names', [op]))
    JOBS.append(('T_get_chapter_info', [op]))
for dev in [0, 1]:
    JOBS.append(('T_get_compute_device_info', [dev, 'name']))

def one(idx):
    from probe_opinfo import load
    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_create_tuple.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    lib.F_set_s.argtypes = [P, ctypes.c_char_p, ctypes.c_int64]
    lib.F_get_s.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.restype = ctypes.c_char_p
    lib.F_get_i.argtypes = [P, ctypes.c_int64]
    lib.F_get_i.restype = ctypes.c_int64
    lib.F_get_d.argtypes = [P, ctypes.c_int64]
    lib.F_get_d.restype = ctypes.c_double

    name, args_in = JOBS[idx]
    fn = getattr(lib, name)
    fn.restype = ctypes.c_uint32
    fn.argtypes = [P] * (len(args_in) + 1)

    def mk(v):
        t = Hctuple()
        if isinstance(v, int):
            lib.F_create_tuple_i(ctypes.byref(t), v)
        else:
            lib.F_create_tuple_s(ctypes.byref(t), str(v).encode())
        return t

    ins = [mk(a) for a in args_in]
    out = Hctuple()
    err = fn(*ins, ctypes.byref(out))
    if out.num == 0:
        d = '0:'
    elif out.val.type == 4:
        d = 's:' + '|'.join((lib.F_get_s(ctypes.byref(out), i) or b'?').decode('latin1')
                            for i in range(out.num))
    elif out.val.type == 1:
        d = 'i:' + '|'.join(str(lib.F_get_i(ctypes.byref(out), i)) for i in range(out.num))
    else:
        d = 'd:' + '|'.join(repr(lib.F_get_d(ctypes.byref(out), i)) for i in range(out.num))
    print(json.dumps({'fn': name, 'args': args_in, 'err': err, 'out': d}, ensure_ascii=False))

if '--one' in sys.argv:
    one(int(sys.argv[sys.argv.index('--one') + 1]))
else:
    rows = []
    for i, (nm, ai) in enumerate(JOBS):
        p = subprocess.run([sys.executable, __file__, '--one', str(i)],
                           capture_output=True, text=True)
        line = (p.stdout or '').strip().splitlines()
        if line:
            rows.append(line[-1])
        else:
            rows.append(json.dumps({'fn': nm, 'args': ai, 'err': 'CRASH',
                                    'out': (p.stderr or '')[:120]}))
    for r in rows:
        print(r)