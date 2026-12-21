/*
DC_START_COMMANDS.C

Console commands run once a map is under way: /cd/start.txt, one HaloScript
expression a line (# begins a comment), evaluated START_DELAY_FRAMES after
a game (or the main menu) has been up, and again after each new map. init.txt's
commands run at start-up, before any map (console_startup), so they can't
switch a mission's BSP or move the player; these can. The campaign's slices
start this way (the log, the project log, "Two discs: campaign and multiplayer"):

	switch_bsp 1
	object_teleport (player0) player0_ledge_wait
	ai_place shaftA_mind

A line "delay FRAMES" changes the wait (for every map), and a line beginning
"[name] " runs only on the map whose scenario is named that (the last part of
its path), or with "[menu]" only on the main menu. The demo disc holds the
title screen this way, then loads a map (tools/demo.sh):

	delay 600
	[menu] map_name levels\test\bloodgulch\bloodgulch

A disc without start.txt runs nothing.

The serial port is a live console too: each line received (Flycast's
HALO_SERIAL_INPUT FIFO, dreamcast/tools/console.py) is evaluated the same
way once a game or the main menu is up, and answered "halo: console: ...".
A teleport, a BSP switch or a script woken then needs no new disc.
*/

#include <stdint.h>
#ifdef HALO_DC_DCLOAD_CONSOLE
const char *halo_dc_scene_file(const char *path); /* dc_stub.c: --dcload-console, /pc/ before /cd/ */
#define START_FILE halo_dc_scene_file("/cd/start.txt")
#else
#define START_FILE "/cd/start.txt"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the game's (game.h, game_time.c, hs.h): boolean is a byte. game_in_progress
asserts that the game clock exists, and this runs from the start (where the
main loop asks halo_interpolation_enabled): game_time_initialized first */
unsigned char game_time_initialized(void);
unsigned char game_in_progress(void);
unsigned char hs_compile_and_evaluate(const char *expression);
char *main_get_map_name(void); /* (main.h) */
unsigned char main_menu_is_active(void); /* (main.h) */

#define START_DELAY_FRAMES 90 /* (3 seconds at 30) */
/* the SCIF's receive side, read past KOS as dc_stub.c writes */
#define SCIF_SCSCR2 (*(volatile uint16_t *)0xFFE80008)
#define SCIF_SCFSR2 (*(volatile uint16_t *)0xFFE80010)
#define SCIF_SCFRDR2 (*(volatile uint8_t *)0xFFE80014)
#define SCIF_SCFDR2 (*(volatile uint16_t *)0xFFE8001C)
#define SCIF_RECEIVE_ENABLE 0x10
/* (the FIFO's receive count, and its error, full and ready bits) */
#define SCIF_RECEIVED_MASK 0x1f
#define SCIF_RECEIVE_BITS 0x93
#define START_LINE_LENGTH 200

/* whether the main menu is up (main_get_map_name is then the campaign's
default map, not ui) */
static int main_menu_up(void)
{
	return main_menu_is_active();
}

/* "menu" on the main menu, else the last part of the map's scenario path */
static const char *map_short_name(void)
{
	const char *name = main_get_map_name();
	const char *part;

	if (main_menu_up())
		return "menu";
	if (!name)
		return "";
	for (part = name; *name; name++)
		if (*name == '\\' || *name == '/')
			part = name + 1;
	return part;
}

/* the line's expression, or 0 when it is for another map */
static const char *line_for_map(const char *line)
{
	const char *end;
	size_t length;

	if (line[0] != '[')
		return line;
	end = strchr(line, ']');
	if (!end)
		return 0;
	length = (size_t)(end - line - 1);
	if (strlen(map_short_name()) != length || strncmp(map_short_name(), line + 1, length))
		return 0;
	return end[1] == ' ' ? end + 2 : end + 1;
}

/* the file's "delay FRAMES", or START_DELAY_FRAMES */
static unsigned long start_delay(void)
{
	static long delay = -1;
	char line[START_LINE_LENGTH];
	FILE *file;

	if (delay >= 0)
		return (unsigned long)delay;
	delay = START_DELAY_FRAMES;
	file = fopen(START_FILE, "r");
	if (!file)
		return (unsigned long)delay;
	while (fgets(line, sizeof(line), file))
		if (!strncmp(line, "delay ", 6))
			delay = strtol(line + 6, 0, 10);
	fclose(file);
	return (unsigned long)delay;
}

/* the console's line so far; at a newline it is evaluated (when a game is up) */
static void serial_console_poll(int game_up)
{
	static char line[START_LINE_LENGTH];
	static unsigned long length;
	static int enabled;

	/* (transmitter off: a W5500 board holds the port as SPI, dc_stub.c: the console is not there to read, and the
	receiver is not ours to switch on) */
	if (!(SCIF_SCSCR2 & 0x20))
		return;
	if (!enabled)
	{
		SCIF_SCSCR2 |= SCIF_RECEIVE_ENABLE;
		enabled = 1;
	}
	while (SCIF_SCFDR2 & SCIF_RECEIVED_MASK)
	{
		char c = (char)SCIF_SCFRDR2;

		SCIF_SCFSR2 &= (uint16_t)~SCIF_RECEIVE_BITS;
		if (c == '\r')
			continue;
		if (c != '\n')
		{
			if (length < sizeof(line) - 1)
				line[length++] = c;
			continue;
		}
		line[length] = 0;
		length = 0;
		if (!line[0])
			continue;
		if (!game_up)
			printf("halo: console: %s (no game yet)\n", line);
		else
			printf("halo: console: %s (%s)\n", line, hs_compile_and_evaluate(line) ? "done" : "refused");
	}
}

void halo_dc_start_commands_update(void)
{
	static unsigned long frames_in_game;
	static int ran;
	char line[START_LINE_LENGTH];
	const char *expression;
	FILE *file;

	serial_console_poll((game_time_initialized() && game_in_progress()) || main_menu_up());
	if (!(game_time_initialized() && game_in_progress()) && !main_menu_up())
	{
		frames_in_game = 0;
		ran = 0;
		return;
	}
	if (ran || ++frames_in_game < start_delay())
		return;
	ran = 1;
	file = fopen(START_FILE, "r");
	if (!file)
		return;
	while (fgets(line, sizeof(line), file))
	{
		line[strcspn(line, "\r\n")] = 0;
		if (!line[0] || line[0] == '#' || !strncmp(line, "delay ", 6))
			continue;
		expression = line_for_map(line);
		if (!expression)
			printf("halo: start: %s (not on %s)\n", line, map_short_name());
		else
			printf("halo: start: %s (%s)\n", expression, hs_compile_and_evaluate(expression) ? "done" : "refused");
	}
	fclose(file);
}
