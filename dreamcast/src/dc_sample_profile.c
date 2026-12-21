/*
DC_SAMPLE_PROFILE.C

A sampling profile of the game's thread in real time, in a build made with
--sample-profile (build.py): TMU1's interrupt, SAMPLE_HZ times a second,
counts where the thread it interrupted was: the program counter, and
separately the return address (pr); and when the game thread is blocked,
what it waits on (a semaphore, a mutex, the PVR) and in which line. Flycast's
interpreter profile counts instructions and can't see waiting; this counts
time, in the JIT or on a console. (It was a thread sleeping 1 ms until
2026-10-20: KOS wakes a sleeper at its scheduler's tick, so it took about
140 samples a second, each at the tick the sound thread wakes on.)

It starts at frame SAMPLE_START_FRAME (a --route build: at the route's
begin) and, after SAMPLE_SECONDS (a route's: at its end), prints
"sample pc ADDRESS COUNT" and "sample pr ADDRESS COUNT" lines (the profile
format dreamcast/tools/profile_report.py reads, once the prefix is cut).

For a console with no serial cable it also counts by function: the disc
holds the program's function addresses (PROFFN.BIN, sorted, which
make_disc.sh writes from halo.elf: dreamcast/tools/profile_symbols.py), and
each sample of the game thread is counted under its function and the bench
line the game was in (dc_bench.h: tick, preparation, ...). The sound thread
is sampled too when it was the one running, and when the game thread is
blocked, what it waits on (the mutex, semaphore or condition: its address,
which the host names from halo.elf, and KOS's wait message). At the end the
perf overlay (--perf-overlay) shows the counts as QR codes in place of the
bench line's (the game goes on; the codes stay): `bench.py hardware
--photo FILE` reads them back and names the functions (the H2 pages).
*/

#include <kos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_DC_SAMPLE_PROFILE

#include "dc_aica_sound.h"
#include "dc_bench.h"
#ifdef HALO_DC_DCLOAD_CONSOLE
#include <dc/fs_dcload.h>
#endif

#ifndef SAMPLE_START_FRAME /* (build.py --sample-profile-window) */
#define SAMPLE_START_FRAME 300
#endif
#ifndef SAMPLE_SECONDS
#define SAMPLE_SECONDS 20
#endif
#define ROUTE_MAXIMUM_SECONDS 900 /* (a route that never ends: its pages anyway) */
#define SAMPLE_HZ 1000
#define SLOTS 8192 /* a power of two */
#define FUNCTIONS_FILE "/cd/PROFFN.BIN"

extern kthread_t *halo_dc_game_thread; /* dc_main.c */
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
extern const char halo_dc_build_commit[], halo_dc_build_scene[];
void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count); /* dc_perf_overlay.c */

/* the sound thread (dsound_sdl.c's clock thread, which calls in at its start) */
static kthread_t *sound_thread;

void halo_dc_sample_profile_sound_thread(void)
{
	sound_thread = thd_get_current();
}

/* what the game thread waits on, when a sample finds it blocked: its
wait_msg (KOS: "PVR wait ready", "sem_wait", "cond_wait", ...), its wait
object and the bench line it was in */
#define WAITS 24
static struct { const char *message; void *object; int line; unsigned long count; } waits[WAITS];

static void wait_count(const char *message, void *object, int line)
{
	int index;

	for (index = 0; index < WAITS; index++)
	{
		if ((waits[index].message == message && waits[index].object == object && waits[index].line == line) ||
			!waits[index].message)
		{
			waits[index].message = message;
			waits[index].object = object;
			waits[index].line = line;
			waits[index].count++;
			return;
		}
	}
}

/* the samples: the game thread's, those with it blocked, the sound
thread's, any other thread's */
static volatile unsigned long samples, blocked, sound_samples, other_samples;

/* dsound_sdl.c's tally of sound packets decoded on the SH-4 */
extern unsigned long halo_dc_sound_decoded[6];
extern const char *halo_dc_sound_decoded_name;

/* (from the heap, when sampling starts: in .bss they would push the image
into the fixed regions) */
static uint32_t (*pcs)[2], (*prs)[2];
/* by function: the game thread's (key: its line << 24 | the function + 1),
its return addresses' (the function + 1) and the sound thread's */
static uint32_t (*by_line)[2], (*by_caller)[2], (*by_sound)[2];

/* (from TMU1's interrupt: at most PROBES slots looked at, the key spread by
a multiplicative hash. Indexed by the address itself, a function's program
counters filled runs of slots, a new one walked a run to its end, and on
a console every slot looked at is a cache miss: the Damnation profile
disc hung at frame 420, its interrupt longer than its period (2026-10-22).
A sample that finds no slot is counted in table_overflow) */
#define PROBES 64
static volatile unsigned long table_overflow, interrupt_overruns;

static void count(uint32_t (*table)[2], uint32_t address)
{
	uint32_t index = (address * 2654435761u) >> (32 - 13) & (SLOTS - 1);
	int probe;

	for (probe = 0; probe < PROBES; probe++, index = (index + 1) & (SLOTS - 1))
	{
		if (table[index][0] == address || !table[index][0])
		{
			table[index][0] = address;
			table[index][1]++;
			return;
		}
	}
	table_overflow++;
}

static void print_table(const char *name, uint32_t (*table)[2])
{
	int index;

	for (index = 0; index < SLOTS; index++)
		if (table[index][0])
			printf("sample %s %08lx %lu\n", name, (unsigned long)table[index][0], (unsigned long)table[index][1]);
}

/* port: (N96) under dcload-ip each printed line is a round trip with interrupts off, so a table goes out packed,
"sample NAME KEY:COUNT ..." (hex keys, decimal counts), about 30 to a line: every slot, not only the pages' words.
(N134: in Flycast too, after the full pc and pr tables, so the timing model's run gives the same tables as the console's) */
static void print_packed(const char *name, uint32_t (*table)[2])
{
	char line[480];
	int index, used = 0;

	for (index = 0; index < SLOTS; index++)
	{
		if (!table[index][0])
			continue;
		if (!used)
			used = snprintf(line, sizeof(line), "sample %s", name);
		used += snprintf(line + used, sizeof(line) - used, " %lx:%lu", (unsigned long)table[index][0],
			(unsigned long)table[index][1]);
		if (used > (int)sizeof(line) - 32)
		{
			printf("%s\n", line);
			used = 0;
		}
	}
	if (used)
		printf("%s\n", line);
}

/* ---------- the functions (PROFFN.BIN: a count, then their addresses, sorted) */

static uint32_t *functions;
static long function_count;

/* main(), before the game's threads (dc_main.c): read mid-game, the file's
reads raced the game's own streaming from the disc and hung the sampler */
void halo_dc_sample_profile_init(void)
{
	const char *path = FUNCTIONS_FILE;
	file_t file;
	uint32_t count = 0;

#ifdef HALO_DC_DCLOAD_CONSOLE
	/* port: (N96) under dcload-ip the disc is the base disc, whose PROFFN.BIN (if any) is another program's: the
	table comes from /pc (dc-tool-ip -m), the program's own, or the pages count by address */
	if (dcload_type == DCLOAD_TYPE_IP)
		path = "/pc/proffn.bin";
#endif
	file = fs_open(path, O_RDONLY);
	if (file == FILEHND_INVALID)
	{
		printf("halo: sample profile: no %s: the pages count by address\n", path);
		return;
	}
	if (fs_read(file, &count, 4) == 4 && count && count < 0x100000 && (functions = malloc(count * 4)) &&
		fs_read(file, functions, count * 4) == (ssize_t)(count * 4))
	{
		function_count = (long)count;
		printf("halo: sample profile: %ld functions\n", function_count);
	}
	else
	{
		free(functions);
		functions = NULL;
		printf("halo: sample profile: %s unreadable\n", path);
	}
	fs_close(file);
}

/* the function holding address, + 1 (0: none) */
static uint32_t function_of(uint32_t address)
{
	long low = 0, high = function_count - 1;

	if (!function_count || address < functions[0])
		return 0;
	while (low < high)
	{
		long middle = (low + high + 1) / 2;

		if (functions[middle] <= address)
			low = middle;
		else
			high = middle - 1;
	}
	return (uint32_t)low + 1;
}

/* mutex_unlock's callers (the linker wraps it in this build): a count of
each return address, printed with the samples */
#define UNLOCK_CALLERS 64
static struct { void *caller; unsigned long count; } unlock_callers[UNLOCK_CALLERS];
static volatile int counting_unlocks;

int __real_mutex_unlock(mutex_t *m);
int __wrap_mutex_unlock(mutex_t *m)
{
	if (counting_unlocks && thd_get_current() == halo_dc_game_thread)
	{
		void *caller = __builtin_return_address(0);
		int index;

		for (index = 0; index < UNLOCK_CALLERS; index++)
		{
			if (unlock_callers[index].caller == caller || !unlock_callers[index].caller)
			{
				unlock_callers[index].caller = caller;
				unlock_callers[index].count++;
				break;
			}
		}
	}
	return __real_mutex_unlock(m);
}

/* each thread's CPU time at the window's start, by thread id */
#define THREADS 32
static uint64_t thread_start[THREADS];

static int thread_snapshot(kthread_t *thread, void *unused)
{
	(void)unused;
	if (thread->tid >= 0 && thread->tid < THREADS)
		thread_start[thread->tid] = thd_get_cpu_time(thread);
	return 0;
}

/* each thread's CPU time in the window (taken at its end: the printing
after it is not the window's) */
static uint64_t thread_used[THREADS];

static int thread_sum(kthread_t *thread, void *window)
{
	if (thread->tid >= 0 && thread->tid < THREADS)
	{
		thread_used[thread->tid] = thd_get_cpu_time(thread) - thread_start[thread->tid];
		*(uint64_t *)window += thread_used[thread->tid];
	}
	return 0;
}

static int thread_report(kthread_t *thread, void *window)
{
	uint64_t used = 0;

	if (thread->tid >= 0 && thread->tid < THREADS)
		used = thread_used[thread->tid];
	printf("halo: sample profile: thread %d \"%s\" prio %d: %5.1f%% of the window\n", (int)thread->tid,
		thread->label, (int)thread->prio, 100.0 * (double)used / (double)*(uint64_t *)window);
	return 0;
}

/* dc_bench.c stops the game's thread at its next frame when this is set */
volatile int halo_dc_freeze_requested;

/* ---------- the pages (H2): what a photo of the screen reads back

Each page: "H2 c=COMMIT s=SCENE p=I/N" and then words. The first page's:
n= the game thread's samples (it was running), b= those it was blocked,
sn= the sound thread's (it was running), on= any other's, ms= the window,
fr= its frames, ov= samples that found no slot in a table, ir= interrupts
that took over a fifth of their period (eight stop the sampling); W<line><kind><object>.<count> a wait (line a letter of
LINE_LETTERS, S for the sound thread's own, kind a digit of wait_kinds, the
object's address in hex); T<id>:<label>.<permille> a thread's CPU share;
a=<the sound thread's traffic in the window> (dc_aica_traffic: updates,
voices, starts, ring KB, silence KB, read KB, cache KB, commands, DMA KB, underruns, restarts, bridges, steals, the
longest gap between updates in ms). The other
pages' words: <line><function, hex>.<count> the game thread's samples by
line and function, R<function>.<count> its return addresses', A<function>.
<count> the sound thread's (the function: an index into PROFFN.BIN, + 1;
with no file, an address's hex and a "@" before it) */
#define PROFILE_PAGES 6
#define PAGE_BYTES 205 /* (dc_qr.h's 213, less room) */
static const char LINE_LETTERS[] = "xtpsoehdrS"; /* dc_bench.h's lines, in order (S: the sound thread's waits) */
static const char *const wait_kinds[] =
{
	"mutex_lock", "mutex_lock_timed", "sem_wait", "sem_wait_timed", "cond_wait", "cond_wait_timed", "thd_sleep",
};
static char page_text[PROFILE_PAGES][PAGE_BYTES + 8];
static int pages_used, page_used;
static volatile int pages_ready;

static void page_word(const char *word)
{
	int length = (int)strlen(word);

	if (pages_used && page_used + 1 + length <= PAGE_BYTES)
	{
		page_used += snprintf(page_text[pages_used - 1] + page_used, PAGE_BYTES + 8 - page_used, " %s", word);
		return;
	}
	if (pages_used == PROFILE_PAGES)
		return;
	pages_used++;
	page_used = snprintf(page_text[pages_used - 1], PAGE_BYTES + 8, "H2 c=%s s=%s p=%d/#", halo_dc_build_commit,
		halo_dc_build_scene, pages_used);
	page_used += snprintf(page_text[pages_used - 1] + page_used, PAGE_BYTES + 8 - page_used, " %s", word);
}

static char function_word_buffer[24];

static const char *function_word(char prefix, uint32_t function, uint32_t samples)
{
	snprintf(function_word_buffer, sizeof(function_word_buffer), function_count ? "%c%lx.%lu" : "%c@%lx.%lu",
		prefix, (unsigned long)function, (unsigned long)samples);
	return function_word_buffer;
}

/* the heaviest of a table whose key passes match (taken out of it: count
zeroed); 0 when none is left */
static uint32_t heaviest(uint32_t (*table)[2], uint32_t match_mask, uint32_t match, uint32_t *samples)
{
	int index, best = -1;

	for (index = 0; index < SLOTS; index++)
		if (table[index][1] && (table[index][0] & match_mask) == match &&
			(best < 0 || table[index][1] > table[best][1]))
			best = index;
	if (best < 0)
		return 0;
	*samples = table[best][1];
	table[best][1] = 0;
	return table[best][0];
}

static void words_of(uint32_t (*table)[2], char prefix, uint32_t match_mask, uint32_t match, int most)
{
	uint32_t key, samples;

	while (most-- > 0 && (key = heaviest(table, match_mask, match, &samples)))
	{
#ifdef HALO_DC_SAMPLE_LINES
		/* (the lines' table holds blocks of code: an address, "@") */
		if (table == by_line)
		{
			snprintf(function_word_buffer, sizeof(function_word_buffer), "%c@%lx.%lu", prefix,
				(unsigned long)(key & 0xffffff), (unsigned long)samples);
			page_word(function_word_buffer);
			continue;
		}
#endif
		page_word(function_word(prefix, key & 0xffffff, samples));
	}
}

static int thread_word(kthread_t *thread, void *window)
{
	uint64_t used = 0;
	unsigned long permille;
	char word[40], label[8];
	int index;

	if (thread->tid >= 0 && thread->tid < THREADS)
		used = thread_used[thread->tid];
	permille = (unsigned long)(1000 * used / *(uint64_t *)window);
	if (permille < 5)
		return 0;
	/* (the label's first letters, without spaces or the page's separators) */
	for (index = 0; index < 6 && thread->label[index]; index++)
	{
		char c = thread->label[index];

		label[index] = (c == ' ' || c == '.' || c == ':' || c == '[' || c == ']') ? '_' : c;
	}
	label[index] = 0;
	snprintf(word, sizeof(word), "T%d:%s.%lu", (int)thread->tid, label, permille);
	page_word(word);
	return 0;
}

static void pages_make(unsigned long window_ms, unsigned long frames, const struct dc_aica_traffic *traffic,
	uint64_t cpu_window)
{
	char word[96];
	int index, line, page;
#ifdef HALO_DC_SAMPLE_DRAW
	/* (--sample-profile draw: the draw lines first and deeper, the callers
	after them; the words that do not fit the pages are the last lines'.
	--sample-profile lines: each a line's 32-byte block of code, not its
	function) */
	static const signed char line_order[] =
	{
		DC_BENCH_LINE_STRUCTURE, DC_BENCH_LINE_OBJECTS, DC_BENCH_LINE_EFFECTS, DC_BENCH_LINE_HUD, -1,
		DC_BENCH_LINE_TICK, DC_BENCH_LINE_PREP, DC_BENCH_LINE_OTHER, DC_BENCH_LINE_SOUND, DC_BENCH_LINE_PRESENT,
	};
#ifdef HALO_DC_SAMPLE_LINES
	static const unsigned char line_most[] = { 18, 20, 20, 3, 10, 2, 2, 1, 1, 1 };
#else
	static const unsigned char line_most[] = { 14, 14, 16, 5, 16, 3, 3, 2, 2, 2 };
#endif
	enum { SOUND_MOST = 2, CALLERS_IN_ORDER = 1 };
#else
	static const signed char line_order[] =
	{
		DC_BENCH_LINE_TICK, DC_BENCH_LINE_PREP, DC_BENCH_LINE_OTHER, DC_BENCH_LINE_SOUND, DC_BENCH_LINE_PRESENT,
		DC_BENCH_LINE_STRUCTURE, DC_BENCH_LINE_OBJECTS, DC_BENCH_LINE_EFFECTS, DC_BENCH_LINE_HUD,
	};
	static const unsigned char line_most[] = { 16, 14, 6, 6, 4, 4, 4, 4, 3 };
	enum { SOUND_MOST = 14, CALLERS_IN_ORDER = 0 };
#endif

	snprintf(word, sizeof(word), "n=%lu b=%lu sn=%lu on=%lu ms=%lu fr=%lu ov=%lu ir=%lu", samples, blocked,
		sound_samples, other_samples, window_ms, frames, table_overflow, interrupt_overruns);
	page_word(word);
	for (index = 0; index < WAITS && waits[index].message; index++)
	{
		int kind;

		for (kind = 0; kind < (int)(sizeof(wait_kinds) / sizeof(wait_kinds[0])); kind++)
			if (!strcmp(waits[index].message, wait_kinds[kind]))
				break;
		line = waits[index].line;
		snprintf(word, sizeof(word), "W%c%d%lx.%lu", line >= 0 && line <= DC_BENCH_LINE_COUNT ? LINE_LETTERS[line] : '?',
			kind, (unsigned long)(uintptr_t)waits[index].object, waits[index].count);
		page_word(word);
	}
	if (cpu_window)
		thd_each(thread_word, &cpu_window);
	snprintf(word, sizeof(word), "a=%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu", traffic->updates,
		traffic->voices, traffic->starts, traffic->ring_bytes / 1024, traffic->silence_bytes / 1024,
		traffic->read_bytes / 1024, traffic->cache_bytes / 1024, traffic->commands, traffic->dma_bytes / 1024,
		traffic->underruns, traffic->restarts, traffic->bridges, traffic->steals, traffic->gap_most_us / 1000);
	page_word(word);
	/* (the next words on a page of their own) */
	page_used = PAGE_BYTES;
	for (index = 0; index < (int)sizeof(line_order); index++)
	{
		line = line_order[index];
		/* (-1: the callers, in their place in the order) */
		if (line < 0)
		{
			words_of(by_caller, 'R', 0, 0, line_most[index]);
			continue;
		}
		words_of(by_line, LINE_LETTERS[line], 0xff000000u, (uint32_t)line << 24, line_most[index]);
		if (line == DC_BENCH_LINE_PREP)
			words_of(by_sound, 'A', 0, 0, SOUND_MOST);
	}
	if (!CALLERS_IN_ORDER)
		words_of(by_caller, 'R', 0, 0, 12);
	/* (the page count in each page's "p=I/#") */
	for (page = 0; page < pages_used; page++)
	{
		char *mark = strstr(page_text[page], "/#");

		if (mark)
			mark[1] = (char)('0' + pages_used);
		printf("halo: sample profile: page %d: %s\n", page + 1, page_text[page]);
	}
}

/* the game thread, each frame (dc_bench.c): the pages on the screen once
they are made. The game goes on (the overlay draws them every frame): 0,
no freeze */
int halo_dc_sample_profile_frame(void)
{
	static int shown;
	const char *texts[PROFILE_PAGES];
	int page;

	if (!pages_ready || shown)
		return 0;
	for (page = 0; page < pages_used; page++)
		texts[page] = page_text[page];
	halo_dc_perf_overlay_qr_pages(texts, pages_used);
	shown = 1;
	return 0;
}

/* the last lines, for a console with no serial cable and no perf overlay:
the screen log shows them (--screen-log), a photo is the profile. Each
line: a program counter and its samples, then a return address (pr) and
its */
#define TOP 10
static void top_take(uint32_t (*table)[2], uint32_t *address, uint32_t *samples)
{
	int index, best = -1;

	for (index = 0; index < SLOTS; index++)
		if (table[index][1] && (best < 0 || table[index][1] > table[best][1]))
			best = index;
	*address = best < 0 ? 0 : table[best][0];
	*samples = best < 0 ? 0 : table[best][1];
	if (best >= 0)
		table[best][1] = 0;
}

static void top_print(void)
{
	uint32_t total = 0;
	int index, line;

	for (index = 0; index < SLOTS; index++)
		total += pcs[index][1];
	printf("TOP %d of %lu samples: pc n | pr n\n", TOP, (unsigned long)total);
	for (line = 0; line < TOP; line++)
	{
		uint32_t pc, pc_samples, pr, pr_samples;

		top_take(pcs, &pc, &pc_samples);
		top_take(prs, &pr, &pr_samples);
		printf("%08lx %4lu | %08lx %4lu\n", (unsigned long)pc, (unsigned long)pc_samples, (unsigned long)pr,
			(unsigned long)pr_samples);
	}
	printf("sound decoded: %lu cache, %lu conv, %lu other\n", halo_dc_sound_decoded[3], halo_dc_sound_decoded[4],
		halo_dc_sound_decoded[0] + halo_dc_sound_decoded[1] + halo_dc_sound_decoded[2] + halo_dc_sound_decoded[5]);
	printf("last: %.48s\n", halo_dc_sound_decoded_name ? halo_dc_sound_decoded_name : "-");
}

/* the counts, from TMU1's interrupt (SAMPLE_HZ): whichever thread it
interrupted, where; and what the game thread and the sound thread wait on */
static void sample_interrupt(irq_t source, irq_context_t *context, void *unused)
{
	kthread_t *game = halo_dc_game_thread, *running = thd_get_current();
	int line = dc_bench_current_line();
	uint64_t entered = timer_us_gettime64();

	(void)source;
	(void)unused;
	timer_clear(TMU1);
	if (running == game)
	{
		samples++;
		count(pcs, context->pc);
		count(prs, context->pr);
#ifdef HALO_DC_SAMPLE_LINES
		count(by_line, ((uint32_t)line << 24) | (context->pc & 0xffffe0));
#else
		count(by_line, ((uint32_t)line << 24) | (function_count ? function_of(context->pc) : context->pc & 0xffffff));
#endif
		count(by_caller, function_count ? function_of(context->pr) : context->pr & 0xffffff);
	}
	else if (running == sound_thread && sound_thread)
	{
		sound_samples++;
		count(by_sound, function_count ? function_of(context->pc) : context->pc & 0xffffff);
	}
	else
	{
		other_samples++;
	}
	if (game->state == STATE_WAIT)
	{
		blocked++;
		wait_count(game->wait_msg ? game->wait_msg : "(no message)", game->wait_obj, line);
	}
	/* (the sound thread's waits but its sleep between updates) */
	if (sound_thread && sound_thread->state == STATE_WAIT && sound_thread->wait_obj != (void *)0xffffffff)
		wait_count(sound_thread->wait_msg ? sound_thread->wait_msg : "(no message)", sound_thread->wait_obj,
			DC_BENCH_LINE_COUNT);
	/* (an interrupt that takes a fifth of its period counts as an overrun;
	after eight the sampling stops, so it can never hold the console up) */
	if (timer_us_gettime64() - entered > 1000000 / SAMPLE_HZ / 5 && ++interrupt_overruns >= 8)
		timer_stop(TMU1);
}

static void *sampler(void *unused)
{
	uint64_t started;
	unsigned long first_frame, window_ms, window_frames;
	uint64_t cpu_window;
	struct dc_aica_traffic traffic_start, traffic;

	(void)unused;
#if defined(HALO_DC_ROUTE) && HALO_DC_ROUTE != 3 && HALO_DC_ROUTE != 4 /* (the views: the window from frame 300) */
	while (dc_bench_route_state() == 0 || !halo_dc_game_thread)
		thd_sleep(100);
#else
	while (halo_dc_frames_presented < SAMPLE_START_FRAME || !halo_dc_game_thread)
		thd_sleep(100);
#endif
	pcs = calloc(SLOTS, sizeof(*pcs));
	prs = calloc(SLOTS, sizeof(*prs));
	by_line = calloc(SLOTS, sizeof(*by_line));
	by_caller = calloc(SLOTS, sizeof(*by_caller));
	by_sound = calloc(SLOTS, sizeof(*by_sound));
	if (!pcs || !prs || !by_line || !by_caller || !by_sound)
	{
		printf("halo: sample profile: no memory\n");
		return NULL;
	}
	first_frame = halo_dc_frames_presented;
	printf("halo: sample profile: started at frame %lu\n", first_frame);
	thd_each(thread_snapshot, NULL);
	dc_aica_traffic.gap_most_us = 0;
	traffic_start = dc_aica_traffic;
	counting_unlocks = 1;
	started = timer_ms_gettime64();
	/* (TMU1 is KOS's spare timer: TMU0 schedules, TMU2 is the clock) */
	irq_set_handler(EXC_TMU1_TUNI1, sample_interrupt, NULL);
	timer_prime(TMU1, SAMPLE_HZ, 1);
	timer_clear(TMU1);
	timer_start(TMU1);
#if defined(HALO_DC_ROUTE) && HALO_DC_ROUTE != 3 && HALO_DC_ROUTE != 4 /* (the views: the window from frame 300) */
	while (dc_bench_route_state() == 1 && timer_ms_gettime64() - started < ROUTE_MAXIMUM_SECONDS * 1000)
		thd_sleep(100);
#else
	thd_sleep(SAMPLE_SECONDS * 1000);
#endif
	timer_stop(TMU1);
	window_ms = (unsigned long)(timer_ms_gettime64() - started);
	window_frames = halo_dc_frames_presented - first_frame;
	cpu_window = 0;
	thd_each(thread_sum, &cpu_window);
	counting_unlocks = 0;
	traffic = dc_aica_traffic;
	traffic.updates -= traffic_start.updates;
	traffic.voices -= traffic_start.voices;
	traffic.starts -= traffic_start.starts;
	traffic.ring_bytes -= traffic_start.ring_bytes;
	traffic.silence_bytes -= traffic_start.silence_bytes;
	traffic.read_bytes -= traffic_start.read_bytes;
	traffic.cache_bytes -= traffic_start.cache_bytes;
	traffic.commands -= traffic_start.commands;
	traffic.dma_bytes -= traffic_start.dma_bytes;
	traffic.underruns -= traffic_start.underruns;
	traffic.restarts -= traffic_start.restarts;
	traffic.bridges -= traffic_start.bridges;
	traffic.steals -= traffic_start.steals;
	printf("halo: sample profile: done at frame %lu\n", halo_dc_frames_presented);
	{
		int index;

		for (index = 0; index < UNLOCK_CALLERS && unlock_callers[index].caller; index++)
			printf("halo: sample profile: mutex_unlock from %p: %lu\n", unlock_callers[index].caller,
				unlock_callers[index].count);
		for (index = 0; index < WAITS && waits[index].message; index++)
			printf("halo: sample profile: wait %s on %p in line %d: %lu\n", waits[index].message, waits[index].object,
				waits[index].line, waits[index].count);
	}
	{
		/* (every thread's time in the window, the idle thread's too: the
		shares add up to the whole) */
		if (cpu_window)
			thd_each(thread_report, &cpu_window);
#ifdef HALO_DC_DCLOAD_CONSOLE
		if (dcload_type == DCLOAD_TYPE_IP)
		{
			/* (by_line's keys: the line << 24 | the function's index + 1 in proffn.bin, or the pc's low 24 bits) */
			print_packed("pc", pcs);
			print_packed("pr", prs);
			print_packed("line", by_line);
			print_packed("sound", by_sound);
			print_packed("caller", by_caller);
		}
		else
#endif
		{
			print_table("pc", pcs);
			print_table("pr", prs);
			print_packed("line", by_line);
			print_packed("sound", by_sound);
			print_packed("caller", by_caller);
		}
		printf("halo: sample profile: printed\n");
		pages_make(window_ms, window_frames, &traffic, cpu_window);
	}
	top_print();
#ifdef HALO_DC_PERF_OVERLAY
	/* (the game thread shows the pages: dc_bench.c) */
	pages_ready = 1;
#else
	/* (the game stops presenting: the screen log's stall screen then shows
	the table and stays, for a photo) */
	halo_dc_freeze_requested = 1;
#endif
	return NULL;
}

__attribute__((constructor))
static void sampler_start(void)
{
	/* (above the game's thread: a higher priority is a lower number) */
	kthread_attr_t attributes = { .stack_size = 8192, .prio = PRIO_DEFAULT - 2, .label = "sample profile" };

	thd_create_ex(&attributes, sampler, NULL);
}

#else

void halo_dc_sample_profile_sound_thread(void) {}

#endif
