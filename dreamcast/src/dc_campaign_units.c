/*
DC_CAMPAIGN_UNITS.C

The campaign's units (build.py DC_CAMPAIGN_GAME_UNITS: the AI, source/ai) as
the multiplayer disc has them: none (build.py --disc multiplayer; the log, the project log,
"Two discs"). A multiplayer map places no encounters and its units have no
actors, so every function the game calls in them does here what it does
there in a game with no actors: the unit, damage, vehicle and dialogue
handlers have no actor to tell, the AI's profile has nothing to show, and
HaloScript's AI functions find no actors (a living count of 0, an empty
object list). (The AI's debug display, ai_debug.c, is left out of every
build: dc_debug_units.c.) What the AI did that is not the AI's, the
scripts' team allegiances and a unit's killing spree, is done as there.

Built as the game's units are (build.py), against their headers.
*/

#include "cseries.h"
#include "ai/ai.h"
#include "ai/actor_types.h"
#include "ai/actors.h"
#include "ai/ai_communication.h"
#include "ai/ai_debug.h"
#include "ai/ai_profile.h"
#include "ai/ai_scenario_definitions.h"
#include "ai/ai_script.h"
#include "ai/path.h"
#include "game/game.h"
#include "game/game_allegiance.h"
#include "hs/object_lists.h"
#include "math/real_math.h"
#include "units/units.h"

struct damage_data;
struct scenario;

/* ---------- globals */

/* (the AI's profile switches, which HaloScript's globals and the debug keys
name, as ai_profile.c keeps them) */
struct ai_profile_globals ai_profile;
/* (no actors: units with no actor never look in it) */
struct data_array *actor_data = NULL;
boolean debug_obstacle_path = FALSE;
boolean debug_obstacle_path_on_failure = FALSE;

/* (HaloScript's names of the actor types and the AI's default states, as
actor_types.c and ai_scenario_definitions.c have them) */
const char *global_actor_type_names[NUMBER_OF_ACTOR_TYPES] =
{
	"elite",
	"jackal",
	"grunt",
	"hunter",
	"engineer",
	"assassin",
	"player",
	"marine",
	"crew",
	"combat_form",
	"infection_form",
	"carrier_form",
	"monitor",
	"sentinel",
	"none",
	"mounted_weapon",
};

char const *global_ai_default_state_names[12] =
{
	"none",
	"sleep",
	"alert",
	"move_repeat",
	"move_loop",
	"move_loop_back_and_forth",
	"move_loop_random",
	"move_random",
	"guard",
	"guard_at_position",
	"search",
	"flee",
};

/* ---------- actor_looking.c (a vector check the units' assertions make) */

boolean valid_real_normal2d(
	real_vector2d const *normal)
{
	return valid_realcmp(magnitude_squared2d(normal), 1.0f);
}

/* ---------- ai.c */

/* (the AI's debug switches and profile are set up as ai.c sets them: the
game reads them, players.c the selected squad when a player spawns) */
void ai_initialize(
	void)
{
	ai_debug_initialize();
	csmemset(&ai_profile, 0, sizeof(ai_profile));
	ai_profile.show = TRUE;
}

void ai_dispose(void) {}
void ai_initialize_for_new_map(void) {}
void ai_dispose_from_old_map(void) {}
void ai_place(void) {}
void ai_update(void) {}
void ai_disconnect_from_structure_bsp(void) {}
void ai_reconnect_to_structure_bsp(void) {}
void ai_globals_ai_active(boolean enabled) {}
void ai_globals_dialogue_triggers_enabled(boolean enabled) {}
void ai_globals_grenades_enabled(boolean enabled) {}
void ai_create_mounted_weapons_for_unit(long unit_index) {}

/* (no actor's damage is adjusted: damage.c keeps its own) */
boolean ai_adjust_damage(long actor_index, struct damage_data *damage_data, real *damage) { return FALSE; }

/* (no enemy actor endangers a player: it is safe to save) */
boolean ai_enemies_attacking_player(void) { return FALSE; }
boolean ai_enemies_can_see_player(void) { return FALSE; }
boolean ai_port_enemies_attacking_unit(long unit_index) { return FALSE; }

/* (the events the AI hears: no actor to hear them) */
void ai_handle_allegiance_status_changed(short team1_index, short team2_index, boolean currently_broken, boolean permanently_broken) {}
void ai_handle_bump(long unit_index, long object_index, union real_vector3d const *old_velocity) {}
void ai_handle_damage(long unit_index, long shooter_object_index, short damage_category, real fraction, union real_vector3d *damage_velocity, boolean delayed) {}
void ai_handle_death(long unit_index, long killer_object_index, short damage_category) {}
void ai_handle_deleted_object(long object_index) {}
void ai_handle_enter_vehicle(long unit_index, long vehicle_index) {}
void ai_handle_exit_vehicle(long unit_index, long vehicle_index) {}
void ai_handle_spatial_effect(long object_index, real_point3d const *position, short effect_type, short volume, short count) {}
void ai_handle_unit_effect(long unit_index, short effect_type, short volume) {}

/* (a killing spree is counted as ai.c counts it, and nobody remarks on it:
its MINIMUM_PLAYER_KILLING_SPREE and MINIMUM_ACTOR_KILLING_SPREE) */
boolean ai_handle_killing_spree(
	long unit_index,
	short killing_spree_count)
{
	return killing_spree_count >= (unit_get(unit_index)->unit.player_index != NONE ? 5 : 3);
}

boolean ai_try_vehicle_eviction(long actor_index, long entering_unit_index, boolean immediate) { return FALSE; }

/* (objects.c's release of inactive encounters and swarms when its memory
is full: none to release) */
void ai_find_inactive_encounters(byte *working_memory, short working_memory_size) {}
boolean ai_release_inactive_encounters(char *result_description, boolean *more_to_release, byte *working_memory, short working_memory_size) { return FALSE; }
boolean ai_release_inactive_swarms(char *result_description, boolean *more_to_release, byte *working_memory, short working_memory_size) { return FALSE; }

/* ---------- actors.c, actor_combat.c, actor_moving.c (an actor's: none) */

void actor_died(long actor_index) {}
void actor_erase(long actor_index, boolean immediate) {}
void actor_swarm_unit_died(long actor_index, long unit_index) {}
boolean actor_firing_blindly(long actor_index) { return FALSE; }
boolean actor_get_running_blind_vector(long actor_index, real_vector3d *run_vector) { return FALSE; }
boolean actor_has_unlimited_grenades(long actor_index) { return FALSE; }
boolean actor_is_leaping(long actor_index) { return FALSE; }
long actor_aim_grenade(long actor_index, real_point3d const *origin, real_vector3d *vector) { return NONE; }
long actor_aim_projectile(long actor_index, real_point3d const *origin, real_vector3d *vector, real *error_reference) { return NONE; }
boolean actor_aim_jump(long actor_index, long unit_index, boolean leap, real jump_magnitude, real_vector3d *jump_velocity) { return FALSE; }
/* (a unit that spawns actors when it dies, a flood carrier: none spawn) */
short actors_spawn_from_unit(long unit_index, long actor_variant_definition_index, short actor_count, real throw_velocity) { return 0; }

/* ---------- ai_communication.c (no actor hears, speaks or replies) */

void ai_communication_packet_new(
	struct ai_information_packet *information)
{
	csmemset(information, 0, sizeof(*information));
	information->target_unit_index = NONE;
	information->communication_type = NONE;
	information->dialogue_type_index = NONE;
	information->damage_category = NONE;
}

void ai_communication_event(short communication_type, long subject_unit_index, long cause_unit_index, short hostility, short damage_type, short information_type, struct ai_information_data *information_data) {}
void ai_communication_started(long unit_index, short priority, short vocalization_type, struct ai_information_packet *information) {}
void ai_communication_finished(long unit_index, short priority, short vocalization_type, boolean reply_to_player, long preselected_reply_actor_index, struct ai_information_packet *information) {}
void ai_communication_notify(long unit_index, short priority, short vocalization_type, struct ai_information_packet *ai_information) {}

/* ---------- ai_profile.c, path_obstacle_avoidance.c (nothing to show) */

short ai_profile_change_render_spray(void) { return 0; }
void ai_profile_display(char *buffer) {}
void ai_profile_render(void) {}
void render_debug_obstacle_path(void) {}

/* ---------- ai_script.c: HaloScript's AI functions (no actors to find) */

boolean ai_index_from_string(struct scenario *scenario, char const *ai_string, long *ai_index_reference) { return FALSE; }

/* (the actors' units: none, in a new list as ai_script.c makes it) */
long object_list_from_ai_reference(
	long ai_reference)
{
	return ai_reference != NONE ? object_list_new() : NONE;
}

/* (team allegiances are the game's, set as ai_script.c sets them) */
void ai_scripting_allegiance(
	short team_index0,
	short team_index1)
{
	if (team_index0 != NONE && team_index1 != NONE)
	{
		short special_team_index = NONE;
		short incident_decay_time = NONE;
		short incident_threshold = NONE;
		boolean requires_communication = FALSE;
		boolean suspicious = FALSE;

		if (team_index0 == _game_team_player)
			special_team_index = team_index1;
		else if (team_index1 == _game_team_player)
			special_team_index = team_index0;

		switch (special_team_index)
		{
		case _game_team_human:
		case _game_team_sentinel:
		{
			short incident_decay_times[NUMBER_OF_GAME_DIFFICULTY_LEVELS] =
				{300, 450, 1200, 2700};

			suspicious = TRUE;
			incident_threshold = 5;
			incident_decay_time = incident_decay_times[game_difficulty_level_get()];
			requires_communication = special_team_index == _game_team_human;
			break;
		}
		}

		game_allegiance_create(
			team_index0,
			suspicious && team_index0 == special_team_index,
			team_index1,
			suspicious && team_index1 == special_team_index,
			incident_threshold,
			incident_decay_time,
			requires_communication);
	}
}

void ai_scripting_allegiance_remove(
	short team1_index,
	short team2_index)
{
	if (team1_index != NONE && team2_index != NONE)
		game_allegiance_remove(team1_index, team2_index);
}

boolean ai_scripting_allegiance_broken(
	short team1_index,
	short team2_index)
{
	return team1_index != NONE && team2_index != NONE &&
		game_team_is_ally(team1_index, team2_index) &&
		game_team_is_enemy(team1_index, team2_index);
}

/* (the rest: no actors, encounters, conversations or command lists) */
void ai_scripting_allow_charge(long ai_reference, boolean allow) {}
void ai_scripting_allow_dormant(long ai_reference, boolean allow) {}
void ai_scripting_attach_free(long unit_index, long actor_variant_definition_index) {}
void ai_scripting_attach_unit(long unit_index, long ai_reference) {}
void ai_scripting_attack(long ai_reference) {}
void ai_scripting_automatic_migration_target(long ai_reference, boolean automatic) {}
void ai_scripting_berserk(long ai_reference, boolean berserk) {}
void ai_scripting_braindead(long ai_reference, boolean braindead) {}
void ai_scripting_braindead_by_unit(long object_list_index, boolean braindead) {}
void ai_scripting_command_list(long ai_reference, short command_list_index) {}
void ai_scripting_command_list_advance(long ai_reference) {}
void ai_scripting_command_list_advance_by_unit(long unit_index) {}
void ai_scripting_command_list_by_unit(long unit_index, short command_list_index) {}
short ai_scripting_command_list_status(long object_list_index) { return 0; }
boolean ai_scripting_conversation(short conversation_index) { return FALSE; }
void ai_scripting_conversation_advance(short conversation_index) {}
short ai_scripting_conversation_line(short conversation_index) { return 0; }
short ai_scripting_conversation_status(short conversation_index) { return 0; }
void ai_scripting_conversation_stop(short conversation_index) {}
void ai_scripting_defend(long ai_reference) {}
void ai_scripting_deselect(void) {}
void ai_scripting_detach_unit(long unit_index) {}
void ai_scripting_erase(long ai_reference) {}
void ai_scripting_erase_all(void) {}
void ai_scripting_exit_vehicle(long ai_reference) {}
void ai_scripting_follow_distance(long ai_reference, real distance) {}
void ai_scripting_follow_target_ai(long ai_reference, long target_ai_reference) {}
void ai_scripting_follow_target_disable(long ai_reference) {}
void ai_scripting_follow_target_players(long ai_reference) {}
void ai_scripting_follow_target_unit(long ai_reference, long unit_index) {}
void ai_scripting_force_active(long ai_reference, boolean force) {}
void ai_scripting_force_active_by_unit(long unit_index, boolean force) {}
void ai_scripting_free(long ai_reference) {}
void ai_scripting_free_units(long object_list_index) {}
void ai_scripting_go_to_vehicle(long ai_reference, long unit_index, char const *seat_substring_name) {}
void ai_scripting_go_to_vehicle_override(long ai_reference, long unit_index, char const *seat_substring_name) {}
short ai_scripting_going_to_vehicle(long unit_index) { return 0; }
void ai_scripting_ignore(long object_list_index, boolean ignore) {}
boolean ai_scripting_is_attacking(long ai_reference) { return FALSE; }
void ai_scripting_kill(long ai_reference) {}
void ai_scripting_kill_silent(long ai_reference) {}
void ai_scripting_link_activation(long ai_reference, long link_ai_reference) {}
short ai_scripting_living_count(long ai_reference) { return 0; }
real ai_scripting_living_fraction(long ai_reference) { return 0.0f; }
void ai_scripting_look_at_object(long unit_index, long object_index) {}
void ai_scripting_magically_see_encounter(long ai_reference, long target_ai_reference) {}
void ai_scripting_magically_see_players(long ai_reference) {}
void ai_scripting_magically_see_unit(long ai_reference, long unit_index) {}
void ai_scripting_maneuver(long ai_reference) {}
void ai_scripting_maneuver_enable(long ai_reference, boolean enable) {}
void ai_scripting_migrate(long source_ai_reference, long target_ai_reference) {}
void ai_scripting_migrate_and_speak(long source_ai_reference, long target_ai_reference, char const *speech_type) {}
void ai_scripting_migrate_by_unit(long object_list_index, long target_ai_reference) {}
short ai_scripting_nonswarm_count(long ai_reference) { return 0; }
void ai_scripting_place(long ai_reference) {}
void ai_scripting_playfight(long ai_reference, boolean playfight) {}
void ai_scripting_prefer_target(long object_list_index, boolean prefer) {}
void ai_scripting_reconnect(void) {}
void ai_scripting_renew(long ai_reference) {}
void ai_scripting_retreat(long ai_reference) {}
void ai_scripting_select(long ai_reference) {}
void ai_scripting_set_blind(long ai_reference, boolean blind) {}
void ai_scripting_set_current_state(long ai_reference, short current_state) {}
void ai_scripting_set_deaf(long ai_reference, boolean deaf) {}
void ai_scripting_set_respawn(long ai_reference, boolean respawn) {}
void ai_scripting_set_return_state(long ai_reference, short default_state) {}
void ai_scripting_set_team(long ai_reference, short team_index) {}
void ai_scripting_spawn_actor(long ai_reference) {}
short ai_scripting_status(long ai_reference) { return 0; }
void ai_scripting_stop_looking(long unit_index) {}
real ai_scripting_strength(long ai_reference) { return 0.0f; }
short ai_scripting_swarm_count(long ai_reference) { return 0; }
void ai_scripting_teleport_starting_location(long ai_reference) {}
void ai_scripting_teleport_starting_location_if_unsupported(long ai_reference) {}
void ai_scripting_timer_expire(long ai_reference) {}
void ai_scripting_timer_start(long ai_reference) {}
void ai_scripting_try_to_fight(long ai_reference, long target_ai_reference) {}
void ai_scripting_try_to_fight_nothing(long ai_reference) {}
void ai_scripting_try_to_fight_player(long ai_reference) {}
void ai_scripting_vehicle_encounter(long unit_index, long ai_reference) {}
void ai_scripting_vehicle_enterable_actor_type(long unit_index, short actor_type) {}
void ai_scripting_vehicle_enterable_actors(long unit_index, long ai_reference) {}
void ai_scripting_vehicle_enterable_disable(long unit_index) {}
void ai_scripting_vehicle_enterable_distance(long unit_index, real distance) {}
void ai_scripting_vehicle_enterable_team(long unit_index, short team_index) {}
