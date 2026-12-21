/*
DC_DESPAWN.H

Phase DSP: the despawn rules for bodies and dropped items (dc_despawn.c;
build.py --despawn-*, every one off by default: they change gameplay)
*/

#ifndef __DC_DESPAWN_H__
#define __DC_DESPAWN_H__

#ifdef HALO_DC_DESPAWN
/* (game_engine.c, game_engine_update_purge: after the game's own purge, on
the host) */
void dc_despawn_update(void);
#endif

#endif
