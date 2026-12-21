/*
DC_VERTEX_FLOOR.C

The vertex floor microbench (build.py --vertex-floor; phase N13's
sub-task 1, an internal note): how few CPU cycles a
vertex of the map's own meshlets can cost with hand-scheduled loops
(dc_vertex_floor_sh4.S), as windows of one console run. Once the map is in
(its structure, the first person's arms and rifle and the cyborg found by
their tags: dc_vertex_floor_tags.c) the game thread makes each set's data
in the layout the loops read, checks the loops against C references, then
times each window over each set with interrupts off and the data cache
purged first (a frame's data is cold), and the perf overlay shows the
results as QR codes (V1 pages) from then on; `bench.py hardware --photo`
reads them. The game goes on.

The sets, each seen as a 4-player view (320 x 240, 70 degrees) from
outside the set's bounding sphere, every meshlet in front of the eye:
	S  the structure BSP's first meshlets, to about 4,096 vertices, two passes
	   (base map, lightmap)
	F  the first person: the arms and the assault rifle, one pass
	C  the character: the cyborg, one pass
The windows, each the whole set per run:
	a  rigid, position only: the meshlet's matrix, ftrv, outcodes for a
	   meshlet that crosses the view's edge, the strip walk (each triangle
	   tested facing and, crossing, off one side), the store queues to the
	   graphics chip's bus (a scratch area of video memory through the TA's
	   texture path, which the TA's own input shares), the other TA words
	   pre-packed and copied
	b  a, with each vertex's colour from one directional light and an
	   ambient (a table of 66 colours by n.l, made each object)
	c  a, the model's nodes: its rigid vertices by node and its blended ones
	   by (node, node, weight) triple, each group's matrix made from the
	   nodes' (a triple's by a 12-component blend) and loaded once
	d  a, its staging (transformed vertices, outcodes, runs) in the operand
	   cache's 8 KB RAM, the other half of the cache for the stream
	e  a, the TA vertices to main memory through the store queues and sent
	   by DMA (two 48 KB buffers in turn)
Per window and set, a vertex's (V1 words, key window + set + what):
	c  cycles (the fewest of the runs), i instructions, p of them paired
	   (dual-issued), s cycles the pipeline froze on the data cache, m
	   operand-cache read misses; for a, t w e the cycles of the transform,
	   the walk and the emission; for e, d the cycles waiting for DMA
Per set (key set + what): v vertices, n TA vertices a vertex (all passes),
r triangles drawn a vertex, i the share of meshlets wholly inside, b the
share of vertices blended, g groups a meshlet (c). "pc" 1: the performance
counters' cycles, 0: the TMU's (Flycast, which has no counters). "ok": the
meshlets whose loops did not match the C references (0), "fx" the command
words ftrv did not make exactly.
*/

#include <kos.h>
#include <dc/perfctr.h>
#include <dc/sq.h>
#include <dc/pvr.h>
#include <dc/cache.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_DC_VERTEX_FLOOR

#include "dc_geometry.h"
#include "dc_pvr.h"

extern const char halo_dc_build_commit[];
void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count); /* dc_perf_overlay.c */
int halo_dc_vertex_floor_blocks(int set, struct dc_geometry_header const **blocks, int max); /* _tags.c */

/* ---------- the loops (dc_vertex_floor_sh4.S) */

struct vf_transform_args
{
	const int16_t *positions;
	char *staging;
	unsigned long pairs;
	const uint8_t *prepacked;
	float bounds[4];
};

struct vf_run
{
	const uint16_t *start;
	unsigned long count;
};

struct vf_walk_args
{
	const uint16_t *stream;
	const uint16_t *strips;
	unsigned long strip_count;
	const char *staging;
	struct vf_run *runs;
};

struct vf_emit_args
{
	const struct vf_run *runs;
	unsigned long run_count;
	uintptr_t sq;
	const char *staging;
	const char *uv;
	const char *colour;
};

struct vf_light_args
{
	const int8_t *normals;
	unsigned long pairs;
	char *staging;
	const uint32_t *colours;
	float light[4];
};

void vf_transform_in(const struct vf_transform_args *args);
unsigned long vf_transform_oc(const struct vf_transform_args *args);
unsigned long vf_walk_in_0(const struct vf_walk_args *args);
unsigned long vf_walk_in_1(const struct vf_walk_args *args);
unsigned long vf_walk_oc_0(const struct vf_walk_args *args);
unsigned long vf_walk_oc_1(const struct vf_walk_args *args);
uintptr_t vf_emit(const struct vf_emit_args *args);
void vf_light(const struct vf_light_args *args);

/* ---------- the words and pages */

#define PAGES 6
#define PAGE_BYTES 205
static char page_text[PAGES][PAGE_BYTES + 8];
static int pages_used, page_length;

static void word(const char *key, double value)
{
	char text[32];
	int length = snprintf(text, sizeof(text), value >= 100.0 || value <= -100.0 ? "%s=%.0f" : "%s=%.3g", key, value);

	printf("halo: vertex floor: %s\n", text);
	if (!pages_used || page_length + 1 + length > PAGE_BYTES)
	{
		if (pages_used == PAGES)
			return;
		pages_used++;
		page_length = snprintf(page_text[pages_used - 1], PAGE_BYTES + 8, "V1 c=%s p=%d/#", halo_dc_build_commit,
			pages_used);
	}
	page_length += snprintf(page_text[pages_used - 1] + page_length, PAGE_BYTES + 8 - page_length, " %s", text);
}

/* ---------- the data */

#define MESHLET_VERTICES DC_GEOMETRY_MESHLET_VERTICES
#define STAGING_RECORDS (MESHLET_VERTICES + 2)
#define STRUCTURE_VERTICES 4096
#define SET_BLOCKS 96
#define SET_MESHLETS 192
#define SET_NODES 64
#define VIEW_WIDTH 320.0f
#define VIEW_HEIGHT 240.0f
#define VIEW_FOV 70.0f

struct vf_group
{
	uint16_t first, count;
	uint8_t node0, node1, weight, blended;
};

struct vf_meshlet
{
	int16_t *positions;   /* x, y, z: 6 bytes a vertex, 2 more for the loops */
	int8_t *normals;      /* 4 bytes a vertex */
	uint8_t *prepacked;   /* 32 bytes a vertex: each pass's (u, v, argb, offset) */
	uint16_t *stream;     /* each index times 32 */
	uint16_t *strips;     /* the sub-strips' lengths */
	struct vf_group *groups;
	float origin[3], step, center[3], radius;
	int vertex_count, index_count, strip_count, group_count, object, triangle_count;
};

struct vf_set
{
	char key;
	int passes, objects, flip;
	struct vf_meshlet meshlets[SET_MESHLETS];
	int count;
	unsigned long vertices, triangles, blended, groups;
	int object_nodes[2];
	float vp[4][4]; /* [column][row]: (flags, x w, y w, w) */
	float focal;
	void *memory;
	/* the check's counts */
	unsigned long ta_vertices, drawn, inside;
	int ready;
};

static struct vf_set sets[3];

static float flags_float(void)
{
	union { uint32_t u; float f; } v;

	v.u = 0xe0000000u;
	return v.f;
}

static float normalise(float v[3])
{
	float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	if (length > 0.0f)
	{
		v[0] /= length;
		v[1] /= length;
		v[2] /= length;
	}
	return length;
}

static void cross(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

/* the set's view: from outside its bounding sphere toward its centre */
static void set_view(struct vf_set *set, const float toward_eye[3])
{
	float centre[3] = { 0, 0, 0 }, radius = 0.0f, eye[3], forward[3], right[3], up[3], world_up[3] = { 0, 0, 1 };
	float distance, row1[3], row2[3], cx = VIEW_WIDTH * 0.5f, cy = VIEW_HEIGHT * 0.5f;
	int m, k;

	for (m = 0; m < set->count; m++)
		for (k = 0; k < 3; k++)
			centre[k] += set->meshlets[m].center[k] / (float)set->count;
	for (m = 0; m < set->count; m++)
	{
		const struct vf_meshlet *meshlet = &set->meshlets[m];
		float d[3] = { meshlet->center[0] - centre[0], meshlet->center[1] - centre[1],
			meshlet->center[2] - centre[2] };
		float r = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + meshlet->radius;

		if (r > radius)
			radius = r;
	}
	set->focal = cx / tanf(VIEW_FOV * 0.5f * (float)M_PI / 180.0f);
	/* (a little inside the sphere's fit, so the view's edges cross some
	meshlets, as a real view's do) */
	distance = radius / sinf(VIEW_FOV * 0.5f * (float)M_PI / 180.0f) * 0.85f;
	for (k = 0; k < 3; k++)
	{
		forward[k] = -toward_eye[k];
		eye[k] = centre[k] + toward_eye[k] * distance;
	}
	normalise(forward);
	cross(forward, world_up, right);
	normalise(right);
	cross(right, forward, up);
	for (k = 0; k < 3; k++)
	{
		row1[k] = set->focal * right[k] + cx * forward[k];
		row2[k] = -set->focal * up[k] + cy * forward[k];
	}
	memset(set->vp, 0, sizeof(set->vp));
	set->vp[3][0] = flags_float();
	for (k = 0; k < 3; k++)
	{
		set->vp[k][1] = row1[k];
		set->vp[k][2] = row2[k];
		set->vp[k][3] = forward[k];
	}
	set->vp[3][1] = -(row1[0] * eye[0] + row1[1] * eye[1] + row1[2] * eye[2]);
	set->vp[3][2] = -(row2[0] * eye[0] + row2[1] * eye[1] + row2[2] * eye[2]);
	set->vp[3][3] = -(forward[0] * eye[0] + forward[1] * eye[1] + forward[2] * eye[2]);
}

/* (a vertex's sort key for c: rigid ones by node, then blended by triple) */
struct vf_order
{
	uint32_t key;
	uint16_t old;
};

static int order_compare(const void *a, const void *b)
{
	const struct vf_order *x = a, *y = b;

	return x->key != y->key ? (x->key < y->key ? -1 : 1) : (int)x->old - (int)y->old;
}

static uint32_t vertex_key(const struct dc_geometry_model_vertex *v)
{
	int blended = v->weight != 255 && v->weight != 0 && v->nodes[0] != v->nodes[1];
	int node0 = v->weight == 0 ? v->nodes[1] : v->nodes[0];

	return blended ? (1u << 24) | ((uint32_t)v->nodes[0] << 16) | ((uint32_t)v->nodes[1] << 8) | v->weight
		: (uint32_t)node0 << 16;
}

/* each block's meshlets in the loops' layout (vertex_limit: stop there) */
static int set_make(struct vf_set *set, struct dc_geometry_header const *const *blocks, const int *objects,
	int block_count, unsigned long vertex_limit)
{
	size_t bytes = 0;
	char *at;
	int b, m, k;

	/* (the size first) */
	set->count = 0;
	for (b = 0; b < block_count; b++)
	{
		const struct dc_geometry_meshlet *meshlets = dc_geometry_meshlets(blocks[b]);

		for (m = 0; m < blocks[b]->meshlet_count && set->count < SET_MESHLETS; m++)
		{
			if (vertex_limit && set->vertices >= vertex_limit)
				break;
			bytes += (meshlets[m].vertex_count + 2) * (6 + 4 + 32) + (meshlets[m].index_count + 2) * 4 +
				meshlets[m].vertex_count * sizeof(struct vf_group) + 4 * 32;
			set->vertices += meshlets[m].vertex_count;
			set->count++;
		}
	}
	set->memory = memalign(32, bytes);
	if (!set->memory)
		return 0;
	memset(set->memory, 0, bytes);
	at = set->memory;
	set->count = 0;
	set->vertices = 0;
	for (b = 0; b < block_count; b++)
	{
		const struct dc_geometry_header *block = blocks[b];
		const struct dc_geometry_meshlet *meshlets = dc_geometry_meshlets(block);
		int model = block->kind == DC_GEOMETRY_KIND_MODEL, nodes = model && (block->flags & DC_GEOMETRY_NODES);

		for (m = 0; m < block->meshlet_count && set->count < SET_MESHLETS; m++)
		{
			const struct dc_geometry_meshlet *source = &meshlets[m];
			const uint8_t *vertices = dc_geometry_at(block, source->vertices_offset);
			const uint8_t *indices = dc_geometry_at(block, source->indices_offset);
			struct vf_meshlet *meshlet = &set->meshlets[set->count];
			struct vf_order order[MESHLET_VERTICES];
			uint8_t new_index[MESHLET_VERTICES];
			int n = source->vertex_count, strip_length = 0;

			if (vertex_limit && set->vertices >= vertex_limit)
				break;
			if (n > MESHLET_VERTICES)
				continue;
			meshlet->vertex_count = n;
			meshlet->index_count = source->index_count;
			meshlet->object = objects[b];
			for (k = 0; k < 3; k++)
			{
				meshlet->origin[k] = source->origin[k];
				meshlet->center[k] = source->center[k];
			}
			meshlet->step = block->position_step;
			meshlet->radius = source->radius;
			/* (the order: as the block's, or c's groups) */
			for (k = 0; k < n; k++)
			{
				order[k].old = (uint16_t)k;
				order[k].key = nodes ? vertex_key((const struct dc_geometry_model_vertex *)(vertices +
					k * block->vertex_size)) : 0;
			}
			if (nodes)
				qsort(order, n, sizeof(order[0]), order_compare);
			for (k = 0; k < n; k++)
				new_index[order[k].old] = (uint8_t)k;
			meshlet->positions = (int16_t *)at;
			at += ((n + 2) * 6 + 31) & ~31;
			meshlet->normals = (int8_t *)at;
			at += ((n + 2) * 4 + 31) & ~31;
			meshlet->prepacked = (uint8_t *)at;
			at += (n + 2) * 32;
			meshlet->stream = (uint16_t *)at;
			meshlet->strips = meshlet->stream + source->index_count + 2;
			at += (((source->index_count + 2) * 4) + 31) & ~31;
			meshlet->groups = (struct vf_group *)at;
			at += ((n * sizeof(struct vf_group)) + 31) & ~31;
			for (k = 0; k < n; k++)
			{
				const uint8_t *v = vertices + order[k].old * block->vertex_size;
				const int16_t *q = (const int16_t *)v;
				float *pre = (float *)(meshlet->prepacked + k * 32);
				uint32_t *pre_words = (uint32_t *)pre;

				meshlet->positions[k * 3] = q[0];
				meshlet->positions[k * 3 + 1] = q[1];
				meshlet->positions[k * 3 + 2] = q[2];
				if (model)
				{
					const struct dc_geometry_model_vertex *mv = (const struct dc_geometry_model_vertex *)v;

					meshlet->normals[k * 4] = mv->normal[0];
					meshlet->normals[k * 4 + 1] = mv->normal[1];
					meshlet->normals[k * 4 + 2] = mv->normal[2];
					pre[0] = (q[3] * 2 + 1) / 65535.0f;
					pre[1] = (q[4] * 2 + 1) / 65535.0f;
				}
				else
				{
					pre[0] = source->uv_origin[0] + q[3] * block->uv_step;
					pre[1] = source->uv_origin[1] + q[4] * block->uv_step;
					pre[4] = (q[5] * 2 + 1) / 65535.0f;
					pre[5] = (q[6] * 2 + 1) / 65535.0f;
					pre_words[6] = 0xff808080u;
				}
				pre_words[2] = 0xffffffffu;
			}
			/* (the loops read two records past the end: copies of the last) */
			for (k = n; k < n + 2; k++)
				memcpy(&meshlet->positions[k * 3], &meshlet->positions[(n - 1) * 3], 6);
			/* the index stream and its sub-strips */
			meshlet->strip_count = 0;
			meshlet->triangle_count = 0;
			for (k = 0; k < source->index_count; k++)
			{
				meshlet->stream[k] = (uint16_t)(new_index[(indices[k] & 0x7f) % n] * 32);
				strip_length++;
				if ((indices[k] & DC_GEOMETRY_END_OF_STRIP) || k + 1 == source->index_count)
				{
					meshlet->strips[meshlet->strip_count++] = (uint16_t)strip_length;
					meshlet->triangle_count += strip_length >= 3 ? strip_length - 2 : 0;
					strip_length = 0;
				}
			}
			/* c's groups */
			meshlet->group_count = 0;
			for (k = 0; k < n; k++)
			{
				const struct dc_geometry_model_vertex *mv = nodes ?
					(const struct dc_geometry_model_vertex *)(vertices + order[k].old * block->vertex_size) : NULL;
				uint32_t key = order[k].key;

				if (!k || key != order[k - 1].key)
				{
					struct vf_group *group = &meshlet->groups[meshlet->group_count++];

					group->first = (uint16_t)k;
					group->count = 0;
					group->blended = (uint8_t)(key >> 24);
					group->node0 = (uint8_t)(mv ? (mv->weight == 0 ? mv->nodes[1] : mv->nodes[0]) : 0);
					group->node1 = (uint8_t)(mv ? mv->nodes[1] : 0);
					group->weight = (uint8_t)(mv ? mv->weight : 255);
					if (group->node0 >= SET_NODES)
						group->node0 = 0;
					if (group->node1 >= SET_NODES)
						group->node1 = 0;
					if (group->node0 + 1 > set->object_nodes[meshlet->object])
						set->object_nodes[meshlet->object] = group->node0 + 1;
					if (group->node1 + 1 > set->object_nodes[meshlet->object])
						set->object_nodes[meshlet->object] = group->node1 + 1;
				}
				meshlet->groups[meshlet->group_count - 1].count++;
				if (key >> 24)
					set->blended++;
			}
			set->groups += meshlet->group_count;
			set->triangles += meshlet->triangle_count;
			set->vertices += n;
			set->count++;
		}
	}
	return set->count > 0;
}

/* ---------- matrices */

static void xmtrx_load(const float m[4][4])
{
	const float *source = &m[0][0];

	__asm__ __volatile__(
		"fschg\n\t"
		"fmov.d @%0+, xd0\n\t"
		"fmov.d @%0+, xd2\n\t"
		"fmov.d @%0+, xd4\n\t"
		"fmov.d @%0+, xd6\n\t"
		"fmov.d @%0+, xd8\n\t"
		"fmov.d @%0+, xd10\n\t"
		"fmov.d @%0+, xd12\n\t"
		"fmov.d @%0+, xd14\n\t"
		"fschg\n"
		: "+r" (source)
		: "m" (*m));
}

/* out = m times the meshlet's dequantisation (q to origin + q step) */
static void dequantised(float out[4][4], const float m[4][4], const struct vf_meshlet *meshlet)
{
	int row;

	for (row = 0; row < 4; row++)
	{
		out[0][row] = m[0][row] * meshlet->step;
		out[1][row] = m[1][row] * meshlet->step;
		out[2][row] = m[2][row] * meshlet->step;
		out[3][row] = m[0][row] * meshlet->origin[0] + m[1][row] * meshlet->origin[1] +
			m[2][row] * meshlet->origin[2] + m[3][row];
	}
}

/* out = a b (affine b) */
static void multiply(float out[4][4], const float a[4][4], const float b[4][4])
{
	int column, row;

	for (column = 0; column < 4; column++)
		for (row = 0; row < 4; row++)
			out[column][row] = a[0][row] * b[column][0] + a[1][row] * b[column][1] + a[2][row] * b[column][2] +
				a[3][row] * b[column][3];
}

/* a node's matrix: near the identity, each its own (the timing does not
care what they are; the picture stays in the view) */
static void node_matrix(float out[4][4], int node)
{
	float angle = 0.01f * (float)node, c = cosf(angle), s = sinf(angle);

	memset(out, 0, 16 * sizeof(float));
	out[0][0] = c;
	out[0][1] = s;
	out[1][0] = -s;
	out[1][1] = c;
	out[2][2] = 1.0f;
	out[3][2] = 0.002f * (float)node;
	out[3][3] = 1.0f;
}

/* the meshlet's sphere wholly inside the view (no outcodes needed) */
static int sphere_inside(const struct vf_set *set, const struct vf_meshlet *meshlet)
{
	const float (*m)[4] = set->vp;
	const float *c = meshlet->center;
	float w = m[0][3] * c[0] + m[1][3] * c[1] + m[2][3] * c[2] + m[3][3];
	float x, y, r;

	if (w - meshlet->radius <= 0.01f)
		return 0;
	x = (m[0][1] * c[0] + m[1][1] * c[1] + m[2][1] * c[2] + m[3][1]) / w;
	y = (m[0][2] * c[0] + m[1][2] * c[1] + m[2][2] * c[2] + m[3][2]) / w;
	r = set->focal * meshlet->radius / (w - meshlet->radius);
	return x - r >= 0.0f && x + r <= VIEW_WIDTH && y - r >= 0.0f && y + r <= VIEW_HEIGHT;
}

/* ---------- the C references (the check) */

static void reference_transform(const float m[4][4], const int16_t *positions, int count, char *staging,
	int outcodes, const float bounds[4])
{
	int k;

	for (k = 0; k < count; k++)
	{
		float q[3] = { positions[k * 3], positions[k * 3 + 1], positions[k * 3 + 2] }, out[4];
		uint32_t *record = (uint32_t *)(staging + k * 32);
		float *f = (float *)record;
		int row;

		for (row = 0; row < 4; row++)
			out[row] = m[0][row] * q[0] + m[1][row] * q[1] + m[2][row] * q[2] + m[3][row];
		f[0] = out[0];
		f[3] = 1.0f / out[3];
		f[1] = out[1] * f[3];
		f[2] = out[2] * f[3];
		if (outcodes)
			record[4] = (uint32_t)((f[1] < bounds[0]) << 3 | (f[1] > bounds[1]) << 2 | (f[2] < bounds[2]) << 1 |
				(f[2] > bounds[3]));
	}
}

static unsigned long reference_walk(const struct vf_meshlet *meshlet, const char *staging, int flip, int outcodes,
	struct vf_run *runs)
{
	const uint16_t *stream = meshlet->stream;
	unsigned long run_count = 0;
	int s, t;

	for (s = 0; s < meshlet->strip_count; s++)
	{
		int n = meshlet->strips[s], open = 0, first = 0;

		for (t = 0; t + 2 < n; t++)
		{
			const float *a = (const float *)(staging + stream[t]), *b = (const float *)(staging + stream[t + 1]),
				*c = (const float *)(staging + stream[t + 2]);
			float p = (b[1] - a[1]) * (c[2] - b[2]), q = (b[2] - a[2]) * (c[1] - b[1]);
			int faces = (t & 1) ^ flip ? p > q : q > p, drawn = faces;

			if (outcodes)
				drawn = drawn && !(((const uint32_t *)a)[4] & ((const uint32_t *)b)[4] & ((const uint32_t *)c)[4]);
			if (drawn && !open)
			{
				first = t;
				open = 1;
			}
			else if (!drawn && open)
			{
				runs[run_count].start = stream + first;
				runs[run_count++].count = (unsigned long)(t + 2 - first); /* (its triangles' vertices) */
				open = 0;
			}
		}
		if (open)
		{
			runs[run_count].start = stream + first;
			runs[run_count++].count = (unsigned long)(n - first);
		}
		stream += n;
	}
	return run_count;
}

static uintptr_t reference_emit(const struct vf_run *runs, unsigned long run_count, uintptr_t out,
	const char *staging, const char *uv, const char *colour)
{
	unsigned long r, k;

	for (r = 0; r < run_count; r++)
		for (k = 0; k < runs[r].count; k++, out += 32)
		{
			uint32_t *d = (uint32_t *)out;
			unsigned offset = runs[r].start[k];

			memcpy(d, staging + offset, 16);
			memcpy(d + 4, uv + offset, 8);
			memcpy(d + 6, colour + offset, 8);
			if (k + 1 == runs[r].count)
				d[0] = 0xf0000000u;
		}
	return out;
}

/* ---------- the windows */

static int counter_works;

static uint64_t cycles(void)
{
	return counter_works ? perf_cntr_count(PRFC0) : timer_ns_gettime64() / 5;
}

static char staging_cached[STAGING_RECORDS * 32] __attribute__((aligned(32)));
static struct vf_run runs_cached[DC_GEOMETRY_MESHLET_INDICES] __attribute__((aligned(32)));
/* (window d's: the operand cache's RAM, dc/cache.h's 0x7c001000 and on) */
#define OCR_STAGING ((char *)0x7c001000)
#define OCR_RUNS ((struct vf_run *)0x7c002400) /* (a meshlet's at most 128 runs) */

static const uint32_t pass_headers[2][8] __attribute__((aligned(32))) =
{
	{ 0x82840012u, 0x90800000u, 0x20800440u, 0x00000000u, 0, 0, 0, 0 },
	{ 0x82840012u, 0x90800000u, 0x949004c0u, 0x00000000u, 0, 0, 0, 0 },
};

enum { WINDOW_A, WINDOW_B, WINDOW_C, WINDOW_D, WINDOW_E, WINDOWS };
static const char window_keys[WINDOWS] = { 'a', 'b', 'c', 'd', 'e' };

#define VIDEO_SCRATCH (64 * 1024)
#define CHUNK_BYTES (48 * 1024)

static struct
{
	pvr_ptr_t video;
	uintptr_t video_sq, video_sq_end;
	char *chunks[2];
	int chunk;
	uintptr_t chunk_sq, chunk_sq_end;
	uint64_t dma_wait;
	int stages;
	uint64_t stage[3];
	unsigned long ta_vertices;
	uint32_t colours[2][66] __attribute__((aligned(32)));
	float nodes_view[2][SET_NODES][4][4];
} run;

static const float light_direction[3] = { 0.48f, 0.36f, 0.8f };

/* a store-queue address for memory at p */
static uintptr_t sq_address(const void *p)
{
	return (uintptr_t)SQ_MASK_DEST(p);
}

/* (e) the chunk written so far sent, the other taken */
static uintptr_t chunk_send(uintptr_t sq)
{
	char *chunk = run.chunks[run.chunk];
	uintptr_t start = sq_address(chunk);
	unsigned long bytes = sq - start;
	uint64_t wait = cycles();

	sq_wait();
	while (!pvr_dma_ready())
		;
	run.dma_wait += cycles() - wait;
	if (bytes)
		pvr_dma_transfer((void *)(((uintptr_t)chunk & 0x1fffffff) | 0xa0000000), (uintptr_t)run.video, bytes,
			PVR_DMA_VRAM64, false, NULL, NULL);
	run.chunk ^= 1;
	run.chunk_sq = sq_address(run.chunks[run.chunk]);
	run.chunk_sq_end = run.chunk_sq + CHUNK_BYTES;
	return run.chunk_sq;
}

static uintptr_t room(int window, uintptr_t sq, unsigned long bytes)
{
	if (window == WINDOW_E)
		return sq + bytes > run.chunk_sq_end ? chunk_send(sq) : sq;
	return sq + bytes > run.video_sq_end ? run.video_sq : sq;
}

static void colours_make(uint32_t *colours)
{
	static const float ambient[3] = { 0.25f, 0.27f, 0.3f }, colour[3] = { 0.8f, 0.75f, 0.7f };
	int k, c;

	for (k = 0; k < 66; k++)
	{
		float d = ((float)k - 32.0f) / 31.5f;
		uint32_t packed = 0xff000000u;

		if (d < 0.0f)
			d = 0.0f;
		for (c = 0; c < 3; c++)
		{
			float v = ambient[c] + d * colour[c];
			int byte = (int)(v * 255.0f);

			packed |= (uint32_t)(byte > 255 ? 255 : byte) << (16 - 8 * c);
		}
		colours[k] = packed;
	}
}

/* one window over one set: its cycles */
static uint64_t set_run(struct vf_set *set, int window, char *staging, struct vf_run *runs)
{
	static const struct vf_transform_args zero_args;
	unsigned long (*const walks[2][2])(const struct vf_walk_args *) =
	{
		{ vf_walk_oc_0, vf_walk_oc_1 }, { vf_walk_in_0, vf_walk_in_1 },
	};
	struct vf_transform_args transform = zero_args;
	struct vf_walk_args walk;
	struct vf_emit_args emit;
	struct vf_light_args light;
	uint64_t start = cycles(), mark = 0;
	uintptr_t sq = window == WINDOW_E ? run.chunk_sq : run.video_sq;
	int m, object, pass;

	transform.bounds[1] = VIEW_WIDTH;
	transform.bounds[3] = VIEW_HEIGHT;
	run.dma_wait = 0;
	/* each object's: b's colours, c's nodes into the view */
	for (object = 0; object < set->objects; object++)
	{
		if (window == WINDOW_B)
			colours_make(run.colours[object]);
		if (window == WINDOW_C)
		{
			int node;

			for (node = 0; node < set->object_nodes[object]; node++)
			{
				float n[4][4];

				node_matrix(n, node);
				multiply(run.nodes_view[object][node], set->vp, n);
			}
		}
	}
	if (window == WINDOW_B)
	{
		/* (the direction into the normals' space, times 31.5/127, and the
		table's middle) */
		float scale = 31.5f / 127.0f;

		light.light[0] = light_direction[0] * scale;
		light.light[1] = light_direction[1] * scale;
		light.light[2] = light_direction[2] * scale;
		light.light[3] = 32.0f;
	}
	for (m = 0; m < set->count; m++)
	{
		const struct vf_meshlet *meshlet = &set->meshlets[m];
		int inside = sphere_inside(set, meshlet);
		unsigned long run_count;

		if (run.stages)
			mark = cycles();
		transform.staging = staging + 16;
		if (window != WINDOW_C)
		{
			float matrix[4][4] __attribute__((aligned(32)));

			dequantised(matrix, set->vp, meshlet);
			xmtrx_load(matrix);
			transform.positions = meshlet->positions;
			transform.prepacked = meshlet->prepacked;
			transform.pairs = (meshlet->vertex_count + 1) >> 1;
			if (inside)
				vf_transform_in(&transform);
			else
				vf_transform_oc(&transform);
		}
		else
		{
			static float folded[SET_NODES][4][4] __attribute__((aligned(32)));
			static unsigned long stamps[SET_NODES], stamp;
			float (*nodes)[4][4] = run.nodes_view[meshlet->object];
			int g;

			/* (each node the meshlet uses, its dequantisation folded in once) */
			stamp++;
			for (g = 0; g < meshlet->group_count; g++)
			{
				const struct vf_group *group = &meshlet->groups[g];

				if (stamps[group->node0] != stamp)
				{
					dequantised(folded[group->node0], nodes[group->node0], meshlet);
					stamps[group->node0] = stamp;
				}
				if (group->blended && stamps[group->node1] != stamp)
				{
					dequantised(folded[group->node1], nodes[group->node1], meshlet);
					stamps[group->node1] = stamp;
				}
			}
			for (g = 0; g < meshlet->group_count; g++)
			{
				const struct vf_group *group = &meshlet->groups[g];

				if (group->blended)
				{
					/* the 12 components that differ (the first row is the
					command word's, every node's the same) */
					float blend[4][4] __attribute__((aligned(32)));
					const float (*a)[4] = folded[group->node0], (*b)[4] = folded[group->node1];
					float w = (float)group->weight * (1.0f / 255.0f);
					int column;

					for (column = 0; column < 4; column++)
					{
						blend[column][0] = a[column][0];
						blend[column][1] = b[column][1] + w * (a[column][1] - b[column][1]);
						blend[column][2] = b[column][2] + w * (a[column][2] - b[column][2]);
						blend[column][3] = b[column][3] + w * (a[column][3] - b[column][3]);
					}
					xmtrx_load(blend);
				}
				else
					xmtrx_load(folded[group->node0]);
				transform.positions = meshlet->positions + group->first * 3;
				transform.prepacked = meshlet->prepacked + group->first * 32;
				transform.staging = staging + group->first * 32 + 16;
				transform.pairs = (group->count + 1) >> 1;
				if (inside)
					vf_transform_in(&transform);
				else
					vf_transform_oc(&transform);
			}
		}
		if (window == WINDOW_B)
		{
			light.normals = meshlet->normals;
			light.pairs = (meshlet->vertex_count + 1) >> 1;
			light.staging = staging + 24;
			light.colours = run.colours[meshlet->object];
			vf_light(&light);
		}
		if (run.stages)
		{
			uint64_t now = cycles();

			run.stage[0] += now - mark;
			mark = now;
		}
		walk.stream = meshlet->stream;
		walk.strips = meshlet->strips;
		walk.strip_count = meshlet->strip_count;
		walk.staging = staging;
		walk.runs = runs;
		run_count = walks[inside][set->flip](&walk);
		if (run.stages)
		{
			uint64_t now = cycles();

			run.stage[1] += now - mark;
			mark = now;
		}
		for (pass = 0; pass < set->passes; pass++)
		{
			uint32_t *header;

			sq = room(window, sq, 32 * (1 + 3 * (unsigned long)meshlet->triangle_count));
			header = (uint32_t *)sq;
			header[0] = pass_headers[pass][0];
			header[1] = pass_headers[pass][1];
			header[2] = pass_headers[pass][2];
			header[3] = pass_headers[pass][3];
			header[4] = header[5] = header[6] = header[7] = 0;
			__asm__ __volatile__("pref @%0" : : "r"(header) : "memory");
			emit.runs = runs;
			emit.run_count = run_count;
			emit.sq = sq + 32;
			emit.staging = staging;
			emit.uv = (const char *)meshlet->prepacked + 16 * pass;
			emit.colour = window == WINDOW_B ? staging + 24 : (const char *)meshlet->prepacked + 16 * pass + 8;
			sq = vf_emit(&emit);
		}
		if (run.stages)
			run.stage[2] += cycles() - mark;
	}
	if (window == WINDOW_E)
	{
		uint64_t wait;

		chunk_send(sq);
		wait = cycles();
		while (!pvr_dma_ready())
			;
		run.dma_wait += cycles() - wait;
	}
	sq_wait();
	return cycles() - start;
}

/* ---------- the check: each meshlet's loops against the references */

static int fx_count;

static int set_check(struct vf_set *set)
{
	static char staging_a[STAGING_RECORDS * 32] __attribute__((aligned(32)));
	static char staging_b[STAGING_RECORDS * 32] __attribute__((aligned(32)));
	static struct vf_run runs_a[DC_GEOMETRY_MESHLET_INDICES], runs_b[DC_GEOMETRY_MESHLET_INDICES];
	unsigned long (*const walks[2][2])(const struct vf_walk_args *) =
	{
		{ vf_walk_oc_0, vf_walk_oc_1 }, { vf_walk_in_0, vf_walk_in_1 },
	};
	char *out_a = memalign(32, 32 * 3 * DC_GEOMETRY_MESHLET_INDICES);
	char *out_b = memalign(32, 32 * 3 * DC_GEOMETRY_MESHLET_INDICES);
	int bad = 0, m, flip;
	unsigned long drawn[2] = { 0, 0 };

	if (!out_a || !out_b)
	{
		free(out_a);
		free(out_b);
		return set->count;
	}
	/* the culling's sense: whichever draws more (a structure seen from above,
	a model's facing half) */
	for (flip = 0; flip < 2; flip++)
		for (m = 0; m < set->count; m++)
		{
			const struct vf_meshlet *meshlet = &set->meshlets[m];
			float matrix[4][4];
			const float bounds[4] = { 0.0f, VIEW_WIDTH, 0.0f, VIEW_HEIGHT };
			unsigned long r, count;

			dequantised(matrix, set->vp, meshlet);
			reference_transform(matrix, meshlet->positions, meshlet->vertex_count, staging_b, 1, bounds);
			count = reference_walk(meshlet, staging_b, flip, 0, runs_b);
			for (r = 0; r < count; r++)
				drawn[flip] += runs_b[r].count - 2;
		}
	set->flip = drawn[1] > drawn[0];
	set->ta_vertices = set->drawn = set->inside = 0;
	for (m = 0; m < set->count; m++)
	{
		const struct vf_meshlet *meshlet = &set->meshlets[m];
		struct vf_transform_args transform;
		struct vf_walk_args walk;
		struct vf_emit_args emit;
		float matrix[4][4] __attribute__((aligned(32)));
		int inside = sphere_inside(set, meshlet), k, wrong = 0, pass;
		unsigned long count_a, count_b, r;

		memset(&transform, 0, sizeof(transform));
		transform.bounds[1] = VIEW_WIDTH;
		transform.bounds[3] = VIEW_HEIGHT;
		dequantised(matrix, set->vp, meshlet);
		xmtrx_load(matrix);
		memset(staging_a, 0, sizeof(staging_a));
		transform.positions = meshlet->positions;
		transform.prepacked = meshlet->prepacked;
		transform.staging = staging_a + 16;
		transform.pairs = (meshlet->vertex_count + 1) >> 1;
		vf_transform_oc(&transform);
		reference_transform(matrix, meshlet->positions, meshlet->vertex_count, staging_b, 1, transform.bounds);
		for (k = 0; k < meshlet->vertex_count; k++)
		{
			const float *a = (const float *)(staging_a + k * 32), *b = (const float *)(staging_b + k * 32);
			const uint32_t *ia = (const uint32_t *)a, *ib = (const uint32_t *)b;
			int near_edge = fabsf(a[1]) < 0.05f || fabsf(a[1] - VIEW_WIDTH) < 0.05f || fabsf(a[2]) < 0.05f ||
				fabsf(a[2] - VIEW_HEIGHT) < 0.05f;

			if (ia[0] != 0xe0000000u)
				fx_count++;
			if (fabsf(a[1] - b[1]) > 0.05f + 1e-4f * fabsf(b[1]) || fabsf(a[2] - b[2]) > 0.05f + 1e-4f * fabsf(b[2]) ||
				fabsf(a[3] - b[3]) > 1e-4f * fabsf(b[3]) || (!near_edge && ia[4] != ib[4]))
			{
				if (!wrong && bad < 3)
					printf("halo: vertex floor: %c meshlet %d vertex %d: (%g %g %g oc %lu), the reference's (%g %g %g "
						"oc %lu)\n", set->key, m, k, a[1], a[2], a[3], (unsigned long)ia[4], b[1], b[2], b[3],
						(unsigned long)ib[4]);
				wrong = 1;
			}
		}
		/* (the walk and the emission from the same staging: exact) */
		walk.stream = meshlet->stream;
		walk.strips = meshlet->strips;
		walk.strip_count = meshlet->strip_count;
		walk.staging = staging_a;
		walk.runs = runs_a;
		count_a = walks[inside][set->flip](&walk);
		count_b = reference_walk(meshlet, staging_a, set->flip, !inside, runs_b);
		for (r = 0; r < count_a && r < count_b; r++)
			if (runs_a[r].start != runs_b[r].start || runs_a[r].count != runs_b[r].count)
			{
				if (!wrong && bad < 3)
					printf("halo: vertex floor: %c meshlet %d run %lu: (%d, %lu), the reference's (%d, %lu)\n",
						set->key, m, r, (int)(runs_a[r].start - meshlet->stream), runs_a[r].count,
						(int)(runs_b[r].start - meshlet->stream), runs_b[r].count);
				wrong = 1;
			}
		if (count_a != count_b)
			wrong = 1;
		for (pass = 0; pass < set->passes && !wrong; pass++)
		{
			const char *uv = (const char *)meshlet->prepacked + 16 * pass;
			uintptr_t end_a, end_b;

			emit.runs = runs_a;
			emit.run_count = count_a;
			emit.sq = (uintptr_t)out_a;
			emit.staging = staging_a;
			emit.uv = uv;
			emit.colour = uv + 8;
			end_a = vf_emit(&emit);
			end_b = reference_emit(runs_a, count_a, (uintptr_t)out_b, staging_a, uv, uv + 8);
			if (end_a - (uintptr_t)out_a != end_b - (uintptr_t)out_b ||
				memcmp(out_a, out_b, end_b - (uintptr_t)out_b))
			{
				if (bad < 3)
					printf("halo: vertex floor: %c meshlet %d pass %d: the emission's %lu bytes, the reference's %lu\n",
						set->key, m, pass, (unsigned long)(end_a - (uintptr_t)out_a),
						(unsigned long)(end_b - (uintptr_t)out_b));
				wrong = 1;
			}
		}
		for (r = 0; r < count_b; r++)
		{
			set->drawn += runs_b[r].count - 2;
			set->ta_vertices += runs_b[r].count * set->passes;
		}
		set->inside += inside;
		bad += wrong;
		if (wrong && bad <= 3)
			printf("halo: vertex floor: %c meshlet %d: the loops differ from the references (runs %lu, %lu)\n",
				set->key, m, count_a, count_b);
	}
	free(out_a);
	free(out_b);
	return bad;
}

/* ---------- the runs */

static const struct
{
	char key;
	perf_cntr_event_t event;
} events[] =
{
	{ 'i', PMCR_INSTRUCTION_ISSUED_MODE },
	{ 'p', PMCR_PARALLEL_INSTRUCTION_ISSUED_MODE },
	{ 's', PMCR_PIPELINE_FREEZE_BY_DCACHE_MISS_MODE },
	{ 'm', PMCR_OPERAND_CACHE_READ_MISS_MODE },
};
#define EVENTS ((int)(sizeof(events) / sizeof(events[0])))

static struct
{
	double cycles, counts[EVENTS], stage[3], dma;
	int done;
} results[WINDOWS][3];

static int window_takes(int window, const struct vf_set *set)
{
	if (!set->ready)
		return 0;
	if (window == WINDOW_B || window == WINDOW_C)
		return set->key != 'S';
	return 1;
}

static void window_measure(int window, int s)
{
	struct vf_set *set = &sets[s];
	char *staging = window == WINDOW_D ? OCR_STAGING : staging_cached;
	struct vf_run *runs = window == WINDOW_D ? OCR_RUNS : runs_cached;
	double best = 0.0;
	int e, repeat, state;

	for (e = 0; e <= EVENTS; e++)
		for (repeat = 0; repeat < (e < EVENTS ? (e ? 1 : 3) : 1); repeat++)
		{
			uint64_t count, took;

			if (e < EVENTS)
			{
				perf_cntr_stop(PRFC1);
				perf_cntr_clear(PRFC1);
				perf_cntr_start(PRFC1, events[e].event, PMCR_COUNT_CPU_CYCLES);
			}
			run.stages = e == EVENTS;
			memset(run.stage, 0, sizeof(run.stage));
			state = irq_disable();
			dcache_purge_all();
			if (window == WINDOW_D)
			{
				dcache_toggle_ocram(true);
				memset(OCR_STAGING, 0, STAGING_RECORDS * 32);
			}
			count = perf_cntr_count(PRFC1);
			took = set_run(set, window, staging, runs);
			count = perf_cntr_count(PRFC1) - count;
			if (window == WINDOW_D)
			{
				dcache_purge_all();
				dcache_toggle_ocram(false);
				dcache_purge_all();
			}
			irq_restore(state);
			if (e < EVENTS)
			{
				results[window][s].counts[e] = (double)count / (double)set->vertices;
				if (!best || (double)took < best)
					best = (double)took;
				if (window == WINDOW_E)
					results[window][s].dma = (double)run.dma_wait / (double)set->vertices;
			}
			else
			{
				int k;

				for (k = 0; k < 3; k++)
					results[window][s].stage[k] = (double)run.stage[k] / (double)set->vertices;
			}
		}
	perf_cntr_stop(PRFC1);
	results[window][s].cycles = best / (double)set->vertices;
	results[window][s].done = 1;
}

static int sets_find(void)
{
	static const float toward_eye[3][3] = { { 0.35f, 0.25f, 1.0f }, { 1.0f, 0.3f, 0.25f }, { 1.0f, 0.3f, 0.25f } };
	static const char keys[3] = { 'S', 'F', 'C' };
	struct dc_geometry_header const *blocks[SET_BLOCKS];
	int objects[SET_BLOCKS];
	int counts[4], set, k;

	for (set = 0; set < 4; set++)
	{
		counts[set] = halo_dc_vertex_floor_blocks(set, blocks, SET_BLOCKS);
		if (!counts[set])
			return 0;
	}
	for (set = 0; set < 3; set++)
	{
		struct vf_set *s = &sets[set];
		int count = 0;

		memset(s, 0, sizeof(*s));
		s->key = keys[set];
		s->passes = set ? 1 : 2;
		s->objects = set == 1 ? 2 : 1;
		/* (the first person: the arms, object 0, then the rifle, object 1) */
		count = halo_dc_vertex_floor_blocks(set ? set + (set == 2) : 0, blocks, SET_BLOCKS);
		for (k = 0; k < count; k++)
			objects[k] = 0;
		if (set == 1)
		{
			int arms = count;

			count += halo_dc_vertex_floor_blocks(2, blocks + count, SET_BLOCKS - count);
			for (k = arms; k < count; k++)
				objects[k] = 1;
		}
		if (!set_make(s, blocks, objects, count, set ? 0 : STRUCTURE_VERTICES))
			continue;
		set_view(s, toward_eye[set]);
		s->ready = 1;
	}
	return 1;
}

static int found, done;
static unsigned long found_frame;

/* the game thread, each frame (dc_bench.c): once the map's sets are found
and a second has passed, the windows, then the pages on the screen */
void halo_dc_vertex_floor_frame(unsigned long frame)
{
	const char *texts[PAGES];
	int page, s, window, bad = 0;
	char key[8];

	if (done || frame < 60)
		return;
	/* (the stores' scratch in video memory taken before the map's textures
	fill it) */
	if (!run.video && !found)
		run.video = pvr_mem_malloc(VIDEO_SCRATCH);
	if (!found)
	{
		if (frame % 30 || !sets_find())
			return;
		found = 1;
		found_frame = frame;
		printf("halo: vertex floor: sets found at frame %lu: S %d meshlets %lu vertices, F %d %lu, C %d %lu\n",
			frame, sets[0].count, sets[0].vertices, sets[1].count, sets[1].vertices, sets[2].count,
			sets[2].vertices);
		return;
	}
	if (frame < found_frame + 60)
		return;
	done = 1;
	dc_pvr_dma_wait();
	{
		uint64_t first = perf_cntr_count(PRFC0);
		volatile int spin;

		for (spin = 0; spin < 1000; spin++)
			;
		counter_works = perf_cntr_count(PRFC0) != first;
	}
	run.chunks[0] = memalign(32, CHUNK_BYTES);
	run.chunks[1] = memalign(32, CHUNK_BYTES);
	if (!run.video || !run.chunks[0] || !run.chunks[1])
	{
		word("pc", counter_works);
		word("ok", -1.0);
		goto pages;
	}
	/* (the chunks never in the cache: the store queues write past it) */
	dcache_purge_range((uintptr_t)run.chunks[0], CHUNK_BYTES);
	dcache_purge_range((uintptr_t)run.chunks[1], CHUNK_BYTES);
	for (s = 0; s < 3; s++)
		if (sets[s].ready)
			bad += set_check(&sets[s]);
	run.video_sq = sq_address((void *)(((uintptr_t)run.video & 0xffffff) | PVR_TA_TEX_MEM));
	run.video_sq_end = run.video_sq + VIDEO_SCRATCH;
	for (window = 0; window < WINDOWS; window++)
	{
		/* (the store queues' area: video memory's, or main memory's for e) */
		if (window == WINDOW_E)
		{
			sq_lock(run.chunks[0]);
			run.chunk = 0;
			run.chunk_sq = sq_address(run.chunks[0]);
			run.chunk_sq_end = run.chunk_sq + CHUNK_BYTES;
		}
		else
			sq_lock((void *)(((uintptr_t)run.video & 0xffffff) | PVR_TA_TEX_MEM));
		for (s = 0; s < 3; s++)
			if (window_takes(window, &sets[s]))
				window_measure(window, s);
		sq_unlock();
	}
	/* the words, the most wanted first */
	word("pc", counter_works);
	word("ok", bad);
	word("fx", fx_count);
	for (window = 0; window < WINDOWS; window++)
		for (s = 0; s < 3; s++)
			if (results[window][s].done)
			{
				snprintf(key, sizeof(key), "%c%cc", window_keys[window], sets[s].key);
				word(key, results[window][s].cycles);
			}
	for (s = 0; s < 3; s++)
	{
		struct vf_set *set = &sets[s];
		double v = (double)set->vertices;

		if (!set->ready)
			continue;
		snprintf(key, sizeof(key), "%cv", set->key);
		word(key, v);
		snprintf(key, sizeof(key), "%cn", set->key);
		word(key, (double)set->ta_vertices / v);
		snprintf(key, sizeof(key), "%cr", set->key);
		word(key, (double)set->drawn / v);
		snprintf(key, sizeof(key), "%ci", set->key);
		word(key, (double)set->inside / (double)set->count);
		if (s)
		{
			snprintf(key, sizeof(key), "%cb", set->key);
			word(key, (double)set->blended / v);
			snprintf(key, sizeof(key), "%cg", set->key);
			word(key, (double)set->groups / (double)set->count);
		}
	}
	for (s = 0; s < 3; s++)
		if (results[WINDOW_A][s].done)
		{
			int k;

			for (k = 0; k < 3; k++)
			{
				snprintf(key, sizeof(key), "a%c%c", sets[s].key, "twe"[k]);
				word(key, results[WINDOW_A][s].stage[k]);
			}
		}
	for (s = 0; s < 3; s++)
		if (results[WINDOW_E][s].done)
		{
			snprintf(key, sizeof(key), "e%cd", sets[s].key);
			word(key, results[WINDOW_E][s].dma);
		}
	if (counter_works)
	{
		int e;

		for (e = 0; e < EVENTS; e++)
			for (window = 0; window < WINDOWS; window++)
				for (s = 0; s < 3; s++)
					if (results[window][s].done)
					{
						snprintf(key, sizeof(key), "%c%c%c", window_keys[window], sets[s].key, events[e].key);
						word(key, results[window][s].counts[e]);
					}
	}
pages:
	if (run.video)
		pvr_mem_free(run.video);
	free(run.chunks[0]);
	free(run.chunks[1]);
	for (s = 0; s < 3; s++)
		free(sets[s].memory);
	for (page = 0; page < pages_used; page++)
	{
		char *mark = strstr(page_text[page], "/#");

		if (mark)
			mark[1] = (char)('0' + pages_used);
		texts[page] = page_text[page];
		printf("halo: vertex floor: page %d: %s\n", page + 1, page_text[page]);
	}
	halo_dc_perf_overlay_qr_pages(texts, pages_used);
}

#endif
