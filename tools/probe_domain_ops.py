"""probe_domain_ops.py -- pin down the domain / object-tuple operators.

Covers the batch that unblocks the most example scripts after read_image:

    get_domain(36)  reduce_domain(194)  select_obj(179)  decompose3(54)
    wait_seconds(107)  scale_image(43)  gen_circle(56)  gen_rectangle2(44)
    file_exists(43)  intersection(70)  difference(67)  union1(65)  union2(30)
    # complement(17) is NOT covered: its universe depends on global state

Every case is drawn from the shipped examples tree, so the run needs
HALCONROOT (same requirement as tools/probe_read_image.py).

    python tools/probe_domain_ops.py                       # write the baseline
    python tools/probe_domain_ops.py --check               # exit 1 on drift
    python tools/probe_domain_ops.py --compare <our-hrun>  # shipped vs ours
"""
from __future__ import annotations

import argparse
import io
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEST = ROOT / "baseline" / "domain_ops.txt"
HRUN = ROOT / "bin" / "hrun.exe"
WORK = ROOT / "build" / "winprobe"

HALCON_ROOT = Path(os.environ.get(
    "HALCONROOT", r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady"))
IMAGES = HALCON_ROOT / "examples" / "images"

HEAD = ('<?xml version="1.0" encoding="utf-8"?>\n'
        '<hdevelop file_version="1.2" halcon_version="24.11.3.0">\n'
        '<procedure name="main">\n<interface/>\n<body>\n')

GREY = (IMAGES / "clips" / "clips_0.png").as_posix()
COLOUR = (IMAGES / "brycecanyon1.png").as_posix()

LINES = [
    "read_image (Im, '%s')" % GREY,
    "gen_rectangle1 (Roi, 10, 10, 50, 60)",
    "reduce_domain (Im, Roi, ImRed)",
    "get_image_size (ImRed, W, H)",
    "get_grayval (ImRed, 20, 20, Din)",
    "get_domain (ImRed, Dom)",
    "area_center (Dom, DA, DR, DC)",
    "get_region_runs (Dom, DRow, DCb, DCe)",
    "gen_rectangle1 (A, 0, 0, 1, 1)",
    "gen_rectangle1 (B, 2, 2, 3, 3)",
    "concat_obj (A, B, Both)",
    "count_obj (Both, NBoth)",
    "select_obj (Both, Sel, 2)",
    "area_center (Sel, SelA, SR, SC)",
    "read_image (Col, '%s')" % COLOUR,
    "decompose3 (Col, Ch1, Ch2, Ch3)",
    "get_grayval (Ch1, 0, 0, V1)",
    "get_grayval (Ch2, 0, 0, V2)",
    "get_grayval (Ch3, 0, 0, V3)",
    "count_channels (Ch1, NC1)",
    "get_image_size (Ch1, CW, CH)",
    "wait_seconds (0.01)",
    "after := 1",
    # generated shapes and point operations
    "scale_image (Im, Sc, 2.0, 10)",
    "get_grayval (Sc, 0, 0, S0)",
    "get_grayval (Sc, 5, 7, S1)",
    "get_grayval (Sc, 79, 829, S2)",
    "scale_image (Im, Sc2, 0.5, 0)",
    "get_grayval (Sc2, 0, 0, S3)",
    "scale_image (Im, Sc3, 1.0, 2.7)",
    "get_grayval (Sc3, 0, 0, S4)",
    "get_image_type (Sc, ScT)",
    "gen_circle (Circ, 10, 10, 3.5)",
    "area_center (Circ, CA, CR, CC)",
    "get_region_runs (Circ, CRow, CCb, CCe)",
    "gen_rectangle2 (Rect, 20, 20, 0, 5, 3)",
    "area_center (Rect, RA, RR, RC)",
    "get_region_runs (Rect, RRow, RCb, RCe)",
    "file_exists ('%s', Exists)" % GREY,
    "file_exists ('/nope/x.png', NotExists)",
    # pixel type conversion: rounding is half away from zero and clamping is to
    # the destination range, both measured with tools/probe_cvttype.py
    "convert_image_type (Im, CvtI4, 'int4')",
    "get_image_type (CvtI4, CvtI4T)",
    "get_grayval (CvtI4, [0,5,20,30], [0,7,20,30], CvtI4V)",
    "convert_image_type (Im, CvtReal, 'real')",
    "get_image_type (CvtReal, CvtRealT)",
    "get_grayval (CvtReal, [0,5,20,30], [0,7,20,30], CvtRealV)",
    "convert_image_type (Im, CvtInt1, 'int1')",
    "get_grayval (CvtInt1, [0,5,20,30], [0,7,20,30], CvtInt1V)",
    "convert_image_type (Im, CvtU2, 'uint2')",
    "get_grayval (CvtU2, [0,5,20,30], [0,7,20,30], CvtU2V)",
    "get_image_size (CvtI4, CvtW, CvtH)",
    # region set algebra
    "gen_rectangle1 (SetA, 0, 0, 5, 5)",
    "gen_rectangle1 (SetB, 3, 3, 8, 8)",
    "intersection (SetA, SetB, SetI)",
    "area_center (SetI, InA, InR, InC)",
    "get_region_runs (SetI, InRows, InCb, InCe)",
    "difference (SetA, SetB, SetD)",
    "area_center (SetD, DfA, DfR, DfC)",
    "get_region_runs (SetD, DfRows, DfCb, DfCe)",
    "gen_rectangle1 (SetC1, 0, 0, 1, 1)",
    "gen_rectangle1 (SetC2, 10, 10, 11, 11)",
    "concat_obj (SetC1, SetC2, seBoth)",
    "union1 (seBoth, SetU)",
    "area_center (SetU, UnA, UnR, UnC)",
    "get_region_runs (SetU, UnRows, UnCb, UnCe)",
    "gen_rectangle1 (SetE1, 1, 1, 2, 2)",
    "union2 (SetA, SetE1, SetU2)",
    "area_center (SetU2, U2A, U2R, U2C)",
    # morphology: structuring element geometry
    "gen_rectangle1 (MoP, 5, 5, 5, 5)",
    "dilation_circle (MoP, MoD2, 2.0)",
    "area_center (MoD2, MoA2, MoR2, MoC2)",
    "get_region_runs (MoD2, MoRows2, MoCb2, MoCe2)",
    "gen_rectangle1 (MoB, 3, 3, 4, 4)",
    "gen_rectangle1 (MoBox, 10, 10, 40, 60)",
    "dilation_circle (MoB, MoD1, 1.0)",
    "area_center (MoD1, MoA1, MoR1, MoC1)",
    "get_region_runs (MoD1, MoRows1, MoCb1, MoCe1)",
    "dilation_circle (MoB, MoD3, 3.0)",
    "area_center (MoD3, MoA3, MoR3, MoC3)",
    # the two disc families: floor(2R) even is off-centre, odd is centred
    "dilation_circle (MoB, MoD15, 1.5)",
    "get_region_runs (MoD15, MoRows15, MoCb15, MoCe15)",
    "dilation_circle (MoB, MoD25, 2.5)",
    "get_region_runs (MoD25, MoRows25, MoCb25, MoCe25)",
    "erosion_circle (MoBox, MoEc, 2.0)",
    "area_center (MoEc, MoEcA, MoEcR, MoEcC)",
    "get_region_runs (MoEc, MoEcRows, MoEcCb, MoEcCe)",
    # rectangle elements, odd and even
    "dilation_rectangle1 (MoB, MoDr2, 2, 2)",
    "get_region_runs (MoDr2, MoDr2Rows, MoDr2Cb, MoDr2Ce)",
    "erosion_rectangle1 (MoBox, MoEr13, 1, 3)",
    "get_region_runs (MoEr13, MoEr13Rows, MoEr13Cb, MoEr13Ce)",
    "opening_rectangle1 (MoBox, MoOr3, 3, 3)",
    "area_center (MoOr3, MoOr3A, MoOr3R, MoOr3C)",
    "closing_rectangle1 (MoBox, MoCr3, 3, 3)",
    "area_center (MoCr3, MoCr3A, MoCr3R, MoCr3C)",
    "opening_circle (MoBox, MoOc, 2.0)",
    "area_center (MoOc, MoOcA, MoOcR, MoOcC)",
    "closing_circle (MoBox, MoCc, 2.0)",
    "area_center (MoCc, MoCcA, MoCcR, MoCcC)",
    # object elements, implicit and explicit reference point
    "gen_rectangle1 (MoSe, 1, 1, 2, 2)",
    "dilation1 (MoB, MoSe, MoD1o, 1)",
    "get_region_runs (MoD1o, MoD1oRows, MoD1oCb, MoD1oCe)",
    "erosion1 (MoBox, MoSe, MoE1o, 1)",
    "area_center (MoE1o, MoE1oA, MoE1oR, MoE1oC)",
    "dilation2 (MoB, MoSe, MoD2o, 1, 1, 1)",
    "area_center (MoD2o, MoD2oA, MoD2oR, MoD2oC)",
    "erosion2 (MoBox, MoSe, MoE2o, 0, 0, 2)",
    "area_center (MoE2o, MoE2oA, MoE2oR, MoE2oC)",
    "opening (MoBox, MoSe, MoOp)",
    "area_center (MoOp, MoOpA, MoOpR, MoOpC)",
    "closing (MoBox, MoSe, MoCl)",
    "area_center (MoCl, MoClA, MoClR, MoClC)",
    # asymmetric element: the reference point is round(centroid), not the
    # bounding box centre, and only such an element tells the two apart
    "gen_region_runs (MoAsym, [0,0,1], [0,1,0], [0,1,0])",
    "dilation1 (MoB, MoAsym, MoDa, 1)",
    "get_region_runs (MoDa, MoDaRows, MoDaCb, MoDaCe)",
    "erosion1 (MoBox, MoAsym, MoEa, 1)",
    "area_center (MoEa, MoEaA, MoEaR, MoEaC)",
    "dilation2 (MoB, MoAsym, MoD2a, 5, 5, 1)",
    "area_center (MoD2a, MoD2aA, MoD2aR, MoD2aC)",
    "gen_region_runs (MoDiag, [0,1,2], [0,1,2], [0,1,2])",
    "dilation1 (MoB, MoDiag, MoDd, 1)",
    "get_region_runs (MoDd, MoDdRows, MoDdCb, MoDdCe)",
]


def run(exe: Path = HRUN, cwd: Path | None = None) -> str:
    WORK.mkdir(parents=True, exist_ok=True)
    path = WORK / "domain_ops.hdev"
    body = "".join("<l>%s</l>\n" % ln for ln in LINES)
    io.open(path, "w", encoding="utf-8", newline="\n").write(
        HEAD + body + "\n</body>\n</procedure>\n</hdevelop>")
    proc = subprocess.run([str(exe), "-d", str(path)], capture_output=True,
                          text=True, cwd=None if cwd is None else str(cwd))
    return proc.stdout or ""


def fields(text: str) -> dict[str, str]:
    out: dict[str, str] = {}
    for line in text.splitlines():
        m = re.match(r"^(\w+)\s*:\s*(.*)$", line)
        if m:
            out[m.group(1)] = m.group(2).strip()
    return out


def compare(exe: Path) -> int:
    shipped = fields(run())
    ours = fields(run(exe, exe.parent))
    bad = 0
    for key in shipped:
        if shipped[key] != ours.get(key):
            bad += 1
            print("DIFF  %-8s shipped %-20s ours %s"
                  % (key, shipped[key], ours.get(key, "<missing>")))
    if bad:
        print("compared %d variables, differing %d" % (len(shipped), bad),
              file=sys.stderr)
        return 1
    print("[ok]   domain / object-tuple operators match the shipped runtime "
          "(%d variables)" % len(shipped))
    return 0


def build() -> str:
    f = fields(run())
    out = [
        "# get_domain / reduce_domain / select_obj / decompose3 / wait_seconds.",
        "#",
        "# Generated by tools/probe_domain_ops.py -- do not edit.",
        "# source: %s" % IMAGES,
        "# reduce_domain keeps the pixels and replaces the domain; select_obj is",
        "# 1 based and answers the retained component; decompose3 answers three",
        "# one channel images. verify with --compare.",
        "#",
        "# name\tvalue",
    ]
    for key in ("W", "H", "Din", "DA", "DR", "DC", "DRow", "DCb", "DCe",
                "NBoth", "SA", "SR", "SC", "V1", "V2", "V3", "NC1", "CW", "CH",
                "after",
                "S0", "S1", "S2", "S3", "S4", "ScT",
                "CA", "CR", "CC", "CRow", "CCb", "CCe",
                "RA", "RR", "RC", "RRow", "RCb", "RCe",
                "Exists", "NotExists",
                "InA", "InR", "InC", "InRows", "InCb", "InCe",
                "DfA", "DfR", "DfC", "DfRows", "DfCb", "DfCe",
                "UnA", "UnR", "UnC", "UnRows", "UnCb", "UnCe",
                "U2A", "U2R", "U2C"):
        out.append("%s\t%s" % (key, f.get(key, "<missing>")))
    return "\n".join(out) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--compare", metavar="HRUN", default=None)
    args = ap.parse_args()
    if not IMAGES.is_dir():
        print("shipped example images not found at %s" % IMAGES, file=sys.stderr)
        return 2
    if args.compare:
        return compare(Path(args.compare).resolve())
    text = build()
    if args.check:
        old = io.open(DEST, encoding="utf-8").read()
        if old != text:
            print("%s is out of date" % DEST, file=sys.stderr)
            return 1
        print("[ok]   domain operator reference values are unchanged")
        return 0
    io.open(DEST, "w", encoding="utf-8", newline="\n").write(text)
    print("wrote %s" % DEST)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
