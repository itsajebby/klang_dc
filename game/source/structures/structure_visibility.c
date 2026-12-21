/*
STRUCTURE_VISIBILITY.C

symbols in this file:
00185E20 0020:
	_debug_pvs (0000)
00185E40 00c0:
	_structure_visibility_find_camera (0000)
00185F00 01a0:
	_structure_visibility_traverse_subclusters (0000)
001860A0 0210:
	_structure_visibility_traverse_surface_lists (0000)
001862B0 00b0:
	_bounding_rectangles_intersect (0000)
00186360 0180:
	_planes_intersect_rectangle (0000)
001864E0 00d0:
	_structure_visibility_find_objects (0000)
001865B0 00b0:
	_grow_clipping_rectangle_by_portal_hull (0000)
00186660 00a0:
	_structure_visibility_render_debug_portal_hull (0000)
00186700 0120:
	_dequantize_byte_to_real_rectangle3d (0000)
00186820 0160:
	_structure_visibility_build_surfaces_traverse_clusters (0000)
00186980 01e0:
	_structure_visibility_build_surfaces_traverse_leaf (0000)
00186B60 01e0:
	_portal_hull_from_points (0000)
00186D40 0080:
	_portal_hull_from_portal (0000)
00186DC0 0070:
	_points_within_distance (0000)
00186E30 02c0:
	_structure_visibility_find_mirror (0000)
001870F0 0260:
	_structure_visibility_build_surfaces_traverse_node (0000)
00187350 0390:
	_structure_visibility_traverse_cluster (0000)
001876E0 01e0:
	_structure_visibility_build_surfaces (0000)
001878C0 0110:
	_structure_visibility_find_clusters (0000)
001879D0 0240:
	_structure_visibility_compute (0000)
002A1AF4 0010:
	_screen_plane (0000)
002A1B04 002e:
	??_C@_0CO@GHPNGJCB@render_structure_visibility_surf@ (0000)
002A1B34 0031:
	??_C@_0DB@DIILMMGG@render_structure_visibility_subc@ (0000)
002A1B68 002d:
	??_C@_0CN@MLHMCLEC@render_structure_visibility_port@ (0000)
002A1B98 005f:
	??_C@_0FP@IPNIKPHC@surface_index_buffer?9?$CIlong?5?$CK?$CJ?5cl@ (0000)
002A1BF8 0031:
	??_C@_0DB@MPCJDDJE@c?3?2halo?2SOURCE?2structures?2struct@ (0000)
002A1C2C 0018:
	??_C@_0BI@CMHFMAEP@valid_portal_hull?$CIhull?$CJ?$AA@ (0000)
002A1C44 000a:
	??_C@_09KEGCCCGI@rectangle?$AA@ (0000)
002A1C50 0048:
	??_C@_0EI@NFFPBLL@leaf?9?$DOcluster_index?$DO?$DN0?5?$CG?$CG?5leaf?9?$DO@ (0000)
002A1C98 000c:
	??_C@_0M@ONJFEIPI@cull_bounds?$AA@ (0000)
002A1CA4 0013:
	??_C@_0BD@FKHEAHGO@cull_sphere_center?$AA@ (0000)
002A1CB8 000e:
	??_C@_0O@FEFHBCMC@parent_bounds?$AA@ (0000)
002A1CC8 000d:
	??_C@_0N@JIFGGPLM@intersection?$AA@ (0000)
002A1CD8 0008:
	??_C@_07KLBPNJKH@ooz?$DO0?4f?$AA@ (0000)
002A1CE0 001b:
	??_C@_0BL@FCCKLIAE@result?9?$DOvertex_count?$CB?$DNNONE?$AA@ (0000)
002A1CFC 002a:
	??_C@_0CK@MFEAOING@two?5mirrors?5visible?5with?5differe@ (0000)
002A1D28 001c:
	??_C@_0BM@EAJICMMM@portal?5intersection?5failed?4?$AA@ (0000)
002A1D44 002f:
	??_C@_0CP@KGOLAMLM@rendered_cluster?9?$DOcluster_index?$DN@ (0000)
002A1D74 0020:
	??_C@_0CA@HGGGAHMD@raise?5MAXIMUM_RENDERED_CLUSTERS?$AA@ (0000)
002A1D94 0022:
	??_C@_0CC@IDJIEBBJ@valid_portal_hull?$CIvisible_region@ (0000)
002A1DB8 002d:
	??_C@_0CN@EHONMIFE@?$CBbounding_surface_count?5?$HM?$HM?5bound@ (0000)
002A1DE8 0017:
	??_C@_0BH@ODLPNGPJ@bounding_sphere_center?$AA@ (0000)
002A1E00 0053:
	??_C@_0FD@MFIJDILG@?$CD?$CD?$CD?5WARNING?3?5this?5structure_bsp?5@ (0000)
00313AF0 11ec:
	_render_structure_visibility_portal_traversal (0000)
	_render_structure_visibility_subcluster_traversal (05f8)
	_render_structure_visibility_surface_traversal (0bf0)
	_structure_sphere_threshold (11e8)
004C0CF0 040c:
	_warned_about_missing_subclusters (0000)
	_structure_visibility_globals (0008)
*/

/* ---------- headers */

#include "cseries.h"
#include "cseries/errors.h"
#include "cseries/profile.h"
#include "ai/ai_debug.h"
#include "structures/structure_visibility.h"
#include "math/geometry.h"
#include "physics/bsp3d.h"
#include "physics/collision_bsp_definitions.h"
#include "objects/objects.h"
#include "render/render.h"
#include "render/render_cameras_internal.h"
#include "render/render_debug.h"
#include "scenario/scenario.h"
#include "scenario/sky_definitions.h"
#include "shaders/shader_definitions.h"
#include "structures/structure_bsp_definitions.h"
#ifdef HALO_DREAMCAST
#include "structures/structures.h" /* port: (MAXIMUM_CLUSTER_PORTALS_PER_STRUCTURE) */
#include "structures/cluster_partitions.h" /* port: (the partitions' change counts: --objects-walked-once) */
#include "dc_bench.h" /* port: (DC_PREP_COUNT, phase N7's probe) */
#include "dc_visibility.h" /* port: (phase N24's visibility kernel) */
#include "dc_native_prep.h" /* port: (phase NF-P's native preparation) */
#if defined(HALO_DC_HV_CLUSTERS) || defined(HALO_DC_HV_OPEN_WALK) || defined(HALO_DC_HV_COUNTS)
#include "dc_hv.h" /* port: (phase HV4's C1 and VW) */
#endif
#include "dc_highwater.h" /* port: (HIGHWATER) */
#endif
#if defined(HALO_DC_FAR_VERSIONS) || defined(HALO_DC_FAR_STRUCTURE)
#include "dc_geometry.h" /* port: (phase BAE: the far versions' records; G1F's far structure) */
#include "dc_xbox_native.h" /* port: (dc_geometry_block) */
#endif
#ifdef HALO_DC_FAR_STRUCTURE
#include "main/main.h" /* port: (phase G1F: main_get_window_count) */
#endif
#include "tag_files/tag_groups.h"

/* ---------- constants */

enum
{
	_intersection_out,
	_intersection_spanning,
	_intersection_in,
	_portal_hull_from_portal_succeeded = 0,
	_portal_hull_from_portal_discarded,
	_portal_hull_from_portal_degenerate,
	MAXIMUM_PORTAL_HULL_VERTICES = 256,
	/* port: how deep structure_visibility_build_surfaces_traverse_node goes
	in a bsp (from the map) before it stops: four times the deepest bsp the
	tools' leaf maps hold (leaf_map.c's 256-node stack), where the retail
	bsps are at most 66 deep */
	MAXIMUM_STRUCTURE_BSP_TRAVERSAL_DEPTH = 1024,
	COMPRESSED_STRUCTURE_VERTEX_SIZE = 0x20,
	_shader_type_environment = 3,
};

/* ---------- macros */

#define valid_portal_hull(hull) \
	((hull) && (hull)->vertex_count >= 0 && \
	(hull)->vertex_count <= MAXIMUM_PORTAL_HULL_VERTICES)
#define structure_visibility_shader_environment_get(shader) \
	((struct structure_visibility_shader_environment *)shader_get_and_verify_type( \
		(shader), _shader_type_environment))

/* ---------- structures */

struct structure_visibility_sky
{
	struct tag_reference model;
};

struct portal_hull
{
	short vertex_count;
	word pad;
	real_point2d vertices[MAXIMUM_PORTAL_HULL_VERTICES];
};

struct structure_visibility_cluster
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

struct structure_visibility_subcluster
{
	real_rectangle3d world_bounds;
	struct tag_block surface_indices;
};

struct structure_visibility_surface_reference
{
	long surface_index;
	long bsp3d_node_index;
};

struct structure_visibility_surface
{
	word vertex_indices[NUMBER_OF_VERTICES_PER_TRIANGLE];
};

struct structure_visibility_portal
{
	short cluster_indices[2];
	long plane_index;
	real_point3d centroid;
	real bounding_radius;
	unsigned long flags;
	long unused[6];
	struct tag_block vertices;
};

struct structure_visibility_mirror
{
	real_plane3d plane;
	long unused[5];
	struct tag_reference shader;
	struct tag_block points;
};

struct structure_visibility_globals
{
	unsigned long *visited_cluster_flags;
	short rendered_cluster_indices[MAXIMUM_CLUSTERS_PER_STRUCTURE];
};

struct structure_visibility_shader_environment
{
	struct shader shader;
	byte unused[0x2E4];
	real mirror_index_of_refraction;
	real mirror_depth;
};

typedef char structure_visibility_cluster_size_assert[
	sizeof(struct structure_visibility_cluster) == 0x68 ? 1 : -1];
typedef char structure_visibility_subcluster_size_assert[
	sizeof(struct structure_visibility_subcluster) == 0x24 ? 1 : -1];
typedef char structure_visibility_portal_size_assert[
	sizeof(struct structure_visibility_portal) == 0x40 ? 1 : -1];
typedef char structure_visibility_mirror_size_assert[
	sizeof(struct structure_visibility_mirror) == 0x40 ? 1 : -1];
typedef char structure_visibility_shader_environment_refraction_offset_assert[
	offsetof(struct structure_visibility_shader_environment, mirror_index_of_refraction) == 0x30C ? 1 : -1];

/* ---------- prototypes */

static short bounding_rectangles_intersect(
	real_rectangle3d const *test_rectangle,
	real_rectangle3d const *rectangle);
static long planes_intersect_rectangle(
	real_rectangle3d const *bounds,
	short cull_plane_count,
	real_plane3d const *cull_planes);
static void grow_clipping_rectangle_by_portal_hull(
	real_rectangle2d *rectangle,
	struct portal_hull const *hull);
static boolean points_within_distance(
	short point_count,
	real_point3d const *points,
	real distance);
static short portal_hull_from_points(
	struct render_camera const *camera,
	struct render_frustum const *frustum,
	real_plane3d const *plane,
	short vertex_count,
	real_point3d const *vertices,
	short winding,
	struct portal_hull *result);
static short portal_hull_from_portal(
	short portal_index,
	boolean direction,
	struct portal_hull *result);
static void structure_visibility_render_debug_portal_hull(
	struct portal_hull const *hull,
	real_argb_color const *color,
	real offset);
static void structure_visibility_traverse_cluster(
	short cluster_index,
	struct portal_hull const *visible_region);
#if defined(HALO_DC_HV_CLUSTERS) || defined(HALO_DC_HV_OPEN_WALK)
/* port: (phase HV4's C1) the view's cell's blocked clusters (dc_hv.c), or NULL: set once a view before the walk */
static uint32_t const *hv_clusters_blocked;
#endif
#if defined(HALO_DC_POPCOUNT_INLINE) || defined(HALO_DC_SMALL_WINS_22_AB) || defined(HALO_DC_SW7_AB)
/* port: (build.py --popcount-inline; the A/B program's window --small-wins-22-ab: small-wins step 22, P1) the surface
masks' bit count inline: the SH-4 has no popcount, so __builtin_popcountl is a call of libgcc's __popcountsi2 (2,750 a
frame at 4 views, N88's trace, 0.35 model ms), and most words added no surface at all */
#ifdef HALO_DC_SMALL_WINS_22_AB
#define POPCOUNT_INLINE DC_AB3(DC_AB3_POPCOUNT_INLINE)
#elif defined(HALO_DC_SW7_AB)
#define POPCOUNT_INLINE DC_SW7_POPCOUNT_ON /* (phase SW7's A/B, dc_bench.h) */
#else
#define POPCOUNT_INLINE 1
#endif
static inline unsigned long surface_popcount_inline(
	unsigned long bits)
{
	if (bits == 0)
	{
		return 0;
	}
	bits = bits - ((bits >> 1) & 0x55555555ul);
	bits = (bits & 0x33333333ul) + ((bits >> 2) & 0x33333333ul);
	bits = (bits + (bits >> 4)) & 0x0F0F0F0Ful;
	return (bits * 0x01010101ul) >> 24;
}
#define surface_popcount(bits) (POPCOUNT_INLINE ? surface_popcount_inline(bits) : (unsigned long)__builtin_popcountl(bits))
#else
#define surface_popcount(bits) __builtin_popcountl(bits)
#endif
/* port: (phase CF, build.py --frustum-kernel, or its A/B windows) */
#if defined(HALO_DC_FRUSTUM_KERNEL_AB)
#include "dc_bench.h"
#if defined(HALO_DC_FRUSTUM_KERNEL_AB_NULLS)
extern volatile int dc_frustum_kernel_nulls_on;
#define FRUSTUM_KERNEL (DC_AB5(DC_AB5_FRUSTUM_KERNEL) != 0 && dc_frustum_kernel_nulls_on)
#else
#define FRUSTUM_KERNEL (DC_AB5(DC_AB5_FRUSTUM_KERNEL) != 0)
#endif
#elif defined(HALO_DC_FRUSTUM_KERNEL)
#define FRUSTUM_KERNEL 1
#endif
#if defined(HALO_DC_FRUSTUM_CAMERA_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
#ifdef HALO_DC_SMALL_WINS_20_AB
#define FRUSTUM_CAMERA_ONCE DC_AB3(DC_AB3_FRUSTUM_CAMERA_ONCE)
#else
#define FRUSTUM_CAMERA_ONCE 1
#endif
#ifdef HALO_DC_FRUSTUM_CAMERA_ONCE_CHECK
/* port: (build.py --frustum-camera-once-check) each cluster frustum made
again by render_camera_build_frustum and compared, field by field, bit for
bit; a line every 4096 */
static void frustum_camera_once_check(
	const real_rectangle2d *frustum_bounds,
	const struct render_frustum *frustum)
{
	static unsigned long compared, differ;
	struct render_frustum original;

	csmemset(&original, 0, sizeof(original));
	render_camera_build_frustum(&render.camera, frustum_bounds, &original, TRUE);
	if (memcmp(&original, frustum, offsetof(struct render_frustum, projection_valid)) ||
		original.projection_valid != frustum->projection_valid ||
		memcmp(original.projection_matrix, frustum->projection_matrix,
			sizeof(original.projection_matrix) + sizeof(original.projection_world_to_screen)))
	{
		differ++;
		if (differ <= 8)
			printf("frustum-once: DIFFERENCE cluster frustum %lu\n", compared);
	}
	compared++;
	if (!(compared & 4095))
		printf("frustum-once: %lu compared, %lu differ\n", compared, differ);
}
#endif
#endif

static void structure_visibility_find_clusters(
	void);
static short structure_visibility_build_surfaces_traverse_clusters(
	long *surface_indices,
	short maximum_count,
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	real_rectangle3d const *bounding_box,
	short bounding_surface_count,
	real_plane3d const *bounding_surfaces,
	unsigned long *surface_flags,
	short cluster_count,
	short const *cluster_indices);
static short structure_visibility_build_surfaces_traverse_leaf(
	long leaf_index,
	real_rectangle3d const *parent_bounds,
	unsigned long *surface_flags,
	long *surface_indices,
	short maximum_count,
	real_point3d const *cull_sphere_center,
	real cull_sphere_radius,
	real_rectangle3d const *cull_bounds,
	short cull_plane_count,
	real_plane3d const *cull_planes,
	short intersection);
static short structure_visibility_build_surfaces_traverse_node(
	long node_index,
	real_rectangle3d const *parent_bounds,
	unsigned long *surface_flags,
	long *surface_indices,
	short maximum_count,
	real_point3d const *cull_sphere_center,
	real cull_sphere_radius,
	real_rectangle3d const *cull_bounds,
	short cull_plane_count,
	real_plane3d const *cull_planes,
	short intersection,
	short depth);
static void structure_visibility_traverse_subclusters(
	struct structure_bsp *structure);
static void structure_visibility_traverse_surface_lists(
	struct structure_bsp *structure);

/* ---------- globals */

boolean structures_use_pvs_for_vs;
boolean debug_portals;

static const real_plane3d screen_plane =
{
	{ 0.0f, 0.0f, -1.0f },
	0.01f,
};

static boolean warned_about_missing_subclusters;
/* port: whether a map's malformed bsp was reported (once each) */
static boolean warned_about_portal_hull_vertices;
static boolean warned_about_invalid_structure_bsp;
static boolean warned_about_rendered_clusters;
static boolean warned_about_structure_bsp_depth;
static boolean warned_about_environment_surfaces;
static struct structure_visibility_globals structure_visibility_globals;
static struct profile_section render_structure_visibility_portal_traversal =
	{ "render_structure_visibility_portal_traversal", NONE, TRUE };
static struct profile_section render_structure_visibility_subcluster_traversal =
	{ "render_structure_visibility_subcluster_traversal", NONE, TRUE };
static struct profile_section render_structure_visibility_surface_traversal =
	{ "render_structure_visibility_surface_traversal", NONE, TRUE };
real structure_sphere_threshold = 2.0f;

/* ---------- public code */

void debug_pvs(
	boolean on)
{
	debug_portals = on;
	structures_use_pvs_for_vs = on;

	return;
}

void structure_visibility_find_camera(
	const struct render_camera *camera)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	long leaf_index = bsp3d_test_point(
		&TAG_BLOCK_GET_ELEMENT(&structure->collision_bsp, 0, struct collision_bsp)->bsp3d,
		0,
		&camera->position);

	if (leaf_index == NONE)
	{
		leaf_index = render.leaf_index;
		if (leaf_index < structure->leaves.count)
		{
			goto leaf_index_ready;
		}

		leaf_index = NONE;
	}

	render.leaf_index = leaf_index;

leaf_index_ready:
	render.cluster_index = NONE;
	render.visible_sky_index = NONE;
	render.visible_sky_model = FALSE;

	/* port: a leaf (from the map) that is no leaf, or in no cluster, is
	in none */
	if (leaf_index != NONE &&
		(leaf_index & LONG_MAX) < structure->leaves.count)
	{
		struct structure_leaf *leaf = TAG_BLOCK_GET_ELEMENT(
			&structure->leaves,
			leaf_index & LONG_MAX,
			struct structure_leaf);
		struct structure_cluster *cluster;
		struct structure_visibility_sky *sky;

		if (leaf->cluster_index < 0 || leaf->cluster_index >= structure->clusters.count)
		{
			return;
		}
		render.cluster_index = leaf->cluster_index;
		cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters, render.cluster_index, struct structure_cluster);
		render.visible_sky_index = cluster->sky_index;
		sky = (struct structure_visibility_sky *)scenario_get_sky(render.visible_sky_index);
		if (sky && sky->model.index != NONE)
		{
			render.visible_sky_model = TRUE;
		}
	}

	return;
}

/* ---------- private code */

#ifdef HALO_DREAMCAST
/* port: each subcluster's surfaces as words of the surface flags and the
bits it sets in each (its surface indices sorted, those past the bsp's
surfaces left out), made once a bsp at the first view that needs them. A
view ORs a visible subcluster's few words into the flags where it tested
and set its surfaces one at a time: hundreds a subcluster on Blood Gulch,
again for every view (structure_visibility_compute was preparation's
largest function with four views, Flycast 2026-10-22). The flags and the
count come out the same; a subcluster that could reach
MAXIMUM_RENDERED_ENVIRONMENT_SURFACES takes the surfaces one at a time */
struct subcluster_mask
{
	unsigned short word;
	unsigned short pad;
	unsigned long bits;
};

static struct
{
	struct structure_bsp const *structure;
	void const *clusters;
	long surface_count;
	long *cluster_first;        /* a cluster's first subcluster, in the order they are listed */
	long *subcluster_first;     /* a subcluster's first mask (one more: the last's end) */
	long *subcluster_surfaces;  /* its valid surfaces */
	struct subcluster_mask *masks;
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
	long in_place;              /* the converter's masks, read where they are (below): the three arrays above and
	                            the masks are not made; dc_native_prep_masks has this field too */
#endif
#line 529
#if defined(HALO_DC_GLOW_BAKE_AB) || defined(HALO_DC_GLOW_WALLS_READ) || defined(HALO_DC_CUTS_AB)
/* port: the converter's marks on a subcluster's surface references (glow_bake.py's MARK_*) read back. N69's A/B build
reads all three (bit 28 a glow on a wall, 29 a piece left out, 30 a cone's unused triangle); the 3-4-view cut (build.py
--split-glow-walls, an internal note, cut 2) reads bit 28 alone: a reference with bit 29 or 30 stays
a surface that is no surface, as in D53. build.py passes HALO_DC_GLOW_WALLS_READ in every build, so a map with the
marks draws its wall glows at every view count unless the cut (HALO_DC_SPLIT_GLOW_WALLS) is on */
#define GLOW_MARKS_BUILT 1
#ifdef HALO_DC_GLOW_BAKE_AB
#define GLOW_MARKS_READ 3
#define GLOW_MARKS_READ_MASK 0x70000000L
#else
#define GLOW_MARKS_READ 1
#define GLOW_MARKS_READ_MASK 0x10000000L
#endif
#endif

#ifdef GLOW_MARKS_BUILT
	struct subcluster_mask *baked[3];  /* each mark's surfaces' bits, by word (sorted) */
	long baked_count[3];
#endif
	boolean failed;
} subcluster_masks;

#ifdef GLOW_MARKS_BUILT
/* port: phase N69's A/B (build.py --glow-bake-ab): the converter marks a
reference to a surface it leaves out with bit 28 (a glow on a wall,
baked), 29 (a piece in the air, left out to size it) or 30 (a cone's
triangle its beam does not use; glow_bake.py's MARK_*), which every reader
skips as no surface. This build reads the marks back: the surface joins
its subcluster's masks, and a view in a window with the mark's DC_AB4 bit
has those surfaces' flags cleared after its subclusters are walked, so the
baseline windows draw the pieces and the others do not. A subcluster
walked one surface at a time (one that could reach the frame's limit)
leaves them out in every window */
#define GLOW_SURFACE_MARKS 0x70000000L
#define GLOW_SURFACE_FIRST_MARK 28
#endif

static int subcluster_mask_compare(void const *a, void const *b)
{
	long x = *(long const *)a, y = *(long const *)b;

	return x < y ? -1 : x > y;
}

static void subcluster_masks_free(void)
{
	/* (the game's free stops on NULL: debug_memory.c) */
	if (subcluster_masks.cluster_first)
		free(subcluster_masks.cluster_first);
	if (subcluster_masks.subcluster_first)
		free(subcluster_masks.subcluster_first);
	if (subcluster_masks.subcluster_surfaces)
		free(subcluster_masks.subcluster_surfaces);
	if (subcluster_masks.masks)
		free(subcluster_masks.masks);
#ifdef GLOW_MARKS_BUILT
	{
		long mark;

		for (mark = 0; mark < 3; mark++)
		{
			if (subcluster_masks.baked[mark])
				free(subcluster_masks.baked[mark]);
		}
	}
#endif
	csmemset(&subcluster_masks, 0, sizeof(subcluster_masks));
}

#ifdef GLOW_MARKS_BUILT
/* (the marked surfaces met while the masks are built, as bits by word for
each mark; a surface two subclusters name is noted twice and ORed once) */
static unsigned long *glow_bake_bits;  /* [mark][word] */
static long glow_bake_words;

static void glow_bake_note(
	long surface,
	long marks)
{
	long mark;

	for (mark = 0; mark < GLOW_MARKS_READ; mark++)
	{
		if (glow_bake_bits && (marks & (1L << mark)) && (surface >> LONG_BITS_BITS) < glow_bake_words)
			glow_bake_bits[mark * glow_bake_words + (surface >> LONG_BITS_BITS)] |= 1UL << (surface & (LONG_BITS - 1));
	}
}

static void glow_bake_masks(
	void)
{
	long mark;

	for (mark = 0; mark < GLOW_MARKS_READ; mark++)
	{
		unsigned long const *bits = &glow_bake_bits[mark * glow_bake_words];
		long word, count = 0;

		for (word = 0; word < glow_bake_words; word++)
			count += bits[word] != 0;
		subcluster_masks.baked[mark] = count ? malloc(count * sizeof(struct subcluster_mask)) : NULL;
		subcluster_masks.baked_count[mark] = 0;
		for (word = 0; subcluster_masks.baked[mark] && word < glow_bake_words; word++)
		{
			if (bits[word])
			{
				struct subcluster_mask *mask = &subcluster_masks.baked[mark][subcluster_masks.baked_count[mark]++];

				mask->word = (unsigned short)word;
				mask->pad = 0;
				mask->bits = bits[word];
			}
		}
		printf("halo: glow bake A/B: mark %ld, %ld words of surfaces\n", mark, subcluster_masks.baked_count[mark]);
	}
}
#endif

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
/* port: (phase CM4-M, an internal note 4.1 A1; build.py --campaign-surface-masks, the campaign disc
only) the campaign conversion (convert_map/surface_masks.py) writes each subcluster's masks into its surface_indices block
in place of the indices: `count` longs, the first its valid surface count (what subcluster_surfaces[] held), then the masks,
a pair of longs each (a word, its bits; struct subcluster_mask) in ascending words. The BSP is marked by its first
cluster's unused[0]. The runtime builds nothing of its own for a marked BSP but cluster_first (a long a cluster), reads the
rest where it lies in the tag cache, and where a subcluster's surfaces were taken one at a time takes the bits of its masks
in ascending order (the tag's lists were unsorted: the same surfaces). A BSP the converter left alone (no mark) is built
as before */
#define SUBCLUSTER_MASKS_MARK 0x4D534B31L

static boolean subcluster_masks_marked(
	struct structure_bsp const *structure)
{
	return structure->clusters.count > 0 &&
		((struct structure_visibility_cluster const *)structure->clusters.address)->unused[0] == SUBCLUSTER_MASKS_MARK;
}

/* (a marked BSP's subcluster: its valid surface count, and its masks from first to end) */
static struct subcluster_mask const *subcluster_masks_in_place(
	struct structure_visibility_subcluster const *subcluster,
	long *surfaces,
	struct subcluster_mask const **end)
{
	long const *block = (long const *)subcluster->surface_indices.address;
	long count = subcluster->surface_indices.count;

	if (count <= 0)
	{
		*surfaces = 0;
		*end = NULL;
		return NULL;
	}
	*surfaces = block[0];
	*end = (struct subcluster_mask const *)(block + 1) + (count - 1) / 2;
	return (struct subcluster_mask const *)(block + 1);
}

static boolean subcluster_masks_build_in_place(
	struct structure_bsp const *structure)
{
	long cluster_index, subcluster = 0;

	subcluster_masks.cluster_first = malloc((structure->clusters.count + 1) * sizeof(long));
	if (!subcluster_masks.cluster_first)
	{
		subcluster_masks_free();
		subcluster_masks.structure = structure;
		subcluster_masks.clusters = structure->clusters.address;
		subcluster_masks.surface_count = structure->surfaces.count;
		subcluster_masks.failed = TRUE;
		return FALSE;
	}
	for (cluster_index = 0; cluster_index < structure->clusters.count; cluster_index++)
	{
		struct structure_visibility_cluster *cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters, (short)cluster_index,
			struct structure_visibility_cluster);

		subcluster_masks.cluster_first[cluster_index] = subcluster;
		subcluster += cluster->subclusters.count;
	}
	subcluster_masks.cluster_first[structure->clusters.count] = subcluster;
	subcluster_masks.in_place = TRUE;
	printf("halo: structure visibility: %ld subclusters' masks in place (the converter's)\n", subcluster);
	return TRUE;
}
#endif

#line 648
static boolean subcluster_masks_build(
	struct structure_bsp const *structure)
{
	long cluster_index, subcluster_total = 0, reference_total = 0, longest = 0, mask_total = 0, subcluster = 0;
	long *sorted = NULL;

	if (subcluster_masks.structure == structure && subcluster_masks.clusters == structure->clusters.address &&
		subcluster_masks.surface_count == structure->surfaces.count)
	{
		return !subcluster_masks.failed;
	}
	subcluster_masks_free();
	subcluster_masks.structure = structure;
	subcluster_masks.clusters = structure->clusters.address;
	subcluster_masks.surface_count = structure->surfaces.count;
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
	if (subcluster_masks_marked(structure))
		return subcluster_masks_build_in_place(structure);
#endif
#line 663
	for (cluster_index = 0; cluster_index < structure->clusters.count; cluster_index++)
	{
		struct structure_visibility_cluster *cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters, (short)cluster_index,
			struct structure_visibility_cluster);
		long subcluster_index;

		subcluster_total += cluster->subclusters.count;
		for (subcluster_index = 0; subcluster_index < cluster->subclusters.count; subcluster_index++)
		{
			struct structure_visibility_subcluster *entry = TAG_BLOCK_GET_ELEMENT(&cluster->subclusters,
				(short)subcluster_index, struct structure_visibility_subcluster);

			reference_total += entry->surface_indices.count;
			longest = MAX(longest, entry->surface_indices.count);
		}
	}
	subcluster_masks.cluster_first = malloc((structure->clusters.count + 1) * sizeof(long));
	subcluster_masks.subcluster_first = malloc((subcluster_total + 1) * sizeof(long));
	subcluster_masks.subcluster_surfaces = malloc((subcluster_total + 1) * sizeof(long));
	/* (no more masks than surface references; given back below) */
	subcluster_masks.masks = malloc((reference_total + 1) * sizeof(struct subcluster_mask));
	sorted = malloc((longest + 1) * sizeof(long));
#ifdef GLOW_MARKS_BUILT
	glow_bake_words = (structure->surfaces.count + LONG_BITS - 1) >> LONG_BITS_BITS;
	/* (the game's malloc and free: cseries.h's match_ pair; calloc is not theirs) */
	glow_bake_bits = malloc((3 * glow_bake_words + 1) * sizeof(unsigned long));
	if (glow_bake_bits)
		csmemset(glow_bake_bits, 0, (3 * glow_bake_words + 1) * sizeof(unsigned long));
#endif
	if (!subcluster_masks.cluster_first || !subcluster_masks.subcluster_first ||
		!subcluster_masks.subcluster_surfaces || !subcluster_masks.masks || !sorted)
	{
		if (sorted)
			free(sorted);
#ifdef GLOW_MARKS_BUILT
		if (glow_bake_bits)
			free(glow_bake_bits);
		glow_bake_bits = NULL;
#endif
		subcluster_masks_free();
		subcluster_masks.structure = structure;
		subcluster_masks.clusters = structure->clusters.address;
		subcluster_masks.surface_count = structure->surfaces.count;
		subcluster_masks.failed = TRUE;
		return FALSE;
	}
	for (cluster_index = 0; cluster_index < structure->clusters.count; cluster_index++)
	{
		struct structure_visibility_cluster *cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters, (short)cluster_index,
			struct structure_visibility_cluster);
		long subcluster_index;

		subcluster_masks.cluster_first[cluster_index] = subcluster;
		for (subcluster_index = 0; subcluster_index < cluster->subclusters.count; subcluster_index++, subcluster++)
		{
			struct structure_visibility_subcluster *entry = TAG_BLOCK_GET_ELEMENT(&cluster->subclusters,
				(short)subcluster_index, struct structure_visibility_subcluster);
			long const *indices = TAG_BLOCK_GET_ELEMENT(&entry->surface_indices, 0, long);
			long count = 0, index;

			for (index = 0; index < entry->surface_indices.count; index++)
			{
				long surface = indices[index];

#ifdef GLOW_MARKS_BUILT
				if (surface > 0 && (surface & GLOW_SURFACE_MARKS) && !(surface & GLOW_SURFACE_MARKS & ~GLOW_MARKS_READ_MASK) &&
					(surface & ~GLOW_SURFACE_MARKS) < structure->surfaces.count)
				{
					glow_bake_note(surface & ~GLOW_SURFACE_MARKS, (surface & GLOW_SURFACE_MARKS) >> GLOW_SURFACE_FIRST_MARK);
					surface &= ~GLOW_SURFACE_MARKS;
				}
#endif
				/* (as the walk skips them: a surface index that is no surface) */
				if ((unsigned long)surface < (unsigned long)structure->surfaces.count)
					sorted[count++] = surface;
			}
			qsort(sorted, count, sizeof(long), subcluster_mask_compare);
			subcluster_masks.subcluster_first[subcluster] = mask_total;
			subcluster_masks.subcluster_surfaces[subcluster] = count;
			for (index = 0; index < count; index++)
			{
				unsigned short word = (unsigned short)(sorted[index] >> LONG_BITS_BITS);

				if (mask_total == subcluster_masks.subcluster_first[subcluster] ||
					subcluster_masks.masks[mask_total - 1].word != word)
				{
					subcluster_masks.masks[mask_total].word = word;
					subcluster_masks.masks[mask_total].pad = 0;
					subcluster_masks.masks[mask_total].bits = 0;
					mask_total++;
				}
				subcluster_masks.masks[mask_total - 1].bits |= 1UL << (sorted[index] & (LONG_BITS - 1));
			}
		}
	}
	subcluster_masks.cluster_first[structure->clusters.count] = subcluster;
	subcluster_masks.subcluster_first[subcluster] = mask_total;
	free(sorted);
#ifdef GLOW_MARKS_BUILT
	if (glow_bake_bits)
	{
		glow_bake_masks();
		free(glow_bake_bits);
		glow_bake_bits = NULL;
	}
#endif
	{
		struct subcluster_mask *fitted = realloc(subcluster_masks.masks, (mask_total + 1) * sizeof(struct subcluster_mask));

		if (fitted)
			subcluster_masks.masks = fitted;
	}
	printf("halo: structure visibility: %ld subclusters' %ld surface references as %ld masks (%ld KB)\n",
		subcluster_total, reference_total, mask_total,
		(long)(((mask_total + 1) * sizeof(struct subcluster_mask) + (subcluster_total + 1) * 2 * sizeof(long) +
			(structure->clusters.count + 1) * sizeof(long)) / 1024));
	return TRUE;
}

#ifdef HALO_DC_PROBE_CM3_BUILD_TIMES
/* port: (phase CM3, measurement only) a per-BSP block's build timed at its first use, for the campaign's load points */
static boolean subcluster_masks_build_cm3_timed(struct structure_bsp const *structure)
{
	extern unsigned long long dc_bench_now(void);
	unsigned long long cm3_start = dc_bench_now();
	boolean cm3_result = subcluster_masks_build(structure);
	unsigned long cm3_us = (unsigned long)(dc_bench_now() - cm3_start);

	if (cm3_us >= 200)
		printf("halo: cm3: subcluster_masks_build %lu us\n", cm3_us);
	return cm3_result;
}
#define subcluster_masks_build subcluster_masks_build_cm3_timed
#endif

#ifdef HALO_DC_PROBE_CM4M_MASKS
/* port: (phase CM4-M, measurement only) a BSP's masks as the walk reads them, a line a subcluster with its hash (the
runtime's own build or the converter's masks in place: the same text, so the two conversions' logs compare line for line) */
static boolean subcluster_masks_build_cm4m_dumped(struct structure_bsp const *structure)
{
	extern unsigned long long dc_bench_now(void);
	static struct structure_bsp const *dumped;
	static void const *dumped_clusters;
	unsigned long long cm4m_start = dc_bench_now();
	boolean cm4m_result = subcluster_masks_build(structure);
	unsigned long cm4m_us = (unsigned long)(dc_bench_now() - cm4m_start);

	if (cm4m_result && (dumped != structure || dumped_clusters != structure->clusters.address))
	{
		long cluster_index, number = 0, masks_total = 0, surfaces_total = 0;
		unsigned long total_hash = 2166136261UL;

		dumped = structure;
		dumped_clusters = structure->clusters.address;
		printf("halo: cm4m: build %lu us\n", cm4m_us);
		for (cluster_index = 0; cluster_index < structure->clusters.count; cluster_index++)
		{
			struct structure_visibility_cluster *cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters,
				(short)cluster_index, struct structure_visibility_cluster);
			long subcluster_index;

			for (subcluster_index = 0; subcluster_index < cluster->subclusters.count; subcluster_index++, number++)
			{
				struct structure_visibility_subcluster *entry = TAG_BLOCK_GET_ELEMENT(&cluster->subclusters,
					(short)subcluster_index, struct structure_visibility_subcluster);
				long surfaces;
				struct subcluster_mask const *mask, *end;
				unsigned long hash = 2166136261UL;

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
				if (subcluster_masks.in_place)
				{
					mask = subcluster_masks_in_place(entry, &surfaces, &end);
				}
				else
#endif
				{
					surfaces = subcluster_masks.subcluster_surfaces[number];
					mask = &subcluster_masks.masks[subcluster_masks.subcluster_first[number]];
					end = &subcluster_masks.masks[subcluster_masks.subcluster_first[number + 1]];
				}
				hash = (hash ^ (unsigned long)surfaces) * 16777619UL;
				for (; mask && mask < end; mask++)
				{
					hash = (hash ^ (unsigned long)mask->word) * 16777619UL;
					hash = (hash ^ mask->bits) * 16777619UL;
					masks_total++;
				}
				surfaces_total += surfaces;
				total_hash = (total_hash ^ hash) * 16777619UL;
				printf("halo: cm4m: s %ld %ld %08lx\n", number, surfaces, hash);
			}
		}
		printf("halo: cm4m: bsp clusters %ld subclusters %ld masks %ld surfaces %ld hash %08lx\n",
			(long)structure->clusters.count, number, masks_total, surfaces_total, total_hash);
	}
	return cm4m_result;
}
#undef subcluster_masks_build
#define subcluster_masks_build subcluster_masks_build_cm4m_dumped
#endif
#endif
#line 798

#ifdef HALO_DC_FAR_VERSIONS
/* port: phase BAE (an internal note; build.py --far-versions): a far version is a structure material
the converter made in place of other surfaces (far_versions.py: Boarding Action's ships, each as the other ship's
players see it, merged and re-baked), its GEOM block's record naming its eye box, the surfaces it replaces and, by
zone (a subcluster), the far surfaces over the originals that subcluster names, as masks of the surface flags. No
cluster names the far surfaces, so the walk never sets them: a view whose eye is in the box clears the originals
after its subclusters are walked and, where it cleared any, sets the far surfaces of each zone whose subcluster the
walk saw (far_versions.seen, a bit a subcluster, set by the walk): the walk's culling holds for the far version. The
record is read in place from the block (the tag cache): on the heap only the seen bits, a bit a subcluster */
#define FAR_VERSIONS_MOST 8

static struct
{
	struct structure_bsp const *structure;
	long surface_count;
	long count;
	struct
	{
		real_point3d low, high;
		long far_surfaces, far_first_surface;
		struct dc_geometry_header const *block;
		struct dc_geometry_far_mask const *masks, *pool; /* (the version's originals; the zones' masks) */
		struct dc_geometry_far_zone const *zones;
		long mask_count, zone_count;
	} versions[FAR_VERSIONS_MOST];
	unsigned long *seen;            /* (the view's subclusters past the frustum test, a bit each) */
	long seen_words;
	boolean on;                     /* (phase BAE2: the view draws them; DC_FAR_VERSIONS_ON, an A/B's window) */
} far_versions;

static void far_versions_build(
	struct structure_bsp const *structure)
{
	long lightmap_index;

	if (far_versions.seen)
		free(far_versions.seen);
	csmemset(&far_versions, 0, sizeof(far_versions));
	far_versions.structure = structure;
	far_versions.surface_count = structure->surfaces.count;
	for (lightmap_index = 0; lightmap_index < structure->lightmaps.count; lightmap_index++)
	{
		struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(&structure->lightmaps, (short)lightmap_index,
			struct structure_lightmap);
		long material_index;

		for (material_index = 0; material_index < lightmap->materials.count; material_index++)
		{
			struct structure_material *material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials,
				(short)material_index, struct structure_material);
			struct dc_geometry_header const *block = dc_geometry_block(&material->vertices);
			struct dc_geometry_far const *record;
			long index = far_versions.count;

			if (!block || block->kind != DC_GEOMETRY_KIND_STRUCTURE || !(block->flags & DC_GEOMETRY_FAR) ||
				!block->shaded_twin || index >= FAR_VERSIONS_MOST)
				continue;
			record = (struct dc_geometry_far const *)((char const *)block + block->shaded_twin);
			if (record->magic[0] != 'F' || record->magic[1] != 'A' || record->magic[2] != 'R' ||
				(record->magic[3] != 'V' && record->magic[3] != '1') || material->first_surface_index < 0 ||
				material->first_surface_index + material->surface_count > structure->surfaces.count)
				continue;
			far_versions.versions[index].low.x = record->low[0];
			far_versions.versions[index].low.y = record->low[1];
			far_versions.versions[index].low.z = record->low[2];
			far_versions.versions[index].high.x = record->high[0];
			far_versions.versions[index].high.y = record->high[1];
			far_versions.versions[index].high.z = record->high[2];
			far_versions.versions[index].far_surfaces = material->surface_count;
			far_versions.versions[index].far_first_surface = material->first_surface_index;
			far_versions.versions[index].block = block;
			far_versions.versions[index].mask_count = (long)record->mask_count;
			far_versions.versions[index].zone_count = (long)record->zone_count;
			far_versions.versions[index].masks = (struct dc_geometry_far_mask const *)(record + 1);
			far_versions.versions[index].zones = (struct dc_geometry_far_zone const *)
				(far_versions.versions[index].masks + record->mask_count);
			far_versions.versions[index].pool = (struct dc_geometry_far_mask const *)
				(far_versions.versions[index].zones + record->zone_count);
			far_versions.count++;
		}
	}
	if (far_versions.count && subcluster_masks.cluster_first)
	{
		long subclusters = subcluster_masks.cluster_first[structure->clusters.count];

		far_versions.seen_words = (subclusters + LONG_BITS - 1) >> LONG_BITS_BITS;
		far_versions.seen = malloc((far_versions.seen_words + 1) * sizeof(unsigned long));
	}
	if (!far_versions.seen)
		far_versions.count = 0;
	if (far_versions.count)
		printf("halo: far versions: %ld (%ld subclusters' bits)\n", far_versions.count, far_versions.seen_words);
}

/* (a mask's surfaces cleared from the view's flags: how many were set) */
static unsigned long far_versions_clear(
	struct dc_geometry_far_mask const *mask,
	long count)
{
	unsigned long cleared_total = 0;
	long index;

	for (index = 0; index < count; index++, mask++)
	{
		unsigned long cleared = render.environment_surface_flags[mask->word] & mask->bits;

		if (cleared)
		{
			unsigned long cleared_count = surface_popcount(cleared);

			render.environment_surface_flags[mask->word] &= ~mask->bits;
			render.environment_surface_count -= cleared_count;
			cleared_total += cleared_count;
		}
	}
	return cleared_total;
}

/* (the view's walk begins: no subcluster seen) */
static void far_versions_view_begin(
	struct structure_bsp const *structure)
{
	if (far_versions.structure != structure || far_versions.surface_count != structure->surfaces.count)
		far_versions_build(structure);
	far_versions.on = DC_FAR_VERSIONS_ON;
	if (far_versions.seen && far_versions.on)
		csmemset(far_versions.seen, 0, far_versions.seen_words * sizeof(unsigned long));
}

/* the view's far versions: each whose box holds the eye in place of what it replaces, zone by zone */
static void far_versions_view(
	struct structure_bsp const *structure)
{
	real_point3d const *eye = &render.camera.position;
	long index;

	if (far_versions.structure != structure || !far_versions.seen || !far_versions.on)
		return;
	for (index = 0; index < far_versions.count; index++)
	{
		long zone;

		if (eye->x < far_versions.versions[index].low.x || eye->x > far_versions.versions[index].high.x ||
			eye->y < far_versions.versions[index].low.y || eye->y > far_versions.versions[index].high.y ||
			eye->z < far_versions.versions[index].low.z || eye->z > far_versions.versions[index].high.z)
			continue;
		/* (none set if the frame's limit could be passed: the originals stay) */
		if (render.environment_surface_count + far_versions.versions[index].far_surfaces >
			MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
			continue;
		if (!far_versions_clear(far_versions.versions[index].masks, far_versions.versions[index].mask_count))
			continue;
#ifdef HALO_DC_PROBE_FAR_CLEAR_ONLY
		/* (PROBE, phase BAE2: the far ship left out, nothing in its place: what any far version can buy) */
		continue;
#endif
		for (zone = 0; zone < far_versions.versions[index].zone_count; zone++)
		{
			struct dc_geometry_far_zone const *z = &far_versions.versions[index].zones[zone];
			struct dc_geometry_far_mask const *mask;
			long k;

			if ((long)z->subcluster >= far_versions.seen_words * LONG_BITS ||
				!(far_versions.seen[z->subcluster >> LONG_BITS_BITS] & (1UL << (z->subcluster & (LONG_BITS - 1)))))
				continue;
			mask = &far_versions.versions[index].pool[z->far_first];
			for (k = 0; k < (long)z->far_count; k++, mask++)
			{
				unsigned long added = mask->bits & ~render.environment_surface_flags[mask->word];

				render.environment_surface_flags[mask->word] |= mask->bits;
				render.environment_surface_count += surface_popcount(added);
			}
		}
	}
}

/* (whether a version replaces a surface: its originals' masks by word, a binary search) */
static boolean far_versions_replaces(
	long index,
	long surface)
{
	struct dc_geometry_far_mask const *masks = far_versions.versions[index].masks;
	long low = 0, high = far_versions.versions[index].mask_count - 1;
	unsigned long word = (unsigned long)surface >> LONG_BITS_BITS;

	while (low <= high)
	{
		long middle = (low + high) / 2;

		if (masks[middle].word == word)
			return (masks[middle].bits & (1UL << (surface & (LONG_BITS - 1)))) != 0;
		if (masks[middle].word < word)
			low = middle + 1;
		else
			high = middle - 1;
	}
	return FALSE;
}

/* port: (phase BAE) a shadow's surfaces in a view that draws a far version in place of some of them: those it
replaces taken out, and the version's surfaces whose meshlets meet the shadow's box put in (the shadow falls on what
is drawn). Returns the new count */
long structure_far_versions_shadow(
	long *surface_indices,
	long surface_count,
	long maximum_count,
	real_rectangle3d const *bounding_box)
{
	real_point3d const *eye = &render.camera.position;
	long index;

	if (far_versions.structure != global_structure_bsp_get() || !far_versions.on)
		return surface_count;
	for (index = 0; index < far_versions.count; index++)
	{
		struct dc_geometry_header const *block = far_versions.versions[index].block;
		struct dc_geometry_meshlet const *meshlets;
		long kept = 0, read, meshlet;
		boolean replaced = FALSE;

		if (!block ||
			eye->x < far_versions.versions[index].low.x || eye->x > far_versions.versions[index].high.x ||
			eye->y < far_versions.versions[index].low.y || eye->y > far_versions.versions[index].high.y ||
			eye->z < far_versions.versions[index].low.z || eye->z > far_versions.versions[index].high.z)
			continue;
		for (read = 0; read < surface_count; read++)
		{
			long surface = surface_indices[read];

			if (surface >= 0 && surface < far_versions.surface_count && far_versions_replaces(index, surface))
			{
				replaced = TRUE;
				continue;
			}
			surface_indices[kept++] = surface;
		}
		surface_count = kept;
		if (!replaced)
			continue;
		meshlets = (struct dc_geometry_meshlet const *)((char const *)block + sizeof(struct dc_geometry_header));
		for (meshlet = 0; meshlet < block->meshlet_count; meshlet++)
		{
			struct dc_geometry_meshlet const *m = &meshlets[meshlet];
			uint16_t const *surfaces = (uint16_t const *)((char const *)block + m->surfaces_offset);
			long triangle;

			if (m->center[0] + m->radius < bounding_box->x0 || m->center[0] - m->radius > bounding_box->x1 ||
				m->center[1] + m->radius < bounding_box->y0 || m->center[1] - m->radius > bounding_box->y1 ||
				m->center[2] + m->radius < bounding_box->z0 || m->center[2] - m->radius > bounding_box->z1)
				continue;
			for (triangle = 0; triangle < m->triangle_count && surface_count < maximum_count; triangle++)
			{
				if (surfaces[triangle] != DC_GEOMETRY_NO_VERTEX)
					surface_indices[surface_count++] = far_versions.versions[index].far_first_surface + surfaces[triangle];
			}
		}
	}
	return surface_count;
}
#endif

#ifdef HALO_DC_FAR_STRUCTURE
/* port: phase G1F (an internal note; build.py --far-structure, off; the converter's
--trim-far-structure): the map's far structure is one structure material the converter made (far_versions.py,
apply_zones), a far version a zone, a zone a subcluster: the subcluster's own opaque triangles merged, collapsed
outward within a pixel at its distance and re-baked, drawn in one pass. The walk chooses a subcluster at a time:
a subcluster it sees whose box lies past its zone's distance from the eye has its originals' bits cleared and its far
surfaces' set (its zone's masks, read in place from the block's record in the tag cache), so the walk's culling holds
and nothing is listed twice. On the heap: a short a subcluster (its zone) */
#ifndef HALO_DC_FAR_STRUCTURE_SCALE
#define HALO_DC_FAR_STRUCTURE_SCALE 1.0f
#endif
#ifndef HALO_DC_FAR_STRUCTURE_MIN_VIEWS
#define HALO_DC_FAR_STRUCTURE_MIN_VIEWS 2
#endif

static struct
{
	struct structure_bsp const *structure;
	long surface_count;
	struct dc_geometry_far_structure_zone const *zones;
	struct dc_geometry_far_mask const *pool;
	short *zone_of;                 /* (a subcluster's zone, NONE for none) */
	long subclusters;
	float scale;                    /* (the view's: a zone's 2-view distance times this) */
	boolean on;                     /* (the view's) */
} far_structure;

static void far_structure_build(
	struct structure_bsp const *structure)
{
	long lightmap_index;

	if (far_structure.zone_of)
		free(far_structure.zone_of);
	csmemset(&far_structure, 0, sizeof(far_structure));
	far_structure.structure = structure;
	far_structure.surface_count = structure->surfaces.count;
	if (!subcluster_masks.cluster_first)
		return;
	far_structure.subclusters = subcluster_masks.cluster_first[structure->clusters.count];
	for (lightmap_index = 0; lightmap_index < structure->lightmaps.count && !far_structure.zones; lightmap_index++)
	{
		struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(&structure->lightmaps, (short)lightmap_index,
			struct structure_lightmap);
		long material_index;

		for (material_index = 0; material_index < lightmap->materials.count; material_index++)
		{
			struct structure_material *material = TAG_BLOCK_GET_ELEMENT(&lightmap->materials,
				(short)material_index, struct structure_material);
			struct dc_geometry_header const *block = dc_geometry_block(&material->vertices);
			struct dc_geometry_far_zones const *record;
			long zone;

			if (!block || block->kind != DC_GEOMETRY_KIND_STRUCTURE || !(record = dc_geometry_far_zones(block)))
				continue;
			far_structure.zone_of = malloc((far_structure.subclusters + 1) * sizeof(short));
			if (!far_structure.zone_of)
				return;
			for (zone = 0; zone <= far_structure.subclusters; zone++)
				far_structure.zone_of[zone] = NONE;
			far_structure.zones = (struct dc_geometry_far_structure_zone const *)(record + 1);
			far_structure.pool = (struct dc_geometry_far_mask const *)(far_structure.zones + record->zone_count);
			for (zone = 0; zone < (long)record->zone_count; zone++)
			{
				if ((long)far_structure.zones[zone].subcluster < far_structure.subclusters)
					far_structure.zone_of[far_structure.zones[zone].subcluster] = (short)zone;
			}
			printf("halo: far structure: %lu zones of %ld subclusters\n", (unsigned long)record->zone_count,
				far_structure.subclusters);
			break;
		}
	}
}

/* (the view's walk begins: whether this view draws far versions, and its scale) */
static void far_structure_view_begin(
	struct structure_bsp const *structure)
{
	short windows = main_get_window_count();

	if (far_structure.structure != structure || far_structure.surface_count != structure->surfaces.count)
		far_structure_build(structure);
	/* (a 2-view view's pixel is a 1-view view's; 3 and 4 views are half as wide: their pixel twice the size, a zone's
	distance half) */
	far_structure.on = far_structure.zone_of && windows >= HALO_DC_FAR_STRUCTURE_MIN_VIEWS;
	far_structure.scale = (windows >= 3 || DC_N148_AT2(DC_N148_FAR_ZONES_HALF) ? 0.5f : 1.0f) * HALO_DC_FAR_STRUCTURE_SCALE;
}

/* a subcluster seen, its words ORed in: its far version in place of its originals when its box is past its zone's
distance from the eye */
static inline void far_structure_subcluster(
	long number,
	real_rectangle3d const *bounds)
{
	real_point3d const *eye = &render.camera.position;
	struct dc_geometry_far_structure_zone const *zone;
	struct dc_geometry_far_mask const *mask;
	real dx, dy, dz, reach;
	long zone_index, k;

	zone_index = far_structure.zone_of[number];
	if (zone_index == NONE)
		return;
	zone = &far_structure.zones[zone_index];
	dx = eye->x < bounds->x0 ? bounds->x0 - eye->x : eye->x > bounds->x1 ? eye->x - bounds->x1 : 0.0f;
	dy = eye->y < bounds->y0 ? bounds->y0 - eye->y : eye->y > bounds->y1 ? eye->y - bounds->y1 : 0.0f;
	dz = eye->z < bounds->z0 ? bounds->z0 - eye->z : eye->z > bounds->z1 ? eye->z - bounds->z1 : 0.0f;
	reach = zone->reach * far_structure.scale;
	if (dx * dx + dy * dy + dz * dz < reach * reach)
		return;
	mask = &far_structure.pool[zone->mine_first];
	for (k = 0; k < (long)zone->mine_count; k++, mask++)
	{
		unsigned long cleared = render.environment_surface_flags[mask->word] & mask->bits;

		render.environment_surface_flags[mask->word] &= ~mask->bits;
		render.environment_surface_count -= surface_popcount(cleared);
	}
	mask = &far_structure.pool[zone->far_first];
	for (k = 0; k < (long)zone->far_count; k++, mask++)
	{
		unsigned long added = mask->bits & ~render.environment_surface_flags[mask->word];

		render.environment_surface_flags[mask->word] |= mask->bits;
		render.environment_surface_count += surface_popcount(added);
	}
}
#endif

#if defined(DC_NATIVE_PREP_BUILT) && defined(DC_VISIBILITY_KERNEL_BUILT)
/* port: (phase NF-P) the far versions' seen bits the native walk sets, as the C's walk sets them */
#ifdef HALO_DC_FAR_VERSIONS
#define NATIVE_PREP_SEEN (far_versions.on ? far_versions.seen : NULL)
#define NATIVE_PREP_SEEN_WORDS (far_versions.seen_words)
#else
#define NATIVE_PREP_SEEN NULL
#define NATIVE_PREP_SEEN_WORDS 0
#endif
/* port: (phase NF-P's native-prep-check) the subclusters' masks as dc_native_prep.c reads them, in this order */
typedef char native_prep_masks_layout_assert[
	offsetof(__typeof__(subcluster_masks), subcluster_first) - offsetof(__typeof__(subcluster_masks), cluster_first) ==
	sizeof(long *) && offsetof(__typeof__(subcluster_masks), subcluster_surfaces) -
	offsetof(__typeof__(subcluster_masks), cluster_first) == 2 * sizeof(long *) &&
	offsetof(__typeof__(subcluster_masks), masks) - offsetof(__typeof__(subcluster_masks), cluster_first) ==
	3 * sizeof(long *) && sizeof(struct subcluster_mask) == sizeof(struct dc_native_prep_mask) ? 1 : -1];
#ifdef HALO_DC_NATIVE_PREP_CHECK
/* (the view's flags and count before the C's walk, put back for the native one, which must make the C's) */
static unsigned long native_prep_check_flags[BIT_VECTOR_SIZE_IN_LONGS(MAXIMUM_SURFACES_PER_STRUCTURE)];
static unsigned long native_prep_check_result[BIT_VECTOR_SIZE_IN_LONGS(MAXIMUM_SURFACES_PER_STRUCTURE)];
static long native_prep_check_count;

static void native_prep_check_save(
	void)
{
	csmemcpy(native_prep_check_flags, render.environment_surface_flags, sizeof(native_prep_check_flags));
	native_prep_check_count = render.environment_surface_count;
}

static void native_prep_check_subclusters(
	struct structure_bsp *structure)
{
	static unsigned long views, differ;
	long c_count = render.environment_surface_count;

	csmemcpy(native_prep_check_result, render.environment_surface_flags, sizeof(native_prep_check_result));
	csmemcpy(render.environment_surface_flags, native_prep_check_flags, sizeof(native_prep_check_flags));
	render.environment_surface_count = native_prep_check_count;
	dc_native_prep_subclusters(structure, (struct dc_native_prep_masks const *)&subcluster_masks.cluster_first,
		structures_use_pvs_for_vs || render.cluster_index == NONE, NATIVE_PREP_SEEN, NATIVE_PREP_SEEN_WORDS);
	if (render.environment_surface_count != c_count ||
		memcmp(native_prep_check_result, render.environment_surface_flags, sizeof(native_prep_check_result)))
	{
		if (++differ <= 8)
			printf("native-prep-check: subclusters DIFFER view %lu: count %ld (C %ld)\n", views,
				render.environment_surface_count, c_count);
	}
	if (!(++views % 240))
		printf("native-prep-check: subclusters: %lu views, %lu differ\n", views, differ);
}
#endif
#endif

static void structure_visibility_traverse_subclusters(
	struct structure_bsp *structure)
{
	long rendered_cluster_index;
#ifdef HALO_DREAMCAST
	boolean masked = subcluster_masks_build(structure);
#endif
#ifdef HALO_DC_FAR_VERSIONS
	/* port: (phase BAE) no subcluster seen yet */
	if (masked)
		far_versions_view_begin(structure);
#endif
#ifdef HALO_DC_FAR_STRUCTURE
	/* port: (phase G1F) the view's far structure */
	if (masked)
		far_structure_view_begin(structure);
	else
		far_structure.on = FALSE;
#endif
#ifdef DC_VISIBILITY_KERNEL_BUILT
	/* port: phase N24: each frustum's side planes' nearest corners chosen
	once a cluster, its boxes tested inline (dc_visibility.h) */
	boolean kernel = DC_VISIBILITY_KERNEL() != 0;
	struct dc_visibility_cube cube;

#ifdef HALO_DC_VISIBILITY_CHECK
	{
		extern boolean dc_visibility_check_c_boxes;

		kernel = kernel && !dc_visibility_check_c_boxes;
	}
#endif
#endif

	profile_enter(render_structure_visibility_subcluster_traversal);
#if defined(DC_NATIVE_PREP_BUILT) && defined(DC_VISIBILITY_KERNEL_BUILT)
	/* port: (phase NF-P, build.py --native-prep) the walk below by dc_native_prep.c's loop, where it has nothing
	of the far versions' or far structure's to do; --native-prep-check walks both and compares (below) */
	boolean native_prep = DC_NATIVE_PREP && masked && kernel
#ifdef HALO_DC_FAR_STRUCTURE
		&& !far_structure.on
#endif
		;
#ifdef HALO_DC_NATIVE_PREP_CHECK
	if (native_prep)
		native_prep_check_save();
#else
	if (native_prep)
	{
		dc_native_prep_subclusters(structure, (struct dc_native_prep_masks const *)&subcluster_masks.cluster_first,
			structures_use_pvs_for_vs || render.cluster_index == NONE, NATIVE_PREP_SEEN, NATIVE_PREP_SEEN_WORDS);
		goto subclusters_walked;
	}
#endif
#endif
	for (rendered_cluster_index = 0;
		(short)rendered_cluster_index < render.rendered_cluster_count;
		rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster;
		struct structure_visibility_cluster *cluster;
		struct render_frustum *frustum;
		long subcluster_index;

		if (render.environment_surface_count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
		{
			break;
		}

		rendered_cluster = rendered_cluster_get(rendered_cluster_index);
		cluster = TAG_BLOCK_GET_ELEMENT(
			&structure->clusters,
			rendered_cluster->cluster_index,
			struct structure_visibility_cluster);
		frustum = structures_use_pvs_for_vs || render.cluster_index == NONE
			? &render.frustum
			: &rendered_cluster->frustum;
#ifdef DC_VISIBILITY_KERNEL_BUILT
		if (kernel)
			dc_visibility_cube_prepare(frustum, &cube);
#endif

		for (subcluster_index = 0;
			(short)subcluster_index < cluster->subclusters.count;
			subcluster_index++)
		{
			struct structure_visibility_subcluster *subcluster;
			long *surface_index_buffer;
			long surface_list_index;

			if (render.environment_surface_count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
			{
				break;
			}

			subcluster = TAG_BLOCK_GET_ELEMENT(
				&cluster->subclusters,
				(short)subcluster_index,
				struct structure_visibility_subcluster);
#ifdef HALO_DREAMCAST
			DC_PREP_COUNT(DC_PREP_SUBCLUSTER_TESTS, 1); /* port: (phase N7's probe) */
#endif
#ifdef DC_VISIBILITY_KERNEL_BUILT
			if (kernel ? !dc_visibility_cube_visible(&cube, &subcluster->world_bounds) :
				!render_frustum_cube_visible(frustum, &subcluster->world_bounds, FALSE))
#else
			if (!render_frustum_cube_visible(frustum, &subcluster->world_bounds, FALSE))
#endif
			{
				continue;
			}

#ifdef HALO_DREAMCAST
			/* port: the subcluster's words ORed in (above), unless it could
			reach the frame's limit */
			if (masked)
			{
				long number = subcluster_masks.cluster_first[rendered_cluster->cluster_index] + subcluster_index;

#ifdef HALO_DC_FAR_VERSIONS
				/* port: (phase BAE) the subcluster seen: its zone's far surfaces are drawn */
				if (far_versions.on && far_versions.seen && (number >> LONG_BITS_BITS) < far_versions.seen_words)
					far_versions.seen[number >> LONG_BITS_BITS] |= 1UL << (number & (LONG_BITS - 1));
#endif

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
				long in_place_surfaces = 0;
				struct subcluster_mask const *in_place_end = NULL;
				struct subcluster_mask const *in_place_first = subcluster_masks.in_place ?
					subcluster_masks_in_place(subcluster, &in_place_surfaces, &in_place_end) : NULL;

				if (render.environment_surface_count + (subcluster_masks.in_place ? in_place_surfaces :
					subcluster_masks.subcluster_surfaces[number]) < MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
#else
#line 1369
				if (render.environment_surface_count + subcluster_masks.subcluster_surfaces[number] <
					MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
#endif
#line 1371
				{
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
					struct subcluster_mask const *mask = subcluster_masks.in_place ? in_place_first :
						&subcluster_masks.masks[subcluster_masks.subcluster_first[number]];
					struct subcluster_mask const *end = subcluster_masks.in_place ? in_place_end :
						&subcluster_masks.masks[subcluster_masks.subcluster_first[number + 1]];
#else
#line 1372
					struct subcluster_mask const *mask = &subcluster_masks.masks[subcluster_masks.subcluster_first[number]];
					struct subcluster_mask const *end = &subcluster_masks.masks[subcluster_masks.subcluster_first[number + 1]];
#endif
#line 1374

					DC_PREP_COUNT(DC_PREP_SUBCLUSTER_MASKS, end - mask); /* (phase N7's probe) */
					for (; mask < end; mask++)
					{
						unsigned long added = mask->bits & ~render.environment_surface_flags[mask->word];

						render.environment_surface_flags[mask->word] |= mask->bits;
						render.environment_surface_count += surface_popcount(added);
					}
#ifdef HALO_DC_FAR_STRUCTURE
					/* port: (phase G1F) its far version in place of its originals, when its box is past its zone's
					distance */
					if (far_structure.on)
						far_structure_subcluster(number, &subcluster->world_bounds);
#endif
					continue;
				}
			}
#endif

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
			if (masked && subcluster_masks.in_place)
			{
				/* port: (phase CM4-M) the converter's masks' bits in ascending order, the same surfaces */
				long in_place_surfaces;
				struct subcluster_mask const *in_place_end;
				struct subcluster_mask const *in_place_mask = subcluster_masks_in_place(subcluster, &in_place_surfaces,
					&in_place_end);

				for (; in_place_mask && in_place_mask < in_place_end; in_place_mask++)
				{
					long bit;

					for (bit = 0; bit < LONG_BITS; bit++)
					{
						long surface;

						if (!(in_place_mask->bits & (1UL << bit)))
							continue;
						surface = ((long)in_place_mask->word << LONG_BITS_BITS) + bit;
						if (!BIT_VECTOR_TEST_FLAG(render.environment_surface_flags, surface))
						{
							if (render.environment_surface_count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
								break;
							BIT_VECTOR_SET_FLAG(render.environment_surface_flags, surface, TRUE);
							render.environment_surface_count++;
						}
					}
					if (bit < LONG_BITS)
						break;
				}
				continue;
			}
#endif
#line 1394
			surface_index_buffer = TAG_BLOCK_GET_ELEMENT(&subcluster->surface_indices, 0, long);
			/* port: compared whole: a short index wraps past 32767 surfaces
			and the walk never ends */
			for (surface_list_index = 0;
				surface_list_index < subcluster->surface_indices.count;
				surface_index_buffer++, surface_list_index++)
			{
				/* port: a surface index (from the map) that is no surface is
				skipped (the bsp's surfaces fit the flags, as
				structure_bsp_port_verify checked) */
				if ((unsigned long)*surface_index_buffer >= (unsigned long)structure->surfaces.count)
				{
					continue;
				}

				if (!BIT_VECTOR_TEST_FLAG(render.environment_surface_flags, *surface_index_buffer))
				{
					if (render.environment_surface_count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
					{
						break;
					}

					BIT_VECTOR_SET_FLAG(render.environment_surface_flags, *surface_index_buffer, TRUE);
					render.environment_surface_count++;
				}
			}
		}
	}
#if defined(DC_NATIVE_PREP_BUILT) && defined(DC_VISIBILITY_KERNEL_BUILT)
#ifdef HALO_DC_NATIVE_PREP_CHECK
	if (native_prep)
		native_prep_check_subclusters(structure);
#else
subclusters_walked:
#endif
#endif
#ifdef GLOW_MARKS_BUILT
	/* port: (phase N69's A/B; the 3-4-view cut, cuts-3-4-views-1106.md cut 2) a window leaves its marks' surfaces out */
	if (masked)
	{
		static const unsigned int mark_bits[3] = { DC_AB4_GLOW_WALLS, DC_AB4_GLOW_AIR, DC_AB4_GLOW_BEAMS };
		long mark, index;

		for (mark = 0; mark < GLOW_MARKS_READ; mark++)
		{
#ifdef HALO_DC_GLOW_BAKE_AB
			if (!DC_AB4(mark_bits[mark]))
				continue;
#else
			(void)mark_bits;
			if (!DC_SPLIT_GLOW_WALLS)
				continue;
#endif
			for (index = 0; index < subcluster_masks.baked_count[mark]; index++)
			{
				struct subcluster_mask const *mask = &subcluster_masks.baked[mark][index];
				unsigned long cleared = render.environment_surface_flags[mask->word] & mask->bits;

				render.environment_surface_flags[mask->word] &= ~mask->bits;
				render.environment_surface_count -= surface_popcount(cleared);
			}
		}
	}
#endif
#ifdef HALO_DC_FAR_VERSIONS
	/* port: (phase BAE) the far versions whose box holds the eye */
	if (masked)
		far_versions_view(structure);
#endif
	profile_exit(render_structure_visibility_subcluster_traversal);

	return;
}

static void structure_visibility_traverse_surface_lists(
	struct structure_bsp *structure)
{
	long rendered_cluster_index;

	profile_enter(render_structure_visibility_surface_traversal);
	for (rendered_cluster_index = 0;
		(short)rendered_cluster_index < render.rendered_cluster_count;
		rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster = rendered_cluster_get(rendered_cluster_index);
		struct structure_visibility_cluster *cluster = TAG_BLOCK_GET_ELEMENT(
			&structure->clusters,
			rendered_cluster->cluster_index,
			struct structure_visibility_cluster);
		long *surface_index_buffer = (long *)cluster->surface_indices.address;
		struct render_frustum *frustum = structures_use_pvs_for_vs || render.cluster_index == NONE
			? &render.frustum
			: &rendered_cluster->frustum;
		long consumed_surface_index_count = 0;

		while (consumed_surface_index_count < cluster->surface_indices.count)
		{
			struct tag_block *materials;
			struct structure_material *material;
			long group_end;
			long vertex_limit;

			/* port: a group (from the map) whose header is not all in the
			list, or names no lightmap's material, ends the list; its
			surfaces end with the list */
			if (consumed_surface_index_count > cluster->surface_indices.count - 3 ||
				surface_index_buffer[0] < 0 ||
				surface_index_buffer[0] >= structure->lightmaps.count)
			{
				break;
			}
			materials = &TAG_BLOCK_GET_ELEMENT(
				&structure->lightmaps,
				surface_index_buffer[0],
				struct structure_lightmap)->materials;
			if (surface_index_buffer[1] < 0 ||
				surface_index_buffer[1] >= materials->count)
			{
				break;
			}
			material = TAG_BLOCK_GET_ELEMENT(
				materials,
				surface_index_buffer[1],
				struct structure_material);
			/* port: how many vertices the material's compressed vertex data
			(from the map) holds: a surface with one past them is skipped
			(the retail clusters have no surface lists) */
			vertex_limit = material->compressed_vertex_data.size / COMPRESSED_STRUCTURE_VERTEX_SIZE;

			surface_index_buffer += 2;
			group_end = consumed_surface_index_count + *surface_index_buffer++ + 3;
			consumed_surface_index_count += 3;
			if (group_end > cluster->surface_indices.count)
			{
				group_end = cluster->surface_indices.count;
			}

			while (consumed_surface_index_count < group_end)
			{
				long surface_index;

				if (render.environment_surface_count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
				{
					break;
				}

				surface_index = *surface_index_buffer++;
				match_assert(
					"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
					0x1A0,
					surface_index_buffer-(long *) cluster->surface_indices.address<=cluster->surface_indices.count);
				/* port: (as in structure_visibility_traverse_subclusters) */
				if ((unsigned long)surface_index >= (unsigned long)structure->surfaces.count)
				{
					consumed_surface_index_count++;
					continue;
				}
				if (!BIT_VECTOR_TEST_FLAG(render.environment_surface_flags, surface_index))
				{
					struct structure_visibility_surface *surface = TAG_BLOCK_GET_ELEMENT(
						&structure->surfaces,
						surface_index,
						struct structure_visibility_surface);
					real_point3d const *vertex0 = (real_point3d const *)(
						(byte *)material->compressed_vertex_data.address +
						surface->vertex_indices[0] * COMPRESSED_STRUCTURE_VERTEX_SIZE);
					real_point3d const *vertex1 = (real_point3d const *)(
						(byte *)material->compressed_vertex_data.address +
						surface->vertex_indices[1] * COMPRESSED_STRUCTURE_VERTEX_SIZE);
					real_point3d const *vertex2 = (real_point3d const *)(
						(byte *)material->compressed_vertex_data.address +
						surface->vertex_indices[2] * COMPRESSED_STRUCTURE_VERTEX_SIZE);

					/* port: (vertex_limit) */
					if (surface->vertex_indices[0] < vertex_limit &&
						surface->vertex_indices[1] < vertex_limit &&
						surface->vertex_indices[2] < vertex_limit &&
						render_frustum_triangle_visible(
						frustum,
						vertex0,
						vertex1,
						vertex2))
					{
						BIT_VECTOR_SET_FLAG(render.environment_surface_flags, surface_index, TRUE);
						render.environment_surface_count++;
					}
				}

				consumed_surface_index_count++;
			}
		}
	}
	profile_exit(render_structure_visibility_surface_traversal);

	return;
}

static short bounding_rectangles_intersect(
	real_rectangle3d const *test_rectangle,
	real_rectangle3d const *rectangle)
{
	short result;

	if (rectangle->x1 < test_rectangle->x0 ||
		rectangle->x0 > test_rectangle->x1 ||
		rectangle->y1 < test_rectangle->y0 ||
		rectangle->y0 > test_rectangle->y1 ||
		rectangle->z1 < test_rectangle->z0 ||
		rectangle->z0 > test_rectangle->z1)
	{
		result = _intersection_out;
	}
	else if (test_rectangle->x0 < rectangle->x0 ||
		test_rectangle->x1 > rectangle->x1 ||
		test_rectangle->y0 < rectangle->y0 ||
		test_rectangle->y1 > rectangle->y1 ||
		test_rectangle->z0 < rectangle->z0 ||
		test_rectangle->z1 > rectangle->z1)
	{
		result = _intersection_spanning;
	}
	else
	{
		result = _intersection_in;
	}

	return result;
}

static long planes_intersect_rectangle(
	real_rectangle3d const *bounds,
	short cull_plane_count,
	real_plane3d const *cull_planes)
{
	short accumulated_behind = 0;
	real_rectangle3d local_bounds = *bounds;
	short plane_index;

	for (plane_index = 0; plane_index < cull_plane_count; plane_index++)
	{
		real_plane3d plane = cull_planes[plane_index];
		short corner_mask = 0;

		if (plane.n.i * local_bounds.x0 + plane.n.j * local_bounds.y0 + plane.n.k * local_bounds.z0 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(0);
		}
		if (plane.n.i * local_bounds.x1 + plane.n.j * local_bounds.y0 + plane.n.k * local_bounds.z0 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(1);
		}
		if (plane.n.i * local_bounds.x0 + plane.n.j * local_bounds.y1 + plane.n.k * local_bounds.z0 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(2);
		}
		if (plane.n.i * local_bounds.x1 + plane.n.j * local_bounds.y1 + plane.n.k * local_bounds.z0 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(3);
		}
		if (plane.n.i * local_bounds.x0 + plane.n.j * local_bounds.y0 + plane.n.k * local_bounds.z1 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(4);
		}
		if (plane.n.i * local_bounds.x1 + plane.n.j * local_bounds.y0 + plane.n.k * local_bounds.z1 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(5);
		}
		if (plane.n.i * local_bounds.x0 + plane.n.j * local_bounds.y1 + plane.n.k * local_bounds.z1 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(6);
		}
		if (plane.n.i * local_bounds.x1 + plane.n.j * local_bounds.y1 + plane.n.k * local_bounds.z1 - plane.d < 0.0f)
		{
			corner_mask |= FLAG(7);
		}

		if (corner_mask == UNSIGNED_CHAR_MAX)
		{
			return _intersection_out;
		}

		accumulated_behind |= corner_mask;
	}

	if (accumulated_behind)
	{
		return _intersection_spanning;
	}

	return _intersection_in;
}

#if defined(HALO_DC_OBJECTS_WALKED_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
/* port: the clusters' object and light lists walked once for every view
(build.py --objects-walked-once; small-wins step 20, 19b, from N85's count).
Each view walks its rendered clusters' lists in the partitions (three
structure_visibility_find_objects a view: the collideable and
noncollideable objects, the lights), and at 4 views the same clusters'
lists are walked four times a frame. A list walked is kept, by partition
and cluster, while none of the three partitions has changed
(port_modification_count counts each change to their lists); a later view
takes the kept list in its own cluster order, and its own sphere tests and
marks run on it as before. The same data in the same order */
#ifdef HALO_DC_SMALL_WINS_20_AB
#define OBJECTS_WALKED_ONCE DC_AB3(DC_AB3_OBJECTS_WALKED_ONCE)
#else
#define OBJECTS_WALKED_ONCE 1
#endif
enum
{
	KEPT_LIST_PARTITIONS = 3,
	KEPT_LIST_CLUSTERS = 64, /* (a partition's kept clusters) */
	KEPT_LIST_DATA = 1024, /* (4 KB of data indices, every partition's) */
};
struct kept_cluster_list
{
	short cluster_index;
	short first;
	short count;
};
static struct
{
	const struct cluster_partition *partitions[KEPT_LIST_PARTITIONS];
	unsigned long modification_counts[KEPT_LIST_PARTITIONS];
	short cluster_counts[KEPT_LIST_PARTITIONS];
	struct kept_cluster_list clusters[KEPT_LIST_PARTITIONS][KEPT_LIST_CLUSTERS];
	short data_count;
	long data[KEPT_LIST_DATA];
} kept_lists;
static const struct cluster_partition *find_objects_partition;

void structure_visibility_find_objects_kept(
	const struct cluster_partition *partition)
{
	find_objects_partition = partition;
}

/* the partition's slot, its kept lists forgotten if any of the partitions
changed since they were kept; NONE when it has none */
static short kept_lists_slot(
	const struct cluster_partition *partition)
{
	short slot, free_slot = NONE;
	boolean changed = FALSE;

	for (slot = 0; slot < KEPT_LIST_PARTITIONS; slot++)
	{
		const struct cluster_partition *kept = kept_lists.partitions[slot];

		if (!kept)
		{
			if (free_slot == NONE)
				free_slot = slot;
		}
		else if (kept->port_modification_count != kept_lists.modification_counts[slot])
		{
			changed = TRUE;
		}
	}
	if (changed)
	{
		for (slot = 0; slot < KEPT_LIST_PARTITIONS; slot++)
		{
			if (kept_lists.partitions[slot])
				kept_lists.modification_counts[slot] = kept_lists.partitions[slot]->port_modification_count;
			kept_lists.cluster_counts[slot] = 0;
		}
		kept_lists.data_count = 0;
	}
	for (slot = 0; slot < KEPT_LIST_PARTITIONS; slot++)
	{
		if (kept_lists.partitions[slot] == partition)
			return slot;
	}
	if (free_slot != NONE)
	{
		kept_lists.partitions[free_slot] = partition;
		kept_lists.modification_counts[free_slot] = partition->port_modification_count;
		kept_lists.cluster_counts[free_slot] = 0;
	}
	return free_slot;
}

/* the cluster's kept list in the slot (looked for first at HINT, where the
last view had it), or NULL */
static const struct kept_cluster_list *kept_list_find(
	short slot,
	short cluster_index,
	long hint)
{
	short index, count = kept_lists.cluster_counts[slot];
	const struct kept_cluster_list *lists = kept_lists.clusters[slot];

	if (hint < count && lists[hint].cluster_index == cluster_index)
		return &lists[hint];
	for (index = 0; index < count; index++)
	{
		if (lists[index].cluster_index == cluster_index)
			return &lists[index];
	}
	return NULL;
}

/* the cluster's list walked and kept, if there is room for it (else
walked only: a list that does not fit is walked by each view) */
static const struct kept_cluster_list *kept_list_walk(
	short slot,
	short cluster_index,
	long (*cluster_get_first)(long *iterator, short cluster_index),
	long (*cluster_get_next)(long *iterator))
{
	struct kept_cluster_list *list;
	long iterator;
	long object_index;
	short first = kept_lists.data_count;
	short count = 0;

	if (kept_lists.cluster_counts[slot] >= KEPT_LIST_CLUSTERS)
		return NULL;
	for (object_index = cluster_get_first(&iterator, cluster_index);
		object_index != NONE;
		object_index = cluster_get_next(&iterator))
	{
		if (first + count >= KEPT_LIST_DATA)
		{
			kept_lists.data_count = first; /* (the partial list dropped) */
			return NULL;
		}
		kept_lists.data[first + count++] = object_index;
	}
	kept_lists.data_count = first + count;
	list = &kept_lists.clusters[slot][kept_lists.cluster_counts[slot]++];
	list->cluster_index = cluster_index;
	list->first = first;
	list->count = count;
	return list;
}

#ifdef HALO_DC_OBJECTS_WALKED_ONCE_CHECK
/* (build.py --objects-walked-once-check) a kept list taken by a view walked
again and compared; a line every 1024 */
static void kept_list_check(
	const struct kept_cluster_list *list,
	long (*cluster_get_first)(long *iterator, short cluster_index),
	long (*cluster_get_next)(long *iterator))
{
	static unsigned long compared, differ;
	long iterator;
	long object_index;
	short index = 0;
	boolean same = TRUE;

	for (object_index = cluster_get_first(&iterator, list->cluster_index);
		object_index != NONE;
		object_index = cluster_get_next(&iterator))
	{
		if (index >= list->count || kept_lists.data[list->first + index] != object_index)
			same = FALSE;
		index++;
	}
	if (index != list->count)
		same = FALSE;
	if (!same && ++differ <= 8)
		printf("objects-once: DIFFERENCE cluster %d list %lu\n", (int)list->cluster_index, compared);
	compared++;
	if (!(compared & 1023))
		printf("objects-once: %lu kept lists compared, %lu differ\n", compared, differ);
}
#endif
#endif

#if defined(DC_NATIVE_PREP_BUILT) && defined(DC_VISIBILITY_KERNEL_BUILT) && defined(HALO_DC_NATIVE_PREP_CHECK)
/* port: (phase NF-P's native-prep-check) the C's find of an object partition without its marks (an object it
would find twice is found once: the list is walked whole first), each object's test the C's callbacks, against the
native's list, made after it with the marks */
static void native_prep_check_find_objects(
	long const *result_indices_unused,
	short maximum_count,
	struct cluster_partition const *partition,
	long (*cluster_get_first)(long *iterator, short cluster_index),
	long (*cluster_get_next)(long *iterator))
{
	static long c_found[MAXIMUM_RENDERED_OBJECTS], native_found[MAXIMUM_RENDERED_OBJECTS];
	static unsigned long calls, differ;
	short c_count = 0, native_count, index, earlier;
	long rendered_cluster_index;

	(void)result_indices_unused;
	if (maximum_count > MAXIMUM_RENDERED_OBJECTS)
		maximum_count = MAXIMUM_RENDERED_OBJECTS;
	for (rendered_cluster_index = 0; (short)rendered_cluster_index < render.rendered_cluster_count;
		rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster = rendered_cluster_get(rendered_cluster_index);
		long iterator, object_index;

		for (object_index = cluster_get_first(&iterator, rendered_cluster->cluster_index); object_index != NONE;
			object_index = cluster_get_next(&iterator))
		{
			real_point3d center;
			real radius;

			if (!object_unmarked_function(object_index))
				continue;
			for (earlier = 0; earlier < c_count && c_found[earlier] != object_index; earlier++)
				;
			if (earlier < c_count)
				continue;
			object_get_render_bounding_sphere(object_index, &center, &radius);
			if (c_count < maximum_count && (render.cluster_index == NONE ||
				render_frustum_sphere_visible(&rendered_cluster->frustum, &center, radius)))
				c_found[c_count++] = object_index;
		}
	}
	native_count = dc_native_prep_find_objects(native_found, maximum_count, partition);
	/* (the native's marks taken back off: the caller's find makes them again) */
	for (index = 0; index < native_count; index++)
		((struct object_datum *)object_header_get(native_found[index])->datum)->object.magic_number = global_object_marker - 1;
	if (native_count != c_count || memcmp(native_found, c_found, c_count * sizeof(long)))
	{
		if (++differ <= 8)
			printf("native-prep-check: find DIFFER call %lu: %d objects (C %d)\n", calls, native_count, c_count);
	}
	if (!(++calls % 960))
		printf("native-prep-check: find: %lu calls, %lu differ\n", calls, differ);
}
#endif

short structure_visibility_find_objects(
	long *result_indices,
	short maximum_count,
	long (*cluster_get_first)(long *iterator, short cluster_index),
	long (*cluster_get_next)(long *iterator),
	void (*get_bounding_sphere)(long object_index, real_point3d *center, real *radius),
	boolean (*unmarked)(long object_index),
	boolean (*mark)(long object_index))
{
	struct structure_bsp *structure = global_structure_bsp_get();
	short found_count = 0;
	long rendered_cluster_index;
#if defined(DC_NATIVE_PREP_BUILT) && defined(DC_VISIBILITY_KERNEL_BUILT) && \
	!defined(HALO_DC_OBJECTS_WALKED_ONCE) && !defined(HALO_DC_SMALL_WINS_20_AB)
	/* port: (phase NF-P, build.py --native-prep) an object partition's find by dc_native_prep.c's loop: the same
	objects, in the same order, marked the same; --native-prep-check finds them both ways and compares */
	/* (render_objects.c's two finds: objects.c's marks, the render sphere; the sphere's inline function is not
	compared, as its address may be each unit's own) */
	if (DC_NATIVE_PREP && unmarked == object_unmarked_function && mark == object_mark_function &&
		(cluster_get_first == cluster_get_first_collideable_object ||
			cluster_get_first == cluster_get_first_noncollideable_object))
	{
		struct cluster_partition const *partition = cluster_get_first == cluster_get_first_collideable_object ?
			&collideable_object_cluster_partition : &noncollideable_object_cluster_partition;
#ifdef HALO_DC_NATIVE_PREP_CHECK
		native_prep_check_find_objects(result_indices, maximum_count, partition, cluster_get_first, cluster_get_next);
#endif
		return dc_native_prep_find_objects(result_indices, maximum_count, partition);
	}
#endif
#if defined(HALO_DC_OBJECTS_WALKED_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
	const struct cluster_partition *partition = find_objects_partition;
	short slot = NONE;

	find_objects_partition = NULL;
	if (partition && OBJECTS_WALKED_ONCE)
		slot = kept_lists_slot(partition);
	if (slot != NONE)
	{
		for (rendered_cluster_index = 0;
			(short)rendered_cluster_index < render.rendered_cluster_count;
			rendered_cluster_index++)
		{
			struct rendered_cluster *rendered_cluster = rendered_cluster_get(rendered_cluster_index);
			const struct kept_cluster_list *list = kept_list_find(slot, rendered_cluster->cluster_index,
				rendered_cluster_index);
			const long *data;
			short index, count;

#ifdef HALO_DC_OBJECTS_WALKED_ONCE_CHECK
			if (list)
				kept_list_check(list, cluster_get_first, cluster_get_next);
#endif
			if (!list)
				list = kept_list_walk(slot, rendered_cluster->cluster_index, cluster_get_first, cluster_get_next);
			if (!list)
			{
				/* (no room to keep it: walked as before) */
				long iterator;
				long object_index;

				for (object_index = cluster_get_first(&iterator, rendered_cluster->cluster_index);
					object_index != NONE;
					object_index = cluster_get_next(&iterator))
				{
					real_point3d center;
					real radius;

					if (!unmarked(object_index))
						continue;
					get_bounding_sphere(object_index, &center, &radius);
					if (found_count < maximum_count &&
						(render.cluster_index == NONE ||
						render_frustum_sphere_visible(&rendered_cluster->frustum, &center, radius)))
					{
						result_indices[found_count++] = object_index;
						mark(object_index);
					}
				}
				continue;
			}
			data = &kept_lists.data[list->first];
			count = list->count;
			for (index = 0; index < count; index++)
			{
				long object_index = data[index];
				real_point3d center;
				real radius;

				if (!unmarked(object_index))
					continue;
				get_bounding_sphere(object_index, &center, &radius);
				if (found_count < maximum_count &&
					(render.cluster_index == NONE ||
					render_frustum_sphere_visible(&rendered_cluster->frustum, &center, radius)))
				{
					result_indices[found_count++] = object_index;
					mark(object_index);
				}
			}
		}
		(void)structure;
		return found_count;
	}
#endif

	for (rendered_cluster_index = 0;
		(short)rendered_cluster_index < render.rendered_cluster_count;
		rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster = rendered_cluster_get(rendered_cluster_index);
		long iterator;
		long object_index;

		for (object_index = cluster_get_first(&iterator, rendered_cluster->cluster_index);
			object_index != NONE;
			object_index = cluster_get_next(&iterator))
		{
			real_point3d center;
			real radius;

			if (!unmarked(object_index))
			{
				continue;
			}

			get_bounding_sphere(object_index, &center, &radius);
			if (found_count < maximum_count &&
				(render.cluster_index == NONE ||
				render_frustum_sphere_visible(&rendered_cluster->frustum, &center, radius)))
			{
				result_indices[found_count++] = object_index;
				mark(object_index);
			}
		}
	}

	(void)structure;
	return found_count;
}

static void grow_clipping_rectangle_by_portal_hull(
	real_rectangle2d *rectangle,
	struct portal_hull const *hull)
{
	short vertex_index;
	real_point2d const *vertex;

	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x4CF,
		rectangle);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x4D0,
		valid_portal_hull(hull));

	vertex = hull->vertices;
	for (vertex_index = 0;
		vertex_index < hull->vertex_count;)
	{
		if (rectangle->x0 > vertex->x)
		{
			rectangle->x0 = vertex->x;
		}
		if (rectangle->x1 < vertex->x)
		{
			rectangle->x1 = vertex->x;
		}
		if (rectangle->y0 > vertex->y)
		{
			rectangle->y0 = vertex->y;
		}
		if (rectangle->y1 < vertex->y)
		{
			rectangle->y1 = vertex->y;
		}

		vertex++;
		vertex_index++;
	}

	return;
}

static void structure_visibility_render_debug_portal_hull(
	struct portal_hull const *hull,
	real_argb_color const *color,
	real offset)
{
	real_point3d previous_point;
	short vertex_index;

	if (hull->vertex_count)
	{
		previous_point.x = hull->vertices[hull->vertex_count - 1].x;
		previous_point.y = hull->vertices[hull->vertex_count - 1].y;
		previous_point.z = -1.0f;
		matrix4x3_transform_point(
			&render.frustum.view_to_world,
			&previous_point,
			&previous_point);
	}

	for (vertex_index = 0; vertex_index < hull->vertex_count; vertex_index++)
	{
		real_point3d point;

		point.x = hull->vertices[vertex_index].x;
		point.y = hull->vertices[vertex_index].y;
		point.z = -1.0f;
		matrix4x3_transform_point(
			&render.frustum.view_to_world,
			&point,
			&point);
		render_debug_line(TRUE, &point, &previous_point, color);
		previous_point = point;
	}

	(void)offset;
	return;
}

static boolean points_within_distance(
	short point_count,
	real_point3d const *points,
	real distance)
{
	short point_index = 0;

	while (point_index < point_count)
	{
		real_point3d const *point = &points[point_index];
		real_vector3d camera_to_point;
		real camera_distance;

		vector_from_points3d(
			&render.camera.position,
			point,
			&camera_to_point);
		camera_distance = dot_product3d(&render.camera.forward, &camera_to_point);

		if (camera_distance <= distance)
		{
			return TRUE;
		}

		point_index++;
	}

	return FALSE;
}

static __inline real structure_visibility_dequantize_byte_to_real(
	real min,
	real max,
	byte value)
{
	if (value == UNSIGNED_CHAR_MAX)
	{
		return max;
	}

	return (max - min) * ((real)value / 255.f) + min;
}

real_rectangle3d *dequantize_byte_to_real_rectangle3d(
	real_rectangle3d const *parent,
	byte_rectangle3d const *compressed_rectangle,
	real_rectangle3d *result)
{
	result->x0 = structure_visibility_dequantize_byte_to_real(parent->x0, parent->x1, compressed_rectangle->x0);
	result->x1 = structure_visibility_dequantize_byte_to_real(parent->x0, parent->x1, compressed_rectangle->x1);
	result->y0 = structure_visibility_dequantize_byte_to_real(parent->y0, parent->y1, compressed_rectangle->y0);
	result->y1 = structure_visibility_dequantize_byte_to_real(parent->y0, parent->y1, compressed_rectangle->y1);
	result->z0 = structure_visibility_dequantize_byte_to_real(parent->z0, parent->z1, compressed_rectangle->z0);
	result->z1 = structure_visibility_dequantize_byte_to_real(parent->z0, parent->z1, compressed_rectangle->z1);

	return result;
}

static short portal_hull_from_points(
	struct render_camera const *camera,
	struct render_frustum const *frustum,
	real_plane3d const *plane,
	short vertex_count,
	real_point3d const *vertices,
	short winding,
	struct portal_hull *result)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	real facing;
	real_point3d viewer_points[MAXIMUM_PORTAL_HULL_VERTICES];
	short vertex_index;
	short first_vertex_index;
	short terminator;
	short output_index;
	short hull_result;

	result->vertex_count = 0;

	/* port: a portal or mirror (from the map) with more vertices than
	viewer_points holds is not seen through */
	if (vertex_count < 0 || vertex_count > MAXIMUM_PORTAL_HULL_VERTICES)
	{
		if (!warned_about_portal_hull_vertices)
		{
			error(_error_silent, "a portal or mirror has %d vertices (maximum %d)",
				vertex_count, MAXIMUM_PORTAL_HULL_VERTICES);
			warned_about_portal_hull_vertices = TRUE;
		}
		return _portal_hull_from_portal_discarded;
	}

	facing = plane3d_distance_to_point(plane, &camera->position) * winding;

	if (camera->mirrored)
	{
		winding = -winding;
	}

	if (fabs(facing) < 0.1f)
	{
		hull_result = _portal_hull_from_portal_degenerate;
	}
	else if (facing > 0.0f && vertex_count < NUMBER_OF_VERTICES_PER_TRIANGLE)
	{
		/* port: nor is one with too few to clip (no hull was made of it) */
		hull_result = _portal_hull_from_portal_discarded;
	}
	else if (facing > 0.0f)
	{
#ifdef HALO_DREAMCAST
		DC_PREP_COUNT(DC_PREP_HULLS_FRONT, 1); /* port: (phase N7's probe) */
#endif
#ifdef DC_PREPARATION_BUILT
		/* port: phase N7 (DC_AB_PREPARATION): a portal whose vertices are
		all beyond one side plane of the view (the outcodes' AND) projects
		wholly off that side of the screen, and every region the walk passes
		lies within the screen, so no region meets it: it makes no hull, and
		none of the transform, clip and divides. The same clusters are
		reached. Not for a mirror's camera (its winding is turned) */
		if (DC_PREPARATION(DC_AB_PREPARATION) && !camera->mirrored)
		{
			word beside = render_frustum_build_point_flags(frustum, &vertices[0]);

			for (vertex_index = 1; beside && vertex_index < vertex_count; vertex_index++)
			{
				beside &= render_frustum_build_point_flags(frustum, &vertices[vertex_index]);
			}
			if (beside)
			{
				DC_PREP_COUNT(DC_PREP_HULLS_BESIDE, 1);
				return _portal_hull_from_portal_discarded;
			}
		}
#endif
		for (vertex_index = 0; vertex_index < vertex_count; vertex_index++)
		{
			matrix4x3_transform_point(
				&frustum->world_to_view,
				&vertices[vertex_index],
				&viewer_points[vertex_index]);
		}

		result->vertex_count = convex_polygon3d_clip_to_plane(
			vertex_count,
			viewer_points,
			&screen_plane,
			MAXIMUM_PORTAL_HULL_VERTICES,
			viewer_points,
			NULL,
			0.0001f,
			TRUE);
		match_assert(
			"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
			0x485,
			result->vertex_count!=NONE);
		/* port: a polygon (from the map) that clips to more vertices than a
		hull holds makes none (the hull's vertices are not written past) */
		if (result->vertex_count == NONE)
		{
			result->vertex_count = 0;
			return _portal_hull_from_portal_discarded;
		}

		if (winding == 1)
		{
			first_vertex_index = 0;
			terminator = result->vertex_count;
		}
		else
		{
			first_vertex_index = result->vertex_count - 1;
			terminator = NONE;
		}

		for (output_index = 0, vertex_index = first_vertex_index;
			vertex_index != terminator;
			vertex_index += winding, output_index++)
		{
			real ooz = -1.0f / viewer_points[vertex_index].z;

			match_assert(
				"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
				0x497,
				ooz>0.f);
			result->vertices[output_index].x = viewer_points[vertex_index].x * ooz;
			result->vertices[output_index].y = viewer_points[vertex_index].y * ooz;
		}

		hull_result = result->vertex_count >= NUMBER_OF_VERTICES_PER_TRIANGLE
			? _portal_hull_from_portal_succeeded
			: _portal_hull_from_portal_discarded;
	}
	else
	{
		hull_result = _portal_hull_from_portal_discarded;
	}

	return hull_result;
}

static short portal_hull_from_portal(
	short portal_index,
	boolean direction,
	struct portal_hull *result)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	struct structure_visibility_portal *portal = TAG_BLOCK_GET_ELEMENT(
		&structure->cluster_portals,
		portal_index,
		struct structure_visibility_portal);

	/* port: a portal (from the map) whose plane is no plane is not seen
	through */
	if (portal->plane_index < 0 ||
		portal->plane_index >= TAG_BLOCK_GET_ELEMENT(
			&structure->collision_bsp,
			0,
			struct collision_bsp)->bsp3d.planes.count)
	{
		result->vertex_count = 0;
		return _portal_hull_from_portal_discarded;
	}

	return portal_hull_from_points(
		&render.camera,
		&render.frustum,
		TAG_BLOCK_GET_ELEMENT(
			&TAG_BLOCK_GET_ELEMENT(
				&structure->collision_bsp,
				0,
				struct collision_bsp)->bsp3d.planes,
			portal->plane_index,
			real_plane3d),
		(short)portal->vertices.count,
		(real_point3d const *)portal->vertices.address,
		direction ? -1 : 1,
		result);
}

boolean structure_visibility_find_mirror(
	struct render_camera const *camera,
	struct render_frustum const *frustum,
	struct render_mirror *result)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	boolean found = FALSE;

	/* port: (nor mirrors) */
	if (render.cluster_index != NONE &&
		structure_bsp_port_verify(structure))
	{
		real_rectangle2d projection_bounds;
		struct portal_hull projection_hull;
		struct portal_hull mirror_hull;
		struct portal_hull intersection_hull;
		unsigned long *cluster_pvs;
		long cluster_index;

		render_frustum_get_projection_bounds(frustum, &projection_bounds);
		projection_hull.vertex_count = NUMBER_OF_POINTS_PER_RECTANGLE;
		projection_hull.vertices[0].x = projection_bounds.x0;
		projection_hull.vertices[0].y = projection_bounds.y0;
		projection_hull.vertices[1].x = projection_bounds.x1;
		projection_hull.vertices[1].y = projection_bounds.y0;
		projection_hull.vertices[2].x = projection_bounds.x1;
		projection_hull.vertices[2].y = projection_bounds.y1;
		projection_hull.vertices[3].x = projection_bounds.x0;
		projection_hull.vertices[3].y = projection_bounds.y1;

		cluster_pvs = structure_bsp_get_cluster_pvs(structure, (short)render.cluster_index);
		for (cluster_index = 0;
			(short)cluster_index < structure->clusters.count;
			cluster_pvs++)
		{
			if (*cluster_pvs)
			{
				short bit_index;

				for (bit_index = 0;
					bit_index < LONG_BITS && (short)cluster_index < structure->clusters.count;
					bit_index++, cluster_index++)
				{
					struct structure_visibility_cluster *cluster;
					long mirror_index;

					if (!TEST_FLAG(*cluster_pvs, bit_index))
					{
						continue;
					}

					cluster = TAG_BLOCK_GET_ELEMENT(
						&structure->clusters,
						(short)cluster_index,
						struct structure_visibility_cluster);
					for (mirror_index = 0;
						(short)mirror_index < cluster->mirrors.count;
						mirror_index++)
					{
						struct structure_visibility_mirror *mirror = TAG_BLOCK_GET_ELEMENT(
							&cluster->mirrors,
							(short)mirror_index,
							struct structure_visibility_mirror);
						short hull_result = portal_hull_from_points(
							camera,
							frustum,
							&mirror->plane,
							(short)mirror->points.count,
							(real_point3d const *)mirror->points.address,
							1,
							&mirror_hull);

						if (hull_result == _portal_hull_from_portal_succeeded)
						{
							intersection_hull.vertex_count = convex_hull2d_intersect(
								projection_hull.vertex_count,
								projection_hull.vertices,
								mirror_hull.vertex_count,
								mirror_hull.vertices,
								MAXIMUM_PORTAL_HULL_VERTICES,
								intersection_hull.vertices,
								0.0001f);
						}

						if ((hull_result == _portal_hull_from_portal_succeeded && intersection_hull.vertex_count) ||
							hull_result == _portal_hull_from_portal_degenerate)
						{
							struct shader *shader = shader_definition_get(mirror->shader.index);

							if (shader->base.type == _shader_type_environment)
							{
								struct structure_visibility_shader_environment *environment_shader =
									structure_visibility_shader_environment_get(shader);

								result->index_of_refraction = environment_shader->mirror_index_of_refraction;
								result->depth = environment_shader->mirror_depth;
							}
							else
							{
								result->index_of_refraction = 0.0f;
								result->depth = 0.0f;
							}

							if (found &&
								!(fabs(mirror->plane.n.i - result->plane.n.i) < 0.0001f &&
								fabs(mirror->plane.n.j - result->plane.n.j) < 0.0001f &&
								fabs(mirror->plane.n.k - result->plane.n.k) < 0.0001f &&
								fabs(mirror->plane.d - result->plane.d) < 0.0001f))
							{
								error(
									_error_silent,
									"two mirrors visible with different planes");
							}

							result->plane = mirror->plane;
							result->cluster_index = (short)cluster_index;
							found = TRUE;
						}
					}
				}
			}
			else
			{
				cluster_index += LONG_BITS;
			}
		}
	}

	return found;
}

static short structure_visibility_build_surfaces_traverse_clusters(
	long *surface_indices,
	short maximum_count,
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	real_rectangle3d const *bounding_box,
	short bounding_surface_count,
	real_plane3d const *bounding_surfaces,
	unsigned long *surface_flags,
	short cluster_count,
	short const *cluster_indices)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	short found_count = 0;
	long cluster_list_index;

	for (cluster_list_index = 0;
		(short)cluster_list_index < cluster_count && found_count < maximum_count;
		cluster_list_index++)
	{
		struct structure_visibility_cluster *cluster;
		long subcluster_index;

		/* port: a cluster index that fits no cluster is skipped */
		if (cluster_indices[(short)cluster_list_index] < 0 ||
			cluster_indices[(short)cluster_list_index] >= structure->clusters.count)
		{
			continue;
		}
		cluster = TAG_BLOCK_GET_ELEMENT(
			&structure->clusters,
			cluster_indices[(short)cluster_list_index],
			struct structure_visibility_cluster);

		for (subcluster_index = 0;
			(short)subcluster_index < cluster->subclusters.count && found_count < maximum_count;
			subcluster_index++)
		{
			struct structure_visibility_subcluster *subcluster = TAG_BLOCK_GET_ELEMENT(
				&cluster->subclusters,
				(short)subcluster_index,
				struct structure_visibility_subcluster);
			short rectangle_intersection = bounding_rectangles_intersect(bounding_box, &subcluster->world_bounds);
			short plane_intersection = rectangle_intersection
				? planes_intersect_rectangle(&subcluster->world_bounds, bounding_surface_count, bounding_surfaces)
				: _intersection_out;

			if (plane_intersection)
			{
				long *surface_index_buffer = TAG_BLOCK_GET_ELEMENT(&subcluster->surface_indices, 0, long);
				long surface_list_index;

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
				if (subcluster_masks_marked(structure))
				{
					/* port: (phase CM4-M) the converter's masks' bits in ascending order, the same surfaces */
					long in_place_surfaces;
					struct subcluster_mask const *in_place_end;
					struct subcluster_mask const *in_place_mask = subcluster_masks_in_place(subcluster,
						&in_place_surfaces, &in_place_end);

					for (; in_place_mask && in_place_mask < in_place_end; in_place_mask++)
					{
						long bit;

						for (bit = 0; bit < LONG_BITS; bit++)
						{
							long surface;

							if (!(in_place_mask->bits & (1UL << bit)))
								continue;
							surface = ((long)in_place_mask->word << LONG_BITS_BITS) + bit;
							if (BIT_VECTOR_TEST_FLAG(render.environment_surface_flags, surface) &&
								!BIT_VECTOR_TEST_FLAG(surface_flags, surface))
							{
								if (found_count >= maximum_count)
									break;

								BIT_VECTOR_SET_FLAG(surface_flags, surface, TRUE);
								surface_indices[found_count++] = surface;
							}
						}
						if (bit < LONG_BITS)
							break;
					}
					continue;
				}
#endif
#line 2567
				for (surface_list_index = 0;
					surface_list_index < subcluster->surface_indices.count;
					surface_index_buffer++, surface_list_index++)
				{
					/* port: (as in structure_visibility_traverse_subclusters) */
					if ((unsigned long)*surface_index_buffer >= (unsigned long)structure->surfaces.count)
					{
						continue;
					}

					if (BIT_VECTOR_TEST_FLAG(render.environment_surface_flags, *surface_index_buffer) &&
						!BIT_VECTOR_TEST_FLAG(surface_flags, *surface_index_buffer))
					{
						if (found_count >= maximum_count)
						{
							break;
						}

						BIT_VECTOR_SET_FLAG(surface_flags, *surface_index_buffer, TRUE);
						surface_indices[found_count++] = *surface_index_buffer;
					}
				}
			}
		}
	}

	(void)bounding_sphere_center;
	(void)bounding_sphere_radius;
	return found_count;
}

static short structure_visibility_build_surfaces_traverse_leaf(
	long leaf_index,
	real_rectangle3d const *parent_bounds,
	unsigned long *surface_flags,
	long *surface_indices,
	short maximum_count,
	real_point3d const *cull_sphere_center,
	real cull_sphere_radius,
	real_rectangle3d const *cull_bounds,
	short cull_plane_count,
	real_plane3d const *cull_planes,
	short intersection)
{
	short found_count = 0;
	struct structure_bsp *structure = global_structure_bsp_get();
	struct structure_leaf *leaf;
	real_rectangle3d leaf_bounds;

	/* port: a leaf (from the map) that is no leaf, or whose surfaces'
	references are not all references, is not traversed */
	if ((leaf_index & LONG_MAX) >= structure->leaves.count)
	{
		return 0;
	}
	leaf = TAG_BLOCK_GET_ELEMENT(
		&structure->leaves,
		leaf_index & LONG_MAX,
		struct structure_leaf);
	if (leaf->first_surface_reference_index < 0 ||
		leaf->surface_reference_count < 0 ||
		leaf->first_surface_reference_index >
			structure->surface_references.count - leaf->surface_reference_count)
	{
		return 0;
	}

	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2F0,
		intersection);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2F1,
		parent_bounds);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2F2,
		cull_sphere_center);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2F3,
		cull_bounds);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2F4,
		leaf->cluster_index>=0 && leaf->cluster_index<structure->clusters.count);

	dequantize_byte_to_real_rectangle3d(parent_bounds, &leaf->bounds, &leaf_bounds);
	if (intersection != _intersection_in)
	{
		short rectangle_intersection = bounding_rectangles_intersect(&leaf_bounds, cull_bounds);
		short plane_intersection = planes_intersect_rectangle(
			&leaf_bounds,
			cull_plane_count,
			cull_planes);

		intersection = MIN(rectangle_intersection, plane_intersection);
	}

	if (intersection)
	{
		long reference_index;

		for (reference_index = leaf->first_surface_reference_index;
			reference_index < leaf->surface_reference_count + leaf->first_surface_reference_index;
			reference_index++)
		{
			struct structure_visibility_surface_reference *reference = TAG_BLOCK_GET_ELEMENT(
				&structure->surface_references,
				reference_index,
				struct structure_visibility_surface_reference);
			long surface_index = reference->surface_index;

			/* port: (as in structure_visibility_traverse_subclusters) */
			if ((unsigned long)surface_index >= (unsigned long)structure->surfaces.count)
			{
				continue;
			}

			if (BIT_VECTOR_TEST_FLAG(render.environment_surface_flags, surface_index) &&
				!BIT_VECTOR_TEST_FLAG(surface_flags, surface_index))
			{
				if (found_count >= maximum_count)
				{
					return found_count;
				}

				BIT_VECTOR_SET_FLAG(surface_flags, surface_index, TRUE);
				surface_indices[found_count++] = surface_index;
			}
		}
	}

	(void)cull_sphere_radius;
	return found_count;
}

static short structure_visibility_build_surfaces_traverse_node(
	long node_index,
	real_rectangle3d const *parent_bounds,
	unsigned long *surface_flags,
	long *surface_indices,
	short maximum_count,
	real_point3d const *cull_sphere_center,
	real cull_sphere_radius,
	real_rectangle3d const *cull_bounds,
	short cull_plane_count,
	real_plane3d const *cull_planes,
	short intersection,
	short depth)
{
	short found_count = 0;
	struct structure_bsp *structure = global_structure_bsp_get();
	struct collision_bsp *collision = TAG_BLOCK_GET_ELEMENT(
		&structure->collision_bsp,
		0,
		struct collision_bsp);
	real_rectangle3d node_bounds;

	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2AB,
		parent_bounds);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2AC,
		cull_sphere_center);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2AD,
		cull_bounds);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x2AE,
		intersection);

	/* port: a node (from the map) that is no node, or deeper than any bsp
	is (a cycle of nodes would never end), is not traversed */
	if (node_index < 0 ||
		node_index >= structure->nodes.count ||
		node_index >= collision->bsp3d.nodes.count)
	{
		return 0;
	}
	if (depth >= MAXIMUM_STRUCTURE_BSP_TRAVERSAL_DEPTH)
	{
		if (!warned_about_structure_bsp_depth)
		{
			error(_error_silent, "structure bsp is more than %d nodes deep",
				MAXIMUM_STRUCTURE_BSP_TRAVERSAL_DEPTH);
			warned_about_structure_bsp_depth = TRUE;
		}
		return 0;
	}

	dequantize_byte_to_real_rectangle3d(
		parent_bounds,
		TAG_BLOCK_GET_ELEMENT(&structure->nodes, node_index, byte_rectangle3d),
		&node_bounds);
	if (intersection != _intersection_in)
	{
		short rectangle_intersection = bounding_rectangles_intersect(&node_bounds, cull_bounds);
		short plane_intersection = rectangle_intersection
			? planes_intersect_rectangle(&node_bounds, cull_plane_count, cull_planes)
			: _intersection_out;

		if (plane_intersection == _intersection_in)
		{
			cull_plane_count = 0;
		}
		intersection = MIN(rectangle_intersection, plane_intersection);
	}

	if (intersection)
	{
		struct bsp3d_node *node = TAG_BLOCK_GET_ELEMENT(
			&collision->bsp3d.nodes,
			node_index,
			struct bsp3d_node);
		real_plane3d *plane;
		real distance;
		boolean descend_side[2];
		short side;

		/* port: (nor is one whose plane is no plane) */
		if (node->plane_designator < 0 ||
			node->plane_designator >= collision->bsp3d.planes.count)
		{
			return 0;
		}
		plane = TAG_BLOCK_GET_ELEMENT(
			&collision->bsp3d.planes,
			node->plane_designator,
			real_plane3d);
		distance =
			cull_sphere_center->x * plane->n.i +
			cull_sphere_center->y * plane->n.j +
			cull_sphere_center->z * plane->n.k - plane->d;

		descend_side[0] = distance < cull_sphere_radius;
		descend_side[1] = distance > -cull_sphere_radius;
		for (side = 0; side < NUMBEROF(descend_side); side++)
		{
			if (descend_side[side])
			{
				if (!(node->children[side] & LONG_MIN))
				{
					found_count += structure_visibility_build_surfaces_traverse_node(
						node->children[side],
						&node_bounds,
						surface_flags,
						&surface_indices[found_count],
						maximum_count - found_count,
						cull_sphere_center,
						cull_sphere_radius,
						cull_bounds,
						cull_plane_count,
						cull_planes,
						intersection,
						(short)(depth + 1));
				}
				else if (node->children[side] != NONE)
				{
					found_count += structure_visibility_build_surfaces_traverse_leaf(
						node->children[side],
						&node_bounds,
						surface_flags,
						&surface_indices[found_count],
						maximum_count - found_count,
						cull_sphere_center,
						cull_sphere_radius,
						cull_bounds,
						cull_plane_count,
						cull_planes,
						intersection);
				}
			}
		}
	}

	return found_count;
}

short structure_visibility_build_surfaces(
	long *surface_indices,
	short maximum_count,
	real_point3d const *bounding_sphere_center,
	real bounding_sphere_radius,
	real_rectangle3d const *bounding_box,
	short bounding_surface_count,
	real_plane3d const *bounding_surfaces,
	short cluster_count,
	short const *cluster_indices)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	unsigned long surface_flags[MAXIMUM_SURFACES_PER_STRUCTURE / LONG_BITS];
	real_rectangle3d sphere_bounds;
	struct location center_location;
	short found_cluster_indices[MAXIMUM_CLUSTERS_PER_STRUCTURE];
	short found_cluster_count;

	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x265,
		bounding_sphere_center);
	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x266,
		!bounding_surface_count || bounding_surfaces);

	/* port: a bsp (from the map) bigger than the flags hold has no surfaces
	found in it (structure_visibility_compute reports it) */
	if (!structure_bsp_port_verify(structure))
	{
		return 0;
	}

	csmemset(
		surface_flags,
		0,
		BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count));

	if (!bounding_box)
	{
		sphere_bounds.x0 = bounding_sphere_center->x - bounding_sphere_radius;
		sphere_bounds.x1 = bounding_sphere_center->x + bounding_sphere_radius;
		sphere_bounds.y0 = bounding_sphere_center->y - bounding_sphere_radius;
		sphere_bounds.y1 = bounding_sphere_center->y + bounding_sphere_radius;
		sphere_bounds.z0 = bounding_sphere_center->z - bounding_sphere_radius;
		sphere_bounds.z1 = bounding_sphere_center->z + bounding_sphere_radius;
		bounding_box = &sphere_bounds;
	}

	if (bounding_sphere_radius < structure_sphere_threshold)
	{
		return structure_visibility_build_surfaces_traverse_node(
			0,
			&structure->world_bounds,
			surface_flags,
			surface_indices,
			maximum_count,
			bounding_sphere_center,
			bounding_sphere_radius,
			bounding_box,
			bounding_surface_count,
			bounding_surfaces,
			_intersection_spanning,
			0);
	}

	if (cluster_indices)
	{
		return structure_visibility_build_surfaces_traverse_clusters(
			surface_indices,
			maximum_count,
			bounding_sphere_center,
			bounding_sphere_radius,
			bounding_box,
			bounding_surface_count,
			bounding_surfaces,
			surface_flags,
			cluster_count,
			cluster_indices);
	}

	scenario_location_from_point(&center_location, bounding_sphere_center);
	if (center_location.cluster_index != NONE)
	{
		found_cluster_count = structure_clusters_in_sphere(
			center_location.cluster_index,
			bounding_sphere_center,
			bounding_sphere_radius,
			MAXIMUM_CLUSTERS_PER_STRUCTURE,
			found_cluster_indices);
		return structure_visibility_build_surfaces_traverse_clusters(
			surface_indices,
			maximum_count,
			bounding_sphere_center,
			bounding_sphere_radius,
			bounding_box,
			bounding_surface_count,
			bounding_surfaces,
			surface_flags,
			found_cluster_count,
			found_cluster_indices);
	}

	return structure_visibility_build_surfaces_traverse_node(
		0,
		&structure->world_bounds,
		surface_flags,
		surface_indices,
		maximum_count,
		bounding_sphere_center,
		bounding_sphere_radius,
		bounding_box,
		bounding_surface_count,
		bounding_surfaces,
		_intersection_spanning,
		0);
}

/* port: the bounds of region and of portal met, as a rectangle hull in
result (the screen hull's order); 0 when they don't meet */
static short portal_rectangle_intersect(
	struct portal_hull const *region,
	struct portal_hull const *portal,
	struct portal_hull *result)
{
	real x0 = region->vertices[0].x, x1 = x0, y0 = region->vertices[0].y, y1 = y0;
	real px0 = portal->vertices[0].x, px1 = px0, py0 = portal->vertices[0].y, py1 = py0;
	short index;

	for (index = 1; index < region->vertex_count; index++)
	{
		x0 = MIN(x0, region->vertices[index].x);
		x1 = MAX(x1, region->vertices[index].x);
		y0 = MIN(y0, region->vertices[index].y);
		y1 = MAX(y1, region->vertices[index].y);
	}
	for (index = 1; index < portal->vertex_count; index++)
	{
		px0 = MIN(px0, portal->vertices[index].x);
		px1 = MAX(px1, portal->vertices[index].x);
		py0 = MIN(py0, portal->vertices[index].y);
		py1 = MAX(py1, portal->vertices[index].y);
	}
	x0 = MAX(x0, px0);
	x1 = MIN(x1, px1);
	y0 = MAX(y0, py0);
	y1 = MIN(y1, py1);
	if (!(x1 - x0 > 0.0001f) || !(y1 - y0 > 0.0001f))
		return 0;
	result->vertices[0].x = x0;
	result->vertices[0].y = y0;
	result->vertices[1].x = x1;
	result->vertices[1].y = y0;
	result->vertices[2].x = x1;
	result->vertices[2].y = y1;
	result->vertices[3].x = x0;
	result->vertices[3].y = y1;
	return NUMBER_OF_POINTS_PER_RECTANGLE;
}

#ifdef HALO_DREAMCAST
/* port: a visible region as the traversal passes it down: a rectangle
(portal_rectangle_intersect's), laid out as a portal hull's first four
vertices and read as one (each reader reads vertex_count of them). A
portal_hull is 2 KB; two of them a level of the recursion were 4 KB of
stack a cluster deep, against the console's 16 KB data cache */
struct portal_region
{
	short vertex_count;
	word pad;
	real_point2d vertices[NUMBER_OF_POINTS_PER_RECTANGLE];
};

/* port: each portal's hull, as the traversal reads it, made once a view:
its result and its screen bounds (all portal_rectangle_intersect reads of
it), and whether it is within the far plane. The traversal walks every
path through the portals (a cluster is unvisited again on the way back),
and made the same portal's hull (its points transformed and clipped) on
every path: on Carousel, most of the preparation line. A hull depends on
the portal, its direction and the view's camera alone, so the results are
the same */
static struct portal_bounds
{
	unsigned long view;
	short direction;
	short result;
	short within; /* (NONE: not yet known this view) */
	word pad;
	real x0, x1, y0, y1;
} portal_bounds[MAXIMUM_CLUSTER_PORTALS_PER_STRUCTURE];
static unsigned long portal_bounds_view;
static struct portal_hull portal_bounds_hull;

#ifdef DC_PREPARATION_BUILT
/* port: phase N7 (DC_AB_PREPARATION_BOUNDS): a facing portal's screen
bounds made straight from its points when all are on the eye's side of
the screen plane: convex_polygon3d_clip_to_plane then crosses nothing and
returns the points as they are (its "nothing behind" case), and the hull's
vertices are those points' x and y times -1/z in another order, so the
bounds are the same numbers, without the clip's copies and the hull's
writes. FALSE (and nothing made) when one is behind: the hull is made */
static boolean portal_bounds_from_points(
	short portal_index,
	boolean direction,
	struct portal_bounds *entry)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	struct structure_visibility_portal *portal = TAG_BLOCK_GET_ELEMENT(
		&structure->cluster_portals,
		portal_index,
		struct structure_visibility_portal);
	struct collision_bsp *bsp = TAG_BLOCK_GET_ELEMENT(&structure->collision_bsp, 0, struct collision_bsp);
	real_point3d const *vertices = (real_point3d const *)portal->vertices.address;
	short vertex_count = (short)portal->vertices.count;
	real_point3d viewer_points[MAXIMUM_PORTAL_HULL_VERTICES];
	real facing;
	short index;

	if (render.camera.mirrored ||
		portal->plane_index < 0 || portal->plane_index >= bsp->bsp3d.planes.count ||
		vertex_count < NUMBER_OF_VERTICES_PER_TRIANGLE || vertex_count > MAXIMUM_PORTAL_HULL_VERTICES)
		return FALSE;
	facing = plane3d_distance_to_point(
		TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, portal->plane_index, real_plane3d),
		&render.camera.position) * (direction ? -1 : 1);
	if (!(facing >= 0.1f))
		return FALSE;
	if (DC_PREPARATION(DC_AB_PREPARATION))
	{
		/* (portal_hull_from_points' test: wholly beyond one side of the view) */
		word beside = render_frustum_build_point_flags(&render.frustum, &vertices[0]);

		for (index = 1; beside && index < vertex_count; index++)
		{
			beside &= render_frustum_build_point_flags(&render.frustum, &vertices[index]);
		}
		if (beside)
		{
			DC_PREP_COUNT(DC_PREP_HULLS_FRONT, 1);
			DC_PREP_COUNT(DC_PREP_HULLS_BESIDE, 1);
			entry->result = _portal_hull_from_portal_discarded;
			return TRUE;
		}
	}
	for (index = 0; index < vertex_count; index++)
	{
		matrix4x3_transform_point(&render.frustum.world_to_view, &vertices[index], &viewer_points[index]);
		if (plane3d_distance_to_point(&screen_plane, &viewer_points[index]) < 0.0f)
			return FALSE;
	}
	DC_PREP_COUNT(DC_PREP_HULLS_FRONT, 1);
	for (index = 0; index < vertex_count; index++)
	{
		real ooz = -1.0f / viewer_points[index].z;
		real x = viewer_points[index].x * ooz;
		real y = viewer_points[index].y * ooz;

		if (index == 0)
		{
			entry->x0 = entry->x1 = x;
			entry->y0 = entry->y1 = y;
		}
		else
		{
			entry->x0 = MIN(entry->x0, x);
			entry->x1 = MAX(entry->x1, x);
			entry->y0 = MIN(entry->y0, y);
			entry->y1 = MAX(entry->y1, y);
		}
	}
	entry->result = _portal_hull_from_portal_succeeded;
	DC_PREP_COUNT(DC_PREP_HULLS_DIRECT, 1);
	return TRUE;
}
#endif

static struct portal_bounds const *portal_bounds_get(
	short portal_index,
	boolean direction)
{
	/* (a bsp of more portals than the cache holds: made every time) */
	static struct portal_bounds uncached;
	struct portal_bounds *entry = portal_index < MAXIMUM_CLUSTER_PORTALS_PER_STRUCTURE ? &portal_bounds[portal_index] :
		&uncached;

	if (entry == &uncached || entry->view != portal_bounds_view || entry->direction != direction)
	{
		entry->view = portal_bounds_view;
		entry->direction = direction;
		entry->within = NONE;
		{
			DC_PREP_BEGIN(hull_start); /* (phase N7's probe) */
#ifdef DC_PREPARATION_BUILT
			if (DC_PREPARATION(DC_AB_PREPARATION_BOUNDS) && portal_bounds_from_points(portal_index, direction, entry))
			{
				DC_PREP_END(DC_PREP_HULLS, hull_start);
				return entry;
			}
#endif
			entry->result = portal_hull_from_portal(portal_index, direction, &portal_bounds_hull);
			DC_PREP_END(DC_PREP_HULLS, hull_start);
		}
		if (entry->result == _portal_hull_from_portal_succeeded)
		{
			struct portal_hull const *hull = &portal_bounds_hull;
			short index;

			/* (as portal_rectangle_intersect bounds a portal hull) */
			entry->x0 = entry->x1 = hull->vertices[0].x;
			entry->y0 = entry->y1 = hull->vertices[0].y;
			for (index = 1; index < hull->vertex_count; index++)
			{
				entry->x0 = MIN(entry->x0, hull->vertices[index].x);
				entry->x1 = MAX(entry->x1, hull->vertices[index].x);
				entry->y0 = MIN(entry->y0, hull->vertices[index].y);
				entry->y1 = MAX(entry->y1, hull->vertices[index].y);
			}
		}
	}
	return entry;
}

#ifdef DC_PREPARATION_BUILT
/* port: phase N7 (DC_AB_PREPARATION): TRUE when the portal faces the eye
by more than portal_hull_from_points' degenerate distance (so its hull is
made or discarded, never passed through as degenerate) and its bounding
sphere lies wholly beyond one edge of the region's rectangle. Each edge is
a plane through the eye (a view point is right of x1 when x + x1 z > 0);
the half space beyond it is convex and holds the portal and so its part
clipped to the screen plane, which projects wholly beyond that edge: the
hull would not meet the region. So the portal's hull is not made for it
(a later region may still make it), and the same clusters are reached.
The radius is widened a little against the map's rounding */
static boolean portal_sphere_beside_region(
	boolean direction,
	struct structure_visibility_portal const *portal,
	real const *bounds)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	struct collision_bsp *bsp = TAG_BLOCK_GET_ELEMENT(&structure->collision_bsp, 0, struct collision_bsp);
	real_point3d centre;
	real radius, along;

	if (render.camera.mirrored || portal->plane_index < 0 || portal->plane_index >= bsp->bsp3d.planes.count)
		return FALSE;
	along = plane3d_distance_to_point(
		TAG_BLOCK_GET_ELEMENT(&bsp->bsp3d.planes, portal->plane_index, real_plane3d),
		&render.camera.position);
	if ((direction ? -along : along) < 0.1f)
		return FALSE;
#ifdef HALO_DC_PHASE_TIMERS
	{
		/* (phase N7's probe: a portal vertex outside the map's sphere) */
		real_point3d const *vertices = (real_point3d const *)portal->vertices.address;
		long index;

		for (index = 0; index < portal->vertices.count; index++)
		{
			real dx = vertices[index].x - portal->centroid.x, dy = vertices[index].y - portal->centroid.y,
				dz = vertices[index].z - portal->centroid.z;

			if (dx * dx + dy * dy + dz * dz > portal->bounding_radius * portal->bounding_radius * 1.0001f)
			{
				DC_PREP_COUNT(DC_PREP_SPHERES_SHORT, 1);
				break;
			}
		}
	}
#endif
	/* (made at each test, not kept: a view's tests are a few hundred) */
	matrix4x3_transform_point(&render.frustum.world_to_view, &portal->centroid, &centre);
	radius = portal->bounding_radius * 1.01f + 0.01f;
	radius *= radius;
	along = centre.x + bounds[1] * centre.z;
	if (along > 0.0f && along * along > radius * (1.0f + bounds[1] * bounds[1]))
		return TRUE;
	along = -(centre.x + bounds[0] * centre.z);
	if (along > 0.0f && along * along > radius * (1.0f + bounds[0] * bounds[0]))
		return TRUE;
	along = centre.y + bounds[3] * centre.z;
	if (along > 0.0f && along * along > radius * (1.0f + bounds[3] * bounds[3]))
		return TRUE;
	along = -(centre.y + bounds[2] * centre.z);
	if (along > 0.0f && along * along > radius * (1.0f + bounds[2] * bounds[2]))
		return TRUE;
	return FALSE;
}
#endif

#ifdef DC_VISIBILITY_KERNEL_BUILT
/* port: phase N24: a portal's hull result and its screen bounds (x0 x1 y0
y1, when it succeeded) as portal_bounds_get makes them, for the portals
dc_visibility.c leaves to the C (a point behind the screen plane, too many
points) */
short structure_visibility_portal_bounds(
	short portal_index,
	boolean direction,
	real *bounds)
{
	static struct portal_hull hull;
	short result = portal_hull_from_portal(portal_index, direction, &hull);

	if (result == _portal_hull_from_portal_succeeded)
	{
		short index;

		bounds[0] = bounds[1] = hull.vertices[0].x;
		bounds[2] = bounds[3] = hull.vertices[0].y;
		for (index = 1; index < hull.vertex_count; index++)
		{
			bounds[0] = MIN(bounds[0], hull.vertices[index].x);
			bounds[1] = MAX(bounds[1], hull.vertices[index].x);
			bounds[2] = MIN(bounds[2], hull.vertices[index].y);
			bounds[3] = MAX(bounds[3], hull.vertices[index].y);
		}
	}
	return result;
}
#endif

/* port: portal_rectangle_intersect with the portal's bounds made already */
static short portal_region_intersect(
	struct portal_hull const *region,
	struct portal_bounds const *portal,
	struct portal_region *result)
{
	real x0 = region->vertices[0].x, x1 = x0, y0 = region->vertices[0].y, y1 = y0;
	short index;

	DC_PREP_COUNT(DC_PREP_PORTALS, 1); /* (phase N7's probe) */
	for (index = 1; index < region->vertex_count; index++)
	{
		x0 = MIN(x0, region->vertices[index].x);
		x1 = MAX(x1, region->vertices[index].x);
		y0 = MIN(y0, region->vertices[index].y);
		y1 = MAX(y1, region->vertices[index].y);
	}
	x0 = MAX(x0, portal->x0);
	x1 = MIN(x1, portal->x1);
	y0 = MAX(y0, portal->y0);
	y1 = MIN(y1, portal->y1);
	if (!(x1 - x0 > 0.0001f) || !(y1 - y0 > 0.0001f))
		return 0;
	result->vertices[0].x = x0;
	result->vertices[0].y = y0;
	result->vertices[1].x = x1;
	result->vertices[1].y = y0;
	result->vertices[2].x = x1;
	result->vertices[2].y = y1;
	result->vertices[3].x = x0;
	result->vertices[3].y = y1;
	return NUMBER_OF_POINTS_PER_RECTANGLE;
}
#endif

static void structure_visibility_traverse_cluster(
	short cluster_index,
	struct portal_hull const *visible_region)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	struct tag_block *clusters = &structure->clusters;
	struct structure_visibility_cluster *cluster = TAG_BLOCK_GET_ELEMENT(
		clusters,
		cluster_index,
		struct structure_visibility_cluster);
	unsigned long *cluster_pvs = structure_bsp_get_cluster_pvs(
		structure,
		(short)render.cluster_index);
	struct rendered_cluster *rendered_cluster;
	long portal_list_index;
#ifdef DC_PREPARATION_BUILT
	real region_bounds[4];
#endif

#ifdef HALO_DREAMCAST
	DC_PREP_COUNT(DC_PREP_WALK, 1); /* port: (phase N7's probe) */
#endif

	match_assert(
		"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
		0x3EE,
		valid_portal_hull(visible_region));

	/* port: a cluster past the rendered clusters' room is not rendered, nor
	is any past it traversed (render.rendered_clusters is not written past).
	As the clusters being traversed are each rendered, this bounds how deep
	the traversal goes, however a map's portals lead */
	if (!BIT_VECTOR_TEST_FLAG(render.visible_cluster_flags, cluster_index) &&
		render.rendered_cluster_count >= MAXIMUM_RENDERED_CLUSTERS)
	{
		if (!warned_about_rendered_clusters)
		{
			error(_error_silent, "more than %d clusters visible", MAXIMUM_RENDERED_CLUSTERS);
			warned_about_rendered_clusters = TRUE;
		}
		return;
	}

	BIT_VECTOR_SET_FLAG(
		structure_visibility_globals.visited_cluster_flags,
		cluster_index,
		TRUE);

	if (!BIT_VECTOR_TEST_FLAG(render.visible_cluster_flags, cluster_index))
	{
		match_vassert(
			"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
			0x3F5,
			render.rendered_cluster_count < MAXIMUM_RENDERED_CLUSTERS,
			"raise MAXIMUM_RENDERED_CLUSTERS");
		match_assert(
			"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
			0x3F8,
			cluster_index>=0 && cluster_index<MAXIMUM_CLUSTERS_PER_STRUCTURE);

		structure_visibility_globals.rendered_cluster_indices[cluster_index] = render.rendered_cluster_count++;
		rendered_cluster = rendered_cluster_get(structure_visibility_globals.rendered_cluster_indices[cluster_index]);
		rendered_cluster->cluster_index = cluster_index;
		rendered_cluster->clip_bounds = *global_null_rectangle2d;
	}
	else
	{
		rendered_cluster = rendered_cluster_get(
			structure_visibility_globals.rendered_cluster_indices[cluster_index]);
		match_assert(
			"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
			0x403,
			rendered_cluster->cluster_index==cluster_index);
#ifdef HALO_DC_PHASE_TIMERS
		{
			/* port: (phase N7's probe) */
			real_rectangle2d const *bounds = &rendered_cluster->clip_bounds;
			short index;
			boolean inside = TRUE;

			for (index = 0; index < visible_region->vertex_count; index++)
			{
				inside = inside && visible_region->vertices[index].x >= bounds->x0 &&
					visible_region->vertices[index].x <= bounds->x1 &&
					visible_region->vertices[index].y >= bounds->y0 &&
					visible_region->vertices[index].y <= bounds->y1;
			}
			DC_PREP_COUNT(DC_PREP_INSIDE, inside);
		}
#endif
	}

#ifdef DC_PREPARATION_BUILT
	/* port: phase N7: the region's bounds, x0 x1 y0 y1 (a rectangle's), for
	the hull test */
	if (DC_PREPARATION(DC_AB_PREPARATION))
	{
		region_bounds[0] = region_bounds[1] = visible_region->vertices[0].x;
		region_bounds[2] = region_bounds[3] = visible_region->vertices[0].y;
		for (portal_list_index = 1; portal_list_index < visible_region->vertex_count; portal_list_index++)
		{
			region_bounds[0] = MIN(region_bounds[0], visible_region->vertices[portal_list_index].x);
			region_bounds[1] = MAX(region_bounds[1], visible_region->vertices[portal_list_index].x);
			region_bounds[2] = MIN(region_bounds[2], visible_region->vertices[portal_list_index].y);
			region_bounds[3] = MAX(region_bounds[3], visible_region->vertices[portal_list_index].y);
		}
	}
#endif

	BIT_VECTOR_SET_FLAG(render.visible_cluster_flags, cluster_index, TRUE);
	grow_clipping_rectangle_by_portal_hull(
		&rendered_cluster->clip_bounds,
		visible_region);

	{
		real_argb_color const *color;

		if (debug_portals)
		{
			structure_visibility_render_debug_portal_hull(
				visible_region,
				global_real_argb_red,
				0.05f);
		}
		else if (ai_debug_highlight_cluster(cluster_index, &color))
		{
			structure_visibility_render_debug_portal_hull(
				visible_region,
				color,
				0.05f);
		}
	}

	for (portal_list_index = 0;
		(short)portal_list_index < cluster->portal_indices.count;
		portal_list_index++)
	{
		short portal_index = *TAG_BLOCK_GET_ELEMENT(
			&cluster->portal_indices,
			(short)portal_list_index,
			short);
		struct structure_visibility_portal *portal;
		boolean direction;
		short neighbor_cluster_index;

		/* port: a portal (from the map) that is no portal is skipped */
		if (portal_index < 0 || portal_index >= structure->cluster_portals.count)
		{
			continue;
		}
		portal = TAG_BLOCK_GET_ELEMENT(
			&structure->cluster_portals,
			portal_index,
			struct structure_visibility_portal);
		direction = portal->cluster_indices[0] == cluster_index;
		neighbor_cluster_index = portal->cluster_indices[direction];

		if (neighbor_cluster_index >= 0 &&
			neighbor_cluster_index < clusters->count &&
			!BIT_VECTOR_TEST_FLAG(
				structure_visibility_globals.visited_cluster_flags,
				neighbor_cluster_index) &&
			BIT_VECTOR_TEST_FLAG(cluster_pvs, neighbor_cluster_index)
#if defined(HALO_DC_HV_CLUSTERS) || defined(HALO_DC_HV_OPEN_WALK)
			&& !(hv_clusters_blocked && neighbor_cluster_index < 256 &&
				(hv_clusters_blocked[neighbor_cluster_index >> 5] >> (neighbor_cluster_index & 31) & 1))
#endif
			)
		{
#ifdef HALO_DREAMCAST
			/* port: the portal's hull made once a view, and the region a
			rectangle (above) */
			struct portal_bounds const *bounds;

#ifdef DC_PREPARATION_BUILT
			/* (not for a portal whose bounds this view has: their test is
			cheaper) */
			if (DC_PREPARATION(DC_AB_PREPARATION) &&
				!(portal_index < MAXIMUM_CLUSTER_PORTALS_PER_STRUCTURE &&
					portal_bounds[portal_index].view == portal_bounds_view &&
					portal_bounds[portal_index].direction == direction) &&
				portal_sphere_beside_region(direction, portal, region_bounds))
			{
				DC_PREP_COUNT(DC_PREP_SPHERES_BESIDE, 1);
				continue;
			}
#endif
			bounds = portal_bounds_get(portal_index, direction);

			if (bounds->result == _portal_hull_from_portal_degenerate)
			{
				structure_visibility_traverse_cluster(
					neighbor_cluster_index,
					visible_region);
			}
			else if (bounds->result == _portal_hull_from_portal_succeeded)
			{
				struct portal_bounds *entry = (struct portal_bounds *)bounds;
				struct portal_region clipped_region;

				if (!render.visible_sky_model && entry->within == NONE)
				{
					entry->within = points_within_distance(
						(short)portal->vertices.count,
						(real_point3d const *)portal->vertices.address,
						render.camera.z_far);
				}
				if (render.visible_sky_model || entry->within)
				{
					clipped_region.vertex_count = portal_region_intersect(visible_region, bounds, &clipped_region);
					if (clipped_region.vertex_count > 0)
					{
						structure_visibility_traverse_cluster(
							neighbor_cluster_index,
							(struct portal_hull const *)&clipped_region);
					}
				}
			}
#else
			struct portal_hull portal_hull;
			short portal_result = portal_hull_from_portal(
				portal_index,
				direction,
				&portal_hull);

			if (portal_result == _portal_hull_from_portal_degenerate)
			{
				structure_visibility_traverse_cluster(
					neighbor_cluster_index,
					visible_region);
			}
			else if (portal_result == _portal_hull_from_portal_succeeded &&
				(render.visible_sky_model ||
					points_within_distance(
						(short)portal->vertices.count,
						(real_point3d const *)portal->vertices.address,
						render.camera.z_far)))
			{
				struct portal_hull clipped_hull;

				/* port: the visible region as a rectangle, the portal's
				hull's bounds and the region's met, not the hulls clipped
				(convex_hull2d_intersect: about 4% of a Dreamcast frame on
				bloodgulch). What the traversal makes of a region is its
				bounds (grow_clipping_rectangle_by_portal_hull), and a
				rectangle holds the hull it bounds, so no cluster or surface
				that was visible is lost; a few more may be drawn */
				clipped_hull.vertex_count = portal_rectangle_intersect(visible_region, &portal_hull, &clipped_hull);
				if (clipped_hull.vertex_count > 0)
				{
					structure_visibility_traverse_cluster(
						neighbor_cluster_index,
						&clipped_hull);
				}
				else if (clipped_hull.vertex_count == NONE)
				{
					error(_error_silent, "portal intersection failed.");
					structure_visibility_traverse_cluster(
						neighbor_cluster_index,
						visible_region);
				}
			}
#endif
		}
	}

	BIT_VECTOR_SET_FLAG(
		structure_visibility_globals.visited_cluster_flags,
		cluster_index,
		FALSE);

	return;
}

static void structure_visibility_find_clusters(
	void)
{
	struct structure_bsp *structure = global_structure_bsp_get();
	real_rectangle2d projection_bounds;
	unsigned long visited_cluster_flags[MAXIMUM_CLUSTERS_PER_STRUCTURE / LONG_BITS];
	struct portal_hull screen_hull;
	long rendered_cluster_index;

	if (render.cluster_index != NONE)
	{
#ifdef HALO_DREAMCAST
		portal_bounds_view++; /* port: (the portals' hulls made again for this view) */
		DC_PREP_COUNT(DC_PREP_VIEWS, 1); /* (phase N7's probe) */
#endif
		render_frustum_get_projection_bounds(&render.frustum, &projection_bounds);
		screen_hull.vertex_count = NUMBER_OF_POINTS_PER_RECTANGLE;
		screen_hull.vertices[0].x = projection_bounds.x0;
		screen_hull.vertices[0].y = projection_bounds.y0;
		screen_hull.vertices[1].x = projection_bounds.x1;
		screen_hull.vertices[1].y = projection_bounds.y0;
		screen_hull.vertices[2].x = projection_bounds.x1;
		screen_hull.vertices[2].y = projection_bounds.y1;
		screen_hull.vertices[3].x = projection_bounds.x0;
		screen_hull.vertices[3].y = projection_bounds.y1;
		structure_visibility_globals.visited_cluster_flags = visited_cluster_flags;
		csmemset(
			visited_cluster_flags,
			0,
			sizeof(visited_cluster_flags));
#ifdef HALO_DC_HV_CLUSTERS
		{
			float eye[3] = { render.camera.position.x, render.camera.position.y, render.camera.position.z };

			hv_clusters_blocked = DC_HV_CLUSTERS_ON && render.local_player_index >= 0 ?
				dc_hv_clusters_blocked(render.local_player_index, eye) : NULL;
		}
#elif defined(HALO_DC_HV_OPEN_WALK)
		hv_clusters_blocked = NULL;
#endif
#ifdef HALO_DREAMCAST
		{
			DC_PREP_BEGIN(traverse_start); /* port: (phase N7's probe) */
#ifdef DC_VISIBILITY_KERNEL_BUILT
			/* port: phase N24: the walk by dc_visibility.c's kernel, the C's
			where it says the view needs it; with the self-check, the C's
			first, then the kernel's, compared */
			if (DC_VISIBILITY_KERNEL())
			{
				boolean walked;

#ifdef HALO_DC_VISIBILITY_CHECK
				structure_visibility_traverse_cluster(
					(short)render.cluster_index,
					&screen_hull);
				dc_visibility_check_save_walk();
#endif
				walked = dc_visibility_walk();
				if (!walked)
				{
					csmemset(visited_cluster_flags, 0, sizeof(visited_cluster_flags));
					structure_visibility_traverse_cluster(
						(short)render.cluster_index,
						&screen_hull);
				}
#ifdef HALO_DC_VISIBILITY_CHECK
				dc_visibility_check_compare_walk(walked);
#endif
			}
			else
#endif
			structure_visibility_traverse_cluster(
				(short)render.cluster_index,
				&screen_hull);
			DC_PREP_END(DC_PREP_TRAVERSE, traverse_start);
		}
#else
		structure_visibility_traverse_cluster(
			(short)render.cluster_index,
			&screen_hull);
#endif



#if defined(HALO_DC_FRUSTUM_CAMERA_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
		/* port: the cluster frustums' camera part made once for the view
		(build.py --frustum-camera-once; small-wins step 20, 19a): the same
		frustums (render_cameras.c) */
		struct render_frustum_camera_part frustum_camera_part;
		boolean frustum_camera_part_made = FALSE;
#endif

		for (rendered_cluster_index = 0;
			(short)rendered_cluster_index < render.rendered_cluster_count;
			rendered_cluster_index++)
		{
			struct rendered_cluster *rendered_cluster = rendered_cluster_get(
				(short)rendered_cluster_index);
			real_rectangle2d frustum_bounds;

			TAG_BLOCK_GET_ELEMENT(
				&structure->clusters,
				rendered_cluster->cluster_index,
				struct structure_visibility_cluster);
			render_camera_build_clipped_frustum_bounds(
				&render.camera,
				&rendered_cluster->clip_bounds,
				&frustum_bounds);
			{
				DC_PREP_BEGIN(frustum_start); /* port: (phase N7's probe) */
#if defined(HALO_DC_FRUSTUM_CAMERA_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
				if (FRUSTUM_CAMERA_ONCE)
				{
					if (!frustum_camera_part_made)
					{
						render_camera_build_frustum_camera_part(&render.camera, &frustum_camera_part);
						frustum_camera_part_made = TRUE;
					}
#if defined(HALO_DC_FRUSTUM_KERNEL) || defined(HALO_DC_FRUSTUM_KERNEL_AB)
					/* port: (phase CF, --frustum-kernel) by the SH-4's vector unit, conservative (render_cameras.c) */
					if (FRUSTUM_KERNEL)
						render_camera_build_frustum_from_part_kernel(&render.camera, &frustum_camera_part, &frustum_bounds,
							&rendered_cluster->frustum);
					else
#endif
					render_camera_build_frustum_from_part(
						&render.camera,
						&frustum_camera_part,
						&frustum_bounds,
						&rendered_cluster->frustum);
#ifdef HALO_DC_FRUSTUM_KERNEL_CHECK
					render_camera_frustum_kernel_check(&render.camera, &frustum_camera_part, &frustum_bounds,
						&rendered_cluster->frustum);
#endif
#ifdef HALO_DC_FRUSTUM_CAMERA_ONCE_CHECK
					frustum_camera_once_check(&frustum_bounds, &rendered_cluster->frustum);
#endif
				}
				else
#endif
				render_camera_build_frustum(
					&render.camera,
					&frustum_bounds,
					&rendered_cluster->frustum,
					TRUE);
				DC_PREP_END(DC_PREP_FRUSTUMS, frustum_start);
			}
		}
	}

	return;
}

#ifdef HALO_DC_PROBE_OPEN_BOUNDS
/* PROBE (phase N119): the opened pass's count for the view's own, and its narrow clusters */
static long open_probe_wide, open_probe_narrow, open_probe_same, open_probe_clip, open_probe_beyond;
static boolean open_probe_armed;
#endif

void structure_visibility_compute(
	void)
{
	struct structure_bsp *structure = global_structure_bsp_get();

	/* port: a bsp (from the map) bigger than the engine's flags and arrays
	of its clusters and surfaces hold, or without its clusters' pvs, has
	nothing of it visible */
	if (!structure_bsp_port_verify(structure))
	{
		if (!warned_about_invalid_structure_bsp)
		{
			error(_error_silent, "structure bsp has %ld clusters and %ld surfaces (maximum %d and %d), or too little cluster data",
				structure->clusters.count, structure->surfaces.count,
				MAXIMUM_CLUSTERS_PER_STRUCTURE, MAXIMUM_SURFACES_PER_STRUCTURE);
			warned_about_invalid_structure_bsp = TRUE;
		}
		csmemset(render.visible_cluster_flags, 0, sizeof(render.visible_cluster_flags));
		render.environment_surface_count = 0;
		render.rendered_cluster_count = 0;
		return;
	}

	profile_enter(render_structure_visibility_portal_traversal);
	if (render.cluster_index != NONE)
	{
		csmemset(
			render.visible_cluster_flags,
			0,
			BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	}
	else
	{
		csmemset(
			render.visible_cluster_flags,
			-1,
			BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));
	}

	render.environment_surface_count = 0;
	csmemset(
		render.environment_surface_flags,
		0,
		BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count));
	render.rendered_cluster_count = 0;
#ifdef HALO_DREAMCAST
	{
		/* port: (phase N7's probe) */
		DC_PREP_BEGIN(walk_start);
#ifdef HALO_DC_HV_OPEN_WALK
		/* port: (phase HV4's VW, build.py --hv-open-walk) a cell the bake marked walk-free: no portal walk. The clusters its set
		allows among the camera cluster's pvs are rendered, each with the whole view's rectangle and frustum (the game's own
		structures_use_pvs_for_vs, with the set's clusters only); the surfaces' and objects' tests go on as they do, and HV's
		meshlet bits drop what the cell hides. A view with no set, or a cell that keeps its walk, is as without */
		if (DC_HV_OPEN_WALK_ON && DC_HV_CLUSTERS_ON && render.cluster_index != NONE && render.local_player_index >= 0 &&
			!render.camera.mirrored && !debug_portals &&
			dc_hv_open_walk(render.local_player_index,
				(float const[3]){ render.camera.position.x, render.camera.position.y, render.camera.position.z }))
		{
			unsigned long const *pvs = structure_bsp_get_cluster_pvs(structure, (short)render.cluster_index);
			uint32_t const *blocked = dc_hv_clusters_blocked(render.local_player_index,
				(float const[3]){ render.camera.position.x, render.camera.position.y, render.camera.position.z });
			real_rectangle2d view_bounds;
			short cluster_index;

			render_frustum_get_projection_bounds(&render.frustum, &view_bounds);
			for (cluster_index = 0; cluster_index < structure->clusters.count &&
				render.rendered_cluster_count < MAXIMUM_RENDERED_CLUSTERS; cluster_index++)
			{
				if (BIT_VECTOR_TEST_FLAG(pvs, cluster_index) &&
					(cluster_index == render.cluster_index || !blocked ||
						!(cluster_index < 256 && (blocked[cluster_index >> 5] >> (cluster_index & 31) & 1))))
				{
					struct rendered_cluster *rendered_cluster;

					BIT_VECTOR_SET_FLAG(render.visible_cluster_flags, cluster_index, TRUE);
					structure_visibility_globals.rendered_cluster_indices[cluster_index] = render.rendered_cluster_count++;
					rendered_cluster = rendered_cluster_get(structure_visibility_globals.rendered_cluster_indices[cluster_index]);
					rendered_cluster->cluster_index = cluster_index;
					rendered_cluster->clip_bounds = view_bounds;
					rendered_cluster->frustum = render.frustum;
				}
			}
		}
		else
#endif
		structure_visibility_find_clusters();
		DC_PREP_END(DC_PREP_FIND_CLUSTERS, walk_start);
#ifdef HALO_DC_HV_COUNTS
		dc_hv_clusters_seen[0]++;
		dc_hv_clusters_seen[1] += (unsigned long)render.rendered_cluster_count;
#endif
		DC_PREP_COUNT(DC_PREP_CLUSTERS, render.rendered_cluster_count);
	}
#else
	structure_visibility_find_clusters();
#endif

	if (structures_use_pvs_for_vs)
	{
		short cluster_index;

		render.rendered_cluster_count = 0;
		csmemcpy(
			render.visible_cluster_flags,
			structure_bsp_get_cluster_pvs(structure, (short)render.cluster_index),
			BIT_VECTOR_SIZE_IN_BYTES(structure->clusters.count));

		for (cluster_index = 0; cluster_index < structure->clusters.count; cluster_index++)
		{
			if (BIT_VECTOR_TEST_FLAG(render.visible_cluster_flags, cluster_index))
			{
				struct rendered_cluster *rendered_cluster;

				/* port: (as in structure_visibility_traverse_cluster) */
				if (render.rendered_cluster_count >= MAXIMUM_RENDERED_CLUSTERS)
				{
					break;
				}

				TAG_BLOCK_GET_ELEMENT(
					&structure->clusters,
					cluster_index,
					struct structure_visibility_cluster);
				match_vassert(
					"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
					0x118,
					render.rendered_cluster_count < MAXIMUM_RENDERED_CLUSTERS,
					"raise MAXIMUM_RENDERED_CLUSTERS");
				match_assert(
					"c:\\halo\\SOURCE\\structures\\structure_visibility.c",
					0x11B,
					cluster_index>=0 && cluster_index<MAXIMUM_CLUSTERS_PER_STRUCTURE);

				structure_visibility_globals.rendered_cluster_indices[cluster_index] = render.rendered_cluster_count++;
				rendered_cluster = rendered_cluster_get(structure_visibility_globals.rendered_cluster_indices[cluster_index]);
				rendered_cluster->cluster_index = cluster_index;
				render_frustum_get_projection_bounds(
					&render.frustum,
					&rendered_cluster->clip_bounds);
			}
		}
	}
	profile_exit(render_structure_visibility_portal_traversal);

	if (TAG_BLOCK_GET_ELEMENT(
		&structure->clusters,
		0,
		struct structure_visibility_cluster)->subclusters.count)
	{
#ifdef HALO_DC_PROBE_OPEN_BOUNDS
		/* PROBE (phase N119, an internal note), never a play build: before the view's own pass, its
		surfaces found with every reached cluster's clip rectangle opened to the whole view (a precomputed cluster set
		and the view's own frustum in place of the portal walk's rectangles); then the frustums and rectangles put
		back and the flags cleared, and the view's own pass runs as ever (its far state begun again) */
		if (render.rendered_cluster_count > 0 && !structures_use_pvs_for_vs && render.cluster_index != NONE)
		{
			static struct render_frustum open_frustums[MAXIMUM_RENDERED_CLUSTERS];
			static real_rectangle2d open_bounds[MAXIMUM_RENDERED_CLUSTERS];
			long words = BIT_VECTOR_SIZE_IN_LONGS(structure->surfaces.count), w;
			short k;
			real_rectangle2d open_view;

			/* (the whole view's rectangle, as the PVS mode gives a cluster) */
			render_frustum_get_projection_bounds(&render.frustum, &open_view);
			/* (its corners come reversed: put in order, the camera cluster's own rectangle, off centre in a split view) */
			if (open_view.x0 > open_view.x1)
			{
				real t = open_view.x0;

				open_view.x0 = open_view.x1;
				open_view.x1 = t;
			}
			if (open_view.y0 > open_view.y1)
			{
				real t = open_view.y0;

				open_view.y0 = open_view.y1;
				open_view.y1 = t;
			}

			open_probe_narrow = 0;
			for (k = 0; k < render.rendered_cluster_count; k++)
			{
				struct rendered_cluster *c = rendered_cluster_get(k);
				real_rectangle2d frustum_bounds;

				open_frustums[k] = c->frustum;
				open_bounds[k] = c->clip_bounds;
				if ((c->clip_bounds.x1 - c->clip_bounds.x0) * (c->clip_bounds.y1 - c->clip_bounds.y0) <
					0.1f * (open_view.x1 - open_view.x0) * (open_view.y1 - open_view.y0))
					open_probe_narrow++;
				c->clip_bounds = open_view;
				render_camera_build_clipped_frustum_bounds(&render.camera, &c->clip_bounds, &frustum_bounds);
				render_camera_build_frustum(&render.camera, &frustum_bounds, &c->frustum, TRUE);
			}
			structure_visibility_traverse_subclusters(structure);
			open_probe_wide = 0;
			for (w = 0; w < words; w++)
				open_probe_wide += __builtin_popcount(render.environment_surface_flags[w]);
			csmemset(render.environment_surface_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count));
			render.environment_surface_count = 0;
			/* (the self-check: today's rectangles through the same frustum build, which must count today's) */
			for (k = 0; k < render.rendered_cluster_count; k++)
			{
				struct rendered_cluster *c = rendered_cluster_get(k);
				real_rectangle2d frustum_bounds;

				render_camera_build_clipped_frustum_bounds(&render.camera, &open_bounds[k], &frustum_bounds);
				render_camera_build_frustum(&render.camera, &frustum_bounds, &c->frustum, TRUE);
			}
			structure_visibility_traverse_subclusters(structure);
			open_probe_same = 0;
			for (w = 0; w < words; w++)
				open_probe_same += __builtin_popcount(render.environment_surface_flags[w]);
			csmemset(render.environment_surface_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count));
			render.environment_surface_count = 0;
			/* (today's rectangles clipped to the whole view's) */
			open_probe_beyond = 0;
			for (k = 0; k < render.rendered_cluster_count; k++)
			{
				struct rendered_cluster *c = rendered_cluster_get(k);
				real_rectangle2d frustum_bounds, clipped = open_bounds[k];

				if (clipped.x0 < open_view.x0 || clipped.x1 > open_view.x1 || clipped.y0 < open_view.y0 ||
					clipped.y1 > open_view.y1)
					open_probe_beyond++;
				clipped.x0 = MAX(clipped.x0, open_view.x0);
				clipped.x1 = MIN(clipped.x1, open_view.x1);
				clipped.y0 = MAX(clipped.y0, open_view.y0);
				clipped.y1 = MIN(clipped.y1, open_view.y1);
				render_camera_build_clipped_frustum_bounds(&render.camera, &clipped, &frustum_bounds);
				render_camera_build_frustum(&render.camera, &frustum_bounds, &c->frustum, TRUE);
			}
			structure_visibility_traverse_subclusters(structure);
			open_probe_clip = 0;
			for (w = 0; w < words; w++)
				open_probe_clip += __builtin_popcount(render.environment_surface_flags[w]);
			csmemset(render.environment_surface_flags, 0, BIT_VECTOR_SIZE_IN_BYTES(structure->surfaces.count));
			render.environment_surface_count = 0;
			for (k = 0; k < render.rendered_cluster_count; k++)
			{
				struct rendered_cluster *c = rendered_cluster_get(k);

				c->frustum = open_frustums[k];
				c->clip_bounds = open_bounds[k];
			}
			open_probe_armed = TRUE;
		}
#endif
#ifdef HALO_DREAMCAST
		/* port: (phase N7's probe) */
		DC_PREP_BEGIN(subclusters_start);
#ifdef HALO_DC_VISIBILITY_CHECK
		/* port: phase N24's self-check: the C's boxes (the kernel off for
		them: a check build has no A/B), then the kernel's, compared */
		if (DC_VISIBILITY_KERNEL())
		{
			extern boolean dc_visibility_check_c_boxes;

			dc_visibility_check_c_boxes = TRUE;
			structure_visibility_traverse_subclusters(structure);
			dc_visibility_check_c_boxes = FALSE;
			dc_visibility_check_save_surfaces();
			structure_visibility_traverse_subclusters(structure);
			dc_visibility_check_compare_surfaces();
		}
		else
#endif
		structure_visibility_traverse_subclusters(structure);
		DC_PREP_END(DC_PREP_SUBCLUSTERS, subclusters_start);
#else
		structure_visibility_traverse_subclusters(structure);
#endif
	}
	else
	{
		if (!warned_about_missing_subclusters)
		{
			if (structure->surfaces.count > 0)
			{
				error(
					_error_silent,
					"### WARNING: this structure_bsp needs to be reimported for new, faster visibility.");
			}

			warned_about_missing_subclusters = TRUE;
		}

		structure_visibility_traverse_surface_lists(structure);
	}

#ifdef HALO_DC_PROBE_OPEN_BOUNDS
	/* PROBE (phase N119): the view's own surfaces against the opened pass's, a view's mean every 240 views */
	if (open_probe_armed)
	{
		static double open_today, open_wide, open_views, open_clusters, open_narrow, open_same, open_clip, open_beyond;
		long words = BIT_VECTOR_SIZE_IN_LONGS(structure->surfaces.count), w, today = 0;

		open_probe_armed = FALSE;
		for (w = 0; w < words; w++)
			today += __builtin_popcount(render.environment_surface_flags[w]);
		open_today += today;
		open_wide += open_probe_wide;
		open_same += open_probe_same;
		open_clip += open_probe_clip;
		open_beyond += open_probe_beyond;
		open_views += 1.0;
		open_clusters += render.rendered_cluster_count;
		open_narrow += open_probe_narrow;
		if ((long)open_views % 240 == 0)
			printf("open-bounds: views=%.0f surfaces_today=%.1f surfaces_same=%.1f surfaces_open=%.1f surfaces_clipped=%.1f clusters=%.2f beyond=%.2f narrow=%.2f (a view)\n",
				open_views, open_today / open_views, open_same / open_views, open_wide / open_views, open_clip / open_views, open_clusters / open_views, open_beyond / open_views,
				open_narrow / open_views);
	}
#endif
#ifdef HALO_DREAMCAST
	HIGHWATER("render_surfaces", render.environment_surface_count);
	HIGHWATER("render_clusters", render.rendered_cluster_count);
	HIGHWATER("bsp_clusters", structure->clusters.count);
	HIGHWATER("bsp_surfaces", structure->surfaces.count);
#endif

	/* port: a frame that reaches the structure triangles' limit is said once */
	if (render.environment_surface_count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES &&
		!warned_about_environment_surfaces)
	{
		error(_error_silent, "a frame stopped at %d structure triangles",
			MAXIMUM_RENDERED_ENVIRONMENT_SURFACES);
		warned_about_environment_surfaces = TRUE;
	}

	return;
}
