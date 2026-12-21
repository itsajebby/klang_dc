/*
DC_PVR.H

The Dreamcast's PowerVR, as the Direct3D device (dc_xbox_pvr.c) draws with
it (dc_pvr.c). The device turns the Xbox's state and vertex programs into
screen-space triangles and a polygon state; this side turns those into
the PVR's polygon headers and vertex lists, and keeps textures in its video
memory. Plain C types only: KOS's headers and the XDK's stand-ins are never
included together.
*/

#ifndef __HALO_DC_PVR_H
#define __HALO_DC_PVR_H

#include <stdint.h>

/* the PVR's lists: drawn opaque first, then punch-through (alpha tested),
then translucent (blended), whatever order the draws came in */
enum
{
	DC_PVR_LIST_OPAQUE,
	DC_PVR_LIST_PUNCH_THROUGH,
	DC_PVR_LIST_TRANSLUCENT,
	DC_PVR_LIST_COUNT
};

/* blend factors, as the PVR has them (pvr_blend_mode_t); "other" is the
destination's color for a source factor and the source's for a destination
factor */
enum
{
	DC_PVR_BLEND_ZERO,
	DC_PVR_BLEND_ONE,
	DC_PVR_BLEND_OTHER_COLOR,
	DC_PVR_BLEND_INVERSE_OTHER_COLOR,
	DC_PVR_BLEND_SOURCE_ALPHA,
	DC_PVR_BLEND_INVERSE_SOURCE_ALPHA,
	DC_PVR_BLEND_DESTINATION_ALPHA,
	DC_PVR_BLEND_INVERSE_DESTINATION_ALPHA,
};

/* depth comparisons of the vertices' z, which is 1/w: nearer is larger
(pvr_depthcmp_mode_t) */
enum
{
	DC_PVR_DEPTH_NEVER,
	DC_PVR_DEPTH_LESS,
	DC_PVR_DEPTH_EQUAL,
	DC_PVR_DEPTH_LESS_EQUAL,
	DC_PVR_DEPTH_GREATER,
	DC_PVR_DEPTH_NOT_EQUAL,
	DC_PVR_DEPTH_GREATER_EQUAL,
	DC_PVR_DEPTH_ALWAYS,
};

/* culling, of the triangles' winding on the screen (pvr_cull_mode_t) */
enum
{
	DC_PVR_CULL_NONE,
	DC_PVR_CULL_SMALL,
	DC_PVR_CULL_COUNTER_CLOCKWISE,
	DC_PVR_CULL_CLOCKWISE,
};

/* texel formats (XGPU_DC_TEXELS_*, dc_xgpu.h) */
enum
{
	DC_PVR_TEXELS_ARGB1555,
	DC_PVR_TEXELS_RGB565,
	DC_PVR_TEXELS_ARGB4444,
	/* 4 bits a texel, an index into a bank of 16 of the palette's entries
	(dc_pvr_palette): the native HUD's atlas (dc_native_hud.c) */
	DC_PVR_TEXELS_PALETTE4,
	/* 8 bits a texel, an index into a bank of 256 (dc_pvr_palette32): a
	self-illumination's plasma (dc_xbox_native.c, --self-illumination-plasma) */
	DC_PVR_TEXELS_PALETTE8,
	/* in rows, not twiddled, unmipmapped: a texture scene's
	(dc_pvr_texture_scene_begin; --transparent-composite) */
	DC_PVR_TEXELS_RGB565_SCAN,
	DC_PVR_TEXELS_ARGB4444_SCAN,
};

struct dc_pvr_texture
{
	/* in video memory, NULL for none: the address the PVR is given (a VQ
	texture's codebook can start before its memory, dc_dcmap.h) */
	void *texels;
	unsigned short width, height;
	unsigned char format;
	/* twiddled always; VQ-compressed, and with the whole mipmap chain (the
	map converter's textures, dc_dcmap.h), or neither */
	unsigned char vq;
	/* (the flag and the bias share a byte: the struct, and every state that holds one, keeps its size) */
	unsigned char mipmapped : 1;
	/* a mipmapped texture's D-adjust (the TSP's mipmap bias, PVR_MIPBIAS_*: 1 is 0.25, 4 is 1.00, the PVR's own):
	0 is the normal 1.00. Smaller picks a larger level at a given distance. Phase MB (build.py --fp-mip-bias): the
	small detail bitmaps a first-person draw binds, in dc_xbox_pvr.c */
	unsigned char mip_bias : 4;
	/* a DC_PVR_TEXELS_PALETTE4 texture's bank of the palette (0-63), a
	DC_PVR_TEXELS_PALETTE8 one's (0-3) */
	unsigned char palette;
};

struct dc_pvr_state
{
	unsigned char list;
	unsigned char source_blend, destination_blend;
	unsigned char depth_compare;
	unsigned char depth_write;
	unsigned char cull;
	/* the color is the texture's times the vertex color, plus the offset
	color when there is one; the texture's alpha is used, or ignored (1) */
	unsigned char offset_color;
	unsigned char texture_alpha;
	unsigned char bilinear;
	unsigned char clamp_u, clamp_v;
	unsigned char mirror_u, mirror_v;
	struct dc_pvr_texture texture;
	/* the accumulation buffers (the TSP's SRC_SELECT and DST_SELECT): the
	blend's source is the secondary buffer's color in place of the
	polygon's; the destination read and written is the secondary buffer.
	For the material recipes (dc_materials.h); 0 for both is the usual */
	unsigned char source_secondary, destination_secondary;
#ifdef HALO_DC_PVR_TABLE_FOG
	/* port: (phase N111, build.py --pvr-table-fog) DC_PVR_FOG_TABLE: the TSP's
	table fog (dc_pvr_table_fog's table and colour); anything else none (in the
	struct's tail padding: its size is kept) */
	unsigned char fog;
#endif
};

#ifdef HALO_DC_PVR_TABLE_FOG
#define DC_PVR_FOG_TABLE 0x5a
#ifdef HALO_DC_FAR_VERTEX_LIGHT
/* (phase P1K) the TSP's vertex fog: the offset colour's alpha toward the fog's
own colour (dc_pvr_table_fog stages it beside the table's) */
#define DC_PVR_FOG_VERTEX 0x5b
/* the lit emission's fog table (dc_fk_emit's DC_FK_LIT offsets: biased, indexed
by 1/w's float bits >> 16), the table's fog's densities; its contents are the
last table's, so a pass reads it only where the table is claimed (and with no
fog, its offset colour not drawn) */
const uint8_t *dc_pvr_lit_fog(void);
#endif
/* the fog table for linear fog in w (minimum to maximum, times density) and its
colour (0-1 a channel): 1, the PVR's registers hold it (loaded now if this is
the frame's first view, or none is loaded); 0, they hold another view's fog */
int dc_pvr_table_fog(float minimum, float maximum, float density, float red, float green, float blue);
#endif

/* a vertex on the screen: x and y in pixels, z is 1/w (larger nearer) */
struct dc_pvr_vertex
{
	float x, y, z;
	float u, v;
	uint32_t argb, offset_argb;
};

/* the PVR, and the buffer in main memory its opaque and punch-through lists
are kept in until the frame is sent */
void dc_pvr_initialize(void);

/* the color the frame is cleared to, where nothing is drawn */
void dc_pvr_background(uint32_t argb);
void dc_pvr_view_clear(unsigned long argb);
void dc_pvr_view_fade(unsigned long alpha); /* (phase DV's DV-B: a black quad over the view, alpha 0-255) */
/* the game is drawing its sky (render_sky), or has finished: its draws keep
their order in depth at the far plane, under the scene (dc_pvr.c) */
void dc_pvr_sky(int drawing);
/* the view being drawn, its rectangle in pixels (the device's viewport on
the back buffer): a view smaller than the screen (split screen) is a scene
of its own, drawn only in its rectangle, with its own governor; the
overlays after the views are dropped (dc_pvr.c, views) */
void dc_pvr_view(int x0, int y0, int x1, int y1);
#ifdef HALO_DC_MENU_SUPERSAMPLE
/* port: phase MF (build.py --menu-supersample): the main menu (ui.map) rendered 1280 pixels wide and halved by the
PVR's horizontal scaler on its way to the 640-wide frame (its FSAA). dc_pvr_x_scale is 2 while it is on: what the
TA is sent is in its 1280-wide pixels (the screen's constants c[-38] and c[-37], the clears), what the game and the
views see stays 640 wide */
extern int dc_pvr_x_scale;
#else
#define dc_pvr_x_scale 1
#endif
#if defined(HALO_DC_MENU_SUPERSAMPLE) || defined(HALO_DC_MENU_TA_ROOM)
/* port: phase MF: the PVR laid out for the main menu (on: ui.map's open) or as KOS lays it out (any other map's), at
once when no scene is open, else from the next frame (dc_xbox_pvr.c) */
void dc_pvr_menu_layout(int on);
#endif
#ifdef HALO_DC_MENU_TA_ROOM
/* port: phase MF2 (build.py --menu-ta-room): video memory the menu's smaller TA vertex buffers give back, for the
map's textures (dc_dcmap.c) while the menu's layout is in. dc_pvr_room_malloc is NULL when it is not in or size
doesn't fit; dc_pvr_room_free is 0 for memory not in the room (KOS's, freed with pvr_mem_free) */
void *dc_pvr_room_malloc(unsigned long size);
int dc_pvr_room_free(void *memory);
int dc_pvr_room_fits(unsigned long size);
#endif
/* the punch-through list's alpha reference (0-255): one for the frame */
void dc_pvr_alpha_reference(unsigned long reference);

/* what a draw is, for the TA census (build.py --ta-census): each path that
sends to the PVR names its kind before it sends; the sky's are counted as
the sky's */
enum
{
	DC_PVR_KIND_OTHER,
	DC_PVR_KIND_ENVIRONMENT_LIGHTMAP,
	DC_PVR_KIND_ENVIRONMENT_BASE,
	DC_PVR_KIND_ENVIRONMENT_DETAIL,
	DC_PVR_KIND_ENVIRONMENT_REFLECTION,
	DC_PVR_KIND_MODEL,
	DC_PVR_KIND_MODEL_FIRST_PERSON,
	DC_PVR_KIND_MODEL_ENVIRONMENT,
	DC_PVR_KIND_TRANSPARENT,
	DC_PVR_KIND_DEVICE,
	DC_PVR_KIND_DEVICE_RECIPE,
	DC_PVR_KIND_CLEAR,
	DC_PVR_KIND_SKY,
	DC_PVR_KIND_COUNT
};
extern int dc_pvr_kind;
/* (build.py --cull-tiny) the strips drawn next are small on the screen: their
triangles under CULL_TINY_AREA and their stitches not sent (dc_pvr_strips).
Set by the draws that can tell, around their strips; 0 otherwise */
extern int dc_pvr_cull_tiny_hint;
/* the frame budget governor's level: 0 draws as the Xbox does (dc_pvr.c) */
int dc_pvr_budget_level(void);
/* the TA's own record, in KB: the worst frame's parameters in its vertex
buffer, as the console's TA counted them and as validate estimated the
same frame, the worst object pointer overflow (0 in Flycast, which keeps
none); the frames not rendered for the TA's parameters' overflow, its
other error events, apart (events[0] the object pointer buffer out of
memory, [1] an input error, [2] its input FIFO overflowed: counted, the
frame rendered), and the budget's scale of the estimate, in percent */
void dc_pvr_ta_worst(unsigned long *parameters_kb, unsigned long *estimate_kb, unsigned long *pointers_kb,
	unsigned long *dropped, unsigned long *events, unsigned long *scale_percent);
/* the longest render of the PVR yet, in microseconds (KOS's statistics) */
unsigned long dc_pvr_render_worst_us(void);
/* the TA census's interval in frames, 0 without it (build.py --ta-census) */
int dc_pvr_census_interval(void);
/* and whose (a shader's tag data: the census names it), or NULL */
extern void const *dc_pvr_owner;

/* triangles (count vertices, a multiple of 3) in the state's list */
void dc_pvr_triangles(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices, unsigned long count);
/* the passes of a recipe that builds a pixel's color in turn: triangle by
triangle, each one's passes (those drawn[pass]) before the next's; each
pass's count vertices (a list of triangles) at pass_vertices[pass] */
#define DC_PVR_MAXIMUM_INTERLEAVED 12
void dc_pvr_triangles_interleaved(const struct dc_pvr_state *states, int pass_count, const unsigned char *drawn,
	struct dc_pvr_vertex *const *pass_vertices, unsigned long count);

/* Strips of a native path's transformed vertices (dc_native.h): each run
of indices, indices[first..first + count), into vertices (in front of the
near plane where a run uses them), as one TA strip in the state's list,
with the attributes' uvs and colors (as dc_native_strip_emit makes them). A
run begun on an odd index, an odd triangle of its strip, is sent with its
first index twice, to be wound as the strip winds it. FALSE: the list is
full */
struct dc_native_vertex;
struct dc_native_strip_attributes;
struct dc_pvr_run
{
	unsigned long first, count;
};
int dc_pvr_strips(const struct dc_pvr_state *state, const struct dc_native_vertex *vertices, const uint16_t *indices,
	const struct dc_pvr_run *runs, unsigned long run_count, const struct dc_native_strip_attributes *attributes);

/* (phase N27, K1's fused body) strips whose TA vertices a kernel has made
already: each strip its pass's state (the translucent list's) and its
indices (count, 3 or more, its first an even one of its strip) into a block
of 32-byte staged vertices (x, y, z as dc_native_vertex's first three
words, a word not read, then u, v, argb, offset_argb), sent in order in one
store-queue lock: each strip validated as dc_pvr_strips validates a pass, a
header before a strip whose state is not the list's last, the sky's depth
as dc_pvr_strips puts it. Not in a probe's build (HALO_DC_PROBE_X). FALSE:
the list is full (never: the translucent list has no buffer) */
struct dc_pvr_staged_strip
{
	const struct dc_pvr_state *state;
	const void *vertices;
	const uint16_t *indices;
	unsigned long count;
};
int dc_pvr_staged_strips(const struct dc_pvr_staged_strip *strips, unsigned long strip_count);
/* (phase N27 step 6) dc_pvr_triangles_interleaved's, each pass's vertices
read from its block of staged vertices (as dc_pvr_staged_strips') by
corners: count corners (3 a triangle), the same for every pass. The
translucent list's states only, at most DC_PVR_MAXIMUM_INTERLEAVED passes;
not in a probe's build (HALO_DC_PROBE_X) */
void dc_pvr_staged_triangles_interleaved(const struct dc_pvr_state *states, int pass_count, const unsigned char *drawn,
	const void *const *blocks, const uint16_t *corners, unsigned long count);

/* The same for the floor kernels' runs (phase N14a, dc_floor_kernel.h):
each pass's TA vertices written by dc_fk_emit from the meshlet's staging
records, every vertex in front of the near plane. Not the sky's, nor a
probe's build (HALO_DC_PROBE_X). FALSE: the list is full */
struct dc_fk_emit;
int dc_pvr_floor_strips(const struct dc_pvr_state *state, struct dc_fk_emit *emit);
#if defined(HALO_DC_CROSSINGS_KERNEL) || defined(HALO_DC_CROSSINGS_KERNEL_AB)
/* (phase NC2, build.py --crossings-kernel) the same, then the pass's kept
crossings by dc_fk_crossings_emit (vertex_count TA vertices, each triangle
its own strip) after the runs, in the same list, as dc_pvr_triangles would
send them after dc_pvr_floor_strips: one header, budget and room for both.
0: the list full. Only where dc_pvr_crossings_mergeable(state) */
#define HALO_DC_CROSSINGS_KERNEL_SEND 1
struct dc_fk_crossings;
int dc_pvr_crossings_mergeable(const struct dc_pvr_state *state);
int dc_pvr_floor_strips_crossings(const struct dc_pvr_state *state, struct dc_fk_emit *emit,
	struct dc_fk_crossings *crossings, unsigned long vertex_count);
#endif
/* (N59's find, --pair-emit) a meshlet's lightmap pass (memory_state, a
buffered list) and base pass (ta_state, the direct list) in one loop
(dc_fk_emit_pair_*), each pass's budget, room and header as
dc_pvr_floor_strips gives them, in its order; memory_kind and ta_kind each
pass's kind (dc_pvr_kind). 1: sent (or refused, as dc_pvr_floor_strips
would); 0: the buffer is full; -1: not two such lists (the caller sends
them one by one) */
struct dc_fk_emit_pair;
int dc_pvr_floor_strips_pair(const struct dc_pvr_state *memory_state, int memory_kind,
	const struct dc_pvr_state *ta_state, int ta_kind, struct dc_fk_emit_pair *pair);
/* N67's P2 (build.py --pvr-pass-group): the same as dc_pvr_floor_strips(state, &emits[0]), then &emits[1] ...,
in order, each with dc_pvr_kind = kind; the PVR's checks made once for the group when it is the common case (one
state, a buffer list, the budget and room for the sum). 0: the list is full. emits is an array of count (2 to 16) */
int dc_pvr_floor_pass_group(const struct dc_pvr_state *state, int kind, struct dc_fk_emit *emits, unsigned long count);
/* (build.py --model-routine, phase M) dc_pvr_floor_strips(state, emit) with
measure the emit's runs' (dc_pvr_fk_runs_measure), its common case made in
few lines: the same TA words and counters. 0: the list is full */
struct dc_pvr_runs_measure;
int dc_pvr_floor_pass_quick(const struct dc_pvr_state *state, struct dc_fk_emit *emit,
	const struct dc_pvr_runs_measure *measure);
/* (its run, once a draw) a draw's meshlets' passes of one state to a
buffered list as one: the header and the store queues at the first, the
list's bookkeeping at dc_pvr_floor_pass_run_end, which must come before any
other draw reaches the lists (and at the draw's end). The same bytes. 0: the
list is full */
struct dc_pvr_pass_run
{
	int open, list;
	uint8_t *start;
	unsigned long bytes, header;
	uintptr_t sq;
};
int dc_pvr_floor_pass_run(struct dc_pvr_pass_run *run, const struct dc_pvr_state *state, struct dc_fk_emit *emit,
	const struct dc_pvr_runs_measure *measure);
void dc_pvr_floor_pass_run_end(struct dc_pvr_pass_run *run);
/* run, once, before the next draw reaches the lists (the floor kernels'
batch; NULL: nothing waits) */
extern void (*dc_pvr_before)(void);
/* (S1's grouped draw, --fp-group: the first person's screen pieces waiting, run before the batch above; NULL: none) */
extern void (*dc_pvr_before_first)(void);
#ifdef HALO_DC_SQ_HOLD
/* the store queues held across a floor batch's run (build.py --sq-hold);
a hold within a hold is the outer's */
void dc_pvr_sq_hold(void);
void dc_pvr_sq_release(void);
#endif

/* port: (phase N18, build.py --setup-at-load) a state compiled for the
frame: its PVR header made once, the state kept where the returned pointer
points until the frame ends. A draw takes its passes' states from here once
and gives them to dc_pvr_strips for every meshlet: a pass then knows its
header is current by the pointer, not a compare, and sends it ready made.
The state itself when the frame's table is full (or the switch off) */
const struct dc_pvr_state *dc_pvr_state_compiled(const struct dc_pvr_state *state);
/* (phase N18) a meshlet's runs measured once for all its passes: while
dc_pvr_measured points at a measure, dc_pvr_strips given the same runs (the
same array and count) takes their TA vertices and parameters from it, not
from each run again. The caller points it at the meshlet's measure after
its runs are made and clears it (NULL) when its passes are sent */
struct dc_pvr_runs_measure
{
	const void *runs;
	unsigned long run_count;
	unsigned long total, fixed, per_vertex;
};
void dc_pvr_runs_measure(struct dc_pvr_runs_measure *measure, const struct dc_pvr_run *runs, unsigned long run_count);
/* (the same for the floor kernels' runs, dc_pvr_floor_strips') */
struct dc_fk_run;
void dc_pvr_fk_runs_measure(struct dc_pvr_runs_measure *measure, const struct dc_fk_run *runs, unsigned long run_count);
extern const struct dc_pvr_runs_measure *dc_pvr_measured;

/* The 2D path: quads on the screen in the translucent list, each four
vertices in the order of its corners round it (x0 y0, x1 y0, x1 y1, x0 y1),
sent as a strip of its own (the native HUD, dc_native_hud.c) */
void dc_pvr_quads(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices, unsigned long quad_count);
/* The 2D path's batch: run_count runs of quads (quad_counts[run] each, in
order in vertices), each run drawn in its own state, in one write (the
native HUD's flush, build.py --hud-batch) */
void dc_pvr_quad_runs(const struct dc_pvr_state *states, const unsigned short *quad_counts, unsigned long run_count,
	const struct dc_pvr_vertex *vertices);
/* count ARGB4444 entries of the palette from entry first (a bank is 16):
the native HUD's, in its first banks. With --self-illumination-plasma the
palette is ARGB8888 and they are widened (each 4 bits x 17, the colours the
PVR made of them) */
void dc_pvr_palette(unsigned long first, const uint16_t *entries, unsigned long count);
/* (--self-illumination-plasma) count ARGB8888 entries from entry first */
void dc_pvr_palette32(unsigned long first, const uint32_t *entries, unsigned long count);

/* the frame drawn and shown at the next vertical blank; the next frame
starts with the next draw */
void dc_pvr_present(void);
#ifdef HALO_DC_TRANSPARENT_COMPOSITE
/* (build.py --transparent-composite) a scene rendered into a texture, not
shown: begun only between frames (after dc_pvr_present, before the next
frame's first draw), into target (a DC_PVR_TEXELS_RGB565_SCAN or
_ARGB4444_SCAN texture, its sides multiples of 32 within the screen's), its
draws in the texture's pixels, then ended; the next frame's scenes, which
render after it, may read the texture. 0: not begun (a scene is open) */
int dc_pvr_texture_scene_begin(const struct dc_pvr_texture *target);
void dc_pvr_texture_scene_end(void);
/* no render running or waiting: a texture scene begun now delays nothing */
int dc_pvr_idle(void);
/* called once a frame as its first view is set, no scene open: where its
texture scenes are made */
extern void (*dc_pvr_frame_textures)(void);
#endif
/* the last frame's lists sent (the present's DMA, which runs on into the
next frame): before another use of the PVR's DMA */
void dc_pvr_dma_wait(void);

/* a texture's texels (width x height in rows, format) into video memory:
FALSE when there is no room */
int dc_pvr_texture_load(struct dc_pvr_texture *texture, const uint16_t *texels, unsigned long width,
	unsigned long height, int format);
/* the same with twiddled set: texels already in the PVR's twiddled order (as
pvr_txr_load_ex would put them), copied whole */
int dc_pvr_texture_load_ex(struct dc_pvr_texture *texture, const uint16_t *texels, unsigned long width,
	unsigned long height, int format, int twiddled);
void dc_pvr_texture_free(struct dc_pvr_texture *texture);
/* a loaded texture's texels replaced in place (twiddled, its own size and
format): no allocation */
void dc_pvr_texture_reload(struct dc_pvr_texture *texture, const uint16_t *texels);
void dc_pvr_texture_reload_twiddled(struct dc_pvr_texture *texture, const uint16_t *texels);
#ifdef HALO_DC_GLYPH_DEFER
int dc_pvr_texture_reload_twiddled_rows(struct dc_pvr_texture *texture, const uint16_t *texels, unsigned long y0,
	unsigned long y1);
#endif
#ifdef HALO_DC_GLYPH_DEFER_CHECK
void dc_pvr_twiddle_into(const uint16_t *texels, uint16_t *out, unsigned long width, unsigned long height);
#endif
/* video memory free for textures, in bytes (with the menu's TA room while it is in) */
unsigned long dc_pvr_texture_memory_available(void);

/* frames shown so far */
unsigned long dc_pvr_frames(void);
#ifdef HALO_DC_CAMO_REFRACTION
/* (build.py --camo-refraction: dc_camo_refraction.c) the open scene's frame shown, TA buffer, serial and rectangle */
struct dc_pvr_camo_context
{
	uint32_t front;      /* the frame shown, its offset in video memory's 32-bit area */
	int buffer;          /* the TA buffer the open scene fills (0, 1) */
	unsigned long scene; /* scenes begun so far */
	int open;            /* a scene open */
	short x0, y0, x1, y1;
};
void dc_pvr_camo_context(struct dc_pvr_camo_context *context);
/* (1) the translucent draws held back until the scene's end, after the rest of its list; (0) sent as they come */
void dc_pvr_camo_defer(int on);
void dc_pvr_camo_defer_free(void);
#ifdef HALO_DC_CAMO_RESERVE
void dc_pvr_camo_reserve(void); /* phase ND B5: a map's start */
void dc_pvr_camo_release(void); /* its end */
#endif
#endif
/* CHECK: the scene begun, its first draw made (build.py --present-hide-check) */
int dc_pvr_scene_begun(void);
/* DIAGNOSTIC: the scene's TA parameters sent so far, by estimate (build.py
--effects-census: dc_effects_census.c) */
unsigned long dc_pvr_parameters_sent(void);
/* DIAGNOSTIC: the TA parameters every send has asked for, refused or not
(build.py --transparent-empty-check) */
unsigned long dc_pvr_parameters_tried(void);

#endif
