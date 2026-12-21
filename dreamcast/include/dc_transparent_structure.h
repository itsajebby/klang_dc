/*
DC_TRANSPARENT_STRUCTURE.H

The structure's transparent pieces by K1's fused body (phase N44,
an internal note; build.py
--native-transparent-structure, off): a piece's vertices, read from the
Xbox's environment vertices where they are by the piece's indices, to each
pass's staged TA vertex in one loop (dc_transparent_structure_sh4.S). For
each vertex: its position as the world's (program 25: no skinning), the
fade (distance_fade's operations inline, or it called), the screen position and its clip
coordinates (dc_native_transform's, the whole native vertex), each map's
coordinates from the vertex's own (u, v), and each pass's colours by the
compiled draw's shape. The same operations in the same order as the C
stages it replaces (stage1_generic_structure_vertices,
dc_material_linear_vertices, dc_native_transform): the same bits, which
--native-transparent-structure-check compares by the TA words sent.

The passes, channels and maps are K1's (dc_transparent_kernel.h): the
draw's stage mask is transparent_fused_begin's.

Plain C types only, as dc_pvr.h.
*/

#ifndef __HALO_DC_TRANSPARENT_STRUCTURE_H
#define __HALO_DC_TRANSPARENT_STRUCTURE_H

#include <stdint.h>
#include "dc_transparent_kernel.h"

struct dc_native_vertex;

/* (the places the kernel reads are K1's where they are the same: the
values at DC_TK_ONE, the maps' coordinates at +88, their rows at +128; the
inline fade reads fade_rows at +256) */
struct dc_tks
{
	const void *vertices;      /* +0 the Xbox's environment vertices, 32 bytes each */
	const uint16_t *global;    /* +4 the piece's vertices, by their index there */
	uint32_t count;            /* +8 */
	struct dc_tk_pass *passes; /* +12 */
	uint32_t pass_count;       /* +16 */
	uint32_t map_count;        /* +20 */
	uint32_t behind;           /* +24 out: the vertices behind the near plane (clip z < 0) */
	/* the fade (distance_fade; NULL: 1) and its constants */
	float (*fade)(const float (*constants)[4], const float *world); /* +28 */
	const float (*constants)[4]; /* +32 */
	/* each vertex as dc_native_transform writes it, at its index (today's
	triangle walk and clipper read them) */
	struct dc_native_vertex *out; /* +36 */
	uint32_t spare[2];         /* +40 */
	float fade_scale;          /* +48 c[-82].z */
	uint32_t spare2[3];        /* +52 */
	/* (the body's: the world position for the fade) */
	float world[3];            /* +64 */
	uint32_t spare3;           /* +76 */
	float values[2];           /* +80 1, the fade's channel */
	float maps[DC_TK_MAPS + 1][2]; /* +88 */
	float map_rows[DC_TK_MAPS][8]; /* +128 */
	/* the fade's rows (c[8..11]: the planar plane, the u and v planes, the
	scales), for the fade inline */
	float fade_rows[4][4];     /* +256 */
};

/* a piece's vertices into each pass's staged block and out; XMTRX holds
the world to the screen. _fade: the fade's channel read (values[1]) */
void dc_tks_vertices(struct dc_tks *tks);
void dc_tks_vertices_fade(struct dc_tks *tks);
/* _fade with distance_fade's operations inline (fade_rows; fade NULL: 1) */
void dc_tks_vertices_fade_inline(struct dc_tks *tks);

/* a piece's indices gathered as gather_vertex does (dc_xbox_native.c): each
index's slot among the piece's distinct vertices, in the order met, and
those vertices; an index past the vertices is vertex 0. The table's entries
are mark << 16 | vertex (mark: the piece's, never 0), a slot beside each */
struct dc_tks_gather
{
	const uint16_t *indices;   /* +0 */
	uint32_t count;            /* +4 the indices' */
	uint16_t *local;           /* +8 out: each index's slot */
	uint16_t *global;          /* +12 out: the distinct vertices */
	uint32_t limit;            /* +16 the vertices' count */
	uint32_t *entries;         /* +20 512 */
	uint16_t *slots;           /* +24 512 */
	uint32_t mark;             /* +28 the piece's mark << 16 */
};

/* the distinct count */
uint32_t dc_tks_gather(struct dc_tks_gather const *gather);

#endif
