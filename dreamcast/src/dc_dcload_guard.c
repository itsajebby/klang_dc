/*
DC_DCLOAD_GUARD.C

port: build.py --dcload-console only (never a play disc): a bench sent over
dcload-ip (an internal note) that hangs would keep the console busy after the
Mac's tool gave up, and only the reset button would recover it. This file keeps
the run bounded, three ways:

1. a run cap: the run leaves for dcload-ip after its expected length plus a
   margin, from the first frame (build.py --dcload-run-cap SECONDS; by default
   twice the A/B windows' length at 0.12 s a frame, or 600 s for a bench that
   does not end), or a normal end after HALO_DC_DCLOAD_FRAMES frames
   (build.py --dcload-frames N: a bench with no A/B windows or route);
2. a progress watchdog: a thread that checks the frame counter and the game's
   tick counter both advance. A boot that shows no frame in
   HALO_DC_DCLOAD_BOOT_SECONDS, or either counter stopped for
   HALO_DC_DCLOAD_HANG_SECONDS, prints a "hang:" line (frame, tick, phase, the
   game thread's program counter) and leaves for dcload-ip;
3. optionally (build.py --dcload-hw-watchdog) the SH-4's watchdog timer,
   which the thread keeps from overflowing: a hang with interrupts off, where
   no thread runs, resets the processor (see an internal note for what the
   console does then).

It prints "heartbeat:" every 5 s, so the Mac can tell a quiet program from a
dead one (dcload_run.py). Everything goes to dcload's console in one write at
a time (halo_dc_dcload_write: a dcload call is not reentrant).

Phase RS (2026-11-19, dc_dcload_return.c): a dcload call the Mac never answers
(the host gone) ends the program back at dcload-ip after
HALO_DC_DCLOAD_HOST_SECONDS; and every sixth heartbeat's place (every third
with --dcload-quiet) is a look for dcload_run.py's request to leave, which ends
the program as a finished bench does ('leave:' line).
*/

#ifdef HALO_DC_DCLOAD_CONSOLE

#include <kos.h>
#include <dc/dcload.h>
#include <dc/fs_dcload.h>
#include <dc/wdt.h>
#include <dc/ubc.h>
#include <dc/pvr.h>
#include <dc/maple.h>
#include <dc/spu.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifndef HALO_DC_DCLOAD_HANG_SECONDS
#define HALO_DC_DCLOAD_HANG_SECONDS 15
#endif
#ifndef HALO_DC_DCLOAD_BOOT_SECONDS
#define HALO_DC_DCLOAD_BOOT_SECONDS 300
#endif
#ifndef HALO_DC_DCLOAD_RUN_SECONDS
#define HALO_DC_DCLOAD_RUN_SECONDS 0 /* (0: from the A/B windows, else 600) */
#endif
#ifndef HALO_DC_DCLOAD_FRAMES
#define HALO_DC_DCLOAD_FRAMES 0 /* (0: the run ends where the bench does: its A/B windows or its route) */
#endif
#define PLAIN_RUN_SECONDS 600
#define MINIMUM_RUN_SECONDS 120
#define MILLISECONDS_A_FRAME 120 /* (the cap's idea of a frame: the 4-view benches read 65 to 100) */
#define GUARD_INTERVAL_MILLISECONDS 250 /* (the watchdog timer's longest period is 1.34 s) */
#ifdef HALO_DC_DCLOAD_QUIET
#define HEARTBEAT_MILLISECONDS 30000 /* (--dcload-quiet: each line is a ~40 ms stall; dcload_run.py --heartbeat-gap 90) */
#define LEAVE_LOOK_BEATS 3            /* (every third beat's place: 60 s between beats there, under the Mac's 90) */
#else
#define HEARTBEAT_MILLISECONDS 5000
#define LEAVE_LOOK_BEATS 6            /* (every sixth: 10 s between beats there, under the Mac's 20) */
#endif

extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
volatile int halo_dc_dcload_done_request;               /* read by dc_bench_frame: the game thread leaves by exit(0) */
extern volatile unsigned long halo_dc_ticks_total;      /* dc_bench.c (dc_bench_tick) */
extern volatile int halo_dc_ticks_frozen;               /* the forced hang's "tick" kind */
int halo_dc_bench_phase(void);                           /* dc_bench.c: the bench's current line */
unsigned long halo_dc_bench_expected_frames(void);       /* dc_bench.c: the A/B windows' frames, or 0 */
extern kthread_t *halo_dc_game_thread;                   /* dc_main.c */
void halo_dc_dcload_write(const char *text, int length); /* dc_stub.c */
unsigned long halo_dc_pads_connected(void);              /* dc_maple.c: a mask, a bit a port */
const char *halo_dc_scene_file(const char *path);         /* dc_stub.c */
void halo_dc_dcload_return_start(void);                  /* dc_dcload_return.c */
int halo_dc_dcload_leave_requested(void);
int halo_dc_dcload_host_seconds(void);
extern volatile unsigned long halo_dc_dcload_call_max_us;
void arch_real_exit(int code) __attribute__((noreturn)); /* KOS's startup.S, not in a header */

#ifdef HALO_DC_PERF_HEADLESS
/* phase BM's DPQ2 (dc_stub.c): the writes made while the bench measures are held and sent in its report's window. The guard's
heartbeat is one of them. The leave look (a dcload open) is made by the game thread at its report too; a thread that is not
reporting (a long load, a hang) is covered by the guard doing either itself after GUARD_HOLD_AGED_MS */
void halo_dc_print_hold_end(void);
int halo_dc_print_hold_is_on(void);
void halo_dc_print_hold_aged(unsigned long milliseconds);
#define GUARD_HOLD_AGED_MS 12000UL /* (under the Mac's 20 s heartbeat gap) */
static volatile unsigned long long look_due_ms;      /* a leave look the game thread has not made yet (0: none) */
static volatile unsigned long long leave_asked_ms;   /* the look found the request: the game thread is to leave (0: none) */
#endif

/* one line to dcload's console, whole */
static void say(const char *format, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *format, ...)
{
	char line[256];
	va_list arguments;
	int length;

	va_start(arguments, format);
	length = vsnprintf(line, sizeof(line), format, arguments);
	va_end(arguments);
	if (length > (int)sizeof(line) - 1)
		length = (int)sizeof(line) - 1;
	halo_dc_dcload_write(line, length);
}

static unsigned long long now_ms(void)
{
	return timer_ms_gettime64();
}

#ifdef HALO_DC_DCLOAD_HANG_TEST
static int hang_test_at_exit(void);
#endif

/* port (EXH, 2026-12-03): every way back to dcload-ip (the game's exit(0) through dc_stub.c's halo_dc_exited, the guard's
leave below). Until now it was KOS's exit: arch_shutdown, the whole shutdown (sound, maple, the G2 DMA, the PVR, the file
systems) with the program's threads still running and interrupts on for its first half, the sound thread above the
game's priority. It never finished: every good return of the 2,105 logged since 11-05 is an assertion at its end
(fs_shutdown closes a /cd file whose fs_iso9660 mutex was destroyed a step before: mutex.c:149, the "stack trace at exit"
of every log) and KOS's abort, which is what went back to dcload-ip. Four times since 12-01 (2-view fights, the sound
thread mid-transfer: "sound DMA quiet after 1 ms" in all four, against 10 of the 170 that came back) it hung before
that assertion with nothing more said, dcload-ip silent, until the reset button.
Now the abort is the exit, without the shutdown before it: interrupts off (no thread runs again), the PVR, maple's DMA
and the sound CPU stopped, as KOS's arch_abort does (the host-gone leave, dc_dcload_return.c, has always left that way,
and dcload-ip's own reboot command leaves with less), and arch_real_exit: dcload-ip's EXIT (one packet, nothing awaited)
and its start. Under the SH-4's watchdog, armed as interrupts go off and stopped just before the EXIT: a step that waits
for ever (the G2 bus held) resets the processor 1.34 s later (power-on reset), and the BIOS boots the base disc, dcload-ip,
again. In --dcload-console builds only (no play or release build has this file). */
void halo_dc_dcload_exit(int code) __attribute__((noreturn));

void halo_dc_dcload_exit(int code)
{
	irq_disable();
	/* (the longest period: 256 counts of 5.25 ms; a power-on reset, the state the BIOS boots from) */
	wdt_enable_watchdog(0, WDT_CLK_DIV_4096, WDT_RST_POWER_ON);
#ifdef HALO_DC_DCLOAD_HANG_TEST
	if (hang_test_at_exit())
		for (;;)
			;
#endif
	ubc_shutdown();
	PVR_SET(PVR_RESET, PVR_RESET_ALL);
	PVR_SET(PVR_RESET, PVR_RESET_NONE);
	maple_dma_stop();
	spu_disable();
	wdt_disable();
	arch_real_exit(code);
}

/* leaving: the sound's DMA let finish, then the exit above (the program's own handlers and stdio are not run: the program
may be hung inside one) */
static void leave(void)
{
	unsigned long dc_aica_sound_quiet_dma(void); /* dc_aica_sound.c */

#ifdef HALO_DC_PERF_HEADLESS
	halo_dc_print_hold_end();
#endif
	if (dcload_type != DCLOAD_TYPE_IP)
	{
		say("guard: not under dcload-ip: staying\n");
		return;
	}
	say("guard: sound DMA quiet after %lu ms, back to dcload-ip\n", dc_aica_sound_quiet_dma());
	halo_dc_dcload_exit(1);
}

#ifdef HALO_DC_PERF_HEADLESS
/* the game thread's report window (dc_bench.c): the leave look the guard left for it */
void halo_dc_dcload_guard_report(void)
{
	if (look_due_ms)
	{
		look_due_ms = 0;
		if (halo_dc_dcload_leave_requested())
		{
			halo_dc_print_hold_end();
			say("leave: the host asked the program to leave at frame %lu tick %lu phase %d, back to dcload-ip\n",
				halo_dc_frames_presented, halo_dc_ticks_total, halo_dc_bench_phase());
			leave_asked_ms = now_ms();
			halo_dc_dcload_done_request = 1;
		}
	}
}
#endif

static void *guard(void *unused)
{
	unsigned long long start = now_ms(), first_frame = 0, last_beat = 0;
	unsigned long long frames_moved = 0, ticks_moved = 0;
	unsigned long frames_last = 0, ticks_last = 0, cap_seconds;
	int tick_check = 1;
	unsigned long pads_seen = 0, pads_now, pads_said = 0, beats = 0;

	(void)unused;
#ifdef HALO_DC_DCLOAD_NO_TICK_CHECK
	tick_check = 0;
#endif
	frames_moved = ticks_moved = start;
	for (;;)
	{
		unsigned long long now;
		unsigned long frames, ticks;

		thd_sleep(GUARD_INTERVAL_MILLISECONDS);
#ifdef HALO_DC_DCLOAD_HW_WDT
		wdt_pet();
#endif
		now = now_ms();
#ifdef HALO_DC_PERF_HEADLESS
		halo_dc_print_hold_aged(GUARD_HOLD_AGED_MS);
		if (leave_asked_ms)
		{
			if (now - leave_asked_ms > 10000)
			{
				say("leave: the game thread did not leave in 10 s\n");
				leave();
				return NULL;
			}
		}
		else if (look_due_ms && now - look_due_ms > GUARD_HOLD_AGED_MS)
		{
			/* (the game thread is not reporting: the look as it was made before the hold) */
			look_due_ms = 0;
			if (halo_dc_dcload_leave_requested())
			{
				halo_dc_print_hold_end();
				say("leave: the host asked the program to leave at frame %lu tick %lu phase %d t=%lu, back to dcload-ip\n",
					halo_dc_frames_presented, halo_dc_ticks_total, halo_dc_bench_phase(), (unsigned long)((now - start) / 1000));
				halo_dc_dcload_done_request = 1;
				leave_asked_ms = now;
			}
		}
#endif
		frames = halo_dc_frames_presented;
		ticks = halo_dc_ticks_total;
		if (frames != frames_last)
		{
			frames_last = frames;
			frames_moved = now;
			if (!first_frame)
				first_frame = now;
		}
		if (ticks != ticks_last)
		{
			ticks_last = ticks;
			ticks_moved = now;
		}
		/* (a controller removed pauses the game, as on the Xbox: the tick holds and the frames go on, 2026-11-12. That is
		a pause, not a hang: the tick watchdog waits for the controller to come back, and says so once; a stall of the
		frames is a hang whatever the controllers are doing) */
		pads_now = halo_dc_pads_connected();
		pads_seen |= pads_now;
		if ((pads_seen & ~pads_now) != 0)
		{
			ticks_moved = now;
			if ((pads_seen & ~pads_now) != pads_said)
			{
				pads_said = pads_seen & ~pads_now;
				say("guard: controller(s) %02lx removed: the game pauses, the tick watchdog waits\n", pads_said);
			}
		}
		else if (pads_said)
		{
			pads_said = 0;
			say("guard: controllers back\n");
		}
		if (now - last_beat >= HEARTBEAT_MILLISECONDS)
		{
			last_beat = now;
			/* (phase RS: in this beat's place, one look for dcload_run.py's request to leave, so the dcload calls, and the
			time they take from the game, are as many as before. The request ends the run as a finished bench does) */
			if (++beats % LEAVE_LOOK_BEATS == 0)
			{
#ifdef HALO_DC_PERF_HEADLESS
				if (halo_dc_print_hold_is_on())
				{
					if (!look_due_ms && !leave_asked_ms)
						look_due_ms = now;
				}
				else
#endif
				if (halo_dc_dcload_leave_requested())
				{
					say("leave: the host asked the program to leave at frame %lu tick %lu phase %d t=%lu, back to dcload-ip\n",
						frames, ticks, halo_dc_bench_phase(), (unsigned long)((now - start) / 1000));
					halo_dc_dcload_done_request = 1;
					thd_sleep(10000);
					say("leave: the game thread did not leave in 10 s\n");
					leave();
					return NULL;
				}
			}
			else
				say("heartbeat: frame=%lu tick=%lu phase=%d t=%lu call_max_ms=%lu\n", frames, ticks, halo_dc_bench_phase(),
					(unsigned long)((now - start) / 1000), (halo_dc_dcload_call_max_us + 999) / 1000);
		}
		if (!first_frame)
		{
			if (now - start > HALO_DC_DCLOAD_BOOT_SECONDS * 1000ULL)
			{
#ifdef HALO_DC_PERF_HEADLESS
				halo_dc_print_hold_end();
#endif
				say("hang: kind=boot frame=0 tick=%lu phase=%d stalled_s=%lu\n", ticks, halo_dc_bench_phase(),
					(unsigned long)((now - start) / 1000));
				leave();
				return NULL;
			}
			continue;
		}
		{
			unsigned long frames_still = (unsigned long)((now - frames_moved) / 1000);
			unsigned long ticks_still = (unsigned long)((now - ticks_moved) / 1000);
			const char *kind = frames_still >= HALO_DC_DCLOAD_HANG_SECONDS ? "frames"
				: tick_check && ticks_still >= HALO_DC_DCLOAD_HANG_SECONDS ? "ticks" : NULL;

			if (kind)
			{
#ifdef HALO_DC_PERF_HEADLESS
				halo_dc_print_hold_end();
#endif
				kthread_t *game = halo_dc_game_thread;

				say("hang: kind=%s frame=%lu tick=%lu phase=%d stalled_s=%lu game_pc=0x%08lx game_pr=0x%08lx\n", kind, frames,
					ticks, halo_dc_bench_phase(), !strcmp(kind, "frames") ? frames_still : ticks_still,
					game ? (unsigned long)game->context.pc : 0UL, game ? (unsigned long)game->context.pr : 0UL);
				/* (every thread's state, pc, pr and what it waits on, and whether malloc's mutex is held: the 2026-11-12
				hang on a controller's unplug showed the game thread's pc and nothing else; say() takes no lock) */
				{
					extern int malloc_irq_safe(void);
					int tid;

					say("hang: malloc mutex %s\n", malloc_irq_safe() ? "free" : "HELD");
					for (tid = 1; tid < 40; tid++)
					{
						kthread_t *thread = thd_by_tid(tid);

						if (thread)
							say("hang: thread %d %.20s prio %d state %d pc=0x%08lx pr=0x%08lx wait=%s\n", tid, thread->label,
								(int)thread->prio, (int)thread->state, (unsigned long)thread->context.pc,
								(unsigned long)thread->context.pr, thread->wait_msg ? thread->wait_msg : "-");
					}
				}
				leave();
				return NULL;
			}
		}
		/* (a plain bench's end: build.py --dcload-frames N, so a scene with no A/B windows or route also hands the console
		back; the last 'qr:' lines are the bench's answer) */
		if (HALO_DC_DCLOAD_FRAMES && frames >= HALO_DC_DCLOAD_FRAMES)
		{
#ifdef HALO_DC_PERF_HEADLESS
			halo_dc_print_hold_end();
#endif
			say("done: %lu frames, back to dcload-ip\n", frames);
			/* (the game thread leaves by exit(0), as an A/B's end does: shutting KOS down under a running game thread
			trips the sound driver's assertion and aborts; found on the console 2026-11-04. If it does not within 10 s,
			it is hung: leave anyway) */
			halo_dc_dcload_done_request = 1;
			thd_sleep(10000);
			say("done: the game thread did not leave in 10 s\n");
			leave();
			return NULL;
		}
		/* (the cap: from the first frame; counted once, the expected length being known only after boot) */
		cap_seconds = HALO_DC_DCLOAD_RUN_SECONDS;
		if (!cap_seconds)
		{
			unsigned long expected = halo_dc_bench_expected_frames();

			cap_seconds = expected ? 2 * expected * MILLISECONDS_A_FRAME / 1000 : PLAIN_RUN_SECONDS;
			if (cap_seconds < MINIMUM_RUN_SECONDS && expected)
				cap_seconds = MINIMUM_RUN_SECONDS;
		}
		if (now - first_frame > cap_seconds * 1000ULL)
		{
#ifdef HALO_DC_PERF_HEADLESS
			halo_dc_print_hold_end();
#endif
			say("cap: the run passed its %lu s cap at frame %lu tick %lu phase %d without finishing\n", cap_seconds, frames,
				ticks, halo_dc_bench_phase());
			leave();
			return NULL;
		}
	}
	return NULL;
}

#ifdef HALO_DC_DCLOAD_HANG_TEST
static void hang_test_read(void);
#endif

/* main(), before the game's thread */
void halo_dc_dcload_guard_start(void)
{
	kthread_t *thread;

	/* (not under dcload-ip, in a Flycast check: the same thread, its lines on the serial port, no leaving) */
#ifdef HALO_DC_DCLOAD_HW_WDT
	/* (the longest period: 256 counts of 5.25 ms; the thread pets it every 250 ms) */
	wdt_enable_watchdog(0, WDT_CLK_DIV_4096, HALO_DC_DCLOAD_HW_WDT);
#endif
#ifdef HALO_DC_DCLOAD_HANG_TEST
	hang_test_read();
#endif
	halo_dc_dcload_return_start();
	thread = thd_create(true, guard, NULL);
	say("guard: %s (hang %d s, boot %d s, host %d s%s)\n", thread ? "started" : "NOT started", HALO_DC_DCLOAD_HANG_SECONDS,
		HALO_DC_DCLOAD_BOOT_SECONDS, halo_dc_dcload_host_seconds(),
#ifdef HALO_DC_DCLOAD_HW_WDT
		", hardware watchdog on"
#else
		""
#endif
	);
}

#ifdef HALO_DC_DCLOAD_HANG_TEST
/* build.py --dcload-hang-test: hangtest.txt ("KIND FRAME": loop, interrupts on; sleep; ticks, the tick counter stops and
the frames go on; irq, interrupts off: only the hardware watchdog can end it) names the game thread's frame that hangs;
exit (EXH, its frame not read) hangs the way back to dcload-ip, interrupts off, once its watchdog is armed */
static int test_kind;
static unsigned long test_frame;

static void hang_test_read(void)
{
	char kind[16] = "";
	FILE *file = fopen(halo_dc_scene_file("/cd/hangtest.txt"), "r");

	if (!file)
		return;
	if (fscanf(file, "%15s %lu", kind, &test_frame) == 2)
		test_kind = !strcmp(kind, "loop") ? 1 : !strcmp(kind, "sleep") ? 2 : !strcmp(kind, "ticks") ? 3
			: !strcmp(kind, "irq") ? 4 : !strcmp(kind, "exit") ? 5 : 0;
	fclose(file);
	say("guard: forced hang %s at frame %lu\n", test_kind ? kind : "(unknown kind)", test_frame);
}

static int hang_test_at_exit(void)
{
	return test_kind == 5;
}

void halo_dc_dcload_hang_test(unsigned long frame)
{
	if (!test_kind || test_kind == 5 || frame != test_frame)
		return;
	switch (test_kind)
	{
	case 1:
		for (;;)
			;
	case 2:
		for (;;)
			thd_sleep(1000);
	case 3:
		halo_dc_ticks_frozen = 1;
		break;
	default:
		irq_disable();
		for (;;)
			;
	}
}
#endif

#endif
