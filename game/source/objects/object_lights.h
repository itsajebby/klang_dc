/*
OBJECT_LIGHTS.H

header included in hcex build.
*/

#ifndef __OBJECT_LIGHTS_H
#define __OBJECT_LIGHTS_H
#pragma once

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct render_lighting;

/* ---------- prototypes/OBJECT_LIGHTS.C */

void lights_initialize(void);
void lights_dispose(void);
void lights_initialize_for_new_map(void);
void lights_dispose_from_old_map(void);
/* port: the lights made again, empty, if their array is out of order (object_lights.c) */
boolean lights_port_recover(void);
boolean lights_enable(boolean enable);
long light_new(long definition_index, long object_index, short object_attachment_index, short object_function_index, short object_change_color_index);
/* port: the held weapons' flares (object_lights.c): a weapon taken or dropped */
void light_held_weapon_flares_update(long object_index);
long light_new_unattached(
	long definition_index,
	long object_index,
	short object_node_index,
	real_point3d const *position,
	real_vector3d const *direction,
	real scale);
void light_delete(long light_index);
void lights_queue_lens_flare(
	long lens_flare_definition_index,
	real_point3d const *position,
	real_vector3d const *direction,
	real_vector3d const *up,
	real_rgb_color const *color,
	real scale);
void light_particle(
	real_point3d const *position,
	real_rgb_color *light,
	real_rgb_color *diffuse,
	boolean block);

real object_get_self_illumination(long object_index);
void lights_illumination_at_point(union real_point3d const *point, struct location const *location, union real_rgb_color *color);

void light_disconnect_from_map(long light_index);
void light_reconnect_to_map(long light_index);
#if defined(HALO_DC_TICK_WORK) || defined(HALO_DC_TICK_WORK_AB)
/* port: (phase N5) a connected light's disconnect and reconnect in one, its
references kept when its sphere and cluster are the same (object_lights.c) */
void light_refresh_connection(long light_index);
#endif
void lights_disconnect_from_structure_bsp(
	void);
void lights_reconnect_to_structure_bsp(
	void);
#if defined(HALO_DC_STATIC_LIGHT_MEMO) || defined(HALO_DC_STATIC_LIGHT_MEMO_AB)
/* port: (N88 L1) the static light memo forgotten: a new map, or its bsp */
void lights_static_memo_flush(void);
#endif
void lights_prepare_for_object_dynamic(
	long object_index,
	struct render_lighting *lighting);
/* port: (phase ML) the same with the point lights found whatever the view count (the first person's); and whether
the point lights are left off models now */
void lights_prepare_for_object_dynamic_lit(
	long object_index,
	struct render_lighting *lighting);
boolean lights_model_lights_out(
	void);

/* ---------- globals */

/* ---------- public code */

#endif // __OBJECT_LIGHTS_H
