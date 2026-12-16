"""Compare the exports of a built binary against a baseline snapshot.

Usage
-----
    python tools/compare_exports.py <binary> <baseline.txt> [-v]

Exit code 0 means the symbol sets are identical. Any added or missing symbol
exits with 1 so the check can gate a build.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pe_reader import PE  # noqa: E402


def read_baseline(path: Path) -> set:
    symbols = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        symbols.add(line)
    return symbols


def main(argv: list) -> int:
    if len(argv) < 3:
        print(__doc__)
        return 2

    binary = Path(argv[1])
    baseline_path = Path(argv[2])
    verbose = "-v" in argv

    actual = set(PE(str(binary)).exports())
    expected = read_baseline(baseline_path)

    missing = sorted(expected - actual)
    extra = sorted(actual - expected)
    matched = len(expected & actual)

    print(f"binary   : {binary}")
    print(f"baseline : {baseline_path}")
    print(f"expected : {len(expected)}")
    print(f"actual   : {len(actual)}")
    print(f"matched  : {matched}")
    print(f"missing  : {len(missing)}")
    print(f"extra    : {len(extra)}")

    if verbose or len(missing) <= 20:
        for name in missing:
            print(f"  - {name}")
    if verbose or len(extra) <= 20:
        for name in extra:
            print(f"  + {name}")

    if not missing and not extra:
        print("RESULT   : OK (identical symbol sets)")
        return 0

    print("RESULT   : MISMATCH")
    return 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
