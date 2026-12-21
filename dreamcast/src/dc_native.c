/*
DC_NATIVE.C

The native rasterizer paths' SH-4 kernels (dc_native.h), each with the C
reference it is checked against, and the self-test that compares them
(--native-selftest). Nothing here knows the game: an internal note
says how the game's draws will use them.

The native loops are inline assembly: GCC never allocates the back bank
(XMTRX) or the vector registers as groups, so ftrv and fipr are written by
hand, with the registers they use clobbered. FPSCR is as -m4-single leaves
it (PR = 0, SZ = 0); the matrix moves switch SZ for themselves and back.
*/

#include "dc_native.h"
#include "dc_bench.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---------- matrices */

void dc_native_matrix_from_rows(dc_native_matrix *out, const float (*rows)[4])
{
	int row, column;

	for (row = 0; row < 4; row++)
		for (column = 0; column < 4; column++)
			out->m[column][row] = rows[row][column];
}

#if defined(HALO_DC_NATIVE_MULTIPLY_UNROLLED) || defined(HALO_DC_RX_AB)
/* port: (small-wins RX-E, build.py --native-multiply-unrolled) the product by dc_native_multiply_sh4.S's kernel, the
C's bits (out may be b, never a: a's columns are read after out's first is written); --native-multiply-unrolled-check
makes both and compares */
#define NATIVE_MULTIPLY_BUILT 1
void dc_native_matrix_multiply_kernel(float *out, const float *a, const float *b);
#ifdef HALO_DC_NATIVE_MULTIPLY_UNROLLED_CHECK
static unsigned long native_multiply_calls, native_multiply_differ;
#endif
#endif

void dc_native_matrix_multiply(dc_native_matrix *out, const dc_native_matrix *a, const dc_native_matrix *b)
{
	dc_native_matrix result;
	int row, column, k;

#if defined(NATIVE_MULTIPLY_BUILT) && !defined(HALO_DC_NATIVE_MULTIPLY_UNROLLED_CHECK)
	if (DC_NATIVE_MULTIPLY_UNROLLED && out != a)
	{
		dc_native_matrix_multiply_kernel(&out->m[0][0], &a->m[0][0], &b->m[0][0]);
		return;
	}
#endif
	for (column = 0; column < 4; column++)
	{
		for (row = 0; row < 4; row++)
		{
			float sum = 0.0f;

			for (k = 0; k < 4; k++)
				sum += a->m[k][row] * b->m[column][k];
			result.m[column][row] = sum;
		}
	}
#ifdef HALO_DC_NATIVE_MULTIPLY_UNROLLED_CHECK
	{
		dc_native_matrix unrolled;

		dc_native_matrix_multiply_kernel(&unrolled.m[0][0], &a->m[0][0], &b->m[0][0]);
		native_multiply_calls++;
		if (memcmp(&unrolled, &result, sizeof(result)) && native_multiply_differ++ < 8)
			printf("native-multiply-unrolled-check: DIFFER at call %lu\n", native_multiply_calls);
		if (!(native_multiply_calls & 4095))
			printf("native-multiply-unrolled-check: %lu calls compared, %lu differ\n", native_multiply_calls,
				native_multiply_differ);
	}
#endif
	*out = result;
}

void dc_native_matrix_fold_viewport(dc_native_matrix *matrix, const float scale[2], const float offset[2])
{
	int column;

	for (column = 0; column < 4; column++)
	{
		float w = matrix->m[column][3];

		matrix->m[column][0] = matrix->m[column][0] * scale[0] + w * (offset[0] + 0.5f);
		matrix->m[column][1] = matrix->m[column][1] * scale[1] + w * (offset[1] + 0.5f);
	}
}

void dc_native_matrix_load(const dc_native_matrix *matrix)
{
	const float *source = &matrix->m[0][0];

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
		: "m" (*matrix));
}

void dc_native_matrix_store(dc_native_matrix *out)
{
	float *destination = &out->m[0][0] + 16;

	__asm__ __volatile__(
		"fschg\n\t"
		"fmov.d xd14, @-%0\n\t"
		"fmov.d xd12, @-%0\n\t"
		"fmov.d xd10, @-%0\n\t"
		"fmov.d xd8, @-%0\n\t"
		"fmov.d xd6, @-%0\n\t"
		"fmov.d xd4, @-%0\n\t"
		"fmov.d xd2, @-%0\n\t"
		"fmov.d xd0, @-%0\n\t"
		"fschg\n"
		: "+r" (destination), "=m" (*out));
}

/* XMTRX times one vector of four, in fv12 */
static inline void xmtrx_vector(const float *in, float *out)
{
	register float x __asm__("fr12") = in[0];
	register float y __asm__("fr13") = in[1];
	register float z __asm__("fr14") = in[2];
	register float w __asm__("fr15") = in[3];

	__asm__ __volatile__("ftrv xmtrx, fv12" : "+f" (x), "+f" (y), "+f" (z), "+f" (w));
	out[0] = x;
	out[1] = y;
	out[2] = z;
	out[3] = w;
}

void dc_native_matrix_apply(const dc_native_matrix *matrix)
{
	dc_native_matrix result;
	int column;

	for (column = 0; column < 4; column++)
		xmtrx_vector(matrix->m[column], result.m[column]);
	dc_native_matrix_load(&result);
}

static inline float fsrra(float x)
{
	__asm__("fsrra %0" : "+f" (x));
	return x;
}

/* ---------- transform */

#ifdef HALO_DC_SCRATCH_BUILT
/* (phase N20: a kernel's out line allocated by movca.l, r0's value stored
in its first word, which the kernel's own stores then write) */
#define SCRATCH_LINE "movca.l r0, @%[line]\n\tadd #32, %[line]\n\t"
#endif

/* the float kernel's loop: ALLOCATE before the first store */
#define TRANSFORM_LOOP(ALLOCATE) \
	"fldi0 fr7\n" \
	"1:\n\t" \
	"fmov.s @%[source]+, fr0\n\t" \
	"fmov.s @%[source]+, fr1\n\t" \
	"fmov.s @%[source], fr2\n\t" \
	"fldi1 fr3\n\t" \
	"add %[skip], %[source]\n\t" \
	"ftrv xmtrx, fv0\n\t" \
	"pref @%[source]\n\t" \
	"fmov fr3, fr4\n\t" \
	"fmul fr4, fr4\n\t" \
	"fcmp/gt fr2, fr7\n\t" \
	"movt %[t]\n\t" \
	"fsrra fr4\n\t" \
	"add %[t], %[behind]\n\t" \
	ALLOCATE \
	"fmov.s fr3, @-%[destination]\n\t" \
	"fmov.s fr2, @-%[destination]\n\t" \
	"fmov.s fr1, @-%[destination]\n\t" \
	"fmov.s fr0, @-%[destination]\n\t" \
	"fmul fr4, fr0\n\t" \
	"fmul fr4, fr1\n\t" \
	"fmov.s fr7, @-%[destination]\n\t" \
	"fmov.s fr4, @-%[destination]\n\t" \
	"fmov.s fr1, @-%[destination]\n\t" \
	"fmov.s fr0, @-%[destination]\n\t" \
	"dt %[remaining]\n\t" \
	"bf/s 1b\n\t" \
	"add #64, %[destination]\n"

unsigned long dc_native_transform(const float *positions, size_t stride, unsigned long count,
	struct dc_native_vertex *out)
{
	const float *source = positions;
	/* (the pointers move past each vertex's x and y, and back to its end) */
	char *destination = (char *)out + sizeof(*out);
	unsigned long skip = stride - 8;
	unsigned long remaining = count;
	unsigned long behind = 0;
	unsigned long t;

	if (!count)
		return 0;
	/* per vertex: (x, y, z, 1) through XMTRX; then 1/w as fsrra(w*w), the
	screen as x' and y' times it, and z < 0 counted. The out vertex is
	written back to front by pre-decrement, and the pointer then steps two
	vertices on, to the end of the next */
#ifdef HALO_DC_SCRATCH_BUILT
	/* (phase N20, --scratch-movca: each out vertex's line allocated by
	movca.l before its first store, not filled from memory: the stores
	write all of it) */
	if (DC_SCRATCH_MOVCA)
	{
		char *line = (char *)out;

		__asm__ __volatile__(
			TRANSFORM_LOOP(SCRATCH_LINE)
			: [source] "+&r" (source), [destination] "+&r" (destination), [remaining] "+&r" (remaining),
			  [behind] "+&r" (behind), [t] "=&r" (t), [line] "+&r" (line)
			: [skip] "r" (skip), "z" (0)
			: "fr0", "fr1", "fr2", "fr3", "fr4", "fr7", "t", "memory");
		return behind;
	}
#endif
	__asm__ __volatile__(
		TRANSFORM_LOOP("")
		: [source] "+&r" (source), [destination] "+&r" (destination), [remaining] "+&r" (remaining),
		  [behind] "+&r" (behind), [t] "=&r" (t)
		: [skip] "r" (skip)
		: "fr0", "fr1", "fr2", "fr3", "fr4", "fr7", "t", "memory");
	return behind;
}

unsigned long dc_native_transform_reference(const dc_native_matrix *matrix, const float *positions, size_t stride,
	unsigned long count, struct dc_native_vertex *out)
{
	const float (*m)[4] = matrix->m;
	unsigned long behind = 0;
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		const float *p = (const float *)((const char *)positions + index * stride);
		struct dc_native_vertex *vertex = &out[index];
		float clip[4];
		int row;

		for (row = 0; row < 4; row++)
			clip[row] = m[0][row] * p[0] + m[1][row] * p[1] + m[2][row] * p[2] + m[3][row];
		memcpy(vertex->clip, clip, sizeof(clip));
		vertex->z = 1.0f / clip[3];
		vertex->x = clip[0] * vertex->z;
		vertex->y = clip[1] * vertex->z;
		vertex->key = 0;
		if (clip[2] < 0.0f)
			behind++;
	}
	return behind;
}

/* the int16 kernel's loop: ALLOCATE before the first store */
#define TRANSFORM_INT16_LOOP(ALLOCATE) \
	"fldi0 fr7\n" \
	"1:\n\t" \
	"mov.w @%[source]+, %[q]\n\t" \
	"lds %[q], fpul\n\t" \
	"float fpul, fr0\n\t" \
	"mov.w @%[source]+, %[q]\n\t" \
	"lds %[q], fpul\n\t" \
	"float fpul, fr1\n\t" \
	"mov.w @%[source], %[q]\n\t" \
	"lds %[q], fpul\n\t" \
	"float fpul, fr2\n\t" \
	"fldi1 fr3\n\t" \
	"add %[skip], %[source]\n\t" \
	"ftrv xmtrx, fv0\n\t" \
	"pref @%[source]\n\t" \
	"fmov fr3, fr4\n\t" \
	"fmul fr4, fr4\n\t" \
	"fcmp/gt fr2, fr7\n\t" \
	"movt %[t]\n\t" \
	"fsrra fr4\n\t" \
	"add %[t], %[behind]\n\t" \
	ALLOCATE \
	"fmov.s fr3, @-%[destination]\n\t" \
	"fmov.s fr2, @-%[destination]\n\t" \
	"fmov.s fr1, @-%[destination]\n\t" \
	"fmov.s fr0, @-%[destination]\n\t" \
	"fmul fr4, fr0\n\t" \
	"fmul fr4, fr1\n\t" \
	"mov.l %[index], @-%[destination]\n\t" \
	"fmov.s fr4, @-%[destination]\n\t" \
	"fmov.s fr1, @-%[destination]\n\t" \
	"fmov.s fr0, @-%[destination]\n\t" \
	"add #1, %[index]\n\t" \
	"dt %[remaining]\n\t" \
	"bf/s 1b\n\t" \
	"add #64, %[destination]\n"

#if defined(HALO_DC_SCRATCH_BUILT) && (defined(HALO_DC_INT16_TWO) || defined(HALO_DC_N76_AB))
/* N76 item 4 (build.py --int16-two; the A/B disc's window --n76-ab): the
int16 kernel's loop with two vertices in flight (dc_fk_int16_two, the same
bits), the odd last vertex too */
#ifdef HALO_DC_N76_AB
#define INT16_TWO (DC_AB3(DC_AB3_INT16_TWO) != 0)
#else
#define INT16_TWO 1
#endif
/* (the pair loop in dc_floor_kernel_sh4.S, beside the groups' code it
alternates with) */
unsigned long dc_fk_int16_two(const int16_t *positions, unsigned long skip, unsigned long count,
	struct dc_native_vertex *out, uint32_t first_key);
#endif

#ifdef HALO_DC_INT16_TWO_CHECK
/* (--int16-two-check: each batch also by the loop above, into this, and
compared) */
static struct dc_native_vertex int16_two_check[256] __attribute__((aligned(32)));
static unsigned long int16_two_checked, int16_two_wrong;
#endif

unsigned long dc_native_transform_int16(const int16_t *positions, size_t stride, unsigned long count,
	struct dc_native_vertex *out, uint32_t first_key)
{
	const int16_t *source = positions;
	char *destination = (char *)out + sizeof(*out);
	unsigned long skip = stride - 4;
	unsigned long remaining = count;
	unsigned long behind = 0;
	unsigned long index = first_key;
	unsigned long t, q;

	if (!count)
		return 0;
	/* as dc_native_transform, the position loaded as three int16s (mov.w,
	then float through FPUL: the dequantisation is in XMTRX) and the key
	written as the vertex's index */
#ifdef HALO_DC_SCRATCH_BUILT
	/* (phase N20, --scratch-movca: as dc_native_transform's) */
	if (DC_SCRATCH_MOVCA)
	{
		char *line = (char *)out;

#if defined(HALO_DC_INT16_TWO) || defined(HALO_DC_N76_AB)
		if (INT16_TWO)
		{
			behind = dc_fk_int16_two(positions, skip, count, out, first_key);
#ifdef HALO_DC_INT16_TWO_CHECK
			if (count <= 256)
			{
				unsigned long check_behind = 0, k;

				source = positions;
				destination = (char *)int16_two_check + sizeof(*out);
				line = (char *)int16_two_check;
				remaining = count;
				index = first_key;
				__asm__ __volatile__(
					TRANSFORM_INT16_LOOP(SCRATCH_LINE)
					: [source] "+&r" (source), [destination] "+&r" (destination), [remaining] "+&r" (remaining),
					  [behind] "+&r" (check_behind), [t] "=&r" (t), [q] "=&r" (q), [index] "+&r" (index),
					  [line] "+&r" (line)
					: [skip] "r" (skip), "z" (0)
					: "fr0", "fr1", "fr2", "fr3", "fr4", "fr7", "fpul", "t", "memory");
				int16_two_checked += count;
				if (check_behind != behind || memcmp(int16_two_check, out, count * sizeof(*out)))
				{
					for (k = 0; k < count && !memcmp(&int16_two_check[k], &out[k], sizeof(*out)); )
						k++;
					if (int16_two_wrong++ < 8)
						printf("int16-two: DIFFERENCE: %lu vertices, at %lu, behind %lu against %lu\n", count, k,
							behind, check_behind);
				}
				if ((int16_two_checked >> 16) != ((int16_two_checked - count) >> 16))
					printf("int16-two: %lu vertices checked, %lu batches wrong\n", int16_two_checked,
						int16_two_wrong);
			}
#endif
			return behind;
		}
#endif
		__asm__ __volatile__(
			TRANSFORM_INT16_LOOP(SCRATCH_LINE)
			: [source] "+&r" (source), [destination] "+&r" (destination), [remaining] "+&r" (remaining),
			  [behind] "+&r" (behind), [t] "=&r" (t), [q] "=&r" (q), [index] "+&r" (index), [line] "+&r" (line)
			: [skip] "r" (skip), "z" (0)
			: "fr0", "fr1", "fr2", "fr3", "fr4", "fr7", "fpul", "t", "memory");
		return behind;
	}
#endif
	__asm__ __volatile__(
		TRANSFORM_INT16_LOOP("")
		: [source] "+&r" (source), [destination] "+&r" (destination), [remaining] "+&r" (remaining),
		  [behind] "+&r" (behind), [t] "=&r" (t), [q] "=&r" (q), [index] "+&r" (index)
		: [skip] "r" (skip)
		: "fr0", "fr1", "fr2", "fr3", "fr4", "fr7", "fpul", "t", "memory");
	return behind;
}

unsigned long dc_native_transform_int16_reference(const dc_native_matrix *matrix, const int16_t *positions,
	size_t stride, unsigned long count, struct dc_native_vertex *out, uint32_t first_key)
{
	const float (*m)[4] = matrix->m;
	unsigned long behind = 0;
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		const int16_t *p = (const int16_t *)((const char *)positions + index * stride);
		struct dc_native_vertex *vertex = &out[index];
		float x = (float)p[0], y = (float)p[1], z = (float)p[2];
		int row;

		for (row = 0; row < 4; row++)
			vertex->clip[row] = m[0][row] * x + m[1][row] * y + m[2][row] * z + m[3][row];
		vertex->z = 1.0f / vertex->clip[3];
		vertex->x = vertex->clip[0] * vertex->z;
		vertex->y = vertex->clip[1] * vertex->z;
		vertex->key = first_key + (uint32_t)index;
		if (vertex->clip[2] < 0.0f)
			behind++;
	}
	return behind;
}

#if defined(HALO_DC_NEAR_CORNERS) || defined(HALO_DC_NEAR_CORNERS_AB)
/* port: (phase NC1, build.py --near-corners) dc_native_transform_int16 for
the listed positions alone: out[list[i]] from the record at positions +
list[i] stride, its key list[i] (the whole batch's, from first key 0). Each
vertex by the one-vertex loop's loads, float, ftrv, fsrra and multiplies in
its order, so the same bits as the batch's; its line allocated by movca.l
(r0 0), every word of it then written. The list's entries are positions of
a meshlet (under 128) */
void dc_native_transform_int16_list(const int16_t *positions, size_t stride, const uint8_t *list, unsigned long count,
	struct dc_native_vertex *out)
{
	const char *base = (const char *)positions;
	unsigned long index, t, q;
	char *source, *destination;

	if (!count)
		return;
	__asm__ __volatile__(
		"1:\n\t"
		"mov.b @%[list]+, %[index]\n\t"
		"mulu.w %[index], %[stride]\n\t"
		"mov %[index], %[destination]\n\t"
		"shll2 %[destination]\n\t"
		"shll2 %[destination]\n\t"
		"shll %[destination]\n\t"
		"add %[out], %[destination]\n\t"
		"sts macl, %[source]\n\t"
		"add %[base], %[source]\n\t"
		"mov.w @%[source]+, %[q]\n\t"
		"lds %[q], fpul\n\t"
		"float fpul, fr0\n\t"
		"mov.w @%[source]+, %[q]\n\t"
		"lds %[q], fpul\n\t"
		"float fpul, fr1\n\t"
		"mov.w @%[source], %[q]\n\t"
		"lds %[q], fpul\n\t"
		"float fpul, fr2\n\t"
		"fldi1 fr3\n\t"
		"ftrv xmtrx, fv0\n\t"
		"movca.l r0, @%[destination]\n\t"
		"add #32, %[destination]\n\t"
		"fmov fr3, fr4\n\t"
		"fmul fr4, fr4\n\t"
		"fsrra fr4\n\t"
		"fmov.s fr3, @-%[destination]\n\t"
		"fmov.s fr2, @-%[destination]\n\t"
		"fmov.s fr1, @-%[destination]\n\t"
		"fmov.s fr0, @-%[destination]\n\t"
		"fmul fr4, fr0\n\t"
		"fmul fr4, fr1\n\t"
		"mov.l %[index], @-%[destination]\n\t"
		"fmov.s fr4, @-%[destination]\n\t"
		"fmov.s fr1, @-%[destination]\n\t"
		"fmov.s fr0, @-%[destination]\n\t"
		"dt %[remaining]\n\t"
		"bf 1b\n"
		: [list] "+&r" (list), [remaining] "+&r" (count), [index] "=&r" (index), [source] "=&r" (source),
		  [destination] "=&r" (destination), [q] "=&r" (q), [t] "=&r" (t)
		: [stride] "r" (stride), [out] "r" (out), [base] "r" (base), "z" (0)
		: "fr0", "fr1", "fr2", "fr3", "fr4", "fpul", "macl", "t", "memory");
	(void)t;
}
#endif

/* ---------- the native frame's prototype kernel (dc_native.h) */

void dc_native_kernel_outcodes(const struct dc_native_vertex *vertices, unsigned long count, const float low[2],
	const float high[2], uint8_t *outcodes)
{
	float x0 = low[0], x1 = high[0], y0 = low[1], y1 = high[1];
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		float x = vertices[index].x, y = vertices[index].y;

		outcodes[index] = (uint8_t)((x < x0) | (x > x1) << 1 | (y < y0) << 2 | (y > y1) << 3);
	}
}

/* the walk, for whether surfaces are tested and second runs kept (each
its own loop): a triangle's first two corners are the last one's second
and third, so each step reads one vertex */
static inline __attribute__((always_inline)) unsigned long kernel_walk(const struct dc_native_vertex *vertices,
	const uint8_t *outcodes, struct dc_native_kernel_walk *walk, uint8_t *indices, uint16_t *runs,
	const int surfaces_tested, const int second)
{
	const uint8_t *bytes = walk->bytes;
	const unsigned long *visible = walk->visible;
	const uint16_t *surfaces = walk->surfaces;
	uint16_t *second_runs = walk->second_runs;
	unsigned long index_count = walk->index_count, first_surface = walk->first_surface;
	unsigned long count = 0, k = 0, run_count = 0, second_count = 0, triangle = 0;
	float cull_area = walk->cull_area;

	while (k < index_count)
	{
		unsigned long begin, end, t, first = 0, second_first = 0;
		int open = 0, second_open = 0;
		unsigned int oa, ob;
		float sign = walk->cull_sign, ax, ay, bx, by;

		if (count & 1)
			indices[count++] = 0;
		begin = count;
		do
			indices[count++] = bytes[k] & 0x7f;
		while (!(bytes[k++] & 0x80) && k < index_count);
		end = count;
		if (end - begin < 3)
			continue;
		ax = vertices[indices[begin]].x;
		ay = vertices[indices[begin]].y;
		oa = outcodes[indices[begin]];
		bx = vertices[indices[begin + 1]].x;
		by = vertices[indices[begin + 1]].y;
		ob = outcodes[indices[begin + 1]];
		for (t = begin; t + 2 < end; t++, triangle++, sign = -sign)
		{
			unsigned long c = indices[t + 2];
			float cx = vertices[c].x, cy = vertices[c].y;
			unsigned int oc = outcodes[c], shared = oa & ob & oc;
			float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
			int drawn = !(shared & 15) && !(area * sign > cull_area);

			if (surfaces_tested)
			{
				unsigned long surface = first_surface + surfaces[triangle];

				drawn = drawn && (visible[surface >> 5] & (1UL << (surface & 31)));
			}
			if (drawn && !open)
			{
				first = t;
				open = 1;
			}
			else if (!drawn && open)
			{
				runs[2 * run_count] = (uint16_t)first;
				runs[2 * run_count + 1] = (uint16_t)(t - first + 2);
				run_count++;
				open = 0;
			}
			if (second)
			{
				int near = drawn && !(shared & DC_NATIVE_OUTCODE_FAR);

				if (near && !second_open)
				{
					second_first = t;
					second_open = 1;
				}
				else if (!near && second_open)
				{
					second_runs[2 * second_count] = (uint16_t)second_first;
					second_runs[2 * second_count + 1] = (uint16_t)(t - second_first + 2);
					second_count++;
					second_open = 0;
				}
			}
			ax = bx;
			ay = by;
			oa = ob;
			bx = cx;
			by = cy;
			ob = oc;
		}
		if (open)
		{
			runs[2 * run_count] = (uint16_t)first;
			runs[2 * run_count + 1] = (uint16_t)(end - first);
			run_count++;
		}
		if (second && second_open)
		{
			second_runs[2 * second_count] = (uint16_t)second_first;
			second_runs[2 * second_count + 1] = (uint16_t)(end - second_first);
			second_count++;
		}
	}
	walk->second_count = second_count;
	return run_count;
}

unsigned long dc_native_kernel_runs(const struct dc_native_vertex *vertices, const uint8_t *outcodes,
	struct dc_native_kernel_walk *walk, uint8_t *indices, uint16_t *runs)
{
	if (walk->visible && walk->second_runs)
		return kernel_walk(vertices, outcodes, walk, indices, runs, 1, 1);
	if (walk->visible)
		return kernel_walk(vertices, outcodes, walk, indices, runs, 1, 0);
	if (walk->second_runs)
		return kernel_walk(vertices, outcodes, walk, indices, runs, 0, 1);
	return kernel_walk(vertices, outcodes, walk, indices, runs, 0, 0);
}

/* a pass's colours as the emission reads them: a constant as a table of
one (its index masked to 0) */
struct kernel_colours
{
	const uint32_t *argbs, *offsets;
	unsigned long argb_shift, offset_shift;
	uint32_t argb_mask, offset_mask;
};

/* one TA vertex at d (a store queue), sent */
static inline __attribute__((always_inline)) void kernel_vertex(uint32_t *d, uint32_t flags,
	const struct dc_native_vertex *vertex, const int16_t *q, float su, float sv, float bu, float bv,
	const struct kernel_colours *colours)
{
	const uint32_t *w = (const uint32_t *)vertex;
	float *f = (float *)d;
	uint32_t key = w[3];

	d[0] = flags;
	d[1] = w[0];
	d[2] = w[1];
	d[3] = w[2];
	f[4] = su * (float)q[0] + bu;
	f[5] = sv * (float)q[1] + bv;
	d[6] = colours->argbs[(key >> colours->argb_shift) & colours->argb_mask];
	d[7] = colours->offsets[(key >> colours->offset_shift) & colours->offset_mask];
	__asm__ __volatile__("pref @%0" : : "r"(d) : "memory");
}

uintptr_t dc_native_kernel_emit_runs(uintptr_t sq, const struct dc_native_vertex *vertices, const uint8_t *records,
	unsigned long stride, const uint8_t *indices, const uint16_t *runs, unsigned long run_count,
	const struct dc_native_kernel_pass *pass)
{
	const uint8_t *uv = records + pass->uv_offset;
	float su = pass->scale[0], sv = pass->scale[1], bu = pass->bias[0], bv = pass->bias[1];
	struct kernel_colours colours;
	unsigned long run, k;

	colours.argbs = pass->argbs ? pass->argbs : &pass->argb;
	colours.argb_shift = pass->argb_shift;
	colours.argb_mask = pass->argbs ? pass->argb_mask : 0;
	colours.offsets = pass->offsets ? pass->offsets : &pass->offset;
	colours.offset_shift = pass->offset_shift;
	colours.offset_mask = pass->offsets ? pass->offset_mask : 0;
	for (run = 0; run < run_count; run++)
	{
		const uint8_t *strip = indices + runs[2 * run];
		unsigned long count = runs[2 * run + 1];

		if (runs[2 * run] & 1)
		{
			kernel_vertex((uint32_t *)sq, 0xe0000000UL, &vertices[strip[0]],
				(const int16_t *)(uv + strip[0] * stride), su, sv, bu, bv, &colours);
			sq += 32;
		}
		for (k = 0; k + 1 < count; k++, sq += 32)
			kernel_vertex((uint32_t *)sq, 0xe0000000UL, &vertices[strip[k]],
				(const int16_t *)(uv + strip[k] * stride), su, sv, bu, bv, &colours);
		kernel_vertex((uint32_t *)sq, 0xf0000000UL, &vertices[strip[count - 1]],
			(const int16_t *)(uv + strip[count - 1] * stride), su, sv, bu, bv, &colours);
		sq += 32;
	}
	return sq;
}

uintptr_t dc_native_kernel_emit(uintptr_t sq, const struct dc_native_vertex *vertices, const uint8_t *records,
	unsigned long stride, const uint8_t *indices, const uint16_t *runs, unsigned long run_count,
	const struct dc_native_kernel_pass *pass)
{
	uint32_t *d = (uint32_t *)sq;
	int word;

	for (word = 0; word < 8; word++)
		d[word] = pass->header[word];
	__asm__ __volatile__("pref @%0" : : "r"(d) : "memory");
	return dc_native_kernel_emit_runs(sq + 32, vertices, records, stride, indices, runs, run_count, pass);
}

/* ---------- near-plane classification */

static int near_classify(float distance, float radius_scaled)
{
	if (distance >= radius_scaled)
		return DC_NATIVE_NEAR_FRONT;
	if (distance < -radius_scaled)
		return DC_NATIVE_NEAR_BEHIND;
	return DC_NATIVE_NEAR_CROSSING;
}

int dc_native_near_classify_sphere(const dc_native_matrix *matrix, const float center[3], float radius)
{
	/* the clip z row (a, b, c, d): the distance is (a, b, c, d).(center, 1)
	over |(a, b, c)|, both by fipr, and the length's inverse by fsrra */
	register float a __asm__("fr0") = matrix->m[0][2];
	register float b __asm__("fr1") = matrix->m[1][2];
	register float c __asm__("fr2") = matrix->m[2][2];
	register float d __asm__("fr3") = matrix->m[3][2];
	register float x __asm__("fr4") = center[0];
	register float y __asm__("fr5") = center[1];
	register float z __asm__("fr6") = center[2];
	register float one __asm__("fr7") = 1.0f;
	float distance;

	__asm__("fipr fv0, fv4" : "+f" (one) : "f" (a), "f" (b), "f" (c), "f" (d), "f" (x), "f" (y), "f" (z));
	distance = one;
	d = 0.0f;
	__asm__("fipr fv0, fv0" : "+f" (d) : "f" (a), "f" (b), "f" (c));
	return near_classify(distance * fsrra(d), radius);
}

int dc_native_near_classify_sphere_reference(const dc_native_matrix *matrix, const float center[3], float radius)
{
	const float (*m)[4] = matrix->m;
	float distance = m[0][2] * center[0] + m[1][2] * center[1] + m[2][2] * center[2] + m[3][2];
	float length = sqrtf(m[0][2] * m[0][2] + m[1][2] * m[1][2] + m[2][2] * m[2][2]);

	return near_classify(distance, radius * length);
}

/* ---------- lighting */

void dc_native_lights_prepare(struct dc_native_light_set *set, const struct dc_native_lights *lights)
{
	int light, channel;

	memset(set, 0, sizeof(*set));
	for (light = 0; light < 3; light++)
	{
		for (channel = 0; channel < 3; channel++)
		{
			set->direction[light][channel] = lights->direction[light][channel];
			/* (the kernel's clamp, d + |d|, is twice max(0, d)) */
			set->color.m[light][channel] = lights->color[light][channel] * 0.5f;
		}
	}
	for (channel = 0; channel < 3; channel++)
		set->color.m[3][channel] = lights->ambient[channel];
	set->color.m[3][3] = lights->alpha;
}

void dc_native_light_directional(const struct dc_native_light_set *set, const float *normals, size_t stride,
	unsigned long count, float (*out)[4])
{
	const float *source = normals;
	const float *directions = &set->direction[0][0];
	char *destination = (char *)out + sizeof(out[0]);
	unsigned long skip = stride - 8;
	unsigned long remaining = count;

	if (!count)
		return;
	dc_native_matrix_load(&set->color);
	/* the light directions stay in fv4, fv8 and fv12. Per normal (fv0, w =
	0): fipr against each gives n.l in fr7, fr11 and fr15 (each fipr writes
	the w of its second vector, which the next normal's w = 0 multiplies);
	each is clamped as d + |d| into fv0, w = 1, and one ftrv by the color
	matrix sums the lights and the ambient */
	__asm__ __volatile__(
		"fmov.s @%[directions]+, fr4\n\t"
		"fmov.s @%[directions]+, fr5\n\t"
		"fmov.s @%[directions]+, fr6\n\t"
		"fmov.s @%[directions]+, fr7\n\t"
		"fmov.s @%[directions]+, fr8\n\t"
		"fmov.s @%[directions]+, fr9\n\t"
		"fmov.s @%[directions]+, fr10\n\t"
		"fmov.s @%[directions]+, fr11\n\t"
		"fmov.s @%[directions]+, fr12\n\t"
		"fmov.s @%[directions]+, fr13\n\t"
		"fmov.s @%[directions]+, fr14\n\t"
		"fmov.s @%[directions]+, fr15\n"
		"1:\n\t"
		"fmov.s @%[source]+, fr0\n\t"
		"fmov.s @%[source]+, fr1\n\t"
		"fmov.s @%[source], fr2\n\t"
		"fldi0 fr3\n\t"
		"add %[skip], %[source]\n\t"
		"fipr fv0, fv4\n\t"
		"fipr fv0, fv8\n\t"
		"fipr fv0, fv12\n\t"
		"pref @%[source]\n\t"
		"fmov fr7, fr0\n\t"
		"fabs fr0\n\t"
		"fmov fr11, fr1\n\t"
		"fabs fr1\n\t"
		"fmov fr15, fr2\n\t"
		"fabs fr2\n\t"
		"fadd fr7, fr0\n\t"
		"fadd fr11, fr1\n\t"
		"fadd fr15, fr2\n\t"
		"fldi1 fr3\n\t"
		"ftrv xmtrx, fv0\n\t"
		"dt %[remaining]\n\t"
		"fmov.s fr3, @-%[destination]\n\t"
		"fmov.s fr2, @-%[destination]\n\t"
		"fmov.s fr1, @-%[destination]\n\t"
		"fmov.s fr0, @-%[destination]\n\t"
		"bf/s 1b\n\t"
		"add #32, %[destination]\n"
		: [source] "+&r" (source), [destination] "+&r" (destination), [remaining] "+&r" (remaining),
		  [directions] "+&r" (directions)
		: [skip] "r" (skip), "m" (*set)
		: "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11",
		  "fr12", "fr13", "fr14", "fr15", "t", "memory");
}

void dc_native_light_directional_reference(const struct dc_native_lights *lights, const float *normals,
	size_t stride, unsigned long count, float (*out)[4])
{
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		const float *n = (const float *)((const char *)normals + index * stride);
		float color[3];
		int light, channel;

		for (channel = 0; channel < 3; channel++)
			color[channel] = lights->ambient[channel];
		for (light = 0; light < 3; light++)
		{
			const float *l = lights->direction[light];
			float intensity = n[0] * l[0] + n[1] * l[1] + n[2] * l[2];

			if (intensity > 0.0f)
			{
				for (channel = 0; channel < 3; channel++)
					color[channel] += intensity * lights->color[light][channel];
			}
		}
		out[index][0] = color[0];
		out[index][1] = color[1];
		out[index][2] = color[2];
		out[index][3] = lights->alpha;
	}
}

static inline uint32_t channel_byte(float value)
{
	long byte = (long)(value * 255.0f + 0.5f);

	return byte < 0 ? 0 : byte > 255 ? 255 : (uint32_t)byte;
}

#ifdef HALO_DC_AB
/* (the A/B disc's candidate, dc_bench.h: channel_byte's clamps as a shift
and a mask each, no branch) */
static inline uint32_t channel_byte_branchless(float value)
{
	long byte = (long)(value * 255.0f + 0.5f);

	byte &= ~(byte >> 31);
	byte |= (255 - byte) >> 31;
	return (uint32_t)byte & 255;
}
#endif

void dc_native_colors_pack(const float (*colors)[4], unsigned long count, uint32_t *out)
{
	unsigned long index;

#ifdef HALO_DC_AB
	if (DC_AB(DC_AB_PACK))
	{
		for (index = 0; index < count; index++)
		{
			const float *color = colors[index];

			out[index] = channel_byte_branchless(color[3]) << 24 | channel_byte_branchless(color[0]) << 16 |
				channel_byte_branchless(color[1]) << 8 | channel_byte_branchless(color[2]);
		}
		return;
	}
#endif
	for (index = 0; index < count; index++)
	{
		const float *color = colors[index];

		out[index] = channel_byte(color[3]) << 24 | channel_byte(color[0]) << 16 | channel_byte(color[1]) << 8 |
			channel_byte(color[2]);
	}
}

/* ---------- emission */

/* a vertex's coordinates: by its index, or (keyed) from its int16 pair
through the affine */
static inline void attribute_uv(const struct dc_native_strip_attributes *attributes, unsigned long index, float out[2])
{
	if (attributes->uv16)
	{
		const int16_t *q = (const int16_t *)((const char *)attributes->uv16 + index * attributes->uv16_stride);
		float qu = (float)q[0], qv = (float)q[1];

		out[0] = attributes->uv16_transform[0][0] * qu + attributes->uv16_transform[0][1] * qv +
			attributes->uv16_transform[0][2];
		out[1] = attributes->uv16_transform[1][0] * qu + attributes->uv16_transform[1][1] * qv +
			attributes->uv16_transform[1][2];
	}
	else if (attributes->uv)
	{
		const float *uv = (const float *)((const char *)attributes->uv + index * attributes->uv_stride);

		out[0] = uv[0];
		out[1] = uv[1];
	}
	else
	{
		out[0] = out[1] = 0.0f;
	}
}

/* (keyed: looked up by the vertex's key, not its index) */
static inline uint32_t attribute_argb(const struct dc_native_strip_attributes *attributes,
	const struct dc_native_vertex *vertices, unsigned long index)
{
	if (!attributes->argb)
		return attributes->argb_constant;
	return attributes->uv16 ? attributes->argb[(vertices[index].key >> attributes->argb_shift) & attributes->argb_key_mask]
		: attributes->argb[index];
}

static inline uint32_t attribute_offset(const struct dc_native_strip_attributes *attributes,
	const struct dc_native_vertex *vertices, unsigned long index)
{
	if (!attributes->offset_argbs)
		return attributes->offset_argb;
	return attributes->uv16 ?
		attributes->offset_argbs[(vertices[index].key >> attributes->offset_shift) & attributes->offset_key_mask] :
		attributes->offset_argbs[index];
}

unsigned long dc_native_strip_emit_reference(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_native_ta_vertex *out)
{
	unsigned long k;

	for (k = 0; k < index_count; k++)
	{
		unsigned long index = indices ? indices[k] : k;
		const struct dc_native_vertex *vertex = &vertices[index];
		float uv[2];
		struct dc_native_ta_vertex *ta = &out[k];

		attribute_uv(attributes, index, uv);
		ta->flags = k + 1 == index_count ? DC_NATIVE_TA_VERTEX_END_OF_STRIP : DC_NATIVE_TA_VERTEX;
		ta->x = vertex->x;
		ta->y = vertex->y;
		ta->z = vertex->z;
		ta->u = uv[0];
		ta->v = uv[1];
		ta->argb = attribute_argb(attributes, vertices, index);
		ta->offset_argb = attribute_offset(attributes, vertices, index);
	}
	return index_count;
}

typedef uint32_t __attribute__((may_alias)) word_t;

/* dc_native_strip_emit for a keyed strip (a GEOM block's): the
coordinates through the affine from the vertex's int16 pair, the colors by
its key. A constant color is a table of one, its mask 0 */
static unsigned long strip_emit_keyed(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_native_ta_vertex *out)
{
	const char *uv_base = (const char *)attributes->uv16;
	unsigned long uv_stride = attributes->uv16_stride;
	float a0 = attributes->uv16_transform[0][0], a1 = attributes->uv16_transform[0][1];
	float a2 = attributes->uv16_transform[0][2];
	float b0 = attributes->uv16_transform[1][0], b1 = attributes->uv16_transform[1][1];
	float b2 = attributes->uv16_transform[1][2];
	const uint32_t *argb = attributes->argb ? attributes->argb : &attributes->argb_constant;
	uint32_t argb_mask = attributes->argb ? attributes->argb_key_mask : 0;
	unsigned long argb_shift = attributes->argb_shift;
	const uint32_t *offset_argb = attributes->offset_argbs ? attributes->offset_argbs : &attributes->offset_argb;
	uint32_t offset_mask = attributes->offset_argbs ? attributes->offset_key_mask : 0;
	unsigned long offset_shift = attributes->offset_shift;
	unsigned long k;

	if (((uintptr_t)out & 31) || !index_count)
		return dc_native_strip_emit_reference(vertices, indices, index_count, attributes, out);
	for (k = 0; k < index_count; k++)
	{
		unsigned long index = indices ? indices[k] : k;
		unsigned long next = k + 1 < index_count ? (indices ? indices[k + 1] : k + 1) : index;
		const struct dc_native_vertex *vertex = &vertices[index];
		const int16_t *q = (const int16_t *)(uv_base + index * uv_stride);
		struct dc_native_ta_vertex *line = &out[k];
		float qu = (float)q[0], qv = (float)q[1];
		uint32_t key = vertex->key;
		/* (everything read before the line is claimed: the claim holds R0,
		which the indexed reads want) */
		word_t x = ((const word_t *)vertex)[0], y = ((const word_t *)vertex)[1], z = ((const word_t *)vertex)[2];
		float u = a0 * qu + a1 * qv + a2, v = b0 * qu + b1 * qv + b2;
		uint32_t color = argb[(key >> argb_shift) & argb_mask];
		uint32_t offset = offset_argb[(key >> offset_shift) & offset_mask];

		__builtin_prefetch(&vertices[next]);
		{
			register uint32_t flags __asm__("r0") =
				k + 1 == index_count ? DC_NATIVE_TA_VERTEX_END_OF_STRIP : DC_NATIVE_TA_VERTEX;

			__asm__ __volatile__("movca.l r0, @%1" : "=m" (*line) : "r" (line), "z" (flags) : "memory");
		}
		((word_t *)line)[1] = x;
		((word_t *)line)[2] = y;
		((word_t *)line)[3] = z;
		line->u = u;
		line->v = v;
		line->argb = color;
		line->offset_argb = offset;
	}
	return index_count;
}

unsigned long dc_native_strip_emit(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_native_ta_vertex *out)
{
	const char *uv_base = (const char *)attributes->uv;
	/* (a constant color is read as an array of one: its index masked to 0) */
	const uint32_t *argb = attributes->argb ? attributes->argb : &attributes->argb_constant;
	unsigned long argb_mask = attributes->argb ? ~0UL : 0;
	const uint32_t *offset_argb = attributes->offset_argbs ? attributes->offset_argbs : &attributes->offset_argb;
	unsigned long offset_mask = attributes->offset_argbs ? ~0UL : 0;
	unsigned long uv_shift = 0;
	unsigned long k;

	if (attributes->uv16)
		return strip_emit_keyed(vertices, indices, index_count, attributes, out);
	while (uv_shift < 8 && (1UL << uv_shift) < attributes->uv_stride)
		uv_shift++;
	/* each TA vertex is one cache line: movca.l claims the line without
	reading it from memory, which needs the buffer 32-byte aligned. The
	fields are copied as words (mov.l has displacements; fmov.s has none),
	and a uv stride of a power of two is a shift */
	if (((uintptr_t)out & 31) || !index_count || !uv_base || (1UL << uv_shift) != attributes->uv_stride)
		return dc_native_strip_emit_reference(vertices, indices, index_count, attributes, out);
	for (k = 0; k < index_count; k++)
	{
		unsigned long index = indices ? indices[k] : k;
		unsigned long next = k + 1 < index_count ? (indices ? indices[k + 1] : k + 1) : index;
		const word_t *vertex = (const word_t *)&vertices[index];
		const word_t *uv = (const word_t *)(uv_base + (index << uv_shift));
		word_t *line = (word_t *)&out[k];
		register uint32_t flags __asm__("r0") =
			k + 1 == index_count ? DC_NATIVE_TA_VERTEX_END_OF_STRIP : DC_NATIVE_TA_VERTEX;

		__builtin_prefetch(&vertices[next]);
		__asm__ __volatile__("movca.l r0, @%1" : "=m" (*(struct dc_native_ta_vertex *)line) : "r" (line), "z" (flags)
			: "memory");
		line[1] = vertex[0];
		line[2] = vertex[1];
		line[3] = vertex[2];
		line[4] = uv[0];
		line[5] = uv[1];
		line[6] = argb[index & argb_mask];
		line[7] = offset_argb[index & offset_mask];
	}
	return index_count;
}

/* a vertex being clipped: clip space, uv, and its colors packed (they are
interpolated packed: lerp_argb) */
struct clip_vertex
{
	float clip[4];
	float uv[2];
	uint32_t argb, offset;
};

static void clip_vertex_make(const struct dc_native_vertex *vertices, const struct dc_native_strip_attributes *attributes,
	unsigned long index, struct clip_vertex *out)
{
	memcpy(out->clip, vertices[index].clip, sizeof(out->clip));
	attribute_uv(attributes, index, out->uv);
	out->argb = attribute_argb(attributes, vertices, index);
	out->offset = attribute_offset(attributes, vertices, index);
}

/* a packed color t (in 256ths) of the way from a to b, two channels a
multiply: each channel times at most 256 stays in its 16 bits. (Unpacking
to floats and packing back, clamped and rounded, made the clipper a
third of a frame's clipping: every crossing triangle is clipped again in
each pass) */
static inline uint32_t lerp_argb(uint32_t a, uint32_t b, uint32_t t)
{
	uint32_t keep = 256 - t;

	if (a == b)
		return a;
	return (((a & 0x00ff00ffUL) * keep + (b & 0x00ff00ffUL) * t) >> 8 & 0x00ff00ffUL) |
		(((a >> 8 & 0x00ff00ffUL) * keep + (b >> 8 & 0x00ff00ffUL) * t) & 0xff00ff00UL);
}

/* the depths a clipped triangle is given are its 1/w times this (the
first-person weapon's: dc_xbox_native.c) */
float dc_native_depth_scale = 1.0f;

static void clip_vertex_project(const struct clip_vertex *vertex, struct dc_pvr_vertex *out)
{
	float w = vertex->clip[3] > 1.0e-6f ? vertex->clip[3] : 1.0e-6f;
	float reciprocal = 1.0f / w;

	out->x = vertex->clip[0] * reciprocal;
	out->y = vertex->clip[1] * reciprocal;
	out->z = reciprocal * dc_native_depth_scale;
	out->u = vertex->uv[0];
	out->v = vertex->uv[1];
	out->argb = vertex->argb;
	out->offset_argb = vertex->offset;
}

static void vertex_to_pvr(const struct dc_native_vertex *vertices, const struct dc_native_strip_attributes *attributes,
	unsigned long index, struct dc_pvr_vertex *out)
{
	float uv[2];

	attribute_uv(attributes, index, uv);
	out->x = vertices[index].x;
	out->y = vertices[index].y;
	out->z = vertices[index].z;
	out->u = uv[0];
	out->v = uv[1];
	out->argb = attribute_argb(attributes, vertices, index);
	out->offset_argb = attribute_offset(attributes, vertices, index);
}

/* a triangle that crosses the near plane, as the fan of its clipped polygon */
static unsigned long triangle_clip(const struct dc_native_vertex *vertices,
	const struct dc_native_strip_attributes *attributes, const unsigned long corners[3], struct dc_pvr_vertex *out)
{
	struct clip_vertex in[3], polygon[4];
	int count = 0, index, k;
	unsigned long written = 0;

	for (index = 0; index < 3; index++)
		clip_vertex_make(vertices, attributes, corners[index], &in[index]);
	for (index = 0; index < 3; index++)
	{
		const struct clip_vertex *current = &in[index], *next = &in[(index + 1) % 3];
		int current_in = current->clip[2] >= 0.0f, next_in = next->clip[2] >= 0.0f;

		if (current_in)
			polygon[count++] = *current;
		if (current_in != next_in)
		{
			float t = current->clip[2] / (current->clip[2] - next->clip[2]);
			uint32_t t256 = (uint32_t)(t * 256.0f + 0.5f);
			struct clip_vertex *made = &polygon[count++];

			for (k = 0; k < 4; k++)
				made->clip[k] = current->clip[k] + (next->clip[k] - current->clip[k]) * t;
			for (k = 0; k < 2; k++)
				made->uv[k] = current->uv[k] + (next->uv[k] - current->uv[k]) * t;
			if (t256 > 256)
				t256 = 256;
			made->argb = lerp_argb(current->argb, next->argb, t256);
			made->offset = lerp_argb(current->offset, next->offset, t256);
		}
	}
	for (index = 1; index + 1 < count; index++)
	{
		clip_vertex_project(&polygon[0], &out[written++]);
		clip_vertex_project(&polygon[index], &out[written++]);
		clip_vertex_project(&polygon[index + 1], &out[written++]);
	}
	return written;
}

/* port: (the sky's off-view reject) whether a triangle not wholly behind
the eye lies wholly beyond one edge of the view's rectangle (low, high: in
pixels), by the edge's half-plane in clip space (x < low w at every corner,
and so on), which holds for a corner behind the eye too: drawn, it would
cover none of the view's pixels */
static inline int triangle_off_view(const struct dc_native_vertex *vertices, const unsigned long corners[3],
	const float *low, const float *high)
{
	return dc_native_off_view(vertices, corners[0], corners[1], corners[2], low, high);
}

/* (low NULL: every triangle kept, dc_native_strip_triangles) */
static inline __attribute__((always_inline)) unsigned long strip_triangles(const struct dc_native_vertex *vertices,
	const uint16_t *indices, unsigned long index_count, const struct dc_native_strip_attributes *attributes,
	struct dc_pvr_vertex *out, const float *low, const float *high)
{
	unsigned long written = 0;
	unsigned long k;

	for (k = 2; k < index_count; k++)
	{
		unsigned long corners[3];
		int behind, index;

		corners[0] = indices ? indices[k - 2] : k - 2;
		corners[1] = indices ? indices[k - 1] : k - 1;
		corners[2] = indices ? indices[k] : k;
		if (corners[0] == corners[1] || corners[1] == corners[2] || corners[0] == corners[2])
			continue;
		if (k & 1)
		{
			/* (the odd triangles of a strip are wound the other way) */
			unsigned long swap = corners[0];

			corners[0] = corners[1];
			corners[1] = swap;
		}
		behind = 0;
		for (index = 0; index < 3; index++)
			behind += vertices[corners[index]].clip[2] < 0.0f;
		if (behind == 3)
			continue;
		if (low && triangle_off_view(vertices, corners, low, high))
			continue;
		if (behind)
		{
			written += triangle_clip(vertices, attributes, corners, &out[written]);
			continue;
		}
		for (index = 0; index < 3; index++)
			vertex_to_pvr(vertices, attributes, corners[index], &out[written++]);
	}
	return written;
}

unsigned long dc_native_strip_triangles(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_pvr_vertex *out)
{
	return strip_triangles(vertices, indices, index_count, attributes, out, NULL, NULL);
}

unsigned long dc_native_strip_triangles_in_view(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_pvr_vertex *out,
	const float low[2], const float high[2])
{
	return strip_triangles(vertices, indices, index_count, attributes, out, low, high);
}

/* port: (phase N38) strip_triangles for several passes at once: the verdict
on each triangle (a repeated vertex, wholly behind the near plane, off the
view) once, then each drawn pass's vertices from the same corners. Each
pass's out is what strip_triangles writes for it alone */
unsigned long dc_native_strip_triangles_passes(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, int pass_count,
	const unsigned char *drawn, struct dc_pvr_vertex *const *out, const float low[2], const float high[2])
{
	unsigned long written = 0;
	unsigned long k;

	for (k = 2; k < index_count; k++)
	{
		unsigned long corners[3];
		int behind, index, pass;
		unsigned long made = 0;

		corners[0] = indices ? indices[k - 2] : k - 2;
		corners[1] = indices ? indices[k - 1] : k - 1;
		corners[2] = indices ? indices[k] : k;
		if (corners[0] == corners[1] || corners[1] == corners[2] || corners[0] == corners[2])
			continue;
		if (k & 1)
		{
			unsigned long swap = corners[0];

			corners[0] = corners[1];
			corners[1] = swap;
		}
		behind = 0;
		for (index = 0; index < 3; index++)
			behind += vertices[corners[index]].clip[2] < 0.0f;
		if (behind == 3)
			continue;
		if (low && triangle_off_view(vertices, corners, low, high))
			continue;
		for (pass = 0; pass < pass_count; pass++)
		{
			struct dc_pvr_vertex *to = out[pass] + written;

			if (!drawn[pass])
				continue;
			if (behind)
			{
				made = triangle_clip(vertices, &attributes[pass], corners, to);
				continue;
			}
			for (index = 0; index < 3; index++)
				vertex_to_pvr(vertices, &attributes[pass], corners[index], &to[index]);
			made = 3;
		}
		written += made;
	}
	return written;
}

/* port: (phase N27 step 6) triangle_clip's for several passes at once, a
triangle's geometry clipped once: corners as triangle_clip takes them
(across the near plane), each pass's coordinates and colours read from its
block of 32-byte staged lines at the corners (x, y, z, a word not read, u,
v, argb, offset), its clipped polygon written there as lines from first on
and its fan's corners into fan, as triangle_clip's sums make them. Returns
the fan's corners (3 a triangle); lines, the lines written a pass */
unsigned long dc_native_triangle_clip_staged(const struct dc_native_vertex *vertices, const unsigned long corners[3],
	void *const *blocks, int pass_count, const unsigned char *drawn, unsigned long first, uint16_t *fan,
	unsigned long *lines)
{
	struct clip_vertex in[3], polygon[4];
	/* (each polygon vertex: the corner it is, or the edge it was made on) */
	int from[4], to[4];
	float ts[4];
	uint32_t t256s[4];
	struct dc_pvr_vertex projected[4];
	int count = 0, index, k, pass;
	unsigned long written = 0;

	for (index = 0; index < 3; index++)
		memcpy(in[index].clip, vertices[corners[index]].clip, sizeof(in[index].clip));
	for (index = 0; index < 3; index++)
	{
		const struct clip_vertex *current = &in[index], *next = &in[(index + 1) % 3];
		int current_in = current->clip[2] >= 0.0f, next_in = next->clip[2] >= 0.0f;

		if (current_in)
		{
			from[count] = index;
			to[count] = -1;
			polygon[count++] = *current;
		}
		if (current_in != next_in)
		{
			float t = current->clip[2] / (current->clip[2] - next->clip[2]);
			uint32_t t256 = (uint32_t)(t * 256.0f + 0.5f);
			struct clip_vertex *made = &polygon[count];

			for (k = 0; k < 4; k++)
				made->clip[k] = current->clip[k] + (next->clip[k] - current->clip[k]) * t;
			if (t256 > 256)
				t256 = 256;
			from[count] = index;
			to[count] = (index + 1) % 3;
			ts[count] = t;
			t256s[count] = t256;
			count++;
		}
	}
	/* (each polygon vertex's screen once: clip_vertex_project's) */
	for (index = 0; index < count; index++)
		clip_vertex_project(&polygon[index], &projected[index]);
	for (pass = 0; pass < pass_count; pass++)
	{
		const word_t *block = (const word_t *)blocks[pass];
		word_t *line;

		if (!drawn[pass])
			continue;
		for (index = 0; index < 3; index++)
		{
			const word_t *corner = block + corners[index] * 8;

			memcpy(&in[index].uv[0], &corner[4], sizeof(float));
			memcpy(&in[index].uv[1], &corner[5], sizeof(float));
			in[index].argb = corner[6];
			in[index].offset = corner[7];
		}
		for (index = 0; index < count; index++)
		{
			const struct clip_vertex *current = &in[from[index]];
			struct dc_pvr_vertex out = projected[index];

			if (to[index] < 0)
			{
				out.u = current->uv[0];
				out.v = current->uv[1];
				out.argb = current->argb;
				out.offset_argb = current->offset;
			}
			else
			{
				const struct clip_vertex *next = &in[to[index]];
				float t = ts[index], uv[2];

				for (k = 0; k < 2; k++)
					uv[k] = current->uv[k] + (next->uv[k] - current->uv[k]) * t;
				out.u = uv[0];
				out.v = uv[1];
				out.argb = lerp_argb(current->argb, next->argb, t256s[index]);
				out.offset_argb = lerp_argb(current->offset, next->offset, t256s[index]);
			}
			line = (word_t *)blocks[pass] + (first + (unsigned long)index) * 8;
			memcpy(&line[0], &out.x, sizeof(float));
			memcpy(&line[1], &out.y, sizeof(float));
			memcpy(&line[2], &out.z, sizeof(float));
			memcpy(&line[4], &out.u, sizeof(float));
			memcpy(&line[5], &out.v, sizeof(float));
			line[6] = out.argb;
			line[7] = out.offset_argb;
		}
	}
	for (index = 1; index + 1 < count; index++)
	{
		fan[written++] = (uint16_t)first;
		fan[written++] = (uint16_t)(first + (unsigned long)index);
		fan[written++] = (uint16_t)(first + (unsigned long)index + 1);
	}
	*lines = (unsigned long)count;
	return written;
}

/* ---------- self-test */

#ifdef HALO_DC_NATIVE_SELFTEST

#include <kos/timer.h>
#include <malloc.h>

#define TEST_VERTEX_COUNT 1024
#define TEST_REPEATS 16

/* a vertex as a game's array might hold it: 32 bytes, position first */
struct test_vertex
{
	float position[3];
	float normal[3];
	float uv[2];
};

static unsigned long random_state = 0x2545F491UL;

static float random_unit(void)
{
	random_state = random_state * 1664525UL + 1013904223UL;
	return (float)((random_state >> 8) & 0xFFFFFF) / 16777216.0f;
}

static float random_range(float low, float high)
{
	return low + (high - low) * random_unit();
}

/* (newlib's printf is built without -mdalign and this unit with it: a
double through varargs is misread, so numbers are formatted here) */
static const char *number_text(char *buffer, double value)
{
	long exponent = 0;
	long mantissa;
	int negative = value < 0.0;

	if (negative)
		value = -value;
	if (value == 0.0)
	{
		strcpy(buffer, "0");
		return buffer;
	}
	if (value >= 0.01 && value < 100000.0)
	{
		long scaled = (long)(value * 100.0 + 0.5);

		sprintf(buffer, "%s%ld.%02ld", negative ? "-" : "", scaled / 100, scaled % 100);
		return buffer;
	}
	while (value >= 10.0)
	{
		value /= 10.0;
		exponent++;
	}
	while (value < 1.0)
	{
		value *= 10.0;
		exponent--;
	}
	mantissa = (long)(value * 100.0 + 0.5);
	if (mantissa >= 1000)
	{
		mantissa /= 10;
		exponent++;
	}
	sprintf(buffer, "%s%ld.%02lde%ld", negative ? "-" : "", mantissa / 100, mantissa % 100, exponent);
	return buffer;
}

/* microseconds per 1,000 items */
static double per_thousand(uint64_t microseconds, unsigned long items)
{
	return (double)microseconds * 1000.0 / (double)items;
}

static void report(const char *name, uint64_t native_us, uint64_t reference_us, unsigned long items, const char *error)
{
	char native_text[32], reference_text[32], ratio_text[32];
	double native = per_thousand(native_us, items), reference = per_thousand(reference_us, items);

	printf("native: %-22s native %s us/1000, C reference %s us/1000 (%sx), %s\n", name,
		number_text(native_text, native), number_text(reference_text, reference),
		number_text(ratio_text, native > 0.0 ? reference / native : 0.0), error);
}

static void test_matrices(dc_native_matrix *combined)
{
	/* a model matrix (a turn about z and an offset), Direct3D's left-handed
	perspective (70 degrees, 4:3, near 0.0625, far 1024) as rows, and
	ui.map's viewport */
	float angle = 0.3f, c = cosf(angle), s = sinf(angle);
	float model_rows[4][4] =
	{
		{ c, -s, 0.0f, 1.0f },
		{ s, c, 0.0f, 2.0f },
		{ 0.0f, 0.0f, 1.0f, 3.0f },
		{ 0.0f, 0.0f, 0.0f, 1.0f },
	};
	float near_z = 0.0625f, far_z = 1024.0f;
	float y_scale = 1.0f / tanf(35.0f * 3.14159265f / 180.0f), x_scale = y_scale * 0.75f;
	float projection_rows[4][4] =
	{
		{ x_scale, 0.0f, 0.0f, 0.0f },
		{ 0.0f, y_scale, 0.0f, 0.0f },
		{ 0.0f, 0.0f, far_z / (far_z - near_z), -near_z * far_z / (far_z - near_z) },
		{ 0.0f, 0.0f, 1.0f, 0.0f },
	};
	static const float scale[2] = { 320.0f, -240.0f }, offset[2] = { 320.0f, 240.0f };
	dc_native_matrix model, projection;

	dc_native_matrix_from_rows(&model, (const float (*)[4])model_rows);
	dc_native_matrix_from_rows(&projection, (const float (*)[4])projection_rows);
	dc_native_matrix_multiply(combined, &projection, &model);
	dc_native_matrix_fold_viewport(combined, scale, offset);
}

static void test_matrix_load(const dc_native_matrix *combined)
{
	dc_native_matrix stored, applied, expected;
	dc_native_matrix identity;
	float largest = 0.0f;
	uint64_t start, elapsed;
	char text[32], error_text[32];
	int k, column, row;

	memset(&identity, 0, sizeof(identity));
	for (k = 0; k < 4; k++)
		identity.m[k][k] = 1.0f;
	dc_native_matrix_load(combined);
	dc_native_matrix_store(&stored);
	dc_native_matrix_apply(&identity);
	dc_native_matrix_apply(combined);
	dc_native_matrix_store(&applied);
	dc_native_matrix_multiply(&expected, combined, combined);
	for (column = 0; column < 4; column++)
	{
		for (row = 0; row < 4; row++)
		{
			float difference = fabsf(applied.m[column][row] - expected.m[column][row]) /
				(fabsf(expected.m[column][row]) + 1.0f);

			if (difference > largest)
				largest = difference;
		}
	}
	start = timer_us_gettime64();
	for (k = 0; k < 10000; k++)
		dc_native_matrix_load(combined);
	elapsed = timer_us_gettime64() - start;
	printf("native: matrix load: %s ns each; store round trip %s, apply relative error %s\n",
		number_text(text, (double)elapsed * 1000.0 / 10000.0),
		memcmp(&stored, combined, sizeof(stored)) ? "DIFFERS" : "exact", number_text(error_text, largest));
}

void dc_native_selftest(void)
{
	struct test_vertex *mixed = memalign(32, TEST_VERTEX_COUNT * sizeof(struct test_vertex));
	struct test_vertex *front = memalign(32, TEST_VERTEX_COUNT * sizeof(struct test_vertex));
	struct dc_native_vertex *native = memalign(32, TEST_VERTEX_COUNT * sizeof(struct dc_native_vertex));
	struct dc_native_vertex *reference = memalign(32, TEST_VERTEX_COUNT * sizeof(struct dc_native_vertex));
	float (*native_colors)[4] = memalign(32, TEST_VERTEX_COUNT * sizeof(float[4]));
	float (*reference_colors)[4] = memalign(32, TEST_VERTEX_COUNT * sizeof(float[4]));
	uint32_t *packed = memalign(32, TEST_VERTEX_COUNT * sizeof(uint32_t));
	unsigned long strip_length = 2 * TEST_VERTEX_COUNT;
	uint16_t *strip = memalign(32, strip_length * sizeof(uint16_t));
	struct dc_native_ta_vertex *native_ta = memalign(32, strip_length * sizeof(struct dc_native_ta_vertex));
	struct dc_native_ta_vertex *reference_ta = memalign(32, strip_length * sizeof(struct dc_native_ta_vertex));
	struct dc_pvr_vertex *triangles = memalign(32, 6 * strip_length * sizeof(struct dc_pvr_vertex));
	dc_native_matrix combined;
	struct dc_native_lights lights;
	struct dc_native_light_set light_set;
	struct dc_native_strip_attributes attributes;
	uint64_t start, native_us, reference_us;
	unsigned long index, repeat, behind_native = 0, behind_reference = 0, mismatches;
	char text[4][32];
	char line[160];

	printf("native: self-test: %d vertices, %d passes each\n", TEST_VERTEX_COUNT, TEST_REPEATS);
	if (!mixed || !front || !native || !reference || !native_colors || !reference_colors || !packed || !strip ||
		!native_ta || !reference_ta || !triangles)
	{
		printf("native: self-test: no memory\n");
		return;
	}

	/* vertices: one set some of which are behind the near plane, one set
	all in front; unit normals; uv */
	for (index = 0; index < TEST_VERTEX_COUNT; index++)
	{
		struct test_vertex *sets[2] = { &mixed[index], &front[index] };
		int set;

		for (set = 0; set < 2; set++)
		{
			struct test_vertex *vertex = sets[set];
			float length;
			int k;

			vertex->position[0] = random_range(-40.0f, 40.0f);
			vertex->position[1] = random_range(-30.0f, 30.0f);
			vertex->position[2] = set == 0 ? random_range(-8.0f, 120.0f) : random_range(4.0f, 120.0f);
			do
			{
				for (k = 0; k < 3; k++)
					vertex->normal[k] = random_range(-1.0f, 1.0f);
				length = vertex->normal[0] * vertex->normal[0] + vertex->normal[1] * vertex->normal[1] +
					vertex->normal[2] * vertex->normal[2];
			}
			while (length < 0.01f || length > 1.0f);
			length = 1.0f / sqrtf(length);
			for (k = 0; k < 3; k++)
				vertex->normal[k] *= length;
			vertex->uv[0] = random_range(0.0f, 4.0f);
			vertex->uv[1] = random_range(0.0f, 4.0f);
		}
	}
	/* a strip over the in-front set: pairs of vertices with a degenerate
	join every 64 indices, as Halo's precompiled strips are made */
	for (index = 0; index < strip_length; index++)
	{
		if (index && (index % 64 == 0 || index % 64 == 63))
			strip[index] = strip[index - 1];
		else
			strip[index] = (uint16_t)(random_unit() * (TEST_VERTEX_COUNT - 1));
	}

	test_matrices(&combined);
	test_matrix_load(&combined);

	/* the transform */
	dc_native_matrix_load(&combined);
	start = timer_us_gettime64();
	for (repeat = 0; repeat < TEST_REPEATS; repeat++)
		behind_native = dc_native_transform(mixed[0].position, sizeof(mixed[0]), TEST_VERTEX_COUNT, native);
	native_us = timer_us_gettime64() - start;
	start = timer_us_gettime64();
	for (repeat = 0; repeat < TEST_REPEATS; repeat++)
		behind_reference = dc_native_transform_reference(&combined, mixed[0].position, sizeof(mixed[0]),
			TEST_VERTEX_COUNT, reference);
	reference_us = timer_us_gettime64() - start;
	{
		float screen = 0.0f, depth = 0.0f, clip = 0.0f;

		mismatches = 0;
		for (index = 0; index < TEST_VERTEX_COUNT; index++)
		{
			const struct dc_native_vertex *a = &native[index], *b = &reference[index];
			int k;

			if ((a->clip[2] < 0.0f) != (b->clip[2] < 0.0f))
				mismatches++;
			for (k = 0; k < 4; k++)
				clip = fmaxf(clip, fabsf(a->clip[k] - b->clip[k]) / (fabsf(b->clip[k]) + 1.0f));
			if (b->clip[2] < 0.0f)
				continue;
			screen = fmaxf(screen, fmaxf(fabsf(a->x - b->x), fabsf(a->y - b->y)));
			depth = fmaxf(depth, fabsf(a->z - b->z) / fabsf(b->z));
		}
		snprintf(line, sizeof(line), "max error %s px, 1/w %s relative, clip %s relative; %lu/%lu behind, "
			"%lu classified differently", number_text(text[0], screen), number_text(text[1], depth),
			number_text(text[2], clip), behind_native, behind_reference, mismatches);
		report("transform", native_us, reference_us, TEST_REPEATS * TEST_VERTEX_COUNT, line);
	}

	/* the int16 transform (a GEOM block's 16-byte vertices), the
	dequantisation, a step of 1/256, in the matrix */
	{
		int16_t *quantized = memalign(32, TEST_VERTEX_COUNT * 8 * sizeof(int16_t));
		dc_native_matrix dequantize, quantized_matrix;
		float screen = 0.0f, clip = 0.0f;
		unsigned long keys = 0;

		if (quantized)
		{
			memset(&dequantize, 0, sizeof(dequantize));
			dequantize.m[0][0] = dequantize.m[1][1] = dequantize.m[2][2] = 1.0f / 256.0f;
			dequantize.m[3][3] = 1.0f;
			dc_native_matrix_multiply(&quantized_matrix, &combined, &dequantize);
			for (index = 0; index < TEST_VERTEX_COUNT; index++)
			{
				int k;

				for (k = 0; k < 3; k++)
					quantized[index * 8 + k] = (int16_t)(mixed[index].position[k] * 256.0f * 0.25f);
			}
			dc_native_matrix_load(&quantized_matrix);
			start = timer_us_gettime64();
			for (repeat = 0; repeat < TEST_REPEATS; repeat++)
				behind_native = dc_native_transform_int16(quantized, 16, TEST_VERTEX_COUNT, native, 0);
			native_us = timer_us_gettime64() - start;
			start = timer_us_gettime64();
			for (repeat = 0; repeat < TEST_REPEATS; repeat++)
				behind_reference = dc_native_transform_int16_reference(&quantized_matrix, quantized, 16,
					TEST_VERTEX_COUNT, reference, 0);
			reference_us = timer_us_gettime64() - start;
			for (index = 0; index < TEST_VERTEX_COUNT; index++)
			{
				const struct dc_native_vertex *a = &native[index], *b = &reference[index];
				int k;

				keys += a->key != index;
				for (k = 0; k < 4; k++)
					clip = fmaxf(clip, fabsf(a->clip[k] - b->clip[k]) / (fabsf(b->clip[k]) + 1.0f));
				if (b->clip[2] >= 0.0f)
					screen = fmaxf(screen, fmaxf(fabsf(a->x - b->x), fabsf(a->y - b->y)));
			}
			snprintf(line, sizeof(line), "max error %s px, clip %s relative; %lu/%lu behind; %lu keys wrong",
				number_text(text[0], screen), number_text(text[1], clip), behind_native, behind_reference, keys);
			report("transform int16", native_us, reference_us, TEST_REPEATS * TEST_VERTEX_COUNT, line);
			free(quantized);
		}
	}

	/* near-plane classification of spheres */
	{
		unsigned long spheres = TEST_REPEATS * TEST_VERTEX_COUNT;
		volatile int sink = 0;

		start = timer_us_gettime64();
		for (index = 0; index < spheres; index++)
			sink += dc_native_near_classify_sphere(&combined, mixed[index % TEST_VERTEX_COUNT].position,
				(float)(index & 7));
		native_us = timer_us_gettime64() - start;
		start = timer_us_gettime64();
		for (index = 0; index < spheres; index++)
			sink += dc_native_near_classify_sphere_reference(&combined, mixed[index % TEST_VERTEX_COUNT].position,
				(float)(index & 7));
		reference_us = timer_us_gettime64() - start;
		mismatches = 0;
		for (index = 0; index < TEST_VERTEX_COUNT; index++)
			mismatches += dc_native_near_classify_sphere(&combined, mixed[index].position, (float)(index & 7)) !=
				dc_native_near_classify_sphere_reference(&combined, mixed[index].position, (float)(index & 7));
		snprintf(line, sizeof(line), "%lu of %d classified differently", mismatches, TEST_VERTEX_COUNT);
		report("near sphere test", native_us, reference_us, spheres, line);
	}

	/* lighting: three directional lights and an ambient */
	{
		static const float directions[3][3] = { { 0.0f, 0.0f, 1.0f }, { 0.6f, 0.8f, 0.0f }, { -0.48f, 0.6f, -0.64f } };
		static const float colors[3][3] = { { 0.9f, 0.8f, 0.7f }, { 0.2f, 0.3f, 0.6f }, { 0.5f, 0.1f, 0.1f } };
		float largest = 0.0f;
		int light, channel;

		for (light = 0; light < 3; light++)
		{
			for (channel = 0; channel < 3; channel++)
			{
				lights.direction[light][channel] = directions[light][channel];
				lights.color[light][channel] = colors[light][channel];
			}
		}
		lights.ambient[0] = 0.10f;
		lights.ambient[1] = 0.12f;
		lights.ambient[2] = 0.15f;
		lights.alpha = 1.0f;
		dc_native_lights_prepare(&light_set, &lights);
		start = timer_us_gettime64();
		for (repeat = 0; repeat < TEST_REPEATS; repeat++)
			dc_native_light_directional(&light_set, mixed[0].normal, sizeof(mixed[0]), TEST_VERTEX_COUNT,
				native_colors);
		native_us = timer_us_gettime64() - start;
		start = timer_us_gettime64();
		for (repeat = 0; repeat < TEST_REPEATS; repeat++)
			dc_native_light_directional_reference(&lights, mixed[0].normal, sizeof(mixed[0]), TEST_VERTEX_COUNT,
				reference_colors);
		reference_us = timer_us_gettime64() - start;
		for (index = 0; index < TEST_VERTEX_COUNT; index++)
			for (channel = 0; channel < 4; channel++)
				largest = fmaxf(largest, fabsf(native_colors[index][channel] - reference_colors[index][channel]));
		snprintf(line, sizeof(line), "max error %s", number_text(text[0], largest));
		report("light (3 dir + amb)", native_us, reference_us, TEST_REPEATS * TEST_VERTEX_COUNT, line);
	}

	/* packing the colors (shared C) */
	start = timer_us_gettime64();
	for (repeat = 0; repeat < TEST_REPEATS; repeat++)
		dc_native_colors_pack((const float (*)[4])native_colors, TEST_VERTEX_COUNT, packed);
	native_us = timer_us_gettime64() - start;
	printf("native: %-22s %s us/1000 (C, shared)\n", "pack colors",
		number_text(text[0], per_thousand(native_us, TEST_REPEATS * TEST_VERTEX_COUNT)));

	/* strips to the TA's vertices, over the in-front set */
	dc_native_matrix_load(&combined);
	dc_native_transform(front[0].position, sizeof(front[0]), TEST_VERTEX_COUNT, native);
	memset(&attributes, 0, sizeof(attributes));
	attributes.uv = front[0].uv;
	attributes.uv_stride = sizeof(front[0]);
	attributes.argb = packed;
	attributes.argb_constant = 0xffffffffu;
	attributes.offset_argbs = NULL;
	attributes.offset_argb = 0;
	start = timer_us_gettime64();
	for (repeat = 0; repeat < TEST_REPEATS; repeat++)
		dc_native_strip_emit(native, strip, strip_length, &attributes, native_ta);
	native_us = timer_us_gettime64() - start;
	start = timer_us_gettime64();
	for (repeat = 0; repeat < TEST_REPEATS; repeat++)
		dc_native_strip_emit_reference(native, strip, strip_length, &attributes, reference_ta);
	reference_us = timer_us_gettime64() - start;
	mismatches = 0;
	for (index = 0; index < strip_length * sizeof(struct dc_native_ta_vertex) / 4; index++)
		mismatches += ((const uint32_t *)native_ta)[index] != ((const uint32_t *)reference_ta)[index];
	snprintf(line, sizeof(line), "%lu of %lu words differ", mismatches,
		(unsigned long)(strip_length * sizeof(struct dc_native_ta_vertex) / 4));
	report("strip emit (TA)", native_us, reference_us, TEST_REPEATS * strip_length, line);

	/* strips as dc_pvr's triangles, clipped, over the mixed set */
	{
		unsigned long written = 0, wrong = 0;

		dc_native_matrix_load(&combined);
		dc_native_transform(mixed[0].position, sizeof(mixed[0]), TEST_VERTEX_COUNT, native);
		attributes.uv = mixed[0].uv;
		start = timer_us_gettime64();
		for (repeat = 0; repeat < TEST_REPEATS; repeat++)
			written = dc_native_strip_triangles(native, strip, strip_length, &attributes, triangles);
		native_us = timer_us_gettime64() - start;
		for (index = 0; index < written; index++)
			wrong += !(triangles[index].z > 0.0f);
		printf("native: %-22s %s us/1000 strip indices (C, shared): %lu triangles from %lu indices, "
			"%lu vertices of depth <= 0\n", "strip to triangles", number_text(text[0],
			per_thousand(native_us, TEST_REPEATS * strip_length)), written / 3, strip_length, wrong);
	}

	/* the whole of a lit model's vertex work: transform, light, pack, emit */
	{
		dc_native_matrix_load(&combined);
		start = timer_us_gettime64();
		for (repeat = 0; repeat < TEST_REPEATS; repeat++)
		{
			dc_native_matrix_load(&combined);
			dc_native_transform(front[0].position, sizeof(front[0]), TEST_VERTEX_COUNT, native);
			dc_native_light_directional(&light_set, front[0].normal, sizeof(front[0]), TEST_VERTEX_COUNT,
				native_colors);
			dc_native_colors_pack((const float (*)[4])native_colors, TEST_VERTEX_COUNT, packed);
			attributes.uv = front[0].uv;
			dc_native_strip_emit(native, NULL, TEST_VERTEX_COUNT, &attributes, native_ta);
		}
		native_us = timer_us_gettime64() - start;
		start = timer_us_gettime64();
		for (repeat = 0; repeat < TEST_REPEATS; repeat++)
		{
			dc_native_transform_reference(&combined, front[0].position, sizeof(front[0]), TEST_VERTEX_COUNT,
				reference);
			dc_native_light_directional_reference(&lights, front[0].normal, sizeof(front[0]), TEST_VERTEX_COUNT,
				reference_colors);
			dc_native_colors_pack((const float (*)[4])reference_colors, TEST_VERTEX_COUNT, packed);
			dc_native_strip_emit_reference(reference, NULL, TEST_VERTEX_COUNT, &attributes, reference_ta);
		}
		reference_us = timer_us_gettime64() - start;
		report("lit vertex, all passes", native_us, reference_us, TEST_REPEATS * TEST_VERTEX_COUNT,
			"transform + light + pack + emit");
	}
	printf("native: self-test done\n");

	free(mixed);
	free(front);
	free(native);
	free(reference);
	free(native_colors);
	free(reference_colors);
	free(packed);
	free(strip);
	free(native_ta);
	free(reference_ta);
	free(triangles);
}

#endif

/* port: (phase NC2) dc_native_strip_triangles' verdict on a strip of three
corners and triangle_clip's geometry, once for every pass: the same sums in
the same order (the polygon's lerps, clip_vertex_project's) */
unsigned long dc_native_crossings_make(const struct dc_native_vertex *vertices, const uint16_t *corners,
	unsigned long count, struct dc_native_crossing *crossings)
{
	unsigned long index, written = 0;

	/* (the kernel's offsets) */
	_Static_assert(__builtin_offsetof(struct dc_native_crossing, corners) == 12 &&
		__builtin_offsetof(struct dc_native_crossing, t256) == 18 &&
		__builtin_offsetof(struct dc_native_crossing, t) == 28 &&
		__builtin_offsetof(struct dc_native_crossing, screen) == 44 && sizeof(struct dc_native_crossing) == 96,
		"dc_fk_crossings_emit reads this layout");
	for (index = 0; index < count; index++, corners += 3)
	{
		struct dc_native_crossing *crossing = &crossings[index];
		struct clip_vertex in[3], polygon[4];
		int behind = 0, made = 0, k, corner;

		crossing->corners[0] = corners[0];
		crossing->corners[1] = corners[1];
		crossing->corners[2] = corners[2];
		crossing->written = crossing->count = 0;
		if (corners[0] == corners[1] || corners[1] == corners[2] || corners[0] == corners[2])
			continue;
		for (corner = 0; corner < 3; corner++)
			behind += vertices[corners[corner]].clip[2] < 0.0f;
		if (behind == 3)
			continue;
		if (!behind)
		{
			for (corner = 0; corner < 3; corner++)
			{
				crossing->screen[corner][0] = vertices[corners[corner]].x;
				crossing->screen[corner][1] = vertices[corners[corner]].y;
				crossing->screen[corner][2] = vertices[corners[corner]].z;
				crossing->from[corner] = (uint8_t)corner;
				crossing->to[corner] = 3;
			}
			crossing->written = crossing->count = 3;
			written += 3;
			continue;
		}
		for (corner = 0; corner < 3; corner++)
			memcpy(in[corner].clip, vertices[corners[corner]].clip, sizeof(in[corner].clip));
		for (corner = 0; corner < 3; corner++)
		{
			const struct clip_vertex *current = &in[corner], *next = &in[(corner + 1) % 3];
			int current_in = current->clip[2] >= 0.0f, next_in = next->clip[2] >= 0.0f;

			if (current_in)
			{
				crossing->from[made] = (uint8_t)corner;
				crossing->to[made] = 3;
				polygon[made++] = *current;
			}
			if (current_in != next_in)
			{
				float t = current->clip[2] / (current->clip[2] - next->clip[2]);
				uint32_t t256 = (uint32_t)(t * 256.0f + 0.5f);
				struct clip_vertex *point = &polygon[made];

				for (k = 0; k < 4; k++)
					point->clip[k] = current->clip[k] + (next->clip[k] - current->clip[k]) * t;
				if (t256 > 256)
					t256 = 256;
				crossing->from[made] = (uint8_t)corner;
				crossing->to[made] = (uint8_t)((corner + 1) % 3);
				crossing->t[made] = t;
				crossing->t256[made] = (uint16_t)t256;
				made++;
			}
		}
		for (k = 0; k < made; k++)
		{
			struct dc_pvr_vertex projected;

			clip_vertex_project(&polygon[k], &projected);
			crossing->screen[k][0] = projected.x;
			crossing->screen[k][1] = projected.y;
			crossing->screen[k][2] = projected.z;
		}
		crossing->count = (uint8_t)made;
		crossing->written = (uint8_t)(made >= 3 ? 3 * (made - 2) : 0);
		written += crossing->written;
	}
	return written;
}
