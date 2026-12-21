/*
DC_DESPAWN.C

Phase DSP (an internal note; the user, 2026-11-12:
"despawn rates for dead bodies, weapons/ammo/grenades dropped by a killed
player"). Every rule here changes gameplay and is OFF by default: each is a
build switch (build.py --despawn-*), sized in the task's Result, for the
user to pick.

What the game does today in a multiplayer game (game_engine.c,
game_engine_update_purge, every tick, whoever can see it):
- an item not held for 30 s (item.last_owned_time) is deleted, the flag and
  the ball excepted; a map's own spawn is given its respawn period in place
  of the 30 s (game_engine_update_item_spawn), so it is deleted and made
  again on the period;
- a body is deleted once it has lain at rest for 30 s (idle_ticks > 900).
The objects' garbage collection (objects.c), which spares what a player
may see, collects only past 50 active garbage objects, which a game of 4
does not reach: in multiplayer the 30 s are the rule.

The rules (each its own switch; called from game_engine_update_purge after
the game's own purge, on the host only):
- B1 (--despawn-bodies S): a body goes S seconds after the death, fading
  out by the game's own cloak (unit.active_camouflage, drawn as the native
  camouflage pass, dc_xbox_native.c) over the last --despawn-fade seconds.
  A body its own player still watches while waiting to respawn (the dead
  camera's target, dead_camera.c) is hidden, not deleted, and deleted once
  that player has respawned: the dead player's camera does not jump.
- S1 (--despawn-grenades S, --despawn-weapons S, --despawn-grenade-cap N,
  --despawn-weapon-cap N): a dropped grenade or weapon lives S seconds from
  its drop, and at most N lie on the ground, the oldest going first.
- S2 (--despawn-full-grenades): a dead player's grenades of a type are not
  left on the ground when every living player already carries the most of
  that type.
- S3 (--despawn-spawn-weapons): a dead player's weapon is not left on the
  ground when it is one of the weapons players spawn with.
- C1 (--despawn-one-per-type): at most one weapon of each type dropped by
  the dead lies on the ground; a newer one replaces the older.
- C2 (--despawn-grenades-near N,R): at most N dropped grenades within R
  world units of each other; the oldest nearby goes.

A "dropped" item is one a player let go of, or a dead player's grenades
(drops_track: judged once, the tick an item is first seen loose). A drop
"by the dead" is one whose dropper is dead or gone. The flag and the ball
(weapon_is_flag), and an item counting down to its detonation, are never
touched; nor are a map's own spawns, nor anything a living player holds.

--despawn-census prints what lies about every 10 s ("halo: despawn:").
*/

#include "cseries.h"
#include "objects/objects.h"
#include "objects/object_types.h"
#include "objects/object_definitions.h"
#include "items/items.h"
#include "items/weapons.h"
#include "items/equipment_definitions.h"
#include "units/units.h"
#include "game/game.h"
#include "game/game_globals.h"
#include "game/players.h"
#include "scenario/scenario.h"
#include "scenario/scenario_definitions.h"
#include "memory/data.h"
#include "tag_files/tag_files.h"
#include "tag_files/tag_groups.h"
#include "math/real_math.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dc_despawn.h"
#include "dc_tick_wins.h" /* (phase OB-TICK's GE-L) */

#ifdef HALO_DC_DESPAWN

#ifndef HALO_DC_DESPAWN_BODY_SECONDS
#define HALO_DC_DESPAWN_BODY_SECONDS 0.0f
#endif
#ifndef HALO_DC_DESPAWN_FADE_SECONDS
#define HALO_DC_DESPAWN_FADE_SECONDS 1.0f
#endif
#ifndef HALO_DC_DESPAWN_GRENADE_SECONDS
#define HALO_DC_DESPAWN_GRENADE_SECONDS 0.0f
#endif
#ifndef HALO_DC_DESPAWN_WEAPON_SECONDS
#define HALO_DC_DESPAWN_WEAPON_SECONDS 0.0f
#endif
#ifndef HALO_DC_DESPAWN_GRENADE_CAP
#define HALO_DC_DESPAWN_GRENADE_CAP 0
#endif
#ifndef HALO_DC_DESPAWN_WEAPON_CAP
#define HALO_DC_DESPAWN_WEAPON_CAP 0
#endif
#ifndef HALO_DC_DESPAWN_NEAR_COUNT
#define HALO_DC_DESPAWN_NEAR_COUNT 0
#endif
#ifndef HALO_DC_DESPAWN_NEAR_RADIUS
#define HALO_DC_DESPAWN_NEAR_RADIUS 3.0f
#endif

#define SECONDS_TO_TICKS(seconds) ((long)((seconds) * (real)TICKS_PER_SECOND + 0.5f))
#define DROPPED_MAXIMUM 96
#define SPAWN_WEAPONS_MAXIMUM 8
#define CENSUS_TICKS (10 * TICKS_PER_SECOND)

enum
{
	_dropped_weapon,
	_dropped_grenade,
	_dropped_other,
};

struct dropped
{
	long object_index;
	long definition_index;
	long dropped_time;
	short kind;
	boolean by_the_dead;
	boolean at_rest;
	real_point3d position;
};

static struct
{
	long spawn_weapons[SPAWN_WEAPONS_MAXIMUM];
	short spawn_weapon_count;
	long player_units[16];
	long next_census;
	long removed_bodies, hidden_bodies, removed_weapons, removed_grenades, not_dropped_full, not_dropped_spawn;
	long capped_one_per_type, capped_near;
} despawn = { .next_census = 0 };

static struct dropped dropped[DROPPED_MAXIMUM];
static short dropped_count;

/* (the player that still watches this body while waiting to respawn, or NONE) */
static long body_watched_by(
	long body_index)
{
	long player_index;

	for (player_index = data_next_index(player_data, NONE); player_index != NONE;
		player_index = data_next_index(player_data, player_index))
	{
		struct player_datum *player = player_get(player_index);

		if (player->unit_index == NONE && player->dead_unit_index == body_index)
			return player_index;
	}
	return NONE;
}

static void bodies_update(
	long now)
{
	long const life = SECONDS_TO_TICKS(HALO_DC_DESPAWN_BODY_SECONDS);
	long const fade = SECONDS_TO_TICKS(HALO_DC_DESPAWN_FADE_SECONDS);
	struct object_iterator iterator;

	if (life <= 0)
		return;
	object_iterator_new(&iterator, _object_mask_biped, 0);
	while (object_iterator_next(&iterator))
	{
		long body_index = iterator.index;
		struct unit_datum *unit = unit_get(body_index);
		long dead_for;

		if (!TEST_FLAG(unit->object.damage_flags, _object_dead_bit) || unit->unit.player_index != NONE)
			continue;
		dead_for = now - unit->unit.time_of_death;
		if (dead_for < life - fade)
			continue;
		if (dead_for < life)
		{
			/* the fade: the game's cloak from none to whole over the fade's
			ticks (units.c takes 1/120 off it a tick; set again each tick) */
			unit->unit.active_camouflage = fade > 0 ? (real)(dead_for - (life - fade)) / (real)fade : 1.0f;
			continue;
		}
		if (body_watched_by(body_index) != NONE)
		{
			if (!TEST_FLAG(unit->object.flags, _object_invisible_bit))
			{
				object_set_visibility(body_index, FALSE);
				despawn.hidden_bodies++;
			}
			continue;
		}
		object_delete(body_index);
		despawn.removed_bodies++;
	}
}

/* (the weapons a player spawns with: a player's new unit's, the first tick
it is seen) */
static void spawn_weapons_update(
	void)
{
	long player_index;

	for (player_index = data_next_index(player_data, NONE); player_index != NONE;
		player_index = data_next_index(player_data, player_index))
	{
		struct player_datum *player = player_get(player_index);
		short absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index);
		struct unit_datum *unit;
		short weapon;

		if (absolute >= NUMBEROF(despawn.player_units) || player->unit_index == NONE ||
			player->unit_index == despawn.player_units[absolute])
			continue;
		despawn.player_units[absolute] = player->unit_index;
		unit = unit_get(player->unit_index);
		for (weapon = 0; weapon < MAXIMUM_WEAPONS_PER_UNIT; weapon++)
		{
			long weapon_index = unit->unit.weapon_object_indices[weapon];
			long definition_index;
			short known;

			if (weapon_index == NONE)
				continue;
			definition_index = object_get(weapon_index)->definition_index;
			for (known = 0; known < despawn.spawn_weapon_count && despawn.spawn_weapons[known] != definition_index;
				known++)
				;
			if (known == despawn.spawn_weapon_count && known < SPAWN_WEAPONS_MAXIMUM)
				despawn.spawn_weapons[despawn.spawn_weapon_count++] = definition_index;
		}
	}
}

static boolean is_spawn_weapon(
	long definition_index)
{
	short known;

	for (known = 0; known < despawn.spawn_weapon_count; known++)
		if (despawn.spawn_weapons[known] == definition_index)
			return TRUE;
	return FALSE;
}

/* (every living player carries the most of this grenade type) */
static boolean everyone_full_of(
	short grenade_type)
{
	struct game_globals_grenade *grenade;
	long player_index;
	boolean anyone = FALSE;

	if (!VALID_INDEX(grenade_type, NUMBER_OF_UNIT_GRENADE_TYPES))
		return FALSE;
	grenade = TAG_BLOCK_GET_ELEMENT(&scenario_get_game_globals()->grenades, grenade_type,
		struct game_globals_grenade);
	for (player_index = data_next_index(player_data, NONE); player_index != NONE;
		player_index = data_next_index(player_data, player_index))
	{
		struct player_datum *player = player_get(player_index);

		if (player->unit_index == NONE)
			continue;
		anyone = TRUE;
		if (unit_get(player->unit_index)->unit.grenade_counts[grenade_type] < grenade->maximum_count)
			return FALSE;
	}
	return anyone;
}

static void dropped_remove(
	short at,
	long *counter)
{
	object_delete(dropped[at].object_index);
	if (dropped[at].kind == _dropped_weapon)
		despawn.removed_weapons++;
	else
		despawn.removed_grenades++;
	if (counter)
		(*counter)++;
	dropped[at] = dropped[--dropped_count];
}

/* the dropped items lying about, newest first */
static int dropped_newest_first(
	void const *a,
	void const *b)
{
	long ta = ((struct dropped const *)a)->dropped_time, tb = ((struct dropped const *)b)->dropped_time;

	return ta > tb ? -1 : ta < tb ? 1 : 0;
}

/* which loose items are drops. (A drop's item.ignore_object_index, which
unit_drop_item sets, reads NONE by the time it lies on the ground, so it
cannot tell a drop from a map's spawn.) An item is a drop when it was in a
player's inventory the tick before it is first seen loose (a weapon let go
of, or a dead player's), or when it is first seen loose within
DEATH_DROP_RADIUS of a body that died this tick or the tick before (the
grenades unit_drop_grenades makes at the death). Every other item first
seen loose is the map's (its spawns) and is never touched. Each item is
judged once, the tick it is first seen loose */
#define TRACKED_MAXIMUM 192
#define HELD_MAXIMUM 64
#define DEATH_DROP_RADIUS 2.5f

enum
{
	_tracked_map,
	_tracked_drop,
	_tracked_drop_by_the_dead,
};

static struct
{
	long index[TRACKED_MAXIMUM];
	long time[TRACKED_MAXIMUM];
	byte kind[TRACKED_MAXIMUM];
	short count;
	long held[HELD_MAXIMUM], held_by[HELD_MAXIMUM];
	short held_count;
	long last_now;
} tracked;

#ifdef DC_TICK_GEL_BUILT
/* port: (phase OB-TICK's GE-L, build.py --engine-item-peek) each tracked item's place in the list by its absolute index (+ 1; 0: not
tracked), kept as the list changes (a swap on removal): tracked_find reads it where it walked the list, an item's datum index
checked against the list's (an index the table holds for an object since replaced does not match) */
static unsigned short tracked_slot[HALO_PORT_MAXIMUM_OBJECTS_PER_MAP];
#define TRACKED_SLOT_OF(item_index) ((unsigned long)DATUM_INDEX_TO_ABSOLUTE_INDEX(item_index) % HALO_PORT_MAXIMUM_OBJECTS_PER_MAP)
#endif

static short tracked_find(
	long item_index)
{
	short at;

#ifdef DC_TICK_GEL_BUILT
	if (DC_TICK_GEL())
	{
		unsigned short slot = tracked_slot[TRACKED_SLOT_OF(item_index)];

		return slot && slot <= tracked.count && tracked.index[slot - 1] == item_index ? (short)(slot - 1) : NONE;
	}
#endif
	for (at = 0; at < tracked.count; at++)
		if (tracked.index[at] == item_index)
			return at;
	return NONE;
}

static boolean item_is_loose(
	long item_index)
{
	struct item_datum *item = item_get(item_index);

	return item->object.parent_object_index == NONE && !TEST_FLAG(item->item.flags, _item_attached_to_unit_bit);
}

/* a dead body this tick or the last within the radius of the point */
static boolean near_a_fresh_death(
	long now,
	real_point3d const *point)
{
	struct object_iterator iterator;
	struct object_datum *object;

	object_iterator_new(&iterator, _object_mask_biped, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		struct unit_datum *unit = (struct unit_datum *)object;

		if (TEST_FLAG(object->object.damage_flags, _object_dead_bit) && now - unit->unit.time_of_death <= 1 &&
			distance_squared3d(&object->object.position, point) <= DEATH_DROP_RADIUS * DEATH_DROP_RADIUS)
			return TRUE;
	}
	return FALSE;
}

/* the point within 0.25 world units of one of the map's own item spawns (scenario netgame equipment): an item
first seen loose there is the map's respawn, never a dead player's drop, even beside a fresh body */
static boolean at_a_map_spawn(
	real_point3d const *point)
{
	struct scenario *scenario = global_scenario_get();
	long index;

	for (index = 0; index < scenario->netgame_equipment.count; index++)
	{
		struct scenario_netgame_equipment *equipment = TAG_BLOCK_GET_ELEMENT(
			&scenario->netgame_equipment, index, struct scenario_netgame_equipment);

		if (distance_squared3d(&equipment->position, point) <= 0.25f * 0.25f)
			return TRUE;
	}
	return FALSE;
}

static void drops_track(
	long now)
{
	struct object_iterator iterator;
	long player_index;
	short at;

	/* (a new game (its time back to the start): every index of the last forgotten, as its objects are gone and their
	indices taken again by others; LAN M2, 2026-11-13: a hosted game after another halted in item_is_loose on a
	tracked index that was now a biped's) */
	if (now < tracked.last_now)
	{
		tracked.count = 0;
		tracked.held_count = 0;
#ifdef DC_TICK_GEL_BUILT
		memset(tracked_slot, 0, sizeof(tracked_slot));
#endif
	}
	tracked.last_now = now;
	/* (the items no longer loose, or gone, forgotten; an index now another kind of object's too) */
	for (at = 0; at < tracked.count; )
	{
		if (!object_try_and_get_and_verify_type(tracked.index[at], _object_mask_weapon | _object_mask_equipment) ||
			!item_is_loose(tracked.index[at]))
		{
#ifdef DC_TICK_GEL_BUILT
			tracked_slot[TRACKED_SLOT_OF(tracked.index[at])] = 0;
#endif
			tracked.count--;
			tracked.index[at] = tracked.index[tracked.count];
			tracked.time[at] = tracked.time[tracked.count];
			tracked.kind[at] = tracked.kind[tracked.count];
#ifdef DC_TICK_GEL_BUILT
			if (at < tracked.count)
				tracked_slot[TRACKED_SLOT_OF(tracked.index[at])] = (unsigned short)(at + 1);
#endif
			continue;
		}
		at++;
	}
	/* (each item loose for the first time judged) */
	object_iterator_new(&iterator, _object_mask_weapon | _object_mask_equipment, 0);
	while (object_iterator_next(&iterator))
	{
		long item_index = iterator.index;
		short held;

		if (!item_is_loose(item_index) || tracked_find(item_index) != NONE || tracked.count >= TRACKED_MAXIMUM)
			continue;
		at = tracked.count++;
		tracked.index[at] = item_index;
#ifdef DC_TICK_GEL_BUILT
		tracked_slot[TRACKED_SLOT_OF(item_index)] = (unsigned short)(at + 1);
#endif
		tracked.time[at] = now;
		tracked.kind[at] = _tracked_map;
		for (held = 0; held < tracked.held_count && tracked.held[held] != item_index; held++)
			;
		if (held < tracked.held_count)
		{
			struct object_datum *dropper = object_try_and_get(tracked.held_by[held]);

			tracked.kind[at] = !dropper || TEST_FLAG(dropper->object.damage_flags, _object_dead_bit) ?
				_tracked_drop_by_the_dead : _tracked_drop;
		}
		else if (near_a_fresh_death(now, &object_get(item_index)->object.position) &&
			!at_a_map_spawn(&object_get(item_index)->object.position))
		{
			tracked.kind[at] = _tracked_drop_by_the_dead;
		}
	}
	/* (what the players hold now, for the next tick) */
	tracked.held_count = 0;
	for (player_index = data_next_index(player_data, NONE); player_index != NONE;
		player_index = data_next_index(player_data, player_index))
	{
		long unit_index = player_get(player_index)->unit_index;
		short weapon;

		if (unit_index == NONE)
			continue;
		for (weapon = 0; weapon < MAXIMUM_WEAPONS_PER_UNIT && tracked.held_count < HELD_MAXIMUM; weapon++)
		{
			long weapon_index = unit_get(unit_index)->unit.weapon_object_indices[weapon];

			if (weapon_index == NONE)
				continue;
			tracked.held[tracked.held_count] = weapon_index;
			tracked.held_by[tracked.held_count++] = unit_index;
		}
	}
}

static void dropped_gather(
	void)
{
	short at;

	dropped_count = 0;
	for (at = 0; at < tracked.count && dropped_count < DROPPED_MAXIMUM; at++)
	{
		long item_index = tracked.index[at];
		struct item_datum *item;
		struct dropped *entry;

		if (tracked.kind[at] == _tracked_map ||
			!object_try_and_get_and_verify_type(item_index, _object_mask_weapon | _object_mask_equipment))
			continue;
		item = item_get(item_index);
		if (item->item.detonation_ticks > 0 || !item_is_loose(item_index))
			continue;
		if (item->object.type == _object_type_weapon && weapon_is_flag(item_index))
			continue;
		entry = &dropped[dropped_count++];
		entry->object_index = item_index;
		entry->definition_index = item->definition_index;
		entry->dropped_time = tracked.time[at];
		entry->position = item->object.position;
		entry->at_rest = TEST_FLAG(item->object.flags, _object_at_rest_bit) != 0;
		if (item->object.type == _object_type_weapon)
			entry->kind = _dropped_weapon;
		else if (equipment_definition_get(item->definition_index)->equipment.powerup_type == _equipment_powerup_grenade)
			entry->kind = _dropped_grenade;
		else
			entry->kind = _dropped_other;
		entry->by_the_dead = tracked.kind[at] == _tracked_drop_by_the_dead;
	}
	qsort(dropped, dropped_count, sizeof(dropped[0]), dropped_newest_first);
}

static void dropped_update(
	long now)
{
	short at;

	dropped_gather();

	/* S2, S3: what the dead would leave, gone on its first ticks */
#if defined(HALO_DC_DESPAWN_FULL_GRENADES) || defined(HALO_DC_DESPAWN_SPAWN_WEAPONS)
	for (at = 0; at < dropped_count; )
	{
		struct dropped *entry = &dropped[at];

		if (entry->by_the_dead && now - entry->dropped_time <= 1)
		{
#ifdef HALO_DC_DESPAWN_FULL_GRENADES
			if (entry->kind == _dropped_grenade &&
				everyone_full_of(equipment_definition_get(entry->definition_index)->equipment.grenade_type))
			{
				dropped_remove(at, &despawn.not_dropped_full);
				continue;
			}
#endif
#ifdef HALO_DC_DESPAWN_SPAWN_WEAPONS
			if (entry->kind == _dropped_weapon && is_spawn_weapon(entry->definition_index))
			{
				dropped_remove(at, &despawn.not_dropped_spawn);
				continue;
			}
#endif
		}
		at++;
	}
	qsort(dropped, dropped_count, sizeof(dropped[0]), dropped_newest_first);
#endif

	/* S1: a life */
	for (at = 0; at < dropped_count; )
	{
		struct dropped *entry = &dropped[at];
		long life = entry->kind == _dropped_weapon ? SECONDS_TO_TICKS(HALO_DC_DESPAWN_WEAPON_SECONDS) :
			entry->kind == _dropped_grenade ? SECONDS_TO_TICKS(HALO_DC_DESPAWN_GRENADE_SECONDS) : 0;

		if (life > 0 && now - entry->dropped_time >= life)
		{
			dropped_remove(at, NULL);
			continue;
		}
		at++;
	}
	qsort(dropped, dropped_count, sizeof(dropped[0]), dropped_newest_first);

	/* C1, S1's caps, C2: newest first, each kept unless the newer ones kept
	already fill its place */
#if HALO_DC_DESPAWN_WEAPON_CAP > 0 || HALO_DC_DESPAWN_GRENADE_CAP > 0 || HALO_DC_DESPAWN_NEAR_COUNT > 0 || \
	defined(HALO_DC_DESPAWN_ONE_PER_TYPE)
	{
		short weapons = 0, grenades = 0;

		for (at = 0; at < dropped_count; )
		{
			struct dropped *entry = &dropped[at];
			boolean remove = FALSE;
			long *counter = NULL;

			if (entry->kind == _dropped_weapon)
			{
#ifdef HALO_DC_DESPAWN_ONE_PER_TYPE
				if (entry->by_the_dead)
				{
					short newer;

					for (newer = 0; newer < at; newer++)
						if (dropped[newer].kind == _dropped_weapon && dropped[newer].by_the_dead &&
							dropped[newer].definition_index == entry->definition_index)
							break;
					if (newer < at)
					{
						remove = TRUE;
						counter = &despawn.capped_one_per_type;
					}
				}
#endif
#if HALO_DC_DESPAWN_WEAPON_CAP > 0
				if (!remove && weapons >= HALO_DC_DESPAWN_WEAPON_CAP)
					remove = TRUE;
#endif
				if (!remove)
					weapons++;
			}
			else if (entry->kind == _dropped_grenade)
			{
#if HALO_DC_DESPAWN_NEAR_COUNT > 0
				{
					real const radius_squared = HALO_DC_DESPAWN_NEAR_RADIUS * HALO_DC_DESPAWN_NEAR_RADIUS;
					short newer, near = 0;

					for (newer = 0; newer < at; newer++)
						if (dropped[newer].kind == _dropped_grenade &&
							distance_squared3d(&dropped[newer].position, &entry->position) <= radius_squared)
							near++;
					if (near >= HALO_DC_DESPAWN_NEAR_COUNT)
					{
						remove = TRUE;
						counter = &despawn.capped_near;
					}
				}
#endif
#if HALO_DC_DESPAWN_GRENADE_CAP > 0
				if (!remove && grenades >= HALO_DC_DESPAWN_GRENADE_CAP)
					remove = TRUE;
#endif
				if (!remove)
					grenades++;
			}
			if (remove)
			{
				/* (keep the order newest first: the removed entry's place
				taken by the next, not by the last) */
				object_delete(entry->object_index);
				if (entry->kind == _dropped_weapon)
					despawn.removed_weapons++;
				else
					despawn.removed_grenades++;
				if (counter)
					(*counter)++;
				memmove(&dropped[at], &dropped[at + 1], sizeof(dropped[0]) * (dropped_count - at - 1));
				dropped_count--;
				continue;
			}
			at++;
		}
	}
#endif
}

#ifdef HALO_DC_DESPAWN_CENSUS
/* (each death once, as it happens: the fade's pictures are frozen a set
time after one) */
static void census_deaths(
	void)
{
	static long last_death = -1;
	long newest = last_death;
	struct object_iterator iterator;
	struct object_datum *object;

	object_iterator_new(&iterator, _object_mask_biped, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		struct unit_datum *unit = (struct unit_datum *)object;

		if (TEST_FLAG(object->object.damage_flags, _object_dead_bit) && unit->unit.time_of_death > last_death)
		{
			printf("halo: despawn: death tick=%ld at %.1f,%.1f,%.1f\n", unit->unit.time_of_death,
				(double)object->object.position.x, (double)object->object.position.y, (double)object->object.position.z);
			if (unit->unit.time_of_death > newest)
				newest = unit->unit.time_of_death;
		}
	}
	last_death = newest;
}

static void census(
	long now)
{
	struct object_iterator iterator;
	struct object_datum *object;
	int bodies = 0, hidden = 0, weapons = 0, death_weapons = 0, grenades = 0, death_grenades = 0, other = 0;
	int grenades_resting = 0, weapons_resting = 0;
	long body_age = 0, weapon_age = 0, grenade_age = 0;
	short at;

	object_iterator_new(&iterator, _object_mask_biped, 0);
	while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
	{
		struct unit_datum *unit = (struct unit_datum *)object;

		if (!TEST_FLAG(object->object.damage_flags, _object_dead_bit) || unit->unit.player_index != NONE)
			continue;
		if (TEST_FLAG(object->object.flags, _object_invisible_bit))
		{
			hidden++;
			continue;
		}
		bodies++;
		body_age += now - unit->unit.time_of_death;
	}
	/* (all the equipment lying loose, and how much of it is at rest or
	within 10 units of a living player: N96's fight equipment) */
	{
		int loose = 0, loose_resting = 0, loose_near = 0;

		object_iterator_new(&iterator, _object_mask_equipment, 0);
		while ((object = (struct object_datum *)object_iterator_next(&iterator)) != NULL)
		{
			long player_index;

			if (object->object.parent_object_index != NONE)
				continue;
			loose++;
			loose_resting += TEST_FLAG(object->object.flags, _object_at_rest_bit) != 0;
			for (player_index = data_next_index(player_data, NONE); player_index != NONE;
				player_index = data_next_index(player_data, player_index))
			{
				long unit_index = player_get(player_index)->unit_index;

				if (unit_index != NONE &&
					distance_squared3d(&object_get(unit_index)->object.position, &object->object.position) < 100.0f)
				{
					loose_near++;
					break;
				}
			}
		}
		printf("halo: despawn: equipment loose=%d at_rest=%d near_players=%d\n", loose, loose_resting, loose_near);
	}
	dropped_gather();
	for (at = 0; at < dropped_count; at++)
	{
		long age = now - dropped[at].dropped_time;

		switch (dropped[at].kind)
		{
		case _dropped_weapon: weapons++; death_weapons += dropped[at].by_the_dead; weapon_age += age;
			weapons_resting += dropped[at].at_rest; break;
		case _dropped_grenade: grenades++; death_grenades += dropped[at].by_the_dead; grenade_age += age;
			grenades_resting += dropped[at].at_rest; break;
		default: other++; break;
		}
	}
	printf("halo: despawn: tick=%ld bodies=%d (age %.1fs, hidden %d) dropped_weapons=%d (by the dead %d, age %.1fs) "
		"dropped_grenades=%d (by the dead %d, age %.1fs) other=%d removed: bodies=%ld hidden=%ld weapons=%ld "
		"grenades=%ld full=%ld spawn=%ld one_per_type=%ld near=%ld spawn_weapons=%d at_rest: weapons=%d grenades=%d\n",
		now, bodies, bodies ? (double)body_age / bodies / TICKS_PER_SECOND : 0.0, hidden, weapons, death_weapons,
		weapons ? (double)weapon_age / weapons / TICKS_PER_SECOND : 0.0, grenades, death_grenades,
		grenades ? (double)grenade_age / grenades / TICKS_PER_SECOND : 0.0, other, despawn.removed_bodies,
		despawn.hidden_bodies, despawn.removed_weapons, despawn.removed_grenades, despawn.not_dropped_full,
		despawn.not_dropped_spawn, despawn.capped_one_per_type, despawn.capped_near, (int)despawn.spawn_weapon_count,
		weapons_resting, grenades_resting);
}
#endif

void dc_despawn_update(
	void)
{
	long now = game_time_get();

	if (!player_data)
		return;
	if (despawn.next_census == 0)
	{
		short absolute;

		for (absolute = 0; absolute < NUMBEROF(despawn.player_units); absolute++)
			despawn.player_units[absolute] = NONE;
		despawn.next_census = now + CENSUS_TICKS;
	}
	spawn_weapons_update();
#if defined(HALO_DC_READS_UNMARKED) && defined(DC_OBJECT_TOUCH_SLOTS)
	/* port: phase RU (an internal note; N182's find): the tracking only reads the items (and the
	players' units): their touch marks are put back as they were, so a resting item no other getter reached is skipped on
	its marks (phase W) and not digested */
	{
		unsigned char kept[DC_OBJECT_TOUCH_SLOTS];

		memcpy(kept, dc_object_touched, sizeof(kept));
		drops_track(now);
		memcpy(dc_object_touched, kept, sizeof(kept));
	}
#else
	drops_track(now);
#endif
	bodies_update(now);
	dropped_update(now);
#ifdef HALO_DC_DESPAWN_CENSUS
	census_deaths();
	if (now >= despawn.next_census)
	{
		census(now);
		despawn.next_census += CENSUS_TICKS;
	}
#endif
	(void)is_spawn_weapon;
	(void)everyone_full_of;
}

#endif
