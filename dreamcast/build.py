#!/usr/bin/env python3
"""Write build/dreamcast/build.ninja: the Dreamcast build of the game.

The game's sources are game/: OpenCE vendored at its pinned commit, with
the port's changes made in place (game/UPSTREAM.md). Its port/linux/port.json
names the game's C files, defines and include directories, as it does for
OpenCE's own builds. The Dreamcast platform layer is dreamcast/src.

    python3 dreamcast/build.py
    ninja -C build/dreamcast            # build/dreamcast/halo.elf
    ninja -C build/dreamcast -k 0       # keep going past errors
"""

import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DC_DIR = ROOT / "dreamcast"

# the game's ABI, as OpenCE's tools/linux_build.py LINUX_ABI_FLAGS keeps it.
# -mdalign is SH's -malign-double: doubles and 64-bit integers 8-byte
# aligned, as MSVC lays them out (the log, the project log, "ABI finding from the first run"). It also
# changes how 8-byte arguments are passed on the stack and through varargs,
# and newlib and KOS are built without it: the log, the project log, "-mdalign boundary".
ABI_FLAGS = [
    "-m4-single", "-ml", "-mdalign",
    "-fno-PIC", "-fno-PIE",
    "-ffunction-sections", "-fdata-sections",
    "-matomic-model=soft-gusa", "-ftls-model=local-exec",
    "-fms-extensions",
    "-fshort-wchar",
    "-fcommon",
    "-fno-strict-aliasing",
    "-fwrapv",
    "-fno-delete-null-pointer-checks",
    "-ffp-contract=off",
    "-O2", "-g",
    "-D__DREAMCAST__", "-D_arch_dreamcast=1", "-D_arch_sub_pristine=1",
    "-DHALO_DREAMCAST=1",
    # newlib's wide string functions assume its own 32-bit wchar_t
    *(f"-fno-builtin-{name}" for name in (
        "wcslen", "wcsnlen", "wcschr", "wcsrchr", "wcscmp", "wcsncmp", "wcscpy",
        "wcsncpy", "wcscat", "wcsncat", "wmemchr", "wmemcmp", "wmemcpy",
        "wmemmove", "wmemset",
    )),
]

# C89 as MSVC accepted it: GCC 14+ makes implicit declarations, int and
# pointer conversions errors; -fpermissive returns them to warnings, and -w
# hides those (the game's sources are the decompilation's, kept as they are)
GAME_FLAGS = [
    "-std=gnu89", "-D__STRICT_ANSI__", "-fpermissive", "-w",
    # wint_t is 16-bit, as MSVC's: newlib takes it from GCC's __WINT_TYPE__,
    # and OpenCE's wchar.h then skips its own (glibc's guard)
    "-U__WINT_TYPE__", "-D__WINT_TYPE__=short unsigned int", "-D__wint_t_defined=1",
    # real_math.h's inline random() would replace newlib's: every unit emits
    # it under GNU89 inlining, and the link keeps the first definition
    "-Drandom=halo_random",
]

# the game's directories built for size (-Os): the image's room is the
# heap's (an internal note, "The heap diet"). They are the code a frame of
# a multiplayer game runs little or none of: OpenCE's own units (its netcode
# among them), the AI, the interface, scripts, networking. The rest (objects,
# physics, units, effects, rendering and the caches it reads) stay -O2: all
# of them at -Os took 11.6 ms more of bloodgulch's game time a frame (29.7 to
# 41.3 ms), these 1.1 ms
# (of those, the ones a frame runs: --game-o2 builds them -O2)
FRAME_GAME_DIRECTORIES = ("source/main", "source/camera", "source/sound", "source/interface", "source/input")

# units of those directories that run every frame when they run at all,
# kept -O2: render_interpolation.c (build.py --interpolation, phase N15:
# its blends 1.29 Flycast ms a frame at 4 views at -Os)
FRAME_GAME_UNITS = ("port/linux/game/render_interpolation.c",)

SIZE_OPTIMISED_GAME_DIRECTORIES = (
    "port/linux/game", "source/ai", "source/interface", "source/networking", "source/hs", "source/cutscene",
    "source/camera", "source/sound", "source/saved games", "source/main", "source/scenario", "source/tool",
    "source/input", "source/text", "source/memory/zlib", "source/bink", "source/shell", "source/bungie_net",
    "source/tag_files", "source/devices", "source/dialogs", "source/editor", "source/structures/radiosity",
    "source/saved films",
)


# phase LTO: the units that define a function the link wraps (--wrap=NAME: structure_visibility_find_objects,
# GlobalAlloc, debug_malloc and debug_realloc, each replaced by a __wrap_ of the platform's units), built without LTO: ld's --wrap rewrites only an undefined reference, so a caller in another unit must still see the name undefined.
# Built with LTO, the call is inside one object and the wrapper is bypassed (found 2026-11-24: the four wrappers
# vanished from the image, as nothing referenced them)
LTO_WRAP_DEFINERS = ("source/structures/structure_visibility.c", "port/linux/src/xbox_kernel.c",
                     "source/cseries/debug_memory.c",
                     # (not a wrap's: the converter borrows this unit's compile command for the tag schemas
                     # (convert_map/tag_schema.py, TEMPLATE_UNIT) and reads their tables back out of an ELF image,
                     # which -flto objects cannot give; keeping it out of LTO leaves the converter's sources, and so
                     # the map stamp, as they were)
                     "port/linux/game/cache_file_formats.c")
# (the mode units that call the netcode and wrap it, one_program_check's WRAPPERS: its table lists their references by
# object, which LTO would merge into the one temporary object; platform/src names)
LTO_NET_PLATFORM = ("dc_network_distributed.c", "dc_kos_net.c", "dc_one_program.c")
# (the network builds' wraps (--network-mp's three, --one-program's NET_ENTRY_POINTS, 27 names): all defined in the
# netcode's three units, which stay out of LTO so that every caller keeps the name undefined and ld's --wrap reaches it;
# they are NET_SECTION_UNITS besides, whose .bss the linker script places by the object's name)
LTO_NET_DEFINERS = ("port/linux/game/network_damage.c", "port/linux/game/network_objects.c",
                    "port/linux/game/network_distributed.c")

# OpenCE's game-side units (port/linux/game) the Dreamcast leaves out: they
# serve features of the PC builds only. The tag validator and its schemas
# (3.2 MB; converted maps are checked when they are made instead), map
# sharing (Custom Edition maps), and voice chat. What
# the game calls in them is stood in for (dreamcast/src: dc_tag_validate.c,
# dc_map_share.c, dc_network_voice.c). The Custom Edition map lists are
# kept, for the stock levels, with room for no maps (custom_edition_maps.c).
DC_EXCLUDED_GAME_UNITS = {
    "tag_validate.c", "tag_validate_report.c",
    "tag_schema_collision.c", "tag_schema_effects.c", "tag_schema_groups.c", "tag_schema_models.c",
    "tag_schema_objects.c", "tag_schema_render.c", "tag_schema_scenario.c",
    "map_share.c", "map_share_files.c",
    "network_voice.c",
}

# OpenCE's distributed netcode (port/linux/NETCODE.md): its host and clients,
# network co-op, the AI's and damage's sync, the kick vote, and the scripted
# test sessions. With no network on the Dreamcast (dc_xbox_net.c: the link
# is down) they are left out, 0.9 MB of .bss, and dreamcast/src/dc_network_
# distributed.c stands in for what the game calls in them, as a game with no
# network has it. build.py --network compiles them back in, at the Xbox's
# 16 players over 4 machines (halo_port_limits.h), for a network disc.
DC_NETWORK_GAME_UNITS = {
    "network_objects.c", "network_damage.c", "network_coop.c", "network_actors.c", "network_distributed.c",
    "coop_enemies.c", "coop_scripts.c", "coop_spectate.c", "network_votekick.c", "network_test.c",
}
# the multiplayer set of them (build.py --network-mp, LAN M1: the network
# disc): the host and its clients, objects, damage and the scripted
# sessions, with no network co-op and no AI, and no kick vote (the user,
# 2026-11-03: to come back later). What the game calls in the others is
# dc_network_distributed.c's, as in a local game
DC_NETWORK_MP_GAME_UNITS = {
    "network_objects.c", "network_damage.c", "network_distributed.c", "network_test.c",
}

# the game's two discs (build.py --disc): campaign and multiplayer ship apart,
# and each program leaves out the other mode's code, so that its image is
# smaller and its heap larger (the fixed regions sit at the top of RAM in
# every program since phase DISC2: halo_port_capacity.h; the log, the project log,
# "Two discs: campaign and multiplayer"). Each entry is a unit of the OpenCE tree, or a
# folder of it (a trailing /). A --network build, a disc of its own with
# network co-op, keeps both modes.
DISCS = ("campaign", "multiplayer")
# the playthrough routes (--route; dreamcast/src/dc_game_test.c's route_steps, HALO_DC_ROUTE their index + 1)
# (the game variants game_engine_get_variant_by_name builds, in the order of dc_game_test.c's playtest_gametypes;
# slayer and ctf first, as the play disc's D-pad changes between those two)
PLAYTEST_GAMETYPES = ("slayer", "ctf", "oddball", "king", "race", "team_slayer", "team_oddball", "team_king",
                      "team_race", "ironctf", "rally", "stalker", "elimination", "accumulation")
ROUTES = ("bloodgulch", "hangemhigh", "bloodgulch-views", "sidewinder-views", "damnation-fog-views",
          "beavercreek-fog-views", "chillout-fog-views")
# what only the campaign runs, left out of the multiplayer disc: the AI (a
# multiplayer map has no encounters, and its units no actors), which
# dreamcast/src/dc_campaign_units.c stands in for as a game with no actors
# has it
DC_CAMPAIGN_GAME_UNITS = (
    "source/ai/",
)
# what only multiplayer runs, left out of the campaign disc: the multiplayer
# game engines (slayer, ctf, oddball, king, race and the stub; their list and
# their announcer), and the system link and split screen games' networking and
# transport, which dreamcast/src/dc_multiplayer_units.c stands in for as a
# local game with no engine (a campaign's) has them. game_engine.c (overlaid)
# reads its engine as the NULL it is there (HALO_DC_DISC_CAMPAIGN)
DC_MULTIPLAYER_GAME_UNITS = (
    "source/game/game_engine_ctf.c", "source/game/game_engine_slayer.c", "source/game/game_engine_oddball.c",
    "source/game/game_engine_king.c", "source/game/game_engine_race.c", "source/game/game_engine_stub.c",
    "source/game/game_engine_list.c", "source/game/game_engine_multiplayer_sounds.c",
    "source/networking/", "source/bungie_net/network/",
)
# and what neither disc runs, left out of every build: the game's debug
# displays (render_debug.c's shapes and strings, collision_debug.c's sprays,
# the AI's ai_debug.c), and the Windows stack walk of an error's report (no
# symbols to walk on the Dreamcast), which dreamcast/src/dc_debug_units.c
# stands in for as a game with those displays off has them
# the functions --phase-timers wraps (dreamcast/src/dc_phase_timers.c's
# halo_dc_phase_wrapped, the same list)
PHASE_WRAPPED = ("game_time_update", "game_tick", "objects_update", "effects_update", "game_engine_update",
                 "director_update", "observer_update", "hud_update", "input_update", "process_ui_widgets",
                 "sound_render", "render_frame", "render_objects", "structure_render_lightmaps",
                 "main_present_frame", "unit_update", "biped_update", "weapon_update", "item_update",
                 # (phase N9's probe: the tick's per-player parts, preparation's,
                 # the HUD's and the draw lines' set-up)
                 "units_update", "players_update_before_game", "players_update_after_game",
                 "first_person_weapons_update", "player_effect_update", "antennas_update",
                 "structure_visibility_compute", "lights_preprocess_scene", "structure_render_preprocess",
                 "first_person_weapon_render_update", "first_person_weapon_draw", "hud_draw_screen",
                 "game_engine_post_rasterize_objects", "render_ui_widgets", "render_sky",
                 "rasterizer_lens_flares_submit_occlusion_tests", "rasterizer_lens_flares_draw",
                 "render_particles", "particle_systems_render", "rasterizer_transparent_geometry_draw",
                 "structure_render_diffuse_texture", "lights_render_diffuse", "structure_render_fog",
                 "structure_render_fog_screen", "structure_render_transparent_geometry",
                 "object_type_update", "vehicle_update", "scenery_update", "device_update", "machine_update",
                 "projectile_update", "garbage_update")

# PROBE: the functions --hud-census wraps (dreamcast/src/dc_hud_census.c's
# halo_dc_hud_census_wrapped, the same list)
HUD_CENSUS_WRAPPED = ("interface_draw_screen", "progress_bar_eachframe", "hud_draw_screen", "motion_sensor_tick",
                      "hud_render_weapon_interface", "hud_render_unit_interface", "hud_render_nav_points",
                      "hud_render_damage_indicators", "hud_messaging_update", "hud_render_timer",
                      "game_engine_post_rasterize", "game_engine_post_rasterize_objects", "rasterizer_screen_effect",
                      "rasterizer_screen_flash", "interface_draw_fullscreen_overlays", "hud_play_unit_sounds",
                      "render_ui_widgets", "motion_sensor_draw_screen", "hud_draw_meter", "hud_draw_numbers",
                      "hud_draw_static_element", "hud_draw_bitmap", "hud_draw_bitmap_direct",
                      "rasterizer_draw_string", "rasterizer_draw_unicode_string", "draw_string_and_hack_in_icons",
                      "_rasterizer_psuedo_dynamic_screen_quad_draw")
# PROBE: the draw items and PVR calls --item-census wraps (dreamcast/src/dc_item_census.c, phase N36)
ITEM_CENSUS_WRAPPED = ("dc_pvr_triangles", "dc_pvr_triangles_interleaved", "dc_pvr_strips", "dc_pvr_floor_strips",
                       "dc_pvr_staged_strips", "dc_pvr_staged_triangles_interleaved", "dc_pvr_quads", "dc_pvr_quad_runs",
                       "dc_native_environment_lightmap_draw", "dc_native_environment_fog_draw",
                       "dc_native_environment_diffuse_texture_draw", "dc_native_environment_reflection_mask_draw",
                       "dc_native_environment_reflection_draw", "dc_native_environment_empty_draws",
                       "dc_native_model_begin", "dc_native_model_draw", "dc_native_model_parts_draw",
                       "dc_native_transparent_draw", "dc_native_transparent_triangles_draw", "dc_native_sprites_draw",
                       "dc_native_effect_triangles_draw", "dc_native_decals_draw",
                       "rasterizer_transparent_geometry_group_draw", "dc_native_text_draw",
                       "dc_native_screen_quad_draw")
# PROBE: the functions --tick-census wraps (dreamcast/src/dc_tick_census.c, phase N37)
TICK_CENSUS_WRAPPED = ("objects_update", "object_type_update", "game_tick", "render_frame", "light_refresh_connection",
                       "lights_illumination_at_point", "structure_test_vector", "collision_test_vector",
                       "collision_get_features_in_sphere", "object_get_marker_by_name", "cluster_partition_reconnect",
                       "lights_distant_lighting_at_point", "tag_get", "object_get_and_verify_type")
# MEASUREMENT: the functions --campaign-census wraps (dreamcast/src/dc_campaign_census.c, phase CM1; campaign disc
# only, disjoint from PHASE_WRAPPED so that a census build takes --phase-timers too)
CAMPAIGN_CENSUS_WRAPPED = ("ai_update", "actors_update", "encounters_update", "ai_conversation_update", "hs_update",
                           "actor_perception_update", "actor_situation_update", "actor_action_update",
                           "actor_action_control", "actor_destination_update", "actor_move_update",
                           "actor_look_update", "actor_combat_update", "path_state_find", "collision_test_vector",
                           "game_state_data_new", "game_state_memory_pool_new")
DC_DEBUG_GAME_UNITS = (
    "source/render/render_debug.c", "source/physics/collision_debug.c", "source/ai/ai_debug.c",
    "source/cseries/stack_walk_windows.c",
)
# and what a RELEASE build (--release-cut, phase REL, an internal note) leaves out on top: the game's own
# timing and debug hooks, which a disc nobody measures never reads. dreamcast/src/dc_release_stubs.c stands in for what the
# game calls in them (as a game with those displays off has it: dc_debug_units.c's pattern), dc_release_kos.c for KOS's
# banner and its dcload and framebuffer consoles. Each unit's callers were checked with ld's --cref (the Result)
DC_RELEASE_CUT_GAME_UNITS = (
    "source/cseries/profile.c", "source/rasterizer/rasterizer_frame_statistics.c", "source/main/console.c",
    "source/rasterizer/xbox/rasterizer_xbox_profile.c", "source/rasterizer/rasterizer_debug.c",
    "source/rasterizer/xbox/rasterizer_xbox_debug.c", "source/networking/telnet_console.c", "source/main/debug_keys.c",
)
# (phase OP3: terminal.c too, with --release-cut and not --keep-terminal; dc_release_stubs.c's stand-ins)
DC_RELEASE_CUT_TERMINAL = "source/interface/terminal.c"
# (phase N153's HT-L, the project plan D242: the effect trim's masks' heap at most, KB: the console fights' peak at 1 view (Beaver
# Creek 17.3) and 40%; the hosted Damnation fight at 1 view reads 1,185 KB free with 9.5 KB of masks, Flycast)
EFFECT_TRIM_CAP_KB = 24
DISC_GAME_UNITS = {"campaign": DC_MULTIPLAYER_GAME_UNITS, "multiplayer": DC_CAMPAIGN_GAME_UNITS}
DISC_STAND_INS = {"campaign": "dc_multiplayer_units.c", "multiplayer": "dc_campaign_units.c"}

# OpenCE platform units (port/linux/src) the Dreamcast build compiles as they
# are: the game's pooled globals, the MSVC C runtime, the 16-bit wide strings
OPENCE_PLATFORM_UNITS = [
    "halo_linker_common.c", "msvc_crt.c", "msvc_wide.c",
    "xbdm.c",         # the debug monitor: no modules to walk
    "bink_null.c",    # Bink video: none, as OpenCE's builds
    "xbox_kernel.c",  # threads, events, critical sections, time
    "xbox_xapi.c",
    "xbox_files.c",
    # Direct3D 8's resources as OpenCE keeps them; the device itself is the
    # Dreamcast's, on the PowerVR (dreamcast/src/dc_xbox_pvr.c), in place of
    # OpenCE's OpenGL one (d3d8_gl.c and its shader translators)
    "d3d8_resources.c",
    "xbox_textures.c",  # the Xbox's texture formats (swizzled, DXT), overlaid
    # DirectSound as OpenCE mixes it; with no SDL audio (dc_xbox_platform.c)
    # its silent clock drains the voices in real time. The AICA replaces it
    "dsound_sdl.c",
]

OPENCE_POSIX_UNITS = ["posix_files.c"]

# SDL3's headers (Homebrew's: brew install sdl3), for the declarations of the
# D3D8 units above; nothing of SDL is linked (dc_platform.c). Without Homebrew (Linux, the PC clone:
# an internal note), HALO_SDL3_INCLUDE or ~/toolchains/include (a copy of the Mac's SDL3 headers)
SDL3_INCLUDE = Path(os.environ.get("HALO_SDL3_INCLUDE") or
                    ("/opt/homebrew/include" if Path("/opt/homebrew/include/SDL3").is_dir() else Path.home() / "toolchains/include"))


def kos_environment() -> dict:
    """the KOS environment (environ.sh) as a dictionary"""
    environ = Path(os.environ.get("KOS_BASE", Path.home() / "toolchains/dc/kos")) / "environ.sh"
    if not environ.exists():
        sys.exit(f"no KOS environment at {environ}: set KOS_BASE")
    output = os.popen(f"bash -c 'source {shlex.quote(str(environ))} >/dev/null && env -0'").read()
    return dict(entry.split("=", 1) for entry in output.split("\0") if "=" in entry)


# the tag cache's size when the build sets it (--tag-cache-size), in place of
# halo_port_capacity.h's; make_disc.sh links the maps to it too
TAG_CACHE_SIZE_FILE = "tag_cache_size"
# (a build's move of its fixed regions from the top of 16 MB, read by make_disc.sh too: DEVELOPMENT, --ram32-layout's
# and --profile-generate's to the top of 32 MB; DIAGNOSTIC, --watch-vblank's guard's 16 KB down)
FIXED_RAISE_FILE = "fixed_raise"
# (--watch-vblank: the guard after the tag cache, dc_xbox_memory.c's TAG_CACHE_GUARD_SIZE)
WATCH_VBLANK_GUARD_SIZE = 0x4000
# a build with the distributed netcode (--network) has this file, for
# make_disc.sh and the converter
NETWORK_FILE = "network"
# (a --network-mp build's disc_mode is this: its units are the multiplayer disc's, and since phase DISC2 its maps
# too, linked to the same tag cache address: the top of RAM less the tag cache's size)
NETWORK_MP_DISC = "network_mp"
# the disc the build is for (--disc), for make_disc.sh and the converter
DISC_FILE = "disc_mode"
# (phase CM2: a --campaign-pools build has this file: the game state's size is the campaign pools' one, capacity_value)
CAMPAIGN_POOLS_FILE = "campaign_pools"
# build.py's options for this build (make_disc.sh --hardware copies it)
OPTIONS_FILE = "build_options.txt"


def write_build_id(path: Path, scene: str) -> None:
    """the build's commit (a + when the tree has changes) and bench scene, as
    C (dc_bench.c's QR code names them): written when they change, so the
    program relinks only then"""
    commit = os.popen(f"git -C {shlex.quote(str(ROOT))} rev-parse --short HEAD 2>/dev/null").read().strip() or "none"
    if os.popen(f"git -C {shlex.quote(str(ROOT))} status --porcelain --untracked-files=no 2>/dev/null").read().strip():
        commit += "+"
    text = ("/* generated by dreamcast/build.py (--write-build-id): do not edit */\n"
            f"const char halo_dc_build_commit[] = \"{commit}\";\n"
            f"const char halo_dc_build_scene[] = \"{scene or '-'}\";\n")
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def build_disc(build_dir: Path | None) -> str | None:
    """the disc a build directory's program is for (None: a --network build,
    which has both modes)"""
    if build_dir and (build_dir / NETWORK_FILE).exists():
        return None
    if build_dir and (build_dir / DISC_FILE).exists():
        return (build_dir / DISC_FILE).read_text().strip()
    return "multiplayer"


def capacity_value(name: str, build_dir: Path | None = None) -> int:
    """a value of dreamcast/include/halo_port_capacity.h (the tag cache's
    size: the build's, when it sets one; otherwise the build's own value
    where it has one: a --network build's HALO_DC_NETWORK_ one, a disc's
    HALO_DC_CAMPAIGN_ or HALO_DC_MULTIPLAYER_ one); the fixed addresses
    computed from the top of RAM and the tag cache's size, moved by the
    build's fixed_raise (--ram32-layout, --watch-vblank)"""
    raise_by = 0
    if name in FIXED_ADDRESSES and build_dir and (build_dir / FIXED_RAISE_FILE).exists():
        raise_by = int((build_dir / FIXED_RAISE_FILE).read_text().strip(), 0)
    if name in FIXED_ADDRESSES and name != "HALO_DC_FIXED_TOP":
        # (phase DISC2: the fixed regions at the top of RAM, the tag cache's address its size under the top, the game
        # state's under it; the image's length moves neither)
        tag_cache = capacity_value("HALO_DC_FIXED_TOP", build_dir) - capacity_value("HALO_PORT_TAG_CACHE_SIZE", build_dir)
        if name == "HALO_PORT_TAG_CACHE_BASE_ADDRESS":
            return tag_cache
        return tag_cache - capacity_value("HALO_PORT_GAME_STATE_CPU_SIZE", build_dir) - capacity_value("HALO_PORT_GAME_STATE_GPU_SIZE", build_dir)
    return raise_by + _capacity_value(name, build_dir)


# (the values a build's fixed_raise moves, --ram32-layout's and --watch-vblank's: halo_port_capacity.h's HALO_DC_RAISED;
# the others are computed from the top)
FIXED_ADDRESSES = ("HALO_DC_FIXED_TOP", "HALO_DC_FIXED_BASE", "HALO_PORT_GAME_STATE_BASE_ADDRESS",
                   "HALO_PORT_TAG_CACHE_BASE_ADDRESS")


def _capacity_value(name: str, build_dir: Path | None = None) -> int:
    if name == "HALO_PORT_TAG_CACHE_SIZE" and build_dir and (build_dir / TAG_CACHE_SIZE_FILE).exists():
        return int((build_dir / TAG_CACHE_SIZE_FILE).read_text().strip(), 0)
    text = (DC_DIR / "include/halo_port_capacity.h").read_text()
    disc = build_disc(build_dir)
    prefix = f"HALO_DC_{disc.upper()}_" if disc else "HALO_DC_NETWORK_"
    if build_dir and (build_dir / CAMPAIGN_POOLS_FILE).exists():
        # (phase CM2, --campaign-pools: the game state's size the campaign's pools leave, the header's HALO_DC_CAMPAIGN_POOLS_ value)
        pools = re.search(rf"^#define HALO_DC_CAMPAIGN_POOLS_{re.sub('^HALO_(DC|PORT)_', '', name)} (0x[0-9A-Fa-f]+|\d+)",
                          (DC_DIR / "include/halo_port_capacity.h").read_text(), re.M)
        if pools:
            return int(pools.group(1), 0)
    own = re.search(rf"^#define {prefix}{re.sub('^HALO_(DC|PORT)_', '', name)} (0x[0-9A-Fa-f]+|\d+)", text, re.M)
    if own:
        return int(own.group(1), 0)
    match = re.search(rf"^#define {name} (0x[0-9A-Fa-f]+|\d+)", text, re.M)
    if not match:
        sys.exit(f"halo_port_capacity.h defines no {name}")
    return int(match.group(1), 0)


def check_tag_cache(build_dir: Path) -> None:
    """every staged map fits the tag cache: the trim reports
    (build/dreamcast/trim/<name>.json, make_disc.sh) say what each map's tag
    data and largest BSP take, and what they were linked to"""
    base, size = capacity_value("HALO_PORT_TAG_CACHE_BASE_ADDRESS", build_dir), capacity_value("HALO_PORT_TAG_CACHE_SIZE", build_dir)
    largest, problems = None, []
    for report in sorted((build_dir / "trim").glob("*.json")):
        if not (build_dir / "disc/maps" / f"{report.stem}.map").exists():
            continue  # (a map no longer staged)
        trim = json.loads(report.read_text())["sections"]["trim"]
        # (what it needs: its tag data's end rounded up to the 4 KB its
        # largest BSP is placed below; older reports have only the sum)
        resident = trim.get("needs", trim["resident"][1])
        if largest is None or resident > largest[1]:
            largest = (report.stem, resident)
        if resident > size or trim["linked_to"] != base:
            problems.append(f"{report.stem}.map needs {resident:#x} bytes of tag cache")
        elif trim.get("tag_cache") != [base, size]:
            problems.append(f"{report.stem}.map was linked to another tag cache: make_disc.sh again")
    if problems:
        sys.exit(f"halo: the staged maps and the tag cache ({size:#x}, HALO_PORT_TAG_CACHE_SIZE in "
                 "halo_port_capacity.h) disagree: " + "; ".join(problems))
    if largest:
        print(f"tag cache {size:#x}: the largest map, {largest[0]}.map, takes {largest[1]:#x} "
              f"({(size - largest[1]) // 1024} KB spare)")


# (--pgo-layout: the program's own objects, whose cold parts go after all hot code; KOS's and the C library's stay where
# they were, disc 98's rule)
PGO_OWN_OBJECTS = "*obj/game/* *obj/platform/*"
# (.text.* less .text.unlikely and .text.unlikely.*, as globs: fnmatch has no negation of a word, so each prefix of
# "unlikely" with its next letter excluded, and each prefix alone)
_UNLIKELY = "unlikely"
NOT_UNLIKELY_TEXT = " ".join(
    [f".text.{_UNLIKELY[:i]}[!{_UNLIKELY[i]}]*" for i in range(len(_UNLIKELY))] +
    [f".text.{_UNLIKELY[:i]}" for i in range(1, len(_UNLIKELY))] +
    [".text.unlikely[!.]*"])


# (phase OP1, --one-program: the network modes' fixed buffers, one NOLOAD section directly under the game state,
# .halo_net (an internal note, section 2): the netcode units' .bss and what net-lean.patch puts in
# .halo_net.kos (the adapter's two thread stacks and its receive ring). Heap in split screen; dc_one_program.c lowers
# the heap's limit to its start while a network mode is on. Its room is fixed, so the section's address does not move
# with its contents; the link fails if they outgrow it)
# (each as its path ends: dc_network_distributed.o is not one of them; network_test.o is not netcode, below)
NET_SECTION_UNITS = tuple(f"port/linux/game/{name}.o" for name in
                          ("network_damage", "network_objects", "network_distributed"))
# (the netcode's entry points the game calls, from --cref (every reference from outside the four units to a symbol in
# them, LAN M1's build of 2026-11-14): each goes through dc_network_distributed.c's __wrap_, which calls the netcode while
# a network mode is on and the local stand-in otherwise (a split screen game runs as the game's own network server, and
# must never reach the netcode while its section is heap). The net line's three (dc_kos_net.c) are wrapped there. The
# maths copies network_objects.o also defines (distance_squared3d and the like: pure, no state) are not wrapped)
NET_ENTRY_POINTS = (
    "distributed_player_from_byte", "distributed_player_ping", "distributed_player_to_byte",
    "network_damage_aftermath", "network_damage_deals", "network_damage_killer_score", "network_damage_note_grenade",
    "network_damage_player_effect", "network_damage_replaying_kill",
    "network_distributed_ban", "network_distributed_banned", "network_distributed_kick", "network_distributed_new_game",
    "network_distributed_player_killed", "network_distributed_player_picked_up",
    "network_objects_client_picked_up_weapon", "network_objects_creating_host_object", "network_objects_damage_animation",
    "network_objects_may_delete", "network_objects_new_object_index", "network_objects_placed",
    # (network_test.c, the scripted sessions, runs in both modes: its .bss is the image's, 0.7 KB, and it hosts a split
    # screen game too; its three statistics reads are wrapped)
    "network_distributed_statistics", "network_distributed_item_statistics", "network_damage_statistics",
)
NET_SECTION_SIZE = 0x28000
# (phase ND, B3: the section with the diet's tables, 128 KB of .bss and the stacks and ring: what the link used, rounded
# up; --no-net-diet keeps 0x28000)
NET_SECTION_SIZE_DIET = 0x24000


def read_data_sets(path: Path) -> tuple[list, int | None]:
    """--data-sets FILE (PROBE, phase N137): lines "SECTION SIZE PHASE" (hex size and phase: the section's start
    address modulo 16 KB), one "STACK PHASE" (the game's thread's stack top modulo 16 KB) and one "ARENA SIZE" (the
    block's size, so that both builds of an A/B leave the rest of .bss at the same addresses); # comments"""
    sections, stack = [], None
    for line in path.read_text().splitlines():
        words = line.split("#")[0].split()
        if not words:
            continue
        if words[0] == "STACK":
            stack = int(words[1], 16)
        elif words[0] == "ARENA":
            sections.append(("ARENA", int(words[1], 16), 0))
        else:
            sections.append((words[0], int(words[1], 16), int(words[2], 16)))
    return sections, stack


def data_sets_script(sections: list) -> str:
    """the --data-sets block: each section at the lowest offset from the block's start, past the one before, whose
    value modulo 16 KB is its phase; the next section is the one that wastes least"""
    arena = next((entry[1] for entry in sections if entry[0] == "ARENA"), None)
    left, at, out, waste = [entry for entry in sections if entry[0] != "ARENA"], 0, [], 0
    while left:
        def place(entry):
            pos = at + ((entry[2] - at) % 0x4000)
            return pos - at, pos
        best = min(left, key=lambda entry: place(entry)[0])
        gap, pos = place(best)
        waste += gap
        out.append(f"   . = _halo_dc_data_sets + {pos:#x};\n   KEEP(*({best[0]}))\n")
        at = pos + best[1]
        left.remove(best)
    print(f"build.py: --data-sets: {len(out)} sections in {at:#x} bytes, {waste} of them gaps")
    if arena is not None:
        # (the sizes carry slack: ld itself refuses an ARENA the sections overran, "cannot move location counter
        # backwards")
        out.append(f"   . = _halo_dc_data_sets + {arena:#x};\n")
    return ("   . = ALIGN(0x4000);\n   _halo_dc_data_sets = .;\n" + "".join(out) +
            "   _halo_dc_data_sets_end = .;\n")


def write_linker_script(kos: dict, build_dir: Path, hot_functions: list | None = None, data_align: int = 0,
                        pgo_layout: bool = False, gcov_info: bool = False, net_section: bool = False,
                        net_section_size: int = NET_SECTION_SIZE, clb_probe: bool = False,
                        data_sets: list | None = None) -> Path:
    """KOS's linker script with the Dreamcast's fixed regions (the game state
    and the tag cache: halo_port_capacity.h) at the top of RAM, after end
    (phase DISC2: the heap runs from end up to them, mm-fixed-top.patch's
    limit); and hot_functions' code
    first in .text, together and in their order (-ffunction-sections: each
    function's section is .text.NAME, a compiler's clone .text.NAME.*), so
    the SH-4's 8 KB direct-mapped instruction cache holds them without their
    evicting one another (--hot-functions)"""
    script = (Path(kos["KOS_BASE"]) / "utils/ldscripts/shlelf.xc").read_text()
    text_input = "    *(.text .stub .text.* .gnu.linkonce.t.*)\n"
    if script.count(text_input) != 1:
        sys.exit("KOS's shlelf.xc has changed: find .text's input sections")
    text_rest = text_input
    if pgo_layout:
        # (--pgo-layout, phase P: the program's own cold parts, .text.unlikely.NAME (a function's blocks the profile
        # never ran, NAME.cold, or a whole function never run), after all hot code. Every other file's, KOS's and the C
        # library's, keep their place among the rest in the same statement: EXCLUDE_FILE takes only our objects')
        text_rest = (f"    *(.text .stub {NOT_UNLIKELY_TEXT} EXCLUDE_FILE({PGO_OWN_OBJECTS}) .text.unlikely "
                     f"EXCLUDE_FILE({PGO_OWN_OBJECTS}) .text.unlikely.* .gnu.linkonce.t.*)\n"
                     "    /* halo: --pgo-layout, the program's cold parts */\n" +
                     "".join(f"    {pattern}(.text.unlikely .text.unlikely.*)\n" for pattern in PGO_OWN_OBJECTS.split()))
    if hot_functions:
        # (after KOS's startup code: the boot jumps to the image's first byte; with --pgo-layout a hot function's
        # section may be .text.hot.NAME)
        hot = (lambda name: f"    *(.text.{name} .text.{name}.* .text.hot.{name} .text.hot.{name}.*)\n") if pgo_layout \
            else (lambda name: f"    *(.text.{name} .text.{name}.*)\n")
        script = script.replace(text_input, "    *_kos_startup.o(.text)\n    /* halo: --hot-functions */\n" +
                                "".join(hot(name) for name in hot_functions) + text_rest)
    elif pgo_layout:
        script = script.replace(text_input, text_rest)
    if gcov_info:
        # (DEVELOPMENT, --profile-generate: each instrumented unit's gcov_info pointer, -fprofile-info-section, for
        # dc_profile_dump.c's __gcov_info_to_gcda)
        interp = "  .interp         : { *(.interp) }\n"
        if script.count(interp) != 1:
            sys.exit("KOS's shlelf.xc has changed: find .interp")
        # (C's __gcov_info_start is ___gcov_info_start on SH: its symbols take a leading underscore)
        script = script.replace(interp, "  .gcov_info      :\n  {\n    PROVIDE (___gcov_info_start = .);\n"
                                "    KEEP (*(.gcov_info))\n    PROVIDE (___gcov_info_end = .);\n  }\n" + interp)
    if data_align:
        # (--data-align: the read-only data and everything after it start on a boundary of their own, so a change of
        # the code's size or order leaves the static data's cache sets where they were: a layout A/B that measures the
        # code alone; phase N95)
        etext = "  PROVIDE (__etext = .);\n"
        if script.count(etext) != 1:
            sys.exit("KOS's shlelf.xc has changed: find where .text ends")
        script = script.replace(etext, f"  . = ALIGN({data_align:#x});\n" + etext)
    if clb_probe:
        # (PROBE, phase CLB: dc_clb_probe.c's object, built without LTO, out of the game's sections: its code (section
        # .clb_text) and read-only data in a 16 KB block at .text's end, its .bss in a 16 KB block at .bss's end, so that
        # every address of the game's moves by a multiple of 16 KB and keeps its cache sets, the operand cache's and the
        # instruction cache's)
        clb_text = "    /* .gnu.warning sections are handled specially by elf32.em.  */\n"
        clb_bss = "   *(.bss .bss.* .gnu.linkonce.b.*)\n   *(COMMON)\n"
        if script.count(clb_text) != 1 or script.count(clb_bss) != 1:
            sys.exit("KOS's shlelf.xc has changed: find .text's end and .bss's input sections (HALO_DC_PROBE_CLB)")
        script = script.replace(clb_text, "    _halo_dc_clb_text = .;\n    KEEP(*(.clb_text))\n"
                                "    *dc_clb_probe.o(.rodata .rodata.*)\n    . = _halo_dc_clb_text + 0x4000;\n" + clb_text)
        script = script.replace(clb_bss, "   EXCLUDE_FILE(*dc_clb_probe.o) *(.bss .bss.* .gnu.linkonce.b.*)\n"
                                "   EXCLUDE_FILE(*dc_clb_probe.o) *(COMMON)\n   _halo_dc_clb_bss = .;\n"
                                "   *dc_clb_probe.o(.bss .bss.* COMMON)\n   . = _halo_dc_clb_bss + 0x4000;\n")
    if data_sets:
        # (PROBE, phase N137: --data-sets, the hot static objects first in .bss, in a 16 KB aligned block, each at the
        # offset in a 16 KB window that puts it on the operand cache's sets the file names; the block's gaps are not
        # filled (the A/B's two builds both have the block, only the offsets differ))
        bss_input = "   *(.bss .bss.* .gnu.linkonce.b.*)\n"
        if script.count(bss_input) != 1:
            sys.exit("KOS's shlelf.xc has changed: find .bss's input sections (--data-sets)")
        script = script.replace(bss_input, data_sets_script(data_sets) + bss_input)
    anchor = "  _end = .; PROVIDE (end = .);"
    if script.count(anchor) != 1:
        sys.exit("KOS's shlelf.xc has changed: find where _end is set")
    base = capacity_value("HALO_DC_FIXED_BASE", build_dir)
    net = []
    if net_section:
        # (--one-program: the netcode units' .bss out of .bss, into .halo_net; their few initialised words (.data)
        # together in .data, between two symbols, so that dc_one_program.c gives them their first values again at each
        # network mode's start, as the section's zeroing does the rest)
        units = " ".join(f"*{name}" for name in NET_SECTION_UNITS)
        bss_input = "   *(.bss .bss.* .gnu.linkonce.b.*)\n"
        data_input = "    *(.data .data.* .gnu.linkonce.d.*)\n"
        if script.count(bss_input) != 1 or script.count(data_input) != 1:
            sys.exit("KOS's shlelf.xc has changed: find .bss's and .data's input sections")
        script = script.replace(bss_input, f"   EXCLUDE_FILE({units}) *(.bss .bss.* .gnu.linkonce.b.*)\n")
        script = script.replace(data_input, "    . = ALIGN(4);\n    _halo_dc_net_data_start = .;\n" +
                                "".join(f"    *{name}(.data .data.*)\n" for name in NET_SECTION_UNITS) +
                                "    . = ALIGN(4);\n    _halo_dc_net_data_end = .;\n" + data_input)
        net = [
            "  /* halo: --one-program, the network modes' fixed buffers under the game state: heap in split screen",
            "     (dc_one_program.c lowers the heap's limit to _halo_dc_net_start while a network mode is on) */",
            f"  .halo_net {base - net_section_size:#x} (NOLOAD) :",
            "  {",
            "    _halo_dc_net_start = .;",
            *(f"    *{name}(.bss .bss.* COMMON)" for name in NET_SECTION_UNITS),
            "    . = ALIGN(32);",
            "    KEEP(*(.halo_net.kos))",
            "    . = ALIGN(32);",
            "    _halo_dc_net_end = .;",
            "  }",
            f'  ASSERT(_halo_dc_net_end <= {base:#x}, "halo: the network section has outgrown its room under the '
            'game state: raise build.py NET_SECTION_SIZE")',
            f'  ASSERT(_end <= {base - net_section_size:#x}, "halo: the image has grown into the network section")',
        ]
    # (after end: the heap starts at end and runs up to the fixed regions, KOS's mm_sbrk stopped at base by
    # mm-fixed-top.patch; the image's length moves neither region, so every program's maps link to one tag cache)
    fixed = "\n".join([
        "",
        "  /* halo: the game state and the tag cache, at fixed addresses at the top of RAM",
        "     (dreamcast/include/halo_port_capacity.h, dreamcast/src/dc_xbox_memory.c); the heap runs",
        "     from end up to them (dreamcast/tools/kos/mm-fixed-top.patch) */",
        f'  ASSERT(_end <= {base:#x}, "halo: the image has grown into the fixed regions at the top of RAM: '
        'it leaves no heap")',
        f"  _halo_dc_heap_top = {base:#x};",
        f"  .halo_fixed {base:#x} (NOLOAD) :",
        "  {",
        "    KEEP(*(.halo_fixed.0))",
        "    KEEP(*(.halo_fixed.1))",
        "    KEEP(*(.halo_fixed.2))",
        "  }",
        *net,
    ])
    # (KOS's ten sections for code kept in the instruction cache, .sub0 to
    # .sub9, each aligned to its 8 KB: empty, as nothing here uses them, they
    # still put .init at the next 8 KB, up to 8 KB of the image's room lost)
    script, subs = re.subn(r"  \.sub\d : ALIGN\(ICACHE_SIZE\) \{.*?\n  \}\n  ASSERT\([^\n]*\n", "", script,
                           flags=re.S)
    if subs != 10:
        sys.exit("KOS's shlelf.xc has changed: find its .sub sections")
    path = build_dir / "halo_dc.xc"
    text = script.replace(anchor, anchor + fixed)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)
    return path



SH4ZAM_SUBMODULE = DC_DIR / "third_party/sh4zam"


def build_sh4zam(override):
    """The SH4ZAM library (the submodule at its pin, or an --sh4zam-dir override), built with kos-cmake when it is
    missing or was built from another commit. Returns the path of libsh4zam.a."""
    source = (override or SH4ZAM_SUBMODULE).resolve()
    out = source / "build" if override else ROOT / "build/sh4zam"
    library = out / "libsh4zam.a"
    if not (source / "CMakeLists.txt").exists():
        sys.exit(f"--sh4zam: no SH4ZAM at {source}: git submodule update --init dreamcast/third_party/sh4zam")
    head = subprocess.run(["git", "-C", str(source), "rev-parse", "HEAD"], capture_output=True, text=True).stdout.strip()
    stamp = out / "PIN"
    if library.exists() and stamp.exists() and stamp.read_text().strip() == head:
        return library
    if not shutil.which("kos-cmake"):
        sys.exit("--sh4zam: kos-cmake not found: source ~/toolchains/dc/kos/environ.sh")
    out.mkdir(parents=True, exist_ok=True)
    print(f"building SH4ZAM {head[:8]} in {out}")
    # (what the port's pin was always built with; the library's own tests are off)
    subprocess.run(["kos-cmake", "-S", str(source), "-B", str(out), "-DSHZ_ENABLE_TESTS=off", "-DSHZ_BACKEND=SH4"],
                   check=True)
    subprocess.run(["cmake", "--build", str(out), "-j4"], check=True)
    if not library.exists():
        sys.exit(f"--sh4zam: the build left no {library}")
    stamp.write_text(head + "\n")
    return library


# (phase CM4-L) the multiplayer speed caches D1-D8 (an internal note section 4.5): their name for
# --campaign-keep-NAME, what each is, and the attribute of the --no- switch that turns it off
CAMPAIGN_CACHES = (
    ("static-merge", "D1, the static merge (D164)", "no_static_merge"),
    ("glass-short", "D6, the glass short path (D131/D137)", "no_glass_short"),
    ("native-sky", "D2, the kept sky (the native sky's records)", "no_native_sky"),
    ("lit-cache", "D3, the lit cache (D66)", "no_lit_cache"),
    ("hud-text-quads", "D4, the HUD's text quads (D85)", "no_hud_text_quads"),
    ("fp-lean", "D5, the first person's lean slots (S1, D118)", "no_fp_lean"),
    ("fused-kept", "D7, the fused transparent draw's kept words", "no_fused_kept"),
    ("walk-kept", "D8, walk-kept (N93, D87/D173)", "no_walk_kept"),
)
# which of them the campaign disc leaves off by default (measured: CM4-L's Result in the internal notes)
CAMPAIGN_CACHES_OFF = ("glass-short", "lit-cache", "fp-lean", "fused-kept")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--opence", type=Path, default=ROOT / "game",
                        help="the game's source tree (default game/: OpenCE vendored, game/UPSTREAM.md)")
    parser.add_argument("--build-dir", type=Path, default=None,
                        help="build/dreamcast (--network: build/dreamcast-network, --network-mp: "
                             "build/dreamcast-network-mp, each with its own maps)")
    parser.add_argument("--watchdog", action="store_true",
                        help="print the game thread's address and stack every 5 s, and every thread when no frame "
                             "is presented for 10 s (dreamcast/src/dc_watchdog.c)")
    parser.add_argument("--ta-census", type=int, default=0, metavar="FRAMES",
                        help="every FRAMES frames, log one frame's TA bytes and vertices by kind of draw, sent and "
                             "refused (dreamcast/src/dc_pvr.c)")
    parser.add_argument("--optional-hold", action="store_true",
                        help="phase OT's 2-view refusals (the project plan D156): a split view whose last frame wanted more than "
                             "its TA budget less 32 KB keeps twice the excess more from its optional passes (detail, "
                             "reflection), so its base maps keep the room (dc_pvr.c), off")
    parser.add_argument("--no-optional-hold", action="store_true", help="BISECTING: --optional-hold off")
    parser.add_argument("--ta-views", type=int, default=0, metavar="FRAMES",
                        help="DIAGNOSTIC (phase OT): every FRAMES frames in split screen, log each view's TA parameters "
                             "by estimate (sent/refused, the governor's level, the world's passes refused), on the "
                             "shipping path (--ta-census changes the draw path; dreamcast/src/dc_pvr.c)")
    parser.add_argument("--sky-cache", action="store_true",
                        help="PROTOTYPE: the sky's pass colours made once a meshlet and kept "
                             "(an internal note)")
    parser.add_argument("--effects-census", type=int, default=0, metavar="FRAMES",
                        help="DIAGNOSTIC: every FRAMES frames, log the effects line by class, ms and TA KB a frame "
                             "(dreamcast/src/dc_effects_census.c)")
    parser.add_argument("--microbench", action="store_true",
                        help="the console's costs in cycles (cache misses, prefetch, movca, store queues and DMA, "
                             "fpscr, the instruction cache, memcpy) measured at frame 60 and shown as QR codes "
                             "(dreamcast/src/dc_microbench.c)")
    parser.add_argument("--vertex-floor", action="store_true",
                        help="phase N13's vertex floor: hand-scheduled SH-4 vertex loops timed over the map's own "
                             "meshlets once it is loaded, shown as QR codes (dreamcast/src/dc_vertex_floor.c, "
                             "dc_vertex_floor_sh4.S)")
    parser.add_argument("--sound-ab", action="store_true",
                        help="the sound alternates every 30 s between phase 4's path and the one before it, the perf "
                             "overlay's third line ending a (now) or b (before) (dreamcast/src/dc_aica_sound.c)")
    parser.add_argument("--sound-log", action="store_true",
                        help="the perf overlay's fourth line shows the last underrun: its sound, the silence, and "
                             "the sound cache's read before it (dreamcast/src/dc_bench.c)")
    parser.add_argument("--sample-profile", nargs="?", const="all", choices=("all", "draw", "lines"), default=None,
                        help="sample the game thread's PC and caller every millisecond in real time for 20 s from "
                             "frame 300 (a --route build: from the route's begin to its end), and print them; "
                             "'draw': the pages' words go to the draw lines first; 'lines': the draw lines' 32-byte code blocks in "
                             "place of their functions (dreamcast/src/dc_sample_profile.c)")
    parser.add_argument("--fight-quiet", action="store_true",
                        help="PROBE (N96) with --test-fight: the fight's 10-second report and census not printed "
                             "(over dcload-ip each line is a round trip inside the frame; dc_game_test.c)")
    # (phase DSP, an internal note: the despawn rules; dreamcast/src/dc_despawn.c, game_engine.c's
    # purge. The user, 2026-11-12: "I think 10 seconds is long enough. Keep them all on": B1, S1 and D1 on by default
    # in the multiplayer disc (the project plan D103-D105); C1, C2, S2 and S3 stay off, S1 covering them)
    parser.add_argument("--despawn-bodies", type=float, default=None, metavar="SECONDS",
                        help="phase DSP B1 (GAMEPLAY; on by default in the multiplayer disc at 3 s since 2026-11-12, "
                             "10 s since 2026-11-13 (the user, after the playtest), the project plan D103): a body goes SECONDS after the death (the game: 30 s at rest), fading by "
                             "the game's cloak over --despawn-fade; one its own player still watches while waiting to "
                             "respawn is hidden, then deleted at the respawn (dc_despawn.c)")
    parser.add_argument("--no-despawn-bodies", action="store_true",
                        help="BISECTING: B1 off (bodies at rest go after the game's 30 s)")
    parser.add_argument("--despawn-fade", type=float, default=1.0, metavar="SECONDS",
                        help="with --despawn-bodies: the cloak fade's length before the body goes (default 1)")
    parser.add_argument("--despawn-grenades", type=float, default=None, metavar="SECONDS",
                        help="phase DSP S1 (GAMEPLAY; on by default in the multiplayer disc at 10 s since 2026-11-12, "
                             "the project plan D104): a dropped grenade lives SECONDS from its drop (the game: 30)")
    parser.add_argument("--despawn-weapons", type=float, default=None, metavar="SECONDS",
                        help="phase DSP S1 (GAMEPLAY; on by default in the multiplayer disc at 10 s since 2026-11-12, "
                             "the project plan D104): a dropped weapon lives SECONDS from its drop (the game: 30)")
    parser.add_argument("--no-despawn-drops", action="store_true",
                        help="BISECTING: S1 off (dropped weapons and grenades go after the game's 30 s)")
    parser.add_argument("--despawn-grenade-cap", type=int, default=0, metavar="N",
                        help="phase DSP S1 (GAMEPLAY, off): at most N dropped grenades on the ground, the oldest going")
    parser.add_argument("--despawn-weapon-cap", type=int, default=0, metavar="N",
                        help="phase DSP S1 (GAMEPLAY, off): at most N dropped weapons on the ground, the oldest going")
    parser.add_argument("--despawn-full-grenades", action="store_true",
                        help="phase DSP S2 (GAMEPLAY, off): a dead player's grenades of a type not left when every "
                             "living player carries the most of that type")
    parser.add_argument("--despawn-spawn-weapons", action="store_true",
                        help="phase DSP S3 (GAMEPLAY, off): a dead player's weapons not left when players spawn with them")
    parser.add_argument("--despawn-one-per-type", action="store_true",
                        help="phase DSP C1 (GAMEPLAY, off): at most one weapon of a type dropped by the dead on the "
                             "ground; a newer one replaces the older")
    parser.add_argument("--despawn-grenades-near", default=None, metavar="N,RADIUS",
                        help="phase DSP C2 (GAMEPLAY, off): at most N dropped grenades within RADIUS world units of each "
                             "other; the oldest nearby goes")
    parser.add_argument("--despawn-census", action="store_true",
                        help="PROBE (phase DSP): every 10 s of game, what lies about: bodies, dropped weapons and "
                             "grenades, their ages, what the rules removed ('halo: despawn:', dc_despawn.c)")
    parser.add_argument("--decals-life-scale", type=float, default=None, metavar="S",
                        help="phase DSP D1 (cut tier 2; on by default in the multiplayer disc at 0.33 since 2026-11-12, "
                             "the project plan D105): at 3 and 4 views a decal's shared life beyond 0.7 s times S (45 s to 15 s "
                             "at 4 views; decals.c, with --decals-shared-life)")
    parser.add_argument("--no-decals-life-scale", action="store_true",
                        help="BISECTING: D1 off (a decal's shared life as N42 left it)")
    parser.add_argument("--decals-life-scale-ab", action="store_true",
                        help="with --ab and --decals-life-scale S: the A/B program's windows: a baseline, S on, three "
                             "windows regrowing the retired decals, the closing baseline (dc_bench.c)")
    parser.add_argument("--decals-life-scale-ab-null", action="store_true",
                        help="with --decals-life-scale-ab: the same program with the scaled window's bit 0 (the same "
                             "code; the window-by-window null at the same game time)")
    parser.add_argument("--sample-profile-window", default=None, metavar="FRAME,SECONDS",
                        help="with --sample-profile: its window starts at FRAME and lasts SECONDS (default 300,20; "
                             "N96: the fight's settled stretch)")
    parser.add_argument("--vertex-audit", action="store_true",
                        help="the cycles-per-vertex audit: each vertex path's draws timed by the CPU's cycle counter "
                             "with their vertices and TA vertices, printed and in the perf overlay's QR code "
                             "(dreamcast/src/dc_bench.c)")
    parser.add_argument("--stalls", action="store_true",
                        help="with --ab and --vertex-audit: the A/B run's windows each count a pair of the SH-4's "
                             "performance events (cycles, instructions, dual issue, FPU, cache-miss, register, FPU "
                             "and branch stalls) by bench line and vertex path (dreamcast/src/dc_bench.c)")
    parser.add_argument("--stalls-structure", action="store_true",
                        help="with --stalls: the stall pages' paths the structure and its stages alone (transform, "
                             "walk, emission, the draw's set-up, each pass's set-up, detail keys and list end: eight, "
                             "the most a code holds; phase N67)")
    parser.add_argument("--path-split", action="store_true",
                        help="with --stalls: the four opaque paths' draws (structure, model, skinned, first person) "
                             "cut into their loops, meshlet set-up, draw set-up and headers, near-plane meshlets and "
                             "the rest, each window's counters by part, in the perf overlay's QR pages "
                             "(dreamcast/src/dc_bench.c, phase N14)")
    parser.add_argument("--ab", type=int, default=0, metavar="FRAMES",
                        help="the A/B disc: the candidates of dc_bench.h's DC_AB_* switches each on for a window of "
                             "FRAMES (a multiple of 60) between two baselines, every window's numbers printed and in "
                             "the perf overlay's QR code (dreamcast/src/dc_bench.c)")
    parser.add_argument("--ab-start", type=int, default=0, metavar="FRAME",
                        help="with --ab: the first window begins at FRAME (a multiple of 60) in place of frame 240 "
                             "(phase N42: the fight's A/B waits for hundreds of decals; dc_bench.c)")
    parser.add_argument("--ab-interleave", type=int, default=0, metavar="N",
                        help="with --ab: each window's candidate and the baseline alternate every N frames (A B B A "
                             "A B B A ...) in place of one window after another, each side's own averages over the "
                             "same span: the first window is a null test (both sides the baseline) and the closing "
                             "baseline is not run. N divides 60 (and 60/N is not a multiple of 4); FRAMES a multiple "
                             "of 2N. For scenes that move (the fights). dc_bench.c")
    parser.add_argument("--first-person-flat", action="store_true",
                        help="DIAGNOSTIC: the first-person weapon lit as one colour a part, as a model small on the "
                             "screen is (dc_xbox_native.c): a fidelity choice shown to the user, not a default")
    parser.add_argument("--renderer-opt", choices=("O3", "O2", "Os"),
                        help="every renderer unit at this optimisation, in place of RENDERER_LEVELS' (each unit's, "
                             "by the console's stall breakdown): to compare (phase 3B step 7)")
    parser.add_argument("--fused-emit", action="store_true",
                        help="the strip writer in two stages: a draw's TA vertices made once each into a cache-resident "
                             "block, then copied by index to the store queues (dc_pvr.c; phase 3B's task, the fused "
                             "emission kernel): off until the console's stall discs show it winning")
    parser.add_argument("--cull-small", type=float, default=None, metavar="AREA",
                        help="CORRECTNESS (phases WL, WL2): the polygons that cull nothing (two-sided: the transparent and "
                             "effect paths) culled by the PVR if small, FPU_CULL_VAL AREA, a negative AREA the boot's 1.0 "
                             "(dc_pvr.c): the console drew their sliver triangles as rows run on to an edge (the energy "
                             "shaders' bars). On by default at the boot's value since 2026-11-17 (the project plan D175; "
                             "--no-cull-small)")
    parser.add_argument("--no-uv-rebase", action="store_true",
                        help="BISECTING: the structure's pass coordinates sent whole, as before D177 (phase JIT: each "
                             "meshlet's wrapping passes have their offset's whole part taken off, so the PVR "
                             "interpolates small values and the ground's textures hold still at the seams)")
    parser.add_argument("--uv-offset-test", type=int, default=0, metavar="N",
                        help="DIAGNOSTIC (phase JIT): N whole repeats added to every structure pass's coordinates "
                             "but the lightmap's: the picture the same, the PVR's interpolation error larger (on the "
                             "console the ground's textures should jitter at the seams if their size is the cause)")
    parser.add_argument("--no-cull-small", action="store_true",
                        help="BISECTING: --cull-small off (two-sided polygons sent with culling none, as before D175)")
    parser.add_argument("--wl-check", type=int, default=0, metavar="FRAME",
                        help="DIAGNOSTIC (phase WL): from frame FRAME, windows of 45 frames with FPU_CULL_VAL the "
                             "build's, 0, 0.001, 0.01, 0.1, 1, the build's, each window's last frame written to "
                             "/pc/wl-N.raw (dcload), then the run ends (dc_pvr.c)")
    parser.add_argument("--wl-tour", type=int, default=0, metavar="STOPS",
                        help="DIAGNOSTIC (phase WL), with --wl-check 1 and --test-powerups: STOPS stops of a walk about the "
                             "powerups' row (dc_game_test.c), in each the two-sided polygons' cull value 0 then 1, each "
                             "one's frame written to /pc/wl-S-N.raw (dc_pvr.c)")
    parser.add_argument("--wl-every", metavar="N,COUNT",
                        help="DIAGNOSTIC (phase WL), with --wl-check 1: from frame 300, every N frames presented the "
                             "frame written to /pc/wl-FRAME.raw, COUNT of them, then the run ends (dc_pvr.c)")
    parser.add_argument("--wl-hotkey", action="store_true",
                        help="DIAGNOSTIC (phase WL), with --wl-check 1, a playtest program: both triggers and the D-pad's "
                             "down write the frame shown to /pc/wl-hk-N-cullV.raw; both triggers and up flip the two-sided "
                             "polygons' cull value 0 (today) / 1 (the fix) (dc_pvr.c)")
    parser.add_argument("--wl-opb", metavar="OVERFLOW,BIN",
                        help="DIAGNOSTIC (phase WL): the TA's object pointer blocks: OVERFLOW overflow areas (pvr_init's "
                             "count; 2 today) and the translucent list's blocks BIN words a tile (8, 16 today, 32) (dc_pvr.c)")
    parser.add_argument("--wl-opb-events", action="store_true",
                        help="DIAGNOSTIC (phase WL): the first 24 object-pointer-out-of-memory events' registers, told with "
                             "the TA record at the run's end (dc_pvr.c)")
    parser.add_argument("--wl-poison", action="store_true",
                        help="DIAGNOSTIC (phase WL): video memory and palette RAM filled with magenta before the PVR starts "
                             "(a disc boot's leftovers, not the last dcload program's) (dc_pvr.c)")
    parser.add_argument("--flicker-filter", choices=("kos", "full-screen", "off"), default="full-screen",
                        help="phase WL (correctness, a 480i cable): the PVR's vertical smoothing scaler, which KOS turns on "
                             "for an interlaced non-VGA cable (SCALER_CFG 0x401). On the console it writes only every fourth "
                             "tile column of a render whose region array starts below tile row 0 (split screen's lower views; "
                             "2026-11-16, 480i CRT). kos: as KOS sets it (before 2026-11-17); full-screen (the default since "
                             "2026-11-17, D170): on only for a render of the whole "
                             "screen (1 view, menus), off for split-screen views and renders to textures; off: never (as on "
                             "VGA). No effect on a VGA cable (dc_pvr.c)")
    parser.add_argument("--wl-time-ahead", type=float, default=0.0, metavar="SECONDS",
                        help="DIAGNOSTIC (phase WL): the rasterizer's game time SECONDS ahead of the game's "
                             "(rasterizer_xbox.c): a long game's animated texture coordinates in a short run")
    parser.add_argument("--cull-tiny", action="store_true",
                        help="strips' triangles that repeat a vertex or cover under 0.05 square pixels not sent, the "
                             "runs broken around them (dc_pvr.c): TA data a far model spends on next to nothing; off "
                             "until a console batch compares it")
    parser.add_argument("--whole-meshlets", action="store_true",
                        help="PROTOTYPE (phase N): a structure meshlet wholly in front of the eye and wholly visible "
                             "sent as its sub-strips are stored, no triangle tested, the chip culling its back faces "
                             "(dc_xbox_native.c): off until the console's discs show it winning")

    parser.add_argument("--model-reject-counts", action="store_true",
                        help="COUNT (phase N12): per model path, the vertices in meshlets behind the eye, off screen, "
                             "with no runs left, drawn, and what a sphere bound would catch before the transform; one "
                             "'rejectcounts:' line a path each bench interval (dc_xbox_native.c): counting only, "
                             "off by default")
    parser.add_argument("--split-lod-scale", type=float, metavar="SCALE",
                        help="a split-screen view's models take a coarser geometry sooner, their size on the screen "
                             "times SCALE (dc_pvr.c, governor_apply). Default since 2026-11-11: 0.7 at 3 and 4 views "
                             "(the project plan D92, phase L; --no-split-lod-scale bisects). Given explicitly, SCALE applies at "
                             "2 views too (the old diagnostic, N91's sums)")
    parser.add_argument("--no-split-lod-scale", action="store_true",
                        help="BISECTING: the 3-4-view level-of-detail scale off (0.7 by default since 2026-11-11: the "
                             "user, on N96's picture sheet; the project plan D92)")
    parser.add_argument("--split-lod-2v", action="store_true",
                        help="phase L2 (the project plan D235): the models' level-of-detail scale of --split-lod-scale (0.7) at 2 "
                             "views too, not only at 3 and 4 (dc_pvr.c, governor_apply). On by default since 2026-11-29 "
                             "(this switch changes nothing); --no-split-lod-2v is the way back")
    parser.add_argument("--no-split-lod-2v", action="store_true",
                        help="phase L2: the models' scale at 3 and 4 views only (D92's), the way back (and the bisect)")
    parser.add_argument("--flat-light-48-2v", action="store_true",
                        help="phase F2 (an internal note): at 2 views a model whose level-of-detail radius "
                             "is under 48 px is lit as one colour (today's rule: 24 px; dc_pvr.c, governor_apply). 1, 3 and 4 "
                             "views unchanged. On by default since 2026-11-29 (this switch changes nothing); "
                             "--no-flat-light-48-2v is the way back")
    parser.add_argument("--no-flat-light-48-2v", action="store_true",
                        help="phase F2: the 24 px rule at 2 views, the way back")
    parser.add_argument("--split-lod-2v-half", action="store_true",
                        help="phase L5 (the user's yes 2026-11-29): the models' level-of-detail scale 0.5 at exactly 2 views "
                             "in place of L2's 0.7 (dc_pvr.c, governor_apply; 1 view and 3-4 views unchanged). On by "
                             "default since 2026-11-30 (this switch changes nothing); --no-split-lod-2v-half is the way back")
    parser.add_argument("--no-split-lod-2v-half", action="store_true",
                        help="phase L5: the way back to L2's 0.7 at 2 views (the bisect)")
    parser.add_argument("--split-lod-scale-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are the 3-4-view level-of-detail "
                             "scale's 0.7, against the baseline (dc_bench.c)")
    parser.add_argument("--split-lod-scale-repeat", action="store_true",
                        help="with --split-lod-scale-ab: the candidate in two more windows (null, then three), for the fight")
    parser.add_argument("--split-far-lighting", type=float, metavar="UNITS",
                        help="DIAGNOSTIC (phase N's tiers): a split-screen view's structure beyond UNITS in one pass, "
                             "the lightmap taken at the vertices (dc_pvr.c, governor_apply; the project plan D10)")
    parser.add_argument("--floor-kernels", action="store_true",
                        help="phase N14a: the structure's meshlets drawn by the floor kernels (dc_floor_kernel.c, "
                             "dc_floor_kernel_sh4.S, dc_xbox_native.c), batched without the operand cache's RAM: on "
                             "by default since 2026-10-28 (disc 63, -3.8 ms at 4 views); the flag is kept")
    parser.add_argument("--no-floor-kernels", action="store_true",
                        help="BISECTING: the floor kernels off (on by default since 2026-10-28: disc 63)")
    parser.add_argument("--interpolation-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N15's interpolation: a baseline, "
                             "interpolation on, a baseline (dc_bench.c, dc_xbox_platform.c)")
    parser.add_argument("--floor-models", action="store_true",
                        help="phase N14b: with the floor kernels, the models' meshlets too (rigid, skinned, the first "
                             "person): on by default since 2026-10-28 (disc 73: -10.0 ms at 4 views, disc 74: -2.4 at 1 view), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-floor-models", action="store_true",
                        help="BISECTING: --floor-models off (on by default since 2026-10-28: disc 73: -10.0 ms at 4 views, disc 74: -2.4 at 1 view)")
    parser.add_argument("--floor-near-walk", action="store_true",
                        help="N14a's Deferred: the structure's meshlets across the near plane with every surface "
                             "visible walked in assembly (dc_fk_walk_near): off until its console A/B")
    parser.add_argument("--model-groups-kept", action="store_true",
                        help="N21: with --floor-models, a model meshlet's vertex groups made once for the map and "
                             "kept, not made each draw (dc_xbox_native.c): on by default since 2026-10-29 (disc 101: "
                             "-3.09 ms at 4 views), so this is only what old command lines pass")
    parser.add_argument("--no-model-groups-kept", action="store_true",
                        help="BISECTING: --model-groups-kept off (on by default since 2026-10-29: disc 101: -3.09 ms at 4 views)")
    parser.add_argument("--floor-driver", action="store_true",
                        help="phase N25: with --floor-models, a model meshlet's groups transformed by one assembly "
                             "call, each group's matrix and its nodes' screen matrices in assembly (dc_floor_kernel_sh4.S, "
                             "dc_xbox_native.c): on by default since 2026-10-29 (disc 106: -3.26 ms at 4 views), so "
                             "this is only what old command lines pass")
    parser.add_argument("--no-floor-driver", action="store_true",
                        help="BISECTING: --floor-driver off (on by default since 2026-10-29: disc 106, -3.26 ms at 4 views)")
    parser.add_argument("--floor-driver-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N25's driver, the floor models and the kept "
                             "groups on in all: a baseline, --floor-driver, a baseline (dc_bench.c)")
    parser.add_argument("--sq-hold", action="store_true",
                        help="N19's item loops: the store queues held across a floor batch's run, KOS's lock taken "
                             "once a run and not once a draw (dc_pvr.c): on by default since 2026-10-29 (discs 101 and "
                             "108: -1.51 and -1.91 ms at 4 views, the sound clean), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-sq-hold", action="store_true",
                        help="BISECTING: --sq-hold off (on by default since 2026-10-29: discs 101 and 108, -1.51 and "
                             "-1.91 ms at 4 views)")
    parser.add_argument("--pvr-pass-lean", action="store_true",
                        help="N30's resize of N18's Deferred: dc_pvr's work a pass made small, validate's accept in a "
                             "few lines and each state's header compiled once a frame, not by memcmp among a few "
                             "(dc_pvr.c): off until its console A/B")
    parser.add_argument("--no-setup-once-a-frame", action="store_true",
                        help="BISECTING: --setup-once-a-frame off (on by default since 2026-10-30: disc 142, CTF 4 "
                             "views -1.63 ms)")
    parser.add_argument("--no-teleporter-index", action="store_true",
                        help="BISECTING: --teleporter-index off (on by default since 2026-10-30: disc 142, -0.15 ms "
                             "alone, -2.33 with set-up once)")
    parser.add_argument("--setup-once-a-frame", action="store_true",
                        help="phase N35's prototype: each draw's camera-free set-up kept for the frame by the first "
                             "view that makes it, word for word by its inputs (the "
                             "converted textures' records, the transparent shaders' animation: dc_xbox_pvr.c, "
                             "rasterizer_xbox_transparent_geometry.c): on by default since 2026-10-30 "
                             "(disc 142: CTF 4 views -1.63 ms; --no-setup-once-a-frame bisects)")
    parser.add_argument("--meshlet-setup", action="store_true",
                        help="phase MSB (N158's PT, KS, E0; tier 1, exact): the structure driver's fixed cost a "
                             "meshlet-view: a draw's passes and compiled states found once a draw, the clipper's keys "
                             "for the kept corners alone, no walk for a meshlet whose positions are all in front and "
                             "outside one edge; on by default (--no-meshlet-setup bisects)")
    parser.add_argument("--no-meshlet-setup", action="store_true",
                        help="BISECTING: --meshlet-setup off")
    parser.add_argument("--no-structure-list", action="store_true",
                        help="BISECTING: --structure-list off (on by default since 2026-11-05: N48's structure list, Boarding Action -10.6, Damnation -4.3 (dcload, 2026-11-05))")
    parser.add_argument("--structure-list", action="store_true",
                        help="phase N48 (tier 1, exact): a structure draw's native set-up kept by material across "
                             "frames (its textures, shader values, passes and compiled states; the view's matrix and "
                             "fog by the view), valid while the texture cache's loads and frees and the shader's "
                             "animation hold: dc_xbox_native.c, dc_xbox_pvr.c; off until its console A/B")
    parser.add_argument("--structure-list-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --structure-list: a baseline, the list on, a "
                             "baseline (dc_bench.c); use --ab-interleave for a scene that moves")
    parser.add_argument("--structure-list-alternate", action="store_true",
                        help="--structure-list on in odd frames and off in even ones, the same code: the cache "
                             "model's A/B frame by frame (its replay's --warm K --frames 1)")
    parser.add_argument("--structure-list-check", action="store_true",
                        help="--structure-list, each kept value made again and compared (says each difference)")
    parser.add_argument("--no-structure-draws", action="store_true",
                        help="BISECTING: --structure-draws off (on by default since 2026-11-05: N73's D1, Boarding Action -15.1, Carousel -9.4, Blood Gulch CTF structure -2.1 (dcload, 2026-11-05))")
    parser.add_argument("--structure-draws", action="store_true",
                        help="phase N73's D1 (tier 1, exact; implies --structure-list): the structure's listed draws "
                             "on a short path: the pass's checks, matrix, view rectangle and fog made once a view, a "
                             "draw batched by its record's pointer (no copy), the run's per-draw clears left out: "
                             "dc_xbox_native.c; off until its console A/B")
    parser.add_argument("--structure-draws-alternate", action="store_true",
                        help="--structure-draws on in odd frames, everything off in even ones (as "
                             "--structure-list-alternate): the cache model's A/B frame by frame")
    parser.add_argument("--structure-draws-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --structure-draws: a baseline, it on, a baseline "
                             "(as --structure-list-ab, DC_AB3_STRUCTURE_LIST)")
    parser.add_argument("--structure-draws-check", action="store_true",
                        help="--structure-draws-alternate, and a digest of every TA word the structure's lightmap "
                             "pass sends a frame ('tadigest:' lines): a freeze scene's frames, on and off, the same")
    parser.add_argument("--setup-once-check", action="store_true",
                        help="--setup-once-a-frame, each kept value made again and compared (says each difference)")
    parser.add_argument("--setup-once-ab", action="store_true",
                        help="--setup-once-a-frame on in odd frames and off in even ones, the same code: the cache "
                             "model's A/B frame by frame (its replay's --warm K --frames 1)")
    parser.add_argument("--setup-once-lit", action="store_true",
                        help="phase N35: the models' lit colours kept for the frame by their inputs, word for word "
                             "(dc_xbox_native.c): no meshlet at the 4-view spawn is lit twice alike in a frame; off")
    parser.add_argument("--pvr-pass-lean-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --pvr-pass-lean's: a baseline, --pvr-pass-lean, "
                             "a baseline (dc_bench.c)")
    parser.add_argument("--small-gains-2-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are the second small gains, each alone, the floor "
                             "models on in all: a baseline, --model-groups-kept, --sq-hold, a baseline (dc_bench.c)")
    parser.add_argument("--small-gains-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are the opaque paths' small gains, each alone: a "
                             "baseline, --setup-at-load, --floor-near-walk, both, a baseline (dc_bench.c)")
    parser.add_argument("--setup-at-load", action="store_true",
                        help="phase N18: each opaque draw's set-up from its material's record (its textures by a "
                             "memo kept for the map, its passes' states compiled once a frame, their headers sent "
                             "by pointer: dc_xbox_native.c, dc_pvr.c): on by default since 2026-10-28 (disc 80, "
                             "-4.1 ms at 4 views); the flag is kept")
    parser.add_argument("--no-setup-at-load", action="store_true",
                        help="BISECTING: phase N18's set-up at load off (on by default since 2026-10-28: disc 80)")
    parser.add_argument("--ctl-screen", action="store_true",
                        help="phase CTL (an internal note; the project plan D-next (CTL); cut tier 2, the profile's "
                             "Controller Setup screen only): its picture per pad (the standard Dreamcast pad's frames, Y between "
                             "them and the Xbox pad's, both rows fixed in the standard pad's view) and the standard table for "
                             "any controller but a pad with two sticks, whatever the profile holds; needs the map's records 9 "
                             "and 10 of config_controller (the converter's --ctl-pad-frames) for the pictures; "
                             "--no-ctl-screen bisects")
    parser.add_argument("--no-ctl-screen", action="store_true",
                        help="BISECTING: --ctl-screen off (on by default since 2026-12-18)")
    parser.add_argument("--headers-kept", action="store_true",
                        help="phase HK (an internal note, N201's design; tier 1, exact): dc_pvr.c's table of "
                             "compiled states and their headers kept from frame to frame while it has room, emptied at a frame's "
                             "start only once full (a header is made from its state's words alone). ON by default since 2026-12-15 "
                             "(the project plan D-next (HK)); --no-headers-kept bisects")
    parser.add_argument("--no-headers-kept", action="store_true",
                        help="BISECTING: --headers-kept off (on by default since 2026-12-15: console BG 4v fight -0.50, Carousel "
                             "-0.35, Damnation -0.33, BG 2v fight -0.55, BG 4v CTF -0.44)")
    parser.add_argument("--headers-kept-check", action="store_true",
                        help="PROBE: --headers-kept with every reused header made again and compared (halo: headers kept check)")
    parser.add_argument("--hk-start", type=int, choices=(0, 1), default=None, metavar="N",
                        help="phase HK: --headers-kept as the one binary's start-up variable (1 on, 0 off), for the console A/B "
                             "(HALO_DC_HK_START)")
    parser.add_argument("--setup-at-load-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N18's set-up at load: a baseline, it on, "
                             "a baseline (dc_bench.c)")
    parser.add_argument("--scratch-movca", action="store_true",
                        help="phase N20: the vertex code's scratch outputs (the transforms' vertices, the models' "
                             "normals, lights, colours, coordinates, indices and runs) allocated in the operand "
                             "cache by movca.l, not filled from memory: on by default since 2026-10-28 (disc 87: movca -1.8 ms at 4 views), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-scratch-movca", action="store_true",
                        help="BISECTING: --scratch-movca off (on by default since 2026-10-28: disc 87: movca -1.8 ms at 4 views)")
    parser.add_argument("--scratch-pack", action="store_true",
                        help="phase N20: a model meshlet's scratch (model_work) laid out by the meshlet's own "
                             "counts, its arrays in a row, not each at the head of a 128-vertex array: on by default since 2026-10-28 (disc 87: movca and pack -4.0 ms at 4 views), so this is only what old command "
                             "lines pass"
                             "its console A/B")
    parser.add_argument("--no-scratch-pack", action="store_true",
                        help="BISECTING: --scratch-pack off (on by default since 2026-10-28: disc 87: movca and pack -4.0 ms at 4 views)")
    parser.add_argument("--structure-driver", action="store_true",
                        help="phase N26 (K4): the structure run's own C made lean: each meshlet's triangle mask "
                             "from its surfaces' visibility bits by a record made at the block's first draw and an "
                             "assembly gather (a meshlet with none visible not transformed), the detail map's fade "
                             "in the transform kernel's key, each pass's set-up made once a draw: on by default "
                             "since 2026-10-29 (disc 102: -1.05 and -1.25 ms at 4 views), so this is only what old "
                             "command lines pass")
    parser.add_argument("--no-structure-driver", action="store_true",
                        help="BISECTING: --structure-driver off (on by default since 2026-10-29: disc 102: -1.05 and "
                             "-1.25 ms at 4 views)")
    parser.add_argument("--structure-driver-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --structure-driver: a baseline, it on, a "
                             "baseline, it on, a baseline (dc_bench.c; DC_AB2 bit 11)")
    parser.add_argument("--structure-sweeps", action="store_true",
                        help="N30's row 9: the environment's passes (lightmaps, diffuse, specular, reflections, "
                             "transparent, fog, fog screen) drawn from the view's material runs, recorded by its "
                             "first pass, not each a walk of every lightmap and material with its lookups: the same "
                             "calls (structure_render.c): on by default since 2026-10-29 (disc 122: -4.4 and -4.2 ms "
                             "at 4 views on Damnation), so this is only what old command lines pass")
    parser.add_argument("--no-structure-sweeps", action="store_true",
                        help="BISECTING: --structure-sweeps off (on by default since 2026-10-29: disc 122: -4.4 and "
                             "-4.2 ms at 4 views on Damnation)")
    parser.add_argument("--structure-sweeps-check", action="store_true",
                        help="with --structure-sweeps: each pass's calls from the walk and from the view's runs "
                             "compared (hashed with their arguments) before it is drawn, the differences told on the "
                             "serial port ('sweepcheck:' lines)")
    parser.add_argument("--structure-empty-draws", action="store_true",
                        help="with --structure-sweeps: the native passes' empty draws left out (a material drawn "
                             "natively in the view's lightmap pass: its diffuse texture, reflection mask and fog "
                             "hooks, and its reflection's when its shader reflects nothing): on by default since "
                             "2026-10-29 (disc 125: structure -0.50 and -0.37 ms at 4 views), so this is only what old "
                             "command lines pass")
    parser.add_argument("--no-structure-empty-draws", action="store_true",
                        help="BISECTING: --structure-empty-draws off (on by default since 2026-10-29: disc 125: "
                             "structure -0.50 and -0.37 ms at 4 views)")
    parser.add_argument("--structure-empty-draws-check", action="store_true",
                        help="with --structure-empty-draws: each call left out made to its native hook anyway and "
                             "checked to do nothing ('emptycheck:' lines)")
    parser.add_argument("--structure-empty-draws-ab", action="store_true",
                        help="with --ab and --structure-sweeps: the A/B disc's windows are --structure-empty-draws: "
                             "a baseline, it on, a baseline, it on, a baseline (dc_bench.c; DC_AB3 bit 10)")
    parser.add_argument("--structure-sweeps-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --structure-sweeps: a baseline, it on, a "
                             "baseline, it on, a baseline (dc_bench.c; DC_AB3 bit 9)")
    parser.add_argument("--fog-kernel", action="store_true",
                        help="phase N28: the planar fog's per-vertex colour by a kernel (dc_fog_kernel_sh4.S, "
                             "dc_xbox_native.c: the same bits), its constants made once a view: on by default since "
                             "2026-10-29 (disc 104: -32.7 ms at Damnation's 4 views), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-fog-kernel", action="store_true",
                        help="BISECTING: --fog-kernel off (on by default since 2026-10-29: disc 104: -32.7 ms at "
                             "Damnation's 4 views)")
    parser.add_argument("--fog-kernel-check", action="store_true",
                        help="the C's colours drawn, and the kernel's compared with them at every "
                             "fogged vertex, the mismatches told on the serial port ('fogcheck:' lines)")
    parser.add_argument("--fog-kernel-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --fog-kernel: a baseline, it on, a baseline "
                             "(dc_bench.c; DC_AB2 bit 3)")
    parser.add_argument("--fog-kernel-pipelined", action="store_true",
                        help="phase N47: the fog kernel two vertices at a time in two loops "
                             "(dc_fog_kernel_pipelined_sh4.S: the same bits; off)")
    parser.add_argument("--fog-kernel-pipelined-check", action="store_true",
                        help="N28's fog kernel draws, and N47's is compared with it at every fogged vertex, the "
                             "mismatches told on the serial port ('fogpcheck:' lines)")
    parser.add_argument("--fog-kernel-pipelined-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --fog-kernel-pipelined: a baseline, it on, a "
                             "baseline, it on, a baseline (dc_bench.c; DC_AB3 bit 29)")
    parser.add_argument("--fk-scheduled", action="store_true",
                        help="FKS (small-wins row 44, tier 1, exact: --fk-scheduled-check): the floor kernels' emission "
                             "software-pipelined by one vertex (dc_floor_kernel_scheduled_sh4.S, generated from annealed "
                             "orders on the cache model's issue rules; an internal note section 3). On by "
                             "default since 2026-12-17 (the project plan D-next (FKS))")
    parser.add_argument("--no-fk-scheduled", action="store_true",
                        help="BISECTING: --fk-scheduled off (on by default since 2026-12-17: console paired, net of "
                             "nulls, Prisoner 4v CTF -1.94, Blood Gulch 4v fight -0.79, Damnation 4v fight -0.47)")
    parser.add_argument("--fk-scheduled-check", action="store_true",
                        help="PROBE: --fk-scheduled in odd frames; the structure's TA words a frame by every sender "
                             "('sdigest:' lines: a freeze scene's are all the same)")
    parser.add_argument("--no-fog-fold", action="store_true",
                        help="BISECTING: --fog-fold off (on by default since 2026-11-05: N71, Damnation structure -4 (dcload, 2026-11-05))")
    parser.add_argument("--fog-fold", action="store_true",
                        help="phase N71: a planar fog map's meshlet the fog plane's part cannot reach, its "
                             "atmospheric part folded by its transform's density key as the other maps' fog is, "
                             "not by the fog kernel (the structure driver's; off)")
    parser.add_argument("--fog-fold-check", action="store_true",
                        help="--fog-fold drawn, and each folded meshlet's kind, keys and fog colours compared with "
                             "the fog kernel's ('foldcheck:' lines on the serial port)")
    parser.add_argument("--fog-fold-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --fog-fold: a baseline, it on, a baseline, it on, "
                             "a baseline (dc_bench.c; DC_AB4 bit 9)")
    parser.add_argument("--no-transparent-short", action="store_true",
                        help="BISECTING: --transparent-short off (on by default since 2026-11-05: N74's D2, Blood Gulch CTF effects -3.1 to -3.5, Carousel -1.8 to -2.1 (dcload, 2026-11-05))")
    parser.add_argument("--transparent-short", action="store_true",
                        help="phase N74 (an internal note): the transparent draws on a short path: "
                             "a structure item's group by a short function of the group draw, and the fused kernel's "
                             "per-pass set-up kept with the draw's record (rasterizer_xbox_transparent_geometry.c, "
                             "dc_xbox_native.c). Exact; off until its console A/B")
    parser.add_argument("--transparent-short-check", action="store_true",
                        help="--transparent-short's choices made and compared, every draw, with the long path's, which "
                             "draws ('transparent short check:' lines on the serial port)")
    parser.add_argument("--transparent-short-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --transparent-short: a baseline, it on, a baseline, "
                             "it on, a baseline (dc_bench.c; DC_AB4 bit 14)")
    parser.add_argument("--model-routine", action="store_true",
                        help="phase M (an internal note): the models' floor draws of the common "
                             "kind (one pass, one side) by one lean loop, the draw's fixed set-up once (the planes kept "
                             "from the draw before where made from the same bytes) and each meshlet's pass by the PVR's "
                             "quick hand-off (dc_pvr_floor_pass_quick). Tier 1, the same TA words; on by default since "
                             "2026-11-11 (the project plan D91), off on the network disc")
    parser.add_argument("--no-model-routine", action="store_true",
                        help="BISECTING: --model-routine off (on by default since 2026-11-11: phase M, the 4-view "
                             "fight's objects line about -1.0 on the console over dcload, CTF 4p about 0; the project plan D91)")
    parser.add_argument("--model-routine-check", action="store_true",
                        help="PROBE: --model-routine on in odd frames, off in even, the models' TA words' digest each "
                             "frame ('mdigest:' lines): a freeze scene's are all the same")
    parser.add_argument("--model-routine-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --model-routine: a baseline (the null test with "
                             "--ab-interleave), it on, it on (dc_bench.c; DC_AB4 bit 19)")
    parser.add_argument("--transparent-short-parity", action="store_true",
                        help="--transparent-short on in odd frames, off in even: the model's A/B in one binary")
    parser.add_argument("--glass-short", action="store_true",
                        help="phase GL (an internal note): a structure glass pane's three "
                             "sub-draws (tint, reflection, diffuse) from the set-up its shader's first pane of the "
                             "frame kept, drawn from one locked, tested, gathered and transformed geometry pass; the "
                             "game's set-up of the three skipped (dc_xbox_native.c's glass_replay, "
                             "rasterizer_xbox_transparent_geometry.c). Tier 1, the same TA words; on by default since "
                             "2026-11-14 (the project plan D131: Carousel 4 views -6.5 ms, 2 views -5.3 over dcload)")
    parser.add_argument("--no-glass-short", action="store_true",
                        help="BISECTING: --glass-short off (on by default since 2026-11-14, the project plan D131)")
    parser.add_argument("--glass-short-check", action="store_true",
                        help="--glass-short's panes drawn both ways, the TA words of each compared ('glass short "
                             "check:' lines; the picture shows the glass twice)")
    parser.add_argument("--glass-short-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --glass-short: a baseline (the null test with "
                             "--ab-interleave), it on, it on (dc_bench.c; DC_AB4 bit 24)")
    parser.add_argument("--transparent-lean", action="store_true",
                        help="phase TG (an internal note, an internal note/): the "
                             "transparent groups' lean path: a structure glass pane's kept set-up (GL's) carried into "
                             "later frames while its maps are as kept (its set-up reads no time or object), so no "
                             "frame's first pane goes the long way. With --glass-short (or its check, which then "
                             "compares the carried keeps). Tier 1; on by default since 2026-11-23 (the project plan D208)")
    parser.add_argument("--no-transparent-lean", action="store_true",
                        help="BISECTING: --transparent-lean off (on by default since 2026-11-23, the project plan D208)")
    parser.add_argument("--transparent-lean-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --transparent-lean: a baseline (the null test "
                             "with --ab-interleave), it on, it on (dc_bench.c; DC_AB5 bit 0)")
    parser.add_argument("--transparent-lean-ab-long", action="store_true",
                        help="with --transparent-lean-ab: a third on-window and a closing null (DC_AB5 bit 1, read by "
                             "nothing), for effects under about 1 ms")
    parser.add_argument("--glass-pane-whole", action="store_true",
                        help="phase GP (an internal note, an internal note/): a structure "
                             "glass pane's kept sub-draws drawn whole: its world positions, fades and eye's angles made "
                             "once for all of them, each sub-draw's coordinates and colours (the varying channels "
                             "alone) from them, transformed once, its runs walked once a cull (dc_xbox_native.c "
                             "glass_pane_whole); and the pane's draw called straight from its short group (no device "
                             "chain). With --glass-short. Tier 1, the same TA words; on by default since 2026-11-24 (the project plan D210)")
    parser.add_argument("--no-glass-pane-whole", action="store_true",
                        help="BISECTING: --glass-pane-whole off (on by default since 2026-11-24, the project plan D210)")
    parser.add_argument("--glass-pane-whole-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --glass-pane-whole: a baseline (the null test "
                             "with --ab-interleave), it on three times, a closing null (DC_AB5 bit 6; the null bit "
                             "1, read by nothing)")
    parser.add_argument("--particle-native", action="store_true",
                        help="phase PSK (an internal note, an internal note/): a particle "
                             "system type's sprites built from records by one loop (render_sprite.c "
                             "build_sprite_records): the walk in C as before fills the records; the loop makes the same "
                             "vertices, counts and centroid with the same arithmetic (the colour and the sprite index "
                             "by exact integer code, look-ups once a state). Tier 1, the same bytes")
    parser.add_argument("--particle-native-check", action="store_true",
                        help="--particle-native, each flush built both ways (C, then the records) and compared")
    parser.add_argument("--no-particle-native", action="store_true",
                        help="BISECTING: --particle-native off (on by default since 2026-11-24, the project plan D213)")
    parser.add_argument("--particle-native-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --particle-native (DC_AB5 bit 15); with "
                             "--light-volume-native-ab too, windows of each and a closing null")
    parser.add_argument("--px-particles", action="store_true",
                        help="phase PX (an internal note, an internal note): the particles' walk "
                             "once a frame (render_particles.c), each particle's place and its normal sprite's "
                             "view-independent part made once a frame at its first build, each view's sprite by "
                             "render_sprite.c build_sprite_px (the corners, box, cull and big-sprite rule from one "
                             "transform). Tier 1, the same vertices. On by default since 2026-11-28 (the project plan D228; "
                             "--no-px-particles)")
    parser.add_argument("--px-particles-check", action="store_true",
                        help="--px-particles, each view's walk against the data's and each sprite built both ways "
                             "(build_sprite as before, build_sprite_px), compared")
    parser.add_argument("--no-px-particles", action="store_true",
                        help="BISECTING: --px-particles off (on by default since 2026-11-28, the project plan D228)")
    parser.add_argument("--native-prep", action="store_true",
                        help="phase NF-P (an internal note): the preparation's parts not native "
                             "yet as native loops (dc_native_prep.c): the rendered clusters' subclusters (masks' bits "
                             "counted inline, no call a subcluster) and the objects' find (the partitions' lists "
                             "walked in place, marks and spheres inline). Tier 1, the same lists. On by default "
                             "since 2026-11-29 (the project plan D234; --no-native-prep)")
    parser.add_argument("--native-prep-check", action="store_true",
                        help="--native-prep, each view's subclusters and each object find made by the C as well, "
                             "compared (\"native-prep-check:\" lines)")
    parser.add_argument("--no-native-prep", action="store_true",
                        help="BISECTING: --native-prep off (on by default since 2026-11-29, the project plan D234)")
    parser.add_argument("--no-effect-trim", action="store_true",
                        help="BISECTING: phase N153's HT-L off (on by default since 2026-12-01, the project plan D242): at 1 "
                             "view an effect quad drawn over its texture's live cells only (masks made at its first "
                             "trimmed draw, dropped with it; tier 1)")
    parser.add_argument("--effect-trim-cap", type=int, default=EFFECT_TRIM_CAP_KB, metavar="KB",
                        help=f"phase N153's HT-L: the masks' heap at most (default {EFFECT_TRIM_CAP_KB} KB; past it a "
                             "texture's quads are drawn whole; 0 no cap)")
    parser.add_argument("--light-volume-native", action="store_true",
                        help="phase PSK's LVK: a light volume's sprites' places, radii and colours once a frame "
                             "(light_volumes.c), its quads' registers made on the stack and drawn by glow_draw "
                             "(dc_xbox_native.c). Tier 1, the same vertices")
    parser.add_argument("--light-volume-native-check", action="store_true",
                        help="--light-volume-native, the kept values against each view's own and the registers "
                             "against the device's Begin/End ones, compared")
    parser.add_argument("--no-light-volume-native", action="store_true",
                        help="BISECTING: --light-volume-native off (on by default since 2026-11-24, the project plan D213)")
    parser.add_argument("--light-volume-native-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --light-volume-native (DC_AB5 bit 2)")
    parser.add_argument("--glass-panes-rays", action="store_true",
                        help="phase GW (an internal note): a structure glass unit "
                             "judged by the hidden test whatever its size (no small-piece rule), a large pane by its "
                             "pieces (cells of at most 1.5 units in its plane), each wholly in the shadow of its own "
                             "opaque polygon found by its own ray; and a glass group whose triangles would send "
                             "nothing left before its set-up, as --transparent-empty leaves generic ones. Tier 1 "
                             "(dc_transparent_hidden.c, rasterizer_xbox_transparent_geometry.c; off)")
    parser.add_argument("--glass-panes-rays-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --glass-panes-rays: a baseline (the null test "
                             "with --ab-interleave), it on, it on (dc_bench.c; DC_AB4 bit 25)")
    parser.add_argument("--model-glass-short", action="store_true",
                        help="phase GW's second item: a model's glass group (the Warthog's windshield, the powerups' "
                             "glass, the needler's crystals; not first person) drawn from the set-up its shader's first "
                             "group of the frame kept, as --glass-short draws the structure's panes: one draw call, the "
                             "game's three set-ups skipped, each sub-draw's meshlets sent from its kept set-up. With "
                             "--glass-short (on by default); --glass-short-check compares these groups too. Tier 1 (off)")
    parser.add_argument("--small-glass-start", type=int, choices=(0, 1, 2), default=None, metavar="N",
                        help="phase SGP: with --small-glass-pass, the pass's start-up mode: 1 on (the default), 0 not applied (the same binary, "
                             "for the console A/B's off side), 2 on with a shield-type part not drawn")
    parser.add_argument("--small-glass-print", action="store_true",
                        help="phase SGP (pictures and checks only): with --small-glass-pass, each shader's flat sum told on the log")
    parser.add_argument("--no-small-glass-pass", action="store_true",
                        help="BISECTING: --small-glass-pass off (on by default since 2026-12-14, the user's word on the pictures: mode 1)")
    parser.add_argument("--flare-half-rate-2v", action="store_true",
                        help="phase SGP's FLH2V (the project plan D283's rules; ON by default since 2026-12-15, the user's look at the clips): with "
                             "--flare-half-rate (on by default), FLH at 2 views too: the view count 2 in place of 3, HALO_DC_FLH_2V; "
                             "--no-flare-half-rate-2v bisects")
    parser.add_argument("--no-flare-half-rate-2v", action="store_true",
                        help="BISECTING: --flare-half-rate-2v off (on by default since 2026-12-15, the user: \"2 view flare and hud looked fine\")")
    parser.add_argument("--flh2v-start", type=int, choices=(0, 1), default=None, metavar="N",
                        help="phase SGP's FLH2V: FLH at 2 views as the one binary's start-up variable (1 on, 0 off), for the console A/B")
    parser.add_argument("--small-glass-pass", action="store_true",
                        help="phase SGP (an internal note; N189's design, an internal note section 4; ON BY DEFAULT since 2026-12-14, `--no-small-glass-pass` bisects): an "
                             "object other than a device under 32 px in its view (and no first person) draws each transparent part "
                             "(a glass shader, the over shield) as one flat pass in the part's own colour and blend, in place of its "
                             "shader's long way (glass's three sub-draws, the shield's extra layers). Its sheen and shimmer go, its "
                             "colour and outline stay. Every view count. Cut tier 2")
    parser.add_argument("--no-glass-cube-kept", action="store_true",
                        help="phase GR: turn --glass-cube-kept's default off (the way back; bisecting)")
    parser.add_argument("--glass-cube-kept", action="store_true",
                        help="phase PG's GR (a correctness fix): a glass reflection's sheen weighed by its own cube "
                             "map's mean. A transparent record's take skips the game's binds, so stage 3 holds whatever "
                             "the last draw left, and the record's recipe was made from that (Damnation's powerup: a "
                             "pink map's mean, the weight 1.0 against its cube's 0.75). The record keeps its cube's mean; "
                             "a draw that finds stage 3 another map's uses none (the mean 0.5). Changes the powerups' "
                             "and model glass's sheen to the rule of 2026-10-23 (ON by default since 2026-12-13, the user: "
                             "\"Darker powerup looks good\"; --no-glass-cube-kept is the way back)")
    parser.add_argument("--model-glass-short-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --model-glass-short: a baseline (the null test "
                             "with --ab-interleave), it on, it on (dc_bench.c; DC_AB4 bit 26)")
    parser.add_argument("--model-transparent-short", action="store_true",
                        help="phase GW (the maintainer: FO1-T, CAR's FC): a model's generic or chicago group (no extra layer, "
                             "not numeric or lit, its maps by neither the screen nor the distance; the light fixtures' "
                             "cones, the plasma grenade's decal) drawn from the set-up its shader's first such group of "
                             "the frame kept, keyed too by what its set-up reads of its object (the base map scale, the "
                             "animated maps' and stages' sources; the fade written per group). With --glass-short; "
                             "--glass-short-check compares these groups too. Tier 1; on by default since 2026-11-14 "
                             "(the project plan D137: Carousel 4 views -1.5 ms, 2 views -1.4 over dcload)")
    parser.add_argument("--no-model-transparent-short", action="store_true",
                        help="BISECTING: --model-transparent-short off (on by default since 2026-11-14, the project plan D137)")
    parser.add_argument("--glass-short-count", action="store_true",
                        help="with --glass-short's keep: each model group's keep made said (its shader, its key; the "
                             "first 64) and counted ('glass short count:' lines)")
    parser.add_argument("--model-transparent-short-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --model-transparent-short: a baseline (the null "
                             "test with --ab-interleave), it on, it on (dc_bench.c; DC_AB4 bit 27)")
    parser.add_argument("--model-transparent-layers", action="store_true",
                        help="phase MG (an internal note): with --model-transparent-short, "
                             "a model group's shader with extra layers (the overshield's shield) on the keep too: its "
                             "layers drawn first by their own group draws, as the body draws them, its own draw from its "
                             "keep after them. --glass-short-check compares them. Tier 1 (exact)")
    parser.add_argument("--model-transparent-carry", action="store_true",
                        help="phase N159's SH: with --model-transparent-short and --transparent-lean, a model group's "
                             "keep whose set-up reads no time (no map or stage animated by a periodic function; no extra "
                             "layers, not numeric: the cyborg's shield flash) carried into later frames as TG carries a "
                             "glass pane's (D208): the frame's first group no longer goes the long way. --glass-short-check "
                             "compares them. Tier 1 (exact)")
    parser.add_argument("--model-transparent-rows", action="store_true",
                        help="phase N159's LI-T: with --model-transparent-carry, a model group whose set-up reads time only "
                             "in its maps' animations (the over shield, the teleporter shield) carried too: its short "
                             "function writes its maps' rows at the frame's time and the replay reads them. "
                             "--glass-short-check compares them. Tier 1 (exact)")
    parser.add_argument("--no-model-transparent-carry", action="store_true",
                        help="BISECTING: --model-transparent-carry off (on by default since 2026-12-03, the project plan D252); "
                             "--model-transparent-rows goes with it")
    parser.add_argument("--player-lod-2v", action="store_true",
                        help="phase N159 (the user's pick, 2026-12-03; cut tier 2): at exactly 2 views a biped's level of "
                             "detail chosen at its size times 0.7 more (D238's 0.5 times it): near players one level "
                             "coarser, mid and far as before (render_objects.c). Off: its console A/B read -0.1 ms "
                             "(the project plan D255; the user, 2026-12-03: \"Yeah leave it off\")")
    parser.add_argument("--no-model-transparent-rows", action="store_true",
                        help="BISECTING: --model-transparent-rows off (on by default since 2026-12-03, the project plan D253)")
    parser.add_argument("--model-transparent-numeric", action="store_true",
                        help="phase MG: with --model-transparent-short, a numeric shader's group (the floor plasma "
                             "rifle's gauge) on the keep too, its digit (the map sequence its set-up binds) in the key. "
                             "Tier 1 (exact)")
    parser.add_argument("--model-transparent-lit", action="store_true",
                        help="phase MG: with --model-transparent-short, a lit shader's group (the door blinkers) on the "
                             "keep too (its lighting set as the body sets it). Tier 1 (exact)")
    parser.add_argument("--model-transparent-slots", action="store_true",
                        help="phase MG: the glass keep's 12 slots, their sub-draws from one pool of 12 (63 KB, as today's "
                             "4 slots of 3): a 4-view frame's shaders and keys no longer evict each other in turn")
    parser.add_argument("--lruv-verify-lean", action="store_true",
                        help="phase VC's lever D (an internal note): lruv_cache_verify's walk over "
                             "every block of an LRU-V cache left out (an assert-only check the Xbox's release build had "
                             "out; the lean asserts kept it): each sound cache load and decal block ran it, 9.4%% of a "
                             "frame with two Warthogs driving. Its signature checks stay. Tier 1. On by default since 2026-11-16 (the project plan "
                             "D167: console disc 274, Sidewinder 2 views every player driving -9.3 ms; "
                             "--no-lruv-verify-lean)")
    parser.add_argument("--no-lruv-verify-lean", action="store_true",
                        help="BISECTING: --lruv-verify-lean off")
    parser.add_argument("--lruv-verify-lean-ab", action="store_true",
                        help="with --ab: the A/B program's windows are phase VC's lever D, the walk on (today) and off "
                             "(dc_bench.c; DC_AB5 bit 16)")
    parser.add_argument("--decals-life", type=float, default=None, metavar="SECONDS",
                        help="phase DH's DCAP (user, 2026-11-26: bullet holes stack and never despawn; cut tier 2; the project plan section 3 "
                             "decals' row, D218): a game decal (not the map's placed ones) lives at most SECONDS at every view count "
                             "(decals.c), its fade as the definition's. Default 10 in the multiplayer disc and --one-program "
                             "(--no-decals-life)")
    parser.add_argument("--no-decals-life", action="store_true", help="BISECTING: --decals-life off")
    parser.add_argument("--decals-cap", type=int, default=None, metavar="N",
                        help="phase DH's DCAP: at most N live game decals a map; a new one past it starts the oldest's fade. Default 64 "
                             "in the multiplayer disc and --one-program (--no-decals-cap)")
    parser.add_argument("--no-decals-cap", action="store_true", help="BISECTING: --decals-cap off")
    parser.add_argument("--hv-decal-box", action="store_true",
                        help="phase DH's HVD (a) (an internal note; tier 1, exact): dc_hv_decal_born's point-to-"
                             "triangle test behind a triangle's box against the decal's sphere, a strip's corners decoded once "
                             "(the same meshlets noted). Needs --hv-decals. On by default with them (--no-hv-decal-box)")
    parser.add_argument("--no-hv-decal-box", action="store_true", help="BISECTING: --hv-decal-box off")
    parser.add_argument("--hv-birth-prefilter", action="store_true",
                        help="phase N131's HVB (tier 1, exact; --hv-decal-check compares): before --hv-decal-box's strips, a "
                             "meshlet's vertices' outcodes against the decal's box in their int16 units; all beyond one face: "
                             "the meshlet out undecoded; a triangle's three corners beyond one face: out before its box. Needs "
                             "--hv-decal-box. Off until its console A/B (--small-wins-n131-ab)")
    parser.add_argument("--hv-decal-queue", action="store_true",
                        help="phase DH's HVD (b) (tier 1): decal births queued, at most 2 made a frame (the frame's start); until "
                             "made a decal's record is empty (always drawn). Needs --hv-decals. On by default with them "
                             "(--no-hv-decal-queue)")
    parser.add_argument("--no-hv-decal-queue", action="store_true", help="BISECTING: --hv-decal-queue off")
    parser.add_argument("--hv-decal-check", action="store_true",
                        help="phase DH's check build (Flycast): each decal's record made with the box test and the plain one, the "
                             "two compared, and told every 300 frames")
    parser.add_argument("--lruv-gaps", action="store_true",
                        help="phase DH's LRV (tier 1, exact): the decal vertex cache's free spans kept sorted, a block that a free "
                             "span holds placed in the smallest such span (the first in page order on a tie: the walk's hole) "
                             "without the walk over every block; no fitting span, the walk. On by default (--no-lruv-gaps)")
    parser.add_argument("--no-lruv-gaps", action="store_true", help="BISECTING: --lruv-gaps off")
    parser.add_argument("--lruv-gaps-check", action="store_true",
                        help="phase DH's check build (Flycast): the walk runs as well, its hole compared with the span's, and the "
                             "index with one made from the blocks' list, told every 256 allocations (needs --lruv-gaps)")
    parser.add_argument("--model-transparent-more-ab", action="store_true",
                        help="with --ab: the A/B program's windows are phase MG's (dc_bench.c; DC_AB5 bits 8-11)"
                             ": a baseline (the null test with --ab-interleave), the 12 slots alone, the slots and "
                             "the three kinds (layers, numeric, lit)")
    parser.add_argument("--light-memo-ways", action="store_true",
                        help="phase FO's M (an internal note): the static light memo's 32 "
                             "answers in 16 sets of two, a new answer put in the way no asker found again (else the "
                             "least lately found), so a moving player's answers no longer push out a resting item's. "
                             "Tier 1 (the same answers: --static-light-memo-check). On by default since 2026-11-14 (the project plan D150; "
                             "--no-light-memo-ways)")
    parser.add_argument("--no-light-memo-ways", action="store_true",
                        help="BISECTING: --light-memo-ways off")
    parser.add_argument("--small-objects-lean", action="store_true",
                        help="phase FO's O (an internal note): an object whose model has "
                             "transparent parts (a plasma grenade, a powerup, a teleporter shield) on phase S's lean "
                             "path: its solid and decal parts lean, its transparent parts submitted as render_model "
                             "submits them, from render_model's parameters. Tier 1 (--lean-small-check with it: the "
                             "TA digest on and off by frames). On by default since 2026-11-14 (the project plan D151; "
                             "--no-small-objects-lean)")
    parser.add_argument("--no-small-objects-lean", action="store_true",
                        help="BISECTING: --small-objects-lean off")
    parser.add_argument("--fo-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are phase FO's: a baseline "
                             "(the null test), --light-memo-ways, --small-objects-lean, both (dc_bench.c; DC_AB4 bits "
                             "28 and 29)")
    parser.add_argument("--small-objects-env", action="store_true",
                        help="phase FO's E (an internal note): an object whose model has "
                             "environment shaders' parts (Boarding Action's barricades, tanks and flag stands) on "
                             "phase S's lean path, those parts drawn as dc_native_model_draw gives them to "
                             "model_environment_part_draw. Tier 1 (--lean-small-check with it). On by default since "
                             "2026-11-15 (the project plan D154; --no-small-objects-env)")
    parser.add_argument("--no-small-objects-env", action="store_true",
                        help="BISECTING: --small-objects-env off")
    parser.add_argument("--fo-env-ab", action="store_true",
                        help="with --ab and --ab-interleave: the A/B program's windows are --small-objects-env's: the "
                             "null, then it three times (dc_bench.c; DC_AB4 bit 30)")
    parser.add_argument("--static-merge", action="store_true",
                        help="phase SB (an internal note): a view's resting scenery objects "
                             "of one node, found, tested and given their level by the game as before, drawn from merged "
                             "blocks a shader in the world: each member's far-level part (at most 72 vertices) copied "
                             "once (8 a frame, 64 KB a map at most), its light as its own draw's (baked, fogged by the "
                             "light kernel, or flat) (render_objects.c, models.c, dc_xbox_native.c). On by default "
                             "(the project plan D164; off 2026-11-15 evening for the fight's heap, on again in the lean form)")
    parser.add_argument("--no-static-merge", action="store_true",
                        help="BISECTING: --static-merge off")
    parser.add_argument("--static-merge-near", action="store_true",
                        help="phase G2B-SN (an internal note; on by default since 2026-11-19, "
                             "the project plan D191; --no-static-merge-near bisects): with --static-merge, the merge takes near levels too, a map's budget from "
                             "its heap free at the first copy less a reserve (800 KB; 64 KB to 192 KB, parts up to 600 "
                             "vertices); a map with no room above today's 64 KB cap keeps the far levels only "
                             "(dc_xbox_native.c). --static-merge-reserve-kb N, --static-merge-most-kb N tune it")
    parser.add_argument("--no-static-merge-near", action="store_true",
                        help="BISECTING: --static-merge-near off")
    parser.add_argument("--static-merge-reserve-kb", type=int, default=800, help="with --static-merge-near: the reserve")
    parser.add_argument("--static-merge-most-kb", type=int, default=192, help="with --static-merge-near: the most a map's blocks")
    parser.add_argument("--static-merge-shared", action="store_true",
                        help="PROBE (phase SB's first prototype): with --static-merge, each member keeps its own "
                             "meshlets and record, the parts sorted by shader under one pass run (no gain: +0.18 model "
                             "objects)")
    parser.add_argument("--static-merge-ab", action="store_true",
                        help="with --ab and --ab-interleave: the A/B program's windows are --static-merge's: the "
                             "null, then it and it with --static-merge-flat-baked by turns, twice each (dc_bench.c; "
                             "DC_AB2 bits 14 and 15)")
    parser.add_argument("--static-merge-check", action="store_true",
                        help="--static-merge on in odd frames, and each frame's TA words digested, the floor passes' "
                             "and triangles' without their order ('sbdigest:'): a freeze's on and off frames the same")
    parser.add_argument("--static-merge-geometry", action="store_true",
                        help="(kept for old scenes: --static-merge is the geometry merge unless --static-merge-shared)")
    parser.add_argument("--static-merge-check-geometry", action="store_true",
                        help="with --static-merge-geometry: each merged vertex's place against the member's own, in "
                             "the view's pixels at its depth ('sbcheck:' every 480 views: the worst, those over 1/16)")
    parser.add_argument("--static-merge-flat-baked", action="store_true",
                        help="with --static-merge: a member the game lights flat at its size (under 24 px) lit a vertex "
                             "from its baked colours instead, as the Xbox lights it (cheaper; a look change for the "
                             "user's word)")
    parser.add_argument("--static-merge-parity", action="store_true",
                        help="--static-merge on in odd frames, off in even: the cache model's A/B in one binary")
    parser.add_argument("--small-pickups", action="store_true",
                        help="phase FO3 (an internal note): a pickup under 8 level-of-detail "
                             "pixels lying loose (not the CTF flag) drawn as a small square of its model's base map's "
                             "mean colour, lit flat and fogged, in place of its model (render_objects.c, "
                             "dc_xbox_native.c). Tier 2; the cover rule kept (a pickup cannot hide a player). On by default "
                             "since 2026-11-15 (the project plan D162; --no-small-pickups)")
    parser.add_argument("--no-small-pickups", action="store_true",
                        help="BISECTING: --small-pickups off")
    parser.add_argument("--pickup-squares-16", action="store_true",
                        help="phase S16 (an internal note): with --small-pickups, at 3 and 4 views "
                             "a loose pickup under 16 level-of-detail pixels (8 at 1 and 2 views) drawn as FO3's square, "
                             "turning to it under 16 x 0.85 and back over 16 x 1.15, per item per view (render_objects.c). "
                             "Tier 2 (user, 2026-11-28). On by default with --small-pickups since 2026-11-28 (the project plan D233; "
                             "--no-pickup-squares-16)")
    parser.add_argument("--no-pickup-squares-16", action="store_true",
                        help="BISECTING: --pickup-squares-16 off")
    parser.add_argument("--pickup-squares-16-check", action="store_true",
                        help="the small pickups' model/square flips at 3 and 4 views counted over frames 300-700 and "
                             "told once ('n140-flips:'), with --pickup-squares-16 on or off")
    parser.add_argument("--small-pickups-check", action="store_true",
                        help="--small-pickups, and each definition's colour (or drawn as it is) printed at its first "
                             "sight, and each square at frame 440 (the frozen pictures' scenes)")
    parser.add_argument("--fo3-ab", action="store_true",
                        help="with --ab and --ab-interleave: the A/B program's windows are --small-pickups': the null, "
                             "then it three times (dc_bench.c; DC_AB2 bit 14)")
    parser.add_argument("--fo-ab-repeat", action="store_true",
                        help="with --fo-ab: each candidate's window three times (the maintainer, "
                             "2026-11-14: disc 267's first read, one window each, was under its null's drift)")
    parser.add_argument("--scratch-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N20's scratch: a baseline, "
                             "--scratch-movca, --scratch-movca and --scratch-pack, a baseline (dc_bench.c)")
    parser.add_argument("--model-parts-compiled", action="store_true",
                        help="phase N22: a model's parts listed at their geometry's first draw and drawn in one native "
                             "call a model, each from a record made at its first draw (models.c, dc_xbox_native.c): "
                             "on by default since 2026-10-28 (disc 88: -3.0 ms at 4 views), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-model-parts-compiled", action="store_true",
                        help="BISECTING: --model-parts-compiled off (on by default since 2026-10-28: disc 88: -3.0 ms at 4 views)")
    parser.add_argument("--model-parts-compiled-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N22's part lists: a baseline, them on, a "
                             "baseline (dc_bench.c)")
    parser.add_argument("--floor-kernels-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N14's floor kernels: a baseline, the "
                             "kernels (structure and models), the structure's alone, the kernels at the call, "
                             "without OCR, a baseline (dc_bench.c)")
    parser.add_argument("--floor-kernels-check", action="store_true",
                        help="with --floor-kernels: each assembly loop compared with its C reference as it runs, "
                             "the mismatches told on the serial port (dc_xbox_native.c)")
    parser.add_argument("--tick-work", action="store_true",
                        help="phase N5: the tick's work cut (a light that has not moved keeps its clusters, "
                             "object_lights.c; the decoded animation frames kept, dc_animations.c): on by default "
                             "since 2026-10-28 (disc 65), so this is only what old command lines pass")
    parser.add_argument("--no-tick-work", action="store_true",
                        help="BISECTING: phase N5's tick work off (on by default since 2026-10-28: disc 65, the tick "
                             "24.5 -> 20.8 ms a frame at 4 views)")
    parser.add_argument("--tick-work-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N5's tick work: a baseline, the lights "
                             "kept, the frames kept, both, a baseline (dc_bench.c)")
    parser.add_argument("--parked-nodes", action="store_true",
                        help="phase N5: a parked vehicle's node matrices kept while what makes them is unchanged "
                             "(vehicles.c): on by default since 2026-10-28 (disc 81: -1.3 ms at 4 views, tick -1.4), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-parked-nodes", action="store_true",
                        help="BISECTING: --parked-nodes off (on by default since 2026-10-28: disc 81: -1.3 ms at 4 views, tick -1.4)")
    parser.add_argument("--parked-nodes-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --parked-nodes: a baseline, kept, a baseline, "
                             "kept (dc_bench.c)")
    parser.add_argument("--tick-kernels", action="store_true",
                        help="phase N23: the tick's node matrices and overlays' blends in assembly "
                             "(dc_node_kernel_sh4.S, exact) and an object's lights kept while their node and place are "
                             "unchanged (object_lights.c): on by default since 2026-10-28 (disc 89: T1 and T2 -1.06 ms at 4 views), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-tick-kernels", action="store_true",
                        help="BISECTING: --tick-kernels off (on by default since 2026-10-28: disc 89: T1 and T2 -1.06 ms at 4 views)")
    parser.add_argument("--tick-kernels-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --tick-kernels': a baseline, the node kernels, "
                             "them and the lights kept, a baseline (dc_bench.c)")
    parser.add_argument("--tick-kernels-check", action="store_true",
                        help="with --tick-kernels: each kernel's result compared with the C's, bit for bit, and "
                             "the counts printed with each bench line (dc_node_kernel.c)")
    parser.add_argument("--preparation-once", action="store_true",
                        help="phase N7: the portals' hull bounds without the clip and the surface lists by words "
                             "(structure_visibility.c, structure_render.c): on by default since 2026-10-28 (disc 82), "
                             "so this is only what old command lines pass")
    parser.add_argument("--no-preparation-once", action="store_true",
                        help="BISECTING: phase N7's preparation levers off (on by default since 2026-10-28: disc 82, "
                             "preparation -1.79 ms a frame at 4 views)")
    parser.add_argument("--preparation-hull-test", action="store_true",
                        help="phase N7: also the test before a portal's hull (its outcodes and its sphere against "
                             "the region): off, as it cost +0.29 ms a frame on the console alone (disc 82)")
    parser.add_argument("--preparation-once-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N7's: a baseline, the hull test, the hull "
                             "bounds, the surface lists, the three, a baseline (dc_bench.c)")
    parser.add_argument("--occlusion", action="store_true",
                        help="phase N17: an object found visible is left out of a view's draw when rays from the eye "
                             "to its bounding sphere all meet the structure's collision surfaces first "
                             "(render_objects.c): on by default since 2026-10-28 (disc 85: -9.9 ms at 4 views), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-occlusion", action="store_true",
                        help="BISECTING: --occlusion off (on by default since 2026-10-28: disc 85: -9.9 ms at 4 views)")
    parser.add_argument("--occlusion-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N17's: a baseline, --occlusion, a baseline "
                             "(dc_bench.c)")
    parser.add_argument("--occlusion-large", action="store_true",
                        help="phase N17: --occlusion for objects up to a radius of 2.5 (vehicles), the samples spaced "
                             "by the object's size on the screen, about a ray for every 6 pixels (render_objects.c): "
                             "on by default since 2026-10-29 (gate: seen triangles equal, all 13 maps strict), so this is "
                             "only what old command lines pass; with --occlusion-check it is checked")
    parser.add_argument("--no-occlusion-large", action="store_true",
                        help="BISECTING: --occlusion-large off (on by default since 2026-10-29)")
    parser.add_argument("--occlusion-large-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N17's: a baseline, --occlusion, "
                             "--occlusion --occlusion-large, a baseline (dc_bench.c)")
    parser.add_argument("--occlusion-large-objects", action="store_true",
                        help="phase OT: with --occlusion-large, the object occlusion test (D23) for an object whose own "
                             "sphere is over 2.5, up to 10 (Sidewinder's pines, Beaver Creek's), sampled by the grid of "
                             "its disc, --occlusion-big-grid a side at most (render_objects.c). On by default since "
                             "2026-11-14 (the project plan D138; --no-occlusion-large-objects)")
    parser.add_argument("--no-occlusion-large-objects", action="store_true",
                        help="BISECTING: --occlusion-large-objects off")
    parser.add_argument("--occlusion-big-grid", type=int, default=7, metavar="N",
                        help="with --occlusion-large-objects: the grid's side at most for an object over a radius of "
                             "2.5 (4-11; 7, 31 samples, is the smaller objects'; 9 gives 51, 11 gives 83)")
    parser.add_argument("--occlusion-large-objects-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --occlusion-large-objects': "
                             "the null test, then it twice against the baseline (dc_bench.c)")
    parser.add_argument("--occlusion-merged-spheres", action="store_true",
                        help="phase OTA (on by default since 2026-11-16, the project plan D165; --no-occlusion-merged-spheres): an object whose sphere passes the occlusion test's radius cap only with its "
                             "children merged in (a vehicle with its turret and riders) is tested as its parts, its own "
                             "sphere and each child with its own, each by D23's samples, and hidden only when every part "
                             "is (render_objects.c)")
    parser.add_argument("--no-occlusion-merged-spheres", action="store_true",
                        help="BISECTING: --occlusion-merged-spheres off")
    parser.add_argument("--occlusion-merged-spheres-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --occlusion-merged-spheres': "
                             "the null test, then it twice against the baseline (dc_bench.c)")
    parser.add_argument("--sky-skip-maps", action="store_true",
                        help="the indoor-sky cut (the project plan D96, tier 3; the user, 2026-11-02 and 2026-11-11): the sky of "
                             "the maps render_sky.c lists (Damnation) is not drawn at all, the view cleared to the "
                             "sky's mean colour in its place; chosen at run time by the map's name, so no map's "
                             "container changes. On by default since 2026-11-11, so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-sky-skip-maps", action="store_true",
                        help="BISECTING: --sky-skip-maps off (on by default since 2026-11-11, the project plan D96)")
    parser.add_argument("--sky-skip", action="store_true",
                        help="DIAGNOSTIC: the indoor-sky cut on every map, not only the listed ones (render_sky.c)")
    parser.add_argument("--sky-skip-ab", action="store_true",
                        help="with --ab: the A/B program's windows are the listed maps' sky cut alone (a baseline, it, "
                             "the closing baseline; dc_bench.c)")
    parser.add_argument("--sky-skip-magenta", action="store_true",
                        help="DEBUG: the cleared view is magenta, so any sky really seen shows (with the cut on: the "
                             "default, --sky-skip or --sky-skip-ab)")
    parser.add_argument("--hidden-sky", action="store_true",
                        help="phases N24 and N17: the sky's model left out of a view where no +sky face of the bsp can "
                             "show: the faces of the rendered clusters the walk leaves possible tested by rays from the "
                             "eye (dc_visibility.c, render_sky.c). Off until the console's A/B")
    parser.add_argument("--no-hidden-sky", action="store_true",
                        help="BISECTING: --hidden-sky off (the walk is on by default since 2026-10-30: disc 137, Boarding Action "
                             "at 4 views -8.0 ms)")
    parser.add_argument("--no-hidden-sky-rays", action="store_true",
                        help="BISECTING: --hidden-sky-rays off (on by default since 2026-10-30, the user's choice, with the sky-mean "
                             "clear: disc 137 Boarding Action -8.4 ms more, disc 138 Damnation -5.12)")
    parser.add_argument("--hidden-sky-rays", action="store_true",
                        help="with --hidden-sky: the faces the walk leaves are tried by rays to their polygons' points (N17): "
                             "an approximation (a gap as narrow as a doorway at a distance can slip between the samples: "
                             "Wizard's spawn); the walk alone is exact. Off")
    parser.add_argument("--hidden-sky-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are the hidden sky's: a baseline, --hidden-sky, a baseline "
                             "(dc_bench.c)")
    parser.add_argument("--preload-first-sight", type=int, metavar="KB", nargs="?", const=128, default=0,
                        help="phase N60 (on by default since 2026-11-02, 128 KB; --no-preload-first-sight): the map-start preload reads the structure's clusters' predicted "
                             "resources and every netgame item first, the sprites last, and leaves KB (default 128) of "
                             "video memory free, not 512 (dc_xbox_pvr.c, objects.c)")
    parser.add_argument("--test-walk-start", type=int, metavar="FRAME", default=120,
                        help="PROBE (phase N60): the frame --test-walk starts on (120): off a bench line's boundary, so "
                             "the walk's first sight is not the report's frame")
    parser.add_argument("--qr-freeze", type=int, metavar="FRAME", default=0,
                        help="PROBE (phase N60): the perf overlay's QR code stops changing after the bench line at "
                             "FRAME, so a photo taken any time later reads the 5 lines up to it, the first (the map's "
                             "load) left out: 360 holds frames 61-360 (dc_bench.c)")
    parser.add_argument("--no-kos-net-stubs", action="store_true",
                        help="bisects the network disc's stub of the HIT-0300 LAN adapter's driver (dc_kos_net_stubs.c): "
                             "KOS's own is linked, the rest of net-lean.patch stays")
    parser.add_argument("--kos-net-stock", action="store_true",
                        help="the network disc with KOS's network as it is: not dreamcast/tools/kos/net-lean.patch's "
                             "16 KB BBA receive ring, 16 KB net thread stacks and 4-block ISO caches (the LAN menus task, 2026-11-04)")
    parser.add_argument("--network-stack-192", action="store_true",
                        help="MEASURING: the network disc's game thread with 192 KB of stack, the multiplayer disc's, "
                             "not its 160 (dc_main.c), so --stacks reads a depth past 160 KB")
    parser.add_argument("--no-tcp-rto", action="store_true",
                        help="BISECTING: the network disc's KOS TCP resends a lost segment after its fixed 2 s, not after "
                             "the measured round trip's timeout (net-lean.patch's HALO_TCP_RTO, the lobby design's R4; "
                             "on by default in the network disc since 2026-11-13)")
    parser.add_argument("--no-tcp-recv", action="store_true",
                        help="BISECTING: the network disc's KOS TCP receives as KOS does: an out-of-order segment "
                             "charged to the window, a segment starting before rcv.nxt refused, one past the window cut "
                             "to it (net-lean.patch's HALO_TCP_RECV, RFC 9293's trim; phase KST: KOS's own wedged the "
                             "echo stream against Flycast's picoTCP)")
    parser.add_argument("--tcp-stream-4k", action="store_true",
                        help="the network program's TCP streams with 4 KB each way, not 8 (dc_kos_sockets.c "
                             "STREAM_BUFFER_SIZE; +8 KB of heap a stream: a host of 3 joiners +24; phase ONE-B, item 2; "
                             "on by default on the network disc since 2026-11-13, the project plan D128)")
    parser.add_argument("--no-tcp-stream-4k", action="store_true",
                        help="BISECTING: the network program's TCP streams with 8 KB each way (--tcp-stream-4k off)")
    parser.add_argument("--net-stacks-8k", action="store_true",
                        help="the network's two KOS threads (the adapter's receive worker, the work queue) on 8 KB "
                             "stacks, not 16 (net-lean.patch's HALO_NET_STACK_SIZE; +16 KB of heap; phase ONE-B, item "
                             "5; on by default on the network disc since 2026-11-13, the project plan D129: the console's deepest 772 and 3,332 "
                             "bytes, disc 271)")
    parser.add_argument("--no-net-stacks-8k", action="store_true",
                        help="BISECTING: the network's two KOS threads on 16 KB stacks (--net-stacks-8k off)")
    parser.add_argument("--bba-ring-8k", action="store_true",
                        help="the adapter's receive ring 8 KB, not 16, with its packet table (net-lean.patch's "
                             "HALO_BBA_RXBSZ; about +11 KB of heap; phase ONE-B, item 5's other half; off: a full ring "
                             "is what stopped the console (M2, e8815127) and a double fault under a flood is open)")
    parser.add_argument("--net-players-by-game", action="store_true",
                        help="the network netcode's per-player damage tables (network_damage.c: history, trails, "
                             "explosions, players: 64 KB for 16) taken from the heap for the game's players, at least "
                             "4, grown when a player joins in progress (phase ONE-B, item 1; on by default on the network disc since "
                             "2026-11-13, the project plan D127)")
    parser.add_argument("--no-net-players-by-game", action="store_true",
                        help="BISECTING: the network netcode's per-player damage tables static, for 16 players "
                             "(--net-players-by-game off)")
    parser.add_argument("--no-net-diet", action="store_true",
                        help="BISECTING: the network disc's tables as before phase ND (B3 and B4, 2026-11-16; on by default): "
                             "damage events 128 a tick (32 kept for kills), host object states 256 a tick, the damage "
                             "rate cache 256, the reliable queues 8 KB, and NET_SECTION_SIZE 0x28000")
    parser.add_argument("--no-net-queue-grow", action="store_true",
                        help="BISECTING: the network disc's reliable outgoing queues fixed at 8 KB, as before phase NQ "
                             "(D176, 2026-11-17; on by default: the queue doubles up to 32 KB when a burst does not fit, "
                             "and goes back to 8 KB once empty for 5 s)")
    parser.add_argument("--w5500-only", action="store_true",
                        help="MEASURING (LAN M3): the network program starts only the W5500 driver, never bba_init: "
                             "a console on dcload-ip has the broadband adapter busy carrying the loader. Not for a disc")
    parser.add_argument("--serial-ppp", action="store_true",
                        help="task SPP (one program): PPP over the serial port as a third way into the network, chosen "
                             "in network.txt (network.serial_ppp = the bit rate; the adapters are then not probed): "
                             "dc_serial_ppp.c and KOS's libppp with dreamcast/tools/kos/ppp-lean.patch. Off by default "
                             "(the project plan D250); an internal note")
    parser.add_argument("--w5500-poll", action="store_true",
                        help="LAN M3 (network programs): the game polls the W5500 from its socket calls once the lease is "
                             "in, in place of KOS's receive thread (dc_kos_sockets.c's dc_kos_net_poll). Off until its "
                             "console A/B wins")
    parser.add_argument("--bba-dma", action="store_true",
                        help="TESTING: the network disc's broadband adapter copies frames past 128 bytes with G2 DMA, as "
                             "KOS does; by default every frame is copied with the CPU (net-lean.patch's "
                             "HALO_BBA_DMA_THRESHOLD; since 2026-11-13: with KOS's DMA the console stopped at its first "
                             "large TCP frames, hosting and joining; with the CPU copy it played, LAN M2)")
    parser.add_argument("--net-tick-log", action="store_true",
                        help="PROBE (not for a disc): the network game's clock and update queues, a line a second "
                             "(\"net-tick:\" lines; game_time.c, player_queues_new.c)")
    parser.add_argument("--no-glyph-defer", action="store_true",
                        help="BISECTING: --glyph-defer off (on by default since 2026-11-17, the project plan D172: the console "
                             "read a new HUD message's stall frame 137.1 -> 87.2 ms on Rat Race, its HUD line 64.0 -> 7.9)")
    parser.add_argument("--glyph-defer", action="store_true",
                        help="(on by default since 2026-11-17 wherever --glyph-cache is) phase HM (MX's G6, cut tier 1): the text's character cache uploaded once a frame, at "
                             "present, its new rows only (twiddled by a table), its average kept by sums; before, "
                             "each new character converted, averaged and twiddled the whole 128 x 128 texture (about "
                             "9 console ms a character: a new HUD message's frame 40-95 ms longer). Needs --glyph-cache "
                             "(dc_xbox_pvr.c, dc_pvr.c)")
    parser.add_argument("--glyph-defer-check", action="store_true",
                        help="with --glyph-defer: after each upload, the character cache's video memory compared with "
                             "KOS's whole twiddle of the same texels, and its average with one counted whole "
                             "(\"glyph-defer-check:\" lines; dc_xbox_pvr.c)")
    parser.add_argument("--hud-glyph-count", action="store_true",
                        help="PROBE (phase HM, not for a disc): each frame that adds a glyph to the text's character "
                             "cache, its glyphs added and evicted, the flushes they forced and the cache texture's "
                             "uploads, rows and microseconds (\"glyphs:\" lines, held to a route's end; "
                             "rasterizer_text.c, dc_xbox_pvr.c)")
    parser.add_argument("--texture-log", action="store_true",
                        help="PROBE (phase N60, not for a disc): each converted bitmap the map-start preload left out "
                             "and each load after it, its frame, name, size and read time (\"texture-log:\" lines; "
                             "dc_xbox_pvr.c)")
    parser.add_argument("--mip-drop-3-4", action="store_true",
                        help="phase N82 (cut tier 1-2, off until its console A/B): at 3 and 4 views a mipmapped "
                             "converted texture loads without its largest level (a shorter read, half its size; "
                             "the first person's and the HUD's keep it), 1 and 2 views untouched (dc_xbox_pvr.c, "
                             "dc_dcmap.c)")
    parser.add_argument("--mip-drop-ab", action="store_true",
                        help="with --ab (not interleaved): the A/B disc's windows are --mip-drop-3-4's: a baseline, it "
                             "on, a baseline, it on, a baseline; each switch frees the converted textures and reruns "
                             "the map-start preload, and the window's first bench interval is not counted")
    parser.add_argument("--fp-mip-bias", type=int, default=None, metavar="D",
                        help="phase MB (a look fix; 3 by default since 2026-11-15, the project plan D156, the user's pick from "
                             "the sheet; --no-fp-mip-bias bisects): the first person's bitmaps (the "
                             "weapons' predicted ones and any a first-person model binds, as --mip-drop-3-4 marks them) "
                             "sample the PVR's mipmap levels at D-adjust D (1 = 0.25 .. 4 = 1.00, the PVR's own; 0 off): "
                             "smaller picks a larger level, so a small detail (the assault rifle's counter) stays sharp "
                             "at its usual hold (dc_xbox_pvr.c, dc_pvr.c header_make)")
    parser.add_argument("--no-fp-mip-bias", action="store_true",
                        help="BISECTING: --fp-mip-bias off (D-adjust 1.00 for the first person, as before phase MB)")
    parser.add_argument("--square-mip-bias", action="store_true",
                        help="phase MF3 (a look fix, the project plan D192; on by default since 2026-11-19, the user at the "
                             "console: \"the textures look sharp\"; --no-square-mip-bias bisects): a "
                             "surface bitmap the converter made square (D181, the menu's: a mipmapped square from an "
                             "Xbox bitmap two to one or longer) samples the PVR's mipmap levels at D-adjust 0.50 (2:1, "
                             "4:1) or 0.25 (8:1 and longer), so the ring's inside band does not smear along its "
                             "length (dc_xbox_pvr.c square_mip_bias)")
    parser.add_argument("--no-square-mip-bias", action="store_true",
                        help="BISECTING: --square-mip-bias off (the squared textures at D-adjust 1.00, as before MF3)")
    parser.add_argument("--decal-z-bias", action="store_true",
                        help="phase MF4 (a correctness fix, the project plan D193; on by default since 2026-11-20, the user at "
                             "the console: \"Menu looks so good\"; --no-decal-z-bias bisects): the "
                             "Xbox's D3DRS_ZBIAS on the PVR, which has none: while the game sets it (decal-flagged "
                             "transparent shaders, bullet holes, lights' passes) the world-to-screen rows are scaled so "
                             "1/w comes out (1 + ZBIAS * 2^-15) times, a hair nearer, the screen position unchanged: the "
                             "menu ring's shadow decal stops losing the depth test to its band (dc_xbox_pvr.c decal_bias)")
    parser.add_argument("--no-decal-z-bias", action="store_true",
                        help="BISECTING: --decal-z-bias off (the game's D3DRS_ZBIAS stored and not applied, as before MF4)")
    parser.add_argument("--no-decal-body-clear", action="store_true",
                        help="BISECTING: phase DBP's fix off (the project plan D220; a correctness fix, on by default since "
                             "2026-11-26, the user at the console: bullet holes on the player being hit, in their own "
                             "view): a decal whose spot on the map is within a body width of a live biped (its bounding "
                             "sphere and 0.3) and above its feet is not made (decals.c decal_new): the misses' holes "
                             "and the spatter just behind a body; the blood under its feet stays")
    parser.add_argument("--texture-count", action="store_true",
                        help="PROBE (phase N82, not for a disc): every bench interval a \"texture-count:\" line: the "
                             "converted bytes the frames drew (mean and most), resident, read in play, evictions, "
                             "failed loads and the mip drop's saving (dc_xbox_pvr.c)")
    parser.add_argument("--sky-count", action="store_true",
                        help="N17's count (not for a disc): whether the structure's rays can prove a view's sky faces "
                             "hidden, the sky drawn as today (\"sky-count:\" lines; dc_visibility.c, render_sky.c)")
    parser.add_argument("--occlusion-cache", action="store_true",
                        help="phase N17's second part: the occlusion test's slot cache holds a game's objects: "
                             "128 slots a view in sets of 4 (the victim of a full set a seen object, then the "
                             "longest unused), where 64 direct-mapped slots evict each other in a capture-the-flag "
                             "game and each hidden object's eviction casts its ten rays again (N31's find; "
                             "render_objects.c). Off until the console's A/B")
    parser.add_argument("--no-occlusion-cache", action="store_true",
                        help="BISECTING: --occlusion-cache off (on by default since 2026-10-29: disc 126, a capture-the-flag "
                             "game at 4 views -16.9 ms)")
    parser.add_argument("--occlusion-cache-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N17's cache: a baseline, "
                             "--occlusion-cache, a baseline (dc_bench.c); occlusion and large on in all")
    parser.add_argument("--occlusion-cache-shape", metavar="SLOTSxWAYS", default=None,
                        help="SIZING: the cache's slots a view and its ways (a power of two each), default 128x4; "
                             "512x1 is N31's diagnostic")
    parser.add_argument("--occlusion-blockers", action="store_true",
                        help="phase N17's blocker checks: a cached blocker (the surface that stopped a ray last frame) "
                             "is tested from a kept copy of its plane and polygon, not through the tag blocks: the same "
                             "answers (collision_bsp.c, render_objects.c). Off until the console's A/B")
    parser.add_argument("--no-occlusion-blockers", action="store_true",
                        help="BISECTING: --occlusion-blockers off (on by default since 2026-10-30: disc 135, a capture-the-flag "
                             "game at 4 views -4.6 ms)")
    parser.add_argument("--occlusion-blockers-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are the blocker checks': a baseline, --occlusion-blockers, "
                             "a baseline (dc_bench.c); occlusion, large and the cache on in all")
    parser.add_argument("--occlusion-blockers-check", action="store_true",
                        help="the kept blocker test and the original run on every check, a difference printed "
                             "(\"occlusion-blockers: DIFFERENCE\")")
    parser.add_argument("--occlusion-radius-scale", metavar="S", default=None,
                        help="SIZING: the occlusion test's samples taken over a sphere S times the object's render sphere")
    parser.add_argument("--occlusion-stats", action="store_true",
                        help="SIZING: the occlusion test's counts (rays, checks, evictions) printed every 240 views")
    parser.add_argument("--occlusion-check", action="store_true",
                        help="the occlusion test run and counted but no object left out: each draw's verdict is "
                             "readable by the patched Flycast (tools/occlusion_bound.py --check; with --vertex-audit)")
    parser.add_argument("--visibility-kernel", action="store_true",
                        help="phase N24: the structure's portal walk and its subclusters' boxes by a kernel over "
                             "records made at load (dc_visibility.c), the same clusters and rectangles: on by default "
                             "since 2026-10-29 (disc 90), so this is only what old command lines pass")
    parser.add_argument("--no-visibility-kernel", action="store_true",
                        help="BISECTING: phase N24's visibility kernel off (on by default since 2026-10-29: disc 90, "
                             "the frame 186.4 -> 183.1 ms at 4 views)")
    parser.add_argument("--visibility-kernel-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N24's: a baseline, the visibility kernel, a "
                             "baseline (dc_bench.c)")
    parser.add_argument("--visibility-kernel-check", action="store_true",
                        help="phase N24's self-check: today's walk and subclusters and the kernel's both run on every "
                             "view, and what they made is compared (\"visibility check:\" lines on the serial port)")
    parser.add_argument("--transparent-kernel", action="store_true",
                        help="phase N4: the transparent path's draw set-up compiled once a material and its vertex "
                             "program's outputs made a meshlet at a time (dc_xbox_native.c): on by default since "
                             "2026-10-28 (disc 66), so this is only what old command lines pass")
    parser.add_argument("--no-transparent-kernel", action="store_true",
                        help="BISECTING: phase N4's transparent kernel off (on by default since 2026-10-28: disc 66, "
                             "the frame 201.3 -> 198.3 ms at 4 views)")
    parser.add_argument("--transparent-stages", action="store_true",
                        help="phase N4 part 2: with the transparent kernel, its colours by the recipe's shape and "
                             "the generic shape's vertex program by a kernel that makes only what its colours read "
                             "(dc_xbox_native.c, dc_material_passes.c): on by default since 2026-10-28 (disc 83), so "
                             "this is only what old command lines pass")
    parser.add_argument("--no-transparent-stages", action="store_true",
                        help="BISECTING: phase N4 part 2's stages off (on by default since 2026-10-28: disc 83, "
                             "the frame 188.5 -> 183.3 ms at 4 views)")
    parser.add_argument("--transparent-stages-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N4 part 2's stages, the kernel on in "
                             "each: a baseline, the stages, a baseline (dc_bench.c)")
    parser.add_argument("--transparent-draw", action="store_true",
                        help="phase N4 part 3: with --transparent-stages, the colours' varying channels alone, "
                             "fixed passes drawn as constant colours, and the passes' attributes made once a draw "
                             "(dc_xbox_native.c, dc_material_passes.c): off until the console's A/B shows it winning")
    parser.add_argument("--transparent-draw-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N4 part 3's, the kernel on in each: a "
                             "baseline, the stages, the stages and the draw, a baseline (dc_bench.c)")
    parser.add_argument("--transparent-record", action="store_true",
                        help="phase N4 part 4: with the transparent stages, a transparent generic or chicago "
                             "item's set-up from its record (its program, states and textures as its first draw "
                             "found them); the game skips the states and binds the native draw never reads "
                             "(rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c): on by default since "
                             "2026-10-29 (disc 99), so this is only what old command lines pass")
    parser.add_argument("--no-transparent-record", action="store_true",
                        help="BISECTING: phase N4 part 4's record off (on by default since 2026-10-29: disc 99, "
                             "the frame 145.4 -> 142.1 ms at 4 views)")
    parser.add_argument("--transparent-record-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N4 part 4's, the stages on in each: a "
                             "baseline, the record, a baseline (dc_bench.c)")
    parser.add_argument("--transparent-record-check", action="store_true",
                        help="with the record on: each kept record compared with what its item's draw finds "
                             "the whole way (the game's states set as ever); the differences said on the serial log")
    parser.add_argument("--transparent-fused", action="store_true",
                        help="phase N27: with the transparent stages, a transparent generic item's model meshlets by "
                             "K1's fused body (dc_transparent_kernel_sh4.S): each GEOM vertex to each pass's staged "
                             "TA vertex in one loop (dc_xbox_native.c): on by default since 2026-10-29 (disc 107: "
                             "-0.34 ms at Blood Gulch 4 views), so this is only what old command lines pass")
    parser.add_argument("--no-transparent-fused", action="store_true",
                        help="BISECTING: --transparent-fused off (on by default since 2026-10-29)")
    parser.add_argument("--transparent-fused-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N27's fused body: a baseline, the body, a "
                             "baseline (dc_bench.c)")
    parser.add_argument("--transparent-fused-interleaved", action="store_true",
                        help="phase N27 step 6: with --transparent-fused, the interleaved recipes' meshlets through "
                             "the body too, each triangle's passes in turn from the staged vertices "
                             "(dc_pvr_staged_triangles_interleaved): off until the console's A/B")
    parser.add_argument("--transparent-fused-view", action="store_true",
                        help="phase V (tier 1, exact: --transparent-fused-check): with --transparent-fused, stage 1's "
                             "view shape (camouflage, plasma, water: the needler's crystals, the shield flare), glass's "
                             "shapes and the generic shape's eye's angle by the fused body too "
                             "(dc_tk_vertices_view), and recipes of 4 passes: on by default since 2026-11-12 (the project plan "
                             "D106: dcload, disc 264, needler CTF 4p frame -2.74, 1 view -3.54), so this is only what "
                             "old command lines pass")
    parser.add_argument("--no-transparent-fused-view", action="store_true",
                        help="BISECTING: --transparent-fused-view off (on by default since 2026-11-12, D106)")
    parser.add_argument("--transparent-fused-view-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --transparent-fused-view's alone (a baseline, it, "
                             "the closing baseline; dc_bench.c)")
    parser.add_argument("--transparent-fused-interleaved-ab", action="store_true",
                        help="with --ab and --transparent-fused: the A/B disc's windows are step 6's: a baseline, "
                             "the interleaved recipes through the body too, a baseline (DC_AB2 bit 7)")
    parser.add_argument("--transparent-view-reject", action="store_true",
                        help="an interleaved transparent recipe's triangle (most of them the sky's) wholly beyond one "
                             "edge of its view's rectangle left out before it is clipped or sent, the same picture "
                             "(dc_native_strip_triangles_in_view): on by default since 2026-10-29 (discs 120 and 121: "
                             "-2.40 ms at Blood Gulch 4 views, -6.16 at Boarding Action), so this is only what old "
                             "command lines pass")
    parser.add_argument("--no-transparent-view-reject", action="store_true",
                        help="BISECTING: --transparent-view-reject off (on by default since 2026-10-29)")
    parser.add_argument("--transparent-view-reject-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, the off-view reject, a baseline "
                             "(DC_AB3 bit 5)")
    parser.add_argument("--transparent-view-reject-check", action="store_true",
                        help="each triangle the off-view reject would leave out drawn today's way and checked to "
                             "reach none of its view's pixels; the counts said on the serial log")
    parser.add_argument("--native-sky", action="store_true",
                        help="phase N38: the sky's parts drawn from their records, kept from the game's draw (the "
                             "compiled recipe, states, textures, the shader's constants; the maps' animation once a "
                             "frame), without the game's walk or the draw's set-up; the same TA words "
                             "(render_sky.c, dc_xbox_native.c): on by default since 2026-10-30 (discs 143, 144); "
                             "--no-native-sky bisects")
    parser.add_argument("--no-native-sky", action="store_true",
                        help="BISECTING: --native-sky off (on by default since 2026-10-30)")
    parser.add_argument("--sky-panorama", action="store_true",
                        help="phase N65: the sky drawn as the map's baked texture on a dome of 89 vertices (dc_sky_dome.c, "
                             "render_sky.c), in place of its model, records and hidden-sky test, where the map's "
                             "container has the bake (sky_bake.py, the converter's --sky-panorama-width); on by "
                             "default since 2026-11-03 (disc 197; --no-sky-panorama)")
    parser.add_argument("--no-sky-panorama", action="store_true",
                        help="BISECTING: --sky-panorama off (on by default since 2026-11-03: disc 197, Blood Gulch CTF "
                             "4 views frame -6.3 ms, effects -5.2; the project plan D43)")
    parser.add_argument("--animation-cursors", type=int, default=0, metavar="N",
                        help="PROBE (the image-shrink task): the animation decoder's cursors N, not 16 (the cache's "
                             "size; a miss decodes again, the same frames)")
    parser.add_argument("--animation-memo", type=int, default=0, metavar="N",
                        help="PROBE: the tick work's frame memo N entries, not 24 (a miss decodes again, the same frames)")
    parser.add_argument("--sky-preload-skip", action="store_true",
                        help="SK (tier 1, the same picture): with --sky-panorama, the map-start preload does not read the "
                             "bitmaps only a baked sky's shaders use (the converter marks them: BITM flag 0x100), which "
                             "the dome never samples. Not with --sky-panorama-clouds. On by default since "
                             "2026-11-04 (--no-sky-preload-skip)")
    parser.add_argument("--no-sky-preload-skip", action="store_true",
                        help="BISECTING: --sky-preload-skip off (on by default since 2026-11-04)")
    parser.add_argument("--camo-refraction", action="store_true",
                        help="phase CAMO (an internal note; the project plan's decision row): a camouflaged "
                             "model drawn with the frame shown's rectangle behind it (read into a 32 x 32 texture, 8 KB of "
                             "video memory while anyone is camouflaged, none otherwise), pushed outward at its "
                             "silhouette, its edge darkened (--camo-edge-dark); the first person, a flat-lit model and "
                             "the cloak's fade as today. On by default since 2026-11-12 (the user: \"camo looks better\"; "
                             "console: +2.0 ms with a cloak in view at 4 views, 0 with nobody cloaked)")
    parser.add_argument("--menu-supersample", action="store_true",
                        help="phase MF (an internal note): the main menu (ui.map, and only it) "
                             "rendered 1280 x 480 and halved by the PVR's horizontal scaler (its FSAA): the ring's edges "
                             "smoothed. The TA's grid 40 tiles wide with 8-word pointer blocks (the same bytes) and its "
                             "tile matrix in the vertex buffer's last 16 KB: no video memory taken from the textures; "
                             "every other map as before. On by default since 2026-11-19 (the project plan D188; console: the menu "
                             "stays at its 30 fps cap, the PVR's render 11 -> 21 ms of 33; --no-menu-supersample)")
    parser.add_argument("--no-menu-supersample", action="store_true",
                        help="BISECTING: --menu-supersample off (the main menu at 640 x 480, as before D188)")
    parser.add_argument("--menu-ta-room", action="store_true",
                        help="phase MF2 (an internal note): while the main menu (ui.map, and only "
                             "it) is open, the PVR's two TA vertex buffers 256 KB, not the 4-view game's 768 (the menu "
                             "sends about 20 KB a frame), and the 1 MB of video memory they give back used for the "
                             "menu's textures first; KOS's layout put back at any other map's open. Room for the menu's "
                             "full-size ring (2,730 KB) on the next base disc. On by default since 2026-11-19 (the project plan "
                             "D189; console: 4,592 -> 5,616 KB of video memory free at ui.map's open, the menu frame "
                             "unchanged; --no-menu-ta-room)")
    parser.add_argument("--no-menu-ta-room", action="store_true",
                        help="BISECTING: --menu-ta-room off (the menu's TA buffers the game's size)")
    parser.add_argument("--no-camo-refraction", action="store_true",
                        help="BISECTING: --camo-refraction off (on by default since 2026-11-12): today's rim cloak")
    parser.add_argument("--no-camo-reserve", action="store_true",
                        help="BISECTING: the refraction's 96 KB deferral buffer made at the first cloak, as before phase ND "
                             "(B5, 2026-11-16: by default it is made when a map opens, while the heap is whole, and "
                             "kept to the map's end, so a fragmented heap cannot refuse it)")
    parser.add_argument("--camo-refraction-fp", action="store_true",
                        help="PROBE (phase CAMO), with --camo-refraction: the cloaked player's own first person refracted "
                             "too (its rectangle the view's lower right), as the Xbox draws it")
    parser.add_argument("--test-camo-biped", type=float, metavar="UNITS",
                        help="PROBE (phase CAMO), with --test-camo-pose at 1 view: a cloaked biped of the player's own "
                             "kind UNITS in front of the view (KIND 2: sliding sideways at strafing speed); the player "
                             "is not cloaked (dc_camo_pose.c)")
    parser.add_argument("--camo-edge-dark", type=float, default=0.35, metavar="K",
                        help="phase CAMO, with --camo-refraction: the cloak's edge darkened (each vertex's colour times 1 "
                             "less K times its rim) in place of today's rim added: no white wash. 0.35 by default, the "
                             "user's pick (2026-11-12: \".35 is the one I think\"); 0 the rim added as the prototype was")
    parser.add_argument("--jit-diag", action="store_true",
                        help="DIAGNOSTIC (phase JIT): every 300 frames, the largest texture coordinates each structure "
                             "pass (by its step and scale) sends to the TA")
    parser.add_argument("--camo-diag", type=int, choices=(1, 2, 3), default=0,
                        help="DIAGNOSTIC (phase CAMO), with --camo-refraction: 1 the rim alone at its settled strength, "
                             "2 the refraction alone, 3 the cloaked body black (its pixels' mask)")
    parser.add_argument("--camo-diag-scale", type=float, default=1.0, metavar="S",
                        help="DIAGNOSTIC (phase CAMO): the refraction's colour times S")
    parser.add_argument("--test-camo-biped-absent", action="store_true",
                        help="PROBE (phase CAMO), with --test-camo-biped: no biped placed (the same view with nobody there)")
    parser.add_argument("--test-camo-biped-visible", action="store_true",
                        help="DIAGNOSTIC (phase VIS), with --test-camo-biped: the biped not camouflaged (a Spartan in the "
                             "player's colours, close up: the armour and visor pictures; the colour by the init's "
                             "debug_player_color)")
    parser.add_argument("--camo-side", type=int, choices=(16, 32, 64), default=32,
                        help="phase CAMO: the refraction's texture side (32 by default since the console's A/B of "
                             "2026-11-12: 64 read 3.9 ms more a frame at 4 views)")
    parser.add_argument("--camo-copy-ab", action="store_true",
                        help="with --ab: --camo-refraction built, the A/B program's windows where its time goes (the "
                             "refraction, the copy alone, the draw alone, reads alone, a quarter of the reads, cached "
                             "reads, both) between baselines (dc_bench.c)")
    parser.add_argument("--camo-refraction-ab", action="store_true",
                        help="with --ab: --camo-refraction built, the A/B program's windows a baseline (today's rim), "
                             "the refraction, the closing baseline (dc_bench.c)")
    parser.add_argument("--test-vehicle-pose", type=int, choices=(1, 2, 3, 4, 5, 6, 7), metavar="KIND",
                        help="PROBE (phase VC): from tick 90 each local player at its slot of a row across the map's field "
                             "(Blood Gulch, Sidewinder; else the first spawn), all facing one way, each with a Warthog: KIND "
                             "1 on foot (the Warthog behind), 2 on foot (the Warthog ahead, in frame), 3 seated, still, 4 "
                             "seated with the Warthog and driver not drawn, 5 seated, driving, 6 only the first player seated, 7 the "
                             "first driving and the second its gunner (dc_vehicle_pose.c)")
    parser.add_argument("--test-camo-pose", type=int, choices=(1, 2, 3), metavar="KIND",
                        help="PROBE (phase CAMO): from tick 240 the first local player camouflaged in the middle of the "
                             "map (Blood Gulch's, the fight's ring centre), the others placed 3, 10 and 25 units from it "
                             "facing it (a near, a mid and a far view of the cloak); KIND 1 all still, 2 the first player "
                             "strafing left and right a second each way, 3 (phase PS) every local player camouflaged, the "
                             "four in a line 2 units apart, the views seeing 3, 2, 2 and 3 of the others")
    parser.add_argument("--sky-panorama-clouds", action="store_true",
                        help="with --sky-panorama: the sky's moving layers (the clouds: a map of 128 texels or more "
                             "that slides) drawn from its records over the dome, as today; the maps converted with "
                             "--sky-panorama-clouds too, whose bakes leave them out (sky_bake.py --clouds). Off: the "
                             "clouds frozen in the bake (the user's pick of 2026-11-02)")
    parser.add_argument("--sky-ring-strip", action="store_true",
                        help="phase SRB (the project plan D203; ON BY DEFAULT since 2026-11-20, base disc 280, with --sky-panorama; "
                             "--no-sky-ring-strip bisects): with --sky-panorama, the sky's ring drawn as its "
                             "own strip of about 48 vertices over the dome, alpha-blended in the translucent list with its "
                             "own 256 x 256 ARGB4444 VQ texture (dc_sky_dome.c), sharp at its base and in front of the "
                             "frozen clouds. The maps need the converter's --trim-sky-ring-strip (in CONVERT_ARGS), which "
                             "takes the ring out of the dome's bake and makes the strip's record: without it a map has no "
                             "strip and this draws nothing; the converter's alone leaves the ring undrawn. +0.14 console "
                             "ms at 4 views by count (SR), +18 KB of video memory")
    parser.add_argument("--no-sky-ring-strip", action="store_true",
                        help="BISECTING: --sky-ring-strip off (the ring as the dome's bake draws it; base disc 280's maps "
                             "then have a strip nobody draws, and the dome without its ring)")
    parser.add_argument("--sky-strips", action="store_true",
                        help="phase N131's SKY (the project plan D230; tier 1, the same triangles): the sky dome (--sky-panorama) a "
                             "TA strip a column and the cloud deck (--sky-cloud-deck) chained into strips at its read, sent "
                             "by dc_pvr_strips, not three vertices a triangle. On by default with --sky-panorama "
                             "(--no-sky-strips bisects); console, Blood Gulch's 4-view fight: -0.65 ms a frame by its own "
                             "samples")
    parser.add_argument("--no-sky-strips", action="store_true", help="BISECTING: --sky-strips off")
    parser.add_argument("--no-sky-cloud-deck", action="store_true",
                        help="BISECTING: --sky-cloud-deck off (the maps' cloudless dome with no deck: no clouds)")
    parser.add_argument("--sky-cloud-deck", action="store_true",
                        help="phase CLB (the project plan D204; ON BY DEFAULT since 2026-11-20, base disc 280, with --sky-panorama and "
                             "without --sky-panorama-clouds; --no-sky-cloud-deck bisects): with --sky-panorama, the afternoon sky's clouds "
                             "moving: the Xbox's 29-vertex cloud deck drawn over the dome in three passes of the frame's "
                             "own alpha (dc_sky_clouds.c), the clouds' texture sliding at the shader's "
                             "rate (one tile in 30 s). The maps need the converter's --sky-cloud-deck (in CONVERT_ARGS), "
                             "which bakes the dome without the clouds and keeps the deck as a record: without it a map "
                             "has no deck and this draws nothing; the converter's alone leaves the clouds out. +0.17-0.20 "
                             "console ms at 4 views by count (CL), about 48 KB of video memory")
    parser.add_argument("--sky-panorama-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, --sky-panorama, a baseline (with "
                             "--ab-interleave, the panorama against the baseline)")
    parser.add_argument("--native-sky-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, the native sky, a baseline "
                             "(DC_AB3 bit 20)")
    parser.add_argument("--native-sky-check", action="store_true",
                        help="the native sky's sends hashed and not sent, then the game's draw hashed and sent, "
                             "compared part by part each view; the counts said on the serial log")
    parser.add_argument("--native-sky-parity", action="store_true",
                        help="the native sky on in odd frames, off in even: the model's A/B in one binary")
    parser.add_argument("--no-transparent-batch", action="store_true",
                        help="BISECTING: --transparent-batch off (on by default since 2026-11-05: lever T, effects -2.0 Blood Gulch CTF, -3.7 Carousel (dcload, 2026-11-05))")
    parser.add_argument("--transparent-batch", action="store_true",
                        help="N67's lever T: the structure's transparent groups whose order does not matter (additive, "
                             "no state of their own) drawn, within each run of them in the sorted order, a shader at a "
                             "time by one set-up (rasterizer_transparent_geometry.c). Exact; off until the console's A/B")
    parser.add_argument("--transparent-batch-ab", action="store_true",
                        help="with --ab: the A/B disc's windows a baseline, the batch, a baseline (DC_AB bit 31)")
    parser.add_argument("--no-transparent-empty", action="store_true",
                        help="BISECTING: --transparent-empty off (on by default since 2026-11-05: lever T0, effects -0.8 to -2.8 (dcload, 2026-11-05))")
    parser.add_argument("--transparent-empty", action="store_true",
                        help="N67's T0: a structure transparent group whose triangles would send nothing (each behind "
                             "the near plane or facing away, by a margin) left out before its set-up "
                             "(rasterizer_transparent_geometry.c, dc_xbox_native.c). Exact; off until the console's A/B")
    parser.add_argument("--transparent-empty-ab", action="store_true",
                        help="with --ab: the A/B disc's windows a baseline, T0, a baseline; with --transparent-batch-ab "
                             "too, a baseline, T0, T0 and the batch, a baseline (DC_AB2 bit 13)")
    parser.add_argument("--transparent-empty-check", action="store_true",
                        help="--transparent-empty's groups found and drawn anyway: any that asked the TA for a "
                             "parameter, and any whose draw's matrix or cull was not the test's, counted "
                             "('transparent empty check:' lines)")
    parser.add_argument("--item-records", action="store_true",
                        help="phase N38 part 2: a structure generic transparent item's group draw replaced, while "
                             "its record is current and the game's time the same, by the record's rows c[-84..-74] and "
                             "the draw (rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c): on by default "
                             "since 2026-11-02 (disc 176; --no-item-records)")
    parser.add_argument("--item-records-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, the item records, a baseline "
                             "(DC_AB3 bit 24)")
    parser.add_argument("--item-records-check", action="store_true",
                        help="every item's group draw the game's way, its rows compared with the record's for the "
                             "same time; the counts said on the serial log")
    parser.add_argument("--no-scenery-cull", action="store_true",
                        help="BISECTING: --scenery-cull off (on by default since 2026-11-05: the scenery cull, Blood Gulch CTF objects -1.8 (dcload, 2026-11-05))")
    parser.add_argument("--scenery-cull", action="store_true",
                        help="the scenery cull (render_objects.c, models.c; the project plan section 3, the user 2026-11-03): scenery "
                             "that cannot hide a player (small, or see-through foliage) is left out of the rendered objects "
                             "while under --scenery-cull-pixels across, back at 1.3 times that; an opaque object big enough "
                             "to hide a crouching player is always drawn. Off until its console A/B")
    parser.add_argument("--scenery-cull-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, the scenery cull, a baseline (DC_AB3 bit 24)")
    parser.add_argument("--scenery-cull-list", action="store_true",
                        help="the check build: every scenery type of the map said on the serial log as cullable or protected, "
                             "with its size, its parts' opacity and why; nothing is culled")
    parser.add_argument("--scenery-cull-pixels", type=float, metavar="N", default=60.0,
                        help="the scenery cull's size: under N pixels across (the sphere's diameter) it is culled (default 60)")
    parser.add_argument("--scenery-cull-cover", type=float, metavar="WU", default=0.30,
                        help="the scenery cull's cover size: an opaque object whose bounding sphere is this many world units "
                             "across or more can hide a crouching player (default 0.30)")
    parser.add_argument("--scenery-cull-protect-foliage", action="store_true",
                        help="BISECTING: see-through foliage big enough to hide a player is protected too (the default "
                             "culls it: the user, 2026-11-03)")
    parser.add_argument("--item-records-parity", action="store_true",
                        help="the item records on in odd frames, off in even: the model's A/B in one binary")
    parser.add_argument("--scenery-skip-probe", action="store_true",
                        help="PROBE (lever S's sizing): the scenery left out of the rendered objects in odd frames, "
                             "so the cache model's odd and even frames differ by what it costs")
    parser.add_argument("--scenery-records", action="store_true",
                        help="phase N67, lever S: the static scenery found from lists made once a map and drawn "
                             "from records (node matrices kept), left out of the occlusion test "
                             "(render_objects.c, models.c); off until its console A/B")
    parser.add_argument("--scenery-skip-pixels", type=float, metavar="N", default=0.0,
                        help="PROBE (the cut-tier page; lever S's, renamed from --scenery-cull-pixels, which the scenery "
                             "cull took): with --scenery-records, a scenery object whose sphere is "
                             "under N pixels across is not drawn. Never a play disc's")
    parser.add_argument("--scenery-records-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, the scenery records, a baseline "
                             "(DC_AB3 bit 24)")
    parser.add_argument("--scenery-records-check", action="store_true",
                        help="the scenery found both ways and compared each view, the matrices too; the game draws; "
                             "the counts said on the serial log")
    parser.add_argument("--scenery-records-parity", action="store_true",
                        help="the scenery records on in odd frames, off in even: the model's A/B in one binary")
    parser.add_argument("--slow-frames", type=int, metavar="MS", default=0,
                        help="DIAGNOSTIC (phase N38): a frame longer than MS said on the serial log by its number, "
                             "and the native sky's records made (with the frame) likewise")
    parser.add_argument("--sky-strip-reject", action="store_true",
                        help="phase N38 part 2, with --native-sky: a triangle of the sky's strip parts (a "
                             "crossing meshlet's) wholly beyond one edge of its view's rectangle left out before it "
                             "is clipped or sent, a run of triangles broken around it (D21's reject for the strip "
                             "parts): the same picture, fewer TA words. Off until the console's A/B")
    parser.add_argument("--sky-triangle-verdict", action="store_true",
                        help="phase N38 part 2: an interleaved transparent draw's triangles' verdict (degenerate, "
                             "behind, off the view) made once for every pass, not once a pass "
                             "(dc_native_strip_triangles_passes): the same TA words. Off until the console's A/B")
    parser.add_argument("--sky-joined-kept", action="store_true",
                        help="phase N38 part 2, with --native-sky: a sky part's meshlets' joined strips kept with "
                             "its record, not made each view: the same TA words. Off until the console's A/B")
    parser.add_argument("--sky-strip-reject-parts", type=int, metavar="MASK", default=7,
                        help="DIAGNOSTIC: the strip reject's mechanisms, 1 a crossing triangle left out, 2 a run of "
                             "triangles in front broken around one, 4 a meshlet wholly off left out (all, 7)")
    parser.add_argument("--sky-items-parity", type=int, metavar="MASK", default=0,
                        help="the sky's items of these bits (1 strip reject, 2 triangle verdict, 4 joined kept) on in "
                             "odd frames, off in even, with --native-sky on in all: the model's A/B in one binary")
    parser.add_argument("--sky-items-ab", action="store_true",
                        help="with --ab and --native-sky: the A/B disc's windows choose the sky's items "
                             "(DC_AB3 bits 21, 22, 23)")
    parser.add_argument("--sky-items-check", action="store_true",
                        help="with --native-sky-check: the records' draw with the verdict and the joined strips on, "
                             "the game's with them off, compared (the strip reject has its own check)")
    parser.add_argument("--sky-strip-reject-check", action="store_true",
                        help="the strip reject's triangles drawn today's way and checked to reach none of their "
                             "view's pixels; the counts said on the serial log")
    parser.add_argument("--native-transparent-structure", action="store_true",
                        help="phase N44: the structure's transparent pieces by K1's fused body (each piece's vertices "
                             "from the Xbox's environment vertices by its indices to each pass's staged TA vertex in "
                             "one loop, dc_transparent_structure_sh4.S; today's triangle walk and clipper): the same "
                             "TA words. On by default since 2026-11-02 (discs 182, 183; --no-native-transparent-structure)")
    parser.add_argument("--native-transparent-structure-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, the structure's transparent kernel, "
                             "a baseline (DC_AB2 bit 22)")
    parser.add_argument("--native-transparent-structure-check", action="store_true",
                        help="each structure transparent piece the kernel takes drawn by it, its sends hashed and not "
                             "sent, then today's way, hashed and sent, and compared; the counts said on the serial log")
    parser.add_argument("--native-transparent-structure-parity", action="store_true",
                        help="the structure's transparent kernel on in odd frames, off in even: the model's A/B in one "
                             "binary")
    parser.add_argument("--native-transparent-structure-cull", action="store_true",
                        help="with the kernel's switch: a piece of the kernel's with every vertex in front of the near "
                             "plane and beyond one edge of its view is left out (D21's rule for whole pieces: the TA "
                             "words change, not the picture); with -check, counted on the serial log, not left out")
    parser.add_argument("--self-illumination-xbox", action="store_true",
                        help="a self-illuminated structure material's glow added after its lightmap pass, before "
                             "the base and detail maps multiply it, as the Xbox's lightmap pass adds it (with "
                             "convert_map --self-illumination-red: the Xbox's primary term). On by default since "
                             "2026-11-04 (the user's yes on N44's pictures; --no-self-illumination-xbox)")
    parser.add_argument("--no-self-illumination-xbox", action="store_true",
                        help="BISECTING: --self-illumination-xbox off, and its plasma with it (on by default since "
                             "2026-11-04)")
    parser.add_argument("--self-illumination-plasma", action="store_true",
                        help="with --self-illumination-xbox: a self-illumination's plasma added over its glow, the "
                             "Xbox's combiners' colours of the converter's PAL8 plasma texture (convert_map "
                             "--self-illumination-plasma) in a palette bank made once a frame; the palette ARGB8888. "
                             "On by default since 2026-11-04 (--no-self-illumination-plasma)")
    parser.add_argument("--no-self-illumination-plasma", action="store_true",
                        help="BISECTING: --self-illumination-plasma off (on by default since 2026-11-04)")
    parser.add_argument("--self-illumination-plasma-every", type=int, default=1, metavar="N",
                        help="with --self-illumination-plasma: its palettes made every Nth frame (default 1)")
    parser.add_argument("--self-illumination-ab", action="store_true",
                        help="with --ab: --self-illumination-xbox and --self-illumination-plasma built, the A/B disc's "
                             "windows a baseline (today's order, no plasma), them, a baseline (DC_AB4 bit 0)")
    parser.add_argument("--transparent-composite", action="store_true",
                        help="a sampled transparent shader with a composite (convert_map --transparent-composite) "
                             "drawn as one map, the composite: its maps rendered into a texture once a frame, between "
                             "frames, shared by every view (dc_xbox_native.c, composites). On by default since "
                             "2026-11-04 (the user's yes on N44's pictures; --no-transparent-composite)")
    parser.add_argument("--no-shield-band", action="store_true",
                        help="BISECTING: --shield-band off (the shield family's stand-in; base disc 280's maps carry the "
                             "composite records either way)")
    parser.add_argument("--no-water-ripple", action="store_true",
                        help="BISECTING: --water-ripple off (the water as before D201; the maps' tile is not drawn)")
    parser.add_argument("--shield-band", action="store_true",
                        help="phase WPB's B (ON BY DEFAULT since 2026-11-20, base disc 280's maps carry it; --no-shield-band "
                             "bisects): a map's band composites "
                             "(convert_map --shield-band: the teleporter shield's and the needler core's bright band, "
                             "a CMPB record) drawn, the band composed by the PVR's blends once a frame with the other "
                             "composites (dc_xbox_native.c composite_layers); else those shaders' stand-in as before "
                             "(the project plan D200)")
    parser.add_argument("--water-ripple", action="store_true",
                        help="phase WPB's W3 (ON BY DEFAULT since 2026-11-20, base disc 280's maps carry the tiles; "
                             "--no-water-ripple bisects): a water's "
                             "reflection drawn as the converter's ripple tile (convert --water-ripple) in two drifting "
                             "passes after its multiply, times half the view's tint, added by the frame's alpha "
                             "(dc_xbox_native.c water_ripple_draw; the project plan D201); a water with no tile as before")
    parser.add_argument("--no-plasma-pattern", action="store_true",
                        help="BISECTING: --plasma-pattern off (the shield flare's flat colour as before phase SF)")
    parser.add_argument("--plasma-pattern", action="store_true",
                        help="phase SF (ON BY DEFAULT since 2026-12-12, the user: \"Fixed flare looks good\"; "
                             "--no-plasma-pattern bisects; an internal note): "
                             "a plasma shader's (the shield flare's) pass drawn as the converter's lacework tile "
                             "(convert --plasma-pattern, a record keyed to the shader's tag) scrolled over the model as "
                             "the shader's primary noise map is, in the colour the eye's angle lerps, in place of the "
                             "flat colour (dc_xbox_native.c plasma_recipe); a plasma shader with no tile as before")
    parser.add_argument("--no-flare-half-rate", action="store_true",
                        help="BISECTING: --flare-half-rate off (a unit's shield flare drawn every frame at 3-4 views)")
    parser.add_argument("--flare-half-rate", action="store_true",
                        help="phase SF's FLH (N172's; ON BY DEFAULT since 2026-12-12, the user: \"Yeah let's try that\"; "
                             "--no-flare-half-rate bisects): at 3 and 4 views a unit's shield flare "
                             "(its modifier shader) drawn every other frame, alternating by object (render_objects.c); "
                             "rendering only")
    parser.add_argument("--plasma-pattern-proxy", action="store_true",
                        help="PROBE for the console on maps converted before the tile (disc 288's): with --plasma-pattern, "
                             "a shader with no tile draws its primary noise map in the tile's place, the same pass at "
                             "the same cost (the look is not the tile's). Never a play build")
    parser.add_argument("--no-transparent-composite", action="store_true",
                        help="BISECTING: --transparent-composite off (on by default since 2026-11-04)")
    parser.add_argument("--transparent-composite-ab", action="store_true",
                        help="with --ab: --transparent-composite built, the A/B disc's windows a baseline, the "
                             "composites, a baseline (DC_AB4 bit 1)")
    parser.add_argument("--glow-bake-ab", action="store_true",
                        help="with --ab, on maps converted with the trim's --trim-glow-bake: the A/B disc's windows a "
                             "baseline (the baked pieces drawn, over their baked light), the bake (left out), a "
                             "baseline (structure_visibility.c; DC_AB4 bit 8; phase N69)")
    parser.add_argument("--transparent-hidden", action="store_true",
                        help="the structure's hidden transparent pieces left out (dc_transparent_hidden.c, N44's second "
                             "design): each unit of a transparent material's surfaces drawn in a view only when its "
                             "sphere is neither beyond its cluster's portal frustum nor wholly in the shadow of one "
                             "opaque structure polygon. On by default since 2026-11-02 (discs 189, 190, 191; "
                             "--no-transparent-hidden)")
    parser.add_argument("--transparent-hidden-count", action="store_true",
                        help="the hidden test's verdicts made and counted, nothing left out (\"transparent hidden:\" "
                             "lines on the serial log)")
    parser.add_argument("--transparent-hidden-portal", action="store_true",
                        help="with one of the hidden test's switches: its portal stage alone (each unit beyond its "
                             "cluster's portal frustum), no blocker stage and no rays")
    parser.add_argument("--transparent-hidden-blocker-least", type=int, default=8, metavar="N",
                        help="with the hidden test: a unit of fewer than N triangles casts no blocker ray of its own "
                             "(a blocker it kept is still tried): a ray costs more than drawing a few triangles the "
                             "depth test hides, so the same pixels (dc_transparent_hidden.c; phase N69; 8 by default "
                             "since 2026-11-05: Carousel effects -2.0, Blood Gulch CTF about -0.5, dcload; 0 bisects)")
    parser.add_argument("--transparent-hidden-blocker-least-ab", action="store_true",
                        help="A/B with --ab and --transparent-hidden-blocker-least N: the rule on in its window alone "
                             "(dc_bench.c's windows b1, sb, b2)")
    parser.add_argument("--transparent-hidden-walls", action="store_true",
                        help="PROBE with --transparent-hidden-count: a blocker as a whole wall (the opaque collision "
                             "surfaces of one plane joined at the map's load), its counts, memory and time to make")
    parser.add_argument("--transparent-hidden-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are a baseline, the hidden test, a baseline (DC_AB2 "
                             "bit 19)")
    parser.add_argument("--no-transparent-hidden-gate", action="store_true",
                        help="the hidden test without its self-gating (a view that hid little skips the test while "
                             "its camera stays in its cluster)")
    parser.add_argument("--transparent-hidden-check", action="store_true",
                        help="the hidden test's verdicts, the hidden triangles drawn as a solid magenta over what is "
                             "behind them with their draw's depth test (no depth write) and the rest as today: a "
                             "unit truly hidden shows no pixel, any magenta pixel is one that was not")
    parser.add_argument("--transparent-hidden-parity", action="store_true",
                        help="the hidden test on in odd frames, off in even: the model's A/B in one binary")
    parser.add_argument("--transparent-fused-check", action="store_true",
                        help="with --transparent-fused: each fused meshlet's staged vertices compared with today's "
                             "stages, drawn today's way; the differences said on the serial log")
    parser.add_argument("--transparent-kernel-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N4's transparent kernel: a baseline, the "
                             "kernel, a baseline (dc_bench.c)")
    parser.add_argument("--tier-b-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N8b's tier B: a baseline with today's levels "
                             "(no model at level 0), tier B, a baseline (dc_bench.c, models.c)")
    parser.add_argument("--phase-n-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N's probes (a baseline, --whole-meshlets, "
                             "--view-tiles, both, a baseline), each window's render time reported too")
    parser.add_argument("--phase-n-tiers-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N's tier options, view tiles on in every "
                             "window (a baseline, detail maps off in split views, a baseline), the render reported")
    parser.add_argument("--phase-n-ladder-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N's ladder of sacrifice in split views, view "
                             "tiles on in every window: full, light, medium, heavy, full (dc_bench.c)")
    parser.add_argument("--phase-n-floor-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N's engine floor, view tiles on: a baseline, "
                             "the vertex paths sending nothing, and without the HUD too, a baseline (dc_bench.c)")
    parser.add_argument("--renderer-unit-opt", action="append", default=[], metavar="UNIT=LEVEL",
                        help="one renderer unit's optimisation in place of --renderer-opt's (e.g. dc_native.c=O3); "
                             "repeatable")
    parser.add_argument("--hot-functions", type=Path, metavar="FILE",
                        help="the functions FILE names (one a line, # a comment) linked first in .text, together and "
                             "in order: a tick's hot code kept out of its own way in the instruction cache")
    parser.add_argument("--cold-os", action="store_true",
                        help="the units no function of dreamcast/link_order.txt is in (dreamcast/cold_units.txt, made "
                             "by dreamcast/tools/cold_units.py) built -Os: code the traces never ran, 21-34% smaller "
                             "at -Os (an internal note, step 14): on by default in the multiplayer disc since "
                             "2026-10-30 (-19,200 bytes, Flycast identical at 4 views on four scenes)")
    parser.add_argument("--no-cold-os", action="store_true",
                        help="BISECTING: --cold-os off (on by default in the multiplayer disc)")
    parser.add_argument("--link-order", action="store_true",
                        help="the trace-ordered link: the functions of dreamcast/link_order.txt (a Pettis-Hansen order "
                             "of the code a bloodgulch-4p-ctf trace ran, the program's own units only: "
                             "dreamcast/tools/link_order.py --map) linked first, as --hot-functions does. On by default "
                             "in the multiplayer disc since 2026-11-10 (the project plan D89: -0.95 ms at 4 views on the "
                             "console), off on the network disc and with --hot-functions")
    parser.add_argument("--link-order-file", type=Path, metavar="FILE", default=None,
                        help="phase LTO: --link-order's order from FILE in place of dreamcast/link_order.txt, the "
                             "layout switches (--pgo-layout, --cold-os) staying as they are; "
                             "dreamcast/link_order_lto.txt is the order of an --lto trace (tools/link_order.py --map)")
    parser.add_argument("--no-link-order", action="store_true",
                        help="BISECTING: --link-order off (on by default in the multiplayer disc)")
    parser.add_argument("--align-functions", default=None, metavar="SPEC",
                        help="phase N202 (off): -falign-functions=SPEC on the game's and dreamcast/src's C units (D90's "
                             "profiled units; 32:17 = a function's entry on a 32-byte I-cache line where that pads at most "
                             "16 bytes). GCC aligns only functions it compiles for speed, so with --pgo-layout the code "
                             "the profile never ran keeps its packing; KOS and the C library unchanged. Layout only")
    parser.add_argument("--align-loops", default=None, metavar="SPEC",
                        help="phase N202 (off): -falign-loops=SPEC on the same units (a hot loop's head on a line)")
    parser.add_argument("--align-hot", action="store_true",
                        help="phase AR (an internal note, N202's A+R; tier 1, layout only): "
                             "--align-functions 32:17 (a hot entry on a 32-byte I-cache line where the pad is at most 16 "
                             "bytes) with --data-align 0x4000 (the data's phase fixed, so the code's growth does not redraw "
                             "the data's placement); text +24 KB, heap -26 KB")
    parser.add_argument("--no-align-hot", action="store_true",
                        help="BISECTING: --align-hot off (on by default in the multiplayer disc since 2026-12-15: console "
                             "Damnation 4v fight -0.70, Carousel -0.49, BG -0.19; BG 2v fight -0.01)")
    parser.add_argument("--lto", nargs="?", const="one", choices=("none", "one", "balanced"), default=None,
                        help="phase LTO (on by default in the multiplayer disc, the project plan D212): -flto on the game's, OpenCE's and the platform's C units and the link "
                             "(KOS and libsh4zam stay as built). The value is -flto-partition: 'one' (the default "
                             "value) and 'none' keep the whole program in one unit, so the trace link order can still "
                             "place its functions; 'balanced' is GCC's own split")
    parser.add_argument("--no-lto", action="store_true",
                        help="BISECTING: --lto off (on by default in the multiplayer disc, the project plan D212)")
    parser.add_argument("--lto-exclude", default="", metavar="UNIT,...",
                        help="phase LTO (a bisect): with --lto, these units (file names, e.g. dc_native.c; "
                             "'renderer' for the renderer's seven; or a group: game, opence, platform) built without LTO")
    parser.add_argument("--ipa-pta", action="store_true",
                        help="phase LTO (off): -fipa-pta, interprocedural points-to analysis, on the units --lto "
                             "builds (and at its link); with --lto only")
    parser.add_argument("--pgo-layout", nargs="?", const="all", choices=("game", "all"), default=None,
                        help="phase P: the profile-guided hot/cold layout (-fbranch-probabilities from the arcs "
                             "profile in dreamcast/profile/, dreamcast/tools/pgo_profile.py). A function the profile's "
                             "windows never ran is compiled for size and linked after all hot code; in each function "
                             "that ran, the blocks never run go after the rest; the hot functions keep --link-order's "
                             "order. Not -fprofile-use (no new inlining or unrolling), and not "
                             "-freorder-blocks-and-partition (GCC 15.2's SH backend misplaces constant pools with it). "
                             "'game': the game's units (OpenCE's source) only, step 1; 'all' (the default value): and "
                             "dreamcast/src's C units. A function whose code changed since the profile keeps today's "
                             "layout. On by default in the multiplayer disc since 2026-11-10 (the project plan D90: -2.40 ms at 4 "
                             "views on the console), off on the network disc, with a --hot-functions list and in a "
                             "--profile-generate build")
    parser.add_argument("--no-pgo-layout", action="store_true",
                        help="BISECTING: --pgo-layout off (on by default in the multiplayer disc: the project plan D90)")
    parser.add_argument("--pgo-profile", type=Path, default=None, metavar="DIR",
                        help="--pgo-layout's profile (default dreamcast/profile)")
    parser.add_argument("--profile-generate", action="store_true",
                        help="DEVELOPMENT (phase P): the game's and dreamcast/src's C units instrumented "
                             "(-fprofile-arcs -fprofile-info-section), the profile printed on the serial console at "
                             "frame --profile-dump-frame (dreamcast/src/dc_profile_dump.c), and the fixed regions "
                             "raised by --fixed-raise for the longer image: Flycast's 32 MB mode only "
                             "(dreamcast/tools/pgo_profile.py runs it)")
    parser.add_argument("--profile-dump-frame", type=int, default=600, metavar="N",
                        help="--profile-generate: the frame whose end prints the profile (600)")
    parser.add_argument("--profile-start-frame", type=int, default=0, metavar="N",
                        help="--profile-generate: the counts printed at frame N too, so the profile is the window "
                             "between (the map's load and the warm-up left out); 0: none")
    parser.add_argument("--fixed-raise", type=lambda v: int(v, 0), default=0x1000000, metavar="BYTES",
                        help="--ram32-layout: how far the fixed regions move up (0x1000000: to the top of Flycast's "
                             "32 MB)")
    parser.add_argument("--ram32-layout", action="store_true",
                        help="DEVELOPMENT: the fixed regions at the top of Flycast's 32 MB (--fixed-raise), for a "
                             "program or a tag cache that 16 MB cannot hold (the campaign slice b30); Flycast's 32 MB "
                             "mode only. --profile-generate implies it. Its maps are linked to its own tag cache "
                             "(make_disc.sh: the build directory's fixed_raise)")
    parser.add_argument("--data-align", type=lambda v: int(v, 0), default=0, metavar="BYTES",
                        help="the read-only data, .data and .bss start on a BYTES boundary (16384: the operand cache's "
                             "size), so two links whose code differs keep their static data on the same cache sets: a "
                             "code-layout A/B that measures the code alone (phase N95). Costs up to BYTES of the heap")
    parser.add_argument("--game-o2", action="store_true",
                        help="the game's -Os directories that run each frame (main, camera, sound, interface, "
                             "input) at -O2 instead, for the console to decide (phase 4 step 4)")
    parser.add_argument("--phase-timers", action="store_true",
                        help="time the game's phases (game_tick, render_frame, ...) with the linker's --wrap and print "
                             "them with each bench line (dreamcast/src/dc_phase_timers.c)")
    parser.add_argument("--fp-near-count", action="store_true",
                        help="PROBE: each model path's meshlets by how the near plane was decided (the sphere, a "
                             "vertex behind it, a triangle across it): fpnear: lines (dc_xbox_native.c)")
    parser.add_argument("--memset-census", action="store_true",
                        help="PROBE: memset's and memcpy's calls (and the game's csmemset and csmemcpy) by caller and size, every 256 frames "
                             "(dreamcast/src/dc_memset_census.c; memsetc: lines)")
    parser.add_argument("--item-census", action="store_true",
                        help="PROBE (phase N36): each render line's draw items and PVR calls a frame, their state "
                             "changes, and how many repeat last frame's or draw nothing, printed with each bench line "
                             "(dreamcast/src/dc_item_census.c)")
    parser.add_argument("--tick-census", action="store_true",
                        help="PROBE (phase N37): how much of each tick repeats last tick's: each object type's "
                             "updates that leave it as it was, the lights' refreshes, the queries whose inputs and "
                             "outputs repeat, printed with each bench line (dreamcast/src/dc_tick_census.c)")
    parser.add_argument("--campaign-census", action="store_true",
                        help="MEASUREMENT (phase CM1, --disc campaign only): the AI's parts timed, rays and path "
                             "searches counted, the AI's meters and the game state's pools at most, printed with each "
                             "bench line (dreamcast/src/dc_campaign_census.c)")
    parser.add_argument("--hud-census", action="store_true",
                        help="PROBE (phase N6 part A): the HUD line's functions timed and what each draw site draws "
                             "hashed, printed with each bench line (dreamcast/src/dc_hud_census.c)")
    parser.add_argument("--no-native-hud", action="store_true",
                        help="BISECTING: the HUD drawn by the game's drawing, not natively from the map's HUDA "
                             "atlas (phase N6, dreamcast/src/dc_native_hud.c; on by default since 2026-10-27)")
    parser.add_argument("--hud-panels", action="store_true",
                        help="phase N6's 3c: a HUD panel's quads (the weapon's, the grenades', the unit's background, "
                             "shield and health) kept and sent again while its inputs are the same, the game's "
                             "per-element calls skipped (dreamcast/src/dc_native_hud.c): on by default since 2026-10-28 (disc 84: panels and one write -0.66 ms at 4 views), so this is only what old command "
                             "lines pass")
    parser.add_argument("--no-hud-panels", action="store_true",
                        help="BISECTING: --hud-panels off (on by default since 2026-10-28: disc 84: panels and one write -0.66 ms at 4 views)")
    parser.add_argument("--hud-panels-check", action="store_true",
                        help="PROBE (with --hud-panels): every kept panel drawn again and compared with what was "
                             "kept; differences printed (dc_native_hud.c)")
    parser.add_argument("--hud-batch", action="store_true",
                        help="phase N6's 3c: a view's HUD quads sent in one write, each run's polygon header "
                             "compiled once and kept (dc_native_hud.c, dc_pvr.c's dc_pvr_quad_runs): on by default since 2026-10-28 (disc 84: panels and one write -0.66 ms at 4 views), so this is only what old command "
                             "lines pass"
                             "console A/B")
    parser.add_argument("--no-hud-batch", action="store_true",
                        help="BISECTING: --hud-batch off (on by default since 2026-10-28: disc 84: panels and one write -0.66 ms at 4 views)")
    parser.add_argument("--hud-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N6's 3c: a baseline, the kept panels, the "
                             "one-write flush, both, a baseline (dc_bench.c)")
    parser.add_argument("--king-batch", action="store_true",
                        help="phase N6's follow-on for N31: King of the Hill's boundary, its edges in one submit "
                             "(one transparent group a view, not one an edge) in the sort's order "
                             "(game_engine_king.c): on by default since 2026-10-29 (disc 127: -13.22 ms at 4 views in "
                             "King), so this is only what old command lines pass")
    parser.add_argument("--king-fence-native", action="store_true",
                        help="phase R1 (an internal note): King of the Hill's fence by a short "
                             "path: its quads and their compressed vertices made once a hill, not a view (the "
                             "compression was 190 of its 590 Flycast us a view), the group's centroid from every edge as "
                             "the batch makes it (the same place in the transparent sort), and only the edges in the "
                             "view's frustum in its buffers (an edge all of whose corners are beyond one side plane or "
                             "nearer than the near plane covers no pixel). Tier 1, the same pixels "
                             "(game_engine_king.c; needs --king-batch, on by default). On by default since 2026-11-20 "
                             "(the project plan D198: Damnation King 4 views -2.55 ms over dcload)")
    parser.add_argument("--no-king-fence-native", action="store_true",
                        help="BISECTING: --king-fence-native off (on by default since 2026-11-20, the project plan D198: Damnation "
                             "King 4 views -2.55 ms over dcload, windows -3.24 and -1.85)")
    parser.add_argument("--king-fence-native-check", action="store_true",
                        help="--king-fence-native with its check: every view, today's quads made again and compared "
                             "with the kept ones and their compressed copy ('king fence native check:' lines, "
                             "DIFFERENCE on a mismatch; counts the edges left out of view)")
    parser.add_argument("--king-fence-native-parity", type=int, default=0, choices=(0, 1, 2),
                        help="the picture check: one program draws the fence natively on the frames of one parity (1: "
                             "even, 2: odd) and the game's way on the others, so that two builds freeze on a frame each "
                             "way at the same game time (0: off)")
    parser.add_argument("--king-fence-native-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --king-fence-native: a baseline (the null test "
                             "with --ab-interleave), it on, it on (dc_bench.c; DC_AB5 bit 27)")
    parser.add_argument("--aim-order", action="store_true",
                        help="phase AO (N124's find, an internal note): the crosshair name's tests "
                             "(game_engine.c find_closest_player_index) in a cheaper order: the distance, then the target "
                             "point's angle, the line-of-sight ray (about 200 us a candidate) last, where it went to every "
                             "live biped in the eye's PVS first. Tier 1, the same answer (--aim-order-check). On by default since 2026-11-23 (the project plan D207: dcload, disc 280, HUD line about -0.45 at 4 views, with --aim-players -0.6 to -0.75)")
    parser.add_argument("--no-aim-order", action="store_true",
                        help="BISECTING: --aim-order off (on by default since 2026-11-23, the project plan D207)")
    parser.add_argument("--aim-order-check", action="store_true",
                        help="--aim-order with its check: the old order's verdict for every candidate beside the new "
                             "('aim order check:' lines, DIFFERENCE on a mismatch)")
    parser.add_argument("--aim-players", action="store_true",
                        help="phase AO's AO2: the crosshair name's walk of the PVS (every collideable object of every "
                             "cluster the eye's sees) left out when no biped in the world is within its 20 units and "
                             "its angle: the answer is NONE without it. Tier 1, exact (--aim-players-check). On by default since 2026-11-23 (the project plan D207)")
    parser.add_argument("--no-aim-players", action="store_true",
                        help="BISECTING: --aim-players off (on by default since 2026-11-23, the project plan D207)")
    parser.add_argument("--aim-players-check", action="store_true",
                        help="--aim-players with its check: where the walk is left out it runs anyway and none of its "
                             "candidates may pass ('aim players check:' lines)")
    parser.add_argument("--aim-order-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --aim-order (DC_AB5 bit 12): a baseline (the null "
                             "test with --ab-interleave), it on three times; with --aim-players too, --aim-players' "
                             "windows (bit 13) beside them: b1, o1, p1, o2, p2 (dc_bench.c)")
    parser.add_argument("--no-king-batch", action="store_true",
                        help="BISECTING: --king-batch off (on by default since 2026-10-29: disc 127: -13.22 ms at 4 "
                             "views in King)")
    parser.add_argument("--king-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --king-batch's: a baseline, the boundary in "
                             "one submit, a baseline (dc_bench.c; DC_AB3_KING_BATCH)")
    parser.add_argument("--no-geom-v2", action="store_true",
                        help="BISECTING: a GEOM version-2 structure block (convert --geom-shared-positions) drawn as "
                             "version 1, each vertex transformed (phase N33); a version-1 block is always")
    parser.add_argument("--geom-v2-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N33's: version 1, version 2, version 1, "
                             "version 2, version 1, on a map converted with --geom-shared-positions (dc_bench.c; "
                             "DC_AB3_GEOM_V2)")
    parser.add_argument("--geom-v2-check", action="store_true",
                        help="with the floor kernels: each GEOM version-2 structure meshlet also drawn as version 1 "
                             "and compared, staging records, runs, corners, fog and TA words ('geomcheck:' lines; "
                             "phase N33)")
    parser.add_argument("--native-decals", action="store_true",
                        help="phase N42 (an internal note): the decals drawn from a retained "
                             "list: a decal's centre and radius measured once at its birth, a cluster's layer kept in "
                             "the order it is drawn in, each view walking it natively (the range and the view's "
                             "edges against each sphere, then the corners and a strip a quad, dc_pvr_quads) "
                             "(dc_decals.c, rasterizer_xbox_decals.c, decals.c). The same picture; OFF by default "
                             "until its console A/B")
    parser.add_argument("--no-native-decals", action="store_true",
                        help="BISECTING: --native-decals off (on by default since 2026-11-01: disc 154, the fight, "
                             "effects 78.68 -> 37.96, -40.4 ms)")
    parser.add_argument("--no-decals-shared-life", action="store_true",
                        help="BISECTING: --decals-shared-life off (on by default since 2026-11-01, the user's yes: disc "
                             "155, the fight, effects -12.0 ms)")
    parser.add_argument("--native-decals-check", action="store_true",
                        help="with --native-decals: every decal also drawn the game's way (dc_native_decals_draw, "
                             "its triangles kept) and compared word for word; a decal the view leaves out verified "
                             "off the view; counts printed (dc_decals.c)")
    parser.add_argument("--decals-shared-life", action="store_true",
                        help="phase N42 (user, 2026-10-31: \"yes decals can share lifetime\"; the project plan section 3, "
                             "cut tier 2): a decal's life beyond 0.7 s shared by the local players as the particles' "
                             "is: 180 s is 45 s with four views, 90 with two; its fade starts that much sooner "
                             "(decals.c). OFF by default until its console A/B")
    parser.add_argument("--decals-shared-life-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --decals-shared-life's: a baseline, the shared "
                             "life, the shared life again (the decals it retires do not come back: the third is "
                             "the second's closing check, not a baseline) (dc_bench.c; DC_AB3_DECALS_SHARED_LIFE)")
    parser.add_argument("--native-decals-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --native-decals's: a baseline, the retained "
                             "list, a baseline (dc_bench.c; DC_AB3_NATIVE_DECALS)")
    parser.add_argument("--decals-native", action="store_true",
                        help="phase DCL (an internal note; N128's candidate; tier 1, the same TA "
                             "words): a layer's decals of a cluster by one native pass (dc_decals.c dc_decals_pass): "
                             "the visibility set found once, and the set and sphere tests, the run's state and the "
                             "emit in one loop, in place of three calls a decal. With --native-decals (on by default). "
                             "On by default since 2026-11-25 (the project plan D214; --no-decals-native)")
    parser.add_argument("--no-decals-native", action="store_true",
                        help="BISECTING: --decals-native off (on by default since 2026-11-25, the project plan D214)")
    parser.add_argument("--decals-native-clip", action="store_true",
                        help="phase DCL2 (an internal note, Result 2026-11-27): the decal pass stages a quad "
                             "cut at the near plane (a blood splat's, 13 to 19 percent of a fight's quads) with the run's quads in "
                             "place of a flush and a send of its own: the same vertices in the same order. With the pass "
                             "(--decals-native); --decals-native-check compares it. On by default since 2026-11-27 "
                             "(the project plan D222; --no-decals-native-clip)")
    parser.add_argument("--no-decals-native-clip", action="store_true",
                        help="BISECTING: --decals-native-clip off (on by default since 2026-11-27, the project plan D222)")
    parser.add_argument("--decals-native-clip-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --decals-native-clip (DC_AB4 bit 18): a baseline (the "
                             "null test with --ab-interleave), it on twice, a closing null")
    parser.add_argument("--decals-native-check", action="store_true",
                        help="--decals-native, each cluster's decals of a layer drawn both ways (the game's walk, "
                             "then the pass), the TA words each sends digested and compared ('halo: decals native "
                             "check:' lines; both ways draw, so the picture is not this run's)")
    parser.add_argument("--decals-native-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --decals-native (DC_AB4 bit 13): a baseline "
                             "(the null test with --ab-interleave), it on twice, a closing null (DC_AB5's null bit 1, "
                             "read by nothing)")
    parser.add_argument("--model-lights-ref", action="store_true",
                        help="phase SW3's SW1 (an internal note; N98's candidate, tier 1, the same "
                             "TA words): a model record points at its lights, kept once in the batch's pool where the next "
                             "part's set equals it, not copied into each record (model_floor_record). OFF by default until "
                             "its console A/B")
    parser.add_argument("--model-lights-ref-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --model-lights-ref (DC_AB4 bit 16)")
    parser.add_argument("--model-lights-ref-check", action="store_true",
                        help="--model-lights-ref, each record also copying its lights, the copy compared with the "
                             "reference when the batch runs ('halo: lights ref check:' lines)")
    parser.add_argument("--corpse-ray-keep", action="store_true",
                        help="phase LM (an internal note; N151's candidate, tier 1, exact): in one "
                             "relaxation call of a corpse (biped_limp_noodle.c), a bone's ray that missed is not cast again "
                             "while its origin and segment are bit for bit the same. ON by default since 2026-12-04 (D261)")
    parser.add_argument("--no-corpse-ray-keep", action="store_true",
                        help="BISECTING: --corpse-ray-keep off (it is on by default since 2026-12-04, D261)")
    parser.add_argument("--corpse-ray-keep-check", action="store_true",
                        help="--corpse-ray-keep, every kept ray also cast and compared ('halo: corpse ray keep:' lines)")
    parser.add_argument("--corpse-ray-keep-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --corpse-ray-keep (DC_AB5 bit 3), same ELF: with "
                             "--ab-interleave a baseline (the null test), it on, a baseline, it on, a closing null (bit 31)")
    parser.add_argument("--memset-movca-check", action="store_true",
                        help="--memset-movca, every fill and copy it takes compared with the byte loops' result "
                             "('halo: movca check:' lines)")
    parser.add_argument("--memset-movca", action="store_true",
                        help="phase SW3's SW2 (N98's candidate): the game's memset and csmemcpy of 64 to 255 bytes write "
                             "whole destination lines by movca.l, not read first (dc_sh4zam.c fill_movca, copy_movca). With "
                             "--sh4zam. OFF by default until its console A/B")
    parser.add_argument("--memset-movca-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --memset-movca (DC_AB4 bit 17)")
    parser.add_argument("--bench-clock", action="store_true",
                        help="phase N134's CK (tier 1): the bench's line changes read the time by one TMU2 register read, "
                             "KOS's microseconds once a frame (dc_bench.c bench_clock_now): about -0.15 console ms at 4 "
                             "views. OFF by default until its console A/B")
    parser.add_argument("--copies-shz-small", action="store_true",
                        help="phase N134's MC (tier 1, the same bytes): csmemcpy's copies of 64 to 255 bytes by "
                             "SH4ZAM's where source and destination agree modulo 4 (dc_sh4zam.c). With --sh4zam. OFF by "
                             "default until its console A/B")
    parser.add_argument("--pvr-state-words", action="store_true",
                        help="phase N134's PS (tier 1, the same answers): dc_pvr.c's state compares by words, not "
                             "memcmp. OFF by default until its console A/B")
    parser.add_argument("--sw4-ab", action="store_true",
                        help="with --ab: N134's small wins by window: a baseline, --bench-clock (DC_AB4 bit 23), "
                             "--copies-shz-small (DC_AB2 bit 18), --pvr-state-words (DC_AB4 bit 22), a closing null")
    parser.add_argument("--sw3-ab", action="store_true",
                        help="--model-lights-ref-ab and --memset-movca-ab together: the windows are a baseline, SW1, "
                             "SW2, both, a closing null")
    parser.add_argument("--native-flares", action="store_true",
                        help="phase N45 (an internal note; tier 1, the same picture): the lens "
                             "flares' sprites drawn natively (dc_native_flare_sprite) in place of the device's "
                             "Begin/End, and their occlusion tests, which draw nothing and are answered 'all seen', "
                             "not sent (rasterizer_xbox_widgets.c, dc_xbox_native.c). On by default since 2026-11-02 "
                             "with --flare-occlusion (the user's yes), pending its console A/B; --no-native-flares "
                             "bisects")
    parser.add_argument("--no-native-flares", action="store_true",
                        help="BISECTING: --native-flares and --flare-occlusion off (on by default since 2026-11-02)")
    parser.add_argument("--native-flares-check", action="store_true",
                        help="PROBE: the sprite made natively and compared with the device's draw of it "
                             "(native-flares: DIFFERENCE); the picture is the device's")
    parser.add_argument("--flare-occlusion", action="store_true",
                        help="phase N45 step 2 (CHANGES THE PICTURE; on by default since 2026-11-02, the user's yes): lens "
                             "flares hidden behind walls, as on the Xbox: a structure ray from the eye to the flare's "
                             "occlusion point every fourth frame (rasterizer_lights.c). Needs --native-flares")
    parser.add_argument("--no-flare-occlusion", action="store_true",
                        help="BISECTING: --flare-occlusion off, the flares as they were drawn through walls")
    parser.add_argument("--native-flares-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are N45's: a baseline, the native flares, the native "
                             "flares with the occlusion fix, a baseline (dc_bench.c; DC_AB3_NATIVE_FLARES, "
                             "DC_AB3_FLARE_OCCLUSION)")
    parser.add_argument("--split-cone-cut", action="store_true",
                        help="phase N62 (changes the picture, cut tier 2; off): at 3 or 4 views the structure's additive "
                             "pieces (light cones, panels' glow) beyond --split-cone-metres of the eye are not drawn")
    parser.add_argument("--split-cone-metres", type=float, default=15.0, metavar="M",
                        help="with --split-cone-cut: the distance, in metres (default 15; a world unit is 3.048 m)")
    parser.add_argument("--split-flares-off", action="store_true",
                        help="phase N62 (changes the picture; off): at 3 or 4 views the lens flares are not drawn")
    parser.add_argument("--no-split-cone-cut", action="store_true",
                        help="BISECTING: --split-cone-cut off (on by default since 2026-11-06: the user's yes on N77's ledger, "
                             "an internal note)")
    parser.add_argument("--no-split-flares-off", action="store_true",
                        help="BISECTING: --split-flares-off off (on by default since 2026-11-06: the user, 'Flares off but "
                             "otherwise cut the rest')")
    parser.add_argument("--split-glow-walls", action="store_true",
                        help="cut 2 of an internal note (cut tier 2-4; on by default): at 3 or 4 views the "
                             "structure's glow pieces on walls (the converter's --trim-glow-hide a marks, bit 28) are not drawn; "
                             "at 1 and 2 views they are (structure_visibility.c)")
    parser.add_argument("--no-split-glow-walls", action="store_true",
                        help="BISECTING: --split-glow-walls off (the marks then draw at every view count)")
    parser.add_argument("--split-detail-off", action="store_true",
                        help="cut 3 (cut tier 1-2; OFF by default since 2026-11-10, the user: the ground's grain stays): at 3 "
                             "or 4 views no detail pass on the structure, the detail map's mean (the converter writes "
                             "it into the shader's padding, --trim-detail-mean) folded into the base pass's material "
                             "colour (dc_xbox_native.c)")
    parser.add_argument("--no-split-detail-off", action="store_true",
                        help="--split-detail-off off (the default since 2026-11-10; kept so older command lines still run)")
    parser.add_argument("--split-fp", action="store_true",
                        help="cut 5 (cut tier 4; on by default): at 3 or 4 views the first person draws its coarser mesh (15%% "
                             "at 6%%: the converter's --trim-fp-eighth) in place of the quarter-view one")
    parser.add_argument("--no-split-fp", action="store_true",
                        help="BISECTING: --split-fp off (with the converter's trim arguments without --trim-fp-eighth)")
    parser.add_argument("--cuts-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are the 3-4-view cuts' (cuts 1-5 of "
                             "an internal note): a baseline, every cut on, a baseline (dc_bench.c)")
    parser.add_argument("--split-effects-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are N62's: a baseline, the cones near only, the lens flares "
                             "not drawn, a baseline (dc_bench.c; DC_AB3_SPLIT_CONES, DC_AB3_SPLIT_FLARES)")
    parser.add_argument("--decals-lazy", action="store_true",
                        help="small-wins step 10 (K9 of an internal note): a decal layer's device state "
                             "set where its first decal is drawn, not at each begin (15 of 20 begin/end pairs a "
                             "4-view frame draw nothing; about 0.4 ms): rasterizer_xbox_decals.c")
    parser.add_argument("--no-decals-lazy", action="store_true",
                        help="BISECTING: --decals-lazy off (on by default since 2026-10-29: disc 105: K9: decals lazy -0.12 ms alone, with effects -0.30; all three together -0.31 ms at 4 views)")
    parser.add_argument("--hud-sweep-table", action="store_true",
                        help="small-wins step 10 (K7): the motion sensor ring's corners from a table of the circle's "
                             "sines and cosines, the same floats (60 sinf and 60 cosf a 4-view frame, about 0.2 ms): "
                             "dc_native_hud.c")
    parser.add_argument("--no-hud-sweep-table", action="store_true",
                        help="BISECTING: --hud-sweep-table off (on by default since 2026-10-29: disc 105: K7 sweep table +0.09 alone, HUD -0.11; all three together -0.31 ms at 4 views)")
    parser.add_argument("--hud-head-memo", action="store_true",
                        help="small-wins step 10 (K7): a unit's head position kept for the rendered frame, not "
                             "found again by its marker's name 12 times a 4-view frame (about 0.1 ms): "
                             "hud.c, hud_nav_points.c")
    parser.add_argument("--no-hud-head-memo", action="store_true",
                        help="BISECTING: --hud-head-memo off (on by default since 2026-10-29: disc 105: K7 head memo -0.09 alone, HUD -0.13; all three together -0.31 ms at 4 views)")
    parser.add_argument("--highwater", action="store_true",
                        help="DIAGNOSTIC: HIGHWATER(name, value) (dreamcast/include/dc_highwater.h) says each table's "
                             "largest use on the serial port, to size the image's arrays by what the maps need")
    parser.add_argument("--debug-text", action="store_true",
                        help="what the console's image leaves out and a debug disc may want: the game's assertions "
                             "with their expression, file and message (the lean form says the address each failed "
                             "one was at: 3,827 sites, 177 KB: cseries.h, dreamcast/src/dc_assert.c) and the "
                             "script functions' help text (27 KB: hs.c), the game's profile sections and graph tables (about 75 KB: "
                             "profile.h, interface.c)")
    parser.add_argument("--no-asserts-out", action="store_true",
                        help="BISECTING: phase N138's AX off (the project plan D232; on in every console build without "
                             "--debug-text since 2026-11-28, the user's yes): the game's assertions out, as the Xbox's "
                             "release build had them, their expressions still evaluated (cseries.h). Off, a failed "
                             "assertion stops the game at its address (dc_assert.c). Console, disc 285, the 4-view fight "
                             "with D90's profile remade for it: Carousel -2.77 ms, Beaver Creek -2.67, Blood Gulch -1.58")
    parser.add_argument("--collision-log-off", action="store_true",
                        help="small-wins step 12 (N30 row 24): the collision usage log not kept (its periods, its "
                             "per-test counters: debug text nothing shows), about 0.2 ms: collision_usage.c")
    parser.add_argument("--antenna-math", action="store_true",
                        help="small-wins step 12 (N30 row 7): an antenna's update with each spring's power made once "
                             "an update and the segment's turn taken from its vector, not an angle (10 updates a "
                             "4-view frame, about 0.8 ms): antenna.c")
    parser.add_argument("--clear-quad", action="store_true",
                        help="small-wins step 12 (N30 row 12): a depth clear's rectangle drawn as one quad in the "
                             "direct list (4 a 4-view frame, about 0.5 ms): dc_xbox_pvr.c")
    parser.add_argument("--fade-ftrv", action="store_true",
                        help="small-wins step 12 (N30 row 22): the transparent distance fade's three planes by one "
                             "matrix product (0.2 ms at Blood Gulch 4 views, 0.9 at Damnation): dc_xbox_native.c")
    parser.add_argument("--small-wins-3-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --collision-log-off, --antenna-math, --clear-quad "
                             "and --fade-ftrv: a baseline, each, all four, a baseline (dc_bench.c)")
    parser.add_argument("--teleporter-index", action="store_true",
                        help="small-wins step 17 (N37 row 7): the teleporters' source flags found from a list made once, "
                             "not by a walk of every netgame flag for each player each tick (0.3 ms at 4 views in a "
                             "game): game_engine.c; on by default since 2026-10-30 (disc 142: -0.15 ms alone, -2.33 with set-up "
                             "once; --no-teleporter-index bisects)")
    parser.add_argument("--teleporter-index-check", action="store_true",
                        help="with --teleporter-index: every find is also walked and the two compared (counts on the "
                             "serial port)")
    parser.add_argument("--small-wins-4-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --setup-once-a-frame (N35) and --teleporter-index: a baseline, "
                             "each, both, a baseline (dc_bench.c)")
    parser.add_argument("--drop-casings", action="store_true",
                        help="the shell casings (particles whose tag name holds 'casing') not made at 3 or 4 local "
                             "players: no physics, no rays, no landing sound (user, 2026-10-30; the project plan section 3; N40: "
                             "-3.6 ms at 4 views in a fight): on by default in the multiplayer disc")
    parser.add_argument("--no-drop-casings", action="store_true",
                        help="BISECTING: --drop-casings off (on by default in the multiplayer disc)")
    parser.add_argument("--drop-casings-2v", action="store_true",
                        help="with --drop-casings: no shell casing at 2 local players either (the project plan D249; user, "
                             "2026-12-01: \"Turn shell casings off if tests confirm savings\"; N154's console A/B: the "
                             "casings' landing sounds about 1 ms of a 2-view fight): on by default with --drop-casings "
                             "since 2026-12-01")
    parser.add_argument("--no-drop-casings-2v", action="store_true",
                        help="BISECTING: --drop-casings-2v off (the casings made at 1 and 2 local players, as before)")
    parser.add_argument("--lights-skip", action="store_true",
                        help="small-wins step 18 (N43 find E): the dynamic lights' passes on the structure (which send "
                             "nothing here: D10) not made at all: structure_render.c; on by default since 2026-11-02")
    parser.add_argument("--no-lights-skip", action="store_true",
                        help="BISECTING: --lights-skip off (on by default since 2026-11-02: disc 163, the Carousel "
                             "fight, structure -9.0 ms)")
    parser.add_argument("--sprite-cull", action="store_true",
                        help="phase N62: a sprite (particles, particle systems, contrails) whose quad is wholly off "
                             "the view not put in its group (render_sprite.c); a group left empty is not drawn; the "
                             "same picture; on by default since 2026-11-02 (disc 184; --no-sprite-cull)")
    parser.add_argument("--sprite-cull-ab", action="store_true",
                        help="with an A/B table that names it: --sprite-cull switched by DC_AB2 bit 23 (dc_bench.h)")
    parser.add_argument("--lights-skip-begin", action="store_true",
                        help="PROBE with --lights-skip: the light's begin and end still called (its state)")
    parser.add_argument("--lights-skip-check", action="store_true",
                        help="the dynamic lights' passes made in full, and the TA bytes each gives counted: a pass that "
                             "sends something is not skippable (counts on the serial port)")
    parser.add_argument("--ta-send-lines", action="store_true",
                        help="phase CLB (D221): the TA lists' sends written back line by line and given to the DMA "
                             "uncached, so KOS never writes the whole operand cache back through its address array "
                             "(its stray 8-byte writes on the console); on by default since 2026-11-27")
    parser.add_argument("--no-ta-send-lines", action="store_true",
                        help="BISECTING: --ta-send-lines off (KOS's whole-cache writeback for sends of 64 KB or more)")
    parser.add_argument("--ta-send-no-wback", action="store_true",
                        help="phase BKL (an internal note; CLB's L, AUD C1; OFF until a console A/B confirms it): "
                             "send_add's ocbwb loop over every buffered list line left out (the cached bytes of the buffer "
                             "are written back where they are made, made_cached; the rest went through the store queues). "
                             "Needs --ta-send-lines. Exact if no path leaves a dirty line: --ta-send-no-wback-check")
    parser.add_argument("--ta-send-no-wback-check", action="store_true",
                        help="phase BKL: --ta-send-lines, and each send's lines read through the uncached alias before and after "
                             "their write back: a word that changes had a dirty line ('halo: ta-send wback check: DIRTY'); "
                             "counts on the console, none in Flycast (no cache is modelled there)")
    parser.add_argument("--surface-decode-lazy", action="store_true",
                        help="phase BKL (NFR-1's surface list decode; OFF until a console A/B confirms it): the view's sweep made "
                             "from the visibility bits (a material's visible surfaces counted in its range) and the list "
                             "render.environment_surface_indices made only where a reader asks (structure_render.c); needs "
                             "--structure-sweeps; exact")
    parser.add_argument("--surface-decode-lazy-check", action="store_true",
                        help="phase BKL: --surface-decode-lazy, the list made at once and each view's sweep made both ways and "
                             "compared ('surface-decode-lazy: ... differ', a line every 512 views)")
    parser.add_argument("--no-surface-decode-lazy", action="store_true",
                        help="BISECTING: --surface-decode-lazy off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; NFR-1's surface list decode, lazy)")
    parser.add_argument("--no-ta-send-no-wback", action="store_true",
                        help="BISECTING: --ta-send-no-wback off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; CLB's L / AUD C1, send_add's write back left out)")
    parser.add_argument("--no-memset-movca", action="store_true",
                        help="BISECTING: --memset-movca off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; SW2's movca fills and copies)")
    parser.add_argument("--no-fade-inline", action="store_true",
                        help="BISECTING: --fade-inline off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; SW1's FI)")
    parser.add_argument("--no-feature-reject", action="store_true",
                        help="BISECTING: --feature-reject off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; SW1's FT)")
    parser.add_argument("--no-fog-lean", action="store_true",
                        help="BISECTING: --fog-lean off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; SW1's FL)")
    parser.add_argument("--no-fov-tan-memo", action="store_true",
                        help="BISECTING: --fov-tan-memo off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; SW1's FOV tanf)")
    parser.add_argument("--no-light-lists-direct", action="store_true",
                        help="BISECTING: --light-lists-direct off (on by default since 2026-12-08: phase BKL, the project plan D280-D282; SW1's LK)")
    parser.add_argument("--pacing-hold", action="store_true",
                        help="phase N132B (an internal note, an internal note "
                             "sections 4, 6 and 7): at 1 view the display holds 30 (a finished render flips no sooner than two "
                             "blanks after the last flip: KOS's pvr_vblank_handler wrapped) and the game's throttle waits for "
                             "no vertical blank before present (main.c); the game's time step is unchanged. On by default "
                             "since 2026-11-27 (the project plan D223; --no-pacing-hold)")
    parser.add_argument("--no-pacing-hold", action="store_true",
                        help="BISECTING: --pacing-hold off (on by default since 2026-11-27, the project plan D223)")
    parser.add_argument("--lists-buffered", action="store_true",
                        help="phase N132B (an internal note section 7, AB): at 1 view every list is kept in "
                             "the buffer, the translucent list's draws too (its store queue writes go to the buffer, the DMA "
                             "sends it), the scene's TA wait is at its end, and two buffers take the scenes in turn: the CPU "
                             "draws a frame while the last waits for the TA. On by default since 2026-11-28 (the project plan D227; "
                             "--no-lists-buffered)")
    parser.add_argument("--no-lists-buffered", action="store_true",
                        help="BISECTING: --lists-buffered off (on by default since 2026-11-28, the project plan D227)")
    parser.add_argument("--impact-smoke-half", action="store_true",
                        help="phase N135's IS (an internal note; the user, 2026-11-27): at 3 and 4 views "
                             "every other particle of the impact smoke (effects\\particles\\air\\smoke impact, by its "
                             "index) is not drawn; 1 and 2 views unchanged; rendering only (its update and life as "
                             "before). Cut tier 2. On by default since 2026-11-27 (the project plan D226; --no-impact-smoke-half)")
    parser.add_argument("--no-impact-smoke-half", action="store_true",
                        help="BISECTING: --impact-smoke-half off (on by default since 2026-11-27, the project plan D226)")
    parser.add_argument("--particle-thin", action="store_true",
                        help="phase CB, N164's CB-E (the user, 2026-12-06 'Yes on particles'): at 3 "
                             "and 4 views every other particle (by its index, which a particle keeps for its life; no random stream) is not drawn "
                             "and the kept ones are drawn at 1.41x their radius, the area the pair covered. Rendering only (update and life as "
                             "before); 1 and 2 views unchanged. Cut tier 2. On by default since 2026-12-07 (the project plan D276; --no-particle-thin). "
                             "Console: Blood Gulch 4v fight -0.27, Carousel -0.43")
    parser.add_argument("--no-particle-thin", action="store_true",
                        help="BISECTING: --particle-thin off (on by default since 2026-12-07, the project plan D276)")
    parser.add_argument("--body-least-lod", action="store_true",
                        help="phase BL0, N166's BL0 (the user, 2026-12-07): at 3 and 4 views a "
                             "settled body (a dead biped whose limp-body relaxation is done) is drawn at its least level of detail. Rendering "
                             "only; 1 and 2 views unchanged. Cut tier 2-4. On by default since 2026-12-07 (the project plan D277; --no-body-least-lod). "
                             "Console: Blood Gulch 4v fight -0.59, Carousel -0.17")
    parser.add_argument("--no-body-least-lod", action="store_true",
                        help="BISECTING: --body-least-lod off (on by default since 2026-12-07, the project plan D277)")
    parser.add_argument("--glass-flat", action="store_true",
                        help="phase GT's A1 (an internal note; the user, 2026-12-10): at 3 and 4 views a structure glass "
                             "pane drawn as one flat translucent colour, its shader's tint, reflection and diffuse means (noted by its first "
                             "pane's long way), shaded by the eye's angle and faded by distance, by a short path (dc_native_glass_flat_draw); "
                             "1 and 2 views unchanged. Cut tier 2-3. On by default since 2026-12-12 (the project plan D285; --no-glass-flat)")
    parser.add_argument("--no-glass-flat", action="store_true",
                        help="BISECTING: --glass-flat off (on by default since 2026-12-12, the project plan D285)")
    parser.add_argument("--glass-off", action="store_true",
                        help="phase GT's A2: at 3 and 4 views structure glass not drawn (cut tier 4; pictures and readings only, never on)")
    parser.add_argument("--glass-cut-maps", action="store_true",
                        help="phase GT (the project plan D287; the user, 2026-12-12: \"Cut the glass on carousel\"): with --glass-flat, a map "
                             "whose converter marked it (the MATL effects record's flags; convert_cache.py RECIPE_MAP_ARGS, Carousel's "
                             "--glass-cut-many-views) has its structure glass not drawn at 3-4 views in place of the tint; a map "
                             "without the mark (disc 288's) keeps the tint. On by default with --glass-flat since 2026-12-12")
    parser.add_argument("--no-glass-cut-maps", action="store_true",
                        help="BISECTING: --glass-cut-maps off (every map A1's tint; on by default since 2026-12-12, the project plan D287)")
    parser.add_argument("--glass-flat-2v", action="store_true",
                        help="phase GT-2V (an internal note; the user, 2026-12-16: \"Both glass maps\"): "
                             "--glass-flat's tint at 2 views too (the cut, --glass-off and D287's map cut, stays at 3-4 views). On by "
                             "default with --glass-flat since 2026-12-16 (the project plan D285)")
    parser.add_argument("--no-glass-flat-2v", action="store_true",
                        help="BISECTING: --glass-flat-2v off (the tint at 3-4 views only; on by default since 2026-12-16, the project plan D285)")
    parser.add_argument("--gt-gallery", action="store_true",
                        help="phase GT's pictures (with --fight-freeze): the frozen fight shown with each rule in turn "
                             "(dc_game_test.c), a gallery state each")
    parser.add_argument("--glass-flat-print", action="store_true",
                        help="phase GT's A1: print the flat draw's counts and the noted colours every 1024 panes (Flycast)")
    parser.add_argument("--own-body-least", action="store_true",
                        help="phase GT's B (N172's OWN; the user, 2026-12-10): at 3 and 4 views the view's own dead body (the death "
                             "camera's) at its least level (R2's own-body rule reversed there; 1 and 2 views keep it). Cut tier 4. On by "
                             "default since 2026-12-12 (the project plan D286; --no-own-body-least)")
    parser.add_argument("--no-own-body-least", action="store_true",
                        help="BISECTING: --own-body-least off (on by default since 2026-12-12, the project plan D286)")
    parser.add_argument("--particle-quarter", action="store_true",
                        help="phase GT's C (N172's PT4; the user, 2026-12-10): at 3 and 4 views a particle not of a weapon's effect "
                             "(smoke, dust, sparks, tracers) drawn 1 in 4 at twice its radius; a weapon's (its muzzle flash) at D276's "
                             "1 in 2. Needs --particle-thin (D276). Cut tier 2. OFF until the user's word")
    parser.add_argument("--no-particle-quarter", action="store_true",
                        help="BISECTING: --particle-quarter off")
    parser.add_argument("--flip-buffer", action="store_true",
                        help="phase FB (an internal note; N185's AD): AB (D227) at 2-4 views for a view whose TA is "
                             "still busy as it begins, so the CPU draws it while the last view waits for the flip. Tier 1. ON by "
                             "default since 2026-12-13 (the project plan D-next (FB)); --no-flip-buffer bisects")
    parser.add_argument("--no-flip-buffer", action="store_true",
                        help="BISECTING: --flip-buffer off (on by default since 2026-12-13)")
    parser.add_argument("--composite-due", action="store_true",
                        help="phase FB's CD (N185): a transparent composite (D48, the teleporter shield) made only when due at 2-4 "
                             "views, the refresh 1 view has, not whenever the PVR is idle. Tier 1. ON by default since 2026-12-13 "
                             "(the project plan D-next (FB)); --no-composite-due bisects")
    parser.add_argument("--no-composite-due", action="store_true",
                        help="BISECTING: --composite-due off (on by default since 2026-12-13)")
    parser.add_argument("--model-group-lean", action="store_true",
                        help="phase TPX's LMG (N191; tier 1; ON by default since 2026-12-14, the project plan D-next (LMG); --no-model-group-lean bisects): a model's transparent group "
                             "with a kept set-up drawn by one native call (dc_native_glass_replay_found): its shader's facts "
                             "(eligibility, the key's sources, the material entry) found once a shader, the fused body's pass "
                             "words kept a sub-draw a frame. The same TA words")
    parser.add_argument("--no-model-group-lean", action="store_true",
                        help="BISECTING: --model-group-lean off (on by default since 2026-12-14, the project plan D-next (LMG))")
    parser.add_argument("--model-group-lean-check", action="store_true",
                        help="phase TPX: --model-group-lean, and each group's key made both ways and compared (printed)")
    parser.add_argument("--no-long-way-short", action="store_true",
                        help="BISECTING: --long-way-short off (on by default since 2026-12-14, the project plan D-next (LW))")
    parser.add_argument("--long-way-short", action="store_true",
                        help="phase TPX's LW (N191; tier 1; ON by default since 2026-12-14, the project plan D-next (LW); --no-long-way-short bisects): a composite's draw keep (the teleporter "
                             "shield's and cone's) carried into a later frame where the composite's take gives the same slot, "
                             "shader and texture (dc_xbox_native.c glass_slot_current)")
    parser.add_argument("--model-glass-replay", action="store_true",
                        help="phase TPX's MGX (N191): NOT BUILT (the task's Deferred: the keep is not exact across frames); no effect")
    parser.add_argument("--object-setup-kept", action="store_true",
                        help="phase KS's KS (N192; off: the console read +0.06..+0.21 at the 4v fights, a loss): an object's view-independent set-up (its lights, each part's texture, self-illumination, lights and uv) kept across the views of a frame (dc_xbox_native.c); the same TA words. Tier 1")
    parser.add_argument("--no-object-setup-kept", action="store_true",
                        help="BISECTING: --object-setup-kept off")
    parser.add_argument("--object-setup-kept-check", action="store_true",
                        help="phase KS: --object-setup-kept, and the kept value made again and compared (printed)")
    parser.add_argument("--item-runs", action="store_true",
                        help="phase KS's DI (N192; ON by default since 2026-12-15, the project plan D-next (DI); --no-item-runs bisects): loose items of one definition in a view drawn as a run (dc_xbox_native.c's lean path); the same TA words. Tier 1")
    parser.add_argument("--no-item-runs", action="store_true",
                        help="BISECTING: --item-runs off")
    parser.add_argument("--item-runs-check", action="store_true",
                        help="phase KS: --item-runs, and the kept value made again and compared (printed)")
    parser.add_argument("--lit-colours-kept", action="store_true",
                        help="phase KS's LC (N192): NOT BUILT (the task's Result: the lit memo, D66, already keeps a record's lit colours "
                             "across a frame's views by their inputs; the rest counts about 0.01 ms); no effect")
    parser.add_argument("--no-lit-colours-kept", action="store_true",
                        help="BISECTING: --lit-colours-kept off")
    parser.add_argument("--lit-colours-kept-check", action="store_true",
                        help="phase KS: --lit-colours-kept, and the kept value made again and compared (printed)")
    parser.add_argument("--node-matrices-kept", action="store_true",
                        help="phase KS's RO2+ (N205; ON by default since 2026-12-15, the project plan D-next (RO2+); --no-node-matrices-kept bisects): a model's relative node matrices kept by object, model and frame (models.c); the same bits. Tier 1")
    parser.add_argument("--no-node-matrices-kept", action="store_true",
                        help="BISECTING: --node-matrices-kept off")
    parser.add_argument("--node-matrices-kept-check", action="store_true",
                        help="phase KS: --node-matrices-kept, and the kept value made again and compared (printed)")
    parser.add_argument("--ks-ab", type=int, default=0, metavar="BITS",
                        help="phase KS: by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES) the switches of BITS "
                             "(1 KS, 2 DI, 4 LC, 8 RO2+), each alone")
    parser.add_argument("--ks-ab-nulls", action="store_true",
                        help="phase KS: --ks-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--fp-one-shade", action="store_true",
                        help="small-wins FC (N144's probe HALO_DC_PROBE_N144_FC as a switch; N220): a first-person block whose vertices "
                             "all hold one shade byte drawn with that byte's colour as the pass's constant, its meshlets' colours not "
                             "made (dc_xbox_native.c); the same TA words. Tier 1. ON BY DEFAULT since 2026-12-17 where --static-merge is (the project plan "
                             "D-next (FC): console, disc 290, paired with nulls, frame -0.26..-0.56 a scene at 4v); "
                             "--no-fp-one-shade bisects")
    parser.add_argument("--no-fp-one-shade", action="store_true", help="BISECTING: --fp-one-shade off")
    parser.add_argument("--fp-one-shade-check", action="store_true",
                        help="small-wins FC: --fp-one-shade, and every skipped meshlet's colours made and compared with the constant (printed)")
    parser.add_argument("--native-multiply-unrolled", action="store_true",
                        help="small-wins RX-E (N220): dc_native_matrix_multiply (the native 4x4 to-screen product) by an SH-4 kernel in "
                             "GCC's own order (dc_native_multiply_sh4.S); the same bits. Tier 1. Off until its console A/B")
    parser.add_argument("--native-multiply-unrolled-check", action="store_true",
                        help="small-wins RX-E: every call made by both and compared (printed)")
    parser.add_argument("--render-multiply-ftrv", action="store_true",
                        help="small-wins RX-F (N220; N100's X1): the render side's 4x3 products (the first person's pose, "
                             "render_model's and render_model_lean_effect's relative node matrices; never the tick's) by ftrv where "
                             "a's scale is 1 (matrix_math.c's matrix4x3_multiply_render): not the C's bits. Off until its "
                             "image_diff and console A/B")
    parser.add_argument("--render-multiply-ftrv-check", action="store_true",
                        help="small-wins RX-F: --render-multiply-ftrv, the C's product made too and the largest difference printed")
    parser.add_argument("--rx-ab", type=int, default=0, metavar="BITS",
                        help="small-wins rows 18-20: by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES) the switches of "
                             "BITS (1 FC, 2 RX-E, 4 RX-F), each alone")
    parser.add_argument("--rx-ab-nulls", action="store_true",
                        help="small-wins rows 18-20: --rx-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--tpx-ab", type=int, default=0, metavar="BITS",
                        help="phase TPX: by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES) the switches of BITS "
                             "(1 LMG, 2 LW, 4 MGX)")
    parser.add_argument("--tpx-ab-nulls", action="store_true",
                        help="phase TPX: --tpx-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--pose-native", action="store_true",
                        help="phase PN (N193; tier 1; ON by default since 2026-12-14, the project plan D-next (PN); --no-pose-native bisects): the first person's node matrices "
                             "in one loop over the graph's order, kept a graph (model_animations.c); the same bits")
    parser.add_argument("--no-pose-native", action="store_true",
                        help="BISECTING: --pose-native off (on by default since 2026-12-14, the project plan D-next (PN))")
    parser.add_argument("--pose-native-check", action="store_true",
                        help="phase PN: --pose-native, and each view's node matrices made both ways and compared (printed)")
    parser.add_argument("--pn-ab", action="store_true",
                        help="phase PN: PN (or --pn-ab-bits') by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--pn-ab-bits", type=int, default=1, metavar="BITS",
                        help="phase PN: the switches --pn-ab sets by window (1 PN, 2 LF-1); the build's others on in every window")
    parser.add_argument("--no-lights-frame-once", action="store_true",
                        help="BISECTING: --lights-frame-once off (on by default since 2026-12-14, the project plan D-next (LF-1))")
    parser.add_argument("--lights-frame-once", action="store_true",
                        help="phase PN's LF-1 (tier 1; ON by default since 2026-12-14, the project plan D-next (LF-1); --no-lights-frame-once bisects): the frame's lights loop (recover, the "
                             "shield glows, the lights' transitions) in a frame's first view; a later view resets only the "
                             "lights the view before it set (object_lights.c)")
    parser.add_argument("--lights-frame-once-check", action="store_true",
                        help="phase PN: --lights-frame-once's check: a later view's lights and their cluster lists after its reset, "
                             "digested, against the whole loop's (printed)")
    parser.add_argument("--pn-ab-nulls", action="store_true",
                        help="phase PN: --pn-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--hud-text-quads-strip", action="store_true",
                        help="phase SW7's TQ (N196's probe code; tier 1, 0 HUD pixels differ; ON by default since 2026-12-14, the project plan D-next (TQ); --no-hud-text-quads-strip bisects): the HUD's kept "
                             "text rectangles sent as quads (four corners, a strip), not as two triangles each (dc_xbox_native.c; "
                             "console HUD -0.09 BG 4v fight, -0.03 Carousel, -0.07 BG 2v)")
    parser.add_argument("--no-hud-text-quads-strip", action="store_true",
                        help="BISECTING: --hud-text-quads-strip off (on by default since 2026-12-14: HUD -0.10 BG 4v fight, -0.07 BG 2v fight, -0.04 Carousel 4v fight on the console; the project plan D-next (TQ))")
    parser.add_argument("--psr", action="store_true",
                        help="phase SW7's PSR (N197's probe code, an internal note; ON by default since 2026-12-14, the project plan D-next (PSR); --no-psr bisects): a rotational "
                             "sprite's sine and cosine without the library's: the face's by j/r and i/r, the edge's by fsca (the angle to "
                             "1/65536 of a turn, under 1e-4 radian; render_sprite.c). Console, N197: Carousel 4v fight -0.28, BG 4v fight -0.13")
    parser.add_argument("--no-psr", action="store_true", help="BISECTING: --psr off (on by default since 2026-12-14: Carousel 4v fight -0.48 on the console)")
    parser.add_argument("--psr-check", action="store_true",
                        help="PROBE with --psr: the largest differences from the library's sine and cosine, printed every 4096 sprites ('psr check:')")
    parser.add_argument("--sw7-ab", action="store_true",
                        help="phase SW7: the audit's builds (--sw7-ab-bits) by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--sw7-ab-bits", type=int, default=1, metavar="BITS",
                        help="phase SW7: the switches --sw7-ab sets by window (1 TQ, 2 P1, 4 PSR); the build's others on in every window")
    parser.add_argument("--sw7-ab-nulls", action="store_true",
                        help="phase SW7: --sw7-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--occlusion-early-cache", action="store_true",
                        help="phase EC (N194; tier 1, D273's argument: it only answers seen; ON by default since 2026-12-14, the project plan D-next (EC)): "
                             "the occlusion filter gives a seen verdict's cache before the test's set-up, for an object of no "
                             "children whose last test in the view found it seen, its slot still holding it (render_objects.c)")
    parser.add_argument("--no-occlusion-early-cache", action="store_true",
                        help="BISECTING: --occlusion-early-cache off, and EK with it (on by default since 2026-12-14, the project plan D-next (EC))")
    parser.add_argument("--no-occlusion-early-children", action="store_true",
                        help="BISECTING: --occlusion-early-children off (on by default since 2026-12-14, the project plan D-next (EC))")
    parser.add_argument("--occlusion-early-cache-check", action="store_true",
                        help="phase EC: the early verdict decided, the whole test made, and where they disagree counted (printed)")
    parser.add_argument("--occlusion-early-children", action="store_true",
                        help="phase EC's EK (tier 1, D273's argument; ON by default since 2026-12-14): --occlusion-early-cache "
                             "for an object with children too (a player and its weapon; their merged sphere's slot)")
    parser.add_argument("--ec-ab", action="store_true",
                        help="phase EC: EC (or --ec-ab-bits') by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--ec-ab-bits", type=int, default=1, metavar="BITS",
                        help="phase EC: the switches --ec-ab sets by window (1 EC, 2 EK; 3 both); the build's others on in every window")
    parser.add_argument("--ec-ab-nulls", action="store_true",
                        help="phase EC: --ec-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--fixtures-touch", action="store_true",
                        help="phase FT (N199's; tier 1, exact): an inert light fixture asleep on its touch mark (W's, D102) "
                             "and its header's flags and cluster, not the digest of its block (device_light_fixtures.c). On by "
                             "default since 2026-12-14 (the project plan D-next (FT): Damnation 4v fight frame -0.30, tick -0.48; "
                             "Carousel tick -0.32; --no-fixtures-touch bisects)")
    parser.add_argument("--no-fixtures-touch", action="store_true",
                        help="BISECTING: --fixtures-touch off")
    parser.add_argument("--fixtures-touch-check", action="store_true",
                        help="with --fixtures-touch: every mark-proven sleep digested anyway and compared (serial: "
                             "'fixtures-touch-check: N mark-proven sleeps digested, M differ', M must be 0)")
    parser.add_argument("--item-spawn-once", action="store_true",
                        help="phase IS (N199's; tier 1, exact): the netgame equipment's game-type match and periods made "
                             "once a game, each tick only the game time against the distinct periods (game_engine.c's "
                             "game_engine_update_item_spawn): the same spawns, the same random calls. On by default since "
                             "2026-12-14 (the project plan D-next (IS): tick -0.11..-0.19 at BG and Damnation; --no-item-spawn-once "
                             "bisects)")
    parser.add_argument("--no-item-spawn-once", action="store_true",
                        help="BISECTING: --item-spawn-once off")
    parser.add_argument("--item-spawn-once-check", action="store_true",
                        help="with --item-spawn-once: each tick the walk's list and periods compared with the one made "
                             "once (serial: 'item-spawn-once-check: N ticks compared, M differ', M must be 0)")
    parser.add_argument("--ftis-ab", action="store_true",
                        help="phases FT and IS: --fixtures-touch and --item-spawn-once by A/B window in one ELF (dc_bench.c's "
                             "table; with --ab FRAMES)")
    parser.add_argument("--ftis-ab-nulls", action="store_true",
                        help="phases FT and IS: --ftis-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--fb-ab", action="store_true",
                        help="phase FB: FB, and FB with CD, by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--fb-ab-nulls", action="store_true",
                        help="phase FB: --fb-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--dead-view-freeze", action="store_true",
                        help="phase DV, DV-F (N175; cut tier 4; OFF until the user's word): a dead local player's view, waiting to respawn, "
                             "drawn two more frames with its camera held (both frame buffers alike), then frozen: its world not drawn "
                             "until the respawn, only its HUD messages' band (the respawn count) drawn live over a plain box (the "
                             "port's per-view tiles keep the rest of the quadrant as it was). Every view count. Rendering only")
    parser.add_argument("--dead-view-lean", action="store_true",
                        help="phase DV, DV-L (N175; cut tier 2-3, the equivalent before DV-F; OFF until the user's word): a dead "
                             "local player's view drawn without effects, structure transparents, particles, decals, lens flares and "
                             "detail objects, its objects at their least level. Every view count. Rendering only")
    parser.add_argument("--dead-view-black", action="store_true",
                        help="phase DV, DV-B (the user, 2026-12-12: fade to black on a death, full dark when the body settles, the "
                             "stock text still over the black; cut tier 4; ON by default since 2026-12-13, --no-dead-view-black "
                             "is the way back): a dead local player's view "
                             "fades to black over 30 ticks from the death, then no world, objects or effects are drawn for it until "
                             "the respawn: only its HUD's message block (the count, the kill line), live over black. Every view "
                             "count. Rendering only")
    parser.add_argument("--no-dead-view-black", action="store_true",
                        help="phase DV, DV-B: turn the default off (the way back; bisecting)")
    parser.add_argument("--dead-view-black-ticks", type=int, default=30, metavar="N",
                        help="phase DV, DV-B: the fade's length in game ticks (30 a second; default 30, one second: the user, "
                             "2026-12-13)")
    parser.add_argument("--dvb-ab", action="store_true",
                        help="phase DV: DV-B by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--dvb-ab-nulls", action="store_true",
                        help="phase DV: --dvb-ab's layout with every window a null")
    parser.add_argument("--dv-ab", action="store_true",
                        help="phase DV: DV-F and DV-L by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--dv-ab-nulls", action="store_true",
                        help="phase DV: --dv-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--flare-native", action="store_true",
                        help="phase FN (an internal note; N178's design): a unit's shield flare drawn by the native "
                             "model path as a pass of its own (SF's tile, the eye's angle by two lights), not through the transparent "
                             "geometry's groups. Cut tier 1 (the same look within the tile). ON by default since 2026-12-13 (the project plan "
                             "D-next (FN)); --no-flare-native bisects")
    parser.add_argument("--no-flare-native", action="store_true",
                        help="BISECTING: --flare-native off (on by default since 2026-12-13)")
    parser.add_argument("--fn-ab", action="store_true",
                        help="phase FN: the native flare, and it with FLH off, by A/B window in one ELF (dc_bench.c's table; with --ab "
                             "FRAMES)")
    parser.add_argument("--fn-ab-nulls", action="store_true",
                        help="phase FN: --fn-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--gt-ab", action="store_true",
                        help="phase GT: A1, A2, B and C by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--gt-ab-nulls", action="store_true",
                        help="phase GT: --gt-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--model-lights-out", action="store_true",
                        help="phase ML, N168's ML and N164's CB-B (the user, 2026-12-07 \"yes on ML for 4 views\"; cut tier 2; OFF until a console "
                             "A/B confirms it): at 4 views no point light (a muzzle flash, an impact) is given to an object's lighting, so no "
                             "model takes one; the first person's weapon keeps its lights; effects and particles are lit as before. Rendering "
                             "only; 1-3 views unchanged. N168's count -0.45 console at the 4-view fights")
    parser.add_argument("--no-model-lights-out", action="store_true",
                        help="BISECTING: --model-lights-out off (once it is on by default)")
    parser.add_argument("--small-wins-5-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --lights-skip: a baseline, it on, a baseline "
                             "(dc_bench.c)")
    parser.add_argument("--spin-us", type=int, default=0, metavar="US",
                        help="PROBE: every frame waits this many microseconds more (two builds given the same frame "
                             "time, to compare what a time-dependent scene draws)")
    parser.add_argument("--no-pvr-pass-lean", action="store_true",
                        help="BISECTING: --pvr-pass-lean off (on by default since 2026-11-01: disc 128, Blood Gulch "
                             "4 views -1.87 / -1.74 ms, baselines within 0.12)")
    parser.add_argument("--no-collision-log-off", action="store_true",
                        help="BISECTING: --collision-log-off off (on by default since 2026-11-01: disc 123 -0.40 ms "
                             "Blood Gulch, disc 124 -0.55 Damnation)")
    parser.add_argument("--no-antenna-math", action="store_true",
                        help="BISECTING: --antenna-math off (on by default since 2026-11-01: disc 123 -0.62 Blood "
                             "Gulch, disc 124 +0.25 Damnation: a net gain)")
    parser.add_argument("--no-crosshair-stagger", action="store_true",
                        help="BISECTING: --crosshair-stagger off (on by default since 2026-11-01: disc 151, CTF 4 "
                             "views, the HUD line -1.05 ms)")
    parser.add_argument("--no-nav-stagger", action="store_true",
                        help="BISECTING: --nav-stagger off (on by default since 2026-11-01: disc 151, the HUD line "
                             "-0.43 ms)")
    parser.add_argument("--no-fk-two-in-flight", action="store_true",
                        help="BISECTING: --fk-two-in-flight off (on by default since 2026-11-01: discs 156 and 157, "
                             "Blood Gulch -3.76 / -3.88 ms, Boarding Action -4.85)")
    parser.add_argument("--no-fog-kernel-pipelined", action="store_true",
                        help="BISECTING: --fog-kernel-pipelined off (on by default since 2026-11-01: disc 158, "
                             "Damnation -2.90 / -2.93 ms)")
    parser.add_argument("--no-glyph-cache", action="store_true",
                        help="BISECTING: --glyph-cache off (on by default since 2026-11-10: N87, the 4-view fight's "
                             "HUD -0.48 on the console over dcload; the project plan D82)")
    parser.add_argument("--glyph-cache", action="store_true",
                        help="small-wins step 19 (N52 find 1): the text's character cache texture not checksummed whole "
                             "every frame (its writes counted) and, when a character is added, converted and uploaded "
                             "by the rows written, not whole: dc_xbox_pvr.c, rasterizer_text.c. On by default (the project plan "
                             "D82)")
    parser.add_argument("--glyph-cache-check", action="store_true",
                        help="with --glyph-cache: the texels checksummed anyway and compared when nothing was written, "
                             "and the rows converted compared with a whole conversion (counts on the serial port)")
    parser.add_argument("--crosshair-stagger", action="store_true",
                        help="small-wins step 19 (N52 find 2; the user's yes, 2026-10-30, the project plan section 3, cut tier 2): "
                             "the player under the crosshair found every other frame a view (CTF 4 views: -1.4 ms by "
                             "the model): game_engine.c; off until its console A/B")
    parser.add_argument("--nav-stagger", action="store_true",
                        help="small-wins step 19 (N52 find 3; the user's yes, tier 2): a nav point's line of sight "
                             "tested every other frame (CTF 4 views: -0.25 ms by the model): hud_nav_points.c; off "
                             "until its console A/B")
    parser.add_argument("--small-wins-6-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --glyph-cache: a baseline, it on, a baseline "
                             "(dc_bench.c)")
    parser.add_argument("--occlusion-batch", action="store_true",
                        help="small-wins step 20 (N57 G1a, G1b; tier 1): a sample of the occlusion test whose kept "
                             "blocker fails tries the object's other known blockers and the surfaces sharing an edge "
                             "with them before casting a ray, and the bsp and a blocker's compact copy are looked up "
                             "once for an object's samples; the verdict is the ray's. On by default since 2026-11-02 (discs 177, 178; --no-occlusion-batch)")
    parser.add_argument("--occlusion-batch-check", action="store_true",
                        help="with --occlusion-batch: a ray cast behind every shortcut, a difference printed")
    parser.add_argument("--occlusion-cone", action="store_true",
                        help="phase N159 (N157's CT; tier 1, exact): an object found hidden whose kept blockers are one "
                             "surface, whose polygon hides the object's sphere's cone from the eye, is hidden again "
                             "without trying its samples (render_objects.c, collision_bsp_blocker_hides_sphere)")
    parser.add_argument("--occlusion-cone-check", action="store_true",
                        help="with --occlusion-cone: the samples tried anyway, a claim they disprove counted "
                             "('occlusion cone:' lines every 200 frames)")
    parser.add_argument("--material-slot", action="store_true",
                        help="small-wins step 20 (N53 S1; tier 1, exact): environment_drawn and environment_drawn_note "
                             "find a material's entry by a table of the materials' addresses, not a modulo search "
                             "(4,620 software divides a frame at Boarding Action). On by default since 2026-11-02 (disc 178; --no-material-slot)")
    parser.add_argument("--digest-prefetch", action="store_true",
                        help="small-wins step 20 (N58 A; tier 1, a cache kind, the same digest): the resting digest "
                             "asks for the block's lines two ahead of the words digested (dc_resting.h). On by default since "
                             "2026-11-02 (discs 177, 178; --no-digest-prefetch)")
    parser.add_argument("--lights-once", action="store_true",
                        help="small-wins step 21 (N57 G2; tier 1, the same numbers): a light's colour and bounding "
                             "sphere made once a frame, not once a view (object_lights.c). On by default since 2026-11-02 (disc 186; --no-lights-once)")
    parser.add_argument("--sphere-memo", action="store_true",
                        help="small-wins step 21 (N58 C; tier 1, exact by construction): collision_bsp_test_sphere's "
                             "answers kept by the bsp, the breakable flags, the centre and the radius "
                             "(collision_bsp.c). On by default since 2026-11-02 (disc 186; --no-sphere-memo)")
    parser.add_argument("--marker-memo", action="store_true",
                        help="small-wins step 21 (N58 E; tier 1, exact): model_find_marker's answer kept by the model "
                             "and the name (models.c). On by default since 2026-11-02 (disc 186; --no-marker-memo)")
    parser.add_argument("--marker-memo-check", action="store_true",
                        help="PROBE with --marker-memo: each reuse also searches and compares (marker-memo: DIFFERENCE)")
    parser.add_argument("--sphere-memo-check", action="store_true",
                        help="PROBE with --sphere-memo: each reuse also runs the test and compares (sphere-memo: DIFFERENCE)")
    parser.add_argument("--lights-once-check", action="store_true",
                        help="PROBE with --lights-once: each view's reused colour and sphere made again and compared; "
                             "a difference is printed (lights-once: DIFFERENCE)")
    parser.add_argument("--sound-cache-dma", action="store_true",
                        help="phase N50 F (tier 1): the sound cache's loads (the cache file's reads into sound RAM) by "
                             "the G2 DMA in 16 KB pieces, not the store queues, which hold the G2 bus with interrupts "
                             "off (dc_aica_sound.c, dc_aica_sound_cache_write). On by default since 2026-11-27 (the project plan "
                             "D224: N133's console A/B; --no-sound-cache-dma)")
    parser.add_argument("--no-sound-cache-dma", action="store_true",
                        help="BISECTING: --sound-cache-dma off (on by default since 2026-11-27: the 4-view fight's "
                             "console A/B -1.0 to -1.8 ms; the project plan D224)")
    parser.add_argument("--sound-cache-kb", type=int, default=0, metavar="KB",
                        help="phase SR: the sound cache's size in KB (a multiple of 4). The rings take the sound RAM it "
                             "leaves, 16 KB a channel: 1216 leaves 40 channels (the 4-view fights' peak 38). 1216 by "
                             "default since 2026-11-27 (the project plan D225; --no-sound-cache-grow: 1024, 52 channels)")
    parser.add_argument("--no-sound-cache-grow", action="store_true",
                        help="BISECTING: the sound cache at 1024 KB and 52 channels, as before D225 (on by default since "
                             "2026-11-27: Damnation's 4-view fight -2.5 ms on the console, its blown sounds gone)")
    parser.add_argument("--sound-bounce-16k", action="store_true",
                        help="phase N50 heap item (LAN M1's c3f65051, tier 1): a sound read into sound RAM bounces through "
                             "16 KB pieces, not a 64 KB heap block taken and freed about twice a second in play (xbox_files.c). "
                             "On by default since 2026-11-03 (Flycast: Sidewinder and Damnation 4p worst heap dip 58 -> 16 KB; "
                             "--no-sound-bounce-16k bisects; the project plan D45)")
    parser.add_argument("--no-sound-bounce-16k", action="store_true",
                        help="BISECTING: --sound-bounce-16k off (on by default since 2026-11-03; the project plan D45)")
    parser.add_argument("--no-item-index", action="store_true",
                        help="BISECTING: --item-index off (on by default since 2026-11-05: K1, Blood Gulch CTF about -2 (dcload, 2026-11-05))")
    parser.add_argument("--item-index", action="store_true",
                        help="N67 K1 (tier 1, exact): the item objects' header slots kept as they are made and deleted "
                             "(objects.c), the per-tick item scan (game_engine_update_weapons: scale, the flags' update) "
                             "reading them where the iterator walked every header (0.4-0.5 model ms at 4 views). Off "
                             "until its console A/B")
    parser.add_argument("--item-index-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are --item-index's: a baseline, "
                             "the item scan from the kept slots, a baseline (dc_bench.c)")
    parser.add_argument("--item-index-check", action="store_true",
                        help="PROBE with --item-index: each scan also walks the headers and compares the items found "
                             "(item-index: DIFFERENCE)")
    parser.add_argument("--pvr-pass-group", action="store_true",
                        help="N67 P2 (tier 1, exact): dc_pvr_floor_pass_group, one pass of several meshlets (one state) with the "
                             "scene, header, budget, room and store-queue checks made once for the group (dc_pvr.c); the "
                             "structure driver calls it (P1's pass-major emission). Off until its console A/B")
    parser.add_argument("--pvr-pass-group-check", action="store_true",
                        help="PROBE with --pvr-pass-group: each group's TA words compared with the reference emission's, "
                             "emit by emit; a difference is printed (pass-group: DIFFERENCE)")
    parser.add_argument("--sound-long-lead", action="store_true",
                        help="phase N50 K (tier 1): an ADPCM voice's data written up to its ring less an eighth ahead "
                             "(28,672 frames, 4 times today's lead), the silence after it still to today's: a sound "
                             "is one write, not one every 163 ms (dc_aica_sound.c, voice_feed). Off until its "
                             "console A/B")
    parser.add_argument("--sound-gains-on-change", action="store_true",
                        help="phase N50 D (tier 1, exact): a voice's gains (voice_gains: its 3D position against the "
                             "listener, the I3DL2 levels, the volume) made again only when what they are made from "
                             "changed (dsound_sdl.c). Off until its console A/B")
    parser.add_argument("--sound-gains-check", action="store_true",
                        help="PROBE with --sound-gains-on-change: each reuse also made fresh and compared "
                             "(sound-gains: DIFFERENCE)")
    parser.add_argument("--sound-settle-memo", action="store_true",
                        help="phase N50 B (tier 1, exact): the settling unit written after a sound's data (64 frames "
                             "of ADPCM worked out by a greedy search, bridge_write) kept by the decoder state it is "
                             "made from, 64 entries (dc_aica_sound.c, ring_write_silence). On by default since 2026-12-04 (the project plan D258; "
                             "--no-sound-settle-memo)")
    parser.add_argument("--no-sound-settle-memo", action="store_true",
                        help="BISECTING: --sound-settle-memo off (on by default since 2026-12-04: phase N162, the 4-view "
                             "fight -0.38 Blood Gulch, -0.43 Carousel on the console, --sound-settle-check 0 differences "
                             "in 1,001 reuses under D247; the project plan D258)")
    parser.add_argument("--sound-settle-check", action="store_true",
                        help="PROBE with --sound-settle-memo: each reuse also made fresh and compared "
                             "(sound-settle: DIFFERENCE)")
    parser.add_argument("--sound-items-all-ab", action="store_true",
                        help="with --sound-items-ab: its windows are the two sums instead: F, K, D and B together, "
                             "and with C (dc_bench.c)")
    parser.add_argument("--sound-ceiling-ab", action="store_true",
                        help="PROBE (N97), never a play build, with --sound-items-ab: its windows are the baseline, "
                             "N50's C, every voice moved on by the clock with no channel (silent: what the SH-4 would "
                             "still do under an ARM7 driver), and that with C (dc_bench.c, dc_aica_sound.c)")
    parser.add_argument("--sound-update-20ms", action="store_true",
                        help="phase N50 C (tier 1): the sound thread's update every 20 ms, not 10, woken at once by a "
                             "new sound's first packet, and a voice with no packets and no channels not stopped "
                             "again each update (dsound_sdl.c). Off until its console A/B and a soak by ear")
    parser.add_argument("--sound-update-grid", action="store_true",
                        help="phase SND2 (tier 1): N50's C (the update every 20 ms, woken by a new sound) on a fixed "
                             "clock, its deadlines 20 ms apart whatever the update took: KOS checks a sleep's timeout "
                             "only at its 100 Hz tick, so C's 20 ms from the update's end ran about every 30 "
                             "(dsound_sdl.c). Off until its console A/B, a soak and the user's ear")
    parser.add_argument("--sound-update-half", action="store_true",
                        help="phase SND2 (tier 1): N50's C on today's 10 ms clock instead: the update after one is "
                             "left out unless a new sound's packet came in the tick between, so updates are never "
                             "more than 20 ms apart and a new sound starts at the next tick as today (dsound_sdl.c). "
                             "Off until its console A/B, a soak and the user's ear")
    parser.add_argument("--no-sound-update-half", action="store_true",
                        help="BISECTING: --sound-update-half and --sound-close-keep off, the update every 10 ms again "
                             "(on by default since 2026-11-14: phase SND2, Damnation CTF 4p frame -0.77 and sound "
                             "-1.01 over dcload, 0 underruns in the 10-minute fight soak; the project plan D130)")
    parser.add_argument("--sound-close-keep", action="store_true",
                        help="phase SND2, with --sound-update-half: no update left out while any stream holds under "
                             "80 ms of queued frames (N97's third fix of C, on the fixed clock; dsound_sdl.c)")
    parser.add_argument("--sound-wake-prompt", action="store_true",
                        help="phase SND2, with --sound-update-grid: a new sound's wake followed by thd_pass, so the "
                             "sound thread places it at once, not at KOS's next tick (dsound_sdl.c)")
    parser.add_argument("--sound-snd2-ab", action="store_true",
                        help="with --sound-items-ab (the ARM7 driver on): its windows are SND2's instead: the "
                             "baseline, N50's C as built, C on a fixed clock, that with the prompt wake, the clock at 30 ms with "
                             "the prompt wake, half the updates on today's 10 ms clock, C's idle voice stopped once alone, "
                             "and N50's B; "
                             "each side's underruns on an ab-sound: line (dc_bench.c)")
    parser.add_argument("--no-sound-drift-carry", action="store_true",
                        help="BISECTING (phase SD, an internal note): an ADPCM bridge's residual "
                             "dropped, as before SD, not carried into what follows it on the channel; its sum over a "
                             "match drifted the decoder to the rails (still counted: the aica: line's drift_most)")
    parser.add_argument("--no-sound-cursor-keep", action="store_true",
                        help="BISECTING (phase SD, an internal note): a channel position past "
                             "the most the AICA can have played clamped and taken, as before SD, not refused: each "
                             "console misread of the channel monitor left the voice's cursor off the AICA's for the "
                             "channel's life, more with each (the bench line's positions_refused counts them either way)")
    parser.add_argument("--no-sound-edge-guard", action="store_true",
                        help="BISECTING (phase SD, an internal note): an ADPCM voice's next frames "
                             "run on from data_end however close the AICA is to it, as before SD (the bench line's "
                             "sound_edges counts those cases either way)")
    parser.add_argument("--no-sound-load-check", action="store_true",
                        help="BISECTING (phase SD, an internal note): a sound load whose read "
                             "failed taken as loaded, as before SD (its pages' leftovers played as the sound: static), "
                             "not let go to be loaded again (the bench line's sound_loads_failed counts them either way)")
    parser.add_argument("--no-sound-bounce-kept", action="store_true",
                        help="BISECTING (phase SD): a read into sound RAM takes its 16 KB bounce block from the heap "
                             "each time, as before SD, not one block taken once and kept (xbox_files.c)")
    parser.add_argument("--sound-arm7", action="store_true",
                        help="phase A2 (tier 1): our own driver on the AICA's ARM7 (dreamcast/arm/halo_aica.c, KOS's "
                             "plus an op queue) in place of KOS's: each sound update's ring writes and channel commands "
                             "handed to it in order as ops, the sound's frames copied from the sound cache to the rings "
                             "inside sound RAM, the positions read as one block (dc_aica_sound.c; "
                             "an internal note). Off until its console A/B, a soak and the user's ear")
    parser.add_argument("--no-sound-arm7", action="store_true",
                        help="BISECTING: --sound-arm7 off, KOS's driver again (on by default since 2026-11-12: phase A2, "
                             "Damnation CTF 4p frame -2.31 and sound -2.00 on the console over dcload, the user's listen "
                             "\"This sounds fine\"; the project plan D113)")
    parser.add_argument("--sound-arm7-diag", action="store_true",
                        help="DIAGNOSTIC with --sound-arm7 (a console program, never a default): the ARM's key-ons, "
                             "stops and ring writes at or just ahead of a channel's cursor logged and printed, and a "
                             "sound cache write over a copy the ARM has yet to make said (a2-diag: lines)")
    parser.add_argument("--sound-arm7-kos-path", action="store_true",
                        help="DIAGNOSTIC with --sound-arm7: our driver loaded, the SH-4 on today's path (KOS's commands, "
                             "its own ring writes): with --sound-arm7-diag, the key-ons KOS's code makes, logged alike")
    parser.add_argument("--sound-arm7-check", action="store_true",
                        help="CHECK with --sound-arm7 (Flycast): after each batch the ARM is waited for and every ring "
                             "write read back and compared (sound-arm7-check: DIFFERENCE)")
    parser.add_argument("--sound-arm7-ab", action="store_true",
                        help="with --sound-items-ab: its windows are A2's instead: the baseline, N50's C, our ARM7 "
                             "driver's ops, and both (dc_bench.c); each side's underruns on an ab-sound: line, the "
                             "ARM's counters on an aica-arm: line")
    parser.add_argument("--sound-arm7-ab-closing", action="store_true",
                        help="with --sound-arm7-ab, without --ab-interleave: the windows are the baseline, the driver "
                             "alone and the closing baseline, each with its underruns on an ab-sound: line (dc_bench.c)")
    parser.add_argument("--sound-close-chains", action="store_true",
                        help="phase SND's C' (N145, tier 1, the same samples; an internal note): "
                             "D130's close rule (no update left out while a stream holds under 80 ms) only for a stream "
                             "whose completion callback can still queue a packet; a stream whose sound is all queued "
                             "kept 99 percent of the updates the rule kept (dsound_sdl.c, sound_dsound_xbox.c). On by default since 2026-12-01 (its console A/B: "
                             "console A/B and SND2's 10-minute fight soak")
    parser.add_argument("--no-sound-close-chains", action="store_true", help="BISECTING: --sound-close-chains off")
    parser.add_argument("--sound-gains-keep", action="store_true",
                        help="phase SND's B (N145, tier 1, exact): a voice's gains kept by their inputs (N50's D), the "
                             "AICA's volumes and pan kept by the gains they were made from, and the direct path's low "
                             "pass the AICA never plays not made (dsound_sdl.c, dc_aica_sound.c). On by default since 2026-12-01 (its console A/B: "
                             "console A/B")
    parser.add_argument("--no-sound-gains-keep", action="store_true", help="BISECTING: --sound-gains-keep off")
    parser.add_argument("--sound-active-walk", action="store_true",
                        help="phase SND's A (N145, tier 1, exact): the sound update and the packet completions walk "
                             "the streams that have packets or channels (an idle one until stopped once), in the "
                             "list's order, not every stream (dsound_sdl.c). Needs D130's idle-stop (on by default). "
                             "On by default since 2026-12-01 (its console A/B)")
    parser.add_argument("--no-sound-active-walk", action="store_true", help="BISECTING: --sound-active-walk off")
    parser.add_argument("--sound-active-check", action="store_true",
                        help="PROBE with --sound-active-walk: no stream outside the list holds packets or channels, and "
                             "none is left with a finished head packet after the list's completions "
                             "(sound-active: DIFFERENCE)")
    parser.add_argument("--sound-bridge-scan", action="store_true",
                        help="phase SND's D (N145, tier 1, exact: 3,000,000 host cases, 0 differences): bridge_write's "
                             "nibble search as a scan of each sign's unimodal error (dc_aica_sound.c). On by default since 2026-12-01 (its console A/B: "
                             "console A/B")
    parser.add_argument("--no-sound-bridge-scan", action="store_true", help="BISECTING: --sound-bridge-scan off")
    parser.add_argument("--sound-fixes-ab", action="store_true",
                        help="with --ab and --ab-interleave (phase SND): the A/B program's windows switch N145's four "
                             "fixes at run time in one ELF (dc_sound_fix_flags): the null test, C', B, A, D each "
                             "alone, all four, a closing null; each side's underruns and updates on an ab-sound: line "
                             "(dc_bench.c). Compiles all four; the four switches are not given with it")
    parser.add_argument("--sound-items-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are N50's sound items, each on "
                             "alone (dc_bench.c)")
    parser.add_argument("--small-wins-n131-ab", action="store_true",
                        help="with --ab: N131's small wins' A/B (dc_bench.c): the baseline, --sky-strips alone, "
                             "--hv-birth-prefilter alone; use --ab-interleave for a scene that moves")
    parser.add_argument("--small-wins-8-ab", action="store_true",
                        help="with --ab: the A/B disc of the second small-wins batch (dc_bench.c): each candidate on "
                             "alone; use --ab-interleave for a scene that moves")
    parser.add_argument("--pair-emit", action="store_true",
                        help="N59's find (tier 1, the same lists): a structure meshlet's lightmap and base passes "
                             "written by one loop, the base's to the TA by the store queues and the lightmap's to its "
                             "list through the operand cache (dc_fk_emit_pair_shared, dc_pvr_floor_strips_pair). Off "
                             "until its console A/B")
    parser.add_argument("--pair-emit-check", action="store_true",
                        help="PROBE with --pair-emit: each pair also written as its two loops would, to memory, and "
                             "compared (pair-emit: DIFFERENCE)")
    parser.add_argument("--pair-emit-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are --pair-emit's (dc_bench.c)")
    parser.add_argument("--no-specular-skip", action="store_true",
                        help="BISECTING: --specular-skip off (on by default since 2026-11-05: SL, Damnation structure -2.2 (dcload, 2026-11-05))")
    parser.add_argument("--specular-skip", action="store_true",
                        help="SL (N67 section 15; tier 1, the same picture): the structure's specular lightmap pass not "
                             "called where the device leaves every draw of it out (structure_render.c), so its vertex "
                             "buffers are not read back (Damnation: 164 KB of heap), and a read-back no draw has bound "
                             "for 64 frames let go (dc_xbox_native.c). Off until its console A/B")
    parser.add_argument("--specular-skip-check", action="store_true",
                        help="PROBE: the pass drawn, its draws counted where the native path classes them, any not "
                             "left out said (specular-skip: DIFFERENCE)")
    parser.add_argument("--specular-skip-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are --specular-skip's (dc_bench.c)")
    parser.add_argument("--no-lit-cache", action="store_true",
                        help="BISECTING: --lit-cache off (on by default since 2026-11-05: N49 F3, about -1.0 (dcload, 2026-11-05))")
    parser.add_argument("--no-groups-pipelined", action="store_true",
                        help="BISECTING: --groups-pipelined off (on by default since 2026-11-09: N76 item 1, objects "
                             "-0.5 to -0.65, frame -1.6 on the console over dcload)")
    parser.add_argument("--groups-pipelined", action="store_true",
                        help="N76 item 1 (tier 1, the same bits): a model meshlet's groups' matrices and its nodes' "
                             "screen matrices made by pairs and scheduled, a group's straight into XMTRX, the next "
                             "group's screens prefetched (dc_floor_kernel_sh4.S's ...2 routines). Off until its "
                             "console A/B; its check is --floor-kernels-check")
    parser.add_argument("--int16-two", action="store_true",
                        help="N76 item 4 (tier 1, the same bits): dc_native_transform_int16's loop with two vertices "
                             "in flight (dc_native.c). Off until its console A/B")
    parser.add_argument("--int16-two-check", action="store_true",
                        help="PROBE with --int16-two: each batch also by the one-vertex loop and compared "
                             "(int16-two: DIFFERENCE)")
    parser.add_argument("--no-frustum-camera-once", action="store_true",
                        help="BISECTING: --frustum-camera-once off (on by default since 2026-11-09: small-wins step "
                             "20, 19a, frame -0.70, preparation -0.84 on the console over dcload)")
    parser.add_argument("--frustum-camera-once", action="store_true",
                        help="small-wins step 20, 19a (tier 1, the same frustums): the cluster frustums' camera part "
                             "(axes, inverse, tangent, near and far planes, the projection's plane) made once a view, "
                             "only the bounds' part per cluster (render_cameras.c, structure_visibility.c). On by "
                             "default (the project plan D78)")
    parser.add_argument("--frustum-kernel", action="store_true",
                        help="phase CF (an internal note; tier 1; ON BY DEFAULT since 2026-12-16, "
                             "the project plan D289: Carousel 4v fight -0.22 paired, the others 0), with "
                             "--frustum-camera-once: a rendered cluster's frustum by the SH-4's vector unit (fsrra, ftrv), its four "
                             "side planes pushed outward and its bounds grown so that a test can only turn toward drawn "
                             "(render_cameras.c). --no-frustum-kernel bisects once on")
    parser.add_argument("--no-frustum-kernel", action="store_true", help="BISECTING: --frustum-kernel off")
    parser.add_argument("--frustum-kernel-check", action="store_true",
                        help="PROBE: today's frustums drawn by, each one's kernel twin made beside it: the planes' side proven "
                             "over twice the far distance round the eye, the bounds' containment, and every sphere test against a "
                             "rendered cluster's frustum made against its twin too, the verdicts counted both ways")
    parser.add_argument("--frustum-kernel-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --frustum-kernel's alone: the null "
                             "test, it twice, a closing null (dc_bench.c; DC_AB5 bit 14)")
    parser.add_argument("--frustum-kernel-ab-nulls", action="store_true",
                        help="--frustum-kernel-ab's layout and code with every window a null (the paired read's nulls program)")
    parser.add_argument("--frustum-camera-once-check", action="store_true",
                        help="PROBE with --frustum-camera-once: each cluster frustum also by "
                             "render_camera_build_frustum and compared bit for bit (frustum-once: DIFFERENCE)")
    parser.add_argument("--objects-walked-once", action="store_true",
                        help="small-wins step 20, 19b (tier 1, the same lists): the clusters' object and light lists "
                             "walked once a frame over every view's clusters, each view taking its data in its own "
                             "cluster order; the sphere tests stay per view (structure_visibility.c). Off: no gain on "
                             "the console (frame +0.68, preparation +0.05, null +0.24; 2026-11-09)")
    parser.add_argument("--objects-walked-once-check", action="store_true",
                        help="PROBE with --objects-walked-once: each view's lists also by the per-view walk and "
                             "compared (objects-once: DIFFERENCE)")
    parser.add_argument("--no-hud-run-copy", action="store_true",
                        help="BISECTING: --hud-run-copy off (on by default since 2026-11-09: N52's #12, frame -0.44, "
                             "the hud line -0.25 on the console over dcload)")
    parser.add_argument("--hud-run-copy", action="store_true",
                        help="small-wins step 20, N52's #12 (tier 1, the same quads): a kept HUD entry's quads copied "
                             "into the batch as one run by words, the batch's lines allocated by movca.l, not one "
                             "memcpy a quad (dc_native_hud.c). On by default (the project plan D79)")
    parser.add_argument("--hud-retained-wide", action="store_true",
                        help="NH-W (NH's design, an internal note; tier 1, the same quads; on by default since "
                             "2026-12-04, the project plan D259, so this is only what old command lines pass): the weapon "
                             "interface (crosshair, weapon panel, grenades) and the unit panel kept whole on a snapshot "
                             "of the raw inputs their code reads, the game's code run only on a change; the sensor's "
                             "contacts and the team markers live (hud_unit.c, hud_weapon.c, dc_native_hud.c)")
    parser.add_argument("--no-hud-retained-wide", action="store_true",
                        help="BISECTING: --hud-retained-wide off (on by default since 2026-12-04, D259)")
    parser.add_argument("--hud-retained-wide-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --hud-retained-wide's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--hud-retained-wide-check", action="store_true",
                        help="PROBE: the game's code runs where a kept region would be sent, and its quads, the "
                             "state it leaves and the sensor's place are compared with the kept ones (halo: native "
                             "HUD: retained wide check)")
    parser.add_argument("--hud-half-rate", action="store_true",
                        help="phase HA (an internal note; tier 2): at 4 views each view runs the "
                             "HUD's code on alternate frames (the views staggered) and on the others sends again what "
                             "it drew, kept in a compact form (40 bytes a quad); the code's lasting writes still run "
                             "every frame (dc_hud_half.h, dc_native_hud.c). 1-3 views unchanged. ON by default since 2026-12-14 "
                             "outside the campaign disc (the project plan D-next (HA); the user, 2026-12-07: the half rate 'would be fine'); "
                             "--no-hud-half-rate bisects")
    parser.add_argument("--no-hud-half-rate", action="store_true",
                        help="BISECTING: --hud-half-rate off (on by default since 2026-12-14: SW7's console read on TQ, BG 4v fight "
                             "-0.42, Carousel 4v fight -0.40, HUD -0.40..-0.51)")
    parser.add_argument("--hud-half-rate-2v", action="store_true",
                        help="phase HA2V (an internal note; tier 2): with --hud-half-rate (or its check), "
                             "the HUD at half rate at 2 views too, the two views staggered (HALO_DC_HUD_HALF_RATE_2V). ON by "
                             "default since 2026-12-15 (the project plan D-next (HA2V)); --no-hud-half-rate-2v bisects")
    parser.add_argument("--no-hud-half-rate-2v", action="store_true",
                        help="BISECTING: --hud-half-rate-2v off (on by default since 2026-12-15: console HUD BG 2v fight -0.27, "
                             "Carousel -0.24, Damnation -0.25)")
    parser.add_argument("--ha2v-start", type=int, choices=(0, 1), default=None, metavar="N",
                        help="phase HA2V: the half rate at 2 views as the one binary's start-up variable (1 on, 0 off), for the "
                             "console A/B (HALO_DC_HA2V_START)")
    parser.add_argument("--hud-half-rate-check", action="store_true",
                        help="PROBE: --hud-half-rate with each sent-again call compared with the call as made, and "
                             "its counts said every 600 frames (halo: hud half rate)")
    parser.add_argument("--hud-half-rate-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --hud-half-rate's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--hud-half-rate-ab-nulls", action="store_true",
                        help="with --hud-half-rate-ab: its windows' layout, every window the baseline (the nulls "
                             "program read against it)")
    parser.add_argument("--hud-run-copy-check", action="store_true",
                        help="PROBE with --hud-run-copy: each run's copy compared with the pool (hud-run-copy: DIFFERENCE)")
    parser.add_argument("--static-light-memo", action="store_true",
                        help="N88 L1 (tier 1, the same light): an object's light from the lightmap under it kept by the "
                             "bsp, the breakable surfaces' flags, the point's bits and the flags asked with; the two "
                             "bitmaps loaded again as the walk loads them (object_lights.c). On by default since 2026-11-10 "
                             "(the project plan D83; --no-static-light-memo)")
    parser.add_argument("--no-static-light-memo", action="store_true",
                        help="BISECTING: --static-light-memo off (on by default since 2026-11-10: N88's L1, CTF 4p frame "
                             "-0.69 and prep -0.85, the roof frame -0.67, on the console over dcload)")
    parser.add_argument("--static-light-memo-check", action="store_true",
                        help="PROBE with --static-light-memo: each kept light walked again and compared "
                             "(static-light-memo: DIFFERENCE)")
    parser.add_argument("--static-light-memo-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --static-light-memo's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--no-nav-meter-off", action="store_true",
                        help="BISECTING: --nav-meter-off off (on by default since 2026-11-12, phase NAV)")
    parser.add_argument("--nav-meter-off", action="store_true",
                        help="phase NAV (user, 2026-11-12: \"I think you can then turn the objective meter off ... the "
                             "marker itself is enough\"; cut tier 2, a HUD element removed at the user's choice, no "
                             "gameplay effect): a nav point's distance readout (beside the flag's or base's marker) "
                             "not drawn; the marker kept, drawn every frame from the frame's camera. The readout was "
                             "kept by the native HUD replay without its place in the key and hung mid-screen as the "
                             "view turned away. On by default (--no-nav-meter-off)")
    parser.add_argument("--nav-meter-off-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --nav-meter-off's, against "
                             "the baseline (dc_bench.c)")
    parser.add_argument("--test-flag-turn", nargs="?", type=int, const=-1, default=None, metavar="POSE",
                        help="DIAGNOSTIC (phase NAV) with --test-flag-look; POSE 1 to 5 holds that pose from frame 151 "
                             "(the A/B scene's); none, the whole turn: from frame 150 each player, standing "
                             "still, faces the flag, then 120 frames at each of 125, 140, 155, 170 and 185 degrees about from "
                             "it (the other team's flag crossing the view; dc_game_test.c); \"halo: test: flag turn: pose N\" is said when a pose is held")
    parser.add_argument("--hud-run-copy-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --hud-run-copy's, against "
                             "the baseline (dc_bench.c)")
    parser.add_argument("--meter-bake-cache", action="store_true",
                        help="phase MG (N109's plasma rifle gauge; tier 1, the same texels): a meter's bake kept and "
                             "patched, not made again: the texture depends on the meter's value only through which "
                             "sweep levels are past it, so a changed value rewrites only the texels of the levels "
                             "between the old value and the new, in the same texture (dc_xbox_native.c). On by default "
                             "since 2026-11-12 (the project plan D107; --no-meter-bake-cache)")
    parser.add_argument("--no-meter-bake-cache", action="store_true",
                        help="BISECTING: --meter-bake-cache off (on by default since 2026-11-12: MG, the plasma rifle's "
                             "fire, console frame -7.4 at 4 views and -10.3 at 1, effects -8.0 and -8.8; the project plan D107)")
    parser.add_argument("--meter-bake-cache-check", action="store_true",
                        help="PROBE with --meter-bake-cache: a kept or patched bake compared, texel by texel, with a "
                             "fresh bake (meter check: N compared, M differ), and the hits, patches and full bakes counted")
    parser.add_argument("--meter-bake-cache-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --meter-bake-cache's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--fp-glass-one-pass", action="store_true",
                        help="(a) a first-person glass (the held needler's needles) drawn by its reflection's sub-draw "
                             "alone, its tint's and diffuse's left out, at every view count "
                             "(rasterizer_xbox_transparent_geometry.c; cut tier 2). On by default since 2026-11-23 "
                             "(the project plan D206; at 3-4 views --fp-see-through-flat draws the glass instead)")
    parser.add_argument("--no-fp-glass-one-pass", action="store_true",
                        help="the first-person glass's three sub-draws, as before D206 (a bisect)")
    parser.add_argument("--fp-see-through-flat", action="store_true",
                        help="(b) at 3-4 views a first-person glass drawn as one flat colour by a short path (its "
                             "reflection's colours at their mean, shaded by the eye's angle) and the parts linked to it "
                             "(the needler's glowing cores) not drawn; no sub-draw set up (dc_xbox_native.c "
                             "dc_native_flat_model_draw; cut tier 3-4). On by default since 2026-11-23 (the project plan D206)")
    parser.add_argument("--no-fp-see-through-flat", action="store_true",
                        help="the first-person glass drawn by the game's path at 3-4 views, as before D206 (a bisect)")
    parser.add_argument("--needles-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --fp-glass-one-pass's and "
                             "--fp-see-through-flat's, each against the baseline (dc_bench.c)")
    parser.add_argument("--meter-vertex-lean", action="store_true",
                        help="a meter on a model (the plasma pistol's and plasma rifle's gauges) made by its vertices' "
                             "positions alone, not the transparent step's map rows, fade, angle and colours, which it "
                             "does not use (dc_xbox_native.c meter_model_draw; tier 1, the same picture). Off")
    parser.add_argument("--no-meter-vertex-lean", action="store_true",
                        help="BISECTING: --meter-vertex-lean off")
    parser.add_argument("--meter-vertex-lean-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --meter-vertex-lean's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--no-hud-text-quads", action="store_true",
                        help="BISECTING: --hud-text-quads off (on by default since 2026-11-10: N90, the HUD line "
                             "-1.42 while CTF's start message shows, -0.71 in the 4-view fight, on the console over "
                             "dcload; the project plan D85)")
    parser.add_argument("--hud-text-quads", action="store_true",
                        help="phase N90 (N87's H1; tier 1, the same triangles): a HUD string's glyph quads kept as "
                             "the device made them, keyed by everything its layout reads but the colour, and drawn "
                             "again tinted with the draw's colours: the layout and the per-corner transform skipped "
                             "(rasterizer_text.c, draw_string.c, dc_xbox_native.c). On by default but on the network "
                             "disc, whose heap is under its floor (27 KB of heap; the project plan D85)")
    parser.add_argument("--hud-text-quads-check", action="store_true",
                        help="PROBE with --hud-text-quads: a kept string laid out and drawn as before and its quads "
                             "compared with the kept ones (text quads check: N strings compared, M differ)")
    parser.add_argument("--hud-text-quads-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --hud-text-quads's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--occlusion-still", action="store_true",
                        help="phase N94 (H0; tier 1, the same verdicts): an object the occlusion test found hidden "
                             "is kept hidden without its samples while, in that view, the eye, the object's merged "
                             "sphere and its sample count are bit for bit those of its last full test (its kept "
                             "blockers are then unchanged, so the full test would repeat itself; render_objects.c). "
                             "On by default since 2026-11-10 (the project plan D86; --no-occlusion-still)")
    parser.add_argument("--no-occlusion-still", action="store_true",
                        help="BISECTING: --occlusion-still off (on by default since 2026-11-10: N94's H0, CTF 4p frame "
                             "-1.6 net of the null, prep -1.8; the fight's prep -1.0; the project plan D86)")
    parser.add_argument("--occlusion-still-check", action="store_true",
                        help="PROBE with --occlusion-still: a kept verdict is tested in full too and compared "
                             "(occlusion-still: N kept, M differ)")
    parser.add_argument("--occlusion-still-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --occlusion-still's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--walk-kept", action="store_true",
                        help="phase N93 (N92's K; tier 1, the same triangles but back-facing slivers under CULL_AREA): "
                             "a view's front walk of a structure meshlet wholly inside the view kept, with its eye, mask "
                             "and each axis's room to the nearest shown triangle's plane, and copied while the eye stays "
                             "within the room (dc_walk_kept.c, dc_xbox_native.c; an internal note). On by "
                             "default since 2026-11-10 but on the network disc, whose heap is under its floor (38 KB of "
                             "heap; the project plan D87)")
    parser.add_argument("--no-walk-kept", action="store_true",
                        help="BISECTING: --walk-kept off (on by default since 2026-11-10: N93, the structure line -0.33 "
                             "at CTF 4p, -0.58 at the roof, -0.92 in the 4-view fight, on the console over dcload; "
                             "the project plan D87)")
    parser.add_argument("--walk-kept-check", action="store_true",
                        help="PROBE with --walk-kept: each copied walk walked again and compared; a difference other "
                             "than a back-facing sliver is said (walk-kept: DIFFERENCE)")
    parser.add_argument("--walk-kept-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --walk-kept's, against "
                             "the baseline (dc_bench.c)")
    parser.add_argument("--walk-kept-big", action="store_true",
                        help="phase KS (tier 1, the same walks kept, more of them; needs --walk-kept; on by default "
                             "since 2026-11-17, the project plan D173: the console's Sidewinder structure -3.65 ms, null "
                             "+0.30): walk-kept's sets and ring twice the size (512 sets of 2 ways, 8,192 words: "
                             "79 KB of the map's arena in place of 38). At 4 views on Sidewinder's worst views the "
                             "tables overflowed (30%% of the finds missed, a keep copied 4.4 times, and a keep costs "
                             "about 8 walks): the console's structure line +2.54 ms against a null of 0.60 "
                             "(an internal note; dc_walk_kept.c)")
    parser.add_argument("--no-walk-kept-big", action="store_true",
                        help="BISECTING: --walk-kept-big off (on by default since 2026-11-17, the project plan D173)")
    parser.add_argument("--walk-kept-big-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --walk-kept-big's against "
                             "the baseline, --walk-kept on in both, each size with its own tables (dc_bench.c)")
    parser.add_argument("--pvr-table-fog", action="store_true",
                        help="phase N111, D178 (tier 1; on by default with the structure driver since 2026-11-17, "
                             "--no-pvr-table-fog bisects): the structure's atmospheric fog by "
                             "the PVR's fog table (per pixel, from 1/w) in place of each vertex's density and keyed "
                             "colours: the lightmap and base passes in table fog, its colour the fog's square root "
                             "(both passes take it: F where the fog is whole), their vertices plain; --fk-range-two "
                             "with it. One table a frame (the views are one render): the first view to ask claims "
                             "it, a later view with other fog keeps its vertices' fog; a new table's registers are "
                             "written where KOS starts the frame's render (dc_pvr.c, --wrap=pvr_begin_queued_render) "
                             "(an internal note)")
    parser.add_argument("--no-pvr-table-fog", action="store_true",
                        help="bisect: --pvr-table-fog off (on by default with the structure driver since 2026-11-17, D178)")
    parser.add_argument("--pvr-table-fog-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --pvr-table-fog's against "
                             "the baseline (dc_bench.c)")
    parser.add_argument("--pvr-table-fog-ab-alt", action="store_true",
                        help="with --pvr-table-fog-ab: seven windows alternating D178 off and on (table fog with R), "
                             "off first and last (the maintainer, 2026-11-18: a steadier reading of its console gain)")
    parser.add_argument("--fk-range-two", action="store_true",
                        help="phase N111's R (tier 1, exact: --floor-kernels-check compares every word): the detail "
                             "map's range transforms without fog take the two-in-flight pair (dc_floor_kernel_sh4.S), "
                             "not the one-vertex loop. On with --pvr-table-fog, whose detail meshlets carry no density, "
                             "and with --fk-two-in-flight only; --no-fk-range-two bisects")
    parser.add_argument("--no-fk-range-two", action="store_true", help="bisect: --fk-range-two off (see it)")
    parser.add_argument("--n111-structure-fog-off", action="store_true",
                        help="PROBE (N111, never shipped): the structure's atmospheric fog not folded into its "
                             "vertices (plain transforms, constant colours; the detail range's transforms keep "
                             "their cost), the CPU's side of the PVR's table fog as a bound. The picture has no "
                             "fog on the structure (an internal note)")
    parser.add_argument("--meshlet-boxes", action="store_true",
                        help="N103 (tier 1, exact: --meshlet-boxes-check; off): a structure meshlet's box, and each 32 "
                             "triangles' box, made at its block's first draw; a meshlet whose box, or every word of "
                             "shown triangles' box, is outside one of the view's planes is not transformed or walked "
                             "(dc_xbox_native.c; an internal note)")
    parser.add_argument("--meshlet-boxes-check", action="store_true",
                        help="PROBE with --meshlet-boxes: each meshlet the boxes reject transformed and walked anyway; "
                             "one that draws is said (meshlet-boxes: DIFFERENCE)")
    parser.add_argument("--near-by-vertex", action="store_true",
                        help="N103 (tier 1, exact: --near-by-vertex-check): a structure meshlet the near plane cuts by "
                             "its sphere but with no vertex behind it walked by the front walk (assembly), not "
                             "dc_fk_walk (C), as the model path chooses (dc_xbox_native.c). On by default since "
                             "2026-11-11 (the project plan D95)")
    parser.add_argument("--no-near-by-vertex", action="store_true",
                        help="BISECTING: --near-by-vertex off (on by default since 2026-11-11: N103, the structure "
                             "line -0.24 to -0.37 at CTF 4p on Damnation and Blood Gulch, dcload; the project plan D95)")
    parser.add_argument("--near-by-vertex-check", action="store_true",
                        help="PROBE with --near-by-vertex: each such walk walked again by dc_fk_walk and its runs "
                             "compared (near-by-vertex: DIFFERENCE)")
    parser.add_argument("--fog-fold-table", action="store_true",
                        help="N103 (tier 1, exact: --fog-fold-table-check; off): the fog fold's test of the planar "
                             "map over a meshlet's ranges by two summed-area tables of its samples over 0, not a loop "
                             "over up to 32 x 32 samples a meshlet and view (dc_xbox_native.c, fog_fold_meshlet)")
    parser.add_argument("--fog-fold-rest", action="store_true",
                        help="phase FR (N204's, tier 1, exact: --fog-fold-rest-check; off): fog_fold_meshlet's other costs "
                             "by tables: the three planes' normal lengths once a view, not a sqrtf each a meshlet-view; the "
                             "atmospheric range's densest by a sparse table of the samples' range maxima (dc_xbox_native.c)")
    parser.add_argument("--fog-fold-rest-check", action="store_true",
                        help="PROBE with --fog-fold-rest: each length and maximum the old way too, a difference said "
                             "(fog-fold-rest: DIFFERENCE)")
    parser.add_argument("--no-fog-fold-table", action="store_true",
                        help="phase FFT: --fog-fold-table is on by default since 2026-12-15 (the project plan D-next (FFT): "
                             "Damnation 4v fight frame -1.0 on the console); this bisects")
    parser.add_argument("--fog-fold-table-check", action="store_true",
                        help="PROBE with --fog-fold-table: each verdict the loop's too, a difference said "
                             "(fog-fold-table: DIFFERENCE)")
    parser.add_argument("--fog-reach", action="store_true",
                        help="phase PF2 (N208's, tier 1, the same verdicts: --fog-reach-check; off): the fog pass's reach "
                             "test (fog_pass_reaches, asked of every meshlet the fold sends to the kernel) by --fog-fold-rest's "
                             "plane lengths and atmospheric table and --fog-fold-table's planar sums, not a sqrtf a plane and "
                             "loops over the samples. Implies --fog-fold-rest; needs --fog-fold-table (dc_xbox_native.c)")
    parser.add_argument("--fog-reach-check", action="store_true",
                        help="PROBE with --fog-reach: each verdict the loops' too, a difference said (fog-reach: DIFFERENCE)")
    parser.add_argument("--fog-lazy", action="store_true",
                        help="N104 (tier 1: --fog-lazy-check): a structure meshlet's planar fog colours made only "
                             "for the positions its runs use (the kernel on a gathered copy of their records), not for "
                             "every position of the meshlet; a meshlet with crossings keeps the whole kernel "
                             "(dc_xbox_native.c; an internal note). On by default since "
                             "2026-11-12 (the project plan D99; --no-fog-lazy)")
    parser.add_argument("--no-fog-lazy", action="store_true",
                        help="BISECTING: --fog-lazy off (on by default since 2026-11-12: N104, Damnation CTF 4p's "
                             "structure line -0.69 on the console over dcload; the project plan D99)")
    parser.add_argument("--fog-lazy-check", action="store_true",
                        help="PROBE with --fog-lazy: each lazy meshlet's colours, offsets and fog class (none, folded, "
                             "dense pass) against the whole kernel's (fog-lazy: DIFFERENCE)")
    parser.add_argument("--fog-lazy-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --fog-lazy's alone (a baseline, it, the closing "
                             "baseline) (dc_bench.c)")
    parser.add_argument("--flares-prep-off", action="store_true",
                        help="N106 FS (tier 1, the same picture): where the views' lens flares are not drawn "
                             "(D68, 2 views and more) their parameters are not made: the BSP's flare markers per "
                             "cluster, each flared light's markers and colour, the queued flares' submits "
                             "(object_lights.c; an internal note). On by default since "
                             "2026-11-11 (the project plan D98; --no-flares-prep-off)")
    parser.add_argument("--no-flares-prep-off", action="store_true",
                        help="BISECTING: --flares-prep-off off (on by default since 2026-11-11: N106's FS, Damnation "
                             "CTF 4p prep -2.03, frame -2.54 on the console over dcload; the project plan D98)")
    parser.add_argument("--flares-prep-off-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --flares-prep-off's alone (a baseline, it, "
                             "the closing baseline) (dc_bench.c)")
    parser.add_argument("--no-particle-runs", action="store_true",
                        help="BISECTING: --particle-runs off (on by default since 2026-11-12: the project plan D110, frag grenades "
                             "-6.0 effects on the console)")
    parser.add_argument("--no-particle-runs-alpha", action="store_true",
                        help="BISECTING: --particle-runs-alpha off (on by default since 2026-11-12: the project plan D111, the user's "
                             "approval; frag grenades -17.9 effects with every state)")
    parser.add_argument("--no-contrail-strip", action="store_true",
                        help="BISECTING: --contrail-strip off (on by default since 2026-11-12: the project plan D108, needler fire "
                             "-5.7 effects on the console)")
    parser.add_argument("--no-unlit-runs", action="store_true",
                        help="BISECTING: --unlit-runs off (on by default since 2026-11-12: the project plan D109, -1.7 and -1.9 "
                             "effects on the console)")
    parser.add_argument("--particle-runs", action="store_true",
                        help="phase DUDP's DP: a particle system type's visible particles of one additive state "
                             "(shader, bitmap) drawn as one sprite build a view, one group at their centroid, built by "
                             "build_sprite as before (particle_systems.c). Off until its A/B; pictures first")
    parser.add_argument("--particle-runs-alpha", action="store_true",
                        help="with --particle-runs: the other states too (alpha-blended smoke: their order changes, "
                             "cut tier 2; pictures first)")
    parser.add_argument("--particle-runs-pictures", type=int, default=0, metavar="FRAMES",
                        help="PROBE with --test-census: FRAMES into the census the game's time stops and the frame is "
                             "shown with the particle runs off, additive, all, by turns (halo: gallery: lines)")
    parser.add_argument("--particle-runs-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --particle-runs' alone (dc_bench.c)")
    parser.add_argument("--contrail-strip", action="store_true",
                        help="phase DUDP's contrail strip (tier 1, exact: --contrail-strip-check): a contrail's triangles "
                             "sent as one TA strip of its vertices, not a strip of 3 a triangle (dc_xbox_native.c's "
                             "effect_draw). Off until its A/B")
    parser.add_argument("--contrail-strip-check", action="store_true",
                        help="PROBE: the strip sent and its vertices compared with the triangles' (contrail strip: "
                             "DIFFERENCE)")
    parser.add_argument("--contrail-strip-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --contrail-strip's alone (dc_bench.c)")
    parser.add_argument("--unlit-runs", action="store_true",
                        help="phase DUDP's DU (tier 1, exact: --unlit-runs-check): a run of adjacent dynamic unlit draws "
                             "in the sorted transparent list (sprites, particles, contrails: one effect shader, bitmap, "
                             "flags and primitive) drawn by the first one's set-up, game and native; with "
                             "--transparent-batch an additive one also joins its order-free runs "
                             "(rasterizer_transparent_geometry.c, dc_xbox_native.c's effect_draw). Off until its A/B")
    parser.add_argument("--unlit-runs-check", action="store_true",
                        help="PROBE: each run's draws by their own set-up, the native draw comparing each later part's "
                             "with the run's first (unlit runs: DIFFERENCE)")
    parser.add_argument("--unlit-runs-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --unlit-runs' alone (a baseline, it, the closing "
                             "baseline; with --ab-interleave the null test and it) (dc_bench.c)")
    parser.add_argument("--fp-hide-views", type=int, default=0, metavar="N", choices=(0, 1, 2, 3, 4),
                        help="phase FPH (SIZING ONLY, off by default; cut tier 4 or a gameplay question, the user decides: "
                             "an internal note): the first person's arms and weapon "
                             "(both object-views of a view, the screens too) not drawn with N views or more, 3 or 4. "
                             "They are still posed and animated every tick and frame, so what the game reads from them "
                             "(effect markers, the flashlight, the weapon's state and sounds) is unchanged "
                             "(first_person_weapons.c, first_person_weapon_draw only)")
    parser.add_argument("--fp-live-1view", action="store_true",
                        help="phase FPR2 (off by default; the user decides from the A/B): at 1 view the redesigned first "
                             "person (rifle, pistol, arms) lit live, as today's 1-view first person is, from the maps' "
                             "twin (the converter's --trim-fp-redesign-live-1view twin: its levels 3 and 4); 2-4 views stay "
                             "baked (first_person_weapons.c)")
    parser.add_argument("--fp-live-1view-ab", action="store_true",
                        help="with --ab: the A/B program's windows are baked, live (--fp-live-1view), baked (dc_bench.c)")
    parser.add_argument("--fp-hide-ab", action="store_true",
                        help="with --ab and --fp-hide-views N: the A/B program's windows are the hiding's alone (a "
                             "baseline, the first person hidden, the closing baseline) (dc_bench.c)")
    parser.add_argument("--fp-parts-ab", action="store_true",
                        help="PROBE (FPX, an internal note): with --ab and --fp-hide-views N, the A/B "
                             "program's windows leave out one part of the first person at a time at N views or more: a "
                             "baseline, the arms, the weapon, its screens (the transparent parts), the per-view pose "
                             "(frozen: not exact), all of it, the closing baseline (dc_bench.c)")
    parser.add_argument("--fp-hide-part", choices=("arms", "weapon", "screens", "pose"),
                        help="PROBE (FPX): with --fp-hide-views N, only that part of the first person left out at N views "
                             "or more, every frame (the pose: frozen, not exact); for the timing model's traces and pictures")
    parser.add_argument("--no-fp-lean", action="store_true",
                        help="BISECTING: --fp-lean off (on by default since 2026-11-12: phase S1, the project plan D118; console "
                             "CTF 4p objects -1.15 Damnation, -1.36 Blood Gulch)")
    parser.add_argument("--fp-lean", action="store_true",
                        help="phase S1 (tier 1, exact: --fp-lean-check; a cache kind, the console decides): a first-person "
                             "chicago screen piece's group (the rifle's counter: digits, compass, icons, data) drawn by a "
                             "lean path, game and native, from its record's kept fused words: the group draw's body, "
                             "the record's take, the compiled draw, stage 1 and the fused set-up skipped; the same TA words "
                             "(rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c; the internal notes/"
                             "phase-s1-first-person-screens-lean.md). On by default since 2026-11-12 (D118)")
    parser.add_argument("--fp-screens-opaque", action="store_true",
                        help="phase FPS (tier 1; an internal note): a redesign's screens the "
                             "converter made one opaque part (--trim-fp-screens-opaque: geometry.FLAG_SCREENS) drawn "
                             "unlit, a little nearer (FP_SCREENS_DEPTH_BIAS), each numeric screen's vertices moved to "
                             "the cell of the frame today's draw binds (the counter's digits, the compass's octant: "
                             "models.c, dc_xbox_native.c). A map without such a part draws as before. On by default "
                             "since 2026-11-19 (the project plan D187): the shipping trim's maps carry the part since base disc "
                             "279, and without this switch every digit shows frame 0 (--no-fp-screens-opaque)")
    parser.add_argument("--no-fp-screens-opaque", action="store_true",
                        help="BISECTING: --fp-screens-opaque off (the transparent screens as before D187; on maps "
                             "converted with --trim-fp-screens-opaque every digit then shows frame 0)")
    parser.add_argument("--fp-screens-opaque-check", action="store_true",
                        help="with --fp-screens-opaque: each first-person draw's frames compared with today's (the "
                             "transparent groups' numeric frames on a map without the composite; the cells the "
                             "composite's vertices are moved to on a map with it): 'halo: fp screens check:' lines, "
                             "DIFFERENCE on a mismatch")
    parser.add_argument("--fp-screens-test", action="store_true",
                        help="DIAGNOSTIC (phase FPS's pictures): from frame 600 the first person's counter and heading "
                             "values (its weapon's functions A and D) set at draw time, a phase every 300 frames, each "
                             "view a pair of the 12 that show every digit and compass octant (dc_game_test.c's "
                             "FP_SCREENS_TEST); the log says 'halo: gallery: pN (' for bench.py's screenshot")
    parser.add_argument("--fp-fade-once", action="store_true",
                        help="S1's fade once a piece (tier 1, exact: --fp-fade-once-check): a first-person screen piece "
                             "on S1's lean path wholly in its distance and planar fades' saturated region by its bounding "
                             "sphere has one fade value at every vertex, so its passes' varying channels are folded into "
                             "fixed bytes and the body runs without the fade (dc_xbox_native.c). Off by default")
    parser.add_argument("--fp-fade-once-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --fp-fade-once's (dc_bench.c)")
    parser.add_argument("--fp-fade-once-check", action="store_true",
                        help="PROBE: every piece the fade once would take drawn the fade's way, its staged colours "
                             "compared with the folded bytes ('halo: fp fade once check:' lines; DIFFERENCE on a mismatch)")
    parser.add_argument("--fp-group", action="store_true",
                        help="S1's grouped draw (tier 1, exact: --fp-group-check; a cache kind, the console decides): with "
                             "--fp-lean, a view's first-person screen pieces deferred with their own words (the digit's "
                             "texture, the maps' rows, the fade's rows, the view's matrix, the vertex groups' rows) and "
                             "drawn together at the weapon model's end, or before anything else reaches the TA lists; the "
                             "same TA words in the same order (dc_xbox_native.c, dc_pvr.c). Off by default")
    parser.add_argument("--fp-group-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --fp-group's, against S1's "
                             "lean draw a piece at a time (dc_bench.c)")
    parser.add_argument("--native-lights", action="store_true",
                        help="phase LPN (small-wins row 42, N242's R-lights; tier 1, exact: --native-lights-check; count "
                             "and cache kind, the console decides): the scene's lights' find a view as a native loop, a "
                             "cluster's lights kept while the light partition's lists are as they were (the frame's views "
                             "share them) and a light passed over by a bit, not its datum's marker (object_lights.c). Off")
    parser.add_argument("--no-native-lights", action="store_true",
                        help="BISECTING: --native-lights off (on by default since 2026-12-18 with --light-lists-direct: phase LPN, the project plan D-next (LPN))")
    parser.add_argument("--native-lights-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --native-lights', four "
                             "places against two nulls (dc_bench.c)")
    parser.add_argument("--native-lights-ab-nulls", action="store_true",
                        help="--native-lights-ab's layout with every window a null")
    parser.add_argument("--native-lights-check", action="store_true",
                        help="PROBE: the native find after the find each view ('halo: native-lights-check:' lines): the "
                             "same lights in the same order")
    parser.add_argument("--fp-group-check", action="store_true",
                        help="PROBE: --fp-group in odd frames, and a digest of every TA word a frame ('fpgdigest:' lines): a "
                             "freeze scene's frames, grouped and not, the same")
    parser.add_argument("--fp-lean-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --fp-lean's, and with "
                             "--fp-hide-views N the screens not drawn (the bound), each against the baseline (dc_bench.c)")
    parser.add_argument("--fp-lean-parity", action="store_true",
                        help="PROBE: --fp-lean in odd frames only, the cache model's A/B in one binary")
    parser.add_argument("--fp-lean-check", action="store_true",
                        help="PROBE: every lean draw made dry and its staged words digested, then the group drawn the long "
                             "way and its words digested, compared ('halo: fp lean check:' lines; DIFFERENCE on a mismatch)")
    parser.add_argument("--fp-hide-check", action="store_true",
                        help="PROBE (FPH): the game's state digested every 300 ticks (dc_fp_hide_check.c: the units' places, "
                             "health, the weapons' rounds, the players' kills and deaths, the effects and their locations), "
                             "printed as 'halo: fph-state:' lines; run with and without --fp-hide-views, the lines match")
    parser.add_argument("--kept-lazy", action="store_true",
                        help="N105 (tier 1, exact: --kept-lazy-check): a model meshlet's triangles across the near "
                             "plane get clip space for their corners only (each group's span of them), not for every "
                             "vertex of the meshlet (dc_xbox_native.c, model_floor_clip_corners; "
                             "an internal note). On by default since 2026-11-11 (the project plan D97)")
    parser.add_argument("--no-kept-lazy", action="store_true",
                        help="BISECTING: --kept-lazy off (on by default since 2026-11-11: N105, the objects line "
                             "-0.63 and -0.50 at CTF 4p on Damnation and Blood Gulch, dcload; the project plan D97)")
    parser.add_argument("--kept-lazy-check", action="store_true",
                        help="PROBE with --kept-lazy: the whole meshlet's clip space made too and each corner's bytes "
                             "compared (kept-lazy: DIFFERENCE)")
    parser.add_argument("--kept-lazy-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --kept-lazy's alone (a baseline, it, the closing "
                             "baseline) (dc_bench.c)")
    parser.add_argument("--near-corners", action="store_true",
                        help="phase NC1 (tier 1, exact: --near-corners-check): a structure meshlet's triangles across the "
                             "near plane get clip space for their corners only, each position once, not for every "
                             "position of the meshlet (dc_xbox_native.c floor_crossings_clip_space, dc_native.c "
                             "dc_native_transform_int16_list; an internal note). On by default "
                             "since 2026-11-14 (the project plan D152)")
    parser.add_argument("--no-near-corners", action="store_true",
                        help="BISECTING: --near-corners off (on by default since 2026-11-14: Prisoner CTF 4p frame -0.77 "
                             "on the console; the project plan D152)")
    parser.add_argument("--near-corners-check", action="store_true",
                        help="PROBE: --near-corners on in odd frames; each corner's 32 bytes against the whole batch's "
                             "('near corners:' lines, DIFFERENCE on a mismatch) and the structure's TA words a frame by "
                             "every sender ('sdigest:' lines: a freeze scene's are all the same)")
    parser.add_argument("--near-corners-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --near-corners's alone (a baseline, it, the closing "
                             "baseline) (dc_bench.c)")
    parser.add_argument("--crossings-kernel", action="store_true",
                        help="phase NC2 (tier 1, exact: --crossings-kernel-check): a structure meshlet's kept triangles "
                             "across the near plane have their verdict, clip and screen made once after the keep, and "
                             "each pass's coordinates and colours made from those, not each crossing clipped again in "
                             "every pass (dc_native.c dc_native_crossings_make, dc_floor_kernel_sh4.S "
                             "dc_fk_crossings_emit; an internal note section 4). On by default since "
                             "2026-11-15 (the project plan D159)")
    parser.add_argument("--no-crossings-kernel", action="store_true",
                        help="BISECTING: --crossings-kernel off (on by default since 2026-11-15: Prisoner CTF 4p "
                             "structure -0.8 to -1.0 on the console; the project plan D159)")
    parser.add_argument("--crossings-kernel-check", action="store_true",
                        help="PROBE: --crossings-kernel on in odd frames; the structure's TA words a frame by every "
                             "sender ('sdigest:' lines: a freeze scene's are all the same)")
    parser.add_argument("--crossings-kernel-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --crossings-kernel's alone (a baseline, it, the "
                             "closing baseline) (dc_bench.c)")
    parser.add_argument("--portal-hulls-kernel", action="store_true",
                        help="phase VH (tier 1, exact: --visibility-kernel-check): the portal walk's loop over a "
                             "cluster's links and the portal hulls it makes in assembly (dc_visibility_sh4.S "
                             "dc_vh_scan; an internal note section 5). On by default since 2026-11-15 "
                             "(the project plan D163)")
    parser.add_argument("--no-portal-hulls-kernel", action="store_true",
                        help="BISECTING: --portal-hulls-kernel off (on by default since 2026-11-15: Carousel CTF 4p "
                             "frame -1.2, Boarding Action CTF 4p preparation -0.9 on the console; the project plan D163)")
    parser.add_argument("--visibility-prune", action="store_true",
                        help="phase VP (tier 1, exact: --visibility-kernel-check): a cluster reached with a region "
                             "inside one it was already entered with this view is not walked again (dc_visibility.c)")
    parser.add_argument("--portal-kernel-ab", action="store_true",
                        help="with --ab: the A/B program's windows are VH's and VP's (a baseline, VH, VH and VP, the "
                             "closing baseline) (dc_bench.c)")
    parser.add_argument("--bounds-walk", action="store_true",
                        help="phase BW (G4's W1, tier 1: its clusters and rectangles contain the path walk's, "
                             "--bounds-walk-check): the portal walk keeps one clip rectangle a cluster and scans a "
                             "cluster's links again only when its rectangle grows, on VH's dc_vh_scan (dc_visibility.c; "
                             "an internal note section 3)")
    parser.add_argument("--bounds-walk-check", action="store_true",
                        help="phase BW's check: on every view the path walk, then the bounds walk (which is drawn); "
                             "a cluster or rectangle of the first not inside the second is named (\"bounds-walk: "
                             "DIFFERENCE\"), and a count line every 960 walks")
    parser.add_argument("--bounds-walk-ab", action="store_true",
                        help="with --ab: the A/B program's windows are BW's (a baseline, the bounds walk, the closing "
                             "baseline; VH on in all) (dc_bench.c)")
    parser.add_argument("--detail-lazy", action="store_true",
                        help="phases D1 and D3 (tier 1, exact: --detail-lazy-check): the detail map's runs cut first, in "
                             "assembly (dc_fk_detail_cut), marking the positions they take; the detail keys made only for "
                             "those and the kept crossings' corners (dc_fk_detail_keys_list), not for every position of "
                             "the meshlet (an internal note). On by default since 2026-11-14 "
                             "(the project plan D153)")
    parser.add_argument("--no-detail-lazy", action="store_true",
                        help="BISECTING: --detail-lazy off (on by default since 2026-11-14: Blood Gulch CTF 4p structure "
                             "-0.59, Sidewinder -0.71 on the console; the project plan D153)")
    parser.add_argument("--detail-lazy-check", action="store_true",
                        help="PROBE: --detail-lazy on in odd frames; the cut runs and list against the C reference's, every "
                             "key the detail pass reads against the whole kernel's ('detail lazy:' lines) and the "
                             "structure's TA words a frame by every sender ('sdigest:' lines)")
    parser.add_argument("--detail-lazy-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --detail-lazy's alone (a baseline, it, the closing "
                             "baseline) (dc_bench.c)")
    parser.add_argument("--geom-pieces", action="store_true",
                        help="phase G1 (tier 1, exact: --geom-pieces-check): a structure block the converter cut "
                             "into subcluster pieces (--trim-geom-pieces MAPS) drawn by its pieces: a meshlet's shown "
                             "pieces by one surface's bit each in place of its triangles' mask, and where only some "
                             "are shown their positions alone transformed and their strips alone walked "
                             "(dc_xbox_native.c; an internal note). A map without "
                             "the table is drawn as before. On by default since 2026-11-12 (the project plan D115; "
                             "--no-geom-pieces)")
    parser.add_argument("--no-geom-pieces", action="store_true",
                        help="BISECTING: --geom-pieces off (on by default since 2026-11-12: G1, Damnation CTF 4p's "
                             "structure line 27.29 -> 24.02 on the console with DAM1's stand-ins, disc 265; the project plan "
                             "D115)")
    parser.add_argument("--geom-pieces-check", action="store_true",
                        help="PROBE with --geom-pieces: each meshlet's mask made as today and compared, and each "
                             "pieces' walk made again whole and compared (geom-pieces: DIFFERENCE); the counts")
    parser.add_argument("--geom-pieces-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --geom-pieces' alone, on a map converted with "
                             "--trim-geom-pieces (a baseline that reads no table, it, the closing baseline) "
                             "(dc_bench.c)")
    parser.add_argument("--hv", action="store_true",
                        help="phase HV (tier 1: a proven set, the picture the same; ON BY DEFAULT since 2026-11-20, D202's row: "
                             "HV3's check): the map's HVIS section (convert --with hv, an internal note) read at "
                             "load, and a view whose eye is in a baked box passes over each structure meshlet whose bit is clear in "
                             "its cell's set (dc_hv.c, dc_xbox_native.c driver_meshlets). A map with no HVIS draws as today. "
                             "Kept for the commands that name it; --no-hv turns it off")
    parser.add_argument("--no-hv", action="store_true",
                        help="BISECTING: --hv off (the program without dc_hv.c and its bit test)")
    parser.add_argument("--no-hv-clusters", action="store_true",
                        help="BISECTING: --hv-clusters off (on by default with HV since 2026-11-24, the project plan D209)")
    parser.add_argument("--no-hv-decals", action="store_true",
                        help="BISECTING: --hv-decals off (on by default with HV since 2026-11-24, the project plan D209)")
    parser.add_argument("--hv-clusters", action="store_true",
                        help="phase HV4 step 2 (an internal note; tier 1; ON BY DEFAULT with HV since 2026-11-24 (D209): "
                             "console, disc 280, Damnation CTF 4 views frame -2.0; inert on a map without the extras), "
                             "with --hv: C1, the cluster set per cell: a map whose HVIS was converted with --hv-extras clusters "
                             "gives each cell the clusters one of whose portals an eye of the cell can see; the portal walk does "
                             "not enter the others (the camera's own cluster is its start). A map without them draws as today")
    parser.add_argument("--hv-pieces", action="store_true",
                        help="phase HPB (an internal note; tier 1; ON by default since 2026-12-05 (D263, "
                             "the console on base disc 288), wherever --hv and --geom-pieces are; --no-hv-pieces bisects): a map whose HVPS section holds HV's "
                             "sets a bit a G1 piece (convert --with hv,hvp --hv-pieces-cap KB) draws a piece only where its "
                             "meshlet's bit and its own are set (dc_hv.c, dc_xbox_native.c driver_meshlets). The section and "
                             "the views' buffers in the map's arena. A map without HVPS draws as today")
    parser.add_argument("--no-hv-pieces", action="store_true",
                        help="BISECTING (phase HPB, D263): --hv-pieces off (on by default where --hv and --geom-pieces are)")
    parser.add_argument("--hv-open-walk", action="store_true",
                        help="phase HV4 step 5 (VW; an internal note, n125; tier 1; OFF until its console A/B and HV3's "
                             "check), with --hv: a cell the bake marked walk-free (HVIS's walk bit, converted --hv-extras clusters,"
                             "vw) leaves the portal walk out: the cell's clusters among the camera cluster's pvs are rendered each "
                             "with the whole view's rectangle and frustum. A cell that keeps its walk, or a map without the bit, is "
                             "as today")
    parser.add_argument("--hv-decals", action="store_true",
                        help="phase HV4 step 3 (C3a; tier 1; ON BY DEFAULT with HV since 2026-11-24 (D209): console, disc 280, Damnation "
                             "CTF 4 views C1 + C3a frame -2.3 to -2.7; inert on a map without HVIS), with --hv and the native "
                             "decals: a decal notes at its birth the near structure meshlets with a triangle within its radius + "
                             "0.1 (up to 4; else it is always drawn) and is drawn only where one of them has its bit set in the "
                             "view's set. Needs no new data in the map")
    parser.add_argument("--hv4-ab", choices=("clusters", "clusters-decals", "open-walk"), default=None,
                        help="phase HV4, with --ab (and --ab-interleave): the A/B program's windows are the extras of the cell's set, "
                             "side b with the mode's switches on (clusters: C1; clusters-decals: C1 and C3a; open-walk: C1 and VW), "
                             "side a without: a baseline (the null test), it on, it on, a closing null (dc_bench.c; DC_AB5 bits 3, 4, 5, "
                             "7). All three switches are compiled in; HV itself is on in both sides")
    parser.add_argument("--hv-show", action="store_true",
                        help="DEBUG with --hv: each meshlet the set drops (that the game would have drawn) drawn over the "
                             "frame in flat magenta, no depth test, as the view's last structure polygons; the counts line too")
    parser.add_argument("--hv-check", action="store_true",
                        help="phase HV3 (an internal note), with --hv: the frame drawn with the "
                             "sets on, then each meshlet they drop (that the game would have drawn) in flat magenta (255, 0, 255), "
                             "depth-tested against the frame, no depth write, no cull: a magenta pixel is a leak. On the stress "
                             "pictures' frames (MAP-Np-stress-pics) each is told: halo: hv-check: view V eye X Y Z meshlet N ... rect")
    parser.add_argument("--hv-check-equal", action="store_true",
                        help="with --hv-check: the magenta test is nearer than or as near as the frame (greater or equal): a "
                             "dropped meshlet coplanar with a drawn one shows too (the z-fight the drop decides)")
    parser.add_argument("--hv-check-grow", action="store_true",
                        help="with --hv-check: each magenta polygon grown by a pixel (the check's C transform may cover a pixel's edge "
                             "a hair differently from the game's SH-4 kernel)")
    parser.add_argument("--hv-keep-meshlet", type=int, default=None, metavar="N",
                        help="DEBUG with --hv: structure meshlet number N is drawn though its bit is clear (a bisection of a "
                             "pixel the sets change)")
    parser.add_argument("--hv-check-control", action="store_true",
                        help="with --hv-check: the check's positive control: every 11th meshlet dropped as if its bit were clear "
                             "(visible, so magenta must show where it is)")
    parser.add_argument("--hv-counts", action="store_true",
                        help="with --hv: a line every 60 frames, halo: hv: the views in a baked box, the meshlets dropped and "
                             "their vertices (a print is a hitch over dcload: not in a timed window)")
    parser.add_argument("--sky-strip-deck-ab", action="store_true",
                        help="phase BD280 (with --ab FRAMES): the A/B program's windows are the sky's ring strip and cloud deck (D203, "
                             "D204) drawn, on maps converted with both (base disc 280's), against neither, with the closing "
                             "baseline (dc_sky_dome.c, render_sky.c)")
    parser.add_argument("--shield-band-ab", action="store_true",
                        help="phase BD280 (with --ab FRAMES): the A/B program's windows are the band composite (D200) drawn "
                             "against the shield family's stand-in, with the closing baseline (dc_xbox_native.c)")
    parser.add_argument("--water-ripple-ab", action="store_true",
                        help="phase BD280 (with --ab FRAMES): the A/B program's windows are the water's ripple passes (D201) drawn "
                             "against none, with the closing baseline (dc_xbox_native.c)")
    parser.add_argument("--hv-pieces-ab", action="store_true",
                        help="phase HPB, with --ab (and --ab-interleave): the A/B program's windows are --hv-pieces' alone, on "
                             "maps converted --with hv,hvp (HV on in every window; the null test, the piece sets read twice, a "
                             "closing null) (dc_bench.c)")
    parser.add_argument("--hv-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --hv's alone, on a map converted "
                             "--with hv (a baseline that draws every meshlet, it, the closing baseline) (dc_bench.c)")
    parser.add_argument("--far-versions", action="store_true",
                        help="phase BAE (cut tier 2-4; on by default since 2026-11-23, the project plan D182): a map's far versions (convert --trim-far-versions, "
                             "far_versions.py: Boarding Action's ships each merged and re-baked under a tiling pattern) "
                             "drawn in place of what they replace by a view whose eye is in the version's box "
                             "(structure_visibility.c; an internal note). Off: a map with them draws "
                             "its originals, as today")
    parser.add_argument("--no-far-versions", action="store_true",
                        help="BISECTING: --far-versions off (on by default since 2026-11-23: phase BAE2's console A/B on "
                             "disc 280, Boarding Action 4 views: CTF spawn -0.3 ms, stress path -1.9, 2 views -1.0)")
    parser.add_argument("--far-versions-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --far-versions': a baseline "
                             "(the null test with --ab-interleave), it on, it on, it on (dc_bench.c; DC_AB5 bit 29; phase "
                             "BAE2)")
    parser.add_argument("--far-structure", action="store_true",
                        help="phase G1F (cut tier 2-4; off): the map's far structure (convert --trim-far-structure, "
                             "far_versions.apply_zones: each subcluster's own triangles merged, collapsed outward within a "
                             "pixel at its distance and re-baked, one pass) drawn in place of a subcluster's originals by a "
                             "view whose eye is past its zone's distance from the subcluster's box, chosen in the walk "
                             "(structure_visibility.c; an internal note). Off: a map with it draws its "
                             "originals, as today")
    parser.add_argument("--far-structure-scale", type=float, metavar="SCALE",
                        help="with --far-structure: each zone's distance times SCALE (1: the converter's, a pixel)")
    parser.add_argument("--far-structure-min-views", type=int, metavar="N",
                        help="with --far-structure: drawn at N views or more (2: the default)")
    parser.add_argument("--far-pass", action="store_true",
                        help="phase P1 (cut tier 4 at 25-50 wu, 2-3 past 50; off): a structure meshlet wholly past a "
                             "distance (25 wu at 3-4 views, 50 at 2) drawn by its lightmap pass alone, the material colour "
                             "times the base map's mean (convert --trim-base-mean, base_mean.py), its base and detail "
                             "passes left out; hysteresis a meshlet a view (an internal note). A map "
                             "without the means draws as today")
    parser.add_argument("--far-vertex-light", action="store_true",
                        help="P1's equivalent (off; implies --far-pass's distance and hysteresis): a far meshlet keeps its "
                             "base map and is lit at its vertices (convert --trim-vertex-light: each vertex's lightmap "
                             "colour times the material colour in its pad word), its lightmap and detail passes left "
                             "out; since P1K in the floor kernel's emission (dc_fk_emit_lit), fogged by the PVR's vertex "
                             "fog (an internal note); past 25 wu at 2 views too (N114: a 2-view pixel is "
                             "a 4-view pixel's size). Needs the PVR's table fog (D178). "
                             "A map without the words draws as today. On by default since 2026-11-19 with the structure "
                             "driver and the table fog (the project plan D186; --no-far-vertex-light bisects)")
    parser.add_argument("--no-far-vertex-light", action="store_true",
                        help="BISECTING: --far-vertex-light off")
    parser.add_argument("--far-pass-scale", type=float, metavar="SCALE",
                        help="with --far-pass: the distance times SCALE (1: 25 wu at 3-4 views, 50 at 2)")
    parser.add_argument("--far-pass-min-views", type=int, metavar="N",
                        help="with --far-pass: at N views or more (2: the default; 1 takes 50 wu at 1 view)")
    parser.add_argument("--near-by-vertex-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --near-by-vertex's alone (a baseline, it, the "
                             "closing baseline), nothing else of N103's compiled (dc_bench.c)")
    parser.add_argument("--meshlet-boxes-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --meshlet-boxes', "
                             "--near-by-vertex's, --fog-fold-table's and all three, each against the baseline (dc_bench.c)")
    parser.add_argument("--lean-small", action="store_true",
                        help="phase S (tier 1, exact: --lean-small-check's TA digest; a count and cache kind): a plain "
                             "object's draw (no child, widget, effect, transparent or animated part: scenery, "
                             "equipment, floor weapons) by a short path, render_object to the batch's record "
                             "(render_objects.c, models.c, dc_xbox_native.c; an internal note), the "
                             "view's objects in two loops (every lighting, then every draw). On by default since "
                             "2026-11-11 but on the network disc (3.2 KB of heap; the project plan D93)")
    parser.add_argument("--no-lean-small", action="store_true",
                        help="BISECTING: --lean-small off (on by default since 2026-11-11: phase S, CTF 4p about -0.6 "
                             "and the 4-view fight's prep and objects -1.6 to -2.2 on the console over dcload; the project plan "
                             "D93)")
    parser.add_argument("--lean-small-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --lean-small's, against "
                             "the baseline (dc_bench.c)")
    parser.add_argument("--lean-small-check", action="store_true",
                        help="PROBE: --lean-small in odd frames, and a digest of every TA word the floor passes and "
                             "triangles send a frame ('leandigest:' lines): a freeze scene's frames, on and off, the "
                             "same")
    parser.add_argument("--lean-small-parity", action="store_true",
                        help="PROBE: --lean-small in odd frames only, the cache model's A/B in one binary (its "
                             "replay's --warm K --frames 1)")
    parser.add_argument("--lean-units", action="store_true",
                        help="phase G2B's U (tier 1, exact: --lean-units-check; a cache kind): a player without "
                             "camouflage, a vehicle and what they carry (the held weapon, a rider) drawn by S's short "
                             "path (render_object_list to render_model_lean_effect) where render_model's effect is "
                             "none and the shield at rest; widgets and children after it as before (render_objects.c, "
                             "models.c; an internal note). Off")
    parser.add_argument("--lean-units-check", action="store_true",
                        help="PROBE: --lean-units in odd frames, S's lean draw in every frame, on S's check's digest "
                             "(--lean-small-check: 'leandigest:' lines, the TA words a frame, the same on and off in a "
                             "freeze scene), and 'leanunits:' lines with what U took a frame")
    parser.add_argument("--far-antenna-cut", action="store_true",
                        help="phase VL's FV1 (tier 2, a picture for the user; an internal note): an "
                             "object's antenna widget not drawn in a view where the object is under 40 px (a pixel "
                             "wide there); its chain stops updating as an undrawn antenna's does (antenna.c). On by default since "
                             "2026-12-07 (the project plan VL's D row)")
    parser.add_argument("--no-far-antenna-cut", action="store_true",
                        help="BISECTING: --far-antenna-cut off")
    parser.add_argument("--far-transparent-cut", action="store_true",
                        help="phase VL's FV3 (tier 2, a picture for the user): a vehicle's transparent parts (the "
                             "Warthog's lights and windshield) not drawn in a view where the vehicle is under 20 px "
                             "(models.c, render_objects.c). On by default since 2026-12-07 (the project plan VL's D row)")
    parser.add_argument("--no-far-transparent-cut", action="store_true",
                        help="BISECTING: --far-transparent-cut off")
    parser.add_argument("--glyph-cache-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --glyph-cache's alone, "
                             "against today's defaults (N87: the fight, where new characters are converted; dc_bench.c)")
    parser.add_argument("--no-view-tiles-kept", action="store_true",
                        help="BISECTING: --view-tiles-kept off (on by default since 2026-11-10: N87, CTF 4p frame "
                             "-0.68, effects -0.49 on the console over dcload; the project plan D81)")
    parser.add_argument("--view-tiles-kept", action="store_true",
                        help="phase N87 (tier 1, the same arrays): at 3 and 4 views each TA buffer keeps two views' "
                             "tile matrices in its matrix's room and points KOS's render at the one its scene needs, "
                             "in place of writing 480 uncached words to the PVR's RAM each scene (dc_pvr.c "
                             "view_tiles). On by default (the project plan D81)")
    parser.add_argument("--view-tiles-kept-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --view-tiles-kept's, "
                             "against the baseline (dc_bench.c)")
    parser.add_argument("--composite-tile-slot", action="store_true",
                        help="phase WPB's C1 (tier 1, the same arrays; on by default since 2026-11-20: console effects "
                             "about -0.2 ms, frame unchanged, Damnation CTF 4 views; --no-composite-tile-slot): with "
                             "--view-tiles-kept, each TA buffer keeps five tile arrays, not two: D81's two in KOS's "
                             "room and, in 10 KB taken from the end of its TA vertex buffer, two more for views and "
                             "two for texture scenes (D48's composites), so a composite's scene, and the turn of the "
                             "buffers it shifts, no longer make every view write its 480 words again (N108: 0.67 "
                             "model ms at Damnation 4 views) (dc_pvr.c view_tiles; the project plan D199)")
    parser.add_argument("--no-composite-tile-slot", action="store_true",
                        help="BISECTING: --composite-tile-slot off (on by default since 2026-11-20, the project plan D199)")
    parser.add_argument("--composite-tile-slot-check", action="store_true",
                        help="with or without --composite-tile-slot: every kept array the scenes use read back "
                             "against what it would be written as, and the arrays and words written counted, on the "
                             "serial port every 120 frames (slow: a check)")
    parser.add_argument("--composite-tile-slot-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --composite-tile-slot's "
                             "alone, against the baseline (dc_bench.c)")
    parser.add_argument("--transparent-empty-fast", action="store_true",
                        help="small-wins step 22, E7 (OFF until a console A/B confirms it): T0's empty test "
                             "(--transparent-empty) with its corners' clip z and w only (no x, y, reciprocal or copy "
                             "unless the facing test needs them) and each shared vertex of the group transformed "
                             "once; the same verdicts (dc_xbox_native.c)")
    parser.add_argument("--transparent-empty-fast-check", action="store_true",
                        help="PROBE with --transparent-empty-fast: each group also tested the old way and the verdicts "
                             "compared (transparent-empty-fast: DIFFERENCE)")
    parser.add_argument("--occlusion-eight", action="store_true",
                        help="small-wins step 22, O2: a seen object retested one frame in eight, not four "
                             "(render_objects.c OCCLUSION_VISIBLE_INTERVAL); the same picture. On by default since "
                             "2026-11-10 (the project plan D84; --no-occlusion-eight)")
    parser.add_argument("--no-occlusion-eight", action="store_true",
                        help="BISECTING: --occlusion-eight off (on by default since 2026-11-10: O2, prep -0.3 to -0.6 "
                             "at 4 views in two scenes on the console over dcload)")
    parser.add_argument("--collision-descent", action="store_true",
                        help="SW1, N146's CK (tier 1, exact; ON by default since 2026-12-06, the project plan D272; --no-collision-descent bisects): the collision ray "
                             "walk's descent through the bsp's nodes in SH-4 assembly, the walk as a loop "
                             "(collision_bsp.c, dc_bsp_kernel_sh4.S). Exact (N146: 0 of 40,000 walks differ; "
                             "--collision-descent-check compares every walk). Console, N146 probe: BG 4v fight -0.5, "
                             "Carousel -0.8")
    parser.add_argument("--no-collision-descent", action="store_true",
                        help="BISECTING: --collision-descent off (on by default since 2026-12-06: SW1/SW2 confirm, the "
                             "4-view fight BG -0.22, Carousel -0.12 on the console)")
    parser.add_argument("--collision-descent-check", action="store_true",
                        help="--collision-descent, each walk run both ways and compared (a difference prints "
                             "'halo: n146 ck: DIFFERENCE')")
    parser.add_argument("--anim-memo-96", action="store_true",
                        help="AD, N146's AD (tier 1, exact; ON by default since 2026-12-13, the project plan D-next (AD); --no-anim-memo-96 bisects): the tick work's animation "
                             "memo in 96 frame-sized slots (12 sets of 8, frames over 256 bytes to the ring), not 24 slots "
                             "that thrash at 4 players (dc_animation_frame 1.29 ms at 4 views against 0.39 at 2). bss -11.5 KB. "
                             "Console, N146 probe: BG 4v fight -1.3, Carousel -0.4 (dc_animations.c)")
    parser.add_argument("--no-anim-memo-96", action="store_true",
                        help="BISECTING: --anim-memo-96 off (on by default since 2026-12-13: AD, the 4-view fights -0.6..-0.7 on the console, exact)")
    parser.add_argument("--anim-memo-96-check", action="store_true",
                        help="--anim-memo-96, each kept frame compared with a fresh decode (prints 'halo: n146 ad: N kept "
                             "frames compared, D differ' every 20,000)")
    parser.add_argument("--reads-unmarked", action="store_true",
                        help="RU, N182's find (tier 1, exact; ON by default since 2026-12-13, the project plan D-next (RU); --no-reads-unmarked "
                             "bisects): the despawn's drop tracking (dc_despawn.c, drops_track) and the static batch's member check "
                             "(render_objects.c, sb_member_current) read resting objects without setting phase W's touch marks "
                             "(they only read), so a resting item is skipped on its marks, not digested every tick. Exact "
                             "(--touch-check 0 differences). Console, N182 probe: BG 4v fight -0.78, Carousel -0.38, BG 2v -0.47")
    parser.add_argument("--no-reads-unmarked", action="store_true",
                        help="BISECTING: --reads-unmarked off (on by default since 2026-12-13)")
    parser.add_argument("--fade-inline", action="store_true",
                        help="SW1, N155's FI (OFF until a console A/B confirms it): K1's fade inline in the transparent kernel (dc_tk_vertices_fade_inline), not distance_fade called a vertex. Exact (N155: 0 of 317,263 faded vertices differ). Console, N155 probe: Longest 2v fight -0.14")
    parser.add_argument("--fade-inline-check", action="store_true",
                        help="--fade-inline, every faded meshlet drawn both ways and compared (a difference prints 'halo: fade-inline check: DIFFERENCE')")
    parser.add_argument("--feature-reject", action="store_true",
                        help="SW1, N155's FT (OFF until a console A/B confirms it): a sphere or cylinder collision feature out of the vector's reach not tested (collision_features.c). Exact (N155: 110,971 of 135,177 skipped, 0 would hit). Console, N155 probe: Longest 2v fight -0.22")
    parser.add_argument("--feature-reject-check", action="store_true",
                        help="--feature-reject, each skipped feature tested too: none may hit ('halo: feature-reject check: DIFFERENCE')")
    parser.add_argument("--fog-lean", action="store_true",
                        help="SW1, N155's FL (OFF until a console A/B confirms it): fog_lazy's kept records 8 bytes (x, y, z), not the vertex's 32. Exact. Console, N155 probe: Chill Out 2v fight -0.09")
    parser.add_argument("--no-sky-lean", action="store_true",
                        help="BISECTING: --sky-lean off (on by default since 2026-12-14, the project plan D-next (LS): console -0.1, effects line lower in 7 of 8 windows)")
    parser.add_argument("--sky-lean", action="store_true",
                        help="SW4's LS (ON by default since 2026-12-14, the project plan D-next (LS); --no-sky-lean bisects; an internal note): the sky dome's and "
                             "cloud deck's triangles judged by their corners' outcodes made once a view, the deck's (u, v) made "
                             "once while their inputs hold (dc_sky_dome.c, dc_sky_clouds.c). The same TA words. Tier 1")
    parser.add_argument("--no-occlusion-ev", action="store_true",
                        help="BISECTING: --occlusion-ev off (on by default since 2026-12-08, the project plan D284: Blood Gulch 4v fight "
                             "-0.66 on the console, prep -0.62; Carousel 0)")
    parser.add_argument("--no-occlusion-ev-2v", action="store_true",
                        help="BISECTING: OEV at 2 views off (on with --occlusion-ev since 2026-12-13, the project plan D-next (OEV2): "
                             "the rule's view count 2 in place of 3, HALO_DC_R2_D284)")
    # (phase OB-TICK, an internal note; N211's three exact tick fixes: dc_tick_wins.h)
    parser.add_argument("--outside-bound", action="store_true",
                        help="phase OB-TICK's OB (N211; tier 1, exact: --resting-check; ON by default since 2026-12-16, --no-outside-bound bisects): the "
                             "resting digest's attached lights read up to the definition's count, the bound the game's own loops "
                             "keep, not every slot (the slots past it hold another object's light: every move of it made a resting "
                             "weapon's digest differ and its update run every tick; dc_resting.c). Needs --resting-skip")
    parser.add_argument("--engine-item-peek", action="store_true",
                        help="phase OB-TICK's GE-L (N211; tier 1, exact; off until the console confirms it): the game engine's per-item "
                             "scan and purge read the items without the touch mark and write only what differs (N107's --touch-peek "
                             "paths for these two sites), and dc_despawn.c's tracked items are found by a table of absolute "
                             "indices, not a linear find (game_engine.c, dc_despawn.c)")
    parser.add_argument("--verify-vectors-out", action="store_true",
                        help="phase OB-TICK's V (N211; tier 1, exact; ON by default since 2026-12-16, --no-verify-vectors-out bisects): biped_verify_object_vectors "
                             "and unit_verify_vectors (36 calls a biped-tick: a test, and a message on failure) out as the assertions "
                             "are (D232)")
    parser.add_argument("--no-outside-bound", action="store_true", help="BISECTING: --outside-bound off (on by default since 2026-12-16)")
    parser.add_argument("--no-verify-vectors-out", action="store_true",
                        help="BISECTING: --verify-vectors-out off (on by default since 2026-12-16)")
    parser.add_argument("--tick-small-wins-ab", action="store_true",
                        help="phase OB-TICK, with --ab FRAMES (and --ab-interleave): OB, GE-L and V as A/B windows in one ELF, side b "
                             "of each window with its fix on (dc_bench.c's table: a null test, each fix, a null, each again, a closing "
                             "null; DC_AB5 bits 3, 4, 5, 7). All three are compiled in")
    parser.add_argument("--tick-small-wins-ab-nulls", action="store_true",
                        help="phase OB-TICK: --tick-small-wins-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--oev2v-ab", action="store_true",
                        help="phase OEV2: OEV at 2 views by A/B window in one ELF (dc_bench.c's table; with --ab FRAMES)")
    parser.add_argument("--oev2v-ab-nulls", action="store_true",
                        help="phase OEV2: --oev2v-ab's layout with every window a null (the windows' places' own bias)")
    parser.add_argument("--occlusion-ev", action="store_true",
                        help="SW4's OEV (AUD's probe 3; ON by default since 2026-12-08, the project plan D284; --no-occlusion-ev bisects): at 3-4 views an object whose "
                             "definition's occlusion tests hid it under 1 in 8 of its last tests is not tested (one frame in 8 it "
                             "is): drawn, the depth test hides it (render_objects.c). Exact in pixels (D273's argument)")
    parser.add_argument("--fov-tan-memo", action="store_true",
                        help="SW1, N113's FOV tanf (OFF until a console A/B confirms it): 1/tangent of half the field of view kept for the last field of view asked (render_cameras.c; 80 calls a frame). Exact. Counted -0.1")
    parser.add_argument("--light-lists-direct", action="store_true",
                        help="SW1, G4's LK (OFF until a console A/B confirms it): the lights' find over the clusters' lists with its callbacks called directly (object_lights.c). The same lights in the same order. Counted -0.2")
    parser.add_argument("--equipment-untested", action="store_true",
                        help="SW2, N164's D1 (tier 1, exact in pixels; OFF by default since 2026-12-13, the project plan D273: dearer at the 4-view CTF spawns than it saves at the fights; --equipment-untested turns it on): loose equipment (grenades, powerups) not "
                             "occlusion-tested at 3-4 views; drawn, the depth test hides it (render_objects.c). Exact in pixels "
                             "(the TA's words differ). Console N164: Blood Gulch 4v fight -0.90, Carousel +0.05, Sidewinder +0.12")
    parser.add_argument("--no-equipment-untested", action="store_true",
                        help="--equipment-untested off (the default since 2026-12-13; kept so older command lines still parse)")
    parser.add_argument("--impact-decals-cut", action="store_true",
                        help="phase BH (an internal note; the user, 2026-12-06: 'No bullet holes, keep blood'; tier 3, off until "
                             "its console A/B): at 3 and 4 views the decals of an impact are not made: a material effect made by a hit on "
                             "any material but a character's (the blood's), and a decal of the burn type (effects.c, material_effects.c). "
                             "Blood, the map's placed decals, decal lives and 1-2 views are unchanged")
    parser.add_argument("--decal-seed-keep", action="store_true",
                        help="phase BH (decals.c): decal_new leaves the local random seed as it found it (implied by --impact-decals-cut: "
                             "the cut then changes the pictures only where decals are); alone, the picture baseline of the cut")
    parser.add_argument("--decal-neutral", action="store_true",
                        help="phase DSQ (an internal note; correctness, tier 1; ON by default): a double multiply "
                             "decal's colour and offset set from its texture's own corner texel (the neutral grey as the 16-bit "
                             "texture holds it, 0x77, 0x88 or 565's 132/130/132), so the neutral comes out at exactly 0.5: no "
                             "square about the bullet holes (dc_decals.c)")
    parser.add_argument("--no-decal-neutral", action="store_true",
                        help="BISECTING: --decal-neutral off (on by default)")
    parser.add_argument("--no-impact-decals-cut", action="store_true",
                        help="BISECTING: --impact-decals-cut off (once it is on by default)")
    parser.add_argument("--static-light-keep", action="store_true",
                        help="SW2, N164's static-light refresh keep (OFF until a console A/B confirms it): a still object's "
                             "lights_prepare_for_object_static answer kept per render state while its bounding sphere, flags, bsp "
                             "and the breakable surfaces' flags are unchanged (render_objects.c). Counted -0.2..-0.35")
    parser.add_argument("--static-light-keep-check", action="store_true",
                        help="--static-light-keep, every kept answer compared with the call's ('halo: static-light-keep check: "
                             "DIFFERENCE')")
    parser.add_argument("--popcount-inline", action="store_true",
                        help="small-wins step 22, P1 (OFF until a console A/B confirms it): the surface masks' bit "
                             "count inline, not libgcc's __popcountsi2 (structure_visibility.c)")
    parser.add_argument("--occlusion-grid-64", action="store_true",
                        help="phase OG (tier 1, exact; ON by default since 2026-11-30 with --occlusion-large; --no-occlusion-grid-64 bisects): the object occlusion test's grid table "
                             "64 slots a view, not 16 (N151: Carousel's 4-view fight evicts 15 objects a frame from 16, each "
                             "evicted object's next test casting every sample's ray again), its slots trimmed so that 64 "
                             "cost what 32 did (16-bit blockers, 38 samples: about +17 KB of heap at 4 views). "
                             "render_objects.c; needs --occlusion-large")
    parser.add_argument("--no-occlusion-grid-64", action="store_true",
                        help="BISECTING: --occlusion-grid-64 off")
    parser.add_argument("--occlusion-grid-64-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --occlusion-grid-64's against "
                             "the baseline (16 slots in use of the 64 allocated), in one ELF (dc_bench.c)")
    parser.add_argument("--small-wins-22-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are small-wins step 22's, "
                             "each on alone against the baseline (dc_bench.c)")
    parser.add_argument("--small-wins-20-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are small-wins step 20's, "
                             "each on alone against the baseline (dc_bench.c)")
    parser.add_argument("--relative-once", action="store_true",
                        help="N75's world blend, as counted (tier 1, the same products): a model's relative node "
                             "matrices (world times default inverse) made once a frame, a later view's draw of the "
                             "same model with the same node matrices taking them (models.c; 8 KB). Off until its "
                             "console A/B")
    parser.add_argument("--matrix-unrolled", action="store_true",
                        help="N100 K1 (tier 1, the same bits): matrix4x3_multiply's loops unrolled and its product kept "
                             "in registers, every element the same operations in the same order (dc_node_kernel_sh4.S). "
                             "On by default since 2026-11-11 (the project plan D94; --no-matrix-unrolled)")
    parser.add_argument("--no-matrix-unrolled", action="store_true",
                        help="BISECTING: --matrix-unrolled off (on by default since 2026-11-11: N100's K1, CTF 4p "
                             "-0.41 on the console over dcload)")
    parser.add_argument("--matrix-unrolled-check", action="store_true",
                        help="PROBE with --matrix-unrolled: every multiply made both ways and compared (matrix-unrolled: "
                             "DIFFERENCE), the original's result kept")
    parser.add_argument("--matrix-unrolled-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B program's windows are --matrix-unrolled's, "
                             "--relative-once's and both, each against the baseline (dc_bench.c)")
    parser.add_argument("--no-small-copies", action="store_true",
                        help="BISECTING: --small-copies off (on by default since 2026-11-09: N72, frame -0.74 on the "
                             "console over dcload)")
    parser.add_argument("--small-copies", action="store_true",
                        help="the maintainer's small wins from N72 (tier 1, the same bytes): the game's memcpy and memset "
                             "of a small constant size inline (__builtin_memcpy, cseries.h), csmemcpy's small "
                             "copies to newlib's straight, not through SH4ZAM's wrapper, and GCC's loop-pattern pass "
                             "off (-fno-tree-loop-distribute-patterns: a small copy or clear loop stays a loop, not a "
                             "call). Off until its console A/B: a build flag, so two ELFs, not an A/B window")
    parser.add_argument("--n72-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are N72's and N75's small wins', "
                             "each on alone against the baseline (dc_bench.c)")
    parser.add_argument("--n76-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are N76's small wins', each on "
                             "alone against the baseline (dc_bench.c)")
    parser.add_argument("--lit-cache", action="store_true",
                        help="N49 F3 (tier 1, exact): N35's lit memo kept from one frame to the next, a still model's "
                             "lit colours copied, not lit again (dc_xbox_native.c; an internal note). "
                             "Off until its console A/B")
    parser.add_argument("--lit-cache-check", action="store_true",
                        help="PROBE with --lit-cache: each kept colour lit again and compared (lit-cache: DIFFERENCE)")
    parser.add_argument("--near-walk-two", action="store_true",
                        help="N51's Deferred (tier 1, the same runs): a model meshlet's walk across the near plane "
                             "with its tests as values, the crossing in a side branch (dc_fk_walk_near_two, "
                             "dc_floor_kernel_sh4.S). Off until its console A/B")
    parser.add_argument("--near-walk-two-check", action="store_true",
                        help="PROBE with --near-walk-two: each walk made by dc_fk_walk_near too and its runs and "
                             "crossings compared (near-walk-two: DIFFERENCE)")
    parser.add_argument("--sphere-walk", action="store_true",
                        help="N58 D (tier 1, exact): collision_bsp_test_sphere's walk for a larger sphere kept, and a "
                             "sphere inside it walked over the kept part of the tree only, in the tree's order "
                             "(collision_bsp.c). Off until its console A/B")
    parser.add_argument("--sphere-walk-check", action="store_true",
                        help="PROBE with --sphere-walk: each answer from the kept walk also made in full and compared "
                             "(sphere-walk: DIFFERENCE)")
    parser.add_argument("--opus-small-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc of an internal note: "
                             "--sphere-walk, --near-walk-two and --lit-cache, each on alone (dc_bench.c)")
    parser.add_argument("--small-wins-7-ab", action="store_true",
                        help="with --ab: the A/B disc of the 2026-11-02 small-wins list: each candidate on alone "
                             "(dc_bench.c); use --ab-interleave for a scene that moves")
    parser.add_argument("--fk-two-in-flight", action="store_true",
                        help="phase N51 (N46's find): the floor kernels' loops with two vertices in flight, the same "
                             "bits (dc_floor_kernel_sh4.S; so far a model's plain and near transforms); off until its "
                             "console A/B")
    parser.add_argument("--fk-two-in-flight-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --fk-two-in-flight: a baseline, it on, a baseline, "
                             "it on, a baseline (dc_bench.c)")
    parser.add_argument("--fp-facing", action="store_true",
                        help="phase N61's F1 (cut tier 1): on a map converted with --trim-fp-facing, a first-person "
                             "meshlet the converter marks as facing away from the eye's usual place left "
                             "untransformed when every triangle faces away (dc_xbox_native.c); off until its "
                             "console A/B")
    parser.add_argument("--fp-facing-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --fp-facing: a baseline, it on, a baseline, it on, "
                             "a baseline (dc_bench.c)")
    parser.add_argument("--fp-facing-check", action="store_true",
                        help="CHECK: --fp-facing's test made on every marked meshlet, which is drawn anyway; tells "
                             "of one it would leave out that draws something (counts on the serial port)")
    parser.add_argument("--fp-dark", action="store_true",
                        help="phase FP1 (cut tier 1): on a map converted with --trim-fp-dark, a first-person meshlet "
                             "the converter proves draws nothing in the state animation playing (facing away, or "
                             "beyond the view, in every pose it can have) left out before its transform, while the "
                             "pose is that animation alone (first_person_weapons.c, dc_xbox_native.c); on by "
                             "default since 2026-11-12 (disc 265), --no-fp-dark bisects")
    parser.add_argument("--no-fp-dark", action="store_true",
                        help="BISECTING: --fp-dark off (on by default since 2026-11-12: phase FP1, the project plan D116; the "
                             "trim argument --trim-fp-dark leaves the tables in the maps, unread)")
    parser.add_argument("--fp-dark-check", action="store_true",
                        help="CHECK: --fp-dark's marked meshlets drawn anyway; tells of one the walk draws "
                             "something of (counts on the serial port; the models' routine stays on)")
    parser.add_argument("--fp-baked", action="store_true",
                        help="phase N61, the user's pick (cut tier 2): on a map converted with --trim-fp-baked on, the "
                             "quarter-view first person drawn as its baked shade times a tint a view, no light loop "
                             "(dc_xbox_native.c); on by default since 2026-11-02 (disc 181; --no-fp-baked)")
    parser.add_argument("--no-present-hide", action="store_true",
                        help="BISECTING: --present-hide off (on by default since 2026-11-05: lever W, Blood Gulch CTF 4 views about -2.7 (dcload, 2026-11-05))")
    parser.add_argument("--present-hide", action="store_true",
                        help="phase N67's W (tier 1, exact): a view's preparation that draws nothing (the sky's lens "
                             "flares, the first person's update, the lights, the objects' find, the structure's "
                             "surface lists) before its first draw, the sky's, which waits for the last view's list "
                             "DMA (render.c). Off until its console A/B")
    parser.add_argument("--present-hide-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are --present-hide's: a "
                             "baseline, on, a baseline (dc_bench.c)")
    parser.add_argument("--present-hide-check", action="store_true",
                        help="CHECK, with --present-hide: the preparation before the sky timed a view, and a view "
                             "that drew in it counted (the serial port)")
    parser.add_argument("--fp-baked-ab", action="store_true",
                        help="with --ab (and --ab-interleave), on a map converted with --trim-fp-baked twin: the A/B "
                             "disc's windows draw the quarter-view first person from its baked twins: a baseline, "
                             "baked, a baseline (dc_bench.c)")
    parser.add_argument("--lod-hysteresis", action="store_true",
                        help="the far-scenery task: a model's geometry chosen with hysteresis, finer only above a "
                             "cutoff times 1.15 and coarser only below it times 0.85, each object's last level kept "
                             "a view (models.c); on by default since 2026-11-04, the user's yes (--no-lod-hysteresis)")
    parser.add_argument("--far-cover-ab", action="store_true",
                        help="with --ab (and --ab-interleave), on a map converted with --trim-far-cover twin: the A/B "
                             "disc's windows draw the cover-safe far geometry, the level hysteresis and both, each "
                             "against tier B's far geometry without hysteresis (dc_bench.c, models.c)")
    parser.add_argument("--no-fp-screen", action="store_true",
                        help="BISECTING: --fp-screen off (on by default since 2026-11-05: lever TF, Blood Gulch CTF about -4.6 (dcload, 2026-11-05))")
    parser.add_argument("--fp-screen", action="store_true",
                        help="phase N67's TF: the first person's screen (the rifle's compass, counter and icons) drawn "
                             "from its records: a numeric shader's record keyed by the digit it shows, and a first-person "
                             "piece's second (stencil) pass sent from its first pass's vertices, its set-up skipped "
                             "(rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c); off by default")
    parser.add_argument("--fp-screen-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are --fp-screen: a baseline, it "
                             "on, a baseline (dc_bench.c)")
    parser.add_argument("--no-fp-stencil", action="store_true",
                        help="BISECTING: --fp-stencil off (on by default since 2026-11-05: first person's stencil, Blood Gulch CTF objects about -3 (dcload, 2026-11-05))")
    parser.add_argument("--fp-stencil", action="store_true",
                        help="an internal note part 2: a first-person transparent's two stencil passes "
                             "drawn once, as the Xbox's stencil splits them: the first left out, the second drawn "
                             "everywhere; an effect that does not overdraw the weapon kept off it by depth "
                             "(rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c); off by default")
    parser.add_argument("--fp-stencil-ab", action="store_true",
                        help="with --ab (and --ab-interleave): the A/B disc's windows are --fp-stencil: a baseline, it "
                             "on, a baseline (dc_bench.c)")
    parser.add_argument("--fp-stencil-variant", type=int, choices=(1, 2), default=None,
                        help="with --fp-stencil, the picture page's others: 1 the first pass in the first person's z "
                             "range, depth-tested against the weapon, the second left out; 2 the second left out")
    parser.add_argument("--small-kernels-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are --decals-lazy, --hud-sweep-table and --hud-head-memo: "
                             "a baseline, each, all, a baseline (dc_bench.c)")
    parser.add_argument("--screen-log", action="store_true",
                        help="the serial log on the screen: as it comes until the PVR starts, and when frames stop "
                             "(dreamcast/src/dc_screen_log.c)")
    parser.add_argument("--dcload-console", action="store_true",
                        help="BENCH ONLY, never a play disc's: every line the game writes to the serial port (printf, "
                             "dbglog, its own diagnostics, and each QR code's text as a 'qr: SLOT TEXT' line) is also "
                             "sent to dcload-ip's console when the program runs under it, so dcload_run.py reads the "
                             "bench's numbers without a photo (dc_stub.c; an internal note). Off a dcload-ip run "
                             "it does nothing")
    parser.add_argument("--dcload-stamp", metavar="STAMP", default=None,
                        help="with --dcload-console: the map stamp this program's maps must carry (convert_map/stamp.py's "
                             "text form; dcload_run.py --scene passes it). Each map container the game opens is compared "
                             "with it; a mismatch prints one 'stamp:' line naming what differs and returns to dcload. The "
                             "text is also in the ELF, where dcload_run.py reads it before sending")
    parser.add_argument("--dcload-hang-seconds", type=int, default=15, metavar="N",
                        help="with --dcload-console: the progress watchdog's limit: the frame counter or the game's tick "
                             "counter stopped for N seconds prints a 'hang:' line and leaves for dcload-ip "
                             "(dc_dcload_guard.c; default 15)")
    parser.add_argument("--dcload-host-seconds", type=int, default=15, metavar="N",
                        help="with --dcload-console: a dcload call (a console write, a /pc file) the Mac has not answered in N "
                             "seconds means the host is gone (it slept, dc-tool-ip was killed, a packet was lost): the program "
                             "returns to dcload-ip without another call (dc_dcload_return.c; default 15, 0: off)")
    parser.add_argument("--dcload-boot-seconds", type=int, default=300, metavar="N",
                        help="with --dcload-console: no first frame in N seconds from main() is a hang (default 300: a map's load)")
    parser.add_argument("--dcload-run-cap", type=int, default=0, metavar="SECONDS",
                        help="with --dcload-console: the run cap, from the first frame (default 0: twice the A/B windows' "
                             "length at 0.12 s a frame, 120 s at the least; 600 s for a bench with no windows)")
    parser.add_argument("--dcload-frames", type=int, default=0, metavar="N",
                        help="with --dcload-console: the run ends, back at dcload-ip's idle screen, after N frames "
                             "('done:' line): for a bench with no A/B windows or route, which would run on to the cap "
                             "(dcload_run.py --scene --frames N passes it; default 0: the bench's own end)")
    parser.add_argument("--vram-squeeze", type=int, default=0, metavar="KB",
                        help="TESTING ONLY (off): at the first composite wanted, video memory taken until only KB is free, "
                             "as the console's pool is late in a long game (pvr-mem-fight-1104: 65-71 KB free at frame 944)")
    parser.add_argument("--vmu-read-test", action="store_true",
                        help="CHECK ONLY (off): the saves' read of the VMU (root block, FAT, directory) every second on its own "
                             "thread, so that an unplugged controller lands during a read and the read-retry path runs "
                             "(dc_save_vmu.c; the unplug hang of 2026-11-12). Reads only")
    parser.add_argument("--vmu-safety-test", type=int, default=0, choices=(0, 1, 2), metavar="MODE",
                        help="CHECK ONLY (off; phase PF, the saves' safety): the VMU hidden from the saves for the run's first 20 s "
                             "(the start-up finds none, as the console's B1 was found late), then the writer's first 3 reads of it "
                             "made to fail (its HALO_SAVE files there but not read back): 1, the run changes nothing (the card's "
                             "save must be taken, nothing deleted); 2, the run writes a file of its own at 12 s (the card's save "
                             "must be left alone, nothing written) (dc_save_vmu.c)")
    parser.add_argument("--vmu-save-test", action="store_true",
                        help="CHECK ONLY (off): a save of the VMU every 3 s, 60 times, while the screens update (needs 4 free "
                             "blocks; writes the VMU's flash 120 blocks in all), the longest write and the screens' failed writes "
                             "and waits logged, the newest save read back (dc_save_vmu.c)")
    parser.add_argument("--vmufs-unfixed", action="store_true",
                        help="CHECK ONLY (off): the port's copy of KOS's vmufs.c (dreamcast/third_party/kos-vmufs) without its one "
                             "fix, KOS's own: with --vmu-read-test, the stale-pointer line says FREED")
    parser.add_argument("--dcload-quiet", action="store_true",
                        help="with --dcload-console, FOR A PLAY/FEEL TEST ONLY: nothing the game prints reaches dcload's console "
                             "(every write is a ~40 ms round trip with interrupts off, a hitch); only the guard's own lines "
                             "(its heartbeat, every 30 s, and a hang's report) do. Readings need a log: not for benches")
    parser.add_argument("--dcload-pc-maps", action="store_true",
                        help="TEST ONLY, with --dcload-console: a map file in the program's /pc folder (dc-tool-ip -m DIR: "
                             "DIR/maps/NAME.map, DIR/maps/NAME.dcm) is opened from the Mac in place of the disc's /cd/maps/ "
                             "one, so a converter A/B on one map runs over dcload with no disc (phase MF). The stamp check "
                             "accepts a container from /pc whatever its stamp, says so, and still checks every map from /cd. "
                             "Never in a release or play build (dc_stub.c: halo_dc_scene_file)")
    parser.add_argument("--dcload-no-tick-check", action="store_true",
                        help="with --dcload-console: the watchdog does not require the game's tick to advance (a freeze scene)")
    parser.add_argument("--dcload-hw-watchdog", choices=("manual", "power-on"), metavar="RESET",
                        help="with --dcload-console: also the SH-4's watchdog timer (1.34 s), petted by the guard thread: a hang "
                             "with interrupts off resets the processor (manual or power-on reset). Opt-in: what the console "
                             "does after it is for the console's first run (an internal note)")
    parser.add_argument("--dcload-hang-test", action="store_true",
                        help="with --dcload-console, CHECK ONLY: the game thread hangs at the frame hangtest.txt names "
                             "('KIND FRAME' on /cd or /pc: loop (interrupts on), sleep, ticks (the tick counter stops, frames "
                             "go on), irq (interrupts off: only --dcload-hw-watchdog ends it) or exit (the way back to dcload-ip hangs, "
                             "interrupts off: its own watchdog resets the console, EXH)) to check the guard")
    parser.add_argument("--perf-headless", action="store_true",
                        help="BENCH ONLY, with --dcload-console: the perf overlay's counters and texts without the "
                             "overlay: no band, no QR code drawn, none of their heap (about 207 KB) or video memory; "
                             "each code's text goes to dcload's console as a 'qr: SLOT TEXT' line, which bench.py "
                             "hardware --log reads as a photo's code (dc_perf_overlay.c). Implies --perf-overlay; the "
                             "scene's name gets '-headless', so its records do not mix with a QR run's")
    parser.add_argument("--uncapped", action="store_true",
                        help="BENCH ONLY (bench.py --uncapped names the scene -uncapped and passes --bench-scene): "
                             "--interpolation, the frames between the game's ticks (the game draws only once a tick, "
                             "30 a second, whatever the throttle: with it a frame is as long as its work, at 16.7 ms "
                             "at the least, the 60 Hz display's), so frame_ms reads the true frame under the 30 fps "
                             "cap; ticks a frame go below 1, which the bench reports, and the frame holds the "
                             "interpolation's own work. Never a default, never a play disc's: it needs --bench-scene")
    parser.add_argument("--perf-overlay", action="store_true",
                        help="the bench line on the screen, for a console with no serial cable "
                             "(dreamcast/src/dc_perf_overlay.c)")
    parser.add_argument("--perf-overlay-no-qr", action="store_true",
                        help="with --perf-overlay: the band (the bench lines) drawn, the QR codes not (they are still made, so "
                             "the frames cost what a QR build's do): for a screenshot of the overlay. Off by default")
    parser.add_argument("--fps-overlay", action="store_true",
                        help="the frame rate alone on the screen: the frames a second over the last half second, one "
                             "small number in the top left corner (dreamcast/src/dc_perf_overlay.c; the --playtest "
                             "disc's counter without its game). No QR code, no other lines. For a play disc; off by "
                             "default")
    parser.add_argument("--pvr-wait-whole", action="store_true",
                        help="DIAGNOSTIC: a frame waits for the PVR's last render however long it takes, where KOS "
                             "gives up after 100 ms (dreamcast/src/dc_pvr.c, scene_begin)")
    parser.add_argument("--validate-pvr", action="store_true",
                        help="check each vertex sent to the PVR: a finite position, a positive depth "
                             "(dreamcast/src/dc_pvr.c, validate; the size checks are always on)")
    parser.add_argument("--status", action="store_true",
                        help="print the game's map and clock every 10 s (dreamcast/src/dc_status.c)")
    parser.add_argument("--no-vblank-callback", action="store_true",
                        help="DIAGNOSTIC: Direct3D's vertical blank thread calls no game handler")
    parser.add_argument("--trace-frame", type=int, default=0,
                        help="log the draws of frame N: programs, combiners, vertices (dreamcast/src/dc_xbox_pvr.c)")
    parser.add_argument("--test-flash", action="store_true",
                        help="DIAGNOSTIC: a red lighten screen flash, as a hit makes, from frame 300 to 600 "
                             "(rasterizer_xbox_screen_effect.c)")
    parser.add_argument("--test-gallery", metavar="PLAN",
                        help="DIAGNOSTIC (with --test-weapon): the first-person weapon gallery's states: PLAN is "
                             "NAME:TRIGGER:ZOOM:TICKS,... from frame 150; each phase holds the right trigger "
                             "(TRIGGER 1), pulses the zoom button at its start (ZOOM 1) and runs TICKS game ticks, "
                             "then stops the game's time for a screenshot (dc_game_test.c; bench.py gallery scenes)")
    parser.add_argument("--test-weapon", metavar="NAME",
                        help="DIAGNOSTIC: from frame 90 the first player holds the first weapon in the world whose "
                             "tag's name holds NAME (dc_game_test.c; cheat_all_weapons puts them by the player)")
    parser.add_argument("--test-weapon-every", metavar="NAME",
                        help="DIAGNOSTIC (phase N108, the held needler's scenes): from frame 90 every local player "
                             "holds a new weapon of the first weapon tag whose name holds NAME (underscores for spaces), "
                             "its current weapon dropped and deleted (dc_game_test.c)")
    parser.add_argument("--test-powerups", nargs="?", type=float, const=3.0, metavar="UNITS",
                        help="DIAGNOSTIC: at frame 150 the equipment on the floor (the powerups) in a row UNITS (3) "
                             "before the first player (dc_game_test.c); with --playtest, the game's own")
    parser.add_argument("--test-fight", nargs="?", type=int, const=1, choices=(1, 2), metavar="KIND",
                        help="PROBE (phase N40): from the game's tick 240 the local players fight each other on a "
                             "ring in the map's middle, by the game's clock (dc_game_test.c); 2: the same walk and "
                             "aim, nothing fired (the control). Never a play disc's")
    parser.add_argument("--test-fight-at-spawn", action="store_true",
                        help="PROBE (phase N43): with --test-fight, the ring on the first local player's place at "
                             "tick 240 in place of Blood Gulch's middle (any map; dc_game_test.c)")
    parser.add_argument("--test-spawn-seed", type=lambda text: int(text, 0), metavar="N",
                        help="BENCH ONLY (never a play disc's; bench.py puts it on every CTF and fight scene): the game's "
                             "global random seed set to a function of N, the player and the game time before each "
                             "starting-location pick (game/players.c), so a scene's players start at the same places "
                             "whatever the map's objects or the build's timing (without it the picks follow every "
                             "earlier draw: the swaying trees', the updates')")
    parser.add_argument("--test-fight-at", metavar="X,Y,Z",
                        help="PROBE (phase MX, the map census), with --test-fight: the ring's centre at X,Y on the "
                             "floor below Z + 1.5 in place of Blood Gulch's middle (dc_game_test.c)")
    parser.add_argument("--test-map-loop", type=int, default=0, metavar="ROUNDS",
                        help="CHECK (phase TB): with --playtest, ROUNDS times through the 13 multiplayer maps by the "
                             "playtest's next map, about 8 s on each, and the menus (ui.map) between rounds; then "
                             "\"halo: map loop: done\" (dc_game_test.c). Never a play disc's")
    parser.add_argument("--test-fight-solo", action="store_true",
                        help="PROBE (phase N56): with --test-fight 1, a player with nobody to fight fires (and throws) "
                             "at the ground 6 units ahead on the fight's rhythm: the 1-player fight (dc_game_test.c)")
    parser.add_argument("--test-fight-one-tick", action="store_true",
                        help="PROBE (phase N56): with --test-fight, one tick a frame in place of two (main.c): the "
                             "1-view frame's own, under 33.3 ms")
    parser.add_argument("--test-census", action="store_true",
                        help="PROBE (phase N109, the worst cases): from frame 300 every local player goes through the "
                             "census's phases, 180 frames each: each weapon held, fired and zoomed, the grenades, the "
                             "powerups, the flashlight, a hit, a teleport's jump, a ring, Blood Gulch's vehicles, the ball and flag "
                             "(dc_game_test.c; bench.py's -census scenes). Never a play disc's")
    parser.add_argument("--data-sets", type=lambda v: Path(v).resolve(), metavar="FILE",
                        help="PROBE (phase N137), never a play build: the hot static objects FILE names at the operand "
                             "cache's sets it gives (a 16 KB aligned block first in .bss, its gaps unfilled), and the "
                             "game's stack top at its STACK phase (dc_main.c): the data layout's console A/B")
    parser.add_argument("--probe-define", action="append", default=[], metavar="NAME",
                        help="PROBE (phase DUDP), never a play build: -DNAME=1 for the game and the platform, a "
                             "measurement's switch with no build.py option of its own (repeatable)")
    parser.add_argument("--test-fight-two-ticks", action="store_true",
                        help="PROBE (phase FL, with --test-fight): two ticks a frame at every view count, as phase N40 "
                             "pinned it (main.c). Without it the fight's frame is the 1- and 2-view fight targets' "
                             "(37, 40 and 50 ms: 1.11, 1.2 and 1.5 ticks a frame at 1, 2 and 3-4 views)")
    parser.add_argument("--test-fight-walkin", action="store_true",
                        help="PROBE (phase FL, with --test-fight): phase N40's fight, each player walking in on its nearest "
                             "enemy and the melee when close. Without it the players hold the ring's distance (a slot "
                             "4.2 units from the next, 6 from the opposite) and strafe, no melee, the same on every map")
    parser.add_argument("--test-fight-yaw", type=float, default=0.0, metavar="DEGREES",
                        help="PROBE (phase FL, with --test-fight): the fight's formation turned by DEGREES from phase N40's "
                             "(dc_game_test.c; the map's, dreamcast/bench/fight_spots.json)")
    parser.add_argument("--test-fight-respawn", type=int, default=None, metavar="TICKS",
                        help="PROBE (phase FL, with --test-fight): the ticks a dead local player waits to respawn, the same "
                             "on every map (default 30, 1 s: the death camera is still and almost free to draw, so the "
                             "game's own wait of 150 ticks and up left some maps' views on it for most of the window); "
                             "0 leaves the game's own wait")
    parser.add_argument("--test-fight-rect", action="store_true",
                        help="PROBE (phase FL, with --test-fight): the four slots on a hall-shaped rectangle, 6 along the "
                             "hall (its direction --test-fight-yaw) by 3 across, in place of the ring")
    parser.add_argument("--bench-loadout", default=None, metavar="NAME",
                        help="BENCH ONLY (phase FL; bench.py puts 'default' on every CTF, game type, fight and stress "
                             "scene): every player's weapons and grenades at each spawn and respawn are the loadout's, "
                             "whatever the map's starting profile or the game type give (game_engine.c): default (the "
                             "assault rifle, the pistol, 2 frag, no plasma), shotgun, sniper, rockets, plasma, needler. "
                             "A map without a weapon of it says so ('halo: LOADOUT:', a strict failure) and stops. Never "
                             "a shipping or play build's (not with --one-program)")
    parser.add_argument("--no-bench-loadout", dest="bench_loadout", action="store_const", const=None,
                        help="BENCH ONLY (phase FL): the map's own starting weapons (the last of --bench-loadout and "
                             "this one wins)")
    parser.add_argument("--test-census-only", default="", metavar="NAMES",
                        help="PROBE (phase DUDP) with --test-census: only these phases, in this order (their names, "
                             "comma-separated, repeats allowed), 180 frames each from frame 300: the combat scenes")
    parser.add_argument("--test-turn-hold", type=int, default=0, metavar="FRAME",
                        help="PROBE (phase OT, with --test-turn): the turn stops at FRAME, so that two builds' pictures "
                             "are one frame's (dc_game_test.c)")
    parser.add_argument("--test-turn", action="store_true",
                        help="PROBE (phase N36): from frame 120 each local player's view turns, 30 degrees a second "
                             "(dc_game_test.c): the item census's views in motion")
    parser.add_argument("--probe-skip-resting-items", action="store_true",
                        help="PROBE (phase N37), never a play build: the items lying at rest are not updated at all "
                             "(objects.c), to size their share of the tick under the model. Not exact")
    parser.add_argument("--probe-skip-scenery", action="store_true",
                        help="PROBE (phase N37), never a play build: scenery and sound scenery are not updated at all "
                             "(objects.c), to size their share of the tick under the model. Not exact")
    parser.add_argument("--probe-skip-resting-vehicles", action="store_true",
                        help="PROBE (phase N37), never a play build: the vehicles at rest are not updated at all "
                             "(objects.c), to size their share of the tick under the model. Not exact")
    parser.add_argument("--resting-skip", action="store_true",
                        help="phase N39 (N37's find 3): an object at rest (an item or equipment lying still, scenery) "
                             "whose last update left its state as it found it, and which nothing has touched since, is "
                             "not updated again; with it the discarded 'ground point' lookup of a resting item goes "
                             "(dc_resting.c, objects.c, items.c, object_lights.c). Exact to the byte. Off by default")
    parser.add_argument("--no-resting-skip", action="store_true",
                        help="BISECTING: --resting-skip off (on by default since 2026-11-01: disc 153, CTF 4 views, "
                             "the three together -6.68 ms)")
    parser.add_argument("--no-dark-lights-skip", action="store_true",
                        help="BISECTING: --dark-lights-skip off (on by default since 2026-11-01: disc 153)")
    parser.add_argument("--no-unit-illumination-skip", action="store_true",
                        help="BISECTING: --unit-illumination-skip off (on by default since 2026-11-01: disc 153)")
    parser.add_argument("--resting-check", action="store_true",
                        help="with --resting-skip: an object the skip would leave is updated anyway, and the whole "
                             "game state, the random seed and the lights' tables are compared with what they were "
                             "before; the bench line says 'resting: check compared= differs='. Slow; never a play disc")
    parser.add_argument("--resting-fixtures", action="store_true",
                        help="phase N107: light fixtures and controls join --resting-skip (their update reads the block, "
                             "the definition and the device's two groups, which the digest holds: devices.c, "
                             "dc_resting.c). Exact; --resting-check proves it. Off by default")
    parser.add_argument("--touch-peek", action="store_true",
                        help="PROBE (phase N107, with --touch-census): the readers audited as reading only (the "
                             "collision tests' visit mark, objects_in_sphere, the game engine's item purge and walk, "
                             "the lights' render) look objects up without the mark. Never a play build on its own: "
                             "--touch-marks implies it (its readers)")
    parser.add_argument("--touch-marks", action="store_true",
                        help="phase W (N107's design): every object getter marks the object touched; a resting object "
                             "no getter reached since its record is skipped without the digest of its block (the rest "
                             "of what the digest holds compared by a digest of its own); audited readers look objects "
                             "up without the mark (objects.h, object_peek; dc_resting.c). Exact; --touch-check proves "
                             "it. Works in --resting-skip. On by default since 2026-11-12 (the project plan D102; --no-touch-marks)")
    parser.add_argument("--no-touch-marks", action="store_true",
                        help="BISECTING: --touch-marks off (on by default since 2026-11-12: phase W, Damnation CTF 4p "
                             "frame -0.98, tick -1.00 on the console over dcload; the project plan D102)")
    parser.add_argument("--touch-check", action="store_true",
                        help="with --touch-marks (implied): at every skip the marks prove, the digest is made anyway "
                             "and must be the record's; a difference stops the run ('halo: touch-check: FAILED'); the "
                             "bench line says 'resting: touch-check checked=N'")
    parser.add_argument("--touch-backoff", action="store_true",
                        help="phase W2: an object whose updates did not leave it at rest 4 times running is not "
                             "digested for its next 8 updates, which are made as without the skip (dc_resting.c). "
                             "Exact. On by default since 2026-12-04 with the marks (the project plan D256; --no-touch-backoff)")
    parser.add_argument("--no-touch-backoff", action="store_true",
                        help="BISECTING: --touch-backoff off (on by default since 2026-12-04: phase N162, the 4-view fight "
                             "-0.85 Blood Gulch, -0.51 Carousel, the 2-view -0.69 on the console; the project plan D256)")
    parser.add_argument("--ta-dma-cycle-steal", action="store_true",
                        help="phase N162 (N160's D, tier 1, the same bytes in the same order): the TA lists' DMA (dc_pvr.c's "
                             "segment chain) with the SH-4's DMAC in cycle-steal mode, the bus released "
                             "between 32-byte units, where KOS's pvr_dma_load_ta runs it in burst; a transfer the path "
                             "cannot start goes by KOS's (dc_pvr.c). On by default since 2026-12-04 (the project plan D257; "
                             "--no-ta-dma-cycle-steal)")
    parser.add_argument("--no-ta-dma-cycle-steal", action="store_true",
                        help="BISECTING: --ta-dma-cycle-steal off (on by default since 2026-12-04: phase N162, the 4-view "
                             "fight -0.56 Blood Gulch, -0.35 Carousel, the 2-view -0.24; the project plan D257)")
    parser.add_argument("--touch-marks-ab", action="store_true",
                        help="with --ab: the A/B program's windows are a baseline, --touch-marks, --touch-marks with "
                             "--touch-backoff, the closing baseline (dc_bench.c; the marks are set in every window)")
    parser.add_argument("--vmu-profiler", action="store_true",
                        help="DEV BUILDS ONLY (phase VMU, an internal note): Falco Girgis's VMU "
                             "profiler (dreamcast/third_party/vmu-profiler) on the first VMU's screen, found by the Maple "
                             "function LCD: page 1 the frame rate over 2 s in big figures, the 5%% low (the slowest 5%% of "
                             "the last 10 s) and the worst frame, a mark for any frame over 100 ms; then the bench line's "
                             "figures and the heap, the TA and the draws, cycling. Never in a measuring build: refused with "
                             "--perf-headless and --perf-overlay (dreamcast/src/dc_vmu_profiler.c). Off by default, always")
    parser.add_argument("--vmu-fps-only", action="store_true",
                        help="THE RELEASE DISC'S VMU (phase PLAY, an internal note; the user, "
                             "2026-11-13: \"just keep a simple fps counter on the vmu with a 5%% low in small text\"): "
                             "one fixed screen, the frame rate over 2 s in big figures and the 5%% low beneath it in small "
                             "text. No worst-frame line or mark, no page dots, no cycling, no match-score page. It is "
                             "--vmu-profiler with --vmu-profiler-fps, the page cut down, and --no-vmu-scores "
                             "(dreamcast/src/dc_vmu_profiler.c). Refused with --perf-headless and --perf-overlay")
    parser.add_argument("--bug-report", action="store_true",
                        help="THE BUG REPORT (phase BR1, an internal note; on in the release recipe, "
                             "play_build.py): the record and its QR code (dc_qr.c's alphanumeric mode and workspace), "
                             "and the crash screen on an unhandled exception, a double fault, a KOS panic or assertion, "
                             "the game's halt and a hang (dreamcast/src/dc_bug_report.c). A release stops on the screen; "
                             "any other build logs 'bug-report: KIND URL' and goes on as before. Off by default")
    parser.add_argument("--bug-report-probe", action="store_true",
                        help="PROBE (phase BR1): with --bug-report, a test after 300 frames: an illegal instruction, "
                             "the game's halt, a KOS panic and a hang, each screen held, then a report's code at 3, 4 "
                             "and 5 pixels a module for a phone; the game goes on after. Never in a release")
    parser.add_argument("--bug-report-hold", type=int, default=4, metavar="SECONDS",
                        help="with --bug-report-probe: how long each screen is held (default 4; 20 for a phone)")
    parser.add_argument("--bug-report-hang-seconds", type=int, default=20, metavar="SECONDS",
                        help="with --bug-report: no frame for this long in a game is a hang (default 20)")
    parser.add_argument("--bug-report-url", default="HTTPS://KLANGDC.COM/R/", metavar="PREFIX",
                        help="with --bug-report: the code's prefix, upper case (default: the report host, the user's "
                             "domain, 2026-12-18)")
    parser.add_argument("--release-number", type=int, default=0, metavar="N",
                        help="the release's number, in the bug report's record (0: not a release)")
    parser.add_argument("--release-cut", action="store_true",
                        help="THE RELEASE DISC ONLY (phase REL, an internal note; on in play_build.py "
                             "--release and nowhere else): leaves out the debug and measurement code a disc does not run: the "
                             "game's profile, frame statistics, debug console, cheats' console commands, rasterizer debug "
                             "and profile, telnet and debug keys, and KOS's banner and dcload and framebuffer consoles, "
                             "each with a stand-in for what the game calls (dreamcast/src/dc_release_stubs.c, "
                             "dc_release_kos.c). Heap gained, not time. Every measuring, test, dcload and perf build leaves "
                             "it off, and is built exactly as before. Refused with the switches that read what it leaves "
                             "out (--debug-text, --perf-overlay, --dcload-console)")
    parser.add_argument("--vmu-profiler-fps", action="store_true",
                        help="with --vmu-profiler: the fps page only, no cycling")
    parser.add_argument("--vmu-profiler-ab", action="store_true",
                        help="with --ab: the A/B program's windows are a baseline, the dev profiler on (its frame hook, "
                             "thread and VMU writes), the closing baseline: what a dev build pays. The one build that has "
                             "the profiler beside --perf-headless")
    parser.add_argument("--vmu-scores", action="store_true", default=None,
                        help="phase VMU: each player's match score, kills and deaths on the VMU in the front slot of "
                             "their controller (found by the Maple function LCD, so also behind usb4maple), the teams' "
                             "scores in a team game and the minutes left: updated on a change only, by a thread, never in "
                             "the game loop (dreamcast/src/dc_vmu_scores.c, dc_vmu_scores_game.c). On by default since "
                             "2026-11-12 (the project plan D114) in every build that is not a measuring one (--perf-overlay, "
                             "--perf-headless): the hardware numbers' builds stay as they were")
    parser.add_argument("--no-vmu-scores", action="store_true",
                        help="BISECTING: --vmu-scores off in a build it is on in by default")
    parser.add_argument("--vmu-screen-log", action="store_true",
                        help="CHECK ONLY, with --vmu-profiler or --vmu-scores: every picture sent to a VMU's screen printed "
                             "as a 'vmu-screen: A1 HEX' line (dreamcast/tools/vmu_sheet.py draws them)")
    parser.add_argument("--vmu-scores-ab", action="store_true",
                        help="with --ab: the A/B program's windows are a baseline, the match scores on, the closing "
                             "baseline (dc_bench.c)")
    parser.add_argument("--still-nodes", action="store_true",
                        help="phase N107 N1: a still object's node matrices kept while what they are made of (position, "
                             "forward, up, scale, mirrored; no animation graph, parent or interpolation) is as when they "
                             "were made (objects.c): light fixtures and other devices stand still a whole game. Exact; "
                             "--still-nodes-check proves it. On by default since 2026-11-12 (the project plan D100; --no-still-nodes)")
    parser.add_argument("--no-still-nodes", action="store_true",
                        help="BISECTING: --still-nodes off (on by default since 2026-11-12: N107's N1, Damnation CTF 4p "
                             "frame -1.63, tick -1.40 on the console over dcload; the project plan D100)")
    parser.add_argument("--still-nodes-check", action="store_true",
                        help="with --still-nodes: each kept object's matrices made anyway and its whole block compared; "
                             "'halo: still-nodes: N kept (checked), M differ' (M must be 0)")
    parser.add_argument("--still-nodes-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --still-nodes' alone (a baseline, it, the closing "
                             "baseline) (dc_bench.c)")
    parser.add_argument("--still-fixtures", action="store_true",
                        help="phase FS's FT: a light fixture whose device has settled (power and position at their "
                             "groups' values, nothing moving) and has no function modes runs no type update and no device "
                             "export each tick, only the object's own export (objects.c): they write nothing for it. "
                             "Exact; --still-fixtures-check proves it. On by default since 2026-11-14 (the project plan D133; "
                             "--no-still-fixtures)")
    parser.add_argument("--no-still-fixtures", action="store_true",
                        help="BISECTING: --still-fixtures off")
    parser.add_argument("--still-fixtures-check", action="store_true",
                        help="with --still-fixtures: each skip's short path and the full one run from the same datum and "
                             "compared; 'halo: still-fixtures: N checked, M differ' (M must be 0)")
    parser.add_argument("--still-fixtures-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --still-fixtures' alone (a baseline, it, the "
                             "closing baseline) (dc_bench.c)")
    parser.add_argument("--flare-lights-off", action="store_true",
                        help="phase LDB's LD2: where the views' lens flares are not drawn (2 views and more, D68), an "
                             "object's light whose definition is not dynamic (one made only for its flare) is not made; "
                             "made again when the flares come back (object_lights.c). Exact; --flare-lights-off-check "
                             "proves it. On by default since 2026-11-19 (the project plan D183; --no-flare-lights-off)")
    parser.add_argument("--no-flare-lights-off", action="store_true",
                        help="BISECTING: --flare-lights-off off")
    parser.add_argument("--flare-lights-off-check", action="store_true",
                        help="the lights made anyway and every read of one past the flares' skipped paths counted; "
                             "'halo: flare-lights-off-check: ... reads=N' (N must be 0)")
    parser.add_argument("--held-weapon-flares", action="store_true",
                        help="the held weapons' glows (the maintainer, 2026-11-20; the user: E, the broad rule): where the "
                             "views' lens flares are not drawn (2 views and more, D68), a weapon's flare-only lights "
                             "keep their flares while a unit holds it, drawn in every view as at 1 view (the plasma "
                             "pistol's charge and prongs, the plasma rifle's heat, the needler's); every other flare "
                             "stays cut (object_lights.c, render.c). On by default since 2026-11-20 (the project plan D194; "
                             "--no-held-weapon-flares)")
    parser.add_argument("--no-held-weapon-flares", action="store_true",
                        help="BISECTING: --held-weapon-flares off")
    parser.add_argument("--held-weapon-flares-fp", action="store_true",
                        help="with --held-weapon-flares: C, no light objects: each view's own first-person weapon's "
                             "flare-only attachments drawn as flares in that view only (other views do not see a held "
                             "weapon's glow)")
    parser.add_argument("--held-weapon-flares-markers", action="store_true",
                        help="with --held-weapon-flares: M, no light objects: each view draws its own first-person "
                             "weapon's flare-only attachments as C does and every other held weapon's it sees from that "
                             "weapon's markers (the look of E without its lights' tick and prep; object_lights.c). On by "
                             "default since 2026-11-23 (D194; --no-held-weapon-flares-markers bisects)")
    parser.add_argument("--no-held-weapon-flares-markers", action="store_true",
                        help="BISECTING: --held-weapon-flares-markers off (E: the held weapons' flares by their lights)")
    parser.add_argument("--flares-lean", action="store_true",
                        help="the lens flares' draw made lean (the held weapons' glows' cost, 2026-11-21): a view's run "
                             "of first-person flares tested and drawn in one entry of the first-person weapon's projection "
                             "(each entry rebuilds two frustums), a reflection's texture not set again where it is the "
                             "one set (rasterizer_lights.c), and a 3D sprite's rotation by single-precision cosf and sinf "
                             "in place of double cos and sin (rasterizer_xbox_widgets.c); the same picture. Off")
    parser.add_argument("--no-flares-lean", action="store_true",
                        help="BISECTING: --flares-lean off")
    parser.add_argument("--held-weapon-flares-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --held-weapon-flares' alone (interleaved: a "
                             "baseline, it, in turns) (dc_bench.c)")
    parser.add_argument("--inert-fixtures", action="store_true",
                        help="phase LDB's LD1: a placed light fixture that writes nothing anything reads (no script "
                             "name or device group, one node, no widgets or change colours, shaders and lights that "
                             "read no function of it: device_light_fixtures.c's census) is not updated once its first "
                             "update has run, until something touches it (objects.c). Exact; --inert-fixtures-check "
                             "proves it. On by default since 2026-11-19 (the project plan D184; --no-inert-fixtures)")
    parser.add_argument("--no-inert-fixtures", action="store_true",
                        help="BISECTING: --inert-fixtures off")
    parser.add_argument("--inert-fixtures-check", action="store_true",
                        help="the updates made anyway and what their readers read compared; 'halo: "
                             "inert-fixtures-check: N compared, M differ' (M must be 0)")
    parser.add_argument("--native-fixtures", action="store_true",
                        help="phase LDB's LD3: an inert light fixture drawn as level dressing: its opaque parts a "
                             "member of the static merge's draw (--static-merge), its transparent parts' groups "
                             "submitted from there as render_model_lean submits them (render_objects.c, models.c). "
                             "Off by default")
    parser.add_argument("--light-fixtures-housing", action="store_true",
                        help="phase LN's LN-H (an internal note): LD3 (--native-fixtures) "
                             "with SB's merged draw taking members under a fog screen as the model path draws them "
                             "(model_approximated). On by default since 2026-12-15 (the project plan D-next (LN-H)) where SB and "
                             "--inert-fixtures are on")
    parser.add_argument("--no-light-fixtures-housing", action="store_true",
                        help="BISECTING: LN-H off (and LD3 with it)")
    parser.add_argument("--light-fixtures-native", action="store_true",
                        help="phase LN: LN-H with LN-C, an inert fixture's cone by the view body from its world, normals "
                             "and lengths prepared once (off by default: 0 over LN-H on the console, disc 290)")
    parser.add_argument("--no-light-fixtures-native", action="store_true",
                        help="BISECTING: --light-fixtures-native's cone (LN-C) off")
    parser.add_argument("--light-fixtures-native-check", action="store_true",
                        help="phase LN: --light-fixtures-native with each lean cone's TA words compared with the group "
                             "draw's ('halo: ln check: N cones, M differ'; M must be 0)")
    parser.add_argument("--light-fixtures-native-no-cone", action="store_true",
                        help="phase LN: LN-H alone (kept for old scenes: --light-fixtures-housing)")
    parser.add_argument("--ln-ab", type=int, default=0, metavar="BITS",
                        help="phase LN, with --ab: one ELF whose A/B windows set LN-H (1) and LN-C (2) (dc_bench.c)")
    parser.add_argument("--ln-ab-nulls", action="store_true",
                        help="phase LN: --ln-ab's layout with every window a null")
    parser.add_argument("--fixture-doubles", action="store_true",
                        help="phase LDB's LD4, with --native-fixtures: of two inert fixtures with the same definition "
                             "at the same place (1 mm, the same angles), the second draws its transparent parts alone "
                             "(the housing is the same pixels). Off by default")
    parser.add_argument("--ldb-ab", type=int, default=0, metavar="STEPS",
                        help="with --ab: the A/B program's windows are phase LDB's steps, built up: 1 LD2, 2 and LD1, "
                             "3 and LD3, 4 and LD4 (dc_bench.c)")
    parser.add_argument("--bounds-first", action="store_true",
                        help="phase N107 (upstream OpenCE c4872c5e and 61fb747b): collision_test_vector passes over "
                             "an object the vector misses, and collision_get_features_in_sphere one out of reach, on the "
                             "bounds cache's packed spheres before marking (reading) it (collisions.c, "
                             "object_bounds_cache.c). Exact: the same tests on the same values. On by default since "
                             "2026-11-12 (the project plan D101; --no-bounds-first)")
    parser.add_argument("--no-bounds-first", action="store_true",
                        help="BISECTING: --bounds-first off (on by default since 2026-11-12: N107's BF, Damnation CTF 4p "
                             "frame -0.33, tick -0.43 on the console over dcload; the project plan D101)")
    parser.add_argument("--bounds-first-ab", action="store_true",
                        help="with --ab: the A/B program's windows are --bounds-first's alone (a baseline, it, the "
                             "closing baseline) (dc_bench.c)")
    parser.add_argument("--bounds-first-check", action="store_true",
                        help="with --bounds-first: every object passed over is tested anyway; 'halo: bounds-first: N "
                             "passed over, M differ' (M must be 0)")
    parser.add_argument("--touch-census", action="store_true",
                        help="PROBE (phase N107): an object at rest reached through a getter since its record or its "
                             "last skip (the digests a mark set by every getter would leave), and the getters' callers, "
                             "printed with each bench line as 'touch:' (dc_resting.c). Never a play build")
    parser.add_argument("--dark-lights-skip", action="store_true",
                        help="phase N39 (N37's find 1): a light the renderer would colour black is not refreshed in "
                             "the light partition (object_lights.c, objects.c). With --resting-check, the lights "
                             "left out are tested again at the render ('wrong=' must be 0). Off by default")
    parser.add_argument("--unit-illumination-skip", action="store_true",
                        help="phase N39 (N37's find 2): the units' ambient and self illumination, read only by "
                             "debug_unit_illumination's print, are not computed (units.c). Off by default")
    parser.add_argument("--unit-vectors-cache", action="store_true",
                        help="phase N39 (small-wins' row 6, the checks that change nothing on good data): a unit whose "
                             "six vectors are those unit_vectors_are_valid last found valid is not tested again "
                             "(units.c; exact: the answer is a function of the vectors). Off by default")
    parser.add_argument("--resting-ab", action="store_true",
                        help="with --ab: the A/B disc's windows are phase N39's: a baseline, --resting-skip, "
                             "--dark-lights-skip, the three together, a closing baseline (five windows: one QR code)")
    parser.add_argument("--sky-look", type=int, default=0, metavar="MODE",
                        help="PROBE (phase N65), never a play disc's: from frame 150 each local player's view held in "
                             "a list of directions, a shot every 90 frames, each view's camera said ('sky look: "
                             "camera shot ...'); MODE 1 the panorama's sweep (12 headings by 7 pitches), 2 the "
                             "picture page's shots, 4 the sky ring's (phase SRB: both bases and the spire, headings 0/180 "
                             "and 90/270); +8 the sky not drawn and the view cleared to a key colour "
                             "(magenta), for the sky's pixels; +32 the sky's moving layers left out (sky_bake.py --clouds); +16 the sky sent at its own depth (perspective-correct "
                             "textures, dc_pvr.c) and its maps held at time 0 (dc_xbox_native.c) (dc_game_test.c, render_sky.c, sky_options.py)")
    parser.add_argument("--sky-parts-skip", type=int, default=0, metavar="MASK",
                        help="PROBE (phase N65), never a play disc's: the native sky's parts whose bit is set are not "
                             "drawn (part k is bit k, in the record's order: the census's 'native sky: part' lines); "
                             "what the sky costs without them, and pictures of the parts kept (dc_xbox_native.c)")
    parser.add_argument("--test-walk", action="store_true",
                        help="PROBE (phase N37): from frame 120 each local player walks forward and turns, 30 "
                             "degrees a second, a quarter turn from the next (dc_game_test.c): the tick census's "
                             "players in motion")
    parser.add_argument("--fight-freeze", type=int, default=0, metavar="TICK",
                        help="PROBE (phase N42, with --test-fight): the game's time stopped at TICK (game_speed 0 "
                             "from the fight's driver: the picture of two runs is the same frame; dc_game_test.c)")
    parser.add_argument("--fight-skip", type=int, default=0, metavar="BITS",
                        help="PROBE (phase N40, with --test-fight): parts of a shot left out, to size each: 1 the "
                             "casings, 2 the muzzle flash's sprites, 4 the smoke, 8 the weapons' lights (kept dark), "
                             "16 the camera's shake, 32 the fight's decals; 64 the casings living a quarter of their "
                             "life (dc_game_test.c). Never a play disc's")
    parser.add_argument("--test-sightline", metavar="PX,PY,PZ,LX,LY,LZ",
                        help="DIAGNOSTIC: at frame 120 the first player put on the floor below the point P facing the "
                             "point L, once (dc_game_test.c): a scene that holds one view in a real game "
                             "(bloodgulch-ctf-sightline). A further six numbers a stop: the player is put there 60 "
                             "frames after the one before (the scenery cull's approach pictures)")
    parser.add_argument("--test-tour", metavar="FILE",
                        help="PROBE (phase MX, the map census), never a play build: from the file's frame every local "
                             "player is put at each of its places in turn, each facing its own way, and each placement's "
                             "frames measured, each view timed apart (dc_game_test.c, dc_bench.c); FILE is "
                             "tools/map_census.py's C table (relative to the tree's root), copied to gen/dc_tour.h")
    parser.add_argument("--test-sightline-all", action="store_true",
                        help="DIAGNOSTIC (phase OTA, with --test-sightline): every local player put at the stop, 1.2 units "
                             "apart (dc_game_test.c): the TA census at a spot in every view")
    parser.add_argument("--test-king-look", action="store_true",
                        help="DIAGNOSTIC: in King of the Hill, at frame 150 each local player on the floor outside "
                             "the hill, facing it (dc_game_test.c): the hill boundary's pictures")
    parser.add_argument("--test-flag-look", type=float, default=0.0, metavar="DISTANCE",
                        help="PROBE (the flag's cost): in capture the flag, at frame 150 each local player DISTANCE "
                             "world units from a flag (0 and 2 the first team's, 1 and 3 the second's), facing it "
                             "(dc_game_test.c)")
    parser.add_argument("--flag-quick", action="store_true",
                        help="the CTF flag's cloth (N62's option 2): its draw's chunk slots by a table, not a walk "
                             "(dc_xbox_native.c, transparent_dynamic_draw), and its vertices packed without the "
                             "game's compressor (flags.c: the normal by single-precision floors). Exact; on by default "
                             "since 2026-11-04 (disc 216; --no-flag-quick)")
    parser.add_argument("--flag-hoist", action="store_true",
                        help="the CTF flag's update (N62's option 3): its point physics and wind scale found once an "
                             "update, and a weather palette's wind definition kept (flags.c, wind.c). Exact; on by "
                             "default since 2026-11-04 (disc 216; --no-flag-hoist)")
    parser.add_argument("--flag-hoist-check", action="store_true",
                        help="with --flag-hoist: the kept values compared with the lookups at every point")
    parser.add_argument("--flag-native", action="store_true",
                        help="the CTF flag's draw (N62's option 1, with --flag-quick): its cloth's vertices and "
                             "triangles made once a frame and copied for each view (flags.c), its triangles sent as "
                             "strips (dc_xbox_native.c). Exact; on by default since 2026-11-04 (disc 216; --no-flag-native)")
    parser.add_argument("--flag-native-check", action="store_true",
                        help="with --flag-native: each view's cloth made again and compared with the kept one, each "
                             "strip unwound and compared with the chunk's triangles")
    parser.add_argument("--flag-ab", action="store_true",
                        help="with --ab: the CTF flag's switches built (--flag-quick, -hoist, -native, -coarse, "
                             "-half-rate) and the A/B disc's windows a baseline, option 2, 2 and 3, 1 and 3, then the "
                             "cuts too, a baseline (DC_AB4 bits 2-5)")
    parser.add_argument("--flag-coarse", action="store_true",
                        help="N62's option 4, a tier 2 cut (the user's yes, 2026-11-03; the project plan section 3): the CTF "
                             "flag's cloth drawn from every other column and row in a view farther than "
                             "--flag-coarse-distance, and in every view at 3 or 4 views (flags.c); on by default since "
                             "2026-11-04 (disc 216; --no-flag-coarse)")
    parser.add_argument("--flag-coarse-distance", type=float, default=8.0, metavar="UNITS",
                        help="with --flag-coarse: a view farther than this from the flag draws its coarse cloth "
                             "(default %(default)s world units)")
    parser.add_argument("--flag-half-rate", action="store_true",
                        help="N62's option 5, a tier 2 cut (the user's yes, 2026-11-03): a CTF flag farther than "
                             "--flag-half-rate-distance from every view that drew it updated every other frame, by "
                             "twice the time (flags.c); on by default since 2026-11-04 (disc 216; --no-flag-half-rate)")
    parser.add_argument("--flag-half-rate-distance", type=float, default=15.0, metavar="UNITS",
                        help="with --flag-half-rate: the distance (default %(default)s world units)")
    # (the flag's switches on by default since 2026-11-04: disc 216, Blood Gulch CTF at 4 views, each view at a flag:
    # frame -18.1 ms with option 2, -21.8 with 2, 3 and 1, -28.6 with the cuts; the project plan D46 and section 3)
    parser.add_argument("--no-flag-quick", action="store_true",
                        help="BISECTING: --flag-quick off, and --flag-native with it (on by default since 2026-11-04)")
    parser.add_argument("--no-flag-hoist", action="store_true",
                        help="BISECTING: --flag-hoist off (on by default since 2026-11-04)")
    parser.add_argument("--no-flag-native", action="store_true",
                        help="BISECTING: --flag-native off (on by default since 2026-11-04)")
    parser.add_argument("--no-flag-coarse", action="store_true",
                        help="BISECTING: --flag-coarse off (on by default since 2026-11-04)")
    parser.add_argument("--flag-coarse-2v", action="store_true",
                        help="with --flag-coarse: the coarse cloth in every view at 2 local players too, as at 3 and 4 "
                             "(flags.c; the project plan D251; user, 2026-12-02: \"Match 4 views first\"); the half-rate rule "
                             "and 1 view unchanged; on by default with --flag-coarse since 2026-12-02 (--no-flag-coarse-2v)")
    parser.add_argument("--no-flag-coarse-2v", action="store_true",
                        help="BISECTING: --flag-coarse-2v off (the coarse cloth at 2 views only beyond "
                             "--flag-coarse-distance, as before)")
    parser.add_argument("--no-equipment-untested-2v", action="store_true",
                        help="BISECTING (phase R2, the project plan D283; user, 2026-12-08): D273, loose equipment not occlusion-tested at 2 views too goes with --equipment-untested (off by default since 2026-12-13); "
                             "this puts the rule back to its 3-4-view range (1 view unchanged either way)")
    parser.add_argument("--no-impact-decals-cut-2v", action="store_true",
                        help="BISECTING (phase R2, the project plan D283; user, 2026-12-08): D274, no bullet holes at 2 views too is on by default with --impact-decals-cut; "
                             "this puts the rule back to its 3-4-view range (1 view unchanged either way)")
    parser.add_argument("--no-particle-thin-2v", action="store_true",
                        help="BISECTING (phase R2, the project plan D283; user, 2026-12-08): D276, particle thinning at 2 views too is on by default with --particle-thin; "
                             "this puts the rule back to its 3-4-view range (1 view unchanged either way)")
    parser.add_argument("--no-body-least-lod-2v", action="store_true",
                        help="BISECTING (phase R2, the project plan D283; user, 2026-12-08): D277, settled bodies at their least level at 2 views too is on by default with --body-least-lod; "
                             "this puts the rule back to its 3-4-view range (1 view unchanged either way)")
    parser.add_argument("--no-model-lights-out-2v", action="store_true",
                        help="BISECTING (phase R2, the project plan D283; user, 2026-12-08): D278, no point light on models at 2 views too is on by default with --model-lights-out; "
                             "this puts the rule back to its 3-4-view range (1 view unchanged either way)")
    parser.add_argument("--no-flag-half-rate", action="store_true",
                        help="BISECTING: --flag-half-rate off (on by default since 2026-11-04)")
    parser.add_argument("--flag-update-kernel", action="store_true",
                        help="phase FL (an internal note): the CTF flag's cloth points updated "
                             "by one loop a flag, the point physics and the wind's per-entry sums made once a flag "
                             "(flags.c, point_physics.c, wind.c). Exact; on by default since 2026-11-14 (disc 267; "
                             "--no-flag-update-kernel)")
    parser.add_argument("--flag-update-kernel-check", action="store_true",
                        help="--flag-update-kernel's check: each update made on a copy by the kernel and on the flag "
                             "by today's loop, their points compared ('flag update kernel check:' lines)")
    parser.add_argument("--flag-draw-native", action="store_true",
                        help="phase FL: the CTF flag's cloth drawn from a record made once a frame (its full grid's "
                             "inputs, each cloth's chunks and strips), each view only its view's sums, transform and "
                             "strips (flags.c, dc_xbox_native.c). Tier 1 (the converter's quantisation); on by default since "
                             "2026-11-14 (disc 267; --no-flag-draw-native)")
    parser.add_argument("--flag-draw-native-check", action="store_true",
                        help="--flag-draw-native's check: each cloth drawn both ways, the TA words each sends "
                             "compared ('flag draw native check:' lines; the cloth drawn twice)")
    # (phase FL's switches on by default since 2026-11-14: disc 267, Boarding Action CTF, both: 2 views -8.57 ms,
    # 4 views -6.70; the project plan D134, D135)
    parser.add_argument("--no-flag-update-kernel", action="store_true",
                        help="BISECTING: --flag-update-kernel off (on by default since 2026-11-14, the project plan D134)")
    parser.add_argument("--no-flag-draw-native", action="store_true",
                        help="BISECTING: --flag-draw-native off (on by default since 2026-11-14, the project plan D135; off "
                             "with --no-flag-quick or --no-flag-native too)")
    parser.add_argument("--flag-fl-ab", action="store_true",
                        help="with --ab: the A/B program's windows are phase FL's: a baseline (the null test with "
                             "--ab-interleave), --flag-update-kernel, --flag-draw-native, both (DC_AB4 bits 6, 7)")
    parser.add_argument("--flag-quick-check", action="store_true",
                        help="with --flag-quick: each slot compared with the walk's, each vertex's bytes with the "
                             "game's compressor's, the differences counted")
    parser.add_argument("--flag-probe", type=int, default=0, metavar="MASK",
                        help="PROBE (the flag's cost, flags.c): 1 the flags' cloth not drawn, 2 not updated after "
                             "its first update, 4 the coarse cloth, 8 not updated before its first draw, 16 no wind or push "
                             "(26: the same pose in every run and build)")
    parser.add_argument("--test-glass-phases", action="store_true",
                        help="DIAGNOSTIC: the glass and shield draws pass by pass, 8 s a phase, labelled on the overlay, "
                             "then again through the sniper's zoom (dc_xbox_native.c): the console's far overshield")
    parser.add_argument("--test-zoom", action="store_true",
                        help="DIAGNOSTIC: the first player switches to the pistol at frame 60 and zooms at frame "
                             "150 (dc_xbox_input.c): the scope's mask")
    parser.add_argument("--autofire", action="store_true",
                        help="DIAGNOSTIC: the first player's trigger held two seconds in four, from frame 120 "
                             "(firing measured on the bench: dreamcast/src/dc_xbox_input.c)")
    parser.add_argument("--test-vehicle", choices=("warthog", "ghost", "scorpion"),
                        help="DIAGNOSTIC: with --autofire, the first player is put in this vehicle at frame 60 and "
                             "drives (forward, turning) from frame 120 (dreamcast/src/dc_game_test.c)")
    parser.add_argument("--test-vehicle-still", action="store_true",
                        help="DIAGNOSTIC (phase OTA): with --test-vehicle, the first player stays parked in the vehicle (no "
                             "driving), so that two builds' worlds are the same frame for frame (dc_xbox_input.c)")
    parser.add_argument("--route", choices=ROUTES,
                        help="the playthrough route through this map: the first player steered along it, every "
                             "frame's time and the worst views kept, the report at its end (bench.py "
                             "SCENE-route; dreamcast/src/dc_game_test.c, dreamcast/src/dc_bench.c)")
    parser.add_argument("--playtest", action="store_true",
                        help="a play-test disc: init.txt's map_name starts the map as a slayer game (its weapons on "
                             "the floor) with a target, a second player with no controller or view, respawned by "
                             "the game (dreamcast/src/dc_game_test.c)")
    parser.add_argument("--playtest-gametype", choices=PLAYTEST_GAMETYPES, default="slayer",
                        help="with --playtest, the game type: slayer, or any other variant the game builds by name "
                             "(capture the flag with its flags and the target on the other team, oddball, king of "
                             "the hill, race ...)")
    parser.add_argument("--frame-cap-66", action="store_true",
                        help="FEEL TEST (phase N11), never a default: each frame is held to four vertical blanks "
                             "(66.7 ms), at every player count; the tick, input and physics are as they are. "
                             "With --playtest, a \"66\" mark beside the frame counter (dc_xbox_pvr.c, "
                             "dc_perf_overlay.c)")
    parser.add_argument("--frame-cap-50", action="store_true",
                        help="FEEL TEST (phase N15), never a default: as --frame-cap-66, each frame held to three "
                             "vertical blanks (50 ms); with --playtest, a \"50\" mark unless --corner-mark")
    parser.add_argument("--corner-mark", type=int, metavar="N",
                        help="FEEL TEST: with --playtest, the number N in the bottom right corner, in place of a "
                             "frame cap's own (phase N15's two discs: the tick's rate)")
    parser.add_argument("--interpolation", action="store_true",
                        help="phase N15, off by default: frames drawn between the game's ticks, as the PC ports "
                             "draw them (render_interpolation.c; dc_xbox_platform.c's halo_interpolation_enabled)")
    parser.add_argument("--tick-15hz-proxy", action="store_true",
                        help="FEEL TEST (phase N15), never a default: the 30 Hz game drawn and played as a 15 Hz one "
                             "would be, at every player count: interpolation on, its snapshots and the players' "
                             "input every second tick (render_interpolation.c, player_queues_new.c); physics stays "
                             "30 Hz")
    parser.add_argument("--test-bots", type=int, metavar="N",
                        help="DIAGNOSTIC: N Spartans more, armed as the first player, from frame 80: walking and "
                             "firing in rows before the camera (a host's other players, measured: "
                             "dreamcast/src/dc_game_test.c)")
    parser.add_argument("--bench-detail", action="store_true",
                        help="the bench line's timers inside draws: environment, models, transparent, sq_wait, "
                             "direct, yield (dreamcast/include/dc_bench.h; about 1 ms of a frame)")
    parser.add_argument("--probe-pixel", metavar="X,Y,FRAME",
                        help="log every triangle of frame FRAME that covers pixel X, Y, with its list, blend, depth "
                             "test and depth there, and the frame's vertices nearer than 1/w 100 (dreamcast/src/dc_pvr.c)")
    parser.add_argument("--stacks", action="store_true",
                        help="report each thread's peak stack use (dreamcast/src/dc_stack.c)")
    parser.add_argument("--no-cd-dma", action="store_true",
                        help="read the disc without its streaming DMA (dreamcast/src/dc_posix.c)")
    parser.add_argument("--watch-vblank", action="store_true",
                        help="report a KOS vertical blank handler written over (dreamcast/src/dc_watch_vblank.c)")
    parser.add_argument("--tag-tail-watch", action="store_true",
                        help="DIAGNOSTIC (phase TK): count the bytes written into the tag cache's unused room between "
                             "the tag data and the BSP while a map is played (dreamcast/src/dc_tag_tail_watch.c)")
    parser.add_argument("--tag-tail-arena", action="store_true",
                        help="phase TB: the tag cache's unused room, between the map's tag data and its BSP, as an arena "
                             "for the blocks whose life is the map's (dreamcast/src/dc_tag_tail.c, "
                             "an internal note); on by default in the multiplayer disc and the network "
                             "programs since 2026-11-16 (the project plan D168)")
    parser.add_argument("--no-tag-tail-arena", action="store_true",
                        help="BISECTING: --tag-tail-arena off (on by default in the multiplayer disc and the network "
                             "programs)")
    parser.add_argument("--pool-shrink", action="store_true",
                        help="phase PS (an internal note): the rasterizer's fixed pools cut to 40%% "
                             "over their worst peaks: its memory pool 96 -> 16 KB, the cloak's deferral buffer 96 -> "
                             "35, unlit vertices 4096 -> 3584, dynamic triangles 16384 -> 10752, model vertices 2048 "
                             "-> 512, debug vertices 1024 -> 0 (about 190-250 KB of heap; a full pool is refused as "
                             "before); on by default in the multiplayer disc and the network programs")
    parser.add_argument("--no-pool-shrink", action="store_true",
                        help="BISECTING: --pool-shrink off (on by default in the multiplayer disc and the network "
                             "programs)")
    parser.add_argument("--campaign-pools", action="store_true",
                        help="phase CM2 (an internal note, the campaign disc only): the game "
                             "state's pools sized to the campaign's peaks (halo_port_capacity.h, HALO_DC_CAMPAIGN_POOLS): "
                             "props 512, particles 512, contrail points 512, lights 512, looping sounds 384, decals 1024, "
                             "hs threads 192, glow particles 128; the game state shrinks by what they free and the heap "
                             "and the tag cache's piece have it. On by default in the campaign disc")
    parser.add_argument("--no-campaign-pools", action="store_true",
                        help="BISECTING: --campaign-pools off (on by default in the campaign disc)")
    parser.add_argument("--campaign-path-state", action="store_true",
                        help="phase CM2 (the campaign disc only): the AI's path search keeps one 82 KB path state on the "
                             "stack where it held two (the firing position's evaluation uses its area's state as the "
                             "target's, and the nearby search uses it too), and path_state_new clears the header and the "
                             "hash table, not all of it (exact). On by default in the campaign disc")
    parser.add_argument("--no-campaign-path-state", action="store_true",
                        help="BISECTING: --campaign-path-state off (on by default in the campaign disc)")
    parser.add_argument("--ai-debug-out", action="store_true",
                        help="phase CM2 (the campaign disc only): ai_debug's 512 actor records (32 KB of heap, written and "
                             "never read) are not made. On by default in the campaign disc")
    parser.add_argument("--no-ai-debug-out", action="store_true",
                        help="BISECTING: --ai-debug-out off (on by default in the campaign disc)")
    parser.add_argument("--campaign-bsp-forget", action="store_true",
                        help="phase CM4-F (the campaign disc only; an internal note): the "
                             "renderer's caches keyed by the BSP (the structure masks, walk-kept's store, the meshlet "
                             "boxes, HV, the structure list's records, the compact blockers) are forgotten when a BSP "
                             "unloads (scenario_structure_bsp_unload), not only when the map closes. On by default in "
                             "the campaign disc")
    parser.add_argument("--no-campaign-bsp-forget", action="store_true",
                        help="BISECTING: --campaign-bsp-forget off (on by default in the campaign disc)")
    # (phase CM4-V, D-CM4V: the campaign program at one view, four levers, each on by default in the campaign disc)
    parser.add_argument("--campaign-occlusion-views", action="store_true",
                        help="phase CM4-V's C1 (the campaign disc only; an internal note): the "
                             "object occlusion tables (the small and OG's grid-64 tables) made for the game's local "
                             "players, as the one program's are (D132), not for 4 views: a quarter at 1 view. On by "
                             "default in the campaign disc")
    parser.add_argument("--no-campaign-occlusion-views", action="store_true",
                        help="BISECTING: --campaign-occlusion-views off (on by default in the campaign disc)")
    parser.add_argument("--campaign-sky-views", action="store_true",
                        help="phase CM4-V's C2 (the campaign disc only): the hidden sky's slots made for the game's "
                             "local players, not 4 views (13 -> 3.3 KB at 1 view). On by default in the campaign disc")
    parser.add_argument("--no-campaign-sky-views", action="store_true",
                        help="BISECTING: --campaign-sky-views off (on by default in the campaign disc)")
    parser.add_argument("--campaign-walk-kept-small", action="store_true",
                        help="phase CM4-V's C3 (the campaign disc only): walk-kept's small store (38 KB) in place of "
                             "D173's big one (79 KB, sized for Sidewinder's 4 views): --no-walk-kept-big in the campaign "
                             "disc. On by default there")
    parser.add_argument("--no-campaign-walk-kept-small", action="store_true",
                        help="BISECTING: --campaign-walk-kept-small off (the big store, as --walk-kept-big is by default "
                             "elsewhere)")
    parser.add_argument("--campaign-portal-inplace", action="store_true",
                        help="phase CM4-V's C4 (the campaign disc only): the visibility kernel reads a portal's points "
                             "from the tag where they lie, not from a copy (dc_visibility.c, dc_visibility_sh4.S; 12 "
                             "bytes a point, 22 KB at b30). On by default in the campaign disc")
    parser.add_argument("--no-campaign-portal-inplace", action="store_true",
                        help="BISECTING: --campaign-portal-inplace off (on by default in the campaign disc)")
    parser.add_argument("--campaign-surface-masks", action="store_true",
                        help="phase CM4-M (the campaign disc only; an internal note): the "
                             "subclusters' surface masks are read where the campaign conversion wrote them (convert_map/"
                             "surface_masks.py: each subcluster's surface_indices block holds its masks), not built at "
                             "each BSP's first frame (80-113 KB of heap and a 297-450 KB block asked for, 12-77 ms). A "
                             "BSP the converter did not mark is built as before. On by default in the campaign disc")
    parser.add_argument("--no-campaign-surface-masks", action="store_true",
                        help="BISECTING: --campaign-surface-masks off (on by default in the campaign disc); the maps "
                             "need the converter's --no-campaign-surface-masks in TRIM_ARGS (a masked BSP is no list of "
                             "indices to this build)")
    parser.add_argument("--campaign-th-tables", action="store_true",
                        help="phase CM4-T (the campaign disc only; an internal note): "
                             "the hidden transparent pieces' units, spheres, clusters, triangle counts and panes are read "
                             "in place from the table the campaign conversion writes into the BSP's pathfinding_edges[] "
                             "block (convert_map/th_tables.py), not made at the BSP's first transparent draw, and the "
                             "per-view slots are made for the game's local players, not four (dc_transparent_hidden.c). "
                             "A BSP without the table is made as before. On by default in the campaign disc")
    parser.add_argument("--no-campaign-th-tables", action="store_true",
                        help="BISECTING: --campaign-th-tables off (on by default in the campaign disc)")
    # (phase CM4-L, an internal note: the multiplayer speed caches D1-D8 of
    # an internal note section 4.5, off by default in the campaign disc where they cost under 0.1
    # model ms on the three campaign scenes (CAMPAIGN_CACHES_OFF); --campaign-keep-NAME keeps one, --campaign-keep-caches
    # all of them; the caches' own --no- switches bisect as before)
    parser.add_argument("--campaign-keep-caches", action="store_true",
                        help="phase CM4-L (the campaign disc): every cache of CAMPAIGN_CACHES as the multiplayer program has it")
    for cache_name, cache_what, _no_attr in CAMPAIGN_CACHES:
        parser.add_argument(f"--campaign-keep-{cache_name}", action="store_true",
                            help=f"phase CM4-L (the campaign disc): {cache_what} kept on (off by default in the campaign "
                                 "disc if CAMPAIGN_CACHES_OFF names it)")
    parser.add_argument("--no-fused-kept", action="store_true",
                        help="phase CM4-L (D7): the fused transparent draw's kept words (FUSED_KEPT, 18 KB) not made or "
                             "found: the long path every draw (tier 1, the same words). Off by default in the campaign disc "
                             "where CAMPAIGN_CACHES_OFF says; --campaign-keep-fused-kept keeps it")
    parser.add_argument("--trace-malloc", action="store_true",
                        help="count the heap by caller, less what is freed, and report it (dreamcast/src/dc_malloc_trace.c)")
    parser.add_argument("--heap-strict-selftest", action="store_true",
                        help="SELF-CHECK ONLY: three heap blocks too large to give are asked for at start-up (malloc, the "
                             "game's malloc, GlobalAlloc), so that dc_heap_strict.c's line, and bench.py's strict failure "
                             "on it, are seen. Never a disc's")
    parser.add_argument("--native-selftest", action="store_true",
                        help="compare the native rasterizer kernels with their C references and time them at "
                             "start-up (dreamcast/src/dc_native.c)")
    parser.add_argument("--no-native-models", action="store_true",
                        help="BISECTING: every model goes to the Direct3D device, none to the native path "
                             "(dreamcast/src/dc_xbox_native.c)")
    parser.add_argument("--no-native-environment", action="store_true",
                        help="BISECTING: the structure BSP goes to the Direct3D device, not the native path "
                             "(dreamcast/src/dc_xbox_native.c)")
    parser.add_argument("--no-preload-first-sight", action="store_true",
                        help="BISECTING: --preload-first-sight off (on by default since 2026-11-02, 128 KB of video "
                             "memory left free: discs 161 and 162, Blood Gulch CTF 1 view worst frame 107.7 -> 64.8 "
                             "ms; the project plan D41)")
    parser.add_argument("--no-sprite-cull", action="store_true",
                        help="BISECTING: --sprite-cull off (on by default since 2026-11-02: disc 184 Carousel fight "
                             "frame -2.2 ms, effects -2.7; the project plan D40)")
    parser.add_argument("--no-item-records", action="store_true",
                        help="BISECTING: --item-records off (on by default since 2026-11-02: disc 176 CTF 4 views "
                             "effects -0.99 ms; the project plan D39)")
    parser.add_argument("--no-lights-once", action="store_true",
                        help="BISECTING: --lights-once off (on by default since 2026-11-02: disc 186 Carousel fight "
                             "-3.9 ms, effects -4.0; the project plan D38)")
    parser.add_argument("--no-sphere-memo", action="store_true",
                        help="BISECTING: --sphere-memo off (on by default since 2026-11-02: disc 186 Carousel fight "
                             "-1.5 ms; the project plan D38)")
    parser.add_argument("--no-marker-memo", action="store_true",
                        help="BISECTING: --marker-memo off (on by default since 2026-11-02: disc 186 Carousel fight "
                             "-0.9 ms; the project plan D38)")
    parser.add_argument("--no-occlusion-batch", action="store_true",
                        help="BISECTING: --occlusion-batch off (on by default since 2026-11-02: disc 177 CTF 4 views "
                             "-0.3 ms, disc 178 Boarding Action -0.7; the project plan D37)")
    parser.add_argument("--no-material-slot", action="store_true",
                        help="BISECTING: --material-slot off (on by default since 2026-11-02: disc 178 Boarding "
                             "Action, structure -2.0 ms; the project plan D37)")
    parser.add_argument("--no-digest-prefetch", action="store_true",
                        help="BISECTING: --digest-prefetch off (on by default since 2026-11-02: disc 177 CTF 4 views "
                             "-0.5 ms, disc 178 -0.1; the project plan D37)")
    parser.add_argument("--no-transparent-hidden", action="store_true",
                        help="BISECTING: --transparent-hidden off (on by default since 2026-11-02, both stages and the "
                             "self-gating: discs 189 Carousel 4 views frame -11.1 ms, 190 Damnation -6.4; the project plan D42; "
                             "--no-transparent-hidden-gate takes the gating off alone)")
    parser.add_argument("--no-lod-hysteresis", action="store_true",
                        help="BISECTING: --lod-hysteresis off (on by default since 2026-11-04: the far-scenery task, "
                             "the user's yes)")
    parser.add_argument("--no-fp-baked", action="store_true",
                        help="BISECTING: --fp-baked off (on by default since 2026-11-02: disc 181, CTF 4 views frame "
                             "-3.40 ms, objects -2.20; the project plan D36). Goes with the converter's --trim-fp-baked off "
                             "(TRIM_ARGS_EXTRA): a map converted with the bake needs the switch")
    parser.add_argument("--no-native-transparent-structure", action="store_true",
                        help="BISECTING: --native-transparent-structure off (on by default since 2026-11-02: discs 182 "
                             "and 183, Carousel 4 views -7.50 ms, Damnation -4.96)")
    parser.add_argument("--no-native-transparent", action="store_true",
                        help="BISECTING: the transparent shaders' model geometry goes to the Direct3D device, not "
                             "the native path (dreamcast/src/dc_xbox_native.c)")
    parser.add_argument("--no-input", action="store_true",
                        help="the controllers stay connected but read no buttons or sticks (dreamcast/src/"
                             "dc_xbox_input.c): the bench's scenes, which keys typed while Flycast has the focus "
                             "would otherwise move")
    parser.add_argument("--log-input", action="store_true",
                        help="DIAGNOSTIC: log each port's controller and the gamepad made of it when either "
                             "changes, and the game's controls and view while it is played (dreamcast/src/"
                             "dc_xbox_input.c; a test disc's input.txt can ask for it too: dc_maple.h)")
    parser.add_argument("--animation-selftest", action="store_true",
                        help="read a map's encoded animations through the game's readers at start-up, from "
                             "/cd/animtest.bin (dreamcast/src/dc_animation_selftest.c, "
                             "dreamcast/tools/make_animation_test.py)")
    parser.add_argument("--tag-cache-size", type=lambda text: int(text, 0), default=None, metavar="BYTES",
                        help="the tag cache's size in place of halo_port_capacity.h's (0x544000: every "
                             "multiplayer map trimmed, bench.py's MP_TAG_CACHE_SIZE); the heap starts after it "
                             "(an internal note)")
    parser.add_argument("--network", action="store_true",
                        help="compile OpenCE's distributed netcode in (DC_NETWORK_GAME_UNITS), at the Xbox's 16 "
                             "players over 4 machines, for a network disc; its own build directory (the fixed regions at the "
                             "top of RAM, as every program's: halo_port_capacity.h)")
    parser.add_argument("--network-mp", action="store_true",
                        help="the network disc (LAN M1): the multiplayer disc's units plus the multiplayer netcode "
                             "(DC_NETWORK_MP_GAME_UNITS: no co-op, no AI) and KOS's sockets (dc_kos_net.c in place of "
                             "dc_xbox_net.c); its own build directory. Its maps are the multiplayer disc's: both programs put "
                             "the tag cache at one address, the top of RAM less its size (phase DISC2, "
                             "halo_port_capacity.h)")
    parser.add_argument("--menu-start", action="store_true",
                        help="phase MSS: a split screen game started from the game's own menus (Select Gametype, A) "
                             "runs the game's own network game, its server and client on this machine, as the Xbox "
                             "ran it with no cable: dc_loopback_net.c's sockets (in memory, 127.0.0.1 only) in place "
                             "of dc_xbox_net.c's none, the host's tick guard (update_client_ring_room) and the network "
                             "disc's small connection queues. The multiplayer disc only; on in the play builds "
                             "(bench.py's play scenes), off elsewhere until checked")
    parser.add_argument("--keep-bench-line", action="store_true",
                        help="phase OP3 BISECTING AND MEASURING: with --release-cut, dc_bench_frame's interval lines, counters "
                             "and prints stay (heap_free_kb in the log is how a release build's heap is read in Flycast). The "
                             "cut leaves them out: a release build keeps the frame time the VMU's frame rate reads")
    parser.add_argument("--keep-terminal", action="store_true",
                        help="phase OP3 BISECTING: with --release-cut, terminal.c (the on-screen text of the game's log, 32 "
                             "lines of 290 bytes: 9.3 KB of heap and 1.9 KB of image) stays")
    parser.add_argument("--keep-network-test", action="store_true",
                        help="phase OP3 BISECTING: with --release-cut, network_test.c (the scripted test sessions) stays in "
                             "the image. The cut leaves it out (14.6 KB of image: a byte of image is a byte of heap, in split "
                             "screen and in the network modes), with dc_network_distributed.c's stand-ins; a release disc has "
                             "no network.txt to start a session. A scripted host measured in a release build needs it back")
    parser.add_argument("--one-program", action="store_true",
                        help="phase OP1 (an internal note): split screen, System Link and Dreamcast Live in "
                             "one program. The network disc's units, the netcode and KOS's sockets (dc_kos_sockets.c's "
                             "loopback serves split screen: no dc_loopback_net.c, no dc_xbox_net.c), with split screen's "
                             "switches on. The netcode's .bss and the adapter's stacks and ring are one section, .halo_net, "
                             "at the top of the heap: heap in split screen, the network modes' own while one is on "
                             "(dc_one_program.c). Its own build directory, build/dreamcast-one; the multiplayer maps")
    parser.add_argument("--one-net-views-lean", action="store_true",
                        help="phase OP1, COUNTED, OFF (the user has not approved it): with --one-program, walk-kept and "
                             "the HUD text quads off while a network mode is on (dc_one_program.c)")
    parser.add_argument("--test-game-seconds", type=int, default=None, metavar="SECONDS",
                        help="TEST ONLY (phase MSS; never a play or shipping build): a multiplayer game ends after "
                             "SECONDS, as a time limit ends it (game_engine_should_end_game), so a scripted run reaches "
                             "the game's own end, its scores and the return to the menu")
    parser.add_argument("--disc", choices=DISCS, default=None,
                        help="the disc the program is for (default multiplayer): each leaves out the other mode's "
                             "units (DC_CAMPAIGN_GAME_UNITS, DC_MULTIPLAYER_GAME_UNITS); the fixed regions are at the top of "
                             "RAM in every program (halo_port_capacity.h). A --network build has both modes")
    parser.add_argument("--sh4zam", choices=("off", "exact", "fast"), default="exact",
                        help="the game's maths through SH4ZAM (dreamcast/include/dc_sh4zam.h, the log, "
                             "the project log, \"SH4ZAM, measured\"): exact (the default), the routes with the game's results bit for "
                             "bit (fsqrt, memcpy, memset); fast, SH4ZAM's approximations too (fsrra, XMTRX: not "
                             "bit-identical, so not for a system link); off, the game's own")
    parser.add_argument("--sh4zam-copy-threshold", type=int, default=256, metavar="BYTES",
                        help="phase LTO, part 2: the size from which the game's memcpy goes to SH4ZAM's copy "
                             "(dc_sh4zam.c; default 256, the 2026-10-17 study's Flycast number). The console's A/B: 64, 128, 256")
    parser.add_argument("--sh4zam-memset-threshold", type=int, default=256, metavar="BYTES",
                        help="phase SHZ11: the size from which the game's memset goes to SH4ZAM's shz_memset8 "
                             "(dc_sh4zam.c; default 256). The console's A/B: 256, 128, 64")
    parser.add_argument("--sh4zam-dir", type=Path, default=None,
                        help="with --sh4zam: an SH4ZAM checkout to use instead of the pinned submodule "
                             "(dreamcast/third_party/sh4zam, v0.11.0: PINNED.md). Its library is built in <dir>/build "
                             "(kos-cmake); the submodule's, in build/sh4zam")
    parser.add_argument("--bench-scene", metavar="NAME",
                        help="the bench scene the build is for (bench.py's name): the perf overlay's QR code names "
                             "it, and make_disc.sh --hardware files the disc under it")
    parser.add_argument("--write-build-id", type=Path, metavar="FILE",
                        help="(the build's step) write the build's commit and bench scene as C to FILE")
    parser.add_argument("--check-tag-cache", type=Path, metavar="STAMP",
                        help="(the build's step) check the staged maps' trim reports against the tag cache, "
                             "and touch STAMP")
    args = parser.parse_args()
    # (phase CM4-L: the campaign disc's speed caches left off; each one's own --no- switch is set here, before the
    # defaults below read it, and the multiplayer disc and the network programs are untouched)
    campaign_caches_apply = args.disc == "campaign" and not args.network and not args.network_mp
    for cache_name, _, no_attr in CAMPAIGN_CACHES:
        keep = args.campaign_keep_caches or getattr(args, "campaign_keep_" + cache_name.replace("-", "_"))
        if (keep or args.campaign_keep_caches) and args.disc != "campaign":
            parser.error(f"--campaign-keep-{cache_name} and --campaign-keep-caches are the campaign disc's: --disc campaign")
        if campaign_caches_apply and cache_name in CAMPAIGN_CACHES_OFF and not keep:
            setattr(args, no_attr, True)
    # (phase OP1: the one program is the network disc's build with split screen in it: its units, its netcode and KOS's
    # sockets, and split screen's switches kept on; args.network_only below is what only the network disc leaves off)
    if args.bench_loadout and args.one_program:
        parser.error("--bench-loadout is a bench's (the shipping disc gives the players what the game does)")
    if args.test_fight_two_ticks and not args.test_fight:
        parser.error("--test-fight-two-ticks needs --test-fight")
    if args.one_program and (args.network or args.disc or args.menu_start):
        sys.exit("build.py: --one-program is split screen and the network modes in one program: no --network, --disc or "
                 "--menu-start (its split screen is the menus' game over dc_kos_sockets.c's loopback)")
    if args.one_net_views_lean and not args.one_program:
        parser.error("--one-net-views-lean is the one program's (--one-program)")
    args.network_mp = args.network_mp or args.one_program
    args.network_only = args.network_mp and not args.one_program
    if args.uncapped:
        # (the frames between ticks: the bench's frame is as long as its work, bench.py --uncapped)
        args.interpolation = True
    # (the flag's checks build their switch)
    args.flag_quick = args.flag_quick or not (args.no_flag_quick or args.flag_ab)
    args.flag_hoist = args.flag_hoist or not (args.no_flag_hoist or args.flag_ab)
    args.flag_native = args.flag_native or not (args.no_flag_native or args.no_flag_quick or args.flag_ab)
    args.flag_coarse = args.flag_coarse or not (args.no_flag_coarse or args.flag_ab)
    args.flag_coarse_2v = args.flag_coarse and (args.flag_coarse_2v or not args.no_flag_coarse_2v)
    args.flag_half_rate = args.flag_half_rate or not (args.no_flag_half_rate or args.flag_ab)
    if args.flag_quick_check:
        args.flag_quick = True
    if args.flag_hoist_check:
        args.flag_hoist = True
    if args.flag_native_check:
        args.flag_native = True
    if args.flag_native:
        args.flag_quick = True
    # (phase FL's, on by default: not in an A/B build that makes them itself, and the native draw only on D46's)
    no_fl = args.flag_fl_ab or args.flag_ab
    args.flag_update_kernel = args.flag_update_kernel or not (args.no_flag_update_kernel or no_fl)
    args.flag_draw_native = args.flag_draw_native or not (args.no_flag_draw_native or no_fl or
                                                          not (args.flag_quick and args.flag_native))
    if args.flag_ab and not args.ab:
        parser.error("--flag-ab needs --ab FRAMES")
    if args.flag_fl_ab and (not args.ab or args.stalls or args.flag_ab):
        parser.error("--flag-fl-ab needs --ab FRAMES, without --stalls or --flag-ab")
    if args.flag_fl_ab and (args.flag_update_kernel or args.flag_update_kernel_check or args.flag_draw_native or
                            args.flag_draw_native_check):
        parser.error("--flag-fl-ab builds the FL switches itself: not with --flag-update-kernel or --flag-draw-native")
    if args.flag_update_kernel_check:
        args.flag_update_kernel = True
    if args.flag_draw_native_check:
        args.flag_draw_native = True
    if (args.flag_draw_native or args.flag_fl_ab) and not (args.flag_quick and args.flag_native):
        parser.error("--flag-draw-native builds on --flag-quick and --flag-native (on by default)")
    if args.ab % 60:
        parser.error("--ab FRAMES: whole bench intervals, a multiple of 60")
    if args.ab_interleave:
        if not args.ab or args.stalls:
            parser.error("--ab-interleave N needs --ab FRAMES, without --stalls")
        # (phase BH: a whole number of bench intervals, N a multiple of 60, is a slice that ends on an interval's end: the A B B A
        # slices of 600 frames, for a switch whose effect takes seconds to build up (a decal's life))
        if (args.ab_interleave % 60 if args.ab_interleave >= 60 else
                (60 % args.ab_interleave or (60 // args.ab_interleave) % 4 == 0)) or args.ab % (2 * args.ab_interleave) or \
                (args.ab_start and args.ab_start % args.ab_interleave) or (not args.ab_start and 240 % args.ab_interleave):
            parser.error("--ab-interleave N: N divides 60 and 60/N is not a multiple of 4 (N = 2, 4, 6, 10, 12, 20, 30, "
                         "60), FRAMES and --ab-start a multiple of N, FRAMES of 2N")
    if args.frame_cap_66 and args.frame_cap_50:
        parser.error("--frame-cap-66 or --frame-cap-50, not both")
    if args.transparent_batch_ab and not args.ab:
        parser.error("--transparent-batch-ab needs --ab FRAMES")
    if args.transparent_empty_ab and not args.ab:
        parser.error("--transparent-empty-ab needs --ab FRAMES")
    if sum(map(bool, (args.transparent_empty, args.transparent_empty_ab, args.transparent_empty_check))) > 1:
        parser.error("--transparent-empty, its A/B and its check: one at a time")
    if args.stalls and not (args.ab and args.vertex_audit):
        parser.error("--stalls needs --ab FRAMES and --vertex-audit")
    if args.stalls_structure and (not args.stalls or args.path_split):
        parser.error("--stalls-structure needs --stalls, without --path-split")
    if args.path_split and not args.stalls:
        parser.error("--path-split needs --stalls")
    if args.phase_n_ab and (not args.ab or args.stalls):
        parser.error("--phase-n-ab needs --ab FRAMES, without --stalls")
    if args.phase_n_tiers_ab and (not args.ab or args.stalls or args.phase_n_ab):
        parser.error("--phase-n-tiers-ab needs --ab FRAMES, without --stalls or --phase-n-ab")
    if args.phase_n_ladder_ab and (not args.ab or args.stalls or args.phase_n_ab or args.phase_n_tiers_ab):
        parser.error("--phase-n-ladder-ab needs --ab FRAMES, without the other A/B windows")
    if args.phase_n_floor_ab and (not args.ab or args.stalls or args.phase_n_ab or args.phase_n_tiers_ab or
                                  args.phase_n_ladder_ab):
        parser.error("--phase-n-floor-ab needs --ab FRAMES, without the other A/B windows")
    if args.floor_kernels_ab and (not args.ab or args.stalls or args.floor_kernels or args.phase_n_ab or
                                  args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab):
        parser.error("--floor-kernels-ab needs --ab FRAMES, without --floor-kernels or the other A/B windows")
    if args.no_setup_at_load and (args.setup_at_load or args.setup_at_load_ab or args.small_gains_ab):
        parser.error("--no-setup-at-load with the set-up at load's other flags")
    if args.setup_at_load_ab and (not args.ab or args.stalls or args.setup_at_load or args.floor_kernels_ab or
                                  args.phase_n_ab or args.phase_n_tiers_ab or args.phase_n_ladder_ab or
                                  args.phase_n_floor_ab):
        parser.error("--setup-at-load-ab needs --ab FRAMES, without --setup-at-load or the other A/B windows")
    if args.small_gains_2_ab and (not args.ab or args.stalls or args.small_gains_ab or args.model_groups_kept or
                                  args.sq_hold or args.floor_kernels_ab or args.no_floor_kernels):
        parser.error("--small-gains-2-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.pvr_pass_lean_ab and (not args.ab or args.stalls or args.pvr_pass_lean or
                                  args.small_gains_ab or args.small_gains_2_ab or args.setup_at_load_ab or
                                  args.floor_kernels_ab or args.floor_driver_ab):
        parser.error("--pvr-pass-lean-ab needs --ab FRAMES, without --pvr-pass-lean or the other A/B windows")
    if args.item_index_ab and (not args.ab or args.stalls or args.item_index or args.small_wins_8_ab or
                               args.sound_items_ab or args.small_wins_7_ab or args.small_wins_6_ab or
                               args.small_wins_5_ab or args.small_wins_4_ab or args.small_wins_3_ab):
        parser.error("--item-index-ab needs --ab FRAMES, without --item-index or the other A/B windows")
    if args.item_index_check and not args.item_index:
        parser.error("--item-index-check needs --item-index")
    if args.pvr_pass_group_check and not args.pvr_pass_group:
        parser.error("--pvr-pass-group-check needs --pvr-pass-group")
    if args.pvr_pass_group and (args.no_pvr_pass_lean or args.no_setup_at_load):
        parser.error("--pvr-pass-group needs --pvr-pass-lean and the set-up at load")
    if (args.headers_kept or args.headers_kept_check or args.hk_start is not None) and args.no_setup_at_load:
        parser.error("--headers-kept keeps --setup-at-load's table: not with --no-setup-at-load")
    if args.headers_kept and args.no_headers_kept:
        parser.error("--headers-kept and --no-headers-kept")
    if (args.headers_kept_check or args.hk_start is not None) and args.no_headers_kept:
        parser.error("--headers-kept-check and --hk-start are --headers-kept's: not with --no-headers-kept")
    if args.headers_kept_check and args.hk_start is not None:
        parser.error("--headers-kept-check is the check build: not with --hk-start")
    if (args.pvr_pass_lean or args.pvr_pass_lean_ab) and args.no_setup_at_load:
        parser.error("--pvr-pass-lean needs the set-up at load (its compiled states)")
    if args.floor_driver_ab and (not args.ab or args.stalls or args.floor_driver or args.small_gains_2_ab or
                                 args.small_gains_ab or args.floor_kernels_ab or args.no_floor_kernels):
        parser.error("--floor-driver-ab needs --ab FRAMES, without --floor-driver or the other A/B windows")
    if (args.floor_driver or args.floor_driver_ab) and (args.no_floor_kernels or args.no_floor_models):
        parser.error("--floor-driver needs the floor kernels and the floor models")
    if args.no_floor_driver and (args.floor_driver or args.floor_driver_ab):
        parser.error("--no-floor-driver with the driver's other flags")
    if args.small_gains_ab and (not args.ab or args.stalls or args.setup_at_load or args.setup_at_load_ab or
                                args.floor_near_walk or args.floor_kernels_ab or args.no_floor_kernels):
        parser.error("--small-gains-ab needs --ab FRAMES, without its switches or the floor kernels' A/B")
    if args.scratch_ab and (not args.ab or args.stalls or args.scratch_movca or args.scratch_pack or
                            args.small_gains_ab or args.setup_at_load_ab or args.floor_kernels_ab):
        parser.error("--scratch-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.structure_driver_ab and (not args.ab or args.stalls or args.structure_driver or args.no_floor_kernels or
                                     args.scratch_ab):
        parser.error("--structure-driver-ab needs --ab FRAMES and the floor kernels, without --structure-driver or "
                     "the other A/B windows")
    if args.structure_sweeps_ab and (not args.ab or args.stalls or args.structure_sweeps or
                                     args.structure_driver_ab or args.scratch_ab or args.small_kernels_ab):
        parser.error("--structure-sweeps-ab needs --ab FRAMES, without --structure-sweeps or the other A/B windows")
    if (args.structure_empty_draws or args.structure_empty_draws_ab) and (args.no_structure_sweeps or
                                                                          args.structure_sweeps_ab):
        parser.error("--structure-empty-draws and --structure-empty-draws-ab need --structure-sweeps")
    if args.structure_empty_draws_check and (args.no_structure_empty_draws or args.structure_empty_draws_ab or
                                             args.no_structure_sweeps or args.structure_sweeps_ab):
        parser.error("--structure-empty-draws-check needs --structure-empty-draws")
    if args.structure_empty_draws and args.no_structure_empty_draws:
        parser.error("--structure-empty-draws and --no-structure-empty-draws")
    if args.structure_empty_draws_ab and (not args.ab or args.stalls or args.structure_empty_draws or
                                          args.structure_sweeps_ab or args.structure_driver_ab or
                                          args.scratch_ab or args.small_kernels_ab):
        parser.error("--structure-empty-draws-ab needs --ab FRAMES, without --structure-empty-draws or the other "
                     "A/B windows")
    if args.structure_sweeps_check and (args.no_structure_sweeps or args.structure_sweeps_ab):
        parser.error("--structure-sweeps-check needs --structure-sweeps")
    if args.structure_sweeps and args.no_structure_sweeps:
        parser.error("--structure-sweeps and --no-structure-sweeps")
    if args.structure_driver and args.no_floor_kernels:
        parser.error("--structure-driver needs the floor kernels")
    if args.structure_driver and args.no_structure_driver:
        parser.error("--structure-driver and --no-structure-driver")
    if args.fog_kernel_check and (args.no_fog_kernel or args.fog_kernel_ab):
        parser.error("--fog-kernel-check needs the fog kernel: not with --no-fog-kernel or --fog-kernel-ab")
    if args.fog_kernel_ab and (not args.ab or args.stalls or args.fog_kernel or args.scratch_ab):
        parser.error("--fog-kernel-ab needs --ab FRAMES, without --fog-kernel or the other A/B windows")
    if (sum(map(bool, (args.fog_kernel_pipelined, args.fog_kernel_pipelined_check, args.fog_kernel_pipelined_ab))) > 1
            or ((args.fog_kernel_pipelined or args.fog_kernel_pipelined_check or args.fog_kernel_pipelined_ab) and
                (args.no_fog_kernel or args.fog_kernel_ab or args.fog_kernel_check))):
        parser.error("--fog-kernel-pipelined, -check and -ab: one of them, with N28's kernel on and not its check "
                     "or A/B")
    if args.fk_scheduled and (args.fk_scheduled_check or args.no_fk_scheduled):
        parser.error("--fk-scheduled, --no-fk-scheduled and --fk-scheduled-check: one of them")
    if (args.fk_scheduled or args.fk_scheduled_check) and (args.no_floor_kernels or args.floor_kernels_ab):
        parser.error("--fk-scheduled and its check need the floor kernels: not with --no-floor-kernels or "
                     "--floor-kernels-ab")
    if args.fog_kernel_pipelined_ab and (not args.ab or args.stalls):
        parser.error("--fog-kernel-pipelined-ab needs --ab FRAMES, without --stalls")
    if sum(map(bool, (args.fog_fold, args.fog_fold_check, args.fog_fold_ab))) > 1:
        parser.error("--fog-fold, --fog-fold-check and --fog-fold-ab: one of them")
    if (args.fog_fold or args.fog_fold_check or args.fog_fold_ab) and (args.no_fog_kernel or args.fog_kernel_ab or
                                                                       args.no_structure_driver):
        parser.error("--fog-fold needs the fog kernel and the structure driver")
    if sum(map(bool, (args.transparent_short, args.transparent_short_check, args.transparent_short_ab,
                      args.transparent_short_parity))) > 1:
        parser.error("--transparent-short, -check, -ab and -parity: one of them")
    if args.mip_drop_3_4 and args.mip_drop_ab:
        parser.error("--mip-drop-3-4 and --mip-drop-ab: one of them")
    if args.mip_drop_ab and (not args.ab or args.stalls or args.ab_interleave):
        parser.error("--mip-drop-ab needs --ab FRAMES, without --stalls or --ab-interleave (a switch reloads the "
                     "textures)")
    if sum(map(bool, (args.model_routine, args.model_routine_check, args.model_routine_ab))) > 1:
        parser.error("--model-routine, -check and -ab: one of them")
    if args.model_routine_ab and (not args.ab or args.stalls):
        parser.error("--model-routine-ab needs --ab FRAMES, without --stalls")
    if args.transparent_short_ab and (not args.ab or args.stalls):
        parser.error("--transparent-short-ab needs --ab FRAMES, without --stalls")
    if sum(map(bool, (args.king_fence_native, args.king_fence_native_check, args.king_fence_native_ab,
                      args.king_fence_native_parity))) > 1:
        parser.error("--king-fence-native, -check and -ab: one of them")
    if args.far_versions_ab and (not args.ab or args.stalls or args.far_versions):
        parser.error("--far-versions-ab needs --ab FRAMES, without --stalls or --far-versions")
    if args.aim_order_ab and (not args.ab or args.stalls or args.aim_order or args.aim_order_check or
                              args.aim_players_check):
        parser.error("--aim-order-ab needs --ab FRAMES, without --stalls, --aim-order or the checks")
    if args.king_fence_native_ab and (not args.ab or args.stalls):
        parser.error("--king-fence-native-ab needs --ab FRAMES, without --stalls")
    if (args.king_fence_native or args.king_fence_native_check or args.king_fence_native_ab or
            args.king_fence_native_parity) and args.no_king_batch:
        parser.error("--king-fence-native needs --king-batch")
    if sum(map(bool, (args.glass_short, args.glass_short_check, args.glass_short_ab))) > 1:
        parser.error("--glass-short, -check and -ab: one of them")
    if args.transparent_lean and args.transparent_lean_ab:
        parser.error("--transparent-lean and its A/B: one of them")
    for name in ("particle_native", "light_volume_native"):
        if getattr(args, name + "_ab") and (not args.ab or args.stalls):
            parser.error(f"--{name.replace('_', '-')}-ab needs --ab FRAMES, without --stalls")
        if getattr(args, name + "_ab") and (getattr(args, name) or getattr(args, name + "_check")):
            parser.error(f"--{name.replace('_', '-')} and its A/B: one of them")
    if args.glass_pane_whole and args.glass_pane_whole_ab:
        parser.error("--glass-pane-whole and its A/B: one of them")
    if args.glass_pane_whole_ab and (not args.ab or args.stalls):
        parser.error("--glass-pane-whole-ab needs --ab FRAMES, without --stalls")
    if args.glass_pane_whole_ab and args.transparent_lean_ab:
        parser.error("--glass-pane-whole-ab and --transparent-lean-ab: one A/B at a time")
    if args.transparent_lean_ab and (not args.ab or args.stalls):
        parser.error("--transparent-lean-ab needs --ab FRAMES, without --stalls")
    if args.glass_short_ab and (not args.ab or args.stalls):
        parser.error("--glass-short-ab needs --ab FRAMES, without --stalls")
    if args.model_transparent_short and args.model_transparent_short_ab:
        parser.error("--model-transparent-short and its A/B: one of them")
    if args.model_transparent_short_ab and (not args.ab or args.stalls):
        parser.error("--model-transparent-short-ab needs --ab FRAMES, without --stalls")
    if args.lruv_verify_lean_ab and (not args.ab or args.stalls):
        parser.error("--lruv-verify-lean-ab needs --ab FRAMES, without --stalls")
    if args.model_transparent_more_ab and (not args.ab or args.stalls):
        parser.error("--model-transparent-more-ab needs --ab FRAMES, without --stalls")
    if args.model_transparent_more_ab and args.model_transparent_short_ab:
        parser.error("--model-transparent-more-ab and --model-transparent-short-ab: one of them")
    if args.model_glass_short and args.model_glass_short_ab:
        parser.error("--model-glass-short and its A/B: one of them")
    if args.model_glass_short_ab and (not args.ab or args.stalls):
        parser.error("--model-glass-short-ab needs --ab FRAMES, without --stalls")
    if args.glass_panes_rays and args.glass_panes_rays_ab:
        parser.error("--glass-panes-rays and its A/B: one of them")
    if args.glass_panes_rays_ab and (not args.ab or args.stalls):
        parser.error("--glass-panes-rays-ab needs --ab FRAMES, without --stalls")
    if args.fo_ab and (not args.ab or args.stalls or args.light_memo_ways or args.small_objects_lean):
        parser.error("--fo-ab needs --ab FRAMES, without --stalls, --light-memo-ways or --small-objects-lean")
    if sum(map(bool, (args.static_merge, args.static_merge_parity, args.static_merge_ab, args.static_merge_check))) > 1:
        parser.error("--static-merge, -parity and -ab are one at a time")
    if args.static_merge_ab and (not args.ab or args.stalls):
        parser.error("--static-merge-ab needs --ab FRAMES, without --stalls")
    if args.fo_env_ab and (not args.ab or args.stalls or args.small_objects_env or args.fo_ab):
        parser.error("--fo-env-ab needs --ab FRAMES, without --stalls, --small-objects-env or --fo-ab")
    if args.fo3_ab and (not args.ab or args.stalls or args.small_pickups or args.fo_ab or args.fo_env_ab):
        parser.error("--fo3-ab needs --ab FRAMES, without --stalls, --small-pickups, --fo-ab or --fo-env-ab")
    if args.fo_ab_repeat and not args.fo_ab:
        parser.error("--fo-ab-repeat needs --fo-ab")
    if args.fog_fold_ab and (not args.ab or args.stalls):
        parser.error("--fog-fold-ab needs --ab FRAMES, without --stalls")
    if args.model_parts_compiled_ab and (not args.ab or args.stalls or args.model_parts_compiled or
                                         args.setup_at_load_ab or args.small_gains_ab or args.floor_kernels_ab or
                                         args.phase_n_ab or args.phase_n_tiers_ab or args.phase_n_ladder_ab or
                                         args.phase_n_floor_ab):
        parser.error("--model-parts-compiled-ab needs --ab FRAMES, without --model-parts-compiled or the other A/B "
                     "windows")
    if args.floor_near_walk and args.no_floor_kernels:
        parser.error("--floor-near-walk needs the floor kernels")
    if args.model_groups_kept and args.no_floor_kernels:
        parser.error("--model-groups-kept needs the floor kernels")
    if args.sq_hold and args.no_floor_kernels:
        parser.error("--sq-hold needs the floor kernels")
    if args.no_floor_kernels and (args.floor_kernels or args.floor_models or args.floor_kernels_check or
                                  args.floor_kernels_ab):
        parser.error("--no-floor-kernels with the floor kernels' other flags")
    if args.tick_work_ab and (not args.ab or args.stalls or args.tick_work or args.no_tick_work or args.floor_kernels_ab or
                              args.phase_n_ab or args.phase_n_tiers_ab or args.phase_n_ladder_ab or
                              args.phase_n_floor_ab):
        parser.error("--tick-work-ab needs --ab FRAMES, without --tick-work, --no-tick-work or the other A/B windows")
    if args.parked_nodes_ab and (not args.ab or args.stalls or args.parked_nodes or args.tick_work_ab or
                                 args.floor_kernels_ab or args.phase_n_ab or args.phase_n_tiers_ab or
                                 args.phase_n_ladder_ab or args.phase_n_floor_ab):
        parser.error("--parked-nodes-ab needs --ab FRAMES, without --parked-nodes or the other A/B windows")
    if args.tick_kernels_ab and (not args.ab or args.stalls or args.tick_kernels or args.parked_nodes_ab or
                                 args.tick_work_ab or args.floor_kernels_ab or args.phase_n_ab or
                                 args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab):
        parser.error("--tick-kernels-ab needs --ab FRAMES, without --tick-kernels or the other A/B windows")
    if args.tick_kernels_check and not args.tick_kernels:
        parser.error("--tick-kernels-check needs --tick-kernels")
    if (args.tick_kernels or args.tick_kernels_ab) and args.sh4zam != "exact":
        parser.error("--tick-kernels is the C's maths with --sh4zam exact (square_root's fsqrt)")
    if args.preparation_once_ab and (not args.ab or args.stalls or args.preparation_once or args.no_preparation_once or
                                     args.preparation_hull_test or args.phase_n_ab or
                                     args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                     args.floor_kernels_ab or args.tick_work_ab):
        parser.error("--preparation-once-ab needs --ab FRAMES, without --preparation-once, --no-preparation-once, "
                     "--preparation-hull-test or the other A/B windows")
    if args.preparation_hull_test and args.no_preparation_once:
        parser.error("--preparation-hull-test needs the preparation levers (not --no-preparation-once)")
    if args.occlusion_ab and (not args.ab or args.stalls or args.occlusion or args.occlusion_check or args.phase_n_ab or
                              args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                              args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                              args.transparent_kernel_ab or args.interpolation_ab):
        parser.error("--occlusion-ab needs --ab FRAMES, without --occlusion, --occlusion-check or the other A/B windows")
    if args.occlusion_large_ab and (not args.ab or args.stalls or args.occlusion or args.occlusion_large or
                                    args.occlusion_check or args.occlusion_ab or args.phase_n_ab or
                                    args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                    args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                                    args.transparent_kernel_ab or args.interpolation_ab):
        parser.error("--occlusion-large-ab needs --ab FRAMES, without --occlusion, --occlusion-large or the other "
                     "A/B windows")
    if sum(map(bool, (args.native_sky, args.native_sky_ab, args.native_sky_check, args.native_sky_parity))) > 1:
        parser.error("--native-sky, --native-sky-ab, --native-sky-check and --native-sky-parity are one at a time")
    # (on by default since 2026-10-30: discs 143 and 144; --no-native-sky bisects; its A/B, check and parity builds
    # choose it themselves)
    args.native_sky = args.native_sky or not (args.no_native_sky or args.native_sky_ab or args.native_sky_check or
                                              args.native_sky_parity)
    args.sky_panorama = args.sky_panorama or not (args.no_sky_panorama or args.sky_panorama_ab)
    # (SK: on by default since 2026-11-04; the dome's A/B and a build without the dome keep the old sky's textures)
    args.sky_preload_skip = args.sky_preload_skip or not (args.no_sky_preload_skip or args.sky_panorama_ab or
                                                          args.no_sky_panorama)
    if args.sky_preload_skip and not args.sky_panorama and not args.sky_panorama_ab:
        parser.error("--sky-preload-skip needs --sky-panorama (the dome is what draws in the sky's place)")
    # (the flips of 2026-11-09: each console-confirmed over dcload on base disc 260; off in its own A/B build)
    args.groups_pipelined = args.groups_pipelined or not (args.no_groups_pipelined or args.n76_ab or
                                                          args.no_floor_kernels)
    args.small_copies = args.small_copies or not (args.no_small_copies or args.n72_ab)
    args.frustum_camera_once = args.frustum_camera_once or not (args.no_frustum_camera_once or args.small_wins_20_ab)
    args.hud_run_copy = args.hud_run_copy or not (args.no_hud_run_copy or args.hud_run_copy_ab)
    # (NH-W: on by default since 2026-12-04, D259; --no-hud-retained-wide bisects, its check and A/B builds choose it themselves)
    args.hud_retained_wide = args.hud_retained_wide or not (args.no_hud_retained_wide or args.hud_retained_wide_check or
                                                            args.hud_retained_wide_ab or args.no_native_hud)
    args.nav_meter_off = args.nav_meter_off or not (args.no_nav_meter_off or args.nav_meter_off_ab)
    args.view_tiles_kept = args.view_tiles_kept or not (args.no_view_tiles_kept or args.view_tiles_kept_ab)
    # (phase WPB's C1: on by default since 2026-11-20, the project plan D199; with D81's kept arrays only, which it extends)
    args.composite_tile_slot = args.composite_tile_slot or not (args.no_composite_tile_slot or args.composite_tile_slot_ab or
                                                                not (args.view_tiles_kept or args.view_tiles_kept_ab))
    args.static_light_memo = args.static_light_memo or not (args.no_static_light_memo or args.static_light_memo_ab)
    # (N100's K1: on by default since 2026-11-11, the project plan D94)
    args.matrix_unrolled = args.matrix_unrolled or not (args.no_matrix_unrolled or args.matrix_unrolled_ab)
    # (N94's H0: on by default since 2026-11-10, the project plan D86)
    args.occlusion_still = args.occlusion_still or not (args.no_occlusion_still or args.occlusion_still_ab)
    args.occlusion_eight = args.occlusion_eight or not (args.no_occlusion_eight or args.small_wins_22_ab)
    args.glyph_cache = args.glyph_cache or not (args.no_glyph_cache or args.glyph_cache_ab or args.small_wins_6_ab)
    # (phase HM, D172: on by default since 2026-11-17 wherever the glyph cache is; asked for alone it needs the cache)
    glyph_defer_asked = args.glyph_defer
    args.glyph_defer = (args.glyph_defer or args.glyph_cache) and not args.no_glyph_defer
    args.hud_text_quads = args.hud_text_quads or not (args.no_hud_text_quads or args.hud_text_quads_ab or
                                                      args.network_only)
    args.walk_kept = args.walk_kept or not (args.no_walk_kept or args.walk_kept_ab or args.network_only)
    # (phase KS's twice-size tables: on by default since 2026-11-17, the project plan D173; off in its own A/B build)
    # (phase CM4-V's C3, D-CM4V: the campaign disc's walk-kept store is the small one, unless asked for the big)
    for flag, no_flag in (("campaign_occlusion_views", "no_campaign_occlusion_views"),
                          ("campaign_sky_views", "no_campaign_sky_views"),
                          ("campaign_walk_kept_small", "no_campaign_walk_kept_small"),
                          ("campaign_portal_inplace", "no_campaign_portal_inplace")):
        if getattr(args, flag) and getattr(args, no_flag):
            parser.error(f"--{flag.replace('_', '-')} and --{no_flag.replace('_', '-')}: use one")
        if getattr(args, flag) and args.disc != "campaign":
            parser.error(f"--{flag.replace('_', '-')} is the campaign disc's: --disc campaign")
        setattr(args, flag, getattr(args, flag) or (args.disc == "campaign" and not args.network and not args.network_mp and
                                                    not getattr(args, no_flag)))
    if args.campaign_walk_kept_small and args.walk_kept_big:
        parser.error("--campaign-walk-kept-small and --walk-kept-big: use one")
    args.walk_kept_big = args.walk_kept and (args.walk_kept_big or not (args.no_walk_kept_big or
                                                                         args.walk_kept_big_ab or
                                                                         args.campaign_walk_kept_small))
    # (N106's FS, the flares' parameters not made where they are not drawn: on by default since 2026-11-11, the project plan
    # D98; off in its own A/B build)
    args.flares_prep_off = args.flares_prep_off or not (args.no_flares_prep_off or args.flares_prep_off_ab)
    # (DAM1's indoor-sky cut on the listed maps: on by default since 2026-11-11, the project plan D96; off in its own A/B build
    # and under --sky-skip, every map's)
    args.sky_skip_maps = args.sky_skip_maps or not (args.no_sky_skip_maps or args.sky_skip_ab or args.sky_skip)
    # (N103's near walk by vertex: on by default since 2026-11-11, the project plan D95; off in its own A/B builds)
    args.near_by_vertex = args.near_by_vertex or not (args.no_near_by_vertex or args.near_by_vertex_ab or
                                                      args.meshlet_boxes_ab)
    # (N103's fog fold by tables: on by default since 2026-12-15, the project plan D-next (FFT); off in its own A/B build)
    args.fog_fold_table = args.fog_fold_table or not (args.no_fog_fold_table or args.meshlet_boxes_ab or
                                                      args.near_by_vertex_ab)
    # (N105's crossing triangles' clip space for their corners only: on by default since 2026-11-11, the project plan D97;
    # off in its own A/B build)
    args.kept_lazy = args.kept_lazy or not (args.no_kept_lazy or args.kept_lazy_ab)
    # (NC1's corners-only clip space and D1+D3's lazy detail keys: on by default since 2026-11-14, the project plan D152 and
    # D153; off in their own check and A/B builds)
    args.near_corners = args.near_corners or not (args.no_near_corners or args.near_corners_check or
                                                  args.near_corners_ab)
    # (NC2's crossings kernel: on by default since 2026-11-15, the project plan D159; off in its check's and A/B's builds)
    args.crossings_kernel = args.crossings_kernel or not (args.no_crossings_kernel or args.crossings_kernel_check or
                                                          args.crossings_kernel_ab)
    args.detail_lazy = args.detail_lazy or not (args.no_detail_lazy or args.detail_lazy_check or args.detail_lazy_ab)
    # (VH's links and hulls in assembly: on by default since 2026-11-15, the project plan D163; off in its A/B's builds and
    # without N24's walk)
    args.portal_hulls_kernel = args.portal_hulls_kernel or not (args.no_portal_hulls_kernel or args.portal_kernel_ab or
                                                                args.no_visibility_kernel)
    # (phase DUDP's parts, on by default since 2026-11-12: the project plan D108-D111; a check, an A/B or the pictures their own)
    args.contrail_strip = args.contrail_strip or not (args.no_contrail_strip or args.contrail_strip_ab or
                                                      args.contrail_strip_check)
    args.unlit_runs = args.unlit_runs or not (args.no_unlit_runs or args.unlit_runs_ab or args.unlit_runs_check)
    # (phase CF, the project plan D289, 2026-12-16: on by default; its A/B and its check build without it)
    args.frustum_kernel = args.frustum_kernel or not (args.no_frustum_kernel or args.frustum_kernel_ab or
                                                      args.frustum_kernel_check)
    args.fk_scheduled = args.fk_scheduled or not (args.no_fk_scheduled or args.fk_scheduled_check or
                                                  args.no_floor_kernels or args.floor_kernels_ab)
    args.particle_runs = args.particle_runs or not (args.no_particle_runs or args.particle_runs_ab or
                                                    args.particle_runs_pictures)
    args.particle_runs_alpha = args.particle_runs_alpha or (args.particle_runs and not args.no_particle_runs_alpha)
    # (N104's planar fog for the used positions only: on by default since 2026-11-12, the project plan D99; off in its own A/B
    # build)
    args.fog_lazy = args.fog_lazy or not (args.no_fog_lazy or args.fog_lazy_ab)
    # (G1's structure pieces: on by default since 2026-11-12, the project plan D115; off in its own A/B build)
    if args.geom_pieces and args.no_geom_pieces:
        parser.error("--geom-pieces and --no-geom-pieces: use one")
    args.geom_pieces = args.geom_pieces or not (args.no_geom_pieces or args.geom_pieces_ab)
    # (phase FP1's dark first-person meshlets: on by default since 2026-11-12, the project plan D116; off in its check build and
    # without the floor kernels or models it needs)
    args.fp_dark = args.fp_dark or not (args.no_fp_dark or args.fp_dark_check or args.no_floor_kernels or
                                        args.no_floor_models)
    # (N107: N1 and BF on by default since 2026-11-12, the project plan D100 and D101)
    args.still_nodes = args.still_nodes or not (args.no_still_nodes or args.still_nodes_ab)
    # (phase FS's FT: on by default since 2026-11-14, the project plan D132)
    args.still_fixtures = args.still_fixtures or not (args.no_still_fixtures or args.still_fixtures_ab)
    # (phase LDB's LD2 and LD1: on by default since 2026-11-19, the project plan D183 and D184; their checks and --ldb-ab switch
    # them themselves)
    args.held_weapon_flares = args.held_weapon_flares or not (args.no_held_weapon_flares or args.held_weapon_flares_ab)
    # (the needles: (a) and (b) on by default since 2026-11-23, the project plan D206; --needles-ab switches them itself)
    args.fp_glass_one_pass = args.fp_glass_one_pass or not (args.no_fp_glass_one_pass or args.needles_ab)
    args.fp_see_through_flat = args.fp_see_through_flat or not (args.no_fp_see_through_flat or args.needles_ab)
    args.held_weapon_flares_markers = args.held_weapon_flares_markers or (
        args.held_weapon_flares and not (args.no_held_weapon_flares_markers or args.held_weapon_flares_fp))
    args.flare_lights_off = args.flare_lights_off or not (args.no_flare_lights_off or args.flare_lights_off_check or
                                                          args.ldb_ab)
    args.inert_fixtures = args.inert_fixtures or not (args.no_inert_fixtures or args.inert_fixtures_check or
                                                      args.ldb_ab)
    # (phase MF: the main menu supersampled, on by default since 2026-11-19, the project plan D188)
    args.menu_supersample = not args.no_menu_supersample
    # (phase MF2: the menu's TA room, on by default since 2026-11-19, the project plan D189)
    args.menu_ta_room = not args.no_menu_ta_room
    # (phase MF3: the squared textures' mip bias, on by default since 2026-11-19, the project plan D192)
    args.square_mip_bias = not args.no_square_mip_bias
    # (phase MF4: the Xbox's decal z bias, on by default since 2026-11-20, the project plan D193)
    args.decal_z_bias = not args.no_decal_z_bias
    # (phase DBP: no bullet hole within a body width of a live biped, on by default since 2026-11-26, the project plan D220)
    args.decal_body_clear = not args.no_decal_body_clear
    # (phase FPS: the rifle's counter screens opaque, on by default since 2026-11-19, the project plan D187: the maps need it)
    args.fp_screens_opaque = not args.no_fp_screens_opaque
    # (phase FO's M and O: on by default since 2026-11-14, the project plan D150 and D151; --fo-ab switches them itself)
    args.light_memo_ways = args.light_memo_ways or not (args.no_light_memo_ways or args.fo_ab)
    args.small_objects_lean = args.small_objects_lean or not (args.no_small_objects_lean or args.fo_ab)
    # (phase FO's E: on by default since 2026-11-15, the project plan D154; --fo-env-ab switches it itself)
    args.small_objects_env = args.small_objects_env or not (args.no_small_objects_env or args.fo_env_ab)
    # (phase SB: OFF by default again since 2026-11-15 evening, the project plan D164: the Carousel fight's heap fell to 495 KB
    # with it, under the 512 floor; on again once SB's leaner form keeps the fight above the floor. --static-merge
    # turns it on; --no-static-merge is kept for the scripts that name it)
    args.static_merge = args.static_merge or not (args.no_static_merge or args.static_merge_ab or
                                                  args.static_merge_parity or args.static_merge_check)
    # (phase G2B-SN: on by default since 2026-11-19, the project plan D191; it needs --static-merge)
    args.static_merge_near = args.static_merge_near or not args.no_static_merge_near
    # (phase DH: HVD and LRV, tier 1, exact; on by default since 2026-11-26, the project plan D-row DH; the three need HV decals / nothing)
    args.lruv_gaps = args.lruv_gaps or args.lruv_gaps_check or not args.no_lruv_gaps
    # (phase VC's lever D: on by default since 2026-11-16, the project plan D167; --lruv-verify-lean-ab switches it itself)
    args.lruv_verify_lean = args.lruv_verify_lean or not (args.no_lruv_verify_lean or args.lruv_verify_lean_ab)
    # (phase FO3: on by default since 2026-11-15, the project plan D162; --fo3-ab switches it itself)
    args.small_pickups = args.small_pickups or not (args.no_small_pickups or args.fo3_ab)
    if args.pickup_squares_16 and not args.no_pickup_squares_16 and not args.small_pickups:
        parser.error("--pickup-squares-16 needs --small-pickups (on by default)")
    # (D233: on by default wherever the small pickups are on)
    args.pickup_squares_16 = args.small_pickups and not args.no_pickup_squares_16
    # (phase WL2: two-sided polygons culled by the PVR if small, at the boot's FPU_CULL_VAL, on by default since
    # 2026-11-17, the project plan D175)
    if args.cull_small is None and not args.no_cull_small:
        args.cull_small = -1.0
    if args.fp_mip_bias is None:
        args.fp_mip_bias = 0 if args.no_fp_mip_bias else 3
    args.bounds_first = args.bounds_first or not (args.no_bounds_first or args.bounds_first_ab)
    # (phase L, the project plan D92: the models' level-of-detail scale 0.7 at 3 and 4 views, on by default; an explicit
    # --split-lod-scale SCALE is the old diagnostic, applied at 2 views too)
    args.split_lod_explicit = bool(args.split_lod_scale)
    args.split_lod_min_views = 2
    if not args.split_lod_scale and not args.no_split_lod_scale:
        args.split_lod_scale = 0.7
        args.split_lod_min_views = 3
        if not args.no_split_lod_2v:
            args.split_lod_min_views = 2  # (phase L2, on by default since 2026-11-29: the same 0.7 at 2 views)
    # (phase L5, on by default since 2026-11-30: 0.5 at 2 views in place of 0.7; --no-split-lod-2v-half is the way back.
    # Not with an explicit --split-lod-scale, the old diagnostic, or without the 2-view scale)
    if args.split_lod_2v_half and args.no_split_lod_2v_half:
        sys.exit("--split-lod-2v-half and --no-split-lod-2v-half together")
    if args.split_lod_2v_half and args.split_lod_min_views != 2:
        sys.exit("--split-lod-2v-half needs the 2-view scale (no --no-split-lod-2v, no --no-split-lod-scale)")
    if not args.no_split_lod_2v_half and not args.split_lod_explicit and args.split_lod_min_views == 2:
        args.split_lod_2v_half = True
    # (phase M's models' routine: on by default since 2026-11-11, the project plan D91; off in its own check and A/B builds)
    args.model_routine = args.model_routine or not (args.no_model_routine or args.model_routine_check or
                                                    args.model_routine_ab or args.network_only)
    # (phase A2's ARM7 driver: on by default since 2026-11-12, the project plan D113; off in its own A/B and N97's ceiling probe,
    # which compare against KOS's driver, and on the network disc, not yet heard with it)
    args.sound_arm7 = args.sound_arm7 or not (args.no_sound_arm7 or args.sound_arm7_ab or args.sound_ceiling_ab or
                                              args.network_only)
    # (phase SND2's half update rate with the close rule: on by default since 2026-11-14, the project plan D130; off in the
    # sound A/Bs, which set the timing per window, beside the other timings of C, and on the network disc, not yet
    # heard with it, as D113)
    # (phase N133: N50's F, the sound cache's loads by the G2 DMA, on by default since 2026-11-27, the project plan D224; off in
    # the sound A/Bs, whose windows switch it)
    args.sound_cache_dma = args.sound_cache_dma or not (args.no_sound_cache_dma or args.sound_items_ab)
    # (phase SND, 2026-12-01: N145's four fixes, C' (--sound-close-chains), B (--sound-gains-keep), A
    # (--sound-active-walk) and D (--sound-bridge-scan), on by default, the project plan D244..D247; the console's same-ELF A/Bs
    # read each lower on Blood Gulch's 2-view fight's sound line. Off in the sound A/Bs, whose windows switch them, and
    # with the --no- forms for bisecting)
    _snd_fixes_off = bool(args.sound_fixes_ab or args.sound_items_ab or args.sound_snd2_ab or args.sound_arm7_ab or
                          args.sound_gains_on_change or args.stalls)
    args.sound_close_chains = args.sound_close_chains or not (args.no_sound_close_chains or _snd_fixes_off)
    args.sound_gains_keep = args.sound_gains_keep or not (args.no_sound_gains_keep or _snd_fixes_off)
    args.sound_active_walk = args.sound_active_walk or not (args.no_sound_active_walk or _snd_fixes_off)
    args.sound_bridge_scan = args.sound_bridge_scan or not (args.no_sound_bridge_scan or _snd_fixes_off)
    if args.sound_fixes_ab and (not args.ab or not args.ab_interleave or args.stalls or args.sound_items_ab or args.sound_close_chains or
                                args.sound_gains_keep or args.sound_active_walk or args.sound_bridge_scan or
                                args.sound_snd2_ab or args.sound_arm7_ab or args.sound_gains_on_change or
                                args.no_sound_update_half or args.no_sound_arm7):
        parser.error("--sound-fixes-ab needs --ab FRAMES, with D130's timing and the ARM7 driver on, without the four "
                     "switches, --stalls or the other sound A/B windows")
    # (phase SR: the sound cache 1216 KB by default since 2026-11-27, the project plan D225; the rings take the rest)
    if not args.sound_cache_kb:
        args.sound_cache_kb = 1024 if args.no_sound_cache_grow else 1216
    if args.sound_cache_kb and (args.sound_cache_kb % 4 or args.sound_cache_kb < 256 or args.sound_cache_kb > 1536):
        sys.exit("--sound-cache-kb: a multiple of 4 from 256 to 1536")
    if not (args.no_sound_update_half or args.sound_items_ab or args.sound_update_grid or args.sound_update_20ms or
            args.network_only):
        args.sound_update_half = True
        args.sound_close_keep = True
    # (phase ONE-B's items 1, 2 and 5: on by default on the network disc since 2026-11-13, the project plan D127-D129; the
    # console's discs 270/271)
    args.net_players_by_game = args.net_players_by_game or (args.network_mp and not args.no_net_players_by_game)
    args.tcp_stream_4k = args.tcp_stream_4k or (args.network_mp and not args.no_tcp_stream_4k)
    # (phase ND, 2026-11-16: B3's tables and B4's queues, on by default on the network disc; the high-water lines always)
    args.net_diet = args.network_mp and not args.no_net_diet
    # (phase NQ, 2026-11-17: the outgoing queue that grows for a burst, on by default on the network disc)
    args.net_queue_grow = args.network_mp and not args.no_net_queue_grow
    args.net_stacks_8k = args.net_stacks_8k or (args.network_mp and not args.no_net_stacks_8k)
    # (phase S's lean draw: on by default since 2026-11-11, the project plan D93; off in its own A/B, check and parity builds and
    # without the part lists)
    # (PROBE VL: U and FV by window; it builds their switches, which read its flags)
    if "HALO_DC_PROBE_VL" in args.probe_define:
        args.lean_units = args.far_antenna_cut = args.far_transparent_cut = True
    # (PROBE BKL, an internal note: the backlog's packages by window; it builds their switches, which read
    # its flags, and SW1's probe's, whose runtime flags select SW1's items and main's defaults on in every window)
    if "HALO_DC_PROBE_BKL" in args.probe_define:
        if "HALO_DC_PROBE_SW1" not in args.probe_define:
            args.probe_define.append("HALO_DC_PROBE_SW1")
        args.ta_send_no_wback = True
        args.memset_movca_ab = True
        args.static_light_keep = True
        args.surface_decode_lazy = True
    # (phase G2B's U: its check is S's, both on in odd frames)
    args.lean_small_check = args.lean_small_check or args.lean_units_check
    args.lean_small = args.lean_small or not (args.no_lean_small or args.lean_small_ab or args.lean_small_check or
                                              args.lean_small_parity or args.no_model_parts_compiled or
                                              args.network_only)
    # (the flips of 2026-11-05, an internal note: each console-confirmed on dcload; each is off in its own
    # A/B and check builds, which compare it against the same build without it)
    args.structure_list = args.structure_list or not (
        args.no_structure_list or args.structure_list_ab or args.structure_list_alternate or args.structure_list_check or
        args.structure_draws_ab or args.structure_draws_alternate or args.structure_draws_check)
    args.meshlet_setup = args.meshlet_setup or not (args.no_meshlet_setup or args.no_structure_driver)
    args.structure_draws = args.structure_draws or not (
        args.no_structure_draws or args.no_structure_list or args.structure_draws_ab or args.structure_draws_alternate or
        args.structure_draws_check or args.structure_list_ab or args.structure_list_alternate or args.structure_list_check)
    args.fog_fold = args.fog_fold or not (
        args.no_fog_fold or args.fog_fold_check or args.fog_fold_ab or args.no_fog_kernel or args.fog_kernel_ab or
        args.no_structure_driver)
    args.specular_skip = args.specular_skip or not (args.no_specular_skip or args.specular_skip_check or
                                                    args.specular_skip_ab)
    args.transparent_batch = args.transparent_batch or not (args.no_transparent_batch or args.transparent_batch_ab)
    args.transparent_empty = args.transparent_empty or not (args.no_transparent_empty or args.transparent_empty_ab or
                                                            args.transparent_empty_check)
    # (phase GL's glass short path: on by default since 2026-11-14, the project plan D131; off in its own check and A/B builds)
    # (phase R1's King fence: on by default since 2026-11-20, the project plan D198; off in its check, A/B and parity builds, and
    # without --king-batch, which it needs)
    # (phase AO, the project plan D207: on by default since 2026-11-23; an A/B or a check build takes its own)
    args.aim_order = args.aim_order or not (args.no_aim_order or args.aim_order_check or args.aim_order_ab)
    args.aim_players = args.aim_players or not (args.no_aim_players or args.aim_players_check)
    args.king_fence_native = args.king_fence_native or not (
        args.no_king_fence_native or args.king_fence_native_check or args.king_fence_native_ab or
        args.king_fence_native_parity or args.no_king_batch)
    args.glass_short = args.glass_short or not (args.no_glass_short or args.glass_short_check or args.glass_short_ab)
    # (phase TG's glass keep carried across frames: on by default since 2026-11-23, the project plan D208; off in its A/B build,
    # and without GL's keep, which it needs (its check keeps it, with GL's check))
    args.transparent_lean = args.transparent_lean or not (
        args.no_transparent_lean or args.transparent_lean_ab or args.no_glass_short or args.glass_short_ab)
    # (phase GP's glass pane drawn whole: on by default since 2026-11-24, the project plan D210; off in its A/B build and without
    # GL's keep, which it needs)
    args.glass_pane_whole = args.glass_pane_whole or not (
        args.no_glass_pane_whole or args.glass_pane_whole_ab or args.no_glass_short or args.glass_short_ab)
    # (phase PSK: the particle systems' sprites and the light volumes built natively: on by default since 2026-11-24,
    # the project plan D213; off in their check and A/B builds)
    args.particle_native = args.particle_native or not (
        args.no_particle_native or args.particle_native_check or args.particle_native_ab)
    # (phase PX: the particles' walk and sprites once a frame: on by default since 2026-11-28, the project plan D228)
    args.px_particles = not args.no_px_particles
    args.native_prep = not args.no_native_prep
    args.effect_trim = not args.no_effect_trim
    args.light_volume_native = args.light_volume_native or not (
        args.no_light_volume_native or args.light_volume_native_check or args.light_volume_native_ab)
    # (phase BAE2: a map's far versions drawn (D182): on by default since 2026-11-23; off in its A/B build)
    args.far_versions = args.far_versions or not (args.no_far_versions or args.far_versions_ab)
    # (phase GW: a model's generic or chicago group by GL's keep (the fixtures' cones): on by default since 2026-11-14,
    # the project plan D137; off in its own A/B build)
    args.model_transparent_short = args.model_transparent_short or not (args.no_model_transparent_short or
                                                                        args.model_transparent_short_ab)
    # (phase N159: SH's and LI-T's carry of a model group's keep into later frames: on by default since 2026-12-03,
    # the project plan D252, D253, wherever its base is on)
    args.model_transparent_carry = args.model_transparent_carry or (
        args.model_transparent_short and args.transparent_lean and not args.no_model_transparent_carry)
    args.model_transparent_rows = args.model_transparent_rows or (
        args.model_transparent_carry and not args.no_model_transparent_rows)
    args.transparent_short = args.transparent_short or not (
        args.no_transparent_short or args.transparent_short_check or args.transparent_short_ab or
        args.transparent_short_parity)
    args.fp_screen = args.fp_screen or not (args.no_fp_screen or args.fp_screen_ab)
    args.fp_stencil = args.fp_stencil or not (args.no_fp_stencil or args.fp_stencil_ab)
    # (S1 on by default since 2026-11-12, the project plan D118: where --fp-screen and --fp-stencil (variant 0) are, and none of
    # its own probes is asked for)
    args.fp_lean = args.fp_lean or not (args.no_fp_lean or args.fp_lean_ab or args.fp_lean_parity or args.fp_lean_check or
                                        not args.fp_screen or not args.fp_stencil or args.fp_stencil_variant)
    args.scenery_cull = args.scenery_cull or not (args.no_scenery_cull or args.scenery_cull_ab or args.scenery_cull_list)
    args.item_index = args.item_index or not (args.no_item_index or args.item_index_ab)
    args.present_hide = args.present_hide or not (args.no_present_hide or args.present_hide_ab or args.no_floor_kernels)
    args.lit_cache = args.lit_cache or not (args.no_lit_cache or args.opus_small_ab)
    # (the 3-4-view cuts, an internal note: on by default; the A/B builds name their own bits)
    _cuts_ab = args.cuts_ab or args.split_effects_ab
    args.split_flares_off = args.split_flares_off or not (args.no_split_flares_off or _cuts_ab)
    args.split_cone_cut = args.split_cone_cut or not (args.no_split_cone_cut or _cuts_ab)
    args.split_glow_walls = args.split_glow_walls or not (args.no_split_glow_walls or _cuts_ab)
    # (the detail pass: off by default since 2026-11-10, the user, the project plan D70; --split-detail-off turns the cut on)
    args.split_detail_off = args.split_detail_off and not (args.no_split_detail_off or _cuts_ab)
    args.split_fp = args.split_fp or not (args.no_split_fp or _cuts_ab)
    if args.sky_panorama_clouds and not (args.sky_panorama or args.sky_panorama_ab):
        parser.error("--sky-panorama-clouds needs --sky-panorama (or its A/B)")
    # (phase BD280: the ring strip and the cloud deck on by default since 2026-11-20, the project plan D203 and D204; they are drawn
    # over the panorama, so a build without it (--no-sky-panorama, its A/B) or with the frozen-clouds bake has neither)
    args.sky_ring_strip = args.sky_ring_strip or not (args.no_sky_ring_strip or not args.sky_panorama)
    args.sky_cloud_deck = args.sky_cloud_deck or not (args.no_sky_cloud_deck or not args.sky_panorama or
                                                      args.sky_panorama_clouds)
    args.sky_strips = args.sky_strips or not (args.no_sky_strips or not args.sky_panorama or args.small_wins_n131_ab)
    if args.sky_ring_strip and not args.sky_panorama:
        parser.error("--sky-ring-strip needs --sky-panorama (the strip is drawn over the dome)")
    if args.sky_cloud_deck and not args.sky_panorama:
        parser.error("--sky-cloud-deck needs --sky-panorama (the deck is drawn over the dome)")
    if args.sky_cloud_deck and args.sky_panorama_clouds:
        parser.error("--sky-cloud-deck replaces --sky-panorama-clouds: one at a time")
    if args.sky_panorama_ab and (not args.ab or args.sky_panorama):
        parser.error("--sky-panorama-ab needs --ab FRAMES, without --sky-panorama")
    if args.native_sky_ab and not args.ab:
        parser.error("--native-sky-ab needs --ab FRAMES")
    sky_items = (1 if args.sky_strip_reject else 0) | (2 if args.sky_triangle_verdict else 0) | \
        (4 if args.sky_joined_kept else 0)
    if (sky_items or args.sky_items_parity or args.sky_items_ab or args.sky_items_check or
            args.sky_strip_reject_check) and not (args.native_sky or args.native_sky_check or
                                                        args.native_sky_ab):
        parser.error("the sky's items need --native-sky (or --native-sky-check, or --native-sky-ab)")
    if args.preload_first_sight == 0 and not args.no_preload_first_sight:
        args.preload_first_sight = 128
    args.sound_bounce_16k = args.sound_bounce_16k or not args.no_sound_bounce_16k
    args.sprite_cull = args.sprite_cull or not (args.no_sprite_cull or args.sprite_cull_ab or args.small_wins_7_ab)
    args.item_records = args.item_records or not (args.no_item_records or args.item_records_ab or
                                                  args.item_records_check or args.item_records_parity)
    if sum(map(bool, (args.item_records, args.item_records_ab, args.item_records_check,
                      args.item_records_parity))) > 1:
        parser.error("--item-records, -ab, -check and -parity are one at a time")
    if sum(map(bool, (args.scenery_cull, args.scenery_cull_ab, args.scenery_cull_list))) > 1:
        parser.error("--scenery-cull, -ab and -list are one at a time")
    if args.scenery_cull_ab and not args.ab:
        parser.error("--scenery-cull-ab needs --ab FRAMES")
    if sum(map(bool, (args.scenery_records, args.scenery_records_ab, args.scenery_records_check,
                      args.scenery_records_parity))) > 1:
        parser.error("--scenery-records, -ab, -check and -parity are one at a time")
    if args.scenery_records_ab and not args.ab:
        parser.error("--scenery-records-ab needs --ab FRAMES")
    if args.item_records_ab and not args.ab:
        parser.error("--item-records-ab needs --ab FRAMES")
    if args.sky_items_ab and not args.ab:
        parser.error("--sky-items-ab needs --ab FRAMES")
    if args.sky_items_check and not args.native_sky_check:
        parser.error("--sky-items-check needs --native-sky-check")
    if args.sky_skip_magenta and not (args.sky_skip or args.sky_skip_maps or args.sky_skip_ab):
        parser.error("--sky-skip-magenta needs the cut on (not --no-sky-skip-maps)")
    if args.sky_skip_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "sky_skip_ab" and v]
        if not args.ab or args.stalls or args.sky_skip or others:
            parser.error("--sky-skip-ab needs --ab FRAMES, without --sky-skip or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.hidden_sky_ab and (not args.ab or args.hidden_sky or args.sky_count):
        parser.error("--hidden-sky-ab needs --ab FRAMES, without --hidden-sky or --sky-count")
    if args.hidden_sky_rays and not args.sky_count and not args.hidden_sky_ab:
        args.hidden_sky = True  # (the rays are on top of the walk)
    if args.hidden_sky and args.sky_count:
        parser.error("--sky-count draws the sky as today: not with --hidden-sky")
    if args.occlusion_blockers_ab and (not args.ab or args.occlusion_blockers or args.occlusion_cache_ab or
                                       args.occlusion_ab or args.occlusion_large_ab):
        parser.error("--occlusion-blockers-ab needs --ab FRAMES, without --occlusion-blockers or the other occlusion A/B windows")
    if args.occlusion_cache_ab and (not args.ab or args.occlusion_cache or args.occlusion_ab or args.occlusion_large_ab):
        parser.error("--occlusion-cache-ab needs --ab FRAMES, without --occlusion-cache or the other occlusion A/B windows")
    if args.occlusion_cache and not (args.occlusion or args.occlusion_check):
        args.occlusion = True
    if args.occlusion_large_objects and args.occlusion_large_objects_ab:
        parser.error("--occlusion-large-objects-ab is its window's switch: without --occlusion-large-objects")
    if args.occlusion_large_objects_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "occlusion_large_objects_ab" and v]
        if not args.ab or args.stalls or others:
            parser.error("--occlusion-large-objects-ab needs --ab FRAMES, without the other A/B windows (%s)" %
                         ", ".join(others))
    if args.occlusion_merged_spheres and args.occlusion_merged_spheres_ab:
        parser.error("--occlusion-merged-spheres-ab is its window's switch: without --occlusion-merged-spheres")
    if args.occlusion_merged_spheres_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "occlusion_merged_spheres_ab" and v]
        if not args.ab or args.stalls or others:
            parser.error("--occlusion-merged-spheres-ab needs --ab FRAMES, without the other A/B windows (%s)" %
                         ", ".join(others))
    if not 4 <= args.occlusion_big_grid <= 11:
        parser.error("--occlusion-big-grid: 4 to 11")
    if args.occlusion_large and not (args.occlusion or args.occlusion_check):
        args.occlusion = True
    if args.occlusion_check and args.occlusion:
        parser.error("--occlusion-check counts without culling: not with --occlusion")
    if args.visibility_kernel_ab and (not args.ab or args.stalls or args.visibility_kernel or
                                      args.no_visibility_kernel or args.visibility_kernel_check or args.phase_n_ab or args.phase_n_tiers_ab or
                                      args.phase_n_ladder_ab or args.phase_n_floor_ab or args.floor_kernels_ab or
                                      args.tick_work_ab or args.preparation_once_ab):
        parser.error("--visibility-kernel-ab needs --ab FRAMES, without --visibility-kernel, --no-visibility-kernel, "
                     "its check or the other A/B windows")
    if args.no_visibility_kernel and (args.visibility_kernel or args.visibility_kernel_check):
        parser.error("--no-visibility-kernel with --visibility-kernel or its check")
    if args.transparent_kernel_ab and (not args.ab or args.stalls or args.transparent_kernel or args.no_transparent_kernel or args.phase_n_ab or
                                       args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                       args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab):
        parser.error("--transparent-kernel-ab needs --ab FRAMES, without --transparent-kernel, --no-transparent-kernel or the "
                     "other A/B windows")
    if args.transparent_stages and (args.no_transparent_kernel or args.transparent_kernel_ab):
        parser.error("--transparent-stages needs the transparent kernel on (not --no-transparent-kernel or "
                     "--transparent-kernel-ab)")
    if args.transparent_stages and args.no_transparent_stages:
        parser.error("--transparent-stages and --no-transparent-stages are opposites")
    if args.transparent_stages_ab and (not args.ab or args.stalls or args.transparent_stages or args.no_transparent_stages or
                                       args.no_transparent_kernel or args.transparent_kernel_ab or args.phase_n_ab or
                                       args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                       args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                                       args.interpolation_ab):
        parser.error("--transparent-stages-ab needs --ab FRAMES and the transparent kernel, without "
                     "--transparent-stages or the other A/B windows")
    if args.transparent_draw and (args.no_transparent_stages or args.no_transparent_kernel or args.transparent_kernel_ab):
        parser.error("--transparent-draw needs the transparent stages on (not --no-transparent-stages)")
    if args.transparent_draw_ab and (not args.ab or args.stalls or args.transparent_stages or args.no_transparent_stages or
                                     args.transparent_stages_ab or args.transparent_draw or
                                     args.no_transparent_kernel or args.transparent_kernel_ab or args.phase_n_ab or
                                     args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                     args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                                     args.interpolation_ab):
        parser.error("--transparent-draw-ab needs --ab FRAMES and the transparent kernel, without "
                     "--transparent-stages, --transparent-draw or the other A/B windows")
    if (args.transparent_record or args.transparent_record_ab) and (args.no_transparent_stages or
                                                                    args.no_transparent_kernel or
                                                                    args.transparent_kernel_ab or
                                                                    args.transparent_stages_ab or
                                                                    args.transparent_draw_ab):
        parser.error("--transparent-record needs the transparent stages on (not --no-transparent-stages or their A/Bs)")
    if args.transparent_record and args.no_transparent_record:
        parser.error("--transparent-record and --no-transparent-record are opposites")
    if args.transparent_record_ab and (not args.ab or args.stalls or args.transparent_record or
                                       args.no_transparent_record or args.phase_n_ab or
                                       args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                       args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                                       args.interpolation_ab):
        parser.error("--transparent-record-ab needs --ab FRAMES, without --transparent-record, "
                     "--no-transparent-record or the other A/B windows")
    # (on by default since 2026-10-29: here, before the checks that need it; not with its own A/B or without the stages)
    args.transparent_fused = args.transparent_fused or not (
        args.no_transparent_fused or args.transparent_fused_ab or args.no_transparent_stages or
        args.no_transparent_kernel or args.transparent_kernel_ab or args.transparent_stages_ab or args.transparent_draw_ab)
    if (args.transparent_fused or args.transparent_fused_ab) and (args.no_transparent_stages or
                                                                  args.no_transparent_kernel or
                                                                  args.transparent_kernel_ab or
                                                                  args.transparent_stages_ab or
                                                                  args.transparent_draw_ab):
        parser.error("--transparent-fused needs the transparent stages on (not --no-transparent-stages or their A/Bs)")
    if args.transparent_fused_ab and (not args.ab or args.stalls or args.transparent_fused or args.phase_n_ab or
                                      args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                      args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                                      args.interpolation_ab or args.transparent_record_ab):
        parser.error("--transparent-fused-ab needs --ab FRAMES, without --transparent-fused or the other A/B windows")
    if args.transparent_view_reject_ab and (not args.ab or args.transparent_view_reject):
        parser.error("--transparent-view-reject-ab needs --ab FRAMES, without --transparent-view-reject")
    if args.transparent_fused_interleaved and not args.transparent_fused:
        parser.error("--transparent-fused-interleaved needs --transparent-fused")
    if args.transparent_fused_interleaved_ab and (not args.ab or not args.transparent_fused or
                                                  args.transparent_fused_interleaved or args.transparent_fused_ab):
        parser.error("--transparent-fused-interleaved-ab needs --ab FRAMES and --transparent-fused, without "
                     "--transparent-fused-interleaved or --transparent-fused-ab")
    # (phase V, on by default since 2026-11-12: the project plan D106; it rides on K1's body, so off with it)
    args.transparent_fused_view = args.transparent_fused_view or (
        args.transparent_fused and not (args.no_transparent_fused_view or args.transparent_fused_view_ab))
    if (args.transparent_fused_view or args.transparent_fused_view_ab) and not args.transparent_fused:
        parser.error("--transparent-fused-view and --transparent-fused-view-ab need --transparent-fused")
    if args.transparent_fused_view_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "transparent_fused_view_ab" and v]
        if not args.ab or args.stalls or args.transparent_fused_view or others:
            parser.error("--transparent-fused-view-ab needs --ab FRAMES, without its switch or the other A/B windows "
                         "(%s)" % ", ".join(others))
    if args.transparent_fused_check and not args.transparent_fused:
        parser.error("--transparent-fused-check needs --transparent-fused")
    args.native_transparent_structure = args.native_transparent_structure or (
        args.transparent_fused and not (args.no_native_transparent_structure or args.native_transparent_structure_ab or
                                        args.native_transparent_structure_check or
                                        args.native_transparent_structure_parity))
    args.occlusion_batch = args.occlusion_batch or not (
        args.no_occlusion_batch or args.small_wins_7_ab or args.no_occlusion or args.no_occlusion_blockers)
    args.lights_once = args.lights_once or not (args.no_lights_once or args.small_wins_8_ab)
    args.sphere_memo = args.sphere_memo or not (args.no_sphere_memo or args.small_wins_8_ab)
    args.marker_memo = args.marker_memo or not (args.no_marker_memo or args.small_wins_8_ab)
    args.lod_hysteresis = args.lod_hysteresis or not (args.no_lod_hysteresis or args.far_cover_ab)
    args.material_slot = args.material_slot or not (args.no_material_slot or args.small_wins_7_ab)
    args.digest_prefetch = args.digest_prefetch or not (args.no_digest_prefetch or args.small_wins_7_ab)
    args.fp_baked = args.fp_baked or not (args.no_fp_baked or args.fp_baked_ab or args.no_floor_kernels or
                                          args.no_floor_models)
    native_ts = (args.native_transparent_structure, args.native_transparent_structure_ab,
                 args.native_transparent_structure_check, args.native_transparent_structure_parity)
    args.transparent_hidden = args.transparent_hidden or (args.native_transparent_structure and not (
        args.no_transparent_hidden or args.transparent_hidden_count or args.transparent_hidden_ab or
        args.transparent_hidden_check or args.transparent_hidden_parity))
    if sum(map(bool, native_ts)) > 1:
        parser.error("--native-transparent-structure, -ab, -check and -parity are one at a time")
    if any(native_ts) and not args.transparent_fused:
        parser.error("--native-transparent-structure needs K1's fused body (--transparent-fused, on by default)")
    if args.native_transparent_structure_cull and not any(native_ts):
        parser.error("--native-transparent-structure-cull needs --native-transparent-structure, -ab, -check or -parity")
    if args.self_illumination_plasma and not args.self_illumination_xbox:
        parser.error("--self-illumination-plasma needs --self-illumination-xbox")
    if args.self_illumination_plasma_every < 1:
        parser.error("--self-illumination-plasma-every N: N is 1 or more")
    transparent_hidden = (args.transparent_hidden, args.transparent_hidden_count, args.transparent_hidden_ab,
                          args.transparent_hidden_check, args.transparent_hidden_parity)
    if sum(map(bool, transparent_hidden)) > 1:
        parser.error("--transparent-hidden, -count, -ab, -check and -parity are one at a time")
    if args.transparent_hidden_portal and not any(transparent_hidden):
        parser.error("--transparent-hidden-portal needs --transparent-hidden, -count, -ab, -check or -parity")
    if args.transparent_hidden_walls and not args.transparent_hidden_count:
        parser.error("--transparent-hidden-walls is a probe of --transparent-hidden-count")
    # (N44's self-illumination and composites on by default since 2026-11-04: the project plan D47 and D48)
    args.self_illumination_xbox = args.self_illumination_xbox or not args.no_self_illumination_xbox
    args.self_illumination_plasma = args.self_illumination_plasma or not (args.no_self_illumination_plasma or
                                                                          args.no_self_illumination_xbox)
    args.transparent_composite = args.transparent_composite or not args.no_transparent_composite
    if args.self_illumination_ab and not args.ab:
        parser.error("--self-illumination-ab needs --ab FRAMES")
    if args.self_illumination_ab:
        args.self_illumination_xbox = args.self_illumination_plasma = True
    if args.transparent_composite_ab and not args.ab:
        parser.error("--transparent-composite-ab needs --ab FRAMES")
    if args.glow_bake_ab and not args.ab:
        parser.error("--glow-bake-ab needs --ab FRAMES")
    if args.transparent_composite_ab:
        args.transparent_composite = True
    # (phase BD280: the teleporter's band and Beaver Creek's water on by default since 2026-11-20, the project plan D200 and D201: the
    # band is a composite, so a build without composites has neither)
    args.shield_band = args.shield_band or not (args.no_shield_band or not args.transparent_composite)
    args.water_ripple = args.water_ripple or not args.no_water_ripple
    args.plasma_pattern = args.plasma_pattern or not args.no_plasma_pattern
    args.flare_half_rate = args.flare_half_rate or not args.no_flare_half_rate
    args.small_glass_pass = args.small_glass_pass or not args.no_small_glass_pass
    args.flare_half_rate_2v = args.flare_half_rate and (args.flare_half_rate_2v or not args.no_flare_half_rate_2v)
    if args.shield_band and not args.transparent_composite:
        parser.error("--shield-band is with --transparent-composite (on by default)")
    if args.transparent_hidden_ab and not args.ab:
        parser.error("--transparent-hidden-ab needs --ab FRAMES")
    if args.transparent_hidden_blocker_least_ab and not (args.ab and args.transparent_hidden_blocker_least > 0):
        parser.error("--transparent-hidden-blocker-least-ab needs --ab FRAMES and --transparent-hidden-blocker-least N")
    if args.native_transparent_structure_ab and not args.ab:
        parser.error("--native-transparent-structure-ab needs --ab FRAMES")
    if args.transparent_record_check and (args.no_transparent_record or args.transparent_record_ab or
                                          args.no_transparent_stages or args.no_transparent_kernel or
                                          args.transparent_kernel_ab or args.transparent_stages_ab or
                                          args.transparent_draw_ab):
        parser.error("--transparent-record-check needs the record on (not --no-transparent-record, its A/B or "
                     "the stages off)")
    if args.interpolation_ab and (not args.ab or args.stalls or args.interpolation or args.tick_15hz_proxy or
                                  args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                                  args.transparent_kernel_ab or args.phase_n_ab or args.phase_n_tiers_ab or
                                  args.phase_n_ladder_ab or args.phase_n_floor_ab):
        parser.error("--interpolation-ab needs --ab FRAMES, without --interpolation or the other A/B windows")
    if args.tier_b_ab and (not args.ab or args.stalls or args.phase_n_ab or args.phase_n_tiers_ab or
                           args.phase_n_ladder_ab or args.phase_n_floor_ab or args.floor_kernels_ab or
                           args.tick_work_ab or args.preparation_once_ab or args.transparent_kernel_ab or
                           args.transparent_stages_ab or args.interpolation_ab or args.setup_at_load_ab or
                           args.small_gains_ab or args.small_gains_2_ab):
        parser.error("--tier-b-ab needs --ab FRAMES, without the other A/B windows")
    if args.hud_ab and (not args.ab or args.stalls or args.hud_panels or args.hud_batch or args.no_native_hud or
                        args.interpolation_ab or args.floor_kernels_ab or args.tick_work_ab or
                        args.preparation_once_ab or args.transparent_kernel_ab or args.phase_n_ab or
                        args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab):
        parser.error("--hud-ab needs --ab FRAMES and the native HUD, without --hud-panels, --hud-batch or the other "
                     "A/B windows")
    if args.cuts_ab and (not args.ab or args.stalls or args.split_effects_ab or args.split_cone_cut or
                         args.split_flares_off or args.split_glow_walls or args.split_detail_off or args.split_fp):
        parser.error("--cuts-ab needs --ab FRAMES, without --split-effects-ab, the cuts' own switches or --stalls")
    if args.split_effects_ab and (not args.ab or args.stalls or args.split_cone_cut or args.split_flares_off):
        parser.error("--split-effects-ab needs --ab FRAMES, without --split-cone-cut, --split-flares-off or --stalls")
    if args.split_cone_cut and args.split_cone_metres <= 0:
        parser.error("--split-cone-metres is a distance above 0")
    if args.king_ab and (not args.ab or args.stalls or args.king_batch or args.hud_ab or args.small_kernels_ab or
                         args.interpolation_ab or args.floor_kernels_ab or args.tick_work_ab or
                         args.preparation_once_ab or args.transparent_kernel_ab or args.phase_n_ab or
                         args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or args.tier_b_ab):
        parser.error("--king-ab needs --ab FRAMES, without --king-batch or the other A/B windows")
    if args.geom_v2_ab and (not args.ab or args.stalls or args.no_geom_v2):
        parser.error("--geom-v2-ab needs --ab FRAMES, without --no-geom-v2 or --stalls")
    if args.geom_v2_check and (args.no_floor_kernels or args.no_geom_v2 or args.geom_v2_ab):
        parser.error("--geom-v2-check needs the floor kernels and version 2 on: not with --no-floor-kernels, "
                     "--no-geom-v2 or --geom-v2-ab")
    if args.decals_shared_life_ab and (not args.ab or args.stalls or args.decals_shared_life or args.native_decals_ab):
        parser.error("--decals-shared-life-ab needs --ab FRAMES, without --decals-shared-life or --native-decals-ab")
    if args.native_decals_check and not args.native_decals:
        parser.error("--native-decals-check needs --native-decals")
    if args.native_decals_ab and (not args.ab or args.stalls or args.native_decals):
        parser.error("--native-decals-ab needs --ab FRAMES, without --native-decals")
    if sum(map(bool, (args.decals_native, args.decals_native_check, args.decals_native_ab))) > 1:
        parser.error("--decals-native, --decals-native-check and --decals-native-ab: one of them")
    if (args.decals_native or args.decals_native_check or args.decals_native_ab) and (
            args.native_decals_check or args.native_decals_ab or args.no_native_decals or args.decals_shared_life_ab):
        parser.error("--decals-native needs the retained decal list: --native-decals, not its check, A/B or --no-native-decals")
    if args.decals_native_ab and (not args.ab or args.stalls):
        parser.error("--decals-native-ab needs --ab FRAMES, without --stalls")
    if (args.decals_native_clip or args.decals_native_clip_ab) and (
            args.no_decals_native or args.no_native_decals or args.native_decals_check or args.native_decals_ab):
        parser.error("--decals-native-clip needs the pass: --decals-native (on by default), not --no-decals-native")
    if args.decals_native_clip and args.decals_native_clip_ab:
        parser.error("--decals-native-clip and its A/B: one of them")
    if args.decals_native_clip_ab and (not args.ab or args.stalls or args.decals_native_ab or args.decals_native_check):
        parser.error("--decals-native-clip-ab needs --ab FRAMES, without --stalls, --decals-native-ab or -check")
    if args.gt_ab_nulls:
        args.gt_ab = True
    if args.dvb_ab_nulls:
        args.dvb_ab = True
    if args.dvb_ab and (not args.ab or args.stalls or args.dead_view_freeze or args.dead_view_lean or args.dead_view_black or
                        args.dv_ab or args.gt_ab):
        parser.error("--dvb-ab needs --ab FRAMES, without --stalls, --gt-ab, --dv-ab or the switches it tries")
    if args.dead_view_black and (args.dead_view_freeze or args.dead_view_lean):
        parser.error("--dead-view-black, --dead-view-freeze and --dead-view-lean: one of them")
    if args.dv_ab_nulls:
        args.dv_ab = True
    if args.dv_ab and (not args.ab or args.stalls or args.dead_view_freeze or args.dead_view_lean or args.gt_ab):
        parser.error("--dv-ab needs --ab FRAMES, without --stalls, --gt-ab or the switches it tries")
    if not (args.no_dead_view_black or args.dead_view_freeze or args.dead_view_lean or args.dvb_ab or args.dv_ab or
            args.gt_ab):
        # DV-B on by default (the user, 2026-12-13; the project plan D-next (DV-B)); the A/B and the other two dead-view switches' own builds keep their tables
        args.dead_view_black = True
    if args.dead_view_freeze and args.dead_view_lean:
        parser.error("--dead-view-freeze and --dead-view-lean: one of them")
    if args.fn_ab_nulls:
        args.fn_ab = True
    if args.fn_ab and (not args.ab or args.stalls or args.flare_native):
        parser.error("--fn-ab needs --ab FRAMES, without --stalls or --flare-native")
    # FN on by default since 2026-12-13 (the project plan D-next (FN)); --no-flare-native bisects; --fn-ab toggles it by window
    if not args.no_flare_native and not args.fn_ab:
        args.flare_native = True
    if args.gt_gallery and (args.gt_ab or args.glass_flat or args.glass_off or args.own_body_least or args.particle_quarter):
        parser.error("--gt-gallery sets the GT rules by gallery state: not with --gt-ab or the rules' switches")
    if args.gt_ab and (not args.ab or args.stalls or args.glass_flat or args.glass_off or args.own_body_least or
                       args.particle_quarter):
        parser.error("--gt-ab needs --ab FRAMES, without --stalls or the switches it tries")
    if args.sw4_ab and (not args.ab or args.stalls or args.bench_clock or args.copies_shz_small or args.pvr_state_words):
        parser.error("--sw4-ab needs --ab FRAMES, without --stalls or the switches it tries")
    if (args.copies_shz_small or args.sw4_ab) and args.sh4zam == "off":
        parser.error("--copies-shz-small (and --sw4-ab) are dc_sh4zam.c's: not with --sh4zam off")
    if args.sw3_ab:
        args.model_lights_ref_ab = args.memset_movca_ab = True
    if args.corpse_ray_keep and args.no_corpse_ray_keep:
        parser.error("--corpse-ray-keep and --no-corpse-ray-keep are opposites")
    if args.corpse_ray_keep_check and (args.no_corpse_ray_keep or args.corpse_ray_keep_ab):
        parser.error("--corpse-ray-keep-check is --corpse-ray-keep with its check: not --no-corpse-ray-keep or its A/B")
    if args.corpse_ray_keep_ab and (args.corpse_ray_keep or args.no_corpse_ray_keep or not args.ab or args.stalls):
        parser.error("--corpse-ray-keep-ab needs --ab FRAMES, without --stalls, and not --corpse-ray-keep or its --no-")
    if args.model_lights_ref_check and (args.model_lights_ref or args.model_lights_ref_ab):
        parser.error("--model-lights-ref-check is --model-lights-ref with its check: not with it or its A/B")
    if args.memset_movca_check and (args.memset_movca or args.memset_movca_ab or args.sh4zam == "off"):
        parser.error("--memset-movca-check is --memset-movca with its check, with --sh4zam: not with it or its A/B")
    if args.model_lights_ref and args.model_lights_ref_ab or args.memset_movca and args.memset_movca_ab:
        parser.error("--model-lights-ref and --memset-movca: on, or their A/B windows, not both")
    if (args.model_lights_ref_ab or args.memset_movca_ab) and (not args.ab or args.stalls):
        parser.error("--model-lights-ref-ab, --memset-movca-ab and --sw3-ab need --ab FRAMES, without --stalls")
    if (args.memset_movca or args.memset_movca_ab) and args.sh4zam == "off":
        parser.error("--memset-movca is dc_sh4zam.c's: not with --sh4zam off")
    if args.native_flares_check and (args.no_native_flares or args.native_flares_ab):
        parser.error("--native-flares-check needs the native flares, not --no-native-flares or --native-flares-ab")
    if args.flare_occlusion and args.no_native_flares:
        parser.error("--flare-occlusion needs --native-flares")
    if args.native_flares_ab and (not args.ab or args.stalls):
        parser.error("--native-flares-ab needs --ab FRAMES, without --stalls")
    if args.hud_retained_wide_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "hud_retained_wide_ab" and v]
        if not args.ab or args.stalls or args.hud_retained_wide or args.hud_retained_wide_check or others:
            parser.error("--hud-retained-wide-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.hud_half_rate_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "hud_half_rate_ab" and v]
        if not args.ab or args.stalls or args.hud_half_rate or args.hud_half_rate_check or others:
            parser.error("--hud-half-rate-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.hud_half_rate_ab_nulls and not args.hud_half_rate_ab:
        parser.error("--hud-half-rate-ab-nulls needs --hud-half-rate-ab")
    if (args.hud_half_rate or args.hud_half_rate_check or args.hud_half_rate_ab) and args.no_native_hud:
        parser.error("--hud-half-rate needs the native HUD")
    if args.hud_half_rate_2v and args.no_hud_half_rate_2v:
        parser.error("--hud-half-rate-2v and --no-hud-half-rate-2v")
    if args.ha2v_start is not None and args.no_hud_half_rate_2v:
        parser.error("--ha2v-start is the A/B's variable: not with --no-hud-half-rate-2v")
    if args.hud_half_rate and args.hud_half_rate_check:
        parser.error("--hud-half-rate-check is the check build: not with --hud-half-rate")
    if (args.hud_retained_wide or args.hud_retained_wide_check or args.hud_retained_wide_ab) and args.no_native_hud:
        parser.error("--hud-retained-wide and --hud-retained-wide-check need the native HUD")
    if args.hud_retained_wide and args.hud_retained_wide_check:
        parser.error("--hud-retained-wide-check is the check build: not with --hud-retained-wide")
    if args.hud_panels_check and not args.hud_panels:
        parser.error("--hud-panels-check needs --hud-panels")
    if (args.hud_panels or args.hud_batch or args.hud_ab) and args.no_native_hud:
        parser.error("--hud-panels, --hud-batch and --hud-ab need the native HUD")
    if args.small_wins_3_ab and (not args.ab or args.stalls or args.collision_log_off or args.antenna_math or
                                 args.clear_quad or args.fade_ftrv or args.small_kernels_ab or args.hud_ab or
                                 args.interpolation_ab or args.floor_kernels_ab or args.tick_work_ab or
                                 args.preparation_once_ab or args.transparent_kernel_ab or args.phase_n_ab or
                                 args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                 args.tier_b_ab):
        parser.error("--small-wins-3-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.small_wins_4_ab and (not args.ab or args.stalls or args.teleporter_index or args.small_wins_3_ab or
                                 args.setup_once_a_frame or args.setup_once_ab or args.setup_once_check or
                                 args.small_kernels_ab or args.hud_ab or args.king_ab or
                                 args.interpolation_ab or args.floor_kernels_ab or args.tick_work_ab or
                                 args.preparation_once_ab or args.transparent_kernel_ab or args.phase_n_ab or
                                 args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                 args.tier_b_ab):
        parser.error("--small-wins-4-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.teleporter_index_check and not args.teleporter_index:
        parser.error("--teleporter-index-check needs --teleporter-index")
    if args.small_wins_5_ab and (not args.ab or args.stalls or args.lights_skip or args.small_wins_4_ab or
                                 args.small_wins_3_ab or args.small_kernels_ab or args.hud_ab or args.king_ab or
                                 args.interpolation_ab or args.floor_kernels_ab or args.tick_work_ab or
                                 args.preparation_once_ab or args.transparent_kernel_ab or args.phase_n_ab or
                                 args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                 args.tier_b_ab):
        parser.error("--small-wins-5-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if args.small_wins_6_ab and (not args.ab or args.stalls or args.glyph_cache or args.crosshair_stagger or
                                 args.nav_stagger or args.small_wins_5_ab or
                                 args.small_wins_4_ab or args.small_wins_3_ab or args.small_kernels_ab or
                                 args.hud_ab or args.king_ab or args.interpolation_ab or args.floor_kernels_ab or
                                 args.tick_work_ab or args.preparation_once_ab or args.transparent_kernel_ab or
                                 args.phase_n_ab or args.phase_n_tiers_ab or args.phase_n_ladder_ab or
                                 args.phase_n_floor_ab or args.tier_b_ab):
        parser.error("--small-wins-6-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if args.small_wins_7_ab and (not args.ab or args.stalls or args.occlusion_batch or args.material_slot or args.digest_prefetch or
                                 args.small_wins_6_ab or
                                 args.small_wins_5_ab or args.small_wins_4_ab or args.small_wins_3_ab or
                                 args.small_kernels_ab or args.hud_ab or args.king_ab or args.interpolation_ab or
                                 args.floor_kernels_ab or args.tick_work_ab or args.preparation_once_ab or
                                 args.transparent_kernel_ab or args.phase_n_ab or args.phase_n_tiers_ab or
                                 args.phase_n_ladder_ab or args.phase_n_floor_ab or args.tier_b_ab or
                                 args.fk_two_in_flight_ab):
        parser.error("--small-wins-7-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.small_wins_8_ab and (not args.ab or args.stalls or args.lights_once or args.sphere_memo or args.marker_memo or args.small_wins_7_ab or
                                 args.small_wins_6_ab or args.small_wins_5_ab or args.small_wins_4_ab or
                                 args.small_wins_3_ab or args.small_kernels_ab or args.hud_ab or args.king_ab or
                                 args.interpolation_ab or args.floor_kernels_ab or args.tick_work_ab or
                                 args.preparation_once_ab or args.transparent_kernel_ab or args.phase_n_ab or
                                 args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                 args.tier_b_ab or args.fk_two_in_flight_ab):
        parser.error("--small-wins-8-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if (args.structure_draws_ab or args.structure_draws_alternate or args.structure_draws_check) and (
            args.structure_list_check or (args.structure_draws_ab and (args.structure_draws_alternate or
                                                                       args.structure_draws_check or
                                                                       args.structure_list_alternate))):
        parser.error("--structure-draws-ab, -alternate and -check: one at a time, without --structure-list-check")
    if args.structure_draws_ab and not args.ab:
        parser.error("--structure-draws-ab needs --ab FRAMES")
    if args.structure_list_ab and (not args.ab or args.structure_list_alternate or args.stalls or args.small_wins_8_ab or
                                   args.small_wins_7_ab or args.small_wins_6_ab or args.small_wins_5_ab or
                                   args.small_wins_4_ab or args.small_wins_3_ab or args.small_kernels_ab or
                                   args.hud_ab or args.king_ab or args.interpolation_ab or args.floor_kernels_ab or
                                   args.tick_work_ab or args.preparation_once_ab or args.transparent_kernel_ab or
                                   args.phase_n_ab or args.phase_n_tiers_ab or args.phase_n_ladder_ab or
                                   args.phase_n_floor_ab or args.tier_b_ab or args.fk_two_in_flight_ab):
        parser.error("--structure-list-ab needs --ab FRAMES, without the other A/B windows")
    if args.sound_items_ab and (not args.ab or args.stalls or args.sound_cache_dma or args.sound_long_lead or args.sound_gains_on_change or args.sound_settle_memo or args.sound_update_20ms or args.sound_update_grid or args.sound_update_half or args.sound_close_keep or args.sound_wake_prompt or args.small_wins_8_ab or
                                args.small_wins_7_ab or args.small_wins_6_ab or args.small_wins_5_ab or
                                args.small_wins_4_ab or args.small_wins_3_ab or args.small_kernels_ab or
                                args.hud_ab or args.king_ab or args.interpolation_ab or args.floor_kernels_ab or
                                args.tick_work_ab or args.preparation_once_ab or args.transparent_kernel_ab or
                                args.phase_n_ab or args.phase_n_tiers_ab or args.phase_n_ladder_ab or
                                args.phase_n_floor_ab or args.tier_b_ab or args.fk_two_in_flight_ab):
        parser.error("--sound-items-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.pair_emit_ab and (not args.ab or args.stalls or args.pair_emit or args.small_wins_8_ab or
                              args.small_wins_7_ab or args.small_wins_6_ab or args.sound_items_ab or
                              args.fk_two_in_flight_ab):
        parser.error("--pair-emit-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if args.specular_skip_ab and (not args.ab or args.stalls or args.specular_skip or args.specular_skip_check or
                                  args.pair_emit_ab or args.small_wins_8_ab or args.small_wins_7_ab or
                                  args.sound_items_ab or args.fk_two_in_flight_ab):
        parser.error("--specular-skip-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.n76_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "n76_ab" and v]
        if not args.ab or args.stalls or args.groups_pipelined or args.int16_two or args.near_walk_two or others:
            parser.error("--n76-ab needs --ab FRAMES, without its switches or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.occlusion_grid_64 and args.no_occlusion_grid_64:
        parser.error("--occlusion-grid-64 and --no-occlusion-grid-64 together")
    if args.occlusion_grid_64_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "occlusion_grid_64_ab" and v]
        if not args.ab or args.stalls or args.occlusion_grid_64 or others:
            parser.error("--occlusion-grid-64-ab needs --ab FRAMES, without --occlusion-grid-64 or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.small_wins_22_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "small_wins_22_ab" and v]
        if not args.ab or args.stalls or args.transparent_empty_fast or args.occlusion_eight or args.popcount_inline or \
                others:
            parser.error("--small-wins-22-ab needs --ab FRAMES, without its switches or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.transparent_empty_fast_check and not args.transparent_empty_fast:
        parser.error("--transparent-empty-fast-check needs --transparent-empty-fast")
    if (args.transparent_empty_fast or args.small_wins_22_ab) and not args.transparent_empty:
        parser.error("--transparent-empty-fast needs --transparent-empty (on by default)")
    if args.small_wins_20_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "small_wins_20_ab" and v]
        if not args.ab or args.stalls or args.frustum_camera_once or args.objects_walked_once or others:
            parser.error("--small-wins-20-ab needs --ab FRAMES, without its switches or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.glyph_cache_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "glyph_cache_ab" and v]
        if not args.ab or args.stalls or args.glyph_cache or others:
            parser.error("--glyph-cache-ab needs --ab FRAMES, without --glyph-cache or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.view_tiles_kept_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "view_tiles_kept_ab" and v]
        if not args.ab or args.stalls or args.view_tiles_kept or others:
            parser.error("--view-tiles-kept-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.test_flag_turn is not None and (not args.test_flag_look or args.test_flag_turn == 0 or args.test_flag_turn > 5):
        parser.error("--test-flag-turn [1-5] needs --test-flag-look DISTANCE")
    if args.nav_meter_off_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "nav_meter_off_ab" and v]
        if not args.ab or args.stalls or args.nav_meter_off or others:
            parser.error("--nav-meter-off-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.hud_run_copy_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "hud_run_copy_ab" and v]
        if not args.ab or args.stalls or args.hud_run_copy or others:
            parser.error("--hud-run-copy-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.static_light_memo_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "static_light_memo_ab" and v]
        if not args.ab or args.stalls or args.static_light_memo or others:
            parser.error("--static-light-memo-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.static_light_memo_check and not args.static_light_memo:
        parser.error("--static-light-memo-check needs --static-light-memo")
    if args.hud_run_copy_check and not args.hud_run_copy:
        parser.error("--hud-run-copy-check needs --hud-run-copy")
    args.meter_bake_cache = args.meter_bake_cache or not (args.no_meter_bake_cache or args.meter_bake_cache_ab)
    if args.meter_bake_cache_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "meter_bake_cache_ab" and v]
        if not args.ab or args.stalls or args.meter_bake_cache or others:
            parser.error("--meter-bake-cache-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.needles_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "needles_ab" and v]
        if not args.ab or args.stalls or args.fp_glass_one_pass or args.fp_see_through_flat or others:
            parser.error("--needles-ab needs --ab FRAMES, without its switches or the other A/B windows (%s)" %
                         ", ".join(others))
    args.meter_vertex_lean = args.meter_vertex_lean and not args.no_meter_vertex_lean
    if args.meter_vertex_lean_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "meter_vertex_lean_ab" and v]
        if not args.ab or args.stalls or args.meter_vertex_lean or others:
            parser.error("--meter-vertex-lean-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.meter_bake_cache_check and not args.meter_bake_cache:
        parser.error("--meter-bake-cache-check needs --meter-bake-cache")
    if args.hud_text_quads_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "hud_text_quads_ab" and v]
        if not args.ab or args.stalls or args.hud_text_quads or others:
            parser.error("--hud-text-quads-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.walk_kept_big and not args.walk_kept:
        parser.error("--walk-kept-big needs --walk-kept")
    if args.pvr_table_fog_ab_alt and not args.pvr_table_fog_ab:
        parser.error("--pvr-table-fog-ab-alt needs --pvr-table-fog-ab")
    if args.pvr_table_fog_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "pvr_table_fog_ab" and v]
        if not args.ab or args.stalls or args.pvr_table_fog or others:
            parser.error("--pvr-table-fog-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.walk_kept_big_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "walk_kept_big_ab" and v]
        if not args.ab or args.stalls or args.walk_kept_big or not args.walk_kept or others:
            parser.error("--walk-kept-big-ab needs --ab FRAMES and --walk-kept (on by default), without its "
                         "switch or the other A/B windows (%s)" % ", ".join(others))
    if args.walk_kept_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "walk_kept_ab" and v]
        if not args.ab or args.stalls or args.walk_kept or others:
            parser.error("--walk-kept-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.split_lod_scale_repeat and not args.split_lod_scale_ab:
        parser.error("--split-lod-scale-repeat needs --split-lod-scale-ab")
    if args.split_lod_scale_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "split_lod_scale_ab" and v]
        if not args.ab or args.stalls or args.split_lod_explicit or args.no_split_lod_scale or others:
            parser.error("--split-lod-scale-ab needs --ab FRAMES, without --split-lod-scale, --no-split-lod-scale or the "
                         "other A/B windows (%s)" % ", ".join(others))
    if args.lean_small_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "lean_small_ab" and v]
        if not args.ab or args.stalls or args.lean_small or args.lean_small_check or args.lean_small_parity or others:
            parser.error("--lean-small-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if sum(map(bool, (args.lean_small, args.lean_small_check, args.lean_small_parity))) > 1:
        parser.error("--lean-small, --lean-small-check and --lean-small-parity: one at a time")
    if (args.lean_small or args.lean_small_ab or args.lean_small_check or args.lean_small_parity) and \
            args.no_model_parts_compiled:
        parser.error("--lean-small draws from the part lists: not with --no-model-parts-compiled")
    if args.lean_units and args.lean_units_check:
        parser.error("--lean-units and --lean-units-check: one at a time")
    if (args.lean_units or args.lean_units_check) and not (
            args.lean_small or args.lean_small_check):
        parser.error("--lean-units draws by S's short path: not without --lean-small")
    if args.meshlet_boxes_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "meshlet_boxes_ab" and v]
        if not args.ab or args.stalls or args.meshlet_boxes or others:
            parser.error("--meshlet-boxes-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.still_nodes_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "still_nodes_ab" and v]
        if not args.ab or args.stalls or args.still_nodes or args.still_nodes_check or others:
            parser.error("--still-nodes-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.ldb_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "ldb_ab" and v]
        if not args.ab or args.stalls or args.flare_lights_off or args.flare_lights_off_check or \
                args.inert_fixtures or args.inert_fixtures_check or args.native_fixtures or args.fixture_doubles or \
                others or not 1 <= args.ldb_ab <= 4:
            parser.error("--ldb-ab STEPS (1-4) needs --ab FRAMES, without the steps' switches or the other A/B "
                         "windows (%s)" % ", ".join(others))
    if args.held_weapon_flares_fp and not args.held_weapon_flares:
        parser.error("--held-weapon-flares-fp is with --held-weapon-flares")
    if args.held_weapon_flares_markers and not args.held_weapon_flares:
        parser.error("--held-weapon-flares-markers is with --held-weapon-flares")
    if args.held_weapon_flares_markers and args.held_weapon_flares_fp:
        parser.error("--held-weapon-flares-markers and --held-weapon-flares-fp are two versions: one at a time")
    if (args.composite_tile_slot or args.composite_tile_slot_check or args.composite_tile_slot_ab) and \
            not (args.view_tiles_kept or args.view_tiles_kept_ab):
        parser.error("--composite-tile-slot is with --view-tiles-kept (on by default)")
    if args.composite_tile_slot_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "composite_tile_slot_ab" and v]
        if not args.ab or args.stalls or args.composite_tile_slot or others:
            parser.error("--composite-tile-slot-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.held_weapon_flares_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "held_weapon_flares_ab" and v]
        if not args.ab or args.stalls or args.held_weapon_flares or others:
            parser.error("--held-weapon-flares-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    # (phase LN: LN-H is LD3 with the fog screen's members, on by default since 2026-12-15, the project plan D-next (LN-H),
    # where SB and the inert fixtures are; --no-light-fixtures-housing bisects. LN-C, the cone, is off: its check is
    # its own. --ln-ab and LDB's A/B set them by window)
    args.light_fixtures_native = (args.light_fixtures_native or args.light_fixtures_native_check) and \
        not args.no_light_fixtures_native
    if args.light_fixtures_native and args.no_light_fixtures_housing:
        parser.error("--light-fixtures-native (LN-C) is with LN-H: without --no-light-fixtures-housing")
    args.light_fixtures_housing = (args.light_fixtures_housing or args.light_fixtures_native_no_cone or
                                   args.light_fixtures_native or
                                   (args.static_merge and args.inert_fixtures and not args.ln_ab and not args.ldb_ab)) \
        and not args.no_light_fixtures_housing
    if args.light_fixtures_housing and args.ln_ab:
        parser.error("--ln-ab sets LN-H by window: without --light-fixtures-housing")
    if args.ln_ab_nulls and not args.ln_ab:
        parser.error("--ln-ab-nulls needs --ln-ab BITS")
    if args.ln_ab and (not args.ab or args.stalls or not 0 < args.ln_ab < 4 or args.light_fixtures_native or
                       args.ldb_ab or args.native_fixtures):
        parser.error("--ln-ab BITS (1-3) needs --ab FRAMES, without --stalls, --light-fixtures-native or LDB's switches")
    if args.light_fixtures_housing or args.ln_ab:
        args.native_fixtures = True
    if args.fixture_doubles and not args.native_fixtures:
        parser.error("--fixture-doubles is with --native-fixtures")
    if (args.flare_lights_off_check and args.flare_lights_off) or (args.inert_fixtures_check and args.inert_fixtures):
        parser.error("a check build (--flare-lights-off-check, --inert-fixtures-check) is its switch's own")
    if args.still_fixtures_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "still_fixtures_ab" and v]
        if not args.ab or args.stalls or args.still_fixtures or args.still_fixtures_check or others:
            parser.error("--still-fixtures-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.camo_copy_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "camo_copy_ab" and v]
        if not args.ab or args.stalls or args.camo_refraction or others:
            parser.error("--camo-copy-ab needs --ab FRAMES, without --camo-refraction or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.camo_refraction_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "camo_refraction_ab" and v]
        if not args.ab or args.stalls or args.camo_refraction or others:
            parser.error("--camo-refraction-ab needs --ab FRAMES, without --camo-refraction or the other A/B windows "
                         "(%s)" % ", ".join(others))
    # (on by default since 2026-11-12, the project plan's decision row; its A/B builds make it a window of their own)
    args.camo_refraction = (args.camo_refraction or not args.no_camo_refraction) and not (
        args.camo_refraction_ab or args.camo_copy_ab)
    if args.touch_marks_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "touch_marks_ab" and v]
        if not args.ab or args.stalls or args.touch_marks or args.touch_check or args.touch_backoff or others:
            parser.error("--touch-marks-ab needs --ab FRAMES, without --touch-marks, --touch-check, --touch-backoff "
                         "or the other A/B windows (%s)" % ", ".join(others))
    if args.bounds_first_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "bounds_first_ab" and v]
        if not args.ab or args.stalls or args.bounds_first or args.bounds_first_check or others:
            parser.error("--bounds-first-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.fog_lazy_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "fog_lazy_ab" and v]
        if not args.ab or args.stalls or args.fog_lazy or others:
            parser.error("--fog-lazy-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.fog_lazy_check and not args.fog_lazy:
        parser.error("--fog-lazy-check needs --fog-lazy")
    if args.flares_prep_off_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "flares_prep_off_ab" and v]
        if not args.ab or args.stalls or args.flares_prep_off or others:
            parser.error("--flares-prep-off-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.fp_parts_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "fp_parts_ab" and v]
        if not args.ab or args.stalls or not args.fp_hide_views or others:
            parser.error("--fp-parts-ab needs --ab FRAMES and --fp-hide-views N, without the other A/B windows (%s)" %
                         ", ".join(others))
    if args.fp_screens_opaque_check and not args.fp_screens_opaque:
        parser.error("--fp-screens-opaque-check needs --fp-screens-opaque")
    if args.fp_fade_once_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "fp_fade_once_ab" and v]
        if not args.ab or args.stalls or args.fp_fade_once or args.fp_fade_once_check or others:
            parser.error("--fp-fade-once-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if sum(map(bool, (args.fp_fade_once, args.fp_fade_once_ab, args.fp_fade_once_check))) > 1:
        parser.error("--fp-fade-once, --fp-fade-once-ab and --fp-fade-once-check are one at a time")
    if (args.fp_fade_once or args.fp_fade_once_ab or args.fp_fade_once_check) and not args.fp_lean:
        parser.error("--fp-fade-once needs --fp-lean (on by default)")
    if args.fp_group_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "fp_group_ab" and v]
        if not args.ab or args.stalls or args.fp_group or args.fp_group_check or others:
            parser.error("--fp-group-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if sum(map(bool, (args.fp_group, args.fp_group_ab, args.fp_group_check))) > 1:
        parser.error("--fp-group, --fp-group-ab and --fp-group-check are one at a time")
    # (phase LPN: off by default)
    args.native_lights = args.native_lights and not args.no_native_lights
    if args.native_lights_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "native_lights_ab" and v]
        if not args.ab or args.stalls or args.native_lights or args.native_lights_check or others:
            parser.error("--native-lights-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.native_lights_ab_nulls and not args.native_lights_ab:
        parser.error("--native-lights-ab-nulls needs --native-lights-ab")
    if args.native_lights and args.native_lights_check:
        parser.error("--native-lights and --native-lights-check: one at a time")
    if (args.native_lights or args.native_lights_ab or args.native_lights_check) and args.no_light_lists_direct:
        parser.error("--native-lights needs --light-lists-direct (on by default)")
    if (args.fp_group or args.fp_group_ab or args.fp_group_check) and not args.fp_lean:
        parser.error("--fp-group needs --fp-lean (on by default)")
    if args.fp_lean_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "fp_lean_ab" and v]
        if not args.ab or args.stalls or args.fp_lean or args.fp_lean_parity or args.fp_lean_check or others:
            parser.error("--fp-lean-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if sum(map(bool, (args.fp_lean, args.fp_lean_ab, args.fp_lean_parity, args.fp_lean_check))) > 1:
        parser.error("--fp-lean, --fp-lean-ab, --fp-lean-parity and --fp-lean-check are one at a time")
    if (args.fp_lean or args.fp_lean_ab or args.fp_lean_parity or args.fp_lean_check) and (
            not args.fp_screen or not args.fp_stencil or args.fp_stencil_variant):
        parser.error("--fp-lean needs --fp-screen and --fp-stencil (variant 0), as on by default")
    if args.fp_live_1view_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "fp_live_1view_ab" and v]
        if not args.ab or args.stalls or args.fp_live_1view or others:
            parser.error("--fp-live-1view-ab needs --ab FRAMES, without --fp-live-1view or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.fp_hide_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "fp_hide_ab" and v]
        if not args.ab or args.stalls or not args.fp_hide_views or others:
            parser.error("--fp-hide-ab needs --ab FRAMES and --fp-hide-views N, without the other A/B windows (%s)" %
                         ", ".join(others))
    if args.kept_lazy_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "kept_lazy_ab" and v]
        if not args.ab or args.stalls or args.kept_lazy or others:
            parser.error("--kept-lazy-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.particle_runs_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "particle_runs_ab" and v]
        if not args.ab or args.particle_runs or others:
            parser.error("--particle-runs-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.particle_runs_pictures and (args.particle_runs or args.particle_runs_ab or not args.test_census):
        parser.error("--particle-runs-pictures needs --test-census, without --particle-runs or its -ab")
    if args.particle_runs_alpha and not (args.particle_runs or args.particle_runs_ab):
        parser.error("--particle-runs-alpha needs --particle-runs (or its -ab)")
    if args.contrail_strip_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "contrail_strip_ab" and v]
        if not args.ab or args.contrail_strip or args.contrail_strip_check or others:
            parser.error("--contrail-strip-ab needs --ab FRAMES, without its switch, its check or the other A/B "
                         "windows (%s)" % ", ".join(others))
    if args.contrail_strip_check and args.contrail_strip:
        parser.error("--contrail-strip-check is the switch's check: one of them")
    if args.frustum_kernel_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "frustum_kernel_ab" and v]
        if not args.ab or args.stalls or args.frustum_kernel or args.frustum_kernel_check or others:
            parser.error("--frustum-kernel-ab needs --ab FRAMES, without its switch, its check or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.frustum_kernel_ab_nulls and not args.frustum_kernel_ab:
        parser.error("--frustum-kernel-ab-nulls needs --frustum-kernel-ab")
    if args.frustum_kernel_check and args.frustum_kernel:
        parser.error("--frustum-kernel-check draws by today's frustums: without --frustum-kernel")
    if args.unlit_runs_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "unlit_runs_ab" and v]
        if not args.ab or args.unlit_runs or args.unlit_runs_check or others:
            parser.error("--unlit-runs-ab needs --ab FRAMES, without its switch, its check or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.unlit_runs_check and args.unlit_runs:
        parser.error("--unlit-runs-check is the switch's check: one of them")
    if args.kept_lazy_check and not args.kept_lazy:
        parser.error("--kept-lazy-check needs --kept-lazy")
    for name in ("near_corners", "detail_lazy", "crossings_kernel"):
        flag = name.replace("_", "-")
        if sum(map(bool, (getattr(args, name), getattr(args, name + "_check"), getattr(args, name + "_ab")))) > 1:
            parser.error(f"--{flag}, -check and -ab: one of them")
        if getattr(args, name + "_ab"):
            others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != name + "_ab" and v]
            if not args.ab or args.stalls or others:
                parser.error(f"--{flag}-ab needs --ab FRAMES, without the other A/B windows (%s)" % ", ".join(others))
    if args.portal_kernel_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "portal_kernel_ab" and v]
        if not args.ab or args.stalls or args.portal_hulls_kernel or args.visibility_prune or others:
            parser.error("--portal-kernel-ab needs --ab FRAMES, without its switches or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.bounds_walk or args.bounds_walk_check or args.bounds_walk_ab:
        if sum(map(bool, (args.bounds_walk, args.bounds_walk_check, args.bounds_walk_ab))) > 1:
            parser.error("--bounds-walk, -check and -ab: one of them")
        if not args.portal_hulls_kernel:
            parser.error("--bounds-walk rides on VH's kernel: not with --no-portal-hulls-kernel or --portal-kernel-ab")
        if args.visibility_kernel_check:
            parser.error("--bounds-walk is not the path walk to the bit: --bounds-walk-check is its check, not "
                         "--visibility-kernel-check")
        if args.bounds_walk_ab:
            others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "bounds_walk_ab" and v]
            if not args.ab or args.stalls or others:
                parser.error("--bounds-walk-ab needs --ab FRAMES, without the other A/B windows (%s)" %
                             ", ".join(others))
    if (args.portal_hulls_kernel or args.visibility_prune or args.portal_kernel_ab) and args.no_visibility_kernel:
        parser.error("--portal-hulls-kernel, --visibility-prune and --portal-kernel-ab are N24's walk's: not with "
                     "--no-visibility-kernel")
    if sum(map(bool, (args.near_corners_check, args.detail_lazy_check, args.crossings_kernel_check))) > 1:
        parser.error("--near-corners-check, --detail-lazy-check and --crossings-kernel-check: one at a time (each "
                     "alternates its own switch)")
    if args.geom_pieces_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "geom_pieces_ab" and v]
        if not args.ab or args.stalls or args.geom_pieces or others:
            parser.error("--geom-pieces-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    # (HV is on by default (D202); --no-hv turns it off, and --hv-ab's windows are the switch's alone: its program is built without it)
    args.hv = not (args.no_hv or args.hv_ab)
    # (phase HV4, D209: C1 and C3a are on with HV: a map without the extras draws as before; --hv-ab's windows are HV's alone)
    if args.hv:
        args.hv_clusters = args.hv_clusters or not args.no_hv_clusters
        args.hv_decals = args.hv_decals or not args.no_hv_decals
    if args.hv_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "hv_ab" and v]
        if not args.ab or args.stalls or others:
            parser.error("--hv-ab needs --ab FRAMES, without the other A/B windows (%s)" % ", ".join(others))
    for _name in ("sky_strip_deck_ab", "shield_band_ab", "water_ripple_ab"):
        if getattr(args, _name):
            others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != _name and v]
            if not args.ab or args.stalls or others:
                parser.error("--%s needs --ab FRAMES, without the other A/B windows (%s)" %
                             (_name.replace("_", "-"), ", ".join(others)))
    if args.hv4_ab:
        if not args.ab or args.stalls or args.hv_ab:
            parser.error("--hv4-ab needs --ab FRAMES, without --stalls or --hv-ab")
        args.hv_clusters = args.hv_open_walk = args.hv_decals = True
    args.hv_decal_box = args.hv_decals and (args.hv_decal_box or args.hv_decal_check or not args.no_hv_decal_box)
    if args.small_wins_n131_ab and (not args.ab or args.stalls or args.sky_strips or args.hv_birth_prefilter or
                                    args.small_wins_8_ab or args.sound_items_ab or not args.sky_panorama or
                                    not args.hv_decal_box):
        parser.error("--small-wins-n131-ab needs --ab FRAMES, --sky-panorama and --hv-decal-box, without its switches, "
                     "--stalls or the other A/B windows")
    if args.hv_birth_prefilter and not args.hv_decal_box:
        parser.error("--hv-birth-prefilter needs --hv-decal-box")
    args.hv_decal_queue = args.hv_decals and (args.hv_decal_queue or args.hv_decal_check or not args.no_hv_decal_queue)
    if (args.hv_clusters or args.hv_open_walk or args.hv_decals) and not (args.hv or args.hv_ab):
        parser.error("--hv-clusters, --hv-open-walk and --hv-decals need HV (not --no-hv)")
    if args.hv_pieces_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "hv_pieces_ab" and v]
        if not args.ab or args.stalls or others:
            parser.error("--hv-pieces-ab needs --ab FRAMES, without the other A/B windows (%s)" % ", ".join(others))
        args.hv_pieces = True
    # (phase HPB, D263, 2026-12-05: on by default wherever HV and G1's pieces are, the console's reading on base disc 288)
    if args.hv_pieces and args.no_hv_pieces:
        parser.error("--hv-pieces and --no-hv-pieces: use one")
    if not args.no_hv_pieces and args.hv and args.geom_pieces:
        args.hv_pieces = True
    if args.hv_pieces and not (args.hv and args.geom_pieces):
        parser.error("--hv-pieces needs HV and --geom-pieces (not --no-hv, --no-geom-pieces or --hv-ab)")
    if (args.hv_show or args.hv_counts or args.hv_check) and not (args.hv or args.hv_ab):
        parser.error("--hv-show, --hv-check and --hv-counts need HV (not --no-hv)")
    if (args.hv_check_control or args.hv_check_equal or args.hv_check_grow) and not args.hv_check:
        parser.error("--hv-check-control and --hv-check-equal need --hv-check")
    if args.geom_pieces_check and not args.geom_pieces:
        parser.error("--geom-pieces-check needs --geom-pieces")
    if args.near_by_vertex_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "near_by_vertex_ab" and v]
        if not args.ab or args.stalls or args.near_by_vertex or others:
            parser.error("--near-by-vertex-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    # (PF2's reach test needs FR's tables and FFT's)
    args.fog_reach = args.fog_reach or args.fog_reach_check
    args.fog_fold_rest = args.fog_fold_rest or args.fog_reach
    if args.fog_reach and not args.fog_fold_table:
        parser.error("--fog-reach needs --fog-fold-table (no --no-fog-fold-table, --meshlet-boxes-ab or --near-by-vertex-ab)")
    if args.meshlet_boxes_ab and args.near_by_vertex:
        parser.error("--meshlet-boxes-ab has --near-by-vertex's window: without --near-by-vertex")
    if args.meshlet_boxes_ab and args.fog_fold_table:
        parser.error("--meshlet-boxes-ab has --fog-fold-table's window: without --fog-fold-table")
    if args.fog_fold_rest_check and not args.fog_fold_rest:
        parser.error("--fog-fold-rest-check needs --fog-fold-rest")
    if args.fog_fold_table_check and not args.fog_fold_table:
        parser.error("--fog-fold-table-check needs --fog-fold-table")
    if args.near_by_vertex_check and not args.near_by_vertex:
        parser.error("--near-by-vertex-check needs --near-by-vertex")
    if args.meshlet_boxes_check and not args.meshlet_boxes:
        parser.error("--meshlet-boxes-check needs --meshlet-boxes")
    if args.walk_kept_check and not args.walk_kept:
        parser.error("--walk-kept-check needs --walk-kept")
    if args.hud_text_quads_check and not args.hud_text_quads:
        parser.error("--hud-text-quads-check needs --hud-text-quads")
    if args.occlusion_still_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "occlusion_still_ab" and v]
        if not args.ab or args.stalls or args.occlusion_still or others:
            parser.error("--occlusion-still-ab needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.occlusion_still_check and not args.occlusion_still:
        parser.error("--occlusion-still-check needs --occlusion-still")
    if args.frustum_camera_once_check and not args.frustum_camera_once:
        parser.error("--frustum-camera-once-check needs --frustum-camera-once")
    if args.objects_walked_once_check and not args.objects_walked_once:
        parser.error("--objects-walked-once-check needs --objects-walked-once")
    if args.matrix_unrolled_check and not args.matrix_unrolled:
        parser.error("--matrix-unrolled-check needs --matrix-unrolled")
    if args.matrix_unrolled_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "matrix_unrolled_ab" and v]
        if not args.ab or args.stalls or args.matrix_unrolled or args.relative_once or others:
            parser.error("--matrix-unrolled-ab needs --ab FRAMES, without its switches or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.n72_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "n72_ab" and v]
        if not args.ab or args.stalls or args.small_copies or args.relative_once or others:
            parser.error("--n72-ab needs --ab FRAMES, without its switches or the other A/B windows (%s)" %
                         ", ".join(others))
    if args.int16_two_check and not args.int16_two:
        parser.error("--int16-two-check needs --int16-two")
    if args.specular_skip and args.specular_skip_check:
        parser.error("--specular-skip-check draws the pass to check it: not with --specular-skip")
    if args.pair_emit_check and not args.pair_emit:
        parser.error("--pair-emit-check needs --pair-emit")
    if args.opus_small_ab and (not args.ab or args.stalls or args.lit_cache or args.near_walk_two or args.sphere_walk or
                               args.small_wins_8_ab or args.small_wins_7_ab or args.small_wins_6_ab or
                               args.sound_items_ab or args.fk_two_in_flight_ab):
        parser.error("--opus-small-ab needs --ab FRAMES, without its switches or the other A/B windows")
    if args.lit_cache_check and not args.lit_cache:
        parser.error("--lit-cache-check needs --lit-cache")
    if args.near_walk_two_check and not args.near_walk_two:
        parser.error("--near-walk-two-check needs --near-walk-two")
    if args.sphere_walk_check and not args.sphere_walk:
        parser.error("--sphere-walk-check needs --sphere-walk")
    if args.sound_arm7_diag and not args.sound_arm7:
        parser.error("--sound-arm7-diag needs --sound-arm7")
    if args.sound_arm7_kos_path and not args.sound_arm7:
        parser.error("--sound-arm7-kos-path needs --sound-arm7")
    if args.sound_arm7_check and not args.sound_arm7:
        parser.error("--sound-arm7-check needs --sound-arm7")
    if args.sound_arm7_ab and (not args.sound_items_ab or args.sound_items_all_ab or args.sound_arm7):
        parser.error("--sound-arm7-ab needs --sound-items-ab, without --sound-items-all-ab or --sound-arm7")
    if args.sound_snd2_ab and (not args.sound_items_ab or args.sound_items_all_ab or args.sound_arm7_ab or
                               args.sound_ceiling_ab or not args.sound_arm7):
        parser.error("--sound-snd2-ab needs --sound-items-ab and the ARM7 driver, without the other sound windows")
    if args.sound_update_half and (args.sound_update_grid or args.sound_update_20ms):
        parser.error("--sound-update-half is one way of timing C: without --sound-update-grid or --sound-update-20ms")
    if args.sound_close_keep and not args.sound_update_half:
        parser.error("--sound-close-keep needs --sound-update-half")
    if args.sound_wake_prompt and not args.sound_update_grid:
        parser.error("--sound-wake-prompt needs --sound-update-grid")
    if args.sound_arm7_ab_closing and (not args.sound_arm7_ab or args.ab_interleave):
        parser.error("--sound-arm7-ab-closing needs --sound-arm7-ab, without --ab-interleave")
    # (phase N162: N50's B, the settling unit kept by its state, on by default since 2026-12-04, the project plan D258; off in
    # --sound-items-ab, whose windows switch it, and with --no-sound-settle-memo)
    if args.sound_settle_memo and args.no_sound_settle_memo:
        parser.error("--sound-settle-memo and --no-sound-settle-memo: use one")
    args.sound_settle_memo = args.sound_settle_memo or not (args.no_sound_settle_memo or args.sound_items_ab)
    if args.sound_settle_check and not args.sound_settle_memo:
        parser.error("--sound-settle-check needs --sound-settle-memo")
    if args.sound_items_all_ab and not args.sound_items_ab:
        parser.error("--sound-items-all-ab needs --sound-items-ab")
    if args.sound_ceiling_ab and (not args.sound_items_ab or args.sound_items_all_ab):
        parser.error("--sound-ceiling-ab needs --sound-items-ab, without --sound-items-all-ab")
    sightline_floats = ""
    if args.test_sightline:
        numbers = args.test_sightline.split(",")
        try:
            assert len(numbers) >= 6 and len(numbers) % 6 == 0
            sightline_floats = ",".join(f"{float(n)}f" for n in numbers)
        except (ValueError, AssertionError):
            parser.error("--test-sightline takes PX,PY,PZ,LX,LY,LZ (six numbers; a further six each, a walk of stops 60 frames apart)")
    if args.sound_gains_check and not (args.sound_gains_on_change or args.sound_gains_keep or args.sound_fixes_ab):
        parser.error("--sound-gains-check needs --sound-gains-on-change or --sound-gains-keep")
    if args.sound_active_check and not (args.sound_active_walk or args.sound_fixes_ab):
        parser.error("--sound-active-check needs --sound-active-walk")
    if args.marker_memo_check and not args.marker_memo:
        parser.error("--marker-memo-check needs --marker-memo")
    if args.sphere_memo_check and not args.sphere_memo:
        parser.error("--sphere-memo-check needs --sphere-memo")
    if args.lights_once_check and not args.lights_once:
        parser.error("--lights-once-check needs --lights-once")
    if args.uncapped and not args.bench_scene:
        parser.error("--uncapped is for benches (bench.py --uncapped passes --bench-scene): a play disc must not have it")
    if args.uncapped and args.playtest and args.fps_overlay:
        parser.error("--uncapped is not for a play disc")
    if args.dcload_stamp and not args.dcload_console:
        parser.error("--dcload-stamp needs --dcload-console")
    if args.dcload_quiet and not args.dcload_console:
        parser.error("--dcload-quiet needs --dcload-console")
    if args.serial_ppp and not args.one_program:
        parser.error("--serial-ppp needs --one-program (Dreamcast Live's tunnel is the one program's)")
    if args.dcload_pc_maps and not args.dcload_console:
        parser.error("--dcload-pc-maps needs --dcload-console")
    # (--playtest here is the test game's starter, init.txt's map_name started as a game: every dcload CTF scene has it, so a
    # converter A/B on a map in a game needs it with the maps from /pc: HV2, 2026-11-19. Not with the release build)
    if args.dcload_pc_maps and args.release_cut:
        parser.error("--dcload-pc-maps is a test build's: not with --release-cut")
    if not args.dcload_console and (args.dcload_hang_test or args.dcload_hw_watchdog or args.dcload_no_tick_check or
                                    args.dcload_run_cap or args.dcload_frames or args.dcload_hang_seconds != 15 or
                                    args.dcload_boot_seconds != 300 or args.dcload_host_seconds != 15):
        parser.error("the --dcload-* guard options need --dcload-console")
    if args.perf_headless:
        if not args.dcload_console:
            parser.error("--perf-headless needs --dcload-console (its numbers go over dcload-ip)")
        args.perf_overlay = True
        if args.bench_scene and not args.bench_scene.endswith("-headless"):
            args.bench_scene += "-headless"
    if args.perf_overlay_no_qr and not args.perf_overlay:
        parser.error("--perf-overlay-no-qr needs --perf-overlay")
    if args.fps_overlay and args.perf_overlay:
        parser.error("--fps-overlay and --perf-overlay are one at a time")
    if args.vmu_fps_only:
        if args.vmu_scores:
            parser.error("--vmu-fps-only is the one screen: no --vmu-scores")
        args.vmu_profiler = args.vmu_profiler_fps = True
        args.no_vmu_scores = True
    if args.bug_report_probe and (not args.bug_report or args.release_cut):
        parser.error("--bug-report-probe is a test program's: with --bug-report, never with --release-cut")
    if args.bug_report and not re.fullmatch(r"[0-9A-Z$%*+\-./:]+", args.bug_report_url):
        parser.error("--bug-report-url: upper case, in the QR code's alphanumeric set (0-9 A-Z $%*+-./:)")
    if args.release_cut:
        for flag, name in ((args.debug_text, "--debug-text"), (args.perf_overlay, "--perf-overlay"),
                           (args.perf_headless, "--perf-headless"), (args.dcload_console, "--dcload-console")):
            if flag:
                parser.error(f"--release-cut leaves out what {name} reads: a release disc only")
    if args.vmu_profiler and (args.perf_headless or args.perf_overlay):
        parser.error("--vmu-profiler is for dev builds, never a measuring one: not with --perf-headless or --perf-overlay "
                     "(the A/B program that prices it is --vmu-profiler-ab)")
    # (the scores, on by default outside the measuring builds and the A/B that builds them itself)
    if args.vmu_scores is None:
        args.vmu_scores = not (args.no_vmu_scores or args.perf_overlay or args.perf_headless or args.vmu_scores_ab)
    elif args.no_vmu_scores:
        parser.error("--vmu-scores and --no-vmu-scores")
    if args.vmu_screen_log and not (args.vmu_profiler or args.vmu_scores):
        parser.error("--vmu-screen-log needs --vmu-profiler or --vmu-scores")
    if args.vmu_profiler_fps and not (args.vmu_profiler or args.vmu_profiler_ab):
        parser.error("--vmu-profiler-fps needs --vmu-profiler")
    for name in ("vmu_profiler_ab", "vmu_scores_ab"):
        if getattr(args, name):
            # (the two VMU A/Bs may be built together: the window then has both on, as a playtest build does)
            others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != name and v and
                      k not in ("vmu_profiler_ab", "vmu_scores_ab")]
            if not args.ab or args.stalls or others or (name == "vmu_profiler_ab" and args.vmu_profiler) or \
                    (name == "vmu_scores_ab" and args.vmu_scores):
                parser.error("--%s needs --ab FRAMES, without its switch or the other A/B windows (%s)" %
                             (name.replace("_", "-"), ", ".join(others)))
    if args.model_transparent_carry and not (args.model_transparent_short and args.transparent_lean):
        parser.error("--model-transparent-carry needs --model-transparent-short and --transparent-lean (on by default)")
    if args.model_transparent_rows and not args.model_transparent_carry:
        parser.error("--model-transparent-rows needs --model-transparent-carry")
    if args.occlusion_cone_check and not args.occlusion_cone:
        parser.error("--occlusion-cone-check needs --occlusion-cone")
    if args.occlusion_cone and (args.no_occlusion or args.no_occlusion_blockers):
        parser.error("--occlusion-cone needs the occlusion test and its blockers (on by default)")
    if args.occlusion_batch_check and not args.occlusion_batch:
        parser.error("--occlusion-batch-check needs --occlusion-batch")
    if (args.occlusion_batch or args.small_wins_7_ab) and (args.no_occlusion or args.no_occlusion_blockers):
        parser.error("--occlusion-batch needs the occlusion test and its blockers (on by default)")
    if args.fk_two_in_flight_ab and (not args.ab or args.stalls or args.fk_two_in_flight or args.small_wins_6_ab or
                                     args.small_wins_5_ab or args.small_wins_4_ab or args.small_wins_3_ab or
                                     args.small_kernels_ab or args.hud_ab or args.king_ab or args.interpolation_ab or
                                     args.floor_kernels_ab or args.floor_driver_ab or args.tick_work_ab or
                                     args.preparation_once_ab or args.transparent_kernel_ab or args.phase_n_ab or
                                     args.phase_n_tiers_ab or args.phase_n_ladder_ab or args.phase_n_floor_ab or
                                     args.tier_b_ab or args.geom_v2_ab):
        parser.error("--fk-two-in-flight-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if (args.fp_facing_ab and (not args.ab or args.stalls or args.fp_facing or args.fp_facing_check or
                               args.fk_two_in_flight_ab or args.geom_v2_ab or args.small_wins_6_ab)) or \
            (args.fp_facing and args.fp_facing_check):
        parser.error("--fp-facing-ab needs --ab FRAMES, without its switch, its check or the other A/B windows; "
                     "--fp-facing-check without --fp-facing")
    if args.present_hide_ab and (not args.ab or args.stalls or args.present_hide or
                                 any(value for name, value in vars(args).items()
                                     if name.endswith("_ab") and name != "present_hide_ab")):
        parser.error("--present-hide-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if args.present_hide_check and not args.present_hide:
        parser.error("--present-hide-check needs --present-hide")
    if (args.present_hide or args.present_hide_ab) and args.no_floor_kernels:
        parser.error("--present-hide needs the floor kernels (their hook holds a split view's clear)")
    if (args.fp_baked_ab and (not args.ab or args.stalls or args.fp_baked or args.fp_facing_ab or
                              args.fk_two_in_flight_ab or args.geom_v2_ab or args.small_wins_6_ab)):
        parser.error("--fp-baked-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if args.far_cover_ab and (not args.ab or args.stalls or args.lod_hysteresis or args.fp_baked_ab or
                              args.fp_facing_ab or args.fk_two_in_flight_ab or args.geom_v2_ab or args.small_wins_6_ab or
                              args.small_wins_7_ab or args.small_wins_8_ab or args.tier_b_ab):
        parser.error("--far-cover-ab needs --ab FRAMES, without --lod-hysteresis or the other A/B windows")
    if (args.fp_screen_ab and (not args.ab or args.stalls or args.fp_screen or args.fp_baked_ab or args.fp_facing_ab or
                               args.fk_two_in_flight_ab or args.geom_v2_ab or args.small_wins_6_ab)):
        parser.error("--fp-screen-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if (args.fp_stencil_ab and (not args.ab or args.stalls or args.fp_stencil or args.fp_screen_ab or args.fp_baked_ab or
                                args.fp_facing_ab or args.fk_two_in_flight_ab or args.geom_v2_ab or
                                args.small_wins_6_ab)):
        parser.error("--fp-stencil-ab needs --ab FRAMES, without its switch or the other A/B windows")
    if args.fp_stencil_variant and not args.fp_stencil:
        parser.error("--fp-stencil-variant needs --fp-stencil")
    if (args.fp_baked or args.fp_baked_ab) and (args.no_floor_kernels or args.no_floor_models):
        parser.error("--fp-baked needs the floor kernels and the floor models")
    if args.fp_dark and args.fp_dark_check:
        parser.error("--fp-dark-check without --fp-dark")
    if (args.fp_dark or args.fp_dark_check) and (args.no_floor_kernels or args.no_floor_models):
        parser.error("--fp-dark needs the floor kernels and the floor models")
    if (args.fp_facing or args.fp_facing_ab or args.fp_facing_check) and (args.no_floor_kernels or
                                                                           args.no_floor_models):
        parser.error("--fp-facing needs the floor kernels and the floor models")
    if (args.fk_two_in_flight or args.fk_two_in_flight_ab) and (args.no_floor_kernels or args.no_floor_models or
                                                                args.no_floor_driver):
        parser.error("--fk-two-in-flight needs the floor kernels, the floor models and the floor driver")
    if args.glyph_defer_check and not args.glyph_defer:
        parser.error("--glyph-defer-check needs --glyph-defer")
    if glyph_defer_asked and not args.glyph_cache:
        parser.error("--glyph-defer needs --glyph-cache (on by default; not with --no-glyph-cache or the A/B windows)")
    if args.glyph_cache_check and not args.glyph_cache:
        parser.error("--glyph-cache-check needs --glyph-cache")
    if args.small_kernels_ab and (not args.ab or args.stalls or args.decals_lazy or args.hud_sweep_table or
                                  args.hud_head_memo or
                                  args.hud_ab or args.interpolation_ab or args.floor_kernels_ab or
                                  args.tick_work_ab or args.preparation_once_ab or args.transparent_kernel_ab or
                                  args.phase_n_ab or args.phase_n_tiers_ab or args.phase_n_ladder_ab or
                                  args.phase_n_floor_ab or args.tier_b_ab):
        parser.error("--small-kernels-ab needs --ab FRAMES, without --decals-lazy, --hud-sweep-table or the other "
                     "A/B windows")
    if args.hud_sweep_table and args.no_native_hud:
        parser.error("--hud-sweep-table needs the native HUD")
    # (switches on by default since 2026-10-28, each with its --no- flag; an A/B disc of a switch chooses it
    # in its windows, so not there)
    args.floor_models = args.floor_models or not (args.no_floor_models or args.no_floor_kernels)
    args.floor_driver = args.floor_driver or (args.floor_models and not (args.no_floor_driver or args.floor_driver_ab))
    args.occlusion = args.occlusion or not (args.no_occlusion or args.occlusion_check or args.occlusion_ab or args.occlusion_large_ab)
    args.occlusion_large = args.occlusion_large or (args.occlusion and not args.no_occlusion_large)
    # phase OG (D-next, 2026-11-30): on by default wherever the large-object test is built; --no-occlusion-grid-64 bisects
    if args.occlusion_large and not args.no_occlusion_grid_64 and not args.occlusion_grid_64_ab:
        args.occlusion_grid_64 = True
    # phase SW4's OEV (D284, 2026-12-08): on by default; --no-occlusion-ev bisects
    if not args.no_occlusion_ev:
        args.occlusion_ev = True
    # phase OEV2 (the project plan D-next (OEV2), 2026-12-13): OEV at 2 views too, on with OEV; --no-occlusion-ev-2v bisects;
    # --oev2v-ab sets it by window
    if args.tick_small_wins_ab_nulls:
        args.tick_small_wins_ab = True
    if args.tick_small_wins_ab and (not args.ab or args.stalls or args.outside_bound or args.engine_item_peek or args.verify_vectors_out):
        parser.error("--tick-small-wins-ab needs --ab FRAMES, without --stalls or its three switches")
    # (phase OB-TICK, the project plan D-next (OB-TICK): OB and V on by default, the console's A/B 2026-12-16; GE-L stays off, its windows
    # read inside the nulls)
    args.outside_bound = args.outside_bound or not (args.no_outside_bound or args.tick_small_wins_ab)
    args.verify_vectors_out = args.verify_vectors_out or not (args.no_verify_vectors_out or args.tick_small_wins_ab or args.debug_text)
    if args.oev2v_ab_nulls:
        args.oev2v_ab = True
    if args.oev2v_ab and (not args.ab or args.stalls or not args.occlusion_ev):
        parser.error("--oev2v-ab needs --ab FRAMES and OEV, without --stalls")
    args.occlusion_ev_2v = args.occlusion_ev and not args.no_occlusion_ev_2v and not args.oev2v_ab
    # phase DSQ (2026-12-06): on by default; --no-decal-neutral bisects
    if not args.no_decal_neutral:
        args.decal_neutral = True
    # phase BH (D274, 2026-12-06): on by default; --no-impact-decals-cut bisects
    if not args.no_impact_decals_cut:
        args.impact_decals_cut = True
    # phase SW2 (D273): D1 on by default 2026-12-06; off by default 2026-12-13 (phase DR: the CTF spawns, Damnation -2.5, Carousel -1.75); --equipment-untested turns it on
    if args.no_equipment_untested:
        args.equipment_untested = False
    # phase SW2 (D272, 2026-12-06): CK on by default; --no-collision-descent bisects (its check build is its own)
    if not (args.no_collision_descent or args.collision_descent_check):
        args.collision_descent = True
    # phase AD (D-next (AD), 2026-12-13): the 96-slot animation memo on by default; --no-anim-memo-96 bisects
    if not args.no_anim_memo_96:
        args.anim_memo_96 = True
    # phase GR (D-next (GR), 2026-12-13): a glass reflection weighed by its own cube map's mean, on by default;
    # --no-glass-cube-kept bisects
    if not args.no_glass_cube_kept:
        args.glass_cube_kept = True
    # phase PGO-1214 (D-next (LS), 2026-12-14): the lean sky on by default; --no-sky-lean bisects
    if not args.no_sky_lean:
        args.sky_lean = True
    # phase RU (D-next (RU), 2026-12-13): the port's two read-only readers leave the touch marks alone, on by default;
    # --no-reads-unmarked bisects
    if not args.no_reads_unmarked:
        args.reads_unmarked = True
    # phase LM (D261, 2026-12-04): on by default (read with OG, which is on); --no-corpse-ray-keep bisects
    if not (args.no_corpse_ray_keep or args.corpse_ray_keep_check or args.corpse_ray_keep_ab):
        args.corpse_ray_keep = True
    args.occlusion_large_objects = args.occlusion_large_objects or (
        args.occlusion_large and not (args.no_occlusion_large_objects or args.occlusion_large_objects_ab))
    args.occlusion_merged_spheres = args.occlusion_merged_spheres or (
        args.occlusion_large_objects and not (args.no_occlusion_merged_spheres or args.occlusion_merged_spheres_ab))
    if (args.occlusion_large_objects or args.occlusion_large_objects_ab) and not args.occlusion_large:
        parser.error("--occlusion-large-objects needs --occlusion-large (on by default)")
    args.occlusion_cache = args.occlusion_cache or (args.occlusion and not (args.no_occlusion_cache or args.occlusion_cache_ab))
    args.occlusion_blockers = args.occlusion_blockers or (args.occlusion and not (args.no_occlusion_blockers or args.occlusion_cache_ab or args.occlusion_blockers_ab or args.occlusion_blockers_check))
    args.hidden_sky = args.hidden_sky or not (args.no_hidden_sky or args.hidden_sky_ab or args.sky_count or args.hidden_sky_rays)
    args.hidden_sky_rays = args.hidden_sky_rays or (args.hidden_sky and not args.no_hidden_sky_rays)
    args.scratch_movca = args.scratch_movca or not (args.no_scratch_movca or args.scratch_ab)
    args.scratch_pack = args.scratch_pack or not (args.no_scratch_pack or args.scratch_ab)
    args.model_parts_compiled = args.model_parts_compiled or not (args.no_model_parts_compiled or args.model_parts_compiled_ab)
    args.fog_kernel = args.fog_kernel or not (args.no_fog_kernel or args.fog_kernel_ab)
    args.transparent_view_reject = args.transparent_view_reject or not (
        args.no_transparent_view_reject or args.transparent_view_reject_ab or args.transparent_view_reject_check)
    args.sq_hold = args.sq_hold or not (args.no_sq_hold or args.no_floor_kernels or args.small_gains_2_ab)
    args.model_groups_kept = args.model_groups_kept or not (args.no_model_groups_kept or args.no_floor_kernels or
                                                            args.no_floor_models or args.small_gains_2_ab)
    args.parked_nodes = args.parked_nodes or not (args.no_parked_nodes or args.parked_nodes_ab)
    args.tick_kernels = args.tick_kernels or (args.sh4zam == 'exact' and not (args.no_tick_kernels or args.tick_kernels_ab))
    # (on since 2026-11-01, the console batch of discs 123, 124, 128, 151, 156, 157, 158: each takes itself out of
    # its own A/B window's build, and the checks)
    args.pvr_pass_lean = args.pvr_pass_lean or not (args.no_pvr_pass_lean or args.pvr_pass_lean_ab or args.no_setup_at_load)
    # (phase HK, the project plan D-next (HK), 2026-12-15: the compiled headers kept across frames on by default; --no-headers-kept bisects)
    args.headers_kept = args.headers_kept or not (args.no_headers_kept or args.no_setup_at_load)
    # (phase CTL, the project plan D-next (CTL), 2026-12-18: the profile's Controller Setup screen per pad on by default; --no-ctl-screen bisects)
    args.ctl_screen = args.ctl_screen or not args.no_ctl_screen
    args.collision_log_off = args.collision_log_off or not (args.no_collision_log_off or args.small_wins_3_ab)
    args.antenna_math = args.antenna_math or not (args.no_antenna_math or args.small_wins_3_ab)
    args.crosshair_stagger = args.crosshair_stagger or not (args.no_crosshair_stagger or args.small_wins_6_ab)
    args.nav_stagger = args.nav_stagger or not (args.no_nav_stagger or args.small_wins_6_ab)
    args.fk_two_in_flight = args.fk_two_in_flight or not (
        args.no_fk_two_in_flight or args.fk_two_in_flight_ab or args.no_floor_kernels or args.no_floor_models or
        not args.floor_driver)
    args.fog_kernel_pipelined = args.fog_kernel_pipelined or (args.fog_kernel and not (
        args.no_fog_kernel_pipelined or args.fog_kernel_pipelined_check or args.fog_kernel_pipelined_ab))
    if args.resting_ab and (not args.ab or args.stalls or args.resting_skip or args.dark_lights_skip or
                            args.unit_illumination_skip or args.unit_vectors_cache or args.resting_check or args.tick_work_ab or
                            args.parked_nodes_ab or args.structure_sweeps_ab or args.structure_empty_draws_ab or
                            args.structure_driver_ab or args.scratch_ab or args.small_kernels_ab or
                            args.floor_kernels_ab or args.fog_kernel_ab):
        parser.error("--resting-ab needs --ab FRAMES, without --resting-skip, --dark-lights-skip, "
                     "--unit-illumination-skip, --resting-check or the other A/B windows")
    if args.resting_check and not args.resting_skip:
        parser.error("--resting-check needs --resting-skip")
    args.hud_panels = args.hud_panels or not (args.no_hud_panels or args.hud_ab or args.no_native_hud)
    args.hud_batch = args.hud_batch or not (args.no_hud_batch or args.hud_ab or args.no_native_hud)
    args.hud_head_memo = args.hud_head_memo or not (args.no_hud_head_memo or args.small_kernels_ab or args.no_native_hud)
    args.hud_sweep_table = args.hud_sweep_table or not (args.no_hud_sweep_table or args.small_kernels_ab or args.no_native_hud)
    args.decals_lazy = args.decals_lazy or not (args.no_decals_lazy or args.small_kernels_ab)
    args.structure_sweeps = args.structure_sweeps or not (args.no_structure_sweeps or args.structure_sweeps_ab)
    args.structure_empty_draws = args.structure_empty_draws or (args.structure_sweeps and not (
        args.no_structure_empty_draws or args.structure_empty_draws_ab))
    args.structure_driver = args.structure_driver or not (args.no_structure_driver or args.structure_driver_ab or
                                                          args.no_floor_kernels)
    # (D178, 2026-11-17: the structure's atmospheric fog by the PVR's table, on with the structure driver, whose
    # passes take the table's bit; the probe bound and the A/B build leave it off)
    args.pvr_table_fog = args.pvr_table_fog or (args.structure_driver and not (
        args.no_pvr_table_fog or args.pvr_table_fog_ab or args.n111_structure_fog_off))
    args.fk_range_two = (args.fk_range_two or args.pvr_table_fog) and args.fk_two_in_flight and not (
        args.no_fk_range_two or args.pvr_table_fog_ab)
    # (phase P1K, the project plan D186: on by default since 2026-11-19, with the structure driver and the table fog it needs;
    # --no-far-vertex-light bisects. A map without the trim's vertex words draws as before)
    args.far_vertex_light = args.far_vertex_light or (args.pvr_table_fog and args.structure_driver and not
                                                      args.no_far_vertex_light)
    if args.far_vertex_light and not (args.pvr_table_fog and args.structure_driver):
        parser.error("--far-vertex-light needs the structure driver and the PVR's table fog (P1K's vertex fog is staged "
                     "beside the table's)")
    args.king_batch = args.king_batch or not (args.no_king_batch or args.king_ab)
    if args.write_build_id:
        write_build_id(args.write_build_id, args.bench_scene)
        return
    if args.sh4zam == "off":
        args.sh4zam = None

    if args.network and args.disc:
        sys.exit("build.py: a --network build is a disc of its own, with both modes (network co-op needs the AI): "
                 "no --disc")
    if args.network_mp and (args.network or args.disc):
        sys.exit("build.py: a --network-mp build is the multiplayer disc's units and the netcode: no --network, no --disc")
    disc = None if args.network else (args.disc or "multiplayer")
    if args.campaign_census and disc != "campaign":
        sys.exit("build.py: --campaign-census wraps the AI's functions: --disc campaign only")
    if args.menu_start and (args.network_mp or disc != "multiplayer"):
        sys.exit("build.py: --menu-start is the split screen disc's (the multiplayer disc): the network disc has KOS's "
                 "sockets, and the campaign disc no network game")
    # (the cold units are the multiplayer traces' cold code: the campaign's and the network build's hot code is
    # not traced, so they build as they were)
    args.cold_os = args.cold_os or (disc == "multiplayer" and not args.no_cold_os)
    # (N95's trace-ordered link, on in the multiplayer disc since 2026-11-10 (the project plan D89), and in the network disc
    # since 2026-11-13 (LAN M2: without it and P the network image ends 82 KB past its base); a --hot-functions list
    # orders the code in its place)
    # (phase LTO, on by default in the multiplayer disc since 2026-11-24, the project plan D212: -1.3 console ms at 4 views at
    # Blood Gulch and Carousel (disc 280's stamp), +330 KB of heap; --no-lto bisects. ld's --wrap rewrites only an
    # undefined reference: under LTO a call between two units is inside one object and bypasses the wrapper. The
    # default wraps' definers are kept out of LTO (LTO_WRAP_DEFINERS), and the network programs' (--network-mp,
    # --one-program: the netcode's three units, LTO_NET_DEFINERS; one_program_check holds since 2026-11-25); the
    # diagnostic builds' wrap sets (a game function each) are not named yet, so those turn it off: the default prints
    # one line, an explicit --lto is an error)
    if args.lto and args.no_lto:
        parser.error("--lto and --no-lto: use one")
    lto_refusals = [switch for switch, on in (
        ("--phase-timers", args.phase_timers), ("--hud-census", args.hud_census),
        ("--item-census", args.item_census), ("--tick-census", args.tick_census),
        ("--campaign-census", args.campaign_census),
        ("--trace-malloc", args.trace_malloc), ("--profile-generate", args.profile_generate),
        ("--fight-skip", bool(args.fight_skip & 8))) if on]
    if args.lto:
        if lto_refusals:
            parser.error(f"--lto with {lto_refusals[0]}: its --wrap set names functions the LTO units define, whose "
                         "calls LTO makes direct (name their defining units in LTO_WRAP_DEFINERS first)")
    elif disc == "multiplayer" and not args.no_lto:
        if lto_refusals:
            print(f"build.py: --lto is off: {lto_refusals[0]} wraps functions LTO would bypass (--no-lto silences this)")
        else:
            args.lto = "one"
    if args.ipa_pta and not args.lto:
        parser.error("--ipa-pta is --lto's (the pass runs at the link)")
    if args.link_order and args.no_link_order:
        parser.error("--link-order and --no-link-order: use one")
    args.link_order = args.link_order or (disc == "multiplayer" and not args.no_link_order and not args.hot_functions)
    # (P, the profile-guided layout: on by default in the multiplayer disc since 2026-11-10, the project plan D90, and in the
    # network disc since 2026-11-13 (LAN M2: -88 KB of code, then past its base; since DISC2's layout, 88 KB of
    # heap; the netcode the profile never ran keeps its own layout, and the network paths of the shared units go to
    # the cold tail); off with a
    # --hot-functions list (a layout test) and in the profile's own build; --no-pgo-layout bisects. It stays on
    # with --no-link-order)
    if args.pgo_layout and args.no_pgo_layout:
        parser.error("--pgo-layout and --no-pgo-layout: use one")
    args.pgo_layout = args.pgo_layout or ("all" if disc == "multiplayer" and not args.no_pgo_layout and
                                          not args.hot_functions and
                                          not args.profile_generate else None)
    # (phase AR, the project plan D-next (AR), 2026-12-15: hot entries on I-cache lines and the data's phase fixed, one switch, on
    # by default in the multiplayer disc beside the profile's layout; off in the profile's own build and with a
    # --hot-functions list (a layout test); --no-align-hot bisects)
    if args.align_hot and args.no_align_hot:
        parser.error("--align-hot and --no-align-hot: use one")
    args.align_hot = args.align_hot or (disc == "multiplayer" and not args.no_align_hot and not args.hot_functions and
                                        not args.profile_generate)
    if args.align_hot:
        if args.align_functions is None:
            args.align_functions = "32:17"
        if not args.data_align:
            args.data_align = 0x4000
    # (N42's two, on since 2026-11-01: disc 154 and disc 155; the A/B windows' builds and the check build take them
    # as they were)
    # (N45's two, on in the multiplayer disc since 2026-11-02, the user's yes for the occlusion, which needs the native
    # flares; the A/B windows' build and the check build take them as they were: the check build makes the native sprite
    # and has the device draw it; the campaign and network programs keep them off: the occlusion's tables are theirs too)
    n45_default = disc == "multiplayer" and not (args.no_native_flares or args.native_flares_ab)
    args.native_flares = args.native_flares or args.native_flares_check or n45_default
    args.flare_occlusion = args.native_flares and not (args.native_flares_ab or args.native_flares_check or
                                                       args.no_flare_occlusion) and (args.flare_occlusion or n45_default)
    args.native_decals = args.native_decals or not (args.no_native_decals or args.native_decals_ab or
                                                    args.native_decals_check or args.decals_shared_life_ab)
    args.decals_shared_life = args.decals_shared_life or not (args.no_decals_shared_life or args.decals_shared_life_ab)
    # (phase DCL, the project plan D214: on with the retained list; off in its check and A/B builds, which carry the switch themselves)
    args.decals_native = args.decals_native or (args.native_decals and not (
        args.no_decals_native or args.decals_native_check or args.decals_native_ab))
    # (phase DCL2, the project plan D222: the cut quads staged, with the pass or its check; not in the pass's own A/B, whose windows are the
    # pass against the game's walk, nor in the clip's A/B, whose windows choose it)
    args.decals_native_clip = args.decals_native_clip or (
        (args.decals_native or args.decals_native_check) and not (
            args.no_decals_native_clip or args.decals_native_clip_ab or args.decals_native_ab))
    if args.decals_life_scale is not None and not args.decals_shared_life:
        parser.error("--decals-life-scale scales the decals' shared life: not with --no-decals-shared-life")
    # (phase DSP's three, on by default in the multiplayer disc since 2026-11-12 (the user: "Keep them all on");
    # the project plan D103 B1, D104 S1, D105 D1; --no-despawn-bodies, --no-despawn-drops, --no-decals-life-scale bisect)
    if args.despawn_bodies is None:
        args.despawn_bodies = 10.0 if disc == "multiplayer" and not args.no_despawn_bodies else 0.0
    elif args.no_despawn_bodies:
        parser.error("--despawn-bodies and --no-despawn-bodies: use one")
    for name in ("despawn_grenades", "despawn_weapons"):
        if getattr(args, name) is None:
            setattr(args, name, 10.0 if disc == "multiplayer" and not args.no_despawn_drops else 0.0)
    # (phase DH's DCAP: on by default in the multiplayer disc and the one-program/network builds; D218)
    dcap_default = disc == "multiplayer" or args.network_mp
    if args.decals_life is None:
        args.decals_life = 10.0 if dcap_default and not args.no_decals_life else None
    elif args.no_decals_life:
        parser.error("--decals-life and --no-decals-life: use one")
    if args.decals_cap is None:
        args.decals_cap = 64 if dcap_default and not args.no_decals_cap else None
    elif args.no_decals_cap:
        parser.error("--decals-cap and --no-decals-cap: use one")
    if args.decals_life_scale is None:
        args.decals_life_scale = (0.33 if disc == "multiplayer" and args.decals_shared_life and
                                  not (args.no_decals_life_scale or args.decals_shared_life_ab) else None)
    elif args.no_decals_life_scale:
        parser.error("--decals-life-scale and --no-decals-life-scale: use one")
    if args.decals_life_scale_ab:
        others = [k for k, v in vars(args).items() if k.endswith("_ab") and k != "decals_life_scale_ab" and v]
        if not args.ab or args.stalls or args.decals_life_scale is None or others:
            parser.error("--decals-life-scale-ab needs --ab FRAMES and --decals-life-scale S, without the other A/B "
                         "windows (%s)" % ", ".join(others))
    if args.decals_life_scale_ab_null and not args.decals_life_scale_ab:
        parser.error("--decals-life-scale-ab-null needs --decals-life-scale-ab")
    despawn_on = bool(args.despawn_bodies or args.despawn_grenades or args.despawn_weapons or
                      args.despawn_grenade_cap or args.despawn_weapon_cap or args.despawn_full_grenades or
                      args.despawn_spawn_weapons or args.despawn_one_per_type or args.despawn_grenades_near or
                      args.despawn_census)
    # (N39's three, on since 2026-11-01, disc 153: CTF 4 views, the three together -6.68 ms, drift 0.34; the A/B
    # window's build and the check build take them as they were)
    args.resting_skip = args.resting_skip or not (args.no_resting_skip or args.resting_ab or args.resting_check)
    # (W, the touch marks: on by default since 2026-11-12, the project plan D102, where the resting skip is; off in its own
    # A/B and with --no-touch-marks)
    if args.touch_marks and args.no_touch_marks:
        parser.error("--touch-marks and --no-touch-marks: use one")
    args.touch_marks = args.touch_marks or (args.resting_skip and not (args.no_touch_marks or args.touch_marks_ab))
    # (phase N162: W2's backoff, on by default since 2026-12-04, the project plan D256, where the marks are; off in the marks' A/B,
    # whose windows switch it, and with --no-touch-backoff)
    if args.touch_backoff and args.no_touch_backoff:
        parser.error("--touch-backoff and --no-touch-backoff: use one")
    args.touch_backoff = args.touch_backoff or (args.touch_marks and not (args.no_touch_backoff or args.touch_marks_ab))
    # (phase N162: N160's D, the TA lists' DMA in cycle-steal mode, on by default since 2026-12-04, the project plan D257)
    if args.ta_dma_cycle_steal and args.no_ta_dma_cycle_steal:
        parser.error("--ta-dma-cycle-steal and --no-ta-dma-cycle-steal: use one")
    args.ta_dma_cycle_steal = args.ta_dma_cycle_steal or not args.no_ta_dma_cycle_steal
    if (args.touch_marks or args.touch_check or args.touch_backoff or args.touch_marks_ab) and \
            not (args.resting_skip or args.resting_ab):
        parser.error("--touch-marks, --touch-check, --touch-backoff and --touch-marks-ab work in --resting-skip")
    args.dark_lights_skip = args.dark_lights_skip or not (args.no_dark_lights_skip or args.resting_ab or args.resting_check)
    args.ta_send_lines = not args.no_ta_send_lines
    if args.surface_decode_lazy_check:
        args.surface_decode_lazy = True
    if args.surface_decode_lazy and not args.structure_sweeps:
        parser.error("--surface-decode-lazy works in --structure-sweeps")
    if (args.ta_send_no_wback or args.ta_send_no_wback_check) and not args.ta_send_lines:
        parser.error("--ta-send-no-wback and its check work in --ta-send-lines")
    args.pacing_hold = not args.no_pacing_hold
    # (phase N132B's AB, the project plan D227: every list buffered at 1 view, on by default since 2026-11-28)
    args.lists_buffered = not args.no_lists_buffered
    # (phase KS: KS, DI, LC, RO2+; --ks-ab BITS sets them by window)
    args.object_setup_kept = args.object_setup_kept or args.object_setup_kept_check
    if args.object_setup_kept and args.no_object_setup_kept:
        parser.error("--object-setup-kept and --no-object-setup-kept")
    # (on by default since 2026-12-15, the project plan D-next (DI); --no-item-runs bisects)
    args.item_runs = args.item_runs or args.item_runs_check or not args.no_item_runs
    if args.item_runs and args.no_item_runs:
        parser.error("--item-runs and --no-item-runs")
    args.lit_colours_kept = args.lit_colours_kept or args.lit_colours_kept_check
    if args.lit_colours_kept and args.no_lit_colours_kept:
        parser.error("--lit-colours-kept and --no-lit-colours-kept")
    # (on by default since 2026-12-15, the project plan D-next (RO2+); --no-node-matrices-kept bisects)
    args.node_matrices_kept = args.node_matrices_kept or args.node_matrices_kept_check or not args.no_node_matrices_kept
    if args.node_matrices_kept and args.no_node_matrices_kept:
        parser.error("--node-matrices-kept and --no-node-matrices-kept")
    if args.ks_ab_nulls and not args.ks_ab:
        parser.error("--ks-ab-nulls needs --ks-ab BITS")
    if args.ks_ab and (not args.ab or args.stalls or not 0 < args.ks_ab < 16 or args.object_setup_kept_check or
                       args.item_runs_check or args.lit_colours_kept_check or args.node_matrices_kept_check):
        parser.error("--ks-ab BITS (1-15) needs --ab FRAMES, without --stalls or a check")
    # (--ks-ab: the switches the build has on and BITS does not name are on in every window)
    args.ks_ab_base = ((1 if args.object_setup_kept else 0) | (2 if args.item_runs else 0) |
                       (4 if args.lit_colours_kept else 0) | (8 if args.node_matrices_kept else 0)) & ~args.ks_ab
    # (small-wins FC, RX-E, RX-F; --rx-ab BITS sets them by window)
    # (FC on by default since 2026-12-17, the project plan D-next (FC), where --static-merge is; --rx-ab programs build as before)
    args.fp_one_shade = args.fp_one_shade or args.fp_one_shade_check or (
        args.static_merge and not (args.no_fp_one_shade or args.rx_ab))
    args.native_multiply_unrolled = args.native_multiply_unrolled or args.native_multiply_unrolled_check
    args.render_multiply_ftrv = args.render_multiply_ftrv or args.render_multiply_ftrv_check
    if args.rx_ab_nulls and not args.rx_ab:
        parser.error("--rx-ab-nulls needs --rx-ab BITS")
    if args.rx_ab and (not args.ab or args.stalls or not 0 < args.rx_ab < 8 or args.fp_one_shade_check or
                       args.native_multiply_unrolled_check or args.render_multiply_ftrv_check):
        parser.error("--rx-ab BITS (1-7) needs --ab FRAMES, without --stalls or a check")
    if (args.fp_one_shade or args.rx_ab & 1) and not args.static_merge:
        parser.error("--fp-one-shade needs --static-merge (its table goes at a map's end with the merged blocks')")
    if (args.render_multiply_ftrv or args.rx_ab & 4) and args.sh4zam in (None, "off"):
        parser.error("--render-multiply-ftrv needs SH4ZAM (not --sh4zam off)")
    # (--rx-ab: the switches the build has on and BITS does not name are on in every window)
    args.rx_ab_base = ((1 if args.fp_one_shade else 0) | (2 if args.native_multiply_unrolled else 0) |
                       (4 if args.render_multiply_ftrv else 0)) & ~args.rx_ab
    # (phase TPX: LMG, LW, MGX; --tpx-ab BITS sets them by window)
    # (LMG on by default since 2026-12-14, the project plan D-next (LMG); --no-model-group-lean bisects)
    args.model_group_lean = (args.model_group_lean or args.model_group_lean_check or
                             not args.no_model_group_lean)
    # (LW on by default since 2026-12-14, the project plan D-next (LW); --no-long-way-short bisects)
    args.long_way_short = args.long_way_short or not args.no_long_way_short
    if args.tpx_ab_nulls and not args.tpx_ab:
        parser.error("--tpx-ab-nulls needs --tpx-ab BITS")
    if args.tpx_ab and (not args.ab or args.stalls or not 0 < args.tpx_ab < 8 or args.model_group_lean_check):
        parser.error("--tpx-ab BITS (1-7) needs --ab FRAMES, without --stalls or a check")
    # (--tpx-ab: the switches the build has on and BITS does not name are on in every window)
    args.tpx_ab_base = ((1 if args.model_group_lean else 0) | (2 if args.long_way_short else 0) |
                        (4 if args.model_glass_replay else 0)) & ~args.tpx_ab
    # (phase PN: --pn-ab sets it by window)
    if args.pose_native_check:
        args.pose_native = True
    if args.pn_ab_nulls:
        args.pn_ab = True
    if args.pn_ab and (not args.ab or args.stalls or args.pose_native_check or args.lights_frame_once_check or
                       not 0 < args.pn_ab_bits < 4):
        parser.error("--pn-ab needs --ab FRAMES and --pn-ab-bits 1-3, without --stalls or a check")
    # (PN on by default since 2026-12-14, the project plan D-next (PN); --no-pose-native bisects; --pn-ab sets it by window)
    if not args.no_pose_native:
        args.pose_native = True
    if args.lights_frame_once_check:
        args.lights_frame_once = True
    # (LF-1 on by default since 2026-12-14, the project plan D-next (LF-1); --no-lights-frame-once bisects)
    if not args.no_lights_frame_once:
        args.lights_frame_once = True
    args.pn_ab_base = ((1 if args.pose_native else 0) | (2 if args.lights_frame_once else 0)) & ~args.pn_ab_bits
    # (phase SW7's TQ: on by default since 2026-12-14, the project plan D-next (TQ); --no-hud-text-quads-strip bisects; --sw7-ab sets it by
    # window, the build's others on in every window)
    if not args.no_hud_text_quads_strip:
        args.hud_text_quads_strip = True
    if args.sw7_ab_nulls:
        args.sw7_ab = True
    if args.sw7_ab and (not args.ab or args.stalls or not 0 < args.sw7_ab_bits < 8):
        parser.error("--sw7-ab needs --ab FRAMES and --sw7-ab-bits 1-7, without --stalls")
    # (PSR on by default since 2026-12-14, the project plan D-next (PSR); --no-psr bisects)
    if not args.no_psr:
        args.psr = True
    if args.psr_check:
        args.psr = True
    args.sw7_ab_base = ((1 if args.hud_text_quads_strip else 0) | (2 if args.popcount_inline else 0) | (4 if args.psr else 0)) & ~args.sw7_ab_bits
    # (phase EC: --ec-ab sets it by window)
    if args.ec_ab_nulls:
        args.ec_ab = True
    if args.ec_ab and (not args.ab or args.stalls or args.occlusion_early_cache_check or not 0 < args.ec_ab_bits < 4):
        parser.error("--ec-ab needs --ab FRAMES and --ec-ab-bits 1-3, without --stalls or the check")
    # (EC and EK on by default since 2026-12-14, the project plan D-next (EC); --no-occlusion-early-cache / -children bisect)
    if not args.no_occlusion_early_cache:
        args.occlusion_early_cache = True
        if not args.no_occlusion_early_children:
            args.occlusion_early_children = True
    if args.occlusion_early_cache_check or args.occlusion_early_children:
        args.occlusion_early_cache = True
    if args.no_occlusion_early_cache:
        args.occlusion_early_cache = args.occlusion_early_children = False
    args.ec_ab_base = ((1 if args.occlusion_early_cache else 0) | (2 if args.occlusion_early_children else 0)) & ~args.ec_ab_bits
    # (phases FT and IS: --ftis-ab sets them by window)
    if args.ftis_ab_nulls:
        args.ftis_ab = True
    if (args.fixtures_touch and args.no_fixtures_touch) or (args.item_spawn_once and args.no_item_spawn_once):
        parser.error("--fixtures-touch / --item-spawn-once and their --no- forms: use one")
    # (on by default since 2026-12-14, the project plan D-next (FT) and D-next (IS); off in their A/B, whose windows set them, and
    # FT where the inert fixtures or the touch marks are off)
    ftis_marks = args.inert_fixtures and (args.touch_marks or args.touch_check or args.touch_marks_ab)
    if not (args.fixtures_touch or args.no_fixtures_touch or args.ftis_ab) and ftis_marks:
        args.fixtures_touch = True
    if not (args.item_spawn_once or args.no_item_spawn_once or args.ftis_ab):
        args.item_spawn_once = True
    if args.ftis_ab and (not args.ab or args.stalls or args.fixtures_touch or args.item_spawn_once):
        parser.error("--ftis-ab needs --ab FRAMES, without --stalls, --fixtures-touch or --item-spawn-once (on by default: "
                     "it turns them off)")
    if args.fixtures_touch_check and not (args.fixtures_touch or args.ftis_ab):
        parser.error("--fixtures-touch-check is --fixtures-touch's")
    if args.item_spawn_once_check and not (args.item_spawn_once or args.ftis_ab):
        parser.error("--item-spawn-once-check is --item-spawn-once's")
    if (args.fixtures_touch or args.ftis_ab) and not ftis_marks:
        parser.error("--fixtures-touch (and --ftis-ab) needs --inert-fixtures and the touch marks (both on by default)")
    # (phase FB: FB and CD; --fb-ab sets them by window)
    if args.fb_ab_nulls:
        args.fb_ab = True
    if args.fb_ab and (not args.ab or args.stalls or args.flip_buffer or args.composite_due):
        parser.error("--fb-ab needs --ab FRAMES, without --stalls, --flip-buffer or --composite-due")
    if (args.flip_buffer or args.fb_ab) and not args.lists_buffered:
        parser.error("--flip-buffer and --fb-ab need AB (D227): not with --no-lists-buffered")
    # (FB and CD on by default since 2026-12-13, the project plan D-next (FB); --no-flip-buffer / --no-composite-due bisect; FB
    # rides on AB, so --no-lists-buffered leaves it off; --fb-ab sets both by window)
    if not args.fb_ab:
        args.flip_buffer = (args.flip_buffer or args.lists_buffered) and not args.no_flip_buffer
        args.composite_due = not args.no_composite_due
    args.impact_smoke_half = not args.no_impact_smoke_half
    # (phase CB's CB-E, the project plan D276, 2026-12-07: particle thinning at 3-4 views on by default; --no-particle-thin bisects)
    if not args.no_particle_thin:
        args.particle_thin = True
    # (phase BL0, the project plan D277, 2026-12-07: settled bodies at their least level at 3-4 views on by default; --no-body-least-lod bisects)
    if not args.no_body_least_lod:
        args.body_least_lod = True
    # (phase VL's FV1 and FV3, the project plan VL's D row, 2026-12-07 (the user: "FV changes aren't visible that small"): on by
    # default; --no-far-antenna-cut and --no-far-transparent-cut bisect; the VL probe builds them as its windows read)
    if not args.no_far_antenna_cut:
        args.far_antenna_cut = True
    if not args.no_far_transparent_cut:
        args.far_transparent_cut = True
    # (phase ML, the project plan D278, 2026-12-07: no point light on models at 4 views on by default; --no-model-lights-out bisects)
    if not args.no_model_lights_out:
        args.model_lights_out = True
    # (phase SW7's HA, the project plan D-next (HA), 2026-12-14: the HUD at half rate at 4 views on by default outside the campaign disc and the
    # check, A/B and no-native-HUD builds; --no-hud-half-rate bisects)
    if disc != "campaign" and not (args.hud_half_rate_ab or args.hud_half_rate_check or args.no_native_hud or args.no_hud_half_rate):
        args.hud_half_rate = True
    # (phase HA2V, the project plan D-next (HA2V), 2026-12-15: the half rate at 2 views too, on by default with it; --no-hud-half-rate-2v bisects)
    if not args.no_hud_half_rate_2v:
        args.hud_half_rate_2v = True
    # (phase GT, the project plan D285 and D286, 2026-12-12: structure glass as one flat tint (A1) and the view's own dead body at its least
    # level (B) at 3-4 views on by default; --no-glass-flat and --no-own-body-least bisect; the GT A/B and gallery builds set them by window)
    # (not in the campaign disc: one view, and its memory is counted by the KB, D270)
    if disc != "campaign" and not (args.gt_ab or args.gt_gallery):
        if not (args.no_glass_flat or args.glass_off):
            args.glass_flat = True
        if not args.no_own_body_least:
            args.own_body_least = True
    # (phase GT, the project plan D287, 2026-12-12: the converter's per-map glass cut read where the tint is on; --no-glass-cut-maps bisects)
    args.glass_cut_maps = bool(args.glass_flat) and not args.no_glass_flat and not args.no_glass_cut_maps and not args.gt_ab
    # (phase GT-2V, the project plan D285, 2026-12-16: the tint at 2 views too, on with the tint; --no-glass-flat-2v bisects)
    if args.glass_flat and not args.no_glass_flat and not args.no_glass_flat_2v:
        args.glass_flat_2v = True
    # (phase R2, the project plan D283, 2026-12-08: the five 3-4-view combat rules read at 2 views too; each `--no-NAME-2v` bisects)
    args.equipment_untested_2v = bool(args.equipment_untested) and not args.no_equipment_untested_2v
    args.impact_decals_cut_2v = bool(args.impact_decals_cut) and not args.no_impact_decals_cut and not args.no_impact_decals_cut_2v
    args.particle_thin_2v = bool(args.particle_thin) and not args.no_particle_thin and not args.no_particle_thin_2v
    args.body_least_lod_2v = bool(args.body_least_lod) and not args.no_body_least_lod and not args.no_body_least_lod_2v
    args.model_lights_out_2v = bool(args.model_lights_out) and not args.no_model_lights_out and not args.no_model_lights_out_2v
    # (phase BKL, the project plan D280-D282, 2026-12-08: the counted backlog's three packages on by default, each read on the console as a
    # package against a nulls program: (a) the lazy surface decode (the static-light keep off: its bisect), (b) send_add's write back left out
    # and the movca fills and copies, (c) SW1's five; each --no-NAME bisects)
    # (not in the campaign disc, whose memory the load points count by the KB (D270): the decode's 2 KB table and the rest's code are
    # measured there when the campaign's frame is. The static-light keep (26.6 KB of bss) stays off: its bisect read -0.05 (0.09) at
    # Blood Gulch 4v CTF and -0.19 (0.24) at the 4v fight, the decode alone the package's whole gain)
    if disc != "campaign":
        if not args.no_surface_decode_lazy and args.structure_sweeps:
            args.surface_decode_lazy = True
        if not args.no_ta_send_no_wback and args.ta_send_lines:
            args.ta_send_no_wback = True
        if not (args.no_memset_movca or args.memset_movca_ab or args.memset_movca_check or args.sh4zam == "off"):
            args.memset_movca = True
        if not args.no_fade_inline:
            args.fade_inline = True
        if not args.no_feature_reject:
            args.feature_reject = True
        if not args.no_fog_lean:
            args.fog_lean = True
        if not args.no_fov_tan_memo:
            args.fov_tan_memo = True
        if not args.no_light_lists_direct:
            args.light_lists_direct = True
            # (phase LPN, the project plan D-next (LPN), 2026-12-18: the scene lights' find native, on with SW1's direct find; --no-native-lights bisects)
            if not (args.no_native_lights or args.native_lights_ab or args.native_lights_check):
                args.native_lights = True
    args.lights_skip = args.lights_skip or not (args.no_lights_skip or args.small_wins_5_ab or args.lights_skip_check)
    args.unit_illumination_skip = args.unit_illumination_skip or not (
        args.no_unit_illumination_skip or args.resting_ab or args.resting_check)
    # (on by default since 2026-10-30, disc 142 (CTF 4 views, e9127a9): set-up once a frame -1.63 ms, the teleporter
    # index -0.15, both -2.33, the baselines 145.44 and 145.60)
    args.setup_once_a_frame = args.setup_once_a_frame or not (
        args.no_setup_once_a_frame or args.setup_once_ab or args.small_wins_4_ab)
    args.teleporter_index = args.teleporter_index or not (args.no_teleporter_index or args.small_wins_4_ab)
    args.drop_casings = args.drop_casings or (disc == "multiplayer" and not args.no_drop_casings)
    args.drop_casings_2v = args.drop_casings and (args.drop_casings_2v or not args.no_drop_casings_2v)
    # (phase TB, the tag-tail arena: on by default in the multiplayer disc and the network programs since 2026-11-16,
    # the project plan D168; the campaign program keeps the heap, and --tag-tail-watch counts the room's writes without it)
    if args.tag_tail_arena and args.no_tag_tail_arena:
        parser.error("--tag-tail-arena and --no-tag-tail-arena: use one")
    args.tag_tail_arena = args.tag_tail_arena or ((disc == "multiplayer" or args.network_mp) and
                                                  not (args.no_tag_tail_arena or args.tag_tail_watch))
    # (phase PS, the pools' shrink: on by default in the multiplayer disc and the network programs; the campaign
    # program keeps its pools, which its particles and co-op play spend)
    if args.pool_shrink and args.no_pool_shrink:
        parser.error("--pool-shrink and --no-pool-shrink: use one")
    args.pool_shrink = args.pool_shrink or ((disc == "multiplayer" or args.network_mp or disc == "campaign") and not args.no_pool_shrink)
    # (phase CM2: the campaign disc's own levers, each on by default there and nowhere else; the multiplayer program is
    # byte for byte what it was)
    for flag, no_flag in (("campaign_pools", "no_campaign_pools"), ("campaign_path_state", "no_campaign_path_state"),
                          ("ai_debug_out", "no_ai_debug_out"), ("campaign_bsp_forget", "no_campaign_bsp_forget"),
                          ("campaign_surface_masks", "no_campaign_surface_masks"),
                          ("campaign_th_tables", "no_campaign_th_tables")):
        if getattr(args, flag) and getattr(args, no_flag):
            parser.error(f"--{flag.replace('_', '-')} and --{no_flag.replace('_', '-')}: use one")
        if getattr(args, flag) and disc != "campaign":
            parser.error(f"--{flag.replace('_', '-')} is the campaign disc's: --disc campaign")
        setattr(args, flag, getattr(args, flag) or (disc == "campaign" and not args.network_mp and not getattr(args, no_flag)))
    opence = args.opence.resolve()
    build_dir = (args.build_dir or ROOT / ("build/dreamcast-network" if args.network else
                                           "build/dreamcast-one" if args.one_program else
                                           "build/dreamcast-network-mp" if args.network_mp else
                                           "build/dreamcast")).resolve()
    if args.test_tour:
        # (phase MX: the tour's table at a path of its own, so that another map's tour recompiles dc_game_test.c only)
        tour_text = (ROOT / args.test_tour).read_text()
        tour_header = build_dir / "gen/dc_tour.h"
        tour_header.parent.mkdir(parents=True, exist_ok=True)
        if not tour_header.exists() or tour_header.read_text() != tour_text:
            tour_header.write_text(tour_text)
    if args.check_tag_cache:
        check_tag_cache(build_dir)
        args.check_tag_cache.touch()
        return
    # (make_disc.sh reads the tag cache's size from here, as check_tag_cache does)
    build_dir.mkdir(parents=True, exist_ok=True)
    size_file = build_dir / TAG_CACHE_SIZE_FILE
    if args.tag_cache_size is None:
        size_file.unlink(missing_ok=True)
    elif not size_file.exists() or size_file.read_text().strip() != f"{args.tag_cache_size:#x}":
        size_file.write_text(f"{args.tag_cache_size:#x}\n")
    tag_cache_define = [] if args.tag_cache_size is None else [f"-DHALO_PORT_TAG_CACHE_SIZE={args.tag_cache_size:#x}"]
    network_file = build_dir / NETWORK_FILE
    if not args.network:
        network_file.unlink(missing_ok=True)
    elif not network_file.exists():
        network_file.write_text("the distributed netcode: halo_port_capacity.h's HALO_DC_NETWORK_ values\n")
    # (the network build's fixed regions: halo_port_capacity.h)
    tag_cache_define += ["-DHALO_DC_NETWORK=1"] if args.network else []
    # (the disc's, likewise; make_disc.sh and the converter read the file)
    disc_file = build_dir / DISC_FILE
    disc_mode = NETWORK_MP_DISC if args.network_mp else disc
    if disc_mode is None:
        disc_file.unlink(missing_ok=True)
    elif not disc_file.exists() or disc_file.read_text().strip() != disc_mode:
        disc_file.write_text(disc_mode + "\n")
    tag_cache_define += [f"-DHALO_DC_DISC_{disc.upper()}=1"] if disc else []
    # (phase CM2, the campaign disc's levers: --campaign-pools shrinks the game state, whose size build.py reads from the
    # marker file; the others are defines of the units that use them)
    pools_file = build_dir / CAMPAIGN_POOLS_FILE
    if not args.campaign_pools:
        pools_file.unlink(missing_ok=True)
    elif not pools_file.exists():
        pools_file.write_text("halo_port_capacity.h's HALO_DC_CAMPAIGN_POOLS_ values\n")
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_POOLS=1"] if args.campaign_pools else []
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_PATH_STATE=1"] if args.campaign_path_state else []
    tag_cache_define += ["-DHALO_DC_AI_DEBUG_OUT=1"] if args.ai_debug_out else []
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_BSP_FORGET=1"] if args.campaign_bsp_forget else []
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_OCCLUSION_VIEWS=1"] if args.campaign_occlusion_views else []
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_SKY_VIEWS=1"] if args.campaign_sky_views else []
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_PORTAL_INPLACE=1"] if args.campaign_portal_inplace else []
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_SURFACE_MASKS=1"] if args.campaign_surface_masks else []
    tag_cache_define += ["-DHALO_DC_CAMPAIGN_TH_TABLES=1"] if args.campaign_th_tables else []
    # (DEVELOPMENT, --profile-generate: the fixed regions raised for the instrumented image; make_disc.sh and the
    # converter read the file)
    if args.profile_generate and args.pgo_layout:
        parser.error("--profile-generate and --pgo-layout: one builds the profile, the other uses it")
    if args.fixed_raise <= 0 or args.fixed_raise % 0x1000:
        parser.error("--fixed-raise: a positive multiple of 4 KB")
    # (phase DISC2: the fixed regions at the top of RAM; --ram32-layout, which --profile-generate implies, at the top of
    # Flycast's 32 MB; --watch-vblank's guard after the tag cache takes its 16 KB from under the top)
    fixed_raise = (args.fixed_raise if args.profile_generate or args.ram32_layout else 0) - \
        (WATCH_VBLANK_GUARD_SIZE if args.watch_vblank else 0)
    raise_file = build_dir / FIXED_RAISE_FILE
    if not fixed_raise:
        raise_file.unlink(missing_ok=True)
    elif not raise_file.exists() or raise_file.read_text().strip() != f"{fixed_raise:#x}":
        raise_file.write_text(f"{fixed_raise:#x}\n")
    tag_cache_define += [f"-DHALO_DC_FIXED_RAISE={fixed_raise:#x}"] if fixed_raise else []
    # (the network disc: the multiplayer disc's, with its own fixed regions, halo_port_capacity.h)
    tag_cache_define += ["-DHALO_DC_NETWORK_MP=1"] if args.network_mp else []
    # (phase OP1: and split screen in it, the modes switched at run time: dc_one_program.c)
    tag_cache_define += ["-DHALO_DC_ONE_PROGRAM=1"] if args.one_program else []
    # (phase CTL: Controller Setup per pad, ui_widget.c and player_ui.c)
    tag_cache_define += ["-DHALO_DC_CTL_SCREEN=1"] if args.ctl_screen else []
    # (task W5, user 2026-11-18: "we have never used serial for debug": a release build writes nothing to the serial port, no
    # raw handler at 1.56 Mbaud, no game line: dc_stub.c, dc_main.c. Every other build keeps it, for Flycast's serial log)
    tag_cache_define += ["-DHALO_DC_NO_SERIAL_DEBUG=1"] if args.release_cut else []
    # (phase BR1: the bug report; in a release cut its own malloc wraps, which dc_heap_strict.c's are elsewhere)
    tag_cache_define += (["-DHALO_DC_BUG_REPORT=1", f"-DHALO_DC_BUG_REPORT_URL=\\\"{args.bug_report_url}\\\"",
                          f"-DHALO_DC_BUG_REPORT_HANG_SECONDS={args.bug_report_hang_seconds}"] +
                         (["-DHALO_DC_BUG_REPORT_WRAP_MALLOC=1"] if args.release_cut and not args.trace_malloc else []) +
                         (["-DHALO_DC_PROBE_BUG_REPORT=1", f"-DHALO_DC_BUG_REPORT_PROBE_HOLD={args.bug_report_hold}"]
                          if args.bug_report_probe else [])) if args.bug_report else []
    tag_cache_define += [f"-DHALO_DC_RELEASE_NUMBER={args.release_number}"] if args.release_number else []
    tag_cache_define += ["-DHALO_DC_ONE_NET_VIEWS_LEAN=1"] if args.one_net_views_lean else []
    # (the network disc's game thread at the multiplayer disc's 192 KB: measuring its depth with --stacks)
    tag_cache_define += ["-DHALO_DC_NETWORK_MP_STACK_192=1"] if args.network_stack_192 else []
    # (phase MSS: the menus' split screen game, the game's own server and client over dc_loopback_net.c)
    tag_cache_define += ["-DHALO_DC_MENU_START=1"] if args.menu_start else []
    tag_cache_define += [f"-DHALO_DC_TEST_GAME_SECONDS={args.test_game_seconds}"] if args.test_game_seconds else []
    # (phase OP3: the release cut leaves out network_test.c, the scripted test sessions: dc_network_distributed.c's stand-ins)
    network_test_out = args.release_cut and not args.keep_network_test and args.network_mp
    left_out = (*DC_DEBUG_GAME_UNITS, *(DISC_GAME_UNITS[disc] if disc else ()),
                *(DC_RELEASE_CUT_GAME_UNITS if args.release_cut else ()),
                *((DC_RELEASE_CUT_TERMINAL,) if args.release_cut and not args.keep_terminal else ()))
    # (the game's maths through SH4ZAM, dc_sh4zam.h: exact by default)
    sh4zam_library = None
    if args.sh4zam:
        sh4zam_library = build_sh4zam(args.sh4zam_dir)
        args.sh4zam_dir = sh4zam_library.parent.parent if args.sh4zam_dir else SH4ZAM_SUBMODULE
    tag_cache_define += (["-DHALO_DC_SH4ZAM=1"] if args.sh4zam else []) + \
                        (["-DHALO_DC_SH4ZAM_FAST=1"] if args.sh4zam == "fast" else [])
    # (make_disc.sh writes the maps' trim reports here)
    (build_dir / "trim").mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(opence / "tools"))
    from ninja_syntax import Writer  # OpenCE's copy of ninja's own module

    kos = kos_environment()
    config = json.loads((opence / "port/linux/port.json").read_text())
    game = config["game"]

    def q(path: Path) -> str:
        return shlex.quote(str(path))

    def rq(path: Path) -> str:
        """a path as the compiler is given it (phase PGP, N113 section 7): GCC's profile ids hash the source path as
        written, so a unit and its headers are named relative to the build directory, which sits in the same place
        in every checkout (build/NAME under it); a path outside the checkout stays absolute"""
        path = Path(path)
        if not path.resolve().is_relative_to(ROOT):
            return shlex.quote(str(path))
        return shlex.quote(os.path.relpath(path, build_dir))

    def game_sources() -> list:
        excluded = game.get("exclude", [])
        root = opence / game["root"]
        # (and the other disc's units: DISC_GAME_UNITS)
        return sorted(
            source for source in root.rglob("*.c")
            if not any(source.relative_to(opence).as_posix() == name
                       or (name.endswith("/") and source.relative_to(opence).as_posix().startswith(name))
                       for name in (*excluded, *left_out))
        )

    semantics_header = build_dir / "halo_msvc_semantics.h"
    prefix_header = DC_DIR / "include/halo_dc_prefix.h"
    # the debug switches' defines, in every unit's flags: the game's, the
    # platform layer's and OpenCE's platform units' (dc_xbox_*.c are built as
    # those, dc_xbox_native.c as the game's; a define in one set only left the
    # others' code out, and its counters read zero)
    debug_defines = [
        *(["-DHALO_DC_WATCHDOG=1"] if args.watchdog else []),
        *(["-DHALO_DC_VALIDATE_PVR=1"] if args.validate_pvr else []),
        *(["-DHALO_DC_PVR_WAIT_WHOLE=1"] if args.pvr_wait_whole else []),
        *(["-DHALO_DC_PERF_OVERLAY=1"] if args.perf_overlay else []),
        *(["-DHALO_DC_PERF_OVERLAY_NO_QR=1"] if args.perf_overlay_no_qr else []),
        *(["-DHALO_DC_FPS_OVERLAY=1"] if args.fps_overlay else []),
        *(["-DHALO_DC_SCREEN_LOG=1"] if args.screen_log else []),
        *(["-DHALO_DC_DCLOAD_CONSOLE=1"] if args.dcload_console else []),
        # (task SPP: every unit, the menus' message too)
        *(["-DHALO_DC_SERIAL_PPP=1"] if args.serial_ppp else []),
        *(["-DHALO_DC_PERF_HEADLESS=1"] if args.perf_headless else []),
        *([f"-DHALO_DC_DCLOAD_STAMP=\\\"{args.dcload_stamp}\\\""] if args.dcload_stamp else []),
        *([f"-DHALO_DC_DCLOAD_HANG_SECONDS={args.dcload_hang_seconds}", f"-DHALO_DC_DCLOAD_BOOT_SECONDS={args.dcload_boot_seconds}",
           f"-DHALO_DC_DCLOAD_RUN_SECONDS={args.dcload_run_cap}",
           f"-DHALO_DC_DCLOAD_HOST_SECONDS={args.dcload_host_seconds}"] if args.dcload_console else []),
        *([f"-DHALO_DC_DCLOAD_FRAMES={args.dcload_frames}"] if args.dcload_frames else []),
        *([f"-DHALO_DC_VRAM_SQUEEZE_KB={args.vram_squeeze}"] if args.vram_squeeze else []),
        *(["-DHALO_DC_DCLOAD_NO_TICK_CHECK=1"] if args.dcload_no_tick_check else []),
        *(["-DHALO_DC_DCLOAD_QUIET=1"] if args.dcload_quiet else []),
        *(["-DHALO_DC_DCLOAD_PC_MAPS=1"] if args.dcload_pc_maps else []),
        *(["-DHALO_DC_VMU_READ_TEST=1"] if args.vmu_read_test else []),
        *([f"-DHALO_DC_VMU_SAFETY_TEST={args.vmu_safety_test}"] if args.vmu_safety_test else []),
        *(["-DHALO_DC_VMU_SAVE_TEST=1"] if args.vmu_save_test else []),
        *([f"-DHALO_DC_DCLOAD_HW_WDT={'WDT_RST_MANUAL' if args.dcload_hw_watchdog == 'manual' else 'WDT_RST_POWER_ON'}"]
          if args.dcload_hw_watchdog else []),
        *(["-DHALO_DC_DCLOAD_HANG_TEST=1"] if args.dcload_hang_test else []),
        *(["-DHALO_DC_PHASE_TIMERS=1"] if args.phase_timers else []),
        *(["-DHALO_DC_HUD_CENSUS=1"] if args.hud_census else []),
        *(["-DHALO_DC_ITEM_CENSUS=1"] if args.item_census else []),
        *(["-DHALO_DC_MEMSET_CENSUS=1"] if args.memset_census else []),
        *(["-DHALO_DC_FP_NEAR_COUNT=1"] if args.fp_near_count else []),
        *(["-DHALO_DC_TICK_CENSUS=1"] if args.tick_census else []),
        *(["-DHALO_DC_CAMPAIGN_CENSUS=1"] if args.campaign_census else []),
        *(["-DHALO_DC_NATIVE_HUD=1"] if not args.no_native_hud else []),
        *(["-DHALO_DC_HUD_PANELS=1"] if args.hud_panels else []),
        *(["-DHALO_DC_HUD_PANELS_CHECK=1"] if args.hud_panels_check else []),
        *(["-DHALO_DC_HUD_BATCH=1"] if args.hud_batch else []),
        *(["-DHALO_DC_DECALS_LAZY=1"] if args.decals_lazy else []),
        *(["-DHALO_DC_HUD_SWEEP_TABLE=1"] if args.hud_sweep_table else []),
        *(["-DHALO_DC_HUD_HEAD_MEMO=1"] if args.hud_head_memo else []),
        *(["-DHALO_DC_LEAN_ASSERT=1", "-DHALO_DC_NO_HS_HELP=1", "-DHALO_DC_NO_PROFILE=1"] if not args.debug_text else []),
        *(["-DHALO_DC_ASSERTS_OUT=1"] if not (args.debug_text or args.no_asserts_out) else []),
        *(["-DHALO_DC_HIGHWATER=1"] if args.highwater else []),
        *(["-DHALO_DC_COLLISION_LOG_OFF=1"] if args.collision_log_off else []),
        *(["-DHALO_DC_ANTENNA_MATH=1"] if args.antenna_math else []),
        *(["-DHALO_DC_CLEAR_QUAD=1"] if args.clear_quad else []),
        *(["-DHALO_DC_FADE_FTRV=1"] if args.fade_ftrv else []),
        *(["-DHALO_DC_SMALL_WINS_3_AB=1"] if args.small_wins_3_ab else []),
        *(["-DHALO_DC_TELEPORTER_INDEX=1"] if args.teleporter_index else []),
        *(["-DHALO_DC_TELEPORTER_INDEX_CHECK=1"] if args.teleporter_index_check else []),
        *(["-DHALO_DC_SMALL_WINS_4_AB=1"] if args.small_wins_4_ab else []),
        *(["-DHALO_DC_DROP_CASINGS=1"] if args.drop_casings else []),
        *(["-DHALO_DC_DROP_CASINGS_2V=1"] if args.drop_casings_2v else []),
        *(["-DHALO_DC_LIGHTS_SKIP=1"] if args.lights_skip else []),
        *(["-DHALO_DC_SPRITE_CULL=1"] if args.sprite_cull else []),
        *(["-DHALO_DC_SPRITE_CULL_AB=1"] if (args.sprite_cull_ab or args.small_wins_7_ab) else []),
        *(["-DHALO_DC_LIGHTS_SKIP_BEGIN=1"] if args.lights_skip_begin else []),
        *(["-DHALO_DC_LIGHTS_SKIP_CHECK=1"] if args.lights_skip_check else []),
        *(["-DHALO_DC_TA_SEND_LINES=1"] if args.ta_send_lines else []),
        *(["-DHALO_DC_SURFACE_DECODE_LAZY=1"] if args.surface_decode_lazy else []),
        *(["-DHALO_DC_SURFACE_DECODE_LAZY_CHECK=1"] if args.surface_decode_lazy_check else []),
        *(["-DHALO_DC_TA_SEND_NO_WBACK=1"] if args.ta_send_no_wback or args.ta_send_no_wback_check else []),
        *(["-DHALO_DC_TA_SEND_NO_WBACK_CHECK=1"] if args.ta_send_no_wback_check else []),
        *(["-DHALO_DC_PACING_HOLD=1"] if args.pacing_hold else []),
        *(["-DHALO_DC_LISTS_BUFFERED=1"] if args.lists_buffered else []),
        *(["-DHALO_DC_IMPACT_SMOKE_HALF=1"] if args.impact_smoke_half else []),
        *(["-DHALO_DC_R2_D276=1"] if args.particle_thin_2v else []),
        *(["-DHALO_DC_R2_D277=1"] if args.body_least_lod_2v else []),
        *(["-DHALO_DC_R2_D278=1"] if args.model_lights_out_2v else []),
        *(["-DHALO_DC_PARTICLE_THIN=1"] if args.particle_thin and not args.no_particle_thin else []),
        *(["-DHALO_DC_BODY_LEAST_LOD=1"] if args.body_least_lod and not args.no_body_least_lod else []),
        *(["-DHALO_DC_GLASS_FLAT=1"] if args.glass_flat and not args.no_glass_flat else []),
        *(["-DHALO_DC_GLASS_OFF=1"] if args.glass_off else []),
        *(["-DHALO_DC_GLASS_FLAT_PRINT=1"] if args.glass_flat_print else []),
        *(["-DHALO_DC_GLASS_FLAT_2V=1"] if args.glass_flat_2v else []),
        *(["-DHALO_DC_GLASS_CUT_MAPS=1"] if args.glass_cut_maps else []),
        *(["-DHALO_DC_GT_AB=1", "-DHALO_DC_GT_GALLERY=1"] if args.gt_gallery else []),
        *(["-DHALO_DC_OWN_BODY_LEAST=1"] if args.own_body_least and not args.no_own_body_least else []),
        *(["-DHALO_DC_PARTICLE_QUARTER=1"] if args.particle_quarter and not args.no_particle_quarter else []),
        *(["-DHALO_DC_GT_AB=1"] if args.gt_ab else []),
        *(["-DHALO_DC_FLIP_BUFFER=1"] if args.flip_buffer else []),
        *(["-DHALO_DC_COMPOSITE_DUE=1"] if args.composite_due else []),
        *(["-DHALO_DC_FB_AB=1"] if args.fb_ab else []),
        *(["-DHALO_DC_FIXTURES_TOUCH=1"] if args.fixtures_touch else []),
        *(["-DHALO_DC_FIXTURES_TOUCH_CHECK=1"] if args.fixtures_touch_check else []),
        *(["-DHALO_DC_ITEM_SPAWN_ONCE=1"] if args.item_spawn_once else []),
        *(["-DHALO_DC_ITEM_SPAWN_ONCE_CHECK=1"] if args.item_spawn_once_check else []),
        *(["-DHALO_DC_FTIS_AB=1"] if args.ftis_ab else []),
        *(["-DHALO_DC_FTIS_AB_NULLS=1"] if args.ftis_ab_nulls else []),
        *(["-DHALO_DC_R2_D284=1"] if args.occlusion_ev_2v else []),
        *(["-DHALO_DC_OUTSIDE_BOUND=1"] if args.outside_bound else []),
        *(["-DHALO_DC_ENGINE_ITEM_PEEK=1"] if args.engine_item_peek else []),
        *(["-DHALO_DC_VERIFY_VECTORS_OUT=1"] if args.verify_vectors_out else []),
        *(["-DHALO_DC_TICK_AB=1"] if args.tick_small_wins_ab else []),
        *(["-DHALO_DC_TICK_AB_NULLS=1"] if args.tick_small_wins_ab_nulls else []),
        *(["-DHALO_DC_OEV2V_AB=1"] if args.oev2v_ab else []),
        *(["-DHALO_DC_OEV2V_AB_NULLS=1"] if args.oev2v_ab_nulls else []),
        *(["-DHALO_DC_OBJECT_SETUP_KEPT=1"] if args.object_setup_kept else []),
        *(["-DHALO_DC_OBJECT_SETUP_KEPT_CHECK=1"] if args.object_setup_kept_check else []),
        *(["-DHALO_DC_ITEM_RUNS=1"] if args.item_runs else []),
        *(["-DHALO_DC_ITEM_RUNS_CHECK=1"] if args.item_runs_check else []),
        *(["-DHALO_DC_LIT_COLOURS_KEPT=1"] if args.lit_colours_kept else []),
        *(["-DHALO_DC_LIT_COLOURS_KEPT_CHECK=1"] if args.lit_colours_kept_check else []),
        *(["-DHALO_DC_NODE_MATRICES_KEPT=1"] if args.node_matrices_kept else []),
        *(["-DHALO_DC_NODE_MATRICES_KEPT_CHECK=1"] if args.node_matrices_kept_check else []),
        *([f"-DHALO_DC_KS_AB=1", f"-DHALO_DC_KS_AB_BITS={args.ks_ab}u", f"-DHALO_DC_KS_AB_BASE={args.ks_ab_base}u"]
          if args.ks_ab else []),
        *(["-DHALO_DC_KS_AB_NULLS=1"] if args.ks_ab_nulls else []),
        *(["-DHALO_DC_FP_ONE_SHADE=1"] if args.fp_one_shade else []),
        *(["-DHALO_DC_FP_ONE_SHADE_CHECK=1"] if args.fp_one_shade_check else []),
        *(["-DHALO_DC_NATIVE_MULTIPLY_UNROLLED=1"] if args.native_multiply_unrolled else []),
        *(["-DHALO_DC_NATIVE_MULTIPLY_UNROLLED_CHECK=1"] if args.native_multiply_unrolled_check else []),
        *(["-DHALO_DC_RENDER_MULTIPLY_FTRV=1"] if args.render_multiply_ftrv else []),
        *(["-DHALO_DC_RENDER_MULTIPLY_FTRV_CHECK=1"] if args.render_multiply_ftrv_check else []),
        *([f"-DHALO_DC_RX_AB=1", f"-DHALO_DC_RX_AB_BITS={args.rx_ab}u", f"-DHALO_DC_RX_AB_BASE={args.rx_ab_base}u"]
          if args.rx_ab else []),
        *(["-DHALO_DC_RX_AB_NULLS=1"] if args.rx_ab_nulls else []),
        *(["-DHALO_DC_MODEL_GROUP_LEAN=1"] if args.model_group_lean else []),
        *(["-DHALO_DC_MODEL_GROUP_LEAN_CHECK=1"] if args.model_group_lean_check else []),
        *(["-DHALO_DC_LONG_WAY_SHORT=1"] if args.long_way_short else []),
        *(["-DHALO_DC_MODEL_GLASS_REPLAY=1"] if args.model_glass_replay else []),
        *([f"-DHALO_DC_TPX_AB=1", f"-DHALO_DC_TPX_AB_BITS={args.tpx_ab}u", f"-DHALO_DC_TPX_AB_BASE={args.tpx_ab_base}u"]
          if args.tpx_ab else []),
        *(["-DHALO_DC_TPX_AB_NULLS=1"] if args.tpx_ab_nulls else []),
        *(["-DHALO_DC_POSE_NATIVE=1"] if args.pose_native else []),
        *(["-DHALO_DC_POSE_NATIVE_CHECK=1"] if args.pose_native_check else []),
        *(["-DHALO_DC_PN_AB=1", f"-DHALO_DC_PN_AB_BITS={args.pn_ab_bits}u", f"-DHALO_DC_PN_AB_BASE={args.pn_ab_base}u"]
          if args.pn_ab else []),
        *(["-DHALO_DC_LIGHTS_FRAME_ONCE=1"] if args.lights_frame_once else []),
        *(["-DHALO_DC_LIGHTS_FRAME_ONCE_CHECK=1"] if args.lights_frame_once_check else []),
        *(["-DHALO_DC_PN_AB_NULLS=1"] if args.pn_ab_nulls else []),
        *(["-DHALO_DC_HUD_TEXT_QUAD_STRIP=1"] if args.hud_text_quads_strip else []),
        *(["-DHALO_DC_PSR=1"] if args.psr else []),
        *(["-DHALO_DC_PSR_CHECK=1"] if args.psr_check else []),
        *(["-DHALO_DC_SW7_AB=1", f"-DHALO_DC_SW7_AB_BITS={args.sw7_ab_bits}u", f"-DHALO_DC_SW7_AB_BASE={args.sw7_ab_base}u"]
          if args.sw7_ab else []),
        *(["-DHALO_DC_SW7_AB_NULLS=1"] if args.sw7_ab_nulls else []),
        *(["-DHALO_DC_OCCLUSION_EARLY_CACHE=1"] if args.occlusion_early_cache else []),
        *(["-DHALO_DC_OCCLUSION_EARLY_CACHE_CHECK=1"] if args.occlusion_early_cache_check else []),
        *(["-DHALO_DC_EC_AB=1", f"-DHALO_DC_EC_AB_BITS={args.ec_ab_bits}u", f"-DHALO_DC_EC_AB_BASE={args.ec_ab_base}u"]
          if args.ec_ab else []),
        *(["-DHALO_DC_OCCLUSION_EARLY_CHILDREN=1"] if args.occlusion_early_children else []),
        *(["-DHALO_DC_EC_AB_NULLS=1"] if args.ec_ab_nulls else []),
        *(["-DHALO_DC_FB_AB_NULLS=1"] if args.fb_ab_nulls else []),
        *(["-DHALO_DC_DEAD_VIEW_FREEZE=1"] if args.dead_view_freeze else []),
        *(["-DHALO_DC_DEAD_VIEW_LEAN=1"] if args.dead_view_lean else []),
        *(["-DHALO_DC_DEAD_VIEW_BLACK=1"] if args.dead_view_black else []),
        *([f"-DHALO_DC_DV_BLACK_TICKS={args.dead_view_black_ticks}"] if args.dead_view_black_ticks != 30 else []),
        *(["-DHALO_DC_DVB_AB=1"] if args.dvb_ab else []),
        *(["-DHALO_DC_DVB_AB_NULLS=1"] if args.dvb_ab_nulls else []),
        *(["-DHALO_DC_DV_AB=1"] if args.dv_ab else []),
        *(["-DHALO_DC_DV_AB_NULLS=1"] if args.dv_ab_nulls else []),
        *(["-DHALO_DC_FLARE_NATIVE=1"] if args.flare_native and not args.no_flare_native else []),
        *(["-DHALO_DC_FN_AB=1"] if args.fn_ab else []),
        *(["-DHALO_DC_FN_AB_NULLS=1"] if args.fn_ab_nulls else []),
        *(["-DHALO_DC_FLARE_NATIVE_ANY=1"] if (args.flare_native and not args.no_flare_native) or args.fn_ab else []),
        *(["-DHALO_DC_GT_AB_NULLS=1"] if args.gt_ab_nulls else []),
        *(["-DHALO_DC_MODEL_LIGHTS_OUT=1"] if args.model_lights_out and not args.no_model_lights_out else []),
        *(["-DHALO_DC_SMALL_WINS_5_AB=1"] if args.small_wins_5_ab else []),
        *([f"-DHALO_DC_SPIN_US={args.spin_us}"] if args.spin_us else []),
        *(["-DHALO_DC_GLYPH_CACHE=1"] if args.glyph_cache else []),
        *(["-DHALO_DC_CROSSHAIR_STAGGER=1"] if args.crosshair_stagger else []),
        *(["-DHALO_DC_NAV_STAGGER=1"] if args.nav_stagger else []),
        *(["-DHALO_DC_GLYPH_CACHE_CHECK=1"] if args.glyph_cache_check else []),
        *(["-DHALO_DC_SMALL_WINS_6_AB=1"] if args.small_wins_6_ab else []),
        *(["-DHALO_DC_SMALL_WINS_7_AB=1"] if args.small_wins_7_ab else []),
        *(["-DHALO_DC_SMALL_WINS_8_AB=1"] if args.small_wins_8_ab else []),
        *(["-DHALO_DC_SMALL_WINS_N131_AB=1"] if args.small_wins_n131_ab else []),
        *(["-DHALO_DC_SOUND_ITEMS_AB=1"] if args.sound_items_ab else []),
        *(["-DHALO_DC_PAIR_EMIT=1"] if args.pair_emit else []),
        *(["-DHALO_DC_PAIR_EMIT_CHECK=1"] if args.pair_emit_check else []),
        *(["-DHALO_DC_PAIR_EMIT_AB=1"] if args.pair_emit_ab else []),
        *(["-DHALO_DC_SPECULAR_SKIP=1"] if args.specular_skip else []),
        *(["-DHALO_DC_SPECULAR_SKIP_CHECK=1"] if args.specular_skip_check else []),
        *(["-DHALO_DC_SPECULAR_SKIP_AB=1"] if args.specular_skip_ab else []),
        *(["-DHALO_DC_GROUPS_PIPELINED=1"] if args.groups_pipelined else []),
        *(["-DHALO_DC_N76_AB=1"] if args.n76_ab else []),
        *(["-DHALO_DC_SMALL_COPIES=1"] if args.small_copies else []),
        *(["-DHALO_DC_RELATIVE_ONCE=1"] if args.relative_once else []),
        *(["-DHALO_DC_MATRIX_UNROLLED=1"] if args.matrix_unrolled else []),
        *(["-DHALO_DC_MATRIX_UNROLLED_CHECK=1"] if args.matrix_unrolled_check else []),
        *(["-DHALO_DC_MATRIX_UNROLLED_AB=1"] if args.matrix_unrolled_ab else []),
        *(["-DHALO_DC_FRUSTUM_CAMERA_ONCE=1"] if args.frustum_camera_once else []),
        *(["-DHALO_DC_FRUSTUM_CAMERA_ONCE_CHECK=1"] if args.frustum_camera_once_check else []),
        *(["-DHALO_DC_OBJECTS_WALKED_ONCE=1"] if args.objects_walked_once else []),
        *(["-DHALO_DC_OBJECTS_WALKED_ONCE_CHECK=1"] if args.objects_walked_once_check else []),
        *(["-DHALO_DC_SMALL_WINS_20_AB=1"] if args.small_wins_20_ab else []),
        *(["-DHALO_DC_TRANSPARENT_EMPTY_FAST=1"] if args.transparent_empty_fast else []),
        *(["-DHALO_DC_TRANSPARENT_EMPTY_FAST_CHECK=1"] if args.transparent_empty_fast_check else []),
        *(["-DHALO_DC_OCCLUSION_EIGHT=1"] if args.occlusion_eight else []),
        *(["-DHALO_DC_POPCOUNT_INLINE=1"] if args.popcount_inline else []),
        *(["-DHALO_DC_SMALL_WINS_22_AB=1"] if args.small_wins_22_ab else []),
        *(["-DHALO_DC_OCCLUSION_GRID_64=1"] if args.occlusion_grid_64 and not args.no_occlusion_grid_64 else []),
        *(["-DHALO_DC_OCCLUSION_GRID_64_AB=1"] if args.occlusion_grid_64_ab else []),
        *(["-DHALO_DC_STATIC_LIGHT_MEMO=1"] if args.static_light_memo else []),
        *(["-DHALO_DC_STATIC_LIGHT_MEMO_CHECK=1"] if args.static_light_memo_check else []),
        *(["-DHALO_DC_STATIC_LIGHT_MEMO_AB=1"] if args.static_light_memo_ab else []),
        *(["-DHALO_DC_GLYPH_CACHE_AB=1"] if args.glyph_cache_ab else []),
        *(["-DHALO_DC_VIEW_TILES_KEPT=1"] if args.view_tiles_kept else []),
        *(["-DHALO_DC_COMPOSITE_TILE_SLOT=1"] if args.composite_tile_slot else []),
        *(["-DHALO_DC_COMPOSITE_TILE_SLOT_CHECK=1"] if args.composite_tile_slot_check else []),
        *(["-DHALO_DC_COMPOSITE_TILE_SLOT_AB=1"] if args.composite_tile_slot_ab else []),
        *(["-DHALO_DC_VIEW_TILES_KEPT_AB=1"] if args.view_tiles_kept_ab else []),
        *(["-DHALO_DC_HUD_HALF_RATE=1"] if args.hud_half_rate else []),
        *(["-DHALO_DC_HUD_HALF_RATE_CHECK=1"] if args.hud_half_rate_check else []),
        *(["-DHALO_DC_HUD_HALF_RATE_2V=1"] if args.hud_half_rate_2v and args.ha2v_start is None
          and (args.hud_half_rate or args.hud_half_rate_check) else []),
        *([f"-DHALO_DC_HA2V_START={args.ha2v_start}"] if args.ha2v_start is not None
          and (args.hud_half_rate or args.hud_half_rate_check) else []),
        *(["-DHALO_DC_HUD_HALF_RATE_AB=1"] if args.hud_half_rate_ab else []),
        *(["-DHALO_DC_HUD_HALF_RATE_AB_NULLS=1"] if args.hud_half_rate_ab_nulls else []),
        *(["-DHALO_DC_HUD_RETAINED_WIDE=1"] if args.hud_retained_wide else []),
        *(["-DHALO_DC_HUD_RETAINED_WIDE_CHECK=1"] if args.hud_retained_wide_check else []),
        *(["-DHALO_DC_HUD_RETAINED_WIDE_AB=1"] if args.hud_retained_wide_ab else []),
        *(["-DHALO_DC_HUD_RETAINED_WIDE_ANY=1"] if args.hud_retained_wide or args.hud_retained_wide_check or
          args.hud_retained_wide_ab else []),
        *(["-DHALO_DC_HUD_RUN_COPY=1"] if args.hud_run_copy else []),
        *(["-DHALO_DC_HUD_RUN_COPY_CHECK=1"] if args.hud_run_copy_check else []),
        *(["-DHALO_DC_HUD_RUN_COPY_AB=1"] if args.hud_run_copy_ab else []),
        *(["-DHALO_DC_NAV_METER_OFF=1"] if args.nav_meter_off else []),
        *(["-DHALO_DC_NAV_METER_OFF_AB=1"] if args.nav_meter_off_ab else []),
        *([f"-DHALO_DC_TEST_FLAG_TURN={1 if args.test_flag_turn < 0 else args.test_flag_turn + 1}"]
          if args.test_flag_turn is not None else []),
        *(["-DHALO_DC_METER_BAKE_CACHE=1"] if args.meter_bake_cache else []),
        *(["-DHALO_DC_METER_BAKE_CACHE_CHECK=1"] if args.meter_bake_cache_check else []),
        *(["-DHALO_DC_METER_BAKE_CACHE_AB=1"] if args.meter_bake_cache_ab else []),
        *(["-DHALO_DC_FP_GLASS_ONE_PASS=1"] if args.fp_glass_one_pass else []),
        *(["-DHALO_DC_FP_SEE_THROUGH_FLAT=1"] if args.fp_see_through_flat else []),
        *(["-DHALO_DC_NEEDLES_AB=1"] if args.needles_ab else []),
        *(["-DHALO_DC_METER_VERTEX_LEAN=1"] if args.meter_vertex_lean else []),
        *(["-DHALO_DC_METER_VERTEX_LEAN_AB=1"] if args.meter_vertex_lean_ab else []),
        *(["-DHALO_DC_HUD_TEXT_QUADS=1"] if args.hud_text_quads else []),
        *(["-DHALO_DC_HUD_TEXT_QUADS_CHECK=1"] if args.hud_text_quads_check else []),
        *(["-DHALO_DC_HUD_TEXT_QUADS_AB=1"] if args.hud_text_quads_ab else []),
        *(["-DHALO_DC_OCCLUSION_STILL=1"] if args.occlusion_still else []),
        *(["-DHALO_DC_OCCLUSION_STILL_CHECK=1"] if args.occlusion_still_check else []),
        *(["-DHALO_DC_OCCLUSION_STILL_AB=1"] if args.occlusion_still_ab else []),
        *(["-DHALO_DC_WALK_KEPT=1"] if args.walk_kept else []),
        *(["-DHALO_DC_WALK_KEPT_CHECK=1"] if args.walk_kept_check else []),
        *(["-DHALO_DC_WALK_KEPT_AB=1"] if args.walk_kept_ab else []),
        *(["-DHALO_DC_WALK_KEPT_BIG=1"] if args.walk_kept_big else []),
        *(["-DHALO_DC_WALK_KEPT_BIG_AB=1"] if args.walk_kept_big_ab else []),
        *(["-DHALO_DC_N111_FOG_OFF=1"] if args.n111_structure_fog_off else []),
        *(["-DHALO_DC_PVR_TABLE_FOG=1"] if args.pvr_table_fog or args.pvr_table_fog_ab else []),
        *(["-DHALO_DC_PVR_TABLE_FOG_AB=1"] if args.pvr_table_fog_ab else []),
        *(["-DHALO_DC_PVR_TABLE_FOG_AB_ALT=1"] if args.pvr_table_fog_ab_alt else []),
        *(["-DHALO_DC_FK_RANGE_TWO=1"] if args.fk_range_two else []),
        *(["-DHALO_DC_FK_RANGE_TWO_AB=1"] if args.pvr_table_fog_ab and args.fk_two_in_flight and
          not args.no_fk_range_two else []),
        *(["-DHALO_DC_MESHLET_BOXES=1"] if args.meshlet_boxes else []),
        *(["-DHALO_DC_MESHLET_BOXES_CHECK=1"] if args.meshlet_boxes_check else []),
        *(["-DHALO_DC_MESHLET_BOXES_AB=1"] if args.meshlet_boxes_ab else []),
        *(["-DHALO_DC_NEAR_BY_VERTEX=1"] if args.near_by_vertex else []),
        *(["-DHALO_DC_NEAR_BY_VERTEX_AB=1"] if args.near_by_vertex_ab else []),
        *(["-DHALO_DC_FOG_LAZY=1"] if args.fog_lazy else []),
        *(["-DHALO_DC_FOG_LAZY_CHECK=1"] if args.fog_lazy_check else []),
        *(["-DHALO_DC_FOG_LAZY_AB=1"] if args.fog_lazy_ab else []),
        *(["-DHALO_DC_FLARES_PREP_OFF=1"] if args.flares_prep_off else []),
        *(["-DHALO_DC_FLARES_PREP_OFF_AB=1"] if args.flares_prep_off_ab else []),
        *([f"-DHALO_DC_FP_HIDE_VIEWS={args.fp_hide_views}"] if args.fp_hide_views else []),
        *(["-DHALO_DC_FP_HIDE_AB=1"] if args.fp_hide_ab or args.fp_parts_ab else []),
        *(["-DHALO_DC_FP_LIVE_1VIEW=1"] if args.fp_live_1view else []),
        *(["-DHALO_DC_FP_LIVE_1VIEW_AB=1"] if args.fp_live_1view_ab else []),
        *(["-DHALO_DC_FP_PARTS_AB=1"] if args.fp_parts_ab else []),
        *(["-DHALO_DC_FP_LEAN=1"] if args.fp_lean else []),
        *(["-DHALO_DC_FP_SCREENS_OPAQUE=1"] if args.fp_screens_opaque else []),
        *(["-DHALO_DC_FP_SCREENS_OPAQUE_CHECK=1"] if args.fp_screens_opaque_check else []),
        *(["-DHALO_DC_FP_SCREENS_TEST=1"] if args.fp_screens_test else []),
        *(["-DHALO_DC_FP_FADE_ONCE=1"] if args.fp_fade_once else []),
        *(["-DHALO_DC_FP_FADE_ONCE_AB=1"] if args.fp_fade_once_ab else []),
        *(["-DHALO_DC_FP_FADE_ONCE_CHECK=1"] if args.fp_fade_once_check else []),
        *(["-DHALO_DC_FP_GROUP=1"] if args.fp_group else []),
        *(["-DHALO_DC_FP_GROUP_AB=1"] if args.fp_group_ab else []),
        *(["-DHALO_DC_FP_GROUP_CHECK=1"] if args.fp_group_check else []),
        *(["-DHALO_DC_NATIVE_LIGHTS=1"] if args.native_lights else []),
        *(["-DHALO_DC_NATIVE_LIGHTS_AB=1"] if args.native_lights_ab else []),
        *(["-DHALO_DC_NATIVE_LIGHTS_AB_NULLS=1"] if args.native_lights_ab_nulls else []),
        *(["-DHALO_DC_NATIVE_LIGHTS_CHECK=1"] if args.native_lights_check else []),
        *(["-DHALO_DC_FP_LEAN_AB=1"] if args.fp_lean_ab else []),
        *(["-DHALO_DC_FP_LEAN_PARITY=1"] if args.fp_lean_parity else []),
        *(["-DHALO_DC_FP_LEAN_CHECK=1"] if args.fp_lean_check else []),
        *([f"-DHALO_DC_FP_HIDE_PART={dict(arms=2, weapon=4, screens=8, pose=16)[args.fp_hide_part]}"]
          if args.fp_hide_part else []),
        *(["-DHALO_DC_FP_HIDE_CHECK=1"] if args.fp_hide_check else []),
        *(["-DHALO_DC_KEPT_LAZY=1"] if args.kept_lazy else []),
        *(["-DHALO_DC_PARTICLE_RUNS=1"] if args.particle_runs else []),
        *(["-DHALO_DC_PARTICLE_RUNS_ALPHA=1"] if args.particle_runs_alpha else []),
        *(["-DHALO_DC_PARTICLE_RUNS_AB=1"] if args.particle_runs_ab else []),
        *([f"-DHALO_DC_PARTICLE_RUNS_PICTURES={args.particle_runs_pictures}"] if args.particle_runs_pictures else []),
        *(["-DHALO_DC_CONTRAIL_STRIP=1"] if args.contrail_strip else []),
        *(["-DHALO_DC_CONTRAIL_STRIP_CHECK=1"] if args.contrail_strip_check else []),
        *(["-DHALO_DC_CONTRAIL_STRIP_AB=1"] if args.contrail_strip_ab else []),
        *(["-DHALO_DC_UNLIT_RUNS=1"] if args.unlit_runs else []),
        *(["-DHALO_DC_UNLIT_RUNS_CHECK=1"] if args.unlit_runs_check else []),
        *(["-DHALO_DC_UNLIT_RUNS_AB=1"] if args.unlit_runs_ab else []),
        *(["-DHALO_DC_FRUSTUM_KERNEL=1"] if args.frustum_kernel and not args.no_frustum_kernel else []),
        *(["-DHALO_DC_FRUSTUM_KERNEL_CHECK=1"] if args.frustum_kernel_check else []),
        *(["-DHALO_DC_FRUSTUM_KERNEL_AB=1"] if args.frustum_kernel_ab else []),
        *(["-DHALO_DC_FRUSTUM_KERNEL_AB_NULLS=1"] if args.frustum_kernel_ab_nulls else []),
        *(["-DHALO_DC_KEPT_LAZY_CHECK=1"] if args.kept_lazy_check else []),
        *(["-DHALO_DC_KEPT_LAZY_AB=1"] if args.kept_lazy_ab else []),
        *(["-DHALO_DC_NEAR_CORNERS=1"] if args.near_corners or args.near_corners_check else []),
        *(["-DHALO_DC_NEAR_CORNERS_CHECK=1"] if args.near_corners_check else []),
        *(["-DHALO_DC_NEAR_CORNERS_AB=1"] if args.near_corners_ab else []),
        *(["-DHALO_DC_DETAIL_LAZY=1"] if args.detail_lazy or args.detail_lazy_check else []),
        *(["-DHALO_DC_DETAIL_LAZY_CHECK=1"] if args.detail_lazy_check else []),
        *(["-DHALO_DC_DETAIL_LAZY_AB=1"] if args.detail_lazy_ab else []),
        *(["-DHALO_DC_CROSSINGS_KERNEL=1"] if args.crossings_kernel or args.crossings_kernel_check else []),
        *(["-DHALO_DC_CROSSINGS_KERNEL_CHECK=1"] if args.crossings_kernel_check else []),
        *(["-DHALO_DC_CROSSINGS_KERNEL_AB=1"] if args.crossings_kernel_ab else []),
        *(["-DHALO_DC_PORTAL_HULLS=1"] if args.portal_hulls_kernel else []),
        *(["-DHALO_DC_VISIBILITY_PRUNE=1"] if args.visibility_prune else []),
        *(["-DHALO_DC_PORTAL_KERNEL_AB=1"] if args.portal_kernel_ab else []),
        *(["-DHALO_DC_BOUNDS_WALK=1"] if args.bounds_walk else []),
        *(["-DHALO_DC_BOUNDS_WALK_CHECK=1"] if args.bounds_walk_check else []),
        *(["-DHALO_DC_BOUNDS_WALK_AB=1"] if args.bounds_walk_ab else []),
        # (phase MG: --glass-short-check digests every sender too, so a replay sent another way than the long way
        # differs from its first word)
        *(["-DHALO_DC_SENDER_DIGEST=1"] if args.near_corners_check or args.detail_lazy_check or
          args.crossings_kernel_check or args.glass_short_check or args.decals_native_check or
          args.fk_scheduled_check else []),
        *(["-DHALO_DC_GEOM_PIECES=1"] if args.geom_pieces else []),
        *(["-DHALO_DC_GEOM_PIECES_CHECK=1"] if args.geom_pieces_check else []),
        *(["-DHALO_DC_GEOM_PIECES_AB=1"] if args.geom_pieces_ab else []),
        *(["-DHALO_DC_HV=1"] if args.hv else []),
        *(["-DHALO_DC_HV_AB=1"] if args.hv_ab else []),
        *(["-DHALO_DC_SKY_STRIP_DECK_AB=1"] if args.sky_strip_deck_ab else []),
        *(["-DHALO_DC_SHIELD_BAND_AB=1"] if args.shield_band_ab else []),
        *(["-DHALO_DC_WATER_RIPPLE_AB=1"] if args.water_ripple_ab else []),
        *(["-DHALO_DC_HV_CLUSTERS=1"] if args.hv_clusters else []),
        *(["-DHALO_DC_HV_OPEN_WALK=1"] if args.hv_open_walk else []),
        *(["-DHALO_DC_HV_PIECES=1"] if args.hv_pieces else []),
        *(["-DHALO_DC_HV_PIECES_AB=1"] if args.hv_pieces_ab else []),
        *(["-DHALO_DC_HV_DECALS=1"] if args.hv_decals else []),
        *([f"-DHALO_DC_DECALS_LIFE={args.decals_life}f"] if args.decals_life is not None else []),
        *([f"-DHALO_DC_DECALS_CAP={args.decals_cap}"] if args.decals_cap is not None else []),
        *(["-DHALO_DC_HV_DECAL_BOX=1"] if args.hv_decal_box else []),
        *(["-DHALO_DC_HV_BIRTH_PREFILTER=1"] if args.hv_birth_prefilter else []),
        *(["-DHALO_DC_HV_DECAL_QUEUE=1"] if args.hv_decal_queue else []),
        *(["-DHALO_DC_HV_DECAL_CHECK=1"] if args.hv_decal_check else []),
        *(["-DHALO_DC_LRUV_GAPS=1"] if args.lruv_gaps else []),
        *(["-DHALO_DC_LRUV_GAPS_CHECK=1"] if args.lruv_gaps_check else []),
        *([f"-DHALO_DC_HV4_AB={['clusters', 'clusters-decals', 'open-walk'].index(args.hv4_ab) + 1}"] if args.hv4_ab else []),
        *(["-DHALO_DC_HV_SHOW=1"] if args.hv_show or args.hv_check else []),
        *(["-DHALO_DC_HV_CHECK=1"] if args.hv_check else []),
        *(["-DHALO_DC_HV_CONTROL=1"] if args.hv_check_control else []),
        *(["-DHALO_DC_HV_CHECK_EQUAL=1"] if args.hv_check_equal else []),
        *(["-DHALO_DC_HV_CHECK_GROW=1"] if args.hv_check_grow else []),
        *([f"-DHALO_DC_HV_KEEP={args.hv_keep_meshlet}"] if args.hv_keep_meshlet is not None else []),
        *(["-DHALO_DC_HV_COUNTS=1"] if args.hv_counts or args.hv_show else []),
        *(["-DHALO_DC_FAR_VERSIONS=1"] if args.far_versions or args.far_versions_ab else []),
        *(["-DHALO_DC_FAR_VERSIONS_AB=1"] if args.far_versions_ab else []),
        *(["-DHALO_DC_FAR_STRUCTURE=1"] if args.far_structure else []),
        *([f"-DHALO_DC_FAR_STRUCTURE_SCALE={args.far_structure_scale}f"] if args.far_structure and args.far_structure_scale else []),
        *([f"-DHALO_DC_FAR_STRUCTURE_MIN_VIEWS={args.far_structure_min_views}"] if args.far_structure and args.far_structure_min_views else []),
        *(["-DHALO_DC_FAR_PASS=1"] if args.far_pass or args.far_vertex_light else []),
        *(["-DHALO_DC_FAR_VERTEX_LIGHT=1"] if args.far_vertex_light else []),
        *([f"-DHALO_DC_FAR_PASS_SCALE={args.far_pass_scale}f"] if (args.far_pass or args.far_vertex_light) and args.far_pass_scale else []),
        *([f"-DHALO_DC_FAR_PASS_MIN_VIEWS={args.far_pass_min_views}"] if (args.far_pass or args.far_vertex_light) and args.far_pass_min_views else []),
        *(["-DHALO_DC_FOG_FOLD_TABLE=1"] if args.fog_fold_table else []),
        *(["-DHALO_DC_FOG_FOLD_TABLE_CHECK=1"] if args.fog_fold_table_check else []),
        *(["-DHALO_DC_FOG_FOLD_REST=1"] if args.fog_fold_rest else []),
        *(["-DHALO_DC_FOG_REACH=1"] if args.fog_reach else []),
        *(["-DHALO_DC_FOG_REACH_CHECK=1"] if args.fog_reach_check else []),
        *(["-DHALO_DC_FOG_FOLD_REST_CHECK=1"] if args.fog_fold_rest_check else []),
        *(["-DHALO_DC_NEAR_BY_VERTEX_CHECK=1"] if args.near_by_vertex_check else []),
        *(["-DHALO_DC_LEAN_SMALL=1"] if args.lean_small else []),
        *(["-DHALO_DC_LEAN_SMALL_AB=1"] if args.lean_small_ab else []),
        *(["-DHALO_DC_LEAN_SMALL_CHECK=1"] if args.lean_small_check else []),
        *(["-DHALO_DC_LEAN_SMALL_PARITY=1"] if args.lean_small_parity else []),
        *(["-DHALO_DC_LEAN_UNITS=1"] if args.lean_units else []),
        *(["-DHALO_DC_FAR_ANTENNA_CUT=1"] if args.far_antenna_cut and not args.no_far_antenna_cut else []),
        *(["-DHALO_DC_FAR_TRANSPARENT_CUT=1"] if args.far_transparent_cut and not args.no_far_transparent_cut else []),
        *(["-DHALO_DC_LEAN_UNITS_CHECK=1"] if args.lean_units_check else []),
        *(["-DHALO_DC_N72_AB=1"] if args.n72_ab else []),
        *(["-DHALO_DC_INT16_TWO=1"] if args.int16_two else []),
        *(["-DHALO_DC_INT16_TWO_CHECK=1"] if args.int16_two_check else []),
        *(["-DHALO_DC_OPUS_SMALL_AB=1"] if args.opus_small_ab else []),
        *(["-DHALO_DC_LIT_CACHE=1"] if args.lit_cache else []),
        *(["-DHALO_DC_LIT_CACHE_CHECK=1"] if args.lit_cache_check else []),
        *(["-DHALO_DC_NEAR_WALK_TWO=1"] if args.near_walk_two else []),
        *(["-DHALO_DC_NEAR_WALK_TWO_CHECK=1"] if args.near_walk_two_check else []),
        *(["-DHALO_DC_SPHERE_WALK=1"] if args.sphere_walk else []),
        *(["-DHALO_DC_SPHERE_WALK_CHECK=1"] if args.sphere_walk_check else []),
        *(["-DHALO_DC_SOUND_ITEMS_AB_ALL=1"] if args.sound_items_all_ab else []),
        *(["-DHALO_DC_SOUND_CEILING_AB=1"] if args.sound_ceiling_ab else []),
        *(["-DHALO_DC_SOUND_CACHE_DMA=1"] if args.sound_cache_dma else []),
        *([f"-DHALO_DC_SOUND_CACHE_KB={args.sound_cache_kb}"] if args.sound_cache_kb else []),
        *(["-DHALO_DC_SOUND_BOUNCE_16K=1"] if args.sound_bounce_16k else []),
        *(["-DHALO_DC_NET_PLAYERS_BY_GAME=1"] if args.net_players_by_game else []),
        *(["-DHALO_DC_NET_DIET=1"] if args.net_diet else []),
        *(["-DHALO_DC_NET_QUEUE_GROW=1"] if args.net_queue_grow else []),
        *(["-DHALO_DC_NET_COUNTS=1"] if args.network_mp else []),
        *(["-DHALO_DC_TCP_STREAM_4K=1"] if args.tcp_stream_4k else []),
        *(["-DHALO_DC_ITEM_INDEX=1"] if args.item_index else []),
        *(["-DHALO_DC_ITEM_INDEX_CHECK=1"] if args.item_index_check else []),
        *(["-DHALO_DC_ITEM_INDEX_AB=1"] if args.item_index_ab else []),
        *(["-DHALO_DC_PVR_PASS_GROUP=1"] if args.pvr_pass_group else []),
        *(["-DHALO_DC_PVR_PASS_GROUP_CHECK=1"] if args.pvr_pass_group_check else []),
        *(["-DHALO_DC_SOUND_LONG_LEAD=1"] if args.sound_long_lead else []),
        *(["-DHALO_DC_SOUND_GAINS=1"] if args.sound_gains_on_change else []),
        *(["-DHALO_DC_SOUND_SETTLE=1"] if args.sound_settle_memo else []),
        *(["-DHALO_DC_SOUND_UPDATE_20=1"] if args.sound_update_20ms or args.sound_update_grid or args.sound_update_half else []),
        *(["-DHALO_DC_SOUND_HALF=1"] if args.sound_update_half else []),
        *(["-DHALO_DC_SOUND_DRIFT_OFF=1"] if args.no_sound_drift_carry else []),
        *(["-DHALO_DC_SOUND_CURSOR_CLAMP=1"] if args.no_sound_cursor_keep else []),
        *(["-DHALO_DC_SOUND_EDGE_OFF=1"] if args.no_sound_edge_guard else []),
        *(["-DHALO_DC_SOUND_LOAD_UNCHECKED=1"] if args.no_sound_load_check else []),
        *(["-DHALO_DC_SOUND_BOUNCE_FREED=1"] if args.no_sound_bounce_kept else []),
        *(["-DHALO_DC_SOUND_CLOSE=1"] if args.sound_close_keep else []),
        *(["-DHALO_DC_SOUND_GRID=1"] if args.sound_update_grid else []),
        *(["-DHALO_DC_SOUND_WAKE_PROMPT=1"] if args.sound_wake_prompt else []),
        *(["-DHALO_DC_SOUND_SND2_AB=1"] if args.sound_snd2_ab else []),
        *(["-DHALO_DC_SOUND_CLOSE_CHAINS=1"] if args.sound_close_chains else []),
        *(["-DHALO_DC_SOUND_GAINS_KEEP=1"] if args.sound_gains_keep else []),
        *(["-DHALO_DC_SOUND_ACTIVE_WALK=1"] if args.sound_active_walk else []),
        *(["-DHALO_DC_SOUND_BRIDGE_SCAN=1"] if args.sound_bridge_scan else []),
        # (phase SND's A/B: all four's code, switched by window; SND2_AB's updates and gaps counters ride along)
        *(["-DHALO_DC_SOUND_FIXES_AB=1", "-DHALO_DC_SOUND_SND2_AB=1"] if args.sound_fixes_ab else []),
        *(["-DHALO_DC_SOUND_ARM7=1"] if args.sound_arm7 else []),
        *(["-DHALO_DC_SOUND_ARM7_CHECK=1"] if args.sound_arm7_check else []),
        *(["-DHALO_DC_SOUND_ARM7_DIAG=1"] if args.sound_arm7_diag else []),
        *(["-DHALO_DC_SOUND_ARM7_KOS_PATH=1"] if args.sound_arm7_kos_path else []),
        *(["-DHALO_DC_SOUND_ARM7_AB=1"] if args.sound_arm7_ab else []),
        *(["-DHALO_DC_SOUND_ARM7_AB_CLOSING=1"] if args.sound_arm7_ab_closing else []),
        *(["-DHALO_DC_SOUND_SETTLE_CHECK=1"] if args.sound_settle_check else []),
        *(["-DHALO_DC_SOUND_GAINS_CHECK=1"] if args.sound_gains_check else []),
        *(["-DHALO_DC_SOUND_ACTIVE_CHECK=1"] if args.sound_active_check else []),
        *(["-DHALO_DC_LIGHTS_ONCE=1"] if args.lights_once else []),
        *(["-DHALO_DC_SPHERE_MEMO=1"] if args.sphere_memo else []),
        *(["-DHALO_DC_MARKER_MEMO=1"] if args.marker_memo else []),
        *(["-DHALO_DC_MARKER_MEMO_CHECK=1"] if args.marker_memo_check else []),
        *(["-DHALO_DC_SPHERE_MEMO_CHECK=1"] if args.sphere_memo_check else []),
        *(["-DHALO_DC_LIGHTS_ONCE_CHECK=1"] if args.lights_once_check else []),
        *(["-DHALO_DC_OCCLUSION_BATCH=1"] if args.occlusion_batch else []),
        *(["-DHALO_DC_MATERIAL_SLOT=1"] if args.material_slot else []),
        *(["-DHALO_DC_DIGEST_PREF=1"] if args.digest_prefetch else []),
        *(["-DHALO_DC_OCCLUSION_BATCH_CHECK=1"] if args.occlusion_batch_check else []),
        *(["-DHALO_DC_OCCLUSION_CONE=1"] if args.occlusion_cone else []),
        *(["-DHALO_DC_OCCLUSION_CONE_CHECK=1"] if args.occlusion_cone_check else []),
        *(["-DHALO_DC_FK_TWO_IN_FLIGHT=1"] if args.fk_two_in_flight else []),
        *(["-DHALO_DC_FK_TWO_IN_FLIGHT_AB=1"] if args.fk_two_in_flight_ab else []),
        *(["-DHALO_DC_FP_FACING=1"] if args.fp_facing else []),
        *(["-DHALO_DC_FP_FACING_AB=1"] if args.fp_facing_ab else []),
        *(["-DHALO_DC_FP_BAKED=1"] if args.fp_baked else []),
        *(["-DHALO_DC_FP_BAKED_AB=1"] if args.fp_baked_ab else []),
        *(["-DHALO_DC_LOD_HYSTERESIS=1"] if args.lod_hysteresis else []),
        *(["-DHALO_DC_FAR_COVER_AB=1"] if args.far_cover_ab else []),
        *(["-DHALO_DC_PRESENT_HIDE=1"] if args.present_hide else []),
        *(["-DHALO_DC_PRESENT_HIDE_AB=1"] if args.present_hide_ab else []),
        *(["-DHALO_DC_PRESENT_HIDE_CHECK=1"] if args.present_hide_check else []),
        *(["-DHALO_DC_FP_SCREEN=1"] if args.fp_screen else []),
        *(["-DHALO_DC_FP_SCREEN_AB=1"] if args.fp_screen_ab else []),
        *(["-DHALO_DC_FP_STENCIL=1"] if args.fp_stencil else []),
        *(["-DHALO_DC_FP_STENCIL_AB=1"] if args.fp_stencil_ab else []),
        *([f"-DHALO_DC_FP_STENCIL_VARIANT={args.fp_stencil_variant}"] if args.fp_stencil_variant else []),
        *(["-DHALO_DC_FP_FACING_CHECK=1"] if args.fp_facing_check else []),
        *(["-DHALO_DC_FP_DARK=1"] if args.fp_dark else []),
        *(["-DHALO_DC_FP_DARK_CHECK=1"] if args.fp_dark_check else []),
        *(["-DHALO_DC_SMALL_KERNELS_AB=1"] if args.small_kernels_ab else []),
        *(["-DHALO_DC_HUD_PANELS_AB=1"] if args.hud_ab else []),
        *(["-DHALO_DC_KING_BATCH=1"] if args.king_batch else []),
        *(["-DHALO_DC_KING_BATCH_AB=1"] if args.king_ab else []),
        *(["-DHALO_DC_NO_GEOM_V2=1"] if args.no_geom_v2 else []),
        *(["-DHALO_DC_GEOM_V2_AB=1"] if args.geom_v2_ab else []),
        *(["-DHALO_DC_GEOM_V2_CHECK=1"] if args.geom_v2_check else []),
        *(["-DHALO_DC_DECALS_SHARED_LIFE=1"] if args.decals_shared_life else []),
        *(["-DHALO_DC_DECALS_SHARED_LIFE_AB=1"] if args.decals_shared_life_ab else []),
        *(["-DHALO_DC_NATIVE_DECALS=1"] if args.native_decals else []),
        *(["-DHALO_DC_NATIVE_DECALS_CHECK=1"] if args.native_decals_check else []),
        *(["-DHALO_DC_NATIVE_DECALS_AB=1"] if args.native_decals_ab else []),
        *(["-DHALO_DC_DECALS_NATIVE=1"] if args.decals_native else []),
        *(["-DHALO_DC_DECALS_NATIVE_CHECK=1"] if args.decals_native_check else []),
        *(["-DHALO_DC_DECALS_NATIVE_AB=1"] if args.decals_native_ab else []),
        *(["-DHALO_DC_DECALS_NATIVE_CLIP=1"] if args.decals_native_clip else []),
        *(["-DHALO_DC_DECALS_NATIVE_CLIP_AB=1"] if args.decals_native_clip_ab else []),
        *(["-DHALO_DC_MODEL_LIGHTS_REF=1"] if args.model_lights_ref else []),
        *(["-DHALO_DC_MODEL_LIGHTS_REF_CHECK=1"] if args.model_lights_ref_check else []),
        *(["-DHALO_DC_CORPSE_RAY_KEEP=1"] if args.corpse_ray_keep and not args.corpse_ray_keep_check else []),
        *(["-DHALO_DC_CORPSE_RAY_KEEP_CHECK=1"] if args.corpse_ray_keep_check else []),
        *(["-DHALO_DC_CORPSE_RAY_KEEP_AB=1"] if args.corpse_ray_keep_ab else []),
        *(["-DHALO_DC_MEMSET_MOVCA_CHECK=1"] if args.memset_movca_check else []),
        *(["-DHALO_DC_MODEL_LIGHTS_REF_AB=1"] if args.model_lights_ref_ab else []),
        *(["-DHALO_DC_MEMSET_MOVCA=1"] if args.memset_movca else []),
        *(["-DHALO_DC_MEMSET_MOVCA_AB=1"] if args.memset_movca_ab else []),
        *(["-DHALO_DC_BENCH_CLOCK=1"] if args.bench_clock else []),
        *(["-DHALO_DC_COPIES_SHZ_SMALL=1"] if args.copies_shz_small else []),
        *(["-DHALO_DC_PVR_STATE_WORDS=1"] if args.pvr_state_words else []),
        *(["-DHALO_DC_SW4_AB=1"] if args.sw4_ab else []),
        *(["-DHALO_DC_NATIVE_FLARES=1"] if args.native_flares and not args.native_flares_check else []),
        *(["-DHALO_DC_NATIVE_FLARES_CHECK=1"] if args.native_flares_check else []),
        *(["-DHALO_DC_FLARE_OCCLUSION=1"] if args.flare_occlusion else []),
        *(["-DHALO_DC_NATIVE_FLARES_AB=1"] if args.native_flares_ab else []),
        *(["-DHALO_DC_SPLIT_CONES=1"] if args.split_cone_cut else []),
        *([f"-DHALO_DC_SPLIT_CONE_METRES={args.split_cone_metres}f"] if args.split_cone_cut or args.split_effects_ab or args.cuts_ab else []),
        *(["-DHALO_DC_SPLIT_FLARES_OFF=1"] if args.split_flares_off else []),
        *(["-DHALO_DC_SPLIT_EFFECTS_AB=1"] if args.split_effects_ab else []),
        *(["-DHALO_DC_CUTS_AB=1"] if args.cuts_ab else []),
        "-DHALO_DC_GLOW_WALLS_READ=1",
        *(["-DHALO_DC_SPLIT_GLOW_WALLS=1"] if args.split_glow_walls else []),
        *(["-DHALO_DC_SPLIT_DETAIL_OFF=1"] if args.split_detail_off else []),
        *(["-DHALO_DC_SPLIT_FP=1"] if args.split_fp else []),
        *(["-DHALO_DC_SAMPLE_PROFILE=1"] if args.sample_profile else []),
        *(["-DHALO_DC_FIGHT_QUIET=1"] if args.fight_quiet else []),
        *(["-DHALO_DC_DESPAWN=1"] if despawn_on else []),
        *([f"-DHALO_DC_DESPAWN_BODY_SECONDS={args.despawn_bodies}f",
           f"-DHALO_DC_DESPAWN_FADE_SECONDS={args.despawn_fade}f"] if args.despawn_bodies else []),
        *([f"-DHALO_DC_DESPAWN_GRENADE_SECONDS={args.despawn_grenades}f"] if args.despawn_grenades else []),
        *([f"-DHALO_DC_DESPAWN_WEAPON_SECONDS={args.despawn_weapons}f"] if args.despawn_weapons else []),
        *([f"-DHALO_DC_DESPAWN_GRENADE_CAP={args.despawn_grenade_cap}"] if args.despawn_grenade_cap else []),
        *([f"-DHALO_DC_DESPAWN_WEAPON_CAP={args.despawn_weapon_cap}"] if args.despawn_weapon_cap else []),
        *(["-DHALO_DC_DESPAWN_FULL_GRENADES=1"] if args.despawn_full_grenades else []),
        *(["-DHALO_DC_DESPAWN_SPAWN_WEAPONS=1"] if args.despawn_spawn_weapons else []),
        *(["-DHALO_DC_DESPAWN_ONE_PER_TYPE=1"] if args.despawn_one_per_type else []),
        *([f"-DHALO_DC_DESPAWN_NEAR_COUNT={int(args.despawn_grenades_near.split(',')[0])}",
           f"-DHALO_DC_DESPAWN_NEAR_RADIUS={float(args.despawn_grenades_near.split(',')[1])}f"]
          if args.despawn_grenades_near else []),
        *(["-DHALO_DC_DESPAWN_CENSUS=1"] if args.despawn_census else []),
        *([f"-DHALO_DC_DECALS_LIFE_SCALE={args.decals_life_scale}f"] if args.decals_life_scale is not None else []),
        *(["-DHALO_DC_DECALS_LIFE_SCALE_AB=1"] if args.decals_life_scale_ab else []),
        *(["-DHALO_DC_DECALS_LIFE_SCALE_AB_NULL=1"] if args.decals_life_scale_ab_null else []),
        *([f"-DSAMPLE_START_FRAME={args.sample_profile_window.split(',')[0]}",
           f"-DSAMPLE_SECONDS={args.sample_profile_window.split(',')[1]}"] if args.sample_profile_window else []),
        *(["-DHALO_DC_SOUND_AB=1"] if args.sound_ab else []),
        *(["-DHALO_DC_SOUND_LOG=1"] if args.sound_log else []),
        *(["-DHALO_DC_MICROBENCH=1"] if args.microbench else []),
        *(["-DHALO_DC_VERTEX_FLOOR=1"] if args.vertex_floor else []),
        *(["-DHALO_DC_SAMPLE_DRAW=1"] if args.sample_profile in ("draw", "lines") else []),
        *(["-DHALO_DC_SAMPLE_LINES=1"] if args.sample_profile == "lines" else []),
        *([f"-DHALO_DC_TA_CENSUS={args.ta_census}"] if args.ta_census else []),
        *([f"-DHALO_DC_TA_VIEWS={args.ta_views}"] if args.ta_views else []),
        *(["-DHALO_DC_OPTIONAL_HOLD=1"] if args.optional_hold else []),
        *([f"-DHALO_DC_EFFECTS_CENSUS={args.effects_census}"] if args.effects_census else []),
        *(["-DHALO_DC_SKY_CACHE=1"] if args.sky_cache else []),
        *(["-DHALO_DC_FIRST_PERSON_FLAT=1"] if args.first_person_flat else []),
        *([f"-DHALO_DC_AB={args.ab}"] if args.ab else []),
        *([f"-DHALO_DC_AB_START={args.ab_start}"] if args.ab and args.ab_start else []),
        *([f"-DHALO_DC_AB_INTERLEAVE={args.ab_interleave}"] if args.ab and args.ab_interleave else []),
        *(["-DHALO_DC_VERTEX_AUDIT=1"] if args.vertex_audit else []),
        *(["-DHALO_DC_STALLS=1"] if args.stalls else []),
        *(["-DHALO_DC_PATH_SPLIT=1"] if args.path_split else []),
        *(["-DHALO_DC_STALLS_STRUCTURE=1"] if args.stalls_structure else []),
        *(["-DHALO_DC_STATUS=1"] if args.status else []),
        *(["-DHALO_DC_STACKS=1"] if args.stacks else []),
        *(["-DHALO_DC_NO_CD_DMA=1"] if args.no_cd_dma else []),
        *(["-DHALO_DC_WATCH_VBLANK=1"] if args.watch_vblank else []),
        *(["-DHALO_DC_TAG_TAIL_WATCH=1"] if args.tag_tail_watch else []),
        *(["-DHALO_DC_TAG_TAIL_ARENA=1"] if args.tag_tail_arena else []),
        *(["-DHALO_DC_POOL_SHRINK=1"] if args.pool_shrink else []),
        *(["-DHALO_DC_NATIVE_SELFTEST=1"] if args.native_selftest else []),
        *(["-DHALO_DC_HEAP_STRICT_SELFTEST=1"] if args.heap_strict_selftest else []),
        *(["-DHALO_DC_ANIMATION_SELFTEST=1"] if args.animation_selftest else []),
        *(["-DHALO_DC_BENCH_DETAIL=1"] if args.bench_detail else []),
        *(["-DHALO_DC_AUTOFIRE=1"] if args.autofire else []),
        *(["-DHALO_DC_TEST_ZOOM=1"] if args.test_zoom else []),
        *(["-DHALO_DC_FUSED_EMIT=1"] if args.fused_emit else []),
        *(["-DHALO_DC_CULL_TINY=1"] if args.cull_tiny else []),
        *([f"-DHALO_DC_CULL_SMALL={args.cull_small!r}f"] if args.cull_small is not None else []),
        *(["-DHALO_DC_UV_REBASE=1"] if not args.no_uv_rebase else []),
        *([f"-DHALO_DC_UV_OFFSET_TEST={args.uv_offset_test}"] if args.uv_offset_test else []),
        *([f"-DHALO_DC_WL_CHECK={args.wl_check}"] if args.wl_check else []),
        *([f"-DHALO_DC_WL_TIME_AHEAD={args.wl_time_ahead!r}f"] if args.wl_time_ahead else []),
        *([f"-DHALO_DC_WL_TOUR={args.wl_tour}"] if args.wl_tour else []),
        *([f"-DHALO_DC_WL_EVERY={args.wl_every}"] if args.wl_every else []),
        *(["-DHALO_DC_WL_HOTKEY=1"] if args.wl_hotkey else []),
        *(["-DHALO_DC_WL_POISON=1"] if args.wl_poison else []),
        *([f"-DHALO_DC_FLICKER_FILTER={ {'full-screen': 1, 'off': 2}[args.flicker_filter]}"]
          if args.flicker_filter != "kos" else []),
        *(["-DHALO_DC_WL_OPB_EVENTS=1"] if args.wl_opb_events else []),
        *([f"-DHALO_DC_WL_OPB_OVERFLOW={args.wl_opb.split(',')[0]}",
           f"-DHALO_DC_WL_OPB_TRANSLUCENT={args.wl_opb.split(',')[1]}"] if args.wl_opb else []),
        *(["-DHALO_DC_WHOLE_MESHLETS=1"] if args.whole_meshlets else []),
        *(["-DHALO_DC_SETUP_AT_LOAD=1"] if not args.no_setup_at_load or args.setup_at_load_ab or args.small_gains_ab
          else []),
        *(["-DHALO_DC_SETUP_AT_LOAD_AB=1"] if args.setup_at_load_ab or args.small_gains_ab else []),
        *(["-DHALO_DC_HEADERS_KEPT=1"] if args.headers_kept and args.hk_start is None and not args.headers_kept_check else []),
        *(["-DHALO_DC_HEADERS_KEPT_CHECK=1"] if args.headers_kept_check else []),
        *([f"-DHALO_DC_HK_START={args.hk_start}"] if args.hk_start is not None else []),
        *(["-DHALO_DC_FLOOR_NEAR_WALK=1"] if args.floor_near_walk or args.small_gains_ab else []),
        *(["-DHALO_DC_MODEL_GROUPS_KEPT=1"] if args.model_groups_kept or args.small_gains_2_ab or args.floor_driver_ab
          else []),
        *(["-DHALO_DC_FLOOR_DRIVER=1"] if args.floor_driver or args.floor_driver_ab else []),
        *(["-DHALO_DC_FLOOR_DRIVER_AB=1"] if args.floor_driver_ab else []),
        *(["-DHALO_DC_SQ_HOLD=1"] if args.sq_hold or args.small_gains_2_ab else []),
        *(["-DHALO_DC_PVR_PASS_LEAN=1"] if args.pvr_pass_lean or args.pvr_pass_lean_ab else []),
        *(["-DHALO_DC_SETUP_ONCE=1"] if args.setup_once_a_frame or args.setup_once_check or args.setup_once_ab or
          args.small_wins_4_ab else []),
        *(["-DHALO_DC_SETUP_ONCE_AB=1"] if args.setup_once_ab else []),
        *(["-DHALO_DC_SETUP_ONCE_CHECK=1"] if args.setup_once_check else []),
        *(["-DHALO_DC_MESHLET_SETUP=1"] if args.meshlet_setup else []),
        *(["-DHALO_DC_STRUCTURE_LIST=1"] if args.structure_list or args.structure_list_ab or
          args.structure_list_alternate or args.structure_list_check or args.structure_draws or
          args.structure_draws_alternate or args.structure_draws_ab or args.structure_draws_check else []),
        *(["-DHALO_DC_STRUCTURE_LIST_AB=1"] if args.structure_list_ab or args.structure_draws_ab else []),
        *(["-DHALO_DC_STRUCTURE_LIST_ALTERNATE=1"] if args.structure_list_alternate or args.structure_draws_alternate or
          args.structure_draws_check else []),
        *(["-DHALO_DC_STRUCTURE_DRAWS=1"] if args.structure_draws or args.structure_draws_alternate or
          args.structure_draws_ab or args.structure_draws_check else []),
        *(["-DHALO_DC_TA_DIGEST=1"] if args.structure_draws_check else []),
        *(["-DHALO_DC_STRUCTURE_LIST_CHECK=1"] if args.structure_list_check else []),
        *(["-DHALO_DC_SETUP_ONCE_LIT=1"] if args.setup_once_lit else []),
        *(["-DHALO_DC_PVR_PASS_LEAN_AB=1"] if args.pvr_pass_lean_ab else []),
        *(["-DHALO_DC_SMALL_GAINS_2_AB=1"] if args.small_gains_2_ab else []),
        *(["-DHALO_DC_SMALL_GAINS_AB=1"] if args.small_gains_ab else []),
        *(["-DHALO_DC_SCRATCH_MOVCA=1"] if args.scratch_movca else []),
        *(["-DHALO_DC_SCRATCH_PACK=1"] if args.scratch_pack else []),
        *(["-DHALO_DC_SCRATCH_AB=1"] if args.scratch_ab else []),
        *(["-DHALO_DC_STRUCTURE_DRIVER=1"] if args.structure_driver else []),
        *(["-DHALO_DC_STRUCTURE_DRIVER_AB=1"] if args.structure_driver_ab else []),
        *(["-DHALO_DC_STRUCTURE_SWEEPS=1"] if args.structure_sweeps else []),
        *(["-DHALO_DC_STRUCTURE_SWEEPS_AB=1"] if args.structure_sweeps_ab else []),
        *(["-DHALO_DC_STRUCTURE_SWEEPS_CHECK=1"] if args.structure_sweeps_check else []),
        *(["-DHALO_DC_STRUCTURE_EMPTY_DRAWS=1"] if args.structure_empty_draws else []),
        *(["-DHALO_DC_STRUCTURE_EMPTY_DRAWS_CHECK=1"] if args.structure_empty_draws_check else []),
        *(["-DHALO_DC_STRUCTURE_EMPTY_DRAWS_AB=1"] if args.structure_empty_draws_ab else []),
        *(["-DHALO_DC_FOG_KERNEL=1"] if args.fog_kernel else []),
        *(["-DHALO_DC_FOG_KERNEL_CHECK=1"] if args.fog_kernel_check else []),
        *(["-DHALO_DC_FOG_KERNEL_AB=1"] if args.fog_kernel_ab else []),
        *(["-DHALO_DC_FK_SCHEDULED=1"] if args.fk_scheduled else []),
        *(["-DHALO_DC_FK_SCHEDULED_CHECK=1"] if args.fk_scheduled_check else []),
        *(["-DHALO_DC_FOG_KERNEL_PIPELINED=1"] if args.fog_kernel_pipelined else []),
        *(["-DHALO_DC_FOG_KERNEL_PIPELINED_CHECK=1"] if args.fog_kernel_pipelined_check else []),
        *(["-DHALO_DC_FOG_KERNEL_PIPELINED_AB=1"] if args.fog_kernel_pipelined_ab else []),
        *(["-DHALO_DC_FOG_FOLD=1"] if args.fog_fold else []),
        *(["-DHALO_DC_FOG_FOLD_CHECK=1"] if args.fog_fold_check else []),
        *(["-DHALO_DC_FOG_FOLD_AB=1"] if args.fog_fold_ab else []),
        *(["-DHALO_DC_MODEL_ROUTINE=1"] if args.model_routine else []),
        *(["-DHALO_DC_MODEL_ROUTINE_CHECK=1", "-DHALO_DC_TA_DIGEST=1"] if args.model_routine_check else []),
        *(["-DHALO_DC_MODEL_ROUTINE_AB=1"] if args.model_routine_ab else []),
        *(["-DHALO_DC_TRANSPARENT_SHORT=1"] if args.transparent_short else []),
        *(["-DHALO_DC_TRANSPARENT_SHORT_CHECK=1"] if args.transparent_short_check else []),
        *(["-DHALO_DC_TRANSPARENT_SHORT_AB=1"] if args.transparent_short_ab else []),
        *(["-DHALO_DC_TRANSPARENT_SHORT_PARITY=1"] if args.transparent_short_parity else []),
        *(["-DHALO_DC_GLASS_SHORT=1"] if args.glass_short else []),
        *(["-DHALO_DC_LIGHT_MEMO_WAYS=1"] if args.light_memo_ways else []),
        *(["-DHALO_DC_SMALL_OBJECTS_LEAN=1"] if args.small_objects_lean else []),
        *(["-DHALO_DC_FO_AB=1", "-DHALO_DC_LIGHT_MEMO_WAYS_AB=1", "-DHALO_DC_SMALL_OBJECTS_LEAN_AB=1"]
          if args.fo_ab else []),
        *(["-DHALO_DC_FO_AB_REPEAT=1"] if args.fo_ab_repeat else []),
        *(["-DHALO_DC_SMALL_OBJECTS_ENV=1"] if args.small_objects_env else []),
        *(["-DHALO_DC_NO_FUSED_KEPT=1"] if args.no_fused_kept else []),
        *(["-DHALO_DC_STATIC_MERGE=1"] if args.static_merge else []),
        *(["-DHALO_DC_STATIC_MERGE_NEAR=1", f"-DHALO_DC_STATIC_MERGE_RESERVE_KB={args.static_merge_reserve_kb}",
           f"-DHALO_DC_STATIC_MERGE_BYTES_MOST={args.static_merge_most_kb * 1024}"]
          if args.static_merge_near and args.static_merge else []),
        *(["-DHALO_DC_STATIC_MERGE_PARITY=1"] if args.static_merge_parity else []),
        *(["-DHALO_DC_STATIC_MERGE_AB=1"] if args.static_merge_ab else []),
        *(["-DHALO_DC_STATIC_MERGE_GEOMETRY=1"] if (args.static_merge or args.static_merge_parity or
                                                     args.static_merge_ab or args.static_merge_geometry) and
          not args.static_merge_shared else []),
        *(["-DHALO_DC_STATIC_MERGE_CHECK_GEOMETRY=1"] if args.static_merge_check_geometry else []),
        *(["-DHALO_DC_STATIC_MERGE_FLAT_BAKED=1"] if args.static_merge_flat_baked else []),
        *(["-DHALO_DC_STATIC_MERGE_PARITY=1", "-DHALO_DC_STATIC_MERGE_CHECK=1"] if args.static_merge_check else []),
        *(["-DHALO_DC_FO_ENV_AB=1", "-DHALO_DC_SMALL_OBJECTS_ENV_AB=1"] if args.fo_env_ab else []),
        *(["-DHALO_DC_SMALL_PICKUPS=1"] if args.small_pickups or args.small_pickups_check else []),
        *(["-DHALO_DC_SMALL_PICKUPS_CHECK=1"] if args.small_pickups_check else []),
        *(["-DHALO_DC_PICKUP_SQUARES_16=1"] if args.pickup_squares_16 and not args.no_pickup_squares_16 else []),
        *(["-DHALO_DC_PICKUP_SQUARES_16_CHECK=1"] if args.pickup_squares_16_check else []),
        *(["-DHALO_DC_FO3_AB=1", "-DHALO_DC_SMALL_PICKUPS_AB=1"] if args.fo3_ab else []),
        *(["-DHALO_DC_AIM_ORDER=1"] if args.aim_order else []),
        *(["-DHALO_DC_AIM_ORDER_CHECK=1"] if args.aim_order_check else []),
        *(["-DHALO_DC_AIM_PLAYERS=1"] if args.aim_players else []),
        *(["-DHALO_DC_AIM_PLAYERS_CHECK=1"] if args.aim_players_check else []),
        *(["-DHALO_DC_AIM_ORDER_AB=1"] if args.aim_order_ab else []),
        *(["-DHALO_DC_KING_FENCE_NATIVE=1"] if args.king_fence_native else []),
        *(["-DHALO_DC_KING_FENCE_NATIVE_CHECK=1"] if args.king_fence_native_check else []),
        *(["-DHALO_DC_KING_FENCE_NATIVE_AB=1"] if args.king_fence_native_ab else []),
        *([f"-DHALO_DC_KING_FENCE_NATIVE_PARITY={args.king_fence_native_parity}"] if args.king_fence_native_parity else []),
        *(["-DHALO_DC_GLASS_SHORT_CHECK=1"] if args.glass_short_check else []),
        *(["-DHALO_DC_GLASS_SHORT_AB=1"] if args.glass_short_ab else []),
        *(["-DHALO_DC_TRANSPARENT_LEAN=1"] if args.transparent_lean else []),
        *(["-DHALO_DC_TRANSPARENT_LEAN_AB=1"] if args.transparent_lean_ab else []),
        *(["-DHALO_DC_TRANSPARENT_LEAN_AB_LONG=1"] if args.transparent_lean_ab and args.transparent_lean_ab_long else []),
        *(["-DHALO_DC_GLASS_PANE_WHOLE=1"] if args.glass_pane_whole else []),
        *(["-DHALO_DC_GLASS_PANE_WHOLE_AB=1"] if args.glass_pane_whole_ab else []),
        *(["-DHALO_DC_PARTICLE_NATIVE=1"] if args.particle_native else []),
        *(["-DHALO_DC_PARTICLE_NATIVE_CHECK=1"] if args.particle_native_check else []),
        *(["-DHALO_DC_PARTICLE_NATIVE_AB=1"] if args.particle_native_ab else []),
        *(["-DHALO_DC_PX=1"] if args.px_particles else []),
        *(["-DHALO_DC_NATIVE_PREP=1"] if args.native_prep else []),
        *(["-DHALO_DC_EFFECT_TRIM=1"] if args.effect_trim else []),
        *([f"-DHALO_DC_EFFECT_TRIM_CAP={args.effect_trim_cap * 1024}"] if args.effect_trim and args.effect_trim_cap else []),
        *(["-DHALO_DC_NATIVE_PREP_CHECK=1"] if args.native_prep and args.native_prep_check else []),
        *(["-DHALO_DC_PX_CHECK=1"] if args.px_particles_check else []),
        *(["-DHALO_DC_LIGHT_VOLUME_NATIVE=1"] if args.light_volume_native else []),
        *(["-DHALO_DC_LIGHT_VOLUME_NATIVE_CHECK=1"] if args.light_volume_native_check else []),
        *(["-DHALO_DC_LIGHT_VOLUME_NATIVE_AB=1"] if args.light_volume_native_ab else []),
        *(["-DHALO_DC_GLASS_PANES_RAYS=1"] if args.glass_panes_rays else []),
        *(["-DHALO_DC_GLASS_PANES_RAYS_AB=1"] if args.glass_panes_rays_ab else []),
        *(["-DHALO_DC_MODEL_GLASS_SHORT=1"] if args.model_glass_short else []),
        *(["-DHALO_DC_GLASS_CUBE_KEPT=1"] if args.glass_cube_kept else []),
        *(["-DHALO_DC_SMALL_GLASS_PASS=1"] if args.small_glass_pass else []),
        *(["-DHALO_DC_SMALL_GLASS_PRINT=1"] if args.small_glass_print else []),
        *([f"-DHALO_DC_SMALL_GLASS_START={args.small_glass_start}"] if args.small_glass_pass and args.small_glass_start is not None else []),
        *(["-DHALO_DC_MODEL_GLASS_SHORT_AB=1"] if args.model_glass_short_ab else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_SHORT=1"] if args.model_transparent_short else []),
        *(["-DHALO_DC_GLASS_SHORT_COUNT=1"] if args.glass_short_count else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_SHORT_AB=1"] if args.model_transparent_short_ab else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_LAYERS=1"] if args.model_transparent_layers else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_CARRY=1"] if args.model_transparent_carry else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_ROWS=1"] if args.model_transparent_rows else []),
        *(["-DHALO_DC_PLAYER_LOD_2V=1"] if args.player_lod_2v else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_NUMERIC=1"] if args.model_transparent_numeric else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_LIT=1"] if args.model_transparent_lit else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_SLOTS=1"] if args.model_transparent_slots else []),
        *(["-DHALO_DC_MODEL_TRANSPARENT_MORE_AB=1"] if args.model_transparent_more_ab else []),
        *(["-DHALO_DC_LRUV_VERIFY_LEAN=1"] if args.lruv_verify_lean else []),
        *(["-DHALO_DC_LRUV_VERIFY_LEAN_AB=1"] if args.lruv_verify_lean_ab else []),
        *(["-DHALO_DC_MODEL_PARTS_COMPILED=1"] if args.model_parts_compiled or args.model_parts_compiled_ab else []),
        *(["-DHALO_DC_MODEL_PARTS_COMPILED_AB=1"] if args.model_parts_compiled_ab else []),
        *(["-DHALO_DC_FLOOR_KERNELS=1"] if not args.no_floor_kernels or args.floor_kernels_ab else []),
        *(["-DHALO_DC_FLOOR_KERNELS_AB=1"] if args.floor_kernels_ab else []),
        *(["-DHALO_DC_FLOOR_MODELS=1"] if args.floor_models or args.small_gains_2_ab else []),
        *(["-DHALO_DC_FLOOR_CHECK=1"] if args.floor_kernels_check else []),
        *(["-DHALO_DC_TICK_WORK=1"] if not args.no_tick_work and not args.tick_work_ab else []),
        *(["-DHALO_DC_TICK_WORK_AB=1"] if args.tick_work_ab else []),
        *(["-DHALO_DC_OCCLUSION=1"] if args.occlusion else []),
        *(["-DHALO_DC_OCCLUSION_AB=1"] if args.occlusion_ab or args.occlusion_large_ab else []),
        *(["-DHALO_DC_OCCLUSION_LARGE=1"] if args.occlusion_large else []),
        *(["-DHALO_DC_OCCLUSION_LARGE_AB=1"] if args.occlusion_large_ab else []),
        *(["-DHALO_DC_OCCLUSION_LARGE_OBJECTS=1"] if args.occlusion_large_objects else []),
        *(["-DHALO_DC_OCCLUSION_LARGE_OBJECTS_AB=1"] if args.occlusion_large_objects_ab else []),
        *(["-DHALO_DC_OCCLUSION_MERGED_SPHERES=1"] if args.occlusion_merged_spheres else []),
        *(["-DHALO_DC_OCCLUSION_MERGED_SPHERES_AB=1"] if args.occlusion_merged_spheres_ab else []),
        *([f"-DHALO_DC_OCCLUSION_BIG_GRID={args.occlusion_big_grid}"] if args.occlusion_big_grid != 7 else []),
        *(["-DHALO_DC_OCCLUSION_CHECK=1"] if args.occlusion_check else []),
        *(["-DHALO_DC_OCCLUSION_CACHE=1"] if args.occlusion_cache else []),
        *(["-DHALO_DC_OCCLUSION_CACHE_AB=1"] if args.occlusion_cache_ab else []),
        *(["-DHALO_DC_OCCLUSION_STATS=1"] if args.occlusion_stats else []),
        *(["-DHALO_DC_OCCLUSION_BLOCKERS=1"] if args.occlusion_blockers else []),
        *(["-DHALO_DC_OCCLUSION_BLOCKERS_AB=1"] if args.occlusion_blockers_ab or args.occlusion_cache_ab else []),
        *(["-DHALO_DC_OCCLUSION_BLOCKERS_CHECK=1"] if args.occlusion_blockers_check else []),
        *([f"-DHALO_DC_OCCLUSION_RADIUS_SCALE={args.occlusion_radius_scale}f"] if args.occlusion_radius_scale else []),
        *(["-DHALO_DC_GLYPH_DEFER=1"] if args.glyph_defer else []),
        *(["-DHALO_DC_GLYPH_DEFER_CHECK=1"] if args.glyph_defer_check else []),
        *(["-DHALO_DC_HUD_GLYPH_COUNT=1"] if args.hud_glyph_count else []),
        *(["-DHALO_DC_TEXTURE_LOG=1"] if args.texture_log else []),
        *(["-DHALO_DC_NET_TICK_LOG=1"] if args.net_tick_log else []),
        *(["-DHALO_DC_MIP_DROP=1"] if args.mip_drop_3_4 else []),
        *(["-DHALO_DC_MIP_DROP_AB=1"] if args.mip_drop_ab else []),
        *([f"-DHALO_DC_FP_MIP_BIAS={args.fp_mip_bias}"] if args.fp_mip_bias else []),
        *(["-DHALO_DC_SQUARE_MIP_BIAS=1"] if args.square_mip_bias else []),
        *(["-DHALO_DC_DECAL_Z_BIAS=1"] if args.decal_z_bias else []),
        *(["-DHALO_DC_DECAL_BODY_CLEAR=1"] if args.decal_body_clear else []),
        *(["-DHALO_DC_TEXTURE_COUNT=1"] if args.texture_count else []),
        *([f"-DHALO_DC_QR_FREEZE={args.qr_freeze}"] if args.qr_freeze else []),
        *([f"-DHALO_DC_PRELOAD_FIRST_SIGHT={args.preload_first_sight}"] if args.preload_first_sight else []),
        *(["-DHALO_DC_SKY_COUNT=1"] if args.sky_count else []),
        *(["-DHALO_DC_SKY_SKIP=1"] if args.sky_skip or args.sky_skip_maps or args.sky_skip_ab else []),
        *(["-DHALO_DC_SKY_SKIP_ALL=1"] if args.sky_skip else []),
        *(["-DHALO_DC_SKY_SKIP_AB=1"] if args.sky_skip_ab else []),
        *(["-DHALO_DC_SKY_SKIP_MAGENTA=1"] if args.sky_skip_magenta else []),
        *(["-DHALO_DC_HIDDEN_SKY=1"] if args.hidden_sky else []),
        *(["-DHALO_DC_HIDDEN_SKY_AB=1"] if args.hidden_sky_ab else []),
        *(["-DHALO_DC_HIDDEN_SKY_RAYS=1"] if args.hidden_sky_rays else []),
        *(["-DHALO_DC_NATIVE_SKY=1"] if args.native_sky else []),
        *(["-DHALO_DC_NATIVE_SKY_AB=1"] if args.native_sky_ab else []),
        *(["-DHALO_DC_SKY_PANORAMA=1"] if args.sky_panorama else []),
        *(["-DHALO_DC_SKY_PANORAMA_AB=1"] if args.sky_panorama_ab else []),
        *(["-DHALO_DC_SKY_PANORAMA_CLOUDS=1"] if args.sky_panorama_clouds else []),
        *(["-DHALO_DC_SKY_RING_STRIP=1"] if args.sky_ring_strip else []),
        *(["-DHALO_DC_SKY_STRIPS=1"] if args.sky_strips else []),
        *(["-DHALO_DC_SKY_CLOUD_DECK=1"] if args.sky_cloud_deck else []),
        *(["-DHALO_DC_CAMO_REFRACTION=1"] if args.camo_refraction or args.camo_refraction_ab or args.camo_copy_ab
          else []),
        *(["-DHALO_DC_CAMO_RESERVE=1"]
          if not args.no_camo_reserve and (args.camo_refraction or args.camo_refraction_ab or args.camo_copy_ab)
          else []),
        *(["-DHALO_DC_CAMO_COPY_AB=1"] if args.camo_copy_ab else []),
        *([f"-DDC_CAMO_REFRACTION_SIDE={args.camo_side}"] if args.camo_side != 32 else []),
        *(["-DHALO_DC_CAMO_REFRACTION_AB=1"] if args.camo_refraction_ab else []),
        *(["-DHALO_DC_MENU_SUPERSAMPLE=1"] if args.menu_supersample else []),
        *(["-DHALO_DC_MENU_TA_ROOM=1"] if args.menu_ta_room else []),
        *(["-DHALO_DC_CAMO_REFRACTION_FP=1"] if args.camo_refraction_fp else []),
        *([f"-DHALO_DC_CAMO_EDGE_DARK={args.camo_edge_dark}f"]
          if args.camo_edge_dark and (args.camo_refraction or args.camo_refraction_ab or args.camo_copy_ab) else []),
        *(["-DHALO_DC_JIT_DIAG=1"] if args.jit_diag else []),
        *([f"-DHALO_DC_CAMO_DIAG={args.camo_diag}"] if args.camo_diag else []),
        *([f"-DHALO_DC_CAMO_DIAG_SCALE={args.camo_diag_scale}f"] if args.camo_diag_scale != 1.0 else []),
        *(["-DHALO_DC_TEST_CAMO_BIPED_ABSENT=1"] if args.test_camo_biped_absent else []),
        *(["-DHALO_DC_TEST_CAMO_BIPED_VISIBLE=1"] if args.test_camo_biped_visible else []),
        *([f"-DHALO_DC_TEST_CAMO_BIPED={args.test_camo_biped}f"] if args.test_camo_biped else []),
        *([f"-DHALO_DC_TEST_CAMO_POSE={args.test_camo_pose}"] if args.test_camo_pose else []),
        *([f"-DHALO_DC_TEST_VEHICLE_POSE={args.test_vehicle_pose}"] if args.test_vehicle_pose else []),
        *(["-DHALO_DC_SKY_PRELOAD_SKIP=1"] if args.sky_preload_skip else []),
        *([f"-DHALO_DC_ANIMATION_CURSORS={args.animation_cursors}"] if args.animation_cursors else []),
        *([f"-DHALO_DC_ANIMATION_MEMO={args.animation_memo}"] if args.animation_memo else []),
        *(["-DHALO_DC_NATIVE_SKY_CHECK=1"] if args.native_sky_check else []),
        *(["-DHALO_DC_NATIVE_SKY_PARITY=1"] if args.native_sky_parity else []),
        *([f"-DHALO_DC_SKY_ITEMS_CHECK={sky_items or 6}"] if args.sky_items_check else
          [f"-DHALO_DC_SKY_ITEMS_PARITY={args.sky_items_parity}"] if args.sky_items_parity else
          ["-DHALO_DC_SKY_ITEMS_AB=1"] if args.sky_items_ab else
          [f"-DHALO_DC_SKY_ITEMS={sky_items}"] if sky_items else []),
        *(["-DHALO_DC_SKY_STRIP_REJECT_CHECK=1"] if args.sky_strip_reject_check else []),
        *([f"-DHALO_DC_SKY_STRIP_REJECT_PARTS={args.sky_strip_reject_parts}"] if args.sky_strip_reject_parts != 7 else []),
        *([f"-DHALO_DC_SLOW_FRAMES={args.slow_frames}"] if args.slow_frames else []),
        *(["-DHALO_DC_SCENERY_CULL=1"] if args.scenery_cull else []),
        *(["-DHALO_DC_SCENERY_CULL_AB=1"] if args.scenery_cull_ab else []),
        *(["-DHALO_DC_SCENERY_CULL_LIST=1"] if args.scenery_cull_list else []),
        *([f"-DHALO_DC_SCENERY_CULL_PIXELS={args.scenery_cull_pixels}f"] if (args.scenery_cull or args.scenery_cull_ab) and args.scenery_cull_pixels != 60.0 else []),
        *([f"-DHALO_DC_SCENERY_CULL_COVER={args.scenery_cull_cover}f"] if args.scenery_cull_cover != 0.30 else []),
        *(["-DHALO_DC_SCENERY_CULL_PROTECT_FOLIAGE=1"] if args.scenery_cull_protect_foliage else []),
        *(["-DHALO_DC_SCENERY_SKIP_PROBE=1"] if args.scenery_skip_probe else []),
        *(["-DHALO_DC_SCENERY_RECORDS=1"] if args.scenery_records else []),
        *([f"-DHALO_DC_SCENERY_SKIP_PIXELS={args.scenery_skip_pixels}"] if args.scenery_skip_pixels > 0 else []),
        *(["-DHALO_DC_SCENERY_RECORDS_AB=1"] if args.scenery_records_ab else []),
        *(["-DHALO_DC_SCENERY_RECORDS_CHECK=1"] if args.scenery_records_check else []),
        *(["-DHALO_DC_SCENERY_RECORDS_PARITY=1"] if args.scenery_records_parity else []),
        *(["-DHALO_DC_ITEM_RECORDS=1"] if args.item_records else []),
        *(["-DHALO_DC_ITEM_RECORDS_AB=1"] if args.item_records_ab else []),
        *(["-DHALO_DC_ITEM_RECORDS_CHECK=1"] if args.item_records_check else []),
        *(["-DHALO_DC_ITEM_RECORDS_PARITY=1"] if args.item_records_parity else []),
        *([f"-DHALO_DC_OCCLUSION_CACHE_SLOTS={args.occlusion_cache_shape.split('x')[0]}",
           f"-DHALO_DC_OCCLUSION_CACHE_WAYS={args.occlusion_cache_shape.split('x')[1]}"]
          if args.occlusion_cache_shape else []),
        *(["-DHALO_DC_TICK_KERNELS=1"] if args.tick_kernels else []),
        *(["-DHALO_DC_TICK_KERNELS_AB=1"] if args.tick_kernels_ab else []),
        *(["-DHALO_DC_TICK_KERNELS_CHECK=1"] if args.tick_kernels_check else []),
        *(["-DHALO_DC_PARKED_NODES=1"] if args.parked_nodes else []),
        *(["-DHALO_DC_PARKED_NODES_AB=1"] if args.parked_nodes_ab else []),
        *(["-DHALO_DC_PREPARATION_ONCE=1"] if not args.no_preparation_once and not args.preparation_once_ab else []),
        *(["-DHALO_DC_PREPARATION_HULL_TEST=1"] if args.preparation_hull_test else []),
        *(["-DHALO_DC_PREPARATION_ONCE_AB=1"] if args.preparation_once_ab else []),
        *(["-DHALO_DC_VISIBILITY_KERNEL=1"] if not args.no_visibility_kernel and not args.visibility_kernel_ab else []),
        *(["-DHALO_DC_VISIBILITY_KERNEL_AB=1"] if args.visibility_kernel_ab else []),
        *(["-DHALO_DC_VISIBILITY_CHECK=1"] if args.visibility_kernel_check else []),
        *(["-DHALO_DC_TRANSPARENT_KERNEL=1"] if not args.no_transparent_kernel and not args.transparent_kernel_ab else []),
        *(["-DHALO_DC_TRANSPARENT_KERNEL_AB=1"] if args.transparent_kernel_ab else []),
        *(["-DHALO_DC_TRANSPARENT_STAGES=1"] if not args.no_transparent_stages and not args.no_transparent_kernel and
          not args.transparent_kernel_ab and not args.transparent_stages_ab and not args.transparent_draw_ab else []),
        *(["-DHALO_DC_TRANSPARENT_STAGES_AB=1"] if args.transparent_stages_ab else []),
        *(["-DHALO_DC_TIER_B_AB=1"] if args.tier_b_ab else []),
        *(["-DHALO_DC_TRANSPARENT_DRAW=1"] if args.transparent_draw else []),
        *(["-DHALO_DC_TRANSPARENT_DRAW_AB=1"] if args.transparent_draw_ab else []),
        *(["-DHALO_DC_TRANSPARENT_RECORD=1"] if not args.no_transparent_record and not args.transparent_record_ab and
          not args.no_transparent_stages and not args.no_transparent_kernel and not args.transparent_kernel_ab and
          not args.transparent_stages_ab and not args.transparent_draw_ab else []),
        *(["-DHALO_DC_TRANSPARENT_RECORD_AB=1"] if args.transparent_record_ab else []),
        *(["-DHALO_DC_TRANSPARENT_RECORD_CHECK=1"] if args.transparent_record_check else []),
        *(["-DHALO_DC_TRANSPARENT_FUSED=1"] if args.transparent_fused else []),
        *(["-DHALO_DC_TRANSPARENT_FUSED_AB=1"] if args.transparent_fused_ab else []),
        *(["-DHALO_DC_TRANSPARENT_FUSED_CHECK=1"] if args.transparent_fused_check else []),
        *(["-DHALO_DC_TRANSPARENT_FUSED_INTERLEAVED=1"] if args.transparent_fused_interleaved else []),
        *(["-DHALO_DC_TRANSPARENT_FUSED_VIEW=1"] if args.transparent_fused_view else []),
        *(["-DHALO_DC_TRANSPARENT_FUSED_VIEW_AB=1"] if args.transparent_fused_view_ab else []),
        *(["-DHALO_DC_TRANSPARENT_FUSED_INTERLEAVED_AB=1"] if args.transparent_fused_interleaved_ab else []),
        *(["-DHALO_DC_NATIVE_TS=1"] if args.native_transparent_structure else []),
        *(["-DHALO_DC_NATIVE_TS_AB=1"] if args.native_transparent_structure_ab else []),
        *(["-DHALO_DC_NATIVE_TS_CHECK=1"] if args.native_transparent_structure_check else []),
        *(["-DHALO_DC_NATIVE_TS_PARITY=1"] if args.native_transparent_structure_parity else []),
        *(["-DHALO_DC_NATIVE_TS_CULL=1"] if args.native_transparent_structure_cull else []),
        *(["-DHALO_DC_SELF_ILLUMINATION_XBOX=1"] if args.self_illumination_xbox else []),
        *(["-DHALO_DC_SELF_ILLUMINATION_PLASMA=1"] if args.self_illumination_plasma else []),
        *([f"-DHALO_DC_SELF_ILLUMINATION_PLASMA_EVERY={args.self_illumination_plasma_every}"]
          if args.self_illumination_plasma and args.self_illumination_plasma_every != 1 else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN=1"] if args.transparent_hidden else []),
        *(["-DHALO_DC_SELF_ILLUMINATION_AB=1"] if args.self_illumination_ab else []),
        *(["-DHALO_DC_TRANSPARENT_COMPOSITE=1"] if args.transparent_composite else []),
        *(["-DHALO_DC_SHIELD_BAND=1"] if args.shield_band else []),
        *(["-DHALO_DC_WATER_RIPPLE=1"] if args.water_ripple else []),
        *(["-DHALO_DC_PLASMA_PATTERN=1"] if args.plasma_pattern else []),
        *(["-DHALO_DC_FLARE_HALF_RATE=1"] if args.flare_half_rate else []),
        *(["-DHALO_DC_FLH_2V=1"] if args.flare_half_rate_2v and args.flh2v_start is None else []),
        *([f"-DHALO_DC_FLH2V_START={args.flh2v_start}"] if args.flare_half_rate and args.flh2v_start is not None else []),
        *(["-DHALO_DC_PLASMA_PATTERN_PROXY=1"] if args.plasma_pattern and args.plasma_pattern_proxy else []),
        *(["-DHALO_DC_TRANSPARENT_COMPOSITE_AB=1"] if args.transparent_composite_ab else []),
        *(["-DHALO_DC_GLOW_BAKE_AB=1"] if args.glow_bake_ab else []),
        *([f"-DHALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST={args.transparent_hidden_blocker_least}"]
          if args.transparent_hidden_blocker_least > 0 else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST_AB=1"] if args.transparent_hidden_blocker_least_ab else []),
        *(["-DHALO_DC_TRANSPARENT_BATCH=1"] if args.transparent_batch else []),
        *(["-DHALO_DC_TRANSPARENT_BATCH_AB=1"] if args.transparent_batch_ab else []),
        *(["-DHALO_DC_TRANSPARENT_EMPTY=1"] if args.transparent_empty else []),
        *(["-DHALO_DC_TRANSPARENT_EMPTY_AB=1"] if args.transparent_empty_ab else []),
        *(["-DHALO_DC_TRANSPARENT_EMPTY_CHECK=1"] if args.transparent_empty_check else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_COUNT=1"] if args.transparent_hidden_count else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_WALLS=1"] if args.transparent_hidden_walls else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_PORTAL=1"] if args.transparent_hidden_portal else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_AB=1"] if args.transparent_hidden_ab else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_CHECK=1"] if args.transparent_hidden_check else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_NO_GATE=1"] if args.no_transparent_hidden_gate else []),
        *(["-DHALO_DC_TRANSPARENT_HIDDEN_PARITY=1"] if args.transparent_hidden_parity else []),
        *(["-DHALO_DC_TRANSPARENT_VIEW_REJECT=1"] if args.transparent_view_reject else []),
        *(["-DHALO_DC_TRANSPARENT_VIEW_REJECT_AB=1"] if args.transparent_view_reject_ab else []),
        *(["-DHALO_DC_TRANSPARENT_VIEW_REJECT_CHECK=1"] if args.transparent_view_reject_check else []),

        *(["-DHALO_DC_MODEL_REJECT_COUNTS=1"] if args.model_reject_counts else []),
        *(["-DHALO_DC_PHASE_N_AB=1"] if args.phase_n_ab else []),
        *(["-DHALO_DC_PHASE_N_TIERS_AB=1"] if args.phase_n_tiers_ab else []),
        *(["-DHALO_DC_PHASE_N_LADDER_AB=1"] if args.phase_n_ladder_ab else []),
        *(["-DHALO_DC_PHASE_N_FLOOR_AB=1"] if args.phase_n_floor_ab else []),
        *([f"-DHALO_DC_SPLIT_LOD_SCALE={args.split_lod_scale}f", f"-DHALO_DC_SPLIT_LOD_MIN_VIEWS={args.split_lod_min_views}"]
          if args.split_lod_scale else []),
        *(["-DHALO_DC_FLAT_LIGHT_2V=48.0f"] if not args.no_flat_light_48_2v else []),
        # (the 2-view scale: 0.5 with --split-lod-2v-half, else the same scale as the 3-4-view one; both builds run the same
        # instructions, so that a frozen frame's timing is the same in both: image_diff off against on is the models' levels only)
        *([f"-DHALO_DC_SPLIT_LOD_2V_SCALE={0.5 if args.split_lod_2v_half else args.split_lod_scale}f"]
          if args.split_lod_scale and args.split_lod_min_views == 2 else []),
        *(["-DHALO_DC_SPLIT_LOD_SCALE_AB=1"] if args.split_lod_scale_ab else []),
        *(["-DHALO_DC_SPLIT_LOD_SCALE_REPEAT=1"] if args.split_lod_scale_repeat else []),
        *([f"-DHALO_DC_SPLIT_FAR_LIGHTING={args.split_far_lighting}f"] if args.split_far_lighting else []),
        *(["-DHALO_DC_TEST_GLASS_PHASES=1"] if args.test_glass_phases else []),
        *([f"-DHALO_DC_TEST_POWERUPS={float(args.test_powerups)}f"] if args.test_powerups else []),
        *(["-DHALO_DC_TEST_KING_LOOK=1"] if args.test_king_look else []),
        *([f"-DHALO_DC_TEST_SIGHTLINE={sightline_floats}"] if args.test_sightline else []),
        *([f"-DHALO_DC_TEST_FIGHT_AT={','.join(f'{float(n)}f' for n in args.test_fight_at.split(','))}"]
          if args.test_fight_at else []),
        *(["-DHALO_DC_TEST_TOUR=1", shlex.quote(f'-DHALO_DC_TEST_TOUR_FILE="{build_dir / "gen/dc_tour.h"}"')]
          if args.test_tour else []),
        *(["-DHALO_DC_TEST_SIGHTLINE_ALL=1"] if args.test_sightline and args.test_sightline_all else []),
        *(["-DHALO_DC_TEST_WALK=1", f"-DHALO_DC_TEST_WALK_START={args.test_walk_start}"] if args.test_walk else []),
        *([f"-DHALO_DC_TEST_FLAG_LOOK={float(args.test_flag_look)}f"] if args.test_flag_look else []),
        *([f"-DHALO_DC_FLAG_PROBE={args.flag_probe}"] if args.flag_probe else []),
        *(["-DHALO_DC_FLAG_QUICK=1"] if args.flag_quick else []),
        *(["-DHALO_DC_FLAG_QUICK_CHECK=1"] if args.flag_quick_check else []),
        *(["-DHALO_DC_FLAG_HOIST=1"] if args.flag_hoist else []),
        *(["-DHALO_DC_FLAG_NATIVE=1"] if args.flag_native else []),
        *(["-DHALO_DC_FLAG_COARSE=1"] if args.flag_coarse else []),
        *(["-DHALO_DC_FLAG_COARSE_2V=1"] if args.flag_coarse_2v else []),
        *(["-DHALO_DC_FLAG_AB=1", "-DHALO_DC_FLAG_QUICK_AB=1", "-DHALO_DC_FLAG_HOIST_AB=1", "-DHALO_DC_FLAG_NATIVE_AB=1",
           "-DHALO_DC_FLAG_CUTS_AB=1"] if args.flag_ab else []),
        *(["-DHALO_DC_FLAG_HALF_RATE=1"] if args.flag_half_rate else []),
        *([f"-DHALO_DC_FLAG_COARSE_DISTANCE={args.flag_coarse_distance}f"] if args.flag_coarse_distance != 8.0 else []),
        *([f"-DHALO_DC_FLAG_HALF_RATE_DISTANCE={args.flag_half_rate_distance}f"]
          if args.flag_half_rate_distance != 15.0 else []),
        *(["-DHALO_DC_FLAG_NATIVE_CHECK=1"] if args.flag_native_check else []),
        *(["-DHALO_DC_FLAG_HOIST_CHECK=1"] if args.flag_hoist_check else []),
        *(["-DHALO_DC_FLAG_UPDATE_KERNEL=1"] if args.flag_update_kernel else []),
        *(["-DHALO_DC_FLAG_UPDATE_KERNEL_CHECK=1"] if args.flag_update_kernel_check else []),
        *(["-DHALO_DC_FLAG_DRAW_NATIVE=1"] if args.flag_draw_native else []),
        *(["-DHALO_DC_FLAG_DRAW_NATIVE_CHECK=1"] if args.flag_draw_native_check else []),
        *(["-DHALO_DC_FLAG_FL_AB=1", "-DHALO_DC_FLAG_UPDATE_KERNEL_AB=1", "-DHALO_DC_FLAG_DRAW_NATIVE_AB=1"]
          if args.flag_fl_ab else []),
        *(["-DHALO_DC_TEST_CENSUS=1"] if args.test_census else []),
        *[f"-D{name}=1" for name in args.probe_define if re.fullmatch(r"HALO_DC_PROBE_\w+", name)],
        *([f"-DHALO_DC_PROBE_STACK_PHASE={read_data_sets(args.data_sets)[1]:#x}"]
          if args.data_sets and read_data_sets(args.data_sets)[1] is not None else []),
        *([shlex.quote(f'-DHALO_DC_TEST_CENSUS_ONLY="{args.test_census_only}"')] if args.test_census_only else []),
        *([f"-DHALO_DC_TEST_FIGHT={args.test_fight}"] if args.test_fight else []),
        *(["-DHALO_DC_TEST_FIGHT_AT_SPAWN=1"] if args.test_fight_at_spawn else []),
        *([f"-DHALO_DC_TEST_SPAWN_SEED={args.test_spawn_seed}UL"] if args.test_spawn_seed is not None else []),
        *([f"-DHALO_DC_TEST_MAP_LOOP={args.test_map_loop}"] if args.test_map_loop else []),
        *(["-DHALO_DC_TEST_FIGHT_SOLO=1"] if args.test_fight_solo else []),
        *(["-DHALO_DC_TEST_FIGHT_ONE_TICK=1"] if args.test_fight_one_tick else []),
        *(["-DHALO_DC_TEST_FIGHT_TWO_TICKS=1"] if args.test_fight_two_ticks else []),
        *(["-DHALO_DC_TEST_FIGHT_WALKIN=1"] if args.test_fight_walkin else []),
        *([f"-DHALO_DC_TEST_FIGHT_YAW={args.test_fight_yaw}f"] if args.test_fight_yaw else []),
        *(["-DHALO_DC_TEST_FIGHT_RESPAWN=%d" % args.test_fight_respawn] if args.test_fight_respawn is not None else []),
        *(["-DHALO_DC_TEST_FIGHT_RECT=1"] if args.test_fight_rect else []),
        *([shlex.quote(f'-DHALO_DC_BENCH_LOADOUT="{args.bench_loadout}"')] if args.bench_loadout else []),
        *(["-DHALO_DC_TEST_TURN=1"] if args.test_turn else []),
        *([f"-DHALO_DC_TEST_TURN_HOLD={args.test_turn_hold}"] if args.test_turn and args.test_turn_hold else []),
        *([f"-DHALO_DC_SKY_LOOK={args.sky_look}"] if args.sky_look else []),
        *([f"-DHALO_DC_SKY_PARTS_SKIP={args.sky_parts_skip}"] if args.sky_parts_skip else []),
        *(["-DHALO_DC_TEST_WALK=1"] if args.test_walk else []),
        *(["-DHALO_DC_RESTING_SKIP=1"] if args.resting_skip else []),
        *(["-DHALO_DC_RESTING_CHECK=1"] if args.resting_check else []),
        *(["-DHALO_DC_TOUCH_CENSUS=1"] if args.touch_census else []),
        *(["-DHALO_DC_BOUNDS_FIRST=1"] if args.bounds_first or args.bounds_first_check else []),
        *(["-DHALO_DC_BOUNDS_FIRST_CHECK=1"] if args.bounds_first_check else []),
        *(["-DHALO_DC_BOUNDS_FIRST_AB=1"] if args.bounds_first_ab else []),
        *(["-DHALO_DC_STILL_NODES=1"] if args.still_nodes or args.still_nodes_check else []),
        *(["-DHALO_DC_STILL_NODES_CHECK=1"] if args.still_nodes_check else []),
        *(["-DHALO_DC_STILL_NODES_AB=1"] if args.still_nodes_ab else []),
        *(["-DHALO_DC_FLARE_LIGHTS_OFF=1"] if args.flare_lights_off else []),
        *(["-DHALO_DC_FLARE_LIGHTS_OFF_CHECK=1"] if args.flare_lights_off_check else []),
        *(["-DHALO_DC_FLARE_LIGHTS_OFF_AB=1"] if args.ldb_ab >= 1 else []),
        *(["-DHALO_DC_HELD_WEAPON_FLARES=1"] if args.held_weapon_flares else []),
        *(["-DHALO_DC_HELD_WEAPON_FLARES_FP=1"] if args.held_weapon_flares_fp else []),
        *(["-DHALO_DC_HELD_WEAPON_FLARES_MARKERS=1"] if args.held_weapon_flares_markers else []),
        *(["-DHALO_DC_FLARES_LEAN=1"] if args.flares_lean else []),
        *(["-DHALO_DC_HELD_WEAPON_FLARES_AB=1"] if args.held_weapon_flares_ab else []),
        *(["-DHALO_DC_INERT_FIXTURES=1"] if args.inert_fixtures else []),
        *(["-DHALO_DC_INERT_FIXTURES_CHECK=1"] if args.inert_fixtures_check else []),
        *(["-DHALO_DC_INERT_FIXTURES_AB=1"] if args.ldb_ab >= 2 else []),
        *(["-DHALO_DC_NATIVE_FIXTURES=1"] if args.native_fixtures else []),
        *(["-DHALO_DC_FIXTURE_DOUBLES=1"] if args.fixture_doubles else []),
        *(["-DHALO_DC_LIGHT_FIXTURES_NATIVE=1"] if args.light_fixtures_housing else []),
        *(["-DHALO_DC_LN_CHECK=1"] if args.light_fixtures_native_check else []),
        *(["-DHALO_DC_LN_NO_CONE=1"] if args.light_fixtures_housing and not args.light_fixtures_native else []),
        *([f"-DHALO_DC_LN_AB=1", f"-DHALO_DC_LN_AB_BITS={args.ln_ab}u"] if args.ln_ab else []),
        *(["-DHALO_DC_LN_AB_NULLS=1"] if args.ln_ab_nulls else []),
        *(["-DHALO_DC_NATIVE_FIXTURES_AB=1"] if args.ldb_ab >= 3 else []),
        *([f"-DHALO_DC_LDB_AB={args.ldb_ab}"] if args.ldb_ab else []),
        *(["-DHALO_DC_STILL_FIXTURES=1"] if args.still_fixtures else []),
        *(["-DHALO_DC_STILL_FIXTURES_CHECK=1"] if args.still_fixtures_check else []),
        *(["-DHALO_DC_STILL_FIXTURES_AB=1"] if args.still_fixtures_ab else []),
        *(["-DHALO_DC_TOUCH_PEEK=1"] if args.touch_peek or args.touch_marks or args.touch_check or args.touch_marks_ab
          else []),
        *(["-DHALO_DC_TOUCH_MARKS=1"] if args.touch_marks or args.touch_check or args.touch_marks_ab else []),
        *(["-DHALO_DC_TOUCH_CHECK=1"] if args.touch_check else []),
        *(["-DHALO_DC_TOUCH_BACKOFF=1"] if args.touch_backoff else []),
        *(["-DHALO_DC_COLLISION_DESCENT=1"] if args.collision_descent or args.collision_descent_check else []),
        *(["-DHALO_DC_EQUIPMENT_UNTESTED=1"] if args.equipment_untested else []),
        *(["-DHALO_DC_R2_D273=1"] if args.equipment_untested_2v else []),
        *(["-DHALO_DC_R2_D274=1"] if args.impact_decals_cut_2v else []),
        *(["-DHALO_DC_DECAL_NEUTRAL=1"] if args.decal_neutral and not args.no_decal_neutral else []),
        *(["-DHALO_DC_IMPACT_DECALS_CUT=1"] if args.impact_decals_cut and not args.no_impact_decals_cut else []),
        *(["-DHALO_DC_DECAL_SEED_KEEP=1"] if args.decal_seed_keep or (args.impact_decals_cut and not args.no_impact_decals_cut) else []),
        *(["-DHALO_DC_STATIC_LIGHT_KEEP=1"] if args.static_light_keep or args.static_light_keep_check else []),
        *(["-DHALO_DC_STATIC_LIGHT_KEEP_CHECK=1"] if args.static_light_keep_check else []),
        *(["-DHALO_DC_FADE_INLINE=1"] if args.fade_inline or args.fade_inline_check else []),
        *(["-DHALO_DC_FADE_INLINE_CHECK=1"] if args.fade_inline_check else []),
        *(["-DHALO_DC_FEATURE_REJECT=1"] if args.feature_reject or args.feature_reject_check else []),
        *(["-DHALO_DC_FEATURE_REJECT_CHECK=1"] if args.feature_reject_check else []),
        *(["-DHALO_DC_FOG_LEAN=1"] if args.fog_lean else []),
        *(["-DHALO_DC_FOV_TAN_MEMO=1"] if args.fov_tan_memo else []),
        *(["-DHALO_DC_SKY_LEAN=1"] if args.sky_lean and not args.no_sky_lean else []),
        *(["-DHALO_DC_OCCLUSION_EV=1"] if args.occlusion_ev else []),
        *(["-DHALO_DC_LIGHT_LISTS_DIRECT=1"] if args.light_lists_direct else []),
        *(["-DHALO_DC_COLLISION_DESCENT_CHECK=1"] if args.collision_descent_check else []),
        *(["-DHALO_DC_ANIM_MEMO_96=1"] if (args.anim_memo_96 or args.anim_memo_96_check) and not args.no_anim_memo_96 else []),
        *(["-DHALO_DC_PROBE_N146_AD_CHECK=1"] if args.anim_memo_96_check and not args.no_anim_memo_96 else []),
        *(["-DHALO_DC_READS_UNMARKED=1"] if args.reads_unmarked and not args.no_reads_unmarked else []),
        *(["-DHALO_DC_TA_DMA_CYCLE_STEAL=1"] if args.ta_dma_cycle_steal else []),
        *(["-DHALO_DC_TOUCH_MARKS_AB=1"] if args.touch_marks_ab else []),
        *(["-DHALO_DC_VMU_PROFILER=1"] if args.vmu_profiler or args.vmu_profiler_ab else []),
        *(["-DHALO_DC_VMU_PROFILER_FPS_ONLY=1"] if args.vmu_profiler_fps else []),
        *(["-DHALO_DC_VMU_FPS_ONLY=1"] if args.vmu_fps_only else []),
        *(["-DHALO_DC_VMU_PROFILER_AB=1"] if args.vmu_profiler_ab else []),
        *(["-DHALO_DC_VMU_SCORES=1"] if args.vmu_scores or args.vmu_scores_ab else []),
        *(["-DHALO_DC_VMU_SCORES_AB=1"] if args.vmu_scores_ab else []),
        *(["-DHALO_DC_VMU_SCREEN_LOG=1"] if args.vmu_screen_log else []),
        *(["-DHALO_DC_RESTING_FIXTURES=1"] if args.resting_fixtures else []),
        *(["-DHALO_DC_DARK_LIGHTS=1"] if args.dark_lights_skip else []),
        *(["-DHALO_DC_UNIT_ILLUMINATION_SKIP=1"] if args.unit_illumination_skip else []),
        *(["-DHALO_DC_UNIT_VECTORS_CACHE=1"] if args.unit_vectors_cache else []),
        *(["-DHALO_DC_RESTING_AB=1"] if args.resting_ab else []),
        *([f"-DHALO_DC_PROBE_SKIP_RESTING_ITEMS={(0x1c if args.probe_skip_resting_items else 0) | (0x2 if args.probe_skip_resting_vehicles else 0) | (0x840 if args.probe_skip_scenery else 0)}"]
          if args.probe_skip_resting_items or args.probe_skip_resting_vehicles or args.probe_skip_scenery else []),
        *([f"-DHALO_DC_FIGHT_SKIP={args.fight_skip}"] if args.fight_skip else []),
        *([f"-DHALO_DC_FIGHT_FREEZE={args.fight_freeze}"] if args.fight_freeze else []),
        *([f"-DHALO_DC_TEST_WEAPON=\\\"{args.test_weapon}\\\""] if args.test_weapon else []),
        *([f"-DHALO_DC_TEST_WEAPON_EVERY=\\\"{args.test_weapon_every}\\\""] if args.test_weapon_every else []),
        *([f"-DHALO_DC_GALLERY=\\\"{args.test_gallery}\\\""] if args.test_gallery else []),
        *(["-DHALO_DC_TEST_FLASH=1"] if args.test_flash else []),
        *([f"-DHALO_DC_TEST_VEHICLE={('warthog', 'ghost', 'scorpion').index(args.test_vehicle) + 1}"]
          if args.test_vehicle else []),
        *(["-DHALO_DC_TEST_VEHICLE_STILL=1"] if args.test_vehicle and args.test_vehicle_still else []),
        *([f"-DHALO_DC_TEST_BOTS={args.test_bots}"] if args.test_bots else []),
        *(["-DHALO_DC_PLAYTEST=1"] if args.playtest else []),
        *(["-DHALO_DC_FRAME_CAP_BLANKS=4"] if args.frame_cap_66 else []),
        *(["-DHALO_DC_FRAME_CAP_BLANKS=3"] if args.frame_cap_50 else []),
        *([f"-DHALO_DC_CORNER_MARK={args.corner_mark or (66 if args.frame_cap_66 else 50)}"]
          if args.corner_mark or args.frame_cap_66 or args.frame_cap_50 else []),
        *(["-DHALO_DC_INTERPOLATION=1"] if args.interpolation or args.tick_15hz_proxy or args.interpolation_ab
          else []),
        *(["-DHALO_DC_INTERPOLATION_AB=1"] if args.interpolation_ab else []),
        *(["-DHALO_DC_TICK_15HZ_PROXY=1"] if args.tick_15hz_proxy else []),
        *([f"-DHALO_DC_PLAYTEST_GAMETYPE={PLAYTEST_GAMETYPES.index(args.playtest_gametype)}"]
          if args.playtest and args.playtest_gametype != "slayer" else []),
        *([f"-DHALO_DC_ROUTE={ROUTES.index(args.route) + 1}"] if args.route else []),
        *([f"-DHALO_DC_TRACE_FRAME={args.trace_frame}"] if args.trace_frame else []),
        *([f"-DHALO_DC_PROBE_{axis}={value}" for axis, value in zip("XYF", args.probe_pixel.split(","))]
          if args.probe_pixel else []),
    ]
    # (--small-copies: GCC's loop-pattern pass makes a small copy or clear
    # loop a call to newlib's memcpy or memset: matrix4x3_multiply's 12-float
    # copy, 535 calls a frame at CTF 4p. Kept as loops; the same bytes)
    copy_flags = ["-fno-tree-loop-distribute-patterns"] if args.small_copies else []
    game_cflags = " ".join([
        *map(shlex.quote, ABI_FLAGS), *map(shlex.quote, GAME_FLAGS), *copy_flags,
        f"-include {rq(prefix_header)}", f"-include {rq(semantics_header)}",
        f"-I{rq(DC_DIR / 'include')}",
        f"-I{rq(opence / 'port/linux/include')}",
        f"-iquote {rq(opence / config['game_sources'])}",
        *(f"-D{define}" for define in game.get("defines", [])), *tag_cache_define, *debug_defines,
        *(f"-I{rq(opence / directory)}" for directory in game.get("include_dirs", [])),
        f"-idirafter {rq(opence / 'port/include/xdk')}",
    ])
    platform_cflags = " ".join([
        kos["KOS_CFLAGS"], "-mdalign", "-DHALO_DREAMCAST=1", "-std=gnu11", *tag_cache_define, *copy_flags,
        *debug_defines,
        f"-I{rq(DC_DIR / 'include')}", f"-I{rq(build_dir)}",
        f"-I{rq(opence / 'port/linux/src')}",
    ])
    # OpenCE's platform units: the game's ABI, KOS's headers (pthreads), and
    # the XDK stand-ins, as tools/linux_build.py PLATFORM_FLAGS builds them
    opence_platform_cflags = " ".join([
        *map(shlex.quote, ABI_FLAGS), kos["KOS_INC_PATHS"],
        "-std=gnu11", "-D_GNU_SOURCE", "-DHALO_LINUX_PLATFORM_LAYER", "-w", *tag_cache_define, *copy_flags,
        *(["-DHALO_DC_NO_VBLANK_CALLBACK=1"] if args.no_vblank_callback else []),
        *debug_defines,
        # newlib declares sched_yield (KOS's) and clock_nanosleep (dc_platform.c)
        # only for these
        "-D_POSIX_PRIORITY_SCHEDULING", "-D_POSIX_CLOCK_SELECTION",
        f"-I{rq(opence / 'port/third_party/zlib')}",
        "-U__WINT_TYPE__", shlex.quote("-D__WINT_TYPE__=short unsigned int"), "-D__wint_t_defined=1",
        f"-include {rq(prefix_header)}",
        f"-I{rq(DC_DIR / 'include')}",
        f"-I{rq(opence / 'port/linux/include')}",
        f"-I{rq(opence / 'port/linux/src')}",
        f"-I{rq(opence / 'source')}", f"-I{rq(opence / 'source/cseries')}",
        f"-idirafter {rq(opence / 'port/include/xdk')}",
        f"-idirafter {rq(SDL3_INCLUDE)}",
    ])
    musl_dir = opence / "port/third_party/musl-math"
    musl_cflags = " ".join([
        *map(shlex.quote, ABI_FLAGS), "-std=gnu11", "-w",
        f"-I{rq(musl_dir / 'include')}", f"-include {rq(musl_dir / 'include/libm.h')}",
    ])

    build_dir.mkdir(parents=True, exist_ok=True)
    if args.link_order and args.hot_functions:
        parser.error("--link-order and --hot-functions both order the code first: use one")
    hot_file = args.hot_functions or ((ROOT / args.link_order_file if args.link_order_file else ROOT / "dreamcast/link_order.txt") if args.link_order else None)
    hot_functions = ([line.split("#")[0].strip() for line in hot_file.read_text().splitlines()
                      if line.split("#")[0].strip()] if hot_file else None)
    linker_script = write_linker_script(kos, build_dir, hot_functions, args.data_align,
                                        pgo_layout=bool(args.pgo_layout), gcov_info=args.profile_generate,
                                        net_section=args.one_program,
                                        net_section_size=NET_SECTION_SIZE_DIET if args.net_diet else NET_SECTION_SIZE,
                                        clb_probe="HALO_DC_PROBE_CLB" in args.probe_define,
                                        data_sets=read_data_sets(args.data_sets)[0] if args.data_sets else None)
    kos_ldflags = kos["KOS_LDFLAGS"].replace(
        f"-T{kos['KOS_BASE']}/utils/ldscripts/shlelf.xc", f"-T{q(linker_script)}")
    if kos_ldflags == kos["KOS_LDFLAGS"]:
        sys.exit("KOS_LDFLAGS names no shlelf.xc to replace")
    # build.py's options (the configure step's, less its paths): in the
    # build's options file, which a hardware disc carries (make_disc.sh)
    options = ((" --watchdog" if args.watchdog else "") +
                (" --validate-pvr" if args.validate_pvr else "") +
                (" --pvr-wait-whole" if args.pvr_wait_whole else "") +
                (" --perf-overlay" if args.perf_overlay else "") +
                (" --perf-overlay-no-qr" if args.perf_overlay_no_qr else "") +
                (" --uncapped" if args.uncapped else "") +
                (" --fps-overlay" if args.fps_overlay else "") +
                (" --screen-log" if args.screen_log else "") +
                (" --dcload-console" if args.dcload_console else "") +
                (" --perf-headless" if args.perf_headless else "") +
                (f" --dcload-stamp {args.dcload_stamp}" if args.dcload_stamp else "") +
                (f" --dcload-hang-seconds {args.dcload_hang_seconds} --dcload-boot-seconds {args.dcload_boot_seconds}"
                 f" --dcload-run-cap {args.dcload_run_cap}" +
                 (f" --dcload-host-seconds {args.dcload_host_seconds}" if args.dcload_host_seconds != 15 else "")
                 if args.dcload_console else "") +
                (f" --dcload-frames {args.dcload_frames}" if args.dcload_frames else "") +
                (f" --vram-squeeze {args.vram_squeeze}" if args.vram_squeeze else "") +
                (" --dcload-no-tick-check" if args.dcload_no_tick_check else "") +
                (" --dcload-quiet" if args.dcload_quiet else "") +
                (" --dcload-pc-maps" if args.dcload_pc_maps else "") +
                (" --vmu-read-test" if args.vmu_read_test else "") +
                (f" --vmu-safety-test {args.vmu_safety_test}" if args.vmu_safety_test else "") +
                (" --vmu-save-test" if args.vmu_save_test else "") +
                (" --vmufs-unfixed" if args.vmufs_unfixed else "") +
                (f" --dcload-hw-watchdog {args.dcload_hw_watchdog}" if args.dcload_hw_watchdog else "") +
                (" --dcload-hang-test" if args.dcload_hang_test else "") +
                (" --phase-timers" if args.phase_timers else "") +
                (" --hud-census" if args.hud_census else "") +
                (" --item-census" if args.item_census else "") +
                (" --memset-census" if args.memset_census else "") +
                (" --fp-near-count" if args.fp_near_count else "") +
                (" --tick-census" if args.tick_census else "") +
                (" --campaign-census" if args.campaign_census else "") +
                (" --no-native-hud" if args.no_native_hud else "") +
                (" --hud-panels" if args.hud_panels else "") +
                (" --hud-panels-check" if args.hud_panels_check else "") +
                (" --hud-batch" if args.hud_batch else "") +
                (" --hud-ab" if args.hud_ab else "") +
                (" --king-batch" if args.king_batch else "") +
                (" --king-ab" if args.king_ab else "") +
                (" --no-geom-v2" if args.no_geom_v2 else "") +
                (" --geom-v2-ab" if args.geom_v2_ab else "") +
                (" --geom-v2-check" if args.geom_v2_check else "") +
                (f" --ab-start {args.ab_start}" if args.ab and args.ab_start else "") +
                (f" --ab-interleave {args.ab_interleave}" if args.ab and args.ab_interleave else "") +
                (" --decals-shared-life" if args.decals_shared_life else "") +
                (" --decals-shared-life-ab" if args.decals_shared_life_ab else "") +
                (f" --despawn-bodies {args.despawn_bodies}" if args.despawn_bodies else "") +
                (f" --despawn-fade {args.despawn_fade}" if args.despawn_bodies and args.despawn_fade != 1.0 else "") +
                (f" --despawn-grenades {args.despawn_grenades}" if args.despawn_grenades else "") +
                (f" --despawn-weapons {args.despawn_weapons}" if args.despawn_weapons else "") +
                (f" --despawn-grenade-cap {args.despawn_grenade_cap}" if args.despawn_grenade_cap else "") +
                (f" --despawn-weapon-cap {args.despawn_weapon_cap}" if args.despawn_weapon_cap else "") +
                (" --despawn-full-grenades" if args.despawn_full_grenades else "") +
                (" --despawn-spawn-weapons" if args.despawn_spawn_weapons else "") +
                (" --despawn-one-per-type" if args.despawn_one_per_type else "") +
                (f" --despawn-grenades-near {args.despawn_grenades_near}" if args.despawn_grenades_near else "") +
                (" --despawn-census" if args.despawn_census else "") +
                (f" --decals-life-scale {args.decals_life_scale}" if args.decals_life_scale is not None else "") +
                (" --decals-life-scale-ab" if args.decals_life_scale_ab else "") +
                (" --decals-life-scale-ab-null" if args.decals_life_scale_ab_null else "") +
                (" --native-decals" if args.native_decals else "") +
                (" --native-decals-check" if args.native_decals_check else "") +
                (" --native-decals-ab" if args.native_decals_ab else "") +
                (" --decals-native" if args.decals_native else "") +
                (" --no-decals-native" if args.no_decals_native else "") +
                (" --decals-native-check" if args.decals_native_check else "") +
                (" --decals-native-ab" if args.decals_native_ab else "") +
                (" --decals-native-clip" if args.decals_native_clip else "") +
                (" --no-decals-native-clip" if args.no_decals_native_clip else "") +
                (" --decals-native-clip-ab" if args.decals_native_clip_ab else "") +
                (" --model-lights-ref" if args.model_lights_ref else "") +
                (" --model-lights-ref-check" if args.model_lights_ref_check else "") +
                (" --corpse-ray-keep" if args.corpse_ray_keep else "") +
                (" --no-corpse-ray-keep" if args.no_corpse_ray_keep else "") +
                (" --corpse-ray-keep-check" if args.corpse_ray_keep_check else "") +
                (" --corpse-ray-keep-ab" if args.corpse_ray_keep_ab else "") +
                (" --memset-movca-check" if args.memset_movca_check else "") +
                (" --model-lights-ref-ab" if args.model_lights_ref_ab else "") +
                (" --memset-movca" if args.memset_movca else "") +
                (" --memset-movca-ab" if args.memset_movca_ab else "") +
                (" --bench-clock" if args.bench_clock else "") +
                (" --copies-shz-small" if args.copies_shz_small else "") +
                (" --pvr-state-words" if args.pvr_state_words else "") +
                (" --sw4-ab" if args.sw4_ab else "") +
                (" --native-flares" if args.native_flares else "") +
                (" --native-flares-check" if args.native_flares_check else "") +
                (" --flare-occlusion" if args.flare_occlusion else "") +
                (" --native-flares-ab" if args.native_flares_ab else "") +
                (f" --split-cone-cut --split-cone-metres {args.split_cone_metres}" if args.split_cone_cut else "") +
                (" --split-flares-off" if args.split_flares_off else "") +
                (" --split-effects-ab" if args.split_effects_ab else "") +
                (" --cuts-ab" if args.cuts_ab else "") +
                "".join(f" --no-{name}" for name, on in (("split-cone-cut", args.split_cone_cut),
                        ("split-flares-off", args.split_flares_off), ("split-glow-walls", args.split_glow_walls),
                        ("split-detail-off", args.split_detail_off), ("split-fp", args.split_fp))
                        if not on and not _cuts_ab) +
                (" --decals-lazy" if args.decals_lazy else "") +
                (" --hud-sweep-table" if args.hud_sweep_table else "") +
                (" --hud-head-memo" if args.hud_head_memo else "") +
                (" --debug-text" if args.debug_text else "") +
                (" --no-asserts-out" if args.no_asserts_out else "") +
                (" --highwater" if args.highwater else "") +
                (" --collision-log-off" if args.collision_log_off else "") +
                (" --antenna-math" if args.antenna_math else "") +
                (" --clear-quad" if args.clear_quad else "") +
                (" --fade-ftrv" if args.fade_ftrv else "") +
                (" --small-wins-3-ab" if args.small_wins_3_ab else "") +
                (" --teleporter-index" if args.teleporter_index else "") +
                (" --teleporter-index-check" if args.teleporter_index_check else "") +
                (" --small-wins-4-ab" if args.small_wins_4_ab else "") +
                (" --drop-casings" if args.drop_casings else "") +
                (" --drop-casings-2v" if args.drop_casings_2v else "") +
                (" --lights-skip" if args.lights_skip else "") +
                (" --sprite-cull" if args.sprite_cull else "") +
                (" --sprite-cull-ab" if args.sprite_cull_ab else "") +
                (" --lights-skip-check" if args.lights_skip_check else "") +
                (" --no-ta-send-lines" if not args.ta_send_lines else "") +
                (" --ta-send-no-wback" if args.ta_send_no_wback else "") +
                (" --no-surface-decode-lazy" if args.no_surface_decode_lazy else "") +
                (" --no-ta-send-no-wback" if args.no_ta_send_no_wback else "") +
                (" --no-memset-movca" if args.no_memset_movca else "") +
                (" --no-fade-inline" if args.no_fade_inline else "") +
                (" --no-feature-reject" if args.no_feature_reject else "") +
                (" --no-fog-lean" if args.no_fog_lean else "") +
                (" --no-fov-tan-memo" if args.no_fov_tan_memo else "") +
                (" --no-light-lists-direct" if args.no_light_lists_direct else "") +
                (" --surface-decode-lazy" if args.surface_decode_lazy else "") +
                (" --surface-decode-lazy-check" if args.surface_decode_lazy_check else "") +
                (" --ta-send-no-wback-check" if args.ta_send_no_wback_check else "") +
                (" --pacing-hold" if args.pacing_hold else "") +
                (" --no-lists-buffered" if not args.lists_buffered else "") +
                (" --no-impact-smoke-half" if not args.impact_smoke_half else "") +
                (" --particle-thin" if args.particle_thin and not args.no_particle_thin else "") +
                (" --body-least-lod" if args.body_least_lod and not args.no_body_least_lod else "") +
                (" --glass-flat" if args.glass_flat and not args.no_glass_flat else "") +
                (" --glass-off" if args.glass_off else "") +
                (" --glass-flat-print" if args.glass_flat_print else "") +
                (" --glass-flat-2v" if args.glass_flat_2v else "") +
                (" --glass-cut-maps" if args.glass_cut_maps else "") +
                (" --gt-gallery" if args.gt_gallery else "") +
                (" --own-body-least" if args.own_body_least and not args.no_own_body_least else "") +
                (" --particle-quarter" if args.particle_quarter and not args.no_particle_quarter else "") +
                (" --gt-ab" if args.gt_ab and not args.gt_ab_nulls else "") +
                (" --flip-buffer" if args.flip_buffer else "") +
                (" --no-flip-buffer" if args.no_flip_buffer else "") +
                (" --composite-due" if args.composite_due else "") +
                (" --no-composite-due" if args.no_composite_due else "") +
                (" --fb-ab" if args.fb_ab and not args.fb_ab_nulls else "") +
                (" --fixtures-touch" if args.fixtures_touch else "") +
                (" --fixtures-touch-check" if args.fixtures_touch_check else "") +
                (" --item-spawn-once" if args.item_spawn_once else "") +
                (" --no-fixtures-touch" if args.no_fixtures_touch else "") +
                (" --no-item-spawn-once" if args.no_item_spawn_once else "") +
                (" --item-spawn-once-check" if args.item_spawn_once_check else "") +
                (" --ftis-ab" if args.ftis_ab and not args.ftis_ab_nulls else "") +
                (" --ftis-ab-nulls" if args.ftis_ab_nulls else "") +
                (" --object-setup-kept" if args.object_setup_kept and not args.object_setup_kept_check else "") +
                (" --no-object-setup-kept" if args.no_object_setup_kept else "") +
                (" --object-setup-kept-check" if args.object_setup_kept_check else "") +
                (" --item-runs" if args.item_runs and not args.item_runs_check else "") +
                (" --no-item-runs" if args.no_item_runs else "") +
                (" --item-runs-check" if args.item_runs_check else "") +
                (" --lit-colours-kept" if args.lit_colours_kept and not args.lit_colours_kept_check else "") +
                (" --no-lit-colours-kept" if args.no_lit_colours_kept else "") +
                (" --lit-colours-kept-check" if args.lit_colours_kept_check else "") +
                (" --node-matrices-kept" if args.node_matrices_kept and not args.node_matrices_kept_check else "") +
                (" --no-node-matrices-kept" if args.no_node_matrices_kept else "") +
                (" --node-matrices-kept-check" if args.node_matrices_kept_check else "") +
                (f" --ks-ab {args.ks_ab}" if args.ks_ab else "") +
                (" --ks-ab-nulls" if args.ks_ab_nulls else "") +
                (" --fp-one-shade" if args.fp_one_shade and not args.fp_one_shade_check else "") +
                (" --fp-one-shade-check" if args.fp_one_shade_check else "") +
                (" --native-multiply-unrolled" if args.native_multiply_unrolled and not args.native_multiply_unrolled_check else "") +
                (" --native-multiply-unrolled-check" if args.native_multiply_unrolled_check else "") +
                (" --render-multiply-ftrv" if args.render_multiply_ftrv and not args.render_multiply_ftrv_check else "") +
                (" --render-multiply-ftrv-check" if args.render_multiply_ftrv_check else "") +
                (f" --rx-ab {args.rx_ab}" if args.rx_ab else "") +
                (" --rx-ab-nulls" if args.rx_ab_nulls else "") +
                (" --model-group-lean" if args.model_group_lean and not args.model_group_lean_check else "") +
                (" --no-model-group-lean" if args.no_model_group_lean else "") +
                (" --model-group-lean-check" if args.model_group_lean_check else "") +
                (" --long-way-short" if args.long_way_short else "") +
                (" --no-long-way-short" if args.no_long_way_short else "") +
                (" --model-glass-replay" if args.model_glass_replay else "") +
                (f" --tpx-ab {args.tpx_ab}" if args.tpx_ab else "") +
                (" --tpx-ab-nulls" if args.tpx_ab_nulls else "") +
                (" --pose-native" if args.pose_native and not args.pose_native_check else "") +
                (" --pose-native-check" if args.pose_native_check else "") +
                (" --no-pose-native" if args.no_pose_native else "") +
                (" --pn-ab" if args.pn_ab and not args.pn_ab_nulls else "") +
                (f" --pn-ab-bits {args.pn_ab_bits}" if args.pn_ab and args.pn_ab_bits != 1 else "") +
                (" --lights-frame-once" if args.lights_frame_once and not args.lights_frame_once_check else "") +
                (" --lights-frame-once-check" if args.lights_frame_once_check else "") +
                (" --no-lights-frame-once" if args.no_lights_frame_once else "") +
                (" --pn-ab-nulls" if args.pn_ab_nulls else "") +
                (" --hud-text-quads-strip" if args.hud_text_quads_strip else "") +
                (" --psr" if args.psr and not args.psr_check else "") +
                (" --psr-check" if args.psr_check else "") +
                (" --no-psr" if args.no_psr else "") +
                (" --no-hud-text-quads-strip" if args.no_hud_text_quads_strip else "") +
                (" --sw7-ab" if args.sw7_ab and not args.sw7_ab_nulls else "") +
                (f" --sw7-ab-bits {args.sw7_ab_bits}" if args.sw7_ab and args.sw7_ab_bits != 1 else "") +
                (" --sw7-ab-nulls" if args.sw7_ab_nulls else "") +
                (" --occlusion-early-cache" if args.occlusion_early_cache and not args.occlusion_early_cache_check else "") +
                (" --occlusion-early-cache-check" if args.occlusion_early_cache_check else "") +
                (" --no-occlusion-early-cache" if args.no_occlusion_early_cache else "") +
                (" --ec-ab" if args.ec_ab and not args.ec_ab_nulls else "") +
                (f" --ec-ab-bits {args.ec_ab_bits}" if args.ec_ab and args.ec_ab_bits != 1 else "") +
                (" --occlusion-early-children" if args.occlusion_early_children else "") +
                (" --no-occlusion-early-children" if args.no_occlusion_early_children else "") +
                (" --ec-ab-nulls" if args.ec_ab_nulls else "") +
                (" --fb-ab-nulls" if args.fb_ab_nulls else "") +
                (" --flare-native" if args.flare_native and not args.no_flare_native else "") +
                (" --no-flare-native" if args.no_flare_native else "") +
                (" --fn-ab" if args.fn_ab and not args.fn_ab_nulls else "") +
                (" --fn-ab-nulls" if args.fn_ab_nulls else "") +
                (" --gt-ab-nulls" if args.gt_ab_nulls else "") +
                (" --dead-view-freeze" if args.dead_view_freeze else "") +
                (" --dead-view-lean" if args.dead_view_lean else "") +
                (" --dead-view-black" if args.dead_view_black else "") +
                (f" --dead-view-black-ticks {args.dead_view_black_ticks}" if args.dead_view_black_ticks != 30 else "") +
                (" --dvb-ab" if args.dvb_ab and not args.dvb_ab_nulls else "") +
                (" --dvb-ab-nulls" if args.dvb_ab_nulls else "") +
                (" --dv-ab" if args.dv_ab and not args.dv_ab_nulls else "") +
                (" --dv-ab-nulls" if args.dv_ab_nulls else "") +
                (" --model-lights-out" if args.model_lights_out and not args.no_model_lights_out else "") +
                (" --small-wins-5-ab" if args.small_wins_5_ab else "") +
                (f" --spin-us {args.spin_us}" if args.spin_us else "") +
                (" --glyph-cache" if args.glyph_cache else "") +
                (" --crosshair-stagger" if args.crosshair_stagger else "") +
                (" --nav-stagger" if args.nav_stagger else "") +
                (" --glyph-cache-check" if args.glyph_cache_check else "") +
                (" --small-wins-6-ab" if args.small_wins_6_ab else "") +
                (" --small-wins-7-ab" if args.small_wins_7_ab else "") +
                (" --small-wins-8-ab" if args.small_wins_8_ab else "") +
                (" --small-wins-n131-ab" if args.small_wins_n131_ab else "") +
                (" --sound-items-ab" if args.sound_items_ab else "") +
                (" --sound-ceiling-ab" if args.sound_ceiling_ab else "") +
                (" --pair-emit" if args.pair_emit else "") +
                (" --pair-emit-check" if args.pair_emit_check else "") +
                (" --pair-emit-ab" if args.pair_emit_ab else "") +
                (" --specular-skip" if args.specular_skip else "") +
                (" --specular-skip-check" if args.specular_skip_check else "") +
                (" --specular-skip-ab" if args.specular_skip_ab else "") +
                (" --groups-pipelined" if args.groups_pipelined else "") +
                (" --n76-ab" if args.n76_ab else "") +
                (" --small-copies" if args.small_copies else "") +
                (" --relative-once" if args.relative_once else "") +
                (" --matrix-unrolled" if args.matrix_unrolled else "") +
                (" --matrix-unrolled-check" if args.matrix_unrolled_check else "") +
                (" --matrix-unrolled-ab" if args.matrix_unrolled_ab else "") +
                (" --frustum-camera-once" if args.frustum_camera_once else "") +
                (" --frustum-camera-once-check" if args.frustum_camera_once_check else "") +
                (" --objects-walked-once" if args.objects_walked_once else "") +
                (" --objects-walked-once-check" if args.objects_walked_once_check else "") +
                (" --small-wins-20-ab" if args.small_wins_20_ab else "") +
                (" --transparent-empty-fast" if args.transparent_empty_fast else "") +
                (" --transparent-empty-fast-check" if args.transparent_empty_fast_check else "") +
                (" --occlusion-eight" if args.occlusion_eight else "") +
                (" --popcount-inline" if args.popcount_inline else "") +
                (" --collision-descent" if args.collision_descent else "") +
                (" --no-collision-descent" if args.no_collision_descent else "") +
                (" --equipment-untested" if args.equipment_untested else "") +
                (" --no-equipment-untested" if args.no_equipment_untested else "") +
                (" --no-equipment-untested-2v" if args.no_equipment_untested_2v else "") +
                (" --no-impact-decals-cut-2v" if args.no_impact_decals_cut_2v else "") +
                (" --no-particle-thin-2v" if args.no_particle_thin_2v else "") +
                (" --no-body-least-lod-2v" if args.no_body_least_lod_2v else "") +
                (" --no-model-lights-out-2v" if args.no_model_lights_out_2v else "") +
                (" --decal-neutral" if args.decal_neutral else "") +
                (" --no-decal-neutral" if args.no_decal_neutral else "") +
                (" --impact-decals-cut" if args.impact_decals_cut else "") +
                (" --decal-seed-keep" if args.decal_seed_keep else "") +
                (" --no-impact-decals-cut" if args.no_impact_decals_cut else "") +
                (" --static-light-keep" if args.static_light_keep else "") +
                (" --static-light-keep-check" if args.static_light_keep_check else "") +
                (" --fade-inline" if args.fade_inline else "") +
                (" --fade-inline-check" if args.fade_inline_check else "") +
                (" --feature-reject" if args.feature_reject else "") +
                (" --feature-reject-check" if args.feature_reject_check else "") +
                (" --fog-lean" if args.fog_lean else "") +
                (" --fov-tan-memo" if args.fov_tan_memo else "") +
                (" --sky-lean" if args.sky_lean and not args.no_sky_lean else "") +
                (" --no-sky-lean" if args.no_sky_lean else "") +
                (" --occlusion-ev" if args.occlusion_ev else "") +
                (" --no-occlusion-ev" if args.no_occlusion_ev else "") +
                (" --no-occlusion-ev-2v" if args.no_occlusion_ev_2v else "") +
                (" --engine-item-peek" if args.engine_item_peek else "") +
                (" --no-outside-bound" if args.no_outside_bound else "") +
                (" --no-verify-vectors-out" if args.no_verify_vectors_out else "") +
                (" --verify-vectors-out" if args.verify_vectors_out and False else "") +
                (" --tick-small-wins-ab" if args.tick_small_wins_ab and not args.tick_small_wins_ab_nulls else "") +
                (" --tick-small-wins-ab-nulls" if args.tick_small_wins_ab_nulls else "") +
                (" --oev2v-ab" if args.oev2v_ab and not args.oev2v_ab_nulls else "") +
                (" --oev2v-ab-nulls" if args.oev2v_ab_nulls else "") +
                (" --light-lists-direct" if args.light_lists_direct else "") +
                (" --collision-descent-check" if args.collision_descent_check else "") +
                (" --anim-memo-96" if args.anim_memo_96 else "") +
                (" --no-anim-memo-96" if args.no_anim_memo_96 else "") +
                (" --anim-memo-96-check" if args.anim_memo_96_check else "") +
                (" --reads-unmarked" if args.reads_unmarked and not args.no_reads_unmarked else "") +
                (" --no-reads-unmarked" if args.no_reads_unmarked else "") +
                (" --small-wins-22-ab" if args.small_wins_22_ab else "") +
                (" --occlusion-grid-64" if args.occlusion_grid_64 and not args.no_occlusion_grid_64 else "") +
                (" --occlusion-grid-64-ab" if args.occlusion_grid_64_ab else "") +
                (" --static-light-memo" if args.static_light_memo else "") +
                (" --static-light-memo-check" if args.static_light_memo_check else "") +
                (" --static-light-memo-ab" if args.static_light_memo_ab else "") +
                (" --glyph-cache-ab" if args.glyph_cache_ab else "") +
                (" --view-tiles-kept" if args.view_tiles_kept else "") +
                (" --composite-tile-slot" if args.composite_tile_slot else "") +
                (" --composite-tile-slot-check" if args.composite_tile_slot_check else "") +
                (" --composite-tile-slot-ab" if args.composite_tile_slot_ab else "") +
                (" --view-tiles-kept-ab" if args.view_tiles_kept_ab else "") +
                (" --hud-half-rate" if args.hud_half_rate else "") +
                (" --no-hud-half-rate" if args.no_hud_half_rate else "") +
                (" --hud-half-rate-check" if args.hud_half_rate_check else "") +
                (" --hud-half-rate-2v" if args.hud_half_rate_2v else "") +
                (" --no-hud-half-rate-2v" if args.no_hud_half_rate_2v else "") +
                (f" --ha2v-start {args.ha2v_start}" if args.ha2v_start is not None else "") +
                (" --hud-half-rate-ab" if args.hud_half_rate_ab else "") +
                (" --hud-half-rate-ab-nulls" if args.hud_half_rate_ab_nulls else "") +
                (" --hud-retained-wide" if args.hud_retained_wide else "") +
                (" --hud-retained-wide-check" if args.hud_retained_wide_check else "") +
                (" --hud-retained-wide-ab" if args.hud_retained_wide_ab else "") +
                (" --hud-run-copy" if args.hud_run_copy else "") +
                (" --hud-run-copy-check" if args.hud_run_copy_check else "") +
                (" --hud-run-copy-ab" if args.hud_run_copy_ab else "") +
                (" --nav-meter-off" if args.nav_meter_off else "") +
                (" --nav-meter-off-ab" if args.nav_meter_off_ab else "") +
                (" --test-flag-turn" + ("" if args.test_flag_turn < 0 else f" {args.test_flag_turn}")
                 if args.test_flag_turn is not None else "") +
                (" --meter-bake-cache" if args.meter_bake_cache else "") +
                (" --meter-bake-cache-check" if args.meter_bake_cache_check else "") +
                (" --meter-bake-cache-ab" if args.meter_bake_cache_ab else "") +
                (" --fp-glass-one-pass" if args.fp_glass_one_pass else "") +
                (" --fp-see-through-flat" if args.fp_see_through_flat else "") +
                (" --needles-ab" if args.needles_ab else "") +
                (" --meter-vertex-lean" if args.meter_vertex_lean else "") +
                (" --meter-vertex-lean-ab" if args.meter_vertex_lean_ab else "") +
                (" --hud-text-quads" if args.hud_text_quads else "") +
                (" --hud-text-quads-check" if args.hud_text_quads_check else "") +
                (" --hud-text-quads-ab" if args.hud_text_quads_ab else "") +
                (" --occlusion-still" if args.occlusion_still else "") +
                (" --occlusion-still-check" if args.occlusion_still_check else "") +
                (" --occlusion-still-ab" if args.occlusion_still_ab else "") +
                (" --walk-kept" if args.walk_kept else "") +
                (" --walk-kept-check" if args.walk_kept_check else "") +
                (" --walk-kept-ab" if args.walk_kept_ab else "") +
                (" --walk-kept-big" if args.walk_kept_big else "") +
                (" --walk-kept-big-ab" if args.walk_kept_big_ab else "") +
                (" --pvr-table-fog" if args.pvr_table_fog else "") +
                (" --pvr-table-fog-ab" if args.pvr_table_fog_ab else "") +
                (" --pvr-table-fog-ab-alt" if args.pvr_table_fog_ab_alt else "") +
                (" --fk-range-two" if args.fk_range_two else "") +
                (" --meshlet-boxes" if args.meshlet_boxes else "") +
                (" --meshlet-boxes-check" if args.meshlet_boxes_check else "") +
                (" --meshlet-boxes-ab" if args.meshlet_boxes_ab else "") +
                (" --near-by-vertex" if args.near_by_vertex else "") +
                (" --near-by-vertex-ab" if args.near_by_vertex_ab else "") +
                (" --fog-lazy" if args.fog_lazy else "") +
                (" --fog-lazy-check" if args.fog_lazy_check else "") +
                (" --fog-lazy-ab" if args.fog_lazy_ab else "") +
                (" --flares-prep-off" if args.flares_prep_off else "") +
                (" --flares-prep-off-ab" if args.flares_prep_off_ab else "") +
                (f" --fp-hide-views {args.fp_hide_views}" if args.fp_hide_views else "") +
                (" --fp-hide-ab" if args.fp_hide_ab else "") +
                (" --fp-live-1view" if args.fp_live_1view else "") +
                (" --fp-live-1view-ab" if args.fp_live_1view_ab else "") +
                (" --fp-parts-ab" if args.fp_parts_ab else "") +
                (" --fp-lean" if args.fp_lean else "") +
                (" --fp-screens-opaque" if args.fp_screens_opaque else " --no-fp-screens-opaque") +
                (" --fp-screens-opaque-check" if args.fp_screens_opaque_check else "") +
                (" --fp-screens-test" if args.fp_screens_test else "") +
                (" --fp-fade-once" if args.fp_fade_once else "") +
                (" --fp-fade-once-ab" if args.fp_fade_once_ab else "") +
                (" --fp-fade-once-check" if args.fp_fade_once_check else "") +
                (" --fp-group" if args.fp_group else "") +
                (" --fp-group-ab" if args.fp_group_ab else "") +
                (" --fp-group-check" if args.fp_group_check else "") +
                (" --native-lights" if args.native_lights else "") +
                (" --no-native-lights" if args.no_native_lights else "") +
                (" --native-lights-ab" if args.native_lights_ab else "") +
                (" --native-lights-ab-nulls" if args.native_lights_ab_nulls else "") +
                (" --native-lights-check" if args.native_lights_check else "") +
                (" --fp-lean-ab" if args.fp_lean_ab else "") +
                (" --fp-lean-parity" if args.fp_lean_parity else "") +
                (" --fp-lean-check" if args.fp_lean_check else "") +
                (f" --fp-hide-part {args.fp_hide_part}" if args.fp_hide_part else "") +
                (" --fp-hide-check" if args.fp_hide_check else "") +
                (" --kept-lazy" if args.kept_lazy else "") +
                (" --particle-runs" if args.particle_runs else "") +
                (" --particle-runs-alpha" if args.particle_runs_alpha else "") +
                (" --particle-runs-ab" if args.particle_runs_ab else "") +
                (f" --particle-runs-pictures {args.particle_runs_pictures}" if args.particle_runs_pictures else "") +
                (" --contrail-strip" if args.contrail_strip else "") +
                (" --contrail-strip-check" if args.contrail_strip_check else "") +
                (" --contrail-strip-ab" if args.contrail_strip_ab else "") +
                (" --unlit-runs" if args.unlit_runs else "") +
                (" --unlit-runs-check" if args.unlit_runs_check else "") +
                (" --unlit-runs-ab" if args.unlit_runs_ab else "") +
                (" --frustum-kernel" if args.frustum_kernel and not args.no_frustum_kernel else "") +
                (" --frustum-kernel-check" if args.frustum_kernel_check else "") +
                (" --frustum-kernel-ab" if args.frustum_kernel_ab else "") +
                (" --frustum-kernel-ab-nulls" if args.frustum_kernel_ab_nulls else "") +
                (" --kept-lazy-check" if args.kept_lazy_check else "") +
                (" --kept-lazy-ab" if args.kept_lazy_ab else "") +
                (" --near-corners" if args.near_corners else "") +
                (" --near-corners-check" if args.near_corners_check else "") +
                (" --near-corners-ab" if args.near_corners_ab else "") +
                (" --crossings-kernel" if args.crossings_kernel else "") +
                (" --crossings-kernel-check" if args.crossings_kernel_check else "") +
                (" --crossings-kernel-ab" if args.crossings_kernel_ab else "") +
                (" --portal-hulls-kernel" if args.portal_hulls_kernel else "") +
                (" --visibility-prune" if args.visibility_prune else "") +
                (" --portal-kernel-ab" if args.portal_kernel_ab else "") +
                (" --bounds-walk" if args.bounds_walk else "") +
                (" --bounds-walk-check" if args.bounds_walk_check else "") +
                (" --bounds-walk-ab" if args.bounds_walk_ab else "") +
                (" --detail-lazy" if args.detail_lazy else "") +
                (" --detail-lazy-check" if args.detail_lazy_check else "") +
                (" --detail-lazy-ab" if args.detail_lazy_ab else "") +
                (" --geom-pieces" if args.geom_pieces else "") +
                (" --far-versions" if args.far_versions else "") +
                (" --far-versions-ab" if args.far_versions_ab else "") +
                (" --far-structure" if args.far_structure else "") +
                (f" --far-structure-scale {args.far_structure_scale}" if args.far_structure and args.far_structure_scale else "") +
                (f" --far-structure-min-views {args.far_structure_min_views}" if args.far_structure and args.far_structure_min_views else "") +
                (" --far-pass" if args.far_pass else "") +
                (" --far-vertex-light" if args.far_vertex_light else "") +
                (f" --far-pass-scale {args.far_pass_scale}" if (args.far_pass or args.far_vertex_light) and args.far_pass_scale else "") +
                (f" --far-pass-min-views {args.far_pass_min_views}" if (args.far_pass or args.far_vertex_light) and args.far_pass_min_views else "") +
                (" --geom-pieces-check" if args.geom_pieces_check else "") +
                (" --geom-pieces-ab" if args.geom_pieces_ab else "") +
                (" --no-hv" if args.no_hv else "") +
                (" --hv-clusters" if args.hv_clusters else "") +
                (" --hv-open-walk" if args.hv_open_walk else "") +
                (" --hv-pieces" if args.hv_pieces and not args.hv_pieces_ab else "") +
                (" --hv-pieces-ab" if args.hv_pieces_ab else "") +
                (" --hv-decals" if args.hv_decals and not args.hv4_ab else "") +
                (f" --decals-life {args.decals_life}" if args.decals_life is not None else " --no-decals-life") +
                (f" --decals-cap {args.decals_cap}" if args.decals_cap is not None else " --no-decals-cap") +
                (" --no-hv-decal-box" if args.hv_decals and not args.hv_decal_box else "") +
                (" --no-hv-decal-queue" if args.hv_decals and not args.hv_decal_queue else "") +
                (" --hv-decal-check" if args.hv_decal_check else "") +
                (" --hv-birth-prefilter" if args.hv_birth_prefilter else "") +
                (" --no-lruv-gaps" if not args.lruv_gaps else "") +
                (" --lruv-gaps-check" if args.lruv_gaps_check else "") +
                (f" --hv4-ab {args.hv4_ab}" if args.hv4_ab else "") +
                (" --hv-show" if args.hv_show else "") +
                (" --hv-check" if args.hv_check else "") +
                (" --hv-check-control" if args.hv_check_control else "") +
                (" --hv-check-equal" if args.hv_check_equal else "") +
                (" --hv-check-grow" if args.hv_check_grow else "") +
                (f" --hv-keep-meshlet {args.hv_keep_meshlet}" if args.hv_keep_meshlet is not None else "") +
                (" --hv-counts" if args.hv_counts else "") +
                (" --hv-ab" if args.hv_ab else "") +
                (" --sky-strip-deck-ab" if args.sky_strip_deck_ab else "") +
                (" --shield-band-ab" if args.shield_band_ab else "") +
                (" --water-ripple-ab" if args.water_ripple_ab else "") +
                (" --fog-fold-table" if args.fog_fold_table else "") +
                (" --no-fog-fold-table" if args.no_fog_fold_table else "") +
                (" --fog-fold-rest" if args.fog_fold_rest else "") +
                (" --fog-reach" if args.fog_reach else "") +
                (" --fog-reach-check" if args.fog_reach_check else "") +
                (" --fog-fold-rest-check" if args.fog_fold_rest_check else "") +
                (" --fog-fold-table-check" if args.fog_fold_table_check else "") +
                (" --near-by-vertex-check" if args.near_by_vertex_check else "") +
                (" --lean-small" if args.lean_small else "") +
                (" --lean-small-ab" if args.lean_small_ab else "") +
                (" --lean-small-check" if args.lean_small_check else "") +
                (" --lean-small-parity" if args.lean_small_parity else "") +
                (" --lean-units" if args.lean_units else "") +
                (" --far-antenna-cut" if args.far_antenna_cut and not args.no_far_antenna_cut else "") +
                (" --far-transparent-cut" if args.far_transparent_cut and not args.no_far_transparent_cut else "") +
                (" --lean-units-check" if args.lean_units_check else "") +
                (" --n72-ab" if args.n72_ab else "") +
                (" --int16-two" if args.int16_two else "") +
                (" --int16-two-check" if args.int16_two_check else "") +
                (" --opus-small-ab" if args.opus_small_ab else "") +
                (" --lit-cache" if args.lit_cache else "") +
                (" --lit-cache-check" if args.lit_cache_check else "") +
                (" --near-walk-two" if args.near_walk_two else "") +
                (" --near-walk-two-check" if args.near_walk_two_check else "") +
                (" --sphere-walk" if args.sphere_walk else "") +
                (" --sphere-walk-check" if args.sphere_walk_check else "") +
                (" --sound-items-all-ab" if args.sound_items_all_ab else "") +
                (" --no-sound-cache-dma" if not args.sound_cache_dma else "") +
                (f" --sound-cache-kb {args.sound_cache_kb}" if args.sound_cache_kb else "") +
                (" --sound-bounce-16k" if args.sound_bounce_16k else "") +
                (" --no-sound-bounce-16k" if args.no_sound_bounce_16k else "") +
                (" --item-index" if args.item_index else "") +
                (" --item-index-check" if args.item_index_check else "") +
                (" --item-index-ab" if args.item_index_ab else "") +
                (" --pvr-pass-group" if args.pvr_pass_group else "") +
                (" --pvr-pass-group-check" if args.pvr_pass_group_check else "") +
                (" --sound-long-lead" if args.sound_long_lead else "") +
                (" --sound-gains-on-change" if args.sound_gains_on_change else "") +
                (" --sound-settle-memo" if args.sound_settle_memo else "") +
                (" --sound-update-20ms" if args.sound_update_20ms else "") +
                (" --sound-update-grid" if args.sound_update_grid else "") +
                (" --sound-update-half" if args.sound_update_half else "") +
                (" --sound-close-keep" if args.sound_close_keep else "") +
                (" --no-sound-drift-carry" if args.no_sound_drift_carry else "") +
                (" --no-sound-cursor-keep" if args.no_sound_cursor_keep else "") +
                (" --no-sound-edge-guard" if args.no_sound_edge_guard else "") +
                (" --no-sound-load-check" if args.no_sound_load_check else "") +
                (" --no-sound-bounce-kept" if args.no_sound_bounce_kept else "") +
                (" --sound-wake-prompt" if args.sound_wake_prompt else "") +
                (" --sound-snd2-ab" if args.sound_snd2_ab else "") +
                (" --sound-close-chains" if args.sound_close_chains else "") +
                (" --sound-gains-keep" if args.sound_gains_keep else "") +
                (" --sound-active-walk" if args.sound_active_walk else "") +
                (" --sound-bridge-scan" if args.sound_bridge_scan else "") +
                (" --sound-fixes-ab" if args.sound_fixes_ab else "") +
                (" --sound-arm7" if args.sound_arm7 else "") +
                (" --sound-arm7-check" if args.sound_arm7_check else "") +
                (" --sound-arm7-diag" if args.sound_arm7_diag else "") +
                (" --sound-arm7-kos-path" if args.sound_arm7_kos_path else "") +
                (" --sound-arm7-ab" if args.sound_arm7_ab else "") +
                (" --sound-arm7-ab-closing" if args.sound_arm7_ab_closing else "") +
                (" --sound-settle-check" if args.sound_settle_check else "") +
                (" --sound-gains-check" if args.sound_gains_check else "") +
                (" --sound-active-check" if args.sound_active_check else "") +
                (" --lights-once" if args.lights_once else "") +
                (" --sphere-memo" if args.sphere_memo else "") +
                (" --marker-memo" if args.marker_memo else "") +
                (" --sky-skip" if args.sky_skip else "") +
                (" --sky-skip-maps" if args.sky_skip_maps else "") +
                (" --sky-skip-ab" if args.sky_skip_ab else "") +
                (" --sky-skip-magenta" if args.sky_skip_magenta else "") +
                (" --marker-memo-check" if args.marker_memo_check else "") +
                (" --sphere-memo-check" if args.sphere_memo_check else "") +
                (" --lights-once-check" if args.lights_once_check else "") +
                (" --occlusion-batch" if args.occlusion_batch else "") +
                (" --material-slot" if args.material_slot else "") +
                (" --digest-prefetch" if args.digest_prefetch else "") +
                (" --occlusion-batch-check" if args.occlusion_batch_check else "") +
                (" --occlusion-cone" if args.occlusion_cone else "") +
                (" --occlusion-cone-check" if args.occlusion_cone_check else "") +
                (" --fk-two-in-flight" if args.fk_two_in_flight else "") +
                (" --fk-two-in-flight-ab" if args.fk_two_in_flight_ab else "") +
                (" --fp-facing" if args.fp_facing else "") +
                (" --fp-facing-ab" if args.fp_facing_ab else "") +
                (" --fp-baked" if args.fp_baked else "") +
                (" --fp-baked-ab" if args.fp_baked_ab else "") +
                (" --lod-hysteresis" if args.lod_hysteresis else "") +
                (" --far-cover-ab" if args.far_cover_ab else "") +
                (" --present-hide" if args.present_hide else "") +
                (" --present-hide-ab" if args.present_hide_ab else "") +
                (" --present-hide-check" if args.present_hide_check else "") +
                (" --fp-screen" if args.fp_screen else "") +
                (" --fp-screen-ab" if args.fp_screen_ab else "") +
                (" --fp-stencil" if args.fp_stencil else "") +
                (" --fp-stencil-ab" if args.fp_stencil_ab else "") +
                (f" --fp-stencil-variant {args.fp_stencil_variant}" if args.fp_stencil_variant else "") +
                (" --fp-facing-check" if args.fp_facing_check else "") +
                (" --fp-dark" if args.fp_dark else "") +
                (" --fp-dark-check" if args.fp_dark_check else "") +
                (" --small-kernels-ab" if args.small_kernels_ab else "") +
                (f" --renderer-opt {args.renderer_opt}" if args.renderer_opt else "") +
                "".join(f" --renderer-unit-opt {unit}" for unit in args.renderer_unit_opt) +
                (" --fused-emit" if args.fused_emit else "") +
                (" --cull-tiny" if args.cull_tiny else "") +
                (f" --cull-small {args.cull_small:g}" if args.cull_small is not None else "") +
                (" --no-uv-rebase" if args.no_uv_rebase else "") +
                (f" --uv-offset-test {args.uv_offset_test}" if args.uv_offset_test else "") +
                (f" --wl-check {args.wl_check}" if args.wl_check else "") +
                (f" --wl-time-ahead {args.wl_time_ahead:g}" if args.wl_time_ahead else "") +
                (f" --wl-tour {args.wl_tour}" if args.wl_tour else "") +
                (f" --wl-every {args.wl_every}" if args.wl_every else "") +
                (" --wl-hotkey" if args.wl_hotkey else "") +
                (" --wl-poison" if args.wl_poison else "") +
                (f" --flicker-filter {args.flicker_filter}" if args.flicker_filter != "full-screen" else "") +
                (" --wl-opb-events" if args.wl_opb_events else "") +
                (f" --wl-opb {args.wl_opb}" if args.wl_opb else "") +
                (" --whole-meshlets" if args.whole_meshlets else "") +
                (" --setup-at-load" if args.setup_at_load else "") +
                (" --no-setup-at-load" if args.no_setup_at_load else "") +
                (" --ctl-screen" if args.ctl_screen else "") +
                (" --no-ctl-screen" if args.no_ctl_screen else "") +
                (" --headers-kept" if args.headers_kept else "") +
                (" --no-headers-kept" if args.no_headers_kept else "") +
                (" --headers-kept-check" if args.headers_kept_check else "") +
                (f" --hk-start {args.hk_start}" if args.hk_start is not None else "") +
                (" --setup-at-load-ab" if args.setup_at_load_ab else "") +
                (" --floor-near-walk" if args.floor_near_walk else "") +
                (" --model-groups-kept" if args.model_groups_kept else "") +
                (" --no-model-groups-kept" if args.no_model_groups_kept else "") +
                (" --floor-driver" if args.floor_driver else "") +
                (" --floor-driver-ab" if args.floor_driver_ab else "") +
                (" --no-floor-driver" if args.no_floor_driver else "") +
                (" --sq-hold" if args.sq_hold else "") +
                (" --no-sq-hold" if args.no_sq_hold else "") +
                (" --pvr-pass-lean" if args.pvr_pass_lean else "") +
                (" --pvr-pass-lean-ab" if args.pvr_pass_lean_ab else "") +
                (" --setup-once-a-frame" if args.setup_once_a_frame else "") +
                (" --setup-once-check" if args.setup_once_check else "") +
                (" --setup-once-lit" if args.setup_once_lit else "") +
                (" --setup-once-ab" if args.setup_once_ab else "") +
                (" --meshlet-setup" if args.meshlet_setup else "") +
                (" --structure-list" if args.structure_list else "") +
                (" --structure-list-ab" if args.structure_list_ab else "") +
                (" --structure-list-alternate" if args.structure_list_alternate else "") +
                (" --structure-list-check" if args.structure_list_check else "") +
                (" --structure-draws" if args.structure_draws else "") +
                (" --structure-draws-alternate" if args.structure_draws_alternate else "") +
                (" --structure-draws-ab" if args.structure_draws_ab else "") +
                (" --structure-draws-check" if args.structure_draws_check else "") +
                (" --small-gains-ab" if args.small_gains_ab else "") +
                (" --small-gains-2-ab" if args.small_gains_2_ab else "") +
                (" --scratch-movca" if args.scratch_movca else "") +
                (" --scratch-pack" if args.scratch_pack else "") +
                (" --scratch-ab" if args.scratch_ab else "") +
                (" --structure-driver" if args.structure_driver else "") +
                (" --structure-driver-ab" if args.structure_driver_ab else "") +
                # (the off of a switch on by default named, so that build.ninja's configure keeps it)
                (" --no-structure-driver" if args.no_structure_driver else "") +
                (" --no-structure-sweeps" if args.no_structure_sweeps else "") +
                (" --no-structure-empty-draws" if args.no_structure_empty_draws else "") +
                (" --structure-sweeps" if args.structure_sweeps else "") +
                (" --structure-sweeps-ab" if args.structure_sweeps_ab else "") +
                (" --structure-sweeps-check" if args.structure_sweeps_check else "") +
                (" --structure-empty-draws" if args.structure_empty_draws else "") +
                (" --structure-empty-draws-check" if args.structure_empty_draws_check else "") +
                (" --structure-empty-draws-ab" if args.structure_empty_draws_ab else "") +
                (" --fog-kernel" if args.fog_kernel else "") +
                (" --fog-kernel-check" if args.fog_kernel_check else "") +
                (" --fog-kernel-ab" if args.fog_kernel_ab else "") +
                (" --fk-scheduled" if args.fk_scheduled else "") +
                (" --no-fk-scheduled" if args.no_fk_scheduled else "") +
                (" --fk-scheduled-check" if args.fk_scheduled_check else "") +
                (" --fog-kernel-pipelined" if args.fog_kernel_pipelined else "") +
                (" --fog-kernel-pipelined-check" if args.fog_kernel_pipelined_check else "") +
                (" --fog-kernel-pipelined-ab" if args.fog_kernel_pipelined_ab else "") +
                (" --fog-fold" if args.fog_fold else "") +
                (" --fog-fold-check" if args.fog_fold_check else "") +
                (" --fog-fold-ab" if args.fog_fold_ab else "") +
                (" --model-routine" if args.model_routine else "") +
                (" --model-routine-check" if args.model_routine_check else "") +
                (" --model-routine-ab" if args.model_routine_ab else "") +
                (" --transparent-short" if args.transparent_short else "") +
                (" --transparent-short-check" if args.transparent_short_check else "") +
                (" --transparent-short-ab" if args.transparent_short_ab else "") +
                (" --transparent-short-parity" if args.transparent_short_parity else "") +
                (" --glass-short" if args.glass_short else "") +
                (" --light-memo-ways" if args.light_memo_ways else "") +
                (" --small-objects-lean" if args.small_objects_lean else "") +
                (" --fo-ab" if args.fo_ab else "") +
                (" --fo-ab-repeat" if args.fo_ab_repeat else "") +
                (" --small-objects-env" if args.small_objects_env else "") +
                (" --static-merge" if args.static_merge else "") +
                (" --static-merge-parity" if args.static_merge_parity else "") +
                (" --static-merge-ab" if args.static_merge_ab else "") +
                (" --static-merge-geometry" if args.static_merge_geometry else "") +
                (" --static-merge-shared" if args.static_merge_shared else "") +
                (" --static-merge-check-geometry" if args.static_merge_check_geometry else "") +
                (" --static-merge-flat-baked" if args.static_merge_flat_baked else "") +
                (" --static-merge-check" if args.static_merge_check else "") +
                (" --fo-env-ab" if args.fo_env_ab else "") +
                (" --small-pickups" if args.small_pickups else "") +
                (" --small-pickups-check" if args.small_pickups_check else "") +
                (" --pickup-squares-16" if args.pickup_squares_16 and not args.no_pickup_squares_16 else "") +
                (" --pickup-squares-16-check" if args.pickup_squares_16_check else "") +
                (" --fo3-ab" if args.fo3_ab else "") +
                (" --aim-order" if args.aim_order else "") +
                (" --aim-order-check" if args.aim_order_check else "") +
                (" --aim-players" if args.aim_players else "") +
                (" --aim-players-check" if args.aim_players_check else "") +
                (" --aim-order-ab" if args.aim_order_ab else "") +
                (" --king-fence-native" if args.king_fence_native else "") +
                (" --king-fence-native-check" if args.king_fence_native_check else "") +
                (" --king-fence-native-ab" if args.king_fence_native_ab else "") +
                (f" --king-fence-native-parity {args.king_fence_native_parity}" if args.king_fence_native_parity else "") +
                (" --glass-short-check" if args.glass_short_check else "") +
                (" --glass-short-ab" if args.glass_short_ab else "") +
                (" --particle-native" if args.particle_native else "") +
                (" --particle-native-check" if args.particle_native_check else "") +
                (" --particle-native-ab" if args.particle_native_ab else "") +
                (" --no-particle-native" if args.no_particle_native else "") +
                (" --px-particles-check" if args.px_particles_check else "") +
                (" --no-px-particles" if not args.px_particles else "") +
                (" --native-prep-check" if args.native_prep and args.native_prep_check else "") +
                (" --no-native-prep" if not args.native_prep else "") +
                (" --no-effect-trim" if not args.effect_trim else "") +
                (f" --effect-trim-cap {args.effect_trim_cap}" if args.effect_trim_cap != EFFECT_TRIM_CAP_KB else "") +
                (" --light-volume-native" if args.light_volume_native else "") +
                (" --light-volume-native-check" if args.light_volume_native_check else "") +
                (" --light-volume-native-ab" if args.light_volume_native_ab else "") +
                (" --no-light-volume-native" if args.no_light_volume_native else "") +
                (" --glass-panes-rays" if args.glass_panes_rays else "") +
                (" --glass-panes-rays-ab" if args.glass_panes_rays_ab else "") +
                (" --glass-cube-kept" if args.glass_cube_kept else "") +
                (" --small-glass-pass" if args.small_glass_pass else "") +
                (" --model-glass-short" if args.model_glass_short else "") +
                (" --model-glass-short-ab" if args.model_glass_short_ab else "") +
                (" --model-transparent-short" if args.model_transparent_short else "") +
                (" --model-transparent-short-ab" if args.model_transparent_short_ab else "") +
                (" --model-transparent-layers" if args.model_transparent_layers else "") +
                (" --model-transparent-carry" if args.model_transparent_carry else "") +
                (" --model-transparent-rows" if args.model_transparent_rows else "") +
                (" --player-lod-2v" if args.player_lod_2v else "") +
                (" --model-transparent-numeric" if args.model_transparent_numeric else "") +
                (" --model-transparent-lit" if args.model_transparent_lit else "") +
                (" --model-transparent-slots" if args.model_transparent_slots else "") +
                (" --model-transparent-more-ab" if args.model_transparent_more_ab else "") +
                (" --lruv-verify-lean" if args.lruv_verify_lean else "") +
                (" --lruv-verify-lean-ab" if args.lruv_verify_lean_ab else "") +
                (" --model-parts-compiled" if args.model_parts_compiled else "") +
                (" --model-parts-compiled-ab" if args.model_parts_compiled_ab else "") +
                (" --floor-kernels" if args.floor_kernels else "") +
                (" --no-floor-kernels" if args.no_floor_kernels else "") +
                (" --floor-kernels-ab" if args.floor_kernels_ab else "") +
                (" --floor-models" if args.floor_models else "") +
                (" --floor-kernels-check" if args.floor_kernels_check else "") +
                (" --tick-work" if args.tick_work else "") +
                (" --no-tick-work" if args.no_tick_work else "") +
                (" --tick-work-ab" if args.tick_work_ab else "") +
                (" --occlusion" if args.occlusion else "") +
                (" --occlusion-ab" if args.occlusion_ab else "") +
                (" --occlusion-check" if args.occlusion_check else "") +
                (" --occlusion-large" if args.occlusion_large else "") +
                (" --occlusion-large-ab" if args.occlusion_large_ab else "") +
                (" --occlusion-large-objects" if args.occlusion_large_objects else "") +
                (" --occlusion-large-objects-ab" if args.occlusion_large_objects_ab else "") +
                (" --occlusion-merged-spheres" if args.occlusion_merged_spheres else "") +
                (" --occlusion-merged-spheres-ab" if args.occlusion_merged_spheres_ab else "") +
                (f" --occlusion-big-grid {args.occlusion_big_grid}" if args.occlusion_big_grid != 7 else "") +
                (" --occlusion-cache" if args.occlusion_cache else "") +
                (" --occlusion-cache-ab" if args.occlusion_cache_ab else "") +
                (f" --occlusion-cache-shape {args.occlusion_cache_shape}" if args.occlusion_cache_shape else "") +
                (" --occlusion-stats" if args.occlusion_stats else "") +
                (" --occlusion-blockers" if args.occlusion_blockers else "") +
                (" --occlusion-blockers-ab" if args.occlusion_blockers_ab else "") +
                (" --occlusion-blockers-check" if args.occlusion_blockers_check else "") +
                (f" --occlusion-radius-scale {args.occlusion_radius_scale}" if args.occlusion_radius_scale else "") +
                (" --glyph-defer" if args.glyph_defer else "") +
                (" --glyph-defer-check" if args.glyph_defer_check else "") +
                (" --hud-glyph-count" if args.hud_glyph_count else "") +
                (" --texture-log" if args.texture_log else "") +
                (" --net-tick-log" if args.net_tick_log else "") +
                (" --kos-net-stock" if args.kos_net_stock else "") +
                (" --no-tcp-rto" if args.no_tcp_rto else "") +
                (" --net-players-by-game" if args.net_players_by_game else "") +
                (" --no-net-diet" if args.no_net_diet else "") +
                (" --no-net-queue-grow" if args.no_net_queue_grow else "") +
                (" --tcp-stream-4k" if args.tcp_stream_4k else "") +
                (" --net-stacks-8k" if args.net_stacks_8k else "") +
                (" --bba-ring-8k" if args.bba_ring_8k else "") +
                (" --bba-dma" if args.bba_dma else "") +
                (" --w5500-only" if args.w5500_only else "") +
                (" --w5500-poll" if args.w5500_poll else "") +
                (" --serial-ppp" if args.serial_ppp else "") +
                (" --network-stack-192" if args.network_stack_192 else "") +
                (" --no-kos-net-stubs" if args.no_kos_net_stubs else "") +
                (" --mip-drop-3-4" if args.mip_drop_3_4 else "") +
                (" --mip-drop-ab" if args.mip_drop_ab else "") +
                (f" --fp-mip-bias {args.fp_mip_bias}" if args.fp_mip_bias else "") +
                (" --square-mip-bias" if args.square_mip_bias else " --no-square-mip-bias") +
                (" --decal-z-bias" if args.decal_z_bias else " --no-decal-z-bias") +
                ("" if args.decal_body_clear else " --no-decal-body-clear") +
                (" --texture-count" if args.texture_count else "") +
                (f" --qr-freeze {args.qr_freeze}" if args.qr_freeze else "") +
                (f" --preload-first-sight {args.preload_first_sight}" if args.preload_first_sight else "") +
                (" --sky-count" if args.sky_count else "") +
                (" --hidden-sky" if args.hidden_sky else "") +
                (" --hidden-sky-ab" if args.hidden_sky_ab else "") +
                (" --hidden-sky-rays" if args.hidden_sky_rays else "") +
                (" --native-sky" if args.native_sky else "") +
                (" --native-sky-ab" if args.native_sky_ab else "") +
                (" --sky-panorama" if args.sky_panorama else "") +
                (" --sky-panorama-ab" if args.sky_panorama_ab else "") +
                (" --sky-panorama-clouds" if args.sky_panorama_clouds else "") +
                (" --sky-ring-strip" if args.sky_ring_strip else "") +
                (" --no-sky-strips" if args.sky_panorama and not args.sky_strips else "") +
                (" --sky-cloud-deck" if args.sky_cloud_deck else "") +
                (" --no-camo-refraction" if args.no_camo_refraction else "") +
                (" --no-camo-reserve" if args.no_camo_reserve else "") +
                (" --camo-refraction-ab" if args.camo_refraction_ab else "") +
                (" --camo-copy-ab" if args.camo_copy_ab else "") +
                (f" --camo-side {args.camo_side}" if args.camo_side != 32 else "") +
                (" --camo-refraction-fp" if args.camo_refraction_fp else "") +
                (" --menu-supersample" if args.menu_supersample else " --no-menu-supersample") +
                (" --menu-ta-room" if args.menu_ta_room else " --no-menu-ta-room") +
                (f" --camo-edge-dark {args.camo_edge_dark}" if args.camo_edge_dark != 0.35 else "") +
                (" --jit-diag" if args.jit_diag else "") +
                (f" --camo-diag {args.camo_diag}" if args.camo_diag else "") +
                (f" --camo-diag-scale {args.camo_diag_scale}" if args.camo_diag_scale != 1.0 else "") +
                (" --test-camo-biped-absent" if args.test_camo_biped_absent else "") +
                (" --test-camo-biped-visible" if args.test_camo_biped_visible else "") +
                (f" --test-camo-biped {args.test_camo_biped}" if args.test_camo_biped else "") +
                (f" --test-camo-pose {args.test_camo_pose}" if args.test_camo_pose else "") +
                (f" --test-vehicle-pose {args.test_vehicle_pose}" if args.test_vehicle_pose else "") +
                (" --sky-preload-skip" if args.sky_preload_skip else "") +
                (f" --animation-cursors {args.animation_cursors}" if args.animation_cursors else "") +
                (f" --animation-memo {args.animation_memo}" if args.animation_memo else "") +
                (" --native-sky-check" if args.native_sky_check else "") +
                (" --native-sky-parity" if args.native_sky_parity else "") +
                (" --sky-strip-reject" if args.sky_strip_reject else "") +
                (" --sky-triangle-verdict" if args.sky_triangle_verdict else "") +
                (" --sky-joined-kept" if args.sky_joined_kept else "") +
                (f" --sky-items-parity {args.sky_items_parity}" if args.sky_items_parity else "") +
                (" --sky-items-ab" if args.sky_items_ab else "") +
                (" --sky-items-check" if args.sky_items_check else "") +
                (" --sky-strip-reject-check" if args.sky_strip_reject_check else "") +
                (f" --sky-strip-reject-parts {args.sky_strip_reject_parts}" if args.sky_strip_reject_parts != 7 else "") +
                (f" --slow-frames {args.slow_frames}" if args.slow_frames else "") +
                (" --scenery-cull" if args.scenery_cull else "") +
                (" --scenery-cull-ab" if args.scenery_cull_ab else "") +
                (" --scenery-cull-list" if args.scenery_cull_list else "") +
                (" --scenery-skip-probe" if args.scenery_skip_probe else "") +
                (" --scenery-records" if args.scenery_records else "") +
                (f" --scenery-skip-pixels {args.scenery_skip_pixels}" if args.scenery_skip_pixels > 0 else "") +
                (" --scenery-records-ab" if args.scenery_records_ab else "") +
                (" --scenery-records-check" if args.scenery_records_check else "") +
                (" --scenery-records-parity" if args.scenery_records_parity else "") +
                (" --item-records" if args.item_records else "") +
                (" --item-records-ab" if args.item_records_ab else "") +
                (" --transparent-batch" if args.transparent_batch else "") +
                (" --transparent-batch-ab" if args.transparent_batch_ab else "") +
                (" --transparent-empty" if args.transparent_empty else "") +
                (" --transparent-empty-ab" if args.transparent_empty_ab else "") +
                (" --transparent-empty-check" if args.transparent_empty_check else "") +
                (" --item-records-check" if args.item_records_check else "") +
                (" --item-records-parity" if args.item_records_parity else "") +
                (" --tick-kernels" if args.tick_kernels else "") +
                (" --tick-kernels-ab" if args.tick_kernels_ab else "") +
                (" --tick-kernels-check" if args.tick_kernels_check else "") +
                (" --parked-nodes" if args.parked_nodes else "") +
                (" --parked-nodes-ab" if args.parked_nodes_ab else "") +
                (" --preparation-once" if args.preparation_once else "") +
                (" --no-preparation-once" if args.no_preparation_once else "") +
                (" --preparation-hull-test" if args.preparation_hull_test else "") +
                (" --preparation-once-ab" if args.preparation_once_ab else "") +
                (" --visibility-kernel" if args.visibility_kernel else "") +
                (" --no-visibility-kernel" if args.no_visibility_kernel else "") +
                (" --visibility-kernel-ab" if args.visibility_kernel_ab else "") +
                (" --visibility-kernel-check" if args.visibility_kernel_check else "") +
                (" --transparent-kernel" if args.transparent_kernel else "") +
                (" --no-transparent-kernel" if args.no_transparent_kernel else "") +
                (" --transparent-kernel-ab" if args.transparent_kernel_ab else "") +
                (" --transparent-stages" if args.transparent_stages else "") +
                (" --no-transparent-stages" if args.no_transparent_stages else "") +
                (" --transparent-stages-ab" if args.transparent_stages_ab else "") +
                (" --tier-b-ab" if args.tier_b_ab else "") +
                (" --transparent-draw" if args.transparent_draw else "") +
                (" --transparent-draw-ab" if args.transparent_draw_ab else "") +
                (" --transparent-record" if args.transparent_record else "") +
                (" --no-transparent-record" if args.no_transparent_record else "") +
                (" --transparent-record-ab" if args.transparent_record_ab else "") +
                (" --transparent-record-check" if args.transparent_record_check else "") +
                (" --transparent-fused" if args.transparent_fused else "") +
                (" --transparent-fused-ab" if args.transparent_fused_ab else "") +
                (" --transparent-fused-check" if args.transparent_fused_check else "") +
                (" --transparent-fused-interleaved" if args.transparent_fused_interleaved else "") +
                (" --transparent-fused-view" if args.transparent_fused_view else "") +
                (" --transparent-fused-view-ab" if args.transparent_fused_view_ab else "") +
                (" --transparent-fused-interleaved-ab" if args.transparent_fused_interleaved_ab else "") +
                (" --native-transparent-structure" if args.native_transparent_structure else "") +
                (" --native-transparent-structure-ab" if args.native_transparent_structure_ab else "") +
                (" --native-transparent-structure-check" if args.native_transparent_structure_check else "") +
                (" --native-transparent-structure-parity" if args.native_transparent_structure_parity else "") +
                (" --native-transparent-structure-cull" if args.native_transparent_structure_cull else "") +
                (" --self-illumination-xbox" if args.self_illumination_xbox else "") +
                (" --self-illumination-plasma" if args.self_illumination_plasma else "") +
                (f" --self-illumination-plasma-every {args.self_illumination_plasma_every}"
                 if args.self_illumination_plasma_every != 1 else "") +
                (" --transparent-hidden" if args.transparent_hidden else "") +
                (" --self-illumination-ab" if args.self_illumination_ab else "") +
                (" --transparent-composite" if args.transparent_composite and not args.transparent_composite_ab
                 else "") +
                (" --transparent-composite-ab" if args.transparent_composite_ab else "") +
                (" --shield-band" if args.shield_band else "") +
                (" --water-ripple" if args.water_ripple else "") +
                (" --plasma-pattern" if args.plasma_pattern else "") +
                (" --flare-half-rate" if args.flare_half_rate else "") +
                (" --flare-half-rate-2v" if args.flare_half_rate_2v else "") +
                (" --no-flare-half-rate-2v" if args.no_flare_half_rate_2v else "") +
                (f" --flh2v-start {args.flh2v_start}" if args.flh2v_start is not None else "") +
                (" --plasma-pattern-proxy" if args.plasma_pattern and args.plasma_pattern_proxy else "") +
                (f" --transparent-hidden-blocker-least {args.transparent_hidden_blocker_least}"
                 if args.transparent_hidden_blocker_least > 0 else "") +
                (" --transparent-hidden-blocker-least-ab" if args.transparent_hidden_blocker_least_ab else "") +
                (" --transparent-hidden-count" if args.transparent_hidden_count else "") +
                (" --transparent-hidden-walls" if args.transparent_hidden_walls else "") +
                (" --transparent-hidden-portal" if args.transparent_hidden_portal else "") +
                (" --transparent-hidden-ab" if args.transparent_hidden_ab else "") +
                (" --transparent-hidden-check" if args.transparent_hidden_check else "") +
                (" --no-transparent-hidden-gate" if args.no_transparent_hidden_gate else "") +
                (" --transparent-hidden-parity" if args.transparent_hidden_parity else "") +
                (" --transparent-view-reject" if args.transparent_view_reject else "") +
                (" --transparent-view-reject-ab" if args.transparent_view_reject_ab else "") +
                (" --transparent-view-reject-check" if args.transparent_view_reject_check else "") +

                (" --model-reject-counts" if args.model_reject_counts else "") +
                (" --phase-n-ab" if args.phase_n_ab else "") +
                (" --phase-n-tiers-ab" if args.phase_n_tiers_ab else "") +
                (" --phase-n-ladder-ab" if args.phase_n_ladder_ab else "") +
                (" --phase-n-floor-ab" if args.phase_n_floor_ab else "") +
                (f" --split-lod-scale {args.split_lod_scale}" if args.split_lod_explicit else "") +
                (" --no-split-lod-scale" if args.no_split_lod_scale and not args.split_lod_explicit else "") +
                (" --no-split-lod-2v" if args.no_split_lod_2v else "") +
                (" --no-flat-light-48-2v" if args.no_flat_light_48_2v else "") +
                (" --no-split-lod-2v-half" if args.no_split_lod_2v_half else "") +
                (" --split-lod-scale-ab" if args.split_lod_scale_ab else "") +
                (" --split-lod-scale-repeat" if args.split_lod_scale_repeat else "") +
                (f" --split-far-lighting {args.split_far_lighting}" if args.split_far_lighting else "") +
                (" --sample-profile" if args.sample_profile == "all" else
                 f" --sample-profile {args.sample_profile}" if args.sample_profile else "") +
                (f" --sample-profile-window {args.sample_profile_window}" if args.sample_profile_window else "") +
                (" --fight-quiet" if args.fight_quiet else "") +
                (" --first-person-flat" if args.first_person_flat else "") +
                (f" --ab {args.ab}" if args.ab else "") +
                (" --vertex-audit" if args.vertex_audit else "") +
                (" --stalls" if args.stalls else "") +
                (" --path-split" if args.path_split else "") +
                (" --stalls-structure" if args.stalls_structure else "") +
                (" --game-o2" if args.game_o2 else "") +
                (" --sound-ab" if args.sound_ab else "") +
                (" --sound-log" if args.sound_log else "") +
                (" --microbench" if args.microbench else "") +
                (" --vertex-floor" if args.vertex_floor else "") +
                (f" --hot-functions {q(args.hot_functions)}" if args.hot_functions else "") +
                (" --cold-os" if args.cold_os else "") +
                (" --link-order" if args.link_order else "") +
                (f" --link-order-file {q(ROOT / args.link_order_file)}" if args.link_order_file else "") +
                (f" --lto {args.lto}" if args.lto else "") + (" --no-lto" if args.no_lto else "") + (f" --lto-exclude {args.lto_exclude}" if args.lto_exclude else "") + (" --ipa-pta" if args.ipa_pta else "") +
                (f" --pgo-layout {args.pgo_layout}" if args.pgo_layout else "") +
                (f" --profile-generate --profile-dump-frame {args.profile_dump_frame} --fixed-raise {args.fixed_raise:#x}" +
                 (f" --profile-start-frame {args.profile_start_frame}" if args.profile_start_frame else "")
                 if args.profile_generate else "") +
                (f" --ram32-layout --fixed-raise {args.fixed_raise:#x}" if args.ram32_layout and not args.profile_generate
                 else "") +
                (f" --data-align {args.data_align:#x}" if args.data_align else "") +
                (f" --align-functions {args.align_functions}" if args.align_functions else "") +
                (f" --align-loops {args.align_loops}" if args.align_loops else "") +
                (" --align-hot" if args.align_hot else "") +
                (" --no-align-hot" if args.no_align_hot else "") +
                (f" --ta-census {args.ta_census}" if args.ta_census else "") +
                (f" --ta-views {args.ta_views}" if args.ta_views else "") +
                (" --optional-hold" if args.optional_hold else "") +
                (f" --effects-census {args.effects_census}" if args.effects_census else "") +
                (" --sky-cache" if args.sky_cache else "") +
                (" --trace-malloc" if args.trace_malloc else "") +
                (" --network" if args.network else "") +
                (" --network-mp" if args.network_only else "") +
                (" --one-program" if args.one_program else "") +
                (" --one-net-views-lean" if args.one_net_views_lean else "") +
                (" --menu-start" if args.menu_start else "") +
                (f" --test-game-seconds {args.test_game_seconds}" if args.test_game_seconds else "") +
                (f" --disc {disc}" if disc and not args.network_mp else "") +
                (f" --tag-cache-size {args.tag_cache_size:#x}" if args.tag_cache_size else "") +
                (" --status" if args.status else "") +
                (" --watch-vblank" if args.watch_vblank else "") +
                (" --tag-tail-watch" if args.tag_tail_watch else "") +
                (" --tag-tail-arena" if args.tag_tail_arena else "") +
                (" --pool-shrink" if args.pool_shrink else "") +
                (" --campaign-pools" if args.campaign_pools else (" --no-campaign-pools" if disc == "campaign" else "")) +
                (" --campaign-path-state" if args.campaign_path_state else (" --no-campaign-path-state" if disc == "campaign" else "")) +
                (" --ai-debug-out" if args.ai_debug_out else (" --no-ai-debug-out" if disc == "campaign" else "")) +
                (" --campaign-bsp-forget" if args.campaign_bsp_forget else (" --no-campaign-bsp-forget" if disc == "campaign" else "")) +
                (" --campaign-occlusion-views" if args.campaign_occlusion_views else (" --no-campaign-occlusion-views" if disc == "campaign" else "")) +
                (" --campaign-sky-views" if args.campaign_sky_views else (" --no-campaign-sky-views" if disc == "campaign" else "")) +
                (" --campaign-walk-kept-small" if args.campaign_walk_kept_small else (" --no-campaign-walk-kept-small" if disc == "campaign" else "")) +
                (" --campaign-portal-inplace" if args.campaign_portal_inplace else (" --no-campaign-portal-inplace" if disc == "campaign" else "")) +
                (" --campaign-surface-masks" if args.campaign_surface_masks else (" --no-campaign-surface-masks" if disc == "campaign" else "")) +
                (" --campaign-th-tables" if args.campaign_th_tables else (" --no-campaign-th-tables" if disc == "campaign" else "")) +
                "".join(f" --campaign-keep-{n}" for n, _, no in CAMPAIGN_CACHES
                        if disc == "campaign" and n in CAMPAIGN_CACHES_OFF and not getattr(args, no)) +
                "".join(f" --no-{n}" for n, _, no in CAMPAIGN_CACHES
                        if n in ("fused-kept",) and getattr(args, no)) +
                (" --no-pool-shrink" if disc == "campaign" and not args.pool_shrink else "") +
                (" --no-cd-dma" if args.no_cd_dma else "") +
                (" --stacks" if args.stacks else "") +
                (" --native-selftest" if args.native_selftest else "") +
                (" --heap-strict-selftest" if args.heap_strict_selftest else "") +
                (" --no-native-models" if args.no_native_models else "") +
                (" --no-native-environment" if args.no_native_environment else "") +
                (" --no-native-transparent" if args.no_native_transparent else "") +
                (" --no-input" if args.no_input else "") +
                (" --log-input" if args.log_input else "") +
                (" --animation-selftest" if args.animation_selftest else "") +
                (" --no-vblank-callback" if args.no_vblank_callback else "") +
                (f" --trace-frame {args.trace_frame}" if args.trace_frame else "") +
                (f" --probe-pixel {args.probe_pixel}" if args.probe_pixel else "") +
                f" --sh4zam {args.sh4zam or 'off'} --sh4zam-dir {q(args.sh4zam_dir)}" +
                (f" --sh4zam-copy-threshold {args.sh4zam_copy_threshold}" if args.sh4zam_copy_threshold != 256 else "") +
                (f" --sh4zam-memset-threshold {args.sh4zam_memset_threshold}" if args.sh4zam_memset_threshold != 256 else "") +
                (" --bench-detail" if args.bench_detail else "") +
                (" --autofire" if args.autofire else "") +
                (" --test-zoom" if args.test_zoom else "") +
                (" --test-glass-phases" if args.test_glass_phases else "") +
                (f" --test-powerups {args.test_powerups:g}" if args.test_powerups else "") +
                (" --test-king-look" if args.test_king_look else "") +
                (f" --test-sightline {args.test_sightline}" if args.test_sightline else "") +
                (f" --test-tour {q(args.test_tour)}" if args.test_tour else "") +
                (f" --test-fight-at={args.test_fight_at}" if args.test_fight_at else "") +
                (" --test-sightline-all" if args.test_sightline and args.test_sightline_all else "") +
                (" --test-walk" if args.test_walk else "") +
                (f" --test-walk-start {args.test_walk_start}" if args.test_walk and args.test_walk_start != 120 else "") +
                (f" --test-flag-look {args.test_flag_look:g}" if args.test_flag_look else "") +
                (f" --flag-probe {args.flag_probe}" if args.flag_probe else "") +
                (" --flag-quick" if args.flag_quick else "") +
                (" --flag-quick-check" if args.flag_quick_check else "") +
                (" --flag-hoist" if args.flag_hoist else "") +
                (" --flag-native" if args.flag_native else "") +
                (" --flag-coarse" if args.flag_coarse else "") +
                (" --flag-coarse-2v" if args.flag_coarse_2v else "") +
                (" --flag-ab" if args.flag_ab else "") +
                (" --flag-half-rate" if args.flag_half_rate else "") +
                (f" --flag-coarse-distance {args.flag_coarse_distance:g}" if args.flag_coarse_distance != 8.0 else "") +
                (f" --flag-half-rate-distance {args.flag_half_rate_distance:g}"
                 if args.flag_half_rate_distance != 15.0 else "") +
                (" --flag-native-check" if args.flag_native_check else "") +
                (" --flag-hoist-check" if args.flag_hoist_check else "") +
                (" --flag-update-kernel" if args.flag_update_kernel else "") +
                (" --flag-update-kernel-check" if args.flag_update_kernel_check else "") +
                (" --flag-draw-native" if args.flag_draw_native else "") +
                (" --flag-draw-native-check" if args.flag_draw_native_check else "") +
                (" --flag-fl-ab" if args.flag_fl_ab else "") +
                (" --test-census" if args.test_census else "") +
                (f" --test-census-only {args.test_census_only}" if args.test_census_only else "") +
                "".join(f" --probe-define {name}" for name in args.probe_define) +
                (f" --data-sets {q(args.data_sets)}" if args.data_sets else "") +
                (f" --test-fight {args.test_fight}" if args.test_fight else "") +
                (" --test-fight-at-spawn" if args.test_fight_at_spawn else "") +
                (f" --test-spawn-seed {args.test_spawn_seed}" if args.test_spawn_seed is not None else "") +
                (f" --test-map-loop {args.test_map_loop}" if args.test_map_loop else "") +
                (" --test-fight-solo" if args.test_fight_solo else "") +
                (" --test-fight-one-tick" if args.test_fight_one_tick else "") +
                (" --test-fight-two-ticks" if args.test_fight_two_ticks else "") +
                (" --test-fight-walkin" if args.test_fight_walkin else "") +
                (f" --test-fight-yaw {args.test_fight_yaw}" if args.test_fight_yaw else "") +
                (f" --test-fight-respawn {args.test_fight_respawn}" if args.test_fight_respawn is not None else "") +
                (" --test-fight-rect" if args.test_fight_rect else "") +
                (f" --bench-loadout {args.bench_loadout}" if args.bench_loadout else "") +
                (" --test-turn" if args.test_turn else "") +
                (f" --test-turn-hold {args.test_turn_hold}" if args.test_turn and args.test_turn_hold else "") +
                (f" --sky-look {args.sky_look}" if args.sky_look else "") +
                (f" --sky-parts-skip {args.sky_parts_skip}" if args.sky_parts_skip else "") +
                (" --test-walk" if args.test_walk else "") +
                (" --resting-skip" if args.resting_skip else "") +
                (" --resting-check" if args.resting_check else "") +
                (" --touch-census" if args.touch_census else "") +
                (" --bounds-first" if args.bounds_first else "") +
                (" --bounds-first-check" if args.bounds_first_check else "") +
                (" --bounds-first-ab" if args.bounds_first_ab else "") +
                (" --still-nodes" if args.still_nodes else "") +
                (" --still-nodes-check" if args.still_nodes_check else "") +
                (" --still-nodes-ab" if args.still_nodes_ab else "") +
                (" --flare-lights-off" if args.flare_lights_off else "") +
                (" --flare-lights-off-check" if args.flare_lights_off_check else "") +
                (" --held-weapon-flares" if args.held_weapon_flares else "") +
                (" --held-weapon-flares-fp" if args.held_weapon_flares_fp else "") +
                (" --held-weapon-flares-markers" if args.held_weapon_flares_markers else "") +
                (" --flares-lean" if args.flares_lean else "") +
                (" --held-weapon-flares-ab" if args.held_weapon_flares_ab else "") +
                (" --inert-fixtures" if args.inert_fixtures else "") +
                (" --inert-fixtures-check" if args.inert_fixtures_check else "") +
                (" --native-fixtures" if args.native_fixtures else "") +
                (" --light-fixtures-housing" if args.light_fixtures_housing and not args.light_fixtures_native
                 else "") +
                (" --no-light-fixtures-housing" if args.no_light_fixtures_housing else "") +
                (" --light-fixtures-native" if args.light_fixtures_native and not args.light_fixtures_native_check
                 else "") +
                (" --light-fixtures-native-check" if args.light_fixtures_native_check else "") +
                (f" --ln-ab {args.ln_ab}" if args.ln_ab else "") +
                (" --ln-ab-nulls" if args.ln_ab_nulls else "") +
                (" --fixture-doubles" if args.fixture_doubles else "") +
                (f" --ldb-ab {args.ldb_ab}" if args.ldb_ab else "") +
                (" --still-fixtures" if args.still_fixtures else "") +
                (" --still-fixtures-check" if args.still_fixtures_check else "") +
                (" --still-fixtures-ab" if args.still_fixtures_ab else "") +
                (" --touch-peek" if args.touch_peek else "") +
                (" --touch-marks" if args.touch_marks else "") +
                (" --touch-check" if args.touch_check else "") +
                (" --touch-backoff" if args.touch_backoff else "") +
                (" --no-ta-dma-cycle-steal" if not args.ta_dma_cycle_steal else "") +
                (" --touch-marks-ab" if args.touch_marks_ab else "") +
                (" --vmu-profiler" if args.vmu_profiler else "") +
                (" --vmu-profiler-fps" if args.vmu_profiler_fps else "") +
                (" --vmu-fps-only" if args.vmu_fps_only else "") +
                (" --bug-report" if args.bug_report else "") +
                (" --bug-report-probe" if args.bug_report_probe else "") +
                (f" --bug-report-hold {args.bug_report_hold}" if args.bug_report_probe and args.bug_report_hold != 4
                 else "") +
                (f" --bug-report-hang-seconds {args.bug_report_hang_seconds}"
                 if args.bug_report and args.bug_report_hang_seconds != 20 else "") +
                (f" --bug-report-url {args.bug_report_url}"
                 if args.bug_report and args.bug_report_url != "HTTPS://KLANGDC.COM/R/" else "") +
                (f" --release-number {args.release_number}" if args.release_number else "") +
                (" --release-cut" if args.release_cut else "") +
                (" --keep-terminal" if args.keep_terminal else "") +
                (" --keep-network-test" if args.keep_network_test else "") +
                (" --keep-bench-line" if args.keep_bench_line else "") +
                (" --vmu-profiler-ab" if args.vmu_profiler_ab else "") +
                (" --vmu-scores" if args.vmu_scores else "") +
                (" --vmu-scores-ab" if args.vmu_scores_ab else "") +
                (" --vmu-screen-log" if args.vmu_screen_log else "") +
                (" --resting-fixtures" if args.resting_fixtures else "") +
                (" --dark-lights-skip" if args.dark_lights_skip else "") +
                (" --unit-illumination-skip" if args.unit_illumination_skip else "") +
                (" --unit-vectors-cache" if args.unit_vectors_cache else "") +
                (" --resting-ab" if args.resting_ab else "") +
                (" --probe-skip-resting-items" if args.probe_skip_resting_items else "") +
                (" --probe-skip-resting-vehicles" if args.probe_skip_resting_vehicles else "") +
                (" --probe-skip-scenery" if args.probe_skip_scenery else "") +
                (f" --fight-skip {args.fight_skip}" if args.fight_skip else "") +
                (f" --fight-freeze {args.fight_freeze}" if args.fight_freeze else "") +
                (f" --test-weapon {q(args.test_weapon)}" if args.test_weapon else "") +
                (f" --test-weapon-every {q(args.test_weapon_every)}" if args.test_weapon_every else "") +
                (f" --test-gallery {q(args.test_gallery)}" if args.test_gallery else "") +
                (" --test-flash" if args.test_flash else "") +
                (f" --test-vehicle {args.test_vehicle}" if args.test_vehicle else "") +
                (" --test-vehicle-still" if args.test_vehicle and args.test_vehicle_still else "") +
                (f" --test-bots {args.test_bots}" if args.test_bots else "") +
                (" --playtest" if args.playtest else "") +
                (" --frame-cap-66" if args.frame_cap_66 else "") +
                (" --frame-cap-50" if args.frame_cap_50 else "") +
                (f" --corner-mark {args.corner_mark}" if args.corner_mark else "") +
                (" --interpolation" if args.interpolation else "") +
                (" --tick-15hz-proxy" if args.tick_15hz_proxy else "") +
                (" --interpolation-ab" if args.interpolation_ab else "") +
                (f" --playtest-gametype {args.playtest_gametype}" if args.playtest and args.playtest_gametype != "slayer"
                 else "") +
                (f" --route {args.route}" if args.route else "") +
               (f" --bench-scene {args.bench_scene}" if args.bench_scene else ""))
    options_text = re.sub(r" --sh4zam-dir \S+", "", options).strip()
    if not (build_dir / OPTIONS_FILE).exists() or (build_dir / OPTIONS_FILE).read_text() != options_text + "\n":
        (build_dir / OPTIONS_FILE).write_text(options_text + "\n")
    with open(build_dir / "build.ninja", "w") as out:
        n = Writer(out, width=120)
        n.comment("generated by dreamcast/build.py: do not edit")
        n.variable("cc", kos["KOS_CC"])
        n.variable("python", sys.executable)
        n.rule("semantics",
               command=f"cd {q(opence)} && $python tools/linux_msvc_semantics.py --output {q(semantics_header)} "
                       "--tags source",
               description="MSVC SEMANTICS $out", restat=True)
        n.rule("cc", command="$cc -MMD -MF $out.d $cflags -c $in -o $out",
               description="CC $in", depfile="$out.d", deps="gcc")
        n.rule("link", command=f"$cc $ldflags -o $out @$out.rsp $libs",
               rspfile="$out.rsp", rspfile_content="$in", description="LINK $out")
        # Flycast's ELF loader does not boot the image with its debug sections
        # (40 MB); halo.elf keeps them for symbolising crashes
        n.rule("strip", command=f"{q(Path(kos['KOS_CC_BASE']) / 'bin' / (kos['KOS_CC_PREFIX'] + '-strip'))} -o $out $in",
               description="STRIP $out")
        n.rule("config_defaults", command=f"$python {q(DC_DIR / 'tools/gen_config_defaults.py')} $in $out",
               description="CONFIG DEFAULTS $out")
        n.rule("configure", command=f"$python {q(Path(__file__).resolve())} --opence {q(opence)} "
                                    f"--build-dir {q(build_dir)}" + options,
               description="CONFIGURE", generator=True)

        n.build("build.ninja", "configure",
                implicit=[str(Path(__file__).resolve()), str(opence / "port/linux/port.json"), str(DC_DIR / "include"),
                          str(DC_DIR / "include/halo_port_capacity.h"), str(build_dir / "trim")])
        # the staged maps fit the tag cache, or nothing links
        n.rule("check_tag_cache", command=f"$python {q(Path(__file__).resolve())} --build-dir {q(build_dir)} "
                                          "--check-tag-cache $out",
               description="CHECK TAG CACHE")
        n.build("tag_cache.stamp", "check_tag_cache",
                implicit=[str(path) for path in sorted((build_dir / "trim").glob("*.json"))] +
                         [str(DC_DIR / "include/halo_port_capacity.h"), str(Path(__file__).resolve())] +
                         ([str(size_file)] if size_file.exists() else []) +
                         ([str(disc_file)] if disc_file.exists() else []) +
                         ([str(raise_file)] if raise_file.exists() else []))
        n.build("halo_msvc_semantics.h", "semantics",
                implicit=[str(opence / "tools/linux_msvc_semantics.py")])

        n.build("dc_config_defaults.inc", "config_defaults", str(opence / "port/linux/src/port_config.c"),
                implicit=[str(DC_DIR / "tools/gen_config_defaults.py")])
        objects = []
        dc_headers = sorted(str(path) for path in (DC_DIR / "include").rglob("*.h"))

        # the renderer's per-vertex and per-texel work, optimised harder (dca3's
        # split of build flags: an internal note)
        RENDERER_UNITS = {"dc_xbox_pvr.c", "dc_pvr.c", "xbox_textures.c", "dc_native.c", "dc_xbox_native.c",
                          "dc_material_passes.c", "dc_decals.c"}
        # each unit's optimisation, by the console's stall breakdown (b2319bf,
        # 2026-10-23): the structure's and models' meshlet loops faster at
        # -O3 (all at -O2: structure 769 -> 835 cycles a vertex at 4
        # players, model 550 -> 616); the device's, the recipes' and the
        # textures' units smaller at -O2 for the 8 KB instruction cache (the
        # console, all at -O2: 60.2 -> 58.3 ms, mostly effects).
        # dc_xbox_native.c's transparent, effect and HUD draws are -O2 within
        # it (SMALL_CODE)
        RENDERER_LEVELS = {"dc_native.c": "O3", "dc_pvr.c": "O3", "dc_xbox_native.c": "O3", "dc_decals.c": "O3",
                           "dc_material_passes.c": "O2", "dc_xbox_pvr.c": "O2", "xbox_textures.c": "O2"}
        if args.renderer_opt:
            RENDERER_LEVELS = {unit: args.renderer_opt for unit in RENDERER_UNITS}
        for setting in args.renderer_unit_opt:
            unit, _, level = setting.partition("=")
            if unit not in RENDERER_UNITS or level not in ("O3", "O2", "Os"):
                sys.exit(f"--renderer-unit-opt {setting}: a renderer unit ({', '.join(sorted(RENDERER_UNITS))}) "
                         "and O3, O2 or Os")
            RENDERER_LEVELS[unit] = level
        # (the perf overlay and its QR code, for size: only a --perf-overlay
        # build has their code, and the image has little room)
        SIZE_OPTIMISED_UNITS = {"dc_qr.c", "dc_perf_overlay.c", "dc_bench.c", "dc_bug_report.c", "dc_bug_report_game.c"}

        cold_units = set()
        if args.cold_os:
            cold_units = {line.strip() for line in (ROOT / "dreamcast/cold_units.txt").read_text().splitlines()
                          if line.strip() and not line.startswith("#")}

        # (phase P: the units the arcs profile covers, and the profile's copy beside each object, where
        # -fbranch-probabilities looks for it: dreamcast/profile/ mirrors obj/)
        pgo_dir = (args.pgo_profile or ROOT / "dreamcast/profile").resolve()
        if args.pgo_layout and not pgo_dir.is_dir():
            sys.exit(f"--pgo-layout: no profile at {pgo_dir} (dreamcast/tools/pgo_profile.py makes it)")
        if args.pgo_layout or args.profile_generate:
            n.rule("pgo_profile", command="cp $in $out", description="PGO PROFILE $out")
        pgo_units = {"game": 0, "platform": 0, "profiled": 0}

        def pgo_class(source: Path, group: str, base: Path) -> str | None:
            if group == "game":
                return "game"
            if group == "platform" and base == DC_DIR and source.suffix == ".c" and source.name != "dc_profile_dump.c":
                return "platform"
            return None

        # (phase LTO: the units' and the link's flags; each unit keeps its own -O level and floating-point options
        # as per-function options in the object)
        lto_flags = (f"-flto -flto-partition={args.lto}" + (" -fipa-pta" if args.ipa_pta else "")) if args.lto else ""

        lto_excluded = set(filter(None, args.lto_exclude.split(",")))
        if "HALO_DC_PROBE_CLB" in args.probe_define:
            # (PROBE, phase CLB: the probe's object out of LTO, so that the game's LTO object is unchanged)
            lto_excluded.add("dc_clb_probe.c")
        if "HALO_DC_PROBE_N133" in args.probe_define:
            # (PROBE, phase N133: its interrupt and block wraps out of LTO, called from KOS's objects)
            lto_excluded.add("dc_n133_probe.c")
        if "renderer" in lto_excluded:
            lto_excluded |= RENDERER_UNITS
        if args.bug_report:
            # (phase BR1: its wraps of KOS's panic and malloc, and its interrupt handlers, out of LTO, as N133's)
            lto_excluded.add("dc_bug_report.c")

        def add(source: Path, cflags: str, group: str, base: Path) -> None:
            obj = Path("obj") / group / source.relative_to(base).with_suffix(".o")
            pgo_implicit = []
            unit_class = pgo_class(source, group, base) if source.suffix == ".c" else None
            if args.profile_generate and unit_class:
                cflags += " -fprofile-arcs -fprofile-update=single -fprofile-info-section"
                pgo_units[unit_class] += 1
            if unit_class and args.align_functions:
                # (phase N202: hot entries on I-cache lines; recorded per function, so LTO's link keeps it)
                cflags += f" -falign-functions={args.align_functions}"
            if unit_class and args.align_loops:
                cflags += f" -falign-loops={args.align_loops}"
            if args.pgo_layout and unit_class and (unit_class == "game" or args.pgo_layout == "all"):
                # (-fbranch-probabilities, not -fprofile-use: the layout alone. A function no window ran goes to
                # .text.unlikely.NAME (the linker script's cold tail), and in each function the blocks never run are
                # placed after the rest (-freorder-blocks, on at -O2). Not -freorder-blocks-and-partition: GCC 15.2's SH
                # backend then puts constant pools in the other partition's section (pcrel too far, negative offset:
                # 70 units, 2,069 loads, 2026-11-10). A function whose code changed since the profile keeps today's
                # layout: coverage-mismatch a warning)
                cflags += (" -fbranch-probabilities -fprofile-correction "
                           "-Wno-missing-profile -Wno-error=coverage-mismatch")
                pgo_units[unit_class] += 1
                profile = pgo_dir / obj.relative_to("obj").with_suffix(".gcda")
                copy = obj.with_suffix(".gcda")
                if profile.exists():
                    n.build(str(copy), "pgo_profile", str(profile))
                    pgo_implicit.append(str(copy))
                    pgo_units["profiled"] += 1
                else:
                    (build_dir / copy).unlink(missing_ok=True)
            if cold_units and source.name not in RENDERER_UNITS and \
                    ("dreamcast/" if base == DC_DIR else "") + source.relative_to(base).as_posix() in cold_units:
                cflags += " -Os"
            if source.name in RENDERER_UNITS:
                cflags += f" -{RENDERER_LEVELS[source.name]} -ffast-math -ffp-contract=fast -fno-math-errno"
            if source.name in SIZE_OPTIMISED_UNITS:
                cflags += " -Os"
            if args.lto and group in ("game", "opence", "platform") and source.suffix == ".c" and not (
                    args.network_mp and group == "platform" and source.name in LTO_NET_PLATFORM) and not (
                    base == opence and source.relative_to(opence).as_posix() in
                    LTO_WRAP_DEFINERS + (LTO_NET_DEFINERS if args.network_mp else ())) and \
                    source.name not in lto_excluded and group not in lto_excluded:
                cflags += " " + lto_flags
            if base == opence and source.relative_to(opence).as_posix() == "source/memory/data.c":
                # (the unit that defines datum_get: the port's data.h
                # inlines it everywhere else)
                cflags += " -DHALO_DC_DATA_UNIT"
            if group == "game" and base == opence and any(
                    source.relative_to(opence).as_posix().startswith(directory + "/")
                    for directory in SIZE_OPTIMISED_GAME_DIRECTORIES
                    if not (args.game_o2 and directory in FRAME_GAME_DIRECTORIES)) and \
                    source.relative_to(opence).as_posix() not in FRAME_GAME_UNITS:
                cflags += " -Os"
            if group == "game" and base == opence and source.relative_to(opence).as_posix() in FRAME_GAME_UNITS:
                cflags += " -fno-math-errno"
            # every unit depends on all of dreamcast/include: a header added
            # there shadows OpenCE's, which no unit's depfile names yet
            # (phase PGP: a unit is named to the compiler relative to the build directory, as rq() does its headers;
            # the build id, generated in the build directory, is its own ninja output and keeps its name)
            n.build(str(obj), "cc", str(source) if source.is_relative_to(build_dir) else rq(source).strip("'"),
                    implicit=["halo_msvc_semantics.h", "dc_config_defaults.inc", *dc_headers, *pgo_implicit],
                    variables={"cflags": cflags})
            objects.append(str(obj))

        for source in game_sources():
            cflags = game_cflags
            if source.relative_to(opence).as_posix() == "source/shell/shell_xbox.c":
                # the game's main thread is dc_main.c's, with a larger stack
                cflags += " -Dmain=halo_game_main"
            # (phase REL: cheats.c keeps the network client's enforcement and drops the rest, collision_usage.c and interface.c their tables)
            if args.release_cut and source.relative_to(opence).as_posix() in ("source/game/cheats.c",
                                                                               "source/physics/collision_usage.c",
                                                                               "source/interface/interface.c"):
                cflags += " -DHALO_DC_RELEASE_CUT=1"
            add(source, cflags, "game", opence)
        for source in sorted((opence / config["game_sources"]).glob("*.c")):
            if source.name == "network_test.c" and network_test_out:
                continue
            if source.name not in DC_EXCLUDED_GAME_UNITS and (args.network or source.name not in DC_NETWORK_GAME_UNITS or
                                                              (args.network_mp and source.name in DC_NETWORK_MP_GAME_UNITS)):
                add(source, game_cflags, "game", opence)
        for name in OPENCE_PLATFORM_UNITS:
            add(opence / "port/linux/src" / name, opence_platform_cflags, "opence", opence)
        # OpenCE's units of the C library's side (posix_*.c: no XDK headers),
        # on KOS's flags as the Dreamcast's own KOS units
        for name in OPENCE_POSIX_UNITS:
            # (_GNU_SOURCE: newlib's *at() calls; UTIME_OMIT: newlib has it
            # only for Cygwin and RTEMS, and the call is dc_posix.c's)
            add(opence / "port/linux/src" / name,
                platform_cflags + " -D_GNU_SOURCE -D_POSIX_PRIORITY_SCHEDULING -DUTIME_OMIT=-1L -w",
                "opence", opence)
        for source in sorted((musl_dir / "src").glob("*.c")):
            add(source, musl_cflags, "opence", opence)
        # OpenCE's zlib, prefixed (zlib_prefixed.h), as tools/linux_build.py
        # builds it: the D3D8 units' screenshots and the game's inflation
        zlib_dir = opence / "port/third_party/zlib"
        zlib_cflags = " ".join([*map(shlex.quote, ABI_FLAGS), "-std=gnu11", "-w", "-DZ_PREFIX",
                                "-Dz_errmsg=z_port_errmsg", f"-I{rq(zlib_dir)}"])
        for name in ("adler32.c", "crc32.c", "inffast.c", "inflate.c", "inftrees.c", "uncompr.c", "zutil.c"):
            add(zlib_dir / name, zlib_cflags, "opence", opence)
        # dc_xbox_*.c implement Xbox APIs, against the XDK stand-ins as
        # OpenCE's platform units are; the rest are KOS code. The native
        # rasterizer paths' game side (dc_xbox_native.c) reads the game's tag
        # structures and calls its rasterizer: it is built as the game's units
        # are, which have the XDK stand-ins too
        for source in sorted((DC_DIR / "src").glob("*.c")):
            if source.name == "dc_malloc_trace.c" and not args.trace_malloc:
                continue
            # (phase CM1's census: in a --campaign-census build only, so every other image is unchanged)
            if source.name == "dc_campaign_census.c" and not args.campaign_census:
                continue
            # (the project plan section 4's first heap safeguard, 2026-11-16: a heap block refused is a strict failure; every
            # build but a release cut. A traced build's own wrappers call its report, without its wrappers)
            if source.name == "dc_heap_strict.c":
                if not args.release_cut:
                    add(source, platform_cflags + (" -DHALO_DC_HEAP_STRICT_REPORT_ONLY=1" if args.trace_malloc else ""),
                        "platform", DC_DIR)
                continue
            if source.name == "dc_profile_dump.c":
                # (DEVELOPMENT, phase P: the profile's dump, only in a --profile-generate build, not instrumented)
                if args.profile_generate:
                    add(source, platform_cflags + f" -DHALO_DC_PROFILE_GENERATE=1 "
                        f"-DHALO_DC_PROFILE_DUMP_FRAME={args.profile_dump_frame}" +
                        (f" -DHALO_DC_PROFILE_START_FRAME={args.profile_start_frame}" if args.profile_start_frame
                         else ""), "platform", DC_DIR)
                continue
            if source.name == "dc_watch_vblank.c" and not args.watch_vblank:
                continue
            if source.name == "dc_clb_probe.c" and os.environ.get("HALO_DC_CLB_WATCH"):
                # (PROBE, phase CLB: the watched address, &input_globals.update_event_handle in this image, read from
                # a first build's halo.elf; the probe's unit is out of LTO, so the game's code does not change)
                add(source, platform_cflags + f" -DCLB_WATCH={os.environ['HALO_DC_CLB_WATCH']}UL", "platform", DC_DIR)
                continue
            if source.name == "dc_tag_tail_watch.c" and not args.tag_tail_watch:
                continue
            if source.name == "dc_tag_tail.c" and not args.tag_tail_arena:
                continue
            # (phase OP1: the one program's modes, its network section and its restart; KOS's side)
            if source.name == "dc_one_program.c" and not args.one_program:
                continue
            # (phase BR1: the bug report, only with --bug-report; its game side reads the game's structures)
            if source.name in ("dc_bug_report.c", "dc_bug_report_game.c"):
                if args.bug_report:
                    add(source, game_cflags if source.name == "dc_bug_report_game.c" else platform_cflags, "platform",
                        DC_DIR)
                continue
            # (task SPP: PPP over the serial port, only with --serial-ppp)
            if source.name == "dc_serial_ppp.c" and not args.serial_ppp:
                continue
            # (phase VMU: the screens' units, only in the builds that write a screen; the scores' game side reads the game's
            # structures)
            if source.name == "dc_vmu_profiler.c":
                if args.vmu_profiler or args.vmu_profiler_ab:
                    add(source, platform_cflags + f" -I{rq(DC_DIR / 'third_party/vmu-profiler')}", "platform", DC_DIR)
                continue
            if source.name in ("dc_vmu_scores.c", "dc_vmu_scores_game.c"):
                if args.vmu_scores or args.vmu_scores_ab:
                    add(source, game_cflags if source.name == "dc_vmu_scores_game.c" else platform_cflags, "platform",
                        DC_DIR)
                continue
            if source.name == "dc_vmu_screen.c":
                if args.vmu_profiler or args.vmu_profiler_ab or args.vmu_scores or args.vmu_scores_ab:
                    add(source, platform_cflags, "platform", DC_DIR)
                continue
            if source.name == "dc_sh4zam.c":
                # (C11: SH4ZAM's headers are not C89's, which the game's are)
                if args.sh4zam:
                    add(source, platform_cflags + f" -I{rq(args.sh4zam_dir.resolve() / 'include')}" +
                        (f" -DHALO_DC_SH4ZAM_COPY_THRESHOLD={args.sh4zam_copy_threshold}"
                         if args.sh4zam_copy_threshold != 256 else "") +
                        (f" -DHALO_DC_SH4ZAM_MEMSET_THRESHOLD={args.sh4zam_memset_threshold}"
                         if args.sh4zam_memset_threshold != 256 else ""), "platform", DC_DIR)
                continue
            if source.name == "dc_n152_probe.c":
                # PROBE (phase N152): SH4ZAM's headers for its approximate window only
                add(source, platform_cflags + (f" -I{rq(args.sh4zam_dir.resolve() / 'include')}"
                                               if "HALO_DC_PROBE_N152_APPROX" in args.probe_define else ""),
                    "platform", DC_DIR)
                continue
            # the netcode's stand-ins (DC_NETWORK_GAME_UNITS), against the
            # game's headers as its units are
            if source.name == "dc_network_distributed.c":
                if not args.network:
                    add(source, game_cflags + (" -DHALO_DC_NETWORK_TEST_OUT=1" if network_test_out else ""), "platform",
                        DC_DIR)
                continue
            # (the sockets: KOS's in the network disc, its Winsock on the XDK's headers and its sockets on
            # KOS's; the stub's elsewhere)
            # (--menu-start: dc_loopback_net.c's sockets in place of dc_xbox_net.c's none)
            if source.name == "dc_loopback_net.c":
                if args.menu_start:
                    add(source, opence_platform_cflags, "platform", DC_DIR)
                continue
            if source.name in ("dc_xbox_net.c", "dc_kos_net.c", "dc_kos_sockets.c", "dc_kos_net_stubs.c"):
                if source.name == "dc_xbox_net.c" and args.menu_start:
                    continue
                if (source.name != "dc_xbox_net.c") == args.network_mp:
                    # (the stubs of the KOS network's unused parts: --kos-net-stock leaves them out, KOS's own are linked)
                    if source.name == "dc_kos_net_stubs.c" and (args.kos_net_stock or args.no_kos_net_stubs):
                        continue
                    # (LAN M3: the W5500 switches reach only the two units that read them)
                    w5500_cflags = (" -DHALO_DC_W5500_ONLY=1" if args.w5500_only else "") + \
                        (" -DHALO_DC_W5500_POLL=1" if args.w5500_poll else "")
                    add(source, platform_cflags + w5500_cflags if source.name in ("dc_kos_sockets.c", "dc_kos_net_stubs.c") else
                        opence_platform_cflags + w5500_cflags, "platform", DC_DIR)
                continue
            # the other disc's units' stand-ins (DISC_GAME_UNITS), likewise
            if source.name in DISC_STAND_INS.values():
                if disc and source.name == DISC_STAND_INS[disc]:
                    add(source, game_cflags, "platform", DC_DIR)
                continue
            # (phase REL: the stand-ins of what --release-cut leaves out, DC_RELEASE_CUT_GAME_UNITS; no code without it)
            if source.name in ("dc_release_stubs.c", "dc_release_kos.c"):
                if args.release_cut:
                    add(source, game_cflags + ("" if args.keep_terminal else " -DHALO_DC_TERMINAL_OUT=1")
                        if source.name == "dc_release_stubs.c" else platform_cflags,
                        "platform", DC_DIR)
                continue
            # (and the debug units' in every build: DC_DEBUG_GAME_UNITS)
            if source.name == "dc_debug_units.c":
                add(source, game_cflags, "platform", DC_DIR)
                continue
            # (the native HUD, unless --no-native-hud; it reads the game's HUD structures)
            if source.name == "dc_native_hud.c":
                if not args.no_native_hud:
                    add(source, game_cflags, "platform", DC_DIR)
                continue
            # (phase FPH's state digest: the game's headers; no code without --fp-hide-check)
            if source.name == "dc_fp_hide_check.c":
                if args.fp_hide_check:
                    add(source, game_cflags, "platform", DC_DIR)
                continue
            # (the bench's test player in a vehicle: --test-vehicle)
            if source.name in ("dc_game_test.c", "dc_tick_census.c", "dc_campaign_census.c", "dc_resting.c", "dc_despawn.c", "dc_camo_pose.c",
                               "dc_vehicle_pose.c", "dc_kinds_probe.c", "dc_n135_probe.c", "dc_input_vehicle.c"):
                add(source, game_cflags, "platform", DC_DIR)
                continue
            # (the vertex floor's sets, found by the game's tags: --vertex-floor)
            # (phase N24's visibility kernel: the game's structures and render state)
            if source.name == "dc_visibility.c":
                add(source, game_cflags, "platform", DC_DIR)
                continue
            # (phase NF-P's native preparation: the game's structures, objects and render state; no code without
            # --native-prep)
            if source.name == "dc_native_prep.c":
                add(source, game_cflags, "platform", DC_DIR)
                continue
            # (N44's hidden transparent pieces: the game's structures, collision and render state; only in its builds)
            if source.name == "dc_transparent_hidden.c":
                if any((args.transparent_hidden, args.transparent_hidden_count, args.transparent_hidden_ab,
                        args.transparent_hidden_check, args.transparent_hidden_parity)):
                    add(source, game_cflags, "platform", DC_DIR)
                continue
            if source.name == "dc_vertex_floor_tags.c":
                add(source, game_cflags, "platform", DC_DIR)
                continue
            # (phase N42's retained decals: the game's headers; no code without --native-decals or its A/B)
            if source.name == "dc_decals.c":
                if args.native_decals or args.native_decals_ab:
                    add(source, game_cflags, "platform", DC_DIR)
                continue
            if source.name == "dc_xbox_native.c":
                add(source, game_cflags + (" -DHALO_DC_NO_NATIVE_MODELS=1" if args.no_native_models else "") +
                    (" -DHALO_DC_NO_NATIVE_ENVIRONMENT=1" if args.no_native_environment else "") +
                    (" -DHALO_DC_NO_NATIVE_TRANSPARENT=1" if args.no_native_transparent else ""),
                    "platform", DC_DIR)
                continue
            cflags = opence_platform_cflags if source.name.startswith("dc_xbox_") else platform_cflags
            # (phase REL: the bench keeps its frame timing, which the VMU's frame rate reads, and leaves out the route)
            if source.name == "dc_bench.c" and args.release_cut:
                cflags += " -DHALO_DC_RELEASE_CUT=1"
                # (phase OP3: and not the interval's lines, counters and prints either)
                cflags += " -DHALO_DC_BENCH_LINE_OUT=1" if not args.keep_bench_line else ""
            if source.name == "dc_xbox_input.c" and args.no_input:
                cflags += " -DHALO_DC_NO_INPUT=1"
            if source.name in ("dc_xbox_input.c", "dc_maple.c") and args.log_input:
                cflags += " -DHALO_DC_LOG_INPUT=1"
            # the VMU's saves are deflated by the game's own zlib (1.1.3, the
            # one with deflate), against its header
            if source.name in ("dc_save_vmu.c", "dc_hv.c"):
                cflags += f" -I{rq(opence / 'source/memory/zlib')}"
            add(source, cflags, "platform", DC_DIR)
        # (KOS's vmufs.c with one fix, dreamcast/third_party/kos-vmufs: in every build, the saves read the VMU with it)
        add(DC_DIR / "third_party/kos-vmufs/vmufs.c", platform_cflags + (" -DHALO_DC_VMUFS_UNFIXED=1" if args.vmufs_unfixed else ""),
            "platform", DC_DIR)
        # (Falco Girgis's vmu-profiler, vendored: only in the dev builds that have the profiler)
        if args.vmu_profiler or args.vmu_profiler_ab:
            add(DC_DIR / "third_party/vmu-profiler/vmu_profiler.c", platform_cflags +
                f" -I{rq(DC_DIR / 'third_party/vmu-profiler')}", "platform", DC_DIR)
        # (the vertex floor's loops, hand-written: only in its build)
        if args.vertex_floor:
            add(DC_DIR / "src/dc_vertex_floor_sh4.S", platform_cflags, "platform", DC_DIR)
        # (the floor kernels' loops: only in their builds)
        if not args.no_floor_kernels or args.floor_kernels_ab:
            add(DC_DIR / "src/dc_floor_kernel_sh4.S", platform_cflags, "platform", DC_DIR)
        # (FKS's scheduled emission: only in its builds)
        if args.fk_scheduled or args.fk_scheduled_check:
            add(DC_DIR / "src/dc_floor_kernel_scheduled_sh4.S", platform_cflags, "platform", DC_DIR)
        # (K1's fused body: only in its builds)
        if args.transparent_fused or args.transparent_fused_ab:
            add(DC_DIR / "src/dc_transparent_kernel_sh4.S", platform_cflags, "platform", DC_DIR)
        # (N44's structure entry of it: only in its builds)
        if any((args.native_transparent_structure, args.native_transparent_structure_ab,
                args.native_transparent_structure_check, args.native_transparent_structure_parity)):
            add(DC_DIR / "src/dc_transparent_structure_sh4.S", platform_cflags, "platform", DC_DIR)
        # (the planar fog's kernel: only in its builds)
        if args.fog_kernel or args.fog_kernel_ab:
            add(DC_DIR / "src/dc_fog_kernel_sh4.S", platform_cflags, "platform", DC_DIR)
        if args.fog_kernel_pipelined or args.fog_kernel_pipelined_check or args.fog_kernel_pipelined_ab:
            add(DC_DIR / "src/dc_fog_kernel_pipelined_sh4.S", platform_cflags, "platform", DC_DIR)
        # (the tick kernels' loops: only in their builds)
        if args.tick_kernels or args.tick_kernels_ab or args.matrix_unrolled or args.matrix_unrolled_ab:
            add(DC_DIR / "src/dc_node_kernel_sh4.S", platform_cflags, "platform", DC_DIR)
        # (small-wins RX-E's kernel: only in its builds)
        if args.native_multiply_unrolled or args.rx_ab:
            add(DC_DIR / "src/dc_native_multiply_sh4.S", platform_cflags, "platform", DC_DIR)
        # (PROBE, phase N146's CK: the collision ray walk's descent, only in its probe builds)
        if args.collision_descent or args.collision_descent_check or \
                any(name.startswith("HALO_DC_PROBE_N146_CK") or name == "HALO_DC_PROBE_SW1" for name in args.probe_define):
            add(DC_DIR / "src/dc_bsp_kernel_sh4.S", platform_cflags, "platform", DC_DIR)
        # (VH's links and hulls: only in its builds)
        if args.portal_hulls_kernel or args.portal_kernel_ab:
            add(DC_DIR / "src/dc_visibility_sh4.S", platform_cflags, "platform", DC_DIR)

        # (the game's vertex programs are not in the console build since
        # phase 3, the project plan D1: the native paths do each material type's vertex
        # work; gen_vertex_programs.py and test_vertex_programs.py keep them
        # as host tools, against tools/host/nv2a_device.c's interpreter)

        # the build's commit and bench scene (write_build_id), looked at every
        # build: "always" is never there, so the step always runs; restat keeps
        # the program from relinking unless the commit changed
        n.build("always", "phony")
        n.rule("build_id", command=f"$python {q(Path(__file__).resolve())} --write-build-id $out" +
                                   (f" --bench-scene {shlex.quote(args.bench_scene)}" if args.bench_scene else ""),
               description="BUILD ID $out", restat=True)
        build_id = build_dir / "gen/dc_build_id.c"
        n.build(str(build_id), "build_id", implicit=["always"])
        add(build_id, platform_cflags, "platform", build_dir)

        if args.watch_vblank:
            # KOS's vblank.o with its handler list linkable (dc_watch_vblank.c)
            n.rule("kos_vblank_global", command=f"cd $out_dir && {q(Path(kos['KOS_CC_BASE']) / 'bin' / (kos['KOS_CC_PREFIX'] + '-ar'))} x "
                   f"{q(Path(kos['KOS_BASE']) / 'lib/dreamcast/libkallisti.a')} vblank.o && "
                   f"{q(Path(kos['KOS_CC_BASE']) / 'bin' / (kos['KOS_CC_PREFIX'] + '-objcopy'))} --globalize-symbol=_vblhnds vblank.o vblank_global.o",
                   description="KOS VBLANK GLOBAL")
            n.build("kos_diag/vblank_global.o", "kos_vblank_global", variables={"out_dir": q(build_dir / "kos_diag")})
            objects.append("kos_diag/vblank_global.o")
        # every program's KOS heap ends at the fixed regions at the top of RAM (phase DISC2,
        # dreamcast/tools/kos/mm-fixed-top.patch): KOS's mm.c copied from $KOS_BASE, patched and compiled as KOS
        # compiles it, linked ahead of libkallisti.a, whose own is then not pulled; the shared KOS is not changed
        kos_mm_unit = "kernel/mm/mm.c"
        kos_mm_patch = DC_DIR / "tools/kos/mm-fixed-top.patch"
        n.rule("kos_mm_source",
               command=f"rm -rf kos_mm && mkdir -p kos_mm/{Path(kos_mm_unit).parent} && "
                       f"cp {q(Path(kos['KOS_BASE']) / kos_mm_unit)} kos_mm/{kos_mm_unit} && "
                       f"patch -s -p1 -d kos_mm < {q(kos_mm_patch)}",
               description="KOS MM (mm-fixed-top.patch)")
        n.build(f"kos_mm/{kos_mm_unit}", "kos_mm_source",
                implicit=[str(kos_mm_patch), str(Path(kos["KOS_BASE"]) / kos_mm_unit)])
        # (--one-program: the heap's limit a variable, lowered while a network mode is on: dc_one_program.c)
        n.build("obj/kos_mm/mm.o", "cc", f"kos_mm/{kos_mm_unit}",
                variables={"cflags": kos["KOS_CFLAGS"] + " " + kos.get("KOS_CSTD", "") +
                           (" -DHALO_DC_HEAP_LIMIT_VARIABLE=1" if args.one_program else "")})
        objects.append("obj/kos_mm/mm.o")
        if args.network_mp and not args.kos_net_stock:
            # the network disc's KOS network, leaner with an adapter (dreamcast/tools/kos/net-lean.patch): the two
            # KOS units copied from $KOS_BASE, patched and compiled as KOS compiles them, linked ahead of
            # libkallisti.a, whose own are then not pulled; the shared KOS is not changed
            kos_lean_units = ("kernel/arch/dreamcast/hardware/network/broadband_adapter.c", "kernel/thread/workqueue.c",
                              "kernel/arch/dreamcast/fs/fs_iso9660.c", "kernel/net/net_tcp.c", "kernel/net/net_dhcp.c")
            kos_lean_patch = DC_DIR / "tools/kos/net-lean.patch"
            n.rule("kos_lean_sources",
                   command="rm -rf kos_net_lean && " +
                           " && ".join(f"mkdir -p kos_net_lean/{Path(unit).parent} && "
                                       f"cp {q(Path(kos['KOS_BASE']) / unit)} kos_net_lean/{unit}" for unit in kos_lean_units) +
                           f" && patch -s -p1 -d kos_net_lean < {q(kos_lean_patch)}",
                   description="KOS NET LEAN (net-lean.patch)")
            n.build([f"kos_net_lean/{unit}" for unit in kos_lean_units], "kos_lean_sources",
                    implicit=[str(kos_lean_patch)] + [str(Path(kos["KOS_BASE"]) / unit) for unit in kos_lean_units])
            for unit in kos_lean_units:
                obj = f"obj/kos_net_lean/{Path(unit).stem}.o"
                # (a unit's own directory's headers, as KOS's make finds them: net_tcp.c's net_ipv4.h)
                # (and TCP's resend timeout from the round trip, HALO_TCP_RTO: --no-tcp-rto bisects)
                n.build(obj, "cc", f"kos_net_lean/{unit}",
                        variables={"cflags": kos["KOS_CFLAGS"] + " " + kos.get("KOS_CSTD", "") +
                                   f" -I{q(Path(kos['KOS_BASE']) / Path(unit).parent)}" +
                                   (" -DHALO_TCP_RTO=1" if unit.endswith("net_tcp.c") and not args.no_tcp_rto else "") +
                                   # (and its receive side RFC 9293's, HALO_TCP_RECV: --no-tcp-recv bisects, phase KST)
                                   (" -DHALO_TCP_RECV=1" if unit.endswith("net_tcp.c") and not args.no_tcp_recv else "") +
                                   # (phase ONE-B, item 5: the threads' stacks halved; the receive ring apart, held)
                                   (" -DHALO_NET_STACK_SIZE=8192" if args.net_stacks_8k else "") +
                                   # (task W5: DHCP's wait for a lease 8 s, not KOS's 60: a dead network held the menu)
                                   (" -DHALO_DHCP_WAIT_MS=8000" if unit.endswith("net_dhcp.c") else "") +
                                   (" -DHALO_BBA_RXBSZ=8192" if args.bba_ring_8k else "") +
                                   # (phase OP1: the adapter's two stacks and its ring in .halo_net, not the heap)
                                   (" -DHALO_NET_SECTION=1" if args.one_program else "") +
                                   (" -DHALO_BBA_DMA_THRESHOLD=0x7fffffff"
                                    if unit.endswith("broadband_adapter.c") and not args.bba_dma else "")})
                objects.append(obj)
        if args.serial_ppp:
            # task SPP: KOS's libppp (addons/libppp) for PPP over the serial port, its units copied from $KOS_BASE,
            # patched (dreamcast/tools/kos/ppp-lean.patch) and compiled as net-lean.patch's are, without KOS's
            # PPP_DEBUG; the shared KOS is not changed (ppp_scif.c and ppp_modem.c not used: dc_serial_ppp.c is the
            # device)
            kos_ppp_units = tuple(f"addons/libppp/{name}" for name in
                                  ("ppp.c", "lcp.c", "ipcp.c", "pap.c", "ppp_internal.h", "fcs.h"))
            kos_ppp_patch = DC_DIR / "tools/kos/ppp-lean.patch"
            n.rule("kos_ppp_sources",
                   command="rm -rf kos_ppp && mkdir -p kos_ppp/addons/libppp && " +
                           " && ".join(f"cp {q(Path(kos['KOS_BASE']) / unit)} kos_ppp/{unit}" for unit in kos_ppp_units) +
                           f" && patch -s -p1 -d kos_ppp < {q(kos_ppp_patch)}",
                   description="KOS PPP (ppp-lean.patch)")
            n.build([f"kos_ppp/{unit}" for unit in kos_ppp_units], "kos_ppp_sources",
                    implicit=[str(kos_ppp_patch)] + [str(Path(kos["KOS_BASE"]) / unit) for unit in kos_ppp_units])
            for unit in kos_ppp_units:
                if not unit.endswith(".c"):
                    continue
                obj = f"obj/kos_ppp/{Path(unit).stem}.o"
                n.build(obj, "cc", f"kos_ppp/{unit}",
                        implicit=[f"kos_ppp/{u}" for u in kos_ppp_units if u.endswith(".h")],
                        variables={"cflags": kos["KOS_CFLAGS"] + " " + kos.get("KOS_CSTD", "") +
                                   f" -I{q(Path(kos['KOS_BASE']) / 'kernel/net')} -DHALO_PPP=1"})
                objects.append(obj)
        # (halo.map: what each unit takes of the image, for measuring it)
        n.build("halo.elf", "link", objects,
                implicit=[str(linker_script), "tag_cache.stamp"],
                variables={"ldflags": kos_ldflags + " -Wl,--allow-multiple-definition -Wl,-Map=halo.map" +
                           (f" {lto_flags}" if args.lto else "") +
                           (" -Wl,--wrap=read" if args.no_cd_dma else "") +
                           # (phase N132B: the display's hold of 30, a flip at least two blanks after the last)
                           (" -Wl,--wrap=pvr_vblank_handler" if args.pacing_hold else "") +
                           # (PROBE, phase N133: every block, KOS's genwait_wait, timed by dc_n133_probe.c)
                           (" -Wl,--wrap=genwait_wait,--wrap=thd_poll" if "HALO_DC_PROBE_N133" in args.probe_define else "") +
                           (" -Wl,--wrap=pvr_begin_queued_render" if args.pvr_table_fog or args.pvr_table_fog_ab
                            else "") +
                           (" -Wl," + ",".join(f"--wrap={name}" for name in PHASE_WRAPPED) if args.phase_timers else "") +
                           (" -Wl," + ",".join(f"--wrap={name}" for name in HUD_CENSUS_WRAPPED) if args.hud_census else "") +
                           (" -Wl," + ",".join(f"--wrap={name}" for name in ITEM_CENSUS_WRAPPED) if args.item_census else "") +
                           (" -Wl," + ",".join(f"--wrap={name}" for name in TICK_CENSUS_WRAPPED) if args.tick_census else "") +
                           (" -Wl," + ",".join(f"--wrap={name}" for name in CAMPAIGN_CENSUS_WRAPPED)
                            if args.campaign_census else "") +
                           (" -Wl,--wrap=mutex_unlock" if args.sample_profile else "") +
                           (" -Wl,--wrap=dc_bench_frame" if args.profile_generate else "") +
                           (" -Wl,--wrap=memset,--wrap=csmemset,--wrap=memcpy,--wrap=csmemcpy" if args.memset_census else "") +
                           (" -Wl,--wrap=lights_preprocess_scene,--wrap=object_get_function_value"
                            if args.fight_skip & 8 else "") +
                           " -Wl,--wrap=structure_visibility_find_objects" +
                           # (the network disc's net line: the netcode's time, dc_kos_net.c)
                           (" -Wl,--wrap=network_distributed_tick,--wrap=network_distributed_handle_message,"
                            "--wrap=network_distributed_handle_stream_message" if args.network_mp else "") +
                           # (phase OP1: the netcode's entry points by the mode, dc_network_distributed.c; and its
                           # cross references, for build.py's check that no other reaches it)
                           (" -Wl," + ",".join(f"--wrap={name}" for name in NET_ENTRY_POINTS) + " -Wl,--cref"
                            if args.one_program else "") +
                           (" -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=memalign,--wrap=free,--wrap=GlobalAlloc,--wrap=debug_malloc,"
                            "--wrap=XPhysicalAlloc,--wrap=D3DDevice_CreateTexture,--wrap=D3DDevice_CreateCubeTexture,"
                            "--wrap=D3DDevice_CreateVertexBuffer,--wrap=D3DDevice_CreateIndexBuffer" if args.trace_malloc else "") +
                           # (phase BR1: KOS's panic through the bug report's crash screen; a release cut's malloc and
                           # memalign through its refusal note)
                           (" -Wl,--wrap=arch_panic" if args.bug_report else "") +
                           (" -Wl,--wrap=malloc,--wrap=memalign" if args.bug_report and args.release_cut and
                            not args.trace_malloc else "") +
                           # (dc_heap_strict.c: a heap block refused is a strict failure, in every build but a release cut)
                           (" -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=memalign,--wrap=debug_malloc,"
                            "--wrap=debug_realloc,--wrap=GlobalAlloc" if not args.trace_malloc and not args.release_cut
                            else ""),
                           # KOS's pthreads are an addon (OpenCE's units use them)
                           "libs": (f"{q(sh4zam_library)} " if args.sh4zam else "") + "-lpthread " + kos["KOS_LIBS"] +
                                   (" -lgcov" if args.profile_generate else "")})
        n.build("game", "phony", [o for o in objects if o.startswith("obj/game/")])
        n.build("halo-stripped.elf", "strip", "halo.elf")
        if args.one_program:
            # (phase OP1: no object reaches the netcode but through its mode wrapper, from the link's --cref)
            n.rule("one_program_check",
                   command=f"python3 -I {q(ROOT / 'dreamcast/tools/one_program_check.py')} halo.map $out",
                   description="ONE PROGRAM CHECK (the netcode's wrappers)")
            n.build("one_program_check.stamp", "one_program_check", "halo.elf",
                    implicit=[str(ROOT / "dreamcast/tools/one_program_check.py")])
        n.default(["halo.elf", "halo-stripped.elf"] + (["one_program_check.stamp"] if args.one_program else []))
    print(f"wrote {build_dir / 'build.ninja'}: {len(objects)} units" +
          (f"; profile-generate: {pgo_units['game']} game and {pgo_units['platform']} dreamcast/src units instrumented, "
           f"fixed regions raised {fixed_raise:#x}" if args.profile_generate else "") +
          (f"; pgo-layout {args.pgo_layout}: {pgo_units['game'] + pgo_units['platform']} units, "
           f"{pgo_units['profiled']} with a profile in {pgo_dir}" if args.pgo_layout else ""))


if __name__ == "__main__":
    main()
