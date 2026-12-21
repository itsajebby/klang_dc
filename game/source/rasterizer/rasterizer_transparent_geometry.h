/*
RASTERIZER_TRANSPARENT_GEOMETRY.H

Narrow cross-translation-unit interface owned by RASTERIZER_TRANSPARENT_GEOMETRY.C.
*/

#ifndef __RASTERIZER_TRANSPARENT_GEOMETRY_H
#define __RASTERIZER_TRANSPARENT_GEOMETRY_H
#pragma once

#include "cseries.h"

struct transparent_geometry_group;

/* port: static enclosure recognition, used when model tags load. */
struct shader;
struct vertex_buffer;
struct triangle_buffer;
boolean rasterizer_transparent_geometry_is_enclosure(
	struct shader const *glass, struct vertex_buffer const *outer,
	struct triangle_buffer const *triangles,
	struct shader const *energy, struct vertex_buffer const *inner);

void rasterizer_transparent_geometry_groups_begin(
	void);
void rasterizer_transparent_geometry_groups_end(
	void);
void rasterizer_transparent_geometry_group_draw(
	struct transparent_geometry_group *group,
	boolean dirty);
void rasterizer_transparent_geometry_group_draw__internal(
	struct transparent_geometry_group const *group,
	boolean has_lightmap);

#if defined(HALO_DC_TRANSPARENT_BATCH) || defined(HALO_DC_TRANSPARENT_BATCH_AB) || defined(HALO_DC_UNLIT_RUNS) || \
	defined(HALO_DC_UNLIT_RUNS_AB) || defined(HALO_DC_UNLIT_RUNS_CHECK)
#define DC_TRANSPARENT_BATCH_BUILT 1
/* port: (build.py --transparent-batch: N67's lever T) the structure's
transparent groups whose order does not matter (an additive blend, no
other state of their own: rasterizer_xbox_transparent_geometry.c) drawn,
within each run of such groups in the sorted order, a shader at a time: the
first group's set-up, then each one's triangles
(rasterizer_transparent_geometry_draw) */
#define TRANSPARENT_BATCH_MOST 64
extern struct transparent_geometry_group const *rasterizer_transparent_batch[TRANSPARENT_BATCH_MOST];
extern long rasterizer_transparent_batch_count;
boolean rasterizer_transparent_geometry_batch_free(struct transparent_geometry_group const *group);
boolean rasterizer_transparent_geometry_batch_same(struct transparent_geometry_group const *a,
	struct transparent_geometry_group const *b);
/* port: (build.py --unlit-runs: phase DUDP's DU) a dynamic unlit draw (a
sprite group, a contrail, a lightning bolt: an effect shader on dynamic
vertices, nothing of an object's) that may share the set-up of the one
before it in the sorted order (_same: the same shader, bitmap, flags and
primitive); _free: one whose place among an order-free run does not change
its pixels (its blend adds, as the structure's batch_free groups' does) */
boolean rasterizer_transparent_geometry_unlit_run(struct transparent_geometry_group const *group);
boolean rasterizer_transparent_geometry_unlit_same(struct transparent_geometry_group const *a,
	struct transparent_geometry_group const *b);
boolean rasterizer_transparent_geometry_unlit_free(struct transparent_geometry_group const *group);
#endif

#if defined(HALO_DC_TRANSPARENT_EMPTY) || defined(HALO_DC_TRANSPARENT_EMPTY_AB) || defined(HALO_DC_TRANSPARENT_EMPTY_CHECK)
/* port: (build.py --transparent-empty: N67's T0) a structure group whose
triangles would send nothing, found before its set-up and left out
(rasterizer_xbox_transparent_geometry.c) */
boolean rasterizer_transparent_geometry_group_empty(struct transparent_geometry_group const *group);
#endif

/* port: refine centroid sorting using planar BSP glass and model bounds. */
void rasterizer_transparent_geometry_order_models(short *order, long count);

#endif /* __RASTERIZER_TRANSPARENT_GEOMETRY_H */
