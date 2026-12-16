"""rea_drop_mech.py -- decompile the function that reports an unknown operator.

The black box showed the drop is at compile time.  hdevenginecpp.dll carries
"Unknown operator or procedure" (0x1813bc500) and a
HDevProgram::CompileUsedProcedures pass, so this decompiles whoever references
that string to see whether the caller aborts or carries on.
"""
import json
import os
import sys

sys.path.insert(0, r"C:\Users\haoyu.yang\Desktop\source\halconLite\tools")
from rea_cli import Rea

TARGET = r"C:\Users\haoyu.yang\Desktop\source\halconLite\bin\hdevenginecpp.dll"
OUT = os.path.join(os.environ["TEMP"], "rea_drop_mech.json")
STR_ADDR = "0x1813bc500"          # "Unknown operator or procedure"
COMPILE_ADDR = "0x180049400"      # HDevEngineCpp::HDevProgram::CompileUsedProcedures
report = {}


def brief(res):
    return (res or {}).get("normalized_result")


def pseudo_text(res):
    nr = brief(res)
    if isinstance(nr, dict):
        for key in ("pseudo_code", "code", "text", "decompilation"):
            if isinstance(nr.get(key), str):
                return nr[key]
        return json.dumps(nr)[:4000]
    return str(nr)[:4000]


r = Rea()
try:
    report["open"] = brief(r.tool("open_binary", {"path": TARGET}))

    print("== xrefs to 'Unknown operator or procedure' ==")
    x = brief(r.tool("xrefs", {"address": STR_ADDR}))
    report["xrefs"] = x
    print(json.dumps(x)[:2000])

    print("\n== CompileUsedProcedures pseudo code ==")
    p = r.tool("procedure_pseudo_code", {"procedure": COMPILE_ADDR})
    report["compile_pseudo"] = brief(p)
    text = pseudo_text(p)
    print(text[:4000])
finally:
    r.close()

with open(OUT, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=1)
print("\nwritten:", OUT)
