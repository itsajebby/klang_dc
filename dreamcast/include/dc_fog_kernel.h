/*
DC_FOG_KERNEL.H

The planar fog's per-vertex colour as a kernel (phase N28, build.py
--fog-kernel; dc_fog_kernel_sh4.S): fog_pass_color_at's arithmetic
(dc_xbox_native.c) over a meshlet's vertices, the same bits. The block is
the kernel's constants in the order its loop reads them: the meshlet's
three planes (made per meshlet), then the view's (made once a view, from
the fog pass's floats); after them its arrays. The C fills it; the loop
only reads it.
*/

#ifndef __DC_FOG_KERNEL_H
#define __DC_FOG_KERNEL_H

#include <stdint.h>

struct dc_fog_kernel
{
	/* +0: each plane's constant, then its x, y and z coefficients, the
	three planes side by side: (u, pu, pv)'s k[3], k[0], k[1], k[2] */
	float k3[3], k0[3], k1[3], k2[3];
	/* +48: the view's */
	float sixty_four, thirty_two, one_and_half, half, minus_half;
	float d_a, d_p_a, d_p_b, v0, e_keep;
	float atmospheric_color[3], planar_color[3];
	float two_fifty_five, byte_half;
	/* +120 */
	float const *atmospheric;      /* fog_pass.atmospheric[64] */
	float const *planar;           /* fog_pass.planar[32][32][2] */
	void const *vertices;          /* the meshlet's (int16 x, y, z first) */
	unsigned long stride;
	unsigned long count;           /* at least 1 */
	uint32_t *colors;              /* each vertex's fog, ARGB premultiplied */
	uint32_t *offsets;             /* its colour alone */
};

/* the meshlet's vertices' fog colours into colors and offsets; the densest
alpha */
uint32_t dc_fog_kernel_colors(struct dc_fog_kernel const *kernel);

/* phase N47 (build.py --fog-kernel-pipelined; dc_fog_kernel_pipelined_sh4.S,
an internal note): the same colours, two vertices at
a time in two loops. The first makes each vertex's t0 and d_p from its
position (the planes, the atmospheric map's sample and the planar map's),
the second its colour and offset from them; between them they are kept in
colors and offsets. The block is 64-bit pairs in the order the loops read
them (FPSCR.SZ set); the planes are the kernel's times 64 (u) and 32 (pu,
pv), powers of two, so each sum is the kernel's times the same, to the bit */
struct dc_fog_kernel_pipelined
{
	/* +0: the first loop's: the planes' constants, (u pu) (u pu) (pv pv),
	then each coefficient (k, 1) in the order x u, x pu, x pv, y u ... z pv */
	float k3[6];
	float k[9][2];
	/* +96: (64 0), (0.5 0.5), (-0.5 d_p_b) twice, (1.5 1.5), (64 1.5),
	(d_p_a 1) */
	float sixty_four_zero[2], half[2], minus_half_d_p_b[2][2], one_and_half[2], sixty_four_one_and_half[2];
	float d_p_a[2];
	/* +152: the second loop's, read once a vertex: (c_a c_v), (atmospheric
	colour, planar colour) by channel, (e_keep 1), (255 1), (0.5 0.5) twice */
	float d_a_v0[2], colors_by_channel[3][2], e_keep[2], two_fifty_five[2], byte_half[4];
	/* +216 */
	float const *atmospheric_pairs; /* 65: (atmospheric[i - 1], [i], i - 1, -), clamped to 0..63 */
	float const *planar;            /* fog_pass.planar[32][32][2], 8-aligned */
	void const *vertices;           /* the meshlet's (int16 x, y, z first) */
	unsigned long stride;
	unsigned long count;            /* at least 1; an odd count's last pair reads one vertex past it */
	uint32_t *colors;               /* 8-aligned, with room for count rounded up to even */
	uint32_t *offsets;
} __attribute__((aligned(32)));

uint32_t dc_fog_kernel_pipelined_colors(struct dc_fog_kernel_pipelined const *kernel);

#endif
