"""Classify the baseline symbols so later phases know what they are looking at.

Produces baseline/SYMBOL_INVENTORY.md, grouping exports by kind (operator,
tuple primitive, call framework, internal infrastructure) and, for the C++
binding, by owning class. This is the input for planning the algorithm
domains, not a proof of behaviour.
"""

from __future__ import annotations

import collections
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pe_reader import PE  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "bin"
OUT = ROOT / "baseline" / "SYMBOL_INVENTORY.md"


def load(name):
    return PE(str(BIN / name)).exports()


def classify_halcon(sym):
    if sym.startswith("BLOCKALLOC_INTERNAL_"):
        return "块分配器"
    if sym.startswith("Hc"):
        return "C 调用框架 (Hc*)"
    if sym.startswith("CLI"):
        return "紧凑 I/O (CLI*)"
    if sym.startswith("T_"):
        return "泛型算子 (T_*)"
    if sym.startswith("F_"):
        return "元组底层 (F_*)"
    if re.match(r"^H[A-Z][A-Za-z0-9]*$", sym):
        return "算子实现 (H*)"
    if sym.startswith("H"):
        return "运行时设施 (H*)"
    if sym.startswith("__") or sym.startswith("?"):
        return "内部/修饰名"
    return "其他 plain C"


def classify_halconc(sym):
    if sym.startswith("T_"):
        return "泛型算子 (T_)"
    if sym.startswith("F_"):
        return "元组底层 (F_)"
    if sym.startswith("Hc"):
        return "C 调用框架 (Hc)"
    if sym.startswith("CLI"):
        return "紧凑 I/O (CLI)"
    if re.match(r"^[A-Z][A-Z]+", sym):
        return "内存/类型辅助"
    return "算子 (类型安全)"


def class_of(sym):
    """Owning class of an MSVC mangled symbol.

    ``?Length@HTuple@HalconCpp@@QEBA_JXZ`` -> ``HTuple``
    ``?foo@HalconCpp@@YAXXZ``              -> ``HalconCpp`` (free function)
    """
    cut = sym.find("@@")
    head = sym if cut < 0 else sym[:cut]
    parts = [p for p in head.split("@")[1:] if p]
    if not parts:
        return "(自由函数)"
    scope = parts[0]
    # Template arguments leak into the scope token; keep the base name.
    scope = re.sub(r"^\?\$", "", scope)
    scope = scope.split("<")[0]
    return scope or "(自由函数)"


def table(counter, title):
    lines = ["### " + title, "", "| 类别 | 数量 |", "|---|---:|"]
    for key, value in counter.most_common():
        lines.append("| `" + str(key) + "` | " + str(value) + " |")
    lines.append("| **合计** | **" + str(sum(counter.values())) + "** |")
    lines.append("")
    return lines


def main():
    halcon = load("halcon.dll")
    halconc = load("halconc.dll")
    halconcpp = load("halconcpp.dll")
    engine = load("hdevenginecpp.dll")

    out = [
        "# 符号归属清单",
        "",
        "由 `tools/classify_symbols.py` 生成，数据源为发行版 `bin/` 下的原生 PE。",
        "仅用于规划，不构成行为证明。",
        "",
        "- `halcon.dll`       " + str(len(halcon)) + " 个导出",
        "- `halconc.dll`      " + str(len(halconc)) + " 个导出",
        "- `halconcpp.dll`    " + str(len(halconcpp)) + " 个导出",
        "- `hdevenginecpp.dll` " + str(len(engine)) + " 个导出",
        "",
        "---",
        "",
    ]

    out += table(collections.Counter(classify_halcon(s) for s in halcon), "halcon.dll")
    out += table(collections.Counter(classify_halconc(s) for s in halconc), "halconc.dll")

    cpp_names = [s for s in halconcpp if s.startswith("?")]
    out += table(collections.Counter(class_of(s) for s in cpp_names),
                 "halconcpp.dll（按所属类，取前 40）")

    eng_c = [s for s in engine if not s.startswith("?")]
    eng_cpp = [s for s in engine if s.startswith("?")]
    eng_counter = collections.Counter()
    eng_counter["HCen* (C 接口)"] = len(eng_c)
    for s in eng_cpp:
        eng_counter[class_of(s) + " (C++)"] += 1
    out += table(eng_counter, "hdevenginecpp.dll")

    # Top classes only (the C++ table is long).
    text = "\n".join(out) + "\n"
    OUT.write_text(text, encoding="utf-8")
    print("written " + str(OUT))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())