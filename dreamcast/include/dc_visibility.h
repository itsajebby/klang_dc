/*
DC_VISIBILITY.H

Phase N24 (an internal note): the structure's
portal walk and its subclusters' boxes as a kernel (dc_visibility.c), behind
build.py's default since 2026-10-29 (disc 90: -3.3 ms a frame at 4 views;
--no-visibility-kernel turns it off), --visibility-kernel-ab (the A/B disc's
window) and --visibility-kernel-check (today's walk and the kernel both run
on every view, and what they made compared). Included by the game's units
(structure_visibility.c) and dc_visibility.c only: it names the game's types.

The kernel does the C's arithmetic, each product and sum in the C's order
(the game is built -ffp-contract=off, without -ffast-math), so its numbers
are the C's bits on Flycast and on the console alike: the same clusters, in
the same order, with the same rectangles.
*/

#ifndef DC_VISIBILITY_H
#define DC_VISIBILITY_H

#include "dc_bench.h"

#if defined(HALO_DC_VISIBILITY_KERNEL)
#define DC_VISIBILITY_KERNEL_BUILT 1
#define DC_VISIBILITY_KERNEL() 1
#elif defined(HALO_DC_VISIBILITY_KERNEL_AB)
#define DC_VISIBILITY_KERNEL_BUILT 1
#define DC_VISIBILITY_KERNEL() DC_AB2(DC_AB2_VISIBILITY_KERNEL)
#else
#define DC_VISIBILITY_KERNEL() 0
#endif

/* phase VH (build.py --portal-hulls-kernel; an internal note): the walk's loop over a
cluster's links and the portal hulls it makes in assembly (dc_visibility_sh4.S), the C's numbers to the bit. Phase VP
(--visibility-prune): a cluster reached with a region inside one it was already entered with this view is not walked
again (it can add no cluster, bound or order: a path's region only shrinks). --portal-kernel-ab: the A/B's windows */
#if defined(DC_VISIBILITY_KERNEL_BUILT) && defined(HALO_DC_PORTAL_HULLS)
#define DC_PORTAL_HULLS_BUILT 1
#define DC_PORTAL_HULLS() 1
#elif defined(DC_VISIBILITY_KERNEL_BUILT) && defined(HALO_DC_PORTAL_KERNEL_AB)
#define DC_PORTAL_HULLS_BUILT 1
#define DC_PORTAL_HULLS() DC_AB3(DC_AB3_PORTAL_HULLS)
#else
#define DC_PORTAL_HULLS() 0
#endif
#if defined(DC_VISIBILITY_KERNEL_BUILT) && defined(HALO_DC_VISIBILITY_PRUNE)
#define DC_VISIBILITY_PRUNE_BUILT 1
#define DC_VISIBILITY_PRUNE() 1
#elif defined(DC_VISIBILITY_KERNEL_BUILT) && defined(HALO_DC_PORTAL_KERNEL_AB)
#define DC_VISIBILITY_PRUNE_BUILT 1
#define DC_VISIBILITY_PRUNE() DC_AB3(DC_AB3_VISIBILITY_PRUNE)
#else
#define DC_VISIBILITY_PRUNE() 0
#endif

/* phase BW (build.py --bounds-walk; an internal note, G4's W1): the walk keeps one clip rectangle a
cluster and scans a cluster's links with its rectangle as it stands, again only when it grows, in place of every path
through the portals. Its clusters and rectangles contain the path walk's (--bounds-walk-check runs both on every view and
says so); it rides on VH's dc_vh_scan. --bounds-walk-ab: the A/B's window */
#if defined(DC_PORTAL_HULLS_BUILT) && (defined(HALO_DC_BOUNDS_WALK) || defined(HALO_DC_BOUNDS_WALK_CHECK))
#define DC_BOUNDS_WALK_BUILT 1
#define DC_BOUNDS_WALK() 1
#elif defined(DC_PORTAL_HULLS_BUILT) && defined(HALO_DC_BOUNDS_WALK_AB)
#define DC_BOUNDS_WALK_BUILT 1
#define DC_BOUNDS_WALK() DC_AB3(DC_AB3_BOUNDS_WALK)
#else
#define DC_BOUNDS_WALK() 0
#endif

/* the hidden sky (build.py --hidden-sky, off; --hidden-sky-ab the A/B window; --sky-count the test made and counted, the
sky drawn as today): render_sky leaves the sky's model out of a view where no sky face can show: N24's walk (each
rendered cluster's +sky faces, those wholly beyond a side plane of the cluster's frustum put aside) and then N17's
rays from the eye to the faces left (dc_visibility.c). The model's animation phases and lights' lens flares go on */
#if defined(HALO_DC_HIDDEN_SKY)
#define DC_HIDDEN_SKY_BUILT 1
#define DC_HIDDEN_SKY() 1
#elif defined(HALO_DC_HIDDEN_SKY_AB)
#define DC_HIDDEN_SKY_BUILT 1
#define DC_HIDDEN_SKY() DC_AB3(DC_AB3_HIDDEN_SKY)
#elif defined(HALO_DC_SKY_COUNT)
#define DC_HIDDEN_SKY_BUILT 1
#define DC_HIDDEN_SKY() 0
#else
#define DC_HIDDEN_SKY() 0
#endif

/* (the rays on top of the walk, build.py --hidden-sky-rays, off: the faces the walk leaves, each tried by rays to its
polygon's points: an approximation (a sky face seen through a gap as narrow as a doorway at a distance slips between
its samples: Wizard's spawn, in the picture check), where the walk alone is exact) */
#if defined(HALO_DC_HIDDEN_SKY_RAYS) || defined(HALO_DC_SKY_COUNT)
#define DC_HIDDEN_SKY_RAYS() 1
#elif defined(HALO_DC_HIDDEN_SKY_AB)
#define DC_HIDDEN_SKY_RAYS() DC_AB3(DC_AB3_HIDDEN_SKY_RAYS)
#else
#define DC_HIDDEN_SKY_RAYS() 0
#endif

#ifdef DC_HIDDEN_SKY_BUILT
/* FALSE when no pixel of the view can show the sky (see above); TRUE otherwise, and whenever the test is not the
whole story (no camera cluster, a mirror, the pvs debug, clusters past render's room, a face it cannot read) */
boolean dc_visibility_sky_seen(void);
boolean dc_visibility_sky_hidden_by_rays(void);
#endif
#ifdef HALO_DC_SKY_COUNT
void dc_sky_count_view(unsigned long long sky_ticks);
#endif

#ifdef DC_VISIBILITY_KERNEL_BUILT

/* the walk of structure_visibility_find_clusters from the camera's cluster
(render.cluster_index != NONE), into render's visible clusters and rendered
clusters (their indices and clip bounds; not their frustums, which the C
makes after either walk). FALSE when the view needs the C's walk (a mirror's
camera, the debug portals, the AI's debug highlight, more clusters than
render holds): render's clusters are then as the walk began */
boolean dc_visibility_walk(void);

/* a cluster's frustum readied for its subclusters' boxes: its world bounds,
and each side plane's corner nearest along its normal, as
render_frustum_cube_visible picks it */
struct dc_visibility_cube
{
	real_rectangle3d world_bounds;
	struct
	{
		real_plane3d plane;
		unsigned char x, y, z, pad; /* (indices into a real_rectangle3d's n) */
	} planes[4];
};

void dc_visibility_cube_prepare(struct render_frustum const *frustum, struct dc_visibility_cube *cube);

/* render_frustum_cube_visible(frustum, bounds, FALSE) != 0 for the frustum
prepared: the same tests, with the same products and sums, in which only the
nearest corner decides (the farthest only chooses 1 or 2) */
static inline boolean dc_visibility_cube_visible(struct dc_visibility_cube const *cube, real_rectangle3d const *bounds)
{
	short index;

	if (cube->world_bounds.x1 < bounds->x0 || cube->world_bounds.y1 < bounds->y0 ||
		cube->world_bounds.z1 < bounds->z0 || cube->world_bounds.x0 > bounds->x1 ||
		cube->world_bounds.y0 > bounds->y1 || cube->world_bounds.z0 > bounds->z1)
		return FALSE;
	for (index = 0; index < 4; index++)
	{
		real_plane3d const *plane = &cube->planes[index].plane;

		if (bounds->n[cube->planes[index].x] * plane->n.i + bounds->n[cube->planes[index].y] * plane->n.j +
			bounds->n[cube->planes[index].z] * plane->n.k - plane->d > 0.0f)
			return FALSE;
	}
	return TRUE;
}

#ifdef HALO_DC_VISIBILITY_CHECK
/* the self-check: today's walk (or subclusters) ran first and is kept by
save; the kernel's then ran, and compare reports what differs */
void dc_visibility_check_save_walk(void);
void dc_visibility_check_compare_walk(boolean kernel_walked);
void dc_visibility_check_save_surfaces(void);
void dc_visibility_check_compare_surfaces(void);
#endif

#endif

#endif
