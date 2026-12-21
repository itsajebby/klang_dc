/*
DC_RELEASE_STUBS.C

The game's debug and measurement units (build.py DC_RELEASE_CUT_GAME_UNITS) as a RELEASE build has them: none (phase REL,
an internal note; build.py --release-cut, on in play_build.py --release and nowhere else). A disc nobody
measures never reads them: the game's own profile (the frame's timers, its graph and dump), the rasterizer's frame statistics,
profile and debug drawing, the debug console, telnet, and the debug keys. Each function the game calls in them does here what
it does there with the display or the console off, which is what every shipping build ran: the console never opens, the
profile display and graph are off, nothing is drawn or counted. The switches HaloScript's globals name are kept, so that
setting one does nothing. The callers of each unit were taken from ld's --cref (the Result of the task); the stub has
exactly the symbols another unit uses and no more.

Not here: cheats.c (its network-client enforcement is a game rule, compiled with HALO_DC_RELEASE_CUT in place), and KOS's
banner and consoles (dc_release_kos.c).

Built as the game's units are (build.py), against their headers.
*/

#include "cseries.h"
#include "cseries/errors.h"
#include "cseries/profile.h"
#include "hs/hs.h"
#include "main/console.h"
#include "main/debug_keys.h"
#include "networking/telnet_console.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/xbox/rasterizer_xbox_debug.h"
#include "rasterizer/xbox/rasterizer_xbox_state.h"
#include "interface/terminal.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ---------- profile.c: the frame's timers (all off: profile_global_enable is FALSE after cseries_initialize) */

boolean profile_timebase_ticks = FALSE;
boolean profile_global_enable = FALSE;
boolean profile_dump_frames = FALSE;
boolean profile_dump_lost_frames = FALSE;

void profile_initialize(void) {}
void profile_tick_start(void) {}
void profile_tick_end(void) {}
void profile_render_window_start(boolean player_window) {}
void profile_render_window_end(void) {}
void profile_render_start(void) {}
void profile_render_end(void) {}
void profile_frame_start(void) {}
void profile_frame_end(void) {}
void profile_idle_start(void) {}
void profile_idle_end(void) {}
void profile_lapsed_frames(short frames, boolean lapsed, char const *reason) {}
void profile_lapsed_msec(long msec) {}
void profile_seconds_elapsed(real seconds) {}
void profile_texture_start(void) {}
void profile_texture_end(void) {}
void profile_sections_activate(char const *section_name) {}
void profile_sections_deactivate(char const *section_name) {}
void profile_dump(const char *name, short sort_mode, short format_mode, short maximum_section_count, char *buffer)
{
	if (buffer)
	{
		buffer[0] = 0;
	}
}
void profile_dump_to_file(const char *name) {}

/* (the profile's graph and display read these; with no frames recorded they are empty) */
void profile_frame_iterator_new(struct profile_frame_iterator *iterator)
{
	if (iterator)
	{
		iterator->current_buffer_index = 0;
		iterator->next_buffer_index = 0;
	}
}
boolean profile_frame_iterator_next(struct profile_frame_iterator *iterator, struct profile_frame_info *info) { return FALSE; }
void profile_frame_get_messages(struct profile_frame_iterator *iterator, short *message_count, short maximum_message_count,
	char **messages, union point2d *locations, union real_argb_color const **colors)
{
	if (message_count)
	{
		*message_count = 0;
	}
}
long profile_frame_get_stalls(struct profile_frame_iterator *iterator, short *stall_index, real *stall_msec) { return 0; }
short profile_find_frame_value(const char *name, short *section_index_reference) { return NONE; }
real profile_frame_get_value(struct profile_frame_iterator *iterator, short frame_value, short section_index) { return 0.0f; }

/* ---------- rasterizer_frame_statistics.c (the counters are read only with statistics_mode on: never) */

boolean rasterizer_frame_statistics_initialize(void) { return TRUE; }
void rasterizer_frame_statistics_begin(void) {}
void rasterizer_frame_statistics_get_fps(struct rasterizer_frame_statistics_globals *frame_statistics) {}
void rasterizer_fps_accumulate(void) {}
long rasterizer_frame_statistics_count_static_vertices(struct triangle_buffer const *triangle_buffer, struct vertex_buffer const *vertex_buffer) { return 0; }
long rasterizer_frame_statistics_count_dynamic_vertices(long dynamic_triangle_buffer_index, long first_triangle_index, long triangle_count) { return 0; }
void rasterizer_frame_statistics_draw(void) {}
void rasterizer_frame_statistics_end(void) {}
void rasterizer_frame_statistics_dispose(void) {}

/* ---------- rasterizer_xbox_profile.c (the GPU timers of the Xbox's profile) */

/* (rasterizer_xbox.h's: it needs the XDK's types, which these stand-ins do not) */
boolean rasterizer_profile_initialize(void);
void rasterizer_profile_frame_begin(void);
void rasterizer_profile_window_begin(void);
void _rasterizer_profile_enable(boolean enable);
void rasterizer_profile_frame_end(void);
void rasterizer_profile_window_end(void);
void rasterizer_profile_dispose(void);

boolean rasterizer_profile_initialize(void) { return TRUE; }
void rasterizer_profile_frame_begin(void) {}
void rasterizer_profile_window_begin(void) {}
void _rasterizer_profile_enable(boolean enable) {}
void rasterizer_profile_begin(short profile) {}
void rasterizer_profile_end(short profile) {}
void rasterizer_profile_frame_end(void) {}
void rasterizer_profile_window_end(void) {}
void rasterizer_profile_dispose(void) {}

/* ---------- rasterizer_debug.c, rasterizer_xbox_debug.c (no debug geometry is made or drawn) */

boolean rasterizer_debug_initialize(void) { return TRUE; }
void rasterizer_debug_begin(void) {}
void rasterizer_debug_end(void) {}
void rasterizer_debug_dispose(void) {}
void rasterizer_debug_draw(void) {}
void rasterizer_debug_line(real_point3d const *p0, real_point3d const *p1, real_argb_color const *color) {}
void rasterizer_debug_line_shaded(real_point3d const *p0, real_point3d const *p1, real_argb_color const *color0, real_argb_color const *color1) {}
void _rasterizer_debug_immediate_begin(void) {}
void _rasterizer_debug_immediate_end(void) {}
void _rasterizer_debug_immediate_line(real_point3d const *p0, real_point3d const *p1, real_rgb_color const *color0, real_rgb_color const *color1) {}
void _rasterizer_debug_immediate_triangle(real_point3d const *p0, real_point3d const *p1, real_point3d const *p2, real_rgb_color const *color0, real_rgb_color const *color1, real_rgb_color const *color2) {}
void _rasterizer_debug_immediate_begin_screenspace(void) {}
void _rasterizer_debug_immediate_end_screenspace(void) {}
void _rasterizer_debug_immediate_line_screenspace(point2d const *p0, point2d const *p1, real_rgb_color const *color0, real_rgb_color const *color1) {}
void _rasterizer_debug_immediate_linestrip_screenspace(point2d const *points, short point_count, real_rgb_color const *color) {}

/* ---------- console.c (never open: nothing is typed, shown or kept; startup keeps init.txt's commands) */

boolean console_dump_to_file = FALSE;

void console_initialize(void) {}
void console_initialize_for_new_map(void) {}
void console_close(void) {}
boolean console_is_active(void) { return FALSE; }
void console_printf(boolean clear, const char *format, ...) {}
void console_warning(const char *format, ...) {}
/* (the one part of the console a release build keeps: init.txt's commands, one a line, through HaloScript. The test scenes start
their map this way (map_name ...); the release disc has no init.txt, so there it opens nothing and runs nothing) */
void console_startup(void)
{
	char buffer[200];
	FILE *file = fopen("d:\\init.txt", "r");

	if (file)
	{
		while (fgets(buffer, NUMBEROF(buffer) - 1, file))
		{
			strtok(buffer, "\r\n\t");
			if (hs_compile_and_evaluate(buffer))
			{
				error(_error_log, "init: %s", buffer);
			}
		}

		fclose(file);
	}
}
void console_dispose(void) {}
boolean console_update(void) { return FALSE; }

/* ---------- terminal.c (phase OP3: the on-screen text of the game's log and of its asserts, and its 32 lines of 290 bytes,
about 9.3 KB of heap and 1.9 KB of code. A release build shows none of the game's console lines (the Dreamcast shows only the
serious ones, and a release has no tester to read them: the halt itself is unchanged); terminal_shows answers as it does with
no config.toml, the serious kind only) */

#ifdef HALO_DC_TERMINAL_OUT
boolean terminal_render_enable = TRUE;
boolean terminal_command_running = FALSE;

void terminal_initialize(void) {}
void terminal_dispose(void) {}
void terminal_clear(void) {}
boolean terminal_gets_active(void) { return FALSE; }
boolean terminal_gets_begin(struct terminal_gets_state *state) { return FALSE; }
void terminal_gets_end(struct terminal_gets_state *state) {}
void terminal_draw(void) {}
boolean terminal_update(void) { return FALSE; }
void terminal_printf(real_argb_color const *color, char const *format, ...) {}
boolean terminal_shows(short kind) { return kind <= _terminal_message_serious; }
#endif /* HALO_DC_TERMINAL_OUT */

/* ---------- telnet_console.c, debug_keys.c */

void telnet_console_initialize(void) {}
void telnet_console_dispose(void) {}
void telnet_console_print(char *string) {}
void telnet_console_process(void) {}

void debug_keys_initialize(void) {}
void debug_keys_dispose(void) {}
void debug_keys_update(void) {}
