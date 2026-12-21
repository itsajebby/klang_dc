/*
DC_TRANSPARENT_KERNEL.H

K1's fused body (phase N27, an internal note;
an internal note, K1; build.py --transparent-fused, off): a
transparent generic item's model meshlet from the converter's GEOM
vertices to its passes' TA vertices in one loop (dc_transparent_kernel_
sh4.S). For each vertex: its position dequantised and skinned by its run's
rows (transparent_rows_make's), the fade (distance_fade itself, called),
the screen position (dc_native_transform's ftrv and fsrra, the first
person's depth scale), each map's coordinates, and each pass's colours by
the compiled draw's shape (dc_material_linear's: the fixed bytes, the
varying channels summed and packed). Each pass's vertex is written whole
into its staged block, a 32-byte line allocated by movca.l. The same
operations in the same order as the C stages it replaces (stage1_generic_
vertex, dc_material_linear_vertices, dc_native_transform,
first_person_depth): the same bits, which --transparent-fused-check
compares.

The stage mask is the record's: how many maps, whether the fade is read,
which passes have varying channels. The eye's angle (2% of the vertices),
a secant pass, an interleaved recipe and a meshlet across the near plane
keep today's stages; since phase V (--transparent-fused-view, off) the
eye's angle and the view and glass shapes are taken by dc_tk_vertices_view.

Plain C types only, as dc_pvr.h.
*/

#ifndef __HALO_DC_TRANSPARENT_KERNEL_H
#define __HALO_DC_TRANSPARENT_KERNEL_H

#include <stdint.h>

struct dc_native_vertex;

/* a staged vertex (32 bytes, a line): x, y, z as dc_native_vertex's first
three words (so a staged block reads as its positions), then the TA
vertex's u, v and colours */
struct dc_tk_staged
{
	float x, y, z;
	uint32_t unused;
	float u, v;
	uint32_t argb, offset_argb;
};

/* a run of a meshlet's vertices with one node pair and weight, and their
rows (transparent_rows_make's) */
struct dc_tk_group
{
	uint32_t count;            /* +0 */
	float rows[3][4];          /* +4 */
};

/* a varying channel of a pass's colours: its byte clamp01(c0 * v00 * v01
+ c1 * v10 * v11) * 255 + 0.5, each v the vertex's value at that byte
offset in the dc_tk (DC_TK_ONE: 1, DC_TK_FADE: the fade's channel),
shifted left by shift's low 5 bits into the pass's colour, or its offset
colour where shift has DC_TK_OFFSET */
struct dc_tk_channel
{
	float c0, c1;              /* +0, +4 */
	uint8_t v00, v01, v10, v11;/* +8 */
	uint32_t shift;            /* +12 */
	uint32_t spare[4];
};

#define DC_TK_ONE 80
#define DC_TK_FADE 84
/* (phase V: the view body's b and c, in the place its world is not kept) */
#define DC_TK_B 64
#define DC_TK_C 68
#define DC_TK_OFFSET 128

struct dc_tk_pass
{
	struct dc_tk_staged *out;  /* +0 its staged block, a vertex at its index */
	uint32_t map;              /* +4 its coordinates' byte offset in maps (DC_TK_NO_MAP: 0, 0) */
	uint32_t argb, offset;     /* +8, +12 the fixed channels' bytes (a fixed pass's colours) */
	const struct dc_tk_channel *channels; /* +16 */
	uint32_t channel_count;    /* +20 */
	uint32_t ors;              /* +24 out: its colours and offset colours ORed (with what it held) */
	uint32_t spare;
};

#define DC_TK_MAPS 4
#define DC_TK_NO_MAP (DC_TK_MAPS * 8)

struct dc_tk
{
	const void *vertices;      /* +0 the meshlet's GEOM model vertices */
	const struct dc_tk_group *groups; /* +4 */
	uint32_t group_count;      /* +8 */
	struct dc_tk_pass *passes; /* +12 */
	uint32_t pass_count;       /* +16 */
	uint32_t map_count;        /* +20 */
	uint32_t behind;           /* +24 out: the vertices behind the near plane (clip z < 0) */
	/* the fade (distance_fade; NULL: 1) and its constants */
	float (*fade)(const float (*constants)[4], const float *world); /* +28 */
	const float (*constants)[4]; /* +32 */
	float step;                /* +36 the meshlet's position step */
	float uv_scale;            /* +40 1/32767 */
	float z_scale;             /* +44 1, or the first person's depth scale */
	float fade_scale;          /* +48 c[-82].z */
	float origin[3];           /* +52 */
	/* (the body's: the world position for the fade; in the view body, d1's
	colour b and its alpha c, DC_TK_B and DC_TK_C) */
	float world[3];            /* +64 */
	/* each vertex's clip coordinates (x w, y w, z, w) into clips[index].clip,
	as dc_native_transform writes them (for a meshlet across the near
	plane: today's clipper) */
	struct dc_native_vertex *clips; /* +76 */
	/* (the values a channel reads, each map's coordinates and a pair of
	zeros) */
	float values[2];           /* +80 1, the fade's channel */
	float maps[DC_TK_MAPS + 1][2]; /* +88 */
	/* each map's rows (u: r0 u + r1 v + r2, v: r3 u + r4 v + r5) and scale */
	float map_rows[DC_TK_MAPS][8]; /* +128 */
	/* (phase V, the view body's alone) */
	float normal_scale;        /* +256 1/127 */
	float forward[3];          /* +260 the camera's forward (c[CONSTANT_CAMERA_FORWARD]) */
	uint32_t by_fade;          /* +272 b and c times a (the generic shape), else times 1 */
	uint32_t direct;           /* +276 the first map's coordinates u r0 s0, v r4 s1 (glass, water) */
	float view_world[3];       /* +280 the world position for the fade's call */
	/* (phase LN's LN-C, the view body's prepared forms alone) each vertex's world, its normal by its run's rows and
	that length's fsrra (0 where the square is not above 0): 7 floats a vertex, as the body sums them */
	float *prepared;           /* +292 */
};

/* a meshlet's vertices into each pass's staged block; XMTRX holds the
world to the screen. _fade: the fade's channel read (values[1]) */
void dc_tk_vertices(struct dc_tk *tk);
void dc_tk_vertices_fade(struct dc_tk *tk);
/* (SW1, N155's FI; --fade-inline) _fade with distance_fade's operations inline (the constants' rows c[-88..-85]; fade NULL: 1) */
void dc_tk_vertices_fade_inline(struct dc_tk *tk);
/* (phase V, build.py --transparent-fused-view) the view and glass shapes'
body: stage 1's a (the fade times fade_scale), the eye's angle (each
vertex's normal by its run's rows, its length's fsrra, its dot with
forward, the absolute value: stage1_vertex's and stage1_generic_vertex's
sums in GCC's order), b the angle and c 1 less it (each times a where
by_fade), each clamped to 0..1; the first map direct where direct (glass's
u c[-84].x, water's u, then the scale) */
void dc_tk_vertices_view(struct dc_tk *tk);
/* (phase LN's LN-C, build.py --light-fixtures-native) the view body in two halves for a model that never moves: _prepare
writes each vertex's world, normal and length's fsrra to prepared (the body's own instructions: nothing staged);
_prepared reads them there and does the rest, word for word the view body's */
void dc_tk_vertices_view_prepare(struct dc_tk *tk);
void dc_tk_vertices_view_prepared(struct dc_tk *tk);

#endif
