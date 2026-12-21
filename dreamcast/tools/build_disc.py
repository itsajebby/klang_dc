#!/usr/bin/env python3
"""The builder (phase BLD, an internal note): a player's own Xbox Halo disc image to a Dreamcast disc.

    build_disc.py IMAGE --out DIR [--cdi | --gdi] [--jobs N]
    build_disc.py IMAGE --check                 # only the quick check of the image (the window's first answer)

IMAGE is the player's dump of their Xbox Halo disc: an XISO (extract-xiso's, *.iso / *.xiso), a full disc dump (redump's
.iso), or a folder holding the disc's files (its maps/ folder, or the .map files themselves). The builder:

  1. checks the image is the Xbox release the converter knows: the maps' SHA-256 against the table the builder carries
     (known_release in its recipe.json), with a plain message for a PC, Custom Edition or other map;
  2. copies the maps it needs out of the image into DIR's work folder (nothing else is read);
  3. converts each map with the shipping recipe's arguments (the playtest disc's: play_build.py --release --make-disc),
     in parallel, through the converter and make_disc.sh's own per-map code (convert_cache.py's stage_map: unpack,
     trim, convert, strip), not a second converter;
  4. writes the disc with the release program the builder carries (halo-stripped.elf: the one program, no map data in
     it) by mkdcdisc, as make_disc.sh does: DIR/"Halo Combat Evolved (Multiplayer Beta 0.1).cdi" (the version is in the name, 0.1 the first beta release), or the
     same name as a folder (disc.gdi and its tracks) with --gdi; a build of another release's disc stays beside it.

What it carries (its "payload", made by dreamcast/tools/builder/make_payload.py from a checkout and a release build):
the converter's tree, the host tools the converter would otherwise compile (prebuilt), the program, mkdcdisc, and
recipe.json (the arguments, the maps, the known release's hashes). None of Halo's data.

The work folder (DIR/halo-dc-work) keeps each finished map: a build that stops (an error, a closed window) picks up
where it was when run again. It is removed after a disc is made (--keep-work keeps it).

--progress json prints machine lines ("@@ {...}") for the window (builder/gui_tk.py, the macOS app's window).
"""

import argparse
import calendar
import hashlib
import json
import os
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
# (the name of every disc KLANG! builds: IP.BIN's software name, the whole 43 characters; the ISO volume label is cut to 32 and
# sanitised by mkdcdisc: HALO__COMBAT_EVOLVED__MULTIPLAYE; the user, 2026-12-19)
def disc_title(release: str = None) -> str:
    """the disc's name, which follows the release version (MAJOR.MINOR, 0.1 the first beta release): "Halo: Combat Evolved (Multiplayer
    Beta 0.1)" (the user, 2026-12-19 and 12-20)"""
    import re
    version = re.sub(r"[^0-9.]", "", release or "") or "0.1"
    return f"Halo: Combat Evolved (Multiplayer Beta {version})"


def disc_stem(title: str) -> str:
    """the disc's file (or folder) name: the title without the characters a file name cannot hold on macOS, Windows and Linux
    (the colon first): "Halo Combat Evolved (Multiplayer Beta 0.1)"; the version is in the name, so a release's disc has its own"""
    import re
    return re.sub(r'[<>:"/\\|?*\x00-\x1f]', "", title).strip().rstrip(". ")
FROZEN = bool(getattr(sys, "frozen", False))
# port: the disc art (the cover 0GDTEX.PVR for GD Menu and openMenu, and its sort-order entry) is off in 0.1 (the user, 2026-12-21: "remove the art
# bake for v0.1, I need to do more research on how that process works for openmenu/gdmenu"); the code stays (gdtex.py) behind this one switch
# for 0.2. Off: no 0GDTEX.PVR and no sort entry on the disc, --cover is hidden and ignored, a cover path left in the windows' settings is never read
DISC_ART = False
PROGRESS = "@@ "


# ---------- the converter's child processes (convert_cache.py runs "python3 -I SCRIPT ..."; here, this program)

def child_main(arguments: list) -> int:
    """--child SCRIPT ARGS...: run one of the converter's scripts as `python3 -I SCRIPT ARGS` would, in this interpreter,
    with no git and no C compiler on the machine: git's questions get no answer (the converter's main_checkout() is then
    its own tree), and a compile is refused (the builder carries the tools prebuilt)"""
    import runpy
    script = arguments[0]
    real_run = subprocess.run

    def run(command, *args, **kwargs):
        words = command if isinstance(command, (list, tuple)) else [command]
        program = os.path.basename(str(words[0])) if words else ""
        if program in ("git", "git.exe"):
            return subprocess.CompletedProcess(words, 1, "" if kwargs.get("text") or kwargs.get("universal_newlines") else b"",
                                               "" if kwargs.get("text") else b"")
        if program in ("cc", "gcc", "clang", "ninja", "sh-elf-gcc", "sh-elf-ld"):
            raise RuntimeError(f"builder: the converter asked to run {program} ({' '.join(map(str, words))[:200]}): "
                               "the builder's prebuilt tool is missing or older than its source")
        return real_run(command, *args, **kwargs)

    subprocess.run = run
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(line_buffering=True)
        except (AttributeError, ValueError):
            pass
    sys.argv = [script] + arguments[1:]
    if os.path.basename(os.path.normpath(script)) == "convert_map" and os.environ.get("HALO_BUILDER_HV"):
        # (the visibility bakes: the HVIS plug-in's cache filled from the builder's carried results, builder/hv_pack.py)
        sys.path.insert(0, os.path.dirname(os.path.normpath(script)))
        sys.path.insert(0, str(HERE / "builder"))
        import hv_pack
        hv_pack.install(Path(os.environ["HALO_BUILDER_HV"]), Path(os.environ["HALO_BUILDER_HV_REGION"]),
                        os.environ.get("HALO_BUILDER_HV_VERSION"))
    runpy.run_path(script, run_name="__main__")
    return 0


def interpreter() -> list:
    """the command that runs this file's --child / --worker in a fresh process"""
    if FROZEN:
        return [sys.executable]
    return [sys.executable, "-u", str(Path(__file__).resolve())]


# ---------- one map's conversion, in its own process (--worker)

def worker_main(arguments: list) -> int:
    """--worker JOB.json: one map through convert_cache.py's stage_map, the make_disc.sh step"""
    job = json.loads(Path(arguments[0]).read_text())
    tree = Path(job["tree"])
    tools = tree / "dreamcast/tools"
    for name, value in job["env"].items():
        if value is None:
            os.environ.pop(name, None)
        else:
            os.environ[name] = value
    sys.path.insert(0, str(tools))
    if sys.platform == "win32" and "fcntl" not in sys.modules:
        # (convert_cache.py locks cache entries with flock; each worker here has its own map, so a lock is never contended)
        import types
        stub = types.ModuleType("fcntl")
        stub.LOCK_EX, stub.LOCK_NB, stub.LOCK_UN = 2, 4, 8
        stub.flock = lambda handle, operation: None
        sys.modules["fcntl"] = stub
    import convert_cache
    convert_cache.main_checkout = lambda: tree

    def run(command, label, quiet=False):
        words = [str(word) for word in command]
        if words[:2] == ["python3", "-I"]:
            words = interpreter() + ["--child"] + words[2:]
        step = label.rsplit(": ", 1)[-1]
        print(f"{PROGRESS}{json.dumps({'event': 'step', 'map': job['name'], 'step': step})}", flush=True)
        started = time.time()
        result = subprocess.run(words, stdout=subprocess.DEVNULL if quiet else None, cwd=str(tree))
        if result.returncode:
            sys.exit(f"make_disc: {label} failed (exit {result.returncode})")
        return time.time() - started

    convert_cache.run = run
    options = argparse.Namespace(build=job["build"], converter=str(tools / "convert_map"), convert=True,
                                 tag_cache_size=job["tag_cache_size"], no_cache=False, maps=[job["source"]])
    config = convert_cache.Config(options)
    state = convert_cache.State(config.build)
    convert_cache.stage_map(config, state, Path(job["source"]))
    return 0


# ---------- the connection (task SPE: serial PPP, experimental)

SERIAL_PPP_RATES = (115200, 230400, 781250, 1562500)   # (an internal note: the rates the console has)


def network_text_with_serial(text: str, rate: int, flow: bool) -> str:
    """the disc's network.txt with the player's connection: rate 0 (the broadband adapter) leaves it as the payload made it;
    a rate names serial PPP (experimental), and the console probes no adapter then"""
    if not rate:
        return text
    if rate not in SERIAL_PPP_RATES:
        raise Failure(f"Serial PPP rate {rate} is not one the console has: {', '.join(map(str, SERIAL_PPP_RATES))}.")
    lines = [line for line in text.splitlines() if not line.strip().startswith("network.serial_ppp")]
    lines.append(f"network.serial_ppp = {rate}")
    if flow:
        lines.append("network.serial_ppp_flow = 1")
    return "\n".join(lines) + "\n"


# ---------- the payload: what the builder carries

def default_payload() -> Path:
    if os.environ.get("HALO_BUILDER_PAYLOAD"):
        return Path(os.environ["HALO_BUILDER_PAYLOAD"])
    if FROZEN:
        base = Path(getattr(sys, "_MEIPASS", Path(sys.executable).parent))
        for place in (base / "payload", Path(sys.executable).parent / "payload",
                      Path(sys.executable).parent.parent / "Resources/payload"):
            if (place / "recipe.json").is_file():
                return place
    # (the macOS app: Resources/tools/build_disc.py beside Resources/payload; a checkout: build/builder-payload)
    for place in (HERE.parent / "payload", HERE / "payload", HERE.parents[1] / "build/builder-payload"):
        if (place / "recipe.json").is_file():
            return place
    return HERE.parents[1] / "build/builder-payload"


class Failure(Exception):
    """a failure in words a player understands"""


def executable(path: Path) -> Path:
    if sys.platform == "win32" and not path.suffix:
        return path.with_suffix(".exe")
    return path


# ---------- reading the player's disc

XBOX_VERSION, PC_VERSION, CE_VERSION = 5, 7, 609


class Source:
    """the maps of a disc image or a folder: names (lower case) and a copy-out"""

    def __init__(self, path: Path):
        self.path = Path(path)
        self.image = None
        self.folder = None
        if not self.path.exists():
            raise Failure(f"Nothing is at {self.path}.")
        if self.path.is_dir():
            maps = self.path / "maps" if (self.path / "maps").is_dir() else self.path
            self.folder = maps
            self.entries = {p.name.lower(): p for p in maps.iterdir() if p.suffix.lower() == ".map" and p.is_file()}
        else:
            sys.path.insert(0, str(HERE / "builder"))
            import xiso
            try:
                self.image = xiso.Image(self.path)
            except xiso.NotXbox:
                low = self.path.suffix.lower()
                hint = (" It looks like a compressed archive: extract the .iso from it first." if low in (".7z", ".zip", ".rar")
                        else " A CSO/CCI/compressed image must be turned back into a plain .iso first." if low in (".cso", ".cci", ".chd")
                        else "")
                raise Failure(f"{self.path.name} is not an Xbox disc image the builder can read.{hint}")
            self.entries = {name.lower(): value for name, value in self.image.files("maps").items()}
            if not self.entries:
                raise Failure(f"{self.path.name} is an Xbox disc image, but it has no maps folder: is it Halo?")

    def size(self, name: str) -> int:
        entry = self.entries[name]
        return entry.stat().st_size if self.folder else entry[1]

    def copy(self, name: str, destination: Path) -> None:
        entry = self.entries[name]
        if self.folder:
            shutil.copyfile(entry, destination)
        else:
            self.image.copy(entry[0], entry[1], destination)

    def head(self, name: str) -> bytes:
        entry = self.entries[name]
        if self.folder:
            with open(entry, "rb") as handle:
                return handle.read(8)
        return self.image.read_at(self.image.base + entry[0] * 2048, 8)


def sha256_of(path: Path) -> str:
    import hashlib
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 22), b""):
            digest.update(block)
    return digest.hexdigest()


def describe_map(head: bytes) -> str:
    import struct
    if len(head) < 8 or head[:4] not in (b"daeh", b"head"):
        return "not a Halo map file"
    version = struct.unpack_from("<I", head, 4)[0]
    return {XBOX_VERSION: "an Xbox Halo map", PC_VERSION: "a Halo PC map (Gearbox's port), not the Xbox disc's",
            CE_VERSION: "a Halo Custom Edition map, not the Xbox disc's"}.get(version, f"a Halo map of version {version}")


def check(options, say) -> None:
    """the window's first answer, in a second or two: the image is the known release (every map there, an Xbox map, the
    right size). The build still checks every byte (read_maps' SHA-256) before it converts anything."""
    recipe_path = Path(options.payload) / "recipe.json"
    if not recipe_path.is_file():
        raise Failure(f"The builder is incomplete: {recipe_path} is missing.")
    known = json.loads(recipe_path.read_text())["known_release"]
    source = Source(Path(options.image))
    image = Path(options.image).name
    missing = sorted(n for n in known["maps"] if n not in source.entries)
    if len(missing) == len(known["maps"]):
        raise Failure(f"{image} has none of Halo's maps: is it a dump of the Xbox Halo disc?")
    if missing:
        raise Failure(f"{image} lacks {', '.join(missing)}: it is not a whole Xbox Halo disc.")
    for name, want in sorted(known["maps"].items()):
        kind = describe_map(source.head(name))
        if kind != "an Xbox Halo map":
            raise Failure(f"{name} in {image} is {kind}. The builder needs the original Xbox disc of {known['title']}.")
        if source.size(name) != want["size"]:
            raise Failure(f"{name} in {image} is not {known['title']}'s: the builder knows that release only "
                          f"({known['region']}). A modded map, another region or a damaged dump does not match.")
    if source.image:
        source.image.close()
    region = known["region"].rsplit(", ", 1)[-1]
    short = f"{known['title'].split(':')[0]} ({ {'NTSC-U': 'USA', 'NTSC-J': 'Japan', 'PAL': 'Europe'}.get(region, region) })"
    say({"event": "checked", "title": known["title"], "region": known["region"], "short": short, "maps": len(known["maps"])})


# ---------- the build

class Build:
    def __init__(self, options, say):
        self.options = options
        self.say = say                       # say(event dict): the CLI prints it, the window draws it
        self.payload = Path(options.payload).resolve()
        recipe_path = self.payload / "recipe.json"
        if not recipe_path.is_file():
            raise Failure(f"The builder is incomplete: {recipe_path} is missing.")
        self.recipe = json.loads(recipe_path.read_text())
        self.out = Path(options.out).resolve()
        self.work = self.out / "halo-dc-work"
        self.cancelled = threading.Event()
        self.processes = set()

    def log(self, text: str) -> None:
        self.say({"event": "log", "text": text})

    # (1) and (2): the image's maps, checked, copied out
    def read_maps(self, wanted: list = None) -> dict:
        """wanted: the maps to convert (default: the recipe's, or --only's)"""
        source = Source(Path(self.options.image))
        known = self.recipe["known_release"]
        names = [f"{m}.map" for m in (wanted if wanted is not None else self.wanted())]
        # (the first-person atlases are baked from one map's weapons (recipe "fp"): it is read even when not converted)
        scene_map = self.recipe.get("fp", {}).get("scene_map")
        if scene_map and f"{scene_map}.map" not in names:
            names.append(f"{scene_map}.map")
        # (and each sky from one of the maps that hold it (recipe "sky_maps"), so the skies are drawn whatever is converted)
        # (always the first of them, as the payload's own run drew it: two maps' copies of a sky may differ)
        for holders in self.recipe.get("sky_maps", {}).values():
            if holders and f"{holders[0]}.map" not in names:
                names.append(f"{holders[0]}.map")
        missing = [n for n in names if n not in source.entries]
        if missing:
            raise Failure(f"{Path(self.options.image).name} lacks {', '.join(missing)}: it is not a whole Xbox Halo disc.")
        xbox = self.work / "xbox"
        xbox.mkdir(parents=True, exist_ok=True)
        found = {}
        total = sum(source.size(n) for n in names)
        done = 0
        for name in names:
            if self.cancelled.is_set():
                raise Failure("Stopped.")
            want = known["maps"][name]
            head = source.head(name)
            kind = describe_map(head)
            if kind != "an Xbox Halo map":
                raise Failure(f"{name} in {Path(self.options.image).name} is {kind}. The builder needs the original Xbox "
                              f"disc of {known['title']}.")
            destination = xbox / name
            if not (destination.is_file() and destination.stat().st_size == want["size"] and sha256_of(destination) == want["sha256"]):
                self.say({"event": "step", "map": name[:-4], "step": "copy"})
                partial = destination.with_suffix(".part")
                source.copy(name, partial)
                os.replace(partial, destination)
                if destination.stat().st_size != want["size"] or sha256_of(destination) != want["sha256"]:
                    raise Failure(f"{name} in {Path(self.options.image).name} is not {known['title']}'s: the builder knows "
                                  f"that release only ({known['region']}). A modded map, another region or a damaged dump "
                                  f"does not match.")
            done += want["size"]
            self.say({"event": "read", "done": done, "total": total})
            found[name[:-4]] = destination
        if source.image:
            source.image.close()
        self.log(f"The disc is {known['title']} ({known['region']}): all {len(names)} maps match.")
        return found

    # (3) the tree the converter runs in, writable, made from the payload
    def prepare_tree(self) -> Path:
        tree = self.work / "tree"
        stamp = tree / ".payload"
        identity = self.recipe.get("payload_id", "")
        if not (stamp.is_file() and stamp.read_text() == identity):
            shutil.rmtree(tree, ignore_errors=True)
            shutil.copytree(self.payload / "tree", tree)
            stamp.write_text(identity)
        # (the prebuilt host tools and the schema cache: newer than their sources, so nothing is compiled.
        # The converter rebuilds a tool when its file is older than a source's, and a payload's file times are not
        # to be trusted: an installer may store them in the wrong time zone, a copy may keep a time a few hours ahead
        # (a Windows PC: the first-person textures failed asking for cc, 2026-12-20). So every file of the tree that is not
        # a prebuilt tool is no newer than an hour ago, and the tools are made now: always, also in a tree a
        # previous run made)
        now = time.time()
        prebuilt = {(tree / relative).resolve() for relative in self.recipe["prebuilt"]}
        limit = now - 3600
        for folder, _, names in os.walk(tree):
            for name in names:
                path = Path(folder) / name
                try:
                    if path.resolve() not in prebuilt and path.stat().st_mtime > limit:
                        os.utime(path, (limit, limit))
                except OSError:
                    pass
        for relative in self.recipe["prebuilt"]:
            path = tree / relative
            if path.exists():
                os.utime(path, (now, now))
                if not relative.endswith(".json"):
                    os.chmod(path, 0o755)
        # (fp_unseen.py's library: compiled once into the system's temporary folder by its own rule; the builder's copy)
        import tempfile
        native = self.payload / "native/halo_fp_unseen"
        if native.is_dir():
            target = Path(tempfile.gettempdir()) / "halo_fp_unseen"
            target.mkdir(parents=True, exist_ok=True)
            for library in native.iterdir():
                if not (target / library.name).exists():
                    shutil.copy2(library, target / library.name)
        return tree

    def environment(self, tree: Path) -> dict:
        recipe = self.recipe
        env = {"TRIM_ARGS": recipe["trim_args"], "CONVERT_ARGS": recipe["convert_args"], "MAP_STRIP": recipe.get("strip", "1"),
               "TRIM_SCRIPT_NODES": str(recipe.get("script_nodes", 256)),
               "HALO_CONVERT_CACHE": str(self.work / "cache"), "HALO_CONVERT_ALIAS": "off",
               "HALO_DC_NETWORK": "1" if recipe.get("network") else None,
               "HALO_DC_DISC": recipe.get("disc_mode") or None, "HALO_DC_FIXED_RAISE": None,
               "HALO_SKY_DIR": None, "DCLOAD_BASE_DIR": None,
               "HALO_BUILDER_HV": str(self.payload / "hv.bin") if (self.payload / "hv.bin").is_file() else None,
               "HALO_BUILDER_HV_REGION": str(executable(tree / "build/hv_region")),
               "HALO_BUILDER_HV_VERSION": self.recipe.get("hv_version"),
               # (the searches' results, carried: convert_map/results.py; the user's rule, 2026-12-02)
               "HALO_RESULTS": str(self.payload / "results.json.bz2") if (self.payload / "results.json.bz2").is_file() else None}
        for name, value in recipe.get("convert_args_per_map", {}).items():
            env[f"CONVERT_ARGS_{name}"] = value
        return env

    # (2b) the first-person redesigns' atlases, baked from the player's own map (builder/fp_pack.py; the maintainer's pick,
    # 2026-12-02): the converter's trim reads them from its tree's convert_map/fp_redesign, as the port's are committed
    def atlases(self, tree: Path, sources: dict) -> None:
        fp = self.recipe.get("fp")
        if not fp or not (tree / "dreamcast/tools/builder/fp/recipes.json").is_file() or getattr(self.options, "no_atlases", False):
            # (--no-atlases, development: the converter bakes them itself, convert_map/fp_redesign.atlas_file)
            return
        target = tree / "dreamcast/tools/convert_map/fp_redesign"
        names = sorted(fp["weights"], key=lambda n: -fp["weights"][n])
        pending = [n for n in names if not (target / n).is_file()]
        if not pending:
            return
        tools = tree / "dreamcast/tools"
        script = tools / "builder/fp_pack.py"
        work = self.work / "fp"
        unpacked = work / "map"
        source = sources[fp["scene_map"]]
        if not (unpacked / source.name).is_file():
            unpacked.mkdir(parents=True, exist_ok=True)
            self.child(interpreter() + ["--child", str(tools / "unpack_map.py"), str(unpacked), str(source)], tree)
        common = ["--map", str(unpacked / source.name), "--out", str(target),
                  "--scenes", str(work / "scenes"), "--python", json.dumps(interpreter() + ["--child"])]
        self.log(f"Baking the first-person textures from your disc ({len(pending)} of {len(names)}), "
                 f"{self.options.jobs} at a time.")
        self.child(interpreter() + ["--child", str(script), "bake", "--scenes-only"] + common, tree)
        running = []
        done = len(names) - len(pending)
        while pending or running:
            if self.cancelled.is_set():
                raise Failure("Stopped. Run it again to carry on: the textures already made are kept.")
            while pending and len(running) < self.options.jobs:
                name = pending.pop(0)
                process = subprocess.Popen(interpreter() + ["--child", str(script), "bake", "--only", name, "--jobs", "1"]
                                           + common, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                           cwd=str(tree), env=child_environment(), **own_group())
                self.processes.add(process)
                running.append((name, process))
            for name, process in list(running):
                if process.poll() is None:
                    continue
                running.remove((name, process))
                self.processes.discard(process)
                output = process.stdout.read()
                if process.returncode or not (target / name).is_file():
                    raise Failure(f"The first-person texture {name} could not be made: {output.strip()[-400:]}")
                done += 1
                self.say({"event": "log", "text": f"first-person texture {done} of {len(names)}: {name}"})
            time.sleep(0.5)

    # (2c) the skies, drawn from the player's own maps (sky_soft.py; the user's pick, 2026-12-02): every file the
    # converter's sky reads, into the tree's maps/sky, one map a sky model, the maps at once
    def skies(self, tree: Path, sources: dict) -> None:
        # (one map a sky model, the first the image has of those that hold it; whatever maps are converted, the skies are
        # all drawn, so a map's conversion never goes without its sky)
        names = []
        for model, holders in sorted(self.recipe.get("sky_maps", {}).items()):
            found = holders[0] if holders and holders[0] in sources else None
            if found is None:
                raise Failure(f"No map of your disc has the sky {model}.")
            if found not in names:
                names.append(found)
        done = tree / "maps/sky/.drawn"
        if not names or (done.is_file() and done.read_text().split() == names):
            return
        tools = tree / "dreamcast/tools"
        unpacked = self.work / "sky"
        unpacked.mkdir(parents=True, exist_ok=True)
        self.log(f"Drawing the skies from your disc ({len(names)}).")
        running = []
        pending = list(names)
        while pending or running:
            if self.cancelled.is_set():
                raise Failure("Stopped. Run it again to carry on.")
            while pending and len(running) < self.options.jobs:
                name = pending.pop(0)
                source = sources[name]
                if not (unpacked / source.name).is_file():
                    self.child(interpreter() + ["--child", str(tools / "unpack_map.py"), str(unpacked), str(source)], tree)
                process = subprocess.Popen(interpreter() + ["--child", str(tools / "sky_soft.py"), str(unpacked / source.name),
                                                            "--out", str(tree / "maps/sky")],
                                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, cwd=str(tree),
                                           env=child_environment(), **own_group())
                self.processes.add(process)
                running.append((name, process))
            for name, process in list(running):
                if process.poll() is None:
                    continue
                running.remove((name, process))
                self.processes.discard(process)
                output = process.stdout.read()
                if process.returncode:
                    raise Failure(f"The sky of {name} could not be drawn: {output.strip()[-400:]}")
                self.say({"event": "log", "text": output.strip()})
            time.sleep(0.2)
        done.write_text(" ".join(names) + "\n")

    def child(self, command: list, tree: Path) -> None:
        result = subprocess.run(command, capture_output=True, text=True, cwd=str(tree), env=child_environment())
        if result.returncode:
            raise Failure(f"{' '.join(command[-3:])} failed: {(result.stdout + result.stderr).strip()[-400:]}")

    # (3) every map, in parallel
    def convert(self, tree: Path, sources: dict) -> dict:
        recipe = self.recipe
        weights = recipe.get("weights", {})
        order = sorted(sources, key=lambda m: -weights.get(m, sources[m].stat().st_size / 1e6))
        jobs = max(1, min(self.options.jobs, len(order)))
        self.say({"event": "start", "maps": [{"name": m, "weight": weights.get(m, 1.0)} for m in order], "jobs": jobs})
        results = {}
        pending = list(order)
        running = {}
        lock = threading.Lock()
        started_at = time.time()
        finished = {}
        total_weight = sum(weights.get(m, 1.0) for m in order)
        failure = []

        def watch(name, process, began):
            for raw in process.stdout:
                line = raw.rstrip("\n")
                if line.startswith(PROGRESS):
                    try:
                        self.say(json.loads(line[len(PROGRESS):]))
                    except ValueError:
                        self.log(line)
                elif line:
                    self.say({"event": "log", "text": line, "map": name})
            code = process.wait()
            with lock:
                running.pop(name, None)
                self.processes.discard(process)
                staged = self.work / "build" / name / "disc/maps"
                if code == 0 and (staged / f"{name}.map").is_file() and (staged / f"{name}.dcm").is_file():
                    results[name] = staged
                    finished[name] = time.time() - began
                    self.say({"event": "step", "map": name, "step": "done", "seconds": round(time.time() - began, 1)})
                elif not self.cancelled.is_set():
                    failure.append(name)
                    self.say({"event": "step", "map": name, "step": "failed"})

        while pending or running:
            with lock:
                if failure or self.cancelled.is_set():
                    pending.clear()
                while pending and len(running) < jobs:
                    name = pending.pop(0)
                    job = {"name": name, "tree": str(tree), "source": str(sources[name]),
                           "build": str(self.work / "build" / name), "tag_cache_size": recipe["tag_cache_size"],
                           "env": self.environment(tree)}
                    (self.work / "jobs").mkdir(parents=True, exist_ok=True)
                    job_file = self.work / "jobs" / f"{name}.json"
                    job_file.write_text(json.dumps(job))
                    self.say({"event": "step", "map": name, "step": "begin"})
                    process = subprocess.Popen(interpreter() + ["--worker", str(job_file)], stdout=subprocess.PIPE,
                                               stderr=subprocess.STDOUT, text=True, bufsize=1, cwd=str(tree),
                                               env=child_environment(), **own_group())
                    self.processes.add(process)
                    running[name] = time.time()
                    threading.Thread(target=watch, args=(name, process, time.time()), daemon=True).start()
                # (the time left: each map's expected seconds (the recipe's, from the machine that made the payload) scaled
                # by how this machine has done so far, shared among the workers)
                factor = (sum(finished.values()) / sum(weights.get(n, 1.0) for n in finished)) if finished else 1.0
                now = time.time()
                remaining = sum(weights.get(n, 1.0) * factor for n in pending)
                under_way = [max(0.0, weights.get(n, 1.0) * factor - (now - began)) for n, began in running.items()]
                seconds_left = max(max(under_way, default=0.0), (remaining + sum(under_way)) / jobs) + 60
                fraction = 1 - (remaining + sum(under_way)) / (total_weight * factor) if total_weight else 1.0
                self.say({"event": "eta", "fraction": round(max(0.0, min(1.0, fraction)), 4),
                          "seconds_left": round(seconds_left), "elapsed": round(now - started_at)})
            time.sleep(1.0)
        if self.cancelled.is_set():
            raise Failure("Stopped. Run it again to carry on: the maps already made are kept.")
        if failure:
            raise Failure(f"{', '.join(failure)} could not be converted. The log above says why; the work folder "
                          f"{self.work} keeps what was made.")
        return results

    def make_cover(self):
        """the player's picture as the disc's GD Menu cover (0GDTEX.PVR), made before any map so a bad picture fails at once;
        None without --cover (the disc is then exactly as before); None always while DISC_ART is off"""
        if not self.options.cover:
            return None
        if not DISC_ART:
            self.log("Disc art is not in this release: the picture is ignored.")
            return None
        sys.path.insert(0, str(HERE / "builder"))
        import gdtex
        try:
            data = gdtex.cover(self.options.cover, self.options.cover_fit)
        except (OSError, ValueError, gdtex.CoverError) as error:
            raise Failure(f"The disc art could not be used: {error}")
        self.log(f"Disc art: {Path(self.options.cover).name} ({self.options.cover_fit}), GD Menu's cover 0GDTEX.PVR.")
        return data

    # (4) the disc
    def write_disc(self, staged: dict) -> Path:
        recipe = self.recipe
        stage = self.work / "disc"
        shutil.rmtree(stage, ignore_errors=True)
        (stage / "maps").mkdir(parents=True)
        for name, folder in staged.items():
            for suffix in (".map", ".dcm"):
                link_or_copy(folder / f"{name}{suffix}", stage / "maps" / f"{name}{suffix}", files=True)
        for name, text in recipe.get("extra_files", {}).items():
            if name == "network.txt":
                text = network_text_with_serial(text, getattr(self.options, "serial_ppp", 0),
                                                getattr(self.options, "serial_ppp_flow", False))
            (stage / name).write_bytes(text.encode("utf-8"))     # (bytes: text mode would write \r\n on Windows; the disc is the same on every system)
        if getattr(self, "cover", None):
            (stage / "0GDTEX.PVR").write_bytes(self.cover)     # (GD Menu and openMenu read it from the disc's root)
        serial = []
        if recipe.get("disc_mode") == "network_mp":
            # (make_disc.sh: the network disc's maps as one number, `cksum ./*.map ./*.dcm | cksum`; its serial HALO-NET)
            (stage / "maps_hash.txt").write_bytes(f"{maps_hash(stage / 'maps'):08x}\n".encode())
            serial = ["-s", "HALO-NET"]
        mkdcdisc = executable(self.payload / "bin/mkdcdisc")
        program = self.payload / "program/halo-stripped.elf"
        title = self.options.title or disc_title(self.recipe.get("release"))
        temp = self.work / "mkdcdisc-temp"
        temp.mkdir(exist_ok=True)
        # (the player's disc from the last build stays until the new one is whole: written beside it, then swapped in; phase UPD)
        if self.options.gdi:
            folder = self.out / "halo-gdi.new"       # (written here, then renamed to the disc's name when whole)
            shutil.rmtree(folder, ignore_errors=True)
            folder.mkdir(parents=True)
            output = folder / "disc.gdi"
            command = [str(mkdcdisc), "--no-banner", "-q", "--allow-overwrite", "-F", "gdi", "--gdi-truncate"]
        else:
            output = self.out / "halo.new.cdi"
            command = [str(mkdcdisc), "--no-banner", "-q", "--allow-overwrite"]
        # port: the disc is the same bytes on every system (the user's PC test, 2026-12-21: Windows and Linux CDIs differed in three ways).
        # The file order is one fixed list (a sort file: weights, the highest first on the disc), not the directory's enumeration order
        # (NTFS, ext4 and APFS each list files in their own); the dates are the payload's, in UTC (SOURCE_DATE_EPOCH, TZ, -r: the
        # image carries the build time, in the local zone, otherwise); the output is named relative to the run's folder (a CDI stores the
        # path it was given)
        release_date = disc_date(recipe)
        order = self.work / "disc.sort"
        order.write_bytes(sort_list(stage).encode("utf-8"))
        command += ["--temp-dir", str(temp), "-e", str(program)] + serial + ["-D", str(stage), "-n", title, "-a", "HALO PORT",
                                                                          "-r", release_date.strftime("%Y%m%d"), "-S", str(order),
                                                                          "-o", str(output.relative_to(self.out))]
        env = child_environment()
        env["TZ"] = "UTC0"
        env["SOURCE_DATE_EPOCH"] = str(calendar.timegm(release_date.timetuple()))
        self.say({"event": "step", "map": "", "step": "disc"})
        self.log("Writing the disc image (a few minutes)...")
        result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=env, cwd=self.out)
        if result.returncode or not output.is_file():
            if self.options.gdi:
                shutil.rmtree(output.parent, ignore_errors=True)
            else:
                output.unlink(missing_ok=True)
            raise Failure(f"Writing the disc image failed:\n{result.stdout.strip()[-2000:]}")
        shutil.rmtree(temp, ignore_errors=True)
        if self.options.gdi:
            final = self.out / disc_stem(title)
            shutil.rmtree(final, ignore_errors=True)
            os.replace(output.parent, final)
            return final / "disc.gdi"
        final = self.out / (disc_stem(title) + ".cdi")
        os.replace(output, final)
        return final

    def wanted(self) -> list:
        return [m for m in self.recipe["maps"] if not self.options.only or m in self.options.only.split(",")]

    # (5) the player's built maps, kept for the next build (the maintainer, 2026-12-02: an update rebuilds only the maps whose
    # inputs changed). OUT/halo-dc-maps: each map's .map and .dcm and manifest.json, {map: {"key", "files": {name:
    # sha256}}}. A map's key is the payload's every input to the conversion (the converter's tree, its prebuilt tools,
    # the carried results and visibility bakes, the recipe's map arguments) and the map's own release hash: a new
    # payload with the same converter (a new program only) keeps every map; any change to the converter rebuilds every
    # map, so the maps on a disc are always one build's. A store that fails its check (a file missing or changed, the
    # manifest unreadable) is thrown away whole: a full rebuild, never a mix
    def maps_key(self) -> str:
        digest = hashlib.sha256()
        recipe = self.recipe
        fields = {name: recipe.get(name) for name in ("trim_args", "convert_args", "convert_args_per_map", "tag_cache_size",
                                                      "script_nodes", "strip", "sky_maps", "hv_version")}
        digest.update(json.dumps(fields, sort_keys=True).encode())
        # port: the key is the same on every system (2026-12-21): paths as posix, and the compiled helpers (a system's own binaries of the
        # sources that are hashed: the tree's prebuilt tools, fp_unseen's library) left out
        compiled = {(self.payload / "tree" / r).resolve() for r in recipe.get("prebuilt", []) if not r.endswith(".json")}
        for top in ("tree", "native"):
            base = self.payload / top
            for path in sorted(p for p in base.rglob("*") if p.is_file()) if base.is_dir() else ():
                if "__pycache__" in path.parts or path.resolve() in compiled or path.suffix in (".so", ".dll", ".dylib", ".exe"):
                    continue
                digest.update(path.relative_to(self.payload).as_posix().encode() + b"\0" + sha256_of(path).encode())
        for name in ("results.json.bz2", "hv.bin"):
            if (self.payload / name).is_file():
                digest.update(name.encode() + b"\0" + sha256_of(self.payload / name).encode())
        return digest.hexdigest()

    def map_key(self, base: str, name: str) -> str:
        known = self.recipe["known_release"]["maps"][f"{name}.map"]
        return hashlib.sha256(f"{base} {name} {known['sha256']}".encode()).hexdigest()

    def store(self) -> tuple:
        """(the store's folder, its manifest): checked, or emptied"""
        folder = self.out / "halo-dc-maps"
        manifest_path = folder / "manifest.json"
        manifest = {}
        if getattr(self.options, "full", False):
            shutil.rmtree(folder, ignore_errors=True)
        elif manifest_path.is_file():
            try:
                manifest = json.loads(manifest_path.read_text())
                for name, entry in manifest.items():
                    for file, digest in entry["files"].items():
                        if sha256_of(folder / file) != digest:
                            raise ValueError(file)
            except (ValueError, KeyError, OSError, TypeError, AttributeError) as problem:
                self.log(f"The maps kept from the last build do not check out ({problem}): every map is built again.")
                shutil.rmtree(folder, ignore_errors=True)
                manifest = {}
        elif folder.exists():
            shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir(parents=True, exist_ok=True)
        return folder, manifest

    def keep(self, folder: Path, manifest: dict, staged: dict, keys: dict) -> None:
        for name, source in staged.items():
            files = {}
            for suffix in (".map", ".dcm"):
                target = folder / f"{name}{suffix}"
                partial = folder / f".{name}{suffix}.part"
                shutil.copyfile(source / f"{name}{suffix}", partial)
                os.replace(partial, target)
                files[target.name] = sha256_of(target)
            manifest[name] = {"key": keys[name], "files": files}
        partial = folder / ".manifest.json.part"
        partial.write_bytes((json.dumps(manifest, indent=1, sort_keys=True) + "\n").encode("utf-8"))
        os.replace(partial, folder / "manifest.json")

    def run(self) -> Path:
        started = time.time()
        if not self.options.jobs:
            self.options.jobs = default_jobs()
        self.out.mkdir(parents=True, exist_ok=True)
        free = shutil.disk_usage(self.out).free
        if free < 6e9:
            raise Failure(f"{self.out} has {free / 1e9:.1f} GB free; the builder needs about 6 GB while it works "
                          f"(the disc itself is about 1 GB).")
        self.cover = self.make_cover()
        folder, manifest = self.store()
        base = self.maps_key()
        keys = {name: self.map_key(base, name) for name in self.wanted()}
        stale = [name for name in self.wanted() if manifest.get(name, {}).get("key") != keys[name]]
        if stale:
            self.log(f"Reading {Path(self.options.image).name}...")
            sources = self.read_maps(stale)
            tree = self.prepare_tree()
            self.atlases(tree, sources)
            self.skies(tree, sources)
            sources = {m: p for m, p in sources.items() if m in stale}
            self.log(f"Converting {len(sources)} maps, {min(self.options.jobs, len(sources))} at a time. This takes a while." +
                     (f" ({len(keys) - len(stale)} kept from the last build.)" if len(stale) < len(keys) else ""))
            staged = self.convert(tree, sources)
            self.keep(folder, manifest, staged, keys)
        else:
            self.log(f"Every map is the last build's ({len(keys)}): only the disc is written again.")
        disc = self.write_disc({name: folder for name in keys})
        if not self.options.keep_work:
            shutil.rmtree(self.work, ignore_errors=True)
        minutes = (time.time() - started) / 60
        self.say({"event": "done", "disc": str(disc), "minutes": round(minutes, 1)})
        return disc

    def cancel(self) -> None:
        self.cancelled.set()
        for process in list(self.processes):
            stop_group(process)


def default_jobs() -> int:
    """maps converted at once: half the cores (each conversion uses two), at most one per 3 GB of memory"""
    cores = os.cpu_count() or 2
    memory = 0
    try:
        if sys.platform == "darwin":
            memory = int(subprocess.run(["sysctl", "-n", "hw.memsize"], capture_output=True, text=True).stdout.strip() or 0)
        elif hasattr(os, "sysconf") and "SC_PHYS_PAGES" in os.sysconf_names:
            memory = os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES")
        elif sys.platform == "win32":
            import ctypes

            class Status(ctypes.Structure):
                _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong), ("total", ctypes.c_ulonglong),
                            ("avail", ctypes.c_ulonglong), ("page_total", ctypes.c_ulonglong),
                            ("page_avail", ctypes.c_ulonglong), ("virtual_total", ctypes.c_ulonglong),
                            ("virtual_avail", ctypes.c_ulonglong), ("extended", ctypes.c_ulonglong)]
            status = Status()
            status.length = ctypes.sizeof(Status)
            ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
            memory = status.total
    except Exception:
        memory = 0
    by_memory = int(memory // 3e9) if memory else 2
    return max(1, min(cores // 2, by_memory, 7))


def own_group() -> dict:
    """a worker in a process group of its own, so a stop ends the converter processes it started too"""
    if sys.platform == "win32":
        return {"creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
    return {"start_new_session": True}


def stop_group(process) -> None:
    try:
        if sys.platform == "win32":
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)], capture_output=True)
        else:
            import signal
            os.killpg(process.pid, signal.SIGTERM)
    except (OSError, ProcessLookupError):
        pass


def disc_date(recipe: dict):
    """the date the disc carries (IP.BIN's release date, the image's dates): the payload's own, so one payload gives one disc on every system"""
    import datetime
    try:
        return datetime.datetime.strptime(str(recipe.get("made", ""))[:10], "%Y-%m-%d")
    except ValueError:
        return datetime.datetime(2026, 1, 1)


def sort_list(stage: Path) -> str:
    """the disc's file order, as mkdcdisc's sort file (a path and a weight a line; the higher a weight, the nearer the start): the boot file,
    then the files at the root by name, then the rest by path, every staged file once (names as staged, so the same on every system)"""
    files = sorted((p.relative_to(stage).as_posix() for p in stage.rglob("*") if p.is_file()), key=lambda r: (r.count("/"), r))
    paths = ["1ST_READ.BIN"] + files
    return "".join(f"/{path} {1_000_000 - i}\n" for i, path in enumerate(paths))


def child_environment() -> dict:
    env = dict(os.environ)
    env["PYTHONUNBUFFERED"] = "1"
    env.pop("PYTHONPATH", None)
    env.pop("PYTHONHOME", None) if not FROZEN else None
    return env


def link_or_copy(source: Path, destination: Path, files: bool = False) -> None:
    """a large input put in place without copying where the system allows (a hard link, or a clone on APFS)"""
    if destination.exists() or destination.is_symlink():
        if destination.is_dir() and not destination.is_symlink():
            shutil.rmtree(destination)
        else:
            destination.unlink()
    if files:
        try:
            os.link(source, destination)
            return
        except OSError:
            shutil.copy2(source, destination)
            return
    try:
        os.symlink(source, destination, target_is_directory=True)
    except OSError:
        shutil.copytree(source, destination)


# ---------- POSIX cksum, as make_disc.sh's maps hash uses it

_REVERSE = bytes(int(f"{i:08b}"[::-1], 2) for i in range(256))
_FLIP = bytes.maketrans(bytes(range(256)), _REVERSE)


def cksum(chunks) -> tuple:
    """POSIX cksum of the bytes the chunks yield: (crc, length). Its CRC is CRC-32's polynomial unreflected, from 0, the
    length appended low byte first, then inverted: zlib's reflected CRC-32 of the bit-reversed bytes, bit-reversed"""
    import zlib
    value, length = 0xFFFFFFFF, 0
    for chunk in chunks:
        length += len(chunk)
        value = zlib.crc32(bytes(chunk).translate(_FLIP), value)
    tail, n = bytearray(), length
    while n:
        tail.append(n & 0xFF)
        n >>= 8
    value = zlib.crc32(bytes(tail).translate(_FLIP), value)
    raw = value ^ 0xFFFFFFFF
    crc = int(f"{raw:032b}"[::-1], 2)
    return (~crc) & 0xFFFFFFFF, length


def _file_chunks(path: Path):
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 22), b""):
            yield block


def maps_hash(folder: Path) -> int:
    """`cd maps && cksum ./*.map ./*.dcm | cksum`'s first number (make_disc.sh's maps_hash.txt)"""
    lines = []
    for suffix in (".map", ".dcm"):
        for path in sorted(folder.glob(f"*{suffix}"), key=lambda p: p.name):
            crc, length = cksum(_file_chunks(path))
            lines.append(f"{crc} {length} ./{path.name}\n")
    return cksum([("".join(lines)).encode()])[0]


# ---------- the command

def parse(argv=None):
    parser = argparse.ArgumentParser(prog="build_disc", description=__doc__.split("\n\n")[0],
                                     formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    parser.add_argument("image", help="your Xbox Halo disc image (.iso / .xiso), or a folder of its files")
    parser.add_argument("--out", help="the folder the disc is written to")
    parser.add_argument("--check", action="store_true", help="only check the image (quick: its maps' names, kind and sizes; "
                                                             "a build checks every byte)")
    kind = parser.add_mutually_exclusive_group()
    kind.add_argument("--cdi", action="store_true", help="a CDI (the default): GDEMU, an emulator, or a burned CD-R")
    kind.add_argument("--gdi", action="store_true", help="a GDI (GD-ROM image) for an optical drive emulator (GDEMU, MODE, ...)")
    parser.add_argument("--cover", help="a PNG for the disc's cover in GD Menu and openMenu (0GDTEX.PVR at the disc's root)" if DISC_ART
                        else argparse.SUPPRESS)
    parser.add_argument("--cover-fit", choices=("crop", "letterbox"), default="crop",
                        help="the cover's square: the picture's centre (crop, the default) or all of it on black (letterbox)" if DISC_ART
                        else argparse.SUPPRESS)
    parser.add_argument("--jobs", type=int, default=0, help="maps converted at once (default: from the cores and memory)")
    parser.add_argument("--full", action="store_true", help="build every map again (by default the maps kept from the last "
                                                            "build in OUT/halo-dc-maps are reused where nothing they are made from changed)")
    parser.add_argument("--keep-work", action="store_true", help="keep the work folder (OUT/halo-dc-work) after the disc is made")
    parser.add_argument("--progress", choices=("text", "json"), default="text", help=argparse.SUPPRESS)
    parser.add_argument("--payload", default=None, help=argparse.SUPPRESS)
    parser.add_argument("--title", default=None, help=argparse.SUPPRESS)
    parser.add_argument("--serial-ppp", type=int, default=0, metavar="RATE",
                        help="experimental: the disc reaches the network by PPP over the serial port at RATE (115200, 230400, "
                             "781250 or 1562500) instead of the broadband adapter; 0 (the default) is the adapter. "
                             "an internal note")
    parser.add_argument("--serial-ppp-flow", action="store_true", help="with --serial-ppp: RTS/CTS flow control, for a cable that wires them")
    parser.add_argument("--only", default=None, help=argparse.SUPPRESS)
    parser.add_argument("--no-atlases", action="store_true", help=argparse.SUPPRESS)   # (development: phase BLD's C)      # (development: some maps, not a whole disc)
    options = parser.parse_args(argv)
    if not options.out and not options.check:
        parser.error("the following arguments are required: --out")
    options.payload = options.payload or str(default_payload())
    return options


def text_printer():
    state = {"last_eta": 0}

    def say(event: dict) -> None:
        kind = event.get("event")
        if kind == "log":
            prefix = f"[{event['map']}] " if event.get("map") else ""
            print(prefix + event["text"], flush=True)
        elif kind == "step":
            if event["step"] in ("begin", "done", "failed", "copy", "disc"):
                extra = f" ({event['seconds']:.0f} s)" if "seconds" in event else ""
                print(f"== {event['map'] or 'disc'}: {event['step']}{extra}", flush=True)
        elif kind == "eta":
            if time.time() - state["last_eta"] > 60 and event.get("seconds_left"):
                state["last_eta"] = time.time()
                print(f"== {event['fraction'] * 100:.0f}% done, about {event['seconds_left'] / 60:.0f} min left", flush=True)
        elif kind == "start":
            print(f"== converting {len(event['maps'])} maps, {event['jobs']} at a time", flush=True)
        elif kind == "done":
            print(f"\nYour disc is at {event['disc']}  ({event['minutes']:.0f} min)", flush=True)
        elif kind == "checked":
            print(f"The image is {event['title']} ({event['region']}): its {event['maps']} maps are there.", flush=True)
    return say


def json_printer():
    lock = threading.Lock()

    def say(event: dict) -> None:
        with lock:
            print(PROGRESS + json.dumps(event), flush=True)
    return say


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["--child"]:
        return child_main(argv[1:])
    if argv[:1] == ["--worker"]:
        return worker_main(argv[1:])
    options = parse(argv)
    if sys.platform != "win32":
        import signal

        def stop(*_):
            raise KeyboardInterrupt
        signal.signal(signal.SIGTERM, stop)
    say = json_printer() if options.progress == "json" else text_printer()
    # port: the command line writes the same halo-dc-build.log the windows write in the output folder (the window runs this with
    # --progress json and writes its own): what it prints, to the screen and to the file
    log_file = start_log(options) if options.progress == "text" and not options.check else None
    try:
        return run_main(options, say)
    finally:
        if log_file:
            sys.stdout, sys.stderr = log_file.screens
            log_file.close()


class Tee:
    """a stream that also writes to the build log"""

    def __init__(self, screen, file):
        self.screen, self.file = screen, file

    def write(self, text):
        if self.screen:
            self.screen.write(text)
        try:
            self.file.write(text)
            self.file.flush()
        except (OSError, ValueError):
            pass
        return len(text)

    def flush(self):
        if self.screen:
            self.screen.flush()

    def __getattr__(self, name):
        return getattr(self.screen, name)


def start_log(options):
    try:
        folder = Path(options.out).resolve()
        folder.mkdir(parents=True, exist_ok=True)
        file = open(folder / "halo-dc-build.log", "w", encoding="utf-8")
    except (OSError, TypeError):
        return None
    file.screens = (sys.stdout, sys.stderr)
    sys.stdout, sys.stderr = Tee(sys.stdout, file), Tee(sys.stderr, file)
    return file


def run_main(options, say) -> int:
    build = None
    try:
        if options.check:
            check(options, say)
            return 0
        build = Build(options, say)
        build.run()
    except Failure as failure:
        say({"event": "error", "message": str(failure)})
        if options.progress == "text":
            print(f"\n{failure}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        if build:
            build.cancel()
        say({"event": "error", "message": "Stopped. Run it again to carry on: the maps already made are kept."})
        return 130
    return 0


if __name__ == "__main__":
    if FROZEN:
        import multiprocessing
        multiprocessing.freeze_support()
    sys.exit(main())
