/*
DC_SCREEN_LOG.C

The serial log on the screen, for a console with no serial cable (a GDEMU),
in a build made with --screen-log (build.py):

- every line the program logs is kept (the last SCREEN_LINES);
- until the PVR starts, each line is drawn on the screen as it comes (KOS's
  framebuffer), so a start-up that stops shows its last lines;
- after it, a thread writes a heartbeat every second straight into the
  framebuffer the display shows: the frames presented and how many in the
  last second, and the game thread's program counter and the code
  addresses on its stack (a display that stays black with the count
  climbing is the PVR's output; a count that stops is a hang); when no
  frame is presented for STALL_SECONDS, the last lines too
  (dreamcast/tools/where.sh);
- a line that reads as a crash (an exception, a panic, the game's stop or a
  failed assertion) or as the PVR's stall (dc_pvr.c: frames still presented,
  none finished) is drawn at once, from whatever context it comes in,
  since a crash that stops everything stops the heartbeat too.

A photo of the screen is then the log. The glyphs are the BIOS font's,
read once in main() before the game's threads (its calls are BIOS system
calls, which deadlock against the disc's streaming later).
*/

#include <kos.h>
#include <dc/biosfont.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_DC_SCREEN_LOG

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480
#define COLUMNS (SCREEN_WIDTH / BFONT_THIN_WIDTH)
#define SCREEN_LINES (SCREEN_HEIGHT / BFONT_HEIGHT - 1)
#define FIRST_GLYPH 32
#define GLYPH_COUNT 95
#define STALL_SECONDS 3
#define STACK_ADDRESSES 12
#define WHITE_565 0xffff
#define YELLOW_565 0xffe0
#define BLACK_565 0x0000

extern kthread_t *halo_dc_game_thread; /* dc_main.c */
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */

static struct
{
	/* (from the heap, at start-up: the image has no room for them; a build
	with the log did not fit below the fixed regions, 2026-10-19) */
	uint16_t (*glyphs)[BFONT_HEIGHT];
	int glyphs_read;
	char lines[SCREEN_LINES][COLUMNS + 1];
	int newest; /* the line being written */
	int column;
	int pvr_started;
	int drawing;
	int held; /* (no more lines: halo_dc_screen_log_hold) */
} screen_log;

/* the framebuffer the display shows (the PVR's, once it has started) */
static uint16_t *displayed_frame(void)
{
	return (uint16_t *)(0xa5000000 + (PVR_GET(PVR_FB_ADDR) & 0x7fffff));
}

static void glyph_draw(uint16_t *frame, int x, int y, char c, uint16_t colour)
{
	int glyph = (unsigned char)c - FIRST_GLYPH, row, column;

	if (glyph < 0 || glyph >= GLYPH_COUNT)
		glyph = 0;
	for (row = 0; row < BFONT_HEIGHT; row++)
	{
		uint16_t bits = screen_log.glyphs[glyph][row];
		uint16_t *out = frame + (y + row) * SCREEN_WIDTH + x;

		for (column = 0; column < BFONT_THIN_WIDTH; column++)
			out[column] = (bits >> column) & 1 ? colour : BLACK_565;
	}
}

static void text_draw(uint16_t *frame, int line, const char *text, uint16_t colour)
{
	int column;

	for (column = 0; column < COLUMNS; column++)
		glyph_draw(frame, column * BFONT_THIN_WIDTH, line * BFONT_HEIGHT, *text ? *text++ : ' ', colour);
}

/* the kept lines, oldest first, from screen line first_line */
static void lines_draw(uint16_t *frame, int first_line)
{
	int line;

	for (line = 0; line + first_line < SCREEN_LINES + 1 && line < SCREEN_LINES; line++)
	{
		int index = (screen_log.newest + 1 + line) % SCREEN_LINES;

		text_draw(frame, first_line + line, screen_log.lines[index], WHITE_565);
	}
}

/* a piece of the log (dc_stub.c's serial output: every dbglog and printf) */
void halo_dc_screen_log_put(const char *text)
{
	int changed = 0;

	if (screen_log.held)
		return;
	for (; *text; text++)
	{
		if (*text == '\r')
			continue;
		if (*text == '\n')
		{
			screen_log.newest = (screen_log.newest + 1) % SCREEN_LINES;
			screen_log.lines[screen_log.newest][0] = 0;
			screen_log.column = 0;
			changed = 1;
			continue;
		}
		if (screen_log.column < COLUMNS)
		{
			screen_log.lines[screen_log.newest][screen_log.column++] = *text;
			screen_log.lines[screen_log.newest][screen_log.column] = 0;
		}
	}
	/* (before the PVR: on the screen as it comes; once at a time) */
	if (changed && screen_log.glyphs_read && !screen_log.pvr_started && !screen_log.drawing && vram_s)
	{
		screen_log.drawing = 1;
		lines_draw(vram_s, 0);
		screen_log.drawing = 0;
	}
	/* (after it, a crash's line at once, into the displayed frame) */
	if (changed && screen_log.glyphs_read && screen_log.pvr_started && !screen_log.drawing)
	{
		int previous = (screen_log.newest + SCREEN_LINES - 1) % SCREEN_LINES;
		const char *line = screen_log.lines[previous];

		if (strstr(line, "xception") || strstr(line, "EXCEPTION") || strstr(line, "panic") ||
			strstr(line, "stop:") || strstr(line, "assert") || strstr(line, "abort") || strstr(line, "PVR stalled"))
		{
			screen_log.drawing = 1;
			lines_draw(displayed_frame(), 2);
			screen_log.drawing = 0;
		}
	}
}

/* the lines kept as they are from here (the sample profile's table, frozen
on the screen for a photo: later lines would scroll it away) */
void halo_dc_screen_log_hold(void)
{
	screen_log.held = 1;
}

/* dc_pvr.c, as the PVR starts: the display is its from here */
void halo_dc_screen_log_pvr_started(void)
{
	screen_log.pvr_started = 1;
}

/* the stall's screen, into the framebuffer the display shows */
static void stall_draw(unsigned long seconds, unsigned long per_second)
{
	uint16_t *frame = displayed_frame();
	kthread_t *thread = halo_dc_game_thread;
	char line[COLUMNS + 1];
	int length = 0, found = 0;

	if (seconds)
		snprintf(line, sizeof(line), "NO FRAME FOR %lus  frames %lu", seconds, halo_dc_frames_presented);
	else
		snprintf(line, sizeof(line), "frames %lu  (%lu a second)", halo_dc_frames_presented, per_second);
	text_draw(frame, 0, line, YELLOW_565);
	if (thread)
	{
		uint32_t const *word = (uint32_t const *)thread->context.r[15];

		length = snprintf(line, sizeof(line), "pc %08lx pr %08lx",
			(unsigned long)thread->context.pc, (unsigned long)thread->context.pr);
		if ((uint32_t)word >= 0x8c000000 && (uint32_t)word < 0x8d000000 - 4096)
		{
			int index;

			for (index = 0; index < 1024 && found < 3; index++)
			{
				if (arch_valid_text_address(word[index]) && !(word[index] & 1))
				{
					length += snprintf(line + length, sizeof(line) - length, " %08lx", (unsigned long)word[index]);
					found++;
				}
			}
		}
	}
	else
	{
		snprintf(line, sizeof(line), "no game thread");
	}
	text_draw(frame, 1, line, YELLOW_565);
	/* (the log's lines only when stalled: redrawn each second with the
	heartbeat they were 14% of a frame's instructions in Flycast, glyph by
	glyph into video memory) */
	if (seconds)
		lines_draw(frame, 2);
}

static void *stall_watch(void *unused)
{
	unsigned long last = 0, still = 0;

	(void)unused;
	for (;;)
	{
		thd_sleep(1000);
		if (!screen_log.pvr_started)
			continue;
		if (halo_dc_frames_presented != last)
		{
			unsigned long per_second = halo_dc_frames_presented - last;

			last = halo_dc_frames_presented;
			still = 0;
			/* (the heartbeat: running, at this rate) */
			stall_draw(0, per_second);
			continue;
		}
		if (++still >= STALL_SECONDS)
			stall_draw(still, 0);
	}
	return NULL;
}

/* main(), before the game's threads: the glyphs, and the stall's watch */
void halo_dc_screen_log_init(void)
{
	static uint16_t cell[BFONT_THIN_WIDTH * BFONT_HEIGHT];
	char text[2] = { 0, 0 };
	int glyph, row, column;

	screen_log.glyphs = malloc(sizeof(*screen_log.glyphs) * GLYPH_COUNT);
	if (!screen_log.glyphs)
		return;
	for (glyph = 0; glyph < GLYPH_COUNT; glyph++)
	{
		text[0] = (char)(FIRST_GLYPH + glyph);
		memset(cell, 0, sizeof(cell));
		bfont_draw_str_ex(cell, BFONT_THIN_WIDTH, WHITE_565, BLACK_565, 16, true, text);
		for (row = 0; row < BFONT_HEIGHT; row++)
		{
			uint16_t bits = 0;

			for (column = 0; column < BFONT_THIN_WIDTH; column++)
				if (cell[row * BFONT_THIN_WIDTH + column])
					bits |= (uint16_t)(1u << column);
			screen_log.glyphs[glyph][row] = bits;
		}
	}
	screen_log.glyphs_read = 1;
	thd_create(true, stall_watch, NULL);
	vid_clear(0, 0, 0);
	lines_draw(vram_s, 0);
}

#else

void halo_dc_screen_log_put(const char *text) { (void)text; }
void halo_dc_screen_log_hold(void) {}
void halo_dc_screen_log_pvr_started(void) {}
void halo_dc_screen_log_init(void) {}

#endif
