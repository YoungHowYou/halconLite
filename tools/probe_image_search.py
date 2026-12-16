"""probe_image_search.py -- how does the shipped read_image resolve a bare name?

The example corpus calls read_image with names like 'zeiss1', no directory and
no extension, and 519 of the 921 scripts die on that.  This probe measures the
resolution rules on the shipped engine instead of guessing them:

  1 what is tried for a name with no extension, and in which order
  2 which environment variables take part (HALCONIMAGES, HALCONROOT)
  3 is the search flat or recursive
  4 what happens when the name exists in more than one place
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


def run(script_body: str, workdir: Path, env_extra: dict) -> tuple[int, str]:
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
    return proc.returncode, out[:150]


def main() -> int:
    base = Path(tempfile.mkdtemp(prefix="imgprobe-"))
    shutil.copy(IMAGES / "zeiss1.png", base / "only_here.png")
    sub = base / "sub"
    sub.mkdir()
    shutil.copy(IMAGES / "zeiss1.png", sub / "nested.png")
    # same stem in two formats, to learn the extension order
    shutil.copy(IMAGES / "zeiss1.png", base / "both.png")
    shutil.copy(IMAGES / "zeiss1.png", base / "both.jpg")
    print("workdir:", base)

    print("\n-- name already resolvable from the corpus --")
    print("zeiss1, no HALCONIMAGES          :", run("read_image (I, 'zeiss1')", base, {}))
    print("zeiss1, HALCONIMAGES=examples/images:",
          run("read_image (I, 'zeiss1')", base,
              {"HALCONIMAGES": str(IMAGES)}))

    print("\n-- a name only present in the working directory --")
    print("only_here (no ext)               :", run("read_image (I, 'only_here')", base, {}))
    print("only_here.png                    :", run("read_image (I, 'only_here.png')", base, {}))
    print("nested (only in sub/)            :", run("read_image (I, 'nested')", base, {}))
    print("nested via HALCONIMAGES=sub      :",
          run("read_image (I, 'nested')", base, {"HALCONIMAGES": str(sub)}))

    print("\n-- extension order --")
    print("both (png and jpg present)       :", run("read_image (I, 'both')", base, {}))

    print("\n-- HALCONIMAGES holding several directories --")
    two = str(sub) + ";" + str(base)
    print("nested with 'sub;base'           :",
          run("read_image (I, 'nested')", base, {"HALCONIMAGES": two}))

    print("\n-- a wrong explicit extension --")
    print("only_here.jpg                    :", run("read_image (I, 'only_here.jpg')", base, {}))

    shutil.rmtree(base, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
