/*
RENDER_PARTICLES.C

symbols in this file:
0017BD20 00b0:
	_local_player_is_first_person (0000)
0017BDD0 0030:
	_compare_rendered_particles (0000)
0017BE00 0490:
	_render_particles (0000)
0030E180 05f8:
	_render_particles_section (0000)
*/

/* ---------- headers */

#include <stdlib.h>
#if defined(HALO_DC_PARTICLE_THIN) || defined(HALO_DC_PROBE_SW1)
#include "dc_bench.h" /* (DC_SW1) */
/* port: (phase CB, N164's CB-E; the user, 2026-12-06 "Yes on particles"; cut tier 2; the project plan's particles row) at 3 and 4 views every other
particle (by its index, which a particle keeps for its life: no random stream, no flicker) is not drawn and the kept ones are drawn at
1.41 times their radius, the area the pair covered. Rendering only: a particle's update and life are as before (the D226 impact smoke's
rule); 1 and 2 views unchanged. The kept ones' sprite is bigger by the pair's area, so the look is the thinning's, not a hole */
#define PARTICLE_THIN_ON (DC_SW1(DC_SW1_PARTICLE_THIN) && local_player_count() >= DC_N171_VIEWS(DC_N171_PT, 3))
#define PARTICLE_THIN_RADIUS 1.41421356f
#endif
#if defined(DC_PARTICLE_QUARTER_BUILT) && (defined(HALO_DC_PARTICLE_THIN) || defined(HALO_DC_PROBE_SW1))
/* port: (phase GT's C, build.py --particle-quarter; the user, 2026-12-10: smoke, dust, tracers and impact sparks thinned, "the muzzle
flash should stay"; cut tier 2) at 3 and 4 views a particle not of a weapon's effect (effects.c's PARTICLE_DC_WEAPON_BIT: its effect's
object a weapon, or the first person's) is drawn 1 in 4 (by its index) at twice its radius, the four's area; a weapon's at D276's 1 in
2 at 1.41. Rendering only */
#define PARTICLE_QUARTER_ON (DC_PARTICLE_QUARTER && local_player_count() >= 3)
#define PARTICLE_QUARTER(particle) (!TEST_FLAG((particle)->flags, PARTICLE_DC_WEAPON_BIT))
#define PARTICLE_SKIP(index, particle, thin, quarter) \
	((quarter) && PARTICLE_QUARTER(particle) ? ((index) & 3) != 0 : (((index) & 1) && (thin)))
#define PARTICLE_RADIUS(particle, quarter) ((quarter) && PARTICLE_QUARTER(particle) ? 2.0f : PARTICLE_THIN_RADIUS)
#else
#define PARTICLE_QUARTER_ON 0
#define PARTICLE_SKIP(index, particle, thin, quarter) (((index) & 1) && (thin))
#define PARTICLE_RADIUS(particle, quarter) PARTICLE_THIN_RADIUS
#endif

#include "camera/director.h"
#include "cseries/cseries.h"
#include "cseries/profile.h"
#include "effects/particles.h"
#include "game/players.h"
#include "interface/first_person_weapons.h"
#include "render.h"
#include "render_cameras_internal.h"
#include "render_particles.h"
#include "render_sprite.h"
#include "tag_files/tag_groups.h"
#include "units/unit_definitions.h"
#include "units/units.h"
#include "view_fov.h" /* port: port/linux/game/view_fov.c */
#ifdef HALO_DREAMCAST
#include "dc_bench.h" /* port: (phase PX) DC_PX_BUILT */
#endif
#ifdef HALO_DC_PX_CHECK
#include <stdio.h>
#include <string.h>
#endif

/* ---------- constants */

enum
{
	/* render_particles lists every visible particle in an array of this size
	without a bound check, so it must stay the size of the native builds'
	particle pool (effects/particles.c, halo_port_capacity.h) */
	MAXIMUM_RENDERED_PARTICLES = HALO_PORT_MAXIMUM_PARTICLES,
	MAXIMUM_RENDERED_PARTICLE_GROUPS = 512,
};

/* ---------- macros */

/* ---------- structures */

struct rendered_particle_datum
{
	short particle_index;
	short definition_index;
	short cluster_index;
	boolean attached_to_first_person_weapon;
	byte pad;
};

typedef char rendered_particle_size_assert[
	sizeof(struct rendered_particle_datum) == 8 ? 1 : -1];

/* ---------- prototypes */

#ifdef HALO_DC_PROBE_N135_COUNT
/* port: PROBE (phase N135: dreamcast/src/dc_n135_probe.c) */
void halo_dc_n135_walked(long definition_tag, int visible);
void halo_dc_n135_built(long definition_tag, float diameter, float minimum_pixels);
void halo_dc_n135_group(void);
#endif
#ifdef HALO_DC_IMPACT_SMOKE_HALF
/* port: (phase N135's IS, the project plan D226; the user, 2026-11-27; cut tier 2) at 3 and 4 views every other particle of the
impact smoke (by its index, which a particle keeps for its life) is not drawn: its update and life are as before
(particles.c), so the game's state is the same; 1 and 2 views unchanged */
extern long halo_dc_impact_smoke_definition; /* particles.c */
#endif
#ifdef HALO_DC_PROBE_N135_AB
/* port: PROBE (phase N135, dc_bench.c's windows: DC_AB5 bits 3 and 4, HV4's, which this build does not read): a
particle's build left out (its last frame drawn still set: the update's deletion unchanged), or its groups not
submitted to the sorted list (render_sprite.c) */
#include "dc_bench.h"
extern unsigned int dc_ab_flags5;
int halo_dc_n135_no_submit;
#endif

/* ---------- globals */

static struct profile_section render_particles_section =
{
	"render_particles",
	NONE,
	TRUE,
};

/* ---------- public code */

boolean local_player_is_first_person(
	short local_player_index)
{
	boolean result =
		director_get_perspective(local_player_index) ==
		_director_perspective_first_person;

	if (!result)
	{
		long player_index = local_player_get_player_index(local_player_index);
		struct player_datum *player = player_get(player_index);

		if (player->unit_index != NONE)
		{
			struct unit_datum *unit = unit_get(player->unit_index);

			if (unit->object.parent_object_index != NONE &&
				unit->unit.parent_seat_index != NONE)
			{
				struct unit_datum *parent_unit =
					unit_get(unit->object.parent_object_index);
				struct unit_seat *seat = TAG_BLOCK_GET_ELEMENT(
					&unit_definition_get(parent_unit->definition_index)->unit.seats,
					unit->unit.parent_seat_index,
					struct unit_seat);

				if (TEST_FLAG(seat->flags, _unit_seat_gunner_bit))
					result = TRUE;
			}
		}
	}

	return result;
}

static int __cdecl compare_rendered_particles(
	void const *left_pointer,
	void const *right_pointer)
{
	struct rendered_particle_datum const *left = left_pointer;
	struct rendered_particle_datum const *right = right_pointer;
	int result = left->definition_index - right->definition_index;

	if (!result)
	{
		result = left->cluster_index - right->cluster_index;
		if (!result)
		{
			result =
				left->attached_to_first_person_weapon -
				right->attached_to_first_person_weapon;
		}
	}

	return result;
}

/* port: (phase PX) render_particles' loop's body as a function, for PX's
particles built as before: TRUE, deleted (its object gone) */
static __inline boolean render_particle_build(
	struct build_sprite_data *sprite_data,
	struct particle_definition *definition,
	short particle_index,
	short *built_particle_count,
	real *total_radius)
{
	real_point3d position;
	real_vector3d direction;
	struct particle_datum *particle =
		particle_get(particle_index);
	real radius =
		particle_get_radius(particle_index);

	if (particle->object_index != NONE)
	{
		real_matrix4x3 const *node_matrix;

		if (TEST_FLAG(
			particle->flags,
			_particle_datum_attached_to_local_player_bit))
		{
			node_matrix =
				first_person_weapon_get_node_matrix(
					particle->local_player_index,
					particle->node_index);
		}
		else if (object_try_and_get(particle->object_index))
		{
			node_matrix = object_get_node_matrix(
				particle->object_index,
				particle->node_index);
		}
		else
		{
			particle_delete(particle_index);
			return TRUE;
		}

		matrix4x3_transform_point(
			node_matrix,
			&particle->position,
			&position);
		matrix4x3_transform_normal(
			node_matrix,
			&particle->direction,
			&direction);
	}
	else
	{
		position = particle->position;
		direction = particle->direction;
		/* January explicitly reasserts the detached sentinel here. */
		particle->object_index = NONE;
	}

	{
		real diameter =
			render_frustum_sphere_diameter_in_pixels(
				&render.frustum,
				&position,
				radius);

#ifdef HALO_DC_PROBE_N135_COUNT
		if (diameter > definition->lod_cutoff)
			halo_dc_n135_built(particle->definition_index, diameter, definition->minimum_pixels);
#endif
#ifdef HALO_DC_PROBE_N135_AB
		if (diameter > definition->lod_cutoff && (dc_ab_flags5 & (1u << 3)))
		{
			(*built_particle_count)++;
			*total_radius += radius;
			particle->last_rendered_frame_index = render.frame_index;
		}
		else
#endif
		if (diameter > definition->lod_cutoff)
		{
			real fade;
			real scale;
			real remaining_life;
			unsigned long flags;
			word particle_flags;

			fade = 1.0f;
			(*built_particle_count)++;
			scale =
				(radius + radius) *
				definition->runtime_oo_width;
			remaining_life =
				particle->lifespan - particle->age;
			*total_radius += radius;

			if (diameter < definition->minimum_pixels)
			{
				scale =
					(definition->minimum_pixels / diameter) * scale;
			}

			if (definition->fade_in_time > 0.0f &&
				particle->age < definition->fade_in_time)
			{
				fade = particle->age / definition->fade_in_time;
			}

			if (definition->fade_out_time > 0.0f &&
				remaining_life < definition->fade_out_time)
			{
				fade *=
					remaining_life / definition->fade_out_time;
			}

			flags = 0;
			particle_flags = particle->flags;
			SET_FLAG(
				flags,
				_build_sprite_u_mirror_bit,
				TEST_FLAG(
					particle_flags,
					_particle_datum_u_mirror_bit));
			SET_FLAG(
				flags,
				_build_sprite_v_mirror_bit,
				TEST_FLAG(
					particle_flags,
					_particle_datum_v_mirror_bit));

			build_sprite(
				sprite_data,
				definition->sprite_orientation,
				particle->sequence_index,
				particle->frame_index,
				&position,
				&direction,
				particle->rotation,
				scale,
				&particle->color,
				fade,
				flags);

			particle->last_rendered_frame_index =
				render.frame_index;
		}
	}

	return FALSE;
}

#ifdef DC_PX_BUILT
/* port: (phase PX, build.py --px-particles: an internal note) the
particles' walk once a frame and each particle's view-independent part made
once a frame, at its first build:
- the frame's first view lists the live particles in data order (their
  definitions, clusters, flags and owners: nothing a view changes); each
  view walks that list as render_particles walked the data (the same tests,
  the same records in the same order, sorted by the same qsort: the same
  groups), its record's particle index the list's;
- a particle in a normal (screen-facing) group, its object there: its place
  (the node matrix applied once; attached to a local player's weapon, that
  weapon's node each view, as before), radius, fade, scale and its sprite's
  view-independent part (render_sprite.c build_sprite_px_make) made at its
  first build in the frame; each view's build is build_sprite_px;
- any other (parallel or perpendicular sprites, its object gone, debug
  sprites): render_particle_build each view, as before.
The same calls in the same order where they write (the object's look-up,
the detached sentinel, last_rendered_frame_index, a deletion), the same
expressions. More live particles than the list holds: that frame as before */
enum
{
	PX_MAXIMUM_PARTICLES = 256,
};

enum
{
	_px_new = 0,
	_px_placed,
	_px_each_view,
	_px_deleted,
};

struct px_particle
{
	struct particle_datum *particle;
	short particle_index;
	short definition_index;
	short cluster_index;
	word flags;
	byte local_player_index;
	byte state;
	boolean first_person_weapon; /* (attached to its local player's weapon: placed each view) */
	byte pad[3];
	real_point3d position;
	real radius;
	real scale;
	struct build_sprite_px sprite;
};

extern boolean debug_sprites; /* (render_sprite.c) */

static struct
{
	boolean begun;
	boolean valid;
	short count;
	long frame_index;
	struct px_particle particles[PX_MAXIMUM_PARTICLES];
} px;

#ifdef HALO_DC_PX_CHECK
static struct
{
	unsigned long views, particles, walk_differences, place_differences;
} px_walk_check;
#endif

/* the frame's list, made at its first view; FALSE: this frame as before */
static boolean px_frame_begin(
	void)
{
	long particle_index;
#ifdef HALO_DC_IMPACT_SMOKE_HALF
	boolean impact_smoke_half;
#endif
#if defined(HALO_DC_PARTICLE_THIN) || defined(HALO_DC_PROBE_SW1)
	boolean particle_thin = PARTICLE_THIN_ON;
	boolean particle_quarter = PARTICLE_QUARTER_ON;
#endif

	if (px.begun && px.frame_index == render.frame_index)
		return px.valid;
	px.begun = TRUE;
	px.frame_index = render.frame_index;
	px.valid = FALSE;
	px.count = 0;
#ifdef HALO_DC_IMPACT_SMOKE_HALF
	impact_smoke_half = halo_dc_impact_smoke_definition != NONE && (local_player_count() >= 3 || DC_N148_AT2(DC_N148_SMOKE_HALF));
#endif
	for (particle_index = data_next_index(particle_data, NONE);
		particle_index != NONE;
		particle_index = data_next_index(particle_data, particle_index))
	{
		struct particle_datum *particle = particle_get(particle_index);
		struct px_particle *record;

#ifdef HALO_DC_IMPACT_SMOKE_HALF
		/* (D226: not drawn in any view, its last frame drawn set as each view's walk set it) */
		if ((particle_index & 1) && particle->definition_index == halo_dc_impact_smoke_definition &&
			impact_smoke_half)
		{
			particle->last_rendered_frame_index = render.frame_index;
			continue;
		}
#endif
#if defined(HALO_DC_PARTICLE_THIN) || defined(HALO_DC_PROBE_SW1)
		/* (CB-E's equivalent: every other particle not drawn at 3-4 views, its last frame drawn set, as IS's) */
#ifdef HALO_DC_PROBE_GT_PCOUNT
		/* (phase GT's C, a count: the particles by kind, each 300 frames) */
		{
			static unsigned long gt_all, gt_weapon, gt_frames, gt_frame = (unsigned long)-1;

			if ((unsigned long)render.frame_index != gt_frame)
			{
				gt_frame = (unsigned long)render.frame_index;
				if (!(++gt_frames % 300))
				{
					printf("halo: particle kinds: %lu a frame, %lu of a weapon's effect\n", gt_all / 300, gt_weapon / 300);
					gt_all = gt_weapon = 0;
				}
			}
			gt_all++;
			gt_weapon += TEST_FLAG(particle->flags, PARTICLE_DC_WEAPON_BIT) != 0;
		}
#endif
		if (PARTICLE_SKIP(particle_index, particle, particle_thin, particle_quarter))
		{
			particle->last_rendered_frame_index = render.frame_index;
			continue;
		}
#endif
#ifdef HALO_DC_PROBE_N140
		/* PROBE (phase N140's kinds, dc_bench.h; never a play build): at 3-4 views no particle, or every other one, drawn;
		its last frame drawn set, as IS's */
		if ((DC_N140(DC_N140_PARTICLES_OUT) || (DC_N140(DC_N140_PARTICLES_HALF) && (particle_index & 1))) &&
			local_player_count() >= DC_N140_MIN_VIEWS)
		{
			particle->last_rendered_frame_index = render.frame_index;
			continue;
		}
#endif
#if defined(HALO_DC_PROBE_N154) && defined(HALO_DC_DROP_CASINGS)
		/* PROBE (phase N154's gallery, dc_bench.h; never a play build): at 2 views the casings not drawn */
		if (DC_N154(DC_N154_CASINGS_HIDDEN))
		{
			extern boolean halo_dc_n154_particle_is_casing(long definition_index); /* particles.c */

			if (halo_dc_n154_particle_is_casing(particle->definition_index))
			{
				particle->last_rendered_frame_index = render.frame_index;
				continue;
			}
		}
#endif
		if (px.count >= PX_MAXIMUM_PARTICLES)
			return FALSE;
		record = &px.particles[px.count++];
		record->particle = particle;
		record->particle_index = (short)particle_index;
		record->definition_index = (short)particle->definition_index;
		record->cluster_index = particle->location.cluster_index;
		record->flags = particle->flags;
		record->local_player_index = particle->local_player_index;
		record->state = _px_new;
	}
	px.valid = TRUE;
	return TRUE;
}

/* a particle's place and its sprite's view-independent part (render_particle_build's and build_sprite's), at its
first build in a normal group: _px_placed, or _px_each_view (render_particle_build's every view) */
static void px_place(
	struct px_particle *record,
	struct particle_definition *definition,
	struct build_sprite_data const *sprite_data)
{
	struct particle_datum *particle = record->particle;
	real fade;
	real remaining_life;
	unsigned long flags;
	word particle_flags;

	if (particle->object_index != NONE)
	{
		real_matrix4x3 const *node_matrix;

		record->first_person_weapon = TEST_FLAG(
			particle->flags,
			_particle_datum_attached_to_local_player_bit);
		if (!record->first_person_weapon)
		{
			if (!object_try_and_get(particle->object_index))
			{
				record->state = _px_each_view;
				return;
			}
			node_matrix = object_get_node_matrix(
				particle->object_index,
				particle->node_index);
			matrix4x3_transform_point(
				node_matrix,
				&particle->position,
				&record->position);
		}
	}
	else
	{
		record->first_person_weapon = FALSE;
		record->position = particle->position;
		/* January explicitly reasserts the detached sentinel here. */
		particle->object_index = NONE;
	}

	record->radius = particle_get_radius(record->particle_index);
#if defined(HALO_DC_PARTICLE_THIN) || defined(HALO_DC_PROBE_SW1)
	if (PARTICLE_THIN_ON)
		record->radius *= PARTICLE_RADIUS(particle, PARTICLE_QUARTER_ON); /* (CB-E's equivalent; GT's C) */
#endif
	record->scale =
		(record->radius + record->radius) *
		definition->runtime_oo_width;
	fade = 1.0f;
	remaining_life =
		particle->lifespan - particle->age;
	if (definition->fade_in_time > 0.0f &&
		particle->age < definition->fade_in_time)
	{
		fade = particle->age / definition->fade_in_time;
	}
	if (definition->fade_out_time > 0.0f &&
		remaining_life < definition->fade_out_time)
	{
		fade *=
			remaining_life / definition->fade_out_time;
	}
	flags = 0;
	particle_flags = particle->flags;
	SET_FLAG(
		flags,
		_build_sprite_u_mirror_bit,
		TEST_FLAG(
			particle_flags,
			_particle_datum_u_mirror_bit));
	SET_FLAG(
		flags,
		_build_sprite_v_mirror_bit,
		TEST_FLAG(
			particle_flags,
			_particle_datum_v_mirror_bit));
	build_sprite_px_make(
		sprite_data,
		&record->sprite,
		particle->sequence_index,
		particle->frame_index,
		particle->rotation,
		&particle->color,
		fade,
		flags);
	record->state = _px_placed;
}

#ifdef HALO_DC_PX_CHECK
/* the walk as render_particles makes it from the data, against the list's */
static void px_check_walk(
	short local_player_index,
	struct rendered_particle_datum const *rendered_particles,
	short rendered_particle_count)
{
	long particle_index;
	short count = 0;
	boolean differs = FALSE;

	for (particle_index = data_next_index(particle_data, NONE);
		particle_index != NONE;
		particle_index = data_next_index(particle_data, particle_index))
	{
		struct particle_datum *particle = particle_get(particle_index);
		boolean owned_by_local_player =
			particle->local_player_index == local_player_index;

#ifdef HALO_DC_IMPACT_SMOKE_HALF
		if ((particle_index & 1) && particle->definition_index == halo_dc_impact_smoke_definition &&
			halo_dc_impact_smoke_definition != NONE && (local_player_count() >= 3 || DC_N148_AT2(DC_N148_SMOKE_HALF)))
		{
			continue;
		}
#endif
#if defined(HALO_DC_PARTICLE_THIN) || defined(HALO_DC_PROBE_SW1)
		if (PARTICLE_SKIP(particle_index, particle, PARTICLE_THIN_ON, PARTICLE_QUARTER_ON))
			continue;
#endif
		if (render_location_visible(&particle->location) &&
			viewmodel_draws_geometry(owned_by_local_player &&
				TEST_FLAG(particle->flags, _particle_datum_dont_draw_third_person_bit)) &&
			(!TEST_FLAG(particle->flags, _particle_datum_dont_draw_first_person_bit) || !owned_by_local_player) &&
			(!TEST_FLAG(particle->flags, _particle_datum_dont_draw_third_person_bit) || owned_by_local_player))
		{
			struct rendered_particle_datum const *rendered = &rendered_particles[count];

			if (count >= rendered_particle_count ||
				px.particles[rendered->particle_index].particle_index != (short)particle_index ||
				rendered->definition_index != (short)particle->definition_index ||
				rendered->cluster_index != particle->location.cluster_index ||
				rendered->attached_to_first_person_weapon != (owned_by_local_player &&
					TEST_FLAG(particle->flags, _particle_datum_dont_draw_third_person_bit)))
			{
				differs = TRUE;
			}
			count++;
		}
	}
	px_walk_check.views++;
	px_walk_check.particles += (unsigned long)count;
	if (differs || count != rendered_particle_count)
	{
		if (px_walk_check.walk_differences++ < 8)
			printf("px particles: DIFFERENCE in a view's walk: %d listed, %d by the data\n", rendered_particle_count, count);
	}
	if (px_walk_check.views % 500 == 0)
		printf("px particles walk check: %lu views, %lu particles, %lu walk differences, %lu place differences\n",
			px_walk_check.views, px_walk_check.particles, px_walk_check.walk_differences,
			px_walk_check.place_differences);
}

/* a placed particle's build, both ways: its place, radius and scale as render_particle_build finds them this view,
the sprite by build_sprite and by build_sprite_px (render_sprite.c) */
static void px_check_build(
	struct build_sprite_data *sprite_data,
	struct particle_definition *definition,
	struct px_particle const *record,
	real diameter,
	real scale)
{
	struct particle_datum *particle = record->particle;
	real radius = particle_get_radius(record->particle_index);
	real_point3d position;
#if defined(HALO_DC_PARTICLE_THIN) || defined(HALO_DC_PROBE_SW1)
	if (PARTICLE_THIN_ON)
		radius *= PARTICLE_RADIUS(particle, PARTICLE_QUARTER_ON); /* (CB-E's equivalent; GT's C) */
#endif
	real_vector3d direction;
	real fade = 1.0f;
	real remaining_life = particle->lifespan - particle->age;
	real c_diameter, c_scale;
	unsigned long flags = 0;

	if (particle->object_index != NONE)
	{
		real_matrix4x3 const *node_matrix =
			TEST_FLAG(particle->flags, _particle_datum_attached_to_local_player_bit) ?
				first_person_weapon_get_node_matrix(particle->local_player_index, particle->node_index) :
				object_get_node_matrix(particle->object_index, particle->node_index);

		matrix4x3_transform_point(node_matrix, &particle->position, &position);
		matrix4x3_transform_normal(node_matrix, &particle->direction, &direction);
	}
	else
	{
		position = particle->position;
		direction = particle->direction;
	}
	c_diameter = render_frustum_sphere_diameter_in_pixels(&render.frustum, &position, radius);
	c_scale = (radius + radius) * definition->runtime_oo_width;
	if (c_diameter < definition->minimum_pixels)
		c_scale = (definition->minimum_pixels / c_diameter) * c_scale;
	if (memcmp(&position, &record->position, sizeof(position)) || memcmp(&radius, &record->radius, sizeof(radius)) ||
		memcmp(&c_diameter, &diameter, sizeof(diameter)) || memcmp(&c_scale, &scale, sizeof(scale)))
	{
		if (px_walk_check.place_differences++ < 8)
			printf("px particles: DIFFERENCE in a place: %f %f %f / %f %f %f, radius %f / %f\n", position.x, position.y,
				position.z, record->position.x, record->position.y, record->position.z, radius, record->radius);
	}
	if (definition->fade_in_time > 0.0f && particle->age < definition->fade_in_time)
		fade = particle->age / definition->fade_in_time;
	if (definition->fade_out_time > 0.0f && remaining_life < definition->fade_out_time)
		fade *= remaining_life / definition->fade_out_time;
	SET_FLAG(flags, _build_sprite_u_mirror_bit, TEST_FLAG(particle->flags, _particle_datum_u_mirror_bit));
	SET_FLAG(flags, _build_sprite_v_mirror_bit, TEST_FLAG(particle->flags, _particle_datum_v_mirror_bit));
	build_sprite_px_check(sprite_data, &record->sprite, &record->position, particle->sequence_index,
		particle->frame_index, &position, &direction, particle->rotation, c_scale, &particle->color, fade, flags);
}
#endif

static __attribute__((noinline)) void render_particles_px(
	void)
{
	struct rendered_particle_datum rendered_particles[PX_MAXIMUM_PARTICLES];
	short group_particle_counts[MAXIMUM_RENDERED_PARTICLE_GROUPS];
	short rendered_particle_count = 0;
	struct build_sprite_data sprite_data;
	short local_player_index = render.local_player_index;
	short record_index;

	if (local_player_index == NONE ||
		!local_player_is_first_person(local_player_index))
	{
		local_player_index = MAXIMUM_LOCAL_PLAYERS;
	}

	for (record_index = 0; record_index < px.count; record_index++)
	{
		struct px_particle const *record = &px.particles[record_index];
		boolean owned_by_local_player;

		if (record->state == _px_deleted ||
			!TEST_FLAG(render.visible_cluster_flags[record->cluster_index>>5], record->cluster_index&31))
		{
			continue;
		}
		owned_by_local_player = record->local_player_index == local_player_index;
		/* port: not the first-person weapon's with it hidden (view_fov.c) */
		if (viewmodel_draws_geometry(owned_by_local_player &&
				TEST_FLAG(record->flags, _particle_datum_dont_draw_third_person_bit)) &&
			(!TEST_FLAG(
				record->flags,
				_particle_datum_dont_draw_first_person_bit) ||
				!owned_by_local_player) &&
			(!TEST_FLAG(
				record->flags,
				_particle_datum_dont_draw_third_person_bit) ||
				owned_by_local_player))
		{
			struct rendered_particle_datum *rendered_particle =
				&rendered_particles[rendered_particle_count++];

			/* (the list's index: the sort compares the others only) */
			rendered_particle->particle_index = record_index;
			rendered_particle->definition_index = record->definition_index;
			rendered_particle->cluster_index = record->cluster_index;
			rendered_particle->attached_to_first_person_weapon =
				owned_by_local_player &&
				TEST_FLAG(
					record->flags,
					_particle_datum_dont_draw_third_person_bit);
		}
	}
#ifdef HALO_DC_PX_CHECK
	px_check_walk(local_player_index, rendered_particles, rendered_particle_count);
#endif

	if (rendered_particle_count > 0)
	{
		short group_count = 0;

		qsort(
			rendered_particles,
			rendered_particle_count,
			sizeof(struct rendered_particle_datum),
			compare_rendered_particles);

		{
			struct rendered_particle_datum *rendered_particle =
				rendered_particles;
			short *current_sprite_group = NULL;
			short previous_definition_index = NONE;
			short previous_cluster_index = NONE;
			boolean previous_attached_to_first_person_weapon = FALSE;

			while (rendered_particle_count-- > 0)
			{
				if (rendered_particle->definition_index ==
						previous_definition_index &&
					rendered_particle->cluster_index ==
						previous_cluster_index &&
					rendered_particle->attached_to_first_person_weapon ==
						previous_attached_to_first_person_weapon)
				{
					(*current_sprite_group)++;
				}
				else
				{
					if (group_count >= MAXIMUM_RENDERED_PARTICLE_GROUPS)
						break;

					current_sprite_group =
						&group_particle_counts[group_count++];
					*current_sprite_group = 1;
					previous_definition_index =
						rendered_particle->definition_index;
					previous_cluster_index =
						rendered_particle->cluster_index;
					previous_attached_to_first_person_weapon =
						rendered_particle->attached_to_first_person_weapon;
				}

				rendered_particle++;
			}
		}

		{
			struct rendered_particle_datum *rendered_particle =
				rendered_particles;
			short group_index;

			for (group_index = 0; group_index < group_count; group_index++)
			{
				struct particle_definition *definition =
					particle_definition_get(
						rendered_particle->definition_index);
				short particle_count = group_particle_counts[group_index];
				real total_radius = 0.0f;
				short built_particle_count = 0;
				boolean native =
					!debug_sprites &&
					definition->sprite_orientation == _build_sprite_normal;

				build_sprites_begin(
					&sprite_data,
					particle_count,
					definition->bitmap.index,
					&definition->shader,
					rendered_particle->attached_to_first_person_weapon
						? FLAG(_build_sprites_first_person_bit)
						: 0);

				while (particle_count-- > 0)
				{
					struct px_particle *record = &px.particles[rendered_particle->particle_index];

					if (native && record->state == _px_new)
						px_place(record, definition, &sprite_data);
					if (native && record->state == _px_placed)
					{
						real diameter;

						if (record->first_person_weapon)
						{
							matrix4x3_transform_point(
								first_person_weapon_get_node_matrix(
									record->particle->local_player_index,
									record->particle->node_index),
								&record->particle->position,
								&record->position);
						}
						diameter =
							render_frustum_sphere_diameter_in_pixels(
								&render.frustum,
								&record->position,
								record->radius);

						if (diameter > definition->lod_cutoff)
						{
							real scale = record->scale;

							built_particle_count++;
							total_radius += record->radius;
							if (diameter < definition->minimum_pixels)
							{
								scale =
									(definition->minimum_pixels / diameter) * scale;
							}
#ifdef HALO_DC_PX_CHECK
							px_check_build(&sprite_data, definition, record, diameter, scale);
#else
							build_sprite_px(&sprite_data, &record->sprite, &record->position, scale);
#endif
							record->particle->last_rendered_frame_index =
								render.frame_index;
						}
					}
					else if (render_particle_build(&sprite_data, definition, record->particle_index,
						&built_particle_count, &total_radius))
					{
						record->state = _px_deleted;
					}

					rendered_particle++;
				}

				((struct shader_effect_definition *)sprite_data.shader)->
					secondary_map_radius = built_particle_count ?
					total_radius / built_particle_count : 0.0f;
				build_sprites_end(&sprite_data);
			}
		}
	}
}
#endif

void render_particles(
	void)
{
	struct rendered_particle_datum rendered_particles[MAXIMUM_RENDERED_PARTICLES];
	short group_particle_counts[MAXIMUM_RENDERED_PARTICLE_GROUPS];
	short rendered_particle_count;
	struct build_sprite_data sprite_data;

	rendered_particle_count = 0;
	profile_enter(render_particles_section);
#ifdef DC_PX_BUILT
	/* port: (phase PX) the walk once a frame, a particle's place and sprite once a frame */
	if (render_particles_enabled && px_frame_begin())
	{
		render_particles_px();
		profile_exit(render_particles_section);
		return;
	}
#endif

	if (render_particles_enabled)
	{
		short local_player_index = render.local_player_index;
		long particle_index;

#ifdef HALO_DC_IMPACT_SMOKE_HALF
		boolean impact_smoke_half = halo_dc_impact_smoke_definition != NONE && (local_player_count() >= 3 || DC_N148_AT2(DC_N148_SMOKE_HALF));

#endif
		if (local_player_index == NONE ||
			!local_player_is_first_person(local_player_index))
		{
			local_player_index = MAXIMUM_LOCAL_PLAYERS;
		}

		for (particle_index = data_next_index(particle_data, NONE);
			particle_index != NONE;
			particle_index = data_next_index(particle_data, particle_index))
		{
			struct particle_datum *particle = particle_get(particle_index);
			boolean owned_by_local_player =
				particle->local_player_index == local_player_index;

#ifdef HALO_DC_PROBE_N135_COUNT
			halo_dc_n135_walked(particle->definition_index, render_location_visible(&particle->location));
#endif
#ifdef HALO_DC_IMPACT_SMOKE_HALF
			if ((particle_index & 1) && particle->definition_index == halo_dc_impact_smoke_definition &&
				impact_smoke_half)
			{
				particle->last_rendered_frame_index = render.frame_index;
				continue;
			}
#endif
			/* port: not the first-person weapon's with it hidden (view_fov.c) */
			if (render_location_visible(&particle->location) &&
				viewmodel_draws_geometry(owned_by_local_player &&
					TEST_FLAG(particle->flags, _particle_datum_dont_draw_third_person_bit)) &&
				(!TEST_FLAG(
					particle->flags,
					_particle_datum_dont_draw_first_person_bit) ||
					!owned_by_local_player) &&
				(!TEST_FLAG(
					particle->flags,
					_particle_datum_dont_draw_third_person_bit) ||
					owned_by_local_player))
			{
				struct rendered_particle_datum *rendered_particle =
					&rendered_particles[rendered_particle_count++];

				rendered_particle->particle_index = (short)particle_index;
				rendered_particle->definition_index =
					(short)particle->definition_index;
				rendered_particle->cluster_index =
					particle->location.cluster_index;
				rendered_particle->attached_to_first_person_weapon =
					owned_by_local_player &&
					TEST_FLAG(
						particle->flags,
						_particle_datum_dont_draw_third_person_bit);
			}
		}

		if (rendered_particle_count > 0)
		{
			short group_count = 0;

			qsort(
				rendered_particles,
				rendered_particle_count,
				sizeof(struct rendered_particle_datum),
				compare_rendered_particles);

			{
				struct rendered_particle_datum *rendered_particle =
					rendered_particles;
				short *current_sprite_group = NULL;
				short previous_definition_index = NONE;
				short previous_cluster_index = NONE;
				boolean previous_attached_to_first_person_weapon = FALSE;

				while (rendered_particle_count-- > 0)
				{
					if (rendered_particle->definition_index ==
							previous_definition_index &&
						rendered_particle->cluster_index ==
							previous_cluster_index &&
						rendered_particle->attached_to_first_person_weapon ==
							previous_attached_to_first_person_weapon)
					{
						(*current_sprite_group)++;
					}
					else
					{
						if (group_count >= MAXIMUM_RENDERED_PARTICLE_GROUPS)
							break;

						current_sprite_group =
							&group_particle_counts[group_count++];
						*current_sprite_group = 1;
						previous_definition_index =
							rendered_particle->definition_index;
						previous_cluster_index =
							rendered_particle->cluster_index;
						previous_attached_to_first_person_weapon =
							rendered_particle->attached_to_first_person_weapon;
					}

					rendered_particle++;
				}
			}

			{
				struct rendered_particle_datum *rendered_particle =
					rendered_particles;
				short group_index;

				for (group_index = 0; group_index < group_count; group_index++)
				{
					struct particle_definition *definition =
						particle_definition_get(
							rendered_particle->definition_index);
					short particle_count = group_particle_counts[group_index];
					real total_radius = 0.0f;
					short built_particle_count = 0;

					build_sprites_begin(
						&sprite_data,
						particle_count,
						definition->bitmap.index,
						&definition->shader,
						rendered_particle->attached_to_first_person_weapon
							? FLAG(_build_sprites_first_person_bit)
							: 0);

					while (particle_count-- > 0)
					{
						render_particle_build(&sprite_data, definition, rendered_particle->particle_index,
							&built_particle_count, &total_radius);
						rendered_particle++;
					}

					((struct shader_effect_definition *)sprite_data.shader)->
						secondary_map_radius = built_particle_count ?
						total_radius / built_particle_count : 0.0f;
#ifdef HALO_DC_PROBE_N135_COUNT
					halo_dc_n135_group();
#endif
#ifdef HALO_DC_PROBE_N135_AB
					halo_dc_n135_no_submit = (dc_ab_flags5 & (1u << 4)) != 0;
#endif
					build_sprites_end(&sprite_data);
#ifdef HALO_DC_PROBE_N135_AB
					halo_dc_n135_no_submit = 0;
#endif
				}
			}
		}
	}

	profile_exit(render_particles_section);
	return;
}

/* ---------- private code */
