"""probe_image_search2.py -- the extension list and the default directories."""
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

EXTS = ["png", "jpg", "jpeg", "bmp", "tif", "tiff", "jp2", "pbm", "pgm",
        "ppm", "pcx", "gif", "ras", "xwd", "ima", "csv"]


def run(script_body, workdir, env_extra):
    tmp = workdir / "_probe.hdev"
    lines = "\n".join("<l>%s</l>" % ln for ln in script_body.strip().splitlines())
    tmp.write_text(HEAD + lines + "\n" + TAIL, encoding="utf-8", newline="\n")
    env = dict(os.environ)
    env.pop("HALCONIMAGES", None)
    env.update(env_extra)
    proc = subprocess.run([str(SHIPPED), "-d", str(tmp)], capture_output=True,
                          text=True, cwd=str(workdir), env=env)
    blob = (proc.stdout or "") + "\n" + (proc.stderr or "")
    out = " ".join(l.strip() for l in blob.splitlines() if l.strip())
    tmp.unlink()
    return proc.returncode, out[:120]


def main() -> int:
    base = Path(tempfile.mkdtemp(prefix="imgprobe2-"))
    src = IMAGES / "zeiss1.png"
    print("workdir:", base)

    print("== which extensions are appended for a bare name ==")
    for ext in EXTS:
        d = base / ("one_" + ext)
        d.mkdir()
        shutil.copy(src, d / ("stem." + ext))
        rc, out = run("read_image (I, 'stem')", d, {})
        print("  only .%-5s -> rc=%-10d %s" % (ext, rc, "OK" if rc == 0 else out[:60]))

    print("\n== default search directories (no HALCONIMAGES) ==")
    d = base / "empty"
    d.mkdir()
    for name in ("zeiss1", "clip", "clips_0", "particle"):
        rc, out = run("read_image (I, '%s')" % name, d, {})
        print("  %-10s -> rc=%-10d %s" % (name, rc, "OK" if rc == 0 else "not found"))

    print("\n== get_system image_dir ==")
    for key in ("image_dir", "image_dir", "example_dir"):
        rc, out = run("get_system ('%s', V)" % key, d, {})
        print("  %-12s -> %s" % (key, out[:110] if rc else out[:110]))

    print("\n== two formats of the same stem ==")
    d = base / "two"
    d.mkdir()
    shutil.copy(src, d / "s.png")
    shutil.copy(src, d / "s.jpg")
    print("  png+jpg   ->", run("read_image (I, 's')", d, {}))
    d2 = base / "two_b"
    d2.mkdir()
    shutil.copy(src, d2 / "s.png")
    shutil.copy(src, d2 / "s.bmp")
    print("  png+bmp   ->", run("read_image (I, 's')", d2, {}))

    shutil.rmtree(base, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
