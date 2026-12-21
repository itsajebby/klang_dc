/*
DC_MICROBENCH.C

The console's own costs, in CPU cycles, for the numbers the port's design
keeps guessing (a build made with --microbench: build.py). At frame 60 of
any scene the game thread runs each test once, timed by
the SH-4's second performance counter in cycles (KOS's own timer may use
the first) with interrupts off around each timed loop, and the perf overlay shows the results as QR codes (M1 pages)
from then on; `bench.py hardware --photo` reads them. The game goes on.

	pc         1: the performance counter's cycles; 0: the TMU clock's (Flycast)
	dc<size>   a data-cache miss: a pointer chase over random 32-byte lines
	           of a buffer that size (8 KB fits the 16 KB cache; 1 MB the
	           largest the heap holds at frame 60), cycles a step
	pf<n>      a 1 MB buffer read a word a line, prefetching n lines ahead
	           (pf0: none), cycles a line
	st, mc     256 KB written a line at a time by eight stores, and by movca
	           then seven stores (no line fill), cycles a line
	sq, sqv,   32-byte store-queue bursts: to main memory, to video memory
	dmv        (the texture path, the TA's bus), and the same to video memory
	           by DMA; cycles per 32 bytes
	fs         an lds fpscr precision switch and back, cycles a pair
	ic<size>   an instruction-cache miss: a chain of branches, one a 32-byte
	           line, over code that size (8 KB fits), cycles a line
	m32, z32,  memcpy and SH4ZAM's of 32 bytes and of 4 KB (warm), cycles a
	m4k, z4k   call
	kt, kr,    phase N's prototype kernel (dc_native.h) over 64 meshlets of
	ke, kv     96 vertices (196 KB of records: each meshlet's first touch
	           a miss), 23 sub-strips of 4 triangles each, every triangle
	           drawn, two passes: cycles a vertex for the transform and
	           outcodes, a triangle for the runs, a TA vertex for the
	           emission to main memory, and a vertex for all of it

Not measured: the operand cache as RAM (it halves the data cache under the
running game) and the TA's own input (it needs an open list).
*/

#include <kos.h>
#include <dc/perfctr.h>
#include <dc/sq.h>
#include <dc/pvr.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_DC_MICROBENCH

#include "dc_sh4zam.h"
#include "dc_native.h"

extern const char halo_dc_build_commit[];
void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count); /* dc_perf_overlay.c */

#define PAGES 3
#define PAGE_BYTES 205
static char page_text[PAGES][PAGE_BYTES + 8];
static int pages_used, page_length;

static void word(const char *key, double value)
{
	char text[32];
	int length = snprintf(text, sizeof(text), "%s=%.1f", key, value);

	if (!pages_used || page_length + 1 + length > PAGE_BYTES)
	{
		if (pages_used == PAGES)
			return;
		pages_used++;
		page_length = snprintf(page_text[pages_used - 1], PAGE_BYTES + 8, "M1 c=%s p=%d/#", halo_dc_build_commit,
			pages_used);
	}
	page_length += snprintf(page_text[pages_used - 1] + page_length, PAGE_BYTES + 8 - page_length, " %s", text);
	printf("halo: microbench: %s\n", text);
}

/* (an emulator without the counter, Flycast: the TMU clock, 5 ns a cycle
at 200 MHz; the page's "pc=" says which) */
static int counter_works;

static uint64_t cycles(void)
{
	return counter_works ? perf_cntr_count(PRFC1) : timer_ns_gettime64() / 5;
}

/* ---------- the data cache */

static double chase(unsigned long size)
{
	int state;
	unsigned long lines = size / 32, index, steps = 20000;
	unsigned long *order;
	char *buffer = memalign(32, size);
	void **p;
	uint64_t start;
	uint32_t seed = 12345;

	order = buffer ? malloc(lines * sizeof(unsigned long)) : NULL;
	if (!order)
	{
		free(buffer);
		return -1.0;
	}
	for (index = 0; index < lines; index++)
		order[index] = index;
	for (index = lines - 1; index > 0; index--)
	{
		unsigned long other, swap;

		seed = seed * 1664525u + 1013904223u;
		other = (seed >> 8) % (index + 1);
		swap = order[index];
		order[index] = order[other];
		order[other] = swap;
	}
	for (index = 0; index < lines; index++)
		*(void **)(buffer + order[index] * 32) = buffer + order[(index + 1) % lines] * 32;
	free(order);
	dcache_purge_all();
	p = (void **)buffer;
	state = irq_disable();
	start = cycles();
	for (index = 0; index < steps; index++)
		p = (void **)*p;
	start = cycles() - start;
	irq_restore(state);
	if (!p)
		printf("halo: microbench: (never)\n");
	free(buffer);
	return (double)start / (double)steps;
}

static double prefetch_read(int ahead)
{
	int state;
	unsigned long size = 1024 * 1024, offset;
	char *buffer = memalign(32, size + 32 * 16);
	volatile unsigned long sum = 0;
	uint64_t start;

	if (!buffer)
		return -1.0;
	memset(buffer, 1, size);
	dcache_purge_all();
	state = irq_disable();
	start = cycles();
	for (offset = 0; offset < size; offset += 32)
	{
		if (ahead)
			__builtin_prefetch(buffer + offset + ahead * 32);
		sum += *(unsigned long *)(buffer + offset);
	}
	start = cycles() - start;
	irq_restore(state);
	free(buffer);
	return (double)start / (double)(size / 32);
}

static double line_writes(int allocate)
{
	int state;
	unsigned long size = 256 * 1024, offset;
	char *buffer = memalign(32, size);
	uint64_t start;

	if (!buffer)
		return -1.0;
	dcache_purge_all();
	state = irq_disable();
	start = cycles();
	for (offset = 0; offset < size; offset += 32)
	{
		unsigned long *line = (unsigned long *)(buffer + offset);

		if (allocate)
			__asm__ volatile("movca.l %0,@%1" : : "z"(0UL), "r"(line) : "memory");
		else
			line[0] = 0;
		line[1] = 1; line[2] = 2; line[3] = 3; line[4] = 4; line[5] = 5; line[6] = 6; line[7] = 7;
	}
	start = cycles() - start;
	irq_restore(state);
	dcache_purge_all();
	free(buffer);
	return (double)start / (double)(size / 32);
}

/* ---------- the store queues and DMA */

static double store_queue_to(void *destination, unsigned long size)
{
	int state;
	char *source = memalign(32, size);
	uint64_t start;

	if (!source)
		return -1.0;
	memset(source, 3, size);
	state = irq_disable();
	start = cycles();
	sq_cpy(destination, source, size);
	start = cycles() - start;
	irq_restore(state);
	free(source);
	return (double)start / (double)(size / 32);
}

static double dma_to_video(pvr_ptr_t destination, unsigned long size)
{
	char *source = memalign(32, size);
	uint64_t start;

	if (!source)
		return -1.0;
	memset(source, 4, size);
	dcache_wback_range((uintptr_t)source, size);
	start = cycles();
	if (pvr_txr_load_dma(source, destination, size, 1, NULL, NULL) < 0)
		start = 0;
	else
		start = cycles() - start;
	free(source);
	return start ? (double)start / (double)(size / 32) : -1.0;
}

/* ---------- the FPU's precision switch */

static double precision_switches(void)
{
	int state;
	unsigned long fpscr, other, index, count = 4096;
	uint64_t start, empty;

	__asm__ volatile("sts fpscr,%0" : "=r"(fpscr));
	other = fpscr ^ (1UL << 19); /* (PR: double precision) */
	state = irq_disable();
	start = cycles();
	for (index = 0; index < count; index++)
		__asm__ volatile("nop\n\tnop" : : : "memory");
	empty = cycles() - start;
	start = cycles();
	for (index = 0; index < count; index++)
		__asm__ volatile("lds %0,fpscr\n\tlds %1,fpscr" : : "r"(other), "r"(fpscr) : "memory");
	start = cycles() - start;
	irq_restore(state);
	return ((double)start - (double)empty) / (double)count;
}

/* ---------- the instruction cache */

static double branch_chain(unsigned long size)
{
	int state;
	unsigned long lines = size / 32, line, index, calls = 64;
	uint16_t *code = memalign(32, size);
	void (*run)(void);
	uint64_t start;

	if (!code)
		return -1.0;
	for (line = 0; line < lines; line++)
	{
		uint16_t *at = code + line * 16;

		for (index = 0; index < 16; index++)
			at[index] = 0x0009; /* nop */
		if (line + 1 < lines)
			at[0] = 0xA00E; /* bra to the next line (pc + 4 + 14 x 2) */
		else
			at[0] = 0x000B; /* rts */
	}
	dcache_wback_range((uintptr_t)code, size);
	icache_inval_range((uintptr_t)code, size);
	run = (void (*)(void))code;
	run();
	state = irq_disable();
	start = cycles();
	for (index = 0; index < calls; index++)
		run();
	start = cycles() - start;
	irq_restore(state);
	free(code);
	return (double)start / (double)(calls * lines);
}

/* ---------- memcpy */

static double copies(void *(*copy)(void *, const void *, size_t), unsigned long size)
{
	int state;
	char *a = memalign(32, size), *b = memalign(32, size);
	unsigned long index, count = size <= 64 ? 4096 : 256;
	uint64_t start;

	if (!a || !b)
	{
		free(a);
		free(b);
		return -1.0;
	}
	memset(a, 5, size);
	copy(b, a, size);
	state = irq_disable();
	start = cycles();
	for (index = 0; index < count; index++)
		copy(b, a, size);
	start = cycles() - start;
	irq_restore(state);
	free(a);
	free(b);
	return (double)start / (double)count;
}

/* ---------- phase N's prototype kernel (dc_native.h) */

#define KERNEL_MESHLETS 64
#define KERNEL_VERTICES 96 /* two rows of 48 */
#define KERNEL_STRIDE 32   /* a GEOM structure vertex's */
#define KERNEL_SUBSTRIPS 23

static void kernel_words(void)
{
	static dc_native_matrix matrix;
	struct dc_native_kernel_pass passes[2];
	struct dc_native_kernel_walk walk;
	uint8_t *records = memalign(32, KERNEL_MESHLETS * KERNEL_VERTICES * KERNEL_STRIDE);
	char *target = memalign(32, 32 * 1024);
	struct dc_native_vertex *vertices = memalign(32, KERNEL_VERTICES * sizeof(*vertices));
	uint8_t bytes[KERNEL_SUBSTRIPS * 6], indices[KERNEL_SUBSTRIPS * 8], outcodes[KERNEL_VERTICES];
	uint16_t runs[KERNEL_SUBSTRIPS * 8];
	float low[2] = { 0.0f, 0.0f }, high[2] = { 640.0f, 480.0f };
	uint64_t transform = 0, walk = 0, emit = 0, start, middle, end;
	unsigned long m, k, triangles = 0, ta_vertices = 0;
	int state, pass;

	if (!records || !target || !vertices)
	{
		word("kv", -1.0);
		free(records);
		free(target);
		free(vertices);
		return;
	}
	/* (vertex k: column k / 2, row k & 1; int16 x, y, z, then the base map's
	pair at 6 and the lightmap's at 10, as a GEOM structure vertex) */
	for (m = 0; m < KERNEL_MESHLETS; m++)
	{
		for (k = 0; k < KERNEL_VERTICES; k++)
		{
			int16_t *q = (int16_t *)(records + (m * KERNEL_VERTICES + k) * KERNEL_STRIDE);

			memset(q, 0, KERNEL_STRIDE);
			q[0] = (int16_t)((k / 2) * 8 + (m & 7));
			q[1] = (int16_t)((k & 1) * 16 + (m & 15) * 20);
			q[2] = 0;
			q[3] = (int16_t)(k * 64);
			q[4] = (int16_t)(m * 64);
			q[5] = (int16_t)(k * 32);
			q[6] = (int16_t)(m * 32);
		}
	}
	/* (sub-strip s: columns 2s to 2s + 2, six indices; bit 7 ends it) */
	for (k = 0; k < KERNEL_SUBSTRIPS; k++)
	{
		int column;

		for (column = 0; column < 3; column++)
		{
			bytes[k * 6 + column * 2] = (uint8_t)((2 * k + column) * 2);
			bytes[k * 6 + column * 2 + 1] = (uint8_t)((2 * k + column) * 2 + 1);
		}
		bytes[k * 6 + 5] |= 0x80;
	}
	memset(&walk, 0, sizeof(walk));
	walk.bytes = bytes;
	walk.index_count = sizeof(bytes);
	memset(&matrix, 0, sizeof(matrix));
	matrix.m[0][0] = 1.0f;
	matrix.m[1][1] = 1.0f;
	matrix.m[3][0] = 40.0f;
	matrix.m[3][1] = 60.0f;
	matrix.m[3][2] = 1.0f;
	matrix.m[3][3] = 1.0f;
	memset(passes, 0, sizeof(passes));
	for (pass = 0; pass < 2; pass++)
	{
		passes[pass].header[0] = 0x82840012UL;
		passes[pass].uv_offset = pass ? 10 : 6;
		passes[pass].scale[0] = passes[pass].scale[1] = 1.0f / 4096.0f;
		passes[pass].argb = 0xffffffffUL;
	}
	state = irq_disable();
	dc_native_matrix_load(&matrix);
	for (m = 0; m < KERNEL_MESHLETS; m++)
	{
		const uint8_t *meshlet = records + m * KERNEL_VERTICES * KERNEL_STRIDE;
		unsigned long run_count;
		uintptr_t sq;

		start = cycles();
		dc_native_transform_int16((const int16_t *)meshlet, KERNEL_STRIDE, KERNEL_VERTICES, vertices, 0);
		dc_native_kernel_outcodes(vertices, KERNEL_VERTICES, low, high, outcodes);
		middle = cycles();
		run_count = dc_native_kernel_runs(vertices, outcodes, &walk, indices, runs);
		end = cycles();
		transform += middle - start;
		walk += end - middle;
		for (k = 0; k < run_count; k++)
		{
			triangles += runs[2 * k + 1] - 2;
			ta_vertices += 2 * (runs[2 * k + 1] + (runs[2 * k] & 1));
		}
		start = cycles();
		sq = (uintptr_t)sq_lock(target);
		for (pass = 0; pass < 2; pass++)
			sq = dc_native_kernel_emit(sq, vertices, meshlet, KERNEL_STRIDE, indices, runs, run_count, &passes[pass]);
		sq_unlock();
		emit += cycles() - start;
	}
	irq_restore(state);
	word("kt", (double)transform / (double)(KERNEL_MESHLETS * KERNEL_VERTICES));
	word("kr", triangles ? (double)walk / (double)triangles : -1.0);
	word("ke", ta_vertices ? (double)emit / (double)ta_vertices : -1.0);
	word("kv", (double)(transform + walk + emit) / (double)(KERNEL_MESHLETS * KERNEL_VERTICES));
	word("kn", (double)ta_vertices / (double)(KERNEL_MESHLETS * KERNEL_VERTICES));
	free(records);
	free(target);
	free(vertices);
}

static int done;

/* the game thread, each frame (dc_bench.c): the tests at frame 60, then the
pages on the screen */
void halo_dc_microbench_frame(unsigned long frame)
{
	const char *texts[PAGES];
	int page;
	pvr_ptr_t video;

	if (done || frame < 60)
		return;
	done = 1;
	perf_cntr_start(PRFC1, PMCR_ELAPSED_TIME_MODE, PMCR_COUNT_CPU_CYCLES);
	{
		uint64_t first = perf_cntr_count(PRFC1);
		volatile int spin;

		for (spin = 0; spin < 1000; spin++)
			;
		counter_works = perf_cntr_count(PRFC1) != first;
		word("pc", counter_works);
	}
	word("dc8", chase(8 * 1024));
	word("dc64", chase(64 * 1024));
	word("dc256", chase(256 * 1024));
	word("dc1m", chase(1024 * 1024));
	word("pf0", prefetch_read(0));
	word("pf1", prefetch_read(1));
	word("pf2", prefetch_read(2));
	word("pf4", prefetch_read(4));
	word("pf8", prefetch_read(8));
	word("st", line_writes(0));
	word("mc", line_writes(1));
	{
		char *target = memalign(32, 64 * 1024);

		word("sq", target ? store_queue_to(target, 64 * 1024) : -1.0);
		free(target);
	}
	video = pvr_mem_malloc(64 * 1024);
	if (video)
	{
		/* (the texture path to video memory: the TA's bus) */
		word("sqv", store_queue_to((void *)(((uintptr_t)video & 0xffffff) | PVR_TA_TEX_MEM), 64 * 1024));
		word("dmv", dma_to_video(video, 64 * 1024));
		pvr_mem_free(video);
	}
	word("fs", precision_switches());
	word("ic4", branch_chain(4 * 1024));
	word("ic8", branch_chain(8 * 1024));
	word("ic16", branch_chain(16 * 1024));
	word("ic64", branch_chain(64 * 1024));
	word("m32", copies(memcpy, 32));
	word("z32", copies(halo_dc_sh4zam_memcpy, 32));
	word("m4k", copies(memcpy, 4096));
	word("z4k", copies(halo_dc_sh4zam_memcpy, 4096));
	kernel_words();
	perf_cntr_stop(PRFC1);
	for (page = 0; page < pages_used; page++)
	{
		char *mark = strstr(page_text[page], "/#");

		if (mark)
			mark[1] = (char)('0' + pages_used);
		texts[page] = page_text[page];
		printf("halo: microbench: page %d: %s\n", page + 1, page_text[page]);
	}
	halo_dc_perf_overlay_qr_pages(texts, pages_used);
}

#endif
