/* PROBE (phase CAMO, build.py --test-camo-pose KIND; an internal note): the pictures' scene. From
the game's tick 240 the first local player (the second of two, so the top view sees it) stands camouflaged on the floor of the map's middle (Blood Gulch's, the
fight's ring centre, 70, -120), facing east, and the others stand 3, 10 and 25 units from it, a third of a turn
apart, each facing it: one view of the cloak near, one at mid range and one far. Each is placed at the start of each
life once (without input nobody moves); KIND 1 the first player still too, KIND 2 strafing left and right a second
each way. The camouflage is set again whenever it has worn off (the cheat's, cheats.c).
KIND 3 (phase PS, the cloak buffer's size at its worst): every local player camouflaged, the four in a line 2 units
apart facing along it, so that the views see 3, 2, 2 and 3 cloaked players, near (10 of the 12 a four-view game can have) */
#ifdef HALO_DC_TEST_CAMO_POSE

#include "cseries.h"
#include "objects/objects.h"
#include "units/units.h"
#include "game/players.h"
#include "game/game.h"
#include "game/cheats.h"
#include "game/game_engine.h"
#include "saved games/player_profile.h"
extern short debug_player_color; /* (game_engine.c) */
#include "physics/collisions.h"

#include <math.h>
#include <stdio.h>

#define POSE_FIRST_TICK 240
#define POSE_CENTRE_X 70.0f
#define POSE_CENTRE_Y -120.0f

static struct
{
	long biped;   /* (HALO_DC_TEST_CAMO_BIPED) the cloaked biped placed before the view, or NONE */
	real_point3d biped_at;
	boolean begun;
	long placed_tick;
	long unit[MAXIMUM_LOCAL_PLAYERS]; /* each local player's life, once placed */
} pose;

static const real pose_distance[MAXIMUM_LOCAL_PLAYERS] = { 0.0f, 3.0f, 10.0f, 25.0f };

static boolean pose_floor(real x, real y, real *floor)
{
	struct collision_result collision;
	real_point3d point = { x, y, 20.0f };
	real_vector3d down = { 0.0f, 0.0f, -60.0f };

	if (!collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&point, &down, NONE, &collision))
		return FALSE;
	*floor = collision.point.z;
	return TRUE;
}

/* the local player cloaked: the first, or with two players the second, so the top view looks at it */
static short pose_cloaked(void)
{
	short local_index, count = 0;

#ifdef HALO_DC_TEST_CAMO_BIPED
	/* (a biped of the player's own kind is the cloaked one: no local player is) */
	return -1;
#endif
	for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
		count += local_player_get_player_index(local_index) != NONE;
	return count == 2 ? 1 : 0;
}

/* (KIND 3: every local player is cloaked) */
static boolean pose_is_cloaked(short local_index)
{
#if HALO_DC_TEST_CAMO_POSE == 3
	(void)local_index;
	return TRUE;
#else
	return local_index == pose_cloaked();
#endif
}

/* a player's place: the cloaked one's 0, the others 1, 2 and 3 in their order (3, 10 and 25 units away) */
static short pose_role(short local_index)
{
	short cloaked = pose_cloaked();

	return local_index == cloaked ? 0 : local_index < cloaked ? local_index + 1 : local_index;
}

static void pose_place(short local_index, long unit_index)
{
	short role = pose_role(local_index);
	real angle = (real)(role - 1) * (2.0f * _pi / 3.0f), floor;
	real_point3d position;
	real_vector3d forward;

#if HALO_DC_TEST_CAMO_POSE == 3
	/* a line 2 units apart along the map's north, alternately 0.4 left and right of it; the first two face north, the
	others south: the first and last see all three others ahead, the middle two see two (10 of the 12) */
	position.x = POSE_CENTRE_X + ((local_index & 1) ? 0.4f : -0.4f);
	position.y = POSE_CENTRE_Y + (real)local_index * 2.0f;
	forward.i = 0.0f;
	forward.j = local_index < 2 ? 1.0f : -1.0f;
	(void)angle;
	(void)role;
#else
	if (role == 0)
	{
		position.x = POSE_CENTRE_X;
		position.y = POSE_CENTRE_Y;
		forward.i = 1.0f;
		forward.j = 0.0f;
	}
	else
	{
		position.x = POSE_CENTRE_X + cosf(angle) * pose_distance[role];
		position.y = POSE_CENTRE_Y + sinf(angle) * pose_distance[role];
		forward.i = -cosf(angle);
		forward.j = -sinf(angle);
	}
#endif
	forward.k = 0.0f;
	if (!pose_floor(position.x, position.y, &floor))
		return;
	position.z = floor + 0.6f;
	object_set_position(unit_index, &position, &forward, global_up3d);
	player_control_set_facing(local_index, &forward);
}

#ifdef HALO_DC_TEST_CAMO_BIPED
/* PROBE (build.py --test-camo-biped D, 1 view): a biped of the first player's own kind and colours, D units in front
of it facing it, camouflaged, so the one full-screen view sees a cloaked player as a player would. With KIND 2 it
slides sideways at a player's strafing speed (1.5 units each way, its velocity kept nought: its place is set each
tick, and a fall speed left to grow killed a player placed so, 2026-11-12) */
#define BIPED_SWAY 1.5f
#define BIPED_SPEED 2.25f

static void pose_biped(long now)
{
	struct object_placement_data data;
	long player_index = local_player_get_player_index(0), unit_index, biped;
	real floor;

	if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
		return;
#ifdef HALO_DC_TEST_CAMO_BIPED_ABSENT
	/* (build.py --test-camo-biped-absent: the same view with nobody there, the pictures' reference) */
	return;
#endif
	if (pose.biped == NONE)
	{
		struct object_datum *player_object = object_get(unit_index);
		int color;

		pose.biped_at.x = POSE_CENTRE_X + HALO_DC_TEST_CAMO_BIPED;
		pose.biped_at.y = POSE_CENTRE_Y;
		if (!pose_floor(pose.biped_at.x, pose.biped_at.y, &floor))
			return;
		pose.biped_at.z = floor + 0.6f;
		object_placement_data_new(&data, player_object->definition_index, NONE);
		data.position = pose.biped_at;
		data.forward.i = -1.0f;
		data.forward.j = 0.0f;
		data.forward.k = 0.0f;
#ifdef HALO_DC_TEST_CAMO_BIPED_VISIBLE
		/* (phase VIS: the profile colour debug_player_color names, from the profiles' table, white if none) */
		{
			real_rgb_color change_color = player_profile_get_rgb_color(debug_player_color != NONE ? debug_player_color : 0);

			for (color = 0; color < NUMBER_OF_OBJECT_CHANGE_COLORS; color++)
				data.change_colors[color] = change_color;
		}
#else
		for (color = 0; color < NUMBER_OF_OBJECT_CHANGE_COLORS; color++)
			data.change_colors[color] = player_object->object.base_change_colors[color];
#endif
		pose.biped = object_new(&data);
#ifdef HALO_DC_TEST_CAMO_BIPED_VISIBLE
		/* (and the object's own colours so, whatever its definition's permutations chose) */
		if (pose.biped != NONE)
		{
			struct object_datum *biped_object = object_get(pose.biped);

			for (color = 0; color < NUMBER_OF_OBJECT_CHANGE_COLORS; color++)
				biped_object->object.base_change_colors[color] = biped_object->object.outgoing_change_colors[color] =
					data.change_colors[color];
			printf("halo: camo pose: the biped's colour %d/%d/%d (debug_player_color %d)\n",
				(int)(data.change_colors[0].red * 255.0f), (int)(data.change_colors[0].green * 255.0f),
				(int)(data.change_colors[0].blue * 255.0f), (int)debug_player_color);
		}
#endif
		printf("halo: camo pose: a cloaked biped %.0f units before the view: %s\n", (double)HALO_DC_TEST_CAMO_BIPED,
			pose.biped == NONE ? "refused" : "made");
		if (pose.biped == NONE)
			return;
	}
	biped = pose.biped;
#ifndef HALO_DC_TEST_CAMO_BIPED_VISIBLE
	{
		struct unit_datum *unit = unit_get(biped);

		unit->unit.active_camouflage = 1.0f;
		unit->unit.flags |= FLAG(_unit_active_camouflaged_bit);
	}
#endif
	if (HALO_DC_TEST_CAMO_POSE == 2)
	{
		/* (a triangle wave: out to one side and back at the strafing speed) */
		real period = 4.0f * BIPED_SWAY / BIPED_SPEED, t = (real)(now - POSE_FIRST_TICK) / 30.0f;
		real phase = t / period - floorf(t / period), offset;
		real_point3d at = pose.biped_at;
		real_vector3d forward = { -1.0f, 0.0f, 0.0f };

		offset = phase < 0.25f ? phase * 4.0f : phase < 0.75f ? 2.0f - phase * 4.0f : phase * 4.0f - 4.0f;
		at.y += offset * BIPED_SWAY;
		/* (on the floor: placed at 0.6 above it, as a player is to land, it hung there) */
		at.z -= 0.58f;
		object_set_position(biped, &at, &forward, global_up3d);
		object_get(biped)->object.translational_velocity.i = 0.0f;
		object_get(biped)->object.translational_velocity.j = 0.0f;
		object_get(biped)->object.translational_velocity.k = 0.0f;
	}
}
#endif

int halo_dc_test_camo_pose_input(int port, unsigned long frame, short *move_x, short *move_y)
{
	long now = game_time_get();
	short local_index;

	(void)frame;
	if (now < POSE_FIRST_TICK)
		return -1;
	if (!pose.begun)
	{
		for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
			pose.unit[local_index] = NONE;
		pose.biped = NONE;
		pose.begun = TRUE;
		printf("halo: camo pose: begun at tick %ld (kind %d)\n", now, HALO_DC_TEST_CAMO_POSE);
	}
	if (pose.placed_tick != now)
	{
		pose.placed_tick = now;
		for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
		{
			long player_index = local_player_get_player_index(local_index), unit_index;

			if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
				continue;
			/* (each life placed once: placed again every tick, a player's fall speed grew until the landing killed
			it. Without input nobody moves) */
			if (pose.unit[local_index] != unit_index)
			{
				pose.unit[local_index] = unit_index;
				pose_place(local_index, unit_index);
			}
			/* (the cloaked player camouflaged whenever it is not: the cheat's second call makes it hyper-stealth) */
			if (pose_is_cloaked(local_index) &&
				!TEST_FLAG(unit_get(unit_index)->unit.flags, _unit_active_camouflaged_bit))
				cheat_active_camouflage_local_player(local_index);
#if HALO_DC_TEST_CAMO_POSE == 3
			if (now % 120 == 0)
			{
				struct unit_datum *unit = unit_get(unit_index);

				printf("halo: camo pose: tick %ld player %d unit %ld camouflaged %d amount %.2f\n", now, (int)local_index,
					unit_index, TEST_FLAG(unit->unit.flags, _unit_active_camouflaged_bit) ? 1 : 0,
					(double)unit->unit.active_camouflage);
			}
#endif
		}
#ifdef HALO_DC_TEST_CAMO_BIPED
		pose_biped(now);
#endif
	}
	*move_x = 0;
	*move_y = 0;
	for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
	{
		long player_index = local_player_get_player_index(local_index);

		if (player_index != NONE && player_get(player_index)->network_player_data.controller_index == port)
		{
			if (local_index == pose_cloaked() && HALO_DC_TEST_CAMO_POSE == 2)
				*move_x = ((now - POSE_FIRST_TICK) / 30) & 1 ? -32767 : 32767;
			break;
		}
	}
	return 0;
}

#endif
