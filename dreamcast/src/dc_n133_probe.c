/*
DC_N133_PROBE.C

PROBE (phase N133, --probe-define HALO_DC_PROBE_N133 with HALO_DC_PROBE_N132; never in a shipping build): where the
console's frame goes besides the game thread's own work, frame by frame, at any number of views.
an internal note (TX1), an internal note.

- Every interrupt: KOS's handler of each code that has one gets this probe's in front of it (as CLB's census,
  dc_clb_probe.c), which times the handler in CPU cycles (the performance counter KOS runs as its ns clock, PRFC0) and
  sees whether it switched threads (a preemption).
- Every block: genwait_wait, which KOS's semaphores, mutexes, condition variables, thd_sleep and the PVR's waits all
  reach, is wrapped at the link (build.py): the time a thread spends in it, by its message ("sem_wait", "PVR wait
  ready", "thd_sleep", ...), the game thread's and the others' apart.
- Every thread's run: the time between two of the probe's observations (an interrupt's start and end, a block's start
  and end) is charged to the thread that ran it, split by whether the game thread was ready (a preemption: time the game
  lost) or blocked (time it gave away).
- Per frame (dc_bench.c's N132 rows): interrupt us and count, the game thread's blocked us and count, other threads' us
  while the game was ready and while it was blocked, and preemptions. The game thread's blocks and preemptions are also
  events in N132's ring (dc_pvr.c), so the timeline has them beside the PVR's.
- Once, at frame N133_KOS_FRAME: KOS's own costs on its hot paths, in cycles (n133k: lines).
- At the report: per interrupt code, per wait message and per thread, the run's totals (n133i:, n133w:, n133t:).
dreamcast/tools/n133_timeline.py reads it.
*/

#include <kos.h>
#include <arch/irq.h>
#include <dc/perfctr.h>
#include <dc/sq.h>
#include <dc/asic.h>
#include <kos/genwait.h>
#include <kos/thread.h>
#include <kos/sem.h>
#include <kos/mutex.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_DC_PROBE_N133

#define N133 __attribute__((used, noinline))

void halo_dc_n132_probe_event(int type, int arg, uint64_t ns); /* (dc_pvr.c) */
enum { N133_BLOCK_B = 11, N133_BLOCK_E, N133_PREEMPT, N133_RESUME };

static int counter_works = 1;

static inline uint32_t cycles(void)
{
	/* (PMCTR0's low word: KOS runs PRFC0 as its ns clock, elapsed cycles; 21 s a wrap, intervals are shorter. An
	emulator without the counter, Flycast: the TMU clock, 5 ns a cycle) */
	if (__builtin_expect(counter_works, 1))
		return *(volatile uint32_t *)0xff100008;
	return (uint32_t)(timer_ns_gettime64() / 5);
}

/* ---------- threads */

#define THREADS 24
static struct thread_row
{
	kthread_t *thread;
	int tid, prio;
	char label[20];
	uint64_t ready, blocked; /* (cycles run while the game thread was ready, blocked) */
	unsigned long blocks;
	uint64_t blocked_self; /* (cycles it spent in genwait) */
} threads[THREADS];
/* (where an interrupt found a thread other than the game's and the idle one: its tid and PC, the first SAMPLES) */
#define SAMPLES 8192
static uint32_t samples[SAMPLES];
static unsigned long sample_count;
static int thread_rows;
static kthread_t *game_thread;
static volatile int game_blocked;
static kthread_t *seen; /* (the thread that ran since `since`; NULL: unknown, a block's switch) */
static uint32_t since;

/* this frame's, read and cleared by halo_dc_n133_frame */
static struct
{
	uint32_t irq, irq_count, block, block_count, other_ready, other_blocked, preempts, sound_ready, poll;
} frame;
#define FRAME_FIELDS 9

static struct thread_row *row_of(kthread_t *thread)
{
	int index;

	for (index = 0; index < thread_rows; index++)
		if (threads[index].thread == thread)
			return &threads[index];
	if (thread_rows == THREADS)
		return &threads[THREADS - 1];
	threads[thread_rows].thread = thread;
	threads[thread_rows].tid = thread->tid;
	threads[thread_rows].prio = thread->prio;
	strncpy(threads[thread_rows].label, thread->label, sizeof(threads[thread_rows].label) - 1);
	{
		char *c;

		/* (one word in the report) */
		for (c = threads[thread_rows].label; *c; c++)
			if (*c == ' ' || *c == '=')
				*c = '_';
	}
	return &threads[thread_rows++];
}

/* (interrupts off) the time since the last observation charged to the thread that ran it */
static void charge(uint32_t now, kthread_t *running)
{
	kthread_t *ran = seen ? seen : running;
	uint32_t spent = now - since;

	since = now;
	if (!ran || !game_thread)
		return;
	if (ran == game_thread)
		return;
	if (game_blocked)
	{
		row_of(ran)->blocked += spent;
		frame.other_blocked += spent;
	}
	else
	{
		row_of(ran)->ready += spent;
		frame.other_ready += spent;
		/* (a thread above the game's priority: the sound thread, dc_aica_sound.c) */
		if (ran->prio < PRIO_DEFAULT)
			frame.sound_ready += spent;
	}
}

/* ---------- interrupts */

static irq_cb_t chained[0x900 >> 5];
static struct
{
	unsigned long count;
	uint64_t cycles;
	uint32_t most;
} codes[0x900 >> 5];

N133 static void interrupt(irq_t code, irq_context_t *context, void *data)
{
	int k = (int)(uintptr_t)data;
	uint32_t start = cycles(), spent;
	kthread_t *before = thd_current;

	charge(start, before);
	if (before && game_thread && before != game_thread && before->prio < PRIO_MAX && context && sample_count < SAMPLES)
		samples[sample_count++] = (context->pc & 0x00ffffff) | (uint32_t)(before->tid & 0xff) << 24;
	if (chained[k].hdl)
		chained[k].hdl(code, context, chained[k].data);
	spent = cycles() - start;
	codes[k].count++;
	codes[k].cycles += spent;
	if (spent > codes[k].most)
		codes[k].most = spent;
	frame.irq += spent;
	frame.irq_count++;
	if (thd_current != before && game_thread)
	{
		if (before == game_thread)
		{
			frame.preempts++;
			halo_dc_n132_probe_event(N133_PREEMPT, thd_current ? thd_current->tid : 0, 0);
		}
		else if (thd_current == game_thread && !game_blocked)
			halo_dc_n132_probe_event(N133_RESUME, before ? before->tid : 0, 0);
	}
	seen = thd_current;
	since = cycles();
}

/* ---------- the ASIC's events (inside its interrupts: each event's handler timed) */

#define ASIC_EVENTS (3 * 32)
static asic_evt_handler_entry_t asic_chained[ASIC_EVENTS];
static struct
{
	unsigned long count;
	uint64_t cycles;
	uint32_t most;
} asic_codes[ASIC_EVENTS];

N133 static void asic_event(uint32_t code, void *data)
{
	int k = (int)(uintptr_t)data;
	uint32_t start = cycles(), spent;

	if (asic_chained[k].hdl)
		asic_chained[k].hdl(code, asic_chained[k].data);
	spent = cycles() - start;
	asic_codes[k].count++;
	asic_codes[k].cycles += spent;
	if (spent > asic_codes[k].most)
		asic_codes[k].most = spent;
}

static void asic_install(void)
{
	int k;

	for (k = 0; k < ASIC_EVENTS; k++)
	{
		uint16_t code = (uint16_t)(((k / 32) << 8) | (k % 32));

		asic_chained[k] = asic_evt_set_handler(code, asic_event, (void *)(uintptr_t)k);
		if (!asic_chained[k].hdl)
			asic_evt_set_handler(code, NULL, NULL);
	}
}

/* ---------- KOS's polled waits (thd_poll: the GD-ROM's commands): the callback runs in every reschedule */

static struct
{
	unsigned long polls, calls;
	uint64_t cycles, blocked;
	uint32_t most;
} poll_total;

struct poll_wrap
{
	int (*cb)(void *);
	void *data;
};

N133 static int poll_timed(void *d)
{
	struct poll_wrap *wrap = d;
	uint32_t start = cycles(), spent;
	int result = wrap->cb(wrap->data);

	spent = cycles() - start;
	poll_total.calls++;
	poll_total.cycles += spent;
	if (spent > poll_total.most)
		poll_total.most = spent;
	frame.poll += spent;
	return result;
}

int __real_thd_poll(int (*cb)(void *), void *data, unsigned long timeout_ms);

N133 int __wrap_thd_poll(int (*cb)(void *), void *data, unsigned long timeout_ms)
{
	struct poll_wrap wrap = { cb, data };
	uint32_t start = cycles();
	int result = __real_thd_poll(poll_timed, &wrap, timeout_ms);

	poll_total.polls++;
	poll_total.blocked += cycles() - start;
	return result;
}

/* ---------- blocks */

#define MESSAGES 24
static struct
{
	const char *message;
	unsigned long game_count, other_count;
	uint64_t game_cycles, other_cycles;
	uint32_t game_most;
} messages[MESSAGES];
static int message_rows;

static int message_of(const char *message)
{
	int index;

	for (index = 0; index < message_rows; index++)
		if (messages[index].message == message)
			return index;
	if (message_rows == MESSAGES)
		return MESSAGES - 1;
	messages[message_rows].message = message;
	return message_rows++;
}

int __real_genwait_wait(void *obj, const char *mesg, unsigned int timeout);

N133 int __wrap_genwait_wait(void *obj, const char *mesg, unsigned int timeout)
{
	kthread_t *me = thd_current;
	uint32_t start, spent;
	int state, result, index, game;

	if (irq_inside_int() || !me)
		return __real_genwait_wait(obj, mesg, timeout);
	game = me == game_thread;
	state = irq_disable();
	index = message_of(mesg);
	start = cycles();
	charge(start, me);
	seen = NULL;
	if (game)
	{
		game_blocked = 1;
		halo_dc_n132_probe_event(N133_BLOCK_B, index, 0);
	}
	irq_restore(state);
	result = __real_genwait_wait(obj, mesg, timeout);
	state = irq_disable();
	{
		uint32_t now = cycles();

		/* (who ran while this thread waited: the last observation's, or the idle thread's if none) */
		charge(now, me);
		spent = now - start;
	}
	seen = me;
	if (game)
	{
		game_blocked = 0;
		frame.block += spent;
		frame.block_count++;
		messages[index].game_count++;
		messages[index].game_cycles += spent;
		if (spent > messages[index].game_most)
			messages[index].game_most = spent;
		halo_dc_n132_probe_event(N133_BLOCK_E, index, 0);
	}
	else
	{
		struct thread_row *row = row_of(me);

		row->blocks++;
		row->blocked_self += spent;
		messages[index].other_count++;
		messages[index].other_cycles += spent;
	}
	irq_restore(state);
	return result;
}

/* ---------- KOS's costs (once) */

#define N133_KOS_FRAME 120
static volatile uint32_t sink;

static uint32_t cost_of(void (*test)(void), int runs)
{
	uint32_t best = 0xffffffff;
	int run;

	for (run = 0; run < runs; run++)
	{
		uint32_t start = cycles(), spent;

		test();
		spent = cycles() - start;
		if (spent < best)
			best = spent;
	}
	return best;
}

static semaphore_t test_semaphore;
static mutex_t test_mutex;
static uint8_t *test_buffer;
#define TEST_BYTES (128 * 1024)

static void t_empty(void) {}
static void t_us(void) { sink += (uint32_t)timer_us_gettime64(); }
static void t_ns(void) { sink += (uint32_t)timer_ns_gettime64(); }
static void t_ms(void) { sink += (uint32_t)timer_ms_gettime64(); }
static void t_irq(void) { int s = irq_disable(); irq_restore(s); }
static void t_sem(void) { sem_signal(&test_semaphore); sem_wait(&test_semaphore); }
static void t_mutex(void) { mutex_lock(&test_mutex); mutex_unlock(&test_mutex); }
static void t_pass(void) { thd_pass(); }
static void t_sq(void) { sq_lock(NULL); sq_unlock(); }
static void t_malloc(void) { void *p = malloc(64); sink += (uint32_t)(uintptr_t)p; free(p); }
static void t_wake(void) { genwait_wake_all(&test_semaphore); }
static void t_dirty(void) { memset(test_buffer, (int)sink, TEST_BYTES); }
static void t_wback(void)
{
	uintptr_t line;

	for (line = (uintptr_t)test_buffer; line < (uintptr_t)test_buffer + TEST_BYTES; line += 32)
		__asm__ __volatile__("ocbwb @%0" : : "r"(line) : "memory");
}
static void t_dirty_wback(void) { t_dirty(); t_wback(); }
static void t_flush(void) { dcache_flush_range((uintptr_t)test_buffer, TEST_BYTES); }
static void t_dirty_flush(void) { t_dirty(); t_flush(); }
static void t_inval(void) { dcache_inval_range((uintptr_t)test_buffer, TEST_BYTES); }

static void kos_costs(void)
{
	uint32_t empty, dirty;

	sem_init(&test_semaphore, 0);
	mutex_init(&test_mutex, MUTEX_TYPE_NORMAL);
	test_buffer = memalign(32, TEST_BYTES);
	empty = cost_of(t_empty, 50);
	printf("n133k: empty=%lu us64=%lu ns64=%lu ms64=%lu irq_pair=%lu sem_pair=%lu mutex_pair=%lu thd_pass=%lu "
		"sq_lock_pair=%lu malloc_free64=%lu genwait_wake_none=%lu\n", (unsigned long)empty,
		(unsigned long)(cost_of(t_us, 50) - empty), (unsigned long)(cost_of(t_ns, 50) - empty),
		(unsigned long)(cost_of(t_ms, 50) - empty), (unsigned long)(cost_of(t_irq, 50) - empty),
		(unsigned long)(cost_of(t_sem, 50) - empty), (unsigned long)(cost_of(t_mutex, 50) - empty),
		(unsigned long)(cost_of(t_pass, 50) - empty), (unsigned long)(cost_of(t_sq, 50) - empty),
		(unsigned long)(cost_of(t_malloc, 50) - empty), (unsigned long)(cost_of(t_wake, 50) - empty));
	if (test_buffer)
	{
		/* (128 KB: the TA sends' line-by-line writeback, --ta-send-lines, on clean and on dirty lines; KOS's
		dcache_flush_range and dcache_inval_range on the same) */
		dirty = cost_of(t_dirty, 5);
		printf("n133k: bytes=%d memset=%lu ocbwb_clean=%lu ocbwb_dirty=%lu flush_clean=%lu flush_dirty=%lu inval=%lu\n",
			TEST_BYTES, (unsigned long)dirty, (unsigned long)cost_of(t_wback, 5),
			(unsigned long)(cost_of(t_dirty_wback, 5) - dirty), (unsigned long)cost_of(t_flush, 5),
			(unsigned long)(cost_of(t_dirty_flush, 5) - dirty), (unsigned long)cost_of(t_inval, 5));
		free(test_buffer);
		test_buffer = NULL;
	}
	/* (an interrupt's whole cost, KOS's entry and exit with it: 0.4 s of a counted loop with interrupts on against
	off; the difference over the interrupts the probe counted in it) */
	{
		uint32_t on, off, count_before, count_after;
		int state, k;
		volatile uint32_t spin;

		count_before = 0;
		for (k = 0; k < (0x900 >> 5); k++)
			count_before += (uint32_t)codes[k].count;
		on = cycles();
		for (spin = 0; spin < 8000000; spin++)
			;
		on = cycles() - on;
		count_after = 0;
		for (k = 0; k < (0x900 >> 5); k++)
			count_after += (uint32_t)codes[k].count;
		state = irq_disable();
		off = cycles();
		for (spin = 0; spin < 8000000; spin++)
			;
		off = cycles() - off;
		irq_restore(state);
		printf("n133k: loop_on=%lu loop_off=%lu interrupts=%lu per_interrupt=%lu\n", (unsigned long)on,
			(unsigned long)off, (unsigned long)(count_after - count_before),
			count_after != count_before ? (unsigned long)((on - off) / (count_after - count_before)) : 0UL);
	}
}

/* ---------- the frame and the report (dc_bench.c) */

void halo_dc_n133_install(void)
{
	int state = irq_disable(), k;
	uint32_t first = *(volatile uint32_t *)0xff100008;
	volatile int spin;

	for (spin = 0; spin < 1000; spin++)
		;
	counter_works = *(volatile uint32_t *)0xff100008 != first;
	for (k = 0; k < (0x900 >> 5); k++)
	{
		chained[k] = irq_get_handler((irq_t)(k << 5));
		if (chained[k].hdl)
			irq_set_handler((irq_t)(k << 5), interrupt, (void *)(uintptr_t)k);
	}
	asic_install();
	since = cycles();
	irq_restore(state);
	printf("halo: n133: on (%s)\n", counter_works ? "the performance counter" : "the TMU clock");
}

/* (the game thread, at the bench's frame) this frame's sums, in us, cleared */
void halo_dc_n133_frame(unsigned long frame_number, uint16_t *out)
{
	int state = irq_disable();
	uint32_t values[FRAME_FIELDS];
	int index;

	if (!game_thread)
		game_thread = thd_current;
	charge(cycles(), thd_current);
	seen = thd_current;
	values[0] = frame.irq;
	values[1] = frame.irq_count * 200; /* (a count, not cycles: undone by the /200 below) */
	values[2] = frame.block;
	values[3] = frame.block_count * 200;
	values[4] = frame.other_ready;
	values[5] = frame.other_blocked;
	values[6] = frame.preempts * 200;
	values[7] = frame.sound_ready;
	values[8] = frame.poll;
	memset(&frame, 0, sizeof(frame));
	irq_restore(state);
	for (index = 0; out && index < FRAME_FIELDS; index++)
		out[index] = (uint16_t)(values[index] / 200 > 65535 ? 65535 : values[index] / 200);
	if (frame_number == N133_KOS_FRAME)
		kos_costs();
}

void halo_dc_n133_report(void)
{
	int k;

	for (k = 0; k < (0x900 >> 5); k++)
		if (codes[k].count)
			printf("n133i: code=%x count=%lu us=%lu most_us=%lu\n", k << 5, codes[k].count,
				(unsigned long)(codes[k].cycles / 200), (unsigned long)(codes[k].most / 200));
	for (k = 0; k < ASIC_EVENTS; k++)
		if (asic_codes[k].count)
			printf("n133a: event=%x count=%lu us=%lu most_us=%lu\n", ((k / 32) << 8) | (k % 32), asic_codes[k].count,
				(unsigned long)(asic_codes[k].cycles / 200), (unsigned long)(asic_codes[k].most / 200));
	printf("n133p: polls=%lu calls=%lu us=%lu most_us=%lu blocked_us=%lu\n", poll_total.polls, poll_total.calls,
		(unsigned long)(poll_total.cycles / 200), (unsigned long)(poll_total.most / 200),
		(unsigned long)(poll_total.blocked / 200));
	for (k = 0; k < message_rows; k++)
	{
		char name[24];
		int c;

		/* (one word in the report) */
		strncpy(name, messages[k].message ? messages[k].message : "?", sizeof(name) - 1);
		name[sizeof(name) - 1] = 0;
		for (c = 0; name[c]; c++)
			if (name[c] == ' ' || name[c] == '=')
				name[c] = '_';
		printf("n133w: index=%d message=%s game_count=%lu game_us=%lu game_most_us=%lu other_count=%lu other_us=%lu\n",
			k, name, messages[k].game_count,
			(unsigned long)(messages[k].game_cycles / 200), (unsigned long)(messages[k].game_most / 200),
			messages[k].other_count, (unsigned long)(messages[k].other_cycles / 200));
	}
	for (k = 0; k < thread_rows; k++)
		printf("n133t: tid=%d prio=%d label=%s ready_us=%lu blocked_us=%lu blocks=%lu waited_us=%lu\n", threads[k].tid,
			threads[k].prio, threads[k].label[0] ? threads[k].label : "-", (unsigned long)(threads[k].ready / 200),
			(unsigned long)(threads[k].blocked / 200), threads[k].blocks,
			(unsigned long)(threads[k].blocked_self / 200));
	/* (the samples: tid in the top byte, the PC's low 24 bits, 48 a line) */
	for (k = 0; k < (int)sample_count; k += 48)
	{
		char line[48 * 9 + 16];
		int length = snprintf(line, sizeof(line), "n133c:"), j;

		for (j = k; j < k + 48 && j < (int)sample_count; j++)
			length += snprintf(line + length, sizeof(line) - (unsigned long)length, " %lx", (unsigned long)samples[j]);
		printf("%s\n", line);
	}
	printf("n133: told\n");
}

#endif
