"""Reverse the HDevEngine expression evaluator: how a dictionary read fails.

Answers three questions the implementation currently infers from black-box
error text:
  1. does the engine end the run with 21012 when an operator fails inside an
     expression, and where is that code
  2. does a statement level operator call instead swallow the failure
  3. is a multi key dictionary read one get_dict_tuple per key
"""
import json
import os
import sys

sys.path.insert(0, r"C:\Users\haoyu.yang\Desktop\source\halconLite\tools")
from rea_cli import Rea

TARGET = r"C:\Users\haoyu.yang\Desktop\source\halconLite\bin\hdevenginecpp.dll"
OUT = os.path.join(os.environ["TEMP"], "rea_hdevengine.json")
report = {}


def keep(key, value):
    nr = (value or {}).get("normalized_result")
    report[key] = nr if nr is not None else value
    print("== %s ==" % key)
    print(json.dumps(report[key], indent=1)[:2500])


r = Rea()
try:
    keep("open", r.tool("open_binary", {"path": TARGET}))

    for pat in ("HALCON operator error", "LITE operator error", "Extended error", "dictionary"):
        res = r.tool("search_strings", {"pattern": pat, "mode": "literal"})
        keep("str:" + pat, res)

    for pat in ("dict", "Dict"):
        res = r.tool("search_procedures", {"pattern": pat, "mode": "literal"})
        keep("proc:" + pat, res)
finally:
    r.close()

with open(OUT, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=1)
print("written:", OUT)
