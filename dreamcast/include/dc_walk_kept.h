/*
DC_WALK_KEPT.H

N93 (an internal note; build.py --walk-kept, on by default
since 2026-11-10, the project plan D87): a view's front walk of a structure meshlet wholly inside the
view kept, and copied while its verdicts cannot change.

For such a meshlet (in front of the near plane, no vertex past an edge of
the view) the walk's verdict for each triangle is its mask bit and which
side of its plane the eye is on; and, for a triangle facing away, whether
it is under CULL_AREA on the screen (a sliver of a hundredth of a pixel,
drawn). So the runs are kept, by view and meshlet, with:
- the eye that made them (render.camera.position: the view matrix's
  centre, within 1e-4 wu);
- the meshlet's mask words;
- each axis's room: the least, over the meshlet's shown triangles, of
  |N.(e - a)| / |N_axis| (N the triangle's normal, a a corner).
A later walk of the same meshlet in the same view is a copy of the kept
runs while the meshlet is still wholly inside the view, its mask words are
the same, and the eye has moved by d since with
  |dx| / room_x + |dy| / room_y + |dz| / room_z < DC_WALK_KEPT_LIMIT,
which keeps the eye on its side of every shown triangle's plane
(|N.d| <= sum |N_axis| |d_axis| < |N.(e - a)|). What can differ from a
walk: a back-facing triangle crossing CULL_AREA as the eye moves (N93's
count: in the fight, 0.3% of the triangles of kept walks, every one under
0.04 square pixels). --walk-kept-check walks again and compares.

Plain C types only, as dc_floor_kernel.h.
*/

#ifndef __HALO_DC_WALK_KEPT_H
#define __HALO_DC_WALK_KEPT_H

#include <stdint.h>

#include "dc_floor_kernel.h"

/* (the room's share used: the rest a margin for rounding) */
#define DC_WALK_KEPT_LIMIT 0.98f

struct dc_walk_kept_slot;

/* the kept walk of (view, meshlet), if its runs stand for this eye and
this mask (NULL: every triangle shown; words: (triangle_count + 31) / 32);
NULL: walk it */
const struct dc_walk_kept_slot *dc_walk_kept_find(unsigned long view, const void *meshlet, const float eye[3],
	const uint32_t *mask, unsigned long triangle_count);
/* the kept runs into runs (bytes: the meshlet's walk bytes); how many */
unsigned long dc_walk_kept_copy(const struct dc_walk_kept_slot *slot, const uint8_t *bytes, struct dc_fk_run *runs);
/* a front walk of a meshlet wholly inside the view, just made, kept: its
runs (into bytes), its mask and the room from its shown triangles, their
corners the staging records' GEOM positions (int16, origin + q * step). A
slot whose last keep was never copied waits before keeping again, longer
each time (an eye moving faster than its rooms) */
void dc_walk_kept_store(unsigned long view, const void *meshlet, const float eye[3], const uint32_t *mask,
	unsigned long triangle_count, const struct dc_fk_run *runs, unsigned long run_count, const uint8_t *bytes,
	unsigned long index_count, const struct dc_fk_stage *staging, unsigned long positions, const float origin[3],
	float step);
/* (the check's) the eye the slot's walk was made at */
const float *dc_walk_kept_eye(const struct dc_walk_kept_slot *slot);
/* (phase KS, --walk-kept-big-ab) the size of tables in use: 0 N93's, 1 twice the sets and the ring; each size keeps its
own */
void dc_walk_kept_select(unsigned big);
/* everything forgotten (a map's blocks closed) */
void dc_walk_kept_forget(void);

/* (the counts: copies, keeps, waits, refusals, the words kept) */
extern unsigned long dc_walk_kept_counts[5];
#ifdef HALO_DC_PROBE_WALK_KEPT_BANDS
/* (phase KS's probe: the asking meshlet's band, set by the driver) */
extern unsigned dc_walk_kept_probe_band;
#endif

#endif
