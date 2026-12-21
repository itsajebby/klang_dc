/*
DC_BUG_REPORT.H

The bug report (phase BR1, an internal note; build.py --bug-report): a record of 91 bytes (144 with a crash)
packed as dreamcast/tools/report_codec.py packs it, shown as one QR code. dc_bug_report.c holds the record, the
crash screen and its hooks; dc_bug_report_game.c reads the game's side of the record with checked reads.
*/

#ifndef __DC_BUG_REPORT_H
#define __DC_BUG_REPORT_H

enum
{
	HALO_DC_BUG_REPORT_CRASH = 1, /* an exception nothing handled, or a double fault */
	HALO_DC_BUG_REPORT_HALT = 2, /* the game's fatal stop (halt_and_catch_fire) */
	HALO_DC_BUG_REPORT_PANIC = 3, /* a KOS panic (arch_panic) or a KOS assertion */
	HALO_DC_BUG_REPORT_HANG = 4, /* in a game, no frame for HALO_DC_BUG_REPORT_HANG_SECONDS */
	HALO_DC_BUG_REPORT_REPORT = 5, /* a player's report (BR2's panel) */
};

/* the game's side of the record (dc_bug_report_game.c): every field left at its unknown value when a read fails */
struct halo_dc_bug_report_game
{
	unsigned char map; /* the index in the record's map table, 255 the menus or unknown */
	unsigned char game; /* the game type (low 3 bits), teams (bit 3) */
	unsigned char players; /* players in the game, every console */
	unsigned char local_views; /* the local players, 1-4 (0: unknown) */
	unsigned short game_seconds;
	short x, y, z; /* 1/64 world unit */
	unsigned char yaw; /* 256 steps a turn */
	signed char pitch;
	unsigned short cluster; /* 65535: none */
	unsigned char vehicle, weapon; /* the tag index's low byte + 1, 0 none */
	unsigned char unit_flags; /* bit 0 dead, 1 respawning, 4 in a vehicle, 6 cloaked */
};

/* dc_bug_report_game.c: the game's side, for the local player view (0-3) */
void halo_dc_bug_report_game_read(struct halo_dc_bug_report_game *out, int view);

/* dc_bug_report.c */
/* at boot (dc_main.c), on the program's thread, before the game's: the maps hash, the hooks */
void halo_dc_bug_report_start(void);
/* each presented frame (dc_bench.c), its time */
void halo_dc_bug_report_frame(unsigned long frame_us);
/* a map started (game_initialize_for_new_map's end) or is going (game_dispose_from_old_map): the hang watch's arming
and the heap's snapshot */
void halo_dc_bug_report_map_start(void);
void halo_dc_bug_report_map_end(void);
/* a heap block refused (dc_heap_strict.c, or the release's own wrap): its size and caller */
void halo_dc_bug_report_refused(unsigned long size, void *caller);
/* a warning reported (dc_assert.c): its site */
void halo_dc_bug_report_warning(void *at);
/* the game's fatal stop (main.c's halt_and_catch_fire): never returns, but in the probe */
void halo_dc_bug_report_halt(void *caller);
/* a record's URL (HALO_DC_BUG_REPORT_URL + base32) for kind, into text (at least HALO_DC_BUG_REPORT_TEXT bytes); the
record's length */
#define HALO_DC_BUG_REPORT_TEXT 320
int halo_dc_bug_report_text(int kind, int view, char *text);

/* the pause panel (phase BR2; dc_bug_report.c; ui_widget.c's port: hunk): X on a multiplayer pause screen shows a
report's code in that player's view, the game's 2D pass drawing the card and the text, the code a quad at the frame's
end (dc_pvr.c). view is the local player's index (0-3) */
/* the view's rectangle on the screen, each frame its pause screen is drawn */
void halo_dc_bug_report_panel_place(int view, int x0, int y0, int x1, int y1);
/* 1 shown with its code, 2 shown without (no memory), 0 closed (and open: 0 when the view's place is not known) */
int halo_dc_bug_report_panel_open(int view);
int halo_dc_bug_report_panel_state(int view);
void halo_dc_bug_report_panel_close(int view);
/* the code's width on the screen with its margin, for the text beside it; 0 without a code */
int halo_dc_bug_report_panel_code_width(int view);
/* the frame's end: the open panels' codes */
void halo_dc_bug_report_panel_draw(void);

#endif
