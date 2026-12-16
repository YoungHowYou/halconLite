"""Reverse T_get_dict_tuple in halconc.dll.

Confirms what the operator itself does with a multi element key and which error
code a missing key produces, which the engine turns into 21012 in expressions.
"""
import json
import os
import sys

sys.path.insert(0, r"C:\Users\haoyu.yang\Desktop\source\halconLite\tools")
from rea_cli import Rea

TARGET = r"C:\Users\haoyu.yang\Desktop\source\halconLite\bin\halconc.dll"
OUT = os.path.join(os.environ["TEMP"], "rea_getdicttuple.json")
report = {}

r = Rea()
try:
    report["open"] = r.tool("open_binary", {"path": TARGET})
    found = r.tool("search_procedures",
                   {"pattern": "get_dict_tuple", "mode": "literal"})
    report["find"] = found
    print("find:", json.dumps((found or {}).get("normalized_result"))[:600])

    hits = []
    nr = (found or {}).get("normalized_result") or []
    if isinstance(nr, list):
        hits = nr
    elif isinstance(nr, dict):
        for key in ("items", "matches", "procedures"):
            if isinstance(nr.get(key), list):
                hits = nr[key]
    addr = "0x1800b3d40"
    for h in hits:
        a = h.get("address")
        if a and not str(a).startswith("EXTERNAL") and "get_dict_tuple" in str(h.get("value", "")):
            addr = a
            break
    print("addr:", addr)
    report["addr"] = addr

    if addr:
        report["xrefs"] = r.tool("xrefs", {"address": addr})
        report["pseudo"] = r.tool("procedure_pseudo_code", {"procedure": addr})
        pc = (report["pseudo"] or {}).get("normalized_result")
        text = pc.get("pseudo_code") if isinstance(pc, dict) else None
        if text is None and isinstance(pc, dict):
            text = pc.get("code") or pc.get("text")
        print("=== pseudo ===")
        print((text or json.dumps(pc))[:6000])
finally:
    r.close()

with open(OUT, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=1)
print("written:", OUT)
