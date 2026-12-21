#!/usr/bin/env python3
"""The searches' results a payload carries (phase BLD; the user's rule, 2026-12-02: the player's machine applies
decisions, it does not search for them): convert_map/results.py's.

    make_results.py IMAGE [--payload build/builder-payload] [--work DIR] [--jobs 5]

Runs the builder on IMAGE with the payload as it is, minus any results (every search made, as the port's own
conversion makes it), recording each search's result (HALO_RESULTS_RECORD); merges them into PAYLOAD/results.json.bz2
(a key recorded by two maps must agree) and records its hash in the recipe. The recording run's disc is the reference
the payload's next run is held to byte for byte (--check: the payload run again with the results, its 28 map files
against the recording's)."""

import argparse
import bz2
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
ROOT = TOOLS.parents[1]
sys.path.insert(0, str(TOOLS))


def build(image: Path, payload: Path, out: Path, jobs: int, env: dict) -> float:
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    started = time.time()
    command = [sys.executable, "-I", str(TOOLS / "build_disc.py"), str(image), "--out", str(out), "--payload", str(payload),
               "--keep-work"] + (["--jobs", str(jobs)] if jobs else [])
    with open(out / "build.log", "w") as log:
        result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, env=env)
    if result.returncode:
        sys.exit(f"make_results: the builder failed (exit {result.returncode}): {out / 'build.log'}")
    return time.time() - started


def map_files(out: Path) -> dict:
    stage = out / "halo-dc-work/disc/maps"
    return {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(stage.iterdir()) if p.is_file()}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("image", type=Path)
    parser.add_argument("--payload", type=Path, default=ROOT / "build/builder-payload")
    parser.add_argument("--work", type=Path, default=ROOT / "build/builder-results")
    parser.add_argument("--jobs", type=int, default=0)
    parser.add_argument("--check", action="store_true", help="also run the payload with the results and compare")
    options = parser.parse_args()
    payload = options.payload.resolve()
    carried = payload / "results.json.bz2"
    aside = payload / "results.json.bz2.aside"
    if carried.exists():
        carried.replace(aside)
    record = options.work / "record"
    shutil.rmtree(record, ignore_errors=True)
    env = dict(os.environ, HALO_RESULTS_RECORD=str(record))
    env.pop("HALO_RESULTS", None)
    try:
        seconds = build(options.image, payload, options.work / "searched", options.jobs, env)
    except SystemExit:
        if aside.exists():
            aside.replace(carried)
        raise
    aside.unlink(missing_ok=True)
    from convert_map import results
    merged = results.merge(record)
    blob = bz2.compress(json.dumps(merged, sort_keys=True, separators=(",", ":")).encode(), 9)
    carried.write_bytes(blob)
    recipe_path = payload / "recipe.json"
    recipe = json.loads(recipe_path.read_text())
    recipe["results_sha256"] = hashlib.sha256(blob).hexdigest()
    recipe.pop("payload_id", None)
    recipe["payload_id"] = hashlib.sha256(json.dumps(recipe, sort_keys=True).encode()).hexdigest()[:16]
    recipe_path.write_text(json.dumps(recipe, indent=1) + "\n")
    reference = map_files(options.work / "searched")
    (options.work / "reference.json").write_text(json.dumps(reference, indent=1) + "\n")
    print(f"make_results: the searching run {seconds / 60:.1f} min; {', '.join(f'{k} {len(v)}' for k, v in merged.items())}; "
          f"results.json.bz2 {len(blob):,} bytes", flush=True)
    if options.check:
        env = dict(os.environ)
        env.pop("HALO_RESULTS_RECORD", None)
        seconds = build(options.image, payload, options.work / "applied", options.jobs, env)
        applied = map_files(options.work / "applied")
        same = [n for n in reference if applied.get(n) == reference[n]]
        print(f"make_results: the applying run {seconds / 60:.1f} min; {len(same)} of {len(reference)} map files "
              f"byte-identical to the searching run's", flush=True)
        if len(same) != len(reference) or set(applied) != set(reference):
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
