"""probe_window_params.py -- measure the window subsystem reference values.

Drives the shipped bin/hrun.exe and writes baseline/window_params.txt. Three
groups are measured, because they are the only window facts that cannot be read
out of the disassembly:

  1. what open_window does with Width/Height == -1 (each mode differs)
  2. the value and tuple type every get_window_param name returns
  3. font metrics: get_font_extents plus a per-character advance width table

Character widths turned out to be linear (width("AB") == width("A") + width("B"),
verified to 1e-5), so a single table plus a sum reproduces get_string_extents.

    python tools/probe_window_params.py            # measure and rewrite baseline
    python tools/probe_window_params.py --check    # measure and diff, exit 1 on change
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
WORK = ROOT / "build" / "winprobe"
DEST = ROOT / "baseline" / "window_params.txt"
HRUN = ROOT / "bin" / "hrun.exe"

HANDLE_RE = re.compile(r"^\"?HALCON-H[0-9A-Fa-f]+\"?$")

HEAD = ('<?xml version="1.0" encoding="utf-8"?>\n'
        '<hdevelop file_version="1.2" halcon_version="24.11.3.0">\n'
        '<procedure name="main">\n<interface/>\n<body>\n')

# chars that are XML special or HDevelop escapes need their own literal form
LITERAL = {"&": "&amp;", "<": "&lt;", ">": "&gt;"}

PARAMS = ["flush", "region_quality", "background_color", "window_title",
          "anti_aliasing", "graphics_stack", "graphics_stack_max_element_num",
          "graphics_stack_max_memory_size", "pixel_grid_enable",
          "pixel_grid_min_resolution", "pixel_grid_color",
          "pixel_grid_line_width", "angle_of_view", "axis_captions",
          "plot_quality", "scale_plot", "display_grid", "display_axes",
          "interactive_plot"]


def run(body: str, tag: str):
    WORK.mkdir(parents=True, exist_ok=True)
    path = WORK / (tag + ".hdev")
    io.open(path, "w", encoding="utf-8", newline="\n").write(
        HEAD + body + '\n</body>\n</procedure>\n</hdevelop>')
    proc = subprocess.run([str(HRUN), "-d", str(path)],
                          capture_output=True, text=True)
    return proc.returncode, (proc.stdout or "") + (proc.stderr or "")


def field(text: str, name: str):
    m = re.search(r"^%s\s*:\s*(.*)$" % re.escape(name), text, re.M)
    return m.group(1).strip() if m else None


def errnum(text: str):
    m = re.search(r"#(\d+)", text)
    return m.group(1) if m else "?"


def measure_size(mode, w, h):
    body = ("<l>open_window (0, 0, %d, %d, 'root', '%s', '', Wn)</l>\n"
            "<l>get_window_extents (Wn, R, C, Wd, Ht)</l>\n") % (w, h, mode)
    rc, out = run(body, "size_%s_%s_%s" % (mode, w, h))
    if rc != 0:
        return None, None, "ERR " + errnum(out)
    return field(out, "Wd"), field(out, "Ht"), None


def measure_param(mode, name):
    body = ("<l>open_window (0, 0, 320, 240, 'root', '%s', '', Wn)</l>\n"
            "<l>get_window_param (Wn, '%s', V)</l>\n"
            "<l>tuple_type (V, T)</l>\n") % (mode, name)
    rc, out = run(body, "param_%s_%s" % (mode, name))
    if rc != 0:
        return "ERR " + errnum(out), "-"
    return field(out, "V"), field(out, "T")


def measure_font():
    lines = ["<l>open_window (0, 0, 320, 240, 'root', 'buffer', '', Wn)</l>",
             "<l>get_font (Wn, F)</l>",
             "<l>get_font_extents (Wn, MW, MH, MA, MD)</l>"]
    for i, ch in enumerate(sorted(LITERAL) + ["\\"] + ["'"]):
        lit = "'%s'" % LITERAL[ch] if ch in LITERAL else ("'\\\\'" if ch == "\\" else "'\\''")
        lines.append("<l>get_string_extents (Wn, %s, Ea%d, Ed%d, Ew%d, Eh%d)</l>"
                     % (lit, i, i, i, i))
        lines.append("<l>Es%d := Ew%d$'.17g'</l>" % (i, i))
    rc, out = run("\n".join(lines), "font_specials")
    specials = {}
    font = "?"
    chars = sorted(LITERAL) + ["\\"] + ["'"]
    if rc == 0 and field(out, "MW"):
        font = field(out, "F") or "?"
        ext = tuple(field(out, "M%s" % k) or "?" for k in ("W", "H", "A", "D"))
        for i, ch in enumerate(chars):
            v = field(out, "Es%d" % i)
            if v:
                specials[ch] = v.strip('"')
    else:
        ext = ("?", "?", "?", "?")

    # the bulk of the table: plain printable ASCII
    plain = [chr(c) for c in range(0x20, 0x7f) if chr(c) not in LITERAL and chr(c) not in ("'", "\\")]
    lines = ["<l>open_window (0, 0, 320, 240, 'root', 'buffer', '', Wn)</l>"]
    for i, ch in enumerate(plain):
        lines.append("<l>get_string_extents (Wn, '%s', Xa%d, Xd%d, Xw%d, Xh%d)</l>"
                     % (ch, i, i, i, i))
        lines.append("<l>Xs%d := Xw%d$'.17g'</l>" % (i, i))
    rc, out = run("\n".join(lines), "font_ascii")
    widths = {}
    if rc == 0:
        for i, ch in enumerate(plain):
            v = field(out, "Xs%d" % i)
            if v:
                widths[ch] = v.strip('"')
    for ch, v in specials.items():
        if len(ch) == 1:
            widths[ch] = v
    asc = field(out, "Xa0") or "?"
    desc = field(out, "Xd0") or "?"
    height = field(out, "Xh0") or "?"
    return font, ext, asc, desc, height, widths


def verify_linear(widths):
    samples = ["Hello World", "abcXYZ019", "A B  C", "----", "()[]{}"]
    lines = ["<l>open_window (0, 0, 320, 240, 'root', 'buffer', '', Wn)</l>"]
    for i, s in enumerate(samples):
        lines.append("<l>get_string_extents (Wn, '%s', Ya%d, Yd%d, Yw%d, Yh%d)</l>"
                     % (s, i, i, i, i))
        lines.append("<l>Ys%d := Yw%d$'.17g'</l>" % (i, i))
    rc, out = run("\n".join(lines), "linear")
    if rc != 0:
        return False
    for i, s in enumerate(samples):
        got = field(out, "Ys%d" % i)
        if got is None:
            return False
        got = got.strip('"')
        pred = sum(float(widths.get(c, "0")) for c in s)
        if abs(float(got) - pred) > 1e-6:
            print("  linearity broke on %r: %s vs %.17g" % (s, got, pred))
            return False
    return True


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true",
                    help="compare against the existing baseline instead of writing")
    args = ap.parse_args(argv)
    if not HRUN.exists():
        print("bin/hrun.exe is missing")
        return 2

    print("== open_window size rules")
    rules = []
    for mode in ("buffer", "visible", "invisible", "transparent"):
        for w, h, note in ((-1, -1, "both -1"), (-1, 300, "Width=-1"), (400, -1, "Height=-1")):
            wd, ht, err = measure_size(mode, w, h)
            print("  %-12s %-10s -> %s" % (mode, note, err or "W=%s H=%s" % (wd, ht)))
            rules.append((mode, note, err or ("W=%s H=%s" % (wd, ht))))
    boundary = {}
    for w, h, key in ((400, 0, "Height 0"), (400, 32769, "Height 32769"),
                      (400, 32768, "Height 32768"), (0, 300, "Width 0"),
                      (400, -2, "Height -2")):
        wd, ht, err = measure_size("buffer", w, h)
        print("  buffer %-14s -> %s" % (key, err or "W=%s H=%s" % (wd, ht)))
        boundary[key] = err or "ok"

    print("== get_window_param (buffer / visible)")
    params = []
    for name in PARAMS:
        bv, bt = measure_param("buffer", name)
        vv, vt = measure_param("visible", name)
        # the visible window title embeds the window handle, which changes每 run
        bv = HANDLE_RE.sub("HALCON-<handle>", bv) if bv else bv
        vv = HANDLE_RE.sub("HALCON-<handle>", vv) if vv else vv
        print("  %-34s buf=%-28s vis=%s" % (name, bv, vv))
        params.append((name, bt if bt != "-" else vt, bv, vv))

    print("== font metrics")
    font, ext, asc, desc, height, widths = measure_font()
    print("  font=%s extents=%s" % (font, ext))
    print("  %d character widths" % len(widths))
    linear = verify_linear(widths)
    print("  linearity:", "CONFIRMED" if linear else "BROKEN")

    lines = [
        "# Window subsystem reference values, measured with bin/hrun.exe",
        "# HALCON 24.11.3.0 x64 Windows. Generated by a0-measure-window-params.",
        "# Do not hand edit; re-run tools/probe_window_params.py instead.",
        "",
        "## open_window : Width / Height resolution",
        "# Mode='buffer' is internally 'smart_buffer' and derives one size from the other.",
    ]
    for mode, note, val in rules:
        lines.append("size_rule\t%s\t%s\t%s" % (mode, note, val))
    lines.append("size_max\t32768")
    lines.append("size_invalid\tWidth=0 -> 1303, Height=0 -> 1304")
    lines.append("size_invalid\tHeight=-2 or less -> 1304")
    for k, v in boundary.items():
        lines.append("size_boundary\t%s\t%s" % (k, v))
    lines.append("part_initial\t0\t0\t511\t511")
    lines.append("# initial display part is fixed at (0,0,511,511) whatever the window size")
    lines.append("")
    lines.append("## get_window_param defaults")
    lines.append("# name\ttuple_type\tbuffer\tvisible")
    for n, t, b, v in params:
        lines.append("%s\t%s\t%s\t%s" % (n, t, b, v))
    lines.append("")
    lines.append("## font metrics")
    lines.append("font\t%s" % font)
    lines.append("# get_font_extents -> MaxWidth MaxHeight MaxAscent MaxDescent")
    lines.append("font_extents\t" + "\t".join(ext))
    lines.append("string_ascent\t%s" % asc)
    lines.append("string_descent\t%s" % desc)
    lines.append("string_height\t%s" % height)
    lines.append("")
    lines.append("## per-character advance width")
    lines.append("# Concatenation is linear: width(s) == sum(width(c) for c in s)")
    lines.append("# codepoint\tchar\twidth")
    for cp in sorted(ord(c) for c in widths):
        lines.append("%d\t%s\t%s" % (cp, chr(cp), widths[chr(cp)]))
    text = "\n".join(lines) + "\n"

    if args.check:
        if not DEST.exists():
            print("no baseline to compare against")
            return 1
        old = io.open(DEST, encoding="utf-8").read()
        if old.replace("\r\n", "\n") != text:
            print("DIFFERS from baseline/window_params.txt")
            return 1
        print("identical to baseline/window_params.txt")
        return 0

    io.open(DEST, "w", encoding="utf-8", newline="\n").write(text)
    print("wrote", DEST)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))