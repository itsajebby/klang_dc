/*
DC_NATIVE_PREP.C

Phase NF-P (an internal note; N139's recount, section 4
row 2): the preparation's parts that were still general C, as native loops,
behind build.py --native-prep. Each is exact: the same operations in the same
order on the same data (the game's units are -ffp-contract=off, without
-ffast-math, and so is this one), so each view's lists come out the same.

- The subclusters (structure_visibility_traverse_subclusters, masked, with
  N24's boxes): one loop over the rendered clusters' subclusters read in
  place, no call a subcluster, the masks' bits counted inline (the SH-4 has
  no popcount: libgcc's __popcountsi2 was a call a mask).
- The objects' find (structure_visibility_find_objects for the collideable
  and noncollideable partitions): the clusters' reference lists walked in
  place, the object looked up once (objects.c's marks and render sphere
  inline, the definition's radius kept for the call), the frustum's sphere
  test inline; no call through the five pointers an object.

--native-prep-check runs the C beside each (dc_native_prep_check_*) and
prints what differs.
*/

#include "cseries.h"
#include "math/real_math.h"
#include "cseries/errors.h"
#include "memory/data.h"
#include "objects/objects.h"
#include "objects/reference_lists.h"
#include "render/render.h"
#include "structures/cluster_partitions.h"
#include "structures/structure_bsp_definitions.h"
#include "structures/structures.h"
#include "tag_files/tag_groups.h"

#include <stdio.h>

#include "dc_native_prep.h"
#include "dc_visibility.h"

#if defined(DC_NATIVE_PREP_BUILT) && defined(DC_VISIBILITY_KERNEL_BUILT)

/* (structure_visibility.c's tag layouts, which it keeps private; dc_visibility.c's copy) */
struct native_prep_tag_cluster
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

struct native_prep_tag_subcluster
{
	real_rectangle3d world_bounds;
	struct tag_block surface_indices;
};

typedef char native_prep_tag_cluster_size_assert[sizeof(struct native_prep_tag_cluster) == 0x68 ? 1 : -1];
typedef char native_prep_tag_subcluster_size_assert[sizeof(struct native_prep_tag_subcluster) == 0x24 ? 1 : -1];

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
/* (phase CM4-M: the converter's masks in a subcluster's own block: a long of its valid surfaces, then the masks, a pair of
longs each; count longs in all. structure_visibility.c's subcluster_masks_in_place) */
static inline __attribute__((always_inline)) long native_in_place_surfaces(
	struct native_prep_tag_subcluster const *subcluster)
{
	return subcluster->surface_indices.count > 0 ? *(long const *)subcluster->surface_indices.address : 0;
}

static inline __attribute__((always_inline)) struct dc_native_prep_mask const *native_in_place_masks(
	struct native_prep_tag_subcluster const *subcluster,
	struct dc_native_prep_mask const **end)
{
	long const *block = (long const *)subcluster->surface_indices.address;
	long count = subcluster->surface_indices.count;

	if (count <= 0)
	{
		*end = NULL;
		return NULL;
	}
	*end = (struct dc_native_prep_mask const *)(block + 1) + (count - 1) / 2;
	return (struct dc_native_prep_mask const *)(block + 1);
}
#endif
#line 72

/* a word's bits counted (what __builtin_popcountl counts) */
static inline __attribute__((always_inline)) unsigned long native_popcount(unsigned long x)
{
	x = x - ((x >> 1) & 0x55555555UL);
	x = (x & 0x33333333UL) + ((x >> 2) & 0x33333333UL);
	x = (x + (x >> 4)) & 0x0f0f0f0fUL;
	return (x * 0x01010101UL) >> 24;
}

/* a cluster's frustum for its subclusters' boxes: dc_visibility_cube_prepare's, each side plane's nearest corner as
three float offsets into a box (real_rectangle3d's n), for one unrolled test */
struct native_cube
{
	real x0, x1, y0, y1, z0, z1;
	struct
	{
		real i, j, k, d;
		long x, y, z;
	} planes[4];
};

static inline void native_cube_prepare(struct render_frustum const *frustum, struct native_cube *native)
{
	struct dc_visibility_cube cube;
	short index;

	dc_visibility_cube_prepare(frustum, &cube);
	native->x0 = cube.world_bounds.x0;
	native->x1 = cube.world_bounds.x1;
	native->y0 = cube.world_bounds.y0;
	native->y1 = cube.world_bounds.y1;
	native->z0 = cube.world_bounds.z0;
	native->z1 = cube.world_bounds.z1;
	for (index = 0; index < 4; index++)
	{
		native->planes[index].i = cube.planes[index].plane.n.i;
		native->planes[index].j = cube.planes[index].plane.n.j;
		native->planes[index].k = cube.planes[index].plane.n.k;
		native->planes[index].d = cube.planes[index].plane.d;
		native->planes[index].x = cube.planes[index].x;
		native->planes[index].y = cube.planes[index].y;
		native->planes[index].z = cube.planes[index].z;
	}
}

#define NATIVE_PLANE_OUT(cube, n, p) \
	((n)[(cube)->planes[p].x] * (cube)->planes[p].i + (n)[(cube)->planes[p].y] * (cube)->planes[p].j + \
		(n)[(cube)->planes[p].z] * (cube)->planes[p].k - (cube)->planes[p].d > 0.0f)

/* dc_visibility_cube_visible: the same tests in the same order, the same products and sums */
static inline __attribute__((always_inline)) boolean native_cube_visible(struct native_cube const *cube, real_rectangle3d const *bounds)
{
	real const *n = bounds->n;

	if (cube->x1 < bounds->x0 || cube->y1 < bounds->y0 || cube->z1 < bounds->z0 || cube->x0 > bounds->x1 ||
		cube->y0 > bounds->y1 || cube->z0 > bounds->z1)
		return FALSE;
	return !(NATIVE_PLANE_OUT(cube, n, 0) || NATIVE_PLANE_OUT(cube, n, 1) || NATIVE_PLANE_OUT(cube, n, 2) ||
		NATIVE_PLANE_OUT(cube, n, 3));
}

void dc_native_prep_subclusters(
	struct structure_bsp const *structure,
	struct dc_native_prep_masks const *masks,
	int whole_view,
	unsigned long *far_seen,
	long far_seen_words)
{
	unsigned long *flags = render.environment_surface_flags;
	long count = render.environment_surface_count;
	long const surface_total = structure->surfaces.count;
	short const cluster_count = render.rendered_cluster_count;
	struct native_cube cube;
	short rendered_cluster_index;

	/* the view from its start (no surface yet, so no flag: structure_visibility_compute cleared both) when every
	subcluster of its clusters together could not reach the frame's limit: then no subcluster could, each takes
	the masks' way and none of the limit's tests can stop the walk, so the masks are ORed in alone and the count
	is the flags' bits at the end (the bits each added, in any order) */
	if (count == 0)
	{
		long bound = 0;

		for (rendered_cluster_index = 0; rendered_cluster_index < cluster_count; rendered_cluster_index++)
		{
			short cluster_index = render.rendered_clusters[rendered_cluster_index].cluster_index;
			struct native_prep_tag_cluster const *cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters, cluster_index,
				struct native_prep_tag_cluster);
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
			long index;

			if (masks->in_place)
			{
				struct native_prep_tag_subcluster const *in_place_subcluster =
					(struct native_prep_tag_subcluster const *)cluster->subclusters.address;

				for (index = 0; (short)index < cluster->subclusters.count; index++)
					bound += native_in_place_surfaces(&in_place_subcluster[index]);
			}
			else
			{
				long const *surfaces = &masks->subcluster_surfaces[masks->cluster_first[cluster_index]];

				for (index = 0; (short)index < cluster->subclusters.count; index++)
					bound += surfaces[index];
			}
#else
#line 161
			long const *surfaces = &masks->subcluster_surfaces[masks->cluster_first[cluster_index]];
			long index;

			for (index = 0; (short)index < cluster->subclusters.count; index++)
				bound += surfaces[index];
#endif
#line 166
		}
		if (bound < MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
		{
			long words = BIT_VECTOR_SIZE_IN_LONGS(surface_total), word;

			for (rendered_cluster_index = 0; rendered_cluster_index < cluster_count; rendered_cluster_index++)
			{
				struct rendered_cluster *rendered_cluster = &render.rendered_clusters[rendered_cluster_index];
				struct native_prep_tag_cluster const *cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters,
					rendered_cluster->cluster_index, struct native_prep_tag_cluster);
				struct native_prep_tag_subcluster const *subcluster =
					(struct native_prep_tag_subcluster const *)cluster->subclusters.address;
				long subcluster_index, number = masks->cluster_first[rendered_cluster->cluster_index];

				native_cube_prepare(whole_view ? &render.frustum : &rendered_cluster->frustum, &cube);
				for (subcluster_index = 0; (short)subcluster_index < cluster->subclusters.count;
					subcluster_index++, subcluster++, number++)
				{
					struct dc_native_prep_mask const *mask, *end;

					/* (the box two ahead fetched while this one is tested: the boxes are the tag's, a line or two
					apart) */
					__builtin_prefetch(subcluster + 2);
					if (!native_cube_visible(&cube, &subcluster->world_bounds))
						continue;
					if (far_seen && (number >> LONG_BITS_BITS) < far_seen_words)
						far_seen[number >> LONG_BITS_BITS] |= 1UL << (number & (LONG_BITS - 1));
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
					if (masks->in_place)
						mask = native_in_place_masks(subcluster, &end);
					else
					{
						mask = &masks->masks[masks->subcluster_first[number]];
						end = &masks->masks[masks->subcluster_first[number + 1]];
					}
#else
#line 193
					mask = &masks->masks[masks->subcluster_first[number]];
					end = &masks->masks[masks->subcluster_first[number + 1]];
#endif
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
					for (; mask && mask < end; mask++)
#else
#line 195
					for (; mask < end; mask++)
#endif
#line 196
						flags[mask->word] |= mask->bits;
				}
			}
			for (word = 0; word < words; word++)
				count += native_popcount(flags[word]);
			render.environment_surface_count = count;
			return;
		}
	}

	for (rendered_cluster_index = 0; rendered_cluster_index < cluster_count; rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster = &render.rendered_clusters[rendered_cluster_index];
		struct native_prep_tag_cluster const *cluster;
		struct native_prep_tag_subcluster const *subcluster;
		long subcluster_index, number;

		if (count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
			break;
		cluster = TAG_BLOCK_GET_ELEMENT(&structure->clusters, rendered_cluster->cluster_index,
			struct native_prep_tag_cluster);
		native_cube_prepare(whole_view ? &render.frustum : &rendered_cluster->frustum, &cube);
		subcluster = (struct native_prep_tag_subcluster const *)cluster->subclusters.address;
		number = masks->cluster_first[rendered_cluster->cluster_index];
		for (subcluster_index = 0; (short)subcluster_index < cluster->subclusters.count;
			subcluster_index++, subcluster++, number++)
		{
			if (count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
				break;
			if (!native_cube_visible(&cube, &subcluster->world_bounds))
				continue;
			if (far_seen && (number >> LONG_BITS_BITS) < far_seen_words)
				far_seen[number >> LONG_BITS_BITS] |= 1UL << (number & (LONG_BITS - 1));
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
			if (count + (masks->in_place ? native_in_place_surfaces(subcluster) : masks->subcluster_surfaces[number]) <
				MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
#else
#line 229
			if (count + masks->subcluster_surfaces[number] < MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
#endif
#line 230
			{
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
				struct dc_native_prep_mask const *end;
				struct dc_native_prep_mask const *mask = masks->in_place ? native_in_place_masks(subcluster, &end) :
					&masks->masks[masks->subcluster_first[number]];

				if (!masks->in_place)
					end = &masks->masks[masks->subcluster_first[number + 1]];
#else
#line 231
				struct dc_native_prep_mask const *mask = &masks->masks[masks->subcluster_first[number]];
				struct dc_native_prep_mask const *end = &masks->masks[masks->subcluster_first[number + 1]];
#endif
#line 233

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
				for (; mask && mask < end; mask++)
#else
#line 234
				for (; mask < end; mask++)
#endif
#line 235
				{
					unsigned long word = flags[mask->word];

					flags[mask->word] = word | mask->bits;
					count += native_popcount(mask->bits & ~word);
				}
			}
			else
			{
				/* (one that could reach the frame's limit: a surface at a time, as the C) */
				long const *surface = (long const *)subcluster->surface_indices.address;
				long index;

#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
				if (masks->in_place)
				{
					struct dc_native_prep_mask const *in_place_end;
					struct dc_native_prep_mask const *in_place_mask = native_in_place_masks(subcluster, &in_place_end);

					for (; in_place_mask && in_place_mask < in_place_end; in_place_mask++)
					{
						long bit;

						for (bit = 0; bit < LONG_BITS; bit++)
						{
							long in_place_surface;

							if (!(in_place_mask->bits & (1UL << bit)))
								continue;
							in_place_surface = ((long)in_place_mask->word << LONG_BITS_BITS) + bit;
							if (!BIT_VECTOR_TEST_FLAG(flags, in_place_surface))
							{
								if (count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
									break;
								BIT_VECTOR_SET_FLAG(flags, in_place_surface, TRUE);
								count++;
							}
						}
						if (bit < LONG_BITS)
							break;
					}
					continue;
				}
#endif
#line 248
				for (index = 0; index < subcluster->surface_indices.count; surface++, index++)
				{
					if ((unsigned long)*surface >= (unsigned long)surface_total)
						continue;
					if (!BIT_VECTOR_TEST_FLAG(flags, *surface))
					{
						if (count >= MAXIMUM_RENDERED_ENVIRONMENT_SURFACES)
							break;
						BIT_VECTOR_SET_FLAG(flags, *surface, TRUE);
						count++;
					}
				}
			}
		}
	}
	render.environment_surface_count = count;
}

/* render_frustum_sphere_visible(frustum, point, radius) != 0: its tests,
with its products and sums, to the first that fails */
static inline __attribute__((always_inline)) boolean native_sphere_visible(
	struct render_frustum const *frustum,
	real_point3d const *point,
	real radius)
{
	short index;

	if (frustum->world_bounds.x1 < point->x - radius || frustum->world_bounds.y1 < point->y - radius ||
		frustum->world_bounds.z1 < point->z - radius || frustum->world_bounds.x0 > point->x + radius ||
		frustum->world_bounds.y0 > point->y + radius || frustum->world_bounds.z0 > point->z + radius)
		return FALSE;
	for (index = 0; index < 6; index++)
	{
		if (plane3d_distance_to_point(&frustum->world_planes[index], point) > radius)
			return FALSE;
	}
	return TRUE;
}

enum
{
	RADIUS_KEPT = 16, /* (definitions' render radii kept for a call, by the definition index's low bits) */
};

short dc_native_prep_find_objects(
	long *result_indices,
	short maximum_count,
	struct cluster_partition const *partition)
{
	struct data_array *references = partition->data_reference_data;
	long const marker = global_object_marker;
	boolean const whole = render.cluster_index == NONE;
	short const cluster_count = render.rendered_cluster_count;
	short found_count = 0;
	short rendered_cluster_index;
	long kept_definition[RADIUS_KEPT];
	real kept_radius[RADIUS_KEPT];
	short index;

	for (index = 0; index < RADIUS_KEPT; index++)
		kept_definition[index] = NONE;
	for (rendered_cluster_index = 0; rendered_cluster_index < cluster_count; rendered_cluster_index++)
	{
		struct rendered_cluster const *rendered_cluster = &render.rendered_clusters[rendered_cluster_index];
		short cluster_index = rendered_cluster->cluster_index;
		/* (cluster_partition_get_first_reference: a cluster index past the lists has an empty one) */
		long reference_index = cluster_index < 0 || cluster_index >= MAXIMUM_CLUSTERS_PER_STRUCTURE ? NONE :
			partition->cluster_first_data_references[cluster_index];

		while (reference_index != NONE)
		{
			struct data_reference const *reference = (struct data_reference const *)datum_get(references,
				reference_index);
			long object_index = reference->datum_index;
			struct object_datum *object;
			long definition_index;
			short slot;
			real radius;

			reference_index = reference->next_reference_index;
			object = (struct object_datum *)object_header_get(object_index)->datum;
			if (object->object.magic_number == marker)
				continue;
			definition_index = object->definition_index;
			slot = (short)(definition_index & (RADIUS_KEPT - 1));
			if (kept_definition[slot] != definition_index)
			{
				kept_definition[slot] = definition_index;
				kept_radius[slot] = object_definition_get(definition_index)->object.render_bounding_radius;
			}
			radius = kept_radius[slot];
#ifdef HALO_DC_FRUSTUM_KERNEL_CHECK
			/* port: (phase CF's check) the test against the cluster's kernel twin too, counted */
			if (!whole)
			{
				struct render_frustum const *dc_frustum_kernel_twin(struct render_frustum const *frustum);
				void dc_frustum_kernel_sphere_verdicts(short exact, short twin);
				struct render_frustum const *twin = dc_frustum_kernel_twin(&rendered_cluster->frustum);

				if (twin)
					dc_frustum_kernel_sphere_verdicts(
						native_sphere_visible(&rendered_cluster->frustum, &object->object.bounding_sphere_center, radius),
						native_sphere_visible(twin, &object->object.bounding_sphere_center, radius));
			}
#endif
			if (found_count < maximum_count &&
				(whole || native_sphere_visible(&rendered_cluster->frustum, &object->object.bounding_sphere_center,
					radius)))
			{
				result_indices[found_count++] = object_index;
				object->object.magic_number = marker;
			}
		}
	}
	return found_count;
}

#endif
