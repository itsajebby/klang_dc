/*
DC_VMU_SCREEN.H

dreamcast/src/dc_vmu_screen.c: the 48x32 screens of the VMUs, found by their Maple function (LCD), a small pixel
canvas to draw on and the one place a screen is written (shared by the dev profiler, dc_vmu_profiler.c, and the
match scores, dc_vmu_scores.c). Built only with build.py --vmu-profiler or --vmu-scores.
*/

#ifndef __HALO_DC_VMU_SCREEN_H
#define __HALO_DC_VMU_SCREEN_H

#include <dc/maple.h>
#include <dc/vmu_fb.h>

#define HALO_DC_VMU_SCREEN_MAX 8 /* (four ports, a unit each at most; room for a hub's) */

/* the devices with the LCD function, in the bus's order (port A..D, unit 1..5): zero or more. Never by controller type:
a VMU behind usb4maple, or in a lightgun, is found the same way */
int halo_dc_vmu_screens(maple_device_t **devices, int maximum);

/* the controller port a screen is in front of (0..3): the player's, with one player a pad */
static inline int halo_dc_vmu_screen_port(const maple_device_t *device) { return device->port; }

/* the canvas: a vmufb_t (48 bits a row, a set bit a dark pixel) */
void halo_dc_vmu_clear(vmufb_t *canvas);
void halo_dc_vmu_pixel(vmufb_t *canvas, int x, int y, int dark);
void halo_dc_vmu_rect(vmufb_t *canvas, int x, int y, int width, int height, int dark);
/* a rectangle's outline, one pixel wide */
void halo_dc_vmu_frame(vmufb_t *canvas, int x, int y, int width, int height);
/* 4x6 text (KOS's built-in font), one row; characters past the right edge are cut. Returns the x after it */
int halo_dc_vmu_text(vmufb_t *canvas, int x, int y, const char *text);
/* the text's width, pixels */
int halo_dc_vmu_text_width(const char *text);
/* big figures: the digits and . : - % / + and space, 5x7 (a glyph's width varies), each pixel scale x scale;
returns the x after it */
int halo_dc_vmu_figures(vmufb_t *canvas, int x, int y, int scale, const char *text);
int halo_dc_vmu_figures_width(int scale, const char *text);

/* writes the canvas to the screen, on the Maple bus under the saves' lock (dc_save_vmu.c: never while the VMU's flash is
being written, and a save never starts in the middle of one), the orientation by the controller's connector
(vmufb_present). Zero when it was written, nonzero (MAPLE_EAGAIN: the device's frame was busy) when it was not: the
caller keeps the picture owed and tries again */
int halo_dc_vmu_present(maple_device_t *device, const vmufb_t *canvas);

#endif
