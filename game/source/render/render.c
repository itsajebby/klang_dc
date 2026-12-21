/*
RENDER.C

symbols in this file:
001743B0 0020:
	_render_effects (0000)
001743D0 0010:
	_render_initialize (0000)
001743E0 0010:
	_render_initialize_for_new_map (0000)
001743F0 0010:
	_render_dispose_from_old_map (0000)
00174400 0010:
	_render_dispose (0000)
00174410 0110:
	_render_nonplayer_frame (0000)
00174520 00f0:
	_render_frame_pregame (0000)
00174610 0020:
	_render_frame_present (0000)
00174630 0070:
	_render_location_visible (0000)
001746A0 0050:
	_rendered_cluster_get (0000)
001746F0 03f0:
	_render_window (0000)
00174AE0 03f0:
	_render_player_frame (0000)
00174ED0 00f0:
	_render_frame (0000)
0029F44C 001f:
	??_C@_0BP@JNDFGHKA@c?3?2halo?2SOURCE?2render?2render?4c?$AA@ (0000)
0029F470 0061:
	??_C@_0GB@NHJDHKGO@location?9?$DOcluster_index?$DO?$DN0?5?$CG?$CG?5lo@ (0000)
0029F4D8 0052:
	??_C@_0FC@DLFICDJP@rendered_cluster_index?$DO?$DN0?5?$CG?$CG?5ren@ (0000)
0029F530 0052:
	??_C@_0FC@NBMIPGBN@window?9?$DOrender_camera?4viewport_b@ (0000)
0029F588 0051:
	??_C@_0FB@IDPOBHAJ@window?9?$DOrender_camera?4viewport_b@ (0000)
0029F5DC 002c:
	??_C@_0CM@LKHLGDKF@window?9?$DOrender_camera?4viewport_b@ (0000)
0029F608 002c:
	??_C@_0CM@HBCHLAAA@window?9?$DOrender_camera?4viewport_b@ (0000)
0029F638 006d:
	??_C@_0GN@PKELCNNH@?$CBmemcmp?$CI?$CGwindow?9?$DOrender_camera?4w@ (0000)
0029F6A8 0071:
	??_C@_0HB@BCLIBPGM@?$CBmemcmp?$CI?$CGwindow?9?$DOrender_camera?4v@ (0000)
0029F720 0048:
	??_C@_0EI@NGOLLMDP@?$CD?$CD?$CD?5ERROR?5something?5is?5wrong?5wit@ (0000)
0030D4D2 0004:
	_render_contrails_enabled (0000)
	_render_particles_enabled (0001)
	_render_particle_systems_enabled (0002)
	_render_weather_particle_systems_enabled (0003)
004B8B22 0001:
	_render_invalid_fog_warning_displayed (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries/errors.h"
#include "render.h"
#include "render_cameras_internal.h"
#include "render_particles.h"
#include "objects.h"
#include "render_sprite.h"
#include "scenario.h"
#include "structure_bsp_definitions.h"
#include "effects/player_effects.h"
#include "structures/structure_visibility.h"
#include "rasterizer.h"
#include "rasterizer/rasterizer_lights.h"
#include "profile.h"
#include "progress_bar.h"
#include "ui_widget.h"
#include "bink_playback.h"
#include "game.h"
#include "game_engine.h"
#include "interface/first_person_weapons.h"
#include "interface/interface.h"
#include "editor_stubs.h"
#include "render_debug.h"
#include "objects/object_lights_rendering.h"
#include "effects/particle_systems.h"
#include "effects/weather_particle_systems.h"
#include "main/main.h"
#include "structures/structures.h"
/* port: static transparent part links for the newly loaded model tags. */
#include "models/models.h"
/* port: the bench's budget lines (dreamcast/include/dc_bench.h): a window's
work charged by phase to structure, effects and HUD, the rest of it to the
render preparation (models charge themselves: rasterizer.c) */
#ifdef HALO_DREAMCAST
#include "dc_bench.h"
#ifdef DC_DEAD_VIEW_BUILT
#include "game/players.h" /* port: (phase DV: a dead player's view) */
#endif
/* port: (phase DV's DV-L) a lean dead view draws no decals, structure transparents, particles, weather, contrails, lens flares
or detail objects */
#ifdef DC_DEAD_VIEW_BUILT
#define DV_LEAN_OUT (dc_dead_view_lean_now != 0)
#else
#define DV_LEAN_OUT 0
#endif
/* port: PROBE (phase N135, dc_bench.c's window: DC_AB5 bit 5, HV4's, which this build does not read): no decal drawn */
#ifdef HALO_DC_PROBE_N135_AB
#define N135_DECALS (!DC_AB5(1u << 5))
#elif defined(HALO_DC_PROBE_N164_E)
/* PROBE (phase N164's CB-E, never a play build): no decal drawn at 3-4 views (dc_n164_flags bit 3) */
extern unsigned int dc_n164_flags;
#define N135_DECALS (!((dc_n164_flags & 8u) && main_get_window_count() >= 3))
#elif defined(HALO_DC_PROBE_N140)
/* PROBE (phase N140's kinds, dc_bench.h; never a play build): a removed kind at 3-4 views */
#define N140_OUT(flag) (DC_N140(flag) && main_get_window_count() >= DC_N140_MIN_VIEWS) /* (N148: from 2) */
#define N135_DECALS (!N140_OUT(DC_N140_DECALS_OUT))
#else
#define N135_DECALS 1
#endif
#ifndef N140_OUT
#define N140_OUT(flag) 0
#endif
/* port: (phase G1C's probe, dc_bench.h: the sky's own row in the band count) */
#ifdef HALO_DC_PROBE_BANDS
#define G1C_SKY_OPEN() (dc_bench_band_open(DC_BAND_SKY, -1), dc_bench_band_add(DC_BAND_WALKS, 1))
#define G1C_SKY_CLOSE() dc_bench_band_close()
#else
#define G1C_SKY_OPEN() ((void)0)
#define G1C_SKY_CLOSE() ((void)0)
#endif
#define RENDER_BENCH_LINE(line) ((void)dc_bench_line_enter(DC_BENCH_LINE_##line))
#else
#define RENDER_BENCH_LINE(line) ((void)0)
#define N135_DECALS 1
#define DC_SPLIT_FLARES_OFF 0
#define DC_HELD_WEAPON_FLARES 0
#define DC_HELD_WEAPON_LIGHTS_ONLY 0
#endif
#ifndef DV_LEAN_OUT
#define DV_LEAN_OUT 0
#endif
#define RENDER_DECALS (N135_DECALS && !DV_LEAN_OUT) /* (phase DV's DV-L) */
/* port: DIAGNOSTIC, the effects line by class (build.py --effects-census) */
#ifdef HALO_DREAMCAST
#include "dc_effects_census.h"
#else
#define DC_EFFECTS_CENSUS(class) ((void)0)
#endif

#ifdef HALO_DC_PRESENT_HIDE_CHECK
/* port: CHECK (build.py --present-hide-check): the preparation W runs before a view's sky, timed, and a view whose
scene was begun (its first draw made, the DMA waited for) before it or in it counted */
#include "dc_pvr.h"
#include <stdio.h>
#endif

/* ---------- constants */

enum
{
	_render_target_primary = 0,
	_render_target_secondary,
};

enum
{
	_decal_layer_primary = 0,
	_decal_layer_secondary,
	_decal_layer_light,
	_decal_layer_alpha_tested,
	_decal_layer_water,
};

enum
{
	_render_planar_fog_mode_fully_fogged = 2,
};

/* ---------- macros */

#define RASTERIZER_TARGET_RENDER_PRIMARY_WIDTH halo_screen_width()
#define RASTERIZER_TARGET_RENDER_PRIMARY_HEIGHT 480

/* ---------- structures */

/* ---------- prototypes */

static void render_nonplayer_frame(
	const struct render_window *window,
	long window_type);
static void render_window(
	short local_player_index,
	const struct render_camera *camera,
	const struct render_frustum *frustum,
	const struct render_camera *rasterizer_camera,
	const struct render_frustum *rasterizer_frustum,
	short rasterizer_target,
	boolean has_mirror);
static void render_player_frame(
	struct render_window *window,
	const point2d *screenshot_combined_index);

void render_sky(
	void);
#ifdef DC_PRESENT_HIDE_BUILT
/* port: (phase N67's W) render_sky.c, render_objects.c */
void render_sky_in_half(
	short half);
void render_objects_find(
	void);
#endif

/* ---------- globals */

struct render_globals render;

static boolean render_invalid_fog_warning_displayed;

extern short global_screenshot_count;

boolean render_contrails_enabled = TRUE;
boolean render_particles_enabled = TRUE;
boolean render_particle_systems_enabled = TRUE;
boolean render_weather_particle_systems_enabled = TRUE;

/* ---------- public code */

void render_effects(
	boolean enable)
{
	render_weather_particle_systems_enabled = enable;
	render_particle_systems_enabled = enable;
	render_particles_enabled = enable;
	render_contrails_enabled = enable;
}

void render_initialize(
	void)
{
	render_objects_initialize();
}

void render_initialize_for_new_map(
	void)
{
	/* port: preserve retail's energy-then-two-sided-glass compositing. */
	models_fix_transparent_part_links();
	render_objects_initialize_for_new_map();
}

void render_dispose_from_old_map(
	void)
{
	render_objects_dispose_from_old_map();
}

void render_dispose(
	void)
{
	render_objects_dispose();
}

static void render_nonplayer_frame(
	const struct render_window *window,
	long window_type)
{
	struct rasterizer_window_begin_parameters parameters;
#ifdef HALO_DREAMCAST
	/* port: a non-player window is 2D: the bench's HUD line */
	int bench_line = dc_bench_line_enter(DC_BENCH_LINE_HUD);
#endif

	profile_render_window_start(FALSE);
	memset(&parameters, 0, sizeof(parameters));

	render.camera = window->render_camera;
	render_camera_build_frustum(&render.camera, NULL, &render.frustum, TRUE);

	parameters.camera = window->rasterizer_camera;
	render_camera_build_frustum(&parameters.camera, NULL, &parameters.frustum, TRUE);

	parameters.rasterizer_target = _render_target_primary;
	parameters.suppress_clear = window_type == 0;
	parameters.window_index = NONE;
	rasterizer_window_begin(&parameters);

	switch (window_type)
	{
	case 0:
		/* letterbox bars and split screen dividers: laid out from the
		viewport, so not centered like the menus on a wide screen */
		interface_draw_fullscreen_overlays();
		rasterizer_debug_draw();
		break;

	case 1:
		halo_screen_ui_offset(TRUE);
		game_engine_nonplayer_post_rasterize();
		halo_screen_ui_offset(FALSE);
		break;

	default:
		match_assert("c:\\halo\\SOURCE\\render\\render.c", 287, !"unreachable");
		break;
	}

	rasterizer_window_end();
	profile_render_window_end();
#ifdef HALO_DREAMCAST
	dc_bench_line_leave(bench_line); /* port: (the bench's lines) */
#endif

	return;
}

void render_frame_pregame(
	struct render_window const *window,
	struct bitmap_data *bitmap)
{
	struct rasterizer_frame_begin_parameters parameters;
	struct rasterizer_window_begin_parameters rasterizer_parameters;

	render.frame_index++;

	rasterizer_frame_begin(&parameters);
	rasterizer_windows_begin();
	profile_render_window_start(FALSE);

	memset(&rasterizer_parameters, 0, sizeof(rasterizer_parameters));

	render.camera = window->render_camera;
	render_camera_build_frustum(&render.camera, NULL, &render.frustum, TRUE);

	rasterizer_parameters.camera = window->rasterizer_camera;
	render_camera_build_frustum(&rasterizer_parameters.camera, NULL, &rasterizer_parameters.frustum, TRUE);

	rasterizer_parameters.rasterizer_target = 0;
	rasterizer_window_begin(&rasterizer_parameters);

	halo_screen_ui_offset(TRUE);
	render_ui_widgets(0, &window->rasterizer_camera.viewport_bounds);
	halo_screen_ui_offset(FALSE);
	bink_playback_render();

	{
		real progress;
		if (game_map_loading_in_progress(&progress))
		{
			progress_bar_display(progress);
		}
	}

	rasterizer_window_end();
	profile_render_window_end();
	rasterizer_windows_end();
	rasterizer_frame_end();

	return;
}

void render_frame_present(
	const point2d *screenshot_index,
	struct bitmap_data *bitmap)
{
	rasterizer_present(bitmap, screenshot_index);

	return;
}

boolean render_location_visible(
	struct location *location)
{
	match_assert("c:\\halo\\SOURCE\\render\\render.c", 584, location->cluster_index>=0 && location->cluster_index<global_structure_bsp_get()->clusters.count);
	return TEST_FLAG(render.visible_cluster_flags[location->cluster_index>>5], location->cluster_index&31);
}

struct rendered_cluster *rendered_cluster_get(
	short rendered_cluster_index)
{
	match_assert("c:\\halo\\SOURCE\\render\\render.c", 592, rendered_cluster_index>=0 && rendered_cluster_index<render.rendered_cluster_count);
	return &render.rendered_clusters[rendered_cluster_index];
}

#ifdef HALO_DC_PRESENT_HIDE_CHECK
static void present_hide_check(
	unsigned long long microseconds,
	boolean begun_entry,
	boolean begun_visibility,
	boolean begun_before,
	boolean begun_in)
{
	static unsigned long views;
	static unsigned long views_begun_entry;
	static unsigned long views_begun_visibility;
	static unsigned long views_begun_before;
	static unsigned long views_begun_in;
	static unsigned long long total;

	views++;
	views_begun_entry += begun_entry ? 1 : 0;
	views_begun_visibility += begun_visibility ? 1 : 0;
	views_begun_before += begun_before ? 1 : 0;
	views_begun_in += begun_in ? 1 : 0;
	total += microseconds;
	if (views % 480 == 0)
	{
		printf("halo: present hide: %lu views, the preparation before the sky %llu us a view; the scene begun at the "
			"window's entry in %lu views, after its visibility in %lu, before the preparation in %lu, in it in %lu\n",
			views, total / views, views_begun_entry, views_begun_visibility, views_begun_before, views_begun_in);
	}

	return;
}
#endif

static void render_window(
	short local_player_index,
	const struct render_camera *camera,
	const struct render_frustum *frustum,
	const struct render_camera *rasterizer_camera,
	const struct render_frustum *rasterizer_frustum,
	short rasterizer_target,
	boolean has_mirror)
{
	struct rasterizer_window_begin_parameters parameters;
	short rendered_cluster_index;
#ifdef HALO_DC_PRESENT_HIDE_CHECK
	int hide_begun_entry, hide_begun_visibility;
#endif
#ifdef HALO_DREAMCAST
	/* port: the line the window was begun in, restored at its end */
	int bench_line = dc_bench_line_enter(DC_BENCH_LINE_PREP);
#endif

	profile_render_window_start(TRUE);
	render.scene_index++;
	memset(&parameters, 0, sizeof(parameters));

	render.local_player_index = local_player_index;
#if defined(HALO_DC_PROBE_N166) && defined(HALO_DC_PROBE_KINDS)
	dc_n166_view = local_player_index; /* PROBE (phase N166: a body in its own player's view) */
#endif
	render.camera = *camera;
	render.frustum = *frustum;
	parameters.camera = *rasterizer_camera;
	parameters.frustum = *rasterizer_frustum;
	parameters.rasterizer_target = rasterizer_target;
	parameters.has_mirror = has_mirror;
	parameters.window_index = render.window_index;
	parameters.fog = render.fog;

#ifdef HALO_DC_PRESENT_HIDE_CHECK
	hide_begun_entry = dc_pvr_scene_begun();
#endif
#ifdef DC_DEAD_VIEW_BUILT
	if (!dc_dead_view_hud_only) /* (DV-F frozen: no world) */
#endif
	structure_visibility_compute();
#ifdef HALO_DC_PRESENT_HIDE_CHECK
	hide_begun_visibility = dc_pvr_scene_begun();
#endif
#if defined(HALO_DC_PROBE_REACH) && defined(HALO_DC_PROBE_HIDDEN)
	/* PROBE (phase N117, dc_bench.h): the view's rendered clusters */
	if (DC_REACH_DUMP)
	{
		short k;

		printf("reach: v stop=%d view=%d cluster=%ld leaf=%ld sky=%d,%d n=%d eye=%.3f,%.3f,%.3f\n", dc_bench_hidden_stop,
			dc_bench_hidden_view, (long)render.cluster_index, (long)render.leaf_index, (int)render.visible_sky_model,
			(int)render.visible_sky_index, (int)render.rendered_cluster_count, (double)render.camera.position.x,
			(double)render.camera.position.y, (double)render.camera.position.z);
		for (k = 0; k < render.rendered_cluster_count; k++)
		{
			struct rendered_cluster const *c = &render.rendered_clusters[k];

			printf("reach: k stop=%d view=%d i=%d cluster=%d b=%.4f,%.4f,%.4f,%.4f\n", dc_bench_hidden_stop,
				dc_bench_hidden_view, (int)k, (int)c->cluster_index, (double)c->clip_bounds.x0, (double)c->clip_bounds.x1,
				(double)c->clip_bounds.y0, (double)c->clip_bounds.y1);
		}
	}
#endif
	player_effect_get_screen_flash(local_player_index, &parameters.screen_flash);
	rasterizer_window_begin(&parameters);

	if (!bink_playback_in_progress())
	{
#ifdef DC_DEAD_VIEW_BUILT
		if (!dc_dead_view_hud_only) /* (DV-F frozen: the world not drawn, the HUD below drawn in its band) */
		{
#endif
		build_sprite_prepare_for_window();
#ifdef DC_PRESENT_HIDE_BUILT
		/* port: (phase N67's W, build.py --present-hide) the view's preparation that draws nothing before its
		first draw, which waits for the last view's list DMA (dc_pvr.c scene_begin): the DMA runs behind it. A split
		view's clear waits for that draw, the sky's (dc_xbox_pvr.c). The sky's lens flares are queued first, as
		before, for the lights to submit; the objects found before, drawn after the sky, as before; the structure's
		surface lists, which only its passes read, before them */
		if (DC_PRESENT_HIDE)
		{
#ifdef HALO_DC_PRESENT_HIDE_CHECK
			unsigned long long hide_start = dc_bench_now();
			int hide_begun = dc_pvr_scene_begun();
#endif

			RENDER_BENCH_LINE(EFFECTS);
			DC_EFFECTS_CENSUS(SKY);
			G1C_SKY_OPEN();
			render_sky_in_half(1);
			G1C_SKY_CLOSE();
			DC_EFFECTS_CENSUS(OUTSIDE);
			RENDER_BENCH_LINE(PREP);
			first_person_weapon_render_update();
#if defined(HALO_DC_PROBE_N166) && defined(HALO_DC_PROBE_KINDS)
			{
				int n166_kind = dc_kind_enter(DC_KIND_P_LIGHTS); /* PROBE (phase N166) */

				lights_preprocess_scene();
				dc_kind_leave(n166_kind);
			}
#else
			lights_preprocess_scene();
#endif
			render_objects_find();
			structure_render_preprocess();
#ifdef HALO_DC_PRESENT_HIDE_CHECK
			present_hide_check(dc_bench_now() - hide_start, hide_begun_entry, hide_begun_visibility, hide_begun, !hide_begun && dc_pvr_scene_begun());
#endif
			RENDER_BENCH_LINE(EFFECTS);
			DC_EFFECTS_CENSUS(SKY);
			G1C_SKY_OPEN();
			render_sky_in_half(2);
			G1C_SKY_CLOSE();
			DC_EFFECTS_CENSUS(OUTSIDE);
			RENDER_BENCH_LINE(PREP);
			render_objects();
		}
		else
#endif
		{
			RENDER_BENCH_LINE(EFFECTS); /* port: (the bench's lines) */
			DC_EFFECTS_CENSUS(SKY);
			G1C_SKY_OPEN();
			render_sky();
			G1C_SKY_CLOSE();
			DC_EFFECTS_CENSUS(OUTSIDE);
			RENDER_BENCH_LINE(PREP);
			first_person_weapon_render_update();
#if defined(HALO_DC_PROBE_N166) && defined(HALO_DC_PROBE_KINDS)
			{
				int n166_kind = dc_kind_enter(DC_KIND_P_LIGHTS); /* PROBE (phase N166) */

				lights_preprocess_scene();
				dc_kind_leave(n166_kind);
			}
#else
			lights_preprocess_scene();
#endif
			render_objects();
			structure_render_preprocess();
		}
		RENDER_BENCH_LINE(STRUCTURE);
		structure_render_lightmaps();
		RENDER_BENCH_LINE(EFFECTS);
		DC_EFFECTS_CENSUS(LENS_FLARES);
		/* port: (phase N62, the split-screen tier: dc_bench.h) and the held weapons' flares (--held-weapon-flares),
		the only ones submitted where they are in force (object_lights.c) */
		if (!DC_SPLIT_FLARES_OFF || (DC_HELD_WEAPON_FLARES && !DC_HELD_WEAPON_LIGHTS_ONLY))
			rasterizer_lens_flares_submit_occlusion_tests();
		DC_EFFECTS_CENSUS(OUTSIDE);
		RENDER_BENCH_LINE(OBJECTS);
		render_object_shadows();
		RENDER_BENCH_LINE(STRUCTURE);
		lights_render_diffuse();

		RENDER_BENCH_LINE(EFFECTS);
		DC_EFFECTS_CENSUS(DECALS);
		rasterizer_decals_begin(_decal_layer_light);
		for (rendered_cluster_index = 0;
			RENDER_DECALS && rendered_cluster_index < render.rendered_cluster_count;
			rendered_cluster_index++)
		{
			rasterizer_decals_draw(rendered_cluster_get(rendered_cluster_index)->cluster_index);
		}
		rasterizer_decals_end();

		rasterizer_decals_begin(_decal_layer_alpha_tested);
		for (rendered_cluster_index = 0;
			RENDER_DECALS && rendered_cluster_index < render.rendered_cluster_count;
			rendered_cluster_index++)
		{
			rasterizer_decals_draw(rendered_cluster_get(rendered_cluster_index)->cluster_index);
		}
		rasterizer_decals_end();
		DC_EFFECTS_CENSUS(OUTSIDE);

		RENDER_BENCH_LINE(STRUCTURE);
		structure_render_diffuse_texture();

		RENDER_BENCH_LINE(EFFECTS);
		DC_EFFECTS_CENSUS(DECALS);
		rasterizer_decals_begin(_decal_layer_primary);
		for (rendered_cluster_index = 0;
			RENDER_DECALS && rendered_cluster_index < render.rendered_cluster_count;
			rendered_cluster_index++)
		{
			rasterizer_decals_draw(rendered_cluster_get(rendered_cluster_index)->cluster_index);
		}
		rasterizer_decals_end();

		rasterizer_decals_begin(_decal_layer_secondary);
		for (rendered_cluster_index = 0;
			RENDER_DECALS && rendered_cluster_index < render.rendered_cluster_count;
			rendered_cluster_index++)
		{
			rasterizer_decals_draw(rendered_cluster_get(rendered_cluster_index)->cluster_index);
		}
		rasterizer_decals_end();
		DC_EFFECTS_CENSUS(OUTSIDE);

		RENDER_BENCH_LINE(STRUCTURE);
		lights_render_specular();
		structure_render_specular_lightmaps();
		structure_render_reflection_lightmap_masks();
		structure_render_reflection_mirrors();
		structure_render_reflections();
		RENDER_BENCH_LINE(EFFECTS);
		DC_EFFECTS_CENSUS(STRUCTURE_TRANSPARENT);
		if (!N140_OUT(DC_N140_STRUCT_TRANSPARENT_OUT) && !DV_LEAN_OUT)
			structure_render_transparent_geometry();
		DC_EFFECTS_CENSUS(OUTSIDE);
		RENDER_BENCH_LINE(STRUCTURE);
		structure_render_fog();
		RENDER_BENCH_LINE(HUD);
		game_engine_post_rasterize_objects();
		RENDER_BENCH_LINE(EFFECTS);
		DC_EFFECTS_CENSUS(WEATHER);
		if (!DV_LEAN_OUT)
			weather_particle_systems_render();
		DC_EFFECTS_CENSUS(PARTICLES);
		if (!DV_LEAN_OUT)
			render_particles();
		DC_EFFECTS_CENSUS(PARTICLE_SYSTEMS);
		if (!N140_OUT(DC_N140_SYSTEMS_OUT) && !DV_LEAN_OUT)
			particle_systems_render();
		DC_EFFECTS_CENSUS(CONTRAILS);
		if (!N140_OUT(DC_N140_SYSTEMS_OUT) && !DV_LEAN_OUT)
			render_contrails_normal();
		DC_EFFECTS_CENSUS(SORT);
		rasterizer_transparent_geometry_draw(TRUE);

		DC_EFFECTS_CENSUS(WATER);
		rasterizer_decals_begin(_decal_layer_water);
		for (rendered_cluster_index = 0;
			RENDER_DECALS && rendered_cluster_index < render.rendered_cluster_count;
			rendered_cluster_index++)
		{
			rasterizer_decals_draw(rendered_cluster_get(rendered_cluster_index)->cluster_index);
		}
		rasterizer_decals_end();

		DC_EFFECTS_CENSUS(DETAIL_OBJECTS);
		if (!DV_LEAN_OUT)
			structure_render_detail_objects();
		DC_EFFECTS_CENSUS(SORT);
		rasterizer_transparent_geometry_draw(FALSE);
		rasterizer_transparent_geometry_stop();
		DC_EFFECTS_CENSUS(SCREEN);
		RENDER_BENCH_LINE(STRUCTURE);
		structure_render_fog_screen();
		RENDER_BENCH_LINE(EFFECTS);
		DC_EFFECTS_CENSUS(LENS_FLARES);
		/* port: (phase N62, the split-screen tier: dc_bench.h) and the held weapons' flares (--held-weapon-flares),
		the only ones submitted where they are in force (object_lights.c) */
		if ((!DC_SPLIT_FLARES_OFF || (DC_HELD_WEAPON_FLARES && !DC_HELD_WEAPON_LIGHTS_ONLY)) && !DV_LEAN_OUT)
			rasterizer_lens_flares_draw();
		DC_EFFECTS_CENSUS(OUTSIDE);
		/* port: the 3D view antialiased (display.anti_aliasing), before the
		HUD and menus are drawn over it */
		if (rasterizer_target == _render_target_primary)
		{
			halo_screen_anti_alias(
				rasterizer_camera->viewport_bounds.x0,
				rasterizer_camera->viewport_bounds.y0,
				rasterizer_camera->viewport_bounds.x1,
				rasterizer_camera->viewport_bounds.y1);
		}
#ifdef DC_DEAD_VIEW_BUILT
		}
		if (dc_dead_view_fade_now > 0)
			dc_pvr_view_fade((unsigned long)dc_dead_view_fade_now); /* (DV-B: the fade to black over the world, under the HUD) */
#endif
		RENDER_BENCH_LINE(HUD);
		if (!N140_OUT(DC_N140_HUD_OUT)
#ifdef HALO_DC_PROBE_N168
			/* PROBE (phase N168's HA, dc_bench.h): in every other frame a view (a measuring device) */
			&& !(N140_OUT(DC_N168_HUD_ALTERNATE) &&
				((halo_dc_frames_presented + (unsigned long)local_player_index) & 1) != 0)
#endif
			)
			interface_draw_screen();
		DC_EFFECTS_CENSUS(SCREEN);
		rasterizer_screen_flash();
		DC_EFFECTS_CENSUS(OUTSIDE);
		halo_screen_ui_offset(TRUE);
		render_ui_widgets(local_player_index, &rasterizer_camera->viewport_bounds);
		halo_screen_ui_offset(FALSE);
		RENDER_BENCH_LINE(PREP);
	}

	bink_playback_render();
	render_camera_debug_frustum(&render.camera, &render.frustum);
	render_debug();
	editor_render();
	rasterizer_debug_draw();
	rasterizer_window_end();
	profile_render_window_end();
#ifdef HALO_DREAMCAST
	dc_bench_line_leave(bench_line); /* port: (the bench's lines) */
#endif

	return;
}

static void render_player_frame(
	struct render_window *window,
	const point2d *screenshot_combined_index)
{
	struct render_camera *camera;
	boolean has_mirror;
	real_rectangle2d frustum_bounds;
	struct render_frustum frustum;
	struct render_frustum rasterizer_frustum;
	struct render_mirror mirror;

	camera = &window->render_camera;
	has_mirror = FALSE;

	structure_visibility_find_camera(camera);
	render.fog.runtime_flags = 0;
	scenario_get_atmospheric_fog(
		window->local_player_index,
		(word)render.visible_sky_index,
		&camera->position,
		&render.fog);
	structure_get_planar_fog((short)render.cluster_index, &render.fog);

	if (render.fog.atmospheric_maximum_distance != 0.0f &&
		render.visible_sky_index == NONE &&
		render.fog.planar_maximum_distance > render.fog.atmospheric_maximum_distance)
	{
		render.fog.planar_maximum_distance = render.fog.atmospheric_maximum_distance;
	}

	if (render.fog.atmospheric_maximum_density == 1.0f &&
		render.fog.atmospheric_maximum_distance != 0.0f)
	{
		window->render_camera.z_far = MIN(
			window->render_camera.z_far,
			render.fog.atmospheric_maximum_distance);
	}

	if (render.fog.planar_mode == _render_planar_fog_mode_fully_fogged &&
		render.fog.planar_maximum_distance != 0.0f)
	{
		window->render_camera.z_far = MIN(
			window->render_camera.z_far,
			render.fog.planar_maximum_distance);
	}

	if (window->render_camera.z_far <= window->render_camera.z_near)
	{
		if (!render_invalid_fog_warning_displayed)
		{
			error(2, "### ERROR something is wrong with the fog in the sky tag or the fog tag");
			render_invalid_fog_warning_displayed = TRUE;
		}

		window->render_camera.z_far = window->render_camera.z_near + 0.01f;
	}

	match_assert(
		"c:\\halo\\SOURCE\\render\\render.c",
		187,
		!memcmp(&window->render_camera.viewport_bounds,
			&window->rasterizer_camera.viewport_bounds,
			sizeof(rectangle2d)));
	match_assert(
		"c:\\halo\\SOURCE\\render\\render.c",
		188,
		!memcmp(&window->render_camera.window_bounds,
			&window->rasterizer_camera.window_bounds,
			sizeof(rectangle2d)));

	render_camera_build_frustum_bounds(camera, &frustum_bounds);

	if (screenshot_combined_index != NULL)
	{
		long tile_count;

		tile_count = global_screenshot_count * global_screenshot_size;
		if (tile_count > 0)
		{
			real tile_width;
			real tile_height;
			real_rectangle2d adjusted_bounds;

			tile_width = (frustum_bounds.x1 - frustum_bounds.x0) / (real)tile_count;
			tile_height = (frustum_bounds.y1 - frustum_bounds.y0) / (real)tile_count;
			adjusted_bounds.x0 =
				(real)screenshot_combined_index->x * tile_width + frustum_bounds.x0;
			adjusted_bounds.y0 =
				(real)(tile_count - screenshot_combined_index->y - 1) * tile_height + frustum_bounds.y0;
			adjusted_bounds.x1 = adjusted_bounds.x0 + tile_width;
			adjusted_bounds.y1 = adjusted_bounds.y0 + tile_height;
			frustum_bounds = adjusted_bounds;
		}
	}

	render_camera_build_frustum(camera, &frustum_bounds, &frustum, TRUE);
	render_camera_build_frustum(
		&window->rasterizer_camera,
		&frustum_bounds,
		&rasterizer_frustum,
		TRUE);

	if (main_get_window_count() == 1)
	{
		if (structure_visibility_find_mirror(camera, &frustum, &mirror))
		{
			short saved_cluster_index;
			struct render_camera mirror_camera;
			struct render_frustum mirror_frustum;

			saved_cluster_index = (short)render.cluster_index;
			match_assert("c:\\halo\\SOURCE\\render\\render.c", 225, window->render_camera.viewport_bounds.x0==0);
			match_assert("c:\\halo\\SOURCE\\render\\render.c", 226, window->render_camera.viewport_bounds.y0==0);
			match_assert("c:\\halo\\SOURCE\\render\\render.c", 227, window->render_camera.viewport_bounds.x1==RASTERIZER_TARGET_RENDER_PRIMARY_WIDTH);
			match_assert("c:\\halo\\SOURCE\\render\\render.c", 228, window->render_camera.viewport_bounds.y1==RASTERIZER_TARGET_RENDER_PRIMARY_HEIGHT);

			render_camera_mirror(camera, &mirror, &mirror_camera);
			render_camera_build_frustum(
				&mirror_camera,
				&frustum_bounds,
				&mirror_frustum,
				TRUE);

			rasterizer_profile_enable(FALSE);
			render.cluster_index = mirror.cluster_index;
			render_window(
				NONE,
				&mirror_camera,
				&mirror_frustum,
				&mirror_camera,
				&mirror_frustum,
				_render_target_secondary,
				FALSE);
			render.cluster_index = saved_cluster_index;
			rasterizer_profile_enable(TRUE);
			has_mirror = TRUE;
		}
	}

	render_window(
		window->local_player_index,
		camera,
		&frustum,
		&window->rasterizer_camera,
		&rasterizer_frustum,
		_render_target_primary,
		has_mirror);

	return;
}

#ifdef DC_DEAD_VIEW_BUILT
/* port: (phase DV, an internal note; dc_bench.h) a dead local player's view, waiting to respawn (its unit gone,
its body kept: players.c's dead_unit_index), DV-F frozen or DV-L lean. Rendering only: the game state is the same */
int dc_dead_view_lean_now, dc_dead_view_hud_only, dc_dead_view_black_now, dc_dead_view_fade_now;
short dc_dead_view_band_y0 = -1, dc_dead_view_band_y1 = -1;
short dc_dead_view_hud_band[4][2] = { { -1, -1 }, { -1, -1 }, { -1, -1 }, { -1, -1 } };
short dc_dead_view_hud_block[4][2] = { { -1, -1 }, { -1, -1 }, { -1, -1 }, { -1, -1 } };
unsigned long dc_dead_view_counts[6];
/* (DV-B: the ticks the fade to black takes, from the death, 30: one second (the user, 2026-12-13; 20 was the first cut); the body's fall is shorter;
build.py --dead-view-black-ticks N sets it: the user, 2026-12-13, "maybe a slower fade") */
#ifndef HALO_DC_DV_BLACK_TICKS
#define HALO_DC_DV_BLACK_TICKS 30
#endif
#define DV_BLACK_RAMP_TICKS HALO_DC_DV_BLACK_TICKS
static struct
{
	short frames; /* DV-F: the frames drawn dead with it on (1 the camera kept, 2 drawn with it, then frozen) */
	short black; /* DV-B: the frames drawn all black (the first two: both frame buffers) */
	long start_tick; /* DV-B: the game tick of the first dead frame drawn */
	struct render_camera render_camera, rasterizer_camera;
} dead_view[MAXIMUM_LOCAL_PLAYERS];

/* (0 alive or not DV's: drawn as before; 1 DV-F's held frames; 2 DV-F frozen: the HUD band only (DV-B: the message block over
black); 3 DV-L lean; 4 DV-B fading: the world, then a black quad; 5 DV-B black: no world, the whole quadrant black, the HUD) */
static int dead_view_mode(struct render_window *window)
{
	short local = window->local_player_index;
	long player_index;
	struct player_datum *player;

	if (!VALID_INDEX(local, MAXIMUM_LOCAL_PLAYERS))
		return 0;
	player_index = local_player_get_player_index(local);
	player = player_index != NONE ? player_get(player_index) : NULL;
	if (!player || player->unit_index != NONE || player->dead_unit_index == NONE ||
		!(DC_DEAD_VIEW_FREEZE || DC_DEAD_VIEW_LEAN || DC_DEAD_VIEW_BLACK))
	{
		dead_view[local].frames = 0;
		dead_view[local].black = 0;
		return 0;
	}
	if (DC_DEAD_VIEW_BLACK)
	{
		long ticks;

		if (++dead_view[local].frames == 1)
			dead_view[local].start_tick = game_time_get();
		ticks = game_time_get() - dead_view[local].start_tick;
		if (ticks < DV_BLACK_RAMP_TICKS)
		{
			dc_dead_view_fade_now = (int)((ticks + 1) * 255 / DV_BLACK_RAMP_TICKS);
			return 4;
		}
		if (++dead_view[local].black <= 2)
			return 5; /* (all black, twice, whatever the HUD: both frame buffers hold the black quadrant) */
#ifdef HALO_DC_PROBE_DV_TRACE
		if (dead_view[local].black == 3)
			printf("dv: view %d frozen (band %d-%d)\n", (int)local, (int)dc_dead_view_hud_block[local][0],
				(int)dc_dead_view_hud_block[local][1]);
#endif
		return dc_dead_view_hud_block[local][0] >= 0 ? 2 : 5;
	}
	if (DC_DEAD_VIEW_LEAN)
	{
		dead_view[local].frames = 0;
		return 3;
	}
	dead_view[local].frames++;
	if (dead_view[local].frames == 1)
	{
		/* (the camera of the first dead frame drawn kept: the next frame drawn with it, so both frame buffers hold the same
		picture of the quadrant before it is frozen) */
		dead_view[local].render_camera = window->render_camera;
		dead_view[local].rasterizer_camera = window->rasterizer_camera;
		return 1;
	}
	if (dead_view[local].frames == 2)
	{
		window->render_camera = dead_view[local].render_camera;
		window->rasterizer_camera = dead_view[local].rasterizer_camera;
		return 1;
	}
#ifdef HALO_DC_PROBE_DV_TRACE
	if (dead_view[local].frames == 3)
		printf("dv: view %d frozen (band %d-%d)\n", (int)local, (int)dc_dead_view_hud_band[local][0],
			(int)dc_dead_view_hud_band[local][1]); /* (bench.py's strict: a frozen view's quadrant shown stale is DV-F's) */
#endif
	return dc_dead_view_hud_band[local][0] >= 0 ? 2 : 1;
}
#endif

void render_frame(
	struct render_window *windoze,
	short window_count,
	const point2d *screenshot_page_index,
	const point2d *screenshot_index,
	struct bitmap_data *screenshot_bitmap,
	real time_delta_since_tick_sec)
{
	struct rasterizer_frame_begin_parameters parameters;
	short window_index;
	struct render_window *window;
	point2d screenshot_combined_index;

	render.frame_index++;
#ifdef HALO_DC_PROBE_N151_COUNT
	{
		void n151_frame(void); /* port: PROBE (phase N151): the rays' census's frames (collisions.c) */

		n151_frame();
	}
#endif
	render.time_delta_since_tick_sec = time_delta_since_tick_sec;
	memset(&parameters, 0, sizeof(parameters));
	/* continuous between ticks (render_interpolation.c) */
	parameters.game_time_sec = render_interpolation_game_time_sec(game_time_get());
	rasterizer_frame_begin(&parameters);
	rasterizer_windows_begin();

	for (window_index = 0; window_index < window_count; window_index++)
	{
		long window_type;

		window = &windoze[window_index];
		render.window_index = window_index;
		if (window->console_window)
		{
			window_type = 0;
		}
		else if (window->local_player_index != NONE)
		{
			if (screenshot_index != NULL && screenshot_page_index != NULL)
			{
				screenshot_combined_index.x =
					screenshot_page_index->x * global_screenshot_size + screenshot_index->x;
				screenshot_combined_index.y =
					screenshot_page_index->y * global_screenshot_size + screenshot_index->y;
			}

			/* port: (phase MX's tour, a probe: each player's view timed apart, dc_bench.h) */
#ifdef HALO_DC_TEST_TOUR
			dc_bench_tour_view(window_index, 0);
#elif defined(HALO_DC_PROBE_HIDDEN)
			dc_bench_hidden_window(window_index, 0); /* port: (phase HV's probe, dc_bench.h) */
#endif
#ifdef DC_DEAD_VIEW_BUILT
			{
				int dv_mode = dead_view_mode(window);
#ifdef HALO_DC_PROBE_DV_TRACE
				{
					/* (PROBE: each local player's death and respawn printed, for the pictures' clips: dv_capture.py) */
					static signed char traced[MAXIMUM_LOCAL_PLAYERS];
					short local = window->local_player_index;
					long traced_index = local_player_get_player_index(local);
					int dead = traced_index != NONE && player_get(traced_index)->unit_index == NONE &&
						player_get(traced_index)->dead_unit_index != NONE;

					if (VALID_INDEX(local, MAXIMUM_LOCAL_PLAYERS) && dead != traced[local])
					{
						traced[local] = (signed char)dead;
						printf("dv: view %d %s at frame %ld mode %d\n", (int)local, dead ? "dead" : "alive",
							(long)render.frame_index, dv_mode);
					}
				}
#endif

				dc_dead_view_counts[dv_mode == 0 ? 0 : dv_mode == 1 ? 1 : dv_mode == 2 ? 2 : dv_mode == 3 ? 3 : dv_mode == 4 ? 4 : 5]++;
				dc_dead_view_lean_now = dv_mode == 3;
				dc_dead_view_hud_only = dv_mode == 2 || dv_mode == 5;
				dc_dead_view_black_now = DC_DEAD_VIEW_BLACK && dc_dead_view_hud_only;
				if (dv_mode == 2)
				{
					/* (DV-F frozen: a scene of the HUD band's tile rows only, the world not drawn: dc_pvr_view narrows the
					view's rectangle to it, so the rest of the quadrant keeps its frozen picture; DV-B: the message block's) */
					short y0 = window->rasterizer_camera.viewport_bounds.y0;
					short (*band)[2] = DC_DEAD_VIEW_BLACK ? dc_dead_view_hud_block : dc_dead_view_hud_band;

					dc_dead_view_band_y0 = (short)(y0 + band[window->local_player_index][0]);
					dc_dead_view_band_y1 = (short)(y0 + band[window->local_player_index][1]);
				}
				else if (dv_mode == 5)
				{
					/* (DV-B black: the whole quadrant, cleared black, nothing drawn but the HUD) */
					dc_dead_view_band_y0 = window->rasterizer_camera.viewport_bounds.y0;
					dc_dead_view_band_y1 = window->rasterizer_camera.viewport_bounds.y1;
				}
				dc_dead_view_fade_now = dv_mode == 4 ? dc_dead_view_fade_now : 0;
				render_player_frame(
					window,
					screenshot_index != NULL ? &screenshot_combined_index : NULL);
				dc_dead_view_lean_now = 0;
				dc_dead_view_hud_only = 0;
				dc_dead_view_black_now = 0;
				dc_dead_view_fade_now = 0;
				dc_dead_view_band_y0 = dc_dead_view_band_y1 = -1;
			}
#else
			render_player_frame(
				window,
				screenshot_index != NULL ? &screenshot_combined_index : NULL);
#endif
#ifdef HALO_DC_TEST_TOUR
			dc_bench_tour_view(window_index, 1);
#elif defined(HALO_DC_PROBE_HIDDEN)
			dc_bench_hidden_window(window_index, 1);
#endif
			continue;
		}
		else
		{
			window_type = 1;
		}

		render_nonplayer_frame(window, window_type);
	}

	/* port: (the bench's HUD line) */
#ifdef HALO_DREAMCAST
	DC_BENCH_LINE(DC_BENCH_LINE_HUD,
		halo_screen_ui_offset(TRUE);
		progress_bar_eachframe();
		halo_screen_ui_offset(FALSE));
#else
	halo_screen_ui_offset(TRUE);
	progress_bar_eachframe();
	halo_screen_ui_offset(FALSE);
#endif
	rasterizer_windows_end();
	rasterizer_frame_end();

	return;
}

/* ---------- private code */
