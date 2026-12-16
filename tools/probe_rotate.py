"""Compare rotate_image between the shipped bin/hrun.exe and a build.

The 6x5 ramp image holds 10*row + col, so every pixel is distinct and a wrong
sample shows up immediately.  Both engines run the same generated .hdev and the
tuples they dump with -d are compared name by name.
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HDR = '''<?xml version="1.0" encoding="utf-8"?>
<hdevelop file_version="1.2" halcon_version="24.11.3.0">
<procedure name="main">
<interface/>
<body>
%s
</body>
</procedure>
</hdevelop>
'''
BASE = """<l>gen_image_const (Image, 'byte', 6, 5)</l>
<l>Rows := []</l>
<l>Cols := []</l>
<l>Vals := []</l>
<l>for r := 0 to 4 by 1</l>
<l>    for c := 0 to 5 by 1</l>
<l>        Rows := [Rows, r]</l>
<l>        Cols := [Cols, c]</l>
<l>        Vals := [Vals, 10 * r + c]</l>
<l>    endfor</l>
<l>endfor</l>
<l>set_grayval (Image, Rows, Cols, Vals)</l>
<l>DR := [0,0,0,0,0,1,1,1,1,1,2,2,2,2,2,3,3,3,3,3,4,4,4,4,4]</l>
<l>DC := [0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0,1,2,3,4]</l>
"""
ANGLES = ["0", "90", "180", "270", "360", "-90", "450", "30", "45", "13.7",
          "-30", "120", "200"]
INTERPS = ["constant", "nearest_neighbor", "bilinear"]


def build_script():
    lines = []
    names = []
    for ai, ang in enumerate(ANGLES):
        for ii, interp in enumerate(INTERPS):
            tag = "A%d_%d" % (ai, ii)
            lines.append("<l>rotate_image (Image, %s, %s, '%s')</l>" % (tag, ang, interp))
            names.append(tag)
    for tag in names:
        lines.append("<l>get_image_size (%s, %sW, %sH)</l>" % (tag, tag, tag))
        lines.append("<l>get_grayval (%s, DR, DC, %sV)</l>" % (tag, tag))
        lines.append("<l>get_domain (%s, %sD)</l>" % (tag, tag))
        lines.append("<l>area_center (%sD, %sDA, %sDB, %sDC)</l>" % (tag, tag, tag, tag))
    return HDR % (BASE + "\n".join(lines))


def run(exe, path):
    env = dict(os.environ)
    env["HALCONEXTENSIONS"] = ""
    proc = subprocess.run([str(exe), "-d", str(path)], capture_output=True,
                          text=True, env=env)
    text = (proc.stdout or "") + (proc.stderr or "")
    err = re.search(r"Error #(\d+)", text)
    if err:
        print("%s failed with #%s" % (exe, err.group(1)))
        return None
    return dict(re.findall(r"^(\w+)\s+: (.*)$", text, re.M))


def main(argv):
    engine = Path(argv[1]) if len(argv) > 1 else \
        ROOT / "build" / "vs2019-x64" / "out" / "bin" / "Release" / "hrun.exe"
    tmp = Path(tempfile.gettempdir()) / "hdev_rotate_all.hdev"
    tmp.write_text(build_script(), encoding="utf-8")
    shipped = run(ROOT / "bin" / "hrun.exe", tmp)
    ours = run(engine, tmp)
    if shipped is None or ours is None:
        return 2
    skip = {"Rows", "Cols", "Vals", "DR", "DC"}
    bad = 0
    total = 0
    for key in sorted(set(shipped) | set(ours)):
        if key in skip:
            continue
        total += 1
        if shipped.get(key) != ours.get(key):
            bad += 1
            print("DIFF %-8s shipped %s" % (key, shipped.get(key)))
            print("         ours    %s" % ours.get(key))
    print("compared %d variables, differing %d" % (total, bad))
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
