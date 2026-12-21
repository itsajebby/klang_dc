/*
DC_XBOX_MEMORY.C

Xbox contiguous memory (XPhysicalAlloc) for the Dreamcast, in place of
OpenCE's port/linux/src/xbox_memory.c.

On the Xbox, physical memory at P is visible at 0x80000000 + P, and the game
asks for its game state and tag cache at fixed physical addresses (cache
files are linked to the tag cache's). The Dreamcast's RAM is at 0x8C000000,
in the SH-4's cached P1 area, so platform.h's PLATFORM_PHYSICAL_TO_VIRTUAL
and PLATFORM_VIRTUAL_TO_PHYSICAL (bit 31 set and cleared) hold for every
address in it.

The game state and the tag cache are the two fixed regions of the
Dreamcast's memory map (halo_port_capacity.h): arrays in the linker
script's .halo_fixed section, at fixed addresses at the top of RAM, under
the kernel stack (phase DISC2). Every other block comes from the KOS heap,
which runs from the image's end up to them, zeroed as fresh pages would be.
Without an MMU nothing can be protected: a block's protection is only
remembered, for XQueryMemoryProtect.
*/

#include "platform.h"

#include <arch/arch.h> /* (_arch_mem_top: 16 or 32 MB) */

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

/* KOS's allocator (kernel/libc/koslib/malloc.c); the <malloc.h> here is
OpenCE's MSVC one */
void *memalign(size_t alignment, size_t size);
struct mallinfo
{
	size_t arena, ordblks, smblks, hblks, hblkhd, usmblks, fsmblks, uordblks, fordblks, keepcost;
};
struct mallinfo mallinfo(void);
/* dc_malloc_trace.c's, in a build that traces allocations */
void halo_dc_malloc_trace_report(void) __attribute__((weak));

#define PAGE_SIZE_BYTES 0x1000UL
#define MAXIMUM_BLOCKS 1024
#define LARGE_BLOCK_SIZE 0x10000

/* ---------- the fixed regions */

/* the game state's region runs up to the tag cache */
#define GAME_STATE_REGION_SIZE (HALO_PORT_TAG_CACHE_BASE_ADDRESS - HALO_PORT_GAME_STATE_BASE_ADDRESS)

typedef char verify_game_state_region_size[GAME_STATE_REGION_SIZE >= HALO_PORT_GAME_STATE_SIZE ? 1 : -1];
typedef char verify_fixed_base[HALO_PORT_GAME_STATE_BASE_ADDRESS == HALO_DC_FIXED_BASE ? 1 : -1];
typedef char verify_fixed_pages[(HALO_PORT_GAME_STATE_BASE_ADDRESS & (0x1000 - 1)) == 0 ? 1 : -1];

static unsigned char fixed_game_state[GAME_STATE_REGION_SIZE]
	__attribute__((section(".halo_fixed.0"), aligned(PAGE_SIZE_BYTES)));
static unsigned char fixed_tag_cache[HALO_PORT_TAG_CACHE_SIZE]
	__attribute__((section(".halo_fixed.1"), aligned(PAGE_SIZE_BYTES)));

#ifdef HALO_DC_WATCH_VBLANK
/* a guard after the tag cache (DIAGNOSTIC: dc_watch_vblank.c checks it): the fixed regions come down by its size in
this build (build.py's WATCH_VBLANK_GUARD_SIZE, a fixed_raise of -0x4000), so it ends at the top */
#define TAG_CACHE_GUARD_SIZE 0x4000
#ifndef HALO_DC_FIXED_RAISE
#error "--watch-vblank: build.py lowers the fixed regions by the guard's size (WATCH_VBLANK_GUARD_SIZE)"
#endif
unsigned char halo_dc_tag_cache_guard[TAG_CACHE_GUARD_SIZE]
	__attribute__((section(".halo_fixed.2")));
unsigned long halo_dc_tag_cache_guard_size = TAG_CACHE_GUARD_SIZE;

__attribute__((constructor))
static void tag_cache_guard_fill(void)
{
	memset(halo_dc_tag_cache_guard, 0x5A, sizeof(halo_dc_tag_cache_guard));
}
#endif

struct fixed_region
{
	unsigned char *address;
	unsigned long size;
	unsigned long expected_address;
	BOOL allocated;
	DWORD protect;
};

static struct fixed_region fixed_regions[] =
{
	{ fixed_game_state, sizeof(fixed_game_state), HALO_PORT_GAME_STATE_BASE_ADDRESS, FALSE, 0 },
	{ fixed_tag_cache, sizeof(fixed_tag_cache), HALO_PORT_TAG_CACHE_BASE_ADDRESS, FALSE, 0 },
};

#define FIXED_REGION_COUNT (sizeof(fixed_regions) / sizeof(fixed_regions[0]))

/* ---------- heap blocks */

struct heap_block
{
	unsigned char *address;
	unsigned long size;
	DWORD protect;
	/* who asked for it, for the guard's report */
	void *caller;
};

/* each heap block is followed by a guard of this pattern, which
halo_dc_memory_check_guards checks: a write past a block's end (a texture
filled past its size, say) is named, with the block's owner, before it
breaks what follows it in the heap */
#define GUARD_SIZE 256
#define GUARD_BYTE 0x5A

static struct heap_block heap_blocks[MAXIMUM_BLOCKS];
static unsigned long heap_block_count = 0;
static pthread_mutex_t memory_lock = PTHREAD_MUTEX_INITIALIZER;

static struct fixed_region *fixed_region_containing(const void *address)
{
	unsigned long index;

	for (index = 0; index < FIXED_REGION_COUNT; index++)
	{
		struct fixed_region *region = &fixed_regions[index];

		if ((const unsigned char *)address >= region->address &&
			(const unsigned char *)address < region->address + region->size)
			return region;
	}
	return NULL;
}

static struct heap_block *heap_block_containing(const void *address)
{
	unsigned long index;

	for (index = 0; index < heap_block_count; index++)
	{
		struct heap_block *block = &heap_blocks[index];

		if ((const unsigned char *)address >= block->address &&
			(const unsigned char *)address < block->address + block->size)
			return block;
	}
	return NULL;
}

/* the guards of every heap block: the first damaged one is reported, once */
void halo_dc_memory_check_guards(void)
{
	static BOOL reported = FALSE;
	unsigned long index, offset;

	if (reported)
		return;
	for (index = 0; index < heap_block_count; index++)
	{
		struct heap_block *block = &heap_blocks[index];

		for (offset = 0; offset < GUARD_SIZE; offset++)
		{
			if (block->address[block->size + offset] != GUARD_BYTE)
			{
				reported = TRUE;
				platform_log("memory: written past the end of a %lu KB block at %p (for %p): %02x at +%lu",
					block->size / 1024, (void *)block->address, block->caller,
					block->address[block->size + offset], offset);
				return;
			}
		}
	}
}

/* ---------- platform.h */

void *halo_custom_edition_tag_cache(void)
{
	/* Custom Edition maps do not play on the Dreamcast */
	return NULL;
}

BOOL platform_is_contiguous(const void *address)
{
	BOOL result;

	pthread_mutex_lock(&memory_lock);
	result = fixed_region_containing(address) || heap_block_containing(address);
	pthread_mutex_unlock(&memory_lock);
	return result;
}

void *platform_contiguous_alloc(unsigned long size, unsigned long alignment,
	unsigned long physical_address, DWORD protect)
{
	unsigned long rounded = (size + PAGE_SIZE_BYTES - 1) & ~(PAGE_SIZE_BYTES - 1);
	void *address = NULL;
	unsigned long index;

	halo_dc_memory_check_guards();
	if (!rounded)
		rounded = PAGE_SIZE_BYTES;
	protect &= ~(PAGE_WRITECOMBINE | PAGE_NOCACHE);
	if (!protect)
		protect = PAGE_READWRITE;

	pthread_mutex_lock(&memory_lock);
	if (physical_address != PLATFORM_ANY_PHYSICAL_ADDRESS)
	{
		/* a fixed region, asked for by its physical address */
		for (index = 0; index < FIXED_REGION_COUNT; index++)
		{
			struct fixed_region *region = &fixed_regions[index];

			if (PLATFORM_VIRTUAL_TO_PHYSICAL(region->expected_address) == physical_address)
			{
				if (!region->allocated && rounded <= region->size)
				{
					region->allocated = TRUE;
					region->protect = protect;
					address = region->address;
					memset(address, 0, rounded);
				}
				break;
			}
		}
		if (index == FIXED_REGION_COUNT)
			platform_log("XPhysicalAlloc: no fixed region at physical 0x%08lx (%lu bytes)", physical_address, size);
	}
	else if (heap_block_count < MAXIMUM_BLOCKS)
	{
		address = memalign(alignment > PAGE_SIZE_BYTES ? alignment : PAGE_SIZE_BYTES, rounded + GUARD_SIZE);
		/* the large blocks, which decide whether the heap holds out, and what
		holds the heap when one is refused */
		if (rounded >= LARGE_BLOCK_SIZE)
		{
			platform_log("memory: %lu KB block %s for %p", rounded / 1024, address ? "allocated" : "refused",
				__builtin_return_address(0));
		}
		if (!address)
		{
			unsigned long index, total = 0;
			struct mallinfo heap = mallinfo();

			for (index = 0; index < heap_block_count; index++)
				total += heap_blocks[index].size;
			platform_log("memory: refused %lu bytes; %lu contiguous blocks hold %lu KB; malloc holds %lu KB in all",
				rounded, heap_block_count, total / 1024, (unsigned long)heap.uordblks / 1024);
			if (halo_dc_malloc_trace_report)
				halo_dc_malloc_trace_report();
		}
		if (address)
		{
			memset(address, 0, rounded);
			memset((unsigned char *)address + rounded, GUARD_BYTE, GUARD_SIZE);
			heap_blocks[heap_block_count].address = address;
			heap_blocks[heap_block_count].size = rounded;
			heap_blocks[heap_block_count].protect = protect;
			heap_blocks[heap_block_count].caller = __builtin_return_address(0);
			heap_block_count++;
		}
	}
	pthread_mutex_unlock(&memory_lock);
	return address;
}

void platform_contiguous_free(void *address)
{
	struct fixed_region *region;
	struct heap_block *block;

	pthread_mutex_lock(&memory_lock);
	if ((region = fixed_region_containing(address)) != NULL)
	{
		region->allocated = FALSE;
	}
	else if ((block = heap_block_containing(address)) != NULL)
	{
		free(block->address);
		*block = heap_blocks[--heap_block_count];
	}
	pthread_mutex_unlock(&memory_lock);
}

/* ---------- memory_watch.c: the renderer's texture write tracking

Without page protection no write can be seen; the null renderer caches
nothing. The Dreamcast renderer will track its textures itself. */

void memory_watch_initialize(void) {}
void memory_watch_protect(unsigned long address, unsigned long size) { (void)address; (void)size; }
unsigned long memory_watch_generation(unsigned long address, unsigned long size) { (void)address; (void)size; return 0; }
unsigned long memory_watch_serial(void) { return 0; }
void memory_watch_prepare_write(void *address, unsigned long size) { (void)address; (void)size; }
void memory_watch_forget(void *address, unsigned long size) { (void)address; (void)size; }
void memory_watch_begin_frame(void) {}

/* ---------- XAPI */

LPVOID WINAPI XPhysicalAlloc(SIZE_T size, ULONG_PTR physical_address, ULONG_PTR alignment, DWORD protect)
{
	/* the game asks for its fixed regions by their physical addresses (the
	low bits of halo_port_capacity.h's, at the top of RAM: of 32 MB in a
	--ram32-layout build); anything else may go anywhere */
	BOOL placed = physical_address != PLATFORM_ANY_PHYSICAL_ADDRESS &&
		physical_address < PLATFORM_VIRTUAL_TO_PHYSICAL((unsigned long)_arch_mem_top);
	void *result = platform_contiguous_alloc(size, alignment,
		placed ? physical_address : PLATFORM_ANY_PHYSICAL_ADDRESS, protect);

	if (!result)
	{
		platform_log("XPhysicalAlloc: cannot allocate %lu bytes (physical address 0x%08lx)",
			(unsigned long)size, (unsigned long)physical_address);
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
	}
	return result;
}

VOID WINAPI XPhysicalFree(LPVOID address)
{
	platform_contiguous_free(address);
}

BOOL WINAPI VirtualProtect(LPVOID address, SIZE_T size, DWORD new_protect, PDWORD old_protect)
{
	struct fixed_region *region;
	struct heap_block *block;
	DWORD *protect = NULL;

	(void)size;
	pthread_mutex_lock(&memory_lock);
	if ((region = fixed_region_containing(address)) != NULL)
		protect = &region->protect;
	else if ((block = heap_block_containing(address)) != NULL)
		protect = &block->protect;
	if (old_protect)
		*old_protect = protect ? *protect : PAGE_READWRITE;
	if (protect)
		*protect = new_protect & ~(PAGE_WRITECOMBINE | PAGE_NOCACHE);
	pthread_mutex_unlock(&memory_lock);
	return TRUE;
}

VOID WINAPI XPhysicalProtect(LPVOID address, SIZE_T size, DWORD new_protect)
{
	VirtualProtect(address, size, new_protect, NULL);
}

DWORD WINAPI XQueryMemoryProtect(LPVOID address)
{
	struct fixed_region *region;
	struct heap_block *block;
	DWORD protect = PAGE_READWRITE;

	pthread_mutex_lock(&memory_lock);
	if ((region = fixed_region_containing(address)) != NULL)
		protect = region->allocated ? region->protect : PAGE_NOACCESS;
	else if ((block = heap_block_containing(address)) != NULL)
		protect = block->protect;
	pthread_mutex_unlock(&memory_lock);
	return protect;
}

/* ---------- start-up check: the linker script placed the regions where
halo_port_capacity.h says they are */

__attribute__((constructor))
static void halo_dc_memory_check(void)
{
	unsigned long index;

	for (index = 0; index < FIXED_REGION_COUNT; index++)
	{
		if ((unsigned long)fixed_regions[index].address != fixed_regions[index].expected_address)
		{
			platform_log("memory: fixed region %lu is at %p, not 0x%08lx (dreamcast/build.py's linker script)",
				index, (void *)fixed_regions[index].address, fixed_regions[index].expected_address);
		}
	}
}
