/*
RASTERIZER_XBOX_DRAW_PRIMITIVES.H
*/

#ifndef __RASTERIZER_XBOX_DRAW_PRIMITIVES_H
#define __RASTERIZER_XBOX_DRAW_PRIMITIVES_H
#pragma once

/* ---------- headers */

#include "cseries.h"

/* ---------- structures */

struct triangle_buffer;
struct vertex_buffer;

/* ---------- prototypes/RASTERIZER_XBOX_DRAW_PRIMITIVES.C */

boolean rasterizer_dynamic_geometry_initialize(
	void);
void rasterizer_dynamic_geometry_begin(
	void);
void rasterizer_dynamic_geometry_end(
	void);
void rasterizer_dynamic_geometry_dispose(
	void);
long _rasterizer_dynamic_triangles_new(
	long count);
short *_rasterizer_dynamic_triangles_lock(
	long dynamic_triangle_buffer_index);
void _rasterizer_dynamic_triangles_unlock(
	long dynamic_triangle_buffer_index);
void _rasterizer_dynamic_triangles_delete(
	long dynamic_triangle_buffer_index);
#ifdef HALO_DREAMCAST
/* port: the buffer's triangles written by fill when a draw reads a range of
them, or a lock all of them (rasterizer_xbox_draw_primitives.c) */
void rasterizer_dynamic_triangles_fill_later(
	long dynamic_triangle_buffer_index,
	void (*fill)(short *triangles, long first_triangle_index, long triangle_count));
/* port: (N67's T0, build.py --transparent-empty) a range of a buffer's
triangles, written first where a fill writes them later, read before the
draw's set-up, and its first triangle's place in the index buffer the draw
reads: NULL where the buffer has no such range */
short const *rasterizer_dynamic_triangles_range(
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	long *index_buffer_triangle);
#endif
long _rasterizer_dynamic_vertices_new(
	short type,
	long count);
short _rasterizer_dynamic_vertices_get_type(
	long dynamic_vertex_buffer_index);
void *_rasterizer_dynamic_vertices_lock(
	long dynamic_vertex_buffer_index);
void _rasterizer_dynamic_vertices_unlock(
	long dynamic_vertex_buffer_index);
void _rasterizer_dynamic_vertices_delete(
	long dynamic_vertex_buffer_index);
void rasterizer_draw_dynamic_vertices(
	long first_primitive_index,
	long primitive_count,
	long dynamic_vertex_buffer_index,
	short vertices_per_primitive);
void rasterizer_draw_dynamic_triangles_dynamic_vertices(
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	long dynamic_vertex_buffer_index);
void rasterizer_draw_dynamic_triangles_static_vertices(
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
#ifdef HALO_DREAMCAST
/* port: (phase GP, build.py --glass-pane-whole) a structure glass pane's draw straight to its native draw */
boolean rasterizer_draw_dynamic_triangles_native(
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
/* port: (phase GT's A1, build.py --glass-flat) a structure glass pane as one flat colour, its shader's: TRUE drawn, FALSE not
(the caller goes the long way) */
boolean rasterizer_draw_dynamic_triangles_flat(
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer,
	void const *shader);
#endif
void rasterizer_draw_dynamic_triangles_static_vertices2(
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer0,
	struct vertex_buffer const *vertex_buffer1);
void rasterizer_draw_static_triangles_dynamic_vertices(
	struct triangle_buffer const *triangle_buffer,
	long first_triangle_index,
	long triangle_count,
	long dynamic_vertex_buffer_index);
void rasterizer_draw_static_triangles_static_vertices(
	struct triangle_buffer const *triangle_buffer,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer);
void rasterizer_draw(
	struct triangle_buffer const *triangle_buffer,
	long dynamic_triangle_buffer_index,
	long first_triangle_index,
	long triangle_count,
	struct vertex_buffer const *vertex_buffer,
	long dynamic_vertex_buffer_index);

#endif // __RASTERIZER_XBOX_DRAW_PRIMITIVES_H
