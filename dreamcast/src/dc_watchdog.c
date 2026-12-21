/*
DC_WATCHDOG.C

A thread that prints where the game's thread is, every few seconds: its
program counter and return address, and the words on its stack that fall
in the program's code (the return addresses of the calls it is in, with
some stale ones), to look up in halo.elf (dreamcast/tools/where.sh). A quiet hang, or a loop that draws nothing,
shows where it is this way. It runs only in a build with HALO_DC_WATCHDOG
defined (python3 dreamcast/build.py --watchdog).
*/

#include <kos.h>
#include <stdio.h>

#define WATCHDOG_INTERVAL_MILLISECONDS 5000
/* KOS's first thread runs main(), and the game its own (dc_main.c) */
#define MAIN_THREAD_ID 1
#define STACK_ADDRESSES 24
#define STACK_SCAN_BYTES 4096
#define RAM_START 0x8c000000UL
#define RAM_END 0x8e000000UL

extern kthread_t *halo_dc_game_thread; /* dc_main.c */
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */

/* the code addresses on the thread's stack, from its stack pointer up */
static void stack_addresses(kthread_t *thread)
{
	uint32_t const *word = (uint32_t const *)thread->context.r[15];
	/* (4 KB up from the stack pointer, wherever it is in RAM: the game's
	thread can run on a stack its attributes gave it, outside thread->stack) */
	uint32_t const *top = word + STACK_SCAN_BYTES / sizeof(*word);
	char line[STACK_ADDRESSES * 11 + 32];
	int length = 0, found = 0;

	if ((uint32_t)word < RAM_START || (uint32_t)top > RAM_END)
		return;
	for (; word < top && found < STACK_ADDRESSES; word++)
	{
		if (arch_valid_text_address(*word) && !(*word & 1))
		{
			length += snprintf(line + length, sizeof(line) - length, " %08lx", (unsigned long)*word);
			found++;
		}
	}
	line[length] = 0;
	dbglog(DBG_INFO, "halo: watchdog: stack%s\n", line);
}

/* every thread: its state, priority and where it is (when the game's
thread has not moved: which thread holds the processor, or what it waits
on) */
static int thread_line(kthread_t *thread, void *unused)
{
	(void)unused;
	dbglog(DBG_INFO, "halo: watchdog: thread %d \"%s\" state %d prio %d pc 0x%08lx pr 0x%08lx wait %s\n",
		(int)thread->tid, thread->label, (int)thread->state, (int)thread->prio,
		(unsigned long)thread->context.pc, (unsigned long)thread->context.pr,
		thread->wait_msg ? thread->wait_msg : "-");
	return 0;
}

static void *watchdog(void *unused)
{
	unsigned long last_frames = 0;
	int still = 0;

	(void)unused;
	dbglog(DBG_INFO, "halo: watchdog: running\n");
	for (;;)
	{
		kthread_t *thread;

		thd_sleep(WATCHDOG_INTERVAL_MILLISECONDS);
		thread = halo_dc_game_thread ? halo_dc_game_thread : thd_by_tid(MAIN_THREAD_ID);
		if (thread)
		{
			dbglog(DBG_INFO, "halo: watchdog: game thread pc 0x%08lx pr 0x%08lx\n",
				(unsigned long)thread->context.pc, (unsigned long)thread->context.pr);
			stack_addresses(thread);
			/* (no frame presented for two intervals: every thread, once
			a stall) */
			if (halo_dc_frames_presented == last_frames && ++still == 2)
			{
				dbglog(DBG_INFO, "halo: watchdog: no frame presented for %d ms\n",
					2 * WATCHDOG_INTERVAL_MILLISECONDS);
				thd_each(thread_line, NULL);
			}
			else if (halo_dc_frames_presented != last_frames)
				still = 0;
			last_frames = halo_dc_frames_presented;
		}
	}
	return NULL;
}

#ifdef HALO_DC_WATCHDOG
__attribute__((constructor))
#endif
static void watchdog_start(void)
{
	/* at the default priority: above the game's threads, it would spin for
	ever on a console lock the main thread holds (KOS's spinlocks yield only
	to threads of their own priority or higher) */
	kthread_t *thread = thd_create(true, watchdog, NULL);

	dbglog(DBG_INFO, "halo: watchdog: %s\n", thread ? "started" : "not started");
}
