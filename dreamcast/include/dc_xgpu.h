/*
DC_XGPU.H

What the Dreamcast's Direct3D device (dreamcast/src/dc_xbox_pvr.c) takes
from OpenCE's texture decoding (port/linux/src/xbox_textures.c, overlaid):
one level of an Xbox texture as 16-bit PVR texels.
*/

#ifndef __HALO_DC_XGPU_H
#define __HALO_DC_XGPU_H

#include "xgpu.h"

enum
{
	XGPU_DC_TEXELS_ARGB1555,
	XGPU_DC_TEXELS_RGB565,
	XGPU_DC_TEXELS_ARGB4444,
};

/* the PVR format a texture's texels keep the most of in (XGPU_DC_TEXELS_*) */
int xgpu_dc_texture_format(const struct xgpu_texture_description *description);

/* level `level` of the texture whose texels start at base, resampled to
out_width x out_height (powers of two) as format's texels in rows, into out;
FALSE when out of memory */
BOOL xgpu_dc_texture_convert(const struct xgpu_texture_description *description, unsigned long level,
	const unsigned char *base, const D3DCOLOR *palette, unsigned long out_width, unsigned long out_height,
	int format, unsigned short *out);

/* the same, the rows first_row to end_row only (--glyph-cache): out holds the whole texture */
BOOL xgpu_dc_texture_convert_rows(const struct xgpu_texture_description *description, unsigned long level,
	const unsigned char *base, const D3DCOLOR *palette, unsigned long out_width, unsigned long out_height,
	int format, unsigned short *out, unsigned long first_row, unsigned long end_row);

/* a texture's level 0, sampled a texel at a time where it is (nearest,
x and y within its size): the CPU's evaluation of a 2D widget's combiners
(dc_xbox_pvr.c) */
struct xgpu_dc_sampler
{
	const unsigned char *base;
	const D3DCOLOR *palette;
	unsigned long width, height, pitch;
	unsigned long swizzle_x[256], swizzle_y[256]; /* (the first 256 of each) */
	unsigned long mask_x, mask_y;
	unsigned char kind, bytes, linear, compressed;
	/* the DXT block last decoded */
	long cached_block;
	unsigned long colors[16], alpha[16];
};

void xgpu_dc_sampler_prepare(struct xgpu_dc_sampler *sampler, const struct xgpu_texture_description *description,
	const unsigned char *base, const D3DCOLOR *palette);
/* ARGB, x and y wrapped into the texture */
unsigned long xgpu_dc_sampler_fetch(struct xgpu_dc_sampler *sampler, unsigned long x, unsigned long y);

#endif
