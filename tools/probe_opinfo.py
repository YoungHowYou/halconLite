"""probe_opinfo.py -- dump operator metadata from the shipped runtime.

The introspection exports (HOIGet_*) only answer after the shipped runtime has
been initialised, which happens on the first operator call. So we first run
T_get_operator_name (exactly like tools/gen_operator_table.py --dump does) and
then query the metadata.

    python tools\probe_opinfo.py            # a few operators
    python tools\probe_opinfo.py --dump     # write baseline/operator_info.txt
"""

from __future__ import annotations

import ctypes
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def load():
    bin_dir = ROOT / 'bin'
    os.add_dll_directory(str(bin_dir))
    lib = ctypes.WinDLL(str(bin_dir / 'halconc.dll'))
    hal = ctypes.WinDLL(str(bin_dir / 'halcon.dll'))

    class Hpar(ctypes.Union):
        _fields_ = [('l', ctypes.c_int64), ('d', ctypes.c_double),
                    ('s', ctypes.c_void_p), ('h', ctypes.c_void_p)]

    class Hcpar(ctypes.Structure):
        _fields_ = [('par', Hpar), ('type', ctypes.c_int)]

    class Hcelem(ctypes.Union):
        _fields_ = [('l', ctypes.POINTER(ctypes.c_int64)),
                    ('d', ctypes.POINTER(ctypes.c_double)),
                    ('s', ctypes.POINTER(ctypes.c_char_p)),
                    ('cpar', ctypes.c_void_p),
                    ('h', ctypes.c_void_p)]

    class Hctuple(ctypes.Structure):
        _fields_ = [('val', Hcpar), ('num', ctypes.c_int64),
                    ('capacity', ctypes.c_int64), ('flags', ctypes.c_int),
                    ('elem', Hcelem)]

    P = ctypes.POINTER(Hctuple)
    lib.T_get_operator_name.restype = ctypes.c_uint32
    lib.T_get_operator_name.argtypes = [P, P]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]

    # Suppress the modal error / license dialogs of the shipped runtime.
    # HSetDoMessageBoxOnError @0x18082c400 and HSetDoLicenseError @0x18082c3c0 are
    # both a single `mov dword ptr [global], ecx`, i.e. plain on/off switches.
    # Without this a failing operator pops up a message box and the probe (which
    # runs without a desktop) appears to hang or die silently.
    try:
        hal.HSetDoMessageBoxOnError.argtypes = [ctypes.c_int]
        hal.HSetDoMessageBoxOnError(0)
        hal.HSetDoLicenseError.argtypes = [ctypes.c_int]
        hal.HSetDoLicenseError(0)
    except AttributeError:
        pass

    hal.HGVGet_NumOp.restype = ctypes.c_int
    for n in ('HOIGet_LogicalName', 'HOIGet_InpCtrlParType', 'HOIGet_OutpCtrlParType'):
        getattr(hal, n).restype = ctypes.c_char_p
        getattr(hal, n).argtypes = [ctypes.c_int]
    for n in ('HOIGet_NumInpCtrlPar', 'HOIGet_NumOutpCtrlPar',
              'HOIGet_NumInpObjPar', 'HOIGet_NumOutpObjPar'):
        getattr(hal, n).restype = ctypes.c_int
        getattr(hal, n).argtypes = [ctypes.c_int]
    return lib, hal, Hctuple


def main(argv):
    lib, hal, Hctuple = load()

    pattern = Hctuple()
    names = Hctuple()
    lib.F_create_tuple_s(ctypes.byref(pattern), b'')
    err = lib.T_get_operator_name(ctypes.byref(pattern), ctypes.byref(names))
    print('T_get_operator_name ->', err, 'names =', names.num)
    count = hal.HGVGet_NumOp()
    print('HGVGet_NumOp after init =', count)
    if count <= 0:
        return 1

    def row(i):
        return (i,
                (hal.HOIGet_LogicalName(i) or b'').decode('latin1'),
                hal.HOIGet_NumInpCtrlPar(i), hal.HOIGet_NumOutpCtrlPar(i),
                hal.HOIGet_NumInpObjPar(i), hal.HOIGet_NumOutpObjPar(i),
                (hal.HOIGet_InpCtrlParType(i) or b'').decode('latin1'),
                (hal.HOIGet_OutpCtrlParType(i) or b'').decode('latin1'))

    if '--dump' in argv:
        out = ROOT / 'baseline' / 'operator_info.txt'
        with open(out, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('# operator metadata dumped from the shipped runtime\n')
            fh.write('# opid\tname\tnum_in_ctrl\tnum_out_ctrl\tnum_in_obj'
                     '\tnum_out_obj\tin_ctrl_types\tout_ctrl_types\n')
            for i in range(count):
                fh.write('\t'.join(str(v) for v in row(i)) + '\n')
        print('wrote', out)
        return 0

    for i in (0, 1110, 1111, 1112, count - 1):
        if 0 <= i < count:
            print(row(i))
    return 0


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1:]))