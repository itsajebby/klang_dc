/*
DC_GEOMETRY.H

The converter's geometry blocks (dreamcast/tools/convert_map/FORMAT.md,
"GEOM"; geometry.py makes them, the trim plug-in puts them in the tag data
in place of the Xbox buffers' data): a structure material's or a model
part's meshlets, in the layout the native paths read once
(dc_xbox_native.c). A vertex buffer whose pad word is DC_GEOMETRY_MARK has
one at its buffer object's Data.

Plain C types only (as dc_pvr.h).
*/

#ifndef __HALO_DC_GEOMETRY_H
#define __HALO_DC_GEOMETRY_H

#include <stdint.h>

#define DC_GEOMETRY_VERSION 1
/* (phase N33, convert --geom-shared-positions: a structure block whose
meshlets' vertices are ordered with the first of each distinct position
first, position_count of them, and a byte an index naming its position at
positions_offset, bit 7 as the index byte's; everything else version 1's,
so a version-1 reader draws it as it was) */
#define DC_GEOMETRY_VERSION_SHARED 2
#define DC_GEOMETRY_MARK 0x4547 /* the vertex buffer's pad word: "GE" */
#define DC_GEOMETRY_MESHLET_VERTICES 128
/* (the converter keeps a meshlet within these: its triangles, and its
indices with each sub-strip begun on an even one) */
#define DC_GEOMETRY_MESHLET_TRIANGLES 256
#define DC_GEOMETRY_MESHLET_INDICES 512
#define DC_GEOMETRY_END_OF_STRIP 0x80
#define DC_GEOMETRY_NO_VERTEX 0xffff

enum
{
	DC_GEOMETRY_KIND_STRUCTURE,
	DC_GEOMETRY_KIND_MODEL,
};

#define DC_GEOMETRY_NORMALS 0x1
#define DC_GEOMETRY_NODES 0x2
/* (phase N61's F1, convert --trim-fp-facing: a first-person model part's
meshlets whose triangles face away from where the eye usually is, each
marked with its one node in position_count; DC_GEOMETRY_NO_NODE for the
others. A reader that doesn't test them draws the block as it was) */
#define DC_GEOMETRY_FACING 0x4
#define DC_GEOMETRY_NO_NODE 0xffff
/* (phase N61, the user's pick of 2026-11-02: convert --trim-fp-baked) a
quarter-view first-person part's light baked: each vertex's normal[0] is
its shade x 32 (fp_bake.py's SHADE_STEP), its colour that times the
header's tint (shade_fit: a light toward d counts its colour times
max(0, a + b . d), b in the camera's frame); and a block's baked twin
(--trim-fp-baked twin, the A/B disc's) shaded_twin bytes after it */
#define DC_GEOMETRY_SHADED 0x8
/* (phase FPR7R, convert --trim-fp-redesign-range) a shaded part whose atlas is
stored at its full range and whose vertex shades are lowered to match: its
tint's light is clamped at half, so it draws as the half-range atlas with
the shade 2 did (fp_redesign.range_shade). A reader that ignores the flag
draws it brighter where the light passes half */
#define DC_GEOMETRY_SHADE_HALF 0x40
/* (phase FP1, convert --trim-fp-dark: a first-person model part's table of the meshlets that draw nothing in any
pose of a first-person animation, 4 x dark_table bytes in from the block (the header's u16 at offset 10): u8 rows, u8 mask bytes (1, 2 or 4), u16 0;
then each animation graph's row: u16 the graph's tag index, u8 its first animation, u8 the count of animations,
that many masks (bit m: meshlet m), padded to 4. A reader that ignores the flag draws the block as it was) */
#define DC_GEOMETRY_DARK 0x20
/* (phase FPS, convert --trim-fp-screens-opaque: a first-person model part that is a redesign's screens drawn opaque
(fp_screens.py): shaded, drawn unlit and a little nearer, each numeric screen's vertices moved to the cell of its
frame by the game (dc_xbox_native.c's fp_screens). A reader that ignores it draws every digit at frame 0. A model's
flag: 0x40 is the structure's DC_GEOMETRY_FAR) */
#define DC_GEOMETRY_SCREENS 0x80
/* (phase G1, convert --trim-geom-pieces: a structure block whose meshlets'
triangles are grouped by their surfaces' subcluster signatures, each group
(a piece) whole sub-strips, with a table at pieces_offset: a u16 a meshlet,
its first piece, and one past the last meshlet's; then, 4-byte aligned, the
pieces (struct dc_geometry_piece). Every surface of a piece is shown
together (the game's surface flags are a function of its subclusters and
marks), so its first surface stands for it. A reader that doesn't know the
flag draws the block as it was) */
#define DC_GEOMETRY_PIECES 0x10
#define DC_GEOMETRY_PIECES_MOST 32
/* (phase BAE, convert --trim-far-versions: a structure block that is a far version of other surfaces, drawn in
their place by a view whose eye is in its box (structure_visibility.c); its record at the header's shaded_twin
offset: struct dc_geometry_far; mask_count masks of the surfaces it replaces, by word; zone_count zones (struct
dc_geometry_far_zone: a subcluster, and the far surfaces over the originals it names, as masks in the pool); then the
pool. A mask is a 32-bit word of the game's surface flags and the bits it sets there. No cluster names the block's
own surfaces, so a reader that doesn't know the flag never draws it) */
#define DC_GEOMETRY_FAR 0x40
/* (phase P1's equivalent, convert --trim-vertex-light: a structure block whose vertices' pad words hold the drawn
lightmap's colour at each vertex times the shader's material colour, 1RRRRRGGGGGBBBBB since phase P1K: build.py
--far-vertex-light lights its far meshlets by them, in the floor kernel's emission, dc_fk_emit_lit) */
#define DC_GEOMETRY_LIT 0x80

struct dc_geometry_far
{
	char magic[4];                 /* FARV */
	float low[3], high[3];         /* the eye box */
	uint32_t zone_count, mask_count;
};

struct dc_geometry_far_mask
{
	uint32_t word, bits;
};

struct dc_geometry_far_zone
{
	uint32_t subcluster, far_first, far_count;
};

/* (phase G1F, convert --trim-far-structure: a far version of the structure a zone a subcluster, magic FARZ in place of
FARV: struct dc_geometry_far_zones, zone_count rows of struct dc_geometry_far_structure_zone (its subcluster, the
distance from the subcluster's box at 2 views past which its far version is within a pixel, its far surfaces' and its
originals' masks in the pool), then the pool of struct dc_geometry_far_mask. Drawn by the lightmap pass alone: the
bake carries the base map's mean) */
struct dc_geometry_far_zones
{
	char magic[4];                 /* FARZ */
	uint32_t zone_count, pad;
};

struct dc_geometry_far_structure_zone
{
	uint32_t subcluster;
	float reach;
	uint32_t far_first, far_count, mine_first, mine_count;
};

struct dc_geometry_header
{
	char magic[4];                 /* GEOM */
	uint8_t version, kind, vertex_size, flags;
	uint16_t meshlet_count;
	uint16_t dark_table;           /* model, DC_GEOMETRY_DARK: its table of dark meshlets, in 4-byte units from the block */
	uint32_t xbox_vertex_count;
	uint32_t triangle_count;
	float position_step;
	float uv_step;
	uint32_t vertex_count;         /* the block's, over its meshlets */
	uint32_t xbox_map_offset;      /* structure: u16 an Xbox vertex, its block vertex */
	uint32_t device_strip_length;  /* model: its device strip's length */
	float shade_fit[4];            /* model, DC_GEOMETRY_SHADED: a, b (above) */
	uint32_t shaded_twin;          /* model: the offset to its baked twin, 0 for none; structure, DC_GEOMETRY_FAR: its record's */
	uint32_t pieces_offset;        /* structure, DC_GEOMETRY_PIECES: its pieces' table */
};

/* (phase G1) a piece: a surface of it (in the material), its first index
byte and first triangle in the meshlet, and the positions its strips name
(version 2's position bytes; version 1's vertices), low and one past high */
struct dc_geometry_piece
{
	uint16_t surface;
	uint16_t index_first;
	uint16_t triangle_first;
	uint8_t position_low, position_high;
};

struct dc_geometry_meshlet
{
	float center[3];
	float radius;
	float origin[3];               /* a position is origin + q * position_step */
	float uv_origin[2];            /* a base map coordinate is uv_origin + q * uv_step */
	uint32_t vertices_offset;      /* from the block's start */
	uint32_t indices_offset;       /* u8 local indices, DC_GEOMETRY_END_OF_STRIP on each sub-strip's last */
	uint32_t surfaces_offset;      /* structure: u16 a triangle, its surface in the material */
	uint32_t positions_offset;     /* (version 2) u8 an index, its position (0: none) */
	uint16_t vertex_count;
	uint16_t index_count;
	uint16_t triangle_count;
	uint16_t surface_low, surface_high;
	uint16_t position_count;       /* (version 2) its first vertices, one a position; a model part's
	                                  with DC_GEOMETRY_FACING: the node of a meshlet facing away */
};

/* a structure vertex (16 bytes; 20 with normals) */
struct dc_geometry_structure_vertex
{
	int16_t position[3];
	int16_t uv[2];                 /* base map: uv_origin + q * uv_step */
	int16_t lightmap_uv[2];        /* the Xbox's: (q*2 + 1)/65535 */
	uint16_t pad;
	int8_t normal[3];              /* (with DC_GEOMETRY_NORMALS: x 127) */
	uint8_t pad2;
};

/* a model vertex (16 bytes) */
struct dc_geometry_model_vertex
{
	int16_t position[3];
	int16_t uv[2];                 /* the Xbox's: (q*2 + 1)/65535 */
	int8_t normal[3];              /* x 127 */
	uint8_t nodes[2];              /* in the model's nodes */
	uint8_t weight;                /* node 0's, /255 (the Xbox's NORMSHORT1 weight); node 1 has the rest */
};

typedef char verify_dc_geometry_header_size[sizeof(struct dc_geometry_header) == 64 ? 1 : -1];
typedef char verify_dc_geometry_meshlet_size[sizeof(struct dc_geometry_meshlet) == 64 ? 1 : -1];
typedef char verify_dc_geometry_piece_size[sizeof(struct dc_geometry_piece) == 8 ? 1 : -1];
typedef char verify_dc_geometry_model_vertex_size[sizeof(struct dc_geometry_model_vertex) == 16 ? 1 : -1];

static inline const struct dc_geometry_meshlet *dc_geometry_meshlets(const struct dc_geometry_header *block)
{
	return (const struct dc_geometry_meshlet *)(block + 1);
}

static inline const void *dc_geometry_at(const struct dc_geometry_header *block, uint32_t offset)
{
	return (const char *)block + offset;
}

/* (phase G1F) a structure block that is the far structure (FARZ): its record, or NULL */
static inline const struct dc_geometry_far_zones *dc_geometry_far_zones(const struct dc_geometry_header *block)
{
	const struct dc_geometry_far_zones *record;

	if (!(block->flags & DC_GEOMETRY_FAR) || !block->shaded_twin)
		return 0;
	record = (const struct dc_geometry_far_zones *)((const char *)block + block->shaded_twin);
	return record->magic[0] == 'F' && record->magic[1] == 'A' && record->magic[2] == 'R' && record->magic[3] == 'Z' ?
		record : 0;
}

/* (phase BAE2's F, convert --trim-far-versions-one-pass) a far block drawn by its lightmap pass alone: G1F's far
structure (FARZ), or a far version whose record's magic is FAR1 in place of FARV (its bake carries each shader's colour
and base map's mean, as FARZ's) */
static inline int dc_geometry_far_one_pass(const struct dc_geometry_header *block)
{
	const char *magic;

	if (!(block->flags & DC_GEOMETRY_FAR) || !block->shaded_twin)
		return 0;
	magic = (const char *)block + block->shaded_twin;
	return magic[0] == 'F' && magic[1] == 'A' && magic[2] == 'R' && (magic[3] == 'Z' || magic[3] == '1');
}

/* a block of a version this game reads */
static inline int dc_geometry_version_read(unsigned version)
{
	return version == DC_GEOMETRY_VERSION || version == DC_GEOMETRY_VERSION_SHARED;
}

/* (version 2) the meshlet's position bytes; NULL in a version-1 block */
static inline const uint8_t *dc_geometry_positions(const struct dc_geometry_header *block,
	const struct dc_geometry_meshlet *meshlet)
{
	return block->version == DC_GEOMETRY_VERSION_SHARED && meshlet->positions_offset ?
		(const uint8_t *)block + meshlet->positions_offset : NULL;
}

/* (phase G1) the block's pieces' table: each meshlet's first piece (NULL
where it has none), and the pieces after it */
static inline const uint16_t *dc_geometry_piece_firsts(const struct dc_geometry_header *block)
{
	return (block->flags & DC_GEOMETRY_PIECES) && block->pieces_offset ?
		(const uint16_t *)((const char *)block + block->pieces_offset) : NULL;
}

static inline const struct dc_geometry_piece *dc_geometry_pieces(const struct dc_geometry_header *block)
{
	return (const struct dc_geometry_piece *)((const char *)block + ((block->pieces_offset +
		2 * ((unsigned long)block->meshlet_count + 1) + 3) & ~3ul));
}

/* (dc_xbox_native.c) the device's reading of what may be a GEOM block where
it expected an Xbox buffer's data: the block read back into the Xbox's
format for a stream of stride bytes (32 or 8), or a model part's device
strip (stride 2); data itself when it is no block */
const void *dc_geometry_device_data(const void *data, unsigned long stride);

#endif
