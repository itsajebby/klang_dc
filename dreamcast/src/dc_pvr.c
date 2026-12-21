/*
DC_PVR.C

The PowerVR side of the Dreamcast's Direct3D device (dc_pvr.h). The game
draws in its own order, mixing the lists, and the TA takes each list whole,
once a frame. So:
- the translucent list, the largest, goes to the TA as its draws come,
  through the store queues (KOS's direct rendering), with nothing kept in
  main memory: it is open from the frame's first draw to its present;
- the opaque and punch-through lists are kept in one buffer in main memory,
  as the TA's vertices, in runs of one list each (segments) as the draws
  came, and sent by DMA at present, each list's runs in turn.
The buffer is sent before present returns, so one is enough (the DMA lists
of before were two, one for the frame being made and one the PVR read).
Each list keeps the game's order. A list's header is sent again only when
its state changes. Translucent polygons keep the game's order (autosort
off), as the Xbox drew them.

When the buffer is full the rest of its lists' frame is dropped (once told
of on the serial port).

Split screen draws each player's view whole, one after another (views,
below): each view is a scene of its own, rendered into its rectangle of
the frame, and the last one shows the frame (the project plan D5).
*/

#include "dc_pvr.h"
#include "dc_bench.h"
#include "dc_native.h"
#include "dc_tag_tail.h"
#include "dc_hud_half.h"
#ifdef HALO_DC_FLOOR_KERNELS
#include "dc_floor_kernel.h"
#endif

#include <kos.h>
#include <dc/asic.h>
#include <dc/pvr.h>
#include <dc/asic.h>
#include <dc/pvr/pvr_regs.h>
/* (KOS's own state of the PVR, read when it stalls: the TA's record) */
#include <../hardware/pvr/pvr_internal.h>
#include <kos/genwait.h>
#include <dc/sq.h>
/* (KOS's PVR state: a render's pixel clip, and whether it is shown; a scene
per view, below) */
#include <../hardware/pvr/pvr_internal.h>
#include <kos/sem.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* main memory for the opaque and punch-through lists' vertices, together:
the 384 KB a 16 MB console gave the three DMA lists before (128 KB each, a
half of it a frame), and the same on a 32 MB console. bloodgulch's spawn
sends about 110 KB opaque, 250 KB punch-through and 270 KB translucent */
#define BUFFER_SIZE (384 * 1024)
/* the TA's vertex buffer (one of two, in video memory), and less this a
frame's budget of TA parameters (validate; the estimate's error is the
budget's scale, the TA's own record) */
#define TA_VERTEX_BUFFER (768 * 1024)
#define TA_BUDGET_MARGIN (32 * 1024)
/* the end of a frame's budget kept for what is drawn last (validate) */
#define LATE_RESERVE (64 * 1024)
/* (what is kept from the world besides what the late kinds have still to
draw, when the view's last frame says how much that is: validate) */
#define LATE_MARGIN (8 * 1024)
/* the end of the world's share kept from its optional passes (the
structure's detail maps and reflections): when a view fills the frame they
go first, and a material's base map, drawn over its lightmap, is not the one
refused (a refused base map left the lightmap alone: the plain beige ground
seen after a fast drive) */
#define OPTIONAL_RESERVE (96 * 1024)
/* port: (build.py --optional-hold, phase OT's 2-view refusals, the project plan D156) a view whose last frame wanted more than
its budget less OPTIONAL_HOLD_NEAR, or refused a world pass, draws no optional pass (detail, reflection) this frame,
so its world passes keep the room. A view's passes are drawn a meshlet at a time and its late part is not optional,
so the optional passes of the first meshlets took the room the world's last passes needed (Sidewinder at 2 views
turning, OT off: 596 KB wanted of 588, world passes refused in 8 frames). Nothing changes in a view that stayed under */
#if defined(HALO_DC_OPTIONAL_HOLD)
#define OPTIONAL_HOLD 1
#else
#define OPTIONAL_HOLD 0
#endif
#define OPTIONAL_HOLD_NEAR (32 * 1024)
static unsigned long optional_room_view(void);
/* the object pointer buffers' overflow area, in pvr_init's count of the
blocks' size (the TA's own record reads its use) */
#define POINTER_OVERFLOW_COUNT 2
/* a draw of more vertices is refused as malformed (validate) */
#define MAXIMUM_DRAW_VERTICES 65536
/* the refusals logged, in all */
#define REFUSALS_TOLD 16
/* runs of one list in the buffer, a frame */
#ifdef HALO_DC_LISTS_BUFFERED
#define SEGMENTS 1024 /* (the translucent list's runs too, at 1 view) */
#else
#define SEGMENTS 512
#endif
/* the direct list: sent as its draws come */
#define DIRECT_LIST DC_PVR_LIST_TRANSLUCENT
#ifdef HALO_DC_HUD_HALF_RATE_ANY
/* (phase HA, dc_hud_half.h: the 2D calls tapped at their outermost call, not again where one makes another) */
static int hha_nest;
#define HHA_TAPPING (dc_hud_half_tapping && !hha_nest)
#endif

#ifdef HALO_DC_FLOOR_KERNELS
/* port: the floor kernels' batch (dc_xbox_native.c): the structure's draws
recorded and not yet run, run before any other draw reaches the lists, so
the lists' order is the game's */
void (*dc_pvr_before)(void);
/* port: (S1's grouped draw, build.py --fp-group) the first person's screen
pieces deferred, sent before any other draw and before the batch queued
after them (dc_xbox_native.c, fp_group_flush; NULL when none waits) */
void (*dc_pvr_before_first)(void);
#define BEFORE() \
	do \
	{ \
		if (dc_pvr_before_first) \
		{ \
			void (*first)(void) = dc_pvr_before_first; \
			dc_pvr_before_first = NULL; \
			first(); \
		} \
		if (dc_pvr_before) \
		{ \
			void (*before)(void) = dc_pvr_before; \
			dc_pvr_before = NULL; \
			before(); \
		} \
	} while (0)
#else
#define BEFORE() do { } while (0)
#endif

/* port: phase N18's set-up at load (build.py --setup-at-load; the A/B
disc's window, --setup-at-load-ab): dc_pvr_state_compiled's states, a
pass's header known current by its pointer and sent ready made, and the
header's compare made once a pass */
#ifdef HALO_DC_SETUP_AT_LOAD
#ifdef HALO_DC_SETUP_AT_LOAD_AB
#define SETUP_AT_LOAD DC_AB(DC_AB_SETUP_AT_LOAD)
#else
#define SETUP_AT_LOAD 1
#endif
#endif

/* (phase N18's count, build.py --vertex-audit: dc_pvr_strips' work a pass
by kind, dc_bench.h's DC_AUDIT_PASS_*) */
#ifdef HALO_DC_VERTEX_AUDIT
#define PASS_STAGE(mark) struct dc_audit_mark mark; dc_audit_begin(&mark)
#define PASS_STAGE_AGAIN(mark) dc_audit_begin(&mark)
#define PASS_STAGE_END(path, mark) dc_audit_end((path), &mark)
#else
#define PASS_STAGE(mark) do { } while (0)
#define PASS_STAGE_AGAIN(mark) do { } while (0)
#define PASS_STAGE_END(path, mark) do { } while (0)
#endif

/* the screen */
#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480
/* the views a frame (dc_pvr_view): four players and the overlays */
#define VIEWS 6

static const pvr_list_t lists[DC_PVR_LIST_COUNT] = { PVR_LIST_OP_POLY, PVR_LIST_PT_POLY, PVR_LIST_TR_POLY };

/* a run of one list's bytes in the buffer, as the draws came */
struct segment
{
	uint32_t offset, bytes;
	int list;
};

static struct
{
	int initialized;
	int scene_open;
	unsigned long frames;
	/* the opaque and punch-through lists' buffer (BUFFER_SIZE), how much of
	it is used, and its runs */
	uint8_t *buffer;
	unsigned long buffered;
	/* (phase N132B, --lists-buffered: the buffer as allocated, the room the open scene's lists may take of it, and whether the open
	scene buffers every list) */
	uint8_t *base;
	unsigned long limit;
	int scene_ab;
	struct segment segments[SEGMENTS];
	int segment_count;
	/* (at present: what the DMA sends, in order: the buffered lists' runs,
	each list's end after them; the one being sent; and the end, signalled.
	sending: a frame's lists are on their way, not yet waited for) */
	struct { const uint8_t *start; uint32_t bytes; } sends[SEGMENTS + 2 * DC_PVR_LIST_COUNT];
	int send_count, send_index;
	int sending;
	semaphore_t sent;
	/* each list's bytes this frame, and whether its last header is the
	state's */
	unsigned long used[DC_PVR_LIST_COUNT];
	int header_valid[DC_PVR_LIST_COUNT];
	struct dc_pvr_state header_state[DC_PVR_LIST_COUNT];
#ifdef HALO_DC_SETUP_AT_LOAD
	/* (the compiled state whose header was last sent in each list, or NULL) */
	const struct dc_pvr_state *header_compiled[DC_PVR_LIST_COUNT];
#endif
	int overflow_told[DC_PVR_LIST_COUNT];
	/* the TA's vertex buffer (pvr_init's vertex_buf_size): every list's
	parameters of a frame must fit it (validate), and the draws refused this
	frame and in all */
	unsigned long ta_budget;
	unsigned long refused_frame, refused_total;
	/* what the TA writes into that buffer for this frame's draws, by
	estimate (parameters), and for the last frame's (the TA's record) */
	unsigned long parameters, parameters_last, parameters_refused;
	/* validate's budgets this frame in the estimate's units (the TA's
	budget, less LATE_RESERVE, less OPTIONAL_RESERVE too, over the scale):
	the scale applied once a frame (scene_begin), not to each draw */
	unsigned long budget_whole, budget_world, budget_optional;
#ifdef HALO_DC_PVR_PASS_LEAN
	/* (validate_lean's: the late kinds' room with no last frame, the
	optional passes' reserve, and LATE_MARGIN over the scale, made with the
	budgets) */
	unsigned long late_none, optional_room, late_margin;
#endif
	/* the TA census: this frame's bytes and vertices by kind, sent and
	refused */
	unsigned long kind_bytes[DC_PVR_KIND_COUNT], kind_vertices[DC_PVR_KIND_COUNT];
	unsigned long kind_refused[DC_PVR_KIND_COUNT];
	unsigned long alpha_reference;
	/* whether the game is drawing its sky (dc_pvr_sky), its draws this
	frame, and the depth of the one being drawn (sky_state) */
	int sky;
	int sky_draws;
	float sky_depth;
	/* the views (dc_pvr_view): this frame's, in the order they were begun,
	each with its TA bytes, sent and refused; the one being drawn (-1: none
	yet this frame), and its rectangle */
	struct view
	{
		short x0, y0, x1, y1;
		unsigned long used, refused;
		/* port: (build.py --ta-views, phase OT's 2-view refusals) the world's passes refused, not the optional
		ones: strict's count (DC_BENCH_PASSES_REFUSED), by view */
		unsigned long refused_world;
		/* what its late kinds (late_kind) drew this frame and the last */
		unsigned long late, late_last;
	} views[VIEWS];
	/* the views of the last frame, by order: each one's late kinds' bytes */
	unsigned long late_last[VIEWS];
	int view_count, view;
	short view_x0, view_y0, view_x1, view_y1;
	/* a scene per view (views, below): this frame's views are scenes of
	their own; the view the open scene is clipped to (the frame's whole
	screen in one scene); whether the frame has been shown, by its last
	view's scene; and the overlays' draws, after the views, dropped */
	int scenes;
	short scene_x0, scene_y0, scene_x1, scene_y1;
	int shown;
	int dropping;
	/* KOS's pixel clip of a render of the whole screen */
	uint32_t pclip_x, pclip_y;
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	/* (dc_pvr_texture_scene_begin) the texture the open scene renders into,
	or NULL; the scene after one measures nothing of the TA (its record is
	the texture scene's) */
	const struct dc_pvr_texture *texture_target;
	int after_texture;
#endif
} pvr;

#ifdef HALO_DC_LISTS_BUFFERED
/* port: phase N132B (build.py --lists-buffered; an internal note section 7, AB): at 1 view every list is
kept in the buffer, the translucent list's draws too, and the frame's TA wait is at the scene's end: the CPU draws the next
frame while the last waits for the TA. A direct draw's store queue writes (pvr_dr_target and the floor kernels' runs) then go to
the buffer a line after the last (dr_inc 32, dr_xor 0) and not to the TA's input, the two queues in turn (dr_inc 0, dr_xor 32) */
static uintptr_t dr_inc, dr_xor = 32;
/* (the SQ address of the open section's first line, and whether one is open) */
static uintptr_t ab_first;
static int ab_open;
/* (the scenes kept, the largest buffer and segment count a scene had, and the scenes that refused a draw: the final record) */
static unsigned long ab_scenes, ab_peak, ab_peak_segments, ab_refused;
static void ab_tell(void)
{
	printf("halo: PVR: lists buffered: %lu scenes, the buffer's peak %lu KB of %lu, segments' peak %lu of %d, %lu draws refused\n",
		ab_scenes, ab_peak / 1024, (unsigned long)BUFFER_SIZE / 1024, ab_peak_segments, SEGMENTS, ab_refused);
}
#undef pvr_dr_target
#define pvr_dr_target(...) __builtin_assume_aligned((void *)(pvr_dr_addr = (pvr_dr_addr + dr_inc) ^ dr_xor), 32)
#define DR_INC dr_inc
#define DR_XOR dr_xor
#define DR_SQ() (pvr.scene_ab ? (uintptr_t)pvr_dr_addr + 32 : (uintptr_t)MEM_AREA_SQ_BASE)
/* (its argument always evaluated: the floor path passes the crossings' send in it, 2026-11-28) */
#define DR_SQ_DONE(sq) do { uintptr_t dr_sq_done_ = (sq); if (pvr.scene_ab) pvr_dr_addr = (uint32_t)(dr_sq_done_ - 32); } \
	while (0)
#define BUFFER_LIMIT pvr.limit
#define AB_SCENE (pvr.scene_ab != 0)
#else
#define DR_INC ((uintptr_t)0)
#define DR_XOR ((uintptr_t)32)
#define DR_SQ() ((uintptr_t)MEM_AREA_SQ_BASE)
/* (port, 2026-11-28: evaluated, never dropped: the floor path's crossings are sent in its argument, DR_SQ_DONE(CROSSINGS_SEND(...)).
From ffb6d0a5 to this fix an expression here sent nothing, so a build without --lists-buffered lost every translucent pass's
near-plane crossings, Damnation's near walls without their base map) */
#define DR_SQ_DONE(sq) ((void)(sq))
#define BUFFER_LIMIT BUFFER_SIZE
#define AB_SCENE 0
#endif

/* (whether the last scene kept every list in the buffer, the CPU a frame ahead of the TA: dc_pvr_render_barrier) */
int dc_pvr_lists_ahead;
#ifdef HALO_DC_PROBE_AB_DMA
static volatile unsigned long ab_dma_refused, ab_dma_lost;
#endif
/* the next of the direct list's store queue lines (the two queues in turn, or a line after the last in the buffer) */
#define DR_NEXT(t, inc, xr) (((t) + (inc)) ^ (xr))
#ifdef HALO_DC_LISTS_BUFFERED
static int ab_fits(unsigned long bytes);
static void list_full(int list);
#endif

static void render_done(uint32_t code, void *data);
#ifdef HALO_DC_PROBE_AB_GENERIC
/* PROBE (phase N132B): in a --lists-buffered scene every direct draw takes the generic path (made in memory, then copied by
direct_copy), to tell the fast paths' differences from the machinery's */
#define AB_GENERIC (pvr.scene_ab != 0)
#else
#define AB_GENERIC 0
#endif
#ifdef HALO_DC_CAMO_REFRACTION
/* (build.py --camo-refraction: dc_camo_refraction.c) the scenes begun so far */
static unsigned long camo_scene_serial;
/* (dc_pvr_camo_defer) the translucent bytes held back while deferring, sent at the scene's end (scene_end): after
the structure's base and detail maps, which are multiplied over what the translucent list holds at the pixels of
the ground's depth (a refracted body drawn before them was multiplied by the ground under it, and the frame it
reads the next frame brought that back, growing red) */
#if defined(HALO_DC_POOL_SHRINK) && !defined(HALO_DC_CAMPAIGN_POOLS)
/* (phase CM2: the campaign keeps 96 KB: no campaign scene has a cloak in it to read the buffer's peak, and the shrink's
35 KB is MX's multiplayer one) */
/* (phase PS: the worst seen is 29 KB, four players all cloaked in a line, the four views seeing 3, 2, 2 and 3 of them
near (bloodgulch-4p-camo-all-refract, --test-camo-pose 3); at all 12 views of a cloak that is about 35 KB, and 35 is
that peak and 20% over the 29 measured. Over the size the pass is refused, as it was at 96) */
#define CAMO_DEFER_SIZE (35 * 1024)
#else
#define CAMO_DEFER_SIZE (96 * 1024)
#endif
static uint8_t *camo_defer_buffer;
static unsigned long camo_defer_used;
static int camo_deferring;
#define DIRECT_NOW (!PROBING && !camo_deferring && !AB_GENERIC)
static void camo_defer_send(void);
#else
#define DIRECT_NOW (!PROBING && !AB_GENERIC)
#endif
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
static void render_format(void);
/* the framebuffer's write control (FB_W_CTRL) as KOS's video mode set it */
static uint32_t render_format_screen;
#endif
#if defined(HALO_DC_FLICKER_FILTER) || defined(HALO_DC_WL_HOTKEY)
/* port: (phase WL, build.py --flicker-filter; a correctness fix, 480i cables) the PVR's vertical smoothing
scaler (the flicker filter), which KOS's pvr_init turns on for an interlaced non-VGA cable (SCALER_CFG 0x401;
0x400 is off, as on VGA), set per render: on the console it writes only every fourth tile column of a render
whose region array starts below tile row 0 (split screen's lower views stayed the last menu's picture, 480i
CRT, 2026-11-16: hk-00 0x401, hk-01 0x400 drawn whole). 0 as KOS sets it; 1 on only for a render of the whole
screen (1 view, menus), off for split screen's views and renders to textures; 2 never. The WL hotkey cycles
it (both triggers and the D-pad's left) */
#define FLICKER_FILTER 1
#ifdef HALO_DC_FLICKER_FILTER
static int flicker_mode = HALO_DC_FLICKER_FILTER;
#else
static int flicker_mode;
#endif
/* the scaler as KOS set it (its vertical factor 0x400: VGA, nothing to do) */
static uint32_t flicker_scaler_kos;
static void render_scaler(void);
#endif

/* each buffered list's blank header (sent for a list with nothing in it, as
pvr_list_finish would) and end of list (32 bytes of zero), sent by the DMA
after the list's runs */
static uint8_t list_ends[DC_PVR_LIST_COUNT][64] __attribute__((aligned(32)));

/* ---------- the TA's own record

What the console's TA did with a frame, which Flycast does not keep: how
much of its vertex buffer (the ISP/TSP parameters) and of its object
pointer buffers' overflow it used, read as each list ends, and the PVR's
error events (KOS leaves them off): the ISP out of memory, a strip buffer
halt, the parameters or the object pointers out of memory, an illegal TA
input, the TA's input FIFO overflowed. Said when the PVR stops finishing
frames (scene_begin: pvr_wait_ready timed out) */
#define TA_ERRORS 6

static struct
{
	/* the last frame's (read as its lists ended) and the worst frame's, in
	bytes, with what validate estimated for the same frame */
	unsigned long parameters, parameters_worst;
	unsigned long estimate, estimate_worst;
	unsigned long pointers, pointers_worst;
	/* the last render's length and the longest, in microseconds (KOS's
	statistics) */
	unsigned long render_us, render_worst_us;
	/* each error event's count, and the frame of the last */
	unsigned long errors[TA_ERRORS];
	unsigned long error_frame;
	unsigned long timeouts;
	asic_evt_handler_entry_t list_done[DC_PVR_LIST_COUNT];
	/* validate's budget counts the estimate times scale / 256, between
	TA_SCALE_LEAST and TA_SCALE_MOST: what the console's TA needs of it,
	measured on the frames it had room for, and 5% more, falling back to it
	by a quarter of the way a frame (within a second of a heavy view);
	raised past it only by a frame whose parameters ran out of room
	(TA_OVERFLOW_PARAMETERS) */
	unsigned long scale;
	/* this frame's lists ended (bits by index), and whether the TA ran out
	of room for its parameters (TA_OVERFLOW_PARAMETERS; ta_list_done); the
	frames not rendered for it, the last one's number and causes, and the
	drops said */
	unsigned lists_done;
	unsigned overflowed;
	unsigned long dropped, dropped_frame, dropped_told;
} ta = { .scale = 287 };

/* 1.12: the least the console's seat needed (768 KB and more where the
estimate said 684), which keeps the spawn's optional passes (501 KB by
estimate; the console's TA, 467); 1.5: a bound, so no reading can take the
whole frame */
#define TA_SCALE_LEAST 287
#define TA_SCALE_MOST 384
#define TA_OVERFLOW_PARAMETERS 1

void pvr_int_handler(uint32_t code, void *data); /* KOS's pvr_irq.c */

/* (the TA's parameters-out-of-memory event in the ASIC's third event
register. Its others, the object pointers out of memory, an illegal
input, its FIFO overflowed, are counted, not dropped for: the console
renders such frames (the cc97e72 stall disc counted 33 object pointer
events by frame 68 and drew every frame until the seat's parameters
overflowed), and dropping them cost the 4991dde disc a frame in three) */
#define TA_ERROR_PARAMETERS 0x04
#define TA_LISTS_ALL ((1u << DC_PVR_LIST_COUNT) - 1)

/* (in the ASIC's interrupt) A frame the TA ran out of room for is not
rendered: its object lists are broken, and the PVR's render of them never
ends (the console, 2026-10-19: the seat's frame, its parameters at 768
of 768 KB; KOS then starts no render more, and the picture stops for
good). Once its last list has ended the TA is reset and given the same
buffer again, and KOS is told the TA is free: the next frame is drawn,
and the screen keeps the last one a frame longer. validate's budget is
what keeps a frame in; this, that none ever stops the PVR. Said in
scene_begin */
void pvr_sync_reg_buffer(void); /* KOS's pvr_misc.c */

static void render_dropped(void);

static void ta_frame_drop(void)
{
	render_dropped();
	PVR_SET(PVR_RESET, PVR_RESET_TA);
	PVR_SET(PVR_RESET, PVR_RESET_NONE);
	pvr_sync_reg_buffer();
	pvr_state.lists_transferred = 0;
	pvr_state.ta_busy = 0;
	genwait_wake_all((void *)&pvr_state.ta_busy);
	ta.dropped++;
	ta.dropped_frame = pvr.frames;
}

#ifdef HALO_DC_PROBE_N132
/* PROBE (phase N132, --probe-define HALO_DC_PROBE_N132; never in a shipping build): the frame's CPU and PVR events
stamped in a ring on the heap (the CPU's wait for the last render's start, the scene's end, the list DMA's end, the TA's
last list, the render's start and end, the flip, each vertical blank), with each scene's TA bytes by kind and list, told
once at the bench's end by dc_bench.c (halo_dc_n132_report), so the probe adds no write to the frames it measures.
an internal note With HALO_DC_PROBE_N132_DROP too: from scene N132_DROP_FROM, a
slot of N132_DROP_SLOT scenes after another, the odd scenes leave out one class of draws (n132_drop_masks) at validate,
so the render's length with and without it is read in pairs a scene apart (the CPU's side of those scenes is not the
reading) */
#include <dc/vblank.h>
enum { N132_WAIT_B = 1, N132_WAIT_E, N132_SCENE_END, N132_DMA_DONE, N132_LISTS_DONE, N132_RENDER_START, N132_RENDER_DONE,
	N132_FLIP, N132_VBLANK, N132_FRAME,
	/* (PROBE N133: dc_n133_probe.c's blocks and preemptions, then the DMA's wait, each view and each scene's begin) */
	N133_BLOCK_B, N133_BLOCK_E, N133_PREEMPT, N133_RESUME, N133_DMA_WAIT_B, N133_DMA_WAIT_E, N133_VIEW, N133_SCENE_BEGIN };
#ifdef HALO_DC_PROBE_N133
#define N132_EVENTS 40000 /* (4 views: about 60 events a frame) */
#elif defined(HALO_DC_PROBE_N136)
#define N132_EVENTS 30000 /* (PROBE N136 at 2 views: about 20 events a frame) */
#else
#define N132_EVENTS 20000
#endif
#define N132_SCENES 1700
#define N132_FROM 200 /* (pvr.frames: the map in, the fight's warm-up under way) */
struct n132_event
{
	uint32_t us;
	uint16_t type, arg;
};
struct n132_event *halo_dc_n132_events;
volatile unsigned long halo_dc_n132_count;
/* each scene's bytes sent, in 64-byte units: the kinds (DC_PVR_KIND_COUNT), then the opaque, punch-through and
translucent lists */
uint16_t (*halo_dc_n132_scene_bytes)[DC_PVR_KIND_COUNT + 3];
unsigned long halo_dc_n132_scenes, halo_dc_n132_scenes_kept;
static unsigned long n132_flips_seen;

static void n132_event(int type, int arg, uint64_t ns)
{
	int irq = irq_disable();
	unsigned long at = halo_dc_n132_count;

	if (halo_dc_n132_events && at < N132_EVENTS && pvr.frames >= N132_FROM)
	{
		halo_dc_n132_events[at].us = (uint32_t)((ns ? ns : timer_ns_gettime64()) / 1000);
		halo_dc_n132_events[at].type = (uint16_t)type;
		halo_dc_n132_events[at].arg = (uint16_t)arg;
		halo_dc_n132_count = at + 1;
	}
	irq_restore(irq);
}

#ifdef HALO_DC_PROBE_N133
void halo_dc_n132_probe_event(int type, int arg, uint64_t ns)
{
	n132_event(type, arg, ns);
}
#endif

void halo_dc_n132_frame_event(unsigned long frame)
{
	n132_event(N132_FRAME, (int)(frame & 0xffff), 0);
}

static void n132_vblank(uint32_t code, void *data)
{
	(void)code;
	(void)data;
	n132_event(N132_VBLANK, (int)(pvr_state.vbl_count & 0xffff), 0);
	if (pvr_state.frame_count != n132_flips_seen)
	{
		n132_flips_seen = pvr_state.frame_count;
		n132_event(N132_FLIP, (int)(n132_flips_seen & 0xffff), pvr_state.frame_last_time);
	}
}

static void n132_install(void)
{
	halo_dc_n132_events = malloc(N132_EVENTS * sizeof(struct n132_event));
	halo_dc_n132_scene_bytes = malloc(N132_SCENES * sizeof(*halo_dc_n132_scene_bytes));
	printf("halo: n132: %s (%lu KB of heap)\n", halo_dc_n132_events && halo_dc_n132_scene_bytes ? "on" : "NO MEMORY",
		(unsigned long)(N132_EVENTS * sizeof(struct n132_event) + N132_SCENES * sizeof(*halo_dc_n132_scene_bytes)) / 1024);
	if (!halo_dc_n132_scene_bytes)
	{
		free(halo_dc_n132_events);
		halo_dc_n132_events = NULL;
	}
	n132_flips_seen = pvr_state.frame_count;
	vblank_handler_add(n132_vblank, NULL);
#ifdef HALO_DC_PROBE_N133
	{
		void halo_dc_n133_install(void); /* dc_n133_probe.c */

		halo_dc_n133_install();
	}
#endif
}

#ifdef HALO_DC_PROBE_N132_DROP
#define N132_DROP_FROM 300
#define N132_DROP_SLOT 100
/* the classes a draw is in: its list, its kind and the bench line it is drawn in */
enum
{
	N132_C_TRANSLUCENT = 1 << 0, N132_C_PUNCH = 1 << 1, N132_C_EFFECTS = 1 << 2, N132_C_TRANSPARENT = 1 << 3,
	N132_C_HUD = 1 << 4, N132_C_FIRST_PERSON = 1 << 5, N132_C_SKY = 1 << 6, N132_C_DETAIL = 1 << 7, N132_C_BASE = 1 << 8,
	N132_C_MODEL = 1 << 9, N132_C_REFLECTION = 1 << 10, N132_C_EFFECTS_TRANSLUCENT = 1 << 11, N132_C_DEVICE = 1 << 12
};
static const unsigned short n132_drop_masks[] = { 0, N132_C_TRANSLUCENT, N132_C_PUNCH, N132_C_EFFECTS,
	N132_C_EFFECTS_TRANSLUCENT, N132_C_TRANSPARENT, N132_C_HUD, N132_C_FIRST_PERSON, N132_C_SKY, N132_C_DETAIL,
	N132_C_BASE, N132_C_MODEL, N132_C_REFLECTION, 0 };
#define N132_DROP_SLOTS (sizeof(n132_drop_masks) / sizeof(n132_drop_masks[0]))
/* this scene's: its slot (0 none) and whether it leaves the slot's class out */
static int n132_slot, n132_dropping;

static unsigned long n132_shown_scenes;

static void n132_drop_scene(void)
{
	unsigned long scene;

	n132_slot = 0;
	n132_dropping = 0;
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	/* (a texture scene, the composite's, is never left short, and is not counted: the pairs are the shown scenes') */
	if (pvr.texture_target)
		return;
#endif
	scene = n132_shown_scenes++;
	if (scene < N132_DROP_FROM)
		return;
	n132_slot = (int)(((scene - N132_DROP_FROM) / N132_DROP_SLOT) % N132_DROP_SLOTS);
	n132_dropping = (scene & 1) && n132_drop_masks[n132_slot];
}

static int n132_dropped(int kind, int list)
{
	unsigned mask, line;

	if (!n132_dropping)
		return 0;
	line = (unsigned)dc_bench_current_line();
	mask = (list == DC_PVR_LIST_TRANSLUCENT ? N132_C_TRANSLUCENT : 0) |
		(list == DC_PVR_LIST_PUNCH_THROUGH ? N132_C_PUNCH : 0) |
		(line == DC_BENCH_LINE_EFFECTS ? N132_C_EFFECTS : 0) |
		(line == DC_BENCH_LINE_EFFECTS && list == DC_PVR_LIST_TRANSLUCENT ? N132_C_EFFECTS_TRANSLUCENT : 0) |
		(kind == DC_PVR_KIND_TRANSPARENT ? N132_C_TRANSPARENT : 0) |
		(line == DC_BENCH_LINE_HUD ? N132_C_HUD : 0) |
		(kind == DC_PVR_KIND_MODEL_FIRST_PERSON ? N132_C_FIRST_PERSON : 0) |
		(kind == DC_PVR_KIND_SKY ? N132_C_SKY : 0) |
		(kind == DC_PVR_KIND_ENVIRONMENT_DETAIL ? N132_C_DETAIL : 0) |
		(kind == DC_PVR_KIND_ENVIRONMENT_BASE ? N132_C_BASE : 0) |
		(kind == DC_PVR_KIND_MODEL ? N132_C_MODEL : 0) |
		(kind == DC_PVR_KIND_ENVIRONMENT_REFLECTION || kind == DC_PVR_KIND_MODEL_ENVIRONMENT ? N132_C_REFLECTION : 0) |
		(kind == DC_PVR_KIND_DEVICE || kind == DC_PVR_KIND_DEVICE_RECIPE ? N132_C_DEVICE : 0);
	return (mask & n132_drop_masks[n132_slot]) != 0;
}
#define N132_DROPPING n132_dropping
#endif
#ifdef HALO_DC_PROBE_N136
/* PROBE (phase N136, --probe-define HALO_DC_PROBE_N132 --probe-define HALO_DC_PROBE_N136; never in a shipping build):
who owns the render's translucent list. Each translucent draw's owner at validate (the transparent group's shader,
rasterizer_xbox_transparent_geometry.c's probe hunk; else dc_pvr_owner; else the draw's caller), with its kind, bench
line and the group's flags, gets an index; each shown scene keeps a row of the owners it drew. From pvr.frames
N136_DROP_FROM each owner is left out of a scene at random, half the time (n136_bit: the same hash in
dreamcast/tools/n136_owners.py), so each owner's render cost is the render with it against without, every owner at
once in one run; N132's events time each scene's render. Told at the bench's end by dc_bench.c (halo_dc_n136_report).
an internal note */
#define N136_OWNERS 384
#define N136_ROW_BYTES (N136_OWNERS / 8)
#ifndef N136_SCENES
#define N136_SCENES 3000
#endif
#define N136_DROP_FROM 300
struct halo_dc_n136_owner
{
	const void *owner, *caller;
	uint8_t kind, line;
	uint16_t flags;
	uint32_t passes, vertices, bytes, scenes;
	uint32_t last_row;
};
struct halo_dc_n136_row
{
	uint16_t serial;
	uint8_t flags, pad;
	uint8_t bits[N136_ROW_BYTES];
};
extern const void *halo_dc_n136_owner; /* (rasterizer_xbox_transparent_geometry.c's probe hunk) */
extern unsigned halo_dc_n136_flags;
const void *halo_dc_n136_owner;
unsigned halo_dc_n136_flags;
unsigned halo_dc_n136_mflags; /* (dc_xbox_native.c's structure driver: the meshlet's crossing and distance) */
struct halo_dc_n136_owner *halo_dc_n136_owners;
struct halo_dc_n136_row *halo_dc_n136_rows;
unsigned long halo_dc_n136_owner_count, halo_dc_n136_row_count, halo_dc_n136_overflow;
static uint16_t *n136_hash; /* (owner indices + 1 by key, open addressing) */
/* (a TA census build's: each owner's pixels, its triangles' area in its scene's rectangle, summed over the measured
scenes; the draw being sent's owner, validate's last) */
float halo_dc_n136_pixels[N136_OWNERS], halo_dc_n136_tiles[N136_OWNERS], halo_dc_n136_big[N136_OWNERS];
unsigned long halo_dc_n136_crossings[N136_OWNERS];
unsigned long halo_dc_n136_run_triangles, halo_dc_n136_runs_near; /* (the runs' triangles, those with a corner behind the
near plane) */
static long n136_current = -1;
#define N136_HASH 1024
static long n136_row = -1;
static int n136_dropping;

static void n136_install(void)
{
	halo_dc_n136_owners = calloc(N136_OWNERS, sizeof(*halo_dc_n136_owners));
	halo_dc_n136_rows = malloc(N136_SCENES * sizeof(*halo_dc_n136_rows));
	n136_hash = calloc(N136_HASH, sizeof(*n136_hash));
	printf("halo: n136: %s (%lu KB of heap)\n", halo_dc_n136_owners && halo_dc_n136_rows && n136_hash ? "on" :
		"NO MEMORY", (unsigned long)(N136_OWNERS * sizeof(*halo_dc_n136_owners) + N136_SCENES *
		sizeof(*halo_dc_n136_rows) + N136_HASH * 2) / 1024);
	if (!halo_dc_n136_owners || !halo_dc_n136_rows || !n136_hash)
	{
		free(halo_dc_n136_owners);
		free(halo_dc_n136_rows);
		free(n136_hash);
		halo_dc_n136_owners = NULL;
		halo_dc_n136_rows = NULL;
		n136_hash = NULL;
	}
}

/* whether owner index leaves scene row out: a hash of the two, its top bit */
static int n136_bit(unsigned long row, unsigned long index)
{
	uint32_t h = (uint32_t)row * 0x9e3779b1u ^ (uint32_t)(index + 1) * 0x85ebca77u;

	h ^= h >> 15;
	h *= 0x2c1b3c6du;
	h ^= h >> 12;
	h *= 0x297a2d39u;
	h ^= h >> 15;
	return (int)(h >> 31);
}

static void n136_scene(void)
{
	n136_row = -1;
	n136_dropping = 0;
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	if (pvr.texture_target)
		return;
#endif
	if (!halo_dc_n136_rows || pvr.frames < N132_FROM || halo_dc_n136_row_count >= N136_SCENES)
		return;
	n136_row = (long)halo_dc_n136_row_count++;
	n136_dropping = pvr.frames >= N136_DROP_FROM;
	halo_dc_n136_rows[n136_row].serial = (uint16_t)halo_dc_n132_scenes;
	halo_dc_n136_rows[n136_row].flags = (uint8_t)(n136_dropping | (pvr.view > 0 ? pvr.view : 0) << 1);
	memset(halo_dc_n136_rows[n136_row].bits, 0, N136_ROW_BYTES);
}

static int n136_dropped(int kind, const void *caller, unsigned long vertex_count, unsigned long bytes)
{
	const void *owner = halo_dc_n136_owner ? halo_dc_n136_owner : dc_pvr_owner;
	unsigned flags = (halo_dc_n136_owner ? halo_dc_n136_flags : 0) |
		(kind == DC_PVR_KIND_ENVIRONMENT_BASE ? halo_dc_n136_mflags : 0);
	unsigned line = (unsigned)dc_bench_current_line();
	const void *key_caller = owner ? NULL : caller;
	uint32_t h;
	unsigned long index;
	struct halo_dc_n136_owner *o;

	if (n136_row < 0)
		return 0;
	h = ((uint32_t)(uintptr_t)owner ^ (uint32_t)(uintptr_t)key_caller * 31u ^ (uint32_t)kind << 24 ^ line << 16 ^
		flags << 4) * 0x9e3779b1u;
	h >>= 22;
	for (;;)
	{
		index = n136_hash[h & (N136_HASH - 1)];
		if (!index)
		{
			if (halo_dc_n136_owner_count >= N136_OWNERS - 1)
			{
				index = N136_OWNERS - 1; /* (the rest, together) */
				halo_dc_n136_overflow++;
				break;
			}
			index = halo_dc_n136_owner_count++;
			o = &halo_dc_n136_owners[index];
			o->owner = owner;
			o->caller = owner ? caller : key_caller;
			o->kind = (uint8_t)kind;
			o->line = (uint8_t)line;
			o->flags = (uint16_t)flags;
			o->last_row = 0xffffffffu;
			n136_hash[h & (N136_HASH - 1)] = (uint16_t)(index + 1);
			break;
		}
		index--;
		o = &halo_dc_n136_owners[index];
		if (o->owner == owner && (owner || o->caller == key_caller) && o->kind == kind && o->line == line &&
			o->flags == flags)
			break;
		h++;
	}
	o = &halo_dc_n136_owners[index];
	n136_current = n136_dropping ? (long)index : -1;
	halo_dc_n136_rows[n136_row].bits[index >> 3] |= (uint8_t)(1u << (index & 7));
	if (n136_dropping)
	{
		o->passes++;
		o->vertices += vertex_count;
		o->bytes += bytes;
		if (o->last_row != (uint32_t)n136_row)
		{
			o->last_row = (uint32_t)n136_row;
			o->scenes++;
		}
#ifdef HALO_DC_PROBE_N136_KEEP
		return 0; /* (a census run: every owner drawn, its pixels counted) */
#else
		if (n136_bit((unsigned long)n136_row, index))
		{
			n136_current = -1; /* (left out: nothing of it counted) */
			return 1;
		}
		return 0;
#endif
	}
	return 0;
}
#ifdef HALO_DC_PROBE_N136_QUADS
/* (the probe's own owners: a quad over the view's rectangle, untextured, in the translucent list. Hidden: at the far
depth, compared greater or equal, so every pixel the scene drew fails; what a translucent pixel the ISP rejects costs.
Visible: at the near depth, always passing, blended zero and one (the frame unchanged); what a translucent pixel the
TSP shades costs) */
static inline __attribute__((always_inline)) void n136_quad(float z, int compare, int source, int destination)
{
	struct dc_pvr_state state;
	struct dc_pvr_vertex corners[6];
	float x0 = pvr.scene_x0, y0 = pvr.scene_y0, x1 = pvr.scene_x1, y1 = pvr.scene_y1;
	int index;

	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = (unsigned char)source;
	state.destination_blend = (unsigned char)destination;
	state.depth_compare = (unsigned char)compare;
	state.cull = DC_PVR_CULL_NONE;
	memset(corners, 0, sizeof(corners));
	corners[0].x = x0; corners[0].y = y0;
	corners[1].x = x1; corners[1].y = y0;
	corners[2].x = x0; corners[2].y = y1;
	corners[3] = corners[1];
	corners[4].x = x1; corners[4].y = y1;
	corners[5] = corners[2];
	for (index = 0; index < 6; index++)
	{
		corners[index].z = z;
		corners[index].argb = 0x80808080UL;
	}
	dc_pvr_kind = DC_PVR_KIND_OTHER;
	dc_pvr_owner = NULL;
	dc_pvr_triangles(&state, corners, 6);
}

/* (a visible triangle over the whole rectangle with its corners `reach` pixels past it: the same pixels as the visible
quad, the vertices far off the screen as a clipped crossing triangle's are) */
static inline __attribute__((always_inline)) void n136_triangle_wide(float reach)
{
	struct dc_pvr_state state;
	struct dc_pvr_vertex corners[3];
	float x0 = pvr.scene_x0, y0 = pvr.scene_y0, x1 = pvr.scene_x1, y1 = pvr.scene_y1;
	int index;

	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = DC_PVR_BLEND_ZERO;
	state.destination_blend = DC_PVR_BLEND_ONE;
	state.depth_compare = DC_PVR_DEPTH_ALWAYS;
	state.cull = DC_PVR_CULL_NONE;
	memset(corners, 0, sizeof(corners));
	corners[0].x = x0 - reach; corners[0].y = y0 - reach;
	corners[1].x = x1 + reach + (x1 - x0) + 2.0f * reach; corners[1].y = y0 - reach;
	corners[2].x = x0 - reach; corners[2].y = y1 + reach + (y1 - y0) + 2.0f * reach;
	for (index = 0; index < 3; index++)
	{
		corners[index].z = 100.0f;
		corners[index].argb = 0x80808080UL;
	}
	dc_pvr_kind = DC_PVR_KIND_OTHER;
	dc_pvr_owner = NULL;
	dc_pvr_triangles(&state, corners, 3);
}

static __attribute__((noinline)) void n136_quad_wide3000(void)
{
	n136_triangle_wide(3000.0f);
	__asm__ volatile("" ::: "memory");
}

static __attribute__((noinline)) void n136_quad_wide30000(void)
{
	n136_triangle_wide(30000.0f);
	__asm__ volatile("" ::: "memory");
}

static __attribute__((noinline)) void n136_quad_wide0(void)
{
	n136_triangle_wide(0.0f);
	__asm__ volatile("" ::: "memory");
}

static __attribute__((noinline)) void n136_quad_hidden(void)
{
	n136_quad(1.0e-7f, DC_PVR_DEPTH_GREATER_EQUAL, DC_PVR_BLEND_ZERO, DC_PVR_BLEND_ONE);
	__asm__ volatile("" ::: "memory");
}

static __attribute__((noinline)) void n136_quad_visible(void)
{
	n136_quad(100.0f, DC_PVR_DEPTH_ALWAYS, DC_PVR_BLEND_ZERO, DC_PVR_BLEND_ONE);
	__asm__ volatile("" ::: "memory");
}
#endif
#undef N132_DROPPING
#define N132_DROPPING 1 /* (every draw by validate: no fast path skips the probe) */
#endif
#endif
#ifndef N132_DROPPING
#define N132_DROPPING 0
#endif

#ifdef HALO_DC_PACING_HOLD
/* port: (phase N132B, build.py --pacing-hold; an internal note sections 4 and 6) at 1 view the display holds
the game at 30 in place of the CPU's sleep. KOS flips at the first vertical blank after a render ends (pvr_irq.c's
pvr_vblank_handler, wrapped by the link); here a flip comes no sooner than two blanks after the last, and the CPU is paced by
its wait for the TA (scene_begin), which a render starts only after the last flip. The game's throttle waits for no blank
before present (main.c, dc_pvr_pacing_hold). Only while the last frame was one scene (1 view and the menus): split screen's
frames are three blanks and more, which the hold would only delay */
void __real_pvr_vblank_handler(uint32_t code, void *data);
volatile int dc_pvr_pacing_hold;
static unsigned long hold_blanks, hold_last_flip;

void __wrap_pvr_vblank_handler(uint32_t code, void *data)
{
	size_t flips = pvr_state.frame_count;

	hold_blanks++;
	/* (a finished render waits for its blank: KOS starts no render while one waits to be shown, so nothing else
	is held) */
	if (dc_pvr_pacing_hold && pvr_state.render_completed && hold_blanks - hold_last_flip < 2)
	{
		pvr_state.vbl_count++;
		return;
	}
	__real_pvr_vblank_handler(code, data);
	if (pvr_state.frame_count != flips)
		hold_last_flip = hold_blanks;
}
#endif

/* (in the ASIC's interrupt) a list ended (data: its index in
ta.list_done): the TA's use so far, then KOS's handler, which starts the
render once every list has; or, in a frame the TA ran out of room for
(an error event, still pending or seen, or its buffer at its end), none
of it: the frame is dropped at its last list's end */
static void ta_list_done(uint32_t code, void *data)
{
	const asic_evt_handler_entry_t *chained = &ta.list_done[(uintptr_t)data];
	unsigned long room = PVR_GET(PVR_TA_VERTBUF_END) - PVR_GET(PVR_TA_VERTBUF_START);
	unsigned long parameters = PVR_GET(PVR_TA_VERTBUF_POS) - PVR_GET(PVR_TA_VERTBUF_START);
	unsigned long pointers = (PVR_GET(PVR_TA_OPB_POS) << 2) - PVR_GET(PVR_TA_OPB_INIT);

	if (parameters > ta.parameters && parameters < 0x800000)
		ta.parameters = parameters;
	if (pointers > ta.pointers && pointers < 0x800000)
		ta.pointers = pointers;
	{
		uint32_t pending = *(volatile uint32_t *)ASIC_ACK_C;

		if ((pending & TA_ERROR_PARAMETERS) || (parameters < 0x800000 && parameters + 64 >= room))
			ta.overflowed |= TA_OVERFLOW_PARAMETERS;
	}
	ta.lists_done |= 1u << (uintptr_t)data;
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	/* (no render running: KOS may start the next at this list's end) */
	if (!pvr_state.render_busy)
		render_format();
#endif
#ifdef FLICKER_FILTER
	if (!pvr_state.render_busy)
		render_scaler();
#endif
#ifdef HALO_DC_PROBE_N132
	if (ta.lists_done == TA_LISTS_ALL)
		n132_event(N132_LISTS_DONE, 0, 0);
#endif
	if (!ta.overflowed)
	{
		if (ta.lists_done == TA_LISTS_ALL)
			ta.lists_done = 0;
		if (chained->hdl)
			chained->hdl(code, chained->data);
		else
			pvr_int_handler(code, NULL);
		return;
	}
	if (ta.lists_done != TA_LISTS_ALL)
		return;
	ta_frame_drop();
	ta.lists_done = 0;
	ta.overflowed = 0;
}

#ifdef HALO_DC_WL_OPB_EVENTS
/* DIAGNOSTIC (phase WL, build.py --wl-opb-events): the first object pointer
events' registers, kept in the interrupt and told with the TA record: the
OPB area's start, overflow start, end and the TA's next block, the vertex
buffer's start and position, and KOS's TA buffer */
static struct
{
	uint32_t start, init, end, position, vertex_start, vertex_position;
	unsigned long frame;
	int target;
} opb_events[24];
static unsigned long opb_events_kept;
#endif

static void ta_error(uint32_t code, void *data)
{
	(void)data;
#ifdef HALO_DC_WL_OPB_EVENTS
	if ((code & 0xff) == 3 && opb_events_kept < 24)
	{
		opb_events[opb_events_kept].start = PVR_GET(PVR_TA_OPB_START);
		opb_events[opb_events_kept].init = PVR_GET(PVR_TA_OPB_INIT);
		opb_events[opb_events_kept].end = PVR_GET(PVR_TA_OPB_END);
		opb_events[opb_events_kept].position = PVR_GET(PVR_TA_OPB_POS) << 2;
		opb_events[opb_events_kept].vertex_start = PVR_GET(PVR_TA_VERTBUF_START);
		opb_events[opb_events_kept].vertex_position = PVR_GET(PVR_TA_VERTBUF_POS);
		opb_events[opb_events_kept].frame = pvr.frames;
		opb_events[opb_events_kept].target = pvr_state.ta_target;
		opb_events_kept++;
	}
#endif
	if ((code & 0xff) < TA_ERRORS)
		ta.errors[code & 0xff]++;
	if ((1u << (code & 0xff)) & TA_ERROR_PARAMETERS)
		ta.overflowed |= TA_OVERFLOW_PARAMETERS;
	ta.error_frame = pvr.frames;
}

static void ta_record_install(void)
{
	static const uint16_t done[DC_PVR_LIST_COUNT] = { ASIC_EVT_PVR_OPAQUEDONE, ASIC_EVT_PVR_PTDONE,
		ASIC_EVT_PVR_TRANSDONE };
	int list, error;

	for (list = 0; list < DC_PVR_LIST_COUNT; list++)
		ta.list_done[list] = asic_evt_set_handler(done[list], ta_list_done, (void *)(uintptr_t)list);
	for (error = 0; error < TA_ERRORS; error++)
	{
		asic_evt_set_handler(ASIC_EVT_PVR_ISP_OUTOFMEM + error, ta_error, NULL);
		asic_evt_enable(ASIC_EVT_PVR_ISP_OUTOFMEM + error, ASIC_IRQ_DEFAULT);
	}
}

/* the record, said in lines the screen log's 53 columns hold (why: its
last line, which dc_screen_log.c draws at once for a stall) */
static int ta_record_text(char *text, size_t size, const char *why);

static void ta_record_tell(const char *why)
{
	/* port: one printf, not eleven: over dcload-ip every printf is a round trip to the Mac (about 40 ms), so the eleven lines
	of the 600-frame TA record were a ~0.5 s stall in every --dcload-console run, at frames 660, 1260, 1860 ... (the A/B
	windows' slow stretch, 2026-11-05). The same text, one write */
	char text[768];

	ta_record_text(text, sizeof(text), why);
	fputs(text, stdout);
}

/* the TA's record as text (ta_record_tell's; phase WL's hotkey writes it beside each frame) */
static int ta_record_text(char *text, size_t size, const char *why)
{
	int length;

	length = snprintf(text, size, "halo: TA parameters %lu/%lu KB (est. %lu)\n", ta.parameters / 1024,
		(unsigned long)(PVR_GET(PVR_TA_VERTBUF_END) - PVR_GET(PVR_TA_VERTBUF_START)) / 1024, ta.estimate / 1024);
	length += snprintf(text + length, size - length, "halo: TA worst %lu KB (est. %lu)\n", ta.parameters_worst / 1024,
		ta.estimate_worst / 1024);
	length += snprintf(text + length, size - length, "halo: TA pointers' overflow %lu/%lu KB, worst %lu\n",
		ta.pointers / 1024, (unsigned long)(PVR_GET(PVR_TA_OPB_END) - PVR_GET(PVR_TA_OPB_INIT)) / 1024,
		ta.pointers_worst / 1024);
	length += snprintf(text + length, size - length, "halo: PVR errors isp %lu strip %lu param %lu opb %lu\n",
		ta.errors[0], ta.errors[1], ta.errors[2], ta.errors[3]);
	length += snprintf(text + length, size - length, "halo: PVR errors input %lu fifo %lu, last frame %lu\n",
		ta.errors[4], ta.errors[5], ta.error_frame);
	length += snprintf(text + length, size - length, "halo: render last %lu ms, worst %lu ms\n", ta.render_us / 1000,
		ta.render_worst_us / 1000);
	length += snprintf(text + length, size - length, "halo: TA scale %lu%%, dropped %lu (last %lu)\n",
		ta.scale * 100 / 256, ta.dropped, ta.dropped_frame);
	/* (KOS's: the TA's frame not yet rendered, a render running, one done
	and not yet shown, and the lists that have ended against those it
	waits for) */
	length += snprintf(text + length, size - length, "halo: KOS ta %d render %d done %d lists %lx/%lx\n",
		pvr_state.ta_busy, pvr_state.render_busy, pvr_state.render_completed, (unsigned long)pvr_state.lists_transferred,
		(unsigned long)pvr_state.lists_enabled);
	length += snprintf(text + length, size - length, "halo: KOS ready waits given up %lu\n", ta.timeouts);
	length += snprintf(text + length, size - length, "halo: %s at frame %lu\n", why, pvr.frames);
	return length;
}
#ifdef HALO_DC_WL_OPB_EVENTS
static void opb_events_tell(void)
{
	unsigned long k;

	for (k = 0; k < opb_events_kept; k++)
		printf("wl: opb event frame %lu buffer %d: start %06lx init %06lx end %06lx next %06lx; vertices %06lx at %06lx\n",
			opb_events[k].frame, opb_events[k].target, (unsigned long)opb_events[k].start,
			(unsigned long)opb_events[k].init, (unsigned long)opb_events[k].end, (unsigned long)opb_events[k].position,
			(unsigned long)opb_events[k].vertex_start, (unsigned long)opb_events[k].vertex_position);
}
#endif

#ifdef HALO_DC_PERF_HEADLESS
/* port: a --perf-headless build's TA record, told once when the bench is done (dc_stub.c: halo_dc_dcload_finish), after the
last measured frame, in place of the one every 600 frames */
void halo_dc_pvr_record_final(void)
{
#ifdef HALO_DC_WL_OPB_EVENTS
	opb_events_tell();
#endif
	ta_record_tell("TA record (the end)");
#ifdef HALO_DC_LISTS_BUFFERED
	ab_tell();
#ifdef HALO_DC_PROBE_AB_DMA
	printf("halo: PVR: DMA chunks refused by KOS %lu, given up %lu\n", ab_dma_refused, ab_dma_lost);
#endif
#endif
}
#endif

#if defined(HALO_DC_CULL_SMALL) || defined(HALO_DC_WL_CHECK)
/* port: (phase WL, build.py --cull-small AREA) the PVR's "cull if small" for
the polygons that cull nothing (two-sided: the transparent and effect paths).
A triangle whose screen area is under FPU_CULL_VAL is not drawn. With culling
off, the console's PVR draws a sliver or zero-area triangle (corners apart in
the strip but at one place on the screen, or nearly in a line) as rows of its
first corner's colour run on to an edge: the white and coloured lines on the
energy shaders (the power-ups, Covenant shields, the shield's hit), which
Flycast (no FPU_CULL_VAL; mode 1 its "none") never draws. The opaque paths'
clockwise and counter-clockwise modes cull such triangles by the same value */
#define PVR_FPU_CULL_VAL_REGISTER (*(volatile float *)0xa05f8078)

static __attribute__((cold)) void cull_small_initialize(void)
{
	float was = PVR_FPU_CULL_VAL_REGISTER;

#ifdef HALO_DC_CULL_SMALL
	/* (a negative AREA: the value the boot left, 1 on the console and in
	Flycast, as the one-sided polygons have always had it) */
	if (HALO_DC_CULL_SMALL >= 0.0f)
		PVR_FPU_CULL_VAL_REGISTER = HALO_DC_CULL_SMALL;
#endif
	printf("halo: PVR: FPU_CULL_VAL %g (was %g), two-sided polygons cull if small\n",
		(double)PVR_FPU_CULL_VAL_REGISTER, (double)was);
}
#endif

#ifdef HALO_DC_WL_CHECK
/* DIAGNOSTIC (phase WL, build.py --wl-check FRAME): from frame FRAME, windows
of WL_WINDOW frames, each with its FPU_CULL_VAL (the first and last as the
build has it), and at each window's end the frame the display shows written
to /pc/wl-N.raw (640x480 RGB565, dcload's /pc: the program's folder on the
Mac) with "wl: window N ..." said; then "wl: done" and the run ends. The
console's own pictures of a frozen scene, a cull value each */
#define WL_WINDOW 45
static const float wl_values[] = { -1.0f, 0.0f, 0.001f, 0.01f, 0.1f, 1.0f, -1.0f };
#define WL_WINDOWS ((int)(sizeof(wl_values) / sizeof(wl_values[0])))
#ifdef HALO_DC_DCLOAD_CONSOLE
extern volatile int halo_dc_dcload_done_request; /* dc_dcload_guard.c */
#endif

static void wl_dump_path(const char *path, int window);

static void wl_dump(int window)
{
	char path[64];

	snprintf(path, sizeof(path), "/pc/wl-%d.raw", window);
	wl_dump_path(path, window);
}

#ifdef HALO_DC_WL_TOUR
static void wl_dump_named(int stop, int side)
{
	char path[64];

	snprintf(path, sizeof(path), "/pc/wl-%02d-%d.raw", stop, side);
	wl_dump_path(path, stop * 2 + side);
}
#endif

static void wl_dump_path(const char *path, int window)
{
	static uint16_t rows[16 * 640];
	uint32_t address = PVR_GET(PVR_FB_ADDR) & 0x7fffff;
	const uint16_t *frame = (const uint16_t *)(0xa5000000 + address);
	FILE *file;
	int row;

	file = fopen(path, "wb");
	if (!file)
	{
		printf("wl: window %d: no %s\n", window, path);
		return;
	}
	for (row = 0; row < 480; row += 16)
	{
		memcpy(rows, frame + row * 640, sizeof(rows));
		fwrite(rows, 1, sizeof(rows), file);
	}
	fclose(file);
	printf("wl: window %d written %s (frame at 0x%06lx, FB_R_CTRL 0x%08lx, FB_R_SIZE 0x%08lx)\n", window, path,
		(unsigned long)address, (unsigned long)PVR_GET(PVR_FB_CFG_1), (unsigned long)PVR_GET(PVR_FB_SIZE));
}

#ifdef HALO_DC_WL_TOUR
/* (build.py --wl-tour STOPS: with --test-powerups, a walk about the row of
powerups, a stop each 60 frames from frame 240, by the frames presented: in each stop the two-sided
polygons' cull value 0 (today's picture: nothing culled) and then 1, and
each one's frame written, /pc/wl-S-0.raw and wl-S-1.raw) */
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */

static void wl_tour_frame(void)
{
	static unsigned long last;
	static float build_value = -1.0f;
	unsigned long frame = halo_dc_frames_presented;
	long at = (long)frame - 240;
	int stop, offset;

	if (at < 0 || frame == last)
		return;
	last = frame;
	if (build_value < 0.0f)
		build_value = PVR_FPU_CULL_VAL_REGISTER;
	stop = (int)(at / 60);
	offset = (int)(at % 60);
	if (stop >= HALO_DC_WL_TOUR)
	{
		if (stop == HALO_DC_WL_TOUR && offset == 0)
		{
			PVR_FPU_CULL_VAL_REGISTER = build_value;
			printf("wl: done\n");
#ifdef HALO_DC_DCLOAD_CONSOLE
			halo_dc_dcload_done_request = 1;
#endif
		}
		return;
	}
	if (offset == 20)
		PVR_FPU_CULL_VAL_REGISTER = 0.0f;
	else if (offset == 30)
		wl_dump_named(stop, 0);
	else if (offset == 31)
		PVR_FPU_CULL_VAL_REGISTER = 1.0f;
	else if (offset == 37)
		wl_dump_named(stop, 1);
}
#endif

#ifdef HALO_DC_WL_EVERY
/* (build.py --wl-every N,COUNT: from frame 300, every N frames presented,
the frame written as /pc/wl-FRAME.raw, COUNT of them, nothing else changed;
then the run ends: a long scene's own pictures) */
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
static const unsigned long wl_every[] = { HALO_DC_WL_EVERY };

static void wl_every_frame(void)
{
	static unsigned long last, written;
	unsigned long frame = halo_dc_frames_presented;
	char path[64];

	if (frame == last || frame < 300 || (frame - 300) % wl_every[0])
		return;
	last = frame;
	if (written == wl_every[1])
	{
		printf("wl: done\n");
#ifdef HALO_DC_DCLOAD_CONSOLE
		halo_dc_dcload_done_request = 1;
#endif
		written++;
		return;
	}
	if (written > wl_every[1])
		return;
	snprintf(path, sizeof(path), "/pc/wl-%05lu.raw", frame);
	wl_dump_path(path, (int)written++);
}
#endif

#ifdef HALO_DC_WL_HOTKEY
/* (build.py --wl-hotkey: a playtest program's, played by hand. Both
triggers held and the D-pad's down: the frame shown written to
/pc/wl-hk-N-cullV.raw; both triggers and the D-pad's up: the two-sided
polygons' cull value flipped between 0 (today's picture) and 1 (the fix);
any controller. It starts at 0) */
#include "dc_maple.h"

static void wl_tiles_dump(unsigned long written);

static void wl_hotkey_frame(void)
{
	static unsigned long held_before, written;
	static int begun;
	unsigned long pressed = 0;
	int port;

	if (!begun)
	{
		begun = 1;
		PVR_FPU_CULL_VAL_REGISTER = 0.0f;
	}
	for (port = 0; port < 4; port++)
	{
		struct halo_dc_pad pad;

		if (halo_dc_pad_read(port, &pad) && pad.left_trigger > 200 && pad.right_trigger > 200)
			pressed |= pad.buttons & (HALO_DC_PAD_UP | HALO_DC_PAD_DOWN | HALO_DC_PAD_LEFT);
	}
	if ((pressed & HALO_DC_PAD_DOWN) && !(held_before & HALO_DC_PAD_DOWN))
	{
		char path[64];

		snprintf(path, sizeof(path), "/pc/wl-hk-%02lu-cull%d-flicker%d.raw", written,
			PVR_FPU_CULL_VAL_REGISTER > 0.5f ? 1 : 0, flicker_mode);
		wl_dump_path(path, (int)written);
		{
			/* (the TA's record beside it: its worst use, its error events, KOS's waits given up) */
			static char text[1024];
			FILE *file;

			snprintf(path, sizeof(path), "/pc/wl-hk-%02lu.txt", written);
			ta_record_text(text, sizeof(text), "hotkey");
			if ((file = fopen(path, "w")) != NULL)
			{
				fputs(text, file);
				fclose(file);
			}
		}
		wl_tiles_dump(written);
		written++;
	}
	if ((pressed & HALO_DC_PAD_LEFT) && !(held_before & HALO_DC_PAD_LEFT))
	{
		/* (both triggers and the D-pad's left: the flicker filter's mode cycled, 0 as KOS sets it, 1 whole-screen
		renders only, 2 off; its next render takes it) */
		flicker_mode = (flicker_mode + 1) % 3;
		printf("wl: flicker filter mode %d (KOS's SCALER_CFG 0x%05lx)\n", flicker_mode,
			(unsigned long)flicker_scaler_kos);
	}
	if ((pressed & HALO_DC_PAD_UP) && !(held_before & HALO_DC_PAD_UP))
		PVR_FPU_CULL_VAL_REGISTER = PVR_FPU_CULL_VAL_REGISTER > 0.5f ? 0.0f : 1.0f;
	held_before = pressed;
}
#endif

static void wl_frame(unsigned long frame)
{
#ifdef HALO_DC_WL_HOTKEY
	(void)frame;
	wl_hotkey_frame();
	return;
#endif
#ifdef HALO_DC_WL_EVERY
	(void)frame;
	wl_every_frame();
	return;
#endif
#ifdef HALO_DC_WL_TOUR
	(void)frame;
	wl_tour_frame();
	return;
#endif
	static float build_value;
	static int begun;
	long at = (long)frame - HALO_DC_WL_CHECK;
	int window;

	if (at < 0)
		return;
	if (!begun)
	{
		begun = 1;
		build_value = PVR_FPU_CULL_VAL_REGISTER;
	}
	window = (int)(at / WL_WINDOW);
	if (window > WL_WINDOWS)
		return;
	if (at % WL_WINDOW == 0 && window > 0)
	{
		wl_dump(window - 1);
		printf("wl: window %d cull %g ended at frame %lu\n", window - 1,
			(double)(wl_values[window - 1] < 0.0f ? build_value : wl_values[window - 1]), frame);
	}
	if (window == WL_WINDOWS)
	{
		PVR_FPU_CULL_VAL_REGISTER = build_value;
		printf("wl: done\n");
#ifdef HALO_DC_DCLOAD_CONSOLE
		halo_dc_dcload_done_request = 1;
#endif
		return;
	}
	if (at % WL_WINDOW == 0)
		PVR_FPU_CULL_VAL_REGISTER = wl_values[window] < 0.0f ? build_value : wl_values[window];
}
#endif

#if (defined(HALO_DC_COMPOSITE_TILE_SLOT) || defined(HALO_DC_COMPOSITE_TILE_SLOT_AB) || \
	defined(HALO_DC_COMPOSITE_TILE_SLOT_CHECK)) && (defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB))
#define TILE_ROOM_BUILT 1
static void tile_room_initialize(void); /* (C1, below) */
#endif

__attribute__((cold)) void dc_pvr_initialize(void)
{
	pvr_init_params_t parameters;

	if (pvr.initialized)
		return;
	memset(&parameters, 0, sizeof(parameters));
	parameters.opb_sizes[0] = PVR_BINSIZE_16; /* opaque */
	parameters.opb_sizes[1] = PVR_BINSIZE_0;
#ifdef HALO_DC_WL_OPB_TRANSLUCENT
	/* DIAGNOSTIC (phase WL, build.py --wl-opb OVERFLOW,BIN): the translucent
	list's object pointer blocks a tile, in words (8, 16 or 32) */
	parameters.opb_sizes[2] = HALO_DC_WL_OPB_TRANSLUCENT == 8 ? PVR_BINSIZE_8 :
		HALO_DC_WL_OPB_TRANSLUCENT == 32 ? PVR_BINSIZE_32 : PVR_BINSIZE_16;
#else
	parameters.opb_sizes[2] = PVR_BINSIZE_16; /* translucent */
#endif
	parameters.opb_sizes[3] = PVR_BINSIZE_0;
	parameters.opb_sizes[4] = PVR_BINSIZE_16; /* punch-through */
	/* the TA's vertex buffer, in video memory (two: one the TA writes, one
	the PVR renders) */
	/* TA_VERTEX_BUFFER: what a frame's TA parameters must fit (validate):
	every console the same, so Flycast's 32 MB mode shows what a stock console
	will. Blood Gulch's frames want up to about 570 KB; 512 KB overflowed on
	hardware (Flycast doesn't hold a frame to it), and so did 768 KB when a
	frame was budgeted by the bytes sent: a seated player's view of the map
	sent 760 KB, which the TA writes as about 820 (strip_parameters; the
	log, 2026-10-19, "The Warthog's PVR stall"). Two of them, in video
	memory, less the textures' share (an internal note) */
	parameters.vertex_buf_size = TA_VERTEX_BUFFER;
	/* (no vertex DMA of KOS's: every list is open to the store queues, and
	the buffered ones are sent by this file's DMA, list_send) */
	/* (less the lists' ends and slack: validate's budget) */
	pvr.ta_budget = parameters.vertex_buf_size - TA_BUDGET_MARGIN;
	parameters.dma_enabled = 0;
	parameters.autosort_disabled = 1;
#ifdef HALO_DC_WL_OPB_OVERFLOW
	parameters.opb_overflow_count = HALO_DC_WL_OPB_OVERFLOW;
#else
	parameters.opb_overflow_count = POINTER_OVERFLOW_COUNT;
#endif
	{
		void halo_dc_boot_stage(int red, int green, int blue, const char *name); /* dc_main.c */

		void halo_dc_screen_log_pvr_started(void); /* dc_screen_log.c */

		halo_dc_boot_stage(0, 0, 255, "the PVR");
		halo_dc_screen_log_pvr_started();
	}
#ifdef HALO_DC_WL_POISON
	/* DIAGNOSTIC (phase WL, build.py --wl-poison): video memory and the palette RAM filled with magenta before the PVR
	starts, as a disc boot leaves them full of the BIOS's leftovers where a program sent over dcload finds the last
	program's (often this game's own textures at the same addresses): a texel or palette entry drawn before the port
	writes it shows magenta */
	{
		volatile uint32_t *video = (volatile uint32_t *)0xa5000000;
		volatile uint32_t *palette = (volatile uint32_t *)0xa05f9000;
		unsigned long index;

		for (index = 0; index < 8 * 1024 * 1024 / 4; index++)
			video[index] = 0xf81ff81fUL;
		for (index = 0; index < 1024; index++)
			palette[index] = 0xffff00ffUL;
		printf("halo: PVR: video memory and palette RAM filled with magenta (--wl-poison)\n");
	}
#endif
	pvr_init(&parameters);
#ifdef TILE_ROOM_BUILT
	tile_room_initialize();
#endif
#ifdef FLICKER_FILTER
	flicker_scaler_kos = PVR_GET(PVR_SCALER_CFG);
	printf("halo: PVR: flicker filter %s (SCALER_CFG 0x%05lx, cable %d)\n",
		(flicker_scaler_kos & 0xffffu) == 0x400u ? "off (VGA or progressive)" :
		flicker_mode == 0 ? "as KOS sets it" : flicker_mode == 1 ? "on for whole-screen renders only" : "off",
		(unsigned long)flicker_scaler_kos, vid_mode->cable_type);
	render_scaler();
#endif
#if defined(HALO_DC_CULL_SMALL) || defined(HALO_DC_WL_CHECK)
	cull_small_initialize();
#endif
	pvr.pclip_x = pvr_state.pclip_x;
	pvr.pclip_y = pvr_state.pclip_y;
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	render_format_screen = PVR_GET(PVR_FB_CFG_2);
#endif
	/* (a view's render isn't shown: views, below) */
	asic_evt_set_handler(ASIC_EVT_PVR_RENDERDONE_TSP, render_done, NULL);
	ta_record_install();
#ifdef HALO_DC_PROBE_N132
	n132_install();
#endif
#if defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N136)
	n136_install();
#endif
	/* (from the heap: the image's .bss ends where the game's fixed regions
	begin, halo_port_capacity.h) */
	pvr.buffer = memalign(32, BUFFER_SIZE);
	if (!pvr.buffer)
	{
		printf("halo: stop: no memory for the PVR's %lu KB vertex buffer\n", (unsigned long)BUFFER_SIZE / 1024);
		abort();
	}
	pvr.base = pvr.buffer;
	pvr.limit = BUFFER_SIZE;
	sem_init(&pvr.sent, 0);
	{
		int list;

		for (list = 0; list < DC_PVR_LIST_COUNT; list++)
		{
			pvr_poly_hdr_t *blank = (pvr_poly_hdr_t *)list_ends[list];

			memset(list_ends[list], 0, sizeof(list_ends[list]));
			/* (pvr_blank_polyhdr_buf's) */
			blank->cmd = ((uint32_t)lists[list] << 24) | 0x80840012;
		}
		dcache_wback_range((uintptr_t)list_ends, sizeof(list_ends));
	}
	pvr_set_bg_color(0.0f, 0.0f, 0.0f);
	pvr.alpha_reference = 128;
	pvr.view_x1 = SCREEN_WIDTH;
	pvr.view_y1 = SCREEN_HEIGHT;
	pvr.view = -1;
	pvr.initialized = 1;
	printf("halo: PVR: %lu KB of video memory for textures\n", (unsigned long)pvr_mem_available() / 1024);
}

#ifdef HALO_DC_SQ_HOLD
/* (the store queues' hold, dc_pvr_sq_hold: its depth, a hold within a hold
the outer's) */
static int sq_held;

/* (a wait, a thread switch, never made with the store queues held: given
up for it and taken again after) */
#define SQ_HELD_WAIT_BEGIN() int sq_was_held = sq_held; if (sq_was_held) { sq_held = 0; sq_unlock(); }
#define SQ_HELD_WAIT_END() do { if (sq_was_held) { sq_lock((void *)PVR_TA_INPUT); sq_held = sq_was_held; } } while (0)
#else
#define SQ_HELD_WAIT_BEGIN() do { } while (0)
#define SQ_HELD_WAIT_END() do { } while (0)
#endif

/* the last frame's lists all sent (dc_pvr_present's DMA): before anything
else goes to the TA or uses the DMA, or the buffer is written again */
void dc_pvr_dma_wait(void)
{
	int line;

	if (!pvr.sending)
		return;
	/* (a wait of the present line, wherever in the frame it comes) */
	line = dc_bench_line_enter(DC_BENCH_LINE_PRESENT);
	dc_bench_begin(DC_BENCH_PVR_WAIT);
#ifdef HALO_DC_PROBE_N133
	n132_event(N133_DMA_WAIT_B, pvr.view & 0xff, 0);
#endif
	{
		SQ_HELD_WAIT_BEGIN();
		sem_wait(&pvr.sent);
		SQ_HELD_WAIT_END();
	}
#ifdef HALO_DC_PROBE_N133
	n132_event(N133_DMA_WAIT_E, pvr.view & 0xff, 0);
#endif
	dc_bench_end(DC_BENCH_PVR_WAIT);
	dc_bench_line_leave(line);
	pvr.sending = 0;
}

/* The frame begun at its first draw: the TA ready (the last frame's lists
taken) and the direct list open. The store queues
are locked only while a draw writes to them (direct_begin): the sound
thread loads its rings through them (spu_memload_sq) */
/* Each view renders its own tiles (phase N1, an internal note;
the console, disc 46: the render at 4 views 79 -> 31 ms). The region array
of the TA buffer a scene fills lists only the tiles its rectangle covers,
so a view's render walks its own tiles, not the screen's 300: the tiles of
the other views (their background, and this view's triangles that spill
over its edges, which the pixel clip then throws away) are not rendered.
One scene (one view, or no views) has the whole screen's. Each entry as
KOS's pvr_init_tile_matrix makes it (the TA's object pointer blocks are
where they were). The buffer's last render ended before its TA could take
this scene (pvr_wait_ready), so its array is free to rewrite */
static struct
{
	short x0, y0, x1, y1;
} view_tiles_written[2] = { { 0, 0, 640 / 32 - 1, 480 / 32 - 1 }, { 0, 0, 640 / 32 - 1, 480 / 32 - 1 } };

#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
/* port: (phase N87, build.py --view-tiles-kept; tier 1, the same arrays) the
two TA buffers take a frame's scenes in turn, so at 4 views each one takes
two views' rectangles by turns (views 0 and 2, or 1 and 3) and the array
above was written again at every scene: 80 tiles of 6 uncached words, 480
writes to the PVR's RAM a view (the timing model: about 31,000 cycles a
view, 0.62 ms a frame at 4 views). Each buffer keeps two arrays in its own
tile matrix's room (KOS sized it for the whole screen's 300 tiles): slot 0
at KOS's address, slot 1 from half way, each with its rectangle; a scene
takes the slot that holds its rectangle and points the buffer's tile
matrix at it (KOS's render sets ISP_TILEMAT_ADDR from it), and writes one
only when neither holds it. A rectangle of more than half the screen's
tiles takes slot 0, whose array then reaches into slot 1's room. 1 and 2
views keep their one rectangle a buffer, as before. */
#ifdef HALO_DC_VIEW_TILES_KEPT_AB
#define VIEW_TILES_KEPT (DC_AB3(DC_AB3_VIEW_TILES_KEPT) != 0)
#else
#define VIEW_TILES_KEPT 1
#endif
static struct
{
	uint32_t base;                    /* KOS's tile matrix (slot 0); 0 until first seen */
	uint32_t slot1;                   /* slot 1's tile matrix (its init tile) */
	short x0[2], y0[2], x1[2], y1[2]; /* each slot's rectangle; x0 < 0 for none */
	unsigned char slot1_ready;        /* slot 1's header and init tile written */
	unsigned char last;               /* the slot used last (the other is replaced) */
} view_tiles_kept[2];
#endif

#ifdef TILE_ROOM_BUILT
/* port: (phase WPB's C1, build.py --composite-tile-slot; the project plan D199; N108's C1) D48's composite renders a texture
scene of its own between frames, so a frame has 4 + 1 scenes at 4 views (5 + ... at 3, 3 at 2, 2 at 1) when a
composite is due, and the two TA buffers take the scenes in turn: every such frame flips which views each buffer
takes, and the composite's own rectangle takes one of D81's two slots. So at 4 views D81's kept arrays missed every
view on Damnation (its waterfall), 480 uncached writes a view (N108: 0.67 model ms a frame), and on any map where a
composite is drawn (the teleporter cone's dust; the shield's band, WPB's B). Each buffer now keeps five arrays: D81's
two in KOS's room, two more for views and two for texture scenes in a room of TILE_ROOM bytes at the end of the
buffer's TA vertex buffer (the TA's end moved down by it, the TA budget with it: 10 KB of 768, as the menu's
supersampled matrix takes its 16 KB, layout_switch). Each buffer then holds every view's rectangle whichever turn it
takes (4 x 80 tiles at 4 views; 160, 80 and 80 at 3; 160 and 160 at 2) and the composite's, kept apart: no view's
array is written after the first frames, at any view count. Cut tier 1: the same arrays (--composite-tile-slot-check
reads each kept array back against what it would be written as) */
#if defined(HALO_DC_COMPOSITE_TILE_SLOT_AB)
#define COMPOSITE_TILE_SLOT (DC_AB5(DC_AB5_COMPOSITE_TILE_SLOT) != 0)
#elif defined(HALO_DC_COMPOSITE_TILE_SLOT) && defined(HALO_DC_PROBE_N121_AB)
/* (PROBE, phase N121: D81's two slots in the windows that name it) */
#define COMPOSITE_TILE_SLOT (DC_AB3(DC_AB3_N121_C1_OFF) == 0)
#elif defined(HALO_DC_COMPOSITE_TILE_SLOT)
#define COMPOSITE_TILE_SLOT 1
#else
/* (--composite-tile-slot-check alone: D81's two slots, counted) */
#define COMPOSITE_TILE_SLOT 0
#endif
/* (the room at each TA vertex buffer's end: a gap for the background polygon KOS writes after the TA's last
parameter (pvr_begin_queued_render), then the slots, each an 18-word header of zeros, KOS's init tile and its
entries) */
#define TILE_ROOM (10 * 1024)
#define TILE_ROOM_GAP 128
#define TILE_ROOM_SLOTS 4
/* (each room slot's capacity in tiles: two for views, two for texture scenes: a composite column is 128 wide and at
most 3 x 128 high, 4 x 12 tiles) */
static const short tile_room_capacity[TILE_ROOM_SLOTS] = { 160, 80, 48, 48 };
static const unsigned char tile_room_texture[TILE_ROOM_SLOTS] = { 0, 0, 1, 1 };
static struct
{
	uint32_t matrix[TILE_ROOM_SLOTS];  /* each room slot's tile matrix (its init tile) */
	short x0[TILE_ROOM_SLOTS], y0[TILE_ROOM_SLOTS], x1[TILE_ROOM_SLOTS], y1[TILE_ROOM_SLOTS]; /* x0 < 0 for none */
	unsigned char ready[TILE_ROOM_SLOTS]; /* its header and init tile written */
	unsigned long used[2 + TILE_ROOM_SLOTS]; /* the scene each slot (D81's two, then the room's) was last taken by */
} tile_room[2];
static unsigned long tile_room_scene;
#ifdef HALO_DC_COMPOSITE_TILE_SLOT_CHECK
/* (--composite-tile-slot-check: each kept array read back against what it would be written as, and the writes
counted, both sides) */
static struct
{
	unsigned long scenes, hits, misses, words, checked, wrong;
} tile_check;
#endif

/* (dc_pvr_initialize, after KOS's pvr_init: the room taken from the end of each TA vertex buffer, the TA told) */
static void tile_room_initialize(void)
{
	int which, slot;

	for (which = 0; which < 2; which++)
	{
		volatile pvr_ta_buffers_t *buffer = pvr_state.ta_buffers + which;
		uint32_t at = buffer->vertex + buffer->vertex_size - TILE_ROOM + TILE_ROOM_GAP;

		buffer->vertex_size -= TILE_ROOM;
		for (slot = 0; slot < TILE_ROOM_SLOTS; slot++)
		{
			tile_room[which].matrix[slot] = at + 18 * 4;
			tile_room[which].x0[slot] = -1;
			at += 4 * (18 + 6 + 6 * (uint32_t)tile_room_capacity[slot]);
		}
		if (at > buffer->vertex + buffer->vertex_size + TILE_ROOM)
		{
			printf("halo: stop: the kept tile arrays' room is %lu bytes short\n",
				(unsigned long)(at - (buffer->vertex + buffer->vertex_size + TILE_ROOM)));
			abort();
		}
	}
	pvr.ta_budget -= TILE_ROOM;
	/* (the TA, its registers set by pvr_init for the buffer it takes first: given them again) */
	PVR_SET(PVR_RESET, PVR_RESET_TA);
	PVR_SET(PVR_RESET, PVR_RESET_NONE);
	pvr_sync_reg_buffer();
	printf("halo: PVR: the kept tile arrays' room: %u bytes a TA buffer (C1)\n", (unsigned)TILE_ROOM);
}

/* port (phase PF, 2026-11-23: the 282 playtest's freeze on every second game after a boot, 2 views and more): the room
lies in each TA vertex buffer's last 10 KB, inside the menu's TA room (ROOM_BASE to ROOM_END, below), whose textures
write over it while the menu is up. A slot kept from the last game (its header written, its rectangle the same views')
was taken again as it stood: the PVR read the menu's texels as its tile array and its render never ended (console
only: Flycast renders through it; dcload, disc 280: "KOS ta 1 render 1 done 0", every frame given up after 100 ms).
So at each switch of the menu's layout the slots are forgotten, and while the menu's room is in none is taken */
static int tile_room_closed;

static void tile_room_forget(int closed)
{
	int which, slot;

	for (which = 0; which < 2; which++)
	{
		for (slot = 0; slot < TILE_ROOM_SLOTS; slot++)
		{
			tile_room[which].x0[slot] = -1;
			tile_room[which].ready[slot] = 0;
		}
		for (slot = 0; slot < 2 + TILE_ROOM_SLOTS; slot++)
			tile_room[which].used[slot] = 0;
	}
	tile_room_closed = closed;
}

/* (as KOS's pvr_init_tile_matrix: a header of zeros before the matrix, then the init tile) */
static void tile_header(uint32_t matrix)
{
	volatile uint32_t *header = (volatile uint32_t *)(PVR_RAM_BASE + matrix) - 18;
	int word;

	for (word = 0; word < 18; word++)
		header[word] = 0;
	header[18] = 0x10000000UL;
	for (word = 19; word < 24; word++)
		header[word] = 0x80000000UL;
}

#ifdef HALO_DC_TRANSPARENT_COMPOSITE
#define TILE_SCENE_TEXTURE (pvr.texture_target != NULL)
#else
#define TILE_SCENE_TEXTURE 0
#endif

#ifdef HALO_DC_COMPOSITE_TILE_SLOT_CHECK
/* (a kept array, read back, against what view_tiles would write for the rectangle) */
static void tile_check_array(uint32_t matrix, int x0, int y0, int x1, int y1, volatile pvr_ta_buffers_t *buffer)
{
	volatile uint32_t *entry = (volatile uint32_t *)(PVR_RAM_BASE + matrix);
	int x, y, list, wrong = 0;

	if (entry[0] != 0x10000000UL || entry[1] != 0x80000000UL || entry[5] != 0x80000000UL)
		wrong++;
	entry += 6;
	for (x = x0; x <= x1; x++)
	{
		for (y = y0; y <= y1; y++)
		{
			uint32_t tile = (uint32_t)(pvr_state.tw * y + x);
			uint32_t control = ((uint32_t)y << 8) | ((uint32_t)x << 2) | (1UL << 29);

			if (x == x1 && y == y1)
				control |= 0x80000000UL;
			if (entry[0] != control)
				wrong++;
			for (list = 0; list < PVR_OPB_COUNT; list++)
			{
				uint32_t want = (pvr_state.lists_enabled & (1 << list)) ?
					buffer->opb_addresses[list] + (uint32_t)pvr_state.opb_size[list] * tile : 0x80000000UL;

				if (entry[1 + list] != want)
					wrong++;
			}
			entry += 6;
		}
	}
	tile_check.checked++;
	if (wrong)
	{
		if (tile_check.wrong++ < 8)
			printf("halo: PVR: C1 check: a kept array at 0x%06lx for %d,%d-%d,%d has %d words wrong\n",
				(unsigned long)matrix, x0, y0, x1, y1, wrong);
	}
}

/* (every 120 frames: the bench reads the last) */
static void tile_check_report(void)
{
	static unsigned long told;

	if (pvr.frames == told || pvr.frames % 120 != 0)
		return;
	told = pvr.frames;
	printf("halo: PVR: C1 check: frame %lu: %lu scenes, %lu kept arrays used, %lu written (%lu words), %lu read back, "
		"%lu wrong\n", (unsigned long)pvr.frames, tile_check.scenes, tile_check.hits, tile_check.misses,
		tile_check.words, tile_check.checked, tile_check.wrong);
}
#endif
#endif

#ifdef HALO_DC_WL_HOTKEY
/* (phase WL, the hotkey's region arrays: each TA buffer's tile matrix room,
KOS's whole size, as /pc/wl-hk-N-tiles.bin, and what the port thinks they
hold as /pc/wl-hk-N-tiles.txt: a P2 view that never redraws showed whole
tile columns not written, 2026-11-16) */
static void wl_tiles_dump(unsigned long written)
{
	static char text[2048];
	char path[64];
	FILE *file;
	int which, used = 0;

	used += snprintf(text + used, sizeof(text) - (size_t)used,
		"ISP_TILEMAT_ADDR 0x%06lx ISP_VERTBUF_ADDR 0x%06lx TILEMAT_CFG 0x%08lx TA_OPB_START 0x%06lx "
		"ta_target %d tw %d th %d lists_enabled 0x%x SCALER_CFG 0x%05lx cable %d mode flags 0x%x\n",
		(unsigned long)PVR_GET(PVR_ISP_TILEMAT_ADDR), (unsigned long)PVR_GET(PVR_ISP_VERTBUF_ADDR),
		(unsigned long)PVR_GET(PVR_TILEMAT_CFG), (unsigned long)PVR_GET(PVR_TA_OPB_START),
		pvr_state.ta_target, pvr_state.tw, pvr_state.th, (unsigned)pvr_state.lists_enabled,
		(unsigned long)PVR_GET(PVR_SCALER_CFG), vid_mode->cable_type, (unsigned)vid_mode->flags);
	for (which = 0; which < 2; which++)
	{
		volatile pvr_ta_buffers_t *buffer = pvr_state.ta_buffers + which;
		int list;

		used += snprintf(text + used, sizeof(text) - (size_t)used,
			"buffer %d: tile_matrix 0x%06lx size %lu opb", which, (unsigned long)buffer->tile_matrix,
			(unsigned long)buffer->tile_matrix_size);
		for (list = 0; list < PVR_OPB_COUNT; list++)
			used += snprintf(text + used, sizeof(text) - (size_t)used, " 0x%06lx",
				(unsigned long)buffer->opb_addresses[list]);
		used += snprintf(text + used, sizeof(text) - (size_t)used,
			" opb_size %lu; written %d,%d-%d,%d\n", (unsigned long)buffer->opb_size,
			view_tiles_written[which].x0, view_tiles_written[which].y0, view_tiles_written[which].x1,
			view_tiles_written[which].y1);
#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
		used += snprintf(text + used, sizeof(text) - (size_t)used,
			"  kept: base 0x%06lx slot1 0x%06lx slot0 %d,%d-%d,%d slot1 %d,%d-%d,%d ready %d last %d\n",
			(unsigned long)view_tiles_kept[which].base, (unsigned long)view_tiles_kept[which].slot1,
			view_tiles_kept[which].x0[0], view_tiles_kept[which].y0[0], view_tiles_kept[which].x1[0],
			view_tiles_kept[which].y1[0], view_tiles_kept[which].x0[1], view_tiles_kept[which].y0[1],
			view_tiles_kept[which].x1[1], view_tiles_kept[which].y1[1], view_tiles_kept[which].slot1_ready,
			view_tiles_kept[which].last);
#endif
	}
	snprintf(path, sizeof(path), "/pc/wl-hk-%02lu-tiles.txt", written);
	if ((file = fopen(path, "w")) != NULL)
	{
		fputs(text, file);
		fclose(file);
	}
	snprintf(path, sizeof(path), "/pc/wl-hk-%02lu-tiles.bin", written);
	if ((file = fopen(path, "wb")) != NULL)
	{
		static uint32_t words[256];

		for (which = 0; which < 2; which++)
		{
			volatile pvr_ta_buffers_t *buffer = pvr_state.ta_buffers + which;
			uint32_t base = buffer->tile_matrix;
			uint32_t header[2];
			size_t done, size = buffer->tile_matrix_size;

#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
			if (view_tiles_kept[which].base)
				base = view_tiles_kept[which].base;
#endif
			/* (each buffer's block: its VRAM offset and byte count, then the words) */
			header[0] = base;
			header[1] = (uint32_t)size;
			fwrite(header, 1, sizeof(header), file);
			for (done = 0; done < size; done += sizeof(words))
			{
				size_t part = size - done < sizeof(words) ? size - done : sizeof(words);
				size_t word;

				for (word = 0; word < part / 4; word++)
					words[word] = ((volatile uint32_t *)(PVR_RAM_BASE + base + done))[word];
				fwrite(words, 1, part, file);
			}
		}
		fclose(file);
	}
	printf("wl: region arrays written (wl-hk-%02lu-tiles)\n", written);
}
#endif

static void view_tiles(int on)
{
	int which = pvr_state.ta_target & 1;
	volatile pvr_ta_buffers_t *buffer = pvr_state.ta_buffers + which;
	int x0 = 0, y0 = 0, x1 = pvr_state.tw - 1, y1 = pvr_state.th - 1, x, y, list;
	volatile uint32_t *entry;
#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
	int slot = 0;
	int total = pvr_state.tw * pvr_state.th;

	if (!view_tiles_kept[which].base)
	{
		view_tiles_kept[which].base = buffer->tile_matrix;
		/* (its init tile after half the screen's tiles and a header's room) */
		view_tiles_kept[which].slot1 = buffer->tile_matrix + 4 * (6 + 6 * (total / 2) + 18);
		view_tiles_kept[which].x0[1] = -1;
		/* (slot 0's rectangle: what the array at KOS's address holds) */
		view_tiles_kept[which].x0[0] = view_tiles_written[which].x0;
		view_tiles_kept[which].y0[0] = view_tiles_written[which].y0;
		view_tiles_kept[which].x1[0] = view_tiles_written[which].x1;
		view_tiles_kept[which].y1[0] = view_tiles_written[which].y1;
	}
#endif

#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	if (on && (pvr.scenes || pvr.texture_target))
#else
	if (on && pvr.scenes)
#endif
	{
		x0 = pvr.scene_x0 * dc_pvr_x_scale / 32;
		y0 = pvr.scene_y0 / 32;
		x1 = (pvr.scene_x1 * dc_pvr_x_scale - 1) / 32;
		y1 = (pvr.scene_y1 - 1) / 32;
	}
#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
	if (VIEW_TILES_KEPT)
	{
		int tiles = (x1 - x0 + 1) * (y1 - y0 + 1);
		int fits1 = tiles <= (6 + 6 * total - (6 + 6 * (total / 2) + 18) - 6) / 6;

#ifdef TILE_ROOM_BUILT
#ifdef HALO_DC_COMPOSITE_TILE_SLOT_CHECK
		tile_check_report();
		tile_check.scenes++;
#endif
		if (COMPOSITE_TILE_SLOT)
		{
			/* (C1: the slot whose rectangle this is, any of the five; else a slot of this scene's kind, an empty one
			first (the smallest that fits), else the one taken longest ago) */
			int texture = TILE_SCENE_TEXTURE, chosen = -1, empty = -1, oldest = -1, room;
			int capacities[2 + TILE_ROOM_SLOTS];
			int large0 = view_tiles_kept[which].x0[0] >= 0 &&
				(view_tiles_kept[which].x1[0] - view_tiles_kept[which].x0[0] + 1) *
				(view_tiles_kept[which].y1[0] - view_tiles_kept[which].y0[0] + 1) > total / 2;
			unsigned long scene = ++tile_room_scene;

			for (slot = 0; slot < 2 + TILE_ROOM_SLOTS && chosen < 0; slot++)
			{
				short const *sx0 = slot < 2 ? view_tiles_kept[which].x0 : tile_room[which].x0;
				short const *sy0 = slot < 2 ? view_tiles_kept[which].y0 : tile_room[which].y0;
				short const *sx1 = slot < 2 ? view_tiles_kept[which].x1 : tile_room[which].x1;
				short const *sy1 = slot < 2 ? view_tiles_kept[which].y1 : tile_room[which].y1;
				int index = slot < 2 ? slot : slot - 2;

				if (sx0[index] == x0 && sy0[index] == y0 && sx1[index] == x1 && sy1[index] == y1 &&
					(slot != 1 || fits1))
				{
					chosen = slot;
				}
			}
			if (chosen >= 0)
			{
				buffer->tile_matrix = chosen == 0 ? view_tiles_kept[which].base : chosen == 1 ?
					view_tiles_kept[which].slot1 : tile_room[which].matrix[chosen - 2];
				if (chosen < 2)
					view_tiles_kept[which].last = (unsigned char)chosen;
				tile_room[which].used[chosen] = scene;
#ifdef HALO_DC_COMPOSITE_TILE_SLOT_CHECK
				tile_check.hits++;
				tile_check_array(buffer->tile_matrix, x0, y0, x1, y1, buffer);
#endif
				return;
			}
			for (slot = 0; slot < 2 + TILE_ROOM_SLOTS; slot++)
			{
				int is_empty;

				if (slot == 0)
				{
					capacities[0] = total;
					is_empty = view_tiles_kept[which].x0[0] < 0;
				}
				else if (slot == 1)
				{
					capacities[1] = (6 * total - 6 * (total / 2) - 24) / 6;
					is_empty = view_tiles_kept[which].x0[1] < 0 && !large0;
				}
				else
				{
					room = slot - 2;
					capacities[slot] = tile_room_texture[room] == texture ? tile_room_capacity[room] : 0;
					is_empty = tile_room[which].x0[room] < 0;
				}
				/* (a texture scene too large for its own slots takes the views': not today's composites) */
				if (texture && slot < 2 && tiles <= 48 && !tile_room_closed)
					continue;
				if (capacities[slot] < tiles)
					continue;
				/* (the menu's TA room in: the room's slots are its textures' bytes) */
				if (slot >= 2 && tile_room_closed)
					continue;
				if (is_empty && (empty < 0 || capacities[slot] < capacities[empty]))
					empty = slot;
				if (oldest < 0 || tile_room[which].used[slot] < tile_room[which].used[oldest])
					oldest = slot;
			}
			slot = empty >= 0 ? empty : oldest;
			if (slot == 0)
			{
				if (tiles > total / 2)
				{
					/* (slot 0's array reaches into slot 1's room) */
					view_tiles_kept[which].x0[1] = -1;
					view_tiles_kept[which].slot1_ready = 0;
				}
				view_tiles_written[which].x0 = (short)x0;
				view_tiles_written[which].y0 = (short)y0;
				view_tiles_written[which].x1 = (short)x1;
				view_tiles_written[which].y1 = (short)y1;
				buffer->tile_matrix = view_tiles_kept[which].base;
			}
			else if (slot == 1)
			{
				if (large0)
				{
					/* (slot 0's array reaches into slot 1's room, which this overwrites: slot 0 given up) */
					view_tiles_kept[which].x0[0] = -1;
					view_tiles_written[which].x0 = -1;
					view_tiles_kept[which].slot1_ready = 0;
				}
				if (!view_tiles_kept[which].slot1_ready)
				{
					tile_header(view_tiles_kept[which].slot1);
					view_tiles_kept[which].slot1_ready = 1;
				}
				buffer->tile_matrix = view_tiles_kept[which].slot1;
			}
			else
			{
				room = slot - 2;
				if (!tile_room[which].ready[room])
				{
					tile_header(tile_room[which].matrix[room]);
					tile_room[which].ready[room] = 1;
				}
				tile_room[which].x0[room] = (short)x0;
				tile_room[which].y0[room] = (short)y0;
				tile_room[which].x1[room] = (short)x1;
				tile_room[which].y1[room] = (short)y1;
				buffer->tile_matrix = tile_room[which].matrix[room];
			}
			if (slot < 2)
			{
				view_tiles_kept[which].last = (unsigned char)slot;
				view_tiles_kept[which].x0[slot] = (short)x0;
				view_tiles_kept[which].y0[slot] = (short)y0;
				view_tiles_kept[which].x1[slot] = (short)x1;
				view_tiles_kept[which].y1[slot] = (short)y1;
			}
			tile_room[which].used[slot] = scene;
			entry = (volatile uint32_t *)(PVR_RAM_BASE + buffer->tile_matrix) + 6;
			goto write;
		}
#endif
		for (slot = 0; slot < 2; slot++)
			if (view_tiles_kept[which].x0[slot] == x0 && view_tiles_kept[which].y0[slot] == y0 &&
				view_tiles_kept[which].x1[slot] == x1 && view_tiles_kept[which].y1[slot] == y1)
			{
				break;
			}
		if (slot < 2 && (slot == 0 || fits1))
		{
			buffer->tile_matrix = slot ? view_tiles_kept[which].slot1 : view_tiles_kept[which].base;
			view_tiles_kept[which].last = (unsigned char)slot;
#ifdef HALO_DC_COMPOSITE_TILE_SLOT_CHECK
			tile_check.hits++;
			tile_check_array(buffer->tile_matrix, x0, y0, x1, y1, buffer);
#endif
			return;
		}
		/* (the slot not used last, if the rectangle fits it) */
		slot = fits1 && view_tiles_kept[which].last == 0 ? 1 : 0;
		if (slot == 1 && view_tiles_kept[which].x0[0] >= 0 &&
			(view_tiles_kept[which].x1[0] - view_tiles_kept[which].x0[0] + 1) *
			(view_tiles_kept[which].y1[0] - view_tiles_kept[which].y0[0] + 1) > total / 2)
		{
			/* (slot 0's array reaches into slot 1's room, which this overwrites: slot 0 given up. At 1 view
			the screen's 300 tiles and the transparent composite's texture scene took a buffer by turns, and
			the screen's array, kept, ended in slot 1's: the console's renders hung, 2026-11-10) */
			view_tiles_kept[which].x0[0] = -1;
			view_tiles_written[which].x0 = -1;
			view_tiles_kept[which].slot1_ready = 0;
		}
		if (slot == 1 && !view_tiles_kept[which].slot1_ready)
		{
			/* (as KOS's pvr_init_tile_matrix: a header of zeros, then the init tile) */
			volatile uint32_t *header = (volatile uint32_t *)(PVR_RAM_BASE + view_tiles_kept[which].slot1) - 18;
			int word;

			for (word = 0; word < 18; word++)
				header[word] = 0;
			header[18] = 0x10000000UL;
			for (word = 19; word < 24; word++)
				header[word] = 0x80000000UL;
			view_tiles_kept[which].slot1_ready = 1;
		}
		if (slot == 0 && tiles > total / 2)
		{
			/* (slot 0's array reaches into slot 1's room) */
			view_tiles_kept[which].x0[1] = -1;
			view_tiles_kept[which].slot1_ready = 0;
		}
		buffer->tile_matrix = slot ? view_tiles_kept[which].slot1 : view_tiles_kept[which].base;
		view_tiles_kept[which].last = (unsigned char)slot;
		view_tiles_kept[which].x0[slot] = (short)x0;
		view_tiles_kept[which].y0[slot] = (short)y0;
		view_tiles_kept[which].x1[slot] = (short)x1;
		view_tiles_kept[which].y1[slot] = (short)y1;
		if (slot == 0)
		{
			view_tiles_written[which].x0 = (short)x0;
			view_tiles_written[which].y0 = (short)y0;
			view_tiles_written[which].x1 = (short)x1;
			view_tiles_written[which].y1 = (short)y1;
		}
		entry = (volatile uint32_t *)(PVR_RAM_BASE + buffer->tile_matrix) + 6;
		goto write;
	}
	if (view_tiles_kept[which].base && buffer->tile_matrix != view_tiles_kept[which].base)
		buffer->tile_matrix = view_tiles_kept[which].base;
#else
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	if (on && (pvr.scenes || pvr.texture_target))
#else
	if (on && pvr.scenes)
#endif
	{
		x0 = pvr.scene_x0 * dc_pvr_x_scale / 32;
		y0 = pvr.scene_y0 / 32;
		x1 = (pvr.scene_x1 * dc_pvr_x_scale - 1) / 32;
		y1 = (pvr.scene_y1 - 1) / 32;
	}
#endif
	if (view_tiles_written[which].x0 == x0 && view_tiles_written[which].y0 == y0 &&
		view_tiles_written[which].x1 == x1 && view_tiles_written[which].y1 == y1)
	{
		return;
	}
#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
	/* (the A/B's other side writes KOS's array, slot 0: its rectangle kept the same, and slot 1's room, if this
	reaches into it, given up) */
	view_tiles_kept[which].x0[0] = (short)x0;
	view_tiles_kept[which].y0[0] = (short)y0;
	view_tiles_kept[which].x1[0] = (short)x1;
	view_tiles_kept[which].y1[0] = (short)y1;
	if ((x1 - x0 + 1) * (y1 - y0 + 1) > total / 2)
	{
		view_tiles_kept[which].x0[1] = -1;
		view_tiles_kept[which].slot1_ready = 0;
	}
	slot = 0;
#endif
	/* (past the array's first, KOS's initial tile) */
	entry = (volatile uint32_t *)(PVR_RAM_BASE + buffer->tile_matrix) + 6;
#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
write:
#endif
#ifdef HALO_DC_COMPOSITE_TILE_SLOT_CHECK
	tile_check.misses++;
	tile_check.words += 6UL * (unsigned long)((x1 - x0 + 1) * (y1 - y0 + 1));
#endif
	for (x = x0; x <= x1; x++)
	{
		for (y = y0; y <= y1; y++)
		{
			uint32_t tile = (uint32_t)(pvr_state.tw * y + x);

			/* (presort: autosort_disabled, dc_pvr_initialize) */
			entry[0] = ((uint32_t)y << 8) | ((uint32_t)x << 2) | (1UL << 29);
			for (list = 0; list < PVR_OPB_COUNT; list++)
				entry[1 + list] = (pvr_state.lists_enabled & (1 << list)) ?
					buffer->opb_addresses[list] + (uint32_t)pvr_state.opb_size[list] * tile : 0x80000000UL;
			entry += 6;
		}
	}
	entry[-6] |= 0x80000000UL;
#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
	if (slot != 0)
		return;
#endif
	view_tiles_written[which].x0 = (short)x0;
	view_tiles_written[which].y0 = (short)y0;
	view_tiles_written[which].x1 = (short)x1;
	view_tiles_written[which].y1 = (short)y1;
}

#if defined(HALO_DC_MENU_SUPERSAMPLE) || defined(HALO_DC_MENU_TA_ROOM)
/* port: phase MF: the PVR's layout while ui.map is the open map (dc_pvr_menu_layout, from dc_xbox_pvr.c), KOS's own at
any other map's. Two parts, each its own switch, laid over KOS's layout (kept the first time either is taken):
- (build.py --menu-supersample, the project plan D188) the main menu rendered at 1280 x 480 and halved to the 640-wide frame by
  the PVR's scaler (SCALER_CFG's FSAA bit: each pair of pixels averaged as the render is written out). The TA's grid
  is 40 tiles wide, so each TA buffer's object pointer blocks are half the size (8 words a tile and list, not 16: the
  same bytes for twice the tiles, the menu's few triangles a tile; the same overflow room), and its tile matrix
  (600 tiles, 14.5 KB) moves to the last 16 KB of its vertex buffer, which the menu's frame is far from using.
- (build.py --menu-ta-room, phase MF2) each TA vertex buffer MENU_VERTEX_BUFFER, not TA_VERTEX_BUFFER: the menu's
  frames send about 20 KB (the TA's record; 36 by validate's estimate) of the 4-view game's 768. KOS puts the two
  buffers at 0 and 0x400000, the two halves of video memory that the textures' 64-bit space interleaves word by word,
  so what each gives back is one block of twice its size in the textures' space: [2 x MENU_VERTEX_BUFFER,
  2 x TA_VERTEX_BUFFER), 1 MB, the room. KOS's allocator grows only upward from its base, so the room is this file's
  own (dc_pvr_room_*): the map's textures go in it first (dc_dcmap.c), which keeps KOS's block whole for the large
  ones. The map's close frees its textures, the room's with them, before the next map's open puts KOS's layout back.
Switched with no scene open, the last render done and the lists' DMA ended: at the map's open when that holds, else at
the next scene's beginning. The room is used only while its layout is in, and the frame buffers and everything else
in video memory stay where KOS put them */
void pvr_init_tile_matrices(bool presort); /* KOS's pvr_buffers.c */

#define SUPERSAMPLE_MATRIX_ROOM (16 * 1024)

#ifdef HALO_DC_MENU_SUPERSAMPLE
int dc_pvr_x_scale = 1;
#endif
static struct
{
	int supersample_wanted, supersample_on;
	int room_wanted, room_on;
	/* KOS's own layout, put back at any other map */
	int kept;
	int tw;
	uint32_t tsize_const, list_reg_mask;
	int opb_size[PVR_OPB_COUNT];
	uint32_t tile_matrix[2], vertex_size[2];
	uint32_t opb_addresses[2][PVR_OPB_COUNT];
	unsigned long ta_budget;
} layout;

#ifdef HALO_DC_MENU_TA_ROOM
#define MENU_VERTEX_BUFFER (256 * 1024)
/* (in the textures' 64-bit space, from PVR_RAM_INT_BASE) */
#define ROOM_BASE (2UL * MENU_VERTEX_BUFFER)
#define ROOM_END (2UL * TA_VERTEX_BUFFER)
#define ROOM_BLOCKS 768
static struct
{
	unsigned count;
	unsigned long used, used_most;
	/* (by address) */
	struct { uint32_t at, bytes; } blocks[ROOM_BLOCKS];
} menu_room;

/* the first gap of the room that size fits, or ROOM_BLOCKS + 1 for none; at, its address */
static unsigned room_find(unsigned long size, uint32_t *at)
{
	uint32_t from = ROOM_BASE;
	unsigned index;

	for (index = 0; index <= menu_room.count; index++)
	{
		uint32_t to = index < menu_room.count ? menu_room.blocks[index].at : ROOM_END;

		if (to - from >= size)
		{
			*at = from;
			return index;
		}
		if (index < menu_room.count)
			from = menu_room.blocks[index].at + menu_room.blocks[index].bytes;
	}
	return ROOM_BLOCKS + 1;
}

void *dc_pvr_room_malloc(unsigned long size)
{
	uint32_t at;
	unsigned index;

	size = (size + 31) & ~31UL;
	if (!layout.room_on || !layout.room_wanted || !size || menu_room.count == ROOM_BLOCKS ||
		(index = room_find(size, &at)) > ROOM_BLOCKS)
	{
		return NULL;
	}
	memmove(&menu_room.blocks[index + 1], &menu_room.blocks[index], (menu_room.count - index) * sizeof(menu_room.blocks[0]));
	menu_room.blocks[index].at = at;
	menu_room.blocks[index].bytes = (uint32_t)size;
	menu_room.count++;
	menu_room.used += size;
	if (menu_room.used > menu_room.used_most)
		menu_room.used_most = menu_room.used;
	return (void *)(PVR_RAM_INT_BASE + at);
}

int dc_pvr_room_free(void *memory)
{
	uintptr_t address = (uintptr_t)memory;
	unsigned index;

	if (address < PVR_RAM_INT_BASE + ROOM_BASE || address >= PVR_RAM_INT_BASE + ROOM_END)
		return 0;
	for (index = 0; index < menu_room.count; index++)
	{
		if (PVR_RAM_INT_BASE + menu_room.blocks[index].at == address)
		{
			menu_room.used -= menu_room.blocks[index].bytes;
			menu_room.count--;
			memmove(&menu_room.blocks[index], &menu_room.blocks[index + 1], (menu_room.count - index) * sizeof(menu_room.blocks[0]));
			return 1;
		}
	}
	printf("halo: PVR: %p freed in the menu's TA room, which holds no block there\n", memory);
	return 1;
}

int dc_pvr_room_fits(unsigned long size)
{
	uint32_t at;

	size = (size + 31) & ~31UL;
	return layout.room_on && layout.room_wanted && menu_room.count < ROOM_BLOCKS && room_find(size, &at) <= ROOM_BLOCKS;
}

static unsigned long room_available(void)
{
	return layout.room_on && layout.room_wanted ? ROOM_END - ROOM_BASE - menu_room.used : 0;
}
#endif

static __attribute__((cold)) void layout_switch(void)
{
	int which, list;

	/* (the last render done: it reads the buffers' arrays and the scaler) */
	pvr_wait_render_done();
	if (!layout.kept)
	{
		layout.tw = pvr_state.tw;
		layout.tsize_const = pvr_state.tsize_const;
		layout.list_reg_mask = pvr_state.list_reg_mask;
		for (list = 0; list < PVR_OPB_COUNT; list++)
			layout.opb_size[list] = pvr_state.opb_size[list];
		for (which = 0; which < 2; which++)
		{
			volatile pvr_ta_buffers_t *buffer = pvr_state.ta_buffers + which;

			layout.tile_matrix[which] = buffer->tile_matrix;
			layout.vertex_size[which] = buffer->vertex_size;
			for (list = 0; list < PVR_OPB_COUNT; list++)
				layout.opb_addresses[which][list] = buffer->opb_addresses[list];
		}
		layout.ta_budget = pvr.ta_budget;
		layout.kept = 1;
	}
#ifdef HALO_DC_MENU_TA_ROOM
	if (layout.room_on && !layout.room_wanted && menu_room.count)
	{
		/* (never: the map's close frees its textures first) kept while any is in it, or the TA would write over it */
		printf("halo: PVR: the menu's TA room kept: %u textures (%lu KB) still in it\n", menu_room.count, menu_room.used / 1024);
		layout.room_wanted = 1;
	}
#endif
	/* KOS's layout, then the menu's parts over it */
	pvr_state.tw = layout.tw;
	pvr_state.tsize_const = layout.tsize_const;
	pvr_state.list_reg_mask = layout.list_reg_mask;
	for (list = 0; list < PVR_OPB_COUNT; list++)
		pvr_state.opb_size[list] = layout.opb_size[list];
	for (which = 0; which < 2; which++)
	{
		volatile pvr_ta_buffers_t *buffer = pvr_state.ta_buffers + which;

		buffer->tile_matrix = layout.tile_matrix[which];
		buffer->vertex_size = layout.vertex_size[which];
		for (list = 0; list < PVR_OPB_COUNT; list++)
			buffer->opb_addresses[list] = layout.opb_addresses[which][list];
	}
	pvr.ta_budget = layout.ta_budget;
#ifdef HALO_DC_MENU_TA_ROOM
	if (layout.room_wanted)
	{
		for (which = 0; which < 2; which++)
			pvr_state.ta_buffers[which].vertex_size = MENU_VERTEX_BUFFER;
		pvr.ta_budget -= layout.vertex_size[0] - MENU_VERTEX_BUFFER;
	}
#endif
#ifdef HALO_DC_MENU_SUPERSAMPLE
	if (layout.supersample_wanted)
	{
		uint32_t offset;

		pvr_state.tw = layout.tw * 2;
		pvr_state.tsize_const = (layout.tsize_const & 0xffff0000UL) | (uint32_t)(pvr_state.tw - 1);
		/* (each enabled list's blocks 8 words, not 16: OPB_CFG's size field 2 -> 1) */
		pvr_state.list_reg_mask = layout.list_reg_mask & ~0x33333UL;
		for (list = 0; list < PVR_OPB_COUNT; list++)
		{
			if (pvr_state.lists_enabled & (1 << list))
			{
				pvr_state.list_reg_mask |= 1UL << (4 * list);
				pvr_state.opb_size[list] = layout.opb_size[list] / 2;
			}
		}
		for (which = 0; which < 2; which++)
		{
			volatile pvr_ta_buffers_t *buffer = pvr_state.ta_buffers + which;

			/* (the vertex buffer's last 16 KB, whatever its size) */
			buffer->vertex_size -= SUPERSAMPLE_MATRIX_ROOM;
			/* (KOS's header, 0x48 bytes, before the matrix) */
			buffer->tile_matrix = buffer->vertex + buffer->vertex_size + 0x48;
			for (offset = 0, list = 0; list < PVR_OPB_COUNT; list++)
			{
				buffer->opb_addresses[list] = buffer->opb + offset;
				offset += (uint32_t)pvr_state.opb_size[list] * (uint32_t)(pvr_state.tw * pvr_state.th);
			}
		}
		pvr.ta_budget -= SUPERSAMPLE_MATRIX_ROOM;
	}
	dc_pvr_x_scale = layout.supersample_wanted ? 2 : 1;
#endif
	pvr_init_tile_matrices(1);
#ifdef TILE_ROOM_BUILT
	/* port (phase PF): C1's kept arrays forgotten, and none taken while the menu's room is in (tile_room_forget) */
#ifdef HALO_DC_MENU_TA_ROOM
	tile_room_forget(layout.room_wanted);
#else
	tile_room_forget(0);
#endif
#endif
	for (which = 0; which < 2; which++)
	{
		view_tiles_written[which].x0 = view_tiles_written[which].y0 = 0;
		view_tiles_written[which].x1 = (short)(pvr_state.tw - 1);
		view_tiles_written[which].y1 = (short)(pvr_state.th - 1);
#if defined(HALO_DC_VIEW_TILES_KEPT) || defined(HALO_DC_VIEW_TILES_KEPT_AB)
		memset(&view_tiles_kept[which], 0, sizeof(view_tiles_kept[which]));
#endif
	}
#ifdef HALO_DC_MENU_SUPERSAMPLE
	{
		uint32_t scaler = PVR_GET(PVR_SCALER_CFG) & ~PVR_SCALER_CFG_FSAA;

		PVR_SET(PVR_SCALER_CFG, scaler | (layout.supersample_wanted ? PVR_SCALER_CFG_FSAA : 0));
	}
#endif
	/* (the TA, its registers set for the buffer it takes next with the layout it had: given them again) */
	PVR_SET(PVR_RESET, PVR_RESET_TA);
	PVR_SET(PVR_RESET, PVR_RESET_NONE);
	pvr_sync_reg_buffer();
#ifdef HALO_DC_MENU_SUPERSAMPLE
	if (layout.supersample_on != layout.supersample_wanted)
	{
		void halo_dc_viewport_refresh(void); /* dc_xbox_pvr.c */

		layout.supersample_on = layout.supersample_wanted;
		halo_dc_viewport_refresh();
		printf("halo: PVR: the menu's supersampling %s (%d x 480 halved)\n", layout.supersample_on ? "on" : "off",
			pvr_state.tw * 32);
	}
#endif
#ifdef HALO_DC_MENU_TA_ROOM
	if (layout.room_on != layout.room_wanted)
	{
		layout.room_on = layout.room_wanted;
		if (layout.room_on)
			printf("halo: PVR: the menu's TA room on: TA vertex buffers %lu KB (TA budget %lu KB), %lu KB of video "
				"memory given to the textures\n", (unsigned long)pvr_state.ta_buffers[0].vertex_size / 1024,
				pvr.ta_budget / 1024, (ROOM_END - ROOM_BASE) / 1024);
		else
			printf("halo: PVR: the menu's TA room off: TA vertex buffers %lu KB, as the game's (%lu KB of the room "
				"used at most)\n", (unsigned long)pvr_state.ta_buffers[0].vertex_size / 1024, menu_room.used_most / 1024);
		menu_room.used_most = menu_room.used;
	}
#endif
}

static int layout_differs(void)
{
	return
#ifdef HALO_DC_MENU_SUPERSAMPLE
		layout.supersample_wanted != layout.supersample_on ||
#endif
#ifdef HALO_DC_MENU_TA_ROOM
		layout.room_wanted != layout.room_on ||
#endif
		0;
}

void dc_pvr_menu_layout(int on)
{
#ifdef HALO_DC_MENU_SUPERSAMPLE
	layout.supersample_wanted = on != 0;
#endif
#ifdef HALO_DC_MENU_TA_ROOM
	layout.room_wanted = on != 0;
#endif
	/* (now, when no scene is open, so the map's textures can use the room from their first load; else at the next
	scene's beginning) */
	dc_pvr_initialize();
	if (layout_differs() && !pvr.scene_open)
	{
		SQ_HELD_WAIT_BEGIN();
		dc_pvr_dma_wait();
		SQ_HELD_WAIT_END();
		layout_switch();
	}
}
#endif

#ifdef HALO_DC_PVR_TABLE_FOG
static void table_fog_frame_begin(void);
#endif
/* The part of a scene's beginning that needs the TA: the last scene's lists taken and its render started (the DMA done, the TA
ready, its record read, the layout and the frame's registers set), then KOS's scene and the direct list opened. At the first
draw, or (--lists-buffered's scenes, phase N132B) at the scene's end: the CPU draws into the buffer meanwhile */
static void scene_ta_begin(void)
{
	int ready, measure = 1;

	dc_pvr_dma_wait();
	{
		int line = dc_bench_line_enter(DC_BENCH_LINE_PRESENT);

		dc_bench_begin(DC_BENCH_PVR_WAIT);
#ifdef HALO_DC_PROBE_N132
		n132_event(N132_WAIT_B, 0, 0);
#endif
		ready = pvr_wait_ready() == 0;
#ifdef HALO_DC_PVR_WAIT_WHOLE
		/* DIAGNOSTIC (build.py --pvr-wait-whole): the last frame's render
		waited for however long it takes, where KOS gives up after 100 ms
		and lets this frame into a TA whose last frame is not yet rendered */
		if (!ready)
		{
			unsigned long waits = 1;

			while (pvr_wait_ready() != 0)
				waits++;
			if (ta.timeouts++ < 8 || ta.timeouts % 32 == 0)
				printf("halo: PVR: waited %lu00 ms for the last frame's render at frame %lu (render worst %lu ms)\n",
					waits, pvr.frames, ta.render_worst_us / 1000);
			ready = 1;
		}
#endif
#ifdef HALO_DC_PROBE_N132
		n132_event(N132_WAIT_E, ready, 0);
#endif
		dc_bench_end(DC_BENCH_PVR_WAIT);
		dc_bench_line_leave(line);
	}
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	/* (the TA's record is a texture scene's, not the estimate's scene) */
	if (pvr.after_texture)
	{
		measure = 0;
		pvr.after_texture = 0;
	}
#endif
	/* (the last frame's lists all ended, or the PVR stopped finishing
	frames: KOS's wait gives up after 100 ms, and says nothing) */
	if (ta.dropped != ta.dropped_told)
	{
		/* (a dropped frame, its estimate at least half the buffer: the
		scale it needed, and 5% more) */
		if (pvr.parameters_last >= TA_VERTEX_BUFFER / 2)
		{
			unsigned long needed = (TA_VERTEX_BUFFER * 256UL) / pvr.parameters_last + 13;

			if (needed > ta.scale)
				ta.scale = needed < TA_SCALE_MOST ? needed : TA_SCALE_MOST;
		}
		if (ta.dropped_told < 16)
			printf("halo: PVR: frame %lu not rendered: the TA ran out of room for its parameters (%lu KB by "
				"estimate); the budget counts the estimate at %lu%%\n", ta.dropped_frame, pvr.parameters_last / 1024,
				ta.scale * 100 / 256);
		ta.dropped_told = ta.dropped;
		measure = 0;
	}
	if (ready)
	{
		ta.estimate = pvr.parameters_last;
		/* (the console's TA against the estimate, a frame it had room for
		and rendered: the scale it needs and 5% more, which the budget's
		rises to at once and falls back to by a quarter of the way a frame) */
		if (measure && ta.estimate > 64 * 1024 && ta.parameters > 0 && ta.parameters < TA_VERTEX_BUFFER - 1024)
		{
			unsigned long needs = ta.parameters * 256 / ta.estimate + 13;

			needs = needs < TA_SCALE_LEAST ? TA_SCALE_LEAST : needs > TA_SCALE_MOST ? TA_SCALE_MOST : needs;
			if (needs > ta.scale)
				ta.scale = needs;
			else
				ta.scale -= (ta.scale - needs + 3) / 4;
		}
		if (ta.parameters > ta.parameters_worst)
		{
			ta.parameters_worst = ta.parameters;
			ta.estimate_worst = ta.estimate;
		}
		if (ta.pointers > ta.pointers_worst)
			ta.pointers_worst = ta.pointers;
		{
			pvr_stats_t statistics;

			pvr_get_stats(&statistics);
			ta.render_us = (unsigned long)(statistics.rnd_last_time / 1000);
			if (ta.render_us > ta.render_worst_us)
				ta.render_worst_us = ta.render_us;
			dc_bench_add(DC_BENCH_RENDER_US, ta.render_us);
		}
		dc_bench_add(DC_BENCH_TA_KB, ta.parameters / 1024);
		dc_bench_add(DC_BENCH_TA_ESTIMATE_KB, ta.estimate / 1024);
#ifndef HALO_DC_PERF_HEADLESS
		/* port: not in a --perf-headless build (a test program over dcload-ip, whose readings are the point): even one write
		is a 0.3 to 0.7 s round trip to the Mac in the frame it falls in, at frames 660, 1260 ... The record is told once,
		at the bench's end (halo_dc_pvr_record_final), 2026-11-09 */
		if (pvr.frames % 600 == 0)
			ta_record_tell("TA record");
#endif
#if defined(HALO_DC_LISTS_BUFFERED) && !defined(HALO_DC_PERF_HEADLESS)
		if (pvr.frames % 600 == 0)
			ab_tell();
#ifdef HALO_DC_PROBE_AB_DMA
		if (pvr.frames % 600 == 0)
			printf("halo: PVR: DMA chunks refused by KOS %lu, given up %lu\n", ab_dma_refused, ab_dma_lost);
#endif
#endif
	}
	else if (ta.timeouts++ < 4 || ta.timeouts % 32 == 0)
	{
		ta_record_tell("PVR stalled (100 ms)");
	}
	ta.parameters = 0;
	ta.pointers = 0;
#if defined(HALO_DC_MENU_SUPERSAMPLE) || defined(HALO_DC_MENU_TA_ROOM)
	if (layout_differs())
		layout_switch();
#endif
#ifdef HALO_DC_MENU_SUPERSAMPLE
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	/* (a render to a texture would be halved too: none in the menu; said if one comes) */
	if (layout.supersample_on && pvr.texture_target)
	{
		static int told;

		if (!told++)
			printf("halo: PVR: a texture scene with the menu's supersampling on: halved (phase MF)\n");
	}
#endif
#endif
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	if (pvr.texture_target)
		pvr_scene_begin_rtt(pvr.texture_target->texels, pvr.texture_target->width, pvr.texture_target->height,
			pvr.texture_target->width);
	else
#endif
	{
		/* port: (phase LD's side item) the fog's claim and KOS's begin together, under the else: pvr_scene_begin
		after pvr_scene_begin_rtt cleared its next_to_texture, and from 2026-11-17 (37ef7351c) to this fix a texture
		scene (the transparent composite) rendered into the screen's frame buffer at its origin and never into its
		texture */
#ifdef HALO_DC_PVR_TABLE_FOG
		table_fog_frame_begin(); /* (the frame's first view to ask claims the fog table) */
#endif
		pvr_scene_begin();
	}
	pvr_list_begin(lists[DIRECT_LIST]);
	sq_unlock();
#ifdef HALO_DC_LISTS_BUFFERED
	/* (the translucent list goes to the TA by the DMA, as the others: no list left open to the store queues) */
	if (pvr.scene_ab)
		pvr_state.list_reg_open = PVR_LIST_NONE;
#endif
}

/* (the scene's view tiles: the TA buffer's region array, written once its last render has ended: after scene_ta_begin) */
static void scene_tiles(void)
{
#ifdef HALO_DC_PHASE_N_AB
	/* (phase N's A/B disc: the whole screen's in its windows without the
	view tiles, the off switch kept one console batch) */
	view_tiles(DC_AB(DC_AB_VIEW_TILES) != 0);
#else
	view_tiles(1);
#endif
}

#ifdef HALO_DC_LISTS_BUFFERED
/* (phase N132B) whether the scene about to open keeps every list in the buffer: 1 view (one scene, one local player), and not in
the menu's layouts, whose registers are set after the draws' coordinates were made */
static int ab_scene_wanted(void)
{
#ifdef DC_FLIP_BUFFER_BUILT
	/* port: (phase FB, N185's AD) at 2-4 views, a view whose TA is still busy as it begins (the last view's render not yet
	started: it waits for the flip at a vertical blank) keeps every list in the buffer, its TA wait at its end, so the CPU
	draws it meanwhile; the rest draw direct as before, AB's CPU cost (N185: +0.6 a frame at 4 views) paid only there.
	Never a texture scene */
	if (DC_FLIP_BUFFER && pvr.scenes && main_get_window_count() >= 2
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
		&& !pvr.texture_target
#endif
		)
	{
		int pvr_check_ready(void); /* KOS's pvr_scene.c: 0 once the TA is free */

		return pvr_check_ready() != 0;
	}
#endif
	if (pvr.scenes || main_get_window_count() != 1)
		return 0;
#if defined(HALO_DC_MENU_SUPERSAMPLE) || defined(HALO_DC_MENU_TA_ROOM)
	if (layout_differs())
		return 0;
#endif
#ifdef HALO_DC_MENU_SUPERSAMPLE
	if (layout.supersample_on)
		return 0;
#endif
#ifdef HALO_DC_MENU_TA_ROOM
	if (layout.room_on)
		return 0;
#endif
	return 1;
}
#endif

static void scene_begin(void)
{
	int list;

	if (pvr.scene_open)
		return;
#ifdef HALO_DC_PROBE_N133
	n132_event(N133_SCENE_BEGIN, (pvr.view & 0xff) | (pvr.scenes ? 0x100 : 0), 0);
#endif
	{
	/* (its waits for the DMA and the last render not held: dc_pvr_sq_hold) */
	SQ_HELD_WAIT_BEGIN();
	dc_pvr_initialize();
#ifdef HALO_DC_LISTS_BUFFERED
	pvr.scene_ab = ab_scene_wanted();
	if (pvr.scene_ab)
	{
		/* (the last scene's lists have been sent to the TA by the DMA, which started when its end's wait returned, before
		the game's ticks and preparation: waited for here as before, then the buffer is free to write) */
		dc_pvr_dma_wait();
#ifdef HALO_DC_PROBE_AB_WAIT
		/* PROBE (phase N132B, --probe-define HALO_DC_PROBE_AB_WAIT): the TA wait before the first draw as before, to tell the
		data path's differences from the CPU running ahead of the TA */
		pvr_wait_ready();
#endif
	}
	else
	{
		scene_ta_begin();
	}
	dc_pvr_lists_ahead = pvr.scene_ab;
#else
	scene_ta_begin();
#endif
	for (list = 0; list < DC_PVR_LIST_COUNT; list++)
	{
		pvr.used[list] = 0;
		pvr.header_valid[list] = 0;
	}
	pvr.buffered = 0;
	pvr.segment_count = 0;
	pvr.scene_open = 1;
#ifdef HALO_DC_CAMO_REFRACTION
	camo_scene_serial++;
#endif
	/* (a view's scene draws only its rectangle; one scene, the screen) */
	if (pvr.scenes)
	{
		pvr.scene_x0 = pvr.view_x0;
		pvr.scene_y0 = pvr.view_y0;
		pvr.scene_x1 = pvr.view_x1;
		pvr.scene_y1 = pvr.view_y1;
	}
	else
	{
		pvr.scene_x0 = pvr.scene_y0 = 0;
		pvr.scene_x1 = SCREEN_WIDTH;
		pvr.scene_y1 = SCREEN_HEIGHT;
	}
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	if (pvr.texture_target)
	{
		pvr.scene_x0 = pvr.scene_y0 = 0;
		pvr.scene_x1 = (short)pvr.texture_target->width;
		pvr.scene_y1 = (short)pvr.texture_target->height;
	}
#endif
#ifdef HALO_DC_LISTS_BUFFERED
	if (!pvr.scene_ab)
#endif
	scene_tiles();
	pvr.refused_frame = 0;
	pvr.parameters = 0;
	pvr.parameters_refused = 0;
	pvr.budget_whole = pvr.ta_budget * 256 / ta.scale;
	pvr.budget_world = (pvr.ta_budget - LATE_RESERVE) * 256 / ta.scale;
	pvr.budget_optional = (pvr.ta_budget - LATE_RESERVE - OPTIONAL_RESERVE) * 256 / ta.scale;
#ifdef HALO_DC_PVR_PASS_LEAN
	pvr.late_none = pvr.budget_whole - pvr.budget_world;
	pvr.optional_room = pvr.budget_world - pvr.budget_optional;
	pvr.late_margin = LATE_MARGIN * 256 / ta.scale;
	if (OPTIONAL_HOLD && pvr.view >= 0)
		pvr.optional_room = optional_room_view();
#endif
	memset(pvr.kind_bytes, 0, sizeof(pvr.kind_bytes));
	memset(pvr.kind_vertices, 0, sizeof(pvr.kind_vertices));
	memset(pvr.kind_refused, 0, sizeof(pvr.kind_refused));
#if defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N132_DROP)
	n132_drop_scene();
#endif
#if defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N136)
	n136_scene();
#endif
	SQ_HELD_WAIT_END();
	}
}

/* The validation pass: whether a draw of vertex_count vertices (bytes sent
to the TA, with its header; parameters, what the TA writes for them,
strip_parameters) may be sent this frame. The TA writes every list's
parameters into its vertex buffer in video memory; a frame that passes it
overflows the TA (MATR_NOMEM), and the PVR finishes no frame more until
it is reset: on a console the picture stops while the game runs on, each
frame waiting out pvr_wait_ready's 100 ms (the Warthog's stall); b30's
black screen, a frame of over 8 MB in Flycast
(the log, the project log, "Bloodgulch's lists in a 16 MB console's memory"). A draw that would pass the frame's budget, or one too large
to be a real draw (a malformed count), is refused, and said with its list,
size and caller; the frame stays whole. In a build with HALO_DC_VALIDATE_PVR
(build.py --validate-pvr) each vertex is checked too: its position finite,
its depth (1/w) positive. */
int dc_pvr_kind = DC_PVR_KIND_OTHER;
int dc_pvr_cull_tiny_hint;

/* the scale of a model's size on screen when its geometry is chosen (the
render_model's port: hunk, models.c): below 1 the coarser geometries come
sooner. The Xbox's is 1; the budget governor lowers it in a busy view */
float halo_dc_lod_scale = 1.0f;

/* ---------- the frame budget's governor

A frame's TA data must fit the PVR's vertex buffer (validate). The game
draws as the Xbox does until a view nears the stock console's budget
(STOCK_TA_BUDGET, in Flycast's 32 MB mode too, so a view looks as it will on
a console); then a frame that wants more than the budget steps to the next
level of cuts, cheapest to the eye first, and GOVERNOR_RELAX_FRAMES in a row
under GOVERNOR_DOWN of it step back. A step is watched for
GOVERNOR_WATCH_FRAMES: if what the frames want hasn't fallen by
GOVERNOR_GAIN, the step is taken back and no higher one is tried for
GOVERNOR_HOLD_FRAMES (a cut that doesn't help the view, as distance cuts on
a terrain of a few large pieces, costs looks for nothing).
an internal note

In split screen each view is a scene with a budget of its own, and has its
own governor, whose level is applied while it is drawn (views, below). */
#define STOCK_TA_BUDGET (TA_VERTEX_BUFFER - TA_BUDGET_MARGIN)
#define GOVERNOR_UP 1.00f
#define GOVERNOR_DOWN 0.85f
#define GOVERNOR_RELAX_FRAMES 30
#define GOVERNOR_WATCH_FRAMES 15
#define GOVERNOR_GAIN 0.97f
#define GOVERNOR_HOLD_FRAMES 1800
#define GOVERNOR_RETRY 1.05f
#define GOVERNOR_CHANGES_TOLD 40

/* (dc_xbox_native.c: the structure's optional passes by distance, 0 at any) */
extern float dc_native_detail_distance;
extern float dc_native_reflection_distance;

static const struct governor_level
{
	float lod_scale;
	float reflection_distance, detail_distance;
} governor_levels[] =
{
	{ 1.00f, 0.0f, 0.0f }, /* the Xbox's */
	{ 1.00f, 1.5f, 0.0f }, /* no reflections past 4.5 m */
	{ 0.75f, 1.5f, 0.0f }, /* coarser models sooner */
	{ 0.75f, 1.5f, 6.0f }, /* no detail maps past 18 m */
	{ 0.50f, 1.0f, 3.0f },
	{ 0.35f, 1.0f, 2.0f },
	{ 0.25f, 0.5f, 1.0f },
};
#define GOVERNOR_LEVELS ((int)(sizeof(governor_levels) / sizeof(governor_levels[0])))

static struct governor
{
	int level;
	int relaxed_frames;
	/* the step being watched: frames left, and what the frame wanted before it */
	int watch_frames;
	unsigned long wanted_before;
	/* after a step that didn't help: frames before a higher level may be
	tried again, unless the view comes to want GOVERNOR_RETRY more */
	int hold_frames;
	unsigned long held_wanted;
	/* what each step up from a level saved, as watched: a level is relaxed
	to only when what the view wants, with that added back, fits (without
	it, a view just over its budget stepped up, relaxed, and refused its
	base passes again every GOVERNOR_RELAX_FRAMES: 2 players' blue base,
	pale on the console) */
	unsigned long gains[GOVERNOR_LEVELS];
} governors[VIEWS];
/* (--optional-hold: each view's extra optional reserve this frame, by the view's order, in the estimate's units) */
static unsigned long optional_extra[VIEWS];
static unsigned long governor_changes;

/* a view's level, while it is drawn */
static void governor_apply(int view)
{
	const struct governor_level *level = &governor_levels[governors[view].level];

	halo_dc_lod_scale = level->lod_scale;
#ifdef HALO_DC_SPLIT_LOD_SCALE
	/* port: phase L (the project plan D92, the user 2026-11-11 on N96's picture sheet; build.py --no-split-lod-scale bisects): a
	split view's models take the coarser geometries Bungie made for them sooner, their size on the screen when the
	level is chosen times 0.7, at 3 and 4 views, and since phase L2 (2026-11-29, build.py --no-split-lod-2v is the way back to
	3 and 4 only) at 2 views too (the first person divides it out again, first_person_weapons.c; a 1-view view is left as it
	was). An explicit --split-lod-scale SCALE is the old
	diagnostic and applies from 2 views (HALO_DC_SPLIT_LOD_MIN_VIEWS) */
#ifdef HALO_DC_PROBE_SPLIT_LOD_2V
	/* PROBE (phase N130, --probe-define HALO_DC_PROBE_SPLIT_LOD_2V): D92's 0.7 from 2 views, so that its A/B
	(--split-lod-scale-ab) runs at 2 views. Never in a shipping build */
#undef HALO_DC_SPLIT_LOD_MIN_VIEWS
#define HALO_DC_SPLIT_LOD_MIN_VIEWS 2
#endif
	if (pvr.scenes && main_get_window_count() >= HALO_DC_SPLIT_LOD_MIN_VIEWS
#ifdef HALO_DC_SPLIT_LOD_SCALE_AB
	    && DC_AB3(DC_AB3_SPLIT_LOD_SCALE)
#endif
	    )
		halo_dc_lod_scale *= HALO_DC_SPLIT_LOD_SCALE;
#ifdef HALO_DC_SPLIT_LOD_2V_SCALE
	/* port: phase L5 (2026-11-29, build.py --split-lod-2v-half): at exactly 2 views the scale is 0.5 in place of 0.7
	(build.py always gives the macro when views from 2 take a scale, so that both builds run the same instructions) */
	if (pvr.scenes && main_get_window_count() == 2)
		halo_dc_lod_scale = level->lod_scale * HALO_DC_SPLIT_LOD_2V_SCALE;
#endif
#endif
#ifdef HALO_DC_PROBE_N140
	/* PROBE (phase N140, dc_bench.h; never a play build): L5, the models' scale 0.5 at 3 and 4 views (D92's 0.7 taken
	out again); F2, a model lit as one colour under twice today's radius in pixels (dc_xbox_native.c's 24) */
	{
		extern float dc_native_flat_light_pixels;
		static float n140_flat_pixels;
		int views = main_get_window_count();
		int split = pvr.scenes && views >= DC_N140_MIN_VIEWS;

		if (!n140_flat_pixels)
			n140_flat_pixels = dc_native_flat_light_pixels;
		/* (N148: at 2 views, where D92 is not, L5 is 0.5 itself and L2 D92's 0.7) */
		if (split && DC_N140(DC_N140_LOD_HALF))
			halo_dc_lod_scale *= views >= 3 ? 0.5f / 0.7f : 0.5f;
		if (pvr.scenes && DC_N148_AT2(DC_N148_LOD_70))
			halo_dc_lod_scale *= 0.7f;
		dc_native_flat_light_pixels = n140_flat_pixels * (split && DC_N140(DC_N140_FLAT_WIDE) ? 2.0f : 1.0f);
	}
#endif
#ifdef HALO_DC_FLAT_LIGHT_2V
	/* port: phase F2 (build.py --flat-light-48-2v, --no-flat-light-48-2v the way back): at 2 views a model whose
	level-of-detail radius is under HALO_DC_FLAT_LIGHT_2V px (dc_xbox_native.c's rule is 24) is lit as one colour; 1, 3
	and 4 views keep it. (A probe build, HALO_DC_PROBE_N140, sets the same global above, and is never combined) */
	{
		extern float dc_native_flat_light_pixels; /* dc_xbox_native.c */
		static float f2_base_pixels;

		if (!f2_base_pixels)
			f2_base_pixels = dc_native_flat_light_pixels;
		dc_native_flat_light_pixels = pvr.scenes && main_get_window_count() == 2 ? HALO_DC_FLAT_LIGHT_2V : f2_base_pixels;
	}
#endif
#ifdef HALO_DC_SPLIT_FAR_LIGHTING
	/* DIAGNOSTIC (build.py --split-far-lighting: phase N's tiers): a split
	view's far structure in one pass, the lightmap taken at the vertices
	(dc_native_far_lighting_distance, D10), beyond this many units */
	{
		extern float dc_native_far_lighting_distance; /* dc_xbox_native.c */

		dc_native_far_lighting_distance = pvr.scenes ? HALO_DC_SPLIT_FAR_LIGHTING : 0.0f;
	}
#endif
	dc_native_reflection_distance = level->reflection_distance;
	dc_native_detail_distance = level->detail_distance;
#if defined(HALO_DC_PHASE_N_TIERS_AB) || defined(HALO_DC_PHASE_N_LADDER_AB)
	/* PROBE (phase N's tier options: the A/B window "detail maps off"): no
	detail map pass on the structure in a split view (the project plan A 7) */
	{
		extern int dc_native_detail_off; /* dc_xbox_native.c */

		dc_native_detail_off = pvr.scenes && DC_AB(DC_AB_DETAIL_OFF);
	}
#endif
#ifdef HALO_DC_PHASE_N_LADDER_AB
	/* PROBE (phase N's ladder of sacrifice, the A/B windows): what each
	level gives up in a split view */
	{
		extern int dc_native_hud_lean, dc_native_first_person_flat; /* dc_xbox_native.c */
		extern float dc_native_far_lighting_distance;
		extern float dc_native_flat_light_pixels;
		static float flat_light_pixels;

		if (!flat_light_pixels)
			flat_light_pixels = dc_native_flat_light_pixels;
		dc_native_hud_lean = pvr.scenes && DC_AB(DC_AB_HUD_LEAN);
		dc_native_far_lighting_distance = pvr.scenes && DC_AB(DC_AB_FAR_PASS) ? 40.0f : 0.0f;
		dc_native_first_person_flat = pvr.scenes && DC_AB(DC_AB_FP_FLAT);
		dc_native_flat_light_pixels = flat_light_pixels * (pvr.scenes && DC_AB(DC_AB_FLAT_SMALL) ? 4.0f : 1.0f);
	}
#endif
}

/* at the frame's end: what a view wanted (sent and refused) against its
budget */
static __attribute__((cold)) void governor_frame(int view, unsigned long wanted, unsigned long budget)
{
	struct governor *governor = &governors[view];
	int before = governor->level;

	if (governor->hold_frames && (--governor->hold_frames == 0 ||
		wanted > (unsigned long)(GOVERNOR_RETRY * governor->held_wanted)))
	{
		governor->hold_frames = 0;
	}
	int watched = governor->watch_frames && --governor->watch_frames == 0;

	if (watched && wanted > (unsigned long)(GOVERNOR_GAIN * governor->wanted_before))
	{
		/* (the step didn't help. Still over the budget, the next is tried, or
		the top kept: back at a level that refuses the world's passes, the
		view drew its ground without its base maps until the hold ran out.
		Under it, back and held, a cut that costs looks for nothing) */
		if (wanted > (unsigned long)(GOVERNOR_UP * budget))
		{
			if (governor->level < GOVERNOR_LEVELS - 1)
			{
				governor->level++;
				governor->watch_frames = GOVERNOR_WATCH_FRAMES;
			}
			goto told;
		}
		governor->level--;
		governor->hold_frames = GOVERNOR_HOLD_FRAMES;
		governor->held_wanted = wanted;
		goto told;
	}
	if (watched)
		governor->gains[governor->level - 1] = governor->wanted_before - wanted;
	if (wanted > (unsigned long)(GOVERNOR_UP * budget))
	{
		governor->relaxed_frames = 0;
		if (governor->level < GOVERNOR_LEVELS - 1 && !governor->watch_frames && !governor->hold_frames)
		{
			governor->level++;
			governor->watch_frames = GOVERNOR_WATCH_FRAMES;
			governor->wanted_before = wanted;
		}
	}
	else if (governor->level > 0 &&
		wanted + governor->gains[governor->level - 1] < (unsigned long)(GOVERNOR_DOWN * budget))
	{
		if (++governor->relaxed_frames >= GOVERNOR_RELAX_FRAMES)
		{
			governor->level--;
			governor->relaxed_frames = 0;
		}
	}
	else
	{
		governor->relaxed_frames = 0;
	}
told:
	if (governor->level != before && governor_changes++ < GOVERNOR_CHANGES_TOLD)
	{
		printf("halo: PVR: view %d's frame budget level %d (it wanted %lu of %lu KB)\n", view, governor->level,
			wanted / 1024, budget / 1024);
	}
}

/* the TA census's interval in frames, 0 in a build without it (for files
built without the define: dc_xbox_pvr.c's device census) */
int dc_pvr_census_interval(void)
{
#ifdef HALO_DC_TA_CENSUS
	return HALO_DC_TA_CENSUS;
#else
	return 0;
#endif
}

int dc_pvr_budget_level(void)
{
	return governors[pvr.view > 0 ? pvr.view : 0].level;
}
void const *dc_pvr_owner;

#ifdef HALO_DC_TA_CENSUS
/* the census's owners this frame: a shader each, its bytes sent and refused */
#define CENSUS_OWNERS 96
static struct
{
	void const *owner;
	int kind;
	unsigned long bytes;
} census_owners[CENSUS_OWNERS];
static int census_owner_count;

static void census_owner_add(int kind, unsigned long bytes)
{
	int index;

	if (!dc_pvr_owner)
		return;
	for (index = 0; index < census_owner_count; index++)
	{
		if (census_owners[index].owner == dc_pvr_owner && census_owners[index].kind == kind)
		{
			census_owners[index].bytes += bytes;
			return;
		}
	}
	if (census_owner_count < CENSUS_OWNERS)
	{
		census_owners[census_owner_count].owner = dc_pvr_owner;
		census_owners[census_owner_count].kind = kind;
		census_owners[census_owner_count].bytes = bytes;
		census_owner_count++;
	}
}

#if defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N136)
#define N136_PIXELS(p) do { if (n136_current >= 0) halo_dc_n136_pixels[n136_current] += (p); } \
	while (0)
#else
#define N136_PIXELS(p) ((void)0)
#endif
/* The render's cost, by estimate (the census only): what the PVR's ISP and
TSP walk for a frame, which Flycast does not time and a console does
(KOS's render time, the TA's record). Each list's entries in the tiles'
object lists (a strip section of up to 6 triangles, or a triangle, in
each 32-pixel tile its bounding box covers: the ISP sets each up in each
tile), the most in one tile, and the pixels its triangles cover (clipped
to the screen by their box's share of it): an opaque or punch-through
list's are depth-tested by the ISP 32 at a time, a translucent list's
each shaded and blended by the TSP, with no hidden surface removal
(autosort off). moved: the opaque and punch-through draws the buffer had
no room for, drawn in the translucent list (overflow_state) */
#define COST_COLUMNS (640 / 32)
#define COST_ROWS (480 / 32)
static struct
{
	uint16_t tile[DC_PVR_LIST_COUNT][COST_ROWS * COST_COLUMNS];
	unsigned long entries[DC_PVR_LIST_COUNT];
	float pixels[DC_PVR_LIST_COUNT], moved_pixels;
	/* (phase N: the same within the scene's own tiles and rectangle, what a
	view's render would walk if its region array listed only its tiles:
	--view-tiles) */
	unsigned long view_entries[DC_PVR_LIST_COUNT];
	float view_pixels[DC_PVR_LIST_COUNT];
} cost;

/* a section of the list into the tiles its box covers */
static void cost_section(int list, float x0, float y0, float x1, float y1)
{
	int column, row, c0, c1, r0, r1;

	if (!(x1 >= 0.0f && y1 >= 0.0f && x0 < 640.0f && y0 < 480.0f))
		return;
	c0 = x0 > 0.0f ? (int)x0 / 32 : 0;
	r0 = y0 > 0.0f ? (int)y0 / 32 : 0;
	c1 = x1 < 639.0f ? (int)x1 / 32 : COST_COLUMNS - 1;
	r1 = y1 < 479.0f ? (int)y1 / 32 : COST_ROWS - 1;
	for (row = r0; row <= r1; row++)
		for (column = c0; column <= c1; column++)
			cost.tile[list][row * COST_COLUMNS + column]++;
	cost.entries[list] += (unsigned long)((c1 - c0 + 1) * (r1 - r0 + 1));
	{
		int vc0 = pvr.scene_x0 / 32, vc1 = (pvr.scene_x1 - 1) / 32, vr0 = pvr.scene_y0 / 32, vr1 = (pvr.scene_y1 - 1) / 32;

		c0 = c0 > vc0 ? c0 : vc0;
		c1 = c1 < vc1 ? c1 : vc1;
		r0 = r0 > vr0 ? r0 : vr0;
		r1 = r1 < vr1 ? r1 : vr1;
		if (c1 >= c0 && r1 >= r0)
			cost.view_entries[list] += (unsigned long)((c1 - c0 + 1) * (r1 - r0 + 1));
	}
}

/* a triangle's pixels on the screen: its area, times its box's share on
the screen */
static float cost_pixels_in(float ax, float ay, float bx, float by, float cx, float cy, float left, float top,
	float right, float bottom);

/* (and its pixels within the scene's rectangle: cost.view_pixels) */
static float cost_pixels_view(float ax, float ay, float bx, float by, float cx, float cy)
{
	return cost_pixels_in(ax, ay, bx, by, cx, cy, pvr.scene_x0, pvr.scene_y0, pvr.scene_x1, pvr.scene_y1);
}

static float cost_pixels(float ax, float ay, float bx, float by, float cx, float cy)
{
	return cost_pixels_in(ax, ay, bx, by, cx, cy, 0.0f, 0.0f, 640.0f, 480.0f);
}

static float cost_pixels_in(float ax, float ay, float bx, float by, float cx, float cy, float left, float top,
	float right, float bottom)
{
	float area = 0.5f * __builtin_fabsf((bx - ax) * (cy - ay) - (cx - ax) * (by - ay));
	float x0 = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx);
	float x1 = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx);
	float y0 = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy);
	float y1 = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);
	float box = (x1 - x0) * (y1 - y0), visible;

	if (!(box > 0.0f) || !(area == area))
		return 0.0f;
	visible = ((x1 < right ? x1 : right) - (x0 > left ? x0 : left)) *
		((y1 < bottom ? y1 : bottom) - (y0 > top ? y0 : top));
	if (!(visible > 0.0f) || x1 <= left || y1 <= top || x0 >= right || y0 >= bottom)
		return 0.0f;
	return area * (visible < box ? visible / box : 1.0f);
}

static void cost_triangles(const struct dc_pvr_state *state, int moved, const struct dc_pvr_vertex *v,
	unsigned long count)
{
	unsigned long index;

	for (index = 0; index + 2 < count; index += 3, v += 3)
	{
		float pixels = cost_pixels(v[0].x, v[0].y, v[1].x, v[1].y, v[2].x, v[2].y);
		float x0 = v[0].x, x1 = v[0].x, y0 = v[0].y, y1 = v[0].y;
		int k;

		for (k = 1; k < 3; k++)
		{
			x0 = v[k].x < x0 ? v[k].x : x0;
			x1 = v[k].x > x1 ? v[k].x : x1;
			y0 = v[k].y < y0 ? v[k].y : y0;
			y1 = v[k].y > y1 ? v[k].y : y1;
		}
		cost_section(state->list, x0, y0, x1, y1);
		cost.pixels[state->list] += pixels;
		{
			float in_view = cost_pixels_view(v[0].x, v[0].y, v[1].x, v[1].y, v[2].x, v[2].y);

			cost.view_pixels[state->list] += in_view;
			N136_PIXELS(in_view);
		}
		if (moved)
			cost.moved_pixels += pixels;
	}
}

static void cost_strips(const struct dc_pvr_state *state, int moved, const struct dc_native_vertex *vertices,
	const uint16_t *indices, const struct dc_pvr_run *runs, unsigned long run_count)
{
	unsigned long run_index;

	for (run_index = 0; run_index < run_count; run_index++)
	{
		const uint16_t *run = indices + runs[run_index].first;
		unsigned long count = runs[run_index].count, first, k;

		for (first = 0; first + 2 < count; first += 6)
		{
			unsigned long last = first + 7 < count ? first + 7 : count - 1;
			float x0 = vertices[run[first]].x, x1 = x0, y0 = vertices[run[first]].y, y1 = y0;

			for (k = first + 1; k <= last; k++)
			{
				const struct dc_native_vertex *v = &vertices[run[k]];

				x0 = v->x < x0 ? v->x : x0;
				x1 = v->x > x1 ? v->x : x1;
				y0 = v->y < y0 ? v->y : y0;
				y1 = v->y > y1 ? v->y : y1;
			}
			cost_section(state->list, x0, y0, x1, y1);
		}
		for (k = 2; k < count; k++)
		{
			const struct dc_native_vertex *a = &vertices[run[k - 2]], *b = &vertices[run[k - 1]],
				*c = &vertices[run[k]];
			float pixels = cost_pixels(a->x, a->y, b->x, b->y, c->x, c->y);

			cost.pixels[state->list] += pixels;
			{
				float in_view = cost_pixels_view(a->x, a->y, b->x, b->y, c->x, c->y);

				cost.view_pixels[state->list] += in_view;
				N136_PIXELS(in_view);
			}
			if (moved)
				cost.moved_pixels += pixels;
		}
	}
}

/* the frame's cost, said with the census, and cleared */
static void cost_tell(void)
{
	static const char *const list_names[DC_PVR_LIST_COUNT] = { "opaque", "punch-through", "translucent" };
	int list, index;

	for (list = 0; list < DC_PVR_LIST_COUNT; list++)
	{
		unsigned long most = 0;

		for (index = 0; index < COST_ROWS * COST_COLUMNS; index++)
			if (cost.tile[list][index] > most)
				most = cost.tile[list][index];
		printf("halo: render census: %s: %lu tile entries (%lu in the busiest tile), %.2f screens of pixels; "
			"in their scenes' own tiles %lu entries, %.2f screens\n",
			list_names[list], cost.entries[list], most, (double)(cost.pixels[list] / (640.0f * 480.0f)),
			cost.view_entries[list], (double)(cost.view_pixels[list] / (640.0f * 480.0f)));
	}
	printf("halo: render census: moved to the translucent list: %.2f screens of pixels\n",
		(double)(cost.moved_pixels / (640.0f * 480.0f)));
}

static void cost_clear(void)
{
	memset(&cost, 0, sizeof(cost));
}
/* (the cost of each quad of the 2D path, a strip of its own: its box's
tiles once, its area's pixels, on the screen and in the view) */
static void cost_quads(const struct dc_pvr_vertex *vertices, unsigned long quad_count)
{
	unsigned long quad;

	for (quad = 0; quad < quad_count; quad++)
	{
		const struct dc_pvr_vertex *v = &vertices[quad * 4];
		float x0 = v[0].x, x1 = v[0].x, y0 = v[0].y, y1 = v[0].y, area;
		int k;

		for (k = 1; k < 4; k++)
		{
			x0 = v[k].x < x0 ? v[k].x : x0;
			x1 = v[k].x > x1 ? v[k].x : x1;
			y0 = v[k].y < y0 ? v[k].y : y0;
			y1 = v[k].y > y1 ? v[k].y : y1;
		}
		cost_section(DIRECT_LIST, x0, y0, x1, y1);
		area = 0.5f * __builtin_fabsf((v[2].x - v[0].x) * (v[3].y - v[1].y) - (v[3].x - v[1].x) * (v[2].y - v[0].y));
		if (x0 >= 0.0f && y0 >= 0.0f && x1 <= 640.0f && y1 <= 480.0f)
			cost.pixels[DIRECT_LIST] += area;
		else
			cost.pixels[DIRECT_LIST] += cost_pixels(v[0].x, v[0].y, v[1].x, v[1].y, v[2].x, v[2].y) +
				cost_pixels(v[0].x, v[0].y, v[2].x, v[2].y, v[3].x, v[3].y);
		if (!(x0 >= pvr.scene_x0 && y0 >= pvr.scene_y0 && x1 <= pvr.scene_x1 && y1 <= pvr.scene_y1))
			area = cost_pixels_view(v[0].x, v[0].y, v[1].x, v[1].y, v[2].x, v[2].y) +
				cost_pixels_view(v[0].x, v[0].y, v[2].x, v[2].y, v[3].x, v[3].y);
		cost.view_pixels[DIRECT_LIST] += area;
		N136_PIXELS(area);
	}
}
#elif defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N136)
/* PROBE (phase N136): each translucent owner's triangles on the console's own path: their pixels in the scene's
rectangle (each triangle's area times its box's share in it), the 32-pixel tiles each triangle's box covers (what the
ISP walks a triangle at a time), and the pixels of triangles over 5% of the rectangle (a big sprite's) */
/* (the structure base pass's pixels by the path that sent them: runs, crossings kernel, triangles, strips) */
float halo_dc_n136_base_by_source[4];
static int n136_source;
static void n136_triangle(float ax, float ay, float bx, float by, float cx, float cy)
{
	float left = pvr.scene_x0, top = pvr.scene_y0, right = pvr.scene_x1, bottom = pvr.scene_y1;
	float area = 0.5f * __builtin_fabsf((bx - ax) * (cy - ay) - (cx - ax) * (by - ay));
	float x0 = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx);
	float x1 = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx);
	float y0 = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy);
	float y1 = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);
	float box = (x1 - x0) * (y1 - y0), w, h, pixels;
	int c0, c1, r0, r1;

	if (n136_current < 0 || !(box > 0.0f) || !(area == area) || x1 <= left || y1 <= top || x0 >= right ||
		y0 >= bottom)
		return;
	w = (x1 < right ? x1 : right) - (x0 > left ? x0 : left);
	h = (y1 < bottom ? y1 : bottom) - (y0 > top ? y0 : top);
	if (w * h >= box)
		pixels = area;
	else
	{
		/* (past the rectangle: the triangle clipped to it, an edge at a time, its area exactly) */
		float px[10], py[10], qx[10], qy[10];
		int n = 3, edge, i;

		px[0] = ax; py[0] = ay; px[1] = bx; py[1] = by; px[2] = cx; py[2] = cy;
		for (edge = 0; edge < 4 && n > 0; edge++)
		{
			int m = 0;

			for (i = 0; i < n; i++)
			{
				int j = (i + 1) % n;
				float di = edge == 0 ? px[i] - left : edge == 1 ? right - px[i] : edge == 2 ? py[i] - top : bottom - py[i];
				float dj = edge == 0 ? px[j] - left : edge == 1 ? right - px[j] : edge == 2 ? py[j] - top : bottom - py[j];

				if (di >= 0.0f && m < 10)
				{
					qx[m] = px[i];
					qy[m++] = py[i];
				}
				if ((di >= 0.0f) != (dj >= 0.0f) && m < 10)
				{
					float t = di / (di - dj);

					qx[m] = px[i] + t * (px[j] - px[i]);
					qy[m++] = py[i] + t * (py[j] - py[i]);
				}
			}
			for (i = 0; i < m; i++)
			{
				px[i] = qx[i];
				py[i] = qy[i];
			}
			n = m;
		}
		pixels = 0.0f;
		for (i = 0; i < n; i++)
			pixels += px[i] * py[(i + 1) % n] - px[(i + 1) % n] * py[i];
		pixels = 0.5f * __builtin_fabsf(pixels);
	}
	c0 = (int)(x0 > left ? x0 : left) >> 5;
	c1 = (int)((x1 < right ? x1 : right) - 1.0f) >> 5;
	r0 = (int)(y0 > top ? y0 : top) >> 5;
	r1 = (int)((y1 < bottom ? y1 : bottom) - 1.0f) >> 5;
	halo_dc_n136_pixels[n136_current] += pixels;
	if (halo_dc_n136_owners[n136_current].kind == DC_PVR_KIND_ENVIRONMENT_BASE)
		halo_dc_n136_base_by_source[n136_source] += pixels;
	halo_dc_n136_tiles[n136_current] += (float)((c1 - c0 + 1) * (r1 - r0 + 1));
	if (pixels > 0.05f * (right - left) * (bottom - top))
		halo_dc_n136_big[n136_current] += pixels;
}

static void n136_triangles(const struct dc_pvr_vertex *v, unsigned long count)
{
	unsigned long index;

	n136_source = 2;
	for (index = 0; n136_current >= 0 && index + 2 < count; index += 3, v += 3)
		n136_triangle(v[0].x, v[0].y, v[1].x, v[1].y, v[2].x, v[2].y);
}

static void n136_strips(const struct dc_native_vertex *vertices, const uint16_t *indices, const struct dc_pvr_run *runs,
	unsigned long run_count)
{
	unsigned long r, k;

	n136_source = 3;
	for (r = 0; n136_current >= 0 && r < run_count; r++)
	{
		const uint16_t *run = indices + runs[r].first;

		for (k = 2; k < runs[r].count; k++)
			n136_triangle(vertices[run[k - 2]].x, vertices[run[k - 2]].y, vertices[run[k - 1]].x,
				vertices[run[k - 1]].y, vertices[run[k]].x, vertices[run[k]].y);
	}
}

static void n136_quads(const struct dc_pvr_vertex *v, unsigned long quad_count)
{
	unsigned long q;

	for (q = 0; n136_current >= 0 && q < quad_count; q++, v += 4)
	{
		n136_triangle(v[0].x, v[0].y, v[1].x, v[1].y, v[2].x, v[2].y);
		n136_triangle(v[0].x, v[0].y, v[2].x, v[2].y, v[3].x, v[3].y);
	}
}

/* (a floor kernel's emission: its runs' byte indices into the staged positions) */
static void n136_fk(const struct dc_fk_emit *e)
{
	unsigned long r, k;

	n136_source = 0;
	for (r = 0; n136_current >= 0 && r < e->run_count; r++)
	{
		const uint8_t *b = e->runs[r].first;

		for (k = 2; k < e->runs[r].count; k++)
		{
			const struct dc_fk_stage *p = &e->staging[b[k - 2] & 0x7f], *q = &e->staging[b[k - 1] & 0x7f],
				*t = &e->staging[b[k] & 0x7f];

			n136_triangle(p->x, p->y, q->x, q->y, t->x, t->y);
			halo_dc_n136_run_triangles++;
			if ((p->outcode | q->outcode | t->outcode) & DC_FK_OUTCODE_NEAR)
				halo_dc_n136_runs_near++;
		}
	}
}
#ifdef HALO_DC_CROSSINGS_KERNEL_SEND
/* (the crossings' clipped triangles, as their kernel writes them: emitted once more into a buffer and read) */
static void n136_crossings(const struct dc_fk_crossings *crossings, unsigned long count)
{
	static uint32_t lines[64 * 6 * 8] __attribute__((aligned(32)));
	struct dc_fk_crossings copy = *crossings;
	unsigned long index;

	if (n136_current < 0 || count > 64 * 6)
		return;
	n136_source = 1;
	copy.sq = (uintptr_t)lines;
	dc_fk_crossings_emit(&copy);
	for (index = 0; index + 2 < count; index += 3)
	{
		const float *a = (const float *)&lines[index * 8 + 1], *b = (const float *)&lines[index * 8 + 9],
			*c = (const float *)&lines[index * 8 + 17];

		n136_triangle(a[0], a[1], b[0], b[1], c[0], c[1]);
		halo_dc_n136_crossings[n136_current]++;
#ifdef HALO_DC_PROBE_N136_DUMP
		if (pvr.frames == 520 || pvr.frames == 521)
			printf("n136x: f=%lu own=%ld %.1f,%.1f,%.4f %.1f,%.1f,%.4f %.1f,%.1f,%.4f\n", (unsigned long)pvr.frames,
				n136_current, (double)a[0], (double)a[1], (double)a[2], (double)b[0], (double)b[1], (double)b[2],
				(double)c[0], (double)c[1], (double)c[2]);
#endif
	}
}
#define N136_CROSSINGS(crossings, count) n136_crossings(crossings, count)
#endif
#define cost_quads(vertices, quad_count) n136_quads(vertices, quad_count)
#define cost_triangles(state, moved, vertices, count) n136_triangles(vertices, count)
#define cost_strips(state, moved, vertices, indices, runs, run_count) n136_strips(vertices, indices, runs, run_count)
#define dc_fk_emit(e) (n136_fk(e), dc_fk_emit(e))
#define N136_FK_PAIR(pair) n136_fk(&(pair)->ta)
#else
#define cost_quads(vertices, quad_count) ((void)0)
#define cost_triangles(state, moved, vertices, count) ((void)0)
#define cost_strips(state, moved, vertices, indices, runs, run_count) ((void)0)
#endif
#ifndef N136_FK_PAIR
#define N136_FK_PAIR(pair) ((void)0)
#endif

/* ---------- views

Split screen (the project plan D5): the game draws each player's view whole, one
after another, then the overlays across the screen.

Each view is a scene of its own, with the whole TA budget: one scene held
four views' first-person weapons and skies and not their ground (the log,
the project log, "Phase 1"). A view's scene is rendered into the frame being
made, in screen coordinates, with the render's pixel clip set to the view's
rectangle (KOS's pclip, which it gives every render): exact to the pixel,
so the views are the game's own layout. The views' renders are not shown
(render_done); the last view's shows the frame. The overlays (split
screen's dividers, the debug text) are drawn by each view in its own
rectangle (scene_end), and the game's own are dropped. Each view has its
own governor.

(The views in one scene, each clipped to its tiles by the TA's user tile
clip with a share of the TA budget by its area, are commit 2b63d4b: the
census of 2026-10-19 measured them, and Flycast clipped a view's scene to
whole tiles when its draws also had the tile clip.) */

/* the renders a frame's scenes made, in order: whether each is a view's,
not shown (render_done) */
static volatile struct
{
	unsigned long submitted, done;
	unsigned char held[8];
#ifdef FLICKER_FILTER
	unsigned char partial[8]; /* a view smaller than the screen (its region array a rectangle) */
#endif
} renders;

/* (in the ASIC's interrupt) the scene the TA ran out of room for
(ta_frame_drop) is not rendered: no render-done of it comes. It is the
last submitted (the next waits for the TA), and its place is passed */
#define RENDER_DROPPED 2
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
/* (a texture scene's render: dc_pvr_texture_scene_begin) the pixels it
writes, RGB565 or ARGB4444, dithered (render_format) */
#define RENDER_TEXTURE_RGB565 3
#define RENDER_TEXTURE_ARGB4444 4

/* the render's pixels by its scene (FB_W_CTRL): a texture scene's its
texture's format, else KOS's video mode's (render_format_screen). Changed
only while no render runs (in the interrupt: a render's end before KOS
starts the next, or a list's end with none running), so the render it is
set for is the next to start: the oldest not yet done */
static void render_format(void)
{
	unsigned long next = renders.done;
	int kind = 0;
	uint32_t value = render_format_screen;

	while (next != renders.submitted && renders.held[next & 7] == RENDER_DROPPED)
		next++;
	if (next != renders.submitted)
		kind = renders.held[next & 7];
	/* (the packing, bits 2-0: 1 RGB565, 2 ARGB4444; bit 3 dither) */
	if (kind == RENDER_TEXTURE_RGB565)
		value = (render_format_screen & ~0xfu) | 0x9u;
	else if (kind == RENDER_TEXTURE_ARGB4444)
		value = (render_format_screen & ~0xfu) | 0xau;
	PVR_SET(PVR_FB_CFG_2, value);
}
#endif

#ifdef FLICKER_FILTER
/* the scaler for the next render to start (as render_format: changed only while no render runs) */
static void render_scaler(void)
{
	unsigned long next = renders.done;
	int on = 1;
	uint32_t value = flicker_scaler_kos;

	if ((flicker_scaler_kos & 0xffffu) == 0x400u)
		return;
	while (next != renders.submitted && renders.held[next & 7] == RENDER_DROPPED)
		next++;
	if (flicker_mode == 2)
		on = 0;
	else if (flicker_mode == 1 && next != renders.submitted)
		on = renders.held[next & 7] <= 1 && !renders.partial[next & 7];
	if (!on)
		value = (flicker_scaler_kos & ~0xffffu) | 0x400u;
#ifdef HALO_DC_MENU_SUPERSAMPLE
	/* port: phase MF (D188): the menu's supersampling keeps the scaler's FSAA bit. Without it the PVR writes the 1280-wide
	render out whole into the 640-wide frame and past it, over the textures' heap (found in Flycast's onethree walk on
	an interlaced cable, 2026-11-19: KOS's video memory allocator faulting at the first game's load) */
	if (dc_pvr_x_scale == 2)
		value |= PVR_SCALER_CFG_FSAA;
#endif
	PVR_SET(PVR_SCALER_CFG, value);
}
#endif

static void render_dropped(void)
{
	if (renders.submitted)
		renders.held[(renders.submitted - 1) & 7] = RENDER_DROPPED;
}

/* KOS's render-done interrupt (pvr_int_handler), for a view's render that
isn't shown: as a render to a texture, which KOS doesn't flip to, and
after which it starts the next view's render at once */
static void render_done(uint32_t code, void *data)
{
	while (renders.done != renders.submitted && renders.held[renders.done & 7] == RENDER_DROPPED)
		renders.done++;
#ifdef HALO_DC_PROBE_N132
	n132_event(N132_RENDER_START, 0, pvr_state.rnd_start_time);
	n132_event(N132_RENDER_DONE, renders.done != renders.submitted ? renders.held[renders.done & 7] : 255, 0);
#endif
	if (renders.done != renders.submitted)
	{
		if (renders.held[renders.done & 7])
			pvr_state.was_to_texture = 1;
		renders.done++;
	}
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	/* (the render ended: the next one's pixels, before KOS starts it) */
	render_format();
#endif
#ifdef FLICKER_FILTER
	render_scaler();
#endif
	pvr_int_handler(code, data);
}

static __attribute__((cold)) void scene_end(int held);

/* the view being drawn becomes this frame's next, or the one it was (cold:
once a view) */
static __attribute__((cold)) void view_enter(void)
{
	struct view *view;
	int index;

	for (index = 0; index < pvr.view_count; index++)
	{
		view = &pvr.views[index];
		if (view->x0 == pvr.view_x0 && view->y0 == pvr.view_y0 && view->x1 == pvr.view_x1 && view->y1 == pvr.view_y1)
			break;
	}
	if (index == pvr.view_count)
	{
		if (pvr.view_count == VIEWS)
			index = VIEWS - 1;
		else
			pvr.view_count++;
		view = &pvr.views[index];
		view->x0 = pvr.view_x0;
		view->y0 = pvr.view_y0;
		view->x1 = pvr.view_x1;
		view->y1 = pvr.view_y1;
		view->used = view->refused = view->late = view->refused_world = 0;
		view->late_last = pvr.late_last[index];
	}
	pvr.view = index;
	governor_apply(index);
#ifdef HALO_DC_PVR_PASS_LEAN
	if (OPTIONAL_HOLD)
		pvr.optional_room = optional_room_view();
#endif
}

#ifdef HALO_DC_TRANSPARENT_COMPOSITE
void (*dc_pvr_frame_textures)(void);
static unsigned long frame_textures_frame = (unsigned long)-1;
#endif

__attribute__((cold)) void dc_pvr_view(int x0, int y0, int x1, int y1)
{
	int split;

	BEFORE();
	dc_pvr_initialize();
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	/* (the frame's texture scenes, before its first view's: late in the
	frame, the last frame's renders done) */
	if (dc_pvr_frame_textures && !pvr.scene_open && frame_textures_frame != pvr.frames)
	{
		frame_textures_frame = pvr.frames;
		dc_pvr_frame_textures();
	}
#endif
#ifdef DC_DEAD_VIEW_BUILT
	/* port: (phase DV's DV-F, render.c) a frozen dead view's scene: its HUD message band's rows only, so the rest of its
	quadrant keeps the picture its last scenes left in both frame buffers */
	if (dc_dead_view_hud_only && dc_dead_view_band_y0 >= 0)
	{
		y0 = y0 > dc_dead_view_band_y0 ? y0 : dc_dead_view_band_y0;
		y1 = y1 < dc_dead_view_band_y1 ? y1 : dc_dead_view_band_y1;
	}
#endif
	x0 = x0 < 0 ? 0 : x0;
	y0 = y0 < 0 ? 0 : y0;
	x1 = x1 > SCREEN_WIDTH ? SCREEN_WIDTH : x1;
	y1 = y1 > SCREEN_HEIGHT ? SCREEN_HEIGHT : y1;
	if (x1 <= x0 || y1 <= y0)
		return;
	if (pvr.view >= 0 && x0 == pvr.view_x0 && y0 == pvr.view_y0 && x1 == pvr.view_x1 && y1 == pvr.view_y1)
		return;
	/* (a view smaller than the screen) */
	split = !(x0 == 0 && y0 == 0 && x1 == SCREEN_WIDTH && y1 == SCREEN_HEIGHT);
	/* (a scene per view: the last view's scene ends, unshown, as the next
	view begins; at the overlays after the views, it shows the frame) */
	if (split)
	{
		if (pvr.scene_open)
			scene_end(1);
		pvr.scenes = 1;
		pvr.dropping = 0;
	}
	else if (pvr.scenes)
	{
		if (pvr.scene_open)
			scene_end(0);
		pvr.dropping = 1;
	}
	pvr.view_x0 = (short)x0;
	pvr.view_y0 = (short)y0;
	pvr.view_x1 = (short)x1;
	pvr.view_y1 = (short)y1;
	view_enter();
#ifdef HALO_DC_PROBE_N133
	n132_event(N133_VIEW, (pvr.view & 0xff) | (split ? 0x100 : 0), 0);
#endif
}

static int optional_kind(int kind)
{
	return kind == DC_PVR_KIND_ENVIRONMENT_DETAIL || kind == DC_PVR_KIND_ENVIRONMENT_REFLECTION;
}

/* the room the view being drawn keeps from its optional passes (OPTIONAL_RESERVE; with --optional-hold, more in a
view that came near its budget last frame) */
static unsigned long optional_room_view(void)
{
	unsigned long room = pvr.budget_world - pvr.budget_optional;

	/* (a held view's optional passes all refused: they are drawn early in a view, a meshlet's passes before the
	next's, so a reserve kept near the end finds them already sent (the first try, 2026-11-15: the same refusals)) */
	if (OPTIONAL_HOLD && pvr.view >= 0 && optional_extra[pvr.view])
		room = pvr.budget_whole;
	return room;
}

static int late_kind(int kind)
{
	return kind == DC_PVR_KIND_DEVICE || kind == DC_PVR_KIND_DEVICE_RECIPE || kind == DC_PVR_KIND_CLEAR ||
		kind == DC_PVR_KIND_MODEL_FIRST_PERSON || kind == DC_PVR_KIND_OTHER;
}

/* What the TA writes into its vertex buffer for a strip of count vertices,
by estimate: it cuts a strip into sections of at most 6 triangles, each
its polygon's three words (ISP/TSP, TSP, texture control) and its
vertices, the two it shares with the section before again: X, Y and Z,
U and V (32 bits each), the base color, and the offset color when the
polygon has one. A long strip of 32-byte vertices takes 6 to 23% more
than it sends; a triangle of its own, less */
static unsigned long parameter_vertex(const struct dc_pvr_state *state)
{
	return 4 * (3 + (state->texture.texels ? 2 : 0) + 1 + (state->offset_color ? 1 : 0));
}

static unsigned long strip_parameters(unsigned long vertex, unsigned long count)
{
	unsigned long sections;

	if (count < 3)
		return 0;
	sections = (count - 2 + 5) / 6;
	return sections * 12 + (count + 2 * (sections - 1)) * vertex;
}

#ifdef HALO_DC_SETUP_AT_LOAD
const struct dc_pvr_runs_measure *dc_pvr_measured;

/* strip_parameters is linear in the vertex's size: a run's parameters are
sections * 12 + (count + 2 (sections - 1)) * vertex, so a meshlet's runs'
are fixed + per_vertex * vertex whatever the pass */
static void measure_add(struct dc_pvr_runs_measure *measure, unsigned long count)
{
	unsigned long sections;

	measure->total += count;
	if (count < 3)
		return;
	/* (strip_parameters' (count + 3) / 6 as a multiply: the division was a
	library call here, exact to 131,072, past MAXIMUM_DRAW_VERTICES) */
	sections = ((count + 3) * 43691UL) >> 18;
	measure->fixed += sections * 12;
	measure->per_vertex += count + 2 * (sections - 1);
}

void dc_pvr_runs_measure(struct dc_pvr_runs_measure *measure, const struct dc_pvr_run *runs, unsigned long run_count)
{
	unsigned long index;

	measure->runs = runs;
	measure->run_count = run_count;
	measure->total = measure->fixed = measure->per_vertex = 0;
	for (index = 0; index < run_count; index++)
	{
		if (runs[index].count)
			measure_add(measure, runs[index].count + (runs[index].first & 1));
	}
}
#endif

static int validate(const struct dc_pvr_state *state, unsigned long vertex_count, unsigned long bytes,
	unsigned long parameters, const void *caller)
{
	/* (the frame's TA parameters so far, by estimate, scaled to what the
	console's TA has needed of it: what its vertex buffer holds, not the
	bytes sent, which a frame of long strips passes) */
	unsigned long frame = pvr.parameters;
	const char *why = NULL;
	int kind = pvr.sky ? DC_PVR_KIND_SKY : (dc_pvr_kind >= 0 && dc_pvr_kind < DC_PVR_KIND_COUNT ? dc_pvr_kind : 0);
	struct view *view;
	unsigned long late;

#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab && state->list == DIRECT_LIST && !ab_fits(bytes))
		return 0;
#endif

	if (pvr.view < 0)
		view_enter();
	view = &pvr.views[pvr.view];
#if defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N132_DROP)
	/* (the probe's class left out of this scene: not drawn, not counted, not said) */
	if (n132_dropped(kind, state->list))
		return 0;
#endif
#if defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N136)
	/* (the probe's owner left out of this scene at random: not drawn, not counted, not said) */
	n136_current = -1;
	if (state->list == DC_PVR_LIST_TRANSLUCENT && n136_dropped(kind, caller, vertex_count, bytes))
		return 0;
#endif
	/* (the world stops short of what the late kinds, the HUD, the first
	person, 2D and clears, have still to draw, so a full view never loses
	them: the view's last frame's late parameters less what they drew so
	far, and LATE_MARGIN; LATE_RESERVE with no last frame. The first person
	is drawn before the world: kept back again from the world as if still to
	come, it held a 2-player view's world 132 KB short, refusing its base
	maps) */
	late = !view->late_last ? pvr.budget_whole - pvr.budget_world :
		(view->late_last > view->late ? view->late_last - view->late : 0) + LATE_MARGIN * 256 / ta.scale;
	if (vertex_count > MAXIMUM_DRAW_VERTICES)
		why = "too many vertices for one draw";
	else if (frame + parameters > pvr.budget_whole)
		why = "the frame's TA vertex buffer is full";
	else if (!late_kind(kind) && frame + parameters + late > pvr.budget_whole)
		why = "the world's share of the frame is full";
	else if (optional_kind(kind) && frame + parameters + late + optional_room_view() > pvr.budget_whole)
		why = "the frame's room for optional passes is full";
#ifdef HALO_DC_TA_CENSUS
	census_owner_add(kind, bytes);
#endif
	if (!why)
	{
		pvr.kind_bytes[kind] += bytes;
		pvr.kind_vertices[kind] += vertex_count;
		pvr.parameters += parameters;
		view->used += parameters;
		if (late_kind(kind))
			view->late += parameters;
		return 1;
	}
	pvr.kind_refused[kind] += bytes;
	pvr.parameters_refused += parameters;
	view->refused += parameters;
	/* (a world pass refused, not an optional one: the beige of a refused
	base map, which the project plan section 4 counts a console failure) */
	if (!optional_kind(kind))
	{
		dc_bench_add(DC_BENCH_PASSES_REFUSED, 1);
		view->refused_world += parameters;
	}
	pvr.refused_frame++;
	if (pvr.refused_total++ < REFUSALS_TOLD)
		printf("halo: PVR: a draw refused (%s): list %d, %lu vertices, %lu bytes (%lu of TA parameters), the "
			"frame's parameters at %lu of %lu KB (est.), from %p\n", why, state->list, vertex_count, bytes, parameters,
			frame / 1024, pvr.budget_whole / 1024, caller);
	return 0;
}

#ifdef HALO_DC_PVR_PASS_LEAN
/* port: dc_pvr's work a pass made small (N30's resize of N18's Deferred,
build.py --pvr-pass-lean). A pass's validate ran 660 cycles at 4 views for
its 144 instructions, its lines out of the caches each pass (the kernels'
run between): validate_lean accepts in a few lines, the late margin's
division made once a scene, the kinds' classes by a mask, and anything
else, a refusal or the frame's first view, is validate's own. The same
answer and the same counts as validate, always */
#ifdef HALO_DC_PVR_PASS_LEAN_AB
#define PASS_LEAN DC_AB3(DC_AB3_PVR_PASS_LEAN)
#else
#define PASS_LEAN 1
#endif

#define LATE_KINDS (1UL << DC_PVR_KIND_DEVICE | 1UL << DC_PVR_KIND_DEVICE_RECIPE | 1UL << DC_PVR_KIND_CLEAR | \
	1UL << DC_PVR_KIND_MODEL_FIRST_PERSON | 1UL << DC_PVR_KIND_OTHER)
#define OPTIONAL_KINDS (1UL << DC_PVR_KIND_ENVIRONMENT_DETAIL | 1UL << DC_PVR_KIND_ENVIRONMENT_REFLECTION)

static int validate_lean(const struct dc_pvr_state *state, unsigned long vertex_count, unsigned long bytes,
	unsigned long parameters, const void *caller)
{
	unsigned long need = pvr.parameters + parameters, class, late;
	struct view *view;
	int kind;

#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab && state->list == DIRECT_LIST && !ab_fits(bytes))
		return 0;
#endif
	if (!PASS_LEAN || pvr.view < 0 || !pvr.late_margin || vertex_count > MAXIMUM_DRAW_VERTICES ||
		need > pvr.budget_whole || N132_DROPPING)
	{
		return validate(state, vertex_count, bytes, parameters, caller);
	}
	kind = pvr.sky ? DC_PVR_KIND_SKY : (unsigned)dc_pvr_kind < DC_PVR_KIND_COUNT ? dc_pvr_kind : 0;
	class = 1UL << kind;
	view = &pvr.views[pvr.view];
	if (!(class & LATE_KINDS))
	{
		late = !view->late_last ? pvr.late_none :
			(view->late_last > view->late ? view->late_last - view->late : 0) + pvr.late_margin;
		if (need + late > pvr.budget_whole ||
			((class & OPTIONAL_KINDS) && need + late + pvr.optional_room > pvr.budget_whole))
		{
			return validate(state, vertex_count, bytes, parameters, caller);
		}
	}
	else
		view->late += parameters;
#ifdef HALO_DC_TA_CENSUS
	census_owner_add(kind, bytes);
#endif
	pvr.kind_bytes[kind] += bytes;
	pvr.kind_vertices[kind] += vertex_count;
	pvr.parameters = need;
	view->used += parameters;
	return 1;
}

/* (every draw's from here on) */
#define validate validate_lean
#endif

#ifdef HALO_DC_VALIDATE_PVR
/* (a position on the screen further out than this is not a real draw's:
the TA bins it, Flycast's renderer drops it) */
#define VERTEX_FAR 65536.0f

static int vertex_valid(float x, float y, float z, const void *caller)
{
	static unsigned long told, frame = ~0UL, refused;

	if (__builtin_isfinite(x) && __builtin_isfinite(y) && __builtin_isfinite(z) && z > 0.0f &&
		x > -VERTEX_FAR && x < VERTEX_FAR && y > -VERTEX_FAR && y < VERTEX_FAR)
		return 1;
	/* (the first of each frame's, and how many the frame had before it) */
	if (frame != pvr.frames && told++ < 200)
		printf("halo: PVR: a vertex refused at frame %lu: %.0f %.0f %f (kind %d, from %p; %lu in frame %lu)\n",
			pvr.frames, (double)x, (double)y, (double)z, dc_pvr_kind, caller, refused, frame);
	if (frame != pvr.frames)
		refused = 0;
	frame = pvr.frames;
	refused++;
	return 0;
}
#endif

#ifdef HALO_DC_SQ_HOLD
/* port: the store queues held across a floor batch's run (build.py
--sq-hold, N19's item loops): KOS's lock, its mutex and genwait, taken
once a run and not once a draw, each draw pointing QACR where it writes.
A thread of a higher priority waiting for them (the sound stream's) is let
through after the draw it waited on, as without the hold. A hold within a
hold is the outer's. The waits for the DMA and the last render give it up */

static inline void sq_point(const void *dest)
{
	uint32_t bits = ((uintptr_t)dest >> 24) & 0x1c;

	*(volatile uint32_t *)0xff000038 = bits;
	*(volatile uint32_t *)0xff00003c = bits;
}

/* (a waiter raised this thread's priority to its: the lock given up, the
waiter run, and the lock taken again) */
static void sq_held_yield(void)
{
	kthread_t *self = thd_get_current();

	if (self->prio == self->real_prio)
		return;
	sq_unlock();
	dc_bench_detail_begin(DC_BENCH_YIELD);
	thd_pass();
	dc_bench_detail_end(DC_BENCH_YIELD);
	sq_lock((void *)PVR_TA_INPUT);
}

void dc_pvr_sq_hold(void)
{
	if (sq_held)
	{
		sq_held++;
		return;
	}
	/* (the frame's scene begun first: its wait for the last render is
	not held) */
	if (!pvr.dropping)
		scene_begin();
	sq_lock((void *)PVR_TA_INPUT);
	sq_held = 1;
}

void dc_pvr_sq_release(void)
{
	kthread_t *self = thd_get_current();
	int waited = self->prio != self->real_prio;

	if (!sq_held || --sq_held)
		return;
	sq_unlock();
	if (waited)
		thd_pass();
}
#endif

#ifdef HALO_DC_LISTS_BUFFERED
static uintptr_t memory_begin(void *dest);
static void memory_end(void);

/* (phase N132B; dc_xbox_pvr.c: before a texture's video memory is reused) with the CPU a scene ahead of the TA, the render of the
scene before the last may still be reading it: waited for, the last scene's render the only one left to run */
void dc_pvr_render_barrier(void)
{
	int tries = 0;

	if (!dc_pvr_lists_ahead)
		return;
	while (renders.done + 1 < renders.submitted && tries++ < 200)
	{
		SQ_HELD_WAIT_BEGIN();
		if (pvr_state.render_busy)
			pvr_wait_render_done();
		else
			thd_sleep(1);
		SQ_HELD_WAIT_END();
	}
}

/* (phase N132B) the bytes the open direct section has written to the buffer so far */
static inline unsigned long ab_pending(void)
{
	return ab_open ? (unsigned long)(pvr_dr_addr + 32 - ab_first) : 0;
}

/* (phase N132B) whether a draw of bytes more still fits the open scene's room, and its list's runs the segments */
static int ab_fits(unsigned long bytes)
{
	if (pvr.buffered + ab_pending() + bytes > pvr.limit || pvr.segment_count + 2 > SEGMENTS)
	{
		ab_refused++;
		list_full(DIRECT_LIST);
		return 0;
	}
	return 1;
}

/* (phase N132B) a direct section's bytes, written to the buffer where it left off, as the translucent list's run */
static void ab_commit(unsigned long bytes)
{
	struct segment *segment;

	if (!bytes)
		return;
	segment = pvr.segment_count ? &pvr.segments[pvr.segment_count - 1] : NULL;
	if (!segment || segment->list != DIRECT_LIST)
	{
		segment = &pvr.segments[pvr.segment_count++];
		segment->offset = pvr.buffered;
		segment->bytes = 0;
		segment->list = DIRECT_LIST;
	}
	segment->bytes += bytes;
	pvr.buffered += bytes;
}
#endif

/* the store queues pointed at the TA, for a direct draw (or, with --lists-buffered's scenes, at the buffer, a line after the
last) */
static void direct_begin(void)
{
	dc_bench_detail_begin(DC_BENCH_DIRECT);
#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab)
	{
		ab_first = memory_begin(pvr.buffer + pvr.buffered);
		ab_open = 1;
		pvr_dr_addr = (uint32_t)(ab_first - 32);
		dr_inc = 32;
		dr_xor = 0;
		return;
	}
#endif
#ifdef HALO_DC_SQ_HOLD
	if (sq_held)
	{
		sq_point((void *)PVR_TA_INPUT);
		return;
	}
#endif
	dc_bench_detail_begin(DC_BENCH_SQ_WAIT);
	sq_lock((void *)PVR_TA_INPUT);
	dc_bench_detail_end(DC_BENCH_SQ_WAIT);
}

/* (and the sound thread, of a higher priority, run at once if it waited
for them: the wait raised this thread's priority to its) */
static void direct_end(void)
{
	kthread_t *self;
	int waited;

#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab)
	{
		unsigned long bytes = ab_pending();

		ab_open = 0;
		dr_inc = 0;
		dr_xor = 32;
		pvr_dr_addr = MEM_AREA_SQ_BASE;
		memory_end();
		ab_commit(bytes);
		dc_bench_detail_end(DC_BENCH_DIRECT);
		return;
	}
#endif
#ifdef HALO_DC_SQ_HOLD
	if (sq_held)
	{
		dc_bench_detail_end(DC_BENCH_DIRECT);
		sq_held_yield();
		return;
	}
#endif
	self = thd_get_current();
	waited = self->prio != self->real_prio;
	sq_unlock();
	dc_bench_detail_end(DC_BENCH_DIRECT);
	if (waited)
	{
		dc_bench_detail_begin(DC_BENCH_YIELD);
		thd_pass();
		dc_bench_detail_end(DC_BENCH_YIELD);
	}
}

void dc_pvr_background(uint32_t argb)
{
	BEFORE();
	dc_pvr_initialize();
	pvr_set_bg_color(((argb >> 16) & 0xff) / 255.0f, ((argb >> 8) & 0xff) / 255.0f, (argb & 0xff) / 255.0f);
}

void dc_pvr_alpha_reference(unsigned long reference)
{
	pvr.alpha_reference = reference > 255 ? 255 : reference;
}

typedef uint32_t __attribute__((may_alias)) word_t;

/* port: phase N134's PS (build.py --pvr-state-words, or --sw4-ab's window, DC_AB4 bit 22): a state compared with a kept
one by its words, not by memcmp's byte loop (N113: 157 cycles a call, 500-630 calls a frame). The same bytes compared,
padding included, so the same answers */
#if defined(HALO_DC_PVR_STATE_WORDS) || defined(HALO_DC_SW4_AB)
_Static_assert(sizeof(struct dc_pvr_state) % 4 == 0 && __alignof__(struct dc_pvr_state) >= 4,
	"a state is compared by its words");
static inline int state_words_equal(const struct dc_pvr_state *a, const struct dc_pvr_state *b)
{
	const word_t *x = (const word_t *)a, *y = (const word_t *)b;
	unsigned long index;

	for (index = 0; index < sizeof(struct dc_pvr_state) / 4; index++)
	{
		if (x[index] != y[index])
			return 0;
	}
	return 1;
}
#ifdef HALO_DC_SW4_AB
#define STATE_EQUAL(a, b) (DC_AB4(DC_AB4_PVR_STATE_WORDS) ? state_words_equal((a), (b)) : \
	memcmp((a), (b), sizeof(struct dc_pvr_state)) == 0)
#else
#define STATE_EQUAL(a, b) state_words_equal((a), (b))
#endif
#else
#define STATE_EQUAL(a, b) (memcmp((a), (b), sizeof(struct dc_pvr_state)) == 0)
#endif

#ifdef HALO_DC_SETUP_AT_LOAD
/* the frame's compiled states (dc_pvr_state_compiled): each with its
header, found by a hash of its bytes; none replaced within a frame, so a
pointer a draw holds stays its state's */
#define COMPILED_STATES 256
#define COMPILED_SLOTS 512

struct compiled_entry
{
	struct dc_pvr_state state;
	pvr_poly_hdr_t header;
};

/* (the entries from the heap when first wanted: the image's room is the
fixed regions') */
static struct
{
	struct compiled_entry *entries;
	uint16_t slots[COMPILED_SLOTS];
	unsigned long count, frame;
} compiled = { .frame = ~0UL };

static void header_make(const struct dc_pvr_state *state, pvr_poly_hdr_t *header);

/* port: (phase HK, build.py --headers-kept; N201's design, an internal note) the table kept from frame
to frame while it has room, emptied at a frame's start only once full. A header is made from its state's words alone
(header_make: the state's fields, the constant lists[] and formats[], KOS's pvr_poly_cxt_txr / _col and
pvr_poly_compile, which read their arguments only), so the same words make the same header in any frame: a texture
freed, reloaded or moved, a palette bank changed, a map unloaded, change a state's words (its texels, size, format,
bank), never a kept header's meaning. None is replaced within a frame, so a pointer a draw holds stays its state's, as
before. --hk-start N: the one binary's start-up variable (0 off, 1 on) for the console A/B */
#if defined(HALO_DC_HK_START)
volatile int halo_dc_hk_mode = HALO_DC_HK_START; /* (volatile: a constant would fold one side's code away) */
#define HK_ON (halo_dc_hk_mode != 0)
#elif defined(HALO_DC_HEADERS_KEPT) || defined(HALO_DC_HEADERS_KEPT_CHECK)
#define HK_ON 1
#else
#define HK_ON 0
#endif

#ifdef HALO_DC_HEADERS_KEPT_CHECK
static unsigned long hk_hits, hk_differ, hk_kept, hk_emptied;

/* (--headers-kept-check) a hit's header made again and compared: the words pvr_poly_compile writes, cmd and mode1-3,
and a modifier volume's inside pair; the rest is left unwritten for these headers, as before */
static void hk_check(const struct dc_pvr_state *state, const pvr_poly_hdr_t *kept)
{
	pvr_poly_hdr_t again;

	header_make(state, &again);
	hk_hits++;
	if (memcmp(&again, kept, 16) ||
		((again.cmd & (PVR_TA_CMD_MODIFIER | PVR_TA_CMD_MODIFIERMODE)) == (PVR_TA_CMD_MODIFIER | PVR_TA_CMD_MODIFIERMODE) &&
		memcmp(&again.mode2_1, &kept->mode2_1, 8)))
	{
		if (!hk_differ++)
			printf("halo: headers kept check: DIFFERENCE at frame %lu (list %u, texels %p)\n", pvr.frames,
				(unsigned)state->list, state->texture.texels);
	}
	if (!(hk_hits & 16383))
		printf("halo: headers kept check: %lu hits made again, %lu differ; %lu frames kept, %lu emptied; %lu states\n",
			hk_hits, hk_differ, hk_kept, hk_emptied, compiled.count);
}
#define HK_CHECK(state, header) hk_check((state), (header))
#else
#define HK_CHECK(state, header) ((void)0)
#endif

/* a new frame's table: emptied, or kept (HK) */
static inline void compiled_frame(void)
{
	if (compiled.frame == pvr.frames)
		return;
	if (HK_ON && compiled.count < COMPILED_STATES)
	{
#ifdef HALO_DC_HEADERS_KEPT_CHECK
		hk_kept++;
#endif
		compiled.frame = pvr.frames;
		return;
	}
#ifdef HALO_DC_HEADERS_KEPT_CHECK
	if (HK_ON)
		hk_emptied++;
#endif
	memset(compiled.slots, 0, sizeof(compiled.slots));
	compiled.count = 0;
	compiled.frame = pvr.frames;
}

static inline int state_compiled(const struct dc_pvr_state *state)
{
	return (const void *)state >= (const void *)compiled.entries &&
		(const void *)state < (const void *)(compiled.entries + COMPILED_STATES);
}

static inline const pvr_poly_hdr_t *compiled_header(const struct dc_pvr_state *state)
{
	return &((const struct compiled_entry *)state)->header;
}

#ifdef HALO_DC_PVR_PASS_LEAN
/* port: (--pvr-pass-lean) a state's entry, made when it is new, found by
its words and not a copy and memcmp: any state's, compiled or not, so each
header is compiled once a frame; NULL when the table is full. Its hash is
dc_pvr_state_compiled's */
#define STATE_WORDS (sizeof(struct dc_pvr_state) / 4)
_Static_assert(sizeof(struct dc_pvr_state) % 4 == 0 && __alignof__(struct dc_pvr_state) >= 4,
	"a state is compared by its words");

static inline int state_same(const struct dc_pvr_state *a, const struct dc_pvr_state *b)
{
	const word_t *x = (const word_t *)a, *y = (const word_t *)b;
	unsigned long index;

	for (index = 0; index < STATE_WORDS; index++)
	{
		if (x[index] != y[index])
			return 0;
	}
	return 1;
}

static struct compiled_entry *compiled_find(const struct dc_pvr_state *state)
{
	const word_t *words = (const word_t *)state;
	uint32_t hash = 2166136261u;
	unsigned long index, slot;
	struct compiled_entry *entry;

	if (!compiled.entries && !(compiled.entries = memalign(32, COMPILED_STATES * sizeof(*compiled.entries))))
		return NULL;
	compiled_frame();
	for (index = 0; index < STATE_WORDS; index++)
		hash = (hash ^ words[index]) * 16777619u;
	for (slot = hash & (COMPILED_SLOTS - 1);; slot = (slot + 1) & (COMPILED_SLOTS - 1))
	{
		unsigned long found = compiled.slots[slot];

		if (!found)
			break;
		entry = &compiled.entries[found - 1];
		if (state_same(&entry->state, state))
		{
			HK_CHECK(state, &entry->header);
			return entry;
		}
	}
	if (compiled.count == COMPILED_STATES)
	{
		static unsigned long full;

		if (!full++)
			printf("halo: PVR: the frame's %d compiled states are full at frame %lu: the rest compiled each pass\n",
				COMPILED_STATES, pvr.frames);
		return NULL;
	}
	entry = &compiled.entries[compiled.count];
	entry->state = *state;
	header_make(state, &entry->header);
	compiled.slots[slot] = (uint16_t)++compiled.count;
	return entry;
}
#endif

const struct dc_pvr_state *dc_pvr_state_compiled(const struct dc_pvr_state *state)
{
	uint32_t words[(sizeof(*state) + 3) / 4], hash = 2166136261u;
	unsigned long index, slot;

	if (!SETUP_AT_LOAD)
		return state;
#ifdef HALO_DC_PVR_PASS_LEAN
	if (PASS_LEAN)
	{
		struct compiled_entry *entry = compiled_find(state);

		return entry ? &entry->state : state;
	}
#endif
	if (!compiled.entries && !(compiled.entries = memalign(32, COMPILED_STATES * sizeof(*compiled.entries))))
		return state;
	compiled_frame();
	words[sizeof(words) / 4 - 1] = 0;
	memcpy(words, state, sizeof(*state));
	for (index = 0; index < sizeof(words) / 4; index++)
		hash = (hash ^ words[index]) * 16777619u;
	for (slot = hash & (COMPILED_SLOTS - 1);; slot = (slot + 1) & (COMPILED_SLOTS - 1))
	{
		unsigned long found = compiled.slots[slot];

		if (!found)
			break;
		if (STATE_EQUAL(&compiled.entries[found - 1].state, state))
		{
			HK_CHECK(state, &compiled.entries[found - 1].header);
			return &compiled.entries[found - 1].state;
		}
	}
	if (compiled.count == COMPILED_STATES)
		return state;
	compiled.entries[compiled.count].state = *state;
	header_make(state, &compiled.entries[compiled.count].header);
	compiled.slots[slot] = (uint16_t)++compiled.count;
	return &compiled.entries[compiled.count - 1].state;
}
#else
const struct dc_pvr_state *dc_pvr_state_compiled(const struct dc_pvr_state *state)
{
	return state;
}
#endif

#ifdef HALO_DC_PVR_TABLE_FOG
/* port: (phase N111) the PVR's fog table: linear in w from the minimum to the
maximum, times the density, as the structure's vertex densities were
(environment_fog_begin). Its entries' depths are KOS's (pvr_fog_tables.h): entry
0 at the far depth, entry i at far / (2^(i >> 4) (1 + (i & 15) / 16)), 8 octaves.
The PVR renders a frame's views as one scene, so a frame has one table: the
first view that asks for it this frame claims it, and a later view whose fog
differs keeps its vertices' fog. A new table is staged as the registers' words
and written where KOS starts the frame's render (pvr_begin_queued_render, in
its interrupt, wrapped by the linker: build.py --wrap), not while the frame
before is still rendering from it */
#define TABLE_FOG_FAR 1024.0f

static struct
{
	int valid, claimed;
	float minimum, maximum, density, red, green, blue;
	unsigned long loads;
	/* the staged registers, written at the next render's start where pending */
	volatile int pending;
	uint32_t color, depth, words[128];
#ifdef HALO_DC_FAR_VERTEX_LIGHT
	/* (phase P1K) the vertex fog's colour, the fog's own (the table's squared),
	and the lit emission's densities by 1/w's float bits (dc_fk_lit_offset) */
	uint32_t vertex_color;
	uint8_t lit[DC_FK_LIT_FOG_BYTES];
#endif
} table_fog;

/* (pvr_fog.c's float16: KOS's is static) */
static uint32_t table_fog_float16(float f)
{
	union { float f; uint32_t u; } bits = { f };

	return ((bits.u >> 16) & 0x8000) | ((bits.u >> 8) & 0x7f00) | ((((bits.u >> 23) & 0xff) - 127) & 0xff);
}

void __real_pvr_begin_queued_render(void);
void __wrap_pvr_begin_queued_render(void)
{
	if (table_fog.pending)
	{
		int i;

		PVR_SET(PVR_FOG_TABLE_COLOR, table_fog.color);
#ifdef HALO_DC_FAR_VERTEX_LIGHT
		PVR_SET(PVR_FOG_VERTEX_COLOR, table_fog.vertex_color);
#endif
		PVR_SET(PVR_FOG_DENSITY, table_fog.depth);
		for (i = 0; i < 128; i++)
			PVR_SET(PVR_FOG_TABLE_BASE + i * 4, table_fog.words[i]);
		table_fog.pending = 0;
	}
	__real_pvr_begin_queued_render();
}

int dc_pvr_table_fog(float minimum, float maximum, float density, float red, float green, float blue)
{
	uint32_t high, low;
	int i;

	if (table_fog.valid && table_fog.minimum == minimum && table_fog.maximum == maximum &&
		table_fog.density == density && table_fog.red == red && table_fog.green == green && table_fog.blue == blue)
	{
		table_fog.claimed = 1;
		return 1;
	}
	if (table_fog.claimed)
		return 0;
	/* (KOS's pvr_fog_table_custom's words, alpha 1: each the entry before's
	byte above its own) */
	high = 0;
	for (i = 0; i <= 128; i++)
	{
		float z = TABLE_FOG_FAR * 16.0f / ((float)((i & 15) + 16) * (float)(1 << (i >> 4)));
		float f = (z - minimum) / (maximum - minimum);

		f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
		f *= density;
		low = (uint32_t)(255.0f * (f > 1.0f ? 1.0f : f)) & 0xff;
		if (i)
			table_fog.words[i - 1] = (high << 8 & 0xff00) + low;
		high = low;
	}
	table_fog.color = PVR_PACK_COLOR(1.0f, red, green, blue);
	table_fog.depth = table_fog_float16(-TABLE_FOG_FAR);
#ifdef HALO_DC_FAR_VERTEX_LIGHT
	/* port: (phase P1K) the far structure's one pass fogs toward the fog's colour
	itself (the PVR's vertex fog: the offset colour's alpha) by a density a fitted
	to today's two passes: they give (L (1 - d) + s d)(B (1 - d) + s d), s the
	fog's square root, which under a bright fog is darker than the Xbox's
	L B (1 - d) + s^2 d (Blood Gulch's far walls 17 levels on the mean, Flycast).
	For each of the table's densities d, a is the least-squares fit of
	L B (1 - a) + s^2 a to the two passes over light and base values 0.25 to
	0.75 and the three channels (the mean error about 1 level, the worst halved);
	then the density at the middle of each float bin of 1/w as the table's (255 f,
	truncated), and its a */
	table_fog.vertex_color = 0xff000000u | (uint32_t)(red * red * 255.0f + 0.5f) << 16 |
		(uint32_t)(green * green * 255.0f + 0.5f) << 8 | (uint32_t)(blue * blue * 255.0f + 0.5f);
	{
		static uint8_t fitted[256];
		float const channels[3] = { red, green, blue };
		int byte;

		for (byte = 0; byte < 256; byte++)
		{
			float d = (float)byte / 255.0f, top = 0.0f, bottom = 0.0f, a;
			int c, l, b;

			for (c = 0; c < 3; c++)
			{
				for (l = 0; l < 6; l++)
				{
					for (b = 0; b < 6; b++)
					{
						float sv = channels[c], lv = 0.25f + 0.1f * (float)l, bv = 0.25f + 0.1f * (float)b;
						float two = (lv * (1.0f - d) + sv * d) * (bv * (1.0f - d) + sv * d);
						float slope = sv * sv - lv * bv;

						top += slope * (two - lv * bv);
						bottom += slope * slope;
					}
				}
			}
			a = bottom > 0.0f ? top / bottom : d;
			a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
			fitted[byte] = (uint8_t)(255.0f * a + 0.5f);
		}
		for (i = 0; i < DC_FK_LIT_FOG_BYTES; i++)
		{
			union { uint32_t u; float f; } z = { ((uint32_t)((DC_FK_LIT_FOG_LOW << 7) + i) << 16) | 0x8000u };
			float f = (1.0f / z.f - minimum) / (maximum - minimum);

			f = f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
			f *= density;
			table_fog.lit[i] = fitted[(uint8_t)(255.0f * (f > 1.0f ? 1.0f : f))];
		}
	}
#endif
	__asm__ volatile("" ::: "memory");
	table_fog.pending = 1;
	table_fog.valid = 1;
	table_fog.claimed = 1;
	table_fog.minimum = minimum;
	table_fog.maximum = maximum;
	table_fog.density = density;
	table_fog.red = red;
	table_fog.green = green;
	table_fog.blue = blue;
	if (table_fog.loads++ < 8)
		printf("halo: PVR: table fog staged: w %.1f to %.1f, density %.3f, colour %.3f %.3f %.3f (the fog's square "
			"root)\n", (double)minimum, (double)maximum, (double)density, (double)red, (double)green, (double)blue);
	return 1;
}

static void table_fog_frame_begin(void)
{
	table_fog.claimed = 0;
}

#ifdef HALO_DC_FAR_VERTEX_LIGHT
const uint8_t *dc_pvr_lit_fog(void)
{
	return table_fog.lit - (DC_FK_LIT_FOG_LOW << 7);
}
#endif
#endif

static void header_make(const struct dc_pvr_state *state, pvr_poly_hdr_t *header)
{
	pvr_poly_cxt_t context;
	pvr_list_t list = lists[state->list];

	if (state->texture.texels)
	{
		static const int formats[] = { PVR_TXRFMT_ARGB1555, PVR_TXRFMT_RGB565, PVR_TXRFMT_ARGB4444,
			PVR_TXRFMT_PAL4BPP, PVR_TXRFMT_PAL8BPP, PVR_TXRFMT_RGB565 | PVR_TXRFMT_NONTWIDDLED,
			PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED };

		pvr_poly_cxt_txr(&context, list, formats[state->texture.format] | PVR_TXRFMT_TWIDDLED |
			(state->texture.format == DC_PVR_TEXELS_PALETTE4 ? PVR_TXRFMT_4BPP_PAL(state->texture.palette) : 0) |
			(state->texture.format == DC_PVR_TEXELS_PALETTE8 ? PVR_TXRFMT_8BPP_PAL(state->texture.palette) : 0) |
			(state->texture.vq ? PVR_TXRFMT_VQ_ENABLE : 0),
			state->texture.width, state->texture.height, state->texture.texels,
			state->bilinear ? PVR_FILTER_BILINEAR : PVR_FILTER_NEAREST);
		if (state->texture.mipmapped)
		{
			context.txr.mipmap = PVR_MIPMAP_ENABLE;
			context.txr.mipmap_bias = state->texture.mip_bias ? state->texture.mip_bias : PVR_MIPBIAS_NORMAL; /* port: (phase MB) */
		}
		context.txr.env = PVR_TXRENV_MODULATEALPHA;
		context.txr.alpha = !state->texture_alpha;
		context.txr.uv_clamp = (state->clamp_u ? PVR_UVCLAMP_U : 0) | (state->clamp_v ? PVR_UVCLAMP_V : 0);
		context.txr.uv_flip = (state->mirror_u ? PVR_UVFLIP_U : 0) | (state->mirror_v ? PVR_UVFLIP_V : 0);
	}
	else
	{
		pvr_poly_cxt_col(&context, list);
	}
	context.gen.alpha = state->list != DC_PVR_LIST_OPAQUE;
	context.gen.culling = (pvr_cull_mode_t)state->cull;
#if defined(HALO_DC_CULL_SMALL) || defined(HALO_DC_WL_CHECK)
	if (state->cull == DC_PVR_CULL_NONE)
		context.gen.culling = PVR_CULLING_SMALL;
#endif
	context.gen.specular = state->offset_color != 0;
	context.blend.src = (pvr_blend_mode_t)state->source_blend;
	context.blend.dst = (pvr_blend_mode_t)state->destination_blend;
	context.blend.src_enable = state->source_secondary != 0;
	context.blend.dst_enable = state->destination_secondary != 0;
	context.depth.comparison = (pvr_depthcmp_mode_t)state->depth_compare;
	/* (KOS's depth.write is put in the header as the TA's "depth write
	disable" bit, whatever its comment says: PVR_DEPTHWRITE_ENABLE is 0) */
	context.depth.write = state->depth_write ? 0 : 1;
#ifdef HALO_DC_PVR_TABLE_FOG
	if (state->fog == DC_PVR_FOG_TABLE)
		context.gen.fog_type = PVR_FOG_TABLE;
#ifdef HALO_DC_FAR_VERTEX_LIGHT
	if (state->fog == DC_PVR_FOG_VERTEX)
		context.gen.fog_type = PVR_FOG_VERTEX;
#endif
#endif
	pvr_poly_compile(header, &context);
}

static void header_compile(const struct dc_pvr_state *state, pvr_poly_hdr_t *header)
{
#ifdef HALO_DC_SETUP_AT_LOAD
	if (state_compiled(state))
	{
		*header = *compiled_header(state);
		return;
	}
#endif
#if defined(HALO_DC_PVR_PASS_LEAN) && defined(HALO_DC_SETUP_AT_LOAD)
	if (PASS_LEAN)
	{
		const struct compiled_entry *entry = compiled_find(state);

		if (entry)
		{
			*header = entry->header;
			return;
		}
	}
#endif
	header_make(state, header);
}

/* The sky. The PVR draws its lists in order, opaque, punch-through and
translucent, whatever order the game drew in. The game draws its sky first
(render_sky), with no depth test, each layer over the last, and the scene
covers it: the menu's stars, nebula and planet; a level's canyon walls,
clouds and moon. On the PVR a translucent layer would land over the scene,
and over the sky's opaque layers drawn after it.

So the sky keeps its order in depth instead: each of its draws is put at
its own depth just nearer than the PVR's background plane (0.0001), each
nearer than the last (SKY_DEPTH, SKY_DEPTH_STEP), tested and written as
any draw is. A later layer is in front of an earlier one whatever its list,
and the scene, nearer than all of them, covers the sky. */
#define SKY_DEPTH 0.0002f
#define SKY_DEPTH_STEP 0.000001f
#define SKY_DRAWS 90

void dc_pvr_sky(int drawing)
{
	BEFORE();
	pvr.sky = drawing != 0;
#if defined(HALO_DC_SKY_LOOK) && (HALO_DC_SKY_LOOK & 16)
	/* (PROBE, build.py --sky-look +16, phase N65: the sky sent at its own depth, its textures perspective-correct as
	the Xbox drew them, for the panorama's shots; the sky's fixed depth makes them affine) */
	pvr.sky = 0;
#endif
}

static const struct dc_pvr_state *sky_state(const struct dc_pvr_state *state, struct dc_pvr_state *copy)
{
	if (!pvr.sky)
		return state;
	*copy = *state;
	copy->depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
	/* (the translucent list's draws are blended in order, and write none) */
	copy->depth_write = state->list != DC_PVR_LIST_TRANSLUCENT;
	if (pvr.sky_draws < SKY_DRAWS)
		pvr.sky_draws++;
	pvr.sky_depth = SKY_DEPTH + (float)pvr.sky_draws * SKY_DEPTH_STEP;
	return copy;
}

/* the vertices (32 bytes each) of bytes at start put at the sky's depth */
static void sky_depth(uint8_t *start, unsigned long bytes)
{
	uint8_t *end = start + bytes;

	for (; start < end; start += sizeof(pvr_vertex_t))
	{
		pvr_vertex_t *vertex = (pvr_vertex_t *)start;

		if ((vertex->flags & PVR_CMD_VERTEX) == PVR_CMD_VERTEX)
			vertex->z = pvr.sky_depth;
	}
}

#ifdef HALO_DC_PROBE_X
/* DIAGNOSTIC (build.py --probe-pixel X,Y,N): every triangle of frame N
that covers pixel X, Y, in the order the game drew it:
its list, blend, depth test and write, and its depth there */
static unsigned long probe_draw;

static void probe(const struct dc_pvr_state *state, const uint8_t *start, unsigned long bytes)
{
	const float px = (float)HALO_DC_PROBE_X + 0.5f, py = (float)HALO_DC_PROBE_Y + 0.5f;
	const pvr_vertex_t *strip[2] = { NULL, NULL };
	const uint8_t *end = start + bytes;
	int count = 0;

	probe_draw++;
	if (pvr.frames != HALO_DC_PROBE_F)
		return;
	{
		/* (and every vertex nearer than 1/w 100: what a frame's depth range
		is scaled to, in Flycast) */
		const uint8_t *at;
		int told = 0;

		for (at = start; at < end && told < 4; at += sizeof(pvr_vertex_t))
		{
			const pvr_vertex_t *v = (const pvr_vertex_t *)at;

			if ((v->flags & PVR_CMD_VERTEX) == PVR_CMD_VERTEX && v->z > 100.0f)
			{
				printf("probe: draw %lu list %d sky %d: a vertex at z %.1f (x %.1f y %.1f) texture %dx%d\n", probe_draw,
					state->list, pvr.sky, (double)v->z, (double)v->x, (double)v->y, state->texture.width,
					state->texture.height);
				told++;
			}
		}
	}
	for (; start < end; start += sizeof(pvr_vertex_t))
	{
		const pvr_vertex_t *c = (const pvr_vertex_t *)start;

		if ((c->flags & PVR_CMD_VERTEX) != PVR_CMD_VERTEX)
		{
			count = 0;
			continue;
		}
		if (count >= 2)
		{
			const pvr_vertex_t *a = strip[0], *b = strip[1];
			float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);

			if (area != 0.0f)
			{
				float wa = ((b->x - px) * (c->y - py) - (c->x - px) * (b->y - py)) / area;
				float wb = ((c->x - px) * (a->y - py) - (a->x - px) * (c->y - py)) / area;
				float wc = 1.0f - wa - wb;

				if (wa >= 0.0f && wb >= 0.0f && wc >= 0.0f)
					printf("probe: draw %lu list %d sky %d blend %d/%d depth %d write %d z %.6f (corners %.6f %.6f %.6f) "
						"texture %dx%d\n", probe_draw, state->list, pvr.sky, state->source_blend,
						state->destination_blend, state->depth_compare, state->depth_write,
						(double)(wa * a->z + wb * b->z + wc * c->z), (double)a->z, (double)b->z, (double)c->z,
						state->texture.width, state->texture.height);
			}
		}
		strip[0] = strip[1];
		strip[1] = c;
		count++;
		if ((c->flags & PVR_CMD_VERTEX_EOL) == PVR_CMD_VERTEX_EOL)
			count = 0;
	}
}
#else
#define probe(state, start, bytes) ((void)0)
#endif

/* ---------- the lists' bytes */

#ifdef HALO_DC_PROBE_X
/* (the probe reads the TA's vertices from memory: the direct list's are
made there first, in its build) */
#define PROBING 1
#else
#define PROBING 0
#endif

static void list_full(int list)
{
	if (pvr.overflow_told[list])
		return;
	printf("halo: PVR: list %d is full (%lu KB for the opaque and punch-through lists): the rest of its frame is "
		"dropped\n", list, (unsigned long)BUFFER_SIZE / 1024);
	pvr.overflow_told[list] = 1;
}

/* whether the state's header must be sent before its vertices, in its list */
static int header_needed(const struct dc_pvr_state *state)
{
#ifdef HALO_DC_SETUP_AT_LOAD
	/* (a compiled state: by its pointer. One sent by its bytes before it is
	sent again: harmless) */
	if (state_compiled(state))
		return !pvr.header_valid[state->list] || pvr.header_compiled[state->list] != state;
#endif
#if defined(HALO_DC_PVR_PASS_LEAN) && defined(HALO_DC_SETUP_AT_LOAD)
	if (PASS_LEAN)
		return !pvr.header_valid[state->list] || !state_same(&pvr.header_state[state->list], state);
#endif
	return !pvr.header_valid[state->list] ||
		!STATE_EQUAL(&pvr.header_state[state->list], state);
}

#ifdef HALO_DC_STATIC_MERGE_CHECK
/* port: (phase SB's check, build.py --static-merge-check) the digest of the floor passes and the triangles without
their order: each pass or call digested alone, with its list's header in force (sent by it or before it), and the
digests summed. The merged draw sends the same passes in another order under fewer headers */
static const pvr_poly_hdr_t *floor_header(const struct dc_pvr_state *state);
int dc_pvr_digest_unordered;
uint32_t dc_pvr_digest_unordered_sum;
unsigned long dc_pvr_digest_unordered_units;
int dc_pvr_digest_unit_dump; /* (each unit told: 'sbunit:') */
static pvr_poly_hdr_t digest_in_force[DC_PVR_LIST_COUNT];
#endif

static void header_sent(const struct dc_pvr_state *state)
{
#ifdef HALO_DC_STATIC_MERGE_CHECK
	if (dc_pvr_digest_unordered)
		digest_in_force[state->list] = *floor_header(state);
#endif
	pvr.header_state[state->list] = *state;
	pvr.header_valid[state->list] = 1;
#ifdef HALO_DC_SETUP_AT_LOAD
	pvr.header_compiled[state->list] = state_compiled(state) ? state : NULL;
#endif
}

/* Where bytes of the list's TA data are made in memory: at the end of the
buffer, in the list's run (a new one when the last is another list's); or,
for the direct list (the probe's build), a staging area. NULL: the buffer
is full */
static uint8_t *room(int list, unsigned long bytes)
{
#ifdef HALO_DC_CAMO_REFRACTION
	if (list == DIRECT_LIST && camo_deferring)
	{
		if (!camo_defer_buffer)
			camo_defer_buffer = memalign(32, CAMO_DEFER_SIZE);
		if (!camo_defer_buffer || camo_defer_used + bytes > CAMO_DEFER_SIZE)
		{
#ifdef HALO_DC_PROBE_MX_HEAP
			{
				extern long halo_dc_probe_mx_refused[4]; /* (phase PS's check, a probe: the pools' refusals) */

				halo_dc_probe_mx_refused[3]++;
			}
#endif
			return NULL;
		}
		return camo_defer_buffer + camo_defer_used;
	}
#endif
	if (list == DIRECT_LIST)
	{
		static uint8_t *staging;
		static unsigned long staging_size;

		if (bytes > staging_size)
		{
			free(staging);
			staging_size = (bytes + 4095) & ~4095UL;
			staging = memalign(32, staging_size);
			if (!staging)
				staging_size = 0;
		}
		return staging;
	}
	if (pvr.buffered + bytes > BUFFER_LIMIT ||
		((!pvr.segment_count || pvr.segments[pvr.segment_count - 1].list != list) && pvr.segment_count == SEGMENTS))
	{
		list_full(list);
		return NULL;
	}
	return pvr.buffer + pvr.buffered;
}

/* the 32-byte lines at start into the TA through the store queues */
static void direct_copy(const uint8_t *start, unsigned long bytes)
{
	const word_t *from = (const word_t *)start;
	unsigned long line;

#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab && !ab_fits(bytes))
		return;
#endif
	direct_begin();
	for (line = 0; line < bytes / 32; line++, from += 8)
	{
		word_t *d = (word_t *)pvr_dr_target();
		int word;

		for (word = 0; word < 8; word++)
			d[word] = from[word];
		pvr_dr_commit(d);
	}
	direct_end();
}

/* bytes made at room's: sent (the direct list), or kept in the buffer,
written back for the DMA (the first cached bytes of them: the rest were
written through the store queues) */
static void made_cached(int list, uint8_t *start, unsigned long bytes, unsigned long cached)
{
	struct segment *segment;

	pvr.used[list] += bytes;
#ifdef HALO_DC_CAMO_REFRACTION
	if (list == DIRECT_LIST && camo_deferring)
	{
		if (cached)
			dcache_wback_range((uintptr_t)start, cached);
		camo_defer_used += bytes;
#ifdef HALO_DC_PROBE_MX_HEAP
		{
			extern unsigned long halo_dc_probe_mx_camo_peak; /* (phase MX's heap census, a probe) */

			if (camo_defer_used > halo_dc_probe_mx_camo_peak)
				halo_dc_probe_mx_camo_peak = camo_defer_used;
		}
#endif
		return;
	}
#endif
	if (list == DIRECT_LIST)
	{
		direct_copy(start, bytes);
		return;
	}
	/* (the buffer is read by DMA, from memory) */
	if (cached)
		dcache_wback_range((uintptr_t)start, cached);
	segment = pvr.segment_count ? &pvr.segments[pvr.segment_count - 1] : NULL;
	if (!segment || segment->list != list)
	{
		segment = &pvr.segments[pvr.segment_count++];
		segment->offset = pvr.buffered;
		segment->bytes = 0;
		segment->list = list;
	}
	segment->bytes += bytes;
	pvr.buffered += bytes;
#ifdef HALO_DC_PROBE_MX_HEAP
	{
		extern unsigned long halo_dc_probe_mx_buffered_peak; /* (phase MX's heap census, a probe) */

		if (pvr.buffered > halo_dc_probe_mx_buffered_peak)
			halo_dc_probe_mx_buffered_peak = pvr.buffered;
	}
#endif
}

static void made(int list, uint8_t *start, unsigned long bytes)
{
	made_cached(list, start, bytes, bytes);
}

/* the bytes sent or kept for the TA since the scene began: a section's work is what this gains
(small-wins step 18's --lights-skip-check) */
unsigned long dc_pvr_bytes_made(void)
{
	unsigned long total = 0;
	int list;

	for (list = 0; list < DC_PVR_LIST_COUNT; list++)
		total += pvr.used[list];
	return total;
}

/* the state's header into the TA (direct_begin's) */
static void direct_header(const struct dc_pvr_state *state)
{
	pvr_poly_hdr_t header;
	const word_t *from = (const word_t *)&header;
	word_t *d;
	int word;

	header_compile(state, &header);
	d = (word_t *)pvr_dr_target();
	for (word = 0; word < 8; word++)
		d[word] = from[word];
	pvr_dr_commit(d);
	header_sent(state);
	pvr.used[state->list] += sizeof(header);
}

/* what a strip's vertices carry besides their position, for run_direct: a
constant as an array of one (its index masked to 0, or its stride 0). A
keyed strip (a GEOM block's: dc_native.h) has its coordinates from int16
pairs through an affine, and its colors by each vertex's key */
struct strip_source
{
	const uint8_t *uv;
	unsigned long uv_stride;
	const word_t *argb, *offset;
	unsigned long argb_mask, offset_mask;
	unsigned long argb_shift, offset_shift;
	float uv_transform[6];
	word_t sky_z;
};

static void strip_source_make(struct strip_source *source, const struct dc_native_strip_attributes *attributes)
{
	static const uint32_t no_uv[2];

	source->uv = attributes->uv ? (const uint8_t *)attributes->uv : (const uint8_t *)no_uv;
	source->uv_stride = attributes->uv ? attributes->uv_stride : 0;
	source->argb = (const word_t *)(attributes->argb ? attributes->argb : &attributes->argb_constant);
	source->argb_mask = attributes->argb ? ~0UL : 0;
	source->offset = (const word_t *)(attributes->offset_argbs ? attributes->offset_argbs : &attributes->offset_argb);
	source->offset_mask = attributes->offset_argbs ? ~0UL : 0;
	source->argb_shift = source->offset_shift = 0;
	source->sky_z = *(const word_t *)&pvr.sky_depth;
	if (attributes->uv16)
	{
		source->uv = (const uint8_t *)attributes->uv16;
		source->uv_stride = attributes->uv16_stride;
		memcpy(source->uv_transform, attributes->uv16_transform, sizeof(source->uv_transform));
		source->argb_mask = attributes->argb ? attributes->argb_key_mask : 0;
		source->offset_mask = attributes->offset_argbs ? attributes->offset_key_mask : 0;
		source->argb_shift = attributes->argb_shift;
		source->offset_shift = attributes->offset_shift;
	}
}

/* one TA vertex written to d, a store queue's address, and sent */
static inline __attribute__((always_inline)) void vertex_write(word_t *d,
	const struct strip_source *source, const struct dc_native_vertex *vertices, unsigned long index, uint32_t flags,
	const int sky, const int keyed)
{
	const word_t *vertex = (const word_t *)&vertices[index];

	d[0] = flags;
	d[1] = vertex[0];
	d[2] = vertex[1];
	d[3] = sky ? source->sky_z : vertex[2];
	if (keyed)
	{
		const int16_t *q = (const int16_t *)(source->uv + index * source->uv_stride);
		float qu = (float)q[0], qv = (float)q[1];
		float *f = (float *)d;
		unsigned long key = vertex[3];

		f[4] = source->uv_transform[0] * qu + source->uv_transform[1] * qv + source->uv_transform[2];
		f[5] = source->uv_transform[3] * qu + source->uv_transform[4] * qv + source->uv_transform[5];
		d[6] = source->argb[(key >> source->argb_shift) & source->argb_mask];
		d[7] = source->offset[(key >> source->offset_shift) & source->offset_mask];
	}
	else
	{
		const word_t *uv = (const word_t *)(source->uv + index * source->uv_stride);

		d[4] = uv[0];
		d[5] = uv[1];
		d[6] = source->argb[index & source->argb_mask];
		d[7] = source->offset[index & source->offset_mask];
	}
	sq_flush(d);
}

/* one TA vertex through the store queue after target's (pvr_dr_target's
two, in turn): returns its */
static inline __attribute__((always_inline)) uintptr_t vertex_direct(uintptr_t target, const uintptr_t inc,
	const uintptr_t xr, const struct strip_source *source, const struct dc_native_vertex *vertices, unsigned long index,
	uint32_t flags, const int sky, const int keyed)
{
	target = DR_NEXT(target, inc, xr);
	vertex_write((word_t *)target, source, vertices, index, flags, sky, keyed);
	return target;
}

/* a run's vertices into the TA (direct_begin's), as dc_native_strip_emit
makes them; the first index twice when repeat_first, and every z the sky's
when sky */
static inline __attribute__((always_inline)) void run_direct(const struct strip_source *source,
	const struct dc_native_vertex *vertices, const uint16_t *indices, unsigned long count, int repeat_first,
	const int sky, const int keyed)
{
	uintptr_t target = pvr_dr_addr;
	const uintptr_t inc = DR_INC, xr = DR_XOR;
	unsigned long k;
	/* (the A/B disc's candidate, dc_bench.h: a keyed strip's next
	coordinates too, the GEOM block's record, out of the cache since the
	transform) */
	const int prefetch_uv = keyed && DC_AB(DC_AB_PREFETCH);

	if (repeat_first)
		target = vertex_direct(target, inc, xr, source, vertices, indices[0], PVR_CMD_VERTEX, sky, keyed);
	for (k = 0; k + 1 < count; k++)
	{
		__builtin_prefetch(&vertices[indices[k + 1]]);
		if (prefetch_uv)
			__builtin_prefetch(source->uv + indices[k + 1] * source->uv_stride);
		target = vertex_direct(target, inc, xr, source, vertices, indices[k], PVR_CMD_VERTEX, sky, keyed);
	}
	target = vertex_direct(target, inc, xr, source, vertices, indices[count - 1], PVR_CMD_VERTEX_EOL, sky, keyed);
	pvr_dr_addr = target;
}

/* a run's vertices into main memory through the store queues, from sq (the
store queue address of where they go, memory_begin's) on: returns the
address after them. The lines go to memory without passing through the
operand cache: a frame's buffered lists are hundreds of KB, which written
through the cache (movca) evicted the game's data and were then written
back line by line for the DMA */
static inline __attribute__((always_inline)) uintptr_t run_memory(uintptr_t sq, const struct strip_source *source,
	const struct dc_native_vertex *vertices, const uint16_t *indices, unsigned long count, int repeat_first,
	const int sky, const int keyed)
{
	unsigned long k;
	const int prefetch_uv = keyed && DC_AB(DC_AB_PREFETCH); /* (run_direct's) */

	if (repeat_first)
	{
		vertex_write((word_t *)sq, source, vertices, indices[0], PVR_CMD_VERTEX, sky, keyed);
		sq += 32;
	}
	for (k = 0; k + 1 < count; k++, sq += 32)
	{
		__builtin_prefetch(&vertices[indices[k + 1]]);
		if (prefetch_uv)
			__builtin_prefetch(source->uv + indices[k + 1] * source->uv_stride);
		vertex_write((word_t *)sq, source, vertices, indices[k], PVR_CMD_VERTEX, sky, keyed);
	}
	vertex_write((word_t *)sq, source, vertices, indices[count - 1], PVR_CMD_VERTEX_EOL, sky, keyed);
	return sq + 32;
}

#ifdef HALO_DC_FUSED_EMIT
/* the fused emission (build.py --fused-emit; phase 3B's task, "The fused
emission kernel"): a strip's TA vertices made once each, in index order,
into fused.block (stage A: the vertices, coordinates and colours read in a
line, each 32-byte entry's line allocated by movca.l, never read from
memory), then copied by the runs' indices to the store queues (stage B).
vertex_write made each again at each emission, reading three arrays by
index. The same words, in the same order */
#define FUSED_VERTICES 128

static struct
{
	word_t block[FUSED_VERTICES][8] __attribute__((aligned(32)));
} fused;

/* stage A: entries 0..count-1 (their flags word left for stage B) */
static inline __attribute__((always_inline)) void fused_make(const struct strip_source *source,
	const struct dc_native_vertex *vertices, unsigned long count, const int sky, const int keyed)
{
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		word_t *d = fused.block[index];
		const word_t *vertex = (const word_t *)&vertices[index];

		/* (the line allocated, not read: its first word written by movca.l) */
		__asm__ __volatile__("movca.l r0, @%0" : : "r"(d) : "memory");
		__builtin_prefetch(&vertices[index + 2]);
		d[1] = vertex[0];
		d[2] = vertex[1];
		d[3] = sky ? source->sky_z : vertex[2];
		if (keyed)
		{
			const int16_t *q = (const int16_t *)(source->uv + index * source->uv_stride);
			float qu = (float)q[0], qv = (float)q[1];
			float *f = (float *)d;
			unsigned long key = vertex[3];

			f[4] = source->uv_transform[0] * qu + source->uv_transform[1] * qv + source->uv_transform[2];
			f[5] = source->uv_transform[3] * qu + source->uv_transform[4] * qv + source->uv_transform[5];
			d[6] = source->argb[(key >> source->argb_shift) & source->argb_mask];
			d[7] = source->offset[(key >> source->offset_shift) & source->offset_mask];
		}
		else
		{
			const word_t *uv = (const word_t *)(source->uv + index * source->uv_stride);

			__builtin_prefetch(source->uv + (index + 2) * source->uv_stride);
			d[4] = uv[0];
			d[5] = uv[1];
			d[6] = source->argb[index & source->argb_mask];
			d[7] = source->offset[index & source->offset_mask];
		}
	}
}

/* stage B: entry index to d, a store queue's address, with flags, and sent */
static inline __attribute__((always_inline)) void fused_copy(word_t *d, unsigned long index, uint32_t flags)
{
	const word_t *s = fused.block[index];

	d[0] = flags;
	d[1] = s[1];
	d[2] = s[2];
	d[3] = s[3];
	d[4] = s[4];
	d[5] = s[5];
	d[6] = s[6];
	d[7] = s[7];
	sq_flush(d);
}

/* a run's entries into the TA (direct_begin's), as run_direct sends them */
static void fused_run_direct(const uint16_t *indices, unsigned long count, int repeat_first)
{
	uintptr_t target = pvr_dr_addr;
	const uintptr_t inc = DR_INC, xr = DR_XOR;
	unsigned long k;

	if (repeat_first)
	{
		target = DR_NEXT(target, inc, xr);
		fused_copy((word_t *)target, indices[0], PVR_CMD_VERTEX);
	}
	for (k = 0; k + 1 < count; k++)
	{
		target = DR_NEXT(target, inc, xr);
		fused_copy((word_t *)target, indices[k], PVR_CMD_VERTEX);
	}
	target = DR_NEXT(target, inc, xr);
	fused_copy((word_t *)target, indices[count - 1], PVR_CMD_VERTEX_EOL);
	pvr_dr_addr = target;
}

/* a run's entries into main memory from sq, as run_memory writes them:
returns the address after them */
static uintptr_t fused_run_memory(uintptr_t sq, const uint16_t *indices, unsigned long count, int repeat_first)
{
	unsigned long k;

	if (repeat_first)
	{
		fused_copy((word_t *)sq, indices[0], PVR_CMD_VERTEX);
		sq += 32;
	}
	for (k = 0; k + 1 < count; k++, sq += 32)
		fused_copy((word_t *)sq, indices[k], PVR_CMD_VERTEX);
	fused_copy((word_t *)sq, indices[count - 1], PVR_CMD_VERTEX_EOL);
	return sq + 32;
}

/* the runs' highest index, plus one */
static unsigned long fused_span(const uint16_t *indices, const struct dc_pvr_run *runs, unsigned long run_count)
{
	unsigned long span = 0, index, k;

	for (index = 0; index < run_count; index++)
	{
		for (k = 0; k < runs[index].count; k++)
		{
			if (indices[runs[index].first + k] >= span)
				span = indices[runs[index].first + k] + 1UL;
		}
	}
	return span;
}

/* stage A for the draw, by its kind: FALSE if the draw is too large */
static int fused_ready(const struct strip_source *source, const struct dc_native_vertex *vertices,
	const uint16_t *indices, const struct dc_pvr_run *runs, unsigned long run_count, int sky, int keyed)
{
	unsigned long span = fused_span(indices, runs, run_count);

	if (span > FUSED_VERTICES)
		return 0;
	if (sky && keyed)
		fused_make(source, vertices, span, 1, 1);
	else if (sky)
		fused_make(source, vertices, span, 1, 0);
	else if (keyed)
		fused_make(source, vertices, span, 0, 1);
	else
		fused_make(source, vertices, span, 0, 0);
	return 1;
}
#endif

/* the store queues pointed at main memory from dest on (memory_end gives
them back, the writes finished: the DMA reads the memory); returns dest's
store queue address */
static uintptr_t memory_begin(void *dest)
{
	uintptr_t sq;

#ifdef HALO_DC_SQ_HOLD
	if (sq_held)
	{
		sq_point(dest);
		return MEM_AREA_SQ_BASE | ((uintptr_t)dest & 0x03ffffe0);
	}
#endif
	dc_bench_detail_begin(DC_BENCH_SQ_WAIT);
	sq = (uintptr_t)sq_lock(dest);
	dc_bench_detail_end(DC_BENCH_SQ_WAIT);
	return sq;
}

static void memory_end(void)
{
	kthread_t *self;
	int waited;

	sq_wait();
#ifdef HALO_DC_SQ_HOLD
	if (sq_held)
	{
		sq_held_yield();
		return;
	}
#endif
	self = thd_get_current();
	waited = self->prio != self->real_prio;
	sq_unlock();
	if (waited)
		thd_pass();
}

/* An opaque or punch-through draw that the buffer has no room for: drawn in
the direct list instead, as the translucent polygons are, with a blend that
draws as its own list would (an opaque one's ONE and ZERO; a punch-through
one's texture alpha, SRCALPHA and INVSRCALPHA) and its depth test and
write. Dropping it (as before) lost the rest of the frame's opaque and
punch-through draws in a busy view: the first-person weapon, drawn last,
went first. Translucent polygons drawn before it in the frame and in front
of it are drawn over by it; behind it, and everything opaque, are right */
static const struct dc_pvr_state *overflow_state_header(const struct dc_pvr_state *state, unsigned long bytes,
	struct dc_pvr_state *copy, int header);

static const struct dc_pvr_state *overflow_state(const struct dc_pvr_state *state, unsigned long bytes,
	struct dc_pvr_state *copy)
{
	if (state->list == DIRECT_LIST)
		return state;
	return overflow_state_header(state, bytes, copy, header_needed(state));
}

/* (with whether its header is needed known) */
static const struct dc_pvr_state *overflow_state_header(const struct dc_pvr_state *state, unsigned long bytes,
	struct dc_pvr_state *copy, int header)
{
	int list = state->list;

	if (list == DIRECT_LIST)
		return state;
	if (header)
		bytes += sizeof(pvr_poly_hdr_t);
	if (pvr.buffered + bytes <= BUFFER_LIMIT &&
		!((!pvr.segment_count || pvr.segments[pvr.segment_count - 1].list != list) && pvr.segment_count == SEGMENTS))
	{
		return state;
	}
	if (!pvr.overflow_told[list])
	{
		printf("halo: PVR: list %d is full (%lu KB for the opaque and punch-through lists): the rest of its frame "
			"goes to the translucent list, drawn as its own list would draw it\n", list,
			(unsigned long)BUFFER_SIZE / 1024);
		pvr.overflow_told[list] = 1;
	}
	*copy = *state;
	copy->list = DIRECT_LIST;
	if (list == DC_PVR_LIST_PUNCH_THROUGH)
	{
		copy->source_blend = DC_PVR_BLEND_SOURCE_ALPHA;
		copy->destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	}
	else
	{
		copy->source_blend = DC_PVR_BLEND_ONE;
		copy->destination_blend = DC_PVR_BLEND_ZERO;
	}
	return copy;
}

#if defined(HALO_DC_TA_DIGEST) || defined(HALO_DC_LEAN_SMALL_CHECK) || defined(HALO_DC_FP_GROUP_CHECK) || \
	defined(HALO_DC_GLASS_SHORT_CHECK) || defined(HALO_DC_SENDER_DIGEST) || defined(HALO_DC_STATIC_MERGE_CHECK) /* port: (and phase S's check, S1's grouped
	draw's, GL's, NC1's and D1's) */
/* port: (phase N73, build.py --structure-draws-check) a digest of the TA
words the floor passes and the triangles send while dc_pvr_digest_on is set:
each pass's list, its header's 8 words when one is sent, and its vertices as
its emission writes them (written again to memory to be read, before the
pass's own emission: the direct list's go to the store queues);
dc_pvr_triangles' list and vertices as given. The caller reads and resets
dc_pvr_digest and dc_pvr_digest_words */
unsigned long dc_pvr_digest_on, dc_pvr_digest_words;
/* (phase DCL2's check: the triangles' sends digested as their vertices alone, without a tag a call: a run sent as one call or as
several is the same words) */
int dc_pvr_digest_notag;
uint32_t dc_pvr_digest = 2166136261u;
/* (phase GW's check: each way's words from a fresh header: the last header sent forgotten, so the second way sends its
own as the first did) */
void dc_pvr_digest_header_forget(void)
{
	int list;

	for (list = 0; list < (int)(sizeof(pvr.header_valid) / sizeof(pvr.header_valid[0])); list++)
		pvr.header_valid[list] = 0;
}

/* port: (phase MG's check) what waits to reach the lists before any other draw (the first person's deferred pieces,
the floor kernels' batch: a model's opaque parts, queued) run now, before a way's digest begins: the first way's first
send would run it inside its words, which the second way's never hold */
void dc_pvr_digest_before_run(void)
{
	BEFORE();
}

/* (phase GW's check: the digested words kept too, where a caller gives room) */
uint32_t *dc_pvr_digest_capture;
unsigned long dc_pvr_digest_capture_room;

static void digest_words(const void *from, unsigned long bytes)
{
	const uint32_t *word = (const uint32_t *)from;
	unsigned long index, count = bytes / 4;
	uint32_t hash = dc_pvr_digest;

	for (index = 0; dc_pvr_digest_capture && index < count && dc_pvr_digest_words + index < dc_pvr_digest_capture_room;
		index++)
		dc_pvr_digest_capture[dc_pvr_digest_words + index] = word[index];

	for (index = 0; index < count; index++)
		hash = (hash ^ word[index]) * 16777619u;
	dc_pvr_digest = hash;
	dc_pvr_digest_words += count;
}

static void digest_pass(int list, const pvr_poly_hdr_t *header, const struct dc_fk_emit *emit, unsigned long bytes)
{
	static uint8_t *scratch;
	static unsigned long room_bytes;
	struct dc_fk_emit copy = *emit;
	uint32_t tag = 0x7a000000u | (uint32_t)list;
#ifdef HALO_DC_STATIC_MERGE_CHECK
	uint32_t ordered = dc_pvr_digest;

	if (dc_pvr_digest_unordered)
	{
		dc_pvr_digest = 2166136261u;
		if (!header)
			header = &digest_in_force[list];
	}
#endif

	if (bytes > room_bytes)
	{
		free(scratch);
		room_bytes = 0;
		if (!(scratch = memalign(32, bytes)))
			return;
		room_bytes = bytes;
	}
	digest_words(&tag, 4);
#ifdef HALO_DC_FP_GROUP_CHECK
	/* (S1's grouped draw's check: a packed-colour header's last four words are padding the TA ignores, left as the
	header's maker found them: the face colour of an intensity header alone (colour type 2 or 3) is read) */
	if (header)
		digest_words(header, (((*(const uint32_t *)header) >> 4) & 3) >= 2 ? sizeof(*header) : 4 * sizeof(uint32_t));
#else
	if (header)
		digest_words(header, sizeof(*header));
#endif
	copy.sq = memory_begin(scratch);
	dc_fk_emit(&copy);
	memory_end();
	dcache_inval_range((uintptr_t)scratch, bytes);
	digest_words(scratch, bytes);
#ifdef HALO_DC_STATIC_MERGE_CHECK
	if (dc_pvr_digest_unordered)
	{
		if (dc_pvr_digest_unit_dump)
		{
			const uint32_t *w = (const uint32_t *)scratch;
			unsigned long k;

			printf("sbunit: p %d %d %p %08lx %lu %08lx\n", list, dc_pvr_kind, dc_pvr_owner, (unsigned long)dc_pvr_digest,
				bytes, (unsigned long)((const uint32_t *)header)[0]);
			printf("sbwords: %08lx", (unsigned long)dc_pvr_digest);
			for (k = 0; k < 24 && k < bytes / 4; k++)
				printf(" %08lx", (unsigned long)w[k]);
			printf("\n");
		}
		dc_pvr_digest_unordered_sum += dc_pvr_digest;
		dc_pvr_digest_unordered_units++;
		dc_pvr_digest = ordered;
	}
#endif
}
#define DIGEST_PASS(list, header, emit, bytes) \
	do { if (dc_pvr_digest_on) digest_pass(list, header, emit, bytes); } while (0)
#else
#define DIGEST_PASS(list, header, emit, bytes) do { } while (0)
#endif
#ifdef HALO_DC_SENDER_DIGEST
/* port: (phases NC1 and D1's checks, after GW's lesson: a sender the digest
missed matched at 0 words both ways) every sender's calls while the digest
is on, in this order: triangles, quads, quad runs, interleaved triangles,
strips, floor strips, floor pairs, floor pass groups, staged strips, staged
interleaved triangles. Each one digests what it sends */
unsigned long dc_pvr_digest_senders[10];
#define SENDER_COUNT(which) do { if (dc_pvr_digest_on) dc_pvr_digest_senders[which]++; } while (0)
#define SENDER_DIGEST(tag, from, bytes) \
	do { if (dc_pvr_digest_on) { uint32_t tag_ = (tag); digest_words(&tag_, 4); digest_words(from, bytes); } } \
	while (0)
#else
#define SENDER_COUNT(which) do { } while (0)
#define SENDER_DIGEST(tag, from, bytes) do { } while (0)
#endif

void dc_pvr_triangles(const struct dc_pvr_state *drawn, const struct dc_pvr_vertex *vertices, unsigned long count)
{
	struct dc_pvr_state copy, overflowed;
	const struct dc_pvr_state *state = sky_state(drawn, &copy);
	int sky = state != drawn;
	int list;
	unsigned long bytes = count * sizeof(pvr_vertex_t);
	uint8_t *tail, *start;
	unsigned long index;
	int header;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	if (HHA_TAPPING && dc_hud_half_tap_triangles(drawn, vertices, count))
		return;
#endif
	BEFORE();
	SENDER_COUNT(0);
	if (!count || pvr.dropping)
		return;
#ifdef HALO_DC_VERTEX_AUDIT
	dc_audit_ta_vertices += count;
#endif
	/* (the frame begun first: a list's first header is always sent) */
	scene_begin();
#ifdef HALO_DC_SETUP_AT_LOAD
	/* (phase N18: the header's compare once, not three times) */
	if (SETUP_AT_LOAD)
	{
		header = header_needed(state);
		state = overflow_state_header(state, bytes, &overflowed, header);
		if (state == &overflowed)
			header = header_needed(state);
	}
	else
#endif
	state = overflow_state(state, bytes, &overflowed);
	list = state->list;
#ifdef HALO_DC_SETUP_AT_LOAD
	if (!SETUP_AT_LOAD)
#endif
	header = header_needed(state);
	if (!validate(state, count, bytes + (header ? sizeof(pvr_poly_hdr_t) : 0),
		(count / 3) * strip_parameters(parameter_vertex(state), 3), __builtin_return_address(0)))
		return;
#if defined(HALO_DC_TA_DIGEST) || defined(HALO_DC_LEAN_SMALL_CHECK) || defined(HALO_DC_FP_GROUP_CHECK) || \
	defined(HALO_DC_GLASS_SHORT_CHECK) || defined(HALO_DC_SENDER_DIGEST) || defined(HALO_DC_STATIC_MERGE_CHECK) /* port: (and phase S's check, S1's grouped
	draw's, GL's, NC1's and D1's) */
	if (dc_pvr_digest_on)
	{
		uint32_t tag = 0x7b000000u | (uint32_t)list | (header ? 0x100u : 0u);

#ifdef HALO_DC_STATIC_MERGE_CHECK
		if (dc_pvr_digest_unordered)
		{
			uint32_t ordered = dc_pvr_digest;

			dc_pvr_digest = 2166136261u;
			tag = 0x7b000000u | (uint32_t)list;
			digest_words(&tag, 4);
			digest_words(header ? floor_header(state) : &digest_in_force[list], sizeof(pvr_poly_hdr_t));
			digest_words(vertices, count * sizeof(*vertices));
			if (dc_pvr_digest_unit_dump)
				printf("sbunit: t %d %d %p %08lx %lu\n", list, dc_pvr_kind, dc_pvr_owner, (unsigned long)dc_pvr_digest,
					count);
			dc_pvr_digest_unordered_sum += dc_pvr_digest;
			dc_pvr_digest_unordered_units++;
			dc_pvr_digest = ordered;
		}
		else
#endif
		{
			if (!dc_pvr_digest_notag)
				digest_words(&tag, 4);
			digest_words(vertices, count * sizeof(*vertices));
		}
	}
#endif
	cost_triangles(state, state == &overflowed, vertices, count);
#ifdef HALO_DC_VALIDATE_PVR
	for (index = 0; index < count; index++)
		if (!vertex_valid(vertices[index].x, vertices[index].y, vertices[index].z, __builtin_return_address(0)))
			return;
#endif
	if (list == DIRECT_LIST && DIRECT_NOW)
	{
		direct_begin();
		if (header)
			direct_header(state);
		for (index = 0; index < count; index++)
		{
			const word_t *vertex = (const word_t *)&vertices[index];
			word_t *d = (word_t *)pvr_dr_target();

			d[0] = (index % 3) == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
			d[1] = vertex[0];
			d[2] = vertex[1];
			d[3] = vertex[2];
			d[4] = vertex[3];
			d[5] = vertex[4];
			d[6] = vertex[5];
			d[7] = vertex[6];
			if (sky)
				((pvr_vertex_t *)d)->z = pvr.sky_depth;
			pvr_dr_commit(d);
		}
		direct_end();
		pvr.used[list] += bytes;
		return;
	}
	if (header)
		bytes += sizeof(pvr_poly_hdr_t);
	start = tail = room(list, bytes);
	if (!start)
		return;
	if (header)
	{
		header_compile(state, (pvr_poly_hdr_t *)tail);
		tail += sizeof(pvr_poly_hdr_t);
		header_sent(state);
	}
	for (index = 0; index < count; index++)
	{
		pvr_vertex_t *vertex = (pvr_vertex_t *)tail;
		const struct dc_pvr_vertex *source = &vertices[index];

		vertex->flags = (index % 3) == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
		vertex->x = source->x;
		vertex->y = source->y;
		vertex->z = source->z;
		vertex->u = source->u;
		vertex->v = source->v;
		vertex->argb = source->argb;
		vertex->oargb = source->offset_argb;
		tail += sizeof(pvr_vertex_t);
	}
	if (sky)
		sky_depth(start + (header ? sizeof(pvr_poly_hdr_t) : 0), count * sizeof(pvr_vertex_t));
	probe(state, start + (header ? sizeof(pvr_poly_hdr_t) : 0), count * sizeof(pvr_vertex_t));
	made(list, start, bytes);
}

/* ---------- the 2D path (the native HUD: dc_native_hud.c)

Screen quads in the translucent list, the direct one: each a strip of four
(its corners 0, 1, 3, 2), the header sent only when the state changes, as
dc_pvr_triangles does, with its validation and cost. */
void dc_pvr_quads(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices, unsigned long quad_count)
{
	static const unsigned char strip[4] = { 0, 1, 3, 2 };
	unsigned long bytes = quad_count * 4 * sizeof(pvr_vertex_t), quad;
	int header;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	if (HHA_TAPPING && dc_hud_half_tap_quads(state, vertices, quad_count))
		return;
#endif
	BEFORE();
	SENDER_COUNT(1);
	SENDER_DIGEST(0x71000000u | (uint32_t)state->list, state, sizeof(*state));
	SENDER_DIGEST(0x71100000u, vertices, quad_count * 4 * sizeof(*vertices));
	if (!quad_count || pvr.dropping)
		return;
	if (state->list != DIRECT_LIST || PROBING || AB_GENERIC)
	{
		/* (another list, or the probe's build: as triangles) */
		struct dc_pvr_vertex triangles[6];
		static const unsigned char fan[6] = { 0, 1, 2, 0, 2, 3 };
		int k;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
		hha_nest++;
#endif
		for (quad = 0; quad < quad_count; quad++)
		{
			for (k = 0; k < 6; k++)
				triangles[k] = vertices[quad * 4 + fan[k]];
			dc_pvr_triangles(state, triangles, 6);
		}
#ifdef HALO_DC_HUD_HALF_RATE_ANY
		hha_nest--;
#endif
		return;
	}
	scene_begin();
	header = header_needed(state);
	if (!validate(state, quad_count * 4, bytes + (header ? sizeof(pvr_poly_hdr_t) : 0),
		quad_count * strip_parameters(parameter_vertex(state), 4), __builtin_return_address(0)))
	{
		return;
	}
	cost_quads(vertices, quad_count);
	direct_begin();
	if (header)
		direct_header(state);
	for (quad = 0; quad < quad_count; quad++)
	{
		int corner;

		for (corner = 0; corner < 4; corner++)
		{
			const word_t *vertex = (const word_t *)&vertices[quad * 4 + strip[corner]];
			word_t *d = (word_t *)pvr_dr_target();

			d[0] = corner == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
			d[1] = vertex[0];
			d[2] = vertex[1];
			d[3] = vertex[2];
			d[4] = vertex[3];
			d[5] = vertex[4];
			d[6] = vertex[5];
			d[7] = vertex[6];
			pvr_dr_commit(d);
		}
	}
	direct_end();
	pvr.used[DIRECT_LIST] += bytes;
}

/* The 2D path's batch (the native HUD's flush, build.py --hud-batch): runs
of quads, each run with its own state (a palette bank, a blend), in one
write, validated once, the lock taken once, each run's header compiled the
first time its state is seen and kept (QUAD_HEADERS of them), where a call
of dc_pvr_quads for each run did all of it again: about 10 us a run in
Flycast, 35 runs a frame at 4 views. The same TA data as those calls. */
#define QUAD_HEADERS 16

static const pvr_poly_hdr_t *quad_header(const struct dc_pvr_state *state)
{
	static struct
	{
		struct dc_pvr_state state;
		pvr_poly_hdr_t header;
		int valid;
	} kept[QUAD_HEADERS];
	static unsigned next;
	unsigned k;

	for (k = 0; k < QUAD_HEADERS; k++)
		if (kept[k].valid && STATE_EQUAL(&kept[k].state, state))
			return &kept[k].header;
	k = next++ % QUAD_HEADERS;
	kept[k].state = *state;
	header_compile(state, &kept[k].header);
	kept[k].valid = 1;
	return &kept[k].header;
}

void dc_pvr_quad_runs(const struct dc_pvr_state *states, const unsigned short *quad_counts, unsigned long run_count,
	const struct dc_pvr_vertex *vertices)
{
	static const unsigned char strip[4] = { 0, 1, 3, 2 };
	unsigned long quad_count = 0, bytes, run, quad;
	const struct dc_pvr_vertex *at;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	if (HHA_TAPPING && dc_hud_half_tap_quad_runs(states, quad_counts, run_count, vertices))
		return;
#endif
	BEFORE();
	SENDER_COUNT(2);
#ifdef HALO_DC_SENDER_DIGEST
	if (dc_pvr_digest_on)
	{
		unsigned long r, quads = 0;

		for (r = 0; r < run_count; r++)
			quads += quad_counts[r];
		SENDER_DIGEST(0x72000000u | (uint32_t)run_count, states, run_count * sizeof(*states));
		SENDER_DIGEST(0x72100000u, quad_counts, run_count * sizeof(*quad_counts));
		SENDER_DIGEST(0x72200000u, vertices, quads * 4 * sizeof(*vertices));
	}
#endif
	if (!run_count || pvr.dropping)
		return;
	for (run = 0; run < run_count; run++)
		quad_count += quad_counts[run];
	if (states[0].list != DIRECT_LIST || PROBING || AB_GENERIC)
	{
		/* (another list, or the probe's build: a run at a time) */
#ifdef HALO_DC_HUD_HALF_RATE_ANY
		hha_nest++;
#endif
		for (run = 0, at = vertices; run < run_count; at += quad_counts[run] * 4, run++)
			dc_pvr_quads(&states[run], at, quad_counts[run]);
#ifdef HALO_DC_HUD_HALF_RATE_ANY
		hha_nest--;
#endif
		return;
	}
	scene_begin();
	bytes = quad_count * 4 * sizeof(pvr_vertex_t) + run_count * sizeof(pvr_poly_hdr_t);
	if (!validate(&states[0], quad_count * 4, bytes, quad_count * strip_parameters(parameter_vertex(&states[0]), 4),
		__builtin_return_address(0)))
	{
		return;
	}
	for (run = 0, at = vertices; run < run_count; at += quad_counts[run] * 4, run++)
		cost_quads(at, quad_counts[run]);
	direct_begin();
	for (run = 0, at = vertices; run < run_count; run++)
	{
		const word_t *from = (const word_t *)quad_header(&states[run]);
		word_t *d = (word_t *)pvr_dr_target();
		int word;

		for (word = 0; word < 8; word++)
			d[word] = from[word];
		pvr_dr_commit(d);
		for (quad = 0; quad < quad_counts[run]; quad++, at += 4)
		{
			int corner;

			for (corner = 0; corner < 4; corner++)
			{
				const word_t *vertex = (const word_t *)&at[strip[corner]];

				d = (word_t *)pvr_dr_target();
				d[0] = corner == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
				d[1] = vertex[0];
				d[2] = vertex[1];
				d[3] = vertex[2];
				d[4] = vertex[3];
				d[5] = vertex[4];
				d[6] = vertex[5];
				d[7] = vertex[6];
				pvr_dr_commit(d);
			}
		}
	}
	direct_end();
	header_sent(&states[run_count - 1]);
	pvr.used[DIRECT_LIST] += bytes;
}

void dc_pvr_palette(unsigned long first, const uint16_t *entries, unsigned long count)
{
	unsigned long index;

	BEFORE();
#ifdef HALO_DC_SELF_ILLUMINATION_PLASMA
	/* (the palette ARGB8888 for the plasma's 8-bit colours: each 4 bits
	widened as the PVR widened them) */
	pvr_set_pal_format(PVR_PAL_ARGB8888);
	for (index = 0; index < count && first + index < 1024; index++)
	{
		uint32_t entry = entries[index];

		pvr_set_pal_entry((uint32_t)(first + index), ((entry >> 12 & 15) * 17u) << 24 | ((entry >> 8 & 15) * 17u) << 16 |
			((entry >> 4 & 15) * 17u) << 8 | (entry & 15) * 17u);
	}
#else
	pvr_set_pal_format(PVR_PAL_ARGB4444);
	for (index = 0; index < count && first + index < 1024; index++)
		pvr_set_pal_entry((uint32_t)(first + index), entries[index]);
#endif
}

#ifdef HALO_DC_SELF_ILLUMINATION_PLASMA
void dc_pvr_palette32(unsigned long first, const uint32_t *entries, unsigned long count)
{
	unsigned long index;

	BEFORE();
	pvr_set_pal_format(PVR_PAL_ARGB8888);
	for (index = 0; index < count && first + index < 1024; index++)
		pvr_set_pal_entry((uint32_t)(first + index), entries[index]);
}
#endif

/* A recipe's passes interleaved: each triangle's passes in turn, before the
next triangle's (passes that build a pixel's color one after another). In
the direct list, as one write: the lock taken once, each pass's header made
once and written before its triangle, where a call for each triangle and
pass (dc_pvr_triangles) took the store queues' lock, compared the header
and validated each time: two thirds of a decal's draw, and decals are
drawn by the dozen a frame while firing. Another list: by dc_pvr_triangles.
The sky's (its layers of several maps): each pass at its own sky depth,
taken once a call (sky_state), as a draw of its own would be */
/* the last pass drawn, of pass_count */
static int last_pass_drawn(const unsigned char *drawn, int pass_count)
{
	int pass = pass_count - 1;

	while (pass > 0 && !drawn[pass])
		pass--;
	return pass;
}

void dc_pvr_triangles_interleaved(const struct dc_pvr_state *states, int pass_count, const unsigned char *drawn,
	struct dc_pvr_vertex *const *pass_vertices, unsigned long count)
{
	pvr_poly_hdr_t headers[DC_PVR_MAXIMUM_INTERLEAVED];
	struct dc_pvr_state sky_states[DC_PVR_MAXIMUM_INTERLEAVED];
	float sky_depths[DC_PVR_MAXIMUM_INTERLEAVED];
	const struct dc_pvr_state *last_state = NULL;
	unsigned long triangle, vertex;
	int pass, passes = 0, last = -1;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	if (HHA_TAPPING && dc_hud_half_tap_other())
		return;
#endif
	BEFORE();
	SENDER_COUNT(3);
#ifdef HALO_DC_SENDER_DIGEST
	if (dc_pvr_digest_on)
	{
		int p;

		SENDER_DIGEST(0x73000000u | (uint32_t)pass_count, drawn, (unsigned long)pass_count);
		for (p = 0; p < pass_count; p++)
		{
			if (!drawn[p])
				continue;
			SENDER_DIGEST(0x73100000u | (uint32_t)p, &states[p], sizeof(states[p]));
			SENDER_DIGEST(0x73200000u, pass_vertices[p], count * sizeof(*pass_vertices[p]));
		}
	}
#endif
	if (!count || pvr.dropping)
		return;
	for (pass = 0; pass < pass_count; pass++)
		passes += drawn[pass] != 0;
	if (!passes)
		return;
	scene_begin();
	/* (the general way: another list, the probe's build, or more passes than
	there are headers for) */
	if (pass_count > DC_PVR_MAXIMUM_INTERLEAVED || PROBING || AB_GENERIC)
	{
		for (triangle = 0; triangle + 2 < count; triangle += 3)
			for (pass = 0; pass < pass_count; pass++)
				if (drawn[pass])
					dc_pvr_triangles(&states[pass], pass_vertices[pass] + triangle, 3);
		return;
	}
	for (pass = 0; pass < pass_count; pass++)
	{
		if (drawn[pass] && states[pass].list != DIRECT_LIST)
		{
			for (triangle = 0; triangle + 2 < count; triangle += 3)
				for (pass = 0; pass < pass_count; pass++)
					if (drawn[pass])
						dc_pvr_triangles(&states[pass], pass_vertices[pass] + triangle, 3);
			return;
		}
	}
#ifdef HALO_DC_VERTEX_AUDIT
	dc_audit_ta_vertices += count * (unsigned long)passes;
#endif
	/* each pass's triangles and a header before each: validated as a draw */
	for (pass = 0; pass < pass_count; pass++)
	{
		const struct dc_pvr_state *state;

		if (!drawn[pass])
			continue;
		state = sky_state(&states[pass], &sky_states[pass]);
		sky_depths[pass] = pvr.sky_depth;
		if (!validate(state, count, count * sizeof(pvr_vertex_t) + (count / 3) * sizeof(pvr_poly_hdr_t),
			(count / 3) * strip_parameters(parameter_vertex(state), 3), __builtin_return_address(0)))
		{
			return;
		}
		header_compile(state, &headers[pass]);
		cost_triangles(state, 0, pass_vertices[pass], count);
		if (pass == last_pass_drawn(drawn, pass_count))
			last_state = state;
	}
#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab &&
		!ab_fits((count / 3) * (unsigned long)passes * (sizeof(pvr_poly_hdr_t) + 3 * sizeof(pvr_vertex_t))))
		return;
#endif
	direct_begin();
	for (triangle = 0; triangle + 2 < count; triangle += 3)
	{
		for (pass = 0; pass < pass_count; pass++)
		{
			const word_t *from;
			word_t *d;
			int word;

			if (!drawn[pass])
				continue;
			/* (a pass alone needs its header once) */
			if (passes > 1 || last != pass)
			{
				from = (const word_t *)&headers[pass];
				d = (word_t *)pvr_dr_target();
				for (word = 0; word < 8; word++)
					d[word] = from[word];
				pvr_dr_commit(d);
				pvr.used[DIRECT_LIST] += sizeof(pvr_poly_hdr_t);
				last = pass;
			}
			for (vertex = 0; vertex < 3; vertex++)
			{
				const word_t *source = (const word_t *)&pass_vertices[pass][triangle + vertex];

				d = (word_t *)pvr_dr_target();
				d[0] = vertex == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
				d[1] = source[0];
				d[2] = source[1];
				d[3] = pvr.sky ? *(const word_t *)&sky_depths[pass] : source[2];
				d[4] = source[3];
				d[5] = source[4];
				d[6] = source[5];
				d[7] = source[6];
				pvr_dr_commit(d);
			}
			pvr.used[DIRECT_LIST] += 3 * sizeof(pvr_vertex_t);
		}
	}
	direct_end();
	/* (the list's last header: the last pass's) */
	header_sent(last_state);
}

#if defined(HALO_DC_CULL_TINY) || defined(HALO_DC_AB)
/* the tiny triangles' cull (build.py --cull-tiny): a strip's triangles
that repeat a vertex (a stitch between strips) or cover less than
CULL_TINY_AREA square pixels on the screen are not sent, each run broken
around them into runs of its own (their positions kept, so each keeps its
winding: dc_pvr_strips repeats an odd one's first). A model far away is
mostly such triangles (the overshield's sphere at 20 units: 180 under a
quarter of a pixel, 116 stitches): TA data that draws next to nothing.
Into cull.runs: their count, or run_count with runs as they are where more
runs would be made than it holds. Only under dc_pvr_cull_tiny_hint: a test
of every triangle cost more than it saved where they are large (Flycast,
4 players: structure +2.3 ms) */
#define CULL_TINY_AREA 0.05f
#define CULL_RUNS 256

static struct
{
	struct dc_pvr_run runs[CULL_RUNS];
} cull;

static const struct dc_pvr_run *cull_tiny(const struct dc_native_vertex *vertices, const uint16_t *indices,
	const struct dc_pvr_run *runs, unsigned long *run_count)
{
	unsigned long made = 0, index, k;

	for (index = 0; index < *run_count; index++)
	{
		unsigned long first = runs[index].first, end = first + runs[index].count, open = 0;
		unsigned a, b;
		float ax, ay, bx, by;
		int in_run = 0;

		if (runs[index].count < 3)
			continue;
		/* (the window's last two vertices kept: one loaded a triangle) */
		a = indices[first];
		b = indices[first + 1];
		ax = vertices[a].x;
		ay = vertices[a].y;
		bx = vertices[b].x;
		by = vertices[b].y;
		for (k = first + 2; k <= end; k++)
		{
			int keep = 0;

			if (k < end)
			{
				unsigned c = indices[k];
				float cx = vertices[c].x, cy = vertices[c].y;
				float twice = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);

				keep = a != b && b != c && a != c &&
					(twice >= 2.0f * CULL_TINY_AREA || twice <= -2.0f * CULL_TINY_AREA);
				a = b;
				b = c;
				ax = bx;
				ay = by;
				bx = cx;
				by = cy;
			}
			if (keep && !in_run)
			{
				open = k - 2;
				in_run = 1;
			}
			else if (!keep && in_run)
			{
				if (made == CULL_RUNS)
					return runs;
				cull.runs[made].first = open;
				cull.runs[made].count = k - open;
				made++;
				in_run = 0;
			}
		}
	}
	*run_count = made;
	return cull.runs;
}
#endif

int dc_pvr_strips(const struct dc_pvr_state *drawn, const struct dc_native_vertex *vertices, const uint16_t *indices,
	const struct dc_pvr_run *runs, unsigned long run_count, const struct dc_native_strip_attributes *attributes)
{
	struct dc_pvr_state copy, overflowed;
	const struct dc_pvr_state *state = sky_state(drawn, &copy);
	int sky = state != drawn;
	int list;
	unsigned long total = 0, parameters = 0, bytes, index, vertex = parameter_vertex(state);
	uint8_t *start, *tail;
	int header;
	/* port: (the opaque paths' split, dc_bench.h: the stores the loop's,
	the rest the pass's header and bookkeeping) */
	int split_left;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	if (HHA_TAPPING && dc_hud_half_tap_other())
		return 1;
#endif
	BEFORE();
	SENDER_COUNT(4);
#if defined(HALO_DC_GLASS_SHORT_CHECK) || defined(HALO_DC_SENDER_DIGEST) || defined(HALO_DC_STATIC_MERGE_CHECK)
	/* port: (phase GL's check: what the call sends, from its inputs: its state, and each run's vertices' position,
	coordinates and colours as the emit reads them) */
	if (dc_pvr_digest_on)
	{
		uint32_t tag = 0x7e000000u | (uint32_t)run_count;
		unsigned long r, k;

		digest_words(&tag, 4);
		digest_words(drawn, sizeof(*drawn));
		for (r = 0; r < run_count; r++)
		{
			digest_words(&runs[r].count, sizeof(runs[r].count));
			for (k = 0; k < runs[r].count; k++)
			{
				unsigned long at = indices[runs[r].first + k];
				uint32_t words[4];

				digest_words(&vertices[at], 3 * sizeof(float));
				if (attributes->uv)
					digest_words((const char *)attributes->uv + at * attributes->uv_stride, 2 * sizeof(float));
				words[0] = attributes->argb ? attributes->argb[at] : attributes->argb_constant;
				words[1] = attributes->offset_argbs ? attributes->offset_argbs[at] : attributes->offset_argb;
				words[2] = attributes->uv16 != NULL;
				words[3] = 0;
				digest_words(words, sizeof(words));
			}
		}
	}
#endif
#ifdef HALO_DC_FP_GROUP_CHECK
	/* (S1's grouped draw's check: the call's state and its runs' vertices' positions, in order) */
	if (dc_pvr_digest_on)
	{
		uint32_t tag = 0x7d000000u | (uint32_t)run_count;
		unsigned long r, k;

		digest_words(&tag, 4);
		digest_words(drawn, sizeof(*drawn));
		for (r = 0; r < run_count; r++)
		{
			for (k = 0; k < runs[r].count; k++)
				digest_words(&vertices[indices[runs[r].first + k]], 3 * sizeof(float));
		}
	}
#endif
	PASS_STAGE(pass_mark);
#if defined(HALO_DC_CULL_TINY) || defined(HALO_DC_AB)
	/* (on with --cull-tiny; in the A/B disc's window of its own) */
#ifdef HALO_DC_CULL_TINY
	if (dc_pvr_cull_tiny_hint)
#else
	if (dc_pvr_cull_tiny_hint && DC_AB(DC_AB_CULL_TINY))
#endif
	{
		unsigned long kept = run_count;
		const struct dc_pvr_run *culled = cull_tiny(vertices, indices, runs, &kept);

		if (culled != runs)
		{
			runs = culled;
			run_count = kept;
		}
	}
#endif

#ifdef HALO_DC_SETUP_AT_LOAD
	/* (the meshlet's runs measured once for its passes: dc_pvr_measured) */
	if (SETUP_AT_LOAD && dc_pvr_measured && dc_pvr_measured->runs == runs && dc_pvr_measured->run_count == run_count)
	{
		total = dc_pvr_measured->total;
		parameters = dc_pvr_measured->fixed + dc_pvr_measured->per_vertex * vertex;
	}
	else
#endif
	for (index = 0; index < run_count; index++)
	{
		if (runs[index].count)
		{
			total += runs[index].count + (runs[index].first & 1);
			parameters += strip_parameters(vertex, runs[index].count + (runs[index].first & 1));
		}
	}
	if (!total || pvr.dropping)
		return 1;
#ifdef HALO_DC_VERTEX_AUDIT
	dc_audit_ta_vertices += total;
#endif
	bytes = total * sizeof(pvr_vertex_t);
	scene_begin();
#ifdef HALO_DC_VALIDATE_PVR
	for (index = 0; index < run_count; index++)
	{
		unsigned long k;

		for (k = 0; k < runs[index].count; k++)
		{
			const struct dc_native_vertex *v = &vertices[indices[runs[index].first + k]];

			if (!vertex_valid(v->x, v->y, v->z, __builtin_return_address(0)))
				return 1;
		}
	}
#endif
#ifdef HALO_DC_SETUP_AT_LOAD
	if (SETUP_AT_LOAD)
	{
		/* (the header's compare once a pass, not three times) */
		header = header_needed(state);
		state = overflow_state_header(state, bytes, &overflowed, header);
		if (state == &overflowed)
			header = header_needed(state);
		list = state->list;
		if (!validate(state, total, bytes + (header ? sizeof(pvr_poly_hdr_t) : 0), parameters,
			__builtin_return_address(0)))
			return 1;
		PASS_STAGE_END(DC_AUDIT_PASS_STATE, pass_mark);
		PASS_STAGE_AGAIN(pass_mark);
		cost_strips(state, state == &overflowed, vertices, indices, runs, run_count);
		PASS_STAGE_END(DC_AUDIT_PASS_COST, pass_mark);
		PASS_STAGE_AGAIN(pass_mark);
	}
	else
#endif
	{
		state = overflow_state(state, bytes, &overflowed);
		list = state->list;
		if (!validate(state, total, bytes + (header_needed(state) ? sizeof(pvr_poly_hdr_t) : 0), parameters,
			__builtin_return_address(0)))
			return 1;
		PASS_STAGE_END(DC_AUDIT_PASS_STATE, pass_mark);
		PASS_STAGE_AGAIN(pass_mark);
		cost_strips(state, state == &overflowed, vertices, indices, runs, run_count);
		PASS_STAGE_END(DC_AUDIT_PASS_COST, pass_mark);
		PASS_STAGE_AGAIN(pass_mark);
		{
			PASS_STAGE(header_mark);
			header = header_needed(state);
			PASS_STAGE_END(DC_AUDIT_PASS_HEADER, header_mark);
		}
	}
	if (list == DIRECT_LIST && DIRECT_NOW)
	{
		struct strip_source source;

		strip_source_make(&source, attributes);
		direct_begin();
		if (header)
			direct_header(state);
		PASS_STAGE_END(DC_AUDIT_PASS_STATE, pass_mark);
		split_left = DC_SPLIT_SWAP(DC_SPLIT_LOOP);
#ifdef HALO_DC_FUSED_EMIT
		if (fused_ready(&source, vertices, indices, runs, run_count, sky, attributes->uv16 != NULL))
		{
			for (index = 0; index < run_count; index++)
			{
				if (runs[index].count)
					fused_run_direct(indices + runs[index].first, runs[index].count, runs[index].first & 1);
			}
			DC_SPLIT(split_left);
			direct_end();
			pvr.used[list] += bytes;
			return 1;
		}
#endif
		for (index = 0; index < run_count; index++)
		{
			const struct dc_pvr_run *run = &runs[index];

			if (!run->count)
				continue;
			if (sky && attributes->uv16)
				run_direct(&source, vertices, indices + run->first, run->count, run->first & 1, 1, 1);
			else if (sky)
				run_direct(&source, vertices, indices + run->first, run->count, run->first & 1, 1, 0);
			else if (attributes->uv16)
				run_direct(&source, vertices, indices + run->first, run->count, run->first & 1, 0, 1);
			else
				run_direct(&source, vertices, indices + run->first, run->count, run->first & 1, 0, 0);
		}
		DC_SPLIT(split_left);
		direct_end();
		pvr.used[list] += bytes;
		return 1;
	}
	if (header)
		bytes += sizeof(pvr_poly_hdr_t);
	start = tail = room(list, bytes);
	if (!start)
		return 0;
	if (header)
	{
		PASS_STAGE(header_mark);
		header_compile(state, (pvr_poly_hdr_t *)tail);
		tail += sizeof(pvr_poly_hdr_t);
		header_sent(state);
		PASS_STAGE_END(DC_AUDIT_PASS_HEADER, header_mark);
	}
	if (!PROBING)
	{
		/* (the vertices through the store queues, as the direct list's,
		into the buffer: run_memory) */
		struct strip_source source;
		uintptr_t sq;

		strip_source_make(&source, attributes);
		PASS_STAGE_END(DC_AUDIT_PASS_STATE, pass_mark);
		split_left = DC_SPLIT_SWAP(DC_SPLIT_LOOP);
#ifdef HALO_DC_FUSED_EMIT
		if (fused_ready(&source, vertices, indices, runs, run_count, sky, attributes->uv16 != NULL))
		{
			sq = memory_begin(tail);
			for (index = 0; index < run_count; index++)
			{
				if (runs[index].count)
					sq = fused_run_memory(sq, indices + runs[index].first, runs[index].count, runs[index].first & 1);
			}
			memory_end();
			DC_SPLIT(split_left);
			made_cached(list, start, bytes, header ? sizeof(pvr_poly_hdr_t) : 0);
			return 1;
		}
#endif
		sq = memory_begin(tail);
		for (index = 0; index < run_count; index++)
		{
			const struct dc_pvr_run *run = &runs[index];

			if (!run->count)
				continue;
			if (sky && attributes->uv16)
				sq = run_memory(sq, &source, vertices, indices + run->first, run->count, run->first & 1, 1, 1);
			else if (sky)
				sq = run_memory(sq, &source, vertices, indices + run->first, run->count, run->first & 1, 1, 0);
			else if (attributes->uv16)
				sq = run_memory(sq, &source, vertices, indices + run->first, run->count, run->first & 1, 0, 1);
			else
				sq = run_memory(sq, &source, vertices, indices + run->first, run->count, run->first & 1, 0, 0);
		}
		memory_end();
		DC_SPLIT(split_left);
		PASS_STAGE_AGAIN(pass_mark);
		made_cached(list, start, bytes, header ? sizeof(pvr_poly_hdr_t) : 0);
		PASS_STAGE_END(DC_AUDIT_PASS_CACHE, pass_mark);
		return 1;
	}
	for (index = 0; index < run_count; index++)
	{
		const struct dc_pvr_run *run = &runs[index];

		if (!run->count)
			continue;
		if (run->first & 1)
		{
			/* (the first index once more, not ending the strip) */
			dc_native_strip_emit(vertices, indices + run->first, 1, attributes, (struct dc_native_ta_vertex *)tail);
			((struct dc_native_ta_vertex *)tail)->flags = DC_NATIVE_TA_VERTEX;
			tail += sizeof(pvr_vertex_t);
		}
		tail += dc_native_strip_emit(vertices, indices + run->first, run->count, attributes,
			(struct dc_native_ta_vertex *)tail) * sizeof(pvr_vertex_t);
	}
	if (sky)
		sky_depth(start + (header ? sizeof(pvr_poly_hdr_t) : 0), total * sizeof(pvr_vertex_t));
	probe(state, start + (header ? sizeof(pvr_poly_hdr_t) : 0), total * sizeof(pvr_vertex_t));
	made(list, start, bytes);
	return 1;
}

#if defined(HALO_DC_FLOOR_KERNELS) && !PROBING
/* port: the floor kernels' passes' headers, each compiled once (a draw's
passes take a few states, the same each meshlet): by the whole state,
which is all header_compile reads, the least recently made replaced */
#define FLOOR_HEADERS 16

static struct
{
	struct dc_pvr_state state;
	pvr_poly_hdr_t header;
} floor_headers[FLOOR_HEADERS];
static unsigned long floor_headers_made, floor_header_last;

static const pvr_poly_hdr_t *floor_header(const struct dc_pvr_state *state)
{
	unsigned long index, slot;

#ifdef HALO_DC_SETUP_AT_LOAD
	/* (a compiled state's own: phase N18) */
	if (state_compiled(state))
		return compiled_header(state);
#endif
#if defined(HALO_DC_PVR_PASS_LEAN) && defined(HALO_DC_SETUP_AT_LOAD)
	/* (--pvr-pass-lean: any state's, once a frame, not by memcmp among
	FLOOR_HEADERS: the models' passes outnumbered them) */
	if (PASS_LEAN)
	{
		const struct compiled_entry *entry = compiled_find(state);

		if (entry)
			return &entry->header;
	}
#endif
	if (STATE_EQUAL(&floor_headers[floor_header_last].state, state) &&
		floor_header_last < floor_headers_made)
	{
		return &floor_headers[floor_header_last].header;
	}
	for (index = 0; index < FLOOR_HEADERS && index < floor_headers_made; index++)
	{
		if (STATE_EQUAL(&floor_headers[index].state, state))
		{
			floor_header_last = index;
			return &floor_headers[index].header;
		}
	}
	slot = floor_headers_made++ % FLOOR_HEADERS;
	floor_headers[slot].state = *state;
	header_compile(state, &floor_headers[slot].header);
	floor_header_last = slot;
	return &floor_headers[slot].header;
}

#ifdef HALO_DC_SETUP_AT_LOAD
void dc_pvr_fk_runs_measure(struct dc_pvr_runs_measure *measure, const struct dc_fk_run *runs, unsigned long run_count)
{
	unsigned long index;

	measure->runs = runs;
	measure->run_count = run_count;
	measure->total = measure->fixed = measure->per_vertex = 0;
	for (index = 0; index < run_count; index++)
		measure_add(measure, runs[index].count + runs[index].odd);
}
#endif

#ifdef HALO_DC_CROSSINGS_KERNEL_SEND
/* (phase NC2) the crossings' TA vertices after the runs', from sq on */
#ifndef N136_CROSSINGS
#define N136_CROSSINGS(crossings, count) ((void)0)
#endif
#define CROSSINGS_SQ(to, crossings, count) \
	do { if (count) { N136_CROSSINGS(crossings, count); (crossings)->sq = (to); dc_fk_crossings_emit(crossings); } } while (0)
/* (the same, and the address after the crossings' lines) */
#define CROSSINGS_SEND(to, crossings, count) \
	((count) ? (N136_CROSSINGS(crossings, count), (crossings)->sq = (to), dc_fk_crossings_emit(crossings)) : (to))
#else
#define CROSSINGS_SQ(sq, crossings, count) do { } while (0)
#define CROSSINGS_SEND(to, crossings, count) (to)
#endif
#if defined(HALO_DC_CROSSINGS_KERNEL_SEND) && defined(HALO_DC_SENDER_DIGEST)
/* (phase NC2's check: the crossings' vertices digested as dc_pvr_triangles digests them when called after the runs
(header: sent with no runs before them): the kernel's lines written to memory first, each one's command word
checked (dc_pvr_crossings_wrong) and its seven words digested) */
unsigned long dc_pvr_crossings_wrong;
static void crossings_digest(int list, int header, const struct dc_fk_crossings *crossings, unsigned long count)
{
	static uint32_t lines[64 * 6 * 8] __attribute__((aligned(32)));
	struct dc_fk_crossings copy = *crossings;
	uint32_t tag = 0x7b000000u | (uint32_t)list | (header ? 0x100u : 0u);
	unsigned long index;

	if (count > 64 * 6)
	{
		dc_pvr_crossings_wrong++;
		return;
	}
	copy.sq = (uintptr_t)lines;
	if (dc_fk_crossings_emit(&copy) != (uintptr_t)&lines[count * 8])
		dc_pvr_crossings_wrong++;
	digest_words(&tag, 4);
	for (index = 0; index < count; index++)
	{
		if (lines[index * 8] != (index % 3 == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX))
			dc_pvr_crossings_wrong++;
		digest_words(&lines[index * 8 + 1], 7 * 4);
	}
}
#define CROSSINGS_DIGEST(list, header, crossings, count) \
	do { if (dc_pvr_digest_on && (count)) crossings_digest((list), (header), (crossings), (count)); } while (0)
#else
#define CROSSINGS_DIGEST(list, header, crossings, count) do { } while (0)
#endif

/* port: the floor kernels' pass (phase N14a, dc_floor_kernel.h): as
dc_pvr_strips, the runs' TA vertices written by dc_fk_emit straight
through the store queues, the header from floor_header; (phase NC2) and
triangle_count crossing vertices after them by dc_fk_crossings_emit, each
triangle its own strip, as dc_pvr_triangles would send them after the runs
(dc_pvr_floor_strips_crossings) */
static inline __attribute__((always_inline)) int floor_strips(const struct dc_pvr_state *state,
	struct dc_fk_emit *emit, struct dc_fk_crossings *triangles, unsigned long triangle_count)
{
	struct dc_pvr_state overflowed;
	int list, header;
	unsigned long total = 0, parameters = 0, bytes, index, vertex = parameter_vertex(state);
	uint8_t *start, *tail;
	/* port: (the opaque paths' split: as dc_pvr_strips') */
	int split_left;
	/* (phase NC2: the runs' vertices alone, and their bytes) */
	unsigned long runs_total, runs_bytes;
	/* (N67: the pass's own work around the kernel's emission, the vertex
	audit's pass_state before it and pass_cache after it) */
	PASS_STAGE(floor_mark);

	BEFORE();
	/* (as the two calls count: the runs' when there are any) */
	if (!triangle_count || emit->run_count)
		SENDER_COUNT(5);
	if (triangle_count)
		SENDER_COUNT(0);
#ifdef HALO_DC_SETUP_AT_LOAD
	/* (the meshlet's runs measured once for its passes: dc_pvr_measured) */
	if (SETUP_AT_LOAD && dc_pvr_measured && dc_pvr_measured->runs == emit->runs &&
		dc_pvr_measured->run_count == emit->run_count)
	{
		total = dc_pvr_measured->total;
		parameters = dc_pvr_measured->fixed + dc_pvr_measured->per_vertex * vertex;
	}
	else
#endif
	for (index = 0; index < emit->run_count; index++)
	{
		unsigned long count = emit->runs[index].count + emit->runs[index].odd;

		total += count;
		parameters += strip_parameters(vertex, count);
	}
	runs_total = total;
	/* (a triangle a strip of 3, as dc_pvr_triangles counts them) */
	total += triangle_count;
	parameters += (triangle_count / 3) * strip_parameters(vertex, 3);
	if (!total || pvr.dropping)
		return 1;
#ifdef HALO_DC_VERTEX_AUDIT
	dc_audit_ta_vertices += total;
#endif
	bytes = total * sizeof(pvr_vertex_t);
	runs_bytes = runs_total * sizeof(pvr_vertex_t);
	(void)runs_bytes;
	scene_begin();
#ifdef HALO_DC_VALIDATE_PVR
	for (index = 0; index < emit->run_count; index++)
	{
		unsigned long k;

		for (k = 0; k < emit->runs[index].count; k++)
		{
			const struct dc_fk_stage *s = &emit->staging[emit->runs[index].first[k] & 0x7f];

			if (!vertex_valid(s->x, s->y, s->z, __builtin_return_address(0)))
				return 1;
		}
	}
#endif
#ifdef HALO_DC_SETUP_AT_LOAD
	/* (phase N18: the header's compare once) */
	if (SETUP_AT_LOAD)
	{
		header = header_needed(state);
		state = overflow_state_header(state, bytes, &overflowed, header);
		if (state == &overflowed)
			header = header_needed(state);
	}
	else
#endif
	{
		state = overflow_state(state, bytes, &overflowed);
		header = header_needed(state);
	}
	list = state->list;
	if (!validate(state, total, bytes + (header ? sizeof(pvr_poly_hdr_t) : 0), parameters,
		__builtin_return_address(0)))
		return 1;
	if (list == DIRECT_LIST && !AB_GENERIC)
	{
		if (runs_total)
			DIGEST_PASS(list, header ? floor_header(state) : NULL, emit, runs_bytes);
		CROSSINGS_DIGEST(list, header && !runs_total, triangles, triangle_count);
		direct_begin();
		if (header)
		{
			const word_t *from = (const word_t *)floor_header(state);
			word_t *d = (word_t *)pvr_dr_target();
			int word;

			for (word = 0; word < 8; word++)
				d[word] = from[word];
			pvr_dr_commit(d);
			header_sent(state);
			pvr.used[list] += sizeof(pvr_poly_hdr_t);
		}
		/* (the TA's input from the store queues' base on: a pass's few KB
		stay within its polygon area) */
		split_left = DC_SPLIT_SWAP(DC_SPLIT_LOOP);
		emit->sq = DR_SQ();
		PASS_STAGE_END(DC_AUDIT_PASS_STATE, floor_mark);
		if (runs_total)
			emit->sq = dc_fk_emit(emit);
		DR_SQ_DONE(CROSSINGS_SEND(emit->sq, triangles, triangle_count));
		PASS_STAGE_AGAIN(floor_mark);
		DC_SPLIT(split_left);
		direct_end();
		pvr.used[list] += bytes;
		PASS_STAGE_END(DC_AUDIT_PASS_CACHE, floor_mark);
		return 1;
	}
	if (header)
		bytes += sizeof(pvr_poly_hdr_t);
	start = tail = room(list, bytes);
	if (!start)
		return 0;
	if (runs_total)
		DIGEST_PASS(list, header ? floor_header(state) : NULL, emit, runs_bytes);
	CROSSINGS_DIGEST(list, header && !runs_total, triangles, triangle_count);
	if (header)
	{
		memcpy(tail, floor_header(state), sizeof(pvr_poly_hdr_t));
		tail += sizeof(pvr_poly_hdr_t);
		header_sent(state);
	}
	split_left = DC_SPLIT_SWAP(DC_SPLIT_LOOP);
	emit->sq = memory_begin(tail);
	PASS_STAGE_END(DC_AUDIT_PASS_STATE, floor_mark);
	if (runs_total)
		emit->sq = dc_fk_emit(emit);
	CROSSINGS_SQ(emit->sq, triangles, triangle_count);
	PASS_STAGE_AGAIN(floor_mark);
	memory_end();
	DC_SPLIT(split_left);
	made_cached(list, start, bytes, header ? sizeof(pvr_poly_hdr_t) : 0);
	PASS_STAGE_END(DC_AUDIT_PASS_CACHE, floor_mark);
	return 1;
}

int dc_pvr_floor_strips(const struct dc_pvr_state *state, struct dc_fk_emit *emit)
{
	return floor_strips(state, emit, NULL, 0);
}

#ifdef HALO_DC_CROSSINGS_KERNEL_SEND
/* (the common case: not the sky, a direct list sent at once, not a probe's, a validating or a census build: else the
caller's two calls) */
int dc_pvr_crossings_mergeable(const struct dc_pvr_state *state)
{
#if defined(HALO_DC_VALIDATE_PVR) || defined(HALO_DC_TA_CENSUS)
	(void)state;
	return 0;
#else
	return !pvr.sky && !PROBING && !(state->list == DIRECT_LIST && !DIRECT_NOW);
#endif
}

int dc_pvr_floor_strips_crossings(const struct dc_pvr_state *state, struct dc_fk_emit *emit,
	struct dc_fk_crossings *crossings, unsigned long vertex_count)
{
	return floor_strips(state, emit, crossings, vertex_count);
}
#endif
#if (defined(HALO_DC_MODEL_ROUTINE) || defined(HALO_DC_MODEL_ROUTINE_AB) || defined(HALO_DC_MODEL_ROUTINE_CHECK)) && \
	defined(HALO_DC_SETUP_AT_LOAD) && defined(HALO_DC_FLOOR_KERNELS) && !PROBING
/* port: phase M's hand-off (build.py --model-routine, dc_xbox_native.c's
model_routine_draw; the structure routine's dc_pvr_floor_pass_quick,
structure-routine-e6ccc6, for one emit): dc_pvr_floor_strips for its
common case, a compiled state's pass whose runs' measure is given, with the
budget's accept, the room and the header as that path makes them and the same
counters, in few lines. Anything else (no scene yet, a draw waiting before
it, the sky, a budget that may refuse, a list that would overflow, a probe's
or an audit's build) is dc_pvr_floor_strips itself, the measure given */
#if defined(HALO_DC_PVR_PASS_LEAN) && !defined(HALO_DC_VALIDATE_PVR) && !defined(HALO_DC_TA_CENSUS) && \
	!defined(HALO_DC_VERTEX_AUDIT)
#define PASS_QUICK_BUILT 1
#endif

#ifdef HALO_DC_MODEL_ROUTINE_CHECK
/* (--model-routine-check: the passes made quick, and those sent on to dc_pvr_floor_strips) */
unsigned long dc_pvr_quick_counts[2];
#define QUICK_COUNT(k) (dc_pvr_quick_counts[k]++)
#else
#define QUICK_COUNT(k) do { } while (0)
#endif

__attribute__((optimize("Os"))) int dc_pvr_floor_pass_quick(const struct dc_pvr_state *state,
	struct dc_fk_emit *emit, const struct dc_pvr_runs_measure *measure)
{
	int done;

#if defined(PASS_QUICK_BUILT) && !PROBING
	unsigned long total = measure->total, parameters, bytes, need, late, class;
	int list = state->list, header, kind = dc_pvr_kind;
	struct view *view;
	uint8_t *start, *tail;

	if (!SETUP_AT_LOAD || !PASS_LEAN || !pvr.scene_open || dc_pvr_before || pvr.dropping || pvr.sky || pvr.view < 0 ||
		!pvr.late_margin || (unsigned)kind >= DC_PVR_KIND_COUNT || !total || N132_DROPPING)
	{
		goto each;
	}
	parameters = measure->fixed + measure->per_vertex * parameter_vertex(state);
	bytes = total * sizeof(pvr_vertex_t);
	header = header_needed(state);
	if ((list != DIRECT_LIST || AB_SCENE) && (pvr.buffered + bytes + (header ? sizeof(pvr_poly_hdr_t) : 0) > BUFFER_LIMIT ||
		((!pvr.segment_count || pvr.segments[pvr.segment_count - 1].list != list) && pvr.segment_count == SEGMENTS)))
	{
		goto each;
	}
	need = pvr.parameters + parameters;
	if (total > MAXIMUM_DRAW_VERTICES || need > pvr.budget_whole)
		goto each;
	class = 1UL << kind;
	view = &pvr.views[pvr.view];
	/* (validate_lean's accept: a late kind, the first person's, counted
	late; any other within the budget less the view's late) */
	if (!(class & LATE_KINDS))
	{
		late = !view->late_last ? pvr.late_none :
			(view->late_last > view->late ? view->late_last - view->late : 0) + pvr.late_margin;
		if (need + late > pvr.budget_whole ||
			((class & OPTIONAL_KINDS) && need + late + pvr.optional_room > pvr.budget_whole))
		{
			goto each;
		}
	}
	else
		view->late += parameters;
	QUICK_COUNT(0);
	pvr.kind_bytes[kind] += bytes + (header ? sizeof(pvr_poly_hdr_t) : 0);
	pvr.kind_vertices[kind] += total;
	pvr.parameters = need;
	view->used += parameters;
	if (list == DIRECT_LIST && !AB_GENERIC)
	{
		DIGEST_PASS(list, header ? floor_header(state) : NULL, emit, bytes);
		direct_begin();
		if (header)
		{
			const word_t *from = (const word_t *)floor_header(state);
			word_t *d = (word_t *)pvr_dr_target();
			int word;

			for (word = 0; word < 8; word++)
				d[word] = from[word];
			pvr_dr_commit(d);
			header_sent(state);
			pvr.used[list] += sizeof(pvr_poly_hdr_t);
		}
		emit->sq = DR_SQ();
		emit->sq = dc_fk_emit(emit);
		DR_SQ_DONE(emit->sq);
		direct_end();
		pvr.used[list] += bytes;
		return 1;
	}
	DIGEST_PASS(list, header ? floor_header(state) : NULL, emit, bytes);
	if (header)
		bytes += sizeof(pvr_poly_hdr_t);
	start = tail = pvr.buffer + pvr.buffered;
	if (header)
	{
		memcpy(tail, floor_header(state), sizeof(pvr_poly_hdr_t));
		tail += sizeof(pvr_poly_hdr_t);
		header_sent(state);
	}
	emit->sq = memory_begin(tail);
	dc_fk_emit(emit);
	memory_end();
	made_cached(list, start, bytes, header ? sizeof(pvr_poly_hdr_t) : 0);
	return 1;
each:
#endif
	QUICK_COUNT(1);
	dc_pvr_measured = measure;
	done = dc_pvr_floor_strips(state, emit);
	dc_pvr_measured = NULL;
	return done;
}
#endif
#if (defined(HALO_DC_MODEL_ROUTINE) || defined(HALO_DC_MODEL_ROUTINE_AB) || defined(HALO_DC_MODEL_ROUTINE_CHECK)) && \
	defined(HALO_DC_SETUP_AT_LOAD) && defined(HALO_DC_FLOOR_KERNELS) && !PROBING
/* port: phase M's hand-off once a draw (dc_pvr.h's struct dc_pvr_pass_run):
a draw's meshlets of one state to a buffered list are each its own pass
today, each with the header's test, the store queues' begin and end and the
list's bookkeeping (made_cached). Their bytes are contiguous in the list's
last segment, so here the header is tested and sent at the run's first
meshlet, the store queues pointed once, and the bookkeeping made once at
its end: the same bytes in the same segment. Each meshlet's budget and room
are accepted as dc_pvr_floor_pass_quick's, against what the run has made so
far; one that is not the common case ends the run and is that function's */
__attribute__((optimize("Os"))) int dc_pvr_floor_pass_run(struct dc_pvr_pass_run *run,
	const struct dc_pvr_state *state, struct dc_fk_emit *emit, const struct dc_pvr_runs_measure *measure)
{
#if defined(PASS_QUICK_BUILT) && !PROBING
	unsigned long total = measure->total, parameters, bytes, need, late, class, header;
	int list = state->list, kind = dc_pvr_kind;
	struct view *view;

	if (!SETUP_AT_LOAD || !PASS_LEAN || list == DIRECT_LIST || !pvr.scene_open || dc_pvr_before || pvr.dropping ||
		pvr.sky || pvr.view < 0 || !pvr.late_margin || (unsigned)kind >= DC_PVR_KIND_COUNT || !total || N132_DROPPING)
	{
		goto each;
	}
	parameters = measure->fixed + measure->per_vertex * parameter_vertex(state);
	bytes = total * sizeof(pvr_vertex_t);
	if (run->open)
	{
		header = 0;
		if (pvr.buffered + run->bytes + bytes > BUFFER_LIMIT)
			goto each;
	}
	else
	{
		header = header_needed(state) ? sizeof(pvr_poly_hdr_t) : 0;
		if (pvr.buffered + bytes + header > BUFFER_LIMIT ||
			((!pvr.segment_count || pvr.segments[pvr.segment_count - 1].list != list) && pvr.segment_count == SEGMENTS))
		{
			goto each;
		}
	}
	need = pvr.parameters + parameters;
	if (total > MAXIMUM_DRAW_VERTICES || need > pvr.budget_whole)
		goto each;
	class = 1UL << kind;
	view = &pvr.views[pvr.view];
	if (!(class & LATE_KINDS))
	{
		late = !view->late_last ? pvr.late_none :
			(view->late_last > view->late ? view->late_last - view->late : 0) + pvr.late_margin;
		if (need + late > pvr.budget_whole ||
			((class & OPTIONAL_KINDS) && need + late + pvr.optional_room > pvr.budget_whole))
		{
			goto each;
		}
	}
	else
		view->late += parameters;
	QUICK_COUNT(0);
	pvr.kind_bytes[kind] += bytes + header;
	pvr.kind_vertices[kind] += total;
	pvr.parameters = need;
	view->used += parameters;
	DIGEST_PASS(list, header ? floor_header(state) : NULL, emit, bytes);
	if (!run->open)
	{
		uint8_t *start = pvr.buffer + pvr.buffered;

		if (header)
		{
			memcpy(start, floor_header(state), sizeof(pvr_poly_hdr_t));
			header_sent(state);
		}
		run->list = list;
		run->start = start;
		run->bytes = header;
		run->header = header;
		run->sq = memory_begin(start + header);
		run->open = 1;
	}
	emit->sq = run->sq;
	run->sq = dc_fk_emit(emit);
	run->bytes += bytes;
	return 1;
each:
	dc_pvr_floor_pass_run_end(run);
#endif
	return dc_pvr_floor_pass_quick(state, emit, measure);
}

void dc_pvr_floor_pass_run_end(struct dc_pvr_pass_run *run)
{
	if (!run->open)
		return;
	memory_end();
	made_cached(run->list, run->start, run->bytes, run->header);
	run->open = 0;
}
#endif
#if defined(HALO_DC_PAIR_EMIT) || defined(HALO_DC_PAIR_EMIT_AB)
/* port: (N59's find, build.py --pair-emit) a meshlet's lightmap pass, to a
buffered list, and its base pass, to the direct list, written by one loop
(dc_fk_emit_pair_shared): each pass's measure, budget, room and header as
dc_pvr_floor_strips makes them, in the order its two calls would (the
lightmap's budget and room, then the base's budget), so a refusal or a full
buffer counts and draws as it would. The lightmap's list full enough to go
to the direct list, or a pass not of such a list: -1, the caller's two
calls. --pair-emit-check also writes both passes as their own loops would,
and the pair, to memory, and compares */
#ifdef HALO_DC_PAIR_EMIT_CHECK
static void pair_check(struct dc_fk_emit_pair *pair, unsigned long bytes)
{
	static uint8_t *scratch;
	static unsigned long room_bytes, pairs, differences;
	struct dc_fk_emit_pair copy = *pair;
	struct dc_fk_emit single;

	if (bytes > room_bytes)
	{
		free(scratch);
		room_bytes = bytes;
		if (!(scratch = memalign(32, room_bytes * 4)))
		{
			room_bytes = 0;
			return;
		}
	}
	single = pair->ta;
	single.sq = memory_begin(scratch);
	dc_fk_emit(&single);
	memory_end();
	single = pair->memory;
	single.sq = memory_begin(scratch + room_bytes);
	dc_fk_emit(&single);
	memory_end();
	copy.ta.sq = memory_begin(scratch + 2 * room_bytes);
	copy.memory.sq = (uintptr_t)(scratch + 3 * room_bytes);
	(pair->ta.stride == 20 ? dc_fk_emit_pair_shared_20 : dc_fk_emit_pair_shared)(&copy);
	memory_end();
	dcache_inval_range((uintptr_t)scratch, room_bytes * 4);
	if ((memcmp(scratch, scratch + 2 * room_bytes, bytes) != 0 ||
		memcmp(scratch + room_bytes, scratch + 3 * room_bytes, bytes) != 0) && differences++ < 8)
	{
		printf("pair-emit: DIFFERENCE: a meshlet's %lu bytes (base %s, lightmap %s)\n", bytes,
			memcmp(scratch, scratch + 2 * room_bytes, bytes) ? "differ" : "the same",
			memcmp(scratch + room_bytes, scratch + 3 * room_bytes, bytes) ? "differ" : "the same");
	}
	if (!(++pairs & 1023))
		printf("pair-emit: %lu pairs checked, %lu differences\n", pairs, differences);
}
#endif

int dc_pvr_floor_strips_pair(const struct dc_pvr_state *memory_state, int memory_kind,
	const struct dc_pvr_state *ta_state, int ta_kind, struct dc_fk_emit_pair *pair)
{
	struct dc_pvr_state overflowed;
	unsigned long total = 0, parameters_memory = 0, parameters_ta = 0, bytes, index;
	unsigned long vertex_memory = parameter_vertex(memory_state), vertex_ta = parameter_vertex(ta_state);
	int list = memory_state->list, header_memory, header_ta;
	uint8_t *start, *tail;

	if (list == DIRECT_LIST || ta_state->list != DIRECT_LIST || AB_GENERIC)
		return -1;
	BEFORE();
	SENDER_COUNT(6);
#ifdef HALO_DC_SETUP_AT_LOAD
	if (SETUP_AT_LOAD && dc_pvr_measured && dc_pvr_measured->runs == pair->ta.runs &&
		dc_pvr_measured->run_count == pair->ta.run_count)
	{
		total = dc_pvr_measured->total;
		parameters_memory = dc_pvr_measured->fixed + dc_pvr_measured->per_vertex * vertex_memory;
		parameters_ta = dc_pvr_measured->fixed + dc_pvr_measured->per_vertex * vertex_ta;
	}
	else
#endif
	for (index = 0; index < pair->ta.run_count; index++)
	{
		unsigned long count = pair->ta.runs[index].count + pair->ta.runs[index].odd;

		total += count;
		parameters_memory += strip_parameters(vertex_memory, count);
		parameters_ta += strip_parameters(vertex_ta, count);
	}
	if (!total || pvr.dropping)
		return 1;
	bytes = total * sizeof(pvr_vertex_t);
	scene_begin();
	header_memory = header_needed(memory_state);
	if (overflow_state_header(memory_state, bytes, &overflowed, header_memory) != memory_state)
		return -1;
	dc_pvr_kind = memory_kind;
	if (!validate(memory_state, total, bytes + (header_memory ? sizeof(pvr_poly_hdr_t) : 0), parameters_memory,
		__builtin_return_address(0)))
	{
		dc_pvr_kind = ta_kind;
		return dc_pvr_floor_strips(ta_state, &pair->ta);
	}
	start = tail = room(list, bytes + (header_memory ? sizeof(pvr_poly_hdr_t) : 0));
	if (!start)
		return 0;
	if (header_memory)
	{
		memcpy(tail, floor_header(memory_state), sizeof(pvr_poly_hdr_t));
		tail += sizeof(pvr_poly_hdr_t);
		header_sent(memory_state);
	}
	dc_pvr_kind = ta_kind;
	header_ta = header_needed(ta_state);
	if (
#ifdef HALO_DC_LISTS_BUFFERED
		/* (phase N132B: the lightmap's bytes and the base map's both go to the buffer) */
		(pvr.scene_ab && !ab_fits(bytes + (header_memory ? sizeof(pvr_poly_hdr_t) : 0) + bytes +
			(header_ta ? sizeof(pvr_poly_hdr_t) : 0))) ||
#endif
		!validate(ta_state, total, bytes + (header_ta ? sizeof(pvr_poly_hdr_t) : 0), parameters_ta,
		__builtin_return_address(0)))
	{
		/* (the base refused: the lightmap alone, as dc_pvr_floor_strips') */
		DIGEST_PASS(list, header_memory ? floor_header(memory_state) : NULL, &pair->memory, bytes);
		pair->memory.sq = memory_begin(tail);
		dc_fk_emit(&pair->memory);
		memory_end();
		made_cached(list, start, bytes + (header_memory ? sizeof(pvr_poly_hdr_t) : 0),
			header_memory ? sizeof(pvr_poly_hdr_t) : 0);
		return 1;
	}
#ifdef HALO_DC_PAIR_EMIT_CHECK
	pair_check(pair, bytes);
#endif
	/* (both passes' words, as dc_pvr_floor_strips would digest them one by one) */
	DIGEST_PASS(list, header_memory ? floor_header(memory_state) : NULL, &pair->memory, bytes);
	DIGEST_PASS(DIRECT_LIST, header_ta ? floor_header(ta_state) : NULL, &pair->ta, bytes);
#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab)
	{
		/* (the lightmap's run first: the base map's lines follow it in the buffer) */
		made_cached(list, start, bytes + (header_memory ? sizeof(pvr_poly_hdr_t) : 0),
			header_memory ? sizeof(pvr_poly_hdr_t) : 0);
	}
#endif
	direct_begin();
	if (header_ta)
	{
		const word_t *from = (const word_t *)floor_header(ta_state);
		word_t *d = (word_t *)pvr_dr_target();
		int word;

		for (word = 0; word < 8; word++)
			d[word] = from[word];
		pvr_dr_commit(d);
		header_sent(ta_state);
		pvr.used[DIRECT_LIST] += sizeof(pvr_poly_hdr_t);
	}
	pair->ta.sq = DR_SQ();
	pair->memory.sq = (uintptr_t)tail;
	N136_FK_PAIR(pair);
#ifdef HALO_DC_LISTS_BUFFERED
	{
		uintptr_t ta_end = (pair->ta.stride == 20 ? dc_fk_emit_pair_shared_20 : dc_fk_emit_pair_shared)(pair);

		DR_SQ_DONE(ta_end);
	}
#else
	(pair->ta.stride == 20 ? dc_fk_emit_pair_shared_20 : dc_fk_emit_pair_shared)(pair);
#endif
	direct_end();
	pvr.used[DIRECT_LIST] += bytes;
#ifdef HALO_DC_LISTS_BUFFERED
	if (!pvr.scene_ab)
#endif
	made_cached(list, start, bytes + (header_memory ? sizeof(pvr_poly_hdr_t) : 0),
		header_memory ? sizeof(pvr_poly_hdr_t) : 0);
	return 1;
}
#endif

#ifdef HALO_DC_PVR_PASS_GROUP
/* port: N67's P2 (build.py --pvr-pass-group): a pass of several meshlets,
one state, as dc_pvr_floor_strips does them one by one, with what a pass
asks of the PVR (the scene, the header's compare, the budget, the room, the
store queues' lock, the buffer's bookkeeping) asked once for the group. The
passes' set-up and list end were 2,800 + 750 cycles each at IPC 0.3 (the
model, N67 section 8): the code of the checks was out of the instruction
cache by the kernels between them. The same TA words and the same counters
as the calls one by one: any case that is not the common one (the direct
list, a state that overflows, a budget that may refuse, a late kind) is
those calls */
#define PASS_GROUP_MAXIMUM 16

static int pass_group_each(const struct dc_pvr_state *state, int kind, struct dc_fk_emit *emits, unsigned long count)
{
	unsigned long index;

	for (index = 0; index < count; index++)
	{
		dc_pvr_kind = kind;
		if (!dc_pvr_floor_strips(state, &emits[index]))
			return 0;
	}
	return 1;
}

/* (whether validate would accept `parameters` more of the kind, as
validate_lean's own test: PASS_LEAN's; false is not a refusal, it is the
calls one by one) */
#ifdef HALO_DC_PVR_PASS_LEAN
static int pass_group_admits(int kind, unsigned long parameters)
{
	unsigned long need = pvr.parameters + parameters, class = 1UL << kind, late;
	struct view *view;

	if (pvr.view < 0 || !pvr.late_margin || need > pvr.budget_whole || (class & LATE_KINDS))
		return 0;
	view = &pvr.views[pvr.view];
	late = !view->late_last ? pvr.late_none :
		(view->late_last > view->late ? view->late_last - view->late : 0) + pvr.late_margin;
	return need + late <= pvr.budget_whole &&
		(!(class & OPTIONAL_KINDS) || need + late + pvr.optional_room <= pvr.budget_whole);
}
#endif

#ifdef HALO_DC_PVR_PASS_GROUP_CHECK
static unsigned long pass_group_counts[3];

/* (the group's TA words in the buffer against dc_fk_emit_reference's, emit by emit) */
static void pass_group_check(const uint8_t *start, const unsigned long *totals, struct dc_fk_emit *emits,
	unsigned long count, int header)
{
	static uint32_t *scratch;
	static unsigned long scratch_size;
	const uint32_t *got = (const uint32_t *)((uintptr_t)(start + (header ? sizeof(pvr_poly_hdr_t) : 0)) | 0xA0000000UL);
	unsigned long index, bytes = 0;

	for (index = 0; index < count; index++)
		bytes += totals[index] * sizeof(pvr_vertex_t);
	if (bytes > scratch_size)
	{
		free(scratch);
		scratch_size = (bytes + 4095) & ~4095UL;
		scratch = memalign(32, scratch_size);
		if (!scratch)
		{
			scratch_size = 0;
			return;
		}
	}
	for (index = 0; index < count; index++)
	{
		struct dc_fk_emit check = emits[index];
		unsigned long words = totals[index] * 8, word;

		if (!totals[index])
			continue;
		check.sq = (uintptr_t)scratch;
		if (dc_fk_emit_reference(&check) != check.sq + words * 4)
		{
			if (pass_group_counts[2]++ < 20)
				printf("halo: pass-group: DIFFERENCE: the emission's end, emit %lu of %lu\n", index, count);
			got += words;
			continue;
		}
		for (word = 0; word < words; word++)
		{
			if (got[word] != scratch[word])
			{
				if (pass_group_counts[2]++ < 20)
					printf("halo: pass-group: DIFFERENCE: emit %lu of %lu, word %lu: %08lx, wanted %08lx\n", index, count,
						word, (unsigned long)got[word], (unsigned long)scratch[word]);
				break;
			}
		}
		got += words;
	}
	pass_group_counts[0]++;
	pass_group_counts[1] += count;
	if (!(pass_group_counts[0] % 2000))
		printf("halo: pass-group: %lu groups (%lu emits) checked, %lu differences\n", pass_group_counts[0],
			pass_group_counts[1], pass_group_counts[2]);
}
#endif

int dc_pvr_floor_pass_group(const struct dc_pvr_state *state, int kind, struct dc_fk_emit *emits, unsigned long count)
{
	unsigned long totals[PASS_GROUP_MAXIMUM], total = 0, parameters = 0, bytes, index, vertex;
	struct dc_pvr_state overflowed;
	int list, header;
	uint8_t *start, *tail;
	uintptr_t sq;
	int split_left;

	SENDER_COUNT(7);

#if defined(HALO_DC_SETUP_AT_LOAD) && defined(HALO_DC_PVR_PASS_LEAN) && !defined(HALO_DC_VALIDATE_PVR) && \
	!defined(HALO_DC_TA_CENSUS) && !PROBING
	if (count < 2 || count > PASS_GROUP_MAXIMUM || !SETUP_AT_LOAD || !PASS_LEAN || pvr.dropping || pvr.sky ||
		state->list == DIRECT_LIST || (unsigned)kind >= DC_PVR_KIND_COUNT)
		return pass_group_each(state, kind, emits, count);
	BEFORE();
	vertex = parameter_vertex(state);
	for (index = 0; index < count; index++)
	{
		unsigned long each = 0, each_parameters = 0, run;

		for (run = 0; run < emits[index].run_count; run++)
		{
			unsigned long runs = emits[index].runs[run].count + emits[index].runs[run].odd;

			each += runs;
			each_parameters += strip_parameters(vertex, runs);
		}
		totals[index] = each;
		total += each;
		parameters += each_parameters;
	}
	if (!total || total > MAXIMUM_DRAW_VERTICES)
		return pass_group_each(state, kind, emits, count);
#ifdef HALO_DC_VERTEX_AUDIT
	dc_audit_ta_vertices += total;
#endif
	bytes = total * sizeof(pvr_vertex_t);
	scene_begin();
	header = header_needed(state);
	if (overflow_state_header(state, bytes, &overflowed, header) != state ||
		!pass_group_admits(kind, parameters))
	{
#ifdef HALO_DC_VERTEX_AUDIT
		dc_audit_ta_vertices -= total;
#endif
		return pass_group_each(state, kind, emits, count);
	}
	list = state->list;
	dc_pvr_kind = kind;
	if (!validate(state, total, bytes + (header ? sizeof(pvr_poly_hdr_t) : 0), parameters, __builtin_return_address(0)))
		return 1;
	if (header)
		bytes += sizeof(pvr_poly_hdr_t);
	start = tail = room(list, bytes);
	if (!start)
		return 0;
	if (header)
	{
		memcpy(tail, floor_header(state), sizeof(pvr_poly_hdr_t));
		tail += sizeof(pvr_poly_hdr_t);
		header_sent(state);
	}
#ifdef HALO_DC_SENDER_DIGEST
	/* (each meshlet's words as dc_pvr_floor_strips would digest them, the header with the first) */
	for (index = 0; index < count; index++)
	{
		if (totals[index])
		{
			DIGEST_PASS(list, header ? floor_header(state) : NULL, &emits[index], totals[index] * sizeof(pvr_vertex_t));
			header = 0;
		}
	}
	header = tail != start;
#endif
	split_left = DC_SPLIT_SWAP(DC_SPLIT_LOOP);
	sq = memory_begin(tail);
	for (index = 0; index < count; index++)
	{
		if (!totals[index])
			continue;
		emits[index].sq = sq;
		sq = dc_fk_emit(&emits[index]);
	}
	memory_end();
	DC_SPLIT(split_left);
	made_cached(list, start, bytes, header ? sizeof(pvr_poly_hdr_t) : 0);
#ifdef HALO_DC_PVR_PASS_GROUP_CHECK
	pass_group_check(start, totals, emits, count, header);
#endif
	return 1;
#else
	(void)totals; (void)total; (void)parameters; (void)bytes; (void)index; (void)vertex; (void)overflowed; (void)list;
	(void)header; (void)start; (void)tail; (void)sq; (void)split_left;
	return pass_group_each(state, kind, emits, count);
#endif
}
#endif
#endif

/* ---------- presentation */

#if defined(HALO_DC_TA_DMA_CYCLE_STEAL) || defined(HALO_DC_PROBE_N162)
/* port: phase N162 (N160's D; build.py --ta-dma-cycle-steal, on by default since 2026-12-04, the project plan D257): the TA lists'
DMA as KOS's pvr_dma_load_ta (pvr_dma.c), with the SH-4's DMAC in cycle-steal mode, the bus released between 32-byte
units, where KOS's own config is static and burst. The same bytes in the same order. The PVR DMA's interrupt is taken
first here and passed on to KOS's handler for every transfer not this one's, so a texture load KOS makes runs its own
handler. A transfer this path cannot start (the channel busy, an unaligned source) goes by KOS's burst path, so the
chain never stops. Console (dcload, 285, half): the 4-view fight -0.56 Blood Gulch, -0.35 Carousel, the 2-view -0.24.
PROBE N162 switches it by window (DC_N162_CYCLE_STEAL) */
#include <arch/dmac.h>
#ifdef HALO_DC_PROBE_N162
#define CS_ON DC_N162(DC_N162_CYCLE_STEAL)
#else
#define CS_ON 1
#endif
static asic_evt_handler_entry_t cs_chained;
static int cs_hooked;
static volatile int cs_busy;
static pvr_dma_callback_t cs_callback;
static void *cs_cbdata;
static const dma_config_t cs_config =
{
	.channel = DMA_CHANNEL_2,
	.request = DMA_REQUEST_EXTERNAL_MEM_TO_DEV,
	.unit_size = DMA_UNITSIZE_32BYTE,
	.src_mode = DMA_ADDRMODE_INCREMENT,
	.transmit_mode = DMA_TRANSMITMODE_CYCLE_STEAL,
};

static void cs_dma_done(uint32_t code, void *data)
{
	(void)data;
	if (cs_busy)
	{
		pvr_dma_callback_t callback = cs_callback;

		cs_busy = 0;
		cs_callback = NULL;
		if (callback)
			callback(cs_cbdata);
		return;
	}
	if (cs_chained.hdl)
		cs_chained.hdl(code, cs_chained.data);
}

static int cs_load_ta(const void *src, size_t count, pvr_dma_callback_t callback, void *cbdata)
{
	volatile uint32_t *const registers = (volatile uint32_t *)0xa05f6800;
	dma_addr_t address;
	irq_mask_t old;
	int result = -1;

	if (!CS_ON || !cs_hooked)
		return pvr_dma_load_ta(src, count, false, callback, cbdata);
	address = dma_map_src(src, count);
	old = irq_disable();
	if (registers[2] == 0 && !(address & 0x1f) && !dma_transfer(&cs_config, 0, address, count, NULL))
	{
		cs_callback = callback;
		cs_cbdata = cbdata;
		cs_busy = 1;
		registers[0] = PVR_TA_INPUT; /* (KOS's pvr_dest_addr for PVR_DMA_TA, dest 0) */
		registers[1] = count;
		registers[2] = 1;
		result = 0;
	}
	irq_restore(old);
	if (result)
		result = pvr_dma_load_ta(src, count, false, callback, cbdata);
	return result;
}
#define pvr_dma_load_ta(src, count, block, callback, cbdata) cs_load_ta((src), (count), (callback), (cbdata))
#endif

/* the next of pvr.sends by DMA, chained from the last's end
(pvr_dma_load_ta's callback, in its interrupt); none left signals
pvr.sent */
static void segment_send(void *unused)
{
	(void)unused;
	if (++pvr.send_index < pvr.send_count)
	{
#ifdef HALO_DC_PROBE_AB_DMA
		/* PROBE (phase N132B): a chunk KOS refuses (its previous DMA not finished) is counted, and tried again */
		int tries = 0;

		while (pvr_dma_load_ta((void *)pvr.sends[pvr.send_index].start, pvr.sends[pvr.send_index].bytes, false,
			segment_send, NULL) != 0 && tries < 100000)
			tries++;
		if (tries)
			ab_dma_refused++;
		if (tries >= 100000)
			ab_dma_lost++;
#else
		pvr_dma_load_ta((void *)pvr.sends[pvr.send_index].start, pvr.sends[pvr.send_index].bytes, false,
			segment_send, NULL);
#endif
	}
	else
	{
#ifdef HALO_DC_PROBE_N132
		n132_event(N132_DMA_DONE, 0, 0);
#endif
		sem_signal(&pvr.sent);
	}
}

static void send_add(const uint8_t *start, uint32_t bytes)
{
#ifdef HALO_DC_TA_SEND_LINES
	/* port: phase CLB (2026-11-27): a send of 65,560 bytes or more had KOS's dma_map_src write the whole operand
	cache back through its address array (arch_dcache_wback_all, from the DMA's interrupt for every send after the
	first), and the console's stray 8-byte writes carry that loop's values. Here the range is written back line by
	line, as KOS does below that size, and the DMA is given the uncached alias, for which KOS does nothing */
	{
		uintptr_t line = (uintptr_t)start & ~(uintptr_t)31, end = (uintptr_t)start + bytes;

#if defined(HALO_DC_TA_SEND_NO_WBACK_CHECK)
		/* port: phase BKL (build.py --ta-send-no-wback-check): the loop as it was, each block of lines read through the
		uncached alias (the memory the DMA reads) before and after its write back: a line that changes was dirty in the
		operand cache, which --ta-send-no-wback would have left stale. 128 lines (4 KB) a block, a checksum a line */
		{
			static unsigned long wback_lines, wback_dirty, wback_sends, wback_dirty_sends;
			static uint32_t control_line[16] __attribute__((aligned(32)));
			uint32_t before[128];
			int dirty_here = 0;

			if (!wback_sends)
			{
				/* (the control, once: a line dirtied through the cache, read through the alias before and after its write
				back as below; the check must see it, or its zeros mean nothing) */
				volatile uint32_t *cached = control_line;
				volatile const uint32_t *alias = (volatile const uint32_t *)(((uintptr_t)control_line & 0x1fffffff) | 0xa0000000);
				uint32_t was;

				cached[0] = 0x12345678u;
				__asm__ __volatile__("ocbwb @%0" : : "r"((uintptr_t)control_line) : "memory");
				(void)alias[0];
				cached[0] = 0x9abcdef0u; /* dirty, not written back */
				was = alias[0];
				__asm__ __volatile__("ocbwb @%0" : : "r"((uintptr_t)control_line) : "memory");
				(void)alias[8];
				printf("halo: ta-send wback check: control: the alias read %08lx before the write back and %08lx after (%s)\n",
					(unsigned long)was, (unsigned long)alias[0], was != alias[0] ? "seen" : "NOT SEEN: the check cannot see a dirty line");
			}

			while (line < end)
			{
				uintptr_t block_end = line + 128 * 32 < end ? line + 128 * 32 : end;
				uintptr_t at;
				unsigned long n = 0;

				for (at = line; at < block_end; at += 32, n++)
				{
					volatile const uint32_t *alias = (volatile const uint32_t *)((at & 0x1fffffff) | 0xa0000000);

					before[n] = alias[0] ^ (alias[1] * 3u) ^ (alias[2] * 5u) ^ (alias[3] * 7u) ^ (alias[4] * 11u) ^
						(alias[5] * 13u) ^ (alias[6] * 17u) ^ (alias[7] * 19u);
				}
				for (at = line; at < block_end; at += 32)
					__asm__ __volatile__("ocbwb @%0" : : "r"(at) : "memory");
				/* (the write back is on the bus before the reads below: one uncached read of the block's first line first) */
				(void)*(volatile const uint32_t *)((line & 0x1fffffff) | 0xa0000000);
				for (at = line, n = 0; at < block_end; at += 32, n++)
				{
					volatile const uint32_t *alias = (volatile const uint32_t *)((at & 0x1fffffff) | 0xa0000000);
					uint32_t after = alias[0] ^ (alias[1] * 3u) ^ (alias[2] * 5u) ^ (alias[3] * 7u) ^ (alias[4] * 11u) ^
						(alias[5] * 13u) ^ (alias[6] * 17u) ^ (alias[7] * 19u);

					wback_lines++;
					if (after != before[n])
					{
						wback_dirty++;
						dirty_here++;
						if (wback_dirty <= 8)
							printf("halo: ta-send wback check: DIRTY line at %p (a send of %lu bytes at %p)\n", (void *)at,
								(unsigned long)bytes, (const void *)start);
					}
				}
				line = block_end;
			}
			wback_sends++;
			if (dirty_here)
				wback_dirty_sends++;
			if (!(wback_sends & 4095))
				printf("halo: ta-send wback check: %lu sends, %lu lines, %lu dirty lines in %lu sends\n", wback_sends,
					wback_lines, wback_dirty, wback_dirty_sends);
		}
#else
#if defined(HALO_DC_TA_SEND_NO_WBACK) || defined(HALO_DC_PROBE_BKL)
#ifdef HALO_DC_PROBE_BKL
		if (!DC_BKL(DC_BKL_SEND_NO_WBACK))
#endif
		/* (port: phase BKL's --ta-send-no-wback: the loop left out, and each line the buffer's cached writers wrote was
		written back where it was made (made_cached); the uncached alias below is as it was) */
		{
#ifdef HALO_DC_PROBE_BKL
			for (; line < end; line += 32)
				__asm__ __volatile__("ocbwb @%0" : : "r"(line) : "memory");
#endif
		}
#else
		for (; line < end; line += 32)
			__asm__ __volatile__("ocbwb @%0" : : "r"(line) : "memory");
#endif
#endif
		start = (const uint8_t *)(((uintptr_t)start & 0x1fffffff) | 0xa0000000);
	}
#endif
	pvr.sends[pvr.send_count].start = start;
	pvr.sends[pvr.send_count].bytes = bytes;
	pvr.send_count++;
}

/* split screen's dividers in a view's scene: a line of black along each of
its edges inside the screen (as the game's, a line each side of the split:
interface_splitscreen_render, which the views' scenes drop). Once a view:
cold, for the image's room (halo_port_capacity.h) */
static __attribute__((cold)) void dividers_draw(void)
{
	struct dc_pvr_state state;
	struct dc_pvr_vertex corners[4 * 6];
	int edge, count = 0, index;

	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = DC_PVR_BLEND_ONE;
	state.destination_blend = DC_PVR_BLEND_ZERO;
	state.depth_compare = DC_PVR_DEPTH_ALWAYS;
	state.cull = DC_PVR_CULL_NONE;
	memset(corners, 0, sizeof(corners));
	for (edge = 0; edge < 4; edge++)
	{
		/* (left, right, top, bottom: a line 1 pixel wide inside the edge) */
		static const unsigned char corner_x[6] = { 0, 1, 0, 1, 1, 0 }, corner_y[6] = { 0, 0, 1, 0, 1, 1 };
		float x0 = pvr.scene_x0, y0 = pvr.scene_y0, x1 = pvr.scene_x1, y1 = pvr.scene_y1;

		if (edge == 0 && x0 > 0)
			x1 = x0 + 1.0f;
		else if (edge == 1 && x1 < SCREEN_WIDTH)
			x0 = x1 - 1.0f;
		else if (edge == 2 && y0 > 0)
			y1 = y0 + 1.0f;
		else if (edge == 3 && y1 < SCREEN_HEIGHT)
			y0 = y1 - 1.0f;
		else
			continue;
		for (index = 0; index < 6; index++, count++)
		{
			corners[count].x = corner_x[index] ? x1 : x0;
			corners[count].y = corner_y[index] ? y1 : y0;
			corners[count].z = 1.0e6f;
			corners[count].argb = 0xff000000UL;
		}
	}
	dc_pvr_kind = DC_PVR_KIND_CLEAR; dc_pvr_owner = NULL; /* (the TA census) */
	dc_pvr_triangles(&state, corners, count);
}

/* The open scene sent to the TA, and rendered when the TA has it. held: a
view's scene that isn't the frame's last, whose render isn't shown
(render_done). A scene renders within its view's rectangle (the pixel
clip, KOS's pclip; the whole screen for one scene). */
static __attribute__((cold)) void scene_end(int held)
{
	int list, list_pass;

#ifdef HALO_DC_TA_VIEWS
	/* (--ta-views: the view's TA bytes by kind, sent/refused, KB) */
	if (pvr.view >= 0 && pvr.frames % HALO_DC_TA_VIEWS == 0)
	{
		static const char *const names[DC_PVR_KIND_COUNT] = {"other", "env-lightmap", "env-base", "env-detail",
			"env-reflection", "model", "model-fp", "model-env", "transparent", "device", "device-recipe", "clear", "sky"};
		char line[400];
		int length = 0, kind;

		for (kind = 0; kind < DC_PVR_KIND_COUNT; kind++)
			if (pvr.kind_bytes[kind] || pvr.kind_refused[kind])
				length += snprintf(line + length, sizeof(line) - length, " %s=%lu/%lu", names[kind],
					pvr.kind_bytes[kind] / 1024, pvr.kind_refused[kind] / 1024);
		printf("halo: PVR: view %d kinds frame %lu hold %lu:%s\n", pvr.view, pvr.frames, optional_extra[pvr.view] / 1024,
			line);
	}
#endif

#ifdef HALO_DC_CAMO_REFRACTION
	camo_defer_send();
#endif
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	if (pvr.scenes && !pvr.texture_target)
#else
	if (pvr.scenes)
#endif
	{
		void halo_dc_perf_overlay_draw(void); /* dc_perf_overlay.c */

		/* (the overlays, in the view) */
		dividers_draw();
#ifdef HALO_DC_BUG_REPORT
		{
			void halo_dc_bug_report_panel_draw(void); /* dc_bug_report.c */

			/* (phase BR2: a player's open report panel's code, in the player's view) */
			halo_dc_bug_report_panel_draw();
		}
#endif
		halo_dc_perf_overlay_draw();
	}
#if defined(HALO_DC_PROBE_N132) && defined(HALO_DC_PROBE_N136_QUADS)
	/* (PROBE N136: two owners of the probe's own, timed as the others are) */
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
	if (!pvr.texture_target)
#endif
	{
		n136_quad_hidden();
		n136_quad_visible();
		n136_quad_wide0();
		n136_quad_wide3000();
		n136_quad_wide30000();
	}
#endif
#ifdef HALO_DC_PROBE_N132
	{
		int arg = held & 7, kind;
		unsigned long kept = halo_dc_n132_count;

#ifdef HALO_DC_PROBE_N132_DROP
		arg |= n132_slot << 4 | n132_dropping << 3;
#endif
		arg |= (int)(halo_dc_n132_scenes & 0xff) << 8;
		n132_event(N132_SCENE_END, arg, 0);
		/* (the scene's bytes kept when its event was: the report's scenes are the events' in order) */
		if (halo_dc_n132_count != kept && halo_dc_n132_scene_bytes)
		{
			unsigned long row = halo_dc_n132_scenes_kept++;

			if (row < N132_SCENES)
			{
				for (kind = 0; kind < DC_PVR_KIND_COUNT; kind++)
					halo_dc_n132_scene_bytes[row][kind] = (uint16_t)(pvr.kind_bytes[kind] / 64 > 65535 ? 65535 :
						pvr.kind_bytes[kind] / 64);
				halo_dc_n132_scene_bytes[row][DC_PVR_KIND_COUNT] = (uint16_t)(pvr.used[DC_PVR_LIST_OPAQUE] / 64);
				halo_dc_n132_scene_bytes[row][DC_PVR_KIND_COUNT + 1] = (uint16_t)(pvr.used[DC_PVR_LIST_PUNCH_THROUGH] / 64);
				halo_dc_n132_scene_bytes[row][DC_PVR_KIND_COUNT + 2] = (uint16_t)(pvr.used[DC_PVR_LIST_TRANSLUCENT] / 64);
			}
		}
		halo_dc_n132_scenes++;
	}
#endif
#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab)
	{
		/* (phase N132B: the TA wait, at the scene's end: the last scene's render has started when this returns) */
		SQ_HELD_WAIT_BEGIN();
		scene_ta_begin();
		scene_tiles();
		SQ_HELD_WAIT_END();
		ab_scenes++;
		if (pvr.buffered > ab_peak)
			ab_peak = pvr.buffered;
		if ((unsigned long)pvr.segment_count > ab_peak_segments)
			ab_peak_segments = pvr.segment_count;
	}
#endif
	/* (the vertex bytes the frame sends, and the share the buffer held) */
	dc_bench_add(DC_BENCH_LIST_KB,
		(pvr.used[DC_PVR_LIST_OPAQUE] + pvr.used[DC_PVR_LIST_PUNCH_THROUGH] + pvr.used[DC_PVR_LIST_TRANSLUCENT]) / 1024);
	dc_bench_add(DC_BENCH_BUFFERED_KB, pvr.buffered / 1024);
	PVR_SET(PVR_PT_ALPHA_REF, pvr.alpha_reference);
	{
		/* (KOS reads the pixel clip as the render starts, once the TA has
		the scene: after the last scene's render started, scene_begin's
		pvr_wait_ready) */
		int irq = irq_disable();

		if (pvr.scenes)
		{
			pvr_state.pclip_x = ((uint32_t)(pvr.scene_x1 - 1) << 16) | (uint32_t)pvr.scene_x0;
			pvr_state.pclip_y = ((uint32_t)(pvr.scene_y1 - 1) << 16) | (uint32_t)pvr.scene_y0;
		}
		else
		{
			pvr_state.pclip_x = pvr.pclip_x;
			pvr_state.pclip_y = pvr.pclip_y;
		}
		renders.held[renders.submitted & 7] = (unsigned char)held;
#ifdef FLICKER_FILTER
		renders.partial[renders.submitted & 7] = (unsigned char)(pvr.scenes != 0);
#endif
		renders.submitted++;
		irq_restore(irq);
	}
	if (!held)
		pvr.shown = 1;
	/* the direct list ended (pvr_list_finish writes its end through the
	store queues and unlocks them), then the buffered lists by one chain of
	DMA, each list's runs and its end, which goes on while the next frame's
	game runs: the next frame waits for it at its first draw
	(dc_pvr_dma_wait). The TA's end-of-list interrupts start the render
	once every list has ended (KOS's pvr_irq.c), so pvr_scene_finish, which
	would only close lists, isn't called: it would end the buffered lists
	again through the store queues. Waiting here was about 7% of a console's
	frame */
#ifdef HALO_DC_PROBE_AB_TR_SQ
	/* PROBE (phase N132B): the buffered translucent list written to the TA by the store queues here, as it reached it before, in
	place of the DMA */
	if (pvr.scene_ab)
	{
		int index;

		sq_lock((void *)PVR_TA_INPUT);
		for (index = 0; index < pvr.segment_count; index++)
		{
			if (pvr.segments[index].list == DIRECT_LIST)
			{
				const word_t *from = (const word_t *)(pvr.buffer + pvr.segments[index].offset);
				unsigned long line;

				dcache_inval_range((uintptr_t)from, pvr.segments[index].bytes);
				for (line = 0; line < pvr.segments[index].bytes / 32; line++, from += 8)
				{
					word_t *d = (word_t *)pvr_dr_target();
					int word;

					for (word = 0; word < 8; word++)
						d[word] = from[word];
					pvr_dr_commit(d);
				}
			}
		}
		sq_wait();
		pvr_list_finish();
	}
	else
#endif
#ifdef HALO_DC_LISTS_BUFFERED
	if (!pvr.scene_ab)
#endif
	{
		sq_lock((void *)PVR_TA_INPUT);
		pvr_list_finish();
	}
	pvr.send_count = 0;
	for (list_pass = 0; list_pass < DC_PVR_LIST_COUNT; list_pass++)
	{
		int index, any = 0;

#ifdef HALO_DC_PROBE_AB_TR_FIRST
		/* PROBE (phase N132B): the translucent list's runs first, as the direct list reached the TA */
		list = list_pass == 0 ? DIRECT_LIST : list_pass == DIRECT_LIST ? 0 : list_pass;
#else
		list = list_pass;
#endif
#ifdef HALO_DC_PROBE_AB_TR_SQ
		if (list == DIRECT_LIST)
			continue;
#endif
		if (list == DIRECT_LIST && !AB_SCENE)
			continue;
		for (index = 0; index < pvr.segment_count; index++)
		{
			if (pvr.segments[index].list == list)
			{
#ifdef HALO_DC_LISTS_BUFFERED
				/* (phase N132B: the translucent list's lines were written to memory by the store queues: any line of them
				the operand cache holds is stale, and send_add's write back must not put it over them) */
				if (list == DIRECT_LIST)
					dcache_inval_range((uintptr_t)(pvr.buffer + pvr.segments[index].offset), pvr.segments[index].bytes);
#endif
				send_add(pvr.buffer + pvr.segments[index].offset, pvr.segments[index].bytes);
				any = 1;
			}
		}
		if (!any)
			send_add(list_ends[list], 32);
		send_add(list_ends[list] + 32, 32);
	}
	pvr.send_index = -1;
	pvr.sending = 1;
#if defined(HALO_DC_TA_DMA_CYCLE_STEAL) || defined(HALO_DC_PROBE_N162)
	if (!cs_hooked)
	{
		/* (no DMA in flight: the last chain was waited for at this scene's first draw) */
		cs_chained = asic_evt_set_handler(ASIC_EVT_PVR_DMA, cs_dma_done, NULL);
		cs_hooked = 1;
	}
#endif
	segment_send(NULL);
	/* (the scene's TA parameters by estimate, against which the TA's own
	record of them sets the budget's scale: each view's scene its own) */
	pvr.parameters_last = pvr.parameters;
	pvr.scene_open = 0;
	pvr.sky_draws = 0;
}

#if !defined(HALO_DC_TRANSPARENT_COMPOSITE) && (defined(HALO_DC_MIP_DROP) || defined(HALO_DC_MIP_DROP_AB) || defined(HALO_DC_FP_MIP_BIAS))
/* (phase N82: the mip drop's switch frees textures once nothing renders; the composite's, below, otherwise) */
int dc_pvr_idle(void)
{
	return !pvr_state.render_busy && !pvr_state.ta_busy;
}
#endif

#ifdef HALO_DC_TRANSPARENT_COMPOSITE
/* (build.py --transparent-composite) a scene of its own rendered into a
texture (dc_pvr.h), between frames: the frame's scene ended (present), the
next not begun. Its draws go to the translucent list, in the texture's
pixels; the TA's record of it is not measured against the estimate */
int dc_pvr_texture_scene_begin(const struct dc_pvr_texture *target)
{
	unsigned long parameters_last = pvr.parameters_last;

	BEFORE();
	if (pvr.scene_open || !target || !target->texels ||
		(target->format != DC_PVR_TEXELS_RGB565_SCAN && target->format != DC_PVR_TEXELS_ARGB4444_SCAN) ||
		target->width & 31 || target->height & 31 || target->width > SCREEN_WIDTH || target->height > SCREEN_HEIGHT)
	{
		return 0;
	}
	pvr.texture_target = target;
	pvr.dropping = 0;
	scene_begin();
	pvr.parameters_last = parameters_last;
	return 1;
}

/* whether the PVR is idle: no render running, none waiting in the TA (a
texture scene begun now delays no view's) */
int dc_pvr_idle(void)
{
	return !pvr_state.render_busy && !pvr_state.ta_busy;
}

void dc_pvr_texture_scene_end(void)
{
	unsigned long parameters_last = pvr.parameters_last;

	if (!pvr.texture_target)
		return;
	if (pvr.scene_open)
		scene_end(pvr.texture_target->format == DC_PVR_TEXELS_ARGB4444_SCAN ? RENDER_TEXTURE_ARGB4444 :
			RENDER_TEXTURE_RGB565);
	pvr.parameters_last = parameters_last;
	pvr.texture_target = NULL;
	pvr.after_texture = 1;
}
#endif

#ifdef HALO_DC_CAMO_REFRACTION
/* port: (build.py --camo-refraction, phase CAMO: an internal note) the refraction's draws held
back to the scene's end (camo_defer_buffer, above) */
void dc_pvr_camo_defer(int on)
{
	/* (the next translucent draw, deferred or not, sends its header again) */
	camo_deferring = on;
	pvr.header_valid[DC_PVR_LIST_TRANSLUCENT] = 0;
}

/* (scene_end) the deferred bytes into the TA's translucent list, after the rest */
static void camo_defer_send(void)
{
	if (!camo_defer_used)
		return;
	/* (written through the store queues to memory, and by the CPU: none of it stale in the cache) */
	dcache_inval_range((uintptr_t)camo_defer_buffer, (camo_defer_used + 31) & ~31UL);
	direct_copy(camo_defer_buffer, camo_defer_used);
	camo_defer_used = 0;
	pvr.header_valid[DC_PVR_LIST_TRANSLUCENT] = 0;
}

/* (dc_camo_refraction.c, nobody camouflaged for a while) the held-back draws' RAM given back */
void dc_pvr_camo_defer_free(void)
{
#ifdef HALO_DC_CAMO_RESERVE
	/* port: (phase ND, B5) the map's own: made at its start (dc_pvr_camo_reserve), given back at its end */
	return;
#endif
	if (camo_defer_used)
		return;
	free(camo_defer_buffer);
	camo_defer_buffer = NULL;
}

#ifdef HALO_DC_CAMO_RESERVE
/* port: (phase ND, B5; build.py --no-camo-reserve bisects) the deferral's 96 KB made when a map opens, while the heap
is whole, and kept to the map's end: made the first time someone cloaks (room, above) it was refused in a hosted
fight whose heap, 176-185 KB free, had no block of that size left (a strict failure; NH) */
void dc_pvr_camo_reserve(void)
{
	/* port: (phase TB) the map's own, so the tag cache's unused room where it has some (dc_tag_tail.c) */
	if (!camo_defer_buffer)
		camo_defer_buffer = dc_map_memalign(32, CAMO_DEFER_SIZE);
	printf("halo: camo: the refraction's %lu KB reserved for the map%s\n", (unsigned long)(CAMO_DEFER_SIZE / 1024),
		camo_defer_buffer ? "" : " (REFUSED)");
}

/* (the map's end) */
void dc_pvr_camo_release(void)
{
	camo_defer_used = 0;
	/* (an arena block, or the heap's: room's own if the reserve was refused) */
	dc_map_free(camo_defer_buffer);
	camo_defer_buffer = NULL;
}
#endif

/* what the camouflage's refraction needs of the open scene: the frame shown (the last finished, in video memory's
32-bit area: its offset), the TA buffer the scene fills (a texture its render reads is written again only two scenes
on, after scene_begin's wait), the scene's serial and the view's rectangle */
void dc_pvr_camo_context(struct dc_pvr_camo_context *context)
{
#ifdef HALO_DC_LISTS_BUFFERED
	/* (phase N132B: a scene filling its TA buffer began after the last render's start, which the render before it had ended
	for: the slots of this buffer's parity were free. A scene drawn ahead of the TA waits for it here, as the legacy scene did
	before its first draw: only in a frame with a cloak in it) */
	if (pvr.scene_ab && pvr.scene_open)
	{
		SQ_HELD_WAIT_BEGIN();
		pvr_wait_ready();
		SQ_HELD_WAIT_END();
	}
#endif
	context->front = pvr_state.frame_buffers[pvr_state.view_target].frame & (PVR_RAM_SIZE - 1);
	/* (KOS's ta_target flips as a render starts, which can be later than the next scene's draws: the scenes take
	the two buffers in turn, so the serial's parity) */
	context->buffer = (int)(camo_scene_serial & 1);
	context->scene = camo_scene_serial;
	context->open = pvr.scene_open;
	context->x0 = pvr.scene_x0;
	context->y0 = pvr.scene_y0;
	context->x1 = pvr.scene_x1;
	context->y1 = pvr.scene_y1;
	if (!pvr.scenes)
	{
		context->x0 = context->y0 = 0;
		context->x1 = SCREEN_WIDTH;
		context->y1 = SCREEN_HEIGHT;
	}
}
#endif

/* (cold, as scene_end and the governor: once a frame, for the image's room) */
__attribute__((cold)) void dc_pvr_present(void)
{
	BEFORE();
#ifdef HALO_DC_CAMO_REFRACTION
	{
		void dc_camo_refraction_frame(unsigned long frame); /* dc_camo_refraction.c */

		dc_camo_refraction_frame(pvr.frames);
	}
#endif
	/* (a scene per view: the last view's shows the frame, if the overlays'
	view hasn't ended it; a frame whose views drew nothing shows a pixel of
	its last) */
	pvr.dropping = 0;
	if (!pvr.scenes)
	{
		scene_begin();
		scene_end(0);
	}
	else if (pvr.scene_open)
	{
		scene_end(0);
	}
	else if (!pvr.shown)
	{
		scene_begin();
		pvr.scene_x1 = pvr.scene_x0 + 1;
		pvr.scene_y1 = pvr.scene_y0 + 1;
		scene_end(0);
	}
	{
		/* (the TA's parameters each view wanted, as validate counts them: sent
		and refused, at the console's scale) */
		int index;

		for (index = 0; index < pvr.view_count; index++)
		{
			const struct view *view = &pvr.views[index];

			governor_frame(index, (view->used + view->refused) * ta.scale / 256, STOCK_TA_BUDGET);
		}
		if (OPTIONAL_HOLD)
		{
			/* (--optional-hold: next frame's extra optional reserve, by what each view wanted past its budget
			less OPTIONAL_HOLD_NEAR, or by the world passes it had refused) */
			unsigned long near = pvr.budget_whole - OPTIONAL_HOLD_NEAR * 256 / ta.scale;

			for (index = 0; index < VIEWS; index++)
			{
				unsigned long wanted, excess = 0;

				if (index < pvr.view_count)
				{
					wanted = pvr.views[index].used + pvr.views[index].refused;
					excess = wanted > near ? wanted - near : 0;
					if (pvr.views[index].refused_world > excess)
						excess = pvr.views[index].refused_world;
				}
				optional_extra[index] = 2 * excess;
			}
		}
#if defined(HALO_DC_TA_CENSUS) || defined(HALO_DC_TA_VIEWS)
		/* (split screen: each view's TA bytes and level, with the census; build.py --ta-views N alone, on the
		shipping path: the world's refused KB too) */
#ifdef HALO_DC_TA_VIEWS
		if (pvr.view_count > 1 && pvr.frames % HALO_DC_TA_VIEWS == 0)
#else
		if (pvr.view_count > 1 && pvr.frames % HALO_DC_TA_CENSUS == 0)
#endif
		{
			char line[256];
			int length = 0;

			for (index = 0; index < pvr.view_count; index++)
			{
				const struct view *view = &pvr.views[index];

				length += snprintf(line + length, sizeof(line) - length, " %dx%d+%d+%d %lu/%lu L%d w%lu",
					view->x1 - view->x0, view->y1 - view->y0, view->x0, view->y0, view->used / 1024,
					view->refused / 1024, governors[index].level, view->refused_world / 1024);
			}
			printf("halo: PVR: views (TA parameters KB by estimate, sent/refused, level, world refused) frame %lu:%s\n",
				pvr.frames, line);
		}
#endif
		for (index = 0; index < VIEWS; index++)
			pvr.late_last[index] = index < pvr.view_count ? pvr.views[index].late : 0;
		pvr.view_count = 0;
		pvr.view = -1;
	}
#ifdef HALO_DC_PACING_HOLD
	dc_pvr_pacing_hold = !pvr.scenes;
#endif
	pvr.scenes = 0;
	pvr.shown = 0;
#ifdef HALO_DC_TA_CENSUS
	/* (one frame in HALO_DC_TA_CENSUS: its TA bytes by kind, sent/refused) */
	if (pvr.frames % HALO_DC_TA_CENSUS == 0)
	{
		static const char *const names[DC_PVR_KIND_COUNT] = {"other", "env-lightmap", "env-base", "env-detail",
			"env-reflection", "model", "model-fp", "model-env", "transparent", "device", "device-recipe", "clear", "sky"};
		char line[640];
		int length = 0, kind;

		for (kind = 0; kind < DC_PVR_KIND_COUNT; kind++)
		{
			if (!pvr.kind_bytes[kind] && !pvr.kind_refused[kind])
				continue;
			length += snprintf(line + length, sizeof(line) - length, " %s=%lu/%lu/%lu", names[kind],
				pvr.kind_bytes[kind] / 1024, pvr.kind_refused[kind] / 1024, pvr.kind_vertices[kind]);
		}
		printf("halo: TA census: frame %lu (KB sent/KB refused/vertices):%s; the TA's parameters %lu KB (est.)\n",
			pvr.frames, line, pvr.parameters / 1024);
		/* (and its heaviest shaders, sent and refused together) */
		{
			extern char const *halo_dc_tag_name_at(void const *address); /* cache_files.c's port: hunk */
			int shown;

			for (shown = 0; shown < 12; shown++)
			{
				int best = -1, index;

				for (index = 0; index < census_owner_count; index++)
					if (census_owners[index].bytes && (best < 0 || census_owners[index].bytes > census_owners[best].bytes))
						best = index;
				if (best < 0)
					break;
				printf("halo: TA census:   %4lu KB %-14s %s\n", census_owners[best].bytes / 1024,
					names[census_owners[best].kind], halo_dc_tag_name_at(census_owners[best].owner) ?
					halo_dc_tag_name_at(census_owners[best].owner) : "(a shader)");
				census_owners[best].bytes = 0;
			}
		}
		cost_tell();
	}
	census_owner_count = 0;
	cost_clear();
#endif
#ifdef HALO_DC_WL_CHECK
	wl_frame(pvr.frames);
#endif
	pvr.frames++;
}

int dc_pvr_texture_load(struct dc_pvr_texture *texture, const uint16_t *texels, unsigned long width,
	unsigned long height, int format)
{
	return dc_pvr_texture_load_ex(texture, texels, width, height, format, 0);
}

int dc_pvr_texture_load_ex(struct dc_pvr_texture *texture, const uint16_t *texels, unsigned long width,
	unsigned long height, int format, int twiddled)
{
	pvr_ptr_t memory;
	/* (a palettized texture's 4 bits a texel: given twiddled always) */
	unsigned long bytes = format == DC_PVR_TEXELS_PALETTE4 ? width * height / 2 : width * height * 2;

	dc_pvr_initialize();
	memory = pvr_mem_malloc(bytes);
	if (!memory)
		return 0;
	/* (texels already in the PVR's order: copied whole, by the store queues;
	else twiddled here, a texel at a time) */
	if (twiddled || format == DC_PVR_TEXELS_PALETTE4)
		pvr_txr_load(texels, memory, bytes);
	else
		pvr_txr_load_ex(texels, memory, width, height, PVR_TXRLOAD_16BPP);
	texture->texels = memory;
	texture->width = (unsigned short)width;
	texture->height = (unsigned short)height;
	texture->format = (unsigned char)format;
	texture->vq = texture->mipmapped = texture->palette = 0;
	texture->mip_bias = 0;
	return 1;
}

void dc_pvr_texture_reload(struct dc_pvr_texture *texture, const uint16_t *texels)
{
#ifdef HALO_DC_HUD_HALF_RATE_ANY
	dc_hud_half_texture_changed(texture->texels);
#endif
	if (texture->texels)
		pvr_txr_load(texels, texture->texels, (unsigned long)texture->width * texture->height * 2);
}

/* a texture's video memory written again from texels in rows (twiddled here, as dc_pvr_texture_load does) */
void dc_pvr_texture_reload_twiddled(struct dc_pvr_texture *texture, const uint16_t *texels)
{
#ifdef HALO_DC_HUD_HALF_RATE_ANY
	dc_hud_half_texture_changed(texture->texels);
#endif
	if (texture->texels)
		pvr_txr_load_ex(texels, texture->texels, texture->width, texture->height, PVR_TXRLOAD_16BPP);
}

#ifdef HALO_DC_GLYPH_DEFER
/* port: (phase HM, build.py --glyph-defer; MX's G6) rows [y0, y1) of a square texture's video memory written again
from texels in rows, twiddled: the texels pvr_txr_load_ex would write there, and only those. KOS's loop twiddles
every texel with two divides (a 128 by 128 texture: about 9 console ms, the text's character cache's each new
character); here a table and the 2 by 2 blocks the twiddled order keeps together (4 texels, 8 bytes: two words).
FALSE: not square, or too large for the table (the caller loads it whole) */
int dc_pvr_texture_reload_twiddled_rows(struct dc_pvr_texture *texture, const uint16_t *texels, unsigned long y0,
	unsigned long y1)
{
	static uint16_t twiddle[256];
	static int twiddle_ready;
	unsigned long width = texture->width, x, y;
	uint32_t *memory = (uint32_t *)texture->texels;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	dc_hud_half_texture_changed(texture->texels);
#endif
	if (!memory || width != texture->height || width < 2 || width > 256 || (width & (width - 1)) || y1 <= y0 ||
		y1 > width)
	{
		return 0;
	}
	if (!twiddle_ready)
	{
		unsigned long index;

		for (index = 0; index < 256; index++)
		{
			unsigned long bit, value = 0;

			for (bit = 0; bit < 8; bit++)
				value |= ((index >> bit) & 1) << (2 * bit);
			twiddle[index] = (uint16_t)value;
		}
		twiddle_ready = 1;
	}
	/* (whole 2 by 2 blocks: the rows widened to even bounds, their texels the same as the kept ones) */
	y0 &= ~1UL;
	y1 = (y1 + 1) & ~1UL;
	for (y = y0; y < y1; y += 2)
	{
		const uint16_t *row = texels + y * width, *next = row + width;
		unsigned long twiddled_y = twiddle[y];

		for (x = 0; x < width; x += 2)
		{
			/* (texel order in the block: (x, y), (x, y + 1), (x + 1, y), (x + 1, y + 1)) */
			uint32_t *block = memory + ((twiddled_y | (unsigned long)twiddle[x] << 1) >> 1);

			block[0] = (uint32_t)row[x] | (uint32_t)next[x] << 16;
			block[1] = (uint32_t)row[x + 1] | (uint32_t)next[x + 1] << 16;
		}
	}
	return 1;
}
#endif

#ifdef HALO_DC_GLYPH_DEFER_CHECK
/* (the check: texels twiddled whole into main memory, as dc_pvr_texture_reload_twiddled writes them) */
void dc_pvr_twiddle_into(const uint16_t *texels, uint16_t *out, unsigned long width, unsigned long height)
{
	pvr_txr_load_ex(texels, out, width, height, PVR_TXRLOAD_16BPP);
}
#endif

void dc_pvr_texture_free(struct dc_pvr_texture *texture)
{
#ifdef HALO_DC_HUD_HALF_RATE_ANY
	dc_hud_half_texture_changed(texture->texels);
#endif
	if (texture->texels)
		pvr_mem_free(texture->texels);
	texture->texels = NULL;
}

unsigned long dc_pvr_texture_memory_available(void)
{
	dc_pvr_initialize();
#ifdef HALO_DC_MENU_TA_ROOM
	/* (and the menu's TA room while it is in: dc_pvr_room_malloc) */
	return (unsigned long)pvr_mem_available() + room_available();
#else
	return (unsigned long)pvr_mem_available();
#endif
}

/* the game's texture cache (physical_memory_map.c): video memory that the
CPU writes the Xbox texels into, in words (dc_posix.c pread), and the
renderer reads them from */
void *halo_dc_video_memory_allocate(unsigned long size)
{
	void *memory;

	dc_pvr_initialize();
	memory = pvr_mem_malloc(size);
	printf("halo: PVR: %lu KB of video memory for the texture cache%s; %lu KB left\n", size / 1024,
		memory ? "" : " refused", (unsigned long)pvr_mem_available() / 1024);
	return memory;
}

void halo_dc_video_memory_free(void *memory)
{
	pvr_mem_free(memory);
}

int halo_dc_video_memory_contains(const void *address)
{
	uintptr_t value = (uintptr_t)address & 0x1fffffff;

	return value >= 0x04000000 && value < 0x06000000;
}

unsigned long dc_pvr_render_worst_us(void)
{
	return ta.render_worst_us;
}

void dc_pvr_ta_worst(unsigned long *parameters_kb, unsigned long *estimate_kb, unsigned long *pointers_kb,
	unsigned long *dropped, unsigned long *events, unsigned long *scale_percent)
{
	*dropped = ta.dropped;
	/* (the TA's other error events, apart: the object pointer buffer out of
	memory, an input error, its input FIFO overflowed) */
	events[0] = ta.errors[3];
	events[1] = ta.errors[4];
	events[2] = ta.errors[5];
	*scale_percent = ta.scale * 100 / 256;
	*parameters_kb = ta.parameters_worst / 1024;
	*estimate_kb = ta.estimate_worst / 1024;
	*pointers_kb = ta.pointers_worst / 1024;
}

unsigned long dc_pvr_frames(void)
{
	return pvr.frames;
}

#ifdef HALO_DC_PRESENT_HIDE_CHECK
/* CHECK (build.py --present-hide-check, render.c): the scene begun, its first draw made */
int dc_pvr_scene_begun(void)
{
	return pvr.scene_open;
}
#endif

#if defined(HALO_DC_EFFECTS_CENSUS) || defined(HALO_DC_ITEM_CENSUS)
/* the scene's TA parameters sent so far, by estimate (dc_effects_census.c) */
unsigned long dc_pvr_parameters_sent(void)
{
	return pvr.parameters;
}
#endif

#ifdef HALO_DC_TRANSPARENT_EMPTY_CHECK
/* (--transparent-empty-check: the TA parameters every send has asked for
so far, refused or not: a draw that sent nothing leaves it as it was) */
unsigned long dc_pvr_parameters_tried(void)
{
	return pvr.parameters + pvr.parameters_refused;
}
#endif

#ifdef HALO_DC_ITEM_CENSUS
/* the view being drawn (dc_item_census.c) */
int dc_pvr_census_view(void)
{
	return pvr.view;
}
#endif

#if !PROBING
/* port: (phase N27, K1's fused body) strips of staged vertices: each strip
as dc_pvr_strips sends a pass's one run, in one store-queue lock (taken as
dc_pvr_strips takes it), each strip validated and its state's sky depth
taken as dc_pvr_strips does a pass's */
static inline __attribute__((always_inline)) void staged_write(word_t *d, const word_t *s, uint32_t flags,
	const int sky)
{
	d[0] = flags;
	d[1] = s[0];
	d[2] = s[1];
	d[3] = sky ? *(const word_t *)&pvr.sky_depth : s[2];
	d[4] = s[4];
	d[5] = s[5];
	d[6] = s[6];
	d[7] = s[7];
	sq_flush(d);
}

static inline __attribute__((always_inline)) void staged_run(const word_t *block, const uint16_t *indices,
	unsigned long count, const int sky)
{
	uintptr_t target = pvr_dr_addr;
	const uintptr_t inc = DR_INC, xr = DR_XOR;
	unsigned long k;

	for (k = 0; k + 1 < count; k++)
	{
		target = DR_NEXT(target, inc, xr);
		staged_write((word_t *)target, block + indices[k] * 8, PVR_CMD_VERTEX, sky);
	}
	target = DR_NEXT(target, inc, xr);
	staged_write((word_t *)target, block + indices[count - 1] * 8, PVR_CMD_VERTEX_EOL, sky);
	pvr_dr_addr = target;
}

#ifdef HALO_DC_PROBE_OL
/* PROBE (build.py --probe-define HALO_DC_PROBE_OL, phase OL): dc_pvr_staged_strips's pieces, Flycast us: before (BEFORE(), the
deferred floor batch, and each strip's head), scene_begin, validate, lock, run, end */
unsigned long long dc_pvr_ol_us[6];
#define OL_T(i) (ol_t1 = dc_bench_now(), dc_pvr_ol_us[i] += ol_t1 - ol_t0, ol_t0 = ol_t1)
#else
#define OL_T(i) ((void)0)
#endif
int dc_pvr_staged_strips(const struct dc_pvr_staged_strip *strips, unsigned long strip_count)
{
	unsigned long index;
	int locked = 0;
#ifdef HALO_DC_PROBE_OL
	unsigned long long ol_t0 = dc_bench_now(), ol_t1;
#endif

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	if (HHA_TAPPING && dc_hud_half_tap_other())
		return 1;
#endif
	BEFORE();
	OL_T(0);
	SENDER_COUNT(8);
	for (index = 0; index < strip_count; index++)
	{
		const struct dc_pvr_staged_strip *strip = &strips[index];
		struct dc_pvr_state copy;
		const struct dc_pvr_state *state = sky_state(strip->state, &copy);
		int sky = state != strip->state, header;
		unsigned long total = strip->count, bytes = total * sizeof(pvr_vertex_t);

		if (total < 3 || pvr.dropping)
			continue;
		/* (the translucent list's alone: another list's state would go to
		the direct list with its blend; skipped, not sent another way, as the
		strips before it are sent; N18's review) */
		if (state->list != DIRECT_LIST)
		{
			static unsigned long refused;

			if (!refused++)
				printf("halo: PVR: a staged strip of list %d refused (the translucent list's only), from %p\n",
					state->list, __builtin_return_address(0));
			continue;
		}
#ifdef HALO_DC_VERTEX_AUDIT
		dc_audit_ta_vertices += total;
#endif
		OL_T(0);
		scene_begin();
		OL_T(1);
#ifdef HALO_DC_VALIDATE_PVR
		{
			unsigned long k;

			for (k = 0; k < total; k++)
			{
				const float *v = (const float *)strip->vertices + strip->indices[k] * 8;

				if (!vertex_valid(v[0], v[1], v[2], __builtin_return_address(0)))
					break;
			}
			if (k < total)
				continue;
		}
#endif
		header = header_needed(state);
		if (!validate(state, total, bytes + (header ? sizeof(pvr_poly_hdr_t) : 0),
			strip_parameters(parameter_vertex(state), total), __builtin_return_address(0)))
		{
			OL_T(2);
			continue;
		}
		OL_T(2);
		if (!locked)
		{
			direct_begin();
			locked = 1;
		}
		OL_T(3);
#if defined(HALO_DC_FP_GROUP_CHECK) || defined(HALO_DC_GLASS_SHORT_CHECK) || defined(HALO_DC_SENDER_DIGEST) || defined(HALO_DC_STATIC_MERGE_CHECK)
		/* (S1's grouped draw's check, and GL's and GW's (a model group's meshlets): the strip's state and its vertices'
		words as staged_write sends them) */
		if (dc_pvr_digest_on)
		{
			uint32_t tag = 0x7c000000u | (uint32_t)state->list | (header ? 0x100u : 0u) | (uint32_t)sky << 9;
			unsigned long k;

			digest_words(&tag, 4);
			digest_words(state, sizeof(*state));
			for (k = 0; k < total; k++)
			{
				const word_t *v = (const word_t *)strip->vertices + strip->indices[k] * 8;

				digest_words(v, 3 * sizeof(word_t));
				digest_words(v + 4, 4 * sizeof(word_t));
			}
		}
#endif
		if (header)
			direct_header(state);
		if (sky)
			staged_run((const word_t *)strip->vertices, strip->indices, total, 1);
		else
			staged_run((const word_t *)strip->vertices, strip->indices, total, 0);
		pvr.used[DIRECT_LIST] += bytes;
		OL_T(4);
	}
	if (locked)
		direct_end();
	OL_T(5);
	return 1;
}
#endif

#if !PROBING
/* port: (phase N27 step 6) dc_pvr_triangles_interleaved's, from staged
vertices by corner: each pass validated and its header made once a call, a
header before each triangle's pass (one pass alone, once), the sky's depth
as there; a call with a state of another list, or too many passes, is
refused and said once (the caller sends no other way) */
void dc_pvr_staged_triangles_interleaved(const struct dc_pvr_state *states, int pass_count, const unsigned char *drawn,
	const void *const *blocks, const uint16_t *corners, unsigned long count)
{
	pvr_poly_hdr_t headers[DC_PVR_MAXIMUM_INTERLEAVED];
	struct dc_pvr_state sky_states[DC_PVR_MAXIMUM_INTERLEAVED];
	float sky_depths[DC_PVR_MAXIMUM_INTERLEAVED];
	const struct dc_pvr_state *last_state = NULL;
	unsigned long triangle, vertex;
	int pass, passes = 0, last = -1;

#ifdef HALO_DC_HUD_HALF_RATE_ANY
	if (HHA_TAPPING && dc_hud_half_tap_other())
		return;
#endif
	BEFORE();
	SENDER_COUNT(9);
#ifdef HALO_DC_SENDER_DIGEST
	if (dc_pvr_digest_on)
	{
		int p;

		SENDER_DIGEST(0x79000000u | (uint32_t)pass_count, drawn, (unsigned long)pass_count);
		SENDER_DIGEST(0x79100000u, corners, count * sizeof(*corners));
		for (p = 0; p < pass_count; p++)
		{
			if (drawn[p])
				SENDER_DIGEST(0x79200000u | (uint32_t)p, &states[p], sizeof(states[p]));
		}
	}
#endif
	if (!count || pvr.dropping)
		return;
	for (pass = 0; pass < pass_count; pass++)
		passes += drawn[pass] != 0;
	if (!passes)
		return;
	scene_begin();
	for (pass = 0; pass < pass_count; pass++)
	{
		if (pass_count > DC_PVR_MAXIMUM_INTERLEAVED || (drawn[pass] && states[pass].list != DIRECT_LIST))
		{
			static unsigned long refused;

			if (!refused++)
				printf("halo: PVR: staged interleaved triangles refused (%d passes, list %d), from %p\n", pass_count,
					states[pass].list, __builtin_return_address(0));
			return;
		}
	}
#ifdef HALO_DC_VERTEX_AUDIT
	dc_audit_ta_vertices += count * (unsigned long)passes;
#endif
	for (pass = 0; pass < pass_count; pass++)
	{
		const struct dc_pvr_state *state;

		if (!drawn[pass])
			continue;
		state = sky_state(&states[pass], &sky_states[pass]);
		sky_depths[pass] = pvr.sky_depth;
		if (!validate(state, count, count * sizeof(pvr_vertex_t) + (count / 3) * sizeof(pvr_poly_hdr_t),
			(count / 3) * strip_parameters(parameter_vertex(state), 3), __builtin_return_address(0)))
		{
			return;
		}
		header_compile(state, &headers[pass]);
		if (pass == last_pass_drawn(drawn, pass_count))
			last_state = state;
	}
#ifdef HALO_DC_LISTS_BUFFERED
	if (pvr.scene_ab &&
		!ab_fits((count / 3) * (unsigned long)passes * (sizeof(pvr_poly_hdr_t) + 3 * sizeof(pvr_vertex_t))))
		return;
#endif
	direct_begin();
	for (triangle = 0; triangle + 2 < count; triangle += 3)
	{
		for (pass = 0; pass < pass_count; pass++)
		{
			const word_t *from;
			word_t *d;
			int word;

			if (!drawn[pass])
				continue;
			if (passes > 1 || last != pass)
			{
				from = (const word_t *)&headers[pass];
				d = (word_t *)pvr_dr_target();
				for (word = 0; word < 8; word++)
					d[word] = from[word];
				pvr_dr_commit(d);
				pvr.used[DIRECT_LIST] += sizeof(pvr_poly_hdr_t);
				last = pass;
			}
			for (vertex = 0; vertex < 3; vertex++)
			{
				const word_t *source = (const word_t *)blocks[pass] + corners[triangle + vertex] * 8;

				d = (word_t *)pvr_dr_target();
				d[0] = vertex == 2 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
				d[1] = source[0];
				d[2] = source[1];
				d[3] = pvr.sky ? *(const word_t *)&sky_depths[pass] : source[2];
				d[4] = source[4];
				d[5] = source[5];
				d[6] = source[6];
				d[7] = source[7];
				pvr_dr_commit(d);
			}
			pvr.used[DIRECT_LIST] += 3 * sizeof(pvr_vertex_t);
		}
	}
	direct_end();
	/* (the list's last header: the last pass's) */
	header_sent(last_state);
}
#endif
