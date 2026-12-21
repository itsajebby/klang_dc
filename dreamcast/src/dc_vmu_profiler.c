/*
DC_VMU_PROFILER.C

The dev builds' profiler on a VMU's screen (build.py --vmu-profiler; an internal note; Falco
Girgis's vmu-profiler, dreamcast/third_party/vmu-profiler, supplies the polling thread). NEVER in a measuring build, a
hardware disc or the shipping disc: build.py refuses it with --perf-headless and --perf-overlay, and the A/B program that
prices it (--vmu-profiler-ab) is the one place it is built beside them.

For a playtest, the first page is the one that is shown most and reads at a glance:

	29.4          fps, over the last 2 s, in big figures
	5%LOW 14.2    the frame rate of the slowest 5% of the frames of the last 10 s
	WORST 187MS   the longest frame of the last 10 s
	[!]           a box in the corner for 3 s after any frame over 100 ms

then three pages from the bench line's own figures (each the mean of the last DC_BENCH_INTERVAL frames, 60): the frame,
tick, preparation, structure and objects lines; effects, HUD, sound, present and the rest; the heap free, the TA's KB and
the draws. A row of dots at the bottom right says which page it is. The pages cycle (fps 24 s, the others 10 s each; the user, 2026-11-12:
"about 4 times as long" as the first cycle's 6 and 2.5 s); --vmu-profiler-fps pins the first. With --vmu-scores also
built, the player's match score is one more page (24 s) of the cycle: a console has one VMU in the player's slot, and the
scores would otherwise never find a screen.

THE 5% LOW. The 95th percentile of the frame times of a ring of the last 512 frames at most and 10 s at most, by a counting
pass over 0.5 ms bins (not a sort): the bins are walked from the slowest down until the slowest 5% of the frames are
counted, and the bin reached is the frame time the other 95% beat. The window is 10 s because at 15 fps (4 views) it is
150 frames, whose slowest 5% is 8: a hitch lasting a second or two shows, and is gone in 10 s, where a single frame does
not swing the number (at 3 s, 45 frames, one frame would be the whole 5%); at 30 fps it is 300 frames, and the ring's 512
holds 10 s up to 51 fps.

COST. The game thread pays one call a frame (halo_dc_vmu_profiler_frame: a store to the ring, a counter, and a compare
against the 100 ms threshold) and one a bench interval (halo_dc_vmu_profiler_interval: a copy of 15 numbers). Everything
else is on the profiler's thread: it wakes 4 times a second, counts the ring, draws the picture and, only if the picture
changed, writes the VMU's screen (dc_vmu_screen.c: the Maple bus, under the saves' lock).

WHICH VMU. The first screen found by the Maple function LCD, not by the controller's type. With --vmu-scores also built, the
match scores skip it.
*/

#include <kos.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "dc_bench.h"
#include "dc_vmu_screen.h"
#include "vmu_profiler.h"


#define RING 512
#define WINDOW_US 10000000UL
#define FPS_US 2000000UL
#define BIN_US 500
#define BINS 512
#define SLOW_US 100000UL
#define SLOW_SHOWN_MS 3000
#define POLL_MS 500 /* (2 s fps text changes slowly; fewer Maple writes a second, 2026-11-12) */

#if defined(HALO_DC_VMU_SCORES) || defined(HALO_DC_VMU_SCORES_AB)
#define WITH_SCORES 1
#define PAGES 5 /* (the fps page, three of the bench line's, the scores) */
/* dc_vmu_scores.c: the match scores' picture for a controller port, into a canvas: 1 when there is one (the game has
published and a local player plays on the port), else 0 with the canvas untouched */
int halo_dc_vmu_scores_page(vmufb_t *canvas, int port);
#else
#define PAGES 4
#endif
#define CYCLE_FPS_MS 24000
#define CYCLE_OTHER_MS 10000

/* the interval's numbers, in the order dc_bench.c passes them */
enum
{
	V_FRAME, V_WORST, V_TICK, V_TICKS, V_PREP, V_STRUCTURE, V_OBJECTS, V_EFFECTS, V_HUD, V_SOUND, V_PRESENT, V_OTHER,
	V_HEAP_KB, V_TA_KB, V_DRAWS, V_COUNT
};

static uint32_t ring[RING];
static volatile uint32_t ring_head; /* frames recorded in all */
static volatile uint32_t slow_frames; /* frames over SLOW_US in all */
static volatile uint64_t slow_at_ms; /* when the last was */
static float interval[V_COUNT];
static volatile int interval_valid;
static uint16_t bins[BINS];

/* what a page change costs (2026-11-12: "the whole game hitched every time the VMU changed screens"): the worst frame
in the 250 ms after one, and the thread's longest compose and Maple write, each read and cleared by the bench line's
"vmu-sound:" print */
#define CHANGE_WATCH_MS 250
static volatile uint64_t change_at_ms;
static volatile uint32_t change_worst_us, compose_worst_us, present_worst_us, changes;

#ifdef HALO_DC_VMU_PROFILER_AB
/* (the A/B program: the profiler works in the windows with its bit set; the others are the baseline) */
#define PROFILER_ON() (DC_AB4(DC_AB4_VMU_PROFILER) != 0)
#else
#define PROFILER_ON() 1
#endif

/* ---------- the game thread's side */

void halo_dc_vmu_profiler_frame(unsigned long frame_us)
{
	if (!PROFILER_ON())
		return;
	ring[ring_head % RING] = (uint32_t)frame_us;
	ring_head++;
	if (change_at_ms && frame_us > change_worst_us && timer_ms_gettime64() - change_at_ms < CHANGE_WATCH_MS)
		change_worst_us = (uint32_t)frame_us;
	if (frame_us > SLOW_US)
	{
		slow_frames++;
		slow_at_ms = timer_ms_gettime64();
	}
}

#ifdef HALO_DC_BUG_REPORT
/* port: the ring, for the bug report's frame summary (phase BR1, dc_bug_report.c): read only */
void halo_dc_vmu_profiler_ring(const uint32_t **out, uint32_t *head, uint32_t *size)
{
	*out = ring;
	*head = ring_head;
	*size = RING;
}
#endif

void halo_dc_vmu_profiler_cost(unsigned long *changed, unsigned long *change_worst_ms10, unsigned long *compose_us,
	unsigned long *present_us)
{
	*changed = changes;
	*change_worst_ms10 = change_worst_us / 100;
	*compose_us = compose_worst_us;
	*present_us = present_worst_us;
	changes = 0;
	change_worst_us = compose_worst_us = present_worst_us = 0;
}

void halo_dc_vmu_profiler_interval(const float *values, int count)
{
	int index;

	if (!PROFILER_ON())
		return;
	for (index = 0; index < count && index < V_COUNT; index++)
		interval[index] = values[index];
	interval_valid = 1;
}

/* ---------- the profiler's thread */

struct window
{
	int frames;
	unsigned fps10;       /* the last 2 s, tenths of a frame a second */
	unsigned low10;       /* the 5% low, tenths of a frame a second */
	unsigned worst_ms;
	unsigned slow_in_window;
};

static void measure(struct window *window)
{
	uint32_t head = ring_head, total = head < RING ? head : RING, index;
	uint64_t sum = 0, fps_sum = 0;
	unsigned fps_frames = 0, counted = 0, worst_us = 0, slow = 0, want, seen = 0, bin;

	memset(window, 0, sizeof(*window));
	memset(bins, 0, sizeof(bins));
	for (index = 1; index <= total; index++)
	{
		uint32_t frame_us = ring[(head - index) % RING];

		if (sum + frame_us > WINDOW_US && counted)
			break;
		sum += frame_us;
		counted++;
		bin = frame_us / BIN_US;
		bins[bin < BINS ? bin : BINS - 1]++;
		if (frame_us > worst_us)
			worst_us = frame_us;
		if (frame_us > SLOW_US)
			slow++;
		if (fps_sum < FPS_US)
		{
			fps_sum += frame_us;
			fps_frames++;
		}
	}
	window->frames = (int)counted;
	if (!counted || !fps_sum)
		return;
	window->fps10 = (unsigned)(((uint64_t)fps_frames * 10000000ULL) / fps_sum);
	window->worst_ms = (worst_us + 500) / 1000;
	window->slow_in_window = slow;
	/* the slowest 5% of the frames, counted from the slowest bin down: the bin that reaches it is the frame time the
	other 95% beat (its upper edge: the slower reading) */
	want = (counted + 19) / 20;
	for (bin = BINS; bin-- > 0;)
	{
		seen += bins[bin];
		if (seen >= want)
		{
			window->low10 = 20000U / (bin + 1);
			break;
		}
	}
}

/* the tenths of value (a float like 29.43 -> "29.4"), without printf's floating point */
static void tenths(char *text, size_t size, float value)
{
	int whole = (int)(value * 10.0f + 0.5f);

	if (whole < 0)
		whole = 0;
	snprintf(text, size, "%d.%d", whole / 10, whole % 10);
}

static void tenths_unsigned(char *text, size_t size, unsigned value10)
{
	snprintf(text, size, "%u.%u", value10 / 10, value10 % 10);
}

static void dots(vmufb_t *canvas, int page)
{
	int index;

#ifdef HALO_DC_VMU_FPS_ONLY
	(void)canvas;
	(void)page;
	(void)index;
	return; /* (one fixed screen: no page dots) */
#endif

	for (index = 0; index < PAGES; index++)
	{
		if (index == page)
			halo_dc_vmu_rect(canvas, 36 + index * 3, 29, 2, 2, 1);
		else
			halo_dc_vmu_pixel(canvas, 36 + index * 3, 30, 1);
	}
}

static void page_fps(vmufb_t *canvas, const struct window *window, int slow_marker)
{
	char text[24], number[16];

	if (window->frames < 8)
	{
		halo_dc_vmu_text(canvas, 0, 2, "FPS");
		halo_dc_vmu_text(canvas, 0, 12, "WAITING FOR");
		halo_dc_vmu_text(canvas, 0, 20, "FRAMES");
		return;
	}
	if (window->fps10 >= 1000)
		snprintf(number, sizeof(number), "%u", (window->fps10 + 5) / 10);
	else
		tenths_unsigned(number, sizeof(number), window->fps10);
	halo_dc_vmu_figures(canvas, 0, 0, 2, number);
	tenths_unsigned(number, sizeof(number), window->low10);
	snprintf(text, sizeof(text), "5%%LOW %s", number);
	halo_dc_vmu_text(canvas, 0, 16, text);
#ifdef HALO_DC_VMU_FPS_ONLY
	/* (--vmu-fps-only, the release disc's screen: the fps and the 5% low, nothing else) */
	(void)slow_marker;
	return;
#endif
	if (window->worst_ms >= 1000)
	{
		tenths_unsigned(number, sizeof(number), (window->worst_ms + 50) / 100);
		snprintf(text, sizeof(text), "WORST %sS", number);
	}
	else
		snprintf(text, sizeof(text), "WORST %uMS", window->worst_ms);
	halo_dc_vmu_text(canvas, 0, 23, text);
	if (slow_marker)
	{
		/* (a frame over 100 ms in the last 3 s: a solid box with a gap for the stroke of a "!") */
		halo_dc_vmu_rect(canvas, 42, 0, 6, 11, 1);
		halo_dc_vmu_rect(canvas, 44, 2, 2, 5, 0);
		halo_dc_vmu_rect(canvas, 44, 8, 2, 2, 0);
	}
}

static void line(vmufb_t *canvas, int row, const char *name, float value, const char *tail)
{
	char text[24], number[16];

	tenths(number, sizeof(number), value);
	snprintf(text, sizeof(text), "%-3s%5s%s", name, number, tail);
	halo_dc_vmu_text(canvas, 0, row * 6, text);
}

static void page_lines(vmufb_t *canvas, int page)
{
	char text[24], number[16], ticks[16];

	if (!interval_valid)
	{
		halo_dc_vmu_text(canvas, 0, 12, "NO LINE YET");
		return;
	}
	if (page == 1)
	{
		line(canvas, 0, "FRM", interval[V_FRAME], "MS");
		tenths(number, sizeof(number), interval[V_TICK]);
		tenths(ticks, sizeof(ticks), interval[V_TICKS]);
		snprintf(text, sizeof(text), "TIK%sX%s", number, ticks);
		halo_dc_vmu_text(canvas, 0, 6, text);
		line(canvas, 2, "PRP", interval[V_PREP], "");
		line(canvas, 3, "STR", interval[V_STRUCTURE], "");
		line(canvas, 4, "OBJ", interval[V_OBJECTS], "");
	}
	else if (page == 2)
	{
		line(canvas, 0, "FX", interval[V_EFFECTS], "");
		line(canvas, 1, "HUD", interval[V_HUD], "");
		line(canvas, 2, "SND", interval[V_SOUND], "");
		line(canvas, 3, "PRS", interval[V_PRESENT], "");
		line(canvas, 4, "OTH", interval[V_OTHER], "");
	}
	else
	{
		snprintf(text, sizeof(text), "HEAP%5uK", (unsigned)interval[V_HEAP_KB]);
		halo_dc_vmu_text(canvas, 0, 0, text);
		snprintf(text, sizeof(text), "TA%7uK", (unsigned)(interval[V_TA_KB] + 0.5f));
		halo_dc_vmu_text(canvas, 0, 6, text);
		snprintf(text, sizeof(text), "DRAW%6u", (unsigned)(interval[V_DRAWS] + 0.5f));
		halo_dc_vmu_text(canvas, 0, 12, text);
	}
}

static int page_now(void)
{
#ifdef HALO_DC_VMU_PROFILER_FPS_ONLY
	return 0;
#else
#ifdef WITH_SCORES
	uint64_t at = timer_ms_gettime64() % (2 * CYCLE_FPS_MS + (PAGES - 2) * CYCLE_OTHER_MS);

	if (at < CYCLE_FPS_MS)
		return 0;
	if (at >= CYCLE_FPS_MS + (PAGES - 2) * CYCLE_OTHER_MS)
		return PAGES - 1;
	return 1 + (int)((at - CYCLE_FPS_MS) / CYCLE_OTHER_MS);
#else
	uint64_t at = timer_ms_gettime64() % (CYCLE_FPS_MS + (PAGES - 1) * CYCLE_OTHER_MS);

	if (at < CYCLE_FPS_MS)
		return 0;
	return 1 + (int)((at - CYCLE_FPS_MS) / CYCLE_OTHER_MS);
#endif
#endif
}

/* the picture last put on the VMU, and the screen's own failure to take it: tried again at the next poll */
static vmufb_t shown;
static int shown_valid;

static void draw(void)
{
	maple_device_t *screens[HALO_DC_VMU_SCREEN_MAX];
	vmufb_t canvas;
	struct window window;
	int page, marker, count;
	static int last_page = -1;
	uint64_t started, composed;

	if (!PROFILER_ON())
	{
		shown_valid = 0;
		return;
	}
	count = halo_dc_vmu_screens(screens, HALO_DC_VMU_SCREEN_MAX);
#ifndef HALO_DC_VMU_PROFILER_AB
	if (count < 1)
	{
		shown_valid = 0;
		return;
	}
#endif
	/* (the A/B program composes the picture with no screen too, as the console's slot is empty: the thread's work is
	priced, the Maple write is not) */
	started = timer_us_gettime64();
	measure(&window);
	page = page_now();
	if (page != last_page)
	{
		if (last_page >= 0)
		{
			change_worst_us = 0;
			change_at_ms = timer_ms_gettime64();
			changes++;
		}
		last_page = page;
	}
	marker = slow_frames && timer_ms_gettime64() - slow_at_ms < SLOW_SHOWN_MS;
	halo_dc_vmu_clear(&canvas);
#ifdef WITH_SCORES
	if (page == PAGES - 1 && count > 0 && halo_dc_vmu_scores_page(&canvas, halo_dc_vmu_screen_port(screens[0])))
	{
		/* (the match scores' picture whole: no dots on it) */
	}
	else
	{
		if (page == PAGES - 1)
			page = 0; /* (no scores yet, or none for this port: the fps page stays) */
		if (page == 0)
			page_fps(&canvas, &window, marker);
		else
			page_lines(&canvas, page);
		dots(&canvas, page);
	}
#else
	if (page == 0)
		page_fps(&canvas, &window, marker);
	else
		page_lines(&canvas, page);
	dots(&canvas, page);
#endif
	composed = timer_us_gettime64();
	if (composed - started > compose_worst_us)
		compose_worst_us = (uint32_t)(composed - started);
	if (count < 1 || (shown_valid && !memcmp(&shown, &canvas, sizeof(canvas))))
		return;
	if (halo_dc_vmu_present(screens[0], &canvas) == 0)
	{
		shown = canvas;
		shown_valid = 1;
	}
	if (timer_us_gettime64() - composed > present_worst_us)
		present_worst_us = (uint32_t)(timer_us_gettime64() - composed);
}

void halo_dc_vmu_profiler_start(void)
{
	vmu_profiler_config_t configuration;

	memset(&configuration, 0, sizeof(configuration));
	configuration.polling_interval_ms = POLL_MS;
	configuration.draw = draw;
	if (!vmu_profiler_start(&configuration))
		dbglog(DBG_WARNING, "halo: vmu profiler: no thread\n");
}
