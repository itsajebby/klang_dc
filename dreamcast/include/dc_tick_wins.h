/* dc_tick_wins.h: phase OB-TICK's three exact tick fixes (an internal note; N211, an internal note
sections 4-5), each a switch in its own build.py option and, in the A/B build (--tick-small-wins-ab), a window bit read at run time:
  OB    --outside-bound       dc_resting.c: the resting digest's attached lights read up to the definition's count (the game's own loops'
                              bound), not every slot: the slots past it hold what the block's memory held before (another object's light)
  GE-L  --engine-item-peek    game_engine.c: the engine's per-item scan and purge read the items without the touch mark and write only
                              what differs; dc_despawn.c's tracked items found by a table of their absolute indices
  V     --verify-vectors-out  bipeds.c, units.c: the vector checks' bodies (a test and a log on failure) out, as the assertions are (D232)
DC_TICK_OB(), DC_TICK_GEL() and DC_TICK_V() are 1 where the switch is on: constants in a build with one switch, the window's bit in the
A/B build. The bits are DC_AB5's 3, 4, 5 and 7 (HV4's, which no build with this A/B reads). */
#ifndef DC_TICK_WINS_H
#define DC_TICK_WINS_H

#if defined(HALO_DC_TICK_AB)
#define DC_TICK_OB_BUILT 1
#define DC_TICK_GEL_BUILT 1
#define DC_TICK_V_BUILT 1
extern unsigned int dc_tick_ab; /* (dc_bench.c: the A/B window's bits) */
#define DC_TICK_OB() ((dc_tick_ab & (1u << 3)) != 0)
#define DC_TICK_GEL() ((dc_tick_ab & (1u << 4)) != 0)
#define DC_TICK_V() ((dc_tick_ab & (1u << 5)) != 0)
#else
#ifdef HALO_DC_OUTSIDE_BOUND
#define DC_TICK_OB_BUILT 1
#define DC_TICK_OB() 1
#endif
#ifdef HALO_DC_ENGINE_ITEM_PEEK
#define DC_TICK_GEL_BUILT 1
#define DC_TICK_GEL() 1
#endif
#ifdef HALO_DC_VERIFY_VECTORS_OUT
#define DC_TICK_V_BUILT 1
#define DC_TICK_V() 1
#endif
#endif

#endif
