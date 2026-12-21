/*
DC_NETWORK_DISTRIBUTED.C

OpenCE's distributed netcode (port/linux/game: network_distributed.c,
network_objects.c, network_damage.c, network_actors.c, network_coop.c,
coop_enemies.c, coop_scripts.c, coop_spectate.c, network_votekick.c,
network_test.c; port/linux/NETCODE.md) as the Dreamcast's default build has
it: none (build.py, DC_NETWORK_GAME_UNITS). There is no network yet
(dc_xbox_net.c: the link is down), so every game is local: no machine is a
network host or client, there is no network co-op, and no vote. Each function
the game calls in them does here what it does there in a local game (most
return at once on game_connection() or network_coop_active()); the few that
do work in one, do it. build.py --network links the units themselves, and
the network disc (--network-mp) the multiplayer set of them
(DC_NETWORK_MP_GAME_UNITS), with the co-op units' stand-ins from here.

Built as the game's units are (build.py), against their headers.
*/

#include "cseries.h"
#include "game/game.h"
#include "game/players.h"
#include "main/console.h"
#include "math/real_math.h"
#include "objects/objects.h"

#include "coop_enemies.h"
#include "coop_scripts.h"
#include "coop_spectate.h"
#include "network_coop.h"
#include "network_votekick.h"

struct damage_data;
struct dead_camera;
struct unit_control_data;

/* (the network disc, build.py --network-mp, links the multiplayer set itself:
only the co-op units' stand-ins are its) */
#if defined(HALO_DC_ONE_PROGRAM)
/* port: the one program (build.py --one-program, phase OP1) links the multiplayer set too, and keeps these as its
split screen's: each renamed dc_local_NAME, which the mode's wrapper below calls while no network mode is on */
#define distributed_player_to_byte dc_local_distributed_player_to_byte
#define distributed_player_ping dc_local_distributed_player_ping
#define network_distributed_new_game dc_local_network_distributed_new_game
#define network_distributed_tick dc_local_network_distributed_tick
#define network_distributed_player_killed dc_local_network_distributed_player_killed
#define network_distributed_player_picked_up dc_local_network_distributed_player_picked_up
#define network_distributed_handle_message dc_local_network_distributed_handle_message
#define network_distributed_handle_stream_message dc_local_network_distributed_handle_stream_message
#define network_distributed_banned dc_local_network_distributed_banned
#define network_distributed_ban dc_local_network_distributed_ban
#define network_distributed_kick dc_local_network_distributed_kick
#define network_objects_new_object_index dc_local_network_objects_new_object_index
#define network_objects_creating_host_object dc_local_network_objects_creating_host_object
#define network_objects_may_delete dc_local_network_objects_may_delete
#define network_objects_placed dc_local_network_objects_placed
#define network_objects_damage_animation dc_local_network_objects_damage_animation
#define network_damage_deals dc_local_network_damage_deals
#define network_damage_replaying_kill dc_local_network_damage_replaying_kill
#define network_damage_killer_score dc_local_network_damage_killer_score
#define network_damage_player_effect dc_local_network_damage_player_effect
#define network_damage_aftermath dc_local_network_damage_aftermath
#define network_damage_note_grenade dc_local_network_damage_note_grenade
#endif
#if !defined(HALO_DC_NETWORK_MP) || defined(HALO_DC_ONE_PROGRAM)

/* ---------- network_distributed.c */

/* (no player in a byte: network_distributed.h's NO_PLAYER) */
#define NO_PLAYER 0xFF

byte distributed_player_to_byte(
	long player_index)
{
	return player_index != NONE ? (byte)DATUM_INDEX_TO_ABSOLUTE_INDEX(player_index) : NO_PLAYER;
}

/* (a ping is the host's measure, in a network game) */
long distributed_player_ping(
	short player_index)
{
	(void)player_index;
	return NONE;
}

/* (the host's and its clients' state for the new game: the latest input of
each player is player_queues_new.c's, linked in either build) */
void update_queues_distributed_reset(void);

void network_distributed_new_game(
	void)
{
	update_queues_distributed_reset();
}

void network_distributed_tick(
	void)
{
}

/* (the host notes a death, a client takes its killer: neither here) */
void network_distributed_player_killed(
	long *killing_player_index,
	long *killing_object_index,
	long dead_player_index,
	boolean *friendly_fire)
{
	(void)killing_player_index;
	(void)killing_object_index;
	(void)dead_player_index;
	(void)friendly_fire;
}

void network_distributed_player_picked_up(
	long player_index,
	short kind,
	long definition_index,
	short count)
{
	(void)player_index;
	(void)kind;
	(void)definition_index;
	(void)count;
}

/* (the message handlers', the host's server's: no message arrives, no
machine joins) */
void network_distributed_handle_message(
	long machine_index,
	word const *message,
	word size)
{
	(void)machine_index;
	(void)message;
	(void)size;
}

void network_distributed_handle_stream_message(
	long machine_index,
	word const *message,
	word size)
{
	(void)machine_index;
	(void)message;
	(void)size;
}

boolean network_distributed_banned(
	unsigned long address,
	char const *hardware_id)
{
	(void)address;
	(void)hardware_id;
	return FALSE;
}

void network_distributed_ban(
	long machine_index,
	unsigned long address,
	char const *names)
{
	(void)machine_index;
	(void)address;
	(void)names;
}

void network_distributed_kick(
	char const *names)
{
	(void)names;
}

/* ---------- network_objects.c */

/* the datum index a new object takes: the first free (a client's own come
from the upper half) */
long network_objects_new_object_index(
	void)
{
	return NONE;
}

boolean network_objects_creating_host_object(
	void)
{
	return FALSE;
}

/* (any object may be deleted: none is a host's) */
boolean network_objects_may_delete(
	long object_index)
{
	(void)object_index;
	return TRUE;
}

void network_objects_placed(
	void)
{
}

/* the flinch or death animation the unit picked, its own */
short network_objects_damage_animation(
	long unit_index,
	short type,
	short animation_index)
{
	(void)unit_index;
	(void)type;
	return animation_index;
}

/* ---------- network_damage.c */

/* (all damage is dealt where it is done: only a network client reports
it to the host instead) */
boolean network_damage_deals(
	struct damage_data const *damage,
	long object_index,
	short node_index,
	short region_index,
	short material_index,
	real_vector3d const *object_normal,
	boolean authorized)
{
	(void)damage;
	(void)object_index;
	(void)node_index;
	(void)region_index;
	(void)material_index;
	(void)object_normal;
	(void)authorized;
	return TRUE;
}

/* (a client replaying the host's killing blow) */
boolean network_damage_replaying_kill(
	void)
{
	return FALSE;
}

boolean network_damage_killer_score(
	long player_index,
	long *score)
{
	(void)player_index;
	(void)score;
	return FALSE;
}

/* (the host's damage, sent to its clients) */
void network_damage_player_effect(
	long player_index,
	struct damage_data const *damage,
	real total_damage)
{
	(void)player_index;
	(void)damage;
	(void)total_damage;
}

void network_damage_aftermath(
	long object_index,
	struct damage_data const *damage,
	unsigned long being_damaged_flags,
	real shield_damage,
	real body_damage,
	real body_damage_multiplier,
	short body_part,
	short node_index,
	short region_index,
	short material_index,
	long victim_player_index)
{
	(void)object_index;
	(void)damage;
	(void)being_damaged_flags;
	(void)shield_damage;
	(void)body_damage;
	(void)body_damage_multiplier;
	(void)body_part;
	(void)node_index;
	(void)region_index;
	(void)material_index;
	(void)victim_player_index;
}

void network_damage_note_grenade(
	long unit_index,
	short grenade_type)
{
	(void)unit_index;
	(void)grenade_type;
}

#endif /* !HALO_DC_NETWORK_MP */

#if defined(HALO_DC_ONE_PROGRAM)
#undef distributed_player_to_byte
#undef distributed_player_ping
#undef network_distributed_new_game
#undef network_distributed_tick
#undef network_distributed_player_killed
#undef network_distributed_player_picked_up
#undef network_distributed_handle_message
#undef network_distributed_handle_stream_message
#undef network_distributed_banned
#undef network_distributed_ban
#undef network_distributed_kick
#undef network_objects_new_object_index
#undef network_objects_creating_host_object
#undef network_objects_may_delete
#undef network_objects_placed
#undef network_objects_damage_animation
#undef network_damage_deals
#undef network_damage_replaying_kill
#undef network_damage_killer_score
#undef network_damage_player_effect
#undef network_damage_aftermath
#undef network_damage_note_grenade

/* ---------- the one program's mode wrappers (phase OP1)

Every entry point the game calls in the netcode (build.py NET_ENTRY_POINTS, from ld's --cref: each reference from
outside network_damage.o, network_objects.o and network_distributed.o to a symbol of theirs) is linked as --wrap: the
call comes here, and goes to the netcode (__real_NAME) while a network mode is on, and to the local stand-in above
(dc_local_NAME) otherwise. A split screen game runs as the game's own network server (MSS), and must never reach the
netcode while its section is heap (dc_one_program.h). The net line's three (the tick and the two message handlers)
are wrapped in dc_kos_net.c, which times them. A test build checks the section's canary words on the way in */

#include "dc_one_program.h"

/* (the few the stand-ins above did not need: the multiplayer disc's link drops their callers, the one program's keeps
them) */
static long dc_local_distributed_player_from_byte(
	byte player_index)
{
	(void)player_index;
	return NONE;
}

static void dc_local_network_objects_client_picked_up_weapon(
	short local_player_index,
	long unit_index,
	long definition_index)
{
	(void)local_player_index;
	(void)unit_index;
	(void)definition_index;
}

/* (network_test.c's, which runs in both modes: the scripted sessions host a split screen game too) */
static void dc_local_network_distributed_statistics(
	long *sent,
	long *received,
	long *corrections)
{
	*sent = *received = *corrections = 0;
}

static void dc_local_network_distributed_item_statistics(
	long *creates,
	long *deletes,
	long *failures,
	long *removed)
{
	*creates = *deletes = *failures = *removed = 0;
}

static void dc_local_network_damage_statistics(
	long *sent_reports,
	long *dealt_reports,
	long *rejected_reports,
	long *replayed_events)
{
	*sent_reports = *dealt_reports = *rejected_reports = *replayed_events = 0;
}

#if defined(HALO_DC_RELEASE_CUT)
#define NET_CANARY(name) do { } while (0)
#else
#define NET_CANARY(name) halo_dc_net_canary_check(name)
#endif

/* a wrapper that returns a value, and one that does not */
#define NET_WRAP(type, name, parameters, arguments) \
	type __real_##name parameters; \
	type dc_local_##name parameters; \
	type __wrap_##name parameters; \
	type __wrap_##name parameters \
	{ \
		if (!HALO_DC_NET_ON()) \
			return dc_local_##name arguments; \
		NET_CANARY(#name); \
		return __real_##name arguments; \
	}
#define NET_WRAP_VOID(name, parameters, arguments) \
	void __real_##name parameters; \
	void dc_local_##name parameters; \
	void __wrap_##name parameters; \
	void __wrap_##name parameters \
	{ \
		if (!HALO_DC_NET_ON()) \
		{ \
			dc_local_##name arguments; \
			return; \
		} \
		NET_CANARY(#name); \
		__real_##name arguments; \
	}

NET_WRAP(long, distributed_player_from_byte, (byte player_index), (player_index))
NET_WRAP(long, distributed_player_ping, (short player_index), (player_index))
NET_WRAP(byte, distributed_player_to_byte, (long player_index), (player_index))
NET_WRAP_VOID(network_damage_aftermath,
	(long object_index, struct damage_data const *damage, unsigned long being_damaged_flags, real shield_damage,
		real body_damage, real body_damage_multiplier, short body_part, short node_index, short region_index,
		short material_index, long victim_player_index),
	(object_index, damage, being_damaged_flags, shield_damage, body_damage, body_damage_multiplier, body_part,
		node_index, region_index, material_index, victim_player_index))
NET_WRAP(boolean, network_damage_deals,
	(struct damage_data const *damage, long object_index, short node_index, short region_index, short material_index,
		real_vector3d const *object_normal, boolean authorized),
	(damage, object_index, node_index, region_index, material_index, object_normal, authorized))
NET_WRAP(boolean, network_damage_killer_score, (long player_index, long *score), (player_index, score))
NET_WRAP_VOID(network_damage_note_grenade, (long unit_index, short grenade_type), (unit_index, grenade_type))
NET_WRAP_VOID(network_damage_player_effect, (long player_index, struct damage_data const *damage, real total_damage),
	(player_index, damage, total_damage))
NET_WRAP(boolean, network_damage_replaying_kill, (void), ())
NET_WRAP_VOID(network_distributed_ban, (long machine_index, unsigned long address, char const *names),
	(machine_index, address, names))
NET_WRAP(boolean, network_distributed_banned, (unsigned long address, char const *hardware_id), (address, hardware_id))
NET_WRAP_VOID(network_distributed_kick, (char const *names), (names))
NET_WRAP_VOID(network_distributed_new_game, (void), ())
NET_WRAP_VOID(network_distributed_player_killed,
	(long *killing_player_index, long *killing_object_index, long dead_player_index, boolean *friendly_fire),
	(killing_player_index, killing_object_index, dead_player_index, friendly_fire))
NET_WRAP_VOID(network_distributed_player_picked_up, (long player_index, short kind, long definition_index, short count),
	(player_index, kind, definition_index, count))
NET_WRAP_VOID(network_objects_client_picked_up_weapon, (short local_player_index, long unit_index, long definition_index),
	(local_player_index, unit_index, definition_index))
NET_WRAP(boolean, network_objects_creating_host_object, (void), ())
NET_WRAP(short, network_objects_damage_animation, (long unit_index, short type, short animation_index),
	(unit_index, type, animation_index))
NET_WRAP(boolean, network_objects_may_delete, (long object_index), (object_index))
NET_WRAP(long, network_objects_new_object_index, (void), ())
NET_WRAP_VOID(network_objects_placed, (void), ())
NET_WRAP_VOID(network_distributed_statistics, (long *sent, long *received, long *corrections),
	(sent, received, corrections))
NET_WRAP_VOID(network_distributed_item_statistics, (long *creates, long *deletes, long *failures, long *removed),
	(creates, deletes, failures, removed))
NET_WRAP_VOID(network_damage_statistics,
	(long *sent_reports, long *dealt_reports, long *rejected_reports, long *replayed_events),
	(sent_reports, dealt_reports, rejected_reports, replayed_events))
#endif /* HALO_DC_ONE_PROGRAM */

/* ---------- network_actors.c: the host's actors, driven on its clients */

void network_actors_note_control(
	long unit_index,
	struct unit_control_data const *control_data)
{
	(void)unit_index;
	(void)control_data;
}

void network_actors_note_impulse(
	long unit_index,
	short animation_impulse,
	real_vector2d const *alignment_vector)
{
	(void)unit_index;
	(void)animation_impulse;
	(void)alignment_vector;
}

void network_actors_note_melee(
	long unit_index,
	real_vector2d const *alignment_vector)
{
	(void)unit_index;
	(void)alignment_vector;
}

void network_actors_note_leap(
	long unit_index,
	real_vector2d const *alignment_vector)
{
	(void)unit_index;
	(void)alignment_vector;
}

void network_actors_note_speech(
	long unit_index,
	long sound_definition_index)
{
	(void)unit_index;
	(void)sound_definition_index;
}

void network_actors_note_user_animation(
	long unit_index,
	long animation_graph_index,
	short animation_index,
	boolean interpolate)
{
	(void)unit_index;
	(void)animation_graph_index;
	(void)animation_index;
	(void)interpolate;
}

void network_actors_drive(
	void)
{
}

/* ---------- network_coop.c: a network game on a campaign map */

boolean network_coop_active(
	void)
{
	return FALSE;
}

boolean network_coop_player_collisions(
	void)
{
	return TRUE;
}

boolean network_coop_devices_remote(
	void)
{
	return FALSE;
}

void network_coop_vehicle_dropped(
	long vehicle_index,
	long carrier_index)
{
	(void)vehicle_index;
	(void)carrier_index;
}

/* (FALSE: no co-op player's, for the caller to set) */
boolean network_coop_set_players_vitality(
	long unit_index,
	boolean maximum,
	real body,
	real shield)
{
	(void)unit_index;
	(void)maximum;
	(void)body;
	(void)shield;
	return FALSE;
}

/* (what the host's scripts did, queued for its clients) */
void network_coop_note_device_snap(
	short group_index)
{
	(void)group_index;
}

void network_coop_note_sound(
	short kind,
	long definition_index,
	long object_index,
	real scale)
{
	(void)kind;
	(void)definition_index;
	(void)object_index;
	(void)scale;
}

void network_coop_note_title(
	short title_index,
	real delay)
{
	(void)title_index;
	(void)delay;
}

void network_coop_note_hud(
	short kind,
	short value)
{
	(void)kind;
	(void)value;
}

void network_coop_note_player_effect(
	short kind,
	real a,
	real b,
	real c)
{
	(void)kind;
	(void)a;
	(void)b;
	(void)c;
}

void network_coop_note_nav_point(
	short kind,
	short nav_index,
	long target,
	long marker,
	real vertical_offset)
{
	(void)kind;
	(void)nav_index;
	(void)target;
	(void)marker;
	(void)vertical_offset;
}

void network_coop_note_unit_animation(
	long unit_index,
	long animation_graph_index,
	short animation_index,
	boolean interpolate)
{
	(void)unit_index;
	(void)animation_graph_index;
	(void)animation_index;
	(void)interpolate;
}

void network_coop_note_unit_open(
	long unit_index,
	boolean open)
{
	(void)unit_index;
	(void)open;
}

void network_coop_note_unit_animation_frame(
	long unit_index,
	short frame_index)
{
	(void)unit_index;
	(void)frame_index;
}

void network_coop_note_scenery_animation(
	long object_index,
	long animation_graph_index,
	short animation_index,
	short frame_index)
{
	(void)object_index;
	(void)animation_graph_index;
	(void)animation_index;
	(void)frame_index;
}

void network_coop_note_attach(
	long parent_index,
	char const *parent_marker_name,
	long child_index,
	char const *child_marker_name)
{
	(void)parent_index;
	(void)parent_marker_name;
	(void)child_index;
	(void)child_marker_name;
}

void network_coop_note_detach(
	long parent_index,
	long child_index)
{
	(void)parent_index;
	(void)child_index;
}

void network_coop_note_effect(
	long effect_definition_index,
	short cutscene_flag_index)
{
	(void)effect_definition_index;
	(void)cutscene_flag_index;
}

void network_coop_note_surface_broken(
	short breakable_surface_index,
	real_point3d const *epicenter)
{
	(void)breakable_surface_index;
	(void)epicenter;
}

void network_coop_note_object_effect(
	long effect_definition_index,
	long object_index,
	char const *marker_name)
{
	(void)effect_definition_index;
	(void)object_index;
	(void)marker_name;
}

/* (the vote to skip a cutscene is the co-op machines') */
boolean network_coop_skip_offered(
	void)
{
	return FALSE;
}

boolean network_coop_vote_skip(
	void)
{
	return FALSE;
}

/* (the host's clock kept through a revert; a local game's reverts with
its game state) */
void network_coop_reverted(
	long now)
{
	(void)now;
}

void network_coop_skip_done(
	void)
{
}

boolean network_coop_player_has_structure_bsp(
	long player_index)
{
	(void)player_index;
	return TRUE;
}

/* ---------- coop_enemies.c: co-op's extra enemies, the host's */

short coop_enemies_extra_count(
	long encounter_index,
	short count)
{
	(void)encounter_index;
	(void)count;
	return 0;
}

/* (asked only for extra enemies, of which there are none) */
boolean coop_enemies_spread_position(
	real_point3d const *origin,
	short number,
	long *taken,
	real_point3d *position)
{
	(void)origin;
	(void)number;
	(void)taken;
	(void)position;
	return FALSE;
}

boolean coop_enemies_fallback_position(
	real_point3d const *origin,
	short number,
	real_point3d *position)
{
	(void)origin;
	(void)number;
	(void)position;
	return FALSE;
}

void coop_enemies_rider_seated(
	long vehicle_index,
	long unit_index)
{
	(void)vehicle_index;
	(void)unit_index;
}

boolean coop_enemies_rider_unseated(
	long vehicle_index,
	long unit_index)
{
	(void)vehicle_index;
	(void)unit_index;
	return FALSE;
}

/* ---------- coop_scripts.c: the campaign's scripts, for co-op's players

None follows player0, and every player must be where a script waits for
them, as in the campaign. */

boolean coop_scripts_any_player_will_do(
	long object_list_index)
{
	(void)object_list_index;
	return FALSE;
}

/* (only once any player will do) */
void coop_scripts_gather_in_volume(
	short trigger_volume_index,
	long object_list_index)
{
	(void)trigger_volume_index;
	(void)object_list_index;
}

boolean coop_scripts_unit_near(
	long unit_index,
	real_point3d const *destination)
{
	real_point3d origin;

	if (unit_index == NONE || !destination)
		return FALSE;

	/* (in the world: a seated unit's position is its seat's, in the vehicle) */
	return distance_squared3d(destination, object_get_origin(unit_index, &origin)) <=
		COOP_SCRIPT_TELEPORT_RADIUS * COOP_SCRIPT_TELEPORT_RADIUS;
}

boolean coop_scripts_arrive_at(
	long player_index,
	real_point3d const *destination,
	long const *arrived_unit_indices,
	short arrived_count)
{
	(void)player_index;
	(void)destination;
	(void)arrived_unit_indices;
	(void)arrived_count;
	return FALSE;
}

void coop_scripts_teleport_followers(
	long unit_index,
	real_point3d const *destination)
{
	(void)unit_index;
	(void)destination;
}

void coop_scripts_suspend_followers(
	long unit_index,
	boolean suspended)
{
	(void)unit_index;
	(void)suspended;
}

void coop_scripts_exit_followers(
	long unit_index,
	long vehicle_index)
{
	(void)unit_index;
	(void)vehicle_index;
}

void coop_scripts_board_followers(
	long unit_index,
	long vehicle_index,
	char const *seat_name)
{
	(void)unit_index;
	(void)vehicle_index;
	(void)seat_name;
}

boolean coop_scripts_safe_to_save(
	void)
{
	return game_safe_to_save();
}

void coop_scripts_player_add_equipment(
	long unit_index,
	short starting_profile_index,
	boolean reset_equipment)
{
	player_add_equipment(unit_index, starting_profile_index, reset_equipment);
}

/* ---------- coop_spectate.c: a dead co-op player watching a teammate */

boolean coop_spectating(
	void)
{
	return FALSE;
}

long coop_spectate_unit(
	short local_player_index)
{
	(void)local_player_index;
	return NONE;
}

void coop_spectate_camera(
	struct dead_camera *camera)
{
	(void)camera;
}

void coop_spectate_draw(
	short local_player_index)
{
	(void)local_player_index;
}

/* (the line is the skip vote's, which only co-op has) */
void coop_skip_vote_draw(
	short local_player_index)
{
	(void)local_player_index;
}

/* ---------- network_votekick.c: the players' vote to kick a player (the
network disc's too: left out until a lobby or a later memory pass brings
it back, the user, 2026-11-03) */

boolean network_votekick_available(
	void)
{
	return FALSE;
}

boolean network_votekick_get_status(
	struct network_votekick_status *status)
{
	csmemset(status, 0, sizeof(*status));
	status->player_index = NONE;
	return FALSE;
}

/* (only from the scoreboard and the console, of a network game) */
boolean network_votekick_request(
	short player_index)
{
	(void)player_index;
	return FALSE;
}

boolean network_votekick_host(
	void)
{
	return FALSE;
}

boolean network_votekick_host_kick(
	short player_index,
	boolean ban)
{
	(void)player_index;
	(void)ban;
	return FALSE;
}

boolean network_votekick_player_named(
	char const *text)
{
	(void)text;
	console_warning("votekick: only in a network game");
	return FALSE;
}

short network_votekick_matching_player_names(
	char const *text,
	char (*names)[VOTEKICK_NAME_TEXT_SIZE],
	short maximum_count)
{
	(void)text;
	(void)names;
	(void)maximum_count;
	return 0;
}

void network_votekick_machine_joined(
	long machine_index)
{
	(void)machine_index;
}

boolean network_votekick_kept_out(
	unsigned long address,
	char const *hardware_id)
{
	(void)address;
	(void)hardware_id;
	return FALSE;
}

#if !defined(HALO_DC_NETWORK_MP) || defined(HALO_DC_NETWORK_TEST_OUT)

/* ---------- network_test.c: the scripted test sessions (debug.network_test) */

void network_test_update(
	boolean main_menu_loaded,
	real seconds)
{
	(void)main_menu_loaded;
	(void)seconds;
}

#endif /* !HALO_DC_NETWORK_MP || HALO_DC_NETWORK_TEST_OUT */

#if defined(HALO_DC_NETWORK_TEST_OUT)

/* (phase OP3: a release build's, --release-cut without --keep-network-test: network_test.c is not linked, 14.6 KB. The
perf overlay's score list, which a release has none of, reads "-" as with no game) */
void network_test_scores(
	char *text,
	int size)
{
	if (size > 1)
	{
		text[0] = '-';
		text[1] = 0;
	}
	else if (size > 0)
	{
		text[0] = 0;
	}
}

#endif /* HALO_DC_NETWORK_TEST_OUT */

#if defined(HALO_DC_NETWORK_MP)

/* ---------- the co-op units' parts the multiplayer netcode calls

(the network disc, build.py --network-mp: no co-op and no actors, so each
new game and tick has nothing of theirs to do, and a co-op message, which
no multiplayer machine sends, is read as entries of no size and dropped) */

void network_actors_new_game(void)
{
}

void network_actors_host_tick(void)
{
}

word network_actors_entry_size(void)
{
	return 0;
}

void network_actors_handle_states(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

word network_actors_damage_entry_size(void)
{
	return 0;
}

void network_actors_handle_damage(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

void network_coop_new_game(void)
{
}

void network_coop_host_tick(void)
{
}

void network_coop_client_tick(void)
{
}

void network_coop_note_player_structure_bsp(short player_index, short structure_bsp_index)
{
	(void)player_index;
	(void)structure_bsp_index;
}

word network_coop_presentation_entry_size(void)
{
	return 0;
}

void network_coop_handle_presentation(void const *entries, long host_time)
{
	(void)entries;
	(void)host_time;
}

word network_coop_event_entry_size(void)
{
	return 0;
}

void network_coop_handle_events(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

word network_coop_skip_vote_entry_size(void)
{
	return 0;
}

void network_coop_handle_skip_vote(long machine_index, void const *entries)
{
	(void)machine_index;
	(void)entries;
}

word network_coop_device_group_entry_size(void)
{
	return 0;
}

void network_coop_handle_device_groups(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

word network_coop_object_names_entry_size(void)
{
	return 0;
}

void network_coop_handle_object_names(void const *entries)
{
	(void)entries;
}

word network_coop_object_transform_entry_size(void)
{
	return 0;
}

void network_coop_handle_object_transforms(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

word network_coop_object_look_entry_size(void)
{
	return 0;
}

void network_coop_handle_object_looks(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

word network_coop_screen_effect_entry_size(void)
{
	return 0;
}

void network_coop_handle_screen_effect(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

word network_coop_device_state_entry_size(void)
{
	return 0;
}

void network_coop_handle_device_states(void const *entries, short count)
{
	(void)entries;
	(void)count;
}

/* ---------- network_votekick.c's, which the multiplayer netcode calls (no
kick vote on the network disc for now: a vote message, which no machine of
this build sends, is read as entries of no size and dropped) */

void network_votekick_new_game(void)
{
}

void network_votekick_host_tick(void)
{
}

word network_votekick_request_entry_size(void)
{
	return 0;
}

void network_votekick_handle_request(long machine_index, void const *entries, boolean from_stream)
{
	(void)machine_index;
	(void)entries;
	(void)from_stream;
}

word network_votekick_status_entry_size(void)
{
	return 0;
}

void network_votekick_handle_status(void const *entries)
{
	(void)entries;
}

#endif /* HALO_DC_NETWORK_MP */

/* (and the menus' split screen host's, build.py --menu-start: phase MSS) */
#if defined(HALO_DC_NETWORK_MP) || defined(HALO_DC_MENU_START)

/* ---------- p2p.c's, which the multiplayer netcode calls: internet play
(not vendored for the Dreamcast), its Discord user and hardware id (the
console has neither: an empty one is none) */

void p2p_discord_identity(char *id, int id_size, char *name, int name_size)
{
	if (id_size > 0)
		id[0] = 0;
	if (name_size > 0)
		name[0] = 0;
}

/* (as p2p.c keeps them: only the characters allowed, digits in an id;
letters, digits, "_", "." and "-" in a name) */
void p2p_discord_sanitize(char *destination, int size, const char *source, int name)
{
	int length = 0;

	while (source && *source && length + 1 < size)
	{
		char character = *source++;

		if ((character >= '0' && character <= '9') || (name && ((character >= 'a' && character <= 'z') ||
			(character >= 'A' && character <= 'Z') || character == '_' || character == '.' || character == '-')))
		{
			destination[length++] = character;
		}
	}
	if (size > 0)
		destination[length] = 0;
}

void p2p_hardware_id(char *hex, int size)
{
	if (size > 0)
		hex[0] = 0;
}

/* (lowercase hex digits only) */
void p2p_hardware_id_sanitize(char *destination, int size, const char *source)
{
	int length = 0;

	while (source && *source && length + 1 < size)
	{
		char character = *source++;

		if ((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f'))
			destination[length++] = character;
	}
	if (size > 0)
		destination[length] = 0;
}

/* (no internet play peers) */
unsigned long p2p_peer_endpoint_address(unsigned long virtual_address)
{
	(void)virtual_address;
	return 0;
}

int p2p_join_invite(char const *text)
{
	(void)text;
	return 0;
}

void p2p_lobby_browse(int on)
{
	(void)on;
}

struct p2p_listing;

int p2p_lobby_games(struct p2p_listing *games, int maximum_count)
{
	(void)games;
	(void)maximum_count;
	return 0;
}

void p2p_set_hosting_public(int public)
{
	(void)public;
}

void p2p_set_hosting_allowed(int allowed)
{
	(void)allowed;
}

void p2p_set_hosting_password(const char *password)
{
	(void)password;
}

void p2p_set_game_player_counts(int count, int maximum)
{
	(void)count;
	(void)maximum;
}

void p2p_set_game_listing(const char *name, const char *map, const char *gametype, int engine_type, int open,
	int in_progress, int has_teams)
{
	(void)name;
	(void)map;
	(void)gametype;
	(void)engine_type;
	(void)open;
	(void)in_progress;
	(void)has_teams;
}

int p2p_invite_link(char *link, int size)
{
	if (size > 0)
		link[0] = 0;
	return 0;
}

int p2p_peer_address(const unsigned char *identifier, unsigned long *address)
{
	(void)identifier;
	(void)address;
	return 0;
}

void p2p_lobby_refresh(void)
{
}

void p2p_lobby_mark_failed(const unsigned char *identifier)
{
	(void)identifier;
}

int p2p_listing_unlock(struct p2p_listing *listing, const char *password)
{
	(void)listing;
	(void)password;
	return 0;
}

#endif /* HALO_DC_NETWORK_MP || HALO_DC_MENU_START */
