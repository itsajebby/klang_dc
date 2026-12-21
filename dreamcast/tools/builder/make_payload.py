#!/usr/bin/env python3
"""The builder's payload (phase BLD): everything build_disc.py carries, made from this checkout and a release build.

    make_payload.py [--build-dir build/dreamcast-one] [--out build/builder-payload]

Run after `play_build.py --release` (its program, build options and network.txt). The payload:

  recipe.json        the playtest disc's recipe (play_build.disc_recipe(): the maps, TRIM_ARGS, CONVERT_ARGS), the build
                     directory's kind (disc_mode, tag cache size), the disc's root files (network.txt), the known
                     release's map hashes (from this checkout's maps/: the Xbox disc's own), the prebuilt files
  tree/              the converter's tree as make_disc.sh runs it: dreamcast/tools/convert_map/ and the scripts and
                     sources it reads (convert_cache.py's engine_files), the host tools prebuilt where the converter
                     would compile them (build/materials_host, sky_render, vq_fit, fp_unseen's library), build/hv_region,
                     build/dreamcast/tag_schema.json
  native/            fp_unseen.py's library, as it compiles it into the temporary folder
  program/           halo-stripped.elf (the one program, release cut), build_options.txt
  bin/, lib/         mkdcdisc and the libraries it loads

No Halo data: the converter's tree carries no map, sky bake or visibility bake: the skies are drawn from the player's
maps (sky_soft.py), the first-person atlases baked from them (builder/fp_pack.py), the visibility bakes' results carried
keyed to their geometry (hv.bin).
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
ROOT = TOOLS.parents[1]
sys.path.insert(0, str(TOOLS))

# the converter's tree beside convert_map/ (convert_cache.engine_files, and what the converter imports from tools/)
TOOL_FILES = ["unpack_map.py", "relink_map.py", "nv2a_combiners.py", "image_diff.py", "convert_cache.py",
              # (the first-person atlases' scene, builder/fp_pack.py: fpr2_scene.py and what it imports)
              "fpr2_scene.py", "fp_pictures.py", "fpr_scene.py",
              # (the skies, drawn from the player's maps: sky_soft.py, its carried ring ribbons, sky_bake.py's PNG writer)
              "sky_soft.py", "sky_soft_rings.json", "sky_bake.py"]
# (the builder's own, run in the tree: the first-person atlases from the player's map)
BUILDER_FILES = ["fp_bake.py", "fp_pack.py"]
# (the material compiler's host build includes dc_materials.h's own includes: the whole include folder, our headers)
SOURCE_FILES = ["dreamcast/src/dc_material_passes.c"]
WINDOWS = sys.platform == "win32"
EXE = ".exe" if WINDOWS else ""
# (the host tools' compiler: MinGW-w64's gcc on Windows (MSYS2 UCRT64), the system's cc elsewhere; CC overrides)
CC = os.environ.get("CC") or ("gcc" if WINDOWS else "cc")
# (materials_host's flags, the converter's own (materials.host_build): no fused multiply-adds, which clang makes by
# default on arm64 and gcc where the target has them, so every system computes the same floats)
FP = ["-ffp-contract=off"]
# (the converter checks the bare name, Windows runs the .exe: both there)
LIBRARY = ".dll" if WINDOWS else ".so"
PREBUILT = ["build/materials_host", "build/hv_region", f"build/sky_render{EXE}", f"build/vq_fit{EXE}",
            f"build/aica_adpcm{LIBRARY}", f"build/fp_rays{LIBRARY}",
            "build/dreamcast/tag_schema.json"] + (["build/materials_host.exe", "build/hv_region.exe"] if WINDOWS else [])
MACOS_TARGET = "11.0"


def convert_cache_module():
    sys.path.insert(0, str(TOOLS))
    import convert_cache
    return convert_cache


def git(*words) -> str:
    return subprocess.run(["git", "-C", str(ROOT), *words], capture_output=True, text=True).stdout.strip()


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 22), b""):
            digest.update(block)
    return digest.hexdigest()


def copy_tree(out: Path) -> None:
    tree = out / "tree"
    shutil.rmtree(tree, ignore_errors=True)
    ignore = shutil.ignore_patterns("__pycache__", "*.pyc")
    shutil.copytree(TOOLS / "convert_map", tree / "dreamcast/tools/convert_map", ignore=ignore)
    for name in TOOL_FILES:
        shutil.copy2(TOOLS / name, tree / "dreamcast/tools" / name)
    (tree / "dreamcast/tools/builder").mkdir(parents=True)
    for name in BUILDER_FILES:
        shutil.copy2(TOOLS / "builder" / name, tree / "dreamcast/tools/builder" / name)
    shutil.copytree(TOOLS / "builder/fp", tree / "dreamcast/tools/builder/fp")
    # (phase DCA's menu art, ours: ui.map's --dc-menu-art reads it from the tree's dreamcast/assets/menu_art; BD288)
    shutil.copytree(ROOT / "dreamcast/assets/menu_art", tree / "dreamcast/assets/menu_art", ignore=ignore)
    # (the first-person atlases are baked from the player's own map: none is carried)
    for atlas in (tree / "dreamcast/tools/convert_map/fp_redesign").glob("*.png"):
        atlas.unlink()
    (tree / "dreamcast/tools/host").mkdir(parents=True)
    for source in sorted((TOOLS / "host").glob("*.c")):
        shutil.copy2(source, tree / "dreamcast/tools/host" / source.name)
    shutil.copytree(ROOT / "dreamcast/include", tree / "dreamcast/include", ignore=ignore)
    for relative in SOURCE_FILES:
        (tree / relative).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / relative, tree / relative)
    schema = tree / "game/port/linux/game"
    schema.mkdir(parents=True)
    for source in sorted((ROOT / "game/port/linux/game").glob("tag_schema*")):
        shutil.copy2(source, schema / source.name)


def prebuild(out: Path, tag_schema: Path = None) -> None:
    """the host tools the converter would compile (materials_host, fp_unseen's library) and the builder's own (hv_region),
    built here for this system with CC and FP; the schema made with the Dreamcast toolchain, or the one given (a system
    without the toolchain takes the Mac's: it is data). No hv_prove: the builder asks only its version (hv_pack.keyed),
    and it does not build on Windows"""
    tree = out / "tree"
    build = tree / "build"
    build.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, MACOSX_DEPLOYMENT_TARGET=MACOS_TARGET) if sys.platform == "darwin" else dict(os.environ)
    host = build / f"materials_host{EXE}"
    subprocess.run([CC, "-O1", *FP, f"-I{tree / 'dreamcast/include'}", str(tree / "dreamcast/tools/host/materials_host.c"),
                    "-o", str(host)], check=True, env=env)
    region = build / f"hv_region{EXE}"
    shim = [f"-I{TOOLS / 'builder/posix_shim'}"] if WINDOWS else []
    subprocess.run([CC, "-O2", "-ffp-contract=off", *shim, str(TOOLS / "builder/hv_region.c"), "-o", str(region), "-lm"],
                   check=True, env=env, stderr=subprocess.DEVNULL)
    # (the skies' renderer, the VQ fit and the ADPCM library, convert_map/host_tool.py's, with its flags)
    for name, sources, shared, suffix in (("sky_render", ["host/sky_render.c"], [], EXE), ("vq_fit", ["host/vq_fit.c"], [], EXE),
                                          ("aica_adpcm", ["host/aica_adpcm.c"],
                                           ["-shared"] + ([] if WINDOWS else ["-fPIC"]), LIBRARY),
                                          ("fp_rays", ["host/fp_rays.c"], ["-shared"] + ([] if WINDOWS else ["-fPIC"]),
                                           LIBRARY)):
        subprocess.run([CC, "-O2", *FP, *shared, *[str(tree / "dreamcast/tools" / s) for s in sources], "-o",
                        str(build / f"{name}{suffix}"), "-lm"], check=True, env=env)
    if WINDOWS:
        shutil.copy2(host, build / "materials_host")
        shutil.copy2(region, build / "hv_region")
    (build / "dreamcast").mkdir(parents=True, exist_ok=True)
    if tag_schema:
        shutil.copy2(tag_schema, build / "dreamcast/tag_schema.json")
    else:
        setup = f"source {Path.home()}/toolchains/dc/kos/environ.sh"
        command = (f'{setup} && "{sys.executable}" -c "import sys; sys.path.insert(0, \'dreamcast/tools\'); '
                   f'from convert_map import tag_schema; tag_schema.load()"')
        subprocess.run(["bash", "-c", command], check=True, cwd=ROOT)
        shutil.copy2(ROOT / "build/dreamcast/tag_schema.json", build / "dreamcast/tag_schema.json")
    # (fp_unseen.library(): <temporary folder>/halo_fp_unseen/<its name>.so, loaded by ctypes from its full path (a Windows
    # DLL under that name loads too); built here from the converter's own source and flags, fp_unseen.source_text)
    script = ("import sys, json; sys.path.insert(0, sys.argv[1]); from convert_map import fp_unseen as f;"
              "name, text = f.source_text(); sys.stdout.write(json.dumps([name, text, f.FLAGS]))")
    name, source, flags = json.loads(subprocess.run([sys.executable, "-c", script, str(tree / "dreamcast/tools")],
                                                    check=True, capture_output=True, text=True).stdout)
    native = out / "native/halo_fp_unseen"
    shutil.rmtree(native, ignore_errors=True)
    native.mkdir(parents=True)
    (native / f"{name}.c").write_text(source)
    subprocess.run([CC, *flags, "-shared", *([] if WINDOWS else ["-fPIC"]), "-o", str(native / f"{name}.so"),
                    str(native / f"{name}.c"), "-lm"], check=True, env=env)
    (native / f"{name}.c").unlink()


def mkdcdisc(out: Path) -> None:
    """mkdcdisc and the non-system libraries it loads, their names rewritten to the payload's lib/ (macOS)"""
    source = Path(os.environ.get("MKDCDISC") or Path.home() / "toolchains/src/mkdcdisc/builddir/mkdcdisc")
    binary = out / f"bin/mkdcdisc{EXE}"
    (out / "bin").mkdir(parents=True, exist_ok=True)
    if b"klang-px-fixed-1" not in source.read_bytes():
        sys.exit(f"make_payload: {source} lacks mkdcdisc-px.patch (the Rock Ridge modes, owner and serials, for a disc that is the same bytes on every "
                 "system): git apply dreamcast/tools/builder/mkdcdisc-px.patch in the mkdcdisc source at 2b98b0d, rebuild")
    shutil.copy2(source.with_suffix(EXE) if WINDOWS and not source.suffix else source, binary)
    if sys.platform != "darwin":
        libraries_beside(binary, out)
        return
    lib = out / "lib"
    lib.mkdir(exist_ok=True)
    queue, seen = [binary], set()
    while queue:
        item = queue.pop()
        listing = subprocess.run(["otool", "-L", str(item)], capture_output=True, text=True, check=True).stdout.splitlines()[1:]
        for line in listing:
            path = line.strip().split(" (")[0]
            if path.startswith(("/usr/lib", "/System", "@")):
                continue
            name = Path(path).name
            if item.parent == lib and name == item.name:
                subprocess.run(["install_name_tool", "-id", f"@loader_path/{name}", str(item)], check=True)
                continue
            if name not in seen:
                seen.add(name)
                shutil.copy2(path, lib / name)
                os.chmod(lib / name, 0o755)
                queue.append(lib / name)
            where = "@executable_path/../lib" if item == binary else "@loader_path"
            subprocess.run(["install_name_tool", "-change", path, f"{where}/{name}", str(item)], check=True)
    for item in [binary] + sorted(lib.iterdir()):
        subprocess.run(["codesign", "--force", "-s", "-", str(item)], check=True, capture_output=True)


def libraries_beside(binary: Path, out: Path) -> None:
    """(Linux, Windows) the non-system libraries mkdcdisc loads, from ldd: Linux's into lib/ with the binary's rpath
    $ORIGIN/../lib (patchelf), Windows's (MSYS2's DLLs) beside the .exe, where Windows looks first. A static build needs
    none"""
    listing = subprocess.run(["ldd", str(binary)], capture_output=True, text=True).stdout.splitlines()
    found = [line.split("=>")[1].split("(")[0].strip() for line in listing if "=>" in line and "/" in line.split("=>")[1]]
    if WINDOWS:
        wanted = [p for p in found if "/windows/" not in p.lower().replace("\\", "/")]
        for path in wanted:
            shutil.copy2(subprocess.run(["cygpath", "-w", path], capture_output=True, text=True).stdout.strip() or path,
                         binary.parent / Path(path).name)
        return
    system = ("libc.so", "libm.so", "libpthread.so", "libdl.so", "librt.so", "ld-linux", "libgcc_s.so", "libstdc++.so")
    wanted = [p for p in found if not Path(p).name.startswith(system)]
    if not wanted:
        return
    if not shutil.which("patchelf"):
        sys.exit(f"make_payload: mkdcdisc loads {', '.join(Path(p).name for p in wanted)}: build it static, or install "
                 "patchelf so the payload carries them")
    (out / "lib").mkdir(exist_ok=True)
    for path in wanted:
        shutil.copy2(path, out / "lib" / Path(path).name)
    subprocess.run(["patchelf", "--set-rpath", "$ORIGIN/../lib", str(binary)], check=True)


def recipe(out: Path, build_dir: Path, title: str) -> dict:
    import play_build
    maps, trim, convert = play_build.disc_recipe()
    names = [Path(m).stem for m in maps]
    known = {}
    for name in names:
        path = ROOT / "maps" / f"{name}.map"
        known[f"{name}.map"] = {"size": path.stat().st_size, "sha256": sha256(path)}
    read = lambda name: (build_dir / name).read_text().strip() if (build_dir / name).is_file() else ""
    capacity = (ROOT / "dreamcast/include/halo_port_capacity.h").read_text()
    import re
    size = read("tag_cache_size") or re.search(r"#define HALO_PORT_TAG_CACHE_SIZE (0x[0-9A-Fa-f]+)", capacity).group(1)
    network_txt = ROOT / "build/play-extra" / build_dir.name / "network.txt"
    if not network_txt.is_file():
        sys.exit(f"make_payload: {network_txt} is missing: run play_build.py --release --build-dir {build_dir} first")
    weights_file = Path(__file__).with_name("weights.json")
    weights = json.loads(weights_file.read_text()) if weights_file.is_file() else {}
    weights = {name: float(weights.get(name, known[f"{name}.map"]["size"] / 1e6 * 60)) for name in names}
    data = {"maps": names, "trim_args": trim, "convert_args": convert,
            # (BD288: ui.map's own words, MF's, LUI's and DCA's, as convert_cache's recipe holds them)
            "convert_args_per_map": dict(convert_cache_module().RECIPE_MAP_ARGS),
            "tag_cache_size": size, "script_nodes": int(os.environ.get("TRIM_SCRIPT_NODES") or 256), "strip": "1",
            "disc_mode": read("disc_mode"), "network": (build_dir / "network").is_file(),
            "extra_files": {"network.txt": network_txt.read_text()}, "title": title,
            "known_release": {"title": "Halo: Combat Evolved", "region": "the Xbox disc, NTSC-U", "maps": known},
            "prebuilt": PREBUILT, "weights": weights,
            "commit": git("rev-parse", "HEAD"), "dirty": bool(git("status", "--porcelain", "--untracked-files=no")),
            "made": time.strftime("%Y-%m-%d %H:%M")}
    data["payload_id"] = hashlib.sha256(json.dumps(data, sort_keys=True).encode()).hexdigest()[:16]
    return data


def hv_results(out: Path, build_dir: Path, data: dict) -> None:
    """the visibility bakes' results the recipe's maps read (the maintainer's pick, 2026-12-02): builder/hv_pack.py, from the
    release build's trimmed maps and the main checkout's bake cache, checked by the HVIS plug-in against the restored
    entries (byte for byte)"""
    sys.path.insert(0, str(TOOLS / "builder"))
    import hv_pack
    main = Path(git("rev-parse", "--path-format=absolute", "--git-common-dir")).parent
    report = hv_pack.pack(build_dir, main / "build/hv-bake-cache", data, out / "hv.bin", out / "tree/build/hv_region")
    result = hv_pack.check(out / "hv.bin", build_dir, data, out / "tree/build/hv_region", report)
    if not all(r["same"] for r in result.values()):
        sys.exit("make_payload: the carried visibility bakes do not give the release's HVIS sections")
    print(f"make_payload: hv.bin {(out / 'hv.bin').stat().st_size:,} bytes, {len(result)} maps checked", flush=True)


def fp_atlases(out: Path, build_dir: Path) -> dict:
    """the first-person atlases by recipe (the maintainer's pick, 2026-12-02; builder/fp_pack.py): every recipe baked from the
    release build's unpacked map and proved byte for byte against convert_map/fp_redesign's atlas with the committed
    corrections; the tree carries builder/fp (recipes, designs, corrections), no atlas; the recipe's "fp": the map the
    scenes come from and each atlas's seconds"""
    recipes = json.loads((TOOLS / "builder/fp/recipes.json").read_text())
    scene_map = recipes["scene_map"]
    with tempfile.TemporaryDirectory() as tmp:
        report = Path(tmp) / "report.json"
        result = subprocess.run([sys.executable, str(TOOLS / "builder/fp_pack.py"), "check", "--map",
                                 str(build_dir / "maps" / f"{scene_map}.map"), "--report", str(report),
                                 "--jobs", os.environ.get("FP_JOBS", "5")])
        if result.returncode:
            sys.exit("make_payload: the first-person recipes do not give the committed atlases (fp_pack.py check)")
        seconds = {name: r["seconds"] for name, r in json.loads(report.read_text()).items()}
    size = sum(p.stat().st_size for p in (TOOLS / "builder/fp").iterdir() if p.suffix in (".json", ".bz2"))
    print(f"make_payload: builder/fp {size:,} bytes, {len(seconds)} atlases proved", flush=True)
    return {"scene_map": scene_map, "weights": seconds}


SKY_SOURCE = {"sky\\mp clear afternoon\\mp clear afternoon": "bloodgulch", "sky\\sky_sidewinder\\sky_sidewinder": "sidewinder"}


def sky_maps(build_dir: Path, names: list) -> dict:
    """{each baked sky model: the recipe's maps that hold it}: the builder draws each sky once, from the first of them
    the player's image has (sky_soft.py)"""
    from convert_map.xbox_map import XboxMap
    import sky_soft
    out = {}
    for name in names:
        for model in sky_soft.sky_model_names(XboxMap(build_dir / "maps" / f"{name}.map")):
            out.setdefault(model, []).append(name)
    # (a sky's bake shows its map's sky tag's fog colour below the horizon, and the maps that share a sky model share one
    # bake (sky_panorama.py keys it by the model): the one drawn from the map today's bakes were made from comes first,
    # so every disc, ours and the builder's, has the same skies. SKY_SOURCE names them)
    for model, holders in out.items():
        first = SKY_SOURCE.get(model)
        if first in holders:
            holders.remove(first)
            holders.insert(0, first)
    return out


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--build-dir", default="build/dreamcast-one", help="the release build (play_build.py --release)")
    parser.add_argument("--out", default="build/builder-payload")
    parser.add_argument("--title", default="Halo: Combat Evolved (Multiplayer Beta 0.1)", help="the name of the builder's discs (IP.BIN's software name)")
    parser.add_argument("--tag-schema", metavar="JSON", help="a tag_schema.json made on the Mac (a system without the "
                                                                "Dreamcast toolchain: Windows, Linux)")
    parser.add_argument("--program", metavar="ELF", help="DEVELOPMENT: another program than the build directory's (a "
                                                         "functional test before the release build exists)")
    options = parser.parse_args()
    build_dir = (ROOT / options.build_dir).resolve()
    out = (ROOT / options.out).resolve()
    program = Path(options.program).resolve() if options.program else build_dir / "halo-stripped.elf"
    options_text = (build_dir / "build_options.txt").read_text() if (build_dir / "build_options.txt").is_file() else ""
    if options.program:
        options_text = f"(development: the program is {program}, not a release build)\n"
    elif not program.is_file() or "--release-cut" not in options_text or "--one-program" not in options_text:
        sys.exit(f"make_payload: {build_dir} is not a release build of the one program (play_build.py --release)")
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    copy_tree(out)
    prebuild(out, Path(options.tag_schema) if options.tag_schema else None)
    mkdcdisc(out)
    (out / "program").mkdir()
    shutil.copy2(program, out / "program/halo-stripped.elf")
    (out / "program/build_options.txt").write_text(options_text)
    data = recipe(out, build_dir, options.title)
    (out / "recipe.json").write_text(json.dumps(data, indent=1) + "\n")
    hv_results(out, build_dir, data)
    data["fp"] = fp_atlases(out, build_dir)
    data["sky_maps"] = sky_maps(build_dir, data["maps"])
    # (hv_prove's version for the bake keys: the builder runs no hv_prove, hv_pack.keyed)
    sys.path.insert(0, str(TOOLS / "builder"))
    import hv_pack
    data["hv_version"] = hv_pack.bake_version(TOOLS / "host/hv_prove.c")
    # (the payload's identity: the carried data's too, so a work folder of another payload is made again)
    data["fp"]["data_sha256"] = hashlib.sha256(b"".join(sha256(p).encode() for p in sorted((TOOLS / "builder/fp").iterdir())
                                                        if p.is_file())).hexdigest()
    data["hv_sha256"] = sha256(out / "hv.bin") if (out / "hv.bin").is_file() else None
    data.pop("payload_id", None)
    data["payload_id"] = hashlib.sha256(json.dumps(data, sort_keys=True).encode()).hexdigest()[:16]
    (out / "recipe.json").write_text(json.dumps(data, indent=1) + "\n")
    # (no Halo data in the payload: no .map, no sky bake, no visibility bake)
    found = [p for p in out.rglob("*") if p.suffix in (".map", ".dcm") or "hv-bake-cache" in p.parts or p.parent.name == "sky"
             or (p.parent.name == "fp_redesign" and p.suffix == ".png")]
    if found:
        sys.exit(f"make_payload: the payload holds game data: {found[:3]}")
    total = sum(p.stat().st_size for p in out.rglob("*") if p.is_file())
    print(f"make_payload: {out} ({total / 1e6:.1f} MB), payload {data['payload_id']}, commit {data['commit'][:10]}"
          f"{' (uncommitted changes)' if data['dirty'] else ''}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
