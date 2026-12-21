#!/usr/bin/env python3
"""Are this PC's map files the same bytes as the Mac's? (phase KPW)

    python pc_check_maps.py PATH/halo-dc-maps        # the folder KLANG! leaves beside the disc, in SAVE TO

Compares the SHA-256 of each map file there with expected-maps.txt (the Mac's, from the same Xbox image). Prints
'28 of 28 identical' or names the files that differ. Nothing is changed or sent."""

import hashlib
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder, kit = Path(sys.argv[1]), Path(__file__).resolve().parent
    expected = dict(line.split()[::-1] for line in (kit / "expected-maps.txt").read_text().splitlines() if line.strip())
    bad, missing = [], []
    for name, want in sorted(expected.items()):
        path = folder / name
        if not path.is_file():
            missing.append(name)
        elif hashlib.sha256(path.read_bytes()).hexdigest() != want:
            bad.append(name)
    same = len(expected) - len(bad) - len(missing)
    print(f"{same} of {len(expected)} identical" + (f"; DIFFERENT: {', '.join(bad)}" if bad else "") +
          (f"; MISSING: {', '.join(missing)}" if missing else ""))
    return 0 if same == len(expected) else 1


if __name__ == "__main__":
    sys.exit(main())
