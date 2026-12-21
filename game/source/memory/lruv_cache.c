/*
LRUV_CACHE.C

symbols in this file:
0010CCA0 0020:
	_lruv_allocation_size (0000)
0010CCC0 0050:
	_lruv_update_function_pointers (0000)
0010CD10 0040:
	_lruv_has_locked_proc (0000)
0010CD50 0020:
	_lruv_cache_bytes_to_pages (0000)
0010CD70 0230:
	_lruv_cache_verify (0000)
0010CFA0 0110:
	_lruv_initialize (0000)
0010D0B0 0040:
	_lruv_delete (0000)
0010D0F0 0020:
	_lruv_idle (0000)
0010D110 00e0:
	_lruv_block_delete (0000)
0010D1F0 0030:
	_lruv_block_touch (0000)
0010D220 0030:
	_lruv_block_get_address (0000)
0010D250 0030:
	_lruv_block_touched (0000)
0010D280 00a0:
	_lruv_cache_get_page_usage (0000)
0010D320 0090:
	_lruv_resize (0000)
0010D3B0 01d0:
	_lruv_debug_to_file (0000)
0010D580 0060:
	_lruv_new (0000)
0010D5E0 0050:
	_lruv_flush (0000)
0010D630 0520:
	_lruv_block_new (0000)
0027DFC0 0023:
	??_C@_0CD@NCBKDBJP@c?3?2halo?2SOURCE?2memory?2lruv_cache@ (0000)
0027DFE8 0048:
	??_C@_0EI@HEIFIJJL@block?9?$DOfirst_page_index?$CLblock?9?$DOp@ (0000)
0027E030 0035:
	??_C@_0DF@MDNEJLAH@next_block?9?$DOfirst_page_index?$DOblo@ (0000)
0027E068 002e:
	??_C@_0CO@LEEGCGLF@next_block?9?$DOprevious_block_index@ (0000)
0027E098 0025:
	??_C@_0CF@NBCPOKGO@cache?9?$DOlast_block_index?$DN?$DNblock_i@ (0000)
0027E0C0 0055:
	??_C@_0FF@HOIJOPMD@previous_block?9?$DOfirst_page_index@ (0000)
0027E118 0039:
	??_C@_0DJ@EDMBFAJL@previous_block?9?$DOfirst_page_index@ (0000)
0027E154 002e:
	??_C@_0CO@DBDNOGDK@previous_block?9?$DOnext_block_index@ (0000)
0027E184 0026:
	??_C@_0CG@BJMLDEPL@cache?9?$DOfirst_block_index?$DN?$DNblock_@ (0000)
0027E1AC 0027:
	??_C@_0CH@NAJJPKBF@cache?9?$DOsignature?$DN?$DNLRUV_CACHE_SIG@ (0000)
0027E1D4 0016:
	??_C@_0BG@DHPHNPNL@maximum_block_count?$DO0?$AA@ (0000)
0027E1EC 002e:
	??_C@_0CO@MICADOHD@page_size_bits?$DO0?5?$CG?$CG?5page_size_bi@ (0000)
0027E21C 000d:
	??_C@_0N@FBNLCABO@page_count?$DO0?$AA@ (0000)
0027E22C 0011:
	??_C@_0BB@KFLMCPF@new_page_count?$DO0?$AA@ (0000)
0027E240 0010:
	??_C@_0BA@DBGNJGAO@?$CFs?5?$CF?55d?$CF?55d?5?$CFs?6?$AA@ (0000)
0027E250 0002:
	??_C@_01OCOKONAJ@L?$AA@ (0000)
0027E258 006f:
	??_C@_0GP@KEGBJJID@?6?$CD?$CFd?5pages?0?5each?5?$CD?$CFd?5bytes?6?$CD?$CFd?5b@ (0000)
0027E2C8 0031:
	??_C@_0DB@MNKBOABM@?$CFs?5?$CIv1?3?5only?5blocks?5used?5this?5fr@ (0000)
0027E2FC 0003:
	??_C@_02CHHAKFFB@w?$CL?$AA@ (0000)
0027E300 0027:
	??_C@_0CH@CKDODDDO@next_block?9?$DOprevious_block_index@ (0000)
0027E328 001e:
	??_C@_0BO@JHCOBGKL@cache?9?$DOlast_block_index?$DN?$DNNONE?$AA@ (0000)
0027E348 0054:
	??_C@_0FE@PMNMONNB@?$CBcache?9?$DOlocked_block_proc?5?$HM?$HM?5?$CBca@ (0000)
0027E39C 0039:
	??_C@_0DJ@OEGLJEMH@lruv_cache_block_get?$CIcache?0?5olde@ (0000)
0027E3D8 0047:
	??_C@_0EH@JOOPPGKG@?$CBcache?9?$DOlocked_block_proc?5?$HM?$HM?5?$CBca@ (0000)
0027E420 001c:
	??_C@_0BM@BFNMIBPB@hole_read_index?$DN?$DNhole_index?$AA@ (0000)
0027E43C 0015:
	??_C@_0BF@OEOIEJGL@desired_page_count?$DO0?$AA@ (0000)
*/

/* ---------- headers */

#include "cseries/cseries.h"
#include "memory/data.h"
#include "memory/lruv_cache.h"
/* port: (phase VC's lever D, build.py --lruv-verify-lean and --lruv-verify-lean-ab; an internal note)
lruv_cache_verify's walk over every block, an assert-only check the Xbox's release build compiled out, which the port's
lean asserts keep: each lruv_block_new and lruv_block_delete ran it (9.4% of a frame with two Warthogs driving, the sound
cache's loads and the decals). Its signature and data array checks stay */
#if defined(HALO_DC_LRUV_VERIFY_LEAN_AB)
#include "dc_bench.h"
#define LRUV_VERIFY_WALK (DC_AB5(DC_AB5_LRUV_VERIFY_LEAN) == 0)
#elif defined(HALO_DC_LRUV_VERIFY_LEAN)
#define LRUV_VERIFY_WALK 0
#else
#define LRUV_VERIFY_WALK 1
#endif

/* ---------- constants */

enum
{
	LRUV_CACHE_SIGNATURE = 'weee',
	MAXIMUM_LRUV_CACHE_HOLES = 256
};

/* ---------- macros */

#define NEXT_HOLE_INDEX(index) \
	((index)==MAXIMUM_LRUV_CACHE_HOLES-1 ? 0 : (index)+1)

#define lruv_cache_block_get(cache, block_index) \
	((struct lruv_cache_block *)datum_get((cache)->blocks, (block_index)))

/* ---------- structures */

struct lruv_cache_hole
{
	long block_index;
	unsigned long last_used_tick;
	long first_page_index;
	long page_count;
};

#ifdef HALO_DC_LRUV_GAPS
/* port: (phase DH's LRV, build.py --lruv-gaps; an internal note) the decal vertex cache's free spans kept
sorted by page, so lruv_block_new finds the hole without walking every block. Every block's last_used_tick is at least 1 (the
cache starts at tick 1), a free span's is 0: the walk's best hole, when a free span holds the block, is the smallest such span,
the first in page order on a tie (the walk's strict test), whose preceding block is the hole's block_index: the same placement.
No fitting span (or the block table full, or a block wider than the hole ring): the walk, as before. The index lives in game
state memory (it reverts with the cache); it is the one cache's (game_state_lruv_cache_new's caller enables it) */
struct lruv_gap
{
	long first_page_index;
	long page_count;
	long previous_block_index;
};

struct lruv_gap_index
{
	long count;
	long capacity;
	struct lruv_gap gaps[1];
};

static struct lruv_cache *lruv_gap_cache = NULL;
static struct lruv_gap_index *lruv_gaps = NULL;
#ifdef HALO_DC_LRUV_GAPS_CHECK
static unsigned long lruv_gap_check[4]; /* allocations, from a free span, differing, index differing */
#endif

long lruv_gap_index_allocation_size(
	long maximum_gap_count)
{
	return sizeof(struct lruv_gap_index) + (maximum_gap_count - 1) * sizeof(struct lruv_gap);
}

static void lruv_gaps_add(
	long first_page_index,
	long page_count,
	long previous_block_index)
{
	struct lruv_gap *gap;

	if (lruv_gaps->count == lruv_gaps->capacity)
	{
		lruv_gaps = NULL; /* (more spans than the index holds: the walk, for this cache's life) */
		return;
	}
	gap = &lruv_gaps->gaps[lruv_gaps->count++];
	gap->first_page_index = first_page_index;
	gap->page_count = page_count;
	gap->previous_block_index = previous_block_index;
}

/* the index made from the blocks' list (in page order, so the spans come in page order) */
static void lruv_gaps_rebuild(
	struct lruv_cache *cache)
{
	long page_index = 0, previous_block_index = NONE, block_index = cache->first_block_index;

	lruv_gaps->count = 0;
	while (block_index != NONE && lruv_gaps)
	{
		struct lruv_cache_block *block = datum_get(cache->blocks, block_index);

		if (block->first_page_index > page_index)
			lruv_gaps_add(page_index, block->first_page_index - page_index, previous_block_index);
		page_index = block->first_page_index + block->page_count;
		previous_block_index = block_index;
		block_index = block->next_block_index;
	}
	if (lruv_gaps && page_index < cache->page_count)
		lruv_gaps_add(page_index, cache->page_count - page_index, previous_block_index);
}

void lruv_gap_index_enable(
	struct lruv_cache *cache,
	void *memory,
	long maximum_gap_count)
{
	lruv_gaps = (struct lruv_gap_index *)memory;
	lruv_gap_cache = cache;
	lruv_gaps->capacity = maximum_gap_count;
	lruv_gaps_rebuild(cache);
}

/* a block about to be unlinked: its pages and the free spans either side of it become one span */
static void lruv_gaps_block_deleted(
	struct lruv_cache *cache,
	struct lruv_cache_block *block)
{
	long start = block->first_page_index, end = start + block->page_count, first = start, last = end;
	long before = NONE, after = NONE, k;

	for (k = 0; k < lruv_gaps->count; k++)
	{
		struct lruv_gap *gap = &lruv_gaps->gaps[k];

		if (gap->first_page_index + gap->page_count == start)
			before = k;
		else if (gap->first_page_index == end)
		{
			after = k;
			break;
		}
		else if (gap->first_page_index > end)
			break;
	}
	if (before != NONE)
		first = lruv_gaps->gaps[before].first_page_index;
	if (after != NONE)
		last = lruv_gaps->gaps[after].first_page_index + lruv_gaps->gaps[after].page_count;
	if (before != NONE || after != NONE)
	{
		struct lruv_gap *gap = &lruv_gaps->gaps[before != NONE ? before : after];

		gap->first_page_index = first;
		gap->page_count = last - first;
		gap->previous_block_index = block->previous_block_index;
		if (before != NONE && after != NONE)
		{
			for (k = after + 1; k < lruv_gaps->count; k++)
				lruv_gaps->gaps[k - 1] = lruv_gaps->gaps[k];
			lruv_gaps->count--;
		}
	}
	else
	{
		/* (new span, in page order) */
		for (k = 0; k < lruv_gaps->count && lruv_gaps->gaps[k].first_page_index < start; k++)
			;
		if (lruv_gaps->count == lruv_gaps->capacity)
		{
			lruv_gaps = NULL;
			return;
		}
		{
			long j;

			for (j = lruv_gaps->count; j > k; j--)
				lruv_gaps->gaps[j] = lruv_gaps->gaps[j - 1];
			lruv_gaps->count++;
		}
		lruv_gaps->gaps[k].first_page_index = first;
		lruv_gaps->gaps[k].page_count = last - first;
		lruv_gaps->gaps[k].previous_block_index = block->previous_block_index;
	}
}

/* a block placed at [first, first + count): its span split */
static void lruv_gaps_block_placed(
	struct lruv_cache *cache,
	long first_page_index,
	long page_count,
	long block_index)
{
	long k, j;

	for (k = 0; k < lruv_gaps->count; k++)
	{
		struct lruv_gap *gap = &lruv_gaps->gaps[k];

		if (first_page_index >= gap->first_page_index &&
			first_page_index + page_count <= gap->first_page_index + gap->page_count)
		{
			long right_first = first_page_index + page_count, right_count = gap->first_page_index + gap->page_count - right_first;
			long left_count = first_page_index - gap->first_page_index;

			if (left_count > 0)
			{
				gap->page_count = left_count;
				if (right_count > 0)
				{
					if (lruv_gaps->count == lruv_gaps->capacity)
					{
						lruv_gaps = NULL;
						return;
					}
					for (j = lruv_gaps->count; j > k + 1; j--)
						lruv_gaps->gaps[j] = lruv_gaps->gaps[j - 1];
					lruv_gaps->count++;
					lruv_gaps->gaps[k + 1].first_page_index = right_first;
					lruv_gaps->gaps[k + 1].page_count = right_count;
					lruv_gaps->gaps[k + 1].previous_block_index = block_index;
				}
			}
			else if (right_count > 0)
			{
				gap->first_page_index = right_first;
				gap->page_count = right_count;
				gap->previous_block_index = block_index;
			}
			else
			{
				for (j = k + 1; j < lruv_gaps->count; j++)
					lruv_gaps->gaps[j - 1] = lruv_gaps->gaps[j];
				lruv_gaps->count--;
			}
			return;
		}
	}
	lruv_gaps_rebuild(cache); /* (not found: the index made again) */
}

/* the smallest free span of desired pages or more, the first in page order of those: the walk's hole */
static boolean lruv_gaps_pick(
	long desired_page_count,
	struct lruv_cache_hole *hole)
{
	struct lruv_gap const *best = NULL;
	long k;

	for (k = 0; k < lruv_gaps->count; k++)
	{
		struct lruv_gap const *gap = &lruv_gaps->gaps[k];

		if (gap->page_count >= desired_page_count && (!best || gap->page_count < best->page_count))
			best = gap;
	}
	if (!best)
		return FALSE;
	hole->block_index = best->previous_block_index;
	hole->last_used_tick = 0;
	hole->first_page_index = best->first_page_index;
	hole->page_count = best->page_count;
	return TRUE;
}
#endif

/* ---------- prototypes */

static void lruv_cache_verify(
	struct lruv_cache *cache,
	boolean verify_blocks);

static long lruv_cache_bytes_to_pages(
	struct lruv_cache *cache,
	long size);

/* ---------- globals */

/* ---------- public code */

long lruv_allocation_size(
	long maximum_block_count)
{
	return sizeof(struct lruv_cache) + data_allocation_size(
		(short)maximum_block_count,
		sizeof(struct lruv_cache_block));
}

void lruv_update_function_pointers(
	struct lruv_cache *cache,
	lruv_delete_block_proc delete_block_proc,
	lruv_locked_block_proc locked_block_proc)
{
	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 148, cache);

	cache->delete_block_proc = delete_block_proc;
	cache->locked_block_proc = locked_block_proc;

	return;
}

boolean lruv_has_locked_proc(
	struct lruv_cache *cache)
{
	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 631, cache);

	return cache->locked_block_proc != NULL;
}

void lruv_initialize(
	struct lruv_cache *cache,
	const char *name,
	long page_count,
	long page_size_bits,
	long maximum_block_count,
	lruv_delete_block_proc delete_block_proc,
	lruv_locked_block_proc locked_block_proc)
{
	struct data_array *blocks = (struct data_array *)(cache + 1);

	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 109, name);
	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 110, page_count>0);
	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 111, page_size_bits>0 && page_size_bits<SHORT_BITS);
	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 112, maximum_block_count>0);

	data_initialize(
		blocks,
		name,
		(short)maximum_block_count,
		sizeof(struct lruv_cache_block));
	data_make_valid(blocks);
	csmemset(cache, 0, sizeof(*cache));
	csstrncpy(cache->name, name, NUMBEROF(cache->name) - 1);

	cache->delete_block_proc = delete_block_proc;
	cache->locked_block_proc = locked_block_proc;
	cache->page_count = page_count;
	cache->page_size_bits = page_size_bits;
	cache->blocks = blocks;
	cache->signature = LRUV_CACHE_SIGNATURE;
	cache->first_block_index = NONE;
	cache->last_block_index = NONE;
	cache->tick = 1;
#ifdef HALO_DC_LRUV_GAPS
	if (cache == lruv_gap_cache)
	{
		lruv_gaps = NULL;
		lruv_gap_cache = NULL;
	}
#endif

	lruv_cache_verify(cache, TRUE);

	return;
}

void lruv_delete(
	struct lruv_cache *cache)
{
	lruv_cache_verify(cache, TRUE);
#ifdef HALO_DC_LRUV_GAPS
	if (cache == lruv_gap_cache)
	{
		lruv_gaps = NULL;
		lruv_gap_cache = NULL;
	}
#endif
	data_dispose(cache->blocks);
	csmemset(cache, 0, sizeof(*cache));
	match_free("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 163, cache);

	return;
}

void lruv_idle(
	struct lruv_cache *cache)
{
	lruv_cache_verify(cache, FALSE);
	cache->tick++;

	return;
}

void lruv_block_delete(
	struct lruv_cache *cache,
	long block_index)
{
	struct lruv_cache_block *block;
	struct lruv_cache_block *next_block;
	struct lruv_cache_block *previous_block;

	block = datum_get(cache->blocks, block_index);
	lruv_cache_verify(cache, TRUE);

	if (cache->delete_block_proc)
		cache->delete_block_proc(block_index);
#ifdef HALO_DC_LRUV_GAPS
	if (lruv_gaps && cache == lruv_gap_cache)
		lruv_gaps_block_deleted(cache, block);
#endif

	if (block->previous_block_index != NONE)
	{
		previous_block = datum_get(cache->blocks, block->previous_block_index);
		previous_block->next_block_index = block->next_block_index;
	}
	else
	{
		match_assert(
			"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
			488,
			cache->first_block_index==block_index);
		cache->first_block_index = block->next_block_index;
	}

	if (block->next_block_index != NONE)
	{
		next_block = datum_get(cache->blocks, block->next_block_index);
		next_block->previous_block_index = block->previous_block_index;
	}
	else
	{
		match_assert(
			"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
			501,
			cache->last_block_index==block_index);
		cache->last_block_index = block->previous_block_index;
	}

	datum_delete(cache->blocks, block_index);
	lruv_cache_verify(cache, TRUE);

	return;
}

void lruv_block_touch(
	struct lruv_cache *cache,
	long block_index)
{
	struct lruv_cache_block *block;

	lruv_cache_verify(cache, FALSE);
	block = datum_get(cache->blocks, block_index);
	block->last_used_tick = cache->tick;

	return;
}

void *lruv_block_get_address(
	struct lruv_cache *cache,
	long block_index)
{
	struct lruv_cache_block *block;

	lruv_cache_verify(cache, FALSE);
	block = datum_get(cache->blocks, block_index);

	return (void *)(block->first_page_index << cache->page_size_bits);
}

boolean lruv_block_touched(
	struct lruv_cache *cache,
	long block_index)
{
	struct lruv_cache_block *block;

	lruv_cache_verify(cache, FALSE);
	block = datum_get(cache->blocks, block_index);

	return block->last_used_tick == cache->tick;
}

void lruv_cache_get_page_usage(
	struct lruv_cache *cache,
	byte *page_usage)
{
	struct data_iterator iterator;
	struct lruv_cache_block *block;
	byte usage;

	lruv_cache_verify(cache, TRUE);
	csmemset(page_usage, 0, cache->page_count);

	data_iterator_new(&iterator, cache->blocks);
	while ((block = data_iterator_next(&iterator)) != NULL)
	{
		usage = 1;
		if (cache->locked_block_proc && cache->locked_block_proc(iterator.datum_index))
			usage |= 8;
		if (block->last_used_tick == cache->tick)
			usage |= 2;
		if ((unsigned long)(block->last_used_tick + 30) < (unsigned long)cache->tick)
			usage |= 4;

		csmemset(
			page_usage + block->first_page_index,
			usage,
			block->page_count);
	}

	return;
}

void lruv_resize(
	struct lruv_cache *cache,
	long new_page_count)
{
	struct data_iterator iterator;
	struct lruv_cache_block *block;

	match_assert(
		"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
		603,
		new_page_count>0);
	lruv_cache_verify(cache, TRUE);

	data_iterator_new(&iterator, cache->blocks);
	while ((block = data_iterator_next(&iterator)) != NULL)
	{
		if (block->first_page_index + block->page_count > new_page_count)
			lruv_block_delete(cache, iterator.datum_index);
	}

	cache->page_count = new_page_count;
#ifdef HALO_DC_LRUV_GAPS
	if (lruv_gaps && cache == lruv_gap_cache)
		lruv_gaps_rebuild(cache);
#endif

	return;
}

void lruv_debug_to_file(
	const char *path,
	const char *allocation_name,
	long allocation_size,
	struct lruv_cache *cache,
	lruv_debug_header_proc header_proc,
	lruv_debug_block_name_proc block_name_proc)
{
	FILE *stream;
	struct lruv_cache_block *block;
	long page_size;
	long allocation_page_count;
	long page_index;
	long block_index;
	long page_count;
	unsigned long age;
	boolean locked;
	const char *block_name;

	lruv_cache_verify(cache, TRUE);
	stream = fopen(path, "w+");
	if (stream)
	{
		fprintf(
			stream,
			"%s (v1: only blocks used this frame are locked)\n",
			cache->name);
		header_proc(stream);

		page_size = 1 << cache->page_size_bits;
		allocation_page_count = lruv_cache_bytes_to_pages(cache, allocation_size);

		fprintf(
			stream,
			"\n#%d pages, each #%d bytes\n"
			"#%d blocks at frame index #%d\n"
			"failed allocation of \"%s\" was #%d bytes (#%d pages)\n\n",
			cache->page_count,
			page_size,
			cache->blocks->actual_count,
			cache->tick,
			allocation_name,
			allocation_size,
			allocation_page_count);

		block_index = cache->first_block_index;
		page_index = 0;
		while (page_index < cache->page_count)
		{
			age = 0;
			locked = FALSE;
			block_name = NULL;
			if (block_index == NONE)
			{
				page_count = cache->page_count - page_index;
				page_index = cache->page_count;
			}
			else
			{
				block = datum_get(cache->blocks, block_index);
				if (page_index == block->first_page_index)
				{
					age = cache->tick - block->last_used_tick;
					page_count = block->page_count;
					locked = cache->locked_block_proc &&
						cache->locked_block_proc(block_index);
					if ((unsigned long)(block->last_used_tick + 1) >=
						(unsigned long)cache->tick)
					{
						locked = TRUE;
					}

					page_index = block->first_page_index + block->page_count;
					block_name = block_name_proc(block_index);
					block_index = block->next_block_index;
				}
				else
				{
					page_count = block->first_page_index - page_index;
					match_assert(
						"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
						716,
						page_count>0);
					page_index = block->first_page_index;
				}
			}

			fprintf(
				stream,
				"%s % 5d% 5d %s\n",
				locked ? "L" : " ",
				page_count,
				MIN(9999, age),
				block_name ? block_name : "");
		}

		fprintf(stream, "\n");
		fclose(stream);
	}

	return;
}

struct lruv_cache *lruv_new(
	const char *name,
	long page_count,
	long page_size_bits,
	long maximum_block_count,
	lruv_delete_block_proc delete_block_proc,
	lruv_locked_block_proc locked_block_proc)
{
	struct lruv_cache *cache = match_malloc(
		"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
		82,
		lruv_allocation_size(maximum_block_count));

	if (cache)
	{
		lruv_initialize(
			cache,
			name,
			page_count,
			page_size_bits,
			maximum_block_count,
			delete_block_proc,
			locked_block_proc);
	}

	return cache;
}

void lruv_flush(
	struct lruv_cache *cache)
{
	struct data_iterator iterator;

	lruv_cache_verify(cache, TRUE);
	data_iterator_new(&iterator, cache->blocks);
	while (data_iterator_next(&iterator))
		lruv_block_delete(cache, iterator.datum_index);

	return;
}

long lruv_block_new(
	struct lruv_cache *cache,
	long size)
{
	struct lruv_cache_hole holes[MAXIMUM_LRUV_CACHE_HOLES];
	struct lruv_cache_hole best_hole;
	struct data_iterator iterator;
	struct lruv_cache_block *block;
	struct lruv_cache_block *next_block;
	struct lruv_cache_block *new_block;
	struct lruv_cache_hole *hole;
	short hole_index;
	short hole_read_index;
	short hole_write_index;
	long desired_page_count;
	long page_index;
	long block_index;
	long pending_block_index;
	long page_count;
	unsigned long last_used_tick;
	boolean locked;
	long oldest_unlocked_block_index;
	unsigned long oldest_unlocked_tick;
	boolean found_hole;
	long new_block_index;
#ifdef HALO_DC_LRUV_GAPS
	boolean from_gaps = FALSE;
	struct lruv_cache_hole gap_hole;
#endif
#define index datum_index

	desired_page_count = lruv_cache_bytes_to_pages(cache, size);
	found_hole = FALSE;
	new_block_index = NONE;
	oldest_unlocked_block_index = NONE;
	match_assert(
		"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
		225,
		desired_page_count>0);

#ifdef HALO_DC_LRUV_GAPS
	/* (see the gap index above: a free span that holds the block is the walk's best hole when the block table has room) */
	if (lruv_gaps && cache == lruv_gap_cache && desired_page_count < MAXIMUM_LRUV_CACHE_HOLES - 1 &&
		cache->blocks->actual_count < cache->blocks->maximum_count)
		from_gaps = lruv_gaps_pick(desired_page_count, &gap_hole);
#ifndef HALO_DC_LRUV_GAPS_CHECK
	if (from_gaps)
	{
		best_hole = gap_hole;
		found_hole = TRUE;
	}
#endif
#endif

	hole_read_index = 0;
	hole_write_index = 0;
	pending_block_index = NONE;
	page_index = 0;
	block_index = cache->first_block_index;

#if defined(HALO_DC_LRUV_GAPS) && !defined(HALO_DC_LRUV_GAPS_CHECK)
	if (from_gaps)
		page_index = cache->page_count; /* (the walk left out) */
#endif
	while (page_index < cache->page_count)
	{
		locked = FALSE;

		if (NEXT_HOLE_INDEX(hole_write_index) != hole_read_index)
		{
			hole = &holes[hole_write_index];
			hole->block_index = pending_block_index;
			hole->first_page_index = page_index;
			hole->last_used_tick = 0;
			hole->page_count = 0;
			hole_write_index = NEXT_HOLE_INDEX(hole_write_index);
		}

		if (block_index == NONE)
		{
			last_used_tick = 0;
			page_count = cache->page_count - page_index;
			page_index = cache->page_count;
		}
		else
		{
			block = datum_get(cache->blocks, block_index);
			if (page_index == block->first_page_index)
			{
				last_used_tick = block->last_used_tick;
				page_count = block->page_count;
				locked = cache->locked_block_proc &&
					cache->locked_block_proc(block_index);
				if ((unsigned long)block->last_used_tick == (unsigned long)cache->tick)
					locked = TRUE;
				else if (!locked &&
					(oldest_unlocked_block_index == NONE ||
					(unsigned long)block->last_used_tick < oldest_unlocked_tick))
				{
					oldest_unlocked_block_index = block_index;
					oldest_unlocked_tick = block->last_used_tick;
				}

				page_index = block->first_page_index + block->page_count;
				pending_block_index = block_index;
				block_index = block->next_block_index;
			}
			else
			{
				last_used_tick = 0;
				page_count = block->first_page_index - page_index;
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					311,
					page_count>0);
				page_index = block->first_page_index;
			}
		}

		if (locked)
			hole_read_index = hole_write_index;
		else
		{
			hole_index = hole_read_index;
			while (hole_index != hole_write_index)
			{
				hole = &holes[hole_index];
				if (last_used_tick > hole->last_used_tick)
					hole->last_used_tick = last_used_tick;
				hole->page_count += page_count;
				if (hole->page_count >= desired_page_count)
				{
					if (!found_hole ||
						hole->last_used_tick < best_hole.last_used_tick ||
						(hole->last_used_tick == best_hole.last_used_tick &&
						 hole->page_count < best_hole.page_count))
					{
						best_hole = *hole;
						found_hole = TRUE;
					}

					match_assert(
						"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
						351,
						hole_read_index==hole_index);
					hole_read_index = NEXT_HOLE_INDEX(hole_read_index);
				}

				hole_index = NEXT_HOLE_INDEX(hole_index);
			}
		}
	}

#ifdef HALO_DC_LRUV_GAPS_CHECK
	if (lruv_gaps && cache == lruv_gap_cache)
	{
		lruv_gap_check[0]++;
		if (from_gaps)
		{
			lruv_gap_check[1]++;
			if (!found_hole || best_hole.first_page_index != gap_hole.first_page_index ||
				best_hole.block_index != gap_hole.block_index || best_hole.page_count != gap_hole.page_count)
				lruv_gap_check[2]++;
		}
		{
			/* (the index against one made from the list) */
			static struct lruv_gap_index *scratch;
			struct lruv_gap_index *live = lruv_gaps;
			long k, differing = 0;

			if (!scratch)
				scratch = (struct lruv_gap_index *)match_malloc("lruv gap check", 0,
					lruv_gap_index_allocation_size(live->capacity));
			scratch->capacity = live->capacity;
			lruv_gaps = scratch;
			lruv_gaps_rebuild(cache);
			if (lruv_gaps != scratch || scratch->count != live->count)
				differing = 1;
			else
				for (k = 0; k < live->count; k++)
					if (live->gaps[k].first_page_index != scratch->gaps[k].first_page_index ||
						live->gaps[k].page_count != scratch->gaps[k].page_count ||
						live->gaps[k].previous_block_index != scratch->gaps[k].previous_block_index)
						differing = 1;
			lruv_gaps = live;
			lruv_gap_check[3] += differing;
		}
		if (lruv_gap_check[0] % 256 == 0)
			printf("halo: lruv gaps check: %lu allocations, %lu from a free span, %lu differing; index differing %lu\n",
				lruv_gap_check[0], lruv_gap_check[1], lruv_gap_check[2], lruv_gap_check[3]);
	}
#endif
	if (found_hole)
	{
#if defined(HALO_DC_LRUV_GAPS) && !defined(HALO_DC_LRUV_GAPS_CHECK)
		if (!from_gaps)
#endif
		{
		data_iterator_new(&iterator, cache->blocks);
		while ((block = data_iterator_next(&iterator)) != NULL)
		{
			if (block->first_page_index < best_hole.first_page_index + desired_page_count &&
				block->first_page_index + block->page_count > best_hole.first_page_index)
			{
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					375,
					!cache->locked_block_proc || !cache->locked_block_proc(iterator.index));
				lruv_block_delete(cache, iterator.datum_index);
			}
		}

		if (cache->blocks->actual_count == cache->blocks->maximum_count &&
			oldest_unlocked_block_index != NONE)
		{
			if (best_hole.block_index == oldest_unlocked_block_index)
			{
				block = datum_get(cache->blocks, oldest_unlocked_block_index);
				best_hole.block_index = block->previous_block_index;
			}
			match_assert(
				"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
				392,
				lruv_cache_block_get(cache, oldest_unlocked_block_index));
			match_assert(
				"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
				393,
				!cache->locked_block_proc || !cache->locked_block_proc(oldest_unlocked_block_index));
			lruv_block_delete(cache, oldest_unlocked_block_index);
		}
		}

		new_block_index = datum_new(cache->blocks);
		if (new_block_index != NONE)
		{
			new_block = datum_get(cache->blocks, new_block_index);
			if (best_hole.block_index == NONE)
			{
				if (cache->first_block_index == NONE)
				{
					match_assert(
						"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
						408,
						cache->last_block_index==NONE);
					new_block->previous_block_index = NONE;
					cache->last_block_index = new_block_index;
				}
				else
				{
					next_block = datum_get(cache->blocks, cache->first_block_index);
					match_assert(
						"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
						416,
						next_block->previous_block_index==NONE);
					new_block->previous_block_index = NONE;
					next_block->previous_block_index = new_block_index;
				}
			}
			else
			{
				block = datum_get(cache->blocks, best_hole.block_index);
				if (block->next_block_index == NONE)
				{
					new_block->previous_block_index = cache->last_block_index;
					cache->last_block_index = new_block_index;
				}
				else
				{
					next_block = datum_get(cache->blocks, block->next_block_index);
					new_block->previous_block_index = next_block->previous_block_index;
					next_block->previous_block_index = new_block_index;
				}
			}

			if (best_hole.block_index == NONE)
			{
				new_block->next_block_index = cache->first_block_index;
				cache->first_block_index = new_block_index;
			}
			else
			{
				block = datum_get(cache->blocks, best_hole.block_index);
				new_block->next_block_index = block->next_block_index;
				block->next_block_index = new_block_index;
			}

			new_block->first_page_index = best_hole.first_page_index;
			new_block->page_count = desired_page_count;
			new_block->last_used_tick = cache->tick;
#ifdef HALO_DC_LRUV_GAPS
			if (lruv_gaps && cache == lruv_gap_cache)
				lruv_gaps_block_placed(cache, best_hole.first_page_index, desired_page_count, new_block_index);
#endif
			lruv_cache_verify(cache, TRUE);
		}
	}

	return new_block_index;
#undef index
}

/* ---------- private code */

static long lruv_cache_bytes_to_pages(
	struct lruv_cache *cache,
	long size)
{
	long page_count;
	long page_size;

	page_size = 1 << cache->page_size_bits;
	page_count = size >> cache->page_size_bits;
	if (size & (page_size - 1))
		page_count++;

	return page_count;
}

static void lruv_cache_verify(
	struct lruv_cache *cache,
	boolean verify_blocks)
{
	long block_index;
	struct lruv_cache_block *block;
	struct lruv_cache_block *next_block;
	struct lruv_cache_block *previous_block;

	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 754, cache);
	match_assert("c:\\halo\\SOURCE\\memory\\lruv_cache.c", 755, cache->signature==LRUV_CACHE_SIGNATURE);
	data_verify(cache->blocks);

	if (verify_blocks && LRUV_VERIFY_WALK) /* port: (phase VC's lever D, above) */
	{
		block_index = cache->first_block_index;
		while (block_index != NONE)
		{
			block = datum_get(cache->blocks, block_index);
			if (block->previous_block_index == NONE)
			{
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					770,
					cache->first_block_index==block_index);
			}
			else
			{
				previous_block = datum_get(cache->blocks, block->previous_block_index);
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					776,
					previous_block->next_block_index==block_index);
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					777,
					previous_block->first_page_index<block->first_page_index);
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					778,
					previous_block->first_page_index+previous_block->page_count<=block->first_page_index);
			}

			if (block->next_block_index == NONE)
			{
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					784,
					cache->last_block_index==block_index);
			}
			else
			{
				next_block = datum_get(cache->blocks, block->next_block_index);
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					790,
					next_block->previous_block_index==block_index);
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					791,
					next_block->first_page_index>block->first_page_index);
				match_assert(
					"c:\\halo\\SOURCE\\memory\\lruv_cache.c",
					792,
					block->first_page_index+block->page_count<=next_block->first_page_index);
			}

			block_index = block->next_block_index;
		}
	}

	return;
}
