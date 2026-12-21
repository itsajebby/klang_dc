#!/usr/bin/env python3
"""The first-person atlases by recipe (phase BLD; the maintainer's pick, 2026-12-02: re-baked from the player's own disc,
option B): plain Python, no numpy.

    fp_pack.py check --map UNPACKED_MAP [--out FP.json] [--jobs 5]    # the port's side: every recipe against the
                                                                     # committed atlas; the corrections; FP.json
    fp_pack.py bake --map UNPACKED_MAP --data FP.json --out DIR [--jobs 5]   # the builder's side: the atlases

The recipes (builder/fp/recipes.json: a design, the bake's options, the steps and the fitted gains: fp_fit.py) and the
designs (builder/fp/designs.json.bz2: ours, from fpr2_hard.py / fpr2_arms.py / fpr_rifle.py and the Blender unwrap,
unrounded) run through fp_bake.py on the scene fpr2_scene.py makes from the map. `check` bakes all 38, compares each
with convert_map/fp_redesign's atlas texel for texel, keeps the differences as corrections (a texel, a channel, a step)
and proves the corrected atlases' PNG files byte for byte. FP.json (recipes, designs, corrections) is what the builder
carries; `bake` writes the 38 PNG files from it and the player's map."""

import argparse
import bz2
import json
import subprocess
import sys
import tempfile
import time
from multiprocessing import Pool
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(HERE))
import fp_bake  # noqa: E402

ATLASES = TOOLS / "convert_map/fp_redesign"

def scenes_for(atlases, map_path, out, python=None):
    """python: the command that runs a script as `python3 -I` would (the builder's: build_disc.py --child)"""
    # (fpr2_scene.py's scene for each model the recipes bake, each in its own folder: the weapons' base maps share file
    # names, so one scene a weapon, as the bakes were made)
    models = sorted({r.get("model") or r.get("idle_weapon", "assault rifle") for r in atlases.values()})
    command = python or [sys.executable, "-I"]
    for m in models:
        d = Path(out) / m.replace(" ", "_")
        if not (d / "scene.json").exists():
            d.mkdir(parents=True, exist_ok=True)
            subprocess.run(command + [str(TOOLS / "fpr2_scene.py"), str(map_path), str(d / "scene.json"),
                                      "--weapons", m, "--every", "1000"], check=True, stdout=subprocess.DEVNULL)
    return {m: str(Path(out) / m.replace(" ", "_")) for m in models}


def one(job):
    name, recipe, design, scene_dir, size = job
    started = time.time()
    scene = json.loads((Path(scene_dir) / "scene.json").read_text())
    atlas = fp_bake.run(recipe, design, scene, scene_dir, size)
    return name, atlas.w, atlas.h, atlas.px, time.time() - started


def jobs_of(data, scenes, sizes):
    out = []
    for name, r in data["recipes"]["atlases"].items():
        out.append((name, r, data["designs"][r["design"]], scenes[r.get("model") or r.get("idle_weapon", "assault rifle")],
                    sizes[name]))
    # (the longest first: the 1024 bake)
    return sorted(out, key=lambda j: -j[1]["bake"])


def check(options) -> int:
    recipes = json.loads((HERE / "fp/recipes.json").read_text())
    designs = json.loads(bz2.decompress((HERE / "fp/designs.json.bz2").read_bytes()))
    sizes = {name: fp_bake.load_png(ATLASES / name).w for name in recipes["atlases"]}
    data = {"recipes": recipes, "designs": designs, "sizes": sizes}
    scenes_dir = Path(options.scenes) if options.scenes else Path(tempfile.mkdtemp(prefix="fp-scenes-"))
    scenes = scenes_for(recipes["atlases"], options.map, scenes_dir)
    corrections, report, bad = {}, {}, []
    with Pool(options.jobs) as pool:
        for name, w, h, px, seconds in pool.imap_unordered(one, jobs_of(data, scenes, sizes)):
            target = fp_bake.load_png(ATLASES / name)
            fixes = [(i // 3, i % 3, int(t - v)) for i, (v, t) in enumerate(zip(px, target.px)) if v != t]
            corrections[name] = fixes
            fixed = fp_bake.correct(fp_bake.Atlas(w, h, px), fixes)
            with tempfile.TemporaryDirectory() as tmp:
                same = fp_bake.write_png(Path(tmp) / name, fixed) == (ATLASES / name).read_bytes()
            texels = len({i for i, _, _ in fixes})
            worst = max((abs(d) for _, _, d in fixes), default=0)
            report[name] = dict(texels=w * h, corrected_texels=texels, worst=worst, png_same=same, seconds=round(seconds))
            if not same:
                bad.append(name)
            print(f"fp_pack: {name}: {w}x{h}, {texels} texels corrected (worst {worst}), PNG "
                  f"{'byte-identical' if same else 'DIFFERENT'} ({seconds:.0f} s)", flush=True)
    data["corrections"] = corrections
    committed = HERE / "fp/corrections.json"
    if not options.write and committed.is_file() and json.loads(committed.read_text()) != json.loads(json.dumps(corrections)):
        print("fp_pack: the corrections differ from builder/fp/corrections.json (fp_pack.py check --write)", flush=True)
        bad.append("corrections.json")
    if options.write:
        # (the converter's own copy: a tree without the atlases bakes them with these, fp_redesign.atlas_file)
        (HERE / "fp/corrections.json").write_text(json.dumps(corrections, sort_keys=True, separators=(",", ":")) + "\n")
        (HERE / "fp/sizes.json").write_text(json.dumps(sizes, sort_keys=True, indent=1) + "\n")
    if options.out:
        Path(options.out).write_text(json.dumps(data, separators=(",", ":")))
        packed = len(bz2.compress(Path(options.out).read_bytes(), 9))
        print(f"fp_pack: {options.out}: {Path(options.out).stat().st_size:,} bytes, {packed:,} as bz2", flush=True)
    total = sum(r["corrected_texels"] for r in report.values())
    print(f"fp_pack: {len(report)} atlases, {sum(1 for r in report.values() if r['corrected_texels'] == 0)} exact with no "
          f"correction, {total} texels corrected in all; PNG byte-identical {len(report) - len(bad)} of {len(report)}",
          flush=True)
    if options.report:
        Path(options.report).write_text(json.dumps(report, indent=1) + "\n")
    return 1 if bad else 0


def bake(options) -> int:
    """the builder's side: the 38 atlases from the carried data and the player's map"""
    data = load(options.data) if options.data else dict(committed_data(),
                                                         sizes=json.loads((HERE / "fp/sizes.json").read_text()))
    out = Path(options.out)
    out.mkdir(parents=True, exist_ok=True)
    python = json.loads(options.python) if options.python else None
    scenes = scenes_for(data["recipes"]["atlases"], options.map, Path(options.scenes or out / ".scenes"), python)
    if options.scenes_only:
        return 0
    jobs = [j for j in jobs_of(data, scenes, data["sizes"]) if not options.only or j[0] in options.only.split(",")]
    results = map(one, jobs) if options.jobs == 1 else Pool(options.jobs).imap_unordered(one, jobs)
    for name, w, h, px, seconds in results:
        fixed = fp_bake.correct(fp_bake.Atlas(w, h, px), data["corrections"].get(name, []))
        partial = out / f".{name}.part"
        fp_bake.write_png(partial, fixed)
        partial.replace(out / name)
        print(f"fp: {name} ({seconds:.0f} s)", flush=True)
    return 0


# ---------- the converter's side (convert_map/fp_redesign.atlas_file: a tree without the atlases)

ENGINE = ("builder/fp_bake.py", "builder/fp_pack.py", "builder/fp/recipes.json", "builder/fp/designs.json.bz2",
          "builder/fp/corrections.json", "fpr2_scene.py", "fp_pictures.py", "fpr_scene.py", "image_diff.py")


def committed_data():
    return {"recipes": json.loads((HERE / "fp/recipes.json").read_text()),
            "designs": json.loads(bz2.decompress((HERE / "fp/designs.json.bz2").read_bytes())),
            "corrections": json.loads((HERE / "fp/corrections.json").read_text())}


def exclusive(handle) -> None:
    """an exclusive lock on an open file, waiting for it (fcntl; msvcrt on Windows), released when it is closed"""
    try:
        import fcntl
        fcntl.flock(handle, fcntl.LOCK_EX)
    except ImportError:
        import msvcrt
        while True:
            try:
                msvcrt.locking(handle.fileno(), msvcrt.LK_LOCK, 1)
                return
            except OSError:
                continue


def rebaked(map_path, jobs=None) -> Path:
    """the folder holding every atlas baked from the map's weapons (the converter's, when its tree has none): made once
    and kept in the convert cache under a key of the recipes, the code and the weapons' scenes (not the map: each map
    holds the same weapons, so every map's trim finds the first's); a lock keeps parallel trims from baking it twice"""
    import hashlib
    import os
    import shutil
    import convert_cache
    data = committed_data()
    root = convert_cache.cache_dir() / "fp-atlas"
    root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=root, prefix=".scenes-") as tmp:
        scenes = scenes_for(data["recipes"]["atlases"], map_path, Path(tmp))
        digest = hashlib.sha256()
        for relative in ENGINE:
            digest.update(relative.encode() + b"\0" + (TOOLS / relative).read_bytes())
        for model in sorted(scenes):
            for f in sorted(Path(scenes[model]).iterdir()):
                digest.update(f"{model}/{f.name}".encode() + b"\0" + f.read_bytes())
        folder = root / digest.hexdigest()[:40]
        names = sorted(data["recipes"]["atlases"])
        if all((folder / n).is_file() for n in names):
            return folder
        with open(root / f"{folder.name}.lock", "w") as lock:
            exclusive(lock)
            if all((folder / n).is_file() for n in names):
                return folder
            work = Path(tempfile.mkdtemp(dir=root, prefix=".bake-"))
            try:
                data["sizes"] = json.loads((HERE / "fp/sizes.json").read_text())
                print(f"fp_redesign: baking the {len(names)} first-person atlases from {Path(map_path).name} (once)",
                      flush=True)
                count = jobs or max(1, (os.cpu_count() or 2) // 2)
                jobs_list = jobs_of(data, scenes, data["sizes"])
                results = map(one, jobs_list) if count == 1 else Pool(count).imap_unordered(one, jobs_list)
                for name, w, h, px, seconds in results:
                    fixed = fp_bake.correct(fp_bake.Atlas(w, h, px), data["corrections"].get(name, []))
                    fp_bake.write_png(work / name, fixed)
                shutil.rmtree(folder, ignore_errors=True)
                os.replace(work, folder)
            finally:
                shutil.rmtree(work, ignore_errors=True)
    return folder


def load(path):
    raw = Path(path).read_bytes()
    return json.loads(bz2.decompress(raw) if raw[:3] == b"BZh" else raw)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("action", choices=("check", "bake"))
    parser.add_argument("--map", required=True, type=Path, help="an unpacked Xbox map holding every weapon (bloodgulch)")
    parser.add_argument("--data", default=None, help="bake: the carried FP data")
    parser.add_argument("--out", default=None)
    parser.add_argument("--report", default=None)
    parser.add_argument("--scenes", default=None)
    parser.add_argument("--jobs", type=int, default=5)
    parser.add_argument("--only", default=None, help="bake: these atlases (a comma list)")
    parser.add_argument("--python", default=None, help="bake: the command (JSON list) that runs fpr2_scene.py")
    parser.add_argument("--scenes-only", action="store_true", help="bake: the scenes only")
    parser.add_argument("--write", action="store_true", help="check: write the corrections and sizes into builder/fp")
    options = parser.parse_args()
    return check(options) if options.action == "check" else bake(options)


if __name__ == "__main__":
    sys.exit(main())
