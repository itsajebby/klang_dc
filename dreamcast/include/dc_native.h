/*
DC_NATIVE.H

The SH-4 kernels of the native rasterizer paths (an internal note):
the game's draws that are taken off the Direct3D device (dc_xbox_pvr.c)
transform, light and emit their vertices with these. They know nothing of
the game: a matrix, arrays of floats, strips of indices, and the PVR's
vertex formats.

Each kernel has a C reference (the _reference functions), written plainly,
which the native one must match (dc_native_selftest compares them). The
native ones use the SH-4's vector unit:
- the matrix lives in XMTRX (the back floating-point bank) for a whole pass
  over a vertex array, and each vertex is one ftrv;
- 1/w is fsrra(w*w), with no divide;
- dot products of four are fipr.

Conventions:
- a matrix is stored as XMTRX and KOS's matrix_t hold it, by columns:
  m[column][row]. ftrv computes out[row] = sum over column of
  m[column][row] * in[column]. dc_native_matrix_from_rows takes the NV2A's
  layout, one register (row) per output component, as the game's
  vertex shader constants hold it (c[-96..-93] is the world to clip
  matrix, a row per dp4);
- clip space is Direct3D's: the near plane is z = 0, in front is z >= 0;
- the screen transform (the viewport's scale and offset, and the NV2A's half
  pixel) is folded into the matrix's x and y rows (dc_native_matrix_fold_
  viewport): one ftrv gives (x*w, y*w, z, w), the screen is that over w and
  the PVR's depth is 1/w.

Plain C types only, as dc_pvr.h: KOS's headers are not needed to include it.
*/

#ifndef __HALO_DC_NATIVE_H
#define __HALO_DC_NATIVE_H

#include <stddef.h>
#include <stdint.h>

#include "dc_pvr.h"

/* ---------- matrices */

typedef struct dc_native_matrix
{
	float m[4][4]; /* [column][row] */
} __attribute__((aligned(32))) dc_native_matrix;

/* rows[r] is the row that makes output component r (an NV2A dp4 register) */
void dc_native_matrix_from_rows(dc_native_matrix *out, const float (*rows)[4]);
/* out = a * b (b applied first); out may be a or b */
void dc_native_matrix_multiply(dc_native_matrix *out, const dc_native_matrix *a, const dc_native_matrix *b);
/* the viewport into a clip-space matrix: x' = sx*x + (ox + 0.5)*w and the
same for y, so x'/w is the pixel the device's vertex_project makes; z and w
are kept. scale and offset are the device's c[-38] and c[-37] */
void dc_native_matrix_fold_viewport(dc_native_matrix *matrix, const float scale[2], const float offset[2]);

/* XMTRX = matrix (about 11 cycles). XMTRX is the back bank: KOS keeps it
across thread switches and interrupts, and GCC never allocates it, so it
stays loaded until the next load */
void dc_native_matrix_load(const dc_native_matrix *matrix);
/* XMTRX = XMTRX * matrix: the next transform applies matrix first (a
meshlet's dequantisation after the object's matrix, for instance) */
void dc_native_matrix_apply(const dc_native_matrix *matrix);
void dc_native_matrix_store(dc_native_matrix *out);

/* ---------- transform */

/* a vertex after the transform: 32 bytes, one cache line */
struct dc_native_vertex
{
	/* the screen in pixels and the PVR's depth, 1/w: meaningful only when
	the vertex is in front of the near plane (clip z >= 0) */
	float x, y, z;
	/* the vertex's key: its index in the batch dc_native_transform_int16
	made (0 from dc_native_transform), with what the frame packs above it
	for a keyed strip's colors to be looked up by (dc_native_strip_
	attributes) */
	uint32_t key;
	/* clip space, with the viewport folded in: (x*w, y*w, z, w) */
	float clip[4];
};

/* positions (x, y, z floats at stride bytes apart, w = 1) through XMTRX,
into out (32-byte aligned): returns how many are behind the near plane.
0 is a batch wholly in front (no clipping), count one wholly behind */
unsigned long dc_native_transform(const float *positions, size_t stride, unsigned long count,
	struct dc_native_vertex *out);
/* the same with the matrix given, in C: 1/w by division */
unsigned long dc_native_transform_reference(const dc_native_matrix *matrix, const float *positions, size_t stride,
	unsigned long count, struct dc_native_vertex *out);
/* int16 positions (x, y, z at stride bytes apart: a GEOM block's vertices,
FORMAT.md) through XMTRX, which holds the dequantisation (the meshlet's
step and origin folded into the draw's matrix); each vertex's key is
first_key plus its index in the batch. Returns how many are behind the
near plane */
unsigned long dc_native_transform_int16(const int16_t *positions, size_t stride, unsigned long count,
	struct dc_native_vertex *out, uint32_t first_key);
unsigned long dc_native_transform_int16_reference(const dc_native_matrix *matrix, const int16_t *positions,
	size_t stride, unsigned long count, struct dc_native_vertex *out, uint32_t first_key);
/* (phase NC1, --near-corners) the same for the listed positions alone: out[list[i]] from positions' list[i]'th
record, its key list[i]; the same bits as the batch's (dc_native.c) */
void dc_native_transform_int16_list(const int16_t *positions, size_t stride, const uint8_t *list, unsigned long count,
	struct dc_native_vertex *out);

/* ---------- near-plane classification */

enum
{
	DC_NATIVE_NEAR_FRONT,    /* wholly in front: no vertex needs clipping */
	DC_NATIVE_NEAR_BEHIND,   /* wholly behind: nothing to draw */
	DC_NATIVE_NEAR_CROSSING, /* straddles the plane: the clipping path */
};

/* a bounding sphere (in the matrix's input space) against the near plane
(the matrix's clip z row), before any vertex is transformed */
int dc_native_near_classify_sphere(const dc_native_matrix *matrix, const float center[3], float radius);
int dc_native_near_classify_sphere_reference(const dc_native_matrix *matrix, const float center[3], float radius);
/* a transformed batch, from dc_native_transform's count behind */
static inline int dc_native_near_classify_count(unsigned long behind, unsigned long count)
{
	return !behind ? DC_NATIVE_NEAR_FRONT : behind == count ? DC_NATIVE_NEAR_BEHIND : DC_NATIVE_NEAR_CROSSING;
}

/* ---------- lighting */

/* directional lights and an ambient term, in the normals' space (a model's,
so the lights are turned into it once per draw and not each normal into
the world). Up to three lights: a light not used has a zero color */
struct dc_native_lights
{
	/* unit vectors from the surface toward each light */
	float direction[3][3];
	float color[3][3];
	float ambient[3];
	/* the alpha written with each color */
	float alpha;
};

/* the lights as the native kernel holds them: three directions for fipr and
a color matrix for ftrv (columns: each light's color halved, and the
ambient). Made once per draw */
struct dc_native_light_set
{
	float direction[3][4];
	dc_native_matrix color;
};

void dc_native_lights_prepare(struct dc_native_light_set *set, const struct dc_native_lights *lights);
/* rgba = ambient + sum of max(0, n.l) * color, for normals (x, y, z floats
at stride bytes apart, unit length); out is 16-byte aligned. Loads XMTRX
with the color matrix */
/* the depths clipped triangles are given are their 1/w times this (1, or
the first-person weapon's scale while it is drawn) */
extern float dc_native_depth_scale;

void dc_native_light_directional(const struct dc_native_light_set *set, const float *normals, size_t stride,
	unsigned long count, float (*out)[4]);
void dc_native_light_directional_reference(const struct dc_native_lights *lights, const float *normals,
	size_t stride, unsigned long count, float (*out)[4]);

/* float colors (clamped to 0..1) to the PVR's packed ARGB */
void dc_native_colors_pack(const float (*colors)[4], unsigned long count, uint32_t *out);

/* ---------- emission */

/* a vertex as the TA takes it, the layout of KOS's pvr_vertex_t (dc_pvr.c
writes them into its DMA lists): the command word ends a strip or not */
struct dc_native_ta_vertex
{
	uint32_t flags;
	float x, y, z;
	float u, v;
	uint32_t argb, offset_argb;
};

#define DC_NATIVE_TA_VERTEX 0xe0000000u
#define DC_NATIVE_TA_VERTEX_END_OF_STRIP 0xf0000000u

/* what a strip's vertices carry besides their position */
struct dc_native_strip_attributes
{
	/* u, v floats at uv_stride bytes apart, by vertex index; NULL for 0, 0 */
	const float *uv;
	size_t uv_stride;
	/* packed ARGB by vertex index; NULL for argb_constant */
	const uint32_t *argb;
	uint32_t argb_constant;
	/* the offset color (added to the texture's times the color): packed
	ARGB by vertex index, or NULL for offset_argb */
	const uint32_t *offset_argbs;
	uint32_t offset_argb;
	/* keyed (uv16 not NULL): a GEOM block's vertices, read where they are.
	The coordinates are int16 pairs uv16_stride bytes apart by vertex index
	(uv is not read), through an affine: u = t[0][0]*qu + t[0][1]*qv +
	t[0][2], v the same with t[1]; and argb and offset_argbs (when not NULL)
	are looked up by each vertex's key, argb[(key >> argb_shift) &
	argb_key_mask], not by its index: a table of the fog's colors by
	density, or a meshlet's colors by vertex. Zero all of it (memset) for
	the plain mode */
	const int16_t *uv16;
	size_t uv16_stride;
	float uv16_transform[2][3];
	unsigned long argb_shift, offset_shift;
	uint32_t argb_key_mask, offset_key_mask;
};

/* a strip of index_count indices (NULL: vertices 0, 1, 2...) into
vertices, which must all be in front of the near plane, as the TA's
vertices, the last ending the strip: out is 32-byte aligned and takes
index_count vertices. Degenerate triangles are sent as they are (the PVR
draws nothing for them), so Halo's precompiled strips go as one strip.
Returns the vertices written */
unsigned long dc_native_strip_emit(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_native_ta_vertex *out);
unsigned long dc_native_strip_emit_reference(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_native_ta_vertex *out);

/* a strip as a list of triangles in dc_pvr's format (dc_pvr_triangles):
degenerate triangles are left out, the odd ones' winding is put back, and
a triangle that crosses the near plane is clipped there (one triangle or
two). out takes at most 6 vertices for each triangle of the strip; returns
the vertices written (a multiple of 3) */
unsigned long dc_native_strip_triangles(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_pvr_vertex *out);
/* the same, a triangle wholly beyond one edge of the view's rectangle (low,
high: in pixels, the rectangle the PVR draws of the view) left out before
it is clipped or written, whichever side of the eye its corners lie: the
same picture */
unsigned long dc_native_strip_triangles_in_view(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, struct dc_pvr_vertex *out,
	const float low[2], const float high[2]);
/* port: (phase NC2, build.py --crossings-kernel) the structure's kept
crossing triangles, each a strip of its own as dc_native_strip_triangles
takes it, with their geometry made once for every pass: the verdict (a
repeated corner, wholly behind, wholly in front), the clip at the near plane
and each output vertex's screen (dc_native_crossings_make); each pass's
coordinates and colours are made from it by dc_fk_crossings_emit
(dc_floor_kernel.h), whose assembly reads this layout */
struct dc_native_crossing
{
	/* +0 the vertices a pass writes for it (0, 3 or 6) and its polygon's
	(0, 3 or 4) */
	uint8_t written, count, unused[2];
	/* +4 each polygon vertex's corner (0-2) and, +8, one made on an edge,
	the edge's other corner (3: none); a crossing wholly in front is its
	corners in order */
	uint8_t from[4], to[4];
	/* +12 its corners (vertex indices), +18 t in 256ths, +28 t */
	uint16_t corners[3];
	uint16_t t256[4];
	uint16_t unused2;
	float t[4];
	/* +44 each polygon vertex's x, y and z on the screen */
	float screen[4][3];
} __attribute__((aligned(32)));
/* count crossings' corners (3 a crossing, as dc_native_strip_triangles' own
indices) into crossings: returns the vertices a pass writes for them */
unsigned long dc_native_crossings_make(const struct dc_native_vertex *vertices, const uint16_t *corners,
	unsigned long count, struct dc_native_crossing *crossings);
/* (phase N38) the same for several passes at once, a triangle's verdict
(degenerate, behind, off the view) made once for every drawn pass instead of
once a pass: each drawn pass's vertices into its own out[pass] (the same
values dc_native_strip_triangles_in_view writes it, a triangle clipped for
each pass as it is there), the count written the same for every drawn pass
and returned. low NULL: no off-view test */
unsigned long dc_native_strip_triangles_passes(const struct dc_native_vertex *vertices, const uint16_t *indices,
	unsigned long index_count, const struct dc_native_strip_attributes *attributes, int pass_count,
	const unsigned char *drawn, struct dc_pvr_vertex *const *out, const float low[2], const float high[2]);
/* (phase N38) whether a triangle not wholly behind the eye lies wholly
beyond one edge of the view's rectangle (low, high: in pixels), by the edge's
half-plane in clip space (x < low w at every corner, and so on), which holds
for a corner behind the eye too: drawn, it would cover none of the view's
pixels */
static inline int dc_native_off_view(const struct dc_native_vertex *vertices, unsigned long a, unsigned long b,
	unsigned long c, const float *low, const float *high)
{
	const float *p = vertices[a].clip, *q = vertices[b].clip, *r = vertices[c].clip;
	int axis;

	for (axis = 0; axis < 2; axis++)
	{
		if (p[axis] < low[axis] * p[3] && q[axis] < low[axis] * q[3] && r[axis] < low[axis] * r[3])
			return 1;
		if (p[axis] > high[axis] * p[3] && q[axis] > high[axis] * q[3] && r[axis] > high[axis] * r[3])
			return 1;
	}
	return 0;
}
/* (phase N27 step 6) a triangle across the near plane (corners as
dc_native_strip_triangles winds them) clipped once for several passes: each
drawn pass's coordinates and colours from its block of 32-byte staged lines
(x, y, z, a word not read, u, v, argb, offset) at the corners, its clipped
polygon written there as lines from first on, the same values
dc_native_strip_triangles makes; fan takes the fan's corners (3 a
triangle, returned), lines the lines written */
unsigned long dc_native_triangle_clip_staged(const struct dc_native_vertex *vertices, const unsigned long corners[3],
	void *const *blocks, int pass_count, const unsigned char *drawn, unsigned long first, uint16_t *fan,
	unsigned long *lines);

/* ---------- the native frame's kernel (phase N: an internal note, L1;
an internal note)

A structure meshlet wholly in front of the eye, from its transformed
vertices to the TA in three small loops over contiguous data, each of a
few hundred bytes of code: the vertices' outcodes (the caller's, with what
else it keys at each vertex); one walk of the GEOM sub-strips that tests
each triangle (off one edge of the view by its corners' outcodes, facing
away by its sign, its surface not visible) and keeps the drawn runs; and
each pass's TA vertices written straight through the store queues, its
coordinates from the records' int16 pairs, its colours constant or by the
vertex's key. The microbench times the stages on the console
(--microbench, "k" words); the structure's lightmap draw took it with N2's
build.py --structure-kernel until phase N14a's floor kernels replaced it
(dc_floor_kernel.h) */
struct dc_native_kernel_pass
{
	/* the pass's polygon header, 32 bytes, as dc_pvr compiles it
	(dc_native_kernel_emit's: dc_pvr_kernel_strips sends its own) */
	uint32_t header[8];
	/* its coordinates: the int16 pair at uv_offset bytes into each record,
	u = scale[0] * qu + bias[0], v = scale[1] * qv + bias[1] */
	unsigned long uv_offset;
	float scale[2], bias[2];
	/* its colours: argb and offset, or when argbs (offsets) is not NULL,
	argbs[(key >> argb_shift) & argb_mask] by each vertex's key (the
	strip writer's keyed colours, dc_native_strip_attributes) */
	uint32_t argb, offset;
	const uint32_t *argbs, *offsets;
	unsigned long argb_shift, offset_shift;
	uint32_t argb_mask, offset_mask;
};

/* each vertex's outcode: bit 0 x < low[0], 1 x > high[0], 2 y < low[1],
3 y > high[1] (the walk's; the caller may set bit 4, DC_NATIVE_OUTCODE_FAR,
for the second runs) */
#define DC_NATIVE_OUTCODE_FAR 16
void dc_native_kernel_outcodes(const struct dc_native_vertex *vertices, unsigned long count, const float low[2],
	const float high[2], uint8_t *outcodes);

/* what the walk tests a triangle by */
struct dc_native_kernel_walk
{
	/* the meshlet's index_count GEOM index bytes (bit 7 ends a sub-strip) */
	const uint8_t *bytes;
	unsigned long index_count;
	/* a triangle whose signed area times cull_sign (the even triangles';
	the odd ones' the other) is over cull_area faces away (0: no cull) */
	float cull_sign, cull_area;
	/* the triangles' surfaces: triangle t (counted across the sub-strips)
	is drawn only if bit first_surface + surfaces[t] of visible is set.
	NULL: every surface visible */
	const unsigned long *visible;
	const uint16_t *surfaces;
	unsigned long first_surface;
	/* the second runs (second_runs not NULL): the drawn triangles not all
	of whose corners have DC_NATIVE_OUTCODE_FAR (the detail map's, near
	the eye) */
	uint16_t *second_runs;
	unsigned long second_count;
};

/* the sub-strips expanded into indices (each sub-strip on an even index,
a pad before it if not) and walked once: a triangle is drawn unless all
three corners share an outcode bit of the four edges', it faces away or
its surface is not visible. The drawn runs, (first, count) pairs of
indices, into runs; returns how many (and the second runs' count in
walk->second_count) */
unsigned long dc_native_kernel_runs(const struct dc_native_vertex *vertices, const uint8_t *outcodes,
	struct dc_native_kernel_walk *walk, uint8_t *indices, uint16_t *runs);

/* the runs as one pass's TA strips through the store queues: each run's
vertices (the first twice when the run begins on an odd index, for its
winding), from sq (sq_lock's address for the destination, 32-byte
aligned); returns the address after them. records: the meshlet's GEOM
vertices, stride bytes apart. dc_native_kernel_emit: its header first */
uintptr_t dc_native_kernel_emit_runs(uintptr_t sq, const struct dc_native_vertex *vertices, const uint8_t *records,
	unsigned long stride, const uint8_t *indices, const uint16_t *runs, unsigned long run_count,
	const struct dc_native_kernel_pass *pass);
uintptr_t dc_native_kernel_emit(uintptr_t sq, const struct dc_native_vertex *vertices, const uint8_t *records,
	unsigned long stride, const uint8_t *indices, const uint16_t *runs, unsigned long run_count,
	const struct dc_native_kernel_pass *pass);

/* ---------- self-test (dc_native.c, in a build made with --native-selftest) */

/* compares each kernel with its reference and reports, on the serial port,
the largest difference and the microseconds per 1,000 vertices of each */
void dc_native_selftest(void);

#endif
