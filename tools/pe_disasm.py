"""pe_disasm.py -- dump exports of a PE image as readable text / markdown.

The shipped HALCON binaries are the ground truth for this project (see
docs/HANDOVER.md), and reading one exported routine should not
need a whole-image analysis.  This tool parses the PE headers itself, resolves
the export table, and disassembles only the routines asked for, so an 81 MB
halcon.dll answers in well under a second per function.

    # list / search exports
    python tools/pe_disasm.py bin/halcon.dll --list --grep '^HXRealloc$'

    # one function to stdout
    python tools/pe_disasm.py bin/halcon.dll --export HXRealloc

    # one function per file under a directory
    python tools/pe_disasm.py bin/halcon.dll --export HXRealloc --markdown --out docs/decomp/halcon.dll

    # every export, grouped into directories, plus an index
    python tools/pe_disasm.py bin/halcon.dll --all --markdown --out docs/decomp/halcon.dll

Nothing is executed; only the file bytes are read, and output goes solely to the
paths you name.
"""
import argparse
import hashlib
import os
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path

try:
    import capstone
except ImportError:  # pragma: no cover
    raise SystemExit("capstone is required: python -m pip install capstone")

UNSAFE = re.compile(r'[<>:"/\\|?*\x00-\x1f]')

JUMPS = ("jmp", "je", "jne", "ja", "jb", "jae", "jbe", "jg", "jl", "jge", "jle",
         "js", "jns", "jo", "jno", "jp", "jnp", "jz", "jnz", "jcxz", "jecxz",
         "loop", "loope", "loopne")


def safe_name(name):
    """A name that is usable as one path component on Windows."""
    out = UNSAFE.sub("_", name).rstrip(". ")
    return out or "_"


class Pe:
    def __init__(self, path):
        self.path = Path(path)
        self.data = self.path.read_bytes()
        p = self.data
        if p[:2] != b"MZ":
            raise SystemExit("%s is not a PE image" % path)
        e_lfanew = struct.unpack_from("<I", p, 0x3C)[0]
        if p[e_lfanew:e_lfanew + 4] != b"PE\0\0":
            raise SystemExit("%s has no PE signature" % path)
        coff = e_lfanew + 4
        num_sections = struct.unpack_from("<H", p, coff + 2)[0]
        opt_size = struct.unpack_from("<H", p, coff + 16)[0]
        opt = coff + 20
        self.pe32p = struct.unpack_from("<H", p, opt)[0] == 0x20B
        self.image_base = struct.unpack_from("<Q" if self.pe32p else "<I",
                                             p, opt + 24)[0]
        dd = opt + (112 if self.pe32p else 96)
        self.dd = dd
        self.export_rva = struct.unpack_from("<I", p, dd)[0]

        self.sections = []
        sec_at = opt + opt_size
        for i in range(num_sections):
            o = sec_at + i * 40
            name = p[o:o + 8].rstrip(b"\0").decode("latin1")
            vsize, vaddr, rsize, roff = struct.unpack_from("<IIII", p, o + 8)
            self.sections.append((name, vaddr, max(vsize, rsize), roff, rsize))
        self.exports = self._read_exports()
        self.by_rva = defaultdict(list)
        for n, rva in self.exports.items():
            self.by_rva[rva].append(n)
        for v in self.by_rva.values():
            v.sort()
        self.func_ends = self._read_pdata()
        self._synth_exports()

    def _dir(self, index):
        rva, size = struct.unpack_from("<II", self.data, self.dd + index * 8)
        return rva, size

    def rva_to_off(self, rva):
        for _n, va, size, roff, rsize in self.sections:
            if va <= rva < va + size and rva - va < rsize:
                return roff + (rva - va)
        return None

    def section_of(self, rva):
        for name, va, size, _roff, _rsize in self.sections:
            if va <= rva < va + size:
                return name
        return None

    def _read_exports(self):
        data, exp_rva = self.data, self.export_rva
        if exp_rva == 0:
            return {}
        exp = self.rva_to_off(exp_rva)
        if exp is None:
            return {}
        n_names = struct.unpack_from("<I", data, exp + 24)[0]
        addr_funcs = struct.unpack_from("<I", data, exp + 28)[0]
        addr_names = struct.unpack_from("<I", data, exp + 32)[0]
        addr_ords = struct.unpack_from("<I", data, exp + 36)[0]
        names_off = self.rva_to_off(addr_names)
        ords_off = self.rva_to_off(addr_ords)
        funcs_off = self.rva_to_off(addr_funcs)
        out = {}
        for i in range(n_names):
            nrva = struct.unpack_from("<I", data, names_off + i * 4)[0]
            noff = self.rva_to_off(nrva)
            name = data[noff:data.index(b"\0", noff)].decode("latin1")
            ordv = struct.unpack_from("<H", data, ords_off + i * 2)[0]
            out[name] = struct.unpack_from("<I", data, funcs_off + ordv * 4)[0]
        return out

    def sha256(self):
        return hashlib.sha256(self.data).hexdigest()

    def _read_pdata(self):
        """Function boundaries from the x64 exception directory (.pdata).

        One RUNTIME_FUNCTION is three little endian DWORDs -- BeginAddress RVA,
        EndAddress RVA, UnwindInfoAddress RVA.  An EXE such as hrun.exe has no
        export table at all, so this is the only complete list of its functions;
        it is also what the OS uses, so the boundaries are exact.  Entries that
        do not describe a plausible range are dropped rather than guessed at."""
        idx = 3  # IMAGE_DIRECTORY_ENTRY_EXCEPTION
        rva, size = self._dir(idx)
        if rva == 0 or size < 12:
            return {}
        off = self.rva_to_off(rva)
        if off is None:
            return {}
        ends = {}
        for i in range(size // 12):
            beg, end, _unwind = struct.unpack_from("<III", self.data, off + i * 12)
            if beg == 0 and end == 0:
                continue
            if beg >= end or end - beg > 0x10000:
                continue
            if self.section_of(beg) is None:
                continue
            ends[beg] = end
        return ends

    def _synth_exports(self):
        """Give an image without exports one name per .pdata function.

        The names follow the usual disassembler convention, sub_<VA>, so a page
        can be cited from a debugger.  `synthetic` tells the index writer that
        the table is a function list rather than an export table."""
        self.synthetic = False
        if self.exports or not self.func_ends:
            return
        for beg in self.func_ends:
            name = "sub_%X" % (self.image_base + beg)
            self.exports[name] = beg
            self.by_rva.setdefault(beg, []).append(name)
        self.synthetic = True

    def next_export_rva(self, rva):
        later = [v for v in self.by_rva if v > rva]
        return min(later) if later else None

    def primary(self, rva):
        """One representative name for an RVA that several exports share."""
        return self.by_rva[rva][0]


def disassemble(pe, name, limit):
    """(rows, rva, file_off, pad_bytes, truncated) for one export."""
    rva = pe.exports[name]
    off = pe.rva_to_off(rva)
    if off is None:
        raise SystemExit("export %s has no file bytes (absolute symbol)" % name)
    md = capstone.Cs(capstone.CS_ARCH_X86,
                     capstone.CS_MODE_64 if pe.pe32p else capstone.CS_MODE_32)
    md.detail = False

    if pe.synthetic and rva in pe.func_ends:
        # .pdata gives the exact end of this function
        stop = pe.func_ends[rva]
    else:
        stop = pe.next_export_rva(rva)
    stop_off = pe.rva_to_off(stop) if stop is not None else None
    hard_end = off + limit
    hit_limit = True
    if stop_off is not None and stop_off < hard_end:
        hard_end = stop_off
        hit_limit = False

    rows = []
    pos = off
    tail = 0
    while pos < hard_end:
        advanced = False
        for insn in md.disasm(pe.data[pos:hard_end],
                              pe.image_base + rva + (pos - off)):
            note = ""
            if insn.mnemonic in ("call",) + JUMPS and \
                    insn.op_str.startswith("0x"):
                trva = int(insn.op_str, 16) - pe.image_base
                if trva in pe.by_rva:
                    note = "-> %s" % pe.primary(trva)
                elif pe.section_of(trva) is not None:
                    note = "local 0x%X" % trva
                else:
                    note = "outside"
            rows.append((insn.address, insn.bytes.hex(" "), insn.mnemonic,
                         insn.op_str, note))
            pos += insn.size
            advanced = True
            if insn.mnemonic == "ret":
                probe, pad = pos, 0
                while probe < hard_end and pe.data[probe] in (0xCC, 0x90, 0x00):
                    probe += 1
                    pad += 1
                if pad >= 2:
                    tail = pad
                    pos = probe
                    hit_limit = False
                    break
        if not advanced:
            hit_limit = False
            break
        if tail:
            break

    while rows and rows[-1][2] in ("nop", "int3"):
        rows.pop()
    return rows, rva, off, tail, hit_limit and bool(rows)


def _rows_body(rows):
    return sum(len(r[1].replace(" ", "")) // 2 for r in rows)


def render_text(pe, name, rows, rva, off, tail, truncated):
    lines = ["; %s  from %s" % (name, pe.path.name),
             "; sha256   %s" % pe.sha256(),
             "; imagebase 0x%X" % pe.image_base,
             "; rva 0x%X   va 0x%X   file offset 0x%X"
             % (rva, pe.image_base + rva, off),
             "; %d instructions, %d code bytes%s%s"
             % (len(rows), _rows_body(rows),
                ", %d padding bytes" % tail if tail else "",
                ", TRUNCATED at the byte limit" if truncated else ""),
             ""]
    for addr, raw, mnem, ops, note in rows:
        line = "%016X  %-24s %-8s %s" % (addr, raw, mnem, ops)
        if note:
            line = "%-78s ; %s" % (line, note)
        lines.append(line.rstrip())
    return "\n".join(lines) + "\n"


def render_markdown(pe, name, rows, rva, off, tail, truncated):
    aliases = [n for n in pe.by_rva[rva] if n != name]
    lines = ["### `%s`" % name, "", "| | |", "|---|---|",
             "| image | `%s` |" % pe.path.name,
             "| sha256 | `%s` |" % pe.sha256(),
             "| image base | `0x%X` |" % pe.image_base,
             "| RVA | `0x%X` |" % rva,
             "| VA | `0x%X` |" % (pe.image_base + rva),
             "| file offset | `0x%X` |" % off,
             "| instructions | %d |" % len(rows),
             "| code bytes | %d |" % _rows_body(rows)]
    if tail:
        lines.append("| padding after ret | %d bytes |" % tail)
    if truncated:
        lines.append("| truncated | yes -- stopped at the byte limit, the routine "
                     "continues past it |")
    if aliases:
        lines.append("| shared with | %s |"
                     % ", ".join("`%s`" % a for a in aliases))
    lines += ["", "```asm"]
    for addr, raw, mnem, ops, note in rows:
        line = "%016X  %-8s %s" % (addr, mnem, ops)
        if note:
            line = "%-56s ; %s" % (line, note)
        lines.append(line.rstrip())
    lines.append("```")
    return "\n".join(lines) + "\n"


def render_alias(pe, alias, primary, rva, link):
    return "\n".join([
        "### `%s`" % alias, "",
        "`%s` shares its entry point with [`%s`](%s) -- the export table maps"
        % (alias, primary, link),
        "both names to RVA `0x%X`, so the listing is the same and is kept once."
        % rva, "",
        "| | |", "|---|---|",
        "| image | `%s` |" % pe.path.name,
        "| RVA | `0x%X` |" % rva,
        "| VA | `0x%X` |" % (pe.image_base + rva),
        ""]) + "\n"


def layout_for(pe, threshold=200):
    """Directory component(s) for an export name.

    Grouping is case-insensitive on purpose: Windows and macOS map `Hr` and `HR`
    to the same directory, and halcon.dll has 17 such pairs (`HP`+`Hp` alone is
    238 exports), so an exact-case split would silently overwrite half of them.
    The displayed spelling is the alphabetically first name of the group.

    One directory per two-character prefix, plus a third character when the
    group would exceed `threshold` files (halcon.dll has 892 IP* exports)."""
    g2 = defaultdict(list)
    g3 = defaultdict(list)
    for n in pe.exports:
        g2[n[:2].upper()].append(n)
        if len(n) >= 3:
            g3[n[:3].upper()].append(n)
    rep2 = {k: min(v)[:2] for k, v in g2.items()}
    rep3 = {k: (min(v)[:3] if v else "") for k, v in g3.items()}

    def place(name):
        k2 = name[:2].upper()
        comps = [safe_name(rep2.get(k2, name[:2]))]
        if len(g2.get(k2, ())) > threshold and len(name) >= 3:
            comps.append(safe_name(rep3.get(name[:3].upper(), name[:3])))
        return "/".join(comps)
    return place


# C++ decorated names can be very long.  The worst in halconcpp.dll is a 214
# character stem, which pushes the absolute path to 296 -- past the 260 character
# MAX_PATH that Windows and git still honour by default.  A stem of 150 keeps the
# path under 200 with room for any prefix layout, so it is the cap here.  A name
# that has to be cut keeps its readable head plus the RVA, which is what makes it
# unique; the full name is still the page title and the index entry.
STEM_LIMIT = 150


def fit_stem(fname, rva):
    if len(fname) <= STEM_LIMIT:
        return fname
    suffix = "@%X" % rva
    return fname[:STEM_LIMIT - len(suffix)] + suffix


def assign_paths(pe, place):
    """name -> relative output path.

    Windows and macOS compare file names case-insensitively, and halcon.dll
    exports both `HXRealloc` and `HXrealloc` (different RVAs, different code).
    Any group that would collide gets the RVA appended, so both survive.

    Stems longer than STEM_LIMIT are cut and stamped with the RVA, because an
    over-long name cannot be written to disk at all (see the note above)."""
    lower = defaultdict(list)
    for n in pe.exports:
        lower[safe_name(n).lower()].append(n)
    collide = set()
    for names in lower.values():
        if len(names) > 1:
            collide.update(names)
    paths = {}
    taken = set()
    for n in sorted(pe.exports, key=lambda x: (pe.exports[x], x)):
        rva = pe.exports[n]
        fname = safe_name(n)
        if n in collide:
            fname += "@%X" % rva
        fname = fit_stem(fname, rva)
        rel = Path(place(n)) / (fname + ".md")
        # Cutting can make two names look alike; the RVA normally keeps them
        # apart, but two aliases of one RVA share it, so fall back to a counter.
        if rel.as_posix().lower() in taken:
            bump = 2
            while True:
                alt = Path(place(n)) / ("%s~%d.md" % (fname, bump))
                if alt.as_posix().lower() not in taken:
                    rel = alt
                    break
                bump += 1
        taken.add(rel.as_posix().lower())
        paths[n] = rel
    return paths


def dump_directory(pe, out_dir, limit, threshold, verbose=True):
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    place = layout_for(pe, threshold)
    paths = assign_paths(pe, place)

    no_bytes = [n for n in pe.exports if pe.rva_to_off(pe.exports[n]) is None]
    primary_of = {rva: pe.primary(rva) for rva in pe.by_rva}
    stats = []
    seen = 0
    for name in sorted(pe.exports, key=lambda n: (pe.exports[n], n)):
        rva = pe.exports[name]
        prim = primary_of[rva]
        rel = paths[prim]
        if name != prim:
            dest = out_dir / paths[name]
            dest.parent.mkdir(parents=True, exist_ok=True)
            link = Path(os.path.relpath(out_dir / paths[prim], dest.parent))
            dest.write_text(render_alias(pe, name, prim, rva, link.as_posix()),
                            encoding="utf-8-sig", newline="\n")
            stats.append((alias_row(name, rva, dest.relative_to(out_dir))))
            continue
        if pe.rva_to_off(rva) is None:
            stats.append((symbol_row(name, rva)))
            continue
        rows, rva, off, tail, trunc = disassemble(pe, name, limit)
        dest = out_dir / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(render_markdown(pe, name, rows, rva, off, tail, trunc),
                        encoding="utf-8-sig", newline="\n")
        stats.append((function_row(name, rva, len(rows), _rows_body(rows),
                                   trunc, rel)))
        seen += 1
        if verbose and seen % 250 == 0:
            print("  ... %d functions" % seen, flush=True)
    write_index(pe, out_dir, stats, paths)
    print("dumped %d functions, %d shared-entry aliases, %d symbols without "
          "code, into %s" % (seen, sum(1 for s in stats if s[1] == "alias"),
                             len(no_bytes), out_dir))


def function_row(name, rva, insn, code, trunc, rel):
    return (name, "function", rva, insn, code, "yes" if trunc else "", rel)


def alias_row(name, rva, rel):
    return (name, "alias", rva, 0, 0, "", rel)


def symbol_row(name, rva):
    return (name, "symbol", rva, 0, 0, "", None)


def repo_root_for(out_dir):
    """Walk up until the directory that holds tools/pe_disasm.py is found."""
    d = Path(out_dir).resolve()
    for anc in [d] + list(d.parents):
        if (anc / "tools" / "pe_disasm.py").exists():
            return anc
    return None


def write_index(pe, out_dir, stats, paths):
    """One _index.md per directory level, plus the machine readable _index.tsv.

    Every directory gets its own index so the links work at any depth: a group
    such as IP/ is split into IP/IPB/, IP/IPI/ ... and the intermediate level
    lists its children."""
    out_dir = Path(out_dir).resolve()
    repo = repo_root_for(out_dir)

    tsv = ["name\tkind\trva\tinstructions\tcode_bytes\ttruncated\tfile"]
    for name, kind, rva, insn, code, trunc, rel in stats:
        tsv.append("%s\t%s\t0x%X\t%d\t%d\t%s\t%s"
                   % (name, kind, rva, insn, code, trunc,
                      rel.as_posix() if rel else ""))
    (out_dir / "_index.tsv").write_text("\n".join(tsv) + "\n",
                                        encoding="utf-8", newline="\n")

    nodes = {"": {"files": [], "subdirs": set()}}
    for row in stats:
        rel = row[6]
        if rel is None:
            continue
        d = Path(rel).parent.as_posix()
        d = "" if d == "." else d
        nodes.setdefault(d, {"files": [], "subdirs": set()})["files"].append(row)
        parts = [x for x in d.split("/") if x]
        for i in range(len(parts)):
            parent = "/".join(parts[:i])
            child = "/".join(parts[:i + 1])
            nodes.setdefault(parent, {"files": [], "subdirs": set()})
            nodes[parent]["subdirs"].add(child)

    fns = [r for r in stats if r[1] == "function"]
    ali = [r for r in stats if r[1] == "alias"]
    sym = [r for r in stats if r[1] == "symbol"]

    for d, node in nodes.items():
        dpath = out_dir if not d else out_dir / d
        dpath.mkdir(parents=True, exist_ok=True)
        name = d.split("/")[-1] if d else pe.path.name
        lines = ["# `%s`" % name, ""]
        tool = None
        if repo is not None:
            tool = Path(os.path.relpath(repo / "tools" / "pe_disasm.py", dpath))
        intro = "Generated by [tools/pe_disasm.py](%s) -- do not edit by hand." \
                % tool.as_posix() if tool else \
                "Generated by `tools/pe_disasm.py` -- do not edit by hand."
        if d:
            up = "../_index.md"
            parent_name = d.split("/")[-2] if "/" in d else pe.path.name
            lines.append("%s Back to [%s](%s)." % (intro, parent_name, up))
        else:
            lines.append(intro)
        lines.append("")

        if not d:
            source = ("functions from `.pdata`" if getattr(pe, "synthetic", False)
                      else "exports")
            lines += ["| | |", "|---|---|",
                      "| image | `%s` |" % pe.path.name,
                      "| sha256 | `%s` |" % pe.sha256(),
                      "| image base | `0x%X` |" % pe.image_base,
                      "| %s | %d |" % (source, len(pe.exports)),
                      "| functions | %d |" % len(fns),
                      "| shared-entry aliases | %d |" % len(ali),
                      "| data symbols without code | %d |" % len(sym),
                      "",
                      "Machine readable table: [`_index.tsv`](_index.tsv).", ""]

        if node["subdirs"]:
            lines += ["## Subdirectories", "", "| directory | files |", "|---|---|"]
            for child in sorted(node["subdirs"]):
                cnt = sum(len(nodes[c]["files"]) for c in nodes
                          if c == child or c.startswith(child + "/"))
                lines.append("| [`%s/`](%s/_index.md) | %d |"
                             % (child.split("/")[-1], child.split("/")[-1], cnt))
            lines.append("")

        if node["files"]:
            lines += ["## Functions", "",
                      "| function | RVA | instructions | code bytes | truncated |",
                      "|---|---|---|---|---|"]
            for fname_, kind, rva, insn, code, trunc, rel in sorted(node["files"]):
                base = Path(rel).name
                shown = fname_.split("@")[0] if "@" in base else fname_
                if kind == "alias":
                    lines.append("| [`%s`](%s) *(alias)* | `0x%X` | - | - | - |"
                                 % (shown, base, rva))
                else:
                    lines.append("| [`%s`](%s) | `0x%X` | %d | %d | %s |"
                                 % (shown, base, rva, insn, code, trunc or ""))
            lines.append("")

        if not d and sym:
            heading = ("## Symbols without code"
                       if getattr(pe, "synthetic", False)
                       else "## Exports without code")
            lines += [heading, "",
                      "These exports have no file bytes -- they are data symbols "
                      "(globals, tables) or absolute symbols, so there is nothing "
                      "to disassemble and no page is written.", "", "| symbol | RVA |", "|---|---|"]
            for sname, _k, rva, _i, _c, _t, _r in sym:
                lines.append("| `%s` | `0x%X` |" % (sname, rva))
            lines.append("")

        (dpath / "_index.md").write_text("\n".join(lines) + "\n",
                                         encoding="utf-8-sig", newline="\n")


def main(argv):
    ap = argparse.ArgumentParser()
    ap.add_argument("image")
    ap.add_argument("--list", action="store_true", help="list matching exports")
    ap.add_argument("--export", action="append", default=[], metavar="NAME")
    ap.add_argument("--rva", action="append", default=[], metavar="0xADDR",
                    help="disassemble the function at this RVA even when it is "
                         "not exported (internal helpers)")
    ap.add_argument("--all", action="store_true",
                    help="with --out, dump every export")
    ap.add_argument("--grep", default=None,
                    help="with --list, a regular expression over export names")
    ap.add_argument("--markdown", action="store_true")
    ap.add_argument("--out", default=None, help="directory for the output")
    ap.add_argument("--group-threshold", type=int, default=200,
                    help="split a prefix directory above this many files")
    ap.add_argument("--limit", type=lambda s: int(s, 0), default=0x1000,
                    help="max bytes per routine (default 0x1000)")
    args = ap.parse_args(argv)

    pe = Pe(args.image)

    if args.list or (not args.export and not args.all and not args.rva):
        names = sorted(pe.exports)
        if args.grep:
            pat = re.compile(args.grep, re.IGNORECASE)
            names = [n for n in names if pat.search(n)]
        for n in names[:400]:
            print("%-16X %s" % (pe.exports[n], n))
        print("; %d of %d exports shown" % (min(len(names), 400),
                                            len(pe.exports)))
        return 0

    if args.all:
        if not args.out:
            raise SystemExit("--all needs --out DIR")
        dump_directory(pe, args.out, args.limit, args.group_threshold)
        return 0

    out_dir = Path(args.out) if args.out else None
    if out_dir:
        out_dir.mkdir(parents=True, exist_ok=True)

    # An internal helper has no export name, so it gets a synthetic one that
    # records where it lives.  The .pdata end (when present) still bounds it, so
    # the body is exact rather than "until the next export".
    for spec in args.rva:
        rva = int(spec, 0)
        off = pe.rva_to_off(rva)
        if off is None:
            print("%s: no file bytes at that RVA" % spec, file=sys.stderr)
            continue
        name = "rva_%X" % rva
        pe.exports[name] = rva
        pe.by_rva.setdefault(rva, []).append(name)
        rows, rva2, off2, tail, trunc = disassemble(pe, name, args.limit)
        render = render_markdown if args.markdown else render_text
        text = render(pe, name, rows, rva2, off2, tail, trunc)
        # the rendered title should name the address, not the placeholder
        text = text.replace("`rva_%X`" % rva, "`sub_%X`" % (pe.image_base + rva), 1)
        text = text.replace("; rva_%X " % rva, "; sub_%X " % (pe.image_base + rva), 1)
        if out_dir:
            dest = out_dir / ("sub_%X" % (pe.image_base + rva) +
                              (".md" if args.markdown else ".asm"))
            dest.write_text(text, encoding="utf-8-sig", newline="\n")
            print("written: %s (%d instructions%s)"
                  % (dest, len(rows), ", truncated" if trunc else ""))
        else:
            sys.stdout.write(text)
    for name in args.export:
        if name not in pe.exports:
            print("not an export: %s" % name, file=sys.stderr)
            continue
        if pe.rva_to_off(pe.exports[name]) is None:
            print("%s: no file bytes (data / absolute symbol), RVA 0x%X"
                  % (name, pe.exports[name]))
            continue
        rows, rva, off, tail, trunc = disassemble(pe, name, args.limit)
        render = render_markdown if args.markdown else render_text
        text = render(pe, name, rows, rva, off, tail, trunc)
        if out_dir:
            dest = out_dir / (safe_name(name) + (".md" if args.markdown else ".asm"))
            dest.write_text(text, encoding="utf-8-sig", newline="\n")
            print("written: %s (%d instructions%s)"
                  % (dest, len(rows), ", truncated" if trunc else ""))
        else:
            sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
