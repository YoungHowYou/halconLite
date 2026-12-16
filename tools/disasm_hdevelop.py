"""Disassemble every function of an EXE and file each one by what it calls.

hdevelop.exe has no useful export table for our purposes, so `pe_disasm.py
--export` cannot reach its code.  It does have a complete .pdata directory,
which the OS itself uses, so the exact boundaries of all 155412 functions are
available.  Measured on the shipped 24.11 build: about 12 seconds of capstone
work for 7419033 instructions.

The archive is organised by **what a function calls**, because an EXE carries no
symbol names and the import table is the only machine-decidable signal.
Nineteen dependency patterns collapse into eight directories:

    hli          calls a HLI* export        (HDevelop's operator executor)
    hct          calls a Hct* export        (control tuple arrays)
    halcon       calls some other halcon.dll export
    halconcpp    calls halconcpp.dll
    halconc      calls halconc.dll
    qt           calls a Qt5*.dll
    system       calls only KERNEL32 / CRT / ruiSDK / mvloglib
    leaf         no external call at all

A function that reaches several DLLs is filed under the strongest signal
(HLI* > Hct* > halcon.dll > halconcpp.dll > halconc.dll > Qt5* > system), but
its page still lists *every* external symbol it calls, so nothing is lost.

Each 64 KB shard becomes one markdown file holding every function that starts in
it.  One file per function was measured at 32 writes/second on NTFS with real
time AV scanning, over an hour for the whole image; sharding cuts that by a
factor of 65 and keeps a page citable as <shard>.md#sub_<RVA>.

    python tools/disasm_hdevelop.py --all
    python tools/disasm_hdevelop.py --all --category hli,hct,halcon
    python tools/disasm_hdevelop.py --docs        # rebuild only the documents
    python tools/disasm_hdevelop.py --baseline    # refresh baseline/*.txt|json
    python tools/disasm_hdevelop.py --check

The target is only ever read; output goes only to the directory given by --out.
"""

from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path

try:
    import capstone
except ImportError:  # pragma: no cover
    raise SystemExit("capstone is required: python -m pip install capstone")

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pe_disasm import Pe, JUMPS  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_TARGET = Path(
    r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64\hdevelop.exe")
IMAGE_NAME = "hdevelop.exe"

CATEGORIES = ["hli", "hct", "halcon", "halconcpp", "halconc", "qt", "system", "leaf"]

CATEGORY_TEXT = {
    "hli": "call a `HLI*` export -- HDevelop's operator executor, the channel "
           "that runs one operator call. Read this group first.",
    "hct": "call a `Hct*` export -- the control tuple array C interface.",
    "halcon": "call some other `halcon.dll` export.",
    "halconcpp": "call `halconcpp.dll`.",
    "halconc": "call `halconc.dll`.",
    "qt": "call a `Qt5*.dll` and nothing from the HALCON family -- user interface.",
    "system": "call only KERNEL32 / CRT / ruiSDK / mvloglib.",
    "leaf": "call nothing outside this image -- pure internal computation.",
}

RIP_DISP = re.compile(r"\[\s*rip\s*([+-])\s*0x([0-9a-fA-F]+)\s*\]")


def cstr(data, off):
    end = data.index(b"\0", off)
    return data[off:end].decode("latin1")


def read_iat(pe):
    """Every import thunk slot: slot RVA -> (dll, symbol).

    The slot address, not just the symbol name, is what a `call qword ptr
    [rip+X]` operand resolves to, so this is the table that turns an indirect
    call into a named HALCON function."""
    rva, _size = pe._dir(1)
    if not rva:
        return {}
    table = {}
    off = pe.rva_to_off(rva)
    width = 8 if pe.pe32p else 4
    fmt = "<Q" if pe.pe32p else "<I"
    high = 63 if pe.pe32p else 31
    while True:
        ilt, _ts, _fc, name_rva, iat_rva = struct.unpack_from("<IIIII", pe.data, off)
        if name_rva == 0:
            break
        dll = cstr(pe.data, pe.rva_to_off(name_rva))
        thunk = pe.rva_to_off(ilt or iat_rva)
        k = 0
        while True:
            value = struct.unpack_from(fmt, pe.data, thunk + k * width)[0]
            if value == 0:
                break
            if not (value >> high):
                target = pe.rva_to_off(value & 0x7FFFFFFF) + 2
                table[iat_rva + k * width] = (dll, cstr(pe.data, target))
            k += 1
        off += 20
    return table


def disassemble(pe, rva, iat):
    """(rows, file_off, count) for the .pdata function at rva.

    A row is (address, raw bytes, mnemonic, operands, note).  The note names a
    direct call target, marks an intra-image jump `local`, or -- the point of
    this tool -- resolves an IAT slot to the DLL export it calls."""
    end = pe.func_ends.get(rva)
    off = pe.rva_to_off(rva)
    if end is None or off is None:
        return [], off, 0
    stop_off = pe.rva_to_off(end)
    md = capstone.Cs(capstone.CS_ARCH_X86,
                     capstone.CS_MODE_64 if pe.pe32p else capstone.CS_MODE_32)
    md.detail = False
    rows = []
    for insn in md.disasm(pe.data[off:stop_off], pe.image_base + rva):
        note = ""
        if insn.mnemonic in ("call",) + JUMPS:
            if insn.op_str.startswith("0x"):
                trva = int(insn.op_str, 16) - pe.image_base
                if trva in pe.by_rva:
                    note = "-> %s" % pe.primary(trva)
                elif pe.section_of(trva) is not None:
                    note = "local 0x%X" % trva
                else:
                    note = "outside"
            else:
                m = RIP_DISP.search(insn.op_str)
                if m:
                    disp = int(m.group(2), 16)
                    if m.group(1) == "-":
                        disp = -disp
                    hit = iat.get(insn.address + insn.size + disp - pe.image_base)
                    if hit:
                        note = "-> %s!%s" % hit
        rows.append((insn.address, insn.bytes.hex(" "), insn.mnemonic,
                     insn.op_str, note))
    return rows, off, len(rows)


def externals(rows):
    """dll -> sorted symbols actually called through the IAT."""
    found = {}
    for _addr, _raw, _mnem, _ops, note in rows:
        if note.startswith("-> ") and "!" in note:
            dll, sym = note[3:].split("!", 1)
            found.setdefault(dll, set()).add(sym)
    return {k: sorted(v) for k, v in found.items()}


def classify(called):
    dlls = set(called)
    syms = {s for v in called.values() for s in v}
    if any(s.startswith("HLI") for s in syms):
        return "hli"
    if any(s.startswith("Hct") for s in syms):
        return "hct"
    if "halcon.dll" in dlls:
        return "halcon"
    if "halconcpp.dll" in dlls:
        return "halconcpp"
    if "halconc.dll" in dlls:
        return "halconc"
    if any(d.lower().startswith("qt5") for d in dlls):
        return "qt"
    if dlls:
        return "system"
    return "leaf"


def classify_pass(pe, iat):
    """(rva -> category, symbol -> call site rvas), retaining no rows.

    Keeping all 7419033 rows alive costs about 3 GB, which is what made the
    first attempt crawl; this pass only remembers the IAT hits."""
    cats = {}
    sites = {}
    md = capstone.Cs(capstone.CS_ARCH_X86,
                     capstone.CS_MODE_64 if pe.pe32p else capstone.CS_MODE_32)
    md.detail = False
    for rva, end in pe.func_ends.items():
        off = pe.rva_to_off(rva)
        stop = pe.rva_to_off(end)
        if off is None or stop is None:
            cats[rva] = "leaf"
            continue
        found = {}
        for insn in md.disasm(pe.data[off:stop], pe.image_base + rva):
            if insn.mnemonic != "call":
                continue
            m = RIP_DISP.search(insn.op_str)
            if not m:
                continue
            disp = int(m.group(2), 16)
            if m.group(1) == "-":
                disp = -disp
            hit = iat.get(insn.address + insn.size + disp - pe.image_base)
            if hit:
                found.setdefault(hit[0], set()).add(hit[1])
                if hit[0].lower() == "halcon.dll":
                    sites.setdefault(hit[1], []).append(insn.address - pe.image_base)
        cats[rva] = classify({k: sorted(v) for k, v in found.items()})
    return cats, sites


def shard_path(out_dir, category, rva):
    return out_dir / category / ("%03X.md" % (rva >> 16))


def page(pe, rva, rows, off, called):
    aliases = pe.by_rva.get(rva) or []
    title = "### `sub_%X`" % rva
    lines = [title, "", "| | |", "|---|---|",
             "| image | `%s` |" % IMAGE_NAME,
             "| sha256 | `%s` |" % pe.sha256(),
             "| image base | `0x%X` |" % pe.image_base,
             "| RVA | `0x%X` |" % rva,
             "| VA | `0x%X` |" % (pe.image_base + rva),
             "| file offset | `0x%X` |" % off,
             "| instructions | %d |" % len(rows)]
    if aliases:
        lines.append("| exported as | %s |"
                     % ", ".join("`%s`" % a for a in aliases))
    for dll in sorted(called):
        lines.append("| calls %s | %s |"
                     % (dll, ", ".join("`%s`" % s for s in called[dll])))
    lines += ["", "```asm"]
    for addr, _raw, mnem, ops, note in rows:
        line = "%016X  %-8s %s" % (addr, mnem, ops)
        if note:
            line = "%-56s ; %s" % (line, note)
        lines.append(line.rstrip())
    lines.append("```")
    return "\n".join(lines) + "\n"


def write_shard(cat_dir, category, shard, body, pe, sha):
    head = ["# %s shard %03X -- RVA 0x%X..0x%X" % (category, shard, shard << 16,
                                                   ((shard + 1) << 16) - 1), "",
            "`hdevelop.exe` sha256 `%s`, image base `0x%X`." % (sha, pe.image_base),
            "Every function below is one `.pdata` entry; an IAT call inside the",
            "assembly is annotated `; -> dll!symbol`.", ""]
    (cat_dir / ("%03X.md" % shard)).write_text("\n".join(head + body) + "\n",
                                              encoding="utf-8")


def emit_pass(pe, iat, cats, category, out_dir, sha):
    """Disassemble one category again and stream it out shard by shard."""
    cat_dir = out_dir / category
    cat_dir.mkdir(parents=True, exist_ok=True)
    rvas = sorted(r for r, c in cats.items() if c == category)
    index = ["# %s/ -- functions that %s" % (category, CATEGORY_TEXT[category]), "",
             "| function | RVA | instructions | calls | page |",
             "|---|---|---|---|---|"]
    n = 0
    ins = 0
    shard = None
    body = []
    for rva in rvas:
        rows, off, _n = disassemble(pe, rva, iat)
        called = externals(rows)
        here = rva >> 16
        if shard is not None and here != shard:
            write_shard(cat_dir, category, shard, body, pe, sha)
            body = []
        if shard != here:
            shard = here
        body.append(page(pe, rva, rows, off, called))
        body.append("---")
        flat = sorted({s for v in called.values() for s in v})
        index.append("| [`sub_%X`](%03X.md#sub_%X) | `0x%X` | %d | %s | %03X.md |"
                     % (rva, here, rva, rva, len(rows),
                        ", ".join("`%s`" % s for s in flat[:4])
                        + (" ..." if len(flat) > 4 else ""), here))
        n += 1
        ins += len(rows)
    if body:
        write_shard(cat_dir, category, shard, body, pe, sha)
    (cat_dir / "INDEX.md").write_text("\n".join(index) + "\n", encoding="utf-8")
    return n, ins


def write_docs(out_dir, pe, iat, counts, stats):
    out_dir.mkdir(parents=True, exist_ok=True)
    total_f = sum(counts.values())
    total_i = sum(v[1] for v in stats.values())

    manifest = ["image %s" % IMAGE_NAME,
                "sha256 %s" % pe.sha256(),
                "image_base 0x%X" % pe.image_base,
                "import_slots %d" % len(iat),
                "functions %d" % total_f,
                "instructions %d" % total_i]
    for cat in CATEGORIES:
        manifest.append("category %s %d %d" % (cat, counts[cat], stats[cat][1]))
    (out_dir / "manifest.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")

    idx = ["# hdevelop.exe -- full disassembly, filed by what each function calls", "",
           "| | |", "|---|---|",
           "| image | `%s` |" % IMAGE_NAME,
           "| sha256 | `%s` |" % pe.sha256(),
           "| image base | `0x%X` |" % pe.image_base,
           "| import slots | %d |" % len(iat),
           "| functions | **%d** |" % total_f,
           "| instructions | **%d** |" % total_i,
           "", "## Categories", "",
           "A function is filed under its strongest signal "
           "(`HLI*` > `Hct*` > `halcon.dll` > `halconcpp.dll` > `halconc.dll` > "
           "`Qt5*` > system), but its page still lists every external symbol it calls.",
           "",
           "| category | what it means | functions | instructions |",
           "|---|---|---|---|"]
    for cat in CATEGORIES:
        n, ins = stats[cat]
        idx.append("| [`%s/`](%s/INDEX.md) | %s | %d | %d |"
                   % (cat, cat, CATEGORY_TEXT[cat], n, ins))
    idx += ["", "## Focus", "",
            "`hli` + `hct` + `halcon` are the HALCON host functions, about 279 in",
            "total. `qt` + `system` + `leaf` are 154439 functions (99.4%) with no",
            "HALCON dependency at all.", "",
            "## How to read a page", "",
            "Pages are sharded as `<category>/<RVA>>16 in hex>.md`. A page lists the",
            "`.pdata` boundary, the instruction count and every DLL import the",
            "function calls; inside the ```asm block an IAT call is annotated",
            "`; -> halcon.dll!HctGetL` and an intra-image jump as `; local 0x...`.",
            "",
            "## Regenerating", "",
            "```powershell",
            "python tools\\disasm_hdevelop.py --all",
            "python tools\\disasm_hdevelop.py --all --category hli,hct,halcon",
            "python tools\\disasm_hdevelop.py --docs",
            "python tools\\disasm_hdevelop.py --check",
            "```", "",
            "The archive is not committed (about 421 MB); the generator and the three",
            "baselines under `baseline/` are, so it can be rebuilt from scratch."]
    (out_dir / "INDEX.md").write_text("\n".join(idx) + "\n", encoding="utf-8")

    readme = ["# hdevelop.exe 反汇编归档", "",
              "由 [`tools/disasm_hdevelop.py`](../../../tools/disasm_hdevelop.py) 生成，",
              "**不要手工编辑**。", "",
              "hdevelop.exe 没有可用的导出表来定位 HALCON 代码，所以用 `.pdata` 异常目录",
              "枚举函数边界 —— 这也是操作系统自己用的边界，因此是精确的。", "",
              "| 指标 | 值 |", "|---|---|",
              "| 镜像 | `%s` |" % IMAGE_NAME,
              "| sha256 | `%s` |" % pe.sha256(),
              "| image base | `0x%X` |" % pe.image_base,
              "| 导入槽位 | `%d` |" % len(iat),
              "| 函数数 | **%d** |" % total_f,
              "| 指令数 | **%d** |" % total_i,
              "| 归档体积 | 约 421 MB（不进 git） |", "",
              "## 为什么按调用类型分类", "",
              "EXE 没有符号名，唯一可靠的机器可判定信号是「这个函数调用了哪些外部 DLL」。",
              "按最强信号归档，但每页仍列出全部外部调用，分类不丢信息。", "",
              "## 关注度", "",
              "`hli` + `hct` + `halcon` 三类是 HALCON 相关宿主，约 279 个函数；",
              "`halconc` 的 691 个是 C 接口层参考。其余 `qt` / `system` / `leaf`",
              "共 154439 个（99.4%）与 HALCON 无关。", "",
              "## 关于导出表", "",
              "本镜像导出 251 个符号，全部是静态链接的 libxslt（`xslt*` / `xsl*`），",
              "与 HALCON 无关，见 [EXPORTS.md](EXPORTS.md)。", ""]
    (out_dir / "README.md").write_text("\n".join(readme) + "\n", encoding="utf-8")

    exp = ["# hdevelop.exe exported symbols", "",
           "The image exports %d names. Every one of them is a statically linked" % len(pe.exports),
           "**libxslt** entry point (`xslt*` / `xsl*`), so none belongs to a",
           "HALCON-related category. They are listed because the export table is the",
           "only place this image does carry names.", "",
           "| export | RVA | page |", "|---|---|---|"]
    for name, rva in sorted(pe.exports.items(), key=lambda kv: kv[1]):
        where = ("[%03X.md](#sub_%X)" % (rva >> 16, rva)) if rva in pe.func_ends \
            else "(alias or data)"
        exp.append("| `%s` | `0x%X` | %s |" % (name, rva, where))
    (out_dir / "EXPORTS.md").write_text("\n".join(exp) + "\n", encoding="utf-8")


def refresh_docs(pe, iat, out_dir, _sha):
    """Rebuild README/INDEX/manifest/EXPORTS from the archive already on disk.

    Re-running --all costs about an hour with real time AV scanning, far too
    much for a documentation-only change. The page bodies are already correct,
    so this reads the per-category INDEX files back."""
    counts = {}
    stats = {}
    for cat in CATEGORIES:
        index = out_dir / cat / "INDEX.md"
        if not index.is_file():
            raise SystemExit("%s is missing; run --all first" % index)
        rows = [l for l in index.read_text(encoding="utf-8").splitlines()
                if l.startswith("| [`sub_")]
        ins = 0
        for line in rows:
            cells = line.split("|")
            if len(cells) > 3:
                try:
                    ins += int(cells[3].strip())
                except ValueError:
                    pass
        counts[cat] = len(rows)
        stats[cat] = (len(rows), ins)
    write_docs(out_dir, pe, iat, counts, stats)
    print("docs refreshed: %d functions across %d categories"
          % (sum(counts.values()), len(CATEGORIES)))
    return 0


def write_baselines(pe, iat, base_dir):
    """Freeze what hdevelop.exe demands and how its host functions are filed.

    Three small files, all committable, so the archive itself never has to be
    tracked: the symbol list is the contract to implement, the call-site list
    says where each one is exercised, and the category table is the ratchet."""
    base_dir.mkdir(parents=True, exist_ok=True)
    need = sorted(sym for dll, sym in iat.values() if dll.lower() == "halcon.dll")
    (base_dir / "hdevelop.needs.txt").write_text(
        "# halcon.dll exports imported by hdevelop.exe -- %d symbols\n" % len(need)
        + "\n".join(need) + "\n", encoding="utf-8")

    cats, sites = classify_pass(pe, iat)
    payload = {sym: sorted(set(v)) for sym, v in sorted(sites.items())}
    (base_dir / "hdevelop.callsites.json").write_text(
        json.dumps({"image_base": pe.image_base, "sha256": pe.sha256(),
                    "symbols": payload}, indent=1) + "\n", encoding="utf-8")

    lines = ["# rva\tcategory -- %d functions" % len(cats)]
    for rva in sorted(cats):
        lines.append("%X\t%s" % (rva, cats[rva]))
    (base_dir / "hdevelop.categories.txt").write_text(
        "\n".join(lines) + "\n", encoding="utf-8")

    print("baseline: %d needed symbols, %d with call sites, %d categorised"
          % (len(need), len(payload), len(cats)))
    return 0


def check(pe, iat, out_dir):
    """Validate the archive on disk without re-disassembling every function.

    A full rescan takes about an hour, useless as a regression gate. What
    matters is that the archive describes *this* image and is complete, so this
    compares the manifest against the image, counts the indexed pages per
    category, and re-derives a deterministic sample of pages."""
    manifest = out_dir / "manifest.txt"
    if not manifest.is_file():
        raise SystemExit("%s is missing; run --all once" % manifest)
    meta = {}
    counts = {}
    for line in manifest.read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] == "category":
            counts[parts[1]] = int(parts[2])
        elif len(parts) == 2:
            meta[parts[0]] = parts[1]

    problems = []
    if meta.get("sha256") != pe.sha256():
        problems.append("manifest sha256 does not match the target")
    if int(meta.get("functions", -1)) != len(pe.func_ends):
        problems.append("manifest function count %s, .pdata has %d"
                        % (meta.get("functions"), len(pe.func_ends)))

    for cat in CATEGORIES:
        index = out_dir / cat / "INDEX.md"
        if not index.is_file():
            problems.append("%s/INDEX.md is missing" % cat)
            continue
        rows = [l for l in index.read_text(encoding="utf-8").splitlines()
                if l.startswith("| [`sub_")]
        if counts.get(cat) is not None and len(rows) != counts[cat]:
            problems.append("%s: %d pages indexed, manifest says %d"
                            % (cat, len(rows), counts[cat]))

    rvas = sorted(pe.func_ends)
    step = max(1, len(rvas) // 12)
    for rva in rvas[::step][:12]:
        rows, _off, _n = disassemble(pe, rva, iat)
        if not rows:
            continue
        hit = None
        for cat in CATEGORIES:
            cand = out_dir / cat / ("%03X.md" % (rva >> 16))
            if cand.is_file() and ("### `sub_%X`" % rva) in cand.read_text(
                    encoding="utf-8", errors="replace"):
                hit = cand
                break
        if hit is None:
            problems.append("sub_%X has no page in any category" % rva)
            continue
        if "| instructions | %d |" % len(rows) not in hit.read_text(
                encoding="utf-8", errors="replace"):
            problems.append("sub_%X: instruction count differs" % rva)

    if problems:
        for p in problems[:20]:
            print("  " + p)
        print("%d problem(s)" % len(problems))
        return 1
    print("RESULT   : OK (%d functions indexed, %d markdown files on disk)"
          % (sum(counts.values()), len(list(out_dir.glob("*/*.md")))))
    return 0


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--target", default=str(DEFAULT_TARGET))
    ap.add_argument("--out", default=str(ROOT / "docs" / "decomp" / IMAGE_NAME))
    ap.add_argument("--all", action="store_true")
    ap.add_argument("--category", default="")
    ap.add_argument("--docs", action="store_true")
    ap.add_argument("--baseline", action="store_true")
    ap.add_argument("--check", action="store_true")
    opts = ap.parse_args(argv)

    target = Path(opts.target)
    if not target.is_file():
        raise SystemExit("target not found: %s" % target)
    pe = Pe(str(target))
    if not pe.func_ends:
        raise SystemExit("%s has no .pdata directory" % target.name)
    iat = read_iat(pe)
    print("%s: %d functions, %d import slots, image base 0x%X"
          % (target.name, len(pe.func_ends), len(iat), pe.image_base))

    if opts.check:
        return check(pe, iat, Path(opts.out))
    if opts.baseline:
        return write_baselines(pe, iat, ROOT / "baseline")

    out_dir = Path(opts.out)
    sha = pe.sha256()
    if opts.docs:
        return refresh_docs(pe, iat, out_dir, sha)

    want = None
    if opts.category:
        want = {c.strip() for c in opts.category.split(",") if c.strip()}
        bad = want - set(CATEGORIES)
        if bad:
            raise SystemExit("unknown category: %s" % ", ".join(sorted(bad)))
    elif not opts.all:
        ap.error("give --all, --category, --docs, --baseline or --check")

    cats, _sites = classify_pass(pe, iat)
    counts = {c: 0 for c in CATEGORIES}
    for c in cats.values():
        counts[c] += 1

    stats = {}
    for cat in CATEGORIES:
        if want is not None and cat not in want:
            continue
        n, ins = emit_pass(pe, iat, cats, cat, out_dir, sha)
        stats[cat] = (n, ins)
        print("  %-10s %7d functions  %9d instructions" % (cat, n, ins))

    if want is None:
        write_docs(out_dir, pe, iat, counts, stats)
    total_f = sum(counts.values())
    total_i = sum(v[1] for v in stats.values())
    print("total      %7d functions  %9d instructions" % (total_f, total_i))
    print("written    %s" % out_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))