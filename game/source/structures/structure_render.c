/*
STRUCTURE_RENDER.C

symbols in this file:
00184D30 0050:
	_structure_render_set_fog_offset (0000)
00184D80 0020:
	_compare_surface_indices (0000)
00184DA0 0100:
	_structure_render_dynamic_triangles_from_bitvector (0000)
00184EA0 0080:
	_structure_render_dynamic_triangles_from_indices (0000)
00184F20 00c0:
	_structure_render_build_dynamic_triangles (0000)
00184FE0 0260:
	_structure_render_pass (0000)
00185240 0120:
	_structure_render_preprocess (0000)
00185360 00b0:
	_structure_render_lightmaps (0000)
00185410 0080:
	_structure_render_diffuse_texture (0000)
00185490 0070:
	_structure_render_specular_lightmaps (0000)
00185500 0050:
	_structure_render_reflection_lightmap_masks (0000)
00185550 0040:
	_structure_render_reflection_mirrors (0000)
00185590 0080:
	_structure_render_reflections (0000)
00185610 0080:
	_structure_render_transparent_geometry (0000)
00185690 0080:
	_structure_render_fog (0000)
00185710 0070:
	_structure_render_fog_screen (0000)
00185780 0130:
	_structure_render_specular_light (0000)
001858B0 0130:
	_structure_render_diffuse_light (0000)
001859E0 0100:
	_structure_render_shadow (0000)
002A17E8 001e:
	??_C@_0BO@IFCJOOII@render_structure_shadows_draw?$AA@ (0000)
002A1808 0019:
	??_C@_0BJ@LHNNMHCN@render_structure_shadows?$AA@ (0000)
002A1824 0025:
	??_C@_0CF@BNBKIEIJ@render_structure_diffuse_lights_@ (0000)
002A184C 0020:
	??_C@_0CA@HHIKFCNA@render_structure_diffuse_lights?$AA@ (0000)
002A186C 0026:
	??_C@_0CG@DKGBAEP@render_structure_specular_lights@ (0000)
002A1894 0021:
	??_C@_0CB@HDMNCMAJ@render_structure_specular_lights@ (0000)
002A18B8 0015:
	??_C@_0BF@FGONPFDO@render_structure_fog?$AA@ (0000)
002A18D0 0026:
	??_C@_0CG@INKKMOOJ@render_structure_transparent_geo@ (0000)
002A18F8 001d:
	??_C@_0BN@HGHIIJ@render_structure_reflections?$AA@ (0000)
002A1918 0022:
	??_C@_0CC@GOLKDEIH@render_structure_diffuse_texture@ (0000)
002A193C 001b:
	??_C@_0BL@MIJLHPO@render_structure_lightmaps?$AA@ (0000)
002A1958 0027:
	??_C@_0CH@CNKEDOPG@render_structure_build_triangle_@ (0000)
002A1980 002b:
	??_C@_0CL@FLJBJLNG@?$CBstructure_render_globals?4fog_of@ (0000)
002A19AC 002d:
	??_C@_0CN@IJHJEMLI@c?3?2halo?2SOURCE?2structures?2struct@ (0000)
002A19DC 003c:
	??_C@_0DM@OPJNGOOB@surface_index_index?$DO?$DN0?5?$CG?$CG?5surfac@ (0000)
002A1A18 0030:
	??_C@_0DA@GELBPONP@unable?5to?5allocate?5dynamic?5struc@ (0000)
002A1A48 0044:
	??_C@_0EE@DHHGDPGL@there?5are?5more?5surfaces?5than?5mat@ (0000)
0030F340 47aa:
	_debug_leaf_index (0000)
	_debug_leaf_portal_index (0004)
004C0CD0 0018:
	_structure_render_globals (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "structure_render.h"

#include "bitmaps/bitmap_group_runtime.h"
#include "cseries/errors.h"
#include "cseries/profile.h"
#include "cseries/sort.h"
#include "physics/breakable_surfaces.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_environment.h"
#include "render/render.h"
#include "scenario/scenario.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "structures/leaf_map.h"
#include "structures/structure_bsp_definitions.h"
#include "structures/structure_visibility.h"
#include "tag_files/tag_groups.h"
#ifdef HALO_DREAMCAST
#include "rasterizer/xbox/rasterizer_xbox_draw_primitives.h" /* port: (rasterizer_dynamic_triangles_fill_later) */
#include "dc_bench.h" /* port: (DC_PREP_COUNT, phase N7's probe) */
#endif

/* ---------- constants */

enum
{
	MAXIMUM_LOCALLY_RENDERED_SURFACES = 4096,
};

enum
{
	_structure_material_coplanar_bit = 0,
	_structure_material_fog_plane_bit,
};

/* ---------- macros */

/* ---------- structures */

struct structure_render_globals
{
	boolean environment_geometry_valid;
	long environment_triangles_index;
	boolean fog_offset_valid;
	real_vector3d fog_offset_vector;
};

typedef char verify_structure_render_environment_geometry_valid_offset[
	offsetof(
		struct structure_render_globals,
		environment_geometry_valid) == 0x0 ? 1 : -1];
typedef char verify_structure_render_environment_triangles_index_offset[
	offsetof(
		struct structure_render_globals,
		environment_triangles_index) == 0x4 ? 1 : -1];
typedef char verify_structure_render_fog_offset_valid_offset[
	offsetof(
		struct structure_render_globals,
		fog_offset_valid) == 0x8 ? 1 : -1];
typedef char verify_structure_render_fog_offset_vector_offset[
	offsetof(
		struct structure_render_globals,
		fog_offset_vector) == 0xC ? 1 : -1];
typedef char verify_structure_render_globals_size[
	sizeof(struct structure_render_globals) == 0x18 ? 1 : -1];

/* ---------- prototypes */

static boolean compare_surface_indices(
	long surface_index1,
	long surface_index2);
static void structure_render_dynamic_triangles_from_bitvector(
	long surface_count,
	long *surface_indices,
	unsigned long *surface_flags,
	short *triangles);
static void structure_render_dynamic_triangles_from_indices(
	long surface_count,
	long *surface_indices,
	short *triangles);
static long structure_render_build_dynamic_triangles(
	long *surface_indices,
	long surface_count,
	unsigned long *surface_flags);
static void structure_render_pass(
	long *surface_indices,
	long surface_count,
	long dynamic_triangles_index,
	void (*begin_lightmap)(struct bitmap_data const *lightmap_bitmap),
	void (*draw_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffer),
	void (*end_lightmap)(void),
	void (*draw_transparent_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		struct bitmap_data const *lightmap,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffers,
		real_point3d const *centroid,
		real_plane3d const *plane,
		real_vector3d const *offset,
		void const *lighting,
		unsigned long geometry_flags));

#ifdef HALO_DREAMCAST
/* port: a view's sweep (build.py --structure-sweeps, N30's row 9): the
environment's passes (the lightmaps, diffuse textures, specular lightmaps,
reflection masks, mirrors, reflections, transparent geometry, fog, fog
screen twice and the dynamic lights without clusters) each walked every
lightmap and material of the BSP, halved the visible surfaces for each
material's run, and looked up its shader and breakable surface. The
surfaces and all of these are the same in every pass of a view, so the
first pass after structure_render_preprocess records the runs (each
material's shader, triangles and lightmap, in the walk's order) and every
pass draws from the record: the same calls, in the same order, with the
same arguments. The record is the heap's, 64 runs at first and twice as
many each time a view needs more (the most at a spawn: 170, Hang 'Em High
at 4 views), freed with the map's materials; a view whose runs it cannot
hold walks as before. */
#if defined(HALO_DC_STRUCTURE_SWEEPS_AB)
#define STRUCTURE_SWEEPS_BUILT 1
#define structure_sweeps() (DC_AB3(DC_AB3_STRUCTURE_SWEEPS) != 0)
#elif defined(HALO_DC_STRUCTURE_SWEEPS)
#define STRUCTURE_SWEEPS_BUILT 1
#define structure_sweeps() TRUE
#endif

/* port: with the sweeps, the native passes' empty draws left out (build.py
--structure-empty-draws): a material the native path drew in the view's
lightmap pass has nothing for the diffuse texture, reflection mask and fog
passes' hooks to do, nor for the reflection pass's when its shader reflects
nothing (dc_native_environment_empty_draws, asked once a view for each
run); those calls are not made */
#if defined(STRUCTURE_SWEEPS_BUILT) && defined(HALO_DC_STRUCTURE_EMPTY_DRAWS_AB)
#define STRUCTURE_EMPTY_DRAWS_BUILT 1
#define structure_empty_draws() (DC_AB3(DC_AB3_STRUCTURE_EMPTY_DRAWS) != 0)
#elif defined(STRUCTURE_SWEEPS_BUILT) && defined(HALO_DC_STRUCTURE_EMPTY_DRAWS)
#define STRUCTURE_EMPTY_DRAWS_BUILT 1
#define structure_empty_draws() TRUE
#endif
#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
#include "dc_xbox_native.h"
#endif
#endif

#ifdef STRUCTURE_SWEEPS_BUILT
enum
{
	STRUCTURE_SWEEP_FIRST_RUNS = 64,

	_structure_sweep_none = 0,
	_structure_sweep_made,
	_structure_sweep_overflow,

	_structure_sweep_lightmap_bit = 1 << 0, /* the first run of a lightmap: its begin (and the last's end) */
	_structure_sweep_drawn_bit = 1 << 1, /* a material run (not a lightmap's begin alone) whose breakable surface is there */
	_structure_sweep_transparent_bit = 1 << 2,
};

struct structure_sweep_run
{
	struct structure_material *material;
	struct shader *shader;
	struct bitmap_data *lightmap_bitmap;
	unsigned short first_triangle_index; /* (MAXIMUM_RENDERED_ENVIRONMENT_SURFACES is 32768 at most) */
	unsigned short triangle_count;
	unsigned long flags;
#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
	unsigned long empty_draws; /* (DC_NATIVE_EMPTY_*: once the view's lightmap pass is drawn) */
#endif
};

static struct
{
	long state;
	long run_count;
	long run_room;
	struct structure_sweep_run *runs;
#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
	boolean empty_draws_known;
#endif
} structure_sweep;

/* port: a run's room: the record grown when it is full; NULL when the heap
has no room for it */
static struct structure_sweep_run *structure_sweep_run_new(
	long run_index)
{
	if (run_index == structure_sweep.run_room)
	{
		long room = structure_sweep.run_room ? 2 * structure_sweep.run_room : STRUCTURE_SWEEP_FIRST_RUNS;
		struct structure_sweep_run *runs = realloc(structure_sweep.runs, room * sizeof(*runs));

		if (!runs)
		{
			return NULL;
		}
		structure_sweep.runs = runs;
		structure_sweep.run_room = room;
	}
	return &structure_sweep.runs[run_index];
}
#endif

/* ---------- globals */

static struct structure_render_globals structure_render_globals;

long debug_leaf_index = NONE;
long debug_leaf_portal_index = NONE;

static struct profile_section render_structure_build_triangle_arrays_section =
	{ "render_structure_build_triangle_arrays", NONE, TRUE };
static struct profile_section render_structure_lightmaps_section =
	{ "render_structure_lightmaps", NONE, TRUE };
static struct profile_section render_structure_diffuse_textures_section =
	{ "render_structure_diffuse_textures", NONE, TRUE };
static struct profile_section render_structure_reflections_section =
	{ "render_structure_reflections", NONE, TRUE };
static struct profile_section render_structure_transparent_geometry_section =
	{ "render_structure_transparent_geometry", NONE, TRUE };
static struct profile_section render_structure_fog_section =
	{ "render_structure_fog", NONE, TRUE };
static struct profile_section render_structure_specular_lights_section =
	{ "render_structure_specular_lights", NONE, TRUE };
static struct profile_section render_structure_specular_lights_draw_section =
	{ "render_structure_specular_lights_draw", NONE, TRUE };
static struct profile_section render_structure_diffuse_lights_section =
	{ "render_structure_diffuse_lights", NONE, TRUE };
static struct profile_section render_structure_diffuse_lights_draw_section =
	{ "render_structure_diffuse_lights_draw", NONE, TRUE };
static struct profile_section render_structure_shadows_section =
	{ "render_structure_shadows", NONE, TRUE };
static struct profile_section render_structure_shadows_draw_section =
	{ "render_structure_shadows_draw", NONE, TRUE };

static short report_dynamic_structure_triangle_failure = TRUE;
boolean debug_leaf_portals;

/* ---------- public code */

void structure_render_set_fog_offset(
	real_vector3d *vector_offset)
{
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_render.c",
		103,
		!structure_render_globals.fog_offset_valid);

	structure_render_globals.fog_offset_valid = TRUE;
	structure_render_globals.fog_offset_vector.i = vector_offset->i;
	structure_render_globals.fog_offset_vector.j = vector_offset->j;
	structure_render_globals.fog_offset_vector.k = vector_offset->k;

	return;
}

/* ---------- private code */

static boolean compare_surface_indices(
	long surface_index1,
	long surface_index2)
{
	if (surface_index1 < surface_index2)
	{
		return FALSE;
	}

	if (surface_index2 < surface_index1)
	{
		return TRUE;
	}

	return FALSE;
}

static void structure_render_dynamic_triangles_from_bitvector(
	long surface_count,
	long *surface_indices,
	unsigned long *surface_flags,
	short *triangles)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long surface_index_index = 0;
	long surface_index = 0;

	if (structure_bsp->surfaces.count > 0)
	{
		do
		{
			if (*surface_flags)
			{
				short bit_index;

				for (bit_index = 0;
					bit_index < LONG_BITS;
					bit_index++, surface_index++)
				{
					if (surface_index >= structure_bsp->surfaces.count)
					{
						break;
					}

					if (TEST_FLAG(*surface_flags, bit_index))
					{
						struct structure_surface *surface = TAG_BLOCK_GET_ELEMENT(
							&structure_bsp->surfaces,
							surface_index,
							struct structure_surface);

						match_assert(
							"c:\\halo\\SOURCE\\structures\\structure_render.c",
							421,
							surface_index_index>=0 && surface_index_index<surface_count);

						*surface_indices++ = surface_index;
						triangles[surface_index_index * NUMBER_OF_VERTICES_PER_TRIANGLE + 0] =
							surface->vertex_indices[0];
						triangles[surface_index_index * NUMBER_OF_VERTICES_PER_TRIANGLE + 1] =
							surface->vertex_indices[1];
						triangles[surface_index_index * NUMBER_OF_VERTICES_PER_TRIANGLE + 2] =
							surface->vertex_indices[2];
						surface_index_index++;
					}
				}
			}
			else
			{
				surface_index += LONG_BITS;
			}

			surface_flags++;
		}
		while (surface_index < structure_bsp->surfaces.count);
	}

	return;
}

/* port: the surface indices in ascending order, as qsort_4byte with
compare_surface_indices puts them, sorted by their bytes (a radix sort)
instead of by comparisons through a function: the sort took a twentieth of
the web build's frame */
static void structure_render_sort_surface_indices(
	long *surface_indices,
	long surface_count)
{
	static long *scratch = NULL;
	static long scratch_count = 0;
	unsigned long counts[256];
	unsigned long maximum = 0;
	long *source = surface_indices;
	long *destination;
	long index;
	short shift;

	for (index = 0; index < surface_count; index++)
	{
		if (surface_indices[index] < 0)
			break;
		if ((unsigned long)surface_indices[index] > maximum)
			maximum = (unsigned long)surface_indices[index];
	}
	if (index < surface_count || surface_count <= 32)
	{
		qsort_4byte(surface_indices, surface_count, compare_surface_indices);
		return;
	}
	if (scratch_count < surface_count)
	{
		long *grown = (long *)realloc(scratch, surface_count * sizeof(long));

		if (!grown)
		{
			qsort_4byte(surface_indices, surface_count, compare_surface_indices);
			return;
		}
		scratch = grown;
		scratch_count = surface_count;
	}
	destination = scratch;
	for (shift = 0; shift < 32 && (maximum >> shift); shift += 8)
	{
		unsigned long total = 0;
		long *swap;

		memset(counts, 0, sizeof(counts));
		for (index = 0; index < surface_count; index++)
			counts[((unsigned long)source[index] >> shift) & 0xff]++;
		for (index = 0; index < 256; index++)
		{
			unsigned long bucket = counts[index];

			counts[index] = total;
			total += bucket;
		}
		for (index = 0; index < surface_count; index++)
			destination[counts[((unsigned long)source[index] >> shift) & 0xff]++] = source[index];
		swap = source;
		source = destination;
		destination = swap;
	}
	if (source != surface_indices)
		memcpy(surface_indices, source, surface_count * sizeof(long));

	return;
}

static void structure_render_dynamic_triangles_from_indices(
	long surface_count,
	long *surface_indices,
	short *triangles)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long surface_index_index;

	structure_render_sort_surface_indices(surface_indices, surface_count); /* port: (not qsort_4byte) */

	for (surface_index_index = 0;
		surface_index_index < surface_count;
		surface_index_index++)
	{
		struct structure_surface *surface = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->surfaces,
			*surface_indices,
			struct structure_surface);

		triangles[0] = surface->vertex_indices[0];
		triangles[1] = surface->vertex_indices[1];
		triangles[2] = surface->vertex_indices[2];

		surface_indices++;
		triangles += NUMBER_OF_VERTICES_PER_TRIANGLE;
	}

	return;
}

#ifdef HALO_DREAMCAST
/* port: the visible surfaces' indices from their bits, as
structure_render_dynamic_triangles_from_bitvector lists them, without their
triangles: those are written as a draw reads them (below) */
static void structure_render_surface_indices_from_bitvector(
	long surface_count,
	long *surface_indices,
	unsigned long const *surface_flags)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long surface_index_index = 0;
	long surface_index;

	for (surface_index = 0; surface_index < structure_bsp->surfaces.count; surface_index += LONG_BITS, surface_flags++)
	{
		unsigned long bits = *surface_flags;
		short bit_index;

		for (bit_index = 0; bits && surface_index + bit_index < structure_bsp->surfaces.count; bit_index++, bits >>= 1)
		{
			/* (a byte of no surfaces passed at once) */
			while (!(bits & 0xFF))
			{
				bits >>= 8;
				bit_index += 8;
			}
			if (surface_index + bit_index >= structure_bsp->surfaces.count)
			{
				break;
			}
			if (bits & 1)
			{
				match_assert(
					"c:\\halo\\SOURCE\\structures\\structure_render.c",
					421,
					surface_index_index>=0 && surface_index_index<surface_count);
				surface_indices[surface_index_index++] = surface_index + bit_index;
			}
		}
	}
}

#ifdef DC_PREPARATION_BUILT
/* port: phase N7 (DC_AB_PREPARATION_LISTS): the same list as
structure_render_surface_indices_from_bitvector, a word of bits at a time:
a word of none passed, a word of all 32 written as a run (a cluster's
surfaces are mostly neighbours), the rest a nibble at a time from a table,
its four candidates written and the cursor moved by the nibble's count
(the last word's bits past the bsp's surfaces masked off). The array is
render's, MAXIMUM_RENDERED_ENVIRONMENT_SURFACES long: within 4 of
surface_count the slow walk finishes, so nothing is written past it */
static void structure_render_surface_indices_from_words(
	long surface_count,
	long *surface_indices,
	unsigned long const *surface_flags)
{
	static unsigned char const nibble_offsets[16][4] =
	{
		{ 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 1, 0, 0, 0 }, { 0, 1, 0, 0 },
		{ 2, 0, 0, 0 }, { 0, 2, 0, 0 }, { 1, 2, 0, 0 }, { 0, 1, 2, 0 },
		{ 3, 0, 0, 0 }, { 0, 3, 0, 0 }, { 1, 3, 0, 0 }, { 0, 1, 3, 0 },
		{ 2, 3, 0, 0 }, { 0, 2, 3, 0 }, { 1, 2, 3, 0 }, { 0, 1, 2, 3 },
	};
	static unsigned char const nibble_counts[16] = { 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4 };
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long bsp_surface_count = structure_bsp->surfaces.count;
	long word_count = (bsp_surface_count + LONG_BITS - 1) / LONG_BITS;
	long *cursor = surface_indices;
	long *fast_end = surface_indices + surface_count - 4;
	long word_index;

	for (word_index = 0; word_index < word_count; word_index++)
	{
		unsigned long bits = surface_flags[word_index];
		long base = word_index * LONG_BITS;

		if (!bits)
			continue;
		if (base + LONG_BITS > bsp_surface_count)
			bits &= (1UL << (bsp_surface_count - base)) - 1;
		if (bits == 0xFFFFFFFFUL && cursor + LONG_BITS <= surface_indices + surface_count)
		{
			long index;

			for (index = 0; index < LONG_BITS; index += 4, cursor += 4)
			{
				cursor[0] = base + index;
				cursor[1] = base + index + 1;
				cursor[2] = base + index + 2;
				cursor[3] = base + index + 3;
			}
			continue;
		}
		for (; bits; bits >>= 4, base += 4)
		{
			unsigned long nibble = bits & 15;

			if (!nibble)
				continue;
			if (cursor > fast_end)
			{
				/* (near the end: one at a time) */
				short bit_index;

				for (bit_index = 0; bit_index < 4; bit_index++)
				{
					if (nibble & (1UL << bit_index))
					{
						match_assert(
							"c:\\halo\\SOURCE\\structures\\structure_render.c",
							421,
							cursor < surface_indices + surface_count);
						*cursor++ = base + bit_index;
					}
				}
				continue;
			}
			cursor[0] = base + nibble_offsets[nibble][0];
			cursor[1] = base + nibble_offsets[nibble][1];
			cursor[2] = base + nibble_offsets[nibble][2];
			cursor[3] = base + nibble_offsets[nibble][3];
			cursor += nibble_counts[nibble];
		}
	}
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_render.c",
		421,
		cursor == surface_indices + surface_count);
}
#endif

#if (defined(HALO_DC_SURFACE_DECODE_LAZY) || defined(HALO_DC_PROBE_BKL)) && defined(STRUCTURE_SWEEPS_BUILT)
/* port: phase BKL (NFR-1's surface list decode, an internal note Deferred; build.py
--surface-decode-lazy, off): the list render.environment_surface_indices, made from the visibility bits in every view's
structure_render_preprocess (0.46 ms a frame at the Blood Gulch 4-view fight, the model's), is read by the view's sweep made
from it (the runs' counts), by structure_render_environment_triangles_fill when a device draw reads the triangles, and by the
passes' own walk when the sweep is not used. The runs' counts are the bits' counts: structure_sweep_make_bits makes the
same runs from the bit words (a material's visible surfaces counted in its range), and the list is made where a reader
asks (structure_render_surface_indices_ensure), from the same bits (the view's, unchanged until its draws are done). Exact:
--surface-decode-lazy-check makes the list at once and the runs both ways, and compares them */
#ifdef HALO_DC_PROBE_BKL
#define SURFACE_DECODE_LAZY DC_BKL(DC_BKL_DECODE_LAZY)
#else
#define SURFACE_DECODE_LAZY 1
#endif
#define SURFACE_DECODE_LAZY_BUILT 1
static struct
{
	boolean pending;
	long count;
	unsigned long const *flags;
	/* (the cumulative count of visible surfaces before each word of the bits, made at the first fill of a view: the
	list's position of a surface, found by halving, without the list) */
	boolean prefix_valid;
	unsigned short prefix[BIT_VECTOR_SIZE_IN_LONGS(MAXIMUM_SURFACES_PER_STRUCTURE) + 1];
} surface_decode_lazy;

static void structure_render_surface_indices_decode(
	long surface_count,
	long *surface_indices,
	unsigned long const *surface_flags)
{
#ifdef DC_PREPARATION_BUILT
	if (DC_PREPARATION(DC_AB_PREPARATION_LISTS))
		structure_render_surface_indices_from_words(surface_count, surface_indices, surface_flags);
	else
#endif
	structure_render_surface_indices_from_bitvector(surface_count, surface_indices, surface_flags);
}

static void structure_render_surface_indices_ensure(void)
{
	if (surface_decode_lazy.pending)
	{
		surface_decode_lazy.pending = FALSE;
		structure_render_surface_indices_decode(surface_decode_lazy.count, render.environment_surface_indices,
			surface_decode_lazy.flags);
	}
}

/* (the SH-4 has no popcount instruction: the bits of a word counted in parallel) */
static inline long structure_surface_bits_popcount(
	unsigned long bits)
{
	bits = bits - ((bits >> 1) & 0x55555555UL);
	bits = (bits & 0x33333333UL) + ((bits >> 2) & 0x33333333UL);
	bits = (bits + (bits >> 4)) & 0x0F0F0F0FUL;
	return (long)((bits * 0x01010101UL) >> 24);
}

/* the visible surfaces with an index in [first, end) */
static long structure_surface_bits_count(
	unsigned long const *flags,
	long first,
	long end)
{
	long count = 0;
	long word = first >> 5;
	long last = (end - 1) >> 5;

	if (end <= first)
		return 0;
	for (; word <= last; word++)
	{
		unsigned long bits = flags[word];

		if (!bits)
			continue;
		if (word == (first >> 5))
			bits &= ~0UL << (first & 31);
		if (word == last && (end & 31))
			bits &= (1UL << (end & 31)) - 1;
		count += structure_surface_bits_popcount(bits);
	}
	return count;
}

/* whether any visible surface has an index in [first, end) */
static boolean structure_surface_bits_any(
	unsigned long const *flags,
	long first,
	long end)
{
	long word = first >> 5;
	long last = (end - 1) >> 5;

	if (end <= first)
		return FALSE;
	for (; word <= last; word++)
	{
		unsigned long bits = flags[word];

		if (!bits)
			continue;
		if (word == (first >> 5))
			bits &= ~0UL << (first & 31);
		if (word == last && (end & 31))
			bits &= (1UL << (end & 31)) - 1;
		if (bits)
			return TRUE;
	}
	return FALSE;
}

/* a range of the list's triangles written from the bits: the surfaces first .. first + count - 1 of the ascending list of
visible surfaces (render.environment_surface_flags), without the list. The word that holds the first found by halving the
cumulative counts, the rest taken lowest bit first; the same triangles as structure_render_environment_triangles_fill's */
static void structure_render_triangles_fill_from_bits(
	short *triangles,
	long first_triangle_index,
	long triangle_count)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	unsigned long const *flags = surface_decode_lazy.flags;
	long bsp_surface_count = structure_bsp->surfaces.count;
	long word_count = (bsp_surface_count + LONG_BITS - 1) / LONG_BITS;
	unsigned long tail_mask = (bsp_surface_count & (LONG_BITS - 1)) ? (1UL << (bsp_surface_count & (LONG_BITS - 1))) - 1 : ~0UL;
	long low, high, word;
	unsigned long bits;

	if (!surface_decode_lazy.prefix_valid)
	{
		long w;
		long total = 0;

		surface_decode_lazy.prefix[0] = 0;
		for (w = 0; w < word_count; w++)
		{
			unsigned long word_bits = flags[w];

			if (w == word_count - 1)
				word_bits &= tail_mask;
			if (word_bits)
				total += structure_surface_bits_popcount(word_bits);
			surface_decode_lazy.prefix[w + 1] = (unsigned short)total;
		}
		surface_decode_lazy.prefix_valid = TRUE;
	}
	low = 0;
	high = word_count;
	while (low < high)
	{
		long middle = (low + high) / 2;

		if ((long)surface_decode_lazy.prefix[middle + 1] <= first_triangle_index)
			low = middle + 1;
		else
			high = middle;
	}
	word = low;
	if (word >= word_count)
		return;
	bits = flags[word];
	if (word == word_count - 1)
		bits &= tail_mask;
	{
		long skip = first_triangle_index - (long)surface_decode_lazy.prefix[word];

		for (; skip > 0; skip--)
			bits &= bits - 1;
	}
	for (; triangle_count > 0; triangle_count--, triangles += NUMBER_OF_VERTICES_PER_TRIANGLE)
	{
		struct structure_surface *surface;
		long bit;

		while (!bits)
		{
			if (++word >= word_count)
				return;
			bits = flags[word];
			if (word == word_count - 1)
				bits &= tail_mask;
		}
		bit = __builtin_ctzl(bits);
		bits &= bits - 1;
		surface = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->surfaces,
			word * LONG_BITS + bit,
			struct structure_surface);
		triangles[0] = surface->vertex_indices[0];
		triangles[1] = surface->vertex_indices[1];
		triangles[2] = surface->vertex_indices[2];
	}
}
#endif

/* port: a range of the visible surfaces' triangles (render's
environment_surface_indices, which the frame keeps), written when a draw
through the device reads it: the native path draws the converter's
meshlets from the visibility bits and reads none of them, and copying all
of them each frame was the preparation's largest function (rasterizer
_xbox_draw_primitives.c, rasterizer_dynamic_triangles_fill_later) */
static void structure_render_environment_triangles_fill(
	short *triangles,
	long first_triangle_index,
	long triangle_count)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long const *surface_indices = render.environment_surface_indices + first_triangle_index;

#ifdef SURFACE_DECODE_LAZY_BUILT
	/* (--surface-decode-lazy: the list not made: the triangles from the bits; the check build has the list, and the two compared) */
	if (surface_decode_lazy.pending)
	{
		structure_render_triangles_fill_from_bits(triangles, first_triangle_index, triangle_count);
		return;
	}
#ifdef HALO_DC_SURFACE_DECODE_LAZY_CHECK
	if (surface_decode_lazy.flags == render.environment_surface_flags)
	{
		static unsigned long fills, differ;
		short *check = malloc(triangle_count * NUMBER_OF_VERTICES_PER_TRIANGLE * sizeof(short));
		long k;

		if (check)
		{
			long count = triangle_count;
			short *want = triangles;

			memset(check, 0xAA, triangle_count * NUMBER_OF_VERTICES_PER_TRIANGLE * sizeof(short));
			structure_render_triangles_fill_from_bits(check, first_triangle_index, triangle_count);
			for (k = 0; k < count; k++, surface_indices++, want += NUMBER_OF_VERTICES_PER_TRIANGLE)
			{
				struct structure_surface *surface = TAG_BLOCK_GET_ELEMENT(
					&structure_bsp->surfaces,
					*surface_indices,
					struct structure_surface);

				if (check[3 * k] != surface->vertex_indices[0] || check[3 * k + 1] != surface->vertex_indices[1] ||
					check[3 * k + 2] != surface->vertex_indices[2])
				{
					differ++;
					if (differ <= 8)
						printf("surface-decode-lazy: DIFFERENCE fill %lu triangle %ld of %ld\n", fills, k, count);
					break;
				}
			}
			free(check);
			surface_indices = render.environment_surface_indices + first_triangle_index;
		}
		fills++;
		if (!(fills & 511))
			printf("surface-decode-lazy: %lu fills compared, %lu differ\n", fills, differ);
	}
#endif
	structure_render_surface_indices_ensure();
#endif
	for (; triangle_count > 0; triangle_count--, triangles += NUMBER_OF_VERTICES_PER_TRIANGLE)
	{
		struct structure_surface *surface = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->surfaces,
			*surface_indices++,
			struct structure_surface);

		triangles[0] = surface->vertex_indices[0];
		triangles[1] = surface->vertex_indices[1];
		triangles[2] = surface->vertex_indices[2];
	}
}
#endif

static long structure_render_build_dynamic_triangles(
	long *surface_indices,
	long surface_count,
	unsigned long *surface_flags)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long dynamic_triangles_index = NONE;

#ifdef HALO_DREAMCAST
	/* port: the visible surfaces' buffer written as it is drawn (above) */
	if (surface_flags && surface_indices == render.environment_surface_indices && surface_count > 0)
	{
		dynamic_triangles_index = rasterizer_dynamic_triangles_new(surface_count);
		if (dynamic_triangles_index != NONE)
		{
			DC_PREP_BEGIN(lists_start); /* (phase N7's probe) */
#ifdef SURFACE_DECODE_LAZY_BUILT
			/* port: phase BKL (--surface-decode-lazy): the list made where a reader asks (structure_render_surface_indices_ensure),
			the sweep made from the bits; the check build makes it at once as well */
			surface_decode_lazy.pending = FALSE;
			surface_decode_lazy.prefix_valid = FALSE;
			surface_decode_lazy.flags = surface_flags;
			if (SURFACE_DECODE_LAZY && structure_sweeps() && surface_flags == render.environment_surface_flags)
			{
#ifdef HALO_DC_SURFACE_DECODE_LAZY_CHECK
				structure_render_surface_indices_decode(surface_count, surface_indices, surface_flags);
#else
				surface_decode_lazy.pending = TRUE;
				surface_decode_lazy.count = surface_count;
				surface_decode_lazy.flags = surface_flags;
#endif
			}
			else
				structure_render_surface_indices_decode(surface_count, surface_indices, surface_flags);
#else
#ifdef DC_PREPARATION_BUILT
			if (DC_PREPARATION(DC_AB_PREPARATION_LISTS))
				structure_render_surface_indices_from_words(surface_count, surface_indices, surface_flags);
			else
#endif
			structure_render_surface_indices_from_bitvector(surface_count, surface_indices, surface_flags);
#endif
			DC_PREP_END(DC_PREP_SURFACE_LISTS, lists_start);
			DC_PREP_COUNT(DC_PREP_SURFACES, surface_count);
			rasterizer_dynamic_triangles_fill_later(dynamic_triangles_index, structure_render_environment_triangles_fill);
		}
		else if (report_dynamic_structure_triangle_failure)
		{
			error(_error_silent, "unable to allocate dynamic structure triangles.");
			report_dynamic_structure_triangle_failure = FALSE;
		}
		return dynamic_triangles_index;
	}
#endif

	if (surface_count > 0)
	{
		dynamic_triangles_index = rasterizer_dynamic_triangles_new(surface_count);

		if (dynamic_triangles_index != NONE)
		{
			short *triangles = rasterizer_dynamic_triangles_lock(dynamic_triangles_index);

			match_assert(
				"c:\\halo\\SOURCE\\structures\\structure_render.c",
				486,
				triangles);

			if (surface_flags)
			{
				structure_render_dynamic_triangles_from_bitvector(
					surface_count,
					surface_indices,
					surface_flags,
					triangles);
			}
			else
			{
				structure_render_dynamic_triangles_from_indices(
					surface_count,
					surface_indices,
					triangles);
			}

			rasterizer_dynamic_triangles_unlock(dynamic_triangles_index);
		}
		else if (report_dynamic_structure_triangle_failure)
		{
			error(_error_silent, "unable to allocate dynamic structure triangles.");
			report_dynamic_structure_triangle_failure = FALSE;
		}
	}

	return dynamic_triangles_index;
}

#ifdef STRUCTURE_SWEEPS_BUILT
/* port: the view's runs recorded by structure_render_pass's walk (below),
without its draws */
static void structure_sweep_make(
	long *surface_indices,
	long surface_count)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long *surface_index_cursor = surface_indices;
	long *surface_index_end = surface_indices + surface_count;
	long first_triangle_index = 0;
	long run_count = 0;
	short lightmap_index;

	structure_sweep.state = _structure_sweep_overflow;
#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
	structure_sweep.empty_draws_known = FALSE;
#endif
	for (lightmap_index = 0;
		lightmap_index < structure_bsp->lightmaps.count;
		lightmap_index++)
	{
		struct structure_lightmap *lightmap;
		struct structure_material *last_material;
		struct bitmap_data *lightmap_bitmap;
		unsigned long lightmap_flag = _structure_sweep_lightmap_bit;
		short material_index;

		if (surface_index_cursor >= surface_index_end)
		{
			break;
		}

		lightmap = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->lightmaps,
			lightmap_index,
			struct structure_lightmap);
		last_material = TAG_BLOCK_GET_ELEMENT(
			&lightmap->materials,
			lightmap->materials.count - 1,
			struct structure_material);

		if (*surface_index_cursor >= last_material->first_surface_index + last_material->surface_count)
		{
			continue;
		}

		if (structure_bsp->lightmap_group.index == NONE)
		{
			lightmap_bitmap = NULL;
		}
		else
		{
			lightmap_bitmap = bitmap_group_try_and_get_bitmap(
				structure_bsp->lightmap_group.index,
				lightmap->bitmap_index);
		}

		for (material_index = 0;
			material_index < lightmap->materials.count;
			material_index++)
		{
			struct structure_material *material;
			struct shader *shader;
			struct structure_sweep_run *run;
			long *chunk_start;

			if (surface_index_cursor >= surface_index_end)
			{
				break;
			}

			material = TAG_BLOCK_GET_ELEMENT(
				&lightmap->materials,
				material_index,
				struct structure_material);

			if (*surface_index_cursor >= material->first_surface_index + material->surface_count)
			{
				continue;
			}

			chunk_start = surface_index_cursor;
			shader = shader_definition_get(material->shader.index);
			{
				long limit = material->first_surface_index + material->surface_count;
				long *low = surface_index_cursor + 1, *high = surface_index_end;

				while (low < high)
				{
					long *middle = low + (high - low) / 2;

					if (*middle < limit)
						low = middle + 1;
					else
						high = middle;
				}
				surface_index_cursor = low;
			}

			if (!(run = structure_sweep_run_new(run_count)))
			{
				return;
			}
			run_count++;
			run->material = material;
			run->shader = shader;
			run->lightmap_bitmap = lightmap_bitmap;
			run->first_triangle_index = (unsigned short)first_triangle_index;
			run->triangle_count = (unsigned short)(surface_index_cursor - chunk_start);
			run->flags = lightmap_flag |
				(breakable_surface_extant(material->breakable_surface_index) ? _structure_sweep_drawn_bit : 0) |
				(shader_type_is_transparent(shader->base.type) ? _structure_sweep_transparent_bit : 0);
			lightmap_flag = 0;
			first_triangle_index += run->triangle_count;
		}

		/* (a lightmap begun with no material's run: its begin and end alone) */
		if (lightmap_flag)
		{
			struct structure_sweep_run *run;

			if (!(run = structure_sweep_run_new(run_count)))
			{
				return;
			}
			run_count++;
			run->material = NULL;
			run->shader = NULL;
			run->lightmap_bitmap = lightmap_bitmap;
			run->first_triangle_index = 0;
			run->triangle_count = 0;
			run->flags = lightmap_flag;
		}
	}

	match_vassert(
		"c:\\halo\\SOURCE\\structures\\structure_render.c",
		599,
		surface_index_cursor >= surface_index_end,
		"there are more surfaces than materials that reference them, stupid.");

	structure_sweep.run_count = run_count;
	structure_sweep.state = _structure_sweep_made;
	return;
}

#ifdef SURFACE_DECODE_LAZY_BUILT
/* port: phase BKL (--surface-decode-lazy): structure_sweep_make's runs from the visibility bits, not the list. The walk is
the same: a material takes the visible surfaces from where the last took to the end of its range (none: no run), a lightmap
is begun where a visible surface lies from there to the end of its last material, and the walk ends where all are taken */
static void structure_sweep_make_bits(
	long surface_count,
	unsigned long const *flags)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long bsp_surface_count = structure_bsp->surfaces.count;
	long taken_end = 0; /* (every visible surface below this one is in a run) */
	long taken = 0;
	long first_triangle_index = 0;
	long run_count = 0;
	short lightmap_index;

	structure_sweep.state = _structure_sweep_overflow;
#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
	structure_sweep.empty_draws_known = FALSE;
#endif
	for (lightmap_index = 0;
		lightmap_index < structure_bsp->lightmaps.count;
		lightmap_index++)
	{
		struct structure_lightmap *lightmap;
		struct structure_material *last_material;
		struct bitmap_data *lightmap_bitmap;
		unsigned long lightmap_flag = _structure_sweep_lightmap_bit;
		short material_index;
		long last_end;

		if (taken >= surface_count)
		{
			break;
		}

		lightmap = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->lightmaps,
			lightmap_index,
			struct structure_lightmap);
		last_material = TAG_BLOCK_GET_ELEMENT(
			&lightmap->materials,
			lightmap->materials.count - 1,
			struct structure_material);
		last_end = last_material->first_surface_index + last_material->surface_count;
		if (last_end > bsp_surface_count)
			last_end = bsp_surface_count;

		if (!structure_surface_bits_any(flags, taken_end, last_end))
		{
			continue;
		}

		if (structure_bsp->lightmap_group.index == NONE)
		{
			lightmap_bitmap = NULL;
		}
		else
		{
			lightmap_bitmap = bitmap_group_try_and_get_bitmap(
				structure_bsp->lightmap_group.index,
				lightmap->bitmap_index);
		}

		for (material_index = 0;
			material_index < lightmap->materials.count;
			material_index++)
		{
			struct structure_material *material;
			struct shader *shader;
			struct structure_sweep_run *run;
			long material_end;
			long chunk;

			if (taken >= surface_count)
			{
				break;
			}

			material = TAG_BLOCK_GET_ELEMENT(
				&lightmap->materials,
				material_index,
				struct structure_material);
			material_end = material->first_surface_index + material->surface_count;
			if (material_end > bsp_surface_count)
				material_end = bsp_surface_count;

			chunk = structure_surface_bits_count(flags, taken_end, material_end);
			if (material_end > taken_end)
				taken_end = material_end;
			if (!chunk)
			{
				continue;
			}
			shader = shader_definition_get(material->shader.index);

			if (!(run = structure_sweep_run_new(run_count)))
			{
				return;
			}
			run_count++;
			run->material = material;
			run->shader = shader;
			run->lightmap_bitmap = lightmap_bitmap;
			run->first_triangle_index = (unsigned short)first_triangle_index;
			run->triangle_count = (unsigned short)chunk;
			run->flags = lightmap_flag |
				(breakable_surface_extant(material->breakable_surface_index) ? _structure_sweep_drawn_bit : 0) |
				(shader_type_is_transparent(shader->base.type) ? _structure_sweep_transparent_bit : 0);
			lightmap_flag = 0;
			taken += chunk;
			first_triangle_index += chunk;
		}

		/* (a lightmap begun with no material's run: its begin and end alone) */
		if (lightmap_flag)
		{
			struct structure_sweep_run *run;

			if (!(run = structure_sweep_run_new(run_count)))
			{
				return;
			}
			run_count++;
			run->material = NULL;
			run->shader = NULL;
			run->lightmap_bitmap = lightmap_bitmap;
			run->first_triangle_index = 0;
			run->triangle_count = 0;
			run->flags = lightmap_flag;
		}
	}

	structure_sweep.run_count = run_count;
	structure_sweep.state = _structure_sweep_made;
}
#endif

#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
/* port: the runs' empty draws in this pass (DC_NATIVE_EMPTY_*, by the
pass's draw), asked of the native path at the view's first such pass:
after its lightmap pass */
static unsigned long structure_sweep_skips(
	void (*draw_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffer))
{
	unsigned long skip;

	if (!structure_empty_draws() || !draw_triangles)
	{
		return 0;
	}
	if (draw_triangles == rasterizer_environment_diffuse_texture_draw)
	{
		skip = DC_NATIVE_EMPTY_DIFFUSE;
	}
	else if (draw_triangles == rasterizer_environment_reflection_lightmap_mask_draw)
	{
		skip = DC_NATIVE_EMPTY_MASK;
	}
	else if (draw_triangles == rasterizer_environment_fog_draw)
	{
		skip = dc_native_environment_fog_settled() ? DC_NATIVE_EMPTY_FOG : 0;
	}
	else if (draw_triangles == rasterizer_environment_reflection_draw)
	{
		skip = DC_NATIVE_EMPTY_REFLECTION;
	}
	else
	{
		return 0;
	}
	if (!structure_sweep.empty_draws_known)
	{
		long run_index;

		for (run_index = 0; run_index < structure_sweep.run_count; run_index++)
		{
			struct structure_sweep_run *run = &structure_sweep.runs[run_index];

			run->empty_draws = (run->flags & _structure_sweep_drawn_bit) &&
				!(run->flags & _structure_sweep_transparent_bit) ?
				dc_native_environment_empty_draws(run->shader, &run->material->vertices) : 0;
		}
		structure_sweep.empty_draws_known = TRUE;
	}
	return skip;
}

#ifdef HALO_DC_STRUCTURE_EMPTY_DRAWS_CHECK
/* port: (build.py --structure-empty-draws-check) each call left out made
anyway, to the native hook alone: it must return TRUE (the device's draw
not reached) and a reflection must not pass its early returns; the
differences told on the serial port ('emptycheck:' lines) */
static unsigned long structure_empty_check_skipped, structure_empty_check_wrong;

static void structure_empty_draw_check(
	struct structure_sweep_run const *run,
	unsigned long skip,
	void (*draw_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffer),
	long dynamic_triangles_index)
{
	struct vertex_buffer const *vertices = &run->material->vertices;
	unsigned long past = dc_native_reflections_past_early_outs;
	int done;

	(void)draw_triangles;
	(void)dynamic_triangles_index;
	switch (skip)
	{
	case DC_NATIVE_EMPTY_DIFFUSE: done = dc_native_environment_diffuse_texture_draw(vertices); break;
	case DC_NATIVE_EMPTY_MASK: done = dc_native_environment_reflection_mask_draw(vertices); break;
	case DC_NATIVE_EMPTY_FOG: done = dc_native_environment_fog_draw(run->shader, run->triangle_count, vertices); break;
	default:
		done = dc_native_environment_reflection_draw(run->shader, run->material->permutation_index, run->triangle_count,
			vertices) && dc_native_reflections_past_early_outs == past;
		break;
	}
	structure_empty_check_skipped++;
	if (!done)
	{
		structure_empty_check_wrong++;
		printf("emptycheck: wrong skip=%lu material=%p\n", skip, (void *)run->material);
	}
	if (structure_empty_check_skipped % 4000 == 0)
	{
		printf("emptycheck: skipped=%lu wrong=%lu\n", structure_empty_check_skipped, structure_empty_check_wrong);
	}
}
#endif
#endif

/* port: a pass from the view's runs: structure_render_pass's calls */
static void structure_sweep_pass(
	long dynamic_triangles_index,
	void (*begin_lightmap)(struct bitmap_data const *lightmap_bitmap),
	void (*draw_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffer),
	void (*end_lightmap)(void),
	void (*draw_transparent_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		struct bitmap_data const *lightmap,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffers,
		real_point3d const *centroid,
		real_plane3d const *plane,
		real_vector3d const *offset,
		void const *lighting,
		unsigned long geometry_flags))
{
	struct structure_sweep_run const *run = structure_sweep.runs;
	struct structure_sweep_run const *run_end = run + structure_sweep.run_count;
#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
	unsigned long skip = structure_sweep_skips(draw_triangles);
#endif

	for (; run < run_end; run++)
	{
		struct structure_material *material = run->material;

		if (run->flags & _structure_sweep_lightmap_bit)
		{
			if (run != structure_sweep.runs && end_lightmap)
			{
				end_lightmap();
			}
			if (begin_lightmap)
			{
				begin_lightmap(run->lightmap_bitmap);
			}
		}

		if (!(run->flags & _structure_sweep_drawn_bit))
		{
			continue;
		}

		if (!(run->flags & _structure_sweep_transparent_bit))
		{
#ifdef STRUCTURE_EMPTY_DRAWS_BUILT
			if (run->empty_draws & skip)
			{
#ifdef HALO_DC_STRUCTURE_EMPTY_DRAWS_CHECK
				structure_empty_draw_check(run, skip, draw_triangles, dynamic_triangles_index);
#endif
				continue;
			}
#endif
			if (draw_triangles)
			{
				draw_triangles(
					run->shader,
					material->permutation_index,
					dynamic_triangles_index,
					run->first_triangle_index,
					run->triangle_count,
					&material->vertices);
			}
		}
		else if (draw_transparent_triangles)
		{
			draw_transparent_triangles(
				run->shader,
				material->permutation_index,
				run->lightmap_bitmap,
				dynamic_triangles_index,
				run->first_triangle_index,
				run->triangle_count,
				&material->vertices,
				&material->centroid,
				TEST_FLAG(material->flags, _structure_material_coplanar_bit)
					? &material->plane
					: NULL,
				TEST_FLAG(material->flags, _structure_material_fog_plane_bit)
					? &structure_render_globals.fog_offset_vector
					: global_zero_vector3d,
				&material->lighting,
				0);
		}
	}

	if (structure_sweep.run_count && end_lightmap)
	{
		end_lightmap();
	}

	return;
}

#ifdef HALO_DC_STRUCTURE_SWEEPS_CHECK
/* port: (build.py --structure-sweeps-check) each pass's calls from the walk
and from the runs, hashed with their arguments, compared before the pass is
drawn from the runs; the differences told on the serial port ('sweepcheck:'
lines) */
static boolean structure_sweep_checking = FALSE;
static unsigned long structure_sweep_hash, structure_sweep_calls;
static unsigned long structure_sweep_check_passes, structure_sweep_check_wrong, structure_sweep_check_most;

static void structure_sweep_mix(
	unsigned long value)
{
	structure_sweep_hash = (structure_sweep_hash ^ value) * 16777619u;
}

static void structure_sweep_check_begin(
	struct bitmap_data const *lightmap_bitmap)
{
	structure_sweep_calls++;
	structure_sweep_mix(1);
	structure_sweep_mix((unsigned long)lightmap_bitmap);
}

static void structure_sweep_check_draw(
	struct shader const *shader,
	short shader_permutation_index,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer)
{
	structure_sweep_calls++;
	structure_sweep_mix(2);
	structure_sweep_mix((unsigned long)shader);
	structure_sweep_mix((unsigned long)shader_permutation_index);
	structure_sweep_mix((unsigned long)dynamic_triangle_buffer_index);
	structure_sweep_mix((unsigned long)first_triangle_index);
	structure_sweep_mix((unsigned long)triangle_count);
	structure_sweep_mix((unsigned long)vertex_buffer);
}

static void structure_sweep_check_end(
	void)
{
	structure_sweep_calls++;
	structure_sweep_mix(3);
}

static void structure_sweep_check_transparent(
	struct shader const *shader,
	short shader_permutation_index,
	struct bitmap_data const *lightmap,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffers,
	real_point3d const *centroid,
	real_plane3d const *plane,
	real_vector3d const *offset,
	void const *lighting,
	unsigned long geometry_flags)
{
	structure_sweep_calls++;
	structure_sweep_mix(4);
	structure_sweep_mix((unsigned long)shader);
	structure_sweep_mix((unsigned long)shader_permutation_index);
	structure_sweep_mix((unsigned long)lightmap);
	structure_sweep_mix((unsigned long)dynamic_triangle_buffer_index);
	structure_sweep_mix((unsigned long)first_triangle_index);
	structure_sweep_mix((unsigned long)triangle_count);
	structure_sweep_mix((unsigned long)vertex_buffers);
	structure_sweep_mix((unsigned long)centroid);
	structure_sweep_mix((unsigned long)plane);
	structure_sweep_mix((unsigned long)offset);
	structure_sweep_mix((unsigned long)lighting);
	structure_sweep_mix(geometry_flags);
}

static void structure_sweep_check(
	long *surface_indices,
	long surface_count,
	long dynamic_triangles_index,
	boolean begin,
	boolean draw,
	boolean end,
	boolean transparent)
{
	unsigned long walk_hash, walk_calls;

	structure_sweep_hash = 2166136261u;
	structure_sweep_calls = 0;
	structure_sweep_checking = TRUE;
	structure_render_pass(surface_indices, surface_count, dynamic_triangles_index,
		begin ? structure_sweep_check_begin : NULL, draw ? structure_sweep_check_draw : NULL,
		end ? structure_sweep_check_end : NULL, transparent ? structure_sweep_check_transparent : NULL);
	structure_sweep_checking = FALSE;
	walk_hash = structure_sweep_hash;
	walk_calls = structure_sweep_calls;

	structure_sweep_hash = 2166136261u;
	structure_sweep_calls = 0;
	structure_sweep_pass(dynamic_triangles_index,
		begin ? structure_sweep_check_begin : NULL, draw ? structure_sweep_check_draw : NULL,
		end ? structure_sweep_check_end : NULL, transparent ? structure_sweep_check_transparent : NULL);

	structure_sweep_check_passes++;
	if ((unsigned long)structure_sweep.run_count > structure_sweep_check_most)
	{
		structure_sweep_check_most = structure_sweep.run_count;
	}
	if (walk_hash != structure_sweep_hash || walk_calls != structure_sweep_calls)
	{
		structure_sweep_check_wrong++;
		printf("sweepcheck: wrong pass=%lu walk calls=%lu runs calls=%lu runs=%ld\n", structure_sweep_check_passes,
			walk_calls, structure_sweep_calls, structure_sweep.run_count);
	}
	if (structure_sweep_check_passes % 1200 == 0)
	{
		printf("sweepcheck: passes=%lu wrong=%lu runs=%ld most=%lu room=%ld\n", structure_sweep_check_passes,
			structure_sweep_check_wrong, structure_sweep.run_count, structure_sweep_check_most,
			structure_sweep.run_room);
	}
}
#define STRUCTURE_SWEEP_CHECKING structure_sweep_checking
#else
#define STRUCTURE_SWEEP_CHECKING FALSE
#endif
#endif

static void structure_render_pass(
	long *surface_indices,
	long surface_count,
	long dynamic_triangles_index,
	void (*begin_lightmap)(struct bitmap_data const *lightmap_bitmap),
	void (*draw_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffer),
	void (*end_lightmap)(void),
	void (*draw_transparent_triangles)(
		struct shader const *shader,
		short shader_permutation_index,
		struct bitmap_data const *lightmap,
		long dynamic_triangle_buffer_index,
		long first_triangle_index,
		long triangle_count,
		struct vertex_buffer const *vertex_buffers,
		real_point3d const *centroid,
		real_plane3d const *plane,
		real_vector3d const *offset,
		void const *lighting,
		unsigned long geometry_flags))
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	long *surface_index_cursor = surface_indices;
	long *surface_index_end = surface_indices + surface_count;
	long first_triangle_index = 0;
	short lightmap_index;

#ifdef STRUCTURE_SWEEPS_BUILT
	/* port: the environment's surfaces drawn from the view's runs */
	if (structure_sweeps() && !STRUCTURE_SWEEP_CHECKING &&
		surface_indices == render.environment_surface_indices &&
		surface_count == render.environment_surface_count &&
		dynamic_triangles_index == structure_render_globals.environment_triangles_index)
	{
		if (structure_sweep.state == _structure_sweep_none)
		{
#ifdef SURFACE_DECODE_LAZY_BUILT
			if (SURFACE_DECODE_LAZY)
			{
				structure_sweep_make_bits(surface_count, render.environment_surface_flags);
#ifdef HALO_DC_SURFACE_DECODE_LAZY_CHECK
				/* (--surface-decode-lazy-check: the list was made at once; the runs made from it as well and compared) */
				{
					static unsigned long checked, differ;
					struct structure_sweep_run *bits_runs = NULL;
					long bits_count = structure_sweep.run_count, bits_state = structure_sweep.state;
					boolean wrong = FALSE;

					if (bits_state == _structure_sweep_made && bits_count > 0)
					{
						bits_runs = malloc(bits_count * sizeof(*bits_runs));
						if (bits_runs)
							memcpy(bits_runs, structure_sweep.runs, bits_count * sizeof(*bits_runs));
					}
					structure_sweep_make(surface_indices, surface_count);
					if (structure_sweep.state != bits_state || structure_sweep.run_count != bits_count)
						wrong = TRUE;
					else if (bits_runs)
					{
						long k;

						for (k = 0; k < bits_count; k++)
						{
							struct structure_sweep_run const *x = &bits_runs[k], *y = &structure_sweep.runs[k];

							if (x->material != y->material || x->shader != y->shader || x->lightmap_bitmap != y->lightmap_bitmap ||
								x->first_triangle_index != y->first_triangle_index || x->triangle_count != y->triangle_count ||
								x->flags != y->flags)
								wrong = TRUE;
						}
					}
					if (bits_runs)
						free(bits_runs);
					checked++;
					if (wrong)
					{
						differ++;
						if (differ <= 8)
							printf("surface-decode-lazy: DIFFERENCE view %lu (%ld runs, %ld surfaces)\n", checked, bits_count,
								surface_count);
					}
					if (!(checked & 511))
						printf("surface-decode-lazy: %lu views compared, %lu differ\n", checked, differ);
				}
#endif
			}
			else
#endif
			structure_sweep_make(surface_indices, surface_count);
		}
		if (structure_sweep.state == _structure_sweep_made)
		{
#ifdef HALO_DC_STRUCTURE_SWEEPS_CHECK
			structure_sweep_check(surface_indices, surface_count, dynamic_triangles_index, begin_lightmap != NULL,
				draw_triangles != NULL, end_lightmap != NULL, draw_transparent_triangles != NULL);
#endif
			structure_sweep_pass(dynamic_triangles_index, begin_lightmap, draw_triangles, end_lightmap,
				draw_transparent_triangles);
			return;
		}
	}
#endif
#ifdef SURFACE_DECODE_LAZY_BUILT
	if (surface_indices == render.environment_surface_indices)
		structure_render_surface_indices_ensure();
#endif

	for (lightmap_index = 0;
		lightmap_index < structure_bsp->lightmaps.count;
		lightmap_index++)
	{
		struct structure_lightmap *lightmap;
		struct structure_material *last_material;
		struct bitmap_data *lightmap_bitmap;
		short material_index;

		if (surface_index_cursor >= surface_index_end)
		{
			break;
		}

		lightmap = TAG_BLOCK_GET_ELEMENT(
			&structure_bsp->lightmaps,
			lightmap_index,
			struct structure_lightmap);
		last_material = TAG_BLOCK_GET_ELEMENT(
			&lightmap->materials,
			lightmap->materials.count - 1,
			struct structure_material);

		if (*surface_index_cursor >= last_material->first_surface_index + last_material->surface_count)
		{
			continue;
		}

		if (structure_bsp->lightmap_group.index == NONE)
		{
			lightmap_bitmap = NULL;
		}
		else
		{
			lightmap_bitmap = bitmap_group_try_and_get_bitmap(
				structure_bsp->lightmap_group.index,
				lightmap->bitmap_index);
		}

		if (begin_lightmap)
		{
			begin_lightmap(lightmap_bitmap);
		}

		for (material_index = 0;
			material_index < lightmap->materials.count;
			material_index++)
		{
			struct structure_material *material;
			struct shader *shader;
			long *chunk_start;
			long chunk_count;

			if (surface_index_cursor >= surface_index_end)
			{
				break;
			}

			material = TAG_BLOCK_GET_ELEMENT(
				&lightmap->materials,
				material_index,
				struct structure_material);

			if (*surface_index_cursor >= material->first_surface_index + material->surface_count)
			{
				continue;
			}

			chunk_start = surface_index_cursor;
			shader = shader_definition_get(material->shader.index);

#ifdef HALO_DREAMCAST
			/* port: the material's last visible surface found by halving (the
			indices are in order, from the visibility bits): the walk one
			surface at a time, for every material of every pass, was the
			structure line's largest piece of code on Blood Gulch */
			{
				long limit = material->first_surface_index + material->surface_count;
				long *low = surface_index_cursor + 1, *high = surface_index_end;

				while (low < high)
				{
					long *middle = low + (high - low) / 2;

					if (*middle < limit)
						low = middle + 1;
					else
						high = middle;
				}
				surface_index_cursor = low;
			}
#else
			do
			{
				surface_index_cursor++;
			}
			while (surface_index_cursor < surface_index_end
				&& *surface_index_cursor < material->first_surface_index + material->surface_count);
#endif

			chunk_count = surface_index_cursor - chunk_start;

			if (breakable_surface_extant(material->breakable_surface_index))
			{
				if (!shader_type_is_transparent(shader->base.type))
				{
					if (draw_triangles)
					{
						draw_triangles(
							shader,
							material->permutation_index,
							dynamic_triangles_index,
							first_triangle_index,
							chunk_count,
							&material->vertices);
					}
				}
				else if (draw_transparent_triangles)
				{
					draw_transparent_triangles(
						shader,
						material->permutation_index,
						lightmap_bitmap,
						dynamic_triangles_index,
						first_triangle_index,
						chunk_count,
						&material->vertices,
						&material->centroid,
						TEST_FLAG(material->flags, _structure_material_coplanar_bit)
							? &material->plane
							: NULL,
						TEST_FLAG(material->flags, _structure_material_fog_plane_bit)
							? &structure_render_globals.fog_offset_vector
							: global_zero_vector3d,
						&material->lighting,
						0);
				}
			}

			first_triangle_index += chunk_count;
		}

		if (end_lightmap)
		{
			end_lightmap();
		}
	}

	match_vassert(
		"c:\\halo\\SOURCE\\structures\\structure_render.c",
		599,
		surface_index_cursor >= surface_index_end,
		"there are more surfaces than materials that reference them, stupid.");

	return;
}

/* ---------- public code */

void structure_render_preprocess(
	void)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();

	profile_enter(render_structure_build_triangle_arrays_section);

	structure_render_globals.environment_triangles_index =
		structure_render_build_dynamic_triangles(
			render.environment_surface_indices,
			render.environment_surface_count,
			render.environment_surface_flags);

	profile_exit(render_structure_build_triangle_arrays_section);

	structure_render_globals.environment_geometry_valid =
		structure_render_globals.environment_triangles_index != NONE;
#ifdef STRUCTURE_SWEEPS_BUILT
	structure_sweep.state = _structure_sweep_none; /* port: (the view's runs made again) */
#endif

	if (debug_leaf_index >= 0 && debug_leaf_index < structure_bsp->leaf_map.leaves.count)
	{
		render_debug_leaf_portals(&structure_bsp->leaf_map, debug_leaf_index);
	}

	if (debug_leaf_portal_index >= 0 && debug_leaf_portal_index < structure_bsp->leaf_map.portals.count)
	{
		render_debug_leaf_portal(&structure_bsp->leaf_map, debug_leaf_portal_index);
	}

	if (debug_leaf_portals)
	{
		long portal_designator_index;

		for (portal_designator_index = 0;
			portal_designator_index < structure_bsp->leaf_map.portals.count;
			portal_designator_index++)
		{
			struct leaf_portal *portal = TAG_BLOCK_GET_ELEMENT(
				&structure_bsp->leaf_map.portals,
				portal_designator_index,
				struct leaf_portal);

			render_debug_leaf_portal(&structure_bsp->leaf_map, portal_designator_index);
		}
	}

	structure_render_globals.fog_offset_valid = FALSE;
	structure_render_globals.fog_offset_vector = *global_zero_vector3d;

	return;
}

void structure_render_lightmaps(
	void)
{
	profile_enter(render_structure_lightmaps_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		short saved_lightmap_mode = rasterizer_globals.lightmap_mode;

		if (global_structure_bsp_get()->lightmap_group.index == NONE
			&& !rasterizer_globals.lightmap_mode)
		{
			rasterizer_globals.lightmap_mode = _rasterizer_lightmap_mode_no_lightmap;
		}

		rasterizer_environment_lightmaps_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			rasterizer_environment_lightmap_begin,
			rasterizer_environment_lightmap_draw,
			rasterizer_environment_lightmap_end,
			NULL);

		rasterizer_environment_lightmaps_end();

		rasterizer_globals.lightmap_mode = saved_lightmap_mode;
	}

	profile_exit(render_structure_lightmaps_section);

	return;
}

void structure_render_diffuse_texture(
	void)
{
	profile_enter(render_structure_diffuse_textures_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_diffuse_textures_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_diffuse_texture_draw,
			NULL,
			NULL);

		rasterizer_environment_diffuse_textures_end();
	}

	profile_exit(render_structure_diffuse_textures_section);

	return;
}

void structure_render_specular_lightmaps(
	void)
{
#if defined(HALO_DC_SPECULAR_SKIP) || defined(HALO_DC_SPECULAR_SKIP_AB)
	/* port: SL (build.py --specular-skip): not called where the device would
	leave every draw of it out (dc_xbox_native.c), so its vertex buffers are
	not read back (dc_geometry_device_data) */
	if (dc_native_structure_specular_left_out())
		return;
#endif
#ifdef HALO_DC_SPECULAR_SKIP_CHECK
	dc_native_specular_checking = TRUE; /* port: (--specular-skip-check) */
#endif
	if (structure_render_globals.environment_geometry_valid)
	{
		short saved_lightmap_mode = rasterizer_globals.lightmap_mode;

		if (global_structure_bsp_get()->lightmap_group.index == NONE
			&& !rasterizer_globals.lightmap_mode)
		{
			rasterizer_globals.lightmap_mode = _rasterizer_lightmap_mode_no_lightmap;
		}

		rasterizer_environment_specular_lightmaps_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			rasterizer_environment_specular_lightmap_begin,
			rasterizer_environment_specular_lightmap_draw,
			rasterizer_environment_specular_lightmap_end,
			NULL);

		rasterizer_environment_specular_lightmaps_end();

		rasterizer_globals.lightmap_mode = saved_lightmap_mode;
	}

#ifdef HALO_DC_SPECULAR_SKIP_CHECK
	dc_native_specular_checking = FALSE; /* port: (--specular-skip-check) */
	dc_native_specular_check_end();
#endif
	return;
}

void structure_render_reflection_lightmap_masks(
	void)
{
	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_reflection_lightmap_masks_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			rasterizer_environment_reflection_lightmap_mask_begin,
			rasterizer_environment_reflection_lightmap_mask_draw,
			rasterizer_environment_reflection_lightmap_mask_end,
			NULL);

		rasterizer_environment_reflection_lightmap_masks_end();
	}

	return;
}

void structure_render_reflection_mirrors(
	void)
{
	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_reflection_mirrors_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_reflection_mirror_draw,
			NULL,
			NULL);

		rasterizer_environment_reflection_mirrors_end();
	}

	return;
}

void structure_render_reflections(
	void)
{
	profile_enter(render_structure_reflections_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_reflections_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_reflection_draw,
			NULL,
			NULL);

		rasterizer_environment_reflections_end();
	}

	profile_exit(render_structure_reflections_section);

	return;
}

#ifdef HALO_DC_PROBE_N165_TG
/* PROBE (phase N165, an internal note; never a play build): the structure's transparent
groups at a frozen spawn, one left out at a time. Each frame's submits are numbered in order; from frame N165_TG_START
(counted here) each phase of N165_TG_HOLD frames leaves out submit (phase - 1), phase 0 none, and prints "halo: gallery:
tK (" as it begins (bench.py's gallery scene copies the screenshot); the frame before the first phase prints each submit
(view, triangles, shader, centroid, distance from the view's eye) */
#include <math.h>
#include <stdio.h>
#define N165_TG_START 900
#define N165_TG_HOLD 240
#define N165_TG_PHASES 48
/* (Carousel's spawn: 17 of the 23 submits change no pixel; 3, 7, 12-15 are seen) */
#define N165_TG_HIDDEN 0x7F0F77u
static long n165_tg_frame = -1, n165_tg_frames, n165_tg_ordinal;

static void n165_tg_submit(
	struct shader const *shader,
	short shader_permutation_index,
	struct bitmap_data const *lightmap,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffers,
	real_point3d const *centroid,
	real_plane3d const *plane,
	real_vector3d const *offset,
	void const *lighting,
	unsigned long geometry_flags)
{
	long phase = n165_tg_frames >= N165_TG_START ? (n165_tg_frames - N165_TG_START) / N165_TG_HOLD : -1;
	long ordinal = n165_tg_ordinal++;

#ifndef HALO_DC_PROBE_N165_AB /* (no prints in the console's A/B: a print over dcload stalls its frame) */
	if (n165_tg_frames == N165_TG_START - 1 && centroid)
	{
		real dx = centroid->x - render.camera.position.x, dy = centroid->y - render.camera.position.y,
			dz = centroid->z - render.camera.position.z;

		printf("halo: n165 tg: %ld view %d triangles %ld shader %p centroid %.2f %.2f %.2f distance %.2f\n", ordinal,
			render.window_index, triangle_count, (void const *)shader, centroid->x, centroid->y, centroid->z,
			sqrtf(dx * dx + dy * dy + dz * dz));
	}
#endif
#ifdef HALO_DC_PROBE_N165_AB
	/* (the console's bound: in the A/B windows that set bit 0, the submits the Flycast gallery found hidden at Carousel's
	4-view CTF spawn left out; a measuring device for one scene, never a candidate) */
	{
		extern unsigned int dc_n165_flags;

		(void)phase;
		if ((dc_n165_flags & 1u) && ordinal < 32 && (N165_TG_HIDDEN >> ordinal & 1u))
			return;
	}
#else
	if (phase >= 1 && phase < N165_TG_PHASES && ordinal == phase - 1)
		return;
#endif
	rasterizer_environment_transparent_geometry_submit(shader, shader_permutation_index, lightmap,
		dynamic_triangle_buffer_index, first_triangle_index, triangle_count, vertex_buffers, centroid, plane, offset,
		lighting, geometry_flags);
}
#endif

void structure_render_transparent_geometry(
	void)
{
	profile_enter(render_structure_transparent_geometry_section);

#ifdef HALO_DC_PROBE_N165_TG
	if (render.frame_index != n165_tg_frame)
	{
		long phase;

		n165_tg_frame = render.frame_index;
#ifndef HALO_DC_PROBE_N165_AB /* (no prints in the console's A/B: a print over dcload stalls its frame) */
		if (n165_tg_frames == N165_TG_START - 1)
			printf("halo: n165 tg: %ld submits a frame\n", n165_tg_ordinal);
#endif
		n165_tg_frames++;
		n165_tg_ordinal = 0;
		phase = n165_tg_frames >= N165_TG_START ? (n165_tg_frames - N165_TG_START) / N165_TG_HOLD : -1;
#ifndef HALO_DC_PROBE_N165_AB
		if (phase >= 0 && phase < N165_TG_PHASES && (n165_tg_frames - N165_TG_START) % N165_TG_HOLD == 0)
			printf("halo: gallery: t%ld (frame %ld)\n", phase, n165_tg_frames);
#else
		(void)phase;
#endif
	}
#endif
	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_transparent_geometry_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			NULL,
			NULL,
#ifdef HALO_DC_PROBE_N165_TG
			n165_tg_submit);
#else
			rasterizer_environment_transparent_geometry_submit);
#endif

		rasterizer_environment_transparent_geometry_end();
	}

	profile_exit(render_structure_transparent_geometry_section);

	return;
}

void structure_render_fog(
	void)
{
	profile_enter(render_structure_fog_section);

	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_fog_begin();

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_fog_draw,
			NULL,
			NULL);

		rasterizer_environment_fog_end();
	}

	profile_exit(render_structure_fog_section);

	return;
}

void structure_render_fog_screen(
	void)
{
	if (structure_render_globals.environment_geometry_valid)
	{
		rasterizer_environment_fog_screen_begin(FALSE);

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_fog_screen_draw,
			NULL,
			NULL);

		rasterizer_environment_fog_screen_end();

		rasterizer_environment_fog_screen_begin(TRUE);

		structure_render_pass(
			render.environment_surface_indices,
			render.environment_surface_count,
			structure_render_globals.environment_triangles_index,
			NULL,
			rasterizer_environment_fog_screen_draw,
			NULL,
			NULL);

		rasterizer_environment_fog_screen_end();
	}

	return;
}

/* port: (small-wins step 18, build.py --lights-skip; N43 find E) the dynamic lights' passes on
the structure (a muzzle flash, an explosion lights the room): the Dreamcast sends nothing for
them (the project plan D10: the diffuse light's program 49 and the specular light's are left out, dc_xbox_native.c),
but the game built each light's surfaces, sorted them, made its dynamic triangles and walked the
pass first: 4.5 ms in a frame at 4 views with one lit light in a view (Carousel's fight). Skipped:
the whole light's pass, begin to end. */
#ifdef HALO_DC_LIGHTS_SKIP_CHECK
/* --lights-skip-check: the passes made in full, the bytes they gave the TA counted (a pass that sends
something is not skippable); counts on the serial port */
unsigned long dc_pvr_bytes_made(void);
static unsigned long lights_skip_passes, lights_skip_sent;
static void lights_skip_check(
	unsigned long before,
	char const *kind)
{
	unsigned long after = dc_pvr_bytes_made();

	lights_skip_passes++;
	if (after != before)
	{
		lights_skip_sent++;
		if (lights_skip_sent <= 10)
			printf("halo: lights skip check: a %s light's pass gave the TA %lu bytes\n", kind, after - before);
	}
	if (lights_skip_passes % 200 == 0)
		printf("halo: lights skip check: %lu passes, %lu sent something\n", lights_skip_passes, lights_skip_sent);
}
#endif
#if defined(HALO_DC_SMALL_WINS_5_AB)
#define lights_skip() (DC_AB3(DC_AB3_LIGHTS_SKIP) != 0)
#elif defined(HALO_DC_LIGHTS_SKIP)
#define lights_skip() TRUE
#else
#define lights_skip() FALSE
#endif

void structure_render_specular_light(
	long rasterizer_light_index,
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	short cluster_count,
	short *cluster_indices)
{
#if defined(HALO_DREAMCAST) && (defined(HALO_DC_LIGHTS_SKIP) || defined(HALO_DC_SMALL_WINS_5_AB))
	if (lights_skip())
	{
#ifdef HALO_DC_LIGHTS_SKIP_BEGIN
		rasterizer_environment_specular_light_begin(rasterizer_light_index);
		rasterizer_environment_specular_light_end();
#endif
		return;
	}
#endif
#ifdef HALO_DC_LIGHTS_SKIP_CHECK
	unsigned long lights_check_before = dc_pvr_bytes_made();
#endif
	long surface_indices[MAXIMUM_LOCALLY_RENDERED_SURFACES];
	long *environment_surface_indices = surface_indices;
	long environment_surface_count;
	long environment_triangles_index;

	profile_enter(render_structure_specular_lights_section);

	if (cluster_indices)
	{
		environment_surface_count = structure_visibility_build_surfaces(
			surface_indices,
			MAXIMUM_LOCALLY_RENDERED_SURFACES,
			bounding_sphere_center,
			bounding_sphere_radius,
			NULL,
			0,
			NULL,
			cluster_count,
			cluster_indices);
		environment_triangles_index = structure_render_build_dynamic_triangles(
			surface_indices,
			environment_surface_count,
			NULL);
	}
	else
	{
		environment_triangles_index = structure_render_globals.environment_triangles_index;
		environment_surface_count = render.environment_surface_count;
		environment_surface_indices = render.environment_surface_indices;
	}

	if (environment_triangles_index != NONE)
	{
		profile_enter(render_structure_specular_lights_draw_section);

		rasterizer_environment_specular_light_begin(rasterizer_light_index);

		structure_render_pass(
			environment_surface_indices,
			environment_surface_count,
			environment_triangles_index,
			NULL,
			rasterizer_environment_specular_light_draw,
			NULL,
			NULL);

		rasterizer_environment_specular_light_end();

		if (cluster_indices)
		{
			rasterizer_dynamic_triangles_delete(environment_triangles_index);
		}

		profile_exit(render_structure_specular_lights_draw_section);
	}

	profile_exit(render_structure_specular_lights_section);
#ifdef HALO_DC_LIGHTS_SKIP_CHECK
	lights_skip_check(lights_check_before, "specular");
#endif

	return;
}

void structure_render_diffuse_light(
	long rasterizer_light_index,
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	short cluster_count,
	short *cluster_indices)
{
#if defined(HALO_DREAMCAST) && (defined(HALO_DC_LIGHTS_SKIP) || defined(HALO_DC_SMALL_WINS_5_AB))
	if (lights_skip())
	{
#ifdef HALO_DC_LIGHTS_SKIP_BEGIN
		rasterizer_environment_diffuse_light_begin(rasterizer_light_index);
		rasterizer_environment_diffuse_light_end();
#endif
		return;
	}
#endif
#ifdef HALO_DC_LIGHTS_SKIP_CHECK
	unsigned long lights_check_before = dc_pvr_bytes_made();
#endif
	long surface_indices[MAXIMUM_LOCALLY_RENDERED_SURFACES];
	long *environment_surface_indices = surface_indices;
	long environment_surface_count;
	long environment_triangles_index;

	profile_enter(render_structure_diffuse_lights_section);

	if (cluster_indices)
	{
		environment_surface_count = structure_visibility_build_surfaces(
			surface_indices,
			MAXIMUM_LOCALLY_RENDERED_SURFACES,
			bounding_sphere_center,
			bounding_sphere_radius,
			NULL,
			0,
			NULL,
			cluster_count,
			cluster_indices);
		environment_triangles_index = structure_render_build_dynamic_triangles(
			surface_indices,
			environment_surface_count,
			NULL);
	}
	else
	{
		environment_triangles_index = structure_render_globals.environment_triangles_index;
		environment_surface_count = render.environment_surface_count;
		environment_surface_indices = render.environment_surface_indices;
	}

	if (environment_triangles_index != NONE)
	{
		profile_enter(render_structure_diffuse_lights_draw_section);

		rasterizer_environment_diffuse_light_begin(rasterizer_light_index);

		structure_render_pass(
			environment_surface_indices,
			environment_surface_count,
			environment_triangles_index,
			NULL,
			rasterizer_environment_diffuse_light_draw,
			NULL,
			NULL);

		if (cluster_indices)
		{
			rasterizer_dynamic_triangles_delete(environment_triangles_index);
		}

		rasterizer_environment_diffuse_light_end();

		profile_exit(render_structure_diffuse_lights_draw_section);
	}

	profile_exit(render_structure_diffuse_lights_section);
#ifdef HALO_DC_LIGHTS_SKIP_CHECK
	lights_skip_check(lights_check_before, "diffuse");
#endif

	return;
}

void structure_render_shadow(
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	real_rectangle3d const *bounding_box,
	short bounding_surface_count,
	real_plane3d const *bounding_surfaces)
{
	long surface_indices[MAXIMUM_LOCALLY_RENDERED_SURFACES];
	long surface_count;
	long dynamic_triangles_index;

	profile_enter(render_structure_shadows_section);

	surface_count = structure_visibility_build_surfaces(
		surface_indices,
		MAXIMUM_LOCALLY_RENDERED_SURFACES,
		bounding_sphere_center,
		bounding_sphere_radius,
		bounding_box,
		bounding_surface_count,
		bounding_surfaces,
		0,
		NULL);
#ifdef HALO_DC_FAR_VERSIONS
	/* port: (phase BAE) the shadow on the far versions the view draws */
	surface_count = structure_far_versions_shadow(surface_indices, surface_count, MAXIMUM_LOCALLY_RENDERED_SURFACES,
		bounding_box);
#endif

	dynamic_triangles_index = structure_render_build_dynamic_triangles(
		surface_indices,
		surface_count,
		NULL);

	if (dynamic_triangles_index != NONE)
	{
		profile_enter(render_structure_shadows_draw_section);

		structure_render_pass(
			surface_indices,
			surface_count,
			dynamic_triangles_index,
			NULL,
			rasterizer_environment_shadow_draw,
			NULL,
			NULL);

		rasterizer_dynamic_triangles_delete(dynamic_triangles_index);

		profile_exit(render_structure_shadows_draw_section);
	}

	profile_exit(render_structure_shadows_section);

	return;
}

#ifdef HALO_DREAMCAST
void structure_render_sweeps_forget(
	void)
{
#ifdef STRUCTURE_SWEEPS_BUILT
	if (structure_sweep.runs)
	{
		free(structure_sweep.runs); /* (the game's free takes no NULL) */
	}
	structure_sweep.runs = NULL;
	structure_sweep.run_room = 0;
	structure_sweep.run_count = 0;
	structure_sweep.state = _structure_sweep_none;
#endif
	return;
}
#endif
