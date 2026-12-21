#!/usr/bin/env python3
"""The dcload base disc: dcload-ip plus every multiplayer map, made once (an internal note, "The base disc").

    dcload_base.py make [--number 244] [--jobs 2]     # convert the 14 maps (ui + 13) at effects half, build the CDI, file it
    dcload_base.py stamp [--scene NAME] [--effects-tier half]   # the stamp a scene's maps must carry
    dcload_base.py check [--scene NAME]               # does the filed base disc match the converter and this scene now?
    dcload_base.py verify [--jobs 2]                  # convert the reference maps, compare their bytes with the disc's
    dcload_base.py split [--number 244]               # the fallback: two smaller CDIs (A: 7 maps, B: 6) from the staged maps

The disc holds dcload-ip's loader as its boot program, the maps converted from main exactly as a test disc's
(bench.py's multiplayer trim arguments, `--effects-tier half`, tag cache 0x544000 (0x575000 until disc 272)) and an init.txt. It is made once:
programs go to the console over the network (dcload_run.py), their scene files come with them from the Mac. A change
to the map format (a trim argument, the tag cache size, or a converter edit that changes the output) is a new stamp
(convert_map/stamp.py): remake the disc with `make` and boot it again. A converter edit that changes no byte of output is
not: its sources hash differs, but `verify` converts the reference maps (below) and, when their bytes are the disc's,
records the new sources as equivalent, and programs are then built with the disc's own stamp (`program_stamp`).

Filed at <main checkout>/build/hardware/dcload-base/ (halo.cdi, STAMP, options.txt), and as a copy in
build/hardware/next-swap/NNN-DCLOAD-BASE/ with a LIST.txt line and a NEXT-RUN.txt line. The conversion is the long part
(run it in the background; its log is build/dcload-base/make.log).
"""

import argparse
import importlib.util
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))

MP_MAPS = ("beavercreek", "bloodgulch", "boardingaction", "carousel", "chillout", "damnation", "hangemhigh",
           "longest", "prisoner", "putput", "ratrace", "sidewinder", "wizard")
LOADER = Path.home() / "toolchains/src/dcload-ip/target-src/1st_read/loader.bin"
MKDCDISC = Path(os.environ.get("MKDCDISC", Path.home() / "toolchains/src/mkdcdisc/builddir/mkdcdisc"))
TAG_CACHE_SIZE = 0x544000  # (bench.py's MP_TAG_CACHE_SIZE; 0x575000 until disc 272)
SCRIPT_NODES = 256
DEFAULT_TIER = "half"
STAMP_NAME = "STAMP"
REFERENCE_NAME = "REFERENCE"      # what the disc's reference maps hold (section digests), written by `make`
EQUIVALENT_NAME = "EQUIVALENT"    # converter sources `verify` found to make the same bytes as the disc's
# the maps `verify` converts (about 6 min each at --jobs 2): the smallest multiplayer map with a structure, and the map
# the lightmap and glow switches are measured on
REFERENCE_MAPS = ("wizard", "carousel")


def main_checkout() -> Path:
    """the repository's main checkout (the user's swap folder lives in its build/): this one, or the worktree's origin"""
    common = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            capture_output=True, text=True).stdout.strip()
    return Path(common).parent if common else ROOT


def bench_module():
    argv, sys.argv = sys.argv, ["bench.py"]
    try:
        spec = importlib.util.spec_from_file_location("bench", ROOT / "dreamcast/tools/bench.py")
        bench = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(bench)
    finally:
        sys.argv = argv
    return bench


def scene_args(scene_name: str = "bloodgulch-4p-ctf", tier: str = DEFAULT_TIER) -> tuple:
    """(trim arguments, convert arguments, tag cache size) bench.py's `SCENE --effects-tier TIER` makes its maps with"""
    bench = bench_module()
    if scene_name not in bench.SCENES:
        sys.exit(f"dcload_base: no bench scene {scene_name}")
    scene = bench.SCENES[scene_name]
    tiering = f"--effects-tier {tier}" if tier else ""
    trim = f"{scene.get('trim_args', '')} {os.environ.get('TRIM_ARGS_EXTRA', '')} {tiering}".split()
    for drop in os.environ.get("TRIM_ARGS_DROP", "").split():
        trim = [word for word in trim if word != drop]
    trim_args = " ".join(trim)
    convert_args = f"{scene.get('convert_args', '')} {tiering}".strip()
    size = TAG_CACHE_SIZE
    words = scene.get("build_args", "").split()
    if "--tag-cache-size" in words:
        size = int(words[words.index("--tag-cache-size") + 1], 0)
    return trim_args, convert_args, size


def scene_stamp(scene_name: str = "bloodgulch-4p-ctf", tier: str = DEFAULT_TIER) -> str:
    from convert_map import stamp
    trim_args, convert_args, size = scene_args(scene_name, tier)
    return stamp.text(trim_args, convert_args, size, SCRIPT_NODES)


def base_dirs() -> list:
    """where the filed base disc may be: $DCLOAD_BASE_DIR, this tree's build/hardware/dcload-base, the main checkout's"""
    found = []
    if os.environ.get("DCLOAD_BASE_DIR"):
        found.append(Path(os.environ["DCLOAD_BASE_DIR"]))
    found += [ROOT / "build/hardware/dcload-base", main_checkout() / "build/hardware/dcload-base"]
    return found


def base_stamp() -> tuple:
    """(the filed base disc's stamp text, the STAMP file) or (None, None)"""
    for folder in base_dirs():
        path = folder / STAMP_NAME
        if path.is_file():
            for line in path.read_text().splitlines():
                if line.strip() and not line.startswith("#"):
                    return line.strip(), path
    return None, None


def explain(have_text: str, want_text: str) -> list:
    """what differs between two stamp texts, by name (empty: the same). Not in stamp.py: that file is part of the
    converter's own sources, which the stamp hashes, so an edit to it would be a new stamp"""
    from convert_map import stamp
    have, want = stamp.parse(have_text), stamp.parse(want_text)
    names = [f"{name} ({have[2 + index]:08x} on the disc, {want[2 + index]:08x} in the program)"
             for index, name in enumerate(stamp.FIELDS) if have[2 + index] != want[2 + index]]
    if not names and have[1] != want[1]:
        names = ["the combined word"]
    return names


def check(scene_name: str, tier: str) -> int:
    have, path = base_stamp()
    want = scene_stamp(scene_name, tier)
    print(f"scene {scene_name} at effects {tier}: stamp {want}")
    if not have:
        print("no base disc filed (no dcload-base/STAMP): run `dcload_base.py make`")
        return 2
    print(f"base disc ({path}): stamp {have}")
    diff = explain(have, want)
    if diff:
        if stamp_fields_differing(have, want) == ["converter sources"]:
            line = is_equivalent(path.parent)
            if line:
                print(f"EQUIVALENT: only the converter's sources differ, and `verify` found the output the disc's ({line})")
                return 0
            print("DIFFERENT only in the converter's sources: `dcload_base.py verify` (about 12 min) says whether its output is the disc's")
            return 1
        print("DIFFERENT: " + "; ".join(diff))
        return 1
    print("same: this scene's maps are the base disc's")
    return 0


def stamp_fields_differing(have_text: str, want_text: str) -> list:
    """the names of the stamp fields that differ (empty: same stamp)"""
    from convert_map import stamp
    have, want = stamp.parse(have_text), stamp.parse(want_text)
    return [name for index, name in enumerate(stamp.FIELDS) if have[2 + index] != want[2 + index]]


def output_lines(data: bytes) -> list:
    """a converted map container as lines: its header values and each section's size and SHA-256, without the stamp
    section (which holds the converter's source hash, the one thing allowed to differ)"""
    import hashlib
    from convert_map import container, stamp
    parsed = container.read(data)
    lines = [f"header {parsed.version[0]}.{parsed.version[1]} tag {parsed.tag_checksum:08x} xbox {parsed.xbox_file_length} "
             f"flags {parsed.flags}"]
    for ident in sorted(parsed.sections):
        if ident == stamp.SECTION_ID:
            continue
        section = parsed.sections[ident]
        lines.append(f"{ident.decode()} v{section.version} n{section.count} f{section.flags} {len(section.payload)} "
                     f"{hashlib.sha256(section.payload).hexdigest()}")
    return lines


def reference_text(maps_dir: Path, names) -> str:
    out = []
    for name in names:
        out += [f"{name}\t{line}" for line in output_lines((maps_dir / f"{name}.dcm").read_bytes())]
    return "\n".join(out) + "\n"


def read_reference(folder: Path) -> dict:
    found = {}
    path = folder / REFERENCE_NAME
    if path.is_file():
        for line in path.read_text().splitlines():
            if line.strip() and not line.startswith("#"):
                name, _, rest = line.partition("\t")
                found.setdefault(name, []).append(rest)
    return found


def sources_hex() -> str:
    from convert_map import stamp
    return f"{stamp.sources_digest():08x}"


def is_equivalent(folder: Path) -> str | None:
    """the EQUIVALENT line that records the current converter sources as the disc's output, or None"""
    path = folder / EQUIVALENT_NAME
    if path.is_file():
        for line in path.read_text().splitlines():
            if line.split(" ")[:1] == [sources_hex()]:
                return line
    return None


def verify(jobs: int = 2, tier: str = DEFAULT_TIER) -> int:
    """convert the reference maps with the converter as it is now and compare their bytes with what the filed base disc
    holds; when they match, record the current sources as equivalent. 0: equivalent, 1: the output differs, 2: cannot check"""
    from convert_map import stamp
    have, path = base_stamp()
    if not have:
        print("dcload_base: no base disc filed (no dcload-base/STAMP): run `make`")
        return 2
    folder = path.parent
    reference = read_reference(folder)
    if not reference:
        print(f"dcload_base: {folder} has no {REFERENCE_NAME} file (a disc made before it existed): `make` remakes it")
        return 2
    trim_args, convert_args, size = scene_args("bloodgulch", tier)
    want = stamp.text(trim_args, convert_args, size, SCRIPT_NODES)
    other = [name for name in stamp_fields_differing(have, want) if name != "converter sources"]
    if other:
        print(f"dcload_base: not only the converter's sources differ from the disc ({', '.join(other)}): the disc must be remade")
        return 1
    if is_equivalent(folder):
        print(f"dcload_base: sources {sources_hex()} are already recorded as equivalent")
        return 0
    if load_average() > 40:
        sys.exit(f"dcload_base: load average {load_average():.0f}: past 40, wait")
    build = ROOT / "build/dcload-verify" / sources_hex()
    shutil.rmtree(build, ignore_errors=True)
    build.mkdir(parents=True)
    (build / "tag_cache_size").write_text(f"{size:#x}")
    (build / "disc_mode").write_text("multiplayer")
    # (HALO_CONVERT_CACHE=off: the point is a fresh conversion to compare, never a stored one)
    env = dict(os.environ, HALO_DC_BUILD_DIR=str(build), TRIM_ARGS=trim_args, CONVERT_ARGS=f"{convert_args} --jobs {jobs}".strip(),
               HALO_CONVERT_CACHE="off")
    env.pop("TRIM_ARGS_EXTRA", None)
    names = [name for name in REFERENCE_MAPS if name in reference]
    log = (build / "verify.log").open("a")
    print(f"dcload_base: converting {', '.join(names)} to compare with the base disc ({path.parent}); about {6 * len(names)} min")
    started = time.time()
    run(["bash", str(ROOT / "dreamcast/tools/make_disc.sh"), "--convert", "--stage-only"] + [f"maps/{n}.map" for n in names],
        env, log)
    differing = []
    for name in names:
        now = output_lines((build / "disc/maps" / f"{name}.dcm").read_bytes())
        if now != reference[name]:
            sections = {line.split(" ")[0]: line for line in now}
            was = {line.split(" ")[0]: line for line in reference[name]}
            differing += [f"{name}: {key}" for key in sorted(set(sections) | set(was)) if sections.get(key) != was.get(key)]
    minutes = (time.time() - started) / 60
    if differing:
        print(f"dcload_base: the output DIFFERS from the base disc's ({minutes:.1f} min): " + "; ".join(differing[:12]))
        print("  the converter makes other maps now: remake the base disc (`dcload_base.py make`). The scratch maps are in "
              f"{build}")
        return 1
    commit = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    with (folder / EQUIVALENT_NAME).open("a") as out:
        out.write(f"{sources_hex()} verified {time.strftime('%Y-%m-%d %H:%M')} at {commit}: {' '.join(names)} identical\n")
    shutil.rmtree(build, ignore_errors=True)
    print(f"dcload_base: the output is the base disc's ({', '.join(names)}, {minutes:.1f} min): sources {sources_hex()} recorded "
          f"as equivalent in {folder / EQUIVALENT_NAME}")
    return 0


def program_stamp(scene_name: str = "bloodgulch-4p-ctf", tier: str = DEFAULT_TIER, auto_verify: bool = True) -> str:
    """the stamp text a program for this scene is built with (`--dcload-stamp`): the base disc's own when the scene's maps are
    the disc's. They are when the stamp is the same, or differs only in the converter's sources and `verify` (run here when
    it has not been, unless auto_verify is off) has found the converter's output to be the disc's. Otherwise the scene's own
    stamp: the program will not match the disc, and dcload_run.py will refuse it, naming what differs."""
    want = scene_stamp(scene_name, tier)
    have, path = base_stamp()
    if not have:
        return want
    different = stamp_fields_differing(have, want)
    if not different:
        return have
    if different == ["converter sources"]:
        if is_equivalent(path.parent) or (auto_verify and verify() == 0):
            return have
    return want


def init_reference(stage: Path) -> int:
    """a disc made before REFERENCE existed: take the reference maps' digests from the folder it was staged from"""
    have, path = base_stamp()
    if not have:
        print("no base disc filed")
        return 2
    maps = stage / "maps" if (stage / "maps").is_dir() else stage
    (path.parent / REFERENCE_NAME).write_text(
        "# section digests of the reference maps as the disc holds them (from " + str(maps) + ")\n"
        + reference_text(maps, REFERENCE_MAPS))
    print(f"wrote {path.parent / REFERENCE_NAME}")
    return 0


def run(command: list, env: dict, log) -> None:
    log.write(f"\n$ {' '.join(map(str, command))}\n")
    log.flush()
    result = subprocess.run(command, cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT)
    if result.returncode:
        sys.exit(f"dcload_base: {' '.join(map(str, command[:3]))} failed (exit {result.returncode}); see {log.name}")


def load_average() -> float:
    return os.getloadavg()[0]


def make(number: int, jobs: int, tier: str, only: list | None, no_swap: bool, hold: bool = False) -> int:
    from convert_map import stamp
    if load_average() > 40:
        sys.exit(f"dcload_base: load average {load_average():.0f}: past 40, wait")
    if not LOADER.is_file():
        sys.exit(f"dcload_base: {LOADER} not found (an internal note, 'One-time install')")
    if not MKDCDISC.is_file():
        sys.exit(f"dcload_base: {MKDCDISC} not found")
    trim_args, convert_args, size = scene_args("bloodgulch", tier)
    maps = ["ui"] + list(only or MP_MAPS)
    build = ROOT / "build/dcload-base"
    build.mkdir(parents=True, exist_ok=True)
    (build / "tag_cache_size").write_text(f"{size:#x}")
    (build / "disc_mode").write_text("multiplayer")
    init = build / "init.txt"
    init.write_text("map_name levels\\test\\bloodgulch\\bloodgulch\n")
    # (HALO_CONVERT_ALIAS=off: the disc is stamped with today's sources, so its maps must be made with them, never served
    # from the previous base disc's under the equivalence alias, an internal note)
    env = dict(os.environ, HALO_DC_BUILD_DIR=str(build), TRIM_ARGS=trim_args,
               CONVERT_ARGS=f"{convert_args} --jobs {jobs}".strip(), EXTRA_FILES=str(init), HALO_CONVERT_ALIAS="off")
    env.pop("TRIM_ARGS_EXTRA", None)
    log = (build / "make.log").open("a")
    log.write(f"\n=== dcload_base make {time.strftime('%Y-%m-%d %H:%M:%S')} ===\nTRIM_ARGS: {trim_args}\n"
              f"CONVERT_ARGS: {env['CONVERT_ARGS']}\n")
    started = time.time()
    # (the stage-only run: every map unpacked, trimmed and converted, nothing built; make_disc.sh stamps each container)
    run(["bash", str(ROOT / "dreamcast/tools/make_disc.sh"), "--convert", "--stage-only"] + [f"maps/{name}.map" for name in maps],
        env, log)
    stage = build / "disc"
    print(f"converted {len(maps)} maps in {(time.time() - started) / 60:.1f} min")
    # (every container must carry the same stamp, and the one this recipe says)
    want = stamp.words(trim_args, convert_args, size, SCRIPT_NODES)
    for name in maps:
        container = (stage / "maps" / f"{name}.dcm").read_bytes()
        found = stamp.of_container(container)
        if found != want:
            sys.exit(f"dcload_base: {name}.dcm carries stamp {stamp.text_of(found) if found else 'none'}, "
                     f"the recipe says {stamp.text_of(want)}")
    data = sum(path.stat().st_size for path in stage.rglob("*") if path.is_file())
    print(f"stage {stage}: {data / 1e6:.0f} MB of files")
    title = f"{number} DCLOAD BASE"
    image = build / "halo.cdi"
    image.unlink(missing_ok=True)
    run([str(MKDCDISC), "--no-banner", "-q", "--allow-overwrite", "-b", str(LOADER), "-D", str(stage), "-n", title,
         "-a", "HALO PORT", "-V", "DCLOAD_DEV", "-o", str(image)], env, log)
    print(f"{image}: {image.stat().st_size / 1e6:.0f} MB")
    # (filed: the base folder dcload_run.py reads the stamp from, and the user's swap folder. --hold: the swap folder only,
    # beside the STAMP and REFERENCE of a disc the console has not booted: the filed base disc keeps serving the programs
    # built for it, and `promote` swaps it when the new one boots)
    base = main_checkout() / "build/hardware/dcload-base"
    if hold:
        base = main_checkout() / f"build/hardware/next-swap/{number}-DCLOAD-BASE"
    base.mkdir(parents=True, exist_ok=True)
    for old in base.iterdir():
        old.unlink()
    shutil.copy2(image, base / "halo.cdi")
    commit = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    stamp_text = stamp.text_of(want)
    (base / STAMP_NAME).write_text(
        f"{stamp_text}\n# the map stamp (convert_map/stamp.py): COMBINED-TRIM-CONVERT-SOURCES-CACHE-VERSION-NODES\n"
        f"# disc {number} DCLOAD BASE, made {time.strftime('%Y-%m-%d %H:%M')} from {commit}\n"
        f"# remake: python3 dreamcast/tools/dcload_base.py make --number N\n")
    (base / REFERENCE_NAME).write_text(
        f"# section digests of the reference maps as the disc holds them (dcload_base.py verify compares a fresh conversion)\n"
        + reference_text(stage / "maps", [name for name in REFERENCE_MAPS if name in maps]))
    listing = "\n".join(f"{path.relative_to(stage)}\t{path.stat().st_size}" for path in sorted(stage.rglob("*")) if path.is_file())
    (base / "options.txt").write_text(
        f"commit: {commit}\ndisc: {number} DCLOAD BASE (dcload-ip 2.0.3 loader.bin + the maps below)\n"
        f"made: {time.strftime('%Y-%m-%d %H:%M')}\nstamp: {stamp_text}\nTRIM_ARGS: {trim_args}\n"
        f"CONVERT_ARGS: {env['CONVERT_ARGS']}\ntag cache size: {size:#x}\nscript nodes: {SCRIPT_NODES}\n"
        f"maps: {' '.join(maps)}\ninit.txt: map_name levels\\test\\bloodgulch\\bloodgulch\n--- files (path, bytes)\n{listing}\n")
    print(f"filed: {base} (STAMP {stamp_text})")
    if hold:
        subprocess.run(["chflags", "-R", "nohidden", str(base)])
        print(f"held in the swap folder {base}: `promote --number {number}` makes it the base when the console boots it; "
              f"until then build programs for it with DCLOAD_BASE_DIR={base}")
    elif not no_swap:
        swap = main_checkout() / "build/hardware/next-swap"
        folder = swap / f"{number}-DCLOAD-BASE"
        folder.mkdir(parents=True, exist_ok=True)
        for name in ("halo.cdi", STAMP_NAME, "options.txt"):
            (folder / name).unlink(missing_ok=True)
            shutil.copy2(base / name, folder / name)
        subprocess.run(["chflags", "-R", "nohidden", str(folder)])
        print(f"swap folder: {folder}")
    print(f"done in {(time.time() - started) / 60:.1f} min")
    return 0


PLAY_SETS = {"A": ("beavercreek", "bloodgulch", "boardingaction", "carousel", "chillout", "damnation", "hangemhigh"),
             "B": ("longest", "prisoner", "putput", "ratrace", "sidewinder", "wizard")}


def split(number: int) -> int:
    """the fallback if one CDI of all 13 maps does not boot: two CDIs from the maps `make` staged (each ui plus the play
    discs' sets, 211 and 212's), the same stamp, filed in dcload-base-split/A and B (not in next-swap: the user chooses)"""
    stage = ROOT / "build/dcload-base/disc"
    if not (stage / "maps/ui.dcm").is_file():
        sys.exit("dcload_base: no staged maps: run `make` first")
    base = main_checkout() / "build/hardware/dcload-base-split"
    for letter, maps in PLAY_SETS.items():
        work = ROOT / f"build/dcload-base/split-{letter}"
        shutil.rmtree(work, ignore_errors=True)
        (work / "maps").mkdir(parents=True)
        for name in ("ui",) + maps:
            for suffix in (".map", ".dcm"):
                os.link(stage / "maps" / f"{name}{suffix}", work / "maps" / f"{name}{suffix}")
        os.link(stage / "init.txt", work / "init.txt")
        out = base / letter
        shutil.rmtree(out, ignore_errors=True)
        out.mkdir(parents=True)
        title = f"{number}{letter} DCLOAD BASE {letter}"
        subprocess.run([str(MKDCDISC), "--no-banner", "-q", "--allow-overwrite", "-b", str(LOADER), "-D", str(work), "-n", title,
                        "-a", "HALO PORT", "-V", "DCLOAD_DEV", "-o", str(out / "halo.cdi")], check=True)
        stamp_file = main_checkout() / "build/hardware/dcload-base" / STAMP_NAME
        shutil.copy2(stamp_file, out / STAMP_NAME)
        (out / "maps.txt").write_text("ui " + " ".join(maps) + "\n")
        print(f"{out / 'halo.cdi'}: {(out / 'halo.cdi').stat().st_size / 1e6:.0f} MB, maps: ui {' '.join(maps)}")
        shutil.rmtree(work)
    return 0


def promote(number: int) -> int:
    """a held disc (make --hold) booted: its STAMP, REFERENCE, options and image become the filed base disc (the old one is
    kept as dcload-base-previous/)"""
    held = main_checkout() / f"build/hardware/next-swap/{number}-DCLOAD-BASE"
    base = main_checkout() / "build/hardware/dcload-base"
    if not (held / STAMP_NAME).is_file() or not (held / REFERENCE_NAME).is_file():
        sys.exit(f"dcload_base: {held} has no STAMP and REFERENCE: not a held disc")
    previous = main_checkout() / "build/hardware/dcload-base-previous"
    shutil.rmtree(previous, ignore_errors=True)
    if base.is_dir():
        base.rename(previous)
    base.mkdir(parents=True)
    for name in ("halo.cdi", STAMP_NAME, REFERENCE_NAME, "options.txt"):
        if (held / name).is_file():
            shutil.copy2(held / name, base / name)
    print(f"{base} is now disc {number} (stamp {(base / STAMP_NAME).read_text().splitlines()[0]}); the old one is in {previous}")
    # port: (BD288) the disc's maps into the convert cache under its name, so the playtest and the builder serve them:
    # make converts with the alias off (today's engine digest), and the alias keys only an import fills (disc 289's
    # release build re-converted 10 maps, 2026-12-05). The build directory's (trim, convert, strip) when this checkout
    # or the main one has it, else the CDI's; an import accepts only containers that carry the disc's stamp
    tool = [sys.executable, str(ROOT / "dreamcast/tools/convert_cache.py")]
    builds = [folder for folder in dict.fromkeys((ROOT / "build/dcload-base", main_checkout() / "build/dcload-base"))
              if any((folder / "disc/maps").glob("*.dcm"))]
    command = tool + (["import-build", str(builds[0]), "--folder", str(base)] if builds else ["import-disc", str(base)])
    if subprocess.run(command).returncode:
        print(f"dcload_base: the cache import failed; run it by hand: {' '.join(command)}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    make_parser = commands.add_parser("make", help="convert the maps, build the CDI, file it")
    make_parser.add_argument("--number", type=int, default=244, help="the swap folder's disc number (default 244)")
    make_parser.add_argument("--jobs", type=int, default=2, help="the converter's worker processes (default 2)")
    make_parser.add_argument("--effects-tier", default=DEFAULT_TIER, help="the multiplayer discs' tier (default half)")
    make_parser.add_argument("--maps", nargs="+", metavar="MAP", help="only these maps after ui (a test; the disc is then not the base disc)")
    make_parser.add_argument("--no-swap", action="store_true", help="do not copy into next-swap/")
    make_parser.add_argument("--hold", action="store_true",
                             help="file only in next-swap/NNN-DCLOAD-BASE (with STAMP and REFERENCE), leaving dcload-base/ as it is: "
                                  "`promote` makes it the base once the console boots it")
    promote_parser = commands.add_parser("promote", help="a held disc has booted: it becomes the filed base disc")
    promote_parser.add_argument("--number", type=int, required=True)
    stamp_parser = commands.add_parser("stamp", help="print the stamp a program for a scene is built with (the disc's, when its maps are the disc's)")
    stamp_parser.add_argument("--scene", default="bloodgulch-4p-ctf")
    stamp_parser.add_argument("--effects-tier", default=DEFAULT_TIER)
    split_parser = commands.add_parser("split", help="two smaller CDIs from the staged maps (a fallback)")
    split_parser.add_argument("--number", type=int, default=244)
    check_parser = commands.add_parser("check", help="compare the filed base disc's stamp with a scene's")
    check_parser.add_argument("--scene", default="bloodgulch-4p-ctf")
    check_parser.add_argument("--effects-tier", default=DEFAULT_TIER)
    verify_parser = commands.add_parser("verify", help="convert the reference maps and compare their bytes with the base disc's")
    verify_parser.add_argument("--jobs", type=int, default=2)
    verify_parser.add_argument("--effects-tier", default=DEFAULT_TIER)
    verify_parser.add_argument("--init-reference", metavar="STAGE_DIR",
                               help="write the filed disc's REFERENCE from this staged disc folder (a disc made before REFERENCE existed)")
    args = parser.parse_args()
    if args.command == "verify":
        if args.init_reference:
            return init_reference(Path(args.init_reference))
        return verify(args.jobs, args.effects_tier)
    if args.command == "promote":
        return promote(args.number)
    if args.command == "make":
        return make(args.number, args.jobs, args.effects_tier, args.maps, args.no_swap, args.hold)
    if args.command == "split":
        return split(args.number)
    if args.command == "stamp":
        print(program_stamp(args.scene, args.effects_tier))
        return 0
    return check(args.scene, args.effects_tier)


if __name__ == "__main__":
    sys.exit(main())
