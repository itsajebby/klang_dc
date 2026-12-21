/*
DC_INPUT_VEHICLE.C

Phase KBM: whether the first local player's unit is seated in a vehicle (dc_xbox_input.c: the mouse's right button is
the zoom on foot and the vehicle's secondary fire, the Xbox's left trigger, in a vehicle). Against the game's headers,
as dc_xbox_input.c is not.
*/

#include "cseries.h"
#include "objects/objects.h"
#include "units/units.h"
#include "game/players.h"

int halo_dc_local_player_seated(void)
{
	long player_index = local_player_get_player_index(0);
	long unit_index;

	if (player_index == NONE || (unit_index = player_get(player_index)->unit_index) == NONE)
		return 0;
	return unit_get(unit_index)->object.parent_object_index != NONE;
}
