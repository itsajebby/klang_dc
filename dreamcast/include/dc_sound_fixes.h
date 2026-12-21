/* port: phase SND (an internal note): N145's four exact sound fixes, a switch each.

	build.py --sound-close-chains   HALO_DC_SOUND_CLOSE_CHAINS  C': D130's close rule only for a stream whose
	                                completion callback can still queue a packet (a chain)
	build.py --sound-gains-keep     HALO_DC_SOUND_GAINS_KEEP    B: a voice's gains kept by their inputs (N50's D), the
	                                AICA volume and pan kept by the gains they were made from, and the low pass the AICA
	                                never plays not made
	build.py --sound-active-walk    HALO_DC_SOUND_ACTIVE_WALK   A: the update (and the completions) walk the streams
	                                with packets or channels, in the list's order, not every stream
	build.py --sound-bridge-scan    HALO_DC_SOUND_BRIDGE_SCAN   D: bridge_write's nibble search as a scan of each
	                                sign's unimodal error

Each is exact (the same samples, the same voices): the same-ELF A/B (build.py --sound-fixes-ab,
HALO_DC_SOUND_FIXES_AB) builds all four's code and switches each at run time by dc_sound_fix_flags, one bit each, set
by dc_bench.c's windows. SND_x_BUILT: the code is compiled; SND_FIX_x: it runs. */
#ifndef DC_SOUND_FIXES_H
#define DC_SOUND_FIXES_H

enum
{
	DC_SOUND_FIX_C = 1u << 0,
	DC_SOUND_FIX_B = 1u << 1,
	DC_SOUND_FIX_A = 1u << 2,
	DC_SOUND_FIX_D = 1u << 3
};

#if defined(HALO_DC_SOUND_FIXES_AB) || defined(HALO_DC_PROBE_N162) /* (PROBE N162: main's defaults, C' cleared by a window) */
extern unsigned int dc_sound_fix_flags;
#define SND_C_BUILT 1
#define SND_B_BUILT 1
#define SND_A_BUILT 1
#define SND_D_BUILT 1
#define SND_FIX_C ((dc_sound_fix_flags & DC_SOUND_FIX_C) != 0)
#define SND_FIX_B ((dc_sound_fix_flags & DC_SOUND_FIX_B) != 0)
#define SND_FIX_A ((dc_sound_fix_flags & DC_SOUND_FIX_A) != 0)
#define SND_FIX_D ((dc_sound_fix_flags & DC_SOUND_FIX_D) != 0)
#else
#ifdef HALO_DC_SOUND_CLOSE_CHAINS
#define SND_C_BUILT 1
#define SND_FIX_C 1
#else
#define SND_FIX_C 0
#endif
#ifdef HALO_DC_SOUND_GAINS_KEEP
#define SND_B_BUILT 1
#define SND_FIX_B 1
#else
#define SND_FIX_B 0
#endif
#ifdef HALO_DC_SOUND_ACTIVE_WALK
#define SND_A_BUILT 1
#define SND_FIX_A 1
#else
#define SND_FIX_A 0
#endif
#ifdef HALO_DC_SOUND_BRIDGE_SCAN
#define SND_D_BUILT 1
#define SND_FIX_D 1
#else
#define SND_FIX_D 0
#endif
#endif

#endif
