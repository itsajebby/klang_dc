/*
WIND.H
*/

#ifndef __WIND_H
#define __WIND_H
#pragma once

/* ---------- headers */

#include "cseries/cseries.h"
#include "math/real_math.h"

/* ---------- structures */

/* ---------- prototypes/WIND.C */

void wind_dispose_from_old_map(
	void);
void wind_initialize_for_new_map(
	void);
void wind_update(
	void);
void scenario_get_wind(
	struct location const *location,
	real_point3d const *position,
	real_vector3d *wind_vector,
	long flags);
void scenario_get_water_current(
	struct location const *location,
	real_point3d const *position,
	real_vector3d *wind_vector,
	long flags);

/* port: (build.py --flag-update-kernel, phase FL) what
scenario_get_current_from_weather_palette computes the same at every point
of a weather palette entry and flags, made once for a cloth; a point's
current is then (base + the variance at its position, by key) times damp,
in the game's order (flags.c, flag_update_kernel) */
struct wind_current_prepared
{
	boolean varies;            /* FALSE: the current is base (0: no entry, or no wind) */
	boolean damped;
	real_vector3d base;        /* the state's velocity times 1 - the weight */
	real key[3];               /* an axis's scale times the time times the rate */
	real magnitude;            /* the weight times the state's velocity, a third */
	real damp;                 /* 1 - the damping */
	real_vector3d const (*variance)[64];
};

void scenario_current_from_weather_palette_prepare(
	long flags,
	short weather_palette_index,
	struct wind_current_prepared *prepared);

/* ---------- globals */

#endif // __WIND_H
