/*
DC_AI_INLINE_COPIES.C

actor_combat.c renames four real_math.h inlines before it includes cseries.h
(#define real_random_range actor_combat_real_random_range_inline, ...), so
the unit carries its own copies, as the Xbox's compiler gave it. Here the
AI's units force-include ai_debug.h (game/source/ai), which has
included real_math.h already, so the renamed copies are never defined and
the first actor to fight stops in halo_dc_stub (gen_stubs.py). These are
those copies: the shared functions under the names actor_combat.c calls.

Multiplayer has no actors; the campaign's b30 slice found it.
*/

/* (real_math.h: real is float, the points and vectors three of them) */
typedef struct { float x, y, z; } dc_point3d;

float real_random_range(float lower_bound, float upper_bound);
float distance_squared3d(const dc_point3d *a, const dc_point3d *b);
float magnitude_squared3d(const dc_point3d *v);
dc_point3d *vector_from_points3d(const dc_point3d *a, const dc_point3d *b, dc_point3d *result);

float actor_combat_real_random_range_inline(float lower_bound, float upper_bound)
{
	return real_random_range(lower_bound, upper_bound);
}

float actor_combat_distance_squared3d_inline(const dc_point3d *a, const dc_point3d *b)
{
	return distance_squared3d(a, b);
}

float actor_combat_magnitude_squared3d_inline(const dc_point3d *v)
{
	return magnitude_squared3d(v);
}

dc_point3d *actor_combat_vector_from_points3d_inline(const dc_point3d *a, const dc_point3d *b, dc_point3d *result)
{
	return vector_from_points3d(a, b, result);
}
