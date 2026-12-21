/*
UI_WIDGET_GAME_DATA_INPUT_FUNCTIONS.H

header included in hcex build.
*/

#ifndef __UI_WIDGET_GAME_DATA_INPUT_FUNCTIONS_H
#define __UI_WIDGET_GAME_DATA_INPUT_FUNCTIONS_H
#pragma once

/* ---------- headers */

#include "cseries/cseries.h"

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

struct widget_instance;

typedef void (*ui_widget_game_data_function)(
	struct widget_instance *widget);

/* ---------- prototypes/UI_WIDGET_GAME_DATA_INPUT_FUNCTIONS.C */

void ui_widget_game_data_function_invoke(
	struct widget_instance *widget,
	word function);

#if defined(HALO_DC_ONE_PROGRAM)
/* port: a row of Dreamcast Live's games list (phase LUI): the table's columns and the description pane's lines, as
string indices of the game's own lists (map: ui\shell\main_menu\mp_map_list; the rest: ui\multiplayer_game_text) */
struct ui_widget_port_live_row
{
	wchar_t const *host;
	short map_string;
	short type_string;
	short players;
	short maximum;
	/* ms, -1 when none was timed */
	short ping;
	boolean open;
	/* (phase JIP, 2026-12-19) under way but joinable: open and in progress (the host's advertisement says so, apart from
	open): "In Progress" in the pane, the row not dim */
	boolean in_progress;
	short status_string;
	short mode_string;
	short score_limit;
	short score_string;
};

boolean ui_widget_port_live_row(long row, struct ui_widget_port_live_row *out);

/* port: Dreamcast Live's lobby (phase LUI items 6 and 7): the joined game's summary (as a row of the list: host, map,
rules, players of maximum, mode, score), its players in the game's order with their ready, and this console's ping */
enum { UI_PORT_LIVE_LOBBY_PLAYERS = 16, UI_PORT_LIVE_LOBBY_HOST = -2 };

struct ui_widget_port_live_lobby_player
{
	wchar_t const *name;
	/* _team_red, _team_blue, or NONE (a free-for-all) */
	short team;
	/* the READY column (phase LUI item 7): 1 ready, 0 not */
	short ready;
	boolean local;
	/* the host console's player 1 (the crown by its name) */
	boolean host;
	/* its slot in the game's players (NONE a stand-in) and its console: the host's kick */
	short slot;
	short machine;
};

struct ui_widget_port_live_lobby
{
	struct ui_widget_port_live_row game;
	boolean teams;
	boolean hosting;
	/* the host's countdown: -1 not started, 0 starting */
	short seconds_to_start;
	/* the network bar's ping: this console's to the host in ms (the list's), UI_PORT_LIVE_LOBBY_HOST on the host, -1
	not known */
	short own_ping;
	short count;
	struct ui_widget_port_live_lobby_player players[UI_PORT_LIVE_LOBBY_PLAYERS];
};

boolean ui_widget_port_live_lobby(struct ui_widget_port_live_lobby *out);
/* a test build's stand-in countdown (debug.live_test_lobby_countdown): its seconds left, or -1 */
short ui_widget_port_live_lobby_test_seconds(void);
/* whether the lobby is drawn as a test joiner's (debug.live_test_lobby, not as the host) */
boolean ui_widget_port_live_lobby_test_joiner(void);
/* a joiner's A: its player of the controller ready, or not; the host's kick of a console */
boolean ui_widget_port_live_lobby_toggle_ready(short controller_index);
boolean ui_widget_port_live_lobby_kick(short machine);
/* Y's CHANGE TEAM: its player of the controller on the other team */
boolean ui_widget_port_live_lobby_change_team(short controller_index);
#endif

/* ---------- globals */

/* ---------- public code */

#endif // __UI_WIDGET_GAME_DATA_INPUT_FUNCTIONS_H
