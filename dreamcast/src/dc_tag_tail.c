/*
DC_TAG_TAIL.C

Phase TB (an internal note, sections 3 and 6; build.py --tag-tail-arena): the tag cache's unused room
as an arena for the map's own heap blocks.

The trimmed tag data sits at the tag cache's base and each structure BSP at its top (convert_map/plugins/trim.py);
nothing reads or writes the room between them while the map is played (TK's watch: 0 bytes over a fight and a hosted
game). scenario_tags_load opens the arena over [the tag data's end, the lowest BSP base) once the tags are read and
checked, before the map's container opens; scenario_tags_unload closes it at its end. The blocks whose life is the
map's (TK's lists A and B) are taken here: their sites call dc_map_malloc, dc_map_memalign, dc_map_calloc and
dc_map_free.

A small first-fit allocator with free (each block handed out cleared): each block has a 16-byte header (its size, the previous block's size, used, the
caller), every payload is 32-byte aligned (the store queues' and the TA DMA's sources need 32), and a block let go is
joined with free neighbours. A few dozen blocks a map, so the walk is short. With the arena closed or full the calls
take the heap (counted); dc_map_free frees a heap block by its address.

A block still held when the arena closes is a strict failure (bench.py's STRICT_FAILURES):

    halo: TAG TAIL: 1234 bytes still held at the close, taken at 0x8c0a1234

and at each close one line:

    halo: tag tail: MAP: N KB room, high water H KB in B blocks, F KB fell back to the heap in K blocks
*/

#include <arch/irq.h>
#include <kos/dbglog.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include "dc_tag_tail.h"

#define ALIGN 32u
#define HEADER 16u
#define NAMED_LEAKS 8

size_t malloc_usable_size(void *pointer);

struct tail_block
{
	uint32_t size; /* with the header; a multiple of ALIGN */
	uint32_t previous_size; /* 0 for the first */
	uint32_t used;
	void *caller;
};

static struct
{
	unsigned char *start; /* the first header (16 bytes before an ALIGN boundary) */
	unsigned char *end;
	unsigned char *ceiling; /* the room's top, as asked (the BSP's fill starts there) */
	/* (the last arena's span, kept after its close: a block freed late is named, not given to the heap) */
	unsigned char *last_start;
	unsigned char *last_end;
	int open;
	char name[32];
	unsigned long held; /* bytes in use, headers with them */
	unsigned long high_water;
	unsigned long blocks;
	unsigned long high_blocks;
	unsigned long heap_bytes; /* fallen back, taken since the open */
	unsigned long heap_blocks;
	unsigned long heap_held; /* fallen back, held now (by malloc's own size) */
	unsigned long late_frees;
	int abandoned;
} tail;

static inline struct tail_block *block_at(unsigned char *at)
{
	return (struct tail_block *)at;
}

static inline unsigned char *next_of(struct tail_block *block)
{
	return (unsigned char *)block + block->size;
}

void dc_tag_tail_open(void *floor, void *ceiling, const char *name)
{
	uintptr_t low = ((uintptr_t)floor + ALIGN - 1) & ~(uintptr_t)(ALIGN - 1);
	uintptr_t high = (uintptr_t)ceiling & ~(uintptr_t)(ALIGN - 1);
	int state;

	state = irq_disable();
	if (tail.open)
	{
		irq_restore(state);
		dc_tag_tail_close();
		state = irq_disable();
	}
	{
		/* (the heap's share is the program's: blocks that fell back in the last map may still be held) */
		unsigned long heap_held = tail.heap_held;

		memset(&tail, 0, sizeof(tail));
		tail.heap_held = heap_held;
	}
	snprintf(tail.name, sizeof(tail.name), "%s", name ? name : "?");
	tail.ceiling = (unsigned char *)ceiling;
	/* (the first header 16 bytes under a 32-byte boundary, so its payload is on it; sizes in 32s keep the rest so) */
	if (high > low + 2 * ALIGN)
	{
		tail.start = (unsigned char *)(low + ALIGN - HEADER);
		tail.end = tail.start + ((high - (uintptr_t)tail.start) & ~(uintptr_t)(ALIGN - 1));
		block_at(tail.start)->size = (uint32_t)(tail.end - tail.start);
		block_at(tail.start)->previous_size = 0;
		block_at(tail.start)->used = 0;
		block_at(tail.start)->caller = NULL;
		tail.open = 1;
	}
	tail.last_start = tail.start;
	tail.last_end = tail.end;
	irq_restore(state);
	printf("halo: tag tail: %s: arena open, %lu KB of room (%p to %p)\n", tail.name,
		(unsigned long)(tail.end - tail.start) / 1024, tail.start, tail.end);
}

void dc_tag_tail_close(void)
{
	unsigned char *at;
	unsigned long leaks = 0, leaked = 0;
	int state;

	if (!tail.open)
		return;
	state = irq_disable();
	tail.open = 0;
	irq_restore(state);
	for (at = tail.start; at < tail.end; at = next_of(block_at(at)))
	{
		struct tail_block *block = block_at(at);

		if (!block->used)
			continue;
		leaks++;
		leaked += block->size - HEADER;
		if (leaks <= NAMED_LEAKS)
		{
			dbglog(DBG_ERROR, "halo: TAG TAIL: %lu bytes still held at the close of %s, taken at %p%s\n",
				(unsigned long)(block->size - HEADER), tail.name, block->caller,
				leaks == NAMED_LEAKS ? " (later blocks are not named)" : "");
		}
	}
	printf("halo: tag tail: %s: %lu KB room, high water %lu KB in %lu blocks, %lu KB fell back to the heap in %lu "
		"blocks%s\n", tail.name, (unsigned long)(tail.end - tail.start) / 1024, tail.high_water / 1024,
		tail.high_blocks, tail.heap_bytes / 1024, tail.heap_blocks, leaks ? " (blocks still held: see TAG TAIL)" : "");
	(void)leaked;
}

void dc_tag_tail_abandon(void)
{
	/* (its blocks' owners may still let them go before the new program runs: those are let be, not named) */
	tail.open = 0;
	tail.abandoned = 1;
}

void *dc_tag_tail_ceiling(void)
{
	return tail.open ? tail.ceiling : NULL;
}

void dc_tag_tail_counts(unsigned long *arena_bytes, unsigned long *heap_bytes)
{
	*arena_bytes = tail.open ? tail.held : 0;
	*heap_bytes = tail.heap_held;
}

static void *arena_take(size_t size, void *caller)
{
	uint32_t need;
	unsigned char *at;
	void *result = NULL;
	int state;

	if (size > (size_t)0x7fffffff - 2 * ALIGN)
		return NULL;
	need = (uint32_t)((size + HEADER + ALIGN - 1) & ~(size_t)(ALIGN - 1));
	state = irq_disable();
	if (tail.open)
	{
		for (at = tail.start; at < tail.end; at = next_of(block_at(at)))
		{
			struct tail_block *block = block_at(at);

			if (block->used || block->size < need)
				continue;
			/* (split when what is left can hold a block of its own) */
			if (block->size - need >= 2 * ALIGN)
			{
				struct tail_block *rest = block_at(at + need);
				unsigned char *after;

				rest->size = block->size - need;
				rest->previous_size = need;
				rest->used = 0;
				rest->caller = NULL;
				after = next_of(rest);
				if (after < tail.end)
					block_at(after)->previous_size = rest->size;
				block->size = need;
			}
			block->used = 1;
			block->caller = caller;
			tail.held += block->size;
			tail.blocks++;
			if (tail.held > tail.high_water)
				tail.high_water = tail.held;
			if (tail.blocks > tail.high_blocks)
				tail.high_blocks = tail.blocks;
			result = at + HEADER;
			break;
		}
	}
	irq_restore(state);
	/* (cleared, with the interrupts on: the room holds the last map's blocks and tags, and a block made again here
	must start as the heap's first did, not from what the last map left) */
	if (result)
		memset(result, 0, need - HEADER);
	return result;
}

static void heap_taken(void *pointer)
{
	if (!pointer)
		return;
	tail.heap_bytes += malloc_usable_size(pointer);
	tail.heap_blocks++;
	tail.heap_held += malloc_usable_size(pointer);
}

void *dc_map_malloc(size_t size)
{
	void *pointer = arena_take(size ? size : 1, __builtin_return_address(0));

	if (pointer)
		return pointer;
	pointer = malloc(size);
	heap_taken(pointer);
	return pointer;
}

void *dc_map_memalign(size_t alignment, size_t size)
{
	void *pointer = alignment <= ALIGN ? arena_take(size ? size : 1, __builtin_return_address(0)) : NULL;

	if (pointer)
		return pointer;
	pointer = memalign(alignment, size);
	heap_taken(pointer);
	return pointer;
}

void *dc_map_calloc(size_t count, size_t size)
{
	void *pointer;

	if (size && count > (size_t)-1 / size)
		return NULL;
	pointer = arena_take(count * size != 0 ? count * size : 1, __builtin_return_address(0));
	if (pointer)
	{
		return pointer; /* (arena_take clears it) */
	}
	pointer = calloc(count, size);
	heap_taken(pointer);
	return pointer;
}

void dc_map_free(void *pointer)
{
	unsigned char *at = (unsigned char *)pointer;
	int state;

	if (!pointer)
		return;
	if (tail.last_start && at >= tail.last_start && at < tail.last_end)
	{
		struct tail_block *block;
		unsigned char *after;

		state = irq_disable();
		if (!tail.open)
		{
			irq_restore(state);
			/* (a block let go after its arena closed: its close named it) */
			if (!tail.abandoned && ++tail.late_frees <= NAMED_LEAKS)
				dbglog(DBG_ERROR, "halo: TAG TAIL: a block freed after the close of %s, at %p by %p\n", tail.name,
					pointer, __builtin_return_address(0));
			return;
		}
		block = block_at(at - HEADER);
		if (!block->used)
		{
			irq_restore(state);
			dbglog(DBG_ERROR, "halo: TAG TAIL: a block freed twice in %s, at %p by %p\n", tail.name, pointer,
				__builtin_return_address(0));
			return;
		}
		block->used = 0;
		block->caller = NULL;
		tail.held -= block->size;
		tail.blocks--;
		/* (joined with a free block after it, then with one before it) */
		after = next_of(block);
		if (after < tail.end && !block_at(after)->used)
		{
			block->size += block_at(after)->size;
			after = next_of(block);
			if (after < tail.end)
				block_at(after)->previous_size = block->size;
		}
		if (block->previous_size)
		{
			struct tail_block *before = block_at((unsigned char *)block - block->previous_size);

			if (!before->used)
			{
				before->size += block->size;
				after = next_of(before);
				if (after < tail.end)
					block_at(after)->previous_size = before->size;
			}
		}
		irq_restore(state);
		return;
	}
	{
		size_t size = malloc_usable_size(pointer);

		/* (a heap block: one these calls took while the arena was closed or full, or a moved site's old block) */
		tail.heap_held = tail.heap_held > size ? tail.heap_held - size : 0;
	}
	free(pointer);
}
