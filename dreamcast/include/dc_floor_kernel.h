/*
DC_FLOOR_KERNEL.H

The floor kernels (phase N14a: an internal note, "L1 after the floor";
an internal note): a structure meshlet from the
converter's GEOM vertices to the TA in three loops over contiguous data,
written for the SH-4's two issue slots (dc_floor_kernel_sh4.S), each with
a C reference (dc_floor_kernel.c) that the self-check build compares:
- the transform: each vertex through XMTRX (the draw's matrix with the
  meshlet's dequantisation folded in, as dc_native_transform_int16's) into
  a 32-byte staging record: the TA's command word, the screen and 1/w as
  the TA takes them, its outcode (the view's four edges and, for a
  meshlet across the near plane, a fifth bit for a corner behind it), its
  key (its index, with the fog's density from w above it) and the GEOM
  vertex's address;
- the walk: the GEOM sub-strips as stored (bit 7 ends one), each triangle
  drawn unless all three corners share an edge's bit, it faces away or its
  surface is not visible; the drawn runs as pointers into the GEOM index
  bytes, and the triangles with a corner behind the near plane for the
  clipper;
- the emission: each run as a TA strip through the store queues, each TA
  vertex from its staging record, its pass's (u, v) decoded from the GEOM
  vertex's int16 pair through the pass's scale and bias, its colours
  looked up by its key (a constant is a table of one, its mask 0).
The staging records live in the operand cache's RAM for a batch when it is
on (dc_floor_kernel.c), else in a cached buffer.

Plain C types only, as dc_pvr.h.
*/

#ifndef __HALO_DC_FLOOR_KERNEL_H
#define __HALO_DC_FLOOR_KERNEL_H

#include <stdint.h>

#include "dc_native.h"
#include "dc_pvr.h"

/* a vertex staged, 32 bytes (one cache line) */
struct dc_fk_stage
{
	uint32_t flags;           /* the TA's command word (not the strip's end) */
	float x, y, z;            /* the screen in pixels and 1/w */
	uint32_t outcode;         /* DC_FK_OUTCODE_ */
	uint32_t key;             /* its index, and above it what the frame keys by */
	const uint8_t *record;    /* its GEOM vertex */
	uint32_t spare;
};

/* the outcode's bits: past the view's edges (x < x0, x > x1, y < y0, y >
y1: a triangle whose corners all share one is not drawn) and behind the
near plane (clip z < 0, only for a meshlet across it) */
#define DC_FK_OUTCODE_EDGES 0xf
#define DC_FK_OUTCODE_NEAR 0x10
/* (phase N26, dc_fk_transform_detail's) within the detail map's range:
z > detail_far */
#define DC_FK_OUTCODE_DETAIL 0x20

/* the key's fields, as dc_xbox_native.c's: the index, the fog's density
in 256ths, the detail map's keep */
#define DC_FK_KEY_DENSITY_SHIFT 8

struct dc_fk_transform
{
	const uint8_t *records;   /* the meshlet's GEOM vertices (int16 x, y, z first) */
	unsigned long stride;     /* their size */
	struct dc_fk_stage *staging;
	unsigned long count;
	float x0, x1, y0, y1;     /* the view's rectangle */
	/* the fog's density in 256ths, (long)(w * scale + offset) clamped to
	0..maximum (scale 0 and offset 0: none) */
	float fog_scale, fog_offset;
	long fog_maximum;
	unsigned long near;       /* the meshlet crosses the near plane: its corners' DC_FK_OUTCODE_NEAR */
	/* out: the outcodes' OR and AND, the densities' OR */
	unsigned long or_codes, and_codes;
	long densest;
	/* the first vertex's key (its index in the meshlet: N14b's models
	transform a meshlet a group of vertices at a time) */
	unsigned long first_key;
	/* (phase N26, dc_fk_transform_range's alone) 1 / the detail map's
	range: DC_FK_OUTCODE_DETAIL where z is over it */
	float detail_far;
};

/* XMTRX holds the meshlet's matrix (dc_xbox_native.c's meshlet_matrix_load) */
void dc_fk_transform(struct dc_fk_transform *transform);
void dc_fk_transform_reference(const dc_native_matrix *matrix, struct dc_fk_transform *transform);
/* (phase N26) the same, DC_FK_OUTCODE_DETAIL in each outcode where z >
detail_far */
void dc_fk_transform_range(struct dc_fk_transform *transform);
void dc_fk_transform_range_reference(const dc_native_matrix *matrix, struct dc_fk_transform *transform);

/* (phase N26) the detail map's keep into each staging record's key (bits
17 up), floor_detail's (dc_xbox_native.c): its fade from z, 0 at far (1 /
the range), 1 at near (1 / where the fade starts), (z - far) / span between
(span = near - far, as the C makes it), 1 behind the near plane; times the
fog's keep at the key's density with fog_keeps (fog_tables.keeps; NULL: no
fog) */
struct dc_fk_detail
{
	struct dc_fk_stage *staging;
	unsigned long count;
	float far, span, half, f255;
	const uint32_t *fog_keeps;
	float near;               /* (the reference's) */
	const uint8_t *list;      /* (phase D1, dc_fk_detail_keys_list's) the records' indices, count of them */
};

void dc_fk_detail_keys(struct dc_fk_detail *detail);
void dc_fk_detail_keys_reference(struct dc_fk_detail *detail);

#if defined(HALO_DC_DETAIL_LAZY) || defined(HALO_DC_DETAIL_LAZY_AB)
/* (phase D1) the same for the listed records alone: staging[list[i]] for i
under count, each by the same instructions */
void dc_fk_detail_keys_list(struct dc_fk_detail *detail);
void dc_fk_detail_keys_list_reference(struct dc_fk_detail *detail);

struct dc_fk_run;

/* (phases D1 and D3) the meshlet's runs cut to their triangles with a
corner within the detail map's range (an outcode's DC_FK_OUTCODE_DETAIL),
as dc_xbox_native.c's driver_detail cut them, into out; each position the
cut runs take marked (marks[p] 1) and listed once (list, listed of them;
a position already marked is not listed again). Returns the cut runs'
count. In assembly (dc_floor_kernel_sh4.S); the reference in C */
struct dc_fk_detail_cut
{
	const struct dc_fk_run *runs;       /* +0 */
	unsigned long run_count;            /* +4 */
	const struct dc_fk_stage *staging;  /* +8 */
	struct dc_fk_run *out;              /* +12 */
	uint8_t *marks;                     /* +16 */
	uint8_t *list;                      /* +20 */
	unsigned long listed;               /* +24: out */
};

unsigned long dc_fk_detail_cut(struct dc_fk_detail_cut *cut);
unsigned long dc_fk_detail_cut_reference(struct dc_fk_detail_cut *cut);
#endif

/* a run of a sub-strip's drawn triangles: its first index's byte, the
indices it takes (3 or more), and whether its first triangle is an odd one
of its sub-strip (the TA winds a strip from its first: an odd run's first
vertex is sent twice) */
struct dc_fk_run
{
	const uint8_t *first;
	uint16_t count;
	uint16_t odd;
};

/* a triangle across the near plane, to be clipped: its first index's byte
and its parity in its sub-strip */
struct dc_fk_crossing
{
	const uint8_t *first;
	unsigned long odd;
};

struct dc_fk_walk
{
	const uint8_t *bytes;     /* the meshlet's GEOM index bytes */
	unsigned long index_count;
	const struct dc_fk_stage *staging;
	/* a triangle whose area on the screen times cull_sign (the even
	triangles'; the odd ones' the other) is over cull_area faces away */
	float cull_sign, cull_area;
	/* the surfaces' visibility: NULL, every one visible */
	const unsigned long *visible;
	const uint16_t *surfaces;
	unsigned long first_surface;
	/* the meshlet crosses the near plane: the triangles with a corner
	behind it (not all three) into crossings */
	struct dc_fk_crossing *crossings;
	unsigned long crossing_count;
	/* (dc_fk_walk_front's: a bit a triangle, in the surfaces' order, set
	where it is visible; at least a word past the last) */
	const uint32_t *mask;
};

/* (phase N26) a meshlet's triangles' mask from the game's surface bits:
each triangle's bit from the word at visible + offsets[t] bytes, shifted
down by -shifts[t]; returns the mask words' OR. offsets has one entry past
the last read */
unsigned long dc_fk_mask(uint32_t *mask, const uint16_t *offsets, const int8_t *shifts, unsigned long count,
	const unsigned long *visible);

/* the drawn runs into runs (at most the meshlet's triangles); returns how
many, and the crossing triangles' count in walk->crossing_count */
unsigned long dc_fk_walk(struct dc_fk_walk *walk, struct dc_fk_run *runs);
/* the same in assembly for a meshlet wholly in front of the near plane
(no crossings), the surfaces' visibility from walk->mask */
unsigned long dc_fk_walk_front(struct dc_fk_walk *walk, struct dc_fk_run *runs);
/* (N14b) the same in assembly for a meshlet across the near plane with
every surface visible (a model's): the crossings as dc_fk_walk lists them */
unsigned long dc_fk_walk_near(struct dc_fk_walk *walk, struct dc_fk_run *runs);
/* (N14a's Deferred) the same with the surfaces' visibility from walk->mask,
as dc_fk_walk_front's: the structure's meshlets across the near plane */
unsigned long dc_fk_walk_near_mask(struct dc_fk_walk *walk, struct dc_fk_run *runs);

/* a pass of the runs, from sq (a 32-byte block in the store queues'
area); the colours argbs[(key >> s) & m] with s, m as the pass's (a
constant: a table of one, mask 0) */
struct dc_fk_emit
{
	const struct dc_fk_run *runs;
	unsigned long run_count;
	uintptr_t sq;
	const struct dc_fk_stage *staging;
	unsigned long uv_offset;  /* the int16 (u, v) pair's offset in a GEOM vertex */
	float su, sv, bu, bv;     /* u = su * qu + bu, v = sv * qv + bv */
	const uint32_t *argbs;
	long argb_shift;          /* shld's: 2 - the key's shift (the index times 4) */
	uint32_t argb_mask;       /* the key's mask times 4 */
	const uint32_t *offsets;
	long offset_shift;
	uint32_t offset_mask;
	/* (N14b, a model's coordinates' affine) u += cu * qv, v += cv * qu,
	after the scale and bias; 0 and 0: the structure's */
	float cu, cv;
	/* (phase N33, GEOM version 2) records not NULL: the runs' bytes are
	the meshlet's position bytes (their staging records), and each index's
	GEOM vertex, for its (u, v), is the byte wedges bytes on (the meshlet's
	index bytes) at records + its number * stride (16 or 20); NULL: the
	staging record's own (version 1, the models) */
	long wedges;              /* +68 */
	const uint8_t *records;   /* +72 */
	unsigned long stride;     /* +76 */
};

/* returns the address after the last vertex */
uintptr_t dc_fk_emit(const struct dc_fk_emit *emit);

#ifdef HALO_DC_FAR_VERTEX_LIGHT
/* (phase P1K, build.py --far-vertex-light) argbs DC_FK_LIT: a structure base
pass's (GEOM version 2's) TA vertices coloured by their own GEOM vertex's pad
word (+14: the converter's --trim-vertex-light, the lightmap there times the
material colour, 1RRRRRGGGGGBBBBB), expanded as dc_fk_lit_argb; their offset
colour's alpha the fog's density at their 1/w, offsets a byte table indexed by
the float's bits >> 16 (dc_fk_lit_fog's, biased so that the index is the
bits' own), the offset's RGB 0: the PVR's vertex fog. argb_shift, argb_mask,
offset_shift and offset_mask are not read (dc_floor_kernel_sh4.S's
dc_fk_emit_lit, _20; version 1's dc_fk_emit_lit_v1) */
#define DC_FK_LIT ((const uint32_t *)1)
/* the fog table's floats: 1/w from 2^(DC_FK_LIT_FOG_LOW - 127) (w 32768) to 2,
128 entries an octave (the float's top 7 mantissa bits) */
#define DC_FK_LIT_FOG_LOW 112
#define DC_FK_LIT_FOG_BYTES ((128 - DC_FK_LIT_FOG_LOW) * 128)

static inline uint32_t dc_fk_lit_argb(uint16_t light)
{
	uint32_t y = ((uint32_t)(light >> 10) & 31) << 16 | ((uint32_t)(light >> 5) & 31) << 8 | (light & 31);

	return 0xff000000u | y << 3 | ((y >> 2) & 0x070707);
}

/* the table's density for 1/w's float bits, as the assembly reads it (no
clamp: the game's far clip is far nearer than w 32768, and a far meshlet's
vertices are past 20 wu, so 1/w is within the table's octaves) */
static inline uint32_t dc_fk_lit_offset(const uint8_t *table, uint32_t bits)
{
	return (uint32_t)table[bits >> 16] << 24;
}
#endif

struct dc_fk_crossings;
#if defined(HALO_DC_CROSSINGS_KERNEL) || defined(HALO_DC_CROSSINGS_KERNEL_AB)
/* (phase NC2, build.py --crossings-kernel) a pass's kept crossing triangles
from their records (struct dc_native_crossing, dc_native_crossings_make's),
each as dc_native_strip_triangles writes it, to the TA by the store queues
from sq: each corner's (u, v) from its int16 pair at uv16 + its vertex *
stride through the affine (attribute_uv's sums), its colours by its key
(vertices[corner].key, as dc_fk_colours' shift and mask), the polygon's
vertices lerped where the near plane cut an edge, the fan's triangles each
a strip of 3 (dc_floor_kernel_sh4.S). Returns the address after the last */
struct dc_fk_crossings
{
	const void *records;          /* +0 */
	unsigned long count;          /* +4 */
	uintptr_t sq;                 /* +8 */
	const void *vertices;         /* +12 struct dc_native_vertex */
	const uint8_t *uv16;          /* +16 */
	unsigned long stride;         /* +20 */
	float affine[2][3];           /* +24 */
	const uint32_t *argbs;        /* +48 */
	long argb_shift;              /* +52 */
	uint32_t argb_mask;           /* +56 */
	const uint32_t *offsets;      /* +60 */
	long offset_shift;            /* +64 */
	uint32_t offset_mask;         /* +68 */
};
uintptr_t dc_fk_crossings_emit(const struct dc_fk_crossings *crossings);
#endif

/* (N59's find, build.py --pair-emit, or the A/B windows of --pair-emit-ab:
a structure meshlet's base and lightmap passes, GEOM version 2's, in one
loop: the base's to the TA by the store queues from ta.sq, the lightmap's to
its list's memory from memory.sq (32-byte aligned) through the operand
cache. The two share the runs, staging, wedges, records, stride and the
keys' shifts and masks (dc_floor_kernel_sh4.S); each vertex as
dc_fk_emit_shared_*'s for its pass. Returns ta's next address) */
#if defined(HALO_DC_PAIR_EMIT) || defined(HALO_DC_PAIR_EMIT_AB)
struct dc_fk_emit_pair
{
	struct dc_fk_emit ta;     /* +0 */
	struct dc_fk_emit memory; /* +80 */
};

typedef char verify_dc_fk_emit_size[sizeof(struct dc_fk_emit) == 80 ? 1 : -1];
uintptr_t dc_fk_emit_pair_shared(const struct dc_fk_emit_pair *pair);
uintptr_t dc_fk_emit_pair_shared_20(const struct dc_fk_emit_pair *pair);
/* whether the two can go in one loop: version 2's, the same runs and
stride, base and lightmap pairs, the same keys' shifts and masks */
static inline int dc_fk_emit_pairable(const struct dc_fk_emit *ta, const struct dc_fk_emit *memory)
{
	return ta->records && memory->records == ta->records && (ta->stride == 16 || ta->stride == 20) &&
		memory->stride == ta->stride && ta->runs == memory->runs && ta->run_count == memory->run_count &&
		ta->staging == memory->staging && ta->wedges == memory->wedges && ta->uv_offset == 6 &&
		memory->uv_offset == 10 && ta->cu == 0.0f && ta->cv == 0.0f && memory->cu == 0.0f && memory->cv == 0.0f &&
		ta->argb_mask == memory->argb_mask && ta->offset_mask == memory->offset_mask &&
		(!ta->argb_mask || ta->argb_shift == memory->argb_shift) &&
		(!ta->offset_mask || ta->offset_shift == memory->offset_shift);
}
#endif
uintptr_t dc_fk_emit_reference(const struct dc_fk_emit *emit);

/* the emission's colours from a key's shift and mask, and a table (NULL:
the constant, which must stay where it is while the pass is sent) */
static inline void dc_fk_colours(const uint32_t **table, long *shift, uint32_t *mask, const uint32_t *keyed,
	const uint32_t *constant, unsigned long key_shift, uint32_t key_mask)
{
	*table = keyed ? keyed : constant;
	*shift = 2 - (long)key_shift;
	*mask = keyed ? key_mask << 2 : 0;
}

/* (N14b) a model meshlet's lit colours: each vertex's normal (GEOM's int8
three at +10) lit by three directional lights and an ambient as
dc_native_light_directional lights it (n.l clamped, one ftrv by the colour
matrix XMTRX holds: dc_native_lights_prepare's), then packed as
dc_native_colors_pack, the channels times scale first and at most cap
(colors_pack_scaled's: channel_byte(scale)), the alpha given. A group of
vertices at a time, each with its lights' directions (a node's: turned
into its space, and the int8 normals' 1/127 in them) */
struct dc_fk_light_group
{
	unsigned long first, count;
	float direction[3][4];   /* w 0 */
};

struct dc_fk_light
{
	const uint8_t *records;  /* the meshlet's GEOM vertices */
	unsigned long stride;
	uint32_t *colours;       /* by vertex index */
	const struct dc_fk_light_group *groups;
	unsigned long group_count;
	uint32_t cap;            /* channel_byte(scale) */
	uint32_t alpha;          /* the alpha's byte << 24 */
	float scale, f255, half; /* scale, 255, 0.5 */
};

/* XMTRX holds the colour matrix */
void dc_fk_light(const struct dc_fk_light *light);
/* (phase N51, build.py --fk-two-in-flight: the same bits, a vertex's clamps
beside the next one's lighting) */
#if defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
void dc_fk_light_two(const struct dc_fk_light *light);
#endif
void dc_fk_light_reference(const struct dc_native_light_set *set, const struct dc_fk_light *light);

/* the TA vertices a pass of the runs sends */
static inline unsigned long dc_fk_ta_vertices(const struct dc_fk_run *runs, unsigned long run_count)
{
	unsigned long total = 0, run;

	for (run = 0; run < run_count; run++)
		total += runs[run].count + runs[run].odd;
	return total;
}

/* (phase N25, build.py --floor-driver) a model meshlet's groups of
vertices transformed in one call: each group's matrix (its node's screen
matrix, or the blend of its two nodes', with the block's dequantisation:
dc_xbox_native.c's model_floor_matrix, the same arithmetic in its order)
into XMTRX, then the transform kernel over its vertices. A node's screen
matrix is made where its stamp is not the model's serial (model_floor_
screen's: to_screen times its rows, and its scale). A draw of one node: its
one group single, screens its to_screen, made the serial's own address */
struct dc_fk_group
{
	uint16_t first, count;
	uint8_t a, b, weight, single;
};

struct dc_fk_groups
{
	const struct dc_fk_group *groups;   /* +0 */
	unsigned long group_count;          /* +4 */
	const float (*rows)[3][4];          /* +8 the draw's nodes' rows (rasterizer_set_model_skinning's) */
	dc_native_matrix *screens;          /* +12 their screen matrices */
	float *scales;                      /* +16 their rows' first column's length */
	unsigned long *made;                /* +20 their stamps */
	unsigned long serial;               /* +24 the model's */
	const dc_native_matrix *to_screen;  /* +28 */
	float step;                         /* +32 the block's position step */
	float origin[3];                    /* +36 the meshlet's */
	float weight_scale;                 /* +48 1/255 */
	/* +52 records and staging at the meshlet's first vertex, x0..y1 and
	near as the kernel wants them; out its or_codes, and_codes over the
	groups */
	struct dc_fk_transform *transform;
	void (*kernel)(struct dc_fk_transform *transform); /* +56 dc_fk_transform_plain or _near */
	const uint8_t *records;             /* +60 the meshlet's GEOM vertices (16 bytes each) */
	struct dc_fk_stage *staging;        /* +64 */
	/* the lights' (dc_fk_light_groups): the draw's three directions, its
	nodes' directions in their spaces and their stamps, the stamp a side
	wants (the draw's serial twice, plus the side) and its 1/127 (negative
	for the back) */
	const float (*lights)[3];           /* +68 */
	float (*directions)[3][4];          /* +72 */
	unsigned long *directions_made;     /* +76 */
	struct dc_fk_light_group *light_groups; /* +80 */
	unsigned long light_made;           /* +84 */
	float light_scale;                  /* +88 */
};

/* (the transform's variants without the fog, which a model's draw takes) */
void dc_fk_transform_plain(struct dc_fk_transform *transform);
void dc_fk_transform_near(struct dc_fk_transform *transform);
/* (phase N51, build.py --fk-two-in-flight: the transforms' bits with two
vertices in flight, dc_floor_kernel_sh4.S: a model's plain and near, the
structure's fog, near fog, range fog and range near fog; --fk-two-in-flight-ab
its A/B disc's windows) */
#if defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
void dc_fk_transform_plain_two(struct dc_fk_transform *transform);
void dc_fk_transform_near_two(struct dc_fk_transform *transform);
void dc_fk_transform_fog_two(struct dc_fk_transform *transform);
void dc_fk_transform_range_fog_two(struct dc_fk_transform *transform);
void dc_fk_transform_near_fog_two(struct dc_fk_transform *transform);
void dc_fk_transform_range_near_fog_two(struct dc_fk_transform *transform);
#endif
/* (phase N111's R, build.py --fk-range-two: the range transforms without fog, two vertices in flight) */
#if defined(HALO_DC_FK_RANGE_TWO) || defined(HALO_DC_FK_RANGE_TWO_AB)
void dc_fk_transform_range_plain_two(struct dc_fk_transform *transform);
void dc_fk_transform_range_near_two(struct dc_fk_transform *transform);
#endif
#if defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
#define DC_FK_TWO(two, one) (DC_AB3(DC_AB3_FK_TWO) ? two : one)
#elif defined(HALO_DC_FK_TWO_IN_FLIGHT)
#define DC_FK_TWO(two, one) two
#else
#define DC_FK_TWO(two, one) one
#endif
#define DC_FK_TRANSFORM_PLAIN DC_FK_TWO(dc_fk_transform_plain_two, dc_fk_transform_plain)
#define DC_FK_TRANSFORM_NEAR DC_FK_TWO(dc_fk_transform_near_two, dc_fk_transform_near)
#define DC_FK_LIGHT DC_FK_TWO(dc_fk_light_two, dc_fk_light)
#if defined(HALO_DC_FK_TWO_IN_FLIGHT) || defined(HALO_DC_FK_TWO_IN_FLIGHT_AB)
/* (the front walk with its tests as values, one branch where a run opens or
closes; in a check build, dc_fk_walk_front's runs too, compared) */
unsigned long dc_fk_walk_front_two(struct dc_fk_walk *walk, struct dc_fk_run *runs);
#if defined(HALO_DC_FK_SCHEDULED) || defined(HALO_DC_FK_SCHEDULED_CHECK)
/* (FKS, build.py --fk-scheduled: its triangle loop software-pipelined by one corner, the same runs;
dc_floor_kernel_scheduled_sh4.S) */
unsigned long dc_fks_walk_front_two(struct dc_fk_walk *walk, struct dc_fk_run *runs);
#endif
#ifdef HALO_DC_FLOOR_CHECK
unsigned long dc_fk_walk_front_both(struct dc_fk_walk *walk, struct dc_fk_run *runs);
#define DC_FK_WALK_FRONT DC_FK_TWO(dc_fk_walk_front_both, dc_fk_walk_front)
#elif defined(HALO_DC_FK_SCHEDULED_CHECK)
unsigned long dc_pvr_frames(void);
#define DC_FK_WALK_FRONT DC_FK_TWO((dc_pvr_frames() & 1 ? dc_fks_walk_front_two : dc_fk_walk_front_two), dc_fk_walk_front)
#elif defined(HALO_DC_FK_SCHEDULED)
#define DC_FK_WALK_FRONT DC_FK_TWO(dc_fks_walk_front_two, dc_fk_walk_front)
#else
#define DC_FK_WALK_FRONT DC_FK_TWO(dc_fk_walk_front_two, dc_fk_walk_front)
#endif
#else
#define DC_FK_WALK_FRONT dc_fk_walk_front
#endif
/* (N51's Deferred, build.py --near-walk-two, or the A/B windows of
--opus-small-ab: the near walk with its tests as values, the same runs and
crossings; --near-walk-two-check walks dc_fk_walk_near too and compares) */
#if defined(HALO_DC_NEAR_WALK_TWO) || defined(HALO_DC_OPUS_SMALL_AB) || defined(HALO_DC_N76_AB)
unsigned long dc_fk_walk_near_two(struct dc_fk_walk *walk, struct dc_fk_run *runs);
#endif
#if defined(HALO_DC_NEAR_WALK_TWO_CHECK)
unsigned long dc_fk_walk_near_both(struct dc_fk_walk *walk, struct dc_fk_run *runs);
#define DC_FK_WALK_NEAR dc_fk_walk_near_both
#elif defined(HALO_DC_NEAR_WALK_TWO)
#define DC_FK_WALK_NEAR dc_fk_walk_near_two
#elif defined(HALO_DC_OPUS_SMALL_AB)
#define DC_FK_WALK_NEAR (DC_AB3(DC_AB3_NEAR_WALK_TWO) ? dc_fk_walk_near_two : dc_fk_walk_near)
#elif defined(HALO_DC_N76_AB)
#define DC_FK_WALK_NEAR (DC_AB3(DC_AB3_N76_NEAR_WALK_TWO) ? dc_fk_walk_near_two : dc_fk_walk_near)
#else
#define DC_FK_WALK_NEAR dc_fk_walk_near
#endif

void dc_fk_groups_transform(struct dc_fk_groups *job);
/* (no float arguments: GCC's SH-4 passes the first in fr5, little-endian)
the meshlet's sphere (its centre, its radius a step wider) against the
view's five planes (near, left, right, top, bottom, in to_screen's space):
bit 0 wholly outside one, bit 1 behind the near plane (dc_xbox_native.c's
model_floor_outside: through each of its groups' nodes, made) */
struct dc_geometry_meshlet;
unsigned long dc_fk_groups_outside(const struct dc_fk_groups *job, const float (*planes)[4],
	const struct dc_geometry_meshlet *meshlet);
/* a node's screen matrix and scale, made (the same as dc_fk_groups_transform
makes them) */
void dc_fk_node_screen(const dc_native_matrix *to_screen, const float (*rows)[4], dc_native_matrix *screen,
	float *scale);
/* XMTRX = a group's matrix (the screens made): dc_fk_groups_transform's */
void dc_fk_group_matrix(const struct dc_fk_groups *job, const struct dc_fk_group *group);
/* (N76 item 1, build.py --groups-pipelined: the four above, the same bits,
the matrices by pairs and scheduled, the next group's screens prefetched) */
void dc_fk_groups_transform2(struct dc_fk_groups *job);
unsigned long dc_fk_groups_outside2(const struct dc_fk_groups *job, const float (*planes)[4],
	const struct dc_geometry_meshlet *meshlet);
void dc_fk_node_screen2(const dc_native_matrix *to_screen, const float (*rows)[4], dc_native_matrix *screen,
	float *scale);
void dc_fk_group_matrix2(const struct dc_fk_groups *job, const struct dc_fk_group *group);
/* a draw of many nodes: each group's light group (dc_fk_light's), its
directions its node's (made where their stamp is not light_made:
dc_xbox_native.c's model_floor_directions) or the blend of its two nodes'
(model_floor_light's), the same arithmetic in its order */
void dc_fk_light_groups(const struct dc_fk_groups *job);

/* the operand cache's RAM (8 KB at DC_FK_OCR) on for a batch, and off:
the half of the cache that becomes RAM written back and invalidated first;
off, the half the batch used (address bit 12 is not in its index while the
RAM is on) */
#define DC_FK_OCR 0x7c001000u
/* (0: not on, no memory for its lines' purge) */
int dc_fk_ocr_on(void);
void dc_fk_ocr_off(void);

#endif
