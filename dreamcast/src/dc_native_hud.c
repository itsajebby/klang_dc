/*
DC_NATIVE_HUD.C

The native HUD (phase N6; on unless build.py --no-native-hud). The game's HUD code
decides what to draw (its elements, their states, colours and places, as
on the Xbox); what each element draws is made here, as quads of one 4-bit
atlas sent to the PVR's translucent list (dc_pvr_quads), in place of the
device's screen quads (dc_xbox_native.c's screen_quads_draw and meter type)
and their textures. The atlas is the converter's (the map container's HUDA
section: convert_map/hud_atlas.py, FORMAT.md): every multiplayer HUD
bitmap cropped to its texels of any alpha, a 16-entry palette bank for each
bitmap tag, the meters' cut positions, and the motion sensor's trail streak.

The seam is in the game's interface code (port: hunks, HALO_DC_NATIVE_HUD):
hud_draw.c's hud_draw_bitmap_internal draws here (every static element,
meter, digit, reticle, overlay, damage arrow, nav point and message icon
ends there), its residency checks (_texture_cache_bitmap_get_hardware_format)
ask the atlas first, and motion_sensor.c's render_motion_sensor draws its
contacts here, each with one trail quad in place of its ten samples. A
bitmap not in the atlas is drawn by the game as before, and said once.

A view's quads are sent at once (hud.c flushes them before the messages'
text and at the view's end), a header for each run of one palette bank.
An element's quads are kept, keyed by its inputs, and sent again while
they are the same (hud_draw.c's hunks: below, "the elements' quads
kept"): the game's placing and tag lookups for it are skipped too.

Drawn as the Xbox draws the HUD (alpha_multiply_add: ONE, INV_SRC_ALPHA,
the art premultiplied, tinted by the vertex colour). A meter is the
game's meter pixel shader (rasterizer_xbox_dynavobgeom.c; dc_xbox_native.c's
meter_texel) by runs: each band of its sprite's rows is lit up to the
column where its sweep reaches the fill, one quad for each of the shader's
runs (the gradient, the flash's edge, the flash, the empty background),
the gradient across each by its vertices' colours.
*/

#include "cseries.h"
#include "bitmaps/bitmap_group.h"
#include "bitmaps/bitmaps.h"
#include "render/render.h"
#include "tag_files/tag_groups.h"

#include <math.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_bench.h"
#include "dc_highwater.h"
#include "dc_pvr.h"
#include "dc_hud_half.h"

/* (the C library's, as the container reader's: not the game's debug ones) */
#undef free
#undef malloc

/* ---------- the section (FORMAT.md, "HUDA") */

#define HUDA_MAGIC 0x41445548u
#define HUDA_STREAK 0xFFFF
#define HUDA_FLAG_METER 1
#define HUDA_FLAG_INTERFACE 4

struct huda_header
{
	uint32_t magic;
	uint16_t width, height;
	uint16_t record_count, bank_count;
	uint32_t records_offset, palettes_offset, texels_offset, meters_offset;
	uint16_t meter_count, streak;
};

struct huda_record
{
	uint16_t tag_index, tag_salt, bitmap_index;
	uint16_t x0, y0, width, height;      /* the crop, in the bitmap's texels */
	uint16_t atlas_x, atlas_y;
	uint8_t bank, flags;
};

struct huda_meter
{
	uint16_t record, band_count;
	uint16_t x0, y0, x1, y1;             /* the sprite, in the bitmap's texels */
	uint32_t bands_offset;
};

struct huda_band
{
	uint16_t y0, y1, x0, count;
	uint8_t decreasing, pad[3];
	/* (count sweeps follow, a byte each, non-decreasing in the band's
	order: from x0 up, or from x0 + count - 1 down) */
};

typedef char huda_header_size[sizeof(struct huda_header) == 32 ? 1 : -1];
typedef char huda_record_size[sizeof(struct huda_record) == 20 ? 1 : -1];
typedef char huda_meter_size[sizeof(struct huda_meter) == 16 ? 1 : -1];
typedef char huda_band_size[sizeof(struct huda_band) == 12 ? 1 : -1];

/* ---------- state */

enum
{
	LOOKUP_CACHE = 64,
	/* the quads made since the last flush (a view's HUD is sent at once) */
	/* (sized by what the maps' HUDs use, build.py --highwater, 2026-10-30:
	at most 66 quads in a flush, 304 in the pool; a full batch flushes, a full
	pool is recorded again) */
	BATCH = 128,
	/* the elements' quads kept for drawing again, and the elements */
	POOL = 512,
	ENTRIES = 256,
	/* a flush's runs sent at once (--hud-batch; more go in another write) */
	RUNS = 48,
};

/* an element's quads as last made, and the inputs they were made from */
struct entry
{
	void const *element;
	uint32_t view, key;
	uint16_t first, count, room;
	boolean valid;
};

static struct
{
	boolean open;
	struct dc_pvr_texture atlas;
	float inverse_width, inverse_height;
	/* the tables (records, meters and bands), kept; the texels and
	palettes are in video memory */
	unsigned char *tables;
	unsigned long tables_size;
	struct huda_record const *records;
	unsigned long record_count;
	struct huda_meter const *meters;
	unsigned long meter_count;
	long streak;
	/* bitmap -> record (-1: none), by the bitmap's address */
	struct { void const *bitmap; long record; } cache[LOOKUP_CACHE];
	struct dc_pvr_vertex quads[BATCH * 4];
	unsigned char quad_bank[BATCH], quad_added[BATCH];
	unsigned long quad_count;
	struct dc_pvr_state state;
	/* (a flush's runs, for dc_pvr_quad_runs: --hud-batch) */
	struct dc_pvr_state run_states[RUNS];
	unsigned short run_quads[RUNS];
	/* the elements' quads kept (drawn again while their inputs are the same) */
	struct entry entries[ENTRIES];
	struct dc_pvr_vertex pool[POOL * 4];
	unsigned char pool_bank[POOL], pool_added[POOL];
	unsigned long pool_used;
	struct entry *recording;
	unsigned long recording_first;
	boolean recording_broken;
	unsigned long pool_generation;
	/* a panel's quads kept (dc_native_hud_panel_begin): the one being
	recorded, where its quads start in the batch, whether a flush or a
	draw of the game's own came between; replaying, the panel's draws are
	not made (dc_native_hud_suppressed) */
	struct entry *panel;
	unsigned long panel_first, panel_generation;
	boolean panel_broken, suppressing;
#ifdef HALO_DC_HUD_PANELS_CHECK
	struct entry *panel_check;
	unsigned long panel_checks, panel_mismatches;
#endif
	unsigned long suppressed_quads;

	unsigned long not_drawn_told;
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	unsigned long flush_count;
	boolean wide_inner_off;   /* (a region being made whole: its elements' and panels' own keeps are not made) */
#endif
} hud;

#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
/* ---------- a region's quads kept whole (phase NH-W, build.py --hud-retained-wide)

The weapon interface (the crosshair, the weapon's panel, the grenades') and the unit panel (the shield, the health,
the sensor's statics, the flashlight) of a view, kept as the runs of quads the game's code made and sent again while a
snapshot of every raw input the code reads is the same as when they were made: the game's code does not run. A region's
code leaves the HUD's state as it found it (the flash times, the last values) when it is at rest; a capture is kept only
when it did, so a skip leaves the state as the code would (the snapshot's first words are that state, compared after).
Not kept: a capture that read the game's time (a flash, an animated crosshair), made a draw of the game's own, or
flushed the batch. The unit panel's sensor contacts are drawn live between its two runs (the call the game makes there). */

enum
{
	WIDE_VIEWS = 4,
	WIDE_REGIONS = 2,
	WIDE_WORDS = 64,
};

struct wide
{
	struct entry run[2];                /* the quads before the sensor's contacts, and after them */
	uint32_t snap[WIDE_WORDS];
	uint16_t words;
	uint32_t generation, view;
	boolean valid, sensor, rest;        /* a capture is kept; the contacts go between the runs; the last capture was rejected */
	uint8_t rest_frames;
	short corner_x, corner_y;
};

static struct wide wide[WIDE_VIEWS][WIDE_REGIONS];
unsigned long dc_native_hud_time_reads;

static struct
{
	boolean active, contacts, broken, check_hit;
	struct wide *region;
	unsigned long first, split_at, resume_at, flush_a, flush_b, time_reads, generation;
	unsigned state_words, words;
	short corner_x, corner_y;
	uint32_t snap[WIDE_WORDS];
	struct wide const *hit;
} wide_run;

unsigned long halo_dc_hudw_hits, halo_dc_hudw_misses, halo_dc_hudw_kept, halo_dc_hudw_time, halo_dc_hudw_state,
	halo_dc_hudw_broken, halo_dc_hudw_room, halo_dc_hudw_checked, halo_dc_hudw_different, halo_dc_hudw_bypass;
unsigned long halo_dc_hudw_rested;
/* (by region: the weapon interface's, the unit panel's) */
unsigned long halo_dc_hudw_hits_by[WIDE_REGIONS], halo_dc_hudw_time_by[WIDE_REGIONS], halo_dc_hudw_state_by[WIDE_REGIONS];
#endif

#ifdef HALO_DC_PROBE_NH
/* (PROBE, phase NH: below, dc_native_hud_probe_capture) */
static struct
{
	unsigned long flushes, mark, mark_flushes;
	struct dc_pvr_vertex quads[4][96 * 4];
	unsigned char bank[4][96], added[4][96];
	unsigned long count[4];
	boolean valid[4];
} nh_probe;
#endif

/* ---------- loading */

void dc_native_hud_close(void);
static void pool_reset(void);

void dc_native_hud_open(
	void *payload,
	unsigned long size)
{
	struct huda_header header;
	unsigned long tables_end;

	dc_native_hud_close();
	if (!payload)
		return;
	memcpy(&header, payload, sizeof(header));
	tables_end = header.texels_offset;
	if (size < sizeof(header) || header.magic != HUDA_MAGIC || header.records_offset != sizeof(header) ||
		header.texels_offset + (unsigned long)header.width * header.height / 2 > size ||
		header.records_offset + (unsigned long)header.record_count * sizeof(struct huda_record) > tables_end ||
		header.palettes_offset + header.bank_count * 32UL > tables_end || header.bank_count > 64 ||
		(header.meters_offset && header.meters_offset + header.meter_count * sizeof(struct huda_meter) >
			tables_end))
	{
		printf("halo: native HUD: the map's HUDA section is not one this reads: the game draws the HUD\n");
		free(payload);
		return;
	}
	if (!dc_pvr_texture_load_ex(&hud.atlas, (uint16_t const *)((unsigned char const *)payload +
		header.texels_offset), header.width, header.height, DC_PVR_TEXELS_PALETTE4, 1))
	{
		printf("halo: native HUD: no video memory for its %u x %u atlas: the game draws the HUD\n",
			header.width, header.height);
		free(payload);
		return;
	}
	dc_pvr_palette(0, (uint16_t const *)((unsigned char const *)payload + header.palettes_offset),
		header.bank_count * 16UL);
	/* (the tables kept, the rest freed) */
	hud.tables = malloc(tables_end);
	if (!hud.tables)
	{
		dc_pvr_texture_free(&hud.atlas);
		free(payload);
		return;
	}
	memcpy(hud.tables, payload, tables_end);
	hud.tables_size = tables_end;
	free(payload);
	hud.records = (struct huda_record const *)(hud.tables + header.records_offset);
	hud.record_count = header.record_count;
	hud.meters = header.meters_offset ? (struct huda_meter const *)(hud.tables + header.meters_offset) : NULL;
	hud.meter_count = header.meters_offset ? header.meter_count : 0;
	hud.streak = header.streak == 0xFFFF ? -1 : (long)header.streak;
	hud.inverse_width = 1.0f / header.width;
	hud.inverse_height = 1.0f / header.height;
	memset(&hud.state, 0, sizeof(hud.state));
	hud.state.list = DC_PVR_LIST_TRANSLUCENT;
	hud.state.source_blend = DC_PVR_BLEND_ONE;
	hud.state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	hud.state.depth_compare = DC_PVR_DEPTH_ALWAYS;
	hud.state.depth_write = FALSE;
	hud.state.cull = DC_PVR_CULL_NONE;
	hud.state.texture_alpha = TRUE;
	hud.state.bilinear = TRUE;
	hud.state.clamp_u = hud.state.clamp_v = TRUE;
	hud.state.texture = hud.atlas;
	pool_reset();
	hud.open = TRUE;
	printf("halo: native HUD: %u bitmaps in a %u x %u atlas (%lu KB of video memory), %u palette banks, "
		"%u meter sprites\n", header.record_count, header.width, header.height,
		(unsigned long)header.width * header.height / 2048, header.bank_count, header.meter_count);
}

#ifdef HALO_DC_HUD_HALF_RATE_ANY
static void hha_forget(void);
#endif

void dc_native_hud_close(void)
{
#ifdef HALO_DC_HUD_HALF_RATE_ANY
	hha_forget(); /* (phase HA: the map's arena's) */
#endif
	dc_pvr_texture_free(&hud.atlas);
	free(hud.tables);
	memset(&hud, 0, sizeof(hud));
}

/* ---------- the atlas's records */

static long record_find(
	unsigned tag_index,
	unsigned bitmap_index)
{
	long low = 0, high = (long)hud.record_count - 1;

	while (low <= high)
	{
		long middle = (low + high) / 2;
		struct huda_record const *record = &hud.records[middle];
		long order = record->tag_index != tag_index ? (long)record->tag_index - (long)tag_index :
			(long)record->bitmap_index - (long)bitmap_index;

		if (!order)
			return middle;
		if (order < 0)
			low = middle + 1;
		else
			high = middle - 1;
	}
	return -1;
}

/* the bitmap's record in the atlas, or NULL */
static struct huda_record const *record_of(
	struct bitmap_data const *bitmap)
{
	unsigned slot = ((uintptr_t)bitmap >> 4) & (LOOKUP_CACHE - 1);
	long record = -1;

	if (!hud.open || !bitmap)
		return NULL;
	if (hud.cache[slot].bitmap == bitmap)
		record = hud.cache[slot].record;
	else
	{
		long tag_index = bitmap->tag_index;

		if (tag_index != NONE)
		{
			struct bitmap_group const *group = bitmap_group_get(tag_index);
			struct bitmap_data const *first = (struct bitmap_data const *)group->bitmaps.address;
			long bitmap_index = (long)(bitmap - first);

			if (bitmap_index >= 0 && bitmap_index < group->bitmaps.count)
				record = record_find((unsigned)(tag_index & 0xFFFF), (unsigned)bitmap_index);
		}
		hud.cache[slot].bitmap = bitmap;
		hud.cache[slot].record = record;
	}
	return record < 0 ? NULL : &hud.records[record];
}

/* port: (hud_draw.h) the bitmap is drawn from the atlas: it needs no
texture of its own */
boolean dc_native_hud_has(
	struct bitmap_data const *bitmap)
{
	return record_of(bitmap) != NULL;
}

#ifdef HALO_DC_PRELOAD_FIRST_SIGHT
/* port: (the map-start preload's, phase N60) a converted bitmap the atlas
draws: its texture is never drawn */
int dc_native_hud_has_record(
	unsigned tag_index,
	unsigned bitmap_index)
{
	return hud.open && record_find(tag_index & 0xFFFF, bitmap_index) >= 0;
}
#endif

/* ---------- quads

A view's quads are sent in runs of one palette bank and blend, a polygon
header each: by a call of dc_pvr_quads a run, or with --hud-batch (phase
N6's 3c) all of them in one write (dc_pvr_quad_runs) */

static boolean batch_on(void)
{
#if defined(HALO_DC_HUD_PANELS_AB)
	return DC_AB2(DC_AB2_HUD_BATCH) != 0;
#elif defined(HALO_DC_HUD_BATCH)
	return TRUE;
#else
	return FALSE;
#endif
}

/* the quads made so far into the PVR's translucent list, in the order made,
a header for each run of one palette bank and blend */
static void quads_flush(void)
{
	unsigned long first = 0, quad, runs = 0, sent = 0;

	if (!hud.quad_count)
		return;
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	hud.flush_count++;
#endif
#ifdef HALO_DC_PROBE_NH
	nh_probe.flushes++;
#endif
	/* (an element or a panel being recorded across a flush is not kept) */
	if (hud.recording)
		hud.recording_broken = TRUE;
	if (hud.panel)
		hud.panel_broken = TRUE;
	dc_pvr_kind = DC_PVR_KIND_OTHER;
	dc_pvr_owner = NULL;
	for (quad = 1; quad <= hud.quad_count; quad++)
	{
		if (quad < hud.quad_count && hud.quad_bank[quad] == hud.quad_bank[first] &&
			hud.quad_added[quad] == hud.quad_added[first])
		{
			continue;
		}
		hud.state.texture.palette = hud.quad_bank[first];
		hud.state.destination_blend = hud.quad_added[first] ? DC_PVR_BLEND_ONE : DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
		if (batch_on())
		{
			/* (the runs gathered, sent in one write below) */
			if (runs == RUNS)
			{
				dc_pvr_quad_runs(hud.run_states, hud.run_quads, runs, &hud.quads[sent * 4]);
				sent = first;
				runs = 0;
			}
			hud.run_states[runs] = hud.state;
			hud.run_quads[runs++] = (unsigned short)(quad - first);
		}
		else
			dc_pvr_quads(&hud.state, &hud.quads[first * 4], quad - first);
		first = quad;
	}
	if (runs)
		dc_pvr_quad_runs(hud.run_states, hud.run_quads, runs, &hud.quads[sent * 4]);
	hud.quad_count = 0;
}

/* port: (hud.c) the HUD's quads so far sent: before a draw the game makes
itself over them, and at the view's end */
void dc_native_hud_flush(void)
{
	if (!hud.open)
		return;
	quads_flush();
	/* (the game's own draw follows: a panel recorded across it is not kept,
	even with nothing in the batch) */
	if (hud.panel)
		hud.panel_broken = TRUE;
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	if (wide_run.active && !wide_run.contacts)
		wide_run.broken = TRUE;
#endif
}

#ifdef HALO_DC_PROBE_NH
/* port: PROBE (phase NH, an internal note; dc_bench.h's DC_NH_PANELS): a view's panels' quads as its last
baseline frame made them (the batch from dc_native_hud_probe_mark to dc_native_hud_probe_capture, when nothing was flushed
between), sent again in a probe frame in place of the game's panels' code (hud.c). A measuring build only */
static struct dc_pvr_vertex *quad_new(unsigned bank, boolean added);

enum { NH_VIEWS = 4, NH_QUADS = 96 };
unsigned long halo_dc_nh_captures, halo_dc_nh_replays, halo_dc_nh_misses;

boolean dc_native_hud_probe_ready(
	short view)
{
	boolean ready = hud.open && view >= 0 && view < NH_VIEWS && nh_probe.valid[view];

	if (!ready)
		halo_dc_nh_misses++;
	return ready;
}

void dc_native_hud_probe_mark(void)
{
	nh_probe.mark = hud.quad_count;
	nh_probe.mark_flushes = nh_probe.flushes;
}

void dc_native_hud_probe_capture(
	short view)
{
	unsigned long count;

	if (!hud.open || view < 0 || view >= NH_VIEWS)
		return;
#ifdef HALO_DC_PROBE_N168_STRIP
	{
		extern int dc_n168_fp_hold; /* (PROBE, N168's strip: the HUD kept as a step shows it, not while stepping) */
		if (dc_n168_fp_hold != 0)
			return;
	}
#endif
	count = hud.quad_count - nh_probe.mark;
	/* (a flush between, or more than the room: the view's last capture stands) */
	if (nh_probe.flushes != nh_probe.mark_flushes || hud.quad_count < nh_probe.mark || count > NH_QUADS)
		return;
	memcpy(nh_probe.quads[view], &hud.quads[nh_probe.mark * 4], count * 4 * sizeof(struct dc_pvr_vertex));
	memcpy(nh_probe.bank[view], &hud.quad_bank[nh_probe.mark], count);
	memcpy(nh_probe.added[view], &hud.quad_added[nh_probe.mark], count);
	nh_probe.count[view] = count;
	nh_probe.valid[view] = TRUE;
	halo_dc_nh_captures++;
}

void dc_native_hud_probe_replay(
	short view)
{
	unsigned long quad;

	for (quad = 0; quad < nh_probe.count[view]; quad++)
		memcpy(quad_new(nh_probe.bank[view][quad], nh_probe.added[view][quad]), &nh_probe.quads[view][quad * 4],
			4 * sizeof(struct dc_pvr_vertex));
	halo_dc_nh_replays++;
}
#endif

/* a quad's four vertices to fill, in the batch */
static struct dc_pvr_vertex *quad_new(
	unsigned bank,
	boolean added)
{
	if (hud.quad_count == BATCH)
		quads_flush();
	/* (a draw a replayed panel should not make: counted, said once) */
	if (hud.suppressing)
		hud.suppressed_quads++;
	hud.quad_bank[hud.quad_count] = (unsigned char)bank;
	hud.quad_added[hud.quad_count] = (unsigned char)added;
	HIGHWATER("hud_batch", hud.quad_count + 1);
	return &hud.quads[hud.quad_count++ * 4];
}

/* ---------- the elements' quads kept

An element (a static element, meter or number of the game's HUD tags) is
drawn from the same inputs nearly every frame (fewer than 1% of frames
change any but the magazine and the reticle: the task's census). Its
quads are kept as made, keyed by the element, the view (its window) and
its inputs (its colour, its values, its flags), and sent again while they
are the same, the game's placing and lookups skipped (hud_draw.c's port
hunks: dc_native_hud_replay, dc_native_hud_record_end). */

static uint32_t view_key(void)
{
	uint32_t key = (uint32_t)render.local_player_index * 0x9E3779B1u;

	key = (key ^ (uint16_t)render.camera.window_bounds.x0) * 16777619u;
	key = (key ^ (uint16_t)render.camera.window_bounds.y0) * 16777619u;
	key = (key ^ (uint16_t)render.camera.window_bounds.x1) * 16777619u;
	key = (key ^ (uint16_t)render.camera.window_bounds.y1) * 16777619u;
	key = (key ^ (uint16_t)render.camera.viewport_bounds.x0) * 16777619u;
	key = (key ^ (uint16_t)render.camera.viewport_bounds.y0) * 16777619u;
	/* (port: phase MF7: kept quads are in the PVR's x scale) */
	key = (key ^ (uint32_t)dc_pvr_x_scale) * 16777619u;
	return key;
}

static void pool_reset(void)
{
	memset(hud.entries, 0, sizeof(hud.entries));
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	memset(wide, 0, sizeof(wide));
#endif
	hud.pool_used = 0;
	hud.pool_generation++;
}

/* the element's entry in the view, or an empty one to fill (NULL: none
free near its slot) */
static struct entry *entry_find(
	void const *element,
	uint32_t view)
{
	unsigned slot = (unsigned)((((uintptr_t)element >> 2) ^ view) * 2654435761u) % ENTRIES, probe;
	struct entry *entry = NULL;

	for (probe = 0; probe < 8; probe++)
	{
		struct entry *candidate = &hud.entries[(slot + probe) % ENTRIES];

		if (candidate->element == element && candidate->view == view)
			return candidate;
		if (!candidate->element && !entry)
			entry = candidate;
	}
	return entry;
}

#if defined(HALO_DC_HUD_RUN_COPY) || defined(HALO_DC_HUD_RUN_COPY_AB)
/* port: a kept entry's quads copied into the batch as one run (build.py
--hud-run-copy; N52's find 3, #12): each kept quad was a call of memcpy
(112 bytes, through csmemcpy to newlib's word loop), about 172 a frame at
CTF 4p, and each batch line it wrote was read first. A run of quads is
copied by words, the batch's whole lines allocated by movca.l (not read:
every word of them is written) and the pool read a line ahead. The batch
is flushed where quad_new would flush it, so the same quads go out in the
same batches */
#ifdef HALO_DC_HUD_RUN_COPY_AB
#define HUD_RUN_COPY DC_AB3(DC_AB3_HUD_RUN_COPY)
#else
#define HUD_RUN_COPY 1
#endif

/* WORDS words from SOURCE to DESTINATION (both word aligned) */
static void run_copy(
	uint32_t *destination,
	uint32_t const *source,
	unsigned long words)
{
	while (words && ((uintptr_t)destination & 31))
	{
		*destination++ = *source++;
		words--;
	}
	while (words >= 8)
	{
		register uint32_t first __asm__("r0") = source[0];

		__builtin_prefetch(source + 8);
		__asm__ volatile("movca.l r0,@%0" : : "r"(destination), "r"(first) : "memory");
		destination[1] = source[1];
		destination[2] = source[2];
		destination[3] = source[3];
		destination[4] = source[4];
		destination[5] = source[5];
		destination[6] = source[6];
		destination[7] = source[7];
		destination += 8;
		source += 8;
		words -= 8;
	}
	while (words--)
		*destination++ = *source++;
}

static void entry_draw_run(
	struct entry const *entry)
{
	unsigned long quad = entry->first, end = (unsigned long)entry->first + entry->count;

	while (quad < end)
	{
		unsigned long count, index;

		if (hud.quad_count == BATCH)
			quads_flush();
		count = MIN(end - quad, (unsigned long)(BATCH - hud.quad_count));
		if (hud.suppressing)
			hud.suppressed_quads += count;
		for (index = 0; index < count; index++)
		{
			hud.quad_bank[hud.quad_count + index] = hud.pool_bank[quad + index];
			hud.quad_added[hud.quad_count + index] = hud.pool_added[quad + index];
		}
		HIGHWATER("hud_batch", hud.quad_count + count);
		run_copy((uint32_t *)&hud.quads[hud.quad_count * 4], (uint32_t const *)&hud.pool[quad * 4],
			count * 4 * sizeof(struct dc_pvr_vertex) / sizeof(uint32_t));
#ifdef HALO_DC_HUD_RUN_COPY_CHECK
		if (memcmp(&hud.quads[hud.quad_count * 4], &hud.pool[quad * 4], count * 4 * sizeof(struct dc_pvr_vertex)))
			printf("hud-run-copy: DIFFERENCE quads %lu..%lu\n", quad, quad + count);
		{
			static unsigned long copied;

			if (!(++copied & 1023))
				printf("hud-run-copy: %lu runs copied and compared\n", copied);
		}
#endif
		hud.quad_count += count;
		quad += count;
	}
}
#endif

/* the entry's kept quads added to the batch */
static void entry_draw(
	struct entry const *entry)
{
	unsigned long quad;

#if defined(HALO_DC_HUD_RUN_COPY) || defined(HALO_DC_HUD_RUN_COPY_AB)
	if (HUD_RUN_COPY)
	{
		entry_draw_run(entry);
		return;
	}
#endif
	for (quad = entry->first; quad < (unsigned long)entry->first + entry->count; quad++)
	{
		struct dc_pvr_vertex *v = quad_new(hud.pool_bank[quad], hud.pool_added[quad]);

		memcpy(v, &hud.pool[quad * 4], 4 * sizeof(*v));
	}
}

/* the batch's quads from first on kept as the entry's (FALSE: the pool is
full, everything made again from the next frame) */
static boolean entry_keep_range(
	struct entry *entry,
	unsigned long batch_first,
	unsigned long batch_end)
{
	unsigned long count = batch_end - batch_first, first;

	if (count <= entry->room && entry->room)
		first = entry->first;
	else
	{
		if (hud.pool_used + count > POOL)
		{
			{ static long resets; resets++; HIGHWATER("hud_pool_resets", resets); }
			pool_reset();
			return FALSE;
		}
		first = hud.pool_used;
		hud.pool_used += count;
		HIGHWATER("hud_pool", hud.pool_used);
		entry->room = (uint16_t)count;
	}
	memcpy(&hud.pool[first * 4], &hud.quads[batch_first * 4], count * 4 * sizeof(struct dc_pvr_vertex));
	memcpy(&hud.pool_bank[first], &hud.quad_bank[batch_first], count);
	memcpy(&hud.pool_added[first], &hud.quad_added[batch_first], count);
	entry->first = (uint16_t)first;
	entry->count = (uint16_t)count;
	entry->valid = TRUE;
	return TRUE;
}

static boolean entry_keep(
	struct entry *entry,
	unsigned long batch_first)
{
	return entry_keep_range(entry, batch_first, hud.quad_count);
}

/* TRUE: the element's quads, kept from the same inputs, are drawn; FALSE:
the game draws it, recorded (until dc_native_hud_record_end) */
boolean dc_native_hud_replay(
	void const *element,
	uint32_t key)
{
	uint32_t view;
	struct entry *entry;

	hud.recording = NULL;
	if (!hud.open)
		return FALSE;
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	if (hud.wide_inner_off)
		return FALSE;
#endif
	view = view_key();
	entry = entry_find(element, view);
	if (!entry)
		return FALSE;
	if (entry->element == element && entry->valid && entry->key == key)
	{
		entry_draw(entry);
		return TRUE;
	}
	entry->element = element;
	entry->view = view;
	entry->key = key;
	entry->valid = FALSE;
	hud.recording = entry;
	hud.recording_first = hud.quad_count;
	hud.recording_broken = FALSE;
	return FALSE;
}

void dc_native_hud_record_end(void)
{
	struct entry *entry = hud.recording;

	hud.recording = NULL;
	if (entry && !hud.recording_broken)
		entry_keep(entry, hud.recording_first);
}

/* ---------- a panel's quads kept (phase N6's 3c: build.py --hud-panels)

A panel (the weapon's elements, after its states are worked out; the unit's
background, shield and health) is drawn from the same inputs nearly every
frame. Its quads are kept as made, keyed by the panel, the view and its
inputs (the caller's hash of every state its elements read), and sent
again while they are the same: the game's per-element calls skipped (the
weapon's) or made with nothing drawn (the unit's, whose code also keeps
its states: dc_native_hud_suppressed). A panel with a draw of the game's
own or a flush inside is not kept. --hud-panels-check draws every panel
and compares it with what was kept. */

static boolean panels_on(void)
{
#if defined(HALO_DC_HUD_PANELS_AB)
	return DC_AB2(DC_AB2_HUD_PANELS) != 0;
#elif defined(HALO_DC_HUD_PANELS)
	return TRUE;
#else
	return FALSE;
#endif
}

/* a hash of size bytes into the key (FNV-1a) */
uint32_t dc_native_hud_hash(
	uint32_t key,
	void const *data,
	unsigned long size)
{
	unsigned char const *at = (unsigned char const *)data;

	while (size--)
		key = (key ^ *at++) * 16777619u;
	return key;
}

/* TRUE: the panel's kept quads are drawn, its draws are to be skipped (or
are not made: dc_native_hud_suppressed) until dc_native_hud_panel_end;
FALSE: the game draws it, recorded */
boolean dc_native_hud_panel_begin(
	void const *panel,
	uint32_t key)
{
	uint32_t view;
	struct entry *entry;

	hud.panel = NULL;
	hud.suppressing = FALSE;
#ifdef HALO_DC_HUD_PANELS_CHECK
	hud.panel_check = NULL;
#endif
	if (!hud.open || !panels_on())
		return FALSE;
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	if (hud.wide_inner_off)
		return FALSE;
#endif
	view = view_key();
	/* (an odd address: a panel's key never an element's) */
	panel = (char const *)panel + 1;
	entry = entry_find(panel, view);
	if (!entry)
		return FALSE;
	if (entry->element == panel && entry->valid && entry->key == key)
	{
#ifdef HALO_DC_HUD_PANELS_CHECK
		/* (drawn as usual, compared at the end) */
		hud.panel_check = entry;
#else
		entry_draw(entry);
		hud.suppressing = TRUE;
		return TRUE;
#endif
	}
	else
	{
		entry->element = panel;
		entry->view = view;
		entry->key = key;
		entry->valid = FALSE;
	}
	hud.panel = entry;
	hud.panel_first = hud.quad_count;
	hud.panel_generation = hud.pool_generation;
	hud.panel_broken = FALSE;
	return FALSE;
}

void dc_native_hud_panel_end(void)
{
	struct entry *entry = hud.panel;

	hud.panel = NULL;
	if (hud.suppressing)
	{
		hud.suppressing = FALSE;
		if (hud.suppressed_quads)
		{
			printf("halo: native HUD: a replayed panel drew %lu quads anyway\n", hud.suppressed_quads);
			hud.suppressed_quads = 0;
		}
		return;
	}
	if (!entry || hud.panel_broken || hud.panel_generation != hud.pool_generation)
		return;
#ifdef HALO_DC_HUD_PANELS_CHECK
	if (hud.panel_check)
	{
		unsigned long count = hud.quad_count - hud.panel_first;
		boolean same = count == entry->count &&
			!memcmp(&hud.pool[entry->first * 4], &hud.quads[hud.panel_first * 4],
				count * 4 * sizeof(struct dc_pvr_vertex)) &&
			!memcmp(&hud.pool_bank[entry->first], &hud.quad_bank[hud.panel_first], count);

		hud.panel_checks++;
		if (!same && hud.panel_mismatches++ < 8)
			printf("halo: native HUD: panel check: %p kept %u quads, drawn %lu: different\n", entry->element,
				entry->count, count);
		if (hud.panel_checks % 2000 == 0)
			printf("halo: native HUD: panel check: %lu replays checked, %lu different\n", hud.panel_checks,
				hud.panel_mismatches);
		hud.panel_check = NULL;
		if (same)
			return;
	}
#endif
	entry_keep(entry, hud.panel_first);
}

/* port: TRUE while a replayed panel's own draws are to make nothing
(hud_draw.c's primitives) */
boolean dc_native_hud_suppressed(void)
{
	return hud.suppressing;
}

/* (a draw of the game's own: what is being recorded is not kept) */
static void recordings_break(void)
{
	hud.recording_broken = TRUE;
	if (hud.panel)
		hud.panel_broken = TRUE;
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	if (wide_run.active && !wide_run.contacts)
		wide_run.broken = TRUE;
#endif
}


#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
/* ---------- a region kept whole: the calls (hud_unit.c, hud_weapon.c; hud_draw.h)

begin: the snapshot's WORDS words (the first STATE_WORDS of them the HUD state the region's code writes) compared with
the view's kept capture of the REGION. TRUE: its runs are drawn by wide_draw(0) and wide_draw(1), the contacts between
them where wide_sensor says, and the game's code is skipped. FALSE: the game's code runs, and end(after) keeps what it
made when it left that state as it found it */

/* whether the region is tried this frame, before its snapshot is built: not in an A/B window that has it off, and not
while the view's last capture was refused for the game's time or a draw of its own (a flash, an animated crosshair: its
snapshot would cost and keep nothing), but every eighth frame of them, to find it kept again */
unsigned char dc_native_hud_wide_enabled(
	unsigned region)
{
	unsigned view = (unsigned)render.local_player_index;

#if defined(HALO_DC_HUD_RETAINED_WIDE_AB)
	if (!(dc_hudw_flags & DC_HUDW_ON))
		return FALSE;
#endif
#ifndef HALO_DC_HUD_RETAINED_WIDE_CHECK
	if (view < WIDE_VIEWS && region < WIDE_REGIONS && wide[view][region].rest)
	{
		struct wide *w = &wide[view][region];

		if (++w->rest_frames & 7)
		{
			halo_dc_hudw_rested++;
			return FALSE;
		}
	}
#else
	(void)view;
	(void)region;
#endif
	return TRUE;
}

#define WIDE_NO_SPLIT 0xFFFFFFFFul
#define WIDE_RESUME_NONE 0xFFFFFFFEul

boolean dc_native_hud_wide_begin(
	unsigned region,
	uint32_t const *snap,
	unsigned words,
	unsigned state_words)
{
	unsigned view = (unsigned)render.local_player_index;
	struct wide *w;
	uint32_t key;

	wide_run.active = FALSE;
	wide_run.hit = NULL;
	wide_run.check_hit = FALSE;
	hud.wide_inner_off = FALSE;
	if (!hud.open || view >= WIDE_VIEWS || region >= WIDE_REGIONS || words > WIDE_WORDS)
	{
		halo_dc_hudw_bypass++;
		return FALSE;
	}
	w = &wide[view][region];
	key = view_key();
	if (w->valid && w->generation == hud.pool_generation && w->view == key && w->words == words &&
		!memcmp(w->snap, snap, words * sizeof(uint32_t)))
	{
		halo_dc_hudw_hits++;
		halo_dc_hudw_hits_by[region]++;
		wide_run.hit = w;
#ifdef HALO_DC_HUD_RETAINED_WIDE_CHECK
		wide_run.check_hit = TRUE;
#else
		return TRUE;
#endif
	}
	else
		halo_dc_hudw_misses++;
	wide_run.active = TRUE;
	wide_run.contacts = wide_run.broken = FALSE;
	wide_run.region = w;
	wide_run.first = hud.quad_count;
	wide_run.flush_a = hud.flush_count;
	wide_run.split_at = WIDE_NO_SPLIT;
	wide_run.resume_at = WIDE_RESUME_NONE;
	wide_run.time_reads = dc_native_hud_time_reads;
	wide_run.generation = hud.pool_generation;
	wide_run.words = words;
	wide_run.state_words = state_words;
	memcpy(wide_run.snap, snap, words * sizeof(uint32_t));
	/* (a region that cannot be kept, last time, is made of the elements' and panels' keeps as before) */
	hud.wide_inner_off = !w->rest;
	return FALSE;
}

void dc_native_hud_wide_draw(
	unsigned part)
{
	if (wide_run.hit)
		entry_draw(&wide_run.hit->run[part]);
}

/* TRUE: the kept capture has the sensor's contacts between its runs, at this corner */
boolean dc_native_hud_wide_sensor(
	short *x,
	short *y)
{
	if (!wide_run.hit || !wide_run.hit->sensor)
		return FALSE;
	*x = wide_run.hit->corner_x;
	*y = wide_run.hit->corner_y;
	return TRUE;
}

/* the game's code, before the sensor's contacts are drawn (live), at CORNER */
void dc_native_hud_wide_split(
	short x,
	short y)
{
	if (!wide_run.active)
		return;
	if (hud.flush_count != wide_run.flush_a)
		wide_run.broken = TRUE;
	wide_run.split_at = hud.quad_count;
	wide_run.contacts = TRUE;
	wide_run.corner_x = x;
	wide_run.corner_y = y;
}

void dc_native_hud_wide_resume(void)
{
	if (!wide_run.active)
		return;
	wide_run.contacts = FALSE;
	wide_run.resume_at = hud.quad_count;
	wide_run.flush_b = hud.flush_count;
}

/* a run of the capture, as it was made, against the kept one */
static boolean wide_same(
	struct entry const *kept,
	unsigned long first,
	unsigned long end)
{
	unsigned long count = end - first;

	return count == kept->count &&
		!memcmp(&hud.pool[kept->first * 4], &hud.quads[first * 4], count * 4 * sizeof(struct dc_pvr_vertex)) &&
		!memcmp(&hud.pool_bank[kept->first], &hud.quad_bank[first], count) &&
		!memcmp(&hud.pool_added[kept->first], &hud.quad_added[first], count);
}

void dc_native_hud_wide_end(
	uint32_t const *after)
{
	struct wide *w = wide_run.region;
	boolean sensor, state_same;
	unsigned long end_a, first_b, end_b;
	short corner_x, corner_y;

	if (!wide_run.active)
		return;
	wide_run.active = FALSE;
	hud.wide_inner_off = FALSE;
	sensor = wide_run.split_at != WIDE_NO_SPLIT;
	if (sensor)
	{
		if (wide_run.contacts || wide_run.resume_at == WIDE_RESUME_NONE || hud.flush_count != wide_run.flush_b)
			wide_run.broken = TRUE;
		end_a = wide_run.split_at;
		first_b = wide_run.resume_at;
	}
	else
	{
		if (hud.flush_count != wide_run.flush_a)
			wide_run.broken = TRUE;
		end_a = hud.quad_count;
		first_b = hud.quad_count;
	}
	end_b = hud.quad_count;
	corner_x = wide_run.corner_x;
	corner_y = wide_run.corner_y;
	state_same = !memcmp(wide_run.snap, after, wide_run.state_words * sizeof(uint32_t));
	if (wide_run.check_hit)
	{
		/* (check build: the kept capture's runs, the game's code's, and the state it left) */
		struct wide const *hit = wide_run.hit;

		if (!wide_run.broken && wide_run.time_reads == dc_native_hud_time_reads &&
			wide_run.generation == hud.pool_generation)
		{
			boolean same = wide_same(&hit->run[0], wide_run.first, end_a) && state_same &&
				hit->sensor == sensor && (!sensor || (hit->corner_x == corner_x && hit->corner_y == corner_y)) &&
				(!sensor || wide_same(&hit->run[1], first_b, end_b));

			halo_dc_hudw_checked++;
			if (!same)
			{
				if (halo_dc_hudw_different++ < 12)
					printf("halo: native HUD: retained wide check: region %ld view %d differs: runs %s %s, state %s, "
						"sensor %d/%d, quads %lu/%u + %lu/%u\n", (long)(w - wide[render.local_player_index]),
						render.local_player_index,
						wide_same(&hit->run[0], wide_run.first, end_a) ? "a same" : "a DIFFERENT",
						(!sensor || wide_same(&hit->run[1], first_b, end_b)) ? "b same" : "b DIFFERENT",
						state_same ? "same" : "DIFFERENT", hit->sensor, sensor, end_a - wide_run.first,
						hit->run[0].count, end_b - first_b, hit->run[1].count);
			}
			if (halo_dc_hudw_checked % 2000 == 0)
				printf("halo: native HUD: retained wide check: %lu hits checked, %lu different\n",
					halo_dc_hudw_checked, halo_dc_hudw_different);
			if (same)
				return;
		}
		else
		{
			/* (time was read, or a draw of the game's own: a kept capture the code does not repeat) */
			w->valid = FALSE;
			return;
		}
	}
	if (wide_run.broken)
	{
		halo_dc_hudw_broken++;
		w->valid = FALSE;
		w->rest = TRUE;
		return;
	}
	if (wide_run.time_reads != dc_native_hud_time_reads)
	{
		halo_dc_hudw_time++;
		halo_dc_hudw_time_by[w - wide[render.local_player_index]]++;
		w->valid = FALSE;
		w->rest = TRUE;
		return;
	}
	if (!state_same)
	{
		halo_dc_hudw_state++;
		halo_dc_hudw_state_by[w - wide[render.local_player_index]]++;
		w->valid = FALSE;
		return;
	}
	if (wide_run.generation != hud.pool_generation)
		return;
	if (!entry_keep_range(&w->run[0], wide_run.first, end_a) ||
		(sensor ? !entry_keep_range(&w->run[1], first_b, end_b) : !entry_keep_range(&w->run[1], 0, 0)) ||
		wide_run.generation != hud.pool_generation)
	{
		halo_dc_hudw_room++;
		return;
	}
	memcpy(w->snap, wide_run.snap, wide_run.words * sizeof(uint32_t));
	w->words = (uint16_t)wide_run.words;
	w->view = view_key();
	w->generation = hud.pool_generation;
	w->sensor = sensor;
	w->corner_x = corner_x;
	w->corner_y = corner_y;
	w->valid = TRUE;
	w->rest = FALSE;
	halo_dc_hudw_kept++;
}
#endif

/* where a quad of the element's texels lands: its corners (the game's, in
the order round it) and the texels they span */
struct placement
{
	float x[4], y[4];            /* on the screen */
	float s0, t0, ds, dt;        /* the texels at corner 0, and across (s) and down (t) to corners 1 and 3 */
	struct huda_record const *record;
	boolean added;               /* blended ONE, ONE (the sensor's) */
};

static void quad_add(
	struct placement const *place,
	float s0,
	float t0,
	float s1,
	float t1,
	uint32_t argb_left,
	uint32_t argb_right)
{
	struct huda_record const *record = place->record;
	struct dc_pvr_vertex *v;
	float a0, a1, b0, b1;
	int corner;

	/* (the texels' rectangle as fractions of the element's quad) */
	a0 = (s0 - place->s0) / place->ds;
	a1 = (s1 - place->s0) / place->ds;
	b0 = (t0 - place->t0) / place->dt;
	b1 = (t1 - place->t0) / place->dt;
	v = quad_new(record->bank, place->added);
	for (corner = 0; corner < 4; corner++)
	{
		float a = ((corner + 1) & 2) ? a1 : a0;
		float b = corner > 1 ? b1 : b0;
		float s = ((corner + 1) & 2) ? s1 : s0;
		float t = corner > 1 ? t1 : t0;

		/* (port: phase MF7: x times the PVR's x scale, 2 on the supersampled menu (D188), whose TA is 1280 wide; the game
		places the HUD in the 640-wide screen. The SELECT PROFILE panes' A glyphs were drawn at half x) */
		v[corner].x = ((1.0f - a) * (1.0f - b) * place->x[0] + a * (1.0f - b) * place->x[1] + a * b * place->x[2] +
			(1.0f - a) * b * place->x[3]) * (float)dc_pvr_x_scale;
		v[corner].y = (1.0f - a) * (1.0f - b) * place->y[0] + a * (1.0f - b) * place->y[1] + a * b * place->y[2] +
			(1.0f - a) * b * place->y[3];
		v[corner].z = 1.0f;
		v[corner].u = (record->atlas_x + s - record->x0) * hud.inverse_width;
		v[corner].v = (record->atlas_y + t - record->y0) * hud.inverse_height;
		v[corner].argb = ((corner + 1) & 2) ? argb_right : argb_left;
		v[corner].offset_argb = 0;
	}
}

/* the texels' rectangle [s0, s1) x [t0, t1) of the element's, cut to the
record's crop: FALSE when nothing of it is left */
static boolean crop(
	struct huda_record const *record,
	float *s0,
	float *t0,
	float *s1,
	float *t1)
{
	float x0 = record->x0, y0 = record->y0, x1 = x0 + record->width, y1 = y0 + record->height;

	*s0 = *s0 > x0 ? *s0 : x0;
	*t0 = *t0 > y0 ? *t0 : y0;
	*s1 = *s1 < x1 ? *s1 : x1;
	*t1 = *t1 < y1 ? *t1 : y1;
	return *s1 > *s0 && *t1 > *t0;
}

/* ---------- meters

The game's meter pixel shader by the texel's sweep y, as dc_xbox_native.c's
meter_texel: lit below the top (the flash colour's alpha), the gradient
from the minimum colour to the maximum by y, plus the flash colour within
an eighth below the fill (the gradient colour's alpha) rising to all of it
at the fill, dimmed by the tint's grey; the background at and over the
top. Its alpha is the blend's destination factor; here the vertex's alpha
is one less it, the meters' palette bank whole wherever a texel has any
coverage (the Xbox kills only a texel of none), its colour scaled by it. */

struct meter_colours
{
	float minimum[3], maximum[3], flash[3], background[3];
	float gray, lit_alpha, background_alpha;
	boolean flash_negative;
	int fill, top;                 /* 0-255 */
};

static float channel(
	uint32_t pixel,
	int shift)
{
	return (float)((pixel >> shift) & 0xff) * (1.0f / 255.0f);
}

static uint32_t argb_of(
	float const rgb[3],
	float alpha)
{
	uint32_t result = (uint32_t)(PIN(alpha, 0.0f, 1.0f) * 255.0f + 0.5f) << 24;
	int k;

	for (k = 0; k < 3; k++)
		result |= (uint32_t)(PIN(rgb[k], 0.0f, 1.0f) * 255.0f + 0.5f) << (16 - 8 * k);
	return result;
}

/* the colour at sweep (0-255), within the lit run */
static uint32_t meter_lit(
	struct meter_colours const *m,
	int sweep)
{
	float y = sweep * (1.0f / 255.0f), fill = m->fill * (1.0f / 255.0f);
	float s0 = PIN(4.0f * (fill - y), -1.0f, 1.0f);
	float edge = PIN(1.0f - 2.0f * PIN(s0, 0.0f, 1.0f), 0.0f, 1.0f);
	float rgb[3];
	int k;

	for (k = 0; k < 3; k++)
	{
		float colour = (1.0f - y) * m->minimum[k] + y * m->maximum[k] +
			edge * (m->flash_negative ? -m->flash[k] : m->flash[k]);

		rgb[k] = PIN(colour, 0.0f, 1.0f) * m->gray;
	}
	return argb_of(rgb, 1.0f - m->lit_alpha);
}

/* the first of the band's columns, in its order, whose sweep is at or over
value (count: none) */
static int band_cut(
	unsigned char const *sweeps,
	int count,
	int decreasing,
	int value)
{
	int low = 0, high = count;

	while (low < high)
	{
		int middle = (low + high) / 2;
		int sweep = sweeps[decreasing ? count - 1 - middle : middle];

		if (sweep < value)
			low = middle + 1;
		else
			high = middle;
	}
	return low;
}

static void meter_draw(
	struct placement const *place,
	struct huda_meter const *meter,
	struct meter_colours const *m)
{
	unsigned char const *at = hud.tables + meter->bands_offset;
	int band_index;

	for (band_index = 0; band_index < meter->band_count; band_index++)
	{
		struct huda_band const *band = (struct huda_band const *)at;
		unsigned char const *sweeps = at + sizeof(*band);
		int count = band->count, decreasing = band->decreasing;
		/* the runs, in the band's order: [0, edge) the gradient, [edge,
		fill) the flash's edge, [fill, top) the flash, [top, count) empty */
		int cuts[5];
		int run;

		at += (sizeof(*band) + count + 3) & ~3UL;
		cuts[0] = 0;
		cuts[1] = band_cut(sweeps, count, decreasing, m->fill - 31);
		cuts[2] = band_cut(sweeps, count, decreasing, m->fill);
		cuts[3] = band_cut(sweeps, count, decreasing, m->top);
		cuts[4] = count;
		if (cuts[2] > cuts[3])
			cuts[2] = cuts[3];
		if (cuts[1] > cuts[2])
			cuts[1] = cuts[2];
		for (run = 0; run < 4; run++)
		{
			int first = cuts[run], last = cuts[run + 1];
			float s0, s1, t0 = band->y0, t1 = band->y1;
			uint32_t argb_first, argb_last;

			if (first >= last)
				continue;
			if (run == 3)
				argb_first = argb_last = argb_of(m->background, 1.0f - m->background_alpha);
			else
			{
				argb_first = meter_lit(m, sweeps[decreasing ? count - 1 - first : first]);
				argb_last = meter_lit(m, sweeps[decreasing ? count - last : last - 1]);
			}
			if (decreasing)
			{
				s0 = (float)(band->x0 + count - last);
				s1 = (float)(band->x0 + count - first);
				quad_add(place, s0, t0, s1, t1, argb_last, argb_first);
			}
			else
			{
				s0 = (float)(band->x0 + first);
				s1 = (float)(band->x0 + last);
				quad_add(place, s0, t0, s1, t1, argb_first, argb_last);
			}
		}
	}
}

/* (rasterizer_xbox_dynavobgeom.c's, as dc_xbox_native.c has it) */
struct meter_parameters_native
{
	uint32_t gradient_min_color;
	uint32_t gradient_max_color;
	uint32_t background_color;
	uint32_t flash_color;
	boolean flash_color_is_negative;
	boolean tint_mode_2;
	byte pad12[2];
	uint32_t tint_color;
	real gradient;
};

static struct huda_meter const *meter_find(
	struct huda_record const *record,
	float s0,
	float t0,
	float s1,
	float t1)
{
	long index = record - hud.records;
	unsigned long k;

	for (k = 0; k < hud.meter_count; k++)
	{
		struct huda_meter const *meter = &hud.meters[k];

		if (meter->record == index && fabsf(meter->x0 - s0) < 1.0f && fabsf(meter->y0 - t0) < 1.0f &&
			fabsf(meter->x1 - s1) < 1.0f && fabsf(meter->y1 - t1) < 1.0f)
		{
			return meter;
		}
	}
	return NULL;
}

/* ---------- the elements: hud_draw.c's hud_draw_bitmap_internal

TRUE: drawn here (or nothing of it is to be drawn); FALSE: the game draws
it, the bitmap not being the atlas's */
static void not_drawn(
	unsigned reason,
	char const *why)
{
	if (!(hud.not_drawn_told & reason))
	{
		printf("halo: native HUD: %s: the game draws it\n", why);
		hud.not_drawn_told |= reason;
	}
}

boolean dc_native_hud_draw(
	void const *meter_parameters,
	struct bitmap_data const *bitmap,
	point2d const *point,
	real_rectangle2d const *clip,
	real_rectangle2d const *bounds,
	real_vector2d const *xy_scale,
	real theta,
	pixel32 color,
	real reticle_scale)
{
	struct huda_record const *record = record_of(bitmap);
	struct placement place;
	float sx0, sy0, sx1, sy1, s0, t0, s1, t1;
	float sin_theta, cos_theta, origin_x, origin_y;
	boolean is_interface_bitmap;
	int corner;

	if (!record)
	{
		if (hud.open)
		{
			not_drawn(1, "a HUD bitmap not in the atlas");
			/* (the game draws it now, in its turn: what came before first) */
			quads_flush();
			recordings_break();
		}
		return FALSE;
	}
	/* the texels the element spans (clip is in texels for an interface
	bitmap, else in fractions of the bitmap) */
	is_interface_bitmap = (record->flags & HUDA_FLAG_INTERFACE) != 0;
	sx0 = is_interface_bitmap ? clip->x0 : clip->x0 * bitmap->width;
	sx1 = is_interface_bitmap ? clip->x1 : clip->x1 * bitmap->width;
	sy0 = is_interface_bitmap ? clip->y0 : clip->y0 * bitmap->height;
	sy1 = is_interface_bitmap ? clip->y1 : clip->y1 * bitmap->height;
	if (sx1 == sx0 || sy1 == sy0)
		return TRUE;
	/* its corners, as the game places them (hud_draw_bitmap_internal) */
	if (theta != 0.0f)
	{
		sin_theta = (real)sin(theta);
		cos_theta = (real)cos(theta);
	}
	else
	{
		sin_theta = 0.0f;
		cos_theta = 1.0f;
	}
	origin_x = (float)render.camera.viewport_bounds.x0;
	origin_y = (float)render.camera.viewport_bounds.y0;
	for (corner = 0; corner < 4; corner++)
	{
		real bound_x = ((corner + 1) & 2) ? bounds->x1 : bounds->x0;
		real bound_y = corner > 1 ? bounds->y1 : bounds->y0;
		float x = (float)(point->x + fast_ftol((bound_x * cos_theta - bound_y * sin_theta) * xy_scale->i));
		float y = (float)(point->y + fast_ftol((bound_y * cos_theta + bound_x * sin_theta) * xy_scale->j));

		if (reticle_scale != 1.0f)
		{
			real center_x = (render.camera.window_bounds.x1 + render.camera.window_bounds.x0) / 2 -
				render.camera.viewport_bounds.x0;
			real center_y = (render.camera.window_bounds.y1 + render.camera.window_bounds.y0) / 2 -
				render.camera.viewport_bounds.y0;

			x = center_x + (x - center_x) * reticle_scale;
			y = center_y + (y - center_y) * reticle_scale;
		}
		place.x[corner] = origin_x + x;
		place.y[corner] = origin_y + y;
	}
	place.s0 = sx0;
	place.t0 = sy0;
	place.ds = sx1 - sx0;
	place.dt = sy1 - sy0;
	place.record = record;
	place.added = FALSE;
	s0 = sx0 < sx1 ? sx0 : sx1;
	s1 = sx0 < sx1 ? sx1 : sx0;
	t0 = sy0 < sy1 ? sy0 : sy1;
	t1 = sy0 < sy1 ? sy1 : sy0;
	if (meter_parameters)
	{
		struct meter_parameters_native const *p = (struct meter_parameters_native const *)meter_parameters;
		struct huda_meter const *meter = meter_find(record, s0, t0, s1, t1);
		struct meter_colours m;
		int k;

		if (!meter)
		{
			not_drawn(2, "a meter's sprite with no cut positions");
			quads_flush();
			recordings_break();
			return FALSE;
		}
		for (k = 0; k < 3; k++)
		{
			int shift = 16 - 8 * k;

			m.minimum[k] = channel(p->gradient_min_color, shift);
			m.maximum[k] = channel(p->gradient_max_color, shift);
			m.flash[k] = channel(p->flash_color, shift);
			m.background[k] = channel(p->background_color, shift) * channel(p->tint_color, 16);
		}
		m.gray = channel(p->tint_color, 16);
		m.lit_alpha = channel(p->tint_color, 24);
		m.background_alpha = channel(p->background_color, 24);
		m.flash_negative = p->flash_color_is_negative;
		m.fill = (int)(p->gradient_min_color >> 24);
		m.top = (int)(p->flash_color >> 24);
		meter_draw(&place, meter, &m);
		return TRUE;
	}
	if (!crop(record, &s0, &t0, &s1, &t1))
		return TRUE;
	quad_add(&place, s0, t0, s1, t1, (uint32_t)color, (uint32_t)color);
	return TRUE;
}

/* ---------- the motion sensor's contacts (motion_sensor.c)

Each contact is its newest sample's blip and one trail quad: the streak,
from its oldest sample kept to its newest, as wide as the blip, faded from
the head to the tail by its vertices, where the game drew ten samples
fading and growing. Added (ONE, ONE) as the Xbox adds them into its target,
within the sensor's circle. */

boolean dc_native_hud_ready(void)
{
	return hud.open;
}

void dc_native_hud_blip(
	struct bitmap_data const *bitmap,
	float x,
	float y,
	float radius,
	unsigned long argb,
	float tail_x,
	float tail_y,
	unsigned long tail_argb)
{
	struct huda_record const *record = record_of(bitmap);
	struct placement place;
	float dx = x - tail_x, dy = y - tail_y, length;

	if (!record)
		return;
	place.added = TRUE;
	/* the trail */
	length = sqrtf(dx * dx + dy * dy);
	if (hud.streak >= 0 && length > 0.5f)
	{
		float nx = -dy / length * radius, ny = dx / length * radius;
		struct huda_record const *streak = &hud.records[hud.streak];

		place.x[0] = tail_x + nx;
		place.y[0] = tail_y + ny;
		place.x[1] = x + nx;
		place.y[1] = y + ny;
		place.x[2] = x - nx;
		place.y[2] = y - ny;
		place.x[3] = tail_x - nx;
		place.y[3] = tail_y - ny;
		place.s0 = streak->x0;
		place.t0 = streak->y0;
		place.ds = streak->width;
		place.dt = streak->height;
		place.record = streak;
		quad_add(&place, streak->x0, streak->y0, streak->x0 + streak->width, streak->y0 + streak->height,
			tail_argb, argb);
	}
	/* the blip */
	place.x[0] = place.x[3] = x - radius;
	place.x[1] = place.x[2] = x + radius;
	place.y[0] = place.y[1] = y - radius;
	place.y[2] = place.y[3] = y + radius;
	place.s0 = 0.0f;
	place.t0 = 0.0f;
	place.ds = bitmap->width;
	place.dt = bitmap->height;
	place.record = record;
	{
		float s0 = 0.0f, t0 = 0.0f, s1 = bitmap->width, t1 = bitmap->height;

		if (crop(record, &s0, &t0, &s1, &t1))
			quad_add(&place, s0, t0, s1, t1, argb, argb);
	}
}

/* the sweep: its bitmap mirrored on both axes (the Xbox's coordinates run
high to low), half wide about the sensor's centre, added; where it is wider
than the sensor's circle, the circle of it (a polygon of CIRCLE_SIDES, in
fans of quads), as the Xbox's mask keeps it */
enum
{
	CIRCLE_SIDES = 16,
};

static boolean sweep_table_on(void)
{
#if defined(HALO_DC_SMALL_KERNELS_AB)
	return DC_AB2(DC_AB2_HUD_SWEEP_TABLE) != 0;
#elif defined(HALO_DC_HUD_SWEEP_TABLE)
	return TRUE;
#else
	return FALSE;
#endif
}

void dc_native_hud_sweep(
	struct bitmap_data const *bitmap,
	float x,
	float y,
	float half,
	float circle,
	unsigned long argb)
{
	struct huda_record const *record = record_of(bitmap);
	struct placement place;
	float s0, t0, s1, t1;

	if (!record || !(half > 0.0f))
		return;
	place.record = record;
	place.added = TRUE;
	/* (corner 0 is the bitmap's far corner: mirrored) */
	place.x[0] = place.x[3] = x + half;
	place.x[1] = place.x[2] = x - half;
	place.y[0] = place.y[1] = y + half;
	place.y[2] = place.y[3] = y - half;
	place.s0 = 0.0f;
	place.t0 = 0.0f;
	place.ds = bitmap->width;
	place.dt = bitmap->height;
	if (half <= circle)
	{
		s0 = 0.0f;
		t0 = 0.0f;
		s1 = bitmap->width;
		t1 = bitmap->height;
		if (crop(record, &s0, &t0, &s1, &t1))
			quad_add(&place, s0, t0, s1, t1, (uint32_t)argb, (uint32_t)argb);
	}
	else
	{
		float px[CIRCLE_SIDES], py[CIRCLE_SIDES];
		int side;

		/* (the circle's corners are the same angles every call: their sines
		and cosines made once, by the same calls, so the same floats; 60 sinf
		and 60 cosf a 4-view frame were 0.2 ms: --hud-sweep-table) */
		if (sweep_table_on())
		{
			static float circle_cos[CIRCLE_SIDES], circle_sin[CIRCLE_SIDES];
			static boolean circle_made;

			if (!circle_made)
			{
				for (side = 0; side < CIRCLE_SIDES; side++)
				{
					float angle = side * (6.2831853f / CIRCLE_SIDES);

					circle_cos[side] = cosf(angle);
					circle_sin[side] = sinf(angle);
				}
				circle_made = TRUE;
			}
			for (side = 0; side < CIRCLE_SIDES; side++)
			{
				px[side] = x + circle * circle_cos[side];
				py[side] = y + circle * circle_sin[side];
			}
		}
		else
		for (side = 0; side < CIRCLE_SIDES; side++)
		{
			float angle = side * (6.2831853f / CIRCLE_SIDES);

			px[side] = x + circle * cosf(angle);
			py[side] = y + circle * sinf(angle);
		}
		for (side = 1; side + 1 < CIRCLE_SIDES; side += 2)
		{
			int corner[4] = { 0, side, side + 1, side + 2 < CIRCLE_SIDES ? side + 2 : side + 1 };
			struct dc_pvr_vertex *v;
			int k;

			v = quad_new(record->bank, TRUE);
			for (k = 0; k < 4; k++)
			{
				float vx = px[corner[k]], vy = py[corner[k]];
				/* (the bitmap's texel there, mirrored) */
				float s = (0.5f - (vx - x) / (2.0f * half)) * bitmap->width;
				float t = (0.5f - (vy - y) / (2.0f * half)) * bitmap->height;

				v[k].x = vx * (float)dc_pvr_x_scale; /* (port: phase MF7, as quad_add) */
				v[k].y = vy;
				v[k].z = 1.0f;
				v[k].u = (record->atlas_x + s - record->x0) * hud.inverse_width;
				v[k].v = (record->atlas_y + t - record->y0) * hud.inverse_height;
				v[k].argb = (uint32_t)argb;
				v[k].offset_argb = 0;
			}
		}
	}
}

#ifdef HALO_DC_HUD_HALF_RATE_ANY
/* ---------- the HUD at half rate at 4 views (phase HA, build.py --hud-half-rate; dc_hud_half.h)

A view runs the HUD's code on alternate frames (the views staggered: 2 of 4 a frame) and keeps every 2D draw its code
made (dc_pvr.c's taps: dc_pvr_quads, dc_pvr_quad_runs, dc_pvr_triangles); on the other frames those draws are made
again, in order, with the same states and vertices, and the code whose writes outlive the frame runs with its draws
dropped (interface.c, hud.c). A view's draws are kept only when nothing else was drawn (strips, passes), the store had
room, and sent again only the next frame, with the character cache unchanged (its writes' serial) and no texture the
draws use freed or reloaded.

The kept form, a stream of words for each view: a call's word, [op 4 | state 8 | count 20], the state an index into the
view's table of the states its calls used. A quad (of dc_pvr_quads, a run of dc_pvr_quad_runs, or two triangles of
dc_pvr_triangles that are a quad's fan 0 1 2, 0 2 3, as the text's are) whose corners are a rectangle on the screen and
in the texture (the 2D path's and the text's are, but the sensor's sweep) is kept as a tag, its two x, two y, two u and
two v, one colour (four when its corners differ), its z when not the last quad's and its offset colour when not 0: 10
words for most, 40 bytes against the 112 of its four vertices. Any other quad is kept as its vertices (29 words), a
lone triangle as its three (22). */

#include "dc_tag_tail.h"

extern unsigned long halo_dc_text_cache_serial; /* (rasterizer_text.c: the character cache's writes) */

enum
{
	HHA_VIEWS = 4,
	HHA_STATES = 32,
	/* a view's stream, in words (sized by the 4-view fights and CTF, build.py --highwater: hud_half_words) */
	HHA_WORDS = 3072,
	HHA_OP_QUADS = 1,
	HHA_OP_RUNS = 2,
	HHA_OP_TRIANGLES = 3,
	/* a quad's tag */
	HHA_RECT = 1u << 0,
	HHA_ONE_COLOUR = 1u << 1,
	HHA_Z = 1u << 2,
	HHA_OFFSET = 1u << 3,
	HHA_RAW_TRIANGLE = 1u << 4,
	HHA_VERTEX_WORDS = 7,
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	HHA_RAW_WORDS = 12288,
#endif
};

typedef char hha_vertex_size[sizeof(struct dc_pvr_vertex) == HHA_VERTEX_WORDS * 4 ? 1 : -1];

struct hha_view
{
	struct dc_pvr_state states[HHA_STATES];
	uint32_t keys[HHA_STATES];          /* (a state's quick key: its texture, palette and blends) */
	unsigned long frame, text_serial, used;
	unsigned char state_count;
	boolean valid, sensor;
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	unsigned long raw_used;
#endif
};

int dc_hud_half_replaying, dc_hud_half_muted, dc_hud_half_sensor_drawn, dc_hud_half_tapping;
/* (counts: runs, replays, records not kept by why, replays refused by why, draws dropped) */
unsigned long halo_dc_hha_runs, halo_dc_hha_replays, halo_dc_hha_full, halo_dc_hha_states_full, halo_dc_hha_other,
	halo_dc_hha_texture, halo_dc_hha_serial, halo_dc_hha_dropped, halo_dc_hha_words_most;

static struct
{
	uint32_t *words;              /* HHA_VIEWS streams of HHA_WORDS (the map's arena) */
	struct hha_view views[HHA_VIEWS];
	struct hha_view *view;        /* the one recording or replaying */
	uint32_t *at, *end;
	uint32_t *allocated;          /* the stream's lines allocated so far (movca.l: not read from memory) */
	uint32_t last_z;
	unsigned long frame;
	int mode;
	boolean broken, refused;
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	uint32_t *raw;                /* each call as made: its op, state, counts and vertices */
	uint32_t *raw_at, *raw_end;
	unsigned long compared, differ, calls;
#endif
} hha;

/* port: (phase HA2V, build.py --hud-half-rate-2v; an internal note) the half rate at 2 views too,
the two views staggered as at 4 (view 0 runs on even frames, view 1 on odd); --ha2v-start N makes it the one binary's
start-up variable (0 off, 1 on) for the console A/B. 1 and 3 views: off. */
#if defined(HALO_DC_HA2V_START)
volatile int halo_dc_ha2v_mode = HALO_DC_HA2V_START; /* (volatile: a constant would fold one side's code away) */
#define HHA_2V_ON (halo_dc_ha2v_mode != 0)
#elif defined(HALO_DC_HUD_HALF_RATE_2V)
#define HHA_2V_ON 1
#else
#define HHA_2V_ON 0
#endif

static boolean hha_enabled(void)
{
#if defined(HALO_DC_HUD_HALF_RATE_AB)
	return (dc_hha_flags & DC_HHA_ON) != 0;
#else
	return TRUE;
#endif
}

static void hha_forget(void)
{
	if (hha.words)
		dc_map_free(hha.words);
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	if (hha.raw)
		dc_map_free(hha.raw);
#endif
	memset(&hha, 0, sizeof(hha));
	dc_hud_half_replaying = dc_hud_half_muted = dc_hud_half_tapping = 0;
}

static int hha_state_index(
	const struct dc_pvr_state *state)
{
	struct hha_view *view = hha.view;
	uint32_t key = (uint32_t)(uintptr_t)state->texture.texels ^ ((uint32_t)state->texture.palette << 24) ^
		((uint32_t)state->source_blend << 16) ^ ((uint32_t)state->destination_blend << 20);
	unsigned k;

	/* (the whole state compared only where the quick key matches: a flush's runs are up to 48 states) */
	for (k = 0; k < view->state_count; k++)
		if (view->keys[k] == key && !memcmp(&view->states[k], state, sizeof(*state)))
			return (int)k;
	if (view->state_count == HHA_STATES)
	{
		halo_dc_hha_states_full++;
		return -1;
	}
	view->states[view->state_count] = *state;
	view->keys[view->state_count] = key;
	return view->state_count++;
}

/* room for words more, or the record is not kept. The stream's lines are allocated in the operand cache as the
writes reach them (movca.l, as run_copy's: a line written whole is not read from memory first; the last line's words
past the stream's end are never read) */
static boolean hha_room(
	unsigned long words)
{
	uint32_t *upto = hha.at + words;

	if (hha.broken)
		return FALSE;
	if (upto > hha.end)
	{
		halo_dc_hha_full++;
		hha.broken = TRUE;
		return FALSE;
	}
	while (hha.allocated < upto)
	{
		register uint32_t zero __asm__("r0") = 0;

		__asm__ volatile("movca.l r0,@%0" : : "r"(hha.allocated), "r"(zero) : "memory");
		hha.allocated += 8;
	}
	return TRUE;
}

/* a quad's corners, in their order round it (x0 y0, x1 y0, x1 y1, x0 y1), kept */
static void hha_quad_put(
	const uint32_t *c0,
	const uint32_t *c1,
	const uint32_t *c2,
	const uint32_t *c3)
{
	uint32_t *w = hha.at, *tag = w++;
	uint32_t flags = 0;

	if (c0[1] == c1[1] && c2[1] == c3[1] && c1[0] == c2[0] && c0[0] == c3[0] && c0[4] == c1[4] && c2[4] == c3[4] &&
		c1[3] == c2[3] && c0[3] == c3[3] && c0[2] == c1[2] && c0[2] == c2[2] && c0[2] == c3[2] && c0[6] == c1[6] &&
		c0[6] == c2[6] && c0[6] == c3[6])
	{
		flags |= HHA_RECT;
		*w++ = c0[0];
		*w++ = c1[0];
		*w++ = c0[1];
		*w++ = c2[1];
		*w++ = c0[3];
		*w++ = c1[3];
		*w++ = c0[4];
		*w++ = c2[4];
		if (c0[2] != hha.last_z)
		{
			flags |= HHA_Z;
			*w++ = hha.last_z = c0[2];
		}
		if (c0[6])
		{
			flags |= HHA_OFFSET;
			*w++ = c0[6];
		}
		if (c0[5] == c1[5] && c0[5] == c2[5] && c0[5] == c3[5])
		{
			flags |= HHA_ONE_COLOUR;
			*w++ = c0[5];
		}
		else
		{
			*w++ = c0[5];
			*w++ = c1[5];
			*w++ = c2[5];
			*w++ = c3[5];
		}
	}
	else
	{
		memcpy(w, c0, HHA_VERTEX_WORDS * 4);
		memcpy(w + HHA_VERTEX_WORDS, c1, HHA_VERTEX_WORDS * 4);
		memcpy(w + HHA_VERTEX_WORDS * 2, c2, HHA_VERTEX_WORDS * 4);
		memcpy(w + HHA_VERTEX_WORDS * 3, c3, HHA_VERTEX_WORDS * 4);
		w += HHA_VERTEX_WORDS * 4;
	}
	*tag = flags;
	hha.at = w;
}

/* a kept quad's four corners into out; the stream after it */
static const uint32_t *hha_quad_get(
	const uint32_t *w,
	uint32_t *out)
{
	uint32_t flags;

	__builtin_prefetch(w + 16);
	flags = *w++;
	if (flags & HHA_RECT)
	{
		uint32_t x0 = w[0], x1 = w[1], y0 = w[2], y1 = w[3], u0 = w[4], u1 = w[5], v0 = w[6], v1 = w[7], offset = 0;
		uint32_t *c = out;

		w += 8;
		if (flags & HHA_Z)
			hha.last_z = *w++;
		if (flags & HHA_OFFSET)
			offset = *w++;
		c[0] = x0; c[1] = y0; c[3] = u0; c[4] = v0;
		c += HHA_VERTEX_WORDS;
		c[0] = x1; c[1] = y0; c[3] = u1; c[4] = v0;
		c += HHA_VERTEX_WORDS;
		c[0] = x1; c[1] = y1; c[3] = u1; c[4] = v1;
		c += HHA_VERTEX_WORDS;
		c[0] = x0; c[1] = y1; c[3] = u0; c[4] = v1;
		for (c = out; c < out + HHA_VERTEX_WORDS * 4; c += HHA_VERTEX_WORDS)
		{
			c[2] = hha.last_z;
			c[6] = offset;
		}
		if (flags & HHA_ONE_COLOUR)
		{
			out[5] = out[5 + HHA_VERTEX_WORDS] = out[5 + HHA_VERTEX_WORDS * 2] = out[5 + HHA_VERTEX_WORDS * 3] = *w++;
		}
		else
		{
			out[5] = *w++;
			out[5 + HHA_VERTEX_WORDS] = *w++;
			out[5 + HHA_VERTEX_WORDS * 2] = *w++;
			out[5 + HHA_VERTEX_WORDS * 3] = *w++;
		}
	}
	else
	{
		memcpy(out, w, HHA_VERTEX_WORDS * 4 * 4);
		w += HHA_VERTEX_WORDS * 4;
	}
	return w;
}

#ifdef HALO_DC_HUD_HALF_RATE_CHECK
/* (the check) a call as made, kept beside the stream */
static void hha_raw_put(
	uint32_t op,
	const void *data,
	unsigned long words)
{
	if (hha.raw_at + 1 + words > hha.raw_end)
	{
		hha.broken = TRUE;
		halo_dc_hha_full++;
		return;
	}
	*hha.raw_at++ = op;
	memcpy(hha.raw_at, data, words * 4);
	hha.raw_at += words;
}

/* (the check) what is sent again against what was made: the call's op, then its data */
static void hha_raw_compare(
	const uint32_t **raw,
	uint32_t op,
	const void *data,
	unsigned long words)
{
	const uint32_t *r = *raw;

	hha.compared++;
	if (*r != op || memcmp(r + 1, data, words * 4))
	{
		if (hha.differ++ < 8)
			printf("halo: hud half rate check: call %lu differs (op %08lx, kept %08lx)\n", hha.calls,
				(unsigned long)op, (unsigned long)*r);
	}
	*raw = r + 1 + words;
}
#endif

int dc_hud_half_tap_quads(
	const struct dc_pvr_state *state,
	const struct dc_pvr_vertex *vertices,
	unsigned long quad_count)
{
	const uint32_t *v = (const uint32_t *)vertices;
	unsigned long quad;
	int index;

	if (dc_hud_half_muted)
	{
		halo_dc_hha_dropped += quad_count;
		return 1;
	}
	if (hha.broken || !quad_count)
		return 0;
	index = hha_state_index(state);
	if (index < 0 || quad_count >= (1u << 20))
	{
		hha.broken = TRUE;
		return 0;
	}
	if (!hha_room(1))
		return 0;
	*hha.at++ = ((uint32_t)HHA_OP_QUADS << 28) | ((uint32_t)index << 20) | (uint32_t)quad_count;
	for (quad = 0; quad < quad_count; quad++, v += HHA_VERTEX_WORDS * 4)
	{
		if (!hha_room(HHA_VERTEX_WORDS * 4 + 1))
			return 0;
		hha_quad_put(v, v + HHA_VERTEX_WORDS, v + HHA_VERTEX_WORDS * 2, v + HHA_VERTEX_WORDS * 3);
	}
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	hha_raw_put(HHA_OP_QUADS, state, sizeof(*state) / 4);
	hha_raw_put((uint32_t)quad_count, vertices, quad_count * 4 * HHA_VERTEX_WORDS);
#endif
	return 0;
}

int dc_hud_half_tap_quad_runs(
	const struct dc_pvr_state *states,
	const unsigned short *quad_counts,
	unsigned long run_count,
	const struct dc_pvr_vertex *vertices)
{
	const uint32_t *v = (const uint32_t *)vertices;
	unsigned long run, quad, quads = 0;

	if (dc_hud_half_muted)
	{
		for (run = 0; run < run_count; run++)
			halo_dc_hha_dropped += quad_counts[run];
		return 1;
	}
	if (hha.broken || !run_count)
		return 0;
	for (run = 0; run < run_count; run++)
		quads += quad_counts[run];
	/* (sent again from the batch's own arrays: what fits them) */
	if (run_count > RUNS || quads > BATCH)
	{
		halo_dc_hha_other++;
		hha.broken = TRUE;
		return 0;
	}
	if (!hha_room(1 + run_count))
		return 0;
	*hha.at++ = ((uint32_t)HHA_OP_RUNS << 28) | (uint32_t)run_count;
	for (run = 0; run < run_count; run++)
	{
		int index = hha_state_index(&states[run]);

		if (index < 0)
		{
			hha.broken = TRUE;
			return 0;
		}
		*hha.at++ = ((uint32_t)index << 20) | quad_counts[run];
	}
	for (quad = 0; quad < quads; quad++, v += HHA_VERTEX_WORDS * 4)
	{
		if (!hha_room(HHA_VERTEX_WORDS * 4 + 1))
			return 0;
		hha_quad_put(v, v + HHA_VERTEX_WORDS, v + HHA_VERTEX_WORDS * 2, v + HHA_VERTEX_WORDS * 3);
	}
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	for (run = 0; run < run_count; run++)
		hha_raw_put(((uint32_t)HHA_OP_RUNS << 28) | quad_counts[run], &states[run], sizeof(*states) / 4);
	hha_raw_put((uint32_t)quads, vertices, quads * 4 * HHA_VERTEX_WORDS);
#endif
	return 0;
}

int dc_hud_half_tap_triangles(
	const struct dc_pvr_state *state,
	const struct dc_pvr_vertex *vertices,
	unsigned long count)
{
	const uint32_t *v = (const uint32_t *)vertices;
	unsigned long done = 0;
	int index;

	if (dc_hud_half_muted)
	{
		halo_dc_hha_dropped += count / 3;
		return 1;
	}
	if (hha.broken || !count)
		return 0;
	index = hha_state_index(state);
	if (index < 0 || count >= (1u << 20))
	{
		hha.broken = TRUE;
		return 0;
	}
	if (!hha_room(1))
		return 0;
	*hha.at++ = ((uint32_t)HHA_OP_TRIANGLES << 28) | ((uint32_t)index << 20) | (uint32_t)count;
	while (done + 3 <= count)
	{
		const uint32_t *t = v + done * HHA_VERTEX_WORDS;

		if (!hha_room(HHA_VERTEX_WORDS * 4 + 1))
			return 0;
		/* (two triangles that are a quad's fan, 0 1 2 and 0 2 3: the quad) */
		if (done + 6 <= count && !memcmp(t + HHA_VERTEX_WORDS * 3, t, HHA_VERTEX_WORDS * 4) &&
			!memcmp(t + HHA_VERTEX_WORDS * 4, t + HHA_VERTEX_WORDS * 2, HHA_VERTEX_WORDS * 4))
		{
			hha_quad_put(t, t + HHA_VERTEX_WORDS, t + HHA_VERTEX_WORDS * 2, t + HHA_VERTEX_WORDS * 5);
			done += 6;
		}
		else
		{
			*hha.at++ = HHA_RAW_TRIANGLE;
			memcpy(hha.at, t, HHA_VERTEX_WORDS * 3 * 4);
			hha.at += HHA_VERTEX_WORDS * 3;
			done += 3;
		}
	}
	/* (a call's vertices are whole triangles) */
	if (done != count)
	{
		halo_dc_hha_other++;
		hha.broken = TRUE;
	}
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	hha_raw_put(HHA_OP_TRIANGLES, state, sizeof(*state) / 4);
	hha_raw_put((uint32_t)count, vertices, count * HHA_VERTEX_WORDS);
#endif
	return 0;
}

int dc_hud_half_tap_other(void)
{
	if (dc_hud_half_muted)
	{
		halo_dc_hha_dropped++;
		return 1;
	}
	if (!hha.broken)
	{
		halo_dc_hha_other++;
		hha.broken = TRUE;
	}
	return 0;
}

void dc_hud_half_texture_changed(
	const void *texels)
{
	unsigned view, k;

	if (!texels || !hha.words)
		return;
	for (view = 0; view < HHA_VIEWS; view++)
	{
		struct hha_view *kept = &hha.views[view];

		for (k = 0; k < kept->state_count; k++)
		{
			if (kept->states[k].texture.texels == texels)
			{
				if (kept->valid)
					halo_dc_hha_texture++;
				kept->valid = FALSE;
				if (kept == hha.view && hha.mode == DC_HHA_RUN)
					hha.broken = TRUE;
				break;
			}
		}
	}
}

int dc_hud_half_sensor_wanted(
	short view)
{
	return view >= 0 && view < HHA_VIEWS && hha.views[view].sensor;
}

/* the whole cache lines in [start, start + bytes) allocated by movca.l, not read: every byte of them is written next */
static void hha_lines(
	void *start,
	unsigned long bytes)
{
	uint32_t *line = (uint32_t *)(((uintptr_t)start + 31) & ~(uintptr_t)31);
	uint32_t *end = (uint32_t *)(((uintptr_t)start + bytes) & ~(uintptr_t)31);

	for (; line < end; line += 8)
	{
		register uint32_t zero __asm__("r0") = 0;

		__asm__ volatile("movca.l r0,@%0" : : "r"(line), "r"(zero) : "memory");
	}
}

/* the view's kept draws made again: each call with its state, its vertices from the stream, in the batch's arrays
(empty: flushed before) */
static void hha_replay(
	struct hha_view *view,
	const uint32_t *w,
	const uint32_t *end)
{
	uint32_t *out = (uint32_t *)hud.quads;
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	const uint32_t *raw = hha.raw + (view - hha.views) * HHA_RAW_WORDS;
#endif

	hha.last_z = 0;
	dc_pvr_kind = DC_PVR_KIND_OTHER;
	dc_pvr_owner = NULL;
	while (w < end)
	{
		uint32_t call = *w++;
		unsigned op = call >> 28, index = (call >> 20) & 0xff;
		unsigned long count = call & 0xfffff, done, quad;

#ifdef HALO_DC_HUD_HALF_RATE_CHECK
		hha.calls++;
#endif
		switch (op)
		{
		case HHA_OP_QUADS:
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
			hha_raw_compare(&raw, HHA_OP_QUADS, &view->states[index], sizeof(view->states[index]) / 4);
			{
				const uint32_t *raw_vertices = raw + 1;

				raw += 1 + count * 4 * HHA_VERTEX_WORDS;
#endif
			for (done = 0; done < count; )
			{
				unsigned long chunk = count - done < BATCH ? count - done : BATCH;

				hha_lines(out, chunk * 4 * HHA_VERTEX_WORDS * 4);
				for (quad = 0; quad < chunk; quad++)
					w = hha_quad_get(w, out + quad * 4 * HHA_VERTEX_WORDS);
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
				hha.compared++;
				if (memcmp(out, raw_vertices, chunk * 4 * HHA_VERTEX_WORDS * 4) && hha.differ++ < 8)
					printf("halo: hud half rate check: call %lu's quads differ\n", hha.calls);
				raw_vertices += chunk * 4 * HHA_VERTEX_WORDS;
#endif
				dc_pvr_quads(&view->states[index], hud.quads, chunk);
				done += chunk;
			}
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
			}
#endif
			break;
		case HHA_OP_RUNS:
		{
			unsigned long run, quads = 0;

			for (run = 0; run < count; run++)
			{
				uint32_t r = *w++;

				hud.run_states[run] = view->states[(r >> 20) & 0xff];
				hud.run_quads[run] = (unsigned short)(r & 0xffff);
				quads += r & 0xffff;
			}
			hha_lines(out, quads * 4 * HHA_VERTEX_WORDS * 4);
			for (quad = 0; quad < quads; quad++)
				w = hha_quad_get(w, out + quad * 4 * HHA_VERTEX_WORDS);
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
			for (run = 0; run < count; run++)
				hha_raw_compare(&raw, ((uint32_t)HHA_OP_RUNS << 28) | hud.run_quads[run], &hud.run_states[run],
					sizeof(hud.run_states[run]) / 4);
			hha_raw_compare(&raw, (uint32_t)quads, hud.quads, quads * 4 * HHA_VERTEX_WORDS);
#endif
			dc_pvr_quad_runs(hud.run_states, hud.run_quads, count, hud.quads);
			break;
		}
		case HHA_OP_TRIANGLES:
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
			hha_raw_compare(&raw, HHA_OP_TRIANGLES, &view->states[index], sizeof(view->states[index]) / 4);
			{
				const uint32_t *raw_vertices = raw + 1;

				raw += 1 + count * HHA_VERTEX_WORDS;
#endif
			for (done = 0; done < count; )
			{
				unsigned long made = 0;

				/* (whole groups, as many as the batch's arrays hold) */
				while (done + made < count && made + 6 <= BATCH * 4)
				{
					uint32_t *t = out + made * HHA_VERTEX_WORDS;

					hha_lines(t, (*w & HHA_RAW_TRIANGLE ? 3 : 6) * HHA_VERTEX_WORDS * 4);
					if (*w & HHA_RAW_TRIANGLE)
					{
						memcpy(t, w + 1, HHA_VERTEX_WORDS * 3 * 4);
						w += 1 + HHA_VERTEX_WORDS * 3;
						made += 3;
					}
					else
					{
						uint32_t corners[HHA_VERTEX_WORDS * 4];

						w = hha_quad_get(w, corners);
						memcpy(t, corners, HHA_VERTEX_WORDS * 3 * 4);
						memcpy(t + HHA_VERTEX_WORDS * 3, corners, HHA_VERTEX_WORDS * 4);
						memcpy(t + HHA_VERTEX_WORDS * 4, corners + HHA_VERTEX_WORDS * 2, HHA_VERTEX_WORDS * 4);
						memcpy(t + HHA_VERTEX_WORDS * 5, corners + HHA_VERTEX_WORDS * 3, HHA_VERTEX_WORDS * 4);
						made += 6;
					}
				}
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
				hha.compared++;
				if (memcmp(out, raw_vertices, made * HHA_VERTEX_WORDS * 4) && hha.differ++ < 8)
					printf("halo: hud half rate check: call %lu's triangles differ\n", hha.calls);
				raw_vertices += made * HHA_VERTEX_WORDS;
#endif
				dc_pvr_triangles(&view->states[index], hud.quads, made);
				done += made;
			}
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
			}
#endif
			break;
		default:
			/* (never: the stream is the taps') */
			return;
		}
	}
}

#ifdef HALO_DC_HUD_HALF_RATE_CHECK
static void hha_tell(void)
{
	printf("halo: hud half rate: %lu runs, %lu replays; not kept: %lu full, %lu states, %lu other; not sent: %lu "
		"texture, %lu characters; %lu draws dropped; most words %lu; check: %lu compared, %lu differ\n",
		halo_dc_hha_runs, halo_dc_hha_replays, halo_dc_hha_full, halo_dc_hha_states_full, halo_dc_hha_other,
		halo_dc_hha_texture, halo_dc_hha_serial, halo_dc_hha_dropped, halo_dc_hha_words_most, hha.compared,
		hha.differ);
}
#endif

int dc_hud_half_begin(
	short view,
	unsigned long frame,
	short views)
{
	struct hha_view *kept;

	hha.mode = DC_HHA_OFF;
	if (!(views == HHA_VIEWS || (views == 2 && HHA_2V_ON)) || view < 0 || view >= views || !hud.open || !hha_enabled())
		return DC_HHA_OFF;
	if (!hha.words)
	{
		if (hha.refused)
			return DC_HHA_OFF;
		/* (the map's arena; lines whole, for movca.l) */
		hha.words = dc_map_memalign(32, HHA_VIEWS * HHA_WORDS * sizeof(uint32_t));
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
		hha.raw = dc_map_malloc(HHA_VIEWS * HHA_RAW_WORDS * sizeof(uint32_t));
		if (!hha.raw && hha.words)
		{
			dc_map_free(hha.words);
			hha.words = NULL;
		}
#endif
		if (!hha.words)
		{
			printf("halo: hud half rate: no room for %u bytes: the HUD is drawn every frame\n",
				(unsigned)(HHA_VIEWS * HHA_WORDS * sizeof(uint32_t)));
			hha.refused = TRUE;
			return DC_HHA_OFF;
		}
	}
	kept = &hha.views[view];
	hha.view = kept;
	hha.frame = frame;
	/* (the batch's quads so far are not the region's) */
	quads_flush();
	if (((frame + (unsigned long)view) & 1) && kept->valid && kept->frame + 1 == frame)
	{
		if (kept->text_serial == halo_dc_text_cache_serial)
		{
			const uint32_t *stream = hha.words + (unsigned long)view * HHA_WORDS;

			hha_replay(kept, stream, stream + kept->used);
			halo_dc_hha_replays++;
			hha.mode = DC_HHA_REPLAY;
			dc_hud_half_replaying = dc_hud_half_muted = dc_hud_half_tapping = 1;
			return DC_HHA_REPLAY;
		}
		halo_dc_hha_serial++;
	}
	/* (the code runs: its draws kept) */
	kept->valid = FALSE;
	kept->state_count = 0;
	kept->used = 0;
	hha.at = hha.words + (unsigned long)view * HHA_WORDS;
	hha.end = hha.at + HHA_WORDS;
	hha.allocated = hha.at;
	hha.last_z = 0;
	hha.broken = FALSE;
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	hha.raw_at = hha.raw + (unsigned long)view * HHA_RAW_WORDS;
	hha.raw_end = hha.raw_at + HHA_RAW_WORDS;
#endif
	dc_hud_half_sensor_drawn = 0;
	hha.mode = DC_HHA_RUN;
	dc_hud_half_tapping = 1;
	halo_dc_hha_runs++;
	return DC_HHA_RUN;
}

void dc_hud_half_end(void)
{
	struct hha_view *kept = hha.view;

	if (hha.mode == DC_HHA_RUN)
	{
		/* (the region's quads still in the batch are its own) */
		quads_flush();
		dc_hud_half_tapping = 0;
		kept->used = (unsigned long)(hha.at - (hha.words + (unsigned long)(kept - hha.views) * HHA_WORDS));
		kept->valid = !hha.broken;
		kept->frame = hha.frame;
		kept->text_serial = halo_dc_text_cache_serial;
		kept->sensor = dc_hud_half_sensor_drawn != 0;
		if (kept->used > halo_dc_hha_words_most)
			halo_dc_hha_words_most = kept->used;
		HIGHWATER("hud_half_words", kept->used);
	}
	else if (hha.mode == DC_HHA_REPLAY)
	{
		/* (what the code's kept parts put in the batch is dropped: muted) */
		quads_flush();
		dc_hud_half_replaying = dc_hud_half_muted = dc_hud_half_tapping = 0;
	}
	hha.mode = DC_HHA_OFF;
#ifdef HALO_DC_HUD_HALF_RATE_CHECK
	if (kept && kept == &hha.views[0] && hha.frame % 600 == 0)
		hha_tell();
#endif
}
#endif
