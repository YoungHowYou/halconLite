"""dump_tuple_ops.py -- differential baseline for the tuple_* operators (P4.1).

tuple operators need neither image data nor a license feature, so the shipped
runtime can answer them. This tool drives every T_tuple_* export through a set
of fixed inputs and records the answers, giving HalconLite an exact reference
for its own implementations.

Each operator runs in its own child process: a few of them abort the shipped
runtime even with the error dialogs disabled, and isolation keeps one bad
operator from destroying the whole baseline.

    python tools/dump_tuple_ops.py              # summary
    python tools/dump_tuple_ops.py --write      # write baseline/tuple_ops.txt
    python tools/dump_tuple_ops.py --one NAME   # internal: one operator
"""

from __future__ import annotations

import ctypes
import io
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

ROOT = Path(__file__).resolve().parent.parent

INPUTS = {
    "i3": [("i", 1), ("i", -2), ("i", 3)],
    "d2": [("d", 1.5), ("d", -2.25)],
    "s2": [("s", "ab"), ("s", "c")],
    "one": [("i", 7)],
    "oned": [("d", 2.5)],
    "empty": [],
    "id": [("i", 4), ("d", 0.5)],
}

COMBOS = {
    1: [["i3"], ["d2"], ["one"], ["oned"], ["empty"], ["s2"]],
    2: [["i3", "i3"], ["i3", "one"], ["one", "i3"], ["d2", "i3"], ["i3", "d2"],
        ["s2", "s2"], ["i3", "s2"], ["s2", "i3"], ["empty", "i3"],
        ["i3", "empty"], ["one", "one"], ["oned", "oned"]],
    3: [["i3", "i3", "i3"], ["i3", "i3", "one"], ["i3", "one", "one"]],
    4: [["i3", "i3", "i3", "i3"]],
}


def signatures() -> dict[str, int]:
    txt = io.open(ROOT / "include" / "HProto.h", encoding="utf-8",
                  errors="replace").read()
    result = {}
    for name, params in re.findall(r"LIntExport Herror (T_tuple_\w+)\(([^;]*)\);",
                                   txt):
        ps = [p.strip() for p in params.split(",")] if params.strip() else []
        result[name] = sum(1 for p in ps if "*" not in p)
    return result


def opids() -> dict[str, int]:
    result = {}
    for line in (ROOT / "baseline" / "operator_cnames.txt").read_text(
            encoding="utf-8").splitlines():
        if line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) >= 2:
            result[parts[1]] = int(parts[0])
    return result


def run_one(name: str) -> int:
    """Run one operator over every input combination and print result lines."""
    from probe_opinfo import load

    lib, hal, Hctuple = load()
    P = ctypes.POINTER(Hctuple)
    lib.F_create_tuple.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
    lib.F_create_tuple_d.argtypes = [P, ctypes.c_double]
    lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
    lib.F_set_i.argtypes = [P, ctypes.c_int64, ctypes.c_int64]
    lib.F_set_d.argtypes = [P, ctypes.c_double, ctypes.c_int64]
    lib.F_set_s.argtypes = [P, ctypes.c_char_p, ctypes.c_int64]
    lib.F_get_i.restype = ctypes.c_int64
    lib.F_get_i.argtypes = [P, ctypes.c_int64]
    lib.F_get_d.restype = ctypes.c_double
    lib.F_get_d.argtypes = [P, ctypes.c_int64]
    lib.F_get_s.restype = ctypes.c_char_p
    lib.F_get_s.argtypes = [P, ctypes.c_int64]

    t_any = Hctuple()

    sigs = signatures()
    arity = sigs.get(name)
    if arity not in COMBOS:
        return 2
    fn = getattr(lib, name, None)
    if fn is None:
        return 2
    fn.restype = ctypes.c_uint32
    fn.argtypes = [P] * (arity + 1)

    def build(elems):
        t = Hctuple()
        if not elems:
            lib.F_create_tuple(ctypes.byref(t), 0)
            return t
        if len(elems) == 1:
            kind, v = elems[0]
            if kind == "i":
                lib.F_create_tuple_i(ctypes.byref(t), v)
            elif kind == "d":
                lib.F_create_tuple_d(ctypes.byref(t), v)
            else:
                lib.F_create_tuple_s(ctypes.byref(t), v.encode())
            return t
        lib.F_create_tuple(ctypes.byref(t), len(elems))
        for i, (kind, v) in enumerate(elems):
            if kind == "i":
                lib.F_set_i(ctypes.byref(t), v, i)
            elif kind == "d":
                lib.F_set_d(ctypes.byref(t), v, i)
            else:
                lib.F_set_s(ctypes.byref(t), v.encode(), i)
        return t

    HcparCls = type(t_any.val)

    def describe(t):
        # The element type only tells the whole story for homogeneous tuples.
        # A MIXED result (type 8) stores one Hcpar per element, and reading it
        # with F_get_d turns every string into 0.0 -- that is what made
        # tuple_concat('ab','ab') look like "d:0.0|0.0" in an earlier baseline.
        if t.num == 0:
            return "0:"
        if t.val.type == 4:
            return "s:" + "|".join(
                (lib.F_get_s(ctypes.byref(t), i) or b"").decode("latin1")
                for i in range(t.num))
        if t.val.type == 1:
            return "i:" + "|".join(str(lib.F_get_i(ctypes.byref(t), i))
                                   for i in range(t.num))
        if t.val.type == 8:
            cps = ctypes.cast(ctypes.c_void_p(t.elem.cpar),
                              ctypes.POINTER(HcparCls))
            parts = []
            for i in range(t.num):
                e = cps[i]
                if e.type == 4:
                    val = ctypes.cast(ctypes.c_void_p(e.par.s),
                                      ctypes.c_char_p).value
                    parts.append('"%s"' % (val or b"").decode("latin1"))
                elif e.type == 1:
                    parts.append(str(e.par.l))
                elif e.type == 0x10:
                    parts.append("<handle>")
                else:
                    parts.append(repr(e.par.d))
            return "m:" + "|".join(parts)
        return "d:" + "|".join(repr(lib.F_get_d(ctypes.byref(t), i))
                               for i in range(t.num))

    only_index = None
    for a in sys.argv:
        if a.startswith("--index="):
            only_index = int(a.split("=", 1)[1])
    combos = COMBOS[arity]
    if only_index is not None:
        combos = [combos[only_index]]
    for combo in combos:
        args = [build(INPUTS[c]) for c in combo]
        out = Hctuple()
        outp = ctypes.byref(out)
        if arity == 1:
            err = fn(args[0], outp)
        elif arity == 2:
            err = fn(args[0], args[1], outp)
        elif arity == 3:
            err = fn(args[0], args[1], args[2], outp)
        else:
            err = fn(args[0], args[1], args[2], args[3], outp, outp)
        detail = describe(out) if err == 2 else "-"
        print(f"{name}\t{','.join(combo)}\t{err}\t{detail}", flush=True)
    return 0


def main(argv) -> int:
    for a in argv:
        if a.startswith("--one="):
            return run_one(a.split("=", 1)[1])

    sigs = signatures()
    ids = opids()

    # tuple_rand answers a fresh random sequence on every call: two calls in one
    # process already differ (measured with the shipped hrun, `srand (0)` does
    # not reset it either), so its output cannot be a reference answer.
    nondeterministic = {"tuple_rand"}

    jobs = []
    for name in sorted(sigs):
        arity = sigs[name]
        if arity not in COMBOS or name in nondeterministic:
            continue
        for idx in range(len(COMBOS[arity])):
            jobs.append((name, idx))

    def run(job):
        name, idx = job
        proc = subprocess.run(
            [sys.executable, __file__, "--one=" + name, "--index=" + str(idx)],
            capture_output=True, text=True)
        return name, idx, proc.returncode, proc.stdout

    from concurrent.futures import ThreadPoolExecutor
    lines = []
    aborted = 0
    done = 0
    with ThreadPoolExecutor(max_workers=8) as pool:
        for name, idx, code, out in pool.map(run, jobs):
            done += 1
            if code != 0:
                aborted += 1
            for row in out.splitlines():
                parts = row.split("\t")
                if len(parts) == 4:
                    # the dispatch table lists the logical name without the T_ prefix
                    logical = parts[0][2:] if parts[0].startswith("T_") else parts[0]
                    lines.append(f"{ids.get(logical, -1)}\t{row}")
            if done % 400 == 0:
                print(f"  ... {done}/{len(jobs)}", flush=True)

    print(f"cases: {len(lines)}   aborted runs: {aborted} of {len(jobs)}")
    if "--write" in argv:
        out = ROOT / "baseline" / "tuple_ops.txt"
        with open(out, "w", encoding="utf-8", newline="\n") as fh:
            fh.write("# tuple_* reference answers from the shipped runtime\n")
            fh.write("# opid\tname\tinputs\terr\toutput\n")
            for line in lines:
                fh.write(line + "\n")
        print("wrote", out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))