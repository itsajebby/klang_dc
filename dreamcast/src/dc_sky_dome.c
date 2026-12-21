/*
DC_SKY_DOME.C

Phase N65 (build.py --sky-panorama; an internal note):
the sky baked into one texture on a dome of a few dozen vertices, in place of
the sky model's parts. The texture is the converter's (FORMAT.md, BITM, "The
sky panorama": records keyed to the sky's model tag, sky_bake.py's bakes),
baked in the dome's own (u, v) through its facets, so this coarse dome draws
the sky as the game drew it, at its true depth.

The dome's shape is convert_map/sky_dome.py's: SEGMENTS columns round the
eye, rings at the elevations below (the last a single pole), (u, v) at its
vertices i / SEGMENTS and (90 - elevation) / 120; and a cap beneath, to a
pole straight down, in the texture's last row. Its vertices are the eye
plus DOME_RADIUS along each direction, through the view's world-to-screen
matrix (dc_native_transform), so each pixel's 1/w lies between the
background plane's 0.0001 and today's sky depth, 0.0002 (dc_pvr.c): behind
every other draw, its texture perspective-correct. A triangle wholly beside
the view is left out; one touching the view has no corner behind the eye (a
facet spans under 40 degrees, the view's corners are 41 from its centre).
At 2048 wide the texture is two records, layers 0 and 1, each the half of
the columns.

Phase SRB (build.py --sky-ring-strip, the project plan D203, off; the converter's --trim-sky-ring-strip): the sky's ring drawn
as a ribbon of up to 48 vertices over the dome, in the translucent list (dome_strip_draw). The converter took the ring
out of the dome's bake and made the ribbon's record, keyed to the sky model's tag: bitmap_index 1, a 256 x 256 ARGB4444
VQ texture followed by 1,152 bytes of geometry (convert_map/sky_ring.py: unit directions from the eye and u, v, a strip
of cross-sections, two vertices each). The ribbon is at 7,400 units, nearer than any point of the dome's facets (7,520
at the facets' middles), so its 1/w passes the dome's and fails wherever the scene is drawn (nothing of the scene is
beyond 5,000); it writes no depth. A map without the record draws no ribbon.

Phase VQF's D (the converter's --sky-half, off): the texture 1024 x 256, the
rings' v values the half's (ring_v_half: each ring band's rows rescaled,
convert_map/sky_dome.py HALF_ROWS), chosen by the record's height, so the
converter's switch is the whole of it. The dome stays exact.

Phase SKV (the sky review, 2026-12-02): a dome record whose last 96 bytes are a layout (convert_map/sky_dome.py's
layout_block: the space skies', which reach below -30 degrees) gives the rings and their v: the sphere's adds a ring at -60
and its own rows for the fan to the pole straight down, so a view down through Carousel's floor glass or Boarding Action's
gap sees the stars and the planet's lower edge, not the -30 row drawn to the nadir. 102 vertices and 144 triangles in place
of 89 and 120, the triangles below the view left out as before. A record without it is the hemisphere's, as before.

Phase N131's SKY (build.py --sky-strips, or the A/B window of --small-wins-n131-ab; dc_sky_clouds.c the same): the dome
sent as one TA strip a column (the bottom cap's triangle, the rings' quads, the pole's, twelve indices) through
dc_pvr_strips, not three vertices a triangle through dc_pvr_triangles, and each layer's (u, v) made once, not a vertex a
view. The same triangles on the same diagonals (a quad's v00-v11), the same left out (a run ends where a triangle fails
the tests), the same order within the column: tier 1.
*/

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "dc_bench.h"
#include "dc_native.h"
#include "dc_pvr.h"
#include "dc_sky_dome.h"
#include "dc_xbox_pvr.h"

#if defined(HALO_DC_SKY_STRIPS)
#define SKY_STRIPS_BUILT 1
#define SKY_STRIPS 1
#elif defined(HALO_DC_SMALL_WINS_N131_AB)
#define SKY_STRIPS_BUILT 1
#define SKY_STRIPS DC_AB3(DC_AB3_SKY_STRIPS)
#endif

/* port: phase SW4's LS (build.py --sky-lean, off until its console A/B; an internal note): each
transformed vertex's outcode made once (behind the eye; beyond each edge of the view's rectangle), and a triangle's
verdict the codes' OR and AND, not three vertices' compares a triangle: the same triangles pass, in the same runs, the
TA's words the same (dc_sky_clouds.c the same for the deck) */
#if defined(HALO_DC_SKY_LEAN) || defined(HALO_DC_PROBE_SW4)
#include "dc_bench.h"
#define SKY_LEAN_BUILT 1
#ifdef HALO_DC_PROBE_SW4
#define SKY_LEAN DC_SW4(DC_SW4_SKY_LEAN)
#else
#define SKY_LEAN 1
#endif
#endif

#define SEGMENTS 12
#define DOME_RADIUS 8000.0f
/* (phase SKV: the rings are the record's layout, at most RING_MAX, the hemisphere's six where the record has none) */
#define RING_MAX 8
#define RING_COUNT (dome.rings)
/* (the vertices: each ring's SEGMENTS + 1 columns, the seam's twice for its
two u, the pole's SEGMENTS, one a fan triangle, and the bottom cap's pole
below the lowest ring the same; the cap takes the texture's last row (v 1):
in the hemisphere the lowest ring's colour, so a sky round the eye has no
hole beneath; in the sphere (phase SKV) the fan's own rows down to the pole) */
#define VERTICES_MAX ((RING_MAX - 1) * (SEGMENTS + 1) + 2 * SEGMENTS)
#define TRIANGLES_MAX (SEGMENTS * (2 * (RING_MAX - 2) + 2))
#define DOME_VERTICES ((unsigned long)((RING_COUNT - 1) * (SEGMENTS + 1) + 2 * SEGMENTS))
#define DOME_TRIANGLES ((unsigned long)(SEGMENTS * (2 * (RING_COUNT - 2) + 2)))
#define BOTTOM_POLE ((unsigned long)(RING_COUNT * (SEGMENTS + 1) - 1))
/* (a column's strip: the cap's pole, two a ring below the pole's, the pole: its 2 * (RING_COUNT - 2) + 2 triangles;
each column's held STRIP_STRIDE apart) */
#define STRIP_INDICES (2 * (RING_COUNT - 1) + 2)
#define STRIP_STRIDE (2 * (RING_MAX - 1) + 2)

#define HEMISPHERE_RINGS 6
static float const ring_elevations[HEMISPHERE_RINGS] = {-30.0f, -5.0f, 15.0f, 40.0f, 65.0f, 90.0f};
/* a 256-high texture's v for each ring (sky_dome.py's HALF_ROWS 24, 48, 72, 80, 32 rows from the zenith down, over 256) */
#define HALF_HEIGHT 256
static float const ring_v_half[HEMISPHERE_RINGS] = {256.0f / 256.0f, 224.0f / 256.0f, 144.0f / 256.0f, 72.0f / 256.0f,
	24.0f / 256.0f, 0.0f};

/* (phase SKV: the dome record's layout, its last LAYOUT_BYTES (convert_map/sky_dome.py layout_block): magic, u32 ring count,
f32 x RING_MAX elevations, f32 x RING_MAX v, zeros to 96 bytes; a record without it is the hemisphere's) */
#define LAYOUT_MAGIC 0x314C4B53u
#define LAYOUT_BYTES 96

static struct
{
	/* read once per opened container and model (0 not yet, 1 the record's, -1 none: the hemisphere) */
	int state;
	unsigned long opens;
	long model;
	int rings;
	float elevations[RING_MAX], v[RING_MAX];
	unsigned char block[LAYOUT_BYTES] __attribute__((aligned(32)));
} layout;

static struct
{
	int made, half;
	/* (phase SKV) the layout made: its rings, their elevations and v (layout_v: 0 none, the hemisphere's) */
	int rings, layout_v;
	float elevations[RING_MAX], ring_v[RING_MAX];
	/* each vertex's direction, u (over the whole texture) and v */
	float directions[VERTICES_MAX][3];
	float u[VERTICES_MAX], v[VERTICES_MAX];
	/* each triangle's corners and its column */
	unsigned char corners[TRIANGLES_MAX][3];
	unsigned char column[TRIANGLES_MAX];
	/* the view's positions and transformed vertices */
	float positions[VERTICES_MAX][3];
	struct dc_native_vertex transformed[VERTICES_MAX] __attribute__((aligned(32)));
	struct dc_pvr_vertex sends[TRIANGLES_MAX * 3];
	unsigned long views, triangles;
#ifdef SKY_LEAN_BUILT
	/* (LS) each transformed vertex's outcode (dc_sky_outcodes) */
	unsigned char codes[VERTICES_MAX];
#endif
#ifdef SKY_STRIPS_BUILT
	/* (SKY) each column's strip: the cap's pole, then (column + 1, ring), (column, ring) up the rings, then the pole;
	each layer's (u, v) by vertex (0 one texture, 1 and 2 the halves), made when v is (uv_half: dome.half's, -1 none) */
	uint16_t strip_indices[SEGMENTS][STRIP_STRIDE];
	float layer_uv[3][VERTICES_MAX][2];
	int uv_half;
#endif
} dome;

static unsigned long dome_vertex(int column, int ring)
{
	return ring < RING_COUNT - 1 ? (unsigned long)(ring * (SEGMENTS + 1) + column) :
		(unsigned long)((RING_COUNT - 1) * (SEGMENTS + 1) + column);
}

/* each ring vertex's v, for a texture of 512 rows (the bake's, by elevation) or HALF_HEIGHT (by ring band); a layout's own
(phase SKV) whatever the height */
static void dome_set_v(int half)
{
	int ring, column;

	for (ring = 0; ring < RING_COUNT; ring++)
	{
		int columns = ring < RING_COUNT - 1 ? SEGMENTS + 1 : SEGMENTS;

		for (column = 0; column < columns; column++)
			dome.v[dome_vertex(column, ring)] = dome.layout_v ? dome.ring_v[ring] : half ? ring_v_half[ring] :
				(90.0f - ring_elevations[ring]) / (90.0f - ring_elevations[0]);
	}
	dome.half = half;
}

/* (phase SKV) the dome of the layout: rings elevations (degrees, the last 90) and v, or (v NULL) the hemisphere's */
static void dome_make(int rings, float const *elevations, float const *v)
{
	int ring, column, k = 0;

	dome.rings = rings;
	dome.layout_v = v != NULL;
	for (ring = 0; ring < rings; ring++)
	{
		dome.elevations[ring] = elevations[ring];
		dome.ring_v[ring] = v ? v[ring] : 0.0f;
	}
	for (ring = 0; ring < RING_COUNT; ring++)
	{
		float elevation = dome.elevations[ring] * (float)M_PI / 180.0f;
		int columns = ring < RING_COUNT - 1 ? SEGMENTS + 1 : SEGMENTS;

		for (column = 0; column < columns; column++)
		{
			/* (the pole's u: its fan triangle's middle) */
			float u = ring < RING_COUNT - 1 ? (float)column / SEGMENTS : ((float)column + 0.5f) / SEGMENTS;
			float heading = (float)column / SEGMENTS * 2.0f * (float)M_PI;
			unsigned long at = dome_vertex(column, ring);

			dome.directions[at][0] = cosf(elevation) * cosf(heading);
			dome.directions[at][1] = cosf(elevation) * sinf(heading);
			dome.directions[at][2] = sinf(elevation);
			dome.u[at] = u;
		}
	}
	dome_set_v(dome.half);
	for (column = 0; column < SEGMENTS; column++)
	{
		unsigned long at = BOTTOM_POLE + (unsigned long)column;

		dome.directions[at][0] = 0.0f;
		dome.directions[at][1] = 0.0f;
		dome.directions[at][2] = -1.0f;
		dome.u[at] = ((float)column + 0.5f) / SEGMENTS;
		dome.v[at] = 1.0f;
		dome.corners[k][0] = (unsigned char)dome_vertex(column, 0);
		dome.corners[k][1] = (unsigned char)at;
		dome.corners[k][2] = (unsigned char)dome_vertex(column + 1, 0);
		dome.column[k++] = (unsigned char)column;
	}
	for (column = 0; column < SEGMENTS; column++)
	{
		for (ring = 0; ring < RING_COUNT - 1; ring++)
		{
			unsigned long v00 = dome_vertex(column, ring), v10 = dome_vertex(column + 1, ring);

			if (ring == RING_COUNT - 2)
			{
				dome.corners[k][0] = (unsigned char)v00;
				dome.corners[k][1] = (unsigned char)v10;
				dome.corners[k][2] = (unsigned char)dome_vertex(column, RING_COUNT - 1);
				dome.column[k++] = (unsigned char)column;
				continue;
			}
			dome.corners[k][0] = (unsigned char)v00;
			dome.corners[k][1] = (unsigned char)v10;
			dome.corners[k][2] = (unsigned char)dome_vertex(column + 1, ring + 1);
			dome.column[k++] = (unsigned char)column;
			dome.corners[k][0] = (unsigned char)v00;
			dome.corners[k][1] = (unsigned char)dome_vertex(column + 1, ring + 1);
			dome.corners[k][2] = (unsigned char)dome_vertex(column, ring + 1);
			dome.column[k++] = (unsigned char)column;
		}
	}
#ifdef SKY_STRIPS_BUILT
	for (column = 0; column < SEGMENTS; column++)
	{
		uint16_t *at = dome.strip_indices[column];

		*at++ = (uint16_t)(BOTTOM_POLE + column);
		for (ring = 0; ring < RING_COUNT - 1; ring++)
		{
			*at++ = (uint16_t)dome_vertex(column + 1, ring);
			*at++ = (uint16_t)dome_vertex(column, ring);
		}
		*at = (uint16_t)dome_vertex(column, RING_COUNT - 1);
	}
	dome.uv_half = -1;
#endif
	dome.made = 1;
}

/* (phase SKV) the model's layout, read from its dome record once a container: TRUE where the record has one */
static int dome_layout_load(long model_tag_index)
{
	unsigned long opens = dc_xbox_pvr_map_opens();
	uint32_t magic, rings;
	int ring;

	if (layout.state && layout.opens == opens && layout.model == model_tag_index)
		return layout.state > 0;
	layout.state = -1;
	layout.opens = opens;
	layout.model = model_tag_index;
	if (!dc_xbox_pvr_record_tail(model_tag_index, 0, 0, LAYOUT_BYTES, layout.block))
		return 0;
	memcpy(&magic, layout.block, 4);
	memcpy(&rings, layout.block + 4, 4);
	if (magic != LAYOUT_MAGIC || rings < 3 || rings > RING_MAX)
		return 0;
	memcpy(layout.elevations, layout.block + 8, sizeof(layout.elevations));
	memcpy(layout.v, layout.block + 8 + sizeof(layout.elevations), sizeof(layout.v));
	if (layout.elevations[rings - 1] != 90.0f || layout.v[rings - 1] != 0.0f)
		return 0;
	for (ring = 0; ring + 1 < (int)rings; ring++)
		if (!(layout.elevations[ring] < layout.elevations[ring + 1]) || !(layout.v[ring] > layout.v[ring + 1]) ||
			layout.elevations[ring] <= -90.0f || layout.v[ring] > 1.0f)
			return 0;
	layout.rings = (int)rings;
	layout.state = 1;
	return 1;
}

/* the dome made for the model's layout (the hemisphere where its record has none) */
static void dome_for(long model_tag_index)
{
	if (dome_layout_load(model_tag_index))
	{
		if (!dome.made || !dome.layout_v || dome.rings != layout.rings ||
			memcmp(dome.elevations, layout.elevations, sizeof(float) * (unsigned long)layout.rings) ||
			memcmp(dome.ring_v, layout.v, sizeof(float) * (unsigned long)layout.rings))
			dome_make(layout.rings, layout.elevations, layout.v);
	}
	else if (!dome.made || dome.layout_v)
		dome_make(HEMISPHERE_RINGS, ring_elevations, NULL);
}

#ifdef SKY_STRIPS_BUILT
static int dome_triangle_outside(struct dc_native_vertex const *a, struct dc_native_vertex const *b,
	struct dc_native_vertex const *c, float const low[2], float const high[2]);

/* each layer's (u, v), as the triangles' loop makes them */
static void dome_strips_uv(void)
{
	unsigned long k;

	for (k = 0; k < DOME_VERTICES; k++)
	{
		dome.layer_uv[0][k][0] = dome.u[k];
		dome.layer_uv[1][k][0] = dome.u[k] * 2.0f - 0.0f;
		dome.layer_uv[2][k][0] = dome.u[k] * 2.0f - 1.0f;
		dome.layer_uv[0][k][1] = dome.layer_uv[1][k][1] = dome.layer_uv[2][k][1] = dome.v[k];
	}
	dome.uv_half = dome.half;
}

/* a layer's columns as strips: in each, the runs of triangles that pass the triangles' loop's tests */
static unsigned long dome_strips_draw(
	struct dc_pvr_state const *state,
	int layers,
	int layer,
	float const low[2],
	float const high[2])
{
	struct dc_pvr_run runs[SEGMENTS * (STRIP_STRIDE - 2)];
	struct dc_native_strip_attributes attributes;
	unsigned long run_count = 0, drawn = 0;
	int column;

	for (column = 0; column < SEGMENTS; column++)
	{
		uint16_t const *indices = dome.strip_indices[column];
		unsigned long t, first = 0, length = 0;

		if (layers == 2 && (column < SEGMENTS / 2) != (layer == 0))
			continue;
		for (t = 0; t < STRIP_INDICES - 2; t++)
		{
			int fails;

#ifdef SKY_LEAN_BUILT
			if (SKY_LEAN)
				fails = DC_SKY_FAILS(dome.codes[indices[t]], dome.codes[indices[t + 1]], dome.codes[indices[t + 2]]);
			else
#endif
			{
				struct dc_native_vertex const *a = &dome.transformed[indices[t]];
				struct dc_native_vertex const *b = &dome.transformed[indices[t + 1]];
				struct dc_native_vertex const *c = &dome.transformed[indices[t + 2]];

				fails = a->clip[2] < 0.0f || b->clip[2] < 0.0f || c->clip[2] < 0.0f ||
					dome_triangle_outside(a, b, c, low, high);
			}
			if (fails)
			{
				if (length)
				{
					runs[run_count].first = (unsigned long)column * STRIP_STRIDE + first;
					runs[run_count++].count = length + 2;
					drawn += length;
					length = 0;
				}
				continue;
			}
			if (!length)
				first = t;
			length++;
		}
		if (length)
		{
			runs[run_count].first = (unsigned long)column * STRIP_STRIDE + first;
			runs[run_count++].count = length + 2;
			drawn += length;
		}
	}
	if (!run_count)
		return 0;
	memset(&attributes, 0, sizeof(attributes));
	attributes.uv = &dome.layer_uv[layers == 2 ? 1 + layer : 0][0][0];
	attributes.uv_stride = sizeof(dome.layer_uv[0][0]);
	attributes.argb_constant = 0xFFFFFFFFu;
	dc_pvr_strips(state, dome.transformed, &dome.strip_indices[0][0], runs, run_count, &attributes);
	return drawn;
}
#endif

#ifdef HALO_DC_SKY_RING_STRIP
#define STRIP_BITMAP_INDEX 1
#define STRIP_GEOMETRY_BYTES 1152
#define STRIP_MAGIC 0x47475253u
#define STRIP_VERTICES 48
#define STRIP_RADIUS 7400.0f

static struct
{
	/* the geometry of the map's strip: read once per opened container (0 not yet, 1 held, -1 the map has none) */
	int state;
	unsigned long opens;
	long model;
	unsigned long vertex_count;
	float directions[STRIP_VERTICES][3];
	float uvs[STRIP_VERTICES][2];
	uint16_t indices[STRIP_VERTICES];
	unsigned char block[STRIP_GEOMETRY_BYTES] __attribute__((aligned(32)));
	/* the view's: positions, transformed vertices, the triangles sent (a strip triangle clipped at the near plane
	is up to two) */
	float positions[STRIP_VERTICES][3];
	struct dc_native_vertex transformed[STRIP_VERTICES] __attribute__((aligned(32)));
	struct dc_pvr_vertex sends[(STRIP_VERTICES - 2) * 6];
	unsigned long views, triangles;
} strip;

/* the strip's geometry for the model's record, once for each opened container; the ribbon's vertices in strip order
(cross-section by cross-section, the low edge then the high) */
static int dome_strip_load(long model_tag_index)
{
	unsigned long opens = dc_xbox_pvr_map_opens(), k, count;
	uint32_t magic;
	uint16_t vertices, triangles;

	if (strip.state && strip.opens == opens && strip.model == model_tag_index)
		return strip.state > 0;
	strip.state = -1;
	strip.opens = opens;
	strip.model = model_tag_index;
	if (!dc_xbox_pvr_record_tail(model_tag_index, STRIP_BITMAP_INDEX, 0, STRIP_GEOMETRY_BYTES, strip.block))
		return 0;
	memcpy(&magic, strip.block, 4);
	memcpy(&vertices, strip.block + 4, 2);
	memcpy(&triangles, strip.block + 6, 2);
	count = vertices;
	if (magic != STRIP_MAGIC || count < 4 || count > STRIP_VERTICES || triangles != count - 2)
		return 0;
	for (k = 0; k < count; k++)
	{
		float v[5];

		memcpy(v, strip.block + 16 + 20 * k, sizeof(v));
		strip.directions[k][0] = v[0];
		strip.directions[k][1] = v[1];
		strip.directions[k][2] = v[2];
		strip.uvs[k][0] = v[3];
		strip.uvs[k][1] = v[4];
		strip.indices[k] = (uint16_t)k;
	}
	strip.vertex_count = count;
	strip.state = 1;
	return 1;
}

/* the ribbon's vertices through the view's matrix, which dc_sky_dome_draw has loaded (before the dome's draw) */
static int dome_strip_transform(long model_tag_index, float const eye[3])
{
	unsigned long k;

	if (!dome_strip_load(model_tag_index))
		return 0;
	for (k = 0; k < strip.vertex_count; k++)
	{
		strip.positions[k][0] = eye[0] + strip.directions[k][0] * STRIP_RADIUS;
		strip.positions[k][1] = eye[1] + strip.directions[k][1] * STRIP_RADIUS;
		strip.positions[k][2] = eye[2] + strip.directions[k][2] * STRIP_RADIUS;
	}
	dc_native_transform(&strip.positions[0][0], sizeof(strip.positions[0]), strip.vertex_count, strip.transformed);
	return 1;
}

/* the ribbon, after the dome: the translucent list's, blended by the texture's alpha, tested against the opaque list's
depth (the scene's and the dome's), writing none */
static unsigned long dome_strip_draw(long model_tag_index, float const low[2], float const high[2])
{
	struct dc_pvr_texture const *texture = dc_xbox_pvr_record_texture(model_tag_index, STRIP_BITMAP_INDEX, 0);
	struct dc_native_strip_attributes attributes;
	struct dc_pvr_state state;
	unsigned long vertices;

	if (!texture)
		return 0;
	memset(&attributes, 0, sizeof(attributes));
	attributes.uv = &strip.uvs[0][0];
	attributes.uv_stride = sizeof(strip.uvs[0]);
	attributes.argb_constant = 0xFFFFFFFFu;
	vertices = dc_native_strip_triangles_in_view(strip.transformed, strip.indices, strip.vertex_count, &attributes,
		strip.sends, low, high);
	if (!vertices)
		return 0;
	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_TRANSLUCENT;
	state.source_blend = DC_PVR_BLEND_SOURCE_ALPHA;
	state.destination_blend = DC_PVR_BLEND_INVERSE_SOURCE_ALPHA;
	state.depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
	state.depth_write = 0;
	state.cull = DC_PVR_CULL_NONE;
	state.bilinear = 1;
	state.clamp_u = state.clamp_v = 1;
	state.texture = *texture;
	dc_pvr_triangles(&state, strip.sends, vertices);
	strip.views++;
	strip.triangles += vertices / 3;
	return vertices / 3;
}
#endif

/* whether a triangle is wholly beyond one edge of the view's rectangle */
static int dome_triangle_outside(
	struct dc_native_vertex const *a,
	struct dc_native_vertex const *b,
	struct dc_native_vertex const *c,
	float const low[2],
	float const high[2])
{
	return (a->x < low[0] && b->x < low[0] && c->x < low[0]) ||
		(a->x > high[0] && b->x > high[0] && c->x > high[0]) ||
		(a->y < low[1] && b->y < low[1] && c->y < low[1]) ||
		(a->y > high[1] && b->y > high[1] && c->y > high[1]);
}

#ifdef SKY_LEAN_BUILT
/* (LS) each vertex's outcode: DC_SKY_BEHIND when its clip z is under 0, else a bit for each edge of the view's rectangle
it is beyond (left, right, top, bottom), as dome_triangle_outside's compares; a triangle fails (DC_SKY_FAILS) where a
corner is behind or all three are beyond one edge, which is that test's verdict */
void dc_sky_outcodes(struct dc_native_vertex const *vertices, unsigned long count, float const low[2], float const high[2],
	unsigned char *codes)
{
	float const low_x = low[0], low_y = low[1], high_x = high[0], high_y = high[1];
	unsigned long k;

	for (k = 0; k < count; k++)
	{
		struct dc_native_vertex const *v = &vertices[k];

		codes[k] = (unsigned char)(v->clip[2] < 0.0f ? DC_SKY_BEHIND :
			(v->x < low_x ? 1 : 0) | (v->x > high_x ? 2 : 0) | (v->y < low_y ? 4 : 0) | (v->y > high_y ? 8 : 0));
	}
}
#endif

int dc_sky_dome_draw(
	long model_tag_index,
	float const eye[3])
{
	struct dc_pvr_texture const *textures[2];
	float const (*constants)[4];
	struct dc_pvr_state state;
	dc_native_matrix world_to_screen;
	float low[2], high[2];
	int layers, layer, axis;
	unsigned long k, sent, drawn = 0;
#ifdef HALO_DC_SKY_RING_STRIP
	int have_strip;
#endif

	textures[0] = dc_xbox_pvr_record_texture(model_tag_index, 0, 0);
	if (!textures[0])
		return 0;
	textures[1] = dc_xbox_pvr_record_texture(model_tag_index, 0, 1);
	layers = textures[1] ? 2 : 1;
	dome_for(model_tag_index);
	if ((textures[0]->height == HALF_HEIGHT) != dome.half)
		dome_set_v(!dome.half);
	for (k = 0; k < DOME_VERTICES; k++)
	{
		dome.positions[k][0] = eye[0] + dome.directions[k][0] * DOME_RADIUS;
		dome.positions[k][1] = eye[1] + dome.directions[k][1] * DOME_RADIUS;
		dome.positions[k][2] = eye[2] + dome.directions[k][2] * DOME_RADIUS;
	}
	constants = dc_xbox_pvr_constants();
	dc_native_matrix_from_rows(&world_to_screen, &constants[0]);
	dc_native_matrix_fold_viewport(&world_to_screen, &constants[58][0], &constants[59][0]);
	dc_native_matrix_load(&world_to_screen);
	dc_native_transform(&dome.positions[0][0], sizeof(dome.positions[0]), DOME_VERTICES, dome.transformed);
#ifdef HALO_DC_SKY_RING_STRIP
#ifdef HALO_DC_SKY_STRIP_DECK_AB
	/* (phase BD280's A/B: the strip is drawn in the windows that name it) */
	have_strip = DC_AB3(DC_AB3_SKY_STRIP_DECK) != 0 && dome_strip_transform(model_tag_index, eye);
#elif defined(HALO_DC_PROBE_N121_AB)
	/* (PROBE, phase N121: the strip left out in the windows that name it) */
	have_strip = !DC_AB3(DC_AB3_N121_RING_OFF) && dome_strip_transform(model_tag_index, eye);
#else
	have_strip = dome_strip_transform(model_tag_index, eye);
#endif
#endif
	/* (the view's rectangle, a pixel wider each way, as dc_xbox_native.c's) */
	for (axis = 0; axis < 2; axis++)
	{
		low[axis] = constants[59][axis] + 0.5f - fabsf(constants[58][axis]) - 1.0f;
		high[axis] = constants[59][axis] + 0.5f + fabsf(constants[58][axis]) + 1.0f;
	}
	memset(&state, 0, sizeof(state));
	state.list = DC_PVR_LIST_OPAQUE;
	state.source_blend = DC_PVR_BLEND_ONE;
	state.destination_blend = DC_PVR_BLEND_ZERO;
	state.depth_compare = DC_PVR_DEPTH_GREATER_EQUAL;
	state.depth_write = 1;
	state.cull = DC_PVR_CULL_NONE;
	state.bilinear = 1;
	state.clamp_u = state.clamp_v = 1;
#ifdef SKY_STRIPS_BUILT
	if (SKY_STRIPS)
	{
		if (dome.uv_half != dome.half)
			dome_strips_uv();
#ifdef SKY_LEAN_BUILT
		if (SKY_LEAN)
			dc_sky_outcodes(dome.transformed, DOME_VERTICES, low, high, dome.codes);
#endif
		for (layer = 0; layer < layers; layer++)
		{
			state.texture = *textures[layer];
			drawn += dome_strips_draw(&state, layers, layer, low, high);
		}
	}
	else
#endif
	for (layer = 0; layer < layers; layer++)
	{
		sent = 0;
		for (k = 0; k < DOME_TRIANGLES; k++)
		{
			struct dc_native_vertex const *a = &dome.transformed[dome.corners[k][0]];
			struct dc_native_vertex const *b = &dome.transformed[dome.corners[k][1]];
			struct dc_native_vertex const *c = &dome.transformed[dome.corners[k][2]];
			int corner;

			if (layers == 2 && (dome.column[k] < SEGMENTS / 2) != (layer == 0))
				continue;
			if (a->clip[2] < 0.0f || b->clip[2] < 0.0f || c->clip[2] < 0.0f || dome_triangle_outside(a, b, c, low, high))
				continue;
			for (corner = 0; corner < 3; corner++)
			{
				unsigned long at = dome.corners[k][corner];
				struct dc_native_vertex const *from = &dome.transformed[at];
				struct dc_pvr_vertex *to = &dome.sends[sent++];

				to->x = from->x;
				to->y = from->y;
				to->z = from->z;
				to->u = layers == 2 ? dome.u[at] * 2.0f - (float)layer : dome.u[at];
				to->v = dome.v[at];
				to->argb = 0xFFFFFFFFu;
				to->offset_argb = 0;
			}
		}
		if (!sent)
			continue;
		state.texture = *textures[layer];
		dc_pvr_triangles(&state, dome.sends, sent);
		drawn += sent / 3;
	}
#ifdef HALO_DC_SKY_RING_STRIP
	if (have_strip)
		drawn += dome_strip_draw(model_tag_index, low, high);
#endif
	dome.views++;
	dome.triangles += drawn;
	dc_xbox_pvr_native_drawn(drawn);
	return 1;
}
