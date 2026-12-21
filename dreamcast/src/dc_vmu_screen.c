/*
DC_VMU_SCREEN.C

See dc_vmu_screen.h. The VMU's LCD is a function of the Maple device (MAPLE_FUNC_LCD, with the memory card's function in
the same device), so the screens are found by that function and nothing else.
*/

#include <kos.h>
#include <stdio.h>
#include <string.h>

#include "dc_vmu_screen.h"

/* dc_save_vmu.c: the one lock of VMU traffic that writes (the saves' flash blocks, a screen) */
void halo_dc_vmu_bus_lock(void);
void halo_dc_vmu_bus_unlock(void);

int halo_dc_vmu_screens(maple_device_t **devices, int maximum)
{
	maple_device_t *device;
	int count = 0, index;

	for (index = 0; count < maximum && (device = maple_enum_type(index, MAPLE_FUNC_LCD)) != NULL; index++)
		devices[count++] = device;
	return count;
}

/* ---------- the canvas */

void halo_dc_vmu_clear(vmufb_t *canvas)
{
	memset(canvas->data, 0, sizeof(canvas->data));
}

void halo_dc_vmu_pixel(vmufb_t *canvas, int x, int y, int dark)
{
	uint8_t *row;

	if (x < 0 || x >= VMU_SCREEN_WIDTH || y < 0 || y >= VMU_SCREEN_HEIGHT)
		return;
	row = (uint8_t *)canvas->data + y * (VMU_SCREEN_WIDTH / 8);
	if (dark)
		row[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
	else
		row[x >> 3] &= (uint8_t)~(0x80 >> (x & 7));
}

void halo_dc_vmu_rect(vmufb_t *canvas, int x, int y, int width, int height, int dark)
{
	int row, column;

	for (row = 0; row < height; row++)
		for (column = 0; column < width; column++)
			halo_dc_vmu_pixel(canvas, x + column, y + row, dark);
}

void halo_dc_vmu_frame(vmufb_t *canvas, int x, int y, int width, int height)
{
	halo_dc_vmu_rect(canvas, x, y, width, 1, 1);
	halo_dc_vmu_rect(canvas, x, y + height - 1, width, 1, 1);
	halo_dc_vmu_rect(canvas, x, y, 1, height, 1);
	halo_dc_vmu_rect(canvas, x + width - 1, y, 1, height, 1);
}

int halo_dc_vmu_text_width(const char *text)
{
	return (int)strlen(text) * 4;
}

int halo_dc_vmu_text(vmufb_t *canvas, int x, int y, const char *text)
{
	int width = VMU_SCREEN_WIDTH - x;

	if (x >= VMU_SCREEN_WIDTH || y < 0 || y + 6 > VMU_SCREEN_HEIGHT)
		return x;
	/* (KOS's text routine wraps at the area's right edge: the area is cut to the whole characters that fit, and the
	string with it) */
	{
		char cut[24];
		int fit = width / 4;

		if (fit > (int)sizeof(cut) - 1)
			fit = (int)sizeof(cut) - 1;
		strncpy(cut, text, (size_t)fit);
		cut[fit] = '\0';
		vmufb_print_string_into(canvas, NULL, (unsigned)x, (unsigned)y, (unsigned)(fit * 4), 6, 0, cut);
		return x + (int)strlen(cut) * 4;
	}
}

/* ---------- the figures: 5x7, a glyph's rows right-aligned in its width */

struct figure
{
	char character;
	unsigned char width;
	unsigned char rows[7];
};

static const struct figure figures[] =
{
	{ '0', 5, { 0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e } },
	{ '1', 5, { 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e } },
	{ '2', 5, { 0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f } },
	{ '3', 5, { 0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e } },
	{ '4', 5, { 0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02 } },
	{ '5', 5, { 0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e } },
	{ '6', 5, { 0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e } },
	{ '7', 5, { 0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
	{ '8', 5, { 0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e } },
	{ '9', 5, { 0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c } },
	{ '.', 2, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x03 } },
	{ ':', 2, { 0x00, 0x03, 0x03, 0x00, 0x03, 0x03, 0x00 } },
	{ '-', 4, { 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00, 0x00 } },
	{ '+', 5, { 0x00, 0x04, 0x04, 0x1f, 0x04, 0x04, 0x00 } },
	{ '/', 4, { 0x01, 0x01, 0x02, 0x04, 0x04, 0x08, 0x08 } },
	{ '%', 5, { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 } },
	{ ' ', 3, { 0, 0, 0, 0, 0, 0, 0 } },
};

static const struct figure *figure_of(char character)
{
	size_t index;

	for (index = 0; index < sizeof(figures) / sizeof(figures[0]); index++)
		if (figures[index].character == character)
			return &figures[index];
	return &figures[sizeof(figures) / sizeof(figures[0]) - 1];
}

int halo_dc_vmu_figures_width(int scale, const char *text)
{
	int width = 0;

	for (; *text; text++)
		width += (figure_of(*text)->width + 1) * scale;
	return width > 0 ? width - scale : 0;
}

int halo_dc_vmu_figures(vmufb_t *canvas, int x, int y, int scale, const char *text)
{
	for (; *text; text++)
	{
		const struct figure *figure = figure_of(*text);
		int row, column;

		for (row = 0; row < 7; row++)
			for (column = 0; column < figure->width; column++)
				if (figure->rows[row] & (1 << (figure->width - 1 - column)))
					halo_dc_vmu_rect(canvas, x + column * scale, y + row * scale, scale, scale, 1);
		x += (figure->width + 1) * scale;
	}
	return x - scale;
}

/* ---------- the write */

/* (build.py --vmu-save-test reads these: the screen writes that failed, and the longest wait for the bus lock, microseconds) */
unsigned long halo_dc_vmu_present_failed, halo_dc_vmu_bus_wait_most_us;

int halo_dc_vmu_present(maple_device_t *device, const vmufb_t *canvas)
{
	maple_device_t *controller;
	int result;
	uint64_t waited;

#ifdef HALO_DC_VMU_SCREEN_LOG
	/* (build.py --vmu-screen-log, CHECK ONLY: each picture sent, as the bytes the screen takes, for the picture sheet
	(dreamcast/tools/vmu_sheet.py) to draw: "vmu-screen: A1 " and 192 bytes in hex, a row of 6 after another) */
	{
		int byte;

		printf("vmu-screen: %c%d ", 'A' + device->port, device->unit);
		for (byte = 0; byte < 192; byte++)
			printf("%02x", ((const unsigned char *)canvas->data)[byte]);
		printf("\n");
	}
#endif
	waited = timer_us_gettime64();
	halo_dc_vmu_bus_lock();
	waited = timer_us_gettime64() - waited;
	if (waited > halo_dc_vmu_bus_wait_most_us)
		halo_dc_vmu_bus_wait_most_us = (unsigned long)waited;
	/* (vmufb_present's orientation, with the result it drops: a VMU in a standard controller faces the same way and is
	drawn turned half a circle; vmu_draw_lcd queues the device's own frame and does not wait for it, and trylocks it,
	which fails (MAPLE_EAGAIN) while one of the device's frames is still on the bus. The lock keeps this from a save's
	block writes: a save's own frames lock the same frame by waiting) */
	controller = maple_enum_dev(device->port, 0);
	if (controller && (controller->info.functions & MAPLE_FUNC_CONTROLLER) &&
		controller->info.connector_direction != device->info.connector_direction)
		result = vmu_draw_lcd(device, canvas->data);
	else
		result = vmu_draw_lcd_rotated(device, canvas->data);
	halo_dc_vmu_bus_unlock();
	if (result != MAPLE_EOK)
		halo_dc_vmu_present_failed++;
	return result == MAPLE_EOK ? 0 : result;
}
