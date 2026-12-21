/*
DC_VISIBILITY.C

Phase N24 (an internal note, N21's K6): the
structure's portal walk as a kernel, behind build.py --visibility-kernel.

structure_visibility_traverse_cluster read each portal through the tags on
every path to it, made its hull through the clip's copies and a 3 KB stack
of points, and recursed with a region a level: under N19's model about 5 ms
of preparation at 4 views, most of it calls, lookups and copies rather than
arithmetic. Here, made once a bsp at its first view:
- each portal's plane, its points and its clusters in one flat array;
- each cluster's portals as links (the neighbour's word and bit in the
  bit vectors, the portal and its direction), the links the C would skip
  (no portal, no neighbour) left out;
and each view walks them without recursion, testing a link with one word
(a cluster on the path or not in the camera's pvs), and making a portal's
hull once a view: its points through the view's matrix, projected and
bounded in the winding's order. A portal with a point behind the screen
plane (the clip would cut it) goes to the C's hull (portal_hull_from_portal),
as does one of more points than the kernel holds.

Every number is made by the C's operations in the C's order (the game's
units are -ffp-contract=off, without -ffast-math): the same bits on Flycast
and on the console, so the walk reaches the same clusters, in the same order,
with the same clip bounds. --visibility-kernel-check runs both and compares
them on every view (structure_visibility.c, dc_visibility_check_*).
*/

#include "cseries.h"
#include "ai/ai_debug.h"
#include "math/real_math.h"
#include "physics/bsp3d.h"
#include "physics/collision_bsp.h"
#include "physics/collision_bsp_definitions.h"
#include "physics/collisions.h"
#include "render/render.h"
#include "render/render_cameras_internal.h"
#include "scenario/scenario.h"
#include "structures/structure_bsp_definitions.h"
#include "structures/structure_visibility.h"
#include "structures/structures.h"
#include "tag_files/tag_groups.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_DC_CAMPAIGN_SKY_VIEWS
#include "game/players.h" /* port: (phase CM4-V: local_player_count, for the sky slots' views) */
#endif
#line 51
#include "dc_bench.h"
#include "dc_visibility.h"
#ifdef HALO_DC_HV_CLUSTERS
#include "dc_hv.h"
#endif

#ifdef DC_VISIBILITY_KERNEL_BUILT

enum
{
	/* (structure_visibility.c's) */
	_portal_hull_from_portal_succeeded = 0,
	_portal_hull_from_portal_discarded,
	_portal_hull_from_portal_degenerate,
	MAXIMUM_PORTAL_HULL_VERTICES = 256,

	/* the most points a portal's hull is made of here; more go to the C */
	MAXIMUM_KERNEL_PORTAL_VERTICES = 64,

	/* a portal's hull this view (states) */
	_state_unknown = 0,
	_state_degenerate,
	_state_discarded,
	_state_succeeded, /* (beyond the far plane or not, not yet known) */
	_state_within,
	_state_beyond,

	/* a portal record's flags */
	_portal_discarded_bit = 0, /* no plane: discarded, as portal_hull_from_portal says */
	_portal_c_only_bit,        /* too many points (or too few for a hull array): the C's */
};

/* (structure_visibility.c's tag layouts, which it keeps private) */
struct dc_visibility_tag_cluster
{
	short sky_index;
	short fog_designator;
	short background_sound_palette_index;
	short sound_environment_palette_index;
	short weather_palette_index;
	short transition_structure_bsp_index;
	short first_runtime_decal_index;
	word runtime_decal_count;
	long unused[6];
	struct tag_block predicted_resources;
	struct tag_block subclusters;
	word first_lens_flare_marker_index;
	word lens_flare_marker_count;
	struct tag_block surface_indices;
	struct tag_block mirrors;
	struct tag_block portal_indices;
};

struct dc_visibility_tag_portal
{
	short cluster_indices[2];
	long plane_index;
	real_point3d centroid;
	real bounding_radius;
	unsigned long flags;
	long unused[6];
	struct tag_block vertices;
};

typedef char dc_visibility_tag_cluster_size_assert[sizeof(struct dc_visibility_tag_cluster) == 0x68 ? 1 : -1];
typedef char dc_visibility_tag_portal_size_assert[sizeof(struct dc_visibility_tag_portal) == 0x40 ? 1 : -1];

/* a portal as the walk reads it (32 bytes) */
struct dc_visibility_portal
{
	real_plane3d plane;
	long first_vertex;
	short vertex_count;
	short flags;
	short cluster_indices[2];
	long pad;
};

/* a cluster's portal: its neighbour as a word and a bit of the clusters'
bit vectors, and the portal and direction (portal * 2 + direction) */
struct dc_visibility_link
{
	unsigned short word;
	unsigned short portal_direction;
	unsigned long bit;
};

/* a cluster on the walk's path: the region it was reached with, as the C
passes it down (a rectangle's four vertices (x0, y0) (x1, y0) (x1, y1)
(x0, y1), held as x0 x1 y0 y1), its bounds as the C's MIN and MAX make
them, and where its portals' loop stands */
struct dc_visibility_frame
{
	struct dc_visibility_link const *link;
	struct dc_visibility_link const *end;
	short cluster_index;
	short blocked; /* (the cluster's blocked bit before it was entered) */
	real vertices[4];
	real bounds[4];
};

static struct
{
	struct structure_bsp const *structure;
	void const *clusters;
	void const *portals_address;
	long cluster_count;
	long portal_count;
	struct dc_visibility_portal *portals;
	real_point3d *vertices;
	struct dc_visibility_link *links;
	long *cluster_links; /* a cluster's first link (one more: the last's end) */
	unsigned char *states; /* a portal and direction's hull this view */
	real *bounds; /* its screen bounds, x0 x1 y0 y1, when made */
	boolean failed;
} records;

/* a cluster on the walk's path, or not in the camera's cluster's pvs */
static unsigned long blocked[MAXIMUM_CLUSTERS_PER_STRUCTURE / LONG_BITS];
static short rendered_cluster_indices[MAXIMUM_CLUSTERS_PER_STRUCTURE];
static struct dc_visibility_frame frames[MAXIMUM_RENDERED_CLUSTERS + 1];

/* (structure_visibility.c's) */
static const real_plane3d screen_plane =
{
	{ 0.0f, 0.0f, -1.0f },
	0.01f,
};

#ifdef DC_PORTAL_HULLS_BUILT
/* phase VH: what dc_vh_scan (dc_visibility_sh4.S) reads, made once a walk; its offsets are the assembly's */
struct dc_vh_context
{
	unsigned long const *blocked;                /* +0 */
	unsigned char *states;                       /* +4 */
	real *bounds;                                /* +8 */
	struct dc_visibility_portal const *portals;  /* +12 */
	real_point3d const *vertices;                /* +16 */
	long sky_model;                              /* +20 */
	real camera_position[3];                     /* +24 */
	real camera_forward[3];                      /* +36 */
	real z_far;                                  /* +48 */
	real matrix[12];                             /* +52: up.k up.i up.j left.k left.i left.j forward.k forward.i
	                                                forward.j position.z position.x position.y */
	real screen_d;                               /* +100: the screen plane's d */
	real screen_epsilon;                         /* +104: the clip's -0.0001 */
	real degenerate;                             /* +108: a facing under 0.1 */
	real empty;                                  /* +112: a region's 0.0001 */
	real infinity;                               /* +116 */
	/* phase BW (step 4b): a cluster's clip rectangle when it is rendered (NULL in the path walk: the table itself) */
	real_rectangle2d **bw_clip;                  /* +120 */
	unsigned char *bw_queued;                    /* +124 */
	short *bw_stack;                             /* +128 */
	long *bw_depth;                              /* +132 */
};

typedef char dc_vh_context_size_assert[sizeof(struct dc_vh_context) == 136 ? 1 : -1];
typedef char dc_vh_bw_offset_assert[offsetof(struct dc_vh_context, bw_clip) == 120 ? 1 : -1];
typedef char dc_vh_rectangle_assert[offsetof(real_rectangle2d, x1) == 4 && offsetof(real_rectangle2d, y0) == 8 &&
	offsetof(real_rectangle2d, y1) == 12 ? 1 : -1];
typedef char dc_vh_matrix_offset_assert[offsetof(struct dc_vh_context, matrix) == 52 ? 1 : -1];
typedef char dc_vh_frame_size_assert[sizeof(struct dc_visibility_frame) == 44 ? 1 : -1];
typedef char dc_vh_frame_vertices_assert[offsetof(struct dc_visibility_frame, vertices) == 12 &&
	offsetof(struct dc_visibility_frame, bounds) == 28 && offsetof(struct dc_visibility_frame, cluster_index) == 8 ? 1 : -1];
typedef char dc_vh_link_size_assert[sizeof(struct dc_visibility_link) == 8 &&
	offsetof(struct dc_visibility_link, portal_direction) == 2 ? 1 : -1];
typedef char dc_vh_portal_size_assert[sizeof(struct dc_visibility_portal) == 32 &&
	offsetof(struct dc_visibility_portal, first_vertex) == 16 && offsetof(struct dc_visibility_portal, vertex_count) == 20 &&
	offsetof(struct dc_visibility_portal, flags) == 22 && offsetof(struct dc_visibility_portal, cluster_indices) == 24 ?
	1 : -1];

/* 0: the frame's links are done; 1: frame + 1 is filled and entered (in phase BW: a cluster not yet rendered); 2: the
link at frame->link needs the C's state */
long dc_vh_scan(struct dc_visibility_frame *frame, struct dc_vh_context const *context);

static struct dc_vh_context vh;
#endif

#ifdef DC_VISIBILITY_PRUNE_BUILT
/* phase VP: the regions (x0 x1 y0 y1) a rendered cluster was entered with this walk, the first four */
enum
{
	VP_REGIONS = 4,
};

static real vp_regions[MAXIMUM_RENDERED_CLUSTERS][VP_REGIONS][4];
static unsigned char vp_counts[MAXIMUM_RENDERED_CLUSTERS];
#endif

#ifdef DC_BOUNDS_WALK_BUILT
/* phase BW: the clusters waiting to be scanned (each at most once at a time), and which are; a rendered cluster's clip
rectangle (NULL before it is rendered: the kernel's test), cleared at the walk's end */
static short bw_stack[MAXIMUM_CLUSTERS_PER_STRUCTURE];
static unsigned char bw_queued[MAXIMUM_CLUSTERS_PER_STRUCTURE];
static real_rectangle2d *bw_clip[MAXIMUM_CLUSTERS_PER_STRUCTURE];
static long bw_depth;
#endif

#ifdef HALO_DC_BOUNDS_WALK_CHECK
static struct
{
	unsigned long walks, differ, missed, short_bounds, fell_back, entries_paths, entries_bounds, clusters_paths,
		clusters_added;
	double area_paths, area_bounds;
} bw_check;
#define BW_COUNT(field, amount) ((void)(bw_check.field += (amount)))
#else
#define BW_COUNT(field, amount) ((void)0)
#endif

#ifdef HALO_DC_VISIBILITY_CHECK
static struct
{
	unsigned long views, kernel_walks, links, hulls, hulls_c, differ, surface_views, surfaces_differ, entered, pruned;
} check;
#define CHECK_COUNT(field, amount) ((void)(check.field += (amount)))
#else
#define CHECK_COUNT(field, amount) ((void)0)
#endif

/* ---------- the records */

#ifdef HALO_DC_CAMPAIGN_PORTAL_INPLACE
/* port: (phase CM4-V's C4, D-CM4V, --campaign-portal-inplace; the campaign program only) a portal's points are read
from the tag where they lie, not from a copy of them: its record's first_vertex is their address (32 bits on the SH-4;
the kernel adds no base to it), and records.vertices is not made (12 bytes a point: 22 KB at b30's 1,855 points) */
typedef char dc_visibility_inplace_pointer_assert[sizeof(long) == sizeof(void *) ? 1 : -1];
#define RECORD_POINTS(record) ((real_point3d const *)(unsigned long)(record)->first_vertex)
#define RECORDS_VERTICES_MISSING 0
#define RECORDS_POINT_BYTES 0
#else
#define RECORD_POINTS(record) (&records.vertices[(record)->first_vertex])
#define RECORDS_VERTICES_MISSING !records.vertices
#define RECORDS_POINT_BYTES (vertex_total + 1) * sizeof(real_point3d)
#endif
#line 273
static void records_free(void)
{
	/* (the game's free stops on NULL: debug_memory.c) */
	if (records.portals)
		free(records.portals);
	if (records.vertices)
		free(records.vertices);
	if (records.links)
		free(records.links);
	if (records.cluster_links)
		free(records.cluster_links);
	if (records.states)
		free(records.states);
	if (records.bounds)
		free(records.bounds);
	memset(&records, 0, sizeof(records));
}

static boolean records_build(struct structure_bsp const *structure)
{
	struct collision_bsp const *bsp;
	long cluster_index, portal_index, vertex_total = 0, link_total = 0, link = 0, vertex = 0;

	if (records.structure == structure && records.clusters == structure->clusters.address &&
		records.portals_address == structure->cluster_portals.address &&
		records.cluster_count == structure->clusters.count && records.portal_count == structure->cluster_portals.count)
	{
		return !records.failed;
	}
	records_free();
	records.structure = structure;
	records.clusters = structure->clusters.address;
	records.portals_address = structure->cluster_portals.address;
	records.cluster_count = structure->clusters.count;
	records.portal_count = structure->cluster_portals.count;
	bsp = TAG_BLOCK_GET_ELEMENT(&structure->collision_bsp, 0, struct collision_bsp);

	for (portal_index = 0; portal_index < structure->cluster_portals.count; portal_index++)
	{
		struct dc_visibility_tag_portal const *portal = TAG_BLOCK_GET_ELEMENT(&structure->cluster_portals,
			portal_index, struct dc_visibility_tag_portal);
		short count = (short)portal->vertices.count;

		if (count > 0 && count <= MAXIMUM_KERNEL_PORTAL_VERTICES)
			vertex_total += count;
	}
	for (cluster_index = 0; cluster_index < structure->clusters.count; cluster_index++)
	{
		link_total += TAG_BLOCK_GET_ELEMENT(&structure->clusters, cluster_index,
			struct dc_visibility_tag_cluster)->portal_indices.count;
	}
	records.portals = malloc((structure->cluster_portals.count + 1) * sizeof(struct dc_visibility_portal));
#ifdef HALO_DC_CAMPAIGN_PORTAL_INPLACE
	records.vertices = NULL;
#else
#line 325
	records.vertices = malloc((vertex_total + 1) * sizeof(real_point3d));
#endif
#line 326
	records.links = malloc((link_total + 1) * sizeof(struct dc_visibility_link));
	records.cluster_links = malloc((structure->clusters.count + 1) * sizeof(long));
	records.states = malloc(2 * structure->cluster_portals.count + 1);
	records.bounds = malloc((2 * structure->cluster_portals.count + 1) * 4 * sizeof(real));
	if (!records.portals || RECORDS_VERTICES_MISSING || !records.links || !records.cluster_links || !records.states ||
		!records.bounds || structure->cluster_portals.count > 32767)
	{
		records_free();
		records.structure = structure;
		records.clusters = structure->clusters.address;
		records.portals_address = structure->cluster_portals.address;
		records.cluster_count = structure->clusters.count;
		records.portal_count = structure->cluster_portals.count;
		records.failed = TRUE;
		printf("halo: visibility kernel: no room for %ld portals' records: the C walks\n",
			structure->cluster_portals.count);
		return FALSE;
	}

	for (portal_index = 0; portal_index < structure->cluster_portals.count; portal_index++)
	{
		struct dc_visibility_tag_portal const *portal = TAG_BLOCK_GET_ELEMENT(&structure->cluster_portals,
			portal_index, struct dc_visibility_tag_portal);
		struct dc_visibility_portal *record = &records.portals[portal_index];
		short count = (short)portal->vertices.count;

		memset(record, 0, sizeof(*record));
		record->cluster_indices[0] = portal->cluster_indices[0];
		record->cluster_indices[1] = portal->cluster_indices[1];
		record->vertex_count = count;
#ifdef HALO_DC_CAMPAIGN_PORTAL_INPLACE
		record->first_vertex = 0;
#else
#line 356
		record->first_vertex = vertex;
#endif
#line 357
		/* (portal_hull_from_portal's and portal_hull_from_points' tests) */
		if (portal->plane_index < 0 || portal->plane_index >= bsp->bsp3d.planes.count)
		{
			record->flags |= FLAG(_portal_discarded_bit);
		}
		else
		{
			record->plane = *TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, portal->plane_index, real_plane3d);
			if (count <= 0 || count > MAXIMUM_KERNEL_PORTAL_VERTICES)
			{
				/* (no points, or more than the kernel holds; past
				MAXIMUM_PORTAL_HULL_VERTICES the C also warns) */
				record->flags |= FLAG(_portal_c_only_bit);
			}
			else
			{
#ifdef HALO_DC_CAMPAIGN_PORTAL_INPLACE
				record->first_vertex = (long)(unsigned long)portal->vertices.address;
#else
#line 373
				memcpy(&records.vertices[vertex], portal->vertices.address, count * sizeof(real_point3d));
#endif
#line 374
				vertex += count;
			}
		}
	}

	for (cluster_index = 0; cluster_index < structure->clusters.count; cluster_index++)
	{
		struct dc_visibility_tag_cluster const *cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters, cluster_index,
			struct dc_visibility_tag_cluster);
		long list_index;

		records.cluster_links[cluster_index] = link;
		/* (structure_visibility_traverse_cluster's loop and its skips) */
		for (list_index = 0; (short)list_index < cluster->portal_indices.count; list_index++)
		{
			short portal_index = *TAG_BLOCK_GET_ELEMENT(&cluster->portal_indices, (short)list_index, short);
			struct dc_visibility_tag_portal const *portal;
			boolean direction;
			short neighbor_cluster_index;

			if (portal_index < 0 || portal_index >= structure->cluster_portals.count)
				continue;
			portal = TAG_BLOCK_GET_ELEMENT(&structure->cluster_portals, portal_index, struct dc_visibility_tag_portal);
			direction = portal->cluster_indices[0] == cluster_index;
			neighbor_cluster_index = portal->cluster_indices[direction];
			if (neighbor_cluster_index < 0 || neighbor_cluster_index >= structure->clusters.count)
				continue;
			records.links[link].word = (unsigned short)(neighbor_cluster_index >> LONG_BITS_BITS);
			records.links[link].portal_direction = (unsigned short)(portal_index * 2 + direction);
			records.links[link].bit = (unsigned long)FLAG(neighbor_cluster_index & (LONG_BITS - 1));
			link++;
		}
	}
	records.cluster_links[structure->clusters.count] = link;
	printf("halo: visibility kernel: %ld portals, %ld points, %ld links (%ld KB)\n",
		structure->cluster_portals.count, vertex, link,
		(long)(((structure->cluster_portals.count + 1) * (sizeof(struct dc_visibility_portal) + 2 + 8 * sizeof(real)) +
			RECORDS_POINT_BYTES + (link_total + 1) * sizeof(struct dc_visibility_link) +
			(structure->clusters.count + 1) * sizeof(long)) / 1024));
	return TRUE;
}

#ifdef HALO_DC_PROBE_CM3_BUILD_TIMES
/* port: (phase CM3, measurement only) a per-BSP block's build timed at its first use, for the campaign's load points */
static boolean records_build_cm3_timed(struct structure_bsp const *structure)
{
	extern unsigned long long dc_bench_now(void);
	unsigned long long cm3_start = dc_bench_now();
	boolean cm3_result = records_build(structure);
	unsigned long cm3_us = (unsigned long)(dc_bench_now() - cm3_start);

	if (cm3_us >= 200)
		printf("halo: cm3: records_build %lu us\n", cm3_us);
	return cm3_result;
}
#define records_build records_build_cm3_timed
#endif

/* ---------- a portal's hull */

/* portal_bounds_get's result and bounds for a portal and direction this
view (the camera not mirrored: its winding is the direction's) */
static short portal_hull_make(
	long portal_direction,
	real_matrix4x3 const *world_to_view)
{
	struct dc_visibility_portal const *portal = &records.portals[portal_direction >> 1];
	boolean direction = (boolean)(portal_direction & 1);
	short winding = direction ? -1 : 1;
	real *bounds = &records.bounds[portal_direction * 4];
	real facing;
	short count, index, step;

	CHECK_COUNT(hulls, 1);
	if (TEST_FLAG(portal->flags, _portal_discarded_bit))
		return _state_discarded;
	if (TEST_FLAG(portal->flags, _portal_c_only_bit))
		goto made_by_the_c;

	/* (portal_hull_from_points) */
	facing = plane3d_distance_to_point(&portal->plane, &render.camera.position) * winding;
	if (fabs(facing) < 0.1f)
		return _state_degenerate;
	if (!(facing > 0.0f))
		return _state_discarded;
	count = portal->vertex_count;
	if (count < NUMBER_OF_VERTICES_PER_TRIANGLE)
		return _state_discarded;

	/* its points through the view's matrix (matrix4x3_transform_point),
	each on the eye's side of the screen plane by more than the clip's
	epsilon, so that convex_polygon3d_clip_to_plane returns them as they
	are; projected (-1/z) and bounded in the winding's order, as the hull's
	vertices are and portal_bounds_get bounds them */
	index = winding == 1 ? 0 : count - 1;
	step = winding;
	for (; index >= 0 && index < count; index += step)
	{
		real_point3d const *point = &RECORD_POINTS(portal)[index];
		real x = point->x;
		real y = point->y;
		real z = point->z;
		real_point3d viewer;
		real ooz, screen_x, screen_y;

		if (world_to_view->scale != 1.f)
		{
			x *= world_to_view->scale;
			y *= world_to_view->scale;
			z *= world_to_view->scale;
		}
		viewer.x = world_to_view->up.i*z + world_to_view->left.i*y + world_to_view->forward.i*x + world_to_view->position.x;
		viewer.y = world_to_view->up.j*z + world_to_view->left.j*y + world_to_view->forward.j*x + world_to_view->position.y;
		viewer.z = world_to_view->up.k*z + world_to_view->left.k*y + world_to_view->forward.k*x + world_to_view->position.z;
		if (plane3d_distance_to_point(&screen_plane, &viewer) < -0.0001f)
			goto made_by_the_c;

		ooz = -1.0f / viewer.z;
		screen_x = viewer.x * ooz;
		screen_y = viewer.y * ooz;
		if (index == (winding == 1 ? 0 : count - 1))
		{
			bounds[0] = bounds[1] = screen_x;
			bounds[2] = bounds[3] = screen_y;
		}
		else
		{
			bounds[0] = MIN(bounds[0], screen_x);
			bounds[1] = MAX(bounds[1], screen_x);
			bounds[2] = MIN(bounds[2], screen_y);
			bounds[3] = MAX(bounds[3], screen_y);
		}
	}
	return _state_succeeded;

made_by_the_c:
	CHECK_COUNT(hulls_c, 1);
	switch (structure_visibility_portal_bounds((short)(portal_direction >> 1), direction, bounds))
	{
	case _portal_hull_from_portal_succeeded:
		return _state_succeeded;
	case _portal_hull_from_portal_degenerate:
		return _state_degenerate;
	default:
		return _state_discarded;
	}
}

/* points_within_distance(its points, render.camera.z_far) */
static short portal_within(long portal_direction)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	struct dc_visibility_portal const *portal = &records.portals[portal_direction >> 1];
	real_point3d const *points;
	short count, index;

	if (TEST_FLAG(portal->flags, _portal_c_only_bit))
	{
		/* (its points are the tag's) */
		struct dc_visibility_tag_portal const *tag = TAG_BLOCK_GET_ELEMENT(&structure->cluster_portals,
			portal_direction >> 1, struct dc_visibility_tag_portal);

		points = (real_point3d const *)tag->vertices.address;
		count = (short)tag->vertices.count;
	}
	else
	{
		points = RECORD_POINTS(portal);
		count = portal->vertex_count;
	}
	for (index = 0; index < count; index++)
	{
		real_vector3d camera_to_point;

		vector_from_points3d(&render.camera.position, &points[index], &camera_to_point);
		if (dot_product3d(&render.camera.forward, &camera_to_point) <= render.camera.z_far)
			return _state_within;
	}
	return _state_beyond;
}

/* ---------- the walk */

/* a region's bounds as portal_region_intersect makes them from its four
vertices */
static void frame_bounds(struct dc_visibility_frame *frame)
{
	real const *v = frame->vertices;
	real x0 = v[0], x1 = x0, y0 = v[2], y1 = y0;

	/* (vertices 1, 2 and 3: (x1, y0), (x1, y1), (x0, y1)) */
	x0 = MIN(x0, v[1]);
	x1 = MAX(x1, v[1]);
	y0 = MIN(y0, v[2]);
	y1 = MAX(y1, v[2]);
	x0 = MIN(x0, v[1]);
	x1 = MAX(x1, v[1]);
	y0 = MIN(y0, v[3]);
	y1 = MAX(y1, v[3]);
	x0 = MIN(x0, v[0]);
	x1 = MAX(x1, v[0]);
	y0 = MIN(y0, v[3]);
	y1 = MAX(y1, v[3]);
	frame->bounds[0] = x0;
	frame->bounds[1] = x1;
	frame->bounds[2] = y0;
	frame->bounds[3] = y1;
}

/* grow_clipping_rectangle_by_portal_hull with the region's four vertices */
static void grow_by_region(real_rectangle2d *rectangle, real const *v)
{
	static const unsigned char xs[4] = { 0, 1, 1, 0 }, ys[4] = { 2, 2, 3, 3 };
	short index;

	for (index = 0; index < 4; index++)
	{
		real x = v[xs[index]], y = v[ys[index]];

		if (rectangle->x0 > x)
			rectangle->x0 = x;
		if (rectangle->x1 < x)
			rectangle->x1 = x;
		if (rectangle->y0 > y)
			rectangle->y0 = y;
		if (rectangle->y1 < y)
			rectangle->y1 = y;
	}
}

/* structure_visibility_traverse_cluster's work on reaching a cluster,
before its portals; FALSE: the C's walk is needed */
static boolean frame_enter(struct dc_visibility_frame *frame)
{
	short cluster_index = frame->cluster_index;
	unsigned long *word = &blocked[cluster_index >> LONG_BITS_BITS];
	unsigned long bit = (unsigned long)FLAG(cluster_index & (LONG_BITS - 1));
	struct rendered_cluster *rendered_cluster;
	real_argb_color const *color;

	if (!BIT_VECTOR_TEST_FLAG(render.visible_cluster_flags, cluster_index))
	{
		/* (more than render holds: the C's walk, which warns) */
		if (render.rendered_cluster_count >= MAXIMUM_RENDERED_CLUSTERS)
			return FALSE;
		rendered_cluster_indices[cluster_index] = render.rendered_cluster_count++;
		rendered_cluster = &render.rendered_clusters[rendered_cluster_indices[cluster_index]];
		rendered_cluster->cluster_index = cluster_index;
		rendered_cluster->clip_bounds = *global_null_rectangle2d;
		BIT_VECTOR_SET_FLAG(render.visible_cluster_flags, cluster_index, TRUE);
	}
	else
	{
		rendered_cluster = &render.rendered_clusters[rendered_cluster_indices[cluster_index]];
	}
	frame->blocked = (*word & bit) != 0;
	*word |= bit;
	grow_by_region(&rendered_cluster->clip_bounds, frame->vertices);
	frame_bounds(frame);
	if (ai_debug_highlight_cluster(cluster_index, &color))
		return FALSE;
	frame->link = &records.links[records.cluster_links[cluster_index]];
	frame->end = &records.links[records.cluster_links[cluster_index + 1]];
	return TRUE;
}

#ifdef DC_VISIBILITY_PRUNE_BUILT
/* phase VP: TRUE when next's region lies inside one its cluster was already entered with this walk. Exact: a region
only shrinks along a path (each portal's intersection, a degenerate portal's pass), and every path from next is one an
earlier entry's walk took (or a path through the earlier path's clusters, whose regions there held this one), so it
adds no cluster, bound or order (HB's check: 120 view pairs on Boarding Action and Carousel) */
static boolean frame_dominated(struct dc_visibility_frame const *next)
{
	real const *v = next->vertices;
	short rendered, index, count;

	if (!BIT_VECTOR_TEST_FLAG(render.visible_cluster_flags, next->cluster_index))
		return FALSE;
	rendered = rendered_cluster_indices[next->cluster_index];
	count = vp_counts[rendered];
	for (index = 0; index < count; index++)
	{
		real const *kept = vp_regions[rendered][index];

		if (v[0] >= kept[0] && v[1] <= kept[1] && v[2] >= kept[2] && v[3] <= kept[3])
			return TRUE;
	}
	return FALSE;
}

/* (after frame_enter: the region kept for its cluster, the first VP_REGIONS) */
static void frame_region_keep(struct dc_visibility_frame const *frame)
{
	short rendered = rendered_cluster_indices[frame->cluster_index];
	short count = vp_counts[rendered];

	if (count < VP_REGIONS)
	{
		vp_regions[rendered][count][0] = frame->vertices[0];
		vp_regions[rendered][count][1] = frame->vertices[1];
		vp_regions[rendered][count][2] = frame->vertices[2];
		vp_regions[rendered][count][3] = frame->vertices[3];
		vp_counts[rendered] = (unsigned char)(count + 1);
	}
}
#endif

#ifdef DC_PORTAL_HULLS_BUILT
/* VH's context for this view */
static void vh_fill(real_matrix4x3 const *world_to_view, boolean sky_model)
{
	vh.blocked = blocked;
	vh.states = records.states;
	vh.bounds = records.bounds;
	vh.portals = records.portals;
	vh.vertices = records.vertices;
	vh.sky_model = sky_model;
	vh.camera_position[0] = render.camera.position.x;
	vh.camera_position[1] = render.camera.position.y;
	vh.camera_position[2] = render.camera.position.z;
	vh.camera_forward[0] = render.camera.forward.i;
	vh.camera_forward[1] = render.camera.forward.j;
	vh.camera_forward[2] = render.camera.forward.k;
	vh.z_far = render.camera.z_far;
	vh.matrix[0] = world_to_view->up.k;
	vh.matrix[1] = world_to_view->up.i;
	vh.matrix[2] = world_to_view->up.j;
	vh.matrix[3] = world_to_view->left.k;
	vh.matrix[4] = world_to_view->left.i;
	vh.matrix[5] = world_to_view->left.j;
	vh.matrix[6] = world_to_view->forward.k;
	vh.matrix[7] = world_to_view->forward.i;
	vh.matrix[8] = world_to_view->forward.j;
	vh.matrix[9] = world_to_view->position.z;
	vh.matrix[10] = world_to_view->position.x;
	vh.matrix[11] = world_to_view->position.y;
	vh.screen_d = screen_plane.d;
	vh.screen_epsilon = -0.0001f;
	vh.degenerate = 0.1f;
	vh.empty = 0.0001f;
	vh.infinity = HUGE_VALF;
#ifdef DC_BOUNDS_WALK_BUILT
	vh.bw_clip = NULL;
#endif
}

/* result 2 of dc_vh_scan: the state of the link at frame->link the C makes (a point behind the screen plane, the C's
points; then its distance) */
static void vh_state_by_the_c(struct dc_visibility_frame const *frame, real_matrix4x3 const *world_to_view,
	boolean sky_model)
{
	long portal_direction = frame->link->portal_direction;
	short state = records.states[portal_direction];

	if (state == _state_unknown)
		state = portal_hull_make(portal_direction, world_to_view);
	if (state == _state_succeeded && !sky_model)
		state = portal_within(portal_direction);
	records.states[portal_direction] = (unsigned char)state;
}
#endif


#ifdef HALO_DC_HV_CLUSTERS
/* port: phase HV4's C1 (build.py --hv-clusters; A/B: DC_HV_CLUSTERS_ON): the clusters the camera's cell hides, none of whose portals an eye of the
cell can see, are blocked as the cluster pvs's are: the walk does not enter them (the camera's own cluster is the walk's start
and keeps the pvs's own bit). A view with no set, or a section without cluster bits, is as without */
static void hv_clusters_block(
	unsigned long const *pvs,
	long words)
{
	float eye[3] = { render.camera.position.x, render.camera.position.y, render.camera.position.z };
	uint32_t const *hidden;
	long word, camera_cluster = render.cluster_index;

	if (!DC_HV_CLUSTERS_ON || render.local_player_index < 0 || !(hidden = dc_hv_clusters_blocked(render.local_player_index, eye)))
		return;
	for (word = 0; word < words && word < 8; word++)
		blocked[word] |= (unsigned long)hidden[word];
	if (camera_cluster >= 0 && (camera_cluster >> 5) < words && BIT_VECTOR_TEST_FLAG(pvs, camera_cluster))
		blocked[camera_cluster >> 5] &= ~(1ul << (camera_cluster & 31));
}
#endif

/* the walk of every simple path through the portals (N24, VH, VP): Halo's, to the bit */
static boolean walk_paths(void)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	real_matrix4x3 world_to_view;
	real_rectangle2d projection_bounds;
	unsigned long const *pvs;
	struct dc_visibility_frame *frame;
	boolean sky_model = render.visible_sky_model;
	long word;
#ifdef DC_VISIBILITY_PRUNE_BUILT
	boolean prune = DC_VISIBILITY_PRUNE() != 0;
#endif

	if (render.camera.mirrored || debug_portals || !records_build(structure))
		return FALSE;
	CHECK_COUNT(kernel_walks, 1);
	world_to_view = render.frustum.world_to_view;
	memset(records.states, _state_unknown, 2 * records.portal_count);
	pvs = structure_bsp_get_cluster_pvs(structure, (short)render.cluster_index);
	for (word = 0; word < (long)BIT_VECTOR_SIZE_IN_LONGS(records.cluster_count); word++)
		blocked[word] = ~pvs[word];
#ifdef HALO_DC_HV_CLUSTERS
	hv_clusters_block(pvs, (long)BIT_VECTOR_SIZE_IN_LONGS(records.cluster_count));
#endif

	/* (structure_visibility_find_clusters' screen hull) */
	render_frustum_get_projection_bounds(&render.frustum, &projection_bounds);
	frame = &frames[0];
	frame->cluster_index = (short)render.cluster_index;
	frame->vertices[0] = projection_bounds.x0;
	frame->vertices[1] = projection_bounds.x1;
	frame->vertices[2] = projection_bounds.y0;
	frame->vertices[3] = projection_bounds.y1;
	if (!frame_enter(frame))
		goto use_the_c;
#ifdef DC_VISIBILITY_PRUNE_BUILT
	if (prune)
	{
		memset(vp_counts, 0, sizeof(vp_counts));
		frame_region_keep(frame);
	}
#endif

#ifdef DC_PORTAL_HULLS_BUILT
	/* (phase VH: the links and hulls by dc_vh_scan; a view's matrix with a scale the C's) */
	if (DC_PORTAL_HULLS() && world_to_view.scale == 1.f)
	{
		vh_fill(&world_to_view, sky_model);
		for (;;)
		{
			long result = dc_vh_scan(frame, &vh);

			if (result == 1)
			{
#ifdef DC_VISIBILITY_PRUNE_BUILT
				if (prune && frame_dominated(frame + 1))
				{
					CHECK_COUNT(pruned, 1);
					continue;
				}
#endif
				CHECK_COUNT(entered, 1);
				BW_COUNT(entries_paths, 1);
				frame++;
				if (!frame_enter(frame))
					goto use_the_c;
#ifdef DC_VISIBILITY_PRUNE_BUILT
				if (prune)
					frame_region_keep(frame);
#endif
				continue;
			}
			if (result == 2)
			{
				vh_state_by_the_c(frame, &world_to_view, sky_model);
				continue;
			}
			/* (the cluster left: off the path) */
			if (!frame->blocked)
				BIT_VECTOR_SET_FLAG(blocked, frame->cluster_index, FALSE);
			if (frame == &frames[0])
				break;
			frame--;
		}
		return TRUE;
	}
#endif

	for (;;)
	{
		while (frame->link < frame->end)
		{
			struct dc_visibility_link const *link = frame->link++;
			struct dc_visibility_frame *next;
			long portal_direction;
			short state;

			CHECK_COUNT(links, 1);
			if (blocked[link->word] & link->bit)
				continue;
			portal_direction = link->portal_direction;
			state = records.states[portal_direction];
			if (state == _state_unknown)
				records.states[portal_direction] = (unsigned char)(state = portal_hull_make(portal_direction, &world_to_view));
			next = frame + 1;
			if (state == _state_degenerate)
			{
				next->vertices[0] = frame->vertices[0];
				next->vertices[1] = frame->vertices[1];
				next->vertices[2] = frame->vertices[2];
				next->vertices[3] = frame->vertices[3];
			}
			else if (state >= _state_succeeded)
			{
				real const *portal_bounds = &records.bounds[portal_direction * 4];
				real x0, x1, y0, y1;

				if (!sky_model)
				{
					if (state == _state_succeeded)
						records.states[portal_direction] = (unsigned char)(state = portal_within(portal_direction));
					if (state == _state_beyond)
						continue;
				}
				/* (portal_region_intersect) */
				x0 = MAX(frame->bounds[0], portal_bounds[0]);
				x1 = MIN(frame->bounds[1], portal_bounds[1]);
				y0 = MAX(frame->bounds[2], portal_bounds[2]);
				y1 = MIN(frame->bounds[3], portal_bounds[3]);
				if (!(x1 - x0 > 0.0001f) || !(y1 - y0 > 0.0001f))
					continue;
				next->vertices[0] = x0;
				next->vertices[1] = x1;
				next->vertices[2] = y0;
				next->vertices[3] = y1;
			}
			else
			{
				continue;
			}
			next->cluster_index = records.portals[portal_direction >> 1].cluster_indices[portal_direction & 1];
#ifdef DC_VISIBILITY_PRUNE_BUILT
			if (prune && frame_dominated(next))
			{
				CHECK_COUNT(pruned, 1);
				continue;
			}
#endif
			CHECK_COUNT(entered, 1);
			BW_COUNT(entries_paths, 1);
			frame = next;
			if (!frame_enter(frame))
				goto use_the_c;
#ifdef DC_VISIBILITY_PRUNE_BUILT
			if (prune)
				frame_region_keep(frame);
#endif
		}

		/* (the cluster left: off the path) */
		if (!frame->blocked)
			BIT_VECTOR_SET_FLAG(blocked, frame->cluster_index, FALSE);
		if (frame == &frames[0])
			break;
		frame--;
	}
	return TRUE;

use_the_c:
	/* (render's clusters as structure_visibility_compute left them) */
	csmemset(render.visible_cluster_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	render.rendered_cluster_count = 0;
	return FALSE;
}

#ifdef DC_BOUNDS_WALK_BUILT
/* phase BW (G4's W1, an internal note section 3): each cluster keeps one clip rectangle. A cluster's
links are scanned by VH's dc_vh_scan with its rectangle as it stands (its frame's vertices and bounds), and each region
it returns enters the neighbour: a new one is added with the region as its rectangle, a known one's rectangle grows to
hold it, and either is queued to be scanned (again) unless it is queued already. A region inside the neighbour's
rectangle adds nothing. The blocked words are the camera's cluster's pvs alone: there is no path.

Its result contains the path walk's: a cluster is scanned again after each growth, so its last scan was with its final
rectangle; by induction along any path every region the path walk enters a cluster with lies inside the predecessor's
final rectangle intersected with the portal's bounds, which the last scan put inside the cluster's. It ends: each
rectangle's sides are the screen's or some portal's, and they only grow. The rendered clusters' order is the order they
were found (the camera's first). FALSE: the path walk is needed (a mirror, the debug portals, a view matrix with a scale,
the AI's debug highlight, more clusters than render holds) */
static boolean walk_bounds(void)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	real_matrix4x3 world_to_view;
	real_rectangle2d projection_bounds;
	unsigned long const *pvs;
	struct dc_visibility_frame *frame = &frames[0];
	struct dc_visibility_frame *next = &frames[1];
	struct rendered_cluster *rendered_cluster;
	real_argb_color const *color;
	boolean sky_model = render.visible_sky_model;
	short camera_cluster = (short)render.cluster_index;
	long word;
	short index;

	if (render.camera.mirrored || debug_portals || !DC_PORTAL_HULLS() || render.frustum.world_to_view.scale != 1.f ||
		!records_build(structure))
	{
		BW_COUNT(fell_back, 1);
		return walk_paths();
	}
	world_to_view = render.frustum.world_to_view;
	memset(records.states, _state_unknown, 2 * records.portal_count);
	pvs = structure_bsp_get_cluster_pvs(structure, camera_cluster);
	for (word = 0; word < (long)BIT_VECTOR_SIZE_IN_LONGS(records.cluster_count); word++)
		blocked[word] = ~pvs[word];
#ifdef HALO_DC_HV_CLUSTERS
	hv_clusters_block(pvs, (long)BIT_VECTOR_SIZE_IN_LONGS(records.cluster_count));
#endif
	vh_fill(&world_to_view, sky_model);
	vh.bw_clip = bw_clip;
	vh.bw_queued = bw_queued;
	vh.bw_stack = bw_stack;
	vh.bw_depth = &bw_depth;
	bw_depth = 0;

	/* the camera's cluster with the screen (structure_visibility_find_clusters' hull, grown from the null rectangle
	as frame_enter grows it: the projection's x0 may lie right of its x1) */
	render_frustum_get_projection_bounds(&render.frustum, &projection_bounds);
	{
		real v[4];

		v[0] = projection_bounds.x0;
		v[1] = projection_bounds.x1;
		v[2] = projection_bounds.y0;
		v[3] = projection_bounds.y1;
		rendered_cluster_indices[camera_cluster] = render.rendered_cluster_count++;
		rendered_cluster = &render.rendered_clusters[rendered_cluster_indices[camera_cluster]];
		rendered_cluster->cluster_index = camera_cluster;
		rendered_cluster->clip_bounds = *global_null_rectangle2d;
		grow_by_region(&rendered_cluster->clip_bounds, v);
	}
	BIT_VECTOR_SET_FLAG(render.visible_cluster_flags, camera_cluster, TRUE);
	bw_clip[camera_cluster] = &rendered_cluster->clip_bounds;
	if (ai_debug_highlight_cluster(camera_cluster, &color))
		goto use_the_paths;
	bw_stack[bw_depth++] = camera_cluster;
	bw_queued[camera_cluster] = TRUE;

	while (bw_depth > 0)
	{
		short cluster_index = bw_stack[--bw_depth];
		real_rectangle2d const *bounds;

		bw_queued[cluster_index] = FALSE;
		bounds = &render.rendered_clusters[rendered_cluster_indices[cluster_index]].clip_bounds;
		frame->cluster_index = cluster_index;
		frame->vertices[0] = frame->bounds[0] = bounds->x0;
		frame->vertices[1] = frame->bounds[1] = bounds->x1;
		frame->vertices[2] = frame->bounds[2] = bounds->y0;
		frame->vertices[3] = frame->bounds[3] = bounds->y1;
		frame->link = &records.links[records.cluster_links[cluster_index]];
		frame->end = &records.links[records.cluster_links[cluster_index + 1]];
		BW_COUNT(entries_bounds, 1);
		for (;;)
		{
			long result = dc_vh_scan(frame, &vh);
			short neighbour;
			real const *region;

			if (result == 0)
				break;
			if (result == 2)
			{
				vh_state_by_the_c(frame, &world_to_view, sky_model);
				continue;
			}
			/* (a region of a cluster not yet rendered: the kernel grows a rendered one's rectangle and queues it.
			The region's x0 <= x1 and y0 <= y1: the portal's intersection, or a degenerate portal's pass of the
			rectangle, so it is the rectangle grow_by_region would make from the null one) */
			neighbour = next->cluster_index;
			region = next->vertices;
			if (render.rendered_cluster_count >= MAXIMUM_RENDERED_CLUSTERS)
				goto use_the_paths;
			rendered_cluster_indices[neighbour] = render.rendered_cluster_count++;
			rendered_cluster = &render.rendered_clusters[rendered_cluster_indices[neighbour]];
			rendered_cluster->cluster_index = neighbour;
			rendered_cluster->clip_bounds.x0 = region[0];
			rendered_cluster->clip_bounds.x1 = region[1];
			rendered_cluster->clip_bounds.y0 = region[2];
			rendered_cluster->clip_bounds.y1 = region[3];
			BIT_VECTOR_SET_FLAG(render.visible_cluster_flags, neighbour, TRUE);
			bw_clip[neighbour] = &rendered_cluster->clip_bounds;
			if (ai_debug_highlight_cluster(neighbour, &color))
				goto use_the_paths;
			if (!bw_queued[neighbour])
			{
				bw_queued[neighbour] = TRUE;
				bw_stack[bw_depth++] = neighbour;
			}
		}
	}
	for (index = 0; index < render.rendered_cluster_count; index++)
		bw_clip[render.rendered_clusters[index].cluster_index] = NULL;
	return TRUE;

use_the_paths:
	/* (render's clusters as the walk began; the path walk decides: it goes to the C's walk where it must) */
	while (bw_depth > 0)
		bw_queued[bw_stack[--bw_depth]] = FALSE;
	for (index = 0; index < render.rendered_cluster_count; index++)
		bw_clip[render.rendered_clusters[index].cluster_index] = NULL;
	csmemset(render.visible_cluster_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	render.rendered_cluster_count = 0;
	BW_COUNT(fell_back, 1);
	return walk_paths();
}
#endif

#ifdef HALO_DC_BOUNDS_WALK_CHECK
static short bw_saved_count;
static short bw_saved_clusters[MAXIMUM_RENDERED_CLUSTERS];
static real_rectangle2d bw_saved_bounds[MAXIMUM_RENDERED_CLUSTERS];

/* --bounds-walk-check: the path walk, kept; then the bounds walk, drawn; every path walk's cluster must be the bounds
walk's, its rectangle inside the bounds walk's */
static boolean walk_bounds_checked(void)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	boolean differ = FALSE;
	short index;

	if (!walk_paths())
		return FALSE;
	bw_saved_count = render.rendered_cluster_count;
	for (index = 0; index < bw_saved_count; index++)
	{
		bw_saved_clusters[index] = render.rendered_clusters[index].cluster_index;
		bw_saved_bounds[index] = render.rendered_clusters[index].clip_bounds;
	}
	csmemset(render.visible_cluster_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	render.rendered_cluster_count = 0;
	if (!walk_bounds())
		return FALSE;
	bw_check.walks++;
	bw_check.clusters_paths += bw_saved_count;
	bw_check.clusters_added += render.rendered_cluster_count - bw_saved_count;
	for (index = 0; index < bw_saved_count; index++)
	{
		short cluster_index = bw_saved_clusters[index];
		real_rectangle2d const *exact = &bw_saved_bounds[index];

		bw_check.area_paths += (double)(exact->x1 - exact->x0) * (double)(exact->y1 - exact->y0);
		if (!BIT_VECTOR_TEST_FLAG(render.visible_cluster_flags, cluster_index))
		{
			bw_check.missed++;
			differ = TRUE;
			if (bw_check.differ < 20)
				printf("bounds-walk: DIFFERENCE walk %lu: cluster %d [%.9g %.9g %.9g %.9g] missed\n", bw_check.walks,
					cluster_index, (double)exact->x0, (double)exact->x1, (double)exact->y0, (double)exact->y1);
		}
		else
		{
			real_rectangle2d const *bounds =
				&render.rendered_clusters[rendered_cluster_indices[cluster_index]].clip_bounds;

			if (bounds->x0 > exact->x0 || bounds->x1 < exact->x1 || bounds->y0 > exact->y0 || bounds->y1 < exact->y1)
			{
				bw_check.short_bounds++;
				differ = TRUE;
				if (bw_check.differ < 20)
					printf("bounds-walk: DIFFERENCE walk %lu: cluster %d's paths [%.9g %.9g %.9g %.9g] not inside "
						"[%.9g %.9g %.9g %.9g]\n", bw_check.walks, cluster_index, (double)exact->x0, (double)exact->x1,
						(double)exact->y0, (double)exact->y1, (double)bounds->x0, (double)bounds->x1,
						(double)bounds->y0, (double)bounds->y1);
			}
		}
	}
	for (index = 0; index < render.rendered_cluster_count; index++)
	{
		real_rectangle2d const *bounds = &render.rendered_clusters[index].clip_bounds;

		bw_check.area_bounds += (double)(bounds->x1 - bounds->x0) * (double)(bounds->y1 - bounds->y0);
	}
	if (render.rendered_clusters[0].cluster_index != bw_saved_clusters[0])
	{
		differ = TRUE;
		printf("bounds-walk: DIFFERENCE walk %lu: the first cluster %d, not the camera's %d\n", bw_check.walks,
			render.rendered_clusters[0].cluster_index, bw_saved_clusters[0]);
	}
	bw_check.differ += differ;
	if (bw_check.walks % 960 == 0)
	{
		printf("bounds-walk check: %lu walks (%lu by the path walk), %lu differ (%lu missed, %lu short); "
			"clusters %lu +%lu; entries paths %lu bounds %lu; area paths %.1f bounds %.1f\n", bw_check.walks,
			bw_check.fell_back, bw_check.differ, bw_check.missed, bw_check.short_bounds,
			bw_check.clusters_paths, bw_check.clusters_added, bw_check.entries_paths, bw_check.entries_bounds,
			bw_check.area_paths, bw_check.area_bounds);
	}
	return TRUE;
}
#endif

boolean dc_visibility_walk(void)
{
#ifdef HALO_DC_BOUNDS_WALK_CHECK
	return walk_bounds_checked();
#elif defined(DC_BOUNDS_WALK_BUILT)
	if (DC_BOUNDS_WALK())
		return walk_bounds();
#endif
	return walk_paths();
}

/* ---------- the subclusters' boxes */

void dc_visibility_cube_prepare(struct render_frustum const *frustum, struct dc_visibility_cube *cube)
{
	short index;

	cube->world_bounds = frustum->world_bounds;
	for (index = 0; index < 4; index++)
	{
		real_plane3d const *plane = &frustum->world_planes[index];

		cube->planes[index].plane = *plane;
		/* (render_frustum_cube_visible's nearest corner) */
		cube->planes[index].x = plane->n.i >= 0.0f ? 0 : 1;
		cube->planes[index].y = plane->n.j >= 0.0f ? 2 : 3;
		cube->planes[index].z = plane->n.k >= 0.0f ? 4 : 5;
		cube->planes[index].pad = 0;
	}
}

/* ---------- the self-check */

#ifdef HALO_DC_VISIBILITY_CHECK
/* (the C's subclusters' boxes, for the check's first run) */
boolean dc_visibility_check_c_boxes;

static struct
{
	short rendered_cluster_count;
	short cluster_indices[MAXIMUM_RENDERED_CLUSTERS];
	real_rectangle2d clip_bounds[MAXIMUM_RENDERED_CLUSTERS];
	unsigned long visible_cluster_flags[MAXIMUM_CLUSTERS_PER_STRUCTURE / LONG_BITS];
	long environment_surface_count;
	unsigned long environment_surface_flags[BIT_VECTOR_SIZE_IN_LONGS(MAXIMUM_SURFACES_PER_STRUCTURE)];
} saved;

static void check_report(void)
{
	if (check.views % 120 == 0)
	{
		printf("visibility check: %lu views (%lu walked by the kernel), %lu links, %lu hulls (%lu by the C), "
			"%lu differ; %lu subcluster views, %lu differ; %lu entered, %lu pruned\n",
			check.views, check.kernel_walks, check.links, check.hulls, check.hulls_c, check.differ,
			check.surface_views, check.surfaces_differ, check.entered, check.pruned);
	}
}

void dc_visibility_check_save_walk(void)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	short index;

	saved.rendered_cluster_count = render.rendered_cluster_count;
	for (index = 0; index < render.rendered_cluster_count; index++)
	{
		saved.cluster_indices[index] = render.rendered_clusters[index].cluster_index;
		saved.clip_bounds[index] = render.rendered_clusters[index].clip_bounds;
	}
	memcpy(saved.visible_cluster_flags, render.visible_cluster_flags, BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	/* (as structure_visibility_compute began the view) */
	csmemset(render.visible_cluster_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	render.rendered_cluster_count = 0;
}

void dc_visibility_check_compare_walk(boolean kernel_walked)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	boolean same = saved.rendered_cluster_count == render.rendered_cluster_count &&
		!memcmp(saved.visible_cluster_flags, render.visible_cluster_flags,
			BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	short index;

	for (index = 0; same && index < render.rendered_cluster_count; index++)
	{
		same = saved.cluster_indices[index] == render.rendered_clusters[index].cluster_index &&
			!memcmp(&saved.clip_bounds[index], &render.rendered_clusters[index].clip_bounds, sizeof(real_rectangle2d));
	}
	check.views++;
	if (!same)
	{
		check.differ++;
		if (check.differ <= 20)
		{
			printf("visibility check: view %lu differs (%s): the C %d clusters, the kernel %d\n", check.views,
				kernel_walked ? "the kernel's walk" : "the C's walk twice", saved.rendered_cluster_count,
				render.rendered_cluster_count);
			for (index = 0; index < MAX(saved.rendered_cluster_count, render.rendered_cluster_count); index++)
			{
				real_rectangle2d const *a = &saved.clip_bounds[index], *b = &render.rendered_clusters[index].clip_bounds;

				printf("  %d: the C cluster %d [%.9g %.9g %.9g %.9g], the kernel cluster %d [%.9g %.9g %.9g %.9g]\n",
					index, index < saved.rendered_cluster_count ? saved.cluster_indices[index] : -1,
					(double)a->x0, (double)a->x1, (double)a->y0, (double)a->y1,
					index < render.rendered_cluster_count ? render.rendered_clusters[index].cluster_index : -1,
					(double)b->x0, (double)b->x1, (double)b->y0, (double)b->y1);
			}
		}
	}
	check_report();
}

void dc_visibility_check_save_surfaces(void)
{
	struct structure_bsp *structure = global_structure_bsp_get();

	saved.environment_surface_count = render.environment_surface_count;
	memcpy(saved.environment_surface_flags, render.environment_surface_flags,
		BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count));
	/* (as structure_visibility_compute began the view) */
	render.environment_surface_count = 0;
	csmemset(render.environment_surface_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count));
}

void dc_visibility_check_compare_surfaces(void)
{
	struct structure_bsp *structure = global_structure_bsp_get();

	check.surface_views++;
	if (saved.environment_surface_count != render.environment_surface_count ||
		memcmp(saved.environment_surface_flags, render.environment_surface_flags,
			BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count)))
	{
		check.surfaces_differ++;
		if (check.surfaces_differ <= 20)
		{
			printf("visibility check: view %lu's surfaces differ: the C %ld, the kernel %ld\n", check.views,
				saved.environment_surface_count, render.environment_surface_count);
		}
	}
}
#endif

#endif

/* ---------- the hidden sky */

#ifdef DC_HIDDEN_SKY_BUILT

/* The sky is a model drawn behind everything in a view whose camera's
cluster names a sky (render.visible_sky_model); the structure covers it
except where the bsp has no surface: its +sky faces, which the collision
bsp keeps as surfaces of no material (Chill Out, Putput and Rat Race, which
have no sky, have none). The bsp is sealed, so every pixel of the sky that
shows is seen through one, and a face seen lies in a cluster the walk
reached, within the rectangle it reached it with: within that cluster's
frustum. So a view whose rendered clusters' sky faces each lie wholly
beyond one side plane of their cluster's frustum shows no sky, and its
model is not drawn. Conservative wherever it is unsure: the sky is drawn. */

enum
{
	/* the most points of a sky face read; a longer ring makes its clusters
	always show the sky */
	MAXIMUM_SKY_FACE_POINTS = 64,
};

struct dc_sky_leaf
{
	word flags;
	short bsp2d_reference_count;
	long first_bsp2d_reference_index;
};

struct dc_sky_bsp2d_reference
{
	long plane_index;
	long bsp2d_node_index;
};

typedef char dc_sky_leaf_size_assert[sizeof(struct dc_sky_leaf) == 8 ? 1 : -1];
typedef char dc_sky_reference_size_assert[sizeof(struct dc_sky_bsp2d_reference) == 8 ? 1 : -1];

struct dc_sky_face
{
	long first_point;
	long point_count;
};

static struct
{
	struct structure_bsp const *structure;
	void const *leaves;
	long cluster_count;
	long *cluster_faces;          /* a cluster's first face (one more: the last's end) */
	unsigned char *cluster_always; /* a cluster with a sky face the test cannot read */
	struct dc_sky_face *faces;
	real_point3d *points;
	boolean failed;
} sky;

static void sky_free(void)
{
	if (sky.cluster_faces)
		free(sky.cluster_faces);
	if (sky.cluster_always)
		free(sky.cluster_always);
	if (sky.faces)
		free(sky.faces);
	if (sky.points)
		free(sky.points);
	memset(&sky, 0, sizeof(sky));
}

static int sky_pair_compare(void const *a, void const *b)
{
	long const *x = a, *y = b;

	return x[0] != y[0] ? (x[0] < y[0] ? -1 : 1) : x[1] < y[1] ? -1 : x[1] > y[1];
}

/* a sky face's points along its edge ring (collision_surface_polygon's
walk, without its cap); NONE when the ring does not close in
MAXIMUM_SKY_FACE_POINTS or leaves the bsp's edges and vertices */
static long sky_face_points(struct collision_bsp const *bsp, long surface_index, real_point3d *points)
{
	struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index,
		struct collision_surface);
	long first = surface->first_edge_index, edge_index = first, count = 0;

	do
	{
		struct collision_edge const *edge;
		long reverse, vertex_index;

		if (edge_index < 0 || edge_index >= bsp->edges.count || count >= MAXIMUM_SKY_FACE_POINTS)
			return NONE;
		edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index, struct collision_edge);
		reverse = edge->surface_indices[1] == surface_index;
		vertex_index = edge->vertex_indices[reverse];
		if (vertex_index < 0 || vertex_index >= bsp->vertices.count)
			return NONE;
		points[count++] = TAG_BLOCK_GET_ELEMENT(&bsp->vertices, vertex_index, struct collision_vertex)->point;
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != first);
	return count;
}

/* each cluster's sky faces, from its leaves' 2D bsps (the surfaces each
leaf holds), made at a bsp's first view */
static boolean sky_build(struct structure_bsp const *structure)
{
	struct collision_bsp const *bsp;
	long *pairs = NULL, pair_count = 0, pair_room = 0, leaf_index, index, face = 0, point = 0;
	long node_stack[256];

	if (sky.structure == structure && sky.leaves == structure->leaves.address &&
		sky.cluster_count == structure->clusters.count)
	{
		return !sky.failed;
	}
	sky_free();
	sky.structure = structure;
	sky.leaves = structure->leaves.address;
	sky.cluster_count = structure->clusters.count;
	bsp = TAG_BLOCK_GET_ELEMENT(&structure->collision_bsp, 0, struct collision_bsp);
	sky.cluster_faces = malloc((structure->clusters.count + 1) * sizeof(long));
	sky.cluster_always = malloc(structure->clusters.count + 1);
	if (!sky.cluster_faces || !sky.cluster_always)
		goto failed;
	memset(sky.cluster_always, 0, structure->clusters.count + 1);

	/* (cluster, surface) for every sky surface a leaf holds */
	for (leaf_index = 0; leaf_index < bsp->leaves.count && leaf_index < structure->leaves.count; leaf_index++)
	{
		struct dc_sky_leaf const *leaf = TAG_BLOCK_GET_ELEMENT(&bsp->leaves, leaf_index, struct dc_sky_leaf);
		short cluster_index = TAG_BLOCK_GET_ELEMENT(&structure->leaves, leaf_index, struct structure_leaf)->cluster_index;
		long reference;

		if (cluster_index < 0 || cluster_index >= structure->clusters.count)
			continue;
		for (reference = leaf->first_bsp2d_reference_index;
			reference < leaf->first_bsp2d_reference_index + leaf->bsp2d_reference_count; reference++)
		{
			long depth = 0;

			if (reference < 0 || reference >= bsp->bsp2d_references.count)
			{
				sky.cluster_always[cluster_index] = TRUE;
				continue;
			}
			node_stack[depth++] = TAG_BLOCK_GET_ELEMENT(&bsp->bsp2d_references, reference,
				struct dc_sky_bsp2d_reference)->bsp2d_node_index;
			while (depth > 0)
			{
				long node = node_stack[--depth];

				if (node == NONE)
					continue;
				if (node < 0)
				{
					long surface_index = node & LONG_MAX;

					if (surface_index < bsp->surfaces.count &&
						TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface)->material_index == NONE)
					{
						if (pair_count == pair_room)
						{
							long *grown = realloc(pairs, (pair_room = pair_room * 2 + 64) * 2 * sizeof(long));

							if (!grown)
								goto failed;
							pairs = grown;
						}
						pairs[pair_count * 2] = cluster_index;
						pairs[pair_count * 2 + 1] = surface_index;
						pair_count++;
					}
					continue;
				}
				if (node >= bsp->bsp2d.nodes.count || depth + 2 > (long)NUMBEROF(node_stack))
				{
					sky.cluster_always[cluster_index] = TRUE;
					continue;
				}
				node_stack[depth++] = TAG_BLOCK_GET_ELEMENT(&bsp->bsp2d.nodes, node, struct bsp2d_node)->child_indices[0];
				node_stack[depth++] = TAG_BLOCK_GET_ELEMENT(&bsp->bsp2d.nodes, node, struct bsp2d_node)->child_indices[1];
			}
		}
	}
	if (pair_count)
		qsort(pairs, pair_count, 2 * sizeof(long), sky_pair_compare);

	/* each cluster's faces, each face once, and their points */
	sky.faces = malloc((pair_count + 1) * sizeof(struct dc_sky_face));
	sky.points = malloc((pair_count * MAXIMUM_SKY_FACE_POINTS + 1) * sizeof(real_point3d));
	if (!sky.faces || !sky.points)
		goto failed;
	for (index = 0; index <= structure->clusters.count; index++)
		sky.cluster_faces[index] = 0;
	{
		long cluster_index = 0;

		for (index = 0; index < pair_count; index++)
		{
			long count;

			if (index > 0 && pairs[index * 2] == pairs[index * 2 - 2] && pairs[index * 2 + 1] == pairs[index * 2 - 1])
				continue;
			while (cluster_index <= pairs[index * 2])
				sky.cluster_faces[cluster_index++] = face;
			count = sky_face_points(bsp, pairs[index * 2 + 1], &sky.points[point]);
			if (count < 0)
			{
				sky.cluster_always[pairs[index * 2]] = TRUE;
				continue;
			}
			sky.faces[face].first_point = point;
			sky.faces[face].point_count = count;
			point += count;
			face++;
		}
		while (cluster_index <= structure->clusters.count)
			sky.cluster_faces[cluster_index++] = face;
	}
	{
		/* (the points' room given back) */
		real_point3d *fitted = realloc(sky.points, (point + 1) * sizeof(real_point3d));

		if (fitted)
			sky.points = fitted;
	}
	if (pairs)
		free(pairs);
	printf("halo: hidden sky: %ld sky faces in %ld clusters, %ld points (%ld KB)\n", face, structure->clusters.count,
		point, (long)(((face + 1) * sizeof(struct dc_sky_face) + (point + 1) * sizeof(real_point3d) +
			(structure->clusters.count + 1) * (sizeof(long) + 1)) / 1024));
	return TRUE;

failed:
	if (pairs)
		free(pairs);
	sky_free();
	sky.structure = structure;
	sky.leaves = structure->leaves.address;
	sky.cluster_count = structure->clusters.count;
	sky.failed = TRUE;
	printf("halo: hidden sky: no room for the sky faces: the sky is always drawn\n");
	return FALSE;
}

#ifdef HALO_DC_PROBE_CM3_BUILD_TIMES
/* port: (phase CM3, measurement only) a per-BSP block's build timed at its first use, for the campaign's load points */
static boolean sky_build_cm3_timed(struct structure_bsp const *structure)
{
	extern unsigned long long dc_bench_now(void);
	unsigned long long cm3_start = dc_bench_now();
	boolean cm3_result = sky_build(structure);
	unsigned long cm3_us = (unsigned long)(dc_bench_now() - cm3_start);

	if (cm3_us >= 200)
		printf("halo: cm3: sky_build %lu us\n", cm3_us);
	return cm3_result;
}
#define sky_build sky_build_cm3_timed
#endif

/* a face wholly beyond (by a margin) one of the frustum's side planes */
static boolean sky_face_beside(struct render_frustum const *frustum, struct dc_sky_face const *face)
{
	short plane_index;

	for (plane_index = 0; plane_index < 4; plane_index++)
	{
		real_plane3d const *plane = &frustum->world_planes[plane_index];
		long index;

		for (index = 0; index < face->point_count; index++)
		{
			if (!(plane3d_distance_to_point(plane, &sky.points[face->first_point + index]) > 0.001f))
				break;
		}
		if (index == face->point_count)
			return TRUE;
	}
	return FALSE;
}

/* ---------- the hidden sky: N24's walk, and N17's rays on top of it

The walk (exact): the sky's faces of each rendered cluster (made once a bsp) that are wholly beyond a side plane of
that cluster's frustum cannot show; when every face of every rendered cluster is, no pixel of the view shows the sky.
The rays (--hidden-sky-rays, an approximation): the faces the walk leaves, each tried by rays from the eye to its
polygon's ring points, its edges' midpoints and its centre; a ray that meets a surface with a material (looking through
glass, gratings and breakable surfaces as the objects' test does; another sky face first is no block) before its point
is a blocked sample, and the view shows no sky when every sample of every face is blocked. The surfaces that blocked a
face's samples are kept for it per view (a plane and a polygon test, a ray only when none blocks). A face seen through a
gap as narrow as a doorway at a distance slips between the samples (Wizard's spawn: 59 pixels, in the picture check):
the rays are a second switch. Counted at every sky map's spawn and in the CTF game
(an internal note, "N17, the sky count") */

enum
{
	SKY_MAXIMUM_CANDIDATES = 256,
	SKY_COARSE_SAMPLES = 32,
	SKY_BLOCKERS = 8,                  /* the surfaces kept for a face: the walls that stopped its rays, the last first */
	SKY_SLOTS = 64,
	SKY_VIEWS = 4,
};

struct sky_slot
{
	long face;
	long blockers[SKY_BLOCKERS];
	real_point3d visible; /* the point last reached (tried first: a gap stays where it is) */
	boolean have_visible;
};

static struct
{
	struct sky_slot *slots; /* [view][SKY_SLOTS], a face's by its number */
#ifdef HALO_DC_CAMPAIGN_SKY_VIEWS
	short slot_views; /* port: (phase CM4-V) the views the slots were made for: the game's local players, at most SKY_VIEWS */
#endif
#line 1622
	unsigned long views, fallback, walk_hidden, hidden, rays, checks;
	long last_face[SKY_VIEWS]; /* the face that last showed sky in a view: tried first */
	unsigned long long test_ticks, sky_ticks, hidden_sky_ticks;
	boolean last_hidden, hidden_by_rays;
} sky_test;

/* a sample is blocked when a surface of the face's kept set stops its ray (the set's surfaces tried in order, a hit
moved to the front), or a ray from the eye meets a surface with a material before it (looking through glass, gratings
and breakable surfaces as the objects' test does; another sky face first is no block), which joins the set */
static boolean sky_blocked(struct sky_slot *slot, real_point3d const *eye, real_point3d const *point)
{
	struct collision_result collision;
	real_vector3d vector;
	long b;

	vector.i = (point->x - eye->x) * 0.99f;
	vector.j = (point->y - eye->y) * 0.99f;
	vector.k = (point->z - eye->z) * 0.99f;
	for (b = 0; b < SKY_BLOCKERS && slot->blockers[b] != NONE; b++)
	{
		sky_test.checks++;
		if (collision_bsp_blocker_blocks_segment(global_collision_bsp_get(), slot->blockers[b], eye, &vector))
		{
			if (b > 0)
			{
				long hit = slot->blockers[b];

				for (; b > 0; b--)
					slot->blockers[b] = slot->blockers[b - 1];
				slot->blockers[0] = hit;
			}
			return TRUE;
		}
	}
	sky_test.rays++;
	if (collision_test_vector(
		FLAG(_collision_test_front_facing_surfaces_bit) | FLAG(_collision_test_structure_bit) |
		FLAG(_collision_test_ignore_two_sided_surfaces_bit) | FLAG(_collision_test_ignore_invisible_surfaces_bit) |
		FLAG(_collision_test_ignore_breakable_surfaces_bit),
		eye, &vector, NONE, &collision) &&
		collision.type == _collision_result_structure && collision.material_index != NONE)
	{
		for (b = SKY_BLOCKERS - 1; b > 0; b--)
			slot->blockers[b] = slot->blockers[b - 1];
		slot->blockers[0] = collision.surface_index;
		return TRUE;
	}
	return FALSE;
}

/* the coarse samples of a face: the ring's points, the midpoints of its edges, its centre */
static long sky_coarse_points(struct dc_sky_face const *face, real_point3d *points)
{
	real_point3d const *ring = &sky.points[face->first_point];
	long n = face->point_count, count = 0, i, step = n > 12 ? (n + 11) / 12 : 1;
	real_point3d centre = { 0.f, 0.f, 0.f };

	for (i = 0; i < n; i++)
	{
		centre.x += ring[i].x;
		centre.y += ring[i].y;
		centre.z += ring[i].z;
	}
	for (i = 0; i < n && count < SKY_COARSE_SAMPLES - 1; i += step)
		points[count++] = ring[i];
	if (step == 1)
	{
		for (i = 0; i < n && count < SKY_COARSE_SAMPLES - 1; i++)
		{
			real_point3d const *a = &ring[i], *b = &ring[(i + 1) % n];

			points[count].x = (a->x + b->x) * 0.5f;
			points[count].y = (a->y + b->y) * 0.5f;
			points[count].z = (a->z + b->z) * 0.5f;
			count++;
		}
	}
	points[count].x = centre.x / (real)n;
	points[count].y = centre.y / (real)n;
	points[count].z = centre.z / (real)n;
	return count + 1;
}

static boolean sky_face_hidden(short view, long face_index)
{
	struct sky_slot *slot = &sky_test.slots[(long)view * SKY_SLOTS + (face_index & (SKY_SLOTS - 1))];
	real_point3d points[SKY_COARSE_SAMPLES];
	long count, sample;

	if (slot->face != face_index)
	{
		slot->face = face_index;
		slot->have_visible = FALSE;
		for (sample = 0; sample < SKY_BLOCKERS; sample++)
			slot->blockers[sample] = NONE;
	}
	count = sky_coarse_points(&sky.faces[face_index], points);
	if (slot->have_visible && !sky_blocked(slot, &render.camera.position, &slot->visible))
		return FALSE;
	for (sample = 0; sample < count; sample++)
	{
		if (!sky_blocked(slot, &render.camera.position, &points[sample]))
		{
			slot->visible = points[sample];
			slot->have_visible = TRUE;
			return FALSE;
		}
	}
	return TRUE;
}

/* TRUE when the sky can show in this view: unless the walk puts every face of every rendered cluster beyond a side
plane, or the rays block every sample of the faces it leaves, and whenever the test is not the whole story (no camera
cluster, a mirror, the pvs debug, clusters past render's room, a face it cannot read, no room for the slots) */
boolean dc_visibility_sky_seen(void)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	short rendered_cluster_index, view = render.local_player_index;
	long candidates[SKY_MAXIMUM_CANDIDATES], candidate_count = 0, c;
	unsigned long long start = dc_bench_now();
	boolean seen = TRUE;

	if (view < 0 || view >= SKY_VIEWS)
		view = 0;
	sky_test.views++;
	sky_test.last_hidden = FALSE;
	sky_test.hidden_by_rays = FALSE;
	if (sky_test.views % 240 == 0)
	{
		printf("hidden-sky: views=%lu fallback=%lu walk_hidden=%lu hidden=%lu rays=%lu checks=%lu test_us=%llu\n",
			sky_test.views, sky_test.fallback, sky_test.walk_hidden, sky_test.hidden, sky_test.rays, sky_test.checks,
			sky_test.test_ticks);
	}
	if (render.cluster_index == NONE || render.camera.mirrored || structures_use_pvs_for_vs ||
		render.rendered_cluster_count >= MAXIMUM_RENDERED_CLUSTERS || !sky_build(structure))
	{
		sky_test.fallback++;
		return TRUE;
	}
	for (rendered_cluster_index = 0; rendered_cluster_index < render.rendered_cluster_count; rendered_cluster_index++)
	{
		struct rendered_cluster const *rendered_cluster = &render.rendered_clusters[rendered_cluster_index];
		short cluster_index = rendered_cluster->cluster_index;
		long face;

		if (cluster_index < 0 || cluster_index >= sky.cluster_count || sky.cluster_always[cluster_index])
		{
			sky_test.fallback++;
			return TRUE;
		}
		for (face = sky.cluster_faces[cluster_index]; face < sky.cluster_faces[cluster_index + 1]; face++)
		{
			if (!sky_face_beside(&rendered_cluster->frustum, &sky.faces[face]))
			{
				if (candidate_count == SKY_MAXIMUM_CANDIDATES)
				{
					sky_test.fallback++;
					return TRUE;
				}
				candidates[candidate_count++] = face;
			}
		}
	}
	if (candidate_count == 0)
	{
		sky_test.walk_hidden++;
		sky_test.hidden++;
		sky_test.last_hidden = TRUE;
		return FALSE;
	}
	if (!DC_HIDDEN_SKY_RAYS())
	{
		sky_test.test_ticks += dc_bench_now() - start;
		return TRUE;
	}
#ifdef HALO_DC_CAMPAIGN_SKY_VIEWS
	/* port: (phase CM4-V, D-CM4V, --campaign-sky-views) the slots for the game's local players, not always 4: a quarter
	at 1 view (13 -> 3.3 KB), made again when the count changes (co-op takes it to 2) */
	{
		short wanted = local_player_count();

		wanted = wanted < 1 ? 1 : wanted > SKY_VIEWS ? SKY_VIEWS : wanted;
		if (sky_test.slots != NULL && sky_test.slot_views != wanted)
		{
			free(sky_test.slots);
			sky_test.slots = NULL;
		}
		if (sky_test.slots == NULL)
			sky_test.slot_views = wanted;
	}
#define SKY_SLOT_VIEWS sky_test.slot_views
#else
#define SKY_SLOT_VIEWS SKY_VIEWS
#endif
#line 1797
	if (sky_test.slots == NULL)
	{
		long i, j;

		sky_test.slots = (struct sky_slot *)malloc(SKY_SLOT_VIEWS * SKY_SLOTS * sizeof(struct sky_slot));
		if (sky_test.slots == NULL)
		{
			sky_test.fallback++;
			return TRUE;
		}
		for (i = 0; i < SKY_SLOT_VIEWS * SKY_SLOTS; i++)
		{
			sky_test.slots[i].face = NONE;
			sky_test.slots[i].have_visible = FALSE;
			for (j = 0; j < SKY_BLOCKERS; j++)
				sky_test.slots[i].blockers[j] = NONE;
		}
	}
#ifdef HALO_DC_CAMPAIGN_SKY_VIEWS
	if (view >= sky_test.slot_views)
		view = 0;
#endif
#line 1815
	seen = FALSE;
	for (c = 0; c < candidate_count; c++)
	{
		if (candidates[c] == sky_test.last_face[(long)view])
		{
			long first = candidates[0];

			candidates[0] = candidates[c];
			candidates[c] = first;
			break;
		}
	}
	for (c = 0; c < candidate_count; c++)
	{
		if (!sky_face_hidden(view, candidates[c]))
		{
			sky_test.last_face[(long)view] = candidates[c];
			seen = TRUE;
			break;
		}
	}
	if (!seen)
	{
		sky_test.hidden++;
		sky_test.last_hidden = TRUE;
		sky_test.hidden_by_rays = TRUE;
	}
	sky_test.test_ticks += dc_bench_now() - start;
	return seen;
}

/* TRUE when the last dc_visibility_sky_seen was FALSE through the rays, not the walk */
boolean dc_visibility_sky_hidden_by_rays(void)
{
	return sky_test.hidden_by_rays;
}

#ifdef HALO_DC_SKY_COUNT
/* render_sky, after it drew the sky model in ticks (counting: the sky is drawn as today) */
void dc_sky_count_view(unsigned long long sky_ticks)
{
	sky_test.sky_ticks += sky_ticks;
	if (sky_test.last_hidden)
		sky_test.hidden_sky_ticks += sky_ticks;
	if (sky_test.views % 240 == 0)
	{
		printf("sky-count: sky_us=%llu hidden_sky_us=%llu\n", sky_test.sky_ticks, sky_test.hidden_sky_ticks);
	}
}
#endif

#endif
