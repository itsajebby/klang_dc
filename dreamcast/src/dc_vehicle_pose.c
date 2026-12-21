/* PROBE (phase VC, build.py --test-vehicle-pose KIND; an internal note): what a seat in a
Warthog costs against standing at the same spot looking the same way. From the game's tick POSE_TICK each local player
is put at its slot in a row across the map's field (Blood Gulch: the census's field, up the canyon to the blue base;
Sidewinder: the east arm from its south end, north up the arm, 5 apart; other maps: the first spawn, its heading), 8
units apart, every one facing the same way, level, and a Warthog of its own is made for it:
- KIND 1, on foot: the Warthog parked 12 units behind the player (out of every view);
- KIND 2, on foot with the Warthog in frame: parked 6 units ahead;
- KIND 3, seated: the player in the Warthog's driver's seat at its slot, still;
- KIND 4, seated, the Warthog and its driver not drawn (object_set_visibility): the seat's camera and tick without
  the vehicle's or the biped's models;
- KIND 5, seated, driving: forward and turning gently (the --test-vehicle drive);
- KIND 6, only the first player seated (its Warthog at its slot), the others as KIND 1;
- KIND 7, the first player driving and the second its gunner (one Warthog), the others as KIND 1.
Each player is placed once a life, then held to its facing every frame (without input nobody moves). The log says
"halo: vehicle pose:" with each slot and seat, for the bench */
#ifdef HALO_DC_TEST_VEHICLE_POSE

#include "cseries.h"
#include "objects/objects.h"
#include "units/units.h"
#include "units/unit_definitions.h"
#include "units/vehicle_definitions.h"
#include "game/players.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "tag_files/tag_files.h"
#include "tag_files/tag_groups.h"
#include "cache/cache_files.h"
#include "scenario/scenario.h"
#include "physics/collisions.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define POSE_TICK 90

static struct
{
	boolean begun, known;
	real_point3d slot[MAXIMUM_LOCAL_PLAYERS];
	real yaw, spacing;
	long unit[MAXIMUM_LOCAL_PLAYERS];    /* each local player's life, once placed */
	long vehicle[MAXIMUM_LOCAL_PLAYERS]; /* its Warthog, or NONE */
	long placed_tick;
} pose;

static boolean pose_name_holds(char const *name, char const *what)
{
	char lowered[256];
	int index;

	for (index = 0; name[index] && index < (int)sizeof(lowered) - 1; index++)
		lowered[index] = (char)tolower((unsigned char)name[index]);
	lowered[index] = 0;
	return strstr(lowered, what) != NULL;
}

static long pose_tag(tag group, char const *what)
{
	struct tag_iterator iterator;
	long index;

	tag_iterator_new(&iterator, group);
	while ((index = tag_iterator_next(&iterator)) != NONE)
	{
		char const *name = tag_get_name(index);

		if (name && pose_name_holds(name, what))
			return index;
	}
	return NONE;
}

/* the floor below a point: the structure's first surface down from 1.5 above it */
static boolean pose_floor(real_point3d *at)
{
	struct collision_result collision;
	real_point3d from = *at;
	real_vector3d down = { 0.0f, 0.0f, -40.0f };

	from.z += 1.5f;
	if (!collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&from, &down, NONE, &collision))
		return FALSE;
	*at = collision.point;
	at->z += 0.1f;
	return TRUE;
}

static long pose_unit(short local)
{
	long player_index = local_player_get_player_index(local);

	return player_index == NONE ? NONE : player_get(player_index)->unit_index;
}

static void pose_slots(void)
{
	char const *scenario = global_scenario_index != NONE ? tag_get_name(global_scenario_index) : NULL;
	real_point3d centre;
	short local;

	pose.spacing = 8.0f;
	if (scenario && pose_name_holds(scenario, "bloodgulch"))
	{
		centre.x = 70.0f;
		centre.y = -120.0f;
		centre.z = 18.5f;
		pose.yaw = atan2f(41.0f, -30.0f);
	}
	else if (scenario && pose_name_holds(scenario, "sidewinder"))
	{
		/* (the arm's floor is about 20 wide: the row 5 apart, about its middle) */
		centre.x = 31.0f;
		centre.y = -30.0f;
		centre.z = 2.0f;
		pose.yaw = _pi / 2.0f;
		pose.spacing = 5.0f;
	}
	else
	{
		long unit_index = pose_unit(0);
		struct object_datum *object;

		if (unit_index == NONE)
			return;
		object = object_get(unit_index);
		centre = object->object.position;
		pose.yaw = atan2f(object->object.forward.j, object->object.forward.i);
	}
	pose.known = TRUE;
	for (local = 0; local < MAXIMUM_LOCAL_PLAYERS; local++)
	{
		real offset = ((real)local - 1.5f) * pose.spacing;

		pose.slot[local].x = centre.x + sinf(pose.yaw) * offset;
		pose.slot[local].y = centre.y - cosf(pose.yaw) * offset;
		pose.slot[local].z = centre.z;
		/* (only a player who is here needs a floor) */
		if (!pose_floor(&pose.slot[local]) && local_player_get_player_index(local) != NONE)
			pose.known = FALSE;
		printf("halo: vehicle pose: slot %d %.1f,%.1f,%.1f yaw %.2f\n", local, pose.slot[local].x, pose.slot[local].y,
			pose.slot[local].z, pose.yaw);
	}
}

static void pose_face(short local)
{
	real_vector3d toward;

	toward.i = cosf(pose.yaw);
	toward.j = sinf(pose.yaw);
	toward.k = 0.0f;
	player_control_set_facing(local, &toward);
}

/* a Warthog for the player, along its facing at distance ahead (negative: behind) of its slot */
static long pose_make_warthog(short local, real ahead)
{
	long tag = pose_tag(VEHICLE_DEFINITION_TAG, "warthog"), vehicle;
	struct object_placement_data placement;
	struct game_variant_options *options;
	byte was;

	if (tag == NONE)
	{
		printf("halo: vehicle pose: no warthog tag\n");
		return NONE;
	}
	object_placement_data_new(&placement, tag, NONE);
	placement.position = pose.slot[local];
	placement.position.x += cosf(pose.yaw) * ahead;
	placement.position.y += sinf(pose.yaw) * ahead;
	if (ahead != 0.0f)
		pose_floor(&placement.position);
	placement.position.z += 0.4f;
	placement.forward.i = cosf(pose.yaw);
	placement.forward.j = sinf(pose.yaw);
	placement.forward.k = 0.0f;
	placement.up = *global_up3d;
	/* (the variant's vehicle set may refuse it: the PC set, which takes any, for this object alone, as the
	census does) */
	options = (struct game_variant_options *)game_variant_options_get();
	was = options->vehicle_set[0];
	options->vehicle_set[0] = VARIANT_VEHICLE_SET_PC;
	vehicle = object_new(&placement);
	options->vehicle_set[0] = was;
	printf("halo: vehicle pose: player %d's %s %s\n", local, tag_get_name(tag), vehicle == NONE ? "refused" : "made");
	return vehicle;
}

static void pose_seat(short local, long unit_index, long vehicle, char const *piece)
{
	struct unit_definition *definition = unit_definition_get(object_get(vehicle)->definition_index);
	short seat_index;

	for (seat_index = 0; seat_index < definition->unit.seats.count; seat_index++)
	{
		struct unit_seat *seat = TAG_BLOCK_GET_ELEMENT(&definition->unit.seats, seat_index, struct unit_seat);

		if (!pose_name_holds(seat->label, piece))
			continue;
		unit_scripting_enter_vehicle(unit_index, vehicle, seat->label);
		if (object_get(unit_index)->object.parent_object_index == vehicle)
		{
			printf("halo: vehicle pose: player %d in seat %s\n", local, seat->label);
			return;
		}
	}
	printf("halo: vehicle pose: player %d: no %s's seat taken\n", local, piece);
}

static void pose_place(short local, long unit_index)
{
	real_vector3d forward;
	real_point3d at = pose.slot[local];

	forward.i = cosf(pose.yaw);
	forward.j = sinf(pose.yaw);
	forward.k = 0.0f;
	at.z += 0.5f;
	if (object_get(unit_index)->object.parent_object_index != NONE)
		unit_scripting_exit_vehicle(unit_index);
	object_set_position(unit_index, &at, &forward, global_up3d);
	pose_face(local);
	if (pose.vehicle[local] != NONE && object_try_and_get_and_verify_type(pose.vehicle[local], _object_mask_vehicle))
		object_delete(pose.vehicle[local]);
#if HALO_DC_TEST_VEHICLE_POSE == 7
	/* (the second player the first's gunner: no Warthog of its own) */
	if (local == 1 && pose.vehicle[0] != NONE && object_try_and_get_and_verify_type(pose.vehicle[0], _object_mask_vehicle))
	{
		pose.vehicle[local] = NONE;
		pose_seat(local, unit_index, pose.vehicle[0], "gunner");
		return;
	}
#endif
	{
		/* (KINDS 6 and 7: only the first player seated, the others on foot with theirs parked behind, as KIND 1) */
		boolean seated = HALO_DC_TEST_VEHICLE_POSE >= 3 && (HALO_DC_TEST_VEHICLE_POSE < 6 || local == 0);

		pose.vehicle[local] = pose_make_warthog(local, HALO_DC_TEST_VEHICLE_POSE == 2 ? 6.0f : seated ? 0.0f : -12.0f);
		if (pose.vehicle[local] != NONE && seated)
			pose_seat(local, unit_index, pose.vehicle[local], "driver");
	}
}

int halo_dc_test_vehicle_pose_input(int port, short *move_x, short *move_y, short *look_x)
{
	long now = game_time_get();
	short local_index;

	*move_x = *move_y = *look_x = 0;
	if (now < POSE_TICK)
		return -1;
	if (!pose.begun)
	{
		pose.begun = TRUE;
		for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
			pose.unit[local_index] = pose.vehicle[local_index] = NONE;
		pose_slots();
		printf("halo: vehicle pose: begun at tick %ld (kind %d)%s\n", now, HALO_DC_TEST_VEHICLE_POSE,
			pose.known ? "" : ", a slot off the floor");
	}
	if (!pose.known)
		return -1;
	if (pose.placed_tick != now)
	{
		pose.placed_tick = now;
		for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
		{
			long unit_index = pose_unit(local_index);

			if (unit_index == NONE)
				continue;
			if (pose.unit[local_index] != unit_index)
			{
				pose.unit[local_index] = unit_index;
				pose_place(local_index, unit_index);
			}
			if (HALO_DC_TEST_VEHICLE_POSE != 5)
				pose_face(local_index);
			if (HALO_DC_TEST_VEHICLE_POSE == 4 && pose.vehicle[local_index] != NONE &&
				object_try_and_get_and_verify_type(pose.vehicle[local_index], _object_mask_vehicle))
			{
				/* (by the game's own call, which takes the lights off the map with the flag: the flag set
				alone halted in light_connect_to_map, console and Flycast) */
				if (!TEST_FLAG(object_get(pose.vehicle[local_index])->object.flags, _object_invisible_bit))
					object_set_visibility(pose.vehicle[local_index], FALSE);
				if (!TEST_FLAG(object_get(unit_index)->object.flags, _object_invisible_bit))
					object_set_visibility(unit_index, FALSE);
			}
		}
	}
	for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
	{
		long player_index = local_player_get_player_index(local_index);

		if (player_index != NONE && player_get(player_index)->network_player_data.controller_index == port)
		{
			if (HALO_DC_TEST_VEHICLE_POSE == 5 && now >= POSE_TICK + 30)
			{
				*move_y = 32767;
				*look_x = 9000;
			}
			break;
		}
	}
	return 0;
}

#endif
