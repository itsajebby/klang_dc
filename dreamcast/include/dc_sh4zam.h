/*
 * Derived from SH4ZAM (https://github.com/gyrovorbis/sh4zam).
 * Copyright (c) 2025, 2026 Falco Girgis and SH4ZAM Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

/*
DC_SH4ZAM.H

EXPERIMENTAL (build.py --sh4zam): the game's maths through SH4ZAM
(github.com/gyrovorbis/sh4zam, MIT; the log, the project log, "SH4ZAM, measured").

SH4ZAM's headers need C99 or later (raw string literals in its inline
assembly), and the game's units are C89 (gnu89): they reach it through the
functions of dc_sh4zam.c, a gnu11 unit, and, for the scalar routines, the
instructions SH4ZAM's inline functions are, written here.

HALO_DC_SH4ZAM is defined by --sh4zam exact and --sh4zam fast:
- exact: what gives the game's results bit for bit. The square root is the
  SH-4's fsqrt, correctly rounded as sqrt((double)x) rounded to float is;
  memcpy and memset are SH4ZAM's for the sizes and alignments where they
  are faster (dc_sh4zam.c).
- fast (HALO_DC_SH4ZAM_FAST too): SH4ZAM's approximations as well. The
  square root and its reciprocal by fsrra (shz_sqrtf, shz_inv_sqrtf_fsrra),
  normalize3d by fsrra, and matrix4x3_multiply through XMTRX (shz_xmtrx_
  load_apply_store_3x4), whose results differ from the game's C in the last
  bits, and on a console by more than in Flycast (which computes fsrra as
  1/sqrtf and ftrv in double precision).
*/

#ifndef DC_SH4ZAM_H
#define DC_SH4ZAM_H

#ifdef HALO_DC_SH4ZAM

#include <stddef.h>

/* the game's real_matrix4x3 after its scale: forward, left, up, position,
a column-major 3x4 (SH4ZAM's shz_mat3x4_t). result = a * b; result may be
a or b */
void halo_dc_sh4zam_matrix4x3_multiply(const float *a, const float *b, float *result);

/* memcpy and memset: SH4ZAM's where they are faster, newlib's elsewhere */
void *halo_dc_sh4zam_memcpy(void *destination, const void *source, size_t size);
void *halo_dc_sh4zam_memset(void *buffer, int value, size_t size);

/* the SH-4's fsqrt: IEEE single precision, correctly rounded. It is what shz_sqrtf() is on the SH4 back-end
(shz_sqrtf_sh4: "fsqrt"; a constant argument it folds to __builtin_sqrtf, which gives the same bits). Written here
because the game's units are gnu89 and cannot include SH4ZAM's headers */
static __inline float halo_dc_fsqrt(float x)
{
	__asm__("fsqrt %0" : "+f" (x));
	return x;
}

/* fsrra: an approximate 1/sqrt(x), the one instruction shz_inv_sqrtf_fsrra() is (shz_inv_sqrtf_fsrra_sh4), with its
preconditions (x > 0). Only --sh4zam fast uses it */
static __inline float halo_dc_fsrra(float x)
{
	__asm__("fsrra %0" : "+f" (x));
	return x;
}

#endif

#endif
