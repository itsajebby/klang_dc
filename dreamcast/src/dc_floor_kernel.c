/*
DC_FLOOR_KERNEL.C

The floor kernels' C side (phase N14a, dc_floor_kernel.h): the choice of
the assembly loops' variants (dc_floor_kernel_sh4.S), their references,
the walk, and the operand cache's RAM switched on and off a batch. Built
with build.py --floor-kernels only.
*/

#ifdef HALO_DC_FLOOR_KERNELS

#include <stdio.h>
#include <string.h>

#include <arch/cache.h>
#include <arch/irq.h>
#include <dc/cache.h>

#include "dc_bench.h"
#include "dc_floor_kernel.h"

void dc_fk_transform_plain(struct dc_fk_transform *transform);
void dc_fk_transform_fog(struct dc_fk_transform *transform);
void dc_fk_transform_near(struct dc_fk_transform *transform);
void dc_fk_transform_near_fog(struct dc_fk_transform *transform);
#ifdef HALO_DC_STRUCTURE_DRIVER_BUILT
void dc_fk_transform_range_plain(struct dc_fk_transform *transform);
void dc_fk_transform_range_fog(struct dc_fk_transform *transform);
void dc_fk_transform_range_near(struct dc_fk_transform *transform);
void dc_fk_transform_range_near_fog(struct dc_fk_transform *transform);
void dc_fk_detail_keys_plain(struct dc_fk_detail *detail);
void dc_fk_detail_keys_fog(struct dc_fk_detail *detail);
#if defined(HALO_DC_DETAIL_LAZY) || defined(HALO_DC_DETAIL_LAZY_AB)
void dc_fk_detail_keys_list_plain(struct dc_fk_detail *detail);
void dc_fk_detail_keys_list_fog(struct dc_fk_detail *detail);
#endif
#endif
uintptr_t dc_fk_emit_base(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_base_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_lightmap(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_lightmap_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_affine(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_affine_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_base(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_base_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_lightmap(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_lightmap_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_base_20(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_base_keyed_20(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_lightmap_20(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_shared_lightmap_keyed_20(const struct dc_fk_emit *emit);
#ifdef HALO_DC_FAR_VERTEX_LIGHT
uintptr_t dc_fk_emit_lit(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_lit_20(const struct dc_fk_emit *emit);
uintptr_t dc_fk_emit_lit_v1(const struct dc_fk_emit *emit);
#endif
#if defined(HALO_DC_FK_SCHEDULED) || defined(HALO_DC_FK_SCHEDULED_CHECK)
/* port: (FKS, small-wins row 44, build.py --fk-scheduled) the emission software-pipelined by one vertex
(dc_floor_kernel_scheduled_sh4.S): each dc_fk_emit_*'s TA words, in another order of the same operations;
--fk-scheduled-check draws with it in odd frames ('sdigest:' lines: a freeze scene's are all the same) */
uintptr_t dc_fks_emit_base(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_base_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_lightmap(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_lightmap_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_affine(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_affine_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_base(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_base_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_lightmap(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_lightmap_keyed(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_base_20(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_base_keyed_20(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_lightmap_20(const struct dc_fk_emit *emit);
uintptr_t dc_fks_emit_shared_lightmap_keyed_20(const struct dc_fk_emit *emit);
#endif
#if defined(HALO_DC_FK_SCHEDULED_CHECK)
#include "dc_pvr.h"
#define FKS_EMIT(name) ((dc_pvr_frames() & 1) ? dc_fks_emit_##name : dc_fk_emit_##name)
#elif defined(HALO_DC_FK_SCHEDULED)
#define FKS_EMIT(name) dc_fks_emit_##name
#else
#define FKS_EMIT(name) dc_fk_emit_##name
#endif

/* ---------- transform */

/* (phase N51: a loop with two vertices in flight where the switch is on; in
a check build, build.py --floor-kernels-check, the one-vertex loop too, into
a copy of the staging records, and every word compared) */
#if (defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)) && defined(HALO_DC_FLOOR_CHECK)
static void fk_two_both(void (*two)(struct dc_fk_transform *), void (*one)(struct dc_fk_transform *),
	struct dc_fk_transform *transform)
{
	static struct dc_fk_stage staging[128] __attribute__((aligned(32)));
	static unsigned long calls, vertices, wrong;
	struct dc_fk_transform old = *transform;
	unsigned long index;

	if (two == one || transform->count > 128)
	{
		two(transform);
		return;
	}
	old.staging = staging;
	one(&old);
	two(transform);
	for (index = 0; index < transform->count; index++)
	{
		uint32_t const *got = (uint32_t const *)&transform->staging[index];
		uint32_t const *wanted = (uint32_t const *)&staging[index];
		int word;

		for (word = 0; word < 7; word++)
		{
			if (got[word] != wanted[word] && wrong++ < 16)
				printf("halo: floor kernels: two in flight: record %lu word %d differs: %08lx, not %08lx\n", index,
					word, (unsigned long)got[word], (unsigned long)wanted[word]);
		}
	}
	if ((old.or_codes != transform->or_codes || old.and_codes != transform->and_codes ||
		old.densest != transform->densest) && wrong++ < 16)
		printf("halo: floor kernels: two in flight: the codes differ: %08lx %08lx %ld, not %08lx %08lx %ld\n",
			transform->or_codes, transform->and_codes, transform->densest, old.or_codes, old.and_codes, old.densest);
	vertices += transform->count;
	if (!(++calls & 16383))
		printf("halo: floor kernels: two in flight: checked %lu calls, %lu vertices, %lu words wrong\n", calls, vertices,
			wrong);
}
#define FK_TWO(two, one, transform) fk_two_both(DC_FK_TWO(two, one), one, transform)
#else
#define FK_TWO(two, one, transform) (DC_FK_TWO(two, one))(transform)
#endif

void dc_fk_transform(struct dc_fk_transform *transform)
{
	int fog = transform->fog_maximum > 0;

	if (transform->near)
	{
		if (fog)
			FK_TWO(dc_fk_transform_near_fog_two, dc_fk_transform_near_fog, transform);
		else
			FK_TWO(dc_fk_transform_near_two, dc_fk_transform_near, transform);
	}
	else if (fog)
		FK_TWO(dc_fk_transform_fog_two, dc_fk_transform_fog, transform);
	else
		FK_TWO(dc_fk_transform_plain_two, dc_fk_transform_plain, transform);
}

/* (the screen and 1/w by dc_native_transform_int16, whose ftrv and fsrra
the assembly's are: the same bits; the rest in C) */
void dc_fk_transform_reference(const dc_native_matrix *matrix, struct dc_fk_transform *transform)
{
	static struct dc_native_vertex vertices[128] __attribute__((aligned(32)));
	unsigned long index, or_codes = 0, and_codes = ~0UL;
	long densest = 0;

	dc_native_matrix_load(matrix);
	dc_native_transform_int16((const int16_t *)transform->records, transform->stride, transform->count, vertices, 0);
	for (index = 0; index < transform->count; index++)
	{
		const struct dc_native_vertex *vertex = &vertices[index];
		struct dc_fk_stage *stage = &transform->staging[index];
		unsigned long outcode = 0;
		long density = 0;

		stage->flags = DC_NATIVE_TA_VERTEX;
		stage->x = vertex->x;
		stage->y = vertex->y;
		stage->z = vertex->z;
		if (transform->near && vertex->clip[2] < 0.0f)
			outcode |= DC_FK_OUTCODE_NEAR;
		outcode |= (stage->x < transform->x0) << 3 | (stage->x > transform->x1) << 2 |
			(stage->y < transform->y0) << 1 | (stage->y > transform->y1);
		if (transform->fog_maximum > 0)
		{
			density = (long)(vertex->clip[3] * transform->fog_scale + transform->fog_offset);
			density = density < 0 ? 0 : density > transform->fog_maximum ? transform->fog_maximum : density;
		}
		stage->outcode = outcode;
		stage->key = (uint32_t)(index + transform->first_key) | (uint32_t)density << DC_FK_KEY_DENSITY_SHIFT;
		stage->record = transform->records + index * transform->stride;
		stage->spare = 0;
		or_codes |= outcode;
		and_codes &= outcode;
		densest |= density;
	}
	transform->or_codes = or_codes;
	transform->and_codes = transform->count ? and_codes : 0;
	transform->densest = densest;
}

#ifdef HALO_DC_STRUCTURE_DRIVER_BUILT
/* (phase N111's R, build.py --fk-range-two: a range transform without fog
takes the two-in-flight pair; --pvr-table-fog-ab's window "tr" switches it) */
#if defined(HALO_DC_FK_RANGE_TWO_AB)
#define FK_RANGE_TWO (DC_AB3(DC_AB3_FK_RANGE_TWO) != 0)
#elif defined(HALO_DC_FK_RANGE_TWO)
#define FK_RANGE_TWO 1
#else
#define FK_RANGE_TWO 0
#endif
/* (phase N26) the transform with the detail map's range bit */
void dc_fk_transform_range(struct dc_fk_transform *transform)
{
	int fog = transform->fog_maximum > 0;

#if defined(HALO_DC_N111_FOG_OFF) || defined(HALO_DC_PVR_TABLE_FOG)
	/* (phase N111) no fog, at the fog kernels' cost (density 0: the plain
	keys), where R is off: the two-in-flight fog pair is faster than the
	one-vertex plain loop */
#ifdef HALO_DC_PVR_TABLE_FOG_AB
	if (!fog && !FK_RANGE_TWO && DC_AB3(DC_AB3_PVR_TABLE_FOG))
#else
	if (!fog && !FK_RANGE_TWO)
#endif
	{
		transform->fog_scale = transform->fog_offset = 0.0f;
		fog = 1;
	}
#endif

	if (transform->near)
	{
		if (fog)
			FK_TWO(dc_fk_transform_range_near_fog_two, dc_fk_transform_range_near_fog, transform);
#if defined(HALO_DC_FK_RANGE_TWO) || defined(HALO_DC_FK_RANGE_TWO_AB)
		else if (FK_RANGE_TWO)
			FK_TWO(dc_fk_transform_range_near_two, dc_fk_transform_range_near, transform);
#endif
		else
			dc_fk_transform_range_near(transform);
	}
	else
	{
		if (fog)
			FK_TWO(dc_fk_transform_range_fog_two, dc_fk_transform_range_fog, transform);
#if defined(HALO_DC_FK_RANGE_TWO) || defined(HALO_DC_FK_RANGE_TWO_AB)
		else if (FK_RANGE_TWO)
			FK_TWO(dc_fk_transform_range_plain_two, dc_fk_transform_range_plain, transform);
#endif
		else
			dc_fk_transform_range_plain(transform);
	}
}

void dc_fk_transform_range_reference(const dc_native_matrix *matrix, struct dc_fk_transform *transform)
{
	unsigned long index, or_codes = 0, and_codes = ~0UL;

	dc_fk_transform_reference(matrix, transform);
	for (index = 0; index < transform->count; index++)
	{
		struct dc_fk_stage *stage = &transform->staging[index];

		stage->outcode |= stage->z > transform->detail_far ? DC_FK_OUTCODE_DETAIL : 0;
		or_codes |= stage->outcode;
		and_codes &= stage->outcode;
	}
	transform->or_codes = or_codes;
	transform->and_codes = transform->count ? and_codes : 0;
}

void dc_fk_detail_keys(struct dc_fk_detail *detail)
{
	detail->half = 0.5f;
	detail->f255 = 255.0f;
	(detail->fog_keeps ? dc_fk_detail_keys_fog : dc_fk_detail_keys_plain)(detail);
}

/* (floor_detail's keep, dc_xbox_native.c, in its order: the C the assembly
replaces) */
void dc_fk_detail_keys_reference(struct dc_fk_detail *detail)
{
	unsigned long index;

	for (index = 0; index < detail->count; index++)
	{
		struct dc_fk_stage *stage = &detail->staging[index];
		float z = stage->z, fade;
		unsigned long keep;

		if ((stage->outcode & DC_FK_OUTCODE_NEAR) || z >= detail->near)
			fade = 1.0f;
		else if (z <= detail->far)
			fade = 0.0f;
		else
			fade = (z - detail->far) / detail->span;
		keep = (unsigned long)(fade * 255.0f + 0.5f);
		if (detail->fog_keeps)
			keep = keep * (detail->fog_keeps[(stage->key >> DC_FK_KEY_DENSITY_SHIFT) & 0x1ff] & 0xff) / 255;
		stage->key = (stage->key & ~(0x1ffu << 17)) | (uint32_t)keep << 17;
	}
}

#if defined(HALO_DC_DETAIL_LAZY) || defined(HALO_DC_DETAIL_LAZY_AB)
void dc_fk_detail_keys_list(struct dc_fk_detail *detail)
{
	detail->half = 0.5f;
	detail->f255 = 255.0f;
	(detail->fog_keeps ? dc_fk_detail_keys_list_fog : dc_fk_detail_keys_list_plain)(detail);
}

/* (the listed records by the reference, one at a time) */
void dc_fk_detail_keys_list_reference(struct dc_fk_detail *detail)
{
	struct dc_fk_detail one = *detail;
	unsigned long index;

	one.count = 1;
	for (index = 0; index < detail->count; index++)
	{
		one.staging = &detail->staging[detail->list[index]];
		dc_fk_detail_keys_reference(&one);
	}
}

/* (driver_detail's cut in its order, the marks beside it) */
unsigned long dc_fk_detail_cut_reference(struct dc_fk_detail_cut *cut)
{
	const struct dc_fk_stage *staging = cut->staging;
	unsigned long index, runs = 0, listed = 0;

	for (index = 0; index < cut->run_count; index++)
	{
		const struct dc_fk_run *run = &cut->runs[index];
		unsigned long t, last = run->count - 2, start = 0, k;
		int open = 0;

		for (t = 0; t <= last; t++)
		{
			int near = t < last && ((staging[run->first[t] & 0x7f].outcode & DC_FK_OUTCODE_DETAIL) ||
				(staging[run->first[t + 1] & 0x7f].outcode & DC_FK_OUTCODE_DETAIL) ||
				(staging[run->first[t + 2] & 0x7f].outcode & DC_FK_OUTCODE_DETAIL));

			if (near && !open)
			{
				start = t;
				open = 1;
			}
			else if (!near && open)
			{
				cut->out[runs].first = run->first + start;
				cut->out[runs].count = (uint16_t)(t - start + 2);
				cut->out[runs].odd = (uint16_t)((run->odd + start) & 1);
				for (k = start; k < t + 2; k++)
				{
					unsigned long p = run->first[k] & 0x7f;

					if (!cut->marks[p])
					{
						cut->marks[p] = 1;
						cut->list[listed++] = (uint8_t)p;
					}
				}
				runs++;
				open = 0;
			}
		}
	}
	cut->listed = listed;
	return runs;
}
#endif
#endif

/* ---------- walk */

unsigned long dc_fk_walk(struct dc_fk_walk *walk, struct dc_fk_run *runs)
{
	const uint8_t *bytes = walk->bytes;
	const struct dc_fk_stage *staging = walk->staging;
	const unsigned long *visible = walk->visible;
	const uint16_t *surfaces = walk->surfaces;
	unsigned long index_count = walk->index_count, first_surface = walk->first_surface;
	unsigned long k = 0, run_count = 0, crossings = 0, triangle = 0;
	float cull_area = walk->cull_area;

	while (k < index_count)
	{
		unsigned long begin = k, length, t, first = 0;
		const struct dc_fk_stage *a, *b;
		float sign = walk->cull_sign;
		int open = 0;

		while (!(bytes[k] & 0x80) && k + 1 < index_count)
			k++;
		k++;
		length = k - begin;
		if (length < 3)
			continue;
		a = &staging[bytes[begin] & 0x7f];
		b = &staging[bytes[begin + 1] & 0x7f];
		for (t = 0; t + 2 < length; t++, triangle++, sign = -sign)
		{
			const struct dc_fk_stage *c = &staging[bytes[begin + t + 2] & 0x7f];
			unsigned long ors = a->outcode | b->outcode | c->outcode, ands = a->outcode & b->outcode & c->outcode;
			int shown = 1, drawn = 0;

			if (visible)
			{
				unsigned long surface = first_surface + surfaces[triangle];

				shown = (visible[surface >> 5] >> (surface & 31)) & 1;
			}
			if (!(ors & DC_FK_OUTCODE_NEAR))
			{
				float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);

				drawn = shown && !(ands & DC_FK_OUTCODE_EDGES) && !(area * sign > cull_area);
			}
			else if (shown && !(ands & DC_FK_OUTCODE_NEAR))
			{
				walk->crossings[crossings].first = bytes + begin + t;
				walk->crossings[crossings].odd = t & 1;
				crossings++;
			}
			if (drawn && !open)
			{
				first = t;
				open = 1;
			}
			else if (!drawn && open)
			{
				runs[run_count].first = bytes + begin + first;
				runs[run_count].count = (uint16_t)(t - first + 2);
				runs[run_count].odd = (uint16_t)(first & 1);
				run_count++;
				open = 0;
			}
			a = b;
			b = c;
		}
		if (open)
		{
			runs[run_count].first = bytes + begin + first;
			runs[run_count].count = (uint16_t)(length - first);
			runs[run_count].odd = (uint16_t)(first & 1);
			run_count++;
		}
	}
	walk->crossing_count = crossings;
	return run_count;
}

#if (defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)) && defined(HALO_DC_FLOOR_CHECK)
/* (phase N51: the front walk two ways, its runs compared) */
unsigned long dc_fk_walk_front_both(struct dc_fk_walk *walk, struct dc_fk_run *runs)
{
	static struct dc_fk_run check[256]; /* (a meshlet's 256 triangles at most) */
	static unsigned long calls, triangles, wrong;
	struct dc_fk_walk old = *walk;
	unsigned long count = dc_fk_walk_front(&old, check), got = dc_fk_walk_front_two(walk, runs), run;

	if (got != count && wrong++ < 16)
		printf("halo: floor kernels: two in flight: a walk's runs differ: %lu, not %lu\n", got, count);
	for (run = 0; run < count && run < got; run++)
	{
		if ((runs[run].first != check[run].first || runs[run].count != check[run].count ||
			runs[run].odd != check[run].odd) && wrong++ < 16)
			printf("halo: floor kernels: two in flight: a walk's run %lu differs\n", run);
	}
	triangles += walk->index_count;
	if (!(++calls & 16383))
		printf("halo: floor kernels: two in flight: checked %lu walks, %lu indices, %lu runs wrong\n", calls, triangles,
			wrong);
	return got;
}
#endif

#ifdef HALO_DC_NEAR_WALK_TWO_CHECK
/* (N51's Deferred: the near walk two ways, its runs and crossings compared) */
unsigned long dc_fk_walk_near_both(struct dc_fk_walk *walk, struct dc_fk_run *runs)
{
	static struct dc_fk_run check[256]; /* (a meshlet's 256 triangles at most) */
	static struct dc_fk_crossing crossings[256];
	static unsigned long calls, triangles, wrong;
	struct dc_fk_walk old = *walk;
	unsigned long count, got, run;

	old.crossings = crossings;
	count = dc_fk_walk_near(&old, check);
	got = dc_fk_walk_near_two(walk, runs);
	if ((got != count || walk->crossing_count != old.crossing_count) && wrong++ < 16)
		printf("near-walk-two: DIFFERENCE: %lu runs and %lu crossings, not %lu and %lu\n", got, walk->crossing_count,
			count, old.crossing_count);
	for (run = 0; run < count && run < got; run++)
	{
		if ((runs[run].first != check[run].first || runs[run].count != check[run].count ||
			runs[run].odd != check[run].odd) && wrong++ < 16)
			printf("near-walk-two: DIFFERENCE: run %lu\n", run);
	}
	for (run = 0; run < old.crossing_count && run < walk->crossing_count; run++)
	{
		if ((walk->crossings[run].first != crossings[run].first || walk->crossings[run].odd != crossings[run].odd) &&
			wrong++ < 16)
			printf("near-walk-two: DIFFERENCE: crossing %lu\n", run);
	}
	triangles += walk->index_count;
	if (!(++calls & 1023))
		printf("near-walk-two: checked %lu walks, %lu indices, %lu wrong\n", calls, triangles, wrong);
	return got;
}
#endif

/* ---------- emission */

uintptr_t dc_fk_emit(const struct dc_fk_emit *emit)
{
	int keyed = emit->argb_mask || emit->offset_mask;

#ifdef HALO_DC_PROBE_BANDS
	/* (phase G1C's probe: the TA vertices and the pass, charged to the band named) */
	if (dc_bench_band_kind >= 0)
	{
		dc_bench_band_add(DC_BAND_TA, dc_fk_ta_vertices(emit->runs, emit->run_count));
		dc_bench_band_add(DC_BAND_PASSES, 1);
	}
#endif

	/* (phase N33: GEOM version 2's, the structure's) */
	if (emit->records && (emit->stride == 16 || emit->stride == 20))
	{
#ifdef HALO_DC_FAR_VERTEX_LIGHT
		/* (phase P1K: the far base pass lit at its vertices) */
		if (emit->argbs == DC_FK_LIT)
			return emit->uv_offset == 6 ? (emit->stride == 20 ? dc_fk_emit_lit_20 : dc_fk_emit_lit)(emit) :
				dc_fk_emit_reference(emit);
#endif
#ifdef HALO_DC_FK_SCHEDULED_CHECK
		/* (FKS's check: the switch by frame, not a constant table) */
		if (emit->uv_offset == 6 || emit->uv_offset == 10)
			return emit->stride == 20 ?
				(emit->uv_offset == 10 ? (keyed ? FKS_EMIT(shared_lightmap_keyed_20) : FKS_EMIT(shared_lightmap_20)) :
					(keyed ? FKS_EMIT(shared_base_keyed_20) : FKS_EMIT(shared_base_20)))(emit) :
				(emit->uv_offset == 10 ? (keyed ? FKS_EMIT(shared_lightmap_keyed) : FKS_EMIT(shared_lightmap)) :
					(keyed ? FKS_EMIT(shared_base_keyed) : FKS_EMIT(shared_base)))(emit);
#else
		static uintptr_t (*const shared[2][2][2])(const struct dc_fk_emit *) =
		{
			{ { FKS_EMIT(shared_base), FKS_EMIT(shared_base_keyed) },
			  { FKS_EMIT(shared_lightmap), FKS_EMIT(shared_lightmap_keyed) } },
			{ { FKS_EMIT(shared_base_20), FKS_EMIT(shared_base_keyed_20) },
			  { FKS_EMIT(shared_lightmap_20), FKS_EMIT(shared_lightmap_keyed_20) } },
		};

		if (emit->uv_offset == 6 || emit->uv_offset == 10)
			return shared[emit->stride == 20][emit->uv_offset == 10][keyed](emit);
#endif
		return dc_fk_emit_reference(emit);
	}
	if (emit->records)
		return dc_fk_emit_reference(emit);
#ifdef HALO_DC_FAR_VERTEX_LIGHT
	/* (phase P1K: version 1's, Sidewinder's) */
	if (emit->argbs == DC_FK_LIT)
		return emit->uv_offset == 6 && emit->cu == 0.0f && emit->cv == 0.0f ? dc_fk_emit_lit_v1(emit) :
			dc_fk_emit_reference(emit);
#endif
	if (emit->cu != 0.0f || emit->cv != 0.0f)
	{
		if (emit->uv_offset == 6)
			return (keyed ? FKS_EMIT(affine_keyed) : FKS_EMIT(affine))(emit);
		return dc_fk_emit_reference(emit);
	}
	if (emit->uv_offset == 6)
		return (keyed ? FKS_EMIT(base_keyed) : FKS_EMIT(base))(emit);
	if (emit->uv_offset == 10)
		return (keyed ? FKS_EMIT(lightmap_keyed) : FKS_EMIT(lightmap))(emit);
	return dc_fk_emit_reference(emit);
}

static inline void reference_vertex(uint32_t *d, const struct dc_fk_emit *emit, const uint8_t *byte, uint32_t flags)
{
	const struct dc_fk_stage *stage = &emit->staging[*byte & 0x7f];
	/* (version 2: the (u, v) of the index's own vertex, not its position's) */
	const uint8_t *record = emit->records ?
		emit->records + (byte[emit->wedges] & 0x7f) * emit->stride : stage->record;
	const int16_t *q = (const int16_t *)(record + emit->uv_offset);
	float *f = (float *)d;
	uint32_t key = stage->key;
	long as = emit->argb_shift, os = emit->offset_shift;
	uint32_t ai = as >= 0 ? key << as : key >> -as, oi = os >= 0 ? key << os : key >> -os;

	d[0] = flags;
	f[1] = stage->x;
	f[2] = stage->y;
	f[3] = stage->z;
	f[4] = emit->su * (float)q[0] + emit->bu;
	f[5] = emit->sv * (float)q[1] + emit->bv;
	if (emit->cu != 0.0f || emit->cv != 0.0f)
	{
		f[4] += emit->cu * (float)q[1];
		f[5] += emit->cv * (float)q[0];
	}
#ifdef HALO_DC_FAR_VERTEX_LIGHT
	/* (phase P1K: the GEOM vertex's light, the fog's density at its 1/w) */
	if (emit->argbs == DC_FK_LIT)
	{
		union { float f; uint32_t u; } z = { stage->z };

		d[6] = dc_fk_lit_argb(*(const uint16_t *)(record + 14));
		d[7] = dc_fk_lit_offset((const uint8_t *)emit->offsets, z.u);
		__asm__ __volatile__("pref @%0" : : "r"(d) : "memory");
		return;
	}
#endif
	d[6] = *(const uint32_t *)((const uint8_t *)emit->argbs + (ai & emit->argb_mask));
	d[7] = *(const uint32_t *)((const uint8_t *)emit->offsets + (oi & emit->offset_mask));
	__asm__ __volatile__("pref @%0" : : "r"(d) : "memory");
}

uintptr_t dc_fk_emit_reference(const struct dc_fk_emit *emit)
{
	uintptr_t sq = emit->sq;
	unsigned long run, k;

	for (run = 0; run < emit->run_count; run++)
	{
		const struct dc_fk_run *r = &emit->runs[run];

		if (r->odd)
		{
			reference_vertex((uint32_t *)sq, emit, &r->first[0], DC_NATIVE_TA_VERTEX);
			sq += 32;
		}
		for (k = 0; k < r->count; k++, sq += 32)
			reference_vertex((uint32_t *)sq, emit, &r->first[k],
				k + 1 == r->count ? DC_NATIVE_TA_VERTEX_END_OF_STRIP : DC_NATIVE_TA_VERTEX);
	}
	return sq;
}

/* ---------- lighting (N14b) */

/* (the n.l and the colour matrix by dc_native_light_directional, whose
fipr and ftrv the assembly's are: the same bits; the packing in C) */
void dc_fk_light_reference(const struct dc_native_light_set *set, const struct dc_fk_light *light)
{
	static float normals[128][4] __attribute__((aligned(32)));
	static float lit[128][4] __attribute__((aligned(32)));
	unsigned long group, index;

	for (group = 0; group < light->group_count; group++)
	{
		const struct dc_fk_light_group *g = &light->groups[group];
		struct dc_native_light_set groups_set = *set;

		memcpy(groups_set.direction, g->direction, sizeof(groups_set.direction));
		for (index = 0; index < g->count; index++)
		{
			const int8_t *n = (const int8_t *)(light->records + (g->first + index) * light->stride + 10);

			normals[index][0] = (float)n[0];
			normals[index][1] = (float)n[1];
			normals[index][2] = (float)n[2];
			normals[index][3] = 0.0f;
		}
		dc_native_light_directional(&groups_set, &normals[0][0], sizeof(normals[0]), g->count, lit);
		for (index = 0; index < g->count; index++)
		{
			uint32_t argb = light->alpha;
			int channel;

			for (channel = 0; channel < 3; channel++)
			{
				long byte = (long)(lit[index][channel] * light->scale * light->f255 + light->half);

				byte = byte < 0 ? 0 : byte > (long)light->cap ? (long)light->cap : byte;
				argb |= (uint32_t)byte << (16 - 8 * channel);
			}
			light->colours[g->first + index] = argb;
		}
	}
}

/* ---------- the operand cache's RAM

The operand cache is 512 lines of 32 bytes, indexed by address bits 13 to
5. With CCR.ORA set, lines 128-255 and 384-511 (bit 12 set) are 8 KB of
RAM at DC_FK_OCR and the cache is the other half, indexed without bit 12.
So, on: those lines written back and invalidated first (each allocated over
a 16 KB buffer at the offsets that index it, then invalidated); off: the
other half's, as a line cached meanwhile with bit 12 set sits where the
whole cache would not look for it. Each with interrupts off, the switch
between */
static uint8_t *ocr_lines;
void *memalign(size_t alignment, size_t size);

/* (from the heap when first wanted: a 16 KB aligned static array did not
fit beside the fixed regions once the image grew, 2026-10-28) */
static int ocr_lines_ready(void)
{
	if (!ocr_lines)
		ocr_lines = memalign(16 * 1024, 16 * 1024);
	return ocr_lines != NULL;
}

static inline void lines_purge(uintptr_t start, uintptr_t end)
{
	for (; start < end; start += 32)
	{
		__asm__ __volatile__("movca.l r0, @%0\n\tocbi @%0" : : "r"(start) : "r0", "memory");
	}
}

int dc_fk_ocr_on(void)
{
	uintptr_t base;
	int state;

	if (!ocr_lines_ready())
		return 0;
	base = (uintptr_t)ocr_lines;
	state = irq_disable();

	lines_purge(base + 0x1000, base + 0x2000);
	lines_purge(base + 0x3000, base + 0x4000);
	dcache_toggle_ocram(true);
	irq_restore(state);
	return 1;
}

void dc_fk_ocr_off(void)
{
	uintptr_t base = (uintptr_t)ocr_lines;
	int state = irq_disable();

	dcache_toggle_ocram(false);
	lines_purge(base, base + 0x1000);
	lines_purge(base + 0x2000, base + 0x3000);
	irq_restore(state);
}

#endif
