/*
DC_XBOX_PLATFORM.C

The window and display side of OpenCE's platform layer (sdl_platform.h) as
the Dreamcast has it while the game runs with OpenCE's Direct3D in its null
mode: a 640x480 screen and no window, so Direct3D keeps its resources and
draws nothing. The few SDL utilities the Direct3D units call are here too,
on newlib; nothing of SDL is linked.
*/

#include "platform.h"
#include "sdl_platform.h"

#include "dc_posix.h"
#include "dc_bench.h" /* port: (DC_AB, build.py --interpolation-ab) */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>

void arch_exit(void) __attribute__((noreturn)); /* KOS */

#define DC_SCREEN_WIDTH 640
#define DC_SCREEN_HEIGHT 480

/* ---------- the display */

BOOL platform_video_initialize(unsigned long width, unsigned long height)
{
	/* no window: OpenCE's Direct3D runs without one (d3d8_gl.c) */
	(void)width;
	(void)height;
	return FALSE;
}

BOOL platform_screen_mode(long *width, long *height)
{
	*width = DC_SCREEN_WIDTH;
	*height = DC_SCREEN_HEIGHT;
	return TRUE;
}

void platform_video_drawable_size(int *width, int *height)
{
	*width = DC_SCREEN_WIDTH;
	*height = DC_SCREEN_HEIGHT;
}

void platform_video_window_size(int *width, int *height)
{
	*width = DC_SCREEN_WIDTH;
	*height = DC_SCREEN_HEIGHT;
}

void platform_video_swap(void)
{
}

void platform_pump_events(void)
{
}

/* ---------- the menus' pointer: the Dreamcast's menus are driven by the
controller */

void platform_menus_set_active(BOOL active)
{
	(void)active;
}

void platform_ui_pointer_set_active(BOOL active)
{
	(void)active;
}

BOOL platform_ui_pointer_read(struct platform_ui_pointer *pointer)
{
	(void)pointer;
	return FALSE;
}

BOOL platform_scoreboard_pointer(BOOL offered, struct platform_ui_pointer *pointer)
{
	(void)offered;
	(void)pointer;
	return FALSE;
}

BOOL platform_screenshot_take_request(void)
{
	return FALSE;
}

/* ---------- SDL utilities */

static char sdl_error[256];

bool SDL_SetError(const char *format, ...)
{
	va_list arguments;

	va_start(arguments, format);
	vsnprintf(sdl_error, sizeof(sdl_error), format, arguments);
	va_end(arguments);
	return false;
}

const char *SDL_GetError(void)
{
	return sdl_error;
}

bool SDL_CreateDirectory(const char *path)
{
	if (halo_dc_make_directory(path))
		return true;
	return SDL_SetError("cannot create %s", path);
}

bool SDL_GetPathInfo(const char *path, SDL_PathInfo *info)
{
	int directory;
	unsigned long long size;
	long long modified;

	if (!halo_dc_path_info(path, &directory, &size, &modified))
		return SDL_SetError("no %s", path);
	if (info)
	{
		memset(info, 0, sizeof(*info));
		info->type = directory ? SDL_PATHTYPE_DIRECTORY : SDL_PATHTYPE_FILE;
		info->size = size;
		info->modify_time = (SDL_Time)modified * 1000000000LL;
	}
	return true;
}

/* screenshots: none on the Dreamcast */
SDL_Surface *SDL_CreateSurface(int width, int height, SDL_PixelFormat format)
{
	(void)width;
	(void)height;
	(void)format;
	SDL_SetError("no screenshots on the Dreamcast");
	return NULL;
}

void SDL_DestroySurface(SDL_Surface *surface)
{
	(void)surface;
}

bool SDL_SavePNG(SDL_Surface *surface, const char *file)
{
	(void)surface;
	(void)file;
	return SDL_SetError("no screenshots on the Dreamcast");
}

bool SDL_GetCurrentTime(SDL_Time *ticks)
{
	struct timespec now;

	if (clock_gettime(CLOCK_REALTIME, &now) != 0)
		return SDL_SetError("no clock");
	*ticks = (SDL_Time)now.tv_sec * 1000000000LL + now.tv_nsec;
	return true;
}

bool SDL_TimeToDateTime(SDL_Time ticks, SDL_DateTime *date, bool local_time)
{
	time_t seconds = (time_t)(ticks / 1000000000LL);
	struct tm parts;

	(void)local_time;
	if (!gmtime_r(&seconds, &parts))
		return SDL_SetError("no date");
	date->year = parts.tm_year + 1900;
	date->month = parts.tm_mon + 1;
	date->day = parts.tm_mday;
	date->hour = parts.tm_hour;
	date->minute = parts.tm_min;
	date->second = parts.tm_sec;
	date->nanosecond = (int)(ticks % 1000000000LL);
	date->day_of_week = parts.tm_wday;
	date->utc_offset = 0;
	return true;
}

/* ---------- what the PC builds have and the Dreamcast does not: a mouse,
touch, a keyboard's bindings, a clipboard, display modes, audio devices.
Each answers "none". */

void halo_dc_memory_check_guards(void); /* dc_xbox_memory.c */
#define GUARD_CHECK_FRAMES 64
void halo_dc_heap_watch(void) __attribute__((weak)); /* dc_malloc_trace.c, --trace-malloc */
void halo_dc_start_commands_update(void); /* dc_start_commands.c */

int halo_interpolation_enabled(void)
{
	/* (asked for every frame: the heap blocks' guards are checked here too,
	every GUARD_CHECK_FRAMES: a check of every block's guard took about 2% of
	bloodgulch's frame) */
	static unsigned long frames;

	if (!(frames++ % GUARD_CHECK_FRAMES))
		halo_dc_memory_check_guards();
	if (halo_dc_heap_watch)
		halo_dc_heap_watch();
	/* (and a map's start-up commands, start.txt, once it is under way) */
	halo_dc_start_commands_update();
	/* render_interpolation.c draws between ticks at the display's rate; the
	Dreamcast draws at the game's 30 ticks a second, unless build.py
	--interpolation (port: phase N15) */
#if defined(HALO_DC_INTERPOLATION_AB)
	return DC_AB(DC_AB_INTERPOLATION) != 0; /* (its window of the A/B disc) */
#elif defined(HALO_DC_INTERPOLATION)
	return 1;
#else
	return 0;
#endif
}

int halo_linux_touch_aiming(short gamepad_index)
{
	(void)gamepad_index;
	return 0;
}

int halo_linux_touch_look(short gamepad_index, float *yaw, float *pitch, float *gyro_yaw, float *gyro_pitch)
{
	(void)gamepad_index;
	(void)yaw;
	(void)pitch;
	(void)gyro_yaw;
	(void)gyro_pitch;
	return 0;
}

int halo_linux_touch_move(short controller_index, float *forward, float *strafe)
{
	(void)controller_index;
	(void)forward;
	(void)strafe;
	return 0;
}

void halo_input_name(int input, char *name, size_t size)
{
	snprintf(name, size, "%d", input);
}

void platform_binding_capture_begin(void)
{
}

int platform_binding_capture_poll(int *input)
{
	(void)input;
	return 0;
}

int platform_clipboard_get(char *text, int size)
{
	if (size > 0)
		text[0] = '\0';
	return 0;
}

void platform_clipboard_set(char const *text)
{
	(void)text;
}

void platform_text_field(int typing, int password)
{
	(void)typing;
	(void)password;
}

void platform_text_typing(int typing)
{
	(void)typing;
}

void test_input_hold_action(int hold)
{
	(void)hold;
}

int platform_display_resolutions(long *widths, long *heights, int maximum)
{
	if (maximum < 1)
		return 0;
	widths[0] = DC_SCREEN_WIDTH;
	heights[0] = DC_SCREEN_HEIGHT;
	return 1;
}

int platform_window_sizes(long *widths, long *heights, int maximum)
{
	return platform_display_resolutions(widths, heights, maximum);
}

void platform_display_apply(void)
{
}

void platform_scoreboard_scroll(int open, long *notches, long *pages)
{
	(void)open;
	*notches = 0;
	*pages = 0;
}

int platform_audio_devices(int recording, char (*names)[PLATFORM_AUDIO_DEVICE_NAME_SIZE], int maximum)
{
	(void)recording;
	(void)names;
	(void)maximum;
	return 0;
}

BOOL platform_offer_game_data(const char *destination)
{
	/* the game's data is on the disc, converted for the Dreamcast */
	platform_log("no game data in %s", destination);
	return FALSE;
}

void platform_show_message(char const *title, char const *message)
{
	platform_log("%s: %s", title, message);
}

void platform_request_quit(void)
{
	platform_log("quit requested");
	arch_exit();
}

/* ---------- sound: no SDL audio, so OpenCE's DirectSound (dsound_sdl.c)
mixes on its silent clock and plays nothing, until the AICA's driver */

BOOL platform_sdl_initialize(void)
{
	return FALSE;
}

SDL_AudioDeviceID platform_audio_device(int recording, const char *name)
{
	(void)recording;
	(void)name;
	return 0;
}

/* voice chat's voices, which the mix adds: none (no network voice) */
void voice_audio_mix(float *output, unsigned long frames)
{
	(void)output;
	(void)frames;
}

/* MSVC's _ReadWriteBarrier intrinsic, which scenario.c declares and calls: a
compiler barrier (as OpenCE's web build has it, port/web/src/web_stubs.c) */
void _ReadWriteBarrier(void)
{
	__asm__ __volatile__("" ::: "memory");
}
