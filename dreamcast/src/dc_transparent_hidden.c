/*
DC_TRANSPARENT_HIDDEN.C

The structure's hidden transparent pieces (dc_transparent_hidden.h; phase
N44's second design, an internal note; build.py
--transparent-hidden, off).

At the map's load: each transparent material's surfaces (a structure
surface is one triangle) joined by shared vertices into units, each with
its bounding sphere (from the material's render vertices), and each
surface's cluster (from the subclusters' surface references).

For each view, each unit a draw meets gets a verdict, in two stages, each
exact:
1. the portal: its sphere beyond a side plane of the portal-clipped
   frustum of every rendered cluster its triangles came from (the hidden
   sky's argument, dc_visibility.c);
2. the blocker: its sphere wholly inside the shadow of one collision
   surface the game's rays stop at (D23's flags: front-facing structure,
   not two-sided, invisible or breakable; its shader opaque, as glass
   collides too): beyond the surface's plane, and
   inside each plane through the eye and an edge, by its radius, the
   surface wholly in front of the eye. The surface is found by a ray from
   the eye to the sphere's centre and kept for the view while it holds;
   a unit seen is tried again every TH_RAY_INTERVAL frames, and a view
   casts at most TH_RAYS_A_VIEW rays a frame (the rest are drawn).
A unit it cannot decide is drawn.

(phase GW, build.py --glass-panes-rays) A glass unit is a group of its own
cost (about 230 console us a pane after GL), so D67's small-piece rule
does not refuse it, and a large pane, never in one polygon's shadow, is
judged by its pieces: its box in its own plane (the frame of one of its
first triangle's edges, the one whose box is least) cut into a grid of
cells of at most TH_PANE_PIECE units, each cell's sphere holding every
point of the unit in that cell. The unit is hidden when every piece is
wholly in the shadow of one opaque polygon, each piece's own, found by its
own ray and kept while it holds: the same exact rule, piece by piece, so
the union of the pieces' shadows holds the whole unit. A ray that reaches
a piece leaves the unit drawn (and that piece tried first next time).
*/

#include "cseries.h"
#include "math/real_math.h"
#include "physics/collision_bsp.h"
#include "physics/collision_bsp_definitions.h"
#include "physics/collisions.h"
#include "render/render.h"
#include "scenario/scenario.h"
#include "shaders/shader_definitions.h"
#include "shaders/shaders.h"
#include "structures/structure_bsp_definitions.h"
#include "tag_files/tag_groups.h"

#include <xtl.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_bench.h"
#include "dc_transparent_hidden.h"

/* (phase N69, build.py --transparent-hidden-blocker-least N: a unit of fewer triangles casts no ray; 0: off) */
#ifndef HALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST
#define HALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST 0
#endif

/* a unit's cell, world units (th_material_units); 0: a joined piece is one unit whatever its size.
Damnation 4p, the count build: 0 hid 42% of the triangles for 1.5 Flycast ms of test, 1.0 hid 50% for 2.9 ms */
#define TH_CELL 0.0f

/* (phase GW) a glass unit's pieces: a cell's side at most, world units, and the most cells */
#define TH_PANE_PIECE 1.5f
#define TH_PANE_PIECES 8
/* (the glass shader type, as the rasterizer's files number them: screen, effect, decal, environment, model, generic,
chicago, water, glass) */
#define TH_SHADER_TYPE_GLASS 8

enum
{
	TH_VIEWS = 4,
	TH_RAY_INTERVAL = 8,
	TH_RAYS_A_VIEW = 16,
	TH_BLOCKERS = 64,          /* the kept surfaces' points, by surface (a power of two) */
	TH_BLOCKER_POINTS = 12,
	TH_CLUSTERS = 1024,
	/* (the self-gating: a view's frames tested before its verdict, the
	frames it then skips at most) */
	TH_GATE_TEST_FRAMES = 8,
	TH_GATE_SKIP_FRAMES = 64,

	_th_unknown = 0,
	_th_seen,
	_th_hidden,
};

/* a transparent material's surfaces: the units' and clusters' tables from
offset */
struct th_range
{
	long first, count, offset;
};

/* a unit's state in a view */
struct th_slot
{
	long blocker;    /* the collision surface that hid it, or NONE */
	long last_ray;   /* the frame of its last ray */
	unsigned char verdict;
	unsigned char pad[3];
};

/* (phase GW) a glass unit's pieces, and each view's blocker of each */
struct th_pane
{
	float sphere[TH_PANE_PIECES][4];
	long count;
};

struct th_pane_view
{
	long blocker[TH_PANE_PIECES];
	long first;      /* the piece tried first: the last a ray reached */
};

struct th_blocker
{
	long surface;
	long count;      /* the points; 0: not a polygon it can use */
	real_point3d centroid;
	real_point3d points[TH_BLOCKER_POINTS];
};

static const unsigned long th_ray_flags =
	FLAG(_collision_test_front_facing_surfaces_bit) | FLAG(_collision_test_structure_bit) |
	FLAG(_collision_test_ignore_two_sided_surfaces_bit) | FLAG(_collision_test_ignore_invisible_surfaces_bit) |
	FLAG(_collision_test_ignore_breakable_surfaces_bit);

static struct
{
	void const *bsp;
	boolean failed;
	struct th_range *ranges;
	long range_count;
	short *unit;              /* by the range's offset */
	short *cluster;
	float (*sphere)[4];
	long units;
	struct th_slot *slots;    /* [view][unit] */
	unsigned long *met;       /* a unit's draw stamp */
	unsigned char *beside;    /* in this draw: 1 beside every frustum so far */
	unsigned char *tris;      /* a unit's triangles (to 255) */
	short *met_list;
	/* (phase GW) a unit's pane, or NONE; the panes, and [view][pane] */
	short *pane;
	struct th_pane *panes;
	struct th_pane_view *pane_views;
	long pane_count;
	unsigned long pane_views_judged, pane_rays, pane_hidden, pane_pieces_kept;
	struct th_blocker blockers[TH_BLOCKERS];
	/* the view's rendered clusters, by cluster */
	short rendered[TH_CLUSTERS];
	unsigned long rendered_key, draw_stamp;
	long rays_key, rays;
	/* (the counts: a line every 120 frames) */
	long frame;
	unsigned long frames, unit_views, triangles, portal_units, portal_triangles, blocker_units, blocker_triangles,
		rays_cast, rays_refused, rays_hit, ticks, gated, rays_small;
	/* (triangles drawn whose cluster is not one the view rendered, or is none) */
	unsigned long unrendered_triangles, clusterless_triangles;
#ifdef HALO_DC_TRANSPARENT_HIDDEN_COUNT
	/* (why a unit stayed drawn: by its radius under 0.5, 1, 2, 5, over; its ray: no structure, not opaque or no
	polygon, not in the shadow) */
	unsigned long drawn_triangles[5], hidden_triangles[5], ray_none, ray_unusable, ray_outside;
#endif
} th;

/* (the game's free takes no NULL) */
static void th_release(void *pointer)
{
	if (pointer)
		free(pointer);
}

#ifdef HALO_DC_CAMPAIGN_TH_TABLES
/* port: (phase CM4-T) the tables read in place from the BSP's pathfinding_edges[] block (the campaign conversion's,
convert_map/th_tables.py): unit, cluster, sphere, tris, pane and panes point into the tag data and are not freed;
th_views: the slots' and pane views' count, the game's local players */
static boolean th_in_place;
static long th_views;
#define TH_VIEWS_NOW th_views
#define TH_TABLE_RELEASE(pointer) do { if (!th_in_place) th_release(pointer); } while (0)
#define TH_TABLE_FORGET th_in_place = FALSE;
#ifdef DC_GLASS_PANES_RAYS_BUILT
#define TH_PANE_ALLOC(count) ((short *)malloc((count) * sizeof(short)))
#define TH_PANE_MISSING(pointer) (!(pointer))
#define TH_PANE_FILL(count) memset(th.pane, 0xff, (count) * sizeof(short))
#else
/* (the panes are made and read only with --glass-panes-rays) */
#define TH_PANE_ALLOC(count) ((short *)NULL)
#define TH_PANE_MISSING(pointer) 0
#define TH_PANE_FILL(count) ((void)0)
#endif
#else
#define TH_VIEWS_NOW TH_VIEWS
#define TH_TABLE_RELEASE(pointer) th_release(pointer)
#define TH_TABLE_FORGET
#define TH_PANE_ALLOC(count) ((short *)malloc((count) * sizeof(short)))
#define TH_PANE_MISSING(pointer) (!(pointer))
#define TH_PANE_FILL(count) memset(th.pane, 0xff, (count) * sizeof(short))
#endif
#line 186
long dc_transparent_hidden_skip_until[4];
long dc_transparent_hidden_skip_cluster[4];

/* a view's tested frames: the triangles and those hidden since since, the
cluster its camera was in */
static struct
{
	unsigned long triangles, hidden;
	long since, cluster;
} th_gate[TH_VIEWS];

/* (the frame changed) each view's verdict once it has tested enough frames:
little hidden, it skips the test while its camera stays in its cluster */
static void th_gate_frame(long frame)
{
	int view;

	for (view = 0; view < TH_VIEWS; view++)
	{
		long frames = frame - th_gate[view].since;

		if (frames < TH_GATE_TEST_FRAMES)
			continue;
		if (th_gate[view].triangles && (th_gate[view].hidden * 20 < th_gate[view].triangles ||
			th_gate[view].hidden < (unsigned long)(DC_TRANSPARENT_HIDDEN_GATE_FLOOR * frames)))
		{
			dc_transparent_hidden_skip_until[view] = frame + TH_GATE_SKIP_FRAMES;
			dc_transparent_hidden_skip_cluster[view] = th_gate[view].cluster;
			th.gated++;
		}
		th_gate[view].triangles = th_gate[view].hidden = 0;
		th_gate[view].since = frame;
	}
}

static void th_free(void)
{
	th_release(th.ranges);
	TH_TABLE_RELEASE(th.unit);
	TH_TABLE_RELEASE(th.cluster);
	TH_TABLE_RELEASE(th.sphere);
	th_release(th.slots);
	th_release(th.met);
	th_release(th.beside);
	TH_TABLE_RELEASE(th.tris);
	th_release(th.met_list);
	TH_TABLE_RELEASE(th.pane);
	TH_TABLE_RELEASE(th.panes);
	th_release(th.pane_views);
	th.pane = NULL;
	th.panes = NULL;
	th.pane_views = NULL;
	th.pane_count = 0;
	th.ranges = NULL;
	th.unit = th.cluster = th.met_list = NULL;
	th.sphere = NULL;
	th.slots = NULL;
	th.met = NULL;
	th.beside = NULL;
	th.tris = NULL;
	th.range_count = th.units = 0; TH_TABLE_FORGET
}

static long th_root(long *parent, long a)
{
	while (parent[a] != a)
		a = parent[a] = parent[parent[a]];
	return a;
}

/* the material's surfaces into units, their spheres */
#ifdef DC_GLASS_PANES_RAYS_BUILT
/* (phase GW) the unit's pieces: its triangles' corners in the frame of one
of its first triangle's edges (u along it, n the triangle's normal, v
across), the box in that frame with the least area cut into cells */
static void th_pane_make(struct structure_bsp *bsp, struct structure_material const *material, long const *owner,
	long unit, BYTE const *data, struct th_pane *pane)
{
	long count = material->surface_count, vertices = material->vertices.count, s, first = NONE;
	float best[3][3], best_box[6], best_area = 1e30f;
	int edge, axis, corner;

	pane->count = 0;
	for (s = 0; s < count && first == NONE; s++)
	{
		if (owner[s] == unit)
			first = s;
	}
	if (first == NONE)
		return;
	for (edge = 0; edge < 3; edge++)
	{
		struct structure_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces,
			material->first_surface_index + first, struct structure_surface);
		float const *p[3];
		float frame[3][3], box[6], e1[3], e2[3], length, area;

		for (corner = 0; corner < 3; corner++)
		{
			long vertex = surface->vertex_indices[corner];

			if (vertex < 0 || vertex >= vertices)
				return;
			p[corner] = (float const *)(data + 32 * (unsigned long)vertex);
		}
		for (axis = 0; axis < 3; axis++)
		{
			e1[axis] = p[(edge + 1) % 3][axis] - p[edge][axis];
			e2[axis] = p[(edge + 2) % 3][axis] - p[edge][axis];
		}
		/* (n, then u along the edge, v = n x u) */
		frame[2][0] = e1[1] * e2[2] - e1[2] * e2[1];
		frame[2][1] = e1[2] * e2[0] - e1[0] * e2[2];
		frame[2][2] = e1[0] * e2[1] - e1[1] * e2[0];
		length = sqrtf(frame[2][0] * frame[2][0] + frame[2][1] * frame[2][1] + frame[2][2] * frame[2][2]);
		if (length < 1e-6f)
			return;
		for (axis = 0; axis < 3; axis++)
			frame[2][axis] /= length;
		length = sqrtf(e1[0] * e1[0] + e1[1] * e1[1] + e1[2] * e1[2]);
		if (length < 1e-6f)
			continue;
		for (axis = 0; axis < 3; axis++)
			frame[0][axis] = e1[axis] / length;
		frame[1][0] = frame[2][1] * frame[0][2] - frame[2][2] * frame[0][1];
		frame[1][1] = frame[2][2] * frame[0][0] - frame[2][0] * frame[0][2];
		frame[1][2] = frame[2][0] * frame[0][1] - frame[2][1] * frame[0][0];
		box[0] = box[1] = box[2] = 1e30f;
		box[3] = box[4] = box[5] = -1e30f;
		for (s = 0; s < count; s++)
		{
			struct structure_surface const *other;

			if (owner[s] != unit)
				continue;
			other = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, material->first_surface_index + s, struct structure_surface);
			for (corner = 0; corner < 3; corner++)
			{
				float const *q;

				if (other->vertex_indices[corner] >= vertices)
					continue;
				q = (float const *)(data + 32 * (unsigned long)other->vertex_indices[corner]);
				for (axis = 0; axis < 3; axis++)
				{
					float d = frame[axis][0] * q[0] + frame[axis][1] * q[1] + frame[axis][2] * q[2];

					box[axis] = d < box[axis] ? d : box[axis];
					box[axis + 3] = d > box[axis + 3] ? d : box[axis + 3];
				}
			}
		}
		area = (box[3] - box[0]) * (box[4] - box[1]);
		if (area < best_area)
		{
			best_area = area;
			memcpy(best, frame, sizeof(best));
			memcpy(best_box, box, sizeof(best_box));
		}
	}
	if (best_area >= 1e29f)
		return;
	{
		float extent[3];
		long cells[3], i, j, k;

		for (axis = 0; axis < 3; axis++)
		{
			extent[axis] = best_box[axis + 3] - best_box[axis];
			cells[axis] = (long)ceilf(extent[axis] / TH_PANE_PIECE);
			if (cells[axis] < 1)
				cells[axis] = 1;
		}
		/* (no more than TH_PANE_PIECES: the longest side's cells fewer first) */
		while (cells[0] * cells[1] * cells[2] > TH_PANE_PIECES)
		{
			int longest = cells[0] >= cells[1] ? (cells[0] >= cells[2] ? 0 : 2) : (cells[1] >= cells[2] ? 1 : 2);

			cells[longest]--;
		}
		for (i = 0; i < cells[0]; i++)
		{
			for (j = 0; j < cells[1]; j++)
			{
				for (k = 0; k < cells[2]; k++)
				{
					float local[3], half[3], *sphere = pane->sphere[pane->count++];
					long index[3] = { i, j, k };

					for (axis = 0; axis < 3; axis++)
					{
						half[axis] = 0.5f * extent[axis] / (float)cells[axis];
						local[axis] = best_box[axis] + (2.f * (float)index[axis] + 1.f) * half[axis];
					}
					for (axis = 0; axis < 3; axis++)
						sphere[axis] = best[0][axis] * local[0] + best[1][axis] * local[1] + best[2][axis] * local[2];
					/* (a hair over the cell's: the tests' margin, as the unit's) */
					sphere[3] = sqrtf(half[0] * half[0] + half[1] * half[1] + half[2] * half[2]) * 1.001f + 0.001f;
				}
			}
		}
	}
}
#endif

static boolean th_material_units(struct structure_bsp *bsp, struct structure_material const *material, long offset,
	boolean glass)
{
	long count = material->surface_count, vertices = material->vertices.count, s, first_unit = th.units, u;
	long *parent = (long *)malloc(count * sizeof(long));
	long *owner = (long *)malloc((vertices > count ? vertices : count) * sizeof(long));
	float (*box)[6] = NULL;
	BYTE *data = NULL;
	boolean ok = parent && owner;

	if (ok)
	{
		for (s = 0; s < count; s++)
			parent[s] = s;
		for (s = 0; s < vertices; s++)
			owner[s] = NONE;
		for (s = 0; s < count; s++)
		{
			struct structure_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces,
				material->first_surface_index + s, struct structure_surface);
			int corner;

			for (corner = 0; corner < 3; corner++)
			{
				long vertex = surface->vertex_indices[corner];

				if (vertex >= vertices)
					continue;
				if (owner[vertex] == NONE)
					owner[vertex] = s;
				else
					parent[th_root(parent, s)] = th_root(parent, owner[vertex]);
			}
		}
		IDirect3DVertexBuffer8_Lock((IDirect3DVertexBuffer8 *)material->vertices.hardware_format, 0, 0, &data,
			D3DLOCK_READONLY);
		ok = data != NULL;
	}
	if (ok)
	{
		/* (a unit: a joined piece within one cell of TH_CELL world units, by its triangles' middles: a piece
		larger than the polygons that hide it is never in one's shadow. owner again: each surface's unit) */
		long (*keys)[4] = (long (*)[4])malloc(count * sizeof(*keys));

		ok = keys != NULL;
		for (s = 0; ok && s < count; s++)
		{
			struct structure_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces,
				material->first_surface_index + s, struct structure_surface);
			float middle[3] = { 0.f, 0.f, 0.f };
			long key[4], k;
			int corner, axis;

			for (corner = 0; corner < 3; corner++)
			{
				long vertex = surface->vertex_indices[corner] < vertices ? surface->vertex_indices[corner] : 0;
				float const *position = (float const *)(data + 32 * (unsigned long)vertex);

				for (axis = 0; axis < 3; axis++)
					middle[axis] += position[axis] * (1.f / 3.f);
			}
			key[0] = th_root(parent, s);
			for (axis = 0; axis < 3; axis++)
				key[axis + 1] = TH_CELL > 0.f ? (long)floorf(middle[axis] / TH_CELL) : 0;
			for (k = first_unit; k < th.units; k++)
			{
				long const *other = keys[k - first_unit];

				if (other[0] == key[0] && other[1] == key[1] && other[2] == key[2] && other[3] == key[3])
					break;
			}
			if (k == th.units)
			{
				memcpy(keys[k - first_unit], key, sizeof(key));
				th.units++;
			}
			owner[s] = k;
		}
		th_release(keys);
		box = (float (*)[6])malloc((th.units - first_unit + 1) * sizeof(*box));
		ok = ok && box && th.units <= 0x7fff;
	}
	if (ok)
	{
		for (u = first_unit; u < th.units; u++)
		{
			float *b = box[u - first_unit];

			b[0] = b[1] = b[2] = 1e30f;
			b[3] = b[4] = b[5] = -1e30f;
		}
		for (s = 0; s < count; s++)
		{
			struct structure_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces,
				material->first_surface_index + s, struct structure_surface);
			long unit = owner[s];
			float *b = box[unit - first_unit];
			int corner, axis;

			th.unit[offset + s] = (short)unit;
			if (th.tris[unit] < 255)
				th.tris[unit]++;
			for (corner = 0; corner < 3; corner++)
			{
				/* (an environment vertex: its position the first three floats of 32 bytes) */
				float const *position = (float const *)(data + 32 * (unsigned long)surface->vertex_indices[corner]);

				if (surface->vertex_indices[corner] >= vertices)
					continue;
				for (axis = 0; axis < 3; axis++)
				{
					b[axis] = position[axis] < b[axis] ? position[axis] : b[axis];
					b[axis + 3] = position[axis] > b[axis + 3] ? position[axis] : b[axis + 3];
				}
			}
		}
		for (u = first_unit; u < th.units; u++)
		{
			float const *b = box[u - first_unit];
			float dx = b[3] - b[0], dy = b[4] - b[1], dz = b[5] - b[2];

			th.sphere[u][0] = 0.5f * (b[0] + b[3]);
			th.sphere[u][1] = 0.5f * (b[1] + b[4]);
			th.sphere[u][2] = 0.5f * (b[2] + b[5]);
			/* (a hair over the box's: the tests' margin) */
			th.sphere[u][3] = 0.5f * sqrtf(dx * dx + dy * dy + dz * dz) * 1.001f + 0.001f;
		}
#ifdef DC_GLASS_PANES_RAYS_BUILT
		/* (phase GW) a glass unit's pieces (owner: each surface's unit) */
		if (glass)
		{
			struct th_pane *panes = (struct th_pane *)realloc(th.panes,
				(th.pane_count + th.units - first_unit) * sizeof(*th.panes));

			ok = panes != NULL;
			if (ok)
				th.panes = panes;
			for (u = first_unit; ok && u < th.units; u++)
			{
				th_pane_make(bsp, material, owner, u, data, &th.panes[th.pane_count]);
				if (th.panes[th.pane_count].count > 0)
					th.pane[u] = (short)th.pane_count++;
			}
		}
#else
		(void)glass;
#endif
	}
	th_release(box);
	th_release(parent);
	th_release(owner);
	return ok;
}

#ifdef HALO_DC_CAMPAIGN_TH_TABLES
#include "game/players.h"
/* port: (phase CM4-T) the tables the campaign conversion wrote into the BSP's pathfinding_edges[] block
(convert_map/th_tables.py; the format is in its docstring): a header, the ranges, the units' spheres, the panes, and the
surfaces' units and clusters, the units' panes and triangle counts */
#define TH_TABLE_MAGIC 0x31544854UL
#define TH_TABLE_FLAG_PANES 1UL

struct th_table_header
{
	unsigned long magic, flags, surfaces, units, panes, ranges;
};

#define TH_VIEWS_NOW (th_views)

typedef char th_pane_table_size_assert[sizeof(struct th_pane) == 132 ? 1 : -1];

/* the block's tables, in place, when it holds this build's ranges: the transparent materials the shaders make, each
surface count the same. 0 (the tables are made) for a BSP without the block, or one whose block is another's */
static boolean th_tables_take(struct structure_bsp *bsp, long surfaces)
{
	struct th_table_header const *header = (struct th_table_header const *)bsp->pathfinding_edges.address;
	unsigned long const (*ranges)[2];
	unsigned char *at;
	unsigned long size, units, panes, count = (unsigned long)bsp->pathfinding_edges.count;
	long index;

	if (bsp->pathfinding_edges.count < (long)sizeof(*header) || !header || ((unsigned long)header & 3) ||
		header->magic != TH_TABLE_MAGIC)
		return FALSE;
	units = header->units;
	panes = header->panes;
	if (header->surfaces != (unsigned long)surfaces || header->ranges != (unsigned long)th.range_count ||
		units > (unsigned long)surfaces || units > 0x7fff)
		return FALSE;
#ifdef DC_GLASS_PANES_RAYS_BUILT
	/* (the panes are in use: the block must carry them) */
	if (!(header->flags & TH_TABLE_FLAG_PANES))
		return FALSE;
#endif
	size = sizeof(*header) + 8 * header->ranges + 16 * units + 132 * panes + 4 * (unsigned long)surfaces + 3 * units;
	if (size > count)
		return FALSE;
	ranges = (unsigned long const (*)[2])(header + 1);
	for (index = 0; index < th.range_count; index++)
	{
		if (ranges[index][0] != (unsigned long)th.ranges[index].first ||
			ranges[index][1] != (unsigned long)th.ranges[index].count)
			return FALSE;
	}
	at = (unsigned char *)(ranges + th.range_count);
	th.sphere = (float (*)[4])at;
	at += 16 * units;
#ifdef DC_GLASS_PANES_RAYS_BUILT
	th.panes = panes ? (struct th_pane *)at : NULL;
	th.pane_count = (long)panes;
#endif
	at += 132 * panes;
	th.unit = (short *)at;
	at += 2 * (unsigned long)surfaces;
	th.cluster = (short *)at;
	at += 2 * (unsigned long)surfaces;
	th.pane = (short *)at;
	at += 2 * units;
	th.tris = at;
	th.units = (long)units;
	th_in_place = TRUE;
	return TRUE;
}

#ifdef HALO_DC_PROBE_CM4T_CHECK
static struct
{
	float const (*sphere)[4];
	short const *unit, *cluster;
	void const *bsp;
	unsigned long units_compared, units_printed, differ;
} th_probe;

/* the tables this build made against the block's: each differing surface, unit, sphere, pane counted */
static void th_tables_check(struct structure_bsp *bsp, long surfaces)
{
	struct th_table_header const *header = (struct th_table_header const *)bsp->pathfinding_edges.address;
	unsigned long const (*ranges)[2];
	unsigned char const *at;
	long index, unit_differ = 0, cluster_differ = 0, sphere_differ = 0, tris_differ = 0, pane_differ = 0,
		piece_differ = 0, sphere_ulps = 0, ranges_differ = 0;
	long panes_made = 0;

	if (bsp->pathfinding_edges.count < (long)sizeof(*header) || !header || header->magic != TH_TABLE_MAGIC)
	{
		printf("halo: cm4t: check: no table (%ld units made)\n", th.units);
		return;
	}
	ranges = (unsigned long const (*)[2])(header + 1);
	if (header->surfaces != (unsigned long)surfaces || header->units != (unsigned long)th.units ||
		header->ranges != (unsigned long)th.range_count)
	{
		printf("halo: cm4t: check: COUNTS DIFFER: table %lu surfaces %lu units %lu ranges, made %ld %ld %ld\n",
			header->surfaces, header->units, header->ranges, surfaces, th.units, th.range_count);
		return;
	}
	for (index = 0; index < th.range_count; index++)
		ranges_differ += ranges[index][0] != (unsigned long)th.ranges[index].first ||
			ranges[index][1] != (unsigned long)th.ranges[index].count;
	at = (unsigned char const *)(ranges + th.range_count);
	{
		float const (*sphere)[4] = (float const (*)[4])at;
		struct th_pane const *panes = (struct th_pane const *)(at + 16 * header->units);
		short const *unit = (short const *)((unsigned char const *)panes + 132 * header->panes);
		short const *cluster = unit + surfaces;
		short const *pane = cluster + surfaces;
		unsigned char const *tris = (unsigned char const *)(pane + header->units);

		for (index = 0; index < surfaces; index++)
		{
			unit_differ += unit[index] != th.unit[index];
			cluster_differ += cluster[index] != th.cluster[index];
		}
		for (index = 0; index < th.units; index++)
		{
			int axis, differ = 0;

			for (axis = 0; axis < 4; axis++)
			{
				differ += memcmp(&sphere[index][axis], &th.sphere[index][axis], 4) != 0;
				if (memcmp(&sphere[index][axis], &th.sphere[index][axis], 4) != 0)
				{
					long a, b;

					memcpy(&a, &sphere[index][axis], 4);
					memcpy(&b, &th.sphere[index][axis], 4);
					sphere_ulps += (a > b ? a - b : b - a) <= 2 ? 1 : 0;
				}
			}
			sphere_differ += differ != 0;
			tris_differ += tris[index] != th.tris[index];
#ifdef DC_GLASS_PANES_RAYS_BUILT
			pane_differ += pane[index] != th.pane[index];
#else
			(void)pane;
#endif
		}
#ifdef DC_GLASS_PANES_RAYS_BUILT
		panes_made = th.pane_count;
		if ((unsigned long)th.pane_count != header->panes)
			pane_differ += 1000000;
		else
		{
			for (index = 0; index < th.pane_count; index++)
			{
				int piece;

				if (panes[index].count != th.panes[index].count)
				{
					piece_differ++;
					continue;
				}
				for (piece = 0; piece < panes[index].count; piece++)
					piece_differ += memcmp(panes[index].sphere[piece], th.panes[index].sphere[piece], 16) != 0;
			}
		}
#else
		(void)panes;
#endif
	}
	printf("halo: cm4t: check: %ld surfaces %ld units %ld panes made: differ ranges %ld, unit %ld, cluster %ld, "
		"sphere %ld (%ld of them within 2 ulps a float), tris %ld, pane %ld, pane pieces %ld\n", surfaces, th.units,
		panes_made, ranges_differ, unit_differ, cluster_differ, sphere_differ, sphere_ulps, tris_differ, pane_differ,
		piece_differ);
	/* (the shadow verdicts below read the block's arrays) */
	th_probe.sphere = (float const (*)[4])at;
	th_probe.unit = (short const *)((unsigned char const *)at + 16 * header->units + 132 * header->panes);
	th_probe.cluster = th_probe.unit + surfaces;
	th_probe.bsp = bsp;
}

/* the portal stage of one draw again, from the block's arrays: each met unit's verdict against the one the made tables
gave (th.beside, as the portal loop left it: 1 beside every frustum, 0 not) */
static void th_probe_verdicts(struct th_range const *range, long first, long count, long met)
{
	static unsigned char *shadow;
	static long shadow_units;
	long k, m;

	if (!th_probe.sphere || th_probe.bsp != th.bsp)
		return;
	if (shadow_units != th.units)
	{
		th_release(shadow);
		shadow = (unsigned char *)malloc(th.units + 1);
		shadow_units = shadow ? th.units : 0;
	}
	if (!shadow)
		return;
	for (m = 0; m < met; m++)
		shadow[th.met_list[m]] = 1;
	for (k = 0; k < count; k++)
	{
		long s = render.environment_surface_indices[first + k] - range->first;
		long unit = th_probe.unit[range->offset + s];
		short cluster = th_probe.cluster[range->offset + s];
		boolean beside = FALSE;

		if (!shadow[unit])
			continue;
		if (cluster >= 0 && th.rendered[cluster] >= 0)
		{
			struct render_frustum const *frustum = &render.rendered_clusters[th.rendered[cluster]].frustum;
			float const *sphere = th_probe.sphere[unit];
			short plane_index;

			for (plane_index = 0; plane_index < 4 && !beside; plane_index++)
			{
				real_plane3d const *plane = &frustum->world_planes[plane_index];

				beside = plane->n.i * sphere[0] + plane->n.j * sphere[1] + plane->n.k * sphere[2] - plane->d > sphere[3];
			}
		}
		shadow[unit] = beside ? 1 : 0;
	}
	for (m = 0; m < met; m++)
	{
		short unit = th.met_list[m];

		th_probe.units_compared++;
		if ((shadow[unit] != 0) != (th.beside[unit] != 0))
		{
			if (!th_probe.differ)
				printf("halo: cm4t: verdict differs: unit %d, block says %d, made tables say %d\n", unit, shadow[unit],
					th.beside[unit]);
			th_probe.differ++;
		}
		if (th_probe.units_compared / 2000 != th_probe.units_printed)
		{
			th_probe.units_printed = th_probe.units_compared / 2000;
			printf("halo: cm4t: verdicts: %lu unit verdicts compared, %lu differ\n", th_probe.units_compared,
				th_probe.differ);
		}
	}
}
#endif
#endif
#line 545
/* the map's units and the transparent surfaces' clusters */
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
/* (phase CM4-M: one surface a subcluster of cluster_index names, th_make's loop body below; the converter's masks in
place of the surface indices have it called for each surface of a mask, ascending: the same set) */
static void th_note_surface(
	long surface,
	long cluster_index)
{
	long low = 0, high = th.range_count;

#if defined(HALO_DC_GLOW_WALLS_READ) || defined(HALO_DC_CUTS_AB)
	if ((surface & 0x70000000L) == 0x10000000L)
		surface &= ~0x10000000L;
#endif
	while (low < high)
	{
		long middle = (low + high) / 2;

		if (surface < th.ranges[middle].first)
			high = middle;
		else if (surface >= th.ranges[middle].first + th.ranges[middle].count)
			low = middle + 1;
		else
		{
			short *slot = &th.cluster[th.ranges[middle].offset + surface - th.ranges[middle].first];

			*slot = *slot >= 0 && *slot != (short)cluster_index ? (short)-3 : *slot == -3 ? (short)-3 :
				(short)cluster_index;
			break;
		}
	}
}
#endif

#line 546
static boolean th_make(void)
{
	struct structure_bsp *bsp = global_structure_bsp_get();
	long lightmap_index, material_index, surfaces = 0, cluster_index, view, unit;

	th_free();
	th.bsp = bsp;
	th.failed = TRUE;
	if (!bsp)
		return FALSE;
#ifdef HALO_DC_CAMPAIGN_TH_TABLES
	/* port: (phase CM4-T) the slots for the game's local players: the campaign plays at 1 (co-op: 2) */
	th_views = local_player_count();
	th_views = th_views < 1 ? 1 : th_views > TH_VIEWS ? TH_VIEWS : th_views;
#endif
#line 556
	/* (the ranges first: the transparent materials and their surfaces' count) */
	for (lightmap_index = 0; lightmap_index < bsp->lightmaps.count; lightmap_index++)
	{
		struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(&bsp->lightmaps, lightmap_index,
			struct structure_lightmap);

		for (material_index = 0; material_index < lightmap->materials.count; material_index++)
		{
			struct structure_material *material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials, material_index,
				struct structure_material);
			struct shader *shader = shader_definition_get(material->shader.index);

			if (shader && shader_type_is_transparent(shader->base.type) && material->surface_count > 0 &&
				material->vertices.count > 0)
			{
				th.range_count++;
				surfaces += material->surface_count;
			}
		}
	}
	if (!th.range_count)
	{
		th.failed = FALSE;
		return TRUE;
	}
	th.ranges = (struct th_range *)malloc(th.range_count * sizeof(*th.ranges));
#ifdef HALO_DC_CAMPAIGN_TH_TABLES
	/* port: (phase CM4-T) the BSP's table in place (the ranges as the second pass finds them first) */
	if (th.ranges && bsp->pathfinding_edges.count > 0
#ifdef HALO_DC_PROBE_CM4T_CHECK
		&& FALSE
#endif
		)
	{
		long fill = 0, offset = 0;

		for (lightmap_index = 0; lightmap_index < bsp->lightmaps.count; lightmap_index++)
		{
			struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(&bsp->lightmaps, lightmap_index,
				struct structure_lightmap);

			for (material_index = 0; material_index < lightmap->materials.count; material_index++)
			{
				struct structure_material *material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials, material_index,
					struct structure_material);
				struct shader *shader = shader_definition_get(material->shader.index);

				if (!shader || !shader_type_is_transparent(shader->base.type) || material->surface_count <= 0 ||
					material->vertices.count <= 0)
					continue;
				th.ranges[fill].first = material->first_surface_index;
				th.ranges[fill].count = material->surface_count;
				th.ranges[fill].offset = offset;
				fill++;
				offset += material->surface_count;
			}
		}
		if (fill == th.range_count && th_tables_take(bsp, surfaces))
		{
			surfaces = offset;
			goto tables_ready;
		}
	}
#endif
#line 582
	th.unit = (short *)malloc(surfaces * sizeof(short));
	th.cluster = (short *)malloc(surfaces * sizeof(short));
	/* (at most a unit a surface) */
	th.sphere = (float (*)[4])malloc(surfaces * sizeof(*th.sphere));
	th.tris = (unsigned char *)malloc(surfaces);
	th.pane = TH_PANE_ALLOC(surfaces);
	if (!th.ranges || !th.unit || !th.cluster || !th.sphere || !th.tris || TH_PANE_MISSING(th.pane))
	{
		th_free();
		return FALSE;
	}
	TH_PANE_FILL(surfaces);
	memset(th.tris, 0, surfaces);
	memset(th.cluster, 0xff, surfaces * sizeof(short));
	th.range_count = 0;
	surfaces = 0;
	for (lightmap_index = 0; lightmap_index < bsp->lightmaps.count; lightmap_index++)
	{
		struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(&bsp->lightmaps, lightmap_index,
			struct structure_lightmap);

		for (material_index = 0; material_index < lightmap->materials.count; material_index++)
		{
			struct structure_material *material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials, material_index,
				struct structure_material);
			struct shader *shader = shader_definition_get(material->shader.index);
			struct th_range *range;

			if (!shader || !shader_type_is_transparent(shader->base.type) || material->surface_count <= 0 ||
				material->vertices.count <= 0)
				continue;
			range = &th.ranges[th.range_count++];
			range->first = material->first_surface_index;
			range->count = material->surface_count;
			range->offset = surfaces;
			if (!th_material_units(bsp, material, surfaces, shader->base.type == TH_SHADER_TYPE_GLASS))
			{
				th_free();
				return FALSE;
			}
			surfaces += material->surface_count;
		}
	}
	/* (each transparent surface's cluster, from the subclusters' references: structure_visibility.c's layouts) */
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
	/* (phase CM4-M: the BSP's first cluster's unused[0], at 0x10, is the converter's mark of its masks) */
	boolean masks_in_place = bsp->clusters.count > 0 &&
		*(long const *)((char const *)bsp->clusters.address + 0x10) == 0x4D534B31L;
#endif
#line 626
	for (cluster_index = 0; cluster_index < bsp->clusters.count && cluster_index < TH_CLUSTERS; cluster_index++)
	{
		struct th_tag_cluster
		{
			short shorts[8];
			long unused[6];
			struct tag_block predicted_resources, subclusters;
			word first_lens_flare_marker_index, lens_flare_marker_count;
			struct tag_block surface_indices, mirrors, portal_indices;
		} const *cluster = (struct th_tag_cluster const *)((char const *)bsp->clusters.address + cluster_index * 0x68);
		struct th_tag_subcluster
		{
			real_rectangle3d world_bounds;
			struct tag_block surface_indices;
		} const *subclusters = (struct th_tag_subcluster const *)cluster->subclusters.address;
		long subcluster_index, reference;

		for (subcluster_index = 0; subcluster_index < cluster->subclusters.count; subcluster_index++)
		{
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
			if (masks_in_place)
			{
				/* (phase CM4-M: the converter's masks, structure_visibility.c's subcluster_masks_in_place: a long of
				valid surfaces, then (word, bits) pairs; the cluster's unused[0] is the mark) */
				long const *block = (long const *)subclusters[subcluster_index].surface_indices.address;
				long longs = subclusters[subcluster_index].surface_indices.count, mask;

				for (mask = 1; mask + 1 < longs; mask += 2)
				{
					unsigned long bits = (unsigned long)block[mask + 1];
					long bit, base = (long)(block[mask] & 0xFFFFUL) << 5;

					for (bit = 0; bit < 32; bit++)
					{
						if (bits & (1UL << bit))
							th_note_surface(base + bit, cluster_index);
					}
				}
				continue;
			}
#endif
#line 645
			/* (a subcluster's surface indices: a long each, as structure_visibility_traverse_subclusters reads them) */
			long const *references = (long const *)subclusters[subcluster_index].surface_indices.address;

			for (reference = 0; reference < subclusters[subcluster_index].surface_indices.count; reference++)
			{
				long surface = references[reference], low = 0, high = th.range_count;

#if defined(HALO_DC_GLOW_WALLS_READ) || defined(HALO_DC_CUTS_AB)
				/* (the converter's bit 28 on a wall glow's reference, which the 3-4-view cut leaves out of a view: the
				surface it is, so its unit still has its cluster at 1 and 2 views; structure_visibility.c) */
				if ((surface & 0x70000000L) == 0x10000000L)
					surface &= ~0x10000000L;
#endif
				while (low < high)
				{
					long middle = (low + high) / 2;

					if (surface < th.ranges[middle].first)
						high = middle;
					else if (surface >= th.ranges[middle].first + th.ranges[middle].count)
						low = middle + 1;
					else
					{
						/* (a surface two clusters list: -3, never judged by one cluster's frustum) */
						short *slot = &th.cluster[th.ranges[middle].offset + surface - th.ranges[middle].first];

						*slot = *slot >= 0 && *slot != (short)cluster_index ? (short)-3 : *slot == -3 ? (short)-3 :
							(short)cluster_index;
						break;
					}
				}
			}
		}
	}
#ifdef HALO_DC_CAMPAIGN_TH_TABLES
tables_ready:
#endif
#line 679
	th.slots = (struct th_slot *)malloc(TH_VIEWS_NOW * th.units * sizeof(*th.slots));
	th.met = (unsigned long *)malloc(th.units * sizeof(unsigned long));
	th.beside = (unsigned char *)malloc(th.units);
	th.met_list = (short *)malloc(th.units * sizeof(short));
	th.pane_views = th.pane_count ?
		(struct th_pane_view *)malloc(TH_VIEWS_NOW * th.pane_count * sizeof(*th.pane_views)) : NULL;
	if (!th.slots || !th.met || !th.beside || !th.met_list || (th.pane_count && !th.pane_views))
	{
		th_free();
		return FALSE;
	}
	for (unit = 0; unit < TH_VIEWS_NOW * th.pane_count; unit++)
	{
		int piece;

		for (piece = 0; piece < TH_PANE_PIECES; piece++)
			th.pane_views[unit].blocker[piece] = NONE;
		th.pane_views[unit].first = 0;
	}
	for (view = 0; view < TH_VIEWS_NOW; view++)
	{
		for (unit = 0; unit < th.units; unit++)
		{
			struct th_slot *slot = &th.slots[view * th.units + unit];

			slot->blocker = NONE;
			slot->last_ray = 0;
			slot->verdict = _th_unknown;
		}
	}
	memset(th.met, 0, th.units * sizeof(unsigned long));
	memset(th.blockers, 0, sizeof(th.blockers));
	th.draw_stamp = 0;
	printf("halo: transparent hidden: %ld transparent materials, %ld triangles, %ld units, %ld glass panes (%lu "
		"bytes)\n", th.range_count, surfaces, th.units, th.pane_count, (unsigned long)(th.range_count *
		sizeof(*th.ranges) + surfaces * 6 + th.units * (sizeof(*th.sphere) + TH_VIEWS_NOW * sizeof(*th.slots) +
		sizeof(unsigned long) + 3) + th.pane_count * (sizeof(*th.panes) + TH_VIEWS_NOW * sizeof(*th.pane_views))));
#ifdef DC_GLASS_PANES_RAYS_BUILT
	for (unit = 0; unit < th.units; unit++)
	{
		if (th.pane[unit] >= 0)
			printf("halo: glass pane %d: unit %ld, %d triangles, radius %.2f, %ld pieces of radius %.2f\n",
				th.pane[unit], unit, th.tris[unit], th.sphere[unit][3], th.panes[th.pane[unit]].count,
				th.panes[th.pane[unit]].sphere[0][3]);
	}
#endif
#ifdef HALO_DC_PROBE_CM4M_MASKS
	{
		/* (phase CM4-M, measurement only: the surfaces' clusters, a hash, for the converter's masks against the runtime's) */
		unsigned long cm4m_hash = 2166136261UL;
		long cm4m_index;

		for (cm4m_index = 0; cm4m_index < surfaces; cm4m_index++)
			cm4m_hash = (cm4m_hash ^ (unsigned long)(unsigned short)th.cluster[cm4m_index]) * 16777619UL;
		printf("halo: cm4m: th clusters %ld hash %08lx\n", surfaces, cm4m_hash);
	}
#endif
#if defined(HALO_DC_CAMPAIGN_TH_TABLES) && defined(HALO_DC_PROBE_CM4T_CHECK)
	th_tables_check(bsp, surfaces);
#endif
#line 725
	th.failed = FALSE;
	return TRUE;
}

#ifdef HALO_DC_PROBE_CM3_BUILD_TIMES
/* port: (phase CM3, measurement only) a per-BSP block's build timed at its first use, for the campaign's load points */
static boolean th_make_cm3_timed(void)
{
	extern unsigned long long dc_bench_now(void);
	unsigned long long cm3_start = dc_bench_now();
	boolean cm3_result = th_make();
	unsigned long cm3_us = (unsigned long)(dc_bench_now() - cm3_start);

	if (cm3_us >= 200)
		printf("halo: cm3: th_make %lu us\n", cm3_us);
	return cm3_result;
}
#define th_make th_make_cm3_timed
#endif

/* a collision surface's polygon, kept by surface */
static struct th_blocker const *th_blocker(long surface_index)
{
	struct th_blocker *blocker = &th.blockers[(unsigned long)surface_index & (TH_BLOCKERS - 1)];
	struct collision_bsp *bsp;
	struct collision_surface const *surface;
	long edge_index, first;

	if (blocker->count && blocker->surface == surface_index)
		return blocker;
	blocker->surface = surface_index;
	blocker->count = 0;
	bsp = global_collision_bsp_get();
	if (!bsp || surface_index < 0 || surface_index >= bsp->surfaces.count)
		return blocker;
	surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface);
	/* (only a surface drawn opaque hides what is behind it: glass collides too) */
	{
		struct structure_bsp *structure = global_structure_bsp_get();
		struct shader *shader;

		if (!structure || surface->material_index < 0 || surface->material_index >= structure->collision_materials.count)
			return blocker;
		shader = shader_definition_get(TAG_BLOCK_GET_ELEMENT(&structure->collision_materials, surface->material_index,
			struct structure_collision_material)->shader.index);
		if (!shader || shader_type_is_transparent(shader->base.type))
			return blocker;
	}
	first = edge_index = surface->first_edge_index;
	do
	{
		struct collision_edge const *edge;
		struct collision_vertex const *vertex;
		boolean reverse;

		if (edge_index < 0 || edge_index >= bsp->edges.count || blocker->count == TH_BLOCKER_POINTS)
		{
			blocker->count = 0;
			return blocker;
		}
		edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index, struct collision_edge);
		reverse = edge->surface_indices[1] == surface_index;
		vertex = TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[reverse ? 1 : 0], struct collision_vertex);
		blocker->points[blocker->count++] = vertex->point;
		edge_index = edge->edge_indices[reverse ? 1 : 0];
	}
	while (edge_index != first);
	if (blocker->count < 3)
	{
		blocker->count = 0;
		return blocker;
	}
	{
		long index;

		blocker->centroid.x = blocker->centroid.y = blocker->centroid.z = 0.f;
		for (index = 0; index < blocker->count; index++)
		{
			blocker->centroid.x += blocker->points[index].x;
			blocker->centroid.y += blocker->points[index].y;
			blocker->centroid.z += blocker->points[index].z;
		}
		blocker->centroid.x /= (real)blocker->count;
		blocker->centroid.y /= (real)blocker->count;
		blocker->centroid.z /= (real)blocker->count;
	}
	return blocker;
}

static inline void th_cross(real_vector3d *out, real_vector3d const *a, real_vector3d const *b)
{
	out->i = a->j * b->k - a->k * b->j;
	out->j = a->k * b->i - a->i * b->k;
	out->k = a->i * b->j - a->j * b->i;
}

/* whether the sphere lies wholly inside the shadow the polygon casts from
the eye: beyond its plane, and inside the plane through the eye and each
edge, by the radius; the polygon wholly in front of the eye */
static boolean th_shadowed(struct th_blocker const *blocker, real_point3d const *eye, float const *sphere)
{
	real_vector3d normal = { 0.f, 0.f, 0.f }, to_centre, to_middle;
	real eye_side, centre_side, length;
	long index;

	if (blocker->count < 3)
		return FALSE;
	/* (the plane by Newell's sums: any convex polygon, collinear corners or not) */
	for (index = 0; index < blocker->count; index++)
	{
		real_point3d const *a = &blocker->points[index], *b = &blocker->points[(index + 1) % blocker->count];

		normal.i += (a->y - b->y) * (a->z + b->z);
		normal.j += (a->z - b->z) * (a->x + b->x);
		normal.k += (a->x - b->x) * (a->y + b->y);
	}
	length = sqrtf(normal.i * normal.i + normal.j * normal.j + normal.k * normal.k);
	if (length < 1e-6f)
		return FALSE;
	normal.i /= length;
	normal.j /= length;
	normal.k /= length;
	eye_side = normal.i * (eye->x - blocker->centroid.x) + normal.j * (eye->y - blocker->centroid.y) +
		normal.k * (eye->z - blocker->centroid.z);
	centre_side = normal.i * (sphere[0] - blocker->centroid.x) + normal.j * (sphere[1] - blocker->centroid.y) +
		normal.k * (sphere[2] - blocker->centroid.z);
	if (eye_side > -1e-3f && eye_side < 1e-3f)
		return FALSE;
	/* (beyond the plane, from the eye, by the radius) */
	if (eye_side > 0.f ? centre_side > -sphere[3] : centre_side < sphere[3])
		return FALSE;
	/* (the polygon wholly in front of the eye: none of it clipped by the near plane) */
	for (index = 0; index < blocker->count; index++)
	{
		real_point3d const *point = &blocker->points[index];

		if ((point->x - eye->x) * render.camera.forward.i + (point->y - eye->y) * render.camera.forward.j +
			(point->z - eye->z) * render.camera.forward.k < 0.05f)
			return FALSE;
	}
	to_centre.i = sphere[0] - eye->x;
	to_centre.j = sphere[1] - eye->y;
	to_centre.k = sphere[2] - eye->z;
	to_middle.i = blocker->centroid.x - eye->x;
	to_middle.j = blocker->centroid.y - eye->y;
	to_middle.k = blocker->centroid.z - eye->z;
	for (index = 0; index < blocker->count; index++)
	{
		real_point3d const *a = &blocker->points[index], *b = &blocker->points[(index + 1) % blocker->count];
		real_vector3d to_a = { a->x - eye->x, a->y - eye->y, a->z - eye->z };
		real_vector3d to_b = { b->x - eye->x, b->y - eye->y, b->z - eye->z };
		real_vector3d side;
		real inside, squared;

		th_cross(&side, &to_a, &to_b);
		/* (pointed into the shadow: toward the polygon's middle) */
		if (side.i * to_middle.i + side.j * to_middle.j + side.k * to_middle.k < 0.f)
		{
			side.i = -side.i;
			side.j = -side.j;
			side.k = -side.k;
		}
		inside = side.i * to_centre.i + side.j * to_centre.j + side.k * to_centre.k;
		squared = side.i * side.i + side.j * side.j + side.k * side.k;
		if (inside <= 0.f || inside * inside < sphere[3] * sphere[3] * squared)
			return FALSE;
	}
	return TRUE;
}

#ifdef HALO_DC_TRANSPARENT_HIDDEN_WALLS
/* (PROBE, --transparent-hidden-walls: a blocker as a whole wall) the opaque
collision surfaces of one plane joined across their shared edges into walls,
at the map's load. A unit is in a wall's shadow when its sphere is beyond
the wall's plane by its radius, the eye in front of it, its centre's
projection from the eye inside one of the wall's polygons, and the cone from
the eye round the sphere crosses none of the wall's outer edges (an edge
whose other surface is not the wall's: a doorway's too). The cone's
footprint on the plane is then a disc inside the wall: exact, holes or not */
struct th_wall
{
	real_plane3d plane;
	long first_surface, surface_count;
	long first_edge, edge_count;
};

static struct
{
	void const *bsp;
	short *wall;              /* by collision surface: its wall, NONE */
	struct th_wall *walls;
	long *surfaces;           /* the walls' surfaces */
	long (*edges)[2];         /* the walls' outer edges: their two vertices */
	long wall_count, surface_count, edge_count;
	unsigned long bytes, make_us;
	unsigned long tests, edge_tests, flipped;
} th_walls;

/* (collision_bsp.c's surface flags, private there: two-sided, invisible, breakable) */
#define TH_SURFACE_UNUSABLE ((1 << 0) | (1 << 1) | (1 << 3))

static boolean th_wall_surface_usable(struct collision_bsp const *bsp, long surface_index, struct structure_bsp *structure)
{
	struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index,
		struct collision_surface);
	struct shader *shader;

	if ((surface->flags & TH_SURFACE_UNUSABLE) || surface->material_index < 0 ||
		surface->material_index >= structure->collision_materials.count)
		return FALSE;
	shader = shader_definition_get(TAG_BLOCK_GET_ELEMENT(&structure->collision_materials, surface->material_index,
		struct structure_collision_material)->shader.index);
	return shader && !shader_type_is_transparent(shader->base.type);
}

static void th_walls_free(void)
{
	th_release(th_walls.wall);
	th_release(th_walls.walls);
	th_release(th_walls.surfaces);
	th_release(th_walls.edges);
	memset(&th_walls, 0, sizeof(th_walls));
}

static void th_walls_make(void)
{
	struct collision_bsp *bsp = global_collision_bsp_get();
	struct structure_bsp *structure = global_structure_bsp_get();
	unsigned long start = (unsigned long)dc_bench_now();
	long count, s, edges_room;

	th_walls_free();
	if (!bsp || !structure)
		return;
	th_walls.bsp = bsp;
	count = bsp->surfaces.count;
	edges_room = bsp->edges.count * 2;
	th_walls.wall = (short *)malloc(count * sizeof(short));
	th_walls.walls = (struct th_wall *)malloc(count * sizeof(struct th_wall));
	th_walls.surfaces = (long *)malloc(count * sizeof(long));
	th_walls.edges = (long (*)[2])malloc(edges_room * sizeof(*th_walls.edges));
	if (!th_walls.wall || !th_walls.walls || !th_walls.surfaces || !th_walls.edges)
	{
		th_walls_free();
		printf("halo: transparent hidden walls: no room\n");
		return;
	}
	for (s = 0; s < count; s++)
		th_walls.wall[s] = th_wall_surface_usable(bsp, s, structure) ? (short)-2 : (short)NONE;
	for (s = 0; s < count && th_walls.wall_count < 0x7fff; s++)
	{
		struct th_wall *wall;
		long designator, next, plane_index;

		if (th_walls.wall[s] != -2)
			continue;
		wall = &th_walls.walls[th_walls.wall_count];
		designator = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, s, struct collision_surface)->plane_designator;
		plane_index = designator & LONG_MAX;
		if (plane_index >= bsp->bsp3d.planes.count)
		{
			th_walls.wall[s] = NONE;
			continue;
		}
		wall->plane = *TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, plane_index, real_plane3d);
		if (designator < 0)
		{
			wall->plane.n.i = -wall->plane.n.i;
			wall->plane.n.j = -wall->plane.n.j;
			wall->plane.n.k = -wall->plane.n.k;
			wall->plane.d = -wall->plane.d;
		}
		wall->first_surface = th_walls.surface_count;
		wall->surface_count = 0;
		/* (the surfaces of this plane joined across shared edges: a flood from s, the wall's list its queue) */
		th_walls.wall[s] = (short)th_walls.wall_count;
		th_walls.surfaces[th_walls.surface_count++] = s;
		for (next = wall->first_surface; next < th_walls.surface_count; next++)
		{
			long surface_index = th_walls.surfaces[next];
			long first = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface)->first_edge_index;
			long edge_index = first, guard = 0;

			do
			{
				struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index,
					struct collision_edge);
				boolean reverse = edge->surface_indices[1] == surface_index;
				long other = edge->surface_indices[reverse ? 0 : 1];

				if (other >= 0 && other < count && th_walls.wall[other] == -2 &&
					TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, other, struct collision_surface)->plane_designator ==
					designator)
				{
					th_walls.wall[other] = (short)th_walls.wall_count;
					th_walls.surfaces[th_walls.surface_count++] = other;
				}
				edge_index = edge->edge_indices[reverse ? 1 : 0];
			}
			while (edge_index != first && edge_index >= 0 && edge_index < bsp->edges.count && ++guard < 64);
		}
		wall->surface_count = th_walls.surface_count - wall->first_surface;
		/* (its outer edges: an edge whose other surface is not the wall's) */
		wall->first_edge = th_walls.edge_count;
		for (next = wall->first_surface; next < th_walls.surface_count; next++)
		{
			long surface_index = th_walls.surfaces[next];
			long first = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface)->first_edge_index;
			long edge_index = first, guard = 0;

			do
			{
				struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index,
					struct collision_edge);
				boolean reverse = edge->surface_indices[1] == surface_index;
				long other = edge->surface_indices[reverse ? 0 : 1];

				if ((other < 0 || other >= count || th_walls.wall[other] != th_walls.wall_count) &&
					th_walls.edge_count < edges_room)
				{
					th_walls.edges[th_walls.edge_count][0] = edge->vertex_indices[0];
					th_walls.edges[th_walls.edge_count][1] = edge->vertex_indices[1];
					th_walls.edge_count++;
				}
				edge_index = edge->edge_indices[reverse ? 1 : 0];
			}
			while (edge_index != first && edge_index >= 0 && edge_index < bsp->edges.count && ++guard < 64);
		}
		wall->edge_count = th_walls.edge_count - wall->first_edge;
		th_walls.wall_count++;
	}
	th_walls.make_us = (unsigned long)dc_bench_now() - start;
	/* (what a kept table would need: the map, the walls, their surfaces and outer edges) */
	th_walls.bytes = count * sizeof(short) + th_walls.wall_count * sizeof(struct th_wall) +
		th_walls.surface_count * sizeof(long) + th_walls.edge_count * sizeof(*th_walls.edges);
	{
		long w, largest = 0, largest_edges = 0;

		for (w = 0; w < th_walls.wall_count; w++)
		{
			largest = th_walls.walls[w].surface_count > largest ? th_walls.walls[w].surface_count : largest;
			largest_edges = th_walls.walls[w].edge_count > largest_edges ? th_walls.walls[w].edge_count : largest_edges;
		}
		printf("halo: transparent hidden walls: %ld collision surfaces, %ld walls (the largest %ld surfaces, %ld outer "
			"edges), %ld outer edges; %lu bytes; %.1f ms to make\n", count, th_walls.wall_count, largest,
			largest_edges, th_walls.edge_count, th_walls.bytes, th_walls.make_us / 1000.f);
	}
}

/* a point inside a convex collision surface (its plane the wall's) */
static boolean th_wall_surface_holds(struct collision_bsp const *bsp, long surface_index, real_vector3d const *normal,
	real_point3d const *point)
{
	long first = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface)->first_edge_index;
	long edge_index = first, guard = 0;
	int signs = 0;

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index, struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		real_point3d const *a = &TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[0],
			struct collision_vertex)->point;
		real_point3d const *b = &TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[1],
			struct collision_vertex)->point;
		real_vector3d along = { b->x - a->x, b->y - a->y, b->z - a->z }, to = { point->x - a->x, point->y - a->y,
			point->z - a->z }, cross;
		real side;

		th_cross(&cross, &along, &to);
		side = cross.i * normal->i + cross.j * normal->j + cross.k * normal->k;
		/* (each edge as the surface walks it: reversed where the edge is its other side's) */
		if (reverse)
			side = -side;
		signs |= side > 0.f ? 1 : side < 0.f ? 2 : 0;
		if (signs == 3)
			return FALSE;
		edge_index = edge->edge_indices[reverse ? 1 : 0];
	}
	while (edge_index != first && edge_index >= 0 && edge_index < bsp->edges.count && ++guard < 64);
	return TRUE;
}

/* whether the wall holding the collision surface hides the sphere (hit: the
surface a ray just stopped at, front-facing: the eye is in front of its
plane, which turns the wall's plane round if its designator said not) */
static boolean th_wall_hides(long surface_index, real_point3d const *eye, float const *sphere, boolean hit)
{
	struct collision_bsp *bsp = global_collision_bsp_get();
	struct th_wall const *wall;
	real eye_side, centre_side, t;
	real_point3d middle;
	real_vector3d to_centre;
	long index;
	boolean inside = FALSE;

	if (th_walls.bsp != bsp)
		th_walls_make();
	if (!th_walls.wall || surface_index < 0 || surface_index >= bsp->surfaces.count ||
		th_walls.wall[surface_index] < 0)
		return FALSE;
	th_walls.tests++;
	wall = &th_walls.walls[th_walls.wall[surface_index]];
	if (hit && wall->plane.n.i * eye->x + wall->plane.n.j * eye->y + wall->plane.n.k * eye->z - wall->plane.d < 0.f)
	{
		struct th_wall *turned = &th_walls.walls[th_walls.wall[surface_index]];

		turned->plane.n.i = -turned->plane.n.i;
		turned->plane.n.j = -turned->plane.n.j;
		turned->plane.n.k = -turned->plane.n.k;
		turned->plane.d = -turned->plane.d;
		th_walls.flipped++;
	}
	eye_side = wall->plane.n.i * eye->x + wall->plane.n.j * eye->y + wall->plane.n.k * eye->z - wall->plane.d;
	centre_side = wall->plane.n.i * sphere[0] + wall->plane.n.j * sphere[1] + wall->plane.n.k * sphere[2] -
		wall->plane.d;
	/* (the eye in front, far enough that the footprint is beyond the near plane; the sphere beyond) */
	if (eye_side < 0.1f || centre_side > -sphere[3])
		return FALSE;
	to_centre.i = sphere[0] - eye->x;
	to_centre.j = sphere[1] - eye->y;
	to_centre.k = sphere[2] - eye->z;
	t = eye_side / (eye_side - centre_side);
	middle.x = eye->x + to_centre.i * t;
	middle.y = eye->y + to_centre.j * t;
	middle.z = eye->z + to_centre.k * t;
	for (index = 0; index < wall->surface_count && !inside; index++)
		inside = th_wall_surface_holds(bsp, th_walls.surfaces[wall->first_surface + index], &wall->plane.n, &middle);
	if (!inside)
		return FALSE;
	for (index = 0; index < wall->edge_count; index++)
	{
		long const *edge = th_walls.edges[wall->first_edge + index];
		real_point3d const *a = &TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge[0], struct collision_vertex)->point;
		real_point3d const *b = &TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge[1], struct collision_vertex)->point;
		real_vector3d to_a = { a->x - eye->x, a->y - eye->y, a->z - eye->z };
		real_vector3d to_b = { b->x - eye->x, b->y - eye->y, b->z - eye->z };
		real_vector3d across, side_a, side_b;
		real distance, squared;

		th_walls.edge_tests++;
		/* (the sphere wholly to one side of the plane through the eye and the edge: the cone misses it) */
		th_cross(&across, &to_a, &to_b);
		distance = across.i * to_centre.i + across.j * to_centre.j + across.k * to_centre.k;
		squared = across.i * across.i + across.j * across.j + across.k * across.k;
		if (distance * distance >= sphere[3] * sphere[3] * squared)
			continue;
		/* (or wholly past one end of the edge's span: beyond the plane through the eye and a, or b, square to it) */
		th_cross(&side_a, &across, &to_a);
		if (side_a.i * to_b.i + side_a.j * to_b.j + side_a.k * to_b.k < 0.f)
		{
			side_a.i = -side_a.i;
			side_a.j = -side_a.j;
			side_a.k = -side_a.k;
		}
		distance = side_a.i * to_centre.i + side_a.j * to_centre.j + side_a.k * to_centre.k;
		squared = side_a.i * side_a.i + side_a.j * side_a.j + side_a.k * side_a.k;
		if (distance < 0.f && distance * distance >= sphere[3] * sphere[3] * squared)
			continue;
		th_cross(&side_b, &across, &to_b);
		if (side_b.i * to_a.i + side_b.j * to_a.j + side_b.k * to_a.k < 0.f)
		{
			side_b.i = -side_b.i;
			side_b.j = -side_b.j;
			side_b.k = -side_b.k;
		}
		distance = side_b.i * to_centre.i + side_b.j * to_centre.j + side_b.k * to_centre.k;
		squared = side_b.i * side_b.i + side_b.j * side_b.j + side_b.k * side_b.k;
		if (distance < 0.f && distance * distance >= sphere[3] * sphere[3] * squared)
			continue;
		return FALSE;
	}
	return TRUE;
}
#endif

/* whether the blocker the surface stands for hides the sphere: its polygon,
or with the walls' probe its whole wall */
static boolean th_hides(long surface_index, real_point3d const *eye, float const *sphere, boolean hit)
{
#ifdef HALO_DC_TRANSPARENT_HIDDEN_WALLS
	return th_wall_hides(surface_index, eye, sphere, hit);
#else
	(void)hit;
	return th_shadowed(th_blocker(surface_index), eye, sphere);
#endif
}

/* the view's ray budget: TRUE, a ray may be cast (and is counted) */
static boolean th_ray_take(void)
{
	if (th.rays_key != ((th.frame << 3) | (render.local_player_index & 7)))
	{
		th.rays_key = (th.frame << 3) | (render.local_player_index & 7);
		th.rays = 0;
	}
	if (th.rays >= TH_RAYS_A_VIEW)
	{
		th.rays_refused++;
		return FALSE;
	}
	th.rays++;
	th.rays_cast++;
	return TRUE;
}

#ifdef DC_GLASS_PANES_RAYS_BUILT
/* (phase GW) a glass unit's verdict by its pieces: hidden when every piece
is wholly in the shadow of its own kept polygon, or of the polygon its ray
stops at; a ray that reaches its piece, or none left in the budget, and it
is drawn */
static boolean th_pane_blocked(struct th_slot *slot, struct th_pane const *pane, struct th_pane_view *state)
{
	real_point3d const *eye = &render.camera.position;
	long n, missing = 0;

	th.pane_views_judged++;
	for (n = 0; n < pane->count; n++)
	{
		if (state->blocker[n] != NONE && th_hides(state->blocker[n], eye, pane->sphere[n], FALSE))
			th.pane_pieces_kept++;
		else
		{
			state->blocker[n] = NONE;
			missing++;
		}
	}
	if (!missing)
	{
		slot->verdict = _th_hidden;
		th.pane_hidden++;
		return TRUE;
	}
	/* (seen lately: drawn without a ray) */
	if (slot->verdict == _th_seen && th.frame - slot->last_ray < TH_RAY_INTERVAL)
		return FALSE;
	slot->last_ray = th.frame;
	/* (the pieces without a blocker, the one a ray last reached first) */
	for (n = 0; n < pane->count; n++)
	{
		long piece = (state->first + n) % pane->count;
		float const *sphere = pane->sphere[piece];
		struct collision_result collision;
		real_vector3d vector;

		if (state->blocker[piece] != NONE)
			continue;
		if (!th_ray_take())
		{
			slot->verdict = _th_seen;
			return FALSE;
		}
		th.pane_rays++;
		vector.i = sphere[0] - eye->x;
		vector.j = sphere[1] - eye->y;
		vector.k = sphere[2] - eye->z;
		if (collision_test_vector(th_ray_flags, eye, &vector, NONE, &collision) &&
			collision.type == _collision_result_structure)
		{
			th.rays_hit++;
			if (th_hides(collision.surface_index, eye, sphere, TRUE))
			{
				state->blocker[piece] = collision.surface_index;
				continue;
			}
		}
		state->first = piece;
		slot->verdict = _th_seen;
		return FALSE;
	}
	slot->verdict = _th_hidden;
	th.pane_hidden++;
	return TRUE;
}
#endif

/* the blocker stage: a unit's verdict in this view (kept, or a ray within
the view's budget) */
static boolean th_blocked(struct th_slot *slot, float const *sphere, long triangles, long unit)
{
	real_point3d const *eye = &render.camera.position;
	struct collision_result collision;
	real_vector3d vector;
	real_point3d centre;

#if defined(HALO_DC_TRANSPARENT_HIDDEN_PORTAL)
	/* (--transparent-hidden-portal: the portal stage alone, no rays) */
	(void)eye;
	(void)collision;
	(void)vector;
	(void)centre;
	(void)sphere;
	slot->verdict = _th_seen;
	(void)unit;
	return FALSE;
#elif defined(HALO_DC_TRANSPARENT_HIDDEN_AB)
	/* (the A/B's portal window: the blocker stage off) */
	if (!DC_AB2(DC_AB2_TRANSPARENT_HIDDEN_BLOCKERS))
	{
		slot->verdict = _th_seen;
		return FALSE;
	}
#endif
#ifdef DC_GLASS_PANES_RAYS_BUILT
	/* (phase GW) a glass unit by its pieces: no small-piece rule (a glass group costs far more than a ray) */
	if (DC_GLASS_PANES_RAYS && th.pane[unit] >= 0)
		return th_pane_blocked(slot, &th.panes[th.pane[unit]],
			&th.pane_views[(render.local_player_index & (TH_VIEWS - 1)) * th.pane_count + th.pane[unit]]);
#else
	(void)unit;
#endif
	if (slot->blocker != NONE && th_hides(slot->blocker, eye, sphere, FALSE))
	{
		slot->verdict = _th_hidden;
		return TRUE;
	}
	/* (seen lately: drawn without a ray) */
	if (slot->verdict == _th_seen && th.frame - slot->last_ray < TH_RAY_INTERVAL)
		return FALSE;
#if HALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST > 0
	/* (phase N69: a unit of fewer triangles than this casts no ray of its own: a ray costs more than drawing a
	few triangles the depth test hides; a blocker it kept is still tried, above. The same pixels) */
	if (triangles < HALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST
#ifdef HALO_DC_TRANSPARENT_HIDDEN_BLOCKER_LEAST_AB
		&& DC_AB4(DC_AB4_TH_BLOCKER_LEAST)
#endif
		)
	{
		th.rays_small++;
		slot->verdict = _th_seen;
		slot->blocker = NONE;
		return FALSE;
	}
#else
	(void)triangles;
#endif
	if (!th_ray_take())
	{
		slot->verdict = _th_seen;
		slot->blocker = NONE;
		return FALSE;
	}
	slot->last_ray = th.frame;
	centre.x = sphere[0];
	centre.y = sphere[1];
	centre.z = sphere[2];
	vector.i = centre.x - eye->x;
	vector.j = centre.y - eye->y;
	vector.k = centre.z - eye->z;
	if (collision_test_vector(th_ray_flags, eye, &vector, NONE, &collision) &&
		collision.type == _collision_result_structure)
	{
		th.rays_hit++;
#ifdef HALO_DC_TRANSPARENT_HIDDEN_COUNT
		if (!th_hides(collision.surface_index, eye, sphere, TRUE))
			th.ray_outside++;
#endif
		if (th_hides(collision.surface_index, eye, sphere, TRUE))
		{
			slot->blocker = collision.surface_index;
			slot->verdict = _th_hidden;
			return TRUE;
		}
	}
#ifdef HALO_DC_TRANSPARENT_HIDDEN_COUNT
	else
		th.ray_none++;
#endif
	slot->blocker = NONE;
	slot->verdict = _th_seen;
	return FALSE;
}

long dc_transparent_hidden(long first, long count, unsigned char *hidden)
{
	struct th_range const *range = NULL;
	struct th_slot *slots;
	unsigned long key, stamp, start = (unsigned long)dc_bench_now();
	long k, met = 0, hidden_count = 0, low, high, surface, view = render.local_player_index;

	if (th.bsp != global_structure_bsp_get() && !th_make())
		return 0;
	if (th.failed || !th.range_count || count <= 0 || count > DC_TRANSPARENT_HIDDEN_DRAW || first < 0 ||
		first + count > render.environment_surface_count || view < 0 || view >= TH_VIEWS_NOW)
		return 0;
	/* (the draw: one material's chunk of the view's visible surfaces) */
	surface = render.environment_surface_indices[first];
	low = 0;
	high = th.range_count;
	while (low < high)
	{
		long middle = (low + high) / 2;

		if (surface < th.ranges[middle].first)
			high = middle;
		else if (surface >= th.ranges[middle].first + th.ranges[middle].count)
			low = middle + 1;
		else
		{
			range = &th.ranges[middle];
			break;
		}
	}
	if (!range)
		return 0;
	if (render.frame_index != th.frame)
	{
#ifndef HALO_DC_TRANSPARENT_HIDDEN_NO_GATE
		th_gate_frame(render.frame_index);
#endif
		th.frame = render.frame_index;
		if (++th.frames % 120 == 0)
		{
			printf("halo: transparent hidden: a frame: %.1f unit-views, %.1f triangles; portal %.1f units %.1f "
				"triangles; blocker %.1f units %.1f triangles; rays %.1f (%.1f hit, %.1f refused, %.1f small); %.2f ms; "
				"of an unrendered cluster %.1f triangles, of none %.1f (shared by two: drawn)\n",
				th.unit_views / 120.f, th.triangles / 120.f, th.portal_units / 120.f, th.portal_triangles / 120.f,
				th.blocker_units / 120.f, th.blocker_triangles / 120.f, th.rays_cast / 120.f, th.rays_hit / 120.f,
				th.rays_refused / 120.f, th.rays_small / 120.f, (float)th.ticks / 120.f / 1000.f,
				th.unrendered_triangles / 120.f,
				th.clusterless_triangles / 120.f);
			th.unrendered_triangles = th.clusterless_triangles = 0;
#ifdef DC_GLASS_PANES_RAYS_BUILT
			if (th.pane_count)
			{
				printf("halo: glass panes: a frame: %.1f pane-views judged by pieces, %.1f hidden, %.1f rays, %.1f "
					"pieces held by a kept polygon\n", th.pane_views_judged / 120.f, th.pane_hidden / 120.f,
					th.pane_rays / 120.f, th.pane_pieces_kept / 120.f);
				th.pane_views_judged = th.pane_hidden = th.pane_rays = th.pane_pieces_kept = 0;
			}
#endif
#if defined(HALO_DC_CAMPAIGN_TH_TABLES) && defined(HALO_DC_PROBE_CM4T_CHECK)
			printf("halo: cm4t: verdicts: %lu unit verdicts compared so far, %lu differ\n", th_probe.units_compared,
				th_probe.differ);
#endif
#line 1456
			th.unit_views = th.triangles = th.portal_units = th.portal_triangles = th.blocker_units =
				th.blocker_triangles = th.rays_cast = th.rays_hit = th.rays_refused = th.rays_small = th.ticks = 0;
#ifdef HALO_DC_TRANSPARENT_HIDDEN_COUNT
			printf("halo: transparent hidden: by radius <0.5 <1 <2 <5 >=5, triangles drawn %lu %lu %lu %lu %lu, hidden "
				"%lu %lu %lu %lu %lu; rays: no structure %lu, no usable polygon %lu, not in its shadow %lu\n",
				th.drawn_triangles[0], th.drawn_triangles[1], th.drawn_triangles[2], th.drawn_triangles[3],
				th.drawn_triangles[4], th.hidden_triangles[0], th.hidden_triangles[1], th.hidden_triangles[2],
				th.hidden_triangles[3], th.hidden_triangles[4], th.ray_none, th.ray_unusable, th.ray_outside);
			memset(th.drawn_triangles, 0, sizeof(th.drawn_triangles));
			memset(th.hidden_triangles, 0, sizeof(th.hidden_triangles));
			th.ray_none = th.ray_unusable = th.ray_outside = 0;
#endif
#ifdef HALO_DC_TRANSPARENT_HIDDEN_WALLS
			printf("halo: transparent hidden walls: a frame: %.1f wall tests, %.1f outer edges tried; %lu planes "
				"turned so far\n", th_walls.tests / 120.f, th_walls.edge_tests / 120.f, th_walls.flipped);
			th_walls.tests = th_walls.edge_tests = 0;
#endif
		}
	}
	key = ((unsigned long)th.frame << 3) | (unsigned long)(view & 7);
	if (th.rendered_key != key)
	{
		short rendered_index;

		th.rendered_key = key;
		memset(th.rendered, 0xff, sizeof(th.rendered));
		for (rendered_index = 0; rendered_index < render.rendered_cluster_count; rendered_index++)
		{
			short cluster_index = render.rendered_clusters[rendered_index].cluster_index;

			if (cluster_index >= 0 && cluster_index < TH_CLUSTERS)
				th.rendered[cluster_index] = rendered_index;
		}
	}
	stamp = ++th.draw_stamp;
	slots = &th.slots[view * th.units];
	/* the units met, and the portal stage: beside every rendered cluster's frustum its triangles came from */
	for (k = 0; k < count; k++)
	{
		long s = render.environment_surface_indices[first + k] - range->first, unit;
		short cluster;
		boolean beside = FALSE;

		if (s < 0 || s >= range->count)
			return 0;
		unit = th.unit[range->offset + s];
		cluster = th.cluster[range->offset + s];
		if (th.met[unit] != stamp)
		{
			th.met[unit] = stamp;
			th.beside[unit] = 1;
			th.met_list[met++] = (short)unit;
		}
		if (!th.beside[unit])
			continue;
		if (cluster == -1)
			th.clusterless_triangles++;
		else if (th.rendered[cluster] < 0)
			th.unrendered_triangles++;
		if (cluster >= 0 && th.rendered[cluster] >= 0)
		{
			struct render_frustum const *frustum = &render.rendered_clusters[th.rendered[cluster]].frustum;
			float const *sphere = th.sphere[unit];
			short plane_index;

			for (plane_index = 0; plane_index < 4 && !beside; plane_index++)
			{
				real_plane3d const *plane = &frustum->world_planes[plane_index];

				beside = plane->n.i * sphere[0] + plane->n.j * sphere[1] + plane->n.k * sphere[2] - plane->d >
					sphere[3];
			}
		}
		th.beside[unit] = beside ? 1 : 0;
	}
#if defined(HALO_DC_CAMPAIGN_TH_TABLES) && defined(HALO_DC_PROBE_CM4T_CHECK)
	th_probe_verdicts(range, first, count, met);
#endif
#line 1531
	/* each unit's verdict: 1 portal, 2 blocker, 0 drawn (in beside) */
	for (k = 0; k < met; k++)
	{
		short unit = th.met_list[k];

		th.unit_views++;
		if (th.beside[unit])
		{
			th.portal_units++;
			continue;
		}
		if (th_blocked(&slots[unit], th.sphere[unit], th.tris[unit], unit))
		{
			th.beside[unit] = 2;
			th.blocker_units++;
		}
	}
	for (k = 0; k < count; k++)
	{
		unsigned char verdict = th.beside[th.unit[range->offset + render.environment_surface_indices[first + k] -
			range->first]];

		th.triangles++;
#ifdef HALO_DC_TRANSPARENT_HIDDEN_COUNT
		{
			float radius = th.sphere[th.unit[range->offset + render.environment_surface_indices[first + k] -
				range->first]][3];
			int bucket = radius < 0.5f ? 0 : radius < 1.0f ? 1 : radius < 2.0f ? 2 : radius < 5.0f ? 3 : 4;

			if (verdict)
				th.hidden_triangles[bucket]++;
			else
				th.drawn_triangles[bucket]++;
		}
#endif
		th.portal_triangles += verdict == 1;
		th.blocker_triangles += verdict == 2;
		hidden[k] = verdict != 0;
		hidden_count += verdict != 0;
	}
#ifndef HALO_DC_TRANSPARENT_HIDDEN_NO_GATE
	th_gate[view].triangles += (unsigned long)count;
	th_gate[view].hidden += (unsigned long)hidden_count;
	th_gate[view].cluster = render.cluster_index;
#endif
	th.ticks += (unsigned long)dc_bench_now() - start;
	return hidden_count;
}
