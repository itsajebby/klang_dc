/*
DC_N152_PROBE.C

PROBE (phase N152, the maths survey; an internal note), never a play build. Compiled to
nothing without --probe-define HALO_DC_PROBE_N152.

HALO_DC_PROBE_N152 (exact: the same bits as today's build for every input):
- fabsf: libm's (sf_fabs.c) moves the float through fpul and an integer register to clear its sign; this is the
  FPU's fabs, which clears the same bit (a NaN's too). libm's own float routines call it (asinf, acosf, atanf,
  atan2f, powf, rem_pio2f, the tangent kernel): their definitions here are found first, so libm.a's sf_fabs.o and
  ef_sqrt.o are never linked.
- __ieee754_sqrtf: libm's (ef_sqrt.c) is a bit-by-bit software square root, correctly rounded; sqrtf, acosf, asinf
  and powf call it. fsqrt is IEEE single precision, correctly rounded too: the same bits. Except for a denormal
  (FPSCR.DN, KOS's startup.S, reads it as zero), which is scaled into the normal range first: the same bits there
  too.
- the sound's exact shortcuts are dsound_sdl.c's (HALO_DC_PROBE_N152 there).
- halo_dc_rint_long: rint's long without libm's call (cseries.h's HALO_RINT_VALUE and HALO_RINT_PRODUCT).
HALO_DC_PROBE_N152_CHECK: rint's long checked against libm's rint at every call (cseries.h), counted and printed.
HALO_DC_PROBE_N152_APPROX (with SH4ZAM's headers; tier 2, the user's call): the sound's gains through SH4ZAM's
approximations (shz_sincosf, shz_pow10f), for dsound_sdl.c.
*/

#ifdef HALO_DC_PROBE_N152

#include <stdio.h>
#include <string.h>
#include <math.h>

__attribute__((used, externally_visible)) float fabsf(float x)
{
	__asm__("fabs %0" : "+f" (x));
	return x;
}

__attribute__((used, externally_visible)) float __ieee754_sqrtf(float x)
{
	unsigned long bits;

	memcpy(&bits, &x, sizeof(bits));
	if (!(bits & 0x7f800000UL) && (bits & 0x007fffffUL))
	{
		/* a denormal, m 2^-149: negative, the FPU's NaN, as libm's (x - x) / (x - x) makes; positive, the root of
		m 2^-85 (normal, exact: m < 2^23 is a float), correctly rounded, times 2^-32. Scaling by an even power of
		two moves the root by half that power exactly, so the bits are the correctly rounded root's */
		if (bits & 0x80000000UL)
			x = -1.0f;
		else
		{
			x = (float)(long)(bits & 0x007fffffUL) * 0x1p-85f;
			__asm__("fsqrt %0" : "+f" (x));
			return x * 0x1p-32f;
		}
	}
	__asm__("fsqrt %0" : "+f" (x));
	return x;
}

/* rint's long (cseries.h's HALO_RINT_VALUE and HALO_RINT_PRODUCT) without libm's call. x + 1.5 * 2^52 lies in
[2^52, 2^53) for |x| < 2^51, where a double's step is 1, so the FPU rounds the sum to an integer, to nearest and ties
to even (FPSCR.RM = 0, KOS's startup.S), as rint does; the subtraction and ftrc are then exact. For |x| of 2^51 or
more, rint's result and this one both lie beyond a long, where ftrc saturates them alike; a NaN stays a NaN. So the
long is libm's for every input. noinline: the LTO keeps it out of its callers (cseries.h) */
__attribute__((noinline)) long halo_dc_rint_long(double x)
{
	double t = x + 6755399441055744.0;

	__asm__("" : "+f" (t)); /* (no reassociation, whatever the unit's options) */
	return (long)(t - 6755399441055744.0);
}

#ifdef HALO_DC_PROBE_N152_CHECK
long halo_dc_n152_rint_check(double x)
{
	static unsigned long calls, differences;
	long slow = (long)rint(x), fast = halo_dc_rint_long(x);

	if (slow != fast && differences++ < 8)
		printf("n152: rint DIFFERENCE x=%.17g libm %ld inline %ld\n", x, slow, fast);
	if (++calls % 200000 == 1)
		printf("n152: rint %lu checked, %lu differences\n", calls, differences);
	return slow;
}
#endif

#ifdef HALO_DC_PROBE_N152_APPROX
#include <sh4zam/shz_sh4zam.h>

/* (tier 2) shz_sincosf: fsca, the angle truncated to 1/65536 of a turn (up to 9.6e-5 radians), so up to about 1e-4
absolute in the sine and cosine */
void halo_dc_n152_sincosf(float radians, float *sine, float *cosine)
{
	shz_sincos_t result = shz_sincosf(radians);

	*sine = result.sin;
	*cosine = result.cos;
}

/* (tier 2) shz_pow10f: 3.9% largest relative error (SH4ZAM's page), 0.33 dB */
float halo_dc_n152_pow10f(float x)
{
	return shz_pow10f(x);
}
#endif

#endif
