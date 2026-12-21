/*
RENDER_OBJECTS.C

symbols in this file:
0017A740 00a0:
	_object_get_render_bounding_sphere (0000)
0017A7E0 0040:
	_render_objects_initialize (0000)
0017A820 0010:
	_render_objects_initialize_for_new_map (0000)
0017A830 0020:
	_render_objects_dispose_from_old_map (0000)
0017A850 0010:
	_render_objects_dispose (0000)
0017A860 0070:
	_code_0017a860 (0000)
0017A8D0 00b0:
	_code_0017a8d0 (0000)
0017A980 0060:
	_code_0017a980 (0000)
0017A9E0 0480:
	_code_0017a9e0 (0000)
0017AE60 00a0:
	_code_0017ae60 (0000)
0017AF00 00d0:
	_code_0017af00 (0000)
0017AFD0 00b0:
	_code_0017afd0 (0000)
0017B080 0100:
	_code_0017b080 (0000)
0017B180 0060:
	_code_0017b180 (0000)
0017B1E0 02d0:
	_code_0017b1e0 (0000)
0017B4B0 0320:
	_code_0017b4b0 (0000)
0017B7D0 0130:
	_code_0017b7d0 (0000)
0017B900 0050:
	_object_get_cached_render_lighting (0000)
0017B950 0270:
	_code_0017b950 (0000)
0017BBC0 0030:
	_code_0017bbc0 (0000)
0017BBF0 00c0:
	_render_objects (0000)
0017BCB0 0070:
	_render_object_shadows (0000)
0029FEB0 0016:
	??_C@_0BG@FKOKPMPP@render_object_shadows?$AA@ (0000)
0029FEC8 000f:
	??_C@_0P@LMDLJPAO@render_objects?$AA@ (0000)
0029FED8 001c:
	??_C@_0BM@HFAFBIOC@cached_object_render_states?$AA@ (0000)
0029FEF4 0027:
	??_C@_0CH@NBGGJMPB@c?3?2halo?2SOURCE?2render?2render_obj@ (0000)
0029FF1C 001c:
	??_C@_0BM@GFBNGBOK@cached?5object?5render?5states?$AA@ (0000)
0029FF38 0023:
	??_C@_0CD@FKDHABCL@MAXIMUM_RENDERED_OBJECTS?5exceede@ (0000)
0029FF5C 000c:
	??_C@_0M@EIIDIBKF@inactive?5?$CFs?$AA@ (0000)
0029FF68 0022:
	??_C@_0CC@IDEANNOJ@?$CD?$CD?$CD?5ERROR?5invalid?5modifier?5shade@ (0000)
0029FF8C 000f:
	??_C@_0P@POPICHFJ@data?9?$DOlighting?$AA@ (0000)
0029FF9C 0014:
	??_C@_0BE@MCONOJLA@parent_model_effect?$AA@ (0000)
0029FFB0 0091:
	??_C@_0JB@OHAJFPFN@state?9?$DOlighting?4point_light_indi@ (0000)
002A0044 002f:
	??_C@_0CP@MCHIMIAE@state?9?$DOdesired_lighting?4distant_@ (0000)
002A0074 0004:
	__real@4111745c (0000)
002A0078 0004:
	__real@3e428f5c (0000)
0030D588 0bf8:
	_render_shadows (0000)
004C0078 047e:
	_bss_004c0078 (0000)
	_debug_inactive_objects (047c)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries/errors.h"
#include "cseries/profile.h"
#include "memory/data.h"
#include "math/real_math.h"
#include "bitmaps/bitmaps.h"
#include "render/render.h"
#include "camera/camera_scripting.h"
#include "editor/editor_stubs.h"
#include "rasterizer/rasterizer.h"
#include "render/render_cameras_internal.h"
#include "render/render_debug.h"
#include "objects/objects.h"
#include "objects/object_definitions.h"
#include "objects/object_lights.h"
#include "objects/object_lights_rendering.h"
#include "objects/widgets/widgets.h"
#include "units/units.h"
#include "models/models.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "game/players.h"
#include "interface/first_person_weapons.h"
#include "camera/director.h"
#include "cutscene/cinematics.h"
#include "tag_files/tag_files.h"
#include "saved games/game_state.h"
#include "rasterizer/rasterizer_console_vars.h"
#include "rasterizer/rasterizer_model_types.h"
#include "structures/structures.h" /* port: (lever S, N67: the clusters' count) */
#ifdef HALO_DC_PROBE_N164_CENSUS
#include "dc_n164_probe.h" /* PROBE (phase N164) */
#endif
#if defined(HALO_DC_PROBE_N164_AB) || defined(HALO_DC_PROBE_N164_E)
/* PROBE (phase N164: dc_bench.c's A/B windows set it; _FORCE_xx from the start, the pictures' runs) */
unsigned int dc_n164_flags = 0
#ifdef HALO_DC_PROBE_N164_FORCE_PH
	| 2u
#endif
#ifdef HALO_DC_PROBE_N164_FORCE_PB
	| 4u
#endif
#ifdef HALO_DC_PROBE_N164_FORCE_DE
	| 8u
#endif
	;
#endif
#if defined(HALO_DC_PROBE_N164_AB)
#define N164_UNTESTED_ON (dc_n164_flags & 1u)
#elif defined(HALO_DC_PROBE_N164_NOOCCL)
#define N164_UNTESTED_ON 1
#endif
#if defined(HALO_DC_EQUIPMENT_UNTESTED) || defined(HALO_DC_PROBE_SW1)
/* port: SW2 (N164's D1; build.py --equipment-untested, off): loose equipment (no parent: grenades, powerups) at 3-4 views not
occlusion-tested: drawn, and the depth test hides it where the test would have (the pixels the same; the TA's words not).
Exact in pixels (N164: Flycast, the fight frozen at tick 700, 429 pixels differ, all the frame counter and blood decals).
Console N164: Blood Gulch 4v fight -0.90 (prep -0.57), Carousel +0.05, Sidewinder +0.12 */
#ifdef HALO_DC_PROBE_SW1
#define EQUIPMENT_UNTESTED_ON DC_SW1(DC_SW1_EQUIPMENT_UNTESTED)
#else
#define EQUIPMENT_UNTESTED_ON 1
#endif
#endif
#include "structures/structure_bsp_definitions.h"
#include "structures/cluster_partitions.h"
#include "models/model_definitions.h"
#ifdef HALO_DREAMCAST
#include "dc_bench.h" /* port: (DC_PREP_COUNT, phase N7's probe) */
#else
#define DC_PREP_COUNT(item, amount) ((void)0)
#define DC_PREP_BEGIN(name) ((void)0)
#define DC_PREP_END(item, name) ((void)0)
#endif

/* port: phase N17's object occlusion test (build.py --occlusion; a window of
--occlusion-ab; --occlusion-check only counts, for tools/occlusion_bound.py):
an object found visible by the clusters and the frustum is left out of this
view's draw when rays from the eye to a spread of points of its bounding
sphere all meet the structure's collision surfaces first. the internal notes/
phase-n13-vertex-floor.md, sub-task 2's Result: 58% of the characters' and
models' vertices at 4 views are in draws no pixel shows */
#if defined(HALO_DC_OCCLUSION) || defined(HALO_DC_OCCLUSION_AB) || defined(HALO_DC_OCCLUSION_CHECK) || \
	defined(HALO_DC_OCCLUSION_CACHE_AB) || defined(HALO_DC_OCCLUSION_BLOCKERS_AB)
#include "physics/collisions.h"
#include "physics/collision_bsp.h"
#include "scenario/scenario.h"
#include "dc_bench.h"
#include <math.h>
#include <stddef.h>

/* port: phase S (build.py --lean-small, off; --lean-small-ab its A/B windows; --lean-small-check its TA digest, on
in odd frames): a plain object's draw by a short path (render_object_lean, models.c's render_model_lean,
dc_xbox_native.c's dc_native_model_lean); an internal note */
#if (defined(HALO_DC_LEAN_SMALL) || defined(HALO_DC_LEAN_SMALL_AB) || defined(HALO_DC_LEAN_SMALL_CHECK) || \
	defined(HALO_DC_LEAN_SMALL_PARITY)) && \
	defined(HALO_DC_MODEL_PARTS_COMPILED)
#define LEAN_SMALL_BUILT 1
int dc_lean_small_on(void); /* (dc_xbox_native.c) */
#ifdef HALO_DC_LEAN_SMALL_CHECK
void dc_lean_small_check_frame(void); /* (dc_xbox_native.c: the check's digest a frame) */
#endif
#define LEAN_SMALL_ON dc_lean_small_on()
#endif
/* port: phase G2B's U (build.py --lean-units, off; --lean-units-check its TA digest
with S's, both on in odd frames; an internal note, an internal note section 5):
render_object_list draws an object's own model by S's short path (models.c's render_model_lean_effect) where the
effect it would pass render_model is none and its modifier shader none or at rest: a player without camouflage, a
vehicle, the weapon a player holds, a rider; its widgets and children after it as before */
#if (defined(HALO_DC_LEAN_UNITS) || defined(HALO_DC_LEAN_UNITS_CHECK)) && \
	defined(LEAN_SMALL_BUILT)
#define LEAN_UNITS_BUILT 1
#if defined(HALO_DC_PROBE_VL)
/* (PROBE VL: U by the A/B program's window, dc_bench.h) */
#define LEAN_UNITS_ON DC_VL(DC_VL_UNITS)
#elif defined(HALO_DC_LEAN_UNITS_CHECK)
/* (the check: S's digest a frame (its 'leandigest:' lines, on= the frame's parity), S held on in every frame, U on in
odd frames: what differs between the two kinds of frame is U's alone) */
extern volatile unsigned long halo_dc_frames_presented; /* (dc_bench.c: the frames shown) */
#undef LEAN_SMALL_ON
#define LEAN_SMALL_ON 1
#define LEAN_UNITS_ON ((halo_dc_frames_presented & 1) != 0)
static void lean_units_check_frame(void);
#else
#define LEAN_UNITS_ON 1
#endif
#endif
/* port: phase VL's FV1 and FV3 (build.py --far-antenna-cut, --far-transparent-cut; on by default, the project plan D279; tier 2;
an internal note): the size in pixels in this view of the object being drawn, read by antenna_render
(FV1: under 40 px not drawn) and render_model_transparent_parts (FV3: a vehicle's transparent parts under 20 px not
drawn); REAL_MAX outside the draw */
#ifdef HALO_DC_FAR_ANTENNA_CUT
real halo_dc_far_antenna_pixels = REAL_MAX;
#endif
#ifdef HALO_DC_FAR_TRANSPARENT_CUT
real halo_dc_far_vehicle_pixels = REAL_MAX;
#endif
#ifdef HALO_DC_SMALL_GLASS_PASS
/* port: phase SGP (build.py --small-glass-pass): 1 while the draw is of an object under 32 px in this view that is no device
(machine, control, light fixture: the lamp beams stay) and no first person; the transparent submit notes it in its group
(rasterizer_xbox_models.c), the group's draw takes it as one flat pass (dc_native_small_glass_draw) */
int halo_dc_small_glass;
/* (the pass's start-up mode, build.py --small-glass-start: 1 on, 0 not applied, 2 on with a shield-type part not drawn: one binary, the
console A/B's windows' sides run the same code, so the link's layout does not read as a speed (N95)) */
#ifdef HALO_DC_SMALL_GLASS_START
volatile int halo_dc_small_glass_mode = HALO_DC_SMALL_GLASS_START; /* (volatile: a link-time constant would fold one mode's code away) */
#endif
#define SGP_PIXELS 32.0f
#define SGP_SMALL(object, pixels) (halo_dc_small_glass_mode && !object_is_first_person_camera(object_index) && (pixels) < SGP_PIXELS && \
	(object)->object.type != _object_type_machine && (object)->object.type != _object_type_control && \
	(object)->object.type != _object_type_light_fixture)
#endif
#ifdef HALO_DC_FLH2V_START
/* port: (build.py --flh2v-start N, dc_bench.h DC_FLH_MIN_VIEWS) FLH at 2 views: 1 on, 0 off; one binary for the console A/B's sides */
volatile int halo_dc_flh2v_mode = HALO_DC_FLH2V_START;
#endif
/* port: phase SB (build.py --static-merge; below, before process_rendered_objects_lean) */
#if (defined(HALO_DC_STATIC_MERGE) || defined(HALO_DC_STATIC_MERGE_PARITY) || defined(HALO_DC_STATIC_MERGE_AB)) && \
	defined(LEAN_SMALL_BUILT)
#define SB_BUILT 1
static void sb_forget(void);
#endif
#ifdef HALO_DC_STATIC_MERGE_CHECK
/* port: (phase SB's check, build.py --static-merge-check: the merge on in odd frames) a frame's TA words from one
frame's first object draw to the next's, told then ('sbdigest:'): the other senders' in order, the floor passes' and
the triangles' without their order (dc_pvr.c). A freeze scene's frames are the same picture: on and off, the same */
extern volatile unsigned long halo_dc_frames_presented; /* (dc_bench.c) */
#include <stdint.h>
extern unsigned long dc_pvr_digest_on, dc_pvr_digest_words, dc_pvr_digest_unordered_units;
extern uint32_t dc_pvr_digest, dc_pvr_digest_unordered_sum;
extern int dc_pvr_digest_unordered, dc_pvr_digest_unit_dump;

static void sb_check_frame(
	void)
{
	static unsigned long frame = ~0UL;
	unsigned long now = halo_dc_frames_presented;

	if (now != frame)
	{
		if (frame != ~0UL)
		{
			printf("sbdigest: frame=%lu on=%lu ordered=%08lx unordered=%08lx units=%lu words=%lu\n", frame, frame & 1,
				(unsigned long)dc_pvr_digest, (unsigned long)dc_pvr_digest_unordered_sum, dc_pvr_digest_unordered_units,
				dc_pvr_digest_words);
		}
		dc_pvr_digest = 2166136261u;
		dc_pvr_digest_words = 0;
		dc_pvr_digest_unordered_sum = 0;
		dc_pvr_digest_unordered_units = 0;
		frame = now;
		dc_pvr_digest_unit_dump = now == 430 || now == 431;
	}
	dc_pvr_digest_unordered = 1;
	dc_pvr_digest_on = 1;
}
#endif
#include <stdio.h>
#include <stdlib.h>
#if defined(HALO_DC_TAG_TAIL_ARENA) && defined(HALO_DC_ONE_PROGRAM)
/* port: (phase TB) the occlusion tables, freed with the map in the one program, in the map's arena (dc_tag_tail.c) */
#include "dc_tag_tail.h"
#define OCCLUSION_TABLE_MALLOC(size) dc_map_malloc(size)
#define OCCLUSION_TABLE_FREE(pointer) dc_map_free(pointer)
#else
#define OCCLUSION_TABLE_MALLOC(size) malloc(size)
#define OCCLUSION_TABLE_FREE(pointer) free(pointer)
#endif
#define OCCLUSION_BUILT 1
#if defined(HALO_DC_OCCLUSION) || defined(HALO_DC_OCCLUSION_CHECK) || defined(HALO_DC_OCCLUSION_CACHE_AB) || defined(HALO_DC_OCCLUSION_BLOCKERS_AB)
#define OCCLUSION_ON 1
#else
#define OCCLUSION_ON DC_AB2(DC_AB2_OCCLUSION)
#endif
/* (--occlusion-large: objects up to a radius of 2.5, and the samples spaced by the object's projected size) */
#if defined(HALO_DC_OCCLUSION_LARGE)
#define OCCLUSION_LARGE 1
#elif defined(HALO_DC_OCCLUSION_LARGE_AB)
#define OCCLUSION_LARGE DC_AB2(DC_AB2_OCCLUSION_LARGE)
#else
#define OCCLUSION_LARGE 0
#endif
/* port: (--occlusion-large-objects, phase OT, an internal note) with --occlusion-large,
objects up to a radius of 10, not 2.5: a big tree's sphere (Sidewinder's pines, 7.7 and 6.68) or a vehicle's with its
riders. Such an object is sampled by the grid of its disc (OCCLUSION_BIG_GRID_MAXIMUM a side, not 7) and is hidden
only when every sample's ray is blocked, as D23's rule is */
#if defined(HALO_DC_OCCLUSION_LARGE_OBJECTS_AB)
#define OCCLUSION_LARGE_OBJECTS DC_AB3(DC_AB3_OCCLUSION_LARGE_OBJECTS)
#elif defined(HALO_DC_OCCLUSION_LARGE_OBJECTS)
#define OCCLUSION_LARGE_OBJECTS 1
#else
#define OCCLUSION_LARGE_OBJECTS 0
#endif
#if defined(HALO_DC_OCCLUSION_LARGE_OBJECTS_AB) || defined(HALO_DC_OCCLUSION_LARGE_OBJECTS)
#define OCCLUSION_LARGE_OBJECTS_BUILT 1
#endif
/* port: (--occlusion-merged-spheres, phase OTA, an internal note) an object whose sphere passes the
radius cap only with its children merged in (a vehicle with its turret and riders) is tested as the parts it is made
of: its own sphere without the children, then each child (with its own children) as an object of its own, each by
D23's samples and slots, and it is hidden only when every part is. A child a hidden parent does not draw (a rider, a
turret) is judged by the same test it has standing alone, so the cover rule holds part by part */
#if defined(HALO_DC_OCCLUSION_MERGED_SPHERES_AB)
#define OCCLUSION_MERGED_SPHERES DC_AB3(DC_AB3_OCCLUSION_MERGED_SPHERES)
#elif defined(HALO_DC_OCCLUSION_MERGED_SPHERES)
#define OCCLUSION_MERGED_SPHERES 1
#else
#define OCCLUSION_MERGED_SPHERES 0
#endif
/* (the grid's side at most for an object over 2.5: 7 is the 31 samples the smaller ones have; 9 gives 51, 11 gives 83;
the slots' sample tables grow to fit) */
#ifndef HALO_DC_OCCLUSION_BIG_GRID
#define HALO_DC_OCCLUSION_BIG_GRID 7
#endif
/* port: (phase OG, build.py --occlusion-grid-64; the A/B program's window --occlusion-grid-64-ab) the grid table at 64
slots a view, not 16 (N151: Carousel's 4-view fight evicts 15 objects a frame from 16, each evicted object's next test
casting every sample's ray again; the sizes that fit are an exact count of 31 samples at the default grid of 7 and 34 at 8).
Its memory trimmed, so that 64 slots cost what 32 did: a grid slot's blockers are 16-bit (0xffff for none: a surface
index of 0xffff or more is not kept, and costs its sample a ray, never a different answer), and 38 samples, not 48.
The A/B build allocates the 64 slots in both windows and the trimmed slots, and the window off uses the first 16 */
#if defined(HALO_DC_OCCLUSION_GRID_64) || defined(HALO_DC_OCCLUSION_GRID_64_AB) || defined(HALO_DC_PROBE_OGL)
#define OCCLUSION_GRID_TRIM_BUILT 1
#endif
#if defined(OCCLUSION_GRID_TRIM_BUILT) && (!defined(OCCLUSION_LARGE_OBJECTS_BUILT) || HALO_DC_OCCLUSION_BIG_GRID <= 8)
#define OCCLUSION_GRID_SAMPLES_ALLOCATED 38
#elif !defined(OCCLUSION_LARGE_OBJECTS_BUILT) || HALO_DC_OCCLUSION_BIG_GRID <= 8
#define OCCLUSION_GRID_SAMPLES_ALLOCATED 48
#elif HALO_DC_OCCLUSION_BIG_GRID == 9
#define OCCLUSION_GRID_SAMPLES_ALLOCATED 52
#elif HALO_DC_OCCLUSION_BIG_GRID == 10
#define OCCLUSION_GRID_SAMPLES_ALLOCATED 64
#elif HALO_DC_OCCLUSION_BIG_GRID == 11
#define OCCLUSION_GRID_SAMPLES_ALLOCATED 84
#else
#error "HALO_DC_OCCLUSION_BIG_GRID: 4 to 11"
#endif
/* (--occlusion-cache, N17's second part: the slot cache holds a game's objects, N31's find: with 64 slots
direct-mapped a capture-the-flag game's 31-33 objects a view evict each other and each hidden one's eviction
casts its ten rays again. HALO_DC_OCCLUSION_CACHE_SLOTS slots a view in sets of HALO_DC_OCCLUSION_CACHE_WAYS,
the victim of a full set a seen object before a hidden one, then the longest unused) */
#ifndef HALO_DC_OCCLUSION_CACHE_SLOTS
#define HALO_DC_OCCLUSION_CACHE_SLOTS 128
#endif
#ifndef HALO_DC_OCCLUSION_CACHE_WAYS
#define HALO_DC_OCCLUSION_CACHE_WAYS 4
#endif
#if defined(HALO_DC_OCCLUSION_CACHE)
#define OCCLUSION_CACHE 1
#elif defined(HALO_DC_OCCLUSION_CACHE_AB)
#define OCCLUSION_CACHE DC_AB3(DC_AB3_OCCLUSION_CACHE)
#else
#define OCCLUSION_CACHE 0
#endif
#if defined(HALO_DC_OCCLUSION_CACHE) || defined(HALO_DC_OCCLUSION_CACHE_AB)
#define OCCLUSION_CACHE_BUILT 1
#endif
/* (--occlusion-blockers, N17's blocker checks: a cached blocker is tested from a kept copy of its plane and polygon,
collision_bsp.c, the same answers; --occlusion-blockers-check runs both and reports a difference) */
#if defined(HALO_DC_OCCLUSION_BLOCKERS) || defined(HALO_DC_OCCLUSION_BLOCKERS_CHECK)
#define OCCLUSION_BLOCKERS 1
#elif defined(HALO_DC_OCCLUSION_BLOCKERS_AB)
#define OCCLUSION_BLOCKERS DC_AB3(DC_AB3_OCCLUSION_BLOCKERS)
#else
#define OCCLUSION_BLOCKERS 0
#endif
/* (--occlusion-batch, N57's G1a and G1b: a sample whose kept blocker fails tries the object's other known
blockers, and the surfaces sharing an edge with them, before the ray that finds a blocker it already had; the
bsp and a blocker's compact copy looked up once for an object's samples. The verdict is the ray's:
--occlusion-batch-check casts the ray behind every shortcut and reports a difference) */
#if defined(HALO_DC_OCCLUSION_BATCH) || defined(HALO_DC_OCCLUSION_BATCH_CHECK)
#define OCCLUSION_BATCH 1
#define OCCLUSION_BATCH_BUILT 1
#elif defined(HALO_DC_SMALL_WINS_7_AB)
#define OCCLUSION_BATCH DC_AB3(DC_AB3_OCCLUSION_BATCH)
#define OCCLUSION_BATCH_BUILT 1
#else
#define OCCLUSION_BATCH 0
#endif
/* (--occlusion-still, N94's H0, an internal note: a hidden object's full test repeats itself while
the view's eye, the object's merged sphere and its sample count are bit for bit those of its last full test, as its
kept blockers have not changed since; the verdict is then kept without its samples. --occlusion-still-check tests a
kept verdict in full too and reports a difference) */
#if defined(HALO_DC_OCCLUSION_STILL) || defined(HALO_DC_OCCLUSION_STILL_CHECK)
#define OCCLUSION_STILL 1
#define OCCLUSION_STILL_BUILT 1
#elif defined(HALO_DC_OCCLUSION_STILL_AB)
#define OCCLUSION_STILL DC_AB3(DC_AB3_OCCLUSION_STILL)
#define OCCLUSION_STILL_BUILT 1
#else
#define OCCLUSION_STILL 0
#endif
#endif

/* port: lever S (phase N67, an internal note; build.py --scenery-records, a window of
--scenery-records-ab, --scenery-records-check, --scenery-records-parity): the static scenery found from lists made once
a map and drawn without the game's work for an object that has not changed, its node matrices kept. The check build
finds them both ways and compares; it draws the game's way */
#if defined(HALO_DC_SCENERY_RECORDS) || defined(HALO_DC_SCENERY_RECORDS_AB) || defined(HALO_DC_SCENERY_RECORDS_CHECK) || \
	defined(HALO_DC_SCENERY_RECORDS_PARITY)
#define SCENERY_BUILT 1
#if defined(HALO_DC_SCENERY_RECORDS) || defined(HALO_DC_SCENERY_RECORDS_CHECK)
#define SCENERY_ON 1
#elif defined(HALO_DC_SCENERY_RECORDS_AB)
#define SCENERY_ON (DC_AB3(DC_AB3_SCENERY_RECORDS) != 0)
#else
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
#define SCENERY_ON ((halo_dc_frames_presented & 1) != 0)
#endif
#ifdef HALO_DC_SCENERY_RECORDS_CHECK
#define SCENERY_CHECK 1
#else
#define SCENERY_CHECK 0
#endif
#endif

/* ---------- constants */

enum
{
	/* the native builds' larger render state cache (halo_port_capacity.h) */
	MAXIMUM_CACHED_OBJECT_RENDER_STATES = HALO_PORT_MAXIMUM_CACHED_OBJECT_RENDER_STATES,
	NUMBER_OF_SHADOW_VOLUME_PLANES = 6,
	MAXIMUM_OBJECT_RENDER_STATE_AGE = 1000,
	OBJECT_RENDER_STATE_LARGE_INTERVAL = 3,
	OBJECT_RENDER_STATE_SMALL_INTERVAL = 10,
};

enum
{
	_render_model_effect_type_none = 0,
	_render_model_effect_type_active_camouflage,
	_render_model_effect_type_modifier,
};

enum
{
	_render_model_shadow_bit = 1,
	_render_model_no_planar_fog_bit,
};

enum
{
	_render_planar_fog_mode_normal = 1,
};

#define OBJECT_RENDER_STATE_LARGE_PIXELS 400.f
#define OBJECT_RENDER_STATE_SMALL_PIXELS 100.f

#define OBJECT_SHADOW_MINIMUM_PIXELS 30.f
#define OBJECT_SHADOW_MINIMUM_DARKNESS 0.19f

#define OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA 0.03f
#define OBJECT_LIGHTING_MAXIMUM_SHADOW_VECTOR_DELTA 0.012f

/* ---------- macros */

#define object_render_state_get(index) \
	((struct object_render_state *)datum_get(cached_object_render_states, (index)))

/* ---------- structures */

struct object_render_data
{
	long object_index;
	struct render_lighting *lighting;
	boolean shadow;
	boolean no_planar_fog;
	word pad;
	real_matrix4x3 shadow_matrix;
	real shadow_bounding_radius;
	long unused44;
};

struct object_render_state
{
	struct datum_header header;
	long object_index;
	long refresh_frame_index;
	long render_scene_index;
	long render_frame_index;
	struct render_lighting lighting;
	struct render_lighting desired_lighting;
	real level_of_detail_pixels;
};

struct render_object_globals
{
	short rendered_object_count;
	word pad;
	long rendered_object_indices[MAXIMUM_RENDERED_OBJECTS];
};

typedef char render_model_effect_size_assert[
	sizeof(struct render_model_effect) == 0x28 ? 1 : -1];
typedef char object_render_data_size_assert[
	sizeof(struct object_render_data) == 0x48 ? 1 : -1];
typedef char object_render_state_size_assert[
	sizeof(struct object_render_state) == 0x100 ? 1 : -1];
/* the native builds render up to MAXIMUM_RENDERED_OBJECTS (objects.h) */
typedef char render_object_globals_size_assert[
	sizeof(struct render_object_globals) == 4 + MAXIMUM_RENDERED_OBJECTS * sizeof(long) ? 1 : -1];

/* port: the scenery cull (build.py --scenery-cull; a window of --scenery-cull-ab; --scenery-cull-list says each type
and leaves everything drawn). The user, 2026-11-03: far scenery culled is fine as long as it comes back as the player
approaches, and an object that can be used as cover must always be drawn, because an enemy behind it would otherwise be
seen. A see-through object (bushes, grass) hides no one, whatever its size. So each scenery type is classed once a map:
PROTECTED when it is opaque (or solid) and its bounding sphere is HALO_DC_SCENERY_CULL_COVER world units across or more
(a crouching biped is about 0.3 wide); CULLABLE otherwise. A cullable object is left out of a view's rendered objects
(before the occlusion test, which it saves too) while its sphere is under HALO_DC_SCENERY_CULL_PIXELS across, and drawn
again from 1.3 times that: the state is kept for each view. Gameplay does not read what is drawn */
#if defined(HALO_DC_SCENERY_CULL) || defined(HALO_DC_SCENERY_CULL_AB) || defined(HALO_DC_SCENERY_CULL_LIST)
#include <stdio.h>
#define SCENERY_CULL_BUILT 1
#if defined(HALO_DC_SCENERY_CULL)
#define SCENERY_CULL_ON 1
#elif defined(HALO_DC_SCENERY_CULL_AB)
#define SCENERY_CULL_ON (DC_AB3(DC_AB3_SCENERY_CULL) != 0)
#else
#define SCENERY_CULL_ON 0
#endif
#ifndef HALO_DC_SCENERY_CULL_PIXELS
#define HALO_DC_SCENERY_CULL_PIXELS 60.0f
#endif
#ifndef HALO_DC_SCENERY_CULL_COVER
#define HALO_DC_SCENERY_CULL_COVER 0.30f
#endif
#define SCENERY_CULL_RETURN_FACTOR 1.3f
#define SCENERY_CULL_TYPES 160
#define SCENERY_CULL_VIEWS 4
#define SCENERY_CULL_OBJECTS 4096
#define SCENERY_SEE_THROUGH_PERCENT 85
#define SCENERY_TREE_DIAMETER 2.0f /* (a see-through object with an opaque part this big or bigger is a tree) */
enum
{
	_scenery_cull_unknown = 0,
	_scenery_cull_protected,
	_scenery_cull_cullable
};
static struct
{
	long definition;
	unsigned char klass;
} scenery_cull_types[SCENERY_CULL_TYPES];
static short scenery_cull_type_count;
static unsigned char scenery_cull_state[SCENERY_CULL_VIEWS][SCENERY_CULL_OBJECTS / 8];
static boolean scenery_cull_listed;
static unsigned long scenery_cull_views, scenery_cull_considered, scenery_cull_culled, scenery_cull_protected_seen;
static void scenery_cull_forget(
	void);
#endif

/* ---------- prototypes */

#ifdef SCENERY_BUILT
static void scenery_forget(void); /* port: (lever S) */
#endif
static boolean object_is_first_person_camera(
	long object_index);
static void find_rendered_objects(
	void);
static real object_get_level_of_detail_pixels(
	long object_index);
static void render_object_list(
	struct object_render_data *data,
	struct render_model_effect const *parent_model_effect,
	long object_index);
static void interpolate_real_rgb_color(
	union real_rgb_color *color,
	union real_rgb_color const *desired_color,
	real maximum_delta);
static void interpolate_real_argb_color(
	union real_argb_color *color,
	union real_argb_color const *desired_color,
	real maximum_delta);
static void interpolate_normal(
	real_vector3d *normal,
	real_vector3d const *desired_normal,
	real maximum_delta);
static boolean render_object_shadow_begin(
	struct object_render_data *data,
	real level_of_detail);
static void shadow_volume_plane_pair(
	real_vector3d const *normal,
	real_point3d const *point,
	real_plane3d *plane,
	real_plane3d *opposite_plane);
static void render_object_shadow_end(
	struct object_render_data *data);
static void object_render_state_refresh(
	long render_state_index,
	long object_index,
	real level_of_detail_pixels,
	boolean rebuild);
static long object_get_cached_render_state(
	long object_index,
	real level_of_detail_pixels);
static void render_object(
	struct object_render_data *data);
static void process_rendered_objects(
	struct object_render_data *data);

short structure_visibility_find_objects(
	long *object_indices,
	short maximum_object_count,
	long (*get_first_object_function)(long *reference_index, short cluster_index),
	long (*get_next_object_function)(long *reference_index),
	void (*get_bounding_sphere_function)(long object_index, real_point3d *center, real *radius),
	boolean (*unmarked_function)(long object_index),
	boolean (*mark_function)(long object_index));
#if defined(HALO_DC_OBJECTS_WALKED_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
void structure_visibility_find_objects_kept(
	const struct cluster_partition *partition); /* port: (--objects-walked-once) */
#endif

extern boolean debug_objects;
extern short debug_rasterizer_light_count;

/* ---------- globals */

boolean render_shadows = TRUE;

static struct profile_section render_objects_section =
	{ "render_objects", NONE, TRUE };
static struct profile_section render_object_shadows_section =
	{ "render_object_shadows", NONE, TRUE };

struct data_array *cached_object_render_states;

static struct render_object_globals render_object_globals = { 0 };

boolean debug_inactive_objects = FALSE;

static boolean reported_rendered_object_overflow = FALSE;

#ifdef OCCLUSION_BUILT
/* port: the object occlusion test (above). A ray is blocked when it meets a
structure surface facing the eye before it reaches the point: surfaces
flagged invisible (collision-only walls), breakable (glass) or two-sided
(fences, grates) are looked through. An object is hidden only when every
sample ray is blocked: its centre first (one ray ends the test for most
visible objects), the nearest point of its sphere, then the sphere's rim at
the centre's depth, four points on it and four between.

A ray through the collision tree costs about 10,000 cycles, so each view
keeps, for each object it found hidden, the surface that blocked each
sample: the next frame checks that surface against the new ray (a plane and
a polygon, about 300 cycles), and casts a ray only for a sample whose
surface no longer blocks it. An object last seen is tested one frame in
four (late to hide, never late to show: a hidden object is checked in full
every frame) */
enum
{
	OCCLUSION_SAMPLES = 10,        /* an object that is small on the screen */
	OCCLUSION_SMALL_SAMPLES = 21,  /* a small object's, when the ten are blocked by more than one surface (see below) */
	OCCLUSION_GRID_SAMPLES = OCCLUSION_GRID_SAMPLES_ALLOCATED, /* at most, one that is large: a grid of the sphere's disc */
	OCCLUSION_SLOTS = 64,          /* a view's, direct-mapped (the cache off) */
	/* port: PROBE (phase N151's OG, build.py --probe-define HALO_DC_PROBE_N151_GRID32 or _GRID64; never a play
	build): the grid table's slots a view (16: Carousel's 4-view fight evicts 15 a frame, and each evicted object's
	next test casts every sample's ray again) */
#if defined(HALO_DC_PROBE_N151_GRID64) || defined(HALO_DC_OCCLUSION_GRID_64) || defined(HALO_DC_OCCLUSION_GRID_64_AB) || defined(HALO_DC_PROBE_OGL)
	OCCLUSION_GRID_SLOTS = 64,
#elif defined(HALO_DC_PROBE_N151_GRID32)
	OCCLUSION_GRID_SLOTS = 32,
#else
	OCCLUSION_GRID_SLOTS = 16,
#endif
#ifdef OCCLUSION_CACHE_BUILT
	OCCLUSION_CACHE_SLOTS = HALO_DC_OCCLUSION_CACHE_SLOTS,
	OCCLUSION_CACHE_WAYS = HALO_DC_OCCLUSION_CACHE_WAYS,
	OCCLUSION_SLOTS_ALLOCATED = OCCLUSION_CACHE_SLOTS > OCCLUSION_SLOTS ? OCCLUSION_CACHE_SLOTS : OCCLUSION_SLOTS,
#else
	OCCLUSION_SLOTS_ALLOCATED = OCCLUSION_SLOTS,
#endif
	/* port: 1 on the network disc, which plays at 1 view (the project plan section 1,
	2026-11-03): a split screen's other views would share the first's slots
	(LAN M1: 45 KB of heap) */
#if defined(HALO_DC_NETWORK_MP) && !defined(HALO_DC_ONE_PROGRAM) /* (the one program: by views, below) */
	OCCLUSION_VIEWS = 1,
#else
	OCCLUSION_VIEWS = 4,
#endif
	OCCLUSION_VISIBLE_INTERVAL = 4,
	OCCLUSION_GRID_MINIMUM = 4,    /* the grid's side at least, and at most */
	OCCLUSION_GRID_MAXIMUM = 7,
};
/* (a small object (a weapon, a grenade, a flag) blocked by two surfaces or more may be seen between them: a slit the
ten samples pass either side of, as a sniper rifle in slayer (the check build's dense grid found it). The first
ten blocked by one surface cannot: a polygon is convex, and so is its shadow of the disc. With two or more, eleven
more: eight between the rim's, three inside) */
/* port: (build.py --occlusion-eight; the A/B program's window --small-wins-22-ab: small-wins step 22, O2) a seen
object retested one frame in eight, not four. A seen object is drawn whatever the retest finds, and a hidden one
(an object found blocked) is retested every frame; so the longer interval only draws an object that has just
become hidden for up to four frames more, and the depth test takes its pixels as before */
#if defined(HALO_DC_SMALL_WINS_22_AB)
#define OCCLUSION_VISIBLE_INTERVAL_NOW (DC_AB3(DC_AB3_OCCLUSION_EIGHT) ? 2 * OCCLUSION_VISIBLE_INTERVAL : OCCLUSION_VISIBLE_INTERVAL)
#elif defined(HALO_DC_OCCLUSION_EIGHT)
#define OCCLUSION_VISIBLE_INTERVAL_NOW (2 * OCCLUSION_VISIBLE_INTERVAL)
#else
#define OCCLUSION_VISIBLE_INTERVAL_NOW OCCLUSION_VISIBLE_INTERVAL
#endif
#define OCCLUSION_SMALL_RADIUS 1.f
#define OCCLUSION_MAXIMUM_RADIUS 2.f
#define OCCLUSION_LARGE_RADIUS 2.5f
/* --occlusion-large-objects: the cap, and the grid's side at most over OCCLUSION_LARGE_RADIUS */
#define OCCLUSION_BIG_RADIUS 10.f
#define OCCLUSION_BIG_GRID_MAXIMUM HALO_DC_OCCLUSION_BIG_GRID
/* --occlusion-large: a ray for about every 6 pixels of the object's sphere across the view */
#define OCCLUSION_GRID_PIXELS 6.f

static const unsigned long occlusion_flags =
	FLAG(_collision_test_front_facing_surfaces_bit) | FLAG(_collision_test_structure_bit) |
	FLAG(_collision_test_ignore_two_sided_surfaces_bit) | FLAG(_collision_test_ignore_invisible_surfaces_bit) |
	FLAG(_collision_test_ignore_breakable_surfaces_bit);

/* (a slot holds the surfaces that blocked an object's samples: tables of them, for the small objects and
for those sampled in a grid, are allocated when the first view is tested) */
struct occlusion_slot
{
	long object_index;
	long hidden;
	long last; /* the frame it was last used (the cache's victim) */
#ifdef OCCLUSION_STILL_BUILT
	/* port: (N94 H0) the eye, sphere and sample count of its last full test, as bits; a count of -1 matches
	nothing */
	unsigned long still_key[7];
	long still_count;
#endif
	long blockers[];
};

/* a frame's counts, and the draws the check build's verdict is read at (the
patched Flycast reads dc_occlusion_verdict at each audited draw) */
struct occlusion_stats
{
	unsigned long objects, tested, hidden, rays, checks;
	unsigned long evictions, extended;
	unsigned long long ticks;
#ifdef HALO_DC_OCCLUSION_STATS
	/* (phase N57's sizing: what a ray that found a blocker would have found from the object's other blockers, or
	their neighbours, first) */
	unsigned long rays_hit, hit_known, hit_neighbour;
#endif
};
struct occlusion_stats dc_occlusion_stats;
#if defined(HALO_DC_OCCLUSION_STATS) || defined(OCCLUSION_BATCH_BUILT)
static long occlusion_known[24];
static short occlusion_known_count;
#ifdef OCCLUSION_BATCH_BUILT
static struct collision_bsp const *occlusion_bsp;
static struct compact_blocker const *occlusion_entry;
static long occlusion_entry_index = NONE;
#endif

static void occlusion_known_add(
	long surface_index)
{
	short k;

	for (k = 0; k < occlusion_known_count && occlusion_known[k] != surface_index; k++);
	if (k == occlusion_known_count && occlusion_known_count < 24)
	{
		occlusion_known[occlusion_known_count++] = surface_index;
	}
}
#endif
volatile unsigned long dc_occlusion_verdict;
/* why the test kept an object drawn (the check build's verdict word carries it, tools/occlusion_kept_hidden.py) */
enum
{
	_occlusion_reason_ray = 1,       /* tested: a sample ray got through */
	_occlusion_reason_own_radius,    /* the object's own sphere is over the radius cap */
	_occlusion_reason_merged_radius, /* its sphere with its children's is */
	_occlusion_reason_near,          /* the eye is within twice its radius, or straight above or below it */
	_occlusion_reason_cache,         /* seen last time, not tested this frame */
	_occlusion_reason_skipped,       /* the player's own, a mirror's or a cinematic's view */
};
static unsigned char occlusion_reason;
static unsigned char occlusion_hidden[MAXIMUM_RENDERED_OBJECTS];
static unsigned char *occlusion_tables[2];
#if defined(HALO_DC_ONE_PROGRAM) || defined(HALO_DC_CAMPAIGN_OCCLUSION_VIEWS)
/* port: (the one program, build.py --one-program, phase OP1; the campaign program, phase CM4-V, D-CM4V) the tables for
the game's views, not always 4: made at a map's first test for its local players (the campaign at 1 view takes a
quarter, 78 KB at b30; co-op 2), freed with the map (about 15 KB a view) */
static short occlusion_views;

static short occlusion_views_now(
	void)
{
	if (!occlusion_views)
	{
		short count = local_player_count();

		occlusion_views = count < 1 ? 1 : count > OCCLUSION_VIEWS ? OCCLUSION_VIEWS : count;
	}
	return occlusion_views;
}
#define OCCLUSION_VIEWS_NOW occlusion_views_now()
#else
#define OCCLUSION_VIEWS_NOW OCCLUSION_VIEWS
#endif

#if defined(HALO_DC_OCCLUSION_GRID_64_AB)
/* (the A/B build's window off keeps the first 16 slots in use, whose sets are those of a 16-slot table) */
#define OCCLUSION_GRID_SLOTS_NOW (DC_AB3(DC_AB3_OCCLUSION_GRID_64) ? OCCLUSION_GRID_SLOTS : 16)
#elif defined(HALO_DC_PROBE_OGL)
/* (PROBE OGL: the same, by window, whatever the build's default) */
#define OCCLUSION_GRID_SLOTS_NOW (DC_OGL(DC_OGL_GRID) ? OCCLUSION_GRID_SLOTS : 16)
#else
#define OCCLUSION_GRID_SLOTS_NOW OCCLUSION_GRID_SLOTS
#endif

#ifdef OCCLUSION_GRID_TRIM_BUILT
/* (a grid slot's blockers are 16 bits; 0xffff is none) */
#define OCCLUSION_GRID_BLOCKER_NONE 0xffff
static long occlusion_blocker_get(
	struct occlusion_slot const *slot,
	short sample,
	boolean grid)
{
	if (grid)
	{
		unsigned short blocker = ((unsigned short const *)slot->blockers)[sample];

		return blocker == OCCLUSION_GRID_BLOCKER_NONE ? NONE : (long)blocker;
	}
	return slot->blockers[sample];
}

static void occlusion_blocker_set(
	struct occlusion_slot *slot,
	short sample,
	boolean grid,
	long blocker)
{
	if (grid)
	{
		((unsigned short *)slot->blockers)[sample] =
			(blocker >= 0 && blocker < OCCLUSION_GRID_BLOCKER_NONE) ? (unsigned short)blocker : OCCLUSION_GRID_BLOCKER_NONE;
	}
	else
	{
		slot->blockers[sample] = blocker;
	}
}
#else
#define occlusion_blocker_get(slot, sample, grid) ((slot)->blockers[sample])
#define occlusion_blocker_set(slot, sample, grid, blocker) ((slot)->blockers[sample] = (blocker))
#endif

static struct occlusion_slot *occlusion_slot_get(
	short view,
	long object_index,
	boolean grid)
{
	unsigned long samples = grid ? OCCLUSION_GRID_SAMPLES : OCCLUSION_SMALL_SAMPLES;
	unsigned long allocated = grid ? OCCLUSION_GRID_SLOTS : OCCLUSION_SLOTS_ALLOCATED;
#ifdef OCCLUSION_GRID_TRIM_BUILT
	unsigned long stride = grid ? (sizeof(struct occlusion_slot) + samples * sizeof(short) + 3) & ~3UL :
		sizeof(struct occlusion_slot) + samples * sizeof(long);
#else
	unsigned long stride = sizeof(struct occlusion_slot) + samples * sizeof(long);
#endif
	unsigned char **table = &occlusion_tables[grid ? 1 : 0];
	unsigned char *views;

	if (*table == NULL)
	{
		unsigned long slot, sample;

		*table = (unsigned char *)OCCLUSION_TABLE_MALLOC(stride * allocated * OCCLUSION_VIEWS_NOW);
		if (*table == NULL)
		{
			return NULL;
		}
		for (slot = 0; slot < allocated * OCCLUSION_VIEWS_NOW; slot++)
		{
			struct occlusion_slot *entry = (struct occlusion_slot *)(*table + slot * stride);

			entry->object_index = NONE;
			entry->hidden = FALSE;
			entry->last = 0;
			for (sample = 0; sample < samples; sample++)
			{
				occlusion_blocker_set(entry, sample, grid, NONE);
			}
		}
	}
	views = *table + (unsigned long)view * allocated * stride;

#ifdef OCCLUSION_CACHE_BUILT
	if (OCCLUSION_CACHE)
	{
		unsigned long slots = grid ? OCCLUSION_GRID_SLOTS_NOW : OCCLUSION_CACHE_SLOTS;
#ifdef HALO_DC_PROBE_N151_GRIDFA
		/* port: PROBE (phase N151): the grid table as one set (whether its evictions are its size or its sets) */
		unsigned long ways = grid ? slots : OCCLUSION_CACHE_WAYS;
#else
		unsigned long ways = OCCLUSION_CACHE_WAYS;
#endif
		unsigned long sets = slots / ways;
		struct occlusion_slot *set = (struct occlusion_slot *)(views +
			(((unsigned long)object_index & 0xffff) & (sets - 1)) * ways * stride);
		struct occlusion_slot *victim = NULL;
		unsigned long way, victim_score = 0;

		for (way = 0; way < ways; way++)
		{
			struct occlusion_slot *entry = (struct occlusion_slot *)((unsigned char *)set + way * stride);
			unsigned long score;

			if (entry->object_index == object_index)
			{
				return entry;
			}
			/* (empty first, then a seen object, the longest unused first; a hidden object's ten rays cost most) */
			score = entry->object_index == NONE ? 0xffffffffUL :
				((entry->hidden ? 0UL : 0x80000000UL) | (unsigned long)(render.frame_index - entry->last) >> 1);
			if (victim == NULL || score > victim_score)
			{
				victim = entry;
				victim_score = score;
			}
		}
		return victim;
	}
#endif
	return (struct occlusion_slot *)(views + (object_index & ((grid ? OCCLUSION_GRID_SLOTS_NOW : OCCLUSION_SLOTS) - 1)) * stride);
}

#ifdef HALO_DC_PROBE_N151_COUNT
/* port: PROBE (phase N151): the occlusion slots' evictions and the test's rays by table (0 small, 1 grid) and by
whether the slot was fresh (evicted or new) or kept; printed with collisions.c's census */
unsigned long n151_occlusion[2][4]; /* evictions, fresh tests, rays in fresh tests, rays in kept tests */
static int n151_occlusion_grid, n151_occlusion_fresh;
#endif
#if defined(HALO_DC_PROBE_N159_LOD50)
int dc_n159_lod_state = 2; /* PROBE (N159: the bipeds' factor, below) */
#elif defined(HALO_DC_PROBE_N159_LOD70)
int dc_n159_lod_state = 1;
#elif defined(HALO_DC_PROBE_N159_GALLERY)
int dc_n159_lod_state = 0;
#endif
#if defined(HALO_DC_OCCLUSION_CONE) || defined(HALO_DC_OCCLUSION_CONE_CHECK)
/* port: --occlusion-cone (phase N159, N157's CT): an object found hidden whose kept blockers are one surface, whose
polygon hides the sphere's cone from the eye, is hidden again without its samples (below). _CHECK (with it): the samples
are tried anyway; counts: hidden retests, with one blocker, claimed, claimed but a sample got through */
static boolean occlusion_cone_claimed;
#ifdef HALO_DC_OCCLUSION_CONE_CHECK
static unsigned long occlusion_cone_counts[4];
static long occlusion_cone_told;
#endif
#endif
static boolean occlusion_blocked(
	real_point3d const *eye,
	real_point3d const *point,
	long *blocker)
{
	struct collision_result collision;
	real_vector3d vector;

	/* (a point inside the ground, or on a wall the object stands against,
	is short of the surface it is on) */
	vector.i = (point->x - eye->x) * 0.99f;
	vector.j = (point->y - eye->y) * 0.99f;
	vector.k = (point->z - eye->z) * 0.99f;

	if (*blocker != NONE)
	{
		dc_occlusion_stats.checks++;
		boolean blocks;

#ifdef HALO_DC_OCCLUSION_BLOCKERS_CHECK
		blocks = collision_bsp_blocker_blocks_segment(global_collision_bsp_get(), *blocker, eye, &vector);
		if (blocks != collision_bsp_surface_blocks_segment(global_collision_bsp_get(), *blocker, eye, &vector))
		{
			static unsigned long differences;

			if (differences++ < 8)
			{
				printf("occlusion-blockers: DIFFERENCE surface %ld kept %d original %d\n", *blocker, (int)blocks, (int)!blocks);
				if (differences == 1)
				{
					collision_bsp_blocker_describe(global_collision_bsp_get(), *blocker, eye, &vector);
				}
			}
		}
#elif defined(OCCLUSION_BATCH_BUILT)
		if (OCCLUSION_BATCH && OCCLUSION_BLOCKERS)
		{
			/* (the bsp and the blocker's compact copy looked up once for the object's samples) */
			if (occlusion_entry == NULL || occlusion_entry_index != *blocker)
			{
				occlusion_entry = collision_bsp_blocker_get(occlusion_bsp, *blocker);
				occlusion_entry_index = *blocker;
			}
			blocks = occlusion_entry != NULL ?
				collision_bsp_blocker_entry_blocks_segment(occlusion_bsp, occlusion_entry, *blocker, eye, &vector) :
				collision_bsp_surface_blocks_segment(occlusion_bsp, *blocker, eye, &vector);
		}
		else
		{
			blocks = OCCLUSION_BLOCKERS ?
				collision_bsp_blocker_blocks_segment(global_collision_bsp_get(), *blocker, eye, &vector) :
				collision_bsp_surface_blocks_segment(global_collision_bsp_get(), *blocker, eye, &vector);
		}
#else
		blocks = OCCLUSION_BLOCKERS ?
			collision_bsp_blocker_blocks_segment(global_collision_bsp_get(), *blocker, eye, &vector) :
			collision_bsp_surface_blocks_segment(global_collision_bsp_get(), *blocker, eye, &vector);
#endif
		if (blocks)
		{
#if defined(HALO_DC_OCCLUSION_STATS) || defined(OCCLUSION_BATCH_BUILT)
			occlusion_known_add(*blocker);
#endif
			return TRUE;
		}
	}
#ifdef OCCLUSION_BATCH_BUILT
	if (OCCLUSION_BATCH)
	{
		short k;
		long found = NONE;
		struct collision_bsp const *bsp = occlusion_bsp;

		/* (the object's other blockers, then the surfaces that share an edge with one) */
		for (k = 0; k < occlusion_known_count && found == NONE; k++)
		{
			if (occlusion_known[k] != *blocker && collision_bsp_blocker_blocks_segment(bsp, occlusion_known[k], eye, &vector))
			{
				found = occlusion_known[k];
			}
		}
		for (k = 0; k < occlusion_known_count && found == NONE; k++)
		{
			found = collision_bsp_neighbour_blocks_segment(bsp, occlusion_known[k], eye, &vector);
		}
		if (found != NONE)
		{
#ifdef HALO_DC_OCCLUSION_BATCH_CHECK
			{
				static unsigned long differences;

				if (!(collision_test_vector(occlusion_flags, eye, &vector, NONE, &collision) &&
					collision.type == _collision_result_structure) && differences++ < 8)
				{
					printf("occlusion-batch: DIFFERENCE surface %ld blocks, the ray finds none\n", found);
				}
			}
#endif
			*blocker = found;
			occlusion_known_add(found);
			return TRUE;
		}
	}
#endif
	dc_occlusion_stats.rays++;
#ifdef HALO_DC_PROBE_N151_COUNT
	n151_occlusion[n151_occlusion_grid][n151_occlusion_fresh ? 2 : 3]++;
#endif
	if (collision_test_vector(occlusion_flags, eye, &vector, NONE, &collision) &&
		collision.type == _collision_result_structure)
	{
		*blocker = collision.surface_index;
#if defined(OCCLUSION_BATCH_BUILT) && !defined(HALO_DC_OCCLUSION_STATS)
		occlusion_known_add(collision.surface_index);
#endif
#ifdef HALO_DC_OCCLUSION_STATS
		{
			short k;
			boolean known = FALSE, neighbour = FALSE;

			dc_occlusion_stats.rays_hit++;
			for (k = 0; k < occlusion_known_count && !known; k++)
			{
				known = collision_bsp_blocker_blocks_segment(global_collision_bsp_get(), occlusion_known[k], eye, &vector);
			}
			for (k = 0; k < occlusion_known_count && !known && !neighbour; k++)
			{
				neighbour = collision_bsp_neighbour_blocks_segment(global_collision_bsp_get(), occlusion_known[k], eye,
					&vector) != NONE;
			}
			dc_occlusion_stats.hit_known += known;
			dc_occlusion_stats.hit_neighbour += neighbour;
			occlusion_known_add(collision.surface_index);
		}
#endif
		return TRUE;
	}
	*blocker = NONE;

	return FALSE;
}

/* the sphere round an object and what it carries or holds (a weapon, a
turret, a passenger can reach past its own parent's sphere): the objects'
render spheres merged, each pair into the smallest sphere that holds both */
static void occlusion_add_children(
	long object_index,
	real_point3d *center,
	real *radius)
{
	long child_index = object_peek(object_index)->object.first_child_object_index; /* port: (phase W) reads */
	short count = 0;

	while (child_index != NONE && count++ < 16)
	{
		real_point3d child_center;
		real child_radius;
		real dx, dy, dz, distance;

		object_get_render_bounding_sphere(child_index, &child_center, &child_radius);
		dx = child_center.x - center->x;
		dy = child_center.y - center->y;
		dz = child_center.z - center->z;
		distance = sqrtf(dx * dx + dy * dy + dz * dz);
		if (distance + child_radius > *radius)
		{
			if (distance + *radius <= child_radius)
			{
				*center = child_center;
				*radius = child_radius;
			}
			else
			{
				real merged = (distance + child_radius + *radius) * 0.5f;
				real shift = (merged - *radius) / distance;

				center->x += dx * shift;
				center->y += dy * shift;
				center->z += dz * shift;
				*radius = merged;
			}
		}
		occlusion_add_children(child_index, center, radius);
		child_index = object_peek(child_index)->object.next_object_index; /* port: (phase W) reads */
	}
}

#ifdef HALO_DC_OCCLUSION_CHECK
static long told_tags[32], told_defs[32];
static unsigned long told_counts[32], hidden_counts[32];
static short told;
#endif

#ifdef HALO_DC_OCCLUSION_STILL_CHECK
/* (N94 H0's check: a kept verdict's full test; counts kept, differ) */
static boolean occlusion_still_claimed;
static unsigned long occlusion_still_counts[2];

static void occlusion_still_report(
	boolean hidden)
{
	if (occlusion_still_claimed)
	{
		occlusion_still_claimed = FALSE;
		if (!hidden)
		{
			occlusion_still_counts[1]++;
			printf("occlusion-still: DIFFERENCE a kept verdict is seen (frame %ld view %d)\n", (long)render.frame_index,
				(int)render.local_player_index);
		}
		if (occlusion_still_counts[0] % 2000 == 0)
		{
			printf("occlusion-still: %lu kept, %lu differ\n", occlusion_still_counts[0], occlusion_still_counts[1]);
		}
	}
}
#define OCCLUSION_STILL_SEEN() occlusion_still_report(FALSE)
#define OCCLUSION_STILL_HIDDEN() occlusion_still_report(TRUE)
#else
#define OCCLUSION_STILL_SEEN() ((void)0)
#define OCCLUSION_STILL_HIDDEN() ((void)0)
#endif

#ifdef DC_OCCLUSION_EARLY_CACHE_BUILT
static struct occlusion_slot *occlusion_early_slot; /* (phase EC: the slot the last core test used) */
#endif
static boolean occlusion_object_hidden_core(long object_index, short view, boolean own_only);

/* port: (--occlusion-merged-spheres) an object with children whose merged sphere is over the cap: hidden when its
own sphere, without the children, and each child, with its own, are (each a test of its own, with its own slot) */
static boolean occlusion_parts_hidden(
	long object_index,
	short view)
{
	long child_index;
	short count = 0;

	if (!occlusion_object_hidden_core(object_index, view, TRUE))
	{
		return FALSE;
	}
	child_index = object_peek(object_index)->object.first_child_object_index;
	while (child_index != NONE && count++ < 16)
	{
		if (!occlusion_object_hidden_core(child_index, view, FALSE))
		{
			return FALSE;
		}
		child_index = object_peek(child_index)->object.next_object_index;
	}
	return TRUE;
}

static boolean occlusion_object_hidden(
	long object_index,
	short view)
{
	return occlusion_object_hidden_core(object_index, view, FALSE);
}

#ifdef DC_OCCLUSION_EARLY_CACHE_BUILT
/* port: (phase EC, build.py --occlusion-early-cache; N194's design) the core's cache verdict given before its sphere,
children and samples are made: an object of no children (EK, --occlusion-early-children: or with children, its merged
sphere's slot the object's own) whose last test in this view found it seen (by a ray or the
cache), its slot still holding it and not hidden, in a frame its seen interval skips. It only answers seen, so the object
is drawn and the depth test hides what the test would have (D273's argument). The slot's last frame is kept as the core
keeps it. --occlusion-early-cache-check decides, then makes the whole test, and counts where it found the object hidden */
static struct
{
	long object;
	struct occlusion_slot *slot;
} occlusion_early[OCCLUSION_VIEWS][256];
#ifdef HALO_DC_OCCLUSION_EARLY_CACHE_CHECK
static unsigned long occlusion_early_tests, occlusion_early_taken, occlusion_early_misses;
#endif

static boolean occlusion_early_hidden(
	long object_index,
	short view)
{
	int e = (int)(object_index & 255);
	boolean early = FALSE, hidden;

	if (DC_OCCLUSION_EARLY_CACHE && view >= 0 && view < OCCLUSION_VIEWS)
	{
		struct occlusion_slot *slot = occlusion_early[view][e].slot;

		early = occlusion_early[view][e].object == object_index && slot && slot->object_index == object_index &&
			!slot->hidden && ((render.frame_index + object_index) % OCCLUSION_VISIBLE_INTERVAL_NOW) != 0 &&
			(DC_OCCLUSION_EARLY_CHILDREN || object_peek(object_index)->object.first_child_object_index == NONE);
#ifndef HALO_DC_OCCLUSION_EARLY_CACHE_CHECK
		if (early)
		{
			slot->last = render.frame_index;
			occlusion_reason = _occlusion_reason_cache;
			return FALSE;
		}
#endif
	}
	occlusion_early_slot = NULL;
	hidden = occlusion_object_hidden(object_index, view);
#ifdef HALO_DC_OCCLUSION_EARLY_CACHE_CHECK
	occlusion_early_tests++;
	occlusion_early_taken += early;
	if (early && hidden)
	{
		occlusion_early_misses++;
		if (occlusion_early_misses <= 8)
			printf("halo: occlusion early cache check: frame %lu view %d object %08lx: the early verdict seen, the test's "
				"hidden\n", (unsigned long)render.frame_index, (int)view, (unsigned long)object_index);
	}
	if (!(occlusion_early_tests & 4095))
		printf("halo: occlusion early cache check: %lu tests, %lu taken early, %lu of them hidden by the whole test\n",
			occlusion_early_tests, occlusion_early_taken, occlusion_early_misses);
#endif
	if (view >= 0 && view < OCCLUSION_VIEWS)
	{
		occlusion_early[view][e].object = object_index;
		occlusion_early[view][e].slot = !hidden && occlusion_early_slot && occlusion_early_slot->object_index == object_index &&
			(occlusion_reason == _occlusion_reason_cache || occlusion_reason == _occlusion_reason_ray) ?
			occlusion_early_slot : NULL;
	}
	return hidden;
}
#endif

static boolean occlusion_object_hidden_core(
	long object_index,
	short view,
	boolean own_only)
{
	real_point3d const *eye = &render.camera.position;
	real_point3d center;
	real radius;
	real_vector3d to, right, up;
	real distance, length, own_radius;
	real_point3d points[OCCLUSION_GRID_SAMPLES];
	struct occlusion_slot *slot;
	short sample, count;
	boolean fresh = FALSE, grid;
	boolean large = OCCLUSION_LARGE ? TRUE : FALSE;
	real maximum_radius = large ? OCCLUSION_LARGE_RADIUS : OCCLUSION_MAXIMUM_RADIUS;

	object_get_render_bounding_sphere(object_index, &center, &radius);
	own_radius = radius;
	/* port: (--occlusion-large-objects) the big cap is for an object whose own sphere is over 2.5 (a tree, a big
	vehicle, its riders merged in): its parts fill the disc's middle. A small object whose sphere only its children
	make big (a player whose merged sphere is over 2.5) stays untested, as before: its body would be a speck off the
	merged disc's middle, where the grid's samples are far apart */
	if (large && OCCLUSION_LARGE_OBJECTS && own_radius > OCCLUSION_LARGE_RADIUS)
	{
		maximum_radius = OCCLUSION_BIG_RADIUS;
	}
	if (!own_only)
	{
		occlusion_add_children(object_index, &center, &radius);
	}
	to.i = center.x - eye->x;
	to.j = center.y - eye->y;
	to.k = center.z - eye->z;
	distance = sqrtf(to.i * to.i + to.j * to.j + to.k * to.k);
	/* (a large object, a tree or a tall rock, has thin parts the rim's rays
	pass between: only the sizes of a character, a vehicle or a boulder) */
	if (OCCLUSION_MERGED_SPHERES && !own_only && radius > maximum_radius && radius > 0.f &&
		object_peek(object_index)->object.first_child_object_index != NONE)
	{
		return occlusion_parts_hidden(object_index, view);
	}
	if (radius <= 0.f || radius > maximum_radius || distance < radius * 2.f)
	{
		occlusion_reason = radius > maximum_radius ?
			(own_radius > maximum_radius ? _occlusion_reason_own_radius : _occlusion_reason_merged_radius) :
			_occlusion_reason_near;
		return FALSE;
	}
	to.i /= distance;
	to.j /= distance;
	to.k /= distance;
#ifdef HALO_DC_OCCLUSION_RADIUS_SCALE
	radius *= HALO_DC_OCCLUSION_RADIUS_SCALE;
#endif

	/* the rim's axes: across the view, and up it (world up, unless the
	object is straight above or below the eye) */
	right.i = to.j;
	right.j = -to.i;
	right.k = 0.f;
	length = sqrtf(right.i * right.i + right.j * right.j);
	if (length < 0.05f)
	{
		occlusion_reason = _occlusion_reason_near;
		return FALSE;
	}
	right.i /= length;
	right.j /= length;
	up.i = right.j * to.k - right.k * to.j;
	up.j = right.k * to.i - right.i * to.k;
	up.k = right.i * to.j - right.j * to.i;

	/* the samples: the centre, the nearest point, then a spread of the sphere's disc across the view: ten
	points (the rim and between), or with --occlusion-large for an object large on the screen a grid with
	a point for about every 6 pixels */
	points[0] = center;
	points[1].x = center.x - to.i * radius;
	points[1].y = center.y - to.j * radius;
	points[1].z = center.z - to.k * radius;
	count = 2;
	{
		short side = 0;

		if (large)
		{
			real pixels = render_frustum_sphere_diameter_in_pixels(&render.frustum, &center, radius);

			side = (short)ceilf(pixels / OCCLUSION_GRID_PIXELS);
			if (side > 3)
			{
				side = PIN(side, OCCLUSION_GRID_MINIMUM,
					OCCLUSION_LARGE_OBJECTS && radius > OCCLUSION_LARGE_RADIUS ? OCCLUSION_BIG_GRID_MAXIMUM : OCCLUSION_GRID_MAXIMUM);
			}
			else
			{
				side = 0;
			}
		}
		if (side)
		{
			short i, j;

			for (i = 0; i < side; i++)
			{
				for (j = 0; j < side; j++)
				{
					real a = -1.f + 2.f * (real)i / (real)(side - 1);
					real b = -1.f + 2.f * (real)j / (real)(side - 1);

					if (a * a + b * b <= 1.0001f && count < OCCLUSION_GRID_SAMPLES)
					{
						points[count].x = center.x + (right.i * a + up.i * b) * radius;
						points[count].y = center.y + (right.j * a + up.j * b) * radius;
						points[count].z = center.z + (right.k * a + up.k * b) * radius;
						count++;
					}
				}
			}
		}
		else
		{
			static const real across[OCCLUSION_SAMPLES - 2] = { 1.f, -1.f, 0.f, 0.f, 0.7f, -0.7f, 0.7f, -0.7f };
			static const real upward[OCCLUSION_SAMPLES - 2] = { 0.f, 0.f, 1.f, -1.f, 0.7f, 0.7f, -0.7f, -0.7f };

			for (; count < OCCLUSION_SAMPLES; count++)
			{
				points[count].x = center.x + (right.i * across[count - 2] + up.i * upward[count - 2]) * radius;
				points[count].y = center.y + (right.j * across[count - 2] + up.j * upward[count - 2]) * radius;
				points[count].z = center.z + (right.k * across[count - 2] + up.k * upward[count - 2]) * radius;
			}
		}
	}

	grid = count > OCCLUSION_SAMPLES;
#if defined(HALO_DC_OCCLUSION_STATS) || defined(OCCLUSION_BATCH_BUILT)
	occlusion_known_count = 0;
#endif
#ifdef OCCLUSION_BATCH_BUILT
	occlusion_bsp = global_collision_bsp_get();
	occlusion_entry = NULL;
	occlusion_entry_index = NONE;
#endif
	slot = occlusion_slot_get(view, object_index, grid);
	if (slot == NULL)
	{
		occlusion_reason = _occlusion_reason_skipped;
		return FALSE;
	}
	slot->last = render.frame_index;
#ifdef DC_OCCLUSION_EARLY_CACHE_BUILT
	occlusion_early_slot = slot;
#endif
	if (slot->object_index != object_index)
	{
		if (slot->object_index != NONE)
		{
			dc_occlusion_stats.evictions++;
#ifdef HALO_DC_PROBE_N151_COUNT
			n151_occlusion[grid ? 1 : 0][0]++;
#endif
		}
		slot->object_index = object_index;
		slot->hidden = FALSE;
#ifdef OCCLUSION_STILL_BUILT
		slot->still_count = -1;
#endif
		for (sample = 0; sample < (grid ? OCCLUSION_GRID_SAMPLES : OCCLUSION_SMALL_SAMPLES); sample++)
		{
			occlusion_blocker_set(slot, sample, grid, NONE);
		}
		fresh = TRUE;
	}
	if (!slot->hidden && !fresh && ((render.frame_index + object_index) % OCCLUSION_VISIBLE_INTERVAL_NOW) != 0)
	{
		occlusion_reason = _occlusion_reason_cache;
		return FALSE;
	}
#ifdef HALO_DC_PROBE_N151_COUNT
	n151_occlusion_grid = grid ? 1 : 0;
	n151_occlusion_fresh = fresh;
	n151_occlusion[n151_occlusion_grid][1] += fresh;
#endif
#ifdef OCCLUSION_STILL_BUILT
	/* port: (N94 H0) the same eye, sphere and samples as the last full test, which found the object hidden: its
	kept blockers block the same segments again, so the test would repeat itself. Every full test keeps its inputs;
	with the switch off (an A/B's other window) the key is spoilt, as the blockers may then change unseen */
	if (OCCLUSION_STILL)
	{
		unsigned long key[7];

		memcpy(&key[0], eye, sizeof(real_point3d));
		memcpy(&key[3], &center, sizeof(real_point3d));
		memcpy(&key[6], &radius, sizeof(real));
		if (slot->hidden && !fresh && slot->still_count == count &&
			key[0] == slot->still_key[0] && key[1] == slot->still_key[1] && key[2] == slot->still_key[2] &&
			key[3] == slot->still_key[3] && key[4] == slot->still_key[4] && key[5] == slot->still_key[5] &&
			key[6] == slot->still_key[6])
		{
#ifdef HALO_DC_OCCLUSION_STILL_CHECK
			occlusion_still_claimed = TRUE;
			occlusion_still_counts[0]++;
#else
			return TRUE;
#endif
		}
		memcpy(slot->still_key, key, sizeof(key));
		slot->still_count = count;
	}
	else
	{
		slot->still_count = -1;
	}
#endif
#ifdef OCCLUSION_BATCH_BUILT
	if (OCCLUSION_BATCH)
	{
		/* (the blockers the slot kept for the object's samples are its known ones to begin with) */
		for (sample = 0; sample < count; sample++)
		{
			if (occlusion_blocker_get(slot, sample, grid) != NONE)
			{
				occlusion_known_add(occlusion_blocker_get(slot, sample, grid));
			}
		}
	}
#endif
#if defined(HALO_DC_OCCLUSION_CONE) || defined(HALO_DC_OCCLUSION_CONE_CHECK)
	/* port: --occlusion-cone (N157's CT): an object hidden last time with every sample's kept blocker one surface, whose
	sphere's cone that surface's polygon hides (collision_bsp_blocker_hides_sphere): its samples would all be blocked by
	it, so they are not tried; the rest of the test runs as before (its extra samples are tried only for several
	blockers). Exact: N157's check, 0 wrong in 9,202 (Longest 2-view fight) */
	occlusion_cone_claimed = FALSE;
	if (slot->hidden && !fresh && slot->blockers[0] != NONE)
	{
		for (sample = 1; sample < count && slot->blockers[sample] == slot->blockers[0]; sample++)
			;
#ifdef HALO_DC_OCCLUSION_CONE_CHECK
		occlusion_cone_counts[0]++;
		occlusion_cone_counts[1] += sample == count;
#endif
		if (sample == count)
		{
			occlusion_cone_claimed = collision_bsp_blocker_hides_sphere(global_collision_bsp_get(), slot->blockers[0],
				eye, &center, radius);
		}
	}
#ifdef HALO_DC_OCCLUSION_CONE_CHECK
	occlusion_cone_counts[2] += occlusion_cone_claimed;
	if (render.frame_index - occlusion_cone_told >= 200)
	{
		occlusion_cone_told = render.frame_index;
		printf("occlusion cone: frame=%ld hidden_retests=%lu one_blocker=%lu claimed=%lu wrong=%lu\n",
			(long)render.frame_index, occlusion_cone_counts[0], occlusion_cone_counts[1], occlusion_cone_counts[2],
			occlusion_cone_counts[3]);
	}
#else
	if (!occlusion_cone_claimed)
#endif
#endif
	for (sample = 0; sample < count; sample++)
	{
#ifdef OCCLUSION_GRID_TRIM_BUILT
		if (grid)
		{
			long blocker = occlusion_blocker_get(slot, sample, TRUE);
			boolean blocked = occlusion_blocked(eye, &points[sample], &blocker);

			occlusion_blocker_set(slot, sample, TRUE, blocker);
			if (!blocked)
			{
				slot->hidden = FALSE;
				occlusion_reason = _occlusion_reason_ray;
				OCCLUSION_STILL_SEEN();
				return FALSE;
			}
		}
		else
#endif
		if (!occlusion_blocked(eye, &points[sample], &slot->blockers[sample]))
		{
#ifdef HALO_DC_OCCLUSION_CONE_CHECK
			occlusion_cone_counts[3] += occlusion_cone_claimed;
#endif
			slot->hidden = FALSE;
			occlusion_reason = _occlusion_reason_ray;
			OCCLUSION_STILL_SEEN();
			return FALSE;
		}
	}
	if (!grid && radius < OCCLUSION_SMALL_RADIUS)
	{
		boolean several = FALSE;

		for (sample = 1; sample < OCCLUSION_SAMPLES; sample++)
		{
			several |= slot->blockers[sample] != slot->blockers[0];
		}
		if (several)
		{
			static const real across[OCCLUSION_SMALL_SAMPLES - OCCLUSION_SAMPLES] =
				{ .878f, .364f, -.364f, -.878f, -.878f, -.364f, .364f, .878f, 0.f, -.433f, .433f };
			static const real upward[OCCLUSION_SMALL_SAMPLES - OCCLUSION_SAMPLES] =
				{ .364f, .878f, .878f, .364f, -.364f, -.878f, -.878f, -.364f, .5f, -.25f, -.25f };

			dc_occlusion_stats.extended++;
			for (sample = OCCLUSION_SAMPLES; sample < OCCLUSION_SMALL_SAMPLES; sample++)
			{
				real_point3d point;
				real a = across[sample - OCCLUSION_SAMPLES], b = upward[sample - OCCLUSION_SAMPLES];

				point.x = center.x + (right.i * a + up.i * b) * radius;
				point.y = center.y + (right.j * a + up.j * b) * radius;
				point.z = center.z + (right.k * a + up.k * b) * radius;
				if (!occlusion_blocked(eye, &point, &slot->blockers[sample]))
				{
					slot->hidden = FALSE;
					occlusion_reason = _occlusion_reason_ray;
					OCCLUSION_STILL_SEEN();
					return FALSE;
				}
			}
		}
	}
	slot->hidden = TRUE;
	OCCLUSION_STILL_HIDDEN();
#ifdef HALO_DC_OCCLUSION_CHECK
	{
		static unsigned long told_parented;
		struct object_datum *o = object_get(object_index);

		if (o->object.parent_object_index != NONE && told_parented++ < 12)
		{
			real_point3d c;
			real r;
			struct object_datum *parent = object_get(o->object.parent_object_index);

			object_get_render_bounding_sphere(object_index, &c, &r);
			printf("occlusion-parented: hidden tag %lx %s type %d r=%.2f at %.1f %.1f %.1f; parent tag %lx %s type %d at %.1f %.1f %.1f view %d\n",
				(unsigned long)(o->definition_index & 0xffffff), tag_name_strip_path(tag_get_name(o->definition_index)),
				(int)o->object.type, r, c.x, c.y, c.z,
				(unsigned long)(parent->definition_index & 0xffffff), tag_name_strip_path(tag_get_name(parent->definition_index)),
				(int)parent->object.type, parent->object.bounding_sphere_center.x, parent->object.bounding_sphere_center.y,
				parent->object.bounding_sphere_center.z, view);
		}
	}
	/* the check build's second opinion: a dense grid of the sphere's disc; an object the test hides and a ray of
	the grid reaches is named (its sphere is not its triangles: a cut that is seen has been found this way) */
	{
		long tag = object_get(object_index)->definition_index & 0xffffff;
		short t, a, b;
		boolean reached = FALSE;
		/* (an object over 2.5, --occlusion-large-objects': every frame, and up to 40 named a tag, with the frame) */
		boolean big = OCCLUSION_LARGE_OBJECTS && own_radius > OCCLUSION_LARGE_RADIUS;

		for (t = 0; t < told && told_tags[t] != tag; t++);
		if (t == told && told < 32)
		{
			told_defs[told] = object_get(object_index)->definition_index;
			told_tags[told++] = tag;
		}
		if (t < 32 && (big || ((render.frame_index + object_index) % 16) == 0))
		{
			hidden_counts[t]++;
			for (a = -6; a <= 6 && !reached; a++)
			{
				for (b = -6; b <= 6 && !reached; b++)
				{
					real x = (real)a / 6.f, y = (real)b / 6.f;
					real_point3d point;
					long blocker = NONE;

					if (x * x + y * y > 1.f)
					{
						continue;
					}
					point.x = center.x + (right.i * x + up.i * y) * radius;
					point.y = center.y + (right.j * x + up.j * y) * radius;
					point.z = center.z + (right.k * x + up.k * y) * radius;
					if (!occlusion_blocked(eye, &point, &blocker))
					{
						reached = TRUE;
						if (told_counts[t]++ < (big ? 40UL : 3UL))
						{
							printf("occlusion-dense: tag %lx %s view %d r=%.2f own=%.2f d=%.1f grid %d,%d reached (hidden %lu, reached %lu) at %.1f %.1f %.1f eye %.1f %.1f %.1f type=%d frame %ld\n",
								(unsigned long)tag, tag_name_strip_path(tag_get_name(object_get(object_index)->definition_index)), view,
								radius, own_radius, distance, a, b, hidden_counts[t], told_counts[t], center.x, center.y, center.z,
								eye->x, eye->y, eye->z, (int)object_get(object_index)->object.type, (long)render.frame_index);
						}
					}
				}
			}
		}
	}
#endif

	return TRUE;
}

#if defined(HALO_DC_OCCLUSION_EV) || defined(HALO_DC_PROBE_SW4)
/* port: phase SW4's OEV (AUD's probe 3; build.py --occlusion-ev, off until its console A/B;
an internal note): at 3-4 views an object whose definition's tests have seldom hidden it (under one
in OCCLUSION_EV_RATIO of its last tests, at least OCCLUSION_EV_MINIMUM of them) is not tested: drawn, and the depth
test hides it where the test would have (D273's argument: the pixels the same, the TA's words not). One frame in
OCCLUSION_EV_SAMPLE an object is tested as before, so its definition's share stays current; a body counts apart from
its living kind. The test costs more than the draw it saves where it seldom hides (AUD's census: a biped's tests
0.28-0.30 ms a frame for 0.01-0.98 hidden) */
#define OCCLUSION_EV_BUILT 1
#ifdef HALO_DC_PROBE_SW4
#define OCCLUSION_EV_ON DC_SW4(DC_SW4_OCCLUSION_EV)
#else
#define OCCLUSION_EV_ON 1
#endif
#ifndef OCCLUSION_EV_RATIO
#define OCCLUSION_EV_RATIO 8
#endif
#define OCCLUSION_EV_MINIMUM 32
#define OCCLUSION_EV_WINDOW 256
#define OCCLUSION_EV_SAMPLE 8
#define OCCLUSION_EV_DEFINITIONS 64

static struct occlusion_ev_entry
{
	long key;
	unsigned short calls, hidden;
} occlusion_ev_table[OCCLUSION_EV_DEFINITIONS];
unsigned long dc_occlusion_ev_skips;

static struct occlusion_ev_entry *occlusion_ev_entry_get(
	long object_index)
{
	struct object_datum const *object = (struct object_datum const *)object_peek(object_index);
	long key = (object->definition_index & 0x7fffffffL) |
		(TEST_FLAG(object->object.damage_flags, _object_dead_bit) ? (long)0x80000000UL : 0L);
	unsigned long at = ((unsigned long)key ^ ((unsigned long)key >> 16) ^ ((unsigned long)key >> 31)) &
		(OCCLUSION_EV_DEFINITIONS - 1);
	short probe;

	for (probe = 0; probe < 8; probe++)
	{
		struct occlusion_ev_entry *entry = &occlusion_ev_table[(at + (unsigned long)probe) & (OCCLUSION_EV_DEFINITIONS - 1)];

		if (entry->key == key)
		{
			return entry;
		}
		if (entry->key == 0 && entry->calls == 0)
		{
			entry->key = key;
			return entry;
		}
	}
	return NULL;
}

/* whether the object's test is left out this frame */
static boolean occlusion_ev_skip(
	struct occlusion_ev_entry const *entry,
	long object_index)
{
	return entry != NULL && entry->calls >= OCCLUSION_EV_MINIMUM &&
		(unsigned long)entry->hidden * OCCLUSION_EV_RATIO < (unsigned long)entry->calls &&
		((unsigned long)(render.frame_index + object_index) % OCCLUSION_EV_SAMPLE) != 0;
}

static void occlusion_ev_note(
	struct occlusion_ev_entry *entry,
	boolean hidden)
{
	if (entry == NULL)
	{
		return;
	}
	if (entry->calls >= OCCLUSION_EV_WINDOW)
	{
		entry->calls >>= 1;
		entry->hidden >>= 1;
	}
	entry->calls++;
	entry->hidden += hidden ? 1 : 0;
}
#endif

/* the found objects, less the hidden ones (the check build keeps them, and
notes which: occlusion_hidden by position, dc_occlusion_verdict as each is
drawn) */
static void occlusion_filter(
	void)
{
	short in, out = 0;
	short view = render.local_player_index;
	unsigned long long start;
	unsigned long rays_at_start;

	if (view < 0 || view >= OCCLUSION_VIEWS_NOW)
	{
		view = 0;
	}

	if (!OCCLUSION_ON || render.camera.mirrored || cinematic_in_progress())
	{
		memset(occlusion_hidden, _occlusion_reason_skipped << 1, sizeof(occlusion_hidden));
		return;
	}
	start = dc_bench_now();
	rays_at_start = dc_occlusion_stats.rays;
	for (in = 0; in < render_object_globals.rendered_object_count; in++)
	{
		long object_index = render_object_globals.rendered_object_indices[in];
		boolean hidden = FALSE;
#ifdef OCCLUSION_EV_BUILT
		struct occlusion_ev_entry *ev_entry = NULL;
#endif

		dc_occlusion_stats.objects++;
		occlusion_reason = _occlusion_reason_skipped;
#if defined(HALO_DC_PROBE_N164_NOOCCL) || defined(HALO_DC_PROBE_N164_AB) || defined(HALO_DC_EQUIPMENT_UNTESTED) || \
	defined(HALO_DC_PROBE_SW1)
		/* PROBE (phase N164's CB-D, never a play build): loose equipment (no parent: grenades, powerups) at 3-4 views not
		tested: drawn, the depth test hides it where the occlusion test would have (the pixels the same, the TA's words
		not). _AB: by the A/B window (dc_bench.c), _NOOCCL: always. SW2's --equipment-untested: the same, a switch */
#if defined(HALO_DC_PROBE_N164_NOOCCL) || defined(HALO_DC_PROBE_N164_AB)
		if (N164_UNTESTED_ON && main_get_window_count() >= 3 &&
#else
		if (EQUIPMENT_UNTESTED_ON && main_get_window_count() >= DC_N171_VIEWS(DC_N171_D1, 3) &&
#endif
			((struct object_datum const *)object_peek(object_index))->object.type == _object_type_equipment &&
			((struct object_datum const *)object_peek(object_index))->object.parent_object_index == NONE)
		{
		}
		else
#endif
#ifdef OCCLUSION_EV_BUILT
		if (OCCLUSION_EV_ON && main_get_window_count() >= DC_N171_VIEWS(DC_N171_EV, 3) && /* (OEV2: 2 views too) */
			!object_is_first_person_camera(object_index) &&
			(ev_entry = occlusion_ev_entry_get(object_index), occlusion_ev_skip(ev_entry, object_index)))
		{
			dc_occlusion_ev_skips++;
		}
		else
#endif
		if (!object_is_first_person_camera(object_index))
		{
			dc_occlusion_stats.tested++;
#ifdef HALO_DC_PROBE_KINDS
			{
				int kind = dc_kind_of(object_index);
				int kind_saved = dc_kind_enter(kind >= DC_KIND_SCENERY_MERGED && kind <= DC_KIND_SCENERY_ANIMATED ?
					DC_KIND_OCCLUSION_SCENERY : kind >= DC_KIND_WEAPON_HELD && kind <= DC_KIND_EQUIPMENT ?
					DC_KIND_OCCLUSION_ITEMS : kind == DC_KIND_BIPED || kind == DC_KIND_BODY || kind == DC_KIND_VEHICLE ?
					DC_KIND_OCCLUSION_UNITS : DC_KIND_OCCLUSION_OTHER);

				hidden = occlusion_object_hidden(object_index, view);
				dc_kind_leave(kind_saved);
			}
#elif defined(HALO_DC_PROBE_REACH) && defined(HALO_DC_PROBE_HIDDEN)
			{
				/* PROBE (phase N117, dc_bench.h): each tested object's merged sphere, verdict and test time */
				unsigned long long reach_start = dc_bench_now();
				unsigned long reach_rays = dc_occlusion_stats.rays;

				hidden = occlusion_object_hidden(object_index, view);
				if (DC_REACH_DUMP)
				{
					real_point3d c;
					real r, own;

					object_get_render_bounding_sphere(object_index, &c, &own);
					r = own;
					occlusion_add_children(object_index, &c, &r);
					printf("reach: o stop=%d view=%d type=%d tag=%s c=%.3f,%.3f,%.3f r=%.3f own=%.3f hidden=%d reason=%d "
						"t=%lu rays=%lu\n", dc_bench_hidden_stop, dc_bench_hidden_view, (int)object_get(object_index)->object.type,
						tag_name_strip_path(tag_get_name(object_get(object_index)->definition_index)), (double)c.x, (double)c.y,
						(double)c.z, (double)r, (double)own, (int)hidden, (int)occlusion_reason,
						(unsigned long)(dc_bench_now() - reach_start), dc_occlusion_stats.rays - reach_rays);
				}
			}
#elif defined(HALO_DC_PROBE_N164_CENSUS)
			{
				int n164 = dc_n164_on();
				int n164_class = N164_CLASS((struct object_datum const *)object_peek(object_index));
				unsigned long long n164_at = n164 ? dc_n164_clock() : 0;

				hidden = occlusion_object_hidden(object_index, view);
				if (n164)
				{
					SW4_CENSUS_KEY((struct object_datum const *)object_peek(object_index));
#ifdef HALO_DC_PROBE_SW4_CENSUS
					dc_sw4_census_reason(hidden ? 0 : occlusion_reason);
#endif
					dc_n164_add(n164_class, N164_OCCLUSION_STAGE, n164_at);
					dc_n164_count(n164_class, N164_OCCLUSION);
					if (hidden)
						dc_n164_count(n164_class, N164_HIDDEN);
				}
			}
#elif defined(DC_OCCLUSION_EARLY_CACHE_BUILT)
			hidden = occlusion_early_hidden(object_index, view); /* (phase EC, above) */
#else
			hidden = occlusion_object_hidden(object_index, view);
#endif
#ifdef OCCLUSION_EV_BUILT
			if (OCCLUSION_EV_ON && main_get_window_count() >= DC_N171_VIEWS(DC_N171_EV, 3))
			{
				occlusion_ev_note(ev_entry, hidden);
			}
#endif
			dc_occlusion_stats.hidden += hidden;
		}
#ifdef HALO_DC_OCCLUSION_CHECK
		occlusion_hidden[in] = (unsigned char)(hidden ? 1 : occlusion_reason << 1);
		if (occlusion_reason == _occlusion_reason_own_radius || occlusion_reason == _occlusion_reason_merged_radius)
		{
			static long told_tags[24];
			static short told_count;
			long tag = object_get(object_index)->definition_index & 0xffffff;
			short t;

			for (t = 0; t < told_count && told_tags[t] != tag; t++);
			if (t == told_count && told_count < 24)
			{
				real_point3d c;
				real r;

				told_tags[told_count++] = tag;
				object_get_render_bounding_sphere(object_index, &c, &r);
				printf("occlusion-object: tag %lx %s reason %d r=%.2f type=%d\n", (unsigned long)tag,
					tag_name_strip_path(tag_get_name(object_get(object_index)->definition_index)), occlusion_reason, r,
					(int)object_get(object_index)->object.type);
			}
		}
		out = in + 1;
		{
			static unsigned long told;

			if ((object_get(object_index)->definition_index & 0xffffff) == 0x8c0018 && told < 80 && render.frame_index > 150)
			{
				struct object_definition *d = object_definition_get(object_get(object_index)->definition_index);
				real_point3d c2;
				real r2;

				told++;
				object_get_render_bounding_sphere(object_index, &c2, &r2);
				printf("occlusion-rock: view %d hidden=%d render_r=%.2f bounding_r=%.2f offset %.2f %.2f %.2f obj_r=%.2f at %.1f %.1f %.1f eye %.1f %.1f %.1f flags=%lx\n", view, hidden,
					d->object.render_bounding_radius, d->object.bounding_radius, d->object.bounding_offset.x,
					d->object.bounding_offset.y, d->object.bounding_offset.z,
					object_get(object_index)->object.bounding_sphere_radius, c2.x, c2.y, c2.z,
					render.camera.position.x, render.camera.position.y, render.camera.position.z,
					(unsigned long)object_get(object_index)->object.flags);
			}
			if (0 && hidden && told < 80 && render.frame_index > 150)
			{
				real_point3d c;
				real r;
				struct object_datum *o = object_get(object_index);

				told++;
				object_get_render_bounding_sphere(object_index, &c, &r);
				printf("occlusion-debug: tag %lx view %d %s r=%.2f d=%.1f children=%d type=%d at %.1f %.1f %.1f eye %.1f %.1f %.1f\n", (unsigned long)o->definition_index, view,
					tag_name_strip_path(tag_get_name(o->definition_index)), r,
					sqrtf((c.x - render.camera.position.x) * (c.x - render.camera.position.x) +
						(c.y - render.camera.position.y) * (c.y - render.camera.position.y) +
						(c.z - render.camera.position.z) * (c.z - render.camera.position.z)),
					o->object.first_child_object_index != NONE, (int)o->object.type, c.x, c.y, c.z,
					render.camera.position.x, render.camera.position.y, render.camera.position.z);
			}
		}
#else
		if (!hidden)
		{
			render_object_globals.rendered_object_indices[out++] = object_index;
		}
#endif
	}
	render_object_globals.rendered_object_count = out;
	dc_occlusion_stats.ticks += dc_bench_now() - start;
#if defined(HALO_DC_OCCLUSION_STATS)
	if (dc_bench_now() - start > 3000)
	{
		printf("occlusion-spike: frame %ld view %d ms %.1f rays %lu objects %d\n", (long)render.frame_index, (int)view,
			(double)(dc_bench_now() - start) / 1000.0, dc_occlusion_stats.rays - rays_at_start,
			(int)render_object_globals.rendered_object_count);
	}
#endif
#if defined(HALO_DC_OCCLUSION_CHECK) || defined(HALO_DC_OCCLUSION_STATS)
	{
		static unsigned long views;

#ifdef HALO_DC_OCCLUSION_CHECK
		if (views + 1 == 480)
		{
			short t;

			for (t = 0; t < told; t++)
			{
				printf("occlusion-tag: %lx %s hidden %lu (sampled 1 in 16, by tag)\n", (unsigned long)told_tags[t],
					tag_name_strip_path(tag_get_name(told_defs[t])), hidden_counts[t]);
			}
		}
#endif
		if (++views % 240 == 0)
		{
			printf("occlusion: views=%lu objects=%lu tested=%lu hidden=%lu rays=%lu checks=%lu evictions=%lu extended=%lu ms=%.1f\n", views,
				dc_occlusion_stats.objects, dc_occlusion_stats.tested, dc_occlusion_stats.hidden,
				dc_occlusion_stats.rays, dc_occlusion_stats.checks, dc_occlusion_stats.evictions, dc_occlusion_stats.extended,
				(double)dc_occlusion_stats.ticks / 1000.0);
#ifdef HALO_DC_OCCLUSION_STATS
			printf("occlusion-n57: rays_hit=%lu known=%lu neighbour=%lu\n", dc_occlusion_stats.rays_hit,
				dc_occlusion_stats.hit_known, dc_occlusion_stats.hit_neighbour);
#endif
		}
	}
#endif
}
#endif

/* ---------- public code */

/* port: phase FS's folded light fixtures (find_rendered_objects, below) */
enum
{
	FOLDED_FIXTURES_MAXIMUM = 64,
};

static long folded_fixtures[FOLDED_FIXTURES_MAXIMUM];
static short folded_fixture_count;

void render_objects_initialize(
	void)
{
	cached_object_render_states = game_state_data_new(
		"cached object render states",
		MAXIMUM_CACHED_OBJECT_RENDER_STATES,
		sizeof(struct object_render_state));
	match_assert("c:\\halo\\SOURCE\\render\\render_objects.c", 125, cached_object_render_states);

	return;
}

void render_objects_initialize_for_new_map(
	void)
{
	data_make_valid(cached_object_render_states);
#ifdef SCENERY_CULL_BUILT
	scenery_cull_forget();
#endif
#ifdef SCENERY_BUILT
	scenery_forget(); /* port: (lever S) */
#endif
#ifdef SB_BUILT
	sb_forget(); /* port: (phase SB) */
#endif

	return;
}

void render_objects_dispose_from_old_map(
	void)
{
#if defined(HALO_DC_ONE_PROGRAM) || defined(HALO_DC_CAMPAIGN_OCCLUSION_VIEWS)
	/* port: (the one program) the occlusion tables go with the map: the next is sized by its own views */
	/* (the game's free checks a block's header: never NULL) */
	if (occlusion_tables[0])
		OCCLUSION_TABLE_FREE(occlusion_tables[0]);
	if (occlusion_tables[1])
		OCCLUSION_TABLE_FREE(occlusion_tables[1]);
	occlusion_tables[0] = occlusion_tables[1] = NULL;
	occlusion_views = 0;
#endif
	folded_fixture_count = 0; /* port: (phase FS) */
#ifdef SB_BUILT
	sb_forget(); /* port: (phase SB) */
#endif
#ifdef SCENERY_CULL_BUILT
	scenery_cull_forget();
#endif
#ifdef SCENERY_BUILT
	scenery_forget(); /* port: (lever S) */
#endif
	if (cached_object_render_states && cached_object_render_states->valid)
	{
		data_make_invalid(cached_object_render_states);
	}

	return;
}

void render_objects_dispose(
	void)
{
	cached_object_render_states = NULL;

	return;
}

struct render_lighting *object_get_cached_render_lighting(
	long object_index,
	real level_of_detail_pixels)
{
	static struct render_lighting lighting_storage;
	long render_state_index = object_get_cached_render_state(
		object_index,
		level_of_detail_pixels);

	if (render_state_index != NONE)
	{
		return &object_render_state_get(render_state_index)->lighting;
	}

	lights_prepare_for_object_static(object_index, &lighting_storage);
	lights_prepare_for_object_dynamic(object_index, &lighting_storage);

	return &lighting_storage;
}

#ifdef DC_PRESENT_HIDE_BUILT
/* port: (phase N67's W, build.py --present-hide) the view's objects found before its first draw, render_window's;
render_objects then draws them without finding them again */
static boolean render_objects_found;

void render_objects_find(
	void)
{
	/* port: (phase N7's probe) */
	DC_PREP_BEGIN(find_start);
	find_rendered_objects();
	DC_PREP_END(DC_PREP_FIND_OBJECTS, find_start);
	DC_PREP_COUNT(DC_PREP_OBJECTS, render_object_globals.rendered_object_count);
	render_objects_found = TRUE;

	return;
}
#endif

#ifdef SCENERY_BUILT
/* ---------- port: static scenery from records (lever S, phase N67; the switch above)

What today's frame does for each scenery object in view: its cluster lists walked and its sphere tested in each
rendered cluster (the occlusion test after), its render state refreshed, its pose copied, its nodes' relative matrices
multiplied out, its model begun and its parts drawn. Scenery does not move: the objects are taken at the map's first
frame (the clusters they are in, the sphere, the pose and the inputs their draw reads), a taken object found from a
list of its cluster, drawn with its relative node matrices as they were made, left out of the occlusion test. An
object whose inputs changed (a script moved it, hid it, set another permutation) is not taken that frame and is found
and drawn by the game, its record read again; one that changes three frames running is dropped for the map. The
game's own render state and lighting are used as before (a dynamic light's effect on it is the game's) */
enum
{
	SCENERY_MAXIMUM = 160,
	SCENERY_NODES = 4,
	SCENERY_CLUSTERS = 8,
	SCENERY_DROP_AFTER = 3,
	SCENERY_FLAGS = FLAG(_object_invisible_bit) | FLAG(_object_mirrored_bit) | FLAG(_object_movie_star_bit),
};

#define SCENERY_PERMUTATIONS_AND_COLORS_SIZE \
	(offsetof(struct _object_datum, outgoing_change_colors) + sizeof(((struct _object_datum *)0)->outgoing_change_colors) - \
	offsetof(struct _object_datum, region_permutations))

struct scenery_record
{
	long object_index;
	long definition_index;
	long model_index;
	long found_serial;
	unsigned long flags;
	real_point3d center;
	real radius;
	real render_radius;
	short node_count;
	short cluster_count;
	short clusters[SCENERY_CLUSTERS];
	short function_count;
	short forced_shader_permutation_index;
	short misses;
	boolean live;
	boolean dropped;
	byte permutations_and_colors[SCENERY_PERMUTATIONS_AND_COLORS_SIZE];
	real function_values[NUMBER_OF_OUTGOING_OBJECT_FUNCTIONS];
	real_matrix4x3 *source;
	real_matrix4x3 *relative;
};

static struct
{
	boolean built, active;
	short count, found_count, cluster_count;
	long checked_frame;
	short *cluster_start;
	short *cluster_entries;
	struct scenery_record *records;
	long serial;
	short found[SCENERY_MAXIMUM];
	unsigned long views, found_total, fell_back, read_again, dropped, check_differ, check_sets;
	unsigned long bytes;
} scenery;

/* (the game's free is debug_free, which does not take NULL) */
static void scenery_free(
	void *pointer)
{
	if (pointer)
	{
		free(pointer);
	}
}

static void scenery_forget(
	void)
{
	if (scenery.records)
	{
		short index;

		for (index = 0; index < scenery.count; index++)
		{
			scenery_free(scenery.records[index].source);
		}
	}
	scenery_free(scenery.records);
	scenery_free(scenery.cluster_start);
	scenery_free(scenery.cluster_entries);
	memset(&scenery, 0, sizeof(scenery));
}

/* the record read from the object as it stands; FALSE: not a scenery object this takes */
static boolean scenery_record_read(
	struct scenery_record *record,
	long object_index)
{
	struct object_datum *object = (struct object_datum *)object_try_and_get_and_verify_type(object_index, _object_mask_scenery);
	struct object_definition *definition;
	struct object_cluster_iterator iterator;
	struct model *model;
	real_matrix4x3 const *nodes;
	short cluster_index, node_index;

	if (!object)
	{
		return FALSE;
	}
	definition = object_definition_get(object->definition_index);
	if (definition->object.model.index == NONE ||
		definition->object.modifier_shader.index != NONE ||
		TEST_FLAG(definition->object.flags, _object_transparency_self_occludes_bit) ||
		(object->object.flags & FLAG(_object_invisible_bit)) ||
		object->object.parent_object_index != NONE ||
		object->object.first_child_object_index != NONE ||
		object->object.first_widget_index != NONE)
	{
		return FALSE;
	}
	model = model_definition_get(definition->object.model.index);
	if (model->nodes.count < 1 || model->nodes.count > SCENERY_NODES)
	{
		return FALSE;
	}
	nodes = (real_matrix4x3 const *)object_header_block_get(object_index, &object->object.node_matrices);
	if (!nodes)
	{
		return FALSE;
	}

	record->object_index = object_index;
	record->definition_index = object->definition_index;
	record->model_index = definition->object.model.index;
	record->flags = object->object.flags & SCENERY_FLAGS;
	record->center = object->object.bounding_sphere_center;
	record->radius = object->object.bounding_sphere_radius;
	record->render_radius = definition->object.render_bounding_radius;
	record->forced_shader_permutation_index = object->object.forced_shader_permutation_index;
	memcpy(record->permutations_and_colors, object->object.region_permutations, SCENERY_PERMUTATIONS_AND_COLORS_SIZE);
	memcpy(record->function_values, object->object.outgoing_function_values, sizeof(record->function_values));
	record->node_count = (short)model->nodes.count;
	if (!record->source)
	{
		record->source = (real_matrix4x3 *)malloc(2 * SCENERY_NODES * sizeof(real_matrix4x3));
		if (!record->source)
		{
			return FALSE;
		}
		record->relative = record->source + SCENERY_NODES;
	}
	memcpy(record->source, nodes, record->node_count * sizeof(real_matrix4x3));
	for (node_index = 0; node_index < record->node_count; node_index++)
	{
		struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

		matrix4x3_multiply(&nodes[node_index], &node->runtime_default_inverse_matrix, &record->relative[node_index]);
	}

	record->cluster_count = 0;
	for (cluster_index = object_get_first_cluster(&iterator, object_index);
		cluster_index != NONE;
		cluster_index = object_get_next_cluster(&iterator, object_index))
	{
		if (record->cluster_count >= SCENERY_CLUSTERS || cluster_index < 0 ||
			cluster_index >= global_structure_bsp_get()->clusters.count)
		{
			return FALSE;
		}
		record->clusters[record->cluster_count++] = cluster_index;
	}
	return record->cluster_count > 0;
}

/* the object as the record has it: what its draw reads, unchanged. (Why not, counted by field, for the log) */
static unsigned long scenery_why[8];

static boolean scenery_record_current(
	struct scenery_record const *record)
{
	struct object_datum *object = (struct object_datum *)object_try_and_get_and_verify_type(record->object_index, _object_mask_scenery);

	if (!object || object->definition_index != record->definition_index)
	{
		scenery_why[0]++;
		return FALSE;
	}
	if ((object->object.flags & SCENERY_FLAGS) != record->flags ||
		object->object.parent_object_index != NONE ||
		object->object.first_child_object_index != NONE ||
		object->object.first_widget_index != NONE ||
		object->object.forced_shader_permutation_index != record->forced_shader_permutation_index)
	{
		scenery_why[1]++;
		return FALSE;
	}
	if (memcmp(&object->object.bounding_sphere_center, &record->center, sizeof(record->center)) != 0 ||
		object->object.bounding_sphere_radius != record->radius)
	{
		scenery_why[2]++;
		return FALSE;
	}
	if (memcmp(object->object.region_permutations, record->permutations_and_colors,
			SCENERY_PERMUTATIONS_AND_COLORS_SIZE) != 0)
	{
		scenery_why[3]++;
		return FALSE;
	}
	if (memcmp(object->object.outgoing_function_values, record->function_values, sizeof(record->function_values)) != 0)
	{
		scenery_why[4]++;
		return FALSE;
	}
	if (memcmp(object_header_block_get(record->object_index, &object->object.node_matrices), record->source,
			record->node_count * sizeof(real_matrix4x3)) != 0)
	{
		scenery_why[5]++;
		return FALSE;
	}
	return TRUE;
}

/* the map's scenery taken (at its first frame drawn), its clusters' lists made */
static void scenery_build(
	void)
{
	struct object_iterator iterator;
	struct scenery_record *records = (struct scenery_record *)malloc(SCENERY_MAXIMUM * sizeof(struct scenery_record));
	short cluster_total = global_structure_bsp_get()->clusters.count;
	short count = 0, cluster, index, entry;

	scenery.built = TRUE;
	if (!records)
	{
		return;
	}
	memset(records, 0, SCENERY_MAXIMUM * sizeof(struct scenery_record));
	object_iterator_new(&iterator, _object_mask_scenery, 0);
	while (object_iterator_next(&iterator) && count < SCENERY_MAXIMUM)
	{
		if (scenery_record_read(&records[count], iterator.index))
		{
			count++;
		}
		else
		{
			scenery_free(records[count].source);
			memset(&records[count], 0, sizeof(records[count]));
		}
	}
	if (!count || cluster_total < 1)
	{
		scenery.records = records;
		scenery.count = count;
		scenery_forget();
		scenery.built = TRUE;
		return;
	}
	scenery.records = (struct scenery_record *)malloc(count * sizeof(struct scenery_record));
	if (!scenery.records)
	{
		scenery.records = records;
		scenery.count = count;
		scenery_forget();
		scenery.built = TRUE;
		return;
	}
	memcpy(scenery.records, records, count * sizeof(struct scenery_record));
	scenery_free(records);
	scenery.count = count;
	scenery.cluster_count = cluster_total;
	scenery.cluster_start = (short *)malloc((cluster_total + 1) * sizeof(short));
	if (scenery.cluster_start)
	{
		memset(scenery.cluster_start, 0, (cluster_total + 1) * sizeof(short));
	}
	for (index = 0, entry = 0; index < count; index++)
	{
		for (cluster = 0; cluster < scenery.records[index].cluster_count; cluster++)
		{
			scenery.cluster_start[scenery.records[index].clusters[cluster] + 1]++;
			entry++;
		}
	}
	scenery.cluster_entries = (short *)malloc((entry > 0 ? entry : 1) * sizeof(short));
	if (!scenery.cluster_start || !scenery.cluster_entries)
	{
		scenery_forget();
		scenery.built = TRUE;
		return;
	}
	for (cluster = 0; cluster < cluster_total; cluster++)
	{
		scenery.cluster_start[cluster + 1] += scenery.cluster_start[cluster];
	}
	{
		short *fill = (short *)malloc(cluster_total * sizeof(short));

		if (!fill)
		{
			scenery_forget();
			scenery.built = TRUE;
			return;
		}
		memset(fill, 0, cluster_total * sizeof(short));
		for (index = 0; index < count; index++)
		{
			for (cluster = 0; cluster < scenery.records[index].cluster_count; cluster++)
			{
				short at = scenery.records[index].clusters[cluster];

				scenery.cluster_entries[scenery.cluster_start[at] + fill[at]++] = index;
			}
		}
		scenery_free(fill);
	}
	scenery.bytes = count * (sizeof(struct scenery_record) + 2 * SCENERY_NODES * sizeof(real_matrix4x3)) +
		(cluster_total + 1 + entry) * sizeof(short);
	printf("halo: scenery: %d objects taken in %d clusters (%lu bytes)\n", (int)count, (int)cluster_total, scenery.bytes);
}

/* the scenery's states for this frame, and the taken ones marked found so that the game's walk of the clusters leaves
them: after object_marker_begin */
static void scenery_premark(
	void)
{
	short index;

	scenery.active = FALSE;
	scenery.found_count = 0;
	if (!SCENERY_ON || render_shadows || debug_objects || debug_inactive_objects || cinematic_in_progress())
	{
		return;
	}
	if (!scenery.built)
	{
		scenery_build();
	}
	/* (the objects do not change between a frame's views: each checked once a frame) */
	if (scenery.checked_frame != render.frame_index)
	{
		scenery.checked_frame = render.frame_index;
		for (index = 0; index < scenery.count; index++)
		{
			struct scenery_record *record = &scenery.records[index];

			record->live = FALSE;
			if (record->dropped)
			{
				continue;
			}
			if (scenery_record_current(record))
			{
				record->live = TRUE;
				record->misses = 0;
			}
			else
			{
				scenery.fell_back++;
				if (++record->misses >= SCENERY_DROP_AFTER ||
					!scenery_record_read(record, record->object_index))
				{
					record->dropped = TRUE;
					scenery.dropped++;
				}
				else
				{
					scenery.read_again++;
				}
			}
		}
	}
#if !SCENERY_CHECK
	for (index = 0; index < scenery.count; index++)
	{
		if (scenery.records[index].live)
		{
			object_get(scenery.records[index].object_index)->object.magic_number = global_object_marker;
		}
	}
#endif
	scenery.active = TRUE;
}

/* the live ones in view: in a rendered cluster of theirs whose frustum their sphere meets (the game's walk's test) */
static void scenery_find(
	void)
{
	short rendered_cluster_index;

	if (!scenery.active)
	{
		return;
	}
	scenery.serial++;
	for (rendered_cluster_index = 0; rendered_cluster_index < render.rendered_cluster_count; rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster = rendered_cluster_get(rendered_cluster_index);
		short cluster = rendered_cluster->cluster_index;
		short entry;

		if (cluster < 0 || cluster >= scenery.cluster_count)
		{
			continue;
		}
		for (entry = scenery.cluster_start[cluster]; entry < scenery.cluster_start[cluster + 1]; entry++)
		{
			short index = scenery.cluster_entries[entry];
			struct scenery_record *record = &scenery.records[index];

			if (record->live && record->found_serial != scenery.serial &&
				(render.cluster_index == NONE ||
				render_frustum_sphere_visible(&rendered_cluster->frustum, &record->center, record->render_radius)))
			{
				record->found_serial = scenery.serial;
				scenery.found[scenery.found_count++] = index;
			}
		}
	}
	scenery.views++;
	scenery.found_total += scenery.found_count;
	if (scenery.views % 240 == 0)
	{
		printf("halo: scenery: views=%lu found=%lu fell_back=%lu read_again=%lu dropped=%lu (why: gone %lu, flags %lu, "
			"sphere %lu, permutations %lu, functions %lu, nodes %lu)\n", scenery.views, scenery.found_total,
			scenery.fell_back, scenery.read_again, scenery.dropped, scenery_why[0], scenery_why[1], scenery_why[2],
			scenery_why[3], scenery_why[4], scenery_why[5]);
	}
}

#ifdef OCCLUSION_BUILT
/* the found ones through the occlusion test, as occlusion_filter takes each object (a scenery object hidden by the
structure is not drawn: the game's own verdict, the same cache) */
static void scenery_occlude(
	void)
{
	short in, out = 0;
	short view = render.local_player_index;

	if (SCENERY_CHECK || !scenery.active || !scenery.found_count)
	{
		return;
	}
	if (view < 0 || view >= OCCLUSION_VIEWS_NOW)
	{
		view = 0;
	}
	if (!OCCLUSION_ON || render.camera.mirrored || cinematic_in_progress())
	{
		return;
	}
	for (in = 0; in < scenery.found_count; in++)
	{
		short index = scenery.found[in];
		boolean hidden;

		dc_occlusion_stats.objects++;
		dc_occlusion_stats.tested++;
		occlusion_reason = _occlusion_reason_skipped;
		hidden = occlusion_object_hidden(scenery.records[index].object_index, view);
		dc_occlusion_stats.hidden += hidden;
		if (!hidden)
		{
			scenery.found[out++] = index;
		}
	}
	scenery.found_count = out;
}
#endif

#if SCENERY_CHECK
/* the game's walk found the same scenery objects, and the matrices the draw would multiply out are the record's */
static void scenery_check(
	void)
{
	short in, index;

	if (!scenery.active)
	{
		return;
	}
	scenery.check_sets++;
	for (in = 0; in < render_object_globals.rendered_object_count; in++)
	{
		long object_index = render_object_globals.rendered_object_indices[in];

		if (object_get(object_index)->object.type != _object_type_scenery)
		{
			continue;
		}
		for (index = 0; index < scenery.count; index++)
		{
			if (scenery.records[index].object_index == object_index && scenery.records[index].live)
			{
				if (scenery.records[index].found_serial != scenery.serial)
				{
					scenery.check_differ++;
					printf("halo: scenery: check: object %lx found by the game, not by the record (frame %ld)\n",
						(unsigned long)object_index, (long)render.frame_index);
				}
				break;
			}
		}
	}
	for (in = 0; in < scenery.found_count; in++)
	{
		struct scenery_record *record = &scenery.records[scenery.found[in]];
		struct model *model = model_definition_get(record->model_index);
		real_matrix4x3 const *nodes = object_get_node_matrices(record->object_index);
		short node_index, game_found = 0, at;
		real_matrix4x3 fresh;

		for (at = 0; at < render_object_globals.rendered_object_count; at++)
		{
			game_found |= render_object_globals.rendered_object_indices[at] == record->object_index;
		}
		if (!game_found)
		{
			scenery.check_differ++;
			printf("halo: scenery: check: object %lx found by the record, not by the game (frame %ld)\n",
				(unsigned long)record->object_index, (long)render.frame_index);
		}
		for (node_index = 0; node_index < record->node_count; node_index++)
		{
			struct model_node *node = TAG_BLOCK_GET_ELEMENT(&model->nodes, node_index, struct model_node);

			matrix4x3_multiply(&nodes[node_index], &node->runtime_default_inverse_matrix, &fresh);
			if (memcmp(&fresh, &record->relative[node_index], sizeof(fresh)) != 0 ||
				memcmp(&nodes[node_index], &record->source[node_index], sizeof(fresh)) != 0)
			{
				scenery.check_differ++;
				printf("halo: scenery: check: object %lx node %d: the matrices differ (frame %ld)\n",
					(unsigned long)record->object_index, (int)node_index, (long)render.frame_index);
			}
		}
	}
	if (scenery.check_sets % 240 == 0)
	{
		printf("halo: scenery: check: %lu views, %lu found by records, %lu differ\n", scenery.check_sets,
			scenery.found_total, scenery.check_differ);
	}
}
#endif

/* the found ones, as render_object and render_object_list draw one that has no children, no widgets and no effect */
static void scenery_draw(
	struct object_render_data *data)
{
	short in;

	if (SCENERY_CHECK)
	{
		return;
	}
	for (in = 0; in < scenery.found_count; in++)
	{
		struct scenery_record *record = &scenery.records[scenery.found[in]];
		long object_index = record->object_index;
		struct object_datum *object = object_get(object_index);
		struct object_definition *definition = object_definition_get(object->definition_index);
		real level_of_detail_pixels = object_get_level_of_detail_pixels(object_index);
		struct render_model_effect model_effect;

#ifdef HALO_DC_SCENERY_SKIP_PIXELS
		/* port: PROBE (build.py --scenery-skip-pixels N, the cut-tier page): a scenery object whose sphere is under N
		pixels across is not drawn. Never a play disc's */
		if (level_of_detail_pixels < (real)HALO_DC_SCENERY_SKIP_PIXELS)
		{
			continue;
		}
#endif
		data->object_index = object_index;
		data->lighting = object_get_cached_render_lighting(object_index, level_of_detail_pixels);
		if (!editor_preprocess_rendered_object(object_index, data->lighting))
		{
			continue;
		}
		model_effect.type = _render_model_effect_type_none;
		model_effect.modifier_shader = NULL;
		model_effect.modifier_animation.values = NULL;
		model_effect.modifier_animation.colors = NULL;
		data->no_planar_fog =
			render.fog.planar_mode != _render_planar_fog_mode_normal ||
			plane3d_distance_to_point(&render.fog.plane, &object->object.bounding_sphere_center) >
				definition->object.bounding_radius;

#ifdef HALO_DC_PROBE_KINDS
		/* (phase G2's probe: lever S's scenery, each its own kind and definition) */
		dc_kind_enter_object(object_index);
		dc_kind_view(dc_kind_current);
		dc_kinds_look_count(object_index, 1);
#endif
		render_model_use_relative_matrices(record->relative);
		render_model(
			record->model_index,
			level_of_detail_pixels,
			record->source,
			object->object.region_permutations,
			object->object.outgoing_change_colors,
			object->object.outgoing_function_values,
			data->lighting,
			&object->object.bounding_sphere_center,
			object->object.bounding_sphere_radius,
			&model_effect,
			object_index,
			object->object.forced_shader_permutation_index,
			data->no_planar_fog ? FLAG(_render_model_no_planar_fog_bit) : 0);
		render_model_use_relative_matrices(NULL);
	}
#ifdef HALO_DC_PROBE_KINDS
	dc_kind_enter(DC_KIND_SHARED);
#endif
}
#endif

void render_objects(
	void)
{
	struct object_render_data data;
	boolean first_person_pass = FALSE;

	profile_enter(render_objects_section);
#ifdef HALO_DC_PROBE_KINDS
	int kind_saved = dc_kind_enter(DC_KIND_SHARED); /* (phase G2's probe) */
#endif
#ifdef HALO_DC_LEAN_SMALL_CHECK
	dc_lean_small_check_frame(); /* port: (phase S's check) */
#endif
#if defined(LEAN_UNITS_BUILT) && defined(HALO_DC_LEAN_UNITS_CHECK)
	lean_units_check_frame(); /* port: (phase G2B's U: its counts a frame) */
#endif
#ifdef HALO_DC_STATIC_MERGE_CHECK
	sb_check_frame(); /* port: (phase SB's check) */
#endif

	rasterizer_models_begin(FALSE);
#ifdef DC_PRESENT_HIDE_BUILT
	if (render_objects_found)
	{
		render_objects_found = FALSE;
	}
	else
#endif
	{
		/* port: (phase N7's probe) */
		DC_PREP_BEGIN(find_start);
		find_rendered_objects();
		DC_PREP_END(DC_PREP_FIND_OBJECTS, find_start);
		DC_PREP_COUNT(DC_PREP_OBJECTS, render_object_globals.rendered_object_count);
	}

	data.shadow = FALSE;

	do
	{
		if (first_person_pass != rasterizer_debug_options.draw_first_person_weapon_first)
		{
#ifdef HALO_DC_PROBE_KINDS
			dc_kind_enter(DC_KIND_FIRST_PERSON);
			dc_kind_view(DC_KIND_FIRST_PERSON);
			first_person_weapon_draw();
			dc_kind_enter(DC_KIND_SHARED);
#else
			first_person_weapon_draw();
#endif
		}
		else
		{
			process_rendered_objects(&data);
#ifdef SCENERY_BUILT
			scenery_draw(&data); /* port: (lever S) */
#endif
		}

		first_person_pass = !first_person_pass;
	}
	while (first_person_pass);

	rasterizer_models_end();
#ifdef HALO_DC_PROBE_KINDS
	dc_kind_leave(kind_saved);
#endif

	profile_exit(render_objects_section);

	return;
}

/* port: port/linux/game/first_person_legs.c */
boolean first_person_legs_wanted(long object_index);
real_matrix4x3 const *first_person_legs_node_matrices(long object_index, real_matrix4x3 const *nodes);
/* port: port/linux/game/shield_color.c */
real_rgb_color const *shield_color_colors(long unit_index, real_rgb_color const *colors);

void render_object_shadows(
	void)
{
	profile_enter(render_object_shadows_section);

	if (render_shadows)
	{
		struct object_render_data data;

		rasterizer_environment_shadows_begin();

		data.shadow = TRUE;
		process_rendered_objects(&data);

		rasterizer_environment_shadows_end();
	}

	profile_exit(render_object_shadows_section);

	return;
}

/* ---------- private code */

static boolean object_is_first_person_camera(
	long object_index)
{
	long unit_index = (local_player_get_player_index(render.local_player_index) == NONE)
		? NONE
		: player_get(local_player_get_player_index(render.local_player_index))->unit_index;

	return (unit_index == object_index &&
		director_get_perspective(render.local_player_index) ==
			_director_perspective_first_person) ||
		scripted_camera_object_is_first_person_camera(object_index);
}

#ifdef SCENERY_CULL_BUILT
/* the type's class, made at its first sight and kept for the map; WHY and the numbers said when the list is wanted */
static unsigned char scenery_cull_class_make(
	long definition_index,
	boolean say,
	long instances,
	real_point3d const *first_at)
{
	struct object_definition const *definition = object_definition_get(definition_index);
	real diameter = definition->object.bounding_radius * 2.0f;
	long opaque = 0, see_through = 0, parts = 0;
	boolean solid = definition->object.collision_model.index != NONE;
	boolean big = diameter >= HALO_DC_SCENERY_CULL_COVER;
	boolean see_through_model, doubtful = FALSE;
	unsigned char klass;
	char const *why;

	char const *name = tag_name_strip_path(tag_get_name(definition_index));

	if (definition->object.model.index != NONE)
	{
		parts = model_see_through_census(definition->object.model.index, &opaque, &see_through);
	}
	see_through_model = parts > 0 && see_through * 100 >= (opaque + see_through) * SCENERY_SEE_THROUGH_PERCENT;
	if (strstr(name, "beacon") || strstr(name, "arrow") || strstr(name, "teleporter"))
	{
		/* (the fork, 2026-11-03: gameplay markers and the teleporters, always drawn, even tiny) */
		klass = _scenery_cull_protected;
		why = "a gameplay marker (a beacon, an arrow or a teleporter)";
	}
	else if (!big)
	{
		klass = _scenery_cull_cullable;
		why = "too small to hide a player";
	}
	else if (see_through_model && opaque > 0 && diameter >= SCENERY_TREE_DIAMETER)
	{
		/* (a tree: mostly leaf cards, but its trunk is opaque and tall enough to hide a player: the user, 2026-11-03,
		"a rock or a tree is not see-through") */
		klass = _scenery_cull_protected;
		why = "a tree: an opaque trunk under see-through leaves";
		doubtful = TRUE;
	}
	else if (see_through_model)
	{
		/* (the user, 2026-11-03: a player can be seen through foliage, so it is no cover, solid or not; a solid one
		is said, in case it is something else) */
#ifdef HALO_DC_SCENERY_CULL_PROTECT_FOLIAGE
		klass = _scenery_cull_protected;
		why = "see-through foliage (protected: --scenery-cull-protect-foliage)";
#else
		klass = _scenery_cull_cullable;
		why = solid ? "see-through foliage, solid: a player can be seen through it" : "see-through foliage: a player can be seen through it";
#endif
		doubtful = solid;
	}
	else
	{
		klass = _scenery_cull_protected;
		if (see_through > 0)
		{
			why = "part see-through, part opaque";
			doubtful = TRUE;
		}
		else
		{
			why = solid ? "opaque, solid, big enough to hide a player" : "opaque, big enough to hide a player";
		}
	}
	if (say)
	{
		printf("halo: scenery cull: %-9s %-40s x%ld diameter %.2f radius %.2f solid %d parts %ld tris opaque %ld see-through %ld%s: %s (first at %.1f,%.1f,%.1f)\n",
			klass == _scenery_cull_protected ? "PROTECTED" : "cullable",
			name, instances, diameter, definition->object.bounding_radius,
			solid, parts, opaque, see_through, doubtful ? " DOUBTFUL" : "", why,
			first_at ? first_at->x : 0.0f, first_at ? first_at->y : 0.0f, first_at ? first_at->z : 0.0f);
	}

	return klass;
}

static unsigned char scenery_cull_class(
	long definition_index)
{
	short index;

	for (index = 0; index < scenery_cull_type_count; index++)
	{
		if (scenery_cull_types[index].definition == definition_index)
		{
			return scenery_cull_types[index].klass;
		}
	}
	if (scenery_cull_type_count >= SCENERY_CULL_TYPES)
	{
		return _scenery_cull_protected;
	}
	scenery_cull_types[scenery_cull_type_count].definition = definition_index;
	scenery_cull_types[scenery_cull_type_count].klass = scenery_cull_class_make(definition_index, FALSE, 0, NULL);

	return scenery_cull_types[scenery_cull_type_count++].klass;
}

/* the check build: each type of the map, once, with how many instances */
static void scenery_cull_list(
	void)
{
	struct object_iterator iterator;
	long definitions[SCENERY_CULL_TYPES], counts[SCENERY_CULL_TYPES];
	real_point3d first_at[SCENERY_CULL_TYPES];
	short count = 0, index, at;

	scenery_cull_listed = TRUE;
	object_iterator_new(&iterator, _object_mask_scenery, 0);
	while (object_iterator_next(&iterator))
	{
		long definition_index = object_get(iterator.index)->definition_index;

		for (at = 0; at < count && definitions[at] != definition_index; at++);
		if (at == count && count < SCENERY_CULL_TYPES)
		{
			definitions[count] = definition_index;
			first_at[count] = object_get(iterator.index)->object.bounding_sphere_center;
			counts[count++] = 0;
		}
		if (at < count)
		{
			counts[at]++;
		}
	}
	printf("halo: scenery cull: list: %d scenery types (cover %.2f world units across, %.0f px, back at %.0f)\n", (int)count,
		(double)HALO_DC_SCENERY_CULL_COVER, (double)HALO_DC_SCENERY_CULL_PIXELS,
		(double)(HALO_DC_SCENERY_CULL_PIXELS * SCENERY_CULL_RETURN_FACTOR));
	for (index = 0; index < count; index++)
	{
		scenery_cull_class_make(definitions[index], TRUE, counts[index], &first_at[index]);
	}
	printf("halo: scenery cull: list: done\n");
}

/* a cullable scenery object that is small on screen (with the hysteresis): TRUE leaves it out of the view's objects */
static boolean scenery_cull_object(
	long object_index)
{
	unsigned char *state;
	long bit = object_index & (SCENERY_CULL_OBJECTS - 1);
	short view = render.local_player_index;
	real pixels;
	boolean culled;

	if (view < 0 || view >= SCENERY_CULL_VIEWS)
	{
		view = 0;
	}
	if (scenery_cull_class(object_peek(object_index)->definition_index) != _scenery_cull_cullable) /* port: (phase W) reads */
	{
		scenery_cull_protected_seen++;
		return FALSE;
	}
	state = &scenery_cull_state[view][bit >> 3];
	culled = (*state >> (bit & 7)) & 1;
	pixels = object_get_level_of_detail_pixels(object_index);
	scenery_cull_considered++;
	if (culled)
	{
		if (pixels >= HALO_DC_SCENERY_CULL_PIXELS * SCENERY_CULL_RETURN_FACTOR)
		{
			*state &= (unsigned char)~(1 << (bit & 7));
			culled = FALSE;
		}
	}
	else if (pixels < HALO_DC_SCENERY_CULL_PIXELS)
	{
		*state |= (unsigned char)(1 << (bit & 7));
		culled = TRUE;
	}
	scenery_cull_culled += culled;

	return culled;
}

static void scenery_cull_filter(
	void)
{
	short in, out = 0;

#ifdef HALO_DC_SCENERY_CULL_LIST
	if (!scenery_cull_listed)
	{
		scenery_cull_list();
	}
#endif
	if (!SCENERY_CULL_ON || render.camera.mirrored || cinematic_in_progress())
	{
		return;
	}
	for (in = 0; in < render_object_globals.rendered_object_count; in++)
	{
		long object_index = render_object_globals.rendered_object_indices[in];

		if (object_peek(object_index)->object.type == _object_type_scenery && scenery_cull_object(object_index)) /* port: (phase W) reads */
		{
			continue;
		}
		render_object_globals.rendered_object_indices[out++] = object_index;
	}
	render_object_globals.rendered_object_count = out;
	if (!(++scenery_cull_views % 240))
	{
#ifndef HALO_DC_PERF_HEADLESS /* (port: not printed in a --perf-headless build, which prints nothing periodic while it measures) */
		printf("halo: scenery cull: %lu views: %lu cullable scenery seen, %lu culled, %lu protected seen\n", scenery_cull_views,
			scenery_cull_considered, scenery_cull_culled, scenery_cull_protected_seen);
#endif
		scenery_cull_considered = scenery_cull_culled = scenery_cull_protected_seen = 0;
	}
}

static void scenery_cull_forget(
	void)
{
	scenery_cull_type_count = 0;
	scenery_cull_listed = FALSE;
	memset(scenery_cull_state, 0, sizeof(scenery_cull_state));
}
#endif

/* port: phase FS (convert --trim-fold-fixtures; an internal note): a light fixture the
converter drew as structure (its placement marked FOLD: device_light_fixtures.c) is left out of the views' rendered
objects, so its preparation, its draw and its cone's group are not made. It is still placed: it collides, ticks and
lights as before. A map converted without the switch marks none */
void render_objects_folded_fixture_add(
	long object_index)
{
	if (folded_fixture_count < FOLDED_FIXTURES_MAXIMUM)
	{
		folded_fixtures[folded_fixture_count++] = object_index;
	}
	else
	{
		/* (past the room: drawn as an object as well as structure) */
		error(_error_silent, "folded light fixtures: more than %d", FOLDED_FIXTURES_MAXIMUM);
	}

	return;
}

void render_objects_folded_fixture_remove(
	long object_index)
{
	short index;

	for (index = 0; index < folded_fixture_count; index++)
	{
		if (folded_fixtures[index] == object_index)
		{
			folded_fixtures[index] = folded_fixtures[--folded_fixture_count];
			break;
		}
	}

	return;
}

static void folded_fixtures_filter(
	void)
{
	short in, out = 0, k;

	for (in = 0; in < render_object_globals.rendered_object_count; in++)
	{
		long object_index = render_object_globals.rendered_object_indices[in];

		for (k = 0; k < folded_fixture_count && folded_fixtures[k] != object_index; k++)
			;
		if (k == folded_fixture_count)
		{
			render_object_globals.rendered_object_indices[out++] = object_index;
		}
	}
	render_object_globals.rendered_object_count = out;

	return;
}

static void find_rendered_objects(
	void)
{
	object_marker_begin();
#ifdef SCENERY_BUILT
	scenery_premark(); /* port: (lever S) */
#endif

#if defined(HALO_DC_OBJECTS_WALKED_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
	structure_visibility_find_objects_kept(&collideable_object_cluster_partition); /* port: (--objects-walked-once) */
#endif
	render_object_globals.rendered_object_count = structure_visibility_find_objects(
		render_object_globals.rendered_object_indices,
		MAXIMUM_RENDERED_OBJECTS,
		cluster_get_first_collideable_object,
		cluster_get_next_collideable_object,
		object_get_render_bounding_sphere,
		object_unmarked_function,
		object_mark_function);

#if defined(HALO_DC_OBJECTS_WALKED_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
	structure_visibility_find_objects_kept(&noncollideable_object_cluster_partition); /* port: (--objects-walked-once) */
#endif
	render_object_globals.rendered_object_count += structure_visibility_find_objects(
		&render_object_globals.rendered_object_indices[
			render_object_globals.rendered_object_count],
		MAXIMUM_RENDERED_OBJECTS - render_object_globals.rendered_object_count,
		cluster_get_first_noncollideable_object,
		cluster_get_next_noncollideable_object,
		object_get_render_bounding_sphere,
		object_unmarked_function,
		object_mark_function);

	object_marker_end();
	if (folded_fixture_count)
	{
		folded_fixtures_filter(); /* port: (phase FS, above) */
	}
#ifdef SCENERY_BUILT
	scenery_find(); /* port: (lever S) */
	scenery_occlude();
#if SCENERY_CHECK
	scenery_check();
#endif
#endif

#ifdef HALO_DC_SCENERY_SKIP_PROBE
	/* port: PROBE (build.py --scenery-skip-probe, lever S's sizing): the scenery left out of the rendered objects in
	odd frames before the occlusion test, so the cache model's per-function cycles of an odd and an even frame
	differ by what the scenery costs to find, test, set up and draw. Never a play disc's */
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */

		if (halo_dc_frames_presented & 1)
		{
			short in, out = 0;

			for (in = 0; in < render_object_globals.rendered_object_count; in++)
			{
				long object_index = render_object_globals.rendered_object_indices[in];
				short type = object_get(object_index)->object.type;

				if (type != _object_type_scenery && type != _object_type_sound_scenery)
				{
					render_object_globals.rendered_object_indices[out++] = object_index;
				}
			}
			render_object_globals.rendered_object_count = out;
		}
	}
#endif

#ifdef SCENERY_CULL_BUILT
	scenery_cull_filter(); /* port: (the scenery cull, above) */
#endif
#ifdef OCCLUSION_BUILT
	occlusion_filter(); /* port: (above) */
#endif

	if (render_object_globals.rendered_object_count == MAXIMUM_RENDERED_OBJECTS &&
		!reported_rendered_object_overflow)
	{
		error(_error_silent, "MAXIMUM_RENDERED_OBJECTS exceeded.");
		reported_rendered_object_overflow = TRUE;
	}

	return;
}

static real object_get_level_of_detail_pixels(
	long object_index)
{
	real_point3d center;
	real radius;
	real pixels;
	DC_PREP_BEGIN(lod_start); /* port: (phase N7's probe) */

	if (cinematic_in_progress() &&
		TEST_FLAG(object_get(object_index)->object.flags, _object_movie_star_bit))
	{
		return REAL_MAX;
	}

	object_get_bounding_sphere(object_index, &center, &radius);

	pixels = render_frustum_sphere_diameter_in_pixels(&render.frustum, &center, radius);
	DC_PREP_END(DC_PREP_LOD, lod_start);
	return pixels;
}

#ifdef LEAN_UNITS_BUILT
#ifdef HALO_DC_LEAN_UNITS_CHECK
/* (the check's counts a frame: taken units, vehicles, others (held weapons, riders' and the rest); refused for the
effect, for a modifier not at rest, by the lean path) */
static unsigned long lean_units_taken[3], lean_units_refused[3];

static void lean_units_check_frame(
	void)
{
	static unsigned long frame = ~0UL;
	unsigned long now = halo_dc_frames_presented;

	if (now != frame)
	{
		if (frame != ~0UL)
		{
			printf("leanunits: frame=%lu on=%lu taken units=%lu vehicles=%lu others=%lu refused effect=%lu "
				"modifier=%lu lean=%lu\n", frame, frame & 1, lean_units_taken[0], lean_units_taken[1],
				lean_units_taken[2], lean_units_refused[0], lean_units_refused[1], lean_units_refused[2]);
		}
		csmemset(lean_units_taken, 0, sizeof(lean_units_taken));
		csmemset(lean_units_refused, 0, sizeof(lean_units_refused));
		frame = now;
	}
}
#define LEAN_UNITS_COUNT(table, index) ((table)[index]++)
#else
#define LEAN_UNITS_COUNT(table, index) ((void)0)
#endif

/* port: phase G2B's U (build.py --lean-units; above): render_object_list's draw of an object's own model by
render_model_lean_effect, with the arguments it passes render_model, where the effect is none and its modifier shader
(the unit's shield, inherited by what it holds) none or at rest: dc_native_model_begin then draws no modifier pass
(modifier_visible), so the TA words are the same. No debug display, not mirrored. FALSE: not taken, nothing done */
static boolean render_object_list_lean(
	struct object_render_data *data,
	struct object_datum const *object,
	struct object_definition *definition,
	real level_of_detail_pixels,
	real_matrix4x3 const *node_matrices,
	struct render_model_effect const *model_effect,
	long object_index)
{
	if (model_effect->type != _render_model_effect_type_none || debug_objects || debug_inactive_objects ||
		render.camera.mirrored || !data->lighting || !node_matrices)
	{
		LEAN_UNITS_COUNT(lean_units_refused, 0);
		return FALSE;
	}
	if (model_effect->modifier_shader)
	{
		real const *values = model_effect->modifier_animation.values;

		/* (dc_xbox_native.c's modifier_visible: one of the first four function values not 0) */
		if (!values || values[0] != 0.0f || values[1] != 0.0f || values[2] != 0.0f || values[3] != 0.0f)
		{
			LEAN_UNITS_COUNT(lean_units_refused, 1);
			return FALSE;
		}
	}
	if (!render_model_lean_effect(
		definition->object.model.index,
		level_of_detail_pixels,
		node_matrices,
		object->object.region_permutations,
		object->object.outgoing_change_colors,
		object->object.outgoing_function_values,
		data->lighting,
		&object->object.bounding_sphere_center,
		object->object.bounding_sphere_radius,
		model_effect,
		object_index,
		object->object.forced_shader_permutation_index,
		data->no_planar_fog ? FLAG(_render_model_no_planar_fog_bit) : 0))
	{
		LEAN_UNITS_COUNT(lean_units_refused, 2);
		return FALSE;
	}
	LEAN_UNITS_COUNT(lean_units_taken, object->object.type == _object_type_vehicle ? 1 :
		TEST_FLAG(_object_mask_unit, object->object.type) ? 0 : 2);
	return TRUE;
}
#endif

static void render_object_list(
	struct object_render_data *data,
	struct render_model_effect const *parent_model_effect,
	long object_index)
{
	while (object_index != NONE)
	{
		struct object_datum const *object = object_peek(object_index); /* port: (phase W) reads */
		/* port: the player's own legs, seen looking down in first person
		(port/linux/game/first_person_legs.c): its body drawn from the waist
		down, nothing it carries */
		boolean legs = !data->shadow && !render.camera.mirrored &&
			object_is_first_person_camera(object_index) && first_person_legs_wanted(object_index);
		real_matrix4x3 const *node_matrices = legs ?
			first_person_legs_node_matrices(object_index, object_get_node_matrices(object_index)) :
			object_peek_node_matrices(object_index); /* port: (phase W) reads */

#ifdef HALO_DC_PROBE_N140
		/* PROBE (phase N140's bound HW, dc_bench.h; never a play build): at 3 and 4 views an item another object holds
		(a player's weapon) not drawn */
		if (DC_N140(DC_N140_HELD_OUT) && !data->shadow && main_get_window_count() >= DC_N140_MIN_VIEWS &&
			TEST_FLAG(_object_mask_item, object->object.type) && object->object.parent_object_index != NONE)
		{
			object_index = object->object.next_object_index;
			continue;
		}
#endif

		if (!object_is_first_person_camera(object_index) || render.camera.mirrored || (legs && node_matrices))
		{
			struct render_model_effect model_effect;

			if (!data->shadow)
			{
				match_assert(
					"c:\\halo\\SOURCE\\render\\render_objects.c",
					390,
					parent_model_effect);

				model_effect = *parent_model_effect;

				/* a modifier effect is not inherited by an object's children */
				if (parent_model_effect->type == _render_model_effect_type_modifier)
				{
					model_effect.type = _render_model_effect_type_none;
					model_effect.modifier_shader = NULL;
					model_effect.modifier_animation.values = NULL;
					model_effect.modifier_animation.colors = NULL;
				}
				else
				{
					/* January copies the parent effect again on this path (a second block copy in
					   both the PC and Xbox builds) */
					model_effect = *parent_model_effect;
				}
			}

			if (!TEST_FLAG(object->object.flags, _object_invisible_bit))
			{
				struct object_definition *definition =
					object_definition_get(object->definition_index);
				real level_of_detail_pixels = object_get_level_of_detail_pixels(object_index);

				match_assert(
					"c:\\halo\\SOURCE\\render\\render_objects.c",
					415,
					data->lighting);

				if (!data->shadow)
				{
					if (definition->object.modifier_shader.index != NONE)
					{
						model_effect.modifier_shader = shader_definition_get(
							definition->object.modifier_shader.index);
						if (shader_type_is_valid_for_modifier(
							model_effect.modifier_shader->base.type))
						{
							/* port: a local player's shield in the color
							chosen for it (port/linux/game/shield_color.c) */
							model_effect.modifier_animation.colors =
								TEST_FLAG(_object_mask_unit, object->object.type) ?
									shield_color_colors(object_index, object->object.outgoing_change_colors) :
									object->object.outgoing_change_colors;
							model_effect.modifier_animation.values =
								object->object.outgoing_function_values;
#ifdef HALO_DC_PROBE_FN_FORCE
							/* PROBE (phase FN, never a play build): every unit's flare on at full strength (the look check's
							pictures, the same in both builds) */
							if (TEST_FLAG(_object_mask_unit, object->object.type))
							{
								static real const fn_force[8] = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };

								model_effect.modifier_animation.values = fn_force;
							}
#endif
						}
						else
						{
							error(
								_error_silent,
								"### ERROR invalid modifier shader",
								model_effect.modifier_shader->base.type);
							model_effect.modifier_shader = NULL;
						}
					}

#ifdef HALO_DC_FLARE_HALF_RATE
					/* port: (phase SF's FLH, build.py --flare-half-rate, N172's FLH; on by default; 2 views too since 2026-12-14,
					DC_FLH_MIN_VIEWS) at 3 and 4 (and 2)
					views a unit's modifier (its shield's flare) is drawn every other frame, alternating by object: half
					the flares a frame, each at 15 Hz at the console's 30. Rendering only */
					if (main_get_window_count() >= DC_FLH_MIN_VIEWS && TEST_FLAG(_object_mask_unit, object->object.type) &&
						((DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) ^ render.frame_index) & 1) &&
						!DC_FLARE_HALF_RATE_OFF /* (phase FN's A/B: FLH off in its window) */)
					{
						model_effect.modifier_shader = NULL;
					}
#endif
#ifdef HALO_DC_PROBE_N178_SHF
					/* PROBE (phase N178, never a play build): a unit's modifier (its shield's flare) not drawn */
					if (TEST_FLAG(_object_mask_unit, object->object.type))
						model_effect.modifier_shader = NULL;
#endif
#ifdef HALO_DC_PROBE_N140
					/* PROBE (phase N140's bound SH, dc_bench.h; never a play build): at 3 and 4 views a unit's modifier
					(its shield's flare) not drawn */
					if (DC_N140(DC_N140_SHIELDS_OUT) && main_get_window_count() >= DC_N140_MIN_VIEWS &&
						TEST_FLAG(_object_mask_unit, object->object.type))
					{
						model_effect.modifier_shader = NULL;
					}
#endif
					if (TEST_FLAG(_object_mask_unit, object->object.type))
					{
						struct unit_datum *unit = unit_get(object_index);

						if (unit->unit.active_camouflage > 0.f)
						{
							model_effect.type =
								_render_model_effect_type_active_camouflage;
							model_effect.source_object_index = object_index;
							model_effect.source_object_centroid =
								object->object.bounding_sphere_center;
							model_effect.intensity = unit->unit.active_camouflage;
							model_effect.parameter =
								unit->unit.active_camouflage_super_amount;
						}
					}

					if (TEST_FLAG(
						definition->object.flags,
						_object_transparency_self_occludes_bit))
					{
						model_effect.type = _render_model_effect_type_modifier;
						model_effect.source_object_index = object_index;
						model_effect.source_object_centroid =
							object->object.bounding_sphere_center;
					}

					{
						struct object_header_datum *object_header =
							object_header_get(object_index);
						char name[512];
						real_point3d text_point;

						if (debug_inactive_objects &&
							object->object.parent_object_index == NONE &&
							!TEST_FLAG(object_header->flags, _object_header_active_bit) &&
							definition->object.model.index != NONE)
						{
							/* point_from_line3d(center, global_up3d, 0.2f, &text_point), expanded so this
							   object does not emit the real_math.h point_from_line3d COMDAT */
							real_point3d const *center = &object->object.bounding_sphere_center;

							text_point.x = global_up3d->i * 0.2f + center->x;
							text_point.y = global_up3d->j * 0.2f + center->y;
							text_point.z = global_up3d->k * 0.2f + center->z;

							sprintf(
								name,
								"inactive %s",
								tag_name_strip_path(tag_get_name(object->definition_index)));

							render_debug_point(
								FALSE,
								center,
								object->object.bounding_sphere_radius,
								global_real_argb_blue);
							render_debug_string_at_point(
								FALSE,
								&text_point,
								name,
								global_real_argb_blue);
						}
					}

#if defined(HALO_DC_PLAYER_LOD_2V) || defined(HALO_DC_PROBE_N159_LOD50) || defined(HALO_DC_PROBE_N159_LOD70) || \
	defined(HALO_DC_PROBE_N159_GALLERY)
					/* port: --player-lod-2v (phase N159, the project plan D255; built, off): at exactly 2 views
					a biped's geometry chosen at its size times 0.7 more (D238's 0.5 times it); drawn or not as before.
					PROBE (N159's pictures and costs; never a play build): _LOD50 0.5, _LOD70 0.7, _GALLERY the frozen
					fight's states (dc_game_test.c: 1, 0.7, 0.5, 1) */
					extern float halo_dc_lod_scale;
					short main_get_window_count(void);
#if defined(HALO_DC_PROBE_N159_LOD50) || defined(HALO_DC_PROBE_N159_LOD70) || defined(HALO_DC_PROBE_N159_GALLERY)
					extern int dc_n159_lod_state;
					static float const n159_factors[] = { 1.0f, 0.7f, 0.5f };
#define N159_LOD_FACTOR n159_factors[dc_n159_lod_state]
#else
#define N159_LOD_FACTOR 0.7f
#endif
					float n159_lod_kept = halo_dc_lod_scale;

					if (object->object.type == _object_type_biped && main_get_window_count() == 2)
						halo_dc_lod_scale *= N159_LOD_FACTOR;
#undef N159_LOD_FACTOR
#endif
#ifdef HALO_DC_SMALL_GLASS_PASS
					/* port: (phase SGP) as the lean draw's */
					halo_dc_small_glass = !data->shadow && SGP_SMALL(object, level_of_detail_pixels);
#endif
#ifdef HALO_DC_FAR_TRANSPARENT_CUT
					/* port: (phase VL's FV3, --far-transparent-cut) a vehicle's size in this view, which
					render_model_transparent_parts reads (models.c): under 20 px its transparent parts are not drawn */
					halo_dc_far_vehicle_pixels = object->object.type == _object_type_vehicle ? level_of_detail_pixels :
						REAL_MAX;
#endif
#ifdef HALO_DC_PROBE_VL_SIZES
					/* PROBE (phase VL's pictures; never a play build): each vehicle's size in pixels in this view and the
					screen point of its bounding sphere's centre, every 64th frame shown */
					if (object->object.type == _object_type_vehicle && !data->shadow)
					{
						extern volatile unsigned long halo_dc_frames_presented;
						real_point2d vl_screen;

						if (!(halo_dc_frames_presented & 63) && render_camera_world_to_screen(&render.camera, &render.frustum,
							&object->object.bounding_sphere_center, &vl_screen))
						{
							printf("vlsize: frame=%lu view=%d object=%ld pixels=%.1f x=%.1f y=%.1f viewport=%d,%d,%d,%d "
								"world=%.2f,%.2f,%.2f eye=%.2f,%.2f,%.2f\n",
								halo_dc_frames_presented, (int)render.local_player_index, object_index,
								(double)level_of_detail_pixels, (double)vl_screen.x, (double)vl_screen.y,
								render.camera.viewport_bounds.x0, render.camera.viewport_bounds.y0,
								render.camera.viewport_bounds.x1, render.camera.viewport_bounds.y1,
								(double)object->object.bounding_sphere_center.x, (double)object->object.bounding_sphere_center.y,
								(double)object->object.bounding_sphere_center.z, (double)render.camera.position.x,
								(double)render.camera.position.y, (double)render.camera.position.z);
						}
					}
#endif
#ifdef LEAN_UNITS_BUILT
					/* port: (phase G2B's U) the object's own model by S's short path, when it takes it */
					if (!(LEAN_UNITS_ON && !legs && render_object_list_lean(data, object, definition,
						level_of_detail_pixels, node_matrices, &model_effect, object_index)))
#endif
					render_model(
						definition->object.model.index,
						level_of_detail_pixels,
						node_matrices,
						object->object.region_permutations,
						object->object.outgoing_change_colors,
						object->object.outgoing_function_values,
						data->lighting,
						&object->object.bounding_sphere_center,
						object->object.bounding_sphere_radius,
						&model_effect,
						object_index,
						object->object.forced_shader_permutation_index,
						data->no_planar_fog ? FLAG(_render_model_no_planar_fog_bit) : 0);
#if defined(HALO_DC_PLAYER_LOD_2V) || defined(HALO_DC_PROBE_N159_LOD50) || defined(HALO_DC_PROBE_N159_LOD70) || \
	defined(HALO_DC_PROBE_N159_GALLERY)
					halo_dc_lod_scale = n159_lod_kept;
#endif
#ifdef HALO_DC_FAR_TRANSPARENT_CUT
					halo_dc_far_vehicle_pixels = REAL_MAX;
#endif
#ifdef HALO_DC_SMALL_GLASS_PASS
					halo_dc_small_glass = 0;
#endif

					if (debug_objects)
					{
						object_type_render_debug(object_index);
					}
				}
				else
				{
					render_model(
						definition->object.model.index,
						level_of_detail_pixels * 0.3f,
						node_matrices,
						object->object.region_permutations,
						object->object.outgoing_change_colors,
						object->object.outgoing_function_values,
						data->lighting,
						&object->object.bounding_sphere_center,
						object->object.bounding_sphere_radius,
						NULL,
						object_index,
						object->object.forced_shader_permutation_index,
						FLAG(_render_model_shadow_bit));
				}
			}

			if (!data->shadow && !legs && object->object.first_widget_index != NONE)
			{
				struct render_animation animation;

				animation.colors = object->object.outgoing_change_colors;
				animation.values = object->object.outgoing_function_values;
#ifdef HALO_DC_FAR_ANTENNA_CUT
				/* port: (phase VL's FV1, --far-antenna-cut) the object's size in this view, which antenna_render
				reads (antenna.c): under 40 px its antenna is not drawn */
				halo_dc_far_antenna_pixels = object_get_level_of_detail_pixels(object_index);
#endif
				widgets_render(object_index, data->lighting, &animation);
#ifdef HALO_DC_FAR_ANTENNA_CUT
				halo_dc_far_antenna_pixels = REAL_MAX;
#endif
			}

			if (object->object.first_child_object_index != NONE && !legs)
			{
				render_object_list(
					data,
					data->shadow ? NULL : &model_effect,
					object->object.first_child_object_index);
			}
		}

		object_index = object->object.next_object_index;
	}

	return;
}

static void interpolate_real_rgb_color(
	union real_rgb_color *color,
	union real_rgb_color const *desired_color,
	real maximum_delta)
{
	color->red += PIN(
		desired_color->red - color->red,
		-maximum_delta,
		maximum_delta);

	color->green += PIN(
		desired_color->green - color->green,
		-maximum_delta,
		maximum_delta);

	color->blue += PIN(
		desired_color->blue - color->blue,
		-maximum_delta,
		maximum_delta);

	return;
}

static void interpolate_real_argb_color(
	union real_argb_color *color,
	union real_argb_color const *desired_color,
	real maximum_delta)
{
	color->alpha += PIN(
		desired_color->alpha - color->alpha,
		-maximum_delta,
		maximum_delta);

	color->red += PIN(
		desired_color->red - color->red,
		-maximum_delta,
		maximum_delta);

	color->green += PIN(
		desired_color->green - color->green,
		-maximum_delta,
		maximum_delta);

	color->blue += PIN(
		desired_color->blue - color->blue,
		-maximum_delta,
		maximum_delta);

	return;
}

static void interpolate_normal(
	real_vector3d *normal,
	real_vector3d const *desired_normal,
	real maximum_delta)
{
	normal->i += PIN(
		desired_normal->i - normal->i,
		-maximum_delta,
		maximum_delta);

	normal->j += PIN(
		desired_normal->j - normal->j,
		-maximum_delta,
		maximum_delta);

	normal->k += PIN(
		desired_normal->k - normal->k,
		-maximum_delta,
		maximum_delta);

	normalize3d(normal);

	return;
}

static boolean render_object_shadow_begin(
	struct object_render_data *data,
	real level_of_detail)
{
	real_point3d center;
	real radius;
	real_vector3d shadow_right;
	union real_rgb_color shadow_color;
	struct object_datum *object;
	real shadow_intensity = level_of_detail;

	object_get_bounding_sphere(data->object_index, &center, &radius);

	perpendicular3d(&data->lighting->shadow_vector, &shadow_right);
	normalize3d(&shadow_right);
	matrix4x3_from_point_and_vectors(
		&data->shadow_matrix,
		&center,
		&shadow_right,
		&data->lighting->shadow_vector);

	shadow_color = data->lighting->shadow_color;

	object = object_get(data->object_index);
	if (TEST_FLAG(_object_mask_unit, object->object.type))
	{
		struct unit_datum *unit = unit_get(data->object_index);

		if (unit->unit.active_camouflage > 0.f)
		{
			shadow_intensity = (1.f - unit->unit.active_camouflage) * level_of_detail;
		}
	}

	shadow_color.red = shadow_color.red * shadow_intensity + (1.f - shadow_intensity);
	shadow_color.green = shadow_color.green * shadow_intensity + (1.f - shadow_intensity);
	shadow_color.blue = shadow_color.blue * shadow_intensity + (1.f - shadow_intensity);

	return rasterizer_environment_shadow_begin(
		data->object_index,
		&data->shadow_matrix,
		&shadow_color,
		radius,
		&data->shadow_bounding_radius);
}

static void shadow_volume_plane_pair(
	real_vector3d const *normal,
	real_point3d const *point,
	real_plane3d *plane,
	real_plane3d *opposite_plane)
{
	plane->n = *normal;
	plane->d = dot_product3d(normal, (real_vector3d const *)point);
	negate_vector3d(&plane->n, &opposite_plane->n);
	opposite_plane->d = -plane->d;

	return;
}

static void render_object_shadow_end(
	struct object_render_data *data)
{
	real_plane3d shadow_volume_planes[NUMBER_OF_SHADOW_VOLUME_PLANES];
	real_rectangle3d shadow_volume_bounds;

	shadow_volume_plane_pair(
		&data->shadow_matrix.up,
		&data->shadow_matrix.position,
		&shadow_volume_planes[0],
		&shadow_volume_planes[1]);
	shadow_volume_planes[0].d -= data->shadow_bounding_radius * 0.5f;
	shadow_volume_planes[1].d -= data->shadow_bounding_radius * 4.f;

	shadow_volume_plane_pair(
		&data->shadow_matrix.forward,
		&data->shadow_matrix.position,
		&shadow_volume_planes[2],
		&shadow_volume_planes[3]);
	shadow_volume_planes[2].d -= data->shadow_bounding_radius;
	shadow_volume_planes[3].d -= data->shadow_bounding_radius;

	shadow_volume_plane_pair(
		&data->shadow_matrix.left,
		&data->shadow_matrix.position,
		&shadow_volume_planes[4],
		&shadow_volume_planes[5]);
	shadow_volume_planes[4].d -= data->shadow_bounding_radius;
	shadow_volume_planes[5].d -= data->shadow_bounding_radius;

	shadow_volume_bounds.x1 =
		ABS(data->shadow_matrix.forward.i) + ABS(data->shadow_matrix.left.i);
	shadow_volume_bounds.x0 = -shadow_volume_bounds.x1;
	shadow_volume_bounds.y1 =
		ABS(data->shadow_matrix.forward.j) + ABS(data->shadow_matrix.left.j);
	shadow_volume_bounds.y0 = -shadow_volume_bounds.y1;
	shadow_volume_bounds.z1 =
		ABS(data->shadow_matrix.forward.k) + ABS(data->shadow_matrix.left.k);
	shadow_volume_bounds.z0 = -shadow_volume_bounds.z1;

	shadow_volume_bounds.x0 += (data->shadow_matrix.up.i <= 0.f)
		? data->shadow_matrix.up.i * 4.f
		: data->shadow_matrix.up.i * -0.5f;
	shadow_volume_bounds.x1 += (data->shadow_matrix.up.i > 0.f)
		? data->shadow_matrix.up.i * 4.f
		: data->shadow_matrix.up.i * -0.5f;
	shadow_volume_bounds.y0 += (data->shadow_matrix.up.j <= 0.f)
		? data->shadow_matrix.up.j * 4.f
		: data->shadow_matrix.up.j * -0.5f;
	shadow_volume_bounds.y1 += (data->shadow_matrix.up.j > 0.f)
		? data->shadow_matrix.up.j * 4.f
		: data->shadow_matrix.up.j * -0.5f;
	shadow_volume_bounds.z0 += data->shadow_matrix.up.k * 4.f;
	shadow_volume_bounds.z1 -= data->shadow_matrix.up.k * 0.5f;

	shadow_volume_bounds.x0 = shadow_volume_bounds.x0 * data->shadow_bounding_radius +
		data->shadow_matrix.position.x;
	shadow_volume_bounds.x1 = shadow_volume_bounds.x1 * data->shadow_bounding_radius +
		data->shadow_matrix.position.x;
	shadow_volume_bounds.y0 = shadow_volume_bounds.y0 * data->shadow_bounding_radius +
		data->shadow_matrix.position.y;
	shadow_volume_bounds.y1 = shadow_volume_bounds.y1 * data->shadow_bounding_radius +
		data->shadow_matrix.position.y;
	shadow_volume_bounds.z0 = shadow_volume_bounds.z0 * data->shadow_bounding_radius +
		data->shadow_matrix.position.z;
	shadow_volume_bounds.z1 = shadow_volume_bounds.z1 * data->shadow_bounding_radius +
		data->shadow_matrix.position.z;

	structure_render_shadow(
		&data->shadow_matrix.position,
		data->shadow_bounding_radius * 4.f,
		&shadow_volume_bounds,
		NUMBER_OF_SHADOW_VOLUME_PLANES,
		shadow_volume_planes);

	rasterizer_environment_shadow_end();

	return;
}

#if defined(HALO_DC_STATIC_LIGHT_KEEP) || defined(HALO_DC_PROBE_SW1)
#include "physics/breakable_surfaces.h"
#include <stdio.h>
#define STATIC_KEEP_BUILT 1
/* port: SW2 (N164's static-light refresh keep; build.py --static-light-keep, off): lights_prepare_for_object_static's answer is
a function of the object's bounding sphere (centre, radius), its two static-lighting flags, its definition's (constant), the
structure bsp and the breakable surfaces' flags (it samples the lightmap by rays that pass a broken surface). A still object
(a drop at rest) is refreshed again and again with the same inputs: the whole struct the call leaves (the point-light fields as
it leaves them; the dynamic lights follow) is kept per render state and copied back. The breakable flags are compared once a
frame. The walk loads its lightmap and diffuse bitmaps (texture_cache_bitmap_load; its answer is the default lighting where
a load fails): the keep logs the loads of the call that made its answer (object_lights.c, light_load_log) and makes them again,
in order, on every hit, as the point memo does; a load that fails walks again, so the answer is the call's whatever the
texture cache holds, and the texture cache sees the same calls. --static-light-keep-check runs the call as well and
compares every output */
enum { STATIC_KEEP_SLOTS = 128 };

struct static_keep
{
	long render_state_index;
	long object_index;
	struct structure_bsp const *bsp;
	unsigned long centre[3];
	unsigned long radius;
	unsigned long flags;
	unsigned long generation;
	struct light_load_log loads;
	struct render_lighting lighting;
};

static struct static_keep static_keeps[STATIC_KEEP_SLOTS];
static byte static_keep_breakable[32];
static unsigned long static_keep_generation = 1, static_keep_frame = ~0UL;
#ifdef HALO_DC_STATIC_LIGHT_KEEP_CHECK
static unsigned long static_keep_calls, static_keep_used, static_keep_differ, static_keep_loads, static_keep_walked;
#endif

static unsigned long static_keep_bits(real value)
{
	unsigned long bits;

	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

/* (the key for an object; the slot it would be in) */
static struct static_keep *static_keep_key(long render_state_index, long object_index, struct static_keep *key)
{
	struct object_datum const *object = (struct object_datum const *)object_peek(object_index);
	struct static_keep *slot = &static_keeps[(unsigned long)render_state_index % STATIC_KEEP_SLOTS];

	if (static_keep_frame != (unsigned long)render.frame_index)
	{
		byte const *breakable = breakable_surface_flags_get();

		static_keep_frame = (unsigned long)render.frame_index;
		if (memcmp(static_keep_breakable, breakable, sizeof(static_keep_breakable)))
		{
			memcpy(static_keep_breakable, breakable, sizeof(static_keep_breakable));
			static_keep_generation++;
		}
	}
	key->render_state_index = render_state_index;
	key->object_index = object_index;
	key->bsp = global_structure_bsp_get();
	key->centre[0] = static_keep_bits(object->object.bounding_sphere_center.x);
	key->centre[1] = static_keep_bits(object->object.bounding_sphere_center.y);
	key->centre[2] = static_keep_bits(object->object.bounding_sphere_center.z);
	key->radius = static_keep_bits(object->object.bounding_sphere_radius);
	key->flags = object->object.flags & (FLAG(_object_static_lighting_recompute_bit) |
		FLAG(_object_static_lighting_raycast_sideways_bit));
	key->generation = static_keep_generation;
	return slot;
}

static boolean static_keep_same(struct static_keep const *slot, struct static_keep const *key)
{
	return slot->generation && slot->render_state_index == key->render_state_index &&
		slot->object_index == key->object_index && slot->bsp == key->bsp && slot->radius == key->radius &&
		slot->flags == key->flags && slot->generation == key->generation && slot->centre[0] == key->centre[0] &&
		slot->centre[1] == key->centre[1] && slot->centre[2] == key->centre[2];
}

/* lights_prepare_for_object_static(object_index, lighting), kept: TRUE where it was kept */
static boolean static_keep_prepare(long render_state_index, long object_index, struct render_lighting *lighting)
{
	struct static_keep key;
	struct static_keep *slot = static_keep_key(render_state_index, object_index, &key);

#ifdef HALO_DC_STATIC_LIGHT_KEEP_CHECK
	if (!(++static_keep_calls & 127))
		printf("halo: static-light-keep check: %lu calls, %lu kept and compared (%lu texture loads made again, %lu walked: a "
			"load failed), %lu differ; slot %lu bytes\n", static_keep_calls, static_keep_used, static_keep_loads,
			static_keep_walked, static_keep_differ, (unsigned long)sizeof(struct static_keep));
#endif
	if (static_keep_same(slot, &key))
	{
		/* (the call's texture loads again, in order: a failed one walks) */
		if (light_load_log_replay(&slot->loads))
		{
#ifdef HALO_DC_STATIC_LIGHT_KEEP_CHECK
			struct render_lighting fresh = *lighting;

			static_keep_loads += (unsigned long)slot->loads.count;
			lights_prepare_for_object_static(object_index, &fresh);
			static_keep_used++;
			if (memcmp(&fresh, &slot->lighting, sizeof(fresh)))
			{
				if (static_keep_differ++ < 8)
					printf("halo: static-light-keep check: DIFFERENCE (object %ld)\n", object_index);
			}
			*lighting = fresh;
			return TRUE;
#else
			*lighting = slot->lighting;
			return TRUE;
#endif
		}
#ifdef HALO_DC_STATIC_LIGHT_KEEP_CHECK
		static_keep_walked++;
#endif
	}
	key.loads.count = 0;
	key.loads.failed = FALSE;
	light_load_log_target = &key.loads;
	lights_prepare_for_object_static(object_index, lighting);
	light_load_log_target = NULL;
	if (key.loads.failed)
	{
		slot->generation = 0; /* (a failed load or too many: not kept) */
		return FALSE;
	}
	key.lighting = *lighting;
	*slot = key;
	return FALSE;
}
#endif

static void object_render_state_refresh(
	long render_state_index,
	long object_index,
	real level_of_detail_pixels,
	boolean rebuild)
{
	struct object_render_state *state = object_render_state_get(render_state_index);
	long scene_age = render.scene_index - state->render_scene_index;
	long render_age = render.frame_index - state->render_frame_index;
	/* The native builds draw several frames per tick
	(port/linux/game/render_interpolation.c), and a refresh moves the lighting
	a fixed step toward its target: refresh at the intervals in ticks the
	Xbox refreshed at in frames, so lighting changes as fast as it did. */
	long refresh_age = game_time_get() - state->refresh_frame_index;
	boolean refresh = FALSE;

	if (refresh_age < 0 || scene_age < 0)
	{
		scene_age = 1;
		refresh_age = 1;
	}

	if (TEST_FLAG(object_peek(object_index)->object.flags, _object_static_lighting_recompute_bit)) /* port: (phase W) reads */
	{
		if (level_of_detail_pixels > OBJECT_RENDER_STATE_LARGE_PIXELS)
		{
			refresh = refresh_age > 0;
		}
		else if (level_of_detail_pixels > OBJECT_RENDER_STATE_SMALL_PIXELS)
		{
			refresh = refresh_age > OBJECT_RENDER_STATE_LARGE_INTERVAL;
		}
		else
		{
			refresh = refresh_age > OBJECT_RENDER_STATE_SMALL_INTERVAL;
		}
	}

	if (refresh &&
		render_age > 1 &&
		TEST_FLAG(
			object_peek(object_index)->object.flags, /* port: (phase W) reads */
			_object_static_lighting_recompute_bit))
	{
		rebuild = TRUE;
	}

	if (rebuild || refresh)
	{
		DC_PREP_BEGIN(static_start); /* port: (phase N7's probe) */
#ifdef HALO_DC_PROBE_N164_CENSUS
		int n164 = dc_n164_on();
		int n164_class = N164_CLASS((struct object_datum const *)object_peek(object_index));
		unsigned long long n164_at = n164 ? dc_n164_clock() : 0;
#endif
		state->object_index = object_index;
#ifdef STATIC_KEEP_BUILT
		if (DC_SW1(DC_SW1_STATIC_KEEP))
			static_keep_prepare(render_state_index, object_index, &state->desired_lighting);
		else
#endif
		lights_prepare_for_object_static(object_index, &state->desired_lighting);
#ifdef HALO_DC_PROBE_N164_CENSUS
		if (n164)
		{
			dc_n164_add(n164_class, N164_STATIC_STAGE, n164_at);
			dc_n164_count(n164_class, N164_STATIC);
		}
#endif
		state->level_of_detail_pixels = level_of_detail_pixels;
		state->refresh_frame_index = game_time_get();
		DC_PREP_END(DC_PREP_STATIC, static_start);
	}

	if (rebuild || scene_age > 0)
	{
		DC_PREP_BEGIN(dynamic_start); /* port: (phase N7's probe) */
#ifdef HALO_DC_PROBE_N164_CENSUS
		int n164d = dc_n164_on();
		int n164d_class = N164_CLASS((struct object_datum const *)object_peek(object_index));
		unsigned long long n164d_at = n164d ? dc_n164_clock() : 0;
#endif
		lights_prepare_for_object_dynamic(object_index, &state->desired_lighting);
#ifdef HALO_DC_PROBE_N164_CENSUS
		if (n164d)
		{
			dc_n164_add(n164d_class, N164_DYNAMIC_STAGE, n164d_at);
			dc_n164_count(n164d_class, N164_DYNAMIC);
		}
#endif
		DC_PREP_END(DC_PREP_DYNAMIC, dynamic_start);
	}

	if (!rebuild && !refresh)
	{
		if (scene_age > 0)
		{
			state->lighting.point_light_count = state->desired_lighting.point_light_count;
			state->lighting.point_light_indices[0] =
				state->desired_lighting.point_light_indices[0];
			state->lighting.point_light_indices[1] =
				state->desired_lighting.point_light_indices[1];
		}
	}
	else if (!rebuild && object_light_interpolate)
	{
		real_vector3d velocity;
		struct render_lighting *lighting = &state->lighting;
		struct render_lighting *desired_lighting = &state->desired_lighting;

		match_assert(
			"c:\\halo\\SOURCE\\render\\render_objects.c",
			635,
			state->desired_lighting.distant_light_count==2);

		object_get_velocities(object_index, &velocity, NULL);
		if (velocity.i != 0.f ||
			velocity.j != 0.f ||
			velocity.k != 0.f ||
			TEST_FLAG(_object_mask_machine, object_peek(object_index)->object.type)) /* port: (phase W) reads (the object is there) */
		{
			interpolate_real_rgb_color(
				&lighting->ambient_color,
				&desired_lighting->ambient_color,
				OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA);
			interpolate_real_argb_color(
				&lighting->reflection_tint_color,
				&desired_lighting->reflection_tint_color,
				OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA);
			interpolate_real_rgb_color(
				&lighting->distant_lights[0].color,
				&desired_lighting->distant_lights[0].color,
				OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA);
			interpolate_normal(
				&lighting->distant_lights[0].direction,
				&desired_lighting->distant_lights[0].direction,
				OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA);
			interpolate_real_rgb_color(
				&lighting->distant_lights[1].color,
				&desired_lighting->distant_lights[1].color,
				OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA);
			interpolate_normal(
				&lighting->distant_lights[1].direction,
				&desired_lighting->distant_lights[1].direction,
				OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA);
			interpolate_normal(
				&lighting->shadow_vector,
				&desired_lighting->shadow_vector,
				OBJECT_LIGHTING_MAXIMUM_SHADOW_VECTOR_DELTA);
			interpolate_real_rgb_color(
				&lighting->shadow_color,
				&desired_lighting->shadow_color,
				OBJECT_LIGHTING_MAXIMUM_COLOR_DELTA);
		}

		state->lighting.point_light_count = state->desired_lighting.point_light_count;
		state->lighting.point_light_indices[0] =
			state->desired_lighting.point_light_indices[0];
		state->lighting.point_light_indices[1] =
			state->desired_lighting.point_light_indices[1];
	}
	else
	{
		state->lighting = state->desired_lighting;
	}

	{
		short point_light_index;

		for (point_light_index = 0;
			point_light_index < state->lighting.point_light_count;
			point_light_index++)
		{
			match_assert(
				"c:\\halo\\SOURCE\\render\\render_objects.c",
				690,
				state->lighting.point_light_indices[point_light_index]>=0 &&
					state->lighting.point_light_indices[point_light_index]<debug_rasterizer_light_count);
		}
	}

	state->render_scene_index = render.scene_index;
	state->render_frame_index = render.frame_index;

	return;
}

static long object_get_cached_render_state(
	long object_index,
	real level_of_detail_pixels)
{
	/* port: (phase W) without the touch mark: it writes only the renderer's slot (cached_render_state_index), which
	is not state (dc_resting.c leaves it out of the digest) */
	struct object_datum *object = (struct object_datum *)object_peek(object_index);
	long render_state_index = NONE;
	DC_PREP_BEGIN(state_start); /* port: (phase N7's probe) */

	if (object->object.cached_render_state_index != NONE &&
		object_render_state_get(object->object.cached_render_state_index)->object_index ==
			object_index)
	{
		render_state_index = object->object.cached_render_state_index;
	}

	if (render_state_index == NONE)
	{
		render_state_index = datum_new(cached_object_render_states);
		if (render_state_index == NONE)
		{
			real oldest_age = REAL_MIN;
			long index;

			for (index = data_next_index(cached_object_render_states, NONE);
				index != NONE;
				index = data_next_index(cached_object_render_states, index))
			{
				real age = (real)(render.scene_index -
					object_render_state_get(index)->render_scene_index);

				if (age < 0.f)
				{
					age = MAXIMUM_OBJECT_RENDER_STATE_AGE;
				}

				if (age > oldest_age)
				{
					oldest_age = age;
					render_state_index = index;
				}
			}
		}

		if (render_state_index != NONE)
		{
			object_render_state_refresh(
				render_state_index,
				object_index,
				level_of_detail_pixels,
				TRUE);
			object->object.cached_render_state_index = render_state_index;
		}
	}
	else
	{
		object_render_state_refresh(
			render_state_index,
			object_index,
			level_of_detail_pixels,
			FALSE);
	}

	DC_PREP_END(DC_PREP_RENDER_STATE, state_start);
	return render_state_index;
}

#ifdef LEAN_SMALL_BUILT
/* port: phase S (build.py --lean-small; an internal note): render_object_list's draw of an object
with nothing it does but render_model for the object itself: no child, no widget, not a unit (no camouflage), no
modifier shader, not a self-occluding transparency (so its model's effect is none), drawn and not the first
person's own, no debug display; its model drawn by render_model_lean with the arguments render_object_list
passes render_model. FALSE: not taken, nothing done */
static boolean render_object_lean(
	struct object_render_data *data,
	struct object_datum const *object, /* port: (phase W) const: it reads */
	struct object_definition *definition,
	real level_of_detail_pixels)
{
	long object_index = data->object_index;

	if (object->object.first_child_object_index != NONE || object->object.first_widget_index != NONE ||
		TEST_FLAG(object->object.flags, _object_invisible_bit) || TEST_FLAG(_object_mask_unit, object->object.type) ||
		definition->object.modifier_shader.index != NONE || definition->object.model.index == NONE ||
		TEST_FLAG(definition->object.flags, _object_transparency_self_occludes_bit) || debug_objects ||
		debug_inactive_objects || render.camera.mirrored || !data->lighting ||
		object_is_first_person_camera(object_index))
	{
#ifdef HALO_DC_LEAN_SMALL_CHECK
		extern unsigned long dc_lean_small_refused[20];

		dc_lean_small_refused[object->object.first_child_object_index != NONE ||
			object->object.first_widget_index != NONE ? 0 : TEST_FLAG(_object_mask_unit, object->object.type) ? 1 :
			definition->object.modifier_shader.index != NONE ? 5 : 12]++;
#endif
#ifdef HALO_DC_PROBE_N142
		{
			extern int dc_n142_refused;

			dc_n142_refused = object->object.first_child_object_index != NONE ? 24 :
				object->object.first_widget_index != NONE ? 25 : definition->object.modifier_shader.index != NONE ? 26 :
				TEST_FLAG(definition->object.flags, _object_transparency_self_occludes_bit) ? 27 :
				TEST_FLAG(object->object.flags, _object_invisible_bit) ? 28 : 29;
		}
#endif
		return FALSE;
	}
	return render_model_lean(
		definition->object.model.index,
		level_of_detail_pixels,
		object_peek_node_matrices(object_index), /* port: (phase W) reads */
		object->object.region_permutations,
		object->object.outgoing_change_colors,
		object->object.outgoing_function_values,
		data->lighting,
		&object->object.bounding_sphere_center,
		object->object.bounding_sphere_radius,
		object_index,
		object->object.forced_shader_permutation_index,
		data->no_planar_fog ? FLAG(_render_model_no_planar_fog_bit) : 0);
}
#endif

static void render_object(
	struct object_render_data *data)
{
	if (data->shadow)
	{
		struct object_datum *object = object_get(data->object_index);

		if (!object_is_first_person_camera(data->object_index) &&
			!TEST_FLAG(object->object.flags, _object_shadowless_bit) &&
			(!TEST_FLAG(object->object.flags, _object_invisible_bit) ||
				object->object.first_child_object_index != NONE))
		{
			real level_of_detail_pixels;
			real shadow_darkness;

			data->lighting = object_get_cached_render_lighting(
				data->object_index,
				object_get_level_of_detail_pixels(data->object_index));

			level_of_detail_pixels = object_get_level_of_detail_pixels(data->object_index);
			shadow_darkness = 1.f - real_rgb_color_brightness(&data->lighting->shadow_color);

			if (level_of_detail_pixels > OBJECT_SHADOW_MINIMUM_PIXELS &&
				shadow_darkness > OBJECT_SHADOW_MINIMUM_DARKNESS)
			{
				real size_fraction =
					(level_of_detail_pixels - OBJECT_SHADOW_MINIMUM_PIXELS) * 0.06666667f;
				real darkness_fraction =
					(shadow_darkness - OBJECT_SHADOW_MINIMUM_DARKNESS) * 9.0909081f;

				size_fraction = PIN(size_fraction, 0.f, 1.f);
				darkness_fraction = PIN(darkness_fraction, 0.f, 1.f);

				if (render_object_shadow_begin(data, darkness_fraction * size_fraction))
				{
					render_object_list(data, NULL, data->object_index);
					render_object_shadow_end(data);
				}
			}
		}
	}
	else
	{
		struct object_datum *object = object_get(data->object_index);
		boolean needs_lighting;

		if (!TEST_FLAG(object->object.flags, _object_invisible_bit) ||
			object->object.first_child_object_index != NONE ||
			widgets_need_lighting(object->object.first_widget_index))
		{
			needs_lighting = TRUE;
		}
		else
		{
			needs_lighting = FALSE;
		}

		if (needs_lighting || object->object.first_widget_index != NONE)
		{
			struct object_definition *definition =
				object_definition_get(object->definition_index);

			if (needs_lighting)
			{
				data->lighting = object_get_cached_render_lighting(
					data->object_index,
					object_get_level_of_detail_pixels(data->object_index));
			}
			else
			{
				data->lighting = NULL;
			}

			if (editor_preprocess_rendered_object(data->object_index, data->lighting))
			{
				struct render_model_effect model_effect;

				model_effect.type = _render_model_effect_type_none;
				model_effect.modifier_shader = NULL;
				model_effect.modifier_animation.values = NULL;
				model_effect.modifier_animation.colors = NULL;

				data->no_planar_fog =
					render.fog.planar_mode != _render_planar_fog_mode_normal ||
					plane3d_distance_to_point(
						&render.fog.plane,
						&object->object.bounding_sphere_center) >
						definition->object.bounding_radius;

#if defined(HALO_DC_LEAN_SMALL_PARITY) || defined(HALO_DC_LEAN_SMALL_AB)
				/* (the probe's third frame, the A/B's third window: the lean draw in render_object's one loop) */
				if (LEAN_SMALL_ON == 3 && needs_lighting &&
					render_object_lean(data, object, definition, object_get_level_of_detail_pixels(data->object_index)))
				{
					return;
				}
#endif
				render_object_list(data, &model_effect, data->object_index);
			}
		}
	}

	return;
}

#ifdef LEAN_SMALL_BUILT
/* port: phase S (an internal note; mode 1, or 2 without the lean draw: the A/B's attribution): the
view's objects drawn in two loops, a chunk at a time: each
object's lighting (render_object's first half: the prep line's code), then each object's draw (its second half: the
objects line's), in the same order, so the TA words are the same and each loop's code stays in the I-cache from one
object to the next (one object's lighting and draw, in turn, evicted each other's code). A lighting kept from the
first loop is the object's render state's; a state that is no longer the object's by the second (the cache full and
reused), or none (the static storage), is found again there, as it would have been */
#ifdef DC_SMALL_PICKUPS_BUILT
#include "dc_xbox_native.h"
/* port: phase FO3 (an internal note, build.py --small-pickups): a pickup under 8
level-of-detail pixels, lying loose (no parent, child or widget; not the CTF flag, whose draw is FL's), drawn as a
small square of its model's colour (dc_native_small_pickup) in place of its model. Tier 2. The cover rule: a
pickup cannot hide a player, and it keeps its colour and its place. FALSE: drawn as it is */
#ifdef HALO_DC_PROBE_N140
/* PROBE (phase N140's S16, dc_bench.h; never a play build): at 3 and 4 views under 16 pixels */
short main_get_window_count(void);
#define SMALL_PICKUP_PIXELS (main_get_window_count() < DC_N140_MIN_VIEWS ? 8.0f : DC_N140(DC_N140_PICKUP_40) ? 40.0f : \
	DC_N140(DC_N140_PICKUP_16) ? 16.0f : 8.0f)
#elif defined(HALO_DC_PICKUP_SQUARES_16)
/* port: phase S16 (an internal note, build.py --pickup-squares-16; tier 2, user 2026-11-28): at
3 and 4 views the limit is 16 pixels, with a band so that it pops no more than the 8 pixel rule did: a pickup turns to
its square under 16 x 0.85 and back to its model over 16 x 1.15, per item per view. The state is the item's, by its
datum index, in the view's table. It starts afresh (at 16 plain) when the item is a different one or was not tested the
frame before (picked up: held, so not tested; out of view; moved off). 1 and 2 views: 8, as before */
#define SMALL_PICKUP_PIXELS 8.0f
short main_get_window_count(void);
extern unsigned long dc_pvr_frames(void);
#define S16_SLOTS 1024
struct s16_slot
{
	long item;
	unsigned long frame;
	unsigned char square;
};
static struct s16_slot s16_state[4][S16_SLOTS];

static boolean small_pickup_below(long item, real pixels)
{
	struct s16_slot *state;
	unsigned long frame;
	int square;

	if (main_get_window_count() < 3)
		return pixels < SMALL_PICKUP_PIXELS;
	frame = dc_pvr_frames();
	/* (a slot is the index's low bits; a clash with another item reads as a new item) */
	state = &s16_state[render.local_player_index & 3][(unsigned long)item & (S16_SLOTS - 1)];
	if (state->item != item || state->frame + 1 != frame)
		square = pixels < 16.0f;
	else if (state->square)
		square = pixels < 16.0f * 1.15f;
	else
		square = pixels < 16.0f * 0.85f;
	state->item = item;
	state->frame = frame;
	state->square = (unsigned char)square;
	return square;
}
#define SMALL_PICKUP_BELOW(item, pixels) small_pickup_below((item), (pixels))
#else
#define SMALL_PICKUP_PIXELS 8.0f
#endif
#ifndef SMALL_PICKUP_BELOW
#define SMALL_PICKUP_BELOW(item, pixels) ((pixels) < SMALL_PICKUP_PIXELS)
#endif

static boolean render_object_small_pickup(
	struct object_render_data *data,
	struct object_datum const *object,
	struct object_definition *definition,
	real level_of_detail_pixels)
{
	float color[6];
	int state;

	if (!TEST_FLAG(_object_mask_item, object->object.type) || object->object.parent_object_index != NONE ||
		!SMALL_PICKUP_BELOW(data->object_index, level_of_detail_pixels) ||
		object->object.first_child_object_index != NONE ||
		object->object.first_widget_index != NONE || TEST_FLAG(object->object.flags, _object_invisible_bit) ||
		definition->object.modifier_shader.index != NONE || definition->object.model.index == NONE ||
		!data->lighting || render.camera.mirrored || debug_objects || debug_inactive_objects ||
		/* (a planar fog it may be in: drawn as it is) */
		(render.fog.planar_mode && !(render.fog.planar_mode == _render_planar_fog_mode_normal && data->no_planar_fog)) ||
		object_is_first_person_camera(data->object_index))
	{
		return FALSE;
	}
	/* (render_model's: under the model's least detail it is not drawn) */
	if (!(level_of_detail_pixels >= model_definition_get(definition->object.model.index)->detail_cutoff_pixels[0]))
	{
		return FALSE;
	}
	state = dc_native_small_pickup_color(object->definition_index, color);
	if (!state)
	{
		real mean[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
		int channel;

		state = !strstr(tag_get_name(object->definition_index), "flag") &&
			render_model_mean_color(definition->object.model.index, mean) ? 1 : 2;
		for (channel = 0; channel < 6; channel++)
			color[channel] = mean[channel];
		dc_native_small_pickup_color_keep(object->definition_index, state, color);
#ifdef HALO_DC_SMALL_PICKUPS_CHECK
		printf("small-pickups: %s: %s %.2f %.2f %.2f glow %.2f %.2f %.2f\n",
			tag_name_strip_path(tag_get_name(object->definition_index)), state == 1 ? "a square of" : "drawn as it is",
			color[0], color[1], color[2], color[3], color[4], color[5]);
#endif
	}
#ifdef HALO_DC_SMALL_PICKUPS_CHECK
	{
		extern unsigned long dc_pvr_frames(void);
		unsigned long frame = dc_pvr_frames();

		if (frame == 440 && state == 1)
			printf("small-pickups: frame 440 view %d %s px %.1f\n", (int)render.local_player_index,
				tag_name_strip_path(tag_get_name(object->definition_index)), level_of_detail_pixels);
	}
#endif
	return state == 1 && dc_native_small_pickup(&object->object.bounding_sphere_center,
		object->object.bounding_sphere_radius, level_of_detail_pixels, color, data->lighting);
}
#endif

#define LEAN_CHUNK 64

static struct
{
	struct render_lighting *lighting;
	real level_of_detail_pixels;
	unsigned char wanted; /* (0 nothing to draw; 1 drawn, its lighting kept; 2 drawn, its lighting found again) */
} lean_chunk[LEAN_CHUNK];

static void render_object_draw(
	struct object_render_data *data,
	struct object_datum const *object, /* port: (phase W) const: it reads */
	boolean needs_lighting,
	real level_of_detail_pixels,
	int mode)
{
	struct object_definition *definition = object_definition_get(object->definition_index);

	if (editor_preprocess_rendered_object(data->object_index, data->lighting))
	{
		struct render_model_effect model_effect;

		model_effect.type = _render_model_effect_type_none;
		model_effect.modifier_shader = NULL;
		model_effect.modifier_animation.values = NULL;
		model_effect.modifier_animation.colors = NULL;

		data->no_planar_fog =
			render.fog.planar_mode != _render_planar_fog_mode_normal ||
			plane3d_distance_to_point(
				&render.fog.plane,
				&object->object.bounding_sphere_center) >
				definition->object.bounding_radius;

#ifdef DC_SMALL_PICKUPS_BUILT
#if defined(HALO_DC_PROBE_N140) || defined(HALO_DC_PICKUP_SQUARES_16_CHECK)
		/* PROBE (phase N140's popping, and S16's with build.py --pickup-squares-16-check: the same count with the switch
		on or off), dc_bench.h; never a play build): a loose item's draw turning from its model to
		the square or back between two frames a view running, counted over frames 300-700 (inside Flycast's run of the
		fight) and told once ("n140-flips:") */
		{
			extern short main_get_window_count(void);
			boolean square = DC_SMALL_PICKUPS && mode != 2 && needs_lighting &&
				render_object_small_pickup(data, object, definition, level_of_detail_pixels);

			if (TEST_FLAG(_object_mask_item, object->object.type) && object->object.parent_object_index == NONE &&
				main_get_window_count() >= 3)
			{
				extern unsigned long dc_pvr_frames(void);
				static unsigned long seen_frame[4][1024];
				static unsigned char seen_square[4][1024];
				static unsigned long flips, item_views;
				static int told;
				unsigned long frame = dc_pvr_frames();
				int view = render.local_player_index & 3, slot = (int)(data->object_index & 1023);

				if (frame >= 300 && frame < 700)
				{
					item_views++;
					if (seen_frame[view][slot] == frame - 1 && seen_square[view][slot] != (unsigned char)square)
						flips++;
				}
				seen_frame[view][slot] = frame;
				seen_square[view][slot] = (unsigned char)square;
				if (frame >= 700 && !told)
				{
					told = 1;
#ifdef HALO_DC_PROBE_N140
					printf("n140-flips: frames=400 flips=%lu item_views=%lu flags=%x\n", flips, item_views, dc_n140_flags);
#else
					printf("n140-flips: frames=400 flips=%lu item_views=%lu\n", flips, item_views);
#endif
				}
			}
			if (square)
			{
				return;
			}
		}
#else
		if (DC_SMALL_PICKUPS && mode != 2 && needs_lighting &&
			render_object_small_pickup(data, object, definition, level_of_detail_pixels))
		{
			return;
		}
#endif
#endif
		if (mode != 2 && needs_lighting && render_object_lean(data, object, definition, level_of_detail_pixels))
		{
			return;
		}
		render_object_list(data, &model_effect, data->object_index);
	}
}

#ifdef SB_BUILT
/* port: phase SB (an internal note; build.py --static-merge, off; --static-merge-parity
on in odd frames, the cache model's A/B in one binary; --static-merge-ab the A/B program's window): a scenery object
of one node at rest, with nothing to draw but its model (render_object_lean's test: no child, widget, modifier or
self-occluding transparency), is not drawn alone. The game finds and tests it as before (it still collides and
ticks; the occlusion test's verdict is kept); the view's such objects are drawn after its others, together, their
parts a shader at a time by one set-up (models.c's render_model_static, dc_xbox_native.c's dc_native_static_draw).
The objects are taken at the map's first frame drawn; one whose pose, permutations, colours, functions or flags
differ from what was taken is drawn the game's way that frame, and after three such frames for the map */
#if defined(HALO_DC_STATIC_MERGE_PARITY) || defined(HALO_DC_STATIC_MERGE_AB)
extern volatile unsigned long halo_dc_frames_presented; /* (dc_bench.c) */
#endif
#if defined(HALO_DC_STATIC_MERGE_PARITY)
#define SB_ON ((halo_dc_frames_presented & 1) != 0)
#elif defined(HALO_DC_STATIC_MERGE_AB)
#define SB_ON (DC_AB2(DC_AB2_STATIC_MERGE) != 0)
#else
#define SB_ON 1
#endif

/* port: (phase LDB's LD3, build.py --native-fixtures; an internal note) an inert light
fixture (device_light_fixtures.c's census) is a member too: its opaque parts (the housing and the bulb, environment
shaders) go to the merged draw, its transparent parts' groups (the cone) are submitted from render_model_static as
render_model_lean submits them, so the game's sort places them as before. Its functions are not compared: nothing it
draws reads them */
#ifdef DC_NATIVE_FIXTURES_BUILT
#define SB_MASK (_object_mask_scenery | _object_mask_light_fixture)
#define SB_FIXTURE(member) ((member)->fixture)
boolean light_fixture_port_inert(long object_index); /* (device_light_fixtures.c) */
long light_fixture_port_double_of(long object_index);
#else
#define SB_MASK _object_mask_scenery
#define SB_FIXTURE(member) FALSE
#endif

enum
{
	SB_MAXIMUM = 254, /* (a member's slot is a byte, 0 none) */
	SB_VIEW_MAXIMUM = 48, /* (a view's taken: the rest are drawn alone; Boarding Action's views take about 10) */
	SB_DATUMS = 4096,
	SB_DROP_AFTER = 3,
	SB_FLAGS = FLAG(_object_invisible_bit) | FLAG(_object_mirrored_bit) | FLAG(_object_movie_star_bit),
};

#define SB_PERMUTATIONS_AND_COLORS_SIZE \
	(offsetof(struct _object_datum, outgoing_change_colors) + sizeof(((struct _object_datum *)0)->outgoing_change_colors) - \
	offsetof(struct _object_datum, region_permutations))

struct sb_member
{
	long object_index;
	long definition_index;
	long model_index;
	unsigned long flags;
	real_point3d center;
	real radius;
	short forced_shader_permutation_index;
	short misses;
	boolean live;
	boolean dropped;
#ifdef DC_NATIVE_FIXTURES_BUILT
	boolean fixture; /* (phase LDB's LD3: an inert light fixture, below) */
	long double_of; /* (LD4: the inert fixture of the same definition at the same place it doubles, or NONE) */
#endif
	real_matrix4x3 node;
	real_matrix4x3 relative;
	byte permutations_and_colors[SB_PERMUTATIONS_AND_COLORS_SIZE];
	real function_values[NUMBER_OF_OUTGOING_OBJECT_FUNCTIONS];
};

static struct
{
	boolean built;
	short count;
	long checked_frame;
	struct sb_member *members;
	unsigned long views, taken, fell_back, dropped, refused;
	unsigned char slot[SB_DATUMS]; /* (by the object's absolute index: its member's index + 1, 0 none) */
} sb;

/* the view's taken: the members found, with what their draw reads */
static struct render_model_static_member sb_view[SB_VIEW_MAXIMUM];
static struct render_lighting sb_view_lighting[SB_VIEW_MAXIMUM];
static short sb_view_member[SB_VIEW_MAXIMUM];
#ifdef HALO_DC_PROBE_N142_LI
static long sb_view_object[SB_VIEW_MAXIMUM]; /* (PROBE N142's LI: the taken's object, a member's or a loose item's) */
#endif
static short sb_view_count;

#ifdef HALO_DC_PROBE_N142_LI
static void li_forget(void); /* (PROBE N142's LI, below) */
#endif
static void sb_forget(
	void)
{
	if (sb.members)
	{
		free(sb.members);
	}
	sb.members = NULL;
	sb.count = 0;
	sb.built = FALSE;
	dc_native_static_forget();
	sb.checked_frame = NONE;
	memset(sb.slot, 0, sizeof(sb.slot));
	sb_view_count = 0;
#ifdef HALO_DC_PROBE_N142_LI
	li_forget();
#endif
}

/* an object taken as it is now: FALSE, not one */
static boolean sb_member_read(
	struct sb_member *member,
	long object_index)
{
	struct object_datum *object = (struct object_datum *)object_try_and_get_and_verify_type(object_index, SB_MASK);
	struct object_definition *definition;
	struct model *model;
	struct model_node *node;
	real_matrix4x3 const *nodes;

	if (!object)
	{
		return FALSE;
	}
#ifdef DC_NATIVE_FIXTURES_BUILT
	/* (phase LDB's LD3: a light fixture only an inert one, device_light_fixtures.c's census) */
	member->fixture = object->object.type == _object_type_light_fixture;
	member->double_of = member->fixture ? light_fixture_port_double_of(object_index) : NONE;
	if (member->fixture && !light_fixture_port_inert(object_index))
	{
		return FALSE;
	}
#endif
	definition = object_definition_get(object->definition_index);
	if (definition->object.model.index == NONE ||
		definition->object.modifier_shader.index != NONE ||
		TEST_FLAG(definition->object.flags, _object_transparency_self_occludes_bit) ||
		(object->object.flags & FLAG(_object_invisible_bit)) ||
		object->object.parent_object_index != NONE ||
		object->object.first_child_object_index != NONE ||
		object->object.first_widget_index != NONE)
	{
		return FALSE;
	}
	model = model_definition_get(definition->object.model.index);
	if (model->nodes.count != 1)
	{
		return FALSE;
	}
	nodes = (real_matrix4x3 const *)object_header_block_get(object_index, &object->object.node_matrices);
	if (!nodes)
	{
		return FALSE;
	}
	member->object_index = object_index;
	member->definition_index = object->definition_index;
	member->model_index = definition->object.model.index;
	member->flags = object->object.flags & SB_FLAGS;
	member->center = object->object.bounding_sphere_center;
	member->radius = object->object.bounding_sphere_radius;
	member->forced_shader_permutation_index = object->object.forced_shader_permutation_index;
	memcpy(member->permutations_and_colors, object->object.region_permutations, SB_PERMUTATIONS_AND_COLORS_SIZE);
	memcpy(member->function_values, object->object.outgoing_function_values, sizeof(member->function_values));
	member->node = nodes[0];
	node = TAG_BLOCK_GET_ELEMENT(&model->nodes, 0, struct model_node);
	/* (render_model_lean's relative matrix, as it makes it) */
	matrix4x3_multiply(&nodes[0], &node->runtime_default_inverse_matrix, &member->relative);
	return TRUE;
}

/* the object as it was taken: what its draw reads, unchanged */
static boolean sb_member_current(
	struct sb_member const *member)
{
#ifdef HALO_DC_READS_UNMARKED
	/* port: phase RU (N182's find): read without the touch mark (phase W): the check only reads the object */
	struct object_header_datum *header = object_header_try_and_get(member->object_index);
	struct object_datum *object = header && TEST_FLAG(SB_MASK, header->type) ? (struct object_datum *)header->datum : NULL;
#else
	struct object_datum *object = (struct object_datum *)object_try_and_get_and_verify_type(member->object_index,
		SB_MASK);
#endif

	return object && object->definition_index == member->definition_index &&
		(object->object.flags & SB_FLAGS) == member->flags &&
		object->object.parent_object_index == NONE &&
		object->object.first_child_object_index == NONE &&
		object->object.first_widget_index == NONE &&
		object->object.forced_shader_permutation_index == member->forced_shader_permutation_index &&
		!memcmp(&object->object.bounding_sphere_center, &member->center, sizeof(member->center)) &&
		object->object.bounding_sphere_radius == member->radius &&
		!memcmp(object->object.region_permutations, member->permutations_and_colors, SB_PERMUTATIONS_AND_COLORS_SIZE) &&
		(SB_FIXTURE(member) || /* (phase LDB: an inert fixture's functions are read by nothing it draws) */
		!memcmp(object->object.outgoing_function_values, member->function_values, sizeof(member->function_values))) &&
#ifdef HALO_DC_READS_UNMARKED
		/* (port: phase RU: the block's address without the getter's mark, as object_header_block_get makes it) */
		!memcmp((void const *)((byte const *)object + object->object.node_matrices.offset), &member->node,
			sizeof(member->node));
#else
		!memcmp(object_header_block_get(member->object_index, &object->object.node_matrices), &member->node,
			sizeof(member->node));
#endif
}

/* the map's scenery taken, at its first frame drawn */
static void sb_build(
	void)
{
	struct object_iterator iterator;
	short count = 0;

	struct sb_member probe;
	short room = 0;

	sb.built = TRUE;
	/* (counted first, so the table is the members' size: the heap is short on some maps) */
	object_iterator_new(&iterator, SB_MASK, 0);
	while (object_iterator_next(&iterator) && room < SB_MAXIMUM)
	{
		if (DATUM_INDEX_TO_ABSOLUTE_INDEX(iterator.index) < SB_DATUMS && sb_member_read(&probe, iterator.index))
		{
			room++;
		}
	}
	if (!room)
	{
		return;
	}
	sb.members = (struct sb_member *)malloc(room * sizeof(struct sb_member));
	if (!sb.members)
	{
		return;
	}
	object_iterator_new(&iterator, SB_MASK, 0);
	while (object_iterator_next(&iterator) && count < room)
	{
		long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(iterator.index);

		if (absolute < SB_DATUMS && sb_member_read(&sb.members[count], iterator.index))
		{
			sb.members[count].live = TRUE;
			sb.members[count].dropped = FALSE;
			sb.members[count].misses = 0;
			sb.slot[absolute] = (unsigned char)(count + 1);
			count++;
		}
	}
	sb.count = count;
	printf("halo: static merge: %d scenery objects taken (%lu bytes)\n", (int)count,
		(unsigned long)(count * sizeof(struct sb_member)));
}

#ifdef HALO_DC_PROBE_CM3_BUILD_TIMES
/* port: (phase CM3, measurement only) the static merge's build timed, for the campaign's load points */
static void sb_build_cm3_timed(
	void)
{
	extern unsigned long long dc_bench_now(void);
	unsigned long long cm3_start = dc_bench_now();

	sb_build();
	printf("halo: cm3: sb_build %lu us\n", (unsigned long)(dc_bench_now() - cm3_start));
}
#define sb_build sb_build_cm3_timed
#endif

/* the members' states, once a frame */
static void sb_frame(
	void)
{
	short index;

	if (!sb.built)
	{
		sb_build();
	}
	if (sb.checked_frame == render.frame_index)
	{
		return;
	}
	sb.checked_frame = render.frame_index;
	for (index = 0; index < sb.count; index++)
	{
		struct sb_member *member = &sb.members[index];

		member->live = FALSE;
		if (member->dropped)
		{
			continue;
		}
		if (sb_member_current(member))
		{
			member->live = TRUE;
			member->misses = 0;
		}
		else
		{
			sb.fell_back++;
			if (++member->misses >= SB_DROP_AFTER || !sb_member_read(member, member->object_index))
			{
				member->dropped = TRUE;
				sb.dropped++;
			}
		}
	}
}

/* the object a live member: taken for the view's merged draw (TRUE), its lighting found as render_object finds it */
static boolean sb_take(
	long object_index,
	struct object_datum const *object)
{
	long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);
	struct sb_member *member;
	struct render_model_static_member *taken;
	struct object_definition *definition;
	struct render_lighting *lighting;
	short slot;

	if (absolute >= SB_DATUMS || !(slot = sb.slot[absolute]) || sb_view_count >= SB_VIEW_MAXIMUM)
	{
		return FALSE;
	}
	member = &sb.members[slot - 1];
	if (!member->live || member->object_index != object_index)
	{
		return FALSE;
	}
#ifdef DC_NATIVE_FIXTURES_BUILT
	if (member->fixture && !DC_NATIVE_FIXTURES)
	{
		return FALSE; /* (the A/B's window without LD3: drawn the game's way) */
	}
#endif
	definition = object_definition_get(object->definition_index);
	taken = &sb_view[sb_view_count];
	taken->level_of_detail_pixels = object_get_level_of_detail_pixels(object_index);
	lighting = object_get_cached_render_lighting(object_index, taken->level_of_detail_pixels);
	if (!lighting || !editor_preprocess_rendered_object(object_index, lighting))
	{
		return FALSE;
	}
	/* (kept: the render states' cache may give its entry to another object before the draw) */
	sb_view_lighting[sb_view_count] = *lighting;
	taken->model_index = member->model_index;
	taken->relative_node_matrices = &member->relative;
	taken->region_permutation_indices = object->object.region_permutations;
	taken->change_colors = object->object.outgoing_change_colors;
	taken->lighting = &sb_view_lighting[sb_view_count];
	taken->centroid = &object->object.bounding_sphere_center;
	taken->radius = object->object.bounding_sphere_radius;
	taken->unique_identifier = object_index;
	taken->forced_shader_permutation_index = object->object.forced_shader_permutation_index;
	taken->flags = render.fog.planar_mode != _render_planar_fog_mode_normal ||
		plane3d_distance_to_point(&render.fog.plane, &object->object.bounding_sphere_center) >
			definition->object.bounding_radius ? FLAG(_render_model_no_planar_fog_bit) : 0;
	taken->drawn = FALSE;
#ifdef DC_NATIVE_FIXTURES_BUILT
	taken->fixture = member->fixture;
	taken->function_values = object->object.outgoing_function_values;
	taken->double_of = member->fixture && DC_FIXTURE_DOUBLES ? member->double_of : NONE;
#endif
	sb_view_member[sb_view_count] = slot - 1;
#ifdef HALO_DC_PROBE_N142_LI
	sb_view_object[sb_view_count] = object_index;
#endif
	sb_view_count++;
	return TRUE;
}

#ifdef HALO_DC_PROBE_N142_LI
/* PROBE (phase N142's LI prototype, an internal note; --probe-define HALO_DC_PROBE_N142_LI,
never a play build): a loose item (a weapon or equipment with no parent, child or widget) of one node whose model has
only model and environment shaders, at rest (its pose within LI_STILL_MM of where it was LI_STILL_FRAMES frames ago,
its axes the same), and over FO3's square's pixels, is drawn with the view's merged statics (SB's blocks; the items'
copies in groups of their own, let go together when their room fills: dc_xbox_native.c). Its pose is taken when it
is admitted; it is drawn there while it stays within LI_STILL_MM (the probe's tolerance: the build moves each range by
the item's own offset) and let go when it moves further, is picked up or deleted. Found, tested, lit and given its
level by the game as before */
enum { LI_MAXIMUM = 64, LI_WATCH = 512, LI_STILL_FRAMES = 4, LI_DEFINITIONS = 32 };
#define LI_STILL_WU (0.001f / 3.048f)
#define LI_AXES_EPSILON 1.0e-4f

struct li_member
{
	long object_index;
	long definition_index;
	long model_index;
	unsigned long flags;
	real_point3d center;
	real radius;
	short forced_shader_permutation_index;
	long checked_frame;
	real_matrix4x3 node;
	real_matrix4x3 relative;
	byte permutations_and_colors[SB_PERMUTATIONS_AND_COLORS_SIZE];
#ifdef HALO_DC_PROBE_N166_STATUE
	short body; /* (PROBE N166's statue: its slot in li_bodies; NONE an item) */
#endif
};
static struct li_member li_members[LI_MAXIMUM];
#ifdef HALO_DC_PROBE_N166_STATUE
/* PROBE (phase N166's statue, an internal note; with HALO_DC_PROBE_N142_LI; never a play build):
a body whose relaxation is done, not fading, still (every node within LI_STILL_WU for LI_STILL_FRAMES frames), is drawn
with LI's merged copies, each vertex skinned once through its two nodes (dc_xbox_native.c geometry_copy); loose items
are not taken in this build. Let go when a node moves, it fades or it goes */
#include "units/bipeds.h"
enum { N166_BODIES = 8, N166_NODES = 24 };
static unsigned char li_slot[SB_DATUMS]; /* (a tentative definition: LI's, below) */
static struct
{
	short node_count;
	boolean used;
	real_point3d position[N166_NODES];
	real_matrix4x3 relative[N166_NODES];
} li_bodies[N166_BODIES];
static unsigned long n166_counts[4]; /* (bodies admitted, let go moving, refused a slot, body views taken) */
static unsigned long n166_why[8]; /* (dead bipeds seen, relaxing, cloaked, invisible, moving, young, refused definition, small) */

static boolean n166_statue_body(
	struct object_datum const *object)
{
	struct biped_datum const *biped = (struct biped_datum const *)object;

	return object->object.type == _object_type_biped && TEST_FLAG(object->object.damage_flags, _object_dead_bit) &&
		!(TEST_FLAG(biped->biped.flags, _biped_limp_body_physics_active_bit) &&
			biped->biped.limp_body_current_relaxation_iterations < biped->biped.limp_body_max_relaxation_iterations) &&
		biped->unit.active_camouflage == 0.0f && !TEST_FLAG(object->object.flags, _object_invisible_bit);
}

int dc_li_is_body(long object_index)
{
	long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);

	return object_index != NONE && absolute < SB_DATUMS && li_slot[absolute] &&
		li_members[li_slot[absolute] - 1].object_index == object_index && li_members[li_slot[absolute] - 1].body != NONE;
}

short dc_li_body_node_count(long object_index)
{
	return dc_li_is_body(object_index) ?
		li_bodies[li_members[li_slot[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)] - 1].body].node_count : 1;
}
#endif
static unsigned char li_slot[SB_DATUMS]; /* (by absolute index: member + 1) */
static struct { long object_index; real_point3d center; long since; } li_watch[LI_WATCH];
static struct { long definition; signed char state; unsigned long drawn, refused; } li_definitions[LI_DEFINITIONS]; /* (1 taken, -1 not) */
static long li_frame = NONE;
static unsigned long li_counts[6]; /* (views taken, admitted, released moved, released gone, refused at the draw) */
void dc_native_static_item_gone(long unique_identifier); /* (dc_xbox_native.c) */
void dc_native_static_items_frame(void);

/* (the merged draw's verdict on a taken item) */
static void li_drawn(
	long definition_index,
	boolean drawn)
{
	int at;

	for (at = 0; at < LI_DEFINITIONS && li_definitions[at].state && li_definitions[at].definition != definition_index;
		at++)
		;
	if (at == LI_DEFINITIONS || li_definitions[at].state <= 0)
		return;
	if (drawn)
		li_definitions[at].drawn++;
	else if (++li_definitions[at].refused >= 64 && !li_definitions[at].drawn)
	{
		li_definitions[at].state = -1;
		printf("halo: n142 li: %s refused by the merged draw: not taken\n", tag_get_name(definition_index));
	}
}

/* (a map's start or end: nothing taken; a definition's index is the map's) */
static void li_forget(
	void)
{
	short member;

	for (member = 0; member < LI_MAXIMUM; member++)
		li_members[member].object_index = NONE;
#ifdef HALO_DC_PROBE_N166_STATUE
	for (member = 0; member < LI_MAXIMUM; member++)
		li_members[member].body = NONE;
	memset(li_bodies, 0, sizeof(li_bodies));
#endif
	memset(li_slot, 0, sizeof(li_slot));
	memset(li_watch, 0, sizeof(li_watch));
	memset(li_definitions, 0, sizeof(li_definitions));
	li_frame = NONE;
}

/* (the native side: whether a merged member is a loose item, its groups apart) */
int dc_li_is_item(long object_index)
{
	long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);

	return object_index != NONE && absolute < SB_DATUMS && li_slot[absolute] &&
		li_members[li_slot[absolute] - 1].object_index == object_index;
}

static boolean li_definition_taken(
	long definition_index,
	struct object_definition *definition)
{
	int at;
	struct model *model;
	boolean taken;

	for (at = 0; at < LI_DEFINITIONS && li_definitions[at].state && li_definitions[at].definition != definition_index;
		at++)
		;
	if (at < LI_DEFINITIONS && li_definitions[at].state)
		return li_definitions[at].state > 0;
	taken = definition->object.model.index != NONE && definition->object.modifier_shader.index == NONE &&
		!TEST_FLAG(definition->object.flags, _object_transparency_self_occludes_bit);
	if (taken)
	{
		model = model_definition_get(definition->object.model.index);
		taken = model->nodes.count == 1;
		/* (its parts' passes are the merged draw's to refuse: a definition it refuses 64 times and never draws is not
		taken again, li_drawn) */
	}
	if (at < LI_DEFINITIONS)
	{
		li_definitions[at].definition = definition_index;
		li_definitions[at].state = taken ? 1 : -1;
		printf("halo: n142 li: %s %s\n", tag_get_name(definition_index), taken ? "taken" : "not taken");
	}
	return taken;
}

static void li_release(
	short member,
	int why)
{
	long object_index = li_members[member].object_index;

	if (object_index == NONE)
		return;
	dc_native_static_item_gone(object_index);
	if (DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) < SB_DATUMS &&
		li_slot[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)] == member + 1)
	{
		li_slot[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)] = 0;
	}
	li_members[member].object_index = NONE;
#ifdef HALO_DC_PROBE_N166_STATUE
	if (li_members[member].body != NONE)
	{
		li_bodies[li_members[member].body].used = FALSE;
		li_members[member].body = NONE;
		if (why == 2)
			n166_counts[1]++;
	}
#endif
	li_counts[why]++;
}

/* (the object as its member took it: TRUE, still) */
static boolean li_current(
	struct li_member const *member,
	struct object_datum const *object)
{
	real_matrix4x3 const *nodes = (real_matrix4x3 const *)object_header_block_get(member->object_index,
		&object->object.node_matrices);

#ifdef HALO_DC_PROBE_N166_STATUE
	if (member->body != NONE)
	{
		short n;

		if (!nodes || object->definition_index != member->definition_index || !n166_statue_body(object) ||
			object->object.first_child_object_index != NONE ||
			memcmp(object->object.region_permutations, member->permutations_and_colors, SB_PERMUTATIONS_AND_COLORS_SIZE))
		{
			return FALSE;
		}
		for (n = 0; n < li_bodies[member->body].node_count; n++)
			if (distance3d(&nodes[n].position, &li_bodies[member->body].position[n]) >= LI_STILL_WU)
			{
				static int prints;

				if (prints++ < 12)
					printf("halo: n166 statue: moved node %d by %.5f wu (frame %ld)\n", n,
						(double)distance3d(&nodes[n].position, &li_bodies[member->body].position[n]), (long)render.frame_index);
				return FALSE;
			}
		return TRUE;
	}
#endif
	return object->definition_index == member->definition_index &&
		(object->object.flags & SB_FLAGS) == member->flags && object->object.parent_object_index == NONE &&
		object->object.first_child_object_index == NONE && object->object.first_widget_index == NONE &&
		object->object.forced_shader_permutation_index == member->forced_shader_permutation_index &&
		!memcmp(object->object.region_permutations, member->permutations_and_colors, SB_PERMUTATIONS_AND_COLORS_SIZE) &&
		nodes && distance3d(&nodes[0].position, &member->node.position) < LI_STILL_WU &&
		fabsf(nodes[0].scale - member->node.scale) < LI_AXES_EPSILON &&
		fabsf(nodes[0].forward.i - member->node.forward.i) < LI_AXES_EPSILON &&
		fabsf(nodes[0].forward.j - member->node.forward.j) < LI_AXES_EPSILON &&
		fabsf(nodes[0].forward.k - member->node.forward.k) < LI_AXES_EPSILON &&
		fabsf(nodes[0].up.i - member->node.up.i) < LI_AXES_EPSILON &&
		fabsf(nodes[0].up.j - member->node.up.j) < LI_AXES_EPSILON &&
		fabsf(nodes[0].up.k - member->node.up.k) < LI_AXES_EPSILON;
}

/* (once a frame: the members whose object is gone let go; the native side's room) */
static void li_frame_begin(
	void)
{
	short member;

	for (member = 0; member < LI_MAXIMUM; member++)
	{
		if (li_members[member].object_index != NONE &&
			!object_try_and_get_and_verify_type(li_members[member].object_index,
#ifdef HALO_DC_PROBE_N166_STATUE
				li_members[member].body != NONE ? _object_mask_biped :
#endif
				_object_mask_item))
		{
			li_release(member, 3);
		}
	}
	dc_native_static_items_frame();
	if (render.frame_index % 600 == 0)
		printf("halo: n142 li: frame=%ld taken=%lu admitted=%lu moved=%lu gone=%lu refused=%lu\n", (long)render.frame_index,
			li_counts[0], li_counts[1], li_counts[2], li_counts[3], li_counts[4]);
#ifdef HALO_DC_PROBE_N166_STATUE
	if (render.frame_index % 600 == 0)
		printf("halo: n166 statue: frame=%ld bodies admitted=%lu moved=%lu no-slot=%lu body-views=%lu why %lu %lu %lu %lu %lu %lu %lu %lu\n",
			(long)render.frame_index, n166_counts[0], n166_counts[1], n166_counts[2], n166_counts[3], n166_why[0], n166_why[1],
			n166_why[2], n166_why[3], n166_why[4], n166_why[5], n166_why[6], n166_why[7]);
#endif
}

static boolean li_take(
	long object_index,
	struct object_datum const *object)
{
	long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);
	struct li_member *member;
	struct render_model_static_member *taken;
	struct object_definition *definition;
	struct render_lighting *lighting;
	short slot;

#ifdef HALO_DC_PROBE_N166_STATUE
	boolean body = n166_statue_body(object);
#ifdef HALO_DC_PROBE_N166_AB
	extern unsigned int dc_n166_flags;

	if (!(dc_n166_flags & 16u))
		body = FALSE; /* (the A/B's other windows: bodies drawn the game's way; a taken one let go) */
#endif

	if (object->object.type == _object_type_biped && TEST_FLAG(object->object.damage_flags, _object_dead_bit))
	{
		struct biped_datum const *biped = (struct biped_datum const *)object;

		n166_why[0]++;
		if (TEST_FLAG(biped->biped.flags, _biped_limp_body_physics_active_bit) &&
			biped->biped.limp_body_current_relaxation_iterations < biped->biped.limp_body_max_relaxation_iterations)
			n166_why[1]++;
		if (biped->unit.active_camouflage != 0.0f)
			n166_why[2]++;
		if (TEST_FLAG(object->object.flags, _object_invisible_bit))
			n166_why[3]++;
	}

	if (!body || object->object.parent_object_index != NONE || absolute >= SB_DATUMS ||
		sb_view_count >= SB_VIEW_MAXIMUM)
	{
		if (!body && absolute < SB_DATUMS && li_slot[absolute] &&
			li_members[li_slot[absolute] - 1].object_index == object_index)
		{
			li_release(li_slot[absolute] - 1, 3); /* (a taken body that fades) */
		}
		return FALSE;
	}
#else
	if (!TEST_FLAG(_object_mask_item, object->object.type) || object->object.parent_object_index != NONE ||
		absolute >= SB_DATUMS || sb_view_count >= SB_VIEW_MAXIMUM)
	{
		return FALSE;
	}
#endif
	if (li_frame == NONE || li_frame != render.frame_index)
	{
		static boolean li_begun;

		if (!li_begun)
		{
			li_begun = TRUE;
			li_forget();
		}
		li_frame = render.frame_index;
		li_frame_begin();
	}
	slot = li_slot[absolute];
	if (slot && li_members[slot - 1].object_index != object_index)
	{
		li_release(slot - 1, 3);
		slot = 0;
	}
	if (slot && li_members[slot - 1].checked_frame != render.frame_index)
	{
		if (!li_current(&li_members[slot - 1], object))
		{
			li_release(slot - 1, 2);
			slot = 0;
		}
		else
			li_members[slot - 1].checked_frame = render.frame_index;
	}
	if (!slot)
	{
		real_matrix4x3 const *nodes;
		short free_member;

		{
			/* (still since when: its pose's place, within the tolerance) */
			int w = (int)(absolute % LI_WATCH);

			if (li_watch[w].object_index != object_index ||
				distance3d(&li_watch[w].center, &object->object.bounding_sphere_center) >= LI_STILL_WU)
			{
				li_watch[w].object_index = object_index;
				li_watch[w].center = object->object.bounding_sphere_center;
				li_watch[w].since = render.frame_index;
#ifdef HALO_DC_PROBE_N166_STATUE
				n166_why[4]++;
#endif
				return FALSE;
			}
			if (render.frame_index - li_watch[w].since < LI_STILL_FRAMES)
			{
#ifdef HALO_DC_PROBE_N166_STATUE
				n166_why[5]++;
#endif
				return FALSE;
			}
		}
		definition = object_definition_get(object->definition_index);
#ifdef HALO_DC_PROBE_N166_STATUE
		if (object->object.first_child_object_index != NONE || object->object.first_widget_index != NONE ||
			definition->object.model.index == NONE ||
			model_definition_get(definition->object.model.index)->nodes.count > N166_NODES)
		{
			n166_why[6] += object->object.first_child_object_index != NONE ? 1 : 0;
			n166_why[7] += object->object.first_widget_index != NONE ? 1 : 0;
			return FALSE;
		}
#else
		if (object->object.first_child_object_index != NONE || object->object.first_widget_index != NONE ||
			(object->object.flags & FLAG(_object_invisible_bit)) || !li_definition_taken(object->definition_index, definition))
		{
			return FALSE;
		}
#endif
		for (free_member = 0; free_member < LI_MAXIMUM && li_members[free_member].object_index != NONE; free_member++)
			;
		if (free_member == LI_MAXIMUM)
			return FALSE;
		nodes = (real_matrix4x3 const *)object_header_block_get(object_index, &object->object.node_matrices);
		if (!nodes)
			return FALSE;
		member = &li_members[free_member];
		member->object_index = object_index;
		member->definition_index = object->definition_index;
		member->model_index = definition->object.model.index;
		member->flags = object->object.flags & SB_FLAGS;
		member->center = object->object.bounding_sphere_center;
		member->radius = object->object.bounding_sphere_radius;
		member->forced_shader_permutation_index = object->object.forced_shader_permutation_index;
		member->checked_frame = render.frame_index;
		memcpy(member->permutations_and_colors, object->object.region_permutations, SB_PERMUTATIONS_AND_COLORS_SIZE);
		member->node = nodes[0];
		matrix4x3_multiply(&nodes[0],
			&TAG_BLOCK_GET_ELEMENT(&model_definition_get(member->model_index)->nodes, 0, struct model_node)->
				runtime_default_inverse_matrix, &member->relative);
#ifdef HALO_DC_PROBE_N166_STATUE
		{
			struct model *model = model_definition_get(member->model_index);
			short b, n;

			for (b = 0; b < N166_BODIES && li_bodies[b].used; b++)
				;
			if (b == N166_BODIES)
			{
				member->object_index = NONE;
				n166_counts[2]++;
				return FALSE;
			}
			li_bodies[b].used = TRUE;
			li_bodies[b].node_count = model->nodes.count;
			for (n = 0; n < model->nodes.count; n++)
			{
				li_bodies[b].position[n] = nodes[n].position;
				matrix4x3_multiply(&nodes[n],
					&TAG_BLOCK_GET_ELEMENT(&model->nodes, n, struct model_node)->runtime_default_inverse_matrix,
					&li_bodies[b].relative[n]);
			}
			member->body = b;
			n166_counts[0]++;
		}
#endif
		slot = free_member + 1;
		li_slot[absolute] = (unsigned char)slot;
		li_counts[1]++;
	}
	member = &li_members[slot - 1];
	definition = object_definition_get(object->definition_index);
	taken = &sb_view[sb_view_count];
	taken->level_of_detail_pixels = object_get_level_of_detail_pixels(object_index);
	/* (FO3's square under its pixels: drawn the game's way) */
	if (taken->level_of_detail_pixels < 8.0f)
		return FALSE;
	lighting = object_get_cached_render_lighting(object_index, taken->level_of_detail_pixels);
	if (!lighting || !editor_preprocess_rendered_object(object_index, lighting))
		return FALSE;
	sb_view_lighting[sb_view_count] = *lighting;
	taken->model_index = member->model_index;
	taken->relative_node_matrices = &member->relative;
#ifdef HALO_DC_PROBE_N166_STATUE
	taken->relative_node_matrices = li_bodies[member->body].relative;
	n166_counts[3]++;
#endif
	taken->region_permutation_indices = object->object.region_permutations;
	taken->change_colors = object->object.outgoing_change_colors;
	taken->lighting = &sb_view_lighting[sb_view_count];
	taken->centroid = &member->center;
	taken->radius = member->radius;
	taken->unique_identifier = object_index;
	taken->forced_shader_permutation_index = object->object.forced_shader_permutation_index;
	taken->flags = render.fog.planar_mode != _render_planar_fog_mode_normal ||
		plane3d_distance_to_point(&render.fog.plane, &object->object.bounding_sphere_center) >
			definition->object.bounding_radius ? FLAG(_render_model_no_planar_fog_bit) : 0;
	taken->drawn = FALSE;
#ifdef DC_NATIVE_FIXTURES_BUILT
	taken->fixture = FALSE;
	taken->function_values = object->object.outgoing_function_values;
	taken->double_of = NONE;
#endif
	sb_view_member[sb_view_count] = -1;
	sb_view_object[sb_view_count] = object_index;
	sb_view_count++;
	li_counts[0]++;
	return TRUE;
}
#endif

static void render_object_draw(
	struct object_render_data *data,
	struct object_datum const *object,
	boolean needs_lighting,
	real level_of_detail_pixels,
	int mode);

/* the view's taken drawn together; any the merged draw refused drawn as render_object_draw draws it */
#ifdef HALO_DC_PROBE_BANDS
/* port: (phase G1C's probe: the objects drawn one at a time and the merged statics' members, by definition, their
band and Flycast time; dc_bench_bands_report's stops print the table, dc_game_test.c) */
#define BANDS_KINDS 48
#ifdef HALO_DC_PROBE_PIXELS
/* (phase N114's probe: an object's band by its diameter on the screen, dc_bench.h) */
#define BANDS_OBJECT_BAND(pixels, distance_band) \
	((pixels) < 10.0f ? 0 : (pixels) < 20.0f ? 1 : (pixels) < 40.0f ? 2 : (pixels) < 80.0f ? 3 : 4)
#else
#define BANDS_OBJECT_BAND(pixels, distance_band) (distance_band)
#endif
static struct { long definition; int band; unsigned long count; unsigned long long us; } bands_kinds[BANDS_KINDS];

static void bands_kind_add(long definition, int band, unsigned long long us)
{
	int at;

	for (at = 0; at < BANDS_KINDS && bands_kinds[at].count &&
		(bands_kinds[at].definition != definition || bands_kinds[at].band != band); at++)
		;
	if (at == BANDS_KINDS)
		return;
	bands_kinds[at].definition = definition;
	bands_kinds[at].band = band;
	bands_kinds[at].count++;
	bands_kinds[at].us += us;
}

void dc_bands_objects_report(int stop, unsigned long frames)
{
	int at;

	for (at = 0; at < BANDS_KINDS && bands_kinds[at].count; at++)
	{
		if (stop >= 0)
			printf("bands: stop=%d object=%s band=%d count=%.2f us=%.0f\n", stop,
				tag_name_strip_path(tag_get_name(bands_kinds[at].definition)), bands_kinds[at].band,
				(double)bands_kinds[at].count / (frames ? frames : 1), (double)bands_kinds[at].us / (frames ? frames : 1));
	}
	memset(bands_kinds, 0, sizeof(bands_kinds));
}
#endif

static void sb_view_draw(
	struct object_render_data *data,
	int mode)
{
	short index;

	if (!sb_view_count)
	{
		return;
	}
	sb.views++;
	sb.taken += sb_view_count;
#ifdef HALO_DC_PROBE_BANDS
	/* port: (phase G1C's probe: each member in its band, the batch in band 5) */
	for (index = 0; index < sb_view_count; index++)
	{
		struct object_datum const *member = object_peek(sb.members[sb_view_member[index]].object_index);

		dc_bench_band_open(DC_BAND_STATICS, dc_bench_band_of(
			member->object.bounding_sphere_center.x - global_window_parameters.camera.position.x,
			member->object.bounding_sphere_center.y - global_window_parameters.camera.position.y,
			member->object.bounding_sphere_center.z - global_window_parameters.camera.position.z));
		dc_bench_band_add(DC_BAND_WALKS, 1);
		bands_kind_add(member->definition_index, 10 + dc_bench_band, 0);
		dc_bench_band_kind = -1;
	}
	dc_bench_band_open(DC_BAND_STATICS, -1);
#endif
#ifdef HALO_DC_PROBE_KINDS
	{
		int kind_saved = dc_kind_enter(DC_KIND_SCENERY_MERGED), member;

		for (member = 0; member < sb_view_count; member++)
			dc_kind_view(DC_KIND_SCENERY_MERGED);
		render_model_static(sb_view, sb_view_count);
		dc_kind_leave(kind_saved);
	}
#else
	render_model_static(sb_view, sb_view_count);
#endif
#ifdef HALO_DC_PROBE_BANDS
	dc_bench_band_close();
#endif
#ifdef HALO_DC_PROBE_N142_LI
	for (index = 0; index < sb_view_count; index++)
		if (sb_view_member[index] < 0)
			li_drawn(object_peek(sb_view_object[index])->definition_index, sb_view[index].drawn);
#endif
	for (index = 0; index < sb_view_count; index++)
	{
		if (!sb_view[index].drawn)
		{
#ifdef HALO_DC_PROBE_N142_LI
			long object_index = sb_view_object[index];

			if (sb_view_member[index] < 0)
				li_counts[4]++;
#else
			long object_index = sb.members[sb_view_member[index]].object_index;
#endif

			sb.refused++;
			{
				/* (each refused definition told once, the first 24) */
				static long told[24];
				static int told_count;
				long definition = object_peek(object_index)->definition_index;
				int at;

				for (at = 0; at < told_count && told[at] != definition; at++)
					;
				if (at == told_count && told_count < 24)
				{
					told[told_count++] = definition;
					printf("halo: static merge: drawn the game's way: %s\n", tag_get_name(definition));
				}
			}
			data->object_index = object_index;
			data->lighting = &sb_view_lighting[index];
#ifdef HALO_DC_PROBE_KINDS
			dc_kind_view(dc_kind_of(object_index));
			dc_kind_enter_object(object_index);
			dc_kinds_look_count(object_index, 1);
#endif
			render_object_draw(data, object_peek(object_index), TRUE, sb_view[index].level_of_detail_pixels, mode);
		}
	}
	sb_view_count = 0;
	if (sb.views % 480 == 0)
	{
		printf("halo: static merge: views=%lu taken=%lu refused=%lu fell_back=%lu dropped=%lu members=%d\n", sb.views,
			sb.taken, sb.refused, sb.fell_back, sb.dropped, (int)sb.count);
	}
}
#endif

#ifdef HALO_DC_PROBE_N142
/* PROBE (phase N142, an internal note; --probe-define HALO_DC_PROBE_N142, never a play build): the
census of the loose items' draws (an item with no parent): by definition, each view's draw timed (render_object_draw,
the console's microseconds), its level (render_model_lean's: models.c sets dc_n142_level; -1 a square or not reached),
its parts' vertices, whether its sphere's centre is where it was 30 frames before at least (still), whether a point
light reaches it. From frame 300, told at frames 750, 1200 and 1650 in one line a definition ("n142-items:", the means a
frame since 300) */
unsigned long long dc_n142_clock(void); /* (dc_xbox_native.c) */
char const *dc_n142_tshader;
int dc_n142_ttype = -1;
int dc_n142_refused, dc_n142_watch, dc_n142_level, dc_n142_nodes, dc_n142_parts, dc_n142_parts_t;
unsigned long dc_n142_verts, dc_n142_verts_t;

enum { N142_SLOTS = 20, N142_LEVELS = 7, N142_OBJECTS = 2048 };

static struct
{
	long definition;
	int nodes, parts, parts_t;
	unsigned long views[N142_LEVELS], us[N142_LEVELS], verts[N142_LEVELS], verts_t[N142_LEVELS];
	unsigned long refused[32];
	char const *tshader;
	int ttype;
	unsigned long groups, group_us;
	unsigned long still, still4, point_lit, transparent_views, views_by_count[5];
} n142_slots[N142_SLOTS];
static real n142_pixels;
static unsigned long n142_moves[5];
static struct { real_point3d center; long object_index; unsigned long since, frame; } n142_objects[N142_OBJECTS];
static int n142_slot;
static unsigned long n142_told;
static unsigned long long n142_began;

static void n142_begin(
	long object_index,
	struct object_datum const *object,
	struct object_render_data const *data,
	real pixels)
{
	extern unsigned long dc_pvr_frames(void);
	unsigned long frame = dc_pvr_frames();
	long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);
	int at;

	n142_slot = -1;
	if (n142_told < 3 && frame >= (n142_told == 0 ? 750UL : n142_told == 1 ? 1200UL : 1650UL))
	{
		double n = (double)(frame - 300);

		n142_told++;
		for (at = 0; at < N142_SLOTS && n142_slots[at].definition; at++)
		{
			int l;
			char line[700];
			int used = snprintf(line, sizeof(line), "n142-items: frame=%lu nodes=%d parts=%d parts_t=%d still=%.2f still4=%.2f "
				"point_lit=%.2f t_views=%.2f views_by_count=%.2f/%.2f/%.2f/%.2f", frame, n142_slots[at].nodes,
				n142_slots[at].parts, n142_slots[at].parts_t, n142_slots[at].still / n, n142_slots[at].still4 / n,
				n142_slots[at].point_lit / n, n142_slots[at].transparent_views / n,
				n142_slots[at].views_by_count[1] / n, n142_slots[at].views_by_count[2] / n,
				n142_slots[at].views_by_count[3] / n, n142_slots[at].views_by_count[4] / n);

			/* (level l: views, us, opaque vertices, transparent vertices a frame; l 0-4 the model's, 5 a square, 6 the
			generic path) */
			for (l = 0; l < N142_LEVELS; l++)
				if (n142_slots[at].views[l])
					used += snprintf(line + used, sizeof(line) - used, " L%d=%.2f/%.1f/%.0f/%.0f", l,
						n142_slots[at].views[l] / n, n142_slots[at].us[l] / n,
						n142_slots[at].verts[l] / n, n142_slots[at].verts_t[l] / n);
			if (n142_slots[at].views[6])
			{
				int r;

				used += snprintf(line + used, sizeof(line) - used, " why");
				for (r = 0; r < 32; r++)
					if (n142_slots[at].refused[r])
						used += snprintf(line + used, sizeof(line) - used, ":%d=%lu", r, n142_slots[at].refused[r]);
			}
			if (n142_slots[at].tshader)
				used += snprintf(line + used, sizeof(line) - used, " tshader=%d:%s groups=%.2f/%.1f", n142_slots[at].ttype,
					n142_slots[at].tshader, n142_slots[at].groups / n, n142_slots[at].group_us / n);
			snprintf(line + used, sizeof(line) - used, " name=%s", tag_name_strip_path(tag_get_name(
				n142_slots[at].definition)));
			printf("%s\n", line);
		}
		printf("n142-moves: frame=%lu same=%lu under_1mm=%lu under_1cm=%lu under_10cm=%lu more=%lu\n", frame,
			n142_moves[0], n142_moves[1], n142_moves[2], n142_moves[3], n142_moves[4]);
	}
	if (absolute < N142_OBJECTS && n142_objects[absolute].frame != frame)
	{
		/* (once a frame: still since when) */
		if (n142_objects[absolute].object_index == object_index && frame >= 300 &&
			TEST_FLAG(_object_mask_item, object->object.type) && object->object.parent_object_index == NONE)
		{
			/* (how far it moved since its last frame drawn: 0, under 1 mm, under 1 cm, under 10 cm, more; 1 wu = 3 m) */
			real d = distance3d(&n142_objects[absolute].center, &object->object.bounding_sphere_center) * 3.0f;

			n142_moves[d == 0.0f ? 0 : d < 0.001f ? 1 : d < 0.01f ? 2 : d < 0.1f ? 3 : 4]++;
		}
		if (n142_objects[absolute].object_index != object_index ||
			memcmp(&n142_objects[absolute].center, &object->object.bounding_sphere_center, sizeof(real_point3d)))
		{
			n142_objects[absolute].object_index = object_index;
			n142_objects[absolute].center = object->object.bounding_sphere_center;
			n142_objects[absolute].since = frame;
		}
		n142_objects[absolute].frame = frame;
	}
	if (!TEST_FLAG(_object_mask_item, object->object.type) || object->object.parent_object_index != NONE ||
		frame < 300)
	{
		return;
	}
	for (at = 0; at < N142_SLOTS && n142_slots[at].definition && n142_slots[at].definition != object->definition_index;
		at++)
		;
	if (at == N142_SLOTS)
		return;
	n142_slots[at].definition = object->definition_index;
	n142_slot = at;
	n142_slots[at].views_by_count[MIN(main_get_window_count(), 4)]++;
	if (absolute < N142_OBJECTS && frame - n142_objects[absolute].since >= 30)
		n142_slots[at].still++;
	if (absolute < N142_OBJECTS && frame - n142_objects[absolute].since >= 4)
		n142_slots[at].still4++;
	if (data->lighting && data->lighting->point_light_count)
		n142_slots[at].point_lit++;
	n142_pixels = pixels;
	dc_n142_watch = 1;
	dc_n142_level = -1;
	dc_n142_refused = 0;
	dc_n142_verts = dc_n142_verts_t = 0;
	dc_n142_parts = dc_n142_parts_t = 0;
	n142_began = dc_n142_clock();
}

/* (the effects line: a loose item's transparent group drawn, timed, by its definition: groups and us) */
static int n142_group_slot = -1;
static unsigned long long n142_group_began;

void dc_n142_group_begin(
	long object_index,
	void const *shader)
{
	extern unsigned long dc_pvr_frames(void);
	struct object_datum const *object;
	int at;

	(void)shader;
	n142_group_slot = -1;
	if (object_index == NONE || dc_pvr_frames() < 300 || !(object = (struct object_datum const *)object_try_and_get_and_verify_type(
		object_index, _object_mask_item)) || object->object.parent_object_index != NONE)
	{
		return;
	}
	for (at = 0; at < N142_SLOTS && n142_slots[at].definition && n142_slots[at].definition != object->definition_index;
		at++)
		;
	if (at == N142_SLOTS || !n142_slots[at].definition)
		return;
	n142_group_slot = at;
	n142_group_began = dc_n142_clock();
}

void dc_n142_group_end(
	void)
{
	if (n142_group_slot < 0)
		return;
	n142_slots[n142_group_slot].groups++;
	n142_slots[n142_group_slot].group_us += (unsigned long)(dc_n142_clock() - n142_group_began);
	n142_group_slot = -1;
}

static void n142_end(
	void)
{
	unsigned long long us;
	int level;

	if (n142_slot < 0)
		return;
	us = dc_n142_clock() - n142_began;
	dc_n142_watch = 0;
	/* (5: under 8 px, FO3's square; 6: not render_model_lean's, the generic path) */
	level = dc_n142_level >= 0 && dc_n142_level < 5 ? dc_n142_level : n142_pixels < 8.0f ? 5 : 6;
	n142_slots[n142_slot].views[level]++;
	n142_slots[n142_slot].us[level] += (unsigned long)us;
	n142_slots[n142_slot].verts[level] += dc_n142_verts;
	n142_slots[n142_slot].verts_t[level] += dc_n142_verts_t;
	if (dc_n142_parts_t)
	{
		n142_slots[n142_slot].transparent_views++;
		n142_slots[n142_slot].tshader = dc_n142_tshader;
		n142_slots[n142_slot].ttype = dc_n142_ttype;
	}
	if (level == 6)
		n142_slots[n142_slot].refused[dc_n142_refused & 31]++; /* (0: render_object_lean's tests; 2-5 render_model_lean's) */
	if (dc_n142_level >= 0)
	{
		n142_slots[n142_slot].nodes = dc_n142_nodes;
		if (dc_n142_parts > n142_slots[n142_slot].parts)
			n142_slots[n142_slot].parts = dc_n142_parts;
		if (dc_n142_parts_t > n142_slots[n142_slot].parts_t)
			n142_slots[n142_slot].parts_t = dc_n142_parts_t;
	}
	n142_slot = -1;
}
#endif

static void process_rendered_objects_lean(
	struct object_render_data *data,
	int mode)
{
	short first, count, index;
#ifdef HALO_DC_PROBE_KINDS
	int kind_saved = dc_kind_switch(dc_kind_current, dc_kind_slot);
#endif

#ifdef SB_BUILT
	boolean merged = SB_ON && mode == 1 && !debug_objects && !debug_inactive_objects &&
		!render.camera.mirrored && !cinematic_in_progress();

	sb_view_count = 0;
	if (merged)
	{
		sb_frame();
	}
#endif
	for (first = 0; first < render_object_globals.rendered_object_count; first += count)
	{
		count = (short)MIN(LEAN_CHUNK, render_object_globals.rendered_object_count - first);
		/* the lighting (render_object's) */
		for (index = 0; index < count; index++)
		{
			long object_index = render_object_globals.rendered_object_indices[first + index];
			struct object_datum const *object = object_peek(object_index); /* port: (phase W) reads */
			boolean needs_lighting = !TEST_FLAG(object->object.flags, _object_invisible_bit) ||
				object->object.first_child_object_index != NONE ||
				widgets_need_lighting(object->object.first_widget_index);

#ifdef HALO_DC_PROBE_KINDS
			DC_KIND_ENTER_OBJECT(object_index); /* (phase G2's probe; the loop's kind put back after it) */
#endif
			lean_chunk[index].wanted = 0;
#ifdef HALO_DC_PROBE_N140
			/* PROBE (phase N140's kinds, dc_bench.h; never a play build): at 3-4 views a removed kind not drawn (nor lit,
			nor merged) */
#ifdef DC_N170_ALL_OUT
			if ((dc_n140_flags & (DC_N140_OBJECT_KINDS | DC_N170_DEVICES_OUT)) &&
				main_get_window_count() >= DC_N140_MIN_VIEWS)
#else
			if ((dc_n140_flags & DC_N140_OBJECT_KINDS) && main_get_window_count() >= DC_N140_MIN_VIEWS)
#endif
			{
				unsigned int kind =
					object->object.type == _object_type_biped ?
						(TEST_FLAG(object->object.flags, _object_dead_bit) ? DC_N140_BODIES_OUT : DC_N140_PLAYERS_OUT) :
					object->object.type == _object_type_vehicle ? DC_N140_VEHICLES_OUT :
					object->object.type == _object_type_scenery ? DC_N140_SCENERY_OUT :
#ifdef DC_N170_ALL_OUT
					/* (PROBE, phase N170: devices) */
					(object->object.type == _object_type_machine || object->object.type == _object_type_control ||
						object->object.type == _object_type_light_fixture) ? DC_N170_DEVICES_OUT :
#endif
					0;

				if (dc_n140_flags & kind)
					continue;
			}
#endif
#ifdef SB_BUILT
			if (merged && needs_lighting && sb_take(object_index, object))
			{
				continue;
			}
#ifdef HALO_DC_PROBE_N142_LI
			if (merged && needs_lighting && li_take(object_index, object))
			{
				continue;
			}
#endif
#endif
			if (needs_lighting || object->object.first_widget_index != NONE)
			{
#ifdef HALO_DC_PROBE_N164_CENSUS
				/* PROBE (phase N164's census, dc_n164_probe.c): the front's stages by class */
				int n164 = dc_n164_on();
				int n164_class = N164_CLASS(object);
				unsigned long long n164_at = n164 ? dc_n164_clock() : 0;

				if (n164)
					SW4_CENSUS_KEY(object);
				if (n164)
				{
					static struct { long object_index; unsigned long frame; real cur[3], prev[3]; } n164_seen[512];
					extern unsigned long dc_pvr_frames(void);
					unsigned long n164_frame = dc_pvr_frames();
					int slot = (int)(object_index & 511);
					real_point3d const *c = &object->object.bounding_sphere_center;

					if (n164_seen[slot].object_index != object_index)
					{
						n164_seen[slot].object_index = object_index;
						n164_seen[slot].frame = 0;
						n164_seen[slot].cur[0] = n164_seen[slot].cur[1] = n164_seen[slot].cur[2] = -1.0e9f;
					}
					if (n164_seen[slot].frame != n164_frame)
					{
						n164_seen[slot].prev[0] = n164_seen[slot].cur[0];
						n164_seen[slot].prev[1] = n164_seen[slot].cur[1];
						n164_seen[slot].prev[2] = n164_seen[slot].cur[2];
						n164_seen[slot].cur[0] = c->x;
						n164_seen[slot].cur[1] = c->y;
						n164_seen[slot].cur[2] = c->z;
						n164_seen[slot].frame = n164_frame;
					}
					dc_n164_count(n164_class, N164_VIEW);
					if (n164_seen[slot].prev[0] == c->x && n164_seen[slot].prev[1] == c->y && n164_seen[slot].prev[2] == c->z)
						dc_n164_count(n164_class, N164_STILL);
				}
#endif
				lean_chunk[index].wanted = 1;
				lean_chunk[index].lighting = NULL;
				lean_chunk[index].level_of_detail_pixels = object_get_level_of_detail_pixels(object_index);
#ifdef HALO_DC_PROBE_N164_CENSUS
				if (n164)
				{
					dc_n164_add(n164_class, N164_LOD, n164_at);
					n164_at = dc_n164_clock();
				}
#endif
				if (needs_lighting)
				{
					struct render_lighting *lighting = object_get_cached_render_lighting(object_index,
						lean_chunk[index].level_of_detail_pixels);
#ifdef HALO_DC_PROBE_N164_CENSUS
					if (n164)
					{
						dc_n164_add(n164_class, N164_LIGHT, n164_at);
						if (lighting->point_light_count > 0)
							dc_n164_count(n164_class, N164_LIT);
					}
#endif

					lean_chunk[index].lighting = lighting;
					if (object->object.cached_render_state_index == NONE ||
						lighting != &object_render_state_get(object->object.cached_render_state_index)->lighting)
					{
						lean_chunk[index].wanted = 2;
					}
				}
			}
		}
		/* the draws (render_object's) */
		for (index = 0; index < count; index++)
		{
			long object_index = render_object_globals.rendered_object_indices[first + index];
			struct object_datum const *object; /* port: (phase W) const: the draw reads */
			boolean needs_lighting;

			if (!lean_chunk[index].wanted)
			{
				continue;
			}
			data->object_index = object_index;
			object = object_peek(object_index);
#ifdef HALO_DC_PROBE_N140
			/* PROBE (phase N140's count): the loose items, weapons and equipment apart, and the bipeds a view draws, by
			their level-of-detail pixels, frames 600 to 1800, told once in one line at 1800 ("n140-items:", means a
			frame over all views: one print, as dcload's writes stall a frame) */
			if (main_get_window_count() >= 3)
			{
				extern unsigned long dc_pvr_frames(void);
				static unsigned long n140_counts[4][7];
				static int n140_told;
				unsigned long frame = dc_pvr_frames();
				real pixels = lean_chunk[index].level_of_detail_pixels;
				int band = pixels < 8.0f ? 0 : pixels < 16.0f ? 1 : pixels < 24.0f ? 2 : pixels < 40.0f ? 3 :
					pixels < 80.0f ? 4 : pixels < 160.0f ? 5 : 6;
				int kind = TEST_FLAG(_object_mask_biped, object->object.type) ? 2 :
					!TEST_FLAG(_object_mask_item, object->object.type) || object->object.parent_object_index != NONE ? 3 :
					TEST_FLAG(_object_mask_weapon, object->object.type) ? 0 : 1;

				if (frame >= 1800 && !n140_told)
				{
					int k, b;
					char line[600];
					int at = snprintf(line, sizeof(line), "n140-items: frames=1200");

					n140_told = 1;
					for (k = 0; k < 4; k++)
						for (b = 0; b < 7; b++)
							at += snprintf(line + at, sizeof(line) - at, " %c%d=%.2f", "webo"[k], b,
								(double)n140_counts[k][b] / 1200.0);
					printf("%s\n", line);
				}
				if (frame >= 600 && frame < 1800)
					n140_counts[kind][band]++;
			}
			/* PROBE (phase N140's bounds, dc_bench.h; never a play build): at 3 and 4 views a biped under 40 px, or a
			loose item, not drawn (what any cheaper path for them could buy at most) */
			if ((dc_n140_flags & (DC_N140_FAR_PLAYERS_OUT | DC_N140_ITEMS_OUT)) && main_get_window_count() >= DC_N140_MIN_VIEWS &&
				((DC_N140(DC_N140_FAR_PLAYERS_OUT) && TEST_FLAG(_object_mask_biped, object->object.type) &&
				lean_chunk[index].level_of_detail_pixels < 40.0f) ||
				(DC_N140(DC_N140_ITEMS_OUT) && TEST_FLAG(_object_mask_item, object->object.type) &&
				object->object.parent_object_index == NONE)))
			{
				continue;
			}
#endif
#ifdef HALO_DC_PROBE_KINDS
			dc_kind_enter_object(object_index);
			dc_kind_view(dc_kind_current);
#endif
#ifdef HALO_DC_PROBE_N164_CENSUS
			int n164 = dc_n164_on();
			unsigned long long n164_at = n164 ? dc_n164_clock() : 0;
#endif
			needs_lighting = lean_chunk[index].lighting != NULL;
			if (needs_lighting && (lean_chunk[index].wanted == 2 ||
				object->object.cached_render_state_index == NONE ||
				object_render_state_get(object->object.cached_render_state_index)->object_index != object_index ||
				lean_chunk[index].lighting !=
					&object_render_state_get(object->object.cached_render_state_index)->lighting))
			{
				lean_chunk[index].lighting = object_get_cached_render_lighting(object_index,
					lean_chunk[index].level_of_detail_pixels);
			}
			data->lighting = lean_chunk[index].lighting;
#ifdef HALO_DC_OCCLUSION_CHECK
			dc_occlusion_verdict = occlusion_hidden[first + index] |
				((unsigned long)object->definition_index << 8);
#endif
#ifdef HALO_DC_PROBE_BANDS
			/* port: (phase G1C's probe: the object's band, by its sphere's centre's distance from the eye; N114's, by
			its diameter on the screen) */
			dc_bench_band_open(DC_BAND_OBJECTS, BANDS_OBJECT_BAND(lean_chunk[index].level_of_detail_pixels, dc_bench_band_of(
				object->object.bounding_sphere_center.x - global_window_parameters.camera.position.x,
				object->object.bounding_sphere_center.y - global_window_parameters.camera.position.y,
				object->object.bounding_sphere_center.z - global_window_parameters.camera.position.z)));
			dc_bench_band_add(DC_BAND_WALKS, 1);
#endif
			{
#ifdef HALO_DC_PROBE_BANDS
				unsigned long long began = dc_bench_band_clock();
				int band = dc_bench_band;
#endif
#ifdef HALO_DC_PROBE_KINDS
				dc_kinds_look_count(object_index, 1);
#endif
#ifdef HALO_DC_PROBE_N142
				n142_begin(object_index, object, data, lean_chunk[index].level_of_detail_pixels);
#endif
#ifdef HALO_DC_SMALL_GLASS_PASS
				halo_dc_small_glass = SGP_SMALL(object, lean_chunk[index].level_of_detail_pixels);
#endif
				render_object_draw(data, object, needs_lighting, lean_chunk[index].level_of_detail_pixels, mode);
#ifdef HALO_DC_SMALL_GLASS_PASS
				halo_dc_small_glass = 0;
#endif
#ifdef HALO_DC_PROBE_N164_CENSUS
				if (n164)
				{
					SW4_CENSUS_KEY(object);
					dc_n164_add(N164_CLASS(object), N164_DRAW, n164_at);
				}
#endif
#ifdef HALO_DC_PROBE_N142
				n142_end();
#endif
#ifdef HALO_DC_PROBE_BANDS
				bands_kind_add(object->definition_index, band, dc_bench_band_clock() - began);
#endif
			}
#ifdef HALO_DC_PROBE_BANDS
			dc_bench_band_close();
#endif
		}
	}
#ifdef DC_SMALL_PICKUPS_BUILT
	/* (phase FO3: the view's squares, in one run) */
	dc_native_small_pickups_flush();
#endif
#ifdef HALO_DC_OCCLUSION_CHECK
	dc_occlusion_verdict = 0;
#endif
#ifdef SB_BUILT
	if (merged)
	{
		sb_view_draw(data, mode);
	}
#endif
#ifdef HALO_DC_PROBE_KINDS
	dc_kind_leave(kind_saved);
#endif
}
#endif

static void process_rendered_objects(
	struct object_render_data *data)
{
	short rendered_object_index;

#ifdef LEAN_SMALL_BUILT
	int mode = LEAN_SMALL_ON;

	if ((mode == 1 || mode == 2) && !data->shadow)
	{
		process_rendered_objects_lean(data, mode);
		return;
	}
#endif

	for (rendered_object_index = 0;
		rendered_object_index < render_object_globals.rendered_object_count;
		rendered_object_index++)
	{
		data->object_index =
			render_object_globals.rendered_object_indices[rendered_object_index];
#ifdef HALO_DC_OCCLUSION_CHECK
		dc_occlusion_verdict = occlusion_hidden[rendered_object_index] |
			((unsigned long)object_get(data->object_index)->definition_index << 8); /* port: (the patched Flycast reads it: the verdict, then the object's tag) */
#endif
#ifdef HALO_DC_PROBE_BANDS
		/* port: (phase G1C's probe: as the lean loop's) */
		{
			struct object_datum const *banded = object_peek(data->object_index);

			dc_bench_band_open(DC_BAND_OBJECTS, BANDS_OBJECT_BAND(object_get_level_of_detail_pixels(data->object_index),
				dc_bench_band_of(
				banded->object.bounding_sphere_center.x - global_window_parameters.camera.position.x,
				banded->object.bounding_sphere_center.y - global_window_parameters.camera.position.y,
				banded->object.bounding_sphere_center.z - global_window_parameters.camera.position.z)));
			dc_bench_band_add(DC_BAND_WALKS, 1);
		}
#endif
#ifdef HALO_DC_PROBE_KINDS
		dc_kind_view(dc_kind_of(data->object_index));
		dc_kinds_look_count(data->object_index, 1);
		{
			int kind_saved = dc_kind_enter_object(data->object_index);

			render_object(data);
			dc_kind_leave(kind_saved);
		}
#else
		render_object(data);
#endif
#ifdef HALO_DC_PROBE_BANDS
		dc_bench_band_close();
#endif
	}
#ifdef HALO_DC_OCCLUSION_CHECK
	dc_occlusion_verdict = 0;
#endif

	return;
}

#ifdef HALO_DC_FLARE_NATIVE_ANY
/* port: (phase FN, build.py --flare-native) whether a model drawn is a unit's own (its shield's flare drawn natively, dc_xbox_native.c
flare_native_part; a held weapon inherits the unit's modifier but today's path shows no flare on it, so it keeps that path) */
boolean render_object_is_unit(
	long object_index)
{
	struct object_datum const *object = object_index != NONE ? object_try_and_peek(object_index) : NULL;

	return object && TEST_FLAG(_object_mask_unit, object->object.type);
}
#endif
