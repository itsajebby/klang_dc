/*
DC_PHASE_TIMERS.C

Where a frame's time goes, by the game's own phases, in a build made with
--phase-timers (build.py): the linker's --wrap puts a timer around each
function of PHASES (a call from another unit to it reaches __wrap_NAME,
which times __real_NAME), and dc_bench.c prints their milliseconds a frame
with each bench line:

	phases: game_tick=9.1 objects_update=4.0 render_frame=40.2 ...

Phases nest (game_tick holds objects_update; render_frame holds the draws),
so they don't add up. A call inside the function's own unit isn't wrapped.
With --perf-overlay the same numbers are a second QR code left of the bench
line's (H3: phase_keys), which `bench.py hardware --photo` reads with it.
*/

#include <kos.h>
#include <stdio.h>
#include <string.h>

#include "dc_bench.h"

extern const char halo_dc_build_commit[]; /* dc_build_id.c */
void halo_dc_perf_overlay_qr_slot(int slot, const char *text); /* dc_perf_overlay.c */

#ifdef HALO_DC_PHASE_TIMERS

typedef float real;

enum
{
	PHASE_GAME_TIME_UPDATE,
	PHASE_GAME_TICK,
	PHASE_OBJECTS_UPDATE,
	PHASE_EFFECTS_UPDATE,
	PHASE_GAME_ENGINE_UPDATE,
	PHASE_DIRECTOR_UPDATE,
	PHASE_OBSERVER_UPDATE,
	PHASE_HUD_UPDATE,
	PHASE_INPUT_UPDATE,
	PHASE_UI_WIDGETS,
	PHASE_SOUND_RENDER,
	PHASE_RENDER_FRAME,
	PHASE_RENDER_OBJECTS,
	PHASE_STRUCTURE_LIGHTMAPS,
	PHASE_PRESENT_FRAME,
	PHASE_UNIT_UPDATE,
	PHASE_BIPED_UPDATE,
	PHASE_WEAPON_UPDATE,
	PHASE_ITEM_UPDATE,
	/* PROBE (phase N9, the game side at 4 players): the tick's per-player
	parts, preparation's, the HUD's and the draw lines' set-up by phase,
	printed only (the QR code keeps the first PHASE_QR_COUNT) */
	PHASE_UNITS_UPDATE,
	PHASE_PLAYERS_BEFORE,
	PHASE_PLAYERS_AFTER,
	PHASE_FIRST_PERSON_UPDATE,
	PHASE_PLAYER_EFFECT_UPDATE,
	PHASE_ANTENNAS_UPDATE,
	PHASE_VISIBILITY,
	PHASE_LIGHTS_PREPROCESS,
	PHASE_STRUCTURE_PREPROCESS,
	PHASE_FIRST_PERSON_RENDER_UPDATE,
	PHASE_FIRST_PERSON_DRAW,
	PHASE_HUD_DRAW,
	PHASE_ENGINE_POST_RASTERIZE,
	PHASE_UI_WIDGETS_RENDER,
	PHASE_SKY,
	PHASE_LENS_FLARE_TESTS,
	PHASE_LENS_FLARES,
	PHASE_PARTICLES,
	PHASE_PARTICLE_SYSTEMS,
	PHASE_TRANSPARENT_GEOMETRY,
	PHASE_STRUCTURE_DIFFUSE,
	PHASE_LIGHTS_DIFFUSE,
	PHASE_STRUCTURE_FOG,
	PHASE_STRUCTURE_FOG_SCREEN,
	PHASE_STRUCTURE_TRANSPARENT,
	PHASE_OBJECT_TYPE_UPDATE,
	PHASE_VEHICLE_UPDATE,
	PHASE_SCENERY_UPDATE,
	PHASE_DEVICE_UPDATE,
	PHASE_MACHINE_UPDATE,
	PHASE_PROJECTILE_UPDATE,
	PHASE_GARBAGE_UPDATE,
	PHASE_COUNT
};
#define PHASE_QR_COUNT (PHASE_ITEM_UPDATE + 1)

static const char *const phase_names[PHASE_COUNT] =
{
	"game_time_update", "game_tick", "objects_update", "effects_update", "game_engine_update", "director_update",
	"observer_update", "hud_update", "input_update", "process_ui_widgets", "sound_render", "render_frame",
	"render_objects", "structure_render_lightmaps", "main_present_frame", "unit_update", "biped_update",
	"weapon_update", "item_update",
	"units_update", "players_update_before_game", "players_update_after_game", "first_person_weapons_update",
	"player_effect_update", "antennas_update", "structure_visibility_compute", "lights_preprocess_scene",
	"structure_render_preprocess", "first_person_weapon_render_update", "first_person_weapon_draw",
	"hud_draw_screen", "game_engine_post_rasterize_objects", "render_ui_widgets", "render_sky",
	"rasterizer_lens_flares_submit_occlusion_tests", "rasterizer_lens_flares_draw", "render_particles",
	"particle_systems_render", "rasterizer_transparent_geometry_draw", "structure_render_diffuse_texture",
	"lights_render_diffuse", "structure_render_fog", "structure_render_fog_screen",
	"structure_render_transparent_geometry", "object_type_update", "vehicle_update", "scenery_update",
	"device_update", "machine_update", "projectile_update", "garbage_update",
};

/* (the QR code's keys: dreamcast/tools/bench.py's PHASE_KEYS) */
static const char *const phase_keys[PHASE_QR_COUNT] =
{
	"gtu", "gt", "ou", "eu", "geu", "du", "obu", "hu", "iu", "ui", "sr", "rf", "ro", "sl", "pf", "uu", "bu", "wu", "itu",
};

/* PROBE (phase N7): preparation's counts and parts (dc_bench.h) */
unsigned long dc_prep_counts[DC_PREP_ITEM_COUNT];
unsigned long long dc_prep_times[DC_PREP_ITEM_COUNT];
static const char *const prep_names[DC_PREP_ITEM_COUNT] =
{
	"views", "walk", "clusters", "portals", "find_clusters", "subclusters", "find_objects", "objects", "lod",
	"render_state", "static", "dynamic", "lights_frame", "scene_lights", "surface_lists", "surfaces",
	"traverse", "hulls", "frustums", "inside", "model_setup", "node_matrices", "nodes", "hulls_front", "hulls_beside", "spheres_beside", "spheres_short", "subcluster_tests", "subcluster_masks", "hulls_direct",
};

static unsigned long long phase_totals[PHASE_COUNT];
/* (the calls an object's update phase had: the objects updated a frame) */
static unsigned long phase_calls[PHASE_COUNT];

#define PHASE_VOID(name, phase) \
	void __real_##name(void); \
	void __wrap_##name(void) \
	{ \
		unsigned long long start = dc_bench_now(); \
		__real_##name(); \
		phase_totals[phase] += dc_bench_now() - start; \
	}

#define PHASE_REAL(name, phase) \
	void __real_##name(real seconds); \
	void __wrap_##name(real seconds) \
	{ \
		unsigned long long start = dc_bench_now(); \
		__real_##name(seconds); \
		phase_totals[phase] += dc_bench_now() - start; \
	}

PHASE_REAL(game_time_update, PHASE_GAME_TIME_UPDATE)
PHASE_VOID(game_tick, PHASE_GAME_TICK)
PHASE_VOID(objects_update, PHASE_OBJECTS_UPDATE)
PHASE_REAL(effects_update, PHASE_EFFECTS_UPDATE)
PHASE_VOID(game_engine_update, PHASE_GAME_ENGINE_UPDATE)
PHASE_REAL(director_update, PHASE_DIRECTOR_UPDATE)
PHASE_REAL(observer_update, PHASE_OBSERVER_UPDATE)
PHASE_VOID(hud_update, PHASE_HUD_UPDATE)
PHASE_VOID(input_update, PHASE_INPUT_UPDATE)
PHASE_VOID(process_ui_widgets, PHASE_UI_WIDGETS)
PHASE_VOID(sound_render, PHASE_SOUND_RENDER)
PHASE_VOID(render_objects, PHASE_RENDER_OBJECTS)
PHASE_VOID(structure_render_lightmaps, PHASE_STRUCTURE_LIGHTMAPS)
PHASE_VOID(main_present_frame, PHASE_PRESENT_FRAME)

/* (an object type's update: TRUE to go on, as object_type_update reads it) */
#define PHASE_OBJECT(name, phase) \
	unsigned char __real_##name(long object_index); \
	unsigned char __wrap_##name(long object_index) \
	{ \
		unsigned long long start = dc_bench_now(); \
		unsigned char result = __real_##name(object_index); \
		phase_totals[phase] += dc_bench_now() - start; \
		phase_calls[phase]++; \
		return result; \
	}

PHASE_OBJECT(unit_update, PHASE_UNIT_UPDATE)
PHASE_OBJECT(biped_update, PHASE_BIPED_UPDATE)
PHASE_OBJECT(weapon_update, PHASE_WEAPON_UPDATE)
PHASE_OBJECT(item_update, PHASE_ITEM_UPDATE)
PHASE_OBJECT(object_type_update, PHASE_OBJECT_TYPE_UPDATE)
PHASE_OBJECT(vehicle_update, PHASE_VEHICLE_UPDATE)
PHASE_OBJECT(scenery_update, PHASE_SCENERY_UPDATE)
PHASE_OBJECT(device_update, PHASE_DEVICE_UPDATE)
PHASE_OBJECT(machine_update, PHASE_MACHINE_UPDATE)
PHASE_OBJECT(projectile_update, PHASE_PROJECTILE_UPDATE)
PHASE_OBJECT(garbage_update, PHASE_GARBAGE_UPDATE)

PHASE_VOID(units_update, PHASE_UNITS_UPDATE)
PHASE_VOID(players_update_before_game, PHASE_PLAYERS_BEFORE)
PHASE_VOID(players_update_after_game, PHASE_PLAYERS_AFTER)
PHASE_VOID(first_person_weapons_update, PHASE_FIRST_PERSON_UPDATE)
PHASE_VOID(player_effect_update, PHASE_PLAYER_EFFECT_UPDATE)
PHASE_REAL(antennas_update, PHASE_ANTENNAS_UPDATE)
PHASE_VOID(structure_visibility_compute, PHASE_VISIBILITY)
PHASE_VOID(lights_preprocess_scene, PHASE_LIGHTS_PREPROCESS)
PHASE_VOID(structure_render_preprocess, PHASE_STRUCTURE_PREPROCESS)
PHASE_VOID(first_person_weapon_render_update, PHASE_FIRST_PERSON_RENDER_UPDATE)
PHASE_VOID(first_person_weapon_draw, PHASE_FIRST_PERSON_DRAW)
PHASE_VOID(hud_draw_screen, PHASE_HUD_DRAW)
PHASE_VOID(game_engine_post_rasterize_objects, PHASE_ENGINE_POST_RASTERIZE)
PHASE_VOID(render_sky, PHASE_SKY)
PHASE_VOID(rasterizer_lens_flares_submit_occlusion_tests, PHASE_LENS_FLARE_TESTS)
PHASE_VOID(rasterizer_lens_flares_draw, PHASE_LENS_FLARES)
PHASE_VOID(render_particles, PHASE_PARTICLES)
PHASE_VOID(particle_systems_render, PHASE_PARTICLE_SYSTEMS)
PHASE_VOID(structure_render_diffuse_texture, PHASE_STRUCTURE_DIFFUSE)
PHASE_VOID(lights_render_diffuse, PHASE_LIGHTS_DIFFUSE)
PHASE_VOID(structure_render_fog, PHASE_STRUCTURE_FOG)
PHASE_VOID(structure_render_fog_screen, PHASE_STRUCTURE_FOG_SCREEN)
PHASE_VOID(structure_render_transparent_geometry, PHASE_STRUCTURE_TRANSPARENT)

void __real_rasterizer_transparent_geometry_draw(unsigned char water);
void __wrap_rasterizer_transparent_geometry_draw(unsigned char water)
{
	unsigned long long start = dc_bench_now();

	__real_rasterizer_transparent_geometry_draw(water);
	phase_totals[PHASE_TRANSPARENT_GEOMETRY] += dc_bench_now() - start;
}

void __real_render_ui_widgets(short local_player_index, const void *window_bounds);
void __wrap_render_ui_widgets(short local_player_index, const void *window_bounds)
{
	unsigned long long start = dc_bench_now();

	__real_render_ui_widgets(local_player_index, window_bounds);
	phase_totals[PHASE_UI_WIDGETS_RENDER] += dc_bench_now() - start;
}

void __real_render_frame(void *windows, short window_count, const void *page_index, const void *index, void *bitmap,
	real time_delta_since_tick_sec);
void __wrap_render_frame(void *windows, short window_count, const void *page_index, const void *index, void *bitmap,
	real time_delta_since_tick_sec)
{
	unsigned long long start = dc_bench_now();

	__real_render_frame(windows, window_count, page_index, index, bitmap, time_delta_since_tick_sec);
	phase_totals[PHASE_RENDER_FRAME] += dc_bench_now() - start;
}

/* the linker's --wrap list (build.py --phase-timers) */
const char *const halo_dc_phase_wrapped[] =
{
	"game_time_update", "game_tick", "objects_update", "effects_update", "game_engine_update", "director_update",
	"observer_update", "hud_update", "input_update", "process_ui_widgets", "sound_render", "render_frame",
	"render_objects", "structure_render_lightmaps", "main_present_frame", "unit_update", "biped_update",
	"weapon_update", "item_update",
	"units_update", "players_update_before_game", "players_update_after_game", "first_person_weapons_update",
	"player_effect_update", "antennas_update", "structure_visibility_compute", "lights_preprocess_scene",
	"structure_render_preprocess", "first_person_weapon_render_update", "first_person_weapon_draw",
	"hud_draw_screen", "game_engine_post_rasterize_objects", "render_ui_widgets", "render_sky",
	"rasterizer_lens_flares_submit_occlusion_tests", "rasterizer_lens_flares_draw", "render_particles",
	"particle_systems_render", "rasterizer_transparent_geometry_draw", "structure_render_diffuse_texture",
	"lights_render_diffuse", "structure_render_fog", "structure_render_fog_screen",
	"structure_render_transparent_geometry", "object_type_update", "vehicle_update", "scenery_update",
	"device_update", "machine_update", "projectile_update", "garbage_update", NULL
};

/* PROBE (phase N5's count): objects.c's generic update by object type and part, microseconds a frame
and a call, and how the resting objects fall */
#define OBJECT_TYPES 12
#define OBJECT_PARTS 9
extern unsigned long long halo_dc_object_part_time[OBJECT_TYPES][OBJECT_PARTS];
extern unsigned long halo_dc_object_calls[OBJECT_TYPES];
extern unsigned long halo_dc_object_rest[OBJECT_TYPES][5];

/* PROBE (phase N5's levers): objects.c's and object_lights.c's counts */
extern unsigned long halo_dc_object_counts[OBJECT_TYPES][4];
extern unsigned long halo_dc_light_counts[5];
extern unsigned long halo_dc_node_parts[OBJECT_TYPES][5];

static void halo_dc_object_parts_report(unsigned long frames)
{
	static const char *const types[OBJECT_TYPES] = { "biped", "vehicle", "weapon", "equipment", "garbage",
		"projectile", "scenery", "machine", "control", "light_fixture", "placeholder", "sound_scenery" };
	static const char *const parts[OBJECT_PARTS] = { "prelude", "type", "damage", "export", "nodes", "functions",
		"colors", "lights", "postprocess" };
	int type, part;

	for (type = 0; type < OBJECT_TYPES; type++)
	{
		unsigned long long total = 0;
		double calls = (double)halo_dc_object_calls[type];

		if (!halo_dc_object_calls[type])
			continue;
		printf("objparts: %s calls/frame=%.1f rest=%.1f stagger=%.1f near=%.1f deferred=%.1f us/call:", types[type],
			calls / frames, (double)halo_dc_object_rest[type][0] / frames, (double)halo_dc_object_rest[type][1] / frames,
			(double)halo_dc_object_rest[type][2] / frames, (double)halo_dc_object_rest[type][3] / frames);
		for (part = 0; part < OBJECT_PARTS; part++)
		{
			printf(" %s=%.1f", parts[part], (double)halo_dc_object_part_time[type][part] / calls);
			total += halo_dc_object_part_time[type][part];
		}
		printf(" total_us/frame=%.0f nodes/frame=%.1f reconnects/frame=%.1f unmoved/frame=%.1f reconnect_us/frame=%.0f\n",
			(double)total / frames, (double)halo_dc_object_counts[type][0] / frames,
			(double)halo_dc_object_counts[type][1] / frames, (double)halo_dc_object_counts[type][2] / frames,
			(double)halo_dc_object_counts[type][3] / frames);
		printf("objnodes: %s us/frame decode=%lu overlays=%lu preprocess=%lu interpolate=%lu walk=%lu\n", types[type],
			halo_dc_node_parts[type][0] / frames, halo_dc_node_parts[type][1] / frames, halo_dc_node_parts[type][2] / frames,
			halo_dc_node_parts[type][3] / frames, halo_dc_node_parts[type][4] / frames);
		for (part = 0; part < 4; part++)
			halo_dc_object_counts[type][part] = 0;
		for (part = 0; part < 5; part++)
			halo_dc_node_parts[type][part] = 0;
		for (part = 0; part < OBJECT_PARTS; part++)
			halo_dc_object_part_time[type][part] = 0;
		halo_dc_object_calls[type] = 0;
		for (part = 0; part < 5; part++)
			halo_dc_object_rest[type][part] = 0;
	}
}

/* dc_bench.c, with each bench line: the interval's phases, ms a frame */
void halo_dc_phase_report(unsigned long frames, unsigned long frame)
{
	char line[1536], code[256];
	int length = snprintf(line, sizeof(line), "phases:"), phase;
	int code_length = snprintf(code, sizeof(code), "H3 c=%s fr=%lu", halo_dc_build_commit, frame);

	if (!frames)
		return;
	for (phase = 0; phase < PHASE_COUNT; phase++)
	{
		double ms = (double)phase_totals[phase] / 1000.0 / (double)frames;

		length += snprintf(line + length, sizeof(line) - length, " %s=%.1f", phase_names[phase], ms);
		if (phase < PHASE_QR_COUNT)
			code_length += snprintf(code + code_length, sizeof(code) - code_length, " %s=%.2f", phase_keys[phase], ms);
		phase_totals[phase] = 0;
	}
	printf("%s\n", line);
	length = snprintf(line, sizeof(line), "phase_calls:");
	for (phase = 0; phase < PHASE_COUNT; phase++)
	{
		if (phase_calls[phase])
			length += snprintf(line + length, sizeof(line) - length, " %s=%.1f", phase_names[phase],
				(double)phase_calls[phase] / (double)frames);
		phase_calls[phase] = 0;
	}
	printf("%s\n", line);
	halo_dc_object_parts_report(frames);
	printf("objlights: reconnects/frame=%.1f unchanged/frame=%.1f us/frame=%.0f marker_us/frame=%.0f partition_us/frame=%.0f\n",
		(double)halo_dc_light_counts[0] / frames, (double)halo_dc_light_counts[1] / frames,
		(double)halo_dc_light_counts[2] / frames, (double)halo_dc_light_counts[3] / frames,
		(double)halo_dc_light_counts[4] / frames);
	memset(halo_dc_light_counts, 0, sizeof(halo_dc_light_counts));
#if defined(HALO_DC_TICK_WORK) || defined(HALO_DC_TICK_WORK_AB)
	{
		extern unsigned long halo_dc_memo_checks[3];

		printf("objmemo: hits/frame=%.1f unlike=%lu misses/frame=%.1f\n", (double)halo_dc_memo_checks[0] / frames,
			halo_dc_memo_checks[1], (double)halo_dc_memo_checks[2] / frames);
		memset(halo_dc_memo_checks, 0, sizeof(halo_dc_memo_checks));
	}
#endif
#if defined(HALO_DC_PARKED_NODES) || defined(HALO_DC_PARKED_NODES_AB)
	{
		extern unsigned long halo_dc_parked_checks[2];
		extern unsigned long halo_dc_parked_why[8];
		extern unsigned long halo_dc_parked_field[16];
		int i;

		printf("objparked: kept/frame=%.1f unlike=%lu why=", (double)halo_dc_parked_checks[0] / frames,
			halo_dc_parked_checks[1]);
		for (i = 0; i < 8; i++)
			printf("%lu%s", halo_dc_parked_why[i], i < 7 ? "," : " field=");
		for (i = 0; i < 16; i++)
			printf("%lu%s", halo_dc_parked_field[i], i < 15 ? "," : "\n");
		memset(halo_dc_parked_checks, 0, sizeof(halo_dc_parked_checks));
		memset(halo_dc_parked_why, 0, sizeof(halo_dc_parked_why));
		memset(halo_dc_parked_field, 0, sizeof(halo_dc_parked_field));
	}
#endif
	length = snprintf(line, sizeof(line), "prep:");
	for (phase = 0; phase < DC_PREP_ITEM_COUNT; phase++)
	{
		length += snprintf(line + length, sizeof(line) - length, " %s=%.1f", prep_names[phase],
			(double)dc_prep_counts[phase] / (double)frames);
		if (dc_prep_times[phase])
			length += snprintf(line + length, sizeof(line) - length, " %s_ms=%.2f", prep_names[phase],
				(double)dc_prep_times[phase] / 1000.0 / (double)frames);
		dc_prep_counts[phase] = 0;
		dc_prep_times[phase] = 0;
	}
	printf("%s\n", line);
	halo_dc_perf_overlay_qr_slot(1, code);
}

#else

void halo_dc_phase_report(unsigned long frames, unsigned long frame) { (void)frames; (void)frame; }

#endif
