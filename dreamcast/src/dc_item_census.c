/*
DC_ITEM_CENSUS.C

PROBE (phase N36, build.py --item-census; an internal note):
how many draw items, PVR calls and state changes each render line makes a
frame, and how many of them repeat last frame's or draw nothing. It counts;
its timings mean nothing (it hashes every vertex it is shown).

The linker's --wrap puts a census around two layers:
- the game's draw items, each call from the game's units into the native
  paths (dc_native_environment_lightmap_draw, dc_native_model_draw, ...,
  and the sorted transparents' rasterizer_transparent_geometry_group_draw):
  a call; whether the TA parameters sent grew while it ran (it drew
  something); its arguments' hash (the item, for the same view next frame)
  and the hash of what the PVR calls inside it were given (its output);
- the PVR calls (dc_pvr_strips, _floor_strips, _triangles, ...): a call,
  its vertices, its TA bytes, whether its state is the list's last one (a
  state change it did not need), and, keyed by its view, its call site and
  its order among that site's calls in the view, whether its state and its
  output (the state and every vertex word it was given, or for the floor
  strips the words it writes) are last frame's; and whether an earlier view
  of the frame sent the same state from the same site (view-independent
  set-up redone).

The models' batch (dc_pvr_before) sends a model's meshlets at the next draw,
so a model item's output and "drew nothing" are not its own: they are
reported for the PVR calls by site instead.

dc_bench.c prints, with each bench line, a frame's averages:
	itemc: frames=N views=V
	itemc: pvr LINE KIND calls= vertices= kb= empty= same-state= state-repeat= out-repeat= keyed= xview-state=
	itemc: item LINE KIND calls= empty= out-repeat= keyed=
	itemc: site ADDR LINE KIND calls= vertices= empty= state-repeat= out-repeat=  (the heaviest sites)
*/

#include <kos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_bench.h"

#ifdef HALO_DC_ITEM_CENSUS

#include "dc_floor_kernel.h"
#include "dc_native.h"
#include "dc_pvr.h"

int dc_pvr_census_view(void); /* dc_pvr.c, in this build */

#define LINES DC_BENCH_LINE_COUNT
static const char *const line_names[LINES] = {
	"other", "tick", "prep", "structure", "objects", "effects", "hud", "sound", "present"};

enum
{
	P_TRIANGLES,
	P_INTERLEAVED,
	P_STRIPS,
	P_FLOOR,
	P_STAGED,
	P_STAGED_INTERLEAVED,
	P_QUADS,
	P_QUAD_RUNS,
	P_COUNT
};
static const char *const pvr_names[P_COUNT] = {
	"triangles", "interleaved", "strips", "floor", "staged", "staged-interleaved", "quads", "quad-runs"};

enum
{
	I_ENV_LIGHTMAP,
	I_ENV_FOG,
	I_ENV_DIFFUSE,
	I_ENV_MASK,
	I_ENV_REFLECTION,
	I_ENV_EMPTY,
	I_MODEL_BEGIN,
	I_MODEL_DRAW,
	I_MODEL_PARTS,
	I_TRANSPARENT,
	I_TRANSPARENT_TRIANGLES,
	I_SPRITES,
	I_EFFECT_TRIANGLES,
	I_DECALS,
	I_GROUP,
	I_TEXT,
	I_SCREEN_QUAD,
	I_COUNT
};
static const char *const item_names[I_COUNT] = {
	"env-lightmap", "env-fog", "env-diffuse", "env-mask", "env-reflection", "env-empty-draws", "model-begin",
	"model-draw", "model-parts", "transparent", "transparent-triangles", "sprites", "effect-triangles", "decals",
	"transparent-group", "text", "screen-quad"};

struct pvr_counts
{
	unsigned long calls, vertices, bytes, empty, same_state, state_repeat, out_repeat, keyed, xview_state;
};
struct item_counts
{
	unsigned long calls, empty, out_repeat, keyed;
};

static struct
{
	unsigned long frame, frames, report_frames;
	int view, views;
	struct pvr_counts pvr[LINES][P_COUNT];
	struct item_counts item[LINES][I_COUNT];
	/* the state last sent in each list, by its fields' hash (0 none) */
	uint32_t list_state[8];
} census;

static inline uint32_t fnv(uint32_t hash, const void *data, unsigned long size)
{
	const unsigned char *bytes = data;

	while (size--)
		hash = (hash ^ *bytes++) * 16777619u;
	return hash;
}

static inline uint32_t fnv_word(uint32_t hash, uint32_t word)
{
	return fnv(hash, &word, 4);
}

/* a state by its fields (its padding is not read) */
static uint32_t state_hash(const struct dc_pvr_state *s)
{
	uint32_t h = 2166136261u;
	unsigned char b[16] = {s->list, s->source_blend, s->destination_blend, s->depth_compare, s->depth_write, s->cull,
		s->offset_color, s->texture_alpha, s->bilinear, s->clamp_u, s->clamp_v, s->mirror_u, s->mirror_v,
		s->source_secondary, s->destination_secondary, 0};

	h = fnv(h, b, sizeof(b));
	h = fnv_word(h, (uint32_t)(uintptr_t)s->texture.texels);
	h = fnv_word(h, ((uint32_t)s->texture.width << 16) | s->texture.height);
	h = fnv_word(h, ((uint32_t)s->texture.format << 16) | ((uint32_t)s->texture.vq << 8) | s->texture.mipmapped);
	return h ? h : 1;
}

/* ---------- the frame and its views */

static void frame_check(void)
{
	unsigned long frame = dc_pvr_frames();
	int view = dc_pvr_census_view();

	if (frame != census.frame)
	{
		census.frame = frame;
		census.frames++;
		memset(census.list_state, 0, sizeof(census.list_state));
	}
	if (view != census.view)
	{
		census.view = view;
		if (view + 1 > census.views)
			census.views = view + 1;
		memset(census.list_state, 0, sizeof(census.list_state));
	}
}

/* ---------- the keyed tables: last frame's state and output for a key */

#define KEYS 4096
struct keyed
{
	uint32_t key, frame, state, out;
};
static struct keyed keys[KEYS];

/* the entry for key (inserted if new); *previous is its last frame's, or
not (frame + 1 == previous frame) */
static struct keyed *key_find(uint32_t key)
{
	unsigned long i = (key * 2654435761u) & (KEYS - 1);
	int probes;

	key = key ? key : 1;
	for (probes = 0; probes < 64; probes++, i = (i + 1) & (KEYS - 1))
		if (keys[i].key == key || !keys[i].key || keys[i].frame + 4 < census.frame)
		{
			if (keys[i].key != key)
			{
				keys[i].key = key;
				keys[i].frame = 0;
				keys[i].state = keys[i].out = 0;
			}
			return &keys[i];
		}
	return NULL;
}

/* the sites: a call site's order in its view, and its totals */
#define SITES 256
struct site
{
	uintptr_t address;
	int kind, line;
	unsigned long order_frame;
	int order_view;
	unsigned long order;
	unsigned long calls, vertices, empty, state_repeat, out_repeat;
};
static struct site sites[SITES];

static struct site *site_find(uintptr_t address, int kind, int line)
{
	unsigned long i = ((address >> 1) * 2654435761u + (unsigned long)kind * 40503u + (unsigned long)line) & (SITES - 1);
	int probes;

	for (probes = 0; probes < SITES; probes++, i = (i + 1) & (SITES - 1))
	{
		struct site *s = &sites[i];

		if (s->address == address && s->kind == kind && s->line == line)
			return s;
		if (!s->address)
		{
			s->address = address;
			s->kind = kind;
			s->line = line;
			return s;
		}
	}
	return NULL;
}

/* cross-view: a site's state seen by an earlier view of this frame */
#define XVIEW 2048
struct xview
{
	uint32_t key, frame;
	int view;
};
static struct xview xviews[XVIEW];

static int xview_seen(uint32_t key)
{
	unsigned long i = (key * 2654435761u) & (XVIEW - 1);
	int probes;

	key = key ? key : 1;
	for (probes = 0; probes < 32; probes++, i = (i + 1) & (XVIEW - 1))
	{
		struct xview *x = &xviews[i];

		if (x->key == key && x->frame == census.frame)
			return x->view != census.view;
		if (!x->key || x->frame != census.frame)
		{
			x->key = key;
			x->frame = census.frame;
			x->view = census.view;
			return 0;
		}
	}
	return 0;
}

/* ---------- the open items (nested: a transparent group holds its draws) */

#define DEPTH 8
static struct
{
	int kind, line;
	uint32_t args, out;
	unsigned long sent;
} open_items[DEPTH];
static int open_count;

static void item_fold(uint32_t out)
{
	int i;

	for (i = 0; i < open_count; i++)
		open_items[i].out = fnv_word(open_items[i].out, out);
}

static void item_enter(int kind, const void *args, unsigned long size)
{
	frame_check();
	if (open_count < DEPTH)
	{
		open_items[open_count].kind = kind;
		open_items[open_count].line = dc_bench_current_line();
		open_items[open_count].args = fnv(fnv_word(2166136261u, (uint32_t)kind), args, size);
		open_items[open_count].out = 2166136261u;
		open_items[open_count].sent = dc_pvr_parameters_sent();
	}
	open_count++;
}

static void item_leave(void)
{
	open_count--;
	if (open_count < DEPTH)
	{
		int kind = open_items[open_count].kind, line = open_items[open_count].line;
		struct item_counts *c = &census.item[line][kind];
		unsigned long sent = dc_pvr_parameters_sent();
		/* (the item by its arguments and its order among the same in the view) */
		static uint32_t order_key[64];
		static unsigned long order_n[64], order_frame[64];
		static int order_view[64];
		unsigned long slot = open_items[open_count].args & 63, order;
		struct keyed *k;

		if (order_key[slot] != open_items[open_count].args || order_frame[slot] != census.frame ||
			order_view[slot] != census.view)
		{
			order_key[slot] = open_items[open_count].args;
			order_frame[slot] = census.frame;
			order_view[slot] = census.view;
			order_n[slot] = 0;
		}
		order = order_n[slot]++;
		c->calls++;
		if (sent == open_items[open_count].sent)
			c->empty++;
		k = key_find(fnv_word(fnv_word(open_items[open_count].args, (uint32_t)census.view), (uint32_t)order) ^ 0x5bd1e995u);
		if (k)
		{
			if (k->frame + 1 == census.frame)
			{
				c->keyed++;
				if (k->out == open_items[open_count].out)
					c->out_repeat++;
			}
			k->frame = census.frame;
			k->out = open_items[open_count].out;
		}
	}
}

/* ---------- a PVR call */

static void pvr_call(int kind, uintptr_t address, uint32_t state, uint32_t out, unsigned long vertices,
	unsigned long bytes, int same_state)
{
	int line = dc_bench_current_line();
	struct pvr_counts *c = &census.pvr[line][kind];
	struct site *s = site_find(address, kind, line);
	unsigned long order = 0;
	struct keyed *k;

	c->calls++;
	c->vertices += vertices;
	c->bytes += bytes;
	if (!bytes)
		c->empty++;
	if (same_state)
		c->same_state++;
	if (s)
	{
		if (s->order_frame != census.frame || s->order_view != census.view)
		{
			s->order_frame = census.frame;
			s->order_view = census.view;
			s->order = 0;
		}
		order = s->order++;
		s->calls++;
		s->vertices += vertices;
		if (!bytes)
			s->empty++;
	}
	if (xview_seen(fnv_word(fnv_word(state, (uint32_t)address), (uint32_t)kind)))
		c->xview_state++;
	k = key_find(fnv_word(fnv_word(fnv_word((uint32_t)address, (uint32_t)kind), (uint32_t)census.view),
		(uint32_t)order));
	if (k)
	{
		if (k->frame + 1 == census.frame)
		{
			c->keyed++;
			if (k->state == state)
			{
				c->state_repeat++;
				if (s)
					s->state_repeat++;
			}
			if (k->out == out)
			{
				c->out_repeat++;
				if (s)
					s->out_repeat++;
			}
		}
		k->frame = census.frame;
		k->state = state;
		k->out = out;
	}
	item_fold(out);
}

/* whether a state is the list's last (a header the call did not need), and
it becomes the list's last */
static int state_same(const struct dc_pvr_state *s, uint32_t hash)
{
	int same = census.list_state[s->list & 7] == hash;

	census.list_state[s->list & 7] = hash;
	return same;
}

/* ---------- the PVR's wrapped calls */

/* (a scene begun inside the call starts its count again) */
static unsigned long sent_since(unsigned long before)
{
	unsigned long now = dc_pvr_parameters_sent();

	return now >= before ? now - before : now;
}

void __real_dc_pvr_triangles(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices,
	unsigned long count);
void __wrap_dc_pvr_triangles(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices,
	unsigned long count)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before;
	uint32_t sh, out;
	int same;

	frame_check();
	sh = state_hash(state);
	out = fnv(sh, vertices, count * sizeof(*vertices));
	same = state_same(state, sh);
	before = dc_pvr_parameters_sent();
	__real_dc_pvr_triangles(state, vertices, count);
	pvr_call(P_TRIANGLES, address, sh, out, count, sent_since(before), same);
}

void __real_dc_pvr_triangles_interleaved(const struct dc_pvr_state *states, int pass_count, const unsigned char *drawn,
	struct dc_pvr_vertex *const *pass_vertices, unsigned long count);
void __wrap_dc_pvr_triangles_interleaved(const struct dc_pvr_state *states, int pass_count, const unsigned char *drawn,
	struct dc_pvr_vertex *const *pass_vertices, unsigned long count)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before, vertices = 0;
	uint32_t sh = 2166136261u, out;
	int pass, same = 1;

	frame_check();
	for (pass = 0; pass < pass_count; pass++)
		if (drawn[pass])
		{
			uint32_t h = state_hash(&states[pass]);

			sh = fnv_word(sh, h);
			same &= state_same(&states[pass], h);
		}
	out = sh;
	for (pass = 0; pass < pass_count; pass++)
		if (drawn[pass])
		{
			out = fnv(out, pass_vertices[pass], count * sizeof(struct dc_pvr_vertex));
			vertices += count;
		}
	before = dc_pvr_parameters_sent();
	__real_dc_pvr_triangles_interleaved(states, pass_count, drawn, pass_vertices, count);
	pvr_call(P_INTERLEAVED, address, sh, out, vertices, sent_since(before), same);
}

int __real_dc_pvr_strips(const struct dc_pvr_state *state, const struct dc_native_vertex *vertices,
	const uint16_t *indices, const struct dc_pvr_run *runs, unsigned long run_count,
	const struct dc_native_strip_attributes *attributes);
int __wrap_dc_pvr_strips(const struct dc_pvr_state *state, const struct dc_native_vertex *vertices,
	const uint16_t *indices, const struct dc_pvr_run *runs, unsigned long run_count,
	const struct dc_native_strip_attributes *a)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before, r, n = 0;
	uint32_t sh, out;
	int same, result;

	frame_check();
	sh = state_hash(state);
	same = state_same(state, sh);
	out = fnv_word(sh, a->argb_constant);
	out = fnv_word(out, a->offset_argb);
	out = fnv(out, a->uv16_transform, sizeof(a->uv16_transform));
	for (r = 0; r < run_count; r++)
	{
		unsigned long i;

		out = fnv_word(out, (uint32_t)runs[r].count);
		for (i = runs[r].first; i < runs[r].first + runs[r].count; i++)
		{
			unsigned long index = indices ? indices[i] : i;
			const struct dc_native_vertex *v = &vertices[index];

			out = fnv(out, v, 12);
			if (a->uv16)
			{
				out = fnv(out, (const uint8_t *)a->uv16 + index * a->uv16_stride, 4);
				if (a->argb)
					out = fnv_word(out, a->argb[(v->key >> a->argb_shift) & a->argb_key_mask]);
				if (a->offset_argbs)
					out = fnv_word(out, a->offset_argbs[(v->key >> a->offset_shift) & a->offset_key_mask]);
			}
			else
			{
				if (a->uv)
					out = fnv(out, (const uint8_t *)a->uv + index * a->uv_stride, 8);
				if (a->argb)
					out = fnv_word(out, a->argb[index]);
				if (a->offset_argbs)
					out = fnv_word(out, a->offset_argbs[index]);
			}
			n++;
		}
	}
	before = dc_pvr_parameters_sent();
	result = __real_dc_pvr_strips(state, vertices, indices, runs, run_count, a);
	pvr_call(P_STRIPS, address, sh, out, n, sent_since(before), same);
	return result;
}

/* (the words dc_fk_emit writes for a vertex: dc_floor_kernel.c's reference) */
static uint32_t floor_vertex(uint32_t h, const struct dc_fk_emit *emit, unsigned long index)
{
	const struct dc_fk_stage *stage = &emit->staging[index & 0x7f];
	const int16_t *q = (const int16_t *)(stage->record + emit->uv_offset);
	uint32_t key = stage->key, w[7];
	long as = emit->argb_shift, os = emit->offset_shift;
	uint32_t ai = as >= 0 ? key << as : key >> -as, oi = os >= 0 ? key << os : key >> -os;
	float u = emit->su * (float)q[0] + emit->bu, v = emit->sv * (float)q[1] + emit->bv;

	u += emit->cu * (float)q[1];
	v += emit->cv * (float)q[0];
	memcpy(&w[0], &stage->x, 4);
	memcpy(&w[1], &stage->y, 4);
	memcpy(&w[2], &stage->z, 4);
	memcpy(&w[3], &u, 4);
	memcpy(&w[4], &v, 4);
	w[5] = *(const uint32_t *)((const uint8_t *)emit->argbs + (ai & emit->argb_mask));
	w[6] = *(const uint32_t *)((const uint8_t *)emit->offsets + (oi & emit->offset_mask));
	return fnv(h, w, sizeof(w));
}

int __real_dc_pvr_floor_strips(const struct dc_pvr_state *state, struct dc_fk_emit *emit);
int __wrap_dc_pvr_floor_strips(const struct dc_pvr_state *state, struct dc_fk_emit *emit)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before, r, k, n = 0;
	uint32_t sh, out;
	int same, result;

	frame_check();
	sh = state_hash(state);
	same = state_same(state, sh);
	out = sh;
	for (r = 0; r < emit->run_count; r++)
	{
		const struct dc_fk_run *run = &emit->runs[r];

		out = fnv_word(out, ((uint32_t)run->count << 1) | run->odd);
		for (k = 0; k < run->count; k++)
			out = floor_vertex(out, emit, run->first[k]);
		n += run->count + (run->odd ? 1 : 0);
	}
	before = dc_pvr_parameters_sent();
	result = __real_dc_pvr_floor_strips(state, emit);
	pvr_call(P_FLOOR, address, sh, out, n, sent_since(before), same);
	return result;
}

int __real_dc_pvr_staged_strips(const struct dc_pvr_staged_strip *strips, unsigned long strip_count);
int __wrap_dc_pvr_staged_strips(const struct dc_pvr_staged_strip *strips, unsigned long strip_count)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before, s, i, n = 0;
	uint32_t sh = 2166136261u, out;
	int same = 1, result;

	frame_check();
	for (s = 0; s < strip_count; s++)
	{
		uint32_t h = state_hash(strips[s].state);

		sh = fnv_word(sh, h);
		same &= state_same(strips[s].state, h);
	}
	out = sh;
	for (s = 0; s < strip_count; s++)
		for (i = 0; i < strips[s].count; i++, n++)
		{
			const uint8_t *v = (const uint8_t *)strips[s].vertices + (unsigned long)strips[s].indices[i] * 32;

			out = fnv(out, v, 12);
			out = fnv(out, v + 16, 16);
		}
	before = dc_pvr_parameters_sent();
	result = __real_dc_pvr_staged_strips(strips, strip_count);
	pvr_call(P_STAGED, address, sh, out, n, sent_since(before), same);
	return result;
}

void __real_dc_pvr_staged_triangles_interleaved(const struct dc_pvr_state *states, int pass_count,
	const unsigned char *drawn, const void *const *blocks, const uint16_t *corners, unsigned long count);
void __wrap_dc_pvr_staged_triangles_interleaved(const struct dc_pvr_state *states, int pass_count,
	const unsigned char *drawn, const void *const *blocks, const uint16_t *corners, unsigned long count)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before, i, n = 0;
	uint32_t sh = 2166136261u, out;
	int pass, same = 1;

	frame_check();
	for (pass = 0; pass < pass_count; pass++)
		if (drawn[pass])
		{
			uint32_t h = state_hash(&states[pass]);

			sh = fnv_word(sh, h);
			same &= state_same(&states[pass], h);
		}
	out = sh;
	for (pass = 0; pass < pass_count; pass++)
		if (drawn[pass])
			for (i = 0; i < count; i++, n++)
			{
				const uint8_t *v = (const uint8_t *)blocks[pass] + (unsigned long)corners[i] * 32;

				out = fnv(out, v, 12);
				out = fnv(out, v + 16, 16);
			}
	before = dc_pvr_parameters_sent();
	__real_dc_pvr_staged_triangles_interleaved(states, pass_count, drawn, blocks, corners, count);
	pvr_call(P_STAGED_INTERLEAVED, address, sh, out, n, sent_since(before), same);
}

void __real_dc_pvr_quads(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices,
	unsigned long quad_count);
void __wrap_dc_pvr_quads(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices,
	unsigned long quad_count)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before;
	uint32_t sh, out;
	int same;

	frame_check();
	sh = state_hash(state);
	same = state_same(state, sh);
	out = fnv(sh, vertices, quad_count * 4 * sizeof(*vertices));
	before = dc_pvr_parameters_sent();
	__real_dc_pvr_quads(state, vertices, quad_count);
	pvr_call(P_QUADS, address, sh, out, quad_count * 4, sent_since(before), same);
}

void __real_dc_pvr_quad_runs(const struct dc_pvr_state *states, const unsigned short *quad_counts,
	unsigned long run_count, const struct dc_pvr_vertex *vertices);
void __wrap_dc_pvr_quad_runs(const struct dc_pvr_state *states, const unsigned short *quad_counts,
	unsigned long run_count, const struct dc_pvr_vertex *vertices)
{
	uintptr_t address = (uintptr_t)__builtin_return_address(0);
	unsigned long before, r, quads = 0;
	uint32_t sh = 2166136261u, out;
	int same = 1;

	frame_check();
	for (r = 0; r < run_count; r++)
	{
		uint32_t h = state_hash(&states[r]);

		sh = fnv_word(sh, h);
		same &= state_same(&states[r], h);
		quads += quad_counts[r];
	}
	out = fnv(sh, quad_counts, run_count * sizeof(*quad_counts));
	out = fnv(out, vertices, quads * 4 * sizeof(*vertices));
	before = dc_pvr_parameters_sent();
	__real_dc_pvr_quad_runs(states, quad_counts, run_count, vertices);
	pvr_call(P_QUAD_RUNS, address, sh, out, quads * 4, sent_since(before), same);
}

/* ---------- the game's wrapped draw items */

struct shader;
struct vertex_buffer;
struct triangle_buffer;
struct rasterizer_model_begin_parameters;
struct dc_model_part_list;
struct dc_native_decal;
struct transparent_geometry_group;
struct rasterizer_dynamic_screen_geometry_parameters;
struct dynamic_screen_vertex;

#define ITEM(kind, call, ...) \
	do { uintptr_t args_[] = { __VA_ARGS__ }; item_enter(kind, args_, sizeof(args_)); call; item_leave(); } while (0)

int __real_dc_native_environment_lightmap_draw(struct shader const *shader, short permutation, long dynamic,
	long first, long count, struct vertex_buffer const *vb);
int __wrap_dc_native_environment_lightmap_draw(struct shader const *shader, short permutation, long dynamic,
	long first, long count, struct vertex_buffer const *vb)
{
	int r;

	ITEM(I_ENV_LIGHTMAP, r = __real_dc_native_environment_lightmap_draw(shader, permutation, dynamic, first, count, vb),
		(uintptr_t)shader, (uintptr_t)permutation, (uintptr_t)first, (uintptr_t)count, (uintptr_t)vb);
	return r;
}

int __real_dc_native_environment_fog_draw(struct shader const *shader, long count, struct vertex_buffer const *vb);
int __wrap_dc_native_environment_fog_draw(struct shader const *shader, long count, struct vertex_buffer const *vb)
{
	int r;

	ITEM(I_ENV_FOG, r = __real_dc_native_environment_fog_draw(shader, count, vb), (uintptr_t)shader,
		(uintptr_t)count, (uintptr_t)vb);
	return r;
}

int __real_dc_native_environment_diffuse_texture_draw(struct vertex_buffer const *vb);
int __wrap_dc_native_environment_diffuse_texture_draw(struct vertex_buffer const *vb)
{
	int r;

	ITEM(I_ENV_DIFFUSE, r = __real_dc_native_environment_diffuse_texture_draw(vb), (uintptr_t)vb);
	return r;
}

int __real_dc_native_environment_reflection_mask_draw(struct vertex_buffer const *vb);
int __wrap_dc_native_environment_reflection_mask_draw(struct vertex_buffer const *vb)
{
	int r;

	ITEM(I_ENV_MASK, r = __real_dc_native_environment_reflection_mask_draw(vb), (uintptr_t)vb);
	return r;
}

int __real_dc_native_environment_reflection_draw(struct shader const *shader, short bitmap, long count,
	struct vertex_buffer const *vb);
int __wrap_dc_native_environment_reflection_draw(struct shader const *shader, short bitmap, long count,
	struct vertex_buffer const *vb)
{
	int r;

	ITEM(I_ENV_REFLECTION, r = __real_dc_native_environment_reflection_draw(shader, bitmap, count, vb),
		(uintptr_t)shader, (uintptr_t)bitmap, (uintptr_t)count, (uintptr_t)vb);
	return r;
}

unsigned long __real_dc_native_environment_empty_draws(struct shader const *shader, struct vertex_buffer const *vb);
unsigned long __wrap_dc_native_environment_empty_draws(struct shader const *shader, struct vertex_buffer const *vb)
{
	unsigned long r;

	ITEM(I_ENV_EMPTY, r = __real_dc_native_environment_empty_draws(shader, vb), (uintptr_t)shader, (uintptr_t)vb);
	return r;
}

int __real_dc_native_model_begin(struct rasterizer_model_begin_parameters const *parameters, int z);
int __wrap_dc_native_model_begin(struct rasterizer_model_begin_parameters const *parameters, int z)
{
	int r;

	ITEM(I_MODEL_BEGIN, r = __real_dc_native_model_begin(parameters, z), (uintptr_t)parameters, (uintptr_t)z);
	return r;
}

int __real_dc_native_model_draw(struct shader *shader, short permutation, struct triangle_buffer const *tb,
	long dynamic_tb, long count, struct vertex_buffer const *vb, long dynamic_vb);
int __wrap_dc_native_model_draw(struct shader *shader, short permutation, struct triangle_buffer const *tb,
	long dynamic_tb, long count, struct vertex_buffer const *vb, long dynamic_vb)
{
	int r;

	ITEM(I_MODEL_DRAW, r = __real_dc_native_model_draw(shader, permutation, tb, dynamic_tb, count, vb, dynamic_vb),
		(uintptr_t)shader, (uintptr_t)permutation, (uintptr_t)tb, (uintptr_t)count, (uintptr_t)vb);
	return r;
}

void __real_dc_native_model_parts_draw(struct dc_model_part_list const *const *lists, short list_count, short forced);
void __wrap_dc_native_model_parts_draw(struct dc_model_part_list const *const *lists, short list_count, short forced)
{
	ITEM(I_MODEL_PARTS, __real_dc_native_model_parts_draw(lists, list_count, forced),
		list_count > 0 ? (uintptr_t)lists[0] : 0, (uintptr_t)list_count, (uintptr_t)forced);
}

int __real_dc_native_transparent_draw(struct triangle_buffer const *tb, long first, long count,
	struct vertex_buffer const *vb);
int __wrap_dc_native_transparent_draw(struct triangle_buffer const *tb, long first, long count,
	struct vertex_buffer const *vb)
{
	int r;

	ITEM(I_TRANSPARENT, r = __real_dc_native_transparent_draw(tb, first, count, vb), (uintptr_t)tb, (uintptr_t)first,
		(uintptr_t)count, (uintptr_t)vb);
	return r;
}

int __real_dc_native_transparent_triangles_draw(void *ib, long first, long count, struct vertex_buffer const *vb);
int __wrap_dc_native_transparent_triangles_draw(void *ib, long first, long count, struct vertex_buffer const *vb)
{
	int r;

	ITEM(I_TRANSPARENT_TRIANGLES, r = __real_dc_native_transparent_triangles_draw(ib, first, count, vb),
		(uintptr_t)ib, (uintptr_t)first, (uintptr_t)count, (uintptr_t)vb);
	return r;
}

int __real_dc_native_sprites_draw(void *vb, long size, long first, long count);
int __wrap_dc_native_sprites_draw(void *vb, long size, long first, long count)
{
	int r;

	ITEM(I_SPRITES, r = __real_dc_native_sprites_draw(vb, size, first, count), (uintptr_t)vb, (uintptr_t)first,
		(uintptr_t)count);
	return r;
}

int __real_dc_native_effect_triangles_draw(void *vb, long size, long first_vertex, long vertex_count, void *ib,
	long first_index, long count);
int __wrap_dc_native_effect_triangles_draw(void *vb, long size, long first_vertex, long vertex_count, void *ib,
	long first_index, long count)
{
	int r;

	ITEM(I_EFFECT_TRIANGLES, r = __real_dc_native_effect_triangles_draw(vb, size, first_vertex, vertex_count, ib,
		first_index, count), (uintptr_t)vb, (uintptr_t)first_vertex, (uintptr_t)vertex_count, (uintptr_t)count);
	return r;
}

int __real_dc_native_decals_draw(short blend, short layer, struct dc_native_decal const *decals, long count);
int __wrap_dc_native_decals_draw(short blend, short layer, struct dc_native_decal const *decals, long count)
{
	int r;

	ITEM(I_DECALS, r = __real_dc_native_decals_draw(blend, layer, decals, count), (uintptr_t)blend,
		(uintptr_t)layer, (uintptr_t)count);
	return r;
}

void __real_rasterizer_transparent_geometry_group_draw(struct transparent_geometry_group *group, unsigned char dirty);
void __wrap_rasterizer_transparent_geometry_group_draw(struct transparent_geometry_group *group, unsigned char dirty)
{
	/* (the group's own words: its entry is reused frame to frame) */
	ITEM(I_GROUP, __real_rasterizer_transparent_geometry_group_draw(group, dirty), ((const uintptr_t *)group)[0],
		((const uintptr_t *)group)[1], ((const uintptr_t *)group)[2], ((const uintptr_t *)group)[3]);
}

int __real_dc_native_text_draw(void const *vertices, long count);
int __wrap_dc_native_text_draw(void const *vertices, long count)
{
	int r;

	ITEM(I_TEXT, r = __real_dc_native_text_draw(vertices, count), (uintptr_t)count);
	return r;
}

int __real_dc_native_screen_quad_draw(struct rasterizer_dynamic_screen_geometry_parameters const *parameters,
	struct dynamic_screen_vertex const *vertices);
int __wrap_dc_native_screen_quad_draw(struct rasterizer_dynamic_screen_geometry_parameters const *parameters,
	struct dynamic_screen_vertex const *vertices)
{
	int r;

	ITEM(I_SCREEN_QUAD, r = __real_dc_native_screen_quad_draw(parameters, vertices), (uintptr_t)parameters);
	return r;
}

/* ---------- the report */

static int site_order(const void *a, const void *b)
{
	const struct site *x = a, *y = b;

	return x->vertices < y->vertices ? 1 : x->vertices > y->vertices ? -1 : 0;
}

void halo_dc_item_census_report(void)
{
	unsigned long frames = census.frames - census.report_frames;
	int line, kind, i;
	static struct site sorted[SITES];

	if (!frames)
		return;
	printf("itemc: frames=%lu views=%d\n", frames, census.views);
	for (line = 0; line < LINES; line++)
		for (kind = 0; kind < P_COUNT; kind++)
		{
			struct pvr_counts *c = &census.pvr[line][kind];

			if (c->calls)
				printf("itemc: pvr %s %s calls=%lu vertices=%lu kb=%lu empty=%lu same-state=%lu state-repeat=%lu "
					"out-repeat=%lu keyed=%lu xview-state=%lu\n", line_names[line], pvr_names[kind], c->calls / frames,
					c->vertices / frames, c->bytes / 1024 / frames, c->empty / frames, c->same_state / frames,
					c->state_repeat / frames, c->out_repeat / frames, c->keyed / frames, c->xview_state / frames);
			memset(c, 0, sizeof(*c));
		}
	for (line = 0; line < LINES; line++)
		for (kind = 0; kind < I_COUNT; kind++)
		{
			struct item_counts *c = &census.item[line][kind];

			if (c->calls)
				printf("itemc: item %s %s calls=%lu empty=%lu out-repeat=%lu keyed=%lu\n", line_names[line],
					item_names[kind], c->calls / frames, c->empty / frames, c->out_repeat / frames, c->keyed / frames);
			memset(c, 0, sizeof(*c));
		}
	memcpy(sorted, sites, sizeof(sorted));
	qsort(sorted, SITES, sizeof(sorted[0]), site_order);
	for (i = 0; i < 48 && sorted[i].address; i++)
		if (sorted[i].calls)
			printf("itemc: site %08lx %s %s calls=%lu vertices=%lu empty=%lu state-repeat=%lu out-repeat=%lu\n",
				(unsigned long)sorted[i].address, line_names[sorted[i].line], pvr_names[sorted[i].kind],
				sorted[i].calls / frames, sorted[i].vertices / frames, sorted[i].empty / frames,
				sorted[i].state_repeat / frames, sorted[i].out_repeat / frames);
	for (i = 0; i < SITES; i++)
		sites[i].calls = sites[i].vertices = sites[i].empty = sites[i].state_repeat = sites[i].out_repeat = 0;
	census.report_frames = census.frames;
}

#else

void halo_dc_item_census_report(void) { }

#endif
