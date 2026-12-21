/*
DC_PERF_OVERLAY.C

The bench's measures on the screen, for a console with no serial cable (a
GDEMU): in a build made with --perf-overlay (build.py), five lines of the
BIOS font in a band at the bottom of the screen, drawn last, over everything:

	39.8ms worst 50.1 tick 6.2x1.2 rnd 12/20
	prep 9.0 str 6.1 obj 7.2 fx 3.3
	hud 1.2 snd 0.5 pres 2.0 oth 0.9
	pvr 0.0 ta 478/0/501K lvl 0 d0 e0 s112
	heap 1072K vram 1486K tw 0/0 ow0 r0/0
(rnd: the PVR's render, ms, on average and the longest; ta: KB sent, the
TA's parameters, and dc_pvr.c's estimate of them; ow: the TA's worst
object pointer overflow, KB; d: the frames not rendered for the TA's
parameters' overflow; e: its other error events, counted (the frames
rendered); s: the budget's scale of the
estimate, percent; tw: the TA's worst frame's parameters and the
estimate's of it; dc_pvr.c's record, the TA's 0 in Flycast; r: the
textures refused for want of video memory and the world's passes the TA
budget refused, a base map's beige, in the line's interval)

frame time (the average of the last DC_BENCH_INTERVAL frames, and the worst
of them), then the budget lines of the project plan section 4 as the bench line has
them (dc_bench.h: the tick per tick, times the ticks a frame; preparation,
structure, objects, effects, HUD and 2D, sound, present, and the rest),
the wait for the PVR, the TA's bytes, the frame budget's level (0: the
Xbox's rendering), the triangles, what is free, the frame, and the textures
refused for want of video memory and the world's passes the TA budget
refused (a base map's beige), in the line's interval. Updated with each bench
line (dc_bench.c), so a photo of the screen is a bench line. In the top
right corner the same numbers, averaged over the last few lines, are a QR
code (dc_qr.c) that a phone's photo turns back into the bench's JSON
(dreamcast/tools/bench.py hardware --photo FILE). The log, the project log, "Milestone: Blood Gulch playable".

The BIOS font is read once, in main() before the game's threads: its
calls are BIOS system calls, which deadlock against the disc's streaming
mid-game (the first overlay drawn from the bench hung Blood Gulch). Its
glyphs (32-126) are kept as 1-bit rows and the lines composed from them.
*/

#include <kos.h>
#include <dc/biosfont.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_bench.h"
#include "dc_pvr.h"
#include "dc_qr.h"

#if defined(HALO_DC_PERF_OVERLAY) && defined(HALO_DC_PERF_HEADLESS)

/* port: build.py --perf-headless (with --dcload-console): the bench's counters and their texts, none of the overlay. No
band, no QR code drawn, no glyph table, no textures: their heap (about 207 KB: the band's pixels, the code's pixels
and modules) and video memory stay free. Each code's text goes to dcload's console as the same "qr: SLOT TEXT" line the
overlay build prints, so bench.py hardware --log reads it unchanged (dcload_run.py --headless). */

void halo_dc_perf_overlay_init(void) {}
void halo_dc_perf_overlay_update(const char *const *lines, int count) { (void)lines; (void)count; }
void halo_dc_perf_overlay_draw(void) {}

void halo_dc_perf_overlay_qr(const char *text)
{
	printf("qr: 0 %s\n", text);
}

void halo_dc_perf_overlay_qr_slot(int slot, const char *text)
{
	if (slot > 0 && slot < 2)
		printf("qr: %d %s\n", slot, text);
}

void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count)
{
	int page;

	/* (the overlay's slots 0 and 1 come first, its pages after: slot numbers 2 to 7) */
	for (page = 0; page < count && page < 6; page++)
		printf("qr: %d %s\n", 2 + page, texts[page]);
}

#elif defined(HALO_DC_PERF_OVERLAY)

#define OVERLAY_WIDTH 512
#define OVERLAY_HEIGHT 128 /* (a power of two: five lines of 24) */
#define OVERLAY_LINES 5
#if defined(HALO_DC_NETWORK_MP)
/* (the network disc's sixth line, its net line (dc_kos_net.c), a texture
of its own above the band: 32 KB, where a band of six took 128 KB more) */
#define NET_LINE_HEIGHT 32
#endif
#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480
#define OVERLAY_TOP (SCREEN_HEIGHT - 8 - OVERLAY_LINES * BFONT_HEIGHT)
#define OVERLAY_LEFT ((SCREEN_WIDTH - OVERLAY_WIDTH) / 2)
#define WHITE_565 0xffff
#define BLACK_565 0x0000

#define FIRST_GLYPH 32
#define GLYPH_COUNT 95

/* the QR code: its modules and a quiet zone of 4 on each side as texels of
a 128x128 texture, drawn QR_SCALE pixels a module in the top right corner
(version 10: 65 modules, 260 pixels: a phone at arm's length reads it).
Slot 1 is a second code left of it (the phase timers'); the pages (the
sample profile's, at its end) replace both and the band with up to
QR_PAGES codes, QR_PAGE_SCALE pixels a module, in two rows of three
centred on the screen (at 3 pixels a module the third column ran past
the screen's right edge: 52c81dd's profile photos read 4 of 6 pages) */
#define QR_TEXTURE 128
#define QR_QUIET 4
#define QR_SCALE 4
#define QR_MARGIN 8
#define QR_SLOTS 2
#define QR_PAGES 6
#define QR_PAGE_SCALE 2.5f

static struct
{
	uint16_t *pixels;
	pvr_ptr_t texels;
	int ready;
	/* each glyph's rows, a bit a pixel (BFONT_THIN_WIDTH of 16): from the
	heap, as the image has little room */
	uint16_t (*glyphs)[BFONT_HEIGHT];
	int glyphs_read;
	/* the QR codes' textures (each its modules with the quiet zone; a width
	of 0: none), the slots' then the pages', and the pixels they are made in */
	uint16_t *qr_pixels;
	pvr_ptr_t qr_texels[QR_SLOTS + QR_PAGES];
	int qr_width[QR_SLOTS + QR_PAGES];
	int pages;
#if defined(HALO_DC_NETWORK_MP)
	uint16_t *net_pixels;
	pvr_ptr_t net_texels;
	int net_ready;
#endif
} overlay;

/* main(), before the game's threads (not a constructor: KOS's hardware
isn't ready for a BIOS call that early on a console) */
void halo_dc_perf_overlay_init(void)
{
	static uint16_t cell[BFONT_THIN_WIDTH * BFONT_HEIGHT];
	char text[2] = { 0, 0 };
	int glyph, row, column;

	overlay.glyphs = malloc(sizeof(*overlay.glyphs) * GLYPH_COUNT);
	if (!overlay.glyphs)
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
			overlay.glyphs[glyph][row] = bits;
		}
	}
	overlay.glyphs_read = 1;
}

/* a line into the pixels at row top, from the glyphs */
static void line_compose(const char *text, int top)
{
	int x = 0, row, column;

	for (; *text && x + BFONT_THIN_WIDTH <= OVERLAY_WIDTH; text++, x += BFONT_THIN_WIDTH)
	{
		int glyph = (unsigned char)*text - FIRST_GLYPH;

		if (glyph < 0 || glyph >= GLYPH_COUNT)
			continue;
		for (row = 0; row < BFONT_HEIGHT; row++)
		{
			uint16_t bits = overlay.glyphs[glyph][row];
			uint16_t *out = overlay.pixels + (top + row) * OVERLAY_WIDTH + x;

			for (column = 0; column < BFONT_THIN_WIDTH; column++)
				out[column] = (bits >> column) & 1 ? WHITE_565 : BLACK_565;
		}
	}
}

/* the band's and the QR code's textures in video memory, taken at the first
frame's draw: before a map's textures, which may fill it (dc_xbox_pvr.c) */
static void video_memory_take(void)
{
	static int taken;

	if (taken)
		return;
	taken = 1;
	overlay.texels = pvr_mem_malloc(OVERLAY_WIDTH * OVERLAY_HEIGHT * 2);
	overlay.qr_texels[0] = pvr_mem_malloc(QR_TEXTURE * QR_TEXTURE * 2);
#if defined(HALO_DC_NETWORK_MP)
	overlay.net_texels = pvr_mem_malloc(OVERLAY_WIDTH * NET_LINE_HEIGHT * 2);
#endif
}

/* the lines, made into the texture (with each bench line) */
void halo_dc_perf_overlay_update(const char *const *lines, int count)
{
	int line;

	video_memory_take();
	if (!overlay.pixels)
	{
		overlay.pixels = memalign(32, OVERLAY_WIDTH * OVERLAY_HEIGHT * 2);
		if (!overlay.pixels || !overlay.texels)
		{
			printf("halo: perf overlay: no memory\n");
			return;
		}
	}
	if (!overlay.glyphs_read)
		return;
	memset(overlay.pixels, 0, OVERLAY_WIDTH * OVERLAY_HEIGHT * 2);
	for (line = 0; line < count && line < OVERLAY_LINES; line++)
		line_compose(lines[line], line * BFONT_HEIGHT);
	pvr_txr_load_ex(overlay.pixels, overlay.texels, OVERLAY_WIDTH, OVERLAY_HEIGHT, PVR_TXRLOAD_16BPP);
	overlay.ready = 1;
#if defined(HALO_DC_NETWORK_MP)
	/* (the sixth line into its own texture: composed where the band's are) */
	if (count > OVERLAY_LINES && overlay.net_texels &&
		(overlay.net_pixels || (overlay.net_pixels = memalign(32, OVERLAY_WIDTH * NET_LINE_HEIGHT * 2))))
	{
		uint16_t *band = overlay.pixels;

		overlay.pixels = overlay.net_pixels;
		memset(overlay.pixels, 0, OVERLAY_WIDTH * NET_LINE_HEIGHT * 2);
		line_compose(lines[OVERLAY_LINES], 0);
		overlay.pixels = band;
		pvr_txr_load_ex(overlay.net_pixels, overlay.net_texels, OVERLAY_WIDTH, NET_LINE_HEIGHT, PVR_TXRLOAD_16BPP);
		overlay.net_ready = 1;
	}
#endif
}

/* text as the code in texture index (a slot's or a page's) */
static void qr_make(int index, const char *text)
{
	/* (the modules from the heap: the image has little room) */
	static unsigned char *modules;
	int size, x, y;

	video_memory_take();
	if (!overlay.qr_pixels)
	{
		overlay.qr_pixels = memalign(32, QR_TEXTURE * QR_TEXTURE * 2);
		modules = malloc(DC_QR_MAXIMUM_SIZE * DC_QR_MAXIMUM_SIZE);
		if (!overlay.qr_pixels || !modules)
		{
			printf("halo: perf overlay: no memory for the QR code\n");
			overlay.qr_pixels = NULL;
			return;
		}
	}
	/* (with pages shown the slots are not drawn, and a page with no video
	memory of its own takes a slot's texture: a census disc on a map whose
	baked sky fills video memory, phase N62) */
	if (index < QR_SLOTS && overlay.pages)
		return;
	if (!overlay.qr_texels[index] && index >= QR_SLOTS &&
		!(overlay.qr_texels[index] = pvr_mem_malloc(QR_TEXTURE * QR_TEXTURE * 2)))
	{
		int slot;

		for (slot = 0; slot < QR_SLOTS && !overlay.qr_texels[index]; slot++)
		{
			overlay.qr_texels[index] = overlay.qr_texels[slot];
			overlay.qr_texels[slot] = NULL;
			overlay.qr_width[slot] = 0;
		}
	}
	if (!overlay.qr_texels[index] && !(overlay.qr_texels[index] = pvr_mem_malloc(QR_TEXTURE * QR_TEXTURE * 2)))
	{
		printf("halo: perf overlay: no video memory for QR code %d\n", index);
		return;
	}
#ifdef HALO_DC_DCLOAD_CONSOLE
	/* port: the code's text on the console, for dcload_run.py (bench.py hardware --log reads it as a photo's) */
	printf("qr: %d %s\n", index, text);
#endif
	if (!dc_qr_encode(text, (int)strlen(text), modules, &size))
	{
		printf("halo: perf overlay: the QR code's text is too long (%d bytes)\n", (int)strlen(text));
		overlay.qr_width[index] = 0;
		return;
	}
	/* (white around and under it: the quiet zone) */
	for (y = 0; y < QR_TEXTURE; y++)
		for (x = 0; x < QR_TEXTURE; x++)
		{
			int mx = x - QR_QUIET, my = y - QR_QUIET;
			int dark = mx >= 0 && my >= 0 && mx < size && my < size && modules[my * size + mx];

			overlay.qr_pixels[y * QR_TEXTURE + x] = dark ? BLACK_565 : WHITE_565;
		}
	pvr_txr_load_ex(overlay.qr_pixels, overlay.qr_texels[index], QR_TEXTURE, QR_TEXTURE, PVR_TXRLOAD_16BPP);
	overlay.qr_width[index] = size + 2 * QR_QUIET;
}

/* the QR code of text (dc_bench.c, with each bench line) */
void halo_dc_perf_overlay_qr(const char *text)
{
	qr_make(0, text);
}

/* a second code, left of the bench line's (dc_phase_timers.c's) */
void halo_dc_perf_overlay_qr_slot(int slot, const char *text)
{
	if (slot > 0 && slot < QR_SLOTS)
		qr_make(slot, text);
}

/* the pages in place of the slots and the band, from the next frame on
(dc_sample_profile.c's profile, which a photo of the screen reads back) */
#ifdef HALO_DC_STALLS_STRUCTURE
/* (build.py --stalls-structure, phase N67: the pages two at a time, the next
two every 10 s, in the first two pages' textures: a view whose textures
leave video memory for two codes, the roof's, shows them all in turn) */
static const char *qr_page_texts[QR_PAGES]; /* (the texts are the caller's statics; the array its stack's) */
static int qr_page_total, qr_page_pair = -1;
static unsigned long qr_page_frame;
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */

static void pages_turn(void)
{
	int pairs = (qr_page_total + 1) / 2, pair, page;

	if (!qr_page_total)
		return;
	pair = (int)((halo_dc_frames_presented - qr_page_frame) / 300) % pairs;
	if (pair == qr_page_pair)
		return;
	qr_page_pair = pair;
	for (page = 0; page < 2; page++)
	{
		if (2 * pair + page < qr_page_total)
			qr_make(QR_SLOTS + page, qr_page_texts[2 * pair + page]);
		else
			overlay.qr_width[QR_SLOTS + page] = 0;
	}
}
#endif

void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count)
{
	int page;

#ifdef HALO_DC_STALLS_STRUCTURE
	qr_page_total = count < QR_PAGES ? count : QR_PAGES;
	for (page = 0; page < qr_page_total; page++)
		qr_page_texts[page] = texts[page];
	qr_page_frame = halo_dc_frames_presented;
	qr_page_pair = -1;
	pages_turn();
	overlay.pages = 2;
	return;
#endif
	/* (set first: the slots' textures may become the pages', qr_make) */
	overlay.pages = count < QR_PAGES ? count : QR_PAGES;
	for (page = 0; page < count && page < QR_PAGES; page++)
		qr_make(QR_SLOTS + page, texts[page]);
}

/* a textured rectangle over everything (the band, the QR code) */
static void quad_draw(pvr_ptr_t texels, int width, int height, float x0, float y0, float x1, float y1, float u1,
	float v1)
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
	state.texture.width = (unsigned short)width;
	state.texture.height = (unsigned short)height;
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

/* the band, the frame's last draw (dc_xbox_pvr.c's present) */
void halo_dc_perf_overlay_draw(void)
{
	/* (the A/B disc's quiet window: no overlay, dc_bench.h) */
	if (DC_AB(DC_AB_QUIET))
		return;
	video_memory_take();
	float right = SCREEN_WIDTH - QR_MARGIN;
	int slot;

	if (overlay.pages)
	{
		int page;

#ifdef HALO_DC_STALLS_STRUCTURE
		pages_turn();
#endif
		for (page = 0; page < overlay.pages; page++)
		{
			int index = QR_SLOTS + page;
			float side = (float)overlay.qr_width[index] * QR_PAGE_SCALE, uv = (float)overlay.qr_width[index] / QR_TEXTURE;
			/* (version 10's 65 with its quiet zone, and 2 more between: 187.5
			pixels; the three columns and two rows centred) */
			float pitch = (float)(DC_QR_MAXIMUM_SIZE + 2 * QR_QUIET + 2) * QR_PAGE_SCALE;
			float x = (SCREEN_WIDTH - 3.0f * pitch) / 2.0f + (float)(page % 3) * pitch;
			float y = (SCREEN_HEIGHT - 2.0f * pitch) / 2.0f + (float)(page / 3) * pitch;

			if (overlay.qr_width[index])
				quad_draw(overlay.qr_texels[index], QR_TEXTURE, QR_TEXTURE, x, y, x + side, y + side, uv, uv);
		}
		return;
	}
	if (!overlay.ready)
		return;
	quad_draw(overlay.texels, OVERLAY_WIDTH, OVERLAY_HEIGHT, OVERLAY_LEFT, OVERLAY_TOP, OVERLAY_LEFT + OVERLAY_WIDTH,
		OVERLAY_TOP + OVERLAY_LINES * BFONT_HEIGHT, 1.0f, (float)(OVERLAY_LINES * BFONT_HEIGHT) / OVERLAY_HEIGHT);
#if defined(HALO_DC_NETWORK_MP)
	if (overlay.net_ready)
		quad_draw(overlay.net_texels, OVERLAY_WIDTH, NET_LINE_HEIGHT, OVERLAY_LEFT, OVERLAY_TOP - BFONT_HEIGHT,
			OVERLAY_LEFT + OVERLAY_WIDTH, OVERLAY_TOP, 1.0f, (float)BFONT_HEIGHT / NET_LINE_HEIGHT);
#endif
#ifdef HALO_DC_PERF_OVERLAY_NO_QR
	/* port: (--perf-overlay-no-qr) the band alone, for a screenshot of it */
	(void)right;
	(void)slot;
	return;
#endif
	/* (the slots from the right: the bench line's, then the next left of it) */
	for (slot = 0; slot < QR_SLOTS; slot++)
	{
		float side = (float)(overlay.qr_width[slot] * QR_SCALE), uv = (float)overlay.qr_width[slot] / QR_TEXTURE;

		if (!overlay.qr_width[slot])
			continue;
		quad_draw(overlay.qr_texels[slot], QR_TEXTURE, QR_TEXTURE, right - side, QR_MARGIN, right, QR_MARGIN + side, uv,
			uv);
		right -= side + QR_MARGIN;
	}
}

#elif defined(HALO_DC_PLAYTEST) || defined(HALO_DC_FPS_OVERLAY)

/* build.py --playtest's or --fps-overlay's frame counter, in place of the overlay: the frames a
second over the last half second, one small number in the top left corner
(inside a TV's safe area, left of the HUD's ammunition), white with a dark
edge on a clear ground. The BIOS font's digits are read in main(), as the
overlay's glyphs are; the number is made into a 64x32 texture twice a
second, and the frame draws one quad */

#define FPS_TEXTURE_WIDTH 64
#define FPS_TEXTURE_HEIGHT 32
#define FPS_LEFT 28.0f
#define FPS_TOP 26.0f
#define FPS_INTERVAL_MS 500
#define FPS_WHITE 0xffff /* ARGB1555 */
#define FPS_EDGE 0x8000
#define FPS_CLEAR 0x0000

static struct
{
	uint16_t glyphs[10][BFONT_HEIGHT];
	int glyphs_read;
	uint16_t *pixels;
	pvr_ptr_t texels;
	int shown;
	unsigned long frames;
	uint64_t since;
#ifdef HALO_DC_CORNER_MARK
	/* port: a feel test's mark (build.py --corner-mark; phase N11's "66") */
	pvr_ptr_t mark_texels;
	int mark_shown;
#endif
} fps;

void halo_dc_perf_overlay_init(void)
{
	static uint16_t cell[BFONT_THIN_WIDTH * BFONT_HEIGHT];
	char text[2] = { 0, 0 };
	int digit, row, column;

	for (digit = 0; digit < 10; digit++)
	{
		text[0] = (char)('0' + digit);
		memset(cell, 0, sizeof(cell));
		bfont_draw_str_ex(cell, BFONT_THIN_WIDTH, 0xffff, 0x0000, 16, true, text);
		for (row = 0; row < BFONT_HEIGHT; row++)
		{
			uint16_t bits = 0;

			for (column = 0; column < BFONT_THIN_WIDTH; column++)
				if (cell[row * BFONT_THIN_WIDTH + column])
					bits |= (uint16_t)(1u << column);
			fps.glyphs[digit][row] = bits;
		}
	}
	fps.glyphs_read = 1;
}

/* the number into the texture: each digit's pixels white, the pixels
beside them dark */
static void number_compose(unsigned long value, uint16_t *pixels, pvr_ptr_t texels)
{
	char text[8];
	int length = snprintf(text, sizeof(text), "%lu", value), index, row, column;

	memset(pixels, 0, FPS_TEXTURE_WIDTH * FPS_TEXTURE_HEIGHT * 2);
	for (index = 0; index < length && (index + 1) * BFONT_THIN_WIDTH + 2 <= FPS_TEXTURE_WIDTH; index++)
	{
		int left = 1 + index * BFONT_THIN_WIDTH;

		for (row = 0; row < BFONT_HEIGHT; row++)
		{
			uint16_t bits = fps.glyphs[text[index] - '0'][row];

			for (column = 0; column < BFONT_THIN_WIDTH; column++)
			{
				int dy, dx;

				if (!((bits >> column) & 1))
					continue;
				for (dy = -1; dy <= 1; dy++)
					for (dx = -1; dx <= 1; dx++)
					{
						uint16_t *out = pixels + (1 + row + dy) * FPS_TEXTURE_WIDTH + left + column + dx;

						if (*out != FPS_WHITE)
							*out = FPS_EDGE;
					}
				pixels[(1 + row) * FPS_TEXTURE_WIDTH + left + column] = FPS_WHITE;
			}
		}
	}
	pvr_txr_load_ex(pixels, texels, FPS_TEXTURE_WIDTH, FPS_TEXTURE_HEIGHT, PVR_TXRLOAD_16BPP);
}

static void fps_compose(unsigned long value)
{
	number_compose(value, fps.pixels, fps.texels);
	fps.shown = 1;
}

void halo_dc_perf_overlay_update(const char *const *lines, int count) { (void)lines; (void)count; }

/* a number texture's quad, its top left corner at LEFT, TOP */
static void number_quad_draw(pvr_ptr_t texels, float left, float top)
{
	struct dc_pvr_state state;
	struct dc_pvr_vertex corners[6];
	float x1 = left + FPS_TEXTURE_WIDTH, y1 = top + FPS_TEXTURE_HEIGHT;
	int index;

	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = DC_PVR_BLEND_SOURCE_ALPHA;
	state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	state.depth_compare = DC_PVR_DEPTH_ALWAYS;
	state.cull = DC_PVR_CULL_NONE;
	state.texture.texels = texels;
	state.texture.width = FPS_TEXTURE_WIDTH;
	state.texture.height = FPS_TEXTURE_HEIGHT;
	state.texture.format = DC_PVR_TEXELS_ARGB1555;
	/* (the texture's alpha used: dc_pvr.c's header_compile) */
	state.texture_alpha = 1;
	memset(corners, 0, sizeof(corners));
	corners[0].x = left; corners[0].y = top; corners[0].u = 0.0f; corners[0].v = 0.0f;
	corners[1].x = x1; corners[1].y = top; corners[1].u = 1.0f; corners[1].v = 0.0f;
	corners[2].x = left; corners[2].y = y1; corners[2].u = 0.0f; corners[2].v = 1.0f;
	corners[3] = corners[1];
	corners[4].x = x1; corners[4].y = y1; corners[4].u = 1.0f; corners[4].v = 1.0f;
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

/* the frame's last draw (dc_xbox_pvr.c's present) */
void halo_dc_perf_overlay_draw(void)
{
	extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
	uint64_t now = timer_ms_gettime64();

	if (!fps.glyphs_read)
		return;
	if (!fps.texels)
	{
		/* (at the first frame's draw, before a map's textures may fill video memory) */
		fps.texels = pvr_mem_malloc(FPS_TEXTURE_WIDTH * FPS_TEXTURE_HEIGHT * 2);
		fps.pixels = memalign(32, FPS_TEXTURE_WIDTH * FPS_TEXTURE_HEIGHT * 2);
		fps.frames = halo_dc_frames_presented;
		fps.since = now;
		if (!fps.texels || !fps.pixels)
		{
			fps.glyphs_read = 0;
			return;
		}
#ifdef HALO_DC_CORNER_MARK
		fps.mark_texels = pvr_mem_malloc(FPS_TEXTURE_WIDTH * FPS_TEXTURE_HEIGHT * 2);
		if (fps.mark_texels)
		{
			number_compose(HALO_DC_CORNER_MARK, fps.pixels, fps.mark_texels);
			fps.mark_shown = 1;
		}
#endif
	}
	if (now - fps.since >= FPS_INTERVAL_MS)
	{
		unsigned long frames = halo_dc_frames_presented - fps.frames;

		fps_compose((frames * 1000UL + (unsigned long)(now - fps.since) / 2) / (unsigned long)(now - fps.since));
		fps.frames = halo_dc_frames_presented;
		fps.since = now;
	}
#ifdef HALO_DC_CORNER_MARK
	/* port: a feel test's mark (phase N11), in the bottom right corner (the top
	left's ammunition count is in the way of anything beside the counter) */
	if (fps.mark_shown)
		number_quad_draw(fps.mark_texels, 640.0f - FPS_LEFT - FPS_TEXTURE_WIDTH,
			480.0f - FPS_TOP - FPS_TEXTURE_HEIGHT);
#endif
	if (!fps.shown)
		return;
	number_quad_draw(fps.texels, FPS_LEFT, FPS_TOP);
}

void halo_dc_perf_overlay_qr(const char *text) { (void)text; }
void halo_dc_perf_overlay_qr_slot(int slot, const char *text) { (void)slot; (void)text; }
void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count) { (void)texts; (void)count; }

#else

void halo_dc_perf_overlay_init(void) {}
void halo_dc_perf_overlay_update(const char *const *lines, int count) { (void)lines; (void)count; }
void halo_dc_perf_overlay_draw(void) {}
void halo_dc_perf_overlay_qr(const char *text) { (void)text; }
void halo_dc_perf_overlay_qr_slot(int slot, const char *text) { (void)slot; (void)text; }
void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count) { (void)texts; (void)count; }

#endif
