/*
RASTERIZER_XBOX_DECALS.C

symbols in this file:
0014A5F0 01b0:
	_D3DDevice_SetRenderState (0000)
0014A7A0 0050:
	_D3DDevice_SetTextureStageState (0000)
0014A7F0 0120:
	_rasterizer_decal_vertices_purge_proc (0000)
0014A910 0090:
	_rasterizer_decal_vertices_locked_proc (0000)
0014A9A0 0040:
	__rasterizer_decals_update_function_pointers (0000)
0014A9E0 0220:
	_IDirect3DDevice8_SetRenderState@12 (0000)
0014AC00 0010:
	__rasterizer_decals_initialize_for_new_map (0000)
0014AC10 0040:
	__rasterizer_decals_dispose_from_old_map (0000)
0014AC50 0040:
	__rasterizer_decals_flush (0000)
0014AC90 0010:
	_rasterizer_decal_vertices_begin_update (0000)
0014ACA0 0010:
	_rasterizer_decal_vertices_end_update (0000)
0014ACB0 0070:
	__rasterizer_decal_vertices_new (0000)
0014AD20 0060:
	_IDirect3DDevice8_SetTextureStageState@16 (0000)
0014AD80 0030:
	_IDirect3DDevice8_DrawPrimitive@16 (0000)
0014ADB0 0070:
	__rasterizer_decal_vertices_delete (0000)
0014AE20 0010:
	_IDirect3DDevice8_SetStreamSource@16 (0000)
0014AE30 0070:
	__rasterizer_decals_end (0000)
0014AEA0 0020:
	_IDirect3DDevice8_SetVertexData4ub@24 (0000)
0014AEC0 0010:
	_D3DVertexBuffer_Unlock@4 (0000)
0014AED0 0010:
	_IDirect3DVertexBuffer8_Release@4 (0000)
0014AEE0 0010:
	_IDirect3DVertexBuffer8_Register@8 (0000)
0014AEF0 0020:
	_IDirect3DVertexBuffer8_Lock@20 (0000)
0014AF10 0010:
	_IDirect3DVertexBuffer8_Unlock@4 (0000)
0014AF20 0110:
	__rasterizer_decals_initialize (0000)
0014B030 00b0:
	__rasterizer_decals_dispose (0000)
0014B0E0 00d0:
	__rasterizer_decal_vertices_lock (0000)
0014B1B0 0010:
	__rasterizer_decal_vertices_unlock (0000)
0014B1C0 02d0:
	__rasterizer_decals_begin (0000)
0014B490 0350:
	__rasterizer_decals_draw (0000)
0028DD18 0058:
	_D3DPRIMITIVETOVERTEXCOUNT (0000)
0028DD70 0012:
	??_C@_0BC@JENGFNKJ@decal_index?$CB?$DNNONE?$AA@ (0000)
0028DD88 005d:
	??_C@_0FN@KMDPMKOA@?$CD?$CD?$CD?5ERROR?5decals?3?5deleting?5perma@ (0000)
0028DDE8 005a:
	??_C@_0FK@BJHCLOEJ@?$CD?$CD?$CD?5ERROR?5decals?3?5deleting?5locke@ (0000)
0028DE44 000f:
	??_C@_0P@MKLHCCBN@decal_index?$CB?$DN0?$AA@ (0000)
0028DE54 000c:
	??_C@_0M@LJKLFPHM@decal_index?$AA@ (0000)
0028DE60 0029:
	??_C@_0CJ@FLPDNPAK@lruv_has_locked_proc?$CIlocal_verte@ (0000)
0028DE8C 0038:
	??_C@_0DI@DFPBIFJA@c?3?2halo?2SOURCE?2rasterizer?2xbox?2r@ (0000)
0028DEC4 0013:
	??_C@_0BD@GMDLIMJM@local_vertex_cache?$AA@ (0000)
0028DED8 002a:
	??_C@_0CK@DKKOCKIP@cache_size?$CFsizeof?$CIstruct?5decal_v@ (0000)
0028DF04 0027:
	??_C@_0CH@FLDEKCGM@cache_size?$DOsizeof?$CIstruct?5decal_v@ (0000)
0028DF2C 0012:
	??_C@_0BC@NONEJICN@cache_index?$CB?$DNNONE?$AA@ (0000)
0028DF40 0013:
	??_C@_0BD@NBMEPDOH@decal?5vertex?5cache?$AA@ (0000)
0028DF54 001e:
	??_C@_0BO@OHOOIFNI@local_d3d_vertex_buffer?9?$DOData?$AA@ (0000)
0028DF74 000f:
	??_C@_0P@PKAEFIHO@decal?5vertices?$AA@ (0000)
0028DF84 0018:
	??_C@_0BI@PCGDDGMG@local_d3d_vertex_buffer?$AA@ (0000)
0028DF9C 0032:
	??_C@_0DC@BMDAFKAI@vertex_data_offset?$CFsizeof?$CIstruct@ (0000)
0028DFD0 0022:
	??_C@_0CC@GHCFEIDO@intensity?$DM?$DNPIXEL32_COMPONENT_MAS@ (0000)
0028DFF4 0031:
	??_C@_0DB@GLODBMEM@?$CD?$CD?$CD?5ERROR?5unsupported?5framebuffe@ (0000)
0030CEF4 0004:
	_last_decal_index_queried_by_lruv_cache (0000)
0045E8E8 0002:
	_local_layer (0000)
0045E8EC 0004:
	_rasterizer_decal_cached_bitmap_group_index (0000)
0045E8F0 0002:
	_rasterizer_decal_cached_bitmap_index (0000)
0045E8F4 0002:
	_local_framebuffer_blend_function (0000)
0045E8F8 0004:
	_local_d3d_vertex_buffer (0000)
0045E8FC 0004:
	_local_vertex_cache (0000)
0045E900 0001:
	_locked_decal_reported (0000)
0045E901 0001:
	_permanent_decal_reported (0000)
0045E902 0001:
	_local_filthy_decal_fog_hack_enabled (0000)
*/

/* ---------- headers */

#include "cseries/cseries.h"
#include "cseries/errors.h"
#include "effects/decal_definitions.h"
#include "effects/decals.h"
#include "math/integer_math.h"
#include "memory/data.h"
#include "memory/lruv_cache.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_console_vars.h"
/* The XDK's stock D3DINLINE (static __forceinline) definitions supply both the
 * inline expansions used below and the out-of-line wrapper bodies January
 * retains in this object. Do not redefine D3DINLINE, take a wrapper's address
 * or hand-write a wrapper body: any of those changes the emitted ABI. */
#include <xtl.h>
#include "rasterizer/xbox/rasterizer_xbox.h"
#include "rasterizer/xbox/rasterizer_xbox_pixel_shader.h"
#include "saved games/game_state.h"

/* ---------- constants */

enum
{
	NUMBER_OF_DECAL_LAYERS = 5
};

enum
{
	_decal_layer_primary = 0,
	_decal_layer_secondary,
	_decal_layer_light,
	_decal_layer_alpha_tested,
	_decal_layer_water
};

enum
{
	_decal_locked_bit,
	_decal_permanent_bit
};

enum
{
	_shader_framebuffer_blend_function_alpha_blend = 0,
	_shader_framebuffer_blend_function_multiply,
	_shader_framebuffer_blend_function_double_multiply,
	_shader_framebuffer_blend_function_add,
	_shader_framebuffer_blend_function_reverse_subtract,
	_shader_framebuffer_blend_function_min,
	_shader_framebuffer_blend_function_max,
	_shader_framebuffer_blend_function_alpha_multiply_add,
	NUMBER_OF_SHADER_FRAMEBUFFER_BLEND_FUNCTIONS
};

enum
{
	_rasterizer_drawing_mode_normal = 0
};

enum
{
	_rasterizer_statistics_mode_geometry = 2
};

enum
{
	PIXEL32_COMPONENT_MASK = 0xff
};

enum
{
	RASTERIZER_STENCIL_MODE_REJECT = 2,
	RASTERIZER_STENCIL_MODE_WRITE_ALPHA_TESTED_DECAL = 4
};

enum
{
	MAXIMUM_DECALS_PER_MAP = HALO_PORT_MAXIMUM_DECALS, /* port: (halo_port_capacity.h; 2048 outside the campaign's pools, phase CM2) */
	DECAL_VERTEX_CACHE_PAGE_SIZE_BITS = 6,
	DECAL_VERTEX_CACHE_PAGE_COUNT = 2560,
	DECAL_VERTEX_CACHE_SIZE = DECAL_VERTEX_CACHE_PAGE_COUNT << DECAL_VERTEX_CACHE_PAGE_SIZE_BITS
};

/* ---------- macros */

#define DECAL_GET(index) ((struct decal_datum *)datum_get(global_decal_data, (index)))

/* ---------- structures */

struct decal_vertex
{
	real_point3d position;
	unsigned long texcoord;
};

struct decal_datum
{
	short identifier;
	unsigned short flags;
	short cluster_index;
	short layer;
	real_point3d position;
	long creation_time;
	byte sequence_index;
	byte unused_was_frames_remaining;
	byte sprite_index;
	byte bitmap_index;
	real lifetime;
	real decay_time;
	pixel32 color;
	byte intensity;
	byte unused;
	short quad_count;
	long definition_index;
	long previous_decal_index;
	long next_decal_index;
};

typedef char verify_decal_datum_size[
	sizeof(struct decal_datum) == 0x38 ? 1 : -1];

/* Only the fields the rasterizer touches are recovered; the complete decal
   tag definition is not yet authenticated. */
struct decal_shader_definition
{
	byte reserved0000[4];
	short framebuffer_blend_function;
	byte reserved0006[0x16];
	struct tag_reference map;
};

struct decal_definition
{
	byte reserved0000[0xbc];
	struct decal_shader_definition shader;
};

typedef char verify_decal_definition_framebuffer_blend_function_offset[
	offsetof(
		struct decal_definition,
		shader.framebuffer_blend_function) == 0xc0 ? 1 : -1];
typedef char verify_decal_definition_map_index_offset[
	offsetof(
		struct decal_definition,
		shader.map.index) == 0xe4 ? 1 : -1];

/* ---------- prototypes */

static void rasterizer_decal_vertices_purge_proc(
	long decal_index);
static boolean rasterizer_decal_vertices_locked_proc(
	long decal_index);

/* ---------- globals */

extern struct data_array *global_decal_data;
extern D3DDevice *global_d3d_device;
static short local_layer = 0;
static long rasterizer_decal_cached_bitmap_group_index = 0;
static short rasterizer_decal_cached_bitmap_index = 0;
static short local_framebuffer_blend_function = 0;
static D3DVertexBuffer *local_d3d_vertex_buffer = NULL;
static struct lruv_cache *local_vertex_cache = NULL;
static boolean locked_decal_reported = FALSE;
static boolean permanent_decal_reported = FALSE;
static boolean local_filthy_decal_fog_hack_enabled = FALSE;
extern struct pixel_shader_definition pixel_shader;

static long last_decal_index_queried_by_lruv_cache = NONE;

/* port: the decals drawn one after another with the same blend function and
bitmap are one draw, a list of their quads with each decal's color in its
vertices, instead of a draw each. A long fight leaves hundreds of decals in
view, and a draw is a call into the browser on the web and work for the
driver everywhere; on the Xbox each was a few words of push buffer. The
vertices are the decal's own (position, then its texture coordinates as the
declaration's normalized shorts), given as immediate data. */
#define DECAL_BATCH_MAXIMUM_DECALS 256
static struct
{
	struct decal_vertex const *vertices;
	short vertex_count;
	byte color[4];
} decal_batch[DECAL_BATCH_MAXIMUM_DECALS];
static short decal_batch_count = 0;

/* port: a layer begun (_rasterizer_decals_begin) whose state is not yet set
(--decals-lazy): set at its first decal */
static boolean decals_state_pending = FALSE;
#ifdef HALO_DC_EFFECTS_CENSUS
#include "dc_effects_census.h" /* port: PROBE (phase N40), the decals' draw counted */
#endif
#if defined(HALO_DC_SMALL_KERNELS_AB)
#include "dc_bench.h"
#define decals_lazy() (DC_AB2(DC_AB2_DECALS_LAZY) != 0)
#else
#define decals_lazy() TRUE
#endif

/* port: phase N42 (build.py --native-decals): a decal's corners measured once at its birth, and a layer's
decals of a cluster kept in the order they are drawn in, made again when the
cluster's list changes; a view walks the list natively (dc_decals.c), a decal
that cannot show in it never touching the device's state */
#if defined(HALO_DC_NATIVE_DECALS) || defined(HALO_DC_NATIVE_DECALS_AB) || defined(HALO_DC_NATIVE_DECALS_CHECK)
#include "dc_bench.h"
#include "dc_decals.h"
#ifdef HALO_DC_HV_DECALS
#include "dc_hv.h"
#endif
#define RETAINED_DECALS_BUILT 1
typedef char verify_decal_datum_flags_offset[offsetof(struct decal_datum, flags) == DC_DECAL_DATUM_FLAGS ? 1 : -1];
typedef char verify_decal_datum_color_offset[offsetof(struct decal_datum, color) == DC_DECAL_DATUM_COLOR ? 1 : -1];
typedef char verify_decal_datum_intensity_offset[
	offsetof(struct decal_datum, intensity) == DC_DECAL_DATUM_INTENSITY ? 1 : -1];
typedef char verify_decal_datum_quad_count_offset[
	offsetof(struct decal_datum, quad_count) == DC_DECAL_DATUM_QUADS ? 1 : -1];
typedef char verify_decal_vertex_size[sizeof(struct decal_vertex) == DC_DECAL_VERTEX_BYTES ? 1 : -1];
#if defined(HALO_DC_NATIVE_DECALS_AB)
#define decals_retained() (DC_AB3(DC_AB3_NATIVE_DECALS) != 0)
#else
#define decals_retained() TRUE
#endif
#endif

static void rasterizer_decals_draw_batch(void);

/* port: the order the decals of a cluster are drawn in. Where it makes no
difference (a run of decals whose blend functions commute: they do not
write depth, and multiplying, adding, the least or the most of the
framebuffer and them comes to the same in any order, but for rounding in
the last bit), they go by their
blend function and bitmap, so that more of them share a batch
(decal_batch): a definition's decals pick among its bitmaps at random. */
static long decal_draw_order[MAXIMUM_DECALS_PER_MAP];
static unsigned long decal_draw_keys[MAXIMUM_DECALS_PER_MAP];
static long decal_sort_scratch[MAXIMUM_DECALS_PER_MAP];
static unsigned long decal_sort_scratch_keys[MAXIMUM_DECALS_PER_MAP];

static boolean rasterizer_decal_blend_function_commutes(
	short framebuffer_blend_function)
{
	return framebuffer_blend_function == _shader_framebuffer_blend_function_multiply ||
		framebuffer_blend_function == _shader_framebuffer_blend_function_add ||
		framebuffer_blend_function == _shader_framebuffer_blend_function_min ||
		framebuffer_blend_function == _shader_framebuffer_blend_function_max ||
		framebuffer_blend_function == _shader_framebuffer_blend_function_reverse_subtract;
}

/* sorts first to last (exclusive) of decal_draw_order by decal_draw_keys,
keeping the order of equal keys (a merge sort) */
static void rasterizer_decals_sort_run(
	long first,
	long last)
{
	long width, start;

	for (width = 1; width < last - first; width *= 2)
	{
		for (start = first; start < last; start += 2 * width)
		{
			long middle = MIN(start + width, last);
			long end = MIN(start + 2 * width, last);
			long left = start, right = middle, out = start;

			while (left < middle || right < end)
			{
				long from = right < end && (left >= middle || decal_draw_keys[right] < decal_draw_keys[left]) ?
					right++ : left++;

				decal_sort_scratch[out] = decal_draw_order[from];
				decal_sort_scratch_keys[out] = decal_draw_keys[from];
				out++;
			}
		}
		csmemcpy(&decal_draw_order[first], &decal_sort_scratch[first], (last - first) * sizeof(long));
		csmemcpy(&decal_draw_keys[first], &decal_sort_scratch_keys[first], (last - first) * sizeof(unsigned long));
	}

	return;
}

/* the cluster's decals of the layer in the order they are drawn, into
decal_draw_order; their count */
static long rasterizer_decals_draw_order(
	short cluster_index)
{
	long count = 0, first, decal_index;

	for (decal_index = decal_get_first_decal_index(cluster_index, local_layer);
		decal_index != NONE && count < MAXIMUM_DECALS_PER_MAP;
		decal_index = DECAL_GET(decal_index)->next_decal_index)
	{
		struct decal_datum *decal = DECAL_GET(decal_index);
		struct decal_definition *definition = decal_definition_get(decal->definition_index);
		short framebuffer_blend_function = definition->shader.framebuffer_blend_function;

		decal_draw_order[count] = decal_index;
		decal_draw_keys[count] = rasterizer_decal_blend_function_commutes(framebuffer_blend_function) &&
			local_layer != _decal_layer_alpha_tested ?
			((unsigned long)(framebuffer_blend_function & 0xF) << 28) |
				((unsigned long)(definition->shader.map.index & 0xFFFFF) << 8) |
				(decal->bitmap_index & 0xFF) :
			0xFFFFFFFF;
		count++;
	}
	for (first = 0; first < count; )
	{
		long last = first;

		while (last < count && decal_draw_keys[last] != 0xFFFFFFFF)
			last++;
		if (last - first > 1)
			rasterizer_decals_sort_run(first, last);
		first = last + 1;
	}

	return count;
}

/* ---------- public code */

void rasterizer_decal_vertices_end_update(
	void)
{
	return;
}

void *_rasterizer_decal_vertices_lock(
	long cache_index,
	long cache_size)
{
	byte *vertex_data = NULL;
	unsigned long vertex_data_offset;

	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		217,
		cache_index!=NONE);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		218,
		local_vertex_cache);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		219,
		global_d3d_device);
	vertex_data_offset = (unsigned long)lruv_block_get_address(
		local_vertex_cache,
		cache_index);
	rasterizer_globals.current_lock_operation = _rasterizer_lock_decal_vertices;
	IDirect3DVertexBuffer8_Lock(
		local_d3d_vertex_buffer,
		vertex_data_offset,
		cache_size,
		&vertex_data,
		D3DLOCK_READONLY);
	rasterizer_globals.current_lock_operation = _rasterizer_lock_none;

	return vertex_data;
}

void _rasterizer_decal_vertices_unlock(
	void)
{
	IDirect3DVertexBuffer8_Unlock(local_d3d_vertex_buffer);

	return;
}

#ifdef RETAINED_DECALS_BUILT
/* port: a decal's corners are written (decals.c, before it unlocks them): its
record (dc_decals.c) */
#ifdef HALO_DC_PROBE_HITCH
/* port: PROBE (phase WH): rasterizer_decal_record's time, inclusive (dc_bench.c's hitch, slot 16) */
unsigned long long halo_dc_probe_part_begin(int slot);
void halo_dc_probe_part_end(int slot, unsigned long long start);
static void rasterizer_decal_record_untimed(long decal_index, void const *vertices);
void rasterizer_decal_record(long decal_index, void const *vertices)
{
	unsigned long long probe_t = halo_dc_probe_part_begin(16);

	rasterizer_decal_record_untimed(decal_index, vertices);
	halo_dc_probe_part_end(16, probe_t);
}
#define rasterizer_decal_record rasterizer_decal_record_untimed
#endif
void rasterizer_decal_record(
	long decal_index,
	void const *vertices)
{
	struct decal_datum *decal = DECAL_GET(decal_index);
	struct decal_definition *definition = decal_definition_get(decal->definition_index);

	dc_decals_birth(
		decal_index,
		decal,
		(unsigned long)lruv_block_get_address(local_vertex_cache, decal_index),
		definition->shader.map.index,
		definition->shader.framebuffer_blend_function,
		decal->bitmap_index,
		vertices,
		4 * decal->quad_count);
#ifdef HALO_DC_HV_DECALS
	/* port: (phase HV4's C3a) the structure meshlets the decal lies on, noted for the views' sets */
	dc_hv_decal_born(decal_index, dc_decal_records[decal_index & 0xFFFF].center, dc_decal_records[decal_index & 0xFFFF].radius);
#endif

	return;
}
#ifdef HALO_DC_PROBE_HITCH
#undef rasterizer_decal_record
#endif
#endif

#ifdef HALO_DC_HV_DECAL_QUEUE
void dc_hv_decals_idle(void); /* port: dc_hv.h's */
void dc_hv_decals_reset(void);
#endif

void _rasterizer_decals_initialize_for_new_map(
	void)
{
	return;
}

void _rasterizer_decals_dispose_from_old_map(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		131,
		local_vertex_cache);
	decals_unlock(TRUE);
#ifdef HALO_DC_HV_DECAL_QUEUE
	dc_hv_decals_reset();
#endif
	lruv_flush(local_vertex_cache);

	return;
}

void rasterizer_decal_vertices_begin_update(
	void)
{
	lruv_idle(local_vertex_cache);
#ifdef HALO_DC_HV_DECAL_QUEUE
	/* port: (phase DH's HVD (b)) the frame's queued decal births made */
	dc_hv_decals_idle();
#endif

	return;
}

void _rasterizer_decals_update_function_pointers(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		116,
		local_vertex_cache);
	lruv_update_function_pointers(
		local_vertex_cache,
		rasterizer_decal_vertices_purge_proc,
		rasterizer_decal_vertices_locked_proc);

	return;
}

void _rasterizer_decals_initialize(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		89,
		global_d3d_device);
	local_d3d_vertex_buffer = match_malloc(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		91,
		sizeof(D3DVertexBuffer));
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		92,
		local_d3d_vertex_buffer);
	local_d3d_vertex_buffer->Common = 1;
	local_d3d_vertex_buffer->Data = (unsigned long)game_state_gpu_malloc(
		"decal vertices",
		NULL,
		DECAL_VERTEX_CACHE_SIZE);
	local_d3d_vertex_buffer->Lock = 0;
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		96,
		local_d3d_vertex_buffer->Data);
	IDirect3DVertexBuffer8_Register(
		local_d3d_vertex_buffer,
		NULL);
	local_vertex_cache = game_state_lruv_cache_new(
		"decal vertex cache",
		DECAL_VERTEX_CACHE_PAGE_COUNT,
		DECAL_VERTEX_CACHE_PAGE_SIZE_BITS,
		MAXIMUM_DECALS_PER_MAP,
		rasterizer_decal_vertices_purge_proc,
		rasterizer_decal_vertices_locked_proc);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		106,
		local_vertex_cache);
#ifdef HALO_DC_LRUV_GAPS
	/* port: (phase DH's LRV) the cache's free spans kept, 256 at the most (more: the walk) */
	lruv_gap_index_enable(
		local_vertex_cache,
		game_state_malloc("decal vertex gaps", "lruv gaps", lruv_gap_index_allocation_size(256)),
		256);
#endif

	return;
}

void _rasterizer_decals_dispose(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		0x99,
		local_vertex_cache);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		0x9A,
		local_d3d_vertex_buffer);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		0x9B,
		global_d3d_device);
	if (local_d3d_vertex_buffer)
	{
		IDirect3DVertexBuffer8_Release(local_d3d_vertex_buffer);
		local_d3d_vertex_buffer = NULL;
	}
	lruv_delete(local_vertex_cache);

	return;
}

long _rasterizer_decal_vertices_new(
	long cache_size)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		204,
		cache_size>sizeof(struct decal_vertex));
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		205,
		cache_size%sizeof(struct decal_vertex)==0);

	return lruv_block_new(local_vertex_cache, cache_size);
}

void _rasterizer_decal_vertices_delete(
	long cache_index)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		0x106,
		cache_index!=NONE);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		0x107,
		local_vertex_cache);
	lruv_block_delete(local_vertex_cache, cache_index);

	return;
}

static void rasterizer_decals_set_up(short layer);

void _rasterizer_decals_begin(
	short layer)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		283,
		global_d3d_device);

	{
		short decal_layer_profiles[NUMBER_OF_DECAL_LAYERS] =
		{
			_rasterizer_profile_environment_decals_primary,
			_rasterizer_profile_environment_decals_secondary,
			_rasterizer_profile_environment_decals_light,
			_rasterizer_profile_environment_decals_alpha_tested,
			_rasterizer_profile_environment_decals_water
		};

		if (layer >= 0 && layer < NUMBER_OF_DECAL_LAYERS)
			rasterizer_profile_begin(decal_layer_profiles[layer]);
	}

	local_layer = layer;
	decals_state_pending = FALSE;
	if (rasterizer_debug_options.drawing_mode != _rasterizer_drawing_mode_normal)
		return;
	if (!rasterizer_debug_options.draw_environment_decals)
		return;

	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		307,
		layer>=0 && layer<NUMBER_OF_DECAL_LAYERS);
#if defined(HALO_DC_DECALS_LAZY) || defined(HALO_DC_SMALL_KERNELS_AB)
	/* port: the device's state for the decals is set where the first of
	them is drawn (rasterizer_decals_set_up in _rasterizer_decals_draw):
	most layers of most views have none, and set-up and end were 0.46 and
	0.03 ms of the 4-view frame (build.py --decals-lazy) */
	if (decals_lazy())
	{
		decals_state_pending = TRUE;
		return;
	}
#endif
	rasterizer_decals_set_up(layer);
}

/* port: the device's state for a layer's decals, which _rasterizer_decals_begin
set (now where the first decal is drawn, with --decals-lazy) */
static void rasterizer_decals_set_up(
	short layer)
{
	local_framebuffer_blend_function = NONE;
	rasterizer_decal_cached_bitmap_index = NONE;
	rasterizer_decal_cached_bitmap_group_index = NONE;
	local_filthy_decal_fog_hack_enabled = FALSE;
	rasterizer_set_texture(0, 0, 1, NONE, 0);
	IDirect3DDevice8_SetTextureStageState(
		global_d3d_device,
		0,
		D3DTSS_ADDRESSU,
		D3DTADDRESS_CLAMP);
	IDirect3DDevice8_SetTextureStageState(
		global_d3d_device,
		0,
		D3DTSS_ADDRESSV,
		D3DTADDRESS_CLAMP);
	IDirect3DDevice8_SetTextureStageState(
		global_d3d_device,
		0,
		D3DTSS_MAGFILTER,
		D3DTEXF_LINEAR);
	IDirect3DDevice8_SetTextureStageState(
		global_d3d_device,
		0,
		D3DTSS_MINFILTER,
		D3DTEXF_LINEAR);
	IDirect3DDevice8_SetTextureStageState(
		global_d3d_device,
		0,
		D3DTSS_MIPFILTER,
		D3DTEXF_LINEAR);
	IDirect3DDevice8_SetRenderState(
		global_d3d_device,
		D3DRS_CULLMODE,
		D3DCULL_CCW);
	IDirect3DDevice8_SetRenderState(
		global_d3d_device,
		D3DRS_ALPHABLENDENABLE,
		TRUE);
	IDirect3DDevice8_SetRenderState(
		global_d3d_device,
		D3DRS_ZENABLE,
		TRUE);
	IDirect3DDevice8_SetRenderState(
		global_d3d_device,
		D3DRS_ZWRITEENABLE,
		FALSE);
	IDirect3DDevice8_SetRenderState(
		global_d3d_device,
		D3DRS_ZFUNC,
		D3DCMP_LESSEQUAL);
	IDirect3DDevice8_SetRenderState(
		global_d3d_device,
		D3DRS_ZBIAS,
		rasterizer_debug_options.zbias);
	if (layer == _decal_layer_alpha_tested)
	{
		IDirect3DDevice8_SetRenderState(
			global_d3d_device,
			D3DRS_ALPHATESTENABLE,
			TRUE);
		IDirect3DDevice8_SetRenderState(
			global_d3d_device,
			D3DRS_ALPHAREF,
			0x7f);
		rasterizer_set_stencil_mode(RASTERIZER_STENCIL_MODE_WRITE_ALPHA_TESTED_DECAL);
	}
	else
	{
		if (rasterizer_debug_options.filthy_decal_fog_hack_enabled &&
			global_window_parameters.fog.atmospheric_maximum_density == 1.0f)
			local_filthy_decal_fog_hack_enabled = TRUE;
		if (local_filthy_decal_fog_hack_enabled)
		{
			IDirect3DDevice8_SetRenderState(
				global_d3d_device,
				D3DRS_ALPHATESTENABLE,
				TRUE);
			IDirect3DDevice8_SetRenderState(
				global_d3d_device,
				D3DRS_ALPHAREF,
				0);
		}
		else
		{
			IDirect3DDevice8_SetRenderState(
				global_d3d_device,
				D3DRS_ALPHATESTENABLE,
				FALSE);
		}
	}
	rasterizer_set_vertex_shader_permutation(1, 10, 0);
	csmemset(&pixel_shader, 0, sizeof(pixel_shader));
	pixel_shader.texture_modes = 1;
	pixel_shader.rgb_outputs[0] = 0xc00;
	pixel_shader.alpha_outputs[1] = 0xc00;
	pixel_shader.rgb_outputs[1] = 0xc00;
	if (local_filthy_decal_fog_hack_enabled)
	{
		pixel_shader.combiner_count = 3;
		pixel_shader.constant_0[0] = 0x1000000;
		pixel_shader.alpha_inputs[2] = 0x1c151115;
		pixel_shader.alpha_outputs[2] = 0xc00;
	}
	else
	{
		pixel_shader.combiner_count = 2;
	}
	pixel_shader.final_combiner_inputs_abcd = 0xc;
	pixel_shader.final_combiner_inputs_efg = 0x1c00;
	IDirect3DDevice8_SetStreamSource(
		global_d3d_device,
		0,
		local_d3d_vertex_buffer,
		sizeof(struct decal_vertex));

	return;
}

/* port: the device's state for a blend function (the body of the draw's change of blend, which
the retained walk shares) */
static void rasterizer_decals_set_blend(
	short framebuffer_blend_function)
{
	local_framebuffer_blend_function = framebuffer_blend_function;
	if (framebuffer_blend_function == _shader_framebuffer_blend_function_multiply ||
		framebuffer_blend_function == _shader_framebuffer_blend_function_double_multiply)
	{
		IDirect3DDevice8_SetRenderState(
			global_d3d_device,
			D3DRS_COLORWRITEENABLE,
			D3DCOLORWRITEENABLE_ALL);
	}
	else
	{
		IDirect3DDevice8_SetRenderState(
			global_d3d_device,
			D3DRS_COLORWRITEENABLE,
			D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE);
	}
	switch (local_framebuffer_blend_function)
	{
		case _shader_framebuffer_blend_function_add:
		case _shader_framebuffer_blend_function_reverse_subtract:
		case _shader_framebuffer_blend_function_max:
			pixel_shader.rgb_inputs[0] = 0x08040000;
			pixel_shader.rgb_inputs[1] = 0x340c0000;
			break;

		case _shader_framebuffer_blend_function_multiply:
		case _shader_framebuffer_blend_function_min:
			pixel_shader.rgb_inputs[0] = 0x28240820;
			pixel_shader.rgb_inputs[1] = 0x340c1420;
			pixel_shader.alpha_inputs[1] = 0x341c1420;
			break;

		case _shader_framebuffer_blend_function_double_multiply:
			pixel_shader.rgb_inputs[0] = 0xa8240820;
			pixel_shader.rgb_inputs[1] = 0x340c14a0;
			pixel_shader.alpha_inputs[1] = 0x341c14a0;
			break;

		case _shader_framebuffer_blend_function_alpha_blend:
			pixel_shader.rgb_inputs[0] = 0x08040000;
			pixel_shader.rgb_inputs[1] = 0x200c0000;
			pixel_shader.alpha_inputs[1] = 0x34180000;
			break;

		case _shader_framebuffer_blend_function_alpha_multiply_add:
			pixel_shader.rgb_inputs[0] = 0x08040000;
			pixel_shader.rgb_inputs[1] = 0x340c0000;
			pixel_shader.alpha_inputs[1] = 0x34180000;
			break;

		default:
			match_vassert(
				"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
				470,
				FALSE,
				"### ERROR unsupported framebuffer blend function");
			break;
	}
	rasterizer_set_framebuffer_blend_function(local_framebuffer_blend_function);
	rasterizer_set_pixel_shader(&pixel_shader);
	if (rasterizer_debug_options.statistics_mode == _rasterizer_statistics_mode_geometry)
		rasterizer_frame_statistics.decal_shader_change_count++;

	return;
}

/* port: the texture of a bitmap (the body of the draw's change of bitmap) */
static void rasterizer_decals_set_bitmap(
	long bitmap_group_index,
	byte bitmap_index)
{
	rasterizer_decal_cached_bitmap_group_index = bitmap_group_index;
	rasterizer_decal_cached_bitmap_index = (char)bitmap_index;
	rasterizer_set_texture(
		0,
		0,
		1,
		rasterizer_decal_cached_bitmap_group_index,
		rasterizer_decal_cached_bitmap_index);
	if (rasterizer_debug_options.statistics_mode == _rasterizer_statistics_mode_geometry)
		rasterizer_frame_statistics.decal_texture_change_count++;

	return;
}

#ifdef RETAINED_DECALS_BUILT
/* port: phase N42. A blend function for the native draw, which reads from the
device only what draws the same for every blend (the colour write, which it
needs on; its texture, filter and address states): the pixel shader's
combiner table and the framebuffer blend function are set by the next draw
that wants them, as every draw sets its own. The device's path
(rasterizer_decals_set_blend) is unchanged */
static void rasterizer_decals_set_blend_native(
	short framebuffer_blend_function)
{
	local_framebuffer_blend_function = framebuffer_blend_function;
	IDirect3DDevice8_SetRenderState(
		global_d3d_device,
		D3DRS_COLORWRITEENABLE,
		(framebuffer_blend_function == _shader_framebuffer_blend_function_multiply ||
			framebuffer_blend_function == _shader_framebuffer_blend_function_double_multiply) ?
			D3DCOLORWRITEENABLE_ALL :
			(D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_BLUE));
	if (rasterizer_debug_options.statistics_mode == _rasterizer_statistics_mode_geometry)
		rasterizer_frame_statistics.decal_shader_change_count++;

	return;
}

/* port: phase N42. The cluster's decals of the layer, in the order they are
drawn in (rasterizer_decals_draw_order), kept: made again when the cluster's
list changed (decals.c tells dc_decals.c) */
static void rasterizer_decals_retained_order(
	short cluster_index)
{
	long count = rasterizer_decals_draw_order(cluster_index);

	dc_decals_ordered(cluster_index, local_layer, decal_draw_order, count);

	return;
}

/* port: the decals of a list from its head, each drawn if it can show in the view, a decal's state (blend function,
bitmap) set only for one that does (rasterizer_decals_draw_retained's loop; phase DCL's pass does the same in one unit) */
static void rasterizer_decals_draw_list(
	long index,
	const byte *vertex_data)
{
	const struct dc_decal_record *record;

	for (; index >= 0; index = record->next)
	{
		const byte *datum;

		record = &dc_decal_records[index];
#ifdef HALO_DC_HV_DECALS
		/* port: (phase HV4's C3a) a decal whose meshlets the view's cell hides */
		if (dc_hv_decal_hidden(index))
			continue;
#endif
		if (!dc_decals_visible(record))
		{
#ifdef HALO_DC_NATIVE_DECALS_CHECK
			dc_decals_check_hidden(record, vertex_data + record->offset);
#endif
			continue;
		}
#if defined(HALO_DC_PROBE_REACH) && defined(HALO_DC_PROBE_HIDDEN)
		/* PROBE (phase N117, dc_bench.h): each decal drawn */
		if (DC_REACH_DUMP)
			printf("reach: d stop=%d view=%d cluster=%ld layer=%d c=%.3f,%.3f,%.3f r=%.3f\n", dc_bench_hidden_stop,
				dc_bench_hidden_view, (long)cluster_index, (int)local_layer, (double)record->center[0],
				(double)record->center[1], (double)record->center[2], (double)record->radius);
#endif
#ifdef HALO_DC_NATIVE_DECALS_CHECK
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
			510,
			record->offset == (unsigned long)lruv_block_get_address(local_vertex_cache, index));
#endif
		if (decals_state_pending)
		{
			decals_state_pending = FALSE;
			rasterizer_decals_set_up(local_layer);
		}
		if (local_framebuffer_blend_function != record->blend ||
			rasterizer_decal_cached_bitmap_group_index != record->map ||
			rasterizer_decal_cached_bitmap_index != (char)record->bitmap)
		{
			dc_decals_flush();
			if (!dc_decals_run_kept(local_layer, record->map, record->bitmap, record->blend))
			{
				/* (the state the device makes of the run, kept for the frame) */
				rasterizer_decals_set_blend_native(record->blend);
				rasterizer_decals_set_bitmap(record->map, record->bitmap);
				dc_decals_run_begin(local_layer, record->map, record->bitmap, record->blend);
			}
			else
			{
				local_framebuffer_blend_function = record->blend;
				rasterizer_decal_cached_bitmap_group_index = record->map;
				rasterizer_decal_cached_bitmap_index = (char)record->bitmap;
			}
		}
		dc_decals_emit(record, vertex_data + record->offset);
#ifdef HALO_DC_NATIVE_DECALS_CHECK
		dc_decals_check_emitted(record, vertex_data + record->offset, local_layer);
#endif
		if (rasterizer_debug_options.statistics_mode == _rasterizer_statistics_mode_geometry)
		{
			datum = (const byte *)record->datum;
			rasterizer_frame_statistics.decal_draw_count++;
			rasterizer_frame_statistics.decal_triangle_count += 2 * *(const short *)(datum + DC_DECAL_DATUM_QUADS);
			rasterizer_frame_statistics.decal_vertex_count += 4 * *(const short *)(datum + DC_DECAL_DATUM_QUADS);
		}
	}
}

#ifdef DC_DECALS_NATIVE_BUILT
/* port: phase DCL (build.py --decals-native): the pass's two hooks, the device's state as the loop above sets it */
static void rasterizer_decals_pass_set_up(
	void)
{
	if (decals_state_pending)
	{
		decals_state_pending = FALSE;
		rasterizer_decals_set_up(local_layer);
	}
}

static void rasterizer_decals_pass_bind(
	const struct dc_decal_record *record)
{
	rasterizer_decals_set_blend_native(record->blend);
	rasterizer_decals_set_bitmap(record->map, record->bitmap);
}

static void rasterizer_decals_pass_old_walk(
	int index,
	const unsigned char *vertex_data)
{
	rasterizer_decals_draw_list(index, vertex_data);
}
#endif

/* port: the cluster's decals drawn from the retained list, a decal's state
(blend function, bitmap) set only for one that can show in the view. FALSE:
not drawn this way (the view is not the back buffer's): the device's batches */
static boolean rasterizer_decals_draw_retained(
	short cluster_index)
{
	byte *vertex_data = NULL;
	long index;

	index = dc_decals_head(cluster_index, local_layer);
	if (index == DC_DECAL_REBUILD)
	{
		rasterizer_decals_retained_order(cluster_index);
		index = dc_decals_head(cluster_index, local_layer);
	}
	if (index < 0)
		return TRUE;
	if (!dc_decals_view_begin())
	{
#ifdef HALO_DC_PROBE_DCL
		extern void dc_decals_probe_fallback(int head, int why);
		dc_decals_probe_fallback((int)index, 0);
#endif
		return FALSE;
	}
	IDirect3DVertexBuffer8_Lock(local_d3d_vertex_buffer, 0, 0, &vertex_data, D3DLOCK_READONLY);
	if (!vertex_data)
	{
#ifdef HALO_DC_PROBE_DCL
		extern void dc_decals_probe_fallback(int head, int why);
		dc_decals_probe_fallback((int)index, 1);
#endif
		return FALSE;
	}
	dc_bench_detail_begin(DC_BENCH_DRAWS);
#ifdef DC_DECALS_NATIVE_BUILT
	if (DC_DECALS_NATIVE)
	{
		struct dc_decal_pass pass;

		memset(&pass, 0, sizeof(pass));
		pass.vertex_data = vertex_data;
		pass.layer = local_layer;
		pass.statistics = rasterizer_debug_options.statistics_mode == _rasterizer_statistics_mode_geometry;
		pass.blend = &local_framebuffer_blend_function;
		pass.group = &rasterizer_decal_cached_bitmap_group_index;
		pass.bitmap = &rasterizer_decal_cached_bitmap_index;
		pass.set_up = rasterizer_decals_pass_set_up;
		pass.bind = rasterizer_decals_pass_bind;
		pass.old_walk = rasterizer_decals_pass_old_walk;
		dc_decals_pass(index, &pass);
		if (pass.statistics)
		{
			rasterizer_frame_statistics.decal_draw_count += pass.drawn;
			rasterizer_frame_statistics.decal_triangle_count += 2 * pass.quads;
			rasterizer_frame_statistics.decal_vertex_count += 4 * pass.quads;
		}
	}
	else
#endif
		rasterizer_decals_draw_list(index, vertex_data);
	dc_bench_detail_end(DC_BENCH_DRAWS);
	/* (the staged quads go on into the next cluster's decals, as the batch does:
	_rasterizer_decals_end sends them) */

	return TRUE;
}
#endif

void _rasterizer_decals_draw(
	short cluster_index)
{
	long decal_index;
	long decal_count, decal_order_index; /* port: (rasterizer_decals_draw_order) */

	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		408,
		global_d3d_device);
	if (rasterizer_debug_options.drawing_mode != _rasterizer_drawing_mode_normal)
		return;
	if (!rasterizer_debug_options.draw_environment_decals)
		return;

#ifdef RETAINED_DECALS_BUILT
	/* port: phase N42 (build.py --native-decals): from the retained list */
	if (decals_retained() && rasterizer_decals_draw_retained(cluster_index))
		return;
#endif
	/* port: in the order rasterizer_decals_draw_order gives */
	decal_count = rasterizer_decals_draw_order(cluster_index);
#ifdef HALO_DC_EFFECTS_CENSUS
	/* port: PROBE (phase N40): the decals' draw counted */
	if (decal_count > 0)
	{
		dc_effects_census_add(DC_EFFECTS_CENSUS_DECAL_CLUSTERS, 1);
		dc_effects_census_add(DC_EFFECTS_CENSUS_DECALS_DRAWN, (unsigned long)decal_count);
	}
#endif
	if (decal_count > 0 && decals_state_pending)
	{
		decals_state_pending = FALSE;
		rasterizer_decals_set_up(local_layer);
	}
	for (decal_order_index = 0; decal_order_index < decal_count; decal_order_index++)
	{
		struct decal_datum *decal = DECAL_GET(decal_index = decal_draw_order[decal_order_index]);
		struct decal_definition *definition = decal_definition_get(decal->definition_index);
		struct decal_shader_definition *shader = &definition->shader;
		short framebuffer_blend_function = shader->framebuffer_blend_function;
		unsigned long vertex_data_offset;
		pixel32 color;
		unsigned long intensity;

		if (local_framebuffer_blend_function != framebuffer_blend_function)
		{
			rasterizer_decals_draw_batch(); /* port: (decal_batch) */
			rasterizer_decals_set_blend(framebuffer_blend_function);
		}

		if (rasterizer_decal_cached_bitmap_group_index != shader->map.index ||
			rasterizer_decal_cached_bitmap_index != (char)decal->bitmap_index)
		{
			rasterizer_decals_draw_batch(); /* port: (decal_batch) */
			rasterizer_decals_set_bitmap(shader->map.index, decal->bitmap_index);
		}

		vertex_data_offset = (unsigned long)lruv_block_get_address(local_vertex_cache, decal_index);
		color = decal->color;
		intensity = (decal->intensity * (color >> 24) + 127) >> 8;
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
			510,
			intensity<=PIXEL32_COMPONENT_MASK);
		match_assert(
			"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
			511,
			vertex_data_offset%sizeof(struct decal_vertex)==0);
		/* port: batched (decal_batch), in place of
		SetVertexData4ub(9, color) and DrawPrimitive(D3DPT_QUADLIST) */
		{
			byte *vertex_data;

			IDirect3DVertexBuffer8_Lock(local_d3d_vertex_buffer, 0, 0, &vertex_data, D3DLOCK_READONLY);
			if (vertex_data)
			{
				if (decal_batch_count == DECAL_BATCH_MAXIMUM_DECALS)
					rasterizer_decals_draw_batch();
				decal_batch[decal_batch_count].vertices = (struct decal_vertex const *)(vertex_data + vertex_data_offset);
				decal_batch[decal_batch_count].vertex_count = (short)(4 * decal->quad_count);
#ifdef HALO_DC_EFFECTS_CENSUS
				dc_effects_census_add(DC_EFFECTS_CENSUS_DECAL_QUADS, (unsigned long)decal->quad_count);
#endif
				decal_batch[decal_batch_count].color[0] = (byte)(color >> 16);
				decal_batch[decal_batch_count].color[1] = (byte)(color >> 8);
				decal_batch[decal_batch_count].color[2] = (byte)color;
				decal_batch[decal_batch_count].color[3] = (byte)(PIXEL32_COMPONENT_MASK - intensity);
				decal_batch_count++;
			}
		}
		if (rasterizer_debug_options.statistics_mode == _rasterizer_statistics_mode_geometry)
		{
			rasterizer_frame_statistics.decal_draw_count++;
			rasterizer_frame_statistics.decal_triangle_count += 2*decal->quad_count;
			rasterizer_frame_statistics.decal_vertex_count += 4*decal->quad_count;
		}

	}
	/* port: (the batch goes on into the next cluster's decals:
	_rasterizer_decals_end draws it) */

	return;
}

/* port: draws the decals batched (decal_batch) */
static void rasterizer_decals_draw_batch(
	void)
{
	short batch_index;

#ifdef RETAINED_DECALS_BUILT
	dc_decals_flush(); /* port: (the retained list's staged quads; none without it) */
#endif
	if (!decal_batch_count)
		return;
#ifdef HALO_DC_EFFECTS_CENSUS
	dc_effects_census_add(DC_EFFECTS_CENSUS_DECAL_BATCHES, 1);
#endif
#ifdef HALO_DREAMCAST
	/* port: drawn natively, a pass each by the blend function and within a
	range by their size (dc_xbox_native.c's dc_native_decals_draw: the
	device's recipes for them drew black squares). The batch's entries are
	its struct dc_native_decal */
	{
		extern int dc_native_decals_draw(short framebuffer_blend_function, short layer, void const *decals,
			long count);

		if (dc_native_decals_draw(local_framebuffer_blend_function, local_layer, decal_batch, decal_batch_count))
		{
			decal_batch_count = 0;
			return;
		}
	}
#endif
	IDirect3DDevice8_Begin(global_d3d_device, D3DPT_QUADLIST);
	for (batch_index = 0; batch_index < decal_batch_count; batch_index++)
	{
		byte const *color = decal_batch[batch_index].color;
		short vertex_index;

		for (vertex_index = 0; vertex_index < decal_batch[batch_index].vertex_count; vertex_index++)
		{
			struct decal_vertex const *vertex = &decal_batch[batch_index].vertices[vertex_index];

			IDirect3DDevice8_SetVertexData4ub(global_d3d_device, 9, color[0], color[1], color[2], color[3]);
			IDirect3DDevice8_SetVertexData2f(global_d3d_device, 4,
				(real)(short)(vertex->texcoord & 0xFFFF) / 32767.0f, (real)(short)(vertex->texcoord >> 16) / 32767.0f);
			IDirect3DDevice8_SetVertexData4f(global_d3d_device, 0,
				vertex->position.x, vertex->position.y, vertex->position.z, 1.0f);
		}
	}
	IDirect3DDevice8_End(global_d3d_device);
	decal_batch_count = 0;

	return;
}

void _rasterizer_decals_end(
	void)
{
	if (decals_state_pending)
		decals_state_pending = FALSE; /* port: (no decal came: nothing was set, nothing to put back) */
	else
	{
		rasterizer_decals_draw_batch(); /* port: (decal_batch) */
		if (local_layer == _decal_layer_alpha_tested)
			rasterizer_set_stencil_mode(RASTERIZER_STENCIL_MODE_REJECT);
	}

	{
		short decal_layer_profiles[NUMBER_OF_DECAL_LAYERS] =
		{
			_rasterizer_profile_environment_decals_primary,
			_rasterizer_profile_environment_decals_secondary,
			_rasterizer_profile_environment_decals_light,
			_rasterizer_profile_environment_decals_alpha_tested,
			_rasterizer_profile_environment_decals_water
		};

		if (local_layer >= 0 && local_layer < NUMBER_OF_DECAL_LAYERS)
			rasterizer_profile_end(decal_layer_profiles[local_layer]);
	}

	return;
}

void _rasterizer_decals_flush(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		0x8E,
		local_vertex_cache);
	decals_unlock(FALSE);
	lruv_flush(local_vertex_cache);

	return;
}

/* ---------- private code */

static void rasterizer_decal_vertices_purge_proc(
	long decal_index)
{
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		29,
		lruv_has_locked_proc(local_vertex_cache));
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		30,
		decal_index);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		31,
		decal_index!=NONE);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		32,
		decal_index!=0);
	if (TEST_FLAG(DECAL_GET(decal_index)->flags, _decal_locked_bit) &&
		!locked_decal_reported)
	{
		error(
			2,
			"### ERROR decals: deleting locked decal (#%d, queried=#%d) in rasterizer -- tell Bernie!!",
			decal_index,
			last_decal_index_queried_by_lruv_cache);
		locked_decal_reported = TRUE;
	}
	if (TEST_FLAG(DECAL_GET(decal_index)->flags, _decal_permanent_bit) &&
		!permanent_decal_reported)
	{
		error(
			2,
			"### ERROR decals: deleting permanent decal (#%d, queried=#%d) in rasterizer -- tell Bernie!!",
			decal_index,
			last_decal_index_queried_by_lruv_cache);
		permanent_decal_reported = TRUE;
	}
	decal_delete(decal_index);

	return;
}

static boolean rasterizer_decal_vertices_locked_proc(
	long decal_index)
{
	struct decal_datum *decal;
	boolean locked;

	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		71,
		decal_index);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		72,
		decal_index!=NONE);
	match_assert(
		"c:\\halo\\SOURCE\\rasterizer\\xbox\\rasterizer_xbox_decals.c",
		73,
		decal_index!=0);
	decal = DECAL_GET(decal_index);
	locked = TEST_FLAG(decal->flags, _decal_locked_bit) ||
		TEST_FLAG(decal->flags, _decal_permanent_bit);
	last_decal_index_queried_by_lruv_cache = decal_index;

	return locked;
}
