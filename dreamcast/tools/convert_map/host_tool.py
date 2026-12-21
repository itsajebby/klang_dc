"""The converter's small C host tools (phase BLD): built on first use from dreamcast/tools/host/, as materials_host is
(materials.host_build), into build/; a builder's payload carries them prebuilt (builder/make_payload.py's prebuild).
Every one is built without fused multiply-adds, so that each system computes the same doubles."""

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
FLAGS = ["-O2", "-ffp-contract=off"]
TOOLS = {"sky_render": ["dreamcast/tools/host/sky_render.c"], "vq_fit": ["dreamcast/tools/host/vq_fit.c"]}
# (shared libraries, loaded by ctypes)
LIBRARIES = {"aica_adpcm": ["dreamcast/tools/host/aica_adpcm.c"], "fp_rays": ["dreamcast/tools/host/fp_rays.c"]}


def path(name: str) -> Path:
    if name in LIBRARIES:
        return ROOT / "build" / (name + (".dll" if sys.platform == "win32" else ".so"))
    return ROOT / "build" / (name + (".exe" if sys.platform == "win32" else ""))


def built(name: str) -> Path:
    """the tool, built again where its source is newer (or this file is)"""
    target = path(name)
    files = LIBRARIES.get(name) or TOOLS[name]
    sources = [ROOT / s for s in files] + [Path(__file__)]
    if target.exists() and all(target.stat().st_mtime >= s.stat().st_mtime for s in sources if s.exists()):
        return target
    target.parent.mkdir(parents=True, exist_ok=True)
    shared = ["-shared"] + ([] if sys.platform == "win32" else ["-fPIC"]) if name in LIBRARIES else []
    # built under a name of its own, then renamed: two conversions building it at once (make_disc's --jobs) never load
    # a half-written file (the maintainer, 2026-12-12: ui.map's conversion failed so)
    temp = target.with_name(f"{target.stem}.{os.getpid()}.tmp{target.suffix}")
    subprocess.run(["cc", *FLAGS, *shared, *[str(ROOT / s) for s in files], "-o", str(temp), "-lm"], check=True)
    os.replace(temp, target)
    return target
