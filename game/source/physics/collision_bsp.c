/*
COLLISION_BSP.C

symbols in this file:
00136C00 0060:
	_collision_surface_edge_count (0000)
00136C60 00e0:
	_collision_surface_polygon (0000)
00136D40 0030:
	_add_feature (0000)
00136D70 0050:
	_render_debug_collision_vertex (0000)
00136DC0 0080:
	_render_debug_collision_edge (0000)
00136E40 0070:
	_render_debug_collision_surface (0000)
00136EB0 0040:
	_render_debug_collision_bsp (0000)
00136EF0 0070:
	_collision_edge_length (0000)
00136F60 00e0:
	_collision_surface_perimeter (0000)
00137040 01a0:
	_collision_surface_area (0000)
001371E0 0050:
	_collision_surface_project_point2d (0000)
00137230 0100:
	_collision_surface_test_point2d (0000)
00137330 0230:
	_collision_surface_find_closest_point2d (0000)
00137560 01c0:
	_collision_surface_test_line2d (0000)
00137720 0370:
	_collision_surface_test_sphere (0000)
00137A90 0130:
	_code_00137a90 (0000)
00137BC0 00d0:
	_code_00137bc0 (0000)
00137C90 02a0:
	_code_00137c90 (0000)
00137F30 00a0:
	_bsp2d_test_sphere_recursive (0000)
00137FD0 0190:
	_code_00137fd0 (0000)
00138160 0210:
	_code_00138160 (0000)
00138370 0070:
	_collision_bsp_test_pill_new (0000)
001383E0 0320:
	_bsp3d_test_sphere_recursive (0000)
00138700 0320:
	_code_00138700 (0000)
00138A20 01e0:
	_code_00138a20 (0000)
00138C00 00d0:
	_collision_bsp_test_sphere (0000)
00138CD0 00f0:
	_collision_bsp_test_vector (0000)
00138DC0 0110:
	_code_00138dc0 (0000)
00138ED0 05e0:
	_code_00138ed0 (0000)
001394B0 0080:
	_collision_bsp_test_pill (0000)
0028AFF8 0033:
	??_C@_0DD@MEMDNOLF@point_count?$DMMAXIMUM_VERTICES_PER@ (0000)
0028B02C 0027:
	??_C@_0CH@BOKFNJDK@c?3?2halo?2SOURCE?2physics?2collision@ (0000)
0028B054 003e:
	??_C@_0DO@KILIPDDJ@data?9?$DOstack_depth?$DO?$DN0?5?$CG?$CG?5data?9?$DOst@ (0000)
0028B094 0004:
	__real@39000000 (0000)
00456EB0 0010:
	_collision_bsp_usage_times (0000)
*/

/* ---------- headers */

#include "cseries/cseries.h"
#include "cseries/errors.h" /* port: error */
#include "collision_bsp.h"
#include "collision_bsp_definitions.h"
#include "collision_usage.h"
#include "collisions.h"
#include "render/render_debug.h"
#include "physics/breakable_surfaces.h"
#include "scenario/scenario.h"
#include "tag_files/tag_groups.h"
#ifdef HALO_DC_PROBE_N146_COUNT
/* port: PROBE (phase N146, build.py --probe-define HALO_DC_PROBE_N146_COUNT; never a play build): the structure
bsp's and the objects' bsps' walks counted by kind (0 vector, 1 sphere, 2 point): queries, nodes entered, and the
nodes of each query's own prefix (the path from the root while no plane cuts the query's bounding sphere: the part a
walk started at the prefix's end would not enter) */
unsigned long halo_dc_n146_bsp[2][3][3];
long halo_dc_n146_kind = -1, halo_dc_n146_user = -1;
static long n146_prefix(struct collision_bsp const *bsp, real_point3d const *center, real radius)
{
	long node_index = 0, count = 0;

	while (!(node_index & LONG_MIN) && node_index < bsp->bsp3d.nodes.count && count < 256)
	{
		struct bsp3d_node const *node = TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.nodes, node_index, struct bsp3d_node);
		real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, node->plane_designator, real_plane3d);
		real distance = plane->n.i*center->x + plane->n.j*center->y + plane->n.k*center->z - plane->d;

		if (distance > radius) node_index = node->children[1];
		else if (distance < -radius) node_index = node->children[0];
		else break;
		count++;
	}
	return count;
}
unsigned long halo_dc_n146_users[3][2][3];
#define N146_QUERY(bsp, kind, center, radius) do { \
	int n146_s = (bsp) == global_collision_bsp ? 0 : 1; \
	if (!n146_s && (kind) < 2) { \
		int n146_u = global_current_collision_user_depth <= 0 ? 0 : \
			global_current_collision_users[global_current_collision_user_depth - 1] == _collision_user_bipeds ? 1 : \
			global_current_collision_users[global_current_collision_user_depth - 1] == _collision_user_limp_body_physics ? 2 : 0; \
		long n146_p = n146_prefix((bsp), (center), (radius)); \
		halo_dc_n146_users[n146_u][kind][0]++; halo_dc_n146_users[n146_u][kind][2] += n146_p; \
		halo_dc_n146_user = n146_u; } else halo_dc_n146_user = -1; \
	halo_dc_n146_bsp[n146_s][kind][0]++; \
	halo_dc_n146_bsp[n146_s][kind][2] += n146_prefix((bsp), (center), (radius)); \
	halo_dc_n146_kind = n146_s * 3 + (kind); } while (0)
#endif
#include <stdlib.h>
#include <string.h>
#ifdef HALO_DC_PROBE_N151_COUNT
/* port: PROBE (phase N151; collisions.c's counter): the nodes a ray's walks enter, and the rays cast here directly */
boolean n151_active(void);
void n151_node(int object_bsp);
void n151_begin(unsigned long site, unsigned long kind, unsigned long flags, void const *bsp,
	real_point3d const *point, real_vector3d const *vector, long ignore_object_index, real maximum_t);
void n151_end(boolean hit, unsigned long out);
#endif

/* port: phase N58's C (build.py --sphere-memo, or the A/B window of --small-wins-8-ab): collision_bsp_test_sphere is a
function of the bsp, the breakable surfaces' flags, the centre and the radius, and a standing biped asks it the same
question every tick: the last answers kept, found again by those inputs' bits. --sphere-memo-check runs the test again
at each reuse and compares */
#if defined(HALO_DC_SPHERE_MEMO) || defined(HALO_DC_SPHERE_MEMO_CHECK)
#define SPHERE_MEMO_BUILT 1
#define SPHERE_MEMO 1
#elif defined(HALO_DC_SMALL_WINS_8_AB)
#include "dc_bench.h"
#define SPHERE_MEMO_BUILT 1
#define SPHERE_MEMO DC_AB3(DC_AB3_SPHERE_MEMO)
#endif

/* port: N58's D (build.py --sphere-walk, or the A/B window of --opus-small-ab; an internal note): a
walking biped's sphere test answered from the recorded walk of a sphere SPHERE_WALK_MARGIN larger, while it stays inside
it: the record replayed with this sphere's arithmetic, in the tree's order, so its lists are the walk's word for word.
--sphere-walk-check walks from the root too and compares */
#if defined(HALO_DC_SPHERE_WALK) || defined(HALO_DC_SPHERE_WALK_CHECK)
#define SPHERE_WALK_BUILT 1
#define SPHERE_WALK 1
#elif defined(HALO_DC_OPUS_SMALL_AB)
#include "dc_bench.h"
#define SPHERE_WALK_BUILT 1
#define SPHERE_WALK DC_AB3(DC_AB3_SPHERE_WALK)
#endif

/* ---------- constants */

enum
{
	MAXIMUM_BSP3D_DEPTH = 128,
};

enum collision_surface_flags
{
	_collision_surface_two_sided_bit,
	_collision_surface_invisible_bit,
	_collision_surface_climbable_bit,
	_collision_surface_breakable_bit,
};

enum collision_leaf_flags
{
	_collision_leaf_contains_two_sided_bit,
};

enum contents
{
	_contents_unknown,
	_contents_empty,
	_contents_semi_empty,
	_contents_solid,
};

/* ---------- macros */

#define BSP3D_TEST_PILL_EPSILON (1.f/4096.f)
#define BSP2D_TEST_PILL_EPSILON (1.f/8192.f)

/* ---------- structures */

struct collision_bsp_test_pill_new_context
{
	struct collision_bsp const *bsp;
	short breakable_surface_count;
	short pad;
	byte const *breakable_surface_flags;
	real_point3d const *point;
	real_vector3d const *vector;
	real radius;
	real *t;
	real_vector3d *normal;
	long last_leaf_index;
	byte last_contents;
	byte pad2[3];
	long last_plane_designator;
	/* port: how many more of the bsp's nodes the test enters
	(collision_bsp3d_enter_node) */
	long nodes_left;
};

typedef char collision_bsp_test_pill_new_context_size_assert[
	sizeof(struct collision_bsp_test_pill_new_context) == 0x2C + 4 ? 1 : -1];

struct test_pill_data
{
	struct collision_bsp const *bsp;
	real_point3d const *point;
	real_vector3d const *vector;
	real radius;
	struct collision_bsp_test_pill_result *result;
	long stack_depth;
	long plane_stack[MAXIMUM_BSP3D_DEPTH];
	short projection_axis;
	boolean projection_sign;
	byte pad;
	real_point2d point2d;
	real_vector2d vector2d;
	/* port: how many more of the bsp's nodes, and of its bsp2d's in this
	bsp2d test, the test enters (collision_bsp3d_enter_node) */
	long nodes_left;
	long bsp2d_nodes_left;
};

typedef char collision_bsp_test_pill_context_size_assert[
	sizeof(struct test_pill_data) == 0x22C + 8 ? 1 : -1];

struct test_sphere_data
{
	struct collision_bsp const *bsp;
	short breakable_surface_count;
	short pad;
	byte const *breakable_surface_flags;
	real_point3d const *center;
	real radius;
	struct collision_bsp_test_sphere_result *result;
	long stack_depth;
	long plane_stack[MAXIMUM_BSP3D_DEPTH];
	short projection_axis;
	boolean projection_sign;
	byte pad2;
	real_point2d center2d;
	/* port: (as in test_pill_data) */
	long nodes_left;
	long bsp2d_nodes_left;
};

typedef char collision_bsp_test_sphere_context_size_assert[
	sizeof(struct test_sphere_data) == 0x228 + 8 ? 1 : -1];
typedef char collision_bsp_test_sphere_context_plane_stack_offset_assert[
	offsetof(struct test_sphere_data, plane_stack) == 0x1C ? 1 : -1];
typedef char collision_bsp_test_sphere_context_projection_axis_offset_assert[
	offsetof(struct test_sphere_data, projection_axis) == 0x21C ? 1 : -1];
typedef char collision_bsp_test_sphere_context_center2d_offset_assert[
	offsetof(struct test_sphere_data, center2d) == 0x220 ? 1 : -1];

struct collision_leaf
{
	word flags;
	short bsp2d_reference_count;
	long first_bsp2d_reference_index;
};

struct bsp2d_reference
{
	long plane_designator;
	long root_index;
};

typedef char collision_leaf_size_assert[
	sizeof(struct collision_leaf) == 0x08 ? 1 : -1];
typedef char bsp2d_reference_size_assert[
	sizeof(struct bsp2d_reference) == 0x08 ? 1 : -1];

struct collision_bsp_test_vector_context
{
	unsigned long flags;
	struct collision_bsp const *bsp;
	short breakable_surface_count;
	short pad;
	byte const *breakable_surface_flags;
	real_point3d const *point;
	real_vector3d const *vector;
	struct collision_bsp_test_vector_result *result;
	long last_leaf_index;
	byte last_contents;
	byte pad2[3];
	long last_plane_index;
	/* port: (as in collision_bsp_test_pill_new_context) */
	long nodes_left;
};

typedef char collision_bsp_test_vector_context_size_assert[
	sizeof(struct collision_bsp_test_vector_context) == 0x28 + 4 ? 1 : -1];

struct collision_bsp_usage_times
{
	LARGE_INTEGER vector;
	LARGE_INTEGER sphere;
};

/* ---------- prototypes */

static boolean collision_surface_test_point(
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	long surface_index,
	short projection,
	boolean sign,
	real_point2d const *point);
static boolean collision_bsp3d_enter_node(
	struct collision_bsp const *bsp,
	long node_index,
	short depth,
	long *nodes_left);
static boolean collision_bsp2d_enter_node(
	struct collision_bsp const *bsp,
	long node_index,
	short depth,
	long *nodes_left);
static boolean collision_bsp_valid_leaf(
	struct collision_bsp const *bsp,
	long leaf_index);
static boolean collision_bsp_test_pill_new_recursive(
	struct collision_bsp_test_pill_new_context *data,
	long node_index,
	real t0,
	real t1,
	short depth);
static long collision_leaf_test_vector(
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long leaf_index,
	long plane_index,
	real t,
	boolean test_surface);
#if (defined(HALO_DC_COLLISION_DESCENT) || defined(HALO_DC_PROBE_SW1)) && !defined(HALO_DC_PROBE_N146_CK)
/* port: SW1 (build.py --collision-descent): N146's CK, shipped as a switch, is the same code. HALO_DC_PROBE_SW1: the A/B
program has it in and a window selects it (dc_sw1_flags, DC_SW1_COLLISION) */
#define HALO_DC_PROBE_N146_CK 1
#if defined(HALO_DC_COLLISION_DESCENT_CHECK) && !defined(HALO_DC_PROBE_N146_CK_CHECK)
#define HALO_DC_PROBE_N146_CK_CHECK 1
#endif
#endif
#ifdef HALO_DC_PROBE_SW1
extern unsigned int dc_sw1_flags; /* (dc_bench.h: DC_SW1_COLLISION is bit 0) */
#endif
static boolean collision_bsp_test_vector_recursive(
	struct collision_bsp_test_vector_context *data,
	long node_index,
	real t0,
	real t1,
	short depth);
#ifdef HALO_DC_PROBE_N146_CK
static boolean collision_bsp_test_vector_loop(
	struct collision_bsp_test_vector_context *data,
	real t0,
	real t1);
#endif
static boolean sphere_test_vector(
	real_point3d const *center,
	real radius,
	real_point3d const *point,
	real_vector3d const *vector,
	real *t);
static boolean pill_test_vector(
	real_point3d const *base,
	real_vector3d const *edge,
	real radius,
	real_point3d const *point,
	real_vector3d const *vector,
	real *t,
	real *edge_t);
static boolean collision_surface_test_pill(
	struct test_pill_data *data,
	long surface_index);
static boolean bsp2d_test_pill_recursive(
	struct test_pill_data *data,
	long child_index,
	short depth);
static boolean bsp3d_test_pill_recursive(
	struct test_pill_data *data,
	long child_index,
	short depth);
static void add_feature(
	long *count,
	long *indices,
	long index);
static void collision_surface_test_sphere(
	struct test_sphere_data *data,
	long surface_index);
static void bsp2d_test_sphere_recursive(
	struct test_sphere_data *data,
	long child_index,
	short depth);
static void bsp3d_test_sphere_recursive(
	struct test_sphere_data *data,
	long node_index,
	short depth);
void render_debug_collision_edge(
	struct collision_bsp *bsp,
	long edge_index,
	real_matrix4x3 const *matrix,
	real_argb_color const *color);

/* ---------- globals */

static struct collision_bsp_usage_times collision_bsp_usage_times = { 0 };

/* port: whether a map's malformed collision bsp was reported (once each) */
static boolean warned_about_collision_surface_edges;
static boolean warned_about_collision_surface_index;
static boolean warned_about_collision_bsp_nodes;
static boolean warned_about_collision_bsp2d_nodes;
static boolean warned_about_collision_leaf;

/* ---------- public code */

/* port: a ring that leaves the bsp's edges, or does not close within
MAXIMUM_EDGES_PER_COLLISION_SURFACE edges (the most a surface has, and
what collision_surface_polygon's callers hold: the retail rings all close
within 3 to 8 edges), ends there */
boolean collision_surface_edge_ring_continues(
	struct collision_bsp const *bsp,
	long edge_index,
	short edge_count)
{
	if (edge_index >= 0 &&
		edge_index < bsp->edges.count &&
		edge_count < MAXIMUM_EDGES_PER_COLLISION_SURFACE)
	{
		return TRUE;
	}

	if (!warned_about_collision_surface_edges)
	{
		error(_error_silent, "a collision surface's edges are not a ring of at most %d of the bsp's",
			MAXIMUM_EDGES_PER_COLLISION_SURFACE);
		warned_about_collision_surface_edges = TRUE;
	}

	return FALSE;
}

boolean collision_bsp_valid_surface_index(
	struct collision_bsp const *bsp,
	long surface_index)
{
	if (surface_index >= 0 && surface_index < bsp->surfaces.count)
	{
		return TRUE;
	}

	if (!warned_about_collision_surface_index)
	{
		error(_error_silent, "collision surface #%ld is not one of the bsp's %ld",
			surface_index,
			bsp->surfaces.count);
		warned_about_collision_surface_index = TRUE;
	}

	return FALSE;
}

short collision_surface_edge_count(
	struct collision_bsp const *bsp,
	long surface_index)
{
	short edge_count = 0;
	struct collision_surface const *surface;
	long first_edge_index;
	long edge_index;

	/* port: a surface (from the map) that is no surface, or whose first
	edge is no edge, has none */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return 0;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	first_edge_index = surface->first_edge_index;
	edge_index = first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		return 0;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;

		edge_count++;
		edge_index = edge->edge_indices[reverse];
	}
	/* port: (and its ring ends as collision_surface_edge_ring_continues
	says) */
	while (edge_index != first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, edge_count));

	return edge_count;
}

short collision_surface_polygon(
	struct collision_bsp const *bsp,
	long surface_index,
	real_point3d *points)
{
	short point_count = 0;
	struct collision_surface const *surface;
	long first_edge_index;
	long edge_index;

	/* port: (as in collision_surface_edge_count: no more points than
	MAXIMUM_VERTICES_PER_COLLISION_SURFACE are written) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return 0;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	first_edge_index = surface->first_edge_index;
	edge_index = first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		return 0;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);

		match_assert(
			"c:\\halo\\SOURCE\\physics\\collision_bsp.c",
			0xe1,
			point_count<MAXIMUM_VERTICES_PER_COLLISION_SURFACE);

		points[point_count++] = vertex->point;
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, point_count));

	return point_count;
}

void render_debug_collision_vertex(
	struct collision_bsp *bsp,
	long vertex_index,
	real_matrix4x3 const *matrix,
	real scale,
	real_argb_color const *color)
{
	struct collision_vertex const *vertex;
	real_point3d const *point;
	real_point3d transformed_point;

	vertex = TAG_BLOCK_GET_ELEMENT(
		&bsp->vertices,
		vertex_index,
		struct collision_vertex);
	point = &vertex->point;

	if (matrix)
	{
		point = matrix4x3_transform_point(
			matrix,
			point,
			&transformed_point);
	}

	render_debug_point(TRUE, point, scale, color);

	return;
}

void render_debug_collision_edge(
	struct collision_bsp *bsp,
	long edge_index,
	real_matrix4x3 const *matrix,
	real_argb_color const *color)
{
	struct collision_edge const *edge;
	struct collision_vertex const *vertex0;
	struct collision_vertex const *vertex1;
	real_point3d const *point0;
	real_point3d const *point1;
	real_point3d transformed_point0;
	real_point3d transformed_point1;

	edge = TAG_BLOCK_GET_ELEMENT(
		&bsp->edges,
		edge_index,
		struct collision_edge);
	vertex0 = TAG_BLOCK_GET_ELEMENT(
		&bsp->vertices,
		edge->vertex_indices[0],
		struct collision_vertex);
	vertex1 = TAG_BLOCK_GET_ELEMENT(
		&bsp->vertices,
		edge->vertex_indices[1],
		struct collision_vertex);
	point0 = &vertex0->point;
	point1 = &vertex1->point;

	if (matrix)
	{
		point0 = matrix4x3_transform_point(
			matrix,
			point0,
			&transformed_point0);
		point1 = matrix4x3_transform_point(
			matrix,
			point1,
			&transformed_point1);
	}

	render_debug_line(TRUE, point0, point1, color);

	return;
}

void render_debug_collision_surface(
	struct collision_bsp *bsp,
	long surface_index,
	real_matrix4x3 const *matrix,
	real_argb_color const *color)
{
	struct collision_surface const *surface;
	long first_edge_index;
	long edge_index;
	short edge_count = 0;

	/* port: (as in collision_surface_edge_count) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	first_edge_index = surface->first_edge_index;
	edge_index = first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		return;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;

		render_debug_collision_edge(
			bsp,
			edge_index,
			matrix,
			color);
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));

	return;
}

void render_debug_collision_bsp(
	struct collision_bsp *bsp,
	real_matrix4x3 const *matrix)
{
	long edge_index;

	for (edge_index = 0; edge_index < bsp->edges.count; edge_index++)
	{
		render_debug_collision_edge(
			bsp,
			edge_index,
			matrix,
			global_real_argb_green);
	}

	return;
}

real collision_edge_length(
	struct collision_bsp const *bsp,
	long edge_index)
{
	struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
		&bsp->edges,
		edge_index,
		struct collision_edge);
	struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
		&bsp->vertices,
		edge->vertex_indices[0],
		struct collision_vertex);
	struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
		&bsp->vertices,
		edge->vertex_indices[1],
		struct collision_vertex);

	return distance3d(&vertex0->point, &vertex1->point);
}

real collision_surface_perimeter(
	struct collision_bsp const *bsp,
	long surface_index)
{
	real perimeter = 0.f;
	struct collision_surface const *surface;
	long first_edge_index;
	long edge_index;
	short edge_count = 0;

	/* port: (as in collision_surface_edge_count) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return 0.f;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	first_edge_index = surface->first_edge_index;
	edge_index = first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		return 0.f;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[!reverse],
			struct collision_vertex);

		perimeter += distance3d(&vertex0->point, &vertex1->point);
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));

	return perimeter;
}

real collision_surface_area(
	struct collision_bsp const *bsp,
	long surface_index)
{
	real_plane3d plane;
	real_vector3d p_vector;
	real_vector3d q_vector;
	real_vector3d cross;
	struct collision_vertex const *anchor;
	struct collision_vertex const *p;
	struct collision_vertex const *q;
	struct collision_surface const *surface;
	struct collision_edge const *edge;
	boolean reverse;
	boolean owner;
	real area = 0.f;
	long edge_index;
	short edge_count = 0;

	/* port: (as in collision_surface_edge_count) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return 0.f;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	if (!collision_surface_edge_ring_continues(bsp, surface->first_edge_index, 0))
	{
		return 0.f;
	}
	edge = TAG_BLOCK_GET_ELEMENT(
		&bsp->edges,
		surface->first_edge_index,
		struct collision_edge);
	reverse = edge->surface_indices[1] == surface_index;
	anchor = TAG_BLOCK_GET_ELEMENT(
		&bsp->vertices,
		edge->vertex_indices[reverse],
		struct collision_vertex);
	bsp3d_get_plane_from_designator(
		&bsp->bsp3d,
		surface->plane_designator,
		&plane);
	edge_index = edge->edge_indices[reverse];
	if (!collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count))
	{
		return 0.f;
	}
	edge = TAG_BLOCK_GET_ELEMENT(
		&bsp->edges,
		edge_index,
		struct collision_edge);
	owner = edge->surface_indices[1] == surface_index;
	reverse = owner;

	if (edge->edge_indices[reverse] != surface->first_edge_index)
	{
		do
		{
			p = TAG_BLOCK_GET_ELEMENT(
				&bsp->vertices,
				edge->vertex_indices[reverse],
				struct collision_vertex);
			q = TAG_BLOCK_GET_ELEMENT(
				&bsp->vertices,
				edge->vertex_indices[!owner],
				struct collision_vertex);
			vector_from_points3d(&anchor->point, &p->point, &p_vector);
			vector_from_points3d(&anchor->point, &q->point, &q_vector);
			cross_product3d(&p_vector, &q_vector, &cross);
			area += dot_product3d(&cross, &plane.n);

			edge_index = edge->edge_indices[reverse];
			if (!collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count))
			{
				break;
			}
			edge = TAG_BLOCK_GET_ELEMENT(
				&bsp->edges,
				edge_index,
				struct collision_edge);
			owner = edge->surface_indices[1] == surface_index;
			reverse = owner;
		}
		while (edge->edge_indices[reverse] != surface->first_edge_index);

		if (area > 0.f)
		{
			return area;
		}
	}

	return 0.f;
}

real_point3d *collision_surface_project_point2d(
	struct collision_bsp const *bsp,
	long surface_index,
	short projection,
	boolean sign,
	real_point2d const *point,
	real_point3d *result)
{
	struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(
		&bsp->bsp3d.planes,
		surface->plane_designator & LONG_MAX,
		real_plane3d);

	project_point2d(point, plane, projection, sign, result);
	return result;
}

boolean collision_surface_test_point2d(
	struct collision_bsp const *bsp,
	long surface_index,
	short projection,
	boolean sign,
	real_point2d const *point)
{
	struct collision_surface const *surface;
	long first_edge_index;
	long edge_index;
	short edge_count = 0;

	/* port: (as in collision_surface_edge_count: no point is in a surface
	that is no surface) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return FALSE;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	first_edge_index = surface->first_edge_index;
	edge_index = first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		return FALSE;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[!reverse],
			struct collision_vertex);
		real_point2d point0;
		real_point2d point1;
		real_vector2d vector0;
		real_vector2d vector1;

		project_point3d(&vertex0->point, projection, sign, &point0);
		project_point3d(&vertex1->point, projection, sign, &point1);
		vector_from_points2d(&point0, point, &vector0);
		vector_from_points2d(&point1, point, &vector1);

		if (cross_product2d(&vector0, &vector1) > 0.f)
		{
			return FALSE;
		}

		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));

	return TRUE;
}

boolean collision_surface_find_closest_point2d(
	struct collision_bsp const *bsp,
	long surface_index,
	short projection,
	boolean sign,
	real_point2d const *point,
	real_point2d *result)
{
	struct collision_surface const *surface;
	long first_edge_index;
	long edge_index;
	boolean previous_before;
	boolean previous_after;
	boolean first_before;
	boolean first_after;
	boolean before;
	boolean after;
	short edge_count = 0;

	/* port: (as in collision_surface_edge_count: the point is its own
	closest in a surface that is no surface) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		*result = *point;
		return TRUE;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	first_edge_index = surface->first_edge_index;
	edge_index = first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		*result = *point;
		return TRUE;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *origin = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);
		struct collision_vertex const *target = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[!reverse],
			struct collision_vertex);
		real_point2d origin2d;
		real_point2d target2d;
		real_vector2d edge_vector;
		real_vector2d point_vector;
		real dot;

		before = FALSE;
		after = FALSE;
		project_point3d(&origin->point, projection, sign, &origin2d);
		project_point3d(&target->point, projection, sign, &target2d);
		vector_from_points2d(&origin2d, point, &point_vector);
		vector_from_points2d(&origin2d, &target2d, &edge_vector);

		if (cross_product2d(&point_vector, &edge_vector) > 0.f)
		{
			dot = dot_product2d(&point_vector, &edge_vector);
			if (dot < 0.f)
			{
				before = TRUE;
			}
			else
			{
				real length_squared = magnitude_squared2d(&edge_vector);

				if (dot > length_squared)
				{
					after = TRUE;
				}
				else
				{
					point_from_line2d(
						&origin2d,
						&edge_vector,
						dot/length_squared,
						result);
					return FALSE;
				}
			}
		}

		if (edge_index != first_edge_index)
		{
			if ((previous_after && (before || !after)) ||
				(before && (previous_after || !previous_before)))
			{
				*result = origin2d;
				return FALSE;
			}
		}
		else
		{
			first_before = before;
			first_after = after;
		}

		previous_before = before;
		previous_after = after;
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));

	if ((after && (first_before || !first_after)) ||
		(first_before && (after || !before)))
	{
		/* port: the first edge (where a ring that closed ended; one that
		did not may end on no edge) */
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			first_edge_index,
			struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *origin = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);

		project_point3d(&origin->point, projection, sign, result);
		return FALSE;
	}

	*result = *point;
	return TRUE;
}

boolean collision_surface_test_line2d(
	struct collision_bsp const *bsp,
	long surface_index,
	short projection,
	boolean sign,
	real_point2d const *point,
	real_vector2d const *direction,
	struct collision_surface_test_line2d_result *result)
{
	struct collision_surface const *surface;
	long first_edge_index;
	long edge_index;
	short edge_count = 0;

	result->enter_t = REAL_MIN;
	result->enter_edge_index = NONE;
	result->enter_surface_index = NONE;
	result->exit_t = REAL_MAX;
	result->exit_edge_index = NONE;
	result->exit_surface_index = NONE;

	/* port: (as in collision_surface_edge_count: a line crosses no surface
	that is no surface) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return FALSE;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	first_edge_index = surface->first_edge_index;
	edge_index = first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		return FALSE;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[0],
			struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[1],
			struct collision_vertex);
		real_vector2d edge_vector;
		real_vector2d point_vector;
		volatile real edge_cross;
		real point_cross;

		edge_vector.i = vertex1->point.x-vertex0->point.x;
		edge_vector.j = vertex1->point.y-vertex0->point.y;
		point_vector.i = point->x-vertex0->point.x;
		point_vector.j = point->y-vertex0->point.y;
		edge_cross = cross_product2d(direction, &edge_vector);
		point_cross = cross_product2d(&edge_vector, &point_vector);

		if (edge_cross != 0.f)
		{
			point_cross /= edge_cross;
			if ((edge_cross < 0.f) != reverse)
			{
				if (point_cross > result->enter_t)
				{
					result->enter_t = point_cross;
					result->enter_edge_index = edge_index;
					result->enter_surface_index = edge->surface_indices[!reverse];
				}
			}
			else if (point_cross < result->exit_t)
			{
				result->exit_t = point_cross;
				result->exit_edge_index = edge_index;
				result->exit_surface_index = edge->surface_indices[!reverse];
			}
		}
		else if ((point_cross < 0.f) != reverse)
		{
			result->enter_t = REAL_MAX;
			result->enter_edge_index = edge_index;
			result->enter_surface_index = edge->surface_indices[!reverse];
			result->exit_t = REAL_MIN;
			result->exit_edge_index = edge_index;
			result->exit_surface_index = edge->surface_indices[!reverse];
		}

		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));

	return result->enter_t > result->exit_t;
}

boolean collision_bsp_test_pill_new(
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	real radius,
	real *t,
	real_vector3d *normal)
{
	struct collision_bsp_test_pill_new_context context;

	context.bsp = bsp;
	context.breakable_surface_count = breakable_surface_count;
	context.breakable_surface_flags = breakable_surface_flags;
	context.point = point;
	context.vector = vector;
	context.radius = radius;
	context.t = t;
	context.normal = normal;
	context.last_leaf_index = NONE;
	context.last_contents = _contents_unknown;
	context.last_plane_designator = NONE;
	/* port: (collision_bsp3d_enter_node) */
	context.nodes_left = bsp->bsp3d.nodes.count;
	*t = REAL_MAX;

	return collision_bsp_test_pill_new_recursive(&context, 0, 0.f, 1.f, 0);
}

boolean collision_bsp_test_pill(
	struct collision_bsp const *bsp,
	real_point3d const *point,
	real_vector3d const *vector,
	real radius,
	real maximum_t,
	struct collision_bsp_test_pill_result *result)
{
	struct test_pill_data context;

	context.bsp = bsp;
	context.point = point;
	context.vector = vector;
	context.radius = radius;
	context.result = result;
	context.stack_depth = 0;
	/* port: (collision_bsp3d_enter_node) */
	context.nodes_left = bsp->bsp3d.nodes.count;
	result->t = maximum_t < 0.f ? 0.f : maximum_t;
	result->leaf_count = 0;

	return bsp3d_test_pill_recursive(&context, 0, 0);
}

#ifdef SPHERE_MEMO_BUILT
enum
{
	SPHERE_MEMO_ENTRIES = 16,
	SPHERE_MEMO_LIST = 24, /* (an answer with a longer list is not kept) */
	SPHERE_MEMO_FLAG_WORDS = MAXIMUM_BREAKABLE_SURFACES_PER_MAP / 32,
};

struct sphere_memo
{
	struct collision_bsp const *bsp;
	short breakable_surface_count;
	short used;
	unsigned long flags[SPHERE_MEMO_FLAG_WORDS];
	unsigned long center[3];
	unsigned long radius;
	long surface_count, edge_count, vertex_count, leaf_count;
	long surfaces[SPHERE_MEMO_LIST];
	long edges[SPHERE_MEMO_LIST];
	long vertices[SPHERE_MEMO_LIST];
	long leaves[SPHERE_MEMO_LIST];
};

static struct sphere_memo sphere_memos[SPHERE_MEMO_ENTRIES];
static short sphere_memo_next;

void collision_bsp_sphere_memo_flush(
	void)
{
	memset(sphere_memos, 0, sizeof(sphere_memos));
}

static inline unsigned long sphere_memo_bits(
	real value)
{
	unsigned long bits;

	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

/* (the kept answer for these inputs, or NULL; KEY is filled either way for the answer to be kept) */
static struct sphere_memo *sphere_memo_find(
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	real_point3d const *center,
	real radius,
	struct sphere_memo *key)
{
	short words = (short)((breakable_surface_count + 31) >> 5);
	short entry, word;

	if (breakable_surface_count < 0 || words > SPHERE_MEMO_FLAG_WORDS || (words > 0 && breakable_surface_flags == NULL))
	{
		return NULL;
	}
	key->bsp = bsp;
	key->breakable_surface_count = breakable_surface_count;
	for (word = 0; word < SPHERE_MEMO_FLAG_WORDS; word++)
	{
		key->flags[word] = word < words ? ((unsigned long const *)breakable_surface_flags)[word] : 0;
	}
	key->center[0] = sphere_memo_bits(center->x);
	key->center[1] = sphere_memo_bits(center->y);
	key->center[2] = sphere_memo_bits(center->z);
	key->radius = sphere_memo_bits(radius);
	for (entry = 0; entry < SPHERE_MEMO_ENTRIES; entry++)
	{
		struct sphere_memo *memo = &sphere_memos[entry];

		if (memo->used && memo->bsp == bsp && memo->breakable_surface_count == breakable_surface_count &&
			memo->center[0] == key->center[0] && memo->center[1] == key->center[1] &&
			memo->center[2] == key->center[2] && memo->radius == key->radius &&
			memcmp(memo->flags, key->flags, words * sizeof(unsigned long)) == 0)
		{
			return memo;
		}
	}
	key->used = 2; /* (a key made: a miss to be kept) */
	return NULL;
}

static void sphere_memo_copy_out(
	struct sphere_memo const *memo,
	struct collision_bsp_test_sphere_result *result)
{
	result->surface_count = memo->surface_count;
	result->edge_count = memo->edge_count;
	result->vertex_count = memo->vertex_count;
	result->leaf_count = memo->leaf_count;
	memcpy(result->surface_indices, memo->surfaces, memo->surface_count * sizeof(long));
	memcpy(result->edge_indices, memo->edges, memo->edge_count * sizeof(long));
	memcpy(result->vertex_indices, memo->vertices, memo->vertex_count * sizeof(long));
	memcpy(result->leaf_indices, memo->leaves, memo->leaf_count * sizeof(long));
}

static void sphere_memo_keep(
	struct sphere_memo *key,
	struct collision_bsp_test_sphere_result const *result)
{
	struct sphere_memo *memo;

	if (result->surface_count > SPHERE_MEMO_LIST || result->edge_count > SPHERE_MEMO_LIST ||
		result->vertex_count > SPHERE_MEMO_LIST || result->leaf_count > SPHERE_MEMO_LIST)
	{
		return;
	}
	memo = &sphere_memos[sphere_memo_next];
	sphere_memo_next = (sphere_memo_next + 1) % SPHERE_MEMO_ENTRIES;
	*memo = *key;
	memo->used = 1;
	memo->surface_count = result->surface_count;
	memo->edge_count = result->edge_count;
	memo->vertex_count = result->vertex_count;
	memo->leaf_count = result->leaf_count;
	memcpy(memo->surfaces, result->surface_indices, result->surface_count * sizeof(long));
	memcpy(memo->edges, result->edge_indices, result->edge_count * sizeof(long));
	memcpy(memo->vertices, result->vertex_indices, result->vertex_count * sizeof(long));
	memcpy(memo->leaves, result->leaf_indices, result->leaf_count * sizeof(long));
}
#else
void collision_bsp_sphere_memo_flush(
	void)
{
}
#endif

#ifdef SPHERE_WALK_BUILT
/* (N58 D: the larger sphere's walk, recorded in the tree's order: a node
both of whose sides it reached (its plane, and its two sides' lengths), a
leaf (its index and the references whose plane is on its path's stack,
each with the stack places that hold it and its bsp2d walk), a bsp2d node
both of whose sides it reached, and a surface whose tests it passed (its
vertices and edges the larger sphere touches, in its ring's order). A
node the larger sphere was on one side of is not recorded: a sphere inside
it by SPHERE_WALK_SLACK is on the same side.) */
enum
{
	SPHERE_WALK_ENTRIES = 4, /* (a biped's each, at 4 views: replaced nearest first) */
	SPHERE_WALK_WORDS = 1536, /* (the longest in the CTF game walking, 1,407) */
	SPHERE_WALK_PLACES = 32, /* (a path with more planes on its stack is not kept) */
	SPHERE_WALK_FLAG_WORDS = MAXIMUM_BREAKABLE_SURFACES_PER_MAP / 32,

	_sphere_walk_node3 = 0, /* plane designator, plane (4 words), first side's length, second's */
	_sphere_walk_leaf,      /* leaf index, references */
	_sphere_walk_reference, /* the stack places holding its plane (a bit each), its designator, plane (4 words), its
	                           walk's length */
	_sphere_walk_node2,     /* plane (3 words), first side's length, second's */
	_sphere_walk_surface,   /* surface index, vertices, edges; the vertices; the edges (edge, vertex 0, vertex 1) */
};
#define SPHERE_WALK_MARGIN 0.25f
#define SPHERE_WALK_SLACK (1.0f / 64.0f)

struct sphere_walk
{
	struct collision_bsp const *bsp;
	short breakable_surface_count;
	short used;
	unsigned long flags[SPHERE_WALK_FLAG_WORDS];
	real_point3d center;
	real radius;
	long length;
	unsigned long words[SPHERE_WALK_WORDS];
};

static struct sphere_walk sphere_walks[SPHERE_WALK_ENTRIES];
#ifdef HALO_DC_SPHERE_WALK_CHECK
static unsigned long sphere_walk_kept, sphere_walk_made, sphere_walk_long, sphere_walk_longest, sphere_walk_differences;
#endif

struct sphere_walk_record
{
	struct test_sphere_data data; /* (the larger sphere's; its result unused) */
	unsigned long *words;
	long length;
	boolean failed;
};

void collision_bsp_sphere_walk_flush(
	void)
{
	short entry;

	for (entry = 0; entry < SPHERE_WALK_ENTRIES; entry++)
		sphere_walks[entry].used = 0;
}

static inline unsigned long sphere_walk_bits(
	real value)
{
	unsigned long bits;

	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

static inline real sphere_walk_real(
	unsigned long bits)
{
	real value;

	memcpy(&value, &bits, sizeof(value));
	return value;
}

static inline long sphere_walk_put(
	struct sphere_walk_record *record,
	unsigned long word)
{
	if (record->length < SPHERE_WALK_WORDS)
		record->words[record->length] = word;
	else
		record->failed = TRUE;
	return record->length++;
}

static inline void sphere_walk_set(
	struct sphere_walk_record *record,
	long at,
	unsigned long word)
{
	if (at < SPHERE_WALK_WORDS)
		record->words[at] = word;
}

static void sphere_walk_record_surface(
	struct sphere_walk_record *record,
	long surface_index)
{
	struct test_sphere_data *data = &record->data;
	struct collision_surface const *surface;
	long edge_index, at;
	real radius_squared;
	short edge_count;
	unsigned long vertices = 0, edges = 0;

	if (!collision_bsp_valid_surface_index(data->bsp, surface_index))
		return;
	surface = TAG_BLOCK_GET_ELEMENT(&data->bsp->surfaces, surface_index, struct collision_surface);
	if (!collision_surface_edge_ring_continues(data->bsp, surface->first_edge_index, 0))
		return;
	if (TEST_FLAG(surface->flags, _collision_surface_breakable_bit) &&
		surface->breakable_surface_index < data->breakable_surface_count &&
		!BIT_VECTOR_TEST_FLAG((long const *)data->breakable_surface_flags, surface->breakable_surface_index))
	{
		return;
	}
	sphere_walk_put(record, _sphere_walk_surface);
	sphere_walk_put(record, (unsigned long)surface_index);
	at = sphere_walk_put(record, 0);
	sphere_walk_put(record, 0);

	radius_squared = data->radius * data->radius;
	edge_index = surface->first_edge_index;
	edge_count = 0;
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&data->bsp->edges, edge_index, struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		long vertex_index = edge->vertex_indices[reverse];
		struct collision_vertex const *vertex = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices, vertex_index,
			struct collision_vertex);
		real delta_x = vertex->point.x - data->center->x;
		real delta_y = vertex->point.y - data->center->y;
		real delta_z = vertex->point.z - data->center->z;

		if (delta_x * delta_x + delta_y * delta_y + delta_z * delta_z <= radius_squared)
		{
			sphere_walk_put(record, (unsigned long)vertex_index);
			vertices++;
		}
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(data->bsp, edge_index, ++edge_count));

	edge_index = surface->first_edge_index;
	edge_count = 0;
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&data->bsp->edges, edge_index, struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices,
			edge->vertex_indices[reverse], struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices,
			edge->vertex_indices[!reverse], struct collision_vertex);
		real_vector3d edge_vector;

		vector_from_points3d(&vertex0->point, &vertex1->point, &edge_vector);
		if (fast_vector_intersects_sphere(&vertex0->point, &edge_vector, data->center, data->radius))
		{
			sphere_walk_put(record, (unsigned long)edge_index);
			sphere_walk_put(record, (unsigned long)edge->vertex_indices[reverse]);
			sphere_walk_put(record, (unsigned long)edge->vertex_indices[!reverse]);
			edges++;
		}
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(data->bsp, edge_index, ++edge_count));
	sphere_walk_set(record, at, vertices);
	sphere_walk_set(record, at + 1, edges);
}

static void sphere_walk_record2(
	struct sphere_walk_record *record,
	long child_index,
	short depth)
{
	struct test_sphere_data *data = &record->data;

	while (!(child_index & LONG_MIN))
	{
		struct bsp2d_node const *node;
		real distance;
		boolean reaches_first_child;
		boolean reaches_second_child;

		if (!collision_bsp2d_enter_node(data->bsp, child_index, depth++, &data->bsp2d_nodes_left))
		{
			record->failed = TRUE;
			return;
		}
		node = TAG_BLOCK_GET_ELEMENT(&data->bsp->bsp2d.nodes, child_index, struct bsp2d_node);
		distance = plane2d_distance_to_point(&node->plane, &data->center2d);
		reaches_first_child = distance <= data->radius;
		reaches_second_child = distance >= -data->radius;
		if (reaches_first_child && reaches_second_child)
		{
			long at;

			sphere_walk_put(record, _sphere_walk_node2);
			sphere_walk_put(record, sphere_walk_bits(node->plane.n.i));
			sphere_walk_put(record, sphere_walk_bits(node->plane.n.j));
			sphere_walk_put(record, sphere_walk_bits(node->plane.d));
			at = sphere_walk_put(record, 0);
			sphere_walk_put(record, 0);
			sphere_walk_record2(record, node->child_indices[0], depth);
			sphere_walk_set(record, at, (unsigned long)(record->length - at - 2));
			sphere_walk_record2(record, node->child_indices[1], depth);
			sphere_walk_set(record, at + 1,
				(unsigned long)(record->length - at - 2 - (long)record->words[at < SPHERE_WALK_WORDS ? at : 0]));
			return;
		}
		child_index = node->child_indices[reaches_first_child ? 0 : 1];
	}
	sphere_walk_record_surface(record, child_index & LONG_MAX);
}

/* (the projection of a reference's plane, as bsp3d_test_sphere_recursive makes it) */
static void sphere_walk_project(
	struct test_sphere_data *data,
	long plane_designator,
	real_plane3d const *plane)
{
	real plane_distance = -plane3d_distance_to_point(plane, data->center);
	real_point3d center_projected_on_plane;
	real absolute_i;
	real absolute_j;
	real absolute_k;
	short projection;

	center_projected_on_plane.x = plane->n.i * plane_distance + data->center->x;
	center_projected_on_plane.y = plane->n.j * plane_distance + data->center->y;
	center_projected_on_plane.z = plane->n.k * plane_distance + data->center->z;
	absolute_i = fabs(plane->n.i);
	absolute_j = fabs(plane->n.j);
	absolute_k = fabs(plane->n.k);
	if (absolute_k >= absolute_j && absolute_k >= absolute_i)
		projection = _z;
	else
		projection = absolute_j >= absolute_i ? _y : _x;
	data->projection_axis = projection;
	data->projection_sign = projection_sign_from_vector3d(&plane->n, projection) !=
		(plane_designator & LONG_MIN ? TRUE : FALSE);
	project_point3d(&center_projected_on_plane, data->projection_axis, data->projection_sign, &data->center2d);
}

/* (collision_surface_test_sphere's last test, for a surface none of whose features the sphere touches: the
projected centre inside its edges) */
static boolean sphere_walk_inside(
	struct test_sphere_data const *data,
	long surface_index)
{
	struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(&data->bsp->surfaces, surface_index,
		struct collision_surface);
	long edge_index = surface->first_edge_index;
	short edge_count = 0;

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&data->bsp->edges, edge_index, struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices,
			edge->vertex_indices[reverse], struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices,
			edge->vertex_indices[!reverse], struct collision_vertex);
		real_point2d point0;
		real_point2d point1;
		real_vector2d vector0;
		real_vector2d vector1;

		project_point3d(&vertex0->point, data->projection_axis, data->projection_sign, &point0);
		project_point3d(&vertex1->point, data->projection_axis, data->projection_sign, &point1);
		vector_from_points2d(&data->center2d, &point0, &vector0);
		vector_from_points2d(&data->center2d, &point1, &vector1);
		if (cross_product2d(&vector0, &vector1) < 0.f)
			return FALSE;
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(data->bsp, edge_index, ++edge_count));
	return TRUE;
}

static void sphere_walk_record3(
	struct sphere_walk_record *record,
	long node_index,
	short depth)
{
	struct test_sphere_data *data = &record->data;

	while (!(node_index & LONG_MIN))
	{
		struct bsp3d_node const *node;
		real_plane3d const *plane;
		real distance;
		boolean reaches_second_child;
		boolean child_index;

		if (!collision_bsp3d_enter_node(data->bsp, node_index, depth++, &data->nodes_left))
		{
			record->failed = TRUE;
			return;
		}
		node = TAG_BLOCK_GET_ELEMENT(&data->bsp->bsp3d.nodes, node_index, struct bsp3d_node);
		plane = TAG_BLOCK_GET_ELEMENT(&data->bsp->bsp3d.planes, node->plane_designator, real_plane3d);
		distance = plane3d_distance_to_point(plane, data->center);
		reaches_second_child = distance < data->radius;
		child_index = distance > -data->radius;
		if (child_index && reaches_second_child)
		{
			long at;

			if (data->stack_depth >= SPHERE_WALK_PLACES)
			{
				record->failed = TRUE;
				return;
			}
			sphere_walk_put(record, _sphere_walk_node3);
			sphere_walk_put(record, (unsigned long)node->plane_designator);
			sphere_walk_put(record, sphere_walk_bits(plane->n.i));
			sphere_walk_put(record, sphere_walk_bits(plane->n.j));
			sphere_walk_put(record, sphere_walk_bits(plane->n.k));
			sphere_walk_put(record, sphere_walk_bits(plane->d));
			at = sphere_walk_put(record, 0);
			sphere_walk_put(record, 0);
			data->plane_stack[data->stack_depth++] = node->plane_designator | LONG_MIN;
			sphere_walk_record3(record, node->children[0], depth);
			data->stack_depth--;
			sphere_walk_set(record, at, (unsigned long)(record->length - at - 2));
			data->plane_stack[data->stack_depth++] = node->plane_designator & LONG_MAX;
			sphere_walk_record3(record, node->children[1], depth);
			data->stack_depth--;
			sphere_walk_set(record, at + 1,
				(unsigned long)(record->length - at - 2 - (long)record->words[at < SPHERE_WALK_WORDS ? at : 0]));
			return;
		}
		node_index = node->children[child_index];
	}

	if (node_index != NONE && collision_bsp_valid_leaf(data->bsp, node_index & LONG_MAX))
	{
		long leaf_index = node_index & LONG_MAX;
		struct collision_leaf const *leaf = TAG_BLOCK_GET_ELEMENT(&data->bsp->leaves, leaf_index, struct collision_leaf);
		long reference_index, at;
		unsigned long references = 0;

		sphere_walk_put(record, _sphere_walk_leaf);
		sphere_walk_put(record, (unsigned long)leaf_index);
		at = sphere_walk_put(record, 0);
		for (reference_index = leaf->first_bsp2d_reference_index;
			reference_index < leaf->first_bsp2d_reference_index + leaf->bsp2d_reference_count;
			reference_index++)
		{
			struct bsp2d_reference const *reference = TAG_BLOCK_GET_ELEMENT(&data->bsp->bsp2d_references,
				reference_index, struct bsp2d_reference);
			real_plane3d const *plane;
			unsigned long places = 0;
			short stack_index;
			long length_at;

			for (stack_index = 0; stack_index < data->stack_depth; stack_index++)
			{
				if (data->plane_stack[stack_index] == reference->plane_designator)
					places |= 1UL << stack_index;
			}
			if (!places)
				continue;
			references++;
			plane = TAG_BLOCK_GET_ELEMENT(&data->bsp->bsp3d.planes, reference->plane_designator & LONG_MAX,
				real_plane3d);
			sphere_walk_put(record, _sphere_walk_reference);
			sphere_walk_put(record, places);
			sphere_walk_put(record, (unsigned long)reference->plane_designator);
			sphere_walk_put(record, sphere_walk_bits(plane->n.i));
			sphere_walk_put(record, sphere_walk_bits(plane->n.j));
			sphere_walk_put(record, sphere_walk_bits(plane->n.k));
			sphere_walk_put(record, sphere_walk_bits(plane->d));
			length_at = sphere_walk_put(record, 0);
			sphere_walk_project(data, reference->plane_designator, plane);
			data->bsp2d_nodes_left = data->bsp->bsp2d.nodes.count;
			sphere_walk_record2(record, reference->root_index, 0);
			sphere_walk_set(record, length_at, (unsigned long)(record->length - length_at - 1));
		}
		sphere_walk_set(record, at, references);
	}
}

static void sphere_walk_replay_surface(
	struct test_sphere_data *data,
	unsigned long const *words)
{
	long surface_index = (long)words[1];
	unsigned long vertex_count = words[2], edge_count = words[3], index;
	unsigned long const *vertices = words + 4;
	unsigned long const *edges = vertices + vertex_count;
	real radius_squared = data->radius * data->radius;
	boolean hit_feature = FALSE;

	for (index = 0; index < vertex_count; index++)
	{
		struct collision_vertex const *vertex = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices, (long)vertices[index],
			struct collision_vertex);
		real delta_x = vertex->point.x - data->center->x;
		real delta_y = vertex->point.y - data->center->y;
		real delta_z = vertex->point.z - data->center->z;
		real distance_squared = delta_x * delta_x + delta_y * delta_y + delta_z * delta_z;

		if (distance_squared <= radius_squared)
		{
			add_feature(&data->result->vertex_count, data->result->vertex_indices, (long)vertices[index]);
			hit_feature = TRUE;
		}
	}
	for (index = 0; index < edge_count; index++)
	{
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices,
			(long)edges[3 * index + 1], struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(&data->bsp->vertices,
			(long)edges[3 * index + 2], struct collision_vertex);
		real_vector3d edge_vector;

		vector_from_points3d(&vertex0->point, &vertex1->point, &edge_vector);
		if (fast_vector_intersects_sphere(&vertex0->point, &edge_vector, data->center, data->radius))
		{
			add_feature(&data->result->edge_count, data->result->edge_indices, (long)edges[3 * index]);
			hit_feature = TRUE;
		}
	}
	if (!hit_feature && !sphere_walk_inside(data, surface_index))
		return;
	add_feature(&data->result->surface_count, data->result->surface_indices, surface_index);
}

/* (a recorded element and what follows it to LENGTH words) */
static void sphere_walk_replay2(
	struct test_sphere_data *data,
	unsigned long const *words,
	long length)
{
	while (length > 0)
	{
		if (words[0] == _sphere_walk_surface)
		{
			sphere_walk_replay_surface(data, words);
			return;
		}
		else
		{
			real_plane2d plane;
			long first_length = (long)words[4], second_length = (long)words[5];
			real distance;

			plane.n.i = sphere_walk_real(words[1]);
			plane.n.j = sphere_walk_real(words[2]);
			plane.d = sphere_walk_real(words[3]);
			distance = plane2d_distance_to_point(&plane, &data->center2d);
			if (distance <= data->radius)
				sphere_walk_replay2(data, words + 6, first_length);
			if (!(distance >= -data->radius))
				return;
			words += 6 + first_length;
			length = second_length;
		}
	}
}

static void sphere_walk_replay3(
	struct test_sphere_data *data,
	unsigned long const *words,
	long length,
	unsigned long present,
	short place)
{
	while (length > 0)
	{
		if (words[0] == _sphere_walk_node3)
		{
			real_plane3d plane;
			long first_length = (long)words[6], second_length = (long)words[7];
			real distance;
			boolean reaches_second_child;
			boolean child_index;

			plane.n.i = sphere_walk_real(words[2]);
			plane.n.j = sphere_walk_real(words[3]);
			plane.n.k = sphere_walk_real(words[4]);
			plane.d = sphere_walk_real(words[5]);
			distance = plane3d_distance_to_point(&plane, data->center);
			reaches_second_child = distance < data->radius;
			child_index = distance > -data->radius;
			if (child_index && reaches_second_child)
			{
				sphere_walk_replay3(data, words + 8, first_length, present | 1UL << place, place + 1);
				sphere_walk_replay3(data, words + 8 + first_length, second_length, present | 1UL << place, place + 1);
				return;
			}
			if (child_index)
			{
				words += 8 + first_length;
				length = second_length;
			}
			else
			{
				words += 8;
				length = first_length;
			}
			place++;
		}
		else
		{
			unsigned long references = words[2], reference;

			if (data->result->leaf_count < 256)
			{
				data->result->leaf_indices[data->result->leaf_count] = (long)words[1];
				data->result->leaf_count++;
			}
			words += 3;
			for (reference = 0; reference < references; reference++)
			{
				long walk_length = (long)words[7];

				if (words[1] & present)
				{
					real_plane3d plane;

					plane.n.i = sphere_walk_real(words[3]);
					plane.n.j = sphere_walk_real(words[4]);
					plane.n.k = sphere_walk_real(words[5]);
					plane.d = sphere_walk_real(words[6]);
					sphere_walk_project(data, (long)words[2], &plane);
					sphere_walk_replay2(data, words + 8, walk_length);
				}
				words += 8 + walk_length;
			}
			return;
		}
	}
}

/* the walk of a kept larger sphere this one is inside, or one recorded for it, replayed into data->result; FALSE:
none kept (the walk is the caller's) */
static boolean sphere_walk_answer(
	struct test_sphere_data *data)
{
	struct sphere_walk *walk = NULL;
	struct sphere_walk *nearest = NULL;
	real nearest_distance_squared = 0.0f;
	short words = (short)((data->breakable_surface_count + 31) >> 5);
	short entry, word;

	if (data->breakable_surface_count < 0 || words > SPHERE_WALK_FLAG_WORDS ||
		(words > 0 && data->breakable_surface_flags == NULL))
	{
		return FALSE;
	}
	for (entry = 0; entry < SPHERE_WALK_ENTRIES; entry++)
	{
		struct sphere_walk *kept = &sphere_walks[entry];
		real delta_x, delta_y, delta_z, distance_squared;

		if (!kept->used)
		{
			nearest = kept;
			nearest_distance_squared = -1.0f;
			continue;
		}
		delta_x = data->center->x - kept->center.x;
		delta_y = data->center->y - kept->center.y;
		delta_z = data->center->z - kept->center.z;
		distance_squared = delta_x * delta_x + delta_y * delta_y + delta_z * delta_z;
		if (!nearest || (nearest_distance_squared >= 0.0f && distance_squared < nearest_distance_squared))
		{
			nearest = kept;
			nearest_distance_squared = distance_squared;
		}
		if (kept->bsp != data->bsp || kept->breakable_surface_count != data->breakable_surface_count ||
			(words > 0 && memcmp(kept->flags, data->breakable_surface_flags, words * sizeof(unsigned long)) != 0))
		{
			continue;
		}
		if (square_root(distance_squared) + data->radius + SPHERE_WALK_SLACK <=
			kept->radius)
		{
			walk = kept;
#ifdef HALO_DC_SPHERE_WALK_CHECK
			sphere_walk_kept++;
#endif
			break;
		}
	}
	if (!walk)
	{
		struct sphere_walk_record record;

		/* (an empty entry, or the nearest: this biped's last, most likely) */
		walk = nearest;
		walk->used = 0;
		record.data = *data;
		record.data.radius = data->radius + SPHERE_WALK_MARGIN;
		record.data.stack_depth = 0;
		record.data.nodes_left = data->bsp->bsp3d.nodes.count;
		record.words = walk->words;
		record.length = 0;
		record.failed = FALSE;
		sphere_walk_record3(&record, 0, 0);
#ifdef HALO_DC_SPHERE_WALK_CHECK
		if ((unsigned long)record.length > sphere_walk_longest)
			sphere_walk_longest = (unsigned long)record.length;
		sphere_walk_long += record.failed;
		sphere_walk_made += !record.failed;
#endif
		if (record.failed)
			return FALSE;
		walk->bsp = data->bsp;
		walk->breakable_surface_count = data->breakable_surface_count;
		for (word = 0; word < SPHERE_WALK_FLAG_WORDS; word++)
			walk->flags[word] = word < words ? ((unsigned long const *)data->breakable_surface_flags)[word] : 0;
		walk->center = *data->center;
		walk->radius = record.data.radius;
		walk->length = record.length;
		walk->used = 1;
	}
	sphere_walk_replay3(data, walk->words, walk->length, 0, 0);
	return TRUE;
}
#else
void collision_bsp_sphere_walk_flush(
	void)
{
}
#endif

boolean collision_bsp_test_sphere(
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	real_point3d const *center,
	real radius,
	struct collision_bsp_test_sphere_result *result)
{
	struct test_sphere_data context;
	short collision_function = 6 + (bsp == global_collision_bsp);
#ifdef SPHERE_MEMO_BUILT
	struct sphere_memo key;
	struct sphere_memo *kept = NULL;

	key.used = 0;
	if (SPHERE_MEMO)
	{
		kept = sphere_memo_find(bsp, breakable_surface_count, breakable_surface_flags, center, radius, &key);
		if (kept != NULL)
		{
#ifdef HALO_DC_SPHERE_MEMO_CHECK
			{
				static unsigned long reused, differences;
				static struct collision_bsp_test_sphere_result fresh;
				struct test_sphere_data check;

				check.bsp = bsp;
				check.breakable_surface_count = breakable_surface_count;
				check.breakable_surface_flags = breakable_surface_flags;
				check.center = center;
				check.radius = radius;
				check.result = &fresh;
				check.stack_depth = 0;
				check.nodes_left = bsp->bsp3d.nodes.count;
				fresh.leaf_count = fresh.surface_count = fresh.edge_count = fresh.vertex_count = 0;
				bsp3d_test_sphere_recursive(&check, 0, 0);
				if ((fresh.surface_count != kept->surface_count || fresh.edge_count != kept->edge_count ||
					fresh.vertex_count != kept->vertex_count || fresh.leaf_count != kept->leaf_count ||
					memcmp(fresh.surface_indices, kept->surfaces, kept->surface_count * sizeof(long)) != 0 ||
					memcmp(fresh.edge_indices, kept->edges, kept->edge_count * sizeof(long)) != 0 ||
					memcmp(fresh.vertex_indices, kept->vertices, kept->vertex_count * sizeof(long)) != 0 ||
					memcmp(fresh.leaf_indices, kept->leaves, kept->leaf_count * sizeof(long)) != 0) && differences++ < 8)
				{
					printf("sphere-memo: DIFFERENCE for a kept answer\n");
				}
				if (++reused % 200 == 1)
				{
					printf("sphere-memo: %lu answers reused, %lu differences\n", reused, differences);
				}
			}
#endif
			sphere_memo_copy_out(kept, result);
			return result->surface_count > 0 || result->edge_count > 0;
		}
	}
#endif

	collision_log_usage(collision_function);
	collision_log_start_time(&collision_bsp_usage_times.sphere);

	context.bsp = bsp;
	context.breakable_surface_count = breakable_surface_count;
	context.breakable_surface_flags = breakable_surface_flags;
	context.center = center;
	context.radius = radius;
	context.result = result;
	context.stack_depth = 0;
	/* port: (collision_bsp3d_enter_node) */
	context.nodes_left = bsp->bsp3d.nodes.count;
	result->leaf_count = 0;
	result->surface_count = 0;
	result->edge_count = 0;
	result->vertex_count = 0;

#ifdef SPHERE_WALK_BUILT
	/* (a biped's, of the structure: what walks; a vehicle's mass points and the rest go as they went) */
	if (SPHERE_WALK && bsp == global_collision_bsp && global_current_collision_user_depth > 0 &&
		global_current_collision_users[global_current_collision_user_depth - 1] == _collision_user_bipeds &&
		sphere_walk_answer(&context))
	{
#ifdef HALO_DC_SPHERE_WALK_CHECK
		static struct collision_bsp_test_sphere_result fresh;
		struct test_sphere_data check = context;

		check.result = &fresh;
		check.stack_depth = 0;
		check.nodes_left = bsp->bsp3d.nodes.count;
		fresh.leaf_count = fresh.surface_count = fresh.edge_count = fresh.vertex_count = 0;
		bsp3d_test_sphere_recursive(&check, 0, 0);
		if ((fresh.surface_count != result->surface_count || fresh.edge_count != result->edge_count ||
			fresh.vertex_count != result->vertex_count || fresh.leaf_count != result->leaf_count ||
			memcmp(fresh.surface_indices, result->surface_indices, result->surface_count * sizeof(long)) != 0 ||
			memcmp(fresh.edge_indices, result->edge_indices, result->edge_count * sizeof(long)) != 0 ||
			memcmp(fresh.vertex_indices, result->vertex_indices, result->vertex_count * sizeof(long)) != 0 ||
			memcmp(fresh.leaf_indices, result->leaf_indices, result->leaf_count * sizeof(long)) != 0) &&
			sphere_walk_differences++ < 8)
		{
			printf("sphere-walk: DIFFERENCE: %ld %ld %ld %ld features and leaves, not %ld %ld %ld %ld\n",
				result->vertex_count, result->edge_count, result->surface_count, result->leaf_count, fresh.vertex_count,
				fresh.edge_count, fresh.surface_count, fresh.leaf_count);
		}
		if (!((sphere_walk_kept + sphere_walk_made) & 255))
		{
			printf("sphere-walk: %lu answers from a kept walk, %lu walks recorded (%lu too long, the longest %lu "
				"words); %lu differences\n", sphere_walk_kept, sphere_walk_made, sphere_walk_long, sphere_walk_longest,
				sphere_walk_differences);
		}
#endif
	}
	else
#endif
#ifdef HALO_DC_PROBE_N146_COUNT
	N146_QUERY(bsp, 1, center, radius);
#endif
	bsp3d_test_sphere_recursive(&context, 0, 0);
#ifdef HALO_DC_PROBE_N146_COUNT
	halo_dc_n146_kind = -1;
	halo_dc_n146_user = -1;
#endif
	collision_log_end_time(
		collision_function,
		collision_bsp_usage_times.sphere.QuadPart);
#ifdef SPHERE_MEMO_BUILT
	if (key.used == 2)
	{
		sphere_memo_keep(&key, result);
	}
#endif

	return result->surface_count > 0 || result->edge_count > 0;
}

boolean collision_bsp_test_vector(
	unsigned long flags,
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	real maximum_t,
	struct collision_bsp_test_vector_result *result)
{
	struct collision_bsp_test_vector_context context;
	short collision_function = 4 + (bsp == global_collision_bsp);
	boolean return_value;
	real t;

	collision_log_usage(collision_function);
	collision_log_start_time(&collision_bsp_usage_times.vector);

	context.flags = flags;
	context.bsp = bsp;
	context.breakable_surface_count = breakable_surface_count;
	context.breakable_surface_flags = breakable_surface_flags;
	context.point = point;
	context.vector = vector;
	context.result = result;
	result->t = maximum_t < 0.f ? 0.f : maximum_t;
	context.last_leaf_index = NONE;
	context.last_plane_index = NONE;
	result->leaf_count = 0;
	context.last_contents = _contents_unknown;
	/* port: (collision_bsp3d_enter_node) */
	context.nodes_left = bsp->bsp3d.nodes.count;

	t = PIN(maximum_t, 0.f, 1.f);
#ifdef HALO_DC_PROBE_N151_COUNT
	boolean n151_outer = !n151_active();

	if (n151_outer)
		n151_begin((unsigned long)__builtin_return_address(0), 1, flags, bsp, point, vector, NONE, maximum_t);
#endif
#ifdef HALO_DC_PROBE_N146_COUNT
	{
		real_point3d n146_center;
		real n146_radius = 0.5f * t * square_root(vector->i * vector->i + vector->j * vector->j + vector->k * vector->k);

		n146_center.x = point->x + 0.5f * t * vector->i;
		n146_center.y = point->y + 0.5f * t * vector->j;
		n146_center.z = point->z + 0.5f * t * vector->k;
		N146_QUERY(bsp, 0, &n146_center, n146_radius * 1.0001f + 0.0001f);
	}
#endif
#if defined(HALO_DC_PROBE_N146_CK_CHECK)
	{
		static struct collision_bsp_test_vector_result ck_fresh;
		static unsigned long ck_tests, ck_differ;
		struct collision_bsp_test_vector_context ck_context = context;
		boolean ck_value;

		ck_fresh = *result;
		ck_context.result = &ck_fresh;
		ck_value = collision_bsp_test_vector_loop(&ck_context, 0.f, t);
		return_value = collision_bsp_test_vector_recursive(&context, 0, 0.f, t, 0);
		ck_tests++;
		if (ck_value != return_value || ck_context.nodes_left != context.nodes_left ||
			ck_context.last_leaf_index != context.last_leaf_index || ck_context.last_contents != context.last_contents ||
			ck_context.last_plane_index != context.last_plane_index ||
			memcmp(&ck_fresh, result, offsetof(struct collision_bsp_test_vector_result, leaf_indices) +
				(result->leaf_count > 0 ? (result->leaf_count < 256 ? result->leaf_count : 256) : 0) * sizeof(long)) != 0)
		{
			if (ck_differ++ < 8)
				printf("halo: n146 ck: DIFFERENCE (value %d/%d, t %f/%f, leaves %ld/%ld)\n", (int)ck_value,
					(int)return_value, (double)ck_fresh.t, (double)result->t, ck_fresh.leaf_count, result->leaf_count);
		}
		if (!(ck_tests % 20000))
			printf("halo: n146 ck: %lu tests compared, %lu differ\n", ck_tests, ck_differ);
	}
#elif defined(HALO_DC_PROBE_N146_CK)
#ifdef HALO_DC_PROBE_SW1
	return_value = (dc_sw1_flags & 1u) ? collision_bsp_test_vector_loop(&context, 0.f, t) :
		collision_bsp_test_vector_recursive(&context, 0, 0.f, t, 0);
#else
	return_value = collision_bsp_test_vector_loop(&context, 0.f, t);
#endif
#else
	return_value = collision_bsp_test_vector_recursive(&context, 0, 0.f, t, 0);
#endif
#ifdef HALO_DC_PROBE_N146_COUNT
	halo_dc_n146_kind = -1;
	halo_dc_n146_user = -1;
#endif
	collision_log_end_time(
		collision_function,
		collision_bsp_usage_times.vector.QuadPart);
#ifdef HALO_DC_PROBE_N151_COUNT
	if (n151_outer)
	{
		unsigned long out = (unsigned long)return_value * 2654435761UL;
		unsigned char const *p = (unsigned char const *)&result->t;
		unsigned long i;

		for (i = 0; i < sizeof(result->t); i++)
			out = (out ^ p[i]) * 16777619UL;
		out ^= (unsigned long)result->surface_index * 40503UL ^ (unsigned long)result->leaf_count << 20;
		n151_end(return_value, out);
	}
#endif

	return return_value;
}

/* port: phase N17's object occlusion test (render_objects.c): whether a
surface that stopped a ray from the eye to a point still stops the ray from
the eye's new place to the point's. The surface faces the ray and the
segment crosses its plane within the polygon: what collision_bsp_test_vector
finds of a front-facing surface, without the tree. Surfaces the test looks
through (two-sided, invisible, breakable) block nothing */
boolean collision_bsp_surface_blocks_segment(
	struct collision_bsp const *bsp,
	long surface_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct collision_surface const *surface;
	real_plane3d const *plane;
	real_plane3d facing;
	real distance;
	real dot;
	real t;
	real absolute_i, absolute_j, absolute_k;
	short projection;
	boolean projection_sign;
	boolean negated;
	real_point3d hit_point;
	real_point2d point2d;

	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return FALSE;
	}
	surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface);
	if (TEST_FLAG(surface->flags, _collision_surface_two_sided_bit) ||
		TEST_FLAG(surface->flags, _collision_surface_invisible_bit) ||
		TEST_FLAG(surface->flags, _collision_surface_breakable_bit) ||
		(surface->plane_designator & LONG_MAX) >= bsp->bsp3d.planes.count)
	{
		return FALSE;
	}
	plane = TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, surface->plane_designator & LONG_MAX, real_plane3d);
	negated = (surface->plane_designator & LONG_MIN) ? TRUE : FALSE;
	facing = *plane;
	if (negated)
	{
		plane3d_negate(&facing, &facing);
	}
	distance = plane3d_distance_to_point(&facing, point);
	dot = dot_product3d(&facing.n, vector);
	if (distance < 0.f || dot >= 0.f)
	{
		return FALSE;
	}
	t = -(distance / dot);
	if (t > 1.f)
	{
		return FALSE;
	}
	absolute_i = fabs(plane->n.i);
	absolute_j = fabs(plane->n.j);
	absolute_k = fabs(plane->n.k);
	if (absolute_k >= absolute_j && absolute_k >= absolute_i)
		projection = _z;
	else
		projection = absolute_j >= absolute_i ? _y : _x;
	projection_sign = projection_sign_from_vector3d(&plane->n, projection) != negated;
	hit_point.x = vector->i*t + point->x;
	hit_point.y = vector->j*t + point->y;
	hit_point.z = vector->k*t + point->z;
	project_point3d(&hit_point, projection, projection_sign, &point2d);

	return collision_surface_test_point(bsp, 0, NULL, surface_index, projection, projection_sign, &point2d);
}

/* port: phase N17's blocker checks (render_objects.c): collision_bsp_surface_blocks_segment with the surface's plane and
polygon kept in a table of its own, made the first time the surface blocks a ray: the test reads the surface's flags, plane,
edge ring and vertices through the tag blocks each time (about 870 cycles a check, 252 a view in a capture-the-flag
game), where the kept copy is read from one record. The same operations in the same order on the same numbers: the
same answer for every segment (--occlusion-blockers-check compares them on every call). A surface of more than
COMPACT_BLOCKER_EDGES edges, or one whose ring the original would stop early, goes to the original */
enum
{
	COMPACT_BLOCKER_EDGES = 6,
	COMPACT_BLOCKER_ENTRIES = 256,
	_compact_blocker_unmade = 0,
	_compact_blocker_blocks_nothing,
	_compact_blocker_kept,
	_compact_blocker_original,
};

struct compact_blocker
{
	long surface_index;
	short state;
	short projection;
	short projection_sign;
	short edge_count;
	real_plane3d facing;
	real_point2d points[COMPACT_BLOCKER_EDGES];
	real_vector2d vectors[COMPACT_BLOCKER_EDGES];
};

static struct
{
	struct collision_bsp const *bsp;
	struct compact_blocker *entries;
} compact_blockers;
#ifdef HALO_DC_TAG_TAIL_ARENA
#include "dc_tag_tail.h" /* port: (phase TB) the map's arena */
#endif

static void collision_bsp_compact_blocker_make(
	struct collision_bsp const *bsp,
	long surface_index,
	struct compact_blocker *blocker)
{
	struct collision_surface const *surface;
	real_plane3d const *plane;
	real absolute_i, absolute_j, absolute_k;
	boolean negated;
	long edge_index;
	short edge_count = 0;

	blocker->surface_index = surface_index;
	blocker->edge_count = 0;
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		blocker->state = _compact_blocker_blocks_nothing;
		return;
	}
	surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface);
	if (TEST_FLAG(surface->flags, _collision_surface_two_sided_bit) ||
		TEST_FLAG(surface->flags, _collision_surface_invisible_bit) ||
		TEST_FLAG(surface->flags, _collision_surface_breakable_bit) ||
		(surface->plane_designator & LONG_MAX) >= bsp->bsp3d.planes.count)
	{
		blocker->state = _compact_blocker_blocks_nothing;
		return;
	}
	plane = TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, surface->plane_designator & LONG_MAX, real_plane3d);
	negated = (surface->plane_designator & LONG_MIN) ? TRUE : FALSE;
	blocker->facing = *plane;
	if (negated)
	{
		plane3d_negate(&blocker->facing, &blocker->facing);
	}
	absolute_i = fabs(plane->n.i);
	absolute_j = fabs(plane->n.j);
	absolute_k = fabs(plane->n.k);
	if (absolute_k >= absolute_j && absolute_k >= absolute_i)
		blocker->projection = _z;
	else
		blocker->projection = absolute_j >= absolute_i ? _y : _x;
	/* (projection_sign_from_vector3d(...) != negated, written out: that expression stored into a short made a value
	other than 0 or 1 here, and the projection read global_projection3d_mappings out of its bounds) */
	blocker->projection_sign = (plane->n.n[blocker->projection] > 0.f) ? 1 : 0;
	if (negated)
	{
		blocker->projection_sign ^= 1;
	}

	/* (collision_surface_test_point's walk: the original stops at once for a ring that does not start, and
	leaves the loop as satisfied where it stops early) */
	if (!collision_surface_edge_ring_continues(bsp, surface->first_edge_index, 0))
	{
		blocker->state = _compact_blocker_blocks_nothing;
		return;
	}
	edge_index = surface->first_edge_index;
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index, struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[reverse],
			struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[!reverse],
			struct collision_vertex);
		real_point2d point1;

		if (blocker->edge_count == COMPACT_BLOCKER_EDGES)
		{
			blocker->state = _compact_blocker_original;
			return;
		}
		project_point3d(&vertex0->point, blocker->projection, blocker->projection_sign, &blocker->points[blocker->edge_count]);
		project_point3d(&vertex1->point, blocker->projection, blocker->projection_sign, &point1);
		vector_from_points2d(&blocker->points[blocker->edge_count], &point1, &blocker->vectors[blocker->edge_count]);
		blocker->edge_count++;
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));
	blocker->state = _compact_blocker_kept;
}

#if defined(HALO_DC_TAG_TAIL_ARENA) || defined(HALO_DC_CAMPAIGN_BSP_FORGET)
/* port: (phase TB) the table let go with the map's materials (dc_native_materials_close), made again at the next map's
first test: it is keyed by the BSP's address, which the next map's may share */
void collision_bsp_compact_blockers_forget(
	void)
{
#ifdef HALO_DC_TAG_TAIL_ARENA
	dc_map_free(compact_blockers.entries);
#else
	/* (the campaign program keeps the heap: its table is malloc's, and the game's free is not for NULL: a BSP that
	unloads before any collision test has no table) */
	if (compact_blockers.entries)
		free(compact_blockers.entries);
#endif
	compact_blockers.entries = NULL;
	compact_blockers.bsp = NULL;
}
#endif

/* the compact blocker for SURFACE_INDEX, made if it is not there; NULL where the table cannot be had */
static struct compact_blocker *compact_blocker_get(
	struct collision_bsp const *bsp,
	long surface_index)
{
	struct compact_blocker *blocker;

	if (compact_blockers.bsp != bsp || compact_blockers.entries == NULL)
	{
		if (compact_blockers.entries == NULL)
		{
#ifdef HALO_DC_TAG_TAIL_ARENA
			/* port: (phase TB) in the map's arena, let go with the map (collision_bsp_compact_blockers_forget) */
			compact_blockers.entries = (struct compact_blocker *)dc_map_malloc(COMPACT_BLOCKER_ENTRIES * sizeof(struct compact_blocker));
#else
			compact_blockers.entries = (struct compact_blocker *)malloc(COMPACT_BLOCKER_ENTRIES * sizeof(struct compact_blocker));
#endif
			if (compact_blockers.entries == NULL)
			{
				return NULL;
			}
		}
		memset(compact_blockers.entries, 0, COMPACT_BLOCKER_ENTRIES * sizeof(struct compact_blocker));
		compact_blockers.bsp = bsp;
	}
	blocker = &compact_blockers.entries[(unsigned long)surface_index & (COMPACT_BLOCKER_ENTRIES - 1)];
	if (blocker->state == _compact_blocker_unmade || blocker->surface_index != surface_index)
	{
		collision_bsp_compact_blocker_make(bsp, surface_index, blocker);
	}
	return blocker;
}

static inline boolean compact_blocker_blocks(
	struct collision_bsp const *bsp,
	struct compact_blocker const *blocker,
	long surface_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	real distance, dot, t;
	real_point3d hit_point;
	real_point2d point2d;
	short edge;

	if (blocker->state == _compact_blocker_blocks_nothing)
	{
		return FALSE;
	}
	if (blocker->state == _compact_blocker_original)
	{
		return collision_bsp_surface_blocks_segment(bsp, surface_index, point, vector);
	}
	distance = plane3d_distance_to_point(&blocker->facing, point);
	dot = dot_product3d(&blocker->facing.n, vector);
	if (distance < 0.f || dot >= 0.f)
	{
		return FALSE;
	}
	t = -(distance / dot);
	if (t > 1.f)
	{
		return FALSE;
	}
	hit_point.x = vector->i*t + point->x;
	hit_point.y = vector->j*t + point->y;
	hit_point.z = vector->k*t + point->z;
	project_point3d(&hit_point, blocker->projection, blocker->projection_sign, &point2d);
	for (edge = 0; edge < blocker->edge_count; edge++)
	{
		real_vector2d vector0;

		vector_from_points2d(&blocker->points[edge], &point2d, &vector0);
		if (cross_product2d(&vector0, &blocker->vectors[edge]) > 0.f)
		{
			return FALSE;
		}
	}
	return TRUE;
}

boolean collision_bsp_blocker_blocks_segment(
	struct collision_bsp const *bsp,
	long surface_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct compact_blocker *blocker = compact_blocker_get(bsp, surface_index);

	if (blocker == NULL)
	{
		return collision_bsp_surface_blocks_segment(bsp, surface_index, point, vector);
	}
	return compact_blocker_blocks(bsp, blocker, surface_index, point, vector);
}

#if defined(HALO_DC_OCCLUSION_CONE) || defined(HALO_DC_OCCLUSION_CONE_CHECK)
/* port: --occlusion-cone (phase N159, N157's CT): the sphere's cone from the eye inside the surface's kept polygon. The occlusion test's
samples lie in the sphere and its segments end at 0.99 of the way, so their ends lie in the sphere (eye + 0.99 (centre
- eye), 0.99 radius): wholly behind the facing plane with the eye in front, and inside every plane through the eye and
an edge of the convex polygon, each segment crosses the plane inside the polygon (compact_blocker_blocks' TRUE). A
margin of 1% and 1 mm keeps rounding out of it; FALSE is "not decided", the samples are tried as before */
boolean collision_bsp_blocker_hides_sphere(
	struct collision_bsp const *bsp,
	long surface_index,
	real_point3d const *eye,
	real_point3d const *center,
	real radius)
{
	struct compact_blocker *blocker = compact_blocker_get(bsp, surface_index);
	real_point3d corners[COMPACT_BLOCKER_EDGES], c99;
	real_vector3d to_c, to_g;
	real r99, distance;
	short k, count, p, m0, m1;

	if (blocker == NULL || blocker->state != _compact_blocker_kept || blocker->edge_count < 3)
		return FALSE;
	c99.x = eye->x + 0.99f * (center->x - eye->x);
	c99.y = eye->y + 0.99f * (center->y - eye->y);
	c99.z = eye->z + 0.99f * (center->z - eye->z);
	r99 = 0.99f * radius * 1.01f + 0.001f;
	if (plane3d_distance_to_point(&blocker->facing, eye) <= 0.f)
		return FALSE;
	distance = plane3d_distance_to_point(&blocker->facing, &c99);
	if (distance > -r99)
		return FALSE;
	count = blocker->edge_count;
	p = blocker->projection;
	m0 = global_projection3d_mappings[p][blocker->projection_sign][0];
	m1 = global_projection3d_mappings[p][blocker->projection_sign][1];
	to_g.i = to_g.j = to_g.k = 0.f;
	for (k = 0; k < count; k++)
	{
		real_point3d *corner = &corners[k];

		corner->n[m0] = blocker->points[k].x;
		corner->n[m1] = blocker->points[k].y;
		corner->n[p] = (blocker->facing.d - blocker->facing.n.n[m0] * blocker->points[k].x -
			blocker->facing.n.n[m1] * blocker->points[k].y) / blocker->facing.n.n[p];
		to_g.i += corner->x - eye->x;
		to_g.j += corner->y - eye->y;
		to_g.k += corner->z - eye->z;
	}
	to_c.i = c99.x - eye->x;
	to_c.j = c99.y - eye->y;
	to_c.k = c99.z - eye->z;
	for (k = 0; k < count; k++)
	{
		real_point3d const *a = &corners[k], *b = &corners[k + 1 < count ? k + 1 : 0];
		real ai = a->x - eye->x, aj = a->y - eye->y, ak = a->z - eye->z;
		real bi = b->x - eye->x, bj = b->y - eye->y, bk = b->z - eye->z;
		real ni = aj * bk - ak * bj, nj = ak * bi - ai * bk, nk = ai * bj - aj * bi;
		real side = ni * to_g.i + nj * to_g.j + nk * to_g.k;
		real reach = ni * to_c.i + nj * to_c.j + nk * to_c.k;

		if (side < 0.f)
			reach = -reach;
		if (reach <= 0.f || reach * reach < r99 * r99 * (ni * ni + nj * nj + nk * nk))
			return FALSE;
	}
	return TRUE;
}
#endif

#if defined(HALO_DC_OCCLUSION_BATCH) || defined(HALO_DC_OCCLUSION_BATCH_CHECK) || defined(HALO_DC_SMALL_WINS_7_AB)
/* port: --occlusion-batch: the compact blocker looked up once for an object's samples (NULL: the table cannot be
had), then tested as many times; the same arithmetic as collision_bsp_blocker_blocks_segment */
struct compact_blocker const *collision_bsp_blocker_get(
	struct collision_bsp const *bsp,
	long surface_index)
{
	return compact_blocker_get(bsp, surface_index);
}

boolean collision_bsp_blocker_entry_blocks_segment(
	struct collision_bsp const *bsp,
	struct compact_blocker const *blocker,
	long surface_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	/* (the entry may have been remade for another surface since it was had: the full path then) */
	if (blocker->state == _compact_blocker_unmade || blocker->surface_index != surface_index ||
		compact_blockers.bsp != bsp)
	{
		return collision_bsp_blocker_blocks_segment(bsp, surface_index, point, vector);
	}
	return compact_blocker_blocks(bsp, blocker, surface_index, point, vector);
}
#endif

#if defined(HALO_DC_OCCLUSION_STATS) || defined(HALO_DC_OCCLUSION_BATCH) || defined(HALO_DC_OCCLUSION_BATCH_CHECK) || \
	defined(HALO_DC_SMALL_WINS_7_AB)
long collision_bsp_neighbour_blocks_segment(
	struct collision_bsp const *bsp,
	long surface_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct collision_surface const *surface;
	long edge_index;
	short edge_count = 0;

	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return NONE;
	}
	surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface);
	edge_index = surface->first_edge_index;
	if (!collision_surface_edge_ring_continues(bsp, edge_index, 0))
	{
		return NONE;
	}
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index, struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		long other = edge->surface_indices[!reverse];

		if (other != NONE && other != surface_index && collision_bsp_blocker_blocks_segment(bsp, other, point, vector))
		{
			return other;
		}
		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));

	return NONE;
}
#endif

#ifdef HALO_DC_OCCLUSION_BLOCKERS_CHECK
/* the check build's account of a difference: what the kept copy holds and what the original computes, as bits
(printf's floats are not trusted on this target) */
static unsigned long blocker_bits(real value)
{
	unsigned long bits;

	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

void collision_bsp_blocker_describe(
	struct collision_bsp const *bsp,
	long surface_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct compact_blocker *blocker = &compact_blockers.entries[(unsigned long)surface_index & (COMPACT_BLOCKER_ENTRIES - 1)];
	struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(&bsp->surfaces, surface_index, struct collision_surface);
	real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, surface->plane_designator & LONG_MAX, real_plane3d);
	boolean negated = (surface->plane_designator & LONG_MIN) ? TRUE : FALSE;
	real_plane3d facing = *plane;
	real distance, dot, t;
	short projection;
	boolean sign;
	real_point3d hit;
	real_point2d point2d, kept2d;
	long edge_index = surface->first_edge_index;
	short n = 0;
	boolean original_sign_expression;

	if (negated)
		plane3d_negate(&facing, &facing);
	distance = plane3d_distance_to_point(&facing, point);
	dot = dot_product3d(&facing.n, vector);
	t = -(distance / dot);
	if (fabs(plane->n.k) >= fabs(plane->n.j) && fabs(plane->n.k) >= fabs(plane->n.i))
		projection = _z;
	else
		projection = fabs(plane->n.j) >= fabs(plane->n.i) ? _y : _x;
	original_sign_expression = projection_sign_from_vector3d(&plane->n, projection);
	sign = projection_sign_from_vector3d(&plane->n, projection) != negated;
	hit.x = vector->i*t + point->x;
	hit.y = vector->j*t + point->y;
	hit.z = vector->k*t + point->z;
	project_point3d(&hit, projection, sign, &point2d);
	project_point3d(&hit, blocker->projection, blocker->projection_sign, &kept2d);
	printf("blockers: surface %ld flags %lx designator %lx | original: distance %lx dot %lx t %lx projection %d sign %lu negated %lu raw %lu point2d %lx %lx | kept2d %lx %lx\n",
		surface_index, (unsigned long)surface->flags, (unsigned long)surface->plane_designator, blocker_bits(distance),
		blocker_bits(dot), blocker_bits(t), (int)projection, (unsigned long)sign, (unsigned long)negated,
		(unsigned long)original_sign_expression, blocker_bits(point2d.x), blocker_bits(point2d.y), blocker_bits(kept2d.x),
		blocker_bits(kept2d.y));
	printf("blockers: kept state %d edges %d projection %d sign %lu\n", (int)blocker->state, (int)blocker->edge_count,
		(int)blocker->projection, (unsigned long)blocker->projection_sign);
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(&bsp->edges, edge_index, struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *v0 = TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[reverse], struct collision_vertex);
		struct collision_vertex const *v1 = TAG_BLOCK_GET_ELEMENT(&bsp->vertices, edge->vertex_indices[!reverse], struct collision_vertex);
		real_point2d p0, p1;
		real_vector2d a, b;

		project_point3d(&v0->point, projection, sign, &p0);
		project_point3d(&v1->point, projection, sign, &p1);
		vector_from_points2d(&p0, &point2d, &a);
		vector_from_points2d(&p0, &p1, &b);
		printf("blockers: edge %d original p0 %lx %lx p1 %lx %lx cross %lx | kept p0 %lx %lx vec %lx %lx\n", (int)n,
			blocker_bits(p0.x), blocker_bits(p0.y), blocker_bits(p1.x), blocker_bits(p1.y), blocker_bits(cross_product2d(&a, &b)),
			n < blocker->edge_count ? blocker_bits(blocker->points[n].x) : 0UL,
			n < blocker->edge_count ? blocker_bits(blocker->points[n].y) : 0UL,
			n < blocker->edge_count ? blocker_bits(blocker->vectors[n].i) : 0UL,
			n < blocker->edge_count ? blocker_bits(blocker->vectors[n].j) : 0UL);
		edge_index = edge->edge_indices[reverse];
		n++;
	}
	while (edge_index != surface->first_edge_index && n < 12);
}
#endif

/* ---------- private code */

/* port: whether a test may enter a node (from the map) `depth` nodes deep
in the bsp3d. One that is no node, deeper than the plane stacks hold
(MAXIMUM_BSP3D_TRAVERSAL_DEPTH: the retail bsps are at most 66 deep), or
past `nodes_left` (the bsp's node count when the test begins: a test enters
each node of a tree at most once, so nodes that make no tree, a cycle or a
node with two parents, would make it never end) ends the test there. The
retail bsps are all trees */
static boolean collision_bsp3d_enter_node(
	struct collision_bsp const *bsp,
	long node_index,
	short depth,
	long *nodes_left)
{
	if (node_index < bsp->bsp3d.nodes.count &&
		depth < MAXIMUM_BSP3D_TRAVERSAL_DEPTH &&
		--*nodes_left >= 0)
	{
#ifdef HALO_DC_PROBE_N151_COUNT
		n151_node(bsp != global_collision_bsp);
#endif
#ifdef HALO_DC_PROBE_N146_COUNT
		if (halo_dc_n146_kind >= 0)
			halo_dc_n146_bsp[halo_dc_n146_kind / 3][halo_dc_n146_kind % 3][1]++;
		if (halo_dc_n146_user >= 0)
			halo_dc_n146_users[halo_dc_n146_user][halo_dc_n146_kind % 3][1]++;
#endif
		return TRUE;
	}

	if (!warned_about_collision_bsp_nodes)
	{
		error(_error_silent, "a collision bsp's nodes are not a tree of its nodes at most %d deep",
			MAXIMUM_BSP3D_TRAVERSAL_DEPTH);
		warned_about_collision_bsp_nodes = TRUE;
	}

	return FALSE;
}

/* port: (as collision_bsp3d_enter_node, in a bsp2d of the bsp, at most
MAXIMUM_BSP2D_TRAVERSAL_DEPTH deep, where the retail bsp2ds are at most 8:
`nodes_left` is the bsp2d's node count when a bsp2d test begins) */
static boolean collision_bsp2d_enter_node(
	struct collision_bsp const *bsp,
	long node_index,
	short depth,
	long *nodes_left)
{
	if (node_index < bsp->bsp2d.nodes.count &&
		depth < MAXIMUM_BSP2D_TRAVERSAL_DEPTH &&
		--*nodes_left >= 0)
	{
		return TRUE;
	}

	if (!warned_about_collision_bsp2d_nodes)
	{
		error(_error_silent, "a collision bsp's bsp2d nodes are not a tree of its nodes at most %d deep",
			MAXIMUM_BSP2D_TRAVERSAL_DEPTH);
		warned_about_collision_bsp2d_nodes = TRUE;
	}

	return FALSE;
}

/* port: whether a leaf (from the map) is one of the bsp's, whose bsp2d
references are all the bsp's (a test skips one that is not) */
static boolean collision_bsp_valid_leaf(
	struct collision_bsp const *bsp,
	long leaf_index)
{
	struct collision_leaf const *leaf;

	if (leaf_index >= 0 && leaf_index < bsp->leaves.count)
	{
		leaf = TAG_BLOCK_GET_ELEMENT(
			&bsp->leaves,
			leaf_index,
			struct collision_leaf);
		/* (one with no references may name none: NONE) */
		if (leaf->bsp2d_reference_count == 0 ||
			(leaf->first_bsp2d_reference_index >= 0 &&
			leaf->bsp2d_reference_count > 0 &&
			leaf->first_bsp2d_reference_index <=
				bsp->bsp2d_references.count - leaf->bsp2d_reference_count))
		{
			return TRUE;
		}
	}

	if (!warned_about_collision_leaf)
	{
		error(_error_silent, "collision leaf #%ld is not one of the bsp's %ld, or its references are not the bsp's",
			leaf_index,
			bsp->leaves.count);
		warned_about_collision_leaf = TRUE;
	}

	return FALSE;
}

static void add_feature(
	long *count,
	long *indices,
	long index)
{
	short feature_index;

	for (feature_index = 0; feature_index < *count; feature_index++)
	{
		if (indices[feature_index] == index)
			return;
	}

	if (*count < 256)
	{
		indices[*count] = index;
		(*count)++;
	}

	return;
}

static void collision_surface_test_sphere(
	struct test_sphere_data *data,
	long surface_index)
{
	struct collision_surface const *surface;
	byte breakable_surface_index;
	long edge_index;
	real radius_squared;
	boolean hit_feature = FALSE;
	short edge_count;

	/* port: (as in collision_surface_edge_count: a sphere touches no
	surface that is no surface) */
	if (!collision_bsp_valid_surface_index(data->bsp, surface_index))
	{
		return;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&data->bsp->surfaces,
		surface_index,
		struct collision_surface);
	if (!collision_surface_edge_ring_continues(data->bsp, surface->first_edge_index, 0))
	{
		return;
	}

	if (TEST_FLAG(surface->flags, _collision_surface_breakable_bit))
	{
		breakable_surface_index = surface->breakable_surface_index;
		if (breakable_surface_index < data->breakable_surface_count &&
			!BIT_VECTOR_TEST_FLAG(
				(long const *)data->breakable_surface_flags,
				breakable_surface_index))
		{
			return;
		}
	}

	radius_squared = data->radius * data->radius;
	edge_index = surface->first_edge_index;
	edge_count = 0;
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->edges,
			edge_index,
			struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		long vertex_index = edge->vertex_indices[reverse];
		struct collision_vertex const *vertex = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->vertices,
			vertex_index,
			struct collision_vertex);
		real delta_x = vertex->point.x - data->center->x;
		real delta_y = vertex->point.y - data->center->y;
		real delta_z = vertex->point.z - data->center->z;
		real distance_squared =
			delta_x * delta_x +
			delta_y * delta_y +
			delta_z * delta_z;

		if (distance_squared <= radius_squared)
		{
			add_feature(
				&data->result->vertex_count,
				data->result->vertex_indices,
				vertex_index);
			hit_feature = TRUE;
		}

		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(data->bsp, edge_index, ++edge_count));

	edge_index = surface->first_edge_index;
	edge_count = 0;
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->edges,
			edge_index,
			struct collision_edge);
		boolean reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->vertices,
			edge->vertex_indices[!reverse],
			struct collision_vertex);
		real_vector3d edge_vector;

		vector_from_points3d(&vertex0->point, &vertex1->point, &edge_vector);
		if (fast_vector_intersects_sphere(
			&vertex0->point,
			&edge_vector,
			data->center,
			data->radius))
		{
			add_feature(
				&data->result->edge_count,
				data->result->edge_indices,
				edge_index);
			hit_feature = TRUE;
		}

		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(data->bsp, edge_index, ++edge_count));

	if (!hit_feature)
	{
		edge_index = surface->first_edge_index;
		edge_count = 0;
		do
		{
			struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
				&data->bsp->edges,
				edge_index,
				struct collision_edge);
			boolean reverse = edge->surface_indices[1] == surface_index;
			struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
				&data->bsp->vertices,
				edge->vertex_indices[reverse],
				struct collision_vertex);
			struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
				&data->bsp->vertices,
				edge->vertex_indices[!reverse],
				struct collision_vertex);
			real_point2d point0;
			real_point2d point1;
			real_vector2d vector0;
			real_vector2d vector1;

			project_point3d(
				&vertex0->point,
				data->projection_axis,
				data->projection_sign,
				&point0);
			project_point3d(
				&vertex1->point,
				data->projection_axis,
				data->projection_sign,
				&point1);
			vector_from_points2d(&data->center2d, &point0, &vector0);
			vector_from_points2d(&data->center2d, &point1, &vector1);
			if (cross_product2d(&vector0, &vector1) < 0.f)
				return;

			edge_index = edge->edge_indices[reverse];
		}
		while (edge_index != surface->first_edge_index &&
			collision_surface_edge_ring_continues(data->bsp, edge_index, ++edge_count));
	}

	add_feature(
		&data->result->surface_count,
		data->result->surface_indices,
		surface_index);

	return;
}

static boolean collision_surface_test_point(
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	long surface_index,
	short projection,
	boolean sign,
	real_point2d const *point)
{
	struct collision_surface const *surface;
	long edge_index;
	short edge_count = 0;

	/* port: (as in collision_surface_test_point2d) */
	if (!collision_bsp_valid_surface_index(bsp, surface_index))
	{
		return FALSE;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&bsp->surfaces,
		surface_index,
		struct collision_surface);
	if (!collision_surface_edge_ring_continues(bsp, surface->first_edge_index, 0))
	{
		return FALSE;
	}

	if (TEST_FLAG(surface->flags, _collision_surface_breakable_bit))
	{
		byte breakable_surface_index = surface->breakable_surface_index;

		if (breakable_surface_index < breakable_surface_count &&
			!BIT_VECTOR_TEST_FLAG(
				(long const *)breakable_surface_flags,
				breakable_surface_index))
		{
			return FALSE;
		}
	}

	edge_index = surface->first_edge_index;
	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
			&bsp->vertices,
			edge->vertex_indices[!reverse],
			struct collision_vertex);
		real_point2d point0;
		real_point2d point1;
		real_vector2d vector0;
		real_vector2d vector1;

		project_point3d(&vertex0->point, projection, sign, &point0);
		project_point3d(&vertex1->point, projection, sign, &point1);
		vector_from_points2d(&point0, point, &vector0);
		vector_from_points2d(&point0, &point1, &vector1);

		if (cross_product2d(&vector0, &vector1) > 0.f)
		{
			return FALSE;
		}

		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(bsp, edge_index, ++edge_count));

	return TRUE;
}

static boolean sphere_test_vector(
	real_point3d const *center,
	real radius,
	real_point3d const *point,
	real_vector3d const *vector,
	real *t)
{
	real_vector3d delta;
	real outside;
	real projection;
	real length_squared;
	real discriminant;
	real hit_t;

	vector_from_points3d(point, center, &delta);
	outside = magnitude_squared3d(&delta) - radius*radius;
	if (outside <= 0.f)
	{
		*t = 0.f;
		return TRUE;
	}

	projection = dot_product3d(&delta, vector);
	if (projection > 0.f)
	{
		length_squared = magnitude_squared3d(vector);
		discriminant = projection*projection - length_squared*outside;
		if (discriminant >= 0.f)
		{
			hit_t = (projection - square_root(discriminant))/length_squared;
			if (hit_t <= 1.f)
			{
				*t = hit_t;
				return TRUE;
			}
		}
	}

	return FALSE;
}

static boolean collision_bsp_test_pill_new_recursive(
	struct collision_bsp_test_pill_new_context *data,
	long node_index,
	real t0,
	real t1,
	short depth)
{
	while (!(node_index & LONG_MIN))
	{
		struct bsp3d_node const *node;
		real_plane3d const *plane;
		real distance;
		real dot;
		real distance0;
		real distance1;
		boolean reaches_back;
		boolean reaches_front;

		/* port: (collision_bsp3d_enter_node: the test ends with no more
		hits) */
		if (!collision_bsp3d_enter_node(data->bsp, node_index, depth++, &data->nodes_left))
		{
			return FALSE;
		}
		node = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.nodes,
			node_index,
			struct bsp3d_node);
		plane = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.planes,
			node->plane_designator,
			real_plane3d);
		distance = plane3d_distance_to_point(plane, data->point);
		dot = dot_product3d(data->vector, &plane->n);
		distance0 = dot*t0 + distance;
		distance1 = dot*t1 + distance;
		reaches_back =
			distance0 < data->radius || distance1 < data->radius;
		reaches_front =
			distance0 > -data->radius || distance1 > -data->radius;

		if (reaches_back && reaches_front)
		{
			boolean front = dot > 0.f;
			real near_t;
			real far_t;
			boolean near_hit;

			if (dot != 0.f)
			{
				real inverse = 1.f/dot;
				real back_t = -((distance + data->radius)*inverse);
				real front_t = -((distance - data->radius)*inverse);

				near_t = MAX(back_t, front_t);
				far_t = MIN(back_t, front_t);
				near_t = PIN(near_t, t0, t1);
				far_t = PIN(far_t, t0, t1);
			}
			else
			{
				near_t = t1;
				far_t = t0;
			}

			near_hit = collision_bsp_test_pill_new_recursive(
				data,
				node->children[!front],
				t0,
				near_t,
				depth);
			if (near_hit)
			{
				if (far_t >= *data->t)
				{
					return TRUE;
				}
				t1 = *data->t;
			}
			data->last_plane_designator = front ?
				(node->plane_designator | LONG_MIN) :
				(node->plane_designator & LONG_MAX);

			near_hit |= collision_bsp_test_pill_new_recursive(
				data,
				node->children[front],
				far_t,
				t1,
				depth);

			return near_hit;
		}

		node_index = node->children[reaches_front];
	}

	if (node_index == NONE && data->last_plane_designator != NONE)
	{
		real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.planes,
			data->last_plane_designator & LONG_MAX,
			real_plane3d);

		*data->t = t0;
		if (data->last_plane_designator & LONG_MIN)
		{
			negate_vector3d(&plane->n, data->normal);
		}
		else
		{
			*data->normal = plane->n;
		}

		return TRUE;
	}

	return FALSE;
}

static void bsp2d_test_sphere_recursive(
	struct test_sphere_data *data,
	long child_index,
	short depth)
{
	while (!(child_index & LONG_MIN))
	{
		struct bsp2d_node const *node;
		real distance;
		boolean reaches_first_child;
		boolean reaches_second_child;

		/* port: (collision_bsp2d_enter_node) */
		if (!collision_bsp2d_enter_node(data->bsp, child_index, depth++, &data->bsp2d_nodes_left))
		{
			return;
		}
		node = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp2d.nodes,
			child_index,
			struct bsp2d_node);
		distance = plane2d_distance_to_point(&node->plane, &data->center2d);
		reaches_first_child = distance <= data->radius;
		reaches_second_child = distance >= -data->radius;

		if (reaches_first_child)
			bsp2d_test_sphere_recursive(data, node->child_indices[0], depth);
		if (!reaches_second_child)
			return;

		child_index = node->child_indices[1];
	}

	collision_surface_test_sphere(data, child_index & LONG_MAX);

	return;
}

static long collision_leaf_test_vector(
	struct collision_bsp const *bsp,
	short breakable_surface_count,
	byte const *breakable_surface_flags,
	real_point3d const *point,
	real_vector3d const *vector,
	long leaf_index,
	long plane_index,
	real t,
	boolean test_surface)
{
	struct collision_leaf const *leaf = TAG_BLOCK_GET_ELEMENT(
		&bsp->leaves,
		leaf_index,
		struct collision_leaf);
	long reference_index;

	for (
		reference_index = leaf->first_bsp2d_reference_index;
		reference_index <
			leaf->first_bsp2d_reference_index + leaf->bsp2d_reference_count;
		reference_index++)
	{
		struct bsp2d_reference const *reference = TAG_BLOCK_GET_ELEMENT(
			&bsp->bsp2d_references,
			reference_index,
			struct bsp2d_reference);

		if ((reference->plane_designator & LONG_MAX) == plane_index)
		{
			real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(
				&bsp->bsp3d.planes,
				plane_index,
				real_plane3d);
			real absolute_i = fabs(plane->n.i);
			real absolute_j = fabs(plane->n.j);
			real absolute_k = fabs(plane->n.k);
			short projection;
			boolean projection_sign;
			real_point3d hit_point;
			real_point2d point2d;
			long surface_index;

			if (absolute_k >= absolute_j && absolute_k >= absolute_i)
				projection = _z;
			else
				projection = absolute_j >= absolute_i ? _y : _x;
			projection_sign =
				projection_sign_from_vector3d(&plane->n, projection) !=
				(reference->plane_designator & LONG_MIN ? TRUE : FALSE);
			hit_point.x = vector->i*t + point->x;
			hit_point.y = vector->j*t + point->y;
			hit_point.z = vector->k*t + point->z;
			project_point3d(&hit_point, projection, projection_sign, &point2d);
			surface_index = bsp2d_test_point(
				&bsp->bsp2d.nodes,
				&point2d,
				reference->root_index);
			/* port: a bsp2d leaf (from the map) that is no surface is
			passed over (the test's result names a surface of the bsp) */
			if (collision_bsp_valid_surface_index(bsp, surface_index) &&
				(!test_surface ||
				collision_surface_test_point(
					bsp,
					breakable_surface_count,
					breakable_surface_flags,
					surface_index,
					projection,
					projection_sign,
					&point2d)))
			{
				return surface_index;
			}
		}
	}

	return NONE;
}

static boolean pill_test_vector(
	real_point3d const *base,
	real_vector3d const *edge,
	real radius,
	real_point3d const *point,
	real_vector3d const *vector,
	real *t,
	real *edge_t)
{
	real_vector3d delta;
	real edge_length_squared;
	real edge_dot_vector;
	real vector_length_squared;
	real denominator;
	real delta_dot_edge;
	real delta_dot_vector;
	real linear_coefficient;
	real constant_coefficient;
	real discriminant;
	real root;
	real inverse;
	real t0;
	real t1;
	real hit_t;
	real edge_projection;

	vector_from_points3d(base, point, &delta);
	edge_length_squared = magnitude_squared3d(edge);
	edge_dot_vector = dot_product3d(edge, vector);
	vector_length_squared = magnitude_squared3d(vector);
	denominator = vector_length_squared*edge_length_squared -
		edge_dot_vector*edge_dot_vector;
	if (denominator != 0.f)
	{
		delta_dot_edge = dot_product3d(&delta, edge);
		delta_dot_vector = dot_product3d(&delta, vector);
		linear_coefficient = delta_dot_edge*edge_dot_vector -
			delta_dot_vector*edge_length_squared;
		constant_coefficient =
			(magnitude_squared3d(&delta) - radius*radius)*edge_length_squared -
			delta_dot_edge*delta_dot_edge;
		discriminant = linear_coefficient*linear_coefficient -
			constant_coefficient*denominator;
		if (discriminant >= 0.f)
		{
			root = square_root(discriminant);
			inverse = 1.f/denominator;
			t0 = -((root + linear_coefficient)*inverse);
			if (t0 <= 1.f)
			{
				t1 = -((linear_coefficient - root)*inverse);
				if (t1 >= 0.f)
				{
					hit_t = FLOOR(t0, 0.f);
					edge_projection = edge_dot_vector*hit_t + delta_dot_edge;
					if (edge_projection < 0.f)
					{
						if (sphere_test_vector(base, radius, point, vector, t))
						{
							*edge_t = 0.f;
							return TRUE;
						}
					}
					else if (edge_projection > edge_length_squared)
					{
						real_point3d end;

						end.x = base->x + edge->i;
						end.y = base->y + edge->j;
						end.z = base->z + edge->k;
						if (sphere_test_vector(&end, radius, point, vector, t))
						{
							*edge_t = 1.f;
							return TRUE;
						}
					}
					else
					{
						*t = hit_t;
						*edge_t = edge_projection/edge_length_squared;
						return TRUE;
					}
				}
			}
		}
	}

	return FALSE;
}

static void bsp3d_test_sphere_recursive(
	struct test_sphere_data *data,
	long node_index,
	short depth)
{
	while (!(node_index & LONG_MIN))
	{
		struct bsp3d_node const *node;
		real_plane3d const *plane;
		real distance;
		boolean reaches_second_child;
		boolean child_index;

		/* port: (collision_bsp3d_enter_node: the plane stack holds a plane
		of each node above, so it is never full) */
		if (!collision_bsp3d_enter_node(data->bsp, node_index, depth++, &data->nodes_left))
		{
			return;
		}
		node = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.nodes,
			node_index,
			struct bsp3d_node);
		plane = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.planes,
			node->plane_designator,
			real_plane3d);
		distance = plane3d_distance_to_point(plane, data->center);
		reaches_second_child = distance < data->radius;
		child_index = distance > -data->radius;

		if (child_index && reaches_second_child)
		{
			match_assert(
				"c:\\halo\\SOURCE\\physics\\collision_bsp.c",
				0x206,
				data->stack_depth>=0 && data->stack_depth<MAXIMUM_BSP3D_DEPTH);
			data->plane_stack[data->stack_depth++] =
				node->plane_designator | LONG_MIN;
			bsp3d_test_sphere_recursive(data, node->children[0], depth);

			data->stack_depth--;
			match_assert(
				"c:\\halo\\SOURCE\\physics\\collision_bsp.c",
				0x210,
				data->stack_depth>=0 && data->stack_depth<MAXIMUM_BSP3D_DEPTH);
			data->plane_stack[data->stack_depth++] =
				node->plane_designator & LONG_MAX;
			bsp3d_test_sphere_recursive(data, node->children[1], depth);
			data->stack_depth--;

			return;
		}

		node_index = node->children[child_index];
	}

	/* port: a leaf (from the map) that is no leaf is not tested
	(collision_bsp_valid_leaf) */
	if (node_index != NONE &&
		collision_bsp_valid_leaf(data->bsp, node_index & LONG_MAX))
	{
		long leaf_index = node_index & LONG_MAX;
		struct collision_leaf const *leaf = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->leaves,
			leaf_index,
			struct collision_leaf);
		long reference_index;

		if (data->result->leaf_count < 256)
		{
			data->result->leaf_indices[data->result->leaf_count] = leaf_index;
			data->result->leaf_count++;
		}

		for (
			reference_index = leaf->first_bsp2d_reference_index;
			reference_index <
				leaf->first_bsp2d_reference_index + leaf->bsp2d_reference_count;
			reference_index++)
		{
			struct bsp2d_reference const *reference = TAG_BLOCK_GET_ELEMENT(
				&data->bsp->bsp2d_references,
				reference_index,
				struct bsp2d_reference);
			short stack_index;

			for (stack_index = 0; stack_index < data->stack_depth; stack_index++)
			{
				if (data->plane_stack[stack_index] == reference->plane_designator)
				{
					real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(
						&data->bsp->bsp3d.planes,
						reference->plane_designator & LONG_MAX,
						real_plane3d);
					real plane_distance = -plane3d_distance_to_point(plane, data->center);
					real_point3d center_projected_on_plane;
					real absolute_i;
					real absolute_j;
					real absolute_k;
					short projection;

					center_projected_on_plane.x =
						plane->n.i * plane_distance + data->center->x;
					center_projected_on_plane.y =
						plane->n.j * plane_distance + data->center->y;
					center_projected_on_plane.z =
						plane->n.k * plane_distance + data->center->z;
					absolute_i = fabs(plane->n.i);
					absolute_j = fabs(plane->n.j);
					absolute_k = fabs(plane->n.k);
					if (absolute_k >= absolute_j && absolute_k >= absolute_i)
						projection = _z;
					else
						projection = absolute_j >= absolute_i ? _y : _x;
					data->projection_axis = projection;
					data->projection_sign =
						projection_sign_from_vector3d(&plane->n, projection) !=
						(reference->plane_designator & LONG_MIN ? TRUE : FALSE);
					project_point3d(
						&center_projected_on_plane,
						data->projection_axis,
						data->projection_sign,
						&data->center2d);
					/* port: (collision_bsp2d_enter_node) */
					data->bsp2d_nodes_left = data->bsp->bsp2d.nodes.count;
					bsp2d_test_sphere_recursive(data, reference->root_index, 0);
					break;
				}
			}
		}
	}

	return;
}

static boolean collision_bsp_test_vector_recursive(
	struct collision_bsp_test_vector_context *data,
	long node_index,
	real t0,
	real t1,
	short depth)
{
	if (!(node_index & LONG_MIN))
	{
		struct bsp3d_node const *node;
		real_plane3d const *plane;
		real distance;
		real dot;
		real distance0;
		real distance1;
		boolean reaches_back;
		boolean reaches_front;

		/* port: (collision_bsp3d_enter_node: the test ends with no more
		hits) */
		if (!collision_bsp3d_enter_node(data->bsp, node_index, depth, &data->nodes_left))
		{
			return FALSE;
		}
		node = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.nodes,
			node_index,
			struct bsp3d_node);
		plane = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.planes,
			node->plane_designator,
			real_plane3d);
		distance = plane3d_distance_to_point(plane, data->point);
		dot = dot_product3d(data->vector, &plane->n);
		distance0 = dot*t0 + distance;
		distance1 = dot*t1 + distance;
		reaches_back = distance0 < 0.f || distance1 < 0.f;
		reaches_front = distance0 >= 0.f || distance1 >= 0.f;

		if (reaches_back && reaches_front)
		{
			boolean front = dot > 0.f;
			real t = -(distance/dot);

			if (collision_bsp_test_vector_recursive(
				data,
				node->children[!front],
				t0,
				t,
				depth + 1))
			{
				return TRUE;
			}
			if (data->result->t <= t)
			{
				return FALSE;
			}
			data->last_plane_index = node->plane_designator;
			if (collision_bsp_test_vector_recursive(
				data,
				node->children[front],
				t,
				t1,
				depth + 1))
			{
				return TRUE;
			}
		}
		else if (collision_bsp_test_vector_recursive(
			data,
			node->children[reaches_front],
			t0,
			t1,
			depth + 1))
		{
			return TRUE;
		}
	}
	else
	{
		long leaf_index = NONE;
		byte contents = _contents_solid;
		boolean test_surface = FALSE;
		long test_leaf_index;

		/* port: a leaf (from the map) that is no leaf is solid
		(collision_bsp_valid_leaf) */
		if (node_index != NONE &&
			collision_bsp_valid_leaf(data->bsp, node_index & LONG_MAX))
		{
			leaf_index = node_index & LONG_MAX;
			contents = TEST_FLAG(
				TAG_BLOCK_GET_ELEMENT(
					&data->bsp->leaves,
					leaf_index,
					struct collision_leaf)->flags,
				_collision_leaf_contains_two_sided_bit) ?
				_contents_semi_empty : _contents_empty;
		}

		if (TEST_FLAG(data->flags, _collision_test_front_facing_surfaces_bit) &&
			(data->last_contents == _contents_empty ||
				data->last_contents == _contents_semi_empty) &&
			contents == _contents_solid)
		{
			test_leaf_index = data->last_leaf_index;
		}
		else if (TEST_FLAG(data->flags, _collision_test_back_facing_surfaces_bit) &&
			data->last_contents == _contents_solid &&
			(contents == _contents_empty || contents == _contents_semi_empty))
		{
			test_leaf_index = leaf_index;
		}
		else if (!TEST_FLAG(data->flags, _collision_test_ignore_two_sided_surfaces_bit) &&
			data->last_contents == _contents_semi_empty &&
			contents == _contents_semi_empty)
		{
			test_leaf_index =
				TEST_FLAG(data->flags, _collision_test_front_facing_surfaces_bit) ?
				data->last_leaf_index : leaf_index;
			test_surface = TRUE;
		}
		else
		{
			test_leaf_index = NONE;
		}

		if (test_leaf_index != NONE)
		{
			long surface_index = collision_leaf_test_vector(
				data->bsp,
				data->breakable_surface_count,
				data->breakable_surface_flags,
				data->point,
				data->vector,
				test_leaf_index,
				data->last_plane_index,
				t0,
				test_surface);

			if (surface_index != NONE)
			{
				struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(
					&data->bsp->surfaces,
					surface_index,
					struct collision_surface);

				if ((!TEST_FLAG(surface->flags, _collision_surface_invisible_bit) ||
						!TEST_FLAG(data->flags, _collision_test_ignore_invisible_surfaces_bit)) &&
					(!TEST_FLAG(surface->flags, _collision_surface_breakable_bit) ||
						!TEST_FLAG(data->flags, _collision_test_ignore_breakable_surfaces_bit)))
				{
					data->result->t = t0;
					data->result->plane = TAG_BLOCK_GET_ELEMENT(
						&data->bsp->bsp3d.planes,
						data->last_plane_index,
						real_plane3d);
					data->result->surface_index = surface_index;
					data->result->plane_designator = surface->plane_designator;
					data->result->flags = surface->flags;
					data->result->breakable_surface_index =
						surface->breakable_surface_index;
					data->result->material_index = surface->material_index;

					return TRUE;
				}
			}
		}

		if (leaf_index != NONE)
		{
			if (data->result->leaf_count < 256)
			{
				data->result->leaf_indices[data->result->leaf_count] = leaf_index;
				data->result->leaf_count++;
			}
			else
			{
				data->result->leaf_indices[255] = leaf_index;
			}
		}
		data->last_leaf_index = leaf_index;
		data->last_contents = contents;
	}

	return FALSE;
}

#ifdef HALO_DC_PROBE_N146_CK
/* port: PROBE (phase N146's CK, build.py --probe-define HALO_DC_PROBE_N146_CK; never a play build):
collision_bsp_test_vector_recursive as a loop. The same tests in the same order: each node's distance and dot made by
the same expressions, the near child walked before the far one, the far one left out when result->t <= t, the same
leaf code; a node the walk may not enter (collision_bsp3d_enter_node) ends its subtree as the call did. The tree's
blocks are checked once a test, not twice a node (a block the fast accessor would refuse, or a plane index outside its
block, goes the old way). HALO_DC_PROBE_N146_CK_CHECK runs both and compares every output */
struct ck_frame
{
	long node_index;
	real t0;
	real t1;
	long plane_designator;
	long depth;
};

static boolean ck_leaf(
	struct collision_bsp_test_vector_context *data,
	long node_index,
	real t0)
{
	long leaf_index = NONE;
	byte contents = _contents_solid;
	boolean test_surface = FALSE;
	long test_leaf_index;

	if (node_index != NONE &&
		collision_bsp_valid_leaf(data->bsp, node_index & LONG_MAX))
	{
		leaf_index = node_index & LONG_MAX;
		contents = TEST_FLAG(
			TAG_BLOCK_GET_ELEMENT(
				&data->bsp->leaves,
				leaf_index,
				struct collision_leaf)->flags,
			_collision_leaf_contains_two_sided_bit) ?
			_contents_semi_empty : _contents_empty;
	}

	if (TEST_FLAG(data->flags, _collision_test_front_facing_surfaces_bit) &&
		(data->last_contents == _contents_empty ||
			data->last_contents == _contents_semi_empty) &&
		contents == _contents_solid)
	{
		test_leaf_index = data->last_leaf_index;
	}
	else if (TEST_FLAG(data->flags, _collision_test_back_facing_surfaces_bit) &&
		data->last_contents == _contents_solid &&
		(contents == _contents_empty || contents == _contents_semi_empty))
	{
		test_leaf_index = leaf_index;
	}
	else if (!TEST_FLAG(data->flags, _collision_test_ignore_two_sided_surfaces_bit) &&
		data->last_contents == _contents_semi_empty &&
		contents == _contents_semi_empty)
	{
		test_leaf_index =
			TEST_FLAG(data->flags, _collision_test_front_facing_surfaces_bit) ?
			data->last_leaf_index : leaf_index;
		test_surface = TRUE;
	}
	else
	{
		test_leaf_index = NONE;
	}

	if (test_leaf_index != NONE)
	{
		long surface_index = collision_leaf_test_vector(
			data->bsp,
			data->breakable_surface_count,
			data->breakable_surface_flags,
			data->point,
			data->vector,
			test_leaf_index,
			data->last_plane_index,
			t0,
			test_surface);

		if (surface_index != NONE)
		{
			struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(
				&data->bsp->surfaces,
				surface_index,
				struct collision_surface);

			if ((!TEST_FLAG(surface->flags, _collision_surface_invisible_bit) ||
					!TEST_FLAG(data->flags, _collision_test_ignore_invisible_surfaces_bit)) &&
				(!TEST_FLAG(surface->flags, _collision_surface_breakable_bit) ||
					!TEST_FLAG(data->flags, _collision_test_ignore_breakable_surfaces_bit)))
			{
				data->result->t = t0;
				data->result->plane = TAG_BLOCK_GET_ELEMENT(
					&data->bsp->bsp3d.planes,
					data->last_plane_index,
					real_plane3d);
				data->result->surface_index = surface_index;
				data->result->plane_designator = surface->plane_designator;
				data->result->flags = surface->flags;
				data->result->breakable_surface_index =
					surface->breakable_surface_index;
				data->result->material_index = surface->material_index;

				return TRUE;
			}
		}
	}

	if (leaf_index != NONE)
	{
		if (data->result->leaf_count < 256)
		{
			data->result->leaf_indices[data->result->leaf_count] = leaf_index;
			data->result->leaf_count++;
		}
		else
		{
			data->result->leaf_indices[255] = leaf_index;
		}
	}
	data->last_leaf_index = leaf_index;
	data->last_contents = contents;

	return FALSE;
}

static boolean ck_block_fast(
	struct tag_block const *block,
	long element_size)
{
	return block->address && (!block->definition || block->definition->element_size == element_size);
}

/* (dc_bsp_kernel_sh4.S: the descent through the nodes, to a leaf or a node it leaves to the C) */
struct ck_state
{
	struct bsp3d_node const *nodes;
	real_plane3d const *planes;
	long node_count;
	unsigned long plane_count;
	long *nodes_left;
	struct ck_frame *stack_top;
	long node_index;
	long depth;
	real t0;
	real t1;
	real_point3d point;
	real_vector3d vector;
};
typedef char ck_state_layout_assert[offsetof(struct ck_state, point) == 40 && sizeof(struct ck_frame) == 20 ? 1 : -1];
long dc_bsp_vector_descend(struct ck_state *state);

static boolean collision_bsp_test_vector_loop(
	struct collision_bsp_test_vector_context *data,
	real t0,
	real t1)
{
	struct ck_frame stack[MAXIMUM_BSP3D_TRAVERSAL_DEPTH + 1];
	long top = 0;
	struct tag_block const *node_block = &data->bsp->bsp3d.nodes;
	struct tag_block const *plane_block = &data->bsp->bsp3d.planes;
	struct bsp3d_node const *nodes = (struct bsp3d_node const *)node_block->address;
	real_plane3d const *planes = (real_plane3d const *)plane_block->address;
	unsigned long plane_count = plane_block->count > 0 ? (unsigned long)plane_block->count : 0;
	long node_index = 0;
	long depth = 0;
	/* (the point and the vector in registers: the same values the C reads through data each node) */
	real const px = data->point->x, py = data->point->y, pz = data->point->z;
	real const vx = data->vector->i, vy = data->vector->j, vz = data->vector->k;

	if (!ck_block_fast(node_block, sizeof(struct bsp3d_node)) || !ck_block_fast(plane_block, sizeof(real_plane3d)))
	{
		return collision_bsp_test_vector_recursive(data, 0, t0, t1, 0);
	}

	struct ck_state state;

	state.nodes = nodes;
	state.planes = planes;
	state.node_count = node_block->count;
	state.plane_count = plane_count;
	state.nodes_left = &data->nodes_left;
	state.point = *data->point;
	state.vector = *data->vector;
	for (;;)
	{
		if (!(node_index & LONG_MIN))
		{
			struct bsp3d_node const *node;
			real_plane3d const *plane;
			real distance;
			real dot;
			real distance0;
			real distance1;
			boolean reaches_back;
			boolean reaches_front;
			long code;

			state.node_index = node_index;
			state.depth = depth;
			state.t0 = t0;
			state.t1 = t1;
			state.stack_top = &stack[top];
			code = dc_bsp_vector_descend(&state);
			node_index = state.node_index;
			depth = state.depth;
			t0 = state.t0;
			t1 = state.t1;
			top = state.stack_top - stack;
			if (code == 0)
			{
				continue;
			}
			if (code == 1 && !collision_bsp3d_enter_node(data->bsp, node_index, (short)depth, &data->nodes_left))
			{
				goto subtree_done;
			}
			node = &nodes[node_index];
			plane = (unsigned long)node->plane_designator < plane_count ? &planes[node->plane_designator] :
				TAG_BLOCK_GET_ELEMENT(plane_block, node->plane_designator, real_plane3d);
			/* (dot_product3d(point, n) - d and dot_product3d(vector, n), term by term) */
			distance = px*plane->n.i + py*plane->n.j + pz*plane->n.k - plane->d;
			dot = vx*plane->n.i + vy*plane->n.j + vz*plane->n.k;
			distance0 = dot*t0 + distance;
			distance1 = dot*t1 + distance;
			reaches_back = distance0 < 0.f || distance1 < 0.f;
			reaches_front = distance0 >= 0.f || distance1 >= 0.f;
			depth++;

			if (reaches_back && reaches_front)
			{
				boolean front = dot > 0.f;
				real t = -(distance/dot);

				stack[top].node_index = node->children[front];
				stack[top].t0 = t;
				stack[top].t1 = t1;
				stack[top].plane_designator = node->plane_designator;
				stack[top].depth = depth;
				top++;
				node_index = node->children[!front];
				t1 = t;
			}
			else
			{
				node_index = node->children[reaches_front];
			}
			continue;
		}
		if (ck_leaf(data, node_index, t0))
		{
			return TRUE;
		}
	subtree_done:
		for (;;)
		{
			if (top == 0)
			{
				return FALSE;
			}
			top--;
			if (data->result->t <= stack[top].t0)
			{
				continue;
			}
			data->last_plane_index = stack[top].plane_designator;
			node_index = stack[top].node_index;
			t0 = stack[top].t0;
			t1 = stack[top].t1;
			depth = stack[top].depth;
			break;
		}
	}
}
#endif

static boolean collision_surface_test_pill(
	struct test_pill_data *data,
	long surface_index)
{
	boolean hit = FALSE;
	struct collision_surface const *surface;
	long edge_index;
	short edge_count = 0;

	/* port: (as in collision_surface_test_sphere) */
	if (!collision_bsp_valid_surface_index(data->bsp, surface_index))
	{
		return FALSE;
	}
	surface = TAG_BLOCK_GET_ELEMENT(
		&data->bsp->surfaces,
		surface_index,
		struct collision_surface);
	edge_index = surface->first_edge_index;
	if (!collision_surface_edge_ring_continues(data->bsp, edge_index, 0))
	{
		return FALSE;
	}

	do
	{
		struct collision_edge const *edge = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->edges,
			edge_index,
			struct collision_edge);
		boolean const reverse = edge->surface_indices[1] == surface_index;
		struct collision_vertex const *vertex0 = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->vertices,
			edge->vertex_indices[reverse],
			struct collision_vertex);
		struct collision_vertex const *vertex1 = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->vertices,
			edge->vertex_indices[!reverse],
			struct collision_vertex);
		real_vector3d edge_vector;
		real t;
		real edge_t;

		vector_from_points3d(&vertex0->point, &vertex1->point, &edge_vector);
		if (pill_test_vector(
				&vertex0->point,
				&edge_vector,
				data->radius,
				data->point,
				data->vector,
				&t,
				&edge_t) &&
			data->result->t > t)
		{
			real_point3d edge_point;
			real_point3d pill_point;

			data->result->t = t;
			edge_point.x = edge_vector.i*edge_t + vertex0->point.x;
			edge_point.y = edge_vector.j*edge_t + vertex0->point.y;
			edge_point.z = edge_vector.k*edge_t + vertex0->point.z;
			pill_point.x = data->vector->i*t + data->point->x;
			pill_point.y = data->vector->j*t + data->point->y;
			pill_point.z = data->vector->k*t + data->point->z;
			vector_from_points3d(&edge_point, &pill_point, &data->result->plane.n);
			{
				real_vector3d *normal = &data->result->plane.n;
				real magnitude = square_root(
					normal->i*normal->i +
					normal->j*normal->j +
					normal->k*normal->k);

				if (!(_real_epsilon > fabs(magnitude)))
				{
					real inverse_magnitude = 1.f/magnitude;

					normal->i = inverse_magnitude*normal->i;
					normal->j = inverse_magnitude*normal->j;
					normal->k = inverse_magnitude*normal->k;
				}
			}
			data->result->plane.d = REAL_MAX;
			data->result->surface_index = surface_index;
			data->result->material_index = surface->material_index;
			hit = TRUE;
		}

		edge_index = edge->edge_indices[reverse];
	}
	while (edge_index != surface->first_edge_index &&
		collision_surface_edge_ring_continues(data->bsp, edge_index, ++edge_count));

	return hit;
}

static boolean bsp2d_test_pill_recursive(
	struct test_pill_data *data,
	long child_index,
	short depth)
{
	boolean hit = FALSE;

	/* port: (collision_bsp2d_enter_node: no hit past where the test ends) */
	if (!(child_index & LONG_MIN) &&
		collision_bsp2d_enter_node(data->bsp, child_index, depth, &data->bsp2d_nodes_left))
	{
		struct bsp2d_node const *node = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp2d.nodes,
			child_index,
			struct bsp2d_node);
		real distance0 = plane2d_distance_to_point(&node->plane, &data->point2d);
		real distance1 =
			node->plane.n.i*data->vector2d.i +
			node->plane.n.j*data->vector2d.j +
			distance0;
		boolean reaches_back =
			distance0 <= data->radius + BSP2D_TEST_PILL_EPSILON ||
			distance1 <= data->radius + BSP2D_TEST_PILL_EPSILON;
		boolean reaches_front =
			distance0 >= -data->radius - BSP2D_TEST_PILL_EPSILON ||
			distance1 >= -data->radius - BSP2D_TEST_PILL_EPSILON;

		if ((reaches_back &&
				bsp2d_test_pill_recursive(data, node->child_indices[0], depth + 1)) ||
			(reaches_front &&
				bsp2d_test_pill_recursive(data, node->child_indices[1], depth + 1)))
		{
			hit = TRUE;
		}
	}
	else if ((child_index & LONG_MIN) &&
		collision_surface_test_pill(data, child_index & LONG_MAX))
	{
		hit = TRUE;
	}

	return hit;
}

static boolean bsp3d_test_pill_recursive(
	struct test_pill_data *data,
	long child_index,
	short depth)
{
	boolean hit = FALSE;

	/* port: (collision_bsp3d_enter_node: no hit past where the test ends;
	the plane stack holds a plane of each node above, so it is never full) */
	if (!(child_index & LONG_MIN) &&
		collision_bsp3d_enter_node(data->bsp, child_index, depth, &data->nodes_left))
	{
		struct bsp3d_node const *node = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.nodes,
			child_index,
			struct bsp3d_node);
		real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->bsp3d.planes,
			node->plane_designator,
			real_plane3d);
		real distance0 = plane3d_distance_to_point(plane, data->point);
		real dot = dot_product3d(data->vector, &plane->n);
		real distance1 = dot + distance0;
		boolean reaches_back =
			distance0 <= data->radius + BSP3D_TEST_PILL_EPSILON ||
			distance1 <= data->radius + BSP3D_TEST_PILL_EPSILON;
		boolean reaches_front =
			distance0 >= -data->radius - BSP3D_TEST_PILL_EPSILON ||
			distance1 >= -data->radius - BSP3D_TEST_PILL_EPSILON;

		if (reaches_back && reaches_front)
		{
			boolean front = dot > 0.f;

			match_assert(
				"c:\\halo\\SOURCE\\physics\\collision_bsp.c",
				0x498,
				data->stack_depth>=0 && data->stack_depth<MAXIMUM_BSP3D_DEPTH);
			data->plane_stack[data->stack_depth++] = front ?
				(node->plane_designator | LONG_MIN) :
				(node->plane_designator & LONG_MAX);
			if (bsp3d_test_pill_recursive(data, node->children[!front], depth + 1))
			{
				hit = TRUE;
			}
			data->stack_depth--;
			if (bsp3d_test_pill_recursive(data, node->children[front], depth + 1))
			{
				hit = TRUE;
			}
		}
		else if (bsp3d_test_pill_recursive(data, node->children[reaches_front], depth + 1))
		{
			hit = TRUE;
		}
	}
	/* port: (and a leaf, from the map, that is no leaf is not tested:
	collision_bsp_valid_leaf) */
	else if ((child_index & LONG_MIN) &&
		child_index != NONE &&
		collision_bsp_valid_leaf(data->bsp, child_index & LONG_MAX))
	{
		long leaf_index = child_index & LONG_MAX;
		struct collision_leaf const *leaf = TAG_BLOCK_GET_ELEMENT(
			&data->bsp->leaves,
			leaf_index,
			struct collision_leaf);
		long reference_index;

		for (
			reference_index = leaf->first_bsp2d_reference_index;
			reference_index <
				leaf->first_bsp2d_reference_index + leaf->bsp2d_reference_count;
			reference_index++)
		{
			struct bsp2d_reference const *reference = TAG_BLOCK_GET_ELEMENT(
				&data->bsp->bsp2d_references,
				reference_index,
				struct bsp2d_reference);
			short stack_index;

			for (stack_index = 0; stack_index < data->stack_depth; stack_index++)
			{
				if (data->plane_stack[stack_index] == reference->plane_designator)
				{
					real_plane3d const *plane = TAG_BLOCK_GET_ELEMENT(
						&data->bsp->bsp3d.planes,
						reference->plane_designator & LONG_MAX,
						real_plane3d);
					real distance0 = plane3d_distance_to_point(plane, data->point);
					real dot = dot_product3d(data->vector, &plane->n);
					real t = 0.f;

					if (dot != 0.f)
					{
						real inverse = 1.f/dot;

						t = -(inverse*distance0) - fabs(inverse)*data->radius;
						t = PIN(t, 0.f, 1.f);
					}

					if (data->result->t > t)
					{
						real absolute_i = fabs(plane->n.i);
						real absolute_j = fabs(plane->n.j);
						real absolute_k = fabs(plane->n.k);
						short projection;
						real_point3d pill_point;
						real plane_distance;
						real_point2d p2d;
						long surface_index;
						real_point3d start_point;
						real_point3d sweep_point;
						real negative_distance;
						real negative_dot;

						if (absolute_k >= absolute_j && absolute_k >= absolute_i)
							projection = _z;
						else
							projection = absolute_j >= absolute_i ? _y : _x;
						data->projection_axis = projection;
						data->projection_sign =
							projection_sign_from_vector3d(&plane->n, projection) !=
							(reference->plane_designator & LONG_MIN ? TRUE : FALSE);
						pill_point.x = data->vector->i*t + data->point->x;
						pill_point.y = data->vector->j*t + data->point->y;
						pill_point.z = data->vector->k*t + data->point->z;
						plane_distance = -plane3d_distance_to_point(plane, &pill_point);
						pill_point.x = plane->n.i*plane_distance + pill_point.x;
						pill_point.y = plane->n.j*plane_distance + pill_point.y;
						pill_point.z = plane->n.k*plane_distance + pill_point.z;
						project_point3d(
							&pill_point,
							data->projection_axis,
							data->projection_sign,
							&p2d);
						surface_index = bsp2d_test_point(
							&data->bsp->bsp2d.nodes,
							&p2d,
							reference->root_index);
						if (collision_surface_test_point(
							data->bsp,
							0,
							NULL,
							surface_index,
							data->projection_axis,
							data->projection_sign,
							&p2d))
						{
							struct collision_surface const *surface = TAG_BLOCK_GET_ELEMENT(
								&data->bsp->surfaces,
								surface_index,
								struct collision_surface);

							data->result->t = t;
							if (reference->plane_designator & LONG_MIN)
							{
								real_plane3d *result_plane = &data->result->plane;

								result_plane->n.i = -plane->n.i;
								result_plane->n.j = -plane->n.j;
								result_plane->n.k = -plane->n.k;
								result_plane->d = -plane->d;
							}
							else
							{
								data->result->plane = *plane;
							}
							data->result->surface_index = surface_index;
							data->result->material_index = surface->material_index;
							hit = TRUE;
						}

						negative_distance = -distance0;
						start_point.x = plane->n.i*negative_distance + data->point->x;
						start_point.y = plane->n.j*negative_distance + data->point->y;
						start_point.z = plane->n.k*negative_distance + data->point->z;
						project_point3d(
							&start_point,
							data->projection_axis,
							data->projection_sign,
							&data->point2d);
						negative_dot = -dot;
						sweep_point.x = plane->n.i*negative_dot + data->vector->i;
						sweep_point.y = plane->n.j*negative_dot + data->vector->j;
						sweep_point.z = plane->n.k*negative_dot + data->vector->k;
						project_point3d(
							&sweep_point,
							data->projection_axis,
							data->projection_sign,
							(real_point2d *)&data->vector2d);
						/* port: (collision_bsp2d_enter_node) */
						data->bsp2d_nodes_left = data->bsp->bsp2d.nodes.count;
						if (bsp2d_test_pill_recursive(data, reference->root_index, 0))
						{
							hit = TRUE;
						}
					}

					break;
				}
			}
		}

		if (data->result->leaf_count < 256)
		{
			data->result->leaf_indices[data->result->leaf_count] = leaf_index;
			data->result->leaf_count++;
		}
		else
		{
			data->result->leaf_indices[255] = leaf_index;
		}
	}

	return hit;
}
