/*
 * Derived from SH4ZAM (https://github.com/gyrovorbis/sh4zam).
 * Copyright (c) 2025, 2026 Falco Girgis and SH4ZAM Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/*
DC_SH4ZAM.C

EXPERIMENTAL (build.py --sh4zam; compiled only then): the game's maths
through SH4ZAM (dc_sh4zam.h; the log, the project log, "SH4ZAM, measured").

The thresholds are dreamcast/shzbench's measurements in Flycast: SH4ZAM's
memcpy is slower than newlib's under 64 bytes in the dynarec's timing and
under about 1 KB in the interpreter's (which counts instructions), and
copies byte by byte when source and destination differ in alignment by
other than a multiple of 4 (twice newlib's time); its memset8 wins from 256
bytes in both.
*/

#include "dc_sh4zam.h"

#include <stdint.h>
#include <string.h>

#include <sh4zam/shz_sh4zam.h>

#if defined(HALO_DC_MEMSET_MOVCA) || defined(HALO_DC_MEMSET_MOVCA_AB) || defined(HALO_DC_MEMSET_MOVCA_CHECK)
/* port: phase SW3's SW2 (build.py --memset-movca, or its A/B windows, DC_AB4 bit 17): a fill or a copy of 64 to 255
bytes, where newlib's loops (L_store_long_loop, L_al4both_loop: N98's operand-cache probe) read each destination line from
memory before they write all of it. The words are stored as newlib does, but a destination line written whole is
allocated by movca.l (not read) with its eighth word, and the rest of its words follow; a copy reads its source a line
ahead. The bytes written are the same: the head to a line, the whole lines, the tail by words and bytes. 256 bytes and
over are SH4ZAM's (its copy allocates by movca.l already; its fill does not, and stays: its 256-byte floor) */
#ifdef HALO_DC_MEMSET_MOVCA_CHECK
/* (--memset-movca-check: every fill and copy the routines take is compared with what the byte loops give, and counted:
"halo: movca check:" every 8192 calls) */
#include <stdio.h>
static unsigned long movca_calls, movca_bad;
static void movca_report(unsigned char const *where, size_t size, char const *what)
{
	movca_bad++;
	printf("halo: movca check: BAD %s at %p size %lu\n", what, (void const *)where, (unsigned long)size);
}
static void movca_tick(void)
{
	if (!(++movca_calls & 8191))
		printf("halo: movca check: calls %lu bad %lu\n", movca_calls, movca_bad);
}
#define MOVCA_ON 1
#elif defined(HALO_DC_MEMSET_MOVCA_AB)
extern unsigned int dc_ab_flags4;
#define MOVCA_ON ((dc_ab_flags4 & (1u << 17)) != 0)
#else
#define MOVCA_ON 1
#endif
#define MOVCA_MINIMUM 64

/* (the compiler's loop-to-call pass would turn these loops into the memset and memcpy that call them) */
#define NO_PATTERNS __attribute__((optimize("no-tree-loop-distribute-patterns")))

static NO_PATTERNS void fill_movca(
	unsigned char *buffer,
	uint32_t word,
	size_t size)
{
	uint32_t *words = (uint32_t *)buffer;
	size_t count = size >> 2;

	while (count && ((uintptr_t)words & 31))
	{
		*words++ = word;
		count--;
	}
	while (count >= 8)
	{
		register uint32_t first __asm__("r0") = word;

		__asm__ volatile("movca.l r0,@%0" : : "r"(words), "r"(first) : "memory");
		words[1] = word;
		words[2] = word;
		words[3] = word;
		words[4] = word;
		words[5] = word;
		words[6] = word;
		words[7] = word;
		words += 8;
		count -= 8;
	}
	while (count--)
		*words++ = word;
	buffer = (unsigned char *)words;
	for (size &= 3; size; size--)
		*buffer++ = (unsigned char)word;
}

static NO_PATTERNS void copy_movca(
	unsigned char *destination,
	unsigned char const *source,
	size_t size)
{
	uint32_t *to = (uint32_t *)destination;
	uint32_t const *from = (uint32_t const *)source;
	size_t count = size >> 2;

	while (count && ((uintptr_t)to & 31))
	{
		*to++ = *from++;
		count--;
	}
	while (count >= 8)
	{
		register uint32_t first __asm__("r0") = from[0];

		__builtin_prefetch(from + 8);
		__asm__ volatile("movca.l r0,@%0" : : "r"(to), "r"(first) : "memory");
		to[1] = from[1];
		to[2] = from[2];
		to[3] = from[3];
		to[4] = from[4];
		to[5] = from[5];
		to[6] = from[6];
		to[7] = from[7];
		to += 8;
		from += 8;
		count -= 8;
	}
	while (count--)
		*to++ = *from++;
	destination = (unsigned char *)to;
	source = (unsigned char const *)from;
	for (size &= 3; size; size--)
		*destination++ = *source++;
}

/* a copy of MOVCA_MINIMUM to 255 bytes: 0, when it is not this routine's (the switch off; the two ends not in step by a
multiple of 4, or not word aligned; overlapping); else 1, done */
int halo_dc_movca_copy(void *destination, const void *source, size_t size)
{
	uintptr_t d = (uintptr_t)destination, s = (uintptr_t)source;

	if (size < MOVCA_MINIMUM || size >= 256 || ((d | s) & 3) || (d < s + size && s < d + size) || !MOVCA_ON)
		return 0;
#ifdef HALO_DC_MEMSET_MOVCA_CHECK
	{
		unsigned char kept[256] __attribute__((aligned(4)));
		size_t at;

		memcpy(kept, source, size);
		copy_movca(destination, kept, size);
		for (at = 0; at < size; at++)
			if (((unsigned char *)destination)[at] != kept[at])
			{
				movca_report(destination, size, "copy");
				break;
			}
		movca_tick();
		return 1;
	}
#endif
	copy_movca(destination, source, size);
	return 1;
}
#endif

void halo_dc_sh4zam_matrix4x3_multiply(const float *a, const float *b, float *result)
{
	/* (the 3x4 assembly loads all of a, and each column of b before the
	result's column that could overlap it is stored) */
	shz_xmtrx_load_apply_store_3x4((shz_mat3x4_t *)result, (const shz_mat3x4_t *)a, (const shz_mat3x4_t *)b);
}

/* port: phase LTO (build.py --sh4zam-copy-threshold: the console's A/B of 64, 128 and 256) */
#ifndef HALO_DC_SH4ZAM_COPY_THRESHOLD
#define HALO_DC_SH4ZAM_COPY_THRESHOLD 256
#endif
#define MEMCPY_THRESHOLD HALO_DC_SH4ZAM_COPY_THRESHOLD
/* port: phase SHZ11 (build.py --sh4zam-memset-threshold: the console's A/B of 64, 128 and 256) */
#ifndef HALO_DC_SH4ZAM_MEMSET_THRESHOLD
#define HALO_DC_SH4ZAM_MEMSET_THRESHOLD 256
#endif
#define MEMSET_THRESHOLD HALO_DC_SH4ZAM_MEMSET_THRESHOLD

#if defined(HALO_DC_COPIES_SHZ_SMALL) || defined(HALO_DC_SW4_AB)
/* port: phase N134's MC (build.py --copies-shz-small, or --sw4-ab's window, DC_AB2 bit 18): csmemcpy's copies of 64 to
255 bytes by SH4ZAM's, where source and destination agree modulo 4 and do not overlap (the rule above): 1 done, 0 left
to the caller. The same bytes: SH4ZAM's copy is exact (dreamcast/shzbench, console: 393 ns against newlib's 475 at 64
bytes, 1667 against 2589 at 256) */
#ifdef HALO_DC_SW4_AB
#include "dc_bench.h"
#endif
int halo_dc_shz_copy_small(void *destination, const void *source, size_t size)
{
	uintptr_t d = (uintptr_t)destination, s = (uintptr_t)source;

#ifdef HALO_DC_SW4_AB
	if (!DC_AB2(DC_AB2_COPIES_SHZ_SMALL))
		return 0;
#endif
	if (((d ^ s) & 3) || (d < s + size && s < d + size))
		return 0;
	shz_memcpy(destination, source, size);
	return 1;
}
#endif

void *halo_dc_sh4zam_memcpy(void *destination, const void *source, size_t size)
{
	uintptr_t d = (uintptr_t)destination, s = (uintptr_t)source;

	/* (an overlapping copy, which memcpy doesn't promise, is newlib's as
	before: SH4ZAM's copies in another order) */
	if (size < MEMCPY_THRESHOLD || ((d ^ s) & 3) || (d < s + size && s < d + size))
		return memcpy(destination, source, size);
	return shz_memcpy(destination, source, size);
}

void *halo_dc_sh4zam_memset(void *buffer, int value, size_t size)
{
	unsigned char *b = buffer;
	size_t head = (8 - ((uintptr_t)b & 7)) & 7;
	uint32_t word = (uint8_t)value * 0x01010101u;
	size_t middle;

	if (size < MEMSET_THRESHOLD)
	{
#if defined(HALO_DC_MEMSET_MOVCA) || defined(HALO_DC_MEMSET_MOVCA_AB) || defined(HALO_DC_MEMSET_MOVCA_CHECK)
		if (size >= MOVCA_MINIMUM && !((uintptr_t)buffer & 3) && MOVCA_ON)
		{
			fill_movca(buffer, word, size);
#ifdef HALO_DC_MEMSET_MOVCA_CHECK
			{
				size_t at;

				for (at = 0; at < size; at++)
					if (((unsigned char *)buffer)[at] != (unsigned char)value)
					{
						movca_report(buffer, size, "fill");
						break;
					}
				movca_tick();
			}
#endif
			return buffer;
		}
#endif
		return memset(buffer, value, size);
	}
	if (head)
	{
		memset(b, value, head);
		b += head;
		size -= head;
	}
	middle = size & ~(size_t)7;
	shz_memset8(b, ((uint64_t)word << 32) | word, middle);
	if (size - middle)
		memset(b + middle, value, size - middle);
	return buffer;
}
