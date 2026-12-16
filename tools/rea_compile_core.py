"""rea_compile_core.py -- decompile the body behind CompileUsedProcedures.

HDevProgram::CompileUsedProcedures is a wrapper that calls FUN_18001bd80, so
that is where the compile decision lives.  The point of interest is what the
pass does when a statement names something it cannot resolve: the black box
already shows the statement is dropped and the run continues, and this records
the code path that decides it.
"""
import json
import os
import sys

sys.path.insert(0, r"C:\Users\haoyu.yang\Desktop\source\halconLite\tools")
from rea_cli import Rea

TARGET = r"C:\Users\haoyu.yang\Desktop\source\halconLite\bin\hdevenginecpp.dll"
OUT = os.path.join(os.environ["TEMP"], "rea_compile_core.json")
CORE = "0x18001bd80"
report = {}


def brief(res):
    return (res or {}).get("normalized_result")


def text_of(res):
    nr = brief(res)
    if isinstance(nr, dict):
        for key in ("pseudo_code", "code", "text", "decompilation"):
            if isinstance(nr.get(key), str):
                return nr[key]
        return json.dumps(nr)[:6000]
    return str(nr)[:6000]


r = Rea()
try:
    report["open"] = brief(r.tool("open_binary", {"path": TARGET}))

    print("== callers of the compile core ==")
    c = brief(r.tool("procedure_callers", {"procedure": CORE}))
    report["callers"] = c
    print(json.dumps(c)[:1200])

    print("\n== pseudo code ==")
    p = r.tool("procedure_pseudo_code", {"procedure": CORE})
    report["pseudo"] = brief(p)
    body = text_of(p)
    print(body[:6000])

    print("\n== callees ==")
    d = brief(r.tool("procedure_callees", {"procedure": CORE}))
    report["callees"] = d
    print(json.dumps(d)[:1500])
finally:
    r.close()

with open(OUT, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=1)
print("\nwritten:", OUT)
