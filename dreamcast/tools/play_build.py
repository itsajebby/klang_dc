#!/usr/bin/env python3
"""Make a playtest program for the console, from this tree, in one command (an internal note).

    play_build.py                      # build play-YYYYMMDD-<short sha>, stage it in <main checkout>/build/dcload/play/
    play_build.py --jobs 2             # ninja's jobs (default 2: several builds share the machine)
    play_build.py --loud               # DIAGNOSIS ONLY: without --dcload-quiet, the game's lines reach the log (and hitch)
    play_build.py --check              # print the build.py arguments and the stamp, build nothing
    play_build.py --release            # the PLAYTEST DISC (below): the one program with split screen, System Link and Dreamcast
                                       # Live; builds the program, prints the disc command
    play_build.py --release --make-disc [--title "277 PLAYTEST" --hardware PLAYTEST]  # ... and makes the disc (14 maps: about
                                       # an hour, or minutes with the base disc's maps staged; ask the user first)
    play_build.py --tree DIR ...       # build in another checkout (the main checkout: a worktree's build loses the PGO layout)

A playtest program is main's defaults at the shipping effects tier, sent over dcload-ip to the base disc (disc 244's
successors: an internal note), that boots to Halo's own main menu and is played with real controllers. It is not a bench:

  - no init.txt map (an EMPTY init.txt in its /pc directory hides the base disc's own, which boots Blood Gulch);
  - no --playtest (no profile made for you, no target, no map-switch keys), no scripted input, no perf overlay, no QR;
  - --dcload-quiet: the game's lines never reach dcload (each is a ~40 ms round trip with interrupts off: a hitch).
    Only the guard's own lines do: its heartbeat every 30 s and a hang's report;
  - the guard is kept (it is how the Mac knows the program lives and hands the console back after a hang), but made
    to suit a game: no run cap (24 h), no tick watchdog (the pause menu holds the ticks), and the frames watchdog at
    120 s (a map's load presents no frames);
  - everything else is main's defaults: the VMU scores on, the profiler off.

It stages `halo.elf`, `pc/init.txt` and `README.txt` in `build/dcload/play/NAME/` of the MAIN checkout, and records the
commit in `build/dcload/play/LAST` so the next README can list the D-rows added since. It sends nothing to the console.

THE PLAYTEST DISC (--release; the user, 2026-11-13: the dcload playtest may keep what helps us test, but "when we validate it
and create a disc image of it, I don't want that stuff included"; and 2026-11-17: "All playtests should be the same recipe as the
multiplayer disc we hope to ship, from this point forward"). So --release always builds THE ONE PROGRAM (build.py --one-program,
D132: split screen, System Link and Dreamcast Live in one image, its own build directory build/dreamcast-one) and the disc carries
the lobby and relay server's address in its network.txt (--live-server, default: this Mac's LAN address, port 5155). A disc
without the network (the dcload test build's shape) is never a playtest. The same program as the dcload playtest's, cleaned for a disc: no
dcload guard or heartbeat, no perf overlay or QR, no on-screen debug or error text (terminal.c: only a halt or an assert), no
scripted input, no --playtest; none of the game's debug and measurement code (build.py --release-cut: the profile, frame
statistics, debug console, cheats' console commands, rasterizer debug and profile, telnet, debug keys, the bench's route, KOS's
banner and dcload and framebuffer consoles); and the VMU's ONE fixed screen, the fps large and the 5% low beneath it in small text
(build.py --vmu-fps-only: no worst-frame line, no page dots, no cycling, no match-score page). It is a disc, not a dcload
program: the maps are on the disc, so there is no stamp to match (the maintainer has the maps of the base disc: stage them in the
build directory's maps/, trim/ and disc/maps/ and make_disc.sh converts nothing). Dreamcast Live needs the relay running on the
Mac (the the relay server server --bind ADDRESS), System Link two consoles on one LAN. The serial port's prints stay
(nothing reads them without a cable).

The maps must be the base disc's: the program carries the stamp of the maps it was built for, and dcload_run.py refuses a
program whose stamp is not the disc's. Build against the disc the console runs: DCLOAD_BASE_DIR=<its folder> (a disc
made with dcload_base.py make --hold is in build/hardware/next-swap/NNN-DCLOAD-BASE/), or --allow-map-mismatch to build
anyway (the program is then marked in its README and dcload_run.py will not send it without its own flag).
"""

import argparse
import datetime
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dcload_base  # noqa: E402  (the base disc's stamp and the scene's)

ROOT = Path(__file__).resolve().parents[2]
SCENE = "play"                 # bench.py's scene: the maps and the build arguments, also the Flycast disc's
TIER = "half"                  # the shipping effects tier (the working rules: every multiplayer run)
HANG_SECONDS = 120             # (a map's load presents no frames: a hang is a frames stall this long)
RUN_CAP_SECONDS = 86400
RELEASE_EXTRA = ""            # (more build.py switches for the playtest disc)
LIVE_PORT = 5155              # (the relay server's default)
KNOWN = Path(__file__).with_name("play_known.txt")   # the known problems, one a line, kept by hand


def git(*words: str, cwd: Path | None = None) -> str:
    return subprocess.run(["git", "-C", str(cwd or ROOT), *words], capture_output=True, text=True).stdout.strip()


def build_arguments(stamp: str, loud: bool, one_program: bool = False, vmu_fps: bool = False) -> str:
    bench = dcload_base.bench_module()
    args = bench.SCENES[SCENE]["build_args"]
    if one_program:
        # (D132: the one program's split screen is the menus' game over its own loopback: no --menu-start with it)
        args = args.replace("--menu-start", "--one-program")
    if vmu_fps:
        args += " --vmu-fps-only"
    # (phase BR1: the bug report's crash screen and record, in every play build)
    args += " --bug-report"
    guard = (f"--dcload-console --dcload-stamp {stamp} --dcload-run-cap {RUN_CAP_SECONDS} "
             f"--dcload-hang-seconds {HANG_SECONDS} --dcload-no-tick-check")
    return f"{args} {guard}" + ("" if loud else " --dcload-quiet")


def release_arguments(release_number: int = 0) -> str:
    """the playtest disc's build.py arguments: the playtest's with the one program (D132: split screen, System Link and Dreamcast
    Live), none of the dcload or debug switches, and the VMU's one screen"""
    bench = dcload_base.bench_module()
    # (--release-cut, phase REL: none of the debug and measurement code, about 55 KB of the image; on here and nowhere else)
    play = bench.PLAY_BUILD_ARGS.replace("--menu-start", "--one-program")
    # (--bug-report, phase BR1: the crash screen and the record's QR code, an internal note)
    # (task SPE, user 2026-12-18: serial PPP ships as experimental: --serial-ppp in the image, off at run time until
    # network.txt's network.serial_ppp names a rate; the project plan D250)
    # (--release-number N, the release's number (version MAJOR*100+MINOR: 0.1 is 1) in the bug report's record: reports.py finds the
    # release's symbols by it; 0 is a playtest that is not a release)
    number = f" --release-number {release_number}" if release_number else ""
    return f"{play} --vmu-fps-only --release-cut --bug-report --serial-ppp{number} {RELEASE_EXTRA}".strip()


def disc_recipe() -> tuple:
    """the playtest disc's maps (paths under the checkout) and make_disc.sh's TRIM_ARGS and CONVERT_ARGS: also the builder's
    recipe (dreamcast/tools/builder/make_payload.py), so the two never differ"""
    scene = dcload_base.bench_module().SCENES[SCENE]
    return (list(scene["maps"]), f"{scene['trim_args']} --effects-tier {TIER}",
            f"{scene.get('convert_args', '')} --effects-tier {TIER} --jobs 2")


def lan_address() -> str:
    """this Mac's LAN address (the relay's, and the disc's baked server): en0's"""
    for interface in ("en0", "en1"):
        found = subprocess.run(["ipconfig", "getifaddr", interface], capture_output=True, text=True).stdout.strip()
        if found:
            return found
    return ""


def release(args, main_checkout: Path) -> int:
    bench = dcload_base.bench_module()
    arguments = release_arguments(args.release_number)
    build_dir = args.build_dir or "build/dreamcast-one"
    if args.build_dir:
        arguments += f" --build-dir {build_dir}"
    maps, trim, convert = disc_recipe()
    maps = " ".join(maps)
    # (Dreamcast Live: the lobby and relay server's numeric address, read from the disc's network.txt (dc_config.c): phase R2.
    # The disc's root file is made here and copied to the root by make_disc.sh's EXTRA_FILES. The default is this Mac's LAN
    # address: the relay runs here. A playtest disc always carries it)
    server = args.live_server or (f"{lan_address()}:{LIVE_PORT}" if lan_address() else "")
    if not server:
        print("play_build: no LAN address for the relay (ipconfig getifaddr en0 is empty): pass --live-server A.B.C.D[:PORT]",
              file=sys.stderr)
        return 2
    folder_extra = ROOT / "build/play-extra" / Path(build_dir).name
    folder_extra.mkdir(parents=True, exist_ok=True)
    (folder_extra / "network.txt").write_text(f'network.live_server = "{server}"\n')
    extra = f'EXTRA_FILES="{folder_extra / "network.txt"}" '
    disc_command = (f'HALO_DC_BUILD_DIR={build_dir} ' + extra + (f'DISC_TITLE="{args.title}" ' if args.title else "") +
                    f'TRIM_ARGS="{trim}" CONVERT_ARGS="{convert}" NINJA_JOBS={args.jobs} '
                    f"dreamcast/tools/make_disc.sh --convert {'--hardware ' + args.hardware + ' ' if args.hardware else ''}{maps}")
    sha = git("rev-parse", "--short=8", "HEAD")
    name = args.name or f"play-release-{datetime.date.today():%Y%m%d}-{sha}"
    print(f"play_build: release {name}\nplay_build: build.py {arguments}")
    print(f"play_build: the disc: {disc_command}")
    if args.check:
        return 0
    setup = "source ~/toolchains/dc/kos/environ.sh"
    commands = [f"python3 dreamcast/build.py {arguments}"]
    commands += [disc_command] if args.make_disc else [f"ninja -j {args.jobs} -C {build_dir}"]
    for command in commands:
        print(f"play_build: {command}", flush=True)
        if subprocess.run(["bash", "-c", f"{setup} && {command}"], cwd=ROOT).returncode:
            return 1
    # (the VMU's fps counter is part of every playtest and release disc: user, 2026-11-17)
    options_file = ROOT / build_dir / "build_options.txt"
    options = options_file.read_text() if options_file.exists() else ""
    missing = [flag for flag in ("--vmu-fps-only", "--vmu-profiler", "--vmu-profiler-fps") if flag not in options]
    if missing:
        print(f"play_build: the build's options lack {', '.join(missing)}: the VMU's fps counter is not on", file=sys.stderr)
        return 1
    folder = main_checkout / "build/play-release" / name
    folder.mkdir(parents=True, exist_ok=True)
    notes = [f"{name}   (commit {git('rev-parse', 'HEAD')[:12]})", "",
             "The playtest disc (play_build.py --release): the one program, split screen, System Link and Dreamcast Live; no overlay,",
             "QR, debug or error text, prints to dcload or guard; the VMU shows one screen, the fps large and the 5% low in small text.",
             f"Dreamcast Live's server on the disc: {server} (the relay runs on the Mac).", "",
             f"build.py {arguments}", f"disc: {disc_command}", ""]
    if args.make_disc:
        shutil.copy2(ROOT / build_dir / "halo-test.cdi", folder / "halo.cdi")
        notes.append("halo.cdi: the disc, 13 maps and the menus; boot it as any swap disc (GDEMU card swap).")
    (folder / "README.txt").write_text("\n".join(notes) + "\n")
    print(f"play_build: staged {folder}")
    return 0


NUMBER_SCENES = (("bloodgulch-4p-ctf-effects-half-headless", "Blood Gulch CTF 4p"),
                 ("damnation-4p-ctf-effects-half-headless", "Damnation CTF 4p"))


def console_numbers() -> dict:
    """the latest console reading of each measured scene in dreamcast/bench/hardware.json: {label: (frame_ms, commit, read)}"""
    import json
    path = ROOT / "dreamcast/bench/hardware.json"
    if not path.exists():
        return {}
    runs = json.loads(path.read_text()).get("runs", {})
    found = {}
    for scene, label in NUMBER_SCENES:
        readings = [r for r in runs.get(scene, []) if isinstance(r, dict) and r.get("frame_ms")]
        if readings:
            last = readings[-1]
            found[label] = (last["frame_ms"], last.get("commit", "?"), last.get("read", "?"))
    return found


CHECKLIST = [
    "Start a game from the menus with 1, 2, 3 and 4 pads: each pad presses A to join, then chooses a profile (the pad that presses A on the last Select Profile owns the next screens).",
    "Try each game type you like (Slayer, CTF, King, Oddball, Race); let one end and use Pick Game (the lobby again, same settings).",
    "Leave Game from the pause menu: with 3-4 players the game goes on; with 2, one leaving ends it (the Xbox's rule).",
    "Watch the VMU in controller A's slot for the playtest's pages (fps with the 5% low, then the bench lines and the match score).",
    "Make a profile, change its name and colour, Controller Setup (presets) and Advanced Setup, Save Changes; power-cycle and check it is there.",
    "Anything that hitches, flashes or stops: note the map, the game type and the pad count.",
]


def d_rows(text: str) -> dict:
    """the project plan's decision rows: {'D117': the row}"""
    rows = {}
    for line in text.splitlines():
        found = re.match(r"\| (D\d+[a-z]?) \| (.*)", line)
        if found:
            rows[found.group(1)] = found.group(2)
    return rows


def changes_since(previous: str | None) -> list:
    """README lines: the merges and the D-rows added since the last staged program's commit"""
    if not previous or not git("cat-file", "-t", previous):
        return ["(no earlier playtest program on record: everything in main is new)"]
    lines = []
    merges = git("log", "--merges", "--format=%h %s", f"{previous}..HEAD").splitlines()
    for merge in merges:
        lines.append("merge: " + re.sub(r"^(\w+) Merge ", r"\1 ", merge)[:150])
    before = d_rows(git("show", f"{previous}:the project plan"))
    after = d_rows((ROOT / "the project plan").read_text())
    for key in sorted(set(after) - set(before), key=lambda k: int(re.sub(r"\D", "", k))):
        row = re.sub(r"\*\*", "", after[key])
        lines.append(f"{key}: {row[:280].rstrip()}{'...' if len(row) > 280 else ''}")
    return lines or ["(no merges or D-rows since)"]


def readme(name: str, stamp: str, mismatch: bool, previous: str | None, loud: bool, main: Path,
           previous_numbers: dict | None = None, one_program: bool = False, vmu_fps: bool = False) -> str:
    previous_numbers = previous_numbers or {}
    sha = git("rev-parse", "HEAD")
    known = [line.strip() for line in KNOWN.read_text().splitlines() if line.strip() and not line.startswith("#")] \
        if KNOWN.exists() else []
    out = [f"{name}   (commit {sha[:12]}, {datetime.datetime.now():%Y-%m-%d %H:%M})", ""]
    out += ["Halo multiplayer for the Dreamcast: boots to Halo's own main menu. Real controllers, no debug output, no overlay.",
            "Make or choose a profile (the on-screen keyboard; it is saved on the VMU in controller A's slot), Multiplayer,",
            "Split Screen, press A on each controller to join, Select Map, Select Gametype, Enlisted Players (team games: Select",
            "Teams), A starts a 10 s countdown and a second A starts at once. Start pauses (Resume Game / Leave Game); at the end the",
            "Postgame Carnage Report offers quit or pick game (back to the lobby with the same settings; B there changes them).",
            "To leave the program, reset the console (or run the --reset command below): the main menu has no way out, as on the Xbox.", ""]
    out += ["RUN (the console at dcload-ip's address screen; the Mac in this folder):", "",
            f'  cd "{main}"',
            f"  python3 dreamcast/tools/dcload_run.py build/dcload/play/{name}/halo.elf \\",
            f"      --pc build/dcload/play/{name}/pc --expect-heartbeat --heartbeat-gap 90 --ip $DCLOAD_IP", "",
            "  The log (build/dcload/halo-*.log) holds only the guard's lines: a heartbeat every 30 s, and a hang's report.",
            "  Back to the address screen:  python3 dreamcast/tools/dcload_run.py --reset --ip $DCLOAD_IP", ""]
    out += [f"Maps: stamp {stamp}" + ("   ** NOT the base disc's stamp: dcload_run.py will refuse it **" if mismatch else
            "   (the base disc's: dcload_run.py checks it)"),
            "Effects tier: half (the shipping tier). " + ("VMU: the fps and the 5% low only (--vmu-fps-only)." if vmu_fps else
                                                          "VMU scores: on (D114). VMU profiler: off."),
            "Build: " + ("LOUD (the game's lines reach the log and hitch: diagnosis only)" if loud else "quiet (--dcload-quiet)")]
    if one_program:
        out += ["Program: THE ONE PROGRAM (build.py --one-program, D132): split screen, System Link and Dreamcast Live in one image.",
                "  OVER DCLOAD ONLY SPLIT SCREEN WORKS: dcload-ip holds the broadband adapter, so System Link and Dreamcast Live",
                "  cannot be entered from this run (entering one takes the adapter, and the session ends: reset the console). LAN",
                "  needs a disc of the one program."]
    out += [""]
    out += ["KNOWN PROBLEMS:"] + [f"  - {line}" for line in known] if known else ["KNOWN PROBLEMS: none listed"]
    now = console_numbers()
    out += ["", "CONSOLE NUMBERS (dreamcast/bench/hardware.json, the latest dcload reading of each scene; frame ms at 4 views, half tier):"]
    for label, (frame, commit, read) in now.items():
        before = previous_numbers.get(label)
        out.append(f"  - {label}: {frame} ms (commit {commit}, read {read})" +
                   (f"; the last playtest's: {before[0]} ms (commit {before[1]})" if before else "; no earlier playtest on record"))
    if not now:
        out.append("  - (no reading in hardware.json)")
    out += ["", "WHAT TO TRY:"] + [f"  - {line}" for line in CHECKLIST]
    out += ["", "CHANGED since the last playtest program:"] + [f"  - {line}" for line in changes_since(previous)]
    out += ["", f"Make it again: python3 dreamcast/tools/play_build.py   (an internal note)", ""]
    return "\n".join(out)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--jobs", type=int, default=2, help="ninja's jobs (default 2)")
    parser.add_argument("--loud", action="store_true", help="DIAGNOSIS ONLY: no --dcload-quiet")
    parser.add_argument("--one-program", action="store_true",
                        help="the one program (D132: split screen, System Link and Dreamcast Live in one image; its own build "
                             "directory). Over dcload only its split screen works: dcload-ip holds the adapter")
    parser.add_argument("--build-dir", help="--release: a build directory of its own (default build/dreamcast-one), e.g. build/dreamcast-one-277")
    parser.add_argument("--live-server", metavar="A.B.C.D[:PORT]", help="--release: the lobby and relay server's numeric address, written to "
                                                                        "the disc's network.txt (Dreamcast Live); default this Mac's LAN address, port 5155")
    parser.add_argument("--release-number", type=int, default=0, metavar="N", help="with --release: the release's number, MAJOR*100+MINOR (0.1 is 1): in the bug report's record, and the key reports.py finds the release's symbols by")
    parser.add_argument("--tree", metavar="DIR", help="build in another checkout of this repository (the main checkout: a worktree's "
                                                      "program loses the PGO layout); the maps, scenes and git come from it")
    parser.add_argument("--title", help="--release --make-disc: the GD Menu title (a swap folder's \"NN SHORT NAME\")")
    parser.add_argument("--hardware", metavar="NAME", help="--release --make-disc: also file the disc as make_disc.sh --hardware NAME "
                                                          "(build/hardware/<sha>/NAME: halo.cdi, halo.elf, options.txt)")
    parser.add_argument("--vmu-fps-only", action="store_true",
                        help="the VMU shows only the fps and the 5%% low (build.py --vmu-fps-only), as the release's")
    parser.add_argument("--build-args", default="",
                        help="a LISTEN program: build.py switches on top of main's defaults (a candidate the user is to "
                             "hear before it goes on, e.g. SND2's --sound-update-half --sound-close-keep); name it with "
                             "--name")
    parser.add_argument("--allow-map-mismatch", action="store_true", help="build although the maps' stamp is not the base disc's")
    parser.add_argument("--check", action="store_true", help="print the build arguments and the stamp; build nothing")
    parser.add_argument("--name", help="the program's name (default play-YYYYMMDD-<short sha>)")
    parser.add_argument("--base", metavar="DIR", help="the base disc's folder (its STAMP): sets DCLOAD_BASE_DIR. One command, a named "
                        "disc: play_build.py --base build/hardware/next-swap/267-DCLOAD-BASE; the same with --release")
    parser.add_argument("--release", action="store_true", help="the validated disc's clean profile (docstring), not the dcload program")
    parser.add_argument("--make-disc", action="store_true", help="with --release: also make the disc (14 maps, about an hour)")
    args = parser.parse_args()

    global ROOT
    if args.tree:
        ROOT = Path(args.tree).resolve()
    if args.base:
        os.environ["DCLOAD_BASE_DIR"] = str(Path(args.base).resolve())
    main_checkout = dcload_base.main_checkout()
    if args.make_disc and not args.release:
        parser.error("--make-disc goes with --release")
    if args.release:
        return release(args, main_checkout)
    stamp = dcload_base.program_stamp(SCENE, TIER)
    have, where = dcload_base.base_stamp()
    mismatch = have != stamp
    sha = git("rev-parse", "--short=8", "HEAD")
    dirty = bool(git("status", "--porcelain", "--untracked-files=no"))
    name = args.name or f"play-{datetime.date.today():%Y%m%d}-{sha}"
    arguments = build_arguments(stamp, args.loud, args.one_program, args.vmu_fps_only)
    build_dir = "build/dreamcast-one" if args.one_program else "build/dreamcast"
    if args.build_args:
        arguments = f"{arguments} {args.build_args}"
    print(f"play_build: {name}{' (tree has uncommitted changes)' if dirty else ''}")
    print(f"play_build: maps stamp {stamp}")
    print(f"play_build: base disc  {have} ({where})")
    print(f"play_build: build.py {arguments}")
    if mismatch and not args.allow_map_mismatch:
        print("play_build: the maps are not the base disc's: build against the disc the console runs (DCLOAD_BASE_DIR=...) "
              "or pass --allow-map-mismatch", file=sys.stderr)
        return 2
    if args.check:
        return 0
    if dirty:
        print("play_build: warning: the tree has uncommitted changes; the name's sha does not name this program", file=sys.stderr)
    setup = "source ~/toolchains/dc/kos/environ.sh"
    for command in (f"python3 dreamcast/build.py {arguments}", f"ninja -j {args.jobs} -C {build_dir}"):
        print(f"play_build: {command}", flush=True)
        result = subprocess.run(["bash", "-c", f"{setup} && {command}"], cwd=ROOT)
        if result.returncode:
            return result.returncode
    stage = main_checkout / "build/dcload/play"
    folder = stage / name
    (folder / "pc").mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / build_dir / "halo-stripped.elf", folder / "halo.elf")
    (folder / "pc/init.txt").write_text("")      # (empty: hides the base disc's init.txt, whose map_name boots Blood Gulch)
    last = stage / "LAST"
    previous, previous_numbers = None, {}
    if last.exists() and last.read_text().strip():
        lines = last.read_text().splitlines()
        previous = lines[0].split()[0]
        if len(lines) > 1:
            try:
                import json
                previous_numbers = {k: tuple(v) for k, v in json.loads(lines[1]).items()}
            except ValueError:
                pass
    text = readme(name, stamp, mismatch, previous, args.loud, main_checkout, previous_numbers, args.one_program, args.vmu_fps_only)
    import json
    if args.loud:
        # (a diagnosis program is not a playtest: LAST, the next README's "since", stays; the symbols are kept for addr2line)
        shutil.copy2(ROOT / build_dir / "halo.elf", folder / "halo-symbols.elf")
        text = ("*** FOR DIAGNOSIS ONLY, NOT A PLAYTEST: the game's own lines reach the log (each is a ~40 ms hitch). Its job: the\n"
                "*** log's \"EXCEPTION halt at ADDR\" names the failing assert: sh-elf-addr2line -e halo-symbols.elf ADDR\n\n") + text
    else:
        last.write_text(f"{git('rev-parse', 'HEAD')} {name}\n{json.dumps(console_numbers())}\n")
    (folder / "README.txt").write_text(text)
    print(f"play_build: staged {folder}")
    print((folder / "README.txt").read_text())
    return 0


if __name__ == "__main__":
    sys.exit(main())
