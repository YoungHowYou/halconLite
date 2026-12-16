"""Differential probe for the Htuple C layer.

Every case drives a halconc.dll through its public F_* entry points and
records the resulting Hctuple state plus the values read back. Run it against
the shipped DLL and against our build and diff the two JSON documents:

    python tools/probe_tuple.py --compare
    python tools/probe_tuple.py --dll bin/halconc.dll --json shipped.json
    python tools/probe_tuple.py --dll build/.../halconc.dll --json ours.json

Cases run in separate child processes so a crash in one does not hide the
results of the others.
"""

from __future__ import annotations

import argparse
import ctypes
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHIPPED = ROOT / "bin" / "halconc.dll"
OURS = ROOT / "build" / "vs2019-x64" / "out" / "bin" / "Release" / "halconc.dll"


class Hpar(ctypes.Union):
    _fields_ = [("l", ctypes.c_int64), ("d", ctypes.c_double),
                ("s", ctypes.c_void_p), ("h", ctypes.c_void_p)]


class Hcpar(ctypes.Structure):
    _fields_ = [("par", Hpar), ("type", ctypes.c_int)]


class Hcelem(ctypes.Union):
    _fields_ = [("p", ctypes.c_void_p)]


class Hctuple(ctypes.Structure):
    _fields_ = [("val", Hcpar), ("num", ctypes.c_int64),
                ("capacity", ctypes.c_int64), ("flags", ctypes.c_int),
                ("elem", Hcelem)]


P = ctypes.POINTER(Hctuple)


def load(dll):
    dll = str(dll)
    os.add_dll_directory(str(Path(dll).parent))
    lib = ctypes.WinDLL(dll)

    def sig(name, args, rest=ctypes.c_int64):
        f = getattr(lib, name)
        f.argtypes = args
        if rest is not None:
            f.restype = rest
        return f

    api = {
        "ct_i": sig("F_create_tuple_i", [P, ctypes.c_int64]),
        "ct_d": sig("F_create_tuple_d", [P, ctypes.c_double]),
        "ct_s": sig("F_create_tuple_s", [P, ctypes.c_char_p]),
        "ct": sig("F_create_tuple", [P, ctypes.c_int64]),
        "ctt": sig("F_create_tuple_type", [P, ctypes.c_int64, ctypes.c_int]),
        "rt": sig("F_resize_tuple", [P, ctypes.c_int64]),
        "dt": sig("F_destroy_tuple", [P]),
        "set_i": sig("F_set_i", [P, ctypes.c_int64, ctypes.c_int64]),
        "set_d": sig("F_set_d", [P, ctypes.c_double, ctypes.c_int64]),
        "set_s": sig("F_set_s", [P, ctypes.c_char_p, ctypes.c_int64]),
        "init_s_len": sig("F_init_s_len", [P, ctypes.c_int64, ctypes.c_int64]),
        "get_i": sig("F_get_i", [P, ctypes.c_int64]),
        "get_d": sig("F_get_d", [P, ctypes.c_int64], ctypes.c_double),
        "get_s": sig("F_get_s", [P, ctypes.c_int64], ctypes.c_char_p),
        "copy": sig("F_copy_tuple", [P, P]),
        "attach": sig("F_attach_tuple", [P, P]),
    }
    api["lib"] = lib
    return api


def state(t):
    """Normalised Hctuple state; element addresses are never comparable."""
    ep = ctypes.c_void_p.from_address(ctypes.addressof(t) + 40).value
    return {
        "num": t.num,
        "cap": t.capacity,
        "vtype": t.val.type,
        "owned": t.flags & 0x1,
        "shared": (t.flags >> 1) & 0x1,
        "elem": "self" if ep == ctypes.addressof(t) else ("heap" if ep else "null"),
    }


def mixed(t):
    """Per-element types of a MIXED array, else None."""
    if t.val.type != 8 or t.capacity == 0:
        return None
    ep = ctypes.c_void_p.from_address(ctypes.addressof(t) + 40).value
    arr = (Hcpar * t.num).from_address(ep)
    return [e.type for e in arr]


CASES = {}


def case(fn):
    CASES[fn.__name__] = fn
    return fn


@case
def scalars(api):
    out = {}
    for name, maker in (("i", lambda t: api["ct_i"](ctypes.byref(t), 42)),
                        ("d", lambda t: api["ct_d"](ctypes.byref(t), 2.5)),
                        ("s", lambda t: api["ct_s"](ctypes.byref(t), b"abc"))):
        t = Hctuple()
        maker(t)
        out[name] = {"state": state(t), "get_i": api["get_i"](ctypes.byref(t), 0),
                     "get_d": api["get_d"](ctypes.byref(t), 0),
                     "get_s": api["get_s"](ctypes.byref(t), 0).decode()}
        api["dt"](ctypes.byref(t))
    return out


@case
def create_lengths(api):
    out = {}
    for n in (0, 1, 2, 5):
        t = Hctuple()
        api["ct"](ctypes.byref(t), n)
        out["len%d" % n] = {"state": state(t), "mixed": mixed(t),
                            "get_i": [api["get_i"](ctypes.byref(t), i) for i in range(min(n, 3))]}
        api["dt"](ctypes.byref(t))
    return out


@case
def create_types(api):
    out = {}
    for ty in (0, 1, 2, 4, 8, 16, 99):
        for n in (1, 3):
            t = Hctuple()
            api["ctt"](ctypes.byref(t), n, ty)
            out["t%d_n%d" % (ty, n)] = {"state": state(t)}
            api["dt"](ctypes.byref(t))
    return out


@case
def resize_growth(api):
    t = Hctuple()
    api["ct"](ctypes.byref(t), 0)
    out = {"bootstrap": state(t)}
    for n in (1, 2, 3, 8, 9, 10, 16, 17, 33):
        api["rt"](ctypes.byref(t), n)
        out["resize%d" % n] = state(t)
    api["dt"](ctypes.byref(t))
    return out


@case
def resize_keeps_values(api):
    t = Hctuple()
    api["ct"](ctypes.byref(t), 3)
    api["set_i"](ctypes.byref(t), 11, 0)
    api["set_s"](ctypes.byref(t), b"keep", 1)
    api["set_d"](ctypes.byref(t), 1.5, 2)
    before = {"state": state(t), "mixed": mixed(t)}
    api["rt"](ctypes.byref(t), 5)
    out = {"before": before, "after": {"state": state(t), "mixed": mixed(t)}}
    return out


@case
def conversion(api):
    out = {}
    for v in (0.5, 1.5, 2.5, -0.5, -3.7, 3.7):
        t = Hctuple()
        api["ct_d"](ctypes.byref(t), v)
        out["d%g" % v] = api["get_i"](ctypes.byref(t), 0)
        api["dt"](ctypes.byref(t))
    t = Hctuple()
    api["ct_i"](ctypes.byref(t), -7)
    out["i_d"] = api["get_d"](ctypes.byref(t), 0)
    api["dt"](ctypes.byref(t))
    t = Hctuple()
    api["ct_s"](ctypes.byref(t), b"xy")
    out["s_i"] = api["get_i"](ctypes.byref(t), 0)
    out["s_d"] = api["get_d"](ctypes.byref(t), 0)
    api["dt"](ctypes.byref(t))
    return out


@case
def type_promotion(api):
    t = Hctuple()
    api["ctt"](ctypes.byref(t), 3, 1)
    before = state(t)
    api["set_d"](ctypes.byref(t), 2.9, 1)
    out = {"before": before, "after": state(t), "mixed": mixed(t)}
    api["dt"](ctypes.byref(t))
    t = Hctuple()
    api["ctt"](ctypes.byref(t), 3, 4)
    before = state(t)
    api["set_i"](ctypes.byref(t), 7, 1)
    out["string_to_int"] = {"before": before, "after": state(t), "mixed": mixed(t)}
    api["dt"](ctypes.byref(t))
    return out


@case
def copy_isolation(api):
    a = Hctuple()
    api["ct"](ctypes.byref(a), 3)
    for i in range(3):
        api["set_i"](ctypes.byref(a), 10 + i, i)
    b = Hctuple()
    api["copy"](ctypes.byref(a), ctypes.byref(b))
    shared = {"a": state(a), "b": state(b)}
    api["set_i"](ctypes.byref(b), 999, 0)
    after_write = {"a0": api["get_i"](ctypes.byref(a), 0), "b0": api["get_i"](ctypes.byref(b), 0),
                   "a": state(a), "b": state(b)}
    api["dt"](ctypes.byref(b))
    after_free = {"a": state(a), "gets": [api["get_i"](ctypes.byref(a), i) for i in range(3)]}
    api["dt"](ctypes.byref(a))
    return {"shared": shared, "after_write": after_write, "after_free": after_free}


@case
def copy_scalar(api):
    a = Hctuple()
    api["ct_i"](ctypes.byref(a), 7)
    b = Hctuple()
    api["copy"](ctypes.byref(a), ctypes.byref(b))
    api["dt"](ctypes.byref(b))
    out = {"a": state(a), "get": api["get_i"](ctypes.byref(a), 0)}
    api["dt"](ctypes.byref(a))
    return out


@case
def attach_move(api):
    a = Hctuple()
    api["ct"](ctypes.byref(a), 2)
    api["set_i"](ctypes.byref(a), 5, 0)
    api["set_i"](ctypes.byref(a), 6, 1)
    c = Hctuple()
    api["ct_i"](ctypes.byref(c), 1)
    api["attach"](ctypes.byref(a), ctypes.byref(c))
    out = {"c": state(c), "c_gets": [api["get_i"](ctypes.byref(c), i) for i in range(2)]}
    api["dt"](ctypes.byref(c))
    return out


@case
def string_dup(api):
    buf = ctypes.create_string_buffer(b"hello")
    t = Hctuple()
    api["ct_s"](ctypes.byref(t), buf)
    buf.value = b"WORLD"
    out = {"after_source_change": api["get_s"](ctypes.byref(t), 0).decode()}
    api["dt"](ctypes.byref(t))
    return out


@case
def out_of_range(api):
    t = Hctuple()
    api["ct"](ctypes.byref(t), 3)
    out = {"get_i_5": api["get_i"](ctypes.byref(t), 5),
           "get_i_-1": api["get_i"](ctypes.byref(t), -1),
           "get_s_5": api["get_s"](ctypes.byref(t), 5).decode()}
    api["set_i"](ctypes.byref(t), 9, 5)
    out["after_set_5"] = state(t)
    api["dt"](ctypes.byref(t))
    return out


@case
def init_s_len(api):
    t = Hctuple()
    api["ctt"](ctypes.byref(t), 2, 4)
    api["init_s_len"](ctypes.byref(t), 3, 1)
    out = {"state": state(t), "get_s": [api["get_s"](ctypes.byref(t), i).decode() for i in range(2)]}
    api["dt"](ctypes.byref(t))
    return out


@case
def resize_boundaries(api):
    """HctResizeArray: cap = len <= 10 ? 10 : 2 * len (halcon.dll 0x180877ee0)."""
    t = Hctuple()
    api["ct"](ctypes.byref(t), 0)
    out = {}
    for n in (9, 10, 11, 20, 21):
        api["rt"](ctypes.byref(t), n)
        out["resize%d" % n] = state(t)
    api["dt"](ctypes.byref(t))
    return out


@case
def shrink_capacity(api):
    """Capacity is released once it exceeds 2 * len; dropped elements reset."""
    t = Hctuple()
    api["ct"](ctypes.byref(t), 20)
    api["rt"](ctypes.byref(t), 20)
    out = {"grown": state(t)}
    for i in range(6):
        api["set_i"](ctypes.byref(t), 100 + i, i)
    api["rt"](ctypes.byref(t), 5)
    out["shrink5"] = state(t)
    api["rt"](ctypes.byref(t), 6)
    out["grow6"] = dict(state(t), v5=api["get_i"](ctypes.byref(t), 5))
    api["rt"](ctypes.byref(t), 20)
    out["grow20"] = dict(state(t), values=[api["get_i"](ctypes.byref(t), i) for i in range(6)])
    api["dt"](ctypes.byref(t))
    return out


@case
def shrink_string(api):
    """Strings beyond the new length are released and come back empty."""
    t = Hctuple()
    api["ctt"](ctypes.byref(t), 12, 4)
    api["set_s"](ctypes.byref(t), b"keep0", 0)
    api["set_s"](ctypes.byref(t), b"drop3", 3)
    out = {"before": dict(state(t), s3=api["get_s"](ctypes.byref(t), 3).decode())}
    api["rt"](ctypes.byref(t), 2)
    out["shrink2"] = state(t)
    api["rt"](ctypes.byref(t), 12)
    out["grow12"] = dict(state(t), s0=api["get_s"](ctypes.byref(t), 0).decode(),
                         s3=api["get_s"](ctypes.byref(t), 3).decode())
    api["dt"](ctypes.byref(t))
    return out


@case
def scalar_resize(api):
    """Scalar fast path <-> element block transitions."""
    t = Hctuple()
    api["ct"](ctypes.byref(t), 0)
    api["set_i"](ctypes.byref(t), 5, 0)
    out = {"scalar": state(t)}
    api["rt"](ctypes.byref(t), 2)
    out["to_block"] = dict(state(t), v0=api["get_i"](ctypes.byref(t), 0))
    api["rt"](ctypes.byref(t), 0)
    out["empty"] = state(t)
    api["rt"](ctypes.byref(t), 3)
    out["regrow"] = dict(state(t), values=[api["get_i"](ctypes.byref(t), i) for i in range(3)])
    api["dt"](ctypes.byref(t))
    return out


@case
def ownership_flags(api):
    """HctSetS only marks ownership when it really allocated (empty string)."""
    out = {}
    for label, value in (("empty", b""), ("text", b"x")):
        t = Hctuple()
        api["ct_s"](ctypes.byref(t), value)
        out["create_" + label] = state(t)
        api["dt"](ctypes.byref(t))
        t = Hctuple()
        api["ct_s"](ctypes.byref(t), b"seed")
        api["set_s"](ctypes.byref(t), value, 0)
        out["set_" + label] = state(t)
        api["dt"](ctypes.byref(t))
    t = Hctuple()
    api["ctt"](ctypes.byref(t), 20, 1)
    api["set_s"](ctypes.byref(t), b"x", 2)
    out["promote_20"] = state(t)
    api["dt"](ctypes.byref(t))
    return out


def run_all(dll):
    result = {}
    for name in CASES:
        proc = subprocess.run([sys.executable, __file__, "--dll", str(dll), "--case", name],
                              capture_output=True, text=True)
        if proc.returncode != 0:
            result[name] = {"error": "child exit %d" % proc.returncode,
                            "stderr": proc.stderr.strip()[-400:]}
        else:
            result[name] = json.loads(proc.stdout)
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dll")
    ap.add_argument("--case")
    ap.add_argument("--json")
    ap.add_argument("--compare", action="store_true")
    args = ap.parse_args()

    if args.case:
        api = load(args.dll)
        print(json.dumps(CASES[args.case](api), sort_keys=True))
        return 0

    if args.compare:
        shipped = run_all(args.dll or SHIPPED)
        ours = run_all(OURS)
        diffs = []
        for name in shipped:
            if shipped[name] != ours.get(name):
                diffs.append(name)
                print("DIFF %s" % name)
                print("  shipped: %s" % json.dumps(shipped[name], sort_keys=True))
                print("  ours   : %s" % json.dumps(ours.get(name), sort_keys=True))
        print("cases: %d, differing: %d" % (len(shipped), len(diffs)))
        print("RESULT: %s" % ("OK (identical behaviour)" if not diffs else "MISMATCH"))
        return 0 if not diffs else 1

    data = run_all(args.dll or OURS)
    text = json.dumps(data, indent=2, sort_keys=True)
    if args.json:
        Path(args.json).write_text(text, encoding="utf-8")
        print("wrote %s" % args.json)
    else:
        print(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())