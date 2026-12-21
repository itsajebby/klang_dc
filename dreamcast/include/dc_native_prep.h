/*
DC_NATIVE_PREP.H

Phase NF-P (an internal note): the preparation's parts
that were not native yet, as native loops (dc_native_prep.c), behind
build.py --native-prep (HALO_DC_NATIVE_PREP); --native-prep-check
(HALO_DC_NATIVE_PREP_CHECK) runs the C beside them and compares.
*/

#ifndef __DC_NATIVE_PREP_H
#define __DC_NATIVE_PREP_H

#if defined(HALO_DC_NATIVE_PREP) || defined(HALO_DC_NATIVE_PREP_CHECK)
#define DC_NATIVE_PREP_BUILT 1
#define DC_NATIVE_PREP 1
#else
#define DC_NATIVE_PREP 0
#endif

#ifdef DC_NATIVE_PREP_BUILT

struct structure_bsp;
struct cluster_partition;

/* structure_visibility.c's subcluster masks, as the native pass reads them */
struct dc_native_prep_mask
{
	unsigned short word;
	unsigned short pad;
	unsigned long bits;
};

struct dc_native_prep_masks
{
	long const *cluster_first;
	long const *subcluster_first;
	long const *subcluster_surfaces;
	struct dc_native_prep_mask const *masks;
#ifdef HALO_DC_CAMPAIGN_SURFACE_MASKS
	long in_place;  /* phase CM4-M: the masks are the converter's, in each subcluster's own block (structure_visibility.c) */
#endif
};

/* structure_visibility_traverse_subclusters' walk of the rendered clusters'
subclusters (masked, with the visibility kernel's boxes, no
far structure this view): the same surfaces' flags and count. WHOLE_VIEW:
every cluster tested against render.frustum (the pvs mode, or no camera
cluster). FAR_SEEN (or NULL): the far versions' bit a subcluster seen, set as
the C sets it */
void dc_native_prep_subclusters(struct structure_bsp const *structure, struct dc_native_prep_masks const *masks,
	int whole_view, unsigned long *far_seen, long far_seen_words);

/* structure_visibility_find_objects for an object partition (the collideable
or noncollideable objects, with objects.c's marks and render spheres): the
same objects in the same order, marked as the C marks them */
short dc_native_prep_find_objects(long *result_indices, short maximum_count,
	struct cluster_partition const *partition);

#endif

#endif
