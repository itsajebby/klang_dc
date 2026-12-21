#!/usr/bin/env python3
"""The builder's release, one command (phase BLD; the user, 2026-12-02): every result the payload carries made again
from this tree, the payload built for this system, the builder run twice from the Xbox image (searching, then applying
the carried results) and its 28 map files proved byte for byte, the macOS app packaged; a release folder and a one-page
report.

    release.py IMAGE [--out build/release/<date>-<commit>] [--previous RELEASE] [--build-program] [--allow-dirty]
                     [--live-server ADDRESS:PORT]
                     [--no-app] --version MAJOR.MINOR [--notes NOTES.txt]
    release.py add-asset RELEASE_FOLDER FILE --os windows|linux [--maps-key KEY]   # an archive made on another system
    release.py sign RELEASE_FOLDER                                                  # the manifest signed again

The carried results and how each is made again or checked here:
  results.json.bz2   the searches' results (convert_map/results.py): recorded by the searching run (make_results.py)
  hv.bin             the visibility bakes' results: hv_pack.py from the bake cache, its HVIS sections proved
                     (make_payload.py)
  builder/fp/        the first-person atlases' recipes: every atlas proved against the committed one (make_payload.py)
  sky_soft_rings.json  the ring ribbons: checked against each ring part's key here (they are made by sky_ring_strip.py,
                     numpy; a ring part that changed stops the release)
The report says whether the host C tools changed since the previous release (their sources' hash): if they did, the
Windows and Linux payloads need their own proof (the same byte-equality run on those systems) before they ship.
Updates (phase UPD, an internal note): the release folder's github/ holds exactly what a GitHub release carries:
the archives (KLANG-VERSION-macos.zip, and the Windows and Linux archives added by add-asset), klang-release.json (the
version, the notes, each archive's size and SHA-256, the maps key that says whether a player's built maps stay valid) and its
Ed25519 signature (the key is made once by `ed25519.py keygen`, kept at ~/.config/klang/release_ed25519, never in the
repository). The player's builder verifies that signature against the public key built into it. Publishing stays the
user's step; the report prints the command:  gh release create vVERSION github/* --notes-file github/notes.md --title VERSION
The Dreamcast program's HALO_DC_LIVE_BUILD (dc_kos_net.h) must be the version as MAJOR*100+MINOR (0.1 is 1, 0.2 is 2, 1.0 is 100): the
release stops when the header says otherwise.
The program carries the release's number (build.py --release-number, MAJOR*100+MINOR: 0.1 is 1) in its bug reports; the release stops
if it was built without it. And the release keeps what reports.py needs to name a crash: halo.sym (`nm -n`) and halo.elf of the
program in dreamcast/releases/<program id>/ and dreamcast/releases/<release number>/ (the .sym is committed; the .elf is ignored by git).
Unattended: it stops with the report written on the first failure."""

import argparse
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
sys.path.insert(0, str(HERE))
import ed25519  # noqa: E402
import klang_update  # noqa: E402
# (what the host tools are compiled from: a change needs the other systems' proof)
HOST_SOURCES = ["host/*.c", "builder/hv_region.c", "builder/posix_shim/sys/*.h", "convert_map/fp_unseen.py",
                "convert_map/host_tool.py", "convert_map/materials.py"]


def git(*words) -> str:
    return subprocess.run(["git", "-C", str(ROOT), *words], capture_output=True, text=True).stdout.strip()


def host_digest() -> str:
    digest = hashlib.sha256()
    for pattern in HOST_SOURCES:
        for path in sorted(TOOLS.glob(pattern)):
            digest.update(str(path.relative_to(TOOLS)).encode() + b"\0" + path.read_bytes())
    return digest.hexdigest()[:16]


def run(step: str, command: list, log: Path, report: dict, env=None) -> None:
    started = time.time()
    with open(log, "w") as handle:
        result = subprocess.run([str(c) for c in command], stdout=handle, stderr=subprocess.STDOUT, cwd=str(ROOT), env=env)
    report["steps"].append({"step": step, "minutes": round((time.time() - started) / 60, 1), "ok": result.returncode == 0,
                            "log": log.name})
    if result.returncode:
        raise RuntimeError(f"{step} failed (exit {result.returncode}): {log}")


def check_rings(report: dict) -> None:
    """each carried ring ribbon's key against the release build's maps (sky_soft.py's ring_key)"""
    import sky_soft
    from convert_map.xbox_map import XboxMap
    rings = json.loads((TOOLS / "sky_soft_rings.json").read_text())
    maps = ROOT / "build/dreamcast-one/maps"
    checked = {}
    for path in sorted(maps.glob("*.map")):
        xmap = XboxMap(path)
        for sky in sky_soft.skies_of(xmap):
            if sky.name in checked or sky.ring_part() is None:
                continue
            carried = rings.get(sky.name, {})
            checked[sky.name] = carried.get("key") == sky.ring_key()
    report["rings"] = checked
    if not all(checked.values()):
        raise RuntimeError(f"a ring part changed since its ribbon was chosen: {checked} (sky_ring_strip.py, then "
                           f"sky_soft_rings.json)")


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_live_build(version: str) -> str:
    """HALO_DC_LIVE_BUILD (dc_kos_net.h) is the release's version number (MAJOR*100+MINOR): a console's HELLO carries it, and the games list says
    "update available" to one that is older than the lobby's latest version (phase UPN). Returns a note for the report"""
    header = ROOT / "dreamcast/include/dc_kos_net.h"
    if not header.is_file():
        return "no dc_kos_net.h here"
    import re
    found = re.search(r"^#define HALO_DC_LIVE_BUILD (\d+)", header.read_text(), re.M)
    if not found:
        return "HALO_DC_LIVE_BUILD is not in dc_kos_net.h (phase UPN is not in this tree): not checked"
    want = klang_update.version_number(version)
    if int(found.group(1)) != want:
        raise RuntimeError(f"HALO_DC_LIVE_BUILD is {found.group(1)} in dc_kos_net.h: set it to {want} (version {version}), build the "
                           f"program again (--build-program) and commit, then make the release")
    return f"HALO_DC_LIVE_BUILD {want}"


def check_release_number(build_dir: Path, version: str) -> None:
    """the program was built with --release-number MAJOR*100+MINOR: the bug reports say which release they are from"""
    want = klang_update.version_number(version)
    options = (build_dir / "build_options.txt").read_text() if (build_dir / "build_options.txt").is_file() else ""
    import re
    found = re.search(r"--release-number (\d+)", options)
    if not found or int(found.group(1)) != want:
        raise RuntimeError(f"the program was built {'with --release-number ' + found.group(1) if found else 'without --release-number'}: the release "
                           f"is {want} (version {version}): build it with --build-program")


def keep_symbols(build_dir: Path, version: str) -> list:
    """halo.sym (sh-elf-nm -n) and halo.elf of the release's program in dreamcast/releases/<program id>/ and <release number>/, for
    reports.py: a report's program id is the commit the program was built from (gen/dc_build_id.c)"""
    import re
    ident = re.search(r'halo_dc_build_commit\[\] = "([0-9a-f]+)', (build_dir / "gen/dc_build_id.c").read_text())
    if not ident:
        raise RuntimeError("no build id in the build directory's gen/dc_build_id.c")
    nm = Path.home() / "toolchains/dc/sh-elf/bin/sh-elf-nm"
    elf = build_dir / "halo.elf"
    symbols = subprocess.run([str(nm), "-n", str(elf)], capture_output=True, text=True, check=True).stdout
    kept = []
    for name in (ident.group(1), str(klang_update.version_number(version))):
        folder = ROOT / "dreamcast/releases" / name
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "halo.sym").write_text(symbols)
        shutil.copy2(elf, folder / "halo.elf")
        kept.append(f"dreamcast/releases/{name}/")
    return kept


def finalize_recipe(payload: Path, version: str) -> str:
    """the release's version and the maps key (build_disc's own: every conversion input, results and bakes included) into the
    payload's recipe, after the carried results are in it; returns the key"""
    import build_disc
    recipe_path = payload / "recipe.json"
    recipe = json.loads(recipe_path.read_text())
    maker = build_disc.Build.__new__(build_disc.Build)
    maker.payload, maker.recipe = payload.resolve(), recipe
    recipe["release"], recipe["maps_key"] = version, maker.maps_key()
    recipe_path.write_text(json.dumps(recipe, indent=1) + "\n")
    return recipe["maps_key"]


def write_manifest(github: Path, version: str, commit: str, notes: list, assets: dict) -> None:
    """klang-release.json (assets: {system: {name, size, sha256, maps_key}}) and its signature, from the release key"""
    manifest = {"format": 1, "version": version, "commit": commit, "published": time.strftime("%Y-%m-%d"), "notes": notes, "assets": assets}
    body = (json.dumps(manifest, indent=1) + "\n").encode()
    (github / klang_update.MANIFEST).write_bytes(body)
    key = ed25519.DEFAULT_KEY
    if not key.is_file():
        raise RuntimeError(f"no release key at {key}: run `python3 builder/ed25519.py keygen` once (and back the key up)")
    seed = bytes.fromhex(key.read_text().strip())
    signature = ed25519.sign(seed, body)
    if ed25519.public_key(seed) != klang_update.release_key():
        raise RuntimeError("the release key does not match builder/release_key.txt (the public key the builders carry)")
    (github / klang_update.SIGNATURE).write_bytes(signature)
    (github / "notes.md").write_text(f"# KLANG! {version}\n\n" + "".join(f"- {n}\n" for n in notes))


def make_github(out: Path, version: str, commit: str, notes: list, mac_zip: Path, maps_key: str) -> list:
    github = out / "github"
    shutil.rmtree(github, ignore_errors=True)
    github.mkdir()
    name = f"KLANG-{version}-macos.zip"
    shutil.copy2(mac_zip, github / name)
    assets = {"macos": {"name": name, "size": (github / name).stat().st_size, "sha256": sha256_file(github / name), "maps_key": maps_key}}
    write_manifest(github, version, commit, notes, assets)
    return sorted(p.name for p in github.iterdir())


def add_asset(folder: Path, file: Path, system: str, maps_key: str) -> None:
    """an archive made and proved on another system (Windows, Linux): into github/, its entry in the manifest, signed again"""
    github = folder / "github"
    manifest = json.loads((github / klang_update.MANIFEST).read_text())
    name = f"KLANG-{manifest['version']}-{'windows-x64' if system == 'windows' else 'linux-x86_64'}{''.join(file.suffixes[-2:]) if file.name.endswith('.tar.gz') else file.suffix}"
    shutil.copy2(file, github / name)
    manifest["assets"][system] = {"name": name, "size": (github / name).stat().st_size, "sha256": sha256_file(github / name), "maps_key": maps_key}
    write_manifest(github, manifest["version"], manifest["commit"], manifest["notes"], manifest["assets"])
    print(f"release: {name} added to {github}, manifest signed again")


def write_report(out: Path, report: dict) -> None:
    (out / "report.json").write_text(json.dumps(report, indent=1) + "\n")
    lines = [f"# Builder release {report['name']}", "",
             f"- Commit {report['commit']}{' (uncommitted changes)' if report['dirty'] else ''}, made {report['made']}.",
             f"- Result: **{report['result']}**."]
    if report.get("proof"):
        p = report["proof"]
        lines.append(f"- Byte-equality: {p['same']} of {p['files']} map files identical between the searching run "
                     f"({p['searching_minutes']} min) and the applying run ({p['applying_minutes']} min, the player's).")
    if report.get("payload"):
        lines.append(f"- Payload {report['payload']['id']}: {report['payload']['megabytes']} MB; carried results "
                     f"{report['payload'].get('results_megabytes', '?')} MB ({report['payload'].get('results', '')}).")
    host = report["host_tools"]
    lines.append(f"- Host C tools: {host['digest']}" + (
        f", **changed** since {host['previous_release']} ({host['previous']}): the Windows and Linux payloads need their "
        f"own byte-equality run before they ship." if host["changed"] else
        f", unchanged since {host['previous_release']}: the other systems' last proof stands." if host["previous"] else
        ": no previous release to compare: the Windows and Linux payloads need their own proof."))
    if report.get("rings"):
        lines.append(f"- Ring ribbons: {', '.join(f'{k.split(chr(92))[-1]} ' + ('ok' if v else 'CHANGED') for k, v in report['rings'].items())}.")
    if report.get("app"):
        lines.append(f"- macOS app: {report['app']}.")
    if report.get("symbols"):
        lines.append(f"- Symbols kept for the bug reports: {', '.join(report['symbols'])} (halo.sym is committed; halo.elf stays out of git).")
    if report.get("github"):
        lines.append(f"- Version {report['version']} ({report['live_build']}); github/: {', '.join(report['github'])}. Publishing is the "
                     f"user's step: `gh release create v{report['version']} github/* --notes-file github/notes.md --title {report['version']}`"
                     f" (run in {out}). The Windows and Linux archives join with `release.py add-asset`.")
    lines += ["", "| step | minutes | ok |", "|---|---|---|"]
    lines += [f"| {s['step']} | {s['minutes']} | {'yes' if s['ok'] else 'NO'} |" for s in report["steps"]]
    if report.get("error"):
        lines += ["", f"Stopped: {report['error']}"]
    lines += ["", "Not here: the Windows and Linux payloads (made and proved on those systems: builder/README.md)."]
    (out / "report.md").write_text("\n".join(lines) + "\n")


def main() -> int:
    if len(sys.argv) > 1 and sys.argv[1] == "add-asset":
        sub = argparse.ArgumentParser(prog="release.py add-asset")
        sub.add_argument("command")
        sub.add_argument("folder", type=Path)
        sub.add_argument("file", type=Path)
        sub.add_argument("--os", required=True, choices=["windows", "linux"], dest="system")
        sub.add_argument("--maps-key", default="")
        got = sub.parse_args()
        add_asset(got.folder, got.file, got.system, got.maps_key)
        return 0
    if len(sys.argv) > 1 and sys.argv[1] == "sign":
        folder = Path(sys.argv[2]) / "github"
        m = json.loads((folder / klang_update.MANIFEST).read_text())
        write_manifest(folder, m["version"], m["commit"], m["notes"], m["assets"])
        print("release: manifest signed")
        return 0
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("image", type=Path, help="the Xbox disc image (the byte-equality run's input; never shipped)")
    parser.add_argument("--out", type=Path, default=None)
    parser.add_argument("--previous", type=Path, default=None, help="the previous release folder (default: the newest "
                                                                    "in build/release)")
    parser.add_argument("--build-program", action="store_true", help="play_build.py --release first (the program)")
    parser.add_argument("--live-server", default="107.170.21.75:5155", help="Dreamcast Live's server on the disc, a numeric address (the "
                                                                          "console looks no names up yet)")
    parser.add_argument("--allow-dirty", action="store_true")
    parser.add_argument("--no-app", action="store_true", help="no macOS app")
    parser.add_argument("--version", required=True, help="the release's version, MAJOR.MINOR (0.1 is the first beta release, then 0.2)")
    parser.add_argument("--notes", type=Path, default=None, help="the release notes: one line per note, at most 6 shown to a player")
    options = parser.parse_args()
    version = options.version
    if klang_update.parse_version(version) is None:
        sys.exit(f"release: version {version!r} is not MAJOR.MINOR (0.1, 0.2)")
    notes = [l.strip() for l in options.notes.read_text().splitlines() if l.strip()] if options.notes else []
    commit, dirty = git("rev-parse", "--short=10", "HEAD"), bool(git("status", "--porcelain", "--untracked-files=no"))
    name = f"{time.strftime('%Y-%m-%d')}-{commit}"
    out = (options.out or ROOT / "build/release" / name).resolve()
    releases = ROOT / "build/release"
    previous = options.previous or max((p for p in releases.glob("*") if (p / "report.json").is_file() and p != out),
                                       key=lambda p: p.stat().st_mtime, default=None) if releases.is_dir() else options.previous
    out.mkdir(parents=True, exist_ok=True)
    report = {"name": name, "commit": commit, "dirty": dirty, "made": time.strftime("%Y-%m-%d %H:%M"), "steps": [],
              "result": "failed"}
    old = json.loads((previous / "report.json").read_text()) if previous else {}
    digest = host_digest()
    report["host_tools"] = {"digest": digest, "previous": old.get("host_tools", {}).get("digest"),
                            "previous_release": old.get("name"), "changed": bool(old) and old["host_tools"]["digest"] != digest}
    try:
        if dirty and not options.allow_dirty:
            raise RuntimeError("uncommitted changes: commit them (or --allow-dirty for a trial)")
        report["version"], report["live_build"] = version, check_live_build(version)
        if options.build_program:
            run("program (play_build.py --release)", [sys.executable, TOOLS / "play_build.py", "--release", "--release-number",
                                                      str(klang_update.version_number(version)), "--live-server", options.live_server],
                out / "program.log", report)
        check_release_number(ROOT / "build/dreamcast-one", version)
        report["symbols"] = keep_symbols(ROOT / "build/dreamcast-one", version)
        started = time.time()
        check_rings(report)
        report["steps"].append({"step": "ring ribbons checked", "minutes": round((time.time() - started) / 60, 1), "ok": True,
                                "log": ""})
        payload = out / "payload"
        run("payload (make_payload.py: HV and atlases proved)", [sys.executable, HERE / "make_payload.py", "--out", payload],
            out / "payload.log", report)
        run("results and byte-equality (make_results.py --check)",
            [sys.executable, HERE / "make_results.py", options.image, "--payload", payload, "--work", out / "proof", "--check"],
            out / "results.log", report)
        text = (out / "results.log").read_text()
        import re
        searching = re.search(r"the searching run ([0-9.]+) min; (.*); results.json.bz2 ([0-9,]+) bytes", text)
        applying = re.search(r"the applying run ([0-9.]+) min; (\d+) of (\d+) map files", text)
        report["proof"] = {"searching_minutes": float(searching.group(1)), "applying_minutes": float(applying.group(1)),
                           "same": int(applying.group(2)), "files": int(applying.group(3))}
        maps_key = finalize_recipe(payload, version)
        recipe = json.loads((payload / "recipe.json").read_text())
        report["payload"] = {"id": recipe["payload_id"],
                             "megabytes": round(sum(p.stat().st_size for p in payload.rglob("*") if p.is_file()) / 1e6, 1),
                             "results_megabytes": round(int(searching.group(3).replace(",", "")) / 1e6, 1),
                             "results": searching.group(2)}
        if not options.no_app:
            run("macOS app (package_macos.sh)", ["bash", HERE / "package_macos.sh", "--payload", payload, "--out", out / "app"],
                out / "app.log", report)
            report["app"] = ", ".join(p.name for p in sorted((out / "app").glob("*.zip")))
            report["github"] = make_github(out, version, commit, notes, next((out / "app").glob("*.zip")), maps_key)
        # (the proof's work folders are this Mac's game data: not part of the release)
        shutil.rmtree(out / "proof", ignore_errors=True)
        report["result"] = "ready (macOS)" + (", Windows and Linux need their proof" if report["host_tools"]["changed"] or
                                              not report["host_tools"]["previous"] else "")
        return_code = 0
    except Exception as problem:            # (unattended: the report says where it stopped)
        report["error"] = str(problem)
        return_code = 1
    write_report(out, report)
    print(f"release: {out / 'report.md'}: {report['result']}")
    return return_code


if __name__ == "__main__":
    sys.exit(main())
