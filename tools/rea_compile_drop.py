"""rea_compile_drop.py -- find where hdevenginecpp drops a statement it cannot compile.

Black box already showed the drop is at compile time (a later statement that
reads the dropped statement's target is dropped too, and nothing is thrown), so
this looks for the mechanism: the exception builder, and the parse/instantiate
symbols that would sit around it.

Prints a compact summary; the raw evidence goes to %TEMP%/rea_drop.json.
"""
import json
import os
import sys

sys.path.insert(0, r"C:\Users\haoyu.yang\Desktop\source\halconLite\tools")
from rea_cli import Rea

TARGET = r"C:\Users\haoyu.yang\Desktop\source\halconLite\bin\hdevenginecpp.dll"
OUT = os.path.join(os.environ["TEMP"], "rea_drop.json")
report = {}

PATTERNS_STR = [
    "HALCON operator error",
    "LITE operator error",
    "not a procedure",
    "Unknown operator",
    "unknown operator",
    "could not be",
    "Internal operation in expression failed",
]
PATTERNS_PROC = ["Parse", "Compile", "Instantiate", "Statement"]


def brief(res):
    nr = (res or {}).get("normalized_result")
    if isinstance(nr, list):
        return nr[:12]
    return nr


r = Rea()
try:
    report["open"] = brief(r.tool("open_binary", {"path": TARGET}))

    print("== strings ==")
    for pat in PATTERNS_STR:
        hits = brief(r.tool("search_strings", {"pattern": pat, "mode": "literal"}))
        report["str:" + pat] = hits
        print("%-46s %s" % (pat, json.dumps(hits)[:300]))

    print("\n== procedures ==")
    for pat in PATTERNS_PROC:
        hits = brief(r.tool("search_procedures", {"pattern": pat, "mode": "literal"}))
        report["proc:" + pat] = hits
        n = len(hits) if isinstance(hits, list) else 0
        print("%-46s %d hits" % (pat, n))
        if isinstance(hits, list):
            for h in hits[:6]:
                print("    %s  %s" % (h.get("address"), h.get("value")))
finally:
    r.close()

with open(OUT, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=1)
print("\nwritten:", OUT)
