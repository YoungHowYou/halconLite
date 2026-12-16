"""probe_image_search4.py -- order inside the pre-png group, and directory vs extension priority.

1 the extensions that beat .png still need an order among themselves
2 with several directories on the path, is the first directory searched for
   every extension before the second one is looked at, or is each extension
   tried in every directory first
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

CODE_OF = {"jpg": "#5576", "jpeg": "#5576", "tif": "#5237", "tiff": "#5237",
           "jp2": "#6007", "bmp": "#5560", "pgm": "#5242", "pcx": "#5510",
           "gif": "#5520"}


def read(workdir: Path, stem: str, images_env: str | None) -> str:
    tmp = workdir / "_p.hdev"
    body = "<l>read_image (I, '%s')</l>" % stem
    tmp.write_text(HEAD + body + "\n" + TAIL, encoding="utf-8", newline="\n")
    env = dict(os.environ)
    env.pop("HALCONIMAGES", None)
    if images_env is not None:
        env["HALCONIMAGES"] = images_env
    proc = subprocess.run([str(SHIPPED), "-d", str(tmp)], capture_output=True,
                          text=True, cwd=str(workdir), env=env)
    blob = (proc.stdout or "") + "\n" + (proc.stderr or "")
    tmp.unlink()
    if proc.returncode == 0:
        return "ok"
    for line in blob.splitlines():
        if "Error #" in line:
            code = ""
            for ch in line.split("Error #", 1)[1]:
                if ch.isdigit():
                    code += ch
                else:
                    break
            return "#" + code
    return "?"


def main() -> int:
    base = Path(tempfile.mkdtemp(prefix="imgprec4-"))
    real_png = IMAGES / "zeiss1.png"
    pre = ["jpg", "jpeg", "tif", "tiff", "jp2"]

    print("== order inside the pre-png group ==")
    for i, a in enumerate(pre):
        for b in pre[i + 1:]:
            d = base / (a + "_" + b)
            d.mkdir()
            (d / ("s." + a)).write_bytes(b"junk" * 16)
            (d / ("s." + b)).write_bytes(b"junk" * 16)
            r = read(d, "s", None)
            winner = "?"
            for name in (a, b):
                if CODE_OF.get(name) == r:
                    winner = name
            if len(CODE_OF.get(a, "")) and CODE_OF.get(a) == CODE_OF.get(b):
                winner = "same code (%s), cannot tell" % r
            print("  %-5s vs %-5s -> %-6s winner=%s" % (a, b, r, winner))

    print("\n== directory priority vs extension priority ==")
    first = base / "dir1"
    second = base / "dir2"
    first.mkdir()
    second.mkdir()
    # dir1 holds a png, dir2 holds a jpg: if the first directory wins for every
    # extension, the png is read; if extensions are tried globally, the jpg wins
    shutil.copy(real_png, first / "s.png")
    (second / "s.jpg").write_bytes(b"junk" * 16)
    print("  dir1=s.png dir2=s.jpg        ->", read(base, "s", "%s;%s" % (first, second)))
    print("  dir1=s.png dir2=s.jpg (rev)  ->", read(base, "s", "%s;%s" % (second, first)))
    # and the same test with bmp, which loses to png inside one directory
    (second / "s.jpg").unlink()
    (second / "s.bmp").write_bytes(b"junk" * 16)
    print("  dir1=s.png dir2=s.bmp        ->", read(base, "s", "%s;%s" % (second, first)))

    shutil.rmtree(base, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
