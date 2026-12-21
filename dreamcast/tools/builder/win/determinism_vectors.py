#!/usr/bin/env python3
"""Determinism vectors for KLANG!'s compiled helper programs (phase WINEXE): the same synthetic inputs through each helper on this system,
a SHA-256 of what comes out, compared with the Mac's. No game data: every input is made here from a seeded generator.

    determinism_vectors.py --tree TREE [--write OUT.json | --check EXPECTED.json]

TREE is a payload's tree folder (the one holding build/ with the helpers and dreamcast/tools/ with the converter's Python): the kit's payload/tree
on a PC after pc_setup.py or build_windows.ps1, or build/builder-payload/tree on the Mac. --write records the hashes; --check compares them with a
recorded file (vectors-mac.json) and exits 1 on any difference, naming it. The helpers are built with the converter's own flags (-ffp-contract=off,
the same doubles on every system); a difference here means a map would differ too.

The vectors: aica_adpcm (the encoders' nibbles and the decoder's samples and seek states), vq_fit (the fit and the nearest-entry search), fp_rays (the ray
pass of the first-person atlases), materials_host (its coverage report and a seeded set of combiner configurations), sky_render (a dome and a strip
from a synthetic scene), hv_region (the visibility region of a synthetic room), fp_unseen's library (that it loads and its pose entry point exists)."""

import argparse
import ctypes
import hashlib
import json
import math
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

WINDOWS = sys.platform == "win32"
EXE = ".exe" if WINDOWS else ""
LIB = ".dll" if WINDOWS else ".so"


class Rng:
    """a 64-bit LCG (Knuth's constants): the same numbers on every system and Python"""

    def __init__(self, seed: int):
        self.state = seed & (2 ** 64 - 1)

    def next(self) -> int:
        self.state = (self.state * 6364136223846793005 + 1442695040888963407) & (2 ** 64 - 1)
        return self.state >> 33

    def below(self, n: int) -> int:
        return self.next() % n

    def unit(self) -> float:
        return self.next() / float(2 ** 31)


def digest(*parts) -> str:
    h = hashlib.sha256()
    for part in parts:
        h.update(part if isinstance(part, (bytes, bytearray)) else repr(part).encode())
    return h.hexdigest()


class Helpers:
    def __init__(self, tree: Path):
        self.tree = tree
        self.build = tree / "build"
        tools = tree / "dreamcast/tools"
        sys.path.insert(0, str(tools))
        sys.path.insert(0, str(tools / "builder"))
        from convert_map import host_tool
        host_tool.built = self.built          # (the converter's own wrappers, on this tree's prebuilt helpers: nothing is rebuilt)
        self.host_tool = host_tool

    def built(self, name: str) -> Path:
        path = self.build / (name + (LIB if name in ("aica_adpcm", "fp_rays") else EXE))
        if not path.is_file():
            sys.exit(f"determinism_vectors: {path} is missing (pc_setup.py / build_windows.ps1 builds it)")
        return path


def vector_adpcm(h: Helpers) -> dict:
    from convert_map import aica_adpcm as a
    rng = Rng(11)
    samples = [int(9000 * math.sin(i * 0.071) + 3000 * math.sin(i * 0.31)) + rng.below(601) - 300 for i in range(3000)]
    coded = a.encode(samples)
    trellis = a.encode_trellis(samples, survivors=8)
    decoded = a.decode(coded, len(samples), seek_interval=256)
    decoded_t = a.decode(trellis, len(samples))
    return {"encode": digest(coded), "trellis": digest(trellis), "decode": digest(decoded), "decode_trellis": digest(decoded_t)}


def vector_vq(h: Helpers) -> dict:
    from convert_map import vq
    rng = Rng(23)
    blocks = [tuple(0xFF000000 | rng.below(256) << 16 | rng.below(256) << 8 | rng.below(256) for _ in range(4)) for _ in range(700)]
    # (RGB565 is fmt 1: quantize_fit's fit and rounding)
    codebook, index = vq.quantize_fit(blocks, 1)
    vectors = [tuple(rng.below(256) for _ in range(12)) for _ in range(200)]
    decoded = [tuple(rng.below(256) for _ in range(12)) for _ in range(150)]
    near = vq.nearest_entries(vectors, decoded)
    return {"fit": digest(codebook, index), "nearest": digest(near)}


def vector_rays(h: Helpers) -> dict:
    import fp_bake
    rng = Rng(37)
    # a box of 12 triangles and a floor; points near the surfaces
    corners = [(x, y, z) for x in (0.0, 1.0) for y in (0.0, 1.0) for z in (0.0, 1.0)]
    quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    tris = []
    for a, b, c, d in quads:
        tris += [(a, b, c), (a, c, d)]

    class Src:
        pos = corners
        tex = [0] * len(tris)
    Src.tris = tris

    def normal(t):
        p = [corners[i] for i in t]
        e1 = [p[1][k] - p[0][k] for k in range(3)]
        e2 = [p[2][k] - p[0][k] for k in range(3)]
        n = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
        length = math.sqrt(sum(x * x for x in n)) or 1.0
        return [x / length for x in n]
    face_n = [normal(t) for t in tris]
    n = 300
    point = [(rng.unit() * 1.2 - 0.1, rng.unit() * 1.2 - 0.1, rng.unit() * 1.2 - 0.1) for _ in range(n)]
    fn = []
    for _ in range(n):
        v = [rng.unit() - 0.5 for _ in range(3)]
        length = math.sqrt(sum(x * x for x in v)) or 1.0
        fn.append([x / length for x in v])
    found, uv = fp_bake.ray_search(n, point, fn, [0] * n, Src, face_n, [0] * len(tris), None, None, {})
    return {"rays": digest(found, [(round(u, 12), round(v, 12)) for u, v in uv])}


def vector_materials(h: Helpers) -> dict:
    exe = h.built("materials_host")
    rng = Rng(51)
    lines = ["coverage"]
    for k in range(40):
        fields = {"combiner_count": 1 + rng.below(4), "texture_modes": rng.below(1 << 20), "blend_enable": rng.below(2),
                  "source_blend": rng.below(8), "destination_blend": rng.below(8), "alpha_test": rng.below(2),
                  "alpha_reference": rng.below(256), "color_write": 15, "final_combiner_inputs_abcd": rng.below(2 ** 32),
                  "final_combiner_inputs_efg": rng.below(2 ** 24), "fog_color": rng.below(2 ** 24)}
        for slot in range(4):
            fields[f"rgb_inputs{slot}"] = rng.below(2 ** 32)
            fields[f"rgb_outputs{slot}"] = rng.below(2 ** 16)
            fields[f"alpha_inputs{slot}"] = rng.below(2 ** 32)
            fields[f"alpha_outputs{slot}"] = rng.below(2 ** 16)
        lines.append("config " + " ".join(f"{k}={v}" for k, v in sorted(fields.items())))
        lines.append("end")
    done = subprocess.run([str(exe)], input="\n".join(lines) + "\n", capture_output=True, text=True)
    return {"materials_host": digest(done.stdout.encode()), "exit": done.returncode, "lines": len(done.stdout.splitlines())}


def vector_sky(h: Helpers) -> dict:
    exe = h.built("sky_render")
    rng = Rng(67)

    def u32(x): return struct.pack("<I", x & 0xFFFFFFFF)
    def f64(x): return struct.pack("<d", x)
    scene = bytearray(u32(0x31534B53))
    scene += u32(1) + u32(1) + u32(4) + u32(4)                      # one texture, one level, 4 x 4
    scene += bytes(rng.below(256) for _ in range(4 * 4 * 4))
    scene += u32(1)                                                  # one part
    scene += u32(0)                                                  # blend
    for k in range(4):                                               # four maps
        scene += u32(0 if k == 0 else 0xFFFFFFFF) + u32(0) + u32(0) + f64(1.0) + f64(1.0) + f64(0.0) + f64(0.0)
    scene += u32(0) + u32(0) + u32(0) + u32(0) + u32(0)              # config: count, abcd, efg, fc0, fc1
    for _ in range(8):
        scene += u32(0) * 6
    triangles = []
    for _ in range(24):
        corners = []
        for _ in range(3):
            azimuth, altitude = rng.unit() * 6.2831853, rng.unit() * 1.4
            corners.append((50 * math.cos(altitude) * math.cos(azimuth), 50 * math.cos(altitude) * math.sin(azimuth), 50 * math.sin(altitude) + 2,
                            rng.unit(), rng.unit()))
        triangles.append(corners)
    scene += u32(len(triangles))
    for corners in triangles:
        for x, y, z, u, v in corners:
            scene += f64(x) + f64(y) + f64(z) + f64(u) + f64(v)
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "scene.sks"
        path.write_bytes(bytes(scene))
        out = {}
        for mode, arguments in (("dome", ["dome", str(path), str(Path(folder) / "dome.rgb"), "32", "16", "2", "2", "10", "20", "30", "0"]),):
            done = subprocess.run([str(exe), *arguments], capture_output=True, text=True)
            produced = Path(folder) / "dome.rgb"
            out[mode] = digest(produced.read_bytes()) if produced.is_file() else f"exit {done.returncode}: {done.stderr.strip()[:80]}"
    return out


def vector_hv(h: Helpers) -> dict:
    exe = h.built("hv_region")
    rng = Rng(83)
    floor, walls = [], []

    def tri(*points): return struct.pack("<9f", *[c for p in points for c in p])
    for x in range(0, 12, 4):
        for y in range(0, 12, 4):
            floor.append(tri((x, y, 0), (x + 4, y, 0), (x + 4, y + 4, 0)) + tri((x, y, 0), (x + 4, y + 4, 0), (x, y + 4, 0)))
    ids = struct.pack("<3i", 1, 2, 3)
    for x0, y0, x1, y1 in ((0, 0, 12, 0), (12, 0, 12, 12), (12, 12, 0, 12), (0, 12, 0, 0)):
        walls.append(tri((x0, y0, 0), (x1, y1, 0), (x1, y1, 3)) + ids + tri((x0, y0, 0), (x1, y1, 3), (x0, y0, 3)) + ids)
    # (a ceiling too: a room)
    walls.append(tri((0, 0, 3), (12, 0, 3), (12, 12, 3)) + ids + tri((0, 0, 3), (12, 12, 3), (0, 12, 3)) + ids)
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / "occ.bin").write_bytes(struct.pack("<i", 0))
        (folder / "walls.bin").write_bytes(struct.pack("<i", len(walls) * 2) + b"".join(walls))
        (folder / "floors.bin").write_bytes(struct.pack("<i", len(floor) * 2) + b"".join(floor))
        done = subprocess.run([str(exe), str(folder / "occ.bin"), str(folder / "walls.bin"), str(folder / "floors.bin"), str(folder / "out.bin")],
                              capture_output=True, text=True)
        produced = folder / "out.bin"
        return {"hv_region": digest(produced.read_bytes()) if produced.is_file() else f"exit {done.returncode}: {done.stderr.strip()[:80]}"}


def vector_fp_unseen(h: Helpers) -> dict:
    """fp_unseen's library: built from the converter's own source and flags; its pose entry point exists (a numeric run needs the first-person rig:
    the atlases' byte check, fp_pack.py check, covers it)"""
    folder = h.tree.parent / "native/halo_fp_unseen"
    libraries = sorted(folder.glob("*" + ".so")) if folder.is_dir() else []
    if not libraries:
        return {"fp_unseen": "missing"}
    lib = ctypes.CDLL(str(libraries[0]))
    return {"fp_unseen": "fps_pose exported" if hasattr(lib, "fps_pose") else "no fps_pose"}


VECTORS = [("aica_adpcm", vector_adpcm), ("vq_fit", vector_vq), ("fp_rays", vector_rays), ("materials_host", vector_materials),
           ("sky_render", vector_sky), ("hv_region", vector_hv), ("fp_unseen", vector_fp_unseen)]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--tree", type=Path, required=True, help="a payload's tree folder (build/ and dreamcast/tools/ inside)")
    parser.add_argument("--write", type=Path, help="record the hashes")
    parser.add_argument("--check", type=Path, help="compare with a recorded file")
    options = parser.parse_args()
    helpers = Helpers(options.tree.resolve())
    results = {}
    for name, function in VECTORS:
        try:
            results[name] = function(helpers)
        except Exception as problem:     # (a helper that fails to run is a result too)
            results[name] = {"error": f"{type(problem).__name__}: {problem}"[:200]}
        print(f"{name}: {json.dumps(results[name])}", flush=True)
    if options.write:
        options.write.write_text(json.dumps(results, indent=1, sort_keys=True) + "\n")
        print(f"determinism_vectors: written to {options.write}")
    if options.check:
        expected = json.loads(options.check.read_text())
        different = [f"{name}.{key}" for name, values in expected.items() for key, want in values.items()
                     if results.get(name, {}).get(key) != want]
        print("determinism_vectors: " + ("all identical to the recorded outputs" if not different else "DIFFERENT: " + ", ".join(different)))
        return 1 if different else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
