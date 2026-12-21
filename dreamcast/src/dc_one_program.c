/*
DC_ONE_PROGRAM.C

The one program's modes (build.py --one-program, phase OP1; an internal note, section 2; dc_one_program.h):
split screen, System Link and Dreamcast Live in one program, KOS's side.

- **The network section.** The netcode's .bss (network_damage.o, network_objects.o, network_distributed.o) and the
  adapter's two thread stacks and receive ring (net-lean.patch, HALO_NET_SECTION) are one NOLOAD section, .halo_net,
  linked directly under the game state (build.py write_linker_script: _halo_dc_net_start to _halo_dc_net_end, in a
  fixed room of NET_SECTION_SIZE). The image's end is below it, so in split screen it is heap like any other bytes: the
  heap reaches it last.
- **Entering a network mode** (System Link or Dreamcast Live, from split screen): malloc_trim gives the heap's free
  top back, and if the heap's end is then under the section's start, the heap's limit (mm-fixed-top.patch's
  halo_dc_heap_limit) is lowered to it: the section is outside the heap. It is zeroed (the netcode starts as a fresh
  program's would), the netcode's few initialised words get their first values again, and KOS's network starts
  (dc_kos_net_start).
- **Leaving** (back to split screen): every socket closed, net_shutdown (dc_kos_net_stop), the limit raised again.
- **The restart.** When the heap's end is above the section's start (a block that outlived a split screen game sits in
  the heap's top), the program restarts itself into the mode: 1ST_READ.BIN read into the tag cache's region (unscrambled
  first when the disc is a CD's), a hand-over block at the game state's first 32 bytes (the mode, the restarts so far),
  and arch_exec. The new program reads the block at boot (halo_dc_one_program_boot), takes the section at once (its
  heap is new), and the mode is on before the game starts. debug.one_program_restart = 1 forces it at the first network
  mode's start (a test: once, as the block counts the restarts).

Each mode's start and end is logged, with the heap's end and free bytes ("one program: ..."), for the gate's
20 switches (the design's section 6, OP1).
*/

#include "dc_one_program.h"
#include "dc_tag_tail.h"
#include "dc_kos_net.h"
#include "dc_save_store.h"
#include "halo_port_capacity.h"

#include <kos.h>
#include <kos/mm.h>
#include <arch/exec.h>
#include <dc/wdt.h>
#include <dc/ubc.h>
#include <dc/sound/sound.h>
#include <kos/rtc.h>
#include <arch/arch.h>
#include <arch/timer.h>
#include <dc/pvr.h>
#include <arch/cache.h>
#include <dc/memory.h>
#include <kos/cache.h>
#include <kos/linker.h>
#include <fcntl.h>
#include <malloc.h>
#include <machine/malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

long config_integer(const char *name); /* dc_config.c */
#if defined(HALO_DC_NET_PLAYERS_BY_GAME)
void network_damage_release(void); /* network_damage.c: its per-game tables back to the heap */
#endif
unsigned long halo_dc_heap_free(void); /* dc_bench.c */

/* mm-fixed-top.patch's (HALO_DC_HEAP_LIMIT_VARIABLE) and the linker script's (build.py) */
extern volatile uintptr_t halo_dc_heap_limit;
extern char halo_dc_heap_top[];
extern char halo_dc_net_start[], halo_dc_net_end[];
extern char halo_dc_net_data_start[], halo_dc_net_data_end[];

volatile int halo_dc_net_mode = HALO_DC_MODE_SPLIT_SCREEN;
volatile int halo_dc_net_mode_hold;

/* a failure the program cannot go on from: said as the game's own stop is (bench.py's failure), then stopped */
#define ONE_STOP(...) do { dbglog(DBG_ERROR, "halo: stop: one program: " __VA_ARGS__); arch_abort(); } while (0)

static long mode_entries;
static long restarts;
extern kthread_t *halo_dc_game_thread; /* dc_main.c */
/* a restart's program, read and ready, for KOS's main thread to exec (halo_dc_one_program_exec) */
static const void *volatile exec_image;
static uint32_t exec_length;

/* the netcode's initialised words (.data), as the program started with them: given back at each network mode's
start, as the zeroing gives back its .bss (build.py groups them: _halo_dc_net_data_start to _end) */
#define NET_DATA_ROOM 64
static unsigned char net_data_first[NET_DATA_ROOM];
static int net_data_saved;

/* the canary: two words in the section's room past its contents (NET_SECTION_SIZE is a fixed room), set at each
network mode's start; a heap block written over the section breaks them */
#define CANARY_WORD 0xC0DE0A7EUL
#define CANARY_WORDS 2

/* the hand-over block of a restart, at the game state's first 32 bytes */
#define HANDOVER_MAGIC 0x4F4E4550UL /* "PENO" */
struct handover
{
	unsigned long magic;
	unsigned long mode;
	unsigned long restarts;
	unsigned long entries;
	unsigned long check;
	unsigned long reserved[3];
};
typedef char handover_size_check[sizeof(struct handover) == 32 ? 1 : -1];

static const char *mode_name(int mode)
{
	return mode == HALO_DC_MODE_SYSTEM_LINK ? "System Link" :
		mode == HALO_DC_MODE_DREAMCAST_LIVE ? "Dreamcast Live" : "Split Screen";
}

static uintptr_t section_start(void)
{
	return (uintptr_t)halo_dc_net_start;
}

static unsigned long *canary_words(void)
{
	/* (aligned: _halo_dc_net_end is 32-aligned) */
	return (unsigned long *)halo_dc_net_end;
}

unsigned long halo_dc_heap_limit_now(void)
{
	return (unsigned long)halo_dc_heap_limit;
}

long halo_dc_net_mode_entries(void)
{
	return mode_entries;
}

long halo_dc_one_program_restarts(void)
{
	return restarts;
}

static void net_data_save(void)
{
	size_t size = (size_t)(halo_dc_net_data_end - halo_dc_net_data_start);

	if (net_data_saved)
		return;
	if (size > NET_DATA_ROOM)
	{
		ONE_STOP("the netcode's initialised words are %u bytes, past %d\n", (unsigned)size,
			NET_DATA_ROOM);
	}
	memcpy(net_data_first, halo_dc_net_data_start, size);
	net_data_saved = 1;
}

void halo_dc_net_canary_check(const char *where)
{
	unsigned long *words = canary_words();
	int index;

	if (!HALO_DC_NET_ON())
		return;
	for (index = 0; index < CANARY_WORDS; index++)
	{
		if (words[index] != CANARY_WORD)
		{
			ONE_STOP("the network section's canary is broken (%s): 0x%08lx at %p\n", where,
				words[index], (void *)&words[index]);
		}
	}
}

/* the section the network mode's own: zeroed, the initialised words given back, the canary set */
static void section_take(void)
{
	size_t size = (size_t)(halo_dc_net_end - halo_dc_net_start);
	unsigned long *words = canary_words();
	int index;

	net_data_save();
	memset(halo_dc_net_start, 0, size);
	memcpy(halo_dc_net_data_start, net_data_first, (size_t)(halo_dc_net_data_end - halo_dc_net_data_start));
	for (index = 0; index < CANARY_WORDS; index++)
		words[index] = CANARY_WORD;
}

/* ---------- the restart */

/* KOS's scramble.c's, backwards: a CD's 1ST_READ.BIN is the program's bytes in 32-byte slices, shuffled within
chunks of 2 MB, then 1 MB, ... down to 32 bytes, by a generator seeded with the file's size */
static unsigned long scramble_seed;

static unsigned long scramble_random(void)
{
	scramble_seed = (scramble_seed * 2109 + 9273) & 0x7fff;
	return (scramble_seed + 0xc000) & 0xffff;
}

/* from source (the file as it is) to target (the program), with a slice table of room for 65,536 */
static void unscramble(const unsigned char *source, unsigned char *target, unsigned long size, unsigned short *slices)
{
	unsigned long chunk;

	scramble_seed = size & 0xffff;
	for (chunk = 2048 * 1024; chunk >= 32; chunk >>= 1)
	{
		while (size >= chunk)
		{
			long count = (long)(chunk / 32), index;

			for (index = 0; index < count; index++)
				slices[index] = (unsigned short)index;
			for (index = count - 1; index >= 0; --index)
			{
				unsigned long other = (scramble_random() * (unsigned long)index) >> 16;
				unsigned short swap = slices[index];

				slices[index] = slices[other];
				slices[other] = swap;
				memcpy(target + 32 * (unsigned long)slices[index], source, 32);
				source += 32;
			}
			size -= chunk;
			target += chunk;
		}
	}
	if (size)
		memcpy(target, source, size);
}

void halo_dc_one_program_exec(void);

/* the program again, into the mode: does not return */
static void restart(int mode, const char *reason) __attribute__((noreturn));
static void restart(int mode, const char *reason)
{
	/* (the program's own bytes at its start, to tell a CD's scrambled file from a GD's plain one) */
	const unsigned char *running = (const unsigned char *)0x8C010000;
	/* the file's bytes in the game state's region, past the hand-over block and the slice table (128 KB), the
	program at the tag cache's base (ui.map's tags and state are not read again: this never returns) */
	struct handover *handover = (struct handover *)HALO_PORT_GAME_STATE_BASE_ADDRESS;
	unsigned short *slices = (unsigned short *)(HALO_PORT_GAME_STATE_BASE_ADDRESS + 0x1000);
	unsigned char *file_bytes = (unsigned char *)(HALO_PORT_GAME_STATE_BASE_ADDRESS + 0x1000 + 0x20000);
	unsigned long file_room = HALO_PORT_TAG_CACHE_BASE_ADDRESS - (unsigned long)(uintptr_t)file_bytes;
	unsigned char *program = (unsigned char *)HALO_PORT_TAG_CACHE_BASE_ADDRESS;
	file_t file;
	ssize_t size;

	dbglog(DBG_INFO, "one program: restarting into %s (%s), restart %ld\n", mode_name(mode), reason, restarts + 1);
	/* (the VMU's saves, a change the writer's quiet second has not yet written, would be lost with the writer: 2026-11-17) */
	halo_dc_vmu_flush_now();
#ifdef HALO_DC_TAG_TAIL_ARENA
	/* (phase TB: the program is copied over the tag cache, the map's arena with it; this never returns) */
	dc_tag_tail_abandon();
#endif
	file = fs_open("/cd/1ST_READ.BIN", O_RDONLY);
	size = file != FILEHND_INVALID ? (ssize_t)fs_total(file) : -1;
	if (size <= 0 || (unsigned long)size > file_room || (unsigned long)size > HALO_PORT_TAG_CACHE_SIZE)
	{
		/* (dcload's programs have no 1ST_READ.BIN of theirs on the base disc: no restart there) */
		ONE_STOP("no program to restart (1ST_READ.BIN: %ld bytes)\n", (long)size);
	}
	if (fs_read(file, file_bytes, (size_t)size) != size)
	{
		ONE_STOP("1ST_READ.BIN not read\n");
	}
	fs_close(file);
	if (memcmp(file_bytes, running, 64) == 0)
		memcpy(program, file_bytes, (size_t)size);
	else
	{
		unscramble(file_bytes, program, (unsigned long)size, slices);
		if (memcmp(program, running, 64) != 0)
		{
			ONE_STOP("1ST_READ.BIN is not this program\n");
		}
	}
	{
		/* (the whole of the program's code and constants against the running program's: up to .data, whose first
		byte build.py marks. Two windows of KOS's .text are written as it runs and are left out: its start-up block
		(the loader's SR, VBR, FPSCR and stack, the memory's top: 0x8C010000-0x8C0100DF) and its interrupt stack, the
		4 KB under irq_save_regs (entry.s's krn_stack), and irq_srt_addr's word) */
		extern char irq_save_regs[], irq_srt_addr[];
		unsigned long fixed = (unsigned long)((uintptr_t)halo_dc_net_data_start - (uintptr_t)running), at, ranges = 0;
		unsigned long irq_stack = (unsigned long)((uintptr_t)irq_save_regs - (uintptr_t)running) - 4096;
		unsigned long srt = (unsigned long)((uintptr_t)irq_srt_addr - (uintptr_t)running);

		for (at = 0xE0; at < fixed; at++)
		{
			unsigned long first;

			if ((at >= irq_stack && at < irq_stack + 4096) || (at >= srt && at < srt + 4))
				continue;
			if (program[at] == running[at])
				continue;
			for (first = at; at < fixed && program[at] != running[at] && !(at >= srt && at < srt + 4); at++)
				;
			if (ranges++ < 8)
				dbglog(DBG_INFO, "one program: the program read differs at 0x%08lx, %lu bytes\n",
					(unsigned long)(uintptr_t)running + first, at - first);
		}
		dbglog(DBG_INFO, "one program: the program read against this one's code and constants (%lu bytes): %lu "
			"ranges differ\n", fixed, ranges);
		if (ranges)
			ONE_STOP("1ST_READ.BIN is not this program\n");
	}
	memset(handover, 0, sizeof(*handover));
	handover->magic = HANDOVER_MAGIC;
	handover->mode = (unsigned long)mode;
	handover->restarts = (unsigned long)(restarts + 1);
	handover->entries = (unsigned long)mode_entries;
	handover->check = handover->magic ^ handover->mode ^ handover->restarts ^ handover->entries;
	/* the exec itself on KOS's main thread (dc_main.c, halo_dc_one_program_exec): this, the game's thread, ends here,
	main()'s join of it returns, and KOS shuts down from its own kernel thread, as a loader's exec does. Called from
	the game's thread, arch_exec started a program that died in KOS's start-up (spu_init's thd_sleep with no current
	thread, Flycast, 2026-11-14) */
	exec_image = program;
	exec_length = ((uint32_t)size + 3) & ~3u;
	dbglog(DBG_INFO, "one program: %ld bytes; to KOS's main thread for the exec\n", (long)size);
	if (thd_current != halo_dc_game_thread)
		halo_dc_one_program_exec();
	thd_exit(NULL);
	for (;;)
		;
}

/* KOS's arch_exec_at (kernel/arch/dreamcast/kernel/exec.c) with one step more: the whole operand cache written back
and invalidated after the shutdown, just before the trampoline copies. The copy writes the new program over this one
through the uncached P2 alias, and KOS writes back only the source's lines: this program's own dirty lines for the same
addresses (its .data and .bss, which the shutdown dirties last) stayed in the cache and were written back over the new
program, or read by it in place of its own first values (Flycast, 2026-11-14: its thread tables, then newlib's stdio,
were garbage at its start) */
extern uint32_t _arch_exec_template[], _arch_exec_template_values[], _arch_exec_template_end[];
extern uint32_t _arch_old_sr, _arch_old_vbr, _arch_old_stack, _arch_old_fpscr;
void _fini(void);

static void exec_purged(const void *image, uint32_t length) __attribute__((noreturn));
static void exec_purged(const void *image, uint32_t length)
{
	uintptr_t start = (uintptr_t)_arch_exec_template, end = (uintptr_t)_arch_exec_template_end,
		values_at = (uintptr_t)_arch_exec_template_values;
	size_t count = (end - start) / 4, index;
	uint32_t buffer[count];
	uint32_t *values = &buffer[(values_at - start) / 4];
	volatile uint32_t *address_array;

	/* (interrupts off only while no thread holds the allocator's lock: KOS's shutdown frees with interrupts off, its
	allocator's lock then fails if another thread (the game's sound, VMU or I/O threads) holds it, an assertion
	aborts, and no exec happens at all: the BIOS boots the disc again over this program's RAM (Flycast, 2026-11-14:
	the restart from the menus) */
	for (;;)
	{
		while (!malloc_irq_safe())
			thd_sleep(1);
		irq_disable();
		if (malloc_irq_safe())
			break;
		irq_enable();
	}
	dcache_wback_range((uintptr_t)image, length);
	for (index = 0; index < count; index++)
		buffer[index] = _arch_exec_template[index];
	values[0] = (uintptr_t)image;
	values[1] = MEM_AREA_P2_BASE | 0x0c010000;
	values[2] = length / 4;
	values[3] = _arch_old_stack;
	dcache_wback_range((uintptr_t)buffer, count * 4);
	icache_sync_range((uintptr_t)buffer, count * 4);
	/* KOS's arch_shutdown in its own order (init.c, arch_auto_shutdown), but for what a restart does not need: the
	file systems' teardown, the libraries' unloading and the threads' (the next program initialises them again, and
	its RAM is zeroed below). The file systems' teardown frees through the allocator's mutex, which after a game had
	run tripped KOS's assertion: its abort booted the disc again over this program's RAM in place of the exec
	(Flycast, 2026-11-14). The hardware is stopped before the timer, as KOS does: its shutdowns wait on the timer */
	_fini();
	dbglog(DBG_INFO, "one program: shutting down for the exec\n");
	wdt_disable();
	ubc_shutdown();
	snd_shutdown();
	dbglog(DBG_INFO, "one program: sound down\n");
	hardware_shutdown();
	/* (off again, as KOS's own shutdown does: the hardware's shutdowns may sleep, and no other thread may run while
	the heap is zeroed below) */
	irq_disable();
	dbglog(DBG_INFO, "one program: hardware down\n");
	timer_shutdown();
	pvr_shutdown();
	rtc_shutdown();
	dbglog(DBG_INFO, "one program: timer and PVR down; zeroing\n");
	/* main RAM as a cold boot leaves it, but for what the new program needs: zero from this program's end (its heap,
	the network section) up to the game state, past the hand-over block's 32 bytes up to the tag cache, and past the
	program being copied up to the top of the fixed regions (KOS's kernel stack, which this runs on, above them, is
	left). The new program's KOS and newlib took leftovers of this one's heap for their own (Flycast, 2026-11-14:
	newlib's stdio streams, then KOS's current thread, read as garbage), as a cold boot's RAM is zero */
	{
		uintptr_t image_end = (uintptr_t)image + length, heap = ((uintptr_t)end + 31) & ~31UL;

		memset((void *)heap, 0, HALO_PORT_GAME_STATE_BASE_ADDRESS - heap);
		memset((void *)(HALO_PORT_GAME_STATE_BASE_ADDRESS + sizeof(struct handover)), 0,
			HALO_PORT_TAG_CACHE_BASE_ADDRESS - HALO_PORT_GAME_STATE_BASE_ADDRESS - sizeof(struct handover));
		memset((void *)image_end, 0, HALO_PORT_TAG_CACHE_BASE_ADDRESS + HALO_PORT_TAG_CACHE_SIZE - image_end);
	}
	/* (nothing printed past the zeroing: the console's streams lived in the heap) */
	/* (the operand cache's address array: each entry's U bit cleared writes its line back, and a zero invalidates it;
	the cache's 512 entries, 32 bytes apart, as KOS's arch_dcache_wback_all walks them) */
	address_array = (volatile uint32_t *)0xf4000008;
	for (index = 0; index < 512; index++, address_array += 8)
		*address_array &= ~2UL;
	address_array = (volatile uint32_t *)0xf4000008;
	for (index = 0; index < 512; index++, address_array += 8)
		*address_array = 0;
	__asm__ __volatile__("ldc %0,sr\n" : : "z"(_arch_old_sr) : "memory");
	__asm__ __volatile__("ldc %0,vbr\n" : : "z"(_arch_old_vbr) : "memory");
	__asm__ __volatile__("lds %0,fpscr\n" : : "z"(_arch_old_fpscr) : "memory");
	((void (*)(void))buffer)();
	for (;;)
		;
}

void halo_dc_one_program_exec(void)
{
	if (!exec_image)
		return;
	dbglog(DBG_INFO, "one program: exec from KOS's main thread, the operand cache purged\n");
	exec_purged(exec_image, exec_length);
}

int halo_dc_one_program_boot(void)
{
	struct handover *handover = (struct handover *)HALO_PORT_GAME_STATE_BASE_ADDRESS;
	int mode;

	net_data_save();
	if (handover->magic != HANDOVER_MAGIC ||
		handover->check != (handover->magic ^ handover->mode ^ handover->restarts ^ handover->entries) ||
		handover->mode > HALO_DC_MODE_DREAMCAST_LIVE)
	{
		/* (a test, debug.one_program_restart = 2: the restart at once, from KOS's main thread before the game has
		started anything, which tells the exec's own working from the running game's state) */
		if (config_integer("debug.one_program_restart") >= 2)
			restart(HALO_DC_MODE_SYSTEM_LINK, "forced at boot: debug.one_program_restart 2");
		return -1;
	}
	mode = (int)handover->mode;
	restarts = (long)handover->restarts;
	mode_entries = (long)handover->entries;
	dbglog(DBG_INFO, "one program: handed over: %s, after %ld restart(s)\n", mode_name(mode), restarts);
	if (mode != HALO_DC_MODE_SPLIT_SCREEN)
	{
		/* (the section taken at once: the heap is new, so its end is far under it. KOS's network starts when the
		game first asks for it (XNet's start, dc_kos_net.c), as after any entry: started here, before the game had
		started anything, it never got past the settings) */
		halo_dc_heap_limit = section_start();
		section_take();
		halo_dc_net_mode = mode;
		mode_entries++;
		dbglog(DBG_INFO, "one program: %s taken at boot: heap end 0x%08lx, section 0x%08lx-0x%08lx\n",
			mode_name(mode), (unsigned long)(uintptr_t)mm_sbrk(0), (unsigned long)section_start(),
			(unsigned long)(uintptr_t)halo_dc_net_end);
	}
	return mode;
}

/* ---------- the menus (phase OP2) */

int halo_dc_net_adapter_present(void)
{
	return dc_kos_net_adapter_present();
}

/* (Dreamcast Live's lines: the lobby design's section 3, from the tunnel (phase R2, dc_kos_sockets.c)) */
void halo_dc_live_status(char *text, int size)
{
	dc_kos_live_status(text, size);
}

void halo_dc_live_version(char *text, int size)
{
	dc_kos_live_version(text, size);
}

int halo_dc_live_connected(void)
{
	return halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE && dc_kos_live_connected();
}

int halo_dc_live_counts(int *players, int *consoles, int *games)
{
	return halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE && dc_kos_live_counts(players, consoles, games);
}

int halo_dc_live_state(void)
{
	return halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE ? dc_kos_live_state() : HALO_DC_LIVE_CONNECTING;
}

int halo_dc_live_newer_games(void)
{
	return halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE ? dc_kos_live_newer_games() : 0;
}

int halo_dc_live_update_available(void)
{
	return halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE && dc_kos_live_update_available();
}

void halo_dc_live_set_local_players(int players)
{
	if (halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE)
		dc_kos_live_set_local_players(players);
}

int halo_dc_live_ping(unsigned long address)
{
	return halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE ? dc_kos_live_ping(address) : -1;
}

/* ---------- the modes */

int halo_dc_net_mode_enter(int mode)
{
	uintptr_t end;
	int interrupts;
	unsigned long long entered = timer_ms_gettime64();

	if (mode == HALO_DC_MODE_SPLIT_SCREEN)
	{
		halo_dc_net_mode_leave();
		return 1;
	}
	if (HALO_DC_NET_ON())
	{
		/* (System Link and Dreamcast Live share everything here but Dreamcast Live's tunnel: down when it is left,
		up at its first socket call when it is entered) */
		if (halo_dc_net_mode != mode)
		{
			dbglog(DBG_INFO, "one program: %s -> %s\n", mode_name(halo_dc_net_mode), mode_name(mode));
			if (halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE)
				dc_kos_live_stop();
		}
		halo_dc_net_mode = mode;
		return 1;
	}
	malloc_trim(0);
	if (config_integer("debug.one_program_restart") > 0 && restarts == 0)
		restart(mode, "forced: debug.one_program_restart");
	/* (no thread may take the heap's top between the look and the limit) */
	interrupts = irq_disable();
	end = (uintptr_t)mm_sbrk(0);
	if (end > section_start())
	{
		irq_restore(interrupts);
		dbglog(DBG_INFO, "one program: the heap's end 0x%08lx is past the section's start 0x%08lx\n",
			(unsigned long)end, (unsigned long)section_start());
		restart(mode, "the heap reaches the section");
	}
	halo_dc_heap_limit = section_start();
	irq_restore(interrupts);
	section_take();
	halo_dc_net_mode = mode;
	mode_entries++;
	dbglog(DBG_INFO, "one program: entering %s (%ld): heap end 0x%08lx, section 0x%08lx-0x%08lx (%lu bytes), "
		"heap free %lu KB\n", mode_name(mode), mode_entries, (unsigned long)end, (unsigned long)section_start(),
		(unsigned long)(uintptr_t)halo_dc_net_end, (unsigned long)(halo_dc_net_end - halo_dc_net_start),
		halo_dc_heap_free() / 1024);
	{
		/* (task M3: the pause when a mode is picked, by stage: the section's take above, KOS's network here) */
		unsigned long long began = timer_ms_gettime64();
		int up = dc_kos_net_start();

		dbglog(DBG_INFO, "one program: network %s (%lu ms; the mode's entry %lu ms)\n",
			up ? "up (an adapter)" : "the loopback alone", (unsigned long)(timer_ms_gettime64() - began),
			(unsigned long)(timer_ms_gettime64() - entered));
	}
	return 1;
}

void halo_dc_net_mode_leave(void)
{
	if (!HALO_DC_NET_ON())
		return;
	halo_dc_net_canary_check("leaving");
#if defined(HALO_DC_NET_PLAYERS_BY_GAME)
	network_damage_release();
#endif
	dc_kos_net_stop();
	dbglog(DBG_INFO, "one program: leaving %s\n", mode_name(halo_dc_net_mode));
	halo_dc_net_mode = HALO_DC_MODE_SPLIT_SCREEN;
	halo_dc_heap_limit = (uintptr_t)halo_dc_heap_top;
	malloc_trim(0);
	dbglog(DBG_INFO, "one program: split screen: heap end 0x%08lx, heap free %lu KB\n",
		(unsigned long)(uintptr_t)mm_sbrk(0), halo_dc_heap_free() / 1024);
}
