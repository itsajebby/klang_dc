#!/usr/bin/env python3
"""The kit KLANG! 0.1 is tested with on a Windows or Linux PC (phase KPW), made on the Mac from its own payload:

    make_pc_kit.py --system windows|linux [--payload build/builder-payload] [--out DIR] [--expected DIR/halo-dc-maps]

Everything that is the same on every system goes in as it is (the window and the converter's Python, the fonts, hv.bin, the carried
results, the Dreamcast program, the tag schema); the Mac's own binaries (the host tools, fp_unseen's library, mkdcdisc) do
not, their C sources do, and pc_setup.py builds them on the PC. No game data: expected-maps.txt holds the hashes of the converted
maps the Mac made from the same Xbox image (so the PC can say whether it made the same bytes). Also zips the kit."""

import argparse
import json
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
ROOT = TOOLS.parents[1]
BUILDER_PY = ["gui_tk.py", "xiso.py", "hv_pack.py", "gdtex.py", "klang_update.py", "ed25519.py", "update.json", "release_key.txt"]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--payload", type=Path, default=ROOT / "build/builder-payload")
    parser.add_argument("--system", choices=["windows", "linux"], required=True)
    parser.add_argument("--out", type=Path, default=None, help="default: build/klang-release/RELEASE/SYSTEM")
    parser.add_argument("--expected", type=Path, help="the Mac's halo-dc-maps folder (its manifest.json): the map hashes to check against")
    options = parser.parse_args()
    payload = options.payload.resolve()
    recipe = json.loads((payload / "recipe.json").read_text())
    release = recipe.get("release", "dev")
    out = (options.out or ROOT / "build/klang-release" / release / options.system).resolve()
    kit = out / f"KLANG-{release}-{options.system}"
    shutil.rmtree(out, ignore_errors=True)
    (kit / "tools/builder").mkdir(parents=True)
    ignore = shutil.ignore_patterns("__pycache__", "*.pyc", ".DS_Store")
    shutil.copy2(TOOLS / "build_disc.py", kit / "tools/build_disc.py")
    for name in BUILDER_PY:
        shutil.copy2(HERE / name, kit / "tools/builder" / name)
    shutil.copytree(HERE / "fonts", kit / "tools/builder/fonts", ignore=ignore)
    # (the payload: the data and the Python and the C sources; not the Mac's binaries: tree/build/* but the tag schema, bin/, lib/, native/)
    for name in ("recipe.json", "hv.bin", "results.json.bz2"):
        shutil.copy2(payload / name, kit / "payload" / name) if (kit / "payload").is_dir() else (
            (kit / "payload").mkdir(), shutil.copy2(payload / name, kit / "payload" / name))
    shutil.copytree(payload / "program", kit / "payload/program")
    shutil.copytree(payload / "tree", kit / "payload/tree", ignore=shutil.ignore_patterns("__pycache__", "*.pyc", ".DS_Store", "build"))
    (kit / "payload/tree/build/dreamcast").mkdir(parents=True)
    shutil.copy2(payload / "tree/build/dreamcast/tag_schema.json", kit / "payload/tree/build/dreamcast/tag_schema.json")
    (kit / "payload/src").mkdir()
    # (hv_region.c includes ../host/hv_prove.c: it sits in the tree where that path is)
    shutil.copy2(HERE / "hv_region.c", kit / "payload/tree/dreamcast/tools/builder/hv_region.c")
    shutil.copytree(HERE / "posix_shim", kit / "payload/src/posix_shim", ignore=ignore)
    for name in ("pc_setup.py", "pc_check_maps.py"):
        shutil.copy2(HERE / name, kit / name)
    if options.system == "windows":
        (kit / "klang.cmd").write_text('@echo off\r\npy -3 "%~dp0tools\\builder\\gui_tk.py" %*\r\n', newline="")
    else:
        (kit / "klang.sh").write_text('#!/bin/sh\nfor p in python3.14 python3.13 python3; do command -v $p >/dev/null 2>&1 && exec $p "$(dirname "$0")/tools/builder/gui_tk.py" "$@"; done\n')
        (kit / "klang.sh").chmod(0o755)
    expected = options.expected
    if expected:
        manifest = json.loads((expected / "manifest.json").read_text())
        lines = [f"{digest}  {name}" for entry in manifest.values() for name, digest in sorted(entry["files"].items())]
        (kit / "expected-maps.txt").write_text("\n".join(sorted(lines, key=lambda l: l.split()[1])) + "\n")
    leftovers = [p for p in kit.rglob("*") if p.suffix in (".map", ".dcm", ".so", ".dll", ".dylib", ".exe") or p.name in ("mkdcdisc",)]
    if leftovers:
        sys.exit(f"make_pc_kit: the kit holds game data or a Mac binary: {leftovers[:3]}")
    shutil.make_archive(str(out / kit.name), "zip", out, kit.name)
    size = sum(p.stat().st_size for p in kit.rglob("*") if p.is_file())
    print(f"make_pc_kit: {kit} ({size / 1e6:.1f} MB), {kit.name}.zip beside it; release {release}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
