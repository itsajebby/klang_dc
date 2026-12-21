/*
DC_DECALS.H

Phase N42: the decals drawn from a retained list (an internal note
decals.md; build.py --native-decals). A decal never moves, so what each view
of each frame measured again (its centre and radius, a square root a corner)
is measured once, at its birth (decals.c), and a layer's decals of a cluster
are kept in the order they are drawn in (rasterizer_xbox_decals.c), made again
only when the cluster's list changes. A view walks the list: the decal's
range and the view's four edges against its sphere, then, for the decals that
remain, the corners through the transform and the quads to the TA as the
same loose triangles (dc_pvr_triangles) from a staging array, one validated
send for a run of one state.

The same picture as the loose triangles of dc_native_decals_draw
(dc_xbox_native.c): the same decals in the same order, the same colours, the
same depth nudge, the TA's vertices word for word; a decal wholly beyond one edge
of its view's rectangle is left out (the TA would only store it).
--native-decals-check draws every decal both ways and compares.
*/

#ifndef __HALO_DC_DECALS_H
#define __HALO_DC_DECALS_H

#include <stddef.h>
#include <stdint.h>

/* a decal's record: one cache line. Its corners stay in the decal vertex
cache (the game's), at offset; its colour and intensity (its fade) change by
the frame and are read from the game's datum at draw */
struct dc_decal_record
{
	float center[3], radius;
	const void *datum;      /* the game's decal_datum */
	uint32_t offset;        /* its vertices' place in the decal vertex cache */
	int32_t map;            /* its bitmap group */
	int16_t next;           /* the next decal in the layer's drawn order, or -1 */
	uint8_t bitmap, blend;  /* its bitmap in the group; its framebuffer blend function, or 0xFF: not drawn */
} __attribute__((aligned(32)));

enum
{
	/* (the game's decals are 2,048 at most, and a record is by a decal's absolute index, which datum_new gives
	lowest free first, so the largest index is the most decals alive: 367 at the most in the 4-player fight of every
	map it was run on (the Wizard's), 8 in a CTF spawn; 768 is 2.1 times that, 24 KB of the image's room where
	2,048 was 64. A decal above it is not drawn, with a "halo: GUARD:" line, which bench.py's strict runs fail on) */
	DC_DECAL_RECORDS = 768,
	DC_DECAL_LAYERS = 5,
	DC_DECAL_CLUSTERS = 512,
	DC_DECAL_VERTEX_BYTES = 16,
	DC_DECAL_MAXIMUM_VERTICES = 64,
	/* the game's decal_datum: the fields the draw reads (decals.c and
	rasterizer_xbox_decals.c check them) */
	DC_DECAL_DATUM_FLAGS = 0x02,
	DC_DECAL_IMPACT_FLAG = 4, /* (phase BH's probe: decals.c's _decal_impact_bit, 2) */
	DC_DECAL_DATUM_COLOR = 0x24,
	DC_DECAL_DATUM_INTENSITY = 0x28,
	DC_DECAL_DATUM_QUADS = 0x2A
};

extern struct dc_decal_record dc_decal_records[DC_DECAL_RECORDS];

/* a decal made: its record, from its corners (x, y, z floats then a
texcoord word, DC_DECAL_VERTEX_BYTES apart) as they are in the vertex cache.
blend and bitmap as its definition has them; layer is only for the rebuild */
void dc_decals_birth(long index, const void *datum, unsigned long offset, long map, int blend, int bitmap,
	const void *vertices, long vertex_count);

/* a layer's list in a cluster changed (a decal made or deleted, or moved
between clusters): its drawn order is made again at the next draw. All of
them: a new map, the structure disconnected or reconnected */
void dc_decals_changed(int cluster, int layer);
void dc_decals_all_changed(void);
/* the first decal of a layer's list in a cluster in the order it is drawn
in, or -1 for none; DC_DECAL_REBUILD: made again first, by the caller, who
then gives the order to dc_decals_ordered */
enum { DC_DECAL_REBUILD = -2 };
int dc_decals_head(int cluster, int layer);
/* the order: count decals (indices), in the order they are drawn in */
void dc_decals_ordered(int cluster, int layer, const long *order, long count);

/* whether the retained path can draw this view's decals (it draws to the
back buffer): FALSE, the game's batches go to dc_native_decals_draw as
before. Takes the view's matrix and its edges for the walk after it */
int dc_decals_view_begin(void);
/* whether a decal can show in this view: within the range its size gives
(the view's near and far), and not wholly beyond one edge of its rectangle */
int dc_decals_visible(const struct dc_decal_record *record);
/* a run: the decals of one blend function and bitmap (of the group map) in
a layer. Its PVR state is kept for the frame once the device has made it:
dc_decals_run_kept is TRUE when it is kept (and its texture still where it
was), and the run needs nothing of the device; FALSE, the caller has the game
bind the texture and set the colour write for the blend, and
dc_decals_run_begin makes the state from them and keeps it. FALSE from it:
nothing can be drawn with them */
int dc_decals_run_kept(int layer, long map, int bitmap, int blend);
int dc_decals_run_begin(int layer, long map, int bitmap, int blend);
/* a decal of the run, with its vertices (where the cache has them) */
void dc_decals_emit(const struct dc_decal_record *record, const void *vertices);
/* the run's quads sent. The staging array is a run's alone: before any
change of state, and at the layer's end */
void dc_decals_flush(void);

/* phase DCL (build.py --decals-native): a layer's decals of a cluster by one pass in place of the three calls and the run's
state a decal (rasterizer_xbox_decals.c's loop), from the list's head: the set tests, the sphere's, the run's state and the
emit in one loop, the same decals in the same order, the same TA words. The game's side is the device's state: set_up
(a layer's, where its first decal draws; it checks that it is pending), and bind (a run the kept states do not hold: the
texture and the colour write). The pass reads and keeps the game's current run (its three statics). drawn and quads are
added to (quads when statistics is set). In a check build (--decals-native-check) dc_decals_pass draws the cluster's
decals both ways, old_walk(index, vertex_data) the game's, and compares the digests of the words they send */
struct dc_decal_pass
{
	const uint8_t *vertex_data;
	int layer, statistics;
	short *blend;
	long *group;
	short *bitmap;
	void (*set_up)(void);
	void (*bind)(const struct dc_decal_record *record);
	void (*old_walk)(int index, const uint8_t *vertex_data);
	unsigned long drawn, quads;
};
void dc_decals_pass(int index, struct dc_decal_pass *pass);
void dc_decals_pass_check_report(void);

/* the check's counts, printed now and then (--native-decals-check): a decal
the walk emitted compared with dc_native_decals_draw's for it (the layer is
dc_native_decals_draw's, unused), and a decal it left out verified */
void dc_decals_check_report(void);
void dc_decals_check_emitted(const struct dc_decal_record *record, const void *vertices, int layer);
void dc_decals_check_hidden(const struct dc_decal_record *record, const void *vertices);

#endif
