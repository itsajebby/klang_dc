/*
RENDER_SKY.C

symbols in this file:
0017C290 04d0:
	_render_sky (0000)
002A007C 0004:
	__real@3f7fc000 (0000)
002A0080 0004:
	__real@447ff800 (0000)
002A0088 0048:
	??_C@_0EI@POBIDGNL@?$CBrender?4visible_sky_model?5?$HM?$HM?5sce@ (0000)
002A00D0 0023:
	??_C@_0CD@OBGDMKCP@c?3?2halo?2SOURCE?2render?2render_sky@ (0000)
004C04F8 0020:
	_bss_004c04f8 (0000)
*/

/* ---------- headers */

#include "cseries.h"

#include "render.h"
#include "cseries/errors.h"
#include "models/model_animation_definitions.h"
#include "models/model_definitions.h"
#include "models/models.h"
#include "objects/object_lights.h"
#include "objects/objects.h"
#include "rasterizer/rasterizer.h"
#include "scenario/scenario.h"
#include "main/main.h" /* port: (--sky-skip: the map's name) */
#ifdef HALO_DREAMCAST
#include "dc_bench.h"
#include "dc_pvr.h"
#include "dc_visibility.h" /* port: (N17's count of the sky faces the structure hides) */
#include "dc_xbox_native.h" /* port: (phase N38: the sky's records) */
#if defined(HALO_DC_SKY_PANORAMA) || defined(HALO_DC_SKY_PANORAMA_AB)
#include "dc_sky_dome.h" /* port: (phase N65: the sky baked on a dome) */
#ifdef HALO_DC_SKY_CLOUD_DECK
#include "dc_sky_clouds.h" /* port: (phase CLB: the clouds moving over the dome) */
#endif
#define DC_SKY_PANORAMA_BUILT
#ifdef HALO_DC_SKY_PANORAMA
#define DC_SKY_PANORAMA() 1
#else
#define DC_SKY_PANORAMA() (DC_AB3(DC_AB3_SKY_PANORAMA) != 0)
#endif
#endif
#ifdef HALO_DC_EFFECTS_CENSUS
#include "dc_effects_census.h" /* port: (PROBE, phase N65: the sky's counts) */
#endif
#ifdef HALO_DC_SKY_LOOK
#include <stdio.h> /* port: (PROBE, phase N65: --sky-look's cameras) */
#include "rasterizer/rasterizer_console_vars.h" /* port: (PROBE, --sky-look +16: rasterizer_debug_options) */
#endif
#endif

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct sky
{
	struct tag_reference model;
	struct tag_reference animation_graph;
	byte pad20[0x8C];
	struct tag_block render_model_regions;
	struct tag_block animations;
	struct tag_block lights;
};

struct sky_render_model_region
{
	byte unused[0x24];
};

struct sky_animation
{
	short animation_index;
	word pad2;
	real period;
	byte unused8[0x1C];
};

struct sky_light
{
	struct tag_reference lens_flare;
	char marker_name[TAG_STRING_LENGTH + 1];
	byte pad31[0x37];
	real_euler_angles2d direction;
	byte pad70[4];
};

typedef char verify_sky_animations_offset[offsetof(struct sky, animations) == 0xB8 ? 1 : -1];
typedef char verify_sky_lights_offset[offsetof(struct sky, lights) == 0xC4 ? 1 : -1];
typedef char verify_sky_animation_size[sizeof(struct sky_animation) == 0x24 ? 1 : -1];
typedef char verify_sky_light_size[sizeof(struct sky_light) == 0x74 ? 1 : -1];
typedef char verify_sky_render_lighting_size[sizeof(struct render_lighting) == 0x74 ? 1 : -1];

/* ---------- prototypes */

static void render_sky_data_error(
	char const *problem);

/* ---------- globals */

static real render_sky_globals[MAXIMUM_SKIES_PER_SCENARIO] = {0.f};
#if defined(HALO_DC_SKY_LOOK) && (HALO_DC_SKY_LOOK & 16)
/* port: (PROBE, --sky-look +16) the models' switch as the start script set it, while the sky is drawn with it on */
static boolean sky_look_draw_models;
#endif

#ifdef DC_PRESENT_HIDE_BUILT
/* port: (phase N67's W, build.py --present-hide) the sky in two halves, render_window's: its phases, matrices and lens
flares first, which the lights then submit; its draw, the view's first, after the view's preparation. The first half's
matrices kept for the draw */
static short render_sky_half;
/* (a sky model's nodes: every multiplayer map's has one; a sky with more than this is drawn in the first half, as
before --present-hide, and the second does nothing) */
#define RENDER_SKY_HELD_NODES 8
static real_matrix4x3 render_sky_held_matrices[RENDER_SKY_HELD_NODES];
static boolean render_sky_drawn_early;
static real render_sky_held_scales[MAXIMUM_SKIES_PER_SCENARIO];
#endif

/* ---------- public code */

#ifdef DC_PRESENT_HIDE_BUILT
/* port: (--present-hide) half 1 the sky's phases, matrices and lens flares, 2 its draw from them */
void render_sky_in_half(
	short half)
{
	render_sky_half = half;
	if (half == 1)
		render_sky_drawn_early = FALSE;
	render_sky();
	render_sky_half = 0;

	return;
}
#endif

#ifdef HALO_DC_SKY_SKIP
/* port: the maps whose sky is not drawn (the project plan D96, the indoor-sky cut, tier 3: on by default since 2026-11-11 for
the maps listed here, chosen at run time by the map's name, so no map's container changes; build.py
--no-sky-skip-maps bisects, --sky-skip is every map's, --sky-skip-ab the console's A/B windows): Damnation's, an indoor
map whose sky shows through its skylights only (N102 10.3: no pixel at its CTF spawn; the console, disc 264: -0.55 ms
at 4 views), and Prisoner's since 2026-12-18 (the user: "Cheapest possible standin"; N165's D: -1.4..-1.6 at 4 views, tier 3).
(one name test a view) */
static boolean render_sky_skipped(
	unsigned long *clear_color)
{
#ifdef HALO_DC_SKY_SKIP_ALL
	*clear_color = 0;
	return TRUE;
#else
	/* (a map's own clear colour, 0xAARRGGBB, or 0 for the sky's mean colour: Prisoner's is the deep blue of its skylights'
	sky, the median of the "off" picture's sky pixels without the stars (8, 8, 148), the user's 2026-12-18 "the darker blue
	closer to what would be in the window") */
	static struct { char const *name; unsigned long color; } const maps[] =
	{
		{ "damnation", 0 },
		{ "prisoner", 0xFF080894ul },
	};
	char const *name = main_get_map_name();
	short i;

#ifdef HALO_DC_SKY_SKIP_AB
	if (!DC_AB3(DC_AB3_SKY_SKIP))
		return FALSE;
#endif
	for (i = 0; name != NULL && i < (short)NUMBEROF(maps); i++)
	{
		if (strstr(name, maps[i].name) != NULL)
		{
			*clear_color = maps[i].color;
			return TRUE;
		}
	}
	return FALSE;
#endif
}
#endif

void render_sky(
	void)
{
	real_matrix4x3 node_matrices[MAXIMUM_NODES_PER_ANIMATION];
	struct real_orientation node_orientations[MAXIMUM_NODES_PER_ANIMATION];
	struct render_lighting render_model_lighting;
	real region_scales[MAXIMUM_SKIES_PER_SCENARIO];
	real_matrix4x3 view_matrix;
	struct object_marker light_marker;
	struct sky *sky;
	struct model *model;
	struct animation_graph *animation_graph;
	short i;
#ifdef HALO_DC_SKY_COUNT
	unsigned long long sky_count_start;
#endif
#ifdef DC_NATIVE_SKY_BUILT
	int native_sky;
#endif
#ifdef HALO_DC_PROBE_PSK_POS
	/* PROBE (PSK; never a play build): each view's eye and look, printed at its first draws (a sightline's numbers) */
	{
		static int psk_pos_told;

		if (psk_pos_told < 8)
		{
			printf("halo: psk-pos: eye %.2f %.2f %.2f forward %.3f %.3f %.3f\n", render.camera.position.x,
				render.camera.position.y, render.camera.position.z, render.camera.forward.i, render.camera.forward.j,
				render.camera.forward.k);
			psk_pos_told++;
		}
	}
#endif
#ifdef DC_SKY_PANORAMA_BUILT
	int sky_dome_drawn = 0;
#endif

	if (render.visible_sky_model)
	{
		match_assert(
			"c:\\halo\\SOURCE\\render\\render_sky.c",
			0x26,
			!render.visible_sky_model || scenario_get_sky(render.visible_sky_index));

		if (render.visible_sky_model)
		{
			sky = scenario_get_sky(render.visible_sky_index);
			model = model_definition_get(sky->model.index);
#ifdef DC_PRESENT_HIDE_BUILT
			/* port: (--present-hide) the draw from the first half's matrices */
			if (render_sky_half == 2)
			{
				if (render_sky_drawn_early)
					return;
				csmemcpy(node_matrices, render_sky_held_matrices,
					sizeof(node_matrices[0]) * MIN(model->nodes.count, RENDER_SKY_HELD_NODES));
				csmemcpy(region_scales, render_sky_held_scales, sizeof(region_scales));
				goto render_sky_draw;
			}
#endif
			model_get_node_orientations(model, node_orientations);

			if (sky->animation_graph.index != NONE)
			{
				/* port: no more animations than render_sky_globals holds (a
				map's count) */
				short animation_count = (short)MIN(sky->animations.count, (long)NUMBEROF(render_sky_globals));

				animation_graph = animation_graph_definition_get(sky->animation_graph.index);
				if (sky->animations.count>animation_count)
				{
					render_sky_data_error("animations");
				}
				for (i = 0; i < animation_count; i++)
				{
					struct sky_animation *sky_animation = TAG_BLOCK_GET_ELEMENT(
						&sky->animations,
						i,
						struct sky_animation);

					/* port: and the animation read (the i-th) is one the graph
					has too */
					if (sky_animation->animation_index >= 0 &&
						sky_animation->animation_index < animation_graph->animations.count &&
						i < animation_graph->animations.count &&
						sky_animation->period != 0.f)
					{
						struct animation *animation = TAG_BLOCK_GET_ELEMENT(
							&animation_graph->animations,
							i,
							struct animation);

						/* port: and no more nodes than node_orientations holds (a
						map's count) */
						if (animation->node_count > MAXIMUM_NODES_PER_ANIMATION)
						{
							render_sky_data_error("animation nodes");
						}
						else if (animation->node_count == model->nodes.count)
						{
							real phase = (real)fmod(
								(double)(render.time_delta_since_tick_sec / sky_animation->period + render_sky_globals[i]),
								1.0);
							render_sky_globals[i] = phase;
							overlay_animation_apply_continuous(
								animation,
								animation->frame_count * phase,
								node_orientations);
						}
					}
				}
			}

			model_node_matrices_from_orientations(
				model,
				node_matrices,
				node_orientations,
				global_origin3d,
				global_forward3d,
				global_up3d);

			/* port: no more than region_scales holds (a map's count) */
			if (sky->render_model_regions.count>(long)NUMBEROF(region_scales))
			{
				render_sky_data_error("shader functions");
			}
			for (i = 0; i < sky->render_model_regions.count && i < (short)NUMBEROF(region_scales); i++)
			{
				TAG_BLOCK_GET_ELEMENT(
					&sky->render_model_regions,
					i,
					struct sky_render_model_region);
				region_scales[i] = 1.f;
			}

			for (i = 0; i < sky->lights.count; i++)
			{
				struct sky_light *light = TAG_BLOCK_GET_ELEMENT(
					&sky->lights,
					i,
					struct sky_light);

				if (light->lens_flare.index != NONE)
				{
					real_vector3d direction;

					if (csstrlen(light->marker_name) != 0)
					{
						if (model_get_marker_by_name(
							sky->model.index,
							light->marker_name,
							NULL,
							NULL,
							NONE,
							node_matrices,
							FALSE,
							&light_marker,
							1) == 0)
						{
							goto next_light;
						}

						vector_from_points3d(
							&render.camera.position,
							&light_marker.matrix.position,
							&direction);
						normalize3d(&direction);
					}
					else
					{
						vector3d_from_euler_angles2d(&direction, &light->direction);
					}

					{
						point_from_line3d(
							&render.camera.position,
							&direction,
							1023.875f,
							&light_marker.matrix.position);
						negate_vector3d(&direction, &light_marker.matrix.forward);
						perpendicular3d(&light_marker.matrix.forward, &light_marker.matrix.up);
						normalize3d(&light_marker.matrix.up);
						lights_queue_lens_flare(
							light->lens_flare.index,
							&light_marker.matrix.position,
							&light_marker.matrix.forward,
							&light_marker.matrix.up,
							global_real_rgb_white,
							1.f);
					}
				}

			next_light:
				;
			}

			view_matrix = *global_identity4x3;
			view_matrix.position.x = render.camera.position.x * 0.9990234375f;
			view_matrix.position.y = render.camera.position.y * 0.9990234375f;
			view_matrix.position.z = render.camera.position.z * 0.9990234375f;
			{
				/* port: no more nodes than node_matrices holds (a map's count) */
				long node_count = MIN(model->nodes.count, MAXIMUM_NODES_PER_ANIMATION);

				view_matrix.scale = 1.f / 1024.f;
				for (i = 0; i < node_count; i++)
				{
					matrix4x3_multiply(
						&view_matrix,
						&node_matrices[i],
						&node_matrices[i]);
				}
			}
#ifdef DC_PRESENT_HIDE_BUILT
			if (render_sky_half == 1)
			{
				render_sky_drawn_early = model->nodes.count > RENDER_SKY_HELD_NODES;
				if (!render_sky_drawn_early)
				{
					csmemcpy(render_sky_held_matrices, node_matrices,
						sizeof(node_matrices[0]) * model->nodes.count);
					csmemcpy(render_sky_held_scales, region_scales, sizeof(region_scales));
					return;
				}
			}
		render_sky_draw:
			;
#endif

#ifdef HALO_DC_SKY_LOOK
			/* port: (PROBE, build.py --sky-look, phase N65) each view's camera at a shot, for sky_options.py; with
			the key bit the sky is not drawn and the view is cleared to magenta, which marks the sky's pixels */
			{
				extern long halo_dc_sky_look_shot; /* dc_game_test.c */

				if (halo_dc_sky_look_shot >= 0)
				{
					printf("halo: sky look: camera shot %ld forward %.6f %.6f %.6f up %.6f %.6f %.6f vfov %.6f "
						"view %d %d %d %d animations %ld time %.3f\n", halo_dc_sky_look_shot,
						render.camera.forward.i, render.camera.forward.j, render.camera.forward.k,
						render.camera.up.i, render.camera.up.j, render.camera.up.k,
						render.camera.vertical_field_of_view,
						render.camera.viewport_bounds.x0, render.camera.viewport_bounds.y0,
						render.camera.viewport_bounds.x1, render.camera.viewport_bounds.y1,
						(long)sky->animations.count, (double)global_frame_parameters.game_time_sec);
				}
				if (HALO_DC_SKY_LOOK & 8)
				{
					dc_pvr_view_clear(0xFFFF00FFUL);
					return;
				}
#if HALO_DC_SKY_LOOK & 32
				/* (+32: the sky's moving layers left out, for sky_bake.py's bake under --sky-panorama-clouds) */
				dc_native_sky_parts = DC_NATIVE_SKY_PARTS_STILL;
#endif
#if HALO_DC_SKY_LOOK & 16
				/* (the game's own sky draw is a model's: drawn whatever rasterizer_models says, which the panorama's
				shots set off) */
				sky_look_draw_models = rasterizer_debug_options.draw_models;
				rasterizer_debug_options.draw_models = TRUE;
#endif
			}
#endif
#ifdef HALO_DC_SKY_SKIP
			/* port: (the indoor-sky cut, the project plan D96: 2026-11-02 the user's word, 2026-11-11 on for Damnation, tier 3:
			a per-map item) a skipped map's sky is not drawn at all: the view is cleared to the sky's mean colour
			(sky_mean.py, as the hidden sky's rays do) or the map's own clear colour in its place; --sky-skip-magenta clears it to magenta instead, to
			find any sky that is really seen. Its animations' phases and lens flares above go on as before */
			{
				unsigned long skip_color = 0;

				if (render_sky_skipped(&skip_color))
				{
					unsigned long color = skip_color != 0 ? skip_color : *(unsigned long *)((byte *)sky + 0x20);

#ifdef HALO_DC_SKY_SKIP_MAGENTA
					color = 0xFFFF00FFul;
#endif
					if (color != 0)
						dc_pvr_view_clear(color);
					return;
				}
			}
#endif
#ifdef DC_SKY_PANORAMA_BUILT
			/* port: (phase N65, build.py --sky-panorama) the sky drawn as the map's baked texture on a dome
			(dc_sky_dome.c) in place of its model and records, and without the hidden-sky test, which would cost more
			than the dome; the lights' lens flares above go on as before. A sky the map has no bake for is drawn as
			before */
			if (DC_SKY_PANORAMA())
			{
				float eye[3];

				eye[0] = render.camera.position.x;
				eye[1] = render.camera.position.y;
				eye[2] = render.camera.position.z;
#ifdef HALO_DC_PROBE_N135_AB
				/* port: PROBE (phase N135, dc_bench.c's window: DC_AB5 bit 7, HV4's, which this build does not read):
				the dome and the deck not drawn, as if drawn */
				if (DC_AB5(1u << 7))
				{
					sky_dome_drawn = 1;
					goto n135_sky_done;
				}
#endif
#ifdef HALO_DC_PROBE_N140
				/* PROBE (phase N140's kinds, dc_bench.h; never a play build): the dome and the deck not drawn, as if
				drawn, at 3-4 views */
				if (DC_N140(DC_N140_SKY_OUT) && main_get_window_count() >= DC_N140_MIN_VIEWS)
				{
					sky_dome_drawn = 1;
					goto n140_sky_done;
				}
#endif
				sky_dome_drawn = dc_sky_dome_draw(sky->model.index, eye);
#ifdef HALO_DC_SKY_CLOUD_DECK
				/* (phase CLB, --sky-cloud-deck: the Xbox's cloud deck over the dome, the clouds moving; a sky with
				no deck record draws nothing here) */
#ifdef HALO_DC_SKY_STRIP_DECK_AB
				if (sky_dome_drawn && DC_AB3(DC_AB3_SKY_STRIP_DECK))
#elif defined(HALO_DC_PROBE_N121_AB)
				/* port: (PROBE, phase N121: the deck left out in the windows that name it) */
				if (sky_dome_drawn && !DC_AB3(DC_AB3_N121_DECK_OFF))
#else
				if (sky_dome_drawn)
#endif
				{
#if defined(HALO_DC_SKY_LOOK) && (HALO_DC_SKY_LOOK & 16)
					dc_sky_clouds_draw(sky->model.index, eye, 0.f);
#else
					dc_sky_clouds_draw(sky->model.index, eye, global_frame_parameters.game_time_sec);
#endif
				}
#endif
#ifdef HALO_DC_PROBE_N135_AB
n135_sky_done:
#endif
#ifdef HALO_DC_PROBE_N140
n140_sky_done:
#endif
#ifdef HALO_DC_SKY_PANORAMA_CLOUDS
				/* (--sky-panorama-clouds: the sky's moving layers, the clouds, drawn from its records over the
				dome, which the converter baked without them) */
				if (sky_dome_drawn)
					dc_native_sky_parts = DC_NATIVE_SKY_PARTS_MOVING;
#else
				if (sky_dome_drawn)
					return;
#endif
			}
#endif
#ifdef DC_HIDDEN_SKY_BUILT
			/* port: N24's and N17's hidden sky: the model is not drawn where no sky face can show
			(dc_visibility.c); its animations' phases and its lights' lens flares above go on as before. With
			--sky-count the sky is drawn as today and the test counted */
#if defined(HALO_DC_SKY_LOOK) && (HALO_DC_SKY_LOOK & 16)
			/* port: (PROBE, --sky-look +16: the panorama's shots see the sky in every direction) */
			if (FALSE)
#elif defined(DC_SKY_PANORAMA_BUILT)
			if (DC_HIDDEN_SKY() && !sky_dome_drawn)
#else
			if (DC_HIDDEN_SKY())
#endif
			{
				if (!dc_visibility_sky_seen())
				{
#ifdef HALO_DC_EFFECTS_CENSUS
					dc_effects_census_add(DC_EFFECTS_CENSUS_SKY_HIDDEN, 1);
#endif
					/* (where the rays left it out the view is cleared to the sky's mean colour, which the converter
					put in the sky tag's padding (sky_mean.py), in place of the fog's: the rays' equivalent) */
					if (dc_visibility_sky_hidden_by_rays() && *(unsigned long *)((byte *)sky + 0x20) != 0)
						dc_pvr_view_clear(*(unsigned long *)((byte *)sky + 0x20));
					return;
				}
			}
#ifdef HALO_DC_SKY_COUNT
			else
			{
				dc_visibility_sky_seen();
			}
#endif
#endif
#ifdef HALO_DC_SKY_COUNT
			sky_count_start = dc_bench_now();
#endif
#ifdef DC_NATIVE_SKY_BUILT
			/* port: (phase N38, build.py --native-sky) the sky's parts drawn from
			their records (dc_xbox_native.c), the model's skinning set first as
			render_model and rasterizer_model_begin set it; the game's draw where
			the sky has no records yet (it makes them), or they are not the sky's.
			The check build draws both, the records' not sent, and compares */
			native_sky = DC_NATIVE_SKY_GAME;
			if (model->nodes.count > 0 && model->nodes.count <= MAXIMUM_NODES_PER_ANIMATION &&
				model->nodes.count <= MAXIMUM_NODES_PER_MODEL && model->nodes.count < RASTERIZER_MAXIMUM_NODES_PER_MODEL)
			{
				native_sky = dc_native_sky_begin(sky->model.index);
			}
			if (native_sky != DC_NATIVE_SKY_GAME)
			{
				real_matrix4x3 relative_node_matrices[MAXIMUM_NODES_PER_ANIMATION];
				struct render_skinning skinning;

				for (i = 0; i < model->nodes.count; i++)
				{
					matrix4x3_multiply(
						&node_matrices[i],
						&TAG_BLOCK_GET_ELEMENT(&model->nodes, i, struct model_node)->runtime_default_inverse_matrix,
						&relative_node_matrices[i]);
				}
				skinning.node_matrices = relative_node_matrices;
				skinning.node_matrix_count = (short)model->nodes.count;
				dc_native_sky_draw(&skinning);
			}
#ifdef DC_SKY_PANORAMA_BUILT
			/* (over the dome, a sky whose records cannot be made draws nothing more: the game's draw is all of it) */
			if (native_sky != DC_NATIVE_SKY_DRAWN && !(sky_dome_drawn && dc_native_sky_refused(sky->model.index)))
#else
			if (native_sky != DC_NATIVE_SKY_DRAWN)
#endif
			{
#endif
			rasterizer_models_begin(TRUE);
			csmemset(&render_model_lighting, 0, sizeof(render_model_lighting));
			render_model_lighting.ambient_color = *global_real_rgb_white;
			render_model(
				sky->model.index,
				0.f,
				node_matrices,
				0,
				0,
				region_scales,
				&render_model_lighting,
				&render.camera.position,
				0,
				0,
				0,
				0,
				TRUE);
			rasterizer_models_end();
#ifdef DC_NATIVE_SKY_BUILT
			}
			dc_native_sky_end();
			dc_native_sky_parts = DC_NATIVE_SKY_PARTS_ALL;
#endif
#if defined(HALO_DC_SKY_LOOK) && (HALO_DC_SKY_LOOK & 16)
			rasterizer_debug_options.draw_models = sky_look_draw_models;
#endif
#ifdef HALO_DC_SKY_COUNT
			dc_sky_count_view(dc_bench_now() - sky_count_start);
#endif
		}
	}

	return;
}

/* ---------- private code */

/* port: a map's sky past what render_sky has room for; said once */
static void render_sky_data_error(
	char const *problem)
{
	static boolean reported = FALSE;

	if (!reported)
	{
		error(_error_silent, "### ERROR a sky has more %s than render_sky holds; it is cut short", problem);
		reported = TRUE;
	}

	return;
}
