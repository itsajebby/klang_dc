/*
DC_BUG_REPORT_GAME.C

The game's side of the bug report's record (phase BR1, build.py --bug-report; an internal note section 2.1,
dc_bug_report.h): the map, the game type, the players, the time in, and the reporter's place, facing, cluster, vehicle,
weapon and state. It may run inside an exception, with the game stopped anywhere, so every pointer is checked before
it is read (in RAM, aligned) and every data array's index before its datum is: a read that fails leaves its field at
its unknown value. No allocation, no lock, no print, nothing that asserts.
*/

#include "cseries.h"
#include "memory/data.h"
#include "objects/objects.h"
#include "objects/object_types.h"
#include "units/units.h"
#include "game/players.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "main/main.h"

#include <math.h>
#include <string.h>

#include "dc_bug_report.h"

/* the record's map table (report_codec.py's MAPS) */
static char const *const map_names[] =
{
	"beavercreek", "bloodgulch", "boardingaction", "carousel", "chillout", "damnation", "hangemhigh", "longest",
	"prisoner", "putput", "ratrace", "sidewinder", "wizard",
};

/* (RAM: 16 MB, or Flycast's 32 for the raised regions; a P1 address) */
static int readable(void const *pointer, unsigned long size, unsigned long alignment)
{
	unsigned long address = (unsigned long)pointer;

	return address >= 0x8c000000UL && address + size <= 0x8e000000UL && address + size > address &&
		!(address & (alignment - 1));
}

/* datum_get's lookup, each step checked */
static void *datum_checked(struct data_array *data, long index)
{
	short absolute_index = (short)index;
	short identifier = (short)(index >> 16);
	char *datum;

	if (index == NONE || !readable(data, sizeof(*data), 4) || !data->valid || absolute_index < 0 ||
		absolute_index >= data->count || absolute_index >= data->maximum_count || data->size <= 0)
		return NULL;
	datum = (char *)data->data + (long)data->size * absolute_index;
	if (!readable(datum, (unsigned long)data->size, 2))
		return NULL;
	if (!((struct datum_header *)datum)->identifier ||
		(identifier && identifier != ((struct datum_header *)datum)->identifier))
		return NULL;
	return datum;
}

static struct object_datum *object_checked(long object_index, int units_only)
{
	struct object_header_datum *header = datum_checked(object_header_data, object_index);

	if (!header || !readable(header->datum, sizeof(struct object_datum), 4))
		return NULL;
	if (units_only && header->type != _object_type_biped && header->type != _object_type_vehicle)
		return NULL;
	if (units_only && !readable(header->datum, sizeof(struct unit_datum), 4))
		return NULL;
	return header->datum;
}

static unsigned char tag_byte(long definition_index)
{
	return definition_index == NONE ? 0 : (unsigned char)((definition_index & 0xff) + 1);
}

static short sixty_fourths(real value)
{
	real scaled = value * 64.0f;

	if (!(scaled == scaled))
		return 0;
	return (short)(scaled > 32767.0f ? 32767 : scaled < -32768.0f ? -32768 : scaled);
}

/* the last part of a map's path ("levels\test\bloodgulch\bloodgulch"), against the table */
static unsigned char map_index(char const *path)
{
	char const *name = path;
	int index, length;

	if (!readable(path, 1, 1))
		return 255;
	for (length = 0; length < 256 && readable(path + length, 1, 1) && path[length]; length++)
	{
		if (path[length] == '\\' || path[length] == '/')
			name = path + length + 1;
	}
	if (length >= 256 || !*name)
		return 255;
	for (index = 0; index < (int)NUMBEROF(map_names); index++)
	{
		if (!strcmp(name, map_names[index]))
			return (unsigned char)index;
	}
	return 255;
}

void halo_dc_bug_report_game_read(struct halo_dc_bug_report_game *out, int view)
{
	struct player_datum *player = NULL;
	struct unit_datum *unit = NULL;
	struct game_variant *variant;

	memset(out, 0, sizeof(*out));
	out->map = 255;
	out->cluster = 0xffff;

	out->map = map_index(main_get_multiplayer_map_name());
	if (out->map == 255)
		out->map = map_index(main_get_map_name());
	variant = game_engine_get_variant();
	if (readable(&game_engine, sizeof(game_engine), 4) && game_engine && readable(variant, sizeof(*variant), 4))
		out->game = (unsigned char)((variant->game_engine_index & 7) | (variant->universal_variant.teams ? 8 : 0));
	if (readable(player_data, sizeof(*player_data), 4) && player_data->valid)
		out->players = (unsigned char)(player_data->actual_count > 255 ? 255 : player_data->actual_count);
	if (game_time_initialized())
		out->game_seconds = (unsigned short)(game_time_get() / 30 > 65535 ? 65535 : game_time_get() / 30);
	if (!readable(players_globals, sizeof(*players_globals), 4))
		return;
	out->local_views = (unsigned char)(players_globals->local_player_count > 0 &&
		players_globals->local_player_count <= MAXIMUM_LOCAL_PLAYERS ? players_globals->local_player_count : 0);
	if (view < 0 || view >= MAXIMUM_LOCAL_PLAYERS)
		return;
	player = datum_checked(player_data, players_globals->local_players[view]);
	if (!player)
		return;
	out->cluster = (unsigned short)player->cluster_index;
	if (player->respawn_timer > 0)
		out->unit_flags |= 1 << 1;
	if (player->powerup_durations[_player_powerup_active_camouflage] > 0)
		out->unit_flags |= 1 << 6;
	if (player->unit_index == NONE)
	{
		out->unit_flags |= 1 << 0;
		return;
	}
	unit = (struct unit_datum *)object_checked(player->unit_index, TRUE);
	if (!unit)
		return;
	out->x = sixty_fourths(unit->object.position.x);
	out->y = sixty_fourths(unit->object.position.y);
	out->z = sixty_fourths(unit->object.position.z);
	{
		real i = unit->unit.aiming_vector.i, j = unit->unit.aiming_vector.j, k = unit->unit.aiming_vector.k;

		if (i == i && j == j && k == k && (i != 0.0f || j != 0.0f))
		{
			out->yaw = (unsigned char)((int)(atan2f(j, i) * (128.0f / 3.14159265f)) & 0xff);
			out->pitch = (signed char)(int)(asinf(k > 1.0f ? 1.0f : k < -1.0f ? -1.0f : k) * (128.0f / 3.14159265f));
		}
	}
	if (unit->object.parent_object_index != NONE)
	{
		struct object_datum *vehicle = object_checked(unit->object.parent_object_index, FALSE);

		out->unit_flags |= 1 << 4;
		if (vehicle)
			out->vehicle = tag_byte(vehicle->definition_index);
	}
	if (unit->unit.current_weapon_index >= 0 && unit->unit.current_weapon_index < MAXIMUM_WEAPONS_PER_UNIT)
	{
		struct object_datum *weapon =
			object_checked(unit->unit.weapon_object_indices[unit->unit.current_weapon_index], FALSE);

		if (weapon)
			out->weapon = tag_byte(weapon->definition_index);
	}
}
