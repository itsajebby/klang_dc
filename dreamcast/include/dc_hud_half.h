/*
DC_HUD_HALF.H

Phase HA (build.py --hud-half-rate, an internal note): the HUD at half rate at 4 views. Each view
runs the game's HUD code (interface_draw_screen's hud_draw_screen and game_engine_post_rasterize) on alternate frames,
the views staggered (2 of 4 a frame); on the other frames it sends again what that code drew in its last run, kept in
a compact form (dc_native_hud.c), and runs only the code whose writes outlive the frame (sounds, the messages' and the
game type's timers, the unit panel's unit index, the motion sensor's history), with its draws dropped. 2 views too with
--hud-half-rate-2v (phase HA2V, the two views staggered). 1 and 3 views: off.
*/

#ifndef DC_HUD_HALF_H
#define DC_HUD_HALF_H

#if defined(HALO_DC_HUD_HALF_RATE) || defined(HALO_DC_HUD_HALF_RATE_AB) || defined(HALO_DC_HUD_HALF_RATE_CHECK)
#define HALO_DC_HUD_HALF_RATE_ANY 1
#endif

#ifdef HALO_DC_HUD_HALF_RATE_ANY

/* the region's modes */
enum
{
	DC_HHA_OFF,
	DC_HHA_RUN,     /* the code runs, its draws kept */
	DC_HHA_REPLAY,  /* the last run's draws sent again, the code's lasting writes made, its draws dropped */
};

/* interface_draw_screen, before hud_draw_screen: the view (render.local_player_index), the render frame and the local
players. REPLAY: the kept draws are already sent */
int dc_hud_half_begin(short view, unsigned long frame, short views);
/* after game_engine_post_rasterize */
void dc_hud_half_end(void);
/* (hud.c) the draw-only parts of hud_draw_screen are skipped */
extern int dc_hud_half_replaying;
/* (rasterizer_text.c, dc_pvr.c) draws are dropped */
extern int dc_hud_half_muted;
/* (motion_sensor.c's motion_sensor_draw_screen) the run drew the sensor: its history is updated on a replay */
extern int dc_hud_half_sensor_drawn;
/* (hud_unit.c) the replayed view's last run drew the sensor */
int dc_hud_half_sensor_wanted(short view);

/* dc_pvr.c's taps (dc_hud_half_tapping nonzero: recording or muted): 1, the draw dropped */
struct dc_pvr_state;
struct dc_pvr_vertex;
extern int dc_hud_half_tapping;
int dc_hud_half_tap_quads(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices,
	unsigned long quad_count);
int dc_hud_half_tap_quad_runs(const struct dc_pvr_state *states, const unsigned short *quad_counts,
	unsigned long run_count, const struct dc_pvr_vertex *vertices);
int dc_hud_half_tap_triangles(const struct dc_pvr_state *state, const struct dc_pvr_vertex *vertices,
	unsigned long count);
/* a draw the store cannot keep (strips, interleaved passes): the record is not kept; muted, dropped */
int dc_hud_half_tap_other(void);
/* (dc_pvr.c) a texture freed or reloaded in place: a kept record that draws from it is not sent again */
void dc_hud_half_texture_changed(const void *texels);

#endif

#endif
