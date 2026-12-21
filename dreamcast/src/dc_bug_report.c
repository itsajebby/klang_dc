/*
DC_BUG_REPORT.C

The bug report (phase BR1, build.py --bug-report; an internal note): the record a player's report or a
crash sends, as dreamcast/tools/report_codec.py packs it (format 1: 91 bytes, 144 with a crash, a CRC-16 at
the end), its text (HALO_DC_BUG_REPORT_URL and the record in base32, which the QR code's alphanumeric mode carries at
5.5 bits a character), and the crash screen:

- what shows it: an exception nothing handles (KOS's EXC_UNHANDLED_EXC, called before its panic), a double fault, a
  KOS panic (arch_panic, wrapped by the link) or assertion, the game's fatal stop (halt_and_catch_fire's port: hunk),
  and a hang: in a game, no frame presented for HALO_DC_BUG_REPORT_HANG_SECONDS, watched from the vertical blank;
- what it does: the sound's master volume to 0 (the last buffer would loop as a buzz), the record from checked reads
  (dc_bug_report_game.c), then, on a stack and workspace in the tag cache's first 16 KB (the game is dead, the record
  already copied out, and the heap is never touched: the fault may be inside malloc), the code; drawn straight into
  the framebuffer the display shows (RGB565 640 x 480, as dc_screen_log.c does): the text in this file's 5 x 7 font,
  the code at 5 pixels a module, and a reference line;
- then, in a release (no serial debug), the program stops there with interrupts blocked: the text tells the player
  to turn the console off and on. In any other build the record's URL is logged ("bug-report: ...") and the old path
  goes on (KOS's panic, the game's halt), so a bench or a gate fails as it did.

The probe (build.py --bug-report-probe, HALO_DC_PROBE_BUG_REPORT): a test program forces each trigger in turn from
the game's thread (an illegal instruction, the game's halt, a KOS panic, a hang), each screen held, then shows a
report's code at 3, 4 and 5 pixels a module for a phone, and carries on: its screens use a heap workspace, and every
hook returns to its caller.
*/

#include <kos.h>
#include <arch/irq.h>
#include <dc/pvr.h>
#include <dc/vblank.h>
#include <dc/g2bus.h>
#include <assert.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_bug_report.h"
#include "dc_pvr.h"
#include "dc_qr.h"
#include "halo_port_capacity.h"
#if defined(HALO_DC_ONE_PROGRAM)
#include "dc_one_program.h"
#endif

#ifndef HALO_DC_RELEASE_NUMBER
#define HALO_DC_RELEASE_NUMBER 0
#endif
#ifndef HALO_DC_BUG_REPORT_URL
#define HALO_DC_BUG_REPORT_URL "HTTPS://KLANGDC.COM/R/"
#endif
#ifndef HALO_DC_BUG_REPORT_HANG_SECONDS
#define HALO_DC_BUG_REPORT_HANG_SECONDS 20
#endif
#ifndef HALO_DC_BUG_REPORT_PROBE_HOLD
#define HALO_DC_BUG_REPORT_PROBE_HOLD 4
#endif

#define FORMAT 1
#define TEXT_BASE 0x8c010000UL
#define RECORD_REPORT 91
#define RECORD_CRASH 144
#define RECORD_MAXIMUM RECORD_CRASH
#define STACK_ADDRESSES 12
#define FRAMES 32
#define SLOW_US 100000UL
#define SLOW_KEPT 8
/* the crash's scratch: the encoder's workspace and modules, then a stack to its end */
#define SCRATCH_BYTES (16 * 1024)
#define TEA (*(volatile uint32_t *)0xff00000c)
#define AICA_MASTER_VOLUME (*(volatile uint32_t *)0xa0702800)

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480
#define WHITE 0xffff
#define BLACK 0x0000
#define GREY 0xc618
#define YELLOW 0xffe0

extern const char halo_dc_build_commit[]; /* dc_build_id.c */
extern kthread_t *halo_dc_game_thread; /* dc_main.c */
unsigned long halo_dc_heap_free(void); /* dc_bench.c */
#if defined(HALO_DC_VMU_PROFILER)
/* dc_vmu_profiler.c: the frame ring the release's VMU frame rate keeps */
void halo_dc_vmu_profiler_ring(const uint32_t **ring, uint32_t *head, uint32_t *size);
#endif
#if defined(HALO_DC_ONE_PROGRAM)
unsigned long dc_kos_live_round_trip(void); /* dc_kos_sockets.c: Dreamcast Live's, 0 when none */
#endif

static struct
{
	int started;
	unsigned long maps_hash;
	unsigned char maps_loaded;
	/* the frames */
	unsigned char frames[FRAMES]; /* half milliseconds, 255 for 127.5 or more */
	uint32_t frame_head;
	uint32_t frame_us[FRAMES]; /* (without the VMU's ring: the summary's) */
	uint64_t slow_at_ms[SLOW_KEPT];
	uint32_t slow_count;
	/* the hang watch */
	volatile uint32_t vblanks, frame_vblank;
	volatile int map_started, armed;
	/* the heap at the last snapshot (the map's start, a report) */
	unsigned long heap_free, heap_low, heap_largest, vram_free;
	unsigned char errors;
	unsigned long refused_size;
	uintptr_t refused_at, warning_at;
	/* the screen being made */
	volatile int active;
	unsigned char record[RECORD_MAXIMUM];
	int record_length;
	char text[HALO_DC_BUG_REPORT_TEXT];
	int kind;
	unsigned char *scratch;
#if defined(HALO_DC_PROBE_BUG_REPORT)
	unsigned char *probe_scratch;
	volatile int hang_shown, probe_hang;
	int probe_module;
#endif
} report;

/* ---------- the 5 x 7 font (this port's own), each row's 5 bits from the left */

static const char glyph_chars[] = " !%'()+,-./0123456789:?ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const unsigned char glyphs[][7] =
{
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /* space */
	{ 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* ! */
	{ 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 }, /* % */
	{ 0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00 }, /* ' */
	{ 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 }, /* ( */
	{ 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }, /* ) */
	{ 0x00, 0x04, 0x04, 0x1f, 0x04, 0x04, 0x00 }, /* + */
	{ 0x00, 0x00, 0x00, 0x00, 0x06, 0x02, 0x04 }, /* , */
	{ 0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00 }, /* - */
	{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c, 0x0c }, /* . */
	{ 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00 }, /* / */
	{ 0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e }, /* 0 */
	{ 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e }, /* 1 */
	{ 0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f }, /* 2 */
	{ 0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e }, /* 3 */
	{ 0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02 }, /* 4 */
	{ 0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e }, /* 5 */
	{ 0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e }, /* 6 */
	{ 0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /* 7 */
	{ 0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e }, /* 8 */
	{ 0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c }, /* 9 */
	{ 0x00, 0x0c, 0x0c, 0x00, 0x0c, 0x0c, 0x00 }, /* : */
	{ 0x0e, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 }, /* ? */
	{ 0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11 }, /* A */
	{ 0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e }, /* B */
	{ 0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e }, /* C */
	{ 0x1c, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1c }, /* D */
	{ 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f }, /* E */
	{ 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10 }, /* F */
	{ 0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0f }, /* G */
	{ 0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11 }, /* H */
	{ 0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0e }, /* I */
	{ 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0c }, /* J */
	{ 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, /* K */
	{ 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f }, /* L */
	{ 0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* M */
	{ 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 }, /* N */
	{ 0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e }, /* O */
	{ 0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10 }, /* P */
	{ 0x0e, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0d }, /* Q */
	{ 0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11 }, /* R */
	{ 0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e }, /* S */
	{ 0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* T */
	{ 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e }, /* U */
	{ 0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04 }, /* V */
	{ 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0a }, /* W */
	{ 0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11 }, /* X */
	{ 0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04 }, /* Y */
	{ 0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f }, /* Z */
};

/* ---------- the screen */

/* the framebuffer the display shows */
static uint16_t *shown_frame(void)
{
	return (uint16_t *)(0xa5000000 + (PVR_GET(PVR_FB_ADDR) & 0x7fffff));
}

static void box(uint16_t *frame, int x, int y, int width, int height, uint16_t colour)
{
	int row, column;

	for (row = y; row < y + height && row < SCREEN_HEIGHT; row++)
		for (column = x; column < x + width && column < SCREEN_WIDTH; column++)
			frame[row * SCREEN_WIDTH + column] = colour;
}

/* a line at scale 2: a character 12 x 16 pixels (5 x 7 and a gap, doubled) */
static void text_draw(uint16_t *frame, int x, int y, const char *text, uint16_t colour)
{
	for (; *text && x + 10 <= SCREEN_WIDTH; text++, x += 12)
	{
		const char *at = strchr(glyph_chars, *text);
		int glyph = at && *text ? (int)(at - glyph_chars) : (int)(strchr(glyph_chars, '?') - glyph_chars);
		int row, column;

		for (row = 0; row < 7; row++)
			for (column = 0; column < 5; column++)
				if (glyphs[glyph][row] & (0x10 >> column))
					box(frame, x + column * 2, y + row * 2, 2, 2, colour);
	}
}

/* the modules (size x size) at module pixels each, with a white quiet zone of 4 modules, its top left at x, y */
static void code_draw(uint16_t *frame, const unsigned char *modules, int size, int x, int y, int module)
{
	int row, column;

	box(frame, x, y, (size + 8) * module, (size + 8) * module, WHITE);
	for (row = 0; row < size; row++)
		for (column = 0; column < size; column++)
			if (modules[row * size + column])
				box(frame, x + (4 + column) * module, y + (4 + row) * module, module, module, BLACK);
}

static const char *kind_name(int kind)
{
	return kind == HALO_DC_BUG_REPORT_CRASH ? "CRASH" : kind == HALO_DC_BUG_REPORT_HALT ? "HALT" :
		kind == HALO_DC_BUG_REPORT_PANIC ? "PANIC" : kind == HALO_DC_BUG_REPORT_HANG ? "HANG" : "REPORT";
}

static unsigned long get32(const unsigned char *at)
{
	return (unsigned long)at[0] | (unsigned long)at[1] << 8 | (unsigned long)at[2] << 16 | (unsigned long)at[3] << 24;
}

/* the release, the program, the maps, the kind and the crash's pc: for a photo when no phone reads the code */
static void reference_line(char *line, int size)
{
	snprintf(line, (size_t)size, "R%u %08lX %08lX %s %08lX", (unsigned)HALO_DC_RELEASE_NUMBER, get32(report.record + 3),
		report.maps_hash, kind_name(report.kind),
		report.record_length == RECORD_CRASH ? get32(report.record + RECORD_REPORT - 2 + 2) : 0UL);
}

static const char *const crash_lines[] =
{
	/* (21 characters at most: the column ends where the code's white starts) */
	"SCAN THE CODE WITH", "A PHONE TO SEND US", "A BUG REPORT.", "",
	"IT HOLDS THE GAME'S", "VERSION, THE MAP,", "WHERE YOU WERE, FRAME", "TIMES AND MEMORY.",
	"NO NAMES, NO", "ADDRESSES.", "", "THEN TURN THE CONSOLE", "OFF AND ON AGAIN.",
};

/* the crash screen, from the record's text: on report.scratch (workspace, then modules) */
static void screen_draw(int module, const char *title)
{
	uint16_t *frame = shown_frame();
	unsigned char *workspace = report.scratch, *modules = report.scratch + DC_QR_WORKSPACE;
	char line[64];
	int size = 0, index, side;

	box(frame, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, BLACK);
	text_draw(frame, 32, 28, title, WHITE);
	if (dc_qr_encode_into(report.text, (int)strlen(report.text), workspace, modules, &size))
	{
		side = (size + 8) * module;
		code_draw(frame, modules, size, SCREEN_WIDTH - 32 - side, (SCREEN_HEIGHT - side) / 2, module);
	}
	if (report.kind != HALO_DC_BUG_REPORT_REPORT)
	{
		for (index = 0; index < (int)(sizeof(crash_lines) / sizeof(crash_lines[0])); index++)
			text_draw(frame, 32, 72 + 22 * index, crash_lines[index], index < 3 ? WHITE : GREY);
	}
	reference_line(line, sizeof(line));
	text_draw(frame, 32, SCREEN_HEIGHT - 44, line, YELLOW);
}

/* ---------- the record (report_codec.py's layout) */

static unsigned char *put(unsigned char *at, unsigned long value, int bytes)
{
	while (bytes--)
	{
		*at++ = (unsigned char)value;
		value >>= 8;
	}
	return at;
}

static unsigned long saturate(unsigned long value, unsigned long most)
{
	return value > most ? most : value;
}

static unsigned long text_offset(uintptr_t address)
{
	return address >= TEXT_BASE && address - TEXT_BASE < 0x1000000UL ? address - TEXT_BASE : 0;
}

/* CRC-16/CCITT-FALSE (Python's binascii.crc_hqx with 0xffff) */
static unsigned short crc16(const unsigned char *data, int length)
{
	unsigned short crc = 0xffff;
	int bit;

	while (length--)
	{
		crc ^= (unsigned short)(*data++ << 8);
		for (bit = 0; bit < 8; bit++)
			crc = (unsigned short)(crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1);
	}
	return crc;
}

/* the frame summary: frames a second over 2 s (x4), the 5% low's frame time over 10 s (x2 ms), the worst (ms) */
static void frames_summary(unsigned *fps4, unsigned *low2, unsigned *worst_ms)
{
	const uint32_t *ring = report.frame_us;
	uint32_t head = report.frame_head, size = FRAMES, total, index, bin;
	uint64_t sum = 0, fps_sum = 0;
	unsigned fps_frames = 0, counted = 0, worst = 0, want, seen = 0;
	unsigned short bins[256];

#if defined(HALO_DC_VMU_PROFILER)
	halo_dc_vmu_profiler_ring(&ring, &head, &size);
#endif
	*fps4 = *low2 = *worst_ms = 0;
	memset(bins, 0, sizeof(bins));
	total = head < size ? head : size;
	for (index = 1; index <= total; index++)
	{
		uint32_t frame_us = ring[(head - index) % size];

		if (sum + frame_us > 10000000ULL && counted)
			break;
		sum += frame_us;
		counted++;
		bin = frame_us / 500;
		bins[bin < 255 ? bin : 255]++;
		if (frame_us > worst)
			worst = frame_us;
		if (fps_sum < 2000000ULL)
		{
			fps_sum += frame_us;
			fps_frames++;
		}
	}
	if (!counted || !fps_sum)
		return;
	*fps4 = (unsigned)saturate((unsigned long)(((uint64_t)fps_frames * 4000000ULL) / fps_sum), 255);
	*worst_ms = (unsigned)saturate((worst + 500) / 1000, 65535);
	want = (counted + 19) / 20;
	for (bin = 256; bin-- > 0;)
	{
		seen += bins[bin];
		if (seen >= want)
		{
			*low2 = bin + 1;
			break;
		}
	}
}

static int thread_kind(kthread_t *thread)
{
	if (!thread)
		return 3;
	if (thread == halo_dc_game_thread)
		return 0;
	if (strstr(thread->label, "snd") || strstr(thread->label, "sound") || strstr(thread->label, "aica"))
		return 1;
	if (strstr(thread->label, "net") || strstr(thread->label, "lwip") || strstr(thread->label, "tcp"))
		return 2;
	return 3;
}

/* the crash block's place in the record: the code addresses on the stack, from sp up */
static void stack_addresses(unsigned char *at, uintptr_t sp)
{
	const uint32_t *word = (const uint32_t *)sp;
	int scanned, found = 0;

	memset(at, 0, STACK_ADDRESSES * 3);
	if ((sp & 3) || sp < 0x8c000000UL || sp + 4096 > 0x8e000000UL)
		return;
	for (scanned = 0; scanned < 1024 && found < STACK_ADDRESSES; scanned++)
	{
		if (arch_valid_text_address(word[scanned]) && !(word[scanned] & 1))
		{
			put(at + 3 * found, text_offset(word[scanned]), 3);
			found++;
		}
	}
}

/* the record of kind for view, and its text; for a crash, its block from these */
static void record_make(int kind, int view, unsigned code, int thread, uintptr_t pc, uintptr_t pr, uintptr_t tea,
	uintptr_t sp)
{
	struct halo_dc_bug_report_game game;
	unsigned char *at = report.record;
	unsigned fps4, low2, worst_ms, slow = 0, index, mode = 3;
	uint64_t now = timer_ms_gettime64();
	unsigned long round_trip = 0;
	const unsigned char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
	unsigned long bits = 0;
	int bit_count = 0, length;
	char *out;

	halo_dc_bug_report_game_read(&game, view);
	frames_summary(&fps4, &low2, &worst_ms);
	for (index = 0; index < SLOW_KEPT && index < report.slow_count; index++)
		slow += now - report.slow_at_ms[index] < 60000;
#if defined(HALO_DC_ONE_PROGRAM)
	mode = game.map == 255 ? 3 : (unsigned)halo_dc_net_mode & 3;
	/* (the tunnel's state is in .halo_net, which is heap in split screen: read only in Dreamcast Live) */
	round_trip = halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE ? dc_kos_live_round_trip() : 0;
#else
	mode = game.map == 255 ? 3 : 0;
#endif
	report.kind = kind;
	at = put(at, FORMAT << 4 | kind, 1);
	at = put(at, HALO_DC_RELEASE_NUMBER, 2);
	at = put(at, strtoul((char[9]){ halo_dc_build_commit[0], halo_dc_build_commit[1], halo_dc_build_commit[2],
		halo_dc_build_commit[3], halo_dc_build_commit[4], halo_dc_build_commit[5], halo_dc_build_commit[6],
		halo_dc_build_commit[7], 0 }, NULL, 16), 4);
	at = put(at, report.maps_hash, 4);
	at = put(at, game.map, 1);
	at = put(at, game.game, 1);
	at = put(at, mode | (unsigned)((game.local_views ? game.local_views - 1 : 0) & 3) << 2 | (unsigned)(view & 3) << 4, 1);
	at = put(at, game.players, 1);
	at = put(at, game.game_seconds, 2);
	at = put(at, saturate((unsigned long)(now / 60000), 255), 1);
	at = put(at, report.maps_loaded, 1);
	at = put(at, (unsigned short)game.x, 2);
	at = put(at, (unsigned short)game.y, 2);
	at = put(at, (unsigned short)game.z, 2);
	at = put(at, game.yaw, 1);
	at = put(at, (unsigned char)game.pitch, 1);
	at = put(at, game.cluster, 2);
	at = put(at, game.vehicle, 1);
	at = put(at, game.weapon, 1);
	at = put(at, game.unit_flags, 1);
	at = put(at, fps4, 1);
	at = put(at, saturate(low2, 255), 1);
	at = put(at, worst_ms, 2);
	at = put(at, saturate(slow, 255), 1);
	for (index = FRAMES; index > 0; index--)
		*at++ = report.frame_head >= index ? report.frames[(report.frame_head - index) % FRAMES] : 0;
	at = put(at, saturate(report.heap_free / 256, 65535), 2);
	at = put(at, saturate(report.heap_low / 256, 65535), 2);
	at = put(at, saturate(report.heap_largest / 256, 65535), 2);
	at = put(at, saturate(report.vram_free / 128, 65535), 2);
	at = put(at, saturate((round_trip + 1) / 2, 255), 1);
	at = put(at, 0, 1);
	at = put(at, (unsigned long)(round_trip ? 1 << 3 : 0), 1);
	at = put(at, report.errors, 1);
	at = put(at, saturate((report.refused_size + 15) / 16, 65535), 2);
	at = put(at, text_offset(report.refused_at), 3);
	at = put(at, text_offset(report.warning_at), 3);
	if (kind != HALO_DC_BUG_REPORT_REPORT)
	{
		at = put(at, code, 1);
		at = put(at, (unsigned long)thread, 1);
		at = put(at, pc, 4);
		at = put(at, text_offset(pr), 3);
		at = put(at, tea, 4);
		at = put(at, sp, 4);
		stack_addresses(at, sp);
		at += STACK_ADDRESSES * 3;
	}
	at = put(at, crc16(report.record, (int)(at - report.record)), 2);
	report.record_length = length = (int)(at - report.record);

	/* the text: the URL, then base32 (RFC 4648, no padding) */
	strcpy(report.text, HALO_DC_BUG_REPORT_URL);
	out = report.text + strlen(report.text);
	for (index = 0; index < (unsigned)length; index++)
	{
		bits = bits << 8 | report.record[index];
		bit_count += 8;
		while (bit_count >= 5)
		{
			*out++ = (char)alphabet[(bits >> (bit_count - 5)) & 31];
			bit_count -= 5;
		}
	}
	if (bit_count)
		*out++ = (char)alphabet[(bits << (5 - bit_count)) & 31];
	*out = 0;
}

/* ---------- the crash's own stack */

static void (*stack_body)(void);

/* body on the stack whose top is top, back on this one after (r8, which body keeps, holds this one's); with interrupts
blocked meanwhile: KOS's scheduler takes a thread's stack pointer outside its stack for an underrun */
static void __attribute__((noinline)) on_stack(void *top, void (*body)(void))
{
	register void *new_top __asm__("r4") = top;
	register void (*call)(void) __asm__("r5") = body;
	irq_mask_t mask = irq_disable();

	__asm__ volatile(
		"mov.l	r8, @-r15\n\t"
		"mov	r15, r8\n\t"
		"mov	r4, r15\n\t"
		"jsr	@r5\n\t"
		"nop\n\t"
		"mov	r8, r15\n\t"
		"mov.l	@r15+, r8"
		: "+r"(new_top), "+r"(call)
		:
		: "r0", "r1", "r2", "r3", "r6", "r7", "pr", "t", "macl", "mach", "fpul", "memory",
		  "fr0", "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11");
	irq_restore(mask);
}

static void crash_draw(void)
{
	screen_draw(5, "THE GAME HAS STOPPED.");
}

#if defined(HALO_DC_PROBE_BUG_REPORT)
static void scan_draw(void)
{
	char title[32];

	snprintf(title, sizeof(title), "SCAN TEST: %d PX A MODULE", report.probe_module);
	screen_draw(report.probe_module, title);
}
#endif

/* a crash's whole screen: the record, then the code and the drawing on the scratch's stack; then the end, or (not in a
release, and in the probe) back to the caller */
static void crash_show(int kind, unsigned code, int thread, uintptr_t pc, uintptr_t pr, uintptr_t tea, uintptr_t sp)
{
	if (report.active)
	{
		/* (a fault while making the screen: the reference line alone, then the end) */
		char line[64];

		reference_line(line, sizeof(line));
		text_draw(shown_frame(), 32, SCREEN_HEIGHT - 44, line, YELLOW);
		for (;;)
			;
	}
	report.active = 1;
	g2_fifo_wait();
	AICA_MASTER_VOLUME = 0;
	record_make(kind, 0, code, thread, pc, pr, tea, sp);
#if defined(HALO_DC_PROBE_BUG_REPORT)
	report.scratch = report.probe_scratch;
#else
	report.scratch = (unsigned char *)HALO_PORT_TAG_CACHE_BASE_ADDRESS;
#endif
	stack_body = crash_draw;
	on_stack(report.scratch + SCRATCH_BYTES - 64, stack_body);
#if defined(HALO_DC_NO_SERIAL_DEBUG) && !defined(HALO_DC_PROBE_BUG_REPORT)
	for (;;)
		;
#else
	dbglog(DBG_CRITICAL, "bug-report: %s %s\n", kind_name(kind), report.text);
	report.active = 0;
#endif
}

/* ---------- the hooks */

static void exception_handler(irq_t code, irq_context_t *context, void *data)
{
	(void)data;
	crash_show(HALO_DC_BUG_REPORT_CRASH, (unsigned)code >> 5, thread_kind(thd_get_current()), context->pc, context->pr,
		TEA, context->r[15]);
#if defined(HALO_DC_PROBE_BUG_REPORT)
	/* (the probe's illegal instruction, taken as a handled exception: past it) */
	if (code == EXC_ILLEGAL_INSTR)
		context->pc += 2;
#endif
}

void __real_arch_panic(const char *message) __attribute__((noreturn));

void __wrap_arch_panic(const char *message)
{
	if (report.started && !report.active)
	{
		crash_show(HALO_DC_BUG_REPORT_PANIC, crc16((const unsigned char *)message, (int)strnlen(message, 64)) & 0xff,
			thread_kind(thd_get_current()), (uintptr_t)__builtin_return_address(0), 0, 0,
			(uintptr_t)__builtin_frame_address(0));
#if defined(HALO_DC_PROBE_BUG_REPORT)
		if (!strcmp(message, "bug report probe"))
			return;
#endif
	}
	__real_arch_panic(message);
}

static assert_handler_t kos_assert;

static void assert_handler(const char *file, int line, const char *expression, const char *message,
	const char *function)
{
	if (!report.active)
		crash_show(HALO_DC_BUG_REPORT_PANIC, 254, thread_kind(thd_get_current()),
			(uintptr_t)__builtin_return_address(0), 0, (uintptr_t)line, (uintptr_t)__builtin_frame_address(0));
	if (kos_assert)
		kos_assert(file, line, expression, message, function);
}

void halo_dc_bug_report_halt(void *caller)
{
	irq_mask_t mask = irq_disable();

	crash_show(HALO_DC_BUG_REPORT_HALT, 0, thread_kind(thd_get_current()), (uintptr_t)caller, 0, 0,
		(uintptr_t)__builtin_frame_address(0));
	irq_restore(mask);
}

static void vertical_blank(uint32_t code, void *data)
{
	kthread_t *thread = halo_dc_game_thread;
	irq_context_t *context;

	(void)code;
	(void)data;
	report.vblanks++;
	if (!report.armed || report.active || report.vblanks - report.frame_vblank < HALO_DC_BUG_REPORT_HANG_SECONDS * 60)
		return;
	report.armed = 0;
	/* (the game's thread where it is: the interrupted context if it was running, else where it was switched out) */
	context = thd_get_current() == thread ? irq_get_context() : thread ? &thread->context : irq_get_context();
	crash_show(HALO_DC_BUG_REPORT_HANG, 0, 0, context->pc, context->pr, 0, context->r[15]);
#if defined(HALO_DC_PROBE_BUG_REPORT)
	report.hang_shown = 1;
#endif
}

void halo_dc_bug_report_frame(unsigned long frame_us)
{
	uint32_t at = report.frame_head % FRAMES;

	report.frames[at] = (unsigned char)saturate((frame_us + 250) / 500, 255);
	report.frame_us[at] = (uint32_t)frame_us;
	report.frame_head++;
	if (frame_us > SLOW_US)
		report.slow_at_ms[report.slow_count++ % SLOW_KEPT] = timer_ms_gettime64();
	report.frame_vblank = report.vblanks;
	if (report.map_started)
		report.armed = 1;
#if defined(HALO_DC_PROBE_BUG_REPORT)
	{
		void halo_dc_bug_report_probe(void);

		halo_dc_bug_report_probe();
	}
#endif
}

/* the heap now: free (in the arena and above its break), and the room above the break, one block a malloc can have
whatever the arena's pieces (not asked for by allocating: a refused sbrk is KOS's "Out of memory" line) */
static void heap_snapshot(void)
{
	struct mallinfo arena = mallinfo();
	unsigned long free_bytes = halo_dc_heap_free();

	report.heap_free = free_bytes;
	if (!report.heap_low || free_bytes < report.heap_low)
		report.heap_low = free_bytes;
	report.heap_largest = free_bytes > (unsigned long)arena.fordblks ? free_bytes - (unsigned long)arena.fordblks : 0;
	report.vram_free = pvr_mem_available();
}

void halo_dc_bug_report_map_start(void)
{
	report.maps_loaded = (unsigned char)saturate(report.maps_loaded + 1UL, 255);
	report.errors = 0;
	report.heap_low = 0;
	heap_snapshot();
	report.map_started = 1;
}

void halo_dc_bug_report_map_end(void)
{
	report.map_started = 0;
	report.armed = 0;
}

void halo_dc_bug_report_refused(unsigned long size, void *caller)
{
	if (!size)
		return;
	report.refused_size = size;
	report.refused_at = (uintptr_t)caller;
}

void halo_dc_bug_report_warning(void *at)
{
	report.errors = (unsigned char)saturate(report.errors + 1UL, 255);
	report.warning_at = (uintptr_t)at;
}

#if defined(HALO_DC_BUG_REPORT_WRAP_MALLOC)
/* (a release has no dc_heap_strict.c: the refusals come from these two wraps, build.py's --wrap) */
void *__real_malloc(size_t size);
void *__real_memalign(size_t alignment, size_t size);

void *__wrap_malloc(size_t size)
{
	void *block = __real_malloc(size);

	if (!block)
		halo_dc_bug_report_refused(size, __builtin_return_address(0));
	return block;
}

void *__wrap_memalign(size_t alignment, size_t size)
{
	void *block = __real_memalign(alignment, size);

	if (!block)
		halo_dc_bug_report_refused(size, __builtin_return_address(0));
	return block;
}
#endif

int halo_dc_bug_report_text(int kind, int view, char *text)
{
	if (kind == HALO_DC_BUG_REPORT_REPORT)
		heap_snapshot();
	record_make(kind, view, 0, 0, 0, 0, 0, 0);
	strcpy(text, report.text);
	return report.record_length;
}

/* ---------- the pause panel (phase BR2, an internal note section 3.2 and the user's decisions of 2026-12-03)

X on a player's multiplayer pause screen opens a panel in that player's view: the record of that moment as a code in an
RGB565 texture (64 x 64: the code's modules and one of quiet zone, 8 KB of video memory, a version up to 61 modules)
drawn as one quad at the frame's end, over a white card the game's own 2D pass draws (ui_widget.c's port: hunk, with
the text). The record is encoded at once into a 12 KB block of the heap, freed right after: the peak. If the heap or
video memory refuses, the panel is open without a code (the game says so). */

#define PANEL_VIEWS 4
#define PANEL_SIDE 64 /* the texture's side, texels */
#define PANEL_QUIET 1 /* modules of white round the code in the texture; the card's white is the rest */
#define PANEL_MARGIN 8 /* screen pixels between the code and the view's right edge */
#define PANEL_BLOCK_PIXELS 4096 /* the texels' offset in the block (past the modules a version 9 code fills) */

static struct
{
	int open; /* 0 closed, 1 shown with its code, 2 shown without */
	int closing; /* presented frames to wait before the texture is freed (the PVR may still read it) */
	pvr_ptr_t texels;
	int modules; /* the picture's side in modules: the code and its quiet zone */
	int scale; /* screen pixels a module */
	short x0, y0, x1, y1; /* the view's rectangle on the screen, set each frame its pause screen is drawn */
	int placed;
} panel[PANEL_VIEWS];

void halo_dc_bug_report_panel_place(int view, int x0, int y0, int x1, int y1)
{
	if (view < 0 || view >= PANEL_VIEWS)
		return;
	panel[view].x0 = (short)x0;
	panel[view].y0 = (short)y0;
	panel[view].x1 = (short)x1;
	panel[view].y1 = (short)y1;
	panel[view].placed = 1;
}

int halo_dc_bug_report_panel_state(int view)
{
	return view >= 0 && view < PANEL_VIEWS ? panel[view].open : 0;
}

/* the code's width on the screen with its margin, for the text beside it; 0 without a code */
int halo_dc_bug_report_panel_code_width(int view)
{
	if (view < 0 || view >= PANEL_VIEWS || panel[view].open != 1)
		return 0;
	return panel[view].modules * panel[view].scale + PANEL_MARGIN;
}

static void panel_free(int view)
{
	if (panel[view].texels)
		pvr_mem_free(panel[view].texels);
	panel[view].texels = NULL;
	panel[view].closing = 0;
}

void halo_dc_bug_report_panel_close(int view)
{
	if (view < 0 || view >= PANEL_VIEWS || !panel[view].open)
		return;
	panel[view].open = 0;
	if (panel[view].texels)
		panel[view].closing = 3;
}

/* opens the panel for the local player view: 1 with its code, 2 without it, 0 when the view's place is not known */
int halo_dc_bug_report_panel_open(int view)
{
	unsigned char *block, *modules, *pixels_base;
	uint16_t *pixels;
	char text[HALO_DC_BUG_REPORT_TEXT];
	int size = 0, x, y, scale, picture;
	unsigned long heap_before = halo_dc_heap_free(), heap_during = 0, vram_before = pvr_mem_available();

	if (view < 0 || view >= PANEL_VIEWS || !panel[view].placed)
		return 0;
	if (panel[view].open)
		return panel[view].open;
	panel_free(view); /* (a closed panel's texture still waiting) */
	panel[view].open = 2;
	halo_dc_bug_report_text(HALO_DC_BUG_REPORT_REPORT, view, text);
	block = memalign(32, PANEL_BLOCK_PIXELS * 3 + 32);
	if (!block)
		return 2;
	modules = block;
	if (!dc_qr_encode_into(text, (int)strlen(text), block + DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE, modules, &size) ||
		size + 2 * PANEL_QUIET > PANEL_SIDE)
	{
		free(block);
		return 2;
	}
	picture = size + 2 * PANEL_QUIET;
	/* (the largest scale, 5 at most, the picture fits the view's height and width with the margin) */
	for (scale = 5; scale > 1; scale--)
	{
		if (picture * scale <= panel[view].y1 - panel[view].y0 - 2 * PANEL_MARGIN &&
			picture * scale + 2 * PANEL_MARGIN <= panel[view].x1 - panel[view].x0)
			break;
	}
	pixels_base = block + PANEL_BLOCK_PIXELS;
	pixels = (uint16_t *)pixels_base;
	for (y = 0; y < PANEL_SIDE; y++)
		for (x = 0; x < PANEL_SIDE; x++)
		{
			int mx = x - PANEL_QUIET, my = y - PANEL_QUIET;
			int dark = mx >= 0 && my >= 0 && mx < size && my < size && modules[my * size + mx];

			pixels[y * PANEL_SIDE + x] = dark ? 0x0000 : 0xffff;
		}
	heap_during = halo_dc_heap_free();
	panel[view].texels = pvr_mem_malloc(PANEL_SIDE * PANEL_SIDE * 2);
	if (panel[view].texels)
	{
		pvr_txr_load_ex(pixels, panel[view].texels, PANEL_SIDE, PANEL_SIDE, PVR_TXRLOAD_16BPP);
		panel[view].modules = picture;
		panel[view].scale = scale;
		panel[view].open = 1;
	}
	free(block);
	dbglog(DBG_INFO, "bug-report: panel view %d state %d, %d modules at %d px, heap free %lu KB, with the block %lu, "
		"after %lu, video %lu KB free before, %lu after\n", view, panel[view].open, panel[view].modules, panel[view].scale,
		heap_before >> 10, heap_during >> 10, halo_dc_heap_free() >> 10, vram_before >> 10,
		(unsigned long)pvr_mem_available() >> 10);
	dbglog(DBG_INFO, "bug-report: REPORT %s\n", text);
	return panel[view].open;
}

/* the quad (the overlay's: dc_perf_overlay.c) */
static void panel_quad(pvr_ptr_t texels, float x0, float y0, float x1, float y1, float u1, float v1)
{
	struct dc_pvr_state state;
	struct dc_pvr_vertex corners[6];
	int index;

	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = DC_PVR_BLEND_ONE;
	state.destination_blend = DC_PVR_BLEND_ZERO;
	state.depth_compare = DC_PVR_DEPTH_ALWAYS;
	state.cull = DC_PVR_CULL_NONE;
	state.texture.texels = texels;
	state.texture.width = PANEL_SIDE;
	state.texture.height = PANEL_SIDE;
	state.texture.format = DC_PVR_TEXELS_RGB565;
	memset(corners, 0, sizeof(corners));
	corners[0].x = x0; corners[0].y = y0; corners[0].u = 0.0f; corners[0].v = 0.0f;
	corners[1].x = x1; corners[1].y = y0; corners[1].u = u1; corners[1].v = 0.0f;
	corners[2].x = x0; corners[2].y = y1; corners[2].u = 0.0f; corners[2].v = v1;
	corners[3] = corners[1];
	corners[4].x = x1; corners[4].y = y1; corners[4].u = u1; corners[4].v = v1;
	corners[5] = corners[2];
	for (index = 0; index < 6; index++)
	{
		corners[index].z = 1.0f;
		corners[index].argb = 0xffffffffUL;
	}
	dc_pvr_kind = DC_PVR_KIND_OTHER;
	dc_pvr_owner = NULL;
	dc_pvr_triangles(&state, corners, 6);
}

/* the frame's end (dc_pvr.c, with the dividers): each open panel's code, in its view, right of centre */
void halo_dc_bug_report_panel_draw(void)
{
	int view;

	for (view = 0; view < PANEL_VIEWS; view++)
	{
		if (panel[view].open == 1 && panel[view].texels)
		{
			float side = (float)(panel[view].modules * panel[view].scale);
			float x1 = (float)panel[view].x1 - PANEL_MARGIN;
			float y0 = (float)panel[view].y0 + ((float)(panel[view].y1 - panel[view].y0) - side) / 2.0f;
			float uv = (float)panel[view].modules / PANEL_SIDE;

			panel_quad(panel[view].texels, x1 - side, y0, x1, y0 + side, uv, uv);
		}
		else if (panel[view].closing && --panel[view].closing == 0)
			panel_free(view);
	}
}

void halo_dc_bug_report_start(void)
{
#if defined(HALO_DC_DCLOAD_CONSOLE)
	const char *halo_dc_scene_file(const char *path); /* dc_stub.c */
	FILE *file = fopen(halo_dc_scene_file("/cd/maps_hash.txt"), "r");
#else
	FILE *file = fopen("/cd/maps_hash.txt", "r");
#endif
	char line[16];

	if (file)
	{
		if (fgets(line, sizeof(line), file))
			report.maps_hash = strtoul(line, NULL, 16);
		fclose(file);
	}
#if defined(HALO_DC_PROBE_BUG_REPORT)
	report.probe_scratch = malloc(SCRATCH_BYTES);
#endif
	irq_set_handler(EXC_UNHANDLED_EXC, exception_handler, NULL);
	irq_set_handler(EXC_DOUBLE_FAULT, exception_handler, NULL);
	kos_assert = assert_set_handler(assert_handler);
	vblank_handler_add(vertical_blank, NULL);
	report.started = 1;
}

/* ---------- the probe (build.py --bug-report-probe): each trigger in turn, then the codes for a phone */

#if defined(HALO_DC_PROBE_BUG_REPORT)
#ifndef HALO_DC_BUG_REPORT_PROBE_FRAME
#define HALO_DC_BUG_REPORT_PROBE_FRAME 300
#endif

void halt_and_catch_fire(void); /* main.c */

static void __attribute__((noinline)) probe_fault(void)
{
	__asm__ volatile(".word 0xfffd"); /* (an illegal instruction) */
}

static void probe_hold(const char *what)
{
	uint32_t shown = PVR_GET(PVR_FB_ADDR);

	thd_sleep(HALO_DC_BUG_REPORT_PROBE_HOLD * 1000);
	dbglog(DBG_INFO, "bug-report: probe %s, held %d s (shown %08lx, then %08lx)\n", what, HALO_DC_BUG_REPORT_PROBE_HOLD,
		(unsigned long)shown, (unsigned long)PVR_GET(PVR_FB_ADDR));
}

void halo_dc_bug_report_probe(void)
{
	static int done;
	static unsigned long frames;
	void (*volatile panic)(const char *) = (void (*)(const char *))arch_panic;
	int module;

	if (done || ++frames < HALO_DC_BUG_REPORT_PROBE_FRAME)
		return;
	done = 1;
	if (!report.probe_scratch)
	{
		dbglog(DBG_INFO, "bug-report: probe: no scratch\n");
		return;
	}
	/* (the last frame rendered and flipped to: a flip still pending at the next vertical blank would show it over the
	screen; a real crash has none, its interrupts blocked for good) */
	pvr_wait_ready();
	thd_sleep(250);
	report.armed = 0;
	report.map_started = 0;

	irq_set_handler(EXC_ILLEGAL_INSTR, exception_handler, NULL);
	probe_fault();
	irq_set_handler(EXC_ILLEGAL_INSTR, NULL, NULL);
	probe_hold("crash");

	halt_and_catch_fire();
	probe_hold("halt");

	panic("bug report probe");
	probe_hold("panic");

	/* (the hang: this thread stops presenting until the vertical blank's watch sees it) */
	report.hang_shown = 0;
	report.frame_vblank = report.vblanks;
	report.armed = 1;
	while (!report.hang_shown && report.vblanks - report.frame_vblank < (HALO_DC_BUG_REPORT_HANG_SECONDS + 10) * 60)
		;
	probe_hold(report.hang_shown ? "hang" : "hang NOT SEEN");

	for (module = 3; module <= 5; module++)
	{
		halo_dc_bug_report_text(HALO_DC_BUG_REPORT_REPORT, 0, report.text);
		dbglog(DBG_INFO, "bug-report: REPORT %s\n", report.text);
		report.scratch = report.probe_scratch;
		report.probe_module = module;
		on_stack(report.scratch + SCRATCH_BYTES - 64, scan_draw);
		probe_hold(module == 3 ? "scan 3 px" : module == 4 ? "scan 4 px" : "scan 5 px");
	}
	dbglog(DBG_INFO, "bug-report: probe done\n");
	report.map_started = 1;
}
#endif
