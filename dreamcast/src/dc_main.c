/*
DC_MAIN.C

The program's entry. KOS runs main() on its kernel thread, whose stack is
64 KB (THD_KERNEL_STACK_SIZE), and the game's main thread outgrows it (its
AI alone keeps a 24 KB avoidance record on the stack: actor_moving.c). The
game's main() is compiled as halo_game_main (dreamcast/build.py, as
OpenCE's web build does) and runs on a thread of its own with a larger
stack.
*/

#include <kos.h>

#ifdef HALO_DC_NATIVE_SELFTEST
#include "dc_native.h"
#endif
#ifdef HALO_DC_ANIMATION_SELFTEST
void dc_animation_selftest(void); /* dc_animation_selftest.c */
#endif

/* (the one program, build.py --one-program, phase OP1: 192 KB, split screen's: its return to ui.map peaked at
171,784 bytes, phase ONE) */
#if defined(HALO_DC_NETWORK_MP) && !defined(HALO_DC_NETWORK_MP_STACK_192) && !defined(HALO_DC_ONE_PROGRAM)
/* the network disc's: 160 KB. The game's thread reached 96,988 bytes of its 192 KB in the network disc's menus, a
hosted game's load and two minutes of play with an adapter (--stacks, the LAN menus task, 2026-11-05): 63 KB to
spare, and 32 KB of the heap back (the multiplayer disc keeps 192 KB; the docs' older 145 KB was a build before) */
#define GAME_THREAD_STACK_SIZE (160 * 1024)
#elif defined(HALO_DC_DISC_CAMPAIGN) && defined(HALO_DC_CAMPAIGN_PATH_STATE)
/* port: the campaign program's with one path state a search (phase CM2, build.py --campaign-path-state: the firing position's
evaluation and its nearby search use the caller's state, path.c, actor_firing_position.c): the 320 KB's depth less one
82 KB state, 285,688 -> about 204,000 bytes, and a margin (--stacks reads the depth) */
#define GAME_THREAD_STACK_SIZE (224 * 1024)
#elif defined(HALO_DC_DISC_CAMPAIGN)
/* port: the campaign program's: 320 KB (phase CM1, 2026-12-03). The AI's path search keeps its state on the stack
(struct path_state, path.h: 1,024 nodes of 68 bytes, its heap and hash table, about 82 KB), and an actor choosing a
firing position holds two at once: b30's shaft A reached 285,688 bytes (--stacks, Flycast) and overran 192 KB into the
heap block below it (a return to a garbage address seconds after its Covenant woke). The multiplayer disc has no AI */
#define GAME_THREAD_STACK_SIZE (320 * 1024)
#else
#define GAME_THREAD_STACK_SIZE (192 * 1024)
#endif

int halo_game_main(void);
void halo_dc_perf_overlay_init(void); /* dc_perf_overlay.c */
void halo_dc_screen_log_init(void); /* dc_screen_log.c */

/* Boot stages on the screen, for a console with no serial cable: the whole
screen a colour as start-up reaches each stage, until the PVR draws the
game's first frame over it. A screen that stays one colour is where it
stopped: red main(), orange the saves, yellow the game's thread, blue the
PVR about to start (dc_pvr.c). */
void halo_dc_boot_stage(int red, int green, int blue, const char *name)
{
	vid_clear(red, green, blue);
	dbglog(DBG_INFO, "halo: boot: %s\n", name);
}

/* the earliest marks: cyan straight into video memory (the BIOS leaves the
display on) before KOS clears the BSS and starts its hardware, so the
program was loaded and runs; white from the first constructor, after KOS's
hardware set-up */
#define EARLY_VRAM ((volatile uint16_t *)0xa5000000)
#define EARLY_PIXELS (640 * 480)
static void boot_stage_early(void)
{
	unsigned long index;

	for (index = 0; index < EARLY_PIXELS; index++)
		EARLY_VRAM[index] = 0x07ff;
}
KOS_INIT_EARLY(boot_stage_early);

__attribute__((constructor(101)))
static void boot_stage_constructors(void)
{
	halo_dc_boot_stage(255, 255, 255, "the constructors");
}
/* dc_status.c's, in a build made with --status */
void halo_dc_status_start(void) __attribute__((weak));
/* dc_stack.c's, in a build made with --stacks */
void halo_dc_stack_report_start(void) __attribute__((weak));
/* dc_watch_vblank.c's, in a build made with --watch-vblank */
void halo_dc_watch_vblank_start(void) __attribute__((weak));
/* dc_sample_profile.c (--sample-profile): its functions read from the disc */
void halo_dc_sample_profile_init(void) __attribute__((weak));

/* the game's thread (dc_status.c reports its state) */
kthread_t *halo_dc_game_thread = NULL;

void halo_dc_stack_paint(const char *label); /* dc_stack.c */
void halo_dc_raw_debug_output(void); /* dc_stub.c */
void halo_dc_save_store_init(void); /* dc_save_store.c */

static void *game_thread(void *unused)
{
	(void)unused;
	halo_dc_boot_stage(255, 255, 0, "the game's thread");
	halo_dc_stack_paint("game main");
	return (void *)(intptr_t)halo_game_main();
}

int main(int argc, char **argv)
{
	/* (at the default priority: an attribute's 0 is the highest, above every
	other thread the game and its platform layer have) */
	kthread_attr_t attributes = { .stack_size = GAME_THREAD_STACK_SIZE, .prio = PRIO_DEFAULT, .label = "halo main" };
	kthread_t *thread;
	void *result = NULL;

	(void)argc;
	(void)argv;
#ifdef HALO_DC_NO_SERIAL_DEBUG
	/* (a release build writes nothing to the serial port: the W5500 board is on it, and the cable was never used for debug) */
	dbgio_disable();
#else
	halo_dc_raw_debug_output();
#endif
	halo_dc_boot_stage(255, 0, 0, "main");
#if defined(HALO_DC_ONE_PROGRAM)
	{
		/* port: the one program (phase OP1): a restart's hand-over block, read before anything takes the heap; a
		network mode handed over takes its section now (dc_one_program.c) */
		int halo_dc_one_program_boot(void);

		halo_dc_one_program_boot();
	}
#endif
	halo_dc_screen_log_init();
#ifdef HALO_DC_HEAP_STRICT_SELFTEST
	{
		/* three refused heap blocks, each named once (--heap-strict-selftest, dc_heap_strict.c) */
		void halo_dc_heap_strict_selftest(void);

		halo_dc_heap_strict_selftest();
	}
#endif
#ifdef HALO_DC_NATIVE_SELFTEST
	/* the native rasterizer kernels against their C references (--native-selftest) */
	dc_native_selftest();
#endif
#ifdef HALO_DC_ANIMATION_SELFTEST
	/* the encoded animations through the game's readers (--animation-selftest) */
	dc_animation_selftest();
#endif
	halo_dc_save_store_init();
	halo_dc_boot_stage(255, 128, 0, "the saves");
#ifdef HALO_DC_BUG_REPORT
	{
		/* port: the bug report's hooks and the disc's maps hash (phase BR1, dc_bug_report.c) */
		void halo_dc_bug_report_start(void);

		halo_dc_bug_report_start();
	}
#endif
	halo_dc_perf_overlay_init();
#if defined(HALO_DC_VMU_PROFILER) || defined(HALO_DC_VMU_SCORES)
	{
		/* port: the VMU threads (build.py --vmu-profiler, --vmu-scores: dc_vmu_profiler.c, dc_vmu_scores.c). Not in any
		other build: no code, no symbol */
#ifdef HALO_DC_VMU_PROFILER
		void halo_dc_vmu_profiler_start(void);

		halo_dc_vmu_profiler_start();
#endif
#ifdef HALO_DC_VMU_SCORES
		void halo_dc_vmu_scores_start(void);

		halo_dc_vmu_scores_start();
#endif
	}
#endif
#ifdef HALO_DC_DCLOAD_CONSOLE
	{
		void halo_dc_dcload_guard_start(void); /* dc_dcload_guard.c: --dcload-console's run cap and watchdogs */

		halo_dc_dcload_guard_start();
	}
#endif
	if (halo_dc_sample_profile_init)
		halo_dc_sample_profile_init();
	if (halo_dc_status_start)
		halo_dc_status_start();
	if (halo_dc_watch_vblank_start)
		halo_dc_watch_vblank_start();
	if (halo_dc_stack_report_start)
		halo_dc_stack_report_start();
#ifdef HALO_DC_PROBE_STACK_PHASE
	/* (PROBE, phase N137, build.py --data-sets: the stack from a 16 KB aligned block, its top at
	HALO_DC_PROBE_STACK_PHASE bytes into a 16 KB window, so its hot top sits on the operand cache's sets the A/B
	chose; both builds of an A/B allocate the same block, so the heap after it is the same) */
	{
		/* (a variable, not a constant: both builds of the A/B have the same code, so the same layout) */
		static volatile uint32_t stack_phase __attribute__((section(".data.n137_stack_phase"))) =
			HALO_DC_PROBE_STACK_PHASE;
		extern void *memalign(size_t alignment, size_t size);
		uint8_t *block = memalign(16 * 1024, GAME_THREAD_STACK_SIZE + 16 * 1024);

		if (block)
			attributes.stack_ptr = block + (stack_phase & 0x3fe0);
		dbglog(DBG_INFO, "halo: N137 stack %p..%p\n", attributes.stack_ptr,
			(uint8_t *)attributes.stack_ptr + GAME_THREAD_STACK_SIZE);
	}
#endif
	thread = thd_create_ex(&attributes, game_thread, NULL);
	halo_dc_game_thread = thread;
	if (!thread)
	{
		dbglog(DBG_CRITICAL, "halo: stop: no memory for the game's %d KB stack\n", GAME_THREAD_STACK_SIZE / 1024);
		return 1;
	}
	thd_join(thread, &result);
#if defined(HALO_DC_ONE_PROGRAM)
	{
		/* port: (the one program, phase OP1) a restart the game's thread ended itself for: its exec, from here */
		void halo_dc_one_program_exec(void);

		halo_dc_one_program_exec();
	}
#endif
	return (int)(intptr_t)result;
}
