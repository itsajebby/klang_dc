/*
DC_VMU_SCORES.H

The match score on each player's VMU (build.py --vmu-scores; an internal note). The game's side
(dc_vmu_scores_game.c, called once a tick from game_engine_update) reads the scoreboard and publishes this snapshot when it
changed; the KOS side (dc_vmu_scores.c) draws it on the screens in its own thread. Plain C: both sides include it.
*/

#ifndef __HALO_DC_VMU_SCORES_H
#define __HALO_DC_VMU_SCORES_H

#define HALO_DC_SCORES_PORTS 4
#define HALO_DC_SCORES_STRING 8

/* the game types as the game numbers them (game_engine_type): 1 CTF, 2 Slayer, 3 Oddball, 4 King, 5 Race */
struct halo_dc_scores
{
	int engine;
	int teams;       /* a team game */
	int postgame;    /* the game is over */
	int minutes_left; /* the time limit's whole minutes left, rounded up; -1 no limit */
	int score_to_win; /* the variant's (CTF captures, Slayer kills); 0 where it is not shown */
	/* the teams' scores as the scoreboard prints them (the game's own text: a king's time is 1:23) */
	char team_score[2][HALO_DC_SCORES_STRING];
	/* by controller port */
	struct
	{
		int present;   /* a local player plays on this port */
		int team;      /* 0 red, 1 blue */
		int kills, deaths;
		char score[HALO_DC_SCORES_STRING];
		char top[HALO_DC_SCORES_STRING]; /* the best individual score in the game, as printed (a free-for-all) */
	} port[HALO_DC_SCORES_PORTS];
};

/* the KOS side: nonzero while a VMU with a screen is on the bus (the game side does nothing at all otherwise), and a request
for the next tick to publish whatever the snapshot is (a VMU newly found) */
extern volatile int halo_dc_vmu_scores_active;
extern volatile int halo_dc_vmu_scores_republish;
void halo_dc_vmu_scores_publish(const struct halo_dc_scores *scores);

#endif
