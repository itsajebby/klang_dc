/*
HUD_DRAW.H

Narrow cross-translation-unit interface owned by HUD_DRAW.C.
*/

#ifndef __HUD_DRAW_H
#define __HUD_DRAW_H
#pragma once

/* port: force-included before its units' own includes (an overlaid header) */
#include "cseries.h"
#include "math/integer_math.h"
#include "math/real_math.h"

/* ---------- constants */

enum
{
	/* port: Dreamcast, 4 (Xbox: 0x80). Each guarded HUD function fills its
	sentinel and checks it on the way out, many times a frame: 512 bytes
	each took about 2% of bloodgulch's frame */
	STACK_BUFFER_LENGTH = 4,
	STACK_BUFFER_FILL = 0x62626262,
};

enum hud_draw_flags
{
	_hud_draw_flashing_bit = 0,
	_hud_draw_disabled_bit,
	_hud_draw_in_multiplayer_bit,

	NUMBER_OF_HUD_DRAW_FLAGS
};

/* ---------- macros */

/* The stack sentinel: a guarded function starts with
	long return_eip = get_return_eip();
	long stack_buffer[STACK_BUFFER_LENGTH];
	csmemset(stack_buffer, 0x62, sizeof(stack_buffer));
and ends with this check of both its return address and its fill pattern. */
#define match_assert_stack_frame(file, line) \
{ \
	short corrupt_index = check_stack_buffer(stack_buffer); \
	match_vassert(file, line, return_eip==get_return_eip(), "corrupt return address!"); \
	match_vassert(file, line, corrupt_index==NONE, csprintf(temporary, "corrupt stack at %d!", corrupt_index)); \
}

/* port: a bitmap the native HUD draws from its atlas (on unless build.py --no-native-hud,
dreamcast/src/dc_native_hud.c) needs no texture of its own: the HUD's
residency checks ask the atlas first */
#ifdef HALO_DC_NATIVE_HUD
struct bitmap_data;
unsigned char dc_native_hud_has(struct bitmap_data const *bitmap);
#define hud_bitmap_resident(bitmap) \
	(dc_native_hud_has(bitmap) || _texture_cache_bitmap_get_hardware_format((struct bitmap_data *)(bitmap), FALSE, TRUE))
/* port: a panel's quads kept while its inputs are the same (phase N6's 3c,
build.py --hud-panels; dreamcast/src/dc_native_hud.c): TRUE from begin, its
kept quads are drawn and its draws are skipped or make nothing
(dc_native_hud_suppressed, at each primitive's top) until end */
unsigned char dc_native_hud_panel_begin(void const *panel, unsigned long key);
void dc_native_hud_panel_end(void);
unsigned char dc_native_hud_suppressed(void);
unsigned long dc_native_hud_hash(unsigned long key, void const *data, unsigned long size);
#ifdef HALO_DC_HUD_RETAINED_WIDE_ANY
/* port: a region of the HUD kept whole while a snapshot of the raw inputs its code reads is the same (phase NH-W,
build.py --hud-retained-wide; dreamcast/src/dc_native_hud.c). wide_begin TRUE: the kept runs are drawn by wide_draw
(0 and 1, the sensor's contacts between them where wide_sensor says) and the code is skipped; FALSE: the code runs and
wide_end keeps what it made when it left its state (the snapshot's first STATE_WORDS words, given again) as found. A
read of the game's time (a flash, an animation) is counted, and the capture is not kept */
extern unsigned long dc_native_hud_time_reads;
#define HUD_TIME_READ() (dc_native_hud_time_reads++)
unsigned char dc_native_hud_wide_enabled(unsigned region);
unsigned char dc_native_hud_wide_begin(unsigned region, unsigned long const *snap, unsigned words, unsigned state_words);
void dc_native_hud_wide_draw(unsigned part);
unsigned char dc_native_hud_wide_sensor(short *x, short *y);
void dc_native_hud_wide_split(short x, short y);
void dc_native_hud_wide_resume(void);
void dc_native_hud_wide_end(unsigned long const *after);
enum { HUD_WIDE_WEAPON = 0, HUD_WIDE_UNIT = 1 };
#else
#define HUD_TIME_READ() ((void)0)
#endif
#else
#define HUD_TIME_READ() ((void)0)
#define hud_bitmap_resident(bitmap) \
	_texture_cache_bitmap_get_hardware_format((struct bitmap_data *)(bitmap), FALSE, TRUE)
#endif

/* ---------- structures */

struct bitmap_data;
struct hud_absolute_placement_definition;
struct hud_color_definition;
struct hud_placement_definition;
struct meter_hud_element_definition;
struct number_hud_element_definition;
struct tag_block;
struct static_hud_element_definition;
struct weapon_hud_overlay_definition;

/* ---------- prototypes/HUD_DRAW.C */

long get_return_eip(
	void);
real hud_globals_get_scale(
	boolean in_multiplayer);
void hud_retrieve_bitmap_and_bounding_rect(
	long bitmap_group_index,
	short sequence_index,
	short frame_index,
	struct bitmap_data const **bitmap,
	real_rectangle2d const **clip);
long fast_ftol_C(
	real x);
pixel32 real_alpha_intensity_to_pixel32(
	real alpha,
	real intensity);
void hud_calculate_point(
	short local_player_index,
	struct hud_absolute_placement_definition const *absolute_placement,
	struct hud_placement_definition const *placement,
	struct bitmap_data const *bitmap_data,
	boolean in_multiplayer,
	real override_scale,
	point2d *result);
boolean hud_multitexture_overlays_follow_zoom(
	struct tag_block const *multitexture_overlays);
boolean hud_number_shows_only_when_zoomed(
	struct number_hud_element_definition const *number);
void hud_zoomed_layout_begin(
	rectangle2d *saved_window_bounds);
void hud_zoomed_layout_end(
	rectangle2d const *saved_window_bounds);
long get_flash_duration(
	struct hud_color_definition const *hud_color);
pixel32 get_flash_color(
	struct hud_color_definition const *hud_color,
	long reference_value);
void hud_draw_weapon_overlays(
	short local_player_index,
	struct hud_absolute_placement_definition const *absolute_placement,
	struct weapon_hud_overlay_definition const *overlays,
	long type_flags,
	long reference_time,
	short draw_flags,
	boolean in_multiplayer);
void hud_draw_bitmap(
	struct bitmap_data const *bitmap,
	struct hud_absolute_placement_definition const *absolute_placement,
	struct hud_placement_definition const *placement,
	real_rectangle2d const *clip,
	real scale,
	real theta,
	pixel32 color,
	boolean in_multiplayer,
	boolean is_interface_bitmap,
	boolean is_crosshair_bitmap);
void hud_draw_meter(
	short local_player_index,
	struct hud_absolute_placement_definition const *placement,
	struct meter_hud_element_definition const *meter,
	byte min_value,
	byte max_value,
	short draw_flags,
	real reference_time,
	real reference_value);
void hud_draw_static_element(
	short local_player_index,
	struct hud_absolute_placement_definition const *placement,
	struct static_hud_element_definition const *static_element,
	short draw_flags,
	long flash_reference_time);
void hud_draw_bitmap_direct(
	struct bitmap_data const *bitmap,
	short placement,
	point2d const *point,
	real_rectangle2d const *clip,
	real scale,
	real theta,
	pixel32 color,
	boolean is_interface_bitmap);
void hud_draw_numbers(
	short local_player_index,
	struct hud_absolute_placement_definition const *absolute_placement,
	struct number_hud_element_definition const *numbers,
	short value,
	short decimal_value,
	short draw_flags,
	long flash_reference_time,
	real override_scale);

/* ---------- public code */

__inline short check_stack_buffer(
	long *buffer)
{
	short index;

	for (index = STACK_BUFFER_LENGTH-1; index>=0; index--)
	{
		if (buffer[index]!=STACK_BUFFER_FILL)
			return index;
	}

	return NONE;
}

#endif /* __HUD_DRAW_H */
