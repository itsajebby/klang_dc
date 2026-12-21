/*
DC_HV.H

Phase HV2 (an internal note; an internal note sections 2, 3 and 5; build.py
--hv): the map's visibility sets, baked per cell by the converter (FORMAT.md, "HVIS"), read at load; a view's eye found in
a cell, and the cell's set (a bit a structure meshlet, set = may be drawn, clear = hidden from every eye of the cell)
handed to the structure driver.

Plain C types only.
*/

#ifndef __HALO_DC_HV_H
#define __HALO_DC_HV_H

#include <stdint.h>

/* (the views kept: the local players') */
#define DC_HV_VIEWS 4

/* the map's HVIS section (malloc'd by dc_dcmap.c, taken over here: freed at dc_hv_close), or NULL, 0: none. Prints
"halo: hv: N cells, M sets, K bytes"; a section this cannot read is left (HV is off for the map) with a line saying why */
void dc_hv_open(void *section, uint32_t size);
void dc_hv_close(void);
/* the map has sets, and their meshlet numbering is confirmed against the BSP's (dc_hv_blocks_total) */
int dc_hv_loaded(void);
/* the bits a set has: the section's meshlet count */
unsigned long dc_hv_meshlets(void);
/* the structure's meshlets as the game numbers them: if total is not the section's, HV is off for the map (told) */
void dc_hv_blocks_total(unsigned long total, unsigned long blocks);

/* the set of the view's eye, a bit a meshlet (bit n & 7 of byte n >> 3), or NULL: the view's eye is in no baked box (or its
section, block or cell is not whole): draw as without. Good until the next call for the view. */
const uint8_t *dc_hv_view(long view, const float eye[3]);

/* (phase HPB, build.py --hv-pieces) the map's HVPS section, HV's sets a bit a G1 piece (FORMAT.md, "HVPS"; taken over here, in
the map's arena: dc_map_free'd at dc_hv_close), or NULL, 0: none. It is used beside HVIS's sets, never alone: confirmed with
them at dc_hv_blocks_total, its meshlets HVIS's */
void dc_hv_pieces_open(void *section, uint32_t size);
/* the view's piece set (a bit a piece, as the meshlets' set's bits: 1 = may be drawn), or NULL: draw as without. Good until the
next call for the view */
const uint8_t *dc_hv_pieces_view(long view, const float eye[3]);
/* each meshlet's first piece bit (HVIS's numbering; one past the last meshlet's too), or NULL: no piece section confirmed */
const uint16_t *dc_hv_piece_firsts(void);
/* (the counts, HALO_DC_HV_COUNTS) meshlets whose pieces a piece set cleared some of, and the pieces it cleared */
extern unsigned long dc_hv_piece_counts[2];

/* (phase HV4's C1, build.py --hv-clusters) the clusters the view's set hides from its cell, a bit each (1 = blocked: the walk does
not enter it; the walk's own vectors' bit order), or NULL: no set, or a section with no cluster bits (the walk as today).
The camera's own cluster is the walk's start and is never blocked by it. Good until the next call for the view. */
const uint32_t *dc_hv_clusters_blocked(long view, const float eye[3]);
/* (phase HV4's VW, build.py --hv-open-walk) the view's cell is one the bake marked walk-free: the portal walk is left out, the
cell's clusters (with the pvs's) rendered each with the whole view's rectangle and frustum. 0: walk as today */
int dc_hv_open_walk(long view, const float eye[3]);

/* (phase HV4's C3a, build.py --hv-decals) a decal's meshlets noted at its birth (centre, radius), and whether this view's set hides it
(every meshlet it lies on has its bit clear; a decal with none noted is never hidden). Both in dc_xbox_native.c, which numbers the
meshlets. The counts: noted, hidden draws, always drawn. */
void dc_hv_decal_born(long index, const float center[3], float radius);
/* (phase DH's HVD (b), build.py --hv-decal-queue) the queued births made at the frame's start (at most 2), and the queue emptied
(a map's start, the decal cache flushed) */
void dc_hv_decals_idle(void);
void dc_hv_decals_reset(void);
int dc_hv_decal_hidden(long index);
extern unsigned long dc_hv_decal_counts[3];
/* (phase DCL, build.py --decals-native) the same test once a pass: the set this view's eye is in, or NULL when no decal can be
hidden (HV or --hv-decals off, no set for the eye), and the decal's noted meshlets (a record by the decal's index, 4 at the most;
count 0: always drawn). A decal is hidden when every one of its meshlets has its bit clear in the bits: dc_hv_decal_hidden's. */
struct dc_hv_decal_meshlets
{
	uint16_t meshlet[4];
	uint8_t count;
};
extern struct dc_hv_decal_meshlets dc_hv_decals[];
const uint8_t *dc_hv_decal_view(void);

/* (the counts) meshlets dropped and their vertices, set by the driver; the line is told every 60 frames under
HALO_DC_HV_COUNTS */
extern unsigned long dc_hv_dropped[2];
/* (phase HV4's counts) views whose clusters were found, and the clusters rendered in them: set by structure_visibility.c */
extern unsigned long dc_hv_clusters_seen[2];

/* (phase HV3's check build, HALO_DC_HV_CHECK) non-zero on the frame the test tour names: each meshlet the check draws is told */
extern int dc_hv_check_print;

#endif
