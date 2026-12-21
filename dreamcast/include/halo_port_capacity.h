/*
HALO_PORT_CAPACITY.H (Dreamcast)

Generated from OpenCE's port/linux/include/halo_port_capacity.h: every
capacity is the Xbox's (each OpenCE value is noted beside it), to fit
the Dreamcast's 16 MB. The base addresses are placeholders until the
Dreamcast memory map (the log, the project log, "Milestone 2: the start-up
path and the memory map").

Memory capacity of the native builds (Windows, Linux, Android), sized for the
session limits in halo_port_limits.h, which includes this file. The Xbox
sizes are given in parentheses below.

Every machine in a session must be built with the same values: the
distributed netcode names objects and players by their datum index, the
same on every machine (port/linux/game/network_objects.c tracks
MAXIMUM_TRACKED_OBJECTS = HALO_PORT_MAXIMUM_OBJECTS_PER_MAP objects, and a
client's own objects take the upper half of the object array).
*/

#ifndef __HALO_PORT_CAPACITY_H
#define __HALO_PORT_CAPACITY_H

/* ---------- game state

The Xbox game state is 0x345000 bytes at 0x80061000 and ends where the tag
cache begins (0x803A6000). Cache files are linked to that tag cache address,
so the game state cannot grow in place. The native builds put a 16 MB game
state above the tag cache (which ends at 0x819A6000), inside the Xbox memory
window (0x80000000-0xA0000000, Android's to 0x88000000:
port/linux/src/platform.h) and below everything the window hands out
top-down (texture and sound caches, Direct3D resources).

The CPU part holds about 17.2 MB of pools at the sizes below (the Xbox pools
fill 3,165,260 of its 0x305000 bytes); the GPU part holds only the decal
vertices, as on the Xbox. A change to a pool's size changes the game state's
layout: saved games of builds before it no longer load. */

/* port: the Dreamcast's memory map. The image (code, data, .bss) starts at
0x8C010000. The game state and the tag cache sit at fixed addresses at the top
of the 16 MB, under KOS's 64 KB kernel stack, in the linker script's
.halo_fixed section (dreamcast/build.py), so that converted maps can be linked
to the tag cache's address as Xbox maps are to 0x803A6000. The KOS heap
(texture and sound caches, Direct3D resources, malloc) runs from the image's
end up to the game state: KOS's mm_sbrk stops there (dreamcast/tools/kos/
mm-fixed-top.patch, linked in every program).

  0x8C010000  the image, ends at `end` (the multiplayer disc's near 0x8C3BF000)
     ...      the KOS heap
  0x8C77F000  the game state, 0x32D000       (the tag cache's address - 0x32D000)
  0x8CAAC000  the tag cache, 0x544000         (HALO_DC_FIXED_TOP - its size)
  0x8CFF0000  HALO_DC_FIXED_TOP: KOS's kernel stack, to 0x8D000000

(the addresses shown for a multiplayer map's 0x544000 of tag cache: the largest map's need plus a
64 KB margin since disc 272, phase BD; 0x575000 before, the game state at 0x8C74E000)

The tag cache's address depends only on its size, not on the image's length:
every program built with one tag cache size (the split-screen program, the
network program of build.py --network-mp, the campaign's, the old --network
one) links its maps to the same address, so one set of converted maps serves
them all (the project plan section 1, "One disc, two programs": phase DISC2,
an internal note, 2026-11-13). Code growth no longer
moves the maps' address: each byte of image is one byte less heap, and the
link fails only if the image reaches the game state. Before DISC2 each
program had its own base after its image (the multiplayer disc 0x8C3C8000,
tag cache 0x8C6F5000, the project plan D14; the network disc 0x8C406000; the campaign
0x8C428000), and the heap ran from the tag cache's end to the kernel stack.

The game state is 0x32D000 (the Xbox's 0x345000 less the GPU part's 96 KB
that nothing takes), and the tag cache, HALO_PORT_TAG_CACHE_SIZE, comes
right after it. ui.map alone takes 0x140000 (the header's default); every
multiplayer map trimmed 0x544000 (build.py --tag-cache-size; phase 2's GEOM
blocks, tier B's far geometry: an internal note).

The tag cache holds the largest staged map's tag data and largest BSP as
the converter trims them (make_disc.sh: convert_map's trim plug-in, its
script nodes down to 256 free). The build checks each staged map's trim
report against it and fails the link when one doesn't fit (build.py,
check_tag_cache), naming the size it needs. The texture and sound caches'
sizes below are placeholders, which move to video and sound memory with
the renderer and the sound driver. */
#define HALO_DC_FIXED_TOP 0x8CFF0000 /* 0x8D000000 less KOS's THD_KERNEL_STACK_SIZE, 64 KB */
/* port: DEVELOPMENT (build.py --ram32-layout, which --profile-generate
implies): the fixed regions at the top of Flycast's 32 MB instead, raised by
HALO_DC_FIXED_RAISE bytes (0x1000000), for an instrumented image about twice
as long or the campaign slice's 17.5 MB tag cache (the project plan: 32 MB for
development only); and DIAGNOSTIC (--watch-vblank): lowered by the guard
after the tag cache. make_disc.sh links that build's maps to its tag cache
(its build directory's fixed_raise file). Unset, nothing moves */
#ifdef HALO_DC_FIXED_RAISE
#define HALO_DC_RAISED(value) ((value) + (HALO_DC_FIXED_RAISE))
#else
#define HALO_DC_RAISED(value) (value)
#endif
#define HALO_PORT_TAG_CACHE_BASE_ADDRESS (HALO_DC_RAISED(HALO_DC_FIXED_TOP) - HALO_PORT_TAG_CACHE_SIZE) /* port: Dreamcast, at the top of RAM (Xbox: 0x803A6000) */
#define HALO_PORT_GAME_STATE_BASE_ADDRESS (HALO_PORT_TAG_CACHE_BASE_ADDRESS - HALO_PORT_GAME_STATE_SIZE) /* port: Dreamcast, under the tag cache (Xbox: 0x80061000, OpenCE: 0x81A00000) */
/* the fixed regions' start: the heap's end (mm-fixed-top.patch) */
#define HALO_DC_FIXED_BASE HALO_PORT_GAME_STATE_BASE_ADDRESS
#ifndef HALO_PORT_TAG_CACHE_SIZE /* (the build's --tag-cache-size: build.py) */
#define HALO_PORT_TAG_CACHE_SIZE 0x140000 /* port: Dreamcast, holds ui.map's trimmed tag data and BSP, 0x13650C (Xbox: 0x1600000) */
#endif
#ifdef HALO_DC_CAMPAIGN_POOLS
/* port: (phase CM2, build.py --campaign-pools, the campaign disc only) the campaign's pools sized to its peaks, below: the
game state holds what they hold, and the heap and the tag cache's piece have the rest (the value is the pools' sum and a
margin: the build's game-state check names it if it is short). build.py reads the literal of this name (capacity_value) */
#define HALO_PORT_GAME_STATE_CPU_SIZE HALO_DC_CAMPAIGN_POOLS_GAME_STATE_CPU_SIZE
#define HALO_DC_CAMPAIGN_POOLS_GAME_STATE_CPU_SIZE 0x2A8000
#else
#define HALO_PORT_GAME_STATE_CPU_SIZE 0x305000 /* port: Dreamcast, the Xbox's (OpenCE: 0x13C0000) */
#endif
/* port: the GPU part holds only the decal vertices, and they take 0x28000 of
it: rasterizer_xbox_decals.c's cache of 2,560 pages of 64 bytes, the Xbox's
(game_state_gpu_malloc asserts that it fits). The other 96 KB went to the
heap, which a 16 MB console's larger multiplayer maps need (an internal note,
"Every multiplayer map on 16 MB"). A game state saved before this is 96 KB
longer and no longer loads. */
#define HALO_PORT_GAME_STATE_GPU_SIZE 0x28000 /* port: Dreamcast, the decal vertices' (Xbox and OpenCE: 0x40000) */
#define HALO_PORT_GAME_STATE_SIZE (HALO_PORT_GAME_STATE_CPU_SIZE+HALO_PORT_GAME_STATE_GPU_SIZE)

/* ---------- textures

The texture cache holds the textures being drawn in 16 KB pages, 22 MB of
them on the Xbox, which Xbox maps were made to fit. Halo Custom Edition maps
were made for Halo PC, which has no such bound: a texture that does not fit
is drawn as the default one ("YOU GOT STABBED" in debug.txt; Elite_Alpha_Siege
did at 22 MB), and a frame of bigass_v3 draws more than 64 MB (DamnationCE's
measurement). The desktop builds' cache is 256 MB, half their 512 MB memory
window (port/linux/src/platform.h), whose pages are backed as they are used.
Android's window is 128 MB, as the web build's, and its cache the Xbox's. */

#define HALO_PORT_TEXTURE_CACHE_PAGE_COUNT 0x10 /* port: Dreamcast, 256 KB of the PVR's video memory: the Xbox texels of bitmaps the map's container (maps/<map>.dcm) lacks, converted as they load. The container's bitmaps are PVR textures the device loads itself, and need none (dc_xbox_pvr.c) (Xbox: 0x580; 0xC0, 3 MB, before the container) */
#define HALO_PORT_TEXTURE_CACHE_SIZE (HALO_PORT_TEXTURE_CACHE_PAGE_COUNT*0x4000) /* (0x1600000) */

/* ---------- sounds

The sound cache holds the sounds being played in 4 KB pages, 4 MB of them on
the Xbox. Halo Custom Edition maps' sounds, converted when they load
(port/linux/game/custom_edition_sounds.c), and those of sound tags loaded
over a map's (loose_sounds.c), are longer than the Xbox maps' and fill it (a
campaign map's dialogue and music did, "SOUND CACHE BLOWN" in debug.txt).
The desktop builds' cache is 16 MB; Android's and the web build's windows keep
the Xbox's. */

#ifdef HALO_DC_SOUND_CACHE_KB
/* port: phase SR (build.py --sound-cache-kb KB): the sound cache sized in KB (a multiple of 4); the rings take what
sound RAM it leaves (dc_aica_sound.c: 16 KB a channel), so each 16 KB more is a channel fewer */
#define HALO_PORT_SOUND_CACHE_SIZE (HALO_DC_SOUND_CACHE_KB * 1024)
#else
#define HALO_PORT_SOUND_CACHE_SIZE 0x100000 /* port: Dreamcast, 1024 KB of the AICA's sound RAM, not main memory (dc_aica_sound.c): 256 KB in main memory blew on bloodgulch ("SOUND CACHE BLOWN"; an internal note, "The campaign's heap"), 512 KB two or three times a vehicle bench (2026-10-19), and 768 KB 10-20 times in 40 s of a four-player fight (N41, 2026-10-30: at most 162 pages (648 KB) held at once by 27 sounds playing, but a 16-page sound found no hole among them) (Xbox: 0x400000) */
#endif

/* ---------- AI

Network co-op adds enemies for its players (port/linux/game/coop_enemies.c):
the actors, and their knowledge of the units about them (props: with many
players, more each), have room for several times a level's own. */

#define HALO_PORT_MAXIMUM_ACTORS 256 /* port: Dreamcast, the Xbox's (OpenCE: 1024) */
#ifdef HALO_DC_CAMPAIGN_POOLS
/* port: (phase CM2) the AI's knowledge of units: b30's landing, 39 actors, held 254 at most; a full pool is an actor not knowing one more unit */
#define HALO_PORT_MAXIMUM_PROPS 512
#else
#define HALO_PORT_MAXIMUM_PROPS 768 /* port: Dreamcast, the Xbox's (OpenCE: 8192) */
#endif
#define HALO_PORT_MAXIMUM_SWARMS 32 /* port: Dreamcast, the Xbox's (OpenCE: 128) */
#define HALO_PORT_MAXIMUM_SWARM_COMPONENTS 256 /* port: Dreamcast, the Xbox's (OpenCE: 1024) */

/* ---------- objects */

#define HALO_PORT_MAXIMUM_OBJECTS_PER_MAP 2048 /* port: Dreamcast, the Xbox's (OpenCE: 8192) */
#define HALO_PORT_OBJECT_MEMORY_POOL_SIZE 0x100000 /* port: Dreamcast, the Xbox's (OpenCE: 0x800000) */
/* each of the two reference lists of every cluster partition (collideable
objects, noncollideable objects, lights) */
#define HALO_PORT_MAXIMUM_CLUSTER_REFERENCES 2048 /* port: Dreamcast, the Xbox's (OpenCE: 8192) */
#define HALO_PORT_MAXIMUM_RENDERED_OBJECTS 256 /* port: Dreamcast, the Xbox's (OpenCE: 1024) */
#define HALO_PORT_MAXIMUM_CACHED_OBJECT_RENDER_STATES 256 /* port: Dreamcast, the Xbox's (OpenCE: 1024) */
/* objects one explosion can damage */
#define HALO_PORT_MAXIMUM_AREA_OF_EFFECT_OBJECTS 64 /* port: Dreamcast, the Xbox's (OpenCE: 256) */
/* script object lists, and the object references they all share. The
lists of a tick's scripts are freed after it (object_list_gc): a Halo PC
map whose scripts test (players) in many places a tick took more than the
Xbox's 48 (coldsnap's), and its game halted */
#define HALO_PORT_MAXIMUM_OBJECT_LISTS_PER_MAP 48 /* port: Dreamcast, the Xbox's (OpenCE: 1024) */
#define HALO_PORT_MAXIMUM_LISTED_OBJECTS_PER_MAP 128 /* port: Dreamcast, the Xbox's (OpenCE: 8192) */
/* widgets (light volumes, antennas, flags, glows, lightning), each made with
its object and kept for its life: an assault rifle's flashlight beam, held or
dropped, and a plasma bolt's light volume; a full pool draws the object
without its widget */
#define HALO_PORT_MAXIMUM_WIDGETS 64 /* port: Dreamcast, the Xbox's (OpenCE: 2048) */
#define HALO_PORT_MAXIMUM_LIGHT_VOLUMES 256 /* port: Dreamcast, the Xbox's (OpenCE: 2048) */

/* ---------- effects, particles, lights and sounds */

#define HALO_PORT_MAXIMUM_EFFECTS 256 /* port: Dreamcast, the Xbox's (OpenCE: 2048) */
#define HALO_PORT_MAXIMUM_EFFECT_LOCATIONS 512 /* port: Dreamcast, the Xbox's (OpenCE: 4096) */
#ifdef HALO_DC_CAMPAIGN_POOLS
/* port: (phase CM2) at most 160 held in a10's cutscene, a10's fight and b30's landing; a full pool spawns no particle */
#define HALO_PORT_MAXIMUM_PARTICLES 512
#else
#define HALO_PORT_MAXIMUM_PARTICLES 1024 /* port: Dreamcast, the Xbox's (OpenCE: 8192) */
#endif
#define HALO_PORT_MAXIMUM_PARTICLE_SYSTEMS 64 /* port: Dreamcast, the Xbox's (OpenCE: 256) */
#define HALO_PORT_MAXIMUM_SYSTEM_PARTICLES 512 /* port: Dreamcast, the Xbox's (OpenCE: 4096) */
#define HALO_PORT_MAXIMUM_CONTRAILS 256 /* port: Dreamcast, the Xbox's (OpenCE: 1024) */
#ifdef HALO_DC_CAMPAIGN_POOLS
/* port: (phase CM2) at most 189 held (b30's landing); a full pool lengthens no trail */
#define HALO_PORT_MAXIMUM_CONTRAIL_POINTS 512
#else
#define HALO_PORT_MAXIMUM_CONTRAIL_POINTS 1024 /* port: Dreamcast, the Xbox's (OpenCE: 8192) */
#endif
#ifdef HALO_DC_CAMPAIGN_POOLS
/* port: (phase CM2) at most 326 held (a10's fight); a full pool lights no further object */
#define HALO_PORT_MAXIMUM_LIGHTS_PER_MAP 512
#else
#define HALO_PORT_MAXIMUM_LIGHTS_PER_MAP 896 /* port: Dreamcast, the Xbox's (OpenCE: 4096) */
#endif
#ifdef HALO_DC_CAMPAIGN_POOLS
/* port: (phase CM2) at most 158 held (a10's cutscene); a full pool starts no further loop */
#define HALO_PORT_MAXIMUM_GAME_LOOPING_SOUNDS 384
#else
#define HALO_PORT_MAXIMUM_GAME_LOOPING_SOUNDS 1024 /* port: Dreamcast, the Xbox's (OpenCE: 4096) */
#endif

/* port: (phase CM2) the pools below the Xbox's own sizes that the game files kept as literals; the campaign's are its
peaks' (an internal note) */
#ifdef HALO_DC_CAMPAIGN_POOLS
#define HALO_PORT_MAXIMUM_DECALS 1024 /* (2048) at most 720 held (b30's landing); the oldest goes when it is full */
#define HALO_PORT_MAXIMUM_HS_THREADS 192 /* (256) a thread for each startup, dormant and continuous script: 178 at most (b40) */
#define HALO_PORT_MAXIMUM_GLOW_PARTICLES 128 /* (512) none held */
#else
#define HALO_PORT_MAXIMUM_DECALS 2048
#define HALO_PORT_MAXIMUM_HS_THREADS 0x100
#define HALO_PORT_MAXIMUM_GLOW_PARTICLES 512
#endif

/* ---------- rasterizer

A frame's transparent geometry groups: each transparent part of a model drawn,
each widget drawn (light volumes, antennas, flags, glows), each batch of
dynamic geometry (particles, contrails), each transparent surface of the
structure. A full pool draws the frame without the
rest ("too many transparent geometry groups" in debug.txt): a b30 co-op game
with eight times the enemies asked for 464 in a frame. Each group is 160
bytes */
#define HALO_PORT_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS 384 /* port: Dreamcast, the Xbox's (OpenCE: 2048) */

#endif /* __HALO_PORT_CAPACITY_H */
