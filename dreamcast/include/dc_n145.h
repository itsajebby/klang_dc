/* port: phase N145's counts (HALO_DC_PROBE_N145_COUNT, a probe, never a play build): what the sound's per-update and
per-frame work does, and what of it repeats with the same inputs. dc_aica_sound.c holds them; sound_render
prints them every 300 frames ("n145:") */
#ifndef DC_N145_H
#define DC_N145_H

enum
{
	/* the sound thread (dsound_sdl.c, dc_aica_sound.c) */
	N145_TICKS,          /* 10 ms wakes in the half clock */
	N145_KEPT_SIGNAL,    /* an update not left out: a new sound's signal */
	N145_KEPT_CLOSE,     /* ... the close rule */
	N145_KEPT_CLOSE_FINAL, /* ... the close rule, by streams only whose callback queues nothing more */
	N145_UPDATES,
	N145_STREAMS,        /* streams walked */
	N145_IDLE,           /* of them with no packets and no channels */
	N145_GAINS,          /* voice_gains made */
	N145_GAINS_3D,
	N145_GAINS_STEREO,
	N145_GAINS_KEY_SAME, /* every input the same as the stream's last update */
	N145_GAINS_OUT_SAME, /* left and right the same bits */
	N145_VOICE_UPDATES,  /* dc_aica_voice_update */
	N145_QUANT_SAME,     /* its volumes and pans the same as last update's */
	N145_HARDWARE,       /* voice_hardware_update (voices with channels) */
	N145_FEED_IDLE,      /* voice_feed left alone (no writes) */
	N145_FEED_WORK,
	N145_COMMANDS,       /* channel commands */
	N145_BRIDGES,        /* bridge_write calls */
	N145_BRIDGE_FRAMES,
	N145_BRIDGE_DIFFS,   /* (HALO_DC_PROBE_N145_CHECK) D's scan against today's search (a nibble, value or quant not the same) */
	N145_SETTLES,        /* bridges along a path (the rest of bridge_write's calls are settling units) */
	N145_ADVANCES,       /* aica.advance calls (packets' frames played) */
	N145_UPDATE_US,      /* the update's own time */
	/* the game's sound_render (sound_manager.c, game_sound.c) */
	N145_FRAMES,
	N145_SOUNDS,         /* sounds refreshed */
	N145_AUDIBLE_3D,     /* source_audible's nearest-listener searches */
	N145_OBSTRUCTIONS,   /* compute_sound_obstruction calls */
	N145_OBSTRUCTION_HITS,
	N145_RAYS,           /* its collision_test_vector */
	N145_LOOPING,        /* looping sounds processed */
	N145_CHANNELS_BUSY,  /* update_channels' channels with a sound */
	N145_RENDER_US,      /* sound_render's own time */
	N145_COUNT
};

extern unsigned long dc_n145[N145_COUNT];
void dc_n145_print(void);

#endif
