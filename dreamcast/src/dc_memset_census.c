/*
DC_MEMSET_CENSUS.C

PROBE (build.py --memset-census; the maintainer's small wins from N72, 2026-11-05):
who calls memset and memcpy, how often and how big. N72 found 2.6-2.9
model ms a frame of their loops on every scene (the largest, under the
model at CTF 4p on 9a95cfa9, newlib memcpy's L_al4both_loop, 1.6). The
linker's --wrap puts a count around memset, memcpy and the game's csmemset
and csmemcpy (cseries.h maps the game's to them): each call's caller (its
return address; one from inside csmemset or csmemcpy is that call's
caller's) and its size by bucket. Every 256 frames it prints the heaviest
call sites of each, a frame's averages:
	memsetc: KIND frames=N calls= bytes=
	memsetc: KIND site ADDR calls= bytes= sizes 0-16/17-32/33-64/65-128/129-256/257-1K/1K-4K/4K+
It counts; its timings mean nothing.
*/

#ifdef HALO_DC_MEMSET_CENSUS

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <arch/irq.h>

#include "dc_pvr.h"

void *__real_memset(void *buffer, int c, size_t size);
void *__real_csmemset(void *buffer, long c, unsigned long size);
void *__real_memcpy(void *destination, const void *source, size_t size);
void *__real_csmemcpy(void *destination, const void *source, unsigned long size);

enum
{
	MEMSET_SITES = 512,
	MEMSET_BUCKETS = 8,
	MEMSET_PRINT_FRAMES = 256,
	MEMSET_PRINT_SITES = 28,
};

struct memset_site
{
	uintptr_t caller;
	unsigned long calls, bytes;
	unsigned long sizes[MEMSET_BUCKETS];
};

static struct memset_site memset_sites[2][MEMSET_SITES];
static unsigned long memset_calls[2], memset_bytes[2], memset_lost[2], memset_first_frame, memset_last_print;
static int memset_inside[2], memset_printing;
static char const *const memset_kind_names[2] = { "memset", "memcpy" };

static int memset_bucket(
	size_t size)
{
	if (size <= 16) return 0;
	if (size <= 32) return 1;
	if (size <= 64) return 2;
	if (size <= 128) return 3;
	if (size <= 256) return 4;
	if (size <= 1024) return 5;
	if (size <= 4096) return 6;
	return 7;
}

static void memset_print_kind(
	int kind,
	unsigned long frames)
{
	struct memset_site *sites = memset_sites[kind];
	unsigned long k, shown;
	static int order[MEMSET_SITES];
	int n = 0, i, j;

	for (k = 0; k < MEMSET_SITES; k++)
	{
		if (sites[k].calls)
			order[n++] = (int)k;
	}
	/* (by calls: the per-call overhead is what N72 saw) */
	for (i = 1; i < n; i++)
	{
		int x = order[i];

		for (j = i; j > 0 && sites[order[j - 1]].calls < sites[x].calls; j--)
			order[j] = order[j - 1];
		order[j] = x;
	}
	printf("memsetc: %s frames=%lu calls=%lu bytes=%lu sites=%d lost=%lu\n", memset_kind_names[kind], frames,
		memset_calls[kind] / frames, memset_bytes[kind] / frames, n, memset_lost[kind]);
	for (shown = 0; shown < (unsigned long)n && shown < MEMSET_PRINT_SITES; shown++)
	{
		struct memset_site const *s = &sites[order[shown]];

		printf("memsetc: %s site %08lx calls=%lu.%lu bytes=%lu sizes %lu/%lu/%lu/%lu/%lu/%lu/%lu/%lu\n",
			memset_kind_names[kind], (unsigned long)s->caller, s->calls / frames, (s->calls * 10 / frames) % 10, s->bytes / frames,
			s->sizes[0] / frames, s->sizes[1] / frames, s->sizes[2] / frames, s->sizes[3] / frames,
			s->sizes[4] / frames, s->sizes[5] / frames, s->sizes[6] / frames, s->sizes[7] / frames);
	}
}

static void memset_print(
	unsigned long frame)
{
	unsigned long frames = frame - memset_first_frame;

	if (!frames)
		return;
	memset_printing = 1;
	memset_print_kind(0, frames);
	memset_print_kind(1, frames);
	memset_printing = 0;
}

static void memset_count(
	int kind,
	uintptr_t caller,
	size_t size)
{
	struct memset_site *sites = memset_sites[kind];
	unsigned long frame = dc_pvr_frames(), k, probe;

	if (memset_printing)
		return;
	if (!memset_first_frame)
	{
		/* (from the scene's frames, not the load's) */
		if (frame < 64)
			return;
		memset_first_frame = memset_last_print = frame;
	}
	if (frame - memset_last_print >= MEMSET_PRINT_FRAMES && !irq_inside_int())
	{
		memset_last_print = frame;
		memset_print(frame);
	}
	memset_calls[kind]++;
	memset_bytes[kind] += size;
	k = (caller >> 1) % MEMSET_SITES;
	for (probe = 0; probe < MEMSET_SITES; probe++, k = (k + 1) % MEMSET_SITES)
	{
		if (sites[k].caller == caller || !sites[k].caller)
			break;
	}
	if (probe == MEMSET_SITES)
	{
		memset_lost[kind]++;
		return;
	}
	sites[k].caller = caller;
	sites[k].calls++;
	sites[k].bytes += size;
	sites[k].sizes[memset_bucket(size)]++;
}

void *__wrap_memset(
	void *buffer,
	int c,
	size_t size)
{
	if (!memset_inside[0])
		memset_count(0, (uintptr_t)__builtin_return_address(0), size);
	return __real_memset(buffer, c, size);
}

void *__wrap_csmemset(
	void *buffer,
	long c,
	unsigned long size)
{
	void *result;

	memset_count(0, (uintptr_t)__builtin_return_address(0), size);
	memset_inside[0] = 1;
	result = __real_csmemset(buffer, c, size);
	memset_inside[0] = 0;
	return result;
}

void *__wrap_memcpy(
	void *destination,
	const void *source,
	size_t size)
{
	if (!memset_inside[1])
		memset_count(1, (uintptr_t)__builtin_return_address(0), size);
	return __real_memcpy(destination, source, size);
}

void *__wrap_csmemcpy(
	void *destination,
	const void *source,
	unsigned long size)
{
	void *result;

	memset_count(1, (uintptr_t)__builtin_return_address(0), size);
	memset_inside[1] = 1;
	result = __real_csmemcpy(destination, source, size);
	memset_inside[1] = 0;
	return result;
}

#endif
