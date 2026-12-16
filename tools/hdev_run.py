"""hdev_run.py -- P5 script engine prototype: parse and execute a .hdev program.

A .hdev file is XML (that is why hrun rejects a plain text script). The body is a
flat list of elements:

    <l>...</l>   one source line (operator call, assignment, if/for/while, ...)
    <c>...</c>   a comment line

Control flow lives inside <l> as well (`if (...)`, `else`, `endif`, `for i := 1
to 3 by 1`, `endfor`, ...), so the parser is a line scanner over the body and the
statement grammar is small.

Operator calls bind their arguments exactly like the T_ prototype in HProto.h:
the parameter list order is the HDevelop argument order, `const Hobject X` is an
input object, `Hobject *X` an output object, `const Htuple X` an input control
parameter and `Htuple *X` an output control parameter.

    python tools/hdev_run.py script.hdev [--dump var,var] [--trace]
"""
from __future__ import annotations

import argparse
import ast
import ctypes
import io
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
ROOT = Path(__file__).resolve().parent.parent


# ---------------------------------------------------------------- signatures

def load_signatures() -> dict[str, list[tuple[str, str]]]:
    text = io.open(ROOT / 'include' / 'HProto.h', encoding='utf-8',
                   errors='replace').read()
    result = {}
    for name, params in re.findall(r'LIntExport Herror (T_\w+)\(([^;]*)\);', text):
        parts = [p.strip() for p in params.split(',') if p.strip()]
        sig = []
        for p in parts:
            is_out = '*' in p
            is_obj = 'Hobject' in p
            base = p.split('*')[-1].strip()
            pname = base.split()[-1] if base.split() else '?'
            kind = ('out' if is_out else 'in') + ('_obj' if is_obj else '_ctrl')
            sig.append((pname, kind))
        result[name[2:]] = sig      # key without the T_ prefix
    return result


# ------------------------------------------------------------------- program

class Statement:
    def __init__(self, kind, text, line):
        self.kind = kind
        self.text = text
        self.line = line


def parse_program(path: Path) -> dict[str, list[Statement]]:
    tree = ET.parse(str(path))
    root = tree.getroot()
    procs: dict[str, list[Statement]] = {}
    for proc in root.findall('procedure'):
        name = proc.get('name')
        body = proc.find('body')
        stmts: list[Statement] = []
        if body is not None:
            for el in body:
                if el.tag == 'c':
                    continue
                if el.tag != 'l':
                    continue
                for raw in (el.text or '').split('\n'):
                    line = raw.strip()
                    if not line:
                        continue
                    stmts.append(classify(line))
        procs[name] = stmts
    return procs


CALL_RE = re.compile(r'^([A-Za-z_]\w*)\s*\((.*)\)$')
ASSIGN_RE = re.compile(r'^([A-Za-z_]\w*)\s*:=\s*(.+)$')


def classify(line: str) -> Statement:
    low = line.lower()
    if low.startswith('if ') or low.startswith('if('):
        return Statement('if', line[2:].strip(), line)
    if low == 'else':
        return Statement('else', '', line)
    if low == 'endif':
        return Statement('endif', '', line)
    if low.startswith('for '):
        return Statement('for', line[3:].strip(), line)
    if low.startswith('while'):
        return Statement('while', line[5:].strip(), line)
    if low == 'endwhile':
        return Statement('endwhile', '', line)
    if low == 'endfor':
        return Statement('endfor', '', line)
    if low == 'return ()' or low == 'return()':
        return Statement('return', '', line)
    m = ASSIGN_RE.match(line)
    if m:
        return Statement('assign', m.group(1) + '\0' + m.group(2), line)
    m = CALL_RE.match(line)
    if m:
        return Statement('call', m.group(1) + '\0' + m.group(2), line)
    return Statement('unknown', line, line)


# -------------------------------------------------------------- interpreter

class Engine:
    def __init__(self, trace: bool = False):
        from probe_opinfo import load
        self.lib, hal, self.Hctuple = load()
        self.Hobject = ctypes.c_void_p
        self.tuples: dict[str, object] = {}
        self.objects: dict[str, ctypes.c_void_p] = {}
        self.signatures = load_signatures()
        self.trace = trace
        self.argtypes: dict[str, list] = {}
        self._prepare()

    def _prepare(self):
        P = ctypes.POINTER(self.Hctuple)
        lib = self.lib
        lib.F_create_tuple.argtypes = [P, ctypes.c_int64]
        lib.F_create_tuple_i.argtypes = [P, ctypes.c_int64]
        lib.F_create_tuple_d.argtypes = [P, ctypes.c_double]
        lib.F_create_tuple_s.argtypes = [P, ctypes.c_char_p]
        lib.F_set_i.argtypes = [P, ctypes.c_int64, ctypes.c_int64]
        lib.F_set_d.argtypes = [P, ctypes.c_double, ctypes.c_int64]
        lib.F_set_s.argtypes = [P, ctypes.c_char_p, ctypes.c_int64]
        lib.F_destroy_tuple.argtypes = [P]
        lib.F_get_i.argtypes = [P, ctypes.c_int64]
        lib.F_get_i.restype = ctypes.c_int64
        lib.F_get_d.argtypes = [P, ctypes.c_int64]
        lib.F_get_d.restype = ctypes.c_double
        lib.F_get_s.argtypes = [P, ctypes.c_int64]
        lib.F_get_s.restype = ctypes.c_char_p

    # --- values ---------------------------------------------------------
    def make_tuple(self, values):
        t = self.Hctuple()
        if not isinstance(values, list):
            values = [values]
        if not values:
            self.lib.F_create_tuple(ctypes.byref(t), 0)
            return t
        if all(isinstance(v, int) for v in values):
            self.lib.F_create_tuple_i(ctypes.byref(t), values[0])
            if len(values) > 1:
                self.lib.F_resize_tuple(ctypes.byref(t), len(values))
                for i, v in enumerate(values):
                    self.lib.F_set_i(ctypes.byref(t), v, i)
            return t
        if all(isinstance(v, (int, float)) for v in values):
            self.lib.F_create_tuple_d(ctypes.byref(t), float(values[0]))
            if len(values) > 1:
                self.lib.F_resize_tuple(ctypes.byref(t), len(values))
                for i, v in enumerate(values):
                    self.lib.F_set_d(ctypes.byref(t), float(v), i)
            return t
        if all(isinstance(v, str) for v in values):
            self.lib.F_create_tuple_s(ctypes.byref(t), values[0].encode())
            if len(values) > 1:
                self.lib.F_resize_tuple(ctypes.byref(t), len(values))
                for i, v in enumerate(values):
                    self.lib.F_set_s(ctypes.byref(t), v.encode(), i)
            return t
        raise ValueError('mixed literal tuple is not supported by the prototype')

    def tuple_of(self, expr: str):
        """A variable or a literal as an Hctuple."""
        name = expr.strip()
        if name in self.tuples:
            return self.tuples[name]
        value = self.eval_expr(name)
        return self.make_tuple(value)

    def describe(self, t) -> str:
        if t is None or t.num == 0:
            return '0:'
        if t.val.type == 4:
            return 's:' + '|'.join(
                (self.lib.F_get_s(ctypes.byref(t), i) or b'').decode('latin1')
                for i in range(t.num))
        if t.val.type == 1:
            return 'i:' + '|'.join(str(self.lib.F_get_i(ctypes.byref(t), i))
                                   for i in range(t.num))
        if t.val.type == 2:
            return 'd:' + '|'.join('%.10g' % self.lib.F_get_d(ctypes.byref(t), i)
                                   for i in range(t.num))
        return 'type%d' % t.val.type

    # --- expressions ----------------------------------------------------
    def eval_expr(self, text: str):
        node = ast.parse(text.strip(), mode='eval').body
        return self._eval(node)

    def _eval(self, node):
        if isinstance(node, ast.Constant):
            return node.value
        if isinstance(node, ast.Name):
            if node.id in self.tuples:
                return self.tuple_scalar(self.tuples[node.id])
            raise NameError(node.id)
        if isinstance(node, ast.List):
            vals = []
            for el in node.elts:
                v = self._eval(el)
                if isinstance(v, list):
                    vals.extend(v)
                else:
                    vals.append(v)
            return vals
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
            return -self._eval(node.operand)
        if isinstance(node, ast.BinOp):
            a = self._eval(node.left)
            b = self._eval(node.right)
            if isinstance(node.op, ast.Add):
                return a + b
            if isinstance(node.op, ast.Sub):
                return a - b
            if isinstance(node.op, ast.Mult):
                return a * b
            if isinstance(node.op, ast.Div):
                return a / b
            if isinstance(node.op, ast.Mod):
                return a % b
        if isinstance(node, ast.Compare):
            a = self._eval(node.left)
            b = self._eval(node.comparators[0])
            op = node.ops[0]
            if isinstance(op, ast.Gt):
                return 1 if a > b else 0
            if isinstance(op, ast.Lt):
                return 1 if a < b else 0
            if isinstance(op, ast.GtE):
                return 1 if a >= b else 0
            if isinstance(op, ast.LtE):
                return 1 if a <= b else 0
            if isinstance(op, ast.Eq):
                return 1 if a == b else 0
            if isinstance(op, ast.NotEq):
                return 1 if a != b else 0
        if isinstance(node, ast.BoolOp):
            vals = [self._eval(v) for v in node.values]
            if isinstance(node.op, ast.And):
                return 1 if all(vals) else 0
            return 1 if any(vals) else 0
        if isinstance(node, ast.Call):
            raise ValueError('nested operator calls are not supported')
        raise ValueError('unsupported expression: %s' % ast.dump(node))

    def tuple_scalar(self, t):
        if t is None or t.num == 0:
            return 0
        if t.val.type == 4:
            return (self.lib.F_get_s(ctypes.byref(t), 0) or b'').decode('latin1')
        if t.val.type == 2:
            return self.lib.F_get_d(ctypes.byref(t), 0)
        return self.lib.F_get_i(ctypes.byref(t), 0)

    # --- operator calls -------------------------------------------------
    def call_operator(self, name: str, args_text: str) -> int:
        sig = self.signatures.get(name)
        if sig is None:
            print('  ! unknown operator %s' % name, file=sys.stderr)
            return 9055
        args = split_args(args_text)
        if len(args) != len(sig):
            print('  ! %s expects %d arguments, got %d' % (name, len(sig), len(args)),
                  file=sys.stderr)
            return 1
        fn = getattr(self.lib, 'T_' + name, None)
        if fn is None:
            print('  ! %s is not exported' % name, file=sys.stderr)
            return 9055
        P = ctypes.POINTER(self.Hctuple)
        call_args = []
        pending = []
        types = []
        for (pname, kind), expr in zip(sig, args):
            if kind == 'in_obj':
                call_args.append(self.objects.get(expr.strip(), ctypes.c_void_p(0)))
                types.append(ctypes.c_void_p)
            elif kind == 'out_obj':
                slot = self.Hobject()
                call_args.append(ctypes.byref(slot))
                types.append(ctypes.POINTER(self.Hobject))
                pending.append((expr.strip(), slot, 'obj'))
            elif kind == 'in_ctrl':
                call_args.append(ctypes.byref(self.tuple_of(expr)))
                types.append(P)
            else:
                slot = self.Hctuple()
                call_args.append(ctypes.byref(slot))
                types.append(P)
                pending.append((expr.strip(), slot, 'ctrl'))
        fn.restype = ctypes.c_uint32
        fn.argtypes = types
        err = fn(*call_args)
        for vname, slot, kind in pending:
            if kind == 'obj':
                if slot.value:
                    self.objects[vname] = slot
            else:
                self.tuples[vname] = slot
        return err

    # --- statements -----------------------------------------------------
    def run(self, stmts: list[Statement]):
        self._run_block(stmts, 0, len(stmts), 0)

    def _run_block(self, stmts, start, end, depth):
        i = start
        while i < end:
            st = stmts[i]
            if st.kind == 'if':
                then_end, else_start, else_end = self._find_if(stmts, i, end)
                if self.eval_expr(st.text):
                    self._run_block(stmts, i + 1, then_end, depth + 1)
                elif else_start is not None:
                    self._run_block(stmts, else_start, else_end, depth + 1)
                i = (else_end if else_start is not None else then_end) + 1
                continue
            if st.kind == 'for':
                i = self._run_for(stmts, i, end, depth)
                continue
            self._exec_one(st)
            i += 1

    def _find_if(self, stmts, i, end):
        depth = 0
        then_end = None
        else_start = None
        j = i + 1
        while j < end:
            if stmts[j].kind == 'if':
                depth += 1
            elif stmts[j].kind == 'endif':
                if depth == 0:
                    return (then_end if then_end is not None else j,
                            else_start, j)
                depth -= 1
            elif stmts[j].kind == 'else' and depth == 0:
                then_end = j
                else_start = j + 1
            j += 1
        return (end, else_start, end)

    FOR_RE = re.compile(r'^(\w+)\s*:=\s*(.+?)\s+to\s+(.+?)(?:\s+by\s+(.+))?$')

    def _run_for(self, stmts, i, end, depth):
        m = self.FOR_RE.match(stmts[i].text)
        if not m:
            return i + 1
        var, lo, hi, step = m.group(1), m.group(2), m.group(3), m.group(4) or '1'
        depth2 = 0
        j = i + 1
        body_end = end
        while j < end:
            if stmts[j].kind == 'for':
                depth2 += 1
            elif stmts[j].kind == 'endfor':
                if depth2 == 0:
                    body_end = j
                    break
                depth2 -= 1
            j += 1
        start_v = self.eval_expr(lo)
        end_v = self.eval_expr(hi)
        step_v = self.eval_expr(step)
        v = start_v
        while (step_v > 0 and v <= end_v) or (step_v < 0 and v >= end_v):
            self.tuples[var] = self.make_tuple(int(v) if isinstance(v, int) else float(v))
            self._run_block(stmts, i + 1, body_end, depth + 1)
            v += step_v
        # the shipped runtime leaves the loop variable at the first value that
        # failed the loop test (for 1 to 3 it ends with i = 4)
        self.tuples[var] = self.make_tuple(int(v) if float(v).is_integer() else v)
        return body_end

    def _exec_one(self, st):
        if st.kind == 'assign':
            name, expr = st.text.split('\0', 1)
            self.tuples[name] = self.make_tuple(self.eval_expr(expr))
            if self.trace:
                print('  %s := %s' % (name, self.describe(self.tuples[name])))
            return
        if st.kind == 'call':
            name, args = st.text.split('\0', 1)
            err = self.call_operator(name, args)
            if self.trace:
                print('  %s(...) -> %d' % (name, err))
            return
        if self.trace:
            print('  skip: %s' % st.text)


def split_args(text: str) -> list[str]:
    out = []
    depth = 0
    cur = []
    in_str = False
    for ch in text:
        if ch == "'":
            in_str = not in_str
            cur.append(ch)
            continue
        if not in_str:
            if ch in '([':
                depth += 1
            elif ch in ')]':
                depth -= 1
            elif ch == ',' and depth == 0:
                out.append(''.join(cur).strip())
                cur = []
                continue
        cur.append(ch)
    if cur and ''.join(cur).strip():
        out.append(''.join(cur).strip())
    return out


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('script')
    ap.add_argument('--dump', default='')
    ap.add_argument('--trace', action='store_true')
    ap.add_argument('--procedure', default='main')
    args = ap.parse_args(argv)

    procs = parse_program(Path(args.script))
    if args.procedure not in procs:
        print('no procedure %s' % args.procedure, file=sys.stderr)
        return 1
    eng = Engine(trace=args.trace)
    eng.run(procs[args.procedure])

    names = [n for n in args.dump.split(',') if n] or sorted(eng.tuples.keys())
    for n in names:
        if n in eng.objects:
            print('%s\tobj' % n)
        elif n in eng.tuples:
            print('%s\t%s' % (n, eng.describe(eng.tuples[n])))
        else:
            print('%s\t<undefined>' % n)
    return 0


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1:]))