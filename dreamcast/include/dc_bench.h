/*
DC_BENCH.H

The measurement harness's side in the program (the log, the project log, "The
optimisation framework"): where a frame's time goes, by the budget lines of
the project plan section 4, and how much it does, printed every DC_BENCH_INTERVAL
frames as one line that dreamcast/tools/bench.py reads:

	bench: frame=600 frame_ms=39.8 worst_ms=50.1 tick_ms=6.2 ticks=1.2 prep_ms=9.0 ...

The lines partition the game thread's time: one line is current at a time,
and a boundary (dc_bench_line_enter, at a phase of the frame: a tick, the
render preparation, a pass of the structure, a model, the HUD) reads the
clock once and charges what passed to the line it leaves. The sound
thread's time (DC_BENCH_AUDIO) is taken out of whichever line it
interrupted and counted as sound. So the lines add up to the frame:

	frame = tick x ticks + prep + structure + objects + effects + hud
	        + sound + present + other

tick_ms is per tick (a slow frame runs several: game_time.c), prep_ms the
render preparation (visibility, object setup, lighting, node matrices,
sorting: render_frame less the draw lines), present_ms the frame's waits
(the list DMA, the PVR, the throttle's and vblank's slack), other_ms the
rest of the game thread's frame (input, the UI's widgets, the director).
What measuring costs is reported too: timers_ms, the clock's reads (clocks
a frame, at a cost measured once at start-up, inside the lines), and
report_ms, the bench line's own printing and the perf overlay's textures,
once an interval, which is left out of frame_ms, the lines and worst_ms
(the game's frames are that much slower: it is the bench's, not theirs).
The timers inside draws are separate, nest freely, and read the clock at
each draw: only the rare ones (textures, composites) are in every build.
Plain C: both the Direct3D device and KOS-side units use it.
*/

#ifndef __HALO_DC_BENCH_H
#define __HALO_DC_BENCH_H

#define DC_BENCH_INTERVAL 60

/* timers, in microseconds a frame */
enum
{
	DC_BENCH_DRAWS,       /* the draws, from the call to the PVR lists (--bench-detail) */
	DC_BENCH_COMPOSITES,  /* 2D widgets composited on the CPU (inside draws) */
	DC_BENCH_TEXTURES,    /* textures converted into video memory (inside draws) */
	DC_BENCH_PRESENT,     /* the frame handed to the PVR (inside the present line) */
	DC_BENCH_AUDIO,       /* the sound thread's work (on its own thread) */
	/* (inside draws: the native paths' share, by what they draw) */
	DC_BENCH_ENVIRONMENT, /* the structure's passes (dc_xbox_native.c) */
	DC_BENCH_MODELS,      /* models, the first-person weapon among them */
	DC_BENCH_TRANSPARENT, /* transparent shaders on model geometry */
	DC_BENCH_SQ_WAIT,     /* the drawing thread waiting for the store queues (the sound thread's) */
	DC_BENCH_PVR_WAIT,    /* a frame's first draw waiting for the PVR to finish the frame before (in present) */
	DC_BENCH_DIRECT,      /* the translucent list written to the TA through the store queues */
	DC_BENCH_YIELD,       /* the drawing thread yielding to the sound thread after the store queues */
	DC_BENCH_TIMER_COUNT
};

/* counts, a frame */
enum
{
	DC_BENCH_TRIANGLES,
	DC_BENCH_DRAW_CALLS,
	DC_BENCH_VERTICES,
	DC_BENCH_COMPOSITED,
	DC_BENCH_FALLBACKS,   /* draws the native paths and recipes did not take (the emulators' coverage) */
	DC_BENCH_LIST_KB,     /* the PVR lists' vertices and headers, in KB (dc_pvr.c) */
	DC_BENCH_BUFFERED_KB, /* the share of them held in main memory until the frame is sent, in KB (dc_pvr.c) */
	DC_BENCH_TA_KB,       /* the TA's parameters in its vertex buffer, as the console's TA counts them, in KB
	                         (dc_pvr.c, the TA's own record; 0 in Flycast) */
	DC_BENCH_TA_ESTIMATE_KB, /* the same frames' parameters by validate's estimate, in KB (dc_pvr.c) */
	DC_BENCH_RENDER_US,   /* the PVR's last render, in microseconds (KOS's statistics; dc_pvr.c) */
	DC_BENCH_TEXTURES_REFUSED, /* textures refused for want of video memory (dc_xbox_pvr.c): reported as the
	                              interval's total, not a frame's (the project plan section 4's memory line) */
	DC_BENCH_PASSES_REFUSED, /* draws of the world's passes (not detail or reflection) the TA budget refused
	                            (dc_pvr.c): the interval's total; any is a console failure (the project plan section 4) */
	DC_BENCH_WHOLE_VERTICES, /* the structure's vertices in meshlets sent whole (phase N's prototype,
	                            --whole-meshlets; dc_xbox_native.c) */
	DC_BENCH_FOG_VERTICES, /* the structure's vertices given the planar fog's colour (meshlet_planar_fog,
	                          dc_xbox_native.c: phase N28's count) */
	DC_BENCH_COUNT_COUNT
};

/* the timers inside draws (draws, environment, models, transparent, sq_wait,
direct, yield) are read at every draw: built only with build.py
--bench-detail (HALO_DC_BENCH_DETAIL), as reading the clock that often
costs about 1 ms of bloodgulch's frame. Without it they are not reported */
#ifdef HALO_DC_BENCH_DETAIL
#define dc_bench_detail_begin(timer) dc_bench_begin(timer)
#define dc_bench_detail_end(timer) dc_bench_end(timer)
#else
#define dc_bench_detail_begin(timer) ((void)0)
#define dc_bench_detail_end(timer) ((void)0)
#endif

/* the budget lines (the project plan section 4), on the game thread */
enum
{
	DC_BENCH_LINE_OTHER,     /* the rest of the frame: input, the UI's widgets, the director */
	DC_BENCH_LINE_TICK,      /* the game's ticks (game_time.c) */
	DC_BENCH_LINE_PREP,      /* render preparation: render_frame less the lines below */
	DC_BENCH_LINE_STRUCTURE, /* the structure BSP's passes (render.c, structure_render_*) */
	DC_BENCH_LINE_OBJECTS,   /* models, from rasterizer_model_begin to its end, the first person among them */
	DC_BENCH_LINE_EFFECTS,   /* the sky, decals, particles, transparents, detail objects, lens flares */
	DC_BENCH_LINE_HUD,       /* the HUD, the menus' widgets and other 2D */
	DC_BENCH_LINE_SOUND,     /* sound_render on the game thread (and the sound thread's, DC_BENCH_AUDIO) */
	DC_BENCH_LINE_PRESENT,   /* the frame presented, and the waits for the PVR and the DMA */
	DC_BENCH_LINE_IDLE,      /* the throttle's wait (main.c's profile_idle points): the frame held at its rate; frame less
	                            idle is the work a frame under the cap hides in present (the project plan, the 1-view benches) */
	DC_BENCH_LINE_COUNT
};

/* line becomes the current line; the one it was is returned, for leave */
int dc_bench_line_enter(int line);
void dc_bench_line_leave(int previous);
/* line becomes current only if from is (a model inside the sky's or a
shadow's pass stays theirs); -1 when it did not */
int dc_bench_line_claim(int from, int line);
/* the line the game thread is in now (dc_sample_profile.c) */
int dc_bench_current_line(void);
/* a game tick run (ticks per frame) */
void dc_bench_tick(void);
/* (phase DH's DPQ) a printf held for the bench report's window in a --perf-headless build (printed at once in any other),
and the report's flush */
void halo_dc_print_queue(const char *format, ...) __attribute__((format(printf, 1, 2)));
void halo_dc_print_queue_flush(void);

/* a statement charged to a line, which is left as it was after */
#define DC_BENCH_LINE(line, ...) \
	do { int dc_bench_line_saved_ = dc_bench_line_enter(line); __VA_ARGS__; \
		dc_bench_line_leave(dc_bench_line_saved_); } while (0)

/* microseconds since start-up */
unsigned long long dc_bench_now(void);

void dc_bench_begin(int timer);
void dc_bench_end(int timer);
/* a timer that is running leaves out microseconds its thread spent asleep
(the sound thread's DMA waits and lock waits: the game thread ran then) */
void dc_bench_leave_out(int timer, unsigned long microseconds);
void dc_bench_add(int count, unsigned long amount);

/* a frame presented: once every DC_BENCH_INTERVAL frames, the line */
void dc_bench_frame(void);
/* (phase N82, --mip-drop-ab) the A/B window's bench interval now running and the next are not counted: a switch that
reloads the textures (a map-start preload's frame, and the first draws after it) is not the window's to read; the
window runs two intervals longer */
void dc_bench_ab_discard_interval(void);

/* the playthrough route (build.py --route NAME, dc_game_test.c): from its
begin to its end every frame's time and lines are kept, beside the bench
line: the route's averages, its worst frame, the share of frames over 33,
50 and 66 ms, each step's, and its DC_BENCH_ROUTE_VIEWS worst views (at
least DC_BENCH_ROUTE_APART frames apart, so five moments, not one moment's
five frames), with where the camera was. Printed at the end as route:
lines that bench.py reads, and in a perf overlay build drawn as two QR
codes (the summary, the views) */
#define DC_BENCH_ROUTE_VIEWS 5
#define DC_BENCH_ROUTE_APART 90
#define DC_BENCH_ROUTE_STEPS 40

/* where a frame was seen from (halo_dc_route_view, dc_game_test.c) */
struct dc_bench_view
{
	float camera[3], forward[3];
	/* the player's unit, or the vehicle it drives, and its facing: what the
	route puts back to see the view again */
	float origin[3], origin_forward[3];
	long vehicle; /* the vehicle's object, or -1 on foot */
	long game_time; /* the game's ticks */
	int step;
};

/* a view's frame and its lines (ms; the tick's per frame, ticks its count) */
struct dc_bench_route_frame
{
	unsigned long frame;
	float frame_ms, ticks, lines[DC_BENCH_LINE_COUNT];
	float list_kb, triangles;
	/* (its textures' loads and its first draw's wait for the PVR, inside the
	lines: ms) */
	float textures_ms, pvr_wait_ms;
	struct dc_bench_view view;
};

void dc_bench_route_begin(void);
/* the route's current step, by name (its index into the step table) */
void dc_bench_route_step(int step, const char *name);
/* a line for the log, held until the route's end and printed then (a
line printed on the serial port mid-route costs its frame up to 600 ms
in Flycast, and the route measured its own printing) */
void dc_bench_route_note(const char *format, ...) __attribute__((format(printf, 1, 2)));
/* the next frames are a cut, not the route's: the player put somewhere
(its first frame there draws what it had not seen); left out of the
measure, the worst of them reported apart */
void dc_bench_route_cut(int frames);
/* the end: the report printed (and its QR codes made) */
void dc_bench_route_end(void);
/* 0 before the route's begin, 1 while it runs, 2 after its end (a sample
profile's window, dc_sample_profile.c) */
int dc_bench_route_state(void);
/* the worst views, worst first: FALSE past the last */
int dc_bench_route_worst(int rank, struct dc_bench_route_frame *frame);
/* (dc_game_test.c: the frame's camera, read as a frame becomes one of the
worst) */
void halo_dc_route_view(struct dc_bench_view *view);

#ifdef HALO_DC_TEST_TOUR
/* PROBE (phase MX, build.py --test-tour FILE, never a play build): the map
census's tour (dc_game_test.c) puts every local player at a stop, each
facing its own way, and measures a few frames there. Each player's view is
timed apart (render.c calls dc_bench_tour_view around a player's view: the
lines charged inside it), so one frame at 4 views reads four headings. A
measure from dc_bench_tour_measure(1) to (0) is printed by
dc_bench_tour_report as one "tour:" line: the frame's lines, its worst
frame, each view's lines, the lists' and the TA estimate's worst KB, the
refusals and the heap free */
#define DC_BENCH_TOUR_VIEWS 4
void dc_bench_tour_view(int view, int end);
void dc_bench_tour_measure(int on);
void dc_bench_tour_report(const char *head);

#if defined(HALO_DC_PROBE_BANDS) && !defined(HALO_DC_TEST_TOUR)
#error "HALO_DC_PROBE_BANDS needs build.py --test-tour"
#endif
#ifdef HALO_DC_PROBE_BANDS
/* PROBE (phase G1C, build.py --test-tour FILE --probe-define HALO_DC_PROBE_BANDS): each view's structure and
objects by distance from the eye (bands 0-10, 10-25, 25-50, 50-100, 100+ wu; a structure meshlet's centre, an
object's bounding sphere's). The structure driver names the band a meshlet at a time (dc_xbox_native.c), the object
loop an object at a time (render_objects.c); the floor kernel's emits and the bench's vertex count are charged to the
band named, so a band's TA vertices and passes are its own. The stress path prints a "bands:" line a stop and view
(dc_bench_bands_report): its means a frame. Never a play build */
#define DC_BENCH_BANDS 5
/* kinds: the structure by its meshlets' centres; the objects drawn one at a time (the object loop); the structure
again by each meshlet's nearest point (its centre's distance less its radius: what a far level swapped a meshlet at a
time could take); the merged statics (SB): each member counted in its band, the batch's vertices and time in band 5;
the sky (render_sky, charged to the effects line, never the structure driver's), whole, in band 5 */
enum { DC_BAND_STRUCTURE, DC_BAND_OBJECTS, DC_BAND_NEAREST, DC_BAND_STATICS, DC_BAND_SKY, DC_BAND_KINDS };
/* a band's units: structure meshlets walked, positions walked (each walked meshlet's vertices), triangles walked,
meshlets drawn, vertices drawn (the bench's), TA vertices emitted, passes emitted, microseconds (objects: an object
and its draw timed whole; the structure: a meshlet from its walk to its last pass) */
enum { DC_BAND_WALKS, DC_BAND_POSITIONS, DC_BAND_TRIANGLES, DC_BAND_DRAWN, DC_BAND_VERTICES, DC_BAND_TA,
	DC_BAND_PASSES, DC_BAND_US, DC_BAND_UNITS };
extern int dc_bench_band_kind, dc_bench_band, dc_bench_band_nearest; /* -1: none named */
int dc_bench_band_of(float dx, float dy, float dz);
void dc_bench_band_add(int unit, unsigned long amount);
void dc_bench_band_vertices(unsigned long amount);
void dc_bench_band_open(int kind, int band);
void dc_bench_band_close(void);
unsigned long long dc_bench_band_clock(void); /* (microseconds: the game's sources have no KOS timer) */
void dc_bench_bands_report(int stop);
#ifdef HALO_DC_PROBE_HIDDEN
/* PROBE (phase N116, with HALO_DC_PROBE_BANDS; an internal note), never a play build: on
each stop's 40th settled frame, each view's world-to-screen matrix (the draw's own) and each drawn structure meshlet's
shown triangles in world units are printed ("hidden:" lines), for an offline depth test of what the structure itself
hides (the notes n116-tools/hidden.py). Phase HV (an internal note): after " q=" the
meshlet's triangles this view's surfaces leave out, so a cell's test has the whole meshlet; with
HALO_DC_PROBE_HIDDEN_EVERY too, a scene with no stops (a CTF game) dumps every 60th frame from the 40th, each as a stop */
extern int dc_bench_hidden_dump, dc_bench_hidden_view, dc_bench_hidden_stop;
#endif
#if defined(HALO_DC_PROBE_REACH) && defined(HALO_DC_PROBE_HIDDEN)
/* PROBE (phase N117, with HALO_DC_PROBE_HIDDEN; an internal note), never a play build: on the same
frame as N116's dump, each view's rendered clusters, each object the occlusion test sees (its merged sphere, type,
verdict and the test's time) and each decal drawn ("reach:" lines), for an offline count of what a cell hides beyond
the structure (the notes n117-tools/reach.py) */
#define DC_REACH_DUMP (dc_bench_hidden_dump && dc_bench_hidden_view >= 0)
#endif
#ifdef HALO_DC_PROBE_PIXELS
/* PROBE (phase N114, with HALO_DC_PROBE_BANDS; an internal note), never a play build: each drawn
structure meshlet's triangles by their projected area in the view's own pixels (f_x f_y |n.v| / 2 z^3: the small
triangle's screen area, face-on or not, culled side or not), and its vertices by its front area a vertex; both in bins
split at 1/4, 1, 4, 16 and 64 pixels (a factor 4 a bin: the same geometry in a full-screen view's pixels is one bin
up), by the meshlet's centre's distance band. The objects' band is then their on-screen diameter's (the level of
detail's pixels: under 10, 10-20, 20-40, 40-80, 80 and over), not their distance */
#define DC_PIXEL_BINS 6
enum { DC_PIXELS_FRONT, DC_PIXELS_BACK, DC_PIXELS_VERTICES, DC_PIXELS_AREA, DC_PIXELS_WHATS };
int dc_bench_pixel_bin(float pixels);
void dc_bench_pixels_add(int what, int bin, unsigned long amount);
#endif
#endif
#endif
#if defined(HALO_DC_PROBE_HIDDEN) && !defined(HALO_DC_PROBE_BANDS)
/* PROBE (phase HV), never a play build: N116's hidden dump without the band probe or a tour (a CTF game's scene):
render.c names each view as it starts and ends; every 60th frame from the 120th is dumped, each as its own stop */
extern int dc_bench_hidden_dump, dc_bench_hidden_view, dc_bench_hidden_stop;
void dc_bench_hidden_window(int view, int end);
#endif

#ifdef HALO_DC_PROBE_KINDS
/* PROBE (phase G2, build.py --probe-define HALO_DC_PROBE_KINDS): the frame's time and counts by the kind of object
whose work it is. The object loop, the occlusion test, the batch's records, the transparent groups, the first person,
the merged statics and the tick's updates name the kind they work for (dc_kinds_probe.c classifies an object); every
line boundary and kind change charges the time since to the current kind and line, and the bench's vertex, triangle
and draw counts since to the current kind. Printed with each bench line as "kinds:" (its means a frame). Never a
play build */
enum
{
	DC_KIND_NONE, /* not an object's work: the structure, effects, HUD, the frame's rest */
	DC_KIND_SHARED, /* the objects' work for no one object: finding them, the models' begin and end */
	DC_KIND_FIRST_PERSON, DC_KIND_BIPED, DC_KIND_BODY, DC_KIND_WEAPON_HELD, DC_KIND_WEAPON_FLOOR, DC_KIND_FLAG,
	DC_KIND_EQUIPMENT, DC_KIND_PROJECTILE, DC_KIND_VEHICLE, DC_KIND_SCENERY_MERGED, DC_KIND_SCENERY_STILL,
	DC_KIND_SCENERY_ANIMATED, DC_KIND_MACHINE, DC_KIND_CONTROL, DC_KIND_FIXTURE, DC_KIND_OTHER,
	/* the object occlusion test's rays (render_objects.c's occlusion_filter), apart, by what it tests */
	DC_KIND_OCCLUSION_SCENERY, DC_KIND_OCCLUSION_ITEMS, DC_KIND_OCCLUSION_UNITS, DC_KIND_OCCLUSION_OTHER,
#ifdef HALO_DC_PROBE_N144
	/* PROBE (phase N144, an internal note; with HALO_DC_PROBE_KINDS; never a play build):
	the first person and the players by stage: the first person's pose, each part's set-up (render_model to its
	records), the records' run of each (and of a biped and its held weapon), a biped's transparent groups (the
	shield's flare). Kinds stay under 32 (dc_kind_switch packs the kind in 5 bits) */
	DC_KIND_FP_POSE, DC_KIND_FP_ARMS, DC_KIND_FP_WEAPON, DC_KIND_R_FP_ARMS, DC_KIND_R_FP_WEAPON, DC_KIND_R_BIPED,
	DC_KIND_R_HELD, DC_KIND_T_BIPED,
#endif
#ifdef HALO_DC_PROBE_N166
	/* PROBE (phase N166, an internal note; with HALO_DC_PROBE_KINDS, not with N144; never a
	play build): the work no object's kind names, by what it is for. An effect's birth (effect_new_*) and a decal's
	(decal_new*) are charged to their definition's slot as well (kinds-look rows, kind 25 / 26) */
	DC_KIND_P_EFFECT_BIRTH, DC_KIND_P_DECAL_BIRTH, DC_KIND_P_EFFECTS_TICK, DC_KIND_P_FRAME_EFFECTS, DC_KIND_P_LIGHTS,
	DC_KIND_P_DAMAGE, DC_KIND_P_DEATH, DC_KIND_P_RESPAWN,
	/* a body still relaxing (the limp body's iterations not done); a body drawn in its own player's view (the death
	camera) */
	DC_KIND_BODY_RELAX, DC_KIND_BODY_OWN,
#endif
	DC_KIND_COUNT
};
#if defined(HALO_DC_PROBE_N166) && defined(HALO_DC_PROBE_N144)
#error "N166's kinds and N144's do not fit in 32"
#endif
extern int dc_kind_current;
int dc_kind_enter(int kind); /* the kind now working; returns the one before (dc_kind_leave puts it back) */
int dc_kind_switch(int kind, int slot); /* (and the definition's slot: dc_kinds_slot) */
int dc_kinds_slot(long definition); /* a definition's slot in dc_kinds_probe.c's table; -1 none */
extern int dc_kind_slot;
void dc_kind_leave(int previous);
void dc_kind_view(int kind); /* an object-view drawn of this kind */
int dc_kind_of(long object_index); /* (dc_kinds_probe.c) */
int dc_kind_of_any(long object_index); /* (an index that may name no object: DC_KIND_NONE) */
int dc_kind_enter_object(long object_index); /* dc_kind_enter(dc_kind_of(object_index)) */
#ifdef HALO_DC_PROBE_N166
int dc_kind_enter_tag(int kind, long tag_index); /* (phase N166) the kind, and the tag's own slot (an effect, a decal) */
extern short dc_n166_view; /* (phase N166) the local player whose view renders; -1 outside a view */
#endif
void dc_kinds_report(unsigned long frames);
void dc_kinds_looks_route_peek(unsigned long frame, unsigned long long frames);
void dc_kinds_census(void); /* (dc_kinds_probe.c: the map's animating definitions, once a map) */
void dc_kinds_look_count(long object_index, int draw); /* an update or a draw, counted to its definition */
#define DC_KIND_ENTER_OBJECT(object_index) dc_kind_enter_object(object_index)
#define DC_KIND_ENTER(kind) dc_kind_enter(kind)
#define DC_KIND_LEAVE(previous) dc_kind_leave(previous)
#define DC_KIND_VIEW(kind) dc_kind_view(kind)
#else
#define DC_KIND_ENTER_OBJECT(object_index) (-1)
#define DC_KIND_ENTER(kind) (-1)
#define DC_KIND_LEAVE(previous) ((void)(previous))
#define DC_KIND_VIEW(kind) ((void)0)
#endif

/* the A/B disc (build.py --ab FRAMES, dc_bench.c): the candidates Flycast
cannot time (the cache's, the divider's, a branch's: the task's Deferred
list), each a switch the run turns on for a window of its own between two
baselines. DC_AB(flag) is 0 outside an --ab build, so the code it guards
is not there */
enum
{
	DC_AB_PREFETCH = 1, /* the strip writer prefetches a keyed strip's next coordinates (dc_pvr.c) */
	/* (N67's lever T, --transparent-batch-ab: the one bit free in every word
	on main and the flag branch, 2026-11-03) */
	DC_AB_TRANSPARENT_BATCH = 1u << 31, /* the structure's order-free transparent groups a shader at a time
	                                       (rasterizer_transparent_geometry.c) */
	DC_AB_PACK = 2,     /* the lit colours packed without a branch (dc_native.c) */
	DC_AB_SQRT = 4,     /* 1/sqrt by fsqrt and fdiv, not fsrra (dc_xbox_native.c) */
	DC_AB_FOG = 8,      /* the planar fog's densities first, its colours only where kept (dc_xbox_native.c) */
	DC_AB_TRANSPARENT_CULL = 16, /* a transparent meshlet unseen left before its recipe (dc_xbox_native.c) */
	DC_AB_STILL_COLOURS = 32,    /* still transparents' colours kept, not exact (dc_xbox_native.c) */
	DC_AB_QUIET = 64,   /* the bench's reporting off: no overlay drawn or remade, no QR code, nothing on the serial
	                       port; the timers still count (dc_bench.c, dc_perf_overlay.c) */
	DC_AB_CULL_TINY = 128, /* small models' sub-pixel triangles and stitches not sent (dc_pvr.c, --cull-tiny) */
	/* (phase N's probes, build.py --phase-n-ab: an internal note) */
	DC_AB_WHOLE_MESHLETS = 256, /* a structure meshlet wholly in front of the eye and wholly visible sent as its
	                               sub-strips are stored, no triangle tested: the chip culls its back faces
	                               (dc_xbox_native.c, --whole-meshlets) */
	DC_AB_VIEW_TILES = 512,     /* a view's render walks only the tiles its rectangle covers, not the screen's
	                               (dc_pvr.c, --view-tiles) */
	/* (phase N's tier options, build.py --phase-n-tiers-ab: view tiles in every window) */
	DC_AB_DETAIL_OFF = 1024,    /* no detail map pass on the structure in a split view (dc_pvr.c, governor_apply) */
	/* (phase N's ladder of sacrifice, build.py --phase-n-ladder-ab: each in a split view only; dc_pvr.c's
	governor_apply sets them) */
	DC_AB_HUD_LEAN = 8192,      /* no motion sensor, nav points or players' names (interface/hud.c, hud_unit.c) */
	DC_AB_FAR_PASS = 16384,     /* the structure beyond 40 units in one pass, the lightmap at the vertices (D10) */
	DC_AB_FP_FLAT = 32768,      /* the first person lit as one colour a part (dc_xbox_native.c) */
	DC_AB_FLAT_SMALL = 65536,   /* models lit as one colour under 4x the pixels they are today */
	/* (phase N's engine floor, build.py --phase-n-floor-ab) */
	DC_AB_NO_VERTICES = 131072, /* the structure's, objects' and transparents' draws transform and send nothing
	                               (dc_xbox_native.c, FLOOR_SKIP) */
	DC_AB_NO_HUD = 262144,      /* no HUD drawn (interface/hud.c) */
	/* (phase N14a, build.py --floor-kernels-ab) */
	DC_AB_FLOOR_KERNELS = 524288, /* the structure's meshlets drawn by the floor kernels (dc_xbox_native.c,
	                                 --floor-kernels): a batch a view, its staging in the operand cache's RAM */
	DC_AB_FLOOR_AT_CALL = 1048576, /* with them: each draw run at the game's call, no batch, no RAM (N14c) */
	DC_AB_FLOOR_NO_OCR = 2097152,  /* with them: the batch's staging in the cache, not its RAM (N14c) */
	/* (phase N5, build.py --tick-work-ab: --tick-work's two levers) */
	DC_AB_TICK_LIGHTS = 16777216, /* a light whose sphere and cluster are the same keeps its references
	                                 (object_lights.c, light_refresh_connection) */
	DC_AB_TICK_MEMO = 33554432,   /* the decoded animation frames kept (dc_animations.c) */
	/* (phase N5, build.py --parked-nodes-ab) */
	/* (phase N7, build.py --preparation-once-ab) */
	DC_AB_PREPARATION = 4194304, /* a portal wholly beyond one side of the view, or whose sphere is wholly
	                                beyond an edge of the region, makes no hull (structure_visibility.c,
	                                --preparation-hull-test) */
	DC_AB_PREPARATION_BOUNDS = 2048, /* a facing portal's screen bounds from its points, not its clipped hull,
	                                    when none is behind the eye (structure_visibility.c, on by default) */
	DC_AB_PREPARATION_LISTS = 4096, /* the visible surfaces' index list a word of bits at a time, a nibble from a
	                                   table (structure_render.c, on by default) */
	/* (phase N4, build.py --transparent-kernel-ab) */
	DC_AB_TRANSPARENT_KERNEL = 8388608, /* the transparent path's set-up compiled once a material and its vertex
	                                       program made a meshlet at a time (dc_xbox_native.c, --transparent-kernel) */
	/* (phase N4 part 2, build.py --transparent-stages-ab, with the kernel on) */
	DC_AB_TRANSPARENT_STAGES = 1073741824, /* the transparent colours by the recipe's shape and the generic shape's
	                                         stage 1 by a kernel (dc_xbox_native.c, --transparent-stages) */
	/* (phase N4 part 3, build.py --transparent-draw-ab, with the kernel on) */
	/* (phase N15, build.py --interpolation-ab) */
	DC_AB_INTERPOLATION = 67108864, /* frames drawn between ticks (render_interpolation.c; dc_xbox_platform.c) */
	/* (phase N14b) */
	DC_AB_FLOOR_MODELS = 134217728, /* with them: the models' draws too (rigid, skinned, the first person) */
	/* (phase N18, build.py --setup-at-load-ab) */
	DC_AB_SETUP_AT_LOAD = 268435456, /* each opaque draw's set-up from its material's record: its textures
	                                    by a memo, its passes' states compiled, their headers sent by pointer
	                                    (dc_xbox_native.c, dc_pvr.c, --setup-at-load) */
	/* (the opaque paths' small gains, build.py --small-gains-ab) */
	DC_AB_FLOOR_NEAR_WALK = 536870912, /* the structure's near meshlets walked in assembly where every surface is
	                                      visible (dc_xbox_native.c, --floor-near-walk) */
	/* (phase N6's 3c, build.py --hud-ab) */
	DC_AB2_HUD_PANELS = 1u << 26,     /* a HUD panel's quads kept while its inputs are the same (dc_native_hud.c,
	                                     --hud-panels) */
	DC_AB2_HUD_BATCH = 1u << 27,      /* a view's HUD quads sent in one write, each run's header kept
	                                     (dc_native_hud.c, dc_pvr.c's dc_pvr_quad_runs; --hud-batch) */
	/* (phase N22, build.py --model-parts-compiled-ab: the last bit, the others
	all taken on 2026-10-28's branches) */
	DC_AB2_MODEL_PARTS = 1u << 4, /* a model's parts drawn in one native call from their geometry's list
	                                         and their records (models.c, dc_xbox_native.c, --model-parts-compiled) */
};
/* the cycles-per-vertex audit (build.py --vertex-audit, dc_bench.c): each
vertex path's draws timed at their entry points (dc_xbox_native.c) by the
CPU's cycle counter, with the vertices they transformed (DC_BENCH_VERTICES)
and the TA vertices they sent (dc_pvr.c) */
enum
{
	DC_AUDIT_STRUCTURE,    /* the structure's lightmap and reflection draws */
	DC_AUDIT_MODEL,        /* models of one node */
	DC_AUDIT_SKINNED,      /* models of many nodes, not the first person */
	DC_AUDIT_FIRST_PERSON, /* the first-person weapon and arms */
	DC_AUDIT_TRANSPARENT,  /* transparent shaders on model and structure geometry */
	DC_AUDIT_EFFECTS,      /* particles' sprites and effects' triangles */
	/* (within the transparent path's draws, counted in it too: its stages.
	dfa45ad's were its vertex inputs and colours, 1,204 and 289 cycles a vertex
	of its 3,231 at the spawn on the console) */
	DC_AUDIT_TRANSPARENT_SETUP, /* a draw's set-up: its kind, recipe, states, the recipe made ready */
	DC_AUDIT_TRANSPARENT_EMIT,  /* its strips and triangles sent to the TA, every pass */
	/* (within the structure's draws, counted in it too: the native kernel's
	stages for the meshlets they draw, phase N14a, --floor-kernels; zero
	without them) */
	DC_AUDIT_STRUCTURE_VERTICES, /* a meshlet's transform and first stage (outcodes, depth range, fog keys) */
	DC_AUDIT_STRUCTURE_WALK,     /* its walk of the sub-strips */
	DC_AUDIT_STRUCTURE_EMIT,     /* its passes: their set-up, the detail keys, the TA vertices sent */
	/* (phase N18's count: within each opaque path's draws, counted in them
	too, the set-up at the game's call, from its entry to its meshlets;
	within those, the textures bound; and the model's begin, outside the
	draws) */
	DC_AUDIT_SETUP_STRUCTURE,
	DC_AUDIT_SETUP_MODEL,
	DC_AUDIT_SETUP_SKINNED,
	DC_AUDIT_SETUP_FIRST_PERSON,
	DC_AUDIT_SETUP_TEXTURES,
	DC_AUDIT_SETUP_BEGIN,
	/* (and dc_pvr_strips' work a pass, in every path: its state (the
	budget, the checks, the header compared and made, the list's room),
	its TA cost estimate, its cache write-back) */
	DC_AUDIT_PASS_STATE,
	DC_AUDIT_PASS_COST,
	DC_AUDIT_PASS_CACHE,
	DC_AUDIT_PASS_HEADER, /* (within its state: the header compared once and made, KOS's pvr_poly_compile) */
	DC_AUDIT_PATH_COUNT
};
#ifdef HALO_DC_VERTEX_AUDIT
struct dc_audit_mark
{
	unsigned long long ns;
	unsigned long vertices, ta_vertices;
	/* (dc_audit_exclude's totals at the draw's start: a batch run inside
	the draw is not the draw's) */
	unsigned long long excluded_ns;
	unsigned long excluded_vertices, excluded_ta_vertices;
	/* (the stall breakdown's two counters at the draw's start: --stalls) */
	unsigned long long events[2];
};
extern unsigned long dc_audit_vertices, dc_audit_ta_vertices;
void dc_audit_begin(struct dc_audit_mark *mark);
void dc_audit_end(int path, struct dc_audit_mark const *mark);
/* (the floor kernels' batches, phase N14) what has run since mark is
taken out of any draw being timed around it: a batch audits its own */
void dc_audit_exclude(struct dc_audit_mark const *mark);
#endif
/* port: the opaque paths' split (build.py --path-split, with --stalls;
phase N14): each of the four opaque paths' draws (structure, model,
skinned, first person) cut into parts by where its cycles go, the stall
breakdown's two counters charged to the part running, so the console
says what a path costs outside its loops. A draw starts in REST; its code
names the part it enters (DC_SPLIT; DC_SPLIT_SWAP also says the part it
left, to go back to). A meshlet that crosses or lies behind the near
plane is charged whole to NEAR (DC_SPLIT_NEAR, from the meshlet's start,
DC_SPLIT_MESHLET_START, to the next one's or DC_SPLIT_MESHLETS_END).
BEGIN is the model's begin (its nodes and lights), outside the draws.
Off: every mark is nothing */
enum
{
	DC_SPLIT_LOOP,    /* the per-vertex loops: transform, outcodes and keys, lighting, walk, the TA vertices' stores */
	DC_SPLIT_MESHLET, /* a meshlet's set-up: its tests, matrices, a pass's attributes and state */
	DC_SPLIT_DRAW,    /* a draw's set-up (textures, scales, fog, lights, passes) and a pass's header and bookkeeping */
	DC_SPLIT_NEAR,    /* the meshlets across or behind the near plane, whole */
	DC_SPLIT_REST,    /* the rest of the draw */
	DC_SPLIT_BEGIN,   /* the model's begin */
	DC_SPLIT_COUNT
};
#ifdef HALO_DC_PATH_SPLIT
struct dc_split_mark
{
	unsigned long long parts[DC_SPLIT_COUNT][2];
};
void dc_split_begin(int path);
void dc_split_end(void);
int dc_split_to(int part);
void dc_split_meshlet_start(struct dc_split_mark *mark);
void dc_split_near(struct dc_split_mark const *mark, unsigned long vertices);
void dc_split_meshlets_end(int part);
void dc_split_model_begin(unsigned long long const events[2], int path);
void dc_split_events(unsigned long long events[2]);
#define DC_SPLIT(part) ((void)dc_split_to(part))
#define DC_SPLIT_SWAP(part) dc_split_to(part)
#define DC_SPLIT_MARK(mark) struct dc_split_mark mark
#define DC_SPLIT_MESHLET_START(mark) dc_split_meshlet_start(&(mark))
#define DC_SPLIT_NEAR(mark, vertices) dc_split_near(&(mark), (vertices))
#define DC_SPLIT_MESHLETS_END(part) dc_split_meshlets_end(part)
#else
#define DC_SPLIT(part) ((void)(part))
#define DC_SPLIT_SWAP(part) ((void)(part), 0)
#define DC_SPLIT_MARK(mark) typedef int mark##_unused __attribute__((unused))
#define DC_SPLIT_MESHLET_START(mark) do { } while (0)
#define DC_SPLIT_NEAR(mark, vertices) do { } while (0)
#define DC_SPLIT_MESHLETS_END(part) ((void)(part))
#endif
/* PROBE (phase N7, with --phase-timers: dc_phase_timers.c): preparation's
counts and parts, a view's and an object's, printed a frame with each bench
line ("prep:"). DC_PREP_COUNT adds to a count; DC_PREP_BEGIN and
DC_PREP_END time a part and count its calls. Nothing outside the build */
enum
{
	DC_PREP_VIEWS,          /* views whose portals were walked */
	DC_PREP_WALK,           /* structure_visibility_traverse_cluster's calls */
	DC_PREP_CLUSTERS,       /* the clusters they reached (rendered clusters) */
	DC_PREP_PORTALS,        /* portals' rectangles met with a region */
	DC_PREP_FIND_CLUSTERS,  /* the walk, timed (structure_visibility_find_clusters) */
	DC_PREP_SUBCLUSTERS,    /* the subclusters' surfaces, timed */
	DC_PREP_FIND_OBJECTS,   /* render_objects' find, timed */
	DC_PREP_OBJECTS,        /* the objects it found */
	DC_PREP_LOD,            /* object_get_level_of_detail_pixels, timed */
	DC_PREP_RENDER_STATE,   /* object_get_cached_render_state, timed (holds the lights' two below) */
	DC_PREP_STATIC,         /* lights_prepare_for_object_static from it, timed */
	DC_PREP_DYNAMIC,        /* lights_prepare_for_object_dynamic from it, timed */
	DC_PREP_LIGHTS_FRAME,   /* lights_preprocess_scene's walk of every light, timed */
	DC_PREP_SCENE_LIGHTS,   /* the lights a view found */
	DC_PREP_SURFACE_LISTS,  /* structure_render_preprocess's surface index list, timed */
	DC_PREP_SURFACES,       /* the surfaces in it */
	DC_PREP_TRAVERSE,       /* the walk's recursion from the camera's cluster, timed (holds the hulls) */
	DC_PREP_HULLS,          /* portals' hulls made (portal_hull_from_portal), timed */
	DC_PREP_FRUSTUMS,       /* the rendered clusters' frustums made, timed */
	DC_PREP_INSIDE,         /* a cluster reached again with a region inside the rectangle it has */
	DC_PREP_MODEL_SETUP,    /* render_model before its begin (the objects line's), timed (holds the matrices) */
	DC_PREP_NODE_MATRICES,  /* its node matrices times the default pose's inverses, timed */
	DC_PREP_NODES,          /* the nodes they were */
	DC_PREP_HULLS_FRONT,    /* portals' hulls facing the eye (transformed, clipped and projected) */
	DC_PREP_HULLS_BESIDE,   /* of them, wholly beyond one side of the view */
	DC_PREP_SPHERES_BESIDE, /* portals whose sphere is wholly beyond an edge of the region (no hull made for it) */
	DC_PREP_SPHERES_SHORT,  /* sphere tests whose portal has a vertex outside the map's sphere */
	DC_PREP_SUBCLUSTER_TESTS, /* subclusters' boxes tested against their cluster's frustum */
	DC_PREP_SUBCLUSTER_MASKS, /* the masks of those seen, ORed into the surfaces' bits */
	DC_PREP_HULLS_DIRECT,   /* facing hulls' bounds made from their points, no clip (none behind the eye) */
	DC_PREP_ITEM_COUNT
};
#ifdef HALO_DC_PHASE_TIMERS
extern unsigned long dc_prep_counts[DC_PREP_ITEM_COUNT];
extern unsigned long long dc_prep_times[DC_PREP_ITEM_COUNT];
#define DC_PREP_COUNT(item, amount) ((void)(dc_prep_counts[item] += (unsigned long)(amount)))
#define DC_PREP_BEGIN(name) unsigned long long name = dc_bench_now()
#define DC_PREP_END(item, name) ((void)(dc_prep_times[item] += dc_bench_now() - (name), dc_prep_counts[item]++))
#else
#define DC_PREP_COUNT(item, amount) ((void)0)
#define DC_PREP_BEGIN(name) ((void)0)
#define DC_PREP_END(item, name) ((void)0)
#endif

#ifdef HALO_DC_AB
extern int dc_ab_flags;
#define DC_AB(flag) (dc_ab_flags & (flag))
#else
#define DC_AB(flag) 0
#endif

/* (a second word of switches, the first's 31 bits all taken: a window's
flags2, DC_AB2. Each session its bits (the maintainer, 2026-10-28):
N20 0-3, N22 4-7, N23 8-11, N24 12-15, N13 16-19, N18/N14b 20-23,
small-wins 24-27, N4 28-31; unsigned, for bit 31) */
enum
{
	/* (N18/N14b's, bits 20-23) */
	DC_AB2_MODEL_GROUPS_KEPT = 1u << 20, /* a model meshlet's vertex groups kept for the map, not made each draw
	                                        (dc_xbox_native.c, --model-groups-kept: N21) */
	/* (N25's, bit 5 of N22's old 4-7; N22's MODEL_PARTS keeps bit 4) */
	DC_AB2_FLOOR_DRIVER = 1u << 5, /* a model meshlet's groups, their matrices and their nodes' screen matrices
	                                  in assembly (dc_xbox_native.c, dc_floor_kernel_sh4.S, --floor-driver: N25) */
	/* (N20's, bits 0-2: build.py --scratch-ab; bit 2 free since its prefetch was removed, disc 96) */
	DC_AB2_SCRATCH_MOVCA = 1u << 0, /* the vertex code's scratch outputs allocated by movca.l, not filled from memory
	                                   (dc_native.c, dc_xbox_native.c, --scratch-movca) */
	DC_AB2_SCRATCH_PACK = 1u << 1,  /* a model meshlet's scratch packed by its own counts (dc_xbox_native.c,
	                                   --scratch-pack) */
	/* (N28's, bit 3 of N20's: build.py --fog-kernel-ab) */
	DC_AB2_FOG_KERNEL = 1u << 3, /* the planar fog's per-vertex colour by a kernel, its constants once a view
	                                (dc_fog_kernel_sh4.S, dc_xbox_native.c, --fog-kernel) */
	/* (N24's, bits 12-15: build.py --visibility-kernel-ab) */
	DC_AB2_VISIBILITY_KERNEL = 1u << 12, /* the structure's portal walk and its subclusters' boxes by a
	                                        kernel (dc_visibility.c, --visibility-kernel) */
	/* (N67's T0, --transparent-empty-ab: a bit free on main, 2026-11-03; the
	flag branch's and N44's take 13 too, re-slotted at their merge) */
	/* (phase SB, an internal note: a view's resting scenery drawn together,
	--static-merge-ab; bit 14 was free) */
	DC_AB2_STATIC_MERGE = 1u << 14,
	DC_AB2_STATIC_MERGE_FLAT_BAKED = 1u << 15, /* (with it: a member lit flat baked a vertex instead) */
	DC_AB2_TRANSPARENT_EMPTY = 1u << 13, /* a structure transparent group that would send nothing left out
	                                        before its set-up (rasterizer_transparent_geometry.c) */
	/* (N23's, bits 8-11: build.py --tick-kernels-ab, an internal note) */
	DC_AB2_TICK_NODES = 1u << 8,       /* T1: the node matrices and the overlays' blends in assembly
	                                      (objects.c, model_animations.c, dc_node_kernel_sh4.S) */
	DC_AB2_TICK_LIGHTS_KEPT = 1u << 9, /* T2: an object's lights kept while their node and place are
	                                      unchanged (object_lights.c) */
	/* (N13's, bits 16-19: phase N17's object occlusion) */
	DC_AB2_SPRITE_CULL = 1u << 23, /* a particle's sprite off the view not put in its group (render_sprite.c, N62) */
	DC_AB2_COPIES_SHZ_SMALL = 1u << 18, /* N134's MC: the game's copies of 64-255 bytes by SH4ZAM's (cseries.c, --sw4-ab;
	18 free on main, the stale flag-native-draw branch's FLAG_CUTS moved to DC_AB4) */
	DC_AB2_OCCLUSION = 1u << 16, /* an object whose bounding sphere the structure hides from the eye is not drawn (render_objects.c, N17) */
	DC_AB2_OCCLUSION_LARGE = 1u << 17, /* with it: objects to a radius of 2.5, samples spaced by their size on the screen (N17) */
	/* (N4's, bits 28-31) */
	DC_AB2_TRANSPARENT_DRAW = 1u << 28, /* with the stages: the colours' varying channels alone, fixed passes as
	                                       constant colours, the passes' attributes made once a draw
	                                       (dc_xbox_native.c, --transparent-draw) */
	DC_AB2_TRANSPARENT_RECORD = 1u << 29, /* with the stages: a transparent generic or chicago item's set-up from
	                                         its record, the game's states and binds skipped
	                                         (rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c,
	                                         --transparent-record) */
	/* (phase N27, bits 6-7: the maintainer, 2026-10-29) */
	DC_AB2_TRANSPARENT_FUSED = 1u << 6,  /* with the stages: a transparent generic item's model meshlets by K1's
	                                        fused body (dc_transparent_kernel_sh4.S, dc_xbox_native.c,
	                                        --transparent-fused) */
	DC_AB2_TRANSPARENT_FUSED_INTERLEAVED = 1u << 7, /* with the fused body: the interleaved recipes' meshlets
	                                                   through it too, their triangles' passes in turn from the
	                                                   staged vertices (--transparent-fused-interleaved) */
	/* (small-wins, bits 24-27: phase N8b, build.py --tier-b-ab) */
	DC_AB2_TIER_B_OFF = 1u << 24, /* tier B's geometries not drawn: no model drawn at level 0 (models.c), today's
	                                 levels (convert_map/tiers.py) */
	DC_AB2_PARKED_NODES = 1u << 25, /* a parked vehicle's node matrices kept (vehicles.c: N5) */
	/* (small-wins step 10, build.py --small-kernels-ab: K9 and K7 of an internal note) */
	DC_AB2_HUD_HEAD_MEMO = 1u << 10,   /* a unit's head position kept for the rendered frame (hud.c,
	                                      hud_nav_points.c; --hud-head-memo) */
	DC_AB2_DECALS_LAZY = 1u << 30,     /* a decal layer's device state set where its first decal is drawn, not at
	                                      each begin (rasterizer_xbox_decals.c; --decals-lazy) */
	DC_AB2_HUD_SWEEP_TABLE = 1u << 31, /* the motion sensor ring's corners from a table of the circle's sines and
	                                      cosines (dc_native_hud.c; --hud-sweep-table) */
	DC_AB2_STRUCTURE_DRIVER = 1u << 11, /* the structure run's own C lean: its masks, detail keys and passes' set-up
	                                       (dc_xbox_native.c, dc_floor_kernel_sh4.S, --structure-driver: N26) */
	DC_AB2_SQ_HOLD = 1u << 21, /* the store queues held across a floor batch's run (dc_pvr.c, --sq-hold: N19) */
	/* (bit 22 was K8's --pvr-lock-batch, disc 108; removed 2026-10-29: no gain over the hold) */
	DC_AB2_NATIVE_TS = 1u << 22, /* the structure's transparent pieces by K1's fused body (dc_xbox_native.c,
	                                dc_transparent_structure_sh4.S, --native-transparent-structure: N44) */
	DC_AB2_TRANSPARENT_HIDDEN = 1u << 19, /* the structure's hidden transparent pieces left out (dc_transparent_hidden.c,
	                                         --transparent-hidden: N44's second design; no branch held bit 19) */
	DC_AB2_TRANSPARENT_HIDDEN_BLOCKERS = 1u << 2, /* with it: its blocker stage too, its portal stage alone without
	                                                 (no live branch holds bit 2: old ones' scratch prefetch) */
};
#ifdef HALO_DC_AB
extern unsigned int dc_ab_flags2;
#define DC_AB2(flag) (dc_ab_flags2 & (flag))
#else
#define DC_AB2(flag) 0
#endif

/* port: (small-wins, 2026-10-29) DC_AB2's 32 bits are all taken or held
(bits 13-15, 18 and 23 collided across branches), so a third word:
dc_ab_flags3, the windows' last field (flags3, 0 where a window has none).
Every new switch takes a bit of this word, none of DC_AB2's; the the maintainer
session's table of the slots (a branch's own bit may move here before it
merges, with no rebuild of a disc already built):
   0 collision log off      1 antenna math          2 clear quad
   3 fade by matrix (small-wins, N30)
   4 N18's pass lean        5 N27's view reject     6 N13's occlusion cache
   7 N24 (held)             8 N32's animation seek  9 N26's structure sweeps
  11 N6's hill boundary in one batch
  14 N33's GEOM version 2
and the next free bit after them is 15 */
enum
{
	DC_AB3_ITEM_INDEX = 1u << 0,        /* N67 K1: the per-tick item scan from the kept item slots, not a walk of every header (game_engine.c) */
	DC_AB3_COLLISION_LOG_OFF = 1u << 0, /* the collision usage log not kept (collision_usage.c) */
	/* (the --small-wins-7-ab build's bits, 2026-11-02: that build reads these four words as its own, the other A/B
	sets' bits unread in it) */
	DC_AB3_OCCLUSION_BATCH = 1u << 0,   /* N57 G1a and G1b: an object's known blockers before a ray (render_objects.c) */
	DC_AB3_MATERIAL_SLOT = 1u << 1,     /* N53 S1: environment_drawn and _note by a table, not a modulo search (dc_xbox_native.c) */
	DC_AB3_DIGEST_PREFETCH = 1u << 2,   /* N58 A: the resting digest asks for its block's lines ahead (dc_resting.h) */
	/* (the --structure-list-ab build's bit, likewise) */
	DC_AB3_STRUCTURE_LIST = 1u << 0,    /* N48: the structure's draws' set-up kept by material across frames (dc_xbox_native.c) */
	/* (the --sound-items-ab build's bits, likewise: N50's sound items, dc_aica_sound.c, dsound_sdl.c) */
	DC_AB3_SOUND_CACHE_DMA = 1u << 0,   /* N50 F: the sound cache's loads by the G2 DMA, not the store queues */
	DC_AB3_SOUND_GAINS = 1u << 2,       /* N50 D: a voice's gains made again only when what they are made from changed */
	DC_AB3_SOUND_SETTLE = 1u << 3,      /* N50 B: the settling unit after a sound's data remembered by its state */
	DC_AB3_SOUND_UPDATE_20 = 1u << 4,   /* N50 C: the sound thread's update every 20 ms, woken by a new sound, idle voices skipped */
	DC_AB3_SOUND_LONG_LEAD = 1u << 1,   /* N50 K: an ADPCM voice's data written up to the ring less an eighth ahead */
	DC_AB3_SOUND_CLOCK_ONLY = 1u << 5,  /* N97 PROBE (--sound-ceiling-ab): every voice moved on by the clock, no
	                                       channel, feeding, position read or command: the SH-4's floor under an ARM7
	                                       driver (silent; never a play build) */
	DC_AB3_SOUND_ARM7 = 1u << 6,        /* A2: the rings' writes and the channels' commands as ops to our ARM7 driver
	                                       (dc_aica_sound.c) */
	DC_AB3_SOUND_GRID = 1u << 7,        /* SND2: with C, the update's deadlines 20 ms apart (dsound_sdl.c) */
	DC_AB3_SOUND_IDLE_ONCE = 1u << 10,  /* SND2: only C's idle voice stopped once, at the 10 ms rate (dsound_sdl.c) */
	DC_AB3_SOUND_HALF = 1u << 11,       /* SND2: with C, today's 10 ms clock, every other update left out unless a new
	                                       sound signalled (dsound_sdl.c) */
	DC_AB3_SOUND_CLOSE = 1u << 12,      /* SND2: with the half rate, no update left out while a stream holds under 80 ms
	                                       queued (dsound_sdl.c) */
	DC_AB3_SOUND_GRID_30 = 1u << 9,     /* SND2: the grid's deadlines 30 ms apart, C's real rate (dsound_sdl.c) */
	DC_AB3_SOUND_PROMPT = 1u << 8,      /* SND2: with the grid, a new sound's wake followed by thd_pass (dsound_sdl.c) */
	/* (the --small-wins-n131-ab build's bits, likewise: N131's SKY and HVB) */
	DC_AB3_SKY_STRIPS = 1u << 0,        /* SKY: the sky dome and cloud deck as TA strips (dc_sky_dome.c, dc_sky_clouds.c) */
	DC_AB3_HV_BIRTH_PREFILTER = 1u << 1, /* HVB: a decal birth's meshlets by their vertices' outcodes first (dc_xbox_native.c) */
	/* (the --small-wins-8-ab build's bits, likewise) */
	DC_AB3_LIGHTS_ONCE = 1u << 0,       /* N57 G2: a light's colour and bounding sphere made once a frame (object_lights.c) */
	DC_AB3_SPHERE_MEMO = 1u << 1,       /* N58 C: collision_bsp_test_sphere's answers kept by their inputs (collision_bsp.c) */
	DC_AB3_MARKER_MEMO = 1u << 2,       /* N58 E: a marker found by a model's name kept for the next ask (models.c) */
	/* (the --pair-emit-ab build's bits, likewise) */
	DC_AB3_PAIR_EMIT = 1u << 0,         /* N59: a structure meshlet's lightmap and base passes by one loop (dc_pvr.c) */
	/* (the --specular-skip-ab build's bits, likewise) */
	DC_AB3_SPECULAR_SKIP = 1u << 0,     /* SL: the specular lightmap pass the device leaves out not called (structure_render.c) */
	/* (the --n72-ab build's bits, likewise: N72's and N75's small wins, an internal note) */
	DC_AB3_SMALL_COPIES = 1u << 1,      /* the game's small constant memcpy and memset inline (cseries.h: its bit by
	                                       number there, keep the two the same) */
	DC_AB3_RELATIVE_ONCE = 1u << 2,     /* a model's relative node matrices once a frame (models.c: its bit by number) */
	/* (the --matrix-unrolled-ab build's bits, likewise: N100 K1, and N75's relative once at its N72 bit) */
	DC_AB3_MATRIX_UNROLLED = 1u << 3,   /* matrix4x3_multiply unrolled, the same bits (matrix_math.c) */
	/* (the --static-light-memo-ab build's bit, likewise) */
	DC_AB3_STATIC_LIGHT_MEMO = 1u << 0, /* N88 L1: an object's light from the lightmap under it kept by its inputs
	                                       (object_lights.c) */
	/* (the --view-tiles-kept-ab build's bit, likewise) */
	DC_AB3_VIEW_TILES_KEPT = 1u << 0,   /* N87: each TA buffer's views' tile matrices kept, not written each scene (dc_pvr.c) */
	/* (the --hud-run-copy-ab build's bit, likewise) */
	DC_AB3_HUD_RUN_COPY = 1u << 0,      /* N52 #12: a kept HUD entry's quads copied as one run (dc_native_hud.c) */
	/* (the --nav-meter-off-ab build's bit, likewise) */
	DC_AB3_NAV_METER_OFF = 1u << 0,     /* phase NAV: a nav point's distance readout not drawn (hud_nav_points.c) */
	/* (the --meter-bake-cache-ab build's bit, likewise) */
	DC_AB3_METER_BAKE_CACHE = 1u << 0,  /* phase MG (the --meter-bake-cache-ab build's bit, likewise): a meter's bake kept and patched
	                                       by the levels between its old value and its new (dc_xbox_native.c) */
	/* (the --hud-text-quads-ab build's bit, likewise) */
	DC_AB3_HUD_TEXT_QUADS = 1u << 0,    /* N90 (N87's H1): a HUD string's quads kept and drawn again (dc_xbox_native.c) */
	/* (the --occlusion-still-ab build's bit, likewise) */
	DC_AB3_OCCLUSION_STILL = 1u << 0,   /* N94 H0: a hidden object kept hidden while nothing it is made of has moved
	                                       (render_objects.c) */
	/* (the --walk-kept-ab build's bit, likewise) */
	DC_AB3_WALK_KEPT = 1u << 0,         /* N93 (N92's K): a view's walk of a structure meshlet inside it kept (dc_walk_kept.c) */
	/* (the --walk-kept-big-ab build's bit, likewise: --walk-kept on in both windows) */
	DC_AB3_WALK_KEPT_BIG = 1u << 0,     /* phase KS: walk-kept's tables twice the size (dc_walk_kept.c) */
	/* (the --pvr-table-fog-ab build's bit, likewise) */
	DC_AB3_PVR_TABLE_FOG = 1u << 0,     /* N111: the structure's atmospheric fog by the PVR's fog table (dc_xbox_native.c) */
	DC_AB3_FK_RANGE_TWO = 1u << 1,      /* N111's R: the range transforms without fog, two in flight (dc_floor_kernel.c) */
	/* (the --meshlet-boxes-ab build's bit, likewise) */
	DC_AB3_MESHLET_BOXES = 1u << 0,     /* N103: a structure meshlet boxed outside the view not transformed (dc_xbox_native.c) */
	DC_AB3_NEAR_BY_VERTEX = 1u << 1,    /* N103: a near meshlet with no vertex behind the plane walked by the front walk
	                                       (the --near-by-vertex-ab build's bit too) */
	DC_AB3_FOG_LAZY = 1u << 0,          /* N104: the planar fog's colours only for the positions the runs use (the
	                                       --fog-lazy-ab build's bit) */
	DC_AB3_FOG_FOLD_TABLE = 1u << 2,    /* N103: the fog fold's planar test by summed-area tables (dc_xbox_native.c) */
	/* (the --still-nodes-ab build's bit, likewise) */
	DC_AB3_STILL_NODES = 1u << 0,       /* N107 N1: a still object's node matrices kept (objects.c) */
	/* (the --still-fixtures-ab build's bit, likewise) */
	DC_AB3_STILL_FIXTURES = 1u << 0,    /* phase FS's FT: a still light fixture's type update and device export not
	                                       run (objects.c) */
	/* (the --occlusion-large-objects-ab build's bit, likewise) */
	DC_AB3_OCCLUSION_LARGE_OBJECTS = 1u << 0, /* phase OT: the object occlusion test (D23) for objects up to a radius of
	                                       10, not 2.5 (render_objects.c) */
	/* (the --occlusion-merged-spheres-ab build's bit, likewise) */
	DC_AB3_OCCLUSION_MERGED_SPHERES = 1u << 0, /* phase OTA: a vehicle's merged sphere tested as its parts (render_objects.c) */
	/* (the --bounds-first-ab build's bit, likewise) */
	DC_AB3_BOUNDS_FIRST = 1u << 0,      /* N107 (upstream OpenCE c4872c5e, 61fb747b): collision's object loops ask the bounds
	                                       cache before marking an object (collisions.c) */
	/* (the --camo-refraction-ab build's bit, likewise) */
	DC_AB3_CAMO_REFRACTION = 1u << 0,   /* phase CAMO: a camouflaged model drawn with the frame behind it
	                                       (dc_camo_refraction.c, dc_xbox_native.c's camouflage_refraction_pass) */
	/* (the --camo-copy-ab build's bits: the refraction (DC_AB3_CAMO_REFRACTION) and the copy's ways) */
	DC_AB3_CAMO_COPY_ONLY = 1u << 1,     /* the copy made, today's rim drawn */
	DC_AB3_CAMO_COPY_NONE = 1u << 2,     /* the refraction drawn, nothing copied */
	DC_AB3_CAMO_COPY_NO_WRITE = 1u << 3, /* read, the texture not written */
	DC_AB3_CAMO_COPY_SMALL = 1u << 4,    /* a quarter of the reads */
	DC_AB3_CAMO_COPY_CACHED = 1u << 5,   /* the reads through the operand cache */
	/* (the --touch-marks-ab build's bits, likewise) */
	DC_AB3_TOUCH_MARKS = 1u << 0,       /* phase W: a resting object no getter reached skipped without its block's digest
	                                       (dc_resting.c) */
	DC_AB3_TOUCH_BACKOFF = 1u << 1,     /* phase W2: an object whose updates keep changing it not digested for a few
	                                       ticks (dc_resting.c) */
	/* (the --decals-life-scale-ab build's bit, likewise) */
	DC_AB3_DECALS_LIFE_SCALE = 1u << 0, /* phase DSP's D1: the decals' shared life times --decals-life-scale at 3-4
	                                       views (decals.c) */
	/* (the --flares-prep-off-ab build's bit, likewise) */
	DC_AB3_FLARES_PREP_OFF = 1u << 0,   /* N106 FS: the flares' parameters not made where they are not drawn (object_lights.c) */
	/* (the --sky-skip-ab build's bit, likewise) */
	DC_AB3_SKY_SKIP = 1u << 0,          /* DAM1 (the project plan D96): the listed maps' sky not drawn, the view cleared to its
	                                       mean colour (render_sky.c) */
	DC_AB3_GEOM_PIECES = 1u << 0,       /* phase G1: a structure block's pieces' table read (the --geom-pieces-ab build's
	                                       bit; dc_xbox_native.c) */
	DC_AB3_HV = 1u << 0,                /* phase HV2: a view in a baked box passes over the structure meshlets its cell's set
	                                       drops (the --hv-ab build's bit; dc_xbox_native.c) */
	DC_AB3_HV_PIECES = 1u << 0,         /* phase HPB: a view in a baked box of HVPS passes over the pieces its cell's piece set
	                                       drops (the --hv-pieces-ab build's bit; dc_xbox_native.c) */
	/* (phase BD280's A/B builds: --sky-strip-deck-ab, --shield-band-ab, --water-ripple-ab, one bit each, likewise) */
	DC_AB3_SKY_STRIP_DECK = 1u << 0,    /* the sky's ring strip (D203) and cloud deck (D204) drawn (dc_sky_dome.c, render_sky.c) */
	DC_AB3_SHIELD_BAND = 1u << 0,       /* the shield family's band composite (D200) drawn (dc_xbox_native.c) */
	DC_AB3_WATER_RIPPLE = 1u << 0,      /* the water's ripple passes (D201) drawn (dc_xbox_native.c) */
	/* (PROBE, phase N121, --probe-define HALO_DC_PROBE_N121_AB: disc 280's runtime defaults, each switched OFF in the
	windows that name it; flags 0 is 280's default program) */
	DC_AB3_N121_RING_OFF = 1u << 0,     /* the sky's ring strip (D203) not drawn (dc_sky_dome.c) */
	DC_AB3_N121_DECK_OFF = 1u << 1,     /* the cloud deck (D204) not drawn (render_sky.c) */
	DC_AB3_N121_BAND_OFF = 1u << 2,     /* the shield band composite (D200) not accepted (dc_xbox_native.c) */
	DC_AB3_N121_WATER_OFF = 1u << 3,    /* the water's ripple passes (D201) not drawn (dc_xbox_native.c) */
	DC_AB3_N121_GLOWS_OFF = 1u << 4,    /* a held weapon's flare-only lights (D194) not kept (object_lights.c, render.c) */
	DC_AB3_N121_C1_OFF = 1u << 5,       /* the composite's own kept tile array (D199) not used (dc_pvr.c) */
	DC_AB3_N121_ZBIAS_OFF = 1u << 6,    /* the decal z bias (D193) not applied (dc_xbox_pvr.c) */
	DC_AB3_N121_HV_OFF = 1u << 7,       /* HV's sets (D202) not read (dc_xbox_native.c) */
	DC_AB3_FUSED_VIEW = 1u << 0,        /* phase V: stage 1's view and glass shapes by the fused transparent body (the
	                                       --transparent-fused-view-ab build's bit; dc_xbox_native.c) */
	/* (the --fp-hide-ab build's bit, likewise) */
	DC_AB3_FP_HIDE = 1u << 0,           /* FPH: the first person's arms and weapon not drawn at --fp-hide-views views or more;
	                                       still posed every tick and frame (first_person_weapons.c) */
	/* (FPX's probe, the --fp-parts-ab build's bits beside FPH's: one part of the first person left out at a time) */
	DC_AB3_FP_HIDE_ARMS = 1u << 1,      /* FPX: the arms' object-view not drawn (first_person_weapons.c) */
	DC_AB3_FP_HIDE_WEAPON = 1u << 2,    /* FPX: the weapon's object-view not drawn (first_person_weapons.c) */
	DC_AB3_FP_HIDE_SCREENS = 1u << 3,   /* FPX: the first person's transparent parts (the counter's screens) not submitted
	                                       (models.c, render_model_parts_compiled) */
	DC_AB3_FP_POSE_FROZEN = 1u << 4,    /* FPX: the first person's per-view pose (first_person_weapon_build_node_matrices) not
	                                       made: the last one drawn again. A probe's window only: not exact */
	/* (the --fp-live-1view-ab build's bit) */
	DC_AB3_FP_LIVE_1VIEW = 1u << 0,     /* phase FPR2: at 1 view the redesigned first person's live-lit geometry (its levels 3
	                                       and 4, the converter's --trim-fp-redesign-live-1view twin) in place of its baked one
	                                       (first_person_weapons.c) */
	DC_AB3_FP_FADE_ONCE = 1u << 7,      /* S1's fade once a piece (the --fp-fade-once-ab build's bit; dc_xbox_native.c) */
	DC_AB3_FP_GROUP = 1u << 6,          /* S1's grouped draw: a view's screen pieces drawn together (the --fp-group-ab build's
	                                       bit; dc_xbox_native.c) */
	DC_AB3_FP_LEAN = 1u << 5,           /* S1: a first-person chicago screen piece's group by the lean path, from its record's
	                                       kept fused words (the --fp-lean-ab build's bit; rasterizer_xbox_transparent_geometry.c,
	                                       dc_xbox_native.c) */
	DC_AB3_KEPT_LAZY = 1u << 0,         /* N105: a model meshlet's crossing triangles' clip space for their corners only
	                                       (the --kept-lazy-ab build's bit; dc_xbox_native.c) */
	DC_AB3_NEAR_CORNERS = 1u << 0,      /* NC1: a structure meshlet's crossing triangles' clip space for their corners only
	                                       (the --near-corners-ab build's bit; dc_xbox_native.c) */
	DC_AB3_CROSSINGS_KERNEL = 1u << 0,  /* NC2: the structure's kept crossings' geometry once for every pass (the
	                                       --crossings-kernel-ab build's bit; dc_xbox_native.c) */
	DC_AB3_PORTAL_HULLS = 1u << 0,      /* VH: the walk's links and portal hulls in assembly (the --portal-kernel-ab build's
	                                       bits; dc_visibility.c) */
	DC_AB3_VISIBILITY_PRUNE = 1u << 1,  /* VP: a cluster reached inside a region it was entered with is not walked again */
	DC_AB3_BOUNDS_WALK = 1u << 0,       /* BW: the bounds walk, one clip rectangle a cluster (the --bounds-walk-ab build's bit;
	                                       dc_visibility.c) */
	DC_AB3_DETAIL_LAZY = 1u << 0,       /* D1+D3: the detail map's runs cut first in assembly, its keys for their positions
	                                       only (the --detail-lazy-ab build's bit; dc_xbox_native.c) */
	DC_AB3_PARTICLE_RUNS = 1u << 0,     /* phase DUDP's DP: a particle system type's particles of one state as one sprite
	                                       build a view (the --particle-runs-ab build's bit; particle_systems.c) */
	DC_AB3_CONTRAIL_STRIP = 1u << 0,    /* phase DUDP: a contrail's triangles as one TA strip (the --contrail-strip-ab
	                                       build's bit; dc_xbox_native.c) */
	DC_AB3_UNLIT_RUNS = 1u << 0,        /* phase DUDP's DU: a run of adjacent dynamic unlit draws of one shader by one
	                                       set-up (the --unlit-runs-ab build's bit; rasterizer_transparent_geometry.c) */
	/* (the --split-lod-scale-ab build's bit, likewise) */
	DC_AB3_SPLIT_LOD_SCALE = 1u << 0,   /* phase L (the project plan D92): a 3-4-view view's models at 0.7 of their size on the
	                                       screen when their geometry is chosen (dc_pvr.c, governor_apply) */
	/* (the --lean-small-ab build's bit, likewise) */
	DC_AB3_LEAN_SMALL = 1u << 0,        /* phase S: a plain object's draw by the short path (render_objects.c, models.c,
	                                       dc_xbox_native.c) */
	DC_AB3_LEAN_ONE_LOOP = 1u << 1,     /* phase S: with it, the lean draw in render_object's one loop, not after the view's
	                                       lighting loop (render_objects.c) */
	DC_AB3_LEAN_LOOPS_ONLY = 1u << 2,   /* phase S: with it, the two loops alone, every draw the general path's
	                                       (render_objects.c) */
	/* (the --small-wins-20-ab build's bits, likewise: an internal note step 20) */
	DC_AB3_FRUSTUM_CAMERA_ONCE = 1u << 0, /* 19a: the cluster frustums' camera part once a view (structure_visibility.c) */
	DC_AB3_OBJECTS_WALKED_ONCE = 1u << 1, /* 19b: the clusters' object and light lists walked once a frame (structure_visibility.c) */
	/* (the --small-wins-22-ab build's bits, likewise: an internal note step 22) */
	DC_AB3_TRANSPARENT_EMPTY_FAST = 1u << 0, /* E7: T0's empty test's corners and verdicts cheaper (dc_xbox_native.c) */
	DC_AB3_OCCLUSION_EIGHT = 1u << 1,   /* O2: a seen object retested one frame in eight, not four (render_objects.c) */
	DC_AB3_POPCOUNT_INLINE = 1u << 2,   /* P1: the surface masks' popcount inline, not __popcountsi2 (structure_visibility.c) */
	/* (the --occlusion-grid-64-ab build's bit, likewise: phase OG) */
	DC_AB3_OCCLUSION_GRID_64 = 1u << 0, /* the occlusion test's grid table 64 slots a view, not 16 (render_objects.c) */
	/* (the --n76-ab build's bits, likewise: N76's small wins, an internal note) */
	DC_AB3_GROUPS_PIPELINED = 1u << 0,  /* N76 1: the model groups' matrices by pairs, scheduled (dc_floor_kernel_sh4.S) */
	DC_AB3_INT16_TWO = 1u << 1,         /* N76 4: dc_native_transform_int16 two vertices in flight (dc_native.c) */
	DC_AB3_N76_NEAR_WALK_TWO = 1u << 2, /* N76 5: --near-walk-two (N51's near walk, its tests as values) */
	/* (the --opus-small-ab build's bits, likewise: an internal note) */
	DC_AB3_SPHERE_WALK = 1u << 0,       /* N58 D: a sphere inside a kept larger one walked over its kept tree (collision_bsp.c) */
	DC_AB3_NEAR_WALK_TWO = 1u << 1,     /* N51's near walk with its tests as values (dc_floor_kernel_sh4.S) */
	DC_AB3_LIT_CACHE = 1u << 2,         /* N49 F3: the lit memo kept from one frame to the next (dc_xbox_native.c) */
	/* (the --native-flares-ab build's bits, likewise) */
	DC_AB3_NATIVE_FLARES = 1u << 0,     /* N45: the lens flares' sprites drawn natively, their occlusion tests that draw nothing
	                                       skipped (rasterizer_xbox_widgets.c, dc_xbox_native.c) */
	DC_AB3_FLARE_OCCLUSION = 1u << 1,   /* N45: flares hidden behind walls, a structure ray every fourth frame (rasterizer_lights.c) */
	/* (the --split-effects-ab build's bits, likewise) */
	DC_AB3_SPLIT_CONES = 1u << 0,       /* N62: the structure's additive pieces beyond the cone distance not drawn at 3 or 4 views
	                                       (dc_xbox_native.c) */
	DC_AB3_SPLIT_FLARES = 1u << 1,      /* N62: the lens flares not drawn at 3 or 4 views (render.c) */
	/* (the --cuts-ab build's further bits: the 3-4-view cuts of an internal note) */
	DC_AB3_SPLIT_GLOW = 1u << 2,        /* cut 2: the structure's marked wall glows not drawn at 3 or 4 views (structure_visibility.c) */
	DC_AB3_SPLIT_DETAIL = 1u << 3,      /* cut 3: no detail pass at 3 or 4 views, its mean folded into the base pass (dc_xbox_native.c) */
	DC_AB3_SPLIT_FP = 1u << 4,          /* cut 5: the first person's coarser mesh at 3 or 4 views (first_person_weapons.c) */
	DC_AB3_ANTENNA_MATH = 1u << 1,      /* an antenna's update with its spring's power made once an update and the
	                                       segment's turn from its vector (antenna.c) */
	DC_AB3_CLEAR_QUAD = 1u << 2,        /* a depth clear's rectangle drawn as one quad (dc_xbox_pvr.c) */
	DC_AB3_FADE_KERNEL = 1u << 3,       /* the transparent distance fade's three planes by fipr (dc_xbox_native.c) */
	DC_AB3_STRUCTURE_SWEEPS = 1u << 9,  /* the environment's passes drawn from the view's runs, recorded once
	                                       (structure_render.c, --structure-sweeps: N30's row 9) */
	DC_AB3_STRUCTURE_EMPTY_DRAWS = 1u << 10, /* with the sweeps: the native passes' empty draws left out
	                                            (structure_render.c, --structure-empty-draws) */
	DC_AB3_TRANSPARENT_VIEW_REJECT = 1u << 5, /* an interleaved transparent recipe's triangle wholly beyond an edge
	                                             of its view's rectangle left out before it is clipped or sent
	                                             (dc_native.c, dc_xbox_native.c, --transparent-view-reject: N27;
	                                             disc 120 and Boarding Action's had it as DC_AB2 bit 23) */
	DC_AB3_PVR_PASS_LEAN = 1u << 4,     /* dc_pvr's work a pass made small: validate's accept in a few lines, a
	                                       state's header compiled once a frame (dc_pvr.c, --pvr-pass-lean: N18;
	                                       disc 118 was built with it as DC_AB2's bit 23) */
	DC_AB3_DECALS_SHARED_LIFE = 1u << 31, /* a decal's life shared by the local players (decals.c, N42 find 2) */
	DC_AB3_NATIVE_DECALS = 1u << 30,    /* the decals drawn from the retained list (rasterizer_xbox_decals.c, dc_decals.c: N42) */
	DC_AB3_KING_BATCH = 1u << 11,       /* King of the Hill's boundary, its edges in one submit (game_engine_king.c) */
	DC_AB3_HIDDEN_SKY = 1u << 7,          /* the sky's model left out of a view where no sky face can show
	                                       (render_sky.c, dc_visibility.c: N24's walk and N17's rays) */
	DC_AB3_HIDDEN_SKY_RAYS = 1u << 13,    /* with it: the faces the walk leaves tried by rays (an approximation) */
	DC_AB3_NATIVE_SKY = 1u << 20,         /* the sky's parts drawn from their records (render_sky.c,
	                                       dc_xbox_native.c: N38) */
	DC_AB3_SKY_STRIP_REJECT = 1u << 21,   /* with the native sky: its strip parts' off-view triangles left out
	                                       before they are clipped or sent (dc_xbox_native.c: N38 part 2) */
	DC_AB3_SKY_TRIANGLE_VERDICT = 1u << 22, /* an interleaved transparent draw's triangles' verdict once for every
	                                       pass (dc_native.c, dc_xbox_native.c: N38 part 2) */
	DC_AB3_SKY_JOINED_KEPT = 1u << 23,    /* the native sky's joined strips kept with its record (N38 part 2) */
	DC_AB3_ITEM_RECORDS = 1u << 24,       /* a structure generic item's group draw replaced by its record's rows and the
	                                       draw (rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c: N38 part 2) */
	DC_AB3_SCENERY_CULL = 1u << 24,       /* far, small or see-through scenery left out of the rendered objects, with
	                                       hysteresis (render_objects.c: the scenery cull; the bit is its A/B set's own) */
	DC_AB3_SCENERY_RECORDS = 1u << 24,    /* static scenery drawn from records: found from lists made once a map, its
	                                       node matrices kept (render_objects.c, models.c: N67's lever S; the bit is
	                                       its A/B set's own) */
	DC_AB3_OCCLUSION_BLOCKERS = 1u << 12, /* a cached blocker tested from a kept copy of its plane and polygon
	                                       (collision_bsp.c, render_objects.c: N17's blocker checks) */
	DC_AB3_TELEPORTER_INDEX = 1u << 29, /* the teleporter source flags found from a list made once, not by a walk of every
	                                       netgame flag for each player each tick (game_engine.c, --teleporter-index) */
	DC_AB3_SETUP_ONCE = 1u << 15,       /* each draw's set-up once a frame (dc_xbox_pvr.c, rasterizer_xbox_transparent_geometry.c,
	                                       --setup-once-a-frame: N35) */
	DC_AB3_LIGHTS_SKIP = 1u << 16,      /* the dynamic lights' structure passes (built, sorted, walked, sending nothing) not
	                                       made (structure_render.c, --lights-skip: N43 find E) */
	DC_AB3_GLYPH_CACHE = 1u << 17,      /* the text's character cache texture counted, not checksummed, and converted and
	                                       uploaded by the rows written (dc_xbox_pvr.c, --glyph-cache: N52 find 1) */
	DC_AB3_CROSSHAIR_STAGGER = 1u << 18, /* the player's name under the crosshair found every other frame a view (game_engine.c,
	                                       --crosshair-stagger: N52 find 2, the user's yes 2026-10-30, tier 2) */
	DC_AB3_NAV_STAGGER = 1u << 19,      /* a nav point's line of sight tested every other frame (hud_nav_points.c,
	                                       --nav-stagger: N52 find 3, tier 2) */
	/* (phase N39, build.py --resting-ab: bits 25-28) */
	DC_AB3_RESTING_SKIP = 1u << 25,     /* an object at rest not updated (dc_resting.c, objects.c, items.c) */
	DC_AB3_DARK_LIGHTS = 1u << 26,      /* a light the renderer would colour black not refreshed in the partition
	                                       (object_lights.c) */
	DC_AB3_UNIT_ILLUMINATION = 1u << 27, /* the units' ambient and self illumination not computed (units.c) */
	DC_AB3_UNIT_VECTORS = 1u << 28,     /* a unit's vectors found valid last time not tested again (units.c) */
	DC_AB3_OCCLUSION_CACHE = 1u << 6,   /* the occlusion test's slots held in sets, a game's objects not evicting each
	                                       other (render_objects.c, N17 after N31's find) */
	DC_AB3_GEOM_V2 = 1u << 14,          /* a GEOM version-2 structure meshlet's positions transformed once
	                                       (dc_xbox_native.c, phase N33); else drawn as version 1 */
	DC_AB3_FK_TWO = 1u << 8,           /* a model's plain transform with two vertices in flight
	                                       (dc_floor_kernel_sh4.S, --fk-two-in-flight: phase N51) */
	/* (bits are shared between the A/B sets: a set's code reads its own bits under its own HALO_DC_..._AB define) */
	DC_AB3_SKY_PANORAMA = 1u << 22,      /* the sky drawn as its baked texture on a dome (dc_sky_dome.c, render_sky.c:
	                                       --sky-panorama, N65) */
	DC_AB3_FOG_KERNEL_PIPELINED = 1u << 29, /* the planar fog's kernel two vertices at a time in two loops
	                                       (dc_fog_kernel_pipelined_sh4.S, --fog-kernel-pipelined: N47) */
	DC_AB3_FP_FACING = 1u << 8,         /* a first-person meshlet the converter marks as facing away left
	                                       untransformed when every triangle faces away (dc_xbox_native.c,
	                                       --fp-facing: N61's F1) */
	DC_AB3_FP_BAKED = 1u << 9,          /* a quarter-view first-person part drawn from its baked twin: its shade
	                                       times a tint, no light loop (dc_xbox_native.c, --fp-baked: N61) */
	/* (the far-scenery task, build.py --far-cover-ab: its own set's bits) */
	DC_AB3_FAR_COVER = 1u << 0,         /* a cover-sized scenery model's cover-safe far geometry drawn, not tier B's
	                                       twin (models.c; the map converted with --trim-far-cover twin) */
	DC_AB3_LOD_HYSTERESIS = 1u << 1,    /* a model's level chosen with hysteresis (models.c, --lod-hysteresis) */
	/* (the --present-hide-ab build's bit) */
	DC_AB3_PRESENT_HIDE = 1u << 0,      /* a view's preparation before its first draw, which waits for the last
	                                       view's list DMA (render.c, --present-hide: N67's W) */
	DC_AB3_FP_SCREEN = 1u << 10,        /* the first person's screen from its records: a numeric shader's by its digit,
	                                       a piece's second pass from its first's vertices (--fp-screen: N67's TF) */
	DC_AB3_FP_STENCIL = 1u << 11,       /* a first-person transparent's two stencil passes drawn once, as the Xbox
	                                       (--fp-stencil: fp-screen-meters.md, part 2) */
};
#ifdef HALO_DC_AB
extern unsigned int dc_ab_flags3;
#define DC_AB3(flag) (dc_ab_flags3 & (flag))
#else
#define DC_AB3(flag) 0
#endif

/* port: (2026-11-04) a fourth word: dc_ab_flags4, the windows' field after
flags3 (0 where a window has none). DC_AB's bit 31 and DC_AB2's 13-15 and 18
were the last free bits of the first three, and DC_AB3's are shared between
A/B sets; each switch here has a bit of its own, so any of them may share
a disc. The slots:
   0 N44's self-illumination   1 N44's composites
   2 the flag's quick packing  3 its hoisted lookups   4 its native draw
   5 its two cuts (coarse cloth, half-rate update)
   6 N67's lever T (the batch) 7 N67's T0 (the empty groups)
   8-10 N69's glows (quizzical-zhukovsky-72e769: beams, air, walls)
   11 N69's small pieces casting no blocker ray
   12 N71's fog fold (bit 9 on its branch, where N69's glows were not yet merged)
and the next free bit after them is 13 (each switch's own enum below,
with its commit) */
/* (DC_AB4 slots) */
enum
{
	DC_AB4_SELF_ILLUMINATION = 1u << 0, /* the Xbox's self-illumination order and its plasma (dc_xbox_native.c,
	                                       --self-illumination-ab: N44) */
};
enum
{
	DC_AB4_TRANSPARENT_COMPOSITE = 1u << 1, /* a sampled transparent shader drawn from its composite
	                                           (dc_xbox_native.c, --transparent-composite-ab: N44) */
};
enum
{
	/* (the CTF flag's draw, --flag-ab) */
	DC_AB4_FLAG_QUICK = 1u << 2,  /* N62's option 2 (--flag-quick) */
	DC_AB4_FLAG_HOIST = 1u << 3,  /* option 3 (--flag-hoist) */
	DC_AB4_FLAG_NATIVE = 1u << 4, /* option 1 (--flag-native, with option 2's bit) */
	DC_AB4_FLAG_CUTS = 1u << 5,   /* options 4 and 5 (--flag-coarse, --flag-half-rate) */
};
enum
{
	/* (phase FL, an internal note: the CTF flag on native paths, --flag-fl-ab) */
	DC_AB4_FLAG_UPDATE_KERNEL = 1u << 6, /* FLU: the cloth's points by one loop a flag (--flag-update-kernel) */
	DC_AB4_FLAG_DRAW_NATIVE = 1u << 7,   /* FLD: the cloth drawn from a record made once a frame (--flag-draw-native) */
};
enum
{
	/* (the structure's marked transparent pieces left out: structure_visibility.c, --glow-bake-ab, N69; the
	converter's --trim-glow-beams, --trim-glow-hide and --trim-glow-bake mark them) */
	DC_AB4_GLOW_BEAMS = 1u << 8,  /* the cones as beams (their unused triangles left out) */
	DC_AB4_GLOW_AIR = 1u << 9,    /* the invisible pieces (or, sizing, those in the air) left out */
	DC_AB4_GLOW_WALLS = 1u << 10, /* the glows on walls left out (what the bake saves) */
	DC_AB4_TH_BLOCKER_LEAST = 1u << 11, /* N44's hidden test: a unit of fewer triangles than
	                                       --transparent-hidden-blocker-least casts no ray (dc_transparent_hidden.c,
	                                       --transparent-hidden-blocker-least-ab: N69) */
	DC_AB4_FOG_FOLD = 1u << 12, /* a planar fog map's meshlet the plane cannot reach folded by its key
	                              (dc_xbox_native.c, --fog-fold-ab: N71) */
};
enum
{
	/* (bit 13 left for N73, the structure's draws, designed at the same time) */
	DC_AB4_TRANSPARENT_SHORT = 1u << 14, /* N74's transparent draws on a short path (--transparent-short-ab) */
	DC_AB4_MIP_DROP = 1u << 15, /* N82: the largest mip level left out at 3-4 views (--mip-drop-ab, dc_xbox_pvr.c) */
};
enum
{
	/* (bits 16-18 left for the tasks of 2026-11-11 beside it: S, D1, A2, S1; SW3, 2026-11-25: 16 is SW1's, 17 SW2's) */
	DC_AB4_MODEL_LIGHTS_REF = 1u << 16, /* phase SW3, SW1: a model record's lights by reference (--model-lights-ref-ab) */
	DC_AB4_MEMSET_MOVCA = 1u << 17,     /* phase SW3, SW2: memset and memcpy fill whole lines by movca.l (--memset-movca-ab) */
	DC_AB4_MODEL_ROUTINE = 1u << 19, /* phase M: the models' floor draws by one lean loop (dc_xbox_native.c's
	                                    model_routine_draw, dc_pvr.c's dc_pvr_floor_pass_quick; --model-routine-ab) */
};
enum
{
	/* (phase VMU, an internal note: what the dev profiler and the match scores cost, the
	A/B windows --vmu-profiler-ab and --vmu-scores-ab; dc_vmu_profiler.c, dc_vmu_scores.c) */
	DC_AB4_VMU_PROFILER = 1u << 20, /* the profiler records and draws on the VMU */
	DC_AB4_VMU_SCORES = 1u << 21,   /* the scores are read and drawn on the VMUs */
};
enum
{
	/* (phase GL, an internal note: the structure's glass panes by a kept set-up, their three
	sub-draws from one geometry pass, --glass-short-ab) */
	DC_AB4_GLASS_SHORT = 1u << 24,
	/* (phase GW, an internal note: a glass unit judged by its pieces' rays and a
	glass group that would send nothing left before its set-up, --glass-panes-rays-ab) */
	DC_AB4_GLASS_PANES_RAYS = 1u << 25,
	/* (phase GW's second item: a model's glass group, the Warthog's windshield, the powerups' glass, the needler's
	crystals, by GL's kept set-up, --model-glass-short-ab) */
	DC_AB4_MODEL_GLASS_SHORT = 1u << 26,
	/* (and a model's small generic or chicago group, the light fixtures' cones, the plasma grenade's decal, by the same
	keep, --model-transparent-short-ab: FO1-T, CAR's FC) */
	DC_AB4_MODEL_TRANSPARENT_SHORT = 1u << 27,
	/* (phase FO, an internal note: M, the static light memo in sets of two,
	--light-memo-ways-ab; O, an object whose model has transparent parts on the lean path, --small-objects-lean-ab) */
	DC_AB4_LIGHT_MEMO_WAYS = 1u << 28,
	DC_AB4_SMALL_OBJECTS_LEAN = 1u << 29,
	DC_AB4_SMALL_OBJECTS_ENV = 1u << 30,
	/* (phase FO3: a pickup under 8 pixels drawn as a small square of its colour, --fo3-ab) */
	DC_AB4_SMALL_PICKUPS = 1u << 31,
	/* (phase DCL, an internal note: a layer's decals of a cluster by one native pass, the sphere and
	set tests, the run's state and the emit in one loop, --decals-native-ab; DC_AB5 has no bit free on every branch
	(14 is on two unmerged ones), 13 is free in DC_AB4 on all of them) */
	DC_AB4_DECALS_NATIVE = 1u << 13,
	/* (phase DCL2, an internal note: the pass stages a cut quad's triangles with the run's,
	--decals-native-clip-ab; 18 is free in DC_AB4 on every branch) */
	DC_AB4_DECALS_NATIVE_CLIP = 1u << 18,
	/* (phase N134's small wins, --sw4-ab: CK, the bench's line timing by one TMU2 read a line change (dc_bench.c), 23
	free on every branch; PS, the PVR states compared by words (dc_pvr.c), 22 (also the unmerged DCO sizing's) */
	DC_AB4_BENCH_CLOCK = 1u << 23,
	DC_AB4_PVR_STATE_WORDS = 1u << 22,
};
#ifdef HALO_DC_AB
extern unsigned int dc_ab_flags4;
#define DC_AB4(flag) (dc_ab_flags4 & (flag))
#else
#define DC_AB4(flag) 0
#endif
#ifdef HALO_DC_PACING_HOLD
/* phase N132B (build.py --pacing-hold, dc_pvr.c): whether the last frame was one scene (1 view and the menus), where the display
holds 30 and the game's throttle waits for no vertical blank before present (main.c) */
extern volatile int dc_pvr_pacing_hold;
#endif

/* port: (2026-11-15) a fifth word: dc_ab_flags5, the windows' field after flags4 (0 where a window has none), DC_AB4
being full. The slots (the maintainer's split): 0-7 phase VH's, 8-15 phase MG's, 16 phase VC's */
enum
{
	/* (phase MG, an internal note: the model groups D137's keep refused, each kind on it:
	a shader with extra layers (the overshield's shield), a numeric one (the floor plasma rifle's gauge), a lit one
	(the door blinkers); and the keep's slots 4 -> 12 over one pool of sub-draws; --model-transparent-more-ab) */
	/* (phase TG, an internal note: the transparent groups' lean path, --transparent-lean-ab;
	bit 0, VH's unused) */
	DC_AB5_TRANSPARENT_LEAN = 1u << 0,
	/* (its long A/B's closing null: a window that differs from the baseline's by a bit nothing reads) */
	DC_AB5_TRANSPARENT_LEAN_NULL = 1u << 1,
	/* (phase LM, build.py --corpse-ray-keep-ab: a corpse's missed bone ray kept within one relaxation call; bit 3 is also
	HV4's, which no build with this A/B reads) */
	DC_AB5_CORPSE_RAY_KEEP = 1u << 3,
	/* (phase HV4, build.py --hv4-ab MODE: the extras' switches as A/B windows: bit 3 --hv-clusters (C1), bit 4 --hv-decals (C3a),
	bit 5 --hv-open-walk (VW); bit 7 the closing null, read by nothing) */
	DC_AB5_HV_CLUSTERS = 1u << 3,
	DC_AB5_HV_DECALS = 1u << 4,
	DC_AB5_HV_OPEN_WALK = 1u << 5,
	DC_AB5_HV4_NULL = 1u << 7,
	DC_AB5_MODEL_TRANSPARENT_SLOTS = 1u << 8,
	DC_AB5_MODEL_TRANSPARENT_LAYERS = 1u << 9,
	DC_AB5_MODEL_TRANSPARENT_NUMERIC = 1u << 10,
	DC_AB5_MODEL_TRANSPARENT_LIT = 1u << 11,
	/* (phase AO, N124's find: the crosshair name's line of sight tested last, --aim-order-ab; and its walk of the PVS left
	out when no biped could pass, --aim-players (game_engine.c find_closest_player_index)) */
	DC_AB5_AIM_ORDER = 1u << 12,
	DC_AB5_AIM_PLAYERS = 1u << 13,
	/* (phase CF, build.py --frustum-kernel-ab: the rendered clusters' frustums by the conservative kernel) */
	DC_AB5_FRUSTUM_KERNEL = 1u << 14,
	/* (phase GP, an internal note: a structure glass pane's sub-draws drawn whole,
	--glass-pane-whole-ab; bit 6, the maintainer's: 3-5 HV4's, 2 and 14 taken on other branches) */
	DC_AB5_GLASS_PANE_WHOLE = 1u << 6,
	/* (phase PSK, an internal note: a particle system's sprites built by one loop of records,
	--particle-native-ab, bit 15; a light volume's sprites once a frame and drawn natively, --light-volume-native-ab,
	bit 2 (N125's probe bit, retired; the maintainer's, 2026-11-24)) */
	DC_AB5_PARTICLE_NATIVE = 1u << 15,
	DC_AB5_LIGHT_VOLUME_NATIVE = 1u << 2,
	/* (PROBE, phase N125, retired: the portal walk left out for the camera cluster's PVS, HALO_DC_PROBE_PVS_WALK_AB;
	its bit is light volume native's since PSK, and the probe no longer builds since BD285's merge) */
	DC_AB5_PVS_WALK = 1u << 2,
	/* (phase VC's lever D, an internal note: lruv_cache_verify's walk over every block left out,
	--lruv-verify-lean-ab; the window's bit is the walk OFF) */
	DC_AB5_LRUV_VERIFY_LEAN = 1u << 16,
	/* (a meter on a model's vertices by their positions alone, --meter-vertex-lean-ab: dc_xbox_native.c's
	meter_model_draw; the plasma pistol's and plasma rifle's gauges) */
	DC_AB5_METER_VERTEX_LEAN = 1u << 17,
	/* (the first person's glass by its reflection's sub-draw alone, --fp-glass-one-pass; and its glass with the parts
	linked to it as one flat colour at 3-4 views, --fp-see-through-flat: the held needler's needles; --needles-ab) */
	DC_AB5_FP_GLASS_ONE_PASS = 1u << 18,
	DC_AB5_FP_SEE_THROUGH_FLAT = 1u << 19,
	/* (phase LDB, an internal note: the light fixtures drawn natively, a slot a step:
	LD2 --flare-lights-off-ab, LD1 --inert-fixtures-ab, LD3 --native-fixtures-ab, LD4 its doubles) */
	DC_AB5_FLARE_LIGHTS_OFF = 1u << 20,
	DC_AB5_INERT_FIXTURES = 1u << 21,
	DC_AB5_NATIVE_FIXTURES = 1u << 22,
	DC_AB5_FIXTURE_DOUBLES = 1u << 23,
	/* (the held weapons' glows, build.py --held-weapon-flares-ab: a weapon's flare-only lights keep their flares at 2-4
	views while a unit holds it; object_lights.c) */
	DC_AB5_HELD_WEAPON_FLARES = 1u << 24,
	/* (its variants' windows: C, the holder's view only with no light objects (--held-weapon-flares-fp); and the
	lights made with no flares, the decomposition's) */
	DC_AB5_HELD_WEAPON_FLARES_FP = 1u << 25,
	DC_AB5_HELD_WEAPON_LIGHTS_ONLY = 1u << 26,
	/* (phase R1, an internal note: King of the Hill's fence by a short path, its quads made once a
	hill and only those in the view's frustum sent, --king-fence-native-ab) */
	DC_AB5_KING_FENCE_NATIVE = 1u << 27,
	/* (phase WPB's C1, build.py --composite-tile-slot-ab: each TA buffer's five kept tile arrays, a composite's texture
	scene in its own (dc_pvr.c view_tiles)) */
	DC_AB5_COMPOSITE_TILE_SLOT = 1u << 28,
	/* (phase BAE2, build.py --far-versions-ab: a map's far versions drawn in place of what they replace,
	structure_visibility.c) */
	DC_AB5_FAR_VERSIONS = 1u << 29,
	/* (the lens flares' draw made lean, --flares-lean: the first-person weapon's projection entered once for a run of
	a view's first-person flares, a repeated texture not set again (rasterizer_lights.c), a sprite's rotation in single
	precision (rasterizer_xbox_widgets.c); windows of --held-weapon-flares-ab) */
	DC_AB5_FLARES_LEAN = 1u << 31,
	/* (M, --held-weapon-flares-markers: E's flares with no light objects, each view submitting the flares of every held
	weapon it sees from the weapon's markers, its own first-person weapon's as C does; object_lights.c) */
	DC_AB5_HELD_WEAPON_FLARES_MARKERS = 1u << 30,
};
/* port: phase LDB (an internal note): the light fixtures' census (device_light_fixtures.c), built
with LD1's and LD3's switches; INERT_FIXTURES says whether an inert fixture sleeps (LD1) */
#if defined(HALO_DC_INERT_FIXTURES) || defined(HALO_DC_INERT_FIXTURES_CHECK) || defined(HALO_DC_INERT_FIXTURES_AB)
#define DC_FIXTURES_CENSUS_BUILT 1
#define DC_INERT_FIXTURES_BUILT 1
#if defined(HALO_DC_INERT_FIXTURES_AB)
#define DC_INERT_FIXTURES (DC_AB5(DC_AB5_INERT_FIXTURES) != 0)
#else
#define DC_INERT_FIXTURES 1
#endif
#endif
/* (LD3, build.py --native-fixtures: an inert fixture drawn as level dressing, its housing a static member of SB's merged
draw, its cone's group submitted from it (render_objects.c, models.c); LD4, --fixture-doubles: a second inert fixture
at the same place with the same definition draws its cone alone) */
#if defined(HALO_DC_NATIVE_FIXTURES) || defined(HALO_DC_NATIVE_FIXTURES_AB)
#ifndef DC_FIXTURES_CENSUS_BUILT
#define DC_FIXTURES_CENSUS_BUILT 1
#endif
#define DC_NATIVE_FIXTURES_BUILT 1
#if defined(HALO_DC_NATIVE_FIXTURES_AB)
#define DC_NATIVE_FIXTURES (DC_AB5(DC_AB5_NATIVE_FIXTURES) != 0)
#define DC_FIXTURE_DOUBLES (DC_AB5(DC_AB5_FIXTURE_DOUBLES) != 0)
#elif defined(HALO_DC_LN_AB)
/* (phase LN's A/B: LD3 is LN-H's, by window) */
extern unsigned int dc_ln_flags;
#define DC_NATIVE_FIXTURES ((dc_ln_flags & 1u) != 0)
#define DC_FIXTURE_DOUBLES 0
#else
#define DC_NATIVE_FIXTURES 1
#ifdef HALO_DC_FIXTURE_DOUBLES
#define DC_FIXTURE_DOUBLES 1
#else
#define DC_FIXTURE_DOUBLES 0
#endif
#endif
#endif
/* port: (phase LN, an internal note; N207's design, an internal note section 5)
build.py --light-fixtures-housing (on by default since 2026-12-15): LN-H, LD3 (--native-fixtures) with SB's merged draw
taking a member under a fog screen as the model path takes it (model_approximated: drawn without it), dc_xbox_native.c;
--light-fixtures-native adds LN-C (off), an inert fixture's cone by the view body from its world, normals and lengths
prepared once (DC_LN_CONE_BUILT: dc_xbox_native.c, rasterizer_xbox_transparent_geometry.c). --ln-ab BITS: one ELF whose
A/B windows set them (dc_ln_flags: bit 0 LN-H, 1 LN-C) */
#if defined(HALO_DC_LN_AB)
extern unsigned int dc_ln_flags;
#define DC_LN_BUILT 1
#define DC_LN_CONE_BUILT 1
#define DC_LN_HOUSING ((dc_ln_flags & 1u) != 0)
#define DC_LN_CONE ((dc_ln_flags & 2u) != 0)
#elif defined(HALO_DC_LIGHT_FIXTURES_NATIVE)
#define DC_LN_BUILT 1
#define DC_LN_HOUSING 1
#ifdef HALO_DC_LN_NO_CONE
#define DC_LN_CONE 0
#else
#define DC_LN_CONE_BUILT 1
#define DC_LN_CONE 1
#endif
#else
#define DC_LN_HOUSING 0
#define DC_LN_CONE 0
#endif

#ifdef HALO_DC_AB
extern unsigned int dc_ab_flags5;
#define DC_AB5(flag) (dc_ab_flags5 & (flag))
#else
#define DC_AB5(flag) 0
#endif
#ifdef HALO_DC_PROBE_N140
/* PROBE (phase N140, an internal note; --probe-define HALO_DC_PROBE_N140, never a play
build): cheaper per-view content at 3 and 4 views only, each a bit of dc_n140_flags, read where the view count is 3 or
more. With --ab and --ab-interleave, dc_bench.c's windows set it (their flags5 word, moved here, so no other A/B reads
it); HALO_DC_PROBE_N140_FORCE=MASK sets it from the start (the picture sheets' Flycast runs) */
enum
{
	DC_N140_LOD_HALF = 1u << 0, /* L5: the models' level-of-detail scale 0.5 in place of D92's 0.7 */
	DC_N140_FLAT_WIDE = 1u << 1, /* F2: a model lit as one colour under twice today's pixels (48 px radius) */
	DC_N140_PICKUP_16 = 1u << 2, /* S16: FO3's square for a loose pickup under 16 level-of-detail pixels (8 today) */
	DC_N140_FAR_15 = 1u << 3, /* FW: the structure's far pass (vertex-lit, D186) from 15 wu in place of 25 */
	DC_N140_FAR_PLAYERS_OUT = 1u << 4, /* PB (a bound, not a candidate): a biped under 40 px not drawn */
	DC_N140_ITEMS_OUT = 1u << 5, /* IB (a bound): a loose item (no parent) not drawn */
	DC_N140_PICKUP_40 = 1u << 6, /* S40: FO3's square up to 40 px (a stand-in's cost: the bound of a one-quad item) */
	DC_N140_SHIELDS_OUT = 1u << 7, /* SH (a bound): a unit's modifier (the shield's flare) not drawn */
	DC_N140_HELD_OUT = 1u << 8, /* HW (a bound): an item another object holds (a player's weapon) not drawn */
	/* (the kinds' table, the user's 2026-11-28 deliverable: each kind removed at 3-4 views as a measuring device, not a
	proposal; PT a reduction: every other particle) */
	DC_N140_STRUCT_NEAR_OUT = 1u << 9, /* the structure's meshlets nearer than 8 wu (their nearest point) */
	DC_N140_STRUCT_MID_OUT = 1u << 10, /* 8 to 25 wu */
	DC_N140_STRUCT_FAR_OUT = 1u << 11, /* 25 wu and beyond (the vertex-lit far pass's) */
	DC_N140_STRUCT_TRANSPARENT_OUT = 1u << 12, /* the structure's transparent pieces (glass, additive panels) */
	DC_N140_PLAYERS_OUT = 1u << 13, /* living bipeds, with what they hold */
	DC_N140_BODIES_OUT = 1u << 14, /* dead bipeds */
	DC_N140_VEHICLES_OUT = 1u << 15,
	DC_N140_SCENERY_OUT = 1u << 16, /* scenery (SB's merged members too) */
	DC_N140_FP_OUT = 1u << 17, /* the first person */
	DC_N140_PARTICLES_OUT = 1u << 18, /* particles (their last frame drawn set, as N135's window) */
	DC_N140_PARTICLES_HALF = 1u << 19, /* PT: every other particle, by index */
	DC_N140_SYSTEMS_OUT = 1u << 20, /* particle systems and contrails */
	DC_N140_DECALS_OUT = 1u << 21,
	DC_N140_SKY_OUT = 1u << 22,
	DC_N140_HUD_OUT = 1u << 23, /* interface_draw_screen */
#ifdef HALO_DC_PROBE_N143
	/* PROBE (phase N143, an internal note; with HALO_DC_PROBE_N140's windows): decals and
	the structure's see-through surfaces at 3-4 views */
	DC_N143_DECAL_RANGE_HALF = 1u << 24, /* DR5: a decal's range (per radius, nearest, farthest) times 0.5 */
	DC_N143_DECAL_RANGE_70 = 1u << 25, /* DR7: the same times 0.7 */
	DC_N143_DECAL_STAGE_SMALL = 1u << 26, /* DS (tier 1, every view count): the decals' stage 16 quads, not 96 */
	DC_N143_GLASS_FAR_ONE = 1u << 27, /* GF: a structure glass pane past N143_GLASS_FAR wu: its first sub-draw only */
	DC_N143_GLASS_FAR_OUT = 1u << 28, /* GO (a bound): a structure glass pane past N143_GLASS_FAR wu not drawn */
	DC_N143_GLASS_FAR_LAST = 1u << 29, /* GL: the same pane by its last sub-draw only */
#endif
#if defined(HALO_DC_PROBE_N168) && !defined(HALO_DC_PROBE_N143) && !defined(HALO_DC_PROBE_N148)
	/* PROBE (phase N168, an internal note; with HALO_DC_PROBE_N140's windows): the
	gameplay kinds' cheaper forms at 3-4 views. FA a cut; FH and HA measuring devices for a half-rate first person and
	HUD (drawn in every other frame a view, by the frame's and the view's parity: the cost of the half not drawn; the
	equivalent sends the kept half again, counted apart); ML a cut */
	DC_N168_FP_ARMS_OUT = 1u << 24, /* FA: the first person's arms not drawn (the weapon is) */
	DC_N168_FP_ALTERNATE = 1u << 25, /* FH: the first person drawn in every other frame a view */
	DC_N168_HUD_ALTERNATE = 1u << 26, /* HA: interface_draw_screen in every other frame a view */
	DC_N168_MODEL_LIGHTS_OUT = 1u << 27, /* ML: no point light (muzzle, impacts, plasma) on a model, the first person's kept */
#endif
#if defined(HALO_DC_PROBE_N170) && !defined(HALO_DC_PROBE_N168) && !defined(HALO_DC_PROBE_N143) && \
	!defined(HALO_DC_PROBE_N148)
	/* PROBE (phase N170, an internal note; with HALO_DC_PROBE_N140's windows): the quiet frame's
	bounds at 3-4 views */
	DC_N170_DEVICES_OUT = 1u << 24, /* devices (machines, controls, light fixtures) not drawn */
#endif
};
#if defined(HALO_DC_PROBE_N170) && !defined(HALO_DC_PROBE_N168) && !defined(HALO_DC_PROBE_N143) && \
	!defined(HALO_DC_PROBE_N148)
/* (N170's "everything out": every kind N140 can remove at 3-4 views, so what is left is the views' fixed work and the
tick; "everything but the first person and the HUD" beside it) */
#define DC_N170_ALL_OUT (DC_N140_STRUCT_NEAR_OUT | DC_N140_STRUCT_MID_OUT | DC_N140_STRUCT_FAR_OUT | \
	DC_N140_STRUCT_TRANSPARENT_OUT | DC_N140_PLAYERS_OUT | DC_N140_BODIES_OUT | DC_N140_VEHICLES_OUT | \
	DC_N140_SCENERY_OUT | DC_N140_FP_OUT | DC_N140_PARTICLES_OUT | DC_N140_SYSTEMS_OUT | DC_N140_DECALS_OUT | \
	DC_N140_SKY_OUT | DC_N140_HUD_OUT | DC_N140_ITEMS_OUT | DC_N170_DEVICES_OUT)
#define DC_N170_ALL_BUT_FP_HUD (DC_N170_ALL_OUT & ~(DC_N140_FP_OUT | DC_N140_HUD_OUT))
#endif
#if defined(HALO_DC_PROBE_N168)
extern volatile unsigned long halo_dc_frames_presented;
#endif
#define DC_N140_OBJECT_KINDS (DC_N140_PLAYERS_OUT | DC_N140_BODIES_OUT | DC_N140_VEHICLES_OUT | DC_N140_SCENERY_OUT)
#define DC_N140_STRUCT_BANDS (DC_N140_STRUCT_NEAR_OUT | DC_N140_STRUCT_MID_OUT | DC_N140_STRUCT_FAR_OUT)
extern unsigned int dc_n140_flags;
#define DC_N140(flag) ((dc_n140_flags & (flag)) != 0)
#endif
/* PROBE (phase N148, an internal note; --probe-define HALO_DC_PROBE_N148 with HALO_DC_PROBE_N140,
never a play build): N140's kinds and reductions read from 2 views (DC_N140_MIN_VIEWS), and the cuts made at 3-4 views
only tried at 2 views, as reductions in dc_n140_flags's bits 24-28 (N143's, which an N148 build does not define). A
2-view view keeps the vertical field (N114: 224 px a unit at 2 and 4 views), so each is a 4-view view's look per object */
#if defined(HALO_DC_PROBE_N148) && defined(HALO_DC_PROBE_N140) && !defined(HALO_DC_PROBE_N143)
#define DC_N140_MIN_VIEWS 2
enum
{
	DC_N148_LOD_70 = 1u << 24, /* L2: D92's level-of-detail scale 0.7 at 2 views */
	DC_N148_FAR_ZONES_HALF = 1u << 25, /* FZ: the far structure's zone distances times 0.5 at 2 views, as at 3-4 */
	DC_N148_SMOKE_HALF = 1u << 26, /* IS2: D226's impact smoke at half its count at 2 views */
	DC_N148_CASINGS_OUT = 1u << 27, /* CA2: the shell casings not made at 2 views, as at 3-4 (--drop-casings) */
};
#define DC_N148_AT2(flag) (DC_N140(flag) && main_get_window_count() == 2)
#else
#define DC_N140_MIN_VIEWS 3
#define DC_N148_AT2(flag) 0
#endif

#ifdef HALO_DC_PROBE_N153
/* PROBE (phase N153, an internal note; --probe-define HALO_DC_PROBE_N153, never a play build):
the 1-view render's candidates, each a bit of dc_n153_flags. With --ab and --ab-interleave, dc_bench.c's windows set it
(their flags5 word, moved here, so no other A/B reads it); HALO_DC_PROBE_N153_FORCE=MASK sets it from the start */
enum
{
	DC_N153_TRIM = 1u << 0, /* HT: an effect quad drawn over its texture's non-zero box only (dc_xbox_native.c) */
	DC_N153_TRIM_OCT = 1u << 1, /* HT8: the same box with its corners cut on the diagonals (6 triangles, not 2) */
	DC_N153_COMPOSITE_HALF_RATE = 1u << 2, /* CR: a composite rendered every 6th frame, not every 3rd (tier 2) */
	DC_N153_TRIM_MASK = 1u << 3, /* HT-L: HT's box from a mask made as the texture loads (no texel read at a draw) */
};
extern unsigned int dc_n153_flags;
#define DC_N153(flag) ((dc_n153_flags & (flag)) != 0)
#endif

#ifdef HALO_DC_PROBE_N171
/* PROBE (phase N171, an internal note; --probe-define HALO_DC_PROBE_N171, never a play build): the
3-4-view rules read at 2 views. A set bit lowers that rule's view count to 2 (DC_N171_VIEWS); the A/B windows set dc_n171_flags
(ab_slice_flags). With no bit set every rule is main's */
enum
{
	DC_N171_D1 = 1u << 0, /* D273: loose equipment not occlusion-tested (render_objects.c) */
	DC_N171_BH = 1u << 1, /* D274: no bullet holes (effects.c) */
	DC_N171_PT = 1u << 2, /* D276: particle thinning (render_particles.c) */
	DC_N171_BL = 1u << 3, /* D277: settled bodies at their least level (models.c) */
	DC_N171_ML = 1u << 4, /* D278: no point light on models (object_lights.c; at 4 views today) */
	DC_N171_EV = 1u << 5, /* D284: occlusion tests left out where they seldom hide (render_objects.c; OEV2) */
};
extern unsigned int dc_n171_flags;
#define DC_N171_VIEWS(flag, views) ((dc_n171_flags & (flag)) ? 2 : (views))
#else
/* phase R2 (the project plan D283; the user, 2026-12-08): the five rules read at 2 views. Each is its own build switch (build.py's
HALO_DC_R2_Dnnn, on with the rule's own switch, `--no-NAME-2v` bisects); a rule without its macro keeps its 3-4-view range */
#ifdef HALO_DC_R2_D273
#define DC_N171_D1_2V 1
#else
#define DC_N171_D1_2V 0
#endif
#ifdef HALO_DC_R2_D274
#define DC_N171_BH_2V 1
#else
#define DC_N171_BH_2V 0
#endif
#ifdef HALO_DC_R2_D276
#define DC_N171_PT_2V 1
#else
#define DC_N171_PT_2V 0
#endif
#ifdef HALO_DC_R2_D277
#define DC_N171_BL_2V 1
#else
#define DC_N171_BL_2V 0
#endif
#ifdef HALO_DC_R2_D278
#define DC_N171_ML_2V 1
#else
#define DC_N171_ML_2V 0
#endif
/* phase OEV2 (the project plan D-next (OEV2), 2026-12-13; N188): D284's OEV at 2 views, on with OEV, `--no-occlusion-ev-2v` bisects;
--oev2v-ab sets it by A/B window (dc_oev2v_flags; OEV2V_AB_NULLS every window a null) */
#if defined(HALO_DC_OEV2V_AB)
extern unsigned int dc_oev2v_flags;
#define DC_N171_EV_2V (dc_oev2v_flags != 0)
#elif defined(HALO_DC_R2_D284)
#define DC_N171_EV_2V 1
#else
#define DC_N171_EV_2V 0
#endif
#define DC_N171_VIEWS(flag, views) (flag##_2V ? 2 : (views))
#endif

/* port: (phase GT, an internal note; the user, 2026-12-10) four rules at 3-4 views, each its own switch:
build.py --glass-flat (A1: a structure glass pane one flat translucent colour by a short path, dc_xbox_native.c's
dc_native_glass_flat_draw), --glass-off (A2: structure glass not drawn; pictures and readings only), --own-body-least (B: the
view's own dead body at its least level, models.c) and --particle-quarter (C: a particle not of a weapon's effect 1 in 4 at twice
its radius, render_particles.c). --gt-ab: one ELF whose A/B windows set them (dc_gt_flags; GT_NULLS every window a null) */
/* port: (phase DV, an internal note; N175) a dead local player's view, waiting to respawn: DV-F frozen
(build.py --dead-view-freeze, tier 4) or DV-L lean (--dead-view-lean, tier 2-3), every view count, both off until the user's
word. --dv-ab: one ELF whose A/B windows set them (dc_dv_flags; DV_AB_NULLS every window a null). render.c keeps the per-view
state; dc_pvr.c narrows a frozen view's scene to its HUD band; models.c puts a lean view's objects at their least level */
/* (DV-B, build.py --dead-view-black, tier 4: the view fades to black over DV_BLACK_RAMP_TICKS from the death, then no world is
drawn for it until the respawn, only the HUD's message block over black; --dvb-ab: its A/B windows) */
#if defined(HALO_DC_DV_AB) || defined(HALO_DC_DVB_AB)
enum
{
	DC_DV_FREEZE = 1u << 0,
	DC_DV_LEAN = 1u << 1,
	DC_DV_BLACK = 1u << 2,
};
extern unsigned int dc_dv_flags;
#define DC_DEAD_VIEW_BUILT 1
#define DC_DEAD_VIEW_FREEZE ((dc_dv_flags & DC_DV_FREEZE) != 0)
#define DC_DEAD_VIEW_LEAN ((dc_dv_flags & DC_DV_LEAN) != 0)
#define DC_DEAD_VIEW_BLACK ((dc_dv_flags & DC_DV_BLACK) != 0)
#elif defined(HALO_DC_DEAD_VIEW_FREEZE) || defined(HALO_DC_DEAD_VIEW_LEAN) || defined(HALO_DC_DEAD_VIEW_BLACK) || defined(HALO_DC_PROBE_DV_TRACE)
/* (HALO_DC_PROBE_DV_TRACE, a probe define: DV built with both off, its deaths and respawns printed: the pictures' live side) */
#define DC_DEAD_VIEW_BUILT 1
#ifdef HALO_DC_DEAD_VIEW_FREEZE
#define DC_DEAD_VIEW_FREEZE 1
#else
#define DC_DEAD_VIEW_FREEZE 0
#endif
#ifdef HALO_DC_DEAD_VIEW_LEAN
#define DC_DEAD_VIEW_LEAN 1
#else
#define DC_DEAD_VIEW_LEAN 0
#endif
#ifdef HALO_DC_DEAD_VIEW_BLACK
#define DC_DEAD_VIEW_BLACK 1
#else
#define DC_DEAD_VIEW_BLACK 0
#endif
#endif
#ifdef DC_DEAD_VIEW_BUILT
/* (render.c: set while the view being drawn is a lean dead view, or a frozen one's HUD band; the band in screen rows, -1 none,
read by dc_pvr_view; each local player's HUD message band, view rows, kept by hud_messaging.c each frame it draws) */
extern int dc_dead_view_lean_now, dc_dead_view_hud_only;
extern short dc_dead_view_band_y0, dc_dead_view_band_y1;
extern short dc_dead_view_hud_band[4][2], dc_dead_view_hud_block[4][2]; /* (the count's line; the message block) */
extern int dc_dead_view_black_now; /* (DV-B: the frozen view's box is black; set with dc_dead_view_hud_only) */
extern int dc_dead_view_fade_now; /* (DV-B: the fade's alpha, 0-255, over the world just drawn; 0 none) */
extern unsigned long dc_dead_view_counts[6]; /* drawn alive, held, frozen, lean, fading, black: view-frames */
#endif

#if defined(HALO_DC_GT_AB)
enum
{
	DC_GT_GLASS_FLAT = 1u << 0,
	DC_GT_GLASS_OFF = 1u << 1,
	DC_GT_OWN_BODY_LEAST = 1u << 2,
	DC_GT_PARTICLE_QUARTER = 1u << 3,
};
extern unsigned int dc_gt_flags;
#define DC_GT(flag) ((dc_gt_flags & (flag)) != 0)
#define DC_GLASS_FLAT_BUILT 1
#define DC_GLASS_FLAT DC_GT(DC_GT_GLASS_FLAT)
#define DC_GLASS_OFF DC_GT(DC_GT_GLASS_OFF)
#define DC_OWN_BODY_LEAST_BUILT 1
#define DC_OWN_BODY_LEAST DC_GT(DC_GT_OWN_BODY_LEAST)
#define DC_PARTICLE_QUARTER_BUILT 1
#define DC_PARTICLE_QUARTER DC_GT(DC_GT_PARTICLE_QUARTER)
#ifdef HALO_DC_SMALL_GLASS_PASS
/* (phase SGP in a GT A/B build: as below, so the A/B builds with SGP on, main's default) */
#define DC_SMALL_GLASS_BUILT 1
#ifdef HALO_DC_SMALL_GLASS_START
extern volatile int halo_dc_small_glass_mode;
#else
#define halo_dc_small_glass_mode 1
#endif
#endif
#else
#if defined(HALO_DC_GLASS_FLAT) || defined(HALO_DC_GLASS_OFF) || defined(HALO_DC_SMALL_GLASS_PASS)
#define DC_GLASS_FLAT_BUILT 1
#endif
#ifdef HALO_DC_SMALL_GLASS_PASS
/* (phase SGP, build.py --small-glass-pass: a small object's transparent parts as one flat pass; the glass flat records, GT's, are
noted for models too) */
#define DC_SMALL_GLASS_BUILT 1
/* (phase SGP: the pass's mode. On by default, a constant 1; an A/B build (build.py --small-glass-start N) has the one binary's
start-up variable, render_objects.c) */
#ifdef HALO_DC_SMALL_GLASS_START
extern volatile int halo_dc_small_glass_mode;
#else
#define halo_dc_small_glass_mode 1
#endif
#endif
#ifdef HALO_DC_GLASS_FLAT
#define DC_GLASS_FLAT 1
#else
#define DC_GLASS_FLAT 0
#endif
#ifdef HALO_DC_GLASS_OFF
#define DC_GLASS_OFF 1
#else
#define DC_GLASS_OFF 0
#endif
#ifdef HALO_DC_OWN_BODY_LEAST
#define DC_OWN_BODY_LEAST_BUILT 1
#define DC_OWN_BODY_LEAST 1
#else
#define DC_OWN_BODY_LEAST 0
#endif
#ifdef HALO_DC_PARTICLE_QUARTER
#define DC_PARTICLE_QUARTER_BUILT 1
#define DC_PARTICLE_QUARTER 1
#else
#define DC_PARTICLE_QUARTER 0
#endif
#endif

/* port: (phases FT and IS, an internal note; N199's, an internal note) build.py
--fixtures-touch (FT: an inert light fixture asleep on its touch mark and its header's flags and cluster, not the digest of
its block: device_light_fixtures.c) and --item-spawn-once (IS: the item spawns' periods and game-type match made once a
game, each tick only the game time against the periods: game_engine.c). --ftis-ab: one ELF whose A/B windows set them
(dc_ftis_flags: bit 0 FT, bit 1 IS; FTIS_AB_NULLS every window a null) */
#if defined(HALO_DC_FTIS_AB)
extern unsigned int dc_ftis_flags;
#define DC_FIXTURES_TOUCH ((dc_ftis_flags & 1u) != 0)
#define DC_ITEM_SPAWN_ONCE ((dc_ftis_flags & 2u) != 0)
#else
#if defined(HALO_DC_FIXTURES_TOUCH)
#define DC_FIXTURES_TOUCH 1
#else
#define DC_FIXTURES_TOUCH 0
#endif
#if defined(HALO_DC_ITEM_SPAWN_ONCE)
#define DC_ITEM_SPAWN_ONCE 1
#else
#define DC_ITEM_SPAWN_ONCE 0
#endif
#endif

/* port: (phase KS, an internal note; N192's KS, DI and LC, an internal note on
n192-object-fixed-cost; N205's RO2+, an internal note on n205-objects-line-fights) build.py
--object-setup-kept (KS: an object's view-independent set-up kept across views, dc_xbox_native.c), --item-runs (DI:
loose items of one definition in a view drawn as a run), --lit-colours-kept (LC: a record's lit colours kept for the
frame) and --node-matrices-kept (RO2+: the relative node matrices kept by object and frame, models.c). --ks-ab BITS: one
ELF whose A/B windows set them (dc_ks_flags: bit 0 KS, 1 DI, 2 LC, 3 RO2+; the build's others on in every window;
KS_AB_NULLS every window a null) */
#if defined(HALO_DC_KS_AB)
enum
{
	DC_KS_OBJECT_SETUP_KEPT = 1u << 0,
	DC_KS_ITEM_RUNS = 1u << 1,
	DC_KS_LIT_COLOURS_KEPT = 1u << 2,
	DC_KS_NODE_MATRICES_KEPT = 1u << 3,
};
extern unsigned int dc_ks_flags;
#define DC_OBJECT_SETUP_KEPT ((dc_ks_flags & DC_KS_OBJECT_SETUP_KEPT) != 0)
#define DC_ITEM_RUNS ((dc_ks_flags & DC_KS_ITEM_RUNS) != 0)
#define DC_LIT_COLOURS_KEPT ((dc_ks_flags & DC_KS_LIT_COLOURS_KEPT) != 0)
#define DC_NODE_MATRICES_KEPT ((dc_ks_flags & DC_KS_NODE_MATRICES_KEPT) != 0)
#else
#if defined(HALO_DC_OBJECT_SETUP_KEPT)
#define DC_OBJECT_SETUP_KEPT 1
#else
#define DC_OBJECT_SETUP_KEPT 0
#endif
#if defined(HALO_DC_ITEM_RUNS)
#define DC_ITEM_RUNS 1
#else
#define DC_ITEM_RUNS 0
#endif
#if defined(HALO_DC_LIT_COLOURS_KEPT)
#define DC_LIT_COLOURS_KEPT 1
#else
#define DC_LIT_COLOURS_KEPT 0
#endif
#if defined(HALO_DC_NODE_MATRICES_KEPT)
#define DC_NODE_MATRICES_KEPT 1
#else
#define DC_NODE_MATRICES_KEPT 0
#endif
#endif

/* port: (small-wins rows 18-20, N220's FC, RX-E and RX-F: an internal note on n220-model-draw-by-stage)
build.py --fp-one-shade (FC: a first-person block of one shade byte drawn with that byte's colour as the pass's constant,
dc_xbox_native.c), --native-multiply-unrolled (RX-E: dc_native_matrix_multiply by an SH-4 kernel in GCC's own order,
dc_native_multiply_sh4.S) and --render-multiply-ftrv (RX-F: the render-side 4x3 multiplies by ftrv, matrix_math.c's
matrix4x3_multiply_render). --rx-ab BITS: one ELF whose A/B windows set them (dc_rx_flags: bit 0 FC, 1 RX-E, 2 RX-F;
the build's others on in every window; RX_AB_NULLS every window a null) */
#if defined(HALO_DC_RX_AB)
enum
{
	DC_RX_FP_ONE_SHADE = 1u << 0,
	DC_RX_NATIVE_MULTIPLY_UNROLLED = 1u << 1,
	DC_RX_RENDER_MULTIPLY_FTRV = 1u << 2,
};
extern unsigned int dc_rx_flags;
#define DC_FP_ONE_SHADE ((dc_rx_flags & DC_RX_FP_ONE_SHADE) != 0)
#define DC_NATIVE_MULTIPLY_UNROLLED ((dc_rx_flags & DC_RX_NATIVE_MULTIPLY_UNROLLED) != 0)
#define DC_RENDER_MULTIPLY_FTRV ((dc_rx_flags & DC_RX_RENDER_MULTIPLY_FTRV) != 0)
#else
#if defined(HALO_DC_FP_ONE_SHADE)
#define DC_FP_ONE_SHADE 1
#else
#define DC_FP_ONE_SHADE 0
#endif
#if defined(HALO_DC_NATIVE_MULTIPLY_UNROLLED)
#define DC_NATIVE_MULTIPLY_UNROLLED 1
#else
#define DC_NATIVE_MULTIPLY_UNROLLED 0
#endif
#if defined(HALO_DC_RENDER_MULTIPLY_FTRV)
#define DC_RENDER_MULTIPLY_FTRV 1
#else
#define DC_RENDER_MULTIPLY_FTRV 0
#endif
#endif

/* port: (phase FB, an internal note; N185's two flip-wall fixes, an internal note on
n185-pvr-wall) build.py --flip-buffer (FB: AB, D227, at 2-4 views for a view whose TA is still busy as it begins,
dc_pvr.c's ab_scene_wanted) and --composite-due (CD: a transparent composite, D48, made only when due at 2-4 views, the
refresh 1 view has, dc_xbox_native.c's dc_native_composites_render). --fb-ab: one ELF whose A/B windows set them
(dc_fb_flags; FB_AB_NULLS every window a null) */
#if defined(HALO_DC_FB_AB)
enum
{
	DC_FB_FLIP_BUFFER = 1u << 0,
	DC_FB_COMPOSITE_DUE = 1u << 1,
};
extern unsigned int dc_fb_flags;
#define DC_FLIP_BUFFER_BUILT 1
#define DC_FLIP_BUFFER ((dc_fb_flags & DC_FB_FLIP_BUFFER) != 0)
#define DC_COMPOSITE_DUE_BUILT 1
#define DC_COMPOSITE_DUE ((dc_fb_flags & DC_FB_COMPOSITE_DUE) != 0)
#else
#ifdef HALO_DC_FLIP_BUFFER
#define DC_FLIP_BUFFER_BUILT 1
#define DC_FLIP_BUFFER 1
#endif
#ifdef HALO_DC_COMPOSITE_DUE
#define DC_COMPOSITE_DUE_BUILT 1
#define DC_COMPOSITE_DUE 1
#endif
#endif

/* port: (phase TPX, an internal note; N191's design, an internal note on
n191-transparent-path) the objects' transparent path: build.py --model-group-lean (LMG: a kept model group by one
native call, its shader's facts found once, the fused body's pass words kept a sub-draw a frame), --long-way-short (LW)
and --model-glass-replay (MGX). --tpx-ab: one ELF whose A/B windows set them (dc_tpx_flags; TPX_AB_NULLS every window
a null) */
#if defined(HALO_DC_TPX_AB)
enum
{
	DC_TPX_MODEL_GROUP_LEAN = 1u << 0,
	DC_TPX_LONG_WAY_SHORT = 1u << 1,
	DC_TPX_MODEL_GLASS_REPLAY = 1u << 2,
};
extern unsigned int dc_tpx_flags;
#define DC_MODEL_GROUP_LEAN_BUILT 1
#define DC_MODEL_GROUP_LEAN ((dc_tpx_flags & DC_TPX_MODEL_GROUP_LEAN) != 0)
#define DC_LONG_WAY_SHORT_BUILT 1
#define DC_LONG_WAY_SHORT ((dc_tpx_flags & DC_TPX_LONG_WAY_SHORT) != 0)
#define DC_MODEL_GLASS_REPLAY_BUILT 1
#define DC_MODEL_GLASS_REPLAY ((dc_tpx_flags & DC_TPX_MODEL_GLASS_REPLAY) != 0)
#else
#ifdef HALO_DC_MODEL_GROUP_LEAN
#define DC_MODEL_GROUP_LEAN_BUILT 1
#define DC_MODEL_GROUP_LEAN 1
#endif
#ifdef HALO_DC_LONG_WAY_SHORT
#define DC_LONG_WAY_SHORT_BUILT 1
#define DC_LONG_WAY_SHORT 1
#endif
#ifdef HALO_DC_MODEL_GLASS_REPLAY
#define DC_MODEL_GLASS_REPLAY_BUILT 1
#define DC_MODEL_GLASS_REPLAY 1
#endif
#endif
/* port: (phase SW7, an internal note) the small-wins audit's builds, one flag word by bit:
build.py --hud-text-quads-strip (TQ: the HUD's kept text sent as quads, dc_xbox_native.c). --sw7-ab: one ELF whose A/B
windows set the word (dc_sw7_flags; SW7_AB_NULLS every window a null) */
#if defined(HALO_DC_SW7_AB)
enum
{
	DC_SW7_TQ = 1u << 0,
	DC_SW7_POPCOUNT = 1u << 1, /* P1: --popcount-inline (structure_visibility.c) */
	DC_SW7_PSR = 1u << 2, /* PSR: --psr (render_sprite.c) */
};
extern unsigned int dc_sw7_flags;
#define DC_HUD_TQ_BUILT 1
#define DC_HUD_TQ ((dc_sw7_flags & DC_SW7_TQ) != 0)
#define DC_SW7_POPCOUNT_ON ((dc_sw7_flags & DC_SW7_POPCOUNT) != 0)
#define DC_PSR_BUILT 1
#define DC_PSR ((dc_sw7_flags & DC_SW7_PSR) != 0)
#else
#ifdef HALO_DC_PSR
#define DC_PSR_BUILT 1
#define DC_PSR 1
#endif
#ifdef HALO_DC_HUD_TEXT_QUAD_STRIP
#define DC_HUD_TQ_BUILT 1
#define DC_HUD_TQ 1
#endif
#endif
/* port: (phase PN, an internal note; N193's design, an internal note on n193-prep-line)
build.py --pose-native (PN: the first person's node matrices in one loop over the graph's order, kept a graph,
model_animations.c's animation_graph_node_matrices_lean; the same bits) and its check (--pose-native-check: both ways each
view, compared). --pn-ab: one ELF whose A/B windows set it (dc_pn_flags; PN_AB_NULLS every window a null) */
#if defined(HALO_DC_PN_AB)
enum
{
	DC_PN_POSE_NATIVE = 1u << 0,
	DC_PN_LIGHTS_FRAME_ONCE = 1u << 1, /* (LF-1: the frame's lights loop in a frame's first view, object_lights.c) */
};
extern unsigned int dc_pn_flags;
#define DC_POSE_NATIVE_BUILT 1
#define DC_POSE_NATIVE ((dc_pn_flags & DC_PN_POSE_NATIVE) != 0)
#define DC_LIGHTS_FRAME_ONCE_BUILT 1
#define DC_LIGHTS_FRAME_ONCE ((dc_pn_flags & DC_PN_LIGHTS_FRAME_ONCE) != 0)
#else
#ifdef HALO_DC_POSE_NATIVE
#define DC_POSE_NATIVE_BUILT 1
#define DC_POSE_NATIVE 1
#endif
#ifdef HALO_DC_LIGHTS_FRAME_ONCE
#define DC_LIGHTS_FRAME_ONCE_BUILT 1
#define DC_LIGHTS_FRAME_ONCE 1
#endif
#endif
/* port: (phase EC, an internal note; N194's design, an internal note on
n194-occlusion-filter) build.py --occlusion-early-cache: render_objects.c's occlusion filter gives a seen verdict's
cache before the test's set-up (an object of no children whose last test in the view found it seen, its slot still
holding it, in a frame its seen interval skips); --occlusion-early-cache-check counts where the whole test disagrees.
--ec-ab: one ELF whose A/B windows set it (dc_ec_flags; EC_AB_NULLS every window a null) */
#if defined(HALO_DC_EC_AB)
extern unsigned int dc_ec_flags;
#define DC_OCCLUSION_EARLY_CACHE_BUILT 1
#define DC_OCCLUSION_EARLY_CACHE ((dc_ec_flags & 1u) != 0)
/* (EK: an object with children too, --occlusion-early-children; bit 1) */
#define DC_OCCLUSION_EARLY_CHILDREN ((dc_ec_flags & 2u) != 0)
#elif defined(HALO_DC_OCCLUSION_EARLY_CACHE)
#define DC_OCCLUSION_EARLY_CACHE_BUILT 1
#define DC_OCCLUSION_EARLY_CACHE 1
#ifdef HALO_DC_OCCLUSION_EARLY_CHILDREN
#define DC_OCCLUSION_EARLY_CHILDREN 1
#else
#define DC_OCCLUSION_EARLY_CHILDREN 0
#endif
#endif

/* (phase GT, the project plan D287: --glass-cut-maps, on with --glass-flat) a map the converter marked (its MATL effects record's flags,
--glass-cut-many-views in its own converter words: Carousel's) has its structure glass cut (A2) where A1 would tint it; a map
without the mark, every map of disc 288, keeps A1. Not in the GT A/B, whose windows choose */
#if defined(HALO_DC_GLASS_CUT_MAPS) && !defined(HALO_DC_GT_AB)
#define DC_GLASS_CUT_MAP (DC_GLASS_FLAT && dc_native_glass_cut_many_views())
#else
#define DC_GLASS_CUT_MAP 0
#endif

/* (phase GT-2V, the project plan D285: --glass-flat-2v, A1's tint at 2 views too, on with --glass-flat; --no-glass-flat-2v bisects.
The cut, A2 and D287's map cut, keeps its own views: 3 and 4 only) */
#ifdef HALO_DC_GLASS_FLAT_2V
#define DC_GLASS_FLAT_VIEWS 2
#else
#define DC_GLASS_FLAT_VIEWS 3
#endif
#define DC_GLASS_CUT_VIEWS 3

#ifdef HALO_DC_PROBE_SW1
/* PROBE (phase SW1, an internal note; --probe-define HALO_DC_PROBE_SW1, never a play build): the small-wins
sweep's items, each a bit of dc_sw1_flags, selected by window in one ELF against a null program of the same windows (N162's method).
Bit 0 is dc_bench.c's own for game files: collision_bsp.c reads dc_sw1_flags & 1. Window 0 is main's defaults (every item off) */
enum
{
	DC_SW1_COLLISION = 1u << 0, /* CK: --collision-descent (collision_bsp.c, dc_bsp_kernel_sh4.S) */
	DC_SW1_FADE_INLINE = 1u << 1, /* FI: --fade-inline, K1's fade inline (dc_transparent_kernel_sh4.S) */
	DC_SW1_FEATURE_REJECT = 1u << 2, /* FT: --feature-reject (collision_features.c) */
	DC_SW1_FOG_LEAN = 1u << 3, /* FL: --fog-lean, fog_lazy's records 8 bytes (dc_xbox_native.c) */
	DC_SW1_FOV_TAN = 1u << 4, /* the field of view's tanf once a view (render_camera.c) */
	DC_SW1_LIGHT_LISTS = 1u << 5, /* G4's LK: the lights' cluster lists walked more cheaply */
	DC_SW1_SNAPSHOT = 1u << 6, /* NH-W: the HUD snapshot made cheaper on a hit */
	DC_SW1_EQUIPMENT_UNTESTED = 1u << 7, /* SW2: --equipment-untested (N164 D1; render_objects.c) */
	DC_SW1_STATIC_KEEP = 1u << 8, /* SW2: --static-light-keep (render_objects.c) */
	DC_SW1_IMPACT_DECALS = 1u << 9, /* BH: --impact-decals-cut (effects.c, material_effects.c) */
	DC_SW1_BODY_LEAST_LOD = 1u << 12, /* BL0: --body-least-lod (models.c) */
	DC_SW1_MODEL_LIGHTS_OUT = 1u << 13, /* ML: --model-lights-out (object_lights.c, first_person_weapons.c) */
	DC_SW1_PARTICLE_THIN = 1u << 11, /* CB-E: --particle-thin (render_particles.c) */
	DC_SW1_IMPACT_DRAW = 1u << 10, /* BH probe: a decal made by an impact (marked at its birth) is not drawn at 3-4 views (dc_decals.c): the cut's draw share alone */
};
extern unsigned int dc_sw1_flags;
#define DC_SW1(flag) ((dc_sw1_flags & (flag)) != 0)
#else
#define DC_SW1(flag) 1
#endif

#ifdef HALO_DC_PROBE_SW4
/* PROBE (phase SW4, an internal note; --probe-define HALO_DC_PROBE_SW4, never a play build; it builds
the items' switches, which read its flags): the items by window in one ELF against a null program of the same windows
(N162's method). Window 0 is main's defaults (every item off) */
enum
{
	DC_SW4_SKY_LEAN = 1u << 0,     /* LS: --sky-lean (dc_sky_dome.c, dc_sky_clouds.c) */
	DC_SW4_OCCLUSION_EV = 1u << 1, /* OEV: --occlusion-ev (render_objects.c) */
	DC_SW4_SOUND = 1u << 2,        /* S (not built) */
	DC_SW4_PROJECTILE = 1u << 3,   /* P (not built) */
};
extern unsigned int dc_sw4_flags;
#define DC_SW4(flag) ((dc_sw4_flags & (flag)) != 0)
#endif

#ifdef HALO_DC_PROBE_VL
/* PROBE (phase VL, an internal note; --probe-define HALO_DC_PROBE_VL, never a play build; it builds
--lean-units, --far-antenna-cut and --far-transparent-cut): U and FV by window in one ELF against a null program of the
same windows (N162's method); dc_bench.c's windows set dc_vl_flags (their flags5 word, moved here). Window 0 is main's
defaults (all off) */
enum
{
	DC_VL_UNITS = 1u << 0, /* U: --lean-units (render_objects.c) */
	DC_VL_FV = 1u << 1,    /* FV1 and FV3: --far-antenna-cut, --far-transparent-cut (antenna.c, models.c) */
};
extern unsigned int dc_vl_flags;
#define DC_VL(flag) ((dc_vl_flags & (flag)) != 0)
#endif

#ifdef HALO_DC_PROBE_BKL
/* PROBE (phase BKL, an internal note; --probe-define HALO_DC_PROBE_BKL (with HALO_DC_PROBE_SW1, whose
items it selects through dc_sw1_flags), never a play build): the counted backlog's items as three packages, each a set of bits
of dc_bkl_flags, selected by window in one ELF against a null program of the same windows (N162's method). dc_bench.c's windows
set dc_bkl_flags (their flags5 word, moved here), and from it dc_sw1_flags (main's defaults on in every window) and
DC_AB4_MEMSET_MOVCA. Window 0 is main's defaults */
enum
{
	/* (b) cache kind */
	DC_BKL_SEND_NO_WBACK = 1u << 0, /* CLB's L, AUD C1: --ta-send-no-wback (dc_pvr.c send_add) */
	DC_BKL_MEMSET_MOVCA = 1u << 1, /* SW2's --memset-movca (dc_ab_flags4 bit 17) */
	DC_BKL_MOVMEM = 1u << 2, /* N167's (2): the struct copy by movca.l (--movmem-movca) */
	/* (a) count kind, exact */
	DC_BKL_STATIC_KEEP = 1u << 4, /* SW2's --static-light-keep (dc_sw1_flags bit 8) */
	DC_BKL_DECODE_LAZY = 1u << 5, /* NFR-1's surface list decode (--surface-decode-lazy) */
	/* (c) SW1's switches (dc_sw1_flags bits 1-5) */
	DC_BKL_FADE_INLINE = 1u << 8,
	DC_BKL_FEATURE_REJECT = 1u << 9,
	DC_BKL_FOG_LEAN = 1u << 10,
	DC_BKL_FOV_TAN = 1u << 11,
	DC_BKL_LIGHT_LISTS = 1u << 12,
	/* the packages */
	DC_BKL_PACKAGE_A = DC_BKL_STATIC_KEEP | DC_BKL_DECODE_LAZY,
	DC_BKL_PACKAGE_B = DC_BKL_SEND_NO_WBACK | DC_BKL_MEMSET_MOVCA | DC_BKL_MOVMEM,
	DC_BKL_PACKAGE_C = DC_BKL_FADE_INLINE | DC_BKL_FEATURE_REJECT | DC_BKL_FOG_LEAN | DC_BKL_FOV_TAN | DC_BKL_LIGHT_LISTS,
};
extern unsigned int dc_bkl_flags;
#define DC_BKL(flag) ((dc_bkl_flags & (flag)) != 0)
#else
#define DC_BKL(flag) 1
#endif

#ifdef HALO_DC_PROBE_N162
/* PROBE (phase N162, an internal note; --probe-define HALO_DC_PROBE_N162, never a play build): the
fight items held as unreadable, re-read in one ELF against a null program of the same windows (N161's method). Each a bit
of dc_n162_flags; with --ab and --ab-interleave dc_bench.c's windows set it (their flags5 word, moved here). Window 0 is
main's defaults (N145's four sound fixes on); a bit turns its item on, or (NO_C) C' off */
enum
{
	DC_N162_BACKOFF = 1u << 0, /* W2: --touch-backoff (dc_resting.h) */
	DC_N162_CYCLE_STEAL = 1u << 1, /* N160's D: the TA lists' DMA in cycle-steal mode (dc_pvr.c) */
	DC_N162_ARM7_SLEEP = 1u << 2, /* AW: arm7_wait sleeps from its first turn (dc_aica_sound.c) */
	DC_N162_LONG_LEAD = 1u << 3, /* N50's K: --sound-long-lead (dc_aica_sound.c) */
	DC_N162_SETTLE = 1u << 4, /* N50's B: --sound-settle-memo (dc_aica_sound.c) */
	DC_N162_NO_C = 1u << 5, /* N145's C' (--sound-close-chains, on by default, D244) off: its 4-view reading */
};
extern unsigned int dc_n162_flags;
#define DC_N162(flag) ((dc_n162_flags & (flag)) != 0)
#endif

#ifdef HALO_DC_PROBE_OGL
/* PROBE (phase OGL, an internal note; --probe-define HALO_DC_PROBE_OGL, never a play build): OG's grid table
(64 slots a view against 16, 64 allocated in both) and LM's corpse ray keep by window in one ELF, each alone and both,
against a null program of the same windows (N161's method). Each a bit of dc_ogl_flags; with --ab and --ab-interleave
dc_bench.c's windows set it (their flags5 word, moved here); window 0 and bit 31 are nulls */
enum
{
	DC_OGL_GRID = 1u << 0, /* OG: --occlusion-grid-64 (render_objects.c) */
	DC_OGL_CORPSE = 1u << 1, /* LM: --corpse-ray-keep (biped_limp_noodle.c) */
};
extern unsigned int dc_ogl_flags;
#define DC_OGL(flag) ((dc_ogl_flags & (flag)) != 0)
#endif

#ifdef HALO_DC_HUD_HALF_RATE_AB
/* HA's A/B (build.py --hud-half-rate-ab, an internal note): the HUD at half rate at 4 views
(dc_native_hud.c's dc_hud_half_begin) in the windows that set the bit; its own word, which dc_bench.c's windows carry
in their flags5 (bit 31 the nulls') */
enum
{
	DC_HHA_ON = 1u << 0,
};
extern unsigned int dc_hha_flags;
#endif

#ifdef HALO_DC_HUD_RETAINED_WIDE_AB
/* NH-W's A/B (build.py --hud-retained-wide-ab, an internal note): the weapon interface and the
unit panel kept whole (dc_native_hud.c's dc_native_hud_wide_enabled) in the windows that set the bit; its own word, which
dc_bench.c's windows carry in their flags5 (bit 31 the nulls') */
enum
{
	DC_HUDW_ON = 1u << 0,
};
extern unsigned int dc_hudw_flags;
#endif

#ifdef HALO_DC_PROBE_NH
/* PROBE (phase NH, an internal note; --probe-define HALO_DC_PROBE_NH, never a play build): the bound of a
native multiplayer HUD. DC_NH_PANELS: a view's team markers, weapon panel (with its crosshair and grenades) and unit panel
(with the motion sensor) not run by the game's code; the quads they made in the view's last baseline frame sent in their
place (dc_native_hud.c). What a native HUD keeps runs as before: nav points and their rays, the names, the action prompt,
the unit's sounds, the messages, the name under the crosshair. The HUD shown is stale while the bit is set: a measuring
build. With --ab and --ab-interleave dc_bench.c's windows set it (their flags5 word, moved here) */
enum
{
	DC_NH_PANELS = 1u << 0,
};
extern unsigned int dc_nh_flags;
#define DC_NH(flag) ((dc_nh_flags & (flag)) != 0)
#endif

#ifdef HALO_DC_PROBE_N154
/* PROBE (phase N154, an internal note; --probe-define HALO_DC_PROBE_N154, never a play
build): the 2-view nearest misses' candidates, each a bit of dc_n154_flags, read at 2 views only. The paired programs differ
only by the word's initial value (HALO_DC_PROBE_N154_FORCE_*: the same code and layout); with --ab and --ab-interleave
dc_bench.c's windows set it (their flags5 word, moved here) */
enum
{
	DC_N154_CASINGS_OUT = 1u << 0, /* CA2: the shell casings not made at 2 views, as at 3-4 (--drop-casings) */
	DC_N154_CASINGS_QUARTER = 1u << 1, /* CQ: a casing at 2 views lives a quarter of its life (N40's --fight-skip 64) */
	DC_N154_CASINGS_SILENT = 1u << 3, /* CN: a casing's landing (its material effect: the sound) not made at 2 views */
	DC_N154_FLAG_COARSE = 1u << 4, /* FC2: the flag's cloth coarse in every view at 2 views, as at 3-4 (--flag-coarse) */
	DC_N154_FLAG_HALF_RATE = 1u << 5, /* FH2: the flag updated every other frame at 2 views whatever its distance */
	DC_N154_CASINGS_FIRST = 1u << 6, /* CF: a casing's landing sound on its first contact only at 2 views (bounces silent) */
	DC_N154_CASINGS_HIDDEN = 1u << 2, /* (the gallery's picture of CA2: the live casings not drawn, a frozen frame) */
};
extern unsigned int dc_n154_flags;
#define DC_N154(flag) ((dc_n154_flags & (flag)) != 0 && main_get_window_count() == 2)
#endif

/* phase N45 (an internal note): build.py --native-flares (and --native-flares-check, which also draws the
game's way and compares) or the A/B windows of --native-flares-ab; --flare-occlusion is the correctness fix, which changes
the picture, off until the user's yes */
#if defined(HALO_DC_NATIVE_FLARES) || defined(HALO_DC_NATIVE_FLARES_CHECK)
#define DC_NATIVE_FLARES 1
#elif defined(HALO_DC_NATIVE_FLARES_AB)
#define DC_NATIVE_FLARES (DC_AB3(DC_AB3_NATIVE_FLARES) != 0)
#else
#define DC_NATIVE_FLARES 0
#endif
#if defined(HALO_DC_FLARE_OCCLUSION)
#define DC_FLARE_OCCLUSION 1
#elif defined(HALO_DC_NATIVE_FLARES_AB)
#define DC_FLARE_OCCLUSION (DC_AB3(DC_AB3_FLARE_OCCLUSION) != 0)
#else
#define DC_FLARE_OCCLUSION 0
#endif

/* phase N62 (an internal note section 3, the split-screen tier; the user's yes pending the discs,
2026-11-03): at 3 or 4 views the structure's additive pieces (the light cones) beyond build.py --split-cone-metres are not
drawn (--split-cone-cut), and the lens flares are not drawn (--split-flares-off). Both change the picture, off by default;
--split-effects-ab is their A/B disc's windows */
short main_get_window_count(void);
/* (2026-11-10, the user, on N91's 2-view picture: "Yes cut those": the cones, the flares and the wall glows are cut at
2 views too, the project plan D68, D69, D71; the detail pass and the first person's third mesh stay at 3 or 4 views) */
#define DC_SPLIT_EFFECTS_MIN_VIEWS 2
#if defined(HALO_DC_SPLIT_CONES)
#define DC_SPLIT_CONES (main_get_window_count() >= DC_SPLIT_EFFECTS_MIN_VIEWS)
#elif defined(HALO_DC_SPLIT_EFFECTS_AB) || defined(HALO_DC_CUTS_AB)
#define DC_SPLIT_CONES (DC_AB3(DC_AB3_SPLIT_CONES) != 0 && main_get_window_count() >= DC_SPLIT_EFFECTS_MIN_VIEWS)
#else
#define DC_SPLIT_CONES 0
#endif
#if defined(HALO_DC_SPLIT_FLARES_OFF)
#define DC_SPLIT_FLARES_OFF (main_get_window_count() >= DC_SPLIT_EFFECTS_MIN_VIEWS)
#elif defined(HALO_DC_SPLIT_EFFECTS_AB) || defined(HALO_DC_CUTS_AB)
#define DC_SPLIT_FLARES_OFF (DC_AB3(DC_AB3_SPLIT_FLARES) != 0 && main_get_window_count() >= DC_SPLIT_EFFECTS_MIN_VIEWS)
#else
#define DC_SPLIT_FLARES_OFF 0
#endif
/* (the held weapons' glows, build.py --held-weapon-flares; the maintainer, 2026-11-20, the user's E: "Needler glow back as
well"): where the flares are not drawn (DC_SPLIT_FLARES_OFF), a weapon's flare-only lights keep their flares while a unit
holds it, drawn in every view as at 1 view; every other flare stays cut. Nonzero where that exception is in force:
object_lights.c makes and submits only those flares, render.c tests and draws them. --held-weapon-flares-ab gives the
A/B program its window */
/* DC_HELD_WEAPON_FLARES_FP: C, --held-weapon-flares-fp: no light objects; each view's own first-person weapon's
flare-only attachments drawn as flares in that view only (object_lights.c). DC_HELD_WEAPON_FLARES_MARKERS: M,
--held-weapon-flares-markers: no light objects; each view draws its own first-person weapon's as C does and every other
held weapon's it sees from that weapon's markers. DC_HELD_WEAPON_LIGHTS_ONLY: the A/B's
decomposition window, the lights made with no flares */
#if defined(HALO_DC_HELD_WEAPON_FLARES_AB)
#define DC_HELD_WEAPON_FLARES_BUILT 1
#define DC_HELD_WEAPON_FLARES (DC_AB5(DC_AB5_HELD_WEAPON_FLARES | DC_AB5_HELD_WEAPON_FLARES_FP | \
	DC_AB5_HELD_WEAPON_LIGHTS_ONLY | DC_AB5_HELD_WEAPON_FLARES_MARKERS) != 0 && DC_SPLIT_FLARES_OFF)
#define DC_HELD_WEAPON_FLARES_FP (DC_AB5(DC_AB5_HELD_WEAPON_FLARES_FP) != 0)
#define DC_HELD_WEAPON_FLARES_MARKERS (DC_AB5(DC_AB5_HELD_WEAPON_FLARES_MARKERS) != 0)
#define DC_HELD_WEAPON_LIGHTS_ONLY (DC_AB5(DC_AB5_HELD_WEAPON_LIGHTS_ONLY) != 0)
#elif defined(HALO_DC_HELD_WEAPON_FLARES)
#define DC_HELD_WEAPON_FLARES_BUILT 1
#ifdef HALO_DC_PROBE_N121_AB
#define DC_HELD_WEAPON_FLARES (DC_SPLIT_FLARES_OFF && !DC_AB3(DC_AB3_N121_GLOWS_OFF))
#else
#define DC_HELD_WEAPON_FLARES (DC_SPLIT_FLARES_OFF)
#endif
#ifdef HALO_DC_HELD_WEAPON_FLARES_FP
#define DC_HELD_WEAPON_FLARES_FP 1
#else
#define DC_HELD_WEAPON_FLARES_FP 0
#endif
#ifdef HALO_DC_HELD_WEAPON_FLARES_MARKERS
#define DC_HELD_WEAPON_FLARES_MARKERS 1
#else
#define DC_HELD_WEAPON_FLARES_MARKERS 0
#endif
#define DC_HELD_WEAPON_LIGHTS_ONLY 0
#else
#define DC_HELD_WEAPON_FLARES 0
#define DC_HELD_WEAPON_FLARES_FP 0
#define DC_HELD_WEAPON_FLARES_MARKERS 0
#define DC_HELD_WEAPON_LIGHTS_ONLY 0
#endif
/* (the first person's glass, build.py --fp-glass-one-pass (a: its reflection's sub-draw alone, every view count) and
--fp-see-through-flat (b: at 3-4 views the glass and the parts linked to it drawn as one flat colour by a short path,
no sub-draw set up; rasterizer_xbox_transparent_geometry.c, dc_xbox_native.c); --needles-ab their windows) */
#if defined(HALO_DC_NEEDLES_AB)
#define DC_FP_GLASS_BUILT 1
#define DC_FP_GLASS_ONE_PASS (DC_AB5(DC_AB5_FP_GLASS_ONE_PASS) != 0)
#define DC_FP_SEE_THROUGH_FLAT (DC_AB5(DC_AB5_FP_SEE_THROUGH_FLAT) != 0)
#elif defined(HALO_DC_FP_GLASS_ONE_PASS) || defined(HALO_DC_FP_SEE_THROUGH_FLAT)
#define DC_FP_GLASS_BUILT 1
#ifdef HALO_DC_FP_GLASS_ONE_PASS
#define DC_FP_GLASS_ONE_PASS 1
#else
#define DC_FP_GLASS_ONE_PASS 0
#endif
#ifdef HALO_DC_FP_SEE_THROUGH_FLAT
#define DC_FP_SEE_THROUGH_FLAT 1
#else
#define DC_FP_SEE_THROUGH_FLAT 0
#endif
#else
#define DC_FP_GLASS_ONE_PASS 0
#define DC_FP_SEE_THROUGH_FLAT 0
#endif
/* (build.py --flares-lean: the lens flares' draw made lean, rasterizer_lights.c and rasterizer_xbox_widgets.c; with
--held-weapon-flares-ab, its windows) */
#if defined(HALO_DC_HELD_WEAPON_FLARES_AB)
#define DC_FLARES_LEAN (DC_AB5(DC_AB5_FLARES_LEAN) != 0)
#elif defined(HALO_DC_FLARES_LEAN)
#define DC_FLARES_LEAN 1
#endif
/* phase FPH (an internal note, the user's sizing question 2026-11-12; OFF by default):
with build.py --fp-hide-views N the first person's arms and weapon are not drawn at N views or more (first_person_weapons.c,
first_person_weapon_draw only; the pose, its markers and every tick stay); --fp-hide-ab gives the A/B program its window */
#if defined(HALO_DC_FP_HIDE_VIEWS) && defined(HALO_DC_FP_HIDE_AB)
#define DC_FP_HIDE (DC_AB3(DC_AB3_FP_HIDE) != 0 && main_get_window_count() >= HALO_DC_FP_HIDE_VIEWS)
#elif defined(HALO_DC_FP_HIDE_VIEWS) && !defined(HALO_DC_FP_HIDE_PART) && !defined(HALO_DC_FP_LEAN_AB)
#define DC_FP_HIDE (main_get_window_count() >= HALO_DC_FP_HIDE_VIEWS)
#else
#define DC_FP_HIDE 0
#endif
/* (FPX's probe, build.py --fp-parts-ab with --fp-hide-views N: one part of the first person left out a window, at N
views or more; an internal note) */
/* (S1's --fp-lean-ab with --fp-hide-views N: its screens-hidden window, the bound) */
#if defined(HALO_DC_FP_HIDE_VIEWS) && (defined(HALO_DC_FP_PARTS_AB) || defined(HALO_DC_FP_LEAN_AB))
#define DC_FP_PART_HIDE(bit) (DC_AB3(bit) != 0 && main_get_window_count() >= HALO_DC_FP_HIDE_VIEWS)
#elif defined(HALO_DC_FP_HIDE_VIEWS) && defined(HALO_DC_FP_HIDE_PART)
/* (build.py --fp-hide-part PART: that part alone left out, every frame: the probe's traces and pictures) */
#define DC_FP_PART_HIDE(bit) ((bit) == HALO_DC_FP_HIDE_PART && main_get_window_count() >= HALO_DC_FP_HIDE_VIEWS)
#else
#define DC_FP_PART_HIDE(bit) 0
#endif
/* (phase FPR2, build.py --fp-live-1view: at 1 view the redesigned first person lit live, as today's 1-view first
person is: the converter's twin puts the live-lit geometry in the model's levels 3 and 4, past a cutoff no view reaches,
and the first person's pixels are raised past it; --fp-live-1view-ab gives the A/B program its window) */
#if defined(HALO_DC_FP_LIVE_1VIEW_AB)
#define DC_FP_LIVE_1VIEW (DC_AB3(DC_AB3_FP_LIVE_1VIEW) != 0 && main_get_window_count() == 1)
#elif defined(HALO_DC_FP_LIVE_1VIEW)
#define DC_FP_LIVE_1VIEW (main_get_window_count() == 1)
#else
#define DC_FP_LIVE_1VIEW 0
#endif
/* (the cuts of an internal note, the user's yes 2026-11-06 on N77's ledger: "Flares off but otherwise
cut the rest"; on by default at 3 and 4 views, build.py --no-split-glow-walls and --no-split-fp bisect; the detail
cut is off by default since 2026-11-10 (the user: the ground's grain stays), --split-detail-off turns it on; --cuts-ab
their A/B windows) */
#if defined(HALO_DC_SPLIT_GLOW_WALLS)
#define DC_SPLIT_GLOW_WALLS (main_get_window_count() >= DC_SPLIT_EFFECTS_MIN_VIEWS)
#elif defined(HALO_DC_CUTS_AB)
#define DC_SPLIT_GLOW_WALLS (DC_AB3(DC_AB3_SPLIT_GLOW) != 0 && main_get_window_count() >= DC_SPLIT_EFFECTS_MIN_VIEWS)
#else
#define DC_SPLIT_GLOW_WALLS 0
#endif
#if defined(HALO_DC_SPLIT_DETAIL_OFF)
#define DC_SPLIT_DETAIL_OFF (main_get_window_count() >= 3)
#elif defined(HALO_DC_CUTS_AB)
#define DC_SPLIT_DETAIL_OFF (DC_AB3(DC_AB3_SPLIT_DETAIL) != 0 && main_get_window_count() >= 3)
#else
#define DC_SPLIT_DETAIL_OFF 0
#endif
#if defined(HALO_DC_SPLIT_FP)
#define DC_SPLIT_FP (main_get_window_count() >= 3)
#elif defined(HALO_DC_CUTS_AB)
#define DC_SPLIT_FP (DC_AB3(DC_AB3_SPLIT_FP) != 0 && main_get_window_count() >= 3)
#else
#define DC_SPLIT_FP 0
#endif

/* (phase N33: a GEOM version-2 structure block drawn by its positions,
build.py --no-geom-v2 to bisect, --geom-v2-ab its A/B disc's windows; a
version-1 block is drawn as it always was) */
#if defined(HALO_DC_GEOM_V2_AB)
#define DC_GEOM_V2 DC_AB3(DC_AB3_GEOM_V2)
#elif defined(HALO_DC_NO_GEOM_V2)
#define DC_GEOM_V2 0
#else
#define DC_GEOM_V2 1
#endif

/* (phase N61's F1: build.py --fp-facing, or its A/B disc's windows,
--fp-facing-ab; --fp-facing-check tests every marked meshlet, draws it
anyway and tells of one the test would leave out that draws something) */
#if defined(HALO_DC_FP_FACING_AB)
#define HALO_DC_FP_FACING_BUILT 1
#define DC_FP_FACING DC_AB3(DC_AB3_FP_FACING)
#elif defined(HALO_DC_FP_FACING) || defined(HALO_DC_FP_FACING_CHECK)
#define HALO_DC_FP_FACING_BUILT 1
#define DC_FP_FACING 1
#else
#define DC_FP_FACING 0
#endif

/* (phase FP1: build.py --fp-dark, on a map converted with --trim-fp-dark: a first-person meshlet the converter
marks as drawing nothing in the animation playing is left out, unblended; --fp-dark-check draws every marked
meshlet anyway and tells of one that draws something) */
#if defined(HALO_DC_FP_DARK) || defined(HALO_DC_FP_DARK_CHECK)
#define HALO_DC_FP_DARK_BUILT 1
#define DC_FP_DARK 1
#else
#define DC_FP_DARK 0
#endif
#ifdef HALO_DC_FP_DARK_BUILT
/* (first_person_weapons.c names the animation graph's tag index and the state animation of the weapon it is about
to draw, or -1 when its pose is a blend or has just changed; the draw records read them) */
extern long dc_fp_dark_graph;
extern long dc_fp_dark_animation;
#endif

/* (phase N61, the baked first person: on a map converted with
--trim-fp-baked twin, a part's baked twin drawn in its place by
--fp-baked-ab's windows; --fp-baked, with --trim-fp-baked on: the blocks
are the baked ones, and their shade is drawn) */
#if defined(HALO_DC_FP_BAKED_AB)
#define HALO_DC_FP_BAKED_BUILT 1
#define DC_FP_BAKED DC_AB3(DC_AB3_FP_BAKED)
#elif defined(HALO_DC_FP_BAKED)
#define HALO_DC_FP_BAKED_BUILT 1
#define DC_FP_BAKED 1
#else
#define DC_FP_BAKED 0
#endif

/* (phase N67's W, build.py --present-hide: a view's preparation that draws
nothing (the sky's lens flares, the first person's update, the lights, the
objects' find, the structure's surface lists) run before its first draw,
which waits for the last view's list DMA (dc_pvr.c scene_begin): the DMA
then runs behind it. A split view's first draw is its clear, which waits
for the view's next draw (dc_xbox_pvr.c); render.c render_window;
--present-hide-ab's windows; --present-hide-check times it and counts a
view whose scene was begun before it or in it) */
#if defined(HALO_DC_PRESENT_HIDE_AB)
#define DC_PRESENT_HIDE_BUILT 1
#define DC_PRESENT_HIDE DC_AB3(DC_AB3_PRESENT_HIDE)
#elif defined(HALO_DC_PRESENT_HIDE)
#define DC_PRESENT_HIDE_BUILT 1
#define DC_PRESENT_HIDE 1
#else
#define DC_PRESENT_HIDE 0
#endif

/* (phase N67's TF, the first person's screen from its records: build.py
--fp-screen, or its A/B disc's windows, --fp-screen-ab) */
#if defined(HALO_DC_FP_SCREEN_AB)
#define HALO_DC_FP_SCREEN_BUILT 1
#define DC_FP_SCREEN DC_AB3(DC_AB3_FP_SCREEN)
#elif defined(HALO_DC_FP_SCREEN)
#define HALO_DC_FP_SCREEN_BUILT 1
#define DC_FP_SCREEN 1
#else
#define DC_FP_SCREEN 0
#endif

/* (the first person's stencil split by depth, an internal note
part 2: build.py --fp-stencil, or its A/B disc's windows, --fp-stencil-ab.
--fp-stencil-variant N draws the picture page's others: 1 the first pass
depth-tested in the first person's z range and the second left out, 2 the
second left out) */
#if defined(HALO_DC_FP_STENCIL_AB)
#define HALO_DC_FP_STENCIL_BUILT 1
#define DC_FP_STENCIL DC_AB3(DC_AB3_FP_STENCIL)
#elif defined(HALO_DC_FP_STENCIL)
#define HALO_DC_FP_STENCIL_BUILT 1
#define DC_FP_STENCIL 1
#else
#define DC_FP_STENCIL 0
#endif
#ifndef HALO_DC_FP_STENCIL_VARIANT
#define HALO_DC_FP_STENCIL_VARIANT 0
#endif

/* (phase S1, an internal note: a first-person
chicago screen piece's group drawn by a lean path, game and native, from its
record's kept fused words: build.py --fp-lean, its A/B program's windows
--fp-lean-ab, the cache model's one-binary A/B --fp-lean-parity (on in odd
frames), and --fp-lean-check (every lean draw made dry and digested beside
the long draw's, compared)) */
#if defined(HALO_DC_FP_LEAN_AB)
#define HALO_DC_FP_LEAN_BUILT 1
#define DC_FP_LEAN DC_AB3(DC_AB3_FP_LEAN)
#elif defined(HALO_DC_FP_LEAN_PARITY)
#define HALO_DC_FP_LEAN_BUILT 1
extern volatile unsigned long halo_dc_frames_presented;
#define DC_FP_LEAN ((halo_dc_frames_presented & 1) != 0)
#elif defined(HALO_DC_FP_LEAN) || defined(HALO_DC_FP_LEAN_CHECK)
#define HALO_DC_FP_LEAN_BUILT 1
#define DC_FP_LEAN 1
#else
#define DC_FP_LEAN 0
#endif

/* (the grouped draw, an internal note's Deferred: a view's first-person screen pieces,
taken by S1's lean draw, deferred and drawn together at the weapon model's end, or before anything else reaches the TA
lists: build.py --fp-group, its A/B program's windows --fp-group-ab, and --fp-group-check (grouped in odd frames, a
digest of every TA word a frame: a freeze scene's frames the same)) */
#if defined(HALO_DC_FP_GROUP_AB)
#define HALO_DC_FP_GROUP_BUILT 1
#define DC_FP_GROUP DC_AB3(DC_AB3_FP_GROUP)
#elif defined(HALO_DC_FP_GROUP_CHECK)
#define HALO_DC_FP_GROUP_BUILT 1
extern volatile unsigned long halo_dc_frames_presented;
#define DC_FP_GROUP ((halo_dc_frames_presented & 1) != 0)
#elif defined(HALO_DC_FP_GROUP)
#define HALO_DC_FP_GROUP_BUILT 1
#define DC_FP_GROUP 1
#else
#define DC_FP_GROUP 0
#endif

/* port: (phase LPN, N242's R-lights, an internal note row 42) the scene's lights' find a view as a native loop:
a cluster's lights kept while the light partition's lists are as they were, shared by the frame's views, and a light
passed over by a bit, not its datum's marker (object_lights.c's light_find_native): build.py --native-lights (off;
--no-native-lights bisects), its A/B program's windows --native-lights-ab (dc_lpn_flags), and --native-lights-check
(the native find after the find each view, the same lights in the same order) */
#if defined(HALO_DC_NATIVE_LIGHTS_AB)
#define DC_NATIVE_LIGHTS_BUILT 1
extern unsigned int dc_lpn_flags;
#define DC_NATIVE_LIGHTS ((dc_lpn_flags & 1u) != 0)
#elif defined(HALO_DC_NATIVE_LIGHTS_CHECK)
#define DC_NATIVE_LIGHTS_BUILT 1
#define DC_NATIVE_LIGHTS 0
#elif defined(HALO_DC_NATIVE_LIGHTS)
#define DC_NATIVE_LIGHTS_BUILT 1
#define DC_NATIVE_LIGHTS 1
#endif

/* (S1's fade once a piece: a first-person screen piece wholly in its fade's saturated region by its bounding sphere has
one fade value at every vertex; its passes' varying channels folded into fixed bytes, the body without the fade:
build.py --fp-fade-once, its A/B program's windows --fp-fade-once-ab, and --fp-fade-once-check (every such piece drawn
the fade's way, its staged colours compared with the folded ones)) */
#if defined(HALO_DC_FP_FADE_ONCE_AB)
#define HALO_DC_FP_FADE_ONCE_BUILT 1
#define DC_FP_FADE_ONCE DC_AB3(DC_AB3_FP_FADE_ONCE)
#elif defined(HALO_DC_FP_FADE_ONCE) || defined(HALO_DC_FP_FADE_ONCE_CHECK)
#define HALO_DC_FP_FADE_ONCE_BUILT 1
#define DC_FP_FADE_ONCE 1
#else
#define DC_FP_FADE_ONCE 0
#endif

/* phase N7 (an internal note): the hull bounds without
the clip and the surface lists by words, on by default since 2026-10-28
(disc 82, 4 views: preparation -1.11 and -0.55 ms on the console;
build.py --no-preparation-once turns them off). The hull test
(DC_AB_PREPARATION) only with --preparation-hull-test: alone it cost
+0.29 ms a frame on the console, and the bounds do not need it. The A/B
disc's windows (--preparation-once-ab) choose each. DC_PREPARATION(flag)
is 0 with none of them, so the code it guards is not there */
#if defined(HALO_DC_PREPARATION_ONCE_AB)
#define DC_PREPARATION_BUILT 1
#define DC_PREPARATION(flag) DC_AB(flag)
#elif defined(HALO_DC_PREPARATION_ONCE)
#define DC_PREPARATION_BUILT 1
#ifdef HALO_DC_PREPARATION_HULL_TEST
#define DC_PREPARATION(flag) 1
#else
#define DC_PREPARATION(flag) ((flag) != DC_AB_PREPARATION)
#endif
#else
#define DC_PREPARATION(flag) 0
#endif

/* phase N20 (an internal note): build.py
--scratch-movca and --scratch-pack, or the A/B disc's windows
(--scratch-ab). 0 outside those builds, so the code they guard is not
there */
#if defined(HALO_DC_SCRATCH_AB) || defined(HALO_DC_SCRATCH_MOVCA) || defined(HALO_DC_SCRATCH_PACK)
#define HALO_DC_SCRATCH_BUILT 1
#endif
#if defined(HALO_DC_SCRATCH_AB)
#define DC_SCRATCH_MOVCA DC_AB2(DC_AB2_SCRATCH_MOVCA)
#define DC_SCRATCH_PACK DC_AB2(DC_AB2_SCRATCH_PACK)
#else
#ifdef HALO_DC_SCRATCH_MOVCA
#define DC_SCRATCH_MOVCA 1
#else
#define DC_SCRATCH_MOVCA 0
#endif
#ifdef HALO_DC_SCRATCH_PACK
#define DC_SCRATCH_PACK 1
#else
#define DC_SCRATCH_PACK 0
#endif
#endif

/* (phase N26, K4: build.py --structure-driver, or its A/B disc's window,
--structure-driver-ab) */
#if defined(HALO_DC_STRUCTURE_DRIVER_AB)
#define HALO_DC_STRUCTURE_DRIVER_BUILT 1
#define DC_STRUCTURE_DRIVER DC_AB2(DC_AB2_STRUCTURE_DRIVER)
#elif defined(HALO_DC_STRUCTURE_DRIVER)
#define HALO_DC_STRUCTURE_DRIVER_BUILT 1
#define DC_STRUCTURE_DRIVER 1
#else
#define DC_STRUCTURE_DRIVER 0
#endif

/* (phase N28: build.py --fog-kernel, or its A/B disc's window,
--fog-kernel-ab) */
#if defined(HALO_DC_FOG_KERNEL_AB)
#define HALO_DC_FOG_KERNEL_BUILT 1
#define DC_FOG_KERNEL DC_AB2(DC_AB2_FOG_KERNEL)
#elif defined(HALO_DC_FOG_KERNEL)
#define HALO_DC_FOG_KERNEL_BUILT 1
#define DC_FOG_KERNEL 1
#else
#define DC_FOG_KERNEL 0
#endif

/* (phase N47: the fog kernel two vertices at a time, build.py
--fog-kernel-pipelined, off; its A/B windows --fog-kernel-pipelined-ab;
--fog-kernel-pipelined-check draws with N28's kernel and compares) */
#if defined(HALO_DC_FOG_KERNEL_PIPELINED_AB)
#define HALO_DC_FOG_KERNEL_PIPELINED_BUILT 1
#define DC_FOG_KERNEL_PIPELINED DC_AB3(DC_AB3_FOG_KERNEL_PIPELINED)
#elif defined(HALO_DC_FOG_KERNEL_PIPELINED)
#define HALO_DC_FOG_KERNEL_PIPELINED_BUILT 1
#define DC_FOG_KERNEL_PIPELINED 1
#elif defined(HALO_DC_FOG_KERNEL_PIPELINED_CHECK)
#define HALO_DC_FOG_KERNEL_PIPELINED_BUILT 1
#define DC_FOG_KERNEL_PIPELINED 0
#else
#define DC_FOG_KERNEL_PIPELINED 0
#endif

/* (phase N71, an internal note: a planar fog map's
meshlet that the fog plane's part cannot reach, its atmospheric part
folded by the density key of its transform as the other maps' fog is, not
by the fog kernel; build.py --fog-fold, off; its A/B windows --fog-fold-ab;
--fog-fold-check draws folded and compares each vertex's key with the
kernel's) */
#if defined(HALO_DC_FOG_FOLD_AB)
#define HALO_DC_FOG_FOLD_BUILT 1
#define DC_FOG_FOLD (DC_AB4(DC_AB4_FOG_FOLD) != 0)
#elif defined(HALO_DC_FOG_FOLD) || defined(HALO_DC_FOG_FOLD_CHECK)
#define HALO_DC_FOG_FOLD_BUILT 1
#define DC_FOG_FOLD 1
#else
#define DC_FOG_FOLD 0
#endif

/* (phase N74, an internal note: the transparent draws on
a short path. S2, a structure item's group drawn by a short function of the
group draw (rasterizer_xbox_transparent_geometry.c); S1, the fused kernel's
per-pass set-up kept with the record a draw took (dc_xbox_native.c).
build.py --transparent-short, off; its A/B windows --transparent-short-ab;
--transparent-short-parity on in odd frames (the model's A/B in one binary);
--transparent-short-check draws the long way and compares what the short
path would have used, every draw) */
/* phase FO's O (an internal note): build.py --small-objects-lean, its A/B windows; checked by
--lean-small-check with it (the lean path on in odd frames) */
#if defined(HALO_DC_SMALL_OBJECTS_LEAN_AB)
#define DC_SMALL_OBJECTS_LEAN (DC_AB4(DC_AB4_SMALL_OBJECTS_LEAN) != 0)
#elif defined(HALO_DC_SMALL_OBJECTS_LEAN)
#define DC_SMALL_OBJECTS_LEAN 1
#else
#define DC_SMALL_OBJECTS_LEAN 0
#endif
/* phase FO's E (an internal note): build.py --small-objects-env, its A/B windows; checked by
--lean-small-check with it */
#if defined(HALO_DC_SMALL_OBJECTS_ENV_AB)
#define DC_SMALL_OBJECTS_ENV (DC_AB4(DC_AB4_SMALL_OBJECTS_ENV) != 0)
#elif defined(HALO_DC_SMALL_OBJECTS_ENV)
#define DC_SMALL_OBJECTS_ENV 1
#else
#define DC_SMALL_OBJECTS_ENV 0
#endif
/* phase FO3 (an internal note): build.py --small-pickups, its A/B windows (--fo3-ab) */
#if defined(HALO_DC_SMALL_PICKUPS_AB)
#define DC_SMALL_PICKUPS_BUILT 1
#define DC_SMALL_PICKUPS (DC_AB4(DC_AB4_SMALL_PICKUPS) != 0)
#elif defined(HALO_DC_SMALL_PICKUPS)
#define DC_SMALL_PICKUPS_BUILT 1
#define DC_SMALL_PICKUPS 1
#else
#define DC_SMALL_PICKUPS 0
#endif
/* phase HV4 (an internal note): the extras' switches are on in a build that names them (--hv-clusters, --hv-decals,
--hv-open-walk), or each its window's alone with --hv4-ab (a build with --hv4-ab has all three compiled in) */
#if defined(HALO_DC_HV4_AB)
#define DC_HV_CLUSTERS_ON (DC_AB5(DC_AB5_HV_CLUSTERS) != 0)
#define DC_HV_DECALS_ON (DC_AB5(DC_AB5_HV_DECALS) != 0)
#define DC_HV_OPEN_WALK_ON (DC_AB5(DC_AB5_HV_OPEN_WALK) != 0)
#else
#define DC_HV_CLUSTERS_ON 1
#define DC_HV_DECALS_ON 1
#define DC_HV_OPEN_WALK_ON 1
#endif
/* phase BAE2 (an internal note): build.py --far-versions, or its A/B windows (--far-versions-ab) */
#if defined(HALO_DC_FAR_VERSIONS_AB)
#define DC_FAR_VERSIONS_ON (DC_AB5(DC_AB5_FAR_VERSIONS) != 0)
#else
#define DC_FAR_VERSIONS_ON 1
#endif
/* phase AO (N124's find, an internal note): build.py --aim-order (the crosshair name's line of sight tested
last) and --aim-players (its walk of the PVS left out when no biped could pass), their checks, and their A/B windows
(--aim-order-ab) */
#if defined(HALO_DC_AIM_ORDER_AB)
#define DC_AIM_ORDER_BUILT 1
#define DC_AIM_ORDER (DC_AB5(DC_AB5_AIM_ORDER) != 0)
#elif defined(HALO_DC_AIM_ORDER) || defined(HALO_DC_AIM_ORDER_CHECK)
#define DC_AIM_ORDER_BUILT 1
#define DC_AIM_ORDER 1
#endif
#if defined(HALO_DC_AIM_ORDER_AB) && defined(HALO_DC_AIM_PLAYERS)
#define DC_AIM_PLAYERS_BUILT 1
#define DC_AIM_PLAYERS (DC_AB5(DC_AB5_AIM_PLAYERS) != 0)
#elif defined(HALO_DC_AIM_PLAYERS) || defined(HALO_DC_AIM_PLAYERS_CHECK)
#define DC_AIM_PLAYERS_BUILT 1
#define DC_AIM_PLAYERS 1
#endif
#if defined(DC_AIM_PLAYERS_BUILT) && !defined(DC_AIM_ORDER_BUILT)
#define DC_AIM_ORDER_BUILT 1 /* (aim_assist.c's angle test) */
#define DC_AIM_ORDER 0
#endif
/* phase R1 (an internal note): build.py --king-fence-native, its check (today's quads made again
and compared) and its A/B windows */
#if defined(HALO_DC_KING_FENCE_NATIVE_AB)
#define DC_KING_FENCE_NATIVE_BUILT 1
#define DC_KING_FENCE_NATIVE (DC_AB5(DC_AB5_KING_FENCE_NATIVE) != 0)
#elif defined(HALO_DC_KING_FENCE_NATIVE) || defined(HALO_DC_KING_FENCE_NATIVE_CHECK)
#define DC_KING_FENCE_NATIVE_BUILT 1
#define DC_KING_FENCE_NATIVE 1
#elif defined(HALO_DC_KING_FENCE_NATIVE_PARITY)
/* (the picture check: one binary draws the fence natively on the frames of one parity, the game's way on the others; its
two builds, the parity 0 and 1, freeze on a frame each way: two pictures of the same game time) */
extern volatile unsigned long halo_dc_frames_presented;
#define DC_KING_FENCE_NATIVE_BUILT 1
#define DC_KING_FENCE_NATIVE ((int)(halo_dc_frames_presented & 1) == HALO_DC_KING_FENCE_NATIVE_PARITY - 1)
#else
#define DC_KING_FENCE_NATIVE 0
#endif
/* phase GL (an internal note): build.py --glass-short, its check (each pane drawn both ways,
the TA words compared) and its A/B windows */
#if defined(HALO_DC_GLASS_SHORT_AB)
#define DC_GLASS_SHORT_BUILT 1
#define DC_GLASS_SHORT (DC_AB4(DC_AB4_GLASS_SHORT) != 0)
#elif defined(HALO_DC_GLASS_SHORT) || defined(HALO_DC_GLASS_SHORT_CHECK)
#define DC_GLASS_SHORT_BUILT 1
#define DC_GLASS_SHORT 1
#else
#define DC_GLASS_SHORT 0
#endif
/* phase DCL (an internal note): build.py --decals-native, its check (the old walk and the pass
digested both ways, the TA words compared) or its A/B windows; with the retained decal list (--native-decals) only */
#if defined(HALO_DC_DECALS_NATIVE_AB)
#define DC_DECALS_NATIVE_BUILT 1
#define DC_DECALS_NATIVE (DC_AB4(DC_AB4_DECALS_NATIVE) != 0)
#elif defined(HALO_DC_DECALS_NATIVE) || defined(HALO_DC_DECALS_NATIVE_CHECK)
#define DC_DECALS_NATIVE_BUILT 1
#define DC_DECALS_NATIVE 1
#else
#define DC_DECALS_NATIVE 0
#endif
/* phase SW3 (an internal note): SW1, build.py --model-lights-ref (or its A/B windows): a model
record points at its lights, kept once in the batch's pool, and does not copy them */
#if defined(HALO_DC_MODEL_LIGHTS_REF_AB)
#define DC_MODEL_LIGHTS_REF_BUILT 1
#define DC_MODEL_LIGHTS_REF (DC_AB4(DC_AB4_MODEL_LIGHTS_REF) != 0)
#elif defined(HALO_DC_MODEL_LIGHTS_REF) || defined(HALO_DC_MODEL_LIGHTS_REF_CHECK)
#define DC_MODEL_LIGHTS_REF_BUILT 1
#define DC_MODEL_LIGHTS_REF 1
#else
#define DC_MODEL_LIGHTS_REF 0
#endif
/* phase DCL2: --decals-native-clip (or its A/B windows), the pass staging the cut quads' triangles; with the pass only */
#if defined(HALO_DC_DECALS_NATIVE_CLIP_AB) && defined(DC_DECALS_NATIVE_BUILT)
#define DC_DECALS_NATIVE_CLIP (DC_AB4(DC_AB4_DECALS_NATIVE_CLIP) != 0)
#elif defined(HALO_DC_DECALS_NATIVE_CLIP) && defined(DC_DECALS_NATIVE_BUILT)
#define DC_DECALS_NATIVE_CLIP 1
#else
#define DC_DECALS_NATIVE_CLIP 0
#endif
/* phase LM (an internal note): build.py --corpse-ray-keep (or its check, or its A/B windows): in one
relaxation call of a corpse a bone ray that missed is not cast again while its inputs are bit for bit the same */
#if defined(HALO_DC_PROBE_OGL)
#define DC_CORPSE_RAY_KEEP_BUILT 1
#define DC_CORPSE_RAY_KEEP (DC_OGL(DC_OGL_CORPSE) != 0) /* (PROBE OGL: by window) */
#elif defined(HALO_DC_CORPSE_RAY_KEEP_AB)
#define DC_CORPSE_RAY_KEEP_BUILT 1
#define DC_CORPSE_RAY_KEEP (DC_AB5(DC_AB5_CORPSE_RAY_KEEP) != 0)
#elif defined(HALO_DC_CORPSE_RAY_KEEP) || defined(HALO_DC_CORPSE_RAY_KEEP_CHECK)
#define DC_CORPSE_RAY_KEEP_BUILT 1
#define DC_CORPSE_RAY_KEEP 1
#else
#define DC_CORPSE_RAY_KEEP_BUILT 0
#define DC_CORPSE_RAY_KEEP 0
#endif
/* phase TG (an internal note): build.py --transparent-lean or its A/B windows; with GL's
keep (and its check) only */
#if defined(HALO_DC_TRANSPARENT_LEAN_AB) && defined(DC_GLASS_SHORT_BUILT)
#define DC_TRANSPARENT_LEAN_BUILT 1
#define DC_TRANSPARENT_LEAN (DC_AB5(DC_AB5_TRANSPARENT_LEAN) != 0)
#elif defined(HALO_DC_TRANSPARENT_LEAN) && defined(DC_GLASS_SHORT_BUILT)
#define DC_TRANSPARENT_LEAN_BUILT 1
#define DC_TRANSPARENT_LEAN 1
#else
#define DC_TRANSPARENT_LEAN 0
#endif
/* phase GP (an internal note): build.py --glass-pane-whole or its A/B windows; with GL's
keep (and its check) only */
#if defined(HALO_DC_GLASS_PANE_WHOLE_AB) && defined(DC_GLASS_SHORT_BUILT)
#define DC_GLASS_PANE_WHOLE_BUILT 1
#define DC_GLASS_PANE_WHOLE (DC_AB5(DC_AB5_GLASS_PANE_WHOLE) != 0)
#elif defined(HALO_DC_GLASS_PANE_WHOLE) && defined(DC_GLASS_SHORT_BUILT)
#define DC_GLASS_PANE_WHOLE_BUILT 1
#define DC_GLASS_PANE_WHOLE 1
#else
#define DC_GLASS_PANE_WHOLE 0
#endif
/* phase PSK (an internal note, an internal note/): build.py --particle-native (a particle
system's sprites built from records by one loop, render_sprite.c build_sprite_records) and --light-volume-native (a
light volume's sprites once a frame, its quads drawn natively), each with its check (both ways, compared) or its A/B
windows */
#if defined(HALO_DC_PARTICLE_NATIVE_AB)
#define DC_PARTICLE_NATIVE_BUILT 1
#define DC_PARTICLE_NATIVE (DC_AB5(DC_AB5_PARTICLE_NATIVE) != 0)
#elif defined(HALO_DC_PARTICLE_NATIVE) || defined(HALO_DC_PARTICLE_NATIVE_CHECK)
#define DC_PARTICLE_NATIVE_BUILT 1
#define DC_PARTICLE_NATIVE 1
#else
#define DC_PARTICLE_NATIVE 0
#endif
/* phase PX (an internal note, an internal note): build.py --px-particles (the particles'
walk once a frame, each one's view-independent part made once a frame, its normal sprite built in each view by
render_sprite.c build_sprite_px), --px-particles-check (both ways, compared). Not with N135's probes */
#if (defined(HALO_DC_PX) || defined(HALO_DC_PX_CHECK)) && !defined(HALO_DC_PROBE_N135_COUNT) && \
	!defined(HALO_DC_PROBE_N135_AB)
#define DC_PX_BUILT 1
#endif
#if defined(HALO_DC_LIGHT_VOLUME_NATIVE_AB)
#define DC_LIGHT_VOLUME_NATIVE_BUILT 1
#define DC_LIGHT_VOLUME_NATIVE (DC_AB5(DC_AB5_LIGHT_VOLUME_NATIVE) != 0)
#elif defined(HALO_DC_LIGHT_VOLUME_NATIVE) || defined(HALO_DC_LIGHT_VOLUME_NATIVE_CHECK)
#define DC_LIGHT_VOLUME_NATIVE_BUILT 1
#define DC_LIGHT_VOLUME_NATIVE 1
#else
#define DC_LIGHT_VOLUME_NATIVE 0
#endif
/* phase GW (an internal note): build.py --glass-panes-rays or its A/B windows */
#if defined(HALO_DC_GLASS_PANES_RAYS_AB)
#define DC_GLASS_PANES_RAYS_BUILT 1
#define DC_GLASS_PANES_RAYS (DC_AB4(DC_AB4_GLASS_PANES_RAYS) != 0)
#elif defined(HALO_DC_GLASS_PANES_RAYS)
#define DC_GLASS_PANES_RAYS_BUILT 1
#define DC_GLASS_PANES_RAYS 1
#else
#define DC_GLASS_PANES_RAYS 0
#endif
/* (phase GW's second item: build.py --model-glass-short, its check (each group both ways, the TA words compared:
--glass-short-check with it) or its A/B windows; GL's short path with it) */
#if defined(HALO_DC_MODEL_GLASS_SHORT_AB) && defined(DC_GLASS_SHORT_BUILT)
#define DC_MODEL_GLASS_SHORT_BUILT 1
#define DC_MODEL_GLASS_SHORT (DC_AB4(DC_AB4_MODEL_GLASS_SHORT) != 0)
#elif defined(HALO_DC_MODEL_GLASS_SHORT) && defined(DC_GLASS_SHORT_BUILT)
#define DC_MODEL_GLASS_SHORT_BUILT 1
#define DC_MODEL_GLASS_SHORT 1
#else
#define DC_MODEL_GLASS_SHORT 0
#endif
/* (... and build.py --model-transparent-short: a model's generic or chicago group by the same keep, its key the group's
object's function values and colours; its check is --glass-short-check with it, or its A/B windows) */
#if defined(HALO_DC_MODEL_TRANSPARENT_SHORT_AB) && defined(DC_GLASS_SHORT_BUILT)
#define DC_MODEL_TRANSPARENT_SHORT_BUILT 1
#define DC_MODEL_TRANSPARENT_SHORT (DC_AB4(DC_AB4_MODEL_TRANSPARENT_SHORT) != 0)
#elif defined(HALO_DC_MODEL_TRANSPARENT_SHORT) && defined(DC_GLASS_SHORT_BUILT)
#define DC_MODEL_TRANSPARENT_SHORT_BUILT 1
#define DC_MODEL_TRANSPARENT_SHORT 1
#else
#define DC_MODEL_TRANSPARENT_SHORT 0
#endif
/* (phase MG: build.py --model-transparent-layers, -numeric and -lit, each kind of model group D137 refused on its keep,
or the A/B windows of --model-transparent-more-ab; with --model-transparent-short) */
#if defined(HALO_DC_MODEL_TRANSPARENT_MORE_AB) && defined(DC_MODEL_TRANSPARENT_SHORT_BUILT)
#define DC_MODEL_TRANSPARENT_LAYERS (DC_AB5(DC_AB5_MODEL_TRANSPARENT_LAYERS) != 0)
#define DC_MODEL_TRANSPARENT_NUMERIC (DC_AB5(DC_AB5_MODEL_TRANSPARENT_NUMERIC) != 0)
#define DC_MODEL_TRANSPARENT_LIT (DC_AB5(DC_AB5_MODEL_TRANSPARENT_LIT) != 0)
#define DC_MODEL_TRANSPARENT_SLOTS (DC_AB5(DC_AB5_MODEL_TRANSPARENT_SLOTS) != 0)
#else
#if defined(HALO_DC_MODEL_TRANSPARENT_SLOTS)
#define DC_MODEL_TRANSPARENT_SLOTS 1
#else
#define DC_MODEL_TRANSPARENT_SLOTS 0
#endif
#if defined(HALO_DC_MODEL_TRANSPARENT_LAYERS) && defined(DC_MODEL_TRANSPARENT_SHORT_BUILT)
#define DC_MODEL_TRANSPARENT_LAYERS 1
#else
#define DC_MODEL_TRANSPARENT_LAYERS 0
#endif
#if defined(HALO_DC_MODEL_TRANSPARENT_NUMERIC) && defined(DC_MODEL_TRANSPARENT_SHORT_BUILT)
#define DC_MODEL_TRANSPARENT_NUMERIC 1
#else
#define DC_MODEL_TRANSPARENT_NUMERIC 0
#endif
#if defined(HALO_DC_MODEL_TRANSPARENT_LIT) && defined(DC_MODEL_TRANSPARENT_SHORT_BUILT)
#define DC_MODEL_TRANSPARENT_LIT 1
#else
#define DC_MODEL_TRANSPARENT_LIT 0
#endif
#endif
/* phase N159 (SH): build.py --model-transparent-carry: a model group's keep whose set-up reads no time carried into later
frames (TG's carry, D208); with --model-transparent-short and --transparent-lean */
#if defined(HALO_DC_MODEL_TRANSPARENT_CARRY) && defined(DC_MODEL_TRANSPARENT_SHORT_BUILT) && defined(DC_TRANSPARENT_LEAN_BUILT)
#define DC_MODEL_TRANSPARENT_CARRY_BUILT 1
#endif
/* (... and --model-transparent-rows: a group whose set-up reads time only in its maps' animations carried too, its
rows written per group and read by the replay: LI-T) */
#if defined(HALO_DC_MODEL_TRANSPARENT_ROWS) && defined(DC_MODEL_TRANSPARENT_CARRY_BUILT)
#define DC_MODEL_TRANSPARENT_ROWS_BUILT 1
#endif
#if defined(DC_MODEL_GLASS_SHORT_BUILT) || defined(DC_MODEL_TRANSPARENT_SHORT_BUILT)
#define DC_MODEL_KEEP_BUILT 1
#endif
#if defined(HALO_DC_TRANSPARENT_SHORT_AB)
#define DC_TRANSPARENT_SHORT_BUILT 1
#define DC_TRANSPARENT_SHORT (DC_AB4(DC_AB4_TRANSPARENT_SHORT) != 0)
#elif defined(HALO_DC_TRANSPARENT_SHORT_PARITY)
#define DC_TRANSPARENT_SHORT_BUILT 1
extern volatile unsigned long halo_dc_frames_presented;
#define DC_TRANSPARENT_SHORT ((halo_dc_frames_presented & 1) != 0)
#elif defined(HALO_DC_TRANSPARENT_SHORT)
#define DC_TRANSPARENT_SHORT_BUILT 1
#define DC_TRANSPARENT_SHORT 1
#elif defined(HALO_DC_TRANSPARENT_SHORT_CHECK)
#define DC_TRANSPARENT_SHORT_BUILT 1
#define DC_TRANSPARENT_SHORT 0
#else
#define DC_TRANSPARENT_SHORT 0
#endif

/* port: (phase FN, an internal note, an internal note section 3) a unit's shield flare
drawn by the native model path as a pass of its own (dc_xbox_native.c flare_native_part), not through the transparent
geometry's groups: build.py --flare-native. --fn-ab: one ELF whose A/B windows set it and FLH (dc_fn_flags; FN_NULLS every
window a null) */
#if defined(HALO_DC_FN_AB)
enum
{
	DC_FN_NATIVE = 1u << 0,
	DC_FN_FLH_OFF = 1u << 1, /* (SF's FLH off: the flare every frame again at 3-4 views) */
};
extern unsigned int dc_fn_flags;
#define DC_FLARE_NATIVE ((dc_fn_flags & DC_FN_NATIVE) != 0)
#define DC_FLARE_HALF_RATE_OFF ((dc_fn_flags & DC_FN_FLH_OFF) != 0)
#elif defined(HALO_DC_FLARE_NATIVE)
#define DC_FLARE_NATIVE 1
#define DC_FLARE_HALF_RATE_OFF 0
#else
#define DC_FLARE_NATIVE 0
#define DC_FLARE_HALF_RATE_OFF 0
#endif

#endif

/* port: (phase SGP's FLH2V, the project plan D283's rules: the user, 2026-12-14) FLH's view count: 3 (D288), 2 with HALO_DC_FLH_2V (on with
--flare-half-rate, `--no-flare-half-rate-2v` bisects); --flh2v-start N makes it the one binary's start-up variable (0: 3 views, 1: 2) for
the console A/B */
#if defined(HALO_DC_FLH2V_START)
extern volatile int halo_dc_flh2v_mode;
#define DC_FLH_MIN_VIEWS (halo_dc_flh2v_mode ? 2 : 3)
#elif defined(HALO_DC_FLH_2V)
#define DC_FLH_MIN_VIEWS 2
#else
#define DC_FLH_MIN_VIEWS 3
#endif
