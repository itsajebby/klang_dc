/*
FLAGS.C

symbols in this file:
00121090 00b0:
	_flag_datum_get_vertex (0000)
00121140 00c0:
	_flag_datum_get_cell (0000)
00121200 0030:
	_flags_initialize (0000)
00121230 0010:
	_flags_initialize_for_new_map (0000)
00121240 0010:
	_flags_dispose_from_old_map (0000)
00121250 0020:
	_flags_dispose (0000)
00121270 0120:
	_flag_tesselate_region (0000)
00121390 0020:
	_flag_delete (0000)
001213B0 02a0:
	_flag_update_attachment (0000)
00121650 00d0:
	_flag_set_attachment_shape (0000)
00121720 00f0:
	_flag_set_trailing_shape (0000)
00121810 04a0:
	_flag_update (0000)
00121CB0 0840:
	_flag_render_proper (0000)
001224F0 0180:
	_flag_new (0000)
00122670 0080:
	_flag_render (0000)
001226F0 00a0:
	_flags_update (0000)
00288F18 001d:
	??_C@_0BN@NBECLHNE@y?$DO?$DN0?5?$CG?$CG?5y?$DMdefinition?9?$DOheight?$AA@ (0000)
00288F38 001c:
	??_C@_0BM@BBBAMOGB@x?$DO?$DN0?5?$CG?$CG?5x?$DMdefinition?9?$DOwidth?$AA@ (0000)
00288F54 0013:
	??_C@_0BD@JPECIJNC@flag?5?$CG?$CG?5definition?$AA@ (0000)
00288F68 0027:
	??_C@_0CH@MIJJCHGH@c?3?2halo?2SOURCE?2objects?2widgets?2f@ (0000)
00288F90 001f:
	??_C@_0BP@EGJJCFHH@y?$DO?$DN0?5?$CG?$CG?5y?$DMdefinition?9?$DOheight?91?$AA@ (0000)
00288FB0 001e:
	??_C@_0BO@PGPCHGEA@x?$DO?$DN0?5?$CG?$CG?5x?$DMdefinition?9?$DOwidth?91?$AA@ (0000)
00288FD0 001f:
	??_C@_0BP@CFMNJLHE@couldn?8t?5allocate?5flag?5globals?$AA@ (0000)
00288FF0 0005:
	??_C@_04DNPGJOMD@flag?$AA@ (0000)
00288FF8 0004:
	__real@3927c5ac (0000)
00288FFC 0004:
	__real@39d1b717 (0000)
00289000 0014:
	??_C@_0BE@KKEACJGN@i?$DMmaximum_triangles?$AA@ (0000)
*/

/* ---------- headers */

#include "objects/widgets/flags.h"

#include "cseries/cseries.h"
#include "cseries/errors.h"
#include "game/game.h"
#include "memory/data.h"
#include "objects/object_definitions.h"
#include "objects/objects.h"
#include "physics/point_physics.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_geometry.h"
#include "rasterizer/rasterizer_model_types.h"
#include "rasterizer/rasterizer_models.h"
#include "saved games/game_state.h"
#include "scenario/scenario.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "tag_files/tag_groups.h"

/* port: PROBE (--flag-probe MASK): 1 the cloth not drawn, 2 not updated, 4
drawn from every other column and row of its points (the flag's cost), 8 not
updated before its first draw (with 2: its pose its first draw's update
alone), 16 its first draw's pose a fixed wave beside its first attachment
point (the wind walks by the local random seed, which the clock sets: with 2
and 8 the same cloth in every run and build, phase FL's pictures) */
#ifndef HALO_DC_FLAG_PROBE
#define HALO_DC_FLAG_PROBE 0
#endif
#if HALO_DC_FLAG_PROBE & 16
#include <math.h>
#endif

/* port: (build.py --flag-quick: N62's option 2, the flag's cost) each cloth
vertex written as the game's compressor writes it, without its work: the
normal packed by single-precision floors (the products are floats, so the
same integers as the game's double floor), the binormal and tangent (always
0, packed: 0), the coordinates, no node or weight. --flag-quick-check
compares every vertex's bytes with the game's */
#if defined(HALO_DC_FLAG_QUICK_AB)
#include "dc_bench.h"
#define FLAG_QUICK (DC_AB4(DC_AB4_FLAG_QUICK) != 0)
#elif defined(HALO_DC_FLAG_QUICK)
#define FLAG_QUICK 1
#else
#define FLAG_QUICK 0
#endif
/* port: (build.py --flag-hoist: N62's option 3) the update's point physics
definition and wind scale found once an update, not at each point (the same
expressions: the same values) */
#if defined(HALO_DC_FLAG_HOIST_AB)
#include "dc_bench.h"
#define FLAG_HOIST (DC_AB4(DC_AB4_FLAG_HOIST) != 0)
#elif defined(HALO_DC_FLAG_HOIST)
#define FLAG_HOIST 1
#else
#define FLAG_HOIST 0
#endif

/* port: (build.py --flag-update-kernel, phase FL; an internal note section 2) the cloth's
points updated by one loop a flag (flag_update_points_kernel): the point physics and the wind's per-entry sums made
once a flag (point_physics.c, wind.c: the same expressions in the same order), the points indexed directly, the
wind's variance still looked up at each point's position. Exact (the game builds with -ffp-contract=off):
--flag-update-kernel-check updates a copy by the kernel and the flag by today's loop, and compares their points */
#if defined(HALO_DC_FLAG_UPDATE_KERNEL_AB)
#include "dc_bench.h"
#define FLAG_UPDATE_KERNEL (DC_AB4(DC_AB4_FLAG_UPDATE_KERNEL) != 0)
#elif defined(HALO_DC_FLAG_UPDATE_KERNEL) || defined(HALO_DC_FLAG_UPDATE_KERNEL_CHECK)
#define FLAG_UPDATE_KERNEL 1
#else
#define FLAG_UPDATE_KERNEL 0
#endif
#if defined(HALO_DC_FLAG_UPDATE_KERNEL) || defined(HALO_DC_FLAG_UPDATE_KERNEL_AB) || \
	defined(HALO_DC_FLAG_UPDATE_KERNEL_CHECK)
#define FLAG_UPDATE_KERNEL_BUILT 1
#include "scenario/wind.h"
#endif

/* port: (build.py --flag-draw-native, phase FL) the cloth drawn as a model part: a view's cloth (its step's points
and triangles, as below) made into a GEOM model block once a frame (dc_xbox_native.c, dc_native_cloth_make) and
submitted with the block's buffers, so each view draws it through the native transparent path's meshlets and fused
body; the next view of the frame at the same step takes the kept block (dc_native_cloth_kept). A shader that is not
transparent, or a cloth the block cannot hold, is drawn as before */
#if defined(HALO_DC_FLAG_DRAW_NATIVE_AB)
#include "dc_bench.h"
#define FLAG_DRAW_NATIVE (DC_AB4(DC_AB4_FLAG_DRAW_NATIVE) != 0)
#elif defined(HALO_DC_FLAG_DRAW_NATIVE)
#define FLAG_DRAW_NATIVE 1
#else
#define FLAG_DRAW_NATIVE 0
#endif
#if defined(HALO_DC_FLAG_DRAW_NATIVE) || defined(HALO_DC_FLAG_DRAW_NATIVE_AB)
#define FLAG_DRAW_NATIVE_BUILT 1
#include "dc_xbox_native.h"
#endif

/* port: (build.py --flag-native: N62's option 1, with --flag-quick) the
cloth's vertices and triangles made once a frame, kept, and copied for each
view that draws it (the cloth moves once a frame, in flags_update); its draw
sent as strips (dc_xbox_native.c, transparent_dynamic_draw).
--flag-native-check makes them again for every view and compares */
#if defined(HALO_DC_FLAG_NATIVE_AB)
#include "dc_bench.h"
#define FLAG_NATIVE (DC_AB4(DC_AB4_FLAG_NATIVE) != 0)
#elif defined(HALO_DC_FLAG_NATIVE)
#define FLAG_NATIVE 1
#else
#define FLAG_NATIVE 0
#endif

#if defined(HALO_DC_FLAG_QUICK) || defined(HALO_DC_FLAG_QUICK_AB)
#include <math.h>

static unsigned long flag_pack_normal(
	real_vector3d const *v)
{
	long i = (long)floorf(PIN(v->i, -1.0f, 1.0f) * 1023.5f) & 0x7ff;
	long j = (long)floorf(PIN(v->j, -1.0f, 1.0f) * 1023.5f) & 0x7ff;
	long k = (long)floorf(PIN(v->k, -1.0f, 1.0f) * 511.5f) & 0x3ff;

	return (unsigned long)(((k << 11) | j) << 11 | i);
}

static short flag_pack_coordinate(
	real z)
{
	return (short)(long)floorf(PIN(z, -1.0f, 1.0f) * 32767.5f);
}

#ifdef HALO_DC_FLAG_QUICK_CHECK
static unsigned long flag_quick_checked, flag_quick_wrong;
#endif
#endif

/* ---------- constants */

enum
{
	MAXIMUM_FLAG_WIDTH = 40,
	MAXIMUM_FLAG_VERTICES = 225,
	MAXIMUM_FLAG_CELLS = 196,
	MAXIMUM_FLAG_HEIGHT = 40,
	MAXIMUM_FLAG_ATTACHMENT_POINTS = 5,
	NUMBER_OF_FLAG_NEIGHBORS = 3,
};

#if defined(HALO_DC_FLAG_NATIVE) || defined(HALO_DC_FLAG_NATIVE_AB)
#define FLAG_KEPT_SLOTS 2
unsigned long dc_pvr_frames(void); /* dc_pvr.c */

static struct flag_kept
{
	struct flag_datum_prefix const *flag;
	unsigned long frame;
	short vertex_count, triangle_count, step;
	struct model_vertex_compressed vertices[MAXIMUM_FLAG_VERTICES];
	short triangles[3 * 2 * MAXIMUM_FLAG_CELLS];
} flag_kept[FLAG_KEPT_SLOTS];
#ifdef HALO_DC_FLAG_NATIVE_CHECK
static unsigned long flag_kept_checked, flag_kept_wrong;
#endif

/* the flag's slot (taken from a flag not drawn this frame or the last), or NULL */
static struct flag_kept *flag_kept_slot(
	struct flag_datum_prefix const *flag,
	unsigned long frame)
{
	int slot, free_slot = -1;

	for (slot = 0; slot < FLAG_KEPT_SLOTS; slot++)
	{
		if (flag_kept[slot].flag == flag)
			return &flag_kept[slot];
		if (free_slot < 0 && (!flag_kept[slot].flag || flag_kept[slot].frame + 1 < frame))
			free_slot = slot;
	}
	if (free_slot < 0)
		return NULL;
	flag_kept[free_slot].flag = flag;
	flag_kept[free_slot].frame = (unsigned long)-1;
	return &flag_kept[free_slot];
}
#endif


enum trailing_edge_shape
{
	_trailing_edge_shape_flat,
	_trailing_edge_shape_concave_triangular,
	_trailing_edge_shape_convex_triangular,
	_trailing_edge_shape_trapezoid_short_top,
	_trailing_edge_shape_trapezoid_short_bottom
};

enum attached_edge_shape
{
	_attached_edge_shape_flat,
	_attached_edge_shape_triangular_notch
};

enum tesselate
{
	_tesselate_both,
	_tesselate_none,
	_tesselate_top_left,
	_tesselate_bottom_left,
	_tesselate_top_right,
	_tesselate_bottom_right
};

/* ---------- macros */

#define FLAG_TAG 'flag'

#define flag_get(index) \
	((struct flag_datum_prefix *)datum_get(flag_data, (index)))
#define flag_definition_get(index) \
	((struct flag_definition *)tag_get(FLAG_TAG, (index)))

/* ---------- structures */

struct flag_datum_prefix
{
	struct datum_header header;
	boolean noop;
	boolean initialized;
	boolean update_state;
	byte pad5;
	short updates_since_last_render;
	long object_index;
	long definition_index;
	real_point3d first_attachment;
	struct flag_vertex_datum
	{
		real_point3d position;
		real_vector3d velocity;
	} vertices[MAXIMUM_FLAG_VERTICES];
	struct flag_cell_datum
	{
		short tesselation;
	} cells[MAXIMUM_FLAG_CELLS];
};

/* port: N62's two cuts of the flag's cloth (an internal note; the
user's yes, 2026-11-03: "Yes I think those cuts are fine", and full
resolution kept up close at 1 view, "Yeah that works"; the project plan section 3):
- (build.py --flag-coarse, option 4) the cloth drawn from every other
  column and row of its points (the probe's mask 4) in a view farther than
  HALO_DC_FLAG_COARSE_DISTANCE from it, and in every view at 3 or 4 views;
- (build.py --flag-half-rate, option 5) a flag farther than
  HALO_DC_FLAG_HALF_RATE_DISTANCE from every view that drew it last frame
  updated every other frame, by twice the time.
Their A/B window is one (DC_AB4_FLAG_CUTS) */
#if defined(HALO_DC_FLAG_CUTS_AB)
#include "dc_bench.h"
#define FLAG_COARSE (DC_AB4(DC_AB4_FLAG_CUTS) != 0)
#define FLAG_HALF_RATE (DC_AB4(DC_AB4_FLAG_CUTS) != 0)
#else
#ifdef HALO_DC_FLAG_COARSE
#define FLAG_COARSE 1
#else
#define FLAG_COARSE 0
#endif
#ifdef HALO_DC_FLAG_HALF_RATE
#define FLAG_HALF_RATE 1
#else
#define FLAG_HALF_RATE 0
#endif
#endif
#ifndef HALO_DC_FLAG_COARSE_DISTANCE
#define HALO_DC_FLAG_COARSE_DISTANCE 8.0f
#endif
/* port: (build.py --flag-coarse-2v, the project plan D251; the user, 2026-12-02:
"Match 4 views first") the coarse cloth in every view at 2 views too */
#if defined(HALO_DC_FLAG_COARSE_2V)
#define FLAG_COARSE_MIN_PLAYERS 2
#else
#define FLAG_COARSE_MIN_PLAYERS 3
#endif
#ifndef HALO_DC_FLAG_HALF_RATE_DISTANCE
#define HALO_DC_FLAG_HALF_RATE_DISTANCE 15.0f
#endif
#if defined(HALO_DC_FLAG_COARSE) || defined(HALO_DC_FLAG_HALF_RATE) || defined(HALO_DC_FLAG_CUTS_AB)
#include "game/players.h"
#ifdef HALO_DC_PROBE_N154
#include "dc_bench.h" /* port: PROBE (phase N154's FC2 and FH2): DC_N154 */
#endif
#define FLAG_SEEN_SLOTS 4
unsigned long dc_pvr_frames(void); /* dc_pvr.c */

/* each flag's nearest view of a frame: its distance squared */
static struct
{
	struct flag_datum_prefix const *flag;
	unsigned long frame;
	real nearest_squared, last_nearest_squared;
} flag_seen[FLAG_SEEN_SLOTS];

static int flag_seen_slot(
	struct flag_datum_prefix const *flag)
{
	unsigned long frame = dc_pvr_frames();
	int slot, free_slot = -1;

	for (slot = 0; slot < FLAG_SEEN_SLOTS; slot++)
	{
		if (flag_seen[slot].flag == flag)
			return slot;
		if (free_slot < 0 && (!flag_seen[slot].flag || flag_seen[slot].frame + 8 < frame))
			free_slot = slot;
	}
	if (free_slot >= 0)
	{
		flag_seen[free_slot].flag = flag;
		flag_seen[free_slot].frame = 0;
		flag_seen[free_slot].nearest_squared = flag_seen[free_slot].last_nearest_squared = 0.0f;
	}
	return free_slot;
}

/* (flag_render, a view) its distance from this view, kept as the frame's
nearest; whether the view draws the coarse cloth */
static boolean flag_view_coarse(
	struct flag_datum_prefix const *flag)
{
	real_point3d const *at = &object_get(flag->object_index)->object.position;
	real dx = at->x - global_window_parameters.camera.position.x;
	real dy = at->y - global_window_parameters.camera.position.y;
	real dz = at->z - global_window_parameters.camera.position.z;
	real squared = dx * dx + dy * dy + dz * dz;
	unsigned long frame = dc_pvr_frames();
	int slot = flag_seen_slot(flag);

	if (slot >= 0)
	{
		if (flag_seen[slot].frame != frame)
		{
			flag_seen[slot].last_nearest_squared = flag_seen[slot].frame + 1 == frame ?
				flag_seen[slot].nearest_squared : 0.0f;
			flag_seen[slot].frame = frame;
			flag_seen[slot].nearest_squared = squared;
		}
		else if (squared < flag_seen[slot].nearest_squared)
		{
			flag_seen[slot].nearest_squared = squared;
		}
	}
	return FLAG_COARSE && (local_player_count() >= FLAG_COARSE_MIN_PLAYERS ||
#ifdef HALO_DC_PROBE_N154
		DC_N154(DC_N154_FLAG_COARSE) || /* (PROBE N154's FC2: at 2 views too) */
#endif
		squared > HALO_DC_FLAG_COARSE_DISTANCE * HALO_DC_FLAG_COARSE_DISTANCE);
}

/* (flags_update) whether a far flag's update is put off this frame: every
other frame while every view that drew it last frame was farther than the
distance; else its time, doubled on the frame after one put off */
static boolean flag_update_put_off(
	struct flag_datum_prefix const *flag,
	real *delta)
{
	unsigned long frame = dc_pvr_frames();
	int slot;

	if (!FLAG_HALF_RATE)
		return FALSE;
	for (slot = 0; slot < FLAG_SEEN_SLOTS && flag_seen[slot].flag != flag; slot++)
		;
	if (slot == FLAG_SEEN_SLOTS || flag_seen[slot].frame + 1 < frame ||
#ifdef HALO_DC_PROBE_N154
		/* (PROBE N154's FH2: at 2 views whatever the distance) */
		(!DC_N154(DC_N154_FLAG_HALF_RATE) &&
#endif
		flag_seen[slot].nearest_squared <= HALO_DC_FLAG_HALF_RATE_DISTANCE * HALO_DC_FLAG_HALF_RATE_DISTANCE)
#ifdef HALO_DC_PROBE_N154
		)
#endif
	{
		return FALSE;
	}
	if ((frame + (unsigned long)slot) & 1)
		return TRUE;
	*delta *= 2.0f;
	return FALSE;
}
#endif

struct flag_attachment_point
{
	short height_to_next_attachment;
	short pad2;
	long unused[4];
	char marker_name[32];
};

struct flag_definition
{
	unsigned long flags;
	short trailing_edge_shape;
	short trailing_edge_offset;
	short attached_edge_shape;
	short padA;
	short width;
	short height;
	real cell_width_scale;
	real cell_height_scale;
	struct tag_reference shader_red;
	struct tag_reference physics;
	real wind_noise;
	long unused3C[2];
	struct tag_reference shader_blue;
	struct tag_block attachment_points;
};

/* ---------- prototypes */

void flag_update(
	struct flag_datum_prefix *flag,
	struct flag_definition *flag_definition,
	real time);
void flag_render_proper(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	struct render_lighting const *lighting,
	struct render_animation const *animation);
struct flag_vertex_datum *flag_datum_get_vertex(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	short x,
	short y);
struct flag_cell_datum *flag_datum_get_cell(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	short x,
	short y);
void flag_tesselate_region(
	struct flag_definition *definition,
	struct flag_datum_prefix *flag,
	short x,
	short y,
	short size,
	short tesselation);
void flag_set_attachment_shape(
	struct flag_definition *definition,
	struct flag_datum_prefix *flag);
void flag_set_trailing_shape(
	struct flag_definition *definition,
	struct flag_datum_prefix *flag);

/* ---------- globals */

struct data_array *flag_data;

/* ---------- public code */

void flags_initialize(
	void)
{
	flag_data = game_state_data_new("flag", 2, 0x16BC);
	if (!flag_data)
		error(_error_immediate, "couldn't allocate flag globals");

	return;
}

void flags_initialize_for_new_map(
	void)
{
	data_make_valid(flag_data);

	return;
}

void flags_dispose_from_old_map(
	void)
{
	data_make_invalid(flag_data);

	return;
}

void flags_dispose(
	void)
{
	if (flag_data)
		flag_data = NULL;

	return;
}

void flag_delete(
	long flag_index)
{
	datum_delete(flag_data, flag_index);

	return;
}

void flags_update(
	real delta)
{
	long flag_index;

	for (flag_index = data_next_index(flag_data, NONE);
		flag_index != NONE;
		flag_index = data_next_index(flag_data, flag_index))
	{
		struct flag_datum_prefix *flag = flag_get(flag_index);
		struct flag_definition *definition =
			flag_definition_get(flag->definition_index);

		flag->updates_since_last_render++;
		if (flag->object_index != NONE &&
			flag->updates_since_last_render < 5 &&
			delta != 0.0f)
		{
			real flag_delta = delta;

#if defined(HALO_DC_FLAG_COARSE) || defined(HALO_DC_FLAG_HALF_RATE) || defined(HALO_DC_FLAG_CUTS_AB)
			/* port: (--flag-half-rate) a far flag every other frame */
			if (flag->initialized && flag_update_put_off(flag, &flag_delta))
				continue;
#endif
			if ((!(HALO_DC_FLAG_PROBE & 2) || !flag->initialized) && /* port: (the probe) */
				!((HALO_DC_FLAG_PROBE & 8) && !flag->initialized))
			{
				flag_update(flag, definition, flag_delta);
			}
		}
	}

	return;
}

void flag_render(
	long object_index,
	long flag_index,
	struct render_lighting const *lighting,
	struct render_animation const *animation)
{
	struct flag_datum_prefix *flag;
	struct flag_definition *definition;

	object_get(object_index);
	flag = flag_get(flag_index);
	definition = flag_definition_get(flag->definition_index);
	flag->object_index = object_index;

	if ((flag->updates_since_last_render > 5 && !(HALO_DC_FLAG_PROBE & 2)) || !flag->initialized)
	{
		flag_update(flag, definition, 5.0f);
#if HALO_DC_FLAG_PROBE & 16
		/* port: (the probe) a fixed wave: columns away from the pole along a
		fixed bearing, rows down, rippled across */
		if (!flag->initialized && !flag->noop)
		{
			short x, y;

			for (x = 0; x < definition->width; x++)
			{
				for (y = 0; y < definition->height; y++)
				{
					struct flag_vertex_datum *vertex = flag_datum_get_vertex(flag, definition, x, y);
					real along = x * definition->cell_width_scale;
					real ripple = 0.12f * (real)sin(0.9 * x + 0.4 * y);

					vertex->position.x = flag->first_attachment.x + along * 0.8f - ripple * 0.6f;
					vertex->position.y = flag->first_attachment.y + along * 0.6f + ripple * 0.8f;
					vertex->position.z = flag->first_attachment.z - y * definition->cell_height_scale - 0.02f * x;
					vertex->velocity.i = vertex->velocity.j = vertex->velocity.k = 0.0f;
				}
			}
		}
#endif
		flag->initialized = TRUE;
	}

	flag->updates_since_last_render = 0;
	if (!flag->noop && !(HALO_DC_FLAG_PROBE & 1)) /* port: (the probe) */
		flag_render_proper(flag, definition, lighting, animation);

	return;
}

long flag_new(
	long definition_index)
{
	long flag_index;

	global_scenario_get();

	flag_index = NONE;
	if (definition_index != NONE)
	{
		struct flag_definition *definition = flag_definition_get(definition_index);

		flag_index = datum_new(flag_data);
		if (flag_index != NONE)
		{
			struct flag_datum_prefix *flag = flag_get(flag_index);
			/* port: and a height the update's rows hold, with the one past
			the last that the attachments' spans reach, and a size that isn't
			negative (a map's; a negative width let any height through the
			product; retail's flag is 16 by 13) */
			boolean bad_size = definition->width < 0 ||
				definition->height < 0 ||
				definition->height >= MAXIMUM_FLAG_HEIGHT;

			if (bad_size)
			{
				static boolean size_reported = FALSE;

				if (!size_reported)
				{
					size_reported = TRUE;
					error(
						_error_silent,
						"### ERROR a flag is %d by %d; it isn't simulated",
						definition->width,
						definition->height);
				}
			}

			if (definition->height * definition->width >= MAXIMUM_FLAG_VERTICES ||
				definition->width >= MAXIMUM_FLAG_WIDTH ||
				bad_size ||
				definition->shader_blue.index == NONE)
			{
				flag->noop = TRUE;
				/* port: still the flag's own definition and no object yet,
				which flags_update and flag_render read for it too (they read
				whatever the slot held) */
				flag->initialized = FALSE;
				flag->object_index = NONE;
				flag->definition_index = definition_index;
			}
			else
			{
				short x;
				short y;

				flag->noop = FALSE;
				flag->initialized = FALSE;
				flag->object_index = NONE;
				flag->definition_index = definition_index;
				flag->first_attachment.x = flag->first_attachment.y = flag->first_attachment.z = 0.0f;

				for (x = 0; x < definition->width; x++)
				{
					for (y = 0; y < definition->height; y++)
					{
						struct flag_vertex_datum *vertex = flag_datum_get_vertex(flag, definition, x, y);

						vertex->position = *global_origin3d;
						vertex->velocity = *global_zero_vector3d;
						if (x < definition->width - 1 && y < definition->height - 1)
							flag_datum_get_cell(flag, definition, x, y)->tesselation = _tesselate_both;
					}
				}

				flag_set_attachment_shape(definition, flag);
				flag_set_trailing_shape(definition, flag);
			}
		}
	}

	return flag_index;
}

void flag_update_attachment(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	struct location *location,
	real_point3d *attachment_points,
	real_point3d *attachment_force_points,
	short *attachment_y,
	short *y_attachments)
{
	struct object_marker marker;
	real_vector3d delta;
	short i;
	short y;
	/* port: no more attachment points than the caller's arrays hold (a map's
	count; retail's flag has 2) */
	short attachment_point_count = (short)PIN(definition->attachment_points.count, 0, MAXIMUM_FLAG_ATTACHMENT_POINTS);

	for (i = 0; i < attachment_point_count; i++)
	{
		struct flag_attachment_point *point = TAG_BLOCK_GET_ELEMENT(
			&definition->attachment_points,
			i,
			struct flag_attachment_point);

		object_get_marker_by_name(flag->object_index, point->marker_name, &marker, 1);
		attachment_points[i] = marker.matrix.position;
	}

	scenario_location_from_point(location, attachment_points);

	if (flag->noop)
		return;

	for (y = 0; y < definition->height; y++)
		y_attachments[y] = NONE;

	y = 0;
	for (i = 0; i < attachment_point_count; i++)
	{
		struct flag_attachment_point *point;
		short span;
		short y_end;
		short row_start;

		if (y >= definition->height)
			break;

		point = TAG_BLOCK_GET_ELEMENT(
			&definition->attachment_points,
			i,
			struct flag_attachment_point);
		span = PIN(point->height_to_next_attachment, 0, definition->height - y) & ~1;
		y_end = y + span;

		attachment_y[i] = y;
		y_attachments[y] = i;
		row_start = y;

		for (; y <= y_end; y++)
		{
			real t = ((real)y - row_start) / ((real)y_end - row_start);
			real_point3d *from = &attachment_points[i];
			/* port: the last point the array holds goes to itself (a map's
			span past it read past the array) */
			real_point3d *to = i + 1 < MAXIMUM_FLAG_ATTACHMENT_POINTS ? &attachment_points[i + 1] : from;
			real_point3d *force_point = &attachment_force_points[y];

			force_point->x = from->x * (1.0f - t) + to->x * t;
			force_point->y = from->y * (1.0f - t) + to->y * t;
			force_point->z = from->z * (1.0f - t) + to->z * t;
		}

		y--;
	}

	delta.i = attachment_points->x - flag->first_attachment.x;
	delta.j = attachment_points->y - flag->first_attachment.y;
	delta.k = attachment_points->z - flag->first_attachment.z;

	/* port: the Xbox's code (D11: the Xbox's whole-unit movement threshold; an internal note) */
	/*
	 * BUG (original): integer truncation makes this an effective two-unit
	 * threshold, as in antenna_update_attachment. A non-matching correctness
	 * fix would compare fabs(delta.i), fabs(delta.j), and fabs(delta.k)
	 * directly against 1.0f.
	 */
	if ((real)abs((long)delta.i) > 1.0f ||
		(real)abs((long)delta.j) > 1.0f ||
		(real)abs((long)delta.k) > 1.0f)
	{
		short x;

		for (x = 0; x < definition->width; x++)
		{
			for (y = 0; y < definition->height; y++)
			{
				struct flag_vertex_datum *vertex = flag_datum_get_vertex(flag, definition, x, y);

				vertex->position.x += delta.i;
				vertex->position.y += delta.j;
				vertex->position.z += delta.k;
			}
		}
	}

	flag->first_attachment = *attachment_points;

	return;
}

#ifdef FLAG_UPDATE_KERNEL_BUILT
/* (the kernel: flag_update's loop over the points, as it is below, with
what is the same at every point made once; FALSE (nothing done) where a
point's physics would test a collision, which today's loop then runs) */
static boolean flag_update_points_kernel(
	struct flag_datum_prefix *flag,
	struct flag_definition const *flag_definition,
	real time,
	boolean under_water,
	short weather_palette_index,
	real_point3d const *attachment_points,
	real_point3d const *attachment_force_points,
	short const *y_attachments,
	real const *parent_distances,
	short new_update_state,
	void const *seed_identity)
{
	point2d const parent_deltas[NUMBER_OF_FLAG_NEIGHBORS] = {{-1, 0}, {0, 1}, {0, -1}};
	struct point_physics_definition *physics = point_physics_definition_get(flag_definition->physics.index);
	struct point_physics_ignore_position_constants constants;
	struct wind_current_prepared wind;
	short const width = flag_definition->width;
	short const height = flag_definition->height;
	struct flag_vertex_datum *const points = flag->vertices;
	unsigned long const flag_seed = (unsigned long)game_time_get() * 0x9E3779B1UL ^
		(unsigned long)(size_t)seed_identity;
	real wind_scale;
	short column;

	if (!point_physics_ignore_position_prepare(physics, under_water, 0.02f, time, &constants))
		return FALSE;
	wind_scale = !under_water ? physics->air_friction * flag_definition->wind_noise * 0.0004f :
		physics->water_friction * flag_definition->wind_noise * 0.00016f;
	scenario_current_from_weather_palette_prepare(constants.wind_flags, weather_palette_index, &wind);

	for (column = 0; column < width; column++)
	{
		short delta = new_update_state ? 1 : -1;
		short y;

		for (y = new_update_state ? 0 : height - 1;
			new_update_state ? y < height : y > 0;
			y += delta)
		{
			short attachment_index_for_row = y_attachments[y];
			struct flag_vertex_datum *vertex = &points[column * height + y];
			short estimated_position_count = 0;
			real_point3d new_position;
			real_vector3d turbulence;
			real_vector3d velocity;
			real_vector3d current;
			short i;

			/* (the push, as flag_update makes it) */
			{
				unsigned long seed = flag_seed ^ ((unsigned long)column << 16 | (unsigned short)y);

				seed ^= seed >> 16;
				seed *= 0x7FEB352DUL;
				seed ^= seed >> 15;
				seed *= 0x846CA68BUL;
				seed ^= seed >> 16;
				seed_random_direction3d(&seed, &turbulence);
			}
			scale_vector3d(&turbulence, wind_scale, &turbulence);

			/* (point_physics_update's: the current at the point, then its
			velocity and position; no collision) */
			new_position = vertex->position;
			velocity = vertex->velocity;
			if (wind.varies)
			{
				real_vector3d variance;
				long axis;

				variance.i = variance.j = variance.k = 0.0f;
				for (axis = 0; axis < 3; axis++)
				{
					union
					{
						real value;
						long bits;
					} sample_key;
					long sample_index;

					sample_key.value = (wind.key[axis] + new_position.n[axis]) * 8.f;
					sample_key.bits &= 0x7FFFFFFF;
					sample_key.value += 8388608.f;
					sample_index = (byte)sample_key.bits & 0x3F;
					variance.i += wind.variance[axis][sample_index].i;
					variance.j += wind.variance[axis][sample_index].j;
					variance.k += wind.variance[axis][sample_index].k;
				}
				variance.i *= wind.magnitude;
				variance.j *= wind.magnitude;
				variance.k *= wind.magnitude;
				current.i = wind.base.i + variance.i;
				current.j = wind.base.j + variance.j;
				current.k = wind.base.k + variance.k;
				if (wind.damped)
				{
					current.i *= wind.damp;
					current.j *= wind.damp;
					current.k *= wind.damp;
				}
			}
			else
			{
				current = wind.base;
			}
			if (constants.force_applied)
			{
				velocity.i += constants.dt_over_mass * turbulence.i;
				velocity.j += constants.dt_over_mass * turbulence.j;
				velocity.k += constants.dt_over_mass * turbulence.k;
			}
			velocity.k = constants.gravity_term + velocity.k;
			velocity.i += (current.i - velocity.i) * constants.t;
			velocity.j += (current.j - velocity.j) * constants.t;
			velocity.k += (current.k - velocity.k) * constants.t;
			new_position.x += velocity.i * constants.dt;
			new_position.y += velocity.j * constants.dt;
			new_position.z += velocity.k * constants.dt;

			if (column == 0 && attachment_index_for_row != NONE)
			{
				new_position = attachment_points[attachment_index_for_row];
			}
			else
			{
				real_point3d estimated_positions[NUMBER_OF_FLAG_NEIGHBORS];
				real one_over_n;

				for (i = 0; i < NUMBER_OF_FLAG_NEIGHBORS; i++)
				{
					short neighbor_column = column + parent_deltas[i].x;
					short neighbor_row = y + parent_deltas[i].y;

					if (neighbor_column >= 0 && neighbor_column < width &&
						neighbor_row >= 0 && neighbor_row < height)
					{
						struct flag_vertex_datum const *neighbor = &points[neighbor_column * height + neighbor_row];
						real_vector3d parent;

						parent.i = new_position.x - neighbor->position.x;
						parent.j = new_position.y - neighbor->position.y;
						parent.k = new_position.z - neighbor->position.z;
						normalize3d(&parent);
						estimated_positions[estimated_position_count].x = neighbor->position.x + parent.i * parent_distances[i];
						estimated_positions[estimated_position_count].y = neighbor->position.y + parent.j * parent_distances[i];
						estimated_positions[estimated_position_count].z = neighbor->position.z + parent.k * parent_distances[i];
						estimated_position_count++;
					}
				}

				one_over_n = 0.0f;
				new_position.x = new_position.y = new_position.z = 0.0f;
				for (i = 0; i < estimated_position_count; i++)
				{
					real weight = (column != 0 && i == 0) ? 4.0f : 1.0f;

					new_position.x += weight * estimated_positions[i].x;
					new_position.y += weight * estimated_positions[i].y;
					new_position.z += weight * estimated_positions[i].z;
					one_over_n += weight;
				}

				if (column == 0)
				{
					real weight = 4.0f;

					new_position.x += weight * attachment_force_points[y].x;
					new_position.y += weight * attachment_force_points[y].y;
					new_position.z += weight * attachment_force_points[y].z;
					one_over_n += weight;
				}

				one_over_n = 1.0f / one_over_n;
				new_position.x *= one_over_n;
				new_position.y *= one_over_n;
				new_position.z *= one_over_n;
			}

			vertex->velocity.i = (new_position.x - vertex->position.x) / time;
			vertex->velocity.j = (new_position.y - vertex->position.y) / time;
			vertex->velocity.k = (new_position.z - vertex->position.z) / time;
			vertex->position = new_position;
		}
	}

	return TRUE;
}
#endif

static void flag_update_body(
	struct flag_datum_prefix *flag,
	struct flag_definition *flag_definition,
	real time,
	boolean kernel,
	void const *seed_identity);

#ifdef HALO_DC_FLAG_UPDATE_KERNEL_CHECK
static struct flag_datum_prefix flag_update_check_copy;
static unsigned long flag_update_checked, flag_update_points_checked, flag_update_wrong, flag_update_taken;
#endif

void flag_update(
	struct flag_datum_prefix *flag,
	struct flag_definition *flag_definition,
	real time)
{
#ifdef HALO_DC_FLAG_UPDATE_KERNEL_CHECK
	/* port: (--flag-update-kernel-check) a copy by the kernel, the flag by
	today's loop, the points compared */
	{
		short n = (short)(flag_definition->width * flag_definition->height);
		short k, differ = 0;

		csmemcpy(&flag_update_check_copy, flag, sizeof(*flag));
		flag_update_body(&flag_update_check_copy, flag_definition, time, TRUE, flag);
		flag_update_body(flag, flag_definition, time, FALSE, flag);
		if (flag->noop || n > MAXIMUM_FLAG_VERTICES || n < 0)
			n = 0;
		for (k = 0; k < n; k++)
		{
			if (memcmp(&flag->vertices[k], &flag_update_check_copy.vertices[k], sizeof(flag->vertices[k])) != 0)
				differ++;
		}
		if (memcmp(&flag->first_attachment, &flag_update_check_copy.first_attachment, sizeof(flag->first_attachment)))
			differ++;
		flag_update_checked++;
		flag_update_points_checked += (unsigned long)n;
		if (differ && flag_update_wrong++ < 8)
		{
			printf("halo: flag update kernel check: %d of %d points differ from today's loop (update %lu)\n",
				differ, n, flag_update_checked);
		}
		if (flag_update_checked % 600 == 0)
		{
			printf("halo: flag update kernel check: %lu updates (%lu points) compared, %lu different; the kernel took "
				"%lu\n", flag_update_checked, flag_update_points_checked, flag_update_wrong, flag_update_taken);
		}
		return;
	}
#else
	flag_update_body(flag, flag_definition, time, FLAG_UPDATE_KERNEL, flag);
#endif
}

static void flag_update_body(
	struct flag_datum_prefix *flag,
	struct flag_definition *flag_definition,
	real time,
	boolean kernel,
	void const *seed_identity)
{
	short weather_palette_index;
	real_point3d attachment_points[MAXIMUM_FLAG_ATTACHMENT_POINTS];
	short attachment_y[MAXIMUM_FLAG_ATTACHMENT_POINTS];
	struct location attachment_location;
	real_point3d attachment_force_points[MAXIMUM_FLAG_HEIGHT];
	short y_attachments[MAXIMUM_FLAG_HEIGHT];
	boolean under_water;
	short new_update_state = !flag->update_state;

	object_get(flag->object_index);
	flag_update_attachment(
		flag,
		flag_definition,
		&attachment_location,
		attachment_points,
		attachment_force_points,
		attachment_y,
		y_attachments);
	/* port: the last point flag_update_attachment set (a map's count) */
	under_water = scenario_location_underwater(
		&attachment_location,
		&attachment_points[PIN(flag_definition->attachment_points.count, 1, MAXIMUM_FLAG_ATTACHMENT_POINTS) - 1],
		&weather_palette_index);

	if (!flag->noop)
	{
		real parent_distances[NUMBER_OF_FLAG_NEIGHBORS];
		point2d const parent_deltas[NUMBER_OF_FLAG_NEIGHBORS] = {{-1, 0}, {0, 1}, {0, -1}};
		short column;
		short i;

		for (i = 0; i < NUMBER_OF_FLAG_NEIGHBORS; i++)
		{
			real_vector2d parent_vector;

			parent_vector.i = parent_deltas[i].x * flag_definition->cell_width_scale;
			parent_vector.j = parent_deltas[i].y * flag_definition->cell_height_scale;
			parent_distances[i] = magnitude2d(&parent_vector);
		}

		/* port: (--flag-update-kernel) the points by the kernel */
#ifdef FLAG_UPDATE_KERNEL_BUILT
		if (kernel && flag_update_points_kernel(flag, flag_definition, time, under_water, weather_palette_index,
			attachment_points, attachment_force_points, y_attachments, parent_distances, new_update_state, seed_identity))
		{
#ifdef HALO_DC_FLAG_UPDATE_KERNEL_CHECK
			flag_update_taken++;
#endif
			return;
		}
#endif

		/* port: (--flag-hoist) the point physics and the wind scale, once */
		struct point_physics_definition *physics = NULL;
		real hoisted_wind_scale = 0.0f;

		if (FLAG_HOIST)
		{
			physics = point_physics_definition_get(flag_definition->physics.index);
			hoisted_wind_scale = !under_water ? physics->air_friction * flag_definition->wind_noise * 0.0004f :
				physics->water_friction * flag_definition->wind_noise * 0.00016f;
		}

		for (column = 0; column < flag_definition->width; column++)
		{
			short delta = new_update_state ? 1 : -1;
			short y;

			for (y = new_update_state ? 0 : flag_definition->height - 1;
				new_update_state ? y < flag_definition->height : y > 0;
				y += delta)
			{
				short attachment_index_for_row = y_attachments[y];
				struct flag_vertex_datum *vertex = flag_datum_get_vertex(flag, flag_definition, column, y);
				short estimated_position_count = 0;
				unsigned long physics_flags = FLAG(_point_physics_ignore_position_bit);
				real_point3d new_position;
				struct location new_location;
				real_vector3d turbulence;
				real wind_scale;

				if (FLAG_HOIST)
				{
					wind_scale = hoisted_wind_scale;
					if (under_water)
						SET_FLAG(physics_flags, _point_physics_ignore_position_under_water_bit, TRUE);
#ifdef HALO_DC_FLAG_HOIST_CHECK
					{
						static unsigned long checked, wrong;
						struct point_physics_definition *fresh = point_physics_definition_get(flag_definition->physics.index);
						real fresh_scale = !under_water ? fresh->air_friction * flag_definition->wind_noise * 0.0004f :
							fresh->water_friction * flag_definition->wind_noise * 0.00016f;

						if ((fresh != physics || fresh_scale != wind_scale) && wrong++ < 8)
							printf("halo: flag hoist check: point (%d, %d) differs\n", column, y);
						if (++checked % 100000 == 0)
							printf("halo: flag hoist check: %lu points compared, %lu different\n", checked, wrong);
					}
#endif
				}
				else if (!under_water)
				{
					wind_scale = point_physics_definition_get(flag_definition->physics.index)->air_friction *
						flag_definition->wind_noise * 0.0004f;
				}
				else
				{
					wind_scale = point_physics_definition_get(flag_definition->physics.index)->water_friction *
						flag_definition->wind_noise * 0.00016f;
					SET_FLAG(physics_flags, _point_physics_ignore_position_under_water_bit, TRUE);
				}

				/* The native builds update flags every frame, several frames a
				tick (port/linux/game/render_interpolation.c): a new random push
				every frame would mostly cancel out and leave the cloth stiller
				the higher the frame rate. Keep each vertex's push for the whole
				tick, as long as it lasted on the Xbox. */
				{
					/* port: (the flag's own address: seed_identity, its copy's
					too under --flag-update-kernel-check) */
					unsigned long seed = (unsigned long)game_time_get() * 0x9E3779B1UL ^
						(unsigned long)(size_t)seed_identity ^
						((unsigned long)column << 16 | (unsigned short)y);

					seed ^= seed >> 16;
					seed *= 0x7FEB352DUL;
					seed ^= seed >> 15;
					seed *= 0x846CA68BUL;
					seed ^= seed >> 16;
					seed_random_direction3d(&seed, &turbulence);
				}
				scale_vector3d(&turbulence, wind_scale, &turbulence);

				new_position = vertex->position;
				new_location = attachment_location;
				point_physics_update(
					physics_flags,
					FLAG_HOIST ? physics : point_physics_definition_get(flag_definition->physics.index),
					&new_location,
					weather_palette_index,
					&new_position,
					&vertex->velocity,
					&turbulence,
					NULL,
					NULL,
					0.02f,
					time);

				if (column == 0 && attachment_index_for_row != NONE)
				{
					new_position = attachment_points[attachment_index_for_row];
				}
				else
				{
					real_point3d estimated_positions[NUMBER_OF_FLAG_NEIGHBORS];
					real one_over_n;

					for (i = 0; i < NUMBER_OF_FLAG_NEIGHBORS; i++)
					{
						short neighbor_column = column + parent_deltas[i].x;
						short neighbor_row = y + parent_deltas[i].y;

						if (neighbor_column >= 0 && neighbor_column < flag_definition->width &&
							neighbor_row >= 0 && neighbor_row < flag_definition->height)
						{
							struct flag_vertex_datum *neighbor = flag_datum_get_vertex(flag, flag_definition, neighbor_column, neighbor_row);
							real_vector3d parent;

							parent.i = new_position.x - neighbor->position.x;
							parent.j = new_position.y - neighbor->position.y;
							parent.k = new_position.z - neighbor->position.z;
							normalize3d(&parent);
							estimated_positions[estimated_position_count].x = neighbor->position.x + parent.i * parent_distances[i];
							estimated_positions[estimated_position_count].y = neighbor->position.y + parent.j * parent_distances[i];
							estimated_positions[estimated_position_count].z = neighbor->position.z + parent.k * parent_distances[i];
							estimated_position_count++;
						}
					}

					one_over_n = 0.0f;
					new_position.x = new_position.y = new_position.z = 0.0f;
					for (i = 0; i < estimated_position_count; i++)
					{
						real weight = (column != 0 && i == 0) ? 4.0f : 1.0f;

						new_position.x += weight * estimated_positions[i].x;
						new_position.y += weight * estimated_positions[i].y;
						new_position.z += weight * estimated_positions[i].z;
						one_over_n += weight;
					}

					if (column == 0)
					{
						real weight = 4.0f;

						new_position.x += weight * attachment_force_points[y].x;
						new_position.y += weight * attachment_force_points[y].y;
						new_position.z += weight * attachment_force_points[y].z;
						one_over_n += weight;
					}

					one_over_n = 1.0f / one_over_n;
					new_position.x *= one_over_n;
					new_position.y *= one_over_n;
					new_position.z *= one_over_n;
				}

				vertex->velocity.i = (new_position.x - vertex->position.x) / time;
				vertex->velocity.j = (new_position.y - vertex->position.y) / time;
				vertex->velocity.k = (new_position.z - vertex->position.z) / time;
				vertex->position = new_position;
			}
		}
	}

	return;
}

/* ---------- private code */

struct flag_vertex_datum *flag_datum_get_vertex(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	short x,
	short y)
{
	match_assert(
		"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
		96,
		flag && definition);
	match_assert(
		"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
		97,
		x>=0 && x<definition->width);
	match_assert(
		"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
		98,
		y>=0 && y<definition->height);

	return &flag->vertices[x * definition->height + y];
}

struct flag_cell_datum *flag_datum_get_cell(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	short x,
	short y)
{
	match_assert(
		"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
		109,
		flag && definition);
	match_assert(
		"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
		110,
		x>=0 && x<definition->width-1);
	match_assert(
		"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
		111,
		y>=0 && y<definition->height-1);

	return &flag->cells[x * (definition->height - 1) + y];
}

#ifdef FLAG_DRAW_NATIVE_BUILT
/* (--flag-draw-native) the view's cloth as a model part: FALSE, drawn as before */
static boolean flag_render_native(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	struct render_lighting const *lighting,
	struct render_animation const *animation,
	long shader_index,
	short step)
{
	struct dc_native_cloth_point *points;
	short *triangles;
	short const columns = (definition->width - 2) / step + 2;
	short const rows = (definition->height - 2) / step + 2;
	struct shader *shader = shader_definition_get(shader_index);
	struct vertex_buffer const *vertex_buffer;
	struct triangle_buffer const *triangle_buffer;
	struct rasterizer_model_begin_parameters parameters;
	real_point3d centroid;
	struct flag_vertex_datum *corner00;
	struct flag_vertex_datum *corner10;
	struct flag_vertex_datum *corner01;
	struct flag_vertex_datum *corner11;
	long triangle_count;

	if (!shader_type_is_transparent(shader->base.type) || columns * rows > MAXIMUM_FLAG_VERTICES ||
		definition->width < 2 || definition->height < 2)
	{
		return FALSE;
	}
	if (!dc_native_cloth_kept(flag, (unsigned long)(unsigned short)flag->header.identifier, step, &vertex_buffer,
		&triangle_buffer, &triangle_count))
	{
		real one_over_width;
		real one_over_height;
		short cx, cy, i = 0;

		/* (made in the native path's room: MAXIMUM_FLAG_VERTICES points, 2 x
		MAXIMUM_FLAG_CELLS triangles) */
		if (!dc_native_cloth_scratch(&points, &triangles))
			return FALSE;
		one_over_width = 1.0f / (definition->width - 1);
		one_over_height = 1.0f / (definition->height - 1);

		/* (its points, as flag_render_proper makes its vertices) */
		for (cx = 0; cx < columns; cx++)
		{
			short const x = MIN(cx * step, definition->width - 1);
			short const x0 = x < definition->width - 1 ? x : x - 1;

			for (cy = 0; cy < rows; cy++)
			{
				short const y = MIN(cy * step, definition->height - 1);
				short const y0 = y < definition->height - 1 ? y : y - 1;
				struct dc_native_cloth_point *out = &points[cx * rows + cy];
				struct flag_vertex_datum const *point = &flag->vertices[x * definition->height + y];
				struct flag_vertex_datum const *origin = &flag->vertices[x0 * definition->height + y0];
				struct flag_vertex_datum const *across = &flag->vertices[(x0 + 1) * definition->height + y0];
				struct flag_vertex_datum const *down = &flag->vertices[x0 * definition->height + y0 + 1];
				real_vector3d horizontal;
				real_vector3d vertical;
				real_vector3d normal;

				vector_from_points3d(&origin->position, &across->position, &horizontal);
				vector_from_points3d(&origin->position, &down->position, &vertical);
				cross_product3d(&horizontal, &vertical, &normal);
				normalize3d(&normal);
				out->position[0] = point->position.x;
				out->position[1] = point->position.y;
				out->position[2] = point->position.z;
				out->normal[0] = normal.i;
				out->normal[1] = normal.j;
				out->normal[2] = normal.k;
				out->u = x * one_over_width;
				out->v = y * one_over_height;
			}
		}
		/* (its triangles, as flag_render_proper makes them) */
		for (cx = 0; cx < columns - 1; cx++)
		{
			for (cy = 0; cy < rows - 1; cy++)
			{
				short const x = cx;
				short const y = cy;
				short tesselation = flag->cells[(cx * step) * (definition->height - 1) + cy * step].tesselation;

				if (step > 1 && tesselation != _tesselate_none)
					tesselation = _tesselate_both;
				switch (tesselation)
				{
					case _tesselate_both:
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * (x + 1) + y;
						triangles[3 * i + 2] = rows * x + y + 1;
						i++;
						triangles[3 * i + 0] = rows * x + y + 1;
						triangles[3 * i + 1] = rows * (x + 1) + y;
						triangles[3 * i + 2] = rows * (x + 1) + y + 1;
						i++;
						break;
					case _tesselate_none:
						break;
					case _tesselate_top_left:
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * x + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y;
						i++;
						break;
					case _tesselate_bottom_left:
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * x + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y + 1;
						i++;
						break;
					case _tesselate_top_right:
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * (x + 1) + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y;
						i++;
						break;
					case _tesselate_bottom_right:
						triangles[3 * i + 0] = rows * x + y + 1;
						triangles[3 * i + 1] = rows * (x + 1) + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y;
						i++;
						break;
					default:
						return FALSE;
				}
			}
		}
		triangle_count = i;
		if (!triangle_count || !dc_native_cloth_make(flag, (unsigned long)(unsigned short)flag->header.identifier, step,
			points, columns, rows, triangles, triangle_count, &vertex_buffer, &triangle_buffer))
		{
			return FALSE;
		}
	}

	/* (the model's begin and the submit, as flag_render_proper's, with the
	block's buffers) */
	corner00 = flag_datum_get_vertex(flag, definition, 0, 0);
	corner10 = flag_datum_get_vertex(flag, definition, definition->width - 1, 0);
	corner01 = flag_datum_get_vertex(flag, definition, 0, definition->height - 1);
	corner11 = flag_datum_get_vertex(flag, definition, definition->width - 1, definition->height - 1);
	centroid.x = (corner11->position.x + corner01->position.x + corner10->position.x + corner00->position.x) * 0.25f;
	centroid.y = (corner11->position.y + corner01->position.y + corner10->position.y + corner00->position.y) * 0.25f;
	centroid.z = (corner11->position.z + corner01->position.z + corner10->position.z + corner00->position.z) * 0.25f;
	csmemset(&parameters, 0, sizeof(parameters));
	parameters.unique_identifier = 1;
	parameters.skinning.node_matrices = global_identity4x3;
	parameters.skinning.node_matrix_count = 1;
	parameters.lighting = *lighting;
	parameters.animation = *animation;
	parameters.centroid = centroid;
	parameters.base_map_scale.i = parameters.base_map_scale.j = 1.0f;
	rasterizer_profile_enable(FALSE);
	rasterizer_models_begin(FALSE);
	rasterizer_model_begin(&parameters, FALSE);
	rasterizer_model_transparent_geometry_submit(shader, 0, triangle_buffer, NONE, triangle_count, vertex_buffer, NONE,
		&centroid, NULL);
	rasterizer_model_end();
	rasterizer_models_end();
	rasterizer_profile_enable(TRUE);
	return TRUE;
}
#endif

void flag_render_proper(
	struct flag_datum_prefix *flag,
	struct flag_definition *definition,
	struct render_lighting const *lighting,
	struct render_animation const *animation)
{
	long shader_index;
	short maximum_triangles;
	long triangle_buffer_index;
	long vertex_buffer_index;

	if (object_get(flag->object_index)->object.owner_team_index != _team_red)
		shader_index = definition->shader_blue.index;
	else
		shader_index = definition->shader_red.index;
	if (shader_index == NONE)
		shader_index = definition->shader_blue.index;

#ifdef FLAG_DRAW_NATIVE_BUILT
	/* port: (--flag-draw-native) the cloth as a model part */
	if (FLAG_DRAW_NATIVE)
	{
#if defined(HALO_DC_FLAG_COARSE) || defined(HALO_DC_FLAG_HALF_RATE) || defined(HALO_DC_FLAG_CUTS_AB)
		short const native_step = ((HALO_DC_FLAG_PROBE & 4) || flag_view_coarse(flag)) ? 2 : 1;
#else
		short const native_step = (HALO_DC_FLAG_PROBE & 4) ? 2 : 1;
#endif

		if (flag_render_native(flag, definition, lighting, animation, shader_index, native_step))
			return;
	}
#endif

	rasterizer_globals.current_lock_operation = _rasterizer_lock_flag;
	maximum_triangles = (2 * definition->height - 2) * (definition->width - 1);
	triangle_buffer_index = rasterizer_dynamic_triangles_new(maximum_triangles);
	vertex_buffer_index = rasterizer_dynamic_vertices_new(
		_rasterizer_vertex_type_model_compressed,
		definition->width * definition->height);
	if (triangle_buffer_index != NONE && vertex_buffer_index != NONE)
	{
		struct model_vertex_compressed *vertices;
		short *triangles;
		real one_over_width;
		real one_over_height;
		struct model_vertex_uncompressed vertex;
		struct rasterizer_model_begin_parameters parameters;
		struct shader *shader;
		struct flag_vertex_datum *corner00;
		struct flag_vertex_datum *corner10;
		struct flag_vertex_datum *corner01;
		struct flag_vertex_datum *corner11;
		short vertex_index;
		short i;
		short x;
		short y;
		/* port: (the probe's coarse cloth: every step-th column and row, and
		the last; step 1 is the game's) */
#if defined(HALO_DC_FLAG_COARSE) || defined(HALO_DC_FLAG_HALF_RATE) || defined(HALO_DC_FLAG_CUTS_AB)
		/* (--flag-coarse: a far view's, or every view at 3 or 4 views) */
		short const step = ((HALO_DC_FLAG_PROBE & 4) || flag_view_coarse(flag)) ? 2 : 1;
#else
		short const step = (HALO_DC_FLAG_PROBE & 4) ? 2 : 1;
#endif
		short const columns = (definition->width - 2) / step + 2;
		short const rows = (definition->height - 2) / step + 2;
		short cx;
		short cy;

		object_definition_get(object_get(flag->object_index)->definition_index);
		vertices = rasterizer_dynamic_vertices_lock(vertex_buffer_index);
		triangles = rasterizer_dynamic_triangles_lock(triangle_buffer_index);
		one_over_width = 1.0f / (definition->width - 1);
		one_over_height = 1.0f / (definition->height - 1);
		csmemset(&vertex, 0, sizeof(vertex));
#if defined(HALO_DC_FLAG_NATIVE) || defined(HALO_DC_FLAG_NATIVE_AB)
		{
		/* port: (--flag-native) this frame's cloth, made by an earlier view */
		unsigned long frame = dc_pvr_frames();
		struct flag_kept *kept = FLAG_NATIVE ? flag_kept_slot(flag, frame) : NULL;
		boolean hit = kept && kept->frame == frame && kept->vertex_count == columns * rows && kept->step == step;

#ifdef HALO_DC_FLAG_NATIVE_CHECK
		/* (the check: made again, compared below) */
		boolean was_hit = hit;

		hit = FALSE;
#endif
		if (hit)
		{
			csmemcpy(vertices, kept->vertices, kept->vertex_count * sizeof(vertices[0]));
			csmemcpy(triangles, kept->triangles, 3 * kept->triangle_count * sizeof(triangles[0]));
			i = kept->triangle_count;
		}
		else
		{
#endif

		for (cx = 0, vertex_index = 0; cx < columns; cx++)
		{
			x = MIN(cx * step, definition->width - 1);
			for (cy = 0; cy < rows; cy++, vertex_index++)
			{
				struct flag_vertex_datum *point;
				short x0;

				y = MIN(cy * step, definition->height - 1);
				point = flag_datum_get_vertex(flag, definition, x, y);
				x0 = x < definition->width - 1 ? x : x - 1;
				short y0 = y < definition->height - 1 ? y : y - 1;
				struct flag_vertex_datum *origin = flag_datum_get_vertex(flag, definition, x0, y0);
				struct flag_vertex_datum *across = flag_datum_get_vertex(flag, definition, x0 + 1, y0);
				struct flag_vertex_datum *down = flag_datum_get_vertex(flag, definition, x0, y0 + 1);
				real_vector3d horizontal;
				real_vector3d vertical;

				vector_from_points3d(&origin->position, &across->position, &horizontal);
				vector_from_points3d(&origin->position, &down->position, &vertical);
				cross_product3d(&horizontal, &vertical, &vertex.normal);
				normalize3d(&vertex.normal);

				vertex.position = point->position;
				vertex.texcoord.x = x * one_over_width;
				vertex.texcoord.y = y * one_over_height;
#if defined(HALO_DC_FLAG_QUICK) || defined(HALO_DC_FLAG_QUICK_AB)
				if (FLAG_QUICK)
				{
					struct model_vertex_compressed *out = &vertices[vertex_index];

					out->position = vertex.position;
					out->normal = flag_pack_normal(&vertex.normal);
					out->binormal = 0;
					out->tangent = 0;
					out->texcoord.x = flag_pack_coordinate(vertex.texcoord.x);
					out->texcoord.y = flag_pack_coordinate(vertex.texcoord.y);
					out->nodes[0] = 0;
					out->nodes[1] = 0;
					out->node_weight = 0;
#ifdef HALO_DC_FLAG_QUICK_CHECK
					{
						struct model_vertex_compressed game;

						rasterizer_geometry_compress_vertices(_rasterizer_vertex_type_model_uncompressed, 1, &game,
							sizeof(game), &vertex, sizeof(vertex));
						flag_quick_checked++;
						if (memcmp(&game, out, sizeof(game)) != 0 && flag_quick_wrong++ < 8)
							printf("halo: flag quick check: vertex %d of the cloth packs %08lx %04x %04x, the game's "
								"%08lx %04x %04x\n", vertex_index, out->normal, (unsigned short)out->texcoord.x,
								(unsigned short)out->texcoord.y, game.normal, (unsigned short)game.texcoord.x,
								(unsigned short)game.texcoord.y);
					}
#endif
					continue;
				}
#endif
				rasterizer_geometry_compress_vertices(
					_rasterizer_vertex_type_model_uncompressed,
					1,
					&vertices[vertex_index],
					sizeof(struct model_vertex_compressed),
					&vertex,
					sizeof(struct model_vertex_uncompressed));
			}
		}

#ifdef HALO_DC_FLAG_QUICK_CHECK
		{
			static unsigned long told;

			if (flag_quick_checked >= told + 100000)
			{
				told = flag_quick_checked;
				printf("halo: flag quick check: %lu vertices compared with the game's compressor, %lu different\n",
					flag_quick_checked, flag_quick_wrong);
			}
		}
#endif
		for (cx = 0, i = 0; cx < columns - 1; cx++)
		{
			for (cy = 0; cy < rows - 1; cy++)
			{
				short tesselation;

				/* (a coarse cell: its first fine cell's, drawn whole) */
				x = cx;
				y = cy;
				tesselation = flag_datum_get_cell(flag, definition, cx * step, cy * step)->tesselation;
				if (step > 1 && tesselation != _tesselate_none)
					tesselation = _tesselate_both;
				switch (tesselation)
				{
					case _tesselate_both:
						match_assert(
							"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
							742,
							i<maximum_triangles);
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * (x + 1) + y;
						triangles[3 * i + 2] = rows * x + y + 1;
						i++;
						match_assert(
							"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
							747,
							i<maximum_triangles);
						triangles[3 * i + 0] = rows * x + y + 1;
						triangles[3 * i + 1] = rows * (x + 1) + y;
						triangles[3 * i + 2] = rows * (x + 1) + y + 1;
						i++;
						break;

					case _tesselate_none:
						break;

					case _tesselate_top_left:
						match_assert(
							"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
							754,
							i<maximum_triangles);
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * x + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y;
						i++;
						break;

					case _tesselate_bottom_left:
						match_assert(
							"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
							761,
							i<maximum_triangles);
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * x + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y + 1;
						i++;
						break;

					case _tesselate_top_right:
						match_assert(
							"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
							768,
							i<maximum_triangles);
						triangles[3 * i + 0] = rows * x + y;
						triangles[3 * i + 1] = rows * (x + 1) + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y;
						i++;
						break;

					case _tesselate_bottom_right:
						match_assert(
							"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
							775,
							i<maximum_triangles);
						triangles[3 * i + 0] = rows * x + y + 1;
						triangles[3 * i + 1] = rows * (x + 1) + y + 1;
						triangles[3 * i + 2] = rows * (x + 1) + y;
						i++;
						break;

					default:
						match_vassert(
							"c:\\halo\\SOURCE\\objects\\widgets\\flags.c",
							784,
							FALSE,
							NULL);
						break;
				}
			}
		}

#if defined(HALO_DC_FLAG_NATIVE) || defined(HALO_DC_FLAG_NATIVE_AB)
#ifdef HALO_DC_FLAG_NATIVE_CHECK
			if (was_hit)
			{
				flag_kept_checked++;
				if ((kept->triangle_count != i || memcmp(kept->vertices, vertices, kept->vertex_count * sizeof(vertices[0])) ||
					memcmp(kept->triangles, triangles, 3 * i * sizeof(triangles[0]))) && flag_kept_wrong++ < 8)
				{
					printf("halo: flag native check: a view's cloth differs from the frame's kept one\n");
				}
				if (flag_kept_checked % 100 == 0)
					printf("halo: flag native check: %lu views' cloths compared with the kept, %lu different\n",
						flag_kept_checked, flag_kept_wrong);
				hit = TRUE;
			}
#endif
			if (kept && !hit && columns * rows <= MAXIMUM_FLAG_VERTICES && i <= 2 * MAXIMUM_FLAG_CELLS)
			{
				csmemcpy(kept->vertices, vertices, columns * rows * sizeof(vertices[0]));
				csmemcpy(kept->triangles, triangles, 3 * i * sizeof(triangles[0]));
				kept->vertex_count = columns * rows;
				kept->triangle_count = i;
				kept->step = step;
				kept->frame = frame;
			}
		}
		}
#endif
		rasterizer_dynamic_triangles_unlock(triangle_buffer_index);
		rasterizer_dynamic_vertices_unlock(vertex_buffer_index);
		shader = shader_definition_get(shader_index);

		{
			real_point3d centroid;

			corner00 = flag_datum_get_vertex(flag, definition, 0, 0);
			corner10 = flag_datum_get_vertex(flag, definition, definition->width - 1, 0);
			corner01 = flag_datum_get_vertex(flag, definition, 0, definition->height - 1);
			corner11 = flag_datum_get_vertex(
				flag,
				definition,
				definition->width - 1,
				definition->height - 1);
			centroid.x = (corner11->position.x + corner01->position.x + corner10->position.x +
				corner00->position.x) * 0.25f;
			centroid.y = (corner11->position.y + corner01->position.y + corner10->position.y +
				corner00->position.y) * 0.25f;
			centroid.z = (corner11->position.z + corner01->position.z + corner10->position.z +
				corner00->position.z) * 0.25f;

			csmemset(&parameters, 0, sizeof(parameters));
			parameters.unique_identifier = 1;
			parameters.skinning.node_matrices = global_identity4x3;
			parameters.skinning.node_matrix_count = 1;
			parameters.lighting = *lighting;
			parameters.animation = *animation;
			parameters.centroid = centroid;
			parameters.base_map_scale.i = parameters.base_map_scale.j = 1.0f;

			rasterizer_profile_enable(FALSE);
			rasterizer_models_begin(FALSE);
			rasterizer_model_begin(&parameters, FALSE);
			if (shader_type_is_transparent(shader->base.type))
			{
				rasterizer_model_transparent_geometry_submit(
					shader,
					0,
					NULL,
					triangle_buffer_index,
					i,
					NULL,
					vertex_buffer_index,
					&centroid,
					NULL);
			}
			else
			{
				rasterizer_model_draw(
					shader,
					0,
					NULL,
					triangle_buffer_index,
					i,
					NULL,
					vertex_buffer_index);
			}
			rasterizer_model_end();
			rasterizer_models_end();
			rasterizer_profile_enable(TRUE);
		}
	}

	rasterizer_dynamic_triangles_delete(triangle_buffer_index);
	rasterizer_dynamic_vertices_delete(vertex_buffer_index);
	rasterizer_globals.current_lock_operation = _rasterizer_lock_none;

	return;
}

void flag_tesselate_region(
	struct flag_definition *definition,
	struct flag_datum_prefix *flag,
	short x,
	short y,
	short size,
	short tesselation)
{
	short i;
	short j;

	for (i = x; i < x + size; i++)
	{
		for (j = y; j < y + size; j++)
		{
			struct flag_cell_datum *cell;
			short horizontal;
			short vertical;

			if (i < 0 || j < 0 ||
				i >= definition->width - 1 ||
				j >= definition->height - 1)
			{
				continue;
			}

			horizontal = (tesselation == _tesselate_top_right || tesselation == _tesselate_bottom_right) ?
				i - x : size - i + x - 1;
			vertical = (tesselation == _tesselate_top_right || tesselation == _tesselate_top_left) ?
				j - y : size - j + y - 1;

			cell = flag_datum_get_cell(flag, definition, i, j);
			if (horizontal == vertical)
				cell->tesselation = tesselation;
			else
				cell->tesselation = horizontal <= vertical ? _tesselate_none : _tesselate_both;
		}
	}

	return;
}

void flag_set_attachment_shape(
	struct flag_definition *definition,
	struct flag_datum_prefix *flag)
{
	short point_index;
	short y = 0;

	if (definition->attached_edge_shape == _attached_edge_shape_flat)
		return;

	for (point_index = 0;
		point_index < definition->attachment_points.count;
		point_index++)
	{
		struct flag_attachment_point *point;
		short span;
		short half_span;

		if (y >= definition->height)
			break;

		point = TAG_BLOCK_GET_ELEMENT(
			&definition->attachment_points,
			point_index,
			struct flag_attachment_point);
		span = PIN(point->height_to_next_attachment, 0, definition->height - y) & ~1;
		half_span = span >> 1;

		flag_tesselate_region(
			definition, flag, 0, y, half_span, _tesselate_top_right);
		flag_tesselate_region(
			definition, flag, 0, y + half_span, half_span, _tesselate_bottom_right);

		y += span;
	}

	return;
}

void flag_set_trailing_shape(
	struct flag_definition *definition,
	struct flag_datum_prefix *flag)
{
	short trailing_edge_shape;
	short split;
	short x;

	trailing_edge_shape = definition->trailing_edge_shape;
	if (trailing_edge_shape == _trailing_edge_shape_flat)
		return;

	if (trailing_edge_shape == _trailing_edge_shape_trapezoid_short_top ||
		trailing_edge_shape == _trailing_edge_shape_trapezoid_short_bottom)
	{
		split = definition->height - 1;
	}
	else
	{
		split = definition->height >> 1;
	}

	x = MAX(
		0,
		definition->width + definition->trailing_edge_offset - split - 1);

	if (trailing_edge_shape == _trailing_edge_shape_trapezoid_short_top)
	{
		flag_tesselate_region(
			definition, flag, x, 0, split, _tesselate_bottom_left);
		return;
	}

	if (trailing_edge_shape == _trailing_edge_shape_trapezoid_short_bottom)
	{
		flag_tesselate_region(
			definition, flag, x, 0, split, _tesselate_top_left);
		return;
	}

	if (trailing_edge_shape == _trailing_edge_shape_concave_triangular)
	{
		flag_tesselate_region(
			definition, flag, x, 0, split, _tesselate_top_left);
		flag_tesselate_region(
			definition, flag, x, split, split, _tesselate_bottom_left);
		return;
	}

	if (trailing_edge_shape == _trailing_edge_shape_convex_triangular)
	{
		flag_tesselate_region(
			definition, flag, x, 0, split, _tesselate_bottom_left);
		flag_tesselate_region(
			definition, flag, x, split, split, _tesselate_top_left);
	}

	return;
}
