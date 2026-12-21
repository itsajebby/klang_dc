#!/usr/bin/env python3
"""KLANG! on a Windows or Linux PC, set up once (phase KPW; run from the kit's folder on the PC):

    python pc_setup.py --mkdcdisc PATH_TO_MKDCDISC [--check-only]

The kit carries everything of KLANG! that is the same on every system (the window, the converter's Python, the carried
results, the visibility bakes, the Dreamcast program: the Mac app's own payload) and the C sources of the few programs that
must be built for the system. This builds them here with the converter's own flags (no fused multiply-adds, so every system
computes the same floats), puts mkdcdisc beside them, and records what it did. Needs Python 3.13 or later (the first-person
atlases use math.fma) with tkinter, a C compiler (gcc: MSYS2's MinGW-w64 on Windows, build-essential in WSL), and mkdcdisc
built from source (PC-TEST.md has the steps). Nothing is downloaded or sent: it only compiles and copies."""

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

KIT = Path(__file__).resolve().parent
PAYLOAD = KIT / "payload"
TREE = PAYLOAD / "tree"
WINDOWS = sys.platform == "win32"
EXE = ".exe" if WINDOWS else ""
LIBRARY = ".dll" if WINDOWS else ".so"
CC = os.environ.get("CC") or ("gcc" if WINDOWS else "cc")
FP = ["-ffp-contract=off"]
SHARED = ["-shared"] + ([] if WINDOWS else ["-fPIC"])


def say(text: str) -> None:
    print(f"pc_setup: {text}", flush=True)


def run(command: list, **kw) -> None:
    say(" ".join(str(c) for c in command))
    subprocess.run([str(c) for c in command], check=True, **kw)


def fail(text: str) -> None:
    sys.exit(f"pc_setup: {text}")


def checks(mkdcdisc: Path) -> None:
    if sys.version_info < (3, 13):
        fail(f"Python 3.13 or later is needed (this is {sys.version.split()[0]}): the first-person atlases use math.fma")
    try:
        import tkinter  # noqa: F401
    except ImportError:     # (the window needs it, the command line does not)
        say("WARNING: tkinter is missing, so the window will not open (on Windows tick 'tcl/tk and IDLE' in the Python installer; in "
            "WSL: sudo apt install python3.13-tk); the command line works without it")
    try:
        version = subprocess.run([CC, "--version"], capture_output=True, text=True, check=True).stdout.splitlines()[0]
    except (OSError, subprocess.CalledProcessError):
        fail(f"no C compiler: '{CC}' did not run (Windows: put MSYS2's mingw64/bin on PATH; WSL: sudo apt install build-essential)")
    say(f"python {sys.version.split()[0]}, {version}")
    if not mkdcdisc or not mkdcdisc.is_file():
        fail("--mkdcdisc must name the built mkdcdisc program (PC-TEST.md has the steps to build it)")
    if b"klang-px-fixed-1" not in mkdcdisc.read_bytes():
        fail("this mkdcdisc lacks mkdcdisc-px.patch (it fixes the Rock Ridge modes, owner and serials, so the disc is the same bytes on every system): "
             "build it from commit 2b98b0d with 'git apply dreamcast/tools/builder/mkdcdisc-px.patch'")
    try:
        subprocess.run([str(mkdcdisc), "--help"], capture_output=True, check=True)
    except (OSError, subprocess.CalledProcessError) as problem:
        fail(f"{mkdcdisc} does not run: {problem}")


def build_tools() -> None:
    build = TREE / "build"
    build.mkdir(parents=True, exist_ok=True)
    include = TREE / "dreamcast/include"
    host = TREE / "dreamcast/tools/host"
    run([CC, "-O1", *FP, f"-I{include}", host / "materials_host.c", "-o", build / f"materials_host{EXE}"])
    shim = [f"-I{PAYLOAD / 'src/posix_shim'}"] if WINDOWS else []
    run([CC, "-O2", *FP, *shim, TREE / "dreamcast/tools/builder/hv_region.c", "-o", build / f"hv_region{EXE}", "-lm"])
    for name, suffix in (("sky_render", EXE), ("vq_fit", EXE)):
        run([CC, "-O2", *FP, host / f"{name}.c", "-o", build / f"{name}{suffix}", "-lm"])
    for name in ("aica_adpcm", "fp_rays"):
        run([CC, "-O2", *FP, *SHARED, host / f"{name}.c", "-o", build / f"{name}{LIBRARY}", "-lm"])
    if WINDOWS:     # (the converter asks for the bare name too)
        shutil.copy2(build / "materials_host.exe", build / "materials_host")
        shutil.copy2(build / "hv_region.exe", build / "hv_region")
    # (fp_unseen's library: the converter's own source and flags, built into the folder the builder carries it in)
    script = ("import sys, json; sys.path.insert(0, sys.argv[1]); from convert_map import fp_unseen as f;"
              "name, text = f.source_text(); sys.stdout.write(json.dumps([name, text, f.FLAGS]))")
    name, source, flags = json.loads(subprocess.run([sys.executable, "-c", script, str(TREE / "dreamcast/tools")], check=True,
                                                    capture_output=True, text=True).stdout)
    native = PAYLOAD / "native/halo_fp_unseen"
    shutil.rmtree(native, ignore_errors=True)
    native.mkdir(parents=True)
    (native / f"{name}.c").write_text(source)
    run([CC, *flags, *SHARED, "-o", native / f"{name}.so", native / f"{name}.c", "-lm"])
    (native / f"{name}.c").unlink()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--mkdcdisc", type=Path, help="the built mkdcdisc (mkdcdisc.exe on Windows)")
    parser.add_argument("--check-only", action="store_true", help="only check Python, tkinter, the compiler and mkdcdisc")
    options = parser.parse_args()
    checks(options.mkdcdisc.resolve() if options.mkdcdisc else None)
    if options.check_only:
        say("checks passed")
        return 0
    build_tools()
    (PAYLOAD / "bin").mkdir(exist_ok=True)
    shutil.copy2(options.mkdcdisc, PAYLOAD / f"bin/mkdcdisc{EXE}")
    if not WINDOWS:
        os.chmod(PAYLOAD / "bin/mkdcdisc", 0o755)
    # (the recipe's list of prebuilt files, for this system)
    recipe_path = PAYLOAD / "recipe.json"
    recipe = json.loads(recipe_path.read_text())
    recipe["prebuilt"] = ["build/materials_host", "build/hv_region", f"build/sky_render{EXE}", f"build/vq_fit{EXE}",
                          f"build/aica_adpcm{LIBRARY}", f"build/fp_rays{LIBRARY}", "build/dreamcast/tag_schema.json"] + (
                              ["build/materials_host.exe", "build/hv_region.exe"] if WINDOWS else [])
    recipe_path.write_text(json.dumps(recipe, indent=1) + "\n")
    (KIT / "pc_setup.done").write_text(json.dumps({"system": sys.platform, "python": sys.version.split()[0], "cc": CC}) + "\n")
    say("done: run klang.cmd (Windows) or ./klang.sh (Linux), or: python tools/builder/gui_tk.py")
    return 0


if __name__ == "__main__":
    sys.exit(main())
