/*
DC_DECALS.C

Phase N42: the decals drawn from a retained list (dc_decals.h;
build.py --native-decals). The records, the drawn order's heads, and the
view's walk: the visibility test, the corners through the transform, the quads
staged and sent as triangles (dc_pvr_triangles). What dc_native_decals_draw
(dc_xbox_native.c) draws as loose triangles, with the same colours, depth
nudge and vertices; the game's side is rasterizer_xbox_decals.c and decals.c.
*/

#if defined(HALO_DC_NATIVE_DECALS) || defined(HALO_DC_NATIVE_DECALS_AB) || defined(HALO_DC_NATIVE_DECALS_CHECK)

#include "dc_bench.h"
#include "dc_decals.h"
#ifdef HALO_DC_HV_DECALS
#include "dc_hv.h"
#endif
#include "dc_material_types.h"
#include "dc_native.h"
#include "dc_pvr.h"
#include "dc_xbox_native.h"
#include "dc_xbox_pvr.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* (the same as dc_xbox_native.c's) */
enum
{
	DECAL_BLEND_ALPHA_BLEND = 0,
	DECAL_BLEND_MULTIPLY,
	DECAL_BLEND_DOUBLE_MULTIPLY,
	DECAL_BLEND_ADD,
	DECAL_BLEND_REVERSE_SUBTRACT,
	DECAL_BLEND_MIN,
	DECAL_BLEND_MAX,
	DECAL_BLEND_ALPHA_MULTIPLY_ADD,
	DECAL_BLENDS
};

/* (a decal lies on its surface: its depth a little nearer) */
#define DECAL_DEPTH_NUDGE 1.002f
/* (the quads staged before a send: 96 quads of 6 vertices, 16 KB) */
#define STAGE_QUADS 96

struct dc_decal_record dc_decal_records[DC_DECAL_RECORDS];

#ifdef HALO_DC_PROBE_DCL
/* ---------- PROBE (phase DCL2, HALO_DC_PROBE_DCL): the decals by kind (layer, bitmap, blend function): made, listed by a pass,
left out by the set, left out by the sphere, drawn, quads staged and quads cut at the near plane, runs begun; and the
lists drawn the game's way (the retained walk refused the view), by cause. Told every 300 frames, cumulative */
extern char *tag_get_name(long tag_index);
#define DCL_KINDS 48
static struct dcl_kind
{
	int layer, blend;
	long map;
	unsigned long born, listed, hv, sphere, drawn, staged, clipped, runs;
} dcl_kinds[DCL_KINDS];
static int dcl_kind_count;
static struct dcl_kind *dcl_current;
static unsigned long dcl_passes, dcl_fallback[3], dcl_fallback_decals[3], dcl_never, dcl_guard_over;
static unsigned long dcl_next_report;

static struct dcl_kind *dcl_find(int layer, long map, int blend)
{
	int k;

	for (k = 0; k < dcl_kind_count; k++)
		if (dcl_kinds[k].layer == layer && dcl_kinds[k].map == map && dcl_kinds[k].blend == blend)
			return &dcl_kinds[k];
	if (dcl_kind_count == DCL_KINDS)
		return &dcl_kinds[DCL_KINDS - 1];
	dcl_kinds[dcl_kind_count].layer = layer;
	dcl_kinds[dcl_kind_count].map = map;
	dcl_kinds[dcl_kind_count].blend = blend;
	return &dcl_kinds[dcl_kind_count++];
}

static void dcl_report(void)
{
	int k;

	printf("dcl: frame %lu: passes %lu; the game's way: view %lu (%lu decals), vertex lock %lu (%lu), not retained %lu (%lu); "
		"never drawn (corners or blend out of range) %lu, above the table %lu\n", (unsigned long)dc_pvr_frames(), dcl_passes,
		dcl_fallback[0], dcl_fallback_decals[0], dcl_fallback[1], dcl_fallback_decals[1], dcl_fallback[2],
		dcl_fallback_decals[2], dcl_never, dcl_guard_over);
	for (k = 0; k < dcl_kind_count; k++)
	{
		const struct dcl_kind *kind = &dcl_kinds[k];
		const char *name = tag_get_name(kind->map);

		printf("dcl:  layer %d blend %d %s: born %lu listed %lu hv %lu sphere %lu drawn %lu staged %lu clipped %lu runs %lu\n",
			kind->layer, kind->blend, name ? name : "?", kind->born, kind->listed, kind->hv, kind->sphere, kind->drawn,
			kind->staged, kind->clipped, kind->runs);
	}
}

static void dcl_tick(void)
{
	if (dc_pvr_frames() >= dcl_next_report)
	{
		dcl_next_report = dc_pvr_frames() + 300;
		dcl_report();
	}
}

/* (the game's walk took a list: why, and how many decals it held) */
void dc_decals_probe_fallback(int head, int why)
{
	unsigned long count = 0;

	for (; head >= 0; head = dc_decal_records[head].next)
		count++;
	dcl_fallback[why]++;
	dcl_fallback_decals[why] += count;
	dcl_tick();
}
#endif

/* ---------- the lists' heads

A layer's list in a cluster, in the order it is drawn in: its first decal,
or REBUILD when the list has changed since it was last put in order */
static int16_t heads[DC_DECAL_LAYERS][DC_DECAL_CLUSTERS];

void dc_decals_all_changed(void)
{
	int layer, cluster;

	for (layer = 0; layer < DC_DECAL_LAYERS; layer++)
		for (cluster = 0; cluster < DC_DECAL_CLUSTERS; cluster++)
			heads[layer][cluster] = DC_DECAL_REBUILD;
}

void dc_decals_changed(int cluster, int layer)
{
	if (cluster >= 0 && cluster < DC_DECAL_CLUSTERS && layer >= 0 && layer < DC_DECAL_LAYERS)
		heads[layer][cluster] = DC_DECAL_REBUILD;
}

int dc_decals_head(int cluster, int layer)
{
	return heads[layer][cluster];
}

/* (a decal above the table: said, the first few times; bench.py's strict runs fail on the line) */
static void decal_guard(long slot)
{
	static int told;

	if (told++ < 8)
		printf("halo: GUARD: decal records: slot %ld of %d (DC_DECAL_RECORDS, dc_decals.h): the decal is not drawn\n",
			slot, (int)DC_DECAL_RECORDS);
}

void dc_decals_ordered(int cluster, int layer, const long *order, long count)
{
	long index;
	int previous = -1;

	heads[layer][cluster] = -1;
	/* (the game's decal indices carry an identifier above their absolute index; one past the table is not drawn) */
	for (index = 0; index < count; index++)
	{
		int record = (int)(order[index] & 0xFFFF);

		if (record >= DC_DECAL_RECORDS)
		{
			decal_guard(record);
			continue;
		}
		if (previous < 0)
			heads[layer][cluster] = (int16_t)record;
		else
			dc_decal_records[previous].next = (int16_t)record;
		previous = record;
	}
	if (previous >= 0)
		dc_decal_records[previous].next = -1;
}

/* ---------- a decal made

Its centre (the corners' mean) and radius (the farthest corner from it), as
dc_native_decals_draw measures them each time */
void dc_decals_birth(long index, const void *datum, unsigned long offset, long map, int blend, int bitmap,
	const void *vertices, long vertex_count)
{
	struct dc_decal_record *record;
	const uint8_t *corner = vertices;
	float center[3] = { 0.0f, 0.0f, 0.0f }, radius = 0.0f;
	long k;

	if ((index & 0xFFFF) >= DC_DECAL_RECORDS)
	{
#ifdef HALO_DC_PROBE_DCL
		dcl_guard_over++;
#endif
		decal_guard(index & 0xFFFF);
		return;
	}
	record = &dc_decal_records[index & 0xFFFF];
#ifdef HALO_DC_PROBE_DCL
	dcl_find(*(const int16_t *)((const uint8_t *)datum + 6), map, blend < 0 || blend >= DECAL_BLENDS ? 99 : blend)->born++;
	if (vertex_count < 4 || vertex_count > DC_DECAL_MAXIMUM_VERTICES || blend < 0 || blend >= DECAL_BLENDS)
		dcl_never++;
#endif
	record->datum = datum;
	record->offset = (uint32_t)offset;
	record->map = (int32_t)map;
	record->bitmap = (uint8_t)bitmap;
	record->blend = (uint8_t)blend;
	record->next = -1;
	if (vertex_count < 4 || vertex_count > DC_DECAL_MAXIMUM_VERTICES || blend < 0 || blend >= DECAL_BLENDS)
	{
		/* (never drawn: dc_native_decals_draw takes the same decals to nothing) */
		record->center[0] = record->center[1] = record->center[2] = record->radius = 0.0f;
		record->blend = 0xFF;
		return;
	}
	for (k = 0; k < vertex_count; k++)
	{
		const float *position = (const float *)(corner + k * DC_DECAL_VERTEX_BYTES);

		center[0] += position[0];
		center[1] += position[1];
		center[2] += position[2];
	}
	center[0] /= (float)vertex_count;
	center[1] /= (float)vertex_count;
	center[2] /= (float)vertex_count;
	for (k = 0; k < vertex_count; k++)
	{
		const float *position = (const float *)(corner + k * DC_DECAL_VERTEX_BYTES);
		float dx = position[0] - center[0], dy = position[1] - center[1], dz = position[2] - center[2];
		float distance = sqrtf(dx * dx + dy * dy + dz * dz);

		if (distance > radius)
			radius = distance;
	}
	record->center[0] = center[0];
	record->center[1] = center[1];
	record->center[2] = center[2];
	record->radius = radius;
}

/* ---------- a view's walk */

static struct
{
	dc_native_matrix matrix;
	/* the four edges of the view's rectangle as planes of the world: a.p + a3 >= 0 inside */
	float plane[4][4], length[4];
	float depth[4];
	float range_per_radius, nearest, farthest;
	float low[2], high[2];
	/* the run's PVR state (a slot's, kept for the frame, or this copy) and its texture's scale */
	const struct dc_pvr_state *state;
	struct dc_pvr_state copy;
	float scale[2];
	float neutral[3];
	int blend, ready, made;
	unsigned long vertices; /* (the staged vertices: quads of 6, and with the clip staged, a cut quad's triangles) */
	/* (the constants the matrix and edges are from: the world to clip rows 0-3, the viewport's 58 and 59) */
	float rows[16], viewport[8];
} walk;

static struct dc_pvr_vertex staged[STAGE_QUADS * 6] __attribute__((aligned(32)));
/* (the pass stages the cut quads' triangles: set by dc_decals_pass_run for its length, never in the game's walk) */
static int stage_clips;
static struct dc_native_vertex scratch[DC_DECAL_MAXIMUM_VERTICES] __attribute__((aligned(32)));

#ifdef HALO_DC_PROBE_N143
/* PROBE (phase N143, dc_bench.h's DC_N143_*; never a play build): at 3-4 views the range scaled (DR5, DR7); at every view
count DS's stage of 16 quads (the staged vertices kept in the operand cache: the same vertices in the same order, more sends
of them) */
#define N143_VIEWS34 (main_get_window_count() >= 3)
#define N143_RANGE() \
	do \
	{ \
		float n143_scale = !N143_VIEWS34 ? 1.0f : DC_N140(DC_N143_DECAL_RANGE_HALF) ? 0.5f : \
			DC_N140(DC_N143_DECAL_RANGE_70) ? 0.7f : 1.0f; \
		walk.range_per_radius *= n143_scale; \
		walk.nearest *= n143_scale; \
		walk.farthest *= n143_scale; \
	} while (0)
#define STAGE_LIMIT (DC_N140(DC_N143_DECAL_STAGE_SMALL) ? 16 * 6 : STAGE_QUADS * 6)
#else
#define N143_RANGE() ((void)0)
#define STAGE_LIMIT (STAGE_QUADS * 6)
#endif

#ifdef HALO_DC_PROBE_N143_COUNT
/* PROBE (phase N143's census, Flycast): a frame's decals by view count, every 300 frames: listed, drawn, their quads; the
drawn ones that would stay at a range times 0.7 and 0.5; the drawn quads by depth (under 3, 3-6, 6-10, 10-20, 20 wu and
over); passes and runs */
static struct
{
	unsigned long frame, frames, next;
	unsigned long listed, drawn, quads, drawn7, quads7, drawn5, quads5, depth[5], passes, runs, views;
} n143c;

static void n143c_frame(void)
{
	unsigned long now = dc_pvr_frames();

	if (now == n143c.frame)
		return;
	n143c.frame = now;
	n143c.frames++;
	if (now >= n143c.next)
	{
		double n = n143c.frames ? (double)n143c.frames : 1.0;

		if (n143c.next)
			printf("halo: n143: frame %lu views %d (a frame): listed=%.1f drawn=%.1f quads=%.1f x0.7 drawn=%.1f quads=%.1f "
				"x0.5 drawn=%.1f quads=%.1f depth-quads=%.1f/%.1f/%.1f/%.1f/%.1f passes=%.1f runs=%.1f\n", now,
				(int)main_get_window_count(), n143c.listed / n, n143c.drawn / n, n143c.quads / n, n143c.drawn7 / n,
				n143c.quads7 / n, n143c.drawn5 / n, n143c.quads5 / n, n143c.depth[0] / n, n143c.depth[1] / n,
				n143c.depth[2] / n, n143c.depth[3] / n, n143c.depth[4] / n, n143c.passes / n, n143c.runs / n);
		memset(&n143c.frames, 0, sizeof(n143c) - offsetof(__typeof__(n143c), frames));
		n143c.next = now + 300;
	}
}

static void n143c_drawn(const struct dc_decal_record *record)
{
	float x = record->center[0], y = record->center[1], z = record->center[2], radius = record->radius;
	float depth = walk.depth[0] * x + walk.depth[1] * y + walk.depth[2] * z + walk.depth[3];
	long quads = *(const int16_t *)((const uint8_t *)record->datum + DC_DECAL_DATUM_QUADS);
	int k;

	n143c.drawn++;
	n143c.quads += (unsigned long)quads;
	for (k = 0; k < 2; k++)
	{
		float f = k ? 0.5f : 0.7f, range = radius * walk.range_per_radius * f;

		range = range < walk.nearest * f ? walk.nearest * f : range > walk.farthest * f ? walk.farthest * f : range;
		if (depth <= range + radius)
		{
			if (k)
			{
				n143c.drawn5++;
				n143c.quads5 += (unsigned long)quads;
			}
			else
			{
				n143c.drawn7++;
				n143c.quads7 += (unsigned long)quads;
			}
		}
	}
	n143c.depth[depth < 3.0f ? 0 : depth < 6.0f ? 1 : depth < 10.0f ? 2 : depth < 20.0f ? 3 : 4] += (unsigned long)quads;
}
#endif

#ifdef HALO_DC_NATIVE_DECALS_CHECK
/* the check: what the walk leaves out, and what it sends, against
dc_native_decals_draw's */
static struct
{
	unsigned long decals, hidden_range, hidden_view, empty, triangles, wrong, wrong_hidden, ignored;
	unsigned long total, states, wrong_state;
} check;
/* (the decal's triangles as dc_native_decals_draw would send them, in its order) */
static struct dc_pvr_vertex expected[DC_DECAL_MAXIMUM_VERTICES * 3 + 12] __attribute__((aligned(32)));
static unsigned long expected_count;
#endif

int dc_decals_view_begin(void)
{
	float const (*constants)[4];
	float (*m)[4];
	int axis, edge, k;

	if (!dc_xbox_pvr_drawing_back_buffer())
		return 0;
	constants = dc_xbox_pvr_constants();
	/* (the same view as the last walk's: its matrix and edges stand) */
	if (walk.made && !memcmp(walk.rows, &constants[0][0], sizeof(walk.rows)) &&
		!memcmp(walk.viewport, &constants[58][0], sizeof(walk.viewport)))
	{
		walk.range_per_radius = dc_native_effects()->decal_range_per_radius;
		walk.nearest = dc_native_effects()->decal_nearest;
		walk.farthest = dc_native_effects()->decal_farthest;
		N143_RANGE();
		dc_native_matrix_load(&walk.matrix);
		return 1;
	}
	memcpy(walk.rows, &constants[0][0], sizeof(walk.rows));
	memcpy(walk.viewport, &constants[58][0], sizeof(walk.viewport));
	walk.made = 1;
	dc_native_matrix_from_rows(&walk.matrix, &constants[0]);
	dc_native_matrix_fold_viewport(&walk.matrix, &constants[58][0], &constants[59][0]);
	m = walk.matrix.m;
	for (axis = 0; axis < 2; axis++)
	{
		walk.low[axis] = constants[59][axis] + 0.5f - fabsf(constants[58][axis]) - 1.0f;
		walk.high[axis] = constants[59][axis] + 0.5f + fabsf(constants[58][axis]) + 1.0f;
	}
	for (edge = 0; edge < 4; edge++)
	{
		int row = edge >> 1;
		float edge_value = edge & 1 ? walk.high[row] : walk.low[row];
		float sign = edge & 1 ? -1.0f : 1.0f;

		/* (x - low w >= 0; high w - x >= 0: the half-planes of clip space
		the off-view reject uses, whatever each w's sign) */
		for (k = 0; k < 4; k++)
			walk.plane[edge][k] = sign * (m[k][row] - edge_value * m[k][3]);
		walk.length[edge] = sqrtf(walk.plane[edge][0] * walk.plane[edge][0] +
			walk.plane[edge][1] * walk.plane[edge][1] + walk.plane[edge][2] * walk.plane[edge][2]);
	}
	for (k = 0; k < 4; k++)
		walk.depth[k] = constants[3][k];
	{
		struct dc_material_effects const *tier = dc_native_effects();

		walk.range_per_radius = tier->decal_range_per_radius;
		walk.nearest = tier->decal_nearest;
		walk.farthest = tier->decal_farthest;
	}
	N143_RANGE();
	/* (XMTRX: the game's calls between clusters may have used it) */
	dc_native_matrix_load(&walk.matrix);
	return 1;
}

#ifdef HALO_DC_PROBE_N135_COUNT
void halo_dc_n135_decal(float const *center, float radius);
#endif

static inline int decal_visible(const struct dc_decal_record *record)
{
#ifdef HALO_DC_PROBE_SW1
	/* PROBE (phase BH, dc_bench.h): a decal an impact made (marked at its birth, decals.c) not drawn at 3-4 views, in the windows
	that set DC_SW1_IMPACT_DRAW: the draw share of --impact-decals-cut, with the decals' creation as it is */
	if (DC_SW1(DC_SW1_IMPACT_DRAW) && (*(const uint16_t *)((const uint8_t *)record->datum + DC_DECAL_DATUM_FLAGS) & DC_DECAL_IMPACT_FLAG) &&
		main_get_window_count() >= 3)
	{
		static unsigned long skipped;

		if ((++skipped & 255) == 0)
			printf("halo: bh: %lu impact decals not drawn\n", skipped);
		return 0;
	}
#endif
	float x = record->center[0], y = record->center[1], z = record->center[2], radius = record->radius;
	float depth, range;
	int edge;

	if (record->blend == 0xFF)
		return 0;
	depth = walk.depth[0] * x + walk.depth[1] * y + walk.depth[2] * z + walk.depth[3];
	range = radius * walk.range_per_radius;
	range = range < walk.nearest ? walk.nearest : range > walk.farthest ? walk.farthest : range;
	if (depth > range + radius || depth < -radius)
		return 0;
	/* (the sphere wholly beyond an edge: every corner of it is, with a
	margin for the float rounding of both sides) */
	for (edge = 0; edge < 4; edge++)
	{
		const float *a = walk.plane[edge];
		float value = a[0] * x + a[1] * y + a[2] * z + a[3];
		float margin = radius * walk.length[edge] * 1.01f +
			1.0e-4f * (fabsf(a[0] * x) + fabsf(a[1] * y) + fabsf(a[2] * z) + fabsf(a[3]));

		if (value < -margin)
			return 0;
	}
	return 1;
}

int dc_decals_visible(const struct dc_decal_record *record)
{
	return decal_visible(record);
}

/* ---------- a run's state

A run is the decals of one blend function and bitmap, in one layer. Its PVR
state (the bound texture's, with the blend function's factors) is made by the
device the first time the frame needs it and kept for the frame (the texture's
header and its place in video memory checked at each use: the texture can be
freed), its header compiled once (dc_pvr_state_compiled): a run after it
touches neither the device's texture state nor its pixel shader */
#define STATE_SLOTS 128

static struct state_slot
{
	unsigned long frame;
	int32_t map;
	uint8_t bitmap, blend, layer, valid;
	const void *header;
	struct dc_pvr_state copy;
	const struct dc_pvr_state *state;
	float scale[2];
	/* (phase DSQ) a double multiply run's neutral: its texture's corner texel as the PVR holds it, per channel */
	float neutral[3];
} slots[STATE_SLOTS];

static struct state_slot *slot_of(int layer, long map, int bitmap, int blend)
{
	unsigned long hash = (unsigned long)map * 2654435761UL ^ (unsigned long)bitmap * 40503UL ^
		(unsigned long)(blend << 3 | layer);

	return &slots[(hash >> 8) & (STATE_SLOTS - 1)];
}

static void run_use(const struct state_slot *slot, int blend)
{
	walk.state = slot->state;
	walk.scale[0] = slot->scale[0];
	walk.scale[1] = slot->scale[1];
	walk.neutral[0] = slot->neutral[0];
	walk.neutral[1] = slot->neutral[1];
	walk.neutral[2] = slot->neutral[2];
	walk.blend = blend;
	walk.ready = 1;
	dc_native_matrix_load(&walk.matrix);
}

int dc_decals_run_kept(int layer, long map, int bitmap, int blend)
{
#ifdef HALO_DC_NATIVE_DECALS_CHECK
	(void)layer; (void)map; (void)bitmap; (void)blend;
	/* (the check binds every run's texture as the game's path does, and
	compares the state it makes with the kept one: dc_decals_run_begin) */
	return 0;
#else
	struct state_slot *slot = slot_of(layer, map, bitmap, blend);
	const struct dc_pvr_texture *texture;
	float scale[2];

	if (!slot->valid || slot->frame != dc_pvr_frames() || slot->map != map || slot->bitmap != bitmap ||
		slot->blend != blend || slot->layer != layer)
	{
		return 0;
	}
	/* (resident still, and where the state has it) */
	texture = dc_xbox_pvr_header_texture(slot->header, scale);
	if (!texture || texture->texels != slot->copy.texture.texels || texture->width != slot->copy.texture.width ||
		texture->height != slot->copy.texture.height)
		return 0;
	run_use(slot, blend);
	return 1;
#endif
}

int dc_decals_run_begin(int layer, long map, int bitmap, int blend)
{
	struct dc_pvr_state state;
	float scale[2] = { 1.0f, 1.0f };
	struct state_slot *slot = slot_of(layer, map, bitmap, blend);
	const void *header;
	float probe[2];

	walk.ready = 0;
	if (!dc_xbox_pvr_draw_state(0, &state, scale))
		return 0;
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
	state.depth_write = 0;
	state.cull = DC_PVR_CULL_NONE;
	state.offset_color = 0;
	state.texture_alpha = 0;
	switch (blend)
	{
	case DECAL_BLEND_ALPHA_BLEND:
		state.source_blend = DC_PVR_BLEND_SOURCE_ALPHA;
		state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
		state.texture_alpha = 1;
		break;
	case DECAL_BLEND_ADD:
	case DECAL_BLEND_MAX:
		state.source_blend = DC_PVR_BLEND_ONE;
		state.destination_blend = DC_PVR_BLEND_ONE;
		break;
	case DECAL_BLEND_REVERSE_SUBTRACT:
		state.source_blend = DC_PVR_BLEND_ZERO;
		state.destination_blend = DC_PVR_BLEND_INVERSE_OTHER_COLOR;
		break;
	case DECAL_BLEND_ALPHA_MULTIPLY_ADD:
		state.source_blend = DC_PVR_BLEND_ONE;
		state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
		state.texture_alpha = 1;
		break;
	case DECAL_BLEND_MULTIPLY:
	case DECAL_BLEND_MIN:
		state.source_blend = DC_PVR_BLEND_OTHER_COLOR;
		state.destination_blend = DC_PVR_BLEND_ZERO;
		state.offset_color = 1;
		break;
	case DECAL_BLEND_DOUBLE_MULTIPLY:
		state.source_blend = DC_PVR_BLEND_OTHER_COLOR;
		state.destination_blend = DC_PVR_BLEND_OTHER_COLOR;
		state.offset_color = 1;
		break;
	default:
		return 0;
	}
#ifdef HALO_DC_NATIVE_DECALS_CHECK
	/* (a kept state of this run, from this frame: the one the device just made is the same) */
	if (slot->valid && slot->frame == dc_pvr_frames() && slot->map == map && slot->bitmap == bitmap &&
		slot->blend == blend && slot->layer == layer && memcmp(&slot->copy, &state, sizeof(state)) != 0)
	{
		if (check.wrong_state < 8)
			printf("halo: native decals check: a kept state differs from the device's (blend %d, bitmap %d)\n",
				blend, bitmap);
		check.wrong_state++;
	}
	check.states++;
#endif
	/* (kept for the frame, when its texture is a converted bitmap's: found by its header again) */
	slot->copy = state;
	slot->state = dc_pvr_state_compiled(&slot->copy);
	slot->scale[0] = scale[0];
	slot->scale[1] = scale[1];
	slot->frame = dc_pvr_frames();
	slot->map = (int32_t)map;
	slot->bitmap = (uint8_t)bitmap;
	slot->blend = (uint8_t)blend;
	slot->layer = (uint8_t)layer;
	header = dc_xbox_pvr_stage_header(0);
	slot->header = header;
	slot->valid = header != NULL && dc_xbox_pvr_header_texture(header, probe) != NULL;
	/* (phase DSQ: a double multiply decal's texel of "no change" is 128/255 in the Xbox; a 16-bit texture holds 119, 130 or 136
	for it (ARGB4444 0x77 or 0x88, RGB565 132/130/132), and the quad's 2x texel x frame was a visible square. The corner texel
	is that neutral for every decal of this blend (the border is the neutral); a corner far from 0.5 is no neutral: 0.5) */
	slot->neutral[0] = slot->neutral[1] = slot->neutral[2] = 0.5f;
#ifdef HALO_DC_DECAL_NEUTRAL
	if (slot->valid && blend == DECAL_BLEND_DOUBLE_MULTIPLY)
	{
		uint32_t pixel;

		if (dc_xbox_pvr_header_texel(header, 0, 0, &pixel))
		{
			int k;

			for (k = 0; k < 3; k++)
			{
				float value = (float)((pixel >> (16 - 8 * k)) & 255) * (1.0f / 255.0f);

				if (value >= 0.4f && value <= 0.6f)
					slot->neutral[k] = value;
			}
		}
	}
#endif
	run_use(slot, blend);
	return 1;
}

static inline uint32_t channel_byte(float value)
{
	long byte = (long)(value * 255.0f + 0.5f);

	return byte < 0 ? 0 : byte > 255 ? 255 : (uint32_t)byte;
}

/* (dc_native_decals_draw's decal_channels) */
static uint32_t channels(float red, float green, float blue, float alpha)
{
	return channel_byte(alpha) << 24 | channel_byte(red) << 16 | channel_byte(green) << 8 | channel_byte(blue);
}

/* the staged quads sent, each as two triangles (corners 0, 1, 3 and 3, 1, 2) as
dc_native_decals_draw sends them: a strip of four would be fewer vertices, but
the TA keeps one object pointer for each strip in each tile it touches and one
for four loose triangles, and a heavy fight's translucent decals pass the
object pointer buffer (112 KB) as strips, which the console does not survive
(strict: the render never ends; the soak of 4 views at 500 decals) */
static void send_quads(void)
{
	if (!walk.vertices)
		return;
	dc_pvr_kind = DC_PVR_KIND_DEVICE_RECIPE; dc_pvr_owner = NULL; /* (the TA census) */
	dc_pvr_triangles(walk.state, staged, walk.vertices);
	dc_xbox_pvr_native_drawn(walk.vertices / 3);
	walk.vertices = 0;
	dc_native_matrix_load(&walk.matrix);
}

void dc_decals_flush(void)
{
	send_quads();
}

#ifdef HALO_DC_NATIVE_DECALS_CHECK
static void check_expect(const struct dc_pvr_vertex *vertices, unsigned long count)
{
	if (expected_count + count <= sizeof(expected) / sizeof(expected[0]))
		memcpy(&expected[expected_count], vertices, count * sizeof(*vertices));
	expected_count += count;
}
#endif

static inline void emit_decal(const struct dc_decal_record *record, const void *vertices)
{
	const uint8_t *datum = record->datum;
	uint32_t color = *(const uint32_t *)(datum + DC_DECAL_DATUM_COLOR);
	unsigned long intensity = (*(const uint8_t *)(datum + DC_DECAL_DATUM_INTENSITY) * (color >> 24) + 127) >> 8;
	long quads = *(const int16_t *)(datum + DC_DECAL_DATUM_QUADS), count = quads * 4;
	const uint8_t *corners = vertices;
	float red = (uint8_t)(color >> 16) * (1.0f / 255.0f), green = (uint8_t)(color >> 8) * (1.0f / 255.0f);
	float blue = (uint8_t)color * (1.0f / 255.0f);
	float fade = (uint8_t)(255 - intensity) * (1.0f / 255.0f), keep = 1.0f - fade;
	unsigned long behind;
	uint32_t argb, offset = 0;
	long k, quad;

#ifdef HALO_DC_NATIVE_DECALS_CHECK
	expected_count = 0;
#endif
	if (!walk.ready || count < 4 || count > DC_DECAL_MAXIMUM_VERTICES)
		return;
	behind = dc_native_transform((const float *)corners, DC_DECAL_VERTEX_BYTES, count, scratch);
	if (behind == (unsigned long)count)
		return;
#ifdef HALO_DC_PROBE_DBP
	{
		extern long game_time_get(void);
		static unsigned long probe_near;
		float w = walk.depth[0] * record->center[0] + walk.depth[1] * record->center[1] +
			walk.depth[2] * record->center[2] + walk.depth[3];

		if (w < 1.5f && probe_near < 6000)
		{
			probe_near++;
			printf("halo: dbp: near decal tick %ld w %.3f centre %.2f %.2f %.2f r %.2f quads %ld behind %lu "
				"blend %d screen %.0f %.0f z %.3f scale %g\n", game_time_get(), (double)w,
				(double)record->center[0], (double)record->center[1], (double)record->center[2],
				(double)record->radius, quads, behind, (int)walk.blend, (double)scratch[0].x,
				(double)scratch[0].y, (double)scratch[0].z, (double)dc_native_depth_scale);
		}
	}
#endif
	switch (walk.blend)
	{
	case DECAL_BLEND_ALPHA_BLEND:
		argb = channels(red, green, blue, keep);
		break;
	case DECAL_BLEND_ALPHA_MULTIPLY_ADD:
		argb = channels(red * keep, green * keep, blue * keep, keep);
		break;
	case DECAL_BLEND_MULTIPLY:
	case DECAL_BLEND_MIN:
		argb = channels(red * keep, green * keep, blue * keep, 1.0f);
		offset = channels(1.0f - red * keep, 1.0f - green * keep, 1.0f - blue * keep, 0.0f);
		break;
	case DECAL_BLEND_DOUBLE_MULTIPLY:
#ifndef HALO_DC_DECAL_NEUTRAL
		argb = channels(red * keep, green * keep, blue * keep, 1.0f);
		offset = channels(0.5f * (1.0f - red * keep), 0.5f * (1.0f - green * keep),
			0.5f * (1.0f - blue * keep), 0.0f);
#else
		{
			/* (phase DSQ: the colour scaled down where the neutral is above 0.5, so that neutral x colour + offset is exactly
			0.5 whatever the texture's format held the neutral as: the offset is 0.5 - neutral x colour, never negative) */
			float scale_r = walk.neutral[0] > 0.5f ? 0.5f / walk.neutral[0] : 1.0f;
			float scale_g = walk.neutral[1] > 0.5f ? 0.5f / walk.neutral[1] : 1.0f;
			float scale_b = walk.neutral[2] > 0.5f ? 0.5f / walk.neutral[2] : 1.0f;
			float vr = red * keep * scale_r, vg = green * keep * scale_g, vb = blue * keep * scale_b;

			argb = channels(vr, vg, vb, 1.0f);
			offset = channels(0.5f - walk.neutral[0] * vr, 0.5f - walk.neutral[1] * vg, 0.5f - walk.neutral[2] * vb, 0.0f);
		}
#endif
		break;
	default:
		argb = channels(red * keep, green * keep, blue * keep, 1.0f);
		break;
	}

	for (quad = 0; quad < quads; quad++)
	{
		const struct dc_native_vertex *v = &scratch[quad * 4];
		const uint8_t *quad_corners = corners + quad * 4 * DC_DECAL_VERTEX_BYTES;
		float uv[4][2];

		/* (the corners' coordinates, as dc_native_decals_draw makes them: the
		normalized shorts times the texture's scale) */
		for (k = 0; k < 4; k++)
		{
			uint32_t texcoord = *(const uint32_t *)(quad_corners + k * DC_DECAL_VERTEX_BYTES + 12);

			uv[k][0] = (float)(short)(texcoord & 0xFFFF) * (1.0f / 32767.0f) * walk.scale[0];
			uv[k][1] = (float)(short)(texcoord >> 16) * (1.0f / 32767.0f) * walk.scale[1];
		}
		if (v[0].clip[2] >= 0.0f && v[1].clip[2] >= 0.0f && v[2].clip[2] >= 0.0f && v[3].clip[2] >= 0.0f)
		{
			/* (wholly in front of the eye: two triangles, staged) */
			static const unsigned char order[6] = { 0, 1, 3, 3, 1, 2 };
			struct dc_pvr_vertex corner[4], *out;

			if (walk.vertices + 6 > STAGE_LIMIT)
				send_quads();
			out = &staged[walk.vertices];
			for (k = 0; k < 4; k++)
			{
				corner[k].x = v[k].x;
				corner[k].y = v[k].y;
				corner[k].z = v[k].z * DECAL_DEPTH_NUDGE;
				corner[k].u = uv[k][0];
				corner[k].v = uv[k][1];
				corner[k].argb = argb;
				corner[k].offset_argb = offset;
			}
			for (k = 0; k < 6; k++)
				out[k] = corner[order[k]];
			walk.vertices += 6;
#ifdef HALO_DC_PROBE_DCL
			if (dcl_current)
				dcl_current->staged++;
#endif
#ifdef HALO_DC_NATIVE_DECALS_CHECK
			check_expect(out, 6);
#endif
		}
		else
		{
			/* (across the near plane, or behind it: as dc_native_decals_draw
			cuts it, the sends in order) */
			static const uint16_t strip[4] = { 0, 1, 3, 2 };
			struct dc_native_strip_attributes attributes;
			struct dc_pvr_vertex triangles[12];
			unsigned long written, index;

			memset(&attributes, 0, sizeof(attributes));
			attributes.uv = &uv[0][0];
			attributes.uv_stride = sizeof(uv[0]);
			attributes.argb_constant = argb;
			attributes.offset_argb = offset;
			written = dc_native_strip_triangles(v, strip, 4, &attributes, triangles);
#ifdef HALO_DC_PROBE_DCL
			if (dcl_current)
				dcl_current->clipped++;
#endif
			if (!written)
				continue;
#ifdef HALO_DC_PROBE_DBP
			{
				static unsigned long probe_clipped, probe_scaled;

				probe_clipped++;
				if (dc_native_depth_scale != 1.0f)
					probe_scaled++;
				if (dc_native_depth_scale != 1.0f && probe_scaled <= 40)
					printf("halo: dbp: clipped decal drawn at depth scale %g (%lu of %lu clipped)\n",
						(double)dc_native_depth_scale, probe_scaled, probe_clipped);
			}
#endif
			for (index = 0; index < written; index++)
				triangles[index].z *= DECAL_DEPTH_NUDGE;
#ifdef HALO_DC_NATIVE_DECALS_CHECK
			check_expect(triangles, written);
#endif
			if (stage_clips)
			{
				/* (phase DCL2, --decals-native-clip: a cut quad's triangles staged in their place, one send for the run's
				quads and them: the same vertices in the same order, a call and a flush each fewer) */
				if (walk.vertices + written > STAGE_LIMIT)
					send_quads();
				memcpy(&staged[walk.vertices], triangles, written * sizeof(triangles[0]));
				walk.vertices += written;
			}
			else
			{
				send_quads();
				dc_pvr_kind = DC_PVR_KIND_DEVICE_RECIPE; dc_pvr_owner = NULL;
				dc_pvr_triangles(walk.state, triangles, written);
				dc_xbox_pvr_native_drawn(written / 3);
				dc_native_matrix_load(&walk.matrix);
			}
		}
	}
}

void dc_decals_emit(const struct dc_decal_record *record, const void *vertices)
{
	emit_decal(record, vertices);
}

#if defined(HALO_DC_DECALS_NATIVE) || defined(HALO_DC_DECALS_NATIVE_AB) || defined(HALO_DC_DECALS_NATIVE_CHECK)
/* ---------- phase DCL: a layer's decals of a cluster in one pass (build.py --decals-native)

What rasterizer_xbox_decals.c's loop did a decal with three calls into three units and the device's state in
between: the set the view's eye is in looked up for each decal (dc_hv_decal_hidden: the eye compared, the view's
record found), the sphere's test (dc_decals_visible), the run's state compared, the emit. Here the set is found once,
and the decals' tests, the run's state and the emit are one loop in one unit, the same arithmetic in the same order (the
inlines above): the same decals, in the same order, in the same runs, the same TA words. The next record is fetched
while this one is worked, and a drawn decal's datum and corners while its run's state is looked at. The game's side is
its two hooks: the device's state for a layer (set where its first decal draws) and for a run the kept states do not
hold */
static void dc_decals_pass_run(int index, struct dc_decal_pass *pass)
{
	const struct dc_decal_record *record;
	const uint8_t *vertex_data = pass->vertex_data;
	const int layer = pass->layer;
	unsigned long drawn = 0, quads = 0;
	int first = 1;
#ifdef HALO_DC_HV_DECALS
	const uint8_t *bits = dc_hv_decal_view();
#endif

#ifdef HALO_DC_PROBE_DCL
	dcl_passes++;
	dcl_tick();
#endif
#ifdef HALO_DC_PROBE_N143_COUNT
	n143c_frame();
	n143c.passes++;
#endif
	stage_clips = DC_DECALS_NATIVE_CLIP;
	for (; index >= 0; index = record->next)
	{
		record = &dc_decal_records[index];
		if (record->next >= 0)
			__builtin_prefetch(&dc_decal_records[record->next]);
#ifdef HALO_DC_PROBE_DCL
		dcl_current = dcl_find(layer, record->map, record->blend == 0xFF ? 99 : record->blend);
		dcl_current->listed++;
#endif
#ifdef HALO_DC_PROBE_N143_COUNT
		n143c.listed++;
#endif
#ifdef HALO_DC_HV_DECALS
		/* (a decal on structure the set hides: every meshlet it lies on has its bit clear; none noted, always drawn) */
		if (bits)
		{
			const struct dc_hv_decal_meshlets *noted = &dc_hv_decals[index];
			unsigned long count = noted->count, k;

			for (k = 0; k < count; k++)
				if (bits[noted->meshlet[k] >> 3] >> (noted->meshlet[k] & 7) & 1)
					break;
			if (count && k == count)
			{
				dc_hv_decal_counts[1]++;
#ifdef HALO_DC_PROBE_DCL
				dcl_current->hv++;
#endif
				continue;
			}
		}
#endif
		if (!decal_visible(record))
		{
#ifdef HALO_DC_PROBE_DCL
			dcl_current->sphere++;
#endif
			continue;
		}
		__builtin_prefetch(record->datum);
		__builtin_prefetch(vertex_data + record->offset);
		__builtin_prefetch(vertex_data + record->offset + 32);
		if (first)
		{
			first = 0;
			pass->set_up();
		}
		if (*pass->blend != record->blend || *pass->group != record->map || *pass->bitmap != (char)record->bitmap)
		{
			send_quads();
#ifdef HALO_DC_PROBE_DCL
			dcl_current->runs++;
#endif
#ifdef HALO_DC_PROBE_N143_COUNT
			n143c.runs++;
#endif
			if (!dc_decals_run_kept(layer, record->map, record->bitmap, record->blend))
			{
				/* (the state the device makes of the run, kept for the frame) */
				pass->bind(record);
				dc_decals_run_begin(layer, record->map, record->bitmap, record->blend);
			}
			else
			{
				*pass->blend = record->blend;
				*pass->group = record->map;
				*pass->bitmap = (char)record->bitmap;
			}
		}
#ifdef HALO_DC_PROBE_N135_COUNT
		halo_dc_n135_decal(record->center, record->radius); /* (PROBE, phase N135: dc_n135_probe.c) */
#endif
		emit_decal(record, vertex_data + record->offset);
#ifdef HALO_DC_PROBE_DCL
		dcl_current->drawn++;
#endif
#ifdef HALO_DC_PROBE_N143_COUNT
		n143c_drawn(record);
#endif
		drawn++;
		if (pass->statistics)
			quads += (unsigned long)*(const int16_t *)((const uint8_t *)record->datum + DC_DECAL_DATUM_QUADS);
	}
	stage_clips = 0;
	pass->drawn += drawn;
	pass->quads += quads;
}

#ifdef HALO_DC_DECALS_NATIVE_CHECK
/* (the check: dc_pvr.c's digest of the words the triangles' sender takes) */
extern unsigned long dc_pvr_digest_on, dc_pvr_digest_words;
extern uint32_t dc_pvr_digest;
extern int dc_pvr_digest_notag;
void dc_pvr_digest_header_forget(void);

static struct
{
	unsigned long passes, differ, words;
} pass_check;

void dc_decals_pass_check_report(void)
{
	printf("halo: decals native check: %lu passes, %lu TA words compared, %lu passes DIFFER\n", pass_check.passes,
		pass_check.words, pass_check.differ);
}

/* one cluster's decals drawn both ways, each digested from a fresh run (the keys forgotten, the last header forgotten,
the staged quads sent before and after): the game's walk (pass->old_walk) and this pass; the words they send compared.
Both draw (the picture is not this run's) */
void dc_decals_pass(int index, struct dc_decal_pass *pass)
{
	unsigned long saved_on = dc_pvr_digest_on, saved_words = dc_pvr_digest_words;
	uint32_t saved_digest = dc_pvr_digest, digest[2];
	unsigned long words[2];
	int way;

	send_quads();
	for (way = 0; way < 2; way++)
	{
		*pass->blend = -1;
		*pass->group = -1;
		*pass->bitmap = -1;
		dc_pvr_digest_header_forget();
		dc_pvr_digest = 2166136261u;
		dc_pvr_digest_words = 0;
		dc_pvr_digest_on = 1;
		dc_pvr_digest_notag = 1; /* (the words, not how many calls carried them) */
		if (way == 0)
			pass->old_walk(index, pass->vertex_data);
		else
			dc_decals_pass_run(index, pass);
		send_quads();
		dc_pvr_digest_on = 0;
		dc_pvr_digest_notag = 0;
		digest[way] = dc_pvr_digest;
		words[way] = dc_pvr_digest_words;
	}
	dc_pvr_digest_on = saved_on;
	dc_pvr_digest = saved_digest;
	dc_pvr_digest_words = saved_words;
	pass_check.passes++;
	pass_check.words += words[1];
	if (digest[0] != digest[1] || words[0] != words[1])
	{
		if (pass_check.differ < 8)
			printf("halo: decals native check: DIFFERENCE: layer %d, the walk's %lu words %08lx, the pass's %lu words %08lx\n",
				pass->layer, words[0], (unsigned long)digest[0], words[1], (unsigned long)digest[1]);
		pass_check.differ++;
	}
	if (!(pass_check.passes & 255))
		dc_decals_pass_check_report();
}
#else
void dc_decals_pass(int index, struct dc_decal_pass *pass)
{
	dc_decals_pass_run(index, pass);
}
#endif
#endif

#ifdef HALO_DC_NATIVE_DECALS_CHECK
/* ---------- the check

dc_native_decals_draw is the game's path. Given one decal with the texture and
state a decal of the run has, it draws into dc_native_decals_capture what it
would send; the decal the walk emits is compared with it word for word (its
second triangle, the same words in the same order). A decal the walk leaves out
is verified: by the range test, the same formula on the corners; by the view,
every triangle the game's path would send beyond one edge of the view's
rectangle */
static void check_print(void)
{
	printf("halo: native decals check: %lu decals compared, %lu left out by range, %lu by the view (%lu "
		"triangles checked off the view), %lu empty, %lu WRONG, %lu hidden but reaching the view, %lu runs' states "
		"(%lu not the kept one)\n", check.decals, check.hidden_range, check.hidden_view, check.triangles, check.empty,
		check.wrong, check.wrong_hidden, check.states, check.wrong_state);
}

void dc_decals_check_report(void)
{
	check_print();
}

static unsigned long check_old(const struct dc_decal_record *record, const void *vertices, int blend, int layer,
	struct dc_pvr_vertex *out, unsigned long capacity)
{
	struct dc_native_decal decal;
	extern struct dc_pvr_vertex *dc_native_decals_capture;
	extern unsigned long dc_native_decals_captured;
	const uint8_t *datum = record->datum;
	uint32_t color = *(const uint32_t *)(datum + DC_DECAL_DATUM_COLOR);
	unsigned long intensity = (*(const uint8_t *)(datum + DC_DECAL_DATUM_INTENSITY) * (color >> 24) + 127) >> 8;

	(void)capacity;
	decal.vertices = vertices;
	decal.vertex_count = (short)(4 * *(const int16_t *)(datum + DC_DECAL_DATUM_QUADS));
	decal.color[0] = (unsigned char)(color >> 16);
	decal.color[1] = (unsigned char)(color >> 8);
	decal.color[2] = (unsigned char)color;
	decal.color[3] = (unsigned char)(255 - intensity);
	dc_native_decals_capture = out;
	dc_native_decals_captured = 0;
	dc_native_decals_draw((short)blend, (short)layer, &decal, 1);
	dc_native_decals_capture = NULL;
	dc_native_matrix_load(&walk.matrix);
	return dc_native_decals_captured;
}

/* the walk's decal, compared with the game's path (after dc_decals_emit) */
void dc_decals_check_emitted(const struct dc_decal_record *record, const void *vertices, int layer)
{
	static struct dc_pvr_vertex old[DC_DECAL_MAXIMUM_VERTICES * 3 + 12] __attribute__((aligned(32)));
	unsigned long count = check_old(record, vertices, walk.blend, layer, old, sizeof(old) / sizeof(old[0]));

	check.decals++;
	if (count != expected_count || memcmp(old, expected, count * sizeof(old[0])))
	{
		if (check.wrong < 8)
		{
			unsigned long k;

			printf("halo: native decals check: a decal differs (blend %d, %lu vertices against %lu)\n", walk.blend,
				expected_count, count);
			for (k = 0; k < count && k < expected_count; k++)
			{
				if (memcmp(&old[k], &expected[k], sizeof(old[0])))
				{
					printf("halo:   vertex %lu: old %g %g %g %g %g %08lx %08lx, new %g %g %g %g %g %08lx %08lx\n", k,
						old[k].x, old[k].y, old[k].z, old[k].u, old[k].v, (unsigned long)old[k].argb,
						(unsigned long)old[k].offset_argb, expected[k].x, expected[k].y, expected[k].z, expected[k].u,
						expected[k].v, (unsigned long)expected[k].argb, (unsigned long)expected[k].offset_argb);
					break;
				}
			}
		}
		check.wrong++;
	}
	if (!count)
		check.empty++;
	if (!(++check.total & 1023))
		check_print();
}

/* a decal the walk left out: its centre and radius are the corners' as the
game's path measures them, and, if the view left it out, nothing it would
send reaches the view */
void dc_decals_check_hidden(const struct dc_decal_record *record, const void *vertices)
{
	const uint8_t *corners = vertices;
	const uint8_t *datum = record->datum;
	long count = 4 * *(const int16_t *)(datum + DC_DECAL_DATUM_QUADS), k;
	float center[3] = { 0.0f, 0.0f, 0.0f }, radius = 0.0f, depth, range;
	struct dc_native_strip_attributes attributes;
	struct dc_pvr_vertex triangles[12];
	unsigned long behind;

	if (!(++check.total & 1023))
		check_print();
	if (record->blend == 0xFF || count < 4 || count > DC_DECAL_MAXIMUM_VERTICES)
	{
		check.ignored++;
		return;
	}
	/* (dc_native_decals_draw's measure) */
	for (k = 0; k < count; k++)
	{
		const float *p = (const float *)(corners + k * DC_DECAL_VERTEX_BYTES);

		center[0] += p[0];
		center[1] += p[1];
		center[2] += p[2];
	}
	center[0] /= (float)count;
	center[1] /= (float)count;
	center[2] /= (float)count;
	for (k = 0; k < count; k++)
	{
		const float *p = (const float *)(corners + k * DC_DECAL_VERTEX_BYTES);
		float dx = p[0] - center[0], dy = p[1] - center[1], dz = p[2] - center[2];
		float distance = sqrtf(dx * dx + dy * dy + dz * dz);

		if (distance > radius)
			radius = distance;
	}
	if (memcmp(center, record->center, sizeof(center)) || radius != record->radius)
	{
		if (check.wrong_hidden < 8)
			printf("halo: native decals check: a record's centre or radius is not the corners'\n");
		check.wrong_hidden++;
		return;
	}
	depth = walk.depth[0] * center[0] + walk.depth[1] * center[1] + walk.depth[2] * center[2] + walk.depth[3];
	range = radius * walk.range_per_radius;
	range = range < walk.nearest ? walk.nearest : range > walk.farthest ? walk.farthest : range;
	if (depth > range + radius || depth < -radius)
	{
		check.hidden_range++;
		return;
	}
	check.hidden_view++;
	/* (the triangles the game's path would send, each wholly beyond one edge) */
	dc_native_matrix_load(&walk.matrix);
	behind = dc_native_transform((const float *)corners, DC_DECAL_VERTEX_BYTES, count, scratch);
	if (behind == (unsigned long)count)
		return;
	memset(&attributes, 0, sizeof(attributes));
	for (k = 0; k + 3 < count; k += 4)
	{
		uint16_t strip[4] = { (uint16_t)k, (uint16_t)(k + 1), (uint16_t)(k + 3), (uint16_t)(k + 2) };
		unsigned long written = dc_native_strip_triangles(scratch, strip, 4, &attributes, triangles), index;

		for (index = 0; index + 2 < written; index += 3)
		{
			int edge, beyond = 0;

			check.triangles++;
			for (edge = 0; edge < 4 && !beyond; edge++)
			{
				int vertex;

				beyond = 1;
				for (vertex = 0; vertex < 3 && beyond; vertex++)
				{
					float value = edge & 2 ? triangles[index + vertex].y : triangles[index + vertex].x;

					beyond = edge & 1 ? value > walk.high[edge >> 1] : value < walk.low[edge >> 1];
				}
			}
			if (!beyond)
			{
				if (check.wrong_hidden < 8)
					printf("halo: native decals check: a decal left out by the view reaches it\n");
				check.wrong_hidden++;
				return;
			}
		}
	}
}
#else
void dc_decals_check_report(void)
{
}
#endif

#endif
