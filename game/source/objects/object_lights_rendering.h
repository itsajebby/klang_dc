/*
OBJECT_LIGHTS_RENDERING.H

Narrow cross-translation-unit rendering interface owned by OBJECT_LIGHTS.C.
*/

#ifndef __OBJECT_LIGHTS_RENDERING_H
#define __OBJECT_LIGHTS_RENDERING_H
#pragma once

/* ---------- headers */

#include "cseries/cseries.h"

/* ---------- structures */

union real_point3d;
struct render_lighting;

/* ---------- prototypes/OBJECT_LIGHTS.C */

void lights_preprocess_scene(
	void);
void lights_render_diffuse(
	void);
void lights_render_specular(
	void);
boolean lights_distant_lighting_at_point(
	long flags,
	union real_point3d const *position,
	struct render_lighting *lighting);
void lights_prepare_for_object_static(
	long object_index,
	struct render_lighting *lighting);
#if defined(HALO_DC_STATIC_LIGHT_KEEP) || defined(HALO_DC_PROBE_SW1)
/* port: SW2 (--static-light-keep): the texture loads a lights_prepare_for_object_static call made, in order, as pairs (lightmap,
diffuse), so that a kept answer makes the same calls (the point memo does the same for one point). fail: a load that
failed or more than the log holds: the answer is not kept */
struct bitmap_data;
enum { LIGHT_LOAD_LOG_BITMAPS = 12 };
struct light_load_log
{
	long count;
	boolean failed;
	struct bitmap_data *bitmaps[LIGHT_LOAD_LOG_BITMAPS];
};
extern struct light_load_log *light_load_log_target; /* (NULL: not logging) */
/* the loads again, in order: FALSE where one fails (the caller walks) */
boolean light_load_log_replay(
	struct light_load_log const *log);
#endif

/* ---------- globals */

extern boolean object_light_interpolate;
extern real object_light_ambient_base;
extern real object_light_ambient_scale;
extern real object_light_secondary_scale;

#endif /* __OBJECT_LIGHTS_RENDERING_H */
