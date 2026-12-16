"""probe_image_search3.py -- extension precedence, one pair at a time.

A stem is placed next to the real PNG copy under another extension whose
contents are fake, so the result names the winner:

  ok                 -> .png is tried first
  that format's error -> the other extension is tried first

The error code identifies the loser, because each decoder has its own message
(5560 "File is no BMP-File", 5237 "File not a TIFF file", ...).
"""
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHIPPED = ROOT / "bin" / "hrun.exe"
IMAGES = Path(r"C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\examples\images")

HEAD = ('<?xml version="1.0" encoding="UTF-8"?>\n'
        '<hdevelop file_version="1.2" halcon_version="24.11.1.0">\n'
        '<procedure name="main">\n<interface/>\n<body>\n')
TAIL = '</body>\n<docu id="main">\n<parameters/>\n</docu>\n</procedure>\n</hdevelop>\n'

OTHER = ["jpg", "jpeg", "bmp", "tif", "tiff", "jp2", "pgm", "ppm", "pbm",
         "pcx", "gif", "ras", "xwd", "ima"]


def read(workdir: Path, stem: str) -> str:
    tmp = workdir / "_p.hdev"
    body = "<l>read_image (I, '%s')</l>" % stem
    tmp.write_text(HEAD + body + "\n" + TAIL, encoding="utf-8", newline="\n")
    env = dict(os.environ)
    env.pop("HALCONIMAGES", None)
    proc = subprocess.run([str(SHIPPED), "-d", str(tmp)], capture_output=True,
                          text=True, cwd=str(workdir), env=env)
    blob = (proc.stdout or "") + "\n" + (proc.stderr or "")
    tmp.unlink()
    if proc.returncode == 0:
        return "ok"
    for line in blob.splitlines():
        if "Error #" in line:
            head = line.split("Error #", 1)[1]
            code = ""
            for ch in head:
                if ch.isdigit():
                    code += ch
                else:
                    break
            return "#" + code
    return "?"


def main() -> int:
    base = Path(tempfile.mkdtemp(prefix="imgprec-"))
    real_png = IMAGES / "zeiss1.png"
    print("png vs other, winner reported (ok = png won)")
    for ext in OTHER:
        d = base / ext
        d.mkdir()
        shutil.copy(real_png, d / ("s.png"))
        (d / ("s." + ext)).write_bytes(b"not an image at all" * 4)
        print("  png vs %-5s -> %s" % (ext, read(d, "s")))

    print("\nno extension supplied at all, only one file present")
    for ext in OTHER:
        d = base / ("only_" + ext)
        d.mkdir()
        shutil.copy(real_png, d / ("t.png"))
        shutil.move(str(d / "t.png"), str(d / ("t." + ext)))
        print("  only .%-5s -> %s" % (ext, read(d, "t")))

    shutil.rmtree(base, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
