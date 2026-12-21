/* port: active camouflage's refraction (phase CAMO, build.py --camo-refraction): dc_camo_refraction.c */
#ifndef DC_CAMO_REFRACTION_H
#define DC_CAMO_REFRACTION_H

#include "dc_pvr.h"

#ifndef DC_CAMO_REFRACTION_SIDE
/* (32: the console's A/B of 2026-11-12, 64 x 64's reads 3.9 ms more a frame at 4 views) */
#define DC_CAMO_REFRACTION_SIDE 32
#endif

/* the copy's ways (dc_camo_copy_mode: the console A/B's windows, build.py --camo-copy-ab) */
enum
{
	DC_CAMO_COPY_SMALL = 1u << 0,    /* a quarter of the reads: half as many each way, each into 2 x 2 texels */
	DC_CAMO_COPY_CACHED = 1u << 1,   /* read through the operand cache, a row's lines invalidated first */
	DC_CAMO_COPY_NO_WRITE = 1u << 2, /* read, the texture not written (the reads' share) */
	DC_CAMO_COPY_NONE = 1u << 3,     /* nothing read or written: the slot as it was (the draw's share) */
};
extern unsigned dc_camo_copy_mode;

/* a slot: its texture, and the screen's rectangle it holds (u = (x - x0) * u_scale) */
struct dc_camo_slot
{
	struct dc_pvr_texture texture;
	float x0, y0, u_scale, v_scale;
};

/* the frame shown's rectangle (pixels) read into a slot of the open scene's; 0: none (no room, no slot left,
no scene open, an empty rectangle), the model drawn as today. All four -1: the view's lower right (the first
person's: --camo-refraction-fp) */
int dc_camo_refraction_slot(float x0, float y0, float x1, float y1, unsigned long frame, struct dc_camo_slot *slot);
/* once a frame: the slots' video memory given back once nobody has been camouflaged for a while */
void dc_camo_refraction_frame(unsigned long frame);

#endif
