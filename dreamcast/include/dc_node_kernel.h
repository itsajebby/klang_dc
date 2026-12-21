/*
DC_NODE_KERNEL.H

The tick's kernels (phase N23, an internal note;
build.py --tick-kernels, off by default): T1, an object's node matrices
and the overlays' blends in assembly (dc_node_kernel_sh4.S), each the
game's C to the bit; T2, an object's lights kept where they are while the
node they hang on and the object's place are the same (object_lights.c).
--tick-kernels-check runs the C beside each and counts what differs
(dc_node_kernel.c prints it with each bench line).
*/

#ifndef DC_NODE_KERNEL_H
#define DC_NODE_KERNEL_H

#include "dc_bench.h"

#if defined(HALO_DC_TICK_KERNELS) || defined(HALO_DC_TICK_KERNELS_AB)
#define TICK_KERNELS_BUILT 1
#ifdef HALO_DC_TICK_KERNELS
#define TICK_KERNEL_NODES 1
#define TICK_KERNEL_LIGHTS 1
#else
#define TICK_KERNEL_NODES DC_AB2(DC_AB2_TICK_NODES)
#define TICK_KERNEL_LIGHTS DC_AB2(DC_AB2_TICK_LIGHTS_KEPT)
#endif
#endif

/* result = parent x the orientation's matrix (matrix4x3_from_orientation,
then matrix4x3_multiply): real_matrix4x3s and a real_orientation; result
is not parent */
void dc_node_child(const float *parent, const float *orientation, float *result);

/* matrix4x3_multiply(a, b, result) with the C's sums (N100 K1, --matrix-unrolled): real_matrix4x3s; result may
be a or b */
void dc_matrix4x3_multiply_exact(const float *a, const float *b, float *result);

/* overlay_animation_apply_continuous's nodes, its frames uncompressed */
struct dc_node_overlay
{
	const unsigned char *data;      /* +0 the frame's, then where it ended */
	const unsigned char *next_data; /* +4 the next frame's, likewise */
	const unsigned long *flags[3];  /* +8 the rotation's, translation's and scale's flag words */
	float *orientations;            /* +20 real_orientations */
	long node_count;                /* +24 */
	float fraction;                 /* +28 */
	float decompress;               /* +32 quaternion_decompress_8byte's 1/32767 */
};
void dc_node_overlay_continuous(struct dc_node_overlay *overlay);

/* aiming_screen_apply's nodes, its frames uncompressed */
struct dc_node_aiming
{
	const unsigned char *data[4];  /* +0 the frames 00, 10, 01, 11, then where each ended */
	const unsigned long *flags[2]; /* +16 the rotation's and translation's flag words */
	float *orientations;           /* +24 */
	long node_count;               /* +28 */
	float yaw, inverse_yaw;        /* +32 the yaw fraction and 1 - it */
	float pitch, inverse_pitch;    /* +40 */
	float decompress;              /* +48 */
};
void dc_node_aiming_screen(struct dc_node_aiming *aiming);

#ifdef HALO_DC_TICK_KERNELS_CHECK
/* the self-check's counts (dc_node_kernel.c): each piece's checks and
those that differed from the C */
enum
{
	DC_NODE_CHECK_CHILD,      /* a node's matrix */
	DC_NODE_CHECK_CONTINUOUS, /* a continuous overlay's nodes */
	DC_NODE_CHECK_AIMING,     /* an aiming or looking screen's nodes */
	DC_NODE_CHECK_LIGHT,      /* a light kept: its frame and connection the C's */
	DC_NODE_CHECK_COUNT
};
extern unsigned long dc_node_checks[DC_NODE_CHECK_COUNT][2];
void dc_node_check_differs(int piece, const char *what, unsigned long at);
void halo_dc_tick_kernels_report(unsigned long frames);
#endif

#endif
