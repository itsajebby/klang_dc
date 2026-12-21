/* port: active camouflage's refraction (phase CAMO, build.py --camo-refraction; an internal note).

The Xbox refracts the finished frame behind a camouflaged model through it (rasterizer_xbox_active_camouflage.c).
The PVR cannot read the frame it is drawing, but the frame shown is in video memory: the last one the views
finished. Its rectangle behind a camouflaged model (the model's sphere on the screen, in the view being drawn) is
read by the CPU from video memory's 32-bit area into a small texture (SIDE x SIDE, RGB565 in rows), and the model
is drawn with that texture at its own place on the screen, pushed outward at its silhouette (dc_xbox_native.c's
camouflage_refraction_pass): the scene behind it bent along its edges, one frame old. Its draws are held back to
the end of the view's translucent list (dc_pvr_camo_defer), after the structure's multiplied maps.

Nothing is made, read or held while nobody is camouflaged: the slots are video memory taken at the first
camouflaged draw and given back IDLE_FRAMES after the last.

A slot is written while the scene that reads it fills its TA buffer, and read by that scene's render; the next
scene filling the same buffer begins only after that render (scene_begin's wait), so each buffer has slots of its
own (SLOTS_PER_BUFFER), reused scene to scene. A model the slots cannot take is drawn as today (camouflage_pass).

The idea of a frame drawn through a grid of offset texture coordinates is SH4DER-PVR's warp
(github.com/JiltedValkyrie/SH4DER-PVR, sh4der_warp.c: SH4DER-PVR Copyright (c) 2026 Jilted Valkyrie); none of its
code is used here. */
#ifdef HALO_DC_CAMO_REFRACTION

#include "dc_pvr.h"
#include "dc_camo_refraction.h"
/* (#define DC_CAMO_REFRACTION_DIAG: a line of what was read now and then) */

#include <kos.h>
#include <dc/pvr.h>
#include <stdio.h>
#include <string.h>

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480
#define SIDE DC_CAMO_REFRACTION_SIDE
#define SLOTS_PER_BUFFER 2
#define IDLE_FRAMES 300
/* video memory's 32-bit area (uncached): the frame buffers, in rows */
#define VRAM32 0xA5000000UL

int dc_xbox_pvr_texture_room(unsigned long bytes); /* dc_xbox_pvr.c */
/* (the copy's ways, DC_CAMO_COPY_*: the console A/B's windows set them, dc_xbox_native.c) */
unsigned dc_camo_copy_mode;
/* video memory's 32-bit area through the operand cache (P1) */
#define VRAM32_CACHED 0x85000000UL

static struct
{
	void *block; /* SLOTS_PER_BUFFER x 2 textures of SIDE x SIDE, RGB565 */
	unsigned long last_frame;
	unsigned long scene[2];  /* the scene each buffer's slots were last handed out for */
	int used[2];             /* slots handed out in it */
	int refused_told, made_told;
	unsigned long copies, refused, pixels;
	uint16_t rows[SIDE * SIDE] __attribute__((aligned(32)));
} camo;

int dc_camo_refraction_slot(float x0, float y0, float x1, float y1, unsigned long frame, struct dc_camo_slot *slot)
{
	struct dc_pvr_camo_context context;
	uint16_t const *front;
	float step_x, step_y, sx, sy;
	int i, j, index;
	dc_pvr_camo_context(&context);
	if (!context.open)
		return 0;
	if (!camo.block)
	{
		unsigned long bytes = SLOTS_PER_BUFFER * 2 * SIDE * SIDE * 2;

		if (!dc_xbox_pvr_texture_room(bytes) || !(camo.block = pvr_mem_malloc(bytes)))
		{
			camo.block = NULL;
			if (!camo.refused_told)
			{
				printf("halo: camo: no room for the refraction's %lu KB (%lu KB free); drawn as the rim\n",
					bytes / 1024, dc_pvr_texture_memory_available() / 1024);
				camo.refused_told = 1;
			}
			return 0;
		}
		camo.scene[0] = camo.scene[1] = (unsigned long)-1;
		if (!camo.made_told)
		{
			printf("halo: camo: the refraction's %lu KB made (%lu KB of video memory free)\n", bytes / 1024,
				dc_pvr_texture_memory_available() / 1024);
			camo.made_told = 1;
		}
	}
	camo.last_frame = frame;
	if (camo.scene[context.buffer] != context.scene)
	{
		camo.scene[context.buffer] = context.scene;
		camo.used[context.buffer] = 0;
	}
	if (camo.used[context.buffer] >= SLOTS_PER_BUFFER)
	{
		camo.refused++;
		return 0;
	}
	index = context.buffer * SLOTS_PER_BUFFER + camo.used[context.buffer]++;
	/* (all four -1: the first person's, the view's lower right; a model's rectangle has x1 > x0) */
	if (x0 == -1.0f && x1 == -1.0f)
	{
		x0 = context.x0 + 0.3f * (float)(context.x1 - context.x0);
		y0 = context.y0 + 0.3f * (float)(context.y1 - context.y0);
		x1 = context.x1;
		y1 = context.y1;
	}
	/* (the rectangle inside the view, at least a pixel each way) */
	if (x0 < context.x0) x0 = context.x0;
	if (y0 < context.y0) y0 = context.y0;
	if (x1 > context.x1) x1 = context.x1;
	if (y1 > context.y1) y1 = context.y1;
	if (x1 < x0 + 1.0f || y1 < y0 + 1.0f)
		return 0;
	/* (each texel the frame's pixel at its centre: nearest, a pixel read a texel. DC_CAMO_COPY_SMALL: half as many
	each way, each read into 2 x 2 texels; DC_CAMO_COPY_CACHED: through the operand cache, each row's lines
	invalidated first (the frame changed since they were last read); DC_CAMO_COPY_NONE: nothing read or written,
	the slot as it was) */
	if (dc_camo_copy_mode & DC_CAMO_COPY_NONE)
		goto made;
	front = (uint16_t const *)((dc_camo_copy_mode & DC_CAMO_COPY_CACHED ? VRAM32_CACHED : VRAM32) + context.front);
	{
		int small = (dc_camo_copy_mode & DC_CAMO_COPY_SMALL) != 0, side = small ? SIDE / 2 : SIDE;

		step_x = (x1 - x0) / (float)side;
		step_y = (y1 - y0) / (float)side;
		for (j = 0, sy = y0 + 0.5f * step_y; j < side; j++, sy += step_y)
		{
			uint16_t const *row = front + (int)sy * SCREEN_WIDTH;
			uint16_t *out = &camo.rows[(small ? 2 * j : j) * SIDE];

			if (dc_camo_copy_mode & DC_CAMO_COPY_CACHED)
			{
				uintptr_t line = ((uintptr_t)(row + (int)x0)) & ~31UL, end = (uintptr_t)(row + (int)x1);

				for (; line < end; line += 32)
					__asm__ volatile("ocbi @%0" : : "r"(line) : "memory");
			}
			if (small)
			{
				for (i = 0, sx = x0 + 0.5f * step_x; i < side; i++, sx += step_x)
				{
					uint16_t pixel = row[(int)sx];

					out[2 * i] = out[2 * i + 1] = out[SIDE + 2 * i] = out[SIDE + 2 * i + 1] = pixel;
				}
				continue;
			}
			for (i = 0, sx = x0 + 0.5f * step_x; i < SIDE; i++, sx += step_x)
				out[i] = row[(int)sx];
		}
	}
made:
	slot->texture.texels = (char *)camo.block + index * SIDE * SIDE * 2;
	slot->texture.width = SIDE;
	slot->texture.height = SIDE;
	slot->texture.format = DC_PVR_TEXELS_RGB565_SCAN;
	slot->texture.vq = 0;
	slot->texture.mipmapped = 0;
	slot->texture.palette = 0;
	if (!(dc_camo_copy_mode & (DC_CAMO_COPY_NONE | DC_CAMO_COPY_NO_WRITE)))
	{
		/* (32-bit writes to video memory, not the store queues: a draw may hold them, dc_pvr_sq_hold) */
		volatile uint32_t *to = (volatile uint32_t *)slot->texture.texels;
		uint32_t const *from = (uint32_t const *)camo.rows;

		for (i = 0; i < SIDE * SIDE / 2; i++)
			to[i] = from[i];
	}
	slot->x0 = x0;
	slot->y0 = y0;
	slot->u_scale = 1.0f / (x1 - x0);
	slot->v_scale = 1.0f / (y1 - y0);
	camo.copies++;
#ifdef DC_CAMO_REFRACTION_DIAG
	if (camo.copies >= 300 && camo.copies < 340)
		printf("halo: camo regs FB_R_CTRL %08lx FB_W_CTRL %08lx\n", (unsigned long)*(volatile uint32_t *)0xA05F8044,
			(unsigned long)*(volatile uint32_t *)0xA05F8048),
		printf("halo: camo series %lu frame %lu scene %lu buf %d rect %d %d %d %d centre %04x %04x %04x\n", camo.copies,
			frame, context.scene, context.buffer, (int)x0, (int)y0, (int)x1, (int)y1, camo.rows[32 * SIDE + 32],
			camo.rows[40 * SIDE + 32], camo.rows[24 * SIDE + 30]);
	if (camo.copies == 400 || camo.copies == 401)
	{
		for (j = 0; j < SIDE; j++)
		{
			char line[SIDE * 4 + 1];

			for (i = 0; i < SIDE; i++)
				snprintf(line + i * 4, 5, "%04x", camo.rows[j * SIDE + i]);
			printf("halo: camo dump %lu %d %s\n", camo.copies, j, line);
		}
		printf("halo: camo dump rect %lu %d %d %d %d\n", camo.copies, (int)x0, (int)y0, (int)x1, (int)y1);
	}
	if (camo.copies % 97 == 1)
	{
		unsigned long sum[3] = { 0, 0, 0 };

		for (i = 0; i < SIDE * SIDE; i++)
		{
			sum[0] += camo.rows[i] >> 11;
			sum[1] += camo.rows[i] >> 5 & 63;
			sum[2] += camo.rows[i] & 31;
		}
		printf("halo: camo diag: front %08lx (fb0 %08lx fb1 %08lx view %d) rect %d,%d-%d,%d mean 565 %lu %lu %lu "
			"FB_R_SOF1 %08lx FB_W_SOF1 %08lx\n", (unsigned long)context.front,
			(unsigned long)0, (unsigned long)0, 0, (int)x0, (int)y0, (int)x1, (int)y1,
			sum[0] / (SIDE * SIDE), sum[1] / (SIDE * SIDE), sum[2] / (SIDE * SIDE),
			(unsigned long)*(volatile uint32_t *)0xA05F8050, (unsigned long)*(volatile uint32_t *)0xA05F8060);
	}
#endif
	camo.pixels += SIDE * SIDE;
	return 1;
}

void dc_camo_refraction_frame(unsigned long frame)
{
	if (camo.block && frame - camo.last_frame > IDLE_FRAMES)
	{
		pvr_mem_free(camo.block);
		camo.block = NULL;
		dc_pvr_camo_defer_free();
		printf("halo: camo: the refraction's video memory given back (%lu copies, %lu refused)\n", camo.copies,
			camo.refused);
	}
}

#endif
