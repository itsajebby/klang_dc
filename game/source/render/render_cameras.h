/*
RENDER_CAMERAS.H

header included in hcex build.
*/

#ifndef __RENDER_CAMERAS_H
#define __RENDER_CAMERAS_H
#pragma once

/* ---------- headers */

#include "math/real_math.h"
#include "math/integer_math.h"

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct render_screen_flash
{
	short type;
	real intensity;
	real_argb_color color;
};

struct render_screen_effect
{
	short type;
	real intensity;
};

struct render_camera
{
	real_point3d position;
	real_vector3d forward;
	real_vector3d up;
	boolean mirrored;
	real vertical_field_of_view;
	rectangle2d viewport_bounds;
	rectangle2d window_bounds;
	real z_near;
	real z_far;
	real_plane3d mirror_plane;
};

struct render_window
{
	short local_player_index;
	boolean console_window;
	struct render_camera render_camera;
	struct render_camera rasterizer_camera;
};

struct render_frustum
{
	real_rectangle2d frustum_bounds;
	real_matrix4x3 world_to_view;
	real_matrix4x3 view_to_world;
	real_plane3d world_planes[6];
	real z_near;
	real z_far;
	real_point3d world_vertices[5];
	real_point3d world_midpoint;
	real_rectangle3d world_bounds;
	boolean projection_valid;
	real projection_matrix[4][4];
	real_vector2d projection_world_to_screen;
};

struct render_fog
{
	word fog_definition_flags;
	word runtime_flags;
	real_rgb_color atmospheric_color;
	real atmospheric_maximum_density;
	real atmospheric_minimum_distance;
	real atmospheric_maximum_distance;
	short planar_mode;
	real_plane3d plane;
	real_rgb_color planar_color;
	real planar_maximum_density;
	real planar_maximum_distance;
	real planar_maximum_depth;
	const struct fog_screen *screen;
	real screen_external_intensity;
};

/* ---------- prototypes/RENDER_CAMERAS.C */

void render_camera_build_frustum(
	const struct render_camera *camera,
	const real_rectangle2d *frustum_bounds,
	struct render_frustum *frustum,
	boolean build_projection);
#if defined(HALO_DC_FRUSTUM_CAMERA_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
/* port: a frustum's camera part, made once a view (build.py
--frustum-camera-once, small-wins step 20, 19a): what render_camera_build_frustum
makes from the camera alone, kept for the view's cluster frustums */
struct render_frustum_camera_part
{
	real field_of_view_tangent;
	real_matrix4x3 view_to_world;
	real_matrix4x3 world_to_view;
	real_plane3d near_plane;
	real_plane3d far_plane;
	real_plane3d projection_plane;
};

void render_camera_build_frustum_camera_part(
	const struct render_camera *camera,
	struct render_frustum_camera_part *part);
#if defined(HALO_DC_FRUSTUM_KERNEL) || defined(HALO_DC_FRUSTUM_KERNEL_AB) || defined(HALO_DC_FRUSTUM_KERNEL_CHECK)
/* port: (phase CF, build.py --frustum-kernel) the same frustum by the SH-4's vector unit, its side planes pushed outward
and its bounds grown (render_cameras.c); and (--frustum-kernel-check) its twin made beside today's and compared */
void render_camera_build_frustum_from_part_kernel(const struct render_camera *camera,
	const struct render_frustum_camera_part *part, const real_rectangle2d *frustum_bounds, struct render_frustum *frustum);
void render_camera_frustum_kernel_check(const struct render_camera *camera, const struct render_frustum_camera_part *part,
	const real_rectangle2d *frustum_bounds, struct render_frustum const *exact);
#endif
void render_camera_build_frustum_from_part(
	const struct render_camera *camera,
	const struct render_frustum_camera_part *part,
	const real_rectangle2d *frustum_bounds,
	struct render_frustum *frustum);
#endif
real render_camera_get_adjusted_field_of_view_tangent(
	real field_of_view);
void render_camera_hack_frustum_z(
	struct render_frustum *frustum,
	real z_near,
	real z_far);
void render_camera_debug_frustum(
	struct render_camera const *camera,
	struct render_frustum const *frustum);

/* ---------- globals */

/* ---------- public code */

#endif // __RENDER_CAMERAS_H
