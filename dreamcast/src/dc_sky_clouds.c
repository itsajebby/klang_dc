/*
DC_SKY_CLOUDS.C

Phase CLB (build.py --sky-cloud-deck; the project plan D204; an internal note): the afternoon sky's clouds,
moving, over the baked dome (dc_sky_dome.c), which the converter baked without them (sky_bake.py --clouds).

The Xbox draws them as a part of the sky model of their own: a flattened dome of 29 vertices with a planar projection, a
chicago shader of two maps, the cloud mask (A8, static) and the clouds (tiled 6x, u sliding one tile a period), colour and
alpha multiplied, alpha-blended over the sky. The converter keeps that deck as a record (convert_map/sky_deck.py: its
vertices, cut where a triangle spans more than 40 degrees of sky, and the maps' parameters). Here it is drawn from the
eye, the vertices through the view's matrix as the dome's are (so each pixel's 1/w is between the dome's and the
terrain's: the deck is scaled to 1,583 to 7,600 out, the dome 8,000), in the translucent list, in three passes of the
frame's own alpha (the passes the material compiler's plan_destination_alpha makes for these clouds, the project log,
"The sky's layers of several maps, native": CL's design built the colour in the PVR's secondary accumulation buffer, which
the real PVR keeps but Flycast ignores in a presorted translucent list, as KOS's is; the frame's alpha does not need it):
  1. the frame's alpha cleared under the deck: untextured (1, 1, 1, 0), ZERO / OTHER_COLOR;
  2. the mask: black, its alpha, ONE / INVERSE_SOURCE_ALPHA: the frame times (1 - a), its alpha a;
  3. the clouds, alpha 0, DESTINATION_ALPHA / ONE: added times the frame's alpha, so C x a + frame x (1 - a): the Xbox's.
The deck's triangles do not overlap on the screen (it is a surface seen once from its centre), so each pass is one draw
of the visible triangles, three headers, and the translucent list keeps the draws' order.

Phase N131's SKY (build.py --sky-strips, or the A/B window of --small-wins-n131-ab; dc_sky_dome.c the same): the deck's
triangles chained into strips once, when its record is read (greedy, by shared edges), and each pass sent as those
strips' runs through dc_pvr_strips, not three vertices a triangle. The same triangles (a strip's triangle is the
record's three corners), the same left out (a run ends where a triangle fails the tests); their order within a pass
differs, which the deck's not overlapping on the screen makes the same picture: tier 1.
*/

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dc_native.h"
#include "dc_pvr.h"
#include "dc_sky_clouds.h"
#include "dc_xbox_pvr.h"

/* port: phase SW4's LS (build.py --sky-lean, off until its console A/B; dc_sky_dome.c): the deck's triangles judged by
their corners' outcodes, made once a view; the mask's (u, v) made once while its inputs hold (a map's), the clouds' once
while theirs do (a frame's: every view of it slides them alike). The same values, the same runs: the TA's words the same */
#if defined(HALO_DC_SKY_LEAN) || defined(HALO_DC_PROBE_SW4)
#include "dc_bench.h"
#include "dc_sky_dome.h"
#define SKY_LEAN_BUILT 1
#ifdef HALO_DC_PROBE_SW4
#define SKY_LEAN DC_SW4(DC_SW4_SKY_LEAN)
#else
#define SKY_LEAN 1
#endif
#endif

#define DECK_BITMAP_INDEX 2
#define DECK_MAGIC 0x314B4443UL
#define DECK_BLOCK_SIZE 1664
#define DECK_MAXIMUM_VERTICES 64
#define DECK_MAXIMUM_TRIANGLES 64
#define SLIDE_FUNCTION 6

#if defined(HALO_DC_SKY_STRIPS)
#include "dc_bench.h"
#define SKY_STRIPS_BUILT 1
#define SKY_STRIPS 1
#elif defined(HALO_DC_SMALL_WINS_N131_AB)
#include "dc_bench.h"
#define SKY_STRIPS_BUILT 1
#define SKY_STRIPS DC_AB3(DC_AB3_SKY_STRIPS)
#endif

struct deck_axis
{
	unsigned char function;
	float period, phase, scale;
};

static struct
{
	/* the record read for this map and sky: opens is dc_xbox_pvr_map_opens' when it was read */
	unsigned long opens;
	long model;
	int state; /* 0 not read, 1 read, -1 none or unreadable */
	unsigned short vertex_count, triangle_count;
	long mask_datum, clouds_datum;
	float mask_map[4], clouds_map[4]; /* scale u, v, offset u, v */
	struct deck_axis slide[2];
	float positions[DECK_MAXIMUM_VERTICES][3];
	float uvs[DECK_MAXIMUM_VERTICES][2];
	unsigned char corners[DECK_MAXIMUM_TRIANGLES][3];
	unsigned char block[DECK_BLOCK_SIZE] __attribute__((aligned(32)));
	/* the view's vertices, and the passes' */
	float view_positions[DECK_MAXIMUM_VERTICES][3];
	struct dc_native_vertex transformed[DECK_MAXIMUM_VERTICES] __attribute__((aligned(32)));
	struct dc_pvr_vertex sends[DECK_MAXIMUM_TRIANGLES * 3];
	unsigned char sent_vertex[DECK_MAXIMUM_TRIANGLES * 3];
	unsigned long views, triangles;
#ifdef SKY_LEAN_BUILT
	/* (LS) the view's outcodes; the inputs the kept (u, v) were made from (as bits; valid 0 none) */
	unsigned char codes[DECK_MAXIMUM_VERTICES];
	int mask_valid, clouds_valid;
	float mask_key[6], clouds_key[6];
#endif
#ifdef SKY_STRIPS_BUILT
	/* (SKY) the strips: strip_count of them, each strip_length[s] indices from strip_first[s] in strip_indices; the
	passes' (u, v) by vertex */
	unsigned long strip_count;
	unsigned short strip_first[DECK_MAXIMUM_TRIANGLES], strip_length[DECK_MAXIMUM_TRIANGLES];
	uint16_t strip_indices[DECK_MAXIMUM_TRIANGLES * 3];
	float mask_uv[DECK_MAXIMUM_VERTICES][2], clouds_uv[DECK_MAXIMUM_VERTICES][2];
#endif
} deck;

#ifdef SKY_STRIPS_BUILT
/* the unused triangle with corners p and q (and not used[]), its third corner in *third; -1 none */
static long deck_triangle_across(unsigned char const *used, unsigned p, unsigned q, unsigned *third)
{
	unsigned long k;

	for (k = 0; k < deck.triangle_count; k++)
	{
		unsigned char const *c = deck.corners[k];
		int i;

		if (used[k])
			continue;
		for (i = 0; i < 3; i++)
		{
			if ((c[i] == p && c[(i + 1) % 3] == q) || (c[i] == q && c[(i + 1) % 3] == p))
			{
				*third = c[(i + 2) % 3];
				return (long)k;
			}
		}
	}
	return -1;
}

/* the deck's triangles chained into strips: from each unused triangle, of its three turns the one whose strip runs
longest, extended across the strip's last edge while a triangle is there */
static void deck_make_strips(void)
{
	unsigned char used[DECK_MAXIMUM_TRIANGLES];
	unsigned long k, at = 0;

	memset(used, 0, sizeof(used));
	deck.strip_count = 0;
	for (k = 0; k < deck.triangle_count; k++)
	{
		uint16_t best[DECK_MAXIMUM_TRIANGLES + 2];
		unsigned char best_triangles[DECK_MAXIMUM_TRIANGLES];
		unsigned long best_length = 0, t;
		int turn;

		if (used[k])
			continue;
		for (turn = 0; turn < 3; turn++)
		{
			unsigned char trial[DECK_MAXIMUM_TRIANGLES], triangles[DECK_MAXIMUM_TRIANGLES];
			uint16_t chain[DECK_MAXIMUM_TRIANGLES + 2];
			unsigned long length = 3;
			unsigned third;
			long next;

			memcpy(trial, used, sizeof(trial));
			trial[k] = 1;
			triangles[0] = (unsigned char)k;
			chain[0] = deck.corners[k][turn];
			chain[1] = deck.corners[k][(turn + 1) % 3];
			chain[2] = deck.corners[k][(turn + 2) % 3];
			while ((next = deck_triangle_across(trial, chain[length - 2], chain[length - 1], &third)) >= 0)
			{
				trial[next] = 1;
				triangles[length - 2] = (unsigned char)next;
				chain[length++] = (uint16_t)third;
			}
			if (length > best_length)
			{
				best_length = length;
				memcpy(best, chain, length * sizeof(chain[0]));
				memcpy(best_triangles, triangles, length - 2);
			}
		}
		for (t = 0; t + 2 < best_length; t++)
			used[best_triangles[t]] = 1;
		deck.strip_first[deck.strip_count] = (unsigned short)at;
		deck.strip_length[deck.strip_count++] = (unsigned short)best_length;
		memcpy(&deck.strip_indices[at], best, best_length * sizeof(best[0]));
		at += best_length;
	}
}
#endif

static float read_float(unsigned char const *at)
{
	float value;

	memcpy(&value, at, sizeof(value));
	return value;
}

static unsigned long read_u32(unsigned char const *at)
{
	return (unsigned long)at[0] | (unsigned long)at[1] << 8 | (unsigned long)at[2] << 16 | (unsigned long)at[3] << 24;
}

/* the deck's block (convert_map/sky_deck.py's format) for the sky's model */
static int deck_read(long model_tag_index)
{
	unsigned char const *block = deck.block;
	unsigned long k, at;

	deck.model = model_tag_index;
	deck.opens = dc_xbox_pvr_map_opens();
	deck.state = -1;
#ifdef SKY_LEAN_BUILT
	deck.mask_valid = deck.clouds_valid = 0; /* (LS: the vertices' (u, v) are read anew) */
#endif
	if (!dc_xbox_pvr_record_tail(model_tag_index, DECK_BITMAP_INDEX, 0, DECK_BLOCK_SIZE, deck.block) ||
		read_u32(block) != DECK_MAGIC)
	{
		printf("halo: sky clouds: no deck record for sky model %ld\n", model_tag_index);
		return 0;
	}
	deck.vertex_count = (unsigned short)(block[4] | block[5] << 8);
	deck.triangle_count = (unsigned short)(block[6] | block[7] << 8);
	if (!deck.vertex_count || deck.vertex_count > DECK_MAXIMUM_VERTICES || !deck.triangle_count ||
		deck.triangle_count > DECK_MAXIMUM_TRIANGLES)
	{
		return 0;
	}
	deck.mask_datum = (long)read_u32(block + 8);
	deck.clouds_datum = (long)read_u32(block + 12);
	for (k = 0; k < 4; k++)
	{
		deck.mask_map[k] = read_float(block + 16 + 4 * k);
		deck.clouds_map[k] = read_float(block + 32 + 4 * k);
	}
	for (k = 0; k < 2; k++)
	{
		unsigned char const *axis = block + 48 + 16 * k;

		deck.slide[k].function = axis[0];
		deck.slide[k].period = read_float(axis + 4);
		deck.slide[k].phase = read_float(axis + 8);
		deck.slide[k].scale = read_float(axis + 12);
	}
	at = 80;
	for (k = 0; k < deck.vertex_count; k++, at += 20)
	{
		deck.positions[k][0] = read_float(block + at);
		deck.positions[k][1] = read_float(block + at + 4);
		deck.positions[k][2] = read_float(block + at + 8);
		deck.uvs[k][0] = read_float(block + at + 12);
		deck.uvs[k][1] = read_float(block + at + 16);
	}
	for (k = 0; k < deck.triangle_count; k++, at += 3)
	{
		if (block[at] >= deck.vertex_count || block[at + 1] >= deck.vertex_count || block[at + 2] >= deck.vertex_count)
			return 0;
		deck.corners[k][0] = block[at];
		deck.corners[k][1] = block[at + 1];
		deck.corners[k][2] = block[at + 2];
	}
	deck.state = 1;
#ifdef SKY_STRIPS_BUILT
	deck_make_strips();
	printf("halo: sky clouds: %lu strips\n", deck.strip_count);
#endif
	printf("halo: sky clouds: deck read: %u vertices, %u triangles, mask %lx clouds %lx\n",
		(unsigned)deck.vertex_count, (unsigned)deck.triangle_count, (unsigned long)deck.mask_datum,
		(unsigned long)deck.clouds_datum);
	return 1;
}

/* an axis's offset at time t: the shader's function of (phase + t) / period times its scale (only the slide, the
fraction of its argument, is made by the converter); none for a function under 2 (the converter keeps it at 0) */
static float slide_offset(struct deck_axis const *axis, float t)
{
	float x;

	if (axis->function != SLIDE_FUNCTION || axis->period == 0.0f)
		return 0.0f;
	x = (axis->phase + t) / axis->period;
	return (x - floorf(x)) * axis->scale;
}

static int deck_triangle_outside(
	struct dc_native_vertex const *a,
	struct dc_native_vertex const *b,
	struct dc_native_vertex const *c,
	float const low[2],
	float const high[2])
{
	return (a->x < low[0] && b->x < low[0] && c->x < low[0]) ||
		(a->x > high[0] && b->x > high[0] && c->x > high[0]) ||
		(a->y < low[1] && b->y < low[1] && c->y < low[1]) ||
		(a->y > high[1] && b->y > high[1] && c->y > high[1]);
}

#ifdef SKY_STRIPS_BUILT
/* the three passes as the triangles' path sends them, each as the strips' runs of the triangles that pass its tests */
static int deck_strips_draw(
	float const low[2],
	float const high[2],
	struct dc_pvr_texture const *mask,
	struct dc_pvr_texture const *clouds,
	float const mask_scale[2],
	float const clouds_scale[2],
	float offset_u,
	float offset_v)
{
	struct dc_pvr_run runs[DECK_MAXIMUM_TRIANGLES];
	struct dc_native_strip_attributes attributes;
	struct dc_pvr_state state;
	unsigned long run_count = 0, drawn = 0, s, k;

	for (s = 0; s < deck.strip_count; s++)
	{
		uint16_t const *indices = &deck.strip_indices[deck.strip_first[s]];
		unsigned long t, first = 0, length = 0, triangles = deck.strip_length[s] - 2u;

		for (t = 0; t <= triangles; t++)
		{
			int pass = 0;

#ifdef SKY_LEAN_BUILT
			if (SKY_LEAN)
				pass = t < triangles &&
					!DC_SKY_FAILS(deck.codes[indices[t]], deck.codes[indices[t + 1]], deck.codes[indices[t + 2]]);
			else
#endif
			if (t < triangles)
			{
				struct dc_native_vertex const *a = &deck.transformed[indices[t]];
				struct dc_native_vertex const *b = &deck.transformed[indices[t + 1]];
				struct dc_native_vertex const *c = &deck.transformed[indices[t + 2]];

				pass = !(a->clip[2] < 0.0f || b->clip[2] < 0.0f || c->clip[2] < 0.0f ||
					deck_triangle_outside(a, b, c, low, high));
			}
			if (pass)
			{
				if (!length)
					first = t;
				length++;
				continue;
			}
			if (length)
			{
				runs[run_count].first = deck.strip_first[s] + first;
				runs[run_count++].count = length + 2;
				drawn += length;
				length = 0;
			}
		}
	}
	deck.views++;
	if (!run_count)
		return 1;
	deck.triangles += drawn;
#ifdef SKY_LEAN_BUILT
	if (SKY_LEAN)
	{
		float mask_key[6], clouds_key[6];

		mask_key[0] = deck.mask_map[0];
		mask_key[1] = deck.mask_map[1];
		mask_key[2] = deck.mask_map[2];
		mask_key[3] = deck.mask_map[3];
		mask_key[4] = mask_scale[0];
		mask_key[5] = mask_scale[1];
		clouds_key[0] = deck.clouds_map[0];
		clouds_key[1] = deck.clouds_map[1];
		clouds_key[2] = offset_u;
		clouds_key[3] = offset_v;
		clouds_key[4] = clouds_scale[0];
		clouds_key[5] = clouds_scale[1];
		if (!deck.mask_valid || memcmp(mask_key, deck.mask_key, sizeof(mask_key)))
		{
			for (k = 0; k < deck.vertex_count; k++)
			{
				deck.mask_uv[k][0] = (deck.mask_map[0] * deck.uvs[k][0] + deck.mask_map[2]) * mask_scale[0];
				deck.mask_uv[k][1] = (deck.mask_map[1] * deck.uvs[k][1] + deck.mask_map[3]) * mask_scale[1];
			}
			memcpy(deck.mask_key, mask_key, sizeof(mask_key));
			deck.mask_valid = 1;
		}
		if (!deck.clouds_valid || memcmp(clouds_key, deck.clouds_key, sizeof(clouds_key)))
		{
			for (k = 0; k < deck.vertex_count; k++)
			{
				deck.clouds_uv[k][0] = (deck.clouds_map[0] * deck.uvs[k][0] + offset_u) * clouds_scale[0];
				deck.clouds_uv[k][1] = (deck.clouds_map[1] * deck.uvs[k][1] + offset_v) * clouds_scale[1];
			}
			memcpy(deck.clouds_key, clouds_key, sizeof(clouds_key));
			deck.clouds_valid = 1;
		}
	}
	else
	{
		deck.mask_valid = deck.clouds_valid = 0; /* (the arrays are written below from this view's inputs) */
	}
	if (!SKY_LEAN)
#endif
	for (k = 0; k < deck.vertex_count; k++)
	{
		deck.mask_uv[k][0] = (deck.mask_map[0] * deck.uvs[k][0] + deck.mask_map[2]) * mask_scale[0];
		deck.mask_uv[k][1] = (deck.mask_map[1] * deck.uvs[k][1] + deck.mask_map[3]) * mask_scale[1];
		deck.clouds_uv[k][0] = (deck.clouds_map[0] * deck.uvs[k][0] + offset_u) * clouds_scale[0];
		deck.clouds_uv[k][1] = (deck.clouds_map[1] * deck.uvs[k][1] + offset_v) * clouds_scale[1];
	}
	memset(&attributes, 0, sizeof(attributes));
	attributes.uv = &deck.mask_uv[0][0];
	attributes.uv_stride = sizeof(deck.mask_uv[0]);
	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
	state.depth_write = 0;
	state.cull = DC_PVR_CULL_NONE;
	state.bilinear = 1;
	state.texture_alpha = 1;
	state.source_blend = DC_PVR_BLEND_ZERO;
	state.destination_blend = DC_PVR_BLEND_OTHER_COLOR;
	attributes.argb_constant = 0x00FFFFFFu;
	dc_pvr_strips(&state, deck.transformed, deck.strip_indices, runs, run_count, &attributes);
	state.source_blend = DC_PVR_BLEND_ONE;
	state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	state.texture = *mask;
	attributes.argb_constant = 0xFF000000u;
	dc_pvr_strips(&state, deck.transformed, deck.strip_indices, runs, run_count, &attributes);
	state.source_blend = DC_PVR_BLEND_DESTINATION_ALPHA;
	state.destination_blend = DC_PVR_BLEND_ONE;
	state.texture = *clouds;
	attributes.uv = &deck.clouds_uv[0][0];
	attributes.argb_constant = 0x00FFFFFFu;
	dc_pvr_strips(&state, deck.transformed, deck.strip_indices, runs, run_count, &attributes);
	dc_xbox_pvr_native_drawn(drawn);
	return 1;
}
#endif

int dc_sky_clouds_draw(
	long model_tag_index,
	float const eye[3],
	float game_time_sec)
{
	struct dc_pvr_texture const *mask, *clouds;
	float mask_scale[2], clouds_scale[2];
	float const (*constants)[4];
	struct dc_pvr_state state;
	dc_native_matrix world_to_screen;
	float low[2], high[2], offset_u, offset_v;
	unsigned long k, sent = 0;
	int axis, corner;

	if (deck.state == 0 || deck.model != model_tag_index || deck.opens != dc_xbox_pvr_map_opens())
		deck_read(model_tag_index);
	if (deck.state <= 0)
		return 0;
	mask = dc_xbox_pvr_bitmap_texture(deck.mask_datum, mask_scale);
	clouds = dc_xbox_pvr_bitmap_texture(deck.clouds_datum, clouds_scale);
	if (!mask || !clouds)
	{
		static int said;

		if (!said++)
			printf("halo: sky clouds: a texture is missing (mask %p, clouds %p)\n", (void const *)mask, (void const *)clouds);
		return 0;
	}
	for (k = 0; k < deck.vertex_count; k++)
	{
		deck.view_positions[k][0] = eye[0] + deck.positions[k][0];
		deck.view_positions[k][1] = eye[1] + deck.positions[k][1];
		deck.view_positions[k][2] = eye[2] + deck.positions[k][2];
	}
	constants = dc_xbox_pvr_constants();
	dc_native_matrix_from_rows(&world_to_screen, &constants[0]);
	dc_native_matrix_fold_viewport(&world_to_screen, &constants[58][0], &constants[59][0]);
	dc_native_matrix_load(&world_to_screen);
	dc_native_transform(&deck.view_positions[0][0], sizeof(deck.view_positions[0]), deck.vertex_count, deck.transformed);
	for (axis = 0; axis < 2; axis++)
	{
		low[axis] = constants[59][axis] + 0.5f - fabsf(constants[58][axis]) - 1.0f;
		high[axis] = constants[59][axis] + 0.5f + fabsf(constants[58][axis]) + 1.0f;
	}
	offset_u = deck.clouds_map[2] + slide_offset(&deck.slide[0], game_time_sec);
	offset_v = deck.clouds_map[3] + slide_offset(&deck.slide[1], game_time_sec);
#ifdef SKY_STRIPS_BUILT
#ifdef SKY_LEAN_BUILT
	if (SKY_STRIPS && SKY_LEAN)
		dc_sky_outcodes(deck.transformed, deck.vertex_count, low, high, deck.codes);
#endif
	if (SKY_STRIPS)
		return deck_strips_draw(low, high, mask, clouds, mask_scale, clouds_scale, offset_u, offset_v);
#endif
	for (k = 0; k < deck.triangle_count; k++)
	{
		struct dc_native_vertex const *a = &deck.transformed[deck.corners[k][0]];
		struct dc_native_vertex const *b = &deck.transformed[deck.corners[k][1]];
		struct dc_native_vertex const *c = &deck.transformed[deck.corners[k][2]];

		if (a->clip[2] < 0.0f || b->clip[2] < 0.0f || c->clip[2] < 0.0f || deck_triangle_outside(a, b, c, low, high))
			continue;
		for (corner = 0; corner < 3; corner++)
		{
			unsigned long at = deck.corners[k][corner];
			struct dc_native_vertex const *from = &deck.transformed[at];
			struct dc_pvr_vertex *to = &deck.sends[sent];

			to->x = from->x;
			to->y = from->y;
			to->z = from->z;
			to->u = (deck.mask_map[0] * deck.uvs[at][0] + deck.mask_map[2]) * mask_scale[0];
			to->v = (deck.mask_map[1] * deck.uvs[at][1] + deck.mask_map[3]) * mask_scale[1];
			to->argb = 0xFFFFFFFFu;
			to->offset_argb = 0;
			deck.sent_vertex[sent++] = (unsigned char)at;
		}
	}
	deck.views++;
	if (!sent)
		return 1;
	deck.triangles += sent / 3;
	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
	state.depth_write = 0;
	state.cull = DC_PVR_CULL_NONE;
	state.bilinear = 1;
	state.texture_alpha = 1; /* (the texel's alpha is used) */
	/* 1: the frame's alpha cleared under the deck, its colour kept: untextured (1, 1, 1, 0), ZERO, OTHER_COLOR */
	state.source_blend = DC_PVR_BLEND_ZERO;
	state.destination_blend = DC_PVR_BLEND_OTHER_COLOR;
	for (k = 0; k < sent; k++)
		deck.sends[k].argb = 0x00FFFFFFu;
	dc_pvr_triangles(&state, deck.sends, sent);
	/* 2: the mask's alpha into the frame's alpha, the frame's colour times 1 - alpha: the mask's texture in black,
	ONE, INVERSE_SOURCE_ALPHA (the frame's alpha is now the mask's) */
	state.source_blend = DC_PVR_BLEND_ONE;
	state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	state.texture = *mask;
	for (k = 0; k < sent; k++)
		deck.sends[k].argb = 0xFF000000u;
	dc_pvr_triangles(&state, deck.sends, sent);
	/* 3: the clouds, sliding, added times the frame's alpha: DESTINATION_ALPHA, ONE (the vertices' uv rewritten: a draw
	is copied into the TA's list as it is sent), so that frame x (1 - a) + C x a */
	state.source_blend = DC_PVR_BLEND_DESTINATION_ALPHA;
	state.destination_blend = DC_PVR_BLEND_ONE;
	state.texture = *clouds;
	for (k = 0; k < sent; k++)
	{
		unsigned long at = deck.sent_vertex[k];

		deck.sends[k].u = (deck.clouds_map[0] * deck.uvs[at][0] + offset_u) * clouds_scale[0];
		deck.sends[k].v = (deck.clouds_map[1] * deck.uvs[at][1] + offset_v) * clouds_scale[1];
		deck.sends[k].argb = 0x00FFFFFFu;
	}
	dc_pvr_triangles(&state, deck.sends, sent);
	dc_xbox_pvr_native_drawn(sent / 3);
	return 1;
}
