/*
OBJECT_BOUNDS_CACHE.C

The objects' bounding spheres packed by absolute index, so collision's object
loop (collisions.c) passes over the far objects of a crowded cluster without
reading each one. Written by their only writer (object_compute_node_matrices);
an entry counts only for its datum index and until the game state is next
replaced (game_state.c). The same test on the same values: the features
gathered do not change. (Kept out of the game state, whose layout the saved
games share.)
*/

#include "cseries.h"
#include "math/real_math.h"
#include "objects/objects.h"
#ifdef HALO_DREAMCAST
#include "dc_highwater.h" /* port: (HIGHWATER) */
#endif

struct object_bounds
{
	long object_index;
	long epoch;
	real_point3d center;
	real radius;
};

#if defined(HALO_DREAMCAST) && !defined(HALO_DC_DISC_CAMPAIGN) && !defined(HALO_DC_NETWORK)
/* port: the multiplayer disc keeps the bounds of the first 512 objects of the
table (build.py --highwater, 2026-10-30: the highest index kept was 123 in CTF at
4 views and the six heaviest maps; 4.2x); an object past them has no bounds
kept, which is "not known" */
#define OBJECT_BOUNDS_COUNT 512
#else
#define OBJECT_BOUNDS_COUNT MAXIMUM_OBJECTS_PER_MAP
#endif
static struct object_bounds object_bounds[OBJECT_BOUNDS_COUNT];
static long object_bounds_epoch = 1;

void object_bounds_cache_update(
	long object_index,
	real_point3d const *center,
	real radius)
{
	struct object_bounds *bounds;

#ifdef HALO_DREAMCAST
	HIGHWATER("object_bounds_index", DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) + 1);
#endif
	if ((unsigned long)DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) >= OBJECT_BOUNDS_COUNT)
		return;
	bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	bounds->object_index = object_index;
	bounds->epoch = object_bounds_epoch;
	bounds->center = *center;
	bounds->radius = radius;
}

void object_bounds_cache_invalidate(
	void)
{
	object_bounds_epoch++;
}

/* whether the object's bounding sphere is known to be out of the reach of
the point (collision's own test on the copy); FALSE when it is not known */
boolean object_bounds_cache_out_of_reach(
	long object_index,
	real_point3d const *point,
	real radius)
{
	struct object_bounds const *bounds;

	if ((unsigned long)DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) >= OBJECT_BOUNDS_COUNT)
		return FALSE;
	bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	return bounds->object_index == object_index && bounds->epoch == object_bounds_epoch &&
		!point_in_sphere(point, &bounds->center, bounds->radius + radius);
}

#if defined(HALO_DC_BOUNDS_FIRST) || defined(HALO_DC_BOUNDS_FIRST_AB)
/* port: (phase N107, build.py --bounds-first; upstream OpenCE c4872c5e) whether the vector from the
point is known to miss the object's bounding sphere (collision's own test, fast_vector_intersects_sphere,
on the copy); FALSE when it is not known */
boolean object_bounds_cache_missed_by_vector(
	long object_index,
	real_point3d const *point,
	real_vector3d const *vector)
{
	struct object_bounds const *bounds;

	if ((unsigned long)DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) >= OBJECT_BOUNDS_COUNT)
		return FALSE;
	bounds = &object_bounds[DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index)];
	return bounds->object_index == object_index && bounds->epoch == object_bounds_epoch &&
		!fast_vector_intersects_sphere(point, vector, &bounds->center, bounds->radius);
}
#endif
