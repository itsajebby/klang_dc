/*
DC_HUD_CENSUS.C

PROBE (phase N6 part A, build.py --hud-census): where the HUD line's time
goes, function by function, and how often each thing the HUD draws changes.

The linker's --wrap puts a timer around each function of HUD_WRAPPED (a call
from another unit reaches __wrap_NAME, which times __real_NAME); they nest
(hud_draw_screen holds hud_render_unit_interface, which holds hud_draw_meter,
which holds the quads), so they don't add up. The draw primitives
(hud_draw_meter, hud_draw_numbers, hud_draw_static_element, hud_draw_bitmap,
hud_draw_bitmap_direct, the text) also hash what they are asked to draw,
keyed by their call site and its order in the view: a site "changed" in a
frame when its hash differs from the frame before's in the same view.
dc_bench.c prints it all with each bench line:

	hudc: frames=N views=V ms ...           (a frame's ms by function)
	hudc: quads=Q vertices=V strings=S chars=C   (a frame's, all views)
	hudc: site KIND ADDR calls=C changed=F    (per frame; F of N frames)

The sites' addresses are named with sh-elf-addr2line on the build's ELF.
*/

#include <kos.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#include "dc_bench.h"

#ifdef HALO_DC_HUD_CENSUS

typedef float real;
typedef unsigned char byte;
typedef unsigned char boolean;
typedef unsigned long pixel32;
typedef struct { short x, y; } point2d;
typedef struct { short y0, x0, y1, x1; } rectangle2d;

enum
{
	T_INTERFACE_DRAW_SCREEN,
	T_HUD_DRAW_SCREEN,
	T_MOTION_SENSOR_TICK,
	T_WEAPON_INTERFACE,
	T_UNIT_INTERFACE,
	T_MOTION_SENSOR_DRAW,
	T_NAV_POINTS,
	T_DAMAGE_INDICATORS,
	T_MESSAGING,
	T_UNIT_SOUNDS,
	T_HUD_TIMER,
	T_POST_RASTERIZE,
	T_POST_RASTERIZE_OBJECTS,
	T_SCREEN_EFFECT,
	T_SCREEN_FLASH,
	T_UI_WIDGETS,
	T_OVERLAYS,
	T_PROGRESS_BAR,
	T_METER,
	T_NUMBERS,
	T_STATIC,
	T_BITMAP,
	T_BITMAP_DIRECT,
	T_STRING,
	T_UNICODE_STRING,
	T_ICON_STRING,
	T_QUAD,
	T_COUNT
};

static const char *const timer_names[T_COUNT] =
{
	"interface_draw_screen", "hud_draw_screen", "motion_sensor_tick", "hud_render_weapon_interface",
	"hud_render_unit_interface", "motion_sensor_draw_screen", "hud_render_nav_points",
	"hud_render_damage_indicators", "hud_messaging_update", "hud_play_unit_sounds", "hud_render_timer",
	"game_engine_post_rasterize", "game_engine_post_rasterize_objects", "rasterizer_screen_effect",
	"rasterizer_screen_flash", "render_ui_widgets", "interface_draw_fullscreen_overlays",
	"progress_bar_eachframe", "hud_draw_meter", "hud_draw_numbers", "hud_draw_static_element",
	"hud_draw_bitmap", "hud_draw_bitmap_direct", "rasterizer_draw_string", "rasterizer_draw_unicode_string",
	"draw_string_and_hack_in_icons", "screen_quad",
};

static unsigned long long timer_totals[T_COUNT];
static unsigned long call_totals[T_COUNT];

/* the frame and the view: a view is an interface_draw_screen call since the
frame's last progress_bar_eachframe (render_frame's end) */
#define MAX_VIEWS 4
static unsigned long census_frames;
static int census_view;
static unsigned long quads, quad_vertices, strings, characters;

/* a call site: the caller's return address and its order in the view */
#define MAX_SITES 96
#define MAX_ORDER 8
struct site
{
	unsigned long address;
	int kind;
	unsigned long calls;
	unsigned long changed;
	unsigned long hash[MAX_VIEWS][MAX_ORDER];
	unsigned long seen[MAX_VIEWS][MAX_ORDER]; /* the frame it was last hashed in, plus 1 */
	unsigned short order[MAX_VIEWS];          /* this frame's calls in the view */
	unsigned long order_frame[MAX_VIEWS];
	unsigned long changed_frame;
};
static struct site sites[MAX_SITES];
static int site_count;

static unsigned long fnv(unsigned long hash, const void *data, unsigned long size)
{
	const unsigned char *bytes = data;

	while (size--)
		hash = (hash ^ *bytes++) * 16777619u;
	return hash;
}

static void site_record(unsigned long address, int kind, unsigned long hash)
{
	struct site *site = NULL;
	int index, view = census_view < MAX_VIEWS ? census_view : MAX_VIEWS - 1, order;

	for (index = 0; index < site_count; index++)
	{
		if (sites[index].address == address && sites[index].kind == kind)
		{
			site = &sites[index];
			break;
		}
	}
	if (!site)
	{
		if (site_count == MAX_SITES)
			return;
		site = &sites[site_count++];
		memset(site, 0, sizeof(*site));
		site->address = address;
		site->kind = kind;
	}
	if (site->order_frame[view] != census_frames + 1)
	{
		site->order_frame[view] = census_frames + 1;
		site->order[view] = 0;
	}
	order = site->order[view]++;
	if (order >= MAX_ORDER)
		order = MAX_ORDER - 1;
	site->calls++;
	/* changed: hashed in the frame before, in this view, to something else
	(a site that appears or disappears counts as changed too) */
	if (site->seen[view][order] != census_frames && site->seen[view][order] != 0 &&
		site->seen[view][order] != census_frames + 1)
	{
		if (site->changed_frame != census_frames + 1)
		{
			site->changed_frame = census_frames + 1;
			site->changed++;
		}
	}
	else if (site->seen[view][order] == census_frames && site->hash[view][order] != hash)
	{
		if (site->changed_frame != census_frames + 1)
		{
			site->changed_frame = census_frames + 1;
			site->changed++;
		}
	}
	site->hash[view][order] = hash;
	site->seen[view][order] = census_frames + 1;
}

#define CALLER() ((unsigned long)__builtin_return_address(0))
#define TIME_BEGIN(t) unsigned long long start_##t = dc_bench_now(); call_totals[t]++
#define TIME_END(t) timer_totals[t] += dc_bench_now() - start_##t

#define WRAP_VOID0(name, t) \
	void __real_##name(void); \
	void __wrap_##name(void) { TIME_BEGIN(t); __real_##name(); TIME_END(t); }
#define WRAP_VOID_SHORT(name, t) \
	void __real_##name(short a); \
	void __wrap_##name(short a) { TIME_BEGIN(t); __real_##name(a); TIME_END(t); }
#define WRAP_VOID_PTR(name, t) \
	void __real_##name(void *a); \
	void __wrap_##name(void *a) { TIME_BEGIN(t); __real_##name(a); TIME_END(t); }

void __real_interface_draw_screen(void);
void __wrap_interface_draw_screen(void)
{
	TIME_BEGIN(T_INTERFACE_DRAW_SCREEN);
	__real_interface_draw_screen();
	TIME_END(T_INTERFACE_DRAW_SCREEN);
	census_view++;
}

void __real_progress_bar_eachframe(void);
void __wrap_progress_bar_eachframe(void)
{
	TIME_BEGIN(T_PROGRESS_BAR);
	__real_progress_bar_eachframe();
	TIME_END(T_PROGRESS_BAR);
	/* render_frame's end: the next frame */
	census_frames++;
	census_view = 0;
}

WRAP_VOID0(hud_draw_screen, T_HUD_DRAW_SCREEN)
WRAP_VOID0(motion_sensor_tick, T_MOTION_SENSOR_TICK)
WRAP_VOID_PTR(hud_render_weapon_interface, T_WEAPON_INTERFACE)
WRAP_VOID_PTR(hud_render_unit_interface, T_UNIT_INTERFACE)
WRAP_VOID_SHORT(hud_render_nav_points, T_NAV_POINTS)
WRAP_VOID_SHORT(hud_render_damage_indicators, T_DAMAGE_INDICATORS)
WRAP_VOID_SHORT(hud_messaging_update, T_MESSAGING)
WRAP_VOID0(hud_render_timer, T_HUD_TIMER)
WRAP_VOID0(game_engine_post_rasterize, T_POST_RASTERIZE)
WRAP_VOID0(game_engine_post_rasterize_objects, T_POST_RASTERIZE_OBJECTS)
WRAP_VOID_PTR(rasterizer_screen_effect, T_SCREEN_EFFECT)
WRAP_VOID0(rasterizer_screen_flash, T_SCREEN_FLASH)
WRAP_VOID0(interface_draw_fullscreen_overlays, T_OVERLAYS)

void __real_hud_play_unit_sounds(const void *player, boolean show_hud);
void __wrap_hud_play_unit_sounds(const void *player, boolean show_hud)
{
	TIME_BEGIN(T_UNIT_SOUNDS);
	__real_hud_play_unit_sounds(player, show_hud);
	TIME_END(T_UNIT_SOUNDS);
}

void __real_render_ui_widgets(short local_player_index, const rectangle2d *bounds);
void __wrap_render_ui_widgets(short local_player_index, const rectangle2d *bounds)
{
	TIME_BEGIN(T_UI_WIDGETS);
	__real_render_ui_widgets(local_player_index, bounds);
	TIME_END(T_UI_WIDGETS);
}

void __real_motion_sensor_draw_screen(short local_player_index, boolean in_multiplayer, const point2d *point);
void __wrap_motion_sensor_draw_screen(short local_player_index, boolean in_multiplayer, const point2d *point)
{
	TIME_BEGIN(T_MOTION_SENSOR_DRAW);
	__real_motion_sensor_draw_screen(local_player_index, in_multiplayer, point);
	TIME_END(T_MOTION_SENSOR_DRAW);
}

/* the primitives: timed, and what they draw hashed by call site */

void __real_hud_draw_meter(short local_player_index, const void *absolute_placement, const void *meter,
	byte min_value, byte max_value, short draw_flags, real reference_time, real reference_value);
void __wrap_hud_draw_meter(short local_player_index, const void *absolute_placement, const void *meter,
	byte min_value, byte max_value, short draw_flags, real reference_time, real reference_value)
{
	unsigned long hash = 2166136261u;

	hash = fnv(hash, &meter, sizeof(meter));
	hash = fnv(hash, &min_value, 1);
	hash = fnv(hash, &max_value, 1);
	hash = fnv(hash, &draw_flags, sizeof(draw_flags));
	site_record(CALLER(), T_METER, hash);
	{
		TIME_BEGIN(T_METER);
		__real_hud_draw_meter(local_player_index, absolute_placement, meter, min_value, max_value, draw_flags,
			reference_time, reference_value);
		TIME_END(T_METER);
	}
}

void __real_hud_draw_numbers(short local_player_index, const void *absolute_placement, const void *numbers,
	short value, short decimal_value, short draw_flags, long flash_reference_time, real override_scale);
void __wrap_hud_draw_numbers(short local_player_index, const void *absolute_placement, const void *numbers,
	short value, short decimal_value, short draw_flags, long flash_reference_time, real override_scale)
{
	unsigned long hash = 2166136261u;

	hash = fnv(hash, &numbers, sizeof(numbers));
	hash = fnv(hash, &value, sizeof(value));
	hash = fnv(hash, &decimal_value, sizeof(decimal_value));
	hash = fnv(hash, &draw_flags, sizeof(draw_flags));
	site_record(CALLER(), T_NUMBERS, hash);
	{
		TIME_BEGIN(T_NUMBERS);
		__real_hud_draw_numbers(local_player_index, absolute_placement, numbers, value, decimal_value, draw_flags,
			flash_reference_time, override_scale);
		TIME_END(T_NUMBERS);
	}
}

void __real_hud_draw_static_element(short local_player_index, const void *absolute_placement,
	const void *static_element, short draw_flags, long flash_reference_time);
void __wrap_hud_draw_static_element(short local_player_index, const void *absolute_placement,
	const void *static_element, short draw_flags, long flash_reference_time)
{
	unsigned long hash = 2166136261u;
	int flashing = flash_reference_time != -1;

	hash = fnv(hash, &static_element, sizeof(static_element));
	hash = fnv(hash, &draw_flags, sizeof(draw_flags));
	hash = fnv(hash, &flashing, sizeof(flashing));
	site_record(CALLER(), T_STATIC, hash);
	{
		TIME_BEGIN(T_STATIC);
		__real_hud_draw_static_element(local_player_index, absolute_placement, static_element, draw_flags,
			flash_reference_time);
		TIME_END(T_STATIC);
	}
}

void __real_hud_draw_bitmap(const void *bitmap, const void *absolute_placement, const void *placement,
	const void *clip, real scale, real theta, pixel32 color, boolean in_multiplayer, boolean is_interface_bitmap,
	boolean is_crosshair_bitmap);
void __wrap_hud_draw_bitmap(const void *bitmap, const void *absolute_placement, const void *placement,
	const void *clip, real scale, real theta, pixel32 color, boolean in_multiplayer, boolean is_interface_bitmap,
	boolean is_crosshair_bitmap)
{
	unsigned long hash = 2166136261u;

	hash = fnv(hash, &bitmap, sizeof(bitmap));
	hash = fnv(hash, &scale, sizeof(scale));
	hash = fnv(hash, &theta, sizeof(theta));
	hash = fnv(hash, &color, sizeof(color));
	if (clip)
		hash = fnv(hash, clip, 16);
	site_record(CALLER(), T_BITMAP, hash);
	{
		TIME_BEGIN(T_BITMAP);
		__real_hud_draw_bitmap(bitmap, absolute_placement, placement, clip, scale, theta, color, in_multiplayer,
			is_interface_bitmap, is_crosshair_bitmap);
		TIME_END(T_BITMAP);
	}
}

void __real_hud_draw_bitmap_direct(const void *bitmap, short placement, const point2d *point, const void *clip,
	real scale, real theta, pixel32 color, boolean is_interface_bitmap);
void __wrap_hud_draw_bitmap_direct(const void *bitmap, short placement, const point2d *point, const void *clip,
	real scale, real theta, pixel32 color, boolean is_interface_bitmap)
{
	unsigned long hash = 2166136261u;

	hash = fnv(hash, &bitmap, sizeof(bitmap));
	hash = fnv(hash, point, sizeof(*point));
	hash = fnv(hash, &scale, sizeof(scale));
	hash = fnv(hash, &theta, sizeof(theta));
	hash = fnv(hash, &color, sizeof(color));
	site_record(CALLER(), T_BITMAP_DIRECT, hash);
	{
		TIME_BEGIN(T_BITMAP_DIRECT);
		__real_hud_draw_bitmap_direct(bitmap, placement, point, clip, scale, theta, color, is_interface_bitmap);
		TIME_END(T_BITMAP_DIRECT);
	}
}

void __real_rasterizer_draw_string(const rectangle2d *bounds, const rectangle2d *clip, point2d *cursor,
	short height_adjust, const char *string);
void __wrap_rasterizer_draw_string(const rectangle2d *bounds, const rectangle2d *clip, point2d *cursor,
	short height_adjust, const char *string)
{
	unsigned long hash = 2166136261u, length = string ? strlen(string) : 0;

	hash = fnv(hash, string, length);
	if (bounds)
		hash = fnv(hash, bounds, sizeof(*bounds));
	site_record(CALLER(), T_STRING, hash);
	strings++;
	characters += length;
	{
		TIME_BEGIN(T_STRING);
		__real_rasterizer_draw_string(bounds, clip, cursor, height_adjust, string);
		TIME_END(T_STRING);
	}
}

void __real_rasterizer_draw_unicode_string(const rectangle2d *bounds, const rectangle2d *clip, point2d *cursor,
	short height_adjust, const wchar_t *string);
void __wrap_rasterizer_draw_unicode_string(const rectangle2d *bounds, const rectangle2d *clip, point2d *cursor,
	short height_adjust, const wchar_t *string)
{
	unsigned long hash = 2166136261u, length = 0;

	if (string)
		while (string[length])
			length++;
	hash = fnv(hash, string, length * sizeof(*string));
	if (bounds)
		hash = fnv(hash, bounds, sizeof(*bounds));
	site_record(CALLER(), T_UNICODE_STRING, hash);
	strings++;
	characters += length;
	{
		TIME_BEGIN(T_UNICODE_STRING);
		__real_rasterizer_draw_unicode_string(bounds, clip, cursor, height_adjust, string);
		TIME_END(T_UNICODE_STRING);
	}
}

void __real_draw_string_and_hack_in_icons(rectangle2d *bounds, rectangle2d *clip, point2d *cursor,
	short height_adjust, const wchar_t *string, boolean ignore_icon_color);
void __wrap_draw_string_and_hack_in_icons(rectangle2d *bounds, rectangle2d *clip, point2d *cursor,
	short height_adjust, const wchar_t *string, boolean ignore_icon_color)
{
	unsigned long hash = 2166136261u, length = 0;

	if (string)
		while (string[length])
			length++;
	hash = fnv(hash, string, length * sizeof(*string));
	if (bounds)
		hash = fnv(hash, bounds, sizeof(*bounds));
	site_record(CALLER(), T_ICON_STRING, hash);
	{
		TIME_BEGIN(T_ICON_STRING);
		__real_draw_string_and_hack_in_icons(bounds, clip, cursor, height_adjust, string, ignore_icon_color);
		TIME_END(T_ICON_STRING);
	}
}

void __real__rasterizer_psuedo_dynamic_screen_quad_draw(void *parameters, void *vertices);
void __wrap__rasterizer_psuedo_dynamic_screen_quad_draw(void *parameters, void *vertices)
{
	quads++;
	quad_vertices += 4;
	{
		TIME_BEGIN(T_QUAD);
		__real__rasterizer_psuedo_dynamic_screen_quad_draw(parameters, vertices);
		TIME_END(T_QUAD);
	}
}

/* the linker's --wrap list (build.py --hud-census) */
const char *const halo_dc_hud_census_wrapped[] =
{
	"interface_draw_screen", "progress_bar_eachframe", "hud_draw_screen", "motion_sensor_tick",
	"hud_render_weapon_interface", "hud_render_unit_interface", "hud_render_nav_points",
	"hud_render_damage_indicators", "hud_messaging_update", "hud_render_timer", "game_engine_post_rasterize",
	"game_engine_post_rasterize_objects", "rasterizer_screen_effect", "rasterizer_screen_flash",
	"interface_draw_fullscreen_overlays", "hud_play_unit_sounds", "render_ui_widgets",
	"motion_sensor_draw_screen", "hud_draw_meter", "hud_draw_numbers", "hud_draw_static_element",
	"hud_draw_bitmap", "hud_draw_bitmap_direct", "rasterizer_draw_string", "rasterizer_draw_unicode_string",
	"draw_string_and_hack_in_icons", "_rasterizer_psuedo_dynamic_screen_quad_draw", NULL
};

static unsigned long report_frames_start;

/* dc_bench.c, with each bench line: the interval's census, a frame's */
void halo_dc_hud_census_report(void)
{
	unsigned long frames = census_frames - report_frames_start;
	char line[1024];
	int length, index;

	if (!frames)
		return;
	length = snprintf(line, sizeof(line), "hudc: frames=%lu ms", frames);
	for (index = 0; index < T_COUNT; index++)
	{
		length += snprintf(line + length, sizeof(line) - length, " %s=%.3f/%.1f", timer_names[index],
			(double)timer_totals[index] / 1000.0 / (double)frames, (double)call_totals[index] / (double)frames);
		timer_totals[index] = 0;
		call_totals[index] = 0;
	}
	printf("%s\n", line);
	printf("hudc: quads=%.1f vertices=%.1f strings=%.1f chars=%.1f\n", (double)quads / frames,
		(double)quad_vertices / frames, (double)strings / frames, (double)characters / frames);
	quads = quad_vertices = strings = characters = 0;
	for (index = 0; index < site_count; index++)
	{
		printf("hudc: site %s %08lx calls=%.2f changed=%lu/%lu\n", timer_names[sites[index].kind],
			sites[index].address, (double)sites[index].calls / frames, sites[index].changed, frames);
		sites[index].calls = 0;
		sites[index].changed = 0;
	}
	report_frames_start = census_frames;
}

#else

void halo_dc_hud_census_report(void) { }

#endif
