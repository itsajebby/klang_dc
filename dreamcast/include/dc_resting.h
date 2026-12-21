/*
DC_RESTING.H

Phase N39 (an internal note; N37's find 3, 1 and 2):
the tick's dead work.

- RESTING_SKIP (build.py --resting-skip): an object whose last update left
  its state as it found it, and whose block, lights and outside inputs are
  as that update left them, is not updated again (dc_resting.c).
- DARK_LIGHTS (build.py --dark-lights-skip): a light the renderer would
  colour black is not refreshed in the light partition (object_lights.c).
- UNIT_ILLUMINATION (build.py --unit-illumination-skip): units.c's
  ambient and self illumination, which only a debug print reads, are not
  computed.
- UNIT_VECTORS (build.py --unit-vectors-cache, small-wins' row 6): a unit
  whose six vectors are those unit_vectors_are_valid last found valid is
  not tested again (the answer is a function of the vectors).

Each is off in the default build. With --resting-ab the three are the
windows of the A/B disc (dc_bench.c).
*/

#ifndef __DC_RESTING_H
#define __DC_RESTING_H

#include "dc_bench.h"

#if defined(HALO_DC_RESTING_AB)
#define DC_RESTING_SKIP_BUILT 1
#define DC_DARK_LIGHTS_BUILT 1
#define DC_UNIT_ILLUMINATION_BUILT 1
#define DC_UNIT_VECTORS_BUILT 1
#define DC_UNIT_VECTORS_CACHE DC_AB3(DC_AB3_UNIT_VECTORS)
#define DC_RESTING_SKIP DC_AB3(DC_AB3_RESTING_SKIP)
#define DC_DARK_LIGHTS DC_AB3(DC_AB3_DARK_LIGHTS)
#define DC_UNIT_ILLUMINATION_SKIP DC_AB3(DC_AB3_UNIT_ILLUMINATION)
#else
#ifdef HALO_DC_RESTING_SKIP
#define DC_RESTING_SKIP_BUILT 1
#define DC_RESTING_SKIP 1
#endif
#ifdef HALO_DC_DARK_LIGHTS
#define DC_DARK_LIGHTS_BUILT 1
#define DC_DARK_LIGHTS 1
#endif
#ifdef HALO_DC_UNIT_ILLUMINATION_SKIP
#define DC_UNIT_ILLUMINATION_BUILT 1
#define DC_UNIT_ILLUMINATION_SKIP 1
#endif
#ifdef HALO_DC_UNIT_VECTORS_CACHE
#define DC_UNIT_VECTORS_BUILT 1
#define DC_UNIT_VECTORS_CACHE 1
#endif
#endif

/* phase W (an internal note, N107's design): TOUCH_MARKS (build.py --touch-marks) skips a resting
object that no getter reached since its record (objects.h, DC_OBJECT_TOUCH) without the digest of its block, the
rest of what the digest holds (the header, a weapon's tracked object, a device's groups, the lights) compared by a
digest of its own; TOUCH_BACKOFF (W2, --touch-backoff) does not digest, for a few ticks, an object whose updates
keep changing it (it is updated, as without the skip). With --touch-marks-ab both are the A/B program's windows */
#if defined(HALO_DC_TOUCH_MARKS_AB)
#define DC_TOUCH_MARKS_BUILT 1
#define DC_TOUCH_BACKOFF_BUILT 1
#define DC_TOUCH_MARKS_ON DC_AB3(DC_AB3_TOUCH_MARKS)
#define DC_TOUCH_BACKOFF_ON DC_AB3(DC_AB3_TOUCH_BACKOFF)
#else
#if defined(HALO_DC_TOUCH_MARKS)
#define DC_TOUCH_MARKS_BUILT 1
#define DC_TOUCH_MARKS_ON 1
#endif
#if defined(HALO_DC_PROBE_N162)
/* (PROBE N162: W2 by window, whatever the build's default) */
#define DC_TOUCH_BACKOFF_BUILT 1
#define DC_TOUCH_BACKOFF_ON DC_N162(DC_N162_BACKOFF)
#elif defined(HALO_DC_TOUCH_BACKOFF)
#define DC_TOUCH_BACKOFF_BUILT 1
#define DC_TOUCH_BACKOFF_ON 1
#endif
#endif

#if defined(HALO_DC_DIGEST_PREF)
#define DC_DIGEST_PREFETCH 1
#elif defined(HALO_DC_SMALL_WINS_7_AB)
#define DC_DIGEST_PREFETCH (DC_AB3(DC_AB3_DIGEST_PREFETCH) != 0)
#endif

#ifdef DC_RESTING_SKIP_BUILT
/* the digest of a block of words: four multiplicative accumulators over the
words in turn (each a chain of exclusive or and multiply, the four running
side by side so that the multiplier's latency is hidden: about 3 cycles a
word on the SH-4, against 10 for one chain with a shift) and a rotating
exclusive or. Words are compared as the bits they are */
#define DC_DIGEST_WORDS 5
#define DC_DIGEST_INIT(digest) do { (digest)[0] = 2166136261UL; (digest)[1] = 0x9E3779B9UL; (digest)[2] = 0x85EBCA6BUL; \
	(digest)[3] = 0xC2B2AE35UL; (digest)[4] = 0x27D4EB2FUL; } while (0)

static __inline void dc_digest_words(unsigned long digest[DC_DIGEST_WORDS], unsigned long const *w, unsigned long count)
{
	unsigned long a0 = digest[0], a1 = digest[1], a2 = digest[2], a3 = digest[3], b = digest[4];
#if defined(HALO_DC_DIGEST_PREF) || defined(HALO_DC_SMALL_WINS_7_AB)
	int prefetch = DC_DIGEST_PREFETCH;
#endif

	for (; count >= 4; count -= 4, w += 4)
	{
#if defined(HALO_DC_DIGEST_PREF) || defined(HALO_DC_SMALL_WINS_7_AB)
		/* (small-wins step 20, N58 A, --digest-prefetch: the block's lines asked for two ahead of the words
		digested; the digest itself is the same) */
		if (prefetch)
			__builtin_prefetch(w + 16);
#endif
		a0 = (a0 ^ w[0]) * 16777619UL;
		a1 = (a1 ^ w[1]) * 0x9E3779B1UL;
		a2 = (a2 ^ w[2]) * 0x85EBCA77UL;
		a3 = (a3 ^ w[3]) * 0xC2B2AE3DUL;
		b = (((b << 1) | (b >> 31)) ^ w[0]);
		b = (((b << 1) | (b >> 31)) ^ w[1]);
		b = (((b << 1) | (b >> 31)) ^ w[2]);
		b = (((b << 1) | (b >> 31)) ^ w[3]);
	}
	if (count > 0)
	{
		a0 = (a0 ^ w[0]) * 16777619UL;
		b = (((b << 1) | (b >> 31)) ^ w[0]);
		if (count > 1)
		{
			a1 = (a1 ^ w[1]) * 0x9E3779B1UL;
			b = (((b << 1) | (b >> 31)) ^ w[1]);
			if (count > 2)
			{
				a2 = (a2 ^ w[2]) * 0x85EBCA77UL;
				b = (((b << 1) | (b >> 31)) ^ w[2]);
			}
		}
	}
	digest[0] = a0;
	digest[1] = a1;
	digest[2] = a2;
	digest[3] = a3;
	digest[4] = b;
}

static __inline void dc_digest_word(unsigned long digest[DC_DIGEST_WORDS], unsigned long word)
{
	dc_digest_words(digest, &word, 1);
}

/* (the objects that may rest: item types, scenery; dc_resting.c) */
struct object_header_datum;
void dc_resting_reset(void); /* a new map: no object's record kept */
boolean dc_resting_before(long object_index, struct object_header_datum *header);
void dc_resting_after(long object_index);
/* objects.c: set when the update the record follows made the node matrices */
extern boolean dc_resting_nodes_made;
/* items.c: an item at rest reads nothing outside its block (the object it
rests on, a breakable surface) */
boolean item_resting_inputs_stable(long item_index);
/* object_lights.c: a light's datum (without its visit mark) and the
generation of its connection, mixed into a digest */
void light_resting_digest(long light_index, unsigned long digest[DC_DIGEST_WORDS]);
#ifdef HALO_DC_RESTING_FIXTURES
/* devices.c (phase N107): what a light fixture's or a control's update reads outside its block, its
power and position groups (each group's flags and value, or that it has none), mixed into a digest */
void device_resting_digest(long device_index, unsigned long digest[DC_DIGEST_WORDS]);
#endif
#ifdef HALO_DC_RESTING_CHECK
/* object_lights.c, the check's: every light's mark put aside and back; the
tables a light's connection is made of (light_connections, the light
partition's modification count, the epoch) hashed */
void light_resting_marks(boolean save_and_zero);
void light_resting_tables_digest(unsigned long digest[2]);
#endif
#endif

#ifdef DC_DARK_LIGHTS_BUILT
/* object_lights.c: the light would be coloured black by the renderer
(lights_preprocess_scene's test), from its object's function values now:
it is not refreshed in the partition. FALSE: refresh it as before */
boolean light_dark_skip(long light_index);
#ifdef HALO_DC_RESTING_CHECK
/* (the check: the lights left out and the ones the renderer then lit, a tick's) */
void light_dark_report(unsigned long counts[3]);
#endif
#endif

/* dc_resting.c, PROBE (phase N107, build.py --touch-census): an object at rest
reached through a getter since its record or its last skip (what a mark set by
every getter would make a digest of again); the getter's caller counted */
#if defined(HALO_DC_TOUCH_CENSUS) && defined(DC_RESTING_SKIP_BUILT)
void dc_touch_note(long object_index, void *caller);
void dc_touch_clear(long object_index);
#define DC_TOUCH(index) dc_touch_note((index), __builtin_return_address(0))
#else
#define DC_TOUCH(index) ((void)0)
#endif
/* (phase N107, the probe's --touch-peek: the readers audited as reading only, or writing only the
collision tests' visit mark, look an object up without the mark) */
#if defined(HALO_DC_TOUCH_PEEK)
#define DC_OBJECT_PEEK(index) ((struct object_datum *)object_header_get(index)->datum)
#else
#define DC_OBJECT_PEEK(index) object_get(index)
#endif

/* dc_resting.c: the bench line's (empty where nothing is built) */
void halo_dc_resting_report(void);

#endif /* __DC_RESTING_H */
