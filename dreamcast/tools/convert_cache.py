#!/usr/bin/env python3
"""The map pipeline's content cache (an internal note).

    convert_cache.py stage [--no-cache] [--convert] ... MAP...    # make_disc.sh's per-map work (see below)
    convert_cache.py stats                                        # what the cache holds, its size and cap
    convert_cache.py gc [--cap-gb N]                              # evict the least recently used entries down to the cap
    convert_cache.py verify                                       # re-hash every entry's files against its meta.json
    convert_cache.py import-build BUILD_DIR [--trim-dir D --stage-dir D]   # a build directory's maps, by stamp
    convert_cache.py import-disc FOLDER                           # a filed disc's CDI (FOLDER/halo.cdi + options.txt), by stamp
    convert_cache.py keys MAP...                                  # the keys `stage` would use (debugging)

`stage` is the loop make_disc.sh used to have: each map is unpacked, trimmed (convert_map --only trim), converted and
stripped, and each step's output is kept by a hash of its INPUTS: the Xbox map's bytes, the trim and convert
arguments, the tag cache size, the converter's own files (everything under convert_map/, unpack_map.py,
relink_map.py, the host tools the material compiler uses, the tag schema's sources, the sky pictures), the capacity
values the converter reads and the python version. The key chain is trim -> convert -> strip: a convert key holds its
trim key, so a change of the convert arguments reuses the trim.

One cache for every build directory and worktree: <main checkout>/build/convert-cache/<step>/<key>/ (files and a
meta.json), or $HALO_CONVERT_CACHE. A hit is a copy-on-write clone (APFS clonefile: no bytes copied, no space until
one side is changed; a plain copy elsewhere), never the converter. A miss converts, then stores. Entries are written
whole (a temporary directory renamed into place), files read-only, and a build never changes a cache file: a restore
replaces the destination with a clone. Two builds that want the same missing entry do not both convert: the second
waits for the first's lock and takes its result.

The cache is capped at $HALO_CONVERT_CACHE_GB (default 40 GB; about 70 MB a map and recipe): after a store, the
entries least recently used (a hit touches its meta.json) are removed until it fits, but nothing used in the last
two hours.

--no-cache (or HALO_CONVERT_CACHE=off) converts every map afresh and neither reads nor writes the cache.

The base disc's equivalence alias: for the filed base disc's own recipe, when build/hardware/dcload-base/EQUIVALENT records
the current converter sources as making the disc's bytes (dcload_base.py verify) and the files the map stamp does not hash are
those of the commit the disc was made from, the keys are named by the disc's stamp instead of the engine digest, so the disc's
maps (import-build / import-disc) serve whatever the sources' text says. HALO_CONVERT_ALIAS=off turns it off.
"""

import argparse
import contextlib
import fcntl
import hashlib
import json
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "dreamcast/tools"
VERSION = 1                       # the key layout: a new number forgets every entry
DEFAULT_CAP_GB = 40.0
KEEP_SECONDS = int(os.environ.get("HALO_CONVERT_CACHE_KEEP_S") or 2 * 3600)   # an entry used this recently is never evicted
STEPS = ("trim", "convert", "strip")
# (phase BD288: a map's own converter words, after CONVERT_ARGS, unless CONVERT_ARGS_<MAP> is set: ui.map's are MF's full-size
# menu textures (D189's room needed, on), LUI's Live title (D239) and DCA's menu art (D248), in that order)
RECIPE_MAP_ARGS = {
    # (phase MPB, the project plan D-next (MPB), 2026-12-17: --sky-disc-opaque, the menu planet's and moon's opaque RGB565; its trim half
    # is RECIPE_TRIM_MAP_ARGS below; CONVERT_ARGS_ui="... --no-sky-disc-opaque" bisects)
    # (phase CTL, the project plan D-next (CTL), 2026-12-18: --ctl-pad-frames, the Controller Setup screen's two pictures of the standard
    # Dreamcast pad, records 9 and 10 of config_controller; CONVERT_ARGS_ui="... --no-ctl-pad-frames" bisects)
    "ui": "--vq-min-psnr-class surface=99 --cap bump=1024 --cap interface=1024 --live-header --dc-menu-art --sky-disc-opaque --ctl-pad-frames",
    # (phase GT, the project plan D287; the user, 2026-12-12: "Cut the glass on carousel. I'll let you know if we need to revert to flat
    # tint"): Carousel's structure glass not drawn at 3-4 views; delete this line to go back to A1's tint (D285)
    "carousel": "--glass-cut-many-views",
}
# (phase MPB: a map's own trim words, after TRIM_ARGS, unless TRIM_ARGS_<MAP> is set (empty turns them off): the menu's planet and
# moon cut to the circle of their alpha, the geometry half of --sky-disc-opaque; TRIM_ARGS_ui="--no-trim-sky-disc-edge" bisects)
RECIPE_TRIM_MAP_ARGS = {
    "ui": "--trim-sky-disc-edge",
}


def main_checkout() -> Path:
    """the repository's main checkout: this one, or the worktree's origin (the cache is shared by every worktree)"""
    common = subprocess.run(["git", "-C", str(ROOT), "rev-parse", "--path-format=absolute", "--git-common-dir"],
                            capture_output=True, text=True).stdout.strip()
    return Path(common).parent if common else ROOT


def cache_dir() -> Path:
    where = os.environ.get("HALO_CONVERT_CACHE")
    return Path(where) if where and where.lower() != "off" else main_checkout() / "build/convert-cache"


def cap_bytes(override=None) -> int:
    return int(float(override if override is not None else os.environ.get("HALO_CONVERT_CACHE_GB") or DEFAULT_CAP_GB) * 1e9)


# ---------- hashing

_memo = None


def _memo_path() -> Path:
    return cache_dir() / "digest-memo.json"


def file_digest(path: Path) -> str:
    """SHA-256 of a file; a big file's is remembered by (path, size, mtime), so a map is read once, not at every build"""
    global _memo
    path = Path(path).resolve()
    stat = path.stat()
    big = stat.st_size > (1 << 20)
    stamp = [stat.st_size, stat.st_mtime_ns]
    if big:
        if _memo is None:
            try:
                _memo = json.loads(_memo_path().read_text())
            except (OSError, ValueError):
                _memo = {}
        found = _memo.get(str(path))
        if found and found[:2] == stamp:
            return found[2]
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 22), b""):
            digest.update(block)
    result = digest.hexdigest()
    if big:
        _memo[str(path)] = stamp + [result]
        with contextlib.suppress(OSError):
            _memo_path().parent.mkdir(parents=True, exist_ok=True)
            temporary = _memo_path().with_name(f"digest-memo.json.{os.getpid()}")
            temporary.write_text(json.dumps(_memo))
            os.replace(temporary, _memo_path())
    return result


def combine(*parts) -> str:
    digest = hashlib.sha256()
    for part in parts:
        digest.update(str(part).encode() + b"\0")
    return digest.hexdigest()


def normal(arguments: str, drop_jobs: bool = False) -> str:
    """the arguments as words, one space between, less --jobs N when asked (as convert_map/stamp.py's: --jobs does not
    change the output)"""
    words = (arguments or "").split()
    if drop_jobs:
        kept, skip = [], False
        for word in words:
            if skip:
                skip = False
            elif word == "--jobs":
                skip = True
            elif not word.startswith("--jobs="):
                kept.append(word)
        words = kept
    return " ".join(words)


# ---------- what the converter reads

def _files_under(path: Path, skip_suffixes=(".pyc", ".md")) -> list:
    return sorted(p for p in path.rglob("*") if p.is_file() and "__pycache__" not in p.parts and p.suffix not in skip_suffixes)


def engine_files(raised: bool) -> list:
    """every file the converter's output depends on, but the Xbox maps (found by tracing a conversion's reads,
    an internal note)"""
    files = _files_under(TOOLS / "convert_map")
    files += [TOOLS / "unpack_map.py", TOOLS / "relink_map.py", TOOLS / "nv2a_combiners.py"]
    if raised:
        files.append(TOOLS / "convert_raised.py")
    files += sorted((TOOLS / "host").glob("*.c"))
    # (materials.py's HOST_SOURCES, which compile build/materials_host, and the console's material types)
    files += [ROOT / "dreamcast/src/dc_material_passes.c", ROOT / "dreamcast/include/dc_materials.h",
              ROOT / "dreamcast/include/dc_material_types.h"]
    # (tag_schema.py: the game's schema units, compiled by the build's own compile command)
    files += sorted((ROOT / "game/port/linux/game").glob("tag_schema*"))
    # port: (phase BLD) a tree without the redesigns' atlases bakes them by recipe (convert_map/fp_redesign.atlas_file):
    # its recipes, designs, corrections and code
    sizes = TOOLS / "builder/fp/sizes.json"
    if sizes.is_file() and any(not (TOOLS / "convert_map/fp_redesign" / name).is_file() for name in json.loads(sizes.read_text())):
        files += [TOOLS / relative for relative in ("builder/fp_bake.py", "builder/fp_pack.py", "builder/fp/recipes.json",
                                                    "builder/fp/designs.json.bz2", "builder/fp/corrections.json",
                                                    "fpr2_scene.py", "fp_pictures.py", "fpr_scene.py", "image_diff.py")]
    # (sky_panorama.py: the baked skies)
    sky = ROOT / "maps/sky"
    if sky.is_dir():
        files += sorted(p for p in sky.iterdir() if p.is_file())
    return [p for p in files if p.is_file()]


def capacity_value(name: str, network: bool, disc: str, raise_by: int, text: str = None) -> int:
    """convert_map/xbox_map.py's capacity_value, without importing the converter (text: the header's text, else this tree's)"""
    if text is None:
        text = (ROOT / "dreamcast/include/halo_port_capacity.h").read_text()
    prefix = "HALO_DC_NETWORK_" if network else f"HALO_DC_{(disc or 'multiplayer').upper()}_"
    own = re.search(rf"^#define {prefix}{re.sub('^HALO_(DC|PORT)_', '', name)} (0x[0-9A-Fa-f]+)", text, re.M)
    found = own or re.search(rf"^#define {name} (0x[0-9A-Fa-f]+)", text, re.M)
    value = int(found.group(1), 16) if found else -1
    return value + (raise_by if name == "HALO_DC_FIXED_TOP" else 0)


def capacity_names() -> list:
    """the capacity values the converter reads (by its calls to capacity_value)"""
    names = set()
    for path in _files_under(TOOLS / "convert_map", skip_suffixes=(".pyc", ".md", ".json", ".png")) + [TOOLS / "relink_map.py"]:
        names.update(re.findall(r'capacity_value\(\s*"([A-Z0-9_]+)"\s*\)', path.read_text(errors="replace")))
    return sorted(names)


def engine_digest(raised: bool, network: bool, disc: str, raise_by: int) -> str:
    """one digest of the converter's files, the capacity values it reads and the interpreter"""
    parts = [f"v{VERSION}", platform.python_version(), platform.machine()]
    try:
        from importlib import metadata
        parts.append(f"numpy={metadata.version('numpy')}")     # (the one library the converter imports)
    except Exception:
        parts.append("numpy=none")
    for name in capacity_names():
        parts.append(f"{name}={capacity_value(name, network, disc, raise_by)}")
    for path in engine_files(raised):
        parts.append(f"{path.relative_to(ROOT).as_posix()}={file_digest(path) if path.stat().st_size > (1 << 20) else hashlib.sha256(path.read_bytes()).hexdigest()}")
    parts.append(f"raised={raise_by if raised else 0}")
    return combine(*parts)


# ---------- the base disc's equivalence alias

def base_folder():
    """the filed base disc's folder (dcload_base.py's search: $DCLOAD_BASE_DIR, this tree's, the main checkout's)"""
    places = [Path(os.environ["DCLOAD_BASE_DIR"])] if os.environ.get("DCLOAD_BASE_DIR") else []
    places += [ROOT / "build/hardware/dcload-base", main_checkout() / "build/hardware/dcload-base"]
    return next((folder for folder in places if (folder / "STAMP").is_file()), None)


def git_output(*arguments) -> tuple:
    done = subprocess.run(["git", "-C", str(ROOT), *arguments], capture_output=True, text=True)
    return done.returncode, done.stdout


def base_alias(raised: bool, network: bool, disc: str, raise_by: int, trim_args: str, convert_args: str, size: int,
               nodes: int) -> tuple:
    """(label, stamp words of the base disc, note). When this recipe is the filed base disc's and `dcload_base.py verify`
    recorded the converter's current sources as making the disc's bytes (the EQUIVALENT file), the keys are made with the
    base disc's name instead of this tree's engine digest: the disc's maps (imported under it) are served, and what is
    converted for this recipe is stored under it. The digest is wider than the stamp's sources hash, so the files it
    holds that the stamp does not (the converter's non-Python files, nv2a_combiners.py, the material compiler's other
    sources, the tag schema's sources, the capacity values) must be those of the commit the disc was made from.
    HALO_CONVERT_ALIAS=off turns the alias off (dcload_base.py make does: it stamps the disc with today's sources)."""
    if os.environ.get("HALO_CONVERT_ALIAS", "").lower() == "off" or raised:
        return None, None, ""
    folder = base_folder()
    if folder is None:
        return None, None, ""
    lines = [line.strip() for line in (folder / "STAMP").read_text().splitlines() if line.strip() and not line.startswith("#")]
    if not lines:
        return None, None, ""
    sys.path.insert(0, str(TOOLS))
    from convert_map import stamp
    base_text = lines[0]
    base = stamp.parse(base_text)
    # (is this recipe the base disc's? the stamp's other fields say, with the disc's own sources word in place of today's)
    rest = stamp.words(trim_args, convert_args, size, nodes)[2:]
    rest[2] = base[4]
    if stamp.text_of([1, zlib.crc32(struct.pack("<6I", *rest)) & 0xFFFFFFFF] + rest) != base_text:
        return None, None, ""
    now, was = f"{stamp.sources_digest():08x}", f"{base[4]:08x}"
    recorded = "the disc's own sources"
    if now != was:
        recorded = None
        if (folder / "EQUIVALENT").is_file():
            for line in (folder / "EQUIVALENT").read_text().splitlines():
                if line.split(" ")[:1] == [now]:
                    recorded = line.split(" verified ")[-1].strip()
        if not recorded:
            return None, None, (f"the converter's sources {now} are not recorded equivalent to the base disc's {was} "
                                f"(dcload_base.py verify): keyed by the converter's own files")
    refuse = lambda why: (None, None, f"the base disc's maps are not served for sources {now}: {why}")
    commit = ""
    if (folder / "options.txt").is_file():
        for line in (folder / "options.txt").read_text().splitlines():
            if line.startswith("commit: "):
                commit = line[8:].strip()
    if not commit or git_output("cat-file", "-e", f"{commit}^{{commit}}")[0]:
        return refuse(f"the commit it was made from ({commit or 'not named'}) is not in this repository")
    # the files the stamp does not hash, against the disc's commit
    pathspecs = ["dreamcast/tools/convert_map", "dreamcast/tools/nv2a_combiners.py", "dreamcast/src/dc_material_passes.c",
                 "dreamcast/include/dc_materials.h", "dreamcast/include/dc_material_types.h", "game/port/linux/game/tag_schema*"]
    changed = set(git_output("diff", "--name-only", commit, "--", *pathspecs)[1].splitlines())
    changed |= set(git_output("ls-files", "--others", "--exclude-standard", "--", *pathspecs)[1].splitlines())
    changed = sorted(path for path in changed
                     if not (path.startswith("dreamcast/tools/convert_map/") and (path.endswith((".py", ".pyc", ".md")) or "__pycache__" in path)))
    if changed:
        return refuse(f"{', '.join(changed[:4])}{' ...' if len(changed) > 4 else ''} differ from the commit the disc was made from")
    code, old = git_output("show", f"{commit}:dreamcast/include/halo_port_capacity.h")
    if code:
        return refuse("the disc's capacity header cannot be read")
    for name in capacity_names():
        if capacity_value(name, network, disc, raise_by, text=old) != capacity_value(name, network, disc, raise_by):
            return refuse(f"{name} differs from the commit the disc was made from")
    # (the baked skies are not in git: the first time the alias serves a base disc it records their digest, and a later
    # change to them ends it)
    sky = ROOT / "maps/sky"
    digest = combine(*(f"{p.name}={file_digest(p)}" for p in sorted(sky.iterdir()) if p.is_file())) if sky.is_dir() else "none"
    record = cache_dir() / "alias.json"
    try:
        known = json.loads(record.read_text())
    except (OSError, ValueError):
        known = {}
    first = base_text not in known
    if known.setdefault(base_text, digest) != digest:
        return refuse("maps/sky changed since the alias first served this base disc (remove its line from "
                      f"{record} to accept the new skies)")
    if first:
        with contextlib.suppress(OSError):
            record.parent.mkdir(parents=True, exist_ok=True)
            record.write_text(json.dumps(known))
    note = f"the converter's sources {now} are recorded equivalent to the base disc's {was} ({recorded}): its maps serve"
    return f"base-equivalent:{base_text}", base, note


# ---------- clones

def clone(source: Path, destination: Path, writable: bool = True) -> None:
    """destination = a copy of source, in one atomic step: a clone where the file system has them (APFS), else a copy.
    The destination is replaced, never written in place: a file hard- or clone-shared with the cache is never changed"""
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_name(f".{destination.name}.tmp{os.getpid()}")
    temporary.unlink(missing_ok=True)
    done = False
    if sys.platform == "darwin":
        done = subprocess.run(["cp", "-c", str(source), str(temporary)], capture_output=True).returncode == 0
    if not done:
        shutil.copyfile(source, temporary)
    os.chmod(temporary, 0o644 if writable else 0o444)
    os.replace(temporary, destination)


class Locked:
    def __init__(self, path: Path, label: str):
        self.path, self.label, self.handle = path, label, None

    def __enter__(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.handle = open(self.path, "w")
        try:
            fcntl.flock(self.handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            print(f"make_disc: {self.label}: another build is making it: waiting for its result", flush=True)
            fcntl.flock(self.handle, fcntl.LOCK_EX)
        return self

    def __exit__(self, *exc):
        fcntl.flock(self.handle, fcntl.LOCK_UN)
        self.handle.close()


class Cache:
    def __init__(self, enabled: bool):
        self.enabled = enabled
        self.dir = cache_dir()

    def path(self, step: str, key: str) -> Path:
        return self.dir / step / key

    def meta(self, step: str, key: str):
        try:
            return json.loads((self.path(step, key) / "meta.json").read_text())
        except (OSError, ValueError):
            return None

    def has(self, step: str, key: str, names=()) -> bool:
        if not self.enabled:
            return False
        meta = self.meta(step, key)
        return bool(meta) and all(name in meta["files"] for name in names)

    def lock(self, step: str, key: str, label: str):
        return Locked(self.dir / "locks" / f"{step}-{key[:32]}.lock", label)

    def restore(self, step: str, key: str, name: str, destination: Path) -> bool:
        """the entry's file `name` to destination; False (a miss) when the entry or file is gone or not its recorded size"""
        meta = self.meta(step, key)
        source = self.path(step, key) / name
        try:
            if not meta or source.stat().st_size != meta["files"][name]["size"]:
                return False
            clone(source, destination)
            os.utime(self.path(step, key) / "meta.json")
        except (OSError, KeyError):
            return False
        return True

    def store(self, step: str, key: str, files: dict, notes: dict = None) -> None:
        """files {name: path} as an entry; whole or not at all (a temporary directory renamed into place)"""
        if not self.enabled or self.meta(step, key):
            return
        try:
            self._store(step, key, files, notes)
        except OSError as error:
            # (a full disk or an unwritable cache: the build goes on with what it converted, the cache just lacks it)
            print(f"make_disc: the map cache could not keep {step} {key[:12]}: {error}", flush=True)

    def _store(self, step: str, key: str, files: dict, notes: dict = None) -> None:
        final = self.path(step, key)
        final.parent.mkdir(parents=True, exist_ok=True)
        temporary = final.with_name(f".tmp-{key[:16]}-{os.getpid()}")
        shutil.rmtree(temporary, ignore_errors=True)
        temporary.mkdir()
        record = {}
        for name, path in files.items():
            clone(Path(path), temporary / name, writable=False)
            record[name] = {"size": (temporary / name).stat().st_size, "sha256": file_digest_always(temporary / name)}
        meta = {"version": VERSION, "step": step, "key": key, "made": time.strftime("%Y-%m-%d %H:%M:%S"),
                "files": record, "notes": notes or {}}
        (temporary / "meta.json").write_text(json.dumps(meta, indent=1))
        try:
            os.rename(temporary, final)
        except OSError:
            shutil.rmtree(temporary, ignore_errors=True)     # another build stored it first
        self.evict()

    def entries(self):
        for step in STEPS:
            for entry in sorted((self.dir / step).glob("*/meta.json")) if (self.dir / step).is_dir() else []:
                yield step, entry.parent, entry

    def total(self) -> int:
        return sum(sum(p.stat().st_size for p in entry.iterdir() if p.is_file()) for _, entry, _ in self.entries())

    def evict(self, cap: int = None) -> int:
        """remove the least recently used entries until the cache fits its cap; returns the bytes removed"""
        cap = cap_bytes() if cap is None else cap
        lock = self.dir / "locks" / "evict.lock"
        lock.parent.mkdir(parents=True, exist_ok=True)
        with open(lock, "w") as handle:
            try:
                fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                return 0
            sized = []
            for step, entry, meta in self.entries():
                sized.append((meta.stat().st_mtime, sum(p.stat().st_size for p in entry.iterdir() if p.is_file()), entry))
            total = sum(size for _, size, _ in sized)
            removed = 0
            now = time.time()
            for used, size, entry in sorted(sized):
                if total <= cap or now - used < KEEP_SECONDS:
                    break
                trash = entry.with_name(f".gone-{entry.name[:16]}-{os.getpid()}")
                with contextlib.suppress(OSError):
                    os.rename(entry, trash)
                    shutil.rmtree(trash, ignore_errors=True)
                    total -= size
                    removed += size
            for stale in self.dir.glob("*/.tmp-*"):
                if now - stale.stat().st_mtime > 6 * 3600:
                    shutil.rmtree(stale, ignore_errors=True)
            return removed


def file_digest_always(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 22), b""):
            digest.update(block)
    return digest.hexdigest()


# ---------- the build directory's record of what it holds (so a restore does not redo what is already in place)

class State:
    def __init__(self, build: Path):
        self.path = build / "convert-cache-state.json"
        try:
            self.data = json.loads(self.path.read_text())
        except (OSError, ValueError):
            self.data = {}

    def ok(self, destination: Path, key: str) -> bool:
        try:
            stat = destination.stat()
        except OSError:
            return False
        return self.data.get(str(destination)) == [key, stat.st_size, stat.st_mtime_ns]

    def set(self, destination: Path, key: str) -> None:
        stat = destination.stat()
        self.data[str(destination)] = [key, stat.st_size, stat.st_mtime_ns]

    def save(self) -> None:
        temporary = self.path.with_name(f"{self.path.name}.{os.getpid()}")
        temporary.write_text(json.dumps(self.data))
        os.replace(temporary, self.path)


# ---------- stage: make_disc.sh's per-map work

class Config:
    def __init__(self, options):
        self.build = Path(options.build)
        self.stage = self.build / "disc"
        self.unpacked = self.build / "maps"
        self.trimmed = self.build / "trim"
        self.converter = Path(options.converter)
        self.raised = self.converter.name == "convert_raised.py"
        self.raise_by = int(os.environ.get("HALO_DC_FIXED_RAISE") or "0", 0) if self.raised else 0
        self.network = bool(os.environ.get("HALO_DC_NETWORK"))
        self.disc = os.environ.get("HALO_DC_DISC") or ""
        self.convert = options.convert
        self.tag_cache_size = int(options.tag_cache_size, 0)
        self.nodes = os.environ.get("TRIM_SCRIPT_NODES") or "256"
        self.trim_args = os.environ.get("TRIM_ARGS", "")
        self.convert_args = os.environ.get("CONVERT_ARGS", "")
        self.strip_mode = os.environ.get("MAP_STRIP") or "1"
        self.cache = Cache(not options.no_cache and os.environ.get("HALO_CONVERT_CACHE", "").lower() != "off")
        self.engine = engine_digest(self.raised, self.network, self.disc, self.raise_by)
        # (the base disc's equivalence alias: keys named by the disc when its maps are this converter's output)
        self.alias, self.alias_words, self.alias_note = base_alias(
            self.raised, self.network, self.disc, self.raise_by, self.trim_args, self.convert_args, self.tag_cache_size,
            int(self.nodes))
        if self.alias:
            self.engine = self.alias

    def map_trim_args(self, name: str) -> str:
        arguments = self.trim_args
        # Sidewinder's structure stays GEOM version 1 (phase N33): its version 2's position bytes take it past the tag cache
        if name == "sidewinder.map":
            arguments = arguments.replace("--geom-shared-positions", "")
        # (phase MPB: one map's own trim arguments, TRIM_ARGS_<MAP> (TRIM_ARGS_ui: the main menu's), after TRIM_ARGS, in its
        # key; the recipe's own words (RECIPE_TRIM_MAP_ARGS) when the environment names none; a map with none is as before)
        own = os.environ.get(f"TRIM_ARGS_{name[:-4]}")
        own = (RECIPE_TRIM_MAP_ARGS.get(name[:-4], "") if own is None else own).strip()
        return f"{arguments} {own}" if own else arguments

    def map_convert_args(self, name: str) -> str:
        # (phase MF: one map's own converter arguments, CONVERT_ARGS_<MAP> (CONVERT_ARGS_ui: the main menu's), after
        # CONVERT_ARGS, in its key and its stamp; a map with none is as before)
        # port: (phase BD288) the recipe's own per-map words when the environment names none (an empty CONVERT_ARGS_<MAP>
        # turns them off): no disc before 288 carried CONVERT_ARGS_ui, so MF's, LUI's and DCA's ui.map words now live here
        # and reach every path (dcload_base.py, play_build.py, the builder) through this one function
        own = os.environ.get(f"CONVERT_ARGS_{name[:-4]}")
        own = (RECIPE_MAP_ARGS.get(name[:-4], "") if own is None else own).strip()
        args = f"{self.convert_args} {own}" if own else self.convert_args
        if name == "ui.map":
            # (phase BD280: the main menu has no structure to bake: `--with hv` in the recipe's CONVERT_ARGS is for the 13
            # maps; the converter's HV bake crashes on ui.map's empty BSP, so ui.map is converted without it)
            # (phase HPB: and the piece section's `hvp` beside it: `--with hv,hvp` loses both, any other plug-in named stays)
            words, kept, skip = args.split(), [], False
            for index, word in enumerate(words):
                if skip:
                    skip = False
                    continue
                named = None
                if word == "--with" and index + 1 < len(words):
                    named, skip = words[index + 1], True
                elif word.startswith("--with="):
                    named = word[len("--with="):]
                if named is None:
                    kept.append(word)
                    continue
                rest = [plugin for plugin in named.split(",") if plugin not in ("hv", "hvp")]
                if rest:
                    kept += ["--with", ",".join(rest)]
            args = " ".join(kept)
        return args

    def keys(self, source: Path) -> dict:
        name = source.name
        trim = combine("trim", self.engine, file_digest(source), normal(self.map_trim_args(name)), self.nodes,
                       self.tag_cache_size)
        # (phase SRB: with --trim-sky-ring-strip the conversion reads maps/sky/ring/, which the sky folder's own files
        # do not cover: its files join the key then, and no key without the switch changes)
        ring = []
        if "sky-ring-strip" in self.map_convert_args(name):
            ring_dir = ROOT / "maps/sky/ring"
            ring = [combine(*(f"{p.name}={file_digest(p)}" for p in sorted(ring_dir.iterdir()) if p.is_file()))] \
                if ring_dir.is_dir() else ["no ring"]
        # (phase CLB: with --sky-cloud-deck the conversion reads maps/sky/deck/, the cloudless bakes, which the sky folder's own
        # files do not cover either: its files join the key then, and no key without the switch changes)
        if "sky-cloud-deck" in self.map_convert_args(name):
            deck_dir = ROOT / "maps/sky/deck"
            ring += [combine(*(f"{p.name}={file_digest(p)}" for p in sorted(deck_dir.iterdir()) if p.is_file()))] \
                if deck_dir.is_dir() else ["no deck bakes"]
        # (phase DCA: with --dc-menu-art the conversion reads the menus' art (dreamcast/assets/menu_art/, or
        # --dc-menu-art-dir's), outside convert_map/: its files join the key then, and no key without the switch changes)
        words = self.map_convert_args(name).split()
        if "--dc-menu-art" in words:
            art_dir = ROOT / "dreamcast/assets/menu_art"
            for index, word in enumerate(words):
                if word == "--dc-menu-art-dir" and index + 1 < len(words):
                    art_dir = Path(words[index + 1])
                elif word.startswith("--dc-menu-art-dir="):
                    art_dir = Path(word.split("=", 1)[1])
            ring += [combine(*(f"{p.name}={file_digest(p)}" for p in sorted(art_dir.iterdir()) if p.is_file()))] \
                if art_dir.is_dir() else ["no menu art"]
        convert = combine("convert", trim, normal(self.map_convert_args(name), True), normal(self.trim_args),
                          self.tag_cache_size, self.nodes, *ring)
        # ("strip2": the entry holds the disc's map AND the container strip patched, its xbox_file_length: a "strip"
        # entry, made before 2026-11-19, held the map only, and a hit left the unpatched convert copy beside it)
        strip = combine("strip2", trim, convert, self.strip_mode)
        return {"trim": trim, "convert": convert, "strip": strip}


def run(command: list, label: str, quiet: bool = False) -> float:
    started = time.time()
    result = subprocess.run([str(word) for word in command], stdout=subprocess.DEVNULL if quiet else None)
    if result.returncode:
        sys.exit(f"make_disc: {label} failed (exit {result.returncode})")
    return time.time() - started


def hv_arguments(convert_args: str, unpacked: Path) -> list:
    """(phase HV1) the HVIS plug-in, when the convert arguments name it (--with hv), reads the original map beside the
    trimmed one: its solid structure bounds the eye region. The original's bytes are in the trim key, which the convert
    key holds"""
    words = convert_args.split()
    named = any(w.startswith("--with") and "hv" in (w.split("=", 1)[1] if "=" in w else (words[i + 1] if i + 1 < len(words) else "")).split(",")
                for i, w in enumerate(words))
    return ["--hv-original", str(unpacked)] if named else []


def stage_map(config: Config, state: State, source: Path) -> None:
    name = source.name
    stem = name[:-4]
    keys = config.keys(source)
    cache = config.cache
    for folder in (config.stage / "maps", config.unpacked, config.trimmed):
        folder.mkdir(parents=True, exist_ok=True)
    unpacked = config.unpacked / name
    full = config.trimmed / name
    report = config.trimmed / f"{stem}.json"
    container = config.stage / "maps" / f"{stem}.dcm"
    target = config.stage / "maps" / name
    seconds = {}
    outcome = {}
    done = {}
    unpack_key = combine("unpack", config.engine, file_digest(source))

    def ensure_unpacked():
        # (cheap, a second or so: kept in place for the tools that read build/<dir>/maps/)
        if (state.ok(unpacked, unpack_key) and cache.enabled) or done.get("unpack"):
            return
        unpacked.unlink(missing_ok=True)
        run(["python3", "-I", TOOLS / "unpack_map.py", config.unpacked, source], f"{name}: unpack", quiet=True)
        state.set(unpacked, unpack_key)
        done["unpack"] = True

    def trim_commands():
        arguments = config.map_trim_args(name).split()
        base = ["python3", "-I", config.converter, "convert", unpacked, "-o", config.trimmed / f"{stem}.dcm", "--only", "trim",
                "--trim-script-nodes", config.nodes]
        tail = ["--trim-tag-cache-size", config.tag_cache_size, "--trim-write-map", full, "--report", report]
        return base, arguments, tail

    def run_trim() -> dict:
        ensure_unpacked()
        base, arguments, tail = trim_commands()
        full.unlink(missing_ok=True)
        report.unlink(missing_ok=True)
        notes = {}
        outcome["trim"] = run(base + arguments + tail, f"{name}: trim")
        # (cut 5, an internal note: the first person's third mesh, --trim-fp-eighth, only where the map's
        # tag data still fits the tag cache with it (the maintainer's rule, 2026-11-06): the trim's report says what it needs;
        # a map over the cache is trimmed again without the mesh. Sidewinder, the tightest, is the one that does not fit)
        if "--trim-fp-eighth" in arguments:
            needs = json.loads(report.read_text())["sections"]["trim"]["needs"]
            if needs is not None and int(needs) > config.tag_cache_size:
                notes["fp_eighth"] = (f"make_disc: {name}: the first person's third mesh needs {needs} bytes of tag cache, over "
                                      f"{config.tag_cache_size}: trimmed again without it")
                full.unlink(missing_ok=True)
                report.unlink(missing_ok=True)
                outcome["trim"] += run(base + [word for word in arguments if word != "--trim-fp-eighth"] + tail,
                                       f"{name}: trim again")
            else:
                notes["fp_eighth"] = (f"make_disc: {name}: the first person's third mesh fits ({needs} of "
                                      f"{config.tag_cache_size} bytes of tag cache)")
            print(notes["fp_eighth"], flush=True)
        return notes

    def ensure_trim():
        ok = state.ok(full, keys["trim"]) and state.ok(report, keys["trim"])
        if ok and cache.enabled:
            return
        if cache.has("trim", keys["trim"]):
            if restore_trim():
                return
        with cache.lock("trim", keys["trim"], f"{name} trim") if cache.enabled else contextlib.nullcontext():
            if cache.has("trim", keys["trim"]) and restore_trim():
                return
            notes = run_trim()
            state.set(full, keys["trim"])
            state.set(report, keys["trim"])
            cache.store("trim", keys["trim"], {name: full, f"{stem}.json": report}, notes)

    def restore_trim() -> bool:
        meta = cache.meta("trim", keys["trim"])
        if not (cache.restore("trim", keys["trim"], name, full) and cache.restore("trim", keys["trim"], f"{stem}.json", report)):
            return False
        state.set(full, keys["trim"])
        state.set(report, keys["trim"])
        if meta and meta["notes"].get("fp_eighth"):
            print(meta["notes"]["fp_eighth"] + " (cached)", flush=True)
        return True

    ensure_unpacked()
    ensure_trim()
    hits = []
    if not config.convert:
        # (the disc's map is the trim's whole map)
        plain = "plain:" + keys["trim"]
        if not (cache.enabled and state.ok(target, plain)):
            clone(full, target)
            state.set(target, plain)
    else:
        # the container, then the disc's map (W1: the trim's whole map without the pixels and samples the container holds).
        # strip patches the container's xbox_file_length in place, so the strip step's output is the pair: the map and the
        # patched container (a hit restores both; the convert entry's container is the unpatched copy)
        pair = {name: target, f"{stem}.dcm": container}
        strip_names = list(pair)

        def strip_restore() -> bool:
            if not cache.has("strip", keys["strip"], strip_names):
                return False
            if not all(cache.restore("strip", keys["strip"], file, path) for file, path in pair.items()):
                return False
            state.set(target, keys["strip"])
            state.set(container, keys["strip"])
            return True

        if cache.enabled and state.ok(target, keys["strip"]) and state.ok(container, keys["strip"]):
            hits += ["convert", "strip"]
        elif strip_restore():
            hits += ["convert", "strip"]
        else:
            if cache.enabled and state.ok(container, keys["convert"]):
                hits.append("convert")
            elif cache.has("convert", keys["convert"]) and cache.restore("convert", keys["convert"], f"{stem}.dcm", container):
                state.set(container, keys["convert"])
                hits.append("convert")
            else:
                with cache.lock("convert", keys["convert"], f"{name} convert") if cache.enabled else contextlib.nullcontext():
                    if cache.has("convert", keys["convert"]) and cache.restore("convert", keys["convert"], f"{stem}.dcm", container):
                        state.set(container, keys["convert"])
                        hits.append("convert")
                    else:
                        container.unlink(missing_ok=True)
                        convert_args = config.map_convert_args(name)
                        if convert_args != config.convert_args:
                            print(f"make_disc: {name}: its own converter arguments: "
                                  f"{convert_args[len(config.convert_args):].strip()}", flush=True)
                        # (the stamp's inputs: the arguments this disc's maps were made with, as the unstripped TRIM_ARGS)
                        seconds["convert"] = run(
                            ["python3", "-I", config.converter, "convert", full, "-o", container,
                             f"--stamp-trim-args={config.trim_args}", f"--stamp-convert-args={config.convert_args}",
                             "--stamp-tag-cache-size", config.tag_cache_size, "--stamp-script-nodes", config.nodes]
                            + convert_args.split() + hv_arguments(convert_args, unpacked), f"{name}: convert")
                        state.set(container, keys["convert"])
                        cache.store("convert", keys["convert"], {f"{stem}.dcm": container})
            with cache.lock("strip", keys["strip"], f"{name} strip") if cache.enabled else contextlib.nullcontext():
                if strip_restore():
                    hits.append("strip")
                else:
                    target.unlink(missing_ok=True)
                    command = ["python3", "-I", config.converter, "strip", full, container, "-o", target]
                    if config.strip_mode == "0":
                        command.append("--keep")
                    seconds["strip"] = run(command, f"{name}: strip")
                    state.set(target, keys["strip"])
                    state.set(container, keys["strip"])
                    cache.store("strip", keys["strip"], pair)
    state.save()
    parts = []
    trim_ran = "trim" in outcome
    if trim_ran:
        parts.append(f"trim {outcome['trim']:.0f} s")
    if "convert" in seconds:
        parts.append(f"convert {seconds['convert']:.0f} s")
    if "strip" in seconds:
        parts.append(f"strip {seconds['strip']:.0f} s")
    if not cache.enabled:
        print(f"make_disc: {name}: converted, cache off ({', '.join(parts)})", flush=True)
    elif parts:
        reused = [step for step, hit in (("trim", not trim_ran), ("convert", "convert" in hits), ("strip", "strip" in hits)) if hit]
        print(f"make_disc: {name}: converted ({', '.join(parts)}" + (f"; {', '.join(reused)}: cache hit" if reused else "") + ")",
              flush=True)
    else:
        print(f"make_disc: {name}: cache hit", flush=True)


def stage(options) -> int:
    config = Config(options)
    if config.alias_note and config.cache.enabled:
        print(f"make_disc: {config.alias_note}", flush=True)
    state = State(config.build)
    for map_path in options.maps:
        stage_map(config, state, Path(map_path))
    return 0


def keys(options) -> int:
    options.no_cache = True
    config = Config(options)
    print(f"engine {config.engine}")
    if config.alias_note:
        print(config.alias_note)
    for map_path in options.maps:
        print(map_path, config.keys(Path(map_path)))
    return 0


# ---------- the cache's own commands

def human(count: float) -> str:
    return f"{count / 1e9:.2f} GB"


def stats(options) -> int:
    cache = Cache(True)
    per = {step: [0, 0] for step in STEPS}
    for step, entry, _ in cache.entries():
        per[step][0] += 1
        per[step][1] += sum(p.stat().st_size for p in entry.iterdir() if p.is_file())
    print(f"cache {cache.dir}")
    for step in STEPS:
        print(f"  {step:8s} {per[step][0]:5d} entries  {human(per[step][1])}")
    total = sum(size for _, size in per.values())
    print(f"  total    {human(total)} of the {human(cap_bytes())} cap (HALO_CONVERT_CACHE_GB; least recently used go first, "
          f"never one used in the last {KEEP_SECONDS // 3600} h)")
    return 0


def gc(options) -> int:
    cache = Cache(True)
    removed = cache.evict(cap_bytes(options.cap_gb))
    print(f"removed {human(removed)}; the cache holds {human(cache.total())}")
    return 0


def verify(options) -> int:
    cache = Cache(True)
    bad = 0
    for step, entry, meta in cache.entries():
        record = json.loads(meta.read_text())
        for name, found in record["files"].items():
            path = entry / name
            if not path.is_file() or path.stat().st_size != found["size"] or file_digest_always(path) != found["sha256"]:
                print(f"BAD {step}/{entry.name}/{name}")
                bad += 1
    print("every entry's files match their hashes" if not bad else f"{bad} bad files")
    return 1 if bad else 0


# ---------- importing what a disc or a build directory already holds, by stamp

def sources_word() -> int:
    sys.path.insert(0, str(TOOLS))
    from convert_map import stamp
    return stamp.sources_digest()


def stamp_words(trim_args: str, convert_args: str, size: int, nodes: int) -> list:
    sys.path.insert(0, str(TOOLS))
    from convert_map import stamp
    return stamp.words(trim_args, convert_args, size, nodes)


def read_options(folder: Path) -> dict:
    """a filed disc's options.txt: TRIM_ARGS, CONVERT_ARGS, tag cache size and script nodes (dcload_base.py's), or a
    --hardware disc's (build.py's --tag-cache-size)"""
    found = {}
    for line in (folder / "options.txt").read_text().splitlines():
        if line.startswith("--- "):
            break
        key, _, value = line.partition(": ")
        found[key.strip()] = value.strip()
    return found


def disc_recipe(folder: Path) -> tuple:
    options = read_options(folder)
    if "TRIM_ARGS" not in options:
        sys.exit(f"convert_cache: {folder}/options.txt names no TRIM_ARGS: not a recipe to import by")
    trim = options["TRIM_ARGS"]
    # (a note after the arguments, as a disc made from another's maps has: "--jobs 2 --effects-tier half (the maps are ...)")
    convert = options.get("CONVERT_ARGS", "").split(" (")[0]
    size = options.get("tag cache size")
    if size is None:
        found = re.search(r"--tag-cache-size (0x[0-9a-fA-F]+)", options.get("build.py", ""))
        size = found.group(1) if found else None
    if size is None:
        sys.exit(f"convert_cache: {folder}/options.txt names no tag cache size")
    return trim, convert, int(size, 0), int(options.get("script nodes", "256"))


def import_files(options, pairs: dict, trim_dir: Path = None) -> int:
    """pairs {map name: (container path, disc map path)}; with trim_dir, the trim's whole map and report too"""
    trim_args, convert_args, size, nodes = disc_recipe(Path(options.folder)) if options.folder else (
        os.environ["TRIM_ARGS"], os.environ.get("CONVERT_ARGS", ""), int(options.tag_cache_size, 0), 256)
    os.environ["TRIM_ARGS"], os.environ["CONVERT_ARGS"], os.environ["MAP_STRIP"] = trim_args, convert_args, "1"
    namespace = argparse.Namespace(build=str(ROOT / "build/dreamcast"), converter=str(TOOLS / "convert_map"), convert=True,
                                   tag_cache_size=str(size), no_cache=False, maps=[])
    config = Config(namespace)
    # (a base disc's maps carry the disc's stamp: under the alias that is the stamp they must have; else today's)
    want = config.alias_words if config.alias else stamp_words(trim_args, convert_args, size, nodes)
    if config.alias_note:
        print(config.alias_note)
    sys.path.insert(0, str(TOOLS))
    from convert_map import stamp
    imported = 0
    for name, (container, disc_map) in sorted(pairs.items()):
        have = stamp.of_container(container.read_bytes())
        if have != want:
            print(f"  {name}: its stamp {stamp.text_of(have) if have else 'none'} is not this recipe's {stamp.text_of(want)}: "
                  f"left out (the converter, the arguments or the tag cache differ from the disc's)")
            continue
        source = ROOT / "maps" / f"{name}.map"
        keys = config.keys(source)
        config.cache.store("convert", keys["convert"], {f"{name}.dcm": container})
        config.cache.store("strip", keys["strip"], {f"{name}.map": disc_map, f"{name}.dcm": container})
        line = "convert, strip"
        if trim_dir and (trim_dir / f"{name}.map").is_file() and (trim_dir / f"{name}.json").is_file():
            config.cache.store("trim", keys["trim"], {f"{name}.map": trim_dir / f"{name}.map", f"{name}.json": trim_dir / f"{name}.json"})
            line = "trim, convert, strip"
        print(f"  {name}: imported ({line}), source map {source.stat().st_size} bytes modified "
              f"{time.strftime('%Y-%m-%d %H:%M', time.localtime(source.stat().st_mtime))}")
        imported += 1
    print(f"imported {imported} of {len(pairs)} maps; the cache holds {human(config.cache.total())}")
    return 0


def import_build(options) -> int:
    build = Path(options.build_dir)
    stage_dir = Path(options.stage_dir) if options.stage_dir else build / "disc"
    trim_dir = Path(options.trim_dir) if options.trim_dir else build / "trim"
    pairs = {path.stem: (path, path.with_suffix(".map")) for path in sorted((stage_dir / "maps").glob("*.dcm"))}
    return import_files(options, pairs, trim_dir)


# (the CDI: DiscJuggler's, as mkdcdisc writes it: the tracks' sectors one after another, the data track's ISO 9660 in
# mode 2 form 1 sectors of 2336 bytes, 8 of subheader and then the 2048 of data)
SECTOR = 2336
DATA_AT = 8


def cdi_files(path: Path, wanted: str = "MAPS") -> dict:
    """the files of the CDI's /MAPS directory, {name: bytes}"""
    import mmap
    with open(path, "rb") as handle:
        data = mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ)
        found = data.find(b"\x01CD001\x01")
        if found < 0:
            sys.exit(f"convert_cache: {path} holds no ISO 9660 volume")
        pvd = found - DATA_AT                     # the primary volume descriptor's sector
        root_record = data[pvd + DATA_AT + 156: pvd + DATA_AT + 190]
        root_extent = struct.unpack_from("<I", root_record, 2)[0]
        # the root directory's sector is the one after the PVD's that holds a "." record naming the root's extent: that
        # gives the extent number of the PVD's own sector, and every other extent's place follows
        pvd_extent = None
        for sector in range(1, 64):
            at = pvd + sector * SECTOR + DATA_AT
            if struct.unpack_from("<I", data, at + 2)[0] == root_extent and data[at + 32:at + 34] == b"\x01\x00":
                pvd_extent = root_extent - sector
                break
        if pvd_extent is None:
            sys.exit("convert_cache: the CDI's root directory was not found")

        def offset(extent: int) -> int:
            return pvd + (extent - pvd_extent) * SECTOR

        def read(extent: int, size: int) -> bytes:
            out = bytearray()
            at = offset(extent)
            while len(out) < size:
                out += data[at + DATA_AT: at + DATA_AT + 2048]
                at += SECTOR
            return bytes(out[:size])

        def listing(extent: int, size: int) -> dict:
            block = read(extent, size)
            entries, at = {}, 0
            while at < len(block):
                length = block[at]
                if length == 0:
                    at = (at // 2048 + 1) * 2048
                    continue
                child, count = struct.unpack_from("<I", block, at + 2)[0], struct.unpack_from("<I", block, at + 10)[0]
                flags, nlen = block[at + 25], block[at + 32]
                name = block[at + 33:at + 33 + nlen].decode("latin-1").split(";")[0]
                if name not in ("\x00", "\x01"):
                    entries[name] = (child, count, bool(flags & 2))
                at += length
            return entries

        root_size = struct.unpack_from("<I", root_record, 10)[0]
        directory = listing(root_extent, root_size)
        match = next((k for k in directory if k.upper() == wanted.upper()), None)
        if match is None:
            sys.exit(f"convert_cache: the CDI has no /{wanted}")
        extent, size, _ = directory[match]
        return {name.lower().rstrip("."): read(child, count) for name, (child, count, folder) in listing(extent, size).items() if not folder}


def import_disc(options) -> int:
    folder = Path(options.folder)
    scratch = Path(os.environ.get("TMPDIR", "/tmp")) / f"convert-cache-import-{os.getpid()}"
    shutil.rmtree(scratch, ignore_errors=True)
    (scratch / "maps").mkdir(parents=True)
    print(f"reading {folder / 'halo.cdi'}")
    pairs = {}
    for name, content in cdi_files(folder / "halo.cdi").items():
        (scratch / "maps" / name).write_bytes(content)
    for path in sorted((scratch / "maps").glob("*.dcm")):
        pairs[path.stem] = (path, path.with_suffix(".map"))
    try:
        return import_files(options, pairs)
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    for name in ("stage", "keys"):
        sub = commands.add_parser(name)
        sub.add_argument("--build", required=True)
        sub.add_argument("--converter", required=True)
        sub.add_argument("--tag-cache-size", required=True)
        sub.add_argument("--convert", action="store_true")
        sub.add_argument("--no-cache", action="store_true")
        sub.add_argument("maps", nargs="+")
    commands.add_parser("stats")
    commands.add_parser("verify")
    sub = commands.add_parser("gc")
    sub.add_argument("--cap-gb", type=float, default=None)
    sub = commands.add_parser("import-build")
    sub.add_argument("build_dir")
    sub.add_argument("--trim-dir")
    sub.add_argument("--stage-dir")
    sub.add_argument("--folder", help="a filed disc's folder whose options.txt names the recipe")
    sub.add_argument("--tag-cache-size", default="0x544000")
    sub = commands.add_parser("import-disc")
    sub.add_argument("folder")
    sub.add_argument("--tag-cache-size", default="0x544000")
    options = parser.parse_args()
    return {"stage": stage, "keys": keys, "stats": stats, "gc": gc, "verify": verify, "import-build": import_build,
            "import-disc": import_disc}[options.command](options)


if __name__ == "__main__":
    sys.exit(main())
