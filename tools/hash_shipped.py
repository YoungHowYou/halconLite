"""Record and verify the integrity of the shipped bin/ tree.

Every number in baseline/ and docs/ was derived from the files in bin/.
If that tree is ever replaced or overwritten, the reverse-engineering data
silently becomes wrong. This tool makes such a change impossible to miss.

    python tools/hash_shipped.py            # write baseline/shipped-integrity.sha256
    python tools/hash_shipped.py --verify   # re-check, exit 1 on any difference
"""

from __future__ import annotations

import argparse
import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "bin"
MANIFEST = ROOT / "baseline" / "shipped-integrity.sha256"

# Files larger than this are hashed in chunks; kept for clarity only.
CHUNK = 1 << 20


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while True:
            block = fh.read(CHUNK)
            if not block:
                break
            h.update(block)
    return h.hexdigest()


def scan() -> dict:
    result = {}
    for path in sorted(BIN.rglob("*")):
        if path.is_file():
            result[path.relative_to(ROOT).as_posix()] = digest(path)
    return result


def main(argv: list) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--verify", action="store_true")
    args = ap.parse_args(argv[1:])

    current = scan()
    print(f"scanned {len(current)} files under bin/")

    if not args.verify:
        MANIFEST.parent.mkdir(parents=True, exist_ok=True)
        lines = [
            "# sha256 of the shipped bin/ tree -- ground truth for reverse engineering",
            "# regenerate only when the shipped HALCON release itself changes",
            "",
        ]
        lines += [f"{value}  {name}" for name, value in current.items()]
        MANIFEST.write_text("\n".join(lines) + "\n", encoding="utf-8")
        print(f"wrote {MANIFEST}")
        return 0

    if not MANIFEST.exists():
        print(f"error: {MANIFEST} not found, run without --verify first")
        return 2

    recorded = {}
    for line in MANIFEST.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        value, name = line.split("  ", 1)
        recorded[name] = value

    added = sorted(set(current) - set(recorded))
    removed = sorted(set(recorded) - set(current))
    changed = sorted(n for n in set(current) & set(recorded) if current[n] != recorded[n])

    if not (added or removed or changed):
        print("RESULT   : OK (shipped bin/ is unmodified)")
        return 0

    print(f"added   : {len(added)}")
    for name in added[:20]:
        print(f"  + {name}")
    print(f"removed : {len(removed)}")
    for name in removed[:20]:
        print(f"  - {name}")
    print(f"changed : {len(changed)}")
    for name in changed[:20]:
        print(f"  ~ {name}")
    print("RESULT   : MODIFIED (baseline data is no longer trustworthy)")
    return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
