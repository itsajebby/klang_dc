#!/usr/bin/env python3
"""The measurement harness: boot a scene, measure it, compare it with its
baseline (the log, the project log, "The optimisation framework").

    bench.py [SCENE] [--build] [--build-args ARGS] [--trace-malloc] [--ram16 | --ram32] [--save-baseline] [--profile]
    bench.py mp --map NAME [--players N] [--tag-cache-size BYTES] [...]
    bench.py SCENE --hardware
    bench.py SCENE [--strict | --no-strict]
    bench.py SCENE --tier NAME [--build | --hardware]
    bench.py SCENE --effects-tier NAME [--build | --hardware]
    bench.py hardware --photo FILE [--photo FILE ...]
    bench.py hardware --log FILE [--log FILE ...]     # a console log's 'qr:' lines (--dcload-console, dcload_run.py)
    bench.py SCENE --cache-model [--cache-model-frames N] [--cache-model-disc DIR]

SCENE is a name in SCENES (menu: ui.map's main menu; bloodgulch: its spawn).
mp is any multiplayer map's spawn with bloodgulch's settings (MP_MAPS, the
one tag cache MP_TAG_CACHE_SIZE); its report and baseline are mp-NAME's
(mp-NAME-BYTES's with another tag cache, mp-NAME-Np's with --players N). The disc is booted in
the local Flycast (its own process, killed by its PID: other runs run
Flycast too). The program's bench: lines (dreamcast/src/dc_bench.c) are
averaged after a warm-up and written, with a screenshot, to
build/dreamcast/bench/<scene>.json and .png. The report is compared with
dreamcast/bench/baselines.json: a timing worse than its baseline by more
than the tolerance is a regression, and the exit status is 1.

--trace-malloc builds with build.py's (the log lists what holds the heap, by
caller). Every scene runs on a stock 16 MB console; --ram32 boots it with
Flycast's 32 MB RAM mod instead (the vertex lists' DEVELOPMENT sizes,
dc_pvr.c), and its report and baseline are <scene>-ram32's. --ram16 is kept
for a scene made for 32 MB.
--build makes the program and the disc first, with the maps' containers
(make_disc.sh --convert: the textures the game draws). --save-baseline records the
run as the scene's baseline. --profile runs the scene in Flycast's
interpreter with its PC sampler instead (much slower) and prints the
functions the scene's frames ran (profile_report.py).

--hardware makes the scene's disc for a console: built with the perf
overlay and the scene's name (build.py --perf-overlay --bench-scene),
filed at build/hardware/<short sha>/SCENE/halo.cdi (make_disc.sh
--hardware), and run once in Flycast to check that its QR code reads back.
The tree must be committed. Its Flycast run is --strict (below). On the
console the overlay's QR code (top right) holds the last five bench lines'
averages; `bench.py hardware --photo FILE` reads it from a photo
(dreamcast/tools/qr_decode.swift, macOS's Vision; sips converts a HEIC
first) into the same JSON as a Flycast run, compares it with the scene's last hardware run and adds it to
dreamcast/bench/hardware.json.

--tier NAME converts the scene's maps at the converter's tier NAME
(convert_map/tiers.py: textures, models and effects sized down together;
xbox, the default, changes nothing): its report, baseline and hardware disc
are SCENE-NAME's. --effects-tier NAME takes the tier's effects alone (its
textures and models the xbox tier's): SCENE-effects-NAME's.

A route scene (bloodgulch-route, hangemhigh-route: build.py --route, the project plan
phase 5 step 1) takes the first player along a fixed route through the map
and measures all of it: its report is the route's averages (each line, as
the bench line names it), its worst frame, the share of its frames over 33,
50 and 66 ms, each step's, and its five worst views (frame, camera and
facing, the lines at that frame), each with a screenshot,
build/dreamcast/bench/<scene>-view-N.png, taken as the program puts the
player back where the view was seen from. Frames where the route puts the
player somewhere (its start, a vehicle boarded, a leg not walked in its
time) are cuts, left out of the measure and reported apart (cut_frames,
cut_worst_ms); the route's own log lines are held to its end, as a line
printed mid-route costs its frame. Its hardware disc's overlay ends the
route with two QR codes, the summary and the views, which `bench.py
hardware --photo FILE` reads into the same report.

--cache-model runs the scene twice: in Flycast as always, and in Flycast's
interpreter with the SH-4 timing model (dreamcast/tools/flycast/README.md,
"The SH-4 timing model"; an internal note), whose
emulated CPU runs on the model's cycles: its bench lines (an A/B disc's
windows, a --stalls build's stall lines) read console-like time. N frames
of it (2) are traced and replayed (dreamcast/tools/sh4_cache_model.cpp):
each bench line's and vertex path's cycles, IPC, dual issue and stall
shares, as the console's stall breakdown gives them. It prints the lines
beside Flycast's and the scene's last console run, and the stalls; the
reports are build/dreamcast/bench/NAME-cache-model-report.json and .log.
--cache-model-disc DIR runs a filed disc (build/hardware/SHA/SCENE) in
place of the scene's own build. The model run takes one to two seconds
a 4-view frame, more when the machine is busy: a 4-view spawn (its load
and seven bench lines), about 20 minutes; an A/B disc of five 300-frame
windows, about 45. dreamcast/tools/cache_model_check.py sets a
run beside a console disc's numbers.

Every run is strict by default: Flycast fails where the console fails
(dreamcast/tools/flycast/README.md; an internal note). The
TA's vertex and object pointer buffers are held to the registers KOS gives
them, and a frame that overflows one never finishes its render (the
console's frozen picture); each misaligned 16-, 32- or 64-bit access is
named, and so is a flip to a frame buffer whose renders since it was last
shown cover less than 90% of the screen (split screen's flashing), and so
is a draw of the world's passes the TA budget refused (passes_refused: a
base map's beige, the project plan section 4). --strict
adds the display itself: only the frame buffer the game flips to is shown,
in the console's 16-bit dithered form, so its screenshot differs from a
default run's by the dither everywhere (image_diff: about 15% of pixels by
more than 8). A run that trips one
fails (exit status 1) and says what tripped, whatever its timings. The
report gains the TA's own use of its buffers (ta_param_kb, ta_opb_kb: the
average, and their worst frames). None of it costs time (the spawn: 39 s
either way, the same timings), and the timings are the console's emulated
ones as before, so the baseline is the scene's usual one. --no-strict runs
Flycast as upstream's. A --hardware disc's check run is --strict.
"""

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# (HALO_DC_BUILD_DIR: another build directory, as make_disc.sh takes it: the network disc's, for input_test.py)
BUILD = Path(os.environ.get("HALO_DC_BUILD_DIR") or ROOT / "build/dreamcast")
DISC = BUILD / "halo-test.cdi"
# (HALO_FLYCAST: another build of the patched Flycast, as a session's own
# while it changes the patch)
def flycast_binary(tree: Path) -> Path:
    """a Flycast checkout's built binary: the macOS app bundle's, else (Linux, the PC clone: an internal note) build/flycast"""
    app = tree / "build/Flycast.app/Contents/MacOS/Flycast"
    return app if sys.platform == "darwin" or app.exists() else tree / "build/flycast"


FLYCAST = Path(os.environ.get("HALO_FLYCAST") or flycast_binary(Path.home() / "toolchains/src/flycast"))
BASELINES = ROOT / "dreamcast/bench/baselines.json"
REPORTS = BUILD / "bench"

# a scene: what in the log says it has begun, the bench lines to skip after
# that (warm-up), and the lines to average; and how it is built: the maps on
# the disc, build.py's options (--no-input: Flycast takes the focus when it
# starts, and keys typed then would move the scene) and the trim plug-in's,
# the console commands the game starts with (init.txt), and whether the console
# has 32 MB (Flycast's RAM mod: --ram32; bloodgulch fits a stock 16 MB console
# since the load peak's cuts, an internal note)
# the multiplayer maps (maps/<name>.map, scenario levels\test\<name>\<name>),
# and the one tag cache that holds them trimmed (an internal note, "Every
# multiplayer map on 16 MB"): since the trim's GEOM blocks (phase 2,
# 2026-10-19) every one fits, sidewinder the largest (0x51FB88 of tag data
# and BSP; 0x520410 with its tag data's end rounded up to the 4 KB its BSP
# is placed below); before them 0x570000 held twelve and sidewinder needed
# 0x5F9138. Tier B's far and quarter-view geometries (2026-10-28) took it to
# 0x574310, so 0x575000. Since phase BD (2026-11-15, disc 272): the largest map's need plus a 64 KB margin,
# rounded up to 4 KB, so a small map change later does not force a relink and a new disc: Sidewinder's
# 5,454,008 bytes with every redesign and WM's trims (its third mesh back) + 65,536 -> 0x544000; every map's
# heap +196 KB (the project plan section 4's memory line, D124)
MP_MAPS = ("beavercreek", "bloodgulch", "boardingaction", "carousel", "chillout", "damnation", "hangemhigh",
           "longest", "prisoner", "putput", "ratrace", "sidewinder", "wizard")
MP_TAG_CACHE_SIZE = 0x544000
# the play CDIs' two sets of maps (193/194's: the 13 maps split, ui.map on each)
PLAY_MAPS_A = ("beavercreek", "bloodgulch", "boardingaction", "carousel", "chillout", "damnation", "hangemhigh")
PLAY_MAPS_B = ("longest", "prisoner", "putput", "ratrace", "sidewinder", "wizard")
# the playtest build's build.py arguments (play_build.py adds the dcload ones): main's defaults at the multiplayer tag cache
# (phase MSS: --menu-start, a game started from the menus runs the game's own split screen server)
PLAY_BUILD_ARGS = f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x} --menu-start"


# (phase MG: the model groups D137's keep refused, each kind on it)
MG_ON = ("--model-transparent-slots --model-transparent-layers --model-transparent-numeric --model-transparent-lit "
         "--model-glass-short")
# (phase WM: the redesigns' live-lit 1-view twin, for the scenes that draw it: build.py --fp-live-1view)
FP_LIVE_TWIN_TRIM = "--trim-fp-redesign-live-1view twin"


# (base disc 285: the far versions' trim words in mp_scene's trim_args; the Boarding Action scenes swap the whole run)
FAR_VERSIONS_TRIM = ("--trim-far-versions --trim-far-versions-back --trim-far-versions-pixels 8 "
                     "--trim-far-versions-one-pass --trim-far-versions-strips")


# (phase HPB: the piece section's cap a map, N156's; in the base recipe from disc 288 (BD288))
HVPS_CAPS = "prisoner=384,damnation=288,hangemhigh=192,boardingaction=160"


def mp_scene(map_name: str, tag_cache_size: int = MP_TAG_CACHE_SIZE, players: int = 1) -> dict:
    """a multiplayer map's spawn: bloodgulch's settings, for any map; with
    players > 1 that many local players in split screen (player_spawn_count)"""
    spawn = f"set player_spawn_count {players}\n" if players > 1 else ""
    return {"ready": "high-res hud:", "warmup": 2, "lines": 5,
            "maps": ["maps/ui.map", f"maps/{map_name}.map"],
            "build_args": f"--tag-cache-size {tag_cache_size:#x} --no-input",
            # (tier B, the user's pick of 2026-10-28: each model's far geometry
            # below 40 pixels and the first person's quarter-view one, in place
            # of --trim-lod 1's levels: convert_map/tiers.py)
            # (--geom-shared-positions: the structure's GEOM blocks version 2, on by default since 2026-10-30,
            # discs 145 and 146: make_disc.sh keeps Sidewinder at version 1, the project plan D9)
            # (--trim-glow-invisible: the structure's additive pieces that add black everywhere left out, on by default
            # since 2026-11-05, disc 247: the project plan D53; TRIM_ARGS_DROP="--trim-glow-invisible" bisects)
            # (--trim-glow-hide a: the structure's glows on walls marked (bit 28), left in the map; the game leaves them out
            # of a view at 3 and 4 views only, build.py --split-glow-walls: cuts-3-4-views-1106.md, cut 2;
            # TRIM_ARGS_DROP="--trim-glow-hide a" bisects, with --no-split-glow-walls)
            # (--lightmap-atlas exact: the lightmap atlases 16-bit, full or halved within 136 KB of the VQ atlas, on by
            # default since 2026-11-10, discs 261/262: the project plan D88; TRIM_ARGS_DROP="--lightmap-atlas exact" bisects,
            # back to the VQ atlas of 512)
            # (--trim-fp-dark: the first person's dark meshlets marked in the structure-free GEOM blocks, on by default
            # since 2026-11-12, console disc 265: the project plan D116; TRIM_ARGS_DROP="--trim-fp-dark" bisects, with
            # build.py --no-fp-dark)
            # (--trim-standins on: Damnation's above-reach stand-ins (DAM1 step 2), on by default since 2026-11-12, the
            # user's yes: the project plan D119; TRIM_ARGS_DROP="--trim-standins on" bisects; only maps with a standins/ file change)
            # (--trim-fp-redesign: the first-person rifle modelled again, a variant a view count with its own atlas, on by
            # default since 2026-11-12: the project plan D117; TRIM_ARGS_EXTRA="--no-trim-fp-redesign" bisects)
            # (--trim-fp-arms all: the first-person arms modelled again, rigid, A at 1 view, C at 2, D at 3-4, on by
            # default since 2026-11-13: the project plan D122; TRIM_ARGS_DROP="--trim-fp-arms all" bisects)
            # (--trim-fp-redesign-live-1view twin, phase FPR2's live-lit 1-view twin of each redesign: no longer in the
            # shipping arguments since phase WM (the project plan D146): the game draws it only with build.py --fp-live-1view,
            # off by default, and every map carried it (278 KB of tag cache). The scenes that draw it add it:
            # FP_LIVE_TWIN_TRIM; TRIM_ARGS_EXTRA="--trim-fp-redesign-live-1view twin" puts it back)
            # (--trim-cut-weapons flamethrower,gravity_rifle: the geometry of the weapons the port never makes left out,
            # phase WM, the project plan D147; TRIM_ARGS_DROP="--trim-cut-weapons flamethrower,gravity_rifle" bisects)
            # (--trim-tp-redesign rocket_launcher:D_live: the rocket launcher's third person drawn from FPR6's D lit by the
            # game above tier B's far geometry, phase WM W5r, the project plan D155 (the user's pick, through the maintainer);
            # TRIM_ARGS_DROP="--trim-tp-redesign rocket_launcher:D_live" bisects; a tree without the design keeps it)
            # (--trim-fp-coarse-see-through: the first person's see-through parts (the needler's glass needles) at 1 and 2
            # views drawn with the 3-4-view mesh's simplification, on by default since 2026-11-15, the user's yes: the project plan
            # D157; TRIM_ARGS_DROP="--trim-fp-coarse-see-through" bisects)
            # (--trim-fp-redesign-xbox-parts: a redesign's 1-view variant drawn with regions of the Xbox's own faces, its
            # shader, texture coordinates and live light: the needler's shell top with the needles' sockets, on by
            # default since 2026-11-15, the user's yes: the project plan D158; TRIM_ARGS_DROP="--trim-fp-redesign-xbox-parts"
            # bisects)
            # (--trim-pine-far: a see-through tree's far level, six crossed planes with one baked picture, under a cutoff of
            # its own: Sidewinder's snow pines, Beaver Creek's pine; the user's pick "L2", 2026-11-15, on by default:
            # the project plan D160; TRIM_ARGS_DROP="--trim-pine-far" bisects)
            # (--trim-far-versions: Boarding Action's two ships each merged and re-baked as a far version, in the map for
            # the game's `--far-versions` (off until the console reads it) to draw: phase BAE, the user's pick "E",
            # 2026-11-15, the project plan D182; only a map with a convert_map/far_versions/MAP.json changes;
            # TRIM_ARGS_DROP="--trim-far-versions" bisects)
            # (--trim-fp-redesign-store a8r8g8b8 --trim-fp-redesign-range: every redesign's atlas in the trimmed map at its
            # full range and without DXT1, the runtime clamping such a part's light at half (GEOM flag 0x40), so it draws
            # as before with more 16-bit steps; phase FPR7R, the user's pick "7+512", 2026-11-18: the project plan D185;
            # TRIM_ARGS_DROP="--trim-fp-redesign-store a8r8g8b8 --trim-fp-redesign-range" bisects)
            # (--trim-vertex-light: each structure vertex's pad word the lightmap there times the material colour, for the
            # game's `--far-vertex-light` (on in the game since 2026-11-19, D186; `--no-far-vertex-light` bisects) to read:
            # phase P1K, in the maps of base disc 279; TRIM_ARGS_DROP="--trim-vertex-light" bisects)
            # (--trim-fp-screens-opaque assault_rifle:34+2+1: the assault rifle's counter screens as one opaque part with a
            # mipmapped composite, the user's yes on the pictures 2026-11-18, phase FPS, in the maps of base disc 279. The
            # maps need the game's `--fp-screens-opaque` (build.py; on by default since 2026-11-19, D187; `--no-fp-screens-opaque` bisects, and every digit then shows frame 0)
            # and run about 2 objects ms faster at 4 views than disc 275's maps;
            # TRIM_ARGS_DROP="--trim-fp-screens-opaque assault_rifle:34+2+1" bisects)
            "trim_args": "--trim-far --trim-fp-quarter --trim-animations --trim-detail-objects "
                         "--trim-fp-triangles 0.45 --geom-shared-positions --trim-glow-invisible --trim-glow-hide a "
                         "--trim-detail-mean --trim-fp-eighth --lightmap-atlas exact --trim-fp-dark --trim-fp-redesign "
                         "--trim-standins on --trim-fp-arms all --trim-cut-weapons flamethrower,gravity_rifle "
                         "--trim-tp-redesign rocket_launcher:D_live --trim-fp-coarse-see-through --trim-fp-redesign-xbox-parts --trim-pine-far "
                         "--trim-far-versions --trim-far-versions-back --trim-far-versions-pixels 8 "
                         "--trim-far-versions-one-pass --trim-far-versions-strips "
                         "--trim-fp-redesign-store a8r8g8b8 --trim-fp-redesign-range "
                         "--trim-vertex-light --trim-fp-screens-opaque assault_rifle:34+2+1 "
                         "--trim-static-sway",
            # (the converter's own arguments of base disc 280, phase BD280: `--with hv` (D190, D202: the per-cell visibility
            # sets, from build/hv-bake-cache), `--sky-vq-fit fit-dither` (D195: the skies re-baked at 8 bits, with a light
            # dither; maps/sky/ holds the re-bakes), `--trim-sky-ring-strip` (D203), `--sky-cloud-deck` (D204), `--shield-band`
            # (D200), `--water-ripple` (D201). The game's defaults are on for each (`--no-sky-ring-strip` and the others
            # bisect). CONVERT_ARGS_ui carries the menu's full-size textures (an internal note, MF).
            # --trim-static-sway (AS, the user's tier-2 yes 2026-11-18): the swaying scenery's animation graph dropped)
            # (base disc 285, phase BD285: the trim's `--trim-far-versions` carries BAE2's B (`-back`), T4 (`-pixels 8`) and F
            # (`-one-pass`) and BFS's S1 (`-strips`): the whole string is FAR_VERSIONS_TRIM below, which Boarding Action's
            # variants swap; the convert words add `--hv-extras clusters` (HV4's C1 bits, D209) to `--with hv`, whose bake is
            # HV_BAKE_VERSION 3 (HV1b))
            "convert_args": f"--with hv,hvp --hv-pieces-cap {HVPS_CAPS} --hv-extras clusters --sky-vq-fit fit-dither --trim-sky-ring-strip --sky-cloud-deck --shield-band --water-ripple",
            "init": f"{spawn}map_name levels\\test\\{map_name}\\{map_name}\n",
            "ram32": False}


# the campaign's first vertical slice (the log, the project log, "Two discs:
# campaign and multiplayer"): The Silent Cartographer's security shaft, its interiors and their
# Covenant. The whole of b30 is loaded (its tags trimmed: 16.1 MB of tags and
# BSPs, an internal note), so it needs Flycast's 32 MB (build.py --ram32-layout: its
# fixed regions at the top of 32 MB, phase DISC2): the slice measures
# speed and what the area holds, ahead of any split
SLICE_B30 = {"ready": "halo: start: wake", "warmup": 3, "lines": 6,
             "maps": ["maps/ui.map", "maps/b30.map"],
             "build_args": "--disc campaign --tag-cache-size 0x1180000 --ram32-layout --no-input",
             # (the first person at 0.35 on the campaign's frame budget,
             # an internal note; multiplayer keeps 0.45)
             "trim_args": "--trim-lod 1 --trim-animations --trim-detail-objects --trim-fp-triangles 0.35",
             "convert_args": "--campaign",
             "init": "map_name levels\\b30\\b30\n",
             # (skip the insertion cutscene and the beach: the player, out of
             # the Pelican the insertion seats them in, at shaft A's door)
             "start": "delay 30\n"
                      "sleep -1 cutscene_insertion\n"
                      "sleep -1 main_b30\n"
                      "cinematic_stop\n"
                      "cinematic_show_letterbox 0\n"
                      "cinematic_screen_effect_stop\n"
                      "camera_control 0\n"
                      "player_enable_input 1\n"
                      "show_hud 1\n"
                      "fade_in 0 0 0 15\n"
                      "unit_exit_vehicle (player0)\n"
                      "switch_bsp 0\n"
                      "object_teleport (player0) shaftA_entrance_flag\n"
                      "wake mission_shafta\n",
             "ram32": True}

# MEASUREMENT (phase CM1, an internal note): the campaign program running, Flycast's
# 32 MB layout (counting, not timing; the slice's tag cache and trims), with the AI's census and the phase timers
# (build.py --campaign-census --phase-timers; bench.py --trace-malloc adds the heap's callers).
# - campaign-a10: a10 from its start, the opening cutscene (x10, in the two BSPs that fit 16 MB whole: x10hangar and
#   a10_space) into the cryo room; the player deathless, no input.
# - campaign-a10-stress: the actor stress: the opening skipped, a10b's cafeteria fight placed whole around the player
#   (cafeteria_anti's Covenant and cafeteria's marines, a10's largest fight), the player deathless.
# - campaign-b30-beach: b30 from its start: the insertion and the beach landing's fight, the player deathless.
CAMPAIGN_CM1_BUILD = "--disc campaign --tag-cache-size 0x1180000 --ram32-layout --no-input --campaign-census --phase-timers"
CAMPAIGN_CM1_SKIP = ("cinematic_stop\n"
                     "cinematic_show_letterbox 0\n"
                     "cinematic_screen_effect_stop\n"
                     "camera_control 0\n"
                     "player_enable_input 1\n"
                     "show_hud 1\n"
                     "fade_in 0 0 0 15\n")
CAMPAIGN_A10 = {"ready": "halo: start: set cheat_deathless_player", "warmup": 1, "lines": 120,
                "maps": ["maps/ui.map", "maps/a10.map"], "build_args": CAMPAIGN_CM1_BUILD,
                "trim_args": SLICE_B30["trim_args"], "convert_args": "--campaign",
                "init": "map_name levels\\a10\\a10\n",
                "start": "delay 30\nset cheat_deathless_player true\n", "ram32": True}
CAMPAIGN_A10_STRESS = dict(CAMPAIGN_A10, ready="halo: start: ai_magically_see_encounter", warmup=2, lines=40,
                           start="delay 30\n"
                                 "sleep -1 mission_a10\n" + CAMPAIGN_CM1_SKIP +
                                 "switch_bsp 1\n"
                                 "object_teleport (player0) grunt_5_base\n"
                                 "set cheat_deathless_player true\n"
                                 "ai_place cafeteria_anti\n"
                                 "ai_place cafeteria\n"
                                 "ai_magically_see_encounter cafeteria_anti cafeteria\n")
CAMPAIGN_B30_BEACH = dict(CAMPAIGN_A10, maps=["maps/ui.map", "maps/b30.map"], init="map_name levels\\b30\\b30\n",
                          lines=120)
# (phase CM2: the Flood's fights, for the game-state pools' peaks on the missions CM1 did not run (an internal note).
# The opening skipped as in the a10 stress, the player put at a flag next to the fight, deathless, the encounters of one BSP
# placed and told to see him: c10's second interior (int_b: combat forms and infection forms, 108 + 254 + 197 + 96 starting
# locations), d40's fifth (enc5_1: Covenant, combat forms, infection forms). BSP numbers and flags are the scenario's, read by
# dreamcast/tools/campaign_pools.py.)
CAMPAIGN_C10_STRESS = dict(CAMPAIGN_A10_STRESS, maps=["maps/ui.map", "maps/c10.map"], init="map_name levels\\c10\\c10\n",
                           ready="halo: start: ai_magically_see_encounter", warmup=2, lines=40,
                           start="delay 30\n" + CAMPAIGN_CM1_SKIP +
                                 "switch_bsp 2\n"
                                 "object_teleport (player0) marine_2_lab\n"
                                 "set cheat_deathless_player true\n"
                                 "ai_place int_b_flood\n"
                                 "ai_place int_b_infection\n"
                                 "ai_place int_b_infection_2\n"
                                 "ai_place infection\n"
                                 "ai_magically_see_encounter int_b_flood int_b_infection\n")
CAMPAIGN_D40_STRESS = dict(CAMPAIGN_A10_STRESS, maps=["maps/ui.map", "maps/d40.map"], init="map_name levels\\d40\\d40\n",
                           ready="halo: start: ai_magically_see_encounter", warmup=2, lines=40,
                           start="delay 30\n" + CAMPAIGN_CM1_SKIP +
                                 "switch_bsp 4\n"
                                 "object_teleport (player0) enc5_1_ramp3\n"
                                 "set cheat_deathless_player true\n"
                                 "ai_place enc5_1_cov\n"
                                 "ai_place enc5_1_flood\n"
                                 "ai_place enc5_1_infs\n"
                                 "ai_magically_see_encounter enc5_1_flood enc5_1_infs\n")

# (LAN M2's scripted play for a 1-on-1 on two machines (network_test.c): each machine's player hits the other every 5 s
# (a client's through its report to the host), and the host kills the last player every 60 s; a host starts its game
# once 2 players are in)
NET_LAN_PLAY = "debug.network_test_shoot = 5.0\ndebug.network_test_kill = 60.0\n"
NET_LAN_HOST = ('debug.network_test = "host:bloodgulch:ctf"\ndebug.network_test_start = 5.0\n'
                "debug.network_test_players = 2\n" + NET_LAN_PLAY)


def net_host_scene(map_name: str) -> dict:
    """the network disc (build.py --network-mp, LAN M1) hosting a CTF game on
    the map alone, its own client joining through the loopback, as
    network_test.c's scripted host does from the main menu (the disc's
    network.txt, dc_config.c); built in its own directory, with its maps"""
    # (measured once every machine has loaded the game; started after its player is in,
    # 2 s into the lobby)
    # (and Carousel on the disc: the fast setup's playlist opens it before the test sets the map)
    return dict(mp_scene(map_name), build_args=f"--network-mp --tag-cache-size {MP_TAG_CACHE_SIZE:#x} --no-input",
                maps=["maps/ui.map", "maps/carousel.map"] + ([f"maps/{map_name}.map"] if map_name != "carousel" else []),
                init="", network=f'debug.network_test = "host:{map_name}:ctf"\ndebug.network_test_start = 4.0\n',
                ready="all machines have successfully loaded", warmup=3, build_dir="build/dreamcast-network-mp")
# the first-person weapon gallery: (scene name, a tag name's part, states): NAME:TRIGGER:ZOOM:TICKS
GALLERY_WEAPONS = (
    ("assault-rifle", "weapons/assault_rifle", "idle:0:0:20,firing:1:0:10"),
    ("pistol", "weapons/pistol/pistol", "idle:0:0:20,firing:1:0:8"),
    ("shotgun", "weapons/shotgun", "idle:0:0:20,firing:1:0:6"),
    ("sniper-rifle", "weapons/sniper_rifle", "idle:0:0:20,firing:1:0:6,zoomed:0:1:40"),
    ("rocket-launcher", "weapons/rocket_launcher", "idle:0:0:20,firing:1:0:6"),
    ("plasma-pistol", "plasma_pistol", "idle:0:0:20,charging:1:0:20,charged:1:0:60"),
    ("plasma-rifle", "plasma_rifle", "idle:0:0:20,firing:1:0:20,overheated:1:0:150"),
    ("needler", "weapons/needler", "idle:0:0:20,firing:1:0:15,nearly-empty:1:0:75"),
)
# (the plasma pistol in motion: turning, then a tick of firing at a time, then charged and released)
GALLERY_MOTION_PLAN = ("turn-a:0:0:20,turn-b:0:0:3,turn-c:0:0:3,fire-a:1:0:2,fire-b:1:0:2,fire-c:1:0:2,"
                       "charged:1:0:60,released:0:0:2,after:0:0:4")


# (phase MB: the other weapons' galleries at 4 views too, bench.py gallery-WEAPON-4p)
MB_4P_WEAPONS = ("pistol", "shotgun", "sniper-rifle", "rocket-launcher", "needler")


def with_build_args(scene: dict, extra: str) -> dict:
    return dict(scene, build_args=f"{scene['build_args']} {extra}")


def route_scene(map_name: str) -> dict:
    """the map's playthrough route (build.py --route): its spawn's settings,
    measured from the route's begin to its end (measure_route)"""
    scene = mp_scene(map_name)
    return dict(with_build_args(scene, f"--route {map_name}"), route=True,
                init="set cheat_infinite_ammo 1\n" + scene["init"])


# (not --scratch-prefetch: disc 96 read +0.19 ms, zero, and N20 removed its code)
# (not --link-order: disc 98 hung the console at about 4 minutes, 2026-10-29,
# and gained 0.3 ms of the 3.2 the model gave; an internal note step 14)
ALL_ON = ("--visibility-kernel --transparent-record --transparent-fused --model-groups-kept "
          "--sq-hold --floor-driver --structure-driver --fog-kernel --decals-lazy "
          "--hud-sweep-table --hud-head-memo")

SCENES_PLAY_ALL = dict(mp_scene("bloodgulch"), maps=["maps/ui.map"] + [f"maps/{m}.map" for m in MP_MAPS],
                       ready="starting main menu music", init="", build_args=PLAY_BUILD_ARGS)

SCENES = {
    "menu": {"ready": "starting main menu music", "warmup": 2, "lines": 5, "build_args": "--no-input"},
    # (phase MF: the main menu for about 20 s, then Blood Gulch's spawn loaded from it (start.txt's [menu]): the map change
    # a menu-only switch (build.py --menu-supersample) must undo; its Blood Gulch picture against the same scene without.
    # start.txt's delay counts the start commands' updates, about 12 a frame on the main menu (Flycast: delay 900 ran 75
    # frames in), so 7200 is about 600 frames. On the console (dcload_run.py --scene, --frames 2400) its first bench lines
    # are the menu's, the rest Blood Gulch's; init.txt is a blank line so the base disc's own, which starts a game, is not
    # read. Flycast's windows wait for Blood Gulch's load: "high-res hud:" is printed on the menu too)
    "menu-to-bloodgulch": dict(mp_scene("bloodgulch"), init="\n", ready="map 'bloodgulch' is read from the disc",
                               start="delay 7200\n[menu] map_name levels\\test\\bloodgulch\\bloodgulch\n"),
    # (phase VIS, D181: the menu's ring frozen 10 s in (game_speed 0), the same frame in any build, for an image_diff;
    # its screenshots on the way show the ring moving)
    "menu-freeze": {"ready": "starting main menu music", "warmup": 2, "lines": 5, "build_args": "--no-input",
                    "start": "delay 300\ngame_speed 0\n"},
    # (the play CDIs' map change test, input_test.py's mapchange-a and -b: the play-test build of one CDI's maps, booting
    # Blood Gulch (A) or Wizard (B) as CTF, the D-pad's right changing the map; the final discs are made from the same
    # build by play-cdis.sh's recipe)
    "play-a": dict(mp_scene("bloodgulch"), maps=["maps/ui.map"] + [f"maps/{m}.map" for m in PLAY_MAPS_A],
                   build_args=f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x} --playtest --playtest-gametype ctf",
                   init="map_name levels\\test\\bloodgulch\\bloodgulch\n"),
    "play-b": dict(mp_scene("bloodgulch"), maps=["maps/ui.map"] + [f"maps/{m}.map" for m in PLAY_MAPS_B],
                   build_args=f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x} --playtest --playtest-gametype ctf",
                   init="map_name levels\\test\\wizard\\wizard\n"),
    # (the play disc's smoke test: the shipped multiplayer build with real controls and the frame rate overlay, ui.map
    # and two maps, booted to the game's own main menu; input_test.py's mpmenu drives it)
    "play-smoke": dict(mp_scene("bloodgulch"), maps=["maps/ui.map", "maps/putput.map", "maps/bloodgulch.map"],
                       ready="starting main menu music", init="",
                       build_args=f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x} --fps-overlay"),
    # (the playtest build's own scene, an internal note: the maps and the build arguments of
    # play_build.py's program, as a disc for Flycast. Booted to the game's own main menu: no init.txt, no --playtest, real
    # controls, no overlay, no scripted input. input_test.py's playmenu / playgame drive it)
    "play": SCENES_PLAY_ALL,
    # (... on three maps, for a quick look at the menus: Putput is the smallest, Blood Gulch the first of the maps)
    "play-3": dict(SCENES_PLAY_ALL, maps=["maps/ui.map", "maps/putput.map", "maps/bloodgulch.map"]),
    # (... on Sidewinder alone, the tightest memory: phase MSS's menu-started game at 4 views, its heap)
    "play-sidewinder": dict(SCENES_PLAY_ALL, maps=["maps/ui.map", "maps/sidewinder.map"]),
    # (... on Hang 'Em High alone: the playtest of 2026-11-13 halted on the way back to the menu after a game on it)
    "play-hang": dict(SCENES_PLAY_ALL, maps=["maps/ui.map", "maps/hangemhigh.map"]),
    # (phase PF, an internal note: the playtest disc's program as a dcload test, the one program and
    # the VMU's fps thread (--vmu-profiler-fps: --vmu-fps-only's thread and writes; that switch is refused headless), booted
    # to the main menu, a game started through the real lobby by input_test.py's pf script staged as /pc/input.txt; the
    # guard's frame hang at 60 s with the tick rule off (the menus don't tick). init.txt blank: the base disc's own starts a
    # game. -mp: the split-screen program before the one program (--menu-start), for the bisection. dcload_run.py --scene adds
    # the perf overlay, which build.py refuses beside --vmu-profiler: build these with build.py and the scene's arguments plus
    # --dcload-console --dcload-stamp STAMP --dcload-frames N, as the task's Result says)
    "pf-play-4p": dict(SCENES_PLAY_ALL, init="\n", build_dir="build/dreamcast-one",
                       build_args=f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x} --one-program --vmu-profiler --vmu-profiler-fps "
                                  "--dcload-no-tick-check --dcload-hang-seconds 60"),
    "pf-play-4p-novmu": dict(SCENES_PLAY_ALL, init="\n", build_dir="build/dreamcast-one",
                             build_args=f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x} --one-program "
                                        "--dcload-no-tick-check --dcload-hang-seconds 60"),
    "pf-play-4p-mp": dict(SCENES_PLAY_ALL, init="\n",
                          build_args=PLAY_BUILD_ARGS + " --vmu-profiler --vmu-profiler-fps --dcload-no-tick-check "
                                                       "--dcload-hang-seconds 60"),
    "bloodgulch": mp_scene("bloodgulch"),
    # (LAN M1's gate: the network disc hosting alone at 1 view, every map)
    **{f"{m}-net-host": net_host_scene(m) for m in MP_MAPS},
    # (... for a minute: the heap over the game, not only at its spawn)
    **{f"{m}-net-host-long": dict(net_host_scene(m), lines=30) for m in MP_MAPS},
    # (... for two minutes and more: the host's time keeps going (the ring's stall, 2026-11-04: it stopped ~1 s in))
    **{f"{m}-net-host-soak": dict(net_host_scene(m), lines=65) for m in MP_MAPS},
    # (... joining by IP: the client's search sent to network.broadcast's address as well, here picoTCP's gateway
    # inside Flycast (192.0.2.1: no host there); run with the adapter, HALO_NET_LOCAL)
    "net-join-ip": dict(net_host_scene("bloodgulch"), ready="searching for games", warmup=1, lines=3,
                        network='debug.network_test = "join"\nnetwork.broadcast = "255.255.255.255, 192.0.2.1"\n'),
    # (... joining a game hosted by Flycast on the LAN, for a console: network.broadcast carries the Mac's addresses
    # (HALO_JOIN_ADDRESSES, by commas, in place of the defaults), as net_join_test.py's join disc does; the scripted
    # joiner takes the first game it finds. bench.py net-join-lan --hardware makes the console's disc)
    "net-join-lan": dict(net_host_scene("bloodgulch"), ready="searching for games", warmup=1, lines=3,
                         network='debug.network_test = "join"\nnetwork.broadcast = "255.255.255.255, ' +
                                 os.environ.get("HALO_JOIN_ADDRESSES", "192.0.2.101, 192.0.2.220") + '"\n' +
                                 NET_LAN_PLAY),
    # (LAN M2's 1-on-1, the console hosting: Blood Gulch CTF, its game started once the joiner's player is in (Flycast
    # on the Mac: net_join_test.py --join-only); both players scripted to hit each other (NET_LAN_PLAY). bench.py
    # net-host-lan --hardware makes the console's disc; in Flycast alone it waits in the lobby)
    "net-host-lan": dict(net_host_scene("bloodgulch"), ready="network test: hosting", warmup=1, lines=3,
                         network=NET_LAN_HOST),
    # (LAN M2: a hosted game's end and the return to its lobby (a second variant follows, as the host's button on the
    # scores does), for --stacks: --build-args "--stacks --test-game-seconds 30 --network-stack-192")
    "net-host-end": dict(net_host_scene("bloodgulch"), lines=100,
                         network='debug.network_test = "host:bloodgulch:ctf,slayer"\ndebug.network_test_start = 4.0\n'),
    # (LAN M2 for the lobby design's R4: KOS's TCP under loss. The host as net-host's, and a TCP stream to
    # tcp_echo_server.py on the Mac (HALO_TCP_ECHO, ADDRESS:PORT), timed each record; -loss drops one outgoing TCP frame
    # in 100. Run with --adapter, the echo server up; build.py --no-tcp-rto (--build-args) is the fixed 2 s)
    **(SCENES_NET_ECHO := {f"net-tcp-echo{suffix}": dict(net_host_scene("bloodgulch"), ready="tcp-echo: connected", warmup=1, lines=40,
                                     network=net_host_scene("bloodgulch")["network"] + 'debug.net_tcp_echo = "' +
                                             os.environ.get("HALO_TCP_ECHO", "192.0.2.101:5160") + '"\n' + loss)
       for suffix, loss in (("", ""), ("-loss", "debug.net_tcp_loss = 100\n"),
                            # (phase ONE-B: a 16 KB burst every 5 s through the stream's buffers, under 1% loss)
                            ("-burst", "debug.net_tcp_loss = 100\ndebug.net_tcp_burst = 16384\n"),
                            ("-burst-clean", "debug.net_tcp_burst = 16384\n"),
                            # (phase KST: every 100th in-order segment taken as if KOS's window ended halfway
                            # through it, net-lean.patch's halo_tcp_test_cut: KOS's own receive wedged on it, the fix
                            # trims the sender's whole resend)
                            ("-cut", "debug.net_tcp_burst = 16384\ndebug.net_tcp_cut = 100\n"),
                            # (LAN M2: the stream up from the start, across the hosted map's load)
                            ("-at-load", "debug.net_tcp_delay = 0\n"))}),
    # (phase FLY: the bursts for about 11.5 minutes of game (a line is about 2.1 s), clean and under 1% loss (the
    # receive ring fills): Flycast's emulated adapter failed every network run within 20 s to 5 min before HALO_BBA_SYNC)
    **{f"net-tcp-echo-{kind}-soak": dict(SCENES_NET_ECHO[f"net-tcp-echo-{kind}"], lines=330)
       for kind in ("burst", "burst-clean")},
    # (... booted to the game's own main menu, for input_test.py's netmenu: HALO_DC_BUILD_DIR=build/dreamcast-network-mp)
    "net-menu": dict(net_host_scene("bloodgulch"), network="", ready="starting main menu music"),
    # (... with an address typed before (network.broadcast): input_test.py's netlan opens join by IP on it)
    "net-menu-address": dict(net_host_scene("bloodgulch"), network='network.broadcast = "255.255.255.255, 10.0.0.7"\n',
                             ready="starting main menu music"),
    # (... and its local game, the map loaded as the spawn scene does: what the disc costs before any network)
    **{f"{m}-net-local": dict(mp_scene(m), build_args=f"--network-mp --tag-cache-size {MP_TAG_CACHE_SIZE:#x} --no-input",
                              maps=net_host_scene(m)["maps"], build_dir="build/dreamcast-network-mp") for m in MP_MAPS},
    # (the first hardware profile's scenes, the project plan section 4: the spawn
    # firing the rifle two seconds in four, and seated in a Warthog driving
    # forward and turning from frame 120 while firing: dc_xbox_input.c,
    # dc_game_test.c. The firing scene's rifle never runs dry: on a console
    # it was empty before a photo's five lines, 2026-10-19)
    "bloodgulch-firing": dict(with_build_args(mp_scene("bloodgulch"), "--autofire"),
                              init="set cheat_infinite_ammo 1\n" + mp_scene("bloodgulch")["init"]),
    "bloodgulch-warthog": with_build_args(mp_scene("bloodgulch"), "--autofire --test-vehicle warthog"),
    # (PROBE, phase VC: an internal note A CTF game, from tick 90 every local player at its
    # slot of a row across the field (Blood Gulch's middle up the canyon; Sidewinder's east arm north), each with a
    # Warthog: on foot (-foot), on foot with it ahead in frame (-front), seated still (-seat), seated with the Warthog
    # and driver not drawn (-hidden), seated driving (-drive); only the first player seated (-solo), the first two in
    # one Warthog, driver and gunner (-shared): build.py --test-vehicle-pose, dc_vehicle_pose.c)
    **{f"{m}{'' if n == 1 else f'-{n}p'}-ctf-vc-{kind}": dict(
        with_build_args(mp_scene(m, players=n), f"--test-vehicle-pose {number} --playtest --playtest-gametype ctf"),
        warmup=3)
       for m in ("bloodgulch", "sidewinder") for n in (1, 2, 4)
       for kind, number in (("foot", 1), ("front", 2), ("seat", 3), ("hidden", 4), ("drive", 5), ("solo", 6),
                            ("shared", 7))},
    # (phase VC's lever D, the A/B of lruv_cache_verify's walk (build.py --lruv-verify-lean-ab): Sidewinder 2 views
    # every player driving (where it shows), every player seated still and one seated (the nulls), interleaved every 6
    # frames, 240 a window, from frame 360 (the pose at tick 90, the drive from 120); and every player driving at 4
    # views on both maps)
    **{f"{m}-{n}p-ctf-vc-{kind}-lruv-ab-il": dict(
        with_build_args(mp_scene(m, players=n), f"--test-vehicle-pose {number} --playtest "
                        "--playtest-gametype ctf --ab 240 --ab-interleave 6 --ab-start 360 --lruv-verify-lean-ab"),
        warmup=3, until="ab: done")
       for m, n, kind, number in (("sidewinder", 2, "drive", 5), ("sidewinder", 2, "seat", 3),
                                  ("sidewinder", 2, "solo", 6), ("sidewinder", 4, "drive", 5),
                                  ("bloodgulch", 4, "drive", 5))},
    # (the Ghost and the Scorpion as the Warthog: whether a vehicle's view is
    # every vehicle's, an internal note)
    # (the pistol zoomed: the scope's mask, the project plan section 3's zoom mask)
    "bloodgulch-zoom": with_build_args(mp_scene("bloodgulch"), "--test-zoom"),
    # (a hit's red screen flash, frames 300 to 600: the screenshot at frame ~450)
    "bloodgulch-flash": with_build_args(mp_scene("bloodgulch"), "--test-flash"),
    # (the first player in active camouflage: its first person and the
    # camouflage's draws)
    "bloodgulch-camo": dict(with_build_args(mp_scene("bloodgulch"), "--no-camo-refraction"),
                            start="delay 30\ncheat_active_camouflage\n"),
    # (PROBE, phase CAMO: an internal note. The first player camouflaged in the middle of Blood
    # Gulch, the others 3, 10 and 25 units away looking at it (build.py --test-camo-pose: dc_camo_pose.c), still
    # (-pose) or the cloaked player strafing (-move); today's rim, or with the refraction (-refract))
    **{f"bloodgulch-{n}p-camo-{kind}{suffix}": with_build_args(
        mp_scene("bloodgulch", players=n), f"--test-camo-pose {number}{args}")
       for n in (2, 4) for kind, number in (("pose", 1), ("move", 2))
       for suffix, args in (("", " --no-camo-refraction"), ("-refract", " --camo-refraction"))},
    # (phase PS, the cloak's deferral buffer at its worst: all four players cloaked in a line 2 units apart, the views seeing
    # 3, 2, 2 and 3 of the others (10 of the 12), 4 views, with the refraction; build.py --test-camo-pose 3. Run with --no-pool-shrink and the probe
    # to read the whole peak: the pool's 33 KB would stop it)
    "bloodgulch-4p-camo-all-refract": with_build_args(mp_scene("bloodgulch", players=4),
                                                      "--test-camo-pose 3 --camo-refraction"),
    # (and 1 view: the cloaked player's own first person, today's, the refraction (which leaves the first person as
    # today's) and the refraction with the first person refracted too, --camo-refraction-fp)
    **{f"bloodgulch-camo-{kind}{suffix}": with_build_args(mp_scene("bloodgulch"), f"--test-camo-pose {number}{args}")
       for kind, number in (("pose", 1), ("move", 2))
       for suffix, args in (("", " --no-camo-refraction"), ("-refract", " --camo-refraction"),
                            ("-refract-fp", " --camo-refraction --camo-refraction-fp"))},
    # (phase VIS: a Spartan 3 units before the one view, not cloaked, in the profile colour COLOUR (debug_player_color:
    # 0 white, 1 black, 2 red, 3 blue, 7 pink), standing; the armour's change colour and the visor's pictures)
    **{f"bloodgulch-biped-{name}": dict(
        with_build_args(mp_scene("bloodgulch"), "--test-camo-pose 1 --test-camo-biped 3 --test-camo-biped-visible"),
        init=f"set debug_player_color {index}\n" + mp_scene("bloodgulch")["init"])
       for name, index in (("white", 0), ("black", 1), ("red", 2), ("blue", 3), ("pink", 7))},
    # (... and shot at by the view's rifle, its shield's hit flash (the plasma modifier) in the picture)
    "bloodgulch-biped-pink-firing": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--test-camo-pose 1 --test-camo-biped 3 --test-camo-biped-visible --autofire"),
        init="set cheat_infinite_ammo 1\nset debug_player_color 7\n" + mp_scene("bloodgulch")["init"]),
    # (phase VIS's console checks. The shield's hit frozen on the screen (game_speed 0 a few frames after the biped is
    # made at tick 240 and the rifle's first hits; a photo of the TV); and two views walking Blood Gulch for five
    # minutes, the textures loaded and freed as a game does, every kept texture and structure pass made again and
    # compared ("setup once: a kept texture differs", "structure list: ... different"), each load and its frame logged)
    "vis-biped-pink-firing-freeze": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--test-camo-pose 1 --test-camo-biped 3 --test-camo-biped-visible --autofire"),
        init="set cheat_infinite_ammo 1\nset debug_player_color 7\n" + mp_scene("bloodgulch")["init"],
        start="delay 252\ngame_speed 0\n"),
    # (phase WL: the energy shaders' lines on the console. The powerups in a row 3 units before the one view, or the
    # overshield 20 units away (a CTF game: the game's own equipment), and
    # the shield's hit (VIS's), the game frozen; -check: build.py --wl-check's windows of FPU_CULL_VAL from frame 600,
    # each window's frame written to /pc on dcload; -ahead: the rasterizer's clock four hours on; -cull: the fix)
    **{f"wl-bloodgulch-powerups{d}-freeze{suffix}": dict(
        with_build_args(mp_scene("bloodgulch"), f"--playtest --playtest-gametype ctf --test-powerups {d}{args}"),
        start="delay 240\ngame_speed 0\n")
       for d in (3, 20)
       for suffix, args in (("", ""), ("-check", " --wl-check 600"), ("-ahead", " --wl-time-ahead 14400"),
                            ("-cull", " --cull-small 0.01"),
                            # (the TA's object pointer room: none spare (0 overflow areas, 8-word translucent blocks),
                            # and much more (6 areas, 32-word blocks))
                            ("-opb-less", " --wl-check 600 --wl-opb 0,8"), ("-opb-more", " --wl-check 600 --wl-opb 6,32"),
                            ("-opb-events", " --wl-check 600 --wl-opb-events"))},
    # (... and a walk about the powerups' row in a running CTF game: 32 stops of 60 frames, 3 to 50 units back,
    # straight on and 30 and 60 degrees aside, each stop's frame written with the two-sided polygons uncull'd (today) and
    # culled if small (build.py --wl-tour); -ahead: the clock 4 hours on)
    **{f"wl-bloodgulch-tour{suffix}": with_build_args(
        mp_scene("bloodgulch"), f"--playtest --playtest-gametype ctf --test-powerups 3 --wl-check 1 --wl-tour 32{args}")
       for suffix, args in (("", ""), ("-ahead", " --wl-time-ahead 14400"))},
    # (... and the fight at 2 views, shields hit and popped, every 60th frame written for 4 minutes (build.py
    # --wl-every); -cull: the two-sided polygons culled if small at the boot's value)
    **{f"wl-bloodgulch-2p-fight-every{suffix}": with_build_args(
        mp_scene("bloodgulch", players=2), f"--test-fight 1 --playtest --playtest-gametype ctf --wl-check 1 "
                                           f"--wl-every 60,120{args}")
       for suffix, args in (("", ""), ("-cull", " --cull-small -1"), ("-opb-less", " --wl-opb 0,8"),
                            ("-opb-more", " --wl-opb 6,32"))},
    # (... and from the menus, as the playtest disc starts its games: VIS's console script (2 pads, two 150 s games;
    # staged by hand as the program's /pc/input.txt), the powerups placed 3 units before the first player, every 90th
    # frame written)
    "wl-play-2p-every": dict(SCENES_PLAY_ALL, build_args=PLAY_BUILD_ARGS + " --test-game-seconds 150 "
                             "--dcload-no-tick-check --dcload-hang-seconds 120 --test-powerups 3 --wl-check 1 "
                             "--wl-every 90,140"),
    **{f"wl-biped-pink-firing-freeze{suffix}": dict(
        with_build_args(mp_scene("bloodgulch"),
                        f"--test-camo-pose 1 --test-camo-biped 3 --test-camo-biped-visible --autofire{args}"),
        init="set cheat_infinite_ammo 1\nset debug_player_color 7\n" + mp_scene("bloodgulch")["init"],
        start="delay 252\ngame_speed 0\n")
       for suffix, args in (("", ""), ("-check", " --wl-check 600"), ("-cull", " --cull-small 0.01"))},
    # (... and in menu-started games, the play build's start: input_test.py's vis-splitcheck script as /pc/input.txt;
    # the dcload program of phase VIS's item 5)
    "vis-play-2p-check": dict(SCENES_PLAY_ALL, build_args=PLAY_BUILD_ARGS + " --test-game-seconds 150 --setup-once-check "
                              "--structure-list-check --texture-log"),
    # (... the same with the guard's tick-hang rule off and its hang at 120 s, as play_build.py's menu-started programs:
    # the menus don't tick the game, and the first console run's guard called that a hang at 80 s)
    "vis-play-2p-check2": dict(SCENES_PLAY_ALL, build_args=PLAY_BUILD_ARGS + " --test-game-seconds 150 --setup-once-check "
                               "--structure-list-check --texture-log --dcload-no-tick-check --dcload-hang-seconds 120"),
    "vis-bloodgulch-2p-walk-check": with_build_args(
        mp_scene("bloodgulch", players=2), "--test-walk --texture-log --setup-once-check --structure-list-check"),
    # (1 view firing: the cloaked player's own first person with the rifle firing)
    **{f"bloodgulch-camo-fire{suffix}": dict(with_build_args(mp_scene("bloodgulch"), f"--test-camo-pose 1 --autofire{args}"),
                                         init="set cheat_infinite_ammo 1\n" + mp_scene("bloodgulch")["init"])
       for suffix, args in (("", " --no-camo-refraction"), ("-refract", " --camo-refraction"),
                            ("-refract-fp", " --camo-refraction --camo-refraction-fp"))},
    # (1 view, another player cloaked: a cloaked biped of the player's kind 3 or 10 units in front of the view,
    # build.py --test-camo-biped; -move slides it sideways at strafing speed)
    **{f"bloodgulch-camo-biped{d}-{kind}{suffix}": with_build_args(
        mp_scene("bloodgulch"), f"--test-camo-pose {number} --test-camo-biped {d}{args}")
       for d in (3, 10) for kind, number in (("pose", 1), ("move", 2))
       for suffix, args in (("", " --no-camo-refraction"), ("-refract", " --camo-refraction"))},
    # (the white tint's parts, 1 view, 3 units, still: nobody there, the mask, the rim alone, the refraction alone at
    # colour scales, and the edge darkened in place of the rim (--camo-edge-dark))
    **{f"bloodgulch-camo-biped3-pose-{tag}": with_build_args(mp_scene("bloodgulch"), f"--test-camo-pose 1 --test-camo-biped 3 {args}")
       for tag, args in (("absent", "--test-camo-biped-absent --no-camo-refraction"), ("mask", "--camo-refraction --camo-diag 3"),
                         ("rim-only", "--camo-refraction --camo-diag 1"), ("refract-only", "--camo-refraction --camo-diag 2"),
                         ("refract-only-090", "--camo-refraction --camo-diag 2 --camo-diag-scale 0.9"),
                         ("refract-only-080", "--camo-refraction --camo-diag 2 --camo-diag-scale 0.8"),
                         ("edge-dark-035", "--camo-refraction --camo-edge-dark 0.35"),
                         ("edge-dark-060", "--camo-refraction --camo-edge-dark 0.6"))},
    **{f"bloodgulch-camo-biped{d}-{kind}-edge-dark-060{side}": with_build_args(
        mp_scene("bloodgulch"), f"--test-camo-pose {number} --test-camo-biped {d} --camo-refraction --camo-edge-dark 0.6"
                                f"{args}")
       for d in (3, 10) for kind, number in (("pose", 1), ("move", 2))
       for side, args in (("-side32", ""), ("-side64", " --camo-side 64"))},
    # (the user's pick, 0.35 (the default), at 32 x 32)
    **{f"bloodgulch-camo-biped{d}-{kind}-edge-dark-035-side32": with_build_args(
        mp_scene("bloodgulch"), f"--test-camo-pose {number} --test-camo-biped {d} --camo-refraction")
       for d in (3, 10) for kind, number in (("pose", 1), ("move", 2))},
    **{f"bloodgulch-camo-biped10-pose-{tag}": with_build_args(mp_scene("bloodgulch"), f"--test-camo-pose 1 --test-camo-biped 10 {args}")
       for tag, args in (("edge-dark-035", "--camo-refraction --camo-edge-dark 0.35"),
                         ("edge-dark-060", "--camo-refraction --camo-edge-dark 0.6"))},
    # (PROBE, phase N6 part A: the 3D views without the HUD, under the native HUD's mockups)
    "bloodgulch-nohud": dict(mp_scene("bloodgulch"), start="show_hud false\n"),
    "bloodgulch-2p-nohud": dict(mp_scene("bloodgulch", players=2), start="show_hud false\n"),
    "bloodgulch-4p-nohud": dict(mp_scene("bloodgulch", players=4), start="show_hud false\n"),
    "bloodgulch-ghost": with_build_args(mp_scene("bloodgulch"), "--autofire --test-vehicle ghost"),
    "bloodgulch-scorpion": with_build_args(mp_scene("bloodgulch"), "--autofire --test-vehicle scorpion"),
    # (split screen: the milestone's 2- and 4-player measures, the log,
    # the project log, "Milestone: Blood Gulch playable", "Split screen, first look")
    "bloodgulch-2p": mp_scene("bloodgulch", players=2),
    # (3 players: player 1 across the top, players 2 and 3 below, the Xbox's)
    "bloodgulch-3p": mp_scene("bloodgulch", players=3),
    "bloodgulch-4p": mp_scene("bloodgulch", players=4),
    # (phase N50 heap item, LAN M1's c3f65051: a minute of a 4-view CTF game, the heap_free_kb lines of its log;
    # the 16 KB sound-read pieces are the default since D45; -bounce64k is today's before)
    **{f"{m}-4p-ctf-heap{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"--playtest --playtest-gametype ctf{args}"), lines=30)
       for m in ("sidewinder", "damnation") for kind, args in (("-bounce64k", " --no-sound-bounce-16k"), ("", ""))},
    # (the same scene linked in the trace order, build.py --link-order: the console disc pair of an internal note)
    "bloodgulch-4p-link-order": with_build_args(mp_scene("bloodgulch", players=4), "--link-order"),
    # (the combine candidate's discs, 2026-10-29: every switch on that the combine measured to win; --transparent-draw
    # is not among them (it lost +0.65 ms on the console and turns N27's fused body off); the CTF one is N15's
    # real 4-player game, the players held still)
    "bloodgulch-4p-all-on": with_build_args(mp_scene("bloodgulch", players=4), ALL_ON),
    "bloodgulch-2p-all-on": with_build_args(mp_scene("bloodgulch", players=2), ALL_ON),
    "damnation-4p-all-on": with_build_args(mp_scene("damnation", players=4), ALL_ON),
    # (N30's row 9: the structure's pass sweeps, an A/B disc on the combine candidate's switches)
    "damnation-4p-sweeps-ab": dict(with_build_args(mp_scene("damnation", players=4),
                                                   ALL_ON + " --ab 120 --structure-sweeps-ab"), until="ab: done"),
    "bloodgulch-4p-sweeps-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                    ALL_ON + " --ab 120 --structure-sweeps-ab"), until="ab: done"),
    # (phase N33: the maps converted with --geom-shared-positions, GEOM version 2; the A/B disc's windows version 1,
    # 2, 1, 2, 1, 240 frames for Blood Gulch's ~1.2 ms; the check build compares every version-2 meshlet with version 1)
    **{f"{m}-4p-geom-v2{kind}": dict(with_build_args(mp_scene(m, players=4), args),
                                     trim_args=mp_scene(m)["trim_args"],
                                     **({"until": "ab: done"} if kind == "-ab" else {}))
       for m in ("bloodgulch", "damnation", "boardingaction", "chillout", "sidewinder")
       for kind, args in (("", ""), ("-ab", "--ab 240 --geom-v2-ab"), ("-check", "--geom-v2-check"))},
    # (phase N51: the floor kernels with two vertices in flight; -check compares the driver's kernel with the
    # one-vertex loop on every vertex (build.py --floor-kernels-check); the A/B disc's windows baseline, on, baseline,
    # on, baseline)
    **{f"{m}-4p-fk-two{kind}": dict(with_build_args(mp_scene(m, players=4), args),
                                    **({"until": "ab: done"} if kind == "-ab" else {}))
       for m in ("bloodgulch", "damnation", "boardingaction")
       for kind, args in (("", "--fk-two-in-flight"), ("-ab", "--ab 120 --fk-two-in-flight-ab"),
                          ("-check", "--fk-two-in-flight --floor-kernels-check"))},
    # (phase N61's F1: the maps converted with --trim-fp-facing, the first person's facing-away meshlets left out
    # where they face away; -check tests every marked meshlet and draws it anyway; the A/B disc's windows baseline,
    # on, baseline, on, baseline on the 4-view CTF game)
    **{f"bloodgulch{views}{game}-fp-facing{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        f"{args}{' --playtest --playtest-gametype ctf' if game else ''}"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-fp-facing",
        **({"until": "ab: done"} if kind == "-ab" else {}))
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for game in ("", "-ctf")
       for kind, args in (("", "--fp-facing"), ("-ab", "--ab 120 --fp-facing-ab"), ("-check", "--fp-facing-check"))},
    # (phase N61, the baked first person: the maps converted with --trim-fp-baked, the quarter-view first person's
    # light baked; the A/B disc's windows, interleaved, draw it from its baked twins against today's. Any other
    # scene takes it with TRIM_ARGS_EXTRA="--trim-fp-baked on" and --build-args=--fp-baked)
    **{f"bloodgulch{views}{game}-fp-baked": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        f"--fp-baked{' --playtest --playtest-gametype ctf' if game else ''}"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-fp-baked on")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for game in ("", "-ctf")},
    # (the far-scenery task: a cover-sized scenery model's cover-safe far geometry and the level hysteresis, on
    # the maps converted with --trim-far-cover twin; the switches' own scenes take --trim-far-cover on and
    # --build-args=--lod-hysteresis)
    "bloodgulch-ctf-sightline-roof-far-cover-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 240 --ab-interleave 6 --far-cover-ab --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-far-cover twin", until="ab: done"),
    "bloodgulch-4p-ctf-far-cover-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --far-cover-ab --playtest --playtest-gametype ctf"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-far-cover twin", until="ab: done"),
    # (phase N67's W, --present-hide: a view's preparation before its first draw, which waits for the last view's
    # list DMA; -check times it and counts a view that drew in it; the A/B discs interleaved, 2 views' windows longer
    # for an effect under 1 ms)
    **{f"bloodgulch-{views}-ctf-present-hide{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=players), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for views, players, frames in (("2p", 2, 480), ("4p", 4, 240))
       for kind, args in (("", "--present-hide"), ("-check", "--present-hide --present-hide-check"),
                          ("-ab-il", f"--ab {frames} --ab-interleave 6 --present-hide-ab"))},
    # (phase N95, the code's layout, an internal note: the CTF 4-view game linked as main links it
    # (-base); with the static data moved to a 16 KB boundary and the code as main links it (-base-da: what moving the
    # data alone does); and with the data there and the code in the fresh trace order (-order-da) or the same
    # functions shuffled (-random-da), or the 16 hottest functions 8 KB apart so they share the I-cache's sets
    # (-alias-da: the model's I-cache put to a large test; neither is a candidate); -order the order as it would ship
    # (no --data-align), against -base. A link is not a switch an A/B can flip, so each
    # is its own program; -stalls the same program's stall breakdown (six windows of the SH-4's counters: the
    # I-cache's and the data cache's freeze cycles among them), to set the console's counts beside the model's)
    **{f"bloodgulch-4p-ctf-n95-{kind}{stalls}": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        f"--playtest --playtest-gametype ctf "
                        f"{args.replace('alias.txt', 'alias_stalls.txt') if stalls else args}"
                        f"{' --ab 180 --vertex-audit --stalls' if stalls else ''}"),
        **({"until": "ab: done"} if stalls else {}))
       for kind, args in (("base", "--no-link-order"), ("order", "--link-order"),
                          ("base-da", "--data-align 0x4000 --no-link-order"),
                          ("order-da", "--data-align 0x4000 --link-order"),
                          ("random-da", "--data-align 0x4000 --hot-functions dreamcast/link_order_random.txt"),
                          ("alias-da", "--data-align 0x4000 --hot-functions dreamcast/link_order_alias.txt"),
                          ("stale", "--hot-functions dreamcast/link_order_1028.txt"))
       for stalls in ("", "-stalls")},
    # (N95's soak: the 4-view fight, everyone moving, with --link-order, run past 10 minutes on the console before the
    # order is on by default: the soak rule after disc 98's hang. Build it with `dcload_run.py --scene
    # bloodgulch-4p-fight-n95-soak --frames 5000 --build-args "--dcload-run-cap 720"` (about 603 s at the fight's
    # 120.6 ms) and queue it with a timeout of 780 s, so it ends by the frame count (the game thread's exit) and not by
    # the guard's 600 s cap, whose shutdown under a running game thread trips KOS's sound assertion on any build)
    "bloodgulch-4p-fight-n95-soak": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--test-fight 1 --playtest --playtest-gametype ctf --link-order"),
        warmup=5, lines=8),
    "bloodgulch-4p-ctf-fp-baked-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --fp-baked-ab --playtest --playtest-gametype ctf"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-fp-baked twin", until="ab: done"),
    # (phase N67's TF: the first person's screen from its records, on; and the A/B discs' windows, interleaved, against
    # today's, at the roof (1 view, its effect under 1 ms: 360 frames) and in the 4-view game)
    "bloodgulch-ctf-sightline-roof-fp-screen": dict(
        with_build_args(mp_scene("bloodgulch"), "--fp-screen --playtest --playtest-gametype ctf "
                                                "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5")),
    "bloodgulch-4p-ctf-fp-screen": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--fp-screen --playtest --playtest-gametype ctf")),
    "bloodgulch-ctf-sightline-roof-fp-screen-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"), "--ab 360 --ab-interleave 6 --fp-screen-ab --playtest "
                                                "--playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        until="ab: done"),
    "bloodgulch-4p-ctf-fp-screen-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --fp-screen-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (fp-screen-meters.md part 2, the first person's stencil passes drawn once: the 4-view game, on, and its A/B)
    "bloodgulch-4p-ctf-fp-stencil": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--fp-stencil --playtest --playtest-gametype ctf")),
    "bloodgulch-4p-ctf-fp-stencil-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --fp-stencil-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (phase M, the models' routine (an internal note): the A/B in the 4-view fight, at CTF 4 and
    # 2 views and on the roof, interleaved every 6 frames (the fight's windows swing by up to 16 ms: N96); its TA words'
    # check, the routine on in odd frames of a freeze scene, every frame's models' digest the same; and the fight's
    # trace for the model with it on)
    **{f"{scene}-model-routine-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=pl), f"--ab {frames} --ab-interleave 6 --model-routine-ab {extra}"),
        until="ab: done")
       for scene, pl, frames, extra in (
           ("bloodgulch-4p-fight", 4, 240, "--test-fight 1 --playtest --playtest-gametype ctf"),
           ("bloodgulch-4p-ctf", 4, 240, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-2p-ctf", 2, 240, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-ctf-sightline-roof", 1, 360,
            "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"))},
    # (the model's A/B: the fight's windows of 120 frames, from frame 480 (bloodgulch-4p-fight-mid's stretch))
    "bloodgulch-4p-fight-model-routine-model-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --ab-interleave 6 --ab-start 480 "
                        "--model-routine-ab --test-fight 1 --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-ctf-freeze-model-routine-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--model-routine-check --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n"),
    "bloodgulch-4p-fight-freeze-mid-model-routine-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--model-routine-check --test-fight 1 --playtest "
                        "--playtest-gametype ctf --fight-freeze 1200"), warmup=11, lines=2),
    "bloodgulch-4p-fight-mid-model-routine": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--model-routine --test-fight 1 --playtest "
                        "--playtest-gametype ctf"), warmup=8, lines=2),
    "bloodgulch-4p-ctf-fk-two-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --fk-two-in-flight-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    # (with the sweeps on: their empty draws, an effect under 1 ms, so 240-frame windows)
    "bloodgulch-4p-empty-draws-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                         ALL_ON + " --structure-sweeps --ab 240 --structure-empty-draws-ab"),
                                         until="ab: done"),
    "damnation-4p-empty-draws-ab": dict(with_build_args(mp_scene("damnation", players=4),
                                                        ALL_ON + " --structure-sweeps --ab 240 --structure-empty-draws-ab"),
                                        until="ab: done"),
    "damnation-all-on": with_build_args(mp_scene("damnation"), ALL_ON),
    # (the CTF flag's native draw, N62's design an internal note: each player 1.5 units before a flag from frame
    # 150, build.py --test-flag-look; the measured spawn sees none. -still: the cloth stopped after its first update
    # (--flag-probe 2) and the game frozen, for pictures of builds of different speed)
    **{f"bloodgulch{v}-ctf-flag": with_build_args(mp_scene("bloodgulch", players=pl),
                                                  "--test-flag-look 1.5 --playtest --playtest-gametype ctf")
       for v, pl in (("", 1), ("-4p", 4))},
    # (D251's picture check: the flag at 1.5 units in every view, the game frozen, --flag-coarse-2v off and on, at 1, 2
    # and 4 views: 0 px at 1 and 4)
    **{f"bloodgulch{v}-ctf-flag-fc2v{tag}": dict(
        with_build_args(mp_scene("bloodgulch", players=pl),
                        "--test-flag-look 1.5 --playtest --playtest-gametype ctf" + extra),
        start="delay 240\ngame_speed 0\n")
       for v, pl in (("", 1), ("-2p", 2), ("-4p", 4))
       for tag, extra in (("-off", " --no-flag-coarse-2v"), ("-on", " --flag-coarse-2v"))},
    # (the flag at 1 view for 70 s, frames over 40 ms said: a hitch looked for in play, disc 217's worst frames)
    "bloodgulch-ctf-flag-long": dict(with_build_args(mp_scene("bloodgulch"), "--test-flag-look 1.5 --slow-frames 40 "
                                                     "--playtest --playtest-gametype ctf"), lines=35),
    # (the coarse cloth's picture, N62's option 4: 1 view 8.5 units from a flag, or its room's longest free line)
    "bloodgulch-ctf-flag-far-still": dict(
        with_build_args(mp_scene("bloodgulch"), "--test-flag-look 8.5 --flag-probe 2 --playtest --playtest-gametype ctf"),
        start="delay 240\ngame_speed 0\n"),
    # (their A/B: interleaved every 6 frames, 120 frames a window (effects of 0.5-17 Flycast ms); windows the null test,
    # N62's option 2, 2 and 3, 1 and 3, then with the cuts 4 and 5)
    **{f"bloodgulch{v}-ctf-flag-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=pl),
                        "--ab 120 --ab-interleave 6 --flag-ab --test-flag-look 1.5 --playtest --playtest-gametype ctf"),
        until="ab: done")
       for v, pl in (("", 1), ("-4p", 4))},
    **{f"bloodgulch{v}-ctf-flag-still": dict(
        with_build_args(mp_scene("bloodgulch", players=pl),
                        "--test-flag-look 1.5 --flag-probe 2 --playtest --playtest-gametype ctf"),
        start="delay 240\ngame_speed 0\n")
       for v, pl in (("", 1), ("-4p", 4))},
    "bloodgulch-4p-ctf-all-on": with_build_args(mp_scene("bloodgulch", players=4),
                                                ALL_ON + " --playtest --playtest-gametype ctf"),
    # (DIAGNOSTIC: the first person simplified toward 25% of its triangles
    # with collapses of up to 4% of a piece's size, where the multiplayer
    # discs ask 45% at 1% and stop short of it, 54% of the rifle's and 88%
    # of the arms': a fidelity choice shown to the user)
    "bloodgulch-2p-fp25": dict(mp_scene("bloodgulch", players=2),
                               trim_args=mp_scene("bloodgulch")["trim_args"].replace(
                                   "0.45", "0.25 --trim-fp-max-error 0.04")),
    "bloodgulch-4p-fp25": dict(mp_scene("bloodgulch", players=4),
                               trim_args=mp_scene("bloodgulch")["trim_args"].replace(
                                   "0.45", "0.25 --trim-fp-max-error 0.04")),
    # (and at 2% of a piece's size: in a quarter view, half the size on the
    # screen, the same error in pixels as the discs' 1% at full size)
    "bloodgulch-4p-fpq": dict(mp_scene("bloodgulch", players=4),
                              trim_args=mp_scene("bloodgulch")["trim_args"].replace(
                                  "0.45", "0.25 --trim-fp-max-error 0.02")),
    # (DIAGNOSTIC, phase N9: the map's cluster PVS in place of the portal
    # walk, the game's own debug_pvs: what the walk saves the draw lines)
    "bloodgulch-4p-pvs": dict(mp_scene("bloodgulch", players=4),
                              init="debug_pvs true\n" + mp_scene("bloodgulch", players=4)["init"]),
    "bloodgulch-pvs": dict(mp_scene("bloodgulch"), init="debug_pvs true\n" + mp_scene("bloodgulch")["init"]),
    # (the playthrough routes, the project plan phase 5 step 1: dc_game_test.c's
    # route_steps; the rifle never runs dry)
    "bloodgulch-route": route_scene("bloodgulch"),
    "hangemhigh-route": route_scene("hangemhigh"),
    # (the occlusion bound's: the route with the vertex audit's brackets, tools/occlusion_bound.py)
    "hangemhigh-route-audit": dict(with_build_args(route_scene("hangemhigh"), "--vertex-audit"), route=True),
    # (DIAGNOSTIC: Blood Gulch's views of dc_game_test.c's route_views, a
    # screenshot each; with convert_args, the converter's choices compared)
    "bloodgulch-views": dict(with_build_args(mp_scene("bloodgulch"), "--route bloodgulch-views"), route=True),
    # (Sidewinder's long views, the user's slow ones: dc_game_test.c)
    "sidewinder-views": dict(with_build_args(mp_scene("sidewinder"), "--route sidewinder-views"), route=True),
    # (phase N33: the planar fog's maps, views inside and into their fog plane's volume: dc_game_test.c)
    **{f"{m}-fog-views": dict(with_build_args(mp_scene(m), f"--route {m}-fog-views"), route=True)
       for m in ("damnation", "beavercreek", "chillout")},
    "bloodgulch-views-vq26": dict(with_build_args(mp_scene("bloodgulch"), "--route bloodgulch-views"), route=True,
                                  convert_args="--vq-min-psnr-class surface=26.5"),
    # (every view player 1's: each view's picture checked against the others
    # and the one-player run's, phase 1)
    "bloodgulch-2p-one": dict(mp_scene("bloodgulch", players=2),
                              init="set force_all_player_views_to_default_player 1\n" + mp_scene("bloodgulch", players=2)["init"]),
    "bloodgulch-3p-one": dict(mp_scene("bloodgulch", players=3),
                              init="set force_all_player_views_to_default_player 1\n" + mp_scene("bloodgulch", players=3)["init"]),
    "bloodgulch-4p-one": dict(mp_scene("bloodgulch", players=4),
                              init="set force_all_player_views_to_default_player 1\n" + mp_scene("bloodgulch", players=4)["init"]),
    # (the A/B discs, build.py --ab: the cache-, branch- and pipeline-bound
    # candidates of dc_bench.h, each on for a window between two baselines,
    # one run; Damnation for the planar fog's and the reflection's, 4 players
    # in shorter windows for their slower frames)
    "bloodgulch-ab": dict(with_build_args(mp_scene("bloodgulch"), "--ab 600"), until="ab: done"),
    "damnation-ab": dict(with_build_args(mp_scene("damnation"), "--ab 600"), until="ab: done"),
    "bloodgulch-4p-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 300"), until="ab: done"),
    # (the cycles-per-vertex audit, build.py --vertex-audit: each vertex
    # path's cycles a vertex and a TA vertex, at the spawn and firing)
    "bloodgulch-audit": dict(with_build_args(mp_scene("bloodgulch"), "--vertex-audit"), until="audit: done"),
    "bloodgulch-firing-audit": dict(with_build_args(mp_scene("bloodgulch"), "--vertex-audit --autofire"),
                                    init="set cheat_infinite_ammo 1\n" + mp_scene("bloodgulch")["init"],
                                    until="audit: done"),
    # (the stall breakdown, build.py --stalls: six windows of the SH-4's
    # performance counters, two events each, by line and vertex path)
    "bloodgulch-stalls": dict(with_build_args(mp_scene("bloodgulch"), "--ab 300 --vertex-audit --stalls"),
                              until="ab: done"),
    "bloodgulch-4p-stalls": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                 "--ab 180 --vertex-audit --stalls"), until="ab: done"),
    # (phase N, an internal note: the structure's whole
    # meshlets in the stall breakdown; the probes' A/B discs, the whole
    # meshlets and the views' own tiles each a window, the render timed;
    # each path's vertices and TA vertices at 2 and 4 players)
    "bloodgulch-4p-stalls-whole": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                       "--ab 180 --vertex-audit --stalls --whole-meshlets"),
                                       until="ab: done"),
    "bloodgulch-phase-n-ab": dict(with_build_args(mp_scene("bloodgulch"), "--ab 600 --phase-n-ab"), until="ab: done"),
    "bloodgulch-4p-phase-n-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 300 --phase-n-ab"),
                                     until="ab: done"),
    # (phase N's tier options against full detail, the user's gate of
    # 2026-10-25: view tiles in every window, detail maps off a window; the
    # model and effects tiers by --model-tier and --effects-tier, a disc each)
    "bloodgulch-4p-phase-n-tiers-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                           "--ab 300 --phase-n-tiers-ab"), until="ab: done"),
    "bloodgulch-2p-phase-n-tiers-ab": dict(with_build_args(mp_scene("bloodgulch", players=2),
                                                           "--ab 300 --phase-n-tiers-ab"), until="ab: done"),
    # (phase N's ladder of sacrifice, the user's ask of 2026-10-25: full,
    # light, medium and heavy as windows; the first person's trim a disc's
    # own: -fpa today's, -fpb at an 8% bound. Names of one length, so the
    # program's code lies at the same addresses on both discs)
    "bloodgulch-4p-ladder-fpa": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                     "--ab 300 --phase-n-ladder-ab"), until="ab: done"),
    "bloodgulch-4p-ladder-fpb": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 300 --phase-n-ladder-ab"),
                                     trim_args=mp_scene("bloodgulch")["trim_args"].replace(
                                         "0.45", "0.15 --trim-fp-max-error 0.08"), until="ab: done"),
    "bloodgulch-2p-ladder-fpa": dict(with_build_args(mp_scene("bloodgulch", players=2),
                                                     "--ab 300 --phase-n-ladder-ab"), until="ab: done"),
    "bloodgulch-2p-ladder-fpb": dict(with_build_args(mp_scene("bloodgulch", players=2), "--ab 300 --phase-n-ladder-ab"),
                                     trim_args=mp_scene("bloodgulch")["trim_args"].replace(
                                         "0.45", "0.15 --trim-fp-max-error 0.08"), until="ab: done"),
    # (phase N's engine floor, the user's probe of 2026-10-25: the frame with
    # the vertex paths sending nothing, and without the HUD too)
    "bloodgulch-4p-phase-n-floor-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                           "--ab 300 --phase-n-floor-ab"), until="ab: done"),
    # (phase N14a, an internal note: the floor
    # kernels in the stall breakdown, at the spawn and at 4 players; and
    # their A/B, the kernels a window between two baselines)
    # (short names: the scene's name is in each stall page, and a page with
    # the kernels' stages is near the most a code holds)
    "bloodgulch-stalls-k": dict(with_build_args(mp_scene("bloodgulch"),
                                                "--ab 300 --vertex-audit --stalls --floor-kernels"),
                                until="ab: done"),
    "bloodgulch-4p-stalls-k": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                   "--ab 180 --vertex-audit --stalls --floor-kernels"),
                                   until="ab: done"),
    # (phase N14, an internal note: the four opaque
    # paths cut into their loops and what is around them, by the stall
    # breakdown's counters; at 4 players and 1. Built with N2's structure
    # kernel on, 06fa297: since N14a, its floor kernels')
    "bloodgulch-split": dict(with_build_args(mp_scene("bloodgulch"),
                                             "--ab 300 --vertex-audit --stalls --floor-kernels --path-split"),
                             until="ab: done"),
    "bloodgulch-4p-split": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                "--ab 180 --vertex-audit --stalls --floor-kernels --path-split"),
                                until="ab: done"),
    # (phase N18: the set-up at load's A/B, a window between two baselines;
    # 120 frames a window at 4 views for an effect of about 2 ms, 300 at 1 view
    # for one under 1 ms: the short-disc rule of 2026-10-28; and the switch on)
    "bloodgulch-4p-setup-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --setup-at-load-ab"),
                                   until="ab: done"),
    "bloodgulch-setup-ab": dict(with_build_args(mp_scene("bloodgulch"), "--ab 300 --setup-at-load-ab"),
                                until="ab: done"),
    # (phase N20: the scratch in the cache, its A/B (a baseline, movca,
    # movca and pack, a baseline; 120 frames a window at 4 views) and each
    # switch on, for Flycast's pictures and the model)
    "bloodgulch-4p-scratch-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --scratch-ab"),
                                     until="ab: done"),
    # (and at 2 and 1 views, for the timing model's own A/B: one program in
    # every window, so its readings carry no layout change)
    "bloodgulch-2p-scratch-ab": dict(with_build_args(mp_scene("bloodgulch", players=2), "--ab 180 --scratch-ab"),
                                     until="ab: done"),
    "bloodgulch-scratch-ab": dict(with_build_args(mp_scene("bloodgulch"), "--ab 300 --scratch-ab"),
                                  until="ab: done"),
    # (phase N26's structure driver: a baseline, it on, a baseline, it on,
    # a closing baseline; 180 frames a window, about 26 s at 4 views: the
    # effect, about 1-2 ms, near the 1 ms that wants longer windows)
    "bloodgulch-4p-driver-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                    "--ab 180 --structure-driver-ab"), until="ab: done"),
    # (phase N28: the planar fog's kernel on (the default since disc 104,
    # 2026-10-29), its self-check, and its A/B disc on Damnation, the map
    # with the most planar fog)
    "damnation-4p-fog": with_build_args(mp_scene("damnation", players=4), "--fog-kernel"),
    "damnation-fog": with_build_args(mp_scene("damnation"), "--fog-kernel"),
    "damnation-4p-fog-check": with_build_args(mp_scene("damnation", players=4), "--fog-kernel --fog-kernel-check"),
    "damnation-fog-check": with_build_args(mp_scene("damnation"), "--fog-kernel --fog-kernel-check"),
    "damnation-4p-fog-ab": dict(with_build_args(mp_scene("damnation", players=4), "--ab 120 --fog-kernel-ab"),
                                until="ab: done"),
    "damnation-fog-ab": dict(with_build_args(mp_scene("damnation"), "--ab 300 --fog-kernel-ab"), until="ab: done"),
    "chillout-4p-fog-ab": dict(with_build_args(mp_scene("chillout", players=4), "--ab 120 --fog-kernel-ab"),
                               until="ab: done"),
    "beavercreek-4p-fog-ab": dict(with_build_args(mp_scene("beavercreek", players=4), "--ab 120 --fog-kernel-ab"),
                                  until="ab: done"),
    # (phase N47: the fog kernel two vertices at a time, off; its check against
    # N28's kernel at every vertex on the three planar fog maps, and its A/B
    # windows: a baseline, it on, twice, a closing baseline)
    **{f"{m}-4p-fog-pipelined{kind}": dict(with_build_args(mp_scene(m, players=4), args),
                                           **({"until": "ab: done"} if kind == "-ab" else {}))
       for m in ("damnation", "chillout", "beavercreek")
       for kind, args in (("", "--fog-kernel-pipelined"), ("-check", "--fog-kernel-pipelined-check"),
                          ("-ab", "--ab 120 --fog-kernel-pipelined-ab"))},
    **{f"{m}-fog-pipelined{kind}": dict(with_build_args(mp_scene(m), args),
                                        **({"until": "ab: done"} if kind == "-ab" else {}))
       for m in ("damnation",)
       for kind, args in (("", "--fog-kernel-pipelined"), ("-check", "--fog-kernel-pipelined-check"),
                          ("-ab", "--ab 300 --fog-kernel-pipelined-ab"))},
    # (phase N71: the planar fog's atmospheric part folded where the plane
    # cannot reach, off; its check against the fog kernel and its A/B, on the
    # three planar fog maps; the measured scene's A/B shows it costs nothing
    # where there is no fog plane)
    **{f"{m}-4p-fog-fold{kind}": dict(with_build_args(mp_scene(m, players=4), args),
                                      **({"until": "ab: done"} if kind == "-ab" else {}))
       for m in ("damnation", "chillout", "beavercreek")
       for kind, args in (("", "--fog-fold"), ("-check", "--fog-fold-check"), ("-ab", "--ab 120 --fog-fold-ab"))},
    **{f"{m}-fog-fold{kind}": dict(with_build_args(mp_scene(m), args),
                                   **({"until": "ab: done"} if kind == "-ab" else {}))
       for m in ("damnation", "chillout", "beavercreek")
       for kind, args in (("", "--fog-fold"), ("-check", "--fog-fold-check"), ("-ab", "--ab 300 --fog-fold-ab"))},
    # (phase N74, an internal note: the transparent draws on a short path; on, its check, and its
    # interleaved A/B, on the measured scene and Carousel)
    **{f"{m}-4p{g}-transparent-short{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"{args}{' --playtest --playtest-gametype ctf' if g else ''}"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m, g in (("bloodgulch", "-ctf"), ("carousel", ""))
       for kind, args in (("", "--transparent-short"), ("-check", "--transparent-short-check"),
                          ("-ab-il", "--ab 240 --ab-interleave 6 --transparent-short-ab"))},
    # (phase N82: the largest mip level left out at 3-4 views, its A/B windows one after another (a switch reloads
    # the textures with the map-start preload, its interval left out): the measured scene and the fight check's;
    # the switch itself and its count take --build-args=--mip-drop-3-4 and --build-args=--texture-count)
    "bloodgulch-4p-ctf-mip-drop-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--ab 240 --mip-drop-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (the fight moves, so its windows drift by a few ms; it plays the same frames in every run (two ticks a frame), so
    # the switch's own program, run in turns with carousel-4p-fight's, compares each bench interval with the same one)
    "carousel-4p-fight-mip-drop": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--mip-drop-3-4 --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "carousel-4p-fight-mip-drop-ab": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 300 --ab-start 360 --mip-drop-ab --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-ctf-fog-fold-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --fog-fold-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-movca": with_build_args(mp_scene("bloodgulch", players=4), "--scratch-movca"),
    "bloodgulch-2p-movca": with_build_args(mp_scene("bloodgulch", players=2), "--scratch-movca"),
    "bloodgulch-movca": with_build_args(mp_scene("bloodgulch"), "--scratch-movca"),
    "bloodgulch-4p-scratch": with_build_args(mp_scene("bloodgulch", players=4), "--scratch-movca --scratch-pack"),
    "bloodgulch-2p-scratch": with_build_args(mp_scene("bloodgulch", players=2), "--scratch-movca --scratch-pack"),
    "bloodgulch-scratch": with_build_args(mp_scene("bloodgulch"), "--scratch-movca --scratch-pack"),
    # (the opaque paths' small gains: each switch a window; and the near walk
    # on)
    "bloodgulch-4p-gains-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --small-gains-ab"),
                                   until="ab: done"),
    # (phase N22: the part lists' A/B, a window between two baselines, 120
    # frames a window at 4 views for an effect of a few ms: the short-disc
    # rule; and the switch on)
    "bloodgulch-4p-parts-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                   "--ab 120 --model-parts-compiled-ab"), until="ab: done"),
    "bloodgulch-4p-near-walk": with_build_args(mp_scene("bloodgulch", players=4), "--floor-near-walk"),
    "bloodgulch-4p-near-walk-check": with_build_args(mp_scene("bloodgulch", players=4),
                                                     "--floor-near-walk --floor-kernels-check"),
    "bloodgulch-4p-gains": with_build_args(mp_scene("bloodgulch", players=4), "--floor-near-walk --setup-at-load"),
    "bloodgulch-gains": with_build_args(mp_scene("bloodgulch"), "--floor-near-walk --setup-at-load"),
    # (the second small gains' A/B disc: N21's kept groups, N19's store
    # queues held, the floor models on in every window)
    # (180 frames a window: the hold's effect may be under 1 ms, and disc 80's
    # baselines drifted 0.29 at 120)
    "bloodgulch-4p-gains2-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 180 --small-gains-2-ab"),
                                    until="ab: done"),
    # (phase N25's driver: a model meshlet's groups and matrices in assembly,
    # the kept groups on; its A/B disc at 120 frames a window, the effect
    # counted at about 3.5 ms)
    "bloodgulch-4p-driver": with_build_args(mp_scene("bloodgulch", players=4), "--model-groups-kept --floor-driver"),
    "bloodgulch-2p-driver": with_build_args(mp_scene("bloodgulch", players=2), "--model-groups-kept --floor-driver"),
    "bloodgulch-driver": with_build_args(mp_scene("bloodgulch"), "--model-groups-kept --floor-driver"),
    "bloodgulch-4p-driver-check": with_build_args(mp_scene("bloodgulch", players=4),
                                                  "--model-groups-kept --floor-driver --floor-kernels-check"),
    "bloodgulch-driver-check": with_build_args(mp_scene("bloodgulch"),
                                               "--model-groups-kept --floor-driver --floor-kernels-check"),
    "bloodgulch-4p-driver-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --floor-driver-ab"),
                                    until="ab: done"),
    # (N19's item loops: the store queues held across a floor batch's run)
    "bloodgulch-4p-sq-hold": with_build_args(mp_scene("bloodgulch", players=4), "--sq-hold"),
    "bloodgulch-sq-hold": with_build_args(mp_scene("bloodgulch"), "--sq-hold"),
    # (N30's resize of N18's Deferred: dc_pvr's work a pass made small;
    # its A/B disc at 300 frames a window, the lean twice between three
    # baselines: disc 118's 120 frames drifted 0.52 ms against a 1 ms effect)
    "bloodgulch-4p-pvr-pass-lean": with_build_args(mp_scene("bloodgulch", players=4), "--pvr-pass-lean"),
    "bloodgulch-pvr-pass-lean": with_build_args(mp_scene("bloodgulch"), "--pvr-pass-lean"),
    "bloodgulch-4p-pass-lean-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                       "--ab 300 --pvr-pass-lean-ab"),
                                       until="ab: done"),
    "bloodgulch-4p-setup": with_build_args(mp_scene("bloodgulch", players=4), "--setup-at-load"),
    "bloodgulch-2p-setup": with_build_args(mp_scene("bloodgulch", players=2), "--setup-at-load"),
    "bloodgulch-setup": with_build_args(mp_scene("bloodgulch"), "--setup-at-load"),
    "bloodgulch-4p-setup-audit": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                      "--vertex-audit --setup-at-load"), until="audit: done"),
    # (phase N18's count: the split without the floor kernels, today's paths)
    "bloodgulch-4p-split-off": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                    "--ab 180 --vertex-audit --stalls --path-split"),
                                    until="ab: done"),
    # (phase N14a: the floor kernels' A/B, a window between two baselines)
    "bloodgulch-floor-ab": dict(with_build_args(mp_scene("bloodgulch"), "--ab 300 --floor-kernels-ab"),
                                until="ab: done"),
    "bloodgulch-4p-floor-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                   "--ab 300 --floor-kernels-ab"), until="ab: done"),
    # (the floor kernels on, for Flycast's pictures and counts)
    "bloodgulch-floor": with_build_args(mp_scene("bloodgulch"), "--floor-kernels"),
    "bloodgulch-4p-floor": with_build_args(mp_scene("bloodgulch", players=4), "--floor-kernels"),
    # (phase N14b: the floor kernels' self-check, each loop against its C
    # reference, and their cycles a vertex by path)
    "bloodgulch-floor-check": with_build_args(mp_scene("bloodgulch"),
                                              "--floor-kernels --floor-models --floor-kernels-check"),
    "bloodgulch-4p-floor-check": with_build_args(mp_scene("bloodgulch", players=4),
                                                 "--floor-kernels --floor-models --floor-kernels-check"),
    "bloodgulch-floor-audit": dict(with_build_args(mp_scene("bloodgulch"),
                                                 "--vertex-audit --floor-kernels --floor-models"),
                                   until="audit: done"),
    "bloodgulch-4p-floor-audit": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                      "--vertex-audit --floor-kernels --floor-models"),
                                   until="audit: done"),
    # (phase N5, an internal note: --tick-work's levers, the
    # lights kept and the decoded frames kept, alone and together, between
    # two baselines; the tick's ms a frame and its ticks a frame in each)
    "bloodgulch-4p-tick-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 300 --tick-work-ab"),
                                  until="ab: done"),
    "bloodgulch-tick-ab": dict(with_build_args(mp_scene("bloodgulch"), "--ab 600 --tick-work-ab"), until="ab: done"),
    # (phase N17's object occlusion test: the check discs, which draw every object and say which the test would
    # leave out (tools/occlusion_bound.py --check), at 4 players on three maps; and the A/B, a window between two
    # baselines)
    **{f"{m}-4p-occ-check": dict(with_build_args(mp_scene(m, players=4), "--vertex-audit --occlusion-check"),
                                  until="audit: done") for m in ("bloodgulch", "damnation", "sidewinder")},
    **{f"{m}-4p-occl-check": dict(with_build_args(mp_scene(m, players=4), "--vertex-audit --occlusion-check --occlusion-large"),
                                   until="audit: done") for m in ("bloodgulch", "damnation", "sidewinder")},
    **{f"{m}-occl-check": dict(with_build_args(mp_scene(m), "--vertex-audit --occlusion-check --occlusion-large"),
                                until="audit: done") for m in ("bloodgulch", "damnation", "sidewinder")},
    **{f"{m}-4p-occl-on": dict(with_build_args(mp_scene(m, players=4), "--vertex-audit --occlusion-large --no-occlusion-cache"),
                                until="audit: done") for m in ("bloodgulch", "damnation", "sidewinder")},
    **{f"{m}-occl-on": dict(with_build_args(mp_scene(m), "--vertex-audit --occlusion-large --no-occlusion-cache"), until="audit: done")
       for m in ("bloodgulch", "damnation", "sidewinder")},
    "bloodgulch-4p-route-occl-on": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                        "--route bloodgulch --vertex-audit --occlusion-large --no-occlusion-cache"),
                                        route=True, init="set cheat_infinite_ammo 1\n" + mp_scene("bloodgulch", players=4)["init"]),
    "bloodgulch-4p-occlusion-large-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                             "--ab 120 --occlusion-large-ab"), until="ab: done"),
    **{f"{m}-4p-occ-on": dict(with_build_args(mp_scene(m, players=4), "--vertex-audit --occlusion --no-occlusion-large --no-occlusion-cache"), until="audit: done")
       for m in ("bloodgulch", "damnation", "sidewinder")},
    **{f"{m}-occ-on": dict(with_build_args(mp_scene(m), "--vertex-audit --occlusion --no-occlusion-large --no-occlusion-cache"), until="audit: done")
       for m in ("bloodgulch", "damnation", "sidewinder")},
    **{f"{m}-occ-check": dict(with_build_args(mp_scene(m), "--vertex-audit --occlusion-check"), until="audit: done")
       for m in ("bloodgulch", "damnation", "sidewinder")},
    # (the same with the first player walking the map's route and three standing: a 4-view run with something moving)
    "bloodgulch-4p-route-occ-check": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                          "--route bloodgulch --vertex-audit --occlusion-check"),
                                          route=True, init="set cheat_infinite_ammo 1\n" + mp_scene("bloodgulch", players=4)["init"]),
    "bloodgulch-4p-route-occ-on": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                       "--route bloodgulch --vertex-audit --occlusion --no-occlusion-large --no-occlusion-cache"),
                                       route=True, init="set cheat_infinite_ammo 1\n" + mp_scene("bloodgulch", players=4)["init"]),
    "bloodgulch-4p-occlusion-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --occlusion-ab"),
                                       until="ab: done"),
    # (phase N5's second batch: a parked vehicle's node matrices kept, two
    # windows each way)
    "bloodgulch-4p-parked-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 300 --parked-nodes-ab"),
                                    until="ab: done"),
    # (phase N23, an internal note: the tick kernels on;
    # their self-check against the C, at the spawn and on the moving route;
    # the A/B disc: a baseline, T1, T1 and T2, a baseline: 300 frames a window,
    # as T2's own share is under 1 ms)
    "bloodgulch-tick-kernels": with_build_args(mp_scene("bloodgulch"), "--tick-kernels"),
    "bloodgulch-4p-tick-kernels": with_build_args(mp_scene("bloodgulch", players=4), "--tick-kernels"),
    "bloodgulch-2p-tick-kernels": with_build_args(mp_scene("bloodgulch", players=2), "--tick-kernels"),
    "bloodgulch-4p-tick-kernels-check": with_build_args(mp_scene("bloodgulch", players=4),
                                                        "--tick-kernels --tick-kernels-check"),
    "bloodgulch-route-tick-kernels-check": dict(with_build_args(route_scene("bloodgulch"),
                                                                "--tick-kernels --tick-kernels-check"), route=True),
    "bloodgulch-4p-tick-kernels-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                          "--ab 300 --tick-kernels-ab"), until="ab: done"),
    # (phase N7, an internal note: the portal hulls' test,
    # their bounds without the clip, the surface lists by words, and the
    # three, between two baselines)
    "bloodgulch-4p-preparation-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                         "--ab 180 --preparation-once-ab"), until="ab: done"),
    # (phase N24, an internal note: the visibility
    # kernel between two baselines, short windows: its effect is several ms)
    "bloodgulch-4p-visibility-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                        "--ab 120 --visibility-kernel-ab"), until="ab: done"),
    # (phase N4, an internal note: the transparent
    # kernel's A/B, a window between two baselines, at 4 players and at
    # Damnation's spawn (the transparents' heaviest); and the stall breakdown
    # with it on, its cycles a vertex by stage)
    "bloodgulch-4p-transparent-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                         "--ab 300 --transparent-kernel-ab"), until="ab: done"),
    "damnation-transparent-ab": dict(with_build_args(mp_scene("damnation"), "--ab 600 --transparent-kernel-ab"),
                                     until="ab: done"),
    # (phase N4 part 2, an internal note: its
    # stages' A/B with the kernel on in each window; 120 frames a window, a
    # 3-4 ms effect at 4 views: the working rules's short discs)
    "bloodgulch-4p-transparent-stages-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                                "--ab 120 --transparent-stages-ab"), until="ab: done"),
    # (phase N4 part 3: the stages, then the stages and the draw, against
    # the kernel alone; 300 frames a window, the draw's effect under 1 ms in
    # Flycast: the working rules's short discs keep longer windows for those)
    "bloodgulch-4p-transparent-draw-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                              "--ab 300 --transparent-draw-ab"), until="ab: done"),
    "bloodgulch-4p-transparent-record-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                                "--ab 120 --transparent-record-ab"), until="ab: done"),
    "bloodgulch-transparent-record-ab": dict(with_build_args(mp_scene("bloodgulch"), "--ab 300 --transparent-record-ab"),
                                             until="ab: done"),
    # (phase N27's fused body, on the record: 4 views at 300 frames a window,
    # as its effect is under 1 ms: the cache model's -0.5 on disc 107)
    "bloodgulch-4p-transparent-fused-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                               "--ab 300 --transparent-record --transparent-fused-ab"),
                                               until="ab: done"),
    # (step 6: the interleaved recipes through the body, the record and the
    # body on in every window; about 3 ms, so 120 frames a window)
    "bloodgulch-4p-transparent-interleaved-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --transparent-record --transparent-fused --transparent-fused-interleaved-ab"),
        until="ab: done"),
    # (the sky's off-view reject on the combine candidate's all-on build: about
    # 3 ms at Blood Gulch 4 views, 8.7 at Boarding Action, so 120 frames a window)
    # (phase N38's sky records: a baseline, the native sky, a baseline; main's switches otherwise)
    "bloodgulch-4p-native-sky-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --native-sky-ab"), until="ab: done"),
    # (phase N65's baked sky, interleaved: the null window, then the dome against the baseline, every 6 frames; the
    # Damnation scene is its spawn, whose sky shows through the skylight in two of the four views)
    "bloodgulch-4p-ctf-sky-panorama-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --sky-panorama-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "damnation-4p-sky-panorama-ab": dict(
        with_build_args(mp_scene("damnation", players=4), "--ab 120 --ab-interleave 6 --sky-panorama-ab"),
        until="ab: done"),
    "bloodgulch-4p-ctf-native-sky-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --native-sky-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    # (N38 part 2's sky items: a baseline, the native sky, then each of the strip reject, the triangle verdict and
    # the joined strips with it, all three, a baseline)
    # (phase N44: the structure's transparent kernel, a window between two baselines, on the maps it is for)
    **{f"{m}-4p-native-ts-ab": dict(with_build_args(mp_scene(m, players=4), "--ab 120 --native-transparent-structure-ab"),
                                    until="ab: done") for m in ("carousel", "damnation", "boardingaction", "bloodgulch")},
    "bloodgulch-4p-ctf-native-ts-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --native-transparent-structure-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (interleaved: the kernel and the baseline alternate every 6 frames in each window; window 0 the null test)
    "carousel-4p-native-ts-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--ab 120 --ab-interleave 6 --native-transparent-structure-ab"),
        until="ab: done"),
    # (N44's hidden transparent pieces, on the kernel: interleaved every 6 frames; windows the null test, the portal
    # stage alone, then with the blocker stage; Blood Gulch's CTF game the portal stage alone)
    **{f"{m}-4p-th-ab-il": dict(
        with_build_args(mp_scene(m, players=4),
                        "--ab 120 --ab-interleave 6 --native-transparent-structure --transparent-hidden-ab"),
        until="ab: done") for m in ("carousel", "damnation")},
    # (N44's self-illumination, Damnation's live 4-player game, interleaved every 6 frames; windows the null test, the
    # switch; 240 frames a window for effects under 1 ms. The maps converted for the switch: a stale container is not
    # converted again, so remove build/dreamcast/disc/maps/damnation.dcm first)
    "damnation-4p-si-ab-il": dict(
        with_build_args(mp_scene("damnation", players=4), "--ab 240 --ab-interleave 6 --self-illumination-ab"),
        convert_args="--self-illumination-red --self-illumination-plasma", until="ab: done"),
    # (N44's composites, the same way)
    "damnation-4p-tc-ab-il": dict(
        with_build_args(mp_scene("damnation", players=4), "--ab 240 --ab-interleave 6 --transparent-composite-ab"),
        convert_args="--transparent-composite", until="ab: done"),
    # (phase N69's glows: the maps trimmed with the invisible pieces and the glows on walls marked; interleaved every
    # 6 frames, windows the null test, the invisible pieces out (the same picture), the glows on walls out (what a
    # bake would save; timing only))
    "carousel-4p-glow-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--ab 120 --ab-interleave 6 --glow-bake-ab"),
        trim_args=mp_scene("carousel")["trim_args"] + " --trim-glow-invisible --trim-glow-hide a", until="ab: done"),
    "bloodgulch-4p-ctf-glow-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --glow-bake-ab --playtest --playtest-gametype ctf"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-glow-invisible --trim-glow-hide a", until="ab: done"),
    # (the bake's pictures and plain runs: its freeze scenes and spawns with the maps trimmed for it)
    **{f"{m}-{v}-glow{suffix}": dict(base, trim_args=base["trim_args"] + " --trim-glow-bake" + extra)
       for m in ("carousel", "hangemhigh", "prisoner", "bloodgulch", "damnation", "boardingaction")
       for v, pl in (("1p", 1), ("2p", 2), ("4p", 4))
       for suffix, extra in (("", ""), ("-hide-c", " --trim-glow-hide c"), ("-hue", " --trim-glow-hide hue"),
                             ("-beams", " --trim-glow-beams"))
       for base in (mp_scene(m, players=pl),)},
    **{f"{m}-{v}-freeze-{name}": dict(base, start="delay 90\ngame_speed 0\n", trim_args=base["trim_args"] + extra)
       for m in ("carousel", "damnation", "ratrace") for v, pl in (("1p", 1), ("4p", 4))
       for name, extra in (("hide-c", " --trim-glow-hide c"), ("beams", " --trim-glow-beams"))
       for base in (mp_scene(m, players=pl),)},
    # (phase N69's pictures of a cone: one view, the player put facing one of Carousel's ring of cones (below a
    # light at -10.97,1.86) and one of Damnation's ceiling cones, the game frozen; today, as beams, left out)
    **{f"{m}-cone{suffix}": dict(
           with_build_args(mp_scene(m), f"--test-sightline {sight}"), start="delay 200\ngame_speed 0\n",
           trim_args=mp_scene(m)["trim_args"] + extra)
       for m, sight in (("carousel", "-7.6,4.9,-2.6,-10.97,1.86,-2.3"), ("damnation", "2.6,2.98,4.4,6.12,2.98,5.4"))
       for suffix, extra in (("", ""), ("-beams", " --trim-glow-beams"), ("-hide-c", " --trim-glow-hide c"),
                             ("-invisible", " --trim-glow-invisible"))},
    # (phase WP's pictures: Beaver Creek, slayer (no flag to pick up), one view, a walk of stops 60 frames apart from
    # frame 120: the creek from the east bank's edge and from its bed looking north; then on the west source flag
    # (facing the shield): the player teleports and the green flash plays; then each teleporter from outside its base,
    # where its shield's open side faces (the scenery at -3.37,13.68 and 31.47,13.83: inside, a wall stands between),
    # the east one, the west one square and from the side, and the west one from 1.9 units. The game runs:
    # wp_capture.py copies the screenshots off as they land; -nomt: the models' transparents not drawn, the same program:
    # the frames under the shield, for its options' pictures)
    **{f"beavercreek-wp-tour{suffix}": dict(with_build_args(mp_scene("beavercreek"), "--playtest --test-sightline "
        "16.4,12.0,3.0,13.8,15.5,-0.6,"
        "14.2,9.0,-17.0,14.2,20.0,-0.6,"
        "-3.09,13.68,-18.7,0.0,13.68,0.5,"
        "35.0,13.83,3.0,31.47,13.83,0.5,"
        "-6.5,13.68,3.0,-3.37,13.68,0.5,"
        "-5.8,11.8,3.0,-3.37,13.68,0.5,"
        "-5.2,13.68,3.0,-3.37,13.68,0.5"), **extra)
       for suffix, extra in (("", {}), ("-nomt", {"start": "rasterizer_model_transparents false\n"}))},
    # (phase WPB's B and W3: the same walk with the band composite (converter and game --shield-band) and the water's
    # ripple (--water-ripple), each alone and both)
    **{f"beavercreek-wp-tour-{tag}": dict(with_build_args(mp_scene("beavercreek"), f"--playtest {build} --test-sightline "
        "16.4,12.0,3.0,13.8,15.5,-0.6,"
        "14.2,9.0,-17.0,14.2,20.0,-0.6,"
        "-3.09,13.68,-18.7,0.0,13.68,0.5,"
        "35.0,13.83,3.0,31.47,13.83,0.5,"
        "-6.5,13.68,3.0,-3.37,13.68,0.5,"
        "-5.8,11.8,3.0,-3.37,13.68,0.5,"
        "-5.2,13.68,3.0,-3.37,13.68,0.5"), convert_args=convert)
       for tag, build, convert in (("band", "--shield-band", "--shield-band"),
                                   ("ripple", "--water-ripple", "--water-ripple"),
                                   ("both", "--shield-band --water-ripple", "--shield-band --water-ripple"),
                                   ("band-probe-d", "--shield-band --probe-define HALO_DC_PROBE_BAND_D", "--shield-band"),
                                   ("band-probe-b", "--shield-band --probe-define HALO_DC_PROBE_BAND_B", "--shield-band"),
                                   ("band-probe-copy", "--shield-band --probe-define HALO_DC_PROBE_BAND_COPY",
                                    "--shield-band"),
                                   ("band-probe-copy4444", "--shield-band --probe-define HALO_DC_PROBE_BAND_COPY "
                                    "--probe-define HALO_DC_PROBE_BAND_4444", "--shield-band"))},
    # (phase PF2's pictures of Sidewinder's small pine at the far level's cutoff (155 pixels across; the spawn's pines are
    # 244 at one view, the 4-view views' 122), one view, the player put on the line from the pine at -19.5,-14.0 through
    # the first player's spawn, 46 and 60 units from it (155 and 120 pixels across), the game frozen; -today:
    # --trim-pine-far left out)
    **{f"sidewinder-pine-{px}{suffix}": dict(
           with_build_args(mp_scene("sidewinder"), f"--test-sightline {sight}"), start="delay 200\ngame_speed 0\n",
           trim_args=mp_scene("sidewinder")["trim_args"].replace(" --trim-pine-far", "") if suffix else
           mp_scene("sidewinder")["trim_args"])
       for px, sight in (("150", "-44.2,-52.7,-3.1,-19.5,-14.0,-0.6"), ("120", "-51.7,-64.5,-3.1,-19.5,-14.0,-0.6"))
       for suffix in ("", "-today")},
    # (phase AS's pictures of the swaying scenery (--trim-static-sway), one view, the player put facing the tree from some
    # distance, the game frozen at the same tick: today as it is, static with TRIM_ARGS_EXTRA="--trim-static-sway" in the
    # environment (the same words as the stress scenes' A/B, so the converted maps are the cache's)
    **{f"as-{name}": dict(
           with_build_args(mp_scene(m), f"--test-sightline {sight}"), start="delay 200\ngame_speed 0\n")
       for name, m, sight in (("sidewinder-pine", "sidewinder", "22.7,17.5,-0.5,22.7,39.5,-0.5"),
                              ("beavercreek-pine", "beavercreek", "7.5,7.7,0.3,15.5,7.7,3.0"),
                              ("beavercreek-leafy", "beavercreek", "8.0,14.1,0.3,16.7,14.1,2.0"),
                              ("bloodgulch-plant", "bloodgulch", "26.8,-92.5,3.5,26.8,-98.9,2.0"))},
    # (sizing: the in-air pieces (class c, the cones) left out, nothing baked)
    **{f"{m}-{v}-{name}": dict(base, trim_args=base["trim_args"] + extra)
       for m in ("carousel", "damnation", "ratrace") for v, pl in (("1p", 1), ("2p", 2), ("4p", 4))
       for name, extra in (("ref", ""), ("hide-c", " --trim-glow-hide c"), ("beams", " --trim-glow-beams"))
       for base in (mp_scene(m, players=pl),)},
    # (the invisible pieces left out, every map: its spawn at 1, 2 and 4 views, frozen at 1 and 4, and Blood Gulch's
    # CTF game at 4)
    **{f"{m}-{v}-invisible": dict(base, trim_args=base["trim_args"] + " --trim-glow-invisible")
       for m in MP_MAPS for v, pl in (("1p", 1), ("2p", 2), ("4p", 4))
       for base in (mp_scene(m, players=pl),)},
    **{f"{m}-{v}-freeze-invisible": dict(base, start="delay 90\ngame_speed 0\n",
                                         trim_args=base["trim_args"] + " --trim-glow-invisible")
       for m in MP_MAPS for v, pl in (("1p", 1), ("4p", 4))
       for base in (mp_scene(m, players=pl),)},
    # (N69 step 2: with the invisible pieces out, the hidden test on and off (--no-transparent-hidden): what the test
    # costs on what is left, the wall glows, against the triangles it hides)
    **{f"{m}-4p-freeze-invisible{suffix}": dict(
           with_build_args(mp_scene(m, players=4), extra), start="delay 90\ngame_speed 0\n",
           trim_args=mp_scene(m)["trim_args"] + " --trim-glow-invisible")
       for m in ("carousel", "boardingaction", "damnation")
       for suffix, extra in (("-th", ""), ("-noth", "--no-transparent-hidden"),
                             ("-thcount", "--transparent-hidden-count"))},
    "bloodgulch-4p-ctf-invisible-noth": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--playtest --playtest-gametype ctf --no-transparent-hidden"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-glow-invisible"),
    "bloodgulch-4p-ctf-invisible": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--playtest --playtest-gametype ctf"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-glow-invisible"),
    **{f"{m}-{v}-freeze-glow{suffix}": dict(base, start="delay 90\ngame_speed 0\n",
                                            trim_args=base["trim_args"] + " --trim-glow-bake" + extra)
       for m in ("carousel", "hangemhigh", "prisoner", "bloodgulch", "damnation", "boardingaction")
       for v, pl in (("1p", 1), ("4p", 4))
       for suffix, extra in (("", ""), ("-hide-c", " --trim-glow-hide c"), ("-hue", " --trim-glow-hide hue"),
                             ("-beams", " --trim-glow-beams"))
       for base in (mp_scene(m, players=pl),)},
    "bloodgulch-4p-ctf-th-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --native-transparent-structure --transparent-hidden-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-ctf-thp-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --native-transparent-structure --transparent-hidden-ab "
                        "--transparent-hidden-portal --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N69: a unit of fewer than 8 triangles casts no blocker ray of N44's hidden test, interleaved every 6 frames;
    # 240 frames a window for an effect under 1 ms; windows b1, sb, b2)
    **{f"{m}-4p-sb-ab-il": dict(
        with_build_args(mp_scene(m, players=4), "--ab 240 --ab-interleave 6 --transparent-hidden-blocker-least 8 "
                        "--transparent-hidden-blocker-least-ab"),
        until="ab: done") for m in ("carousel", "boardingaction")},
    "bloodgulch-4p-ctf-sb-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --transparent-hidden-blocker-least 8 "
                        "--transparent-hidden-blocker-least-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (the scenery cull: window 0 the null test, window 1 the cull against the baseline in turns of 6 frames)
    "bloodgulch-ctf-sightline-roof-scenery-cull-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5 "
                        "--ab 240 --ab-start 480 --ab-interleave 6 --scenery-cull-ab"), until="ab: done"),
    "bloodgulch-4p-ctf-scenery-cull-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-start 480 --ab-interleave 6 --scenery-cull-ab --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    # (lever S, phase N67: the static scenery from records; window 0 the null test, window 1 the records against the
    # baseline in turns of 6 frames. The sightline: the first player on the red base's front looking at the blue base)
    "bloodgulch-ctf-sightline-roof-scenery-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5 "
                        "--ab 240 --ab-start 480 --ab-interleave 6 --scenery-records-ab"), until="ab: done"),
    "bloodgulch-4p-ctf-scenery-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-start 480 --ab-interleave 6 --scenery-records-ab --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-item-records-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --item-records-ab"), until="ab: done"),
    "bloodgulch-4p-ctf-item-records-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --item-records-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-sky-items-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --native-sky-ab --sky-items-ab"),
        until="ab: done"),
    "bloodgulch-4p-ctf-sky-items-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --native-sky-ab --sky-items-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-view-reject-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), ALL_ON + " --ab 120 --transparent-view-reject-ab"),
        until="ab: done"),
    "boardingaction-4p-view-reject-ab": dict(
        with_build_args(mp_scene("boardingaction", players=4), ALL_ON + " --ab 120 --transparent-view-reject-ab"),
        until="ab: done"),
    "damnation-transparent-draw-ab": dict(with_build_args(mp_scene("damnation"), "--ab 300 --transparent-draw-ab"),
                                          until="ab: done"),
    "bloodgulch-4p-stalls-t": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                   "--ab 180 --vertex-audit --stalls --transparent-kernel"),
                                   until="ab: done"),
    # (phase N6's 3c: the kept panels and the one-write flush, windows between
    # two baselines; short, as the HUD line resolves them)
    "bloodgulch-4p-hud-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --hud-ab"),
                                 until="ab: done"),
    # (small-wins step 10: K9's lazy decal state and K7's sweep table: five windows, 240 frames each,
    # as the effects are 0.2 to 0.4 ms)
    "bloodgulch-4p-small-kernels-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                           "--ab 240 --small-kernels-ab"), until="ab: done"),
    # (small-wins step 12: four of N30's items, seven windows of 240 frames, the all-on stack's switches as
    # constants so each window's effect is read on top of it)
    "bloodgulch-4p-small-wins-3-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                          ALL_ON + " --ab 240 --small-wins-3-ab"), until="ab: done"),
    "damnation-4p-small-wins-3-ab": dict(with_build_args(mp_scene("damnation", players=4),
                                                         ALL_ON + " --ab 240 --small-wins-3-ab"), until="ab: done"),
    # (small-wins step 17: N37's counted items, a baseline, each, a baseline; the CTF game, 4 views)
    "bloodgulch-4p-ctf-small-wins-4-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        ALL_ON + " --ab 240 --small-wins-4-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-ctf-teleporter-check": with_build_args(
        mp_scene("bloodgulch", players=4),
        "--teleporter-index --teleporter-index-check --playtest --playtest-gametype ctf"),
    "hangemhigh-4p-teleporter-check": with_build_args(
        mp_scene("hangemhigh", players=4),
        "--teleporter-index --teleporter-index-check --playtest --playtest-gametype ctf"),
    # (small-wins step 18: N43's find E on the fights, where a muzzle flash lights the room; a baseline, lights skip,
    # a baseline; the carousel one is the fight check's scene)
    "bloodgulch-4p-fight-small-wins-5-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --small-wins-5-ab --test-fight 1 --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "carousel-4p-fight-lights-skip-begin": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--lights-skip --lights-skip-begin --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "carousel-4p-fight-spin": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--lights-skip --spin-us 2800 --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "carousel-4p-fight-ic": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--item-census --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "carousel-4p-fight-ic-lights-skip": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--item-census --lights-skip --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "carousel-4p-fight-ta": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ta-census 60 --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "carousel-4p-fight-ta-lights-skip": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ta-census 60 --lights-skip --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "carousel-4p-fight-lights-check": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--lights-skip-check --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-4p-fight-lights-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--lights-skip-check --test-fight 1 --playtest --playtest-gametype ctf"), warmup=5, lines=8),
    "carousel-4p-fight-small-wins-5-ab": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 120 --small-wins-5-ab --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    # (small-wins step 19: N52's find 1, the glyph cache, on the fights, where kill messages add characters)
    "carousel-4p-fight-glyph-check": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--glyph-cache --glyph-cache-check --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "carousel-4p-fight-hud3": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--glyph-cache --crosshair-stagger --nav-stagger --test-fight 1 --test-fight-at-spawn "
                        "--playtest --playtest-gametype ctf"), warmup=5, lines=8),
    "bloodgulch-4p-ctf-hud3": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--glyph-cache --crosshair-stagger --nav-stagger --playtest --playtest-gametype ctf")),
    "carousel-4p-fight-glyph": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--glyph-cache --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-4p-ctf-small-wins-6-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        ALL_ON + " --ab 120 --small-wins-6-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    # (small-wins step 21: the fight A/B interleaved, build.py --ab-interleave: a candidate and the baseline alternate
    # every 6 frames, each window's sides over the same fight; window 0 is the null test)
    "carousel-4p-fight-small-wins-5-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 120 --ab-interleave 6 --small-wins-5-ab --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    "carousel-4p-fight-small-wins-6-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 120 --ab-interleave 6 --small-wins-6-ab --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    # (small-wins step 20: the 2026-11-02 list's A/B, interleaved: the CTF game and the fight, 4 views)
    "bloodgulch-4p-ctf-small-wins-7-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --small-wins-7-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "carousel-4p-fight-small-wins-7-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 360 --ab-start 480 --ab-interleave 6 --small-wins-7-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"), until="ab: done"),
    "boardingaction-4p-small-wins-8-ab-il": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--ab 240 --ab-interleave 6 --small-wins-8-ab"),
        until="ab: done"),
    # (phase N45: the lens flares drawn natively, then with the occlusion fix: baseline, null window, each against it in turns)
    "boardingaction-4p-native-flares-ab-il": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--ab 240 --ab-interleave 6 --native-flares-ab"),
        until="ab: done"),
    # (phase N62: the split-screen tier at 4 views, the light cones beyond 15 m then the lens flares not drawn: baseline, null
    # window, each against it in turns; the cones' disc is Carousel's, the flares' Boarding Action's)
    # (the cones' disc is the Carousel fight N62 measured on, windows of 360 frames: the fight's lines swing)
    "carousel-4p-fight-split-effects-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 360 --ab-start 480 --ab-interleave 6 --split-effects-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"), until="ab: done"),
    "boardingaction-4p-split-effects-ab-il": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--ab 240 --ab-interleave 6 --split-effects-ab"),
        until="ab: done"),
    # (the 3-4-view cuts, an internal note: every cut off, all on, off again; --cuts-ab)
    "bloodgulch-4p-ctf-cuts-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --cuts-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-2p-ctf-cuts-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=2),
                        "--ab 240 --ab-interleave 6 --cuts-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    "carousel-4p-cuts-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--ab 240 --ab-interleave 6 --cuts-ab"), until="ab: done"),
    "boardingaction-4p-cuts-ab-il": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--ab 240 --ab-interleave 6 --cuts-ab"),
        until="ab: done"),
    "boardingaction-4p-small-wins-7-ab-il": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--ab 240 --ab-interleave 6 --small-wins-7-ab"),
        until="ab: done"),
    # (small-wins step 21: the second batch's A/B, interleaved; the check builds)
    # (2026-11-02, the user's word: Damnation's sky not drawn, a magenta where it would have shown; a play disc for one
    # player with the controller live: no --no-input, no test input; --playtest is the slayer game the earlier play discs
    # ran, the D-pad's up swapping slayer and CTF)
    "damnation-play-sky-magenta": dict(
        mp_scene("damnation"),
        build_args=mp_scene("damnation")["build_args"].replace(" --no-input", "") +
                   " --sky-skip --sky-skip-magenta --playtest"),
    "damnation-play-sky-skip": dict(
        mp_scene("damnation"),
        build_args=mp_scene("damnation")["build_args"].replace(" --no-input", "") + " --sky-skip --playtest"),
    # (phase N48: the structure's retained draw list, build.py --structure-list-ab, interleaved: a window's list-on and
    # list-off sides alternate every 6 frames over the same frames; window 0 is the null test)
    "boardingaction-4p-structure-list-ab-il": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--ab 120 --ab-interleave 6 --structure-list-ab"),
        until="ab: done"),
    "damnation-4p-structure-list-ab-il": dict(
        with_build_args(mp_scene("damnation", players=4), "--ab 120 --ab-interleave 6 --structure-list-ab"),
        until="ab: done"),
    "bloodgulch-4p-ctf-structure-list-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --structure-list-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (phase N73's D1, the structure's draws on a short path (the list with it): a baseline, D1 on, a baseline,
    # interleaved every 6 frames; the measured scene and the two worst maps, 4 views)
    "bloodgulch-4p-ctf-structure-draws-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --structure-draws-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    **{f"{m}-4p-structure-draws-ab-il": dict(
        with_build_args(mp_scene(m, players=4), "--ab 120 --ab-interleave 6 --structure-draws-ab"), until="ab: done")
       for m in ("carousel", "boardingaction")},
    # (its TA words' check: the list and D1 on in odd frames of a freeze scene, every frame's digest the same)
    **{f"{m}-4p-freeze-structure-draws-check": dict(
        with_build_args(mp_scene(m, players=4), "--structure-draws-check"), start="delay 90\ngame_speed 0\n")
       for m in ("carousel", "boardingaction", "damnation", "sidewinder")},
    "bloodgulch-4p-ctf-freeze-structure-draws-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--structure-draws-check --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n"),
    # (phase S: the lean draw of plain objects. Its check: on in odd frames, a TA digest a frame, frozen; its A/Bs:
    # null test, the lean draw, a baseline, by turns of 6 frames)
    "bloodgulch-4p-ctf-freeze-lean-small-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--lean-small-check --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n"),
    "bloodgulch-4p-fight-freeze-mid-lean-small-check": dict(with_build_args(
        mp_scene("bloodgulch", players=4),
        "--lean-small-check --test-fight 1 --playtest --playtest-gametype ctf --fight-freeze 1200"), warmup=11, lines=2),
    "bloodgulch-ctf-sightline-roof-freeze-lean-small-check": dict(
        with_build_args(mp_scene("bloodgulch"), "--lean-small-check --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        start="delay 300\ngame_speed 0\n"),
    # (the cache model's A/B, frozen: off, on, on in one loop by turns, --lean-small-parity)
    "bloodgulch-4p-ctf-freeze-lean-small-parity": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--lean-small-parity --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n"),
    "bloodgulch-4p-fight-freeze-mid-lean-small-parity": dict(with_build_args(
        mp_scene("bloodgulch", players=4),
        "--lean-small-parity --test-fight 1 --playtest --playtest-gametype ctf --fight-freeze 1200"), warmup=11, lines=2),
    "bloodgulch-4p-ctf-lean-small-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --lean-small-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-2p-ctf-lean-small-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=2),
                        "--ab 240 --ab-interleave 6 --lean-small-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (the second programs: null, the lean draw with the two loops, the two loops alone, a baseline; 2p longer)
    "bloodgulch-4p-ctf-lean-small-ab2-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --lean-small-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-2p-ctf-lean-small-ab2-il": dict(
        with_build_args(mp_scene("bloodgulch", players=2),
                        "--ab 480 --ab-interleave 6 --lean-small-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-lean-small-ab2-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --lean-small-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-ctf-sightline-roof-lean-small-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 240 --ab-interleave 6 --lean-small-ab --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        until="ab: done"),
    "bloodgulch-4p-fight-lean-small-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --lean-small-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N67 K1: null test, the item scan from the kept slots, a baseline; the CTF 4-view game, windows of 120 frames)
    "bloodgulch-4p-ctf-item-index-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --item-index-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-ctf-small-wins-8-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --small-wins-8-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (phase N50's sound items: each on alone against the baseline in turns, the Blood Gulch 4 player fight (the
    # driver gives the players infinite ammo), as the fight discs run it; the sound line is the console's)
    "bloodgulch-4p-fight-sound-items-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-start 480 --ab-interleave 6 --sound-items-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-sound-items-all-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-start 480 --ab-interleave 6 --sound-items-ab --sound-items-all-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N97's probe: the ceiling of an ARM7 sound driver. Windows: null test, N50's C, every voice moved on by the
    # clock with no channel (silent), and both; slices of 30 frames, so a voice's start again after a silent slice
    # is a small part of the baseline's sound)
    "bloodgulch-4p-fight-sound-ceiling-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 360 --ab-start 480 --ab-interleave 30 --sound-items-ab --sound-ceiling-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    **{f"bloodgulch-{p}p-ctf-sound-ceiling-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=p),
                        "--ab 240 --ab-interleave 30 --sound-items-ab --sound-ceiling-ab --playtest --playtest-gametype ctf"),
        until="ab: done") for p in (2, 4)},
    # (the glyph cache's recheck, interleaved: the CTF game's HUD, and the Blood Gulch fight; --small-wins-6-ab's rows)
    "bloodgulch-4p-ctf-small-wins-6-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --small-wins-6-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-small-wins-6-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-start 480 --ab-interleave 6 --small-wins-6-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (the 1-view target's worst case, the user 2026-11-03: Blood Gulch's canyon seen from the red base's front, the
    # blue base at its far end; a real CTF game, one view; the player put at frame 120 on the floor at 96,-147 facing
    # 40,-79,1.5)
    "bloodgulch-ctf-sightline": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--playtest --playtest-gametype ctf --test-sightline 96.0,-147.0,1.5,40.0,-79.0,1.5")),
    # (the same view from the red base's roof, N67's heavy one: Flycast work 25.9 ms, the timing model 49.1 -- the
    # user's 20-22 fps; the ground point's middle rise hides the far base)
    "bloodgulch-ctf-sightline-roof": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5")),
    # (N67: the roof's stall breakdown, six windows of the SH-4's counters, two events each, by line and by the
    # structure and its stages alone (--stalls-structure): the driver's transform, walk and emission, the draw's
    # set-up, each pass's set-up, the detail keys and each pass's list end; what the operand cache's RAM mode costs)
    "bloodgulch-ctf-sightline-roof-stalls": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5 "
                        "--ab 180 --vertex-audit --stalls --stalls-structure"), until="ab: done"),
    # (N67's lever T, build.py --transparent-batch-ab: interleaved every 6 frames, 240 frames a window (an effect of
    # a few Flycast ms at 4 views, under 1 at the roof's sightline); windows the null test, the batch)
    "bloodgulch-ctf-sightline-roof-lt-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 240 --ab-interleave 6 --transparent-batch-ab --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"), until="ab: done"),
    "carousel-4p-lt-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--ab 240 --ab-interleave 6 --transparent-batch-ab"),
        until="ab: done"),
    "bloodgulch-4p-ctf-lt-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --transparent-batch-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N67's T0, the structure's transparent groups that would send nothing left out before their set-up, and
    # after it lever T's batch: windows a baseline, T0, T0 and the batch, a baseline, interleaved)
    "bloodgulch-ctf-sightline-roof-t0-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 240 --ab-interleave 6 --transparent-empty-ab --transparent-batch-ab --playtest "
                        "--playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"), until="ab: done"),
    "bloodgulch-4p-ctf-t0-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --transparent-empty-ab --transparent-batch-ab --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    "carousel-4p-fight-small-wins-8-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 360 --ab-start 480 --ab-interleave 6 --small-wins-8-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-ctf-marker-memo-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--marker-memo --marker-memo-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "carousel-4p-fight-marker-memo-check": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--marker-memo --marker-memo-check --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "bloodgulch-4p-ctf-sphere-memo-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--sphere-memo --sphere-memo-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "carousel-4p-fight-sphere-memo-check": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--sphere-memo --sphere-memo-check --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "bloodgulch-4p-ctf-lights-once-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--lights-once --lights-once-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "carousel-4p-fight-lights-once-check": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--lights-once --lights-once-check --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "bloodgulch-4p-ctf-occlusion-batch-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--occlusion-batch --occlusion-batch-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    # (N59's find, the structure's lightmap and base passes by one loop: the A/B discs, interleaved, at the CTF game
    # and Boarding Action, 4 views; the check builds)
    "bloodgulch-4p-ctf-pair-emit-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --pair-emit-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "boardingaction-4p-pair-emit-ab-il": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--ab 240 --ab-interleave 6 --pair-emit-ab"),
        until="ab: done"),
    # (N76's small wins: the A/B disc at the CTF game, 4 views, interleaved, each item on alone; the check builds)
    "bloodgulch-4p-ctf-n76-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --n76-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-ctf-groups-pipelined-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--groups-pipelined --floor-kernels-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    # (small-wins step 20: the A/B at the CTF game, 4 views, interleaved, each item on alone)
    "bloodgulch-4p-ctf-sw20-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --small-wins-20-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (small-wins step 22: E7, O2 and P1 each on alone against the baseline, at the CTF game's 4 views and at the roof;
    # the E7 check: every transparent group scanned both ways, a difference named)
    "bloodgulch-4p-ctf-sw22-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --small-wins-22-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-ctf-sightline-roof-sw22-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 240 --ab-interleave 6 --small-wins-22-ab --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        until="ab: done"),
    "bloodgulch-4p-fight-sw22-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --small-wins-22-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-ctf-e7-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--transparent-empty-fast --transparent-empty-fast-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-ctf-sightline-roof-e7-check": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--transparent-empty-fast --transparent-empty-fast-check --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        warmup=5, lines=8),
    "bloodgulch-4p-ctf-sw22-on": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--transparent-empty-fast --occlusion-eight --popcount-inline --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-4p-ctf-sw22-off": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    # (phase N87: the views' tile matrices kept, A/B, CTF 4p; and the plain switch on, for the gate and pictures)
    "bloodgulch-4p-ctf-view-tiles-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --view-tiles-kept-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (phase WPB's C1: the five kept tile arrays a TA buffer. The checks (on, and off for the count before) read each
    # kept array back and count the words written; the A/Bs interleaved, a null test then C1 against D81 alone; the
    # plain scenes with it on, for the gate and pictures)
    **{f"{m}{views}-ctf-c1{tag}": with_build_args(
        mp_scene(m, players=players), f"{extra} --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch", "carousel") for views, players in (("", 1), ("-2p", 2), ("-3p", 3), ("-4p", 4))
       for tag, extra in (("-check", "--composite-tile-slot --composite-tile-slot-check"),
                          ("-check-off", "--no-composite-tile-slot --composite-tile-slot-check"),
                          ("", "--composite-tile-slot"))},
    **{f"{m}{views}-ctf-c1-ab-il": dict(with_build_args(
        mp_scene(m, players=players), f"--data-align 0x4000 --ab {frames} --ab-interleave 6 --composite-tile-slot-ab "
        "--playtest --playtest-gametype ctf"), until="ab: done")
       for m in ("damnation", "bloodgulch", "carousel")
       for views, players, frames in (("", 1, 300), ("-2p", 2, 240), ("-4p", 4, 180))},
    # (N87: the glyph cache alone in the Blood Gulch fight, where kills' messages add characters (a whole conversion
    # of the character cache is about 22 model ms); long interleaved windows: disc 152's 60 frames a side read +-10)
    "bloodgulch-4p-fight-glyph-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --glyph-cache-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-ctf-view-tiles": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--view-tiles-kept --playtest --playtest-gametype ctf")),
    # (small-wins step 20, N52 #12: the HUD's run copy, A/B and check, CTF 4p)
    # (phase N90, N87's H1: the HUD's text quads kept. The CTF game's start messages show until about frame 240: the
    # A/B's windows are 60 frames from frame 60, interleaved; the fight's are long, as the glyph cache's)
    "bloodgulch-4p-ctf-hud-text-quads": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--hud-text-quads --playtest --playtest-gametype ctf")),
    "bloodgulch-4p-ctf-hud-text-quads-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--hud-text-quads --hud-text-quads-check --playtest --playtest-gametype ctf")),
    # (the pictures: the game frozen while its start messages show, today's text and the kept quads)
    "bloodgulch-4p-ctf-freeze-text": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                          "--playtest --playtest-gametype ctf"),
                                          start="delay 90\ngame_speed 0\n"),
    "bloodgulch-4p-ctf-freeze-text-quads": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                                "--hud-text-quads --playtest --playtest-gametype ctf"),
                                                start="delay 90\ngame_speed 0\n"),
    "bloodgulch-4p-ctf-hud-text-quads-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 60 --ab-start 60 --ab-interleave 6 --hud-text-quads-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "carousel-4p-fight-hud-text-quads-check": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--hud-text-quads --hud-text-quads-check --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    # (N94 H0, --occlusion-still: the CTF scene's eyes never move, so its A/B reads the ceiling; the fight's, where
    # a third of the view-frames have a still camera, reads play)
    "bloodgulch-4p-ctf-occlusion-still-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --ab-interleave 6 --occlusion-still-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-occlusion-still-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --occlusion-still-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-occlusion-still-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--occlusion-still --occlusion-still-check --test-fight 1 --playtest --playtest-gametype ctf"),
        warmup=5, lines=20),
    "bloodgulch-4p-ctf-occlusion-still-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--occlusion-still --occlusion-still-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-4p-fight-hud-text-quads-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --hud-text-quads-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (phase NAV: the nav point's marker and readout as the view turns away from a flag, --test-flag-turn, pictures by
    # flag_turn_pictures.py; -meter: with --no-nav-meter-off, the readout drawn as before)
    **{f"bloodgulch{v}-ctf-flag-turn{m}": with_build_args(
        mp_scene("bloodgulch", players=pl),
        f"--test-flag-look 12 --test-flag-turn {x}--playtest --playtest-gametype ctf")
       for v, pl in (("", 1), ("-4p", 4)) for m, x in (("", ""), ("-meter", "--no-nav-meter-off "))},
    # (phase NAV: the readout off against drawn, the A/B interleaved; window 0 is the null test)
    "bloodgulch-4p-ctf-nav-meter-off-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --nav-meter-off-ab --test-flag-look 12 --test-flag-turn 3 "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (the same held pose, a plain run, and with the readout drawn)
    "bloodgulch-4p-ctf-nav-hold": with_build_args(
        mp_scene("bloodgulch", players=4),
        "--test-flag-look 12 --test-flag-turn 3 --playtest --playtest-gametype ctf"),
    # (the readout drawn, held from the start at pose 4, 170 degrees: what the turn's pose 4 must look like)
    "bloodgulch-4p-ctf-nav-hold170-meter": with_build_args(
        mp_scene("bloodgulch", players=4),
        "--test-flag-look 12 --test-flag-turn 4 --no-nav-meter-off --playtest --playtest-gametype ctf"),
    "bloodgulch-4p-ctf-nav-hold-meter": with_build_args(
        mp_scene("bloodgulch", players=4),
        "--test-flag-look 12 --test-flag-turn 3 --no-nav-meter-off --playtest --playtest-gametype ctf"),
    "bloodgulch-4p-ctf-hud-run-copy-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --hud-run-copy-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N88 L1: an object's light from the lightmap under it kept by its inputs; A/B at CTF 4p and the roof, the
    # check at CTF 4p and in the 4-view fight, where players, weapons and grenades move)
    "bloodgulch-4p-ctf-static-light-memo-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --static-light-memo-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N100 K1: matrix4x3_multiply by N23's exact kernel, with N75's relative once (never read on the console) and
    # both; A/B at CTF 4p and in the 4-view fight (read its prep and tick lines: its frame swings), the check in both)
    "bloodgulch-4p-ctf-matrix-unrolled-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --matrix-unrolled-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-matrix-unrolled-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --matrix-unrolled-ab --test-fight 1 --playtest "
                        "--playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-ctf-matrix-unrolled-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--matrix-unrolled --matrix-unrolled-check --playtest --playtest-gametype ctf")),
    "bloodgulch-4p-fight-matrix-unrolled-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--matrix-unrolled --matrix-unrolled-check --test-fight 1 --playtest --playtest-gametype ctf")),
    "bloodgulch-ctf-sightline-roof-static-light-memo-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 240 --ab-interleave 6 --static-light-memo-ab --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        until="ab: done"),
    "bloodgulch-ctf-sightline-roof-static-light-memo-check": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--static-light-memo --static-light-memo-check --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        warmup=5, lines=8),
    "bloodgulch-4p-ctf-static-light-memo-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--static-light-memo --static-light-memo-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-4p-fight-static-light-memo-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--static-light-memo --static-light-memo-check --test-fight 1 --playtest --playtest-gametype ctf"),
        warmup=5, lines=20),
    # (phase N93, N92's K: a view's walk of a structure meshlet wholly inside it kept. The check at CTF 4p and in the
    # 4-view fight, where the eyes move; the A/B at CTF 4p, the roof and the fight; the pictures frozen, off and on)
    "bloodgulch-4p-ctf-walk-kept": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--walk-kept --playtest --playtest-gametype ctf")),
    "bloodgulch-4p-ctf-walk-kept-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--walk-kept --walk-kept-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-4p-fight-walk-kept-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--walk-kept --walk-kept-check --test-fight 1 --playtest --playtest-gametype ctf"),
        warmup=5, lines=20),
    "bloodgulch-4p-ctf-freeze-walk-kept": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                               "--walk-kept --playtest --playtest-gametype ctf"),
                                               start="delay 300\ngame_speed 0\n"),
    "bloodgulch-4p-ctf-walk-kept-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --walk-kept-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-ctf-sightline-roof-walk-kept-ab-il": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 240 --ab-interleave 6 --walk-kept-ab --playtest --playtest-gametype ctf "
                        "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        until="ab: done"),
    "bloodgulch-4p-fight-walk-kept-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --walk-kept-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (phase KS, an internal note: walk-kept's twice-size tables. The check with the rule on at CTF 4p and
    # on Sidewinder's stress path; the picture frozen with the rule on (against the walk-kept freeze above); the
    # interleaved A/Bs, K on in both windows: window 0 the null, window 1 the rule on against off)
    "bloodgulch-4p-ctf-walk-kept-big": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--walk-kept-big --playtest --playtest-gametype ctf")),
    "bloodgulch-4p-ctf-walk-kept-big-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--walk-kept-big --walk-kept-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "sidewinder-4p-stress-walk-kept-big-check": dict(
        with_build_args(mp_scene("sidewinder", players=4),
                        "--walk-kept-big --walk-kept-check --playtest --playtest-gametype ctf "
                        "--test-tour dreamcast/bench/stress/sidewinder-4p.h"),
        warmup=5, lines=20),
    "bloodgulch-4p-ctf-freeze-walk-kept-big": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--walk-kept-big --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n"),
    "bloodgulch-4p-ctf-walk-kept-big-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --walk-kept-big-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "sidewinder-4p-stress-walk-kept-big-ab-il": dict(
        with_build_args(mp_scene("sidewinder", players=4),
                        "--ab 240 --ab-interleave 10 --walk-kept-big-ab --playtest --playtest-gametype ctf "
                        "--test-tour dreamcast/bench/stress/sidewinder-4p.h"),
        until="ab: done"),
    "bloodgulch-4p-ctf-lod-scale-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --split-lod-scale-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-lod-scale-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --split-lod-scale-ab --test-fight 1 "
                        "--test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    "bloodgulch-4p-fight-lod-scale-x3-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 1200 --ab-start 480 --ab-interleave 6 --split-lod-scale-ab --split-lod-scale-repeat "
                        "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (PROBE, phase N130: D92's 0.7 at 2 views too (HALO_DC_PROBE_SPLIT_LOD_2V), in
    # the 2-view fight's interleaved A/B as the 4-view x3's)
    **{f"{m}-2p-fight-lod-scale-x3-ab-il": dict(
        with_build_args(mp_scene(m, players=2),
                        "--ab 600 --ab-start 480 --ab-interleave 6 --split-lod-scale-ab --split-lod-scale-repeat "
                        "--probe-define HALO_DC_PROBE_SPLIT_LOD_2V --test-fight 1 " + ("" if m == "bloodgulch" else "--test-fight-at-spawn ")
                        + "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("longest", "bloodgulch", "damnation", "carousel")},
    "bloodgulch-4p-ctf-hud-run-copy-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--hud-run-copy --hud-run-copy-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    # (small-wins step 20's checks: each item's result made again the old way and compared, CTF 4p and 1p)
    "bloodgulch-4p-ctf-frustum-once-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--frustum-camera-once --frustum-camera-once-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-frustum-once-check": dict(
        with_build_args(mp_scene("bloodgulch", players=1), "--frustum-camera-once --frustum-camera-once-check"),
        warmup=5, lines=8),
    "bloodgulch-4p-ctf-objects-once-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--objects-walked-once --objects-walked-once-check --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    "bloodgulch-objects-once-check": dict(
        with_build_args(mp_scene("bloodgulch", players=1), "--objects-walked-once --objects-walked-once-check"),
        warmup=5, lines=8),
    # (N72's and N75's small wins: the A/B disc at the CTF game, 4 views, interleaved, each item on alone)
    "bloodgulch-4p-ctf-n72-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 240 --ab-interleave 6 --n72-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (the maintainer's small wins from N72: memset's calls by caller and size, CTF 4p)
    "bloodgulch-4p-ctf-memset-census": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--memset-census --playtest --playtest-gametype ctf"),
        warmup=5, lines=10),
    "bloodgulch-4p-ctf-int16-two-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--int16-two --int16-two-check --playtest --playtest-gametype ctf"), warmup=5, lines=8),
    "bloodgulch-groups-pipelined-check": dict(
        with_build_args(mp_scene("bloodgulch"), "--groups-pipelined --floor-kernels-check"), warmup=5, lines=8),
    # (SL, N67 section 15: the structure's specular lightmap pass the device leaves out not called: Damnation 4 views'
    # A/B disc, interleaved; the check builds at 4 and 1 view; the freezes take --build-args=--specular-skip)
    "damnation-4p-specular-skip-ab-il": dict(
        with_build_args(mp_scene("damnation", players=4), "--ab 240 --ab-interleave 6 --specular-skip-ab"),
        until="ab: done"),
    "damnation-4p-specular-skip-check": dict(
        with_build_args(mp_scene("damnation", players=4), "--specular-skip-check"), warmup=5, lines=8),
    "damnation-specular-skip-check": dict(
        with_build_args(mp_scene("damnation"), "--specular-skip-check"), warmup=5, lines=8),
    "bloodgulch-4p-ctf-pair-emit-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--pair-emit --pair-emit-check --playtest --playtest-gametype ctf"), warmup=5, lines=8),
    "boardingaction-4p-pair-emit-check": dict(
        with_build_args(mp_scene("boardingaction", players=4), "--pair-emit --pair-emit-check"), warmup=5, lines=8),
    # (an internal note: N58 D, N51's near walk and N49 F3, each on alone against the baseline in
    # turns; the CTF game standing, and walking from frame 120 (--test-walk: the players' pill queries move, which
    # N58 C's memo does not keep); the check builds, and the walking game plain)
    **{f"bloodgulch-4p-ctf{walk}-opus-small-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        f"--ab 240 --ab-interleave 6 --opus-small-ab{flag} --playtest --playtest-gametype ctf"),
        until="ab: done")
       for walk, flag in (("", ""), ("-walk", " --test-walk"))},
    **{f"bloodgulch-4p-ctf{walk}-{name}-check": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        f"--{name} --{name}-check{flag} --playtest --playtest-gametype ctf"), warmup=5, lines=8)
       for walk, flag in (("", ""), ("-walk", " --test-walk"))
       for name in ("sphere-walk", "near-walk-two", "lit-cache")},
    "bloodgulch-4p-ctf-walk": with_build_args(mp_scene("bloodgulch", players=4),
                                              "--test-walk --playtest --playtest-gametype ctf"),
    "carousel-4p-fight-occlusion-batch-check": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--occlusion-batch --occlusion-batch-check --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), warmup=5, lines=8),
    "carousel-4p-fight-small-wins-6-ab": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--ab 120 --small-wins-6-ab --test-fight 1 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-fight-lights-skip": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--lights-skip --test-fight 1 --playtest --playtest-gametype ctf"), warmup=5, lines=8),
    "carousel-4p-fight-lights-skip": dict(
        with_build_args(mp_scene("carousel", players=4),
                        "--lights-skip --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        warmup=5, lines=8),
    # (small-wins step 18: the Carousel fight frozen at a game tick, off and with --lights-skip: the pictures, which
    # image_diff must find the same)
    **{f"carousel-4p-fight-freeze{d}{o}": dict(
        with_build_args(mp_scene("carousel", players=4),
                        ("--lights-skip " if o else "") +
                        "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf"),
        start=f"delay {d}\ngame_speed 0\n")
       for d in (600, 660, 720) for o in ("", "-lights-skip")},
    # (phase N15: interpolation's cost, a window between two baselines)
    "bloodgulch-4p-interpolation-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                           "--ab 300 --interpolation-ab"), until="ab: done"),
    # (phase N8b's tier B, an internal note: today's
    # levels, tier B, today's levels, at 4 players, 120 frames a window (about
    # 1 ms resolved: the user's short discs, 2026-10-28); and the spawns with the
    # trim's levels before it, --trim-lod 1, its before and after in Flycast)
    **{f"{name}-lod1": dict(scene, trim_args=scene["trim_args"].replace("--trim-far --trim-fp-quarter", "--trim-lod 1"))
       for name, scene in (("bloodgulch", mp_scene("bloodgulch")),
                           ("bloodgulch-2p", mp_scene("bloodgulch", players=2)),
                           ("bloodgulch-4p", mp_scene("bloodgulch", players=4)))},
    "bloodgulch-4p-tier-b-ab": dict(with_build_args(mp_scene("bloodgulch", players=4), "--ab 120 --tier-b-ab"),
                                    until="ab: done"),
    "bloodgulch-2p-audit": dict(with_build_args(mp_scene("bloodgulch", players=2), "--vertex-audit"),
                                until="audit: done"),
    "bloodgulch-4p-audit": dict(with_build_args(mp_scene("bloodgulch", players=4), "--vertex-audit"),
                                until="audit: done"),
    # (phase N31's scenes, on its branch too: the spawn bench with a game variant running, --playtest: the map started
    # as the game starts it, slayer or capture the flag, the players held still as in the spawn bench. At 1 view the
    # playtest's target stands beside the player; with 4 local players the machine's list is full and there is none)
    **{f"bloodgulch{views}-{kind}": with_build_args(mp_scene("bloodgulch", players=players),
                                                    f"--playtest --playtest-gametype {kind}")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for kind in ("ctf", "slayer")},
    # (phase N40's fight, build.py --test-fight: the four local players fight on a ring in the middle of the map, by
    # the game's clock, from tick 240: walking, strafing, firing in bursts, grenades, the melee, deaths and respawns,
    # each life put back on the ring; kind 2 the same walk and aim with nothing fired, the control. The game's clock is
    # two ticks a frame (the most a 4-view frame takes), so it plays the same frame for frame. The warm-up is five
    # lines and the measure eight (frames 360-840, the fight's 8th to 24th second): bodies and weapons on the floor)
    **{f"bloodgulch-4p{g}-{name}": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                        f"--test-fight {kind} --playtest --playtest-gametype {gt}"),
                                         warmup=5, lines=8)
       for g, gt in (("", "ctf"), ("-slayer", "slayer")) for name, kind in (("fight", 1), ("arena", 2))},
    # (N96: the fight's sample profile over dcload, headless: the game thread by function and bench line, the sound
    # thread by function, from frame 360 for 50 s, the fight's measured stretch (frames 360 to about 800 on the console);
    # PROFFN.BIN goes in the program's /pc folder)
    # (N96: the fight without its 10-second report's seven lines: over dcload-ip each is a round trip in the frame)
    "bloodgulch-4p-fight-quiet": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                      "--test-fight 1 --playtest --playtest-gametype ctf --fight-quiet"),
                                      warmup=5, lines=8),
    # (N96: N50's four exact sound items on together (F, K, D, B), the fight's sound line read against
    # bloodgulch-4p-fight's: their interleaved A/Bs of 11-04 and 11-05 carried no sound field and read under the noise)
    "bloodgulch-4p-fight-sound-fkdb": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                           "--test-fight 1 --playtest --playtest-gametype ctf "
                                                           "--sound-cache-dma --sound-long-lead --sound-gains-on-change "
                                                           "--sound-settle-memo"),
                                           warmup=5, lines=8),
    "bloodgulch-4p-fight-profile": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                        "--test-fight 1 --playtest --playtest-gametype ctf "
                                                        "--sample-profile --sample-profile-window 360,50"),
                                        warmup=5, lines=8),
    # (phase N56: the 1-player game, an internal note: N40's fight with one local
    # player, its ring's first place; and the CTF game with the player walking in a circle, N37's --test-walk)
    # (one tick a frame, the 1-view frame's, and --test-fight-solo: a player with nobody to fight fires at the
    # ground ahead on the fight's rhythm)
    **{f"bloodgulch-{name}": dict(with_build_args(mp_scene("bloodgulch"),
                                                  f"--test-fight {kind} --test-fight-solo --test-fight-one-tick "
                                                  "--playtest --playtest-gametype ctf"),
                                  warmup=5, lines=8)
       for name, kind in (("fight", 1), ("arena", 2))},
    "bloodgulch-ctf-walk": with_build_args(mp_scene("bloodgulch"), "--test-walk --playtest --playtest-gametype ctf"),
    # (phase N43: the same fight on any other map, its ring on the first player's spawn, build.py
    # --test-fight-at-spawn; CTF)
    **{f"{m}-4p-{name}": dict(with_build_args(mp_scene(m, players=4), f"--test-fight {kind} --test-fight-at-spawn "
                                                                      "--playtest --playtest-gametype ctf"),
                              warmup=5, lines=8)
       for m in MP_MAPS if m != "bloodgulch" for name, kind in (("fight", 1), ("arena", 2))},
    # (PROBE, phase N127: the 4-view fight and the CTF spawn with HALO_DC_PROBE_WORST_LINES, the worst 5% of frames by
    # line beside the mean ("worst5:" every 120 frames, from frame 300); -mid traced from frame 480 for the timing model)
    **{f"{m}-4p-{kind}-worst5{mid}": dict(with_build_args(mp_scene(m, players=4), f"{args}--probe-define "
                                                          "HALO_DC_PROBE_WORST_LINES --playtest --playtest-gametype ctf"),
                                          warmup=warmup, lines=lines)
       for m in MP_MAPS if m != "bloodgulch"
       for kind, args in (("fight", "--test-fight 1 --test-fight-at-spawn "), ("arena", "--test-fight 2 --test-fight-at-spawn "),
                          ("ctf", ""))
       for mid, warmup, lines in (("", 5, 20), ("-mid", 8, 6))},
    # (phase PSK, an internal note: the 4-view fight with the particle systems' sprites
    # (--particle-native) and the light volumes (--light-volume-native) built natively: on; each check (both ways,
    # compared); a freeze of each for the pictures; the interleaved, pinned A/B (300-frame windows from 360: a null,
    # each on twice, a closing null); and N127's worst 5% with both on (its off is MAP-4p-fight-worst5))
    **{f"{m}-4p-fight{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"--test-fight 1 --test-fight-at-spawn {args} --playtest "
                        "--playtest-gametype ctf"),
        **({"until": "ab: done"} if "-ab" in kind else {}), warmup=5, lines=20 if "worst5" in kind else 8)
       for m in MP_MAPS if m != "bloodgulch"
       for kind, args in (("-native", "--particle-native --light-volume-native"),
                          ("-native-check", "--particle-native-check --light-volume-native-check"),
                          ("-particle-native-check", "--particle-native-check"),
                          ("-light-volume-native-check", "--light-volume-native-check"),
                          ("-native-ab-il", "--data-align 0x4000 --ab 300 --ab-start 360 --ab-interleave 6 "
                           "--particle-native-ab --light-volume-native-ab"),
                          ("-worst5-native", "--probe-define HALO_DC_PROBE_WORST_LINES --particle-native "
                           "--light-volume-native"))},
    # (phase PSK: the fight frozen at a tick (N42's --fight-freeze), without and with both switches, for image_diff)
    **{f"{m}-4p-fight-freeze{tick}{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"--test-fight 1 --test-fight-at-spawn --fight-freeze {tick} {args} "
                        "--playtest --playtest-gametype ctf"), warmup=11, lines=2)
       for m in MP_MAPS if m != "bloodgulch" for tick in (600, 900, 1200)
       for kind, args in (("", ""), ("-native", "--particle-native --light-volume-native"))},
    # (phase SGP: the 2-view fight frozen at a tick, for image_diff of a small object's glass, --small-glass-pass)
    **{f"{m}-2p-fight-freeze{tick}": dict(
        with_build_args(mp_scene(m, players=2), f"--test-fight 1 --test-fight-at-spawn --fight-freeze {tick} "
                        "--playtest --playtest-gametype ctf"), warmup=11, lines=2)
       for m in ("damnation", "carousel") for tick in (600, 900, 1200)},
    # (phase DCL, an internal note: the 4-view fight on Blood Gulch (its own ring) and Longest (N43's ring
    # at the first player's spawn) with a layer's decals drawn by one native pass (--decals-native): on; its check (each
    # cluster's decals both ways, the TA words digested and compared); a freeze at three ticks, without and with it, for
    # image_diff; the interleaved, pinned A/B (300-frame windows from 360: the null, it on twice, a closing null))
    **{f"{m}-4p-fight-decals-native{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"{ring}{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if "-ab" in kind else {}), warmup=5, lines=8)
       for m, ring in (("bloodgulch", "--test-fight 1 "), ("longest", "--test-fight 1 --test-fight-at-spawn "))
       for kind, args in (("", "--decals-native"), ("-check", "--decals-native-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 300 --ab-start 360 --ab-interleave 6 --decals-native-ab"))},
    # (phase DCL2: the pass staging the cut quads, --decals-native-clip: the fight with it on, its check (the pass's TA words
    # against the game's walk's, without a tag a call), and the interleaved, pinned A/B (the null, it on twice, a closing null))
    **{f"{m}-4p-fight-decals-clip{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"{ring}{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if "-ab" in kind else {}), warmup=5, lines=8)
       for m, ring in (("bloodgulch", "--test-fight 1 "), ("damnation", "--test-fight 1 --test-fight-at-spawn "),
                       ("carousel", "--test-fight 1 --test-fight-at-spawn "))
       for kind, args in (("", "--decals-native-clip"), ("-check", "--decals-native-check --decals-native-clip"),
                          ("-ab-il", "--data-align 0x4000 --ab 300 --ab-start 360 --ab-interleave 6 --decals-native-clip-ab"))},
    # (PROBE, phase DCL2: the decals by kind counted through the fight, HALO_DC_PROBE_DCL: the line "dcl:" every 300 frames)
    **{f"{m}-4p-fight-dcl": dict(
        with_build_args(mp_scene(m, players=4), f"{ring}--probe-define HALO_DC_PROBE_DCL --playtest --playtest-gametype ctf"),
        warmup=5, lines=24)
       for m, ring in (("bloodgulch", "--test-fight 1 "), ("longest", "--test-fight 1 --test-fight-at-spawn "),
                       ("carousel", "--test-fight 1 --test-fight-at-spawn "), ("damnation", "--test-fight 1 --test-fight-at-spawn "))},
    **{f"{m}-4p-fight-freeze{tick}-decals-native{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"{ring}--fight-freeze {tick} {args} --playtest --playtest-gametype ctf"),
        warmup=11, lines=2)
       for m, ring in (("bloodgulch", "--test-fight 1 "), ("longest", "--test-fight 1 --test-fight-at-spawn "))
       for tick in (600, 900, 1200) for kind, args in (("-off", ""), ("", "--decals-native"))},
    # (phase DBP, an internal note: Blood Gulch's fight at 2 and 4 views frozen at a tick, the
    # decals drawn and (-nodecals) not drawn (rasterizer_environment_decals 0: the game's own switch, the game unchanged),
    # for image_diff: the differing pixels are the decals'; -nofix: phase DBP's fix off, --no-decal-body-clear)
    **{f"bloodgulch-{v}p-fight-freeze{tick}-dbp{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=v), f"--test-fight 1 --test-fight-at 70,-120,0.15 --fight-freeze {tick} "
                        "--playtest --playtest-gametype ctf" + (" --no-decal-body-clear" if kind == "-nofix" else "")),
        **({"start": "rasterizer_environment_decals false\n"} if kind == "-nodecals" else {}),
        warmup=11, lines=2)
       for v in (2, 4) for tick in (300, 450, 600, 700, 712, 720, 868, 900, 1170, 1200, 1500)
       for kind in ("", "-nodecals", "-nofix")},
    # (PROBE: the hits on objects (their material and effect) and every decal an effect births, in the log)
    # (-nofix: phase DBP's fix off, --no-decal-body-clear. DBP's scenes at the fight's place before FL (D219), where the
    # console's report came from: --test-fight-at 70,-120,0.15)
    **{f"bloodgulch-{v}p-fight-dbp-log{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=v), "--test-fight 1 --test-fight-at 70,-120,0.15 --playtest "
                        "--playtest-gametype ctf --probe-define HALO_DC_PROBE_DBP" + (" --no-decal-body-clear" if kind else "")),
        warmup=5, lines=6)
       for v in (2, 4) for kind in ("", "-nofix")},
    # (PROBE, phase N127: the fight's effects line by class (dc_effects_census.c) every 60 frames, frames 300-1500, with
    # worst5, for the timing model's run of the whole fight)
    # (phase PSK: and with both PSK switches on, -native: the particle systems' and widgets' classes read off against on
    # over the same fight, where a frame's A/B cannot resolve them)
    **{f"{m}-4p-fight-census{kind}": dict(with_build_args(mp_scene(m, players=4), "--test-fight 1 --test-fight-at-spawn "
                                                          "--probe-define HALO_DC_PROBE_WORST_LINES --effects-census 60 "
                                                          f"{args}--playtest --playtest-gametype ctf"), warmup=5, lines=20)
       for m in MP_MAPS if m != "bloodgulch"
       for kind, args in (("", ""), ("-native", "--particle-native --light-volume-native "))},
    # (PROBE, phase N127: the fight traced from frame 60*W for the timing model, at a burst Flycast's worst5f named)
    **{f"{m}-4p-fight-worst5-w{w}": dict(with_build_args(mp_scene(m, players=4), "--test-fight 1 --test-fight-at-spawn "
                                                         "--probe-define HALO_DC_PROBE_WORST_LINES --playtest "
                                                         "--playtest-gametype ctf"), warmup=w, lines=1)
       for m in MP_MAPS if m != "bloodgulch" for w in range(5, 25)},
    # (PROBE, phase N130: the same at 2 views)
    **{f"{m}-2p-fight-worst5-w{w}": dict(with_build_args(mp_scene(m, players=2), "--test-fight 1 --test-fight-at-spawn "
                                                         "--probe-define HALO_DC_PROBE_WORST_LINES --playtest "
                                                         "--playtest-gametype ctf"), warmup=w, lines=1)
       for m in MP_MAPS if m != "bloodgulch" for w in range(5, 25)},
    # (PROBE, phase N127: the 4-view fight's console sample profile, from frame 360 for 50 s, as N96's Blood Gulch one)
    **{f"{m}-4p-fight-profile": dict(with_build_args(mp_scene(m, players=4), "--test-fight 1 --test-fight-at-spawn "
                                                     "--playtest --playtest-gametype ctf --sample-profile "
                                                     "--sample-profile-window 360,50"), warmup=5, lines=8)
       for m in MP_MAPS if m != "bloodgulch"},
    # (PROBE, phase N128: N127's worst5, census and burst scenes on Blood Gulch's own ring (disc 280's
    # bloodgulch-4p-fight: no --test-fight-at-spawn), and the 2-view fight and arena with worst5 on every map)
    **{f"bloodgulch-4p-{kind}-worst5{mid}": dict(with_build_args(mp_scene("bloodgulch", players=4), f"{args}--probe-define "
                                                                 "HALO_DC_PROBE_WORST_LINES --playtest --playtest-gametype ctf"),
                                                 warmup=warmup, lines=lines)
       for kind, args in (("fight", "--test-fight 1 "), ("arena", "--test-fight 2 "), ("ctf", ""))
       for mid, warmup, lines in (("", 5, 20), ("-mid", 8, 6))},
    "bloodgulch-4p-fight-census": dict(with_build_args(mp_scene("bloodgulch", players=4), "--test-fight 1 "
                                                       "--probe-define HALO_DC_PROBE_WORST_LINES --effects-census 60 "
                                                       "--playtest --playtest-gametype ctf"), warmup=5, lines=20),
    **{f"bloodgulch-4p-fight-worst5-w{w}": dict(with_build_args(mp_scene("bloodgulch", players=4), "--test-fight 1 "
                                                                "--probe-define HALO_DC_PROBE_WORST_LINES --playtest "
                                                                "--playtest-gametype ctf"), warmup=w, lines=1)
       for w in range(5, 25)},
    **{f"{m}-2p-{kind}-worst5": dict(with_build_args(mp_scene(m, players=2), f"--test-fight {k}"
                                                     + ("" if m == "bloodgulch" else " --test-fight-at-spawn")
                                                     + " --probe-define HALO_DC_PROBE_WORST_LINES --playtest "
                                                       "--playtest-gametype ctf"), warmup=5, lines=20)
       for m in MP_MAPS for kind, k in (("fight", 1), ("arena", 2))},
    # (PROBE, phase N130: the 2-view fight, arena and CTF spawn traced from frame 480 for the timing model, as N127's
    # 4-view -mid)
    **{f"{m}-2p-{kind}-worst5-mid": dict(with_build_args(mp_scene(m, players=2), f"{args}--probe-define "
                                                         "HALO_DC_PROBE_WORST_LINES --playtest --playtest-gametype ctf"),
                                         warmup=8, lines=6)
       for m in MP_MAPS
       for kind, args in (("fight", "--test-fight 1 " + ("" if m == "bloodgulch" else "--test-fight-at-spawn ")),
                          ("arena", "--test-fight 2 " + ("" if m == "bloodgulch" else "--test-fight-at-spawn ")),
                          ("ctf", ""))},
    # (PROBE, phase N131: the 4-view fight's SH-4 events by bench line on the console, build.py --stalls: six 180-frame
    # windows of two events each from frame 360, FL's spot and loadout as every fight)
    **{f"{m}-4p-fight-stalls": dict(with_build_args(mp_scene(m, players=4), "--test-fight 1 --playtest --playtest-gametype ctf "
                                                    "--ab 180 --ab-start 360 --vertex-audit --stalls"), until="ab: done")
       for m in ("bloodgulch", "carousel", "damnation")},
    # (PROBE, phase N131: N127's/N128's 4-view fight traced from frame 480 for the timing model, the world view's
    # tangent at 3-4 views times 0.85 (HALO_DC_PROBE_N131_FOV, main.c: a gameplay change, sized only))
    **{f"{m}-4p-fight-worst5-mid-fov": dict(with_build_args(mp_scene(m, players=4), "--test-fight 1 "
                                                            + ("" if m == "bloodgulch" else "--test-fight-at-spawn ")
                                                            + "--probe-define HALO_DC_PROBE_WORST_LINES "
                                                              "--probe-define HALO_DC_PROBE_N131_FOV --playtest "
                                                              "--playtest-gametype ctf"), warmup=8, lines=6)
       for m in ("bloodgulch", "carousel")},
    # (PROBE, phase N131: the same with N50's B on, the settling unit after a sound's data kept by its state
    # (--sound-settle-memo): the FL fight's bridge_write is 1.2 model ms a frame at 4 views, 1.1 of it settling units)
    **{f"{m}-4p-fight-worst5-mid-sm": dict(with_build_args(mp_scene(m, players=4), "--test-fight 1 "
                                                           + ("" if m == "bloodgulch" else "--test-fight-at-spawn ")
                                                           + "--probe-define HALO_DC_PROBE_WORST_LINES "
                                                             "--sound-settle-memo --playtest --playtest-gametype ctf"),
                                           warmup=8, lines=6)
       for m in ("bloodgulch", "carousel")},
    # (PROBE, phase N131: N50's B against the baseline on the console, interleaved in slices of 30 from frame 360,
    # FL's fight; read with N129's ab.py)
    **{f"{m}-4p-fight-settle-ab-il": dict(with_build_args(mp_scene(m, players=4), "--test-fight 1 --playtest "
                                                          "--playtest-gametype ctf --ab 360 --ab-start 360 "
                                                          "--ab-interleave 30 --sound-items-ab --probe-define "
                                                          "HALO_DC_PROBE_N131_SETTLE_AB"), until="ab: done")
       for m in ("bloodgulch", "damnation")},
    # (PROBE, phase N130: the 2-view fight at one tick a frame, N56's --test-fight-one-tick: with the 2-tick fight it
    # brackets a real game's 1.2 ticks a frame at the 40 ms target)
    **{f"{m}-2p-fight-onetick-worst5": dict(with_build_args(mp_scene(m, players=2), "--test-fight 1 --test-fight-one-tick "
                                                            + ("" if m == "bloodgulch" else "--test-fight-at-spawn ")
                                                            + "--probe-define HALO_DC_PROBE_WORST_LINES --playtest "
                                                              "--playtest-gametype ctf"), warmup=5, lines=20)
       for m in MP_MAPS},
    # (PROBE, phase N128: the transparent model parts' shaders by name, first person or not, in the 4-view fight and
    # arena, HALO_DC_PROBE_TP_NAMES)
    **{f"{m}-4p-{kind}-tp": dict(with_build_args(mp_scene(m, players=4), f"--test-fight {k}"
                                                 + ("" if m == "bloodgulch" else " --test-fight-at-spawn")
                                                 + " --probe-define HALO_DC_PROBE_TP_NAMES --playtest "
                                                   "--playtest-gametype ctf"), warmup=5, lines=8)
       for m in MP_MAPS for kind, k in (("fight", 1), ("arena", 2))},
    # (the maintainer, 2026-11-20: every map's fight at 2 views (N43's, two local players) and at 1 view (N56's solo fight:
    # the one player fires at the ground ahead on the fight's rhythm), for the per-map read at 1, 2 and 4 views)
    **{f"{m}-2p-fight": dict(with_build_args(mp_scene(m, players=2), "--test-fight 1"
                                             + ("" if m == "bloodgulch" else " --test-fight-at-spawn")
                                             + " --playtest --playtest-gametype ctf"), warmup=5, lines=8)
       for m in MP_MAPS},
    # (the maintainer, 2026-11-28, the user: "would be good to know where we stand [at 3 views] in case it catches a large
    # issue": every map's CTF spawn and fight at 3 views, a spot check, not part of the gates or the regular baselines;
    # the fight takes the 3-4 view spot, FL's rule)
    **{f"{m}-3p-{kind}": dict(with_build_args(mp_scene(m, players=3), args
                                              + ("" if kind == "ctf" or m == "bloodgulch" else " --test-fight-at-spawn")
                                              + " --playtest --playtest-gametype ctf"),
                              **({} if kind == "ctf" else dict(warmup=5, lines=8)))
       for m in MP_MAPS for kind, args in (("ctf", ""), ("fight", "--test-fight 1"))},
    **{f"{m}-fight": dict(with_build_args(mp_scene(m), "--test-fight 1 --test-fight-solo --test-fight-one-tick "
                                          "--test-fight-at-spawn --playtest --playtest-gametype ctf"), warmup=5, lines=8)
       for m in MP_MAPS if m != "bloodgulch"},
    # (the fight's heaviest stretch, frames 660-840, for the cache model's trace: --cache-model traces from the
    # warm-up's end)
    "bloodgulch-4p-fight-heavy": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                      "--test-fight 1 --playtest --playtest-gametype ctf"),
                                      warmup=11, lines=3),
    # (N96: the fight's representative stretch for the model's trace, frames 480 on (the 4-view fight's 60-frame lines
    # read 127-133 there, model and console alike); and the arena, the same walk and aim with nothing fired, traced at
    # the same frames: the control)
    "bloodgulch-4p-fight-mid": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                    "--test-fight 1 --playtest --playtest-gametype ctf"),
                                    warmup=8, lines=2),
    "bloodgulch-4p-fight-late": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                     "--test-fight 1 --playtest --playtest-gametype ctf"),
                                     warmup=12, lines=2),
    # (N96: CTF at 4 views for the model, its trace after the same warm-up as bloodgulch-4p-ctf's)
    "bloodgulch-4p-ctf-mid": dict(with_build_args(mp_scene("bloodgulch", players=4), "--playtest --playtest-gametype ctf"),
                                  warmup=5, lines=2),
    "bloodgulch-4p-arena-mid": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                    "--test-fight 2 --playtest --playtest-gametype ctf"),
                                    warmup=8, lines=2),
    # (the fight for three minutes of game, frames 360-3240: the bullet holes and the blood live 180 s, so their
    # count and cost grow until then. From about frame 1750 (tick 3500) nobody dies: the players have fired all
    # their ammo, and the fight stops)
    "bloodgulch-4p-fight-long": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                     "--test-fight 1 --playtest --playtest-gametype ctf"),
                                     warmup=5, lines=48),
    # (the long fight's quiet end, frames 1920-2160: about 500 decals on the ground, nothing fired: what the
    # decals alone cost; the cache model's trace from frame 1920)
    # (the fight's pictures at frame 720, when the casings alive are most: 27)
    "bloodgulch-4p-fight-720": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                    "--test-fight 1 --playtest --playtest-gametype ctf"),
                                    warmup=5, lines=7),
    # (phase N42: the fight with the game's time stopped, for the retained decals' pictures. The clock is two ticks a
    # frame: tick 3500 is frame 1750, with about 500 decals on the ground (the long fight's count at 118 s); tick
    # 1200, frame 600, about 140 with the fight at its height. build.py --fight-freeze stops the game's time at a
    # tick from the fight's driver, so that two runs, the switch off and on, show the same frame (start.txt's
    # delay counts calls, which differ between runs by a few frames))
    **{f"bloodgulch-4p-fight-freeze{name}": dict(with_build_args(
           mp_scene("bloodgulch", players=4), f"--test-fight 1 --playtest --playtest-gametype ctf --fight-freeze {tick}"),
           warmup=warm, lines=2)
       for name, tick, warm in (("", 3500, 33), ("-mid", 1200, 11),
                                # (phase DSP: the fight at 90 s and 180 s of game, for the despawn rules' pictures)
                                ("-90s", 2700, 25), ("-180s", 5400, 47))},
    # (phase DSP's D1 A/B, pinned: from frame 1200 (the decals at their steady count) 300-frame windows: a baseline,
    # the decals' life at a third, three windows regrowing what it retired, the closing baseline; -null: the same code
    # with the second window off, read window by window against it (-test and -null: names of one length, so the two
    # programs' code and data lie at the same addresses). The fight still fires past frame 3000 (the
    # infinite-ammunition cheat: the comment above on frame 1750 predates it))
    **{f"bloodgulch-4p-fight-d1-ab-{tag}": dict(with_build_args(
           mp_scene("bloodgulch", players=4), "--data-align 0x4000 --ab 300 --ab-start 1200 --decals-life-scale 0.33 "
           "--decals-life-scale-ab" + extra + " --test-fight 1 --playtest --playtest-gametype ctf"), until="ab: done")
       for tag, extra in (("test", ""), ("null", " --decals-life-scale-ab-null"))},
    # (phase N42's A/B scenes: the retained decals off, on, off. The fight's waits for hundreds of decals (from frame
    # 1800, tick 3600, 120 s of game, the players have fired their ammo and nobody dies: the scene holds still); CTF's
    # and the spawn's stand still anyway)
    "bloodgulch-4p-fight-decals-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                          "--test-fight 1 --playtest --playtest-gametype ctf --ab 120 "
                                                          "--ab-start 1800 --native-decals-ab"), until="ab: done"),
    # (the decals' life shared by the views, on the retained list: from frame 1800 the fight has about 500 decals;
    # the switch's window retires those older than 45 s, so its closing window repeats it and the freezes below
    # are the pictures)
    "bloodgulch-4p-fight-life-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                        "--test-fight 1 --playtest --playtest-gametype ctf --ab 120 "
                                                        "--ab-start 1800 --native-decals --decals-shared-life-ab"),
                                        until="ab: done"),
    **{f"bloodgulch{views}-{kind}decals-ab": dict(with_build_args(mp_scene("bloodgulch", players=players),
                                                                  f"{game}--ab 120 --native-decals-ab"),
                                                  until="ab: done")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4))
       for kind, game in (("ctf-", "--playtest --playtest-gametype ctf "), ("", ""))},
    # (phase N42's soak: the fight for 5,000 frames (5,280 with the warm-up), strict: the decals born, aged out at 180 s
    # and replaced, the vertex cache full, the retained lists made again)
    "bloodgulch-4p-fight-soak": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                     "--test-fight 1 --playtest --playtest-gametype ctf"),
                                     warmup=5, lines=83),
    "bloodgulch-4p-fight-late": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                     "--test-fight 1 --playtest --playtest-gametype ctf"),
                                     warmup=32, lines=4),
    # (phase N17's slot cache gate: seen triangles with the cache on equal the test counted, tools/occlusion_bound.py,
    # in the capture-the-flag game and at the spawn)
    **{f"bloodgulch{v}-{g}occl-check": dict(with_build_args(mp_scene("bloodgulch", players=pl),
                                                           "--vertex-audit --occlusion-check --occlusion-large" + opts),
                                           until="audit: done")
       for v, pl in (("", 1), ("-4p", 4)) for g, opts in (("", ""), ("ctf-", " --playtest --playtest-gametype ctf"),
                                                                                                     ("slayer-", " --playtest --playtest-gametype slayer"))},
    **{f"bloodgulch{v}-{g}cache-on": dict(with_build_args(mp_scene("bloodgulch", players=pl),
                                                          "--vertex-audit --occlusion-cache" + opts),
                                          until="audit: done")
       for v, pl in (("", 1), ("-4p", 4)) for g, opts in (("", ""), ("ctf-", " --playtest --playtest-gametype ctf"),
                                                                                                     ("slayer-", " --playtest --playtest-gametype slayer"))},
    "bloodgulch-4p-slayer-occl-on": dict(with_build_args(mp_scene("bloodgulch", players=4),
        "--vertex-audit --occlusion-large --no-occlusion-cache --playtest --playtest-gametype slayer"), until="audit: done"),
    "bloodgulch-4p-slayer-scale3-on": dict(with_build_args(mp_scene("bloodgulch", players=4),
        "--vertex-audit --occlusion-radius-scale 3.0 --playtest --playtest-gametype slayer"), until="audit: done"),
    "bloodgulch-4p-slayer-scale13-on": dict(with_build_args(mp_scene("bloodgulch", players=4),
        "--vertex-audit --occlusion-radius-scale 1.3 --playtest --playtest-gametype slayer"), until="audit: done"),
    "bloodgulch-4p-ctf-occlusion-blockers-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --occlusion-blockers-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-ctf-occlusion-blockers-ab": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--ab 120 --occlusion-blockers-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    "bloodgulch-4p-slayer-occlusion-blockers-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --occlusion-blockers-ab --playtest --playtest-gametype slayer"), until="ab: done"),
    "bloodgulch-4p-ctf-blockers-check": with_build_args(mp_scene("bloodgulch", players=4),
                        "--occlusion-blockers-check --occlusion-stats --playtest --playtest-gametype ctf"),
    "bloodgulch-4p-slayer-nfm-check": dict(with_build_args(mp_scene("bloodgulch", players=4),
        "--vertex-audit --occlusion-check --occlusion-large --no-floor-models --playtest --playtest-gametype slayer"),
        until="audit: done"),
    "bloodgulch-4p-slayer-nfm-on": dict(with_build_args(mp_scene("bloodgulch", players=4),
        "--vertex-audit --no-floor-models --playtest --playtest-gametype slayer"), until="audit: done"),
    "bloodgulch-4p-slayer-blockers-check": with_build_args(mp_scene("bloodgulch", players=4),
                        "--occlusion-blockers-check --occlusion-stats --playtest --playtest-gametype slayer"),
    "bloodgulch-ctf-blockers-check": with_build_args(mp_scene("bloodgulch"),
                        "--occlusion-blockers-check --occlusion-stats --playtest --playtest-gametype ctf"),
    # (the cache counted without culling: the same drawing load as -occl-check, the cache's filter)
    "bloodgulch-4p-slayer-cache-check": dict(with_build_args(mp_scene("bloodgulch", players=4),
        "--vertex-audit --occlusion-check --occlusion-large --occlusion-cache --playtest --playtest-gametype slayer"),
        until="audit: done"),
    "bloodgulch-4p-slayer-occlusion-cache-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --occlusion-cache-ab --playtest --playtest-gametype slayer"), until="ab: done"),
    # (phase N17's slot cache, an internal note: the capture-the-flag game's A/B windows)
    "bloodgulch-4p-ctf-occlusion-cache-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --occlusion-cache-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    # (phase N39, an internal note: resting objects not updated, then with the dark lights and
    # the units' illumination; the capture-the-flag game's A/B windows, a 6-7 ms effect)
    "bloodgulch-4p-ctf-resting-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--ab 120 --resting-ab --playtest --playtest-gametype ctf"), until="ab: done"),
    # (and the same windows at the spawn (no game), walking, at 4, 2 and 1 views, for the cache model: it reads
    # no noise, so 60 frames a window)
    **{name: dict(with_build_args(mp_scene("bloodgulch", players=players), f"--ab 60 --resting-ab{extra}"),
                  until="ab: done")
       for name, players, extra in (
           ("bloodgulch-4p-resting-ab", 4, ""),
           ("bloodgulch-4p-walk-resting-ab", 4, " --test-walk"),
           ("bloodgulch-4p-ctf-walk-resting-ab", 4, " --test-walk --playtest --playtest-gametype ctf"),
           ("bloodgulch-2p-resting-ab", 2, ""),
           ("bloodgulch-resting-ab", 1, ""),
           ("bloodgulch-ctf-resting-ab", 1, " --playtest --playtest-gametype ctf"))},
    # (N17's sky count, bench.py mp --map NAME --build-args=--sky-count; bloodgulch's CTF game below)
    "bloodgulch-4p-ctf-sky-count": with_build_args(mp_scene("bloodgulch", players=4),
                                                   "--sky-count --playtest --playtest-gametype ctf"),
    "bloodgulch-ctf-sky-count": with_build_args(mp_scene("bloodgulch"), "--sky-count --playtest --playtest-gametype ctf"),
    # (the hidden sky's picture check: the game's time stopped after 90 ticks (game_speed 0), so that two runs show the
    # same frame whatever their speed: the HUD's and the shaders' phases, the weapon's bob, are what move otherwise)
    **{f"{m}-{v}-freeze": dict(mp_scene(m, players=pl), start="delay 90\ngame_speed 0\n")
       for m in MP_MAPS for v, pl in (("4p", 4), ("1p", 1))},
    # (phase N39: the capture-the-flag game stopped at tick 300, when the floor's items have rested: the switches'
    # pictures, off against on)
    "bloodgulch-4p-ctf-freeze": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                     "--playtest --playtest-gametype ctf"),
                                     start="delay 300\ngame_speed 0\n"),
    "bloodgulch-ctf-freeze": dict(with_build_args(mp_scene("bloodgulch"), "--playtest --playtest-gametype ctf"),
                                  start="delay 300\ngame_speed 0\n"),
    # (phase N67's W: the frozen frames at 2 views too, and with --present-hide (and its check's counts) at 2 and 4,
    # against them)
    "bloodgulch-2p-ctf-freeze": dict(with_build_args(mp_scene("bloodgulch", players=2),
                                                     "--playtest --playtest-gametype ctf"),
                                     start="delay 300\ngame_speed 0\n"),
    **{f"bloodgulch-{views}-ctf-freeze-present-hide": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        "--present-hide --present-hide-check --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n")
       for views, players in (("2p", 2), ("4p", 4))},
    # (phase N61's F1: the same frozen frames with the first person's facing test, against those above)
    **{f"bloodgulch{views}-ctf-freeze-fp-facing": dict(
        with_build_args(mp_scene("bloodgulch", players=players), "--fp-facing --playtest --playtest-gametype ctf"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-fp-facing", start="delay 300\ngame_speed 0\n")
       for views, players in (("", 1), ("-4p", 4))},
    # (phase FP1, the first person's dark meshlets: the maps converted with --trim-fp-dark; "" is --fp-dark (the
    # meshlets the converter proves draw nothing left out), -check draws every marked meshlet anyway and tells of one
    # that draws something, -null is the same maps with the switch off (--no-fp-dark: the tables unread: the A/B's
    # other side; the switch and the trim argument are the defaults since 2026-11-12).
    # The frozen CTF frames and the fight's frozen mid-fight frame are for image_diff, -null against "")
    **{f"bloodgulch{views}{game}-fp-dark{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        f"{args}{' --playtest --playtest-gametype ctf' if game else ''}"),
        trim_args=mp_scene("bloodgulch")["trim_args"])
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for game in ("", "-ctf")
       for kind, args in (("", "--fp-dark"), ("-check", "--fp-dark-check"), ("-null", "--no-fp-dark"))},
    **{f"{m}{views}-fp-dark{kind}": dict(
        with_build_args(mp_scene(m, players=players), args), trim_args=mp_scene(m)["trim_args"])
       for m in ("damnation", "sidewinder") for views, players in (("", 1), ("-4p", 4))
       for kind, args in (("", "--fp-dark"), ("-null", "--no-fp-dark"))},
    **{f"bloodgulch{views}-ctf-freeze-fp-dark{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=players), f"{args} --playtest --playtest-gametype ctf"),
        trim_args=mp_scene("bloodgulch")["trim_args"], start="delay 300\ngame_speed 0\n")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for kind, args in (("", "--fp-dark"), ("-null", "--no-fp-dark"))},
    **{f"bloodgulch-4p-fight{freeze}-fp-dark{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        f"{args} --test-fight 1 --playtest --playtest-gametype ctf{extra}"),
        trim_args=mp_scene("bloodgulch")["trim_args"], **options)
       for freeze, extra, options in (("", "", {}), ("-freeze-mid", " --fight-freeze 1200", {"warmup": 11, "lines": 2}))
       for kind, args in (("", "--fp-dark"), ("-check", "--fp-dark-check"), ("-null", "--no-fp-dark"))},
    # (phase N61, the baked first person: the same frozen frames, against those above)
    **{f"bloodgulch{views}-ctf-freeze-fp-baked": dict(
        with_build_args(mp_scene("bloodgulch", players=players), "--fp-baked --playtest --playtest-gametype ctf"),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " --trim-fp-baked on", start="delay 300\ngame_speed 0\n")
       for views, players in (("", 1), ("-4p", 4))},
    # (phase N67's TF, the first person's screen from its records: the same frozen frames, against those above; and
    # the roof's, frozen, off and on)
    **{f"bloodgulch{views}-ctf-freeze-fp-screen": dict(
        with_build_args(mp_scene("bloodgulch", players=players), "--fp-screen --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n")
       for views, players in (("", 1), ("-4p", 4))},
    # (fp-screen-meters.md part 2, the first person's stencil passes drawn once: the same frozen frames, the switch and
    # the picture page's two others, the first pass depth-tested and the second left out, and the second left out)
    **{f"bloodgulch{views}-ctf-freeze-fp-stencil{name}": dict(
        with_build_args(mp_scene("bloodgulch", players=players), f"--fp-stencil{variant} --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n")
       for views, players in (("", 1), ("-4p", 4))
       for name, variant in (("", ""), ("-depth", " --fp-stencil-variant 1"), ("-no-second", " --fp-stencil-variant 2"))},
    **{f"bloodgulch-ctf-sightline-roof-freeze{switch}": dict(
        with_build_args(mp_scene("bloodgulch"), f"{args}--playtest --playtest-gametype ctf "
                                                "--test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"),
        start="delay 300\ngame_speed 0\n")
       for switch, args in (("", ""), ("-fp-screen", "--fp-screen "))},
    # (phase FPS: the assault rifle's counter and compass at every digit and octant, today's transparent screens or the
    # opaque part (the shipping trim's maps; the game's --fp-screens-opaque on by default, --no-fp-screens-opaque for today's): the
    # game's time stopped, each phase's screenshot NAME-pP.png (build.py --fp-screens-test))
    **{f"fps-bloodgulch-{pl}p-screens": dict(
        with_build_args(mp_scene("bloodgulch", players=pl), "--fp-screens-test --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n", gallery=[f"p{k}" for k in range((12 + pl - 1) // pl)])
       for pl in (1, 2, 4)},
    # (the first-person weapon gallery: one scene a weapon, its states' screenshots, bench.py gallery-WEAPON; the plans
    # are build.py --test-gallery's NAME:TRIGGER:ZOOM:TICKS)
    **{f"gallery-{weapon}": dict(
        with_build_args(mp_scene("bloodgulch"), f"--test-weapon {tag} --test-gallery {plan} --playtest "
                                                f"--playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n", gallery=[state.split(":")[0] for state in plan.split(",")])
       for weapon, tag, plan in GALLERY_WEAPONS},
    # (phase FPR: the assault rifle idle, firing and at the reload's two frames, the magazine farthest out (43 of the
    # reload's 87 ticks) and the bolt farthest back (50): ZOOM 2 pulses the reload button; at 1, 2 and 4 views, the
    # first player's view holding it; the redesign is on by default, TRIM_ARGS_EXTRA="--no-trim-fp-redesign" for
    # today's)
    **{f"gallery-assault-rifle-reload{suffix}": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        "--test-weapon weapons/assault_rifle --test-gallery "
                        "idle:0:0:20,firing:1:0:10,reload-magazine:0:2:43,reload-bolt:0:0:7 --playtest "
                        "--playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n", gallery=["idle", "firing", "reload-magazine", "reload-bolt"])
       for suffix, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    # (phase MB, an internal note: the assault rifle's counter at the default hold and as the idle
    # animation moves it: a state each 15 ticks from tick 3, at 1, 2 and 4 views; the switch is build.py's
    # --fp-mip-bias, passed with --build-args)
    **{f"gallery-ar-hold{suffix}": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        "--test-weapon weapons/assault_rifle --test-gallery "
                        + ",".join(["h003:0:0:3"] + [f"h{3 + 15 * step:03d}:0:0:{15 * (step - previous)}"
                                                      for previous, step in zip((0,) + steps, steps)])
                        + " --playtest --playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n",
        gallery=["h003"] + [f"h{3 + 15 * step:03d}" for step in steps])
       for suffix, players, steps in (("", 1, tuple(range(1, 9))), ("-2p", 2, (3, 6)), ("-4p", 4, (3, 6)))},
    # (phase MB: the same rifle held for 20 s, a state each 60 ticks: whether the idle animation ever brings the counter nearer)
    "gallery-ar-long": dict(
        with_build_args(mp_scene("bloodgulch"),
                        "--test-weapon weapons/assault_rifle --test-gallery "
                        + ",".join(["l003:0:0:3"] + [f"l{3 + 60 * step:03d}:0:0:60" for step in range(1, 11)])
                        + " --playtest --playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n",
        gallery=["l003"] + [f"l{3 + 60 * step:03d}" for step in range(1, 11)]),
    # (phase FPR4: the needler idle, firing and in the middle of its reload (36 of reload-full's 72 ticks), at 1 and 2
    # views, the first player's view holding it; the glass needles' coarse mesh with
    # TRIM_ARGS_EXTRA="--trim-fp-coarse-see-through")
    **{f"gallery-needler-reload{suffix}": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        "--test-weapon weapons/needler --test-gallery idle:0:0:20,firing:1:0:10,reload:0:2:36 "
                        "--playtest --playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n", gallery=["idle", "firing", "reload"])
       for suffix, players in (("", 1), ("-2p", 2))},
    # (the plasma weapons at 4 views: the first player holds the weapon, the other three views are the spawn's)
    **{f"gallery-{weapon}-4p": dict(
        with_build_args(mp_scene("bloodgulch", players=4), f"--test-weapon {tag} --test-gallery {plan} --playtest "
                                                          f"--playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n", gallery=[state.split(":")[0] for state in plan.split(",")])
       for weapon, tag, plan in GALLERY_WEAPONS if weapon.startswith("plasma") or weapon in MB_4P_WEAPONS},
    # (the plasma weapons at 2 and 3 views (the plasma pistol's charge glow, the rifle's heat flares): the first player
    # holds the weapon; the maintainer's question of 2026-11-20, which cut took the glow at 2-4 views)
    **{f"gallery-{weapon}-{players}p": dict(
        with_build_args(mp_scene("bloodgulch", players=players), f"--test-weapon {tag} --test-gallery {plan} "
                        "--playtest --playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n", gallery=[state.split(":")[0] for state in plan.split(",")])
       for weapon, tag, plan in GALLERY_WEAPONS if weapon.startswith("plasma") for players in (2, 3)},
    # (the held weapons' flares' A/B, build.py --held-weapon-flares-ab: the first of 4 views holds the plasma pistol
    # charged, its trigger held for the whole program (the gallery's second phase, 30000 ticks), the windows from
    # frame 720, once it has charged; interleaved: E, its lights alone, C; 360 frames a window)
    "gallery-plasma-pistol-4p-held-ab-il": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        "--test-weapon plasma_pistol --test-gallery idle:0:0:20,held:1:0:30000 --playtest "
                        "--playtest-gametype ctf --ab 360 --ab-interleave 6 --ab-start 720 --held-weapon-flares-ab"),
        start="delay 30\ncheat_all_weapons\n", warmup=3, until="ab: done"),
    # (the held weapons' glows at a spawn where all four players hold plasma pistols (Chill Out's CTF start weapons):
    # windows no glows (the baseline), E, E with --flares-lean, C, C with --flares-lean; interleaved)
    "chillout-4p-ctf-glow-ab-il": dict(
        with_build_args(mp_scene("chillout", players=4), "--playtest --playtest-gametype ctf --ab 300 --ab-interleave 6 "
                        "--ab-start 360 --held-weapon-flares-ab"), warmup=3, until="ab: done"),
    # (the glows with every player holding a plasma pistol, Carousel 4 views (the 283 playtest's report, 2026-11-23:
    # about 2 fps lost with plasma pistols at the same place); --held-weapon-flares-ab's windows (since 2026-11-23 E the
    # baseline, M, none); interleaved)
    "carousel-4p-ctf-pistols-glow-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--playtest --playtest-gametype ctf --test-weapon-every "
                        "plasma_pistol --ab 300 --ab-interleave 6 --ab-start 360 --held-weapon-flares-ab"),
        warmup=3, until="ab: done"),
    # (the held weapon's own cost, Carousel 4 views (the 283 playtest: about 2 fps lost with plasma pistols): every
    # player holding one weapon, glows off; programs run one after another at the pinned spawn, the assault rifle's
    # twice for the drift; "-e" the plasma pistol with the glows (D194) on)
    **{f"carousel-4p-ctf-weapon-{tag}": dict(
        with_build_args(mp_scene("carousel", players=4), "--playtest --playtest-gametype ctf --test-weapon-every "
                        f"{weapon}{extra}"), warmup=3)
       for tag, weapon, extra in (("ar", "assault_rifle", " --no-held-weapon-flares"),
                                  ("pistol", "plasma_pistol", " --no-held-weapon-flares"),
                                  ("needler", "needler", " --no-held-weapon-flares"),
                                  ("pistol-e", "plasma_pistol", ""))},
    # (M against E, Carousel 4 views, every player holding a plasma pistol, interleaved: the CTF spawn (no player sees
    # another) and N43's arena (the ring at the first player's spawn, walking and aiming at each other, nothing fired: the
    # glows seen in other views); windows E (the baseline), M, none)
    "carousel-4p-arena-pistols-glow-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--test-fight 2 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf --test-weapon-every plasma_pistol --ab 300 --ab-interleave 6 "
                        "--ab-start 600 --held-weapon-flares-ab"),
        warmup=3, until="ab: done"),
    # (the held needler's needles, --needles-ab: Carousel 4 views, every player holding a needler (its needles 12.7
    # console ms at 4 views, ldb3); windows (a) --fp-glass-one-pass, (b) --fp-see-through-flat; interleaved)
    "carousel-4p-ctf-needlers-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--playtest --playtest-gametype ctf --test-weapon-every "
                        "needler --ab 300 --ab-interleave 6 --ab-start 360 --needles-ab"),
        warmup=3, until="ab: done"),
    # (the meter step, --meter-vertex-lean-ab: Carousel 4 views, every player holding a plasma pistol (its charge-ring
    # gauge, a meter on the first person's model, 0.84 console ms at 4 views: ldb3), interleaved)
    "carousel-4p-ctf-pistols-meter-ab-il": dict(
        with_build_args(mp_scene("carousel", players=4), "--playtest --playtest-gametype ctf --test-weapon-every "
                        "plasma_pistol --ab 300 --ab-interleave 6 --ab-start 360 --meter-vertex-lean-ab"),
        warmup=3, until="ab: done"),
    # (the held weapons' glows seen from other views: N43's arena (the ring at the first player's spawn, everyone walking
    # and aiming at each other, nothing fired) with every player holding a plasma pistol, the game's time stopped at tick
    # 250, just placed on the ring facing its centre (the opposite player 6 units off, inside the prongs' 6.5): E's and
    # M's pictures compared)
    "carousel-4p-arena-pistols-freeze": dict(
        with_build_args(mp_scene("carousel", players=4), "--test-fight 2 --test-fight-at-spawn --playtest "
                        "--playtest-gametype ctf --test-weapon-every plasma_pistol --fight-freeze 250"),
        warmup=5, lines=4),
    # (phase FPR7's gauge: the plasma pistol in motion at 1, 2 and 4 views, the views turning (--test-turn) while it
    # is held, fired a tick at a time, charged and released: the gauge must stay put on the gun in every frame)
    **{f"gallery-plasma-pistol-motion{suffix}": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        f"--test-weapon plasma_pistol --test-turn --test-gallery {GALLERY_MOTION_PLAN} --playtest "
                        "--playtest-gametype ctf"),
        start="delay 30\ncheat_all_weapons\n", gallery=[state.split(":")[0] for state in GALLERY_MOTION_PLAN.split(",")])
       for suffix, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    # (the slayer game with its time stopped: N17's 13 triangles, cull build against no-occlusion build)
    "bloodgulch-4p-slayer-freeze": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                        "--playtest --playtest-gametype slayer"),
                                        start="delay 90\ngame_speed 0\n"),
    # (the hidden sky, an internal note: Boarding Action's and Damnation's A/B discs)
    "boardingaction-4p-hidden-sky-ab": dict(with_build_args(mp_scene("boardingaction", players=4),
                                                            "--ab 120 --hidden-sky-ab"), until="ab: done"),
    "damnation-4p-hidden-sky-ab": dict(with_build_args(mp_scene("damnation", players=4),
                                                       "--ab 120 --hidden-sky-ab"), until="ab: done"),
    # (phase N31, an internal note: the spawn bench with a game variant running,
    # --playtest: the map started as the game starts it, slayer or capture the flag (the flags and bases), the
    # players held still as in the spawn bench (--no-input). At 1 view the playtest's target stands beside the
    # player; with 4 local players the machine's list is full and there is none (6e7f716). The same windows)
    **{f"bloodgulch{views}-{kind}": with_build_args(mp_scene("bloodgulch", players=players),
                                                    f"--playtest --playtest-gametype {kind}")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for kind in ("ctf", "slayer")},
    # (phase N108: the same CTF scenes, every local player holding a needler from frame 90, the current weapon
    # dropped and deleted; the measured window (frames 300-660) holds it. N108 found the needler's first-person
    # crystals take stage 1's per-vertex C path: Flycast 9.9 ms a frame at 1 view, 9.8 a view at 2, 2.7 a view at 4)
    **{f"bloodgulch{views}-ctf-needler": with_build_args(mp_scene("bloodgulch", players=players),
                                                         "--playtest --playtest-gametype ctf --test-weapon-every needler")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    # (phase V: the needler scenes' view-shape check (every fused vertex against stage 1's C, bit for bit) and their
    # pinned A/B, one binary by turns: a baseline, the view and glass shapes by the fused body, the closing baseline;
    # Damnation's CTF spawn the same)
    **{f"bloodgulch{views}-ctf-needler-fused-view-check": with_build_args(
        mp_scene("bloodgulch", players=players), "--playtest --playtest-gametype ctf --test-weapon-every needler "
        "--transparent-fused-view --transparent-fused-check")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    **{f"bloodgulch{views}-ctf-needler-fused-view-ab": dict(with_build_args(
        mp_scene("bloodgulch", players=players), "--data-align 0x4000 --ab 300 --transparent-fused-view-ab "
        "--playtest --playtest-gametype ctf --test-weapon-every needler"), until="ab: done")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    # (phase V: the needler's freeze, off and on, for image_diff. At 1 view the frame is held at 33.3 and both builds
    # stop on the same tick: 0 pixels. At 4 views start.txt's delay counts calls, so builds of different speed stop at
    # different game times and the crystals' animated surfaces differ; two runs of one build match)
    **{f"bloodgulch{views}-ctf-needler-freeze{tag}": dict(with_build_args(
        mp_scene("bloodgulch", players=players), "--playtest --playtest-gametype ctf --test-weapon-every needler" + extra),
        start="delay 1800\ngame_speed 0\n")
       for views, players in (("", 1), ("-4p", 4))
       for tag, extra in (("", " --no-transparent-fused-view"), ("-fused-view", " --transparent-fused-view"))},
    # (phase HR: the shotgun's reticle, every local player holding a shotgun from frame 90; frozen at tick ~1800 so the
    # screenshot shows the HUD's ring whole or broken)
    "bloodgulch-ctf-shotgun-freeze": dict(with_build_args(
        mp_scene("bloodgulch"), "--playtest --playtest-gametype ctf --test-weapon-every shotgun"),
        start="delay 1800\ngame_speed 0\n"),
    # (phase V on N109's census: the plasma rifle's fire (its first-person heat gauge, phase 18, frames 3540-3720) and
    # the needler's (phase 20, 3900-4080), each an A/B interleaved every 6 frames in the phase's warm last 120 frames:
    # window 0 the null pair, window 1 the baseline against the fused view body; and the check through both)
    **{f"bloodgulch{views}-ctf-census-{name}-fused-view-ab": dict(with_build_args(
        mp_scene("bloodgulch", players=players), f"--data-align 0x4000 --ab 60 --ab-start {start} --ab-interleave 6 "
        "--transparent-fused-view-ab --playtest --playtest-gametype ctf --test-census"), until="ab: done")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for name, start in (("prifle", 3600), ("needler", 3960))},
    **{f"bloodgulch{views}-ctf-census-fused-view-check": dict(with_build_args(
        mp_scene("bloodgulch", players=players), "--playtest --playtest-gametype ctf --test-census "
        "--transparent-fused-view --transparent-fused-check"), warmup=0, lines=68)
       for views, players in (("", 1), ("-4p", 4))},
    "damnation-4p-ctf-fused-view-check": with_build_args(
        mp_scene("damnation", players=4), "--playtest --playtest-gametype ctf --transparent-fused-view "
        "--transparent-fused-check"),
    "damnation-4p-ctf-fused-view-ab": dict(with_build_args(
        mp_scene("damnation", players=4), "--data-align 0x4000 --ab 300 --transparent-fused-view-ab "
        "--playtest --playtest-gametype ctf"), until="ab: done"),
    # (phase N109, the worst cases: the CTF scenes, every local player through the census's 50 phases of 180 frames
    # from frame 300 (dc_game_test.c, --test-census): each weapon held, fired and zoomed, the grenades, the powerups,
    # the flashlight, a hit, a teleport's jump, a ring of players in each other's views, Blood Gulch's vehicles,
    # the ball and the flag. Read by phase, not by the summary:
    # tools in an internal note. Damnation's: no vehicles, the field phases stand where they are)
    **{f"{map_name}{views}-ctf-census": dict(with_build_args(mp_scene(map_name, players=players),
                                                             "--playtest --playtest-gametype ctf --test-census"),
                                             warmup=0, lines=156)
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    # (phase DUDP: the census's combat phases only, its reference first and last: the assault rifle held, frag and
    # plasma grenades, rockets and the needler fired, 180 frames each from frame 300, read by phase as the census is)
    **{f"{map_name}{views}-ctf-combat": dict(with_build_args(
        mp_scene(map_name, players=players), "--playtest --playtest-gametype ctf --test-census "
        "--test-census-only base2,frag,plasma-grenade,rocket-fire,needler-fire,base2"), warmup=0, lines=24)
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    # (phase DUDP's DU: the combat census with the unlit runs on, and their check; their A/Bs, interleaved every 6
    # frames from frame 300 (the census's first phase), on a census of needler fire and of frag grenades, pinned)
    **{f"{map_name}{views}-ctf-combat{tag}": dict(with_build_args(
        mp_scene(map_name, players=players), "--playtest --playtest-gametype ctf --test-census "
        "--test-census-only base2,frag,plasma-grenade,rocket-fire,needler-fire,base2" + extra), warmup=0, lines=24)
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-2p", 2), ("-4p", 4))
       for tag, extra in (("-unlit-runs", " --unlit-runs"), ("-unlit-runs-check", " --unlit-runs-check"))},
    **{f"{map_name}{views}-ctf-{phase}-unlit-runs-ab": dict(with_build_args(
        mp_scene(map_name, players=players), "--data-align 0x4000 --ab 360 --ab-start 300 --ab-interleave 6 "
        f"--unlit-runs-ab --playtest --playtest-gametype ctf --test-census --test-census-only {phase},{phase},{phase},"
        f"{phase},{phase}"), until="ab: done")
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-4p", 4))
       for phase in ("needler-fire", "frag")},
    # (phase DUDP's contrail strip: the same, and its A/B on needler fire)
    **{f"{map_name}{views}-ctf-combat{tag}": dict(with_build_args(
        mp_scene(map_name, players=players), "--playtest --playtest-gametype ctf --test-census "
        "--test-census-only base2,frag,plasma-grenade,rocket-fire,needler-fire,base2" + extra), warmup=0, lines=24)
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-2p", 2), ("-4p", 4))
       for tag, extra in (("-contrail-strip", " --contrail-strip"), ("-contrail-strip-check", " --contrail-strip-check"))},
    **{f"{map_name}{views}-ctf-needler-fire-contrail-strip-ab": dict(with_build_args(
        mp_scene(map_name, players=players), "--data-align 0x4000 --ab 360 --ab-start 300 --ab-interleave 6 "
        "--contrail-strip-ab --playtest --playtest-gametype ctf --test-census --test-census-only "
        "needler-fire,needler-fire,needler-fire,needler-fire,needler-fire"), until="ab: done")
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-4p", 4))},
    # (phase DUDP's DP: the same with the particle runs (additive; all states), all three parts together; its
    # pictures, a frag grenade's and a rocket's explosions frozen and shown off, additive runs, all runs; its A/B)
    **{f"{map_name}{views}-ctf-combat{tag}": dict(with_build_args(
        mp_scene(map_name, players=players), "--playtest --playtest-gametype ctf --test-census "
        "--test-census-only base2,frag,plasma-grenade,rocket-fire,needler-fire,base2" + extra), warmup=0, lines=24)
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-2p", 2), ("-4p", 4))
       for tag, extra in (("-particle-runs", " --particle-runs"),
                          ("-particle-runs-alpha", " --particle-runs --particle-runs-alpha"),
                          ("-dudp", " --particle-runs --unlit-runs --contrail-strip"))},
    **{f"{map_name}{views}-ctf-{phase}-particle-runs-pictures": dict(with_build_args(
        mp_scene(map_name, players=players), f"--playtest --playtest-gametype ctf --test-census --test-census-only "
        f"{phase},{phase} --particle-runs-pictures {at}"), gallery=["runs-off", "runs-additive", "runs-all"])
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-4p", 4))
       for phase, at in (("frag", 160), ("rocket-fire", 120))},
    **{f"{map_name}{views}-ctf-frag-particle-runs{tag}-ab": dict(with_build_args(
        mp_scene(map_name, players=players), "--data-align 0x4000 --ab 360 --ab-start 300 --ab-interleave 6 "
        "--particle-runs-ab --playtest --playtest-gametype ctf --test-census --test-census-only frag,frag,frag,frag,frag"
        + extra), until="ab: done")
       for map_name in ("bloodgulch", "damnation") for views, players in (("", 1), ("-4p", 4))
       for tag, extra in (("", ""), ("-alpha", " --particle-runs-alpha"))},
    # (phase MG: the census to its phase 18, the plasma rifle held and fired, frames 3540-3720: its bench lines are
    # 0-62 (the meter's bake cache: -mg-check compares every kept or patched bake with a fresh one, -mg-ab-il is the
    # interleaved A/B: window 0, the null test, is phase 17, window 1 is phase 18 (frames 3540-3720); 1 view and the 4-view CTF game)
    **{f"bloodgulch{views}-ctf-census-p18{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=players),
                        f"--playtest --playtest-gametype ctf --test-census{extra}"), **options)
       for views, players in (("", 1), ("-4p", 4))
       for kind, extra, options in (
           ("", "", dict(warmup=0, lines=63)),
           ("-mg-check", " --meter-bake-cache --meter-bake-cache-check", dict(warmup=0, lines=63)),
           ("-mg", " --meter-bake-cache", dict(warmup=0, lines=63)),
           ("-mg-ab-il", " --ab 180 --ab-start 3360 --ab-interleave 6 --meter-bake-cache-ab",
            dict(until="ab: done")))},
    # (the other game variants, the same scene: bloodgulch[-2p|-4p]-oddball|king|race at the three view counts, the
    # remaining variants -4p only; phase N31's follow-on, every mode's cost beside slayer's and capture the flag's)
    **{f"bloodgulch{views}-{kind}": with_build_args(mp_scene("bloodgulch", players=players),
                                                    f"--playtest --playtest-gametype {kind}")
       for views, players in (("", 1), ("-2p", 2), ("-4p", 4)) for kind in ("oddball", "king", "race")},
    # (phase N102, the per-map audit: every map's 4-view spawn in each game type the first target counts (capture the
    # flag, slayer, king, oddball) and race for the record; the ranking is read on -4p-ctf. Blood Gulch's are above)
    **{f"{m}-4p-{kind}": with_build_args(mp_scene(m, players=4), f"--playtest --playtest-gametype {kind}")
       for m in MP_MAPS if m != "bloodgulch" for kind in ("ctf", "slayer", "king", "oddball", "race")},
    # (phase FS, 2026-11-14: the light fixtures folded into the structure, the converter's --trim-fold-fixtures (off):
    # the fixture maps' CTF spawn at 1, 2 and 4 views, each read against the same scene without it; and their freezes
    # for the pictures, both ways)
    **{f"{m}{v}-ctf-fold": dict(
        with_build_args(mp_scene(m, players=n), "--playtest --playtest-gametype ctf"),
        trim_args=mp_scene(m)["trim_args"] + " --trim-fold-fixtures")
       for m in ("carousel", "damnation", "ratrace") for v, n in (("", 1), ("-2p", 2), ("-4p", 4))},
    **{f"{m}{v}-ctf{w}": dict(
        with_build_args(mp_scene(m, players=n), "--playtest --playtest-gametype ctf"),
        trim_args=mp_scene(m)["trim_args"] + extra)
       for m in ("carousel", "damnation", "ratrace") for v, n in (("", 1),)
       for w, extra in (("", ""),)},
    **{f"{m}{v}-ctf-freeze{w}": dict(
        with_build_args(mp_scene(m, players=n), "--playtest --playtest-gametype ctf"),
        trim_args=mp_scene(m)["trim_args"] + extra, start="delay 300\ngame_speed 0\n")
       for m in ("carousel", "damnation", "ratrace") for v, n in (("", 1), ("-2p", 2), ("-4p", 4))
       for w, extra in (("", ""), ("-fold", " --trim-fold-fixtures"))},
    # (phase CAR, 2026-11-13: every map's 2-view CTF spawn, read beside bloodgulch-2p-ctf; the user's playtest found
    # Carousel sluggish at 2 views)
    **{f"{m}-2p-ctf": with_build_args(mp_scene(m, players=2), "--playtest --playtest-gametype ctf")
       for m in MP_MAPS if m != "bloodgulch"},
    # (the maintainer, 2026-11-19: every map's 1-view CTF spawn, for the per-map baseline at 1, 2 and 4 views)
    **{f"{m}-ctf": with_build_args(mp_scene(m, players=1), "--playtest --playtest-gametype ctf")
       for m in MP_MAPS if m not in ("bloodgulch", "carousel", "damnation", "ratrace")},
    # (PROBE, phase FL: the fight's spot on each map by one rule, dc_game_test.c's HALO_DC_PROBE_FIGHT_SPOT: MAP-fight-spot
# judges every walkable floor of the census's grid (map_census.py points MAP --grid N --out build/tour/MAP.h first) and
# prints the best five, "spot:" lines; -two the 1- and 2-view fights' two opposite slots, -rect the four slots on a hall's
# 6 x 3 rectangle, -wide the whole floor (no scenario point near); dreamcast/bench/fight_spots.json holds the results)
**{f"{m}-fight-spot{kind}": dict(
    with_build_args(mp_scene(m, players=1),
                    f"--playtest --playtest-gametype ctf --test-tour build/tour/{m}.h --probe-define HALO_DC_PROBE_FIGHT_SPOT"
                    + "".join(f" --probe-define HALO_DC_PROBE_FIGHT_SPOT_{k.upper()}" for k in kind.split("-") if k)),
    until="tour: end", warmup=1)
   for m in MP_MAPS for kind in ("", "-two", "-rect", "-wide", "-two-wide", "-rect-wide")},
# (PROBE, phase MX, the map census: the tour of tools/map_census.py's places, every local player put at each in turn,
    # each view timed apart (build.py --test-tour); -tour reads build/tour/MAP.h (map_census.py points), -tour-focus
    # build/tour/MAP-focus.h (map_census.py focus: a census's worst places); a game type's after the name. Run with
    # --timeout: about a second a placement at 4 views. The report is the warm-up's spawn; map_census.py read reads
    # the log's tour: lines)
    **{f"{m}-{pl}p-tour{focus}{suffix}": dict(
           with_build_args(mp_scene(m, players=pl),
                           f"--playtest --playtest-gametype {gt} --test-tour build/tour/{m}{focus}.h"),
           until="tour: end")
       for m in MP_MAPS for pl in (1, 2, 4) for focus in ("", "-focus")
       for suffix, gt in (("", "ctf"), ("-slayer", "slayer"), ("-king", "king"), ("-oddball", "oddball"),
                          ("-race", "race"))},
    # (phase MX: each map's stress bench, a fixed 60-second path through the census's worst views at 4 or 2 views,
    # every player at its own view firing, a CTF game; measured as a route (summary, each stop, the worst frames): the
    # map's before/after test beside bloodgulch-4p-ctf. The path: dreamcast/bench/stress/MAP-Np.h, map_census.py
    # stress)
    **{f"{m}-{pl}p-stress": dict(
           with_build_args(mp_scene(m, players=pl),
                           f"--playtest --playtest-gametype ctf --test-tour dreamcast/bench/stress/{m}-{pl}p.h"),
           route=True)
       for m in MP_MAPS for pl in (2, 4)},
    # (PROBE, phase G1C: the stress path's first stop held for good, every player at its own of the map's 4 (or 2)
    # worst views, firing: the cache model's trace of them, `bench.py MAP-Np-stress-hold --cache-model`; the warm-up
    # is past the stop's start, frame 240)
    **{f"{m}-{pl}p-stress-hold": dict(
           with_build_args(mp_scene(m, players=pl),
                           f"--playtest --playtest-gametype ctf --test-tour dreamcast/bench/stress/{m}-{pl}p.h "
                           "--probe-define HALO_DC_PROBE_STRESS_HOLD"),
           warmup=6)
       for m in MP_MAPS for pl in (2, 4)},
    # (PROBE, phase N124, an internal note: the per-view floor. The stress path's
    # first places held (1 view: its first), each view pitched straight down at the floor (-down) or up at the sky
    # (-up), nothing fired: what a view costs with nothing in front of it, a CTF game going on)
    **{f"{m}-{pl}p-floor-{kind}": dict(
           with_build_args(mp_scene(m, players=pl),
                           f"--playtest --playtest-gametype ctf --test-tour dreamcast/bench/floor/{m}-{2 if pl == 2 else 4}p-{kind}.h "
                           "--probe-define HALO_DC_PROBE_STRESS_HOLD --probe-define HALO_DC_PROBE_TOUR_NO_FIRE"),
           warmup=6)
       for m in MP_MAPS for pl in (1, 2, 4) for kind in ("down", "up")},
    # (and phase AO's switches on them, --aim-order --aim-players; -check: their checks)
    **{f"{m}-{pl}p-floor-{kind}-ao{check}": dict(
           with_build_args(mp_scene(m, players=pl),
                           f"--playtest --playtest-gametype ctf --test-tour dreamcast/bench/floor/{m}-{2 if pl == 2 else 4}p-{kind}.h "
                           "--probe-define HALO_DC_PROBE_STRESS_HOLD --probe-define HALO_DC_PROBE_TOUR_NO_FIRE " +
                           ("--aim-order-check --aim-players-check" if check else "--aim-order --aim-players")),
           warmup=6)
       for m in MP_MAPS for pl in (1, 2, 4) for kind in ("down", "up") for check in ("", "-check")},
    # (phase AO, N124's find (an internal note): the crosshair name's line of sight tested last (--aim-order) and
    # its walk of the PVS left out when no biped could pass (--aim-players); their checks (the CTF game and the fight, the
    # old verdicts beside); the interleaved A/B, b1 o1 p1 o2 p2, 360 frames a window)
    # (PROBE, phase N125: the portal walk left out, the camera cluster's PVS drawn with the whole view and HV's sets;
    # -pvs-walk the probe on throughout (the timing model and the picture), -pvs-walk-ab-il the interleaved A/B, b1 w1 w2
    # w3, 300 frames a window, pinned)
    **{f"{m}-{pl}p-ctf-pvs-walk{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in MP_MAPS for pl in (1, 2, 4)
       for kind, args in (("", "--probe-define HALO_DC_PROBE_PVS_WALK"),
                          ("-ab-il", "--data-align 0x4000 --ab 300 --ab-interleave 6 "
                                     "--probe-define HALO_DC_PROBE_PVS_WALK_AB"))},
    **{f"{m}-{pl}p-{gt}-aim-order{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf" + extra),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in MP_MAPS for pl in (1, 2, 4)
       for gt, extra in (("ctf", ""), ("fight", " --test-fight 1 --test-fight-at-spawn"))
       for kind, args in (("", "--aim-order --aim-players"), ("-check", "--aim-order-check --aim-players-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 360 --ab-interleave 6 --aim-order-ab --aim-players"))},
    # (phase BW, an internal note: the bounds walk (G4's W1). On; its check with the views turning
    # (--test-turn: on every view the path walk, then the bounds walk, "bounds-walk check:" lines); the interleaved,
    # pinned A/B (b1, bw, b2; VH on in all). The stress path's first stop held, with it on and its A/B, and frozen
    # (start delay 420, game_speed 0) off and on for the pictures)
    **{f"{m}-{pl}p-ctf-bounds-walk{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in ("boardingaction", "carousel", "bloodgulch", "damnation", "wizard", "prisoner", "sidewinder")
       for pl in (1, 2, 4)
       for kind, args in (("", "--bounds-walk"), ("-check", "--bounds-walk-check --test-turn"),
                          ("-ab-il", "--data-align 0x4000 --ab 360 --ab-interleave 6 --bounds-walk-ab"))},
    **{f"{m}-{pl}p-stress-hold{kind}": dict(
           with_build_args(mp_scene(m, players=pl),
                           f"{args} --playtest --playtest-gametype ctf --test-tour dreamcast/bench/stress/{m}-{pl}p.h "
                           "--probe-define HALO_DC_PROBE_STRESS_HOLD"),
           **({"until": "ab: done"} if kind.endswith("-ab-il") else {"warmup": 6}))
       for m in MP_MAPS for pl in (2, 4)
       for kind, args in (("-bounds-walk", "--bounds-walk"),
                          ("-bounds-walk-ab-il",
                           "--data-align 0x4000 --ab 360 --ab-start 360 --ab-interleave 6 --bounds-walk-ab"))},
    **{f"{m}-{pl}p-ctf-freeze-bw-{kind}": dict(
           with_build_args(mp_scene(m, players=pl), f"{args}--playtest --playtest-gametype ctf"),
           start="delay 300\ngame_speed 0\n")
       for m in ("boardingaction", "carousel", "bloodgulch", "damnation", "wizard", "sidewinder") for pl in (2, 4)
       for kind, args in (("off", ""), ("on", "--bounds-walk "))},
    **{f"{m}-{pl}p-stress-freeze{kind}": dict(
           with_build_args(mp_scene(m, players=pl),
                           f"{args}--playtest --playtest-gametype ctf --test-tour dreamcast/bench/stress/{m}-{pl}p.h "
                           "--probe-define HALO_DC_PROBE_STRESS_HOLD"),
           start="delay 420\ngame_speed 0\n")
       for m in MP_MAPS for pl in (2, 4)
       for kind, args in (("", ""), ("-bounds-walk", "--bounds-walk "))},
    # (phases NC1 and D1+D3, an internal note: the crossing triangles' clip space for
    # their corners only, and the detail keys for the cut runs' positions only; NC2, phase-nc2-crossings-kernel.md: the
    # kept crossings' geometry once for every pass. NC1 and D1+D3 on; the checks in a freeze (on in odd
    # frames, the structure's TA words a frame by every sender, all the same); the interleaved, pinned A/Bs)
    **{f"{m}-{pl}p-ctf-{name}{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}),
        **({"start": "delay 300\ngame_speed 0\n"} if kind == "-freeze-check" else {}))
       for m in ("prisoner", "bloodgulch", "sidewinder", "damnation", "hangemhigh", "boardingaction") for pl in (1, 2, 4)
       for name in ("near-corners", "detail-lazy", "crossings-kernel")
       for kind, args in (("", f"--{name}"), ("-freeze-check", f"--{name}-check"),
                          ("-ab-il", f"--data-align 0x4000 --ab 120 --ab-interleave 6 --{name}-ab"))},
    # (phases VH and VP, an internal note: the walk's links and hulls in assembly, and the
    # dominance prune. The switches on; the self-check with the views turning (--test-turn: every view's walk against
    # the C's, "visibility check:" lines), VH alone and with VP; the interleaved, pinned A/B (b1, vh, vp, b2))
    **{f"{m}-{pl}p-ctf-portal-kernel{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind.startswith("-ab-il") else {}))
       for m in ("boardingaction", "carousel", "bloodgulch", "damnation", "wizard", "prisoner") for pl in (1, 2, 4)
       for kind, args in (("", "--portal-hulls-kernel --visibility-prune"),
                          ("-check", "--portal-hulls-kernel --visibility-prune --visibility-kernel-check --test-turn"),
                          ("-hulls-check", "--portal-hulls-kernel --visibility-kernel-check --test-turn"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --portal-kernel-ab"),
                          ("-ab-il3", "--data-align 0x4000 --ab 360 --ab-interleave 6 --portal-kernel-ab"))},
    # (phase FO, an internal note: M, the static light memo in sets of two, and O, objects
    # with transparent parts on the lean path: both on; their check, frozen (the lean path on in odd frames, a TA
    # digest a frame; every kept light walked again and compared); the interleaved, pinned A/B; both off, moving and
    # frozen, for FO3's pictures and counts)
    **{f"{m}-{pl}p-ctf-fo{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}),
        **({"start": "delay 300\ngame_speed 0\n"} if kind in ("-freeze-check", "-off-freeze") else {}))
       for m in ("damnation", "bloodgulch", "boardingaction", "hangemhigh") for pl in (1, 2, 4)
       for kind, args in (("", "--light-memo-ways --small-objects-lean"),
                          ("-freeze-check", "--lean-small-check --static-light-memo-check --light-memo-ways "
                                            "--small-objects-lean"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --fo-ab"),
                          ("-ab-il3", "--data-align 0x4000 --ab 300 --ab-interleave 6 --fo-ab --fo-ab-repeat"),
                          ("-off", "--no-light-memo-ways --no-small-objects-lean"),
                          ("-off-freeze", "--no-light-memo-ways --no-small-objects-lean"))},
    # (phase FO's E: objects with environment shaders' parts on the lean path: on; its check, frozen (the lean path
    # on in odd frames, a TA digest a frame); its interleaved, pinned A/B, three windows)
    **{f"{m}-{pl}p-ctf-fe{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il3" else {}),
        **({"start": "delay 300\ngame_speed 0\n"} if kind in ("-freeze-check", "-off-freeze") else {}))
       for m in ("boardingaction", "damnation", "bloodgulch", "hangemhigh") for pl in (1, 2, 4)
       for kind, args in (("", "--small-objects-env"),
                          ("-freeze-check", "--lean-small-check --small-objects-env"),
                          ("-off-freeze", "--no-small-objects-env"),
                          ("-ab-il3", "--data-align 0x4000 --ab 300 --ab-interleave 6 --fo-env-ab"))},
    # (phase FO3: a pickup under 8 pixels as a small square of its colour: on, moving and frozen; its check, frozen (its
    # prints move the frame timing, so not for pictures); off, frozen, for the pictures; its interleaved, pinned A/B)
    **{f"{m}-{pl}p-ctf-f3{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il3" else {}),
        **({"start": "delay 300\ngame_speed 0\n"} if kind in ("-freeze", "-freeze-check", "-off-freeze") else {}))
       for m in ("damnation", "hangemhigh", "bloodgulch", "boardingaction") for pl in (1, 2, 4)
       for kind, args in (("", "--small-pickups"), ("-freeze", "--small-pickups"),
                          ("-freeze-check", "--small-pickups-check"), ("-off-freeze", "--no-small-pickups"),
                          ("-ab-il3", "--data-align 0x4000 --ab 300 --ab-interleave 6 --fo3-ab"))},
    # (phase GL, an internal note: the structure's glass panes by a kept set-up: on, its check
    # (each pane both ways, the TA words compared; the glass drawn twice), and its interleaved, pinned A/B, on the maps
    # with structure glass and the first target's)
    **{f"{m}-{pl}p-ctf-glass-short{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in ("carousel", "prisoner", "chillout", "damnation") for pl in (1, 2, 4)
       for kind, args in (("", "--glass-short"), ("-check", "--glass-short-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --glass-short-ab"))},
    # (phase TG, an internal note: the transparent groups' lean path: on, its check (GL's,
    # the carried keeps compared with the whole way), and its interleaved, pinned A/B)
    **{f"{m}-{pl}p-ctf-transparent-lean{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind in ("-ab-il", "-ab-long") else {}))
       for m in ("carousel", "prisoner", "chillout", "damnation") for pl in (1, 2, 4)
       for kind, args in (("", "--transparent-lean"), ("-check", "--glass-short-check --transparent-lean"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --transparent-lean-ab"),
                          ("-ab-long", "--data-align 0x4000 --ab 600 --ab-interleave 6 --transparent-lean-ab "
                           "--transparent-lean-ab-long"))},
    # (phase GP, an internal note: a structure glass pane's sub-draws drawn whole: on, its
    # check (GL's: each pane both ways, the TA words compared) and its interleaved, pinned A/B (300-frame windows, three
    # on, a closing null), headless for dcload)
    **{f"{m}-{pl}p-ctf-glass-pane-whole{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind.startswith("-ab") else {}))
       for m in ("carousel", "prisoner", "chillout", "damnation") for pl in (1, 2, 4)
       for kind, args in (("", "--glass-pane-whole"), ("-check", "--glass-short-check --glass-pane-whole"),
                          ("-ab-il", "--data-align 0x4000 --ab 300 --ab-interleave 6 --glass-pane-whole-ab"))},
    # (phase OT, an internal note: the object occlusion test for objects up to a radius
    # of 10, --occlusion-large-objects (on by default since 2026-11-14, D138): its CTF spawn, the turning spawn
    # (--test-turn) with and without it for
    # the pictures, D23's gate (tools/occlusion_bound.py: the vertex audit with the test counted and nothing cut,
    # -turn-check, and with the test cutting, -turn-on, whose seen triangles must equal the switch off's) with and
    # without it, and its interleaved, pinned A/B, on the maps with objects over 2.5 (Sidewinder's pines, Beaver
    # Creek's)
    **{f"{m}{'' if pl == 1 else f'-{pl}p'}-ctf{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind.endswith("-ab-il") else {}))
       for m in ("sidewinder", "beavercreek") for pl in (1, 2, 4)
       for kind, args in (("-large-objects", "--occlusion-large-objects"),
                          ("-turn", "--no-occlusion-large-objects --test-turn"),
                          ("-large-objects-turn", "--occlusion-large-objects --test-turn"),
                          ("-occl-turn-check", "--vertex-audit --occlusion-check --occlusion-large --no-occlusion-large-objects "
                                               "--test-turn"),
                          ("-large-objects-turn-check", "--vertex-audit --occlusion-check --occlusion-large "
                                                        "--occlusion-large-objects --test-turn"),
                          ("-occl-turn-on", "--vertex-audit --no-occlusion-large-objects --test-turn"),
                          ("-large-objects-turn-on", "--vertex-audit --occlusion-large-objects --test-turn"),
                          ("-large-objects-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 "
                                                   "--occlusion-large-objects-ab"))},
    # (phase GW, an internal note: a glass unit judged by its pieces' rays and a glass
    # group that sends nothing left before its set-up: on, the hidden test's magenta check with it (any magenta pixel a
    # hidden triangle that was not), the empty test's check with it (any skipped group that asked the TA for a
    # parameter), and its interleaved, pinned A/B)
    **{f"{m}-{pl}p-ctf-glass-panes{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in ("carousel", "prisoner", "chillout", "damnation", "bloodgulch") for pl in (1, 2, 4)
       for kind, args in (("", "--glass-panes-rays"),
                          ("-magenta", "--glass-panes-rays --transparent-hidden-check"),
                          ("-empty-check", "--glass-panes-rays --transparent-empty-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --glass-panes-rays-ab"))},
    # (phase GW's second item: a model's glass group by GL's kept set-up: on, its check (each group and pane both ways,
    # the TA words compared; the glass drawn twice), and its interleaved, pinned A/B)
    **{f"{m}-{pl}p-ctf-model-glass{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in ("bloodgulch", "damnation", "carousel", "sidewinder", "hangemhigh") for pl in (1, 2, 4)
       for kind, args in (("", "--model-glass-short"), ("-check", "--model-glass-short --glass-short-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --model-glass-short-ab"))},
    # (phase GW: model glass in view for its check and count: the powerups in a row before the first player (the active
    # camouflage's and overshield's glass), or the first player driving a Warthog (its windshield); on, its check, off)
    **{f"bloodgulch{v}-model-glass-{look}{kind}": with_build_args(mp_scene("bloodgulch", players=pl), f"{look_args} {args}")
       for v, pl in (("", 1), ("-4p", 4))
       for look, look_args in (("powerups", "--test-powerups"), ("warthog", "--autofire --test-vehicle warthog"))
       for kind, args in (("", "--model-glass-short"), ("-check", "--model-glass-short --glass-short-check"),
                          ("-off", ""), ("-mg", MG_ON), ("-mg-check", f"{MG_ON} --glass-short-check"),
                          ("-mg-count", f"{MG_ON} --glass-short-count"))},
    # (... and a model's generic or chicago group by the same keep (the fixtures' cones, the plasma grenade's decal):
    # on, its check, its interleaved, pinned A/B)
    **{f"{m}-{pl}p-ctf-model-transparent{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in ("bloodgulch", "damnation", "carousel", "sidewinder", "hangemhigh") for pl in (1, 2, 4)
       for kind, args in (("", "--model-transparent-short"),
                          ("-check", "--model-transparent-short --glass-short-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --model-transparent-short-ab"))},
    # (phase MG, an internal note: the model groups D137's keep refused on it, its kinds
    # together (extra layers, numeric, lit, model glass): on, its check (every sender digested), the keeps and
    # refusals said, and its interleaved, pinned A/B)
    **{f"{m}-{pl}p-ctf-mg{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in ("hangemhigh", "bloodgulch", "carousel", "damnation", "boardingaction", "sidewinder") for pl in (1, 2, 4)
       for kind, args in (("", MG_ON), ("-check", f"{MG_ON} --glass-short-check"),
                          ("-count", f"{MG_ON} --glass-short-count"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --model-transparent-more-ab"))},
    # (phase FL, an internal note: the CTF flag on native paths: both on, each one's check, and
    # their interleaved, pinned A/B (windows the null test, the update kernel, the native draw, both); at Boarding
    # Action's CTF spawn (both flags in view) and N62's flag scenes at Blood Gulch (each player 1.5 units before a flag)
    **{f"{base}-fl{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} {extra}--playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for base, m, pl, extra in (("boardingaction-2p-ctf", "boardingaction", 2, ""),
                                  ("boardingaction-4p-ctf", "boardingaction", 4, ""),
                                  ("bloodgulch-ctf-flag", "bloodgulch", 1, "--test-flag-look 1.5 "),
                                  ("bloodgulch-4p-ctf-flag", "bloodgulch", 4, "--test-flag-look 1.5 "))
       for kind, args in (("", "--flag-update-kernel --flag-draw-native"),
                          ("-u-check", "--flag-update-kernel-check"),
                          ("-d-check", "--flag-draw-native-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 --flag-fl-ab"))},
    # (phase FL's pictures: the cloth's only update its first draw's (--flag-probe 26: a fixed wave, the same cloth in every run and build) and the game frozen, off and with
    # both switches on, for image_diff: Boarding Action's 2- and 4-view CTF spawns and N62's flag scenes)
    **{f"{base}-fl-still{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} {extra}--flag-probe 26 --playtest --playtest-gametype ctf"),
        start="delay 240\ngame_speed 0\n")
       for base, m, pl, extra in (("boardingaction-2p-ctf", "boardingaction", 2, ""),
                                  ("boardingaction-4p-ctf", "boardingaction", 4, ""),
                                  ("bloodgulch-ctf-flag", "bloodgulch", 1, "--test-flag-look 1.5 "),
                                  ("bloodgulch-4p-ctf-flag", "bloodgulch", 4, "--test-flag-look 1.5 "))
       for kind, args in (("", "--no-flag-update-kernel --no-flag-draw-native"),
                          ("-on", "--flag-update-kernel --flag-draw-native"))},
    # (phase OTA, an internal note: --occlusion-merged-spheres (off), a vehicle's merged sphere tested
    # as its parts: its CTF spawn, D23's gate with the test cutting, every view turning (-ot-turn-on: today's, OT on, which Sidewinder's -occl-turn-on is not;
    # -merged-spheres-turn-on: with the switch; seen triangles by path must be equal), the same with player 0 driving
    # a Warthog (-warthog-...), and its interleaved, pinned A/B, on Sidewinder and Blood Gulch)
    **{f"{m}-{pl}p-ctf{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype ctf"),
        **({"until": "ab: done"} if kind.endswith("-ab-il") else {}))
       for m, pl in (("sidewinder", 4), ("sidewinder", 2), ("bloodgulch", 4), ("bloodgulch", 2))
       for kind, args in (("-merged-spheres", "--occlusion-merged-spheres"),
                          ("-occl-turn-on", "--vertex-audit --test-turn"),
                          ("-ot-turn-on", "--vertex-audit --test-turn"),
                          ("-merged-spheres-turn-on", "--vertex-audit --occlusion-merged-spheres --test-turn"),
                          ("-warthog-occl-turn-on", "--vertex-audit --test-turn --autofire --test-vehicle warthog --test-vehicle-still"),
                          ("-warthog-merged-spheres-turn-on",
                           "--vertex-audit --occlusion-merged-spheres --test-turn --autofire --test-vehicle warthog --test-vehicle-still"),
                          ("-merged-spheres-ab-il", "--data-align 0x4000 --ab 120 --ab-interleave 6 "
                                                    "--occlusion-merged-spheres-ab"))
       if not (m == "sidewinder" and kind == "-occl-turn-on")},
    # (phase OTA's TA census at Sidewinder's raised ground (the floor survey: the central block, z about 4.3, x -7 to 3,
    # y -35 to 20; the platforms either side, z about 0 to 1), every view put at the spot and turning: each view's TA
    # parameters a frame, --ta-views 5 (tools/ta_peaks.py)
    **{f"sidewinder-{pl}p-ta-spot-{name}": dict(
        with_build_args(mp_scene("sidewinder", players=pl),
                        f"--ta-views 5 --test-turn --test-sightline {spot} --test-sightline-all --playtest --playtest-gametype ctf"))
       for pl in (2, 4)
       for name, spot in (("north", "-1.5,14.5,4.3,-1.5,-20,0"), ("middle", "0,-5.5,4.3,0,30,0"),
                          ("south", "0,-28,4.3,0,30,0"), ("west", "-8,-10.5,1.0,20,-10,0"), ("east", "10,2,1.0,-20,2,0"))},
    # (OTA's pictures: the parked Warthog, the turn held at frame 150, the game stopped at tick 600, so that the two builds'
    # worlds are the same: --occlusion-merged-spheres off and on)
    "bloodgulch-ctf-ota-freeze-1p": dict(
        with_build_args(mp_scene("bloodgulch", players=1),
                        "--test-turn --test-turn-hold 150 --autofire --test-vehicle warthog --test-vehicle-still "
                        "--playtest --playtest-gametype ctf"),
        start="delay 600\ngame_speed 0\n"),
    **{f"bloodgulch-4p-ctf-ota-freeze{kind}": dict(
        with_build_args(mp_scene("bloodgulch", players=4),
                        f"{args} --test-turn --test-turn-hold 150 --autofire --test-vehicle warthog --test-vehicle-still "
                        "--playtest --playtest-gametype ctf"),
        start="delay 600\ngame_speed 0\n")
       for kind, args in (("-off", "--no-occlusion-merged-spheres"), ("-on", "--occlusion-merged-spheres"),
                          ("-glass-off", "--no-occlusion-merged-spheres --no-glass-short --no-transparent-short --no-model-transparent-short --no-transparent-empty --no-transparent-batch"), ("-glass-on", "--occlusion-merged-spheres --no-glass-short --no-transparent-short --no-model-transparent-short --no-transparent-empty --no-transparent-batch"))},
    # (phase SB, an internal note: a view's resting scenery drawn together. Its check (on
    # in odd frames of a freeze, the TA digest without the floor passes' order), its pictures (frozen, off and on; the
    # flag's cloth fixed by FL's probe so the two builds draw the same cloth) and its interleaved, pinned A/B)
    **{f"{m}-{pl}p-ctf-smerge{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --flag-probe 26 --playtest --playtest-gametype ctf"),
        start="delay 240\ngame_speed 0\n")
       for m in ("boardingaction", "bloodgulch", "sidewinder", "hangemhigh", "damnation", "carousel")
       for pl in (1, 2, 4)
       for kind, args in (("-freeze-check", "--static-merge-check"), ("-freeze", "--no-static-merge"),
                          ("-freeze-on", "--static-merge"),
                          ("-freeze-parity", "--static-merge-parity"))},
    **{f"{m}-{pl}p-ctf-smerge{kind}-ab-il": dict(
        with_build_args(mp_scene(m, players=pl), f"--data-align 0x4000 --ab 120 --ab-interleave 6 --static-merge-ab{args} "
                        "--playtest --playtest-gametype ctf"), until="ab: done")
       for m in ("boardingaction", "bloodgulch", "sidewinder", "hangemhigh", "damnation")
       for pl in (2, 4)
       for kind, args in (("", ""), ("-geo", " --static-merge-geometry"))},
    # (... and the first target's map with the indoor-sky cut, --sky-skip: N102's own program, read against
    # damnation-4p-ctf's; since DAM1 (2026-11-11, the project plan D96) the cut is on Damnation by default, so the two are the
    # same program on Damnation)
    "damnation-4p-ctf-sky-skip": with_build_args(mp_scene("damnation", players=4),
                                                 "--playtest --playtest-gametype ctf --sky-skip"),
    # (DAM1: the per-map sky cut's magenta check at the CTF spawn and on the test walk, 1 and 4 views; and its pinned
    # console A/B, one binary by turns: a baseline (the cut off), the cut, the closing baseline)
    **{f"damnation{v}-ctf{w}-sky-magenta": with_build_args(
        mp_scene("damnation", players=n), f"--sky-skip-magenta{wa} --playtest --playtest-gametype ctf")
       for v, n in (("", 1), ("-4p", 4)) for w, wa in (("", ""), ("-walk", " --test-walk"))},
    # (DAM1 step 2: the hand-made stand-ins above reach, the converter's --trim-standins (off): the CTF spawn's count,
    # and its freeze for the pictures, read against damnation-4p-ctf and damnation-4p-ctf-freeze-n103-off)
    **{f"damnation{v}-{kind}-standins": dict(
        with_build_args(mp_scene("damnation", players=n), f"--playtest --playtest-gametype {kind}"),
        trim_args=mp_scene("damnation")["trim_args"] + " --trim-standins on")
       for v, n in (("", 1), ("-2p", 2), ("-4p", 4)) for kind in ("ctf", "slayer", "king", "oddball")},
    # (... and the 1- and 2-view CTF spawns without them, for the count)
    **{f"damnation{v}-ctf-dam1": with_build_args(mp_scene("damnation", players=n), "--playtest --playtest-gametype ctf")
       for v, n in (("", 1), ("-2p", 2))},
    "damnation-4p-ctf-freeze-standins": dict(
        with_build_args(mp_scene("damnation", players=4), "--playtest --playtest-gametype ctf"),
        trim_args=mp_scene("damnation")["trim_args"] + " --trim-standins on", start="delay 300\ngame_speed 0\n"),
    # (PSK, 2026-12-18: Prisoner's sky cut (D96's list): the CTF spawn frozen off and on for the pictures, and the pinned
    # console A/B, one binary by turns with the cut off (baseline), on, off, on)
    "prisoner-4p-ctf-freeze-psk-off": dict(
        with_build_args(mp_scene("prisoner", players=4), "--no-sky-skip-maps --playtest --playtest-gametype ctf"),
        start="delay 90\ngame_speed 0\n"),
    "prisoner-4p-ctf-psk-pos": with_build_args(mp_scene("prisoner", players=4),
                                               "--probe-define HALO_DC_PROBE_PSK_POS --playtest --playtest-gametype ctf"),
    # (PSK: one view at view 1's spawn looking up, at 30 and 50 degrees, off and on)
    **{f"prisoner-ctf-psk-up{a}-{k}": dict(
        with_build_args(mp_scene("prisoner"), ("--no-sky-skip-maps " if k == "off" else "") +
                        f"--playtest --playtest-gametype ctf --test-sightline -7.29,0.0,2.0,{-7.29 + d:.2f},0.0,{2.0 + h:.2f}"),
        start="delay 200\ngame_speed 0\n")
       for a, d, h in ((30, 8.0, 4.6), (50, 5.0, 6.0)) for k in ("off", "on")},
    "prisoner-4p-ctf-freeze-psk-on": dict(
        with_build_args(mp_scene("prisoner", players=4), "--playtest --playtest-gametype ctf"),
        start="delay 90\ngame_speed 0\n"),
    "prisoner-4p-ctf-sky-skip-ab": dict(
        with_build_args(mp_scene("prisoner", players=4), "--data-align 0x4000 --ab 300 --ab-start 360 --ab-interleave 30 "
                        "--sky-skip-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done"),
    "damnation-4p-ctf-sky-skip-ab": dict(
        with_build_args(mp_scene("damnation", players=4), "--data-align 0x4000 --ab 300 --sky-skip-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N103: the structure meshlets' boxes, --meshlet-boxes (tier 1, off): its check at 1, 2 and 4 views, the freeze
    # off and on for the pictures, and the pinned console A/B, one binary by turns with --data-align)
    **{f"{m}{v}-ctf-meshlet-boxes-check": with_build_args(
        mp_scene(m, players=n), "--meshlet-boxes --meshlet-boxes-check --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch") for v, n in (("", 1), ("-2p", 2), ("-4p", 4))},
    "damnation-4p-ctf-fog-fold-table-check": with_build_args(
        mp_scene("damnation", players=4), "--fog-fold-table --fog-fold-table-check --playtest --playtest-gametype ctf"),
    **{f"{m}-4p-ctf-near-by-vertex-check": with_build_args(
        mp_scene(m, players=4), "--near-by-vertex --near-by-vertex-check --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch")},
    **{f"{m}-4p-ctf-freeze{tag}": dict(with_build_args(mp_scene(m, players=4),
                                                       "--playtest --playtest-gametype ctf" + extra),
                                       start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for tag, extra in (("-n103-off", ""), ("-meshlet-boxes", " --meshlet-boxes"),
                                                               ("-near-by-vertex", " --near-by-vertex"),
                                                               ("-fog-fold-table", " --fog-fold-table"))},
    **{f"{m}-4p-ctf-meshlet-boxes-ab-il": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 240 --ab-interleave 6 --meshlet-boxes-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (... and the near walk by vertex alone, pinned, 300-frame windows with the closing baseline (the maintainer, 11-11))
    **{f"{m}-4p-ctf-near-by-vertex-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --near-by-vertex-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (N104 (the project plan D99, on by default): the planar fog's colours only for the positions the runs use; its check, its
    # freeze, and its own A/B, pinned, 300-frame windows with the closing baseline. Damnation, Chill Out and Beaver
    # Creek have planar fog)
    **{f"{m}-4p-ctf-fog-lazy-check": with_build_args(
        mp_scene(m, players=4), "--fog-lazy --fog-lazy-check --playtest --playtest-gametype ctf")
       for m in ("damnation", "chillout")},
    **{f"{m}-4p-ctf-freeze{tag}": dict(with_build_args(mp_scene(m, players=4),
                                                       "--playtest --playtest-gametype ctf" + extra),
                                       start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "chillout") for tag, extra in (("-n104-off", " --no-fog-lazy"), ("-fog-lazy", ""))},
    **{f"{m}-4p-ctf-fog-lazy-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --fog-lazy-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (N104's rerun on the console: interleaved every 6 frames, 1,200 a window, the first window the null)
    "damnation-4p-ctf-fog-lazy-ab-il": dict(
        with_build_args(mp_scene("damnation", players=4), "--data-align 0x4000 --ab 1200 --ab-interleave 6 "
                        "--fog-lazy-ab --playtest --playtest-gametype ctf"),
        until="ab: done"),
    # (N106 FS (the project plan D98, on by default): the flares' parameters not made where they are not drawn (2 views and
    # more); its freezes off and on at 4 views and at 1 (where the flares are drawn and FS does nothing), and its own
    # A/B, pinned, 300-frame windows with the closing baseline. Blood Gulch has no flared light or BSP flare marker: its
    # A/B is the near-null, the sky's one queued flare a view)
    **{f"{m}{views}-ctf-freeze{tag}": dict(with_build_args(mp_scene(m, players=players),
                                                           "--playtest --playtest-gametype ctf" + extra),
                                           start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for views, players in (("-4p", 4), ("", 1))
       for tag, extra in (("-n106-off", " --no-flares-prep-off"), ("-flares-prep-off", " --flares-prep-off"))},
    # (N107: upstream OpenCE's two bounds-cache-first collision loops (c4872c5e, 61fb747b): the check (every object
    # passed over tested anyway) and the A/B, pinned, 300-frame windows with the closing baseline)
    **{f"{m}-4p-ctf-bounds-first-check": with_build_args(
        mp_scene(m, players=4), "--bounds-first-check --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch")},
    # (phase CAMO: the refraction's A/B, pinned, 300-frame windows: a baseline (today's rim), the refraction, the
    # closing baseline. With a player cloaked and seen near, mid and far (--test-camo-pose 1), and the CTF game with
    # nobody cloaked, whose windows must read the same)
    "bloodgulch-4p-camo-pose-refraction-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--data-align 0x4000 --ab 300 --ab-start 600 "
                        "--camo-refraction-ab --camo-edge-dark 0 --test-camo-pose 1"), until="ab: done"),
    # (where the refraction's time goes: the console read +13.2 ms a frame for it at 4 views, 2026-11-12; windows of 120
    # frames from 600, the edge darkened as the user's look)
    "bloodgulch-4p-camo-pose-copy-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--data-align 0x4000 --ab 120 --ab-start 600 "
                        "--camo-copy-ab --camo-edge-dark 0.6 --test-camo-pose 1"), until="ab: done"),
    # (the refraction as it would go on: 32 x 32, the ripple from a table, the rifle on its holder's copy, the edge
    # darkened 0.35, the user's pick; b1 / on / b2 of 120 frames from 600)
    "bloodgulch-4p-camo-pose-refraction-v2-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--data-align 0x4000 --ab 120 --ab-start 600 "
                        "--camo-refraction-ab --test-camo-pose 1"), until="ab: done"),
    "bloodgulch-4p-ctf-camo-refraction-ab": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--data-align 0x4000 --ab 300 --camo-refraction-ab --camo-edge-dark 0 "
                        "--playtest --playtest-gametype ctf"), until="ab: done"),
    # (phase W: the touch marks' check, every skip the marks prove digested anyway, with W2's backoff; and the A/B,
    # pinned, 300-frame windows: a baseline, the marks, the marks with the backoff, the closing baseline)
    **{f"{m}-4p-ctf-touch-check": with_build_args(
        mp_scene(m, players=4), "--touch-check --touch-backoff --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch")},
    **{f"{m}-4p-ctf-touch-marks-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --touch-marks-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (N107: the freezes off and on for the pictures, N1 and BF on by default since 2026-11-12)
    **{f"{m}-4p-ctf-freeze{tag}": dict(with_build_args(mp_scene(m, players=4),
                                                       "--playtest --playtest-gametype ctf" + extra),
                                       start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for tag, extra in (("-n107-off", " --no-still-nodes --no-bounds-first"),
                                                                 ("-n107", ""))},
    # (N107 N1: a still object's node matrices kept: the check and the A/B, likewise)
    **{f"{m}-4p-ctf-still-nodes-check": with_build_args(
        mp_scene(m, players=4), "--still-nodes-check --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch")},
    **{f"{m}-4p-ctf-still-nodes-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --still-nodes-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (phase FS's FT: a still light fixture's type update and device export not run, --still-fixtures (off): its CTF
    # spawn, its check, and its dcload A/B on the fixture maps)
    **{f"{m}-4p-ctf-still-fixtures{kind}": with_build_args(
        mp_scene(m, players=4), f"--still-fixtures{kind} --playtest --playtest-gametype ctf")
       for m in ("damnation", "carousel") for kind in ("", "-check")},
    **{f"{m}-4p-ctf-still-fixtures-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --still-fixtures-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "carousel")},
    **{f"{m}-4p-ctf-bounds-first-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --bounds-first-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (phase BAE: Boarding Action's far versions, each ship merged and re-baked under the hull's pattern
    # (far_versions.py, --trim-far-versions; build.py --far-versions), at the CTF spawn at 2 and 4 views and from two
    # sightlines off the red ship's deck (the first player only: the others at their spawns); -off the same program
    # on today's maps (no far version in them: the swap finds none, so it draws what main draws); -freeze for the
    # pictures)
    **{f"boardingaction-{v}-ctf-bae{tag}{look}{freeze}": dict(
        with_build_args(mp_scene("boardingaction", players=n), "--playtest --playtest-gametype ctf" + extra +
                        (f" --test-sightline {sight}" if sight else "")),
        trim_args=mp_scene("boardingaction")["trim_args"].replace(" " + FAR_VERSIONS_TRIM, trim),
        **({"start": "delay 300\ngame_speed 0\n"} if freeze else {}))
       for v, n in (("4p", 4), ("2p", 2))
       for tag, extra, trim in (("-off", " --far-versions", ""), ("", " --far-versions", " --trim-far-versions"),
                                # (phase BAE2's B: the far triangles facing away from the whole eye box left out)
                                ("-back", " --far-versions", " --trim-far-versions --trim-far-versions-back"),
                                # (BAE2's T4 and F, with B: the collapse at 4 pixels at 4 views; the pattern pass
                                # dropped, one pass; both: the user's yes of 2026-11-23, cut tier 4)
                                ("-t4", " --far-versions", " --trim-far-versions --trim-far-versions-back "
                                 "--trim-far-versions-pixels 8"),
                                ("-f", " --far-versions", " --trim-far-versions --trim-far-versions-back "
                                 "--trim-far-versions-one-pass"),
                                ("-t4f", " --far-versions", " --trim-far-versions --trim-far-versions-back "
                                 "--trim-far-versions-pixels 8 --trim-far-versions-one-pass"),
                                # (phase BFS's prototype for the user's pictures: T4 + F + B with the light strips merged
                                # into the far ship and baked, not drawn as they are: cut tier 4)
                                ("-bfs", " --far-versions", " --trim-far-versions --trim-far-versions-back "
                                 "--trim-far-versions-pixels 8 --trim-far-versions-one-pass --trim-far-versions-strips"),
                                # (PROBE: the far ship cleared, nothing drawn in its place: the bound of any far version)
                                ("-clear", " --far-versions --probe-define HALO_DC_PROBE_FAR_CLEAR_ONLY",
                                 " --trim-far-versions"))
       for look, sight in (("", None), ("-across", "4.0,0.0,3.0,15.0,0.0,3.0"),
                           ("-upper", "3.5,18.0,8.0,15.0,-4.0,4.0"))
       for freeze in ("", "-freeze")},
    # (phase G1: the structure's subcluster pieces, the maps converted with --trim-geom-pieces MAP: its check at 1, 2
    # and 4 views, the freeze off and on for the pictures, the run for the counts and lines, and the pinned A/B of the
    # table read or not on the same maps (the strips' change is in both windows: the disc pair reads it); Prisoner,
    # Boarding Action and Hang 'Em High since G1P (D161: their console A/B over dcload on the base disc after 272))
    **{f"{m}{v}-ctf-geom-pieces{kind}": dict(
        with_build_args(mp_scene(m, players=n), f"{args} --playtest --playtest-gametype ctf"),
        trim_args=mp_scene(m)["trim_args"] + f" --trim-geom-pieces {m}",
        **({"until": "ab: done"} if kind == "-ab" else {}))
       for m in ("damnation", "bloodgulch", "wizard", "prisoner", "boardingaction", "hangemhigh")
       for v, n in (("", 1), ("-2p", 2), ("-4p", 4))
       for kind, args in (("", "--geom-pieces"), ("-check", "--geom-pieces --geom-pieces-check"),
                          ("-ab", "--data-align 0x4000 --ab 300 --geom-pieces-ab"))},
    **{f"{m}-4p-ctf-freeze{tag}": dict(with_build_args(mp_scene(m, players=4),
                                                       "--playtest --playtest-gametype ctf" + extra),
                                       start="delay 300\ngame_speed 0\n",
                                       **({"trim_args": mp_scene(m)["trim_args"] + f" --trim-geom-pieces {m}"}
                                          if tag == "-geom-pieces" else {}))
       for m in ("damnation", "bloodgulch") for tag, extra in (("-g1-off", ""), ("-geom-pieces", " --geom-pieces"))},
    **{f"{m}-4p-ctf-flares-prep-off-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --flares-prep-off-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    **{f"{m}-4p-ctf-flares-prep-off": with_build_args(mp_scene(m, players=4),
                                                    "--flares-prep-off --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch")},
    # (N105: a model meshlet's crossing triangles' clip space for their corners only (the first person's near
    # meshlets); its check, its freeze, and its own A/B, pinned, 300-frame windows with the closing baseline)
    **{f"{m}-4p-ctf-kept-lazy-check": with_build_args(
        mp_scene(m, players=4), "--kept-lazy-check --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch")},
    **{f"{m}-4p-ctf-freeze{tag}": dict(with_build_args(mp_scene(m, players=4),
                                                       "--playtest --playtest-gametype ctf" + extra),
                                       start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for tag, extra in (("-n105-off", " --no-kept-lazy"), ("-kept-lazy", ""))},
    **{f"{m}-4p-ctf-kept-lazy-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --kept-lazy-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (... and the timing model's A/B of it: shorter windows, the model's figures not drifting)
    **{f"{m}-4p-ctf-meshlet-boxes-ab-model": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 60 --ab-interleave 6 --meshlet-boxes-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (phase FPH, an internal note: the first person's arms and weapon not drawn at
    # 3 and 4 views (build.py --fp-hide-views 3, off by default: the user's sizing question). The A/B: pinned, 300-frame
    # windows, a baseline, the first person hidden, the closing baseline; 4 views in a CTF game on both maps, and the 3-view
    # spawn on both (no 3-view game variant exists: the 3-view scene is the plain spawn). Their freezes (the pictures) off
    # and hidden; the fight's state check (the game's state every 300 ticks: the same lines with and without) and its
    # freezes while firing and while reloading)
    **{f"{m}-4p-ctf-fp-hide-ab": dict(
        with_build_args(mp_scene(m, players=4), "--data-align 0x4000 --ab 300 --fp-hide-views 3 --fp-hide-ab "
                        "--playtest --playtest-gametype ctf"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    # (phase FPR2: at 1 view the redesigned first person lit live (build.py --fp-live-1view, from the maps' twin) against
    # it baked: pinned, 300-frame windows, baked, live, baked; Blood Gulch's 1-view spawn holding the rifle, and every
    # player given the pistol from frame 90)
    # (the maps trimmed with the twin, which the shipping arguments leave out since phase WM)
    **{f"bloodgulch{tag}-fp-live-ab": dict(
        with_build_args(mp_scene("bloodgulch"), "--data-align 0x4000 --ab 300 --fp-live-1view-ab" + extra),
        trim_args=mp_scene("bloodgulch")["trim_args"] + " " + FP_LIVE_TWIN_TRIM,
        until="ab: done") for tag, extra in (("", ""), ("-pistol", " --test-weapon-every pistol"))},
    # (FPX's probe, an internal note: the first person's parts left out one window at a time, the
    # arms, the weapon, its screens, the per-view pose (frozen, not exact), all of it, interleaved every 6 frames; at 4
    # views in CTF on both maps, 2 views in CTF and the 1-view sightline on Blood Gulch, and the 4-view fight)
    **{f"{scene}-fp-parts-ab-il": dict(
        with_build_args(mp_scene(m, players=pl), f"--data-align 0x4000 --ab {frames} --ab-interleave 6 "
                        f"--fp-hide-views {pl} --fp-parts-ab {extra}"),
        until="ab: done")
       for scene, m, pl, frames, extra in (
           ("damnation-4p-ctf", "damnation", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-4p-ctf", "bloodgulch", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-4p-fight", "bloodgulch", 4, 240, "--test-fight 1 --playtest --playtest-gametype ctf"),
           ("bloodgulch-2p-ctf", "bloodgulch", 2, 240, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-ctf-sightline-roof", "bloodgulch", 1, 360,
            "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"))},
    # (phase S1, an internal note: the first person's screens by the lean path. Its
    # check (every lean draw made dry and compared with the long draw's words): frozen, in play, and in the fight, where
    # the counter's digits change; its pictures frozen at tick 300, against -freeze-fph-off; its A/Bs, pinned and
    # interleaved every 6 frames: a null test, the lean screens, the screens not drawn (the bound), a baseline)
    **{f"{m}-4p-ctf-freeze-fp-lean{tag}": dict(
        with_build_args(mp_scene(m, players=4), f"{extra} --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for tag, extra in (("", "--fp-lean"), ("-check", "--fp-lean-check"))},
    **{f"{m}-4p-ctf-fp-lean-check": with_build_args(
        mp_scene(m, players=4), "--fp-lean-check --playtest --playtest-gametype ctf") for m in ("damnation", "bloodgulch")},
    "bloodgulch-4p-fight-fp-lean-check": dict(with_build_args(
        mp_scene("bloodgulch", players=4), "--fp-lean-check --test-fight 1 --test-fight-at-spawn --playtest "
        "--playtest-gametype ctf"), warmup=11, lines=2),
    **{f"{scene}-fp-lean-ab-il": dict(
        with_build_args(mp_scene(m, players=pl), f"--data-align 0x4000 --ab {frames} --ab-interleave 6 "
                        f"--fp-hide-views 1 --fp-lean-ab {extra}"),
        until="ab: done")
       for scene, m, pl, frames, extra in (
           ("damnation-4p-ctf", "damnation", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-4p-ctf", "bloodgulch", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-2p-ctf", "bloodgulch", 2, 240, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-ctf-sightline-roof", "bloodgulch", 1, 360,
            "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"))},
    # (the fight frozen at tick 1200, off and on: the same game tick in both builds, every player firing, so the
    # counter's digits move; a frame-count freeze lands on another tick in a build of another speed)
    **{f"{m}-4p-fight-freeze-mid-fp-lean{kind}": dict(with_build_args(
        mp_scene(m, players=4), f"{args} --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
        "--fight-freeze 1200"), warmup=11, lines=2)
       for m in ("damnation", "bloodgulch") for kind, args in (("", "--fp-lean"), ("-null", "--no-fp-lean"), ("-check", "--fp-lean-check"))},
    # (S1's grouped draw: its check (grouped in odd frames, a digest of every TA word a frame) frozen in CTF and in the
    # fight at tick 1200; its pictures; its A/Bs, pinned and interleaved: a null test, the grouped screens against S1's
    # lean draw, a baseline)
    **{f"{m}-4p-ctf-freeze-fp-group{tag}": dict(
        with_build_args(mp_scene(m, players=4), f"{extra} --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for tag, extra in (("", "--fp-group"), ("-check", "--fp-group-check"))},
    **{f"{m}-4p-fight-freeze-mid-fp-group{kind}": dict(with_build_args(
        mp_scene(m, players=4), f"{args} --test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
        "--fight-freeze 1200"), warmup=11, lines=2)
       for m in ("damnation", "bloodgulch") for kind, args in (("", "--fp-group"), ("-check", "--fp-group-check"))},
    **{f"{scene}-fp-group-ab-il": dict(
        with_build_args(mp_scene(m, players=pl), f"--data-align 0x4000 --ab {frames} --ab-interleave 6 "
                        f"--fp-group-ab {extra}"),
        until="ab: done")
       for scene, m, pl, frames, extra in (
           ("damnation-4p-ctf", "damnation", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-4p-ctf", "bloodgulch", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-2p-ctf", "bloodgulch", 2, 240, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-ctf-sightline-roof", "bloodgulch", 1, 360,
            "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"))},
    # (S1's fade once a piece: its check in CTF and in the fight (digits and players moving); its A/Bs, pinned and
    # interleaved: a null test, the fade once, a baseline)
    **{f"{m}-4p-ctf-fp-fade-once-check": with_build_args(
        mp_scene(m, players=4), "--fp-fade-once-check --playtest --playtest-gametype ctf") for m in ("damnation", "bloodgulch")},
    "bloodgulch-4p-fight-fp-fade-once-check": dict(with_build_args(
        mp_scene("bloodgulch", players=4), "--fp-fade-once-check --test-fight 1 --test-fight-at-spawn --playtest "
        "--playtest-gametype ctf"), warmup=11, lines=2),
    **{f"{scene}-fp-fade-once-ab-il": dict(
        with_build_args(mp_scene(m, players=pl), f"--data-align 0x4000 --ab {frames} --ab-interleave 6 "
                        f"--fp-fade-once-ab {extra}"),
        until="ab: done")
       for scene, m, pl, frames, extra in (
           ("damnation-4p-ctf", "damnation", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-4p-ctf", "bloodgulch", 4, 180, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-2p-ctf", "bloodgulch", 2, 240, "--playtest --playtest-gametype ctf"),
           ("bloodgulch-ctf-sightline-roof", "bloodgulch", 1, 360,
            "--playtest --playtest-gametype ctf --test-sightline 95.6,-161.0,2.0,40.0,-79.0,1.5"))},
    # (and the plain scene with it on, for the model's trace)
    **{f"{m}-4p-ctf-fp-lean": with_build_args(mp_scene(m, players=4), "--fp-lean --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch")},
    # (and each part alone left out at 4 views, every frame: the timing model's traces, and the frozen pictures)
    **{f"{m}-4p-ctf-fpx-{part}": with_build_args(
        mp_scene(m, players=4), f"--fp-hide-views 3 --fp-hide-part {part} --playtest --playtest-gametype ctf")
       for m in ("damnation", "bloodgulch") for part in ("arms", "weapon", "screens")},
    **{f"{m}-4p-ctf-freeze-fpx-{part}": dict(
        with_build_args(mp_scene(m, players=4), f"--fp-hide-views 3 --fp-hide-part {part} --playtest --playtest-gametype ctf"),
        start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for part in ("arms", "weapon", "screens")},
    **{f"{m}-3p-fp-hide-ab": dict(
        with_build_args(mp_scene(m, players=3), "--data-align 0x4000 --ab 300 --fp-hide-views 3 --fp-hide-ab"),
        until="ab: done") for m in ("damnation", "bloodgulch")},
    **{f"{m}-{players}p{kind}-freeze-fph{tag}": dict(
        with_build_args(mp_scene(m, players=players), "--playtest --playtest-gametype ctf" * (kind == "-ctf") + extra),
        start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for players, kind in ((4, "-ctf"), (3, ""))
       for tag, extra in (("-off", ""), ("-hidden", " --fp-hide-views 3"))},
    # (the posing alone: --phase-timers' first_person_weapon_render_update (the pose, kept) and first_person_weapon_draw
    # (the draw, hidden), in the CTF 4-view game, shown and hidden)
    **{f"{m}-4p-ctf-fph-phases{hide}": with_build_args(
        mp_scene(m, players=4), "--phase-timers --playtest --playtest-gametype ctf" +
        (" --fp-hide-views 3" if hide == "-hidden" else ""))
       for m in ("damnation", "bloodgulch") for hide in ("-off", "-hidden")},
    # (1 and 2 views, frozen, with and without the switch: nothing hidden there, image_diff exact)
    **{f"{m}-{players}p-view-freeze-fph{tag}": dict(
        with_build_args(mp_scene(m, players=players), extra.strip()), start="delay 300\ngame_speed 0\n")
       for m in ("damnation", "bloodgulch") for players in (1, 2)
       for tag, extra in (("-off", ""), ("-hidden", " --fp-hide-views 3"))},
    # (the fight's frames while firing (tick 600: player 1 mid-burst) and while reloading (tick 700: player 1's
    # reload_while_empty, ticks 652-737; the fph-fp lines of the check), shown and hidden: --fight-freeze TICK)
    **{f"bloodgulch-4p-fight-freeze-fph-{what}{hide}": dict(
        with_build_args(mp_scene("bloodgulch", players=4), f"--test-fight 1 --playtest --playtest-gametype ctf "
                        f"--fight-freeze {tick}" + (" --fp-hide-views 3" if hide == "-hidden" else "")),
        warmup=11, lines=2)
       for what, tick in (("firing", 600), ("reloading", 700)) for hide in ("-off", "-hidden")},
    **{f"bloodgulch-4p-fight{tag}-fph{hide}": dict(
        with_build_args(mp_scene("bloodgulch", players=4), "--test-fight 1 --playtest --playtest-gametype ctf" + extra +
                        (" --fp-hide-views 3" if hide == "-hidden" else "")), warmup=11, lines=2)
       for tag, extra in (("-check", " --fp-hide-check"), ) for hide in ("-off", "-hidden")},
    **{f"bloodgulch-4p-{kind}": with_build_args(mp_scene("bloodgulch", players=4),
                                                f"--playtest --playtest-gametype {kind}")
       for kind in ("team_slayer", "team_oddball", "team_king", "team_race", "ironctf", "rally", "stalker",
                    "elimination", "accumulation")},
    # (phase N6's follow-on for N31: King of the Hill's boundary in one submit, --king-batch, and its console A/B
    # in the combine candidate's default build, the windows a baseline, the batch, a baseline, 60 frames each:
    # frames 240-420, where the King scene is steady. From about frame 480 its preparation drops by about 6
    # Flycast ms for a while (a game event at a fixed game time; a142857's and 34d538a's 120-frame discs:
    # baselines 6.1 and 6.2 ms apart, more than a quarter of the effect), in this build and in ALL_ON's)
    "bloodgulch-4p-king-batch": with_build_args(mp_scene("bloodgulch", players=4),
                                                "--playtest --playtest-gametype king --king-batch"),
    # (the boundary in every view, the frame held still from frame 300: --test-king-look puts the players about
    # the hill at frame 150; the pictures --king-batch is checked by, off and on, image_diff exact)
    "bloodgulch-4p-king-look": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                    "--playtest --playtest-gametype king --test-king-look"),
                                    start="delay 300\ngame_speed 0\n"),
    "bloodgulch-4p-king-ab": dict(with_build_args(mp_scene("bloodgulch", players=4),
                                                  "--playtest --playtest-gametype king --ab 60 --king-ab"),
                                  until="ab: done"),
    # (phase R1, an internal note: King of the Hill's fence by a short path, --king-fence-native:
    # every map's King spawn at 1, 2 and 4 views with it on, with its check, and its interleaved, pinned A/B; and the 4-view
    # frozen look (--test-king-look: the players put about the hill at frame 150, the frame held from 300) of every map,
    # off, on and with the check, for the pictures)
    **{f"{m}-{pl}p-king-fence-native{kind}": dict(
        with_build_args(mp_scene(m, players=pl), f"{args} --playtest --playtest-gametype king"),
        **({"until": "ab: done"} if kind == "-ab-il" else {}))
       for m in MP_MAPS for pl in (1, 2, 4)
       for kind, args in (("", "--king-fence-native"), ("-check", "--king-fence-native-check"),
                          ("-ab-il", "--data-align 0x4000 --ab 240 --ab-interleave 6 --king-fence-native-ab"))},
    # (and the same spawns without it, the 1- and 2-view readings its on scenes are read against; 4 views are
    # MAP-4p-king, above, Blood Gulch's bloodgulch-king and bloodgulch-2p-king)
    **{f"{m}-{pl}p-king": with_build_args(mp_scene(m, players=pl), "--playtest --playtest-gametype king")
       for m in MP_MAPS for pl in (1, 2) if m != "bloodgulch"},
    # (the pictures: the same look with the HUD off (its nav marker and messages move with real time, so two builds of
    # different speed differ there) and the weapon's own sway left to image_diff.py --ignore)
    # (-parity-1 and -parity-2: one program each, the fence native on the even or the odd frames and the game's way on the
    # others, frozen on a frame: the two pictures are of one game time, the fence the one difference)
    **{f"{m}-4p-king-pics{kind}": dict(
        with_build_args(mp_scene(m, players=4), f"--playtest --playtest-gametype king --test-king-look{args}"),
        start="delay 300\ngame_speed 0\n")
       for m in MP_MAPS
       for kind, args in (("", ""), ("-fence-native", " --king-fence-native"),
                          ("-fence-native-check", " --king-fence-native-check"),
                          ("-parity-1", " --king-fence-native-parity 1"), ("-parity-2", " --king-fence-native-parity 2"))},
    # (bench.py mp --map NAME: any multiplayer map, its report and baseline mp-NAME's)
    "mp": None,
    # (bench.py hardware --photo FILE: a console's run, read from a photo)
    "hardware": None,
    "slice-b30": SLICE_B30,
    "campaign-a10": CAMPAIGN_A10,
    "campaign-a10-stress": CAMPAIGN_A10_STRESS,
    "campaign-b30-beach": CAMPAIGN_B30_BEACH,
    "campaign-c10-stress": CAMPAIGN_C10_STRESS,
    "campaign-d40-stress": CAMPAIGN_D40_STRESS,
}

# (phase P, the profile-guided hot/cold build, an internal note: the CTF 4-view game as main
# builds it (-base), with the game's units laid out from dreamcast/profile/ (-game, step 1: build.py --pgo-layout
# game) and with dreamcast/src's C units too (-all, step 2); -da the same with the static data on a 16 KB boundary
# (build.py --data-align 0x4000: a relink's data-side draw held still, N95); -base is --no-pgo-layout since P is on by
# default (D90); -stalls the same program's stall breakdown
# (six windows of the SH-4's counters, the I-cache's and the data cache's freeze cycles among them). A link is not a
# switch an A/B can flip, so each is its own program, queued over dcload)
# (Damnation 4p: a map the profile never saw, its spawn, for what P costs where the profile's cold code runs)
SCENES["damnation-4p"] = mp_scene("damnation", players=4)
# (phase G1F, an internal note: the far structure (a version a subcluster, one pass; trim's
# --trim-far-structure 50, build.py --far-structure) on MX's stress path and the CTF spawn at 2 and 4 views; -off the same
# program on today's maps (no far structure in them: the walk finds none); -freeze for the pictures. A MEASUREMENT
# ONLY tag cache of 0x580000 in both (Sidewinder's far structure needs 5,749,200 bytes against 0x544000's 5,521,408;
# the heap is 240 KB smaller in both): never a disc's)
G1F_TAG_CACHE = 0x580000
for _m in ("sidewinder", "bloodgulch", "damnation", "boardingaction"):
    for _pl in (2, 4):
        for _tag, _trim in (("-off", ""), ("", " --trim-far-structure 50")):
            _stress = SCENES[f"{_m}-{_pl}p-stress"]
            SCENES[f"{_m}-{_pl}p-stress-g1f{_tag}"] = dict(
                with_build_args(dict(_stress, build_args=_stress["build_args"].replace(
                    f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x}", f"--tag-cache-size {G1F_TAG_CACHE:#x}")), "--far-structure"),
                trim_args=_stress["trim_args"] + _trim)
            for _freeze in ("", "-freeze"):
                SCENES[f"{_m}-{_pl}p-ctf-g1f{_tag}{_freeze}"] = dict(
                    with_build_args(mp_scene(_m, tag_cache_size=G1F_TAG_CACHE, players=_pl),
                                    "--playtest --playtest-gametype ctf --far-structure"),
                    trim_args=mp_scene(_m)["trim_args"] + _trim,
                    **({"start": "delay 300\ngame_speed 0\n"} if _freeze else {}))
# (PROBE, phase G1F's P1: today's maps (the -off scenes' conversion), each meshlet past a 2-view pixel's 50 wu drawn by
# its lightmap pass alone: P1's work, not its look)
for _m in ("sidewinder", "bloodgulch"):
    for _pl in (2, 4):
        for _kind in ("ctf", "stress"):
            SCENES[f"{_m}-{_pl}p-{_kind}-g1f-p1"] = with_build_args(SCENES[f"{_m}-{_pl}p-{_kind}-g1f-off"],
                                                                     "--probe-define HALO_DC_PROBE_FAR_PASS")
        # (the stress path's first stop held, for the cache model: today, F's maps, P1)
        _hold = SCENES[f"{_m}-{_pl}p-stress-hold"]
        for _tag, _trim, _extra in (("-off", "", ""), ("", " --trim-far-structure 50", ""),
                                    ("-p1", "", " --probe-define HALO_DC_PROBE_FAR_PASS")):
            SCENES[f"{_m}-{_pl}p-stress-hold-g1f{_tag}"] = dict(
                with_build_args(dict(_hold, build_args=_hold["build_args"].replace(
                    f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x}", f"--tag-cache-size {G1F_TAG_CACHE:#x}")),
                    "--far-structure" + _extra),
                trim_args=_hold["trim_args"] + _trim)
# (phase P1, an internal note: a structure meshlet wholly past 25 wu at 3-4 views (50 at 2) drawn by
# its lightmap pass alone, the base map's mean folded in (trim's --trim-base-mean, build.py --far-pass); -p1-50 the
# distance doubled (--far-pass-scale 2); -p1-1v at 1 view too (--far-pass-min-views 1, 50 wu); -p1off today's program on
# the same maps (the means are a padding word it never reads: today, without a second conversion). -freeze for the
# pictures)
for _base in ("sidewinder-4p-stress", "sidewinder-2p-stress", "boardingaction-4p-stress", "boardingaction-2p-stress",
              "bloodgulch-4p-stress", "bloodgulch-2p-stress", "bloodgulch-4p-ctf", "bloodgulch-2p-ctf", "bloodgulch-ctf",
              "sidewinder-4p-ctf", "sidewinder-2p-ctf", "sidewinder-ctf",
              # (the short gate's spawns)
              "bloodgulch", "bloodgulch-4p", "damnation", "damnation-4p", "sidewinder", "sidewinder-4p"):
    if _base not in SCENES and _base.split("-")[0] in MP_MAPS and _base.split("-")[1:] in ([], ["4p"]):
        _scene = mp_scene(_base.split("-")[0], players=4 if _base.endswith("-4p") else 1)
    elif _base in SCENES:
        _scene = SCENES[_base]
    else:
        continue
    for _tag, _extra in (("-p1off", None), ("-p1", ""), ("-p1-50", " --far-pass-scale 2"),
                         ("-p1-1v", " --far-pass-min-views 1")):
        if _tag == "-p1-1v" and "player_spawn_count" in _scene.get("init", ""):
            continue
        SCENES[f"{_base}{_tag}"] = dict(with_build_args(_scene, "--far-pass" + _extra) if _extra is not None else _scene,
                                        trim_args=_scene["trim_args"] + " --trim-base-mean")
for _m in ("sidewinder", "bloodgulch"):
    _ctf = SCENES[f"{_m}-4p-ctf"]
    for _tag, _extra in (("-p1off", None), ("-p1", ""), ("-p1-50", " --far-pass-scale 2")):
        SCENES[f"{_m}-4p-ctf{_tag}-freeze"] = dict(with_build_args(_ctf, "--far-pass" + _extra) if _extra is not None
                                                   else _ctf,
                                                   trim_args=_ctf["trim_args"] + " --trim-base-mean",
                                                   start="delay 300\ngame_speed 0\n")
# (P1's equivalent: the far structure lit at its vertices, the base map kept (trim's --trim-vertex-light, build.py
# --far-vertex-light); -vloff today's program on the same maps (the pad words are never read: today); -vl-50 past 50 wu)
for _base in ("sidewinder-4p-stress", "sidewinder-2p-stress", "boardingaction-4p-stress", "bloodgulch-4p-stress",
              "bloodgulch-2p-stress", "bloodgulch-4p-ctf", "bloodgulch-2p-ctf", "bloodgulch-ctf", "sidewinder-4p-ctf",
              "sidewinder-4p-stress-hold", "sidewinder-2p-stress-hold", "bloodgulch-4p-stress-hold",
              "bloodgulch-2p-stress-hold",
              "bloodgulch", "bloodgulch-4p", "damnation", "damnation-4p", "sidewinder", "sidewinder-4p"):
    if _base not in SCENES and _base.split("-")[0] in MP_MAPS and _base.split("-")[1:] in ([], ["4p"]):
        _scene = mp_scene(_base.split("-")[0], players=4 if _base.endswith("-4p") else 1)
    elif _base in SCENES:
        _scene = SCENES[_base]
    else:
        continue
    for _tag, _extra in (("-vloff", None), ("-vl", ""), ("-vl-50", " --far-pass-scale 2"),
                         ("-vl-1v", " --far-pass-min-views 1")):
        if _tag == "-vl-1v" and "player_spawn_count" in _scene.get("init", ""):
            continue
        # (on by default since 2026-11-19, D186: -vloff names the switch's bisect, -vl the default)
        SCENES[f"{_base}{_tag}"] = dict(with_build_args(_scene, "--far-vertex-light" + _extra) if _extra is not None
                                        else with_build_args(_scene, "--no-far-vertex-light"),
                                        trim_args=_scene["trim_args"])
for _m in ("sidewinder", "bloodgulch"):
    # (P1K: the 2-view spawn frozen too, the lit pass past 25 wu there since N114)
    _ctf2 = SCENES[f"{_m}-2p-ctf"]
    for _tag, _extra in (("-vloff", None), ("-vl", "")):
        SCENES[f"{_m}-2p-ctf{_tag}-freeze"] = dict(with_build_args(_ctf2, "--far-vertex-light" + _extra)
                                                   if _extra is not None else
                                                   with_build_args(_ctf2, "--no-far-vertex-light"),
                                                   trim_args=_ctf2["trim_args"],
                                                   start="delay 300\ngame_speed 0\n")
    _ctf = SCENES[f"{_m}-4p-ctf"]
    for _tag, _extra in (("-vloff", None), ("-vl", ""), ("-vl-50", " --far-pass-scale 2"),
                         ("-vl-tablefog", " --probe-define HALO_DC_PROBE_P1K_TABLE_FOG")):
        SCENES[f"{_m}-4p-ctf{_tag}-freeze"] = dict(with_build_args(_ctf, "--far-vertex-light" + _extra) if _extra is not None
                                                   else with_build_args(_ctf, "--no-far-vertex-light"),
                                                   trim_args=_ctf["trim_args"],
                                                   start="delay 300\ngame_speed 0\n")
# (phase LDB, an internal note: the light fixtures' steps built up in one interleaved A/B
# program (build.py --ldb-ab STEPS: 1 LD2, 2 and LD1, 3 and LD3, 4 and LD4), on the CTF spawns, the stress holds (G2's
# worst places) and the fight; 240 frames a window (120 a side), interleaved every 6, from frame 360)
for _steps in (1, 2, 3, 4):
    _ab = f"--ab 240 --ab-interleave 6 --ab-start 360 --ldb-ab {_steps}"
    for _m in ("carousel", "damnation", "ratrace", "bloodgulch", "wizard"):
        for _pl in (2, 4):
            SCENES[f"{_m}-{_pl}p-ctf-ldb{_steps}-ab-il"] = dict(
                with_build_args(mp_scene(_m, players=_pl), f"--playtest --playtest-gametype ctf {_ab}"),
                warmup=3, until="ab: done")
    for _m in ("carousel", "damnation"):
        for _pl in (2, 4):
            if f"{_m}-{_pl}p-stress-hold" in SCENES:
                SCENES[f"{_m}-{_pl}p-stress-hold-ldb{_steps}-ab-il"] = dict(
                    with_build_args(SCENES[f"{_m}-{_pl}p-stress-hold"], _ab), warmup=3, until="ab: done")
    SCENES[f"carousel-4p-fight-ldb{_steps}-ab-il"] = dict(
        with_build_args(SCENES["carousel-4p-fight"], _ab), warmup=3, until="ab: done")
# (phase G2B's U, an internal note: a unit, a vehicle and what they carry by S's short path,
# build.py --lean-units. Its check frozen (S on, U on in odd frames, a TA digest a frame: 'leandigest:' and 'leanunits:'
# lines); its pictures frozen off and on)
_lu_maps = ("bloodgulch", "hangemhigh", "wizard", "sidewinder", "boardingaction")
for _m in _lu_maps:
    _ctf = with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf")
    SCENES[f"{_m}-4p-ctf-freeze-lean-units-check"] = dict(with_build_args(_ctf, "--lean-units-check"),
                                                          start="delay 300\ngame_speed 0\n")
    SCENES[f"{_m}-4p-ctf-freeze-lu-off"] = dict(_ctf, start="delay 300\ngame_speed 0\n")
    SCENES[f"{_m}-4p-ctf-freeze-lu-on"] = dict(with_build_args(_ctf, "--lean-units"), start="delay 300\ngame_speed 0\n")
    if f"{_m}-4p-stress-hold" in SCENES:
        _hold = SCENES[f"{_m}-4p-stress-hold"]
        SCENES[f"{_m}-4p-stress-hold-freeze-lean-units-check"] = dict(with_build_args(_hold, "--lean-units-check"),
                                                                      start="delay 420\ngame_speed 0\n")
SCENES["bloodgulch-4p-fight-freeze-mid-lean-units-check"] = dict(with_build_args(
    mp_scene("bloodgulch", players=4),
    "--lean-units-check --test-fight 1 --playtest --playtest-gametype ctf --fight-freeze 1200"), warmup=11, lines=2)
# (phase BAE: the 4-player fight on Boarding Action, the same program on today's maps (-off) and on E's)
# (phase BFS: today's far ship (T4 + F + B) and the stand-in prototype (S1) with maps converted without `--with hv`, a
# like-for-like pair while S1's maps have no HV bake; HV only leaves out meshlets no eye in the cell sees, so the
# pictures are the same)
for _base in [k for k in list(SCENES) if k.startswith("boardingaction-") and ("-ctf-bae-t4f" in k or "-ctf-bae-bfs" in k)]:
    SCENES[f"{_base}-nohv"] = dict(SCENES[_base], convert_args=SCENES[_base]["convert_args"].replace(f"--with hv,hvp --hv-pieces-cap {HVPS_CAPS} --hv-extras clusters ", ""))
for _tag, _trim in (("-off", ""), ("", " --trim-far-versions")):
    SCENES[f"boardingaction-4p-fight-bae{_tag}"] = dict(
        with_build_args(SCENES["boardingaction-4p-fight"], "--far-versions"),
        trim_args=SCENES["boardingaction-4p-fight"]["trim_args"].replace(" " + FAR_VERSIONS_TRIM, _trim))
SCENES.update({
    f"{scene}-p-{kind}{stalls}": dict(
        with_build_args(SCENES[scene], f"{args}{' --ab 180 --vertex-audit --stalls' if stalls else ''}".strip()),
        **({"until": "ab: done"} if stalls else {}))
    for scene in ("bloodgulch-4p-ctf", "bloodgulch-2p-ctf", "bloodgulch-ctf-sightline-roof", "bloodgulch-4p-fight",
                  "damnation-4p")
    for kind, args in (("base", "--no-pgo-layout"), ("game", "--pgo-layout game"), ("all", "--pgo-layout all"),
                       ("base-da", "--data-align 0x4000 --no-pgo-layout"),
                       ("game-da", "--data-align 0x4000 --pgo-layout game"),
                       ("all-da", "--data-align 0x4000 --pgo-layout all"))
    for stalls in ("", "-stalls")})
# (phase P's soak: the 4-view fight with the whole layout on, past 10 minutes on the console before any default (the
# soak rule after disc 98's hang); built and queued as N95's: `dcload_run.py --scene bloodgulch-4p-fight-p-soak --frames
# 5000 --build-args "--dcload-run-cap 720"`, a timeout of 780 s)
# (phase W: the fight's touch check, and its A/B interleaved every 6 frames: the fight moves, so the sides share
# its span)
SCENES["bloodgulch-4p-fight-touch-check"] = dict(with_build_args(SCENES["bloodgulch-4p-fight"],
                                                                 "--touch-check --touch-backoff"))
SCENES["bloodgulch-4p-fight-touch-marks-ab"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--data-align 0x4000 --ab 360 --ab-interleave 6 --touch-marks-ab"),
    until="ab: done")
# (phase SW, an internal note: the held switches' console A/Bs on base disc 267, pinned, non-interleaved,
# 120-frame windows with a closing baseline; Damnation's 4-view CTF spawn, the first target's scene)
SCENES["damnation-4p-ctf-sw-n76-ab"] = dict(  # (int16 two in flight, near walk two; groups pipelined (on) is the control)
    with_build_args(mp_scene("damnation", players=4), "--data-align 0x4000 --ab 120 --n76-ab --playtest --playtest-gametype ctf"),
    until="ab: done")
SCENES["damnation-4p-ctf-sw-opus-small-ab"] = dict(  # (sphere walk, near walk two; lit cache (on) is the control)
    with_build_args(mp_scene("damnation", players=4), "--data-align 0x4000 --ab 120 --opus-small-ab --playtest --playtest-gametype ctf"),
    until="ab: done")
# (phase HV2, an internal note: the map's visibility sets (convert --with hv: HVIS) read by
# build.py --hv. -hv the switch on, -hvoff today's program on the same maps (the section is never read: the without), -hv-show
# and -hv-counts the debug view and the counts line, -hv-ab-il the pinned A/B (b1, hv, b2; --ab-interleave 6) for the
# console over dcload with the map from the Mac (dcload_run.py --pc-map). The maps' HVIS: the environment's
# CONVERT_ARGS_damnation="--with hv" (Damnation's alone: ui.map has no BSP to bake)
for _base in ("damnation-4p-ctf", "damnation-ctf", "damnation-4p-stress", "damnation-2p-stress", "damnation-4p",
              "damnation-4p-ctf-freeze",
              "damnation-4p-stress-hold"):
    if _base not in SCENES:
        continue
    for _tag, _extra in (("-hvoff", " --no-hv"), ("-hv", " --hv"), ("-hv-show", " --hv --hv-show"),
                         ("-hv-counts", " --hv --hv-counts"),
                         # (phase HV4: the extras, each its own switch; the map converted --with hv --hv-extras LIST)
                         ("-hv-clusters", " --hv --hv-clusters"),
                         ("-hv-clusters-counts", " --hv --hv-clusters --hv-counts"),
                         ("-hv-decals-counts", " --hv --hv-decals --hv-counts"),
                         ("-hv-all-counts", " --hv --hv-clusters --hv-decals --hv-counts"),
                         ("-hv-open-walk", " --hv --hv-clusters --hv-open-walk"),
                         ("-hv-open-walk-counts", " --hv --hv-clusters --hv-open-walk --hv-counts")):
        SCENES[f"{_base}{_tag}"] = dict(with_build_args(SCENES[_base], _extra.strip()) if _extra else SCENES[_base],
                                        )
# (phase HV3, an internal note: the sets' 0-pixel check. MAP-Np-stress-pics: the stress path's measure
# skipped (HALO_DC_PROBE_STRESS_PICS), each stop seen still for its picture, MAP-Np-stress-pics-view-N.png; -hvoff today's
# program on the same maps, -hv the sets on, -hv-check the sets on and what they drop drawn in magenta behind the frame's depth
# (build.py --hv-check), -hv-check-control its positive control (every 11th meshlet dropped). The CTF spawns frozen the same
# three ways: MAP-Np-ctf-freeze-hv*. The maps' HVIS: CONVERT_ARGS_MAP="--with hv" for each map named, and --effects-tier half on
# bench.py's command line (hv_check.py runs them all))
for _m in MP_MAPS:
    for _pl in (2, 4):
        SCENES[f"{_m}-{_pl}p-stress-pics"] = dict(
            with_build_args(SCENES[f"{_m}-{_pl}p-stress"], "--probe-define HALO_DC_PROBE_STRESS_PICS"), route=True)
    for _pl in (4,):
        SCENES[f"{_m}-{_pl}p-ctf-freeze"] = SCENES.get(f"{_m}-{_pl}p-ctf-freeze") or dict(
            with_build_args(mp_scene(_m, players=_pl), "--playtest --playtest-gametype ctf"), start="delay 300\ngame_speed 0\n")
# (MAP-4p-ctf-every: a live CTF game stopped 10 times for its pictures, build.py HALO_DC_PROBE_HV_EVERY: dc_game_test.c)
for _m in MP_MAPS:
    SCENES[f"{_m}-4p-ctf-every"] = dict(
        with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf --probe-define HALO_DC_PROBE_HV_EVERY"),
        route=True)
# (HV3's gate: each map's CTF spawn at 4 players, and the fight, with --hv on, the maps converted --with hv)
for _m in MP_MAPS:
    SCENES[f"{_m}-4p-ctf-hvgate"] = with_build_args(SCENES[f"{_m}-4p-ctf"], "--hv")
SCENES["carousel-4p-fight-hvgate"] = with_build_args(SCENES["carousel-4p-fight"], "--hv")
# (phase HPB, an internal note: HV's sets by G1 piece. The four piece maps converted with the piece
# section (convert --with hv,hvp, HVPS_CAPS: a cap a map, N156's) in both: -hvp the program with --hv-pieces, -hvp-off without
# (the section is never read: the same maps' pictures and heap without it); 1, 2 and 4 views' CTF spawns, their frozen pictures
# (MAP-Np-ctf-freeze-hvp*), and the one program's scripted network host (one-MAP-net-host-hvp*, run with --adapter))


def hvp_scene(scene: dict, on: bool) -> dict:
    convert = scene["convert_args"]
    # (phase BD288: the base recipe carries the piece section from disc 288 on; an older scene's words get it here)
    if "--with hv,hvp " not in convert:
        convert = convert.replace("--with hv ", "--with hv,hvp ") + f" --hv-pieces-cap {HVPS_CAPS}"
    return dict(with_build_args(scene, "--hv-pieces" if on else "--no-hv-pieces"), convert_args=convert)


for _m in ("prisoner", "damnation", "hangemhigh", "boardingaction"):
    for _base in (f"{_m}-ctf", f"{_m}-2p-ctf", f"{_m}-4p-ctf", f"{_m}-net-host"):
        for _tag, _on in (("-hvp", True), ("-hvp-off", False)):
            SCENES[f"{_base}{_tag}"] = hvp_scene(SCENES[_base], _on)
            if _base.endswith("-ctf"):
                SCENES[f"{_base}-freeze{_tag}"] = dict(SCENES[f"{_base}{_tag}"], start="delay 300\ngame_speed 0\n")
    # (the disc's console reading, one ELF: the null test, then the piece sets and a null, interleaved, 240-frame windows (120 a
    # side) in slices of 30 from frame 360, as N156's; read with N129's ab.py)
    for _p in (2, 4):
        SCENES[f"{_m}-{_p}p-ctf-hvp-ab-il"] = dict(
            with_build_args(SCENES[f"{_m}-{_p}p-ctf-hvp-off"], "--ab 240 --ab-start 360 --ab-interleave 30 --hv-pieces-ab"),
            until="ab: done")
# (phase SW3, an internal note: SW1 --model-lights-ref and SW2 --memset-movca. On (the strict
# gate), a freeze at tick 300 off and on (image_diff: 0 px), and the interleaved, pinned A/B on CTF at 4 views and the
# Carousel fight: 300-frame windows, a baseline, SW1, SW2, both, a closing null)
for _scene in ("bloodgulch-4p-ctf", "carousel-4p-fight"):
    _base = SCENES[_scene]
    SCENES[f"{_scene}-sw3"] = with_build_args(_base, "--model-lights-ref --memset-movca")
    SCENES[f"{_scene}-sw3-ab-il"] = dict(
        with_build_args(_base, "--data-align 0x4000 --ab 300 --ab-start 360 --ab-interleave 6 --sw3-ab"),
        warmup=5, until="ab: done")
for _scene in ("bloodgulch-4p-ctf", "carousel-4p-fight"):
    # (the checks: every fill and copy of 64 to 255 bytes compared with the byte loops', every record's lights with its copy)
    SCENES[f"{_scene}-sw3-check"] = with_build_args(SCENES[_scene], "--model-lights-ref-check --memset-movca-check")
for _tag, _extra in (("-off", ""), ("", " --model-lights-ref --memset-movca")):
    SCENES[f"bloodgulch-4p-ctf-freeze-sw3{_tag}"] = dict(
        with_build_args(SCENES["bloodgulch-4p-ctf"], _extra.strip()) if _extra else SCENES["bloodgulch-4p-ctf"],
        start="delay 300\ngame_speed 0\n")
SCENES["damnation-4p-cases-pics"] = dict(
    with_build_args(mp_scene("damnation", players=4),
                    "--playtest --playtest-gametype ctf --test-tour dreamcast/bench/stress/damnation-cases-4p.h "
                    "--probe-define HALO_DC_PROBE_STRESS_PICS"), route=True)
SCENES["bloodgulch-ctf-sightline-roof-freeze"] = dict(SCENES["bloodgulch-ctf-sightline-roof"], start="delay 300\ngame_speed 0\n")
for _base in [f"{_m}-{_pl}p-stress-pics" for _m in MP_MAPS for _pl in (2, 4)] + ["bloodgulch-ctf-sightline-roof-freeze", "damnation-4p-cases-pics"] + \
        [f"{_m}-4p-ctf-freeze" for _m in MP_MAPS] + [f"{_m}-4p-ctf-every" for _m in MP_MAPS]:
    for _tag, _extra in (("-hvoff", "--no-hv"), ("-hvoff-slow", "--no-hv --probe-define HALO_DC_PROBE_HV_SPIN"), ("-hv", "--hv"),
                         ("-hv-check", "--hv --hv-check"), ("-hv-check-control", "--hv --hv-check --hv-check-control"),
                         ("-hv-check-equal", "--hv --hv-check --hv-check-equal"),
                         ("-hv-check-grow", "--hv --hv-check --hv-check-grow"), ("-hv-keep53", "--hv --hv-keep-meshlet 53"),
                         ("-hv-nodrop", "--hv --probe-define HALO_DC_PROBE_HV_NODROP"), ("-hv-show", "--hv --hv-show"), ("-hv-counts", "--hv --hv-counts"),
                         # (phase HV4: C1 on, with and without the check's magenta)
                         ("-hv-clusters", "--hv --hv-clusters"), ("-hv-clusters-check", "--hv --hv-clusters --hv-check"),
                         ("-hv-open-walk", "--hv --hv-clusters --hv-open-walk"), ("-hv-decals", "--hv --hv-decals"),
                         ("-hv-all", "--hv --hv-clusters --hv-decals --hv-open-walk")):
        SCENES[f"{_base}{_tag}"] = with_build_args(SCENES[_base], f"--probe-define HALO_DC_PROBE_HV_STILL {_extra}".strip())
# (phase HV4's gate: each map's scenes with the extras' switches all on (the maps converted --hv-extras clusters,vw: CONVERT_ARGS_MAP)
# beside the plain scenes: C1, C3a and VW with HV)
for _m, _scenes in (("bloodgulch", ("bloodgulch-ctf", "bloodgulch-4p-ctf")),
                    ("damnation", ("damnation-ctf", "damnation-4p-ctf")),
                    ("sidewinder", ("sidewinder-ctf", "sidewinder-4p-ctf"))):
    for _scene in _scenes:
        if _scene in SCENES:
            SCENES[f"{_scene}-hv4gate"] = with_build_args(SCENES[_scene], "--hv --hv-clusters --hv-decals --hv-open-walk")
# (phase HV4's console A/Bs over dcload: the extras of the cell's set as interleaved windows (--hv4-ab MODE), 300 frames a window, window 0 the
# null test, a closing null; the maps' extended HVIS from /pc (dcload_run.py --pc-map NAME.hvis, built by dreamcast/tools/hv4_hvis.py))
for _name, _base, _mode in (("damnation-4p-ctf-hv4-c1-ab-il", "damnation-4p-ctf", "clusters"),
                            ("damnation-4p-ctf-hv4-c1c3-ab-il", "damnation-4p-ctf", "clusters-decals"),
                            ("damnation-4p-ctf-hv4-vw-ab-il", "damnation-4p-ctf", "open-walk"),
                            ("bloodgulch-4p-ctf-hv4-c1-ab-il", "bloodgulch-4p-ctf", "clusters")):
    SCENES[_name] = dict(with_build_args(SCENES[_base], f"--data-align 0x4000 --ab 300 --ab-interleave 6 --ab-start 360 --hv4-ab {_mode}"),
                         warmup=3, until="ab: done", route=False)
# (phase CF, an internal note: MAP-4p-fight-freeze-cf[-off|-check]: the measured fight frozen at
# tick 1200, the kernel on, off, and its check; MAP-...-cf-ab-il[-nulls]: the console's A/B (null, on, on, closing null; the
# fights' windows 900 frames, the CTF's 300) and its nulls program of the same layout, read paired)
for _m in ("damnation", "carousel", "bloodgulch"):
    if f"{_m}-4p-fight" not in SCENES:
        continue
    for _tag, _extra in (("", "--frustum-kernel"), ("-off", ""), ("-check", "--frustum-kernel-check")):
        SCENES[f"{_m}-4p-fight-freeze-cf{_tag}"] = dict(
            with_build_args(SCENES[f"{_m}-4p-fight"], f"{_extra} --fight-freeze 1200".strip()), warmup=11, lines=2)
SCENES["bloodgulch-4p-ctf-cf-check"] = with_build_args(SCENES["bloodgulch-4p-ctf"], "--frustum-kernel-check")
for _scene, _frames in (("damnation-4p-fight", 900), ("carousel-4p-fight", 900), ("bloodgulch-4p-fight", 900),
                        ("bloodgulch-4p-ctf", 300)):
    if _scene not in SCENES:
        continue
    for _tag, _extra in (("", ""), ("-nulls", " --frustum-kernel-ab-nulls")):
        SCENES[f"{_scene}-cf-ab-il{_tag}"] = dict(
            with_build_args(SCENES[_scene], f"--data-align 0x4000 --ab {_frames} --ab-interleave 6 --ab-start 360 "
                            f"--frustum-kernel-ab{_extra}"), warmup=3, until="ab: done", route=False)
SCENES["damnation-4p-ctf-hv-ab-il"] = dict(
    with_build_args(mp_scene("damnation", players=4),
                    "--data-align 0x4000 --ab 240 --ab-interleave 6 --hv-ab --playtest --playtest-gametype ctf"),
    until="ab: done")
# (phase LTO, an internal note: the dcload programs of the console A/B, each its own ELF and scene
# name so that the records do not mix: main before and after (main1, main2: the drift), --lto, --lto --ipa-pta, and the
# trace order regenerated from an LTO trace (dreamcast/link_order_lto.txt, if the task made one); and part 2's SH4ZAM: main's
# library against the head's (~/toolchains/src/sh4zam-head, built beside the pinned one) at copy thresholds 256, 128 and 64)
for _scene in ("bloodgulch-4p-ctf", "carousel-4p-ctf"):
    # (--lto is on by default since 2026-11-24, D212: "main" here is --no-lto)
    SCENES[f"{_scene}-ltoab-main1"] = with_build_args(SCENES[_scene], "--no-lto")
    SCENES[f"{_scene}-ltoab-main2"] = with_build_args(SCENES[_scene], "--no-lto")
    SCENES[f"{_scene}-ltoab-lto"] = with_build_args(SCENES[_scene], "--lto")
    SCENES[f"{_scene}-ltoab-ltopta"] = with_build_args(SCENES[_scene], "--lto --ipa-pta")
    SCENES[f"{_scene}-ltoab-ltoorder"] = with_build_args(SCENES[_scene], "--lto --link-order-file dreamcast/link_order_lto.txt")
for _tag, _extra in (("shzmain", ""),
                     *((f"shzhead{_t}", f"--sh4zam-dir {Path.home() / 'toolchains/src/sh4zam-head'} --sh4zam-copy-threshold {_t}")
                       for _t in (256, 128, 64))):
    SCENES[f"bloodgulch-4p-ctf-ltoab-{_tag}"] = with_build_args(SCENES["bloodgulch-4p-ctf"], (_extra + " --no-lto").strip())
# (phase BD280, an internal note: the base disc 280's looks and HV, each switched off and on in one
# interleaved program on the maps that carry it (the shipping convert arguments): HV on the CTF spawns and the stress paths
# (the path's frames 180-540, about 360 of the 4-view tour's ~550); the band on Carousel; the sky's ring strip and cloud deck
# looking at the sky (--sky-look 4, SRB's ring shots held 90 frames each); the water on Beaver Creek; the held weapons'
# glows (D194) in the Carousel fight. 120 frames a side, interleaved every 6)
for _base, _ab in (("bloodgulch-4p-ctf", "--ab 240 --ab-interleave 6 --ab-start 360"),
                   ("sidewinder-4p-stress", "--ab 360 --ab-interleave 6 --ab-start 180"),
                   ("boardingaction-4p-stress", "--ab 360 --ab-interleave 6 --ab-start 180")):
    SCENES[f"{_base}-hv-ab-il"] = dict(with_build_args(SCENES[_base], f"--data-align 0x4000 {_ab} --hv-ab"),
                                       warmup=3, until="ab: done", route=False)
for _name, _scene, _extra in (
        ("carousel-4p-ctf-band-ab-il", "carousel-4p-ctf", "--ab 240 --ab-interleave 6 --ab-start 360 --shield-band-ab"),
        ("bloodgulch-4p-ctf-sky-ab-il", "bloodgulch-4p-ctf",
         "--sky-look 4 --ab 360 --ab-interleave 6 --ab-start 180 --sky-strip-deck-ab"),
        ("beavercreek-4p-ctf-water-ab-il", "beavercreek-4p-ctf",
         "--ab 240 --ab-interleave 6 --ab-start 360 --water-ripple-ab"),
        ("carousel-4p-fight-glows-ab-il", "carousel-4p-fight",
         "--ab 360 --ab-interleave 6 --ab-start 600 --held-weapon-flares-ab")):
    SCENES[_name] = dict(with_build_args(SCENES[_scene], f"--data-align 0x4000 {_extra}"), warmup=3, until="ab: done")
# (phase BD285, an internal note: HV and its cluster bits (C1) on disc 285's maps, each switched off and on in one
# interleaved program at the CTF spawn, 4 views, 300 frames a window from frame 360: -bd285-hv-ab-il (--hv-ab: b1, HV, b2) and
# -bd285-c1-ab-il (--hv4-ab clusters: null, C1, C1, closing null; HV on in both sides = --no-hv-clusters against the default))
for _m in ("damnation", "prisoner", "carousel", "bloodgulch", "boardingaction"):
    SCENES[f"{_m}-4p-ctf-bd285-hv-ab-il"] = dict(
        with_build_args(SCENES[f"{_m}-4p-ctf"], "--data-align 0x4000 --ab 300 --ab-interleave 6 --ab-start 360 --hv-ab"),
        warmup=3, until="ab: done", route=False)
    SCENES[f"{_m}-4p-ctf-bd285-c1-ab-il"] = dict(
        with_build_args(SCENES[f"{_m}-4p-ctf"], "--data-align 0x4000 --ab 300 --ab-interleave 6 --ab-start 360 --hv4-ab clusters"),
        warmup=3, until="ab: done", route=False)
# (PROBE, phase N121, an internal note: disc 280's runtime defaults each switched off in
# one interleaved program on the stress paths: the path looped (HALO_DC_PROBE_STRESS_LOOP), each window 900 frames, one
# pass of its 6 stops x 300 ticks at 2 ticks a frame; window 0 the null test)
for _m in ("bloodgulch", "boardingaction", "sidewinder"):
    SCENES[f"{_m}-4p-stress-n121-ab-il"] = dict(
        with_build_args(SCENES[f"{_m}-4p-stress"], "--data-align 0x4000 --ab 900 --ab-interleave 6 --ab-start 240 "
                        "--probe-define HALO_DC_PROBE_N121_AB --probe-define HALO_DC_PROBE_STRESS_LOOP"),
        warmup=3, until="ab: done", route=False)
    # (the same, 2-frame slices: the 6-frame slices' 24-frame pattern beats with the path's 45-frame firing bursts (90
    # ticks), a residual of +-0.5 ms a window whose sign flips window to window on the console, disc 280)
    SCENES[f"{_m}-4p-stress-n121-ab-il2"] = dict(
        with_build_args(SCENES[f"{_m}-4p-stress"], "--data-align 0x4000 --ab 900 --ab-interleave 2 --ab-start 240 "
                        "--probe-define HALO_DC_PROBE_N121_AB --probe-define HALO_DC_PROBE_STRESS_LOOP"),
        warmup=3, until="ab: done", route=False)
    # (the stress path with the sampling profile by line and function, for the prep line's items)
    SCENES[f"{_m}-4p-stress-n121-prof"] = dict(with_build_args(SCENES[f"{_m}-4p-stress"], "--sample-profile"))
    # (its Flycast check: 120-frame windows, the switches seen to act)
    SCENES[f"{_m}-4p-stress-n121-check"] = dict(
        with_build_args(SCENES[f"{_m}-4p-stress"], "--data-align 0x4000 --ab 120 --ab-interleave 6 --ab-start 240 "
                        "--probe-define HALO_DC_PROBE_N121_AB --probe-define HALO_DC_PROBE_STRESS_LOOP"),
        warmup=3, until="ab: done", route=False)
# (phase BAE2, an internal note: Boarding Action's far versions (D182, in the maps since disc 275)
# switched off and on in one interleaved program: the CTF spawns at 4 and 2 views, 120 frames a side every 6; the stress
# path looped, 450 a side every 2 (N121's: 6-frame slices beat with the path's firing). Window 0 the null test)
for _base, _ab in (("boardingaction-4p-ctf", "--ab 240 --ab-interleave 6 --ab-start 360"),
                   ("boardingaction-2p-ctf", "--ab 240 --ab-interleave 6 --ab-start 360"),
                   ("boardingaction-4p-stress", "--ab 900 --ab-interleave 2 --ab-start 240 "
                                                "--probe-define HALO_DC_PROBE_STRESS_LOOP")):
    SCENES[f"{_base}-far-versions-ab-il"] = dict(
        with_build_args(SCENES[_base], f"--data-align 0x4000 {_ab} --far-versions-ab"),
        warmup=3, until="ab: done", route=False)
SCENES["bloodgulch-4p-fight-sw-touch-marks-ab"] = dict(  # (W2 in the fight: not interleaved, 240-frame windows)
    with_build_args(SCENES["bloodgulch-4p-fight"], "--data-align 0x4000 --ab 240 --ab-start 480 --touch-marks-ab"),
    until="ab: done")
SCENES["bloodgulch-4p-fight-unlit-runs-ab"] = dict(  # (phase DUDP's DU, pinned)
    with_build_args(SCENES["bloodgulch-4p-fight"], "--data-align 0x4000 --ab 600 --ab-start 480 --ab-interleave 6 --unlit-runs-ab"),
    until="ab: done")
SCENES["bloodgulch-4p-fight-particle-runs-ab"] = dict(  # (phase DUDP's DP, pinned)
    with_build_args(SCENES["bloodgulch-4p-fight"], "--data-align 0x4000 --ab 600 --ab-start 480 --ab-interleave 6 --particle-runs-ab"),
    until="ab: done")
SCENES["bloodgulch-4p-fight-particle-runs-alpha-ab"] = dict(  # (and its alpha states too)
    with_build_args(SCENES["bloodgulch-4p-fight"], "--data-align 0x4000 --ab 600 --ab-start 480 --ab-interleave 6 --particle-runs-ab "
                    "--particle-runs-alpha"), until="ab: done")
# (phase V: the fight's view-shape check (the shield flare, camouflage, glass) and its A/B interleaved every 6 frames)
SCENES["bloodgulch-4p-fight-fused-view-check"] = dict(with_build_args(SCENES["bloodgulch-4p-fight"],
                                                                      "--transparent-fused-view --transparent-fused-check"))
SCENES["bloodgulch-4p-fight-fused-view-ab"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--data-align 0x4000 --ab 360 --ab-interleave 6 "
                    "--transparent-fused-view-ab"),
    until="ab: done")
# (phase VMU, an internal note: what the dev profiler and the match scores cost. The A/B
# windows: a baseline, the feature on, the closing baseline, pinned, 300-frame windows at Damnation CTF 4p; the fight,
# where scores change most, interleaved every 6 frames. The console's VMU slot is empty on 2026-11-12 (its logs say "no
# VMU"): the hooks and the idle threads are what is priced, not the screen writes)
for _name in ("profiler", "scores"):
    for _map in ("damnation", "bloodgulch"):
        SCENES[f"{_map}-4p-ctf-vmu-{_name}-ab"] = dict(
            with_build_args(mp_scene(_map, players=4), f"--data-align 0x4000 --ab 300 --vmu-{_name}-ab "
                            "--playtest --playtest-gametype ctf"), until="ab: done")
    SCENES[f"bloodgulch-4p-fight-vmu-{_name}-ab"] = dict(
        with_build_args(SCENES["bloodgulch-4p-fight"], f"--data-align 0x4000 --ab 360 --ab-interleave 6 --vmu-{_name}-ab"),
        until="ab: done")
# (the pops of 2026-11-12: the user heard pops on the console with both VMU switches. One player at Blood Gulch, still, the
# baseline against both on (a VMU in port A), 120-s windows: b1 v1 b2 v2 b3; the log's "vmu-sound:" lines (the sound
# thread's longest update gap and its underruns, restarts, every 60 frames) and "aica:" lines are what is read)
SCENES["bloodgulch-1p-vmu-sound-ab"] = dict(
    with_build_args(mp_scene("bloodgulch"), "--data-align 0x4000 --ab 3600 --vmu-profiler-ab --vmu-scores-ab "
                    "--playtest --playtest-gametype ctf"), until="ab: done")
SCENES["bloodgulch-4p-fight-bounds-first-check"] = dict(with_build_args(SCENES["bloodgulch-4p-fight"], "--bounds-first-check"))  # (N107)
SCENES["bloodgulch-4p-fight-p-soak"] = dict(with_build_args(SCENES["bloodgulch-4p-fight"], "--pgo-layout all"))
# (phase A2: our ARM7 sound driver. The A/B (interleaved, slices of 30 frames as N97's ceiling): the baseline, N50's
# C, the driver's ops, and both; each side's underruns on its ab-sound: line, the ARM's counters on aica-arm:. The
# check (Flycast): every ring write read back after the ARM made it. The soak: the 4-view fight with the driver on at
# today's 10 ms update (C's own underruns on the console, 2026-11-11, are N97's to fix), built and queued as P's (`dcload_run.py --scene bloodgulch-4p-fight-sound-arm7-soak --frames 5000 --build-args
# "--dcload-run-cap 720"`, a timeout of 780 s))
SCENES["bloodgulch-4p-fight-sound-arm7-ab-il"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--test-fight-at-spawn --ab 360 --ab-start 480 --ab-interleave 30 --sound-items-ab "
                    "--sound-arm7-ab"), until="ab: done")
SCENES.update({f"bloodgulch-{p}p-ctf-sound-arm7-ab-il": dict(
    with_build_args(SCENES[f"bloodgulch-{p}p-ctf"], "--ab 240 --ab-interleave 30 --sound-items-ab --sound-arm7-ab"),
    until="ab: done") for p in (2, 4)})
# (the same, 720 frames a window: the driver alone read -0.44 on CTF 4p's sound line and +0.01 on its frame, the null
# -0.28, on 240-frame windows; an effect under 1 ms needs the longer windows)
SCENES.update({f"bloodgulch-{p}p-ctf-sound-arm7-ab-il-long": dict(
    with_build_args(SCENES[f"bloodgulch-{p}p-ctf"], "--ab 720 --ab-interleave 30 --sound-items-ab --sound-arm7-ab"),
    until="ab: done") for p in (2, 4)})
SCENES["bloodgulch-4p-ctf-sound-arm7-check"] = dict(
    with_build_args(SCENES["bloodgulch-4p-ctf"], "--sound-arm7 --sound-arm7-check"))
SCENES["bloodgulch-4p-fight-sound-arm7-check"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--sound-arm7 --sound-arm7-check --sound-update-20ms"))
SCENES["bloodgulch-4p-fight-sound-arm7-soak"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--sound-arm7"))
# (and Damnation's 4-view CTF spawn, whose sound line reads about 5.0 ms on the console against Blood Gulch's 2.0
# (the maintainer, 11-11): pinned, three plain windows of 300 frames, the baseline, the driver and the closing baseline,
# each window's underruns on its ab-sound: line)
# (A2's listen test (the maintainer, 11-12): Blood Gulch CTF at 1 view played with the user's controller, the driver on and
# off, sound as it ships; no bench exit: dcload_run.py --scene a2-listen-on --frames 0 --build-args "--dcload-run-cap 900")
SCENES.update({f"a2-listen-{state}": dict(mp_scene("bloodgulch"),
                                          build_args=f"--tag-cache-size {MP_TAG_CACHE_SIZE:#x} --playtest "
                                                     f"--playtest-gametype ctf{extra}")
               for state, extra in (("on", " --sound-arm7"), ("fix", " --sound-arm7"), ("off", " --no-sound-arm7"),
                                    ("diag", " --sound-arm7 --sound-arm7-diag"),
                                                 ("diag-kos", " --sound-arm7 --sound-arm7-diag --sound-arm7-kos-path"))})
SCENES["damnation-4p-ctf-sound-arm7-ab"] = dict(
    with_build_args(mp_scene("damnation", players=4), "--data-align 0x4000 --ab 300 --sound-items-ab --sound-arm7-ab "
                    "--sound-arm7-ab-closing --playtest --playtest-gametype ctf"),
    until="ab: done")
# (phase SND2: the sound line split on the console with the ARM7 driver on: the sample profile's sound thread by
# function and the game thread's sound line, the fight as N96's and Damnation's 4-view CTF spawn (its sound line the
# highest of the CTF scenes); pinned; from frame 240 for 40 s)
SCENES["damnation-4p-ctf-profile"] = dict(
    with_build_args(mp_scene("damnation", players=4), "--playtest --playtest-gametype ctf "
                    "--sample-profile --sample-profile-window 240,40"))
# (SND2's A/B, the ARM7 driver on in every window, interleaved in slices of 30: the null test, N50's C as built, C on
# a fixed 20 ms clock, that with the prompt wake, N50's B; each side's underruns, updates and longest gap between
# updates on its ab-sound: line. The fight as A2's; CTF at 4 and 2 views; Damnation's 4-view CTF)
SCENES["bloodgulch-4p-fight-sound-snd2-ab-il"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--test-fight-at-spawn --ab 360 --ab-start 480 --ab-interleave 30 "
                    "--sound-items-ab --sound-snd2-ab"), until="ab: done")
SCENES.update({f"bloodgulch-{p}p-ctf-sound-snd2-ab-il": dict(
    with_build_args(SCENES[f"bloodgulch-{p}p-ctf"], "--ab 360 --ab-interleave 30 --sound-items-ab --sound-snd2-ab"),
    until="ab: done") for p in (2, 4)})
SCENES["damnation-4p-ctf-sound-snd2-ab-il"] = dict(
    with_build_args(mp_scene("damnation", players=4), "--ab 360 --ab-interleave 30 --sound-items-ab --sound-snd2-ab "
                    "--playtest --playtest-gametype ctf"), until="ab: done")
# (and the soaks: the 4-view fight for 10 minutes with C on the clock, alone and with the prompt wake, and C as half
# the updates on today's clock (h2), against A2's
# driver-alone soak (4 underruns, 0 restarts, 6 late) and the C-off soaks (2/0/7, 2/1/8); `--frames 5000
# --build-args "--data-align 0x4000 --dcload-run-cap 720"`, a timeout of 780 s)
SCENES["bloodgulch-4p-fight-sound-grid-soak"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--sound-update-grid"))
SCENES["bloodgulch-4p-fight-sound-grid-prompt-soak"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--sound-update-grid --sound-wake-prompt"))
SCENES["bloodgulch-4p-fight-sound-half-soak"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--sound-update-half"))
SCENES["bloodgulch-4p-fight-sound-half-close-soak"] = dict(
    with_build_args(SCENES["bloodgulch-4p-fight"], "--sound-update-half --sound-close-keep"))
# (phase SND, an internal note: N145's four exact sound fixes, --sound-close-chains (C'),
# --sound-gains-keep (B), --sound-active-walk (A), --sound-bridge-scan (D). -snd-ab-il: one ELF, the fixes switched by
# window (build.py --sound-fixes-ab: the null, each alone, all four, a closing null; 300 frames a window from frame 360,
# slices of 30), the fight at 2 and 4 views; -snd-all: all four on; -snd-check: all four on with their checks and N145's
# counts (Flycast; the console's counts and checks print too, but the fight is the game's); -snd-c-soak: C' alone, the
# 10-minute fight soak SND2 asks (`dcload_run.py --scene bloodgulch-4p-fight-snd-c-soak --frames 5000 --build-args
# "--dcload-run-cap 720"`, timeout 780, its ab-less log read for underruns and late joins))
SND_ALL = "--sound-close-chains --sound-gains-keep --sound-active-walk --sound-bridge-scan"
SND_CHECK = ("--sound-close-chains --sound-gains-keep --sound-gains-check --sound-active-walk --sound-active-check "
             "--sound-bridge-scan --probe-define HALO_DC_PROBE_N145_COUNT --probe-define HALO_DC_PROBE_N145_CHECK")
for _m in ("bloodgulch", "carousel", "beavercreek"):
    for _p in (2, 4):
        if f"{_m}-{_p}p-fight" not in SCENES:
            continue
        SCENES[f"{_m}-{_p}p-fight-snd-ab-il"] = dict(with_build_args(
            SCENES[f"{_m}-{_p}p-fight"], "--sound-fixes-ab --ab 300 --ab-start 360 --ab-interleave 30"),
            until="ab: done")
        SCENES[f"{_m}-{_p}p-fight-snd-all"] = with_build_args(SCENES[f"{_m}-{_p}p-fight"], SND_ALL)
        SCENES[f"{_m}-{_p}p-fight-snd-check"] = with_build_args(SCENES[f"{_m}-{_p}p-fight"], SND_CHECK)
# (the maintainer, 2026-11-30: each switch is decided on the sound line, backed by the frame on the CTF scenes, whose windows
# swing less than the fight's: the same A/B at 2 and 4 views on Blood Gulch's CTF)
for _p in (2, 4):
    SCENES[f"bloodgulch-{_p}p-ctf-snd-ab-il"] = dict(with_build_args(
        SCENES[f"bloodgulch-{_p}p-ctf"], "--sound-fixes-ab --ab 300 --ab-start 360 --ab-interleave 30"), until="ab: done")
for _p in (2, 4):
    SCENES[f"bloodgulch-{_p}p-ctf-snd-ab-il-o2"] = with_build_args(
        SCENES[f"bloodgulch-{_p}p-ctf-snd-ab-il"], "--probe-define HALO_DC_SOUND_FIXES_ORDER2")
SCENES["bloodgulch-4p-fight-snd-c-soak"] = with_build_args(SCENES["bloodgulch-4p-fight"], "--sound-close-chains")
# (phase S's soak: the 4-view fight with --lean-small on, run on the console for 10 minutes before a default. Built as
# N95's: `dcload_run.py --scene bloodgulch-4p-fight-lean-small-soak-long --frames 5000 --build-args "--dcload-run-cap
# 720"`, queued with a timeout of 780 s; the first, without them, ran the fight's 1,260 frames)
SCENES["bloodgulch-4p-fight-lean-small-soak"] = dict(with_build_args(SCENES["bloodgulch-4p-fight"], "--lean-small"))
SCENES["bloodgulch-4p-fight-lean-small-soak-long"] = dict(with_build_args(SCENES["bloodgulch-4p-fight"], "--lean-small"))
# (and the default's own: the 4-view fight as it ships with --lean-small on by default, D93; `--frames 5300
# --build-args "--dcload-run-cap 720"`, timeout 840)
SCENES["bloodgulch-4p-fight-s-default-soak"] = dict(SCENES["bloodgulch-4p-fight"])
# (phase P's profile runs: each scene instrumented (build.py --profile-generate, in its own build directory,
# build/pgo-gen, whose maps are linked to the raised tag cache) in Flycast's 32 MB mode, the counts printed at the
# window's two frames (after the load and the warm-up, and once the scene's measured lines are over: the fight's
# from its 6th second, where its measure begins); dreamcast/tools/pgo_profile.py runs them and merges the windows)
PGO_GEN_SCENES = {"bloodgulch-4p-ctf": (120, 600), "bloodgulch-2p-ctf": (120, 600),
                  "bloodgulch-ctf-sightline-roof": (120, 600), "bloodgulch-4p-fight": (300, 900)}
# (and other maps' windows, to count what Blood Gulch's profile leaves cold there: `pgo_profile.py run damnation-4p
# carousel-4p-fight`, then `pgo_profile.py report`'s comparison; not in the default set)
PGO_CHECK_SCENES = {"damnation-4p": (120, 600), "carousel-4p-fight": (300, 900)}
SCENES.update({
    f"{scene}-pgo-gen": dict(
        with_build_args(SCENES[scene], f"--build-dir build/pgo-gen --profile-generate --profile-start-frame {start} "
                                       f"--profile-dump-frame {end}"),
        ram32=True, until="gcov: end end")
    for scene, (start, end) in {**PGO_GEN_SCENES, **PGO_CHECK_SCENES}.items()})

# Flycast's renderers (pvr.rend): the material compiler's recipes that use the
# PVR's secondary accumulation buffer draw right only in the OIT renderers
RENDERERS = {"gl": 0, "gl-oit": 3, "vulkan": 4, "vulkan-oit": 5}
renderer = "vulkan-oit"

# a timing worse than its baseline by more than this is a regression
TOLERANCE = 0.10
# the budget lines of the project plan section 4 as the bench line has them
# (dreamcast/include/dc_bench.h): the tick per tick (and ticks a frame), then
# each line's milliseconds a frame. They add up to the frame:
#   frame = tick x ticks + prep + structure + objects + effects + hud + sound + present + other
LINES = ("tick_ms", "prep_ms", "structure_ms", "objects_ms", "effects_ms", "hud_ms", "sound_ms", "present_ms",
         "idle_ms", "other_ms")
# the fields that are timings (lower is better), and the ones that are only
# reported. (present_ms is not one: it holds the throttle's slack, which grows
# as the frame falls)
TIMINGS = ("frame_ms", "tick_ms", "prep_ms", "structure_ms", "objects_ms", "effects_ms", "hud_ms", "sound_ms",
           "other_ms", "composites_ms", "textures_ms", "pvr_wait_ms", "draws_ms", "environment_ms", "models_ms",
           "transparent_ms", "sq_wait_ms")


def unaccounted(fields: dict) -> float:
    """the frame less its lines (dc_bench.h): what no line holds, about 0"""
    if "tick_ms" not in fields:
        return 0.0
    lines = fields["tick_ms"] * fields.get("ticks", 0.0) + sum(fields.get(name, 0.0) for name in LINES[1:])
    return fields.get("frame_ms", 0.0) - lines

BENCH_LINE = re.compile(r"bench: (.*)$")
HOST_MARK = "halo-strict:"


def guest_lines(text: str) -> list:
    """the log's lines with the game's own lines made whole again: Flycast's strict messages (host side) can land in
    the middle of a game line, which then goes on after them on a line of its own; read as it stands, every field
    after the cut is missing from that bench line and the report's average counted it as 0 (2026-12-08: heap_free_kb
    219.6 for samples of 1098, render_us, triangles and ta_kb too)"""
    lines, carry = [], None
    for line in text.splitlines():
        if carry is not None:
            if line.startswith(HOST_MARK):
                lines.append(line)
                continue
            line, carry = carry + line, None
        cut = line.find(HOST_MARK)
        if cut > 0:
            lines.append(line[cut:])
            carry = line[:cut]
            continue
        lines.append(line)
    if carry is not None:
        lines.append(carry)
    return lines


def parse_fields(text: str) -> dict:
    fields = {}
    for pair in text.split():
        if "=" in pair:
            key, value = pair.split("=", 1)
            try:
                fields[key] = float(value)
            except ValueError:
                pass
    return fields


def build(scene: dict, extra_build_args: str = "", hardware: str | None = None) -> None:
    env_setup = "source ~/toolchains/dc/kos/environ.sh"
    # (CONVERT_ARGS from the environment is added to the scene's: "--jobs 2" when several builds build at once)
    # (TRIM_ARGS_EXTRA from the environment too: "--geom-shared-positions" for a gate on GEOM version 2's maps)
    # (TRIM_ARGS_DROP from the environment: an option taken out of the scene's, e.g. "--geom-shared-positions" for the
    # version 1 pictures a freeze scene is compared with)
    trim_args = f"{scene.get('trim_args', '')} {os.environ.get('TRIM_ARGS_EXTRA', '')}".strip()
    for drop in os.environ.get("TRIM_ARGS_DROP", "").split():
        trim_args = " ".join(word for word in trim_args.split() if word != drop)
    env = dict(os.environ, TRIM_ARGS=trim_args,
               CONVERT_ARGS=f"{scene.get('convert_args', '')} {os.environ.get('CONVERT_ARGS', '')}".strip())
    env.pop("EXTRA_FILES", None)
    extra = []
    # init.txt (console_startup) and start.txt (dc_start_commands.c: once the map is under way)
    # (and network.txt: the network disc's settings, dc_config.c)
    for name in ("init", "start", "network"):
        if scene.get(name):
            path = BUILD / f"{name}.txt"
            BUILD.mkdir(parents=True, exist_ok=True)
            path.write_text(scene[name])
            extra.append(str(path))
    if extra:
        env["EXTRA_FILES"] = "\n".join(extra)
    maps = " ".join(scene.get("maps", []))
    # (make_disc.sh runs ninja: after the maps, which the tag-cache check reads)
    filing = f"--hardware {hardware} " if hardware else ""
    for command in (f"python3 dreamcast/build.py {scene.get('build_args', '')} {extra_build_args}",
                    f"dreamcast/tools/make_disc.sh --convert {filing}{maps}"):
        result = subprocess.run(["bash", "-c", f"{env_setup} && {command}"], cwd=ROOT, capture_output=True, text=True,
                                env=env)
        if result.returncode:
            sys.exit(f"bench: {command} failed:\n{result.stdout[-2000:]}{result.stderr[-2000:]}")


def function_ranges(names: list) -> str:
    """the address ranges of these functions in halo.elf, as Flycast's
    HALO_PROFILE_CALLERS takes them (lo-hi,...): a symbol to the next"""
    nm = Path.home() / "toolchains/dc/sh-elf/bin/sh-elf-nm"
    symbols = []
    for line in subprocess.run([str(nm), "-n", str(BUILD / "halo.elf")], capture_output=True,
                               text=True).stdout.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in "tTwW":
            symbols.append((int(parts[0], 16), parts[2]))
    ranges = []
    for index, (address, name) in enumerate(symbols):
        if name.lstrip("_") in names:
            # (to the next function: newlib's assembly has local labels, L_...)
            end = next((a for a, n in symbols[index + 1:] if not n.startswith(("L_", ".L")) and a > address), None)
            if end:
                ranges.append(f"{address:x}-{end:x}")
    if not ranges:
        sys.exit(f"bench: none of {', '.join(names)} is in halo.elf")
    return ",".join(ranges)


# --strict: the local Flycast's switches (dreamcast/tools/flycast/README.md),
# and what in its log is a console failure
# (HALO_STRICT_IRQ, phase FLY: an interrupt raised off the emulated CPU's thread, or taken while SR masks it: Flycast's
# own race, which KOS reports as a double fault; the console has no such failure, but it hides any real one)
STRICT_ENV = {"HALO_STRICT_TA": "2", "HALO_STRICT_ALIGN": "1", "HALO_STRICT_DISPLAY": "1", "HALO_STRICT_IRQ": "1"}
STRICT_CONFIG = "config:rend.EmulateFramebuffer=yes"
STRICT_FAILURES = ("halo-strict: TA frame", "halo-strict: the PVR hangs", "halo-strict: misaligned",
                   "halo-strict: a frame shown", "halo-irq:",
                   # (a table sized by its measured largest use was exceeded: "halo: GUARD: NAME ...", dc_decals.c's)
                   "halo: GUARD:",
                   # (phase FL: a map without a weapon of the bench loadout, game_engine.c)
                   "halo: LOADOUT:",
                   # (a heap block refused: the project plan section 4's first heap safeguard, dc_heap_strict.c)
                   "halo: HEAP:",
                   # (phase TB: a block of the map's arena still held at its close, or let go after it:
                   # dc_tag_tail.c)
                   "halo: TAG TAIL:")
# (a refused heap block's site, which strict_failures names from the build's halo.elf)
STRICT_HEAP_SITE = re.compile(r"halo: HEAP: .* refused at (0x[0-9a-f]+)")
STRICT_TA_LINE = re.compile(r"halo-strict: render of TA frame \d+: parameters (\d+) of \d+ KB, "
                            r"object pointer overflow (\d+) of \d+ KB")


# the multiplayer discs' effects tier (the project plan section 3): a --hardware disc made with none named was converted at
# the full tier and said nothing (discs 202-204, 2026-11-03: Boarding Action's baseline 229.5 ms, structure 121.6,
# against 167 and 62 at half). CONVERT_ARGS or TRIM_ARGS_EXTRA naming --effects-tier is the session's own choice
HARDWARE_EFFECTS_TIER = "half"


def effects_tier_conflict(effects_tier, convert_args="", trim_args_extra=""):
    """a message when CONVERT_ARGS or TRIM_ARGS_EXTRA names an effects tier the bench's own --effects-tier does not
    (or it names one and the command line none): the maps are converted by the one and trimmed by the other, and the
    tier reaches only half of the work (N45's gate at ef8d5dc read 102.6 ms on Damnation where half reads 69.1: half
    in CONVERT_ARGS only). The tier goes on bench.py's command line; the environment's CONVERT_ARGS is "--jobs 2"."""
    import re
    named = {}
    for where, text in (("CONVERT_ARGS", convert_args), ("TRIM_ARGS_EXTRA", trim_args_extra)):
        found = re.search(r"--effects-tier[ =](\S+)", text or "")
        if found:
            named[where] = found.group(1)
    wrong = {where: tier for where, tier in named.items() if tier != effects_tier}
    if not wrong:
        return None
    return (f"{' and '.join(f'{where} names --effects-tier {tier}' for where, tier in wrong.items())}, "
            f"but bench.py's own --effects-tier is {effects_tier or 'not given'}: pass --effects-tier "
            f"{next(iter(wrong.values()))} on bench.py's command line and take it out of the environment "
            f"(CONVERT_ARGS is for \"--jobs 2\")")


def hardware_effects_tier(effects_tier, hardware, convert_args="", trim_args_extra=""):
    """the effects tier a run converts at: the one asked for; for a hardware disc with none asked for, in
    CONVERT_ARGS or in TRIM_ARGS_EXTRA, the multiplayer discs' (HARDWARE_EFFECTS_TIER)"""
    if effects_tier or not hardware:
        return effects_tier
    if "--effects-tier" in convert_args or "--effects-tier" in trim_args_extra:
        return effects_tier
    return HARDWARE_EFFECTS_TIER


# (--adapter: Flycast's broadband adapter on, a local network only (HALO_NET_LOCAL, dreamcast/tools/flycast/README.md):
# the network disc with an adapter, as a console with one is)
ADAPTER = False
ADAPTER_CONFIG = "network:EmulateBBA=yes,network:DCNet=no,network:EnableUPnP=no"


def run_flycast(log: Path, screenshot: Path | None, interpreter: bool, profile: Path | None,
                ram32: bool = False, callers: str | None = None, extra_config: str = "",
                screenshot_seconds: float = 2, strict: int = 0, extra_env: dict | None = None,
                disc: Path | None = None) -> subprocess.Popen:
    """(strict: 0 Flycast as upstream's, 1 the checks (TA buffers,
    alignment, part-drawn frames shown), 2 the display too)"""
    env = dict(os.environ, **(extra_env or {}))
    if strict:
        env.update(STRICT_ENV)
    if strict >= 2:
        extra_config = ",".join(filter(None, (extra_config, STRICT_CONFIG)))
    if screenshot:
        env["HALO_SCREENSHOT"] = str(screenshot)
        # (HALO_SCREENSHOT_EVERY in bench.py's environment: a shorter interval, for a sequence of frames copied off as
        # they land: phase CAMO's flip-through)
        env["HALO_SCREENSHOT_SECONDS"] = os.environ.get("HALO_SCREENSHOT_EVERY", str(screenshot_seconds))
    if profile:
        env["HALO_PROFILE"] = str(profile)
    if callers:
        env["HALO_PROFILE_CALLERS"] = callers
    config = f"config:Debug.SerialConsoleEnabled=yes,config:pvr.rend={RENDERERS[renderer]}"
    if interpreter:
        config += ",config:Dynarec.Enabled=no"
    config += f",config:Dreamcast.RamMod32MB={'yes' if ram32 else 'no'}"
    if ADAPTER:
        config += f",{ADAPTER_CONFIG}"
        env["HALO_NET_LOCAL"] = "1"
        # (phase FLY: the adapter's received frames handed to the emulated CPU's thread; upstream's network thread
        # wrote the interrupt controller under the CPU, and KOS double-faulted 20 s to 5 min into any network run;
        # HALO_BBA_SYNC=0 in bench.py's environment runs upstream's, for the A/B)
        env.setdefault("HALO_BBA_SYNC", "1")
    # (a render to a texture written to video memory, as the console's is,
    # where Flycast would keep it in its own texture: N44's composites,
    # --transparent-composite; nothing else renders to a texture)
    config += ",config:rend.RenderToTextureBuffer=yes"
    # (input_test.py's devices on the bus: a keyboard, a mouse, a twin stick)
    if extra_config:
        config += f",{extra_config}"
    # (the display must stay awake, or Flycast stalls before emulating)
    # (macOS only; Linux has no caffeinate: the PC clone's WSLg display does not sleep under Flycast)
    if shutil.which("caffeinate"):
        subprocess.Popen(["caffeinate", "-u", "-t", "3600"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return subprocess.Popen([str(FLYCAST), "-config", config, str(disc or DISC)], stdout=log.open("w"),
                            stderr=subprocess.STDOUT, env=env)


def wait_for(log: Path, process: subprocess.Popen, predicate, timeout: float) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if process.poll() is not None:
            return False
        if predicate(log.read_text(errors="replace")):
            return True
        time.sleep(1)
    return False


def stop(process: subprocess.Popen) -> None:
    try:
        process.send_signal(signal.SIGKILL)
        process.wait(timeout=10)
    except (ProcessLookupError, subprocess.TimeoutExpired):
        pass


def failure(text: str) -> str | None:
    # ("EXCEPTION halt": the game's own halt, which a run reaching its scene
    # can still hit afterwards, as a player's spawn did)
    for marker in ("halo: unimplemented", "halo: stop", "kernel panic", "Unhandled exception", "Out of memory",
                   "EXCEPTION halt"):
        if marker in text:
            line = next(l for l in text.splitlines() if marker in l)
            # (KOS's sbrk refusing the break: the heap block refused with it, named, dc_heap_strict.c's line)
            if marker == "Out of memory" and "halo: HEAP:" in text:
                line = heap_site(next(l for l in text.splitlines() if "halo: HEAP:" in l).strip(), BUILD / "halo.elf")
            return line.strip()
    return None


def heap_site(line: str, elf: Path) -> str:
    """a refused heap block's line with its site's function, from halo.elf (dc_heap_strict.c's address)"""
    match = STRICT_HEAP_SITE.search(line)
    addr2line = Path.home() / "toolchains/dc/sh-elf/bin/sh-elf-addr2line"
    if not match or not elf.exists() or not addr2line.exists():
        return line
    named = subprocess.run([str(addr2line), "-f", "-C", "-p", "-e", str(elf), match.group(1)], capture_output=True,
                           text=True).stdout.strip()
    named = named.replace(str(ROOT) + "/", "").replace(" (discriminator 1)", "")
    return f"{line} [{named}]" if named else line


def strict_failures(text: str, elf: Path | None = None) -> list:
    """the console failures a strict run's log names, each kind once (a refused heap block's site named from
    elf, the build's halo.elf by default)"""
    found = []
    for marker in STRICT_FAILURES:
        lines = [line.strip() for line in text.splitlines() if marker in line]
        # (phase DV's DV-F: a frozen dead view's quadrant is left as its last scenes drew it, on purpose; the game names each
        # frozen view (HALO_DC_PROBE_DV_TRACE), and only then is a part-drawn frame shown not a failure)
        if lines and marker == "halo-strict: a frame shown" and "dv: view" in text and " frozen (band" in text:
            continue
        # (DV-B on by default: no probe prints, the bench line counts the frozen and black view-frames, cumulative: a log with
        # a dead view drawn as its HUD band only has its part-drawn frames excused, one with none keeps them as failures)
        if lines and marker == "halo-strict: a frame shown" and \
                max((int(n) for n in re.findall(r"\bdv_hud_only=(\d+)", text)), default=0) > 0:
            continue
        if lines:
            first = heap_site(lines[0], elf or BUILD / "halo.elf") if marker == "halo: HEAP:" else lines[0]
            found.append(f"{first}{f' (and {len(lines) - 1} more)' if len(lines) > 1 else ''}")
    return found


# (phase RU, 2026-12-13: the resting census. The touch marks (the project plan D102) skip a resting object's digest; two port readers
# set them for a month unseen (N182) and left the skip share of a fight at 20-24%. With the readers unmarked the share is 87-99%
# (BG 4v fight 97-99%, Carousel 87-97%, per 60-frame report after the first two). A fight whose share falls under this floor
# fails the gate as a console failure would; --no-reads-unmarked (a bisect) is not checked)
RESTING_SKIP_FLOOR = 0.70
RESTING_CENSUS_LINE = re.compile(r"rest_skips=(\d+) rest_digests=(\d+)")
RESTING_FIGHT_SCENE = re.compile(r"[a-z]+-(?:\dp-)?fight")


def resting_census_failures(scene_name: str, text: str) -> list:
    """the gate's resting self-check: a fight's skips the marks proved against its digests, from the reports after the
    first two; [] when it holds the floor, the scene is no plain fight, or the bisect switch is named"""
    if not RESTING_FIGHT_SCENE.fullmatch(scene_name) or "--no-reads-unmarked" in " ".join(sys.argv):
        return []
    reports = [(int(m.group(1)), int(m.group(2))) for m in map(RESTING_CENSUS_LINE.search, text.splitlines()) if m][2:]
    if len(reports) < 3:
        return []
    skips, digests = sum(r[0] for r in reports), sum(r[1] for r in reports)
    share = skips / max(skips + digests, 1)
    if share < RESTING_SKIP_FLOOR:
        return [f"halo: RESTING: the touch marks skip {share * 100:.0f}% of the resting candidates (floor "
                f"{RESTING_SKIP_FLOOR * 100:.0f}%; {skips} skipped, {digests} digested over {len(reports)} reports): a reader "
                f"is setting the marks again (N182, the project plan D-next (RU))"]
    return []


def measure(scene_name: str, timeout: float, name: str | None = None, until: str | None = None,
            strict: int = 1, disc: Path | None = None) -> dict:
    """(name: the report's and baseline's, the scene's own unless its memory
    is not the scene's default: <scene>-ram32; until: a line the log must
    show too before the last screenshot, as a sample profile's pages)"""
    scene = SCENES[scene_name]
    name = name or scene_name
    until = until or scene.get("until")
    if scene.get("route"):
        return measure_route(scene_name, timeout, name, until, strict)
    REPORTS.mkdir(parents=True, exist_ok=True)
    log = REPORTS / f"{name}.log"
    screenshot = REPORTS / f"{name}.png"
    if screenshot.exists():
        screenshot.unlink()
    process = run_flycast(log, screenshot, False, None, scene.get("ram32", False), strict=strict, disc=disc)
    try:
        def bench_lines_after_ready(text: str) -> list:
            if scene["ready"] not in text:
                return []
            after = text.split(scene["ready"], 1)[1]
            return [m.group(1) for m in map(BENCH_LINE.search, guest_lines(after)) if m]

        ok = wait_for(log, process,
                      lambda text: failure(text) or len(bench_lines_after_ready(text)) >= scene["warmup"] + scene["lines"],
                      timeout)
        text = log.read_text(errors="replace")
        broken = failure(text)
        if broken and broken.startswith("Out of memory"):
            # (the heap block's own line follows KOS's sbrk line: dc_heap_strict.c's, which names the site)
            time.sleep(3)
            text = log.read_text(errors="replace")
            broken = failure(text)
        if broken:
            sys.exit(f"bench: {scene_name}: the program stopped: {broken} (log: {log})")
        if not ok:
            sys.exit(f"bench: {scene_name}: no measurement within {timeout:.0f} s (log: {log})")
        if until and not wait_for(log, process, lambda text: until in text, timeout):
            sys.exit(f"bench: {scene_name}: no {until!r} within {timeout:.0f} s (log: {log})")
        time.sleep(3)  # (a last screenshot of the scene)
    finally:
        stop(process)
    lines = bench_lines_after_ready(log.read_text(errors="replace"))
    samples = [parse_fields(line) for line in lines[scene["warmup"]:scene["warmup"] + scene["lines"]]]
    for sample in samples:
        sample["unaccounted_ms"] = unaccounted(sample)
    keys = sorted(set().union(*samples))
    report = {key: round(sum(s.get(key, 0.0) for s in samples) / len(samples), 2) for key in keys if key != "frame"}
    if strict:
        # (the TA's own use of its buffers, each frame rendered after the
        # scene began: its average and its worst)
        text = log.read_text(errors="replace")
        after = text.split(scene["ready"], 1)[1] if scene["ready"] in text else ""
        use = [(int(m.group(1)), int(m.group(2))) for m in map(STRICT_TA_LINE.search, after.splitlines()) if m]
        if use:
            report["ta_param_kb"] = round(sum(u[0] for u in use) / len(use), 1)
            report["ta_param_kb_worst"] = float(max(u[0] for u in use))
            report["ta_opb_kb"] = round(sum(u[1] for u in use) / len(use), 1)
            report["ta_opb_kb_worst"] = float(max(u[1] for u in use))
        report["strict_failures"] = strict_failures(
            text, disc.parent / "halo.elf" if disc and (disc.parent / "halo.elf").exists() else None)
        report["strict_failures"] += resting_census_failures(scene_name, after)
        # (a world pass the TA budget refused: a base map's beige, which
        # the project plan section 4 counts a console failure)
        if report.get("passes_refused", 0) > 0:
            report["strict_failures"].append(
                f"the TA budget refused world passes: {report['passes_refused']} draws a bench line (a base "
                f"map's beige: the project plan section 4)")
    # (the cycles-per-vertex audit's paths, dc_bench.c's audit_interval)
    paths = [route_fields(m.group(1)) for m in map(AUDIT_LINE.search, guest_lines(log.read_text(errors="replace"))) if m]
    if paths:
        report["audit"] = paths
    # (an A/B run's windows, dc_bench.c's ab_interval)
    windows = [route_fields(m.group(1)) for m in map(AB_LINE.search, guest_lines(log.read_text(errors="replace"))) if m]
    if windows:
        report["ab"] = windows
    report["scene"] = name
    report["samples"] = len(samples)
    report["commit"] = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True,
                                      text=True).stdout.strip()
    (REPORTS / f"{name}.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


ROUTE_LINE = re.compile(r"route: (summary|step=\S+|worst=\S+) (.*)$")
AB_LINE = re.compile(r"ab: (window=.*)$")
AUDIT_LINE = re.compile(r"audit: (path=.*)$")
# the A/B QR code's values a window (dc_bench.c, ab_interval), in order
AB_KEYS = ("frame_ms", "worst_ms", "prep_ms", "structure_ms", "objects_ms", "effects_ms", "hud_ms", "present_ms",
           "passes_refused", "wall_ms", "render_ms", "tick_ms", "ticks")
AB_NAMES = {"b1": "baseline", "mr": "model routine", "mq": "model routine", "pf": "prefetch", "pk": "pack", "sq": "sqrt", "fg": "fog", "tc": "transparent cull",
            "sc": "still colours", "ct": "cull tiny", "qt": "quiet", "b2": "baseline",
            "wm": "whole meshlets", "vt": "view tiles", "wv": "whole meshlets and view tiles",
            "do": "detail maps off", "l1": "light", "l2": "medium", "l3": "heavy",
            "nv": "no vertex work", "nh": "no vertex work, no HUD", "sk": "structure kernel",
            "fk": "floor kernels", "fs": "floor kernels, the structure's", "fc": "floor kernels at the call",
            "fn": "floor kernels without OCR", "fq": "fog kernel",
            "fy": "fog kernel pipelined", "fz": "fog kernel pipelined",
            "tl": "lights kept", "tm": "frames kept", "tw": "tick work", "sb": "small pieces cast no ray",
            "ht": "hull test", "hb": "hull bounds", "su": "surface lists", "pa": "preparation", "vk": "visibility kernel",
            "tk": "transparent kernel", "ts": "transparent stages",
            "in": "interpolation", "sl": "set-up at load",
            "nw": "near walk", "sn": "set-up at load and near walk", "gk": "groups kept", "sh": "sq hold", "pl": "pvr lock batch", "pp": "pvr pass lean", "q2": "pvr pass lean",
            "fd": "floor driver",
            "tb": "tier B",
            "oc": "occlusion", "ol": "occlusion and large", "cm": "transparent composites", "kq": "flag quick", "kh": "flag quick and hoist", "kn": "flag native and hoist", "kc": "flag native, hoist and cuts", "td": "transparent draw", "rc": "transparent record", "tf": "transparent fused", "ti": "fused interleaved", "vr": "view reject",
            "oq": "occlusion cache", "kb": "kept blockers", "ck": "cache and kept blockers", "hs": "hidden sky", "hr": "hidden sky and rays", "ns": "native sky", "kd": "sky panorama", "ir": "item records", "ts": "transparent structure kernel", "th": "transparent hidden", "tp": "transparent hidden, portal", "tf": "transparent hidden, portal and blockers", "si": "self-illumination", "sr": "strip reject", "tv": "triangle verdict", "jk": "joined kept", "al": "all three",
            "pv": "parked kept", "p2": "parked kept",
            "pn": "panels kept", "ow": "one write", "po": "panels kept, one write",
            "sm": "scratch movca", "sp": "scratch movca and pack",
            "mp": "model parts compiled",
            "gi": "invisible pieces out", "ga": "glows on walls out",
            "sd": "structure driver", "s2": "structure driver", "b3": "baseline",
            "sw": "structure sweeps", "w2": "structure sweeps",
            "g1": "GEOM version 2", "g2": "GEOM version 2",
            "f1": "two in flight", "f2": "two in flight",
            "fa": "first person facing", "fb": "first person facing", "bk": "first person baked", "ph": "present hide", "gp": "groups pipelined (N76 1)", "c8": "small copies inline (N72)", "r9": "relative matrices once a frame (N75)", "i2": "int16 transform two in flight (N76 4)", "sx": "specular lightmaps skipped (SL) or first person stencil (fp-stencil)",
            "ed": "empty draws", "e2": "empty draws",
            "t1": "node kernels", "t2": "node kernels and lights kept",
            "rs": "resting skip", "dk": "dark lights", "r3": "resting skip, dark lights, illumination",
            "dl": "decals lazy", "st": "sweep table", "hm": "head memo",
            "bo": "decals lazy, sweep table and head memo", "kb": "hill boundary in one submit", "nd": "decals retained", "nl": "structure list", "sl": "decals life shared", "s2": "decals life shared, closing",
            "cl": "collision log off", "am": "antenna math", "cq": "clear quad", "fm": "fade by matrix",
            "nf": "native flares", "fo": "native flares and occlusion", "ob": "occlusion batch", "ms": "material slot", "dp": "digest prefetch", "xs": "sprite cull", "lo": "lights once", "sm": "sphere memo", "mm": "marker memo", "fd": "sound cache by DMA", "kl": "sound long lead", "dg": "sound gains on change", "bs": "sound settling unit memo", "c2": "sound update every 20 ms", "q4": "sound F, K, D and B", "a5": "sound F, K, D, B and C", "a4": "all four", "ls": "lights skip", "gc": "glyph cache", "tq": "hud text quads", "cs": "crosshair name every other frame", "ns": "nav points every other frame",  "ti": "teleporter index", "so": "set-up once a frame", "st": "set-up once and teleporter index",
            "fv": "far cover-safe (N64) or first person screen (N67 TF: one key in two A/B builds)", "lh": "level hysteresis", "vh": "far cover-safe and hysteresis",
            "o1": "fog fold", "o2": "fog fold", "cu": "scenery cull", "lt": "transparent batch", "t0": "empty pieces", "eb": "empty pieces and batch", "pe": "pair emit", "ix": "item index", "dw": "sphere walk", "nt": "near walk two", "lc": "lit cache", "sy": "scenery records",
            "fl": "first person screens lean (S1)", "fg": "first person screens grouped (S1's grouped draw)", "fo": "first person screens fade once (S1)", "zs": "first person screens hidden (S1's bound)",
            "m1": "light memo ways (FO1-M)", "j1": "small objects lean (FO1-O)", "a1": "FO1-M and FO1-O",
            "m2": "light memo ways (FO1-M)", "j2": "small objects lean (FO1-O)", "a2": "FO1-M and FO1-O",
            "m3": "light memo ways (FO1-M)", "j3": "small objects lean (FO1-O)", "a3": "FO1-M and FO1-O",
            "v1": "small objects env (FO1-E)", "v2": "small objects env (FO1-E)", "v3": "small objects env (FO1-E)",
            "z1": "small pickups (FO3)", "z2": "small pickups (FO3)", "z3": "small pickups (FO3)"}


def ab_print_interleaved(windows: list, keys: tuple) -> None:
    """an interleaved A/B run's windows (build.py --ab-interleave): each window's candidate (b) against the baseline
    that ran in turns with it over the same frames (a), the change in each line and the baseline's own spread
    (window 0 is the null test: both sides the baseline)"""
    print(f"{'window':24}{'side':>5}" + "".join(f"{k.removesuffix('_ms'):>16}" for k in keys if k != "wall_ms"))
    for w in windows:
        if w.get("side") != "b":
            continue
        a = next((x for x in windows if x.get("side") == "a" and x.get("window") == w.get("window")), None)
        for side, x in (("a", a), ("b", w)):
            if x is None:
                continue
            row = f"{str(w.get('name')):24}{side:>5}"
            for k in keys:
                if k == "wall_ms":
                    continue
                # (a value Flycast's strict lines cut into is a string: shown as "-")
                value, base = x.get(k, 0.0), a.get(k, 0.0) if a else 0.0
                if not isinstance(value, (int, float)) or not isinstance(base, (int, float)):
                    row += f"{'-':>8}{'':>8}"
                    continue
                delta = f"({value - base:+.2f})" if side == "b" and a and k != "worst_ms" else ""
                row += f"{value:8.2f}{delta:>8}"
            print(row)


def ab_print(windows: list) -> None:
    """an A/B run's windows, each line's ms and its change from the two
    baselines' mean"""
    keys = tuple(k for k in AB_KEYS if k != "passes_refused")
    if any(w.get("side") for w in windows):
        ab_print_interleaved(windows, keys)
        return
    bases = [w for w in windows if w.get("name") == "baseline"]
    base = {k: sum(w.get(k, 0.0) for w in bases) / len(bases) for k in keys} if bases else None
    print(f"{'window':10}" + "".join(f"{k.removesuffix('_ms'):>16}" for k in keys) + f"{'refused':>9}")
    for w in windows:
        row = f"{str(w.get('name')):10}"
        for k in keys:
            value = w.get(k, 0.0)
            delta = f"({value - base[k]:+.2f})" if base and w.get("name") != "baseline" and k != "worst_ms" else ""
            row += f"{value:8.2f}{delta:>8}"
        print(row + f"{w.get('passes_refused', 0):>9.0f}")
    if len(bases) == 2:
        print(f"(the baselines differ by {bases[1]['frame_ms'] - bases[0]['frame_ms']:+.2f} ms a frame, "
              f"{bases[1]['structure_ms'] - bases[0]['structure_ms']:+.2f} structure, "
              f"{bases[1]['objects_ms'] - bases[0]['objects_ms']:+.2f} objects: the run's drift)")


AUDIT_NAMES = {"st": "structure", "m": "model", "sk": "skinned", "fp": "first_person", "tr": "transparent",
               "fx": "effects", "ti": "transparent_inputs", "tc": "transparent_colours",
               "ts": "transparent_setup", "te": "transparent_emit", "sv": "structure_vertices",
               "sw": "structure_walk", "se": "structure_emit", "us": "setup_structure", "um": "setup_model",
               "uk": "setup_skinned", "uf": "setup_first_person", "ux": "setup_textures", "ub": "setup_begin",
               "ps": "pass_state", "pc": "pass_cost", "pw": "pass_cache", "ph": "pass_header"}


STALL_LINES = {"x": "other", "t": "tick", "p": "prep", "st": "structure", "o": "objects", "e": "effects", "h": "hud",
               "so": "sound", "pr": "present"}
STALL_EVENTS = {0x23: "cycles", 0x13: "instructions", 0x14: "dual", 0x15: "fpu", 0x25: "dcache_stall",
                0x24: "icache_stall", 0x28: "register_stall", 0x29: "fpu_stall", 0x04: "dcache_misses",
                0x08: "icache_misses", 0x27: "branch_stall", 0x03: "utlb_misses"}


def hardware_stall_report(texts: list) -> dict | None:
    """the stall breakdown's six pages (dc_bench.c, stall_pages: S1): each
    event's count a frame (thousands) by line and by vertex path, and the
    paths' vertices a frame"""
    pages = [t.split() for t in texts if t.startswith("S1 ")]
    if not pages:
        return None
    report = {"lines": {}, "paths": {}, "vertices": {}, "windows": 0}
    for words in pages:
        fields = dict(w.split("=", 1) for w in words[1:] if "=" in w)
        report["scene"], report["commit"] = fields.get("s"), fields.get("c")
        report["windows"] += 1
        e0, e1 = (STALL_EVENTS.get(int(x, 16), x) for x in fields["e"].split(","))
        for item in fields.get("L", "").split("/"):
            key, _, values = item.partition(":")
            a, b = (float(v) * 1000 for v in values.split(","))
            line = report["lines"].setdefault(STALL_LINES.get(key, key), {})
            line[e0], line[e1] = a, b
        for item in fields.get("P", "").split("/"):
            key, _, values = item.partition(":")
            a, b = (float(v) * 1000 for v in values.split(","))
            path = report["paths"].setdefault(AUDIT_NAMES.get(key, key), {})
            path[e0], path[e1] = a, b
        if fields.get("V") and e0 == "cycles":
            report["vertices"] = dict(zip(AUDIT_NAMES.values(), map(float, fields["V"].split(","))))
    return report


SPLIT_PARTS = ("loop", "meshlet", "draw", "near", "rest", "begin")


def hardware_split_report(texts: list) -> dict | None:
    """the opaque paths' split's six pages (dc_bench.c, split_pages: S2):
    each path's parts' counts a frame (thousands) for the windows of cycles
    and instructions, cache stalls and cache misses, its vertices and its
    near meshlets' vertices, and the structure and objects lines"""
    pages = [t.split() for t in texts if t.startswith("S2 ")]
    if not pages:
        return None
    report = {"split": {}, "split_lines": {}, "vertices": {}, "near_vertices": {}, "pages": 0}
    for words in pages:
        fields = dict(w.split("=", 1) for w in words[1:] if "=" in w)
        report["scene"], report["commit"] = fields.get("s"), fields.get("c")
        report["pages"] += 1
        e0, e1 = (STALL_EVENTS.get(int(x, 16), x) for x in fields["e"].split(","))
        for item in filter(None, fields.get("L", "").split("/")):
            key, _, values = item.partition(":")
            a, b = (float(v) * 1000 for v in values.split(","))
            line = report["split_lines"].setdefault(STALL_LINES.get(key, key), {})
            line[e0], line[e1] = a, b
        for key in ("st", "m", "sk", "fp"):
            if key not in fields:
                continue
            path = report["split"].setdefault(AUDIT_NAMES[key], {})
            for part, values in zip(SPLIT_PARTS, fields[key].split("/")):
                a, b = (float(v) * 1000 for v in values.split(","))
                path.setdefault(part, {})[e0] = a
                path[part][e1] = b
        for item in filter(None, fields.get("V", "").split("/")):
            key, _, values = item.partition(":")
            vertices, near = map(float, values.split(","))
            report["vertices"][AUDIT_NAMES.get(key, key)] = vertices
            report["near_vertices"][AUDIT_NAMES.get(key, key)] = near
    return report


def split_print(report: dict) -> None:
    """each opaque path's parts: cycles a frame, a vertex of the path, IPC
    and the cache stalls' share"""
    print(f"{'path / part':22}{'cyc/fr':>9}{'cyc/v':>8}{'share':>7}{'IPC':>6}{'D$stl':>7}{'I$stl':>7}{'dm/v':>6}{'im/v':>6}")
    for name, parts in report["split"].items():
        vertices = report["vertices"].get(name) or 0
        total = sum(p.get("cycles", 0) for p in parts.values())
        print(f"{name:22}{total / 1e6:8.2f}M{total / vertices if vertices else 0:8.0f}"
              f"  (vertices {vertices:.0f}, near {report['near_vertices'].get(name, 0):.0f})")
        for part in SPLIT_PARTS:
            c = parts.get(part, {})
            cycles = c.get("cycles", 0)
            if not cycles:
                continue
            share = lambda k: f"{100 * c.get(k, 0) / cycles:6.1f}%"
            print(f"  {part:20}{cycles / 1e6:8.2f}M{cycles / vertices if vertices else 0:8.0f}"
                  f"{100 * cycles / total if total else 0:6.1f}%{c.get('instructions', 0) / cycles:6.2f}"
                  f"{share('dcache_stall')}{share('icache_stall')}"
                  f"{c.get('dcache_misses', 0) / vertices if vertices else 0:6.1f}"
                  f"{c.get('icache_misses', 0) / vertices if vertices else 0:6.1f}")


def stall_print(report: dict) -> None:
    """IPC, dual issue, and the stalls' share of the cycles, by line and path"""
    def row(name, c, per=None):
        cycles = c.get("cycles") or 0
        if not cycles:
            return
        share = lambda k: f"{100 * c.get(k, 0) / cycles:5.1f}%"
        ipc = c.get("instructions", 0) / cycles
        dual = c.get("dual", 0) / c["instructions"] if c.get("instructions") else 0
        extra = f" {cycles / per:7.0f} cyc/v {c.get('dcache_misses', 0) / per:5.1f} dm/v {c.get('icache_misses', 0) / per:5.1f} im/v" \
            if per else ""
        print(f"{name:13}{cycles / 1e6:7.2f}M {ipc:5.2f} {100 * dual:5.1f}% {share('dcache_stall')} {share('icache_stall')} "
              f"{share('register_stall')} {share('fpu_stall')} {share('branch_stall')}{extra}")
    print(f"{'':13}{'cyc/fr':>8} {'IPC':>5} {'dual':>6} {'D$stl':>6} {'I$stl':>6} {'reg':>6} {'fpu':>6} {'brch':>6}")
    for name, c in report["lines"].items():
        row(name, c)
    for name, c in report["paths"].items():
        # (the transparent path's and the structure kernel's stages: a vertex
        # of their path's)
        per = report["vertices"].get(name) or next((report["vertices"].get(p) for p in ("transparent", "structure")
                                                    if name.startswith(p + "_")), None)
        row("path " + name, c, per or None)


def hardware_audit_report(texts: list) -> dict | None:
    """the cycles-per-vertex audit's QR code (dc_bench.c, audit_interval: C1):
    each path's us, vertices, TA vertices and draws a frame, and its cycles
    (5 ns each) a vertex and a TA vertex"""
    words = next((t.split() for t in texts if t.startswith("C1 ")), None)
    if not words:
        return None
    report = {"audit": []}
    for word in words[1:]:
        key, _, value = word.partition("=")
        if key == "s":
            report["scene"] = value
        elif key == "c":
            report["commit"] = value
        elif key == "n":
            report["frames"] = int(value)
        elif key in AUDIT_NAMES:
            us, vertices, ta, draws = map(float, value.split(","))
            report["audit"].append({"path": AUDIT_NAMES[key], "us": us, "vertices": vertices, "ta_vertices": ta,
                                    "draws": draws,
                                    "cycles_per_vertex": round(us * 200 / vertices) if vertices else None,
                                    "cycles_per_ta_vertex": round(us * 200 / ta) if ta else None})
    return report


def audit_print(paths: list) -> None:
    print(f"{'path':14}{'us/frame':>10}{'draws':>8}{'vertices':>10}{'TA verts':>10}{'cyc/vert':>10}{'cyc/TA':>8}")
    for p in paths:
        print(f"{p['path']:14}{p['us']:10.0f}{p['draws']:8.1f}{p['vertices']:10.0f}{p['ta_vertices']:10.0f}"
              f"{p['cycles_per_vertex'] or 0:10}{p['cycles_per_ta_vertex'] or 0:8}")


def hardware_ab_report(texts: list) -> dict | None:
    """an A/B run's QR codes (dc_bench.c, ab_interval: A1, one or two) as a
    report, the windows in the run's order"""
    codes = [text.split() for text in texts if text.startswith("A1 ")]
    if not codes:
        return None
    # (the second code's windows follow the first's: the one with the
    # first baseline first)
    codes.sort(key=lambda words: not any(word.startswith("b1=") for word in words))
    report = {"ab": []}
    for word in [word for words in codes for word in words[1:]]:
        key, _, value = word.partition("=")
        if key == "s":
            report["scene"] = value
        elif key == "c":
            report["commit"] = value
        elif key == "n":
            report["window_frames"] = int(value)
        elif key in AB_NAMES:
            window = {"name": AB_NAMES[key], "key": key}
            window.update(zip(AB_KEYS, map(float, value.split(","))))
            report["ab"].append(window)
        elif key.endswith(".a") and key[:-2] in AB_NAMES:
            # (an interleaved window's baseline, over the same frames: dc_bench.c, ab_slice; it follows its window)
            partner = {"name": AB_NAMES[key[:-2]], "key": key[:-2], "side": "a", "window": len(report["ab"]) - 1}
            partner.update(zip(AB_KEYS, map(float, value.split(","))))
            report["ab"][-1]["side"] = "b"
            report["ab"][-1]["window"] = len(report["ab"]) - 1
            report["ab"].insert(len(report["ab"]) - 1, partner)
    return report
ROUTE_VIEW_SHOWN = re.compile(r"route: view (\d+) shown")


def route_fields(text: str) -> dict:
    """a route: line's fields (numbers as numbers, the rest as text)"""
    fields = {}
    for pair in text.split():
        key, _, value = pair.partition("=")
        try:
            fields[key] = float(value)
        except ValueError:
            fields[key] = value
    return fields


def measure_gallery(scene_name: str, timeout: float, name: str, strict: int = 1) -> None:
    """a weapon gallery scene: each state's screenshot copied as the program shows it stopped ("halo: gallery: STATE")
    to REPORTS/NAME-STATE.png"""
    scene = SCENES[scene_name]
    REPORTS.mkdir(parents=True, exist_ok=True)
    log = REPORTS / f"{name}.log"
    screenshot = REPORTS / f"{name}.png"
    screenshot.unlink(missing_ok=True)
    process = run_flycast(log, screenshot, False, None, scene.get("ram32", False), screenshot_seconds=1, strict=strict)
    seen, copied, text = {}, {}, ""
    try:
        deadline = time.time() + timeout
        while time.time() < deadline and process.poll() is None:
            text = log.read_text(errors="replace")
            if failure(text):
                break
            for state in scene["gallery"]:
                if state not in seen and f"halo: gallery: {state} (" in text:
                    seen[state] = time.time()
                elif state in seen and state not in copied and screenshot.exists() and \
                        screenshot.stat().st_mtime > seen[state] + 3.0:
                    shutil.copy(screenshot, REPORTS / f"{name}-{state}.png")
                    copied[state] = True
                    print(f"gallery: {state}: {REPORTS / f'{name}-{state}.png'}")
            if len(copied) == len(scene["gallery"]):
                break
            time.sleep(0.5)
        text = log.read_text(errors="replace")
    finally:
        stop(process)
    broken = failure(text)
    if broken:
        sys.exit(f"bench: {scene_name}: the program stopped: {broken} (log: {log})")
    missing = [state for state in scene["gallery"] if state not in copied]
    if missing:
        sys.exit(f"bench: {scene_name}: no screenshot for {', '.join(missing)} (log: {log})")


def measure_route(scene_name: str, timeout: float, name: str, until: str | None = None, strict: int = 1) -> dict:
    """a route scene: run to its end ("route: done"), each worst view's
    screenshot taken as the program shows it again; the report is the
    route's summary, its steps and its worst views (until: a line the log
    must show too before the last screenshot, as a sample profile's pages)"""
    scene = SCENES[scene_name]
    REPORTS.mkdir(parents=True, exist_ok=True)
    log = REPORTS / f"{name}.log"
    screenshot = REPORTS / f"{name}.png"
    for old in [screenshot, *REPORTS.glob(f"{name}-view-*.png")]:
        old.unlink(missing_ok=True)
    process = run_flycast(log, screenshot, False, None, scene.get("ram32", False), screenshot_seconds=1,
                          strict=strict)
    shots = {}
    try:
        deadline = time.time() + timeout
        while time.time() < deadline and process.poll() is None:
            text = log.read_text(errors="replace")
            if failure(text):
                break
            # (each view shown: the first screenshot written after it)
            for match in ROUTE_VIEW_SHOWN.finditer(text):
                number = int(match.group(1))
                if number not in shots:
                    shots[number] = time.time()
                elif shots[number] and screenshot.exists() and screenshot.stat().st_mtime > shots[number] + 0.5:
                    shutil.copy(screenshot, REPORTS / f"{name}-view-{number}.png")
                    shots[number] = 0
            if "route: done" in text and all(not t for t in shots.values()) and (not until or until in text):
                time.sleep(3)
                break
            time.sleep(0.5)
        text = log.read_text(errors="replace")
    finally:
        stop(process)
    broken = failure(text)
    if broken:
        sys.exit(f"bench: {scene_name}: the program stopped: {broken} (log: {log})")
    if "route: end" not in text:
        sys.exit(f"bench: {scene_name}: the route did not end within {timeout:.0f} s (log: {log})")
    report = {"scene": name, "steps": [], "worst": [], "missed": []}
    for line in text.splitlines():
        match = ROUTE_LINE.search(line)
        if not match:
            if "not done in" in line and line.startswith("route: step"):
                report["missed"].append(line.split("route: ", 1)[1].strip())
            continue
        fields = route_fields(match.group(2))
        if match.group(1) == "summary":
            report.update(fields)
        elif match.group(1).startswith("step="):
            report["steps"].append(dict(fields, step=int(match.group(1)[5:])))
        else:
            fields["rank"] = int(match.group(1)[6:])
            shot = REPORTS / f"{name}-view-{fields['rank']}.png"
            fields["screenshot"] = shot.name if shot.exists() else None
            report["worst"].append(fields)
    if strict:
        use = [(int(m.group(1)), int(m.group(2))) for m in map(STRICT_TA_LINE.search, text.splitlines()) if m]
        if use:
            report["ta_param_kb"] = round(sum(u[0] for u in use) / len(use), 1)
            report["ta_param_kb_worst"] = float(max(u[0] for u in use))
            report["ta_opb_kb"] = round(sum(u[1] for u in use) / len(use), 1)
            report["ta_opb_kb_worst"] = float(max(u[1] for u in use))
        report["strict_failures"] = strict_failures(text)
    report["commit"] = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True,
                                      text=True).stdout.strip()
    (REPORTS / f"{name}.json").write_text(json.dumps(report, indent=2) + "\n")
    route_print(report)
    return report


def route_print(report: dict) -> None:
    """the route's steps and worst views, readable (a console's report has
    fewer fields than Flycast's: what it lacks is printed as -)"""
    lines = ("tick_ms", "prep_ms", "structure_ms", "objects_ms", "effects_ms", "hud_ms", "sound_ms", "present_ms",
             "other_ms")

    def number(fields: dict, key: str, width: int = 7, decimals: int = 1) -> str:
        return f"{fields[key]:{width}.{decimals}f}" if key in fields else f"{'-':>{width}}"

    print(f"route {report.get('scene')}: {report.get('frames', 0):.0f} frames, {report.get('frame_ms', 0):.1f} ms "
          f"average, worst {report.get('worst_ms', 0):.1f} ms; over 33 ms {report.get('over33', 0):.1f}%, "
          f"over 50 {report.get('over50', 0):.1f}%, over 66 {report.get('over66', 0):.1f}%")
    print(f"  {'step':24}{'frames':>7}{'avg':>7}{'worst':>7}{'>33%':>7}{'>50%':>7}{'>66%':>7}")
    for step in report.get("steps", []):
        print(f"  {step.get('step', 0):2d} {str(step.get('name') or '-'):21}{number(step, 'frames', 7, 0)}"
              f"{number(step, 'frame_ms')}{number(step, 'worst_ms')}{number(step, 'over33')}"
              f"{number(step, 'over50')}{number(step, 'over66')}")
    names = {step.get("step"): step.get("name") for step in report.get("steps", [])}
    print("  worst views (ms; the lines at that frame, the tick per tick x ticks):")
    for view in report.get("worst", []):
        print(f"  {view.get('rank')}. frame {view.get('frame', 0):.0f} {view.get('frame_ms', 0):.1f} ms in "
              f"{names.get(view.get('step')) or 'step ' + str(view.get('step'))}"
              f"{' (vehicle)' if view.get('vehicle') else ''}: camera "
              f"{view.get('camera')} yaw {view.get('yaw', 0):.0f} pitch {view.get('pitch', 0):.0f}")
        extra = ""
        if "list_kb" in view:
            extra = f"; {view['list_kb']:.0f} KB sent, {view.get('triangles', 0):.0f} triangles"
        if "screenshot" in view:
            extra += f"; {view.get('screenshot') or 'no screenshot'}"
        print("     " + " ".join(f"{key[:-3]} {view.get(key, 0):.1f}" + (f"x{view.get('ticks', 0):.0f}"
                                                                      if key == "tick_ms" else "")
                                 for key in lines) + extra)
    for missed in report.get("missed", []):
        print(f"  {missed}")


def compare(report: dict, baseline: dict | None) -> bool:
    regressed = False
    print(f"{'':16}{'now':>10}{'baseline':>10}")
    for key in sorted(k for k in report if isinstance(report[k], float)):
        now = report[key]
        before = baseline.get(key) if baseline else None
        mark = ""
        if before is not None and key in TIMINGS and before > 0 and now > before * (1 + TOLERANCE) and now - before > 1.0:
            mark = "  REGRESSION"
            regressed = True
        elif before is not None and key in TIMINGS and now < before * (1 - TOLERANCE):
            mark = "  better"
        print(f"{key:16}{now:10.1f}{'' if before is None else f'{before:10.1f}':>10}{mark}")
    return not regressed


def profile(scene_name: str, timeout: float, callers: list | None = None) -> None:
    scene = SCENES[scene_name]
    REPORTS.mkdir(parents=True, exist_ok=True)
    log = REPORTS / f"{scene_name}-profile.log"
    samples = REPORTS / f"{scene_name}-profile.txt"
    process = run_flycast(log, None, True, samples, scene.get("ram32", False),
                          function_ranges(callers) if callers else None)
    try:
        if not wait_for(log, process, lambda text: scene["ready"] in text or failure(text), timeout):
            sys.exit(f"bench: {scene_name}: the scene did not begin within {timeout:.0f} s (log: {log})")
        time.sleep(120)
        earlier = REPORTS / f"{scene_name}-profile-start.txt"
        shutil.copy(samples, earlier)
        time.sleep(240)
        later = REPORTS / f"{scene_name}-profile-end.txt"
        shutil.copy(samples, later)
    finally:
        stop(process)
    subprocess.run([sys.executable, str(ROOT / "dreamcast/tools/profile_report.py"), str(BUILD / "halo.elf"),
                    str(later), str(earlier), "40"], check=False)


# --cache-model: the SH-4 timing model in the local Flycast's interpreter
# (dreamcast/tools/flycast/README.md, "The SH-4 timing model";
# an internal note) and its replay of a trace
CACHE_MODEL_SOURCE = ROOT / "dreamcast/tools/sh4_cache_model.cpp"
CACHE_MODEL = ROOT / "build/tools/sh4_cache_model"
# (the trace's marks: the functions the stall breakdown charges its
# counters at, dc_bench.c; sh4_cache_model.cpp's numbers)
CACHE_MODEL_MARKS = {"dc_bench_line_enter": 1, "dc_bench_line_leave": 2, "dc_audit_begin": 4, "dc_audit_end": 5,
                     "render_player_frame": 6}
STALL_SERIAL = re.compile(r"stall: window=\d+ (\w+)=([\d.]+) (\w+)=([\d.]+) (line|path)=(\w+)")


def elf_symbols(elf: Path, names: list) -> dict:
    """the addresses of these functions in an ELF, by name"""
    nm = Path.home() / "toolchains/dc/sh-elf/bin/sh-elf-nm"
    found = {}
    for line in subprocess.run([str(nm), str(elf)], capture_output=True, text=True).stdout.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in "tTwW" and parts[2].lstrip("_") in names:
            found[parts[2].lstrip("_")] = int(parts[0], 16)
    return found


def cache_model_tool() -> Path:
    """the replay (sh4_cache_model.cpp), built against the Flycast the
    model's header is in, when either is newer than it"""
    # (the checkout above the binary: build/Flycast.app/Contents/MacOS/Flycast on the Mac, build/flycast on Linux)
    tree = next((d for d in FLYCAST.parents if (d / "core/hw/sh4").is_dir() and (d / "CMakeLists.txt").is_file()),
                FLYCAST.parents[-1])
    header = tree / "core/hw/sh4/halo_sh4_model.h"
    if not header.exists():
        sys.exit(f"bench: no {header}: the Flycast at {FLYCAST} lacks the timing model (its README)")
    if not CACHE_MODEL.exists() or CACHE_MODEL.stat().st_mtime < max(header.stat().st_mtime,
                                                                       CACHE_MODEL_SOURCE.stat().st_mtime):
        CACHE_MODEL.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["c++", "-O2", "-std=c++17", "-I", str(header.parent), str(CACHE_MODEL_SOURCE), "-o",
                        str(CACHE_MODEL)], check=True)
    return CACHE_MODEL


def cache_model(scene_name: str, name: str, timeout: float, frames: int, disc_dir: Path | None = None,
                params: dict | None = None) -> dict:
    """the scene in the interpreter with the SH-4 timing model: the emulated
    CPU runs on the model's cycles, so the bench lines (and an A/B disc's
    windows, a --stalls build's stall lines) read console-like time; and
    `frames` frames of it traced through the replay, each line's and path's
    stalls. disc_dir: a filed disc (build/hardware/SHA/SCENE: its halo.cdi
    and halo.elf) in place of the scene's own"""
    scene = SCENES[scene_name]
    elf = (disc_dir or BUILD) / "halo.elf"
    disc = disc_dir / "halo.cdi" if disc_dir else DISC
    tool = cache_model_tool()
    found = elf_symbols(elf, list(CACHE_MODEL_MARKS) + ["dc_bench_frame"])
    if "dc_bench_frame" not in found:
        sys.exit(f"bench: no dc_bench_frame in {elf}")
    REPORTS.mkdir(parents=True, exist_ok=True)
    log = REPORTS / f"{name}-cache-model.log"
    fifo = REPORTS / f"{name}-cache-model.trace"
    request = REPORTS / f"{name}-cache-model.go"
    out = REPORTS / f"{name}-cache-model.json"
    for path in (fifo, request):
        if path.exists():
            path.unlink()
    os.mkfifo(fifo)
    env = {"HALO_CACHE_MODEL": "1", "HALO_TRACE": str(fifo), "HALO_TRACE_REQUEST": str(request),
           "HALO_TRACE_FRAMES": str(frames), "HALO_TRACE_FRAME_PC": f"{found['dc_bench_frame']:x}",
           "HALO_TRACE_MARKS": ",".join(f"{found[n]:x}:{i}" for n, i in CACHE_MODEL_MARKS.items() if n in found)}
    env.update({f"HALO_CM_{k.upper()}": str(v) for k, v in (params or {}).items()})
    replay_env = dict(os.environ, **env)
    started = time.time()
    # (HALO_TRACE_SAVE=FILE keeps the trace; HALO_REPLAY_ARGS="--jumps F ..." goes to the replay: a code order's
    # input, an internal note, the trace-ordered link)
    saved, replay_args = os.environ.get("HALO_TRACE_SAVE"), os.environ.get("HALO_REPLAY_ARGS", "")
    if saved or replay_args:
        replay = subprocess.Popen(f'cat "{fifo}" | {f"tee \"{saved}\" |" if saved else ""} "{tool}" - {replay_args}',
                                  shell=True, stdout=out.open("w"), env=replay_env)
    else:
        replay = subprocess.Popen([str(tool), str(fifo)], stdout=out.open("w"), env=replay_env)
    process = run_flycast(log, None, True, None, scene.get("ram32", False), strict=1, extra_env=env, disc=disc)
    until = scene.get("until")
    try:
        def lines_after_ready(text: str) -> list:
            if scene["ready"] not in text:
                return []
            after = text.split(scene["ready"], 1)[1]
            return [m.group(1) for m in map(BENCH_LINE.search, guest_lines(after)) if m]

        # (the trace once the warm-up is over; the bench lines as the scene's)
        if not wait_for(log, process, lambda text: failure(text) or len(lines_after_ready(text)) >= scene["warmup"],
                        timeout):
            sys.exit(f"bench: {name}: the model's run did not reach its scene within {timeout:.0f} s (log: {log})")
        request.touch()
        deadline = time.time() + timeout
        while replay.poll() is None and time.time() < deadline and process.poll() is None:
            time.sleep(2)
        traced = time.time()
        wait_for(log, process, lambda text: failure(text) or (len(lines_after_ready(text)) >= scene["warmup"] + scene["lines"]
                 and (not until or until in text)), timeout)
        text = log.read_text(errors="replace")
        broken = failure(text)
        if broken:
            sys.exit(f"bench: {name}: the program stopped in the model's run: {broken} (log: {log})")
    finally:
        stop(process)
        if replay.poll() is None:
            replay.kill()
        fifo.unlink(missing_ok=True)
        request.unlink(missing_ok=True)
    text = log.read_text(errors="replace")
    samples = [parse_fields(line) for line in lines_after_ready(text)[scene["warmup"]:scene["warmup"] + scene["lines"]]]
    report = {"scene": name, "seconds": round(time.time() - started), "trace_seconds": round(traced - started)}
    if samples:
        keys = sorted(set().union(*samples))
        report["bench"] = {k: round(sum(x.get(k, 0.0) for x in samples) / len(samples), 2) for k in keys if k != "frame"}
    try:
        report["replay"] = json.loads(out.read_text())
    except (json.JSONDecodeError, OSError):
        report["replay"] = None
    windows = [route_fields(m.group(1)) for m in map(AB_LINE.search, text.splitlines()) if m]
    if windows:
        report["ab"] = windows
    # (a --stalls build's own breakdown, its counters the model's)
    stalls = {"lines": {}, "paths": {}}
    for m in map(STALL_SERIAL.search, text.splitlines()):
        if m:
            entry = stalls["lines" if m.group(5) == "line" else "paths"].setdefault(m.group(6), {})
            entry[m.group(1)], entry[m.group(3)] = float(m.group(2)), float(m.group(4))
    if stalls["lines"]:
        report["stalls"] = stalls
    (REPORTS / f"{name}-cache-model-report.json").write_text(json.dumps(report, indent=2) + "\n")
    return report


def cache_model_print(report: dict, flycast: dict | None, console: dict | None) -> None:
    """the bench lines: Flycast's, the model's and the console's last; then
    the replay's stalls by line and path (stall_print's columns)"""
    bench = report.get("bench", {})
    print(f"{'line':16}{'Flycast':>10}{'model':>10}{'console':>10}")
    for key in TIMINGS:
        values = [d.get(key) if d else None for d in (flycast, bench, console)]
        if all(v is None for v in values):
            continue
        print(f"{key:16}" + "".join(f"{v:10.1f}" if isinstance(v, (int, float)) else f"{'':>10}" for v in values))
    if report.get("ab"):
        print("the model's A/B windows:")
        ab_print(report["ab"])
    replay = report.get("replay")
    if replay:
        print(f"the model's stalls a frame ({replay['frames']} frames traced):")
        stall_print({"lines": replay["lines"], "paths": {k: v for k, v in replay["paths"].items() if v.get("cycles")},
                     "vertices": {}})
    if report.get("stalls"):
        print("the game's own stall breakdown, counted by the model:")
        stall_print({"lines": report["stalls"]["lines"], "paths": report["stalls"]["paths"], "vertices": {}})
    print(f"(the model's run: {report['seconds']} s, its trace done at {report['trace_seconds']} s)")


HARDWARE_BASELINES = ROOT / "dreamcast/bench/hardware.json"
QR_DECODER_SOURCE = ROOT / "dreamcast/tools/qr_decode.swift"
QR_DECODER = ROOT / "build/tools/qr_decode"
# the QR code's keys (dc_bench.c's q_keys and its last fields) and the bench
# line's names for them
# the phase timers' QR code's keys (dc_phase_timers.c's phase_keys)
PHASE_KEYS = {
    "gtu": "game_time_update", "gt": "game_tick", "ou": "objects_update", "eu": "effects_update",
    "geu": "game_engine_update", "du": "director_update", "obu": "observer_update", "hu": "hud_update",
    "iu": "input_update", "ui": "process_ui_widgets", "sr": "sound_render", "rf": "render_frame",
    "ro": "render_objects", "sl": "structure_render_lightmaps", "pf": "main_present_frame", "uu": "unit_update",
    "bu": "biped_update", "wu": "weapon_update", "itu": "item_update",
}
HARDWARE_KEYS = {
    "f": "frame_ms", "w": "worst_ms", "t": "tick_ms", "n": "ticks", "p": "prep_ms", "st": "structure_ms",
    "o": "objects_ms", "e": "effects_ms", "h": "hud_ms", "so": "sound_ms", "pr": "present_ms", "id": "idle_ms", "x": "other_ms",
    "tm": "timers_ms", "rp": "report_ms", "pv": "pvr_wait_ms", "ta": "list_kb", "tri": "triangles",
    # (the PVR's render, KOS's statistics: a console's, as Flycast's is not timed)
    "rn": "render_ms",
    "rf": "textures_refused", "rd": "passes_refused",
    "ld": "load_ms", "ns": "clock_ns", "hf": "heap_free_kb", "vf": "vram_free_kb", "lv": "level", "fr": "frame", "i": "samples",
}


def qr_texts(image: Path) -> list:
    """the QR codes' texts in an image (a PNG, JPEG or HEIC photo)"""
    if not QR_DECODER.exists() or QR_DECODER.stat().st_mtime < QR_DECODER_SOURCE.stat().st_mtime:
        QR_DECODER.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["swiftc", "-O", str(QR_DECODER_SOURCE), "-o", str(QR_DECODER)], check=True)
    if image.suffix.lower() in (".heic", ".heif"):
        converted = REPORTS / f"{image.stem}.png"
        REPORTS.mkdir(parents=True, exist_ok=True)
        subprocess.run(["sips", "-s", "format", "png", str(image), "--out", str(converted)], check=True,
                       capture_output=True)
        image = converted
    result = subprocess.run([str(QR_DECODER), str(image)], capture_output=True, text=True)
    return [line for line in result.stdout.splitlines() if line.strip()]


def hardware_phases(text: str) -> dict | None:
    """a phase timers' QR code (dc_phase_timers.c, H3): its commit, frame and
    each phase's ms a frame"""
    words = text.split()
    if not words or words[0] != "H3":
        return None
    fields = dict(word.split("=", 1) for word in words[1:] if "=" in word)
    return {"commit": fields.pop("c", None), "frame": int(fields.pop("fr", 0)),
            "phases": {PHASE_KEYS.get(key, key): float(value) for key, value in fields.items()}}


def profile_elf(scene: str, commit: str) -> Path | None:
    """the halo.elf a hardware disc was made from (build/hardware/<sha>/SCENE/)"""
    for folder in sorted((ROOT / "build/hardware").glob("*")):
        if commit and (commit.startswith(folder.name) or folder.name.startswith(commit)):
            if (folder / scene / "halo.elf").exists():
                return folder / scene / "halo.elf"
    return None


NET_QR_KEYS = {"nt": "net_ms", "up": "net_up_kbs", "dn": "net_down_kbs", "rt": "net_round_trip_ms",
               "sc": "net_scores"}
# (phase ONE-B, items 2 and 5: totals since the start, dc_kos_net_qr. rx: the adapter's ring full; sk=RX,WQ: the
# network threads' deepest stacks, bytes; eb=BACK/SENT: the TCP echo test's records)


def hardware_report(text: str) -> dict | None:
    """the QR code's text (dc_bench.c, qr_report) as a bench report"""
    words = text.split()
    if not words or words[0] != "H1":
        return None
    report = {}
    for word in words[1:]:
        key, _, value = word.partition("=")
        if key == "s":
            report["scene"] = value
        elif key == "c":
            report["commit"] = value
        elif key in HARDWARE_KEYS:
            report[HARDWARE_KEYS[key]] = int(value) if key in ("i", "fr", "lv", "ns", "hf", "vf", "rf", "rd", "ld") else float(value)
        # (the network disc's net line and scores, LAN M2: dc_kos_net_qr, network_test_scores)
        elif key in NET_QR_KEYS:
            report[NET_QR_KEYS[key]] = value if key == "sc" else float(value)
        elif key == "rx":
            report["net_rx_full"] = int(value)
        elif key == "sk":
            receive, _, queue = value.partition(",")
            report["net_stack_rx"], report["net_stack_wq"] = int(receive), int(queue or 0)
        elif key == "eb":
            back, _, sent = value.partition("/")
            report["tcp_echo_back"], report["tcp_echo_sent"] = int(back), int(sent or 0)
    report["unaccounted_ms"] = round(unaccounted(report), 2)
    return report


# the route's QR codes (dc_bench.c, route_qr): R1's keys, and V1's fields
ROUTE_KEYS = {
    "fr": "frame", "n": "frames", "f": "frame_ms", "w": "worst_ms", "o3": "over33", "o5": "over50", "o6": "over66",
    "t": "tick_ms", "tn": "ticks", "p": "prep_ms", "st": "structure_ms", "o": "objects_ms", "e": "effects_ms",
    "h": "hud_ms", "so": "sound_ms", "pr": "present_ms", "x": "other_ms", "hm": "heap_min_kb", "vf": "vram_free_kb",
}
ROUTE_VIEW_LINES = ("prep_ms", "structure_ms", "objects_ms", "effects_ms", "hud_ms", "sound_ms", "present_ms",
                    "other_ms")


def hardware_route_report(texts: list) -> dict | None:
    """a route's two QR codes (R1, the summary; V1, the worst views) as a
    route report"""
    summary = next((t for t in texts if t.startswith("R1 ")), None)
    if not summary:
        return None
    report = {"steps": [], "worst": []}
    for word in summary.split()[1:]:
        key, _, value = word.partition("=")
        if key == "s":
            report["scene"] = value
        elif key == "c":
            report["commit"] = value
        elif key == "g":
            # (7cc315d's discs: each step's share over 66 alone)
            report["steps"] = [{"step": index, "over66": float(share)} for index, share in enumerate(value.split("/"))
                               if share]
        elif key == "q":
            # (each step: "." with no frames, else its average ms and shares
            # over 50 and 66 %, two base-36 digits each)
            at, index = 0, 0
            while at < len(value):
                if value[at] == ".":
                    at += 1
                else:
                    digits = [int(value[at + i:at + i + 2], 36) for i in (0, 2, 4)]
                    report["steps"].append({"step": index, "frame_ms": float(digits[0]), "over50": float(digits[1]),
                                            "over66": float(digits[2])})
                    at += 6
                index += 1
        elif key in ROUTE_KEYS:
            report[ROUTE_KEYS[key]] = float(value)
    views = next((t for t in texts if t.startswith("V1 ")), None)
    for rank, word in enumerate((views or "").split()[2:], 1):
        parts = word.split(":")
        if len(parts) != 8:
            continue
        frame, ms, camera, angles, step, vehicle, tick, lines = parts
        tick_ms, ticks = tick.split(",")
        yaw, pitch = angles.split(",")
        view = {"rank": rank, "frame": float(frame), "frame_ms": float(ms), "camera": camera, "yaw": float(yaw),
                "pitch": float(pitch), "step": int(step), "vehicle": float(vehicle), "tick_ms": float(tick_ms),
                "ticks": float(ticks)}
        view.update(zip(ROUTE_VIEW_LINES, map(float, lines.split(","))))
        report["worst"].append(view)
    if not views:
        report["views_missing"] = True
    # (the steps' names, which the code has no room for: the same scene's
    # Flycast report, by step number)
    names = {}
    for local in (REPORTS / f"{report.get('scene')}.json", REPORTS / f"{report.get('scene')}-hardware-build.json"):
        if local.exists():
            names.update({step.get("step"): step.get("name") for step in json.loads(local.read_text()).get("steps", [])})
    for step in report["steps"]:
        if step["step"] in names:
            step["name"] = names[step["step"]]
    return report


def vertex_floor_words(texts: list) -> dict:
    """a --vertex-floor disc's V1 pages as one dict (commit, pages, words)"""
    words, pages = {}, set()
    for text in texts:
        if not text.startswith("V1 "):
            continue
        for item in text.split()[1:]:
            key, _, value = item.partition("=")
            if key == "c":
                words["commit"] = value
            elif key == "p":
                pages.add(value.split("/")[0])
                words["pages"] = int(value.split("/")[1])
            else:
                words[key] = float(value)
    if words:
        words["pages_read"] = len(pages)
    return words


def vertex_floor_print(words: dict) -> None:
    """cycles a vertex and a TA vertex by window and set (dc_vertex_floor.c)"""
    print(f"vertex floor at {words.get('commit')}: {words.get('pages_read')} of {words.get('pages')} pages, "
          f"counters {'on' if words.get('pc') else 'off (TMU)'}, check {words.get('ok')} wrong, "
          f"{words.get('fx')} command words")
    for s in "SFC":
        n = words.get(f"{s}n")
        print(f"  {s}: {words.get(f'{s}v', 0):.0f} vertices, {n} TA vertices a vertex, "
              f"{words.get(f'{s}r')} triangles drawn a vertex, inside {words.get(f'{s}i')}")
        for w in "abcde":
            c = words.get(f"{w}{s}c")
            if c is None:
                continue
            extra = " ".join(f"{k}={words[f'{w}{s}{k}']}" for k in "ipsmtwed" if f"{w}{s}{k}" in words)
            print(f"    {w}: {c} cycles a vertex, {c / n if n else 0:.1f} a TA vertex  {extra}")


def log_qr_texts(log: Path) -> list:
    """the QR codes a --dcload-console build sent to the console as 'qr: SLOT TEXT' lines (dc_perf_overlay.c):
    what a photo of the screen at the log's end would show, the last text of each slot"""
    last = {}
    for line in log.read_text(errors="replace").splitlines():
        found = re.search(r"(?:^|\s)qr: (\d+) (\S.*?)\s*$", line)
        if found:
            last[int(found.group(1))] = found.group(2)
    return [last[slot] for slot in sorted(last)]


def hardware(photos: list, logs: list | None = None) -> bool:
    """each photo's QR code (or each console log's 'qr:' lines) read, compared with its scene's last hardware
    run, and added to hardware.json"""
    baselines = json.loads(HARDWARE_BASELINES.read_text()) if HARDWARE_BASELINES.exists() else {}
    runs = baselines.setdefault("runs", {})
    ok = True
    pages = []
    sources = [(photo, qr_texts(photo)) for photo in photos or []] + [(log, log_qr_texts(log)) for log in logs or []]
    for photo, texts in sources:
        # (a --microbench disc's M1 pages: the console's costs in cycles)
        bench_words = {}
        for text in texts:
            if text.startswith("M1 "):
                for item in text.split()[1:]:
                    key, _, value = item.partition("=")
                    if key not in ("c", "p"):
                        bench_words[key] = float(value)
                    elif key == "c":
                        bench_words["commit"] = value
        if bench_words:
            print(f"{photo.name}: microbench {json.dumps(bench_words)}")
            baselines.setdefault("microbench", []).append(dict(bench_words, photo=photo.name))
        # (a --vertex-floor disc's V1 pages: phase N13's loops, cycles a vertex)
        floor = vertex_floor_words(texts)
        if floor:
            vertex_floor_print(floor)
            baselines.setdefault("vertex_floor", []).append(dict(floor, photo=photo.name))
            continue
        pages += [text for text in texts if text.startswith("H2 ")]
        reports = ([r for r in [hardware_route_report(texts)] if r] or [r for r in [hardware_ab_report(texts)] if r]
                   or [r for r in [hardware_audit_report(texts)] if r] or [r for r in [hardware_split_report(texts)] if r]
                   or [r for r in [hardware_stall_report(texts)] if r]
                   or [r for r in map(hardware_report, texts) if r])
        phases = [p for p in map(hardware_phases, texts) if p]
        if pages and not reports:
            print(f"{photo.name}: {sum(t.startswith('H2 ') for t in texts)} sample profile page(s)")
            continue
        if not reports:
            print(f"{photo}: no bench QR code found ({len(texts)} code(s) read)")
            ok = False
            continue
        report = reports[0]
        for phase in phases:
            if phase["commit"] == report.get("commit"):
                report["phases"] = phase["phases"]
        report["photo"] = photo.name
        report["read"] = time.strftime("%Y-%m-%d %H:%M")
        scene = report.get("scene", "-")
        print(f"{photo.name}: {scene} at {report.get('commit')}, frame {report.get('frame')}")
        previous = runs.get(scene, [])
        if "ab" in report:
            ab_print(report["ab"])
        elif "audit" in report:
            audit_print(report["audit"])
        elif "split" in report:
            split_print(report)
        elif "lines" in report and "paths" in report:
            stall_print(report)
        else:
            ok = compare(report, previous[-1] if previous else None) and ok
        if "worst" in report:
            route_print(report)
        # (the same frame of the same build read again replaces it)
        previous = [r for r in previous if (r.get("commit"), r.get("frame")) != (report.get("commit"), report.get("frame"))]
        runs[scene] = previous + [report]
        (REPORTS / f"hardware-{scene}.json").parent.mkdir(parents=True, exist_ok=True)
        (REPORTS / f"hardware-{scene}.json").write_text(json.dumps(report, indent=2) + "\n")
    if pages:
        ok = hardware_profile(pages, baselines) and ok
    baselines.setdefault("comment", "Bench runs on the console, read from the perf overlay's QR code (bench.py hardware "
                                    "--photo FILE), by scene, oldest first. Each is the average of the last five bench "
                                    "lines on the screen when the photo was taken.")
    HARDWARE_BASELINES.write_text(json.dumps(baselines, indent=2) + "\n")
    print(f"hardware runs: {HARDWARE_BASELINES}")
    return ok


def hardware_profile(pages: list, baselines: dict) -> bool:
    """a sample profile's pages (dc_sample_profile.c, H2), named from the
    disc's halo.elf, printed and kept in hardware.json's profiles"""
    sys.path.insert(0, str(ROOT / "dreamcast/tools"))
    import profile_symbols
    words = pages[0].split()
    fields = dict(word.split("=", 1) for word in words[1:4] if "=" in word)
    scene, commit = fields.get("s", "-"), fields.get("c", "")
    elf = profile_elf(scene, commit)
    if not elf:
        print(f"sample profile: no build/hardware/{commit}/{scene}/halo.elf to name its functions")
        return False
    report = profile_symbols.read(elf, pages)
    profile_symbols.print_report(report)
    total = words[3].split("/")[-1] if words[3].startswith("p=") else "?"
    if str(len(report["pages"])) != total:
        print(f"sample profile: {len(report['pages'])} of {total} pages read: photograph the rest")
    report["read"] = time.strftime("%Y-%m-%d %H:%M")
    profiles = baselines.setdefault("profiles", {}).setdefault(scene, [])
    profiles[:] = [p for p in profiles if p.get("commit") != commit] + [report]
    return True


# (phase OP1: the one program, build.py --one-program, an internal note: split screen, System Link and
# Dreamcast Live in one program, in its own build directory. one-MAP and one-MAP-4p are the spawn in split screen
# (1 and 4 views; one-bloodgulch-4p-ctf the measured CTF scene); one-MAP-net-host, -long and -soak the scripted host
# of a CTF game in System Link (run with --adapter: Flycast's broadband adapter up); one-switches the gate's mode
# switches: 20 games, System Link and split screen (2 views) in turn, each 20 s, back to the main menu between, the
# heap logged in the menus and at each spawn ("one program: ..."), and one-restart the forced restart into System Link)
ONE_PROGRAM_BUILD = "build/dreamcast-one"


def one_program_scene(scene: dict) -> dict:
    """the scene in the one program: its build's arguments with --one-program for --network-mp (or added)"""
    args = scene["build_args"].replace("--network-mp", "--one-program")
    if "--one-program" not in args.split():
        args += " --one-program"
    return dict(scene, build_args=args, build_dir=ONE_PROGRAM_BUILD)


SCENES.update({
    **{f"one-{m}{views}": one_program_scene(mp_scene(m, players=players))
       for m in MP_MAPS for views, players in (("", 1), ("-2p", 2), ("-4p", 4))},
    "one-bloodgulch-4p-ctf": one_program_scene(SCENES["bloodgulch-4p-ctf"]),
    # (phase MX's heap census: the 4-player fight, ring at the spawn, in the one program: the heap floor's own reading,
    # the project plan section 4)
    **{f"one-{m}-4p-fight": one_program_scene(SCENES[f"{m}-4p-fight"]) for m in MP_MAPS},
    "one-bloodgulch-2p-ctf": one_program_scene(SCENES["bloodgulch-2p-ctf"]),
    # (phase SD, an internal note: the 2-view fight in the one program held for many minutes, the
    # sound's "aica: channels=" report every few seconds; HALO_AUDIO_WAV=FILE in bench.py's environment writes Flycast's
    # mixed sound out (halo-flycast.patch) for dreamcast/tools/sound_wav_census.py)
    "one-bloodgulch-2p-fight-long": dict(one_program_scene(SCENES["bloodgulch-2p-fight"]), lines=400),
    # (... and the playtest's own game: 1v1 Slayer on Wizard, the fight's ring at the first player's spawn)
    "one-wizard-2p-fight-long": dict(one_program_scene(with_build_args(
        mp_scene("wizard", players=2), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype slayer")),
        warmup=5, lines=400),
    **{f"one-{m}-net-host{kind}": one_program_scene(SCENES[f"{m}-net-host{kind}"])
       for m in MP_MAPS for kind in ("", "-long", "-soak")},
    # (phase HPB: the scripted host with HV's sets by piece, the network host's heap)
    **{f"one-{m}-net-host{kind}": one_program_scene(SCENES[f"{m}-net-host{kind}"])
       for m in ("prisoner", "damnation", "hangemhigh", "boardingaction") for kind in ("-hvp", "-hvp-off")},
    "one-switches": dict(
        with_build_args(one_program_scene(net_host_scene("bloodgulch")), "--test-game-seconds 20"),
        network=net_host_scene("bloodgulch")["network"] +
                "debug.one_program_switches = 20\ndebug.one_program_split_players = 2\n",
        ready="switches done", warmup=0, lines=1),
    # (phase TB's check 1: the 13 maps by the playtest's next map, twice, the menus between rounds, 4 views fighting:
    # a block of a map's arena still held at its unload is a strict failure, "halo: TAG TAIL:")
    "one-maploop-4p": dict(
        one_program_scene(mp_scene("bloodgulch", players=4)),
        maps=["maps/ui.map"] + [f"maps/{m}.map" for m in MP_MAPS],
        build_args=one_program_scene(mp_scene("bloodgulch", players=4))["build_args"] +
                   " --playtest --test-map-loop 2 --test-fight 1 --test-fight-at-spawn",
        ready="map loop: done", warmup=0, lines=1),
    "one-restart": dict(
        one_program_scene(net_host_scene("bloodgulch")),
        network=net_host_scene("bloodgulch")["network"] + "debug.one_program_restart = 1\n"),
    # (... and at boot, before the game starts anything: the exec's own working apart from the running game's state)
    "one-restart-boot": dict(
        one_program_scene(net_host_scene("bloodgulch")),
        network=net_host_scene("bloodgulch")["network"] + "debug.one_program_restart = 2\n"),
    # (phase OP2: the one program booted to the game's own main menu, for input_test.py's onemenu tests; with
    # --adapter Flycast's broadband adapter is up (the network items shown, System Link and Dreamcast Live enter
    # their modes), without it none is (the items greyed). Blood Gulch and Carousel on the disc)
    "one-menu": dict(one_program_scene(net_host_scene("bloodgulch")), network="", ready="starting main menu music"),
    # (... with an address typed before (network.broadcast), for the join by IP walk)
    "one-menu-address": dict(one_program_scene(SCENES["net-menu-address"])),
    # (LAN M3: the W5500 console hosting a Dreamcast Live CTF game through the Mac's relay, 1-on-1 against a Flycast joiner
    # (dreamcast/tools/m3_peer.py), the receive thread and the game's poll alternating (debug.w5500_ab net lines a window:
    # thread, poll, thread, poll, thread). A dcload program: dcload_run.py --scene one-m3-live-host --build-args
    # "--w5500-only --w5500-poll --dcload-frames 16000"; its maps_hash.txt (the joiner disc's) comes from /pc)
    "one-m3-live-host": dict(
        one_program_scene(net_host_scene("bloodgulch")),
        network='debug.network_test = "online:host:bloodgulch:ctf"\ndebug.network_test_start = 30.0\n'
                "debug.network_test_players = 2\n" + NET_LAN_PLAY +
                'network.live_server = "192.0.2.101:5155"\ndebug.w5500_ab = 6\n',
        ready="network test: starting the game"),
    # (task SPP: the console joining a Dreamcast Live CTF game over PPP on its serial port (the coder's cable, the W5500
    # unplugged), at network.serial_ppp's rate; the host a Flycast on this Mac (live_test.py --host-only --lobby N, its
    # relay on 5156), the far side serial_ppp_peer.py on the cable. A dcload program: dcload_run.py --scene
    # one-spp-live-join[-115200]; an internal note)
    **{f"one-spp-live-join{suffix}": dict(
        with_build_args(one_program_scene(net_host_scene("bloodgulch")), "--serial-ppp"),
        maps=["maps/ui.map", "maps/carousel.map", "maps/bloodgulch.map", "maps/damnation.map", "maps/sidewinder.map"],
        network='debug.network_test = "online:join"\n' + NET_LAN_PLAY +
                f'network.live_server = "192.0.2.101:5156"\nnetwork.serial_ppp = {rate}\n',
        ready="local machine is loaded & ready to play", lines=60)
       for suffix, rate in (("", 1562500), ("-115200", 115200))},
    # (phase R2: the menus with Dreamcast Live's server on this Mac's LAN address (live_test.py runs it), for
    # input_test.py's onelive; the maps live_test.py's discs have, so that both consoles' maps hash the same)
    "one-menu-live": dict(one_program_scene(net_host_scene("bloodgulch")),
                          maps=["maps/ui.map", "maps/carousel.map", "maps/bloodgulch.map", "maps/damnation.map",
                                "maps/sidewinder.map"],
                          network='network.live_server = "192.0.2.101:5156"\n', ready="starting main menu music"),
})

# (the CTF and fight scenes' players start at pinned places, 2026-11-21: `--test-spawn-seed`, game/players.c. The starting
# location pick reads the game's global random seed, which every earlier draw moves (the swaying trees' animation
# permutations among them), so a map with other objects or a binary with other timing put the four players in other
# rooms: beavercreek-4p-ctf read 3,499 triangles and 6,653 with --trim-static-sway off and on. A scene that plays CTF or
# the fight takes the seed; a play disc's scene (play_build.py's "play": no --playtest-gametype, no --test-fight) never
# does. TEST_SPAWN_SEED=off leaves it out, for a look at the game's own picks; the seed is part of the scene's build
# arguments, so a baseline of the scene is taken with it.)
SPAWN_SEED = 0xDEADBEEF
if os.environ.get("TEST_SPAWN_SEED", "") != "off":
    for _scene in SCENES.values():
        if _scene and ("--playtest-gametype" in _scene.get("build_args", "") or "--test-fight" in _scene.get("build_args", "")) \
                and "--test-spawn-seed" not in _scene["build_args"]:
            _scene["build_args"] += f" --test-spawn-seed {SPAWN_SEED:#x}"

# (the CTF, game type, fight and stress scenes' players carry one loadout, 2026-11-26, phase FL, user: "We should only be
# comparing fight scenes that use the same loadouts. Same with spawn measurements": `--bench-loadout default`, the assault
# rifle, the pistol, 2 frag, no plasma, at every spawn and respawn (game_engine.c), whatever the map's starting profile or
# the game type give; before it, Wizard's fights fired the shotgun (15 decals a shot) and the others' the rifle or a pistol.
# A scene takes it with its game type or its fight; one that names a weapon of its own (--test-weapon*, --test-census,
# --test-gallery), a loadout or none, or is a network or shipping program, does not. BENCH_LOADOUT=off leaves it out (the
# map's own weapons, as before this phase), BENCH_LOADOUT=NAME another named loadout (build.py --bench-loadout's); it is
# part of the scene's build arguments, so a baseline of the scene is taken with it. A play disc's scene never takes it
# (no --playtest-gametype, no --test-fight).)
# (phase FL: the 1-view fight scenes (MAP-fight) ran at one tick a frame (N56's --test-fight-one-tick); the game's fight
# target at one view is 37 ms, 1.11 ticks, which main.c's pinned frame now gives them (--test-fight-two-ticks and
# --test-fight-one-tick keep N40's and N56's fights). FIGHT_TICKS=old leaves the one tick.)
if os.environ.get("FIGHT_TICKS", "") != "old":
    for _name in [f"{m}-fight" for m in MP_MAPS]:
        if _name in SCENES:
            SCENES[_name]["build_args"] = SCENES[_name]["build_args"].replace(" --test-fight-one-tick", "")

# (phase FL, 2026-11-26, user: "standardize the fight distance across maps": every fight scene's formation at its map's spot, by
# the one rule of an internal note (dreamcast/bench/fight_spots.json: the results of MAP-fight-spot, made by
# tools/fight_spots_table.py; a spot for 3-4 views (the ring, or a hall's rectangle) and one for 1-2 views (two opposite slots)): the
# scene's `--test-fight-at-spawn` (the first player's place) or Blood Gulch's built-in middle becomes `--test-fight-at X,Y,Z`.
# A scene with its own --test-fight-at (the census's) keeps it. FIGHT_SPOTS=off leaves the old places.)
FIGHT_SPOTS_FILE = Path(__file__).resolve().parents[1] / "bench" / "fight_spots.json"
if os.environ.get("FIGHT_SPOTS", "") != "off" and FIGHT_SPOTS_FILE.exists():
    _spots = json.loads(FIGHT_SPOTS_FILE.read_text())
    for _scene in SCENES.values():
        _args = _scene.get("build_args", "") if _scene else ""
        _name = next((m[len("maps/"):-len(".map")] for m in (_scene.get("maps", []) if _scene else []) if m != "maps/ui.map"), "")
        _views = re.search(r"set player_spawn_count (\d)", _scene.get("init", "")) if _scene else None
        _entry = _spots.get(_name, {}).get("two" if int(_views.group(1) if _views else 1) <= 2 else "four", {})
        if re.search(r"--test-fight(?![\w-])", _args) and not re.search(r"--test-fight-at(?![\w-])", _args) and _entry.get("at"):
            _x, _y, _z = _entry["at"]
            _scene["build_args"] = (_args.replace(" --test-fight-at-spawn", "") + f" --test-fight-at={_x},{_y},{_z}" +
                                    (f" --test-fight-yaw {_entry['yaw']}" if _entry["yaw"] else "") +
                                    (" --test-fight-rect" if _entry["formation"] == "rect" else ""))

BENCH_LOADOUT = os.environ.get("BENCH_LOADOUT", "default")
BENCH_LOADOUT_NOT = ("--bench-loadout", "--no-bench-loadout", "--test-weapon", "--test-census", "--test-gallery",
                     "--one-program", "--network")
if BENCH_LOADOUT != "off":
    for _scene in SCENES.values():
        _args = _scene.get("build_args", "") if _scene else ""
        if ("--playtest-gametype" in _args or "--test-fight" in _args) and not any(n in _args for n in BENCH_LOADOUT_NOT):
            _scene["build_args"] += f" --bench-loadout {BENCH_LOADOUT}"


# (PROBE, phase FL: a map's fight moved through candidate spots, 270 ticks each, dc_game_test.c's HALO_DC_PROBE_FIGHT_MEASURE with
# src/fight_measure_list.h ({x, y, z, yaw} a line); the bench windows read against the "measure:" lines' frames)
for _m in MP_MAPS:
    if f"{_m}-fight" in SCENES:
        SCENES[f"{_m}-fight-measure"] = dict(with_build_args(SCENES[f"{_m}-fight"], "--probe-define HALO_DC_PROBE_FIGHT_MEASURE"),
                                             lines=75)

# (N131's PGO: the layout profile (D90) remade with FL's fight; paired programs, the same scene built with the old
# profile and the new, its own name for each so both sit in the queue)
SCENES.update({f"{_s}-n131pgo-{_tag}": dict(SCENES[_s]) for _s in ("bloodgulch-4p-fight", "bloodgulch-4p-ctf")
               for _tag in ("old", "new")})
# (N131's small wins on the console, paired programs (interleaved A/Bs do not resolve under 1 ms on the 4-view fight,
# N134): SKY (--sky-strips) and HVB (--hv-birth-prefilter) off and on, each as a plain run (the bench lines) and with
# the sample profile from frame 360 for 45 s (the functions they change, read by their own samples))
SCENES.update({f"bloodgulch-4p-fight-n131sw{_kind}-{_tag}": dict(with_build_args(
                   SCENES["bloodgulch-4p-fight"], (_extra + _profile).strip()) if (_extra + _profile).strip()
                   else SCENES["bloodgulch-4p-fight"])
               for _kind, _profile in (("", ""), ("-prof", " --sample-profile --sample-profile-window 360,45"))
               for _tag, _extra in (("off", ""), ("on", "--sky-strips --hv-birth-prefilter"))})
# (phase DH, an internal note: Wizard's fights run long enough for the shotgun's decals to fill the decal vertex
# cache and be purged, for the HVD and LRV exactness checks (build.py --hv-decal-check --lruv-gaps-check): about 2,700 frames)
SCENES["wizard-fight-dh-long"] = dict(SCENES["wizard-fight"], lines=45)
SCENES["wizard-4p-fight-dh-long"] = dict(SCENES["wizard-4p-fight"], lines=45)
# (DCAP's wall picture: the 1-view shotgun fight frozen at tick 900 (30 s), without and with --decals-life/--decals-cap)
SCENES["wizard-fight-freeze900"] = dict(with_build_args(SCENES["wizard-fight"], "--fight-freeze 900"), warmup=11, lines=2)
# (PROBE, phase N134 (TX2, an internal note): the console against the timing model by function.
# One program holds the sample profile (from frame 360) and the stall breakdown (six windows of 180 frames from 360, the
# SH-4's counters by line and path), so the same ELF runs in Flycast, in the model and on the console; the profile's
# window ends before the A/B's last window, whose end ends the program)
SCENES.update({f"{_s}-n134": dict(with_build_args(SCENES[_s], f"--sample-profile --sample-profile-window 360,{_w} "
                                                              "--ab 180 --vertex-audit --stalls"), until="ab: done")
               for _s, _w in (("bloodgulch-4p-fight", 60), ("carousel-4p-fight", 60), ("bloodgulch-4p-ctf", 45))})
# (phase N134's small wins CK, MC, PS (--bench-clock, --copies-shz-small, --pvr-state-words): their interleaved A/B, a
# window each and nulls, 300-frame windows from 360, pinned; and each scene with all three on, for the exactness checks)
SCENES.update({f"{_s}-sw4-ab-il": dict(with_build_args(SCENES[_s], "--data-align 0x4000 --ab 300 --ab-start 360 "
                                                                  "--ab-interleave 6 --sw4-ab"), warmup=5, until="ab: done")
               for _s in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-4p-ctf")})
SCENES.update({f"{_s}-sw4": with_build_args(SCENES[_s], "--bench-clock --copies-shz-small --pvr-state-words")
               for _s in ("bloodgulch-4p-fight", "bloodgulch-4p-ctf")})
# (the interleaved A/B's windows read +-0.7 ms in the middle, the nulls -1: under these switches' 0.1-0.2. So each side's
# sample profile, the functions they change read by their own samples: off, and all three on)
SCENES.update({f"{_s}-sw4-prof{_tag}": dict(with_build_args(SCENES[_s], f"--sample-profile --sample-profile-window 360,45 "
                                                                       f"{_extra}".strip()))
               for _s in ("bloodgulch-4p-fight", "bloodgulch-4p-ctf")
               for _tag, _extra in (("-off", ""), ("-on", "--bench-clock --copies-shz-small --pvr-state-words"))})
for _tag, _extra in (("-off", ""), ("", "--bench-clock --copies-shz-small --pvr-state-words")):
    SCENES[f"bloodgulch-4p-ctf-freeze-sw4{_tag}"] = dict(
        with_build_args(SCENES["bloodgulch-4p-ctf"], _extra) if _extra else SCENES["bloodgulch-4p-ctf"],
        start="delay 300\ngame_speed 0\n")
# (PROBE, phase N134: the two-in-flight transforms' GEOM prefetch 32 (today), 64 or 96 bytes past the next vertex, by
# window (HALO_DC_PROBE_N134_PREF); interleaved by 6 frames, pinned by --data-align, 300-frame windows from 360: a null,
# 64, 96, 96 again, a closing null (SW3's shape))
SCENES.update({f"{_s}-n134-pref-ab-il": dict(with_build_args(SCENES[_s], "--probe-define HALO_DC_PROBE_N134_PREF "
                                                                       "--data-align 0x4000 --ab 300 --ab-start 360 "
                                                                       "--ab-interleave 6"), warmup=5, until="ab: done")
               for _s in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-4p-ctf", "bloodgulch-2p-ctf",
                          "bloodgulch-ctf")})


# (PROBE, phase N135, an internal note: the fight's effects line by owner. -n135-count: render_particles'
# walk and builds and the decal pass's decals counted with their diameter in the view's pixels, every 300 frames
# (HALO_DC_PROBE_N135_COUNT, dc_n135_probe.c; Flycast, counting). -n135-ab-il: each owner left out against the baseline on
# the console (HALO_DC_PROBE_N135_AB, dc_bench.c's windows: particles not built, their groups not drawn, decals, the sky),
# interleaved in slices of 30 from frame 360, 360 frames a window; read with N129's ab.py)
SCENES.update({f"{_s}-n135-count": dict(with_build_args(SCENES[_s], "--probe-define HALO_DC_PROBE_N135_COUNT"), lines=8)
               for _s in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-2p-fight", "carousel-2p-fight",
                          "bloodgulch-fight", "carousel-fight") if _s in SCENES})
# (phase N135's IS, the project plan D226: a 4-view fight frozen at tick 1200, the impact smoke as before (--no-impact-smoke-half) and
# at half its count (the default), the picture sheet's scenes; counts on)
SCENES.update({f"{_m}-4p-fight-freeze-mid-n135-is{_k}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                            "--fight-freeze 1200 --probe-define "
                                                                            "HALO_DC_PROBE_N135_COUNT" + _a),
                                                            warmup=11, lines=2)
               for _m in ("bloodgulch", "carousel") for _k, _a in (("-full", " --no-impact-smoke-half"), ("-half", ""))})
# (phase N135's IS, the project plan D226: the 4-view fights with the impact smoke as before, the paired run's off side)
SCENES.update({f"{_m}-4p-fight-is-off": dict(with_build_args(SCENES[f"{_m}-4p-fight"], "--no-impact-smoke-half"))
               for _m in ("bloodgulch", "carousel")})
SCENES.update({f"{_s}-n135-ab-il": dict(with_build_args(SCENES[_s], "--probe-define HALO_DC_PROBE_N135_AB --ab 360 "
                                                                     "--ab-start 360 --ab-interleave 30"), until="ab: done")
               for _s in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-2p-fight") if _s in SCENES})

# (phase PX, an internal note: the particles natively. A 4-view fight frozen at tick 1200 with
# --px-particles off and on, for image_diff)
SCENES.update({f"{_m}-4p-fight-freeze-mid-px-{_k}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                         "--fight-freeze 1200" + _a),
                                                         warmup=11, lines=2)
               for _m in ("bloodgulch", "carousel") for _k, _a in (("off", " --no-px-particles"), ("on", ""))})

# (PROBE, phase N140, an internal note: cheaper per-view content at 3 and 4 views.
# -n140-ab-il: each candidate (HALO_DC_PROBE_N140, dc_bench.h's DC_N140_*) against the baseline on the console,
# interleaved in slices of 30 from frame 360, 480 frames a window; read with N129's ab.py. -freeze-mid-n140-KEY: the
# fight frozen at tick 1200 with one candidate on from the start, the picture sheets' runs)
N140_FORCE = {"base": "", "l5": " --probe-define HALO_DC_PROBE_N140_FORCE_L5",
              "f2": " --probe-define HALO_DC_PROBE_N140_FORCE_F2", "s16": " --probe-define HALO_DC_PROBE_N140_FORCE_S16",
              "fw": " --probe-define HALO_DC_PROBE_N140_FORCE_FW", "s40": " --probe-define HALO_DC_PROBE_N140_FORCE_S40"}
SCENES.update({f"{_m}-4p-fight-n140-ab-il": dict(with_build_args(SCENES[f"{_m}-4p-fight"], "--probe-define HALO_DC_PROBE_N140 "
                                                                  "--ab 480 --ab-start 360 --ab-interleave 30"),
                                               until="ab: done")
               for _m in ("bloodgulch", "carousel", "beavercreek") if f"{_m}-4p-fight" in SCENES})
SCENES.update({f"{_m}-4p-fight-n140b-ab-il": dict(with_build_args(SCENES[f"{_m}-4p-fight"], "--probe-define HALO_DC_PROBE_N140 "
                                                                   "--probe-define HALO_DC_PROBE_N140_B --ab 480 "
                                                                   "--ab-start 360 --ab-interleave 30"),
                                                until="ab: done")
               for _m in ("bloodgulch", "carousel", "beavercreek") if f"{_m}-4p-fight" in SCENES})
# (PROBE, phase N148, an internal note: the 2-view fight. -n148-ab-il: the 3-4-view cuts, N140's
# reductions and bounds at 2 views, each against the baseline; -n148c-ab-il: N140's kinds' table at 2 views; both 360 frames
# a window in slices of 30 from frame 360, read with N129's ab.py. -profile: the console's sample profile from frame 360
# for 50 s, as N127's 4-view ones)
SCENES.update({f"{_m}-2p-fight-n148-ab-il": dict(with_build_args(SCENES[f"{_m}-2p-fight"], "--probe-define HALO_DC_PROBE_N140 "
                                                                  "--probe-define HALO_DC_PROBE_N148 --ab 360 "
                                                                  "--ab-start 360 --ab-interleave 30"),
                                               until="ab: done")
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES})
SCENES.update({f"{_m}-2p-fight-n148c-ab-il": dict(with_build_args(SCENES[f"{_m}-2p-fight"], "--probe-define HALO_DC_PROBE_N140 "
                                                                   "--probe-define HALO_DC_PROBE_N140_C --probe-define "
                                                                   "HALO_DC_PROBE_N148 --ab 360 --ab-start 360 "
                                                                   "--ab-interleave 30"),
                                                until="ab: done")
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES})
SCENES.update({f"{_m}-2p-fight-n148g-{_t}": dict(with_build_args(SCENES[f"{_m}-2p-fight"],
                                                                 f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N140 "
                                                                 "--probe-define HALO_DC_PROBE_N148 "
                                                                 "--probe-define HALO_DC_PROBE_N140_GALLERY"),
                                                gallery=[f"g{_k}" for _k in range(10)])
               for _m in ("bloodgulch", "carousel", "boardingaction") for _t in (600, 1100, 1600)})
# (PROBE N153: the frozen 1-view fight shown with HT's trim off, on, off, on, then CR (one program: the pictures differ only
# by the trim); an internal note)
SCENES.update({f"{_m}-fight-n153g-{_t}": dict(with_build_args(SCENES[f"{_m}-fight"],
                                                              f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N153 "
                                                              "--probe-define HALO_DC_PROBE_N153_GALLERY"),
                                              gallery=[f"g{_k}" for _k in range(5)])
               for _m in MP_MAPS if f"{_m}-fight" in SCENES for _t in (300, 450, 900)})
# (D242's picture check: the frozen 1-view fight with the shipping effect trim off, on, off in one program)
SCENES.update({f"{_m}-fight-d242g-{_t}": dict(with_build_args(SCENES[f"{_m}-fight"],
                                                              f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_D242_GALLERY"),
                                              gallery=[f"g{_k}" for _k in range(3)])
               for _m in MP_MAPS if f"{_m}-fight" in SCENES for _t in (300, 450, 600)})
# (-n148-KEY: the paired full runs, base and a reduction forced on from the start at 2 views)
SCENES.update({f"{_m}-2p-fight-n148-{_k}": dict(with_build_args(SCENES[f"{_m}-2p-fight"], "--probe-define HALO_DC_PROBE_N140 "
                                                                "--probe-define HALO_DC_PROBE_N148" + _a))
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES
               for _k, _a in (("base", ""), ("l2", " --probe-define HALO_DC_PROBE_N148_FORCE_L2"),
                              ("l5", " --probe-define HALO_DC_PROBE_N148_FORCE_L5"),
                              ("s16", " --probe-define HALO_DC_PROBE_N140_FORCE_S16"),
                              ("f2", " --probe-define HALO_DC_PROBE_N140_FORCE_F2"),
                              ("is", " --probe-define HALO_DC_PROBE_N148_FORCE_IS"))})
# (PROBE N154: the 2-view fight's console sample profile, a 40 s window from frame 360 (dcload_run.py --frames 1800: the
# 50 s window of -profile outlasts a 1,500-frame run at under 45 ms a frame)
SCENES.update({f"{_m}-2p-fight-profile40": dict(with_build_args(SCENES[f"{_m}-2p-fight"], "--sample-profile "
                                                                "--sample-profile-window 360,40"), warmup=5, lines=8)
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES})
# (PROBE N154: the paired full runs at 2 views, the same code with the candidate's bits set from the start; base and a
# closing base the same ELF; an internal note)
SCENES.update({f"{_m}-2p-fight-n154-{_k}": dict(with_build_args(SCENES[f"{_m}-2p-fight"], "--probe-define HALO_DC_PROBE_N154"
                                                                + "".join(f" --probe-define HALO_DC_PROBE_N154_FORCE_{_f}"
                                                                          for _f in _fs)))
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES
               for _k, _fs in (("base", ()), ("ca", ("CA",)), ("cq", ("CQ",)), ("cn", ("CN",)), ("cf", ("CF",)), ("fc", ("FC",)), ("fh", ("FH",)), ("fl", ("FC", "FH")))})
# (PROBE N165, an internal note: the structure's transparent groups at the frozen 4-view CTF spawn,
# one left out at a time (HALO_DC_PROBE_N165_TG, structure_render.c): t0 the whole frame, tK without submit K-1; a group
# whose picture equals t0's is hidden from every view)
SCENES.update({f"{_m}-4p-ctf-freeze-n165-tg": dict(
    with_build_args(SCENES[f"{_m}-4p-ctf-freeze"], "--probe-define HALO_DC_PROBE_N165_TG"),
    gallery=[f"t{_k}" for _k in range(48)]) for _m in ("carousel", "prisoner", "damnation")})
# (and the console's bound of what an exact test would leave out at Carousel's spawn: the gallery's hidden submits dropped in
# interleaved windows, null, drop, drop, closing null)
SCENES["carousel-4p-ctf-n165-tg-ab-il"] = dict(
    with_build_args(SCENES["carousel-4p-ctf"], "--probe-define HALO_DC_PROBE_N165_TG --probe-define HALO_DC_PROBE_N165_AB "
                    "--data-align 0x4000 --ab 300 --ab-interleave 6 --ab-start 360"), until="ab: done")
# (PROBE N162: the fight items held as unreadable, re-read against a null program of the same windows (N161's method),
# an internal note Interleaved A/B: 9 windows of 1200 frames (600 a side) in slices of 60 from frame
# 360, as N161's: window 0 the null test, then W2's backoff, N160's cycle-steal, AW, a null, N50's K and B, C' off, a null;
# -n162r- the items in the other order; -n162-nulls- every window a null. n161-tools/pos.py reads a program less the nulls)
# (-n162c- / -n162cr-: HALO_DC_PROBE_N162_COMBINED, the three on main (D256-D258) alone and together against all three off)
for _v in ("4p-fight", "2p-fight", "4p-ctf", "fight"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("n162", ""), ("n162r", " --probe-define HALO_DC_PROBE_N162_REVERSE"),
                       ("n162-nulls", " --probe-define HALO_DC_PROBE_N162_NULLS"),
                       ("n162c", " --probe-define HALO_DC_PROBE_N162_COMBINED"),
                       ("n162cr", " --probe-define HALO_DC_PROBE_N162_COMBINED --probe-define HALO_DC_PROBE_N162_REVERSE")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_N162 "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
# (phase VL's FV pictures, tier 2: the CTF spawn and G2's worst place held, frozen, FV1 and FV3 off and on)
for _m in ("bloodgulch", "sidewinder"):
    _ctf = with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf")
    for _t, _a in (("off", "--probe-define HALO_DC_PROBE_VL_SIZES --no-far-antenna-cut --no-far-transparent-cut"),
                   ("on", "--probe-define HALO_DC_PROBE_VL_SIZES")):
        SCENES[f"{_m}-4p-ctf-freeze-fv-{_t}"] = dict(with_build_args(_ctf, _a), start="delay 300\ngame_speed 0\n")
        SCENES[f"{_m}-4p-fight-freeze-fv-{_t}"] = dict(with_build_args(SCENES[f"{_m}-4p-fight"], "--fight-freeze 1200 " + _a),
                                                       warmup=11, lines=2)
        if _m == "bloodgulch":
            # (the ring moved toward the far Warthog: one view sees it at 34.6 px (near35) or 43.6 (near44), either side of FV1's 40)
            for _n, _at in (("near35", "89.64,-142.46,1.47"), ("near44", "91.64,-142.92,1.47"), ("near38", "89.89,-143.05,1.47")):
                SCENES[f"{_m}-4p-fight-freeze-fv-{_t}-{_n}"] = dict(with_build_args(
                    SCENES[f"{_m}-4p-fight"], f"--fight-freeze 1200 --test-fight-at={_at} " + _a), warmup=11, lines=2)
        if f"{_m}-4p-stress-hold" in SCENES:
            SCENES[f"{_m}-4p-stress-hold-freeze-fv-{_t}"] = dict(with_build_args(SCENES[f"{_m}-4p-stress-hold"], _a),
                                                                 start="delay 420\ngame_speed 0\n")
# (PROBE VL, an internal note: U (--lean-units) and FV (--far-antenna-cut, --far-transparent-cut) by
# window against a null program of the same windows. 7 windows of 420 frames (210 a side) in slices of 30 from frame 360:
# window 0 the null test, U, FV, a null, U, FV, a null; -vl-nulls- every window a null; read with n162-tools/read.py
# NULLS PROGRAM)
for _v in ("4p-fight", "2p-fight", "4p-ctf", "fight", "4p-stress-hold"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("vl", ""), ("vl-nulls", " --probe-define HALO_DC_PROBE_VL_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_VL "
                                                                   "--ab 420 --ab-start 360 --ab-interleave 30" + _d),
                                                   until="ab: done")
# (PROBE BKL, an internal note: a package of the counted backlog by window against a null program of the
# same windows. 13 windows of 420 frames (210 a side) in slices of 30 from frame 360: window 0 the null test, then the package
# and a null six times; -bkla- (count kind: --static-light-keep and the rest of the task's (a)), -bklb- (cache kind: --ta-send-no-wback,
# --memset-movca, the rest of (b)), -bklc- (SW1's switches); -nulls-: every window a null; read with n162-tools/read.py NULLS PROGRAM)
for _v in ("4p-fight", "4p-ctf", "2p-fight", "fight"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _p in ("a", "b", "c", "all", "keep", "decode"):
            for _k, _d in ((f"bkl{_p}", ""), (f"bkl{_p}-nulls", " --probe-define HALO_DC_PROBE_BKL_NULLS")):
                SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(
                    with_build_args(SCENES[f"{_m}-{_v}"], f"--probe-define HALO_DC_PROBE_BKL --probe-define HALO_DC_PROBE_BKL_{_p.upper()} "
                                    "--ab 420 --ab-start 360 --ab-interleave 30" + _d),
                    until="ab: done")
# (PROBE OGL: OG's grid table and LM's corpse ray keep by window, an internal note 9 windows of 1200
# frames (600 a side) in slices of 60 from frame 360, as N162's: window 0 the null test, OG, LM, both, a null, both, LM, OG,
# a null; -ogl-nulls- every window a null; read with n162-tools/read.py NULLS PROGRAM)
for _v in ("4p-fight", "2p-fight", "4p-ctf"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("ogl", ""), ("ogl-nulls", " --probe-define HALO_DC_PROBE_OGL_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_OGL "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
# (SW1's confirm and SW2's programs: -sw1c-: CK alone six times beside six nulls (13 windows of 1200 frames), -sw1cn-: FI the
# same (the 2-view N155 variant), -sw2-: N164's equipment-untested and static-light-keep, each at two places and both, with -nulls-)
for _v in ("4p-fight", "2p-fight", "4p-ctf"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("sw1c", " --probe-define HALO_DC_PROBE_SW1_CONFIRM"),
                       ("sw1c-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_NULLS"),
                       ("sw1cn", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_LONG "
                                 "--probe-define HALO_DC_PROBE_SW1_N155"),
                       ("sw1cn-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_LONG "
                                       "--probe-define HALO_DC_PROBE_SW1_N155 --probe-define HALO_DC_PROBE_SW1_NULLS"),
                       ("sw2k", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_MID "
                                "--probe-define HALO_DC_PROBE_SW1_KEEP"),
                       ("sw2k-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_MID "
                                      "--probe-define HALO_DC_PROBE_SW1_KEEP --probe-define HALO_DC_PROBE_SW1_NULLS"),
                       ("sw2", " --probe-define HALO_DC_PROBE_SW1_N164"),
                       ("sw2-nulls", " --probe-define HALO_DC_PROBE_SW1_N164 --probe-define HALO_DC_PROBE_SW1_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
# (BH's A/B programs, an internal note: --impact-decals-cut by window, N162's method: three pairs of the cut and a
# null, each window 2400 frames in slices of 600 (from frame 600) (A B B A: a decal made before a cut slice lives 10 s, about 140 frames), D1 and CK
# the base in every window; -bh-nulls- the same layout with every window a null)
for _v in ("4p-fight",):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("bh", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BH"),
                       ("bh-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BH "
                                    "--probe-define HALO_DC_PROBE_SW1_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                   "--ab 2400 --ab-start 600 --ab-interleave 600" + _d),
                                                   until="ab: done")
            # (Flycast's check of the program's shape: windows of 480 frames in slices of 120)
            SCENES[f"{_m}-{_v}-{_k}-test-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                        "--ab 480 --ab-start 240 --ab-interleave 120" + _d),
                                                        until="ab: done")
# (BH's short-slice programs: -bhd-: the draw share (impact decals made as always, not drawn in the item slices), -bhc-: the creation
# share (impact decals not drawn on either side, not made in the item slices); six pairs of 1200 frames in slices of 60, D1 and CK
# the base, -nulls- the same layout with every window a null)
for _v in ("4p-fight",):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("bhd", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BHD"),
                       ("bhd-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BHD "
                                     "--probe-define HALO_DC_PROBE_SW1_NULLS"),
                       ("bhc", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BHC"),
                       ("bhc-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BHC "
                                     "--probe-define HALO_DC_PROBE_SW1_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
            SCENES[f"{_m}-{_v}-{_k}-test-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                        "--ab 480 --ab-start 240 --ab-interleave 60" + _d),
                                                        until="ab: done")
# (CB-E's particle equivalent, --particle-thin: -pt-: the item windows have it on, window 0 and the closing nulls off; BH, D1 and CK the base in every
# window; -pt-nulls-: the same layout, every window a null; six pairs of 1200 frames in slices of 60 as BH's)
for _v in ("4p-fight",):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("pt", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_PT"),
                       ("pt-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_PT "
                                    "--probe-define HALO_DC_PROBE_SW1_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
            SCENES[f"{_m}-{_v}-{_k}-test-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                        "--ab 480 --ab-start 240 --ab-interleave 60" + _d),
                                                        until="ab: done")
# (BL0's A/B programs, --body-least-lod: -ml-: on in the item windows (BH, D1, CK, PT and BL0 the base), -ml-nulls-: every window a null; the fight
# frozen at tick 700 and 1100, off and on, for pictures)
for _v in ("4p-fight",):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("bl", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BL"),
                       ("bl-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_BL "
                                    "--probe-define HALO_DC_PROBE_SW1_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
            SCENES[f"{_m}-{_v}-{_k}-test-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                        "--ab 480 --ab-start 240 --ab-interleave 60" + _d),
                                                        until="ab: done")
for _m, _ring in (("bloodgulch", "--test-fight 1 "), ("carousel", "--test-fight 1 --test-fight-at-spawn ")):
    for _tick in (700, 1100):
        for _k, _a in (("", ""), ("-on", "--body-least-lod ")):
            SCENES[f"{_m}-4p-fight-freeze{_tick}-bl{_k}"] = dict(
                with_build_args(mp_scene(_m, players=4), f"{_ring}--fight-freeze {_tick} {_a}--playtest --playtest-gametype ctf"),
                warmup=11, lines=2)
# (ML's A/B programs, --model-lights-out: -ml-: on in the item windows (BH, D1, CK, PT and BL0 the base), -ml-nulls-: every window a null; the fight
# frozen at tick 700 and 1100, off and on, for pictures)
for _v in ("4p-fight",):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("ml", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_ML"),
                       ("ml-nulls", " --probe-define HALO_DC_PROBE_SW1_CONFIRM --probe-define HALO_DC_PROBE_SW1_ML "
                                    "--probe-define HALO_DC_PROBE_SW1_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
            SCENES[f"{_m}-{_v}-{_k}-test-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                        "--ab 480 --ab-start 240 --ab-interleave 60" + _d),
                                                        until="ab: done")
for _m, _ring in (("bloodgulch", "--test-fight 1 "), ("carousel", "--test-fight 1 --test-fight-at-spawn ")):
    for _tick in (700, 1100):
        for _k, _a in (("", ""), ("-on", "--model-lights-out ")):
            SCENES[f"{_m}-4p-fight-freeze{_tick}-ml{_k}"] = dict(
                with_build_args(mp_scene(_m, players=4), f"{_ring}--fight-freeze {_tick} {_a}--playtest --playtest-gametype ctf"),
                warmup=11, lines=2)
# (CB-E's pictures: the 4-view fight frozen at tick 700 and 1100, --particle-thin off and on, for image_diff)
for _m, _ring in (("bloodgulch", "--test-fight 1 "), ("carousel", "--test-fight 1 --test-fight-at-spawn ")):
    for _tick in (700, 1100):
        for _k, _a in (("", ""), ("-on", "--particle-thin ")):
            SCENES[f"{_m}-4p-fight-freeze{_tick}-pt{_k}"] = dict(
                with_build_args(mp_scene(_m, players=4), f"{_ring}--fight-freeze {_tick} {_a}--playtest --playtest-gametype ctf"),
                warmup=11, lines=2)
# (SW1's pictures: the CTF spawn frozen at tick 300 and the fight frozen at tick 1200 on Blood Gulch, once with every SW1
# switch off and once on (--build-args "--collision-descent --fade-inline --feature-reject --fog-lean --fov-tan-memo
# --light-lists-direct"), for image_diff)
SCENES["bloodgulch-4p-ctf-freeze-sw1"] = dict(
    with_build_args(mp_scene("bloodgulch", players=4), "--playtest --playtest-gametype ctf"), start="delay 300\ngame_speed 0\n")
# (BH's pictures: the fight frozen at tick 1200 on Blood Gulch and Carousel, once without and once with --impact-decals-cut)
for _m in ("bloodgulch", "carousel"):
    SCENES[f"{_m}-4p-fight-freeze-bh"] = dict(
        with_build_args(mp_scene(_m, players=4), "--test-fight 1 --playtest --playtest-gametype ctf --fight-freeze 1200"),
        warmup=11, lines=2)
# (DSQ's pictures: the 1-view fight frozen at tick 1200, bullet holes on the walls; phase DSQ, an internal note)
for _m in ("bloodgulch", "carousel"):
    SCENES[f"{_m}-1p-fight-freeze-dsq"] = dict(
        with_build_args(mp_scene(_m, players=1), "--test-fight 1 --test-fight-solo --playtest --playtest-gametype ctf --fight-freeze 600"),
        warmup=11, lines=2)
SCENES["bloodgulch-4p-fight-freeze-sw1"] = dict(
    with_build_args(mp_scene("bloodgulch", players=4), "--test-fight 1 --playtest --playtest-gametype ctf --fight-freeze 1200"),
    warmup=11, lines=2)
# (PROBE SW1: the small-wins sweep's items by window, an internal note 7 windows of 1200 frames (600 a
# side) in slices of 60 from frame 360, as N162's: window 0 the null test, the three items, all three, two nulls; -sw1-: CK, the
# FOV tanf, LK (4 views); -sw1n-: FI, FT, FL (2 views, Longest and Chill Out); -nulls-: every window a null. Read with
# n162-tools/read.py NULLS PROGRAM)
for _v in ("4p-fight", "2p-fight", "4p-ctf"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("sw1", ""), ("sw1-nulls", " --probe-define HALO_DC_PROBE_SW1_NULLS"),
                       ("sw1n", " --probe-define HALO_DC_PROBE_SW1_N155"),
                       ("sw1n-nulls", " --probe-define HALO_DC_PROBE_SW1_N155 --probe-define HALO_DC_PROBE_SW1_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW1 "
                                                                   "--ab 1200 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
# (PROBE SW4: LS and OEV by window, an internal note 7 windows of 600 frames (300 a side) in slices
# of 60 from frame 360 (the fight's game ends near frame 5,160): window 0 the null test, LS, OEV, a null, OEV, LS, a null; -sw4-nulls-: every
# window a null. Read with n162-tools/read.py NULLS PROGRAM. The pictures: the fight frozen at tick 1200 and the 4-view CTF
# spawn frozen (a dome map's sky), each built with and without --sky-lean --occlusion-ev)
for _v in ("4p-fight", "2p-fight", "4p-ctf"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        for _k, _d in (("sw4", ""), ("sw4-nulls", " --probe-define HALO_DC_PROBE_SW4_NULLS")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_SW4 "
                                                                   "--ab 600 --ab-start 360 --ab-interleave 60" + _d),
                                                   until="ab: done")
for _m in MP_MAPS:
    for _o, _a in (("off", ""), ("on", " --sky-lean --occlusion-ev")):
        SCENES[f"{_m}-4p-fight-freeze-sw4-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1200" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-sw4-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
# (phase TPX, an internal note: -tpxB-ab-il / -tpxB-nulls-ab-il, the console's windows for the
# switches of bits B (1 LMG, 2 LW, 4 MGX; dc_bench.c's TPX table: b1, on twice, a null, on twice, a null), 420 frames a window
# in slices of 30 from 360; -freeze-tpx-NAME (off, lmg, lw, mgx, all) the 4v CTF spawn frozen at frame 300 and the 4v fight
# at tick 1100, for image_diff)
for _m in ("bloodgulch-4p-ctf", "carousel-4p-fight", "bloodgulch-2p-fight", "bloodgulch-4p-fight", "carousel-4p-ctf"):
    if _m not in SCENES:
        continue
    for _b in (1, 2, 3, 4, 7):
        for _k, _d in ((f"tpx{_b}", f" --tpx-ab {_b}"), (f"tpx{_b}-nulls", f" --tpx-ab {_b} --tpx-ab-nulls")):
            SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                              "--ab-interleave 30" + _d), until="ab: done")
for _m in ("bloodgulch", "carousel"):
    for _o, _a in (("off", " --no-model-group-lean --no-long-way-short"), ("main", ""), ("lmg", " --model-group-lean"), ("lw", " --long-way-short"),
                   ("mgx", " --model-glass-replay"),
                   ("all", " --model-group-lean --long-way-short --model-glass-replay")):
        SCENES[f"{_m}-4p-fight-freeze-tpx-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1100" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-tpx-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
# (phase PN, an internal note: -pn-ab-il / -pn-nulls-ab-il, the console's windows (dc_bench.c's PN
# table: b1, PN twice, a null, twice, a null), 420 frames a window in slices of 30 from 360; -freeze-pn-STATE (off, on) the
# 4v fight frozen at tick 1100 and the 4v CTF spawn at frame 300, for image_diff)
for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-2p-fight", "bloodgulch-4p-ctf"):
    if _m not in SCENES:
        continue
    for _k, _d in (("pn", " --pn-ab"), ("pn-nulls", " --pn-ab-nulls"), ("lf", " --pn-ab --pn-ab-bits 2"),
                   ("lf-nulls", " --pn-ab-nulls --pn-ab-bits 2")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
for _m in ("bloodgulch", "carousel"):
    for _o, _a in (("off", " --no-pose-native --no-lights-frame-once"), ("on", " --no-lights-frame-once"), ("lf", "")):
        SCENES[f"{_m}-4p-fight-freeze-pn-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1100" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-pn-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
# (phase SW7, an internal note: -sw7-ab-il / -sw7-nulls-ab-il, the console's windows (dc_bench.c's SW7
# table: b1, the build's bits twice, a null, twice, a null), 420 frames a window in slices of 30 from 360; --sw7-ab-bits by
# the build args of the scene's caller)
for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-2p-fight", "bloodgulch-4p-ctf"):
    if _m not in SCENES:
        continue
    for _k, _d in (("sw7", " --sw7-ab"), ("sw7-nulls", " --sw7-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
# (P1, --popcount-inline at the stress holds: -sw7p-ab-il / -sw7p-nulls-ab-il, the holds' first place from frame 360)
for _m in ("bloodgulch-4p-stress-hold", "carousel-4p-stress-hold", "sidewinder-4p-stress-hold", "wizard-4p-stress-hold"):
    if _m not in SCENES:
        continue
    for _k, _d in (("sw7p", " --sw7-ab --sw7-ab-bits 2"), ("sw7p-nulls", " --sw7-ab-nulls --sw7-ab-bits 2")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
# (PSR: -sw7r-ab-il / -sw7r-nulls-ab-il, --sw7-ab-bits 4; the fights, the 2v fight and the CTF spawn; -freeze-psr-STATE for pictures)
for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-2p-fight", "bloodgulch-4p-ctf", "carousel-4p-ctf"):
    if _m not in SCENES:
        continue
    for _k, _d in (("sw7r", " --sw7-ab --sw7-ab-bits 4"), ("sw7r-nulls", " --sw7-ab-nulls --sw7-ab-bits 4")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
for _m in ("bloodgulch", "carousel"):
    for _o, _a in (("off", ""), ("on", " --psr")):
        SCENES[f"{_m}-4p-fight-freeze-psr-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1100" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-psr-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
for _m in ("bloodgulch", "carousel"):
    for _o, _a in (("off", ""), ("tq", " --hud-text-quads-strip")):
        SCENES[f"{_m}-4p-fight-freeze-sw7-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1100" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-sw7-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
# (phase EC, an internal note: -ec-ab-il / -ec-nulls-ab-il, the console's windows (dc_bench.c's EC
# table: b1, EC twice, a null, twice, a null), 420 frames a window in slices of 30 from 360; -freeze-ec-STATE (off, on) the
# 4v fight frozen at tick 1100 and the 4v CTF spawn at frame 300, for image_diff)
for _m in ("carousel-4p-fight", "bloodgulch-2p-fight", "bloodgulch-4p-ctf", "bloodgulch-4p-fight"):
    if _m not in SCENES:
        continue
    for _k, _d in (("ec", " --ec-ab"), ("ec-nulls", " --ec-ab-nulls"), ("ek", " --ec-ab --ec-ab-bits 2"),
                   ("ek-nulls", " --ec-ab-nulls --ec-ab-bits 2")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
for _m in ("bloodgulch", "carousel"):
    for _o, _a in (("off", " --no-occlusion-early-cache"), ("on", "")):
        SCENES[f"{_m}-4p-fight-freeze-ec-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1100" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-ec-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
# (phases FT and IS, an internal note: -ftis-ab-il / -ftis-nulls-ab-il, the console's windows (dc_bench.c's
# FTIS table: b1, FT, IS, a null, IS, FT, a null), 420 frames a window in slices of 30 from 360; -freeze-ftis-STATE (off, on: both)
# the 4v fight frozen at tick 1100 and the 4v CTF spawn at frame 300, for image_diff; -ftis-check: both on with their checks)
# (phase KS, an internal note: -ks-ab-il / -ks-nulls-ab-il, the console's windows (dc_bench.c's KS
# table: b1, KS, RO2+, DI, a null, DI, RO2+, KS, a null), 420 frames a window in slices of 30 from 360, every switch
# (--ks-ab 15); -freeze-ks-STATE (off, on: all four) the fight frozen at tick 1100 and the 4v CTF spawn at frame 300, for
# image_diff; -ks-check: all four on with their checks, the fight frozen at tick 1100)
_KS_ON = " --object-setup-kept --item-runs --lit-colours-kept --node-matrices-kept"
_KS_CHECK = (" --object-setup-kept-check --item-runs-check --lit-colours-kept-check --node-matrices-kept-check")
for _m in ("bloodgulch-4p-ctf", "bloodgulch-4p-fight", "carousel-4p-fight", "sidewinder-4p-fight", "damnation-4p-fight",
           "bloodgulch-2p-fight"):
    if _m not in SCENES:
        continue
    for _k, _d in (("ks", " --ks-ab 11"), ("ks-nulls", " --ks-ab 11 --ks-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
    if "fight" in _m:
        for _o, _a in (("off", ""), ("on", _KS_ON)):
            SCENES[f"{_m}-freeze-ks-{_o}"] = dict(with_build_args(SCENES[_m], "--fight-freeze 1100" + _a), warmup=11,
                                                  lines=2)
        SCENES[f"{_m}-ks-check"] = dict(with_build_args(SCENES[_m], "--fight-freeze 1100" + _KS_CHECK), warmup=11,
                                        lines=2)
    else:
        for _o, _a in (("off", ""), ("on", _KS_ON)):
            SCENES[f"{_m}-freeze-ks-{_o}"] = dict(with_build_args(SCENES[_m], _a.strip()), start="delay 300\ngame_speed 0\n")
        SCENES[f"{_m}-ks-check"] = dict(with_build_args(SCENES[_m], _KS_CHECK.strip()))
# (small-wins rows 18-20, FC, RX-E and RX-F: -rx-ab-il / -rx-nulls-ab-il (--rx-ab 7: all three) and -rx3-ab-il /
# -rx3-nulls-ab-il (--rx-ab 3: FC and RX-E), the console's windows (dc_bench.c's RX table: b1, FC, RX-E, RX-F, a null,
# RX-F, RX-E, FC, a null), 840 frames a window in slices of 30 from 360 (an internal note, "Reading a fight's A/B");
# -freeze-rx-STATE (off, fc, re, rf, on: all three) the fight frozen at tick 1100 and the 4v CTF spawn at frame 300, for
# image_diff (the CTF's -wl: the console's frames over dcload); -rx-check: all three on with their checks, the fight frozen at tick 1100)
# (FC on by default since 2026-12-17: "off", "re" and "rf" name --no-fp-one-shade)
_RX = {"off": " --no-fp-one-shade", "fc": " --fp-one-shade", "re": " --no-fp-one-shade --native-multiply-unrolled",
       "rf": " --no-fp-one-shade --render-multiply-ftrv",
       "on": " --fp-one-shade --native-multiply-unrolled --render-multiply-ftrv"}
_RX_CHECK = " --fp-one-shade-check --native-multiply-unrolled-check --render-multiply-ftrv-check"
for _m in ("bloodgulch-4p-ctf", "bloodgulch-4p-fight", "carousel-4p-fight", "damnation-4p-fight", "prisoner-4p-ctf",
           "bloodgulch-2p-fight"):
    if _m not in SCENES:
        continue
    for _k, _d in (("rx", " --rx-ab 7"), ("rx-nulls", " --rx-ab 7 --rx-ab-nulls"), ("rx3", " --rx-ab 3"),
                   ("rx3-nulls", " --rx-ab 3 --rx-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 840 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
    if "fight" in _m:
        for _o, _a in _RX.items():
            SCENES[f"{_m}-freeze-rx-{_o}"] = dict(with_build_args(SCENES[_m], "--fight-freeze 1100" + _a), warmup=11,
                                                  lines=2)
        SCENES[f"{_m}-rx-check"] = dict(with_build_args(SCENES[_m], "--fight-freeze 1100" + _RX_CHECK), warmup=11,
                                        lines=2)
    else:
        for _o, _a in _RX.items():
            SCENES[f"{_m}-freeze-rx-{_o}"] = dict(with_build_args(SCENES[_m], _a.strip()),
                                                  start="delay 300\ngame_speed 0\n")
            # (-wl: the console's own picture of the frozen frame, over dcload: frames 360, 420 and 480 written to /pc as
            # wl-FRAME.raw, then the run ends; wl_frames.py makes PNGs)
            SCENES[f"{_m}-freeze-rx-{_o}-wl"] = dict(with_build_args(SCENES[_m], (_a + " --wl-check 1 --wl-every 60,4").strip()),
                                                     start="delay 300\ngame_speed 0\n")
        SCENES[f"{_m}-rx-check"] = dict(with_build_args(SCENES[_m], _RX_CHECK.strip()))
# (phase LN, an internal note: -lnh-ab-il (--ln-ab 1: LN-H alone) and -ln-ab-il (--ln-ab 3), the
# console's windows (dc_bench.c's LN table: b1, LN-H, LN, a null, LN, LN-H, a null), 420 frames a window in slices of 30
# from 360; -freeze-ln-STATE (off, h: LN-H alone, on: both) the fight frozen at tick 1100 and the 4v CTF spawn at frame
# 300, the first person hidden, for image_diff; -ln-check: both on with the cone's TA words compared, the fight frozen)
_LN = {"off": " --no-light-fixtures-housing", "h": "", "on": " --light-fixtures-native"}  # (LN-H on by default since 2026-12-15)
for _m in ("damnation-4p-fight", "carousel-4p-fight", "damnation-2p-fight", "carousel-2p-fight", "ratrace-4p-ctf",
           "bloodgulch-4p-ctf", "damnation-4p-ctf", "carousel-4p-ctf"):
    if _m not in SCENES:
        continue
    for _k, _d in (("lnh", " --ln-ab 1"), ("ln", " --ln-ab 3")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
    # (the fights' nulls swung 0.6-2.7 ms at 420 frames, disc 290: -ln-ab-long doubles the windows)
    SCENES[f"{_m}-ln-ab-long"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 840 --ab-start 360 "
                                                      "--ab-interleave 30 --ln-ab 3"), until="ab: done")
    if "fight" in _m:
        for _o, _a in _LN.items():
            SCENES[f"{_m}-freeze-ln-{_o}"] = dict(with_build_args(SCENES[_m], "--fight-freeze 1100 --fp-hide-views 1" +
                                                                  _a), warmup=11, lines=2)
            # (the same, three lines later: what moves in a frozen fight with the frames alone)
            SCENES[f"{_m}-freeze-ln-{_o}-late"] = dict(with_build_args(SCENES[_m], "--fight-freeze 1100 --fp-hide-views 1" +
                                                                       _a), warmup=11, lines=5)
        SCENES[f"{_m}-ln-check"] = dict(with_build_args(SCENES[_m], "--fight-freeze 1100 --light-fixtures-native-check"),
                                        warmup=11, lines=2)
    else:
        for _o, _a in _LN.items():
            SCENES[f"{_m}-freeze-ln-{_o}"] = dict(with_build_args(SCENES[_m], ("--fp-hide-views 1" + _a)),
                                                  start="delay 300\ngame_speed 0\n")
        SCENES[f"{_m}-ln-check"] = dict(with_build_args(SCENES[_m], "--light-fixtures-native-check"))
for _m in ("carousel-4p-fight", "damnation-4p-fight", "bloodgulch-4p-fight", "bloodgulch-4p-ctf", "bloodgulch-2p-fight"):
    if _m not in SCENES:
        continue
    for _k, _d in (("ftis", " --ftis-ab"), ("ftis-nulls", " --ftis-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
for _m in ("bloodgulch", "carousel", "damnation"):
    for _o, _a in (("off", ""), ("on", " --fixtures-touch --item-spawn-once")):
        SCENES[f"{_m}-4p-fight-freeze-ftis-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1100" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-ftis-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
    SCENES[f"{_m}-4p-fight-ftis-check"] = dict(
        with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                        "--fight-freeze 1100 --fixtures-touch --fixtures-touch-check --item-spawn-once --item-spawn-once-check"),
        warmup=11, lines=2)
SCENES["bloodgulch-4p-ctf-is-check"] = dict(with_build_args(SCENES["bloodgulch-4p-ctf"],
                                                            "--item-spawn-once --item-spawn-once-check"))
# (phase LPN, small-wins row 42: -lpn-ab-il / -lpn-nulls-ab-il, the console's windows (dc_bench.c's LPN table: b1, LPN,
# LPN, a null, LPN, LPN, a null), 840 frames a window in slices of 30 from 360, read paired with the nulls program)
for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "damnation-4p-fight", "bloodgulch-4p-ctf"):
    if _m not in SCENES:
        continue
    for _k, _d in (("lpn", " --native-lights-ab"), ("lpn-nulls", " --native-lights-ab --native-lights-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 840 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
# (phase FB, an internal note: -fb-ab-il / -fb-nulls-ab-il, the console's windows (dc_bench.c's FB table:
# b1, FB, FB with CD, a null, FB with CD, FB, a null), 420 frames a window in slices of 30 from 360; -fb-STATE (off, on: FB
# and CD) the fight frozen at tick 1100 and the CTF spawn at frame 300, for image_diff)
for _m in ("bloodgulch-4p-ctf", "bloodgulch-2p-fight", "bloodgulch-4p-fight", "carousel-4p-fight"):
    if _m not in SCENES:
        continue
    for _k, _d in (("fb", " --fb-ab"), ("fb-nulls", " --fb-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
for _m in ("bloodgulch", "carousel"):
    for _o, _a in (("off", " --no-flip-buffer --no-composite-due"), ("on", "")):
        SCENES[f"{_m}-4p-fight-freeze-fb-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--test-fight 1 --test-fight-at-spawn --playtest --playtest-gametype ctf "
                            "--fight-freeze 1100" + _a), warmup=11, lines=2)
        SCENES[f"{_m}-4p-ctf-freeze-fb-{_o}"] = dict(
            with_build_args(mp_scene(_m, players=4), "--playtest --playtest-gametype ctf" + _a), start="delay 300\ngame_speed 0\n")
# (phase OEV2, N188: -oev2v-ab-il / -oev2v-nulls-ab-il, the console's windows (dc_bench.c's OEV2 table: b1, OEV at 2 views
# twice, a null, twice, a null), 420 frames a window in slices of 30 from 360; -2p-fight-freeze-oev2v-STATE the 2v fight
# frozen at tick 1100, for image_diff)
for _m in ("bloodgulch-2p-fight", "carousel-2p-fight"):
    if _m not in SCENES:
        continue
    for _k, _d in (("oev2v", " --oev2v-ab"), ("oev2v-nulls", " --oev2v-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
for _m in ("bloodgulch", "carousel"):
    for _o, _a in (("off", " --no-occlusion-ev-2v"), ("on", "")):
        SCENES[f"{_m}-2p-fight-freeze-oev2v-{_o}"] = dict(
            with_build_args(SCENES[f"{_m}-2p-fight"], "--fight-freeze 1100" + _a), warmup=11, lines=2)
# (phase FN, an internal note: -fn-ab-il / -fn-nulls-ab-il, the console's windows (dc_bench.c's FN table:
# b1, fn the native flare, fo it with FLH off, a null, fo, fn, a null), 420 frames a window in slices of 30 from 360)
for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-2p-fight", "bloodgulch-4p-ctf"):
    if _m not in SCENES:
        continue
    for _k, _d in (("fn", " --fn-ab"), ("fn-nulls", " --fn-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")

# (phase GT, an internal note: A1 --glass-flat, A2 --glass-off, B --own-body-least, C --particle-quarter.
# -gt-ab-il / -gt-nulls-ab-il: the console's windows (dc_bench.c's GT table: b1, A1, A2, B, C, a null, C, B, A2, A1, a null), 300
# frames a window in slices of 30 from 360; the 2-view CTF's with --glass-flat-2v. -ctf-gt-STATE (off, flat, cut): the CTF
# spawn frozen at frame 300 (4 and 2 views; 2 views with --glass-flat-2v), and at GT_SPOTS' spots (the first view put there);
# -fight-gtg-TICK: the fight frozen at TICK, each rule in turn (dc_game_test.c's GT gallery: none, A1, A2, B, C, none))
GT_STATES = (("off", ""), ("flat", " --glass-flat"), ("cut", " --glass-off"))
GT_SPOTS = {"carousel": {"down": "2.5,0.5,3,0,0,-2.76", "across": "-7,0.5,3,7,0,1.64", "d1": "1.5,0.5,1.8,-1,0,-6",
                         "d2": "5,0.5,-2,0,0,-2.76", "d3": "8,0.5,5,0,0,-2.76", "d4": "0,8,5,0,0,1.64"},
            "prisoner": {"a": "9,-3,5,5.55,-3.06,3.75", "b": "-4,1.85,3,-8.05,1.85,1.96", "p1": "-8.05,-4,3,-8.05,1.85,1.96",
                         "p2": "-8.05,8,3,-8.05,1.85,1.96", "p3": "5.55,3,4.5,5.55,-3.06,3.75",
                         "p4": "5.55,-9,4.5,5.55,-3.06,3.75", "p5": "0,-3,4.5,5.55,-3.06,3.75"}}
for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "carousel-4p-ctf", "prisoner-4p-ctf", "sidewinder-4p-fight",
           "carousel-2p-ctf", "prisoner-2p-ctf", "carousel-2p-fight"):
    if _m not in SCENES:
        continue
    _v2 = " --glass-flat-2v" if "-2p-" in _m else ""
    for _k, _d in (("gt", ""), ("gt-nulls", " --gt-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + (" --gt-ab" if not _d else _d) + _v2),
                                          until="ab: done")
# (phase DV, an internal note: a dead player's view frozen (DV-F) or lean (DV-L). -dv-ab-il / -dv-nulls-ab-il:
# the console's windows (dc_bench.c's DV table: b1, F, L, a null, L, F, a null), 420 frames a window in slices of 30 from 360,
# the bench's 1-s respawn wait as N175's. -dv-STATE (live, freeze, lean): the game's own respawn wait (--test-fight-respawn 0),
# each death and respawn printed (HALO_DC_PROBE_DV_TRACE), for dv_capture.py's clips and pictures)
for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "bloodgulch-2p-fight", "bloodgulch-fight"):
    if _m not in SCENES:
        continue
    for _k, _d in (("dv", " --dv-ab"), ("dv-nulls", " --dv-ab-nulls"), ("dvb", " --dvb-ab"), ("dvb-nulls", " --dvb-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30" + _d), until="ab: done")
    # (DV-B at the game's shortest wait, 3 s: --test-fight-respawn 90; the bench's 1 s leaves the black phase a third of the wait)
    for _k, _d in (("dvb3", " --dvb-ab"), ("dvb3-nulls", " --dvb-ab-nulls")):
        SCENES[f"{_m}-{_k}-ab-il"] = dict(with_build_args(SCENES[_m], "--data-align 0x4000 --ab 420 --ab-start 360 "
                                                          "--ab-interleave 30 --test-fight-respawn 90" + _d), until="ab: done")
    for _k, _d in (("live", ""), ("freeze", " --dead-view-freeze"), ("lean", " --dead-view-lean"), ("black", " --dead-view-black")):
        SCENES[f"{_m}-dv-{_k}"] = dict(with_build_args(SCENES[_m], "--test-fight-respawn 0 --probe-define HALO_DC_PROBE_DV_TRACE" + _d))
    # (DV-B's slower fades, the user 2026-12-13: 45 ticks 1.5 s, 60 ticks 2 s)
    for _n in (45, 60):
        SCENES[f"{_m}-dv-black-{_n}"] = dict(with_build_args(SCENES[_m], "--test-fight-respawn 0 --probe-define HALO_DC_PROBE_DV_TRACE "
                                                             f"--dead-view-black --dead-view-black-ticks {_n}"))
for _m in ("carousel", "prisoner"):
    for _p in (4, 2):
        if f"{_m}-{_p}p-ctf" not in SCENES:
            continue
        for _o, _a in GT_STATES:
            SCENES[f"{_m}-{_p}p-ctf-gt-{_o}"] = dict(
                with_build_args(SCENES[f"{_m}-{_p}p-ctf"], _a + (" --glass-flat-2v" if _p == 2 else "")),
                start="delay 300\ngame_speed 0\n")
            for _spot, _at in GT_SPOTS.get(_m, {}).items():
                SCENES[f"{_m}-{_p}p-ctf-gt-{_spot}-{_o}"] = dict(
                    with_build_args(SCENES[f"{_m}-{_p}p-ctf"], f"--test-sightline {_at}" + _a +
                                    (" --glass-flat-2v" if _p == 2 else "")),
                    start="delay 300\ngame_speed 0\n")
# (phase GT-2V, an internal note: the tint at 2 views on by default; -gt2v-off is --no-glass-flat-2v,
# -gt2v-on the defaults. The CTF spawn frozen at frame 300 (2 and 4 views), and the fights frozen at a tick)
for _m in ("carousel", "prisoner"):
    for _p in (4, 2):
        if f"{_m}-{_p}p-ctf" not in SCENES:
            continue
        for _o, _a in (("off", "--no-glass-flat-2v"), ("on", "")):
            SCENES[f"{_m}-{_p}p-ctf-gt2v-{_o}"] = dict(with_build_args(SCENES[f"{_m}-{_p}p-ctf"], _a),
                                                      start="delay 300\ngame_speed 0\n")
    for _p in (4, 2):
        if f"{_m}-{_p}p-ctf" not in SCENES:
            continue
        for _spot, _at in GT_SPOTS.get(_m, {}).items():
            for _o, _a in (("off", " --no-glass-flat-2v"), ("on", "")):
                SCENES[f"{_m}-{_p}p-ctf-gt2v-{_spot}-{_o}"] = dict(
                    with_build_args(SCENES[f"{_m}-{_p}p-ctf"], f"--test-sightline {_at}{_a}"), start="delay 300\ngame_speed 0\n")
    for _p in (4, 2):
        if f"{_m}-{_p}p-fight" not in SCENES:
            continue
        for _t in (900, 1100):
            for _o, _a in (("off", " --no-glass-flat-2v"), ("on", "")):
                SCENES[f"{_m}-{_p}p-fight-gt2v-{_t}-{_o}"] = dict(
                    with_build_args(SCENES[f"{_m}-{_p}p-fight"], f"--fight-freeze {_t}{_a}"))
SCENES.update({f"{_m}-4p-fight-gtg-{_t}": dict(with_build_args(SCENES[f"{_m}-4p-fight"], f"--fight-freeze {_t} --gt-gallery"),
                                              gallery=[f"g{_k}" for _k in range(6)])
               for _m in ("bloodgulch", "carousel", "sidewinder", "prisoner") if f"{_m}-4p-fight" in SCENES
               for _t in (700, 720, 900, 1000, 1100, 1300, 1400, 1420, 1700)})
# (PROBE N154: the casings at 2 views, interleaved on the console: 10 windows of 720 frames (360 a side) in slices of 60
# from frame 360: the null test, then CA2, CN and a null three times; read with n154-tools/ab.py)
SCENES.update({f"{_m}-2p-fight-n154-ab-il": dict(with_build_args(SCENES[f"{_m}-2p-fight"], "--probe-define HALO_DC_PROBE_N154 "
                                                                 "--ab 720 --ab-start 360 --ab-interleave 60"),
                                                until="ab: done")
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES})
# (PROBE N159: the frozen 2-view fight, one program: the bipeds' level of detail as today, x0.7, x0.5, as today (the
# pictures differ only by the players' geometry); an internal note)
SCENES.update({f"{_m}-2p-fight-n159g-{_t}": dict(with_build_args(SCENES[f"{_m}-2p-fight"],
                                                                f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N159_GALLERY"),
                                                gallery=[f"g{_k}" for _k in range(4)])
               for _m in ("longest", "chillout") for _t in (450, 600, 900, 1100)})

# (PROBE NH: the bound of a native multiplayer HUD, an internal note: the team markers', weapon panel's and
# unit panel's code skipped, their last baseline quads sent in their place. Interleaved: 7 windows of 480 frames (240 a
# side) in slices of 60 from frame 360: the null test, then the skip and a null three times; n154-tools/ab.py reads it)
SCENES.update({f"{_m}-{_v}-nh-ab-il": dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_NH "
                                                             "--ab 480 --ab-start 360 --ab-interleave 60"),
                                           until="ab: done")
               for _m in MP_MAPS for _v in ("4p-fight", "4p-ctf", "2p-fight", "2p-ctf", "ctf", "fight")
               if f"{_m}-{_v}" in SCENES})
# (and paired programs for the timing model, the skip on from the start: MAP-V-nh-force against MAP-V)
SCENES.update({f"{_m}-{_v}-nh-force": dict(with_build_args(SCENES[f"{_m}-{_v}"], "--probe-define HALO_DC_PROBE_NH "
                                                             "--probe-define HALO_DC_PROBE_NH_FORCE"))
               for _m in MP_MAPS for _v in ("4p-fight", "4p-ctf", "2p-fight", "2p-ctf", "ctf", "fight")
               if f"{_m}-{_v}" in SCENES})
# (HA, an internal note: the HUD at half rate at 4 views, --hud-half-rate. -ha and -ha-check (each
# sent-again call compared with the call as made) for Flycast; the console's interleaved A/B, 7 windows of 420 frames (210
# a side) in slices of 30 from frame 360 (the null test, then it on and a null three times); -ha-nulls- the same windows,
# every one the baseline; read with n162-tools/read.py NULLS PROGRAM)
for _v in ("4p-fight", "4p-ctf", "2p-fight", "fight", "ctf"):
    for _m in MP_MAPS:
        if f"{_m}-{_v}" not in SCENES:
            continue
        SCENES[f"{_m}-{_v}-ha"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-half-rate"))
        SCENES[f"{_m}-{_v}-ha-check"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-half-rate-check"))
        for _k, _d in (("ha", ""), ("ha-nulls", " --hud-half-rate-ab-nulls")):
            SCENES[f"{_m}-{_v}-{_k}-ab-il"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-half-rate-ab "
                                                                   "--ab 420 --ab-start 360 --ab-interleave 30" + _d),
                                                   until="ab: done")
# (HA2V, an internal note: the HUD at half rate at 2 views too, --hud-half-rate-2v. -ha2v and
# -ha2v-check (each sent-again call compared with the call as made) for Flycast; -ha2v-off the bisect; -ha2v-s0 / -s1 the
# one binary's start-up sides (--ha2v-start) for the console, run off / on / off / on)
for _m, _v in [(_m, _v) for _m in MP_MAPS for _v in ["2p-fight", "2p-ctf"] +
               [k[len(_m) + 1:] for k in list(SCENES) if k.startswith(f"{_m}-2p-fight-freeze") and k[len(f"{_m}-2p-fight-freeze"):].isdigit()]]:
    if True:
        if f"{_m}-{_v}" not in SCENES:
            continue
        SCENES[f"{_m}-{_v}-ha2v"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-half-rate-2v"))
        SCENES[f"{_m}-{_v}-ha2v-off"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--no-hud-half-rate-2v"))
        SCENES[f"{_m}-{_v}-ha2v-check"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-half-rate-check --hud-half-rate-2v"))
        for _n in (0, 1):
            SCENES[f"{_m}-{_v}-ha2v-s{_n}"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], f"--ha2v-start {_n}"))
# (HK, an internal note: dc_pvr.c's compiled headers kept across frames, --headers-kept. -hk and
# -hk-check (every reused header made again and compared) for Flycast; -hk-off the bisect; -hk-s0 / -s1 the one binary's
# start-up sides (--hk-start) for the console, run off / on / off / on; one-maploop-4p-hk-check the check across map loads)
for _m in MP_MAPS:
    for _v in ("4p-fight", "2p-fight", "4p-ctf", "fight", "ctf"):
        if f"{_m}-{_v}" not in SCENES:
            continue
        SCENES[f"{_m}-{_v}-hk"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--headers-kept"))
        SCENES[f"{_m}-{_v}-hk-off"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--no-headers-kept"))
        SCENES[f"{_m}-{_v}-hk-check"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--headers-kept-check"))
        for _n in (0, 1):
            SCENES[f"{_m}-{_v}-hk-s{_n}"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], f"--hk-start {_n}"))
    for _t in (600, 900, 1200):
        for _p in ("4p", "2p"):
            if f"{_m}-{_p}-fight-freeze{_t}" in SCENES:
                SCENES[f"{_m}-{_p}-fight-freeze{_t}-hk"] = dict(with_build_args(SCENES[f"{_m}-{_p}-fight-freeze{_t}"], "--headers-kept"))
                SCENES[f"{_m}-{_p}-fight-freeze{_t}-hk-off"] = dict(with_build_args(SCENES[f"{_m}-{_p}-fight-freeze{_t}"], "--no-headers-kept"))
if "one-maploop-4p" in SCENES:
    SCENES["one-maploop-4p-hk-check"] = dict(SCENES["one-maploop-4p"], build_args=SCENES["one-maploop-4p"]["build_args"] +
                                             " --headers-kept-check")
# (AR, an internal note: hot entries on I-cache lines and the data's phase fixed, --align-hot. -ar
# and -ar-off for Flycast (hashes, image_diff, heap) and the console's paired programs, a relink: run ABBA against nulls)
for _m in MP_MAPS:
    for _v in ("4p-fight", "2p-fight", "4p-ctf", "fight", "ctf"):
        if f"{_m}-{_v}" not in SCENES:
            continue
        SCENES[f"{_m}-{_v}-ar"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--align-hot"))
        SCENES[f"{_m}-{_v}-ar-off"] = dict(with_build_args(SCENES[f"{_m}-{_v}"], "--no-align-hot"))
# (NH-W, an internal note: the weapon interface and unit panel kept whole,
# --hud-retained-wide. The frozen fight at 1, 2 and 4 views, the switch off and on, for image_diff (0 HUD pixels); the
# moving fight and the CTF spawn with its check (the game's code run where a kept region would be sent, quads and state
# compared: 0 different); and the console's interleaved A/B, 7 windows of 480 frames (240 a side) in slices of 60 from
# frame 360 (the null test, then it on and a null three times), read with n154-tools/ab.py)
SCENES.update({f"{_m}-{_v}-fight-freeze-hudw{_k}": dict(with_build_args(SCENES[f"{_m}-{_v}-fight"],
                                                                      f"--fight-freeze 1200 {_a}"), warmup=11, lines=2)
               for _m in ("bloodgulch", "chillout") for _v in ("4p", "2p")
               for _k, _a in (("", "--hud-retained-wide"), ("-off", "--no-hud-retained-wide")) if f"{_m}-{_v}-fight" in SCENES})
SCENES.update({f"{_m}-fight-freeze-hudw{_k}": dict(with_build_args(SCENES[f"{_m}-fight"], f"--fight-freeze 1200 {_a}"),
                                                    warmup=11, lines=2)
               for _m in ("bloodgulch", "chillout")
               for _k, _a in (("", "--hud-retained-wide"), ("-off", "--no-hud-retained-wide")) if f"{_m}-fight" in SCENES})
SCENES.update({f"{_m}-{_v}-fight-freeze-hudw-check": dict(with_build_args(SCENES[f"{_m}-{_v}-fight"],
                                                                         "--fight-freeze 1200 --hud-retained-wide-check"),
                                                          warmup=11, lines=2)
               for _m in ("bloodgulch", "chillout") for _v in ("4p", "2p") if f"{_m}-{_v}-fight" in SCENES})
SCENES.update({f"{_m}-fight-freeze-hudw-check": dict(with_build_args(SCENES[f"{_m}-fight"],
                                                                    "--fight-freeze 1200 --hud-retained-wide-check"),
                                                     warmup=11, lines=2)
               for _m in ("bloodgulch", "chillout") if f"{_m}-fight" in SCENES})
SCENES.update({f"{_m}-{_v}-hudw-check": dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-retained-wide-check"),
                                              warmup=8, lines=20)
               for _m in MP_MAPS for _v in ("4p-fight", "4p-ctf", "2p-fight", "2p-ctf", "ctf", "fight")
               if f"{_m}-{_v}" in SCENES})
SCENES.update({f"{_m}-{_v}-hudw-ab-il": dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-retained-wide-ab "
                                                              "--ab 480 --ab-start 360 --ab-interleave 60"),
                                              until="ab: done")
               for _m in MP_MAPS for _v in ("4p-fight", "4p-ctf", "2p-fight", "2p-ctf", "ctf", "fight")
               if f"{_m}-{_v}" in SCENES})
# (a unit in a vehicle's seat runs the game's code: the check with the first player driving a warthog, then a ghost)
SCENES.update({f"bloodgulch-{_v}-hudw-check-{_k}": dict(with_build_args(SCENES[f"bloodgulch-{_v}"],
                                                                       f"--hud-retained-wide-check --autofire --test-vehicle {_k}"),
                                                        warmup=8, lines=12)
               for _v in ("ctf", "4p-ctf") for _k in ("warthog", "ghost") if f"bloodgulch-{_v}" in SCENES})
# (the spawn with NH-W off, for image_diff against the default's)
SCENES.update({f"{_m}-{_v}-hudw-off": with_build_args(SCENES[f"{_m}-{_v}"], "--no-hud-retained-wide")
               for _m in ("bloodgulch", "chillout", "sidewinder") for _v in ("4p-ctf", "2p-ctf", "ctf") if f"{_m}-{_v}" in SCENES})
# (the fights' windows twice as long, 960 frames, 480 a side: the fight's lines swing by up to 10 ms between nulls)
SCENES.update({f"{_m}-{_v}-hudw-ab-il-long": dict(with_build_args(SCENES[f"{_m}-{_v}"], "--hud-retained-wide-ab "
                                                                   "--ab 960 --ab-start 360 --ab-interleave 60"),
                                                   until="ab: done")
               for _m in MP_MAPS for _v in ("4p-fight", "2p-fight") if f"{_m}-{_v}" in SCENES})
# (PROBE N154: the frozen 2-view fight, one program: the casings drawn, hidden, drawn, hidden (the pictures differ only
# by the casings)
SCENES.update({f"{_m}-2p-fight-n154h-{_t}": dict(with_build_args(SCENES[f"{_m}-2p-fight"],
                                                                f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N154 "
                                                                "--probe-define HALO_DC_PROBE_N154_GALLERY"),
                                                gallery=[f"g{_k}" for _k in range(4)])
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES for _t in (450, 600, 900, 1100)})
SCENES.update({f"{_m}-2p-fight-n154hf-{_t}": dict(with_build_args(SCENES[f"{_m}-2p-fight-n154h-{_t}"],
                                                                 "--probe-define HALO_DC_PROBE_N154_GALLERY_FC"),
                                                 gallery=[f"g{_k}" for _k in range(4)])
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES for _t in (450, 600, 900, 1100)})
# (PROBE N154: the frozen 2-view fight's picture with the casings as they are, out, and at a quarter life)
SCENES.update({f"{_m}-2p-fight-n154g-{_k}-{_t}": dict(SCENES[f"{_m}-2p-fight-n154-{_k}"], lines=2,
                                                     build_args=SCENES[f"{_m}-2p-fight-n154-{_k}"]["build_args"]
                                                     + f" --fight-freeze {_t}")
               for _m in ("bloodgulch", "longest") for _k in ("base", "ca", "cq") for _t in (600, 1100)})
SCENES.update({f"{_m}-2p-fight-profile": dict(with_build_args(SCENES[f"{_m}-2p-fight"], "--sample-profile "
                                                              "--sample-profile-window 360,50"), warmup=5, lines=8)
               for _m in MP_MAPS if f"{_m}-2p-fight" in SCENES})
# (phase N140's kinds' table, the user's 2026-11-28 deliverable: -n140c-ab-il each kind removed on the console, 360 frames
# a window; -n140g-TICK the fight frozen at TICK, shown with each kind removed or reduced in turn, a screenshot a state
# (NAME-gK.png, dc_game_test.c's states, g0 and g22 the full frame))
SCENES.update({f"{_m}-4p-fight-n140c-ab-il": dict(with_build_args(SCENES[f"{_m}-4p-fight"], "--probe-define HALO_DC_PROBE_N140 "
                                                                   "--probe-define HALO_DC_PROBE_N140_C --ab 360 "
                                                                   "--ab-start 360 --ab-interleave 30"),
                                                until="ab: done")
               for _m in ("bloodgulch", "carousel", "beavercreek") if f"{_m}-4p-fight" in SCENES})
SCENES.update({f"{_m}-4p-fight-n140g-{_t}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                 f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N140 "
                                                                 "--probe-define HALO_DC_PROBE_N140_GALLERY"),
                                                gallery=[f"g{_k}" for _k in range(23)])
               for _m in ("bloodgulch", "carousel", "beavercreek") if f"{_m}-4p-fight" in SCENES
               for _t in (600, 1100, 1600, 2100)})
SCENES.update({f"{_m}-4p-fight-n140h-{_t}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                 f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N140 "
                                                                 "--probe-define HALO_DC_PROBE_N140_GALLERY "
                                                                 "--probe-define HALO_DC_PROBE_N140_GALLERY2"),
                                                gallery=[f"g{_k}" for _k in range(4)])
               for _m in ("bloodgulch", "carousel", "beavercreek") if f"{_m}-4p-fight" in SCENES
               for _t in (600, 1100, 1600, 2100)})
SCENES.update({f"{_m}-4p-fight-n140-{_k}": dict(with_build_args(SCENES[f"{_m}-4p-fight"], "--probe-define HALO_DC_PROBE_N140" +
                                                                 _a))
               for _m in ("bloodgulch", "carousel", "beavercreek") if f"{_m}-4p-fight" in SCENES
               for _k, _a in N140_FORCE.items() if _k in ("base", "s16", "s40")})
SCENES.update({f"{_m}-4p-fight-freeze-mid-n140-{_k}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                          "--fight-freeze 1200 --probe-define "
                                                                          "HALO_DC_PROBE_N140" + _a),
                                                          warmup=11, lines=2)
               for _m in ("bloodgulch", "carousel", "beavercreek") if f"{_m}-4p-fight" in SCENES
               for _k, _a in N140_FORCE.items()})

# (PROBE, phase N168, an internal note: the gameplay kinds left at 3-4 views on today's
# main. -n168-ab-il each kind removed or reduced against the baseline (dc_bench.c's N168 windows), 360 frames a window,
# interleaved by 30 from frame 360; -n168g-TICK the fight frozen at TICK with each state in turn (dc_game_test.c's N168
# gallery), a screenshot a state)
SCENES.update({f"{_m}-n168-ab-il": dict(with_build_args(SCENES[_m], "--probe-define HALO_DC_PROBE_N140 "
                                                         "--probe-define HALO_DC_PROBE_N168 --ab 360 --ab-start 360 "
                                                         "--ab-interleave 30"), until="ab: done")
               for _m in ("bloodgulch-4p-fight", "carousel-4p-fight", "sidewinder-4p-fight", "carousel-4p-ctf")
               if _m in SCENES})
SCENES.update({f"{_m}-4p-fight-n168g-{_t}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                 f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N140 "
                                                                 "--probe-define HALO_DC_PROBE_N140_GALLERY "
                                                                 "--probe-define HALO_DC_PROBE_N168"),
                                                gallery=[f"g{_k}" for _k in range(13)])
               for _m in ("bloodgulch", "carousel", "sidewinder") if f"{_m}-4p-fight" in SCENES
               for _t in (700, 1100)})

# (PROBE, phase N168's strip: the frozen fight stepped 2 ticks (a 4-view console frame) at a time from TICK; sK each step
# as drawn, hK an odd step with the first person's pose of the step before: a half-rate first person over time)
SCENES.update({f"{_m}-4p-fight-n168s-{_t}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                 f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N168_STRIP"),
                                                gallery=[g for _k in range(8) for g in ((f"h{_k}", f"s{_k}") if _k & 1 else (f"s{_k}",))])
               for _m in ("bloodgulch", "carousel") if f"{_m}-4p-fight" in SCENES for _t in (700, 1100)})
SCENES.update({f"{_m}-4p-fight-n168u-{_t}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                 f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_N168_STRIP "
                                                                 "--probe-define HALO_DC_PROBE_NH"),
                                                gallery=[g for _k in range(8) for g in ((f"u{_k}", f"h{_k}", f"s{_k}") if _k & 1
                                                                                         else (f"s{_k}",))])
               for _m in ("bloodgulch", "carousel") if f"{_m}-4p-fight" in SCENES for _t in (700, 1100)})

# (PROBE, phase N170, an internal note: the quiet 4-view frame's bounds at 3-4 views (dc_bench.c's
# N170 windows: sky, vehicles, scenery, devices, everything, everything but the first person and the HUD), 240 frames a
# window interleaved by 30 from 360; -nulls the same program with every window a baseline; -n170f-KIND the timing
# model's trace with a kind out from the start (HALO_DC_PROBE_N170_FORCE_VE, _SC, _DV)
SCENES.update({f"{_m}-n170{_n}-ab-il": dict(with_build_args(SCENES[_m], "--probe-define HALO_DC_PROBE_N140 "
                                                             "--probe-define HALO_DC_PROBE_N170" + _d +
                                                             " --ab 240 --ab-start 360 --ab-interleave 30"),
                                             until="ab: done")
               for _m in ("bloodgulch-4p-ctf", "sidewinder-4p-ctf", "carousel-4p-ctf") if _m in SCENES
               for _n, _d in (("", ""), ("-nulls", " --probe-define HALO_DC_PROBE_N170_NULLS"))})
SCENES.update({f"{_m}-n170f-{_k}": dict(with_build_args(SCENES[_m], "--probe-define HALO_DC_PROBE_N140 "
                                                         "--probe-define HALO_DC_PROBE_N170" +
                                                         (f" --probe-define HALO_DC_PROBE_N170_FORCE_{_k.upper()}"
                                                          if _k != "none" else "")))
               for _m in ("bloodgulch-4p-ctf-worst5-mid",) if _m in SCENES for _k in ("none", "ve", "sc", "dv")})

# (PROBE, phase N143, an internal note: decals and the structure's glass at 3-4 views,
# dc_bench.h's DC_N143_*. -n143-ab-il: each candidate against the baseline on the console, interleaved in slices of 30 from
# frame 360, 360 frames a window (needs a runner timeout of 900 s); -n143-count: Flycast's census (decals by depth and by
# the range's survivors, glass panes by depth); -worst5-mid-n143-KEY: N131's traced frames with a candidate on from the
# start (the timing model); -freeze-mid-n143-KEY: the fight frozen at tick 1200 with it on, the pictures)
N143_BASE = "--probe-define HALO_DC_PROBE_N140 --probe-define HALO_DC_PROBE_N143"
N143_FORCE = {"base": "", **{_k: f" --probe-define HALO_DC_PROBE_N143_FORCE_{_k.upper()}"
                             for _k in ("de", "st", "dr5", "dr7", "ds", "gf", "go", "gl")}}
SCENES.update({f"{_m}-4p-fight-n143-ab-il": dict(with_build_args(SCENES[f"{_m}-4p-fight"], N143_BASE +
                                                                  " --ab 360 --ab-start 360 --ab-interleave 30"),
                                               until="ab: done")
               for _m in ("bloodgulch", "carousel") if f"{_m}-4p-fight" in SCENES})
SCENES.update({f"{_m}-4p-fight-n143-count": dict(with_build_args(SCENES[f"{_m}-4p-fight"], N143_BASE +
                                                                  " --probe-define HALO_DC_PROBE_N143_COUNT"),
                                               warmup=4, lines=20)
               for _m in ("bloodgulch", "carousel") if f"{_m}-4p-fight" in SCENES})
SCENES.update({f"{_m}-4p-fight-worst5-mid-n143-{_k}": dict(with_build_args(SCENES[f"{_m}-4p-fight-worst5-mid"],
                                                                            N143_BASE + _a))
               for _m in ("bloodgulch", "carousel") if f"{_m}-4p-fight-worst5-mid" in SCENES
               for _k, _a in N143_FORCE.items()})
SCENES.update({f"{_m}-4p-fight-n143g-{_t}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                 f"--fight-freeze {_t} " + N143_BASE +
                                                                 " --probe-define HALO_DC_PROBE_N140_GALLERY"),
                                                gallery=[f"g{_k}" for _k in range(9)])
               for _m in ("bloodgulch", "carousel") if f"{_m}-4p-fight" in SCENES for _t in (600, 1100, 1600, 2100)})
SCENES.update({f"{_m}-4p-fight-freeze-mid-n143-{_k}": dict(with_build_args(SCENES[f"{_m}-4p-fight"],
                                                                          "--fight-freeze 1200 " + N143_BASE + _a),
                                                          warmup=11, lines=2)
               for _m in ("bloodgulch", "carousel") if f"{_m}-4p-fight" in SCENES
               for _k, _a in N143_FORCE.items()})

# (phase MSB: -msb-off is the scene built with --no-meshlet-setup, the console A/B's base program)
SCENES.update({f"{_m}-4p-ctf-msb-off": with_build_args(SCENES[f"{_m}-4p-ctf"], "--no-meshlet-setup")
               for _m in ("prisoner", "bloodgulch")})

# (FKS, small-wins row 44: the floor kernels' emission software-pipelined. -fks-check: --fk-scheduled on in odd frames
# of a freeze scene, the structure's TA words a frame by every sender (sdigest: lines, all the same; Sidewinder's for
# GEOM version 1's emission); -fks: on)
SCENES.update({f"{_m}-{_v}p-fight-freeze-mid-fks-check": dict(with_build_args(SCENES[f"{_m}-{_v}p-fight"],
                                                                             "--fight-freeze 1200 --fk-scheduled-check"),
                                                             warmup=11 if _v == 4 else 22, lines=2)
               for _m in ("bloodgulch", "carousel", "damnation") for _v in (4, 2) if f"{_m}-{_v}p-fight" in SCENES})
SCENES.update({f"{_m}-{_v}p-ctf-freeze-fks-check": dict(with_build_args(SCENES[f"{_m}-{_v}p-ctf"], "--fk-scheduled-check"),
                                                       start="delay 300\ngame_speed 0\n")
               for _m in ("prisoner", "sidewinder") for _v in (4, 2) if f"{_m}-{_v}p-ctf" in SCENES})
SCENES.update({f"{_n}-fks": with_build_args(SCENES[_n], "--fk-scheduled")
               for _n in ("damnation-4p-fight", "prisoner-4p-ctf", "bloodgulch-4p-ctf", "bloodgulch-4p-fight",
                          "carousel-4p-fight") if _n in SCENES})

# (phase SF, an internal note: the shield flare as a pattern. -sf: the maps converted with
# --plasma-pattern (the tile) and the game's --plasma-pattern; -sfproxy: disc 288's maps, the game's --plasma-pattern-proxy
# (the primary noise map where the tile is, for the console: the same pass at the same cost); -sf-FLH adds
# --flare-half-rate (N172's FLH). Run with --effects-tier half, as every multiplayer run)
for _name in list(SCENES):
    if _name.endswith("-fight") and any(_name.startswith(_m) for _m in ("bloodgulch", "carousel", "sidewinder")) and \
            _name.count("-") == 2 or _name == "bloodgulch-fight":
        _scene = SCENES[_name]
        SCENES[_name + "-sf"] = dict(with_build_args(_scene, "--plasma-pattern"),
                                     convert_args=_scene["convert_args"] + " --plasma-pattern")
        SCENES[_name + "-sfproxy"] = with_build_args(_scene, "--plasma-pattern --plasma-pattern-proxy")


# (PROBE, phase SF's clip: -sfc-TICK the frozen fight stepped from TICK (build.py --probe-define HALO_DC_PROBE_SF_STRIP, dc_game_test.c):
# 30 steps, a screenshot each, 2 ticks apart at 3-4 views and 1 at fewer: 2 s of the flare. -sfproxy's pass, or the plain
# game with no switch)
SCENES.update({f"{_n}-sfc-{_t}": dict(with_build_args(SCENES[_n], f"--fight-freeze {_t} --probe-define HALO_DC_PROBE_SF_STRIP"),
                                      gallery=[f"c{_k}" for _k in range(30)])
               for _n in ("bloodgulch-4p-fight", "bloodgulch-fight", "carousel-4p-fight") if _n in SCENES for _t in (600, 720, 900, 1100, 1300)})


# (phase SF: the VIS biped shot by the view's rifle, its shield flare in the 1-view picture, the game frozen DELAY ticks in)
for _d in (246, 249, 252, 255, 260, 270, 285, 300, 315, 330, 345, 360, 380):
    SCENES[f"vis-biped-pink-firing-d{_d}"] = dict(SCENES["vis-biped-pink-firing-freeze"], start=f"delay {_d}\ngame_speed 0\n")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("scene", nargs="?", default="menu", choices=sorted(SCENES))
    parser.add_argument("--build", action="store_true")
    parser.add_argument("--no-cache", action="store_true",
                        help="convert every map afresh: neither read nor write the map cache (convert_cache.py; "
                             "HALO_CONVERT_CACHE=off does the same)")
    parser.add_argument("--convert", action="store_true", help="(kept for old commands: --build always converts now)")
    parser.add_argument("--trace-malloc", action="store_true",
                        help="build with build.py --trace-malloc: the log lists what holds the heap, by caller")
    memory = parser.add_mutually_exclusive_group()
    memory.add_argument("--ram16", action="store_true",
                        help="a stock 16 MB console, for a scene made for Flycast's 32 MB RAM mod")
    memory.add_argument("--ram32", action="store_true",
                        help="Flycast's 32 MB RAM mod (the vertex lists' DEVELOPMENT sizes); the report and "
                             "baseline are <scene>-ram32's")
    parser.add_argument("--build-args", default="",
                        help="more of build.py's options for --build (e.g. --sh4zam fast)")
    parser.add_argument("--save-baseline", action="store_true")
    parser.add_argument("--profile", action="store_true")
    parser.add_argument("--callers", metavar="FUNCTION,...",
                        help="with --profile: count the callers of these (leaf) functions instead, e.g. "
                             "memcpy,memset: who calls what a PC profile shows only as itself")
    parser.add_argument("--map", choices=MP_MAPS, help="with the mp scene: the multiplayer map")
    parser.add_argument("--players", type=int, choices=(1, 2, 3, 4), default=1,
                        help="with the mp scene: that many local players in split screen; the report and "
                             "baseline are mp-NAME-Np's")
    parser.add_argument("--tag-cache-size", type=lambda text: int(text, 0), metavar="BYTES",
                        help=f"with the mp scene: a tag cache of this size, not the multiplayer one "
                             f"({MP_TAG_CACHE_SIZE:#x}); the report and baseline are mp-NAME-BYTES's")
    parser.add_argument("--hardware", action="store_true",
                        help="make the scene's disc for a console (perf overlay, QR code), filed at "
                             "build/hardware/<short sha>/SCENE/, and check its QR code in Flycast")
    parser.add_argument("--photo", type=Path, action="append",
                        help="with the hardware scene: a photo of a console's perf overlay (PNG, JPEG or HEIC)")
    parser.add_argument("--log", type=Path, action="append",
                        help="with the hardware scene: a console's log from a --dcload-console build "
                             "(dreamcast/tools/dcload_run.py's), its 'qr:' lines read as a photo's codes")
    strictness = parser.add_mutually_exclusive_group()
    strictness.add_argument("--strict", action="store_true",
                            help="the display too: only the frame buffer the game flips to is shown (16-bit, "
                                 "dithered), as on the console")
    parser.add_argument("--adapter", action="store_true",
                        help="Flycast's broadband adapter on, a local network only (HALO_NET_LOCAL): the network "
                             "disc with an adapter; the scene's name gets -adapter")
    strictness.add_argument("--no-strict", action="store_true",
                            help="Flycast as upstream's: no TA buffer, display or alignment checks")
    parser.add_argument("--cache-model", action="store_true",
                        help="also run the scene in the interpreter with the SH-4 timing model and print its "
                             "console-like lines and stalls beside Flycast's (much slower)")
    parser.add_argument("--cache-model-frames", type=int, default=2, metavar="N",
                        help="with --cache-model: the frames its trace replays (default 2)")
    parser.add_argument("--cache-model-disc", type=Path, metavar="DIR",
                        help="with --cache-model: a filed disc's directory (build/hardware/SHA/SCENE) in place of "
                             "the scene's own build")
    parser.add_argument("--timeout", type=float, default=900.0)
    parser.add_argument("--tier", default="xbox",
                        help="the converter's tier for the scene's maps (convert_map/tiers.py); its report, "
                             "baseline and disc are SCENE-TIER's")
    parser.add_argument("--model-tier", default=None,
                        help="the converter's models alone at this tier (tiers.py); its report, "
                             "SCENE-models-NAME's")
    parser.add_argument("--model-max-error", type=float, default=None,
                        help="with --model-tier: its collapses' bound (convert --model-max-error); "
                             "the report SCENE-models-NAME-eN's (N in thousandths)")
    parser.add_argument("--effects-tier", default=None,
                        help="the converter's effects alone at this tier (tiers.py's EFFECTS); its report, "
                             "baseline and disc are SCENE-effects-TIER's")
    parser.add_argument("--uncapped", action="store_true",
                        help="the build's frames between the game's ticks (build.py --uncapped): frame_ms reads the "
                             "true frame under the 30 fps cap, 16.7 ms at the least; the scene, report and disc are "
                             "NAME-uncapped's")
    parser.add_argument("--renderer", choices=sorted(RENDERERS), default="vulkan-oit",
                        help="Flycast's renderer (default vulkan-oit: the PVR's accumulation buffers)")
    args = parser.parse_args()
    if args.no_cache:
        os.environ["HALO_CONVERT_CACHE"] = "off"
    global renderer
    renderer = args.renderer
    if args.scene == "hardware":
        if not args.photo and not args.log:
            parser.error("the hardware scene needs --photo FILE or --log FILE")
        sys.exit(0 if hardware(args.photo, args.log) else 1)
    if args.scene == "mp":
        if not args.map:
            parser.error("the mp scene needs --map NAME")
        args.scene = f"mp-{args.map}"
        if args.tag_cache_size:
            args.scene += f"-{args.tag_cache_size:#x}"
        if args.players > 1:
            args.scene += f"-{args.players}p"
        SCENES[args.scene] = mp_scene(args.map, args.tag_cache_size or MP_TAG_CACHE_SIZE, args.players)
    elif args.map or args.tag_cache_size or args.players > 1:
        parser.error("--map, --players and --tag-cache-size are for the mp scene")
    # (a scene of the network disc's: its own build directory, which make_disc.sh takes from the environment)
    # (HALO_NET_BUILD_DIR: another directory for it, so two builds of the network disc run side by side: phase KST's
    # A/B soaks, KOS's TCP receive and --no-tcp-recv's)
    if SCENES[args.scene].get("build_dir"):
        global BUILD, DISC, REPORTS
        BUILD = ROOT / (os.environ.get("HALO_NET_BUILD_DIR") or SCENES[args.scene]["build_dir"])
        if os.environ.get("HALO_NET_BUILD_DIR"):
            SCENES[args.scene] = with_build_args(SCENES[args.scene], f"--build-dir {os.environ['HALO_NET_BUILD_DIR']}")
        DISC = BUILD / "halo-test.cdi"
        REPORTS = BUILD / "bench"
        os.environ["HALO_DC_BUILD_DIR"] = str(BUILD)
    conflict = effects_tier_conflict(args.effects_tier, os.environ.get("CONVERT_ARGS", ""),
                                     os.environ.get("TRIM_ARGS_EXTRA", ""))
    if conflict:
        sys.exit(f"bench: {conflict}")
    tier = hardware_effects_tier(args.effects_tier, args.hardware, os.environ.get("CONVERT_ARGS", ""),
                                 os.environ.get("TRIM_ARGS_EXTRA", ""))
    if tier != args.effects_tier:
        print(f"bench: a hardware disc's effects tier is {tier} unless the scene says otherwise "
              f"(--effects-tier NAME, or --effects-tier in CONVERT_ARGS): a disc converted at the full tier read "
              f"229.5 ms on Boarding Action where half reads 167")
        args.effects_tier = tier
    name = args.scene
    tiering = (f"--tier {args.tier}" if args.tier != "xbox" else "") + \
        (f" --model-tier {args.model_tier}" if args.model_tier else "") + \
        (f" --model-max-error {args.model_max_error}" if args.model_max_error else "") + \
        (f" --effects-tier {args.effects_tier}" if args.effects_tier else "")
    if tiering:
        scene = SCENES[args.scene]
        SCENES[args.scene] = dict(scene, trim_args=f"{scene.get('trim_args', '')} {tiering}".strip(),
                                  convert_args=f"{scene.get('convert_args', '')} {tiering}".strip())
        name = args.scene + (f"-{args.tier}" if args.tier != "xbox" else "") + \
            (f"-models-{args.model_tier}" if args.model_tier else "") + \
            (f"-e{round(args.model_max_error * 1000)}" if args.model_max_error else "") + \
            (f"-effects-{args.effects_tier}" if args.effects_tier else "")
    if args.uncapped:
        name += "-uncapped"
        args.build_args = f"{args.build_args} --uncapped --bench-scene {name}".strip()
    default_ram32 = SCENES[args.scene].get("ram32", False)
    if args.ram16 or args.ram32:
        SCENES[args.scene]["ram32"] = args.ram32
        if args.ram32 != default_ram32:
            name = f"{args.scene}-ram{32 if args.ram32 else 16}"
    if args.adapter:
        global ADAPTER
        ADAPTER = True
        name += "-adapter"
    if args.hardware:
        # (a disc's name without -adapter: that is Flycast's run, the console has its own adapter; the QR code's room,
        # 331 bytes, is nearly all taken on the network disc, phase ONE-B)
        name = name.replace("-adapter", "")
        # (the console's disc: the overlay costs a little of the frame, so its
        # Flycast run is no baseline; it checks the QR code reads back. A
        # profiling build's disc is filed under its own name: the sample
        # profile's, whose pages it checks instead, or the phase timers')
        profiling = "--sample-profile" in args.build_args
        if profiling:
            # (--sample-profile lines: its own name, beside a draw or whole one)
            name += "-profile-lines" if "--sample-profile lines" in args.build_args else "-profile"
        elif "--phase-timers" in args.build_args:
            name += "-phases"
        # (a build of the renderer at another optimisation: its own name)
        level = re.search(r"--renderer-opt (O3|O2|Os)", args.build_args)
        if level:
            name += f"-{level.group(1).lower()}"
        if "--sound-ab" in args.build_args:
            name += "-soundab"
        if "--sound-log" in args.build_args:
            name += "-soundlog"
        # (phase ONE-B's items 2 and 5: the A/B pair's second disc apart from its first, on the disc and in its QR code)
        for option, suffix in (("--game-o2", "-game-o2"), ("--hot-functions", "-hot"), ("--tcp-stream-4k", "-t4k"),
                               ("--net-stacks-8k", "-s8k")):
            if option in args.build_args:
                name += suffix
        microbench = "--microbench" in args.build_args
        if microbench:
            name += "-microbench"
        vertex_floor = "--vertex-floor" in args.build_args
        if vertex_floor:
            name += "-vertex-floor"
        build(SCENES[args.scene], f"--perf-overlay --bench-scene {name} {args.build_args}", hardware=name)
        # (strict: a disc that would fail on the console is not filed silently)
        report = measure(args.scene, args.timeout, f"{name}-hardware-build",
                         until="sample profile: page 1" if profiling else
                         ("microbench: page 1" if microbench else
                          "vertex floor: page 1" if vertex_floor else None), strict=2)
        texts = qr_texts(REPORTS / f"{name}-hardware-build.png")
        if vertex_floor:
            # (its pages are on the screen in place of the bench line's code)
            floor = vertex_floor_words(texts)
            codes = [dict(floor, scene=name)] if floor and floor.get("pages_read") == floor.get("pages") else []
            if floor:
                vertex_floor_print(floor)
        elif SCENES[args.scene].get("route"):
            codes = [r for r in [hardware_route_report(texts)] if r and not r.get("views_missing")]
        elif "--path-split" in SCENES[args.scene]["build_args"]:
            codes = [r for r in [hardware_split_report(texts)] if r and r["pages"] == 6]
            if codes:
                split_print(codes[0])
        elif "--stalls" in SCENES[args.scene]["build_args"]:
            codes = [r for r in [hardware_stall_report(texts)] if r and r["windows"] == 6]
            if codes:
                stall_print(codes[0])
        elif "--vertex-audit" in SCENES[args.scene]["build_args"]:
            codes = [r for r in [hardware_audit_report(texts)] if r]
            if codes:
                audit_print(codes[0]["audit"])
        elif "--ab" in SCENES[args.scene]["build_args"]:
            codes = [r for r in [hardware_ab_report(texts)] if r]
            if codes:
                ab_print(codes[0]["ab"])
                # (every window the run printed must be in the codes: disc 123's
                # second code was refused as too long and the check passed)
                if len(codes[0]["ab"]) != len(report.get("ab") or []):
                    print(f"A/B QR: {len(codes[0]['ab'])} of {len(report.get('ab') or [])} windows read back")
                    codes = []
        else:
            codes = [r for r in map(hardware_report, texts) if r]
        sha = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT, capture_output=True,
                             text=True).stdout.strip()
        if profiling:
            pages = [text for text in texts if text.startswith("H2 ")]
            sys.path.insert(0, str(ROOT / "dreamcast/tools"))
            import profile_symbols
            if pages:
                profile_symbols.print_report(profile_symbols.read(BUILD / "halo.elf", pages))
            print(f"Flycast: frame_ms {report.get('frame_ms')}; {len(pages)} profile page(s) read back")
            print(f"disc: {ROOT / 'build/hardware' / sha / name / 'halo.cdi'}")
            if report.get("strict_failures"):
                print("STRICT: this disc fails as the console would:\n  " + "\n  ".join(report["strict_failures"]))
            sys.exit(0 if pages and not report.get("strict_failures") else 1)
        phases = [p for p in map(hardware_phases, texts) if p]
        if phases:
            print(f"phases: {json.dumps(phases[0])}")
        print(f"Flycast: frame_ms {report.get('frame_ms')}; the QR code reads "
              f"{'back: ' + json.dumps(codes[0]) if codes else 'NOT back: check the screenshot'}")
        print(f"disc: {ROOT / 'build/hardware' / sha / name / 'halo.cdi'}")
        if report.get("strict_failures"):
            print("STRICT: this disc fails as the console would:\n  " + "\n  ".join(report["strict_failures"]))
        sys.exit(0 if codes and codes[0].get("scene") == name and not report.get("strict_failures") else 1)
    if args.build:
        build(SCENES[args.scene], " ".join(filter(None, ("--trace-malloc" if args.trace_malloc else "",
                                                         args.build_args))))
    if args.profile:
        profile(args.scene, args.timeout * 4, args.callers.split(",") if args.callers else None)
        return
    # (a disc older than the program boots the old program: a measurement of
    # what was built before)
    elf = BUILD / "halo.elf"
    if not args.build and elf.exists() and DISC.exists() and elf.stat().st_mtime > DISC.stat().st_mtime:
        sys.exit("bench: the program is newer than the disc: run with --build (or dreamcast/tools/make_disc.sh --convert)")
    strict = 0 if args.no_strict else 2 if args.strict else 1
    if args.cache_model:
        # (Flycast's run and the model's of the same disc; the console's last
        # number for the scene's name, if it has one)
        disc_dir = args.cache_model_disc
        flycast = measure(args.scene, args.timeout, f"{name}-flycast" if disc_dir else name, strict=strict,
                          disc=disc_dir / "halo.cdi" if disc_dir else None)
        report = cache_model(args.scene, name, args.timeout * 8, args.cache_model_frames, disc_dir)
        console_runs = json.loads(HARDWARE_BASELINES.read_text()).get("runs", {}) if HARDWARE_BASELINES.exists() else {}
        console = (console_runs.get(disc_dir.name if disc_dir else name) or [None])[-1]
        cache_model_print(report, flycast, console if console and "frame_ms" in console else None)
        sys.exit(0 if report.get("replay") else 1)
    if SCENES[args.scene].get("gallery"):
        measure_gallery(args.scene, args.timeout, name, strict)
        return
    report = measure(args.scene, args.timeout, name, strict=strict)
    if report.get("ab"):
        ab_print(report["ab"])
    for p in report.get("audit", []):
        print(f"audit: {p}")
    baselines = json.loads(BASELINES.read_text()) if BASELINES.exists() else {}
    ok = compare(report, baselines.get(name))
    print(f"screenshot: {REPORTS / (name + '.png')}")
    if strict:
        if report.get("strict_failures"):
            ok = False
            print("STRICT: the console would fail here:\n  " + "\n  ".join(report["strict_failures"]))
        else:
            print(f"strict: no console failure (TA buffers, alignment, frames shown"
                  f"{', the flipped-to display' if strict >= 2 else ''})")
    if args.save_baseline:
        baselines[name] = report
        BASELINES.parent.mkdir(parents=True, exist_ok=True)
        BASELINES.write_text(json.dumps(baselines, indent=2) + "\n")
        print(f"baseline saved: {BASELINES}")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
