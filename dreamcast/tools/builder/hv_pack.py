#!/usr/bin/env python3
"""The HV bakes' results, carried by the builder (phase BLD; the maintainer's pick, 2026-12-02: "ship the results").

The HVIS plug-in (convert_map/plugins/hvis.py) reads a bake from its cache, an entry keyed by the bake's inputs: the
player's own trimmed geometry (hv_bake.write_inputs: targets, occluders, walls, floors) and the bake's options. A bake
takes 1.5 min to 8.8 h a map, so the builder carries its results: for each cache entry the shipping recipe reads, the
proven bits and nothing else.

What an entry holds, and what is carried of it:
- subs.bin, the eye sub-boxes: NOT carried. hv_region (builder/hv_region.c: hv_prove.c's own eye region, about a
  second) makes them again from the player's walls and floors; a SHA-256 of their keys is carried to check them.
  The plug-in reads only their keys (hv_bake.read_sub_boxes), so the bounds are written as zeros.
- sets.bin, a record a cell (level, key, slots, hidden count, a byte a slot): the cells are the cubes at 2, 1 and
  0.5 wu holding sub-boxes (derived), the counts are derived; only the bits are carried. The plug-in's output does not
  depend on the records' order (checked: sorted and shuffled sets pack the same HVIS bytes), so they are written sorted.
  An extras entry's context slots (the meshlets again) are not read by the plug-in (HvisPlugin.extras reads only the
  slots after them), so they are written as zeros.
- the bits, coded: slot by slot, the cells in Morton order, 2 wu then 1 then 0.5; a child's bit is implied where its
  parent's is set (a smaller cell hides at least what its parent hides: checked at packing, else the entry is coded
  whole); the rest through a binary range coder whose probability comes from the bit's context: the cell's three
  lower neighbours at its level, the same cell's previous slot, and the parent level's three neighbours on the child's
  side.

An entry is keyed as the plug-in keys it (hvis.bake_key, from the player's inputs): it applies only to a map whose
trimmed geometry is the one baked.

    hv_pack.py pack --build BUILD_DIR --cache CACHE --recipe RECIPE.json --out hv.bin [--region TOOL]
    hv_pack.py check hv.bin --build BUILD_DIR --recipe RECIPE.json [--region TOOL]

pack reads the trimmed maps (BUILD_DIR/trim/MAP.map) and the originals (BUILD_DIR/maps/MAP.map) of a release build,
runs the HVIS plug-in on each with the recipe's arguments to learn the entries it reads, codes them, then restores them
into an empty cache and runs the plug-in again: the HVIS section must come out byte for byte the same."""

import argparse
import hashlib
import json
import os
import shlex
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
MAGIC = b"HVR1"
HEAD = struct.Struct("<20sBBHH32sI")      # key, kind (0 meshlets, 1 extras, 2 pieces), flags (1: parent-implied bits), slots, first coded slot (pieces: the coded count, from 0), region SHA-256, coded bytes
KINDS = ("meshlets", "extras", "pieces")
SKIP_PARENT = 1
PER = (16, 8, 4)                          # (sub-boxes a cell side at 2, 1, 0.5 wu)
PROB_BITS = 12
COUNT_LIMIT = 1 << 16


# ---------- the range coder (LZMA's, with counts for probabilities)

class Encoder:
    def __init__(self):
        self.low, self.range, self.cache, self.cache_size, self.out = 0, 0xFFFFFFFF, 0, 1, bytearray()

    def shift_low(self):
        if (self.low & 0xFFFFFFFF) < 0xFF000000 or self.low >> 32:
            carry, temp = self.low >> 32, self.cache
            while True:
                self.out.append((temp + carry) & 0xFF)
                temp = 0xFF
                self.cache_size -= 1
                if not self.cache_size:
                    break
            self.cache = (self.low >> 24) & 0xFF
        self.cache_size += 1
        self.low = (self.low << 8) & 0xFFFFFFFF

    def bit(self, p0, b):
        bound = (self.range >> PROB_BITS) * p0
        if b:
            self.low += bound
            self.range -= bound
        else:
            self.range = bound
        while self.range < 1 << 24:
            self.range <<= 8
            self.shift_low()

    def finish(self) -> bytes:
        for _ in range(5):
            self.shift_low()
        return bytes(self.out)


class Decoder:
    def __init__(self, data: bytes):
        self.data, self.at, self.range, self.code = data, 5, 0xFFFFFFFF, int.from_bytes(data[1:5], "big")

    def bit(self, p0):
        bound = (self.range >> PROB_BITS) * p0
        if self.code < bound:
            self.range, b = bound, 0
        else:
            self.code -= bound
            self.range -= bound
            b = 1
        while self.range < 1 << 24:
            self.range <<= 8
            self.code = ((self.code << 8) | (self.data[self.at] if self.at < len(self.data) else 0)) & 0xFFFFFFFF
            self.at += 1
        return b


# ---------- the cells, from the sub-boxes

def morton(key):
    m = 0
    x, y, z = (c + (1 << 20) for c in key)
    for b in range(21):
        m |= ((x >> b) & 1) << (3 * b) | ((y >> b) & 1) << (3 * b + 1) | ((z >> b) & 1) << (3 * b + 2)
    return m


def cells_of(subs):
    """{level: [keys]} in Morton order: the 2, 1 and 0.5 wu cubes holding sub-boxes (hv_prove's cells)"""
    out = []
    for per in PER:
        out.append(sorted({(k[0] // per, k[1] // per, k[2] // per) for k in subs}, key=morton))
    return out


def subs_digest(subs) -> bytes:
    return hashlib.sha256(b"".join(struct.pack("<3i", *k) for k in sorted(subs))).digest()


def layout(cells):
    """per level: the cells' index, each cell's three lower neighbours (-1 none), its parent, and the parent level's three
    neighbours on its side (-1 none)"""
    index = [{k: i for i, k in enumerate(level)} for level in cells]
    out = []
    for lv, level in enumerate(cells):
        rows = []
        for k in level:
            low = [index[lv].get(tuple(k[a] - (1 if a == b else 0) for a in range(3)), -1) for b in range(3)]
            if lv:
                parent = tuple(c // 2 for c in k)
                side = [index[lv - 1].get(tuple(parent[a] + ((1 if k[a] % 2 else -1) if a == b else 0) for a in range(3)), -1)
                        for b in range(3)]
                rows.append((low, index[lv - 1][parent], side))
            else:
                rows.append((low, -1, [-1, -1, -1]))
        out.append(rows)
    return out


def code(cells, slots, bits=None, data=None, skip=True):
    """code (bits given: {level: [bytes a cell]}) or decode (data given) the slots' bits; returns the coded bytes or the
    bits"""
    rows = layout(cells)
    contexts = 3 * 3 ** 7
    n0, n1 = [1] * contexts, [1] * contexts
    coder = Encoder() if data is None else Decoder(data)
    decoding = data is not None
    if decoding:
        nslots = max(slots) + 1 if slots else 0
        out = [[bytearray(nslots) for _ in level] for level in cells]
    prev = [None, None, None]
    for s in slots:
        cur = [bytearray(len(level)) for level in cells]
        for lv, level_rows in enumerate(rows):
            here, up, before = cur[lv], cur[lv - 1] if lv else None, prev[lv]
            source = None if decoding else bits[lv]
            base = lv * 3 ** 7
            for i, (low, parent, side) in enumerate(level_rows):
                if skip and lv and up[parent]:
                    here[i] = 1
                    continue
                c = 0
                for j in low:
                    c = c * 3 + (2 if j < 0 else here[j])
                c = c * 3 + (2 if before is None else before[i])
                for j in side:
                    c = c * 3 + (2 if j < 0 else up[j])
                ctx = base + c
                a, b = n0[ctx], n1[ctx]
                p0 = a * (1 << PROB_BITS) // (a + b)
                p0 = 1 if p0 < 1 else (1 << PROB_BITS) - 1 if p0 >= 1 << PROB_BITS else p0
                if decoding:
                    v = coder.bit(p0)
                else:
                    v = source[i][s]
                    coder.bit(p0, v)
                here[i] = v
                if v:
                    n1[ctx] = b + 2
                else:
                    n0[ctx] = a + 2
                if a + b > COUNT_LIMIT:
                    n0[ctx] = (n0[ctx] + 1) // 2
                    n1[ctx] = (n1[ctx] + 1) // 2
        if decoding:
            for lv, level in enumerate(cur):
                rows_out = out[lv]
                for i, v in enumerate(level):
                    if v:
                        rows_out[i][s] = 1
        prev = cur
    return out if decoding else coder.finish()


# ---------- entries

def region(tool: Path, folder: Path):
    """the eye sub-boxes' keys, from the inputs' walls and floors (hv_region)"""
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "subs.bin"
        subprocess.run([str(tool), str(folder / "occluders.bin"), str(folder / "walls.bin"), str(folder / "floors.bin"),
                        str(out)], check=True)
        data = out.read_bytes()
    count = struct.unpack_from("<i", data)[0]
    return [struct.unpack_from("<3i", data, 4 + 12 * i) for i in range(count)]


def meshlets_in(folder: Path) -> int:
    return struct.unpack("<i", (folder / "targets.bin").read_bytes()[:4])[0]


def pieces_in(folder: Path) -> int:
    """targets_p.bin's pieces: its targets before the first context one (phase HPB: the meshlets without pieces follow as
    context targets, flag 4, which the HVPS plug-in never reads)"""
    blob = (folder / "targets_p.bin").read_bytes()
    count, at = struct.unpack_from("<i", blob)[0], 4
    for k in range(count):
        flags, tris = struct.unpack_from("<ii", blob, at)
        if flags & 4:
            return k
        at += 8 + 36 * tris
    return count


def kind_of(extras: bool, pieces: bool) -> int:
    return 2 if pieces else 1 if extras else 0


def inputs_of(kind: int):
    from convert_map.plugins import hvis
    return (hvis.INPUTS, hvis.INPUTS_X, hvis.INPUTS_P)[kind]


def slots_of(kind: int, n: int, first: int):
    """the coded slots: a meshlets entry all, an extras entry those after its context (first on), a pieces entry those
    before its context (0 to first)"""
    return list(range(0, first)) if kind == 2 else list(range(first, n))


def make_entry(key: str, kind: int, folder: Path, entry: Path, tool: Path) -> bytes:
    """one cache entry, coded (its inputs in folder, as the plug-in wrote them)"""
    sys.path.insert(0, str(TOOLS))
    from convert_map import hv_bake
    subs = region(tool, folder)
    if sorted(subs) != sorted(hv_bake.read_sub_boxes(entry / "subs.bin")):
        raise SystemExit(f"hv_pack: {key[:12]}: hv_region's sub-boxes are not the bake's")
    sets = hv_bake.read_sets(entry / "sets.bin")
    cells = cells_of(subs)
    if [set(level) for level in cells] != [set(sets[lv]) for lv in range(3)]:
        raise SystemExit(f"hv_pack: {key[:12]}: the bake's cells are not the sub-boxes' cubes")
    n = len(next(iter(sets[0].values())))
    first = meshlets_in(folder) if kind == 1 else pieces_in(folder) if kind == 2 else 0
    slots = slots_of(kind, n, first)
    lo, hi = slots[0] if slots else 0, (slots[-1] + 1) if slots else 0
    bits = [[sets[lv][k] for k in cells[lv]] for lv in range(3)]
    superset = all(all(c >= p for c, p in zip(sets[lv][k][lo:hi], sets[lv - 1][tuple(x // 2 for x in k)][lo:hi]))
                   for lv in (1, 2) for k in cells[lv])
    data = code(cells, slots, bits=bits, skip=superset)
    head = HEAD.pack(bytes.fromhex(key), kind, SKIP_PARENT if superset else 0, n, first, subs_digest(subs),
                     len(data))
    return head + data


def read(path: Path) -> dict:
    """{key: (kind, flags, slots, first, digest, data)}"""
    blob = Path(path).read_bytes()
    if blob[:4] != MAGIC:
        raise SystemExit(f"hv_pack: {path} is not the builder's HV results")
    count = struct.unpack_from("<I", blob, 4)[0]
    at, out = 8, {}
    for _ in range(count):
        key, kind, flags, n, first, digest, size = HEAD.unpack_from(blob, at)
        at += HEAD.size
        out[key.hex()] = (kind, flags, n, first, digest, blob[at:at + size])
        at += size
    return out


def restore(record, folder: Path, entry: Path, tool: Path) -> None:
    """write the cache entry (sets.bin, subs.bin) from a carried record and the player's inputs in folder"""
    kind, flags, n, first, digest, data = record
    subs = region(tool, folder)
    if subs_digest(subs) != digest:
        raise SystemExit(f"hv: {entry.name[:12]}: the eye region made from this map is not the one baked (hv_region)")
    cells = cells_of(subs)
    bits = code(cells, slots_of(kind, n, first), data=data, skip=bool(flags & SKIP_PARENT))
    work = Path(tempfile.mkdtemp(dir=entry.parent, prefix=".restore-"))
    try:
        with open(work / "sets.bin", "wb") as out:
            for lv in range(3):
                rows = sorted(zip(cells[lv], bits[lv]))
                for k, row in rows:
                    row = bytes(row) + bytes(n - len(row))
                    out.write(struct.pack("<6i", lv, *k, n, sum(row)) + row)
        with open(work / "subs.bin", "wb") as out:
            out.write(struct.pack("<i", len(subs)))
            zeros = bytes(24)
            for k in subs:
                out.write(struct.pack("<3i", *k) + zeros)
        os.replace(work, entry)
    finally:
        if work.exists():
            import shutil
            shutil.rmtree(work, ignore_errors=True)


def bake_version(source: Path) -> str:
    """hv_prove --version's answer, from its source (HV_BAKE_VERSION): the builder runs no hv_prove (it does not build on
    Windows: fork, wait, getrusage), only its bake key needs this"""
    import re
    return re.search(r"^#define HV_BAKE_VERSION (\d+)", Path(source).read_text(), re.M).group(1)


def keyed(version: str):
    """hvis.bake_key with hv_prove's version given, not asked of the tool (the same digest)"""
    from convert_map.plugins import hvis

    def bake_key(folder, inputs=hvis.INPUTS):
        digest = hashlib.sha256(f"hv-bake {version} {' '.join(hvis.BAKE_OPTIONS)}\n".encode())
        for name in inputs:
            digest.update(name.encode() + b"\0" + (Path(folder) / name).read_bytes())
        return digest.hexdigest()[:40]
    return bake_key


def install(pack: Path, tool: Path, version: str = None) -> None:
    """the HVIS plug-in's cache, filled from the carried results when it misses (build_disc.py's workers): a miss whose
    key is not carried stops the conversion (the map is not the release's; a bake would take hours). The converter's
    package must be importable (its tree's dreamcast/tools on the path)"""
    from convert_map.plugins import hvis
    records = read(pack)
    real = hvis.baked
    if version:
        hvis.bake_key = keyed(version)

    def baked(folder, jobs, cache, extras=False, pieces=False):
        key = hvis.bake_key(Path(folder), inputs_of(kind_of(extras, pieces)))
        entry = Path(cache) / key
        if not ((entry / "sets.bin").exists() and (entry / "subs.bin").exists()):
            if key not in records:
                raise SystemExit(f"hv: no visibility bake carried for this map's geometry ({key[:12]}): it is not the "
                                 f"release's map")
            started = time.time()
            restore(records[key], Path(folder), entry, tool)
            print(f"hv: the carried bake {key[:12]} restored ({time.time() - started:.1f} s)", flush=True)
        return real(folder, jobs, cache, extras, pieces)

    hvis.baked = baked


# ---------- packing (the port's side), and its check

def plugin_options(convert_args: str, original: Path, cache: Path):
    sys.path.insert(0, str(TOOLS))
    from convert_map.plugins.hvis import HvisPlugin, HvPiecesPlugin
    parser = argparse.ArgumentParser(add_help=False)
    HvisPlugin.add_arguments(parser)
    HvPiecesPlugin.add_arguments(parser)
    options, _ = parser.parse_known_args(shlex.split(convert_args))
    options.hv_original, options.hv_cache = original, cache
    options.with_, options.only = ["hv", "hvp"] if names_hvp(convert_args) else ["hv"], None
    return options


def names_hvp(convert_args: str) -> bool:
    """(phase HPB) the recipe names the piece plug-in: --with hv,hvp"""
    words = shlex.split(convert_args)
    named = [words[i + 1] for i, w in enumerate(words[:-1]) if w == "--with"] + \
        [w.split("=", 1)[1] for w in words if w.startswith("--with=")]
    return any("hvp" in n.split(",") for n in named)


def run_plugin(trimmed: Path, original: Path, convert_args: str, cache: Path) -> bytes:
    """the HVIS section's bytes, and HVPS's after them when the recipe names hvp (a map without a section adds nothing)"""
    sys.path.insert(0, str(TOOLS))
    from convert_map.plugins.hvis import HvisPlugin, HvPiecesPlugin
    from convert_map.xbox_map import XboxMap
    options = plugin_options(convert_args, original, cache)
    out = HvisPlugin().convert(XboxMap(str(trimmed)), options).payload
    if names_hvp(convert_args):
        pieces = HvPiecesPlugin().convert(XboxMap(str(trimmed)), options).payload
        out += b"HVPS" + (pieces or b"")
    return out


def hv_maps(recipe: dict):
    """the maps the HVIS plug-in runs on: all when the convert arguments name it (convert_cache.hv_arguments), but ui.map
    (convert_cache's map_convert_args converts it without: it has no structure to bake)"""
    sys.path.insert(0, str(TOOLS))
    import convert_cache
    named = convert_cache.hv_arguments(recipe["convert_args"], Path("-"))
    return [m for m in recipe["maps"] if m != "ui"] if named else []


def pack(build: Path, cache: Path, recipe: dict, out: Path, tool: Path) -> dict:
    sys.path.insert(0, str(TOOLS))
    from convert_map.plugins import hvis
    real = hvis.baked
    blobs, report = [], {}
    for name in hv_maps(recipe):
        trimmed, original = build / "trim" / f"{name}.map", build / "maps" / f"{name}.map"
        found = []

        def recorder(folder, jobs, cache_dir, extras=False, pieces=False):
            kind = kind_of(extras, pieces)
            key = hvis.bake_key(Path(folder), inputs_of(kind))
            entry = Path(cache_dir) / key
            if not ((entry / "sets.bin").exists() and (entry / "subs.bin").exists()):
                raise SystemExit(f"hv_pack: {name}: bake {key[:12]} is not in {cache_dir}")
            if key not in {k for k, _, _ in found}:
                found.append((key, kind, make_entry(key, kind, Path(folder), entry, tool)))
            return entry

        hvis.baked = recorder
        try:
            started = time.time()
            reference = run_plugin(trimmed, original, recipe["convert_args"], cache)
        finally:
            hvis.baked = real
        blobs += [blob for _, _, blob in found]
        report[name] = dict(entries=[(key[:12], KINDS[kind], len(blob)) for key, kind, blob in found],
                            hvis=hashlib.sha256(reference).hexdigest()[:16], seconds=round(time.time() - started, 1))
        print(f"hv_pack: {name}: {', '.join(f'{k} {kind} {size:,} B' for k, kind, size in report[name]['entries'])}",
              flush=True)
    seen, unique = set(), []
    for blob in blobs:
        if blob[:20] not in seen:
            seen.add(blob[:20])
            unique.append(blob)
    out.write_bytes(MAGIC + struct.pack("<I", len(unique)) + b"".join(unique))
    return report


def check(packed: Path, build: Path, recipe: dict, tool: Path, reference: dict = None) -> dict:
    """the plug-in run on each map against an empty cache filled only from the carried results: its HVIS bytes against a
    run on the port's cache (reference: {map: sha256[:16]} from pack) or, without it, the disc's own .dcm"""
    sys.path.insert(0, str(TOOLS))
    install(packed, tool)
    out = {}
    with tempfile.TemporaryDirectory() as tmp:
        for name in hv_maps(recipe):
            started = time.time()
            payload = run_plugin(build / "trim" / f"{name}.map", build / "maps" / f"{name}.map", recipe["convert_args"],
                                 Path(tmp))
            digest = hashlib.sha256(payload).hexdigest()[:16]
            want = reference[name]["hvis"] if reference else disc_hvis(build, name, names_hvp(recipe["convert_args"]))
            out[name] = dict(hvis=digest, same=digest == want, seconds=round(time.time() - started, 1))
            print(f"hv_pack: check {name}: {'same' if digest == want else 'DIFFERENT'} HVIS ({len(payload):,} bytes, "
                  f"{out[name]['seconds']} s)", flush=True)
    return out


def disc_hvis(build: Path, name: str, hvp: bool = False) -> str:
    """the disc's HVIS bytes (and HVPS's, as run_plugin joins them, when the recipe names hvp), hashed"""
    sys.path.insert(0, str(TOOLS))
    from convert_map import container
    c = container.read((build / "disc/maps" / f"{name}.dcm").read_bytes())
    out = c.sections[b"HVIS"].payload
    if hvp:
        out += b"HVPS" + (c.sections[b"HVPS"].payload if b"HVPS" in c.sections else b"")
    return hashlib.sha256(out).hexdigest()[:16]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("action", choices=("pack", "check"))
    parser.add_argument("packed", nargs="?", type=Path)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--cache", type=Path)
    parser.add_argument("--recipe", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--region", type=Path, default=None, help="hv_region (default: compiled to a temporary folder)")
    options = parser.parse_args()
    recipe = json.loads(options.recipe.read_text())
    with tempfile.TemporaryDirectory() as tmp:
        tool = options.region or compile_region(Path(tmp) / "hv_region")
        if options.action == "pack":
            report = pack(options.build, options.cache, recipe, options.out, tool)
            print(f"hv_pack: {options.out}: {options.out.stat().st_size:,} bytes", flush=True)
            result = check(options.out, options.build, recipe, tool, report)
            vs_disc = {name: disc_hvis(options.build, name) == report[name]["hvis"] for name in report
                       if (options.build / "disc/maps" / f"{name}.dcm").exists()}
            print(f"hv_pack: the plug-in's HVIS against the disc's .dcm: {sum(vs_disc.values())} of {len(vs_disc)} the same",
                  flush=True)
            return 0 if all(r["same"] for r in result.values()) and all(vs_disc.values()) else 1
        result = check(options.packed, options.build, recipe, tool)
        return 0 if all(r["same"] for r in result.values()) else 1


def compile_region(out: Path) -> Path:
    """hv_region from hv_prove.c's source, as it is (no floating-point contraction: the region must not depend on the
    compiler's choice of fused multiply-adds)"""
    subprocess.run(["cc", "-O2", "-ffp-contract=off", str(HERE / "hv_region.c"), "-o", str(out), "-lm"], check=True,
                   stderr=subprocess.DEVNULL)
    return out


if __name__ == "__main__":
    sys.exit(main())
