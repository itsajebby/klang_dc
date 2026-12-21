/*
RASTERIZER_TRANSPARENT_GEOMETRY.C

symbols in this file:
00173AB0 00a0:
	_rasterizer_transparent_geometry_initialize (0000)
00173B50 0030:
	_rasterizer_transparent_geometry_begin (0000)
00173B80 0030:
	_rasterizer_transparent_geometry_new_group (0000)
00173BB0 0030:
	_rasterizer_transparent_geometry_new_group2 (0000)
00173BE0 0020:
	_rasterizer_transparent_geometry_get_groups2 (0000)
00173C00 00a0:
	_rasterizer_transparent_geometry_next_group (0000)
00173CA0 0010:
	_rasterizer_transparent_geometry_get_groups (0000)
00173CB0 0050:
	_rasterizer_transparent_geometry_get_group_from_presorted_index (0000)
00173D00 00c0:
	_rasterizer_transparent_geometry_get_group_presorted_index (0000)
00173DC0 0040:
	_rasterizer_transparent_geometry_get_group_pending_status (0000)
00173E00 0060:
	_rasterizer_transparent_geometry_set_group_pending_status (0000)
00173E60 0070:
	_rasterizer_transparent_geometry_get_primary_vertex_type (0000)
00173ED0 0010:
	_rasterizer_transparent_geometry_end (0000)
00173EE0 0080:
	_rasterizer_transparent_geometry_dispose (0000)
00173F60 0010:
	_rasterizer_transparent_geometry_stop (0000)
00173F70 0030:
	_rasterizer_sort_internal (0000)
00173FA0 0180:
	_group_sorted_indices_cmpfn (0000)
00174120 00b0:
	_rasterizer_sort_external (0000)
001741D0 01e0:
	_rasterizer_transparent_geometry_draw (0000)
0029F19C 0039:
	??_C@_0DJ@FPHMGBGH@?$CD?$CD?$CD?5ERROR?5failed?5to?5allocate?5tra@ (0000)
0029F1D8 003c:
	??_C@_0DM@PHFAKDJD@c?3?2halo?2SOURCE?2rasterizer?2raster@ (0000)
0029F214 001b:
	??_C@_0BL@MKAECLFF@next_group_sorted_index?$DO?$DN0?$AA@ (0000)
0029F230 004f:
	??_C@_0EP@FBJFLNLL@group?9?$DOsorted_index?$DO?$DN0?5?$CG?$CG?5group?9@ (0000)
0029F280 0053:
	??_C@_0FD@BILDLJMA@group_presorted_index?$DO?$DN0?5?$CG?$CG?5grou@ (0000)
0029F2D8 006f:
	??_C@_0GP@EGPBNBIE@?$CI?$CIunsigned?5long?$CJgroup?9?$CIunsigned?5@ (0000)
0029F348 0035:
	??_C@_0DF@OBMEADDC@?$CD?$CD?$CD?5ERROR?5transparent?5geometry?5g@ (0000)
0029F380 0057:
	??_C@_0FH@DJGEIAGF@group_index2?5?$CG?$CG?5?$CI?$CKgroup_index2?$CJ?$DO@ (0000)
0029F3D8 0057:
	??_C@_0FH@MLHLDOCN@group_index1?5?$CG?$CG?5?$CI?$CKgroup_index1?$CJ?$DO@ (0000)
0029F430 0013:
	??_C@_0BD@KIEBCHPI@?$CBfirst_person_flag?$AA@ (0000)
0029F444 0007:
	??_C@_06OGEFEFJ@?$CBwater?$AA@ (0000)
004B8AD8 0002:
	_transparent_geometry_group_index (0000)
004B8ADC 0030:
	_transparent_geometry_group_pending_flags (0000)
004B8B0C 0004:
	_transparent_geometry_groups (0000)
004B8B10 0004:
	_transparent_geometry_groups2 (0000)
004B8B14 0004:
	_transparent_geometry_group_count (0000)
004B8B18 0004:
	_transparent_geometry_group_count2 (0000)
004B8B1C 0004:
	_transparent_geometry_group_sorted_indices (0000)
004B8B20 0002:
	_transparent_geometry_next_group_sorted_index (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries/errors.h"
#include "rasterizer.h"
#include "rasterizer_console_vars.h"
#include "rasterizer_geometry.h"
#include "rasterizer_transparent_geometry.h"
#include "rasterizer/xbox/rasterizer_xbox_internal.h"
#include "rasterizer/xbox/rasterizer_xbox_state.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "view_fov.h" /* port: port/linux/game/view_fov.c */
#if defined(HALO_DC_TRANSPARENT_BATCH_AB)
#include "dc_bench.h"
#define TRANSPARENT_BATCH (DC_AB(DC_AB_TRANSPARENT_BATCH) != 0)
#elif defined(HALO_DC_TRANSPARENT_BATCH)
#define TRANSPARENT_BATCH 1
#endif
/* port: (build.py --unlit-runs: phase DUDP's DU; its A/B's window; its
check, which draws each group by its own set-up and has the native draw
compare what the run's first set up) */
#if defined(HALO_DC_UNLIT_RUNS_AB)
#include "dc_bench.h"
#define UNLIT_RUNS (DC_AB3(DC_AB3_UNLIT_RUNS) != 0)
#elif defined(HALO_DC_UNLIT_RUNS) || defined(HALO_DC_UNLIT_RUNS_CHECK)
#define UNLIT_RUNS 1
#endif
#if defined(UNLIT_RUNS) || defined(HALO_DC_EFFECTS_CENSUS)
#include "dc_xbox_native.h"
#endif
/* port: (build.py --transparent-empty: N67's T0; its A/B's window; its
check, which finds the groups and draws them anyway) */
#if defined(HALO_DC_TRANSPARENT_EMPTY) || defined(HALO_DC_TRANSPARENT_EMPTY_AB) || defined(HALO_DC_TRANSPARENT_EMPTY_CHECK)
#define TRANSPARENT_EMPTY_BUILT 1
#include "dc_bench.h"
#include "dc_xbox_native.h"
#if defined(HALO_DC_TRANSPARENT_EMPTY_CHECK)
#define TRANSPARENT_EMPTY 0
#elif defined(HALO_DC_TRANSPARENT_EMPTY_AB)
#define TRANSPARENT_EMPTY (DC_AB2(DC_AB2_TRANSPARENT_EMPTY) != 0)
#else
#define TRANSPARENT_EMPTY 1
#endif
#endif
#ifdef HALO_DC_EFFECTS_CENSUS
#include "dc_effects_census.h" /* port: DIAGNOSTIC, the effects line by class */
#endif

/* ---------- constants */

enum
{
	_shader_type_transparent_water = 7,
	_rasterizer_geometry_first_person_bit = 7,
	_rasterizer_target_render_primary = 0,
};

/* ---------- macros */

/* ---------- structures */

/* January's assert strings name this type and its sorted_index field, and pin
the stride: the group array is walked with a 0xA0 element size. */
struct transparent_geometry_group
{
	unsigned long geometry_flags;
	long object_index;
	long source_object_index;
	struct shader *shader;
	byte opaque10[0x44];
	long dynamic_vertex_buffer_index;
	struct vertex_buffer const *vertex_buffer;
	byte opaque5c[0x14];
	real z_sort;
	byte opaque74[0x1C];
	long sorted_index;
	byte opaque94[9];
	boolean cortana_hack;
	byte opaque9e[2];
};

typedef char transparent_geometry_group_size_assert[
	sizeof(struct transparent_geometry_group) == 0xA0 ? 1 : -1];
typedef char transparent_geometry_group_geometry_flags_offset_assert[
	offsetof(struct transparent_geometry_group, geometry_flags) == 0x0 ? 1 : -1];
typedef char transparent_geometry_group_object_index_offset_assert[
	offsetof(struct transparent_geometry_group, object_index) == 0x4 ? 1 : -1];
typedef char transparent_geometry_group_source_object_index_offset_assert[
	offsetof(struct transparent_geometry_group, source_object_index) == 0x8 ? 1 : -1];
typedef char transparent_geometry_group_shader_offset_assert[
	offsetof(struct transparent_geometry_group, shader) == 0xC ? 1 : -1];
typedef char transparent_geometry_group_dynamic_vertex_buffer_index_offset_assert[
	offsetof(struct transparent_geometry_group, dynamic_vertex_buffer_index) == 0x54 ? 1 : -1];
typedef char transparent_geometry_group_vertex_buffer_offset_assert[
	offsetof(struct transparent_geometry_group, vertex_buffer) == 0x58 ? 1 : -1];
typedef char transparent_geometry_group_z_sort_offset_assert[
	offsetof(struct transparent_geometry_group, z_sort) == 0x70 ? 1 : -1];
typedef char transparent_geometry_group_sorted_index_offset_assert[
	offsetof(struct transparent_geometry_group, sorted_index) == 0x90 ? 1 : -1];
typedef char transparent_geometry_group_cortana_hack_offset_assert[
	offsetof(struct transparent_geometry_group, cortana_hack) == 0x9D ? 1 : -1];

/* ---------- prototypes */
static void rasterizer_sort_external(
	void);

/* ---------- globals */

static short transparent_geometry_group_index = 0;
static unsigned long transparent_geometry_group_pending_flags[
	BIT_VECTOR_SIZE_IN_LONGS(RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS)] = { 0 };
static struct transparent_geometry_group *transparent_geometry_groups = NULL;
static struct transparent_geometry_group *transparent_geometry_groups2 = NULL;
static long transparent_geometry_group_count = 0;
static long transparent_geometry_group_count2 = 0;
static short *transparent_geometry_group_sorted_indices = NULL;
#ifdef HALO_DC_EFFECTS_CENSUS
/* port: DIAGNOSTIC, the census class that made each group (dc_effects_census.h) */
static signed char transparent_geometry_group_census_class[RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS];
#endif
static short transparent_geometry_next_group_sorted_index = 0;


/* ---------- public code */

boolean rasterizer_transparent_geometry_initialize(
	void)
{
	boolean success = TRUE;

	transparent_geometry_groups = debug_malloc(
		RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS * sizeof(struct transparent_geometry_group),
		FALSE, "c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x29);
	transparent_geometry_group_sorted_indices = debug_malloc(
		RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS * sizeof(short),
		FALSE, "c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x2B);
	transparent_geometry_groups2 = debug_malloc(
		RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS2 * sizeof(struct transparent_geometry_group),
		FALSE, "c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x2E);

	transparent_geometry_group_count2 = 0;
	transparent_geometry_group_count = 0;

	if (!transparent_geometry_groups ||
		!transparent_geometry_group_sorted_indices ||
		!transparent_geometry_groups2)
	{
		error(_error_silent, "### ERROR failed to allocate transparent geometry buffer");
		success = FALSE;
	}

	success = success && rasterizer_transparent_geometry_initialize_aux_buffer();

	return success;
}

void rasterizer_transparent_geometry_begin(
	void)
{
	transparent_geometry_group_count = 0;
	transparent_geometry_next_group_sorted_index = 0;
	memset(transparent_geometry_group_pending_flags, 0,
		sizeof(transparent_geometry_group_pending_flags));
	transparent_geometry_group_count2 = 0;

	return;
}

void rasterizer_transparent_geometry_end(
	void)
{
	return;
}

short rasterizer_transparent_geometry_get_primary_vertex_type(
	struct transparent_geometry_group const *group)
{
	short vertex_type = NONE;

	match_assert("c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0xF4, group);

	if (group->vertex_buffer)
	{
		vertex_type = group->vertex_buffer->type;
	}
	else if (group->dynamic_vertex_buffer_index!=NONE)
	{
		vertex_type = rasterizer_dynamic_vertices_get_type(group->dynamic_vertex_buffer_index);
	}
	else
	{
		error(_error_silent, "### ERROR transparent geometry group has no vertices");
	}

	return vertex_type;
}

void rasterizer_transparent_geometry_set_group_pending_status(
	struct transparent_geometry_group const *group,
	boolean pending)
{
	short group_presorted_index = rasterizer_transparent_geometry_get_group_presorted_index(group);

	if (group_presorted_index!=NONE)
		BIT_VECTOR_SET_FLAG(transparent_geometry_group_pending_flags, group_presorted_index, !pending);

	return;
}

boolean rasterizer_transparent_geometry_get_group_pending_status(
	struct transparent_geometry_group const *group)
{
	short group_presorted_index = rasterizer_transparent_geometry_get_group_presorted_index(group);
	boolean pending = TRUE;

	if (group_presorted_index!=NONE)
		pending = !BIT_VECTOR_TEST_FLAG(transparent_geometry_group_pending_flags, group_presorted_index);

	return pending;
}

short rasterizer_transparent_geometry_get_group_presorted_index(
	struct transparent_geometry_group const *group)
{
	short group_presorted_index = NONE;

	if (group>=transparent_geometry_groups &&
		group<transparent_geometry_groups+transparent_geometry_group_count)
	{
		group_presorted_index = (short)(group-transparent_geometry_groups);

		match_assert("c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0xCB,
			group_presorted_index>=0 && group_presorted_index<transparent_geometry_group_count);
		match_assert("c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0xCC,
			((unsigned long)group-(unsigned long)transparent_geometry_groups)%sizeof(struct transparent_geometry_group)==0);
	}

	return group_presorted_index;
}

void *rasterizer_transparent_geometry_get_group_from_presorted_index(
	short group_presorted_index)
{
	match_assert("c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0xBC,
		group_presorted_index>=0 && group_presorted_index<transparent_geometry_group_count);

	return (byte *)transparent_geometry_groups + group_presorted_index*0xA0;
}

void *rasterizer_transparent_geometry_get_groups2(
	short *group_count)
{
	if (group_count)
		*group_count = (short)transparent_geometry_group_count2;

	return transparent_geometry_groups2;
}

struct transparent_geometry_group *rasterizer_transparent_geometry_next_group(
	struct transparent_geometry_group const *group)
{
	short next_group_sorted_index;
	short group_sorted_index;
	struct transparent_geometry_group *next_group = (struct transparent_geometry_group *)group;

	if (group)
	{
		group_sorted_index = (short)group->sorted_index;
		next_group_sorted_index = (short)(group_sorted_index + 1);

		match_assert("c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x89,
			group->sorted_index>=0 && group->sorted_index<transparent_geometry_group_count);

		if (next_group_sorted_index<transparent_geometry_group_count)
		{
			match_assert("c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x8D,
				next_group_sorted_index>=0);

			next_group = transparent_geometry_groups +
				transparent_geometry_group_sorted_indices[next_group_sorted_index];
		}
		else
		{
			next_group = NULL;
		}
	}

	return next_group;
}

void *rasterizer_transparent_geometry_get_groups(
	void)
{
	return transparent_geometry_groups;
}

struct transparent_geometry_group *rasterizer_transparent_geometry_new_group(
	void)
{
	struct transparent_geometry_group *group = NULL;
	long group_index = transparent_geometry_group_count;

	if (group_index<RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS)
	{
		group = transparent_geometry_groups + group_index;
		group->sorted_index = group_index;
		transparent_geometry_group_count = group_index + 1;
#ifdef HALO_DC_EFFECTS_CENSUS
		/* port: (a group made outside an effect's class is a model's) */
		transparent_geometry_group_census_class[group_index] =
			(signed char)(dc_effects_census_current() == DC_EFFECTS_CENSUS_OUTSIDE ?
				DC_EFFECTS_CENSUS_MODEL_TRANSPARENT :
				dc_effects_census_current() == DC_EFFECTS_CENSUS_PARTICLE_SYSTEMS ?
				DC_EFFECTS_CENSUS_PARTICLE_SYSTEM_DRAWS : /* (phase DUDP: their draws apart) */
				dc_effects_census_current() == DC_EFFECTS_CENSUS_CONTRAILS ?
				DC_EFFECTS_CENSUS_CONTRAIL_DRAWS : dc_effects_census_current());
#endif
	}

	return group;
}

struct transparent_geometry_group *rasterizer_transparent_geometry_new_group2(
	void)
{
	struct transparent_geometry_group *group = NULL;
	long group_index = transparent_geometry_group_count2;

	if (group_index<RASTERIZER_MAXIMUM_TRANSPARENT_GEOMETRY_GROUPS2)
	{
		group = transparent_geometry_groups2 + group_index;
		group->sorted_index = group_index;
		transparent_geometry_group_count2 = group_index + 1;
	}

	return group;
}

void rasterizer_transparent_geometry_stop(
	void)
{
	rasterizer_set_stencil_mode(0);

	return;
}

void rasterizer_transparent_geometry_dispose(
	void)
{
	rasterizer_transparent_geometry_dispose_aux_buffer();

	if (transparent_geometry_groups)
		debug_free(transparent_geometry_groups,
			"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x111);
	transparent_geometry_groups = NULL;

	if (transparent_geometry_group_sorted_indices)
		debug_free(transparent_geometry_group_sorted_indices,
			"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x114);
	transparent_geometry_group_sorted_indices = NULL;

	if (transparent_geometry_groups2)
		debug_free(transparent_geometry_groups2,
			"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c", 0x118);
	transparent_geometry_groups2 = NULL;

	transparent_geometry_group_count2 = 0;
	transparent_geometry_group_count = 0;

	return;
}

/* ---------- private code */

static void rasterizer_sort_internal(
	struct transparent_geometry_group *group)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c",
		0x192,
		group);

	return;
}

static int __cdecl group_sorted_indices_cmpfn(
	void const *group_index1_pointer,
	void const *group_index2_pointer)
{
	short const *group_index1 = group_index1_pointer;
	short const *group_index2 = group_index2_pointer;
	struct transparent_geometry_group *group1;
	struct transparent_geometry_group *group2;
	long comparison = 0;

	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c",
		0x1AA,
		group_index1 && (*group_index1)>=0 && (*group_index1)<transparent_geometry_group_count);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c",
		0x1AB,
		group_index2 && (*group_index2)>=0 && (*group_index2)<transparent_geometry_group_count);

	group1 = transparent_geometry_groups + *group_index1;
	group2 = transparent_geometry_groups + *group_index2;

	if (shader_is_water_decal(group1->shader))
	{
		comparison = -1;
		goto cortana_tiebreak;
	}
	if (shader_is_water_decal(group2->shader))
	{
		comparison = 1;
		goto cortana_tiebreak;
	}

	if (!group1->shader || group1->shader->base.type!=_shader_type_transparent_water)
	{
		if (group2->shader && group2->shader->base.type==_shader_type_transparent_water)
		{
			comparison = 1;
			goto cortana_tiebreak;
		}

		if ((group1->geometry_flags & FLAG(_rasterizer_geometry_first_person_bit)) &&
			!(group2->geometry_flags & FLAG(_rasterizer_geometry_first_person_bit)))
		{
			comparison = 1;
			goto cortana_tiebreak;
		}

		if (!(group2->geometry_flags & FLAG(_rasterizer_geometry_first_person_bit)) ||
			(group1->geometry_flags & FLAG(_rasterizer_geometry_first_person_bit)))
		{
			if (group1->z_sort>group2->z_sort)
			{
				comparison = 1;
				goto cortana_tiebreak;
			}
			if (!(group1->z_sort<group2->z_sort))
			{
				if (group1->source_object_index>group2->source_object_index)
				{
					comparison = 1;
					goto cortana_tiebreak;
				}
				if (group1->source_object_index>=group2->source_object_index)
				{
					goto cortana_tiebreak;
				}
			}
		}
	}
	comparison = -1;

	cortana_tiebreak:
	if (group1->cortana_hack && !group2->cortana_hack)
	{
		return 1;
	}
	if (group2->cortana_hack && !group1->cortana_hack)
	{
		return -1;
	}

	return comparison;
}

static void rasterizer_sort_external(
	void)
{
	short group_index;

	for (group_index = 0; group_index<transparent_geometry_group_count; group_index++)
	{
		rasterizer_sort_internal(transparent_geometry_groups + group_index);
		transparent_geometry_group_sorted_indices[group_index] = group_index;
	}

	qsort(
		transparent_geometry_group_sorted_indices,
		transparent_geometry_group_count,
		sizeof(*transparent_geometry_group_sorted_indices),
		group_sorted_indices_cmpfn);

	/* port: the Xbox's code (D6: transparent groups sorted by centroid only; an internal note) */
	for (group_index = 0; group_index<transparent_geometry_group_count; group_index++)
	{
		transparent_geometry_groups[transparent_geometry_group_sorted_indices[group_index]].sorted_index = group_index;
	}

	return;
}

#ifdef TRANSPARENT_BATCH
/* port: (--transparent-batch's runs) a group whose order among an order-free
run's does not matter: the structure's (T), and with --unlit-runs an
additive dynamic unlit draw's; two such drawn together by one set-up */
static boolean transparent_order_free(
	struct transparent_geometry_group const *group)
{
#ifdef UNLIT_RUNS
	if (UNLIT_RUNS && rasterizer_transparent_geometry_unlit_free(group))
		return TRUE;
#endif
	return rasterizer_transparent_geometry_batch_free(group);
}

static boolean transparent_order_same(
	struct transparent_geometry_group const *a,
	struct transparent_geometry_group const *b)
{
#ifdef UNLIT_RUNS
	if (UNLIT_RUNS && rasterizer_transparent_geometry_unlit_run(a))
		return rasterizer_transparent_geometry_unlit_run(b) && rasterizer_transparent_geometry_unlit_same(a, b);
	if (UNLIT_RUNS && rasterizer_transparent_geometry_unlit_run(b))
		return FALSE;
#endif
	return rasterizer_transparent_geometry_batch_same(a, b);
}
#endif

#if defined(HALO_DC_EFFECTS_CENSUS) && defined(DC_TRANSPARENT_BATCH_BUILT)
/* port: DIAGNOSTIC (phase DUDP) the sorted list's dynamic unlit draws, and
those that could share the set-up of the one before them */
static void transparent_unlit_census(
	void)
{
	long index;

	for (index = 0; index < transparent_geometry_group_count; index++)
	{
		struct transparent_geometry_group const *group =
			transparent_geometry_groups + transparent_geometry_group_sorted_indices[index];

		if (!rasterizer_transparent_geometry_unlit_run(group))
			continue;
		dc_effects_census_add(DC_EFFECTS_CENSUS_UNLIT_GROUPS, 1);
		if (rasterizer_transparent_geometry_unlit_free(group))
			dc_effects_census_add(DC_EFFECTS_CENSUS_UNLIT_FREE, 1);
		if (index > 0 && rasterizer_transparent_geometry_unlit_run(transparent_geometry_groups +
			transparent_geometry_group_sorted_indices[index - 1]) &&
			rasterizer_transparent_geometry_unlit_same(group, transparent_geometry_groups +
			transparent_geometry_group_sorted_indices[index - 1]))
		{
			dc_effects_census_add(DC_EFFECTS_CENSUS_UNLIT_ADJACENT, 1);
		}
	}
}
#endif

void rasterizer_transparent_geometry_draw(
	boolean water)
{
	long profile = water
		? _rasterizer_profile_water
		: _rasterizer_profile_queued_transparents;

	rasterizer_profile_begin((short)profile);
	if (transparent_geometry_group_count > 0)
	{
		boolean first_person_flag = FALSE;

		if (water)
		{
			rasterizer_sort_external();
			transparent_geometry_group_index = 0;
			if (global_window_parameters.window_index != NONE)
			{
				rasterizer_debug_options.transparent_pixel_counter_active = TRUE;
			}
		}

		rasterizer_transparent_geometry_groups_begin();
		rasterizer_debug_options.transparent_pixel_counter_active = FALSE;
#ifdef TRANSPARENT_BATCH
		/* port: (--transparent-batch: N67's lever T) each run of groups whose
		order does not matter (rasterizer_transparent_geometry_batch_free),
		its groups of one shader brought together, in their order: the same
		pixels, as the run's blends add */
		if (TRANSPARENT_BATCH && !water)
		{
			long first = transparent_geometry_group_index;

			while (first < transparent_geometry_group_count)
			{
				long last = first, k, j, placed = 0;
				short run[512];
				boolean taken[512];

				while (last < transparent_geometry_group_count && last - first < 512 &&
					transparent_order_free(
						transparent_geometry_groups + transparent_geometry_group_sorted_indices[last]))
				{
					last++;
				}
				if (last - first > 2)
				{
					csmemset(taken, 0, sizeof(taken));
					for (k = first; k < last; k++)
					{
						struct transparent_geometry_group const *group;

						if (taken[k - first])
							continue;
						group = transparent_geometry_groups + transparent_geometry_group_sorted_indices[k];
						for (j = k; j < last; j++)
						{
							if (!taken[j - first] && transparent_order_same(group,
								transparent_geometry_groups + transparent_geometry_group_sorted_indices[j]))
							{
								run[placed++] = transparent_geometry_group_sorted_indices[j];
								taken[j - first] = TRUE;
							}
						}
					}
					csmemcpy(&transparent_geometry_group_sorted_indices[first], run, placed * sizeof(run[0]));
				}
				first = last > first ? last : first + 1;
			}
		}
#endif
#if defined(HALO_DC_EFFECTS_CENSUS) && defined(DC_TRANSPARENT_BATCH_BUILT)
		if (!water)
			transparent_unlit_census();
#endif
#ifdef HALO_DC_PROBE_KINDS
		int kind_saved = dc_kind_switch(dc_kind_current, dc_kind_slot);
#endif
		while (transparent_geometry_group_index < transparent_geometry_group_count)
		{
			struct transparent_geometry_group *group =
				transparent_geometry_groups +
				transparent_geometry_group_sorted_indices[
					transparent_geometry_group_index];

			if (water)
			{
				struct shader *shader = group->shader;

				if (!shader ||
					(shader->base.type != _shader_type_transparent_water &&
						!shader_is_water_decal(shader)))
				{
					break;
				}
			}

#ifdef HALO_DC_PROBE_KINDS
			/* (phase G2's probe: the group's object's kind; the loop's put back after it) */
			if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
				dc_kind_enter(DC_KIND_FIRST_PERSON);
			else if (dc_kind_of_any(group->object_index) != DC_KIND_NONE)
			{
				dc_kind_enter_object(group->object_index);
#ifdef HALO_DC_PROBE_N144
				if (dc_kind_current == DC_KIND_BIPED) /* PROBE (phase N144's stages: a biped's transparent groups) */
					dc_kind_enter(DC_KIND_T_BIPED);
#endif
			}
			else
				dc_kind_enter(DC_KIND_NONE);
#endif
			if (TEST_FLAG(group->geometry_flags, _rasterizer_geometry_first_person_bit))
			{
				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c",
					0x154,
					!water);
				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c",
					0x155,
					global_window_parameters.rasterizer_target==_rasterizer_target_render_primary);
				if (!first_person_flag)
				{
					/* port: the first-person weapon's projection (view_fov.c) */
					viewmodel_projection_begin();
					rasterizer_set_stencil_mode(0);
					rasterizer_set_frustum_z(
						rasterizer_globals.first_person_weapon_near_clip_distance,
						rasterizer_globals.first_person_weapon_far_clip_distance);
					first_person_flag = TRUE;
				}
			}
			else
			{
				match_assert(
					"c:\\halo\\SOURCE\\rasterizer\\rasterizer_transparent_geometry.c",
					0x163,
					!first_person_flag);
			}

#ifdef TRANSPARENT_EMPTY_BUILT
			/* port: (--transparent-empty) a group that would send nothing, left
			before its set-up (the check: drawn, and what it sent counted) */
#ifdef HALO_DC_TRANSPARENT_EMPTY_CHECK
			/* (the check: every group tested, drawn, and what it sent counted) */
			if (!water && rasterizer_transparent_geometry_get_group_pending_status(group))
			{
				rasterizer_transparent_geometry_group_empty(group);
				dc_native_transparent_empty_check(1);
				rasterizer_transparent_geometry_group_draw(group, FALSE);
				dc_native_transparent_empty_check(0);
				transparent_geometry_group_index++;
				continue;
			}
#else
			if (TRANSPARENT_EMPTY && !water && rasterizer_transparent_geometry_get_group_pending_status(group))
			{
				boolean empty;
#ifdef HALO_DC_EFFECTS_CENSUS
				/* (the test charged to the group's class, as its draw is) */
				int census_class = dc_effects_census_enter(transparent_geometry_group_census_class[
					transparent_geometry_group_sorted_indices[transparent_geometry_group_index]]);
#endif

				empty = rasterizer_transparent_geometry_group_empty(group);
#ifdef HALO_DC_EFFECTS_CENSUS
				dc_effects_census_enter(census_class);
#endif
				if (empty)
				{
					rasterizer_transparent_geometry_set_group_pending_status(group, FALSE);
					transparent_geometry_group_index++;
					continue;
				}
			}
#endif
#endif
#ifdef HALO_DC_EFFECTS_CENSUS
			{
				/* port: (charged to the class that made the group) */
				int census_class = dc_effects_census_enter(transparent_geometry_group_census_class[
					transparent_geometry_group_sorted_indices[transparent_geometry_group_index]]);

				rasterizer_transparent_geometry_group_draw(group, FALSE);
				dc_effects_census_enter(census_class);
			}
#else
#ifdef TRANSPARENT_BATCH
			/* port: (--transparent-batch) the group's run of one shader, drawn by
			its set-up (rasterizer_transparent_geometry_group_draw__internal) */
			if (TRANSPARENT_BATCH && !water && rasterizer_transparent_geometry_batch_free(group) &&
				rasterizer_transparent_geometry_get_group_pending_status(group))
			{
				/* (count: the batch's groups; consumed: the run's, with those
				--transparent-empty leaves out) */
				long count = 1, consumed = 1;

				rasterizer_transparent_batch[0] = group;
				while (transparent_geometry_group_index + consumed < transparent_geometry_group_count &&
					count < TRANSPARENT_BATCH_MOST)
				{
					struct transparent_geometry_group *next = transparent_geometry_groups +
						transparent_geometry_group_sorted_indices[transparent_geometry_group_index + consumed];

					if (!rasterizer_transparent_geometry_batch_free(next) ||
						!rasterizer_transparent_geometry_batch_same(group, next) ||
						!rasterizer_transparent_geometry_get_group_pending_status(next))
					{
						break;
					}
					consumed++;
#ifdef TRANSPARENT_EMPTY_BUILT
					if (TRANSPARENT_EMPTY && rasterizer_transparent_geometry_group_empty(next))
						continue;
#endif
					rasterizer_transparent_batch[count++] = next;
				}
				rasterizer_transparent_batch_count = count;
				rasterizer_transparent_geometry_group_draw(group, FALSE);
				rasterizer_transparent_batch_count = 0;
				{
					/* (the count, said once in a while) */
					static unsigned long batches, groups, draws;
					extern unsigned long dc_pvr_frames(void);

					batches += count > 1;
					groups += count;
					if (++draws % 20000 == 0)
						printf("halo: transparent batch: %lu order-free draws, %lu of them in %lu batches of a shader "
							"(frame %lu)\n", draws, groups - (draws - batches), batches, dc_pvr_frames());
				}
				while (--consumed > 0)
				{
					rasterizer_transparent_geometry_set_group_pending_status(
						transparent_geometry_groups +
						transparent_geometry_group_sorted_indices[++transparent_geometry_group_index], FALSE);
				}
				transparent_geometry_group_index++;
				continue;
			}
#endif
#ifdef UNLIT_RUNS
			/* port: (--unlit-runs: phase DUDP's DU) the group's run of
			adjacent dynamic unlit draws of one shader, bitmap and flags, in their
			order, drawn by its set-up: the same pixels for any blend (the check:
			each by its own set-up, the native draw comparing what it makes with
			the run's first) */
			if (UNLIT_RUNS && !water && rasterizer_transparent_geometry_unlit_run(group) &&
				rasterizer_transparent_geometry_get_group_pending_status(group))
			{
				long count = 1;

				rasterizer_transparent_batch[0] = group;
				while (transparent_geometry_group_index + count < transparent_geometry_group_count &&
					count < TRANSPARENT_BATCH_MOST)
				{
					struct transparent_geometry_group *next = transparent_geometry_groups +
						transparent_geometry_group_sorted_indices[transparent_geometry_group_index + count];

					if (!rasterizer_transparent_geometry_unlit_run(next) ||
						!rasterizer_transparent_geometry_unlit_same(group, next) ||
						!rasterizer_transparent_geometry_get_group_pending_status(next))
					{
						break;
					}
					rasterizer_transparent_batch[count++] = next;
				}
#ifdef HALO_DC_UNLIT_RUNS_CHECK
				{
					long part;

					for (part = 0; part < count; part++)
					{
						dc_native_transparent_batch(count > 1 ? (part ? 2 : 1) : 0);
						rasterizer_transparent_geometry_group_draw(
							(struct transparent_geometry_group *)rasterizer_transparent_batch[part], FALSE);
					}
					dc_native_transparent_batch(0);
				}
#else
				rasterizer_transparent_batch_count = count;
				rasterizer_transparent_geometry_group_draw(group, FALSE);
				rasterizer_transparent_batch_count = 0;
#endif
				{
					/* (the count, said once in a while) */
					static unsigned long runs, groups, draws;
					extern unsigned long dc_pvr_frames(void);

					runs += count > 1;
					groups += count;
					if (++draws % 5000 == 0)
						printf("halo: unlit runs: %lu set-ups for %lu dynamic unlit draws, %lu runs (frame %lu)\n",
							draws, groups, runs, dc_pvr_frames());
				}
				while (--count > 0)
				{
					rasterizer_transparent_geometry_set_group_pending_status(
						transparent_geometry_groups +
						transparent_geometry_group_sorted_indices[++transparent_geometry_group_index], FALSE);
				}
				transparent_geometry_group_index++;
				continue;
			}
#endif
#ifdef HALO_DC_PROBE_N142
			{
				/* PROBE (phase N142's census, render_objects.c; never a play build): a loose item's group timed */
				void dc_n142_group_begin(long object_index, void const *shader);
				void dc_n142_group_end(void);

				dc_n142_group_begin(group->object_index, group->shader);
				rasterizer_transparent_geometry_group_draw(group, FALSE);
				dc_n142_group_end();
			}
#else
			rasterizer_transparent_geometry_group_draw(group, FALSE);
#endif
#endif
			transparent_geometry_group_index++;
		}
#ifdef HALO_DC_PROBE_KINDS
		dc_kind_leave(kind_saved);
#endif

		if (!water && global_window_parameters.window_index != NONE)
		{
			rasterizer_debug_options.transparent_pixel_counter_active = TRUE;
		}
		rasterizer_transparent_geometry_groups_end();
		rasterizer_debug_options.transparent_pixel_counter_active = FALSE;
		if (first_person_flag)
		{
			viewmodel_projection_end();	/* port: (view_fov.c) */
			rasterizer_set_frustum_z(0.0f, 0.0f);
		}
	}
	rasterizer_profile_end((short)profile);

	return;
}
