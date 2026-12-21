/*
MODELS.H

header included in hcex build.
*/

#ifndef __MODELS_H
#define __MODELS_H
#pragma once

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct model;
struct model_geometry_part;
struct object_marker;
struct real_matrix4x3;
struct real_orientation;
struct render_lighting;
struct render_model_effect;
union real_point3d;
union real_rgb_color;
union real_vector3d;

/* ---------- prototypes/MODELS.C */

/* port: apply native transparent part links once per loaded model. */
void models_fix_transparent_part_links(void);

#if defined(HALO_DC_SCENERY_CULL) || defined(HALO_DC_SCENERY_CULL_AB) || defined(HALO_DC_SCENERY_CULL_LIST)
long model_see_through_census(
	long model_index,
	long *opaque_triangles,
	long *see_through_triangles);
#endif

void model_interpolate_node_orientations(
	struct model const *model,
	struct real_orientation *original_node_orientations,
	struct real_orientation *target_node_orientations,
	short frame_index,
	short frame_count);
void model_get_node_orientations(
	struct model const *model,
	struct real_orientation *node_orientations);
void model_get_node_matrices(
	struct model const *model,
	struct real_matrix4x3 *node_matrices,
	union real_point3d const *origin,
	union real_vector3d const *forward,
	union real_vector3d const *up);
void model_node_matrices_from_orientations(
	struct model const *model,
	struct real_matrix4x3 *node_matrices,
	struct real_orientation const *node_orientations,
	union real_point3d const *origin,
	union real_vector3d const *forward,
	union real_vector3d const *up);
/* port: the kept marker lookups forgotten (--marker-memo: a map loaded or let go) */
void model_marker_memo_flush(
	void);
short model_find_marker(
	long model_index,
	char const *name);
struct real_matrix4x3 *model_get_default_inverse_matrix(
	struct model *model,
	short node_index);
short model_find_node(
	long model_index,
	char const *name);
short model_get_marker_by_name(
	long model_index,
	char const *name,
	byte const *region_permutations,
	short const *node_remapping_table,
	short node_count,
	struct real_matrix4x3 const *node_matrices,
	boolean mirrored_flag,
	struct object_marker *markers,
	short maximum_marker_count);
void model_build_tangent_matrices(
	struct model *model);
/* port: (lever S, N67: render_objects.c's static scenery) the relative node matrices of the next render_model call, made
once for the object and kept (NULL: made here, as the game does); the caller sets it before the call and clears it after */
void render_model_use_relative_matrices(struct real_matrix4x3 const *relative_node_matrices);
void render_model(
	long model_index,
	real level_of_detail_pixels,
	struct real_matrix4x3 const *node_matrices,
	char const *region_permutation_indices,
	union real_rgb_color const *change_colors,
	real const *function_values,
	struct render_lighting const *lighting,
	union real_point3d const *centroid,
	real radius,
	struct render_model_effect const *model_effect,
	long unique_identifier,
	short forced_shader_permutation_index,
	unsigned long flags);
boolean model_data_report_once(
	void const *data);
#if defined(HALO_DC_LEAN_SMALL) || defined(HALO_DC_LEAN_SMALL_AB) || defined(HALO_DC_LEAN_SMALL_CHECK) || \
	defined(HALO_DC_LEAN_SMALL_PARITY)
/* port: (phase S, build.py --lean-small) render_model's draw of a plain object's model by the native path's short
call (models.c); FALSE: not taken, nothing drawn */
boolean render_model_lean(
	long model_index,
	real level_of_detail_pixels,
	struct real_matrix4x3 const *node_matrices,
	char const *region_permutation_indices,
	union real_rgb_color const *change_colors,
	real const *function_values,
	struct render_lighting const *lighting,
	union real_point3d const *centroid,
	real radius,
	long unique_identifier,
	short forced_shader_permutation_index,
	unsigned long flags);
/* port: (phase G2B's U, build.py --lean-units) the same with render_object_list's effect (NULL: none): of type none,
its modifier shader none or at rest (the caller's tests); for a unit, a vehicle and what they carry */
boolean render_model_lean_effect(
	long model_index,
	real level_of_detail_pixels,
	struct real_matrix4x3 const *node_matrices,
	char const *region_permutation_indices,
	union real_rgb_color const *change_colors,
	real const *function_values,
	struct render_lighting const *lighting,
	union real_point3d const *centroid,
	real radius,
	struct render_model_effect const *model_effect,
	long unique_identifier,
	short forced_shader_permutation_index,
	unsigned long flags);
#if defined(HALO_DC_STATIC_MERGE) || defined(HALO_DC_STATIC_MERGE_PARITY) || defined(HALO_DC_STATIC_MERGE_AB)
/* port: (phase SB, build.py --static-merge) a view's resting scenery of one node drawn together, each model's geometry
chosen as render_model_lean chooses it; a member drawn (or under its least detail) is marked drawn, the rest are the
caller's to draw */
struct render_model_static_member
{
	long model_index;
	real level_of_detail_pixels;
	struct real_matrix4x3 const *relative_node_matrices; /* (its one node's, render_model_lean's relative) */
	char const *region_permutation_indices;
	union real_rgb_color const *change_colors;
	struct render_lighting const *lighting;
	union real_point3d const *centroid;
	real radius;
	long unique_identifier;
	short forced_shader_permutation_index;
	unsigned long flags;
	boolean drawn;
	/* port: (phase LDB's LD3, render_objects.c) an inert light fixture: its transparent parts' groups submitted after
	the merged draw, as render_model_lean submits them, from its function values; a double (LD4) its partner's
	unique identifier, its own opaque parts left to the partner's draw */
	boolean fixture;
	real const *function_values;
	long double_of;
};
void render_model_static(
	struct render_model_static_member *members,
	short count);
#endif
#endif
#if defined(HALO_DC_SMALL_PICKUPS) || defined(HALO_DC_SMALL_PICKUPS_AB)
/* port: (phase FO3, build.py --small-pickups) a model's colour for a pickup's square (models.c); FALSE: none */
boolean render_model_mean_color(
	long model_index,
	real color[6]);
#endif

/* ---------- globals */

/* ---------- public code */

#endif // __MODELS_H
