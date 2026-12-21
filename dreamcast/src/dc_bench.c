/*
DC_BENCH.C

The measurement harness's counters (dc_bench.h). A timer's begin and end
are on one thread; the sound thread's adds to its own timer (DC_BENCH_AUDIO)
race the report harmlessly (a frame's total off by one chunk). The budget
lines are the game thread's alone; the sound thread's time reaches them
through sound_thread_us, which only it writes.
*/

#include "dc_bench.h"

#include <kos.h>
#include <dc/pvr.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <malloc.h> /* (KOS's allocator's statistics, mallinfo) */
#include "dc_qr.h"
#ifdef HALO_DC_PROBE_SW4
unsigned int dc_sw4_flags; /* (PROBE SW4: its items by window, dc_bench.h) */
#endif
#ifdef HALO_DC_PROBE_VL
unsigned int dc_vl_flags; /* (PROBE VL: U and FV by window, dc_bench.h) */
#endif
#ifdef HALO_DC_PROBE_BKL
unsigned int dc_bkl_flags; /* (PROBE BKL: the backlog's packages by window, dc_bench.h) */
#endif
#if defined(HALO_DC_SOUND_FIXES_AB) || defined(HALO_DC_PROBE_N162)
#include "dc_sound_fixes.h"
/* (PROBE-free, phase SND's A/B: N145's four fixes by window, one bit each, dsound_sdl.c and dc_aica_sound.c read it) */
#ifdef HALO_DC_PROBE_N162
/* (PROBE N162: main's defaults, all four on, from the start; a window clears C' by DC_N162_NO_C) */
#define N162_SOUND_FIXES (DC_SOUND_FIX_C | DC_SOUND_FIX_B | DC_SOUND_FIX_A | DC_SOUND_FIX_D)
unsigned int dc_sound_fix_flags = N162_SOUND_FIXES;
unsigned int dc_n162_flags;
#else
unsigned int dc_sound_fix_flags;
#endif
#endif
#ifdef HALO_DC_PROBE_OGL
unsigned int dc_ogl_flags; /* (PROBE OGL, dc_bench.h) */
#endif
#ifdef HALO_DC_PROBE_N153
/* PROBE (phase N153, dc_bench.h): the 1-view render's candidates; the A/B windows set them (ab_slice_flags) */
#ifndef HALO_DC_PROBE_N153_FORCE
#define HALO_DC_PROBE_N153_FORCE 0
#endif
unsigned int dc_n153_flags = HALO_DC_PROBE_N153_FORCE;
extern unsigned long halo_dc_n153_mask_count, halo_dc_n153_mask_bytes, halo_dc_n153_mask_bytes_most; /* (dc_xbox_native.c) */
extern unsigned long halo_dc_n153_mask_reads, halo_dc_n153_mask_queries;
#endif
#ifdef HALO_DC_HUD_HALF_RATE_AB
/* (phase HA, dc_bench.h: the HUD at half rate at 4 views; the A/B windows set it by slice) */
unsigned int dc_hha_flags = 0;
#endif
#ifdef HALO_DC_HUD_RETAINED_WIDE_AB
/* (phase NH-W, dc_bench.h: the regions kept whole; the A/B windows set it by slice) */
unsigned int dc_hudw_flags = 0;
#endif
#ifdef HALO_DC_PROBE_NH
/* PROBE (phase NH, dc_bench.h): the HUD panels' code skipped; the A/B windows set it by slice */
unsigned int dc_nh_flags = 0
#ifdef HALO_DC_PROBE_NH_FORCE
	| DC_NH_PANELS /* (a paired program's: on from the start, each view's first frame its capture) */
#endif
	;
#endif
#ifdef HALO_DC_PROBE_N171
/* PROBE (phase N171, dc_bench.h): the 3-4-view rules at 2 views, by window (ab_slice_flags sets it); _FORCE: every rule at 2
views from the start (pictures) */
unsigned int dc_n171_flags = 0
#ifdef HALO_DC_PROBE_N171_FORCE
	| DC_N171_D1 | DC_N171_BH | DC_N171_PT | DC_N171_BL | DC_N171_ML
#endif
#ifdef HALO_DC_PROBE_N171_FORCE_BH
	| DC_N171_BH /* (a paired program's: BH at 2 views from the start; decals live 10 s, longer than a slice can be) */
#endif
#ifdef HALO_DC_PROBE_N171_FORCE_PT
	| DC_N171_PT /* (pictures) */
#endif
#ifdef HALO_DC_PROBE_N171_FORCE_BL
	| DC_N171_BL
#endif
#ifdef HALO_DC_PROBE_N171_FORCE_ML
	| DC_N171_ML
#endif
#ifdef HALO_DC_PROBE_N171_FORCE_D1
	| DC_N171_D1
#endif
	;
#endif
#ifdef HALO_DC_GT_AB
/* (phase GT's A/B, dc_bench.h: its rules by window, ab_slice_flags sets it) */
unsigned int dc_gt_flags;
#endif
#ifdef HALO_DC_FTIS_AB
/* (phases FT and IS's A/B, dc_bench.h: FT and IS by window, ab_slice_flags sets it) */
unsigned int dc_ftis_flags;
#endif
#ifdef HALO_DC_FB_AB
/* (phase FB's A/B, dc_bench.h: FB and CD by window, ab_slice_flags sets it) */
unsigned int dc_fb_flags;
#endif
#ifdef HALO_DC_OEV2V_AB
/* (phase OEV2's A/B, dc_bench.h: OEV at 2 views by window, ab_slice_flags sets it) */
unsigned int dc_oev2v_flags;
#endif
#ifdef HALO_DC_KS_AB
/* (phase KS's A/B, dc_bench.h: KS, DI, LC and RO2+ by window, ab_slice_flags sets it; the build's others always on) */
unsigned int dc_ks_flags = HALO_DC_KS_AB_BASE;
#endif
#ifdef HALO_DC_RX_AB
/* (small-wins FC, RX-E and RX-F's A/B, dc_bench.h: by window, ab_slice_flags sets it; the build's others always on) */
unsigned int dc_rx_flags = HALO_DC_RX_AB_BASE;
#endif
#ifdef HALO_DC_TPX_AB
/* (phase TPX's A/B, dc_bench.h: LMG, LW and MGX by window, ab_slice_flags sets it; the build's others always on) */
unsigned int dc_tpx_flags = HALO_DC_TPX_AB_BASE;
#endif
#ifdef HALO_DC_NATIVE_LIGHTS_AB
/* (phase LPN's A/B, dc_bench.h: LPN by window, ab_slice_flags sets it) */
unsigned int dc_lpn_flags;
#endif
#ifdef HALO_DC_LN_AB
/* (phase LN's A/B, dc_bench.h: LN-H and LN-C by window, ab_slice_flags sets it) */
unsigned int dc_ln_flags;
#endif
#ifdef HALO_DC_SW7_AB
/* (phase SW7's A/B, dc_bench.h: the audit's builds by window, ab_slice_flags sets it; the build's others on in every window) */
unsigned int dc_sw7_flags = HALO_DC_SW7_AB_BASE;
#endif
#ifdef HALO_DC_PN_AB
/* (phase PN's A/B, dc_bench.h: PN and LF-1 by window, ab_slice_flags sets it; the build's others always on) */
unsigned int dc_pn_flags = HALO_DC_PN_AB_BASE;
#endif
#ifdef HALO_DC_EC_AB
/* (phase EC's A/B, dc_bench.h: EC and EK by window, ab_slice_flags sets it; the build's others on in every window) */
unsigned int dc_ec_flags = HALO_DC_EC_AB_BASE;
#endif
#ifdef HALO_DC_TICK_AB
/* (phase OB-TICK's A/B window bits, dc_tick_wins.h) */
unsigned int dc_tick_ab;
#endif
#if defined(HALO_DC_DV_AB) || defined(HALO_DC_DVB_AB)
/* (phase DV's A/B, dc_bench.h: DV-F and DV-L by window, ab_slice_flags sets it) */
unsigned int dc_dv_flags;
#endif
#ifdef HALO_DC_FN_AB
/* (phase FN's A/B, dc_bench.h: the native flare and FLH by window, ab_slice_flags sets it) */
unsigned int dc_fn_flags;
#endif
#ifdef HALO_DC_PROBE_N166_AB
/* PROBE (phase N166's B): the A/B windows' bits (dc_resting.c, models.c) */
unsigned int dc_n166_flags = 0 /* (_FORCE_xx: a Flycast check's flags from the start) */
#ifdef HALO_DC_PROBE_N166_FORCE_ND
	| 2u
#endif
#ifdef HALO_DC_PROBE_N166_FORCE_L2
	| 4u
#endif
#ifdef HALO_DC_PROBE_N166_FORCE_L0
	| 8u
#endif
#ifdef HALO_DC_PROBE_N166_FORCE_ST
	| 16u
#endif
	;
#endif
#ifdef HALO_DC_PROBE_N165_AB
/* PROBE (phase N165): the A/B windows' bit for structure_render.c's bound */
unsigned int dc_n165_flags;
#endif
#ifdef HALO_DC_PROBE_SW1
/* PROBE (phase SW1, dc_bench.h): the sweep's items, by window (ab_slice_flags sets it) */
#ifdef HALO_DC_PROBE_BKL
#define BKL_SW1_BASE (DC_SW1_COLLISION | DC_SW1_EQUIPMENT_UNTESTED | DC_SW1_IMPACT_DECALS | DC_SW1_PARTICLE_THIN | \
	DC_SW1_BODY_LEAST_LOD | DC_SW1_MODEL_LIGHTS_OUT) /* (main's defaults on: CK, D1, BH, CB-E, BL0, ML; every window and every frame) */
unsigned int dc_sw1_flags = BKL_SW1_BASE;
#else
unsigned int dc_sw1_flags;
#endif
#endif
#ifdef HALO_DC_PROBE_N154
/* PROBE (phase N154, dc_bench.h): the 2-view candidates; a paired program sets its bits from the start */
unsigned int dc_n154_flags = 0
#ifdef HALO_DC_PROBE_N154_FORCE_CA
	| DC_N154_CASINGS_OUT
#endif
#ifdef HALO_DC_PROBE_N154_FORCE_CQ
	| DC_N154_CASINGS_QUARTER
#endif
#ifdef HALO_DC_PROBE_N154_FORCE_FC
	| DC_N154_FLAG_COARSE
#endif
#ifdef HALO_DC_PROBE_N154_FORCE_FH
	| DC_N154_FLAG_HALF_RATE
#endif
#ifdef HALO_DC_PROBE_N154_FORCE_CF
	| DC_N154_CASINGS_FIRST
#endif
#ifdef HALO_DC_PROBE_N154_FORCE_CN
	| DC_N154_CASINGS_SILENT
#endif
	;
#endif
#ifdef HALO_DC_PROBE_N168_STRIP
int dc_n168_fp_hold; /* PROBE (phase N168's strip: first_person_weapons.c, dc_game_test.c) */
#endif
#ifdef HALO_DC_PROBE_N140
/* PROBE (phase N140, dc_bench.h): the per-view cuts' switches; the A/B windows set them (ab_slice_flags) */
#ifndef HALO_DC_PROBE_N140_FORCE_L5
#define HALO_DC_PROBE_N140_FORCE_L5 0
#endif
#ifndef HALO_DC_PROBE_N140_FORCE_F2
#define HALO_DC_PROBE_N140_FORCE_F2 0
#endif
#ifndef HALO_DC_PROBE_N140_FORCE_S16
#define HALO_DC_PROBE_N140_FORCE_S16 0
#endif
#ifndef HALO_DC_PROBE_N140_FORCE_FW
#define HALO_DC_PROBE_N140_FORCE_FW 0
#endif
#ifndef HALO_DC_PROBE_N140_FORCE_S40
#define HALO_DC_PROBE_N140_FORCE_S40 0
#endif
/* (--probe-define HALO_DC_PROBE_N140_FORCE_xx: a switch on from the start, for the picture sheets' Flycast runs) */
unsigned int dc_n140_flags = (HALO_DC_PROBE_N140_FORCE_L5 ? DC_N140_LOD_HALF : 0) |
	(HALO_DC_PROBE_N140_FORCE_F2 ? DC_N140_FLAT_WIDE : 0) | (HALO_DC_PROBE_N140_FORCE_S16 ? DC_N140_PICKUP_16 : 0) |
	(HALO_DC_PROBE_N140_FORCE_FW ? DC_N140_FAR_15 : 0) | (HALO_DC_PROBE_N140_FORCE_S40 ? DC_N140_PICKUP_40 : 0)
#if defined(HALO_DC_PROBE_N148) && defined(HALO_DC_PROBE_N148_FORCE_L2)
	/* (PROBE, phase N148: L2, D92's 0.7 at 2 views, on from the start: the paired full runs' on side) */
	| DC_N148_LOD_70
#endif
#if defined(HALO_DC_PROBE_N148) && defined(HALO_DC_PROBE_N148_FORCE_L5)
	| DC_N140_LOD_HALF
#endif
#if defined(HALO_DC_PROBE_N148) && defined(HALO_DC_PROBE_N148_FORCE_IS)
	| DC_N148_SMOKE_HALF
#endif
#ifdef HALO_DC_PROBE_N143
	/* (PROBE, phase N143: --probe-define HALO_DC_PROBE_N143_FORCE_xx, a kind or candidate on from the start: the timing
	model's A/Bs and the pictures) */
#ifdef HALO_DC_PROBE_N143_FORCE_DE
	| DC_N140_DECALS_OUT
#endif
#ifdef HALO_DC_PROBE_N143_FORCE_ST
	| DC_N140_STRUCT_TRANSPARENT_OUT
#endif
#ifdef HALO_DC_PROBE_N143_FORCE_DR5
	| DC_N143_DECAL_RANGE_HALF
#endif
#ifdef HALO_DC_PROBE_N143_FORCE_DR7
	| DC_N143_DECAL_RANGE_70
#endif
#ifdef HALO_DC_PROBE_N143_FORCE_DS
	| DC_N143_DECAL_STAGE_SMALL
#endif
#ifdef HALO_DC_PROBE_N143_FORCE_GF
	| DC_N143_GLASS_FAR_ONE
#endif
#ifdef HALO_DC_PROBE_N143_FORCE_GO
	| DC_N143_GLASS_FAR_OUT
#endif
#ifdef HALO_DC_PROBE_N143_FORCE_GL
	| DC_N143_GLASS_FAR_LAST
#endif
#endif
	/* (PROBE, phase N165, an internal note: a kind out from the start, for the indoor CTF
	spawn's frozen pictures) */
#ifdef HALO_DC_PROBE_N165_FORCE_SC
	| DC_N140_SCENERY_OUT
#endif
#ifdef HALO_DC_PROBE_N165_FORCE_SK
	| DC_N140_SKY_OUT
#endif
#ifdef HALO_DC_PROBE_N165_FORCE_ST
	| DC_N140_STRUCT_TRANSPARENT_OUT
#endif
	/* (PROBE, phase N170: a kind out from the start, for the timing model's traces) */
#ifdef HALO_DC_PROBE_N170_FORCE_VE
	| DC_N140_VEHICLES_OUT
#endif
#ifdef HALO_DC_PROBE_N170_FORCE_SC
	| DC_N140_SCENERY_OUT
#endif
#if defined(HALO_DC_PROBE_N170_FORCE_DV) && defined(DC_N170_ALL_OUT)
	| DC_N170_DEVICES_OUT
#endif
	;
#endif
/* (video memory free for textures, the menu's TA room counted while it is in: dc_pvr.c) */
unsigned long dc_pvr_texture_memory_available(void);
#include "dc_aica_sound.h"
#if defined(HALO_DC_NETWORK_MP)
#include "dc_kos_net.h"

/* network_test.c's: each player's kills, deaths and score, "k/d/s" by commas */
void network_test_scores(char *text, int size);

/* (the network disc's net line on the perf overlay, as its interval's
log line made it) */
static char net_overlay[48];
#endif
#define DC_QR_TEXT_SIZE 400 /* (longer than a code holds: dc_qr_encode refuses it, and says so) */
#include "halo_port_capacity.h" /* (HALO_DC_FIXED_BASE: the heap's end) */
#include <kos/mm.h> /* (the break: the heap grows from it to the fixed regions, HALO_DC_FIXED_BASE: phase DISC2) */
#include "dc_tag_tail.h" /* (phase TB: the bench line's tail_kb) */
/* (the heap's limit: the fixed regions; in the one program the network section's start while a network mode is on,
phase OP1: dc_one_program.c) */
#if defined(HALO_DC_ONE_PROGRAM)
unsigned long halo_dc_heap_limit_now(void);
#define HALO_DC_HEAP_LIMIT halo_dc_heap_limit_now()
#else
#define HALO_DC_HEAP_LIMIT HALO_DC_FIXED_BASE
#endif

/* dc_malloc_trace.c's, in a build that traces allocations: what holds the
heap, reported every few intervals */
void halo_dc_malloc_trace_report(void) __attribute__((weak));
/* free in the allocator's arena, and the room above the break it hasn't taken yet (the bench line's heap_free_kb;
dc_xbox_pvr.c's preload keeps it above a floor) */
unsigned long halo_dc_heap_free(void)
{
	struct mallinfo heap = mallinfo();

	return (unsigned long)heap.fordblks + (HALO_DC_HEAP_LIMIT - (uintptr_t)mm_sbrk(0));
}

/* dc_perf_overlay.c: the bench line on the screen (--perf-overlay) */
void halo_dc_perf_overlay_update(const char *const *lines, int count);
void halo_dc_perf_overlay_qr(const char *text); /* dc_perf_overlay.c: the QR codes */
#ifdef HALO_DC_DCLOAD_CONSOLE
void halo_dc_dcload_finish(void); /* dc_stub.c: --dcload-console, back to dcload-ip */
#ifdef HALO_DC_PERF_HEADLESS
/* phase BM's DPQ2 (dc_stub.c, dc_dcload_guard.c): the writes made while measuring are held, and sent in the report's window */
void halo_dc_print_hold_start(void);
void halo_dc_print_hold_release(void);
void halo_dc_print_hold_resume(void);
void halo_dc_dcload_guard_report(void);
#endif
#endif
void halo_dc_perf_overlay_qr_slot(int slot, const char *text);
/* the build's own (build.py writes dc_build_id.c): its commit, and the bench
scene it was made for (--bench-scene) */
extern const char halo_dc_build_commit[], halo_dc_build_scene[];
int dc_pvr_budget_level(void); /* dc_pvr.c */
void dc_pvr_ta_worst(unsigned long *parameters_kb, unsigned long *estimate_kb, unsigned long *pointers_kb,
	unsigned long *dropped, unsigned long *events, unsigned long *scale_percent);
unsigned long dc_pvr_render_worst_us(void);
void halo_dc_phase_report(unsigned long frames, unsigned long frame); /* dc_phase_timers.c: --phase-timers */
/* dc_xbox_native.c: --model-reject-counts */
void halo_dc_model_reject_report(unsigned long frames, unsigned long frame);

void halo_dc_hud_census_report(void); /* dc_hud_census.c: --hud-census (PROBE) */
void halo_dc_item_census_report(void); /* dc_item_census.c: --item-census (PROBE) */
void halo_dc_tick_census_report(void); /* dc_tick_census.c: --tick-census (PROBE) */
#ifdef HALO_DC_CAMPAIGN_CENSUS
void halo_dc_campaign_census_report(unsigned long frames); /* dc_campaign_census.c: --campaign-census (CM1) */
#endif
void halo_dc_resting_report(void); /* dc_resting.c: --resting-skip, --resting-check (phase N39) */
#ifdef HALO_DC_TOUCH_MARKS
void halo_dc_resting_census(unsigned long *skips, unsigned long *digests); /* dc_resting.c (phase RU) */
#endif
#ifdef HALO_DC_STRUCTURE_LIST
void halo_dc_structure_list_report(unsigned long frames); /* dc_xbox_native.c: --structure-list (PROBE, N48) */
#endif
#ifdef HALO_DC_FAR_PASS
void halo_dc_far_pass_report(unsigned long frames); /* dc_xbox_native.c: --far-pass (phase P1) */
#endif
void halo_dc_tick_kernels_report(unsigned long frames); /* dc_node_kernel.c: --tick-kernels-check */
#define TRACE_REPORT_INTERVAL 4

static const char *const timer_names[DC_BENCH_TIMER_COUNT] =
{
	"draws", "composites", "textures", "present", "audio", "environment", "models", "transparent", "sq_wait", "pvr_wait", "direct", "yield",
};

/* the timers the line reports: the rare ones inside draws, in every build;
those read at each draw, with --bench-detail. (present and audio are in the
present and sound lines) */
static const int reported_timers[] =
{
	DC_BENCH_TEXTURES, DC_BENCH_COMPOSITES, DC_BENCH_PVR_WAIT,
#ifdef HALO_DC_BENCH_DETAIL
	DC_BENCH_DRAWS, DC_BENCH_ENVIRONMENT, DC_BENCH_MODELS, DC_BENCH_TRANSPARENT, DC_BENCH_SQ_WAIT, DC_BENCH_DIRECT,
	DC_BENCH_YIELD,
#endif
};

static const char *const count_names[DC_BENCH_COUNT_COUNT] =
{
	"triangles", "draw_calls", "vertices", "composited", "fallbacks", "list_kb", "buffered_kb", "ta_kb",
	"ta_estimate_kb", "render_us", "textures_refused", "passes_refused", "whole_vertices",
	"fog_vertices",
};

static struct
{
	unsigned long long started[DC_BENCH_TIMER_COUNT];
	unsigned long long totals[DC_BENCH_TIMER_COUNT];
	unsigned long long counts[DC_BENCH_COUNT_COUNT];
	unsigned long long interval_started;
	unsigned long frame, frames;
	/* the frame's start, and the interval's longest frame */
	unsigned long long last_frame;
	unsigned long long worst_us;
	/* the budget lines: the current one, since when, and each one's time */
	int line;
	unsigned long long line_since;
	unsigned long long lines[DC_BENCH_LINE_COUNT];
	/* the sound thread's time (sound_thread_us) taken out of the lines so far */
	unsigned long sound_seen;
	unsigned long ticks;
	/* the clock read for the lines and the timers, and what one costs (ns) */
	unsigned long clock_reads;
	unsigned long clock_ns;
	/* the last report's own time (its line printed, the overlay made): left
	out of the next interval, its frame time and lines and worst frame */
	unsigned long long report_us;
} bench;

#ifdef HALO_DC_PERF_OVERLAY
/* the QR code's numbers (--perf-overlay): the last WINDOW lines' averages,
as dreamcast/tools/bench.py averages Flycast's. Each field a short key,
which bench.py's HARDWARE_KEYS turns back into the bench line's name */
#define WINDOW 5
enum
{
	Q_FRAME, Q_WORST, Q_TICK, Q_TICKS, Q_PREP, Q_STRUCTURE, Q_OBJECTS, Q_EFFECTS, Q_HUD, Q_SOUND, Q_PRESENT, Q_IDLE,
	Q_OTHER, Q_TIMERS, Q_REPORT, Q_PVR_WAIT, Q_LIST_KB, Q_TRIANGLES, Q_RENDER, Q_REFUSED, Q_PASSES_REFUSED, Q_COUNT
};
static const char *const q_keys[Q_COUNT] =
{
	"f", "w", "t", "n", "p", "st", "o", "e", "h", "so", "pr", "id", "x", "tm", "rp", "pv", "ta", "tri", "rn", "rf", "rd",
};
/* (decimals: the per-tick and the small lines finer) */
static const char q_decimals[Q_COUNT] = { 1, 1, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 0, 0, 0, 0, 0 };
static struct
{
	float values[WINDOW][Q_COUNT];
	int count, next;
} window;
/* (the report's pieces for later frames: report_deferred) */
static struct
{
	char line[768];
	char qr[DC_QR_TEXT_SIZE];
	unsigned long line_due, qr_due;
	unsigned long intervals;
} deferred;

static void qr_report(const float values[Q_COUNT], unsigned long heap_free_kb, unsigned long vram_free_kb,
	int level)
{
	char text[DC_QR_TEXT_SIZE];
	int length, field, row;

	memcpy(window.values[window.next], values, sizeof(window.values[0]));
	window.next = (window.next + 1) % WINDOW;
	if (window.count < WINDOW)
		window.count++;
	length = snprintf(text, sizeof(text), "H1 s=%s c=%s i=%d fr=%lu", halo_dc_build_scene, halo_dc_build_commit,
		window.count, bench.frame);
	for (field = 0; field < Q_COUNT; field++)
	{
		double total = 0.0, worst = 0.0;

		for (row = 0; row < window.count; row++)
		{
			total += window.values[row][field];
			if (window.values[row][field] > worst)
				worst = window.values[row][field];
		}
		/* (the worst frame the worst; the textures refused all the lines') */
		length += snprintf(text + length, sizeof(text) - length, " %s=%.*f", q_keys[field], q_decimals[field],
			field == Q_WORST ? worst : field == Q_REFUSED || field == Q_PASSES_REFUSED ? total : total / window.count);
	}
#if defined(HALO_DC_NETWORK_MP)
	/* (the network disc's map load, ms: dc_kos_net.c) */
	length += snprintf(text + length, sizeof(text) - length, " ld=%lu", dc_kos_net_load_ms());
	/* (and its net line's numbers, and each player's kills, deaths and score as this machine sees them:
	network_test.c. LAN M2: a card-swap disc's console has no log, so its photo is its side of the game) */
	if (length < (int)sizeof(text))
	{
		dc_kos_net_qr(text + length, (int)sizeof(text) - length);
		length += (int)strlen(text + length);
	}
	if (length < (int)sizeof(text) - 4)
	{
		memcpy(text + length, " sc=", 5);
		length += 4;
		network_test_scores(text + length, (int)sizeof(text) - length);
		length += (int)strlen(text + length);
	}
#endif
	snprintf(text + length, sizeof(text) - length, " ns=%lu hf=%lu vf=%lu lv=%d", bench.clock_ns, heap_free_kb,
		vram_free_kb, level);
	/* (made when the window is whole again, every WINDOW intervals, and
	encoded two frames on: report_deferred) */
	if (window.next == 0 && strcmp(text, deferred.qr) != 0)
	{
		memcpy(deferred.qr, text, sizeof(deferred.qr));
		deferred.qr_due = bench.frame + 2;
	}
}

#ifdef HALO_DC_AB_INTERLEAVE
static void ab_slice_exclude(unsigned long long spent); /* (the interleaved A/B's wall clock leaves a report's time out) */
#endif
/* port: the report spread over frames. A console's report was one ~108
ms hitch every 60 frames (report_ms 1.8, frame_ms leaving it out): the
QR code's encode and its upload, the band's, the serial line. Now the
QR code and the serial line come every WINDOW intervals, each on a frame
of its own after the interval's, one piece a frame, and their time is
left out of the frame as the interval's report is (report_ms keeps it) */
static void report_deferred(void)
{
	unsigned long long start = timer_us_gettime64(), spent;

	if (deferred.line_due && bench.frame >= deferred.line_due)
	{
		printf("%s\n", deferred.line);
		deferred.line_due = 0;
	}
	else if (deferred.qr_due && bench.frame >= deferred.qr_due)
	{
		halo_dc_perf_overlay_qr(deferred.qr);
		deferred.qr_due = 0;
	}
	else
		return;
	spent = timer_us_gettime64() - start;
	bench.interval_started += spent;
	bench.line_since += spent;
	bench.last_frame += spent;
	bench.report_us += spent;
#ifdef HALO_DC_AB_INTERLEAVE
	ab_slice_exclude(spent);
#endif
}
#endif

/* port: phase DH's DPQ (tooling; an internal note), made whole by phase BM's DPQ2. Over dcload-ip each
printf is a write with the interrupts off, 12-35 ms, inside the frame it falls in. DPQ held a few of the game's lines in a buffer
here and sent them at the bench report; DPQ2 holds every dcload write of a --perf-headless build at the write itself (dc_stub.c's
halo_dc_dcload_write: the game's prints, the guard's heartbeats), so this is a plain printf now and the queue's buffer is gone
(its 8 KB went to the hold). The shipping game is unchanged */
void halo_dc_print_queue_flush(void)
{
}

void halo_dc_print_queue(const char *format, ...)
{
	va_list arguments;

	va_start(arguments, format);
	vprintf(format, arguments);
	va_end(arguments);
}

/* the sound thread's time, in microseconds (wraps): it adds, the game
thread reads (a 32-bit word: whole on the SH-4) */
static volatile unsigned long sound_thread_us;

/* ---------- the playthrough route (dc_bench.h) */

static void line_charge(unsigned long long now);
#ifdef HALO_DC_STALLS
static void stall_charge(int line);
#endif

#ifdef HALO_DC_PROBE_MX_HEAP
/* PROBE (phase MX's heap census, --probe-define HALO_DC_PROBE_MX_HEAP): the heap's pools' peaks since the start, set
where each pool grows (dc_pvr.c, rasterizer_memory_pool.c, rasterizer_xbox_draw_primitives.c), against their sizes */
unsigned long halo_dc_probe_mx_buffered_peak, halo_dc_probe_mx_camo_peak;
long halo_dc_probe_mx_pool_peak, halo_dc_probe_mx_triangles_peak, halo_dc_probe_mx_vertices_peak[12];
/* (phase PS: the refusals so far, by pool: the rasterizer pool, dynamic triangles, dynamic vertices, the cloak's buffer) */
long halo_dc_probe_mx_refused[4];

static void probe_mx_heap_report(void)
{
	/* (the dynamic vertex groups the game makes: model_compressed 2048, dynamic_unlit 4 a particle, debug 1024) */
	printf("mxheap: frame=%lu pvr_buffered_peak_kb=%lu camo_defer_peak_kb=%lu raster_pool_peak_kb=%ld "
		"dynamic_triangles_peak=%ld model_vertices_peak=%ld unlit_vertices_peak=%ld debug_vertices_peak=%ld "
		"refused_pool=%ld refused_triangles=%ld refused_vertices=%ld refused_camo=%ld\n",
		bench.frame, halo_dc_probe_mx_buffered_peak / 1024, halo_dc_probe_mx_camo_peak / 1024,
		halo_dc_probe_mx_pool_peak / 1024, halo_dc_probe_mx_triangles_peak, halo_dc_probe_mx_vertices_peak[5],
		halo_dc_probe_mx_vertices_peak[6], halo_dc_probe_mx_vertices_peak[9], halo_dc_probe_mx_refused[0],
		halo_dc_probe_mx_refused[1], halo_dc_probe_mx_refused[2], halo_dc_probe_mx_refused[3]);
}
#endif

#ifdef HALO_DC_TEST_TOUR
/* ---------- the map census's tour (phase MX, dc_bench.h) */

static struct
{
	int measuring;
	/* the bench's sums at the last frame, and at a view's begin */
	unsigned long long lines[DC_BENCH_LINE_COUNT], counts[DC_BENCH_COUNT_COUNT], audio;
	unsigned long ticks;
	unsigned long long view_begin[DC_BENCH_LINE_COUNT], view_counts_begin[3];
	/* this frame's views (charged at each view's end), and the measure's sums; a view's counts: its vertices,
	triangles and draws */
	double view_frame[DC_BENCH_TOUR_VIEWS][DC_BENCH_LINE_COUNT], view_counts_frame[DC_BENCH_TOUR_VIEWS][3];
	double view_sum[DC_BENCH_TOUR_VIEWS][DC_BENCH_LINE_COUNT], view_counts_sum[DC_BENCH_TOUR_VIEWS][3];
	double line_sum[DC_BENCH_LINE_COUNT], frame_sum, ticks_sum, triangles_sum;
	float worst_ms, list_kb_worst, estimate_kb_worst;
	unsigned long frames, passes_refused, textures_refused;
	int views;
} tour;

static void tour_snapshot(void)
{
	memcpy(tour.lines, bench.lines, sizeof(tour.lines));
	memcpy(tour.counts, bench.counts, sizeof(tour.counts));
	tour.audio = bench.totals[DC_BENCH_AUDIO];
	tour.ticks = bench.ticks;
}

#ifdef HALO_DC_PROBE_BANDS
/* ---------- G1C's bands (dc_bench.h): each view's structure and objects by distance */

int dc_bench_band_kind = -1, dc_bench_band = -1, dc_bench_band_nearest = -1;
#ifdef HALO_DC_PROBE_HIDDEN
int dc_bench_hidden_dump, dc_bench_hidden_view = -1, dc_bench_hidden_stop;
#endif
static struct
{
	int view;
	unsigned long frames, skip;
	unsigned long long opened;
	/* a view's sums, by kind and band (band DC_BENCH_BANDS: an object path's vertices with no band named) */
	unsigned long long sums[DC_BENCH_TOUR_VIEWS][DC_BAND_KINDS][DC_BENCH_BANDS + 1][DC_BAND_UNITS];
#ifdef HALO_DC_PROBE_PIXELS
	/* (phase N114's probe: the structure's triangles and vertices by pixel bin, by distance band) */
	unsigned long long pixels[DC_BENCH_TOUR_VIEWS][DC_BENCH_BANDS + 1][DC_PIXELS_WHATS][DC_PIXEL_BINS];
#endif
} bands = { -1 };

#ifdef HALO_DC_PROBE_PIXELS
int dc_bench_pixel_bin(float pixels)
{
	return pixels < 0.25f ? 0 : pixels < 1.0f ? 1 : pixels < 4.0f ? 2 : pixels < 16.0f ? 3 : pixels < 64.0f ? 4 : 5;
}

void dc_bench_pixels_add(int what, int bin, unsigned long amount)
{
	if (bands.view < 0 || bands.skip)
		return;
	bands.pixels[bands.view][dc_bench_band < 0 ? DC_BENCH_BANDS : dc_bench_band][what][bin] += amount;
}
#endif

int dc_bench_band_of(float dx, float dy, float dz)
{
	float d2 = dx * dx + dy * dy + dz * dz;

	return d2 < 100.0f ? 0 : d2 < 625.0f ? 1 : d2 < 2500.0f ? 2 : d2 < 10000.0f ? 3 : 4;
}

void dc_bench_band_add(int unit, unsigned long amount)
{
	if (bands.view < 0 || dc_bench_band_kind < 0 || bands.skip)
		return;
	bands.sums[bands.view][dc_bench_band_kind][dc_bench_band < 0 ? DC_BENCH_BANDS : dc_bench_band][unit] += amount;
	if (dc_bench_band_kind == DC_BAND_STRUCTURE && dc_bench_band_nearest >= 0)
		bands.sums[bands.view][DC_BAND_NEAREST][dc_bench_band_nearest][unit] += amount;
}

/* the bench's vertex count: to the band named, or with none named (merged statics, the first person, effects'
immediates) to the objects' sixth band */
void dc_bench_band_vertices(unsigned long amount)
{
	if (bands.view < 0 || bands.skip)
		return;
	if (dc_bench_band_kind >= 0)
		dc_bench_band_add(DC_BAND_VERTICES, amount);
	else
		bands.sums[bands.view][DC_BAND_OBJECTS][DC_BENCH_BANDS][DC_BAND_VERTICES] += amount;
}

unsigned long long dc_bench_band_clock(void)
{
	return timer_us_gettime64();
}

void dc_bench_band_open(int kind, int band)
{
	dc_bench_band_kind = kind;
	dc_bench_band = band;
	bands.opened = timer_us_gettime64();
}

void dc_bench_band_close(void)
{
	if (dc_bench_band_kind >= 0)
		dc_bench_band_add(DC_BAND_US, (unsigned long)(timer_us_gettime64() - bands.opened));
	dc_bench_band_kind = -1;
	dc_bench_band = -1;
	dc_bench_band_nearest = -1;
}

/* a stop's lines, its means a frame, then the sums cleared; the next stop's first 8 frames left out (it settles) */
void dc_bench_bands_report(int stop)
{
	static const char *const kinds[DC_BAND_KINDS] = { "structure", "objects", "nearest", "statics", "sky" };
	int view, kind, band, unit;
	double n = bands.frames ? (double)bands.frames : 1.0;

	for (view = 0; view < DC_BENCH_TOUR_VIEWS && stop >= 0; view++)
		for (kind = 0; kind < DC_BAND_KINDS; kind++)
		{
			char text[512];
			int length;

			int any = 0;

			for (band = 0; band <= DC_BENCH_BANDS; band++)
				any |= bands.sums[view][kind][band][DC_BAND_WALKS] || bands.sums[view][kind][band][DC_BAND_VERTICES];
			if (!any)
				continue;
			length = snprintf(text, sizeof(text), "bands: stop=%d view=%d kind=%s frames=%lu", stop, view, kinds[kind],
				bands.frames);
			for (band = 0; band <= DC_BENCH_BANDS && length < (int)sizeof(text) - 80; band++)
			{
				length += snprintf(text + length, sizeof(text) - length, " b%d=", band);
				for (unit = 0; unit < DC_BAND_UNITS && length < (int)sizeof(text) - 12; unit++)
					length += snprintf(text + length, sizeof(text) - length, unit ? ",%.0f" : "%.0f",
						(double)bands.sums[view][kind][band][unit] / n);
			}
			printf("%s\n", text);
		}
#ifdef HALO_DC_PROBE_PIXELS
	{
		static const char *const whats[DC_PIXELS_WHATS] = { "front", "back", "vertices", "area" };
		int what, bin;

		for (view = 0; view < DC_BENCH_TOUR_VIEWS && stop >= 0; view++)
			for (band = 0; band <= DC_BENCH_BANDS; band++)
				for (what = 0; what < DC_PIXELS_WHATS; what++)
				{
					unsigned long long any = 0;

					for (bin = 0; bin < DC_PIXEL_BINS; bin++)
						any += bands.pixels[view][band][what][bin];
					if (!any)
						continue;
					printf("pixels: stop=%d view=%d band=%d what=%s", stop, view, band, whats[what]);
					for (bin = 0; bin < DC_PIXEL_BINS; bin++)
						printf(" %.1f", (double)bands.pixels[view][band][what][bin] / n);
					printf("\n");
				}
		memset(bands.pixels, 0, sizeof(bands.pixels));
	}
#endif
	{
		extern void dc_bands_objects_report(int stop, unsigned long frames); /* (render_objects.c) */

		dc_bands_objects_report(stop, bands.frames);
	}
#ifdef HALO_DC_PROBE_HIDDEN
	dc_bench_hidden_stop = stop + 1;
#endif
	memset(bands.sums, 0, sizeof(bands.sums));
	bands.frames = 0;
	bands.skip = 8;
}
#endif

void dc_bench_tour_view(int view, int end)
{
	int line;

	if (view < 0 || view >= DC_BENCH_TOUR_VIEWS)
		return;
#ifdef HALO_DC_PROBE_BANDS
	if (!end && view == 0)
	{
		if (bands.skip)
			bands.skip--;
		if (!bands.skip)
			bands.frames++;
	}
	bands.view = end ? -1 : view;
#ifdef HALO_DC_PROBE_HIDDEN
	if (!end && view == 0)
	{
#ifdef HALO_DC_PROBE_HIDDEN_EVERY
		/* (phase HV: a scene with no stops (the CTF games) dumps every 60th frame from the 40th, each as its own stop) */
		dc_bench_hidden_dump = !bands.skip && bands.frames >= 40 && (bands.frames - 40) % 60 == 0;
		if (dc_bench_hidden_dump)
			dc_bench_hidden_stop = (int)((bands.frames - 40) / 60);
#else
		dc_bench_hidden_dump = !bands.skip && bands.frames == 40;
#endif
	}
	dc_bench_hidden_view = end ? -1 : view;
#endif
#endif
	line_charge(timer_us_gettime64());
	if (!end)
	{
		memcpy(tour.view_begin, bench.lines, sizeof(tour.view_begin));
		tour.view_counts_begin[0] = bench.counts[DC_BENCH_VERTICES];
		tour.view_counts_begin[1] = bench.counts[DC_BENCH_TRIANGLES];
		tour.view_counts_begin[2] = bench.counts[DC_BENCH_DRAW_CALLS];
		return;
	}
	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
		tour.view_frame[view][line] += (double)(bench.lines[line] - tour.view_begin[line]) / 1000.0;
	tour.view_counts_frame[view][0] += (double)(bench.counts[DC_BENCH_VERTICES] - tour.view_counts_begin[0]);
	tour.view_counts_frame[view][1] += (double)(bench.counts[DC_BENCH_TRIANGLES] - tour.view_counts_begin[1]);
	tour.view_counts_frame[view][2] += (double)(bench.counts[DC_BENCH_DRAW_CALLS] - tour.view_counts_begin[2]);
	if (view + 1 > tour.views)
		tour.views = view + 1;
}

void dc_bench_tour_measure(int on)
{
	tour.measuring = on;
}

/* a frame: its time and lines since the last, into the measure */
static void tour_frame(unsigned long long now, unsigned long long frame_us)
{
	int line, view;
	float frame_ms = (float)frame_us / 1000.0f, list_kb, estimate_kb;

	line_charge(now);

	if (tour.measuring && frame_us)
	{
		tour.frames++;
		tour.frame_sum += frame_ms;
		if (frame_ms > tour.worst_ms)
			tour.worst_ms = frame_ms;
		for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
			tour.line_sum[line] += (double)(bench.lines[line] - tour.lines[line]) / 1000.0;
		tour.line_sum[DC_BENCH_LINE_SOUND] += (double)(bench.totals[DC_BENCH_AUDIO] - tour.audio) / 1000.0;
		tour.ticks_sum += (double)(bench.ticks - tour.ticks);
		tour.triangles_sum += (double)(bench.counts[DC_BENCH_TRIANGLES] - tour.counts[DC_BENCH_TRIANGLES]);
		list_kb = (float)(bench.counts[DC_BENCH_LIST_KB] - tour.counts[DC_BENCH_LIST_KB]);
		estimate_kb = (float)(bench.counts[DC_BENCH_TA_ESTIMATE_KB] - tour.counts[DC_BENCH_TA_ESTIMATE_KB]);
		if (list_kb > tour.list_kb_worst)
			tour.list_kb_worst = list_kb;
		if (estimate_kb > tour.estimate_kb_worst)
			tour.estimate_kb_worst = estimate_kb;
		tour.passes_refused += (unsigned long)(bench.counts[DC_BENCH_PASSES_REFUSED] -
			tour.counts[DC_BENCH_PASSES_REFUSED]);
		tour.textures_refused += (unsigned long)(bench.counts[DC_BENCH_TEXTURES_REFUSED] -
			tour.counts[DC_BENCH_TEXTURES_REFUSED]);
		for (view = 0; view < DC_BENCH_TOUR_VIEWS; view++)
		{
			for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
				tour.view_sum[view][line] += tour.view_frame[view][line];
			for (line = 0; line < 3; line++)
				tour.view_counts_sum[view][line] += tour.view_counts_frame[view][line];
		}
	}
	memset(tour.view_frame, 0, sizeof(tour.view_frame));
	memset(tour.view_counts_frame, 0, sizeof(tour.view_counts_frame));
	tour_snapshot();
}

void dc_bench_tour_report(const char *head)
{
	char text[1280];
	int length, view;
	double n = tour.frames ? (double)tour.frames : 1.0;
	struct mallinfo heap = mallinfo();
	unsigned long heap_free = heap.fordblks + (HALO_DC_HEAP_LIMIT - (uintptr_t)mm_sbrk(0));

	length = snprintf(text, sizeof(text), "tour: %s frames=%lu frame_ms=%.2f worst_ms=%.1f tick_ms=%.2f ticks=%.2f "
		"prep_ms=%.2f structure_ms=%.2f objects_ms=%.2f effects_ms=%.2f hud_ms=%.2f sound_ms=%.2f present_ms=%.2f "
		"idle_ms=%.2f other_ms=%.2f triangles=%.0f list_kb_worst=%.0f ta_estimate_kb_worst=%.0f passes_refused=%lu "
		"textures_refused=%lu heap_free_kb=%lu vram_free_kb=%lu", head, tour.frames, tour.frame_sum / n, tour.worst_ms,
		tour.ticks_sum > 0.0 ? tour.line_sum[DC_BENCH_LINE_TICK] / tour.ticks_sum : 0.0, tour.ticks_sum / n,
		tour.line_sum[DC_BENCH_LINE_PREP] / n, tour.line_sum[DC_BENCH_LINE_STRUCTURE] / n,
		tour.line_sum[DC_BENCH_LINE_OBJECTS] / n, tour.line_sum[DC_BENCH_LINE_EFFECTS] / n,
		tour.line_sum[DC_BENCH_LINE_HUD] / n, tour.line_sum[DC_BENCH_LINE_SOUND] / n,
		tour.line_sum[DC_BENCH_LINE_PRESENT] / n, tour.line_sum[DC_BENCH_LINE_IDLE] / n,
		tour.line_sum[DC_BENCH_LINE_OTHER] / n, tour.triangles_sum / n, tour.list_kb_worst, tour.estimate_kb_worst,
		tour.passes_refused, tour.textures_refused, heap_free / 1024, (dc_pvr_texture_memory_available() / 1024));
	/* (each view: prep, structure, objects, effects, HUD inside it, ms; its vertices, triangles and draws) */
	for (view = 0; view < tour.views && length < (int)sizeof(text) - 96; view++)
		length += snprintf(text + length, sizeof(text) - length, " v%d=%.2f,%.2f,%.2f,%.2f,%.2f,%.0f,%.0f,%.0f", view,
			tour.view_sum[view][DC_BENCH_LINE_PREP] / n, tour.view_sum[view][DC_BENCH_LINE_STRUCTURE] / n,
			tour.view_sum[view][DC_BENCH_LINE_OBJECTS] / n, tour.view_sum[view][DC_BENCH_LINE_EFFECTS] / n,
			tour.view_sum[view][DC_BENCH_LINE_HUD] / n, tour.view_counts_sum[view][0] / n,
			tour.view_counts_sum[view][1] / n, tour.view_counts_sum[view][2] / n);
	printf("%s\n", text);
	{
		int measuring = tour.measuring;

		memset(&tour, 0, sizeof(tour));
		tour.measuring = measuring;
		tour_snapshot();
	}
}
#endif

#if defined(HALO_DC_PROBE_HIDDEN) && !defined(HALO_DC_PROBE_BANDS)
/* ---------- phase HV's hidden dump without the bands (dc_bench.h) */
int dc_bench_hidden_dump, dc_bench_hidden_view = -1, dc_bench_hidden_stop;

void dc_bench_hidden_window(int view, int end)
{
	static unsigned long frames;

	if (!end && view == 0)
	{
		frames++;
		dc_bench_hidden_dump = frames >= 120 && (frames - 120) % 60 == 0;
		if (dc_bench_hidden_dump)
			dc_bench_hidden_stop = (int)((frames - 120) / 60);
	}
	dc_bench_hidden_view = end ? -1 : view;
}
#endif

#ifndef HALO_DC_RELEASE_CUT
/* frames over these (ms) are counted */
static const float route_limits[3] = { 33.3f, 50.0f, 66.7f };

struct route_totals
{
	unsigned long frames, over[3];
	double frame_ms, ticks, lines[DC_BENCH_LINE_COUNT];
	float worst_ms;
};

static struct
{
	int active, ended;
	/* the bench's sums at the last frame, which each frame's are taken from */
	unsigned long long lines[DC_BENCH_LINE_COUNT], audio, textures, pvr_wait, list_kb, triangles;
	unsigned long ticks;
	struct route_totals all, steps[DC_BENCH_ROUTE_STEPS];
	const char *step_names[DC_BENCH_ROUTE_STEPS];
	int step, step_count;
	unsigned long heap_minimum_kb;
	/* the frames left out (dc_bench_route_cut): how many to come, how many
	there were, and the worst of them */
	int cut;
	unsigned long cut_frames;
	float cut_worst_ms;
	struct dc_bench_route_frame worst[DC_BENCH_ROUTE_VIEWS];
	int worst_count;
} route;

/* the notes (dc_bench_route_note): from the heap at the route's begin */
#define ROUTE_NOTES_SIZE 32768
static char *route_notes;
static int route_notes_length;

static void route_snapshot(void)
{
	memcpy(route.lines, bench.lines, sizeof(route.lines));
	route.audio = bench.totals[DC_BENCH_AUDIO];
	route.textures = bench.totals[DC_BENCH_TEXTURES];
	route.pvr_wait = bench.totals[DC_BENCH_PVR_WAIT];
	route.list_kb = bench.counts[DC_BENCH_LIST_KB];
	route.triangles = bench.counts[DC_BENCH_TRIANGLES];
	route.ticks = bench.ticks;
}

void dc_bench_route_begin(void)
{
	memset(&route, 0, sizeof(route));
	route.heap_minimum_kb = ~0UL;
	route.active = 1;
	route.step = -1;
	route_snapshot();
	if (!route_notes)
		route_notes = malloc(ROUTE_NOTES_SIZE);
	route_notes_length = 0;
	printf("route: begin at frame %lu\n", bench.frame);
}

void dc_bench_route_step(int step, const char *name)
{
	if (step < 0 || step >= DC_BENCH_ROUTE_STEPS)
		return;
	route.step = step;
	route.step_names[step] = name;
	/* (the report's names are one word each: bench.py splits its fields) */
	{
		static char names[DC_BENCH_ROUTE_STEPS][40];
		char *out = names[step];

		while (*name && out < names[step] + sizeof(names[step]) - 1)
		{
			*out++ = *name == ' ' ? '_' : *name;
			name++;
		}
		*out = 0;
		route.step_names[step] = names[step];
	}
	if (step + 1 > route.step_count)
		route.step_count = step + 1;
	dc_bench_route_note("route: step %d %s at frame %lu", step, route.step_names[step], bench.frame);
}

void dc_bench_route_note(const char *format, ...)
{
	va_list arguments;
	int room = ROUTE_NOTES_SIZE - route_notes_length, written;

	va_start(arguments, format);
	if (!route_notes || !route.active || room < 2)
	{
		/* (outside the measure, or no room: printed at once) */
		vprintf(format, arguments);
		printf("\n");
	}
	else
	{
		written = vsnprintf(route_notes + route_notes_length, room - 1, format, arguments);
		route_notes_length += written < room - 1 ? written : room - 2;
		route_notes[route_notes_length++] = '\n';
		route_notes[route_notes_length] = 0;
	}
	va_end(arguments);
}

void dc_bench_route_cut(int frames)
{
	route.cut = frames;
}

static void route_add(struct route_totals *totals, const struct dc_bench_route_frame *frame)
{
	int index;

	totals->frames++;
	totals->frame_ms += frame->frame_ms;
	totals->ticks += frame->ticks;
	for (index = 0; index < DC_BENCH_LINE_COUNT; index++)
		totals->lines[index] += frame->lines[index];
	for (index = 0; index < 3; index++)
		if (frame->frame_ms > route_limits[index])
			totals->over[index]++;
	if (frame->frame_ms > totals->worst_ms)
		totals->worst_ms = frame->frame_ms;
}

/* the frame into the worst views: it replaces a worse-off one near it, or
the least bad when none is near; the list kept worst first */
static void route_worst(struct dc_bench_route_frame *frame)
{
	int index, slot = -1;

	for (index = 0; index < route.worst_count; index++)
		if (frame->frame - route.worst[index].frame < DC_BENCH_ROUTE_APART)
		{
			if (frame->frame_ms <= route.worst[index].frame_ms)
				return;
			slot = index;
			break;
		}
	if (slot < 0)
	{
		if (route.worst_count < DC_BENCH_ROUTE_VIEWS)
			slot = route.worst_count++;
		else if (frame->frame_ms > route.worst[DC_BENCH_ROUTE_VIEWS - 1].frame_ms)
			slot = DC_BENCH_ROUTE_VIEWS - 1;
		else
			return;
	}
	halo_dc_route_view(&frame->view);
	route.worst[slot] = *frame;
	for (index = slot; index > 0 && route.worst[index].frame_ms > route.worst[index - 1].frame_ms; index--)
	{
		struct dc_bench_route_frame swap = route.worst[index];

		route.worst[index] = route.worst[index - 1];
		route.worst[index - 1] = swap;
	}
}

/* a frame of the route: its time (frame_us) and its lines since the last */
static void route_frame(unsigned long long now, unsigned long long frame_us)
{
	struct dc_bench_route_frame frame;
	int index;

	line_charge(now);
	memset(&frame, 0, sizeof(frame));
	frame.frame = bench.frame;
	frame.frame_ms = (float)frame_us / 1000.0f;
	frame.ticks = (float)(bench.ticks - route.ticks);
	for (index = 0; index < DC_BENCH_LINE_COUNT; index++)
		frame.lines[index] = (float)(bench.lines[index] - route.lines[index]) / 1000.0f;
	frame.lines[DC_BENCH_LINE_SOUND] += (float)(bench.totals[DC_BENCH_AUDIO] - route.audio) / 1000.0f;
	frame.textures_ms = (float)(bench.totals[DC_BENCH_TEXTURES] - route.textures) / 1000.0f;
	frame.pvr_wait_ms = (float)(bench.totals[DC_BENCH_PVR_WAIT] - route.pvr_wait) / 1000.0f;
	frame.list_kb = (float)(bench.counts[DC_BENCH_LIST_KB] - route.list_kb);
	frame.triangles = (float)(bench.counts[DC_BENCH_TRIANGLES] - route.triangles);
	route_snapshot();
	if (route.cut > 0)
	{
		route.cut--;
		route.cut_frames++;
		if (frame.frame_ms > route.cut_worst_ms)
			route.cut_worst_ms = frame.frame_ms;
		return;
	}
	route_add(&route.all, &frame);
	if (route.step >= 0)
		route_add(&route.steps[route.step], &frame);
	route_worst(&frame);
}

static double route_share(const struct route_totals *totals, int limit)
{
	return totals->frames ? 100.0 * (double)totals->over[limit] / (double)totals->frames : 0.0;
}

/* a frame's lines as the bench line names them (the tick per tick) */
static int route_lines_print(char *text, int size, double frames, double ticks, const double *lines)
{
	return snprintf(text, size, "tick_ms=%.2f ticks=%.2f prep_ms=%.2f structure_ms=%.2f objects_ms=%.2f "
		"effects_ms=%.2f hud_ms=%.2f sound_ms=%.2f present_ms=%.2f idle_ms=%.2f other_ms=%.2f",
		ticks > 0.0 ? lines[DC_BENCH_LINE_TICK] / ticks : 0.0, ticks / frames,
		lines[DC_BENCH_LINE_PREP] / frames, lines[DC_BENCH_LINE_STRUCTURE] / frames,
		lines[DC_BENCH_LINE_OBJECTS] / frames, lines[DC_BENCH_LINE_EFFECTS] / frames, lines[DC_BENCH_LINE_HUD] / frames,
		lines[DC_BENCH_LINE_SOUND] / frames, lines[DC_BENCH_LINE_PRESENT] / frames, lines[DC_BENCH_LINE_IDLE] / frames,
		lines[DC_BENCH_LINE_OTHER] / frames);
}

/* the view's facing as degrees: its heading (0 along +x, counterclockwise)
and its pitch */
static void route_angles(const float forward[3], int *yaw, int *pitch)
{
	*yaw = (int)(atan2f(forward[1], forward[0]) * 57.29578f + 360.5f) % 360;
	*pitch = (int)lroundf(asinf(forward[2] < -1.0f ? -1.0f : forward[2] > 1.0f ? 1.0f : forward[2]) * 57.29578f);
}

int dc_bench_route_state(void)
{
	return route.active ? 1 : route.ended ? 2 : 0;
}

int dc_bench_route_worst(int rank, struct dc_bench_route_frame *frame)
{
	if (rank < 0 || rank >= route.worst_count)
		return 0;
	*frame = route.worst[rank];
	return 1;
}

#ifdef HALO_DC_PERF_OVERLAY
static void route_qr(void);
#endif

#ifdef HALO_DC_PROBE_KINDS
static void kinds_route_report(void);
#endif
void dc_bench_route_end(void)
{
#ifdef HALO_DC_PROBE_KINDS
	kinds_route_report(); /* (phase G2's probe) */
#endif
	char text[512];
	double lines[DC_BENCH_LINE_COUNT];
	int index, step, length;

	if (!route.active)
		return;
	route.active = 0;
	route.ended = 1;
	if (route_notes_length)
		printf("%s", route_notes);
	if (!route.all.frames)
		return;
	length = snprintf(text, sizeof(text), "route: summary frames=%lu frame_ms=%.2f worst_ms=%.1f over33=%.1f "
		"over50=%.1f over66=%.1f ", route.all.frames, route.all.frame_ms / route.all.frames, route.all.worst_ms,
		route_share(&route.all, 0), route_share(&route.all, 1), route_share(&route.all, 2));
	length += route_lines_print(text + length, sizeof(text) - length, (double)route.all.frames, route.all.ticks,
		route.all.lines);
	snprintf(text + length, sizeof(text) - length, " heap_min_kb=%lu vram_free_kb=%lu cut_frames=%lu cut_worst_ms=%.1f",
		route.heap_minimum_kb, (dc_pvr_texture_memory_available() / 1024), route.cut_frames, route.cut_worst_ms);
	printf("%s\n", text);
	for (step = 0; step < route.step_count; step++)
	{
		const struct route_totals *totals = &route.steps[step];

		if (!totals->frames)
			continue;
		length = snprintf(text, sizeof(text), "route: step=%d name=%s frames=%lu frame_ms=%.2f worst_ms=%.1f "
			"over33=%.1f over50=%.1f over66=%.1f ", step, route.step_names[step] ? route.step_names[step] : "-",
			totals->frames, totals->frame_ms / totals->frames, totals->worst_ms, route_share(totals, 0),
			route_share(totals, 1), route_share(totals, 2));
		route_lines_print(text + length, sizeof(text) - length, (double)totals->frames, totals->ticks, totals->lines);
		printf("%s\n", text);
	}
	for (index = 0; index < route.worst_count; index++)
	{
		const struct dc_bench_route_frame *frame = &route.worst[index];
		const struct dc_bench_view *view = &frame->view;
		int line, yaw, pitch;

		for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
			lines[line] = frame->lines[line];
		route_angles(view->forward, &yaw, &pitch);
		length = snprintf(text, sizeof(text), "route: worst=%d frame=%lu game_time=%ld step=%d frame_ms=%.1f "
			"camera=%.2f,%.2f,%.2f facing=%.3f,%.3f,%.3f yaw=%d pitch=%d vehicle=%d ", index + 1, frame->frame,
			view->game_time, view->step, frame->frame_ms, view->camera[0], view->camera[1], view->camera[2],
			view->forward[0], view->forward[1], view->forward[2], yaw, pitch, view->vehicle != -1);
		length += route_lines_print(text + length, sizeof(text) - length, 1.0, frame->ticks, lines);
		snprintf(text + length, sizeof(text) - length, " list_kb=%.0f triangles=%.0f textures_ms=%.1f pvr_wait_ms=%.1f",
			frame->list_kb, frame->triangles, frame->textures_ms, frame->pvr_wait_ms);
		printf("%s\n", text);
	}
	printf("route: end at frame %lu\n", bench.frame);
#ifdef HALO_DC_PERF_OVERLAY
	route_qr();
#endif
#ifdef HALO_DC_DCLOAD_CONSOLE
	halo_dc_dcload_finish();
#endif
}
#else
/* port: a release build (build.py --release-cut, phase REL) has no playthrough route to measure: its state, its 6 KB of
sums and its 3 KB of code and strings are left out, and the calls the game test and the texture note make do nothing */
void dc_bench_route_begin(void) {}
void dc_bench_route_step(int step, const char *name) {}
void dc_bench_route_note(const char *format, ...) {}
void dc_bench_route_cut(int frames) {}
void dc_bench_route_end(void) {}
int dc_bench_route_state(void) { return 0; }
int dc_bench_route_worst(int rank, struct dc_bench_route_frame *frame) { return 0; }
#endif

#ifdef HALO_DC_PROBE_KINDS
/* ---------- G2's kinds (dc_bench.h): the frame's time and counts by the kind of object working */

int dc_kind_current = DC_KIND_NONE;
struct kinds_sums
{
	unsigned long long us[DC_KIND_COUNT][DC_BENCH_LINE_COUNT];
	unsigned long long counts[DC_KIND_COUNT][3]; /* vertices, triangles, draws */
	unsigned long long views[DC_KIND_COUNT];
	unsigned long long changes, frames;
};
/* the interval's; the route's (the intervals that ended while a route ran: a stress path's window) */
static struct kinds_sums kinds, kinds_route;
static unsigned long long kinds_seen[3];
static const int kinds_count_index[3] = { DC_BENCH_VERTICES, DC_BENCH_TRIANGLES, DC_BENCH_DRAW_CALLS };

void dc_kinds_slot_charge(int slot, int line, unsigned long long us); /* (dc_kinds_probe.c) */
int dc_kind_slot = -1; /* (the definition working: its slot in dc_kinds_probe.c's table; -1 none) */

static void kinds_charge(unsigned long long elapsed)
{
	int index;

	kinds.us[dc_kind_current][bench.line] += elapsed;
	if (dc_kind_slot >= 0)
		dc_kinds_slot_charge(dc_kind_slot, bench.line, elapsed);
	for (index = 0; index < 3; index++)
	{
		unsigned long long now = bench.counts[kinds_count_index[index]];

		if (now >= kinds_seen[index])
			kinds.counts[dc_kind_current][index] += now - kinds_seen[index];
		kinds_seen[index] = now;
	}
}

static void line_charge(unsigned long long now);

/* the kind and definition working from now (the time so far charged to the ones before); returns them, for
dc_kind_leave */
int dc_kind_switch(int kind, int slot)
{
	int previous = dc_kind_current | ((dc_kind_slot + 1) << 5);

	if (kind == dc_kind_current && slot == dc_kind_slot)
		return previous;
	line_charge(timer_us_gettime64());
	dc_kind_current = kind;
	dc_kind_slot = slot;
	kinds.changes++;
	return previous;
}

int dc_kind_enter(int kind)
{
	return dc_kind_switch(kind, -1);
}

void dc_kind_leave(int previous)
{
	if (previous < 0)
		return;
	dc_kind_switch(previous & 31, (previous >> 5) - 1);
}

void dc_kind_view(int kind)
{
	kinds.views[kind]++;
}

static void kinds_print(const char *head, const struct kinds_sums *sums)
{
	static const char *const names[DC_KIND_COUNT] = {
		"none", "shared", "first_person", "biped", "body", "weapon_held", "weapon_floor", "flag", "equipment",
		"projectile", "vehicle", "scenery_merged", "scenery_still", "scenery_animated", "machine", "control",
		"fixture", "other", "occlusion_scenery", "occlusion_items", "occlusion_units", "occlusion_other",
#ifdef HALO_DC_PROBE_N144
		"fp_pose", "fp_arms", "fp_weapon", "r_fp_arms", "r_fp_weapon", "r_biped", "r_held", "t_biped",
#endif
#ifdef HALO_DC_PROBE_N166
		"p_effect_birth", "p_decal_birth", "p_effects_tick", "p_frame_effects", "p_lights", "p_damage", "p_death",
		"p_respawn", "body_relax", "body_own",
#endif
	};
	double n = sums->frames ? (double)sums->frames : 1.0;
	int kind;

	for (kind = 0; kind < DC_KIND_COUNT; kind++)
	{
		if (!sums->views[kind] && !sums->us[kind][DC_BENCH_LINE_OBJECTS] && !sums->us[kind][DC_BENCH_LINE_TICK] &&
			!sums->us[kind][DC_BENCH_LINE_PREP] && !sums->us[kind][DC_BENCH_LINE_EFFECTS])
			continue;
		printf("%s: frame=%lu kind=%s views=%.2f tick_us=%.0f prep_us=%.0f structure_us=%.0f objects_us=%.0f "
			"effects_us=%.0f hud_us=%.0f other_us=%.0f vertices=%.0f triangles=%.0f draws=%.1f\n", head, bench.frame,
			names[kind], (double)sums->views[kind] / n, (double)sums->us[kind][DC_BENCH_LINE_TICK] / n,
			(double)sums->us[kind][DC_BENCH_LINE_PREP] / n, (double)sums->us[kind][DC_BENCH_LINE_STRUCTURE] / n,
			(double)sums->us[kind][DC_BENCH_LINE_OBJECTS] / n, (double)sums->us[kind][DC_BENCH_LINE_EFFECTS] / n,
			(double)sums->us[kind][DC_BENCH_LINE_HUD] / n, (double)sums->us[kind][DC_BENCH_LINE_OTHER] / n,
			(double)sums->counts[kind][0] / n, (double)sums->counts[kind][1] / n, (double)sums->counts[kind][2] / n);
	}
	printf("%s: frame=%lu changes=%.0f frames=%llu\n", head, bench.frame, (double)sums->changes / n, sums->frames);
}

/* the interval's sums: into the route's while one runs; printed (but in a headless build: over dcload-ip a printf
holds its frame), then cleared */
void dc_kinds_report(unsigned long frames)
{
	void dc_kinds_looks_report(unsigned long frame, unsigned long frames, int print); /* (dc_kinds_probe.c) */
	static unsigned long reports;
	int printing = 1;
	unsigned long long *from = (unsigned long long *)&kinds, *to = (unsigned long long *)&kinds_route;
	unsigned long index;

#ifdef HALO_DC_PERF_HEADLESS
	printing = 0;
#endif
	kinds.frames = frames;
	if (frames && (dc_bench_route_state() == 1 || (!printing && dc_bench_route_state() == 0 && reports >= 3)))
		for (index = 0; index < sizeof(kinds) / sizeof(unsigned long long); index++)
			to[index] += from[index];
	if (frames && printing)
		kinds_print("kinds", &kinds);
	/* (a headless run with no route, a spawn: its sums from the fourth interval, printed every eighth as the route's
	are) */
	if (frames && !printing && dc_bench_route_state() == 0 && reports >= 3 && (reports - 3) % 8 == 7)
	{
		void dc_kinds_looks_route(unsigned long frame, unsigned long long frames);
		struct kinds_sums held = kinds_route;

		kinds_print("kinds-route", &held);
		dc_kinds_looks_route_peek(bench.frame, held.frames);
	}
	if (frames)
	{
		dc_kinds_looks_report(bench.frame, frames, printing);
		if (++reports == 3)
			dc_kinds_census();
	}
	memset(&kinds, 0, sizeof(kinds));
	memset(kinds_seen, 0, sizeof(kinds_seen));
}

/* the route's: at its end */
static void kinds_route_report(void)
{
	void dc_kinds_looks_route(unsigned long frame, unsigned long long frames); /* (dc_kinds_probe.c) */

	kinds_print("kinds-route", &kinds_route);
	dc_kinds_looks_route(bench.frame, kinds_route.frames);
	memset(&kinds_route, 0, sizeof(kinds_route));
}
#endif

/* what passed since the last boundary, less the sound thread's share of it,
to the current line */
static void line_charge(unsigned long long now)
{
	unsigned long sound = sound_thread_us;
	unsigned long stolen = sound - bench.sound_seen;
	unsigned long long elapsed = now - bench.line_since;

	/* (a sound thread's run that began before this interval is in it only
	in part: the rest comes out of the next) */
	if (stolen > elapsed)
	{
		bench.sound_seen = sound - (unsigned long)(stolen - elapsed);
		elapsed = 0;
	}
	else
	{
		bench.sound_seen = sound;
		elapsed -= stolen;
	}
	bench.lines[bench.line] += elapsed;
#ifdef HALO_DC_PROBE_KINDS
	kinds_charge(elapsed);
#endif
	bench.line_since = now;
	bench.clock_reads++;
#ifdef HALO_DC_STALLS
	stall_charge(bench.line);
#endif
}

/* (dsound_sdl.c: the sound's packets played out completed, at each change
of line, spread through the frame) */
void dsound_sdl_complete_finished(void) __attribute__((weak));

#if defined(HALO_DC_BENCH_CLOCK) || defined(HALO_DC_SW4_AB)
/* port: phase N134's CK (build.py --bench-clock): a line change reads the time by one TMU2 register read, not KOS's
timer_us_gettime64 (four register reads, 100 ns each on the console, and its 64-bit microseconds: 640 ns a call,
shzbench2). The clock takes KOS's time once a frame, at its first line change (bench.frame moved), and counts TMU2's
ticks from there: TMU2 counts down from TCOR2 and reloads at zero each second (KOS's seconds), so a reading above the
last is a reload. Ticks are microseconds by a 32.32 fraction taken from TCOR2. A gap over a second between two line
changes inside one frame loses its whole seconds to the lines (the frame's own time, KOS's, keeps them). Only the game
thread's line changes read it (the line timing is the game thread's) */
#define TMU2_TCOR (*(volatile uint32_t *)0xffd80020)
#define TMU2_TCNT (*(volatile uint32_t *)0xffd80024)
static struct
{
	unsigned long frame;      /* the frame the clock last took KOS's time in, + 1 (0: never) */
	unsigned long long base;  /* KOS's microseconds then */
	uint32_t last;            /* TMU2's count at the last reading */
	uint32_t ticks;           /* its ticks since */
	uint32_t period;          /* TCOR2 + 1: its ticks a second */
	uint32_t scale;           /* 2^32 microseconds a tick */
} bench_clock;

static inline unsigned long long bench_clock_now(void)
{
	uint32_t count;

#ifdef HALO_DC_SW4_AB
	if (!DC_AB4(DC_AB4_BENCH_CLOCK))
	{
		bench_clock.frame = 0;
		return timer_us_gettime64();
	}
#endif
	if (bench_clock.frame != bench.frame + 1)
	{
		if (!bench_clock.period)
		{
			bench_clock.period = TMU2_TCOR + 1;
			bench_clock.scale = (uint32_t)((1000000ULL << 32) / bench_clock.period);
		}
		bench_clock.base = timer_us_gettime64();
		bench_clock.last = TMU2_TCNT;
		bench_clock.ticks = 0;
		bench_clock.frame = bench.frame + 1;
		return bench_clock.base;
	}
	count = TMU2_TCNT;
	bench_clock.ticks += count <= bench_clock.last ? bench_clock.last - count
		: bench_clock.last + bench_clock.period - count;
	bench_clock.last = count;
	return bench_clock.base + (unsigned long)(((unsigned long long)bench_clock.ticks * bench_clock.scale) >> 32);
}
#define LINE_CLOCK() bench_clock_now()
#else
#define LINE_CLOCK() timer_us_gettime64()
#endif

int dc_bench_line_enter(int line)
{
	int previous = bench.line;

	if (dsound_sdl_complete_finished)
		dsound_sdl_complete_finished();
	line_charge(LINE_CLOCK());
	bench.line = line;
	return previous;
}

void dc_bench_line_leave(int previous)
{
	if (previous < 0)
		return;
	line_charge(LINE_CLOCK());
	bench.line = previous;
}

/* the line the game thread is in (dc_sample_profile.c's samples) */
int dc_bench_current_line(void)
{
	return bench.line;
}

int dc_bench_line_claim(int from, int line)
{
	return bench.line == from ? dc_bench_line_enter(line) : -1;
}

#ifdef HALO_DC_DCLOAD_CONSOLE
/* port: dc_dcload_guard.c's progress counters (--dcload-console) */
volatile unsigned long halo_dc_ticks_total;
volatile int halo_dc_ticks_frozen; /* (--dcload-hang-test's tick kind) */

int halo_dc_bench_phase(void)
{
	return bench.line;
}
#endif

void dc_bench_tick(void)
{
	bench.ticks++;
#ifdef HALO_DC_DCLOAD_CONSOLE
	if (!halo_dc_ticks_frozen)
		halo_dc_ticks_total++;
#endif
}

/* what a boundary costs: a thousand, timed (once, at the first frame) */
static void clock_calibrate(void)
{
	unsigned long long start = timer_us_gettime64();
	int index;

	for (index = 0; index < 1000; index++)
		dc_bench_line_leave(bench.line);
	bench.clock_ns = (unsigned long)(timer_us_gettime64() - start);
	printf("halo: bench: a line boundary costs %lu ns\n", bench.clock_ns);
}

unsigned long long dc_bench_now(void)
{
	return timer_us_gettime64();
}

void dc_bench_begin(int timer)
{
	bench.started[timer] = timer_us_gettime64();
	bench.clock_reads++;
}

void dc_bench_end(int timer)
{
	unsigned long long elapsed = timer_us_gettime64() - bench.started[timer];

	bench.totals[timer] += elapsed;
	if (timer == DC_BENCH_AUDIO)
		sound_thread_us += (unsigned long)elapsed;
	bench.clock_reads++;
}

void dc_bench_leave_out(int timer, unsigned long microseconds)
{
	bench.started[timer] += microseconds;
}

void dc_bench_add(int count, unsigned long amount)
{
	bench.counts[count] += amount;
#ifdef HALO_DC_PROBE_BANDS
	if (count == DC_BENCH_VERTICES)
		dc_bench_band_vertices(amount);
#endif
#ifdef HALO_DC_VERTEX_AUDIT
	if (count == DC_BENCH_VERTICES)
		dc_audit_vertices += amount;
#endif
}

#ifdef HALO_DC_VERTEX_AUDIT
/* ---------- the cycles-per-vertex audit (build.py --vertex-audit, dc_bench.h)

From frame AUDIT_START, AUDIT_FRAMES frames of each path's draws: its
cycles (the CPU's counter, 5 ns a cycle at 200 MHz: perf_cntr_timer_ns),
the vertices it transformed and the TA vertices it sent. The sound
thread's time when it interrupts a draw is in the draw's (about 2% of
the frame). At the end, "audit: path=..." a path, "audit: done", and the
QR code C1: "C1 s=SCENE c=COMMIT n=FRAMES KEY=us,vertices,ta_vertices,
draws ..." each a frame (bench.py's hardware_audit_report) */
#include <dc/perfctr.h>

#define AUDIT_START (4 * DC_BENCH_INTERVAL)
#define AUDIT_FRAMES (10 * DC_BENCH_INTERVAL)
unsigned long dc_audit_vertices, dc_audit_ta_vertices;
static const char *const audit_names[DC_AUDIT_PATH_COUNT] =
{
	"structure", "model", "skinned", "first_person", "transparent", "effects", "transparent_setup",
	"transparent_emit", "structure_vertices", "structure_walk", "structure_emit", "setup_structure", "setup_model",
	"setup_skinned", "setup_first_person", "setup_textures", "setup_begin", "pass_state", "pass_cost", "pass_cache", "pass_header",
};
static const char *const audit_keys[DC_AUDIT_PATH_COUNT] =
	{ "st", "m", "sk", "fp", "tr", "fx", "ts", "te", "sv", "sw", "se", "us", "um", "uk", "uf", "ux", "ub", "ps", "pc", "pw", "ph" };
static struct
{
	unsigned long long ns[DC_AUDIT_PATH_COUNT], draws[DC_AUDIT_PATH_COUNT];
	unsigned long long vertices[DC_AUDIT_PATH_COUNT], ta_vertices[DC_AUDIT_PATH_COUNT];
	int done;
} audit;

#ifdef HALO_DC_STALLS
/* ---------- the stall breakdown (build.py --stalls, with --ab and --vertex-audit)

The SH-4's two performance counters (PMCR, KOS's dc/perfctr.h), set to
one pair of events a window of the A/B run (stall_pairs), read at each
bench line's boundary (line_charge) and around each audited draw
(dc_audit_end): each line's and each vertex path's counts a frame, so the
console says where its cycles go: instructions and their pairing, and the
cycles the pipeline froze for the data cache, the instruction cache, a
register, the FPU or a branch. The counters count the whole CPU: the
sound thread's time (about 2% of a frame) is in the line it interrupts.
PRFC0 is KOS's nanosecond clock otherwise: during the run
perf_cntr_timer_ns falls back to the timer (80 ns). After the last window,
"stall:" lines and six QR pages (S1), one a window */
static const struct
{
	const char *name0, *name1;
	perf_cntr_event_t event0, event1;
} stall_pairs[] =
{
	{ "cycles", "instructions", PMCR_ELAPSED_TIME_MODE, PMCR_INSTRUCTION_ISSUED_MODE },
	{ "dual", "fpu", PMCR_PARALLEL_INSTRUCTION_ISSUED_MODE, PMCR_FPU_INSTRUCTION_ISSUED_MODE },
	{ "dcache_stall", "icache_stall", PMCR_PIPELINE_FREEZE_BY_DCACHE_MISS_MODE,
		PMCR_PIPELINE_FREEZE_BY_ICACHE_MISS_MODE },
	{ "register_stall", "fpu_stall", PMCR_PIPELINE_FREEZE_BY_CPU_REGISTER_MODE, PMCR_PIPELINE_FREEZE_BY_FPU_MODE },
	{ "dcache_misses", "icache_misses", PMCR_OPERAND_CACHE_READ_MISS_MODE, PMCR_INSTRUCTION_CACHE_MISS_MODE },
	{ "branch_stall", "utlb_misses", PMCR_PIPELINE_FREEZE_BY_BRANCH_MODE, PMCR_UTLB_MISS_MODE },
};
#define STALL_WINDOWS ((int)(sizeof(stall_pairs) / sizeof(stall_pairs[0])))
static const char *const stall_line_keys[DC_BENCH_LINE_COUNT] = { "x", "t", "p", "st", "o", "e", "h", "so", "pr", "id" };
static const char *const stall_line_names[DC_BENCH_LINE_COUNT] =
{
	"other", "tick", "prep", "structure", "objects", "effects", "hud", "sound", "present", "idle",
};
static const char *const stall_path_keys[DC_AUDIT_PATH_COUNT] =
	{ "st", "m", "sk", "fp", "tr", "fx", "ts", "te", "sv", "sw", "se", "us", "um", "uk", "uf", "ux", "ub", "ps", "pc", "pw", "ph" };
static struct
{
	int window; /* (-1 before the first) */
	unsigned long long last[2];
	unsigned long long lines[DC_BENCH_LINE_COUNT][2];
	unsigned long long paths[DC_AUDIT_PATH_COUNT][2], path_vertices[DC_AUDIT_PATH_COUNT];
	/* (a frame's, each window's) */
	float line_counts[6][DC_BENCH_LINE_COUNT][2], path_counts[6][DC_AUDIT_PATH_COUNT][2];
	float vertices[6][DC_AUDIT_PATH_COUNT];
	unsigned long frames[6];
} stall = { -1 };

static void stall_charge(int line)
{
	unsigned long long now[2];

	if (stall.window < 0)
		return;
	now[0] = perf_cntr_count(PRFC0);
	now[1] = perf_cntr_count(PRFC1);
	stall.lines[line][0] += now[0] - stall.last[0];
	stall.lines[line][1] += now[1] - stall.last[1];
	stall.last[0] = now[0];
	stall.last[1] = now[1];
}

static void stall_path(int path, struct dc_audit_mark const *mark)
{
	if (stall.window < 0)
		return;
	stall.paths[path][0] += perf_cntr_count(PRFC0) - mark->events[0];
	stall.paths[path][1] += perf_cntr_count(PRFC1) - mark->events[1];
	stall.path_vertices[path] += dc_audit_vertices - mark->vertices;
}

#ifdef HALO_DC_PATH_SPLIT
/* ---------- port: the opaque paths' split (build.py --path-split, dc_bench.h;
phase N14)

The stall breakdown's two counters, in each window, charged to the part of
an opaque path's draw that is running (dc_split_to, at each part's start:
dc_xbox_native.c, dc_pvr.c), by path: structure, model, skinned and first
person (DC_AUDIT_STRUCTURE to DC_AUDIT_FIRST_PERSON). The parts of a draw
add up to its path's count in the stall breakdown; BEGIN is the model's
begin, outside its draws. At the end, "split:" lines and six QR pages
(S2) in place of the stall breakdown's: the windows of cycles and
instructions, cache stalls and cache misses, two pages each */
#define SPLIT_PATHS (DC_AUDIT_FIRST_PERSON + 1)
static struct
{
	int path, part, near, depth; /* (path -1: no opaque draw open) */
	/* (Flycast, whose counters count nothing: window 0's cycles from the
	TMU's clock, 80 ns a tick, which the charges' sums telescope over) */
	int clock;
	unsigned long long last[2];
	unsigned long long parts[SPLIT_PATHS][DC_SPLIT_COUNT][2];
	unsigned long near_vertices[SPLIT_PATHS];
	/* (a frame's, each window's) */
	float counts[6][SPLIT_PATHS][DC_SPLIT_COUNT][2];
	float near_counts[6][SPLIT_PATHS];
} split = { -1 };
static const char *const split_part_names[DC_SPLIT_COUNT] = { "loop", "meshlet", "draw", "near", "rest", "begin" };

void dc_split_events(unsigned long long events[2])
{
	events[0] = split.clock ? timer_ns_gettime64() / 5 : perf_cntr_count(PRFC0);
	events[1] = perf_cntr_count(PRFC1);
}

/* the counts since the last charge to the part running */
static inline void split_charge(void)
{
	unsigned long long now[2];

	dc_split_events(now);
	split.parts[split.path][split.part][0] += now[0] - split.last[0];
	split.parts[split.path][split.part][1] += now[1] - split.last[1];
	split.last[0] = now[0];
	split.last[1] = now[1];
}

void dc_split_begin(int path)
{
	/* (a draw within an opaque draw is the outer one's) */
	if (split.path >= 0)
	{
		split.depth++;
		return;
	}
	if (stall.window < 0 || path >= SPLIT_PATHS)
		return;
	/* (the window's counter has run a frame by the first draw) */
	split.clock = stall.window == 0 && perf_cntr_count(PRFC0) == 0;
	split.path = path;
	split.part = DC_SPLIT_REST;
	split.near = 0;
	split.depth = 0;
	dc_split_events(split.last);
}

void dc_split_end(void)
{
	if (split.path < 0)
		return;
	if (split.depth)
	{
		split.depth--;
		return;
	}
	split_charge();
	split.path = -1;
}

int dc_split_to(int part)
{
	int left = split.part;

	if (split.path < 0 || split.near)
		return split.path < 0 ? part : DC_SPLIT_NEAR;
	if (part != left)
	{
		split_charge();
		split.part = part;
	}
	return left;
}

void dc_split_meshlet_start(struct dc_split_mark *mark)
{
	if (split.path < 0)
		return;
	split_charge();
	split.near = 0;
	split.part = DC_SPLIT_MESHLET;
	memcpy(mark->parts, split.parts[split.path], sizeof(mark->parts));
}

/* the meshlet's counts since its start moved to NEAR, and NEAR its part to
its end (the next meshlet's start, or dc_split_meshlets_end) */
void dc_split_near(struct dc_split_mark const *mark, unsigned long vertices)
{
	unsigned long long (*parts)[2];
	int part, k;

	if (split.path < 0 || split.near)
		return;
	split_charge();
	parts = split.parts[split.path];
	for (part = 0; part < DC_SPLIT_COUNT; part++)
	{
		if (part == DC_SPLIT_NEAR)
			continue;
		for (k = 0; k < 2; k++)
		{
			unsigned long long moved = parts[part][k] - mark->parts[part][k];

			parts[part][k] -= moved;
			parts[DC_SPLIT_NEAR][k] += moved;
		}
	}
	split.near_vertices[split.path] += vertices;
	split.part = DC_SPLIT_NEAR;
	split.near = 1;
}

void dc_split_meshlets_end(int part)
{
	if (split.path < 0)
		return;
	split.near = 0;
	dc_split_to(part);
}

void dc_split_model_begin(unsigned long long const events[2], int path)
{
	unsigned long long now[2];

	if (stall.window < 0 || path >= SPLIT_PATHS)
		return;
	dc_split_events(now);
	split.parts[path][DC_SPLIT_BEGIN][0] += now[0] - events[0];
	split.parts[path][DC_SPLIT_BEGIN][1] += now[1] - events[1];
}
#endif

/* a window's counters set to its pair and cleared */
static void stall_begin(int window)
{
	perf_cntr_stop(PRFC0);
	perf_cntr_stop(PRFC1);
	perf_cntr_clear(PRFC0);
	perf_cntr_clear(PRFC1);
	perf_cntr_start(PRFC0, stall_pairs[window].event0, PMCR_COUNT_CPU_CYCLES);
	perf_cntr_start(PRFC1, stall_pairs[window].event1, PMCR_COUNT_CPU_CYCLES);
	memset(stall.lines, 0, sizeof(stall.lines));
	memset(stall.paths, 0, sizeof(stall.paths));
	memset(stall.path_vertices, 0, sizeof(stall.path_vertices));
#ifdef HALO_DC_PATH_SPLIT
	memset(split.parts, 0, sizeof(split.parts));
	memset(split.near_vertices, 0, sizeof(split.near_vertices));
#endif
	stall.last[0] = perf_cntr_count(PRFC0);
	stall.last[1] = perf_cntr_count(PRFC1);
	stall.window = window;
}

/* its counts a frame kept, and said */
static void stall_end(unsigned long frames)
{
	int window = stall.window, line, path, k;
	double n = (double)frames;

	if (window < 0)
		return;
	stall_charge(bench.line);
	stall.frames[window] = frames;
	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
		for (k = 0; k < 2; k++)
			stall.line_counts[window][line][k] = (float)((double)stall.lines[line][k] / n);
	for (path = 0; path < DC_AUDIT_PATH_COUNT; path++)
	{
		for (k = 0; k < 2; k++)
			stall.path_counts[window][path][k] = (float)((double)stall.paths[path][k] / n);
		stall.vertices[window][path] = (float)((double)stall.path_vertices[path] / n);
	}
	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
		printf("stall: window=%d %s=%.0f %s=%.0f line=%s\n", window, stall_pairs[window].name0,
			stall.line_counts[window][line][0], stall_pairs[window].name1, stall.line_counts[window][line][1],
			stall_line_names[line]);
	for (path = 0; path < DC_AUDIT_PATH_COUNT; path++)
		printf("stall: window=%d %s=%.0f %s=%.0f path=%s vertices=%.0f\n", window, stall_pairs[window].name0,
			stall.path_counts[window][path][0], stall_pairs[window].name1, stall.path_counts[window][path][1],
			audit_names[path], stall.vertices[window][path]);
#ifdef HALO_DC_PATH_SPLIT
	for (path = 0; path < SPLIT_PATHS; path++)
	{
		int part;

		for (part = 0; part < DC_SPLIT_COUNT; part++)
		{
			for (k = 0; k < 2; k++)
				split.counts[window][path][part][k] = (float)((double)split.parts[path][part][k] / n);
			printf("split: window=%d %s=%.0f %s=%.0f path=%s part=%s\n", window, stall_pairs[window].name0,
				split.counts[window][path][part][0], stall_pairs[window].name1, split.counts[window][path][part][1],
				audit_names[path], split_part_names[part]);
		}
		split.near_counts[window][path] = (float)((double)split.near_vertices[path] / n);
		printf("split: window=%d path=%s vertices=%.0f near_vertices=%.0f\n", window, audit_names[path],
			stall.vertices[window][path], split.near_counts[window][path]);
	}
#endif
	stall.window = -1;
}

#ifdef HALO_DC_PERF_OVERLAY
void halo_dc_perf_overlay_qr_pages(const char *const *texts, int count); /* dc_perf_overlay.c */

/* the six pages (S1): each window's counts a frame, in thousands, by line
(L=key:event0,event1) and by path (P=), and its paths' vertices a frame
(V=): bench.py's hardware_stall_report */
static void __attribute__((unused)) stall_pages(void)
{
	static char texts[6][DC_QR_TEXT_SIZE];
	const char *pages[6];
	int window, line, path, length, last, kernel_stages = 0;

	/* (the floor kernels' build: their stages counted in some window) */
	for (window = 0; window < STALL_WINDOWS; window++)
	{
		for (path = DC_AUDIT_STRUCTURE_VERTICES; path < DC_AUDIT_PATH_COUNT; path++)
			kernel_stages |= stall.path_counts[window][path][0] != 0.0f || stall.path_counts[window][path][1] != 0.0f;
	}

	for (window = 0; window < STALL_WINDOWS; window++)
	{
		char *text = texts[window];

		length = snprintf(text, DC_QR_TEXT_SIZE, "S1 s=%s c=%s w=%d n=%lu e=%x,%x L=", halo_dc_build_scene,
			halo_dc_build_commit, window, stall.frames[window], (unsigned)stall_pairs[window].event0,
			(unsigned)stall_pairs[window].event1);
		for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
			length += snprintf(text + length, DC_QR_TEXT_SIZE - length, "%s%s:%.0f,%.0f", line ? "/" : "",
				stall_line_keys[line], stall.line_counts[window][line][0] / 1000.0f,
				stall.line_counts[window][line][1] / 1000.0f);
		length += snprintf(text + length, DC_QR_TEXT_SIZE - length, " P=");
		/* (whole thousands: a page of eight paths fits a code, the most it
		holds. The floor kernels' stages, in their build, take the
		transparent path's stages' place) */
		for (path = 0; path < DC_AUDIT_PATH_COUNT; path++)
		{
#ifdef HALO_DC_STALLS_STRUCTURE
			/* (build.py --stalls-structure, phase N67: the structure and its
			stages alone, eight paths, the most a code holds: the transform,
			walk, emission, the draw's set-up, each pass's set-up, detail keys
			and list end) */
			if (path != DC_AUDIT_STRUCTURE && path != DC_AUDIT_STRUCTURE_VERTICES &&
				path != DC_AUDIT_STRUCTURE_WALK && path != DC_AUDIT_STRUCTURE_EMIT &&
				path != DC_AUDIT_SETUP_STRUCTURE && path != DC_AUDIT_PASS_STATE && path != DC_AUDIT_PASS_COST &&
				path != DC_AUDIT_PASS_CACHE)
			{
				continue;
			}
#else
			if (path == DC_AUDIT_TRANSPARENT_SETUP && kernel_stages)
				path = DC_AUDIT_STRUCTURE_VERTICES;
			else if (path == DC_AUDIT_STRUCTURE_VERTICES && !kernel_stages)
				break;
#endif
			length += snprintf(text + length, DC_QR_TEXT_SIZE - length, "%s%s:%.0f,%.0f", path ? "/" : "",
				stall_path_keys[path], stall.path_counts[window][path][0] / 1000.0f,
				stall.path_counts[window][path][1] / 1000.0f);
		}
		/* (the paths' vertices to the last that has any) */
		length += snprintf(text + length, DC_QR_TEXT_SIZE - length, " V=");
		for (last = DC_AUDIT_STRUCTURE_VERTICES; last > 1 && !stall.vertices[window][last - 1]; last--)
			;
		for (path = 0; path < last; path++)
		pages[window] = text;
	}
	deferred.qr_due = 0;
	halo_dc_perf_overlay_qr_pages(pages, STALL_WINDOWS);
}

#ifdef HALO_DC_PATH_SPLIT
/* the split's six pages (S2), in place of the stall breakdown's: the
windows of cycles and instructions (0), cache stalls (2) and cache misses
(4), two pages each, the structure and the first person on the first
(with the structure and objects lines: L=), the skinned and the models
on the second. Each path's parts' counts a frame in thousands, in
dc_bench.h's order, loop to begin ("st=a,b/a,b/..."), and its vertices
and its near meshlets' (V=key:vertices,near): bench.py's
hardware_split_report */
static void split_pages(void)
{
	static char texts[6][DC_QR_TEXT_SIZE];
	static const int windows[3] = { 0, 2, 4 };
	static const int page_paths[2][2] =
		{ { DC_AUDIT_STRUCTURE, DC_AUDIT_FIRST_PERSON }, { DC_AUDIT_SKINNED, DC_AUDIT_MODEL } };
	const char *pages[6];
	int page;

	for (page = 0; page < 6; page++)
	{
		int window = windows[page / 2], half = page % 2, k, part, length;
		char *text = texts[page];

		length = snprintf(text, DC_QR_TEXT_SIZE, "S2 s=%s c=%s w=%d n=%lu e=%x,%x", halo_dc_build_scene,
			halo_dc_build_commit, window, stall.frames[window], (unsigned)stall_pairs[window].event0,
			(unsigned)stall_pairs[window].event1);
		if (!half)
			length += snprintf(text + length, DC_QR_TEXT_SIZE - length, " L=st:%.0f,%.0f/o:%.0f,%.0f",
				stall.line_counts[window][DC_BENCH_LINE_STRUCTURE][0] / 1000.0f,
				stall.line_counts[window][DC_BENCH_LINE_STRUCTURE][1] / 1000.0f,
				stall.line_counts[window][DC_BENCH_LINE_OBJECTS][0] / 1000.0f,
				stall.line_counts[window][DC_BENCH_LINE_OBJECTS][1] / 1000.0f);
		for (k = 0; k < 2; k++)
		{
			int path = page_paths[half][k];

			length += snprintf(text + length, DC_QR_TEXT_SIZE - length, " %s=", stall_path_keys[path]);
			for (part = 0; part < DC_SPLIT_COUNT; part++)
				length += snprintf(text + length, DC_QR_TEXT_SIZE - length, "%s%.0f,%.0f", part ? "/" : "",
					split.counts[window][path][part][0] / 1000.0f, split.counts[window][path][part][1] / 1000.0f);
		}
		length += snprintf(text + length, DC_QR_TEXT_SIZE - length, " V=%s:%.0f,%.0f/%s:%.0f,%.0f",
			stall_path_keys[page_paths[half][0]], stall.vertices[window][page_paths[half][0]],
			split.near_counts[window][page_paths[half][0]], stall_path_keys[page_paths[half][1]],
			stall.vertices[window][page_paths[half][1]], split.near_counts[window][page_paths[half][1]]);
		pages[page] = text;
	}
	deferred.qr_due = 0;
	halo_dc_perf_overlay_qr_pages(pages, 6);
}
#endif
#endif
#endif

static struct
{
	unsigned long long ns;
	unsigned long vertices, ta_vertices;
} audit_excluded;

void dc_audit_begin(struct dc_audit_mark *mark)
{
	mark->vertices = dc_audit_vertices;
	mark->ta_vertices = dc_audit_ta_vertices;
	mark->excluded_ns = audit_excluded.ns;
	mark->excluded_vertices = audit_excluded.vertices;
	mark->excluded_ta_vertices = audit_excluded.ta_vertices;
#ifdef HALO_DC_STALLS
	mark->events[0] = perf_cntr_count(PRFC0);
	mark->events[1] = perf_cntr_count(PRFC1);
#endif
	mark->ns = perf_cntr_timer_ns();
}

void dc_audit_end(int path, struct dc_audit_mark const *mark)
{
	unsigned long long ns = perf_cntr_timer_ns();

#ifdef HALO_DC_STALLS
	stall_path(path, mark);
#endif
	if (audit.done || bench.frame < AUDIT_START || bench.frame >= AUDIT_START + AUDIT_FRAMES)
		return;
	audit.ns[path] += ns - mark->ns - (audit_excluded.ns - mark->excluded_ns);
	audit.draws[path]++;
	audit.vertices[path] += dc_audit_vertices - mark->vertices - (audit_excluded.vertices - mark->excluded_vertices);
	audit.ta_vertices[path] += dc_audit_ta_vertices - mark->ta_vertices -
		(audit_excluded.ta_vertices - mark->excluded_ta_vertices);
}

void dc_audit_exclude(struct dc_audit_mark const *mark)
{
	audit_excluded.ns += perf_cntr_timer_ns() - mark->ns - (audit_excluded.ns - mark->excluded_ns);
	audit_excluded.vertices += dc_audit_vertices - mark->vertices - (audit_excluded.vertices - mark->excluded_vertices);
	audit_excluded.ta_vertices += dc_audit_ta_vertices - mark->ta_vertices -
		(audit_excluded.ta_vertices - mark->excluded_ta_vertices);
}

/* at an interval's end: the report, once the window is over */
static void audit_interval(void)
{
	char text[DC_QR_TEXT_SIZE];
	int path, length;

	if (audit.done || bench.frame < AUDIT_START + AUDIT_FRAMES)
		return;
	audit.done = 1;
	length = snprintf(text, sizeof(text), "C1 s=%s c=%s n=%d", halo_dc_build_scene, halo_dc_build_commit,
		AUDIT_FRAMES);
	for (path = 0; path < DC_AUDIT_PATH_COUNT; path++)
	{
		double frames = (double)AUDIT_FRAMES, cycles = (double)audit.ns[path] / 5.0;

		printf("audit: path=%s us=%.1f draws=%.1f vertices=%.0f ta_vertices=%.0f cycles_per_vertex=%.0f "
			"cycles_per_ta_vertex=%.0f\n", audit_names[path], (double)audit.ns[path] / 1000.0 / frames,
			(double)audit.draws[path] / frames, (double)audit.vertices[path] / frames,
			(double)audit.ta_vertices[path] / frames, audit.vertices[path] ? cycles / (double)audit.vertices[path] : 0.0,
			audit.ta_vertices[path] ? cycles / (double)audit.ta_vertices[path] : 0.0);
		length += snprintf(text + length, sizeof(text) - length, " %s=%.0f,%.0f,%.0f,%.1f", audit_keys[path],
			(double)audit.ns[path] / 1000.0 / frames, (double)audit.vertices[path] / frames,
			(double)audit.ta_vertices[path] / frames, (double)audit.draws[path] / frames);
	}
	printf("audit: done\n");
#ifdef HALO_DC_PERF_OVERLAY
	deferred.qr_due = 0; /* (no H1 code over this one: report_deferred) */
	halo_dc_perf_overlay_qr(text);
#else
	(void)length;
#endif
}
#endif

#if defined(HALO_DC_DCLOAD_CONSOLE) && !defined(HALO_DC_AB)
unsigned long halo_dc_bench_expected_frames(void) { return 0; } /* (port: a bench with no windows: the guard's plain cap) */
#endif

#ifdef HALO_DC_AB
/* ---------- the A/B disc (build.py --ab FRAMES, dc_bench.h)

From frame AB_START (the spawn steady since frame 120 in every scene), a
window of HALO_DC_AB frames (whole bench intervals) a row of ab_windows: a
baseline, each candidate on alone, a second baseline. Each window's
averages are printed ("ab: window=..."), and after the last, "ab: done"
and the QR code A1, every window's numbers (bench.py's hardware_ab_report):
"A1 s=SCENE c=COMMIT n=FRAMES KEY=frame,worst,prep,structure,objects,
effects,hud,present,passes_refused ...", the windows that do not fit in a
second code with the same header */
int dc_ab_flags;
unsigned int dc_ab_flags2;
unsigned int dc_ab_flags3;
unsigned int dc_ab_flags4;
unsigned int dc_ab_flags5;
#ifdef HALO_DC_AB_START
#define AB_START HALO_DC_AB_START /* (build.py --ab-start) */
#else
#define AB_START (4 * DC_BENCH_INTERVAL)
#endif
static const struct
{
	const char *name, *key;
	int flags;
	unsigned int flags2;
	unsigned int flags3; /* (DC_AB3's: the third word, small-wins 2026-10-29; 0 where a window has none) */
	unsigned int flags4; /* (DC_AB4's: the fourth word, 2026-11-04; 0 where a window has none) */
	unsigned int flags5; /* (DC_AB5's: the fifth word, 2026-11-15; 0 where a window has none) */
} ab_windows[] =
{
	/* (the console's A/B of 94ff740 settled prefetch, pack, sqrt and fog:
	their switches stay for the next candidates) */
#if defined(HALO_DC_OEV2V_AB)
	/* (phase OEV2, N188: OEV at 2 views at four places; window 0 the null test, two nulls; dc_oev2v_flags; bit 31 the nulls'
	own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "oev-2v", "e1", 0, 0, 0, 0, 1u },
	{ "oev-2v", "e2", 0, 0, 0, 0, 1u },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "oev-2v", "e3", 0, 0, 0, 0, 1u },
	{ "oev-2v", "e4", 0, 0, 0, 0, 1u },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_NATIVE_LIGHTS_AB)
	/* (phase LPN, an internal note row 42: LPN at four places, mirrored about a null; window 0 the null test, two
	nulls; dc_lpn_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "native-lights", "l1", 0, 0, 0, 0, 1u },
	{ "native-lights", "l2", 0, 0, 0, 0, 1u },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "native-lights", "l3", 0, 0, 0, 0, 1u },
	{ "native-lights", "l4", 0, 0, 0, 0, 1u },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_LN_AB)
	/* (phase LN, an internal note: LN-H alone (1) and LN-H with LN-C (3), the bits the build
	names by HALO_DC_LN_AB_BITS, at two places each, mirrored; window 0 the null test, two nulls; dc_ln_flags; bit 31 the
	nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "ln-housing", "h1", 0, 0, 0, 0, 1u & HALO_DC_LN_AB_BITS },
	{ "ln", "l1", 0, 0, 0, 0, 3u & HALO_DC_LN_AB_BITS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "ln", "l2", 0, 0, 0, 0, 3u & HALO_DC_LN_AB_BITS },
	{ "ln-housing", "h2", 0, 0, 0, 0, 1u & HALO_DC_LN_AB_BITS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_KS_AB)
	/* (phase KS, an internal note: each switch the build names by HALO_DC_KS_AB_BITS (KS 1, DI 2,
	RO2+ 8; LC, 4, is not built) alone at two places, mirrored; window 0 the null test, two nulls; dc_ks_flags; bit 31 the
	nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "object-setup-kept", "k1", 0, 0, 0, 0, 1u & HALO_DC_KS_AB_BITS },
	{ "node-matrices-kept", "r1", 0, 0, 0, 0, 8u & HALO_DC_KS_AB_BITS },
	{ "item-runs", "d1", 0, 0, 0, 0, 2u & HALO_DC_KS_AB_BITS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "item-runs", "d2", 0, 0, 0, 0, 2u & HALO_DC_KS_AB_BITS },
	{ "node-matrices-kept", "r2", 0, 0, 0, 0, 8u & HALO_DC_KS_AB_BITS },
	{ "object-setup-kept", "k2", 0, 0, 0, 0, 1u & HALO_DC_KS_AB_BITS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_RX_AB)
	/* (small-wins rows 18-20: each switch the build names by HALO_DC_RX_AB_BITS (FC 1, RX-E 2, RX-F 4) alone at two
	places, mirrored; window 0 the null test, two nulls; dc_rx_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "fp-one-shade", "f1", 0, 0, 0, 0, 1u & HALO_DC_RX_AB_BITS },
	{ "native-multiply-unrolled", "e1", 0, 0, 0, 0, 2u & HALO_DC_RX_AB_BITS },
	{ "render-multiply-ftrv", "x1", 0, 0, 0, 0, 4u & HALO_DC_RX_AB_BITS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "render-multiply-ftrv", "x2", 0, 0, 0, 0, 4u & HALO_DC_RX_AB_BITS },
	{ "native-multiply-unrolled", "e2", 0, 0, 0, 0, 2u & HALO_DC_RX_AB_BITS },
	{ "fp-one-shade", "f2", 0, 0, 0, 0, 1u & HALO_DC_RX_AB_BITS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_TPX_AB)
	/* (phase TPX, an internal note: the switch the build names by HALO_DC_TPX_AB_BITS (LMG 1,
	LW 2, MGX 4; all three by default) at four places; window 0 the null test, two nulls; dc_tpx_flags; bit 31 the nulls'
	own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "tpx", "t1", 0, 0, 0, 0, HALO_DC_TPX_AB_BITS },
	{ "tpx", "t2", 0, 0, 0, 0, HALO_DC_TPX_AB_BITS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "tpx", "t3", 0, 0, 0, 0, HALO_DC_TPX_AB_BITS },
	{ "tpx", "t4", 0, 0, 0, 0, HALO_DC_TPX_AB_BITS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_SW7_AB)
	/* (phase SW7, an internal note: the switches the build names by HALO_DC_SW7_AB_BITS at four
	places; window 0 the null test, two nulls; dc_sw7_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "sw7", "s1", 0, 0, 0, 0, HALO_DC_SW7_AB_BITS },
	{ "sw7", "s2", 0, 0, 0, 0, HALO_DC_SW7_AB_BITS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "sw7", "s3", 0, 0, 0, 0, HALO_DC_SW7_AB_BITS },
	{ "sw7", "s4", 0, 0, 0, 0, HALO_DC_SW7_AB_BITS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PN_AB)
	/* (phase PN, an internal note: PN at four places; window 0 the null test, two nulls;
	dc_pn_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "pose-native", "p1", 0, 0, 0, 0, HALO_DC_PN_AB_BITS },
	{ "pose-native", "p2", 0, 0, 0, 0, HALO_DC_PN_AB_BITS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "pose-native", "p3", 0, 0, 0, 0, HALO_DC_PN_AB_BITS },
	{ "pose-native", "p4", 0, 0, 0, 0, HALO_DC_PN_AB_BITS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_FTIS_AB)
	/* (phases FT and IS, an internal note: each at two places; window 0 the null test, two nulls;
	dc_ftis_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "fixtures-touch", "f1", 0, 0, 0, 0, 1u },
	{ "item-spawn-once", "i1", 0, 0, 0, 0, 2u },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "item-spawn-once", "i2", 0, 0, 0, 0, 2u },
	{ "fixtures-touch", "f2", 0, 0, 0, 0, 1u },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_EC_AB)
	/* (phase EC, an internal note: EC at four places; window 0 the null test, two nulls; dc_ec_flags;
	bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "early-cache", "e1", 0, 0, 0, 0, HALO_DC_EC_AB_BITS },
	{ "early-cache", "e2", 0, 0, 0, 0, HALO_DC_EC_AB_BITS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "early-cache", "e3", 0, 0, 0, 0, HALO_DC_EC_AB_BITS },
	{ "early-cache", "e4", 0, 0, 0, 0, HALO_DC_EC_AB_BITS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_FB_AB)
	/* (phase FB, an internal note: FB, and FB with CD, each at two places mirrored; window 0 the null test,
	two nulls; dc_fb_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "flip-buffer", "fb", 0, 0, 0, 0, DC_FB_FLIP_BUFFER },
	{ "flip-buffer-cd", "fc", 0, 0, 0, 0, DC_FB_FLIP_BUFFER | DC_FB_COMPOSITE_DUE },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "flip-buffer-cd", "f2", 0, 0, 0, 0, DC_FB_FLIP_BUFFER | DC_FB_COMPOSITE_DUE },
	{ "flip-buffer", "b2", 0, 0, 0, 0, DC_FB_FLIP_BUFFER },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_FN_AB)
	/* (phase FN, an internal note: fn the flare native (FLH on, as main), fo the flare native and FLH off,
	each twice mirrored; window 0 the null test, two nulls; dc_fn_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "flare-native", "fn", 0, 0, 0, 0, DC_FN_NATIVE },
	{ "flare-native-flh-off", "fo", 0, 0, 0, 0, DC_FN_NATIVE | DC_FN_FLH_OFF },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "flare-native-flh-off", "o2", 0, 0, 0, 0, DC_FN_NATIVE | DC_FN_FLH_OFF },
	{ "flare-native", "f2", 0, 0, 0, 0, DC_FN_NATIVE },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_GT_AB)
	/* (phase GT, an internal note: A1 the glass flat, A2 the glass off, B the own body least, C the particles a
	quarter, each at two places mirrored; window 0 the null test, two nulls; dc_gt_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "glass-flat", "gf", 0, 0, 0, 0, DC_GT_GLASS_FLAT },
	{ "glass-off", "go", 0, 0, 0, 0, DC_GT_GLASS_OFF },
	{ "own-body-least", "ob", 0, 0, 0, 0, DC_GT_OWN_BODY_LEAST },
	{ "particle-quarter", "pq", 0, 0, 0, 0, DC_GT_PARTICLE_QUARTER },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "particle-quarter", "qq", 0, 0, 0, 0, DC_GT_PARTICLE_QUARTER },
	{ "own-body-least", "o2", 0, 0, 0, 0, DC_GT_OWN_BODY_LEAST },
	{ "glass-off", "g2", 0, 0, 0, 0, DC_GT_GLASS_OFF },
	{ "glass-flat", "f2", 0, 0, 0, 0, DC_GT_GLASS_FLAT },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_DVB_AB)
	/* (phase DV's DV-B, black: window 0 the null test, black, a null, black, a null; dc_dv_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "dead-view-black", "db", 0, 0, 0, 0, DC_DV_BLACK },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "dead-view-black", "d2", 0, 0, 0, 0, DC_DV_BLACK },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_DV_AB)
	/* (phase DV, an internal note: DV-F frozen and DV-L lean, each twice mirrored; window 0 the null test, two
	nulls; dc_dv_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "dead-view-freeze", "df", 0, 0, 0, 0, DC_DV_FREEZE },
	{ "dead-view-lean", "dl", 0, 0, 0, 0, DC_DV_LEAN },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "dead-view-lean", "l2", 0, 0, 0, 0, DC_DV_LEAN },
	{ "dead-view-freeze", "f2", 0, 0, 0, 0, DC_DV_FREEZE },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N171) && defined(HALO_DC_PROBE_N171_BH)
	/* (PROBE, phase N171: D274's bullet holes cut at 2 views, long slices (--ab 2400 --ab-interleave 600: A B B A) so a
	decal's 10-s life sits inside a side; window 0 the null test, three pairs; dc_n171_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "bh2", "bh", 0, 0, 0, 0, DC_N171_BH },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "bh2", "b2", 0, 0, 0, 0, DC_N171_BH },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
	{ "bh2", "b3", 0, 0, 0, 0, DC_N171_BH },
	{ "null", "n3", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N171)
	/* (PROBE, phase N171: the render-only 3-4-view rules at 2 views (D1 equipment untested, CB-E particle thinning, BL0
	settled bodies' least level, ML no point light on models), each alone and all four, twice mirrored; window 0 the null
	test, two nulls; dc_n171_flags; bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "d1-2v", "d1", 0, 0, 0, 0, DC_N171_D1 },
	{ "pt-2v", "pt", 0, 0, 0, 0, DC_N171_PT },
	{ "bl-2v", "bl", 0, 0, 0, 0, DC_N171_BL },
	{ "ml-2v", "ml", 0, 0, 0, 0, DC_N171_ML },
	{ "all4-2v", "a4", 0, 0, 0, 0, DC_N171_D1 | DC_N171_PT | DC_N171_BL | DC_N171_ML },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "all4-2v", "b4", 0, 0, 0, 0, DC_N171_D1 | DC_N171_PT | DC_N171_BL | DC_N171_ML },
	{ "ml-2v", "m2", 0, 0, 0, 0, DC_N171_ML },
	{ "bl-2v", "l2", 0, 0, 0, 0, DC_N171_BL },
	{ "pt-2v", "p2", 0, 0, 0, 0, DC_N171_PT },
	{ "d1-2v", "e2", 0, 0, 0, 0, DC_N171_D1 },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N165_AB)
	/* (PROBE, phase N165: the structure's transparent submits found hidden at Carousel's 4-view CTF spawn left out
	(structure_render.c, HALO_DC_PROBE_N165_TG); window 0 the null test, the bound twice, a closing null; the flags5 word
	here is dc_n165_flags's) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "tg-hidden-out", "th", 0, 0, 0, 0, 1u },
	{ "tg-hidden-out", "t2", 0, 0, 0, 0, 1u },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_BKL)
	/* (PROBE, phase BKL, an internal note: one package (HALO_DC_PROBE_BKL_A, _B or _C, its items in
	dc_bench.h) interleaved with nulls, 13 windows: window 0 the null test (main's defaults), then the package and a null six times (13 windows, 420 frames each); the flags5 word here is dc_bkl_flags's (ab_slice_flags moves it); bit 31 the nulls' own.
	HALO_DC_PROBE_BKL_NULLS: every window a null, the window places' own bias, read window by window (n162-tools/read.py
	NULLS PROGRAM).) */
#if defined(HALO_DC_PROBE_BKL_ALL)
#define BKL_ITEMS (DC_BKL_PACKAGE_A | DC_BKL_PACKAGE_B | DC_BKL_PACKAGE_C)
#elif defined(HALO_DC_PROBE_BKL_KEEP)
#define BKL_ITEMS DC_BKL_STATIC_KEEP /* (the bisect of package A: the keep alone) */
#elif defined(HALO_DC_PROBE_BKL_DECODE)
#define BKL_ITEMS DC_BKL_DECODE_LAZY /* (the bisect of package A: the lazy decode alone) */
#elif defined(HALO_DC_PROBE_BKL_A)
#define BKL_ITEMS DC_BKL_PACKAGE_A
#elif defined(HALO_DC_PROBE_BKL_B)
#define BKL_ITEMS DC_BKL_PACKAGE_B
#else
#define BKL_ITEMS DC_BKL_PACKAGE_C
#endif
#ifdef HALO_DC_PROBE_BKL_NULLS
#define BKLW(flag) (1u << 31)
#else
#define BKLW(flag) (flag)
#endif
	{ "baseline", "b0", 0, 0, 0, 0, 0 },
	{ "package", "p0", 0, 0, 0, 0, BKLW(BKL_ITEMS) | (0u << 28) },
	{ "null", "n0", 0, 0, 0, 0, (1u << 31) | (0u << 28) },
	{ "package", "p1", 0, 0, 0, 0, BKLW(BKL_ITEMS) | (1u << 28) },
	{ "null", "n1", 0, 0, 0, 0, (1u << 31) | (1u << 28) },
	{ "package", "p2", 0, 0, 0, 0, BKLW(BKL_ITEMS) | (2u << 28) },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (2u << 28) },
	{ "package", "p3", 0, 0, 0, 0, BKLW(BKL_ITEMS) | (3u << 28) },
	{ "null", "n3", 0, 0, 0, 0, (1u << 31) | (3u << 28) },
	{ "package", "p4", 0, 0, 0, 0, BKLW(BKL_ITEMS) | (4u << 28) },
	{ "null", "n4", 0, 0, 0, 0, (1u << 31) | (4u << 28) },
	{ "package", "p5", 0, 0, 0, 0, BKLW(BKL_ITEMS) | (5u << 28) },
	{ "null", "n5", 0, 0, 0, 0, (1u << 31) | (5u << 28) },
#elif defined(HALO_DC_PROBE_SW1)
	/* (PROBE, phase SW1, an internal note: the sweep's items by window, N162's method: window 0 the
	null test; each item, the set, a null and a second null; the flags5 word here is dc_sw1_flags's (ab_slice_flags moves
	it); bit 31 the nulls' own. HALO_DC_PROBE_SW1_N155: the 2-view items (FI, FT, FL); HALO_DC_PROBE_SW1_NULLS: every window
	a null, the window places' own bias) */
#ifdef HALO_DC_PROBE_SW1_NULLS
#define SW1W(flag) (1u << 31)
#else
#define SW1W(flag) (flag)
#endif
#if defined(HALO_DC_PROBE_SW1_BH)
#define SW1_A DC_SW1_IMPACT_DECALS
#define SW1_B DC_SW1_IMPACT_DECALS
#define SW1_C DC_SW1_IMPACT_DECALS
#elif defined(HALO_DC_PROBE_SW1_BHD)
/* (BH's draw share: impact decals not drawn in the item slices, made as always; short slices, 13 windows) */
#define SW1_A DC_SW1_IMPACT_DRAW
#define SW1_B DC_SW1_IMPACT_DRAW
#define SW1_C DC_SW1_IMPACT_DRAW
#elif defined(HALO_DC_PROBE_SW1_ML)
/* (ML's no point light on models at 4 views, --model-lights-out: on in the item windows, off in window 0 and the nulls) */
#define SW1_A DC_SW1_MODEL_LIGHTS_OUT
#define SW1_B DC_SW1_MODEL_LIGHTS_OUT
#define SW1_C DC_SW1_MODEL_LIGHTS_OUT
#elif defined(HALO_DC_PROBE_SW1_BL)
/* (BL0's settled bodies at their least level, --body-least-lod: on in the item windows, off in window 0 and the nulls) */
#define SW1_A DC_SW1_BODY_LEAST_LOD
#define SW1_B DC_SW1_BODY_LEAST_LOD
#define SW1_C DC_SW1_BODY_LEAST_LOD
#elif defined(HALO_DC_PROBE_SW1_PT)
/* (CB-E's particle equivalent, --particle-thin: on in the item windows, off in window 0 and the nulls) */
#define SW1_A DC_SW1_PARTICLE_THIN
#define SW1_B DC_SW1_PARTICLE_THIN
#define SW1_C DC_SW1_PARTICLE_THIN
#elif defined(HALO_DC_PROBE_SW1_BHC)
/* (BH's creation share: impact decals not drawn on either side (the base), not made in the item slices) */
#define SW1_A DC_SW1_IMPACT_DECALS
#define SW1_B DC_SW1_IMPACT_DECALS
#define SW1_C DC_SW1_IMPACT_DECALS
#elif defined(HALO_DC_PROBE_SW1_KEEP)
#define SW1_A DC_SW1_STATIC_KEEP
#define SW1_B DC_SW1_STATIC_KEEP
#define SW1_C DC_SW1_STATIC_KEEP
#elif defined(HALO_DC_PROBE_SW1_N164)
#define SW1_A DC_SW1_EQUIPMENT_UNTESTED
#define SW1_B DC_SW1_STATIC_KEEP
#define SW1_C (DC_SW1_EQUIPMENT_UNTESTED | DC_SW1_STATIC_KEEP)
#elif defined(HALO_DC_PROBE_SW1_N155)
#define SW1_A DC_SW1_FADE_INLINE
#define SW1_B DC_SW1_FEATURE_REJECT
#define SW1_C DC_SW1_FOG_LEAN
#else
#define SW1_A DC_SW1_COLLISION
#define SW1_B DC_SW1_FOV_TAN
#define SW1_C DC_SW1_LIGHT_LISTS
#endif
#if defined(HALO_DC_PROBE_SW1_CONFIRM)
	/* (SW1's confirm: item a alone, each beside a null of its own: baseline, then 6 pairs (13 windows), or 24 with
	HALO_DC_PROBE_SW1_LONG (49): the mean of n pairs' nulls has about 0.2 / sqrt(n) of noise, under a quarter of an effect of
	0.3 at 6 pairs, of 0.14 at 24) */
#define SW1_PAIR { "item-a", "ia", 0, 0, 0, 0, SW1W(SW1_A) }, { "null", "nn", 0, 0, 0, 0, 1u << 31 },
#define SW1_PAIRS6 SW1_PAIR SW1_PAIR SW1_PAIR SW1_PAIR SW1_PAIR SW1_PAIR
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
#ifdef HALO_DC_PROBE_SW1_BH
	/* (BH: three pairs, each window long: --ab 2400 --ab-interleave 600, the slices A B B A, so that the decals the cut leaves
	unmade (life 10 s, about 140 frames) are gone from most of a side) */
	SW1_PAIR SW1_PAIR SW1_PAIR
#else
	SW1_PAIRS6
#ifdef HALO_DC_PROBE_SW1_LONG
	SW1_PAIRS6 SW1_PAIRS6 SW1_PAIRS6
#elif defined(HALO_DC_PROBE_SW1_MID)
	SW1_PAIRS6 SW1_PAIRS6 /* (18 pairs, 37 windows: HALO_DC_PROBE_SW1_KEEP's confirm; the mean of 18 nulls' noise about 0.2 / sqrt(18) = 0.047) */
#endif
#endif
#elif defined(HALO_DC_PROBE_SW1_N164)
	/* (SW2: N164's two builds, each at two window places mirrored, and both together: 9 windows, N162's method) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "equipment-untested", "ea", 0, 0, 0, 0, SW1W(SW1_A) },
	{ "static-keep", "sk", 0, 0, 0, 0, SW1W(SW1_B) },
	{ "both", "bo", 0, 0, 0, 0, SW1W(SW1_C) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "both", "b2", 0, 0, 0, 0, SW1W(SW1_C) },
	{ "static-keep", "s2", 0, 0, 0, 0, SW1W(SW1_B) },
	{ "equipment-untested", "e2", 0, 0, 0, 0, SW1W(SW1_A) },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#else
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "item-a", "ia", 0, 0, 0, 0, SW1W(SW1_A) },
	{ "item-b", "ib", 0, 0, 0, 0, SW1W(SW1_B) },
	{ "item-c", "ic", 0, 0, 0, 0, SW1W(SW1_C) },
	{ "all-three", "a3", 0, 0, 0, 0, SW1W(SW1_A | SW1_B | SW1_C) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#endif
#elif defined(HALO_DC_PROBE_N166_AB)
	/* (PROBE, phase N166's B, an internal note: a settled body's draw left out (nd: the bound of
	what a cheaper draw can take), drawn at its least level (l0: BL, tier 2-4), drawn as a statue (st: with
	HALO_DC_PROBE_N166_STATUE and _N142_LI); render only, the game state the same; window 0 the null test, each twice
	mirrored, nulls; dc_n166_flags) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "body-nodraw", "nd", 0, 0, 0, 0, 2u },
	{ "body-lod0", "l0", 0, 0, 0, 0, 8u },
#ifdef HALO_DC_PROBE_N166_STATUE
	{ "body-statue", "st", 0, 0, 0, 0, 16u },
#endif
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
#ifdef HALO_DC_PROBE_N166_STATUE
	{ "body-statue", "s2", 0, 0, 0, 0, 16u },
#endif
	{ "body-lod0", "m0", 0, 0, 0, 0, 8u },
	{ "body-nodraw", "d2", 0, 0, 0, 0, 2u },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N164_AB) && defined(HALO_DC_PROBE_N164_E)
	/* (PROBE, phase N164's CB-E: at 3-4 views every other particle (ph), the same with the kept ones 1.41x (pb: the
	equivalent), no decal (de); dc_n164_flags; window 0 the null test, each twice mirrored, nulls) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "particles-half", "ph", 0, 0, 0, 0, 2u },
	{ "particles-half-big", "pb", 0, 0, 0, 0, 4u },
	{ "decals-out", "de", 0, 0, 0, 0, 8u },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "decals-out", "d2", 0, 0, 0, 0, 8u },
	{ "particles-half-big", "b2", 0, 0, 0, 0, 4u },
	{ "particles-half", "p2", 0, 0, 0, 0, 2u },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N164_AB)
	/* (PROBE, phase N164's CB-D, an internal note: loose equipment not occlusion-tested at 3-4 views, the
	flags5 word dc_n164_flags's; window 0 the null test, the item twice, nulls between and closing) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "equipment-untested", "eu", 0, 0, 0, 0, 1u },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "equipment-untested", "e2", 0, 0, 0, 0, 1u },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_OGL)
	/* (PROBE, phase OGL, an internal note: OG's grid table and LM's corpse ray keep, interleaved as N162's:
	9 windows, window 0 the null test; OG, LM, both, a null, both, LM, OG (each item at two places, mirrored), a null; the
	flags5 word here is dc_ogl_flags's (ab_slice_flags moves it); bit 31 the nulls' own; HALO_DC_PROBE_OGL_NULLS: every window a
	null, the window places' own bias) */
#ifdef HALO_DC_PROBE_OGL_NULLS
#define OGLW(flag) (1u << 31)
#else
#define OGLW(flag) (flag)
#endif
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "grid-64", "og", 0, 0, 0, 0, OGLW(DC_OGL_GRID) },
	{ "corpse-keep", "lm", 0, 0, 0, 0, OGLW(DC_OGL_CORPSE) },
	{ "both", "bo", 0, 0, 0, 0, OGLW(DC_OGL_GRID | DC_OGL_CORPSE) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "both", "b2", 0, 0, 0, 0, OGLW(DC_OGL_GRID | DC_OGL_CORPSE) },
	{ "corpse-keep", "l2", 0, 0, 0, 0, OGLW(DC_OGL_CORPSE) },
	{ "grid-64", "o2", 0, 0, 0, 0, OGLW(DC_OGL_GRID) },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#elif defined(HALO_DC_PROBE_SW4)
	/* (PROBE, phase SW4, an internal note: LS and OEV interleaved as VL's, 7 windows: window 0 the null
	test (main's defaults), LS, OEV, a null, OEV, LS (each at two places, mirrored), a null (the fight's game ends near frame
	5,160: 7 windows of 600 frames from 360 fit it); the flags5 word here is
	dc_sw4_flags's (ab_slice_flags moves it); bit 31 the nulls' own. HALO_DC_PROBE_SW4_NULLS: every window a null, the window
	places' own bias, read window by window (n162-tools/read.py NULLS PROGRAM)) */
#ifdef HALO_DC_PROBE_SW4_NULLS
#define SW4W(flag) (1u << 31)
#else
#define SW4W(flag) (flag)
#endif
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "sky-lean", "l1", 0, 0, 0, 0, SW4W(DC_SW4_SKY_LEAN) },
	{ "occlusion-ev", "o1", 0, 0, 0, 0, SW4W(DC_SW4_OCCLUSION_EV) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "occlusion-ev", "o2", 0, 0, 0, 0, SW4W(DC_SW4_OCCLUSION_EV) | (1u << 29) },
	{ "sky-lean", "l2", 0, 0, 0, 0, SW4W(DC_SW4_SKY_LEAN) | (1u << 29) },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#elif defined(HALO_DC_PROBE_VL)
	/* (PROBE, phase VL, an internal note: U and FV interleaved, 7 windows: window 0 the null test
	(main's defaults), U, FV, a null, U, FV, a null; the flags5 word here is dc_vl_flags's (ab_slice_flags moves it); bit
	31 the nulls' own. HALO_DC_PROBE_VL_NULLS: every window a null, the window places' own bias, read window by window
	(n162-tools/read.py NULLS PROGRAM)) */
#ifdef HALO_DC_PROBE_VL_NULLS
#define VLW(flag) (1u << 31)
#else
#define VLW(flag) (flag)
#endif
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "lean-units", "u1", 0, 0, 0, 0, VLW(DC_VL_UNITS) },
	{ "far-vehicle-cuts", "f1", 0, 0, 0, 0, VLW(DC_VL_FV) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "lean-units", "u2", 0, 0, 0, 0, VLW(DC_VL_UNITS) | (1u << 29) },
	{ "far-vehicle-cuts", "f2", 0, 0, 0, 0, VLW(DC_VL_FV) | (1u << 29) },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#elif defined(HALO_DC_PROBE_N162)
	/* (PROBE, phase N162, an internal note: the held fight items, interleaved as N161's: 9 windows,
	window 0 the null test (main's defaults), six items, a null, the last item again; the flags5 word here is
	dc_n162_flags's (ab_slice_flags moves it); bit 31 the nulls' own. HALO_DC_PROBE_N162_REVERSE: the items in the other
	order, so each item sits at two window places across the pair; HALO_DC_PROBE_N162_NULLS: every window a null, the
	window places' own bias, subtracted window by window) */
#ifdef HALO_DC_PROBE_N162_NULLS
#define N162W(flag) (1u << 31)
#else
#define N162W(flag) (flag)
#endif
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
#if defined(HALO_DC_PROBE_N162_COMBINED)
	/* (HALO_DC_PROBE_N162_COMBINED: N162's three on main (D256-D258), each alone and the three together against all three
	off in window 0, so the three's sum can be checked against the whole; the same 9-window layout, so the null programs
	of c9168382 stand) */
#define N162_ALL3 (DC_N162_BACKOFF | DC_N162_CYCLE_STEAL | DC_N162_SETTLE)
#ifndef HALO_DC_PROBE_N162_REVERSE
	{ "touch-backoff", "tb", 0, 0, 0, 0, N162W(DC_N162_BACKOFF) },
	{ "cycle-steal", "cs", 0, 0, 0, 0, N162W(DC_N162_CYCLE_STEAL) },
	{ "settle-memo", "sm", 0, 0, 0, 0, N162W(DC_N162_SETTLE) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "all-three", "a1", 0, 0, 0, 0, N162W(N162_ALL3) },
	{ "all-three", "a2", 0, 0, 0, 0, N162W(N162_ALL3) | (1u << 29) },
	{ "all-three", "a3", 0, 0, 0, 0, N162W(N162_ALL3) | (1u << 28) },
#else
	{ "all-three", "a1", 0, 0, 0, 0, N162W(N162_ALL3) },
	{ "all-three", "a2", 0, 0, 0, 0, N162W(N162_ALL3) | (1u << 29) },
	{ "all-three", "a3", 0, 0, 0, 0, N162W(N162_ALL3) | (1u << 28) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "settle-memo", "sm", 0, 0, 0, 0, N162W(DC_N162_SETTLE) },
	{ "cycle-steal", "cs", 0, 0, 0, 0, N162W(DC_N162_CYCLE_STEAL) },
	{ "touch-backoff", "tb", 0, 0, 0, 0, N162W(DC_N162_BACKOFF) },
#endif
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#elif !defined(HALO_DC_PROBE_N162_REVERSE)
	{ "touch-backoff", "tb", 0, 0, 0, 0, N162W(DC_N162_BACKOFF) },
	{ "cycle-steal", "cs", 0, 0, 0, 0, N162W(DC_N162_CYCLE_STEAL) },
	{ "arm7-wait-sleep", "aw", 0, 0, 0, 0, N162W(DC_N162_ARM7_SLEEP) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "long-lead", "kl", 0, 0, 0, 0, N162W(DC_N162_LONG_LEAD) },
	{ "settle-memo", "sm", 0, 0, 0, 0, N162W(DC_N162_SETTLE) },
	{ "close-chains-off", "nc", 0, 0, 0, 0, N162W(DC_N162_NO_C) },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#else
	{ "close-chains-off", "nc", 0, 0, 0, 0, N162W(DC_N162_NO_C) },
	{ "settle-memo", "sm", 0, 0, 0, 0, N162W(DC_N162_SETTLE) },
	{ "long-lead", "kl", 0, 0, 0, 0, N162W(DC_N162_LONG_LEAD) },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "arm7-wait-sleep", "aw", 0, 0, 0, 0, N162W(DC_N162_ARM7_SLEEP) },
	{ "cycle-steal", "cs", 0, 0, 0, 0, N162W(DC_N162_CYCLE_STEAL) },
	{ "touch-backoff", "tb", 0, 0, 0, 0, N162W(DC_N162_BACKOFF) },
	{ "null", "n2", 0, 0, 0, 0, (1u << 31) | (1u << 30) },
#endif
#elif defined(HALO_DC_PROBE_NH)
	/* (PROBE, phase NH, an internal note: the HUD panels' code skipped (their last baseline quads sent),
	interleaved: window 0 the null test, then the skip and a null three times; the flags5 word here is dc_nh_flags's
	(ab_slice_flags moves it); bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "hud-panels-skipped", "h1", 0, 0, 0, 0, DC_NH_PANELS },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "hud-panels-skipped", "h2", 0, 0, 0, 0, DC_NH_PANELS },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
	{ "hud-panels-skipped", "h3", 0, 0, 0, 0, DC_NH_PANELS },
	{ "null", "n3", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N154)
	/* (PROBE, phase N154, an internal note: the shell casings at 2 views, interleaved:
	window 0 the null test, CA2 (none made) and CN (made, their landings silent) three times each, a null after each
	pair; the flags5 word here is dc_n154_flags's (ab_slice_flags moves it); bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "casings-out", "ca", 0, 0, 0, 0, DC_N154_CASINGS_OUT },
	{ "casings-silent", "cn", 0, 0, 0, 0, DC_N154_CASINGS_SILENT },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "casings-out", "c2", 0, 0, 0, 0, DC_N154_CASINGS_OUT },
	{ "casings-silent", "s2", 0, 0, 0, 0, DC_N154_CASINGS_SILENT },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
	{ "casings-out", "c3", 0, 0, 0, 0, DC_N154_CASINGS_OUT },
	{ "casings-silent", "s3", 0, 0, 0, 0, DC_N154_CASINGS_SILENT },
	{ "null", "n3", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_SOUND_FIXES_AB)
	/* (phase SND, build.py --sound-fixes-ab: N145's four exact sound fixes by window in ONE ELF, so a relink's layout
	cannot read as an effect (the maintainer, 2026-11-30); the flags5 word here is dc_sound_fix_flags's (ab_slice_flags moves
	it). With --ab-interleave window 0 is the null test and the rest are each against the baseline in turns: C', B, A, D
	alone, all four, and a closing null (bit 31: the window's own, so it is not window 0 again)) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
#if defined(HALO_DC_SOUND_FIXES_ORDER2)
	/* (the windows in another order, B, A, D, C': a window's place in the scene is no longer its switch's. The first
	order read C' and A +0.5..+1.2 ms on the CTF frame at windows 1 and 3, where B and D at 2 and 4 read below the
	nulls: place or switch) */
	{ "sound gains keep", "g1", 0, 0, 0, 0, DC_SOUND_FIX_B },
	{ "sound active walk", "a1", 0, 0, 0, 0, DC_SOUND_FIX_A },
	{ "sound bridge scan", "d1", 0, 0, 0, 0, DC_SOUND_FIX_D },
	{ "sound close chains", "c1", 0, 0, 0, 0, DC_SOUND_FIX_C },
#else
	{ "sound close chains", "c1", 0, 0, 0, 0, DC_SOUND_FIX_C },
	{ "sound gains keep", "g1", 0, 0, 0, 0, DC_SOUND_FIX_B },
	{ "sound active walk", "a1", 0, 0, 0, 0, DC_SOUND_FIX_A },
	{ "sound bridge scan", "d1", 0, 0, 0, 0, DC_SOUND_FIX_D },
#endif
	{ "sound all four", "q4", 0, 0, 0, 0, DC_SOUND_FIX_C | DC_SOUND_FIX_B | DC_SOUND_FIX_A | DC_SOUND_FIX_D },
#elif defined(HALO_DC_PROBE_N153)
	/* (PROBE, phase N153, an internal note: the 1-view render's runtime candidates, each against
	the baseline; the flags5 word here is dc_n153_flags's (ab_slice_flags moves it). Bit 31: the closing null's own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
#ifdef HALO_DC_PROBE_N153_BOX
	{ "trim-box", "ht", 0, 0, 0, 0, DC_N153_TRIM },
#endif
	{ "trim-mask", "hl", 0, 0, 0, 0, DC_N153_TRIM_MASK },
#ifdef HALO_DC_PROBE_N153_OCT
	{ "trim-octagon", "h8", 0, 0, 0, 0, DC_N153_TRIM | DC_N153_TRIM_OCT },
#endif
#ifdef HALO_DC_PROBE_N153_CR
	{ "composite-half-rate", "cr", 0, 0, 0, 0, DC_N153_COMPOSITE_HALF_RATE },
#endif
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N140)
	/* (PROBE, phase N140, an internal note: cheaper per-view content at 3 and 4 views,
	each against the baseline; the flags5 word here is dc_n140_flags's (ab_slice_flags moves it), so no other A/B's
	switch is read. With --ab-interleave window 0 is the null test, the last a closing null) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
#if defined(HALO_DC_PROBE_N168)
	/* (PROBE, phase N168, an internal note: the gameplay kinds left at 3-4 views on
	today's main, each removed (a bound) or reduced, each against the baseline; the first person and the HUD twice) */
	{ "fp-out", "fp", 0, 0, 0, 0, DC_N140_FP_OUT },
	{ "fp-arms-out", "fa", 0, 0, 0, 0, DC_N168_FP_ARMS_OUT },
	{ "fp-alternate", "fh", 0, 0, 0, 0, DC_N168_FP_ALTERNATE },
	{ "hud-out", "hu", 0, 0, 0, 0, DC_N140_HUD_OUT },
	{ "hud-alternate", "ha", 0, 0, 0, 0, DC_N168_HUD_ALTERNATE },
	{ "players-out", "pl", 0, 0, 0, 0, DC_N140_PLAYERS_OUT },
	{ "far-players-out", "pb", 0, 0, 0, 0, DC_N140_FAR_PLAYERS_OUT },
	{ "model-lights-out", "ml", 0, 0, 0, 0, DC_N168_MODEL_LIGHTS_OUT },
	{ "held-weapons-out", "hw", 0, 0, 0, 0, DC_N140_HELD_OUT },
	{ "shields-out", "sh", 0, 0, 0, 0, DC_N140_SHIELDS_OUT },
	{ "items-out", "ib", 0, 0, 0, 0, DC_N140_ITEMS_OUT },
	{ "pickups-40", "s4", 0, 0, 0, 0, DC_N140_PICKUP_40 },
	{ "vehicles-out", "ve", 0, 0, 0, 0, DC_N140_VEHICLES_OUT },
	{ "fp-out", "f2", 0, 0, 0, 0, DC_N140_FP_OUT },
	{ "fp-arms-out", "a2", 0, 0, 0, 0, DC_N168_FP_ARMS_OUT },
	{ "fp-alternate", "h2", 0, 0, 0, 0, DC_N168_FP_ALTERNATE },
	{ "hud-out", "u2", 0, 0, 0, 0, DC_N140_HUD_OUT },
	{ "hud-alternate", "x2", 0, 0, 0, 0, DC_N168_HUD_ALTERNATE },
	{ "model-lights-out", "m2", 0, 0, 0, 0, DC_N168_MODEL_LIGHTS_OUT },
#elif defined(DC_N170_ALL_OUT)
	/* (PROBE, phase N170, an internal note: the quiet frame's bounds at 3-4 views, each against the
	baseline: the sky, the parked vehicles, the scenery, the devices, everything (the views' fixed work and the tick
	left), everything but the first person and the HUD. HALO_DC_PROBE_N170_NULLS: the same windows, each a baseline) */
#ifdef HALO_DC_PROBE_N170_NULLS
#define N170W(flags) 0
#else
#define N170W(flags) (flags)
#endif
	{ "sky-out", "sk", 0, 0, 0, 0, N170W(DC_N140_SKY_OUT) },
	{ "vehicles-out", "ve", 0, 0, 0, 0, N170W(DC_N140_VEHICLES_OUT) },
	{ "scenery-out", "sc", 0, 0, 0, 0, N170W(DC_N140_SCENERY_OUT) },
	{ "devices-out", "dv", 0, 0, 0, 0, N170W(DC_N170_DEVICES_OUT) },
	{ "all-out", "al", 0, 0, 0, 0, N170W(DC_N170_ALL_OUT) },
	{ "all-but-fp-hud", "af", 0, 0, 0, 0, N170W(DC_N170_ALL_BUT_FP_HUD) },
#undef N170W
#elif defined(HALO_DC_PROBE_N143)
	/* (PROBE, phase N143, an internal note: decals and the structure's glass at 3-4
	views, each against the baseline, each twice; DS, GF and GL settled by the timing model, not here) */
	{ "decals-out", "de", 0, 0, 0, 0, DC_N140_DECALS_OUT },
	{ "decal-range-0.5", "d5", 0, 0, 0, 0, DC_N143_DECAL_RANGE_HALF },
	{ "decal-range-0.7", "d7", 0, 0, 0, 0, DC_N143_DECAL_RANGE_70 },
	{ "struct-transp-out", "st", 0, 0, 0, 0, DC_N140_STRUCT_TRANSPARENT_OUT },
	{ "glass-far-out", "go", 0, 0, 0, 0, DC_N143_GLASS_FAR_OUT },
	{ "decals-out", "e2", 0, 0, 0, 0, DC_N140_DECALS_OUT },
	{ "decal-range-0.5", "f5", 0, 0, 0, 0, DC_N143_DECAL_RANGE_HALF },
	{ "decal-range-0.7", "f7", 0, 0, 0, 0, DC_N143_DECAL_RANGE_70 },
	{ "struct-transp-out", "t2", 0, 0, 0, 0, DC_N140_STRUCT_TRANSPARENT_OUT },
	{ "glass-far-out", "g2", 0, 0, 0, 0, DC_N143_GLASS_FAR_OUT },
#elif defined(HALO_DC_PROBE_N148) && !defined(HALO_DC_PROBE_N140_C)
	/* (PROBE, phase N148, an internal note: at 2 views the cuts made at 3-4 views only, N140's
	reductions and its bounds, each against the baseline; L2 twice, the lead candidate) */
	{ "lod-0.7", "l7", 0, 0, 0, 0, DC_N148_LOD_70 },
	{ "lod-0.5", "l5", 0, 0, 0, 0, DC_N140_LOD_HALF },
	{ "pickups-16", "s6", 0, 0, 0, 0, DC_N140_PICKUP_16 },
	{ "pickups-40", "s4", 0, 0, 0, 0, DC_N140_PICKUP_40 },
	{ "far-zones-half", "fz", 0, 0, 0, 0, DC_N148_FAR_ZONES_HALF },
	{ "smoke-half", "is", 0, 0, 0, 0, DC_N148_SMOKE_HALF },
	{ "casings-out", "ca", 0, 0, 0, 0, DC_N148_CASINGS_OUT },
	{ "flat-wide", "f2", 0, 0, 0, 0, DC_N140_FLAT_WIDE },
	{ "items-out", "ib", 0, 0, 0, 0, DC_N140_ITEMS_OUT },
	{ "held-weapons-out", "hw", 0, 0, 0, 0, DC_N140_HELD_OUT },
	{ "shields-out", "sh", 0, 0, 0, 0, DC_N140_SHIELDS_OUT },
	{ "far-players-out", "pb", 0, 0, 0, 0, DC_N140_FAR_PLAYERS_OUT },
	{ "lod-0.7", "m7", 0, 0, 0, 0, DC_N148_LOD_70 },
#elif defined(HALO_DC_PROBE_N140_C)
	/* (the third program: the kinds' table, each kind removed at 3-4 views; PT every other particle) */
	{ "struct-near-out", "sn", 0, 0, 0, 0, DC_N140_STRUCT_NEAR_OUT },
	{ "struct-mid-out", "sm", 0, 0, 0, 0, DC_N140_STRUCT_MID_OUT },
	{ "struct-far-out", "sf", 0, 0, 0, 0, DC_N140_STRUCT_FAR_OUT },
	{ "struct-transp-out", "st", 0, 0, 0, 0, DC_N140_STRUCT_TRANSPARENT_OUT },
	{ "players-out", "pl", 0, 0, 0, 0, DC_N140_PLAYERS_OUT },
	{ "bodies-out", "bo", 0, 0, 0, 0, DC_N140_BODIES_OUT },
	{ "vehicles-out", "ve", 0, 0, 0, 0, DC_N140_VEHICLES_OUT },
	{ "scenery-out", "sc", 0, 0, 0, 0, DC_N140_SCENERY_OUT },
	{ "fp-out", "fp", 0, 0, 0, 0, DC_N140_FP_OUT },
	{ "particles-out", "pa", 0, 0, 0, 0, DC_N140_PARTICLES_OUT },
	{ "particles-half", "ph", 0, 0, 0, 0, DC_N140_PARTICLES_HALF },
	{ "systems-out", "sy", 0, 0, 0, 0, DC_N140_SYSTEMS_OUT },
	{ "decals-out", "de", 0, 0, 0, 0, DC_N140_DECALS_OUT },
	{ "sky-out", "sk", 0, 0, 0, 0, DC_N140_SKY_OUT },
	{ "hud-out", "hu", 0, 0, 0, 0, DC_N140_HUD_OUT },
#elif defined(HALO_DC_PROBE_N140_B)
	/* (the second program: the windows a runner's timeout left out of the first) */
	{ "lod-0.5", "l5", 0, 0, 0, 0, DC_N140_LOD_HALF },
	{ "far-15", "fw", 0, 0, 0, 0, DC_N140_FAR_15 },
	{ "pickups-16", "s6", 0, 0, 0, 0, DC_N140_PICKUP_16 },
#else
	{ "pickups-16", "s6", 0, 0, 0, 0, DC_N140_PICKUP_16 },
	{ "pickups-40", "s4", 0, 0, 0, 0, DC_N140_PICKUP_40 },
	{ "items-out", "ib", 0, 0, 0, 0, DC_N140_ITEMS_OUT },
	{ "held-weapons-out", "hw", 0, 0, 0, 0, DC_N140_HELD_OUT },
	{ "shields-out", "sh", 0, 0, 0, 0, DC_N140_SHIELDS_OUT },
	{ "far-players-out", "pb", 0, 0, 0, 0, DC_N140_FAR_PLAYERS_OUT },
	{ "lod-0.5", "l5", 0, 0, 0, 0, DC_N140_LOD_HALF },
	{ "far-15", "fw", 0, 0, 0, 0, DC_N140_FAR_15 },
#endif
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_PROBE_N135_AB)
	/* (PROBE, phase N135, an internal note: the effects line's owners on the console, each left
	out against the baseline: the particles' builds (render_particles.c), their groups' sorted draws
	(render_sprite.c), the decals (render.c), the sky's dome and deck (render_sky.c); DC_AB5 bits 3, 4, 5 and 7,
	HV4's, which this build does not read. With --ab-interleave window 0 is the null test and the rest are each
	against the baseline in turns, the last a closing null) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "particles not built", "pb", 0, 0, 0, 0, 1u << 3 },
	{ "particle groups not drawn", "pd", 0, 0, 0, 0, 1u << 4 },
	{ "decals not drawn", "dc", 0, 0, 0, 0, 1u << 5 },
	{ "sky not drawn", "sk", 0, 0, 0, 0, 1u << 7 },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_PROBE_N134_PREF)
	/* (PROBE, phase N134: the two-in-flight transforms' GEOM prefetch 32 bytes past the next vertex (today's), 64 or 96
	(dc_floor_kernel_sh4.S N134_PREF: DC_AB5 bits 14 and 30, which no other window table reads in this build); with
	--ab-interleave window 0 is the null test and the rest are each against the baseline in turns, the last a closing
	null) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "pref 64", "p6", 0, 0, 0, 0, 1u << 14 },
	{ "pref 96", "p9", 0, 0, 0, 0, 1u << 30 },
	{ "pref 96", "q9", 0, 0, 0, 0, 1u << 30 },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_PROBE_N121_AB)
	/* (PROBE, phase N121: disc 280's runtime defaults, side b each switched off against side a, 280's program; window 0
	the null test; with HALO_DC_PROBE_STRESS_LOOP each window one pass of the stress path) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "all looks off", "lo", 0, 0, DC_AB3_N121_RING_OFF | DC_AB3_N121_DECK_OFF | DC_AB3_N121_BAND_OFF |
	  DC_AB3_N121_WATER_OFF | DC_AB3_N121_GLOWS_OFF | DC_AB3_N121_C1_OFF | DC_AB3_N121_ZBIAS_OFF },
	{ "ring off", "ro", 0, 0, DC_AB3_N121_RING_OFF },
	{ "deck off", "do", 0, 0, DC_AB3_N121_DECK_OFF },
	{ "band off", "bo", 0, 0, DC_AB3_N121_BAND_OFF },
	{ "glows off", "go", 0, 0, DC_AB3_N121_GLOWS_OFF },
	{ "zbias off", "zo", 0, 0, DC_AB3_N121_ZBIAS_OFF },
	{ "c1 off", "co", 0, 0, DC_AB3_N121_C1_OFF },
	{ "water off", "wo", 0, 0, DC_AB3_N121_WATER_OFF },
	{ "hv off", "ho", 0, 0, DC_AB3_N121_HV_OFF },
#elif defined(HALO_DC_STALLS)
	/* (the stall breakdown: one pair of counters a window, stall_pairs) */
	{ "cycles+instructions", "s0", 0 },
	{ "dual+fpu", "s1", 0 },
	{ "dcache+icache stalls", "s2", 0 },
	{ "register+fpu stalls", "s3", 0 },
	{ "dcache+icache misses", "s4", 0 },
	{ "branch stalls+utlb", "s5", 0 },
#elif defined(HALO_DC_PRESENT_HIDE_AB)
	/* (phase N67's W, build.py --present-hide-ab: a view's preparation before its first draw, render.c; with
	--ab-interleave window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "present hide", "ph", 0, 0, DC_AB3_PRESENT_HIDE },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_GEOM_V2_AB)
	/* (phase N33, build.py --geom-v2-ab: a map converted with
	--geom-shared-positions drawn as version 1 and as version 2, each twice,
	a closing version 1) */
	{ "version 1", "b1", 0, 0, 0 },
	{ "GEOM version 2", "g1", 0, 0, DC_AB3_GEOM_V2 },
	{ "version 1", "b2", 0, 0, 0 },
	{ "GEOM version 2", "g2", 0, 0, DC_AB3_GEOM_V2 },
	{ "version 1", "b3", 0, 0, 0 },
#elif defined(HALO_DC_FP_FACING_AB)
	/* (phase N61's F1, build.py --fp-facing-ab: on a map converted with
	--trim-fp-facing, the first person's marked meshlets drawn as any, and
	tested and left out where they face away, twice, between three
	baselines) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "first person facing", "fa", 0, 0, DC_AB3_FP_FACING },
	{ "baseline", "b2", 0, 0, 0 },
	{ "first person facing", "fb", 0, 0, DC_AB3_FP_FACING },
	{ "baseline", "b3", 0, 0, 0 },
#elif defined(HALO_DC_FAR_COVER_AB)
	/* (the far-scenery task, build.py --far-cover-ab: on a map converted with --trim-far-cover twin; with
	--ab-interleave window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "far cover-safe", "fv", 0, 0, DC_AB3_FAR_COVER },
	{ "level hysteresis", "lh", 0, 0, DC_AB3_LOD_HYSTERESIS },
	{ "far cover-safe and hysteresis", "vh", 0, 0, DC_AB3_FAR_COVER | DC_AB3_LOD_HYSTERESIS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FP_BAKED_AB)
	/* (phase N61, build.py --fp-baked-ab: on a map converted with
	--trim-fp-baked twin, the quarter-view first person drawn from its baked
	twins, interleaved with the baseline: --ab-interleave) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "first person baked", "bk", 0, 0, DC_AB3_FP_BAKED },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_FP_SCREEN_AB)
	/* (phase N67's TF, build.py --fp-screen-ab: the first person's screen
	from its records, interleaved with the baseline: --ab-interleave) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "first person screen", "fv", 0, 0, DC_AB3_FP_SCREEN },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_FP_STENCIL_AB)
	/* (build.py --fp-stencil-ab: a first-person transparent's two stencil
	passes made one by depth, interleaved with the baseline: --ab-interleave) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "first person stencil", "sx", 0, 0, DC_AB3_FP_STENCIL },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
	/* (phase N51, build.py --fk-two-in-flight-ab: the floor kernels with two
	vertices in flight, twice, between three baselines) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "two in flight", "f1", 0, 0, DC_AB3_FK_TWO },
	{ "baseline", "b2", 0, 0, 0 },
	{ "two in flight", "f2", 0, 0, DC_AB3_FK_TWO },
	{ "baseline", "b3", 0, 0, 0 },
#elif defined(HALO_DC_TIER_B_AB)
	/* (phase N8b's tier B, build.py --tier-b-ab: the baselines today's
	levels, tier B between them; the map is the disc's own, tier B's:
	an internal note) */
	{ "baseline", "b1", 0, DC_AB2_TIER_B_OFF },
	{ "tier B", "tb", 0, 0 },
	{ "baseline", "b2", 0, DC_AB2_TIER_B_OFF },
#elif defined(HALO_DC_HUD_PANELS_AB)
	/* (phase N6's 3c, build.py --hud-ab: an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "panels kept", "pn", 0, DC_AB2_HUD_PANELS },
	{ "one write", "ow", 0, DC_AB2_HUD_BATCH },
	{ "panels kept, one write", "po", 0, DC_AB2_HUD_PANELS | DC_AB2_HUD_BATCH },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_DECALS_SHARED_LIFE_AB)
	/* (phase N42, build.py --decals-shared-life-ab: the decals' life shared by the views, decals.c; the
	third window is the second's again, not a baseline: the decals the switch retired stay gone) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "decals life shared", "sl", 0, 0, DC_AB3_DECALS_SHARED_LIFE },
	{ "decals life shared, closing", "s2", 0, 0, DC_AB3_DECALS_SHARED_LIFE },
#elif defined(HALO_DC_NATIVE_FLARES_AB)
	/* (phase N45, build.py --native-flares-ab: the lens flares drawn natively, then with the occlusion fix;
	rasterizer_xbox_widgets.c, dc_xbox_native.c, rasterizer_lights.c; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "native flares", "nf", 0, 0, DC_AB3_NATIVE_FLARES },
	{ "native flares and occlusion", "fo", 0, 0, DC_AB3_NATIVE_FLARES | DC_AB3_FLARE_OCCLUSION },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SPLIT_EFFECTS_AB)
	/* (phase N62, build.py --split-effects-ab: the light cones beyond the cone distance not drawn, then the lens flares
	not drawn, at 3 or 4 views; dc_xbox_native.c, render.c; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "cones near only", "cn", 0, 0, DC_AB3_SPLIT_CONES },
	{ "flares not drawn", "nf", 0, 0, DC_AB3_SPLIT_FLARES },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_CUTS_AB)
	/* (build.py --cuts-ab, an internal note: every 3-4-view cut off, then all on, then off again; with
	--ab-interleave the first window is the null test against the last) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "cuts at 3-4 views", "ct", 0, 0, DC_AB3_SPLIT_CONES | DC_AB3_SPLIT_FLARES | DC_AB3_SPLIT_GLOW | DC_AB3_SPLIT_DETAIL |
		DC_AB3_SPLIT_FP },
	/* (2026-11-10: the detail pass alone, the cost of keeping it, the project plan D70) */
	{ "detail pass out", "dt", 0, 0, DC_AB3_SPLIT_DETAIL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_NATIVE_DECALS_AB)
	/* (phase N42, build.py --native-decals-ab: the decals drawn from the retained list,
	rasterizer_xbox_decals.c and dc_decals.c) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "decals retained", "nd", 0, 0, DC_AB3_NATIVE_DECALS },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_KING_BATCH_AB)
	/* (phase N6's follow-on for N31, build.py --king-ab: King of the Hill's
	boundary in one submit, game_engine_king.c) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "hill boundary in one submit", "kb", 0, 0, DC_AB3_KING_BATCH },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_SMALL_WINS_3_AB)
	/* (small-wins step 12, build.py --small-wins-3-ab: four of N30's items, an internal note) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "collision log off", "cl", 0, 0, DC_AB3_COLLISION_LOG_OFF },
	{ "antenna math", "am", 0, 0, DC_AB3_ANTENNA_MATH },
	{ "clear quad", "cq", 0, 0, DC_AB3_CLEAR_QUAD },
	{ "fade by matrix", "fm", 0, 0, DC_AB3_FADE_KERNEL },
	{ "all four", "a4", 0, 0,
	  DC_AB3_COLLISION_LOG_OFF | DC_AB3_ANTENNA_MATH | DC_AB3_CLEAR_QUAD | DC_AB3_FADE_KERNEL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_4_AB)
	/* (small-wins step 17, build.py --small-wins-4-ab: N37's counted items, an internal note) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "set-up once a frame", "so", 0, 0, DC_AB3_SETUP_ONCE },
	{ "teleporter index", "ti", 0, 0, DC_AB3_TELEPORTER_INDEX },
	{ "set-up once and teleporter index", "st", 0, 0, DC_AB3_SETUP_ONCE | DC_AB3_TELEPORTER_INDEX },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_5_AB)
	/* (small-wins step 18, build.py --small-wins-5-ab: N43's find E, an internal note) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "lights skip", "ls", 0, 0, DC_AB3_LIGHTS_SKIP },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_6_AB)
	/* (small-wins step 19, build.py --small-wins-6-ab: N52's counted items, an internal note) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "glyph cache", "gc", 0, 0, DC_AB3_GLYPH_CACHE },
	{ "crosshair name every other frame", "cs", 0, 0, DC_AB3_CROSSHAIR_STAGGER },
	{ "nav points every other frame", "ns", 0, 0, DC_AB3_NAV_STAGGER },
	{ "all four", "a4", 0, 0,
	  DC_AB3_GLYPH_CACHE | DC_AB3_CROSSHAIR_STAGGER | DC_AB3_NAV_STAGGER },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_7_AB)
	/* (small-wins step 20, build.py --small-wins-7-ab: the 2026-11-02 list, an internal note; with
	--ab-interleave window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "occlusion batch", "ob", 0, 0, DC_AB3_OCCLUSION_BATCH },
	{ "material slot", "ms", 0, 0, DC_AB3_MATERIAL_SLOT },
	{ "digest prefetch", "dp", 0, 0, DC_AB3_DIGEST_PREFETCH },
	{ "sprite cull", "xs", 0, DC_AB2_SPRITE_CULL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_STRUCTURE_LIST_AB)
	/* (phase N48, build.py --structure-list-ab: the structure's retained draw list; with --ab-interleave window 0 is
	the null test and the list's windows are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "structure list", "nl", 0, 0, DC_AB3_STRUCTURE_LIST },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SOUND_ITEMS_AB)
	/* (phase N50's sound items, build.py --sound-items-ab: each on alone against the baseline in turns, with
	--ab-interleave, whose window 0 is the null test; the sound line is the console's, Flycast counts the work. Six
	rows are what the A/B QR code holds: --sound-items-all-ab has the two sums) */
#if defined(HALO_DC_PROBE_N131_SETTLE_AB)
	/* PROBE (phase N131, --sound-items-ab --probe-define HALO_DC_PROBE_N131_SETTLE_AB): N50's B alone against the
	baseline, interleaved, window 0 the null test (the FL fight's settling units: 1.1 model ms a frame at 4 views) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sound settling unit memo", "bs", 0, 0, DC_AB3_SOUND_SETTLE },
#elif defined(HALO_DC_SOUND_SND2_AB)
	/* (phase SND2, build.py --sound-snd2-ab, the ARM7 driver on in every window: N50's C as built (its wait 20 ms
	from the update's end, about 30 under KOS's 100 Hz tick), C on a fixed 20 ms clock, that with the prompt wake,
	the clock at 30 ms (C's real rate) with the prompt wake, every other update on today's 10 ms clock left out
	unless a new sound came (h2), that with no update left out while a stream's queue is near its end (hc), C's idle
	voice stopped once alone, and N50's B; each against the baseline in turns,
	window 0 the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sound update every 20 ms", "c2", 0, 0, DC_AB3_SOUND_UPDATE_20 },
	{ "sound update on a 20 ms clock", "g2", 0, 0, DC_AB3_SOUND_UPDATE_20 | DC_AB3_SOUND_GRID },
	/* (gp, the 20 ms clock with the prompt wake, and g3, the 30 ms clock with it, were read on 2026-11-14
	(dd827603) and left out: the prompt wake brought the fight's updates back to 1,354 of 1,450) */
	{ "sound half the updates on the 10 ms clock", "h2", 0, 0, DC_AB3_SOUND_UPDATE_20 | DC_AB3_SOUND_HALF },
	{ "sound half the updates, none left out near a queue's end", "hc", 0, 0,
	  DC_AB3_SOUND_UPDATE_20 | DC_AB3_SOUND_HALF | DC_AB3_SOUND_CLOSE },
	{ "sound idle voice stopped once", "is", 0, 0, DC_AB3_SOUND_IDLE_ONCE },
	{ "sound settling unit memo", "bs", 0, 0, DC_AB3_SOUND_SETTLE },
#elif defined(HALO_DC_SOUND_ARM7_AB) && defined(HALO_DC_SOUND_ARM7_AB_CLOSING)
	/* (phase A2, build.py --sound-arm7-ab-closing: the driver alone against the baseline, in plain windows with the
	closing baseline, for a scene of its own (the maintainer, 11-11: Damnation's 4-view CTF, whose sound line is 2.5 times
	Blood Gulch's)) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sound by the ARM7", "a7", 0, 0, DC_AB3_SOUND_ARM7 },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_SOUND_ARM7_AB)
	/* (phase A2, build.py --sound-arm7-ab: our ARM7 driver's ops in place of the SH-4's transfers, alone and with
	N50's C; each window against the baseline in turns, window 0 the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sound update every 20 ms", "c2", 0, 0, DC_AB3_SOUND_UPDATE_20 },
	{ "sound by the ARM7", "a7", 0, 0, DC_AB3_SOUND_ARM7 },
	{ "sound by the ARM7, 20 ms", "ac", 0, 0, DC_AB3_SOUND_ARM7 | DC_AB3_SOUND_UPDATE_20 },
#elif defined(HALO_DC_SOUND_CEILING_AB)
	/* (N97's probe, build.py --sound-ceiling-ab: what an ARM7 driver could take off the SH-4 at most. "ck": every
	voice moved on by the clock with no channel (no feeding, position reads or commands: silent), what the SH-4
	would still do; "c2": N50's C alone; "k2": both, the floor with the update's rate halved) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sound update every 20 ms", "c2", 0, 0, DC_AB3_SOUND_UPDATE_20 },
	{ "sound clock only", "ck", 0, 0, DC_AB3_SOUND_CLOCK_ONLY },
	{ "sound clock only, 20 ms", "k2", 0, 0, DC_AB3_SOUND_CLOCK_ONLY | DC_AB3_SOUND_UPDATE_20 },
#elif defined(HALO_DC_SOUND_ITEMS_AB_ALL)
	{ "baseline", "b1", 0, 0, 0 },
	{ "sound F, K, D and B", "q4", 0, 0,
		DC_AB3_SOUND_CACHE_DMA | DC_AB3_SOUND_LONG_LEAD | DC_AB3_SOUND_GAINS | DC_AB3_SOUND_SETTLE },
	{ "sound F, K, D, B and C", "a5", 0, 0,
		DC_AB3_SOUND_CACHE_DMA | DC_AB3_SOUND_LONG_LEAD | DC_AB3_SOUND_GAINS | DC_AB3_SOUND_SETTLE |
		DC_AB3_SOUND_UPDATE_20 },
#else
	{ "baseline", "b1", 0, 0, 0 },
	{ "sound cache by DMA", "fd", 0, 0, DC_AB3_SOUND_CACHE_DMA },
	{ "sound long lead", "kl", 0, 0, DC_AB3_SOUND_LONG_LEAD },
	{ "sound gains on change", "dg", 0, 0, DC_AB3_SOUND_GAINS },
	{ "sound settling unit memo", "bs", 0, 0, DC_AB3_SOUND_SETTLE },
	{ "sound update every 20 ms", "c2", 0, 0, DC_AB3_SOUND_UPDATE_20 },
#endif
#elif defined(HALO_DC_ITEM_INDEX_AB)
	/* (N67 K1, build.py --item-index-ab: the item slots kept in both windows; with --ab-interleave window 0 is the
	null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "item index", "ix", 0, 0, DC_AB3_ITEM_INDEX },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_N131_AB)
	/* (N131, build.py --small-wins-n131-ab: SKY and HVB each alone against the baseline; with --ab-interleave window 0 is
	the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sky strips", "ks", 0, 0, DC_AB3_SKY_STRIPS },
	{ "hv birth prefilter", "hp", 0, 0, DC_AB3_HV_BIRTH_PREFILTER },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_8_AB)
	/* (small-wins step 21, build.py --small-wins-8-ab: the second batch of the 2026-11-02 list; with --ab-interleave
	window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "lights once", "lo", 0, 0, DC_AB3_LIGHTS_ONCE },
	{ "sphere memo", "sm", 0, 0, DC_AB3_SPHERE_MEMO },
	{ "marker memo", "mm", 0, 0, DC_AB3_MARKER_MEMO },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_STATIC_LIGHT_MEMO_AB)
	/* (N88 L1, build.py --static-light-memo-ab: the static light memo against the baseline; with --ab-interleave
	window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "static light memo", "l1", 0, 0, DC_AB3_STATIC_LIGHT_MEMO },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_GLYPH_CACHE_AB)
	/* (N87, build.py --glyph-cache-ab: small-wins step 19's glyph cache alone against the baseline, today's defaults
	in both; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "glyph cache", "gc", 0, 0, DC_AB3_GLYPH_CACHE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_VIEW_TILES_KEPT_AB)
	/* (N87, build.py --view-tiles-kept-ab: the views' tile matrices kept against the baseline; with --ab-interleave
	window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "view tiles kept", "v1", 0, 0, DC_AB3_VIEW_TILES_KEPT },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_HUD_HALF_RATE_AB)
	/* (HA, build.py --hud-half-rate-ab: the HUD at half rate at 4 views against the baseline; with --ab-interleave
	window 0 is the null test; then it on and a null, three times; the flags5 word here is dc_hha_flags's (ab_slice_flags
	moves it); bit 31 the nulls' own. --hud-half-rate-ab-nulls: the same windows, every one the baseline) */
#ifdef HALO_DC_HUD_HALF_RATE_AB_NULLS
#define HHA_AB_ON (1u << 31)
#else
#define HHA_AB_ON DC_HHA_ON
#endif
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "hud half rate", "h1", 0, 0, 0, 0, HHA_AB_ON },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "hud half rate", "h2", 0, 0, 0, 0, HHA_AB_ON },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
	{ "hud half rate", "h3", 0, 0, 0, 0, HHA_AB_ON },
	{ "null", "n3", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_HUD_RETAINED_WIDE_AB)
	/* (NH-W, build.py --hud-retained-wide-ab: the weapon interface and unit panel kept whole against the baseline; with
	--ab-interleave window 0 is the null test; then it on and a null, three times; the flags5 word here is dc_hudw_flags's
	(ab_slice_flags moves it); bit 31 the nulls' own) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "hud retained wide", "h1", 0, 0, 0, 0, DC_HUDW_ON },
	{ "null", "n1", 0, 0, 0, 0, 1u << 31 },
	{ "hud retained wide", "h2", 0, 0, 0, 0, DC_HUDW_ON },
	{ "null", "n2", 0, 0, 0, 0, 1u << 31 },
	{ "hud retained wide", "h3", 0, 0, 0, 0, DC_HUDW_ON },
	{ "null", "n3", 0, 0, 0, 0, 1u << 31 },
#elif defined(HALO_DC_HUD_RUN_COPY_AB)
	/* (N52 #12, build.py --hud-run-copy-ab: the HUD's run copy against the baseline; with --ab-interleave window 0
	is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "hud run copy", "h1", 0, 0, DC_AB3_HUD_RUN_COPY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_NAV_METER_OFF_AB)
	/* (phase NAV, build.py --nav-meter-off-ab: the nav points' distance readout off against the baseline; with
	--ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "nav meter off", "nm", 0, 0, DC_AB3_NAV_METER_OFF },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_METER_BAKE_CACHE_AB)
	/* (phase MG, build.py --meter-bake-cache-ab: the meters' kept and patched bakes against the baseline; with
	--ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "meter bake cache", "mg", 0, 0, DC_AB3_METER_BAKE_CACHE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_HUD_TEXT_QUADS_AB)
	/* (N90, build.py --hud-text-quads-ab: the HUD's text quads kept against the baseline; with --ab-interleave window
	0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "hud text quads", "tq", 0, 0, DC_AB3_HUD_TEXT_QUADS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OCCLUSION_STILL_AB)
	/* (N94 H0, build.py --occlusion-still-ab: a still hidden object's verdict kept against the baseline; with
	--ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "occlusion still", "h0", 0, 0, DC_AB3_OCCLUSION_STILL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_LEAN_SMALL_AB)
	/* (phase S, build.py --lean-small-ab: the lean draw of plain objects after the view's lighting loop, and the
	two loops alone, each against the baseline; with --ab-interleave window 0 is the null test. The first programs'
	third window, the lean draw in one loop (DC_AB3_LEAN_ONE_LOOP, "s1"), lost at CTF 4p and 2p) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "lean small draw", "sd", 0, 0, DC_AB3_LEAN_SMALL },
	{ "two loops alone", "s2", 0, 0, DC_AB3_LEAN_SMALL | DC_AB3_LEAN_LOOPS_ONLY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_WALK_KEPT_AB)
	/* (N93, build.py --walk-kept-ab: the structure's kept walks against the baseline; with --ab-interleave window 0
	is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "walk kept", "wk", 0, 0, DC_AB3_WALK_KEPT },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PVR_TABLE_FOG_AB)
	/* (N111, build.py --pvr-table-fog-ab: the structure's fog by the PVR's table against the baseline, without and
	with R (--fk-range-two: without it the detail range's transforms take the fog pair at no density, the probe's
	cost); with --ab-interleave window 0 is the null test) */
#if defined(HALO_DC_PVR_TABLE_FOG_AB_ALT)
	/* (--pvr-table-fog-ab-alt, the maintainer 2026-11-18: D178 off and on in turns, off first and last, for a steadier
	reading than one window each) */
	{ "off", "o1", 0, 0, 0 },
	{ "on", "n1", 0, 0, DC_AB3_PVR_TABLE_FOG | DC_AB3_FK_RANGE_TWO },
	{ "off", "o2", 0, 0, 0 },
	{ "on", "n2", 0, 0, DC_AB3_PVR_TABLE_FOG | DC_AB3_FK_RANGE_TWO },
	{ "off", "o3", 0, 0, 0 },
	{ "on", "n3", 0, 0, DC_AB3_PVR_TABLE_FOG | DC_AB3_FK_RANGE_TWO },
	{ "off", "o4", 0, 0, 0 },
#else
	{ "baseline", "b1", 0, 0, 0 },
	{ "table fog", "tf", 0, 0, DC_AB3_PVR_TABLE_FOG },
	{ "table fog, R", "tr", 0, 0, DC_AB3_PVR_TABLE_FOG | DC_AB3_FK_RANGE_TWO },
	{ "baseline", "b2", 0 },
#endif
#elif defined(HALO_DC_WALK_KEPT_BIG_AB)
	/* (phase KS, build.py --walk-kept-big-ab: walk-kept's twice-size tables against the baseline, --walk-kept on in both;
	with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "walk kept big", "kb", 0, 0, DC_AB3_WALK_KEPT_BIG },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_STILL_NODES_AB)
	/* (N107, build.py --still-nodes-ab: a still object's node matrices kept, against the baseline, with the closing
	baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "still nodes", "sn", 0, 0, DC_AB3_STILL_NODES },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OCCLUSION_LARGE_OBJECTS_AB)
	/* (phase OT, build.py --occlusion-large-objects-ab: the object occlusion test for objects up to a radius of 10;
	with --ab-interleave window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "large objects", "o1", 0, 0, DC_AB3_OCCLUSION_LARGE_OBJECTS },
	{ "large objects", "o2", 0, 0, DC_AB3_OCCLUSION_LARGE_OBJECTS },
#elif defined(HALO_DC_OCCLUSION_MERGED_SPHERES_AB)
	/* (phase OTA, build.py --occlusion-merged-spheres-ab: an object whose sphere passes the cap only with its children
	merged in tested as its parts; with --ab-interleave window 0 is the null test and the rest are each against the
	baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "merged spheres", "m1", 0, 0, DC_AB3_OCCLUSION_MERGED_SPHERES },
	{ "merged spheres", "m2", 0, 0, DC_AB3_OCCLUSION_MERGED_SPHERES },
#elif defined(HALO_DC_STILL_FIXTURES_AB)
	/* (phase FS's FT, build.py --still-fixtures-ab: a still light fixture's type update and device export not run,
	against the baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "still fixtures", "sf", 0, 0, DC_AB3_STILL_FIXTURES },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_VMU_PROFILER_AB) && defined(HALO_DC_VMU_SCORES_AB)
	/* (phase VMU, build.py --vmu-profiler-ab --vmu-scores-ab: both on in the windows "v1" and "v2", as a playtest build
	has them, against the baselines. The sound counters in the log's "vmu-sound:" lines say whether the sound thread's
	gaps and underruns follow the VMU work) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "vmu both", "v1", 0, 0, 0, DC_AB4_VMU_PROFILER | DC_AB4_VMU_SCORES },
	{ "baseline", "b2", 0 },
	{ "vmu both", "v2", 0, 0, 0, DC_AB4_VMU_PROFILER | DC_AB4_VMU_SCORES },
	{ "baseline", "b3", 0 },
#elif defined(HALO_DC_CAMO_REFRACTION_AB)
	/* (phase CAMO, build.py --camo-refraction-ab: the camouflage's refraction against today's rim, with the closing
	baseline: 0 where nobody is camouflaged) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "camo refraction", "cr", 0, 0, DC_AB3_CAMO_REFRACTION },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_CAMO_COPY_AB)
	/* (phase CAMO, build.py --camo-copy-ab: where the refraction's time goes, a cloak in view. The refraction (64 x 64,
	uncached); the copy with today's rim drawn; the refraction with nothing copied; read and not written; a quarter of
	the reads; read through the cache; both; the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "camo refraction", "cr", 0, 0, DC_AB3_CAMO_REFRACTION },
	{ "copy only", "co", 0, 0, DC_AB3_CAMO_REFRACTION | DC_AB3_CAMO_COPY_ONLY },
	{ "draw only", "do", 0, 0, DC_AB3_CAMO_REFRACTION | DC_AB3_CAMO_COPY_NONE },
	{ "reads only", "ro", 0, 0, DC_AB3_CAMO_REFRACTION | DC_AB3_CAMO_COPY_NO_WRITE },
	{ "32 x 32 reads", "cs", 0, 0, DC_AB3_CAMO_REFRACTION | DC_AB3_CAMO_COPY_SMALL },
	{ "cached reads", "cc", 0, 0, DC_AB3_CAMO_REFRACTION | DC_AB3_CAMO_COPY_CACHED },
	{ "32 x 32 cached", "sc", 0, 0, DC_AB3_CAMO_REFRACTION | DC_AB3_CAMO_COPY_SMALL | DC_AB3_CAMO_COPY_CACHED },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_VMU_PROFILER_AB)
	/* (phase VMU, build.py --vmu-profiler-ab: the dev profiler's frame hook, thread and VMU writes in the second window
	only, against the baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "vmu profiler", "vp", 0, 0, 0, DC_AB4_VMU_PROFILER },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_VMU_SCORES_AB)
	/* (phase VMU, build.py --vmu-scores-ab: the match scores' hook, thread and VMU writes in the second window only,
	against the baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "vmu scores", "vs", 0, 0, 0, DC_AB4_VMU_SCORES },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TOUCH_MARKS_AB)
	/* (phase W, build.py --touch-marks-ab: the touch marks' skip, then with W2's backoff, against the baseline, with
	the closing baseline. Every window sets the marks: the getter's store is in the baseline too) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "touch marks", "tm", 0, 0, DC_AB3_TOUCH_MARKS },
	{ "marks + backoff", "tb", 0, 0, DC_AB3_TOUCH_MARKS | DC_AB3_TOUCH_BACKOFF },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_BOUNDS_FIRST_AB)
	/* (N107, build.py --bounds-first-ab: collision's object loops on the bounds cache before the mark, against the
	baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "bounds first", "bf", 0, 0, DC_AB3_BOUNDS_FIRST },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FOG_LAZY_AB)
	/* (N104, build.py --fog-lazy-ab: the planar fog's colours only for the positions the runs use, against the
	baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "fog lazy", "lf", 0, 0, DC_AB3_FOG_LAZY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_DECALS_LIFE_SCALE_AB)
	/* (phase DSP's D1, build.py --decals-life-scale-ab: the decals' shared life scaled at 3-4 views, decals.c. The
	decals it retires do not come back, so three windows regrow them (45 s at 4 views is 675 frames) before the
	closing baseline. --decals-life-scale-ab-null: the same table with the scaled window's bit 0, the same code, for
	the window-by-window null at the same game time (the fight is deterministic; the decals are not in its hash)) */
	{ "baseline", "b1", 0, 0, 0 },
#ifdef HALO_DC_DECALS_LIFE_SCALE_AB_NULL
	{ "decals life nulled", "ls", 0, 0, 0 }, /* (the same length as the name below: the same layout) */
#else
	{ "decals life scaled", "ls", 0, 0, DC_AB3_DECALS_LIFE_SCALE },
#endif
	{ "regrowing 1", "r1", 0, 0, 0 },
	{ "regrowing 2", "r2", 0, 0, 0 },
	{ "regrowing 3", "r3", 0, 0, 0 },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_FLARES_PREP_OFF_AB)
	/* (N106, build.py --flares-prep-off-ab: the flares' parameters not made where they are not drawn, against the
	baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "flares prep off", "fs", 0, 0, DC_AB3_FLARES_PREP_OFF },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PARTICLE_RUNS_AB)
	/* (phase DUDP's DP, build.py --particle-runs-ab: a particle system type's particles of one state as one sprite
	build, against the baseline; with --ab-interleave the null test and it) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "particle runs", "dp", 0, 0, DC_AB3_PARTICLE_RUNS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_CONTRAIL_STRIP_AB)
	/* (phase DUDP, build.py --contrail-strip-ab: a contrail as one TA strip, against the baseline; with
	--ab-interleave the null test and it) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "contrail strip", "cs", 0, 0, DC_AB3_CONTRAIL_STRIP },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FRUSTUM_KERNEL_AB)
	/* (phase CF, build.py --frustum-kernel-ab: the rendered clusters' frustums by the conservative kernel; with
	--ab-interleave window 0 is the null test, the closing window a null; its nulls program turns none on) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "frustum kernel", "f1", 0, 0, 0, 0, DC_AB5_FRUSTUM_KERNEL },
	{ "frustum kernel", "f2", 0, 0, 0, 0, DC_AB5_FRUSTUM_KERNEL },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_HV4_NULL },
#elif defined(HALO_DC_UNLIT_RUNS_AB)
	/* (phase DUDP's DU, build.py --unlit-runs-ab: a run of dynamic unlit draws by one set-up, against the baseline,
	with the closing baseline; with --ab-interleave the null test and it) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "unlit runs", "du", 0, 0, DC_AB3_UNLIT_RUNS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_FUSED_VIEW_AB)
	/* (phase V, build.py --transparent-fused-view-ab: stage 1's view and glass shapes by the fused body, against the
	baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "fused view", "fv", 0, 0, DC_AB3_FUSED_VIEW },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_NEAR_CORNERS_AB)
	/* (NC1, build.py --near-corners-ab: a structure meshlet's crossing triangles' clip space for their corners only,
	against the baseline, with the closing baseline; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "near corners", "nc", 0, 0, DC_AB3_NEAR_CORNERS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_CROSSINGS_KERNEL_AB)
	/* (NC2, build.py --crossings-kernel-ab: the structure's kept crossings' geometry once for every pass, against the
	baseline, with the closing baseline; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "crossings kernel", "ck", 0, 0, DC_AB3_CROSSINGS_KERNEL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PORTAL_KERNEL_AB)
	/* (VH and VP, build.py --portal-kernel-ab: the walk's links and hulls in assembly, and with them the prune, against
	the baseline, with the closing baseline; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "portal hulls", "vh", 0, 0, DC_AB3_PORTAL_HULLS },
	{ "hulls and prune", "vp", 0, 0, DC_AB3_PORTAL_HULLS | DC_AB3_VISIBILITY_PRUNE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_BOUNDS_WALK_AB)
	/* (BW, build.py --bounds-walk-ab: the bounds walk against the path walk (VH on in both), with the closing baseline;
	with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "bounds walk", "bw", 0, 0, DC_AB3_BOUNDS_WALK },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_DETAIL_LAZY_AB)
	/* (D1+D3, build.py --detail-lazy-ab: the detail runs cut first, the keys for their positions only, against the
	baseline, with the closing baseline; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "detail lazy", "dl", 0, 0, DC_AB3_DETAIL_LAZY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_KEPT_LAZY_AB)
	/* (N105, build.py --kept-lazy-ab: a model meshlet's crossing triangles' clip space for their corners only, against
	the baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "kept lazy", "kl", 0, 0, DC_AB3_KEPT_LAZY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_GEOM_PIECES_AB)
	/* (phase G1, build.py --geom-pieces-ab: the pieces' table read, on a map converted with --trim-geom-pieces, against
	the baseline that reads none, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "geom pieces", "gp", 0, 0, DC_AB3_GEOM_PIECES },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SKY_STRIP_DECK_AB)
	/* (phase BD280, build.py --sky-strip-deck-ab: the sky's ring strip and cloud deck drawn, on maps that carry both,
	against neither, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sky ring + deck", "sd", 0, 0, DC_AB3_SKY_STRIP_DECK },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SHIELD_BAND_AB)
	/* (phase BD280, build.py --shield-band-ab: the band composite drawn against the shaders' stand-in) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "shield band", "sb", 0, 0, DC_AB3_SHIELD_BAND },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_WATER_RIPPLE_AB)
	/* (phase BD280, build.py --water-ripple-ab: the water's two ripple passes drawn against none) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "water ripple", "wr", 0, 0, DC_AB3_WATER_RIPPLE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_HV_PIECES_AB)
	/* (phase HPB, build.py --hv-pieces-ab: on maps converted --with hv,hvp, HV's meshlet sets on in every window, and HVPS's
	piece sets read (the lookup and the AND) in the windows that name them; as HV's A/B: the null test, two windows, a closing
	null by a bit nothing reads) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "hv pieces", "hp", 0, 0, DC_AB3_HV_PIECES },
	{ "hv pieces", "hp2", 0, 0, DC_AB3_HV_PIECES },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_HV4_NULL },
#elif defined(HALO_DC_HV_AB)
	/* (phase HV2, build.py --hv-ab: the map's HVIS read, on a map converted --with hv, and a view in a baked box
	passing over what its cell's set drops, against the baseline that draws every meshlet, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "hv", "hv", 0, 0, DC_AB3_HV },
	/* (port, BD285: with --ab-interleave a window whose switches are window 0's is not run, so the closing baseline "b2" never was:
	the program read the null test and one HV window. The second HV window and a closing null by a bit nothing reads, as HV4's A/B has them) */
	{ "hv", "hv2", 0, 0, DC_AB3_HV },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_HV4_NULL },
#elif defined(HALO_DC_FP_FADE_ONCE_AB)
	/* (S1's fade once a piece, build.py --fp-fade-once-ab: against S1's lean draw; with --ab-interleave window 0 is the
	null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "fp fade once", "fo", 0, 0, DC_AB3_FP_FADE_ONCE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FP_GROUP_AB)
	/* (S1's grouped draw, build.py --fp-group-ab: a view's screen pieces drawn together, against S1's lean draw one by
	one; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "fp screens grouped", "fg", 0, 0, DC_AB3_FP_GROUP },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FP_LEAN_AB)
	/* (S1, build.py --fp-lean-ab: the first person's screens by the lean path, and (with --fp-hide-views N) the screens
	not drawn, the bound, each against the baseline; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "fp lean screens", "fl", 0, 0, DC_AB3_FP_LEAN },
#ifdef HALO_DC_FP_HIDE_VIEWS
	{ "screens hidden", "zs", 0, 0, DC_AB3_FP_HIDE_SCREENS },
#endif
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FP_PARTS_AB)
	/* (FPX's probe, build.py --fp-parts-ab: the first person's parts left out one at a time at --fp-hide-views views or
	more, then all of it, between baselines) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "arms hidden", "ah", 0, 0, DC_AB3_FP_HIDE_ARMS },
	{ "weapon hidden", "wh", 0, 0, DC_AB3_FP_HIDE_WEAPON },
	{ "screens hidden", "sh", 0, 0, DC_AB3_FP_HIDE_SCREENS },
	{ "pose frozen", "pf", 0, 0, DC_AB3_FP_POSE_FROZEN },
	{ "fp hidden", "fh", 0, 0, DC_AB3_FP_HIDE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FP_LIVE_1VIEW_AB)
	/* (phase FPR2, build.py --fp-live-1view-ab: at 1 view the redesigned first person lit live, against it baked, with
	the closing baseline) */
	{ "baked", "b1", 0, 0, 0 },
	{ "fp live 1 view", "fl", 0, 0, DC_AB3_FP_LIVE_1VIEW },
	{ "baked", "b2", 0 },
#elif defined(HALO_DC_FP_HIDE_AB)
	/* (FPH, build.py --fp-hide-ab: the first person's arms and weapon not drawn at --fp-hide-views views or more, against
	the baseline, with the closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "fp hidden", "fh", 0, 0, DC_AB3_FP_HIDE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_NEAR_BY_VERTEX_AB)
	/* (N103, build.py --near-by-vertex-ab: the near walk chosen by vertex alone, against the baseline, with the
	closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "near by vertex", "nv", 0, 0, DC_AB3_NEAR_BY_VERTEX },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SKY_SKIP_AB)
	/* (DAM1, build.py --sky-skip-ab: the listed maps' sky not drawn (the project plan D96) against the baseline, with the
	closing baseline) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sky skip", "sk", 0, 0, DC_AB3_SKY_SKIP },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_MESHLET_BOXES_AB)
	/* (N103, build.py --meshlet-boxes-ab: the structure meshlets' boxes, the near walk chosen by vertex, the fog
	fold's tables, and all three, each against the baseline; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "meshlet boxes", "mb", 0, 0, DC_AB3_MESHLET_BOXES },
	{ "near by vertex", "nv", 0, 0, DC_AB3_NEAR_BY_VERTEX },
	{ "fog fold table", "ft", 0, 0, DC_AB3_FOG_FOLD_TABLE },
	{ "all three", "a3", 0, 0, DC_AB3_MESHLET_BOXES | DC_AB3_NEAR_BY_VERTEX | DC_AB3_FOG_FOLD_TABLE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SPLIT_LOD_SCALE_AB)
	/* (phase L, build.py --split-lod-scale-ab: the 3-4-view level-of-detail scale against the baseline; with
	--ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "lod scale", "ls", 0, 0, DC_AB3_SPLIT_LOD_SCALE },
#if defined(HALO_DC_SPLIT_LOD_SCALE_REPEAT)
	/* (--split-lod-scale-repeat: the candidate in two more windows, each against the baseline over its own span, for a
	scene that moves: the fight) */
	{ "lod scale 2", "l2", 0, 0, DC_AB3_SPLIT_LOD_SCALE },
	{ "lod scale 3", "l3", 0, 0, DC_AB3_SPLIT_LOD_SCALE },
#endif
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_20_AB)
	/* (small-wins step 20, build.py --small-wins-20-ab: each on alone against the baseline; with --ab-interleave
	window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "frustum camera once", "f0", 0, 0, DC_AB3_FRUSTUM_CAMERA_ONCE },
	{ "objects walked once", "o0", 0, 0, DC_AB3_OBJECTS_WALKED_ONCE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_WINS_22_AB)
	/* (small-wins step 22, build.py --small-wins-22-ab: each on alone against the baseline; with --ab-interleave
	window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "transparent empty fast", "e7", 0, 0, DC_AB3_TRANSPARENT_EMPTY_FAST },
	{ "occlusion one in eight", "o2", 0, 0, DC_AB3_OCCLUSION_EIGHT },
	{ "popcount inline", "p1", 0, 0, DC_AB3_POPCOUNT_INLINE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OCCLUSION_GRID_64_AB)
	/* (phase OG, build.py --occlusion-grid-64-ab: the grid table 64 slots a view against 16 in one program, both with the
	trimmed slots; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "occlusion grid 64", "og", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (2)", "o2", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (3)", "o3", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (4)", "o4", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (5)", "o5", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (6)", "o6", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (7)", "o7", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (8)", "o8", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (9)", "o9", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (10)", "oa", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (11)", "ob", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "occlusion grid 64 (12)", "oc", 0, 0, DC_AB3_OCCLUSION_GRID_64 },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_MATRIX_UNROLLED_AB)
	/* (N100 K1, build.py --matrix-unrolled-ab: the unrolled multiply, N75's relative once (never read on the
	console) and both, each against the baseline; with --ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "matrix unrolled", "mu", 0, 0, DC_AB3_MATRIX_UNROLLED },
	{ "relative once", "ro", 0, 0, DC_AB3_RELATIVE_ONCE },
	{ "unrolled and relative once", "mr", 0, 0, DC_AB3_MATRIX_UNROLLED | DC_AB3_RELATIVE_ONCE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_N72_AB)
	/* (N72's and N75's small wins, build.py --n72-ab: each on alone against the baseline; with --ab-interleave
	window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "small copies", "c8", 0, 0, DC_AB3_SMALL_COPIES },
	{ "relative once", "r9", 0, 0, DC_AB3_RELATIVE_ONCE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_N76_AB)
	/* (N76's small wins, build.py --n76-ab: each on alone against the baseline; with --ab-interleave window 0 is
	the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "groups pipelined", "gp", 0, 0, DC_AB3_GROUPS_PIPELINED },
	{ "int16 two in flight", "i2", 0, 0, DC_AB3_INT16_TWO },
	{ "near walk two", "nt", 0, 0, DC_AB3_N76_NEAR_WALK_TWO },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SPECULAR_SKIP_AB)
	/* (SL, build.py --specular-skip-ab: the specular lightmap pass the device leaves out not called; with
	--ab-interleave window 0 is the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "specular lightmaps skipped", "sx", 0, 0, DC_AB3_SPECULAR_SKIP },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PAIR_EMIT_AB)
	/* (N59's find, build.py --pair-emit-ab: the pair loop against the baseline; with --ab-interleave window 0 is
	the null test) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "pair emit", "pe", 0, 0, DC_AB3_PAIR_EMIT },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OPUS_SMALL_AB)
	/* (an internal note, build.py --opus-small-ab: N58 D, N51's near walk and N49 F3, each on alone;
	with --ab-interleave window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "sphere walk", "dw", 0, 0, DC_AB3_SPHERE_WALK },
	{ "near walk two", "nt", 0, 0, DC_AB3_NEAR_WALK_TWO },
	{ "lit cache", "lc", 0, 0, DC_AB3_LIT_CACHE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SMALL_KERNELS_AB)
	/* (small-wins step 10, build.py --small-kernels-ab: K9's lazy decal state and K7's sweep table,
	an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "decals lazy", "dl", 0, DC_AB2_DECALS_LAZY },
	{ "sweep table", "st", 0, DC_AB2_HUD_SWEEP_TABLE },
	{ "head memo", "hm", 0, DC_AB2_HUD_HEAD_MEMO },
	{ "decals lazy, sweep table and head memo", "bo", 0,
	  DC_AB2_DECALS_LAZY | DC_AB2_HUD_SWEEP_TABLE | DC_AB2_HUD_HEAD_MEMO },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_INTERPOLATION_AB)
	/* (phase N15's interpolation, build.py --interpolation-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	{ "interpolation", "in", DC_AB_INTERPOLATION },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OCCLUSION_LARGE_AB)
	/* (phase N17's large objects, build.py --occlusion-large-ab) */
	{ "baseline", "b1", 0 },
	{ "occlusion", "oc", 0, DC_AB2_OCCLUSION },
	{ "occlusion and large", "ol", 0, DC_AB2_OCCLUSION | DC_AB2_OCCLUSION_LARGE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_HIDDEN_AB) && defined(HALO_DC_TRANSPARENT_HIDDEN_PORTAL)
	/* (N44's hidden transparent pieces, build.py --transparent-hidden-ab --transparent-hidden-portal: the portal
	stage alone) */
	{ "baseline", "b1", 0 },
	{ "transparent hidden, portal", "tp", 0, DC_AB2_TRANSPARENT_HIDDEN },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_HIDDEN_AB)
	/* (N44's hidden transparent pieces, build.py --transparent-hidden-ab: the portal stage alone, then with the
	blocker stage) */
	{ "baseline", "b1", 0 },
	{ "transparent hidden, portal", "tp", 0, DC_AB2_TRANSPARENT_HIDDEN },
	{ "transparent hidden, portal and blockers", "tf", 0, DC_AB2_TRANSPARENT_HIDDEN | DC_AB2_TRANSPARENT_HIDDEN_BLOCKERS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST_AB)
	/* (N69, build.py --transparent-hidden-blocker-least-ab: a small unit casts no blocker ray of its own) */
	{ "baseline", "b1", 0 },
	{ "small pieces cast no ray", "sb", 0, 0, 0, DC_AB4_TH_BLOCKER_LEAST },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SELF_ILLUMINATION_AB)
	/* (N44's self-illumination, build.py --self-illumination-ab: the Xbox's order and the plasma) */
	{ "baseline", "b1", 0 },
	{ "self-illumination", "si", 0, 0, 0, DC_AB4_SELF_ILLUMINATION },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_GLOW_BAKE_AB)
	/* (phase N69's glows, build.py --glow-bake-ab, on maps trimmed with --trim-glow-invisible --trim-glow-hide a:
	the invisible pieces left out (the same picture), then the glows on walls left out (what a bake would save:
	timing only)) */
	{ "baseline", "b1", 0 },
	{ "invisible pieces out", "gi", 0, 0, 0, DC_AB4_GLOW_AIR },
	{ "glows on walls out", "ga", 0, 0, 0, DC_AB4_GLOW_WALLS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_COMPOSITE_AB)
	/* (N44's transparent composites, build.py --transparent-composite-ab) */
	{ "baseline", "b1", 0 },
	{ "transparent composites", "cm", 0, 0, 0, DC_AB4_TRANSPARENT_COMPOSITE },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_FLAG_FL_AB)
	/* (phase FL, build.py --flag-fl-ab: the CTF flag on native paths; with --ab-interleave window 0 is the null test
	and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "flag update kernel", "fu", 0, 0, 0, DC_AB4_FLAG_UPDATE_KERNEL },
	{ "flag draw native", "fd", 0, 0, 0, DC_AB4_FLAG_DRAW_NATIVE },
	{ "flag update and draw", "fb", 0, 0, 0, DC_AB4_FLAG_UPDATE_KERNEL | DC_AB4_FLAG_DRAW_NATIVE },
#elif defined(HALO_DC_FLAG_AB)
	/* (the CTF flag's draw, build.py --flag-ab: N62's options 2, then 3, then 1, then the cuts 4 and 5) */
	{ "baseline", "b1", 0 },
	{ "flag quick", "kq", 0, 0, 0, DC_AB4_FLAG_QUICK },
	{ "flag quick and hoist", "kh", 0, 0, 0, DC_AB4_FLAG_QUICK | DC_AB4_FLAG_HOIST },
	{ "flag native and hoist", "kn", 0, 0, 0, DC_AB4_FLAG_QUICK | DC_AB4_FLAG_HOIST | DC_AB4_FLAG_NATIVE },
	{ "flag native, hoist and cuts", "kc", 0, 0, 0, DC_AB4_FLAG_QUICK | DC_AB4_FLAG_HOIST | DC_AB4_FLAG_NATIVE |
		DC_AB4_FLAG_CUTS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_EMPTY_AB) && defined(HALO_DC_TRANSPARENT_BATCH_AB)
	/* (N67's T0 and, after it, lever T: build.py --transparent-empty-ab --transparent-batch-ab) */
	{ "baseline", "b1", 0 },
	{ "empty pieces", "t0", 0, DC_AB2_TRANSPARENT_EMPTY },
	{ "empty pieces and batch", "eb", DC_AB_TRANSPARENT_BATCH, DC_AB2_TRANSPARENT_EMPTY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_EMPTY_AB)
	/* (N67's T0, build.py --transparent-empty-ab) */
	{ "baseline", "b1", 0 },
	{ "empty pieces", "t0", 0, DC_AB2_TRANSPARENT_EMPTY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_BATCH_AB)
	/* (N67's lever T, build.py --transparent-batch-ab) */
	{ "baseline", "b1", 0 },
	{ "transparent batch", "lt", DC_AB_TRANSPARENT_BATCH },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_NATIVE_TS_AB)
	/* (phase N44's structure transparent kernel, build.py --native-transparent-structure-ab) */
	{ "baseline", "b1", 0 },
	{ "transparent structure kernel", "ts", 0, DC_AB2_NATIVE_TS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SCENERY_CULL_AB)
	/* (the scenery cull, build.py --scenery-cull-ab; with --ab-interleave window 0 is the null test, the cull against the
	baseline is window 1) */
	{ "baseline", "b1", 0 },
	{ "scenery cull", "cu", 0, 0, DC_AB3_SCENERY_CULL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SCENERY_RECORDS_AB)
	/* (phase N67's lever S, build.py --scenery-records-ab; with --ab-interleave window 0 is the null test, the scenery
	records against the baseline are window 1) */
	{ "baseline", "b1", 0 },
	{ "scenery records", "sy", 0, 0, DC_AB3_SCENERY_RECORDS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_ITEM_RECORDS_AB)
	/* (phase N38 part 2's item records, build.py --item-records-ab) */
	{ "baseline", "b1", 0 },
	{ "item records", "ir", 0, 0, DC_AB3_ITEM_RECORDS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SKY_ITEMS_AB)
	/* (phase N38 part 2's sky items, build.py --sky-items-ab with --native-sky-ab: a baseline, the native sky,
	then each item with it, then all, a baseline) */
	{ "baseline", "b1", 0 },
	{ "native sky", "ns", 0, 0, DC_AB3_NATIVE_SKY },
	{ "strip reject", "sr", 0, 0, DC_AB3_NATIVE_SKY | DC_AB3_SKY_STRIP_REJECT },
	{ "triangle verdict", "tv", 0, 0, DC_AB3_NATIVE_SKY | DC_AB3_SKY_TRIANGLE_VERDICT },
	{ "joined kept", "jk", 0, 0, DC_AB3_NATIVE_SKY | DC_AB3_SKY_JOINED_KEPT },
	{ "all three", "al", 0, 0, DC_AB3_NATIVE_SKY | DC_AB3_SKY_STRIP_REJECT | DC_AB3_SKY_TRIANGLE_VERDICT |
		DC_AB3_SKY_JOINED_KEPT },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_NATIVE_SKY_AB)
	/* (phase N38's sky records, build.py --native-sky-ab) */
	{ "baseline", "b1", 0 },
	{ "native sky", "ns", 0, 0, DC_AB3_NATIVE_SKY },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SKY_PANORAMA_AB)
	/* (phase N65's baked sky, build.py --sky-panorama-ab) */
	{ "baseline", "b1", 0 },
	{ "sky panorama", "kd", 0, 0, DC_AB3_SKY_PANORAMA },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_HIDDEN_SKY_AB)
	/* (phase N24's and N17's hidden sky, build.py --hidden-sky-ab) */
	{ "baseline", "b1", 0 },
	{ "hidden sky", "hs", 0, 0, DC_AB3_HIDDEN_SKY },
	{ "hidden sky and rays", "hr", 0, 0, DC_AB3_HIDDEN_SKY | DC_AB3_HIDDEN_SKY_RAYS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OCCLUSION_CACHE_AB)
	/* (phase N17's slot cache and its blocker checks, build.py --occlusion-cache-ab: the baselines have neither) */
	{ "baseline", "b1", 0 },
	{ "occlusion cache", "oq", 0, 0, DC_AB3_OCCLUSION_CACHE },
	{ "cache and kept blockers", "ck", 0, 0, DC_AB3_OCCLUSION_CACHE | DC_AB3_OCCLUSION_BLOCKERS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OCCLUSION_BLOCKERS_AB)
	/* (phase N17's blocker checks, build.py --occlusion-blockers-ab) */
	{ "baseline", "b1", 0 },
	{ "kept blockers", "kb", 0, 0, DC_AB3_OCCLUSION_BLOCKERS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_OCCLUSION_AB)
	/* (phase N17's object occlusion test, build.py --occlusion-ab) */
	{ "baseline", "b1", 0 },
	{ "occlusion", "oc", 0, DC_AB2_OCCLUSION },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_VISIBILITY_KERNEL_AB)
	/* (phase N24's visibility kernel, build.py --visibility-kernel-ab:
	an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "visibility kernel", "vk", 0, DC_AB2_VISIBILITY_KERNEL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PREPARATION_ONCE_AB)
	/* (phase N7's portal hulls, build.py --preparation-once-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	{ "hull test", "ht", DC_AB_PREPARATION },
	{ "hull bounds", "hb", DC_AB_PREPARATION_BOUNDS },
	{ "surface lists", "su", DC_AB_PREPARATION_LISTS },
	{ "preparation", "pa", DC_AB_PREPARATION | DC_AB_PREPARATION_BOUNDS | DC_AB_PREPARATION_LISTS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_RESTING_AB)
	/* (phase N39, build.py --resting-ab: N37's find 3, find 1, then 3 + 1 + 2; five windows, the most one QR code
	holds. The model also read find 2 alone (-0.10) and the unit vectors' memo (+0.10): their bits stay in the
	table of DC_AB3's, not windows) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "resting skip", "rs", 0, 0, DC_AB3_RESTING_SKIP },
	{ "dark lights", "dk", 0, 0, DC_AB3_DARK_LIGHTS },
	{ "resting skip, dark lights, illumination", "r3", 0, 0,
		DC_AB3_RESTING_SKIP | DC_AB3_DARK_LIGHTS | DC_AB3_UNIT_ILLUMINATION },
	{ "baseline", "b2", 0, 0, 0 },
#elif defined(HALO_DC_TICK_WORK_AB)
	/* (phase N5's tick work, build.py --tick-work-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	{ "lights kept", "tl", DC_AB_TICK_LIGHTS },
	{ "frames kept", "tm", DC_AB_TICK_MEMO },
	{ "tick work", "tw", DC_AB_TICK_LIGHTS | DC_AB_TICK_MEMO },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PARKED_NODES_AB)
	/* (phase N5's parked vehicles, build.py --parked-nodes-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	{ "parked kept", "pv", 0, DC_AB2_PARKED_NODES },
	{ "baseline", "b2", 0 },
	{ "parked kept", "p2", 0, DC_AB2_PARKED_NODES },
#elif defined(HALO_DC_TICK_KERNELS_AB)
	/* (phase N23's tick kernels, build.py --tick-kernels-ab:
	an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "node kernels", "t1", 0, DC_AB2_TICK_NODES },
	{ "node kernels and lights kept", "t2", 0, DC_AB2_TICK_NODES | DC_AB2_TICK_LIGHTS_KEPT },
	{ "baseline", "b2", 0, 0 },
#elif defined(HALO_DC_FLOOR_KERNELS_AB)
	/* (phase N14a's floor kernels, build.py --floor-kernels-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	/* (N14b: the models' too in every window but fs, the structure's
	alone, N14a's fk) */
	{ "floor kernels", "fk", DC_AB_FLOOR_KERNELS | DC_AB_FLOOR_MODELS },
	{ "floor kernels, the structure's", "fs", DC_AB_FLOOR_KERNELS },
	{ "floor kernels at the call", "fc", DC_AB_FLOOR_KERNELS | DC_AB_FLOOR_MODELS | DC_AB_FLOOR_AT_CALL },
	{ "floor kernels without OCR", "fn", DC_AB_FLOOR_KERNELS | DC_AB_FLOOR_MODELS | DC_AB_FLOOR_NO_OCR },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_KERNEL_AB)
	/* (phase N4's transparent kernel, build.py --transparent-kernel-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	{ "transparent kernel", "tk", DC_AB_TRANSPARENT_KERNEL },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PVR_PASS_LEAN_AB)
	/* (N30's resize of N18's Deferred, build.py --pvr-pass-lean-ab:
	dc_pvr's work a pass made small; twice, three baselines, since disc
	118's two drifted 0.52 ms against a 1 ms effect) */
	{ "baseline", "b1", 0, 0 },
	{ "pvr pass lean", "pp", 0, 0, DC_AB3_PVR_PASS_LEAN },
	{ "baseline", "b2", 0, 0 },
	{ "pvr pass lean", "q2", 0, 0, DC_AB3_PVR_PASS_LEAN },
	{ "baseline", "b3", 0, 0 },
#elif defined(HALO_DC_FLOOR_DRIVER_AB)
	/* (phase N25's driver, build.py --floor-driver-ab, the floor models and
	the kept groups on in every window: an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "floor driver", "fd", 0, DC_AB2_FLOOR_DRIVER },
	{ "baseline", "b2", 0, 0 },
#elif defined(HALO_DC_SMALL_GAINS_2_AB)
	/* (the second small gains, build.py --small-gains-2-ab, the floor
	models on in every window: each switch alone) */
	{ "baseline", "b1", 0, 0 },
	{ "groups kept", "gk", 0, DC_AB2_MODEL_GROUPS_KEPT },
	{ "sq hold", "sh", 0, DC_AB2_SQ_HOLD },
	{ "baseline", "b2", 0, 0 },
#elif defined(HALO_DC_STRUCTURE_EMPTY_DRAWS_AB)
	/* (the structure sweeps' empty draws, build.py --structure-empty-draws-ab, the sweeps on in every window:
	an internal note) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "empty draws", "ed", 0, 0, DC_AB3_STRUCTURE_EMPTY_DRAWS },
	{ "baseline", "b2", 0, 0, 0 },
	{ "empty draws", "e2", 0, 0, DC_AB3_STRUCTURE_EMPTY_DRAWS },
	{ "baseline", "b3", 0, 0, 0 },
#elif defined(HALO_DC_STRUCTURE_SWEEPS_AB)
	/* (N30's row 9, the structure's pass sweeps, build.py --structure-sweeps-ab:
	an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "structure sweeps", "sw", 0, 0, DC_AB3_STRUCTURE_SWEEPS },
	{ "baseline", "b2", 0, 0 },
	{ "structure sweeps", "w2", 0, 0, DC_AB3_STRUCTURE_SWEEPS },
	{ "baseline", "b3", 0, 0 },
#elif defined(HALO_DC_STRUCTURE_DRIVER_AB)
	/* (phase N26's structure driver, build.py --structure-driver-ab:
	an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "structure driver", "sd", 0, DC_AB2_STRUCTURE_DRIVER },
	{ "baseline", "b2", 0, 0 },
	{ "structure driver", "s2", 0, DC_AB2_STRUCTURE_DRIVER },
	{ "baseline", "b3", 0, 0 },
#elif defined(HALO_DC_FOG_KERNEL_PIPELINED_AB)
	/* (phase N47, build.py --fog-kernel-pipelined-ab: the fog kernel two
	vertices at a time) */
	{ "baseline", "b1", 0, 0, 0 },
	{ "fog kernel pipelined", "fy", 0, 0, DC_AB3_FOG_KERNEL_PIPELINED },
	{ "baseline", "b2", 0, 0, 0 },
	{ "fog kernel pipelined", "fz", 0, 0, DC_AB3_FOG_KERNEL_PIPELINED },
	{ "baseline", "b3", 0, 0, 0 },
#elif defined(HALO_DC_FOG_FOLD_AB)
	/* (phase N71, build.py --fog-fold-ab: the planar fog's atmospheric part
	folded where the plane cannot reach) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "fog fold", "o1", 0, 0, 0, DC_AB4_FOG_FOLD },
	{ "baseline", "b2", 0, 0, 0, 0 },
	{ "fog fold", "o2", 0, 0, 0, DC_AB4_FOG_FOLD },
	{ "baseline", "b3", 0, 0, 0, 0 },
#elif defined(HALO_DC_MIP_DROP_AB)
	/* (phase N82, build.py --mip-drop-ab: the largest mip level left out at 3-4 views; each switch reloads the
	textures with the map-start preload, and that interval is not counted: dc_bench_ab_discard_interval) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "mip drop", "m1", 0, 0, 0, DC_AB4_MIP_DROP },
	{ "baseline", "b2", 0, 0, 0, 0 },
	{ "mip drop", "m2", 0, 0, 0, DC_AB4_MIP_DROP },
	{ "baseline", "b3", 0, 0, 0, 0 },
#elif defined(HALO_DC_MODEL_ROUTINE_AB)
	/* (phase M, build.py --model-routine-ab: the models' routine; with
	--ab-interleave window 0 is the null test and the rest are each against
	the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "model routine", "mr", 0, 0, 0, DC_AB4_MODEL_ROUTINE },
	{ "model routine", "mq", 0, 0, 0, DC_AB4_MODEL_ROUTINE },
#elif defined(HALO_DC_FO_AB)
	/* (phase FO, build.py --fo-ab: M, the static light memo in sets of two; O, an object with transparent parts on
	the lean path; both. With --ab-interleave window 0 is the null test and the rest each against the baseline) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "light memo ways", "m1", 0, 0, 0, DC_AB4_LIGHT_MEMO_WAYS },
	{ "small objects lean", "j1", 0, 0, 0, DC_AB4_SMALL_OBJECTS_LEAN },
	{ "fo both", "a1", 0, 0, 0, DC_AB4_LIGHT_MEMO_WAYS | DC_AB4_SMALL_OBJECTS_LEAN },
#if defined(HALO_DC_FO_AB_REPEAT)
	/* (the maintainer, 2026-11-14: disc 267's first read, one window each, was under its null's 1 ms drift; so each three
	times over 300-frame windows; interleaved, each window is against the baseline in turns, and window 0 the null) */
	{ "light memo ways", "m2", 0, 0, 0, DC_AB4_LIGHT_MEMO_WAYS },
	{ "small objects lean", "j2", 0, 0, 0, DC_AB4_SMALL_OBJECTS_LEAN },
	{ "fo both", "a2", 0, 0, 0, DC_AB4_LIGHT_MEMO_WAYS | DC_AB4_SMALL_OBJECTS_LEAN },
	{ "light memo ways", "m3", 0, 0, 0, DC_AB4_LIGHT_MEMO_WAYS },
	{ "small objects lean", "j3", 0, 0, 0, DC_AB4_SMALL_OBJECTS_LEAN },
	{ "fo both", "a3", 0, 0, 0, DC_AB4_LIGHT_MEMO_WAYS | DC_AB4_SMALL_OBJECTS_LEAN },
#endif
#elif defined(HALO_DC_STATIC_MERGE_AB)
	/* (phase SB, build.py --static-merge-ab: a view's resting scenery drawn together; interleaved (--ab-interleave),
	window 0 the null and each other against the baseline in turns, three of them) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "static merge", "m1", 0, DC_AB2_STATIC_MERGE },
	{ "static merge, flat baked", "f1", 0, DC_AB2_STATIC_MERGE | DC_AB2_STATIC_MERGE_FLAT_BAKED },
	{ "static merge", "m2", 0, DC_AB2_STATIC_MERGE },
	{ "static merge, flat baked", "f2", 0, DC_AB2_STATIC_MERGE | DC_AB2_STATIC_MERGE_FLAT_BAKED },
#elif defined(HALO_DC_FO3_AB)
	/* (phase FO3, build.py --fo3-ab: a pickup under 8 pixels as a small square of its colour; interleaved
	(--ab-interleave), window 0 the null and each other against the baseline in turns, three of them) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "small pickups", "z1", 0, 0, 0, DC_AB4_SMALL_PICKUPS },
	{ "small pickups", "z2", 0, 0, 0, DC_AB4_SMALL_PICKUPS },
	{ "small pickups", "z3", 0, 0, 0, DC_AB4_SMALL_PICKUPS },
#elif defined(HALO_DC_FO_ENV_AB)
	/* (phase FO's E, build.py --fo-env-ab: an object with environment shaders' parts on the lean path; interleaved
	(--ab-interleave), window 0 the null and each other against the baseline in turns, three of them) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "small objects env", "v1", 0, 0, 0, DC_AB4_SMALL_OBJECTS_ENV },
	{ "small objects env", "v2", 0, 0, 0, DC_AB4_SMALL_OBJECTS_ENV },
	{ "small objects env", "v3", 0, 0, 0, DC_AB4_SMALL_OBJECTS_ENV },
#elif defined(HALO_DC_PROBE_PVS_WALK_AB)
	/* (PROBE, phase N125: the portal walk left out, the camera cluster's PVS with the whole view (structure_visibility.c);
	interleaved (--ab-interleave), window 0 the null and each other against the baseline in turns, three of them) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "pvs walk", "w1", 0, 0, 0, 0, DC_AB5_PVS_WALK },
	{ "pvs walk", "w2", 0, 0, 0, 0, DC_AB5_PVS_WALK },
	{ "pvs walk", "w3", 0, 0, 0, 0, DC_AB5_PVS_WALK },
#elif defined(HALO_DC_AIM_ORDER_AB) && defined(HALO_DC_AIM_PLAYERS)
	/* (phase AO, build.py --aim-order-ab --aim-players: the crosshair name's line of sight last (o), and with its walk
	left out when no biped could pass (p); with --ab-interleave window 0 is the null test and the rest are each against
	the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "aim order", "o1", 0, 0, 0, 0, DC_AB5_AIM_ORDER },
	{ "aim order and players", "p1", 0, 0, 0, 0, DC_AB5_AIM_ORDER | DC_AB5_AIM_PLAYERS },
	{ "aim order", "o2", 0, 0, 0, 0, DC_AB5_AIM_ORDER },
	{ "aim order and players", "p2", 0, 0, 0, 0, DC_AB5_AIM_ORDER | DC_AB5_AIM_PLAYERS },
#elif defined(HALO_DC_AIM_ORDER_AB)
	/* (phase AO, build.py --aim-order-ab: the crosshair name's line of sight last; with --ab-interleave window 0 is the
	null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "aim order", "o1", 0, 0, 0, 0, DC_AB5_AIM_ORDER },
	{ "aim order", "o2", 0, 0, 0, 0, DC_AB5_AIM_ORDER },
	{ "aim order", "o3", 0, 0, 0, 0, DC_AB5_AIM_ORDER },
#elif defined(HALO_DC_KING_FENCE_NATIVE_AB)
	/* (phase R1, build.py --king-fence-native-ab: King of the Hill's fence by a short path; with --ab-interleave
	window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "king fence native", "k1", 0, 0, 0, 0, DC_AB5_KING_FENCE_NATIVE },
	{ "king fence native", "k2", 0, 0, 0, 0, DC_AB5_KING_FENCE_NATIVE },
#elif defined(HALO_DC_TICK_AB)
	/* (phase OB-TICK, build.py --tick-small-wins-ab: OB, GE-L and V as A/B windows, side b with the window's fix on, side a without;
	with --ab-interleave window 0 is the null test, then each fix twice, a null between and at the end (a bit nothing reads);
	dc_tick_wins.h: bits 3, 4, 5, 7) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "outside-bound", "ob", 0, 0, 0, 0, 1u << 3 },
	{ "engine-item-peek", "gl", 0, 0, 0, 0, 1u << 4 },
	{ "verify-out", "vo", 0, 0, 0, 0, 1u << 5 },
	{ "null", "n1", 0, 0, 0, 0, 1u << 7 },
	{ "outside-bound", "ob", 0, 0, 0, 0, 1u << 3 },
	{ "engine-item-peek", "gl", 0, 0, 0, 0, 1u << 4 },
	{ "verify-out", "vo", 0, 0, 0, 0, 1u << 5 },
	{ "null", "n2", 0, 0, 0, 0, 1u << 7 },
#elif defined(HALO_DC_HV4_AB)
	/* (phase HV4, build.py --hv4-ab MODE: the extras of the cell's set, side b of each window with the mode's switches on, side a
	without; with --ab-interleave window 0 is the null test, the closing window a null by a bit nothing reads. Mode 1: C1; 2: C1 and
	C3a; 3: C1 and VW) */
#if HALO_DC_HV4_AB == 1
#define HV4_BITS DC_AB5_HV_CLUSTERS
#elif HALO_DC_HV4_AB == 2
#define HV4_BITS (DC_AB5_HV_CLUSTERS | DC_AB5_HV_DECALS)
#else
#define HV4_BITS (DC_AB5_HV_CLUSTERS | DC_AB5_HV_OPEN_WALK)
#endif
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "hv4", "x1", 0, 0, 0, 0, HV4_BITS },
	{ "hv4", "x2", 0, 0, 0, 0, HV4_BITS },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_HV4_NULL },
#elif defined(HALO_DC_FAR_VERSIONS_AB)
	/* (phase BAE2, build.py --far-versions-ab: a map's far versions in place of what they replace; with
	--ab-interleave window 0 is the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "far versions", "f1", 0, 0, 0, 0, DC_AB5_FAR_VERSIONS },
	{ "far versions", "f2", 0, 0, 0, 0, DC_AB5_FAR_VERSIONS },
	{ "far versions", "f3", 0, 0, 0, 0, DC_AB5_FAR_VERSIONS },
#elif defined(HALO_DC_TRANSPARENT_LEAN_AB)
	/* (phase TG, build.py --transparent-lean-ab: the transparent groups' lean path; with --ab-interleave window 0 is
	the null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "transparent lean", "t1", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN },
	{ "transparent lean", "t2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN },
#ifdef HALO_DC_TRANSPARENT_LEAN_AB_LONG
	/* (--transparent-lean-ab-long: a third on-window, then a closing null: a bit nothing reads) */
	{ "transparent lean", "t3", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#endif
#elif defined(HALO_DC_GLASS_PANE_WHOLE_AB)
	/* (phase GP, build.py --glass-pane-whole-ab: a structure glass pane's sub-draws drawn whole; with --ab-interleave
	window 0 is the null test and the rest are each against the baseline in turns, the last a closing null: a bit
	nothing reads, TG's) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "glass pane whole", "p1", 0, 0, 0, 0, DC_AB5_GLASS_PANE_WHOLE },
	{ "glass pane whole", "p2", 0, 0, 0, 0, DC_AB5_GLASS_PANE_WHOLE },
	{ "glass pane whole", "p3", 0, 0, 0, 0, DC_AB5_GLASS_PANE_WHOLE },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_SW4_AB)
	/* (phase N134's small wins, build.py --sw4-ab: with --ab-interleave window 0 is the null test and the rest are each
	against the baseline in turns: CK, MC, PS, a closing null: a bit nothing reads, TG's) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "bench clock", "ck", 0, 0, 0, DC_AB4_BENCH_CLOCK, 0 },
	{ "copies shz small", "mc", 0, DC_AB2_COPIES_SHZ_SMALL, 0, 0, 0 },
	{ "pvr state words", "ps", 0, 0, 0, DC_AB4_PVR_STATE_WORDS, 0 },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_CORPSE_RAY_KEEP_AB)
	/* (phase LM, build.py --corpse-ray-keep-ab: a corpse's missed bone ray kept, the same ELF; with --ab-interleave window 0
	is the null test and the rest are each against the baseline in turns, the last a closing null: a bit nothing reads, TG's) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "corpse ray keep", "k1", 0, 0, 0, 0, DC_AB5_CORPSE_RAY_KEEP },
	{ "corpse ray keep", "k2", 0, 0, 0, 0, DC_AB5_CORPSE_RAY_KEEP },
	{ "corpse ray keep", "k3", 0, 0, 0, 0, DC_AB5_CORPSE_RAY_KEEP },
	{ "corpse ray keep", "k4", 0, 0, 0, 0, DC_AB5_CORPSE_RAY_KEEP },
	{ "corpse ray keep", "k5", 0, 0, 0, 0, DC_AB5_CORPSE_RAY_KEEP },
	{ "corpse ray keep", "k6", 0, 0, 0, 0, DC_AB5_CORPSE_RAY_KEEP },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_MODEL_LIGHTS_REF_AB) || defined(HALO_DC_MEMSET_MOVCA_AB)
	/* (phase SW3, build.py --model-lights-ref-ab (SW1) and/or --memset-movca-ab (SW2), or --sw3-ab for both: with
	--ab-interleave window 0 is the null test and the rest are each against the baseline in turns, SW1, SW2, both, the
	last a closing null: a bit nothing reads, TG's) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
#ifdef HALO_DC_MODEL_LIGHTS_REF_AB
	{ "model lights ref", "l1", 0, 0, 0, DC_AB4_MODEL_LIGHTS_REF, 0 },
#endif
#ifdef HALO_DC_MEMSET_MOVCA_AB
	{ "memset movca", "m1", 0, 0, 0, DC_AB4_MEMSET_MOVCA, 0 },
#endif
#if defined(HALO_DC_MODEL_LIGHTS_REF_AB) && defined(HALO_DC_MEMSET_MOVCA_AB)
	{ "lights ref and movca", "lm", 0, 0, 0, DC_AB4_MODEL_LIGHTS_REF | DC_AB4_MEMSET_MOVCA, 0 },
#endif
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_DECALS_NATIVE_CLIP_AB)
	/* (phase DCL2, build.py --decals-native-clip-ab: the pass's cut quads staged with the run's; with --ab-interleave window 0 is
	the null test and the rest are each against the baseline in turns, the last a closing null) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "decals clip staged", "c1", 0, 0, 0, DC_AB4_DECALS_NATIVE_CLIP, 0 },
	{ "decals clip staged", "c2", 0, 0, 0, DC_AB4_DECALS_NATIVE_CLIP, 0 },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_DECALS_NATIVE_AB)
	/* (phase DCL, build.py --decals-native-ab: a layer's decals by one native pass (dc_decals.c); with --ab-interleave window 0
	is the null test and the rest are each against the baseline in turns, the last a closing null: a bit nothing reads, TG's) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "decals native", "d1", 0, 0, 0, DC_AB4_DECALS_NATIVE, 0 },
	{ "decals native", "d2", 0, 0, 0, DC_AB4_DECALS_NATIVE, 0 },
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_PARTICLE_NATIVE_AB) || defined(HALO_DC_LIGHT_VOLUME_NATIVE_AB)
	/* (phase PSK, build.py --particle-native-ab and/or --light-volume-native-ab: with --ab-interleave window 0 is the
	null test and the rest are each against the baseline in turns, the last a closing null: a bit nothing reads, TG's) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
#ifdef HALO_DC_PARTICLE_NATIVE_AB
	{ "particle native", "p1", 0, 0, 0, 0, DC_AB5_PARTICLE_NATIVE },
#endif
#ifdef HALO_DC_LIGHT_VOLUME_NATIVE_AB
	{ "light volume native", "l1", 0, 0, 0, 0, DC_AB5_LIGHT_VOLUME_NATIVE },
#endif
#ifdef HALO_DC_PARTICLE_NATIVE_AB
	{ "particle native", "p2", 0, 0, 0, 0, DC_AB5_PARTICLE_NATIVE },
#endif
#ifdef HALO_DC_LIGHT_VOLUME_NATIVE_AB
	{ "light volume native", "l2", 0, 0, 0, 0, DC_AB5_LIGHT_VOLUME_NATIVE },
#endif
	{ "null", "n2", 0, 0, 0, 0, DC_AB5_TRANSPARENT_LEAN_NULL },
#elif defined(HALO_DC_GLASS_SHORT_AB)
	/* (phase GL, build.py --glass-short-ab: the structure's glass panes by a
	kept set-up; with --ab-interleave window 0 is the null test and the rest
	are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "glass short", "g1", 0, 0, 0, DC_AB4_GLASS_SHORT },
	{ "glass short", "g2", 0, 0, 0, DC_AB4_GLASS_SHORT },
#elif defined(HALO_DC_GLASS_PANES_RAYS_AB)
	/* (phase GW, build.py --glass-panes-rays-ab: a glass unit judged by its
	pieces' rays, a glass group that would send nothing left before its
	set-up; with --ab-interleave window 0 is the null test and the rest are
	each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "glass panes rays", "w1", 0, 0, 0, DC_AB4_GLASS_PANES_RAYS },
	{ "glass panes rays", "w2", 0, 0, 0, DC_AB4_GLASS_PANES_RAYS },
#elif defined(HALO_DC_MODEL_GLASS_SHORT_AB)
	/* (phase GW's second item, build.py --model-glass-short-ab: a model's
	glass group by GL's kept set-up; with --ab-interleave window 0 is the
	null test and the rest are each against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "model glass short", "x1", 0, 0, 0, DC_AB4_MODEL_GLASS_SHORT },
	{ "model glass short", "x2", 0, 0, 0, DC_AB4_MODEL_GLASS_SHORT },
#elif defined(HALO_DC_MODEL_TRANSPARENT_SHORT_AB)
	/* (phase GW, build.py --model-transparent-short-ab: a model's small
	generic or chicago group by the kept set-up; interleaved, window 0 the
	null test) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "model transparent short", "y1", 0, 0, 0, DC_AB4_MODEL_TRANSPARENT_SHORT },
	{ "model transparent short", "y2", 0, 0, 0, DC_AB4_MODEL_TRANSPARENT_SHORT },
#elif defined(HALO_DC_LRUV_VERIFY_LEAN_AB)
	/* (phase VC's lever D, build.py --lruv-verify-lean-ab: lruv_cache_verify's
	walk over every block left out; interleaved, window 0 the null test) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "lruv verify lean", "l1", 0, 0, 0, 0, DC_AB5_LRUV_VERIFY_LEAN },
	{ "baseline", "b2", 0, 0, 0, 0 },
	{ "lruv verify lean", "l2", 0, 0, 0, 0, DC_AB5_LRUV_VERIFY_LEAN },
#elif defined(HALO_DC_LDB_AB)
	/* (phase LDB, build.py --ldb-ab STEPS: the light fixtures' steps, interleaved; window 0 the null test, then each
	step's window (LD2 alone, LD2 and LD1, and so on, as built) against the baseline in turns) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "flare lights off", "l2", 0, 0, 0, 0, DC_AB5_FLARE_LIGHTS_OFF },
#if HALO_DC_LDB_AB >= 2
	{ "and inert fixtures", "l1", 0, 0, 0, 0, DC_AB5_FLARE_LIGHTS_OFF | DC_AB5_INERT_FIXTURES },
#endif
#if HALO_DC_LDB_AB >= 3
	{ "and native fixtures", "l3", 0, 0, 0, 0, DC_AB5_FLARE_LIGHTS_OFF | DC_AB5_INERT_FIXTURES | DC_AB5_NATIVE_FIXTURES },
#endif
#if HALO_DC_LDB_AB >= 4
	{ "and doubles", "l4", 0, 0, 0, 0, DC_AB5_FLARE_LIGHTS_OFF | DC_AB5_INERT_FIXTURES | DC_AB5_NATIVE_FIXTURES |
		DC_AB5_FIXTURE_DOUBLES },
#endif
#elif defined(HALO_DC_NEEDLES_AB)
	/* (build.py --needles-ab: the first person's glass by its reflection's sub-draw alone (a) and as one flat colour at
	3-4 views (b), each against the baseline; interleaved, window 0 the null test) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "fp glass one pass", "na", 0, 0, 0, 0, DC_AB5_FP_GLASS_ONE_PASS },
	{ "fp see-through flat", "nb", 0, 0, 0, 0, DC_AB5_FP_SEE_THROUGH_FLAT },
#elif defined(HALO_DC_METER_VERTEX_LEAN_AB)
	/* (build.py --meter-vertex-lean-ab: a meter on a model's vertices by their positions alone against the transparent
	step's whole; interleaved, window 0 the null test) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "meter vertex lean", "mv", 0, 0, 0, 0, DC_AB5_METER_VERTEX_LEAN },
#elif defined(HALO_DC_HELD_WEAPON_FLARES_AB)
	/* (build.py --held-weapon-flares-ab: the held weapons' flares at 2-4 views; interleaved, window 0 the null test.
	The baseline is E (on by default since 2026-11-20): M against it, and the glows off against it. The lean windows
	(DC_AB5_FLARES_LEAN) left out since glow-11f9ff75-chillout-4p-ctf-ab: on the console E lean read +0.7 against E, C
	lean +0.2 against C; C's window since ldb2-6b305c7e (C +1.7, E +3.3 against none, Carousel's four pistols)) */
	{ "held weapon flares (E)", "b1", 0, 0, 0, 0, DC_AB5_HELD_WEAPON_FLARES },
	{ "held weapon flares markers", "m1", 0, 0, 0, 0, DC_AB5_HELD_WEAPON_FLARES_MARKERS },
	{ "held weapon flares off", "o1", 0, 0, 0, 0, 0 },
#elif defined(HALO_DC_COMPOSITE_TILE_SLOT_AB)
	/* (phase WPB's C1, build.py --composite-tile-slot-ab: the five kept tile arrays a buffer against D81's two;
	interleaved, window 0 the null test) */
	{ "baseline", "b1", 0, 0, 0, 0, 0 },
	{ "composite tile slot", "c1", 0, 0, 0, 0, DC_AB5_COMPOSITE_TILE_SLOT },
#elif defined(HALO_DC_MODEL_TRANSPARENT_MORE_AB)
	/* (phase MG, build.py --model-transparent-more-ab: the model groups
	D137's keep refused on it: the keep's 12 slots alone, and with them
	its three kinds (extra layers, numeric, lit; model glass is left off:
	a loss in Flycast); interleaved, window 0 the null test) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "model transparent slots", "s1", 0, 0, 0, 0, DC_AB5_MODEL_TRANSPARENT_SLOTS },
	{ "model transparent more", "m1", 0, 0, 0, 0, DC_AB5_MODEL_TRANSPARENT_LAYERS | DC_AB5_MODEL_TRANSPARENT_NUMERIC |
		DC_AB5_MODEL_TRANSPARENT_LIT | DC_AB5_MODEL_TRANSPARENT_SLOTS },
#elif defined(HALO_DC_TRANSPARENT_SHORT_AB)
	/* (phase N74, build.py --transparent-short-ab: the transparent draws on
	a short path) */
	{ "baseline", "b1", 0, 0, 0, 0 },
	{ "transparent short", "t1", 0, 0, 0, DC_AB4_TRANSPARENT_SHORT },
	{ "baseline", "b2", 0, 0, 0, 0 },
	{ "transparent short", "t2", 0, 0, 0, DC_AB4_TRANSPARENT_SHORT },
	{ "baseline", "b3", 0, 0, 0, 0 },
#elif defined(HALO_DC_FOG_KERNEL_AB)
	/* (phase N28, build.py --fog-kernel-ab: the planar fog's kernel) */
	{ "baseline", "b1", 0, 0 },
	{ "fog kernel", "fq", 0, DC_AB2_FOG_KERNEL },
	{ "baseline", "b2", 0, 0 },
#elif defined(HALO_DC_SCRATCH_AB)
	/* (phase N20's scratch in the cache, build.py --scratch-ab:
	an internal note) */
	{ "baseline", "b1", 0, 0 },
	{ "scratch movca", "sm", 0, DC_AB2_SCRATCH_MOVCA },
	{ "scratch movca and pack", "sp", 0, DC_AB2_SCRATCH_MOVCA | DC_AB2_SCRATCH_PACK },
	{ "baseline", "b2", 0, 0 },
#elif defined(HALO_DC_SMALL_GAINS_AB)
	/* (the opaque paths' small gains, build.py --small-gains-ab: each
	switch alone, then together) */
	{ "baseline", "b1", 0 },
	{ "set-up at load", "sl", DC_AB_SETUP_AT_LOAD },
	{ "near walk", "nw", DC_AB_FLOOR_NEAR_WALK },
	{ "both", "sn", DC_AB_SETUP_AT_LOAD | DC_AB_FLOOR_NEAR_WALK },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_MODEL_PARTS_COMPILED_AB)
	/* (phase N22's part lists, build.py --model-parts-compiled-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	{ "model parts compiled", "mp", 0, DC_AB2_MODEL_PARTS },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_SETUP_AT_LOAD_AB)
	/* (phase N18's set-up at load, build.py --setup-at-load-ab:
	an internal note) */
	{ "baseline", "b1", 0 },
	{ "set-up at load", "sl", DC_AB_SETUP_AT_LOAD },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_STAGES_AB)
	/* (phase N4 part 2's stages, build.py --transparent-stages-ab, the
	kernel on in every window: an internal note) */
	{ "baseline", "b1", 0 },
	{ "transparent stages", "ts", DC_AB_TRANSPARENT_STAGES },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_DRAW_AB)
	/* (phase N4 part 3's draw on part 2's stages, build.py
	--transparent-draw-ab, the kernel on in every window: the stages alone,
	then with the draw, against the kernel alone) */
	{ "baseline", "b1", 0 },
	{ "transparent stages", "ts", DC_AB_TRANSPARENT_STAGES },
	{ "transparent draw", "td", DC_AB_TRANSPARENT_STAGES, DC_AB2_TRANSPARENT_DRAW },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_VIEW_REJECT_AB)
	/* (the sky's off-view reject, build.py --transparent-view-reject-ab) */
	{ "baseline", "b1", 0 },
	{ "view reject", "vr", 0, 0, DC_AB3_TRANSPARENT_VIEW_REJECT },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_FUSED_INTERLEAVED_AB)
	/* (phase N27 step 6, build.py --transparent-fused-interleaved-ab: the
	record and the fused body on in every window) */
	{ "baseline", "b1", 0 },
	{ "fused interleaved", "ti", 0, DC_AB2_TRANSPARENT_FUSED_INTERLEAVED },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_FUSED_AB)
	/* (phase N27's fused body, build.py --transparent-fused-ab, the stages
	(and the record, where built) on in every window) */
	{ "baseline", "b1", 0 },
	{ "transparent fused", "tf", 0, DC_AB2_TRANSPARENT_FUSED },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_TRANSPARENT_RECORD_AB)
	/* (phase N4 part 4's record, build.py --transparent-record-ab, the
	stages on in every window) */
	{ "baseline", "b1", 0 },
	{ "transparent record", "rc", 0, DC_AB2_TRANSPARENT_RECORD },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PHASE_N_FLOOR_AB)
	/* (phase N's engine floor, build.py --phase-n-floor-ab: view tiles on in
	every window) */
	{ "baseline", "b1", 0 },
	{ "no vertex work", "nv", DC_AB_NO_VERTICES },
	{ "no vertex work, no HUD", "nh", DC_AB_NO_VERTICES | DC_AB_NO_HUD },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PHASE_N_LADDER_AB)
	/* (phase N's ladder of sacrifice, build.py --phase-n-ladder-ab: view
	tiles on in every window; the first person's trim is the disc's own) */
	{ "baseline", "b1", 0 },
	{ "light", "l1", DC_AB_DETAIL_OFF | DC_AB_HUD_LEAN },
	{ "medium", "l2", DC_AB_DETAIL_OFF | DC_AB_HUD_LEAN | DC_AB_FAR_PASS | DC_AB_FLAT_SMALL },
	{ "heavy", "l3", DC_AB_DETAIL_OFF | DC_AB_HUD_LEAN | DC_AB_FAR_PASS | DC_AB_FLAT_SMALL | DC_AB_FP_FLAT },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PHASE_N_TIERS_AB)
	/* (phase N's tier options, build.py --phase-n-tiers-ab: view tiles on in
	every window; the map's model and effects tiers are the disc's own) */
	{ "baseline", "b1", 0 },
	{ "detail maps off", "do", DC_AB_DETAIL_OFF },
	{ "baseline", "b2", 0 },
#elif defined(HALO_DC_PHASE_N_AB)
	/* (phase N's probes, build.py --phase-n-ab: the structure's whole
	meshlets and the views' own tiles, apart and together) */
	{ "baseline", "b1", 0 },
	{ "whole meshlets", "wm", DC_AB_WHOLE_MESHLETS },
	{ "view tiles", "vt", DC_AB_VIEW_TILES },
	{ "both", "wv", DC_AB_WHOLE_MESHLETS | DC_AB_VIEW_TILES },
	{ "baseline", "b2", 0 },
#else
	{ "baseline", "b1", 0 },
	{ "prefetch", "pf", DC_AB_PREFETCH },
	{ "pack", "pk", DC_AB_PACK },
	{ "sqrt", "sq", DC_AB_SQRT },
	{ "fog", "fg", DC_AB_FOG },
	{ "transparent cull", "tc", DC_AB_TRANSPARENT_CULL },
	{ "still colours", "sc", DC_AB_STILL_COLOURS },
	{ "cull tiny", "ct", DC_AB_CULL_TINY },
	{ "quiet", "qt", DC_AB_QUIET },
	{ "baseline", "b2", 0 },
#endif
};
#define AB_WINDOW_COUNT ((int)(sizeof(ab_windows) / sizeof(ab_windows[0])))
#ifdef HALO_DC_DCLOAD_CONSOLE
/* port: the A/B windows' length in frames, for dc_dcload_guard.c's run cap */
unsigned long halo_dc_bench_expected_frames(void)
{
#ifdef HALO_DC_MIP_DROP_AB
	/* (each switch's two intervals left out: dc_bench_ab_discard_interval) */
	return (unsigned long)AB_START + (unsigned long)AB_WINDOW_COUNT * HALO_DC_AB +
		2UL * DC_BENCH_INTERVAL * (unsigned long)(AB_WINDOW_COUNT - 1);
#else
	return (unsigned long)AB_START + (unsigned long)AB_WINDOW_COUNT * HALO_DC_AB;
#endif
}
#endif
enum
{
	AB_FRAME, AB_WORST, AB_PREP, AB_STRUCTURE, AB_OBJECTS, AB_EFFECTS, AB_HUD, AB_PRESENT, AB_REFUSED, AB_WALL,
	AB_RENDER, /* (the PVR's render of the frame's scenes, KOS's time) */
	AB_TICK,   /* (the ticks' time a frame, and the ticks a frame: phase N5) */
	AB_TICKS,
	AB_VALUE_COUNT
};
static struct
{
	int window, done;
	unsigned long frames;
	/* (the window's start on the clock: its wall time a frame, the
	reports' time in it, which frame_ms leaves out) */
	unsigned long long started;
	/* (the window's sums, ms times frames; the worst, its worst frame) */
	double sums[AB_VALUE_COUNT], sound, tick, other;
	float values[AB_WINDOW_COUNT][AB_VALUE_COUNT];
	int discard; /* (dc_bench_ab_discard_interval: intervals still to leave out) */
} ab;

void dc_bench_ab_discard_interval(void)
{
	/* (the switch's interval, and the next: its frames' first draws read what the preload left) */
	ab.discard = 2;
}

static void ab_finish(void);

#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
/* (A2's A/B: each side's underruns, voices keyed on again and late joins, from the sound's counters at the slices'
ends; printed as an "ab-sound:" line after each side's "ab:" line) */
static unsigned long ab_sound_at[4], ab_sound_sums[2][4], ab_sound_gap_most[2];
#ifdef HALO_DC_SOUND_SND2_AB
/* (SND2: the sound thread's updates and the longest time from one update's start to the next's, dsound_sdl.c) */
extern unsigned long dc_sound_updates, dc_sound_gap_most_us;
#define AB_SOUND_UPDATES dc_sound_updates
#else
#define AB_SOUND_UPDATES 0
#endif

static void ab_sound_slice(int side)
{
	unsigned long now[4] = { dc_aica_underruns, dc_aica_restarts, dc_aica_late, AB_SOUND_UPDATES };
	int index;

	for (index = 0; index < 4; index++)
	{
		if (side >= 0)
			ab_sound_sums[side][index] += now[index] - ab_sound_at[index];
		ab_sound_at[index] = now[index];
	}
#ifdef HALO_DC_SOUND_SND2_AB
	if (side >= 0 && dc_sound_gap_most_us > ab_sound_gap_most[side])
		ab_sound_gap_most[side] = dc_sound_gap_most_us;
	dc_sound_gap_most_us = 0;
#endif
}
#endif

#ifdef HALO_DC_AB_INTERLEAVE
/* ---------- the interleaved A/B (build.py --ab-interleave N, phase small-wins 2026-11-02)

Each window runs its candidate (B) and the baseline (A, window 0's switches) alternately, N frames at a time in
the order A B B A A B B A ..., each side's sums its own over the same span, so that a scene that moves (the fight)
shows both sides the same fight: disc 164's windows, one after another, read -55 ms on a nav window that had been
drawn in a quieter stretch. Window 0 runs too, both sides its switches: the method's own null test (A and B agree
within 1 ms in Flycast). The windows whose switches are window 0's again (the closing baseline) are not run. N
divides 60, so that a slice ends where the bench's interval does (its sums reset there) */
#define AB_QR_FIELDS 7 /* (frame, worst, prep, structure, objects, effects, hud) */
static struct
{
	int started, order[AB_WINDOW_COUNT], count, position;
	unsigned long slice, slices;
	unsigned long long slice_started, worst_us;
	/* (the bench's sums at the last slice's end) */
	unsigned long long lines[DC_BENCH_LINE_COUNT], audio, refused, render;
	unsigned long ticks;
	unsigned long frames[2];
	double sums[2][AB_VALUE_COUNT], sound[2], tick[2], other[2];
	float values_a[AB_WINDOW_COUNT][AB_VALUE_COUNT];
	unsigned char ran[AB_WINDOW_COUNT];
	/* (port, 2026-11-09: each slice's wall time a frame, by side, for the window's median and trimmed mean and the
	per-slice list in the ab: line: one hitch in a side's slices (a heartbeat, a first-time load) moves its mean by
	0.5 ms, which no order of A and B cancels) */
#define AB_SLICE_MAX 96
	float slice_ms[2][AB_SLICE_MAX];
	int slice_n[2];
} abi;

#if defined(HALO_DC_PARTICLE_NATIVE_AB) || defined(HALO_DC_LIGHT_VOLUME_NATIVE_AB) || defined(HALO_DC_DECALS_NATIVE_AB) || \
	defined(HALO_DC_DECALS_NATIVE_CLIP_AB) || defined(HALO_DC_MODEL_LIGHTS_REF_AB) || defined(HALO_DC_MEMSET_MOVCA_AB)
/* (phase PSK, 2026-11-24, and DCL's: each side's frames kept, frame time and effects line, for the worst 5% of each side's frames
in the window ("ab-worst5:"), so that the fight's bursts read net of the nulls; a frame in which anything reached dcload's
console (dc_stub.c's count) is left out and counted) */
#define AB_WORST5 1
#define AB_WORST5_MAX 256
extern volatile unsigned long halo_dc_probe_dcload_writes; /* (dc_stub.c) */
static struct
{
	unsigned long long prev_effects;
	unsigned long prev_writes, skipped[2];
	unsigned int frame_us[2][AB_WORST5_MAX], effects_us[2][AB_WORST5_MAX];
	int n[2];
} abw;

static void ab_worst5_frame(unsigned long long now, unsigned long long frame_us, int side)
{
	unsigned long writes = halo_dc_probe_dcload_writes;
	unsigned long long effects;

	line_charge(now);
	effects = bench.lines[DC_BENCH_LINE_EFFECTS] - abw.prev_effects;
	if (writes != abw.prev_writes || !frame_us)
		abw.skipped[side]++;
	else if (abw.n[side] < AB_WORST5_MAX)
	{
		abw.frame_us[side][abw.n[side]] = (unsigned int)frame_us;
		abw.effects_us[side][abw.n[side]++] = (unsigned int)effects;
	}
	/* (the bench's lines reset after an interval's report, later in this frame) */
	abw.prev_effects = bench.frame % DC_BENCH_INTERVAL == 0 ? 0 : bench.lines[DC_BENCH_LINE_EFFECTS];
	abw.prev_writes = writes;
}

static void ab_worst5_print(int side)
{
	static unsigned char used[AB_WORST5_MAX];
	int n = abw.n[side], take = (n + 19) / 20, k, row, best;
	double frame = 0.0, effects = 0.0, all_frame = 0.0, all_effects = 0.0;

	memset(used, 0, sizeof(used));
	for (row = 0; row < n; row++)
	{
		all_frame += abw.frame_us[side][row];
		all_effects += abw.effects_us[side][row];
	}
	for (k = 0; k < take; k++)
	{
		for (best = -1, row = 0; row < n; row++)
			if (!used[row] && (best < 0 || abw.frame_us[side][row] > abw.frame_us[side][best]))
				best = row;
		used[best] = 1;
		frame += abw.frame_us[side][best];
		effects += abw.effects_us[side][best];
	}
	printf("ab-worst5: window=%d side=%c name=%s frames=%d skipped=%lu worst5=%d worst5_ms=%.2f worst5_effects_ms=%.2f "
		"kept_ms=%.2f kept_effects_ms=%.2f\n", ab.window, side ? 'b' : 'a', ab_windows[ab.window].name, n,
		abw.skipped[side], take, take ? frame / take / 1000.0 : 0.0, take ? effects / take / 1000.0 : 0.0,
		n ? all_frame / n / 1000.0 : 0.0, n ? all_effects / n / 1000.0 : 0.0);
	abw.n[side] = 0;
	abw.skipped[side] = 0;
}
#endif

#ifdef HALO_DC_PROBE_N153
static unsigned long long n153_render_seen, n153_render_sum[2];
static unsigned long n153_render_frames[2], n153_render_over33[2], n153_render_over25[2];
#endif

static void ab_slice_flags(int side)
{
	int window = side ? ab.window : 0;

	dc_ab_flags = ab_windows[window].flags;
	dc_ab_flags2 = ab_windows[window].flags2;
	dc_ab_flags3 = ab_windows[window].flags3;
	dc_ab_flags4 = ab_windows[window].flags4;
	dc_ab_flags5 = ab_windows[window].flags5;
#if defined(HALO_DC_TICK_AB)
#ifdef HALO_DC_TICK_AB_NULLS
	dc_tick_ab = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_tick_ab = dc_ab_flags5 & ~(1u << 7);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_OEV2V_AB)
#ifdef HALO_DC_OEV2V_AB_NULLS
	dc_oev2v_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_oev2v_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_NATIVE_LIGHTS_AB)
#ifdef HALO_DC_NATIVE_LIGHTS_AB_NULLS
	dc_lpn_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_lpn_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_LN_AB)
#ifdef HALO_DC_LN_AB_NULLS
	dc_ln_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_ln_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_KS_AB)
#ifdef HALO_DC_KS_AB_NULLS
	dc_ks_flags = HALO_DC_KS_AB_BASE; /* (every window a null: the windows' places' own bias) */
#else
	dc_ks_flags = HALO_DC_KS_AB_BASE | (dc_ab_flags5 & ~(1u << 31));
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_RX_AB)
#ifdef HALO_DC_RX_AB_NULLS
	dc_rx_flags = HALO_DC_RX_AB_BASE; /* (every window a null: the windows' places' own bias) */
#else
	dc_rx_flags = HALO_DC_RX_AB_BASE | (dc_ab_flags5 & ~(1u << 31));
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_TPX_AB)
#ifdef HALO_DC_TPX_AB_NULLS
	dc_tpx_flags = HALO_DC_TPX_AB_BASE; /* (every window a null: the windows' places' own bias) */
#else
	dc_tpx_flags = HALO_DC_TPX_AB_BASE | (dc_ab_flags5 & ~(1u << 31));
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_SW7_AB)
#ifdef HALO_DC_SW7_AB_NULLS
	dc_sw7_flags = HALO_DC_SW7_AB_BASE; /* (every window a null: the windows' places' own bias) */
#else
	dc_sw7_flags = HALO_DC_SW7_AB_BASE | (dc_ab_flags5 & ~(1u << 31));
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PN_AB)
#ifdef HALO_DC_PN_AB_NULLS
	dc_pn_flags = HALO_DC_PN_AB_BASE; /* (every window a null: the windows' places' own bias) */
#else
	dc_pn_flags = HALO_DC_PN_AB_BASE | (dc_ab_flags5 & ~(1u << 31));
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_FTIS_AB)
#ifdef HALO_DC_FTIS_AB_NULLS
	dc_ftis_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_ftis_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_EC_AB)
#ifdef HALO_DC_EC_AB_NULLS
	dc_ec_flags = HALO_DC_EC_AB_BASE; /* (every window a null: the windows' places' own bias) */
#else
	dc_ec_flags = HALO_DC_EC_AB_BASE | (dc_ab_flags5 & ~(1u << 31));
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_FB_AB)
#ifdef HALO_DC_FB_AB_NULLS
	dc_fb_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_fb_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_FN_AB)
#ifdef HALO_DC_FN_AB_NULLS
	dc_fn_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_fn_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_GT_AB)
#ifdef HALO_DC_GT_AB_NULLS
	dc_gt_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_gt_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_DV_AB) || defined(HALO_DC_DVB_AB)
#if defined(HALO_DC_DV_AB_NULLS) || defined(HALO_DC_DVB_AB_NULLS)
	dc_dv_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_dv_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N171)
#ifdef HALO_DC_PROBE_N171_NULLS
	dc_n171_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_n171_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N165_AB)
	dc_n165_flags = dc_ab_flags5 & ~(1u << 31);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_BKL)
	dc_bkl_flags = dc_ab_flags5 & ~(15u << 28);
	/* (the SW1 items' bits, with main's defaults on in every window; the memset's A/B bit) */
	dc_sw1_flags = BKL_SW1_BASE |
		(DC_BKL(DC_BKL_STATIC_KEEP) ? DC_SW1_STATIC_KEEP : 0u) |
		(DC_BKL(DC_BKL_FADE_INLINE) ? DC_SW1_FADE_INLINE : 0u) |
		(DC_BKL(DC_BKL_FEATURE_REJECT) ? DC_SW1_FEATURE_REJECT : 0u) |
		(DC_BKL(DC_BKL_FOG_LEAN) ? DC_SW1_FOG_LEAN : 0u) |
		(DC_BKL(DC_BKL_FOV_TAN) ? DC_SW1_FOV_TAN : 0u) |
		(DC_BKL(DC_BKL_LIGHT_LISTS) ? DC_SW1_LIGHT_LISTS : 0u);
	dc_ab_flags4 = DC_BKL(DC_BKL_MEMSET_MOVCA) ? DC_AB4_MEMSET_MOVCA : 0u;
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_SW1)
	dc_sw1_flags = dc_ab_flags5 & ~(15u << 28);
#if defined(HALO_DC_PROBE_SW1_KEEP) || defined(HALO_DC_PROBE_SW1_BH) || defined(HALO_DC_PROBE_SW1_BHD) || defined(HALO_DC_PROBE_SW1_BHC) || defined(HALO_DC_PROBE_SW1_PT) || defined(HALO_DC_PROBE_SW1_BL) || defined(HALO_DC_PROBE_SW1_ML)
	dc_sw1_flags |= DC_SW1_EQUIPMENT_UNTESTED | DC_SW1_COLLISION; /* (SW2's keep confirm: D1 and CK, on by default, in every window, both sides: the base) */
#endif
#if defined(HALO_DC_PROBE_SW1_PT) || defined(HALO_DC_PROBE_SW1_BL) || defined(HALO_DC_PROBE_SW1_ML)
	dc_sw1_flags |= DC_SW1_IMPACT_DECALS; /* (CB-E's confirm: BH, on by default (D274), in every window, both sides: the base) */
#endif
#ifdef HALO_DC_PROBE_SW1_ML
	dc_sw1_flags |= DC_SW1_PARTICLE_THIN | DC_SW1_BODY_LEAST_LOD; /* (ML's confirm: CB-E and BL0, on by default (D276, D277), in every window, both sides: the base) */
#endif
#ifdef HALO_DC_PROBE_SW1_BHC
	dc_sw1_flags |= DC_SW1_IMPACT_DRAW; /* (BH's creation share: impact decals not drawn on either side) */
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N166_AB)
#ifdef HALO_DC_PROBE_N166_NULLS
	dc_n166_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
	dc_n166_flags = dc_ab_flags5 & ~(1u << 31);
#endif
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N164_AB)
	{
		extern unsigned int dc_n164_flags;

#ifdef HALO_DC_PROBE_N164_NULLS
		dc_n164_flags = 0; /* (every window a null: the windows' places' own bias) */
#else
		dc_n164_flags = dc_ab_flags5 & ~(1u << 31);
#endif
		dc_ab_flags5 = 0;
	}
#elif defined(HALO_DC_PROBE_OGL)
	dc_ogl_flags = dc_ab_flags5 & ~(15u << 28);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_SW4)
	dc_sw4_flags = dc_ab_flags5 & ~(15u << 28);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_VL)
	dc_vl_flags = dc_ab_flags5 & ~(15u << 28);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N162)
	dc_n162_flags = dc_ab_flags5 & ~(15u << 28);
	dc_sound_fix_flags = N162_SOUND_FIXES & ~(DC_N162(DC_N162_NO_C) ? DC_SOUND_FIX_C : 0u);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_HUD_HALF_RATE_AB)
	dc_hha_flags = dc_ab_flags5 & ~(1u << 31);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_HUD_RETAINED_WIDE_AB)
	dc_hudw_flags = dc_ab_flags5 & ~(1u << 31);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_NH)
	dc_nh_flags = dc_ab_flags5 & ~(1u << 31);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N154)
	dc_n154_flags = dc_ab_flags5 & ~(1u << 31);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N153)
	dc_n153_flags = dc_ab_flags5 & ~(1u << 31);
	dc_ab_flags5 = 0;
#elif defined(HALO_DC_PROBE_N140)
	dc_n140_flags = dc_ab_flags5 & ~(1u << 31); /* (bit 31: the closing null's own, so it is a window of its own) */
	dc_ab_flags5 = 0;
#endif
#ifdef HALO_DC_SOUND_FIXES_AB
	dc_sound_fix_flags = dc_ab_flags5 & ~(1u << 31); /* (bit 31: the closing null's own) */
	dc_ab_flags5 = 0;
#endif
}

/* port (2026-11-09): a report's time is not a slice's. The slice's wall clock starts where the slice before it ended, in
the frame whose end runs the interval's report, and the report (the bench line, the windows' own prints, whatever the build
prints) comes after that; the bench takes it out of its own clock (report_ms) but the slices' did not. Every window starts on
a report's frame, so side A always took that report and two of the three in a window: A read 2 to 3 ms over B in a null window
(flips A/B on 260, 2026-11-09). The wall clock now leaves out the same time */
static void ab_slice_exclude(unsigned long long spent)
{
	abi.slice_started += spent;
}

/* (A, B, B, A, A, B, B, A, ...: 0 is A, 1 is B) */
static int ab_slice_side(unsigned long slice)
{
	return (int)(((slice + 1) >> 1) & 1);
}

static void ab_slice_snapshot(int zero)
{
	int index;

	for (index = 0; index < DC_BENCH_LINE_COUNT; index++)
		abi.lines[index] = zero ? 0 : bench.lines[index];
	abi.audio = zero ? 0 : bench.totals[DC_BENCH_AUDIO];
	abi.refused = zero ? 0 : bench.counts[DC_BENCH_PASSES_REFUSED];
	abi.render = zero ? 0 : bench.counts[DC_BENCH_RENDER_US];
	abi.ticks = zero ? 0 : bench.ticks;
}

static void ab_slice_print(int side)
{
	double n = (double)abi.frames[side];
	float *values = side ? ab.values[ab.window] : abi.values_a[ab.window];
	double *sums = abi.sums[side];
	int index;

	float sorted[AB_SLICE_MAX], median = 0.0f, trimmed = 0.0f;
	char list[AB_SLICE_MAX * 8 + 8];
	int count = abi.slice_n[side], at, other, length = 0;

	for (index = 0; index < AB_VALUE_COUNT; index++)
		values[index] = (float)(index == AB_WORST || index == AB_REFUSED ? sums[index] : sums[index] / n);
	list[0] = '\0';
	for (at = 0; at < count; at++)
	{
		float value = abi.slice_ms[side][at];

		length += snprintf(list + length, sizeof(list) - length, at ? ",%.1f" : "%.1f", value);
		for (other = at; other > 0 && sorted[other - 1] > value; other--)
			sorted[other] = sorted[other - 1];
		sorted[other] = value;
	}
	if (count)
		median = count & 1 ? sorted[count / 2] : (sorted[count / 2 - 1] + sorted[count / 2]) * 0.5f;
	if (count > 2)
	{
		for (at = 1; at < count - 1; at++)
			trimmed += sorted[at];
		trimmed /= (float)(count - 2); /* (the mean without the slowest and the fastest slice) */
	}
	printf("ab: window=%d side=%c name=%s flags=%d frames=%lu frame_ms=%.2f worst_ms=%.1f tick_ms=%.2f prep_ms=%.2f "
		"structure_ms=%.2f objects_ms=%.2f effects_ms=%.2f hud_ms=%.2f sound_ms=%.2f present_ms=%.2f other_ms=%.2f "
		"passes_refused=%.0f wall_ms=%.2f render_ms=%.2f ticks=%.2f wall_med_ms=%.2f wall_trim_ms=%.2f slice_ms=%s\n", ab.window, side ? 'b' : 'a',
		ab_windows[ab.window].name, (side ? ab_windows[ab.window] : ab_windows[0]).flags, abi.frames[side],
		values[AB_FRAME], values[AB_WORST], abi.tick[side] / n, values[AB_PREP], values[AB_STRUCTURE],
		values[AB_OBJECTS], values[AB_EFFECTS], values[AB_HUD], abi.sound[side] / n, values[AB_PRESENT],
		abi.other[side] / n, values[AB_REFUSED], values[AB_WALL], values[AB_RENDER], values[AB_TICKS], median, trimmed, list);
#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
	{
		/* (its time left out of the slices' clock, as a report's) */
		unsigned long long began = timer_us_gettime64();

		printf("ab-sound: window=%d side=%c name=%s underruns=%lu restarts=%lu late=%lu updates=%lu "
			"gap_most_ms=%.1f\n", ab.window, side ? 'b' : 'a', ab_windows[ab.window].name, ab_sound_sums[side][0],
			ab_sound_sums[side][1], ab_sound_sums[side][2], ab_sound_sums[side][3],
			(double)ab_sound_gap_most[side] / 1000.0);
		memset(ab_sound_sums[side], 0, sizeof(ab_sound_sums[side]));
		ab_sound_gap_most[side] = 0;
		ab_slice_exclude(timer_us_gettime64() - began);
	}
#endif
}

/* called every frame from dc_bench_frame: the slices' ends close into their side's sums, the window's end prints
both sides and switches to the next window */
static void ab_slice(unsigned long long now, unsigned long long frame_us)
{
	double sums[AB_VALUE_COUNT], lines[DC_BENCH_LINE_COUNT];
	int side, index;

	if (ab.done || bench.frame < AB_START)
		return;
	if (bench.frame == AB_START)
	{
		/* (the windows to run: window 0, then each whose switches are not window 0's) */
		abi.count = 0;
		abi.order[abi.count++] = 0;
		for (index = 1; index < AB_WINDOW_COUNT; index++)
			if (ab_windows[index].flags != ab_windows[0].flags || ab_windows[index].flags2 != ab_windows[0].flags2 ||
				ab_windows[index].flags3 != ab_windows[0].flags3 || ab_windows[index].flags4 != ab_windows[0].flags4 ||
				ab_windows[index].flags5 != ab_windows[0].flags5)
				abi.order[abi.count++] = index;
		abi.position = 0;
		ab.window = abi.order[0];
		abi.slice = 0;
		abi.slices = HALO_DC_AB / HALO_DC_AB_INTERLEAVE;
		abi.worst_us = 0;
		line_charge(now);
		ab_slice_snapshot(bench.frame % DC_BENCH_INTERVAL == 0);
		abi.slice_started = now;
		ab_slice_flags(ab_slice_side(0));
		abi.started = 1;
#ifdef AB_WORST5
		abw.prev_effects = abi.lines[DC_BENCH_LINE_EFFECTS];
		abw.prev_writes = halo_dc_probe_dcload_writes;
#endif
#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
		ab_sound_slice(-1);
		dc_aica_arm_report(-1);
#endif
		return;
	}
#ifdef AB_WORST5
	ab_worst5_frame(now, frame_us, ab_slice_side(abi.slice));
#endif
	if (frame_us > abi.worst_us)
		abi.worst_us = frame_us;
#ifdef HALO_DC_PROBE_N153
	{
		/* (PROBE N153: each frame's render, its last scene's (the bench's render count's step), by side: the share
		over 33.3 and 25 ms) */
		unsigned long long render = bench.counts[DC_BENCH_RENDER_US], step = render - n153_render_seen;
		int on = ab_slice_side(abi.slice);

		n153_render_seen = render;
		if (step && step < 200000)
		{
			n153_render_frames[on]++;
			n153_render_sum[on] += step;
			n153_render_over33[on] += step > 33333;
			n153_render_over25[on] += step > 25000;
		}
	}
#endif
	if ((bench.frame - AB_START) % HALO_DC_AB_INTERLEAVE)
		return;
	/* (a slice ends: its sums to the side that ran) */
	line_charge(now);
	side = ab_slice_side(abi.slice);
	for (index = 0; index < DC_BENCH_LINE_COUNT; index++)
		lines[index] = (double)(bench.lines[index] - abi.lines[index]) / 1000.0;
	memset(sums, 0, sizeof(sums));
	sums[AB_FRAME] = (double)(now - abi.slice_started) / 1000.0;
	sums[AB_WALL] = sums[AB_FRAME];
	sums[AB_WORST] = (double)abi.worst_us / 1000.0;
	sums[AB_PREP] = lines[DC_BENCH_LINE_PREP];
	sums[AB_STRUCTURE] = lines[DC_BENCH_LINE_STRUCTURE];
	sums[AB_OBJECTS] = lines[DC_BENCH_LINE_OBJECTS];
	sums[AB_EFFECTS] = lines[DC_BENCH_LINE_EFFECTS];
	sums[AB_HUD] = lines[DC_BENCH_LINE_HUD];
	sums[AB_PRESENT] = lines[DC_BENCH_LINE_PRESENT];
	sums[AB_REFUSED] = (double)(bench.counts[DC_BENCH_PASSES_REFUSED] - abi.refused);
	sums[AB_RENDER] = (double)(bench.counts[DC_BENCH_RENDER_US] - abi.render) / 1000.0;
	sums[AB_TICK] = lines[DC_BENCH_LINE_TICK];
	sums[AB_TICKS] = (double)(bench.ticks - abi.ticks);
	for (index = 0; index < AB_VALUE_COUNT; index++)
		if (index == AB_WORST)
		{
			if (sums[index] > abi.sums[side][index])
				abi.sums[side][index] = sums[index];
		}
		else
			abi.sums[side][index] += sums[index];
	if (abi.slice_n[side] < AB_SLICE_MAX)
		abi.slice_ms[side][abi.slice_n[side]++] = (float)(sums[AB_FRAME] / (double)HALO_DC_AB_INTERLEAVE);
	abi.sound[side] += lines[DC_BENCH_LINE_SOUND] + (double)(bench.totals[DC_BENCH_AUDIO] - abi.audio) / 1000.0;
	abi.tick[side] += lines[DC_BENCH_LINE_TICK];
	abi.other[side] += lines[DC_BENCH_LINE_OTHER];
	abi.frames[side] += HALO_DC_AB_INTERLEAVE;
	abi.worst_us = 0;
#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
	ab_sound_slice(side);
#endif
	/* (the bench's own sums reset after an interval's report, which is later in this frame) */
	ab_slice_snapshot(bench.frame % DC_BENCH_INTERVAL == 0);
	abi.slice_started = now;
	if (++abi.slice < abi.slices)
	{
		ab_slice_flags(ab_slice_side(abi.slice));
		return;
	}
	/* (the window's end: both sides) */
	ab_slice_print(0);
	ab_slice_print(1);
#ifdef HALO_DC_PROBE_N153
	for (index = 0; index < 2; index++)
	{
		printf("ab-n153: window=%d side=%c name=%s frames=%lu render_ms=%.2f over33=%.2f over25=%.2f masks=%lu "
			"mask_bytes=%lu mask_bytes_most=%lu mask_reads=%lu mask_queries=%lu\n", ab.window,
			index ? 'b' : 'a', ab_windows[ab.window].name, n153_render_frames[index], n153_render_frames[index] ?
			(double)n153_render_sum[index] / 1000.0 / (double)n153_render_frames[index] : 0.0, n153_render_frames[index] ?
			100.0 * (double)n153_render_over33[index] / (double)n153_render_frames[index] : 0.0,
			n153_render_frames[index] ? 100.0 * (double)n153_render_over25[index] / (double)n153_render_frames[index] : 0.0,
			halo_dc_n153_mask_count, halo_dc_n153_mask_bytes, halo_dc_n153_mask_bytes_most, halo_dc_n153_mask_reads,
			halo_dc_n153_mask_queries);
		n153_render_frames[index] = n153_render_sum[index] = n153_render_over33[index] = n153_render_over25[index] = 0;
	}
#endif
#ifdef AB_WORST5
	{
		unsigned long long began = timer_us_gettime64();

		ab_worst5_print(0);
		ab_worst5_print(1);
		ab_slice_exclude(timer_us_gettime64() - began);
		abw.prev_writes = halo_dc_probe_dcload_writes;
	}
#endif
#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
	{
		unsigned long long began = timer_us_gettime64();

		dc_aica_arm_report(ab.window);
		ab_slice_exclude(timer_us_gettime64() - began);
	}
#endif
	abi.ran[ab.window] = 1;
	memset(abi.sums, 0, sizeof(abi.sums));
	memset(abi.sound, 0, sizeof(abi.sound));
	memset(abi.tick, 0, sizeof(abi.tick));
	memset(abi.other, 0, sizeof(abi.other));
	abi.frames[0] = abi.frames[1] = 0;
	abi.slice_n[0] = abi.slice_n[1] = 0;
	abi.slice = 0;
	if (++abi.position < abi.count)
	{
		ab.window = abi.order[abi.position];
		ab_slice_flags(ab_slice_side(0));
		return;
	}
	ab_finish();
}
#endif

/* an interval's lines into the current window; the next window's switches
at its end */
static void ab_interval(unsigned long frames, double frame_ms, double worst_ms, const double *ms, double sound_ms,
	double tick_ms, double ticks, unsigned long long passes_refused, double render_ms)
{
	double n = (double)frames;
	int index;

#ifdef HALO_DC_AB_INTERLEAVE
	(void)frames; (void)frame_ms; (void)worst_ms; (void)ms; (void)sound_ms; (void)tick_ms; (void)ticks;
	(void)passes_refused; (void)render_ms; (void)index; (void)n;
	return; /* (ab_slice's) */
#else
	if (ab.done || bench.frame < AB_START)
		return;
	if (bench.frame == AB_START)
	{
		ab.started = timer_us_gettime64();
		/* (the first window's switches: a baseline with switches of its
		own, tier B's, was measured with none) */
		dc_ab_flags = ab_windows[0].flags;
		dc_ab_flags2 = ab_windows[0].flags2;
		dc_ab_flags3 = ab_windows[0].flags3;
		dc_ab_flags4 = ab_windows[0].flags4;
		dc_ab_flags5 = ab_windows[0].flags5;
#ifdef HALO_DC_STALLS
		stall_begin(0);
#endif
#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
		ab_sound_slice(-1);
		dc_aica_arm_report(-1);
		ab.started = timer_us_gettime64();
#endif
		return;
	}
	if (ab.discard)
	{
		/* (an interval left out: the window's clock starts again after it) */
		ab.discard--;
#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
		ab_sound_slice(-1);
#endif
		ab.started = timer_us_gettime64();
		printf("ab: left out, an interval of window %d: frames %lu, frame_ms %.2f, worst_ms %.1f\n", ab.window, frames,
			frame_ms, worst_ms);
		return;
	}
	ab.sums[AB_FRAME] += frame_ms * n;
	if (worst_ms > ab.sums[AB_WORST])
		ab.sums[AB_WORST] = worst_ms;
	ab.sums[AB_PREP] += ms[DC_BENCH_LINE_PREP] * n;
	ab.sums[AB_STRUCTURE] += ms[DC_BENCH_LINE_STRUCTURE] * n;
	ab.sums[AB_OBJECTS] += ms[DC_BENCH_LINE_OBJECTS] * n;
	ab.sums[AB_EFFECTS] += ms[DC_BENCH_LINE_EFFECTS] * n;
	ab.sums[AB_HUD] += ms[DC_BENCH_LINE_HUD] * n;
	ab.sums[AB_PRESENT] += ms[DC_BENCH_LINE_PRESENT] * n;
	ab.sums[AB_REFUSED] += (double)passes_refused;
	ab.sums[AB_RENDER] += render_ms * n;
	ab.sound += sound_ms * n;
	ab.tick += tick_ms * ticks * n;
	ab.sums[AB_TICK] += tick_ms * ticks * n;
	ab.sums[AB_TICKS] += ticks * n;
	ab.other += ms[DC_BENCH_LINE_OTHER] * n;
	ab.frames += frames;
	if (ab.frames < HALO_DC_AB)
		return;
	n = (double)ab.frames;
	{
		/* (to now: the reports of the window's intervals but its last, whose
		is still to come, and which the quiet window has none of) */
		unsigned long long now = timer_us_gettime64();

		ab.sums[AB_WALL] = (double)(now - ab.started) / 1000.0;
		ab.started = now;
	}
	for (index = 0; index < AB_VALUE_COUNT; index++)
		ab.values[ab.window][index] = (float)(index == AB_WORST || index == AB_REFUSED ? ab.sums[index] : ab.sums[index] / n);
	/* (the serial port back after a quiet window, for its line) */
	if (ab_windows[ab.window].flags & DC_AB_QUIET)
		dbgio_enable();
	printf("ab: window=%d name=%s flags=%d frames=%lu frame_ms=%.2f worst_ms=%.1f tick_ms=%.2f prep_ms=%.2f "
		"structure_ms=%.2f objects_ms=%.2f effects_ms=%.2f hud_ms=%.2f sound_ms=%.2f present_ms=%.2f other_ms=%.2f "
		"passes_refused=%.0f wall_ms=%.2f render_ms=%.2f ticks=%.2f\n", ab.window, ab_windows[ab.window].name, ab_windows[ab.window].flags, ab.frames,
		ab.values[ab.window][AB_FRAME], ab.values[ab.window][AB_WORST], ab.tick / n, ab.values[ab.window][AB_PREP],
		ab.values[ab.window][AB_STRUCTURE], ab.values[ab.window][AB_OBJECTS], ab.values[ab.window][AB_EFFECTS],
		ab.values[ab.window][AB_HUD], ab.sound / n, ab.values[ab.window][AB_PRESENT], ab.other / n,
		ab.values[ab.window][AB_REFUSED], ab.values[ab.window][AB_WALL], ab.values[ab.window][AB_RENDER],
		ab.values[ab.window][AB_TICKS]);
#if defined(HALO_DC_SOUND_ARM7_AB) || defined(HALO_DC_SOUND_SND2_AB)
	/* (A2: the window's underruns, restarts and late joins, and the ARM's counters; the next window's clock starts
	after them) */
	ab_sound_slice(0);
	printf("ab-sound: window=%d name=%s underruns=%lu restarts=%lu late=%lu updates=%lu gap_most_ms=%.1f\n", ab.window,
		ab_windows[ab.window].name, ab_sound_sums[0][0], ab_sound_sums[0][1], ab_sound_sums[0][2], ab_sound_sums[0][3],
		(double)ab_sound_gap_most[0] / 1000.0);
	memset(ab_sound_sums[0], 0, sizeof(ab_sound_sums[0]));
	ab_sound_gap_most[0] = 0;
	dc_aica_arm_report(ab.window);
	ab.started = timer_us_gettime64();
#endif
#ifdef HALO_DC_STALLS
	stall_end(ab.frames);
#endif
	memset(ab.sums, 0, sizeof(ab.sums));
	ab.sound = ab.tick = ab.other = 0.0;
	ab.frames = 0;
	if (++ab.window < AB_WINDOW_COUNT)
	{
		dc_ab_flags = ab_windows[ab.window].flags;
		dc_ab_flags2 = ab_windows[ab.window].flags2;
		dc_ab_flags3 = ab_windows[ab.window].flags3;
		dc_ab_flags4 = ab_windows[ab.window].flags4;
		dc_ab_flags5 = ab_windows[ab.window].flags5;
#ifdef HALO_DC_STALLS
		stall_begin(ab.window);
#endif
		/* (a quiet window: nothing on the serial port, KOS's debug output
		off until its end) */
		if (dc_ab_flags & DC_AB_QUIET)
			dbgio_disable();
		return;
	}
	ab_finish();
#endif
}

/* the last window done: the switches off, "ab: done" and the QR code(s) */
static void ab_finish(void)
{
	dc_ab_flags = 0;
	dc_ab_flags2 = 0;
	dc_ab_flags3 = 0;
	dc_ab_flags4 = 0;
	dc_ab_flags5 = 0;
#ifdef HALO_DC_PROBE_N140
	dc_n140_flags = 0;
#endif
#ifdef HALO_DC_PROBE_NH
	dc_nh_flags = 0;
#endif
#ifdef HALO_DC_HUD_HALF_RATE_AB
	dc_hha_flags = 0;
#endif
#ifdef HALO_DC_HUD_RETAINED_WIDE_AB
	dc_hudw_flags = 0;
#endif
#ifdef HALO_DC_SOUND_FIXES_AB
	dc_sound_fix_flags = 0;
#endif
#ifdef HALO_DC_PROBE_VL
	dc_vl_flags = 0;
#endif
#ifdef HALO_DC_PROBE_SW4
	dc_sw4_flags = 0;
#endif
#ifdef HALO_DC_PROBE_N162
	dc_n162_flags = 0;
	dc_sound_fix_flags = N162_SOUND_FIXES;
#endif
#ifdef HALO_DC_PROBE_BKL
	dc_bkl_flags = 0;
	dc_sw1_flags = BKL_SW1_BASE;
#elif defined(HALO_DC_PROBE_SW1)
	dc_sw1_flags = 0;
#endif
#ifdef HALO_DC_PROBE_OGL
	dc_ogl_flags = 0;
#endif
#ifdef HALO_DC_PROBE_N171
	dc_n171_flags = 0;
#endif
#if defined(HALO_DC_DV_AB) || defined(HALO_DC_DVB_AB)
	dc_dv_flags = 0;
	printf("dv: views alive %lu held %lu frozen %lu lean %lu fading %lu black %lu\n", dc_dead_view_counts[0], dc_dead_view_counts[1],
		dc_dead_view_counts[2], dc_dead_view_counts[3], dc_dead_view_counts[4], dc_dead_view_counts[5]);
#endif
#ifdef HALO_DC_GT_AB
	dc_gt_flags = 0;
#endif
#ifdef HALO_DC_FB_AB
	dc_fb_flags = 0;
#endif
#ifdef HALO_DC_FTIS_AB
	dc_ftis_flags = 0;
#endif
#ifdef HALO_DC_OEV2V_AB
	dc_oev2v_flags = 0;
#endif
#ifdef HALO_DC_KS_AB
	dc_ks_flags = HALO_DC_KS_AB_BASE;
#endif
#ifdef HALO_DC_RX_AB
	dc_rx_flags = HALO_DC_RX_AB_BASE;
#endif
#ifdef HALO_DC_LN_AB
	dc_ln_flags = 0;
#endif
#ifdef HALO_DC_NATIVE_LIGHTS_AB
	dc_lpn_flags = 0;
#endif
#ifdef HALO_DC_TPX_AB
	dc_tpx_flags = HALO_DC_TPX_AB_BASE;
#endif
#ifdef HALO_DC_SW7_AB
	dc_sw7_flags = HALO_DC_SW7_AB_BASE;
#endif
#ifdef HALO_DC_PN_AB
	dc_pn_flags = HALO_DC_PN_AB_BASE;
#endif
#ifdef HALO_DC_EC_AB
	dc_ec_flags = HALO_DC_EC_AB_BASE;
#endif
#ifdef HALO_DC_FN_AB
	dc_fn_flags = 0;
#endif
	ab.done = 1;
#ifdef HALO_DC_STALLS
	/* (PRFC0 KOS's clock again) */
	perf_cntr_stop(PRFC1);
	perf_cntr_timer_enable();
#endif
	printf("ab: done\n");
#if defined(HALO_DC_PERF_OVERLAY) && defined(HALO_DC_PATH_SPLIT)
	split_pages();
#elif defined(HALO_DC_PERF_OVERLAY) && defined(HALO_DC_STALLS)
	stall_pages();
#elif defined(HALO_DC_PERF_OVERLAY)
	{
		char texts[2][DC_QR_TEXT_SIZE], one[128]; /* (a window: 13 numbers) */
		int lengths[2], slot = 0, window, field, length;

		/* (the windows in order, into the second code when the first is
		full; the second's header is short, so that it holds four windows:
		disc 123's seven did not fit in the first's three and a second of
		347 bytes, and its code was refused: bench.py reads the scene and
		the commit from the first) */
		lengths[0] = snprintf(texts[0], sizeof(texts[0]), "A1 s=%s c=%s n=%d", halo_dc_build_scene,
			halo_dc_build_commit, HALO_DC_AB);
		lengths[1] = snprintf(texts[1], sizeof(texts[1]), "A1 n=%d", HALO_DC_AB);
		slot = 0;
		for (window = 0; window < AB_WINDOW_COUNT; window++)
		{
#ifdef HALO_DC_AB_INTERLEAVE
			/* (the windows that ran: the candidate's seven numbers a tenth of a ms, "KEY=", and the baseline's
			beside them over the same frames, "KEY.a=": frame, worst, prep, structure, objects, effects, hud) */
			if (!abi.ran[window])
				continue;
			length = snprintf(one, sizeof(one), " %s=", ab_windows[window].key);
			for (field = 0; field < AB_QR_FIELDS; field++)
				length += snprintf(one + length, sizeof(one) - length, "%s%.1f", field ? "," : "",
					ab.values[window][field]);
			length += snprintf(one + length, sizeof(one) - length, " %s.a=", ab_windows[window].key);
			for (field = 0; field < AB_QR_FIELDS; field++)
				length += snprintf(one + length, sizeof(one) - length, "%s%.1f", field ? "," : "",
					abi.values_a[window][field]);
#else
			length = snprintf(one, sizeof(one), " %s=", ab_windows[window].key);
			for (field = 0; field < AB_VALUE_COUNT; field++)
				length += snprintf(one + length, sizeof(one) - length, "%s%.*f", field ? "," : "",
					field == AB_REFUSED ? 0 : field == AB_WORST ? 1 : 2, ab.values[window][field]);
#endif
			if (slot == 0 && lengths[0] + length > DC_QR_MAXIMUM_BYTES)
				slot = 1;
			lengths[slot] += snprintf(texts[slot] + lengths[slot], sizeof(texts[slot]) - lengths[slot], "%s", one);
		}
		if (lengths[1] > DC_QR_MAXIMUM_BYTES)
			printf("ab: the windows do not fit in two codes (%d bytes in the second)\n", lengths[1]);
		deferred.qr_due = 0; /* (no H1 code over this one: report_deferred) */
		halo_dc_perf_overlay_qr(texts[0]);
		if (slot)
			halo_dc_perf_overlay_qr_slot(1, texts[1]);
	}
#endif
#ifdef HALO_DC_DCLOAD_CONSOLE
	halo_dc_dcload_finish();
#endif
}
#endif

/* the frames presented (dc_watchdog.c: a game that stops presenting) */
volatile unsigned long halo_dc_frames_presented;

#ifdef HALO_DC_PROBE_WORST_LINES
/* PROBE (phase N127, --probe-define HALO_DC_PROBE_WORST_LINES): every frame's lines kept from frame WORST5_FROM (up to
WORST5_CAP frames); every 120 frames from then, the worst 5% of the frames kept so far by frame time printed line by line
beside the mean of all of them ("worst5:"). A frame in which anything reached dcload's console (a round trip with
interrupts off: the bench line, the guard's heartbeat, the fight's report) is left out and counted. Never in a shipping
build */
#define WORST5_FROM 300
#define WORST5_CAP 1500
extern volatile unsigned long halo_dc_probe_dcload_writes; /* (dc_stub.c) */
static struct
{
	unsigned long long prev[DC_BENCH_LINE_COUNT], prev_audio;
	unsigned long prev_ticks, prev_writes, skipped;
	unsigned int frame_us[WORST5_CAP];
	unsigned int line_us[WORST5_CAP][DC_BENCH_LINE_COUNT];
	unsigned char ticks[WORST5_CAP];
	unsigned short frame_no[WORST5_CAP];
	int count;
} worst5;

static void worst5_frame(unsigned long long now, unsigned long long frame_us)
{
	unsigned long writes = halo_dc_probe_dcload_writes;
	int line, row = worst5.count, keep;

	line_charge(now);
	keep = bench.frame > WORST5_FROM && row < WORST5_CAP && writes == worst5.prev_writes && frame_us;
	if (bench.frame > WORST5_FROM && writes != worst5.prev_writes)
		worst5.skipped++;
	if (keep)
		worst5.frame_us[row] = (unsigned int)frame_us;
	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
	{
		unsigned long long us = bench.lines[line] - worst5.prev[line];

		if (line == DC_BENCH_LINE_SOUND)
			us += bench.totals[DC_BENCH_AUDIO] - worst5.prev_audio;
		if (keep)
			worst5.line_us[row][line] = (unsigned int)us;
		worst5.prev[line] = bench.lines[line];
	}
	worst5.prev_audio = bench.totals[DC_BENCH_AUDIO];
	if (keep)
	{
		worst5.ticks[row] = (unsigned char)(bench.ticks - worst5.prev_ticks);
		worst5.frame_no[row] = (unsigned short)bench.frame;
		worst5.count++;
	}
	worst5.prev_ticks = bench.ticks;
	worst5.prev_writes = writes;
}

static void worst5_report(void)
{
	static const char *const names[DC_BENCH_LINE_COUNT] =
		{ "other", "tick", "prep", "structure", "objects", "effects", "hud", "sound", "present", "idle" };
	static unsigned char used[WORST5_CAP];
	double sum[DC_BENCH_LINE_COUNT], all[DC_BENCH_LINE_COUNT], frame = 0.0, ticks = 0.0, all_frame = 0.0, least = 0.0;
	int n = worst5.count, take = (n + 19) / 20, k, row, line, length;
	char text[640], frames_text[256];
	int frames_length = 0;

	frames_text[0] = 0;
	if (n <= 0 || bench.frame < WORST5_FROM + 120 || bench.frame % 120)
		return;
	memset(used, 0, sizeof(used));
	memset(sum, 0, sizeof(sum));
	memset(all, 0, sizeof(all));
	for (row = 0; row < n; row++)
	{
		all_frame += worst5.frame_us[row];
		for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
			all[line] += worst5.line_us[row][line];
	}
	for (k = 0; k < take; k++)
	{
		int best = -1;

		for (row = 0; row < n; row++)
			if (!used[row] && (best < 0 || worst5.frame_us[row] > worst5.frame_us[best]))
				best = row;
		used[best] = 1;
		if (k < 12)
			frames_length += snprintf(frames_text + frames_length, sizeof(frames_text) - frames_length, " %u:%.0f:%.0f",
				worst5.frame_no[best], worst5.frame_us[best] / 1000.0, worst5.line_us[best][DC_BENCH_LINE_EFFECTS] / 1000.0);
		frame += worst5.frame_us[best];
		least = worst5.frame_us[best];
		ticks += worst5.ticks[best];
		for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
			sum[line] += worst5.line_us[best][line];
	}
	length = snprintf(text, sizeof(text), "worst5: frame=%lu n=%d of=%d skipped=%lu frame_ms=%.2f least_ms=%.1f "
		"mean_ms=%.2f ticks=%.2f", bench.frame, take, n, worst5.skipped, frame / 1000.0 / take, least / 1000.0,
		all_frame / 1000.0 / n, ticks / take);
	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
		length += snprintf(text + length, sizeof(text) - length, " %s=%.2f/%.2f", names[line], sum[line] / 1000.0 / take,
			all[line] / 1000.0 / n);
	printf("%s\n", text);
	printf("worst5f: frame=%lu (frame:ms:effects ms)%s\n", bench.frame, frames_text);
}

static void worst5_reset(void)
{
	memset(worst5.prev, 0, sizeof(worst5.prev));
	worst5.prev_audio = 0;
	worst5.prev_ticks = 0;
}
#endif

#ifdef HALO_DC_PROBE_HITCH
/* PROBE (phase WH, --probe-define HALO_DC_PROBE_HITCH; never in a shipping build): every frame from HITCH_FROM kept (its
time, its lines, the time spent in dcload's console writes and in disc reads during it, from any thread), and told once at
the bench's end (frame HITCH_END or dcload's done), so the probe itself adds no write to the frames it measures: each
frame over 1.6x the median line by line, the worst frames with no write, and the gaps between the slow frames */
#define HITCH_FROM 240
#ifdef HALO_DC_PROBE_HITCH_SHORT
#define HITCH_END 830 /* (a Flycast bench's run: 14 lines of 60 frames) */
#else
#define HITCH_END 1490
#endif
#define HITCH_CAP 1260
extern volatile unsigned long halo_dc_probe_dcload_writes, halo_dc_probe_dcload_write_us; /* (dc_stub.c) */
extern volatile unsigned long halo_dc_probe_reads, halo_dc_probe_read_us; /* (dc_posix.c) */
#if defined(HALO_DC_PROBE_N150) && defined(HALO_DC_PROBE_N150_FIRE)
/* (phase N150's fire split, a Flycast count: 33-35 player_aim_projectile, unit_adjust_projectile_ray,
object_force_inside_bsp) */
#define HITCH_PARTS 36
typedef unsigned short hitch_calls_t;
#define HITCH_CALLS_MAX 65535
#elif defined(HALO_DC_PROBE_N150)
/* (phase N150: seven more parts, slots 18-24: biped_limp_noodle_relax_nodes_onto_environment, unit_died, player_spawn,
projectile_detonate, _sound_cache_sound_request, biped_update_dead, particle_system_new_unattached; calls kept to 65535) */
#define HITCH_PARTS 33 /* (and 25-32: sound_render's refresh_listener + process_looping_sounds, refresh_sounds,
prioritize_sounds, update_channels, sound_cache_idle; sound_new_impulse; trigger_create_projectiles, weapon_effect_new) */
typedef unsigned short hitch_calls_t;
#define HITCH_CALLS_MAX 65535
#else
#define HITCH_PARTS 18
typedef unsigned char hitch_calls_t;
#define HITCH_CALLS_MAX 255
#endif
/* the parts timed in the game (inclusive; a slot's nested calls once): weapon_trigger_fire, object_new,
projectile_update, projectile_collision, effect_new_*, decal_new, decal_new_from_collision, collision_test_vector,
material_effect_new*, object_delete, decal_clip_to_surface, rasterizer_decal_vertices_new, decal_insert,
_texture_cache_bitmap_get_hardware_format, rasterizer_decal_vertices_lock and _unlock,
rasterizer_decal_record, dc_hv_decal_born */
static unsigned long long hitch_part_ns[HITCH_PARTS];
static unsigned long hitch_part_calls[HITCH_PARTS];
static int hitch_part_depth[HITCH_PARTS];

unsigned long long halo_dc_probe_part_begin(int slot)
{
	if (hitch_part_depth[slot]++)
		return 0;
	return timer_ns_gettime64();
}

void halo_dc_probe_part_end(int slot, unsigned long long start)
{
	hitch_part_depth[slot]--;
	if (!start)
		return;
	hitch_part_ns[slot] += timer_ns_gettime64() - start;
	hitch_part_calls[slot]++;
}

static struct
{
	unsigned long long prev[DC_BENCH_LINE_COUNT], prev_audio;
	unsigned long prev_ticks, prev_writes, prev_write_us, prev_reads, prev_read_us;
	unsigned int frame_us[HITCH_CAP], write_us[HITCH_CAP], read_us[HITCH_CAP];
	unsigned short line_8us[HITCH_CAP][DC_BENCH_LINE_COUNT];
	unsigned short part_8us[HITCH_CAP][HITCH_PARTS];
	hitch_calls_t part_calls[HITCH_CAP][HITCH_PARTS];
	unsigned long long prev_part_ns[HITCH_PARTS];
	unsigned long prev_part_calls[HITCH_PARTS];
	unsigned short frame_no[HITCH_CAP];
	unsigned char ticks[HITCH_CAP], writes[HITCH_CAP], reads[HITCH_CAP];
#ifdef HALO_DC_PROBE_N150
	unsigned short audio_8us[HITCH_CAP]; /* (the sound thread's time, within the sound line) */
#endif
	int count, told;
} hitch;

static void hitch_frame(unsigned long long now, unsigned long long frame_us)
{
	unsigned long writes = halo_dc_probe_dcload_writes, write_us = halo_dc_probe_dcload_write_us;
	unsigned long reads = halo_dc_probe_reads, read_us = halo_dc_probe_read_us;
	int line, row = hitch.count, keep;

	line_charge(now);
	keep = bench.frame > HITCH_FROM && row < HITCH_CAP && frame_us;
	if (keep)
	{
		hitch.frame_us[row] = (unsigned int)frame_us;
		hitch.write_us[row] = (unsigned int)(write_us - hitch.prev_write_us);
		hitch.read_us[row] = (unsigned int)(read_us - hitch.prev_read_us);
		hitch.writes[row] = (unsigned char)(writes - hitch.prev_writes > 255 ? 255 : writes - hitch.prev_writes);
		hitch.reads[row] = (unsigned char)(reads - hitch.prev_reads > 255 ? 255 : reads - hitch.prev_reads);
		hitch.ticks[row] = (unsigned char)(bench.ticks - hitch.prev_ticks);
		hitch.frame_no[row] = (unsigned short)bench.frame;
	}
	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
	{
		unsigned long long us = bench.lines[line] - hitch.prev[line];

		if (line == DC_BENCH_LINE_SOUND)
		{
			us += bench.totals[DC_BENCH_AUDIO] - hitch.prev_audio;
#ifdef HALO_DC_PROBE_N150
			if (keep)
			{
				unsigned long long audio = bench.totals[DC_BENCH_AUDIO] - hitch.prev_audio;

				hitch.audio_8us[row] = (unsigned short)(audio / 8 > 65535 ? 65535 : audio / 8);
			}
#endif
		}
		if (keep)
			hitch.line_8us[row][line] = (unsigned short)(us / 8 > 65535 ? 65535 : us / 8);
		hitch.prev[line] = bench.lines[line];
	}
	for (line = 0; line < HITCH_PARTS; line++)
	{
		unsigned long long ns = hitch_part_ns[line] - hitch.prev_part_ns[line];
		unsigned long calls = hitch_part_calls[line] - hitch.prev_part_calls[line];

		if (keep)
		{
			hitch.part_8us[row][line] = (unsigned short)(ns / 8000 > 65535 ? 65535 : ns / 8000);
			hitch.part_calls[row][line] = (hitch_calls_t)(calls > HITCH_CALLS_MAX ? HITCH_CALLS_MAX : calls);
		}
		hitch.prev_part_ns[line] = hitch_part_ns[line];
		hitch.prev_part_calls[line] = hitch_part_calls[line];
	}
	hitch.prev_audio = bench.totals[DC_BENCH_AUDIO];
	hitch.prev_ticks = bench.ticks;
	hitch.prev_writes = writes;
	hitch.prev_write_us = write_us;
	hitch.prev_reads = reads;
	hitch.prev_read_us = read_us;
	if (keep)
		hitch.count++;
}

/* (bench's interval reset zeroes bench.lines: the probe's own marks follow) */
static void hitch_reset(void)
{
	memset(hitch.prev, 0, sizeof(hitch.prev));
	hitch.prev_audio = 0;
	hitch.prev_ticks = 0;
}

static void hitch_print_row(const char *tag, int row)
{
	static const char *const names[DC_BENCH_LINE_COUNT] =
		{ "other", "tick", "prep", "structure", "objects", "effects", "hud", "sound", "present", "idle" };
	char text[1300];
	int length, line;

	length = snprintf(text, sizeof(text), "%s: frame=%u ms=%.1f ticks=%u writes=%u write_ms=%.1f reads=%u read_ms=%.1f", tag,
		hitch.frame_no[row], hitch.frame_us[row] / 1000.0, hitch.ticks[row], hitch.writes[row], hitch.write_us[row] / 1000.0,
		hitch.reads[row], hitch.read_us[row] / 1000.0);
	static const char *const parts[HITCH_PARTS] =
		{ "fire", "obj_new", "proj_upd", "proj_coll", "effect", "decal", "decal_coll", "coll_vec", "mat_eff", "obj_del",
		  "clip", "dvert_new", "dinsert", "tex_hw", "dlock", "dunlock",
		  "drecord", "hv_born"
#ifdef HALO_DC_PROBE_N150
		  , "limp", "died", "spawn", "detonate", "snd_req", "dead_upd", "psys_new",
		  "snd_listen", "snd_refresh", "snd_prio", "snd_chan", "snd_cache", "snd_impulse", "projectiles", "wfx_new"
#ifdef HALO_DC_PROBE_N150_FIRE
		  , "aim_assist", "adjust_ray", "force_inside"
#endif
#endif
		};

	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
		length += snprintf(text + length, sizeof(text) - length, " %s=%.1f", names[line], hitch.line_8us[row][line] * 0.008);
	length += snprintf(text + length, sizeof(text) - length, " |");
	for (line = 0; line < HITCH_PARTS; line++)
		length += snprintf(text + length, sizeof(text) - length, " %s=%.2f/%u", parts[line], hitch.part_8us[row][line] * 0.008,
			hitch.part_calls[row][line]);
	printf("%s\n", text);
}

#ifdef HALO_DC_PROBE_N150
/* PROBE (phase N150, with HALO_DC_PROBE_HITCH): the counts of frames over 80 and over 100 ms, then every kept frame, in
pieces of N150_PIECE bytes, each one dcload write (told after the measured frames): "n150f:" records by spaces, each
frame,us,ticks,writes,write_us,reads,read_us, the ten lines in 8 us, "a" and the sound thread's 8 us (in the sound
line), then each part with time or calls as slot:8us:calls. an internal note; dreamcast/tools/n150_hitches.py reads them */
#define N150_PIECE 400 /* (a piece stays under about 900 bytes: round 1 read whole on the console at up to 860) */
void halo_dc_dcload_write(const char *text, int length) __attribute__((weak)); /* (dc_stub.c, a dcload build) */
static char n150_piece[N150_PIECE + 1400]; /* (a record: up to about 7 + 10 + 1 + 33 fields) */
static int n150_length;

static void n150_flush(void)
{
	if (!n150_length)
		return;
	if (halo_dc_dcload_write)
		halo_dc_dcload_write(n150_piece, n150_length);
	else
	{
		n150_piece[n150_length] = 0;
		fputs(n150_piece, stdout);
	}
	n150_length = 0;
	halo_dc_frames_presented++; /* (the guard's hang watch: the report is a long frame, not a hang) */
}

static void n150_put(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void n150_put(const char *format, ...)
{
	va_list arguments;
	int length, room = (int)sizeof(n150_piece) - n150_length;

	va_start(arguments, format);
	length = vsnprintf(n150_piece + n150_length, (unsigned long)room, format, arguments);
	va_end(arguments);
	if (length > 0)
		n150_length += length < room ? length : room - 1;
}

static void n150_report(void)
{
	int n = hitch.count, row, line, over80 = 0, over100 = 0, over80_free = 0, over100_free = 0;

	for (row = 0; row < n; row++)
	{
		if (hitch.frame_us[row] > 80000)
		{
			over80++;
			if (!hitch.writes[row])
				over80_free++;
		}
		if (hitch.frame_us[row] > 100000)
		{
			over100++;
			if (!hitch.writes[row])
				over100_free++;
		}
	}
	printf("n150: frames=%d over80=%d over100=%d write-free over80=%d over100=%d parts=%d\n", n, over80, over100,
		over80_free, over100_free, HITCH_PARTS);
	for (row = 0; row < n; row++)
	{
		if (!n150_length)
			n150_put("n150f:");
		n150_put(" %u,%u,%u,%u,%u,%u,%u", hitch.frame_no[row], hitch.frame_us[row], hitch.ticks[row], hitch.writes[row],
			hitch.write_us[row], hitch.reads[row], hitch.read_us[row]);
		for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
			n150_put(",%u", hitch.line_8us[row][line]);
		n150_put(",a%u", hitch.audio_8us[row]);
		for (line = 0; line < HITCH_PARTS; line++)
			if (hitch.part_8us[row][line] || hitch.part_calls[row][line])
				n150_put(",%d:%u:%u", line, hitch.part_8us[row][line], hitch.part_calls[row][line]);
		if (n150_length > N150_PIECE)
		{
			n150_put("\n");
			n150_flush();
		}
	}
	if (n150_length)
		n150_put("\n");
	n150_flush();
#ifdef HALO_DC_PROBE_N150_GP
	{
		extern unsigned long halo_dc_n150_preloaded_glyphs; /* rasterizer_text.c */

		printf("n150: gp preloaded %lu glyphs\n", halo_dc_n150_preloaded_glyphs);
	}
#endif
	printf("n150: done\n");
}
#endif

static void hitch_report(void)
{
	static unsigned int sorted[HITCH_CAP];
	static unsigned char used[HITCH_CAP];
	int n = hitch.count, row, k, slow = 0, slow2 = 0, slow_writes = 0, last = -1, length = 0;
	double sum = 0.0, sum_free = 0.0, median, write_all = 0.0, read_all = 0.0;
	int n_free = 0, with_writes = 0, with_reads = 0;
	char gaps[600];

	if (hitch.told || n <= 0)
		return;
	hitch.told = 1;
	for (row = 0; row < n; row++)
	{
		unsigned int v = hitch.frame_us[row];
		int at = row;

		while (at > 0 && sorted[at - 1] > v)
		{
			sorted[at] = sorted[at - 1];
			at--;
		}
		sorted[at] = v;
		sum += v;
		write_all += hitch.write_us[row];
		read_all += hitch.read_us[row];
		if (hitch.writes[row])
			with_writes++;
		else
		{
			sum_free += v;
			n_free++;
		}
		if (hitch.reads[row])
			with_reads++;
	}
	median = sorted[n / 2];
	printf("hitch: frames=%d from=%d mean_ms=%.2f median_ms=%.2f p95_ms=%.1f p99_ms=%.1f max_ms=%.1f; with a write %d "
		"(%.1f ms of writes a frame), write-free mean_ms=%.2f; with a read %d (%.2f ms of reads a frame)\n", n, HITCH_FROM,
		sum / 1000.0 / n, median / 1000.0, sorted[n * 95 / 100] / 1000.0, sorted[n * 99 / 100] / 1000.0,
		sorted[n - 1] / 1000.0, with_writes, write_all / 1000.0 / n, n_free ? sum_free / 1000.0 / n_free : 0.0, with_reads,
		read_all / 1000.0 / n);
	gaps[0] = 0;
	for (row = 0; row < n; row++)
	{
		if (hitch.frame_us[row] <= median * 1.6)
			continue;
		slow++;
		if (hitch.frame_us[row] > median * 2.0)
			slow2++;
		if (hitch.writes[row])
			slow_writes++;
		if (slow <= 60)
			hitch_print_row("hitchf", row);
		if (last >= 0 && length < (int)sizeof(gaps) - 8)
			length += snprintf(gaps + length, sizeof(gaps) - length, " %d", hitch.frame_no[row] - hitch.frame_no[last]);
		last = row;
	}
	printf("hitch: over 1.6x the median %d (over 2x %d), %d of them with a write; gaps (frames):%s\n", slow, slow2,
		slow_writes, gaps);
	/* the worst frames with no write at all */
	memset(used, 0, sizeof(used));
	for (k = 0; k < 12; k++)
	{
		int best = -1;

		for (row = 0; row < n; row++)
			if (!used[row] && !hitch.writes[row] && (best < 0 || hitch.frame_us[row] > hitch.frame_us[best]))
				best = row;
		if (best < 0)
			break;
		used[best] = 1;
		hitch_print_row("hitchw", best);
	}
#ifdef HALO_DC_PROBE_N150
	n150_report();
#endif
}
#endif

#ifdef HALO_DC_PROBE_N132
#include "dc_pvr.h" /* (DC_PVR_KIND_COUNT) */
/* PROBE (phase N132, --probe-define HALO_DC_PROBE_N132; never in a shipping build): every frame's lines from
N132_LINES_FROM kept (as WH's hitch: its lines, ticks and dcload writes), told once at the bench's end (frame N132_END or
dcload's done) with dc_pvr.c's events and scenes, in pieces of N132_PIECE bytes, each one dcload write, so the probe adds
no write to the frames it measures. dreamcast/tools/n132_census.py reads the lines.
an internal note */
#define N132_LINES_FROM 200
#ifdef HALO_DC_PROBE_N132_SHORT
#define N132_END 700 /* (a Flycast check of the probe itself) */
#else
#define N132_END 1490
#endif
#define N132_FRAMES 1400
#define N132_PIECE 560 /* (dcload's writes seen whole up to 704 bytes: the bench line) */
extern volatile unsigned long halo_dc_probe_dcload_writes; /* (dc_stub.c) */
struct n132_event_copy
{
	uint32_t us;
	uint16_t type, arg;
};
extern struct n132_event_copy *halo_dc_n132_events; /* (dc_pvr.c: the same layout) */
extern volatile unsigned long halo_dc_n132_count;
extern uint16_t (*halo_dc_n132_scene_bytes)[DC_PVR_KIND_COUNT + 3];
extern unsigned long halo_dc_n132_scenes, halo_dc_n132_scenes_kept;
void halo_dc_n132_frame_event(unsigned long frame);
void halo_dc_dcload_write(const char *text, int length) __attribute__((weak)); /* (dc_stub.c, a dcload build) */
static struct
{
	unsigned long long prev[DC_BENCH_LINE_COUNT], prev_audio;
	unsigned long prev_ticks, prev_writes;
	unsigned short (*line_8us)[DC_BENCH_LINE_COUNT];
	unsigned short *frame_no;
	unsigned char *ticks, *writes;
#ifdef HALO_DC_PROBE_N133
	uint16_t (*n133)[9]; /* (dc_n133_probe.c's sums of the frame, us and counts) */
#endif
	int count, told, tried;
	char piece[N132_PIECE + 256];
	int length;
} n132;

static void n132_frame(unsigned long long now, unsigned long long frame_us)
{
	unsigned long writes = halo_dc_probe_dcload_writes;
	int line, row = n132.count, keep;

	(void)frame_us;
	if (!n132.tried)
	{
		n132.tried = 1;
		n132.line_8us = malloc(N132_FRAMES * sizeof(*n132.line_8us));
		n132.frame_no = malloc(N132_FRAMES * sizeof(*n132.frame_no));
		n132.ticks = malloc(N132_FRAMES);
		n132.writes = malloc(N132_FRAMES);
#ifdef HALO_DC_PROBE_N133
		n132.n133 = malloc(N132_FRAMES * sizeof(*n132.n133));
		if (!n132.n133)
			n132.line_8us = NULL;
#endif
		if (!n132.line_8us || !n132.frame_no || !n132.ticks || !n132.writes)
		{
			printf("halo: n132: NO MEMORY for the frames' lines\n");
			n132.line_8us = NULL;
		}
	}
	line_charge(now);
	keep = n132.line_8us && bench.frame > N132_LINES_FROM && row < N132_FRAMES;
	if (keep)
	{
		halo_dc_n132_frame_event(bench.frame);
		n132.writes[row] = (unsigned char)(writes - n132.prev_writes > 255 ? 255 : writes - n132.prev_writes);
		n132.ticks[row] = (unsigned char)(bench.ticks - n132.prev_ticks);
		n132.frame_no[row] = (unsigned short)bench.frame;
	}
#ifdef HALO_DC_PROBE_N133
	{
		void halo_dc_n133_frame(unsigned long frame_number, uint16_t *out); /* dc_n133_probe.c */

		halo_dc_n133_frame(bench.frame, keep ? n132.n133[row] : NULL);
	}
#endif
	for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
	{
		unsigned long long us = bench.lines[line] - n132.prev[line];

		if (line == DC_BENCH_LINE_SOUND)
			us += bench.totals[DC_BENCH_AUDIO] - n132.prev_audio;
		if (keep)
			n132.line_8us[row][line] = (unsigned short)(us / 8 > 65535 ? 65535 : us / 8);
		n132.prev[line] = bench.lines[line];
	}
	n132.prev_audio = bench.totals[DC_BENCH_AUDIO];
	n132.prev_ticks = bench.ticks;
	n132.prev_writes = writes;
	if (keep)
		n132.count++;
}

static void n132_reset(void)
{
	memset(n132.prev, 0, sizeof(n132.prev));
	n132.prev_audio = 0;
	n132.prev_ticks = 0;
}

static void n132_flush(void)
{
	if (!n132.length)
		return;
	if (halo_dc_dcload_write)
		halo_dc_dcload_write(n132.piece, n132.length);
	else
	{
		n132.piece[n132.length] = 0;
		fputs(n132.piece, stdout);
	}
	n132.length = 0;
	halo_dc_frames_presented++; /* (the guard's hang watch: the report is a long frame, not a hang) */
}

static void n132_put(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void n132_put(const char *format, ...)
{
	va_list arguments;
	int length;

	va_start(arguments, format);
	length = vsnprintf(n132.piece + n132.length, sizeof(n132.piece) - (unsigned long)n132.length, format, arguments);
	va_end(arguments);
	if (length > 0)
		n132.length += length < (int)sizeof(n132.piece) - n132.length ? length : (int)sizeof(n132.piece) - n132.length - 1;
}

/* the report: a line a kind of record, each record's fields by commas, the records by spaces; a line ends at a piece's
end, so the reader joins the lines of a kind in order */
static void n132_report(void)
{
	unsigned long index, events = halo_dc_n132_count, previous = 0;
	int row, line;

	if (n132.told)
		return;
	n132.told = 1;
	printf("n132: frames=%d events=%lu scenes=%lu scenes_kept=%lu lines_from=%d\n", n132.count, events,
		halo_dc_n132_scenes, halo_dc_n132_scenes_kept, N132_LINES_FROM);
	/* (each frame: its number, ticks, dcload writes, then the lines in 8 us) */
	for (row = 0; row < n132.count; row++)
	{
		if (!n132.length)
			n132_put("n132l:");
		n132_put(" %u,%u,%u", n132.frame_no[row], n132.ticks[row], n132.writes[row]);
		for (line = 0; line < DC_BENCH_LINE_COUNT; line++)
			n132_put(",%u", n132.line_8us[row][line]);
		if (n132.length > N132_PIECE)
		{
			n132_put("\n");
			n132_flush();
		}
	}
	if (n132.length)
		n132_put("\n");
	n132_flush();
#ifdef HALO_DC_PROBE_N133
	/* (each frame's dc_n133_probe.c sums, the rows' order: irq us, irq count, the game's blocked us, its blocks, other
	threads' us with the game ready, with it blocked, preemptions, the sound thread's us with the game ready, KOS's
	poll callbacks' us) */
	for (row = 0; row < n132.count; row++)
	{
		if (!n132.length)
			n132_put("n133f:");
		n132_put(" %u,%u,%u,%u,%u,%u,%u,%u,%u", n132.n133[row][0], n132.n133[row][1], n132.n133[row][2],
			n132.n133[row][3], n132.n133[row][4], n132.n133[row][5], n132.n133[row][6], n132.n133[row][7],
			n132.n133[row][8]);
		if (n132.length > N132_PIECE)
		{
			n132_put("\n");
			n132_flush();
		}
	}
	if (n132.length)
		n132_put("\n");
	n132_flush();
#endif
	/* (each event: its type, its argument and the microseconds since the last, the first's since start-up) */
	for (index = 0; halo_dc_n132_events && index < events; index++)
	{
		const struct n132_event_copy *event = &halo_dc_n132_events[index];

		if (!n132.length)
			n132_put("n132e:");
		n132_put(" %u,%x,%lx", event->type, event->arg, (unsigned long)(event->us - previous));
		previous = event->us;
		if (n132.length > N132_PIECE)
		{
			n132_put("\n");
			n132_flush();
		}
	}
	if (n132.length)
		n132_put("\n");
	n132_flush();
	/* (each scene kept: its bytes in 64s by kind, then the three lists) */
	for (index = 0; halo_dc_n132_scene_bytes && index < halo_dc_n132_scenes_kept && index < 1700; index++)
	{
		if (!n132.length)
			n132_put("n132s:");
		n132_put(" ");
		for (line = 0; line < DC_PVR_KIND_COUNT + 3; line++)
			n132_put(line ? ",%x" : "%x", halo_dc_n132_scene_bytes[index][line]);
		if (n132.length > N132_PIECE)
		{
			n132_put("\n");
			n132_flush();
		}
	}
	if (n132.length)
		n132_put("\n");
	n132_flush();
#ifdef HALO_DC_PROBE_N136
	{
		/* (PROBE N136: dc_pvr.c's owners, then each shown scene's row of the owners it drew; n136_owners.py reads them) */
		struct n136_owner_copy
		{
			const void *owner, *caller;
			uint8_t kind, line;
			uint16_t flags;
			uint32_t passes, vertices, bytes, scenes, last_row;
		};
		struct n136_row_copy
		{
			uint16_t serial;
			uint8_t flags, pad;
			uint8_t bits[384 / 8];
		};
		extern struct n136_owner_copy *halo_dc_n136_owners;
		extern struct n136_row_copy *halo_dc_n136_rows;
		extern unsigned long halo_dc_n136_owner_count, halo_dc_n136_row_count, halo_dc_n136_overflow;
		extern char const *halo_dc_tag_name_at(void const *address); /* cache_files.c */
		extern char const *halo_dc_tag_name_containing(void const *address);
		extern float halo_dc_n136_pixels[], halo_dc_n136_tiles[], halo_dc_n136_big[];
		extern unsigned long halo_dc_n136_crossings[];
		unsigned long count = halo_dc_n136_owner_count, bytes = (count + 7) / 8, k;

		extern unsigned long halo_dc_n136_run_triangles, halo_dc_n136_runs_near;

		extern float halo_dc_n136_base_by_source[4];

		printf("n136: owners=%lu rows=%lu overflow=%lu run_triangles=%lu runs_near=%lu base_px_runs=%lu "
			"base_px_cross=%lu base_px_tris=%lu base_px_strips=%lu\n", count,
			halo_dc_n136_row_count, halo_dc_n136_overflow, halo_dc_n136_run_triangles, halo_dc_n136_runs_near,
			(unsigned long)halo_dc_n136_base_by_source[0], (unsigned long)halo_dc_n136_base_by_source[1],
			(unsigned long)halo_dc_n136_base_by_source[2], (unsigned long)halo_dc_n136_base_by_source[3]);
		for (index = 0; halo_dc_n136_owners && index < count; index++)
		{
			const struct n136_owner_copy *o = &halo_dc_n136_owners[index];
			const char *name = o->owner ? halo_dc_tag_name_at(o->owner) : NULL;
			int inside = 0;

			if (o->owner && !name)
			{
				name = halo_dc_tag_name_containing(o->owner); /* (a particle's or contrail's own shader: in its tag) */
				inside = name != NULL;
			}

			n132_put("n136o: %lu,%lx,%lx,%u,%u,%x,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%s%s\n", index,
				(unsigned long)(uintptr_t)o->owner, (unsigned long)(uintptr_t)o->caller, o->kind, o->line, o->flags,
				(unsigned long)o->passes, (unsigned long)o->vertices, (unsigned long)o->bytes, (unsigned long)o->scenes,
				(unsigned long)halo_dc_n136_pixels[index], (unsigned long)halo_dc_n136_tiles[index],
				(unsigned long)halo_dc_n136_big[index], halo_dc_n136_crossings[index], inside ? "in:" : "",
				name ? name : "-");
			n132_flush();
		}
		for (index = 0; halo_dc_n136_rows && index < halo_dc_n136_row_count; index++)
		{
			const struct n136_row_copy *r = &halo_dc_n136_rows[index];

			if (!n132.length)
				n132_put("n136r:");
			n132_put(" %x,%x,", r->serial, r->flags);
			for (k = 0; k < bytes; k++)
				n132_put("%02x", r->bits[k]);
			if (n132.length > N132_PIECE)
			{
				n132_put("\n");
				n132_flush();
			}
		}
		if (n132.length)
			n132_put("\n");
		n132_flush();
	}
#endif
	printf("n132: told\n");
#ifdef HALO_DC_PROBE_N133
	{
		void halo_dc_n133_report(void); /* dc_n133_probe.c */

		halo_dc_n133_report();
	}
#endif
}
#endif

void dc_bench_frame(void)
{
	halo_dc_frames_presented++;
#ifdef HALO_DC_PROBE_N132
	if (bench.frame >= N132_END)
		n132_report();
#endif
#ifdef HALO_DC_PROBE_HITCH
	if (bench.frame >= HITCH_END)
		hitch_report();
#endif
#ifdef HALO_DC_PROBE_SR
	{
		void halo_dc_sr_report(void); /* xbox_sound_cache.c */

		/* (frame 800: inside Flycast's bench run, 840 frames, and the console's) */
		if (bench.frame >= 800)
			halo_dc_sr_report();
	}
#endif
#ifdef HALO_DC_DCLOAD_CONSOLE
	{
		extern volatile int halo_dc_dcload_done_request; /* dc_dcload_guard.c: --dcload-frames' end */

		if (halo_dc_dcload_done_request)
		{
#ifdef HALO_DC_PROBE_SR
			{
				void halo_dc_sr_report(void); /* xbox_sound_cache.c */

				halo_dc_sr_report();
			}
#endif
#ifdef HALO_DC_PROBE_HITCH
			hitch_report();
#endif
#ifdef HALO_DC_PROBE_N132
			n132_report();
#endif
			halo_dc_dcload_finish();
		}
	}
#endif
#ifdef HALO_DC_DCLOAD_HANG_TEST
	{
		void halo_dc_dcload_hang_test(unsigned long frame); /* dc_dcload_guard.c */

		halo_dc_dcload_hang_test(halo_dc_frames_presented);
	}
#endif
	{
		/* dc_microbench.c (--microbench): the console's costs at frame 60 */
		void halo_dc_microbench_frame(unsigned long frame) __attribute__((weak));

		if (halo_dc_microbench_frame)
			halo_dc_microbench_frame(halo_dc_frames_presented);
	}
	{
		/* dc_vertex_floor.c (--vertex-floor): the vertex loops' costs, once
		the map is in */
		void halo_dc_vertex_floor_frame(unsigned long frame) __attribute__((weak));

		if (halo_dc_vertex_floor_frame)
			halo_dc_vertex_floor_frame(halo_dc_frames_presented);
	}
	{
		/* dc_sample_profile.c: the profile is on the screen; the game stops
		so the stall screen shows it */
		extern volatile int halo_dc_freeze_requested __attribute__((weak));

		/* (or its pages are on the screen: --perf-overlay) */
		int halo_dc_sample_profile_frame(void) __attribute__((weak));

		if ((&halo_dc_freeze_requested && halo_dc_freeze_requested) ||
			(halo_dc_sample_profile_frame && halo_dc_sample_profile_frame()))
		{
			void halo_dc_screen_log_hold(void); /* dc_screen_log.c */

			printf("halo: frozen for the profile's photo\n");
			halo_dc_screen_log_hold();
			for (;;)
				thd_sleep(1000);
		}
	}
	unsigned long long now = timer_us_gettime64(), now_after, frame_us;
	char line[896]; /* (D242's trim_ fields past 768) */
	int length, index;
	double frames, frame_ms, ms[DC_BENCH_LINE_COUNT], tick_ms, ticks, sound_ms, timers_ms, worst_ms;
	struct mallinfo heap;
	unsigned long heap_free;

	bench.frame++;
	frame_us = bench.last_frame ? now - bench.last_frame : 0;
	if (frame_us > bench.worst_us)
		bench.worst_us = frame_us;
#ifdef HALO_DC_SLOW_FRAMES
	/* DIAGNOSTIC (build.py --slow-frames MS, phase N38): a frame over MS said by its number */
	if (frame_us > HALO_DC_SLOW_FRAMES * 1000ULL)
		printf("halo: slow frame %lu: %.1f ms\n", bench.frame, (double)frame_us / 1000.0);
#endif
	bench.last_frame = now;
#ifdef HALO_DC_VMU_PROFILER
	/* port: the dev profiler's frame (build.py --vmu-profiler, dc_vmu_profiler.c: a store to its ring) */
	if (frame_us)
	{
		void halo_dc_vmu_profiler_frame(unsigned long frame_us);

		halo_dc_vmu_profiler_frame((unsigned long)frame_us);
	}
#endif
#ifdef HALO_DC_BUG_REPORT
	/* port: the bug report's frames and hang watch (phase BR1, dc_bug_report.c: a store to its ring) */
	if (frame_us)
	{
		void halo_dc_bug_report_frame(unsigned long frame_us);

		halo_dc_bug_report_frame((unsigned long)frame_us);
	}
#endif
#ifdef HALO_DC_BENCH_LINE_OUT
	/* port (phase OP3, build.py --release-cut without --keep-bench-line): a release build keeps the frame time (the VMU's
	frame rate reads it, above) and none of the interval's lines, counters and prints, which nothing reads (the profiler's
	own page is --vmu-fps-only's frame rate alone): about 4-5 KB of image, a byte of it a byte of heap */
	return;
#endif
	if (!bench.interval_started)
	{
#if defined(HALO_DC_DCLOAD_CONSOLE) && defined(HALO_DC_PERF_HEADLESS)
		halo_dc_print_hold_start();
#endif
		clock_calibrate();
		now = timer_us_gettime64();
		bench.interval_started = now;
		bench.line_since = now;
		bench.last_frame = now;
		bench.sound_seen = sound_thread_us;
		memset(bench.totals, 0, sizeof(bench.totals));
		memset(bench.counts, 0, sizeof(bench.counts));
		memset(bench.lines, 0, sizeof(bench.lines));
#ifdef HALO_DC_PROBE_KINDS
		dc_kinds_report(0);
#endif
		bench.ticks = 0;
		bench.clock_reads = 0;
		return;
	}
	bench.frames++;
#ifndef HALO_DC_RELEASE_CUT
	if (route.active)
		route_frame(now, frame_us);
#endif
#ifdef HALO_DC_TEST_TOUR
	tour_frame(now, frame_us);
#endif
#ifdef HALO_DC_AB_INTERLEAVE
	ab_slice(now, frame_us);
#endif
#ifdef HALO_DC_PERF_OVERLAY
	report_deferred();
#endif
#ifdef HALO_DC_PROBE_WORST_LINES
	worst5_frame(now, frame_us);
#endif
#ifdef HALO_DC_PROBE_HITCH
	hitch_frame(now, frame_us);
#endif
#ifdef HALO_DC_PROBE_N132
	n132_frame(now, frame_us);
#endif
	if (bench.frame % DC_BENCH_INTERVAL)
		return;
#if defined(HALO_DC_DCLOAD_CONSOLE) && defined(HALO_DC_PERF_HEADLESS)
	/* (phase BM's DPQ2: the report's window, left out of the frame below: what the last interval printed is sent, and the
	guard's leave look made; the report's own lines go at once) */
	halo_dc_print_hold_release();
	halo_dc_dcload_guard_report();
#endif
	/* (the lines charged up to now: they cover the interval) */
	line_charge(now);
	frames = (double)bench.frames;
	frame_ms = (double)(now - bench.interval_started) / 1000.0 / frames;
	worst_ms = (double)bench.worst_us / 1000.0;
	for (index = 0; index < DC_BENCH_LINE_COUNT; index++)
		ms[index] = (double)bench.lines[index] / 1000.0 / frames;
	ticks = (double)bench.ticks / frames;
	tick_ms = bench.ticks ? (double)bench.lines[DC_BENCH_LINE_TICK] / 1000.0 / (double)bench.ticks : 0.0;
	sound_ms = ms[DC_BENCH_LINE_SOUND] + (double)bench.totals[DC_BENCH_AUDIO] / 1000.0 / frames;
	timers_ms = (double)bench.clock_reads * (double)bench.clock_ns / 1.0e6 / frames;
	/* free in the allocator's arena, and the room above the break it hasn't taken yet */
	heap = mallinfo();
	heap_free = heap.fordblks + (HALO_DC_HEAP_LIMIT - (uintptr_t)mm_sbrk(0));
#ifndef HALO_DC_RELEASE_CUT
	if (route.active && heap_free / 1024 < route.heap_minimum_kb)
		route.heap_minimum_kb = heap_free / 1024;
#endif
#ifdef HALO_DC_VMU_PROFILER
	{
		/* port: the dev profiler's pages, from this line's figures (dc_vmu_profiler.c's V_* order) */
		void halo_dc_vmu_profiler_interval(const float *values, int count);
		float values[15];

		values[0] = (float)frame_ms;
		values[1] = (float)worst_ms;
		values[2] = (float)tick_ms;
		values[3] = (float)ticks;
		values[4] = (float)ms[DC_BENCH_LINE_PREP];
		values[5] = (float)ms[DC_BENCH_LINE_STRUCTURE];
		values[6] = (float)ms[DC_BENCH_LINE_OBJECTS];
		values[7] = (float)ms[DC_BENCH_LINE_EFFECTS];
		values[8] = (float)ms[DC_BENCH_LINE_HUD];
		values[9] = (float)sound_ms;
		values[10] = (float)ms[DC_BENCH_LINE_PRESENT];
		values[11] = (float)ms[DC_BENCH_LINE_OTHER];
		values[12] = (float)(heap_free / 1024);
		values[13] = (float)((double)bench.counts[DC_BENCH_TA_KB] / frames);
		values[14] = (float)((double)bench.counts[DC_BENCH_DRAW_CALLS] / frames);
		halo_dc_vmu_profiler_interval(values, 15);
		/* (the sound thread's longest gap between updates in this interval, and its counts since boot: the VMU work
		must not starve the rings, 2026-11-12 pops. dc_aica_gap_most_us is cleared with the overlay's text below) */
		{
			/* (one line in five intervals, 10 s: over dcload-ip every printf is a round trip of about 40 ms, a frame
			late; the maxima are kept between the lines) */
			void halo_dc_vmu_profiler_cost(unsigned long *, unsigned long *, unsigned long *, unsigned long *);
			static unsigned long gap_most, intervals;
			unsigned long changed, change_worst10, compose_us, present_us;

			if (dc_aica_gap_most_us > gap_most)
				gap_most = dc_aica_gap_most_us;
			if (++intervals % 5 == 0)
			{
				halo_dc_vmu_profiler_cost(&changed, &change_worst10, &compose_us, &present_us);
				printf("vmu-sound: frame=%lu gap_ms=%lu underruns=%lu restarts=%lu page_changes=%lu "
					"change_worst_ms=%lu.%lu compose_us=%lu present_us=%lu\n", bench.frame, gap_most / 1000,
					dc_aica_underruns, dc_aica_restarts, changed, change_worst10 / 10, change_worst10 % 10, compose_us,
					present_us);
				gap_most = 0;
			}
		}
	}
#endif
	length = snprintf(line, sizeof(line), "bench: frame=%lu frame_ms=%.1f worst_ms=%.1f tick_ms=%.2f ticks=%.2f "
		"prep_ms=%.2f structure_ms=%.2f objects_ms=%.2f effects_ms=%.2f hud_ms=%.2f sound_ms=%.2f present_ms=%.2f "
		"idle_ms=%.2f other_ms=%.2f timers_ms=%.3f clocks=%.0f report_ms=%.2f", bench.frame, frame_ms, worst_ms, tick_ms,
		ticks, ms[DC_BENCH_LINE_PREP], ms[DC_BENCH_LINE_STRUCTURE], ms[DC_BENCH_LINE_OBJECTS], ms[DC_BENCH_LINE_EFFECTS],
		ms[DC_BENCH_LINE_HUD], sound_ms, ms[DC_BENCH_LINE_PRESENT], ms[DC_BENCH_LINE_IDLE], ms[DC_BENCH_LINE_OTHER],
		timers_ms,
		(double)bench.clock_reads / frames, (double)bench.report_us / 1000.0 / frames);
	for (index = 0; index < (int)(sizeof(reported_timers) / sizeof(reported_timers[0])); index++)
		length += snprintf(line + length, sizeof(line) - length, " %s_ms=%.2f", timer_names[reported_timers[index]],
			(double)bench.totals[reported_timers[index]] / 1000.0 / frames);
	for (index = 0; index < DC_BENCH_COUNT_COUNT; index++)
		length += snprintf(line + length, sizeof(line) - length, " %s=%.0f", count_names[index],
			(double)bench.counts[index] /
			(index == DC_BENCH_TEXTURES_REFUSED || index == DC_BENCH_PASSES_REFUSED ? 1 : frames));
	/* (heap_used_kb: what malloc holds, the same on a 16 or a 32 MB console; underruns, restarts, late: the sound's
	rings run dry, voices keyed on again, and sounds joined too late to bridge, since boot: the overlay's u and r, for
	headless runs, whose log is the reading) */
	length += snprintf(line + length, sizeof(line) - length, " heap_free_kb=%lu heap_used_kb=%lu vram_free_kb=%lu "
		"underruns=%lu restarts=%lu late=%lu positions_refused=%lu sound_edges=%lu sound_loads_failed=%lu sound_drift=%d sound_drift_peak=%d", heap_free / 1024, (unsigned long)heap.uordblks / 1024,
		(dc_pvr_texture_memory_available() / 1024), dc_aica_underruns, dc_aica_restarts, dc_aica_late,
		dc_aica_positions_refused, dc_aica_edges, halo_dc_sound_loads_failed, dc_aica_drift_now, dc_aica_drift_peak);
#ifdef HALO_DC_TOUCH_MARKS
	/* port: phase RU, the resting census: the skips the touch marks proved and the digests made, over the interval */
	{
		unsigned long rest_skips, rest_digests;

		halo_dc_resting_census(&rest_skips, &rest_digests);
		if (length < (int)sizeof(line))
			length += snprintf(line + length, sizeof(line) - length, " rest_skips=%lu rest_digests=%lu", rest_skips,
				rest_digests);
	}
#endif
#ifdef DC_DEAD_VIEW_BUILT
	/* port: phase DV, DV-B on by default: the dead views drawn as their HUD band only (frozen and black view-frames, cumulative):
	   a quadrant left as it was on purpose, which bench.py's strict check excuses a part-drawn frame for */
	if (length < (int)sizeof(line))
		length += snprintf(line + length, sizeof(line) - length, " dv_hud_only=%lu", dc_dead_view_counts[2] + dc_dead_view_counts[5]);
#endif
#ifdef HALO_DC_TAG_TAIL_ARENA
	/* (phase TB: the map's blocks held in the tag cache's room, and those that fell back to the heap) */
	{
		unsigned long tail_bytes, tail_heap_bytes;

		dc_tag_tail_counts(&tail_bytes, &tail_heap_bytes);
		if (length < (int)sizeof(line))
			snprintf(line + length, sizeof(line) - length, " tail_kb=%lu tail_heap_kb=%lu", tail_bytes / 1024,
			tail_heap_bytes / 1024);
	}
#endif
#if defined(HALO_DC_EFFECT_TRIM) || defined(HALO_DC_PROBE_N153)
	/* (phase N153's HT-L, the project plan D242: the masks' heap now and at most, the textures refused one at the cap) */
	{
		extern unsigned long halo_dc_n153_mask_count, halo_dc_n153_mask_bytes, halo_dc_n153_mask_bytes_most,
			halo_dc_n153_mask_capped;

		if (length < (int)sizeof(line))
			length += snprintf(line + length, sizeof(line) - length, " trim_masks=%lu trim_bytes=%lu trim_bytes_most=%lu "
				"trim_capped=%lu", halo_dc_n153_mask_count, halo_dc_n153_mask_bytes, halo_dc_n153_mask_bytes_most,
				halo_dc_n153_mask_capped);
	}
#endif
#ifdef HALO_DC_PROBE_NH
	/* (PROBE, phase NH: the views' panels captured, sent in the game's place, and run by the game for want of a capture,
	over the interval; then cleared) */
	{
		extern unsigned long halo_dc_nh_captures, halo_dc_nh_replays, halo_dc_nh_misses;

		if (length < (int)sizeof(line))
			length += snprintf(line + length, sizeof(line) - length, " nh_captures=%lu nh_replays=%lu nh_misses=%lu nh=%u",
				halo_dc_nh_captures, halo_dc_nh_replays, halo_dc_nh_misses, dc_nh_flags);
		halo_dc_nh_captures = halo_dc_nh_replays = halo_dc_nh_misses = 0;
	}
#endif
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
	/* (phase NH-W: the regions kept whole, over the interval, short for the line's room: hudw= hits/misses/kept/not kept
	for a read of the game's time/not kept for a state left changed/room refused/draw of its own; hudwr= the weapon
	interface's and the unit panel's hits, then their time reads and changed states; hudwc= checked/different) */
	{
		extern unsigned long halo_dc_hudw_hits_by[2], halo_dc_hudw_time_by[2], halo_dc_hudw_state_by[2];
		extern unsigned long halo_dc_hudw_hits, halo_dc_hudw_misses, halo_dc_hudw_kept, halo_dc_hudw_time,
			halo_dc_hudw_state, halo_dc_hudw_broken, halo_dc_hudw_room, halo_dc_hudw_checked, halo_dc_hudw_different,
			halo_dc_hudw_bypass, halo_dc_hudw_rested;

		if (length < (int)sizeof(line))
			length += snprintf(line + length, sizeof(line) - length,
				" hudw=%lu/%lu/%lu/%lu/%lu/%lu/%lu hudwr=%lu/%lu/%lu/%lu/%lu/%lu hudwc=%lu/%lu hudwk=%lu", halo_dc_hudw_hits,
				halo_dc_hudw_misses, halo_dc_hudw_kept, halo_dc_hudw_time, halo_dc_hudw_state, halo_dc_hudw_room,
				halo_dc_hudw_broken, halo_dc_hudw_hits_by[0], halo_dc_hudw_hits_by[1], halo_dc_hudw_time_by[0],
				halo_dc_hudw_time_by[1], halo_dc_hudw_state_by[0], halo_dc_hudw_state_by[1], halo_dc_hudw_checked,
				halo_dc_hudw_different, halo_dc_hudw_rested);
		halo_dc_hudw_rested = 0;
		halo_dc_hudw_hits_by[0] = halo_dc_hudw_hits_by[1] = halo_dc_hudw_time_by[0] = halo_dc_hudw_time_by[1] =
			halo_dc_hudw_state_by[0] = halo_dc_hudw_state_by[1] = 0;
		halo_dc_hudw_hits = halo_dc_hudw_misses = halo_dc_hudw_kept = halo_dc_hudw_time = halo_dc_hudw_state =
			halo_dc_hudw_broken = halo_dc_hudw_room = halo_dc_hudw_bypass = 0;
	}
#endif
#ifdef HALO_DC_AB
	/* (a quiet window: the bench's reporting off, its sums kept) */
	if (!DC_AB(DC_AB_QUIET))
#endif
	{
#ifdef HALO_DC_PERF_OVERLAY
		/* (on the console every WINDOW intervals, the frame after: report_deferred) */
		if (deferred.intervals++ % WINDOW == 0)
		{
			memcpy(deferred.line, line, sizeof(deferred.line));
			deferred.line_due = bench.frame + 1;
		}
#elif defined(HALO_DC_VMU_PROFILER) && defined(HALO_DC_DCLOAD_CONSOLE)
		/* (the VMU playtest program over dcload-ip: the line one interval in five, so its round trips do not hitch the
		game every 2 s; 2026-11-12) */
		if ((bench.frame / DC_BENCH_INTERVAL) % 5 == 0)
			printf("%s\n", line);
#else
		printf("%s\n", line);
#endif
	}
#ifdef HALO_DC_PROBE_WORST_LINES
	worst5_report();
#endif
#if defined(HALO_DC_NETWORK_MP)
	/* (the network disc's net line, dc_kos_net.c: logged in Flycast; the
	console's is the perf overlay's) */
	{
		char net[512]; /* (LAN M3: the W5500 A/B's fields lengthen the line) */

		dc_kos_net_line(net, sizeof(net), net_overlay, sizeof(net_overlay), bench.frames,
			frame_ms * bench.frames / 1000.0);
#ifndef HALO_DC_PERF_OVERLAY
		printf("%s\n", net);
#endif
	}
#endif
#ifdef HALO_DC_AB
	ab_interval(bench.frames, frame_ms, worst_ms, ms, sound_ms, tick_ms, ticks, bench.counts[DC_BENCH_PASSES_REFUSED],
		(double)bench.counts[DC_BENCH_RENDER_US] / 1000.0 / (double)bench.frames);
#endif
#ifdef HALO_DC_VERTEX_AUDIT
	audit_interval();
#endif
	halo_dc_print_queue_flush(); /* (phase DH's DPQ: the lines held since the last report, in its time) */
	halo_dc_phase_report(bench.frames, bench.frame);
#ifdef HALO_DC_TICK_KERNELS_CHECK
	halo_dc_tick_kernels_report(bench.frames);
#endif
#ifdef HALO_DC_MODEL_REJECT_COUNTS
	halo_dc_model_reject_report(bench.frames, bench.frame);
#endif

	halo_dc_hud_census_report();
	halo_dc_item_census_report();
	halo_dc_tick_census_report();
#ifdef HALO_DC_CAMPAIGN_CENSUS
	halo_dc_campaign_census_report(bench.frames);
#endif
#ifndef HALO_DC_PERF_HEADLESS /* (a --perf-headless build prints no periodic report while it measures: over dcload-ip a printf holds its frame; 2026-11-09) */
	halo_dc_resting_report();
#ifdef HALO_DC_STRUCTURE_LIST
	halo_dc_structure_list_report(bench.frames);
#endif
#ifdef HALO_DC_FAR_PASS
	halo_dc_far_pass_report(bench.frames);
#endif
#endif
#ifdef HALO_DC_AB
	if (!DC_AB(DC_AB_QUIET))
#endif
	{
		/* the same lines on the screen (--perf-overlay), 42 characters each */
#if defined(HALO_DC_NETWORK_MP)
		/* (the network disc's sixth: its net line, dc_kos_net.c) */
		char overlay[5][64];
		const char *lines[6] = { overlay[0], overlay[1], overlay[2], overlay[3], overlay[4], net_overlay };
#else
		char overlay[5][64];
		const char *lines[5] = { overlay[0], overlay[1], overlay[2], overlay[3], overlay[4] };
#endif

		/* (rnd: the PVR's render, on average and the longest yet, ms) */
		snprintf(overlay[0], sizeof(overlay[0]), "%.1fms worst %.1f tick %.1fx%.1f rnd %.0f/%lu", frame_ms, worst_ms,
			tick_ms, ticks, (double)bench.counts[DC_BENCH_RENDER_US] / 1000.0 / frames, dc_pvr_render_worst_us() / 1000);
		snprintf(overlay[1], sizeof(overlay[1]), "prep %.1f str %.1f obj %.1f fx %.1f", ms[DC_BENCH_LINE_PREP],
			ms[DC_BENCH_LINE_STRUCTURE], ms[DC_BENCH_LINE_OBJECTS], ms[DC_BENCH_LINE_EFFECTS]);
		/* (u, r: the sound's rings run dry and voices keyed on again since
		boot; g: the longest gap between sound updates in the interval, ms) */
		snprintf(overlay[2], sizeof(overlay[2]), "hud %.1f snd %.1f pres %.1f idle %.1f oth %.1f u%lu r%lu g%lu%s",
			ms[DC_BENCH_LINE_HUD], sound_ms, ms[DC_BENCH_LINE_PRESENT], ms[DC_BENCH_LINE_IDLE], ms[DC_BENCH_LINE_OTHER],
			dc_aica_underruns,
			dc_aica_restarts, dc_aica_gap_most_us / 1000,
#ifdef HALO_DC_SOUND_AB
			/* (--sound-ab: b, the sound as before phase 4; a, as now) */
			dc_aica_legacy ? "b" : "a"
#else
			""
#endif
			);
		dc_aica_gap_most_us = 0;
		/* (ta: the bytes sent, the TA's parameters as the console counts them,
		and by estimate; d: the frames not rendered for its parameters'
		overflow; e: its other error events (object pointers, input, FIFO),
		counted; s: the budget's scale of the estimate, percent;
		ow: its worst object pointer overflow, KB; tw: its worst
		frame's parameters, and the estimate's of it. Text only: the QR code
		holds no more, dc_qr.c's version 10) */
		unsigned long ta_worst, estimate_worst, pointers_worst, dropped, events[3], scale;

		dc_pvr_ta_worst(&ta_worst, &estimate_worst, &pointers_worst, &dropped, events, &scale);
		/* (the TA's other error events apart: o the object pointer buffer out
		of memory, i an input error, f its input FIFO overflowed) */
		snprintf(overlay[3], sizeof(overlay[3]), "pvr%.1f ta%.0f/%.0f/%.0fK L%d d%lu s%lu o%lu i%lu f%lu",
			(double)bench.totals[DC_BENCH_PVR_WAIT] / 1000.0 / frames, (double)bench.counts[DC_BENCH_LIST_KB] / frames,
			(double)bench.counts[DC_BENCH_TA_KB] / frames, (double)bench.counts[DC_BENCH_TA_ESTIMATE_KB] / frames,
			dc_pvr_budget_level(), dropped, scale, events[0], events[1], events[2]);
#ifdef HALO_DC_SOUND_LOG
		/* (--sound-log: the last underrun in place of the PVR's line. U: the
		sound that came late, tag index/permutation; g: the silence it left;
		c: how far ahead the frames were when it came, unbridged (-1: played
		out); q, rd: the sound cache's last read before it, its wait in the
		queue and its time, and the longest of each since boot; a: how long
		before the underrun that read ended; all ms; L: the sounds joined
		after a settling unit, handed over too late to bridge) */
		snprintf(overlay[3], sizeof(overlay[3]), "U%u/%u g%ld c%ld q%ld/%lu rd%ld/%lu a%ld L%lu",
			dc_aica_last_underrun.tag, dc_aica_last_underrun.permutation, dc_aica_last_underrun.gap_ms,
			dc_aica_last_underrun.close_ms, dc_aica_last_underrun.wait_ms, dc_aica_read_wait_most_ms,
			dc_aica_last_underrun.read_ms, dc_aica_read_most_ms, dc_aica_last_underrun.age_ms, dc_aica_late);
#endif
		/* (" dma!": the sound's DMA reads disagreed, dc_aica_sound.c) */
		snprintf(overlay[4], sizeof(overlay[4]), "heap %luK vram %luK tw %lu/%lu ow%lu r%lu/%lu%s", heap_free / 1024,
			(dc_pvr_texture_memory_available() / 1024), ta_worst, estimate_worst, pointers_worst,
			bench.counts[DC_BENCH_TEXTURES_REFUSED], bench.counts[DC_BENCH_PASSES_REFUSED],
			dc_aica_dma_reads_failed ? " dma!" : "");
#ifdef HALO_DC_VERTEX_AUDIT
		snprintf(overlay[4], sizeof(overlay[4]), audit.done ? "audit done: photograph the QR code" :
			"audit: frame %lu of %d", bench.frame, AUDIT_START + AUDIT_FRAMES);
#endif
#ifdef HALO_DC_AB
		/* (the A/B run's window, and when its QR code is ready for the photo) */
		if (ab.done)
			snprintf(overlay[4], sizeof(overlay[4]), "A/B done: photograph the QR code");
		else
			snprintf(overlay[4], sizeof(overlay[4]), "A/B window %d/%d %s, %lu frames", ab.window + 1,
				AB_WINDOW_COUNT, ab_windows[ab.window].name, ab.frames);
#endif
#ifdef HALO_DC_TEST_GLASS_PHASES
		{
			extern char const *dc_native_glass_phase_label(void); /* dc_xbox_native.c */

			snprintf(overlay[0], sizeof(overlay[0]), "%s", dc_native_glass_phase_label());
		}
#endif
		halo_dc_perf_overlay_update(lines, sizeof(lines) / sizeof(lines[0]));
	}
#ifdef HALO_DC_PERF_OVERLAY
	{
		float values[Q_COUNT];

		values[Q_FRAME] = (float)frame_ms;
		values[Q_WORST] = (float)worst_ms;
		values[Q_TICK] = (float)tick_ms;
		values[Q_TICKS] = (float)ticks;
		values[Q_PREP] = (float)ms[DC_BENCH_LINE_PREP];
		values[Q_STRUCTURE] = (float)ms[DC_BENCH_LINE_STRUCTURE];
		values[Q_OBJECTS] = (float)ms[DC_BENCH_LINE_OBJECTS];
		values[Q_EFFECTS] = (float)ms[DC_BENCH_LINE_EFFECTS];
		values[Q_HUD] = (float)ms[DC_BENCH_LINE_HUD];
		values[Q_SOUND] = (float)sound_ms;
		values[Q_PRESENT] = (float)ms[DC_BENCH_LINE_PRESENT];
		values[Q_IDLE] = (float)ms[DC_BENCH_LINE_IDLE];
		values[Q_OTHER] = (float)ms[DC_BENCH_LINE_OTHER];
		values[Q_TIMERS] = (float)timers_ms;
		values[Q_REPORT] = (float)((double)bench.report_us / 1000.0 / frames);
		values[Q_PVR_WAIT] = (float)((double)bench.totals[DC_BENCH_PVR_WAIT] / 1000.0 / frames);
		values[Q_LIST_KB] = (float)((double)bench.counts[DC_BENCH_LIST_KB] / frames);
		values[Q_TRIANGLES] = (float)((double)bench.counts[DC_BENCH_TRIANGLES] / frames);
		values[Q_RENDER] = (float)((double)bench.counts[DC_BENCH_RENDER_US] / 1000.0 / frames);
		values[Q_REFUSED] = (float)bench.counts[DC_BENCH_TEXTURES_REFUSED];
		values[Q_PASSES_REFUSED] = (float)bench.counts[DC_BENCH_PASSES_REFUSED];
		/* (the route's codes stay once it has ended) */
		if (!route.ended
#ifdef HALO_DC_AB
			&& !ab.done && !DC_AB(DC_AB_QUIET)
#endif
#ifdef HALO_DC_VERTEX_AUDIT
			&& !audit.done
#endif
#ifdef HALO_DC_QR_FREEZE
			/* PROBE (build.py --qr-freeze FRAME, phase N60): the code kept from the
			window that ends at FRAME (a first sight's worst frame, once a map),
			the first line's (the map's load) left out of it */
			&& bench.frame > DC_BENCH_INTERVAL && bench.frame <= HALO_DC_QR_FREEZE
#endif
			)
			qr_report(values, heap_free / 1024, (dc_pvr_texture_memory_available() / 1024), dc_pvr_budget_level());
	}
#endif
	bench.worst_us = 0;
#ifdef HALO_DC_TAG_TAIL_WATCH
	{
		/* (DIAGNOSTIC, phase TK: the tag cache's unused room, checked at each line: dc_tag_tail_watch.c) */
		void halo_dc_tag_tail_watch_check(const char *when);

		halo_dc_tag_tail_watch_check("bench");
	}
#endif
	if (halo_dc_malloc_trace_report && bench.frame % (TRACE_REPORT_INTERVAL * DC_BENCH_INTERVAL) == 0)
		halo_dc_malloc_trace_report();
	else if (halo_dc_malloc_trace_report && bench.frame > 5 * DC_BENCH_INTERVAL)
	{
		/* (phase MX's heap census: what holds the heap at each new low, 8 KB under the last reported, once the map's
		start is over) */
		static unsigned long trace_low_kb = ~0UL;

		if (heap_free / 1024 + 8 < trace_low_kb)
		{
			trace_low_kb = heap_free / 1024;
			printf("halo: heap low %lu KB free at frame %lu\n", trace_low_kb, bench.frame);
			halo_dc_malloc_trace_report();
		}
	}
#ifdef HALO_DC_PROBE_MX_HEAP
	if (bench.frame % (TRACE_REPORT_INTERVAL * DC_BENCH_INTERVAL) == 0)
		probe_mx_heap_report();
#endif
#ifdef HALO_DC_PROBE_KINDS
	dc_kinds_report(bench.frames);
#endif
	memset(bench.totals, 0, sizeof(bench.totals));
	memset(bench.counts, 0, sizeof(bench.counts));
	memset(bench.lines, 0, sizeof(bench.lines));
	bench.ticks = 0;
	bench.clock_reads = 0;
	bench.frames = 0;
#ifdef HALO_DC_PROBE_WORST_LINES
	worst5_reset();
#endif
#ifdef HALO_DC_PROBE_HITCH
	hitch_reset();
#endif
#ifdef HALO_DC_PROBE_N132
	n132_reset();
#endif
#ifndef HALO_DC_RELEASE_CUT
	route_snapshot();
#endif
#ifdef HALO_DC_TEST_TOUR
	tour_snapshot();
#endif
#if defined(HALO_DC_DCLOAD_CONSOLE) && defined(HALO_DC_PERF_HEADLESS)
	halo_dc_print_hold_resume();
#endif
	/* (the next interval from the clock after the report: what measuring
	costs is report_ms, not the game's frame) */
	now_after = timer_us_gettime64();
	bench.report_us = now_after - now;
#ifdef HALO_DC_AB_INTERLEAVE
	ab_slice_exclude(now_after - now);
#endif
	bench.interval_started = now_after;
	bench.line_since = now_after;
	bench.last_frame = now_after;
	bench.sound_seen = sound_thread_us;
}

#ifdef HALO_DC_PERF_OVERLAY
/* the route's report as the overlay's two QR codes (bench.py's
hardware_route_report reads them back): R1, the summary (each line's
average a frame, the tick's per tick; the shares over 33, 50 and 66 ms;
each step's average and shares over 50 and 66, in step order: q=), and V1, the worst views, each
frame:ms:x,y,z:yaw,pitch:step:vehicle:tick,ticks:prep,structure,objects,
effects,hud,sound,present,other (the positions to a tenth, or whole, or
fewer views, when the code would hold no more) */
/* value (0 to 1295) as two base-36 digits */
static void route_base36(char *out, int value)
{
	static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";

	if (value < 0)
		value = 0;
	if (value > 36 * 36 - 1)
		value = 36 * 36 - 1;
	out[0] = digits[value / 36];
	out[1] = digits[value % 36];
}

static void route_qr(void)
{
	char text[DC_QR_TEXT_SIZE + 200];
	const struct route_totals *all = &route.all;
	double frames = (double)all->frames;
	int length, step, index, whole, count;

	length = snprintf(text, sizeof(text), "R1 s=%s c=%s fr=%lu n=%lu f=%.1f w=%.1f o3=%.1f o5=%.1f o6=%.1f "
		"t=%.2f tn=%.2f p=%.1f st=%.1f o=%.1f e=%.1f h=%.1f so=%.1f pr=%.1f x=%.1f hm=%lu vf=%lu q=",
		halo_dc_build_scene, halo_dc_build_commit, bench.frame, all->frames, all->frame_ms / frames, all->worst_ms,
		route_share(all, 0), route_share(all, 1), route_share(all, 2),
		all->ticks > 0.0 ? all->lines[DC_BENCH_LINE_TICK] / all->ticks : 0.0, all->ticks / frames,
		all->lines[DC_BENCH_LINE_PREP] / frames, all->lines[DC_BENCH_LINE_STRUCTURE] / frames,
		all->lines[DC_BENCH_LINE_OBJECTS] / frames, all->lines[DC_BENCH_LINE_EFFECTS] / frames,
		all->lines[DC_BENCH_LINE_HUD] / frames, all->lines[DC_BENCH_LINE_SOUND] / frames,
		all->lines[DC_BENCH_LINE_PRESENT] / frames, all->lines[DC_BENCH_LINE_OTHER] / frames,
		route.heap_minimum_kb, (dc_pvr_texture_memory_available() / 1024));
	/* (each step in order: "." when it had no frames, else six base-36
	digits, two each for its average ms and its shares over 50 and 66 %) */
	for (step = 0; step < route.step_count && length < DC_QR_MAXIMUM_BYTES - 6; step++)
	{
		const struct route_totals *totals = &route.steps[step];

		if (!totals->frames)
		{
			text[length++] = '.';
			continue;
		}
		route_base36(text + length, (int)(totals->frame_ms / totals->frames + 0.5));
		route_base36(text + length + 2, (int)(route_share(totals, 1) + 0.5));
		route_base36(text + length + 4, (int)(route_share(totals, 2) + 0.5));
		length += 6;
	}
	text[length] = 0;
	deferred.qr_due = 0; /* (no H1 code over this one: report_deferred) */
	halo_dc_perf_overlay_qr(text);

	/* (the positions whole, then fewer views, until the code holds them) */
	snprintf(text, sizeof(text), "V1 c=%s", halo_dc_build_commit);
	for (count = route.worst_count, whole = 0; count > 0; whole ? (count--, whole = 0) : (whole = 1))
	{
		length = snprintf(text, sizeof(text), "V1 c=%s", halo_dc_build_commit);
		for (index = 0; index < count; index++)
		{
			const struct dc_bench_route_frame *frame = &route.worst[index];
			const struct dc_bench_view *view = &frame->view;
			int yaw, pitch;

			route_angles(view->forward, &yaw, &pitch);
			length += snprintf(text + length, sizeof(text) - length,
				" %lu:%.0f:%.*f,%.*f,%.*f:%d,%d:%d:%d:%.1f,%.0f:%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f",
				frame->frame, frame->frame_ms, 1 - whole, view->camera[0], 1 - whole, view->camera[1], 1 - whole,
				view->camera[2], yaw, pitch, view->step, view->vehicle != -1,
				frame->ticks > 0.0f ? frame->lines[DC_BENCH_LINE_TICK] / frame->ticks : 0.0f, frame->ticks,
				frame->lines[DC_BENCH_LINE_PREP], frame->lines[DC_BENCH_LINE_STRUCTURE],
				frame->lines[DC_BENCH_LINE_OBJECTS], frame->lines[DC_BENCH_LINE_EFFECTS],
				frame->lines[DC_BENCH_LINE_HUD], frame->lines[DC_BENCH_LINE_SOUND],
				frame->lines[DC_BENCH_LINE_PRESENT], frame->lines[DC_BENCH_LINE_OTHER]);
		}
		if (length <= DC_QR_MAXIMUM_BYTES)
			break;
	}
	halo_dc_perf_overlay_qr_slot(1, text);
}
#endif

#ifdef HALO_DC_PROBE_N142
/* PROBE (phase N142's census, render_objects.c; never a play build): microseconds */
unsigned long long dc_n142_clock(void)
{
	return timer_us_gettime64();
}
#endif

#if defined(HALO_DC_FRUSTUM_KERNEL_AB) && defined(HALO_DC_FRUSTUM_KERNEL_AB_NULLS)
/* (phase CF's nulls program: the A/B's windows, none of them on) */
volatile int dc_frustum_kernel_nulls_on = 0;
#endif
