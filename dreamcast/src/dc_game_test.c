/*
DC_GAME_TEST.C

The bench's test player, past what the controller gives it (build.py
--autofire, --test-vehicle): put into a vehicle of the map, so a vehicle's
frames are measured and seen the same way every run. Against the game's
headers, as its units are.
*/

#include "cseries.h"
#include "objects/objects.h"
#include "units/units.h"
#include "units/unit_definitions.h"
#include "game/players.h"
#include "units/unit_control_data.h"
#include "tag_files/tag_files.h"
#include "tag_files/tag_groups.h"
#include "physics/collisions.h"
#include "cache/cache_files.h" /* (tag_iterator: --test-weapon-every) */
#include "items/weapon_definitions.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void halo_dc_print_queue(const char *format, ...); /* port: dc_bench.c (phase DH's DPQ) */

/* a tag name holding what (lowercase) */
static boolean name_holds(char const *name, char const *what)
{
	char lowered[256];
	int index;

	for (index = 0; name[index] && index < (int)sizeof(lowered) - 1; index++)
		lowered[index] = (char)tolower((unsigned char)name[index]);
	lowered[index] = 0;
	return strstr(lowered, what) != NULL;
}

/* the first local player into the first vehicle whose tag's name holds
which ("warthog", "ghost", "scorpion"), into its first seat that takes
them: TRUE once seated */
int halo_dc_test_enter_vehicle(char const *which)
{
	long player_index = local_player_get_player_index(0);
	long unit_index;
	struct object_iterator iterator;
	struct object_datum *object;

	if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
		return FALSE;
	if (unit_get(unit_index)->object.parent_object_index != NONE)
		return TRUE;
	object_iterator_new(&iterator, _object_mask_vehicle, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		char const *name = tag_get_name(object->definition_index);
		struct unit_definition *definition;
		short seat_index;

		if (!name || !name_holds(name, which))
			continue;
		definition = unit_definition_get(object->definition_index);
		for (seat_index = 0; seat_index < definition->unit.seats.count; seat_index++)
		{
			struct unit_seat *seat = TAG_BLOCK_GET_ELEMENT(&definition->unit.seats, seat_index, struct unit_seat);

			unit_scripting_enter_vehicle(unit_index, iterator.index, seat->label);
			if (unit_get(unit_index)->object.parent_object_index != NONE)
			{
				printf("halo: test: the player is in %s, seat %s\n", name, seat->label);
				return TRUE;
			}
		}
	}
	return FALSE;
}

#if defined(HALO_DC_PROBE_N140_GALLERY) || defined(HALO_DC_PROBE_N153_GALLERY) || defined(HALO_DC_PROBE_N154_GALLERY) || \
	defined(HALO_DC_GT_GALLERY)
#include "dc_bench.h" /* (phase N140's and N153's galleries: dc_n140_flags, dc_n153_flags) */
#endif
#ifdef HALO_DC_FP_SCREENS_TEST
#include "dc_bench.h"
extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
/* DIAGNOSTIC (build.py --fp-screens-test; phase FPS's pictures): from the 600th frame presented, a phase every
FP_SCREENS_TEST_FRAMES, each view's first person drawn with its counter (function A: the assault rifle's 60 rounds)
and heading (function D: the compass's 8 octants) set to a pair of FP_SCREENS_TEST's 12, which between them show
every digit in each place and every octant: view v of N in phase p takes pair (p * N + v) % 12, so 12 / N phases
show them all. The game's time is stopped by the scene (start.txt), so each phase's frame is still; the log says
"halo: gallery: pP (" as a phase begins (bench.py's gallery scenes copy the screenshot after it) and "halo: gallery:
done" after the last. Both today's transparent screens and the opaque ones read these values */
#define FP_SCREENS_TEST_START 600
#define FP_SCREENS_TEST_FRAMES 300
static short const fp_screens_test_pairs[12][2] =
{
	{ 0, 0 }, { 11, 1 }, { 22, 2 }, { 33, 3 }, { 44, 4 }, { 55, 5 }, { 60, 6 }, { 7, 7 }, { 18, 0 }, { 29, 1 },
	{ 36, 2 }, { 49, 3 },
};

real const *halo_dc_fp_screens_test(
	real const *values,
	short local_player_index)
{
	static real out[4][4];
	static long told = -1;
	unsigned long frame = halo_dc_frames_presented;
	long phase, views = main_get_window_count(), phases;
	int pair, k;

	if (frame < FP_SCREENS_TEST_START || local_player_index < 0 || local_player_index >= 4 || !values)
		return values;
	views = views > 0 ? views : 1;
	phases = (12 + views - 1) / views;
	phase = (long)((frame - FP_SCREENS_TEST_START) / FP_SCREENS_TEST_FRAMES);
	if (phase >= phases)
	{
		if (told != phases)
		{
			printf("halo: gallery: done\n");
			told = phases;
		}
		phase = phases - 1;
	}
	else if (phase != told)
	{
		printf("halo: gallery: p%ld (frame %lu)\n", phase, frame);
		told = phase;
	}
	pair = (int)((phase * views + local_player_index) % 12);
	for (k = 0; k < 4; k++)
		out[local_player_index][k] = values[k];
	out[local_player_index][0] = (real)fp_screens_test_pairs[pair][0] / 60.0f;
	out[local_player_index][3] = (real)fp_screens_test_pairs[pair][1] / 8.0f;
	return out[local_player_index];
}
#endif

#ifdef HALO_DC_GALLERY
/* DIAGNOSTIC (build.py --test-gallery PLAN, with --test-weapon): the first-person weapon gallery. PLAN is
NAME:TRIGGER:ZOOM:TICKS,...: from frame 150 each phase holds the right trigger (TRIGGER 1), pulses the zoom button
at its start (ZOOM 1; ZOOM 2 the reload button: phase FPR's reload frames) and runs TICKS game ticks; then the game's
time is stopped for 240 frames (the log says "halo: gallery: NAME" for bench.py's screenshot) and started again. TRUE
while the trigger is to be held; *zoom is the pulse's ZOOM for its frames, else 0 */
int halo_dc_gallery_input(unsigned long frame, int *zoom)
{
	extern unsigned char hs_compile_and_evaluate(const char *expression);
	static char const plan[] = HALO_DC_GALLERY;
	static int phase = -1, trigger = 0, frozen = 0, done = 0, pulse = 0;
	static long phase_start;
	static unsigned long wait_until, zoom_until;
	char const *entry = plan;
	char name[32];
	int index, want_trigger = 0, want_zoom = 0;
	long ticks = 0;

	*zoom = FALSE;
	if (done || frame < 150)
		return FALSE;
	if (frozen && frame >= wait_until)
	{
		hs_compile_and_evaluate("game_speed 1");
		frozen = 0;
		phase++;
		phase_start = -1;
	}
	if (frozen)
		return trigger;
	for (index = 0; index < phase && entry; index++)
	{
		entry = strchr(entry, ',');
		if (entry)
			entry++;
	}
	if (phase < 0)
	{
		phase = 0;
		phase_start = -1;
	}
	if (!entry || !*entry)
	{
		printf("halo: gallery: done\n");
		done = 1;
		return FALSE;
	}
	{
		int length = 0;

		while (entry[length] && entry[length] != ':' && length < (int)sizeof(name) - 1)
		{
			name[length] = entry[length];
			length++;
		}
		name[length] = 0;
		{
			char *end;

			want_trigger = (int)strtol(entry + length + 1, &end, 10);
			want_zoom = (int)strtol(end + 1, &end, 10);
			ticks = strtol(end + 1, &end, 10);
			if (end == entry + length + 1 || ticks <= 0)
			{
				printf("halo: gallery: the plan is not understood at %s\n", entry);
				done = 1;
				return FALSE;
			}
		}
	}
	if (phase_start < 0)
	{
		phase_start = game_time_get();
		printf("halo: gallery: phase %s begins (tick %ld, frame %lu)\n", name, (long)phase_start, frame);
		trigger = want_trigger;
		pulse = want_zoom;
		if (want_zoom)
			zoom_until = frame + 4;
	}
	*zoom = frame < zoom_until ? pulse : 0;
	if (game_time_get() - phase_start >= ticks && frame >= zoom_until)
	{
		printf("halo: gallery: %s (tick %ld, frame %lu, time stopped %s)\n", name, (long)game_time_get(), frame,
			hs_compile_and_evaluate("game_speed 0") ? "done" : "refused");
		frozen = 1;
		wait_until = frame + 240;
	}
	return trigger;
}
#endif

/* DIAGNOSTIC (build.py --test-weapon NAME): the first weapon in the world
whose tag's name holds which into the first local player's hands, its
current one dropped: TRUE once held. (The weapons cheat_all_weapons puts
by the player, or the map's own) */
int halo_dc_test_give_weapon(char const *which)
{
	long player_index = local_player_get_player_index(0);
	long unit_index;
	struct object_iterator iterator;
	struct object_datum *object;
	char what[64];
	int index;

	/* (an underscore for a space, a slash for a backslash: build.py's define holds neither) */
	for (index = 0; which[index] && index < (int)sizeof(what) - 1; index++)
		what[index] = which[index] == '_' ? ' ' : which[index] == '/' ? '\\' : which[index];
	what[index] = 0;
	which = what;
	if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
		return FALSE;
	object_iterator_new(&iterator, _object_mask_weapon, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		char const *name = tag_get_name(object->definition_index);

		if (!name || !name_holds(name, which) || object->object.parent_object_index != NONE)
			continue;
		unit_drop_current_weapon(unit_index, TRUE);
		if (unit_add_weapon_to_inventory(unit_index, iterator.index, TRUE))
		{
			printf("halo: test: the player holds %s\n", name);
			return TRUE;
		}
	}
	return FALSE;
}

/* DIAGNOSTIC (build.py --test-weapon-every NAME; phase N108, the held
needler's scenes): every local player holds a new weapon of the first
weapon tag whose name holds which, made at its feet and readied, its
current weapon dropped and deleted (none left on the floor). TRUE once
every local player holds one */
int halo_dc_test_give_weapon_every(char const *which)
{
	static boolean given[4];
	struct tag_iterator iterator;
	char what[64];
	long tag = NONE, index;
	short local, count = local_player_count();
	int held = 0;

	for (index = 0; which[index] && index < (long)sizeof(what) - 1; index++)
		what[index] = which[index] == '_' ? ' ' : which[index] == '/' ? '\\' : which[index];
	what[index] = 0;
	tag_iterator_new(&iterator, WEAPON_DEFINITION_TAG);
	while ((index = tag_iterator_next(&iterator)) != NONE)
	{
		char const *name = tag_get_name(index);

		if (name && name_holds(name, what))
		{
			tag = index;
			break;
		}
	}
	if (tag == NONE)
		return FALSE;
	for (local = 0; local < count && local < 4; local++)
	{
		long player_index = local_player_get_player_index(local), unit_index, weapon, dropped = NONE;
		struct object_placement_data placement;
		struct unit_datum *unit;

		if (given[local])
		{
			held++;
			continue;
		}
		if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
			continue;
		unit = unit_get(unit_index);
		/* (as --test-weapon: the current one dropped, the new one readied as
		a starting weapon is; the dropped one deleted if the game kept it,
		so none lies about. A drop the weapon refuses now is tried again
		next frame) */
		if (unit->unit.current_weapon_index >= 0)
			dropped = unit->unit.weapon_object_indices[unit->unit.current_weapon_index];
		if (dropped != NONE && !unit_drop_current_weapon(unit_index, TRUE))
			continue;
		if (dropped != NONE && object_try_and_get_and_verify_type(dropped, _object_mask_weapon) &&
			object_get(dropped)->object.parent_object_index == NONE)
		{
			object_delete(dropped);
		}
		object_placement_data_new(&placement, tag, NONE);
		placement.position = unit->object.position;
		weapon = object_new(&placement);
		if (weapon == NONE)
			continue;
		if (!unit_add_weapon_to_inventory(unit_index, weapon, _unit_add_weapon_starting))
		{
			object_delete(weapon);
			continue;
		}
		given[local] = TRUE;
		held++;
	}
	if (held == count)
		printf("halo: test: %d players hold %s\n", held, tag_get_name(tag));
	return held == count;
}

/* DIAGNOSTIC (build.py --test-powerups [UNITS]): the equipment on the floor
(the powerups the game engine placed: the overshield, the camouflage, ammo)
in a row distance units before the first player, 1 apart, facing it: what
they draw */
static struct
{
	real_point3d centre;
	real_vector3d forward;
	boolean placed;
} powerups_row;

int halo_dc_test_place_powerups(real distance)
{
	long player_index = local_player_get_player_index(0);
	struct object_datum *player_unit, *object;
	struct object_iterator iterator;
	real_vector3d forward, across, back;
	int placed = 0;

	if (player_index == NONE || player_get(player_index)->unit_index == NONE)
		return 0;
	player_unit = object_get(player_get(player_index)->unit_index);
	forward = player_unit->object.forward;
	forward.k = 0.0f;
	normalize3d(&forward);
	across.i = -forward.j;
	across.j = forward.i;
	across.k = 0.0f;
	back.i = -forward.i;
	back.j = -forward.j;
	back.k = 0.0f;
	/* (farther than a few units: the overshield alone put that far from
	the player, in the first of eight directions with nothing of the
	structure between them and a floor there, and the player turned to it) */
	if (distance > 5.0f)
	{
		object_iterator_new(&iterator, _object_mask_equipment, 0);
		while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
		{
			char const *name = tag_get_name(object->definition_index);
			real_point3d eye = player_unit->object.position, position;
			real_vector3d toward;
			int direction;

			if (object->object.parent_object_index != NONE || !name || !name_holds(name, "over shield"))
				continue;
			eye.z += 0.6f;
			if (distance > 25.0f)
			{
				eye = object->object.position;
				eye.z += 0.6f;
			}
			for (direction = 0; direction < 24; direction++, distance = direction % 8 ? distance : distance * 0.75f)
			{
				struct collision_result collision;
				real_vector3d sight, down = { 0.0f, 0.0f, -20.0f };
				real_point3d above;

				toward.i = cosf((real)direction * (_pi / 4.0f));
				toward.j = sinf((real)direction * (_pi / 4.0f));
				toward.k = 0.0f;
				sight.i = toward.i * distance;
				sight.j = toward.j * distance;
				sight.k = 0.0f;
				above.x = eye.x + sight.i;
				above.y = eye.y + sight.j;
				above.z = eye.z + 5.0f;
				if (!collision_test_vector(FLAG(_collision_test_structure_bit) |
					FLAG(_collision_test_front_facing_surfaces_bit), &above, &down, NONE, &collision))
					continue;
				position = collision.point;
				position.z += 0.2f;
				/* (the sight from where the far eye would be, on that floor,
				back to the near one: nothing of the structure between) */
				{
					real_point3d far_eye = position;

					far_eye.z += 0.42f;
					sight.i = eye.x - far_eye.x;
					sight.j = eye.y - far_eye.y;
					sight.k = eye.z - far_eye.z;
					if (collision_test_vector(FLAG(_collision_test_structure_bit) |
						FLAG(_collision_test_front_facing_surfaces_bit), &far_eye, &sight, NONE, &collision))
						continue;
				}
				if (distance > 25.0f)
				{
					/* (farther: the player moved, the overshield left where
					the game placed it) */
					real_vector3d back_toward = { -toward.i, -toward.j, 0.0f };
					real_point3d at = object->object.position;

					at.x += toward.i * distance;
					at.y += toward.j * distance;
					at.z = position.z + 0.6f;
					object_set_position(player_get(player_index)->unit_index, &at, &back_toward, global_up3d);
					player_control_set_facing(0, &back_toward);
					printf("halo: test: the player put %.0f units from %s\n", distance, name);
					return 1;
				}
				object_set_position(iterator.index, &position, &toward, global_up3d);
				player_control_set_facing(0, &toward);
				printf("halo: test: %s put %.0f units from the player\n", name, distance);
				return 1;
			}
		}
		return 0;
	}
	/* (the camouflage powerup too, which slayer at Blood Gulch may not
	place: one made at the player for the row) */
	{
		long camouflage = tag_loaded('eqip', "powerups\\active camouflage");
		boolean found = FALSE;

		object_iterator_new(&iterator, _object_mask_equipment, 0);
		while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
			found = found || object->definition_index == camouflage;
		if (camouflage != NONE && !found)
		{
			struct object_placement_data placement;

			object_placement_data_new(&placement, camouflage, NONE);
			placement.position = player_unit->object.position;
			placement.forward = back;
			placement.up = *global_up3d;
			object_new(&placement);
		}
	}
	object_iterator_new(&iterator, _object_mask_equipment, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL && placed < 8)
	{
		real_point3d position;
		real side = ((real)(placed % 2 ? placed + 1 : -placed) * 0.5f);

		if (object->object.parent_object_index != NONE)
			continue;
		position.x = player_unit->object.position.x + forward.i * distance + across.i * side;
		position.y = player_unit->object.position.y + forward.j * distance + across.j * side;
		position.z = player_unit->object.position.z + 0.3f;
		object_set_position(iterator.index, &position, &back, global_up3d);
		printf("halo: test: %s placed before the player\n", tag_get_name(object->definition_index));
		placed++;
	}
	if (placed)
	{
		powerups_row.centre.x = player_unit->object.position.x + forward.i * distance;
		powerups_row.centre.y = player_unit->object.position.y + forward.j * distance;
		powerups_row.centre.z = player_unit->object.position.z + 0.3f;
		powerups_row.forward = forward;
		powerups_row.placed = TRUE;
	}
	return placed;
}

/* DIAGNOSTIC (phase WL, build.py --test-powerups with --wl-tour): stop k of a
walk about the row of powerups: the player put on the floor 3 to 50 units
from the row's centre, straight back or 30 or 60 degrees aside, facing it */
void halo_dc_test_powerups_tour(int stop)
{
	static real const distances[] = { 3.0f, 5.0f, 8.0f, 12.0f, 18.0f, 25.0f, 35.0f, 50.0f };
	static real const angles[] = { 0.0f, 0.52f, -0.52f, 1.05f };
	long player_index = local_player_get_player_index(0);
	real distance = distances[stop % 8], angle = angles[(stop / 8) % 4];
	real c = cosf(angle), s = sinf(angle);
	real_vector3d away, toward, down = { 0.0f, 0.0f, -60.0f };
	real_point3d above, at;
	struct collision_result collision;

	if (!powerups_row.placed || player_index == NONE || player_get(player_index)->unit_index == NONE)
		return;
	away.i = -(powerups_row.forward.i * c - powerups_row.forward.j * s);
	away.j = -(powerups_row.forward.i * s + powerups_row.forward.j * c);
	away.k = 0.0f;
	at.x = powerups_row.centre.x + away.i * distance;
	at.y = powerups_row.centre.y + away.j * distance;
	at.z = powerups_row.centre.z;
	above = at;
	above.z += 30.0f;
	if (collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&above, &down, NONE, &collision))
	{
		at = collision.point;
		at.z += 0.2f;
	}
	toward.i = -away.i;
	toward.j = -away.j;
	toward.k = 0.0f;
	object_set_position(player_get(player_index)->unit_index, &at, &toward, global_up3d);
	toward.k = (powerups_row.centre.z - (at.z + 0.6f)) / distance;
	normalize3d(&toward);
	player_control_set_facing(0, &toward);
	printf("halo: test: powerups tour stop %d: %.0f units, %.0f degrees, at %.1f,%.1f,%.1f\n", stop, distance,
		angle * 57.3f, at.x, at.y, at.z);
}

/* DIAGNOSTIC (build.py --test-king-look): in King of the Hill, each local
player put on the floor 5 units outside the hill's ring, a quarter turn
apart, facing its centre: the boundary in every view (the hill boundary's
pictures, --king-batch's check) */
/* PROBE (build.py --test-walk, phase N37): from frame 120 each local
player's view turns, 30 degrees a second, each a quarter turn from the next
and a little down (N36's --test-turn), while dc_xbox_input.c pushes its
stick forward: the players walk in circles about 4 units across, the tick
census's players in motion (the bench's are otherwise held still) */
#ifdef HALO_DC_TEST_WALK
void halo_dc_test_walk(unsigned long frame)
{
	short local_index;

	if (frame < HALO_DC_TEST_WALK_START)
		return;
	for (local_index = 0; local_index < 4; local_index++)
	{
		real angle = (real)local_index * (_pi / 2.0f) +
			(real)(frame - HALO_DC_TEST_WALK_START) * (_pi / 6.0f) / 30.0f;
		real_vector3d toward;

		if (local_player_get_player_index(local_index) == NONE)
			continue;
		toward.i = cosf(angle);
		toward.j = sinf(angle);
		toward.k = -0.15f;
		normalize3d(&toward);
		player_control_set_facing(local_index, &toward);
	}
}
#endif

#ifdef HALO_DC_TEST_KING_LOOK
extern boolean king_engine_test_hill(real_point3d *centre, real *reach); /* game_engine_king.c */

void halo_dc_test_king_look(void)
{
	real_point3d centre;
	real reach;
	short local_index;

	if (!king_engine_test_hill(&centre, &reach))
	{
		printf("halo: test: no hill\n");
		return;
	}
	for (local_index = 0; local_index < 4; local_index++)
	{
		long player_index = local_player_get_player_index(local_index);
		real angle = (real)local_index * (_pi / 2.0f) + 0.4f;
		real_vector3d toward, down = { 0.0f, 0.0f, -40.0f };
		real_point3d above, at;
		struct collision_result collision;

		if (player_index == NONE || player_get(player_index)->unit_index == NONE)
			continue;
		above.x = centre.x + cosf(angle) * (reach + 5.0f);
		above.y = centre.y + sinf(angle) * (reach + 5.0f);
		above.z = centre.z + 20.0f;
		at = above;
		at.z = centre.z + 0.5f;
		if (collision_test_vector(FLAG(_collision_test_structure_bit) |
			FLAG(_collision_test_front_facing_surfaces_bit), &above, &down, NONE, &collision))
		{
			at = collision.point;
			at.z += 0.2f;
		}
		toward.i = centre.x - at.x;
		toward.j = centre.y - at.y;
		toward.k = 0.0f;
		normalize3d(&toward);
		object_set_position(player_get(player_index)->unit_index, &at, &toward, global_up3d);
		toward.k = -0.25f;
		normalize3d(&toward);
		player_control_set_facing(local_index, &toward);
		printf("halo: test: player %d put at %.1f,%.1f,%.1f facing the hill (centre %.1f,%.1f,%.1f, reach %.1f)\n",
			local_index, at.x, at.y, at.z, centre.x, centre.y, centre.z, reach);
	}
}
#endif

#ifdef HALO_DC_TEST_SIGHTLINE
/* DIAGNOSTIC (build.py --test-sightline PX,PY,PZ,LX,LY,LZ): the first player put on the floor below the point P
(dropped from 20 units above it) and made to face the point L, once, for a scene that holds one view: Blood Gulch's
sightline from the red base's front down the canyon to the blue base, the 1-view target's worst case (the user,
2026-11-03). The game goes on: a real game's other work in the view. More points (six numbers each) are stops of a
walk: the next 60 frames after the one before (the scenery cull's approach pictures). Returns the next stop. */
int halo_dc_test_sightline(int stop)
{
	static const real points[] = { HALO_DC_TEST_SIGHTLINE };
	real const *point = &points[stop * 6];
	real_vector3d toward, down = { 0.0f, 0.0f, -40.0f };
	real_point3d above, at;
	struct collision_result collision;
#ifdef HALO_DC_TEST_SIGHTLINE_ALL
	/* (--test-sightline-all, phase OTA's census: every local player put at the stop, 1.2 units apart, each facing L; the
	turn (--test-turn) then turns each from there) */
	short local_index;

	for (local_index = 0; local_index < 4; local_index++)
	{
	long player_index = local_player_get_player_index(local_index);

	if (player_index == NONE || player_get(player_index)->unit_index == NONE)
		continue;
	above.x = point[0] + 1.2f * (real)(local_index & 1);
	above.y = point[1] + 1.2f * (real)(local_index >> 1);
	above.z = point[2] + 20.0f;
	at.x = above.x;
	at.y = above.y;
	at.z = point[2];
#else
	long player_index = local_player_get_player_index(0);

	if (player_index == NONE || player_get(player_index)->unit_index == NONE)
		return stop;
	above.x = point[0];
	above.y = point[1];
#ifdef HALO_DC_SKY_LOOK
	/* (phase SKV: the sky review's places are under roofs (Carousel's floor glass, beneath the centre's platform): the floor
	found from just above the point) */
	above.z = point[2] + 1.0f;
#else
	above.z = point[2] + 20.0f;
#endif
	at.x = point[0];
	at.y = point[1];
	at.z = point[2];
#endif
	if (collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&above, &down, NONE, &collision))
	{
		at = collision.point;
		at.z += 0.2f;
	}
	toward.i = point[3] - at.x;
	toward.j = point[4] - at.y;
	toward.k = point[5] - (at.z + 0.6f);
	normalize3d(&toward);
	toward.k = 0.0f;
	{
		real_vector3d level = toward;

		normalize3d(&level);
		object_set_position(player_get(player_index)->unit_index, &at, &level, global_up3d);
	}
	toward.i = point[3] - at.x;
	toward.j = point[4] - at.y;
	toward.k = point[5] - (at.z + 0.6f);
	normalize3d(&toward);
#ifdef HALO_DC_TEST_SIGHTLINE_ALL
	player_control_set_facing(local_index, &toward);
	printf("halo: test: sightline: player %d put at %.1f,%.1f,%.1f facing %.1f,%.1f,%.1f (stop %d)\n", (int)local_index, at.x,
		at.y, at.z, point[3], point[4], point[5], stop);
	}
	return stop + 1;
#else
	player_control_set_facing(0, &toward);
	printf("halo: test: sightline: the player put at %.1f,%.1f,%.1f facing %.1f,%.1f,%.1f (stop %d)\n", at.x, at.y, at.z,
		point[3], point[4], point[5], stop);
	return stop + 1;
#endif
}
#endif

#ifdef HALO_DC_TEST_FLAG_LOOK
extern boolean ctf_engine_test_flag(short team_index, real_point3d *at); /* game_engine_ctf.c */

/* PROBE (build.py --test-flag-look DISTANCE, the flag's cost): at frame 150
each local player stands DISTANCE world units from a flag (player 0 and 2
the first team's, 1 and 3 the second's), on the floor, facing the cloth.
Of eight directions about the flag, each player takes the first whose line
from the flag is free of the structure for DISTANCE, a different one for
each player at the same flag; with none free (a base's room), the longest
free line, 0.4 short of the wall. */
#ifdef HALO_DC_TEST_FLAG_TURN
static real_vector3d flag_turn_toward[4];
static boolean flag_turn_set[4];
#endif

void halo_dc_test_flag_look(void)
{
	short local_index;
	short taken[2] = { 0, 0 };

	for (local_index = 0; local_index < 4; local_index++)
	{
		long player_index = local_player_get_player_index(local_index);
		short team = local_index & 1;
		real_point3d flag, from, at;
		real_vector3d toward;
		short direction, pass;
		real best = 0.0f;
		boolean placed = FALSE;

		if (player_index == NONE || player_get(player_index)->unit_index == NONE)
			continue;
		if (!ctf_engine_test_flag(team, &flag))
		{
			printf("halo: test: no flag for team %d\n", team);
			continue;
		}
		from = flag;
		from.z += 0.6f;
		/* (the first pass: a line free for the whole distance; the second, the
		longest free line among the directions not taken) */
		for (pass = 0; pass < 2 && !placed; pass++)
		for (direction = taken[team]; direction < 8 && !placed; direction++)
		{
			real angle = (real)direction * (_pi / 4.0f) + 0.2f;
			real_vector3d out, down = { 0.0f, 0.0f, -4.0f };
			struct collision_result collision;
			real_point3d above;

			out.i = cosf(angle) * (real)HALO_DC_TEST_FLAG_LOOK;
			out.j = sinf(angle) * (real)HALO_DC_TEST_FLAG_LOOK;
			out.k = 0.0f;
			if (collision_test_vector(FLAG(_collision_test_structure_bit) |
				FLAG(_collision_test_front_facing_surfaces_bit), &from, &out, NONE, &collision))
			{
				real free = collision.t * (real)HALO_DC_TEST_FLAG_LOOK - 0.4f;

				if (pass == 0)
				{
					best = MAX(best, free);
					continue;
				}
				if (free < best - 0.01f || free < 0.8f)
					continue;
				out.i *= free / (real)HALO_DC_TEST_FLAG_LOOK;
				out.j *= free / (real)HALO_DC_TEST_FLAG_LOOK;
			}
			above.x = from.x + out.i;
			above.y = from.y + out.j;
			above.z = from.z + 1.0f;
			at = above;
			at.z = flag.z;
			if (collision_test_vector(FLAG(_collision_test_structure_bit) |
				FLAG(_collision_test_front_facing_surfaces_bit), &above, &down, NONE, &collision))
			{
				at = collision.point;
				at.z += 0.2f;
			}
			taken[team] = direction + 1;
			placed = TRUE;
		}
		if (placed)
			printf("halo: test: player %d %.1f from flag %d\n", local_index, distance2d((real_point2d *)&at, (real_point2d *)&flag), team);
		if (!placed)
		{
			printf("halo: test: player %d: no free line %.1f from flag %d\n",
				local_index, (real)HALO_DC_TEST_FLAG_LOOK, team);
			continue;
		}
		toward.i = flag.x - at.x;
		toward.j = flag.y - at.y;
		toward.k = 0.0f;
		normalize3d(&toward);
		object_set_position(player_get(player_index)->unit_index, &at, &toward, global_up3d);
		/* the eye (about 0.6 above the feet) to the cloth (about 0.6 above the flag's origin) */
		toward.i = flag.x - at.x;
		toward.j = flag.y - at.y;
		toward.k = flag.z - at.z;
		normalize3d(&toward);
		player_control_set_facing(local_index, &toward);
#ifdef HALO_DC_TEST_FLAG_TURN
		flag_turn_toward[local_index] = toward;
		flag_turn_set[local_index] = TRUE;
#endif
		printf("halo: test: player %d put at %.1f,%.1f,%.1f facing flag %d (%.1f,%.1f,%.1f)\n",
			local_index, at.x, at.y, at.z, team, flag.x, flag.y, flag.z);
	}
}
#endif

/* DIAGNOSTIC (build.py --test-flag-turn, phase NAV, with --test-flag-look): the players stand still, as
--test-flag-look puts them, each facing its flag; from frame 150 the view is held, 120 frames each, at 125, 140,
155, 170 and 185 degrees about from its flag (the other team's flag, 286 m away at Blood Gulch, comes from the
left edge across the view to the right: 15 degrees a step), for the nav point's pictures: the marker and its
readout as the view turns. "pose N" is said once the pose has been held 40 frames */
#ifdef HALO_DC_TEST_FLAG_TURN
void halo_dc_test_flag_turn(unsigned long frame)
{
	enum { FLAG_TURN_HOLD = 120, FLAG_TURN_POSES = 5 };
	static float const degrees[FLAG_TURN_POSES] = { 125.0f, 140.0f, 155.0f, 170.0f, 185.0f };
	static long said = -1;
	short local_index;
	long pose;
	real angle;

	if (frame < 151)
		return;
	/* (HALO_DC_TEST_FLAG_TURN 1: the poses in turn; 2 to 6: that pose, 1 to 5, held) */
	pose = HALO_DC_TEST_FLAG_TURN >= 2 ? (long)HALO_DC_TEST_FLAG_TURN - 2 : (long)((frame - 151) / FLAG_TURN_HOLD);
	if (pose > FLAG_TURN_POSES - 1)
		pose = FLAG_TURN_POSES - 1;
	angle = degrees[pose] * _pi / 180.0f;
	for (local_index = 0; local_index < 4; local_index++)
	{
		real_vector3d toward;

		if (!flag_turn_set[local_index] || local_player_get_player_index(local_index) == NONE)
			continue;
		toward.i = flag_turn_toward[local_index].i * cosf(angle) - flag_turn_toward[local_index].j * sinf(angle);
		toward.j = flag_turn_toward[local_index].i * sinf(angle) + flag_turn_toward[local_index].j * cosf(angle);
		toward.k = flag_turn_toward[local_index].k;
		normalize3d(&toward);
		player_control_set_facing(local_index, &toward);
	}
	if (HALO_DC_TEST_FLAG_TURN < 2 && frame - 151 - (unsigned long)pose * FLAG_TURN_HOLD >= 40 && pose != said)
	{
		said = pose;
		printf("halo: test: flag turn: pose %ld (%.0f degrees)\n", pose, degrees[pose]);
	}
}
#endif

/* PROBE (build.py --test-fight, phase N40): the local players fight each
other, by the game's clock (its ticks, so the model's longer frames play
the same fight): from tick 240 each life is put on a ring 6 units across
the middle of the map (Blood Gulch's, 70, -120: a slot a player, a quarter
turn apart, facing its centre), then walks at the nearest living enemy and
strafes, its view on the enemy's centre with a few degrees' sway (some
rounds land on the ground), the trigger held in bursts (46 ticks in 66),
a grenade every 7 s and the melee when close. The game does the rest: the
damage, the deaths, the bodies and dropped weapons, the respawns (and the
next life is put on the ring again). HALO_DC_TEST_FIGHT 2: the same walk
and aim, nothing fired (the control: the views without the fight) */
#ifdef HALO_DC_TEST_FIGHT
#include "game/game_engine.h"
#include "game/cheats.h"
#include "effects/particles.h"
#ifdef HALO_DC_PROBE_HV_EYES
/* PROBE (phase N169): each local player's camera every 15 ticks with its life's state, for HV's coverage of the fight
(dreamcast/tools/hv_fight_eyes.py reads it against the map's HVIS and eye region) */
#include "camera/observer.h"
#include "units/bipeds.h"
#endif

#define FIGHT_FIRST_TICK 240
#define FIGHT_RING 6.0f
#define FIGHT_MEASURE_TICKS 270
#define FIGHT_REPORT_TICKS 300
#define FIGHT_NETWORK_PLAYERS 16
/* (phase FL: the separation, in units, a player holds from its target: the ring's slots are 4.24 and 6 apart) */
#define FIGHT_HOLD_NEAR 3.3f
#define FIGHT_HOLD_FAR 6.8f
/* (phase PC: the aim's pitch, inside player_control.c's +-85.5 degrees with room for float error) */
#define FIGHT_PITCH_LIMIT (85.0f * (_pi / 180.0f))

static struct
{
	boolean begun;
	unsigned long frame; /* the frame the plan is for */
	long unit[MAXIMUM_LOCAL_PLAYERS]; /* each local player's life, once put on the ring */
	/* (phase NH: in a network game, every player's life the host has put on the ring, by the player's absolute
	index: the host places the other machines' players too, as their machine places them) */
	long network_unit[FIGHT_NETWORK_PLAYERS];
	boolean network;
	short move_x[MAXIMUM_LOCAL_PLAYERS], move_y[MAXIMUM_LOCAL_PLAYERS];
	int buttons[MAXIMUM_LOCAL_PLAYERS];
	short views; /* (the local players, at the fight's start: phase FL) */
	long lives, deaths, grenades, melees, fire_frames;
	long pitch_held; /* (phase PC: ticks a player's aim was held at the look limit) */
	long next_report;
	/* the ring's centre: Blood Gulch's middle (70, -120), the floor sought
	down from z 20; with HALO_DC_TEST_FIGHT_AT_SPAWN (phase N43, any map)
	the first local player's place at tick 240, the floor sought down from
	1.5 above it, under the room's ceiling */
	real centre_x, centre_y, floor_from, floor_depth, yaw; /* (yaw: degrees, phase FL) */
	long measure; /* (PROBE HALO_DC_PROBE_FIGHT_MEASURE: the candidate in turn) */
} fight = { .centre_x = 70.0f, .centre_y = -120.0f, .floor_from = 20.0f, .floor_depth = 60.0f };

/* the floor below (x, y): the structure's first surface down from the
ring's floor_from */
static boolean fight_floor(real x, real y, real *floor)
{
	struct collision_result collision;
	real_point3d point;
	real_vector3d down;

	point.x = x;
	point.y = y;
	point.z = fight.floor_from;
	down.i = 0.0f;
	down.j = 0.0f;
	down.k = -fight.floor_depth;
	if (!collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&point, &down, NONE, &collision))
		return FALSE;
	*floor = collision.point.z;
	return TRUE;
}

/* (a slot on the ring: the local player's index, or in a network game the player's absolute index, so that every
machine's players take a slot of their own; a local player's view faces the centre too)
(phase FL, 2026-11-26: the formation's place and turn are the map's, dreamcast/bench/fight_spots.json: HALO_DC_TEST_FIGHT_YAW
turns the ring by that many degrees from phase N40's, and HALO_DC_TEST_FIGHT_RECT puts the four slots on a hall-shaped
rectangle, 6 along the hall by 3 across, the hall's direction the yaw; at two views the two players take opposite slots
of the ring (6 apart), not neighbours (4.2 apart): each local view count's distance is the same on every map) */
/* (phase FL: ticks a dead player waits to respawn in a fight, on every map: 30 = 1 s; 0 the game's own wait) */
#ifndef HALO_DC_TEST_FIGHT_RESPAWN
#define HALO_DC_TEST_FIGHT_RESPAWN 30
#endif
#ifndef HALO_DC_TEST_FIGHT_YAW
#define HALO_DC_TEST_FIGHT_YAW 0.0f
#endif
static void fight_place(short slot, short local_index, long unit_index)
{
	/* (four places a turn of the ring; phase PC: slots 4 and up a fraction of a quarter on, so that a network game's
	fifth to sixteenth players are not put on the first four's places, stacked: slots 0-3 unchanged) */
	real angle, floor;
	real_point3d position;
	real_vector3d forward, facing;
	real yaw = fight.yaw * (_pi / 180.0f);

	if (!fight.network && fight.views == 2)
		slot *= 2;
#ifdef HALO_DC_TEST_FIGHT_RECT
	if (!fight.network)
	{
		/* (local x along the hall: slot 0 and 2 at its near end, 1 and 3 at its far end, so that the nearest enemy is
		the opposite end's: teams alternate, p0 and p2 are teammates) */
		static const real across[4][2] = { { -3.0f, -1.5f }, { 3.0f, -1.5f }, { -3.0f, 1.5f }, { 3.0f, 1.5f } };
		real lx = across[slot & 3][0], ly = across[slot & 3][1];

		position.x = fight.centre_x + lx * cosf(yaw) - ly * sinf(yaw);
		position.y = fight.centre_y + lx * sinf(yaw) + ly * cosf(yaw);
		forward.i = -(lx * cosf(yaw) - ly * sinf(yaw));
		forward.j = -(lx * sinf(yaw) + ly * cosf(yaw));
		/* (a unit vector, as the game checks every unit's facing: the ring's is one already) */
		{
			real length = sqrtf(forward.i * forward.i + forward.j * forward.j);

			forward.i /= length;
			forward.j /= length;
		}
	}
	else
#endif
	{
		angle = yaw + (real)(slot & 3) * (_pi / 2.0f) + _pi / 4.0f + (real)((slot >> 2) & 3) * (_pi / 8.0f);
		position.x = fight.centre_x + cosf(angle) * FIGHT_RING * 0.5f;
		position.y = fight.centre_y + sinf(angle) * FIGHT_RING * 0.5f;
		forward.i = -cosf(angle);
		forward.j = -sinf(angle);
	}
	if (!fight_floor(position.x, position.y, &floor))
		return;
	position.z = floor + 0.6f;
	forward.k = 0.0f;
	object_set_position(unit_index, &position, &forward, global_up3d);
	facing = forward;
	if (local_index != NONE)
		player_control_set_facing(local_index, &facing);
}

/* the fight's state in the log every 10 s of game time: the lives, the
deaths, what lies about (bodies, weapons, projectiles in flight), and a
hash of the players' places (two runs of one build print the same) */
static void fight_report(long now)
{
	struct object_iterator iterator;
	struct object_datum *object;
	unsigned long hash = 2166136261UL;
	int bipeds = 0, weapons = 0, projectiles = 0, equipment = 0, all = 0;
	short local_index;

	object_iterator_new(&iterator, _object_mask_biped | _object_mask_weapon | _object_mask_projectile |
		_object_mask_equipment, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		switch (object->object.type)
		{
		case _object_type_biped: bipeds++; break;
		case _object_type_weapon: if (object->object.parent_object_index == NONE) weapons++; break;
		case _object_type_projectile: projectiles++; break;
		case _object_type_equipment: equipment++; break;
		}
		all++;
	}
	for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
	{
		long player_index = local_player_get_player_index(local_index), unit_index;
		unsigned long words[3];
		int word;

		if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
		{
			hash = (hash ^ 0xFFu) * 16777619UL;
			continue;
		}
		memcpy(words, &object_get(unit_index)->object.position, sizeof(words));
		for (word = 0; word < 3; word++)
			hash = (hash ^ words[word]) * 16777619UL;
	}
	halo_dc_print_queue("halo: fight: tick=%ld lives=%ld deaths=%ld grenades=%ld melees=%ld fire_frames=%ld bipeds=%d "
		"floor_weapons=%d projectiles=%d equipment=%d hash=%08lx\n", now, fight.lives, fight.deaths, fight.grenades,
		fight.melees, fight.fire_frames, bipeds, weapons, projectiles, equipment, hash);
	(void)all;
}

/* what lies alive by its tag (a particle's, a contrail's, an effect's, a
light's definition is the long at 4 in each datum, a particle system's at
8, a decal's at 44): its count, and for the particles (kind 1) and the
decals (2) their age and life (s), and how many particles hang off an object */
static void fight_census(char const *what, struct data_array *data, int offset, int kind)
{
	struct { long definition; int count, attached; real age, life; } rows[32];
	struct data_iterator iterator;
	char *datum;
	int count = 0, row, all = 0;

	if (!data)
		return;
	data_iterator_new(&iterator, data);
	while ((datum = (char *)data_iterator_next(&iterator)) != NULL)
	{
		long definition = *(long *)(datum + offset);

		all++;
		for (row = 0; row < count && rows[row].definition != definition; row++)
			;
		if (row == count)
		{
			if (count == (int)NUMBEROF(rows))
				continue;
			rows[count].definition = definition;
			rows[count].count = rows[count].attached = 0;
			rows[count].age = rows[count].life = 0.0f;
			count++;
		}
		rows[row].count++;
		if (kind == 2)
		{
			/* (the decal's creation tick at 20, its life at 28) */
			rows[row].age += (real)(game_time_get() - *(long *)(datum + 20)) / 30.0f;
			rows[row].life += *(real *)(datum + 28);
		}
		if (kind == 1)
		{
			struct particle_datum *particle = (struct particle_datum *)datum;

			rows[row].age += particle->age;
			rows[row].life += particle->lifespan;
			if (particle->object_index != NONE)
				rows[row].attached++;
		}
	}
	halo_dc_print_queue("halo: fight: %s %d:", what, all);
	for (row = 0; row < count; row++)
	{
		char const *name = rows[row].definition != NONE ? tag_get_name(rows[row].definition) : NULL;
		char const *last = name ? strrchr(name, '\\') : NULL;

		if (kind)
			halo_dc_print_queue(" %s=%d(%d on,%.1f/%.1fs)", last ? last + 1 : name ? name : "?", rows[row].count,
				rows[row].attached, (double)(rows[row].age / rows[row].count), (double)(rows[row].life / rows[row].count));
		else
			halo_dc_print_queue(" %s=%d", last ? last + 1 : name ? name : "?", rows[row].count);
	}
	halo_dc_print_queue("\n");
}

#ifdef HALO_DC_FIGHT_FREEZE
static boolean fight_frozen;
#endif

static void fight_plan(long now)
{
	short local_index;
	long t = now - FIGHT_FIRST_TICK;
	boolean teams = game_engine_has_teams();

#ifdef HALO_DC_PROBE_FIGHT_MEASURE
	{
		/* PROBE (phase FL, build.py --probe-define HALO_DC_PROBE_FIGHT_MEASURE, with src/fight_measure_list.h: {x, y, z, yaw}
		a candidate spot): the fight moved to each candidate in turn, FIGHT_MEASURE_TICKS a candidate, the bench's windows
		read against the "measure:" lines' frames (the structure each spot's views draw) */
		static const real candidates[][4] = {
#include "fight_measure_list.h"
		};
		long count = (long)(sizeof(candidates) / sizeof(candidates[0])), index = t / FIGHT_MEASURE_TICKS;

		if (index >= count)
			index = count - 1;
		if (t >= 0 && index != fight.measure)
		{
			short local;

			fight.measure = index;
			fight.centre_x = candidates[index][0];
			fight.centre_y = candidates[index][1];
			fight.floor_from = candidates[index][2] + 1.5f;
			fight.yaw = candidates[index][3];
			printf("halo: measure: candidate %ld at %.2f,%.2f,%.2f yaw %.1f tick %ld frame %lu\n", index, (double)candidates[index][0],
				(double)candidates[index][1], (double)candidates[index][2], (double)candidates[index][3], now, (unsigned long)fight.frame);
			for (local = 0; local < MAXIMUM_LOCAL_PLAYERS; local++)
			{
				long player_index = local_player_get_player_index(local);

				if (player_index != NONE && player_get(player_index)->unit_index != NONE)
					fight_place(local, local, player_get(player_index)->unit_index);
			}
		}
	}
#endif

	if (fight.network && game_connection() == _game_connection_network_server)
	{
		/* (phase NH: the host puts the other machines' players' new lives on the ring too, each in its own slot) */
		struct data_iterator iterator;
		struct player_datum *player;

		data_iterator_new(&iterator, player_data);
		while ((player = data_iterator_next(&iterator)) != NULL)
		{
			short absolute = (short)DATUM_INDEX_TO_ABSOLUTE_INDEX(iterator.datum_index);

			if (player->local_player_index != NONE || absolute >= FIGHT_NETWORK_PLAYERS)
				continue;
			if (player->unit_index != NONE && player->unit_index != fight.network_unit[absolute])
			{
				fight_place(absolute, NONE, player->unit_index);
				fight.lives++;
			}
			else if (player->unit_index == NONE && fight.network_unit[absolute] != NONE)
				fight.deaths++;
			fight.network_unit[absolute] = player->unit_index;
		}
	}
	for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
	{
		long player_index = local_player_get_player_index(local_index), unit_index, target = NONE;
		struct player_datum *player;
		real_point3d eye, aim;
		real_vector3d toward;
		real best = 1.0e9f, distance, yaw, pitch;
		short other;
		int was = fight.buttons[local_index];

		fight.move_x[local_index] = 0;
		fight.move_y[local_index] = 0;
		fight.buttons[local_index] = 0;
		if (player_index == NONE)
			continue;
		player = player_get(player_index);
		unit_index = player->unit_index;
#ifdef HALO_DC_PROBE_HV_EYES
		if (!(now % 15))
		{
			struct observer_result const *camera = observer_get_camera(local_index);
			char state = 'f';
			real_point3d origin = { 0.0f, 0.0f, 0.0f };
			int airborne_ticks = 0;

			if (unit_index == NONE || !object_try_and_get(unit_index))
				state = 'd';
			else
			{
				struct biped_datum *biped = biped_try_and_get(unit_index);

				object_get_origin(unit_index, &origin);
				if (object_get(unit_index)->object.parent_object_index != NONE)
					state = 'v';
				else if (biped && TEST_FLAG(biped->biped.flags, _biped_airborne_bit))
					state = 'a';
				if (biped)
					airborne_ticks = biped->biped.airborne_ticks;
			}
			if (camera)
				printf("halo: hv eye: %ld %d %.3f %.3f %.3f %c %.3f %.3f %.3f %d\n", now, local_index,
					(double)camera->position.x, (double)camera->position.y, (double)camera->position.z, state,
					(double)origin.x, (double)origin.y, (double)origin.z, airborne_ticks);
		}
#endif
		if (unit_index == NONE)
		{
			if (fight.unit[local_index] != NONE)
			{
				fight.deaths++;
#ifdef HALO_DC_GT_GALLERY
				printf("halo: gt death: tick=%ld view=%d\n", now, (int)local_index); /* (phase GT's B: the freeze to picture) */
#endif
			}
			fight.unit[local_index] = NONE;
#if HALO_DC_TEST_FIGHT_RESPAWN > 0
			/* (phase FL, 2026-11-26: a dead player's view is the death camera, still and almost free to draw (structure
			0.01 ms), and the game's own respawn wait (150 ticks and up) left Longest's and Damnation's views on it for most
			of the window: the same short wait on every map keeps the views live and the deaths in the fight) */
			if (!fight.network && player->respawn_timer > HALO_DC_TEST_FIGHT_RESPAWN)
				player->respawn_timer = HALO_DC_TEST_FIGHT_RESPAWN;
#endif
			continue;
		}
		if (unit_index != fight.unit[local_index])
		{
			/* (a new life: on the ring, this frame) */
			fight_place(fight.network ? (short)DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index) : local_index, local_index,
				unit_index);
			fight.unit[local_index] = unit_index;
			fight.lives++;
			continue;
		}
		eye = object_get(unit_index)->object.bounding_sphere_center;
		eye.z += 0.25f;
		if (fight.network)
		{
			/* (phase NH: in a network game, the nearest living enemy of every machine's players) */
			struct data_iterator iterator;
			struct player_datum *other_player;

			data_iterator_new(&iterator, player_data);
			while ((other_player = data_iterator_next(&iterator)) != NULL)
			{
				real_point3d const *at;
				real dx, dy;

				if (iterator.datum_index == player_index || other_player->unit_index == NONE)
					continue;
				if (teams && other_player->team_index == player->team_index)
					continue;
				at = &object_get(other_player->unit_index)->object.bounding_sphere_center;
				dx = at->x - eye.x;
				dy = at->y - eye.y;
				if (dx * dx + dy * dy < best)
				{
					best = dx * dx + dy * dy;
					target = other_player->unit_index;
				}
			}
		}
		for (other = 0; !fight.network && other < MAXIMUM_LOCAL_PLAYERS; other++)
		{
			long other_player = local_player_get_player_index(other), other_unit;
			real_point3d const *at;
			real dx, dy;

			if (other == local_index || other_player == NONE ||
				(other_unit = player_get(other_player)->unit_index) == NONE || other_unit != fight.unit[other])
				continue;
			if (teams && player_get(other_player)->team_index == player->team_index)
				continue;
			at = &object_get(other_unit)->object.bounding_sphere_center;
			dx = at->x - eye.x;
			dy = at->y - eye.y;
			if (dx * dx + dy * dy < best)
			{
				best = dx * dx + dy * dy;
				target = other_unit;
			}
		}
		if (target == NONE)
		{
#ifdef HALO_DC_TEST_FIGHT_SOLO
			/* (--test-fight-solo, phase N56: nobody to fight, so the ground
			6 units ahead, about the ring's middle, the fight's rhythm kept) */
			real dx = fight.centre_x - eye.x, dy = fight.centre_y - eye.y;
			real away = sqrtf(dx * dx + dy * dy);

			aim.x = away > 0.1f ? eye.x + dx / away * 6.0f : eye.x + 6.0f;
			aim.y = away > 0.1f ? eye.y + dy / away * 6.0f : eye.y;
			aim.z = eye.z - 1.6f;
			best = 25.0f;
#else
			/* (nobody to fight: to the middle) */
			aim.x = fight.centre_x;
			aim.y = fight.centre_y;
			aim.z = eye.z;
			best = 0.0f;
#endif
		}
		else
			aim = object_get(target)->object.bounding_sphere_center;
		distance = sqrtf(best);
		yaw = atan2f(aim.y - eye.y, aim.x - eye.x) + 0.05f * sinf((real)t * 0.21f + (real)local_index * 1.7f);
		pitch = atan2f(aim.z - eye.z, distance > 0.1f ? distance : 0.1f) +
			0.03f * sinf((real)t * 0.17f + (real)local_index);
		/* (phase PC: held within the game's look limit, as a stick's input is (player_control.c pins the pitch to
		+-85.5 degrees and asserts it); an enemy nearly straight above or below, two players stacked, gave a pitch past
		it, which player_control_set_facing keeps and the next player_control_modify_desired_angles halted on) */
		if (pitch > FIGHT_PITCH_LIMIT || pitch < -FIGHT_PITCH_LIMIT)
		{
			if (fight.pitch_held < 8)
				printf("halo: fight: aim held at the look limit (tick %ld, player %d, pitch %.1f, %.2f below/above "
					"%.3f away)\n", (long)t, (int)local_index, pitch * (180.0f / _pi), aim.z - eye.z, distance);
			fight.pitch_held++;
			pitch = pitch > 0.0f ? FIGHT_PITCH_LIMIT : -FIGHT_PITCH_LIMIT;
		}
		toward.i = cosf(yaw) * cosf(pitch);
		toward.j = sinf(yaw) * cosf(pitch);
		toward.k = sinf(pitch);
		player_control_set_facing(local_index, &toward);
#ifndef HALO_DC_TEST_FIGHT_SOLO
		if (target == NONE)
		{
			fight.move_y[local_index] = 16000;
			continue;
		}
#endif
#ifdef HALO_DC_TEST_FIGHT_WALKIN
		/* (--test-fight-walkin: phase N40's fight, the players walking in on the nearest enemy and the melee when
		close) */
		fight.move_y[local_index] = distance > 5.0f ? 22000 : distance < 2.5f ? -12000 : 0;
#else
		/* (phase FL, 2026-11-26: the engagement distance held the same on every map: a player stands on its ring
		slot, 4.2 units from the next slot and 6 from the opposite, and strafes; it steps back toward the ring only
		when the strafing or a push has taken it past FIGHT_HOLD_FAR or inside FIGHT_HOLD_NEAR of its enemy) */
		fight.move_y[local_index] = distance > FIGHT_HOLD_FAR ? 22000 : distance < FIGHT_HOLD_NEAR ? -12000 : 0;
#endif
		fight.move_x[local_index] = ((t / 45 + local_index) & 1) ? 18000 : -18000;
#if HALO_DC_TEST_FIGHT == 1
		/* PROBE (phase N164, an internal note; never a play build): the combat split into its parts,
		HALO_DC_PROBE_N164_NOFIRE the trigger never held (grenades only), HALO_DC_PROBE_N164_NOGREN no grenade thrown */
#ifndef HALO_DC_PROBE_N164_NOFIRE
		if ((t + local_index * 17) % 66 < 46)
		{
			fight.buttons[local_index] |= 1;
			fight.fire_frames++;
		}
#endif
#ifndef HALO_DC_PROBE_N164_NOGREN
		if ((t + local_index * 53) % 210 < 8 && distance > 4.0f)
		{
			fight.buttons[local_index] |= 2;
			if (!(was & 2))
				fight.grenades++;
		}
#endif
#ifdef HALO_DC_TEST_FIGHT_WALKIN
		if (distance < 1.6f && (t + local_index * 7) % 30 < 6)
		{
			fight.buttons[local_index] |= 4;
			if (!(was & 4))
				fight.melees++;
		}
#endif
#else
		(void)was;
#endif
	}
}

#ifdef HALO_DC_FIGHT_SKIP
/* PROBE (build.py --fight-skip BITS): whether a particle's or a decal's tag
is a part of a shot the build leaves out (1 the casings, 2 the muzzle
flash's sprites, 4 the smoke, 32 the fight's decals: the bullet holes, the
blood, the grenades' char), by its name, kept for each tag */
int halo_dc_fight_skip_tag(long definition_index, int decal)
{
	static struct { long definition; int skip; } seen[64];
	static int seen_count;
	char const *name;
	int index, skip = FALSE;

	for (index = 0; index < seen_count; index++)
	{
		if (seen[index].definition == definition_index)
			return seen[index].skip;
	}
	name = definition_index != NONE ? tag_get_name(definition_index) : NULL;
	if (name && decal)
		skip = (HALO_DC_FIGHT_SKIP & 32) && (name_holds(name, "dirt") || name_holds(name, "blood") ||
			name_holds(name, "char"));
	else if (name)
		skip = ((HALO_DC_FIGHT_SKIP & 1) && name_holds(name, "casing")) ||
			((HALO_DC_FIGHT_SKIP & 2) && name_holds(name, "flash h ar")) ||
			((HALO_DC_FIGHT_SKIP & 4) && name_holds(name, "smoke h"));
	if (seen_count < (int)NUMBEROF(seen))
	{
		seen[seen_count].definition = definition_index;
		seen[seen_count].skip = skip;
		seen_count++;
	}
	if (skip)
		printf("halo: fight: left out: %s\n", name);
	return skip;
}

/* (64: a casing, its life a quarter: particles.c) */
int halo_dc_fight_casing(long definition_index)
{
	static long casing = NONE, other = NONE;
	char const *name;

	if (definition_index == casing)
		return TRUE;
	if (definition_index == other || definition_index == NONE)
		return FALSE;
	name = tag_get_name(definition_index);
	if (name && name_holds(name, "casing"))
		casing = definition_index;
	else
		other = definition_index;
	return definition_index == casing;
}

#if HALO_DC_FIGHT_SKIP & 8
/* (8: the weapons' lights kept dark: their function value read as 0 while
the scene's lights are made, the linker's --wrap: object_lights.c as it is) */
static boolean fight_in_lights;
void __real_lights_preprocess_scene(void);
boolean __real_object_get_function_value(long object_index, short function_index, real *value);

void __wrap_lights_preprocess_scene(void)
{
	fight_in_lights = TRUE;
	__real_lights_preprocess_scene();
	fight_in_lights = FALSE;
}

boolean __wrap_object_get_function_value(long object_index, short function_index, real *value)
{
	boolean result = __real_object_get_function_value(object_index, function_index, value);

	if (fight_in_lights && object_get(object_index)->object.type == _object_type_weapon)
		*value = 0.0f;
	return result;
}
#endif
#endif

/* what is alive (the effects census's counts, --effects-census): 0 decals,
1 particles, 2 contrails, 3 effects, 4 particle systems, 5 their particles */
unsigned long halo_dc_fight_alive(int which)
{
	extern struct data_array *global_decal_data, *particle_data, *contrail_data, *effect_data, *particle_systems,
		*system_particles;
	struct data_array *const arrays[6] = {global_decal_data, particle_data, contrail_data, effect_data,
		particle_systems, system_particles};

	return which >= 0 && which < 6 && arrays[which] ? (unsigned long)arrays[which]->actual_count : 0;
}

/* each input poll (dc_xbox_input.c): the port's player's stick, and its
buttons (1 the trigger, 2 a grenade, 4 the melee); -1 before the fight */
int halo_dc_test_fight_input(int port, unsigned long frame, short *move_x, short *move_y)
{
	long now = game_time_get();
	short local_index;

	if (!fight.begun)
	{
		if (now < FIGHT_FIRST_TICK)
			return -1;
		for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
			fight.unit[local_index] = NONE;
		for (local_index = 0; local_index < FIGHT_NETWORK_PLAYERS; local_index++)
			fight.network_unit[local_index] = NONE;
		fight.views = local_player_count();
		fight.yaw = HALO_DC_TEST_FIGHT_YAW;
		fight.measure = -1;
		fight.network = game_connection() == _game_connection_network_server ||
			game_connection() == _game_connection_network_client;
		/* (the effects' random numbers, seeded from the clock at boot, from
		a constant: the game's own are 0xDEADBEEF's already, and the
		effects then repeat run to run too) */
		*get_global_local_random_seed_address() = 0x4E40F16Au;
		/* (the players' grenades and reserve ammunition never run dry, and an energy weapon does not age: without
		it the four ran out part-way through the fight, between ticks 840 and 1140 on Carousel, and the fight
		the discs measure stopped firing) */
		cheat.infinite_ammo = TRUE;
#ifdef HALO_DC_PROBE_N164_DEATHLESS
		/* PROBE (phase N164; never a play build): nobody dies (shields and the flare still go): no bodies, drops or
		respawns, so the combat's deaths split from its shots */
		cheat.deathless_player = TRUE;
#endif
#ifdef HALO_DC_TEST_FIGHT_AT_SPAWN
		{
			long first = local_player_get_player_index(0), unit_index;

			if (fight.network)
			{
				/* (phase NH: in a network game every machine's ring at the same place: the first player's in the
				game, the host's first, whose place every machine has) */
				struct data_iterator iterator;
				struct player_datum *player;

				data_iterator_new(&iterator, player_data);
				while ((player = data_iterator_next(&iterator)) != NULL && player->unit_index == NONE)
					;
				first = player ? iterator.datum_index : NONE;
			}

			if (first != NONE && (unit_index = player_get(first)->unit_index) != NONE)
			{
				real_point3d const *at = &object_get(unit_index)->object.position;

				fight.centre_x = at->x;
				fight.centre_y = at->y;
				fight.floor_from = at->z + 1.5f;
				fight.floor_depth = 8.0f;
			}
			printf("halo: fight: the ring at the first player's place %.2f %.2f, floor from %.2f\n",
				(double)fight.centre_x, (double)fight.centre_y, (double)fight.floor_from);
		}
#endif
#ifdef HALO_DC_TEST_FIGHT_AT
		{
			/* (PROBE, phase MX, build.py --test-fight-at X,Y,Z: the ring at a census's place, the floor sought from 1.5
			above it) */
			static const real at[3] = { HALO_DC_TEST_FIGHT_AT };

			fight.centre_x = at[0];
			fight.centre_y = at[1];
			fight.floor_from = at[2] + 1.5f;
			fight.floor_depth = 8.0f;
			printf("halo: fight: the ring at %.2f %.2f, floor from %.2f\n", (double)fight.centre_x,
				(double)fight.centre_y, (double)fight.floor_from);
		}
#endif
		fight.begun = TRUE;
		fight.frame = frame + 1;
		fight.next_report = now + FIGHT_REPORT_TICKS;
		printf("halo: fight: begun at tick %ld, frame %lu, teams %d\n", now, frame, (int)game_engine_has_teams());
	}
	if (fight.frame != frame)
	{
		fight.frame = frame;
#ifdef HALO_DC_FIGHT_FREEZE
		/* (phase N42, build.py --fight-freeze TICK: the game's time stopped at a tick, not at a count of calls
		as start.txt's delay: two runs show the same frame) */
		if (now >= HALO_DC_FIGHT_FREEZE && !fight_frozen)
		{
			extern unsigned char hs_compile_and_evaluate(const char *expression);

			fight_frozen = TRUE;
			printf("halo: fight: time stopped at tick %ld, frame %lu (%s)\n", now, frame,
				hs_compile_and_evaluate("game_speed 0") ? "done" : "refused");
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_PROBE_N153_GALLERY)
		/* PROBE (phase N153's picture check, dc_bench.h; never a play build): the frozen fight shown with the trim off,
		on (HT-L's mask), off, on (HT's draw-time box), CR, N153_GALLERY_HOLD frames each from 90 frames after the stop, and "halo: gallery: gK (" as each
		begins (bench.py's -n153g- scenes copy the screenshot after it): one program, one frozen frame, so the pictures
		differ only by the trim */
		if (fight_frozen)
		{
			static unsigned int const states[] = { 0, DC_N153_TRIM_MASK, 0, DC_N153_TRIM, DC_N153_COMPOSITE_HALF_RATE };
			static unsigned long frozen_at;
			static long told = -1;
			long phase;

#define N153_GALLERY_HOLD 240
			if (!frozen_at)
				frozen_at = frame;
			if (frame >= frozen_at + 90)
			{
				phase = (long)((frame - frozen_at - 90) / N153_GALLERY_HOLD);
				if (phase >= (long)(sizeof(states) / sizeof(states[0])))
				{
					dc_n153_flags = 0;
					if (told != 1000)
					{
						printf("halo: gallery: done\n");
						told = 1000;
					}
				}
				else if (phase != told)
				{
					dc_n153_flags = states[phase];
					printf("halo: gallery: g%ld (frame %lu flags %x)\n", phase, frame, states[phase]);
					told = phase;
				}
			}
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_PROBE_N154_GALLERY)
		/* PROBE (phase N154's picture check, dc_bench.h; never a play build): the frozen 2-view fight shown with the
		casings drawn, hidden, drawn, hidden, N154_GALLERY_HOLD frames each from 90 frames after the stop, "halo: gallery:
		gK (" as each begins: one program, one frozen frame, so the pictures differ only by the casings */
		if (fight_frozen)
		{
#ifdef HALO_DC_PROBE_N154_GALLERY_FC
			/* (-n154hf-: the flag's cloth as today, coarse (FC2), as today, coarse) */
			static unsigned int const states[] = { 0, DC_N154_FLAG_COARSE, 0, DC_N154_FLAG_COARSE };
#else
			static unsigned int const states[] = { 0, DC_N154_CASINGS_HIDDEN, 0, DC_N154_CASINGS_HIDDEN };
#endif
			static unsigned long frozen_at;
			static long told = -1;
			long phase;

#define N154_GALLERY_HOLD 240
			if (!frozen_at)
				frozen_at = frame;
			if (frame >= frozen_at + 90)
			{
				phase = (long)((frame - frozen_at - 90) / N154_GALLERY_HOLD);
				if (phase >= (long)(sizeof(states) / sizeof(states[0])))
				{
					dc_n154_flags = 0;
					if (told != 1000)
					{
						printf("halo: gallery: done\n");
						told = 1000;
					}
				}
				else if (phase != told)
				{
					extern void halo_dc_n154_casings_count(long *particles, long *casings); /* particles.c */
					long particles, casings;

					dc_n154_flags = states[phase];
					halo_dc_n154_casings_count(&particles, &casings);
					printf("halo: gallery: g%ld (frame %lu flags %x; particles %ld, casings %ld)\n", phase, frame,
						states[phase], particles, casings);
					told = phase;
				}
			}
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_PROBE_N159_GALLERY)
		/* PROBE (phase N159's player LOD pictures; never a play build): the frozen 2-view fight shown with the bipeds'
		level of detail as today, x0.7, x0.5, as today, N159_GALLERY_HOLD frames each from 90 frames after the stop,
		"halo: gallery: gK (" as each begins: one program, one frozen frame, so the pictures differ only by the bipeds */
		if (fight_frozen)
		{
			extern int dc_n159_lod_state; /* render_objects.c */
			static int const states[] = { 0, 1, 2, 0 };
			static unsigned long frozen_at;
			static long told = -1;
			long phase;

#define N159_GALLERY_HOLD 240
			if (!frozen_at)
				frozen_at = frame;
			if (frame >= frozen_at + 90)
			{
				phase = (long)((frame - frozen_at - 90) / N159_GALLERY_HOLD);
				if (phase >= (long)(sizeof(states) / sizeof(states[0])))
				{
					dc_n159_lod_state = 0;
					if (told != 1000)
					{
						printf("halo: gallery: done\n");
						told = 1000;
					}
				}
				else if (phase != told)
				{
					dc_n159_lod_state = states[phase];
					printf("halo: gallery: g%ld (frame %lu state %d)\n", phase, frame, states[phase]);
					told = phase;
				}
			}
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_PROBE_D242_GALLERY) && defined(HALO_DC_EFFECT_TRIM)
		/* PROBE (D242's picture check; never a play build): the frozen fight shown with the shipping effect trim off, on,
		off, D242_GALLERY_HOLD frames each from 90 frames after the stop, "halo: gallery: gK (" as each begins: one
		program, one frozen frame, so the pictures differ only by the trim */
		if (fight_frozen)
		{
			extern int dc_d242_trim_off; /* dc_xbox_native.c */
			static int const states[] = { 1, 0, 1 };
			static unsigned long frozen_at;
			static long told = -1;
			long phase;

#define D242_GALLERY_HOLD 240
			if (!frozen_at)
				frozen_at = frame;
			if (frame >= frozen_at + 90)
			{
				phase = (long)((frame - frozen_at - 90) / D242_GALLERY_HOLD);
				if (phase >= (long)(sizeof(states) / sizeof(states[0])))
				{
					dc_d242_trim_off = 0;
					if (told != 1000)
					{
						printf("halo: gallery: done\n");
						told = 1000;
					}
				}
				else if (phase != told)
				{
					dc_d242_trim_off = states[phase];
					printf("halo: gallery: g%ld (frame %lu trim %s)\n", phase, frame, states[phase] ? "off" : "on");
					told = phase;
				}
			}
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_PROBE_N168_STRIP)
		/* PROBE (phase N168's strip, never a play build): the frozen fight stepped N168_STEP ticks at a time (a 4-view
		console frame, about 67 ms), each step held N168_HOLD frames and said as "halo: gallery: sK (" (the frame as
		drawn); an odd step first as "hK (" with the first person's pose of the step before (a half-rate first person:
		first_person_weapons.c's dc_n168_fp_hold) */
		if (fight_frozen)
		{
			extern unsigned char hs_compile_and_evaluate(const char *expression);
			extern int dc_n168_fp_hold;
			enum { N168_STEPS = 8, N168_STEP = 2, N168_HOLD = 150 };
			static unsigned long held_at;
			static long base_tick = -1, step, sub, stepping;

			if (base_tick < 0)
			{
				base_tick = now;
				held_at = frame + 90;
			}
			if (stepping)
			{
				dc_n168_fp_hold = 2;
				if (now >= base_tick + N168_STEP * step)
				{
					hs_compile_and_evaluate("game_speed 0");
					stepping = 0;
					held_at = frame + 30;
					printf("halo: strip: at tick %ld (step %ld)\n", now, step);
				}
			}
			else if (step < N168_STEPS && frame >= held_at)
			{
				unsigned long into = frame - held_at;
				/* (an odd step: u, the HUD's panels of the step before (NH's replay); h, the first person's pose of
				the step before; s, as drawn. An even step: s. Captures and the pose are kept only while s shows) */
#ifdef HALO_DC_PROBE_NH
				int subs = (step & 1) ? 3 : 1;
				char kind = (step & 1) ? "uhs"[sub] : 's';
				extern unsigned int dc_nh_flags;

				dc_nh_flags = kind == 'u' ? 1u : 0; /* (dc_bench.h's DC_NH_PANELS) */
#else
				int subs = (step & 1) ? 2 : 1;
				char kind = (step & 1) ? "hs"[sub] : 's';
#endif
				dc_n168_fp_hold = kind == 'h' ? 1 : kind == 'u' ? 2 : 0;
				if (into == 0 || into == N168_HOLD / 2)
					printf("halo: gallery: %c%ld (%sframe %lu tick %ld)\n", kind, step,
						into ? "again, " : "", frame, now);
				if (into >= N168_HOLD)
				{
					if (++sub < subs)
						held_at = frame + 1;
					else
					{
						sub = 0;
						dc_n168_fp_hold = 2;
						if (++step < N168_STEPS)
						{
							stepping = 1;
							hs_compile_and_evaluate("game_speed 0.1");
						}
						else
							printf("halo: gallery: done\n");
					}
				}
			}
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_PROBE_SF_STRIP)
		/* PROBE (phase SF's clip, never a play build): the frozen fight stepped SF_STEP ticks at a time (2: a 4-view console
		frame, 1 at fewer views) for SF_STEPS steps, each held SF_HOLD frames and said as "halo: gallery: cK (" (bench.py's
		gallery scenes copy the screenshot after it): the frames of a clip of the flare */
		if (fight_frozen)
		{
			extern unsigned char hs_compile_and_evaluate(const char *expression);
			enum { SF_STEPS = 30, SF_HOLD = 30 };
			static unsigned long held_at;
			static long base_tick = -1, step, stepping;
			extern short main_get_window_count(void);
			long const sf_step = main_get_window_count() >= 3 ? 2 : 1;

			if (base_tick < 0)
			{
				base_tick = now;
				held_at = frame + 90;
			}
			if (stepping)
			{
				if (now >= base_tick + sf_step * step)
				{
					hs_compile_and_evaluate("game_speed 0");
					stepping = 0;
					held_at = frame + 20;
				}
			}
			else if (step < SF_STEPS && frame >= held_at)
			{
				unsigned long into = frame - held_at;

				if (into == 0)
					printf("halo: gallery: c%ld (frame %lu tick %ld)\n", step, frame, now);
				if (into >= SF_HOLD)
				{
					if (++step < SF_STEPS)
					{
						stepping = 1;
						hs_compile_and_evaluate("game_speed 0.1");
					}
					else
						printf("halo: gallery: done\n");
				}
			}
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_PROBE_N140_GALLERY)
		/* PROBE (phase N140's kinds' pictures, dc_bench.h; never a play build): the frozen fight shown with each kind
		removed (or reduced) in turn, N140_GALLERY_HOLD frames each from 90 frames after the stop, and the log's
		"halo: gallery: gK (" as each begins (bench.py's gallery scenes copy the screenshot after it) */
		if (fight_frozen)
		{
			static unsigned int const states[] =
			{
#ifdef HALO_DC_PROBE_N140_GALLERY2
				/* (the second gallery: the rows the first left out) */
				0, DC_N140_PICKUP_40, DC_N140_FAR_PLAYERS_OUT, 0,
#elif defined(HALO_DC_PROBE_N168)
				/* (PROBE, phase N168's pictures: the full frame, the first person out, its arms out, the HUD out, the
				players out, those under 40 px out, models without point lights, held weapons out, the shields' flare
				out, loose items out, pickups as squares under 40 px, vehicles out, the full frame again) */
				0, DC_N140_FP_OUT, DC_N168_FP_ARMS_OUT, DC_N140_HUD_OUT, DC_N140_PLAYERS_OUT, DC_N140_FAR_PLAYERS_OUT,
				DC_N168_MODEL_LIGHTS_OUT, DC_N140_HELD_OUT, DC_N140_SHIELDS_OUT, DC_N140_ITEMS_OUT, DC_N140_PICKUP_40,
				DC_N140_VEHICLES_OUT, 0,
#elif defined(HALO_DC_PROBE_N148)
				/* (PROBE, phase N148's pictures at 2 views: the full frame, L2 (0.7), L5 (0.5), pickups as squares under
				16 and 40 px, the far zones at half, the impact smoke at half, casings out (none new: frozen), F2, the full
				frame again) */
				0, DC_N148_LOD_70, DC_N140_LOD_HALF, DC_N140_PICKUP_16, DC_N140_PICKUP_40, DC_N148_FAR_ZONES_HALF,
				DC_N148_SMOKE_HALF, DC_N148_CASINGS_OUT, DC_N140_FLAT_WIDE, 0,
#elif defined(HALO_DC_PROBE_N143)
				/* (PROBE, phase N143's pictures: the full frame, decals out, their range x0.5 and x0.7, the structure's
				transparents out, far glass out, by its first and its last sub-draw, the full frame again) */
				0, DC_N140_DECALS_OUT, DC_N143_DECAL_RANGE_HALF, DC_N143_DECAL_RANGE_70, DC_N140_STRUCT_TRANSPARENT_OUT,
				DC_N143_GLASS_FAR_OUT, DC_N143_GLASS_FAR_ONE, DC_N143_GLASS_FAR_LAST, 0,
#else
				0, DC_N140_STRUCT_NEAR_OUT, DC_N140_STRUCT_MID_OUT, DC_N140_STRUCT_FAR_OUT,
				DC_N140_STRUCT_TRANSPARENT_OUT, DC_N140_PLAYERS_OUT, DC_N140_BODIES_OUT, DC_N140_HELD_OUT,
				DC_N140_ITEMS_OUT, DC_N140_VEHICLES_OUT, DC_N140_SCENERY_OUT, DC_N140_FP_OUT, DC_N140_SHIELDS_OUT,
				DC_N140_PARTICLES_OUT, DC_N140_SYSTEMS_OUT, DC_N140_DECALS_OUT, DC_N140_SKY_OUT, DC_N140_HUD_OUT,
				DC_N140_LOD_HALF, DC_N140_PICKUP_16, DC_N140_PARTICLES_HALF, DC_N140_FAR_15, 0,
#endif
			};
			static unsigned long frozen_at;
			static long told = -1;
			long phase;

#define N140_GALLERY_HOLD 240
			if (!frozen_at)
				frozen_at = frame;
			if (frame >= frozen_at + 90)
			{
				phase = (long)((frame - frozen_at - 90) / N140_GALLERY_HOLD);
				if (phase >= (long)(sizeof(states) / sizeof(states[0])))
				{
					dc_n140_flags = 0;
					if (told != 1000)
					{
						printf("halo: gallery: done\n");
						told = 1000;
					}
				}
				else if (phase != told)
				{
					dc_n140_flags = states[phase];
					printf("halo: gallery: g%ld (frame %lu flags %x)\n", phase, frame, states[phase]);
					told = phase;
				}
#ifdef HALO_DC_PROBE_N168
				/* (said again mid-hold: Flycast's strict lines can swallow a serial line, and bench.py copies a state's
				screenshot only once it has seen its line) */
				else if ((frame - frozen_at - 90) % N140_GALLERY_HOLD == N140_GALLERY_HOLD / 2)
					printf("halo: gallery: g%ld (again, frame %lu flags %x)\n", phase, frame, states[phase]);
#endif
			}
		}
#endif
#if defined(HALO_DC_FIGHT_FREEZE) && defined(HALO_DC_GT_GALLERY)
		/* (phase GT's pictures, build.py --gt-gallery: the frozen fight shown with each rule in turn, GT_GALLERY_HOLD frames
		each from 90 frames after the stop (the first and the last state none: the run's own null), the log's "halo: gallery:
		gK (" as each begins and again mid-hold) */
		if (fight_frozen)
		{
			static unsigned int const gt_states[] =
			{
				0, DC_GT_GLASS_FLAT, DC_GT_GLASS_OFF, DC_GT_OWN_BODY_LEAST, DC_GT_PARTICLE_QUARTER, 0,
			};
			static unsigned long gt_frozen_at;
			static long gt_told = -1;
			long phase;

#define GT_GALLERY_HOLD 240
			if (!gt_frozen_at)
				gt_frozen_at = frame;
			if (frame >= gt_frozen_at + 90)
			{
				phase = (long)((frame - gt_frozen_at - 90) / GT_GALLERY_HOLD);
				if (phase >= (long)(sizeof(gt_states) / sizeof(gt_states[0])))
				{
					dc_gt_flags = 0;
					if (gt_told != 1000)
					{
						printf("halo: gallery: done\n");
						gt_told = 1000;
					}
				}
				else if (phase != gt_told)
				{
					dc_gt_flags = gt_states[phase];
					printf("halo: gallery: g%ld (frame %lu flags %x)\n", phase, frame, gt_states[phase]);
					gt_told = phase;
				}
				else if ((frame - gt_frozen_at - 90) % GT_GALLERY_HOLD == GT_GALLERY_HOLD / 2)
					printf("halo: gallery: g%ld (again, frame %lu flags %x)\n", phase, frame, gt_states[phase]);
			}
		}
#endif
		fight_plan(now);
		if (now >= fight.next_report)
		{
			extern struct data_array *particle_data, *contrail_data, *effect_data, *light_data, *particle_systems,
				*global_decal_data;

#ifndef HALO_DC_FIGHT_QUIET /* port: (N96, build.py --fight-quiet) no report: over dcload-ip each of its seven
			lines is a round trip with interrupts off, inside the frame it falls in */
			fight_report(now);
			fight_census("particles", particle_data, 4, 1);
			fight_census("decals", global_decal_data, 44, 2);
			fight_census("particle-systems", particle_systems, 8, 0);
			fight_census("contrails", contrail_data, 4, 0);
			fight_census("effects", effect_data, 4, 0);
			fight_census("lights", light_data, 4, 0);
#endif
			fight.next_report += FIGHT_REPORT_TICKS;
		}
	}
	for (local_index = 0; local_index < MAXIMUM_LOCAL_PLAYERS; local_index++)
	{
		long player_index = local_player_get_player_index(local_index);

		if (player_index != NONE && player_get(player_index)->network_player_data.controller_index == port)
		{
			*move_x = fight.move_x[local_index];
			*move_y = fight.move_y[local_index];
			return fight.buttons[local_index];
		}
	}
	return -1;
}
#endif

/* PROBE (build.py --test-turn, phase N36): from frame 120 each local
player's view turns, 30 degrees a second, each a quarter turn from the
next and a little down: the item census's views in motion (the bench's
players are otherwise held still) */
#ifdef HALO_DC_TEST_TURN
void halo_dc_test_turn(unsigned long frame)
{
	short local_index;

	if (frame < 120)
		return;
#ifdef HALO_DC_TEST_TURN_HOLD
	/* (build.py --test-turn-hold FRAME, phase OT: the turn stops at FRAME, so that two builds' pictures are one
	frame's) */
	if (frame > HALO_DC_TEST_TURN_HOLD)
		frame = HALO_DC_TEST_TURN_HOLD;
#endif
	for (local_index = 0; local_index < 4; local_index++)
	{
		real angle = (real)local_index * (_pi / 2.0f) + (real)(frame - 120) * (_pi / 6.0f) / 30.0f;
		real_vector3d toward;

		if (local_player_get_player_index(local_index) == NONE)
			continue;
		toward.i = cosf(angle);
		toward.j = sinf(angle);
		toward.k = -0.15f;
		normalize3d(&toward);
		player_control_set_facing(local_index, &toward);
	}
}
#endif

/* PROBE (build.py --sky-look MODE, phase N65): from frame 150 each local
player's view held in a list of directions, a shot every SKY_LOOK_HOLD
frames, for the sky's pictures (sky_options.py). MODE 1: the panorama's
sweep, the first player (12 headings by 7 pitches); 2: the picture page's
shots, each player its own direction. "sky look: shot N" is said when a
shot has been held 30 frames (of 90), and render_sky.c says each view's camera in
that frame */
#ifdef HALO_DC_SKY_LOOK
#define SKY_LOOK_HOLD 90
long halo_dc_sky_look_shot = -1;

void halo_dc_sky_look(unsigned long frame)
{
	static float const sweep_pitches[7] = {-50.0f, -25.0f, 0.0f, 25.0f, 50.0f, 70.0f, 85.0f};
	/* (the page's: each shot a heading and pitch for each of four players;
	the first player's is the full-screen view's) */
	static float const page[][4][2] = {
		{{0.0f, 5.0f}, {90.0f, 5.0f}, {180.0f, 5.0f}, {270.0f, 5.0f}},
		{{45.0f, 30.0f}, {135.0f, 30.0f}, {225.0f, 30.0f}, {315.0f, 30.0f}},
		{{0.0f, 70.0f}, {90.0f, 80.0f}, {180.0f, 60.0f}, {270.0f, 85.0f}},
		{{30.0f, -20.0f}, {120.0f, -10.0f}, {210.0f, 15.0f}, {300.0f, 45.0f}},
		{{20.0f, 12.0f}, {40.0f, 12.0f}, {60.0f, 12.0f}, {80.0f, 12.0f}},
		{{150.0f, 20.0f}, {200.0f, 40.0f}, {250.0f, 20.0f}, {330.0f, 40.0f}}};
	/* (mode 4, phase SRB: the sky ring's shots: the ring is a half circle from heading 0 to 180 in most skies, 90 to 270 in
	Sidewinder's, so each player looks along it at both of its bases and up its spire) */
	static float const ring_page[][4][2] = {
		{{0.0f, 25.0f}, {180.0f, 25.0f}, {0.0f, 50.0f}, {180.0f, 45.0f}},
		{{180.0f, 20.0f}, {0.0f, 20.0f}, {180.0f, 45.0f}, {0.0f, 60.0f}},
		{{0.0f, 10.0f}, {180.0f, 10.0f}, {0.0f, 70.0f}, {180.0f, 70.0f}},
		{{90.0f, 25.0f}, {270.0f, 25.0f}, {90.0f, 50.0f}, {270.0f, 45.0f}},
		{{270.0f, 20.0f}, {90.0f, 20.0f}, {270.0f, 45.0f}, {90.0f, 60.0f}}};
	/* (modes 5 and 6, phase CLB: the clouds' pictures; 5: each shot's directions held twice, CLOUDS_HOLD frames (about 7 s) apart, so
	the clouds are seen at two times from the same place; shot 2k and 2k + 1 are direction set k) */
	static float const clouds_page[2][4][2] = {
		{{180.0f, 12.0f}, {250.0f, 8.0f}, {0.0f, 20.0f}, {90.0f, 15.0f}},
		{{250.0f, 8.0f}, {180.0f, 12.0f}, {135.0f, 25.0f}, {315.0f, 10.0f}}};
	/* (mode 3, phase SKV: the sky review's shots, every player the same: the horizon at four headings, 45 degrees up at
	the four, straight up, 40 degrees down at the four, straight down, 65 up at 120 and 300) */
	static float const review[][2] = {
		{0.0f, 5.0f}, {90.0f, 5.0f}, {180.0f, 5.0f}, {270.0f, 5.0f},
		{0.0f, 45.0f}, {90.0f, 45.0f}, {180.0f, 45.0f}, {270.0f, 45.0f}, {0.0f, 85.0f},
		{0.0f, -40.0f}, {90.0f, -40.0f}, {180.0f, -40.0f}, {270.0f, -40.0f}, {0.0f, -85.0f},
		{120.0f, 65.0f}, {300.0f, 65.0f}};
	int mode = HALO_DC_SKY_LOOK & 7;
	long hold = mode == 5 ? 210 : mode == 6 ? 45 : SKY_LOOK_HOLD;
	long count = mode == 1 ? 12 * 7 : mode == 4 ? (long)NUMBEROF(ring_page) : mode == 5 ? 4 : mode == 6 ? 12 :
		mode == 3 ? (long)NUMBEROF(review) : (long)NUMBEROF(page), shot;
	short local_index;

	halo_dc_sky_look_shot = -1;
	if (frame < 150)
		return;
	shot = (long)(frame - 150) / hold;
	if (shot >= count)
	{
		static boolean said;

		if (!said)
			printf("halo: sky look: done\n");
		said = TRUE;
		return;
	}
	for (local_index = 0; local_index < 4; local_index++)
	{
		real heading, pitch;
		real_vector3d toward;

		if (local_player_get_player_index(local_index) == NONE)
			continue;
		if (mode == 1)
		{
			heading = (real)(shot % 12) * 30.0f + (real)local_index * 90.0f;
			pitch = sweep_pitches[shot / 12];
		}
		else if (mode == 5 || mode == 6)
		{
			/* (6: the first direction set held for 12 shots 45 frames apart, for the clouds' motion) */
			heading = clouds_page[mode == 6 ? 0 : shot / 2][local_index][0];
			pitch = clouds_page[mode == 6 ? 0 : shot / 2][local_index][1];
		}
		else if (mode == 3)
		{
			heading = review[shot][0];
			pitch = review[shot][1];
		}
		else
		{
			heading = mode == 4 ? ring_page[shot][local_index][0] : page[shot][local_index][0];
			pitch = mode == 4 ? ring_page[shot][local_index][1] : page[shot][local_index][1];
		}
		heading *= _pi / 180.0f;
		pitch *= _pi / 180.0f;
		toward.i = cosf(pitch) * cosf(heading);
		toward.j = cosf(pitch) * sinf(heading);
		toward.k = sinf(pitch);
		player_control_set_facing(local_index, &toward);
	}
	if ((long)(frame - 150) % hold == (mode == 5 ? 150 : 30))
	{
		printf("halo: sky look: shot %ld\n", shot);
		halo_dc_sky_look_shot = shot;
	}
}
#endif

/* the bench's other players (build.py --test-bots N): N Spartans as the
first player's, armed with its weapon, from frame 80; each in a row of its
own before the camera (1.5 units apart from 6 on), facing across the view,
walking back and forth two seconds each way and firing two seconds in
four along its row, a little down (its rounds land near, on the ground:
the impacts' decals and effects), the rows staggered. A host simulates
every player as this does: the measure of what one more costs */
#define TEST_BOTS_MAXIMUM 32

static struct
{
	long units[TEST_BOTS_MAXIMUM];
	short count;
	boolean placed;
	real_vector3d across;
} test_bots;

static void test_bots_place(int count)
{
	long player_index = local_player_get_player_index(0), unit_index, weapon_definition = NONE;
	struct unit_datum *player_unit;
	real_vector3d forward, across;
	int index;

	if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
		return;
	player_unit = unit_get(unit_index);
	if (player_unit->unit.current_weapon_index >= 0 &&
		player_unit->unit.weapon_object_indices[player_unit->unit.current_weapon_index] != NONE)
	{
		weapon_definition = object_get(player_unit->unit.weapon_object_indices[player_unit->unit.current_weapon_index])->
			definition_index;
	}
	forward = player_unit->object.forward;
	forward.k = 0.0f;
	normalize3d(&forward);
	across.i = -forward.j;
	across.j = forward.i;
	across.k = 0.0f;
	test_bots.across = across;
	for (index = 0; index < count && index < TEST_BOTS_MAXIMUM; index++)
	{
		struct object_placement_data placement;
		real distance = 6.0f + 1.5f * (real)index, sideways = (real)((index % 5) - 2) * 2.0f;
		long bot;

		object_placement_data_new(&placement, object_get(unit_index)->definition_index, NONE);
		placement.position.x = player_unit->object.position.x + forward.i * distance + across.i * sideways;
		placement.position.y = player_unit->object.position.y + forward.j * distance + across.j * sideways;
		placement.position.z = player_unit->object.position.z + 1.0f;
		placement.forward = across;
		placement.up = *global_up3d;
		bot = object_new(&placement);
		if (bot == NONE)
			break;
		if (weapon_definition != NONE)
		{
			long weapon;

			object_placement_data_new(&placement, weapon_definition, NONE);
			weapon = object_new(&placement);
			if (weapon != NONE && !unit_add_weapon_to_inventory(bot, weapon, 2))
				object_delete(weapon);
		}
		test_bots.units[test_bots.count++] = bot;
	}
	printf("halo: test: %d bots placed\n", test_bots.count);
}

/* each frame from frame 80 (dc_xbox_input.c, with --test-bots) */
void halo_dc_test_bots_update(int count, unsigned long frame, unsigned long milliseconds)
{
	int index;

	if (!test_bots.placed)
	{
		if (frame < 80)
			return;
		test_bots_place(count);
		test_bots.placed = TRUE;
	}
	for (index = 0; index < test_bots.count; index++)
	{
		long bot = test_bots.units[index];
		struct unit_control_data control;
		unsigned long phase = milliseconds / 2000 + (unsigned long)index;
		real_vector3d aim;

		if (!object_try_and_get(bot))
			continue;
		aim = test_bots.across;
		aim.k = -0.3f;
		normalize3d(&aim);
		csmemset(&control, 0, sizeof(control));
		control.animation_state = _unit_animation_state_in_combat;
		control.weapon_index = NONE;
		control.grenade_index = NONE;
		control.zoom_level = NONE;
		control.throttle.i = (phase & 1) ? 0.6f : -0.6f;
		control.primary_trigger = ((milliseconds / 2000 + (unsigned long)index / 2) & 1) ? 1.0f : 0.0f;
		control.facing_vector = test_bots.across;
		control.aiming_vector = aim;
		control.looking_vector = aim;
		unit_control(bot, &control);
	}
}

/* ---------- the playthrough route (build.py --route NAME, the project plan phase 5
step 1): the first player taken along a fixed route through the map, on
foot and in its vehicles, by steps on the game's clock (its ticks, 30 a
second), so the route is the same at any frame rate: a walk or a drive is
steered at its point each tick (the player's facing set, the stick pushed
along the way, the facing free to look about), and a step not done in its
time puts the player at its end, so the route never stalls. The bench
(dc_bench.c) keeps every frame's time and lines from its begin to its end
and the worst views; at the end each of them is seen again, the player put
back where the view was seen from (in its vehicle when it was in one), for
its screenshot (bench.py). Each run begins with what the map holds (its
netgame flags, its vehicles, where the player is) in the log: the points
the routes are made from */

#include "dc_bench.h"
#include "game/game.h"
#include "camera/observer.h"
#include "physics/collisions.h"
#include "cache/cache_files.h" /* (tag_iterator: --test-weapon-every) */
#include "items/weapon_definitions.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "render/render.h"

#include <math.h>
#include <stdio.h>

enum
{
	STEP_WALK,  /* on foot to the point */
	STEP_DRIVE, /* the vehicle to the point */
	STEP_LOOK,  /* stand (or sit), looking at the point, sweeping */
	STEP_BOARD, /* the nearest vehicle of its kind boarded, where it is */
	STEP_LEAVE, /* out of the vehicle */
	STEP_PLACE, /* the player put at the point, on the floor below it, facing the next step's point */
	STEP_END
};

/* (flags) */
#define STEP_FIRE 1 /* the trigger held two seconds in four */

struct route_step
{
	const char *name;
	short kind, flags;
	real x, y, z;
	/* (the point: where a walk or drive goes, what a look looks at, where
	a place puts the player; a look at 0,0 sweeps about the facing it began
	with) and the step's time (seconds of game time): a walk's or drive's
	longest, a look's whole */
	real seconds;
	/* the look's swing to each side of the way (degrees), and the vehicle's
	kind (BOARD) */
	real sweep;
	const char *vehicle;
};

#define ROUTE_TICKS_PER_SECOND 30
#define ROUTE_ARRIVE_WALK 1.5f
#define ROUTE_ARRIVE_DRIVE 4.0f
/* the frames a placement's cut leaves out of the measure (the frame it
happens in and the next) */
#define ROUTE_CUT_FRAMES 2
/* the frame the route begins at (the spawn settled) */
#define ROUTE_FIRST_FRAME 90

#if HALO_DC_ROUTE == 1
/* (the survey's floor: the map's extent, a cell, and the rays' top) */
#define ROUTE_SURVEY_X0 0.0f
#define ROUTE_SURVEY_X1 135.0f
#define ROUTE_SURVEY_Y0 -200.0f
#define ROUTE_SURVEY_Y1 -45.0f
#define ROUTE_SURVEY_STEP 2.5f
#define ROUTE_SURVEY_TOP 40.0f
/* Blood Gulch: the canyon runs along y and bends, its north end (the blue
base, 40, -79) between x 15 and 75, its south end (the red base, 95.7,
-159.5) between x 62 and 115 (the survey's floor; every leg below keeps to
floor under 4.5 units high and clear of the bases, the Scorpion and the
Warthog's turns kept under about 90 degrees; a leg's time is its length at
3 units a second, the Warthog's average, and 5 more). Out of the red base,
across the middle on foot firing and looking about, a Warthog's lap (the
nearest Warthog, by the red base: round its south end, north along the
east wall, over the middle's rise to the blue base, down the west wall to
its bend; past the bend, between the south west's hills, the Warthog threw
the player out at every leg), the Ghost nearest the bend down the middle
and across to the red base, and the red base's roof looking down the
canyon at the blue base: about two minutes */
static const struct route_step route_steps[] =
{
	{ "red base", STEP_PLACE, 0, 95.69f, -159.45f, 1.0f, 0.0f, 0.0f, NULL },
	{ "out of the red base", STEP_WALK, 0, 102.0f, -159.5f, 1.0f, 8.0f, 0.0f, NULL },
	{ "round the red base", STEP_WALK, 0, 104.0f, -148.0f, 1.0f, 8.0f, 30.0f, NULL },
	{ "across the middle", STEP_WALK, STEP_FIRE, 68.0f, -118.0f, 1.0f, 30.0f, 70.0f, NULL },
	{ "the middle, about", STEP_LOOK, STEP_FIRE, 0.0f, 0.0f, 0.0f, 8.0f, 180.0f, NULL },
	{ "into the Warthog", STEP_BOARD, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, "warthog" },
	{ "Warthog west of the red base", STEP_DRIVE, 0, 86.0f, -150.0f, 10.0f, 11.0f, 0.0f, NULL },
	{ "Warthog to the south end", STEP_DRIVE, 0, 87.0f, -166.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "Warthog behind the red base", STEP_DRIVE, 0, 108.0f, -166.0f, 10.0f, 12.0f, 0.0f, NULL },
	{ "Warthog the south east", STEP_DRIVE, 0, 111.0f, -150.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "Warthog up the east wall", STEP_DRIVE, 0, 108.0f, -135.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "Warthog the bend", STEP_DRIVE, 0, 96.0f, -124.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "Warthog the rise", STEP_DRIVE, 0, 84.0f, -118.0f, 10.0f, 9.0f, 0.0f, NULL },
	{ "Warthog over the rise", STEP_DRIVE, 0, 74.0f, -106.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "Warthog the north", STEP_DRIVE, 0, 62.0f, -100.0f, 10.0f, 9.0f, 0.0f, NULL },
	{ "Warthog to the blue base", STEP_DRIVE, 0, 42.0f, -93.0f, 10.0f, 12.0f, 0.0f, NULL },
	{ "Warthog the west wall", STEP_DRIVE, 0, 30.0f, -100.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "Warthog down the west wall", STEP_DRIVE, 0, 36.0f, -112.0f, 10.0f, 9.0f, 0.0f, NULL },
	{ "Warthog the west bend", STEP_DRIVE, 0, 44.0f, -125.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "out of the Warthog", STEP_LEAVE, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, NULL },
	{ "into the Ghost", STEP_BOARD, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, "ghost" },
	{ "Ghost down the middle", STEP_DRIVE, 0, 50.0f, -115.0f, 10.0f, 11.0f, 0.0f, NULL },
	{ "Ghost across", STEP_DRIVE, 0, 70.0f, -135.0f, 10.0f, 12.0f, 0.0f, NULL },
	{ "Ghost to the east", STEP_DRIVE, 0, 100.0f, -130.0f, 10.0f, 12.0f, 0.0f, NULL },
	{ "Ghost to the red base", STEP_DRIVE, 0, 107.0f, -150.0f, 10.0f, 10.0f, 0.0f, NULL },
	{ "out of the Ghost", STEP_LEAVE, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, NULL },
	/* (south of the roof's middle: its teleporter is at its north end) */
	{ "red base roof", STEP_PLACE, 0, 95.6f, -161.0f, 4.0f, 0.0f, 0.0f, NULL },
	{ "down the canyon", STEP_LOOK, 0, 40.0f, -79.0f, 1.0f, 14.0f, 40.0f, NULL },
	{ NULL, STEP_END },
};
#elif HALO_DC_ROUTE == 2
#define ROUTE_SURVEY_X0 0.0f
#define ROUTE_SURVEY_X1 42.0f
#define ROUTE_SURVEY_Y0 -28.0f
#define ROUTE_SURVEY_Y1 22.0f
#define ROUTE_SURVEY_STEP 0.5f
#define ROUTE_SURVEY_TOP 10.0f
/* Hang 'Em High: a box from x 7 to 35.5 and y -22 to 15.5, its ground
floor at z -7.9, a channel sunk across it at y -2.5 (z -9.25, the pit),
walkways at -3.4 to -3.9 (a ring on the east, one north to south at x 16,
one across at y 3.5), the red base's platform about its flag (13, 9, -3.4)
and the blue tower's top (32.7, -16.5, -1.9) at the far corners (the
survey's floor and the map's race checkpoints, which thread all its levels
and are most of this walk's points). From the red base looking down the
map, through the west platform, the ground floor and the north pit, under
the cross walkway and the east walkway, down the pit's side and along it
firing, across the south west to the south walkway and the south pit, and
on the blue tower looking back up the map (put there: the walk's straight
lines find no stairs up to it): about a minute and a half */
static const struct route_step route_steps[] =
{
	{ "red base", STEP_PLACE, 0, 13.05f, 9.03f, -2.4f, 0.0f, 0.0f, NULL },
	{ "red base down the map", STEP_LOOK, 0, 31.2f, -15.7f, -1.2f, 6.0f, 30.0f, NULL },
	{ "the west platform", STEP_WALK, 0, 9.45f, 11.54f, -5.4f, 8.0f, 40.0f, NULL },
	{ "the ground floor", STEP_WALK, 0, 20.24f, 12.53f, -6.9f, 10.0f, 40.0f, NULL },
	{ "the north pit", STEP_WALK, STEP_FIRE, 24.54f, 11.53f, -7.7f, 6.0f, 60.0f, NULL },
	{ "the north east", STEP_WALK, 0, 31.0f, 12.0f, -6.9f, 6.0f, 40.0f, NULL },
	{ "under the cross walkway", STEP_WALK, 0, 30.0f, 4.0f, -6.9f, 6.0f, 40.0f, NULL },
	{ "under the east walkway", STEP_WALK, 0, 32.09f, -1.84f, -4.6f, 6.0f, 30.0f, NULL },
	{ "the pit's edge", STEP_WALK, 0, 27.0f, 1.0f, -6.9f, 6.0f, 20.0f, NULL },
	{ "into the pit", STEP_WALK, 0, 25.0f, -2.5f, -8.2f, 5.0f, 20.0f, NULL },
	{ "along the pit", STEP_WALK, STEP_FIRE, 11.5f, -2.5f, -8.2f, 12.0f, 50.0f, NULL },
	{ "out of the pit", STEP_WALK, 0, 13.0f, -6.0f, -6.9f, 5.0f, 30.0f, NULL },
	{ "the south west", STEP_WALK, 0, 12.0f, -14.0f, -6.9f, 6.0f, 40.0f, NULL },
	{ "the south walkway", STEP_WALK, 0, 15.43f, -18.39f, -4.6f, 6.0f, 40.0f, NULL },
	{ "the south pit", STEP_WALK, STEP_FIRE, 20.38f, -19.41f, -7.3f, 6.0f, 60.0f, NULL },
	{ "the blue tower", STEP_PLACE, 0, 31.23f, -15.66f, -0.9f, 0.0f, 0.0f, NULL },
	{ "blue tower up the map", STEP_LOOK, 0, 13.05f, 9.03f, -3.0f, 8.0f, 40.0f, NULL },
	{ "blue tower about", STEP_LOOK, STEP_FIRE, 0.0f, 0.0f, 0.0f, 6.0f, 180.0f, NULL },
	{ NULL, STEP_END },
};
#elif HALO_DC_ROUTE == 3
#define ROUTE_SURVEY_X0 0.0f
#define ROUTE_SURVEY_X1 135.0f
#define ROUTE_SURVEY_Y0 -200.0f
#define ROUTE_SURVEY_Y1 -45.0f
#define ROUTE_SURVEY_STEP 2.5f
#define ROUTE_SURVEY_TOP 40.0f
/* DIAGNOSTIC: Blood Gulch's views, no route: each view of route_views
seen in turn, as a route's worst views are at its end, for a screenshot
each (bench.py bloodgulch-views; the converter's texture choices compared
in the game) */
static const struct route_step route_steps[] =
{
	{ NULL, STEP_END },
};

/* a view: the player on the floor below a point, looking at another */
static const struct
{
	const char *name;
	real x, y, z, look_x, look_y, look_z;
} route_views[] =
{
	/* (the Blood Gulch route's worst view since 769e500: step 27, the
	red base's roof down the canyon, eye 95.11,-162.87,2.42, yaw 137) */
	{ "the canyon from the red base's roof", 95.11f, -162.87f, 3.0f, 58.54f, -128.77f, 1.55f },
	{ "the Warthog by the red base", 99.0f, -142.0f, 1.0f, 102.28f, -144.73f, 0.8f },
	{ "the red base from the east", 108.0f, -159.5f, 1.0f, 95.6f, -159.5f, 1.5f },
	{ "the red base from the north", 95.6f, -146.0f, 1.0f, 95.6f, -159.5f, 1.5f },
	{ "the red base from the south", 95.6f, -173.0f, 2.0f, 95.6f, -159.5f, 1.5f },
	{ "the red base inside, north", 95.69f, -159.45f, 0.5f, 95.69f, -150.0f, 0.8f },
	{ "the red base inside, east", 95.69f, -159.45f, 0.5f, 105.0f, -159.45f, 0.8f },
	{ "the red base inside, its lights", 95.69f, -159.45f, 0.5f, 101.0f, -159.45f, 3.2f },
	{ "the red base inside, west", 95.69f, -159.45f, 0.5f, 85.0f, -159.45f, 0.8f },
	{ "the sky to the north", 68.9f, -118.9f, 2.0f, 68.9f, -60.0f, 40.0f },
	{ "the sky to the east", 68.9f, -118.9f, 2.0f, 130.0f, -118.9f, 40.0f },
	{ "the sky to the south", 68.9f, -118.9f, 2.0f, 68.9f, -180.0f, 40.0f },
	{ "the sky to the west", 68.9f, -118.9f, 2.0f, 10.0f, -118.9f, 40.0f },
};
#elif HALO_DC_ROUTE == 4
#define ROUTE_SURVEY_X0 -55.0f
#define ROUTE_SURVEY_X1 55.0f
#define ROUTE_SURVEY_Y0 -50.0f
#define ROUTE_SURVEY_Y1 62.0f
#define ROUTE_SURVEY_STEP 2.5f
#define ROUTE_SURVEY_TOP 10.0f
/* DIAGNOSTIC: Sidewinder's long views (bench.py sidewinder-views): down
each arm of the U from either end, and across its top (the BSP's floor,
z -4: geometry.py's structure). The user's slow view, 2026-10-23 */
static const struct route_step route_steps[] =
{
	{ NULL, STEP_END },
};

static const struct
{
	const char *name;
	real x, y, z, look_x, look_y, look_z;
} route_views[] =
{
	{ "the west arm from its south end", -36.0f, -42.0f, 1.0f, -36.0f, 40.0f, -3.0f },
	{ "the east arm from its south end", 35.0f, -42.0f, 1.0f, 35.0f, 40.0f, -3.0f },
	{ "the west arm from the north", -36.0f, 44.0f, 1.0f, -36.0f, -40.0f, -3.0f },
	{ "the east arm from the north", 35.0f, 44.0f, 1.0f, 35.0f, -40.0f, -3.0f },
	{ "across the top", -45.0f, 40.0f, 1.0f, 45.0f, 40.0f, -3.0f },
};
#elif HALO_DC_ROUTE == 5
#define ROUTE_SURVEY_X0 -16.0f
#define ROUTE_SURVEY_X1 4.0f
#define ROUTE_SURVEY_Y0 -12.0f
#define ROUTE_SURVEY_Y1 14.0f
#define ROUTE_SURVEY_STEP 1.0f
#define ROUTE_SURVEY_TOP 0.0f
/* DIAGNOSTIC: Damnation's planar fog (phase N33, bench.py damnation-fog-views):
its one fog plane (z -3.93) fills a deep pit: into it from the walkway a
netgame flag stands on (-9.81,-2.38,-0.20) and from the north room the
player spawns in, for the fog's pictures */
static const struct route_step route_steps[] =
{
	{ NULL, STEP_END },
};

static const struct
{
	const char *name;
	real x, y, z, look_x, look_y, look_z;
} route_views[] =
{
	{ "on the walkway, down into the fog to the east", -9.8f, -2.4f, 0.5f, -4.0f, -2.4f, -8.0f },
	{ "on the walkway, along the fogged pit to the north", -9.8f, -2.4f, 0.5f, -9.8f, 6.0f, -8.0f },
	{ "from the north room, south into the fogged pit", -10.8f, 9.8f, 0.5f, -7.0f, 2.0f, -8.0f },
	{ "from the north room, down into the fog", -10.8f, 9.8f, 0.5f, -5.0f, 4.0f, -8.0f },
};
#elif HALO_DC_ROUTE == 6
#define ROUTE_SURVEY_X0 -2.0f
#define ROUTE_SURVEY_X1 30.0f
#define ROUTE_SURVEY_Y0 0.0f
#define ROUTE_SURVEY_Y1 28.0f
#define ROUTE_SURVEY_STEP 1.0f
#define ROUTE_SURVEY_TOP 6.0f
/* DIAGNOSTIC: Beaver Creek's planar fog (phase N33, bench.py beavercreek-fog-views):
its one fog plane (z -0.62) fills the creek's channel, x 13 to 17: along it
and into it from both banks, for the fog's pictures */
static const struct route_step route_steps[] =
{
	{ NULL, STEP_END },
};

static const struct
{
	const char *name;
	real x, y, z, look_x, look_y, look_z;
} route_views[] =
{
	{ "in the creek, looking north", 15.0f, 9.0f, -0.5f, 15.0f, 20.0f, -0.9f },
	{ "in the creek, looking south", 15.0f, 19.0f, -0.5f, 16.0f, 7.0f, -0.9f },
	{ "into the creek from its west bank", 7.0f, 14.0f, 1.5f, 15.0f, 14.0f, -1.0f },
	{ "into the creek from its east bank", 24.0f, 14.0f, 1.5f, 15.0f, 14.0f, -1.0f },
};
#elif HALO_DC_ROUTE == 7
#define ROUTE_SURVEY_X0 -14.0f
#define ROUTE_SURVEY_X1 4.0f
#define ROUTE_SURVEY_Y0 -4.0f
#define ROUTE_SURVEY_Y1 16.0f
#define ROUTE_SURVEY_STEP 1.0f
#define ROUTE_SURVEY_TOP 4.0f
/* DIAGNOSTIC: Chill Out's planar fog (phase N33, bench.py chillout-fog-views):
its one fog plane (z 0.32) a thin layer over a room's floor at z 0: across
it, and down onto it from the ledge and the east, for the fog's pictures */
static const struct route_step route_steps[] =
{
	{ NULL, STEP_END },
};

static const struct
{
	const char *name;
	real x, y, z, look_x, look_y, look_z;
} route_views[] =
{
	{ "across the fogged floor, south west to north east", -8.5f, 4.5f, 0.5f, -3.5f, 9.5f, 0.0f },
	{ "across the fogged floor, north east to south west", -3.5f, 9.5f, 0.5f, -8.5f, 4.5f, 0.0f },
	{ "down onto the fogged floor from the ledge", -2.0f, 9.0f, 4.5f, -7.5f, 6.0f, 0.0f },
	{ "onto the fogged floor from the east", 0.0f, 6.0f, 1.5f, -7.0f, 6.0f, 0.0f },
};
#endif

#ifdef HALO_DC_ROUTE

static struct
{
	int started, begun, ended, done, dead;
	int step;
	long step_began; /* the game's tick */
	boolean step_entered;
	/* the views seen again: which, and since when */
	int revisit;
	long revisit_began;
	boolean revisit_placed, revisit_shown;
	/* (the fog's views: the poll's frame, and the game's time stopped since
	that frame) */
	unsigned long frame, frozen_at;
	boolean frozen;
	/* the step's facing at its start (a look sweeps about it) */
	real start_yaw;
	/* the kind of vehicle last boarded (NULL: on foot since a leave) */
	const char *vehicle;
	int reboarded; /* the step that boarded again (once a step) */
} route;

static long route_unit(void)
{
	long player_index = local_player_get_player_index(0);

	if (player_index == NONE)
		return NONE;
	return player_get(player_index)->unit_index;
}

/* the object the player moves as: its vehicle, or its unit */
static long route_mover(long unit_index)
{
	long parent = object_get(unit_index)->object.parent_object_index;

	return parent != NONE ? parent : unit_index;
}

static void route_face(real yaw, real pitch)
{
	real_vector3d facing;

	facing.i = cosf(yaw) * cosf(pitch);
	facing.j = sinf(yaw) * cosf(pitch);
	facing.k = sinf(pitch);
	player_control_set_facing(0, &facing);
}

static real route_yaw_to(real_point3d const *from, real x, real y)
{
	return atan2f(y - from->y, x - from->x);
}

/* the floor below (x, y, z): the structure's first surface, down from z
(FALSE where there is none: outside the map) */
static boolean route_floor(real x, real y, real z, real *floor)
{
	struct collision_result collision;
	real_point3d point;
	real_vector3d down;

	point.x = x;
	point.y = y;
	point.z = z;
	down.i = 0.0f;
	down.j = 0.0f;
	down.k = -60.0f;
	if (!collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&point, &down, NONE, &collision))
		return FALSE;
	*floor = collision.point.z;
	return TRUE;
}

/* the player (or its vehicle) put at x, y on the floor below z: FALSE,
and left where it is, where there is no floor */
static boolean route_put_on_floor(long object_index, real x, real y, real z, real yaw);

static void route_put(long object_index, real x, real y, real z, real yaw)
{
	real_point3d position;
	real_vector3d forward, up;

	position.x = x;
	position.y = y;
	position.z = z;
	forward.i = cosf(yaw);
	forward.j = sinf(yaw);
	forward.k = 0.0f;
	up.i = 0.0f;
	up.j = 0.0f;
	up.k = 1.0f;
	object_set_position(object_index, &position, &forward, &up);
}

static boolean route_put_on_floor(long object_index, real x, real y, real z, real yaw)
{
	real floor;

	if (!route_floor(x, y, z, &floor))
	{
		dc_bench_route_note("route: no floor below %.1f,%.1f,%.1f: the player is left where it is", x, y, z);
		return FALSE;
	}
	route_put(object_index, x, y, floor + 0.6f, yaw);
	dc_bench_route_cut(ROUTE_CUT_FRAMES);
	return TRUE;
}

/* the unit into the vehicle's first seat that takes it */
static boolean route_board(long unit_index, long vehicle_index)
{
	struct unit_definition *definition = unit_definition_get(object_get(vehicle_index)->definition_index);
	short seat_index;

	for (seat_index = 0; seat_index < definition->unit.seats.count; seat_index++)
	{
		struct unit_seat *seat = TAG_BLOCK_GET_ELEMENT(&definition->unit.seats, seat_index, struct unit_seat);

		unit_scripting_enter_vehicle(unit_index, vehicle_index, seat->label);
		if (object_get(unit_index)->object.parent_object_index == vehicle_index)
			return TRUE;
	}
	return FALSE;
}

/* the nearest vehicle whose tag's name holds which */
static long route_vehicle_nearest(char const *which, real_point3d const *from)
{
	struct object_iterator iterator;
	struct object_datum *object;
	long best = NONE;
	real best_distance = 0.0f;

	object_iterator_new(&iterator, _object_mask_vehicle, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		char const *name = tag_get_name(object->definition_index);
		real dx = object->object.position.x - from->x, dy = object->object.position.y - from->y;
		real distance = dx * dx + dy * dy;

		if (!name || !name_holds(name, which))
			continue;
		if (best == NONE || distance < best_distance)
		{
			best = iterator.index;
			best_distance = distance;
		}
	}
	return best;
}

/* what the map holds, for the routes' points */
static void route_survey(long unit_index)
{
	struct scenario *scenario = global_scenario_get();
	struct object_iterator iterator;
	struct object_datum *object;
	real_point3d origin;
	short index;

	object_get_origin(unit_index, &origin);
	printf("route: survey: the player at %.2f,%.2f,%.2f facing %.2f,%.2f\n", origin.x, origin.y, origin.z,
		object_get(unit_index)->object.forward.i, object_get(unit_index)->object.forward.j);
	for (index = 0; scenario && index < scenario->netgame_flags.count; index++)
	{
		struct scenario_netgame_flag *flag = TAG_BLOCK_GET_ELEMENT(&scenario->netgame_flags, index,
			struct scenario_netgame_flag);

		printf("route: survey: netgame flag %d type %d team %d at %.2f,%.2f,%.2f facing %.2f\n", index, flag->type,
			flag->team_index, flag->position.x, flag->position.y, flag->position.z, flag->facing);
	}
	object_iterator_new(&iterator, _object_mask_vehicle, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
		printf("route: survey: vehicle %s at %.2f,%.2f,%.2f\n", tag_get_name(object->definition_index),
			object->object.position.x, object->object.position.y, object->object.position.z);
	/* from the route's first point, the way out: how far is open along
	eight headings, a little above its floor (a door is the open one) */
	{
		struct route_step const *first = &route_steps[0];
		real floor;
		int heading;

		if (route_floor(first->x, first->y, first->z, &floor))
			for (heading = 0; heading < 8; heading++)
			{
				struct collision_result collision;
				real_point3d point;
				real_vector3d along;
				real angle = (real)heading * 0.7853982f;

				point.x = first->x;
				point.y = first->y;
				point.z = floor + 0.5f;
				along.i = cosf(angle) * 30.0f;
				along.j = sinf(angle) * 30.0f;
				along.k = 0.0f;
				printf("route: survey: from %.1f,%.1f,%.1f heading %d degrees: open for %.1f\n", first->x, first->y,
					point.z, heading * 45,
					collision_test_vector(FLAG(_collision_test_structure_bit) |
						FLAG(_collision_test_front_facing_surfaces_bit), &point, &along, NONE, &collision) ?
						collision.t * 30.0f : 30.0f);
			}
	}
	/* the floor's height over the map, a character a cell (a blank: no
	floor; 0 to 9 then a to z, low to high), north (+y) up */
	{
		static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
		real low = 1.0e9f, high = -1.0e9f, x, y, floor;
		char row[160];
		int column;

		for (y = ROUTE_SURVEY_Y1; y >= ROUTE_SURVEY_Y0; y -= ROUTE_SURVEY_STEP)
			for (x = ROUTE_SURVEY_X0; x <= ROUTE_SURVEY_X1; x += ROUTE_SURVEY_STEP)
				if (route_floor(x, y, ROUTE_SURVEY_TOP, &floor))
				{
					if (floor < low)
						low = floor;
					if (floor > high)
						high = floor;
				}
		printf("route: survey: the floor from x %.0f to %.0f, y %.0f (top) to %.0f, a cell %.1f; heights %.2f (0) to "
			"%.2f (z), %.2f a character\n", (real)ROUTE_SURVEY_X0, (real)ROUTE_SURVEY_X1, (real)ROUTE_SURVEY_Y1,
			(real)ROUTE_SURVEY_Y0, (real)ROUTE_SURVEY_STEP, low, high, (high - low) / 35.0f);
		for (y = ROUTE_SURVEY_Y1; y >= ROUTE_SURVEY_Y0; y -= ROUTE_SURVEY_STEP)
		{
			column = 0;
			for (x = ROUTE_SURVEY_X0; x <= ROUTE_SURVEY_X1 && column < (int)sizeof(row) - 1; x += ROUTE_SURVEY_STEP)
				row[column++] = route_floor(x, y, ROUTE_SURVEY_TOP, &floor) && high > low ?
					digits[(int)((floor - low) / (high - low) * 35.0f + 0.5f)] : ' ';
			row[column] = 0;
			printf("route: survey: %7.1f |%s|\n", y, row);
		}
	}
}

void halo_dc_route_view(struct dc_bench_view *view)
{
	struct observer_result const *camera = observer_get_camera(0);
	long unit_index = route_unit(), mover;
	real_point3d origin;

	memset(view, 0, sizeof(*view));
	view->vehicle = NONE;
	view->game_time = game_time_get();
	view->step = route.step;
	if (camera)
	{
		view->camera[0] = camera->position.x;
		view->camera[1] = camera->position.y;
		view->camera[2] = camera->position.z;
		view->forward[0] = camera->forward.i;
		view->forward[1] = camera->forward.j;
		view->forward[2] = camera->forward.k;
	}
	if (unit_index == NONE || !object_try_and_get(unit_index))
		return;
	mover = route_mover(unit_index);
	if (mover != unit_index)
		view->vehicle = mover;
	object_get_origin(mover, &origin);
	view->origin[0] = origin.x;
	view->origin[1] = origin.y;
	view->origin[2] = origin.z;
	view->origin_forward[0] = object_get(mover)->object.forward.i;
	view->origin_forward[1] = object_get(mover)->object.forward.j;
	view->origin_forward[2] = object_get(mover)->object.forward.k;
}

/* the views seen again, one after another: the player put back where it
was (out of any vehicle, then into the view's), for five seconds each;
"route: view N shown" once it has settled, for bench.py's screenshot */
#define REVISIT_PLACE_TICKS 10
#define REVISIT_SHOW_TICKS 75
#if HALO_DC_ROUTE == 3 || HALO_DC_ROUTE == 4
/* (a view held 30 s: its bench lines, and a sample profile's window from
frame 300, over the frames after it settles) */
#define REVISIT_TICKS 900
#elif HALO_DC_ROUTE >= 5
/* (the fog's views: a picture each) */
#define REVISIT_TICKS 150
#else
#define REVISIT_TICKS 150
#endif

static void route_revisit(long unit_index, long now)
{
	struct dc_bench_route_frame frame;
	long elapsed = now - route.revisit_began;

#if HALO_DC_ROUTE == 3 || HALO_DC_ROUTE == 4 || HALO_DC_ROUTE >= 5
	/* (the views of route_views in place of the worst ones) */
	if (route.revisit >= (int)(sizeof(route_views) / sizeof(route_views[0])))
	{
		printf("route: done\n");
		route.done = TRUE;
		return;
	}
	if (elapsed >= REVISIT_PLACE_TICKS && !route.revisit_placed)
	{
		real yaw = atan2f(route_views[route.revisit].look_y - route_views[route.revisit].y,
			route_views[route.revisit].look_x - route_views[route.revisit].x);

		route_put_on_floor(unit_index, route_views[route.revisit].x, route_views[route.revisit].y,
			route_views[route.revisit].z, yaw);
		route.revisit_placed = TRUE;
	}
	if (elapsed >= REVISIT_PLACE_TICKS)
	{
		real_point3d origin;
		real dx, dy, dz;

		object_get_origin(unit_index, &origin);
		dx = route_views[route.revisit].look_x - origin.x;
		dy = route_views[route.revisit].look_y - origin.y;
		dz = route_views[route.revisit].look_z - (origin.z + 0.6f);
		route_face(atan2f(dy, dx), atan2f(dz, sqrtf(dx * dx + dy * dy)));
	}
#if HALO_DC_ROUTE >= 5
	/* (the fog's views: the game's time stopped once the view settles, as
	the freeze scenes stop it, so that two builds' pictures differ only by
	what they draw; 90 polls later it goes on to the next) */
	if (route.frozen)
	{
		if (route.frame - route.frozen_at < 90)
			return;
		game_time_set_speed(1.0f);
		route.frozen = FALSE;
		elapsed = REVISIT_TICKS;
	}
	else if (elapsed >= REVISIT_SHOW_TICKS && !route.revisit_shown)
	{
		game_time_set_speed(0.0f);
		route.frozen = TRUE;
		route.frozen_at = route.frame;
	}
#endif
	if (elapsed >= REVISIT_SHOW_TICKS && !route.revisit_shown)
	{
		printf("route: view %d shown: %s (%d clusters drawn)\n", route.revisit + 1, route_views[route.revisit].name,
			(int)render.rendered_cluster_count);
		route.revisit_shown = TRUE;
	}
	if (elapsed >= REVISIT_TICKS)
	{
		route.revisit++;
		route.revisit_began = now;
		route.revisit_placed = FALSE;
		route.revisit_shown = FALSE;
	}
	return;
#endif

	if (!dc_bench_route_worst(route.revisit, &frame))
	{
		printf("route: done\n");
		route.done = TRUE;
		return;
	}
	if (elapsed == 0 || (elapsed < REVISIT_PLACE_TICKS && object_get(unit_index)->object.parent_object_index != NONE))
		unit_scripting_exit_vehicle(unit_index);
	if (elapsed >= REVISIT_PLACE_TICKS && !route.revisit_placed)
	{
		struct dc_bench_view const *view = &frame.view;
		real yaw = atan2f(view->origin_forward[1], view->origin_forward[0]);

		if (view->vehicle != NONE && object_try_and_get(view->vehicle))
		{
			route_put(view->vehicle, view->origin[0], view->origin[1], view->origin[2], yaw);
			route_board(unit_index, view->vehicle);
		}
		else
		{
			route_put(unit_index, view->origin[0], view->origin[1], view->origin[2], yaw);
		}
		route.revisit_placed = TRUE;
	}
	if (elapsed >= REVISIT_PLACE_TICKS)
		route_face(atan2f(frame.view.forward[1], frame.view.forward[0]),
			asinf(frame.view.forward[2] < -1.0f ? -1.0f : frame.view.forward[2] > 1.0f ? 1.0f : frame.view.forward[2]));
	if (elapsed >= REVISIT_SHOW_TICKS && !route.revisit_shown)
	{
		struct observer_result const *camera = observer_get_camera(0);

		printf("route: view %d shown: frame %lu, the camera at %.2f,%.2f,%.2f (seen from %.2f,%.2f,%.2f)\n",
			route.revisit + 1, frame.frame, camera ? camera->position.x : 0.0f, camera ? camera->position.y : 0.0f,
			camera ? camera->position.z : 0.0f, frame.view.camera[0], frame.view.camera[1], frame.view.camera[2]);
		route.revisit_shown = TRUE;
	}
	if (elapsed >= REVISIT_TICKS)
	{
		route.revisit++;
		route.revisit_began = now;
		route.revisit_placed = FALSE;
		route.revisit_shown = FALSE;
	}
}

static void route_step_next(long now)
{
	route.step++;
	route.step_began = now;
	route.step_entered = FALSE;
}

/* each input poll of the first player in the game (dc_xbox_input.c): the
stick and the trigger the route wants; FALSE when it has nothing to say */
int halo_dc_route_input(unsigned long frame, short *move_x, short *move_y, int *fire)
{
	long unit_index = route_unit(), now = game_time_get(), mover, elapsed;
	struct route_step const *step;
	real_point3d origin;

	*move_x = 0;
	*move_y = 0;
	*fire = 0;
	if (route.begun && !route.ended && !route.dead && (unit_index == NONE || !object_try_and_get(unit_index)))
	{
		/* (its frames still count: the dead player's view, until the game
		spawns them again) */
		dc_bench_route_note("route: the player died in step %d", route.step);
		route.dead = TRUE;
	}
	if (route.done || frame < ROUTE_FIRST_FRAME || unit_index == NONE || !object_try_and_get(unit_index))
		return route.started;
	route.dead = FALSE;
	if (!route.started)
	{
		/* (the survey's printing is slow: the route's measure begins at the
		next poll, its frame not counted) */
		route.started = TRUE;
		route_survey(unit_index);
		return TRUE;
	}
	if (!route.begun)
	{
		route.begun = TRUE;
		route.reboarded = -1;
		route.step = 0;
		route.step_began = now;
		dc_bench_route_begin();
	}
	if (route.ended)
	{
		route.frame = frame;
		route_revisit(unit_index, now);
		return TRUE;
	}
	step = &route_steps[route.step];
	if (step->kind == STEP_END)
	{
		route.ended = TRUE;
		dc_bench_route_end();
		route.revisit_began = now;
		return TRUE;
	}
	mover = route_mover(unit_index);
	object_get_origin(mover, &origin);
	if (!route.step_entered)
	{
		real_vector3d facing;

		route.step_entered = TRUE;
		dc_bench_route_step(route.step, step->name);
		player_control_get_facing_direction(0, &facing);
		route.start_yaw = atan2f(facing.j, facing.i);
	}
	elapsed = now - route.step_began;
	if (step->flags & STEP_FIRE)
		*fire = (now / (2 * ROUTE_TICKS_PER_SECOND)) % 2 == 0;
	switch (step->kind)
	{
	case STEP_WALK:
	case STEP_DRIVE:
	{
		real dx = step->x - origin.x, dy = step->y - origin.y;
		real arrive = step->kind == STEP_WALK ? ROUTE_ARRIVE_WALK : ROUTE_ARRIVE_DRIVE;
		real way = atan2f(dy, dx), t = (real)elapsed / ROUTE_TICKS_PER_SECOND;
		real look = way + step->sweep * 0.0174533f * sinf(t * 6.2831853f / 6.0f);
		real pitch = step->sweep > 0.0f ? 0.12f * sinf(t * 6.2831853f / 4.3f) : 0.0f;

		if (dx * dx + dy * dy < arrive * arrive)
		{
			route_step_next(now);
			break;
		}
		if (elapsed > (long)(step->seconds * ROUTE_TICKS_PER_SECOND))
		{
			dc_bench_route_note("route: step %d %s not done in %.0f s: the player put at its end, from %.1f,%.1f", route.step,
				step->name, step->seconds, origin.x, origin.y);
			route_put_on_floor(mover, step->x, step->y, step->z, way);
			route_step_next(now);
			break;
		}
		if (step->kind == STEP_DRIVE && mover == unit_index && route.vehicle && route.reboarded != route.step)
		{
			/* (thrown out: a vehicle that rolled. Into the nearest of its
			kind again, once a step, a cut, so a lap stays a lap) */
			long vehicle = route_vehicle_nearest(route.vehicle, &origin);

			dc_bench_route_note("route: step %d %s: the player is out of the %s, boarded again", route.step,
				step->name, route.vehicle);
			route.reboarded = route.step;
			if (vehicle != NONE && route_board(unit_index, vehicle))
				dc_bench_route_cut(ROUTE_CUT_FRAMES);
			else
				route.vehicle = NULL;
			break;
		}
		if (step->kind == STEP_DRIVE)
		{
			/* (a vehicle drives where its driver looks) */
			route_face(way, 0.0f);
			*move_y = 32767;
		}
		else
		{
			real across = way - look;

			route_face(look, pitch);
			*move_x = (short)(-sinf(across) * 32767.0f);
			*move_y = (short)(cosf(across) * 32767.0f);
		}
		break;
	}
	case STEP_LOOK:
	{
		real t = (real)elapsed / ((real)step->seconds * ROUTE_TICKS_PER_SECOND);
		real centre = (step->x == 0.0f && step->y == 0.0f) ? route.start_yaw : route_yaw_to(&origin, step->x, step->y);
		real dz = step->z - (origin.z + 0.6f), dxy = sqrtf((step->x - origin.x) * (step->x - origin.x) +
			(step->y - origin.y) * (step->y - origin.y));
		real pitch = (step->x == 0.0f && step->y == 0.0f) ? 0.0f : atan2f(dz, dxy);

		/* (one swing: from one side, through the point, to the other) */
		route_face(centre + step->sweep * 0.0174533f * sinf(t * 6.2831853f), pitch);
		if (elapsed >= (long)(step->seconds * ROUTE_TICKS_PER_SECOND))
			route_step_next(now);
		break;
	}
	case STEP_BOARD:
	{
		/* (the scripted entry seats the player from anywhere, as the
		vehicle benches do: the nearest one, where the map put it, is
		boarded and the view cuts to it. A vehicle moved beside the player
		instead fell on them: the player was killed and their body erased) */
		long vehicle = route_vehicle_nearest(step->vehicle, &origin);

		if (vehicle == NONE)
			dc_bench_route_note("route: step %d %s: no empty %s on the map", route.step, step->name, step->vehicle);
		else if (!route_board(unit_index, vehicle))
			dc_bench_route_note("route: step %d %s: the player was not seated", route.step, step->name);
		else
		{
			dc_bench_route_cut(ROUTE_CUT_FRAMES);
			route.vehicle = step->vehicle;
		}
		route_step_next(now);
		break;
	}
	case STEP_LEAVE:
		route.vehicle = NULL;
		unit_scripting_exit_vehicle(unit_index);
		/* (out once the game has let them go: a few ticks) */
		if (object_get(unit_index)->object.parent_object_index == NONE || elapsed > ROUTE_TICKS_PER_SECOND)
			route_step_next(now);
		break;
	case STEP_PLACE:
	{
		struct route_step const *next = &route_steps[route.step + 1];
		real yaw = next->kind != STEP_END ? atan2f(next->y - step->y, next->x - step->x) : route.start_yaw;

		route_put_on_floor(unit_index, step->x, step->y, step->z, yaw);
		route_face(yaw, 0.0f);
		route_step_next(now);
		break;
	}
	}
	return TRUE;
}

#else

#ifdef HALO_DC_TEST_TOUR
void halo_dc_tour_route_view(struct dc_bench_view *view); /* (below: the stress bench's worst frames) */
#endif

/* (a build without a route: the bench's hook, never called, except by the stress bench's) */
void halo_dc_route_view(struct dc_bench_view *view)
{
	memset(view, 0, sizeof(*view));
	view->vehicle = NONE;
#ifdef HALO_DC_TEST_TOUR
	halo_dc_tour_route_view(view);
#endif
}

#endif

/* ---------- the play test (build.py --playtest) */

/* The map as an Xbox multiplayer game, for playing it: slayer, free for all,
so its game engine places the scenario's netgame equipment (the weapons on
the floor, respawning on their timers; init.txt's map_name alone loads the
map with no game variant, and nothing places them), and a target: a second
player with no controller and no view (no local player: no split screen, no
second render), which stands where the game spawns it, takes damage as a
player does, and is spawned again by the game's own rules at the map's
spawn points. main.c's main_setup_connection calls these around the map's
start; the log names each of the target's deaths and spawns */

#ifdef HALO_DC_PLAYTEST

#include "game/game_engine.h"
#include "game/player_queues_new.h"
#include "saved games/player_profile.h"
#include "saved games/saved_game_files.h"
#include "cache/cache_files.h"
#include "interface/hud_messaging.h"

/* (slayer's 15 kills would end the game) */
#define PLAYTEST_SCORE_TO_WIN 999
/* the game type (build.py --playtest-gametype): slayer, capture the flag
(its flags, the target on the other team), or any other variant the game
builds by name (the bench's real games: oddball, king, race ...), in the
order of build.py's PLAYTEST_GAMETYPES */
#ifdef HALO_DC_PLAYTEST_GAMETYPE
#define PLAYTEST_FIRST_GAMETYPE HALO_DC_PLAYTEST_GAMETYPE
#else
#define PLAYTEST_FIRST_GAMETYPE 0
#endif
/* (Back with the D-pad's up changes slayer and capture the flag, and the map starts again) */
static char const *const playtest_gametypes[] =
{
	"slayer", "ctf", "oddball", "king", "race", "team_slayer", "team_oddball", "team_king", "team_race", "ironctf",
	"rally", "stalker", "elimination", "accumulation",
};
static int playtest_gametype = PLAYTEST_FIRST_GAMETYPE;
#define PLAYTEST_GAMETYPE playtest_gametypes[playtest_gametype]

static long playtest_target = NONE;

void halo_dc_playtest_before_map(void)
{
	struct game_variant variant;

	game_engine_get_variant_by_name(&variant, PLAYTEST_GAMETYPE);
	variant.universal_variant.score_to_win = PLAYTEST_SCORE_TO_WIN;
	game_set_game_variant(&variant);
}

/* the target, as the game adds a player who joins: its input queues, then
(when the game's players were already added to it) the game engine's. A
game the menu starts keeps its players from map to map: the target is
made once */
void halo_dc_playtest_add_target(int engine)
{
	if (playtest_target != NONE && datum_try_and_get(player_data, playtest_target))
		return;
	/* (the target is the machine's: with four local players (init.txt's
	player_spawn_count 4) its list is full, and a fifth player halts the
	game, "failed to create a player": they play each other) */
	if (player_data->actual_count >= MAXIMUM_LOCAL_PLAYERS)
	{
		printf("halo: playtest: %d local players, no target\n", (int)player_data->actual_count);
		return;
	}
	playtest_target = player_new(0, NONE, NONE, NULL);
	if (playtest_target == NONE)
		return;
	ustrncpy(player_get(playtest_target)->name, L"Target", 11);
	update_client_add_player(playtest_target);
	update_server_add_player(playtest_target);
	if (engine)
		game_engine_player_added(playtest_target);
	printf("halo: playtest: the target is player %d\n", (int)DATUM_INDEX_TO_ABSOLUTE_INDEX(playtest_target));
}

/* the boot's map (init.txt's map_name), started as slayer */
static boolean playtest_name_shown;
/* (the weapons on the floor counted once a map, five seconds in) */
static boolean playtest_counted;
/* (the frame the map started at: its name is shown two seconds in, once the HUD is up) */
static unsigned long playtest_map_frame;

#ifdef HALO_DC_TEST_MAP_LOOP
/* (CHECK, phase TB, build.py --test-map-loop ROUNDS: the maps by the next map, the menus between rounds) */
static struct
{
	unsigned long changes;
	unsigned long since; /* (the frame the map, or the menus, came up) */
	int pending; /* (a change asked for, the next map not up yet) */
	int done;
} map_loop;
#define MAP_LOOP_FRAMES 240
#define MAP_LOOP_MAPS 13
#endif

void halo_dc_playtest_after_map(void)
{
	extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
#ifdef HALO_DC_TEST_MAP_LOOP
	map_loop.pending = FALSE;
	map_loop.since = halo_dc_frames_presented;
#endif

	printf("halo: playtest: %s to %d\n", PLAYTEST_GAMETYPE, PLAYTEST_SCORE_TO_WIN);
	halo_dc_playtest_add_target(TRUE);
	playtest_name_shown = FALSE;
	playtest_counted = FALSE;
	playtest_map_frame = halo_dc_frames_presented;
}

/* Back with the D-pad's right or left (dc_xbox_input.c): the next or the
previous of the multiplayer maps on the disc, by the game's own map change
(main_set_map_name, as init.txt's map_name), a slayer game with its target
again; its name in the HUD once it is up */
static char const *const playtest_maps[] =
{
	"beavercreek", "bloodgulch", "boardingaction", "carousel", "chillout", "damnation", "hangemhigh",
	"longest", "prisoner", "putput", "ratrace", "sidewinder", "wizard",
};

void halo_dc_playtest_switch_map(int step)
{
	extern char *main_get_map_name(void); /* (main.h) */
	extern void main_set_map_name(char const *map_name);
	char const *current = main_get_map_name();
	int count = (int)NUMBEROF(playtest_maps), index = 0, tries;
	char path[256];

	for (tries = 0; tries < count; tries++)
	{
		if (strstr(current, playtest_maps[tries]))
			index = tries;
	}
	for (tries = 0; tries < count; tries++)
	{
		FILE *file;

		index = (index + step + count) % count;
		snprintf(path, sizeof(path), "%s%s.map", cache_files_map_directory(), playtest_maps[index]);
		if ((file = fopen(path, "rb")) != NULL)
		{
			fclose(file);
			snprintf(path, sizeof(path), "levels\\test\\%s\\%s", playtest_maps[index], playtest_maps[index]);
			printf("halo: playtest: to %s\n", path);
			main_set_map_name(path);
			return;
		}
	}
}

/* Back with the D-pad's up (dc_xbox_input.c): the other game type, slayer
or capture the flag, the map started again with it */
void halo_dc_playtest_switch_gametype(void)
{
	extern char *main_get_map_name(void); /* (main.h) */
	extern void main_set_map_name(char const *map_name);
	char path[256];

	playtest_gametype = playtest_gametype == 0 ? 1 : 0;
	snprintf(path, sizeof(path), "%s", main_get_map_name());
	printf("halo: playtest: %s on %s\n", PLAYTEST_GAMETYPE, path);
	main_set_map_name(path);
}

/* the first menu (dc_xbox_input.c): a player profile, "Player", when there
is none, so the menus' profile screens have one to choose (the game makes
one only through the on-screen keyboard) */
void halo_dc_playtest_menu(void)
{
	static boolean checked = FALSE;
	static wchar_t name[] = L"Player";
	word count = 1;
	long index;

#ifdef HALO_DC_TEST_MAP_LOOP
	{
		extern volatile unsigned long halo_dc_frames_presented; /* dc_bench.c */
		unsigned long frame = halo_dc_frames_presented;

		/* (the menus came up: counted from here) */
		if (map_loop.pending && map_loop.changes % (MAP_LOOP_MAPS + 1) == 0)
		{
			map_loop.pending = FALSE;
			map_loop.since = frame;
			printf("halo: map loop: the menus, round %lu of %d done\n", map_loop.changes / (MAP_LOOP_MAPS + 1),
				HALO_DC_TEST_MAP_LOOP);
		}
		if (!map_loop.pending && !map_loop.done && map_loop.changes &&
			map_loop.changes % (MAP_LOOP_MAPS + 1) == 0 && frame - map_loop.since >= MAP_LOOP_FRAMES)
		{
			map_loop.pending = TRUE;
			map_loop.changes++;
			printf("halo: map loop: change %lu, from the menus\n", map_loop.changes);
			halo_dc_playtest_switch_map(1);
		}
	}
#endif

	if (checked)
		return;
	checked = TRUE;
	player_profiles_enumerate_available_to_local_player_index(NONE, &count, &index, FALSE);
	if ((short)count > 0)
		return;
	index = player_profile_new(0, name);
	/* (the saved games enumerated again, as when a memory unit comes or goes:
	the menus' lists take a profile as usable once that has checked it) */
	saved_game_files_notify_memory_units_changed();
	printf("halo: playtest: the profile \"Player\" %s\n", index != NONE ? "made" : "could not be made");
}

/* each frame (dc_xbox_input.c): the target's spawns and deaths in the log;
with --autofire (the check's build, never a play disc's), its first life
put just before the first player, in the line of fire */
void halo_dc_playtest_update(unsigned long frame)
{
	static long unit_seen = NONE;
	static boolean placed = FALSE;
	struct player_datum *target;

#ifdef HALO_DC_TEST_MAP_LOOP
	/* (each map MAP_LOOP_FRAMES frames, then the next; after the last of a round, the menus) */
	if (!map_loop.pending && !map_loop.done && frame - map_loop.since >= MAP_LOOP_FRAMES &&
		map_loop.changes > (unsigned long)HALO_DC_TEST_MAP_LOOP * (MAP_LOOP_MAPS + 1))
	{
		/* (the map after the last round's menus: done, the bench's line read here) */
		map_loop.done = TRUE;
		printf("halo: map loop: done, %lu changes\n", map_loop.changes);
	}
	if (!map_loop.pending && !map_loop.done && frame - map_loop.since >= MAP_LOOP_FRAMES)
	{
		extern void main_goto_main_menu(void); /* (main.c) */

		map_loop.pending = TRUE;
		map_loop.changes++;
		if (map_loop.changes % (MAP_LOOP_MAPS + 1) == 0)
		{
			printf("halo: map loop: change %lu, to the menus\n", map_loop.changes);
			main_goto_main_menu();
		}
		else
		{
			printf("halo: map loop: change %lu\n", map_loop.changes);
			halo_dc_playtest_switch_map(1);
		}
	}
#endif
	if (playtest_target == NONE)
		return;
	if (!playtest_name_shown && frame - playtest_map_frame >= 60)
	{
		/* (the map's name, from its path, in the first player's HUD) */
		extern char *main_get_map_name(void); /* (main.h) */
		char const *name = strrchr(main_get_map_name(), '\\');
		wchar_t text[32];
		int index;

		name = name ? name + 1 : main_get_map_name();
		for (index = 0; name[index] && index < 31; index++)
			text[index] = (wchar_t)name[index];
		text[index] = 0;
		hud_print_message(0, text);
		playtest_name_shown = TRUE;
	}
	if (!playtest_counted && frame - playtest_map_frame >= 150)
	{
		/* (the weapons the game engine placed, against the scenario's netgame equipment) */
		struct object_iterator iterator;
		struct object_datum *object;
		int lying = 0;

		object_iterator_new(&iterator, _object_mask_weapon, 0);
		while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
		{
			if (object->object.parent_object_index == NONE)
				lying++;
		}
		printf("halo: playtest: %d weapons on the floor; the scenario's netgame equipment %ld\n", lying,
			(long)global_scenario_get()->netgame_equipment.count);
		playtest_counted = TRUE;
	}
	target = player_get(playtest_target);
	if (target->unit_index != unit_seen)
	{
		if (target->unit_index == NONE)
			printf("halo: playtest: the target died (deaths %d) at frame %lu\n",
				target->statistics.deaths, frame);
		else
		{
			real_point3d const *at = &object_get(target->unit_index)->object.position;

			printf("halo: playtest: the target spawned at %.1f,%.1f,%.1f at frame %lu\n", at->x, at->y, at->z,
				frame);
		}
		unit_seen = target->unit_index;
	}
#ifdef HALO_DC_AUTOFIRE
	if (!placed && frame >= 115 && target->unit_index != NONE)
	{
		long player_index = local_player_get_player_index(0);
		struct object_datum *player_unit;
		real_point3d position;
		real_vector3d forward, back;

		if (player_index == NONE || player_get(player_index)->unit_index == NONE)
			return;
		player_unit = object_get(player_get(player_index)->unit_index);
		forward = player_unit->object.forward;
		forward.k = 0.0f;
		normalize3d(&forward);
		position.x = player_unit->object.position.x + forward.i * 1.2f;
		position.y = player_unit->object.position.y + forward.j * 1.2f;
		position.z = player_unit->object.position.z;
		back.i = -forward.i;
		back.j = -forward.j;
		back.k = 0.0f;
		object_set_position(target->unit_index, &position, &back, global_up3d);
		placed = TRUE;
		printf("halo: playtest: the target put before the player at frame %lu\n", frame);
	}
#else
	(void)placed;
#endif
}

#endif

/* PROBE (build.py --test-census, phase N109: the worst cases): from frame
300 every local player goes through the census's phases, CENSUS_PHASE
frames each (three bench lines: the first settles, the next two are read),
the same thing at once in every view: each weapon held (idle, firing,
zoomed), the grenades, the powerups, the flashlight, a hit's flare, a
teleport's jump, a ring of players in each other's views, then on Blood
Gulch the vehicles in the field (driven, the gun, a passenger's seat), the
ball and the flag. The game's ammunition never runs
out and the players do not die; each phase begins with
the decals and the dropped things cleared, so it measures its own. The log
says "halo: census: phase N NAME frames A-B" for bench.py's lines (frame A
exclusive, B inclusive). Never a play disc's */
#ifdef HALO_DC_TEST_CENSUS
#include "game/cheats.h"
#include "objects/damage.h"
#include "units/vehicle_definitions.h"
#include "items/weapon_definitions.h"
#include "items/equipment_definitions.h"
#include "cache/cache_files.h"
#include "scenario/scenario.h"
#include "game/game_engine.h"

#define CENSUS_DAMAGE_EFFECT_TAG 'jpt!' /* (damage_effect_definitions.h wants the materials' header) */
#define CENSUS_FIRST_FRAME 300
#define CENSUS_PHASE 180

struct census_phase
{
	char const *name;
	char kind; /* b base, w weapon, g grenade, c camouflage, o overshield, l flashlight, h hit, j jump, r ring,
		f field, v vehicle */
	char const *what; /* the weapon's or vehicle's tag (a piece of its name), the grenade's index ("0", "1") */
	char trigger; /* 0 none, 1 held, 2 pulsed (3 frames on, 3 off) */
	char zoom; /* the zoom button pulsed at the phase's start (1), twice (2) */
	char const *seat; /* a vehicle's seat (a piece of its label) */
	char drive; /* the stick forward, the view turning */
};

static struct census_phase const census_plan[] = {
	{ "base", 'b', NULL, 0, 0, NULL, 0 },
	{ "ar-fire", 'b', NULL, 1, 0, NULL, 0 },
	{ "pistol", 'w', "weapons\\pistol\\pistol", 0, 0, NULL, 0 },
	{ "pistol-fire", 'w', "weapons\\pistol\\pistol", 2, 0, NULL, 0 },
	{ "pistol-zoom", 'w', "weapons\\pistol\\pistol", 0, 1, NULL, 0 },
	{ "sniper", 'w', "sniper rifle\\sniper rifle", 0, 0, NULL, 0 },
	{ "sniper-fire", 'w', "sniper rifle\\sniper rifle", 2, 0, NULL, 0 },
	{ "sniper-zoom", 'w', "sniper rifle\\sniper rifle", 0, 1, NULL, 0 },
	{ "sniper-zoom2", 'w', "sniper rifle\\sniper rifle", 0, 2, NULL, 0 },
	{ "rocket", 'w', "rocket launcher\\rocket launcher", 0, 0, NULL, 0 },
	{ "rocket-fire", 'w', "rocket launcher\\rocket launcher", 2, 0, NULL, 0 },
	{ "rocket-zoom", 'w', "rocket launcher\\rocket launcher", 0, 1, NULL, 0 },
	{ "shotgun", 'w', "shotgun\\shotgun", 0, 0, NULL, 0 },
	{ "shotgun-fire", 'w', "shotgun\\shotgun", 2, 0, NULL, 0 },
	{ "ppistol", 'w', "plasma pistol\\plasma pistol", 0, 0, NULL, 0 },
	{ "ppistol-fire", 'w', "plasma pistol\\plasma pistol", 2, 0, NULL, 0 },
	{ "ppistol-charge", 'w', "plasma pistol\\plasma pistol", 1, 0, NULL, 0 },
	{ "prifle", 'w', "plasma rifle\\plasma rifle", 0, 0, NULL, 0 },
	{ "prifle-fire", 'w', "plasma rifle\\plasma rifle", 1, 0, NULL, 0 },
	{ "needler", 'w', "needler\\", 0, 0, NULL, 0 },
	{ "needler-fire", 'w', "needler\\", 1, 0, NULL, 0 },
	{ "base2", 'w', "assault rifle\\assault rifle", 0, 0, NULL, 0 },
	{ "frag", 'g', "0", 0, 0, NULL, 0 },
	{ "plasma-grenade", 'g', "1", 0, 0, NULL, 0 },
	{ "flashlight", 'l', NULL, 0, 0, NULL, 0 },
	{ "hit", 'h', NULL, 0, 0, NULL, 0 },
	{ "jump", 'j', NULL, 0, 0, NULL, 0 },
	{ "base3", 'b', NULL, 0, 0, NULL, 0 },
	{ "camo", 'c', NULL, 0, 0, NULL, 0 },
	{ "camo-fire", 'c', NULL, 1, 0, NULL, 0 },
	{ "overshield", 'o', NULL, 0, 0, NULL, 0 },
	/* (on a ring 6 across, facing its middle: each view sees the others close) */
	{ "ring", 'r', NULL, 0, 0, NULL, 0 },
	{ "ring-hit", 'h', NULL, 0, 0, NULL, 0 },
	{ "ring-camo", 'c', NULL, 0, 0, NULL, 0 },
	{ "ring-overshield", 'o', NULL, 0, 0, NULL, 0 },
	{ "ring-needler", 'w', "needler\\", 0, 0, NULL, 0 },
	{ "ring2", 'w', "assault rifle\\assault rifle", 0, 0, NULL, 0 },
	{ "field", 'f', NULL, 0, 0, NULL, 0 },
	{ "warthog", 'v', "\\warthog\\", 0, 0, "driver", 0 },
	{ "warthog-drive", 'v', "\\warthog\\", 0, 0, "driver", 1 },
	{ "warthog-gunner", 'v', "\\warthog\\", 1, 0, "gunner", 0 },
	{ "warthog-passenger", 'v', "\\warthog\\", 0, 0, "passenger", 0 },
	{ "ghost", 'v', "ghost", 0, 0, "driver", 0 },
	{ "ghost-drive-fire", 'v', "ghost", 1, 0, "driver", 1 },
	{ "scorpion", 'v', "scorpion", 0, 0, "driver", 0 },
	{ "scorpion-drive-fire", 'v', "scorpion", 2, 0, "driver", 1 },
	{ "banshee", 'v', "banshee", 0, 0, "driver", 1 },
	{ "field2", 'f', NULL, 0, 0, NULL, 0 },
	/* (last: a dropped ball or flag is the game engine's, never deleted here. No death: a kill with the ball and
	the flag lying about stops the program in object_delete_initial_recursive (N109's runs), and the first run's
	death read the death's camera 24 Flycast ms under the spawn at 4 views; N96's fight measures deaths) */
	{ "ball", 'w', "ball\\ball", 0, 0, NULL, 0 },
	{ "flag", 'w', "flag\\flag", 0, 0, NULL, 0 },
};

/* (build.py --test-census-only NAMES, phase DUDP: the phases run, by their
plan's index, in the order named; without it the whole plan) */
static int census_order[64];
static int census_order_count = -1;

static void census_order_make(void)
{
#ifdef HALO_DC_TEST_CENSUS_ONLY
	char const *names = HALO_DC_TEST_CENSUS_ONLY;

	census_order_count = 0;
	while (*names && census_order_count < (int)NUMBEROF(census_order))
	{
		char const *end = names;
		int index;

		while (*end && *end != ',')
			end++;
		for (index = 0; index < (int)NUMBEROF(census_plan); index++)
		{
			if (strlen(census_plan[index].name) == (size_t)(end - names) &&
				!strncmp(census_plan[index].name, names, (size_t)(end - names)))
			{
				census_order[census_order_count++] = index;
				break;
			}
		}
		if (index == (int)NUMBEROF(census_plan))
			printf("halo: census: no phase %.*s\n", (int)(end - names), names);
		names = *end ? end + 1 : end;
	}
#else
	int index;

	for (index = 0; index < (int)NUMBEROF(census_plan); index++)
		census_order[index] = index;
	census_order_count = (int)NUMBEROF(census_plan);
#endif
}

static struct
{
	int phase; /* the phase begun, -1 before */
	unsigned long frame; /* the frame planned */
	boolean field_known; /* Blood Gulch: the field's slots */
	real_point3d home[4], far[4], slot[4];
	real home_yaw[4], slot_yaw;
	real_point3d ring[4];
	real ring_yaw[4];
	boolean on_ring;
	long weapon_tag[4]; /* the weapon tag given (NONE: the spawn's) */
	long vehicle[4];
	long hit_tag;
	short move_y[4];
	int buttons[4];
	real yaw[4];
} census = { .phase = -1 };

static long census_tag(tag group, char const *what)
{
	struct tag_iterator iterator;
	long index;

	tag_iterator_new(&iterator, group);
	while ((index = tag_iterator_next(&iterator)) != NONE)
	{
		char const *name = tag_get_name(index);

		if (name && name_holds(name, what))
			return index;
	}
	return NONE;
}

static void census_list(tag group, char const *what)
{
	struct tag_iterator iterator;
	long index;

	printf("halo: census: %s:", what);
	tag_iterator_new(&iterator, group);
	while ((index = tag_iterator_next(&iterator)) != NONE)
		printf(" [%s]", tag_get_name(index) ? tag_get_name(index) : "?");
	printf("\n");
}

static long census_unit(short local)
{
	long player_index = local_player_get_player_index(local);

	return player_index == NONE ? NONE : player_get(player_index)->unit_index;
}

/* the floor below a point: the structure's first surface down from 1.5 above it */
static boolean census_floor(real_point3d *at)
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

static void census_put(short local, real_point3d const *at, real yaw)
{
	long unit_index = census_unit(local);
	real_vector3d forward;

	if (unit_index == NONE)
		return;
	forward.i = cosf(yaw);
	forward.j = sinf(yaw);
	forward.k = 0.0f;
	object_set_position(unit_index, at, &forward, global_up3d);
	census.yaw[local] = yaw;
}

/* the views' facing each frame: the yaw, a little down (rounds and
grenades land some 10 units ahead); turning when driven */
static void census_face(short local, real yaw)
{
	real_vector3d toward;

	real down = census.on_ring ? -0.05f : -0.2f;

	toward.i = cosf(yaw);
	toward.j = sinf(yaw);
	toward.k = down;
	normalize3d(&toward);
	player_control_set_facing(local, &toward);
}

static void census_give_weapon(short local, long tag)
{
	long unit_index = census_unit(local), weapon, dropped = NONE;
	struct unit_datum *unit;
	struct object_placement_data placement;

	if (unit_index == NONE || tag == NONE || census.weapon_tag[local] == tag)
		return;
	unit = unit_get(unit_index);
	if (unit->unit.current_weapon_index >= 0)
		dropped = unit->unit.weapon_object_indices[unit->unit.current_weapon_index];
	if (dropped != NONE && !unit_drop_current_weapon(unit_index, TRUE))
		return;
	if (dropped != NONE && object_try_and_get_and_verify_type(dropped, _object_mask_weapon) &&
		object_get(dropped)->object.parent_object_index == NONE &&
		!name_holds(tag_get_name(object_get(dropped)->definition_index), "flag\\flag") &&
		!name_holds(tag_get_name(object_get(dropped)->definition_index), "ball\\ball"))
	{
		object_delete(dropped);
	}
	object_placement_data_new(&placement, tag, NONE);
	placement.position = unit->object.position;
	weapon = object_new(&placement);
	if (weapon == NONE)
		return;
	if (!unit_add_weapon_to_inventory(unit_index, weapon, TRUE))
	{
		object_delete(weapon);
		return;
	}
	census.weapon_tag[local] = tag;
}

static void census_leave_vehicle(short local)
{
	long unit_index = census_unit(local);

	if (unit_index != NONE && object_get(unit_index)->object.parent_object_index != NONE)
		unit_scripting_exit_vehicle(unit_index);
	if (census.vehicle[local] != NONE)
	{
		if (object_try_and_get_and_verify_type(census.vehicle[local], _object_mask_vehicle))
			object_delete(census.vehicle[local]);
		census.vehicle[local] = NONE;
	}
}

static void census_enter_vehicle(short local, long tag, char const *seat_piece)
{
	long unit_index = census_unit(local), vehicle;
	struct object_placement_data placement;
	struct unit_definition *definition;
	short seat_index;

	if (unit_index == NONE || tag == NONE)
		return;
	object_placement_data_new(&placement, tag, NONE);
	placement.position = census.slot[local];
	placement.position.z += 0.4f;
	placement.forward.i = cosf(census.slot_yaw);
	placement.forward.j = sinf(census.slot_yaw);
	placement.forward.k = 0.0f;
	placement.up = *global_up3d;
	{
		/* (the CTF variant's set refuses a ghost or a scorpion: the PC set,
		which takes any, for this object alone) */
		struct game_variant_options *options = (struct game_variant_options *)game_variant_options_get();
		byte was = options->vehicle_set[0];

		options->vehicle_set[0] = VARIANT_VEHICLE_SET_PC;
		vehicle = object_new(&placement);
		options->vehicle_set[0] = was;
	}
	if (vehicle == NONE)
	{
		printf("halo: census: player %d: no vehicle made\n", local);
		return;
	}
	census.vehicle[local] = vehicle;
	definition = unit_definition_get(tag);
	for (seat_index = 0; seat_index < definition->unit.seats.count; seat_index++)
	{
		struct unit_seat *seat = TAG_BLOCK_GET_ELEMENT(&definition->unit.seats, seat_index, struct unit_seat);

		if (!name_holds(seat->label, seat_piece))
			continue;
		unit_scripting_enter_vehicle(unit_index, vehicle, seat->label);
		if (object_get(unit_index)->object.parent_object_index != NONE)
		{
			printf("halo: census: player %d in %s, seat %s\n", local, tag_get_name(tag), seat->label);
			return;
		}
	}
	printf("halo: census: player %d: no %s seat in %s\n", local, seat_piece, tag_get_name(tag));
}

static void census_hit(short local)
{
	long unit_index = census_unit(local);
	struct damage_data damage;
	struct object_datum *object;

	if (unit_index == NONE || census.hit_tag == NONE)
		return;
	object = object_get(unit_index);
	damage_data_new(&damage, census.hit_tag);
	damage.flags = FLAG(_damage_from_weapon_bit);
	damage.origin = object->object.bounding_sphere_center;
	damage.origin.x += cosf(census.yaw[local]) * 5.0f;
	damage.origin.y += sinf(census.yaw[local]) * 5.0f;
	damage.epicenter = object->object.bounding_sphere_center;
	damage.direction.i = -cosf(census.yaw[local]);
	damage.direction.j = -sinf(census.yaw[local]);
	damage.direction.k = 0.0f;
	damage.location = object->object.location;
	object_cause_damage(&damage, unit_index, NONE, NONE, NONE, NULL);
}

/* the census's first frame: where each player is, the flags (the far
points of the jump), Blood Gulch's field */
static void census_begin(void)
{
	extern unsigned char hs_compile_and_evaluate(const char *expression);
	struct object_iterator iterator;
	struct object_datum *object;
	real_point3d flags[2];
	int flag_count = 0;
	short local;
	char const *scenario = global_scenario_index != NONE ? tag_get_name(global_scenario_index) : NULL;

	census_list(WEAPON_DEFINITION_TAG, "weapons");
	census_list(VEHICLE_DEFINITION_TAG, "vehicles");
	census_list(EQUIPMENT_DEFINITION_TAG, "equipment");
	cheat.infinite_ammo = TRUE;
	cheat.deathless_player = TRUE;
	census.hit_tag = census_tag(CENSUS_DAMAGE_EFFECT_TAG, "pistol\\bullet");
	if (census.hit_tag == NONE)
		census.hit_tag = census_tag(CENSUS_DAMAGE_EFFECT_TAG, "bullet");
	printf("halo: census: the hit's damage: %s\n", census.hit_tag != NONE ? tag_get_name(census.hit_tag) : "none");
	object_iterator_new(&iterator, _object_mask_weapon, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL && flag_count < 2)
	{
		char const *name = tag_get_name(object->definition_index);

		if (name && name_holds(name, "flag\\flag") && object->object.parent_object_index == NONE)
			flags[flag_count++] = object->object.position;
	}
	for (local = 0; local < 4; local++)
	{
		long unit_index = census_unit(local);
		real_vector3d const *forward;

		census.weapon_tag[local] = NONE;
		census.vehicle[local] = NONE;
		if (unit_index == NONE)
			continue;
		census.home[local] = object_get(unit_index)->object.position;
		forward = &object_get(unit_index)->object.forward;
		census.home_yaw[local] = atan2f(forward->j, forward->i);
		census.yaw[local] = census.home_yaw[local];
		/* (the far point: 2 units off the flag farther from home) */
		census.far[local] = census.home[local];
		if (flag_count == 2)
		{
			real_point3d const *a = &flags[0], *b = &flags[1];
			real da = (a->x - census.home[local].x) * (a->x - census.home[local].x) +
				(a->y - census.home[local].y) * (a->y - census.home[local].y);
			real db = (b->x - census.home[local].x) * (b->x - census.home[local].x) +
				(b->y - census.home[local].y) * (b->y - census.home[local].y);

			census.far[local] = da > db ? *a : *b;
			census.far[local].x += 2.0f;
			if (!census_floor(&census.far[local]))
				census.far[local] = census.home[local];
		}
		printf("halo: census: player %d home %.1f,%.1f,%.1f yaw %.2f far %.1f,%.1f,%.1f\n", local,
			census.home[local].x, census.home[local].y, census.home[local].z, census.home_yaw[local],
			census.far[local].x, census.far[local].y, census.far[local].z);
	}
	if (scenario && name_holds(scenario, "bloodgulch"))
	{
		/* (Blood Gulch's field: a row across the canyon's middle, 10 apart,
		facing up the canyon to the blue base) */
		real dx = -30.0f, dy = 41.0f, length = sqrtf(dx * dx + dy * dy);

		census.slot_yaw = atan2f(dy, dx);
		census.field_known = TRUE;
		for (local = 0; local < 4; local++)
		{
			real offset = ((real)local - 1.5f) * 10.0f;

			census.slot[local].x = 70.0f + dy / length * offset;
			census.slot[local].y = -120.0f - dx / length * offset;
			census.slot[local].z = 18.5f;
			if (!census_floor(&census.slot[local]))
				census.field_known = FALSE;
			printf("halo: census: field slot %d %.1f,%.1f,%.1f\n", local, census.slot[local].x, census.slot[local].y,
				census.slot[local].z);
		}
	}
	/* (the ring: about the field's middle on Blood Gulch, else about the
	first player's home; each player a quarter turn apart, facing the middle) */
	{
		real_point3d centre = census.field_known ? census.slot[0] : census.home[0];

		if (census.field_known)
		{
			centre.x = (census.slot[1].x + census.slot[2].x) * 0.5f;
			centre.y = (census.slot[1].y + census.slot[2].y) * 0.5f;
			centre.z = (census.slot[1].z + census.slot[2].z) * 0.5f;
		}
		for (local = 0; local < 4; local++)
		{
			real angle = (real)local * (_pi / 2.0f) + _pi / 4.0f;

			census.ring[local].x = centre.x + cosf(angle) * 3.0f;
			census.ring[local].y = centre.y + sinf(angle) * 3.0f;
			census.ring[local].z = centre.z;
			if (!census_floor(&census.ring[local]))
				census.ring[local] = census.home[local];
			census.ring_yaw[local] = angle + _pi;
		}
	}
	(void)hs_compile_and_evaluate;
}

static void census_phase_begin(int index, unsigned long frame)
{
	extern unsigned char hs_compile_and_evaluate(const char *expression);
	struct census_phase const *phase = &census_plan[census_order[index]];
	struct census_phase const *was = index > 0 ? &census_plan[census_order[index - 1]] : NULL;
	short local;

	printf("halo: census: phase %d %s frames %lu-%lu\n", index, phase->name, frame,
		frame + CENSUS_PHASE);
	/* (what the last phase left: its decals and the things dropped) */
	if (phase->kind == 'r')
		census.on_ring = TRUE;
	if (phase->kind == 'f' || phase->kind == 'v' || phase->kind == 'j')
		census.on_ring = FALSE;
	hs_compile_and_evaluate("rasterizer_decals_flush");
	hs_compile_and_evaluate("garbage_collect_now");
	for (local = 0; local < 4; local++)
	{
		long unit_index = census_unit(local);
		struct unit_datum *unit;

		if (unit_index == NONE)
			continue;
		unit = unit_get(unit_index);
		if (was && was->kind == 'l')
			unit_set_desired_flashlight_state(unit_index, FALSE);
		if (was && was->kind == 'c' && phase->kind != 'c')
		{
			SET_FLAG(unit->unit.flags, _unit_active_camouflaged_bit, FALSE);
			SET_FLAG(unit->unit.flags, _unit_super_camouflaged_bit, FALSE);
			unit->unit.active_camouflage = 0.0f;
		}
		if (was && was->kind == 'o')
			unit->object.shield_vitality = MIN(unit->object.shield_vitality, 1.0f);
		if (was && was->kind == 'j')
			census_put(local, &census.home[local], census.home_yaw[local]);
		if (was && was->kind == 'v')
			census_leave_vehicle(local);
		switch (phase->kind)
		{
		case 'w':
			census_give_weapon(local, census_tag(WEAPON_DEFINITION_TAG, phase->what));
			if (census_tag(WEAPON_DEFINITION_TAG, phase->what) == NONE && local == 0)
				printf("halo: census: no weapon %s\n", phase->what);
			break;
		case 'g':
			unit->unit.current_grenade_index = (char)(phase->what[0] - '0');
			unit->unit.grenade_counts[phase->what[0] - '0'] = 4;
			break;
		case 'l':
			unit_set_desired_flashlight_state(unit_index, TRUE);
			break;
		case 'o':
			if (!object_double_charge_shield(unit_index) && local == 0)
				printf("halo: census: the overshield refused\n");
			break;
		case 'r':
			census_put(local, &census.ring[local], census.ring_yaw[local]);
			break;
		case 'f':
			if (census.field_known)
				census_put(local, &census.slot[local], census.slot_yaw);
			break;
		case 'v':
			if (!census.field_known)
				break;
			census_put(local, &census.slot[local], census.slot_yaw);
			census_enter_vehicle(local, census_tag(VEHICLE_DEFINITION_TAG, phase->what), phase->seat);
			break;
		}
	}
}

/* once a frame (dc_xbox_input.c's first poll of it) */
static void census_plan_frame(unsigned long frame)
{
	struct census_phase const *phase;
	int index, phase_frame;
	short local;

	if (frame < CENSUS_FIRST_FRAME)
		return;
	if (census_order_count < 0)
		census_order_make();
	if (census.phase < 0)
		census_begin();
#ifdef HALO_DC_PARTICLE_RUNS_PICTURES
	/* (PROBE, phase DUDP's DP: at CENSUS_FIRST_FRAME plus PICTURES frames the
	game's time stops and the frame is shown with the particle runs off, the
	additive ones, all, 240 frames each: "halo: gallery: NAME (" for bench.py's
	screenshots) */
	{
		extern int dc_particle_runs_mode;
		extern unsigned char hs_compile_and_evaluate(const char *expression);
		static char const *const modes[] = { "runs-off", "runs-additive", "runs-all" };
		unsigned long at = CENSUS_FIRST_FRAME + HALO_DC_PARTICLE_RUNS_PICTURES;

		if (frame == at)
			hs_compile_and_evaluate("game_speed 0");
		if (frame >= at)
		{
			unsigned long step = (frame - at) / 240;

			if (step < 3)
			{
				dc_particle_runs_mode = (int)step;
				if ((frame - at) % 240 == 60)
					printf("halo: gallery: %s (frame %lu)\n", modes[step], frame);
			}
			else if (step == 3 && (frame - at) % 240 == 0)
				printf("halo: gallery: done\n");
			for (local = 0; local < 4; local++)
				census.buttons[local] = 0;
			return;
		}
	}
#endif
	index = (int)((frame - CENSUS_FIRST_FRAME) / CENSUS_PHASE);
	if (index >= census_order_count)
	{
		if (census.phase == census_order_count - 1)
		{
			printf("halo: census: done at frame %lu\n", frame);
			census.phase = census_order_count;
		}
		for (local = 0; local < 4; local++)
		{
			census.buttons[local] = 0;
			census.move_y[local] = 0;
		}
		return;
	}
	if (index != census.phase)
	{
		census.phase = index;
		census_phase_begin(index, CENSUS_FIRST_FRAME + (unsigned long)index * CENSUS_PHASE);
	}
	phase = &census_plan[census_order[index]];
	phase_frame = (int)((frame - CENSUS_FIRST_FRAME) % CENSUS_PHASE);
	for (local = 0; local < 4; local++)
	{
		long unit_index = census_unit(local);
		int buttons = 0;

		census.move_y[local] = 0;
		if (unit_index == NONE)
		{
			census.buttons[local] = 0;
			continue;
		}
		if (phase->trigger == 1 || (phase->trigger == 2 && phase_frame % 6 < 3))
			buttons |= 1;
		if (phase->zoom && (phase_frame == 10 || phase_frame == 11 || (phase->zoom == 2 &&
			(phase_frame == 30 || phase_frame == 31))))
			buttons |= 8;
		if (phase->kind == 'g' && phase_frame % 30 < 4)
			buttons |= 2;
		if (phase->kind == 'c')
			cheat_active_camouflage_local_player(local);
		if (phase->kind == 'h' && phase_frame % 20 == 5)
			census_hit(local);
		if (phase->kind == 'j' && (phase_frame == 30 || phase_frame == 90 || phase_frame == 150))
		{
			if (phase_frame == 90)
				census_put(local, &census.home[local], census.home_yaw[local]);
			else
				census_put(local, &census.far[local], census.home_yaw[local] + _pi);
		}
		if (phase->drive)
		{
			census.move_y[local] = 32767;
			census.yaw[local] = census.slot_yaw + (real)phase_frame * (_pi / 6.0f) / 30.0f;
		}
		census_face(local, census.yaw[local]);
		census.buttons[local] = buttons;
	}
}

/* each input poll (dc_xbox_input.c): the port's player's stick forward,
and its buttons (1 the trigger, 2 a grenade, 8 the zoom); -1 before the
census and after it */
int halo_dc_test_census_input(int port, unsigned long frame, short *move_y)
{
	short local;

	if (census.frame != frame || census.phase < 0)
	{
		census.frame = frame;
		census_plan_frame(frame);
	}
	if (census.phase < 0 || census.phase >= census_order_count)
		return -1;
	for (local = 0; local < 4; local++)
	{
		long player_index = local_player_get_player_index(local);

		if (player_index != NONE && player_get(player_index)->network_player_data.controller_index == port)
		{
			*move_y = census.move_y[local];
			return census.buttons[local];
		}
	}
	return -1;
}
#endif

#ifdef HALO_DC_PROBE_HV_EVERY
/* ---------- phase HV3's live check (bench.py MAP-4p-ctf-every-*): a CTF game as it runs, stopped for HV_EVERY_SHOTS pictures. From
HV_EVERY_FIRST, every HV_EVERY_STEP frames the game's time is stopped (the picture is the frame the build shows, the fire and
the players where they were), its 45th frame is the picture ("route: view N shown", bench.py's route scenes copy the screenshot
taken after it), and after HV_EVERY_HOLD frames the game runs on. The shots are one frame later each, so that both of the
structure list's frame parities are drawn. The check build tells its meshlets on the picture's frame (dc_hv_check_print). The
route's report is the frames in between; "route: done" ends it. */
#define HV_EVERY_FIRST 300
#define HV_EVERY_STEP 150
#define HV_EVERY_HOLD 80
#define HV_EVERY_SETTLE 45
#define HV_EVERY_SHOTS 10
#ifdef HALO_DC_HV_CHECK
#include "dc_hv.h"
#endif
extern unsigned char hs_compile_and_evaluate(const char *expression);

void halo_dc_hv_every(unsigned long frame)
{
	static unsigned long last, shot_frame;
	static int begun, shot, frozen;

	if (frame == last || frame < HV_EVERY_FIRST)
		return;
	last = frame;
	if (!begun)
	{
		begun = TRUE;
		dc_bench_route_begin();
		dc_bench_route_step(0, "every");
		shot_frame = frame;
	}
	if (shot >= HV_EVERY_SHOTS)
		return;
#ifdef HALO_DC_HV_CHECK
	dc_hv_check_print = FALSE;
#endif
	if (frame == shot_frame && !frozen)
	{
		hs_compile_and_evaluate("game_speed 0");
		frozen = TRUE;
	}
	else if (frozen && frame == shot_frame + HV_EVERY_SETTLE)
	{
#ifdef HALO_DC_HV_CHECK
		dc_hv_check_print = TRUE;
#endif
		printf("route: view %d shown: frame %lu, stop %d\n", shot + 1, frame, shot + 1);
	}
	else if (frozen && frame >= shot_frame + HV_EVERY_HOLD)
	{
		hs_compile_and_evaluate("game_speed 1");
		frozen = FALSE;
		if (++shot >= HV_EVERY_SHOTS)
		{
			dc_bench_route_end();
			printf("route: done\n");
			return;
		}
		shot_frame += HV_EVERY_STEP + 1;
	}
}
#endif

#ifdef HALO_DC_TEST_TOUR
/* ---------- PROBE (phase MX, build.py --test-tour FILE, never a play
build): the map census's tour. The file (made by tools/map_census.py) gives
TOUR_START, TOUR_SETTLE and TOUR_MEASURE (frames), TOUR_PITCH (degrees, the
second pitch: a look down) and tour_points: a point (kind 0) is one place,
on the floor below it; a column (kind 1) is every floor at x, y between z
and z_low with a ceiling over head height, so a grid finds each level of a
map. Each place is seen in 16 directions (8 headings, 2 pitches): every
local player stands there, a little out along its own heading, the
players' headings spread evenly round (4 views: 4 placements a place; 2
views: 8), so no player sees another. A placement settles TOUR_SETTLE
frames (its first frames load what it had not seen), then is measured
TOUR_MEASURE frames; each view is timed apart (dc_bench.h), and the
placement's "tour:" line printed. The game goes on: a real game's other
work stays in the frame */
#include "dc_bench.h"
#include <math.h>

#include HALO_DC_TEST_TOUR_FILE

/* the floor below (x, y, z) down to z_low: its height, or FALSE */
static boolean tour_floor(real x, real y, real z, real z_low, real *floor, real *normal_k)
{
	struct collision_result collision;
	real_point3d point;
	real_vector3d down;

	point.x = x;
	point.y = y;
	point.z = z;
	down.i = 0.0f;
	down.j = 0.0f;
	down.k = z_low - z;
	if (down.k > -0.05f ||
		!collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
			&point, &down, NONE, &collision))
		return FALSE;
	*floor = collision.point.z;
	*normal_k = collision.plane.n.k;
	return TRUE;
}

#ifdef TOUR_STRESS
/* ---------- the stress bench (bench.py MAP-Np-stress, phase MX): a fixed path through the map's worst views (a
census's, worst first: tour_stress, dreamcast/bench/stress/MAP-Np.h, map_census.py stress). From TOUR_START each of
TOUR_STRESS_STOPS stops holds TOUR_STRESS_TICKS of game time (the same path at any frame rate): local player i stands
at view (stop x players + i) of the list, facing its way, and fires its weapon in bursts (45 ticks in 90, the
ammunition endless) at what it sees. The effects' random numbers start from a constant, as the fight's do. Measured
as a route (dc_bench.c): every frame from the first stop to the last, less each stop's first TOUR_STRESS_CUT frames;
"route: summary", each stop's line and the five worst frames, then "route: done" */
#include "game/cheats.h"
#include "effects/particles.h"

#define TOUR_STRESS_CUT 8
#define TOUR_STRESS_COUNT ((int)(sizeof(tour_stress) / sizeof(tour_stress[0])))
#ifdef HALO_DC_PROBE_STRESS_PICS
/* (PROBE, phase HV3: the measure cut to 60 ticks a stop (past the 8 frames' cut, so the route's report ends), each stop seen for its picture: bench.py MAP-Np-stress-pics. Each stop's 45th
frame is the picture, and the check build's lines (dc_hv_check_print) are told on that frame) */
#undef TOUR_STRESS_TICKS
#define TOUR_STRESS_TICKS 60
extern unsigned char hs_compile_and_evaluate(const char *expression);
#endif
#ifdef HALO_DC_HV_CHECK
#include "dc_hv.h"
#endif

static struct
{
	int begun, ended, done, stop, players, revisit;
	unsigned long frame, revisit_frame;
	long stop_began, revisit_time;
	int frozen;
} stress;

/* after the measure each stop is seen again, still, for its picture: the view's line said once it has settled
(bench.py's route scenes copy the screenshot taken after it to MAP-Np-stress-view-N.png) */
#define STRESS_REVISIT_SETTLE 45
#define STRESS_REVISIT_HOLD 75

static void stress_place(int stop)
{
	short local;

	for (local = 0; local < stress.players; local++)
	{
		long player_index = local_player_get_player_index(local);
		int view = (stop * stress.players + local) % TOUR_STRESS_COUNT;
		real yaw = tour_stress[view].yaw * 0.0174533f, pitch = tour_stress[view].pitch * 0.0174533f;
		real floor, normal_k;
		real_point3d at;
		real_vector3d forward, facing;

		if (player_index == NONE || player_get(player_index)->unit_index == NONE ||
			!object_try_and_get(player_get(player_index)->unit_index))
			continue;
		forward.i = cosf(yaw);
		forward.j = sinf(yaw);
		forward.k = 0.0f;
		at.x = tour_stress[view].x;
		at.y = tour_stress[view].y;
		at.z = tour_floor(at.x, at.y, tour_stress[view].z + 0.5f, tour_stress[view].z - 3.0f, &floor, &normal_k) ?
			floor + 0.2f : tour_stress[view].z + 0.2f;
		object_set_position(player_get(player_index)->unit_index, &at, &forward, global_up3d);
		facing.i = cosf(yaw) * cosf(pitch);
		facing.j = sinf(yaw) * cosf(pitch);
		facing.k = sinf(pitch);
		player_control_set_facing(local, &facing);
	}
}

/* each player's facing held (a respawned player is put back at its view) */
static void stress_hold(void)
{
	short local;

	for (local = 0; local < stress.players; local++)
	{
		long player_index = local_player_get_player_index(local);
		int view = (stress.stop * stress.players + local) % TOUR_STRESS_COUNT;
		real yaw = tour_stress[view].yaw * 0.0174533f, pitch = tour_stress[view].pitch * 0.0174533f;
		real_vector3d facing;

		if (player_index == NONE || player_get(player_index)->unit_index == NONE)
			continue;
		facing.i = cosf(yaw) * cosf(pitch);
		facing.j = sinf(yaw) * cosf(pitch);
		facing.k = sinf(pitch);
		player_control_set_facing(local, &facing);
	}
}

void halo_dc_test_tour(unsigned long frame)
{
	static const char *const names[] = { "stop_1", "stop_2", "stop_3", "stop_4", "stop_5", "stop_6", "stop_7",
		"stop_8", "stop_9", "stop_10", "stop_11", "stop_12" };
	long now = game_time_get();

	if (stress.done || frame == stress.frame || frame < TOUR_START)
		return;
	stress.frame = frame;
	if (stress.ended)
	{
		/* (the revisits: stop N placed, its line said once settled, the next after the hold) */
#ifdef HALO_DC_HV_CHECK
		dc_hv_check_print = frame == stress.revisit_frame + STRESS_REVISIT_SETTLE;
#endif
#ifdef HALO_DC_PROBE_STRESS_PICS
		/* (the game's time stopped 30 ticks after the stop is placed, started again for the next: the picture is the same game
		tick whatever the build's speed (the animated shaders', the fire's and the HUD's phases are by game time); an
		unfrozen picture differs between a faster and a slower build in these alone) */
		if (frame == stress.revisit_frame + 1)
		{
			stress.revisit_time = now;
			stress.frozen = FALSE;
		}
		else if (frame > stress.revisit_frame + 1 && !stress.frozen && now - stress.revisit_time >= 30)
		{
			hs_compile_and_evaluate("game_speed 0");
			stress.frozen = TRUE;
		}
		if (frame == stress.revisit_frame + STRESS_REVISIT_SETTLE && !stress.frozen)
			printf("route: view not frozen at its picture: the stop's 30 ticks did not pass\n");
		if (stress.frozen && frame >= stress.revisit_frame + STRESS_REVISIT_SETTLE + STRESS_REVISIT_HOLD - 1)
		{
			hs_compile_and_evaluate("game_speed 1");
			stress.frozen = FALSE;
			stress.revisit_time = now;
		}
#endif
		if (frame == stress.revisit_frame + STRESS_REVISIT_SETTLE)
			printf("route: view %d shown: frame %lu, stop %d\n", stress.revisit + 1, frame, stress.revisit + 1);
		else if (frame >= stress.revisit_frame + STRESS_REVISIT_SETTLE + STRESS_REVISIT_HOLD)
		{
			if (++stress.revisit >= TOUR_STRESS_STOPS)
			{
				stress.done = TRUE;
				printf("route: done\n");
				return;
			}
			stress.stop = stress.revisit;
			stress_place(stress.revisit);
			stress.revisit_frame = frame;
		}
		stress_hold();
		return;
	}
	if (!stress.begun)
	{
		short local;

		stress.begun = TRUE;
		for (local = 0; local < 4 && local_player_get_player_index(local) != NONE; local++)
			;
		stress.players = local ? local : 1;
		*get_global_local_random_seed_address() = 0x4E40F16Au;
		cheat.infinite_ammo = TRUE;
		dc_bench_route_begin();
#ifdef HALO_DC_PROBE_BANDS
		dc_bench_bands_report(-1); /* (phase G1C's probe: the sums cleared, the first stop's settling left out) */
#endif
		stress.stop = 0;
		stress.stop_began = now;
		stress_place(0);
		dc_bench_route_step(0, names[0]);
		dc_bench_route_cut(TOUR_STRESS_CUT);
		return;
	}
	if (now - stress.stop_began < TOUR_STRESS_TICKS
#ifdef HALO_DC_PROBE_STRESS_HOLD
		/* (PROBE, phase G1C: the first stop held for good, the cache model's trace of the map's four worst views:
		bench.py MAP-Np-stress-hold) */
		|| TRUE
#endif
		)
	{
		stress_hold();
		return;
	}
#ifdef HALO_DC_PROBE_BANDS
	dc_bench_bands_report(stress.stop); /* (phase G1C's probe: the stop's bands, a line a view and kind) */
#endif
#ifdef HALO_DC_PROBE_STRESS_LOOP
	/* (PROBE, phase N121: the path again from its first stop, for good: an A/B's windows each see the whole path) */
	if (stress.stop + 1 >= TOUR_STRESS_STOPS)
		stress.stop = -1;
#endif
	if (++stress.stop >= TOUR_STRESS_STOPS)
	{
		stress.ended = TRUE;
		dc_bench_route_end();
		stress.revisit = 0;
		stress.stop = 0;
		stress_place(0);
		stress.revisit_frame = frame;
		return;
	}
	stress.stop_began = now;
	stress_place(stress.stop);
	dc_bench_route_step(stress.stop, names[stress.stop % 12]);
	dc_bench_route_cut(TOUR_STRESS_CUT);
}

/* a worst frame's view (dc_bench.c's route): the first player's camera and the stop */
void halo_dc_tour_route_view(struct dc_bench_view *view)
{
	struct observer_result const *camera = observer_get_camera(0);

	view->game_time = game_time_get();
	view->step = stress.stop;
	if (camera)
	{
		view->camera[0] = camera->position.x;
		view->camera[1] = camera->position.y;
		view->camera[2] = camera->position.z;
		view->forward[0] = camera->forward.i;
		view->forward[1] = camera->forward.j;
		view->forward[2] = camera->forward.k;
	}
}

/* each input poll in a game (dc_xbox_input.c): the port's player's trigger in bursts; -1 outside the path */
int halo_dc_test_tour_input(int port)
{
	short local;

	if (!stress.begun || stress.done)
		return -1;
	if (stress.ended)
		return 0;
#ifdef HALO_DC_PROBE_TOUR_NO_FIRE
	/* (PROBE, phase N124: the floor scenes, bench.py MAP-Np-floor-down/-up: every view held, nothing fired) */
	return 0;
#endif
	for (local = 0; local < 4; local++)
	{
		long player_index = local_player_get_player_index(local);

		if (player_index != NONE && player_get(player_index)->network_player_data.controller_index == port)
			return (game_time_get() + local * 20) % 90 < 45 ? 1 : 0;
	}
	return -1;
}

#else

#ifdef HALO_DC_PROBE_FIGHT_SPOT
#define TOUR_PLACES_MAX 6000
#else
#define TOUR_PLACES_MAX 1500
#endif
#define TOUR_DIRECTIONS 16

static struct
{
	int expanded, place_count, place, placement, placements, players, done;
	unsigned long frame, began;
	struct { float x, y, z; short point; } places[TOUR_PLACES_MAX];
} tour_state;

/* open over head height above a floor */
static boolean tour_headroom(real x, real y, real floor)
{
	struct collision_result collision;
	real_point3d point;
	real_vector3d up;

	point.x = x;
	point.y = y;
	point.z = floor + 0.1f;
	up.i = 0.0f;
	up.j = 0.0f;
	up.k = 0.7f;
	return !collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&point, &up, NONE, &collision);
}

#ifdef HALO_DC_PROBE_FIGHT_SPOT
/* open for height above a floor (phase FL's spot search) */
static boolean tour_headroom_at(real x, real y, real floor, real height)
{
	struct collision_result collision;
	real_point3d point;
	real_vector3d up;

	point.x = x;
	point.y = y;
	point.z = floor + 0.1f;
	up.i = 0.0f;
	up.j = 0.0f;
	up.k = height;
	return !collision_test_vector(FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit),
		&point, &up, NONE, &collision);
}
#endif

/* a place (a column's floor is left out when a place is already near it) */
static void tour_add(real x, real y, real z, short point, boolean column)
{
	int index;

	if (tour_state.place_count >= TOUR_PLACES_MAX)
		return;
	for (index = 0; column && index < tour_state.place_count; index++)
		if (fabsf(tour_state.places[index].z - z) < 1.0f && (tour_state.places[index].x - x) *
			(tour_state.places[index].x - x) + (tour_state.places[index].y - y) * (tour_state.places[index].y - y) <
			TOUR_NEAR * TOUR_NEAR)
			return;
	tour_state.places[tour_state.place_count].x = x;
	tour_state.places[tour_state.place_count].y = y;
	tour_state.places[tour_state.place_count].z = z;
	tour_state.places[tour_state.place_count].point = point;
	tour_state.place_count++;
}

static void tour_expand(void)
{
	short index;

	for (index = 0; index < (short)(sizeof(tour_points) / sizeof(tour_points[0])); index++)
	{
		real floor, normal_k, top = tour_points[index].z;
		int levels;

		if (tour_points[index].kind == 0)
		{
			/* (a place: on the floor below, or where it is when none is) */
			if (!tour_floor(tour_points[index].x, tour_points[index].y, top + 0.5f, top - 20.0f, &floor, &normal_k))
				floor = top;
			tour_add(tour_points[index].x, tour_points[index].y, floor, index, FALSE);
			continue;
		}
		for (levels = 0; levels < 8 && tour_floor(tour_points[index].x, tour_points[index].y, top,
			tour_points[index].z_low, &floor, &normal_k); levels++)
		{
			if (normal_k >= 0.7f && tour_headroom(tour_points[index].x, tour_points[index].y, floor))
				tour_add(tour_points[index].x, tour_points[index].y, floor, index, TRUE);
			top = floor - 0.3f;
		}
	}
}

/* every local player at the place, each its own way (placement: which of
the place's sets of headings, the second half looking down) */
static void tour_place(int place, int placement)
{
	int players = tour_state.players, per_pitch = (TOUR_DIRECTIONS / 2 + players - 1) / players;
	int group = placement % per_pitch, down = placement / per_pitch;
	real pitch = down ? (real)TOUR_PITCH * 0.0174533f : 0.0f;
	short local;

	for (local = 0; local < players; local++)
	{
		long player_index = local_player_get_player_index(local);
		/* (the headings of a placement evenly round: 4 players 90 degrees apart, the next placement 45 on) */
		real yaw = ((real)group * 45.0f + (real)local * 360.0f / (real)players) * 0.0174533f;
		real_point3d at;
		real_vector3d forward, facing;

		if (player_index == NONE || player_get(player_index)->unit_index == NONE ||
			!object_try_and_get(player_get(player_index)->unit_index))
			continue;
		forward.i = cosf(yaw);
		forward.j = sinf(yaw);
		forward.k = 0.0f;
		at.x = tour_state.places[place].x + forward.i * 0.45f;
		at.y = tour_state.places[place].y + forward.j * 0.45f;
		at.z = tour_state.places[place].z + 0.2f;
		object_set_position(player_get(player_index)->unit_index, &at, &forward, global_up3d);
		facing.i = cosf(yaw) * cosf(pitch);
		facing.j = sinf(yaw) * cosf(pitch);
		facing.k = sinf(pitch);
		player_control_set_facing(local, &facing);
	}
}

static void tour_head(char *head, int size)
{
	int players = tour_state.players, per_pitch = (TOUR_DIRECTIONS / 2 + players - 1) / players;
	int group = tour_state.placement % per_pitch, down = tour_state.placement / per_pitch;

	snprintf(head, size, "place=%d point=%d at=%.2f,%.2f,%.2f placement=%d yaw0=%d pitch=%d views=%d",
		tour_state.place, tour_state.places[tour_state.place].point, tour_state.places[tour_state.place].x,
		tour_state.places[tour_state.place].y, tour_state.places[tour_state.place].z, tour_state.placement,
		group * 45, down ? TOUR_PITCH : 0, players);
}


#ifdef HALO_DC_PROBE_FIGHT_SPOT
/* ---------- PROBE (phase FL, build.py --probe-define HALO_DC_PROBE_FIGHT_SPOT with --test-tour build/tour/MAP.h and a
CTF game, bench.py MAP-fight-spot[-two|-rect]): the fight's spot on the map by one rule, written in
an internal note Each place the census's tour expands (every walkable floor of a grid over the
scenario points' extent) is judged, in every turn of the formation:
 1. reachable: within FIGHT_SPOT_NEAR units across and FIGHT_SPOT_HIGH up or down of a scenario point (a spawn, flag,
    weapon, powerup or vehicle: the tour's kind 0 points; _WIDE leaves this out: the whole walkable floor);
 2. a clear formation: the slots it needs, each on a floor within FIGHT_SPOT_STEP of the place's (the formation's step: the
    pitch between two players at most 25 degrees, and the score falls with it), with FIGHT_SPOT_HEAD units of head room
    at the place and each slot (a player is 0.6 tall), and every slot in sight of every other at eye height (0.7 over the
    floor). The formations: the ring (four slots 3 units from the place, a quarter turn apart, turned by the yaw: 0, 22.5,
    45, 67.5 degrees from the game's), _TWO the ring's two opposite slots, 6 apart (the 1- and 2-view fights'), _RECT four
    slots on a 6 x 3 rectangle (a hall's), its long side along the yaw (0 to 157.5 degrees in 22.5s);
 3. sight lines past it: 16 rays level at eye height from the place, each up to FIGHT_SPOT_LONG units; the score is their
    mean length less FIGHT_SPOT_STEP_COST for each unit of the formation's step (a flat one first). The best score is
    the map's spot (the first of equals).
Judged in chunks of FIGHT_SPOT_CHUNK places a frame; at the end a "spot:" line for the best five and the counts. */
#define FIGHT_SPOT_RING 6.0f /* (the fight's ring, FIGHT_RING) */
#define FIGHT_SPOT_HEAD 1.0f
#define FIGHT_SPOT_STEP 2.0f
#define FIGHT_SPOT_STEP_COST 20.0f
#define FIGHT_SPOT_NEAR 30.0f
#define FIGHT_SPOT_HIGH 6.0f
#define FIGHT_SPOT_LONG 40.0f
#define FIGHT_SPOT_CHUNK 25
#define FIGHT_SPOT_FLAGS (FLAG(_collision_test_structure_bit) | FLAG(_collision_test_front_facing_surfaces_bit))
#ifdef HALO_DC_PROBE_FIGHT_SPOT_RECT
#define FIGHT_SPOT_YAWS 8
#define FIGHT_SPOT_YAW_STEP 22.5f
#else
#define FIGHT_SPOT_YAWS 4
#define FIGHT_SPOT_YAW_STEP 22.5f
#endif
#ifdef HALO_DC_PROBE_FIGHT_SPOT_TWO
#define FIGHT_SPOT_SLOTS 2
#else
#define FIGHT_SPOT_SLOTS 4
#endif

static struct { int started, next, clear, reachable, no_head, no_floor, slot_head, no_sight;
	float score[5], x[5], y[5], z[5], shortest[5], mean[5], step[5], yaw[5]; } fight_spot;

static real fight_spot_ray(real x, real y, real z, real dx, real dy, real length)
{
	struct collision_result collision;
	real_point3d point;
	real_vector3d along;

	point.x = x;
	point.y = y;
	point.z = z;
	along.i = dx * length;
	along.j = dy * length;
	along.k = 0.0f;
	if (!collision_test_vector(FIGHT_SPOT_FLAGS, &point, &along, NONE, &collision))
		return length;
	return collision.t * length;
}

/* the formation's slot positions (slot k of FIGHT_SPOT_SLOTS) at a place, turned by yaw (degrees) */
static void fight_spot_slot(real x, real y, real yaw_degrees, int k, real *sx, real *sy)
{
	real yaw = yaw_degrees * (_pi / 180.0f);
#ifdef HALO_DC_PROBE_FIGHT_SPOT_RECT
	static const real across[4][2] = { { -3.0f, -1.5f }, { 3.0f, -1.5f }, { -3.0f, 1.5f }, { 3.0f, 1.5f } };

	*sx = x + across[k][0] * cosf(yaw) - across[k][1] * sinf(yaw);
	*sy = y + across[k][0] * sinf(yaw) + across[k][1] * cosf(yaw);
#else
	/* (_TWO: slots 0 and 2 of the ring) */
	real angle = yaw + (real)(FIGHT_SPOT_SLOTS == 2 ? k * 2 : k) * (_pi / 2.0f) + _pi / 4.0f;

	*sx = x + cosf(angle) * FIGHT_SPOT_RING * 0.5f;
	*sy = y + sinf(angle) * FIGHT_SPOT_RING * 0.5f;
#endif
}

static void fight_spot_judge(int place)
{
	real x = tour_state.places[place].x, y = tour_state.places[place].y, z = tour_state.places[place].z;
	real eye = z + 0.7f;
	boolean near = FALSE;
	int slot, other, ray, rank, turn;

	if (!fight_spot.started)
	{
		fight_spot.started = TRUE;
		for (rank = 0; rank < 5; rank++)
			fight_spot.score[rank] = -1.0e9f;
	}
#ifdef HALO_DC_PROBE_FIGHT_SPOT_WIDE
	near = TRUE;
#else
	for (slot = 0; slot < (int)(sizeof(tour_points) / sizeof(tour_points[0])) && !near; slot++)
	{
		real dx = tour_points[slot].x - x, dy = tour_points[slot].y - y;

		near = tour_points[slot].kind == 0 && dx * dx + dy * dy <= FIGHT_SPOT_NEAR * FIGHT_SPOT_NEAR &&
			fabsf(tour_points[slot].z - z) <= FIGHT_SPOT_HIGH;
	}
#endif
	if (!near)
		return;
	fight_spot.reachable++;
	if (!tour_headroom_at(x, y, z, FIGHT_SPOT_HEAD))
	{
		fight_spot.no_head++;
		return;
	}
	for (turn = 0; turn < FIGHT_SPOT_YAWS; turn++)
	{
		real yaw = (real)turn * FIGHT_SPOT_YAW_STEP, sx[4], sy[4], total = 0.0f, shortest = FIGHT_SPOT_LONG, step = 0.0f, score;
		boolean ok = TRUE;

		for (slot = 0; slot < FIGHT_SPOT_SLOTS && ok; slot++)
		{
			real floor, normal_k;

			fight_spot_slot(x, y, yaw, slot, &sx[slot], &sy[slot]);
			if (!tour_floor(sx[slot], sy[slot], z + 1.0f, z - FIGHT_SPOT_STEP - 0.5f, &floor, &normal_k) ||
				fabsf(floor - z) > FIGHT_SPOT_STEP)
			{
				fight_spot.no_floor++;
				ok = FALSE;
				break;
			}
			if (fabsf(floor - z) > step)
				step = fabsf(floor - z);
			if (!tour_headroom_at(sx[slot], sy[slot], floor, FIGHT_SPOT_HEAD))
			{
				fight_spot.slot_head++;
				ok = FALSE;
			}
		}
		for (slot = 0; slot < FIGHT_SPOT_SLOTS && ok; slot++)
			for (other = slot + 1; other < FIGHT_SPOT_SLOTS && ok; other++)
			{
				real dx = sx[other] - sx[slot], dy = sy[other] - sy[slot], length = sqrtf(dx * dx + dy * dy);

				if (fight_spot_ray(sx[slot], sy[slot], eye, dx / length, dy / length, length) < length - 0.01f)
				{
					fight_spot.no_sight++;
					ok = FALSE;
				}
			}
		if (!ok)
			continue;
		fight_spot.clear++;
		for (ray = 0; ray < 16; ray++)
		{
			real angle = (real)ray * (_pi / 8.0f), length = fight_spot_ray(x, y, eye, cosf(angle), sinf(angle), FIGHT_SPOT_LONG);

			total += length;
			if (length < shortest)
				shortest = length;
		}
		total /= 16.0f;
		score = total - FIGHT_SPOT_STEP_COST * step;
#ifdef HALO_DC_PROBE_FIGHT_SPOT_ALL
		printf("spot: clear at=%.2f,%.2f,%.2f yaw=%.1f mean_ray=%.1f shortest_ray=%.1f ring_step=%.2f score=%.1f\n", (double)x, (double)y,
			(double)z, (double)yaw, (double)total, (double)shortest, (double)step, (double)score);
#endif
		for (rank = 0; rank < 5 && fight_spot.score[rank] >= score; rank++)
			;
		if (rank >= 5)
			continue;
		for (other = 4; other > rank; other--)
		{
			fight_spot.score[other] = fight_spot.score[other - 1];
			fight_spot.x[other] = fight_spot.x[other - 1];
			fight_spot.y[other] = fight_spot.y[other - 1];
			fight_spot.z[other] = fight_spot.z[other - 1];
			fight_spot.shortest[other] = fight_spot.shortest[other - 1];
			fight_spot.mean[other] = fight_spot.mean[other - 1];
			fight_spot.step[other] = fight_spot.step[other - 1];
			fight_spot.yaw[other] = fight_spot.yaw[other - 1];
		}
		fight_spot.score[rank] = score;
		fight_spot.x[rank] = x;
		fight_spot.y[rank] = y;
		fight_spot.z[rank] = z;
		fight_spot.shortest[rank] = shortest;
		fight_spot.mean[rank] = total;
		fight_spot.step[rank] = step;
		fight_spot.yaw[rank] = yaw;
	}
}
#endif

/* each input poll of the first port in a game (dc_xbox_input.c) */
void halo_dc_test_tour(unsigned long frame)
{
	char head[160];

	if (tour_state.done || frame == tour_state.frame || frame < TOUR_START)
		return;
	tour_state.frame = frame;
#ifdef HALO_DC_PROBE_FIGHT_SPOT
	if (tour_state.expanded)
	{
		int end = fight_spot.next + FIGHT_SPOT_CHUNK, rank;

		for (; fight_spot.next < end && fight_spot.next < tour_state.place_count; fight_spot.next++)
			fight_spot_judge(fight_spot.next);
		if (fight_spot.next >= tour_state.place_count)
		{
			for (rank = 0; rank < 5 && fight_spot.score[rank] > -1.0e8f; rank++)
				printf("spot: rank %d at=%.2f,%.2f,%.2f yaw=%.1f mean_ray=%.1f shortest_ray=%.1f ring_step=%.2f score=%.1f\n", rank + 1,
					(double)fight_spot.x[rank], (double)fight_spot.y[rank], (double)fight_spot.z[rank],
					(double)fight_spot.yaw[rank], (double)fight_spot.mean[rank], (double)fight_spot.shortest[rank], (double)fight_spot.step[rank],
					(double)fight_spot.score[rank]);
			printf("spot: judged %d places, %d near a scenario point, %d with a clear ring%s\n", tour_state.place_count,
				fight_spot.reachable, fight_spot.clear, fight_spot.clear ? "" : ": NONE");
			printf("spot: refused (turns of the formation): %d no head room at the place, %d slot off the floor, %d slot head room, "
				"%d no sight between slots\n", fight_spot.no_head, fight_spot.no_floor, fight_spot.slot_head,
				fight_spot.no_sight);
			tour_state.done = TRUE;
			printf("tour: end at frame %lu\n", frame);
		}
		return;
	}
#endif
	if (!tour_state.expanded)
	{
		short local;

		tour_state.expanded = TRUE;
		for (local = 0; local < 4 && local_player_get_player_index(local) != NONE; local++)
			;
		tour_state.players = local ? local : 1;
		tour_state.placements = 2 * ((TOUR_DIRECTIONS / 2 + tour_state.players - 1) / tour_state.players);
		tour_expand();
		printf("tour: begin at frame %lu: %d places from %d points, %d placements each, %d views, settle %d measure %d\n",
			frame, tour_state.place_count, (int)(sizeof(tour_points) / sizeof(tour_points[0])), tour_state.placements,
			tour_state.players, TOUR_SETTLE, TOUR_MEASURE);
#ifdef HALO_DC_PROBE_FIGHT_SPOT
		printf("spot: %d places to judge\n", tour_state.place_count);
		return;
#endif
		tour_state.place = 0;
		tour_state.placement = 0;
		if (!tour_state.place_count)
		{
			tour_state.done = TRUE;
			printf("tour: end\n");
			return;
		}
		tour_place(0, 0);
		tour_state.began = frame;
		return;
	}
	if (frame == tour_state.began + TOUR_SETTLE)
	{
		dc_bench_tour_measure(1);
		return;
	}
	if (frame < tour_state.began + TOUR_SETTLE + TOUR_MEASURE)
		return;
	dc_bench_tour_measure(0);
	tour_head(head, sizeof(head));
	dc_bench_tour_report(head);
	if (++tour_state.placement >= tour_state.placements)
	{
		tour_state.placement = 0;
		if (++tour_state.place >= tour_state.place_count)
		{
			tour_state.done = TRUE;
			printf("tour: end at frame %lu\n", frame);
			return;
		}
	}
	tour_place(tour_state.place, tour_state.placement);
	tour_state.began = frame;
}

void halo_dc_tour_route_view(struct dc_bench_view *view)
{
	(void)view;
}

/* (the sweep's input: nothing) */
int halo_dc_test_tour_input(int port)
{
	(void)port;
	return -1;
}
#endif
#endif
