/*
DC_RESTING.C

Phase N39 (an internal note; N37's find 3,
an internal note section 5): an object that is at rest is
not updated.

An update of an object is a function of its block (its datum and the
blocks after it), of the game time, of the random sequence, and of a few
things outside it. For the types here, on the path of an object lying
still, it reads nothing else, and it writes nothing but the block. So when
an update left the object's state as it found it, drew no random number,
made the node matrices (they are made one tick in four for a resting
object: objects.c, object_node_matrices_deferred) and left the object's
lights as they were, the next update from the same state does the same,
and is not made. What that takes, all checked here:

- the block is as the update left it (a 64-bit digest of the block without
  the collision tests' visit mark and the renderer's slot, with the header's
  flags and cluster, and the datum of each of the object's lights without
  its mark, with the generation of its connection);
- the update's path reads no game time: the object's functions are
  constants (a type "one" or "zero", no wobble), a weapon was last fired
  more than a tick ago (weapon_export_function_values);
- the update's path reads nothing outside the block: an item is at rest,
  not on another object and not on a breakable surface (items.c), a weapon
  tracks nothing, a scenery object plays no animation, the object has no
  parent and no children, and the structure's bsp is the one recorded;
- what object_update does for every object, the garbage count, is done
  by objects.c.

The record is made after an update and holds the digest the update left.
The check build (--resting-check) makes the update anyway and compares the
whole game state, the random seed and the lights' tables with what they
were before it: 0 differences, the skip would have been exact.
*/

#include "cseries.h"
#include "dc_tick_wins.h" /* (phase OB-TICK) */
#include "objects/objects.h"
#include "objects/object_types.h"
#include "objects/object_definitions.h"
#include "objects/object_lights.h"
#include "items/items.h"
#include "items/weapons.h"
#include "objects/scenery.h"
#include "game/game.h"
#include "scenario/scenario.h"
#include "memory/data.h"
#include "tag_files/tag_files.h"
#include "models/model_animation_definitions.h"
#include "dc_resting.h"
#ifdef HALO_DC_PROBE_N166_REST
#include "units/bipeds.h" /* PROBE (phase N166) */
#endif

#include <stdio.h>
#include <string.h>

#ifdef DC_RESTING_SKIP_BUILT

extern struct data_array *object_header_data;

/* (the multiplayer discs keep the first 512 objects of the table: the
highest index in CTF at 4 views is 123) */
#define RESTING_COUNT 512

#ifdef HALO_DC_RESTING_FIXTURES
/* (phase N107, build.py --resting-fixtures) light fixtures and controls too: their update
(device_update, light_fixture_update, control_update) reads the block, the definition and the
device's two groups, which the digest holds (devices.c). Machines read the game time and the
bipeds near a door: not here */
#define RESTING_TYPES (FLAG(_object_type_weapon) | FLAG(_object_type_equipment) | \
	FLAG(_object_type_scenery) | FLAG(_object_type_sound_scenery) | \
	FLAG(_object_type_light_fixture) | FLAG(_object_type_control))
#else
#define RESTING_TYPES (FLAG(_object_type_weapon) | FLAG(_object_type_equipment) | \
	FLAG(_object_type_scenery) | FLAG(_object_type_sound_scenery))
#endif

/* the header's flags that are the object's, not the renderer's */
#ifdef HALO_DC_PROBE_N166_REST
/* PROBE (phase N166's B(a)): bodies are candidates too (object_may_rest admits a dead biped lying still) */
#define RESTING_TYPES_N166 (RESTING_TYPES | FLAG(_object_type_biped))
#else
#define RESTING_TYPES_N166 RESTING_TYPES
#endif

#ifdef HALO_DC_PROBE_N166_DIFF
unsigned long n166_before[1024];
long n166_before_index = -1;
#endif

#define HEADER_STATE_MASK ((byte)~FLAG(_object_header_visible_bit))

/* the block's words that are not state: the collision tests' visit mark
(objects.c, global_object_marker) and the renderer's slot */
#define MARK_WORD ((unsigned long)&((struct object_datum *)0)->object.magic_number / 4)
#define RENDER_WORD ((unsigned long)&((struct object_datum *)0)->object.cached_render_state_index / 4)

boolean dc_resting_nodes_made;

struct resting_record
{
	long object_index; /* NONE: none */
	unsigned long digest[DC_DIGEST_WORDS];
	short bsp_index;
	byte resting;
	byte never; /* its definition rules it out: only its update is made */
#ifdef DC_TOUCH_MARKS_BUILT
	/* (phase W) the digest of what the digest holds outside the block (object_outside_digest), folded */
	unsigned long outside[2];
#endif
#ifdef DC_TOUCH_BACKOFF_BUILT
	/* (phase W2) updates running that did not leave the object at rest, and the candidacies left before it is
	digested again (with resting FALSE) */
	byte unrested_run;
	byte backoff;
#endif
};

#ifdef DC_TOUCH_BACKOFF_BUILT
/* (W2) an object whose updates did not leave it at rest BACKOFF_AFTER times running is not digested, before or
after, for its next BACKOFF_TICKS updates: they are made, as without the skip, so it is exact whatever these are */
#define BACKOFF_AFTER 4
#define BACKOFF_TICKS 8
#endif

static struct resting_record records[RESTING_COUNT];
static boolean records_valid;

#ifdef HALO_DC_TOUCH_CENSUS
/* PROBE (phase N107): an object at rest reached through a getter since its record or its last skip */
static unsigned char touched[RESTING_COUNT];
#define TOUCHERS 48
static struct { unsigned long caller, tick, other; } touchers[TOUCHERS];
static struct
{
	unsigned long clean[NUMBER_OF_OBJECT_TYPES], dirty[NUMBER_OF_OBJECT_TYPES], violations[NUMBER_OF_OBJECT_TYPES];
	unsigned long digests_before, digests_after, words_before, words_after, touches_lost;
	unsigned long first_violation_definition, first_violation_type;
} touch;

void dc_touch_note(long object_index, void *caller)
{
	short a = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);
	int i;

	if (a < 0 || a >= RESTING_COUNT || touched[a] || records[a].object_index != object_index || !records[a].resting)
		return;
	touched[a] = 1;
	for (i = 0; i < TOUCHERS; i++)
	{
		if (touchers[i].caller == (unsigned long)caller || !touchers[i].caller)
		{
			touchers[i].caller = (unsigned long)caller;
			if (dc_bench_current_line() == DC_BENCH_LINE_TICK)
				touchers[i].tick++;
			else
				touchers[i].other++;
			return;
		}
	}
	touch.touches_lost++;
}

void dc_touch_clear(long object_index)
{
	short a = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);

	if (a >= 0 && a < RESTING_COUNT)
		touched[a] = 0;
}
#endif

/* the digest and the state of the update in progress */
static struct
{
	long object_index;
	unsigned long digest[DC_DIGEST_WORDS];
	unsigned long seed;
	boolean would_skip;
} pending = { NONE };

static struct
{
	unsigned long candidates[NUMBER_OF_OBJECT_TYPES];
	unsigned long skipped[NUMBER_OF_OBJECT_TYPES];
	unsigned long updated[NUMBER_OF_OBJECT_TYPES];
	unsigned long rested[NUMBER_OF_OBJECT_TYPES];
	/* (the update did not leave its state: the types' blocks, the seed, a light) */
	unsigned long changed[NUMBER_OF_OBJECT_TYPES];
	unsigned long drew[NUMBER_OF_OBJECT_TYPES];
	unsigned long not_eligible[NUMBER_OF_OBJECT_TYPES];
	unsigned long no_nodes[NUMBER_OF_OBJECT_TYPES];
	unsigned long never[NUMBER_OF_OBJECT_TYPES];
#ifdef DC_TOUCH_MARKS_BUILT
	/* (phase W) skipped on the marks; at rest but touched (to the digest); untouched but the outside differs */
	unsigned long touch_skipped[NUMBER_OF_OBJECT_TYPES], touch_marked[NUMBER_OF_OBJECT_TYPES],
		touch_outside[NUMBER_OF_OBJECT_TYPES], touch_checked;
#endif
#ifdef DC_TOUCH_BACKOFF_BUILT
	unsigned long backoff[NUMBER_OF_OBJECT_TYPES]; /* (W2) candidacies not digested */
#endif
	unsigned long checked, checked_whole, differs, differs_seed, differs_state, differs_lights, differs_block;
	unsigned long first_differs_page, first_differs_word, first_differs_type, first_before, first_after;
	long first_definition;
} counts;

#ifdef DC_TOUCH_MARKS_BUILT
/* port: phase RU, the resting census (an internal note): the skips the marks proved and the digests
made, since boot (the report's counts are cleared each report; this is read by the bench line, a delta each interval).
The marks' gain was undone for a month unseen (N182): bench.py's gate fails a fight whose skip share falls under its floor */
static unsigned long census_skips, census_digests, census_skips_seen, census_digests_seen;

void halo_dc_resting_census(unsigned long *skips, unsigned long *digests)
{
	*skips = census_skips - census_skips_seen;
	*digests = census_digests - census_digests_seen;
	census_skips_seen = census_skips;
	census_digests_seen = census_digests;
}
#endif

static void object_digest_outside(long object_index, struct object_header_datum const *header, unsigned long digest[DC_DIGEST_WORDS]);

static void object_digest(long object_index, struct object_header_datum const *header, unsigned long digest[DC_DIGEST_WORDS])
{
	unsigned long const *w = (unsigned long const *)header->datum;
	unsigned long words = header->data_size > 0 ? (unsigned long)header->data_size / 4 : 0;
	unsigned long head[2];

#if defined(HALO_DC_DIGEST_PREF) || defined(HALO_DC_SMALL_WINS_7_AB)
	if (DC_DIGEST_PREFETCH)
	{
		__builtin_prefetch(w);
		__builtin_prefetch(w + 8);
	}
#endif
	DC_DIGEST_INIT(digest);
	head[0] = (unsigned long)object_index;
	head[1] = (unsigned long)(header->flags & HEADER_STATE_MASK) | ((unsigned long)(unsigned short)header->cluster_index << 8);
	dc_digest_words(digest, head, 2);
	if (words > RENDER_WORD)
	{
		dc_digest_words(digest, w, MARK_WORD);
		dc_digest_words(digest, w + MARK_WORD + 1, RENDER_WORD - MARK_WORD - 1);
		dc_digest_words(digest, w + RENDER_WORD + 1, words - RENDER_WORD - 1);
	}
	else
	{
		dc_digest_words(digest, w, words);
	}
	object_digest_outside(object_index, header, digest);
}

/* what the digest holds outside the block (after the header's words): a weapon's tracked object, a device's
groups, the object's lights */
static void object_digest_outside(long object_index, struct object_header_datum const *header, unsigned long digest[DC_DIGEST_WORDS])
{
	struct object_datum const *object = header->datum;

	if (header->type == _object_type_weapon)
	{
		/* weapon_update reads whether the object a weapon tracks is there (and, if not, forgets it) */
		long tracked = ((struct weapon_datum const *)object)->weapon.tracked_object_index;

		dc_digest_word(digest, tracked == NONE ? 2UL : (object_try_and_peek(tracked) != NULL ? 1UL : 0UL)); /* (phase W: reads) */
	}
#ifdef HALO_DC_RESTING_FIXTURES
	if (header->type == _object_type_light_fixture || header->type == _object_type_control)
		device_resting_digest(object_index, digest);
#endif
	if (TEST_FLAG(object->object.flags, _object_has_attached_lights_bit))
	{
		short i;
		short count = MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT;

#ifdef DC_TICK_OB_BUILT
		/* port: (phase OB-TICK, build.py --outside-bound; N211's OB, an internal note section 4) only the attachments the
		definition made, the bound every game loop over them keeps (attachments_new, object_set_position, attachments_delete); the
		slots past it hold what the block's memory held before, here a light of another object's (a grenade's, a muzzle flash's),
		whose every move made this object's digest differ and its update run every tick. The update never reads those slots, so the
		digest then covers what the update reads: exact */
		if (DC_TICK_OB())
		{
			struct object_definition const *definition = object_definition_get(object->definition_index);

			count = (short)MIN(definition->object.attachments.count, MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT);
		}
#endif
		for (i = 0; i < count; i++)
		{
			if (!object->object.attachment_types[i] && object->object.attachment_indices[i] != NONE)
				light_resting_digest(object->object.attachment_indices[i], digest);
		}
	}
}

#ifdef DC_TOUCH_MARKS_BUILT
/* (phase W) the header's words and what the digest holds outside the block, folded to two words: with the block
unchanged (no touch mark since the record) and these the same, object_digest is the same */
static void object_outside_digest(long object_index, struct object_header_datum const *header, unsigned long outside[2])
{
	unsigned long digest[DC_DIGEST_WORDS];
	unsigned long head[2];

	DC_DIGEST_INIT(digest);
	head[0] = (unsigned long)object_index;
	head[1] = (unsigned long)(header->flags & HEADER_STATE_MASK) | ((unsigned long)(unsigned short)header->cluster_index << 8);
	dc_digest_words(digest, head, 2);
	object_digest_outside(object_index, header, digest);
	outside[0] = digest[0] ^ (digest[2] * 0x9E3779B1UL);
	outside[1] = digest[1] ^ (digest[3] * 0x85EBCA77UL) ^ digest[4];
}
#endif

/* ---------- what is allowed to rest */

/* the object's update reads no game time: every function it computes is a
constant (periodic_function_evaluate's type "one" (0) or "zero" (1); the
wobble too, or none) */
static boolean definition_is_time_free(struct object_definition const *definition)
{
	short i, count = (short)MIN(definition->object.functions.count, NUMBER_OF_OUTGOING_OBJECT_FUNCTIONS);

	if (definition->object.functions.count > NUMBER_OF_OUTGOING_OBJECT_FUNCTIONS)
		return FALSE;
	for (i = 0; i < count; i++)
	{
		struct object_function_definition const *function = TAG_BLOCK_GET_ELEMENT(
			&definition->object.functions, i, struct object_function_definition);

		if (function->function_type < 0 || function->function_type > 1)
			return FALSE;
		if (function->wobble_magnitude != 0.0f && (function->wobble_function_type < 0 || function->wobble_function_type > 1))
			return FALSE;
	}
	return TRUE;
}

#ifdef HALO_DC_PROBE_KINDS
/* PROBE (phase G2, dc_kinds_probe.c): why an object's look reads the game's time: 1 a function of its definition
reads it (definition_is_time_free), 2 it animates automatically, 4 its graph has overlays, 8 a scenery's animation
is playing; 0 none */
int dc_resting_animates(long object_index)
{
	struct object_datum const *object = object_peek(object_index);
	struct object_definition const *definition = object_definition_get(object->definition_index);
	int why = 0;

	if (!definition || !definition_is_time_free(definition))
		why |= 1;
	if (TEST_FLAG(object->object.flags, _object_animates_automatically_bit))
		why |= 2;
	if (definition && definition->object.animation_graph.index != NONE &&
		animation_graph_definition_get(definition->object.animation_graph.index)->object_overlays.count > 0)
		why |= 4;
	if (object->object.type == _object_type_scenery && TEST_FLAG(((struct scenery_datum const *)object)->flags, 0))
		why |= 8;
	return why;
}
#endif

/* (why an object may not rest, counted by type: the bench line) */
enum
{
	_reason_header, _reason_family, _reason_interpolating, _reason_functions, _reason_tracking, _reason_fired,
	_reason_not_at_rest, _reason_inputs, _reason_animation, NUMBER_OF_REASONS
};
static unsigned long reasons[NUMBER_OF_OBJECT_TYPES][NUMBER_OF_REASONS];
/* (a refusal that is the definition's, not the state's, is final: the object's digests are not made again) */
static boolean never_rests;
#define NOT(reason) (reasons[header->type][reason]++, never_rests = ((reason) == _reason_functions || (reason) == _reason_animation), FALSE)

static boolean object_may_rest(long object_index, struct object_header_datum const *header)
{
	struct object_datum *object = header->datum;
	struct object_definition const *definition;

	never_rests = FALSE;
#ifdef HALO_DC_PROBE_N166_REST
	/* PROBE (phase N166's B(a)): a body lying still after its relaxation, admitted; the definition's time checks are
	not made for it (--resting-check proves each would-skip update against the whole game state instead) */
	if (header->type == _object_type_biped)
	{
		struct biped_datum const *biped = (struct biped_datum const *)object;

		if (!TEST_FLAG(object->object.damage_flags, _object_dead_bit))
			return FALSE;
#ifdef HALO_DC_PROBE_N166_AB
		{
			extern unsigned int dc_n166_flags;

			if (!(dc_n166_flags & 1u))
				return FALSE;
		}
#endif
		if (!TEST_FLAG(header->flags, _object_header_active_bit) ||
			TEST_FLAG(header->flags, _object_header_being_created_bit) ||
			TEST_FLAG(header->flags, _object_header_being_deleted_bit) ||
			TEST_FLAG(header->flags, _object_header_do_not_update_bit))
			return NOT(_reason_header);
		if (object->object.parent_object_index != NONE || object->object.next_object_index != NONE ||
			object->object.first_child_object_index != NONE)
			return NOT(_reason_family);
		if (TEST_FLAG(biped->biped.flags, _biped_limp_body_physics_active_bit) &&
			biped->biped.limp_body_current_relaxation_iterations < biped->biped.limp_body_max_relaxation_iterations)
			return NOT(_reason_interpolating); /* (not final: it settles) */
		if (!TEST_FLAG(object->object.flags, _object_connected_to_map_bit) ||
			!TEST_FLAG(object->object.flags, _object_at_rest_bit))
			return NOT(_reason_not_at_rest);
		return TRUE;
	}
#endif
	if (!((1UL << header->type) & RESTING_TYPES_N166))
		return FALSE;
	if (!TEST_FLAG(header->flags, _object_header_active_bit) ||
		TEST_FLAG(header->flags, _object_header_being_created_bit) ||
		TEST_FLAG(header->flags, _object_header_being_deleted_bit) ||
		TEST_FLAG(header->flags, _object_header_do_not_update_bit))
		return NOT(_reason_header);
	if (object->object.parent_object_index != NONE || object->object.next_object_index != NONE ||
		object->object.first_child_object_index != NONE)
		return NOT(_reason_family);
	if (object->object.animation.interpolation_frame_count)
		return NOT(_reason_interpolating);
	definition = object_definition_get(object->definition_index);
#ifdef HALO_DC_PROBE_STATIC_LOOKS
	/* (the probe's static looks: a scenery's time stands at 0, objects.c) */
	if (header->type != _object_type_scenery)
	{
#endif
	if (!definition || !definition_is_time_free(definition))
		return NOT(_reason_functions);
	/* (the node matrices read the game time for an object that animates automatically, and for a graph's
	overlays in the scale mode: objects.c, OBJECT_FRAME_INDEX_GET) */
	if (TEST_FLAG(object->object.flags, _object_animates_automatically_bit))
		return NOT(_reason_animation);
	if (definition->object.animation_graph.index != NONE &&
		animation_graph_definition_get(definition->object.animation_graph.index)->object_overlays.count > 0)
		return NOT(_reason_animation);
#ifdef HALO_DC_PROBE_STATIC_LOOKS
	}
#endif
	switch (header->type)
	{
	case _object_type_weapon:
	{
		struct weapon_datum const *weapon = (struct weapon_datum const *)object;

		/* (a tracked object, even the 0 a weapon is made with, is read for being there: object_digest) */
		if (!(game_time_get() - weapon->weapon.game_time_last_fired > 1))
			return NOT(_reason_fired);
		/* (and the item below) */
	}
	/* fall through */
	case _object_type_equipment:
		if (!TEST_FLAG(object->object.flags, _object_connected_to_map_bit) ||
			!TEST_FLAG(object->object.flags, _object_at_rest_bit))
			return NOT(_reason_not_at_rest);
		return item_resting_inputs_stable(object_index) ? TRUE : NOT(_reason_inputs);
	case _object_type_scenery:
		return !TEST_FLAG(((struct scenery_datum const *)object)->flags, 0) ? TRUE : NOT(_reason_animation); /* (no animation playing) */
	case _object_type_sound_scenery:
		return TRUE;
#ifdef HALO_DC_RESTING_FIXTURES
	case _object_type_light_fixture:
	case _object_type_control:
		return TRUE;
#endif
	}
	return FALSE;
}

/* ---------- the check: the whole game state, around an update */

#ifdef HALO_DC_RESTING_CHECK

/* (the whole game state is hashed around one would-skip update in this many: it is a few million
instructions, and a block, the seed and the lights' tables are compared around every one) */
#define RESTING_CHECK_EVERY 16
#define PAGE_SIZE 4096
#define PAGES (HALO_PORT_GAME_STATE_CPU_SIZE / PAGE_SIZE)

static struct
{
	unsigned long page[PAGES];
	unsigned long seed;
	unsigned long lights[2];
	unsigned long saved[RESTING_COUNT][2];
	byte saved_valid[RESTING_COUNT];
	boolean taken, whole;
} before_state;

static unsigned long after_page[PAGES];

/* the words that are not state, put aside: every object's mark and slot */
static void marks_save_zero(void)
{
	struct object_header_datum *header = (struct object_header_datum *)object_header_data->data;
	short i, count = object_header_data->count;

	for (i = 0; i < count && i < RESTING_COUNT; i++, header++)
	{
		before_state.saved_valid[i] = FALSE;
		if (header->identifier && header->datum && header->data_size > (short)(RENDER_WORD * 4))
		{
			unsigned long *w = (unsigned long *)header->datum;

			before_state.saved[i][0] = w[MARK_WORD];
			before_state.saved[i][1] = w[RENDER_WORD];
			w[MARK_WORD] = 0;
			w[RENDER_WORD] = 0;
			before_state.saved_valid[i] = TRUE;
		}
	}
	light_resting_marks(TRUE);
}

static void marks_restore(void)
{
	struct object_header_datum *header = (struct object_header_datum *)object_header_data->data;
	short i, count = object_header_data->count;

	for (i = 0; i < count && i < RESTING_COUNT; i++, header++)
	{
		if (before_state.saved_valid[i] && header->identifier && header->datum)
		{
			unsigned long *w = (unsigned long *)header->datum;

			w[MARK_WORD] = before_state.saved[i][0];
			w[RENDER_WORD] = before_state.saved[i][1];
		}
	}
	light_resting_marks(FALSE);
}

/* (a sum and an exclusive or of the page's words, rotated: the interpreter
Flycast runs the check in reads about 40 million instructions a second) */
static void state_pages(unsigned long *pages)
{
	unsigned long const *w = (unsigned long const *)HALO_PORT_GAME_STATE_BASE_ADDRESS;
	unsigned long page, i;

	marks_save_zero();
	for (page = 0; page < PAGES; page++)
	{
		unsigned long sum = 0, mix = 0;
		unsigned long const *p = w + page * (PAGE_SIZE / 4);

		for (i = 0; i < PAGE_SIZE / 4; i++)
		{
			sum += p[i];
			mix = ((mix << 5) | (mix >> 27)) ^ p[i];
		}
		pages[page] = sum * 31UL + mix;
	}
	marks_restore();
}

/* the object's block before the update, to compare byte for byte */
static unsigned char block_copy[4096];
static unsigned long block_copy_size;
static unsigned long check_tick;

static void check_before(struct object_header_datum const *header)
{
	check_tick++;
	block_copy_size = header->data_size > 0 && (unsigned long)header->data_size <= sizeof(block_copy) ?
		(unsigned long)header->data_size : 0;
	if (block_copy_size)
		memcpy(block_copy, header->datum, block_copy_size);
	/* (the whole state one candidate in RESTING_CHECK_EVERY) */
	before_state.whole = (check_tick % RESTING_CHECK_EVERY) == 0;
	if (before_state.whole)
		state_pages(before_state.page);
	before_state.seed = *get_global_random_seed_address();
	before_state.lights[0] = before_state.lights[1] = 0;
	light_resting_tables_digest(before_state.lights);
	before_state.taken = TRUE;
}

static void check_after(long object_index, int type, struct object_header_datum const *header)
{
	unsigned long lights[2] = { 0, 0 };
	unsigned long page;
	boolean differs = FALSE;

	if (!before_state.taken)
		return;
	before_state.taken = FALSE;
	counts.checked++;
	if (block_copy_size && (unsigned long)header->data_size == block_copy_size)
	{
		unsigned long const *a = (unsigned long const *)block_copy;
		unsigned long const *b = (unsigned long const *)header->datum;
		unsigned long w;

		for (w = 0; w < block_copy_size / 4; w++)
		{
			if (a[w] != b[w] && w != MARK_WORD && w != RENDER_WORD)
			{
				counts.differs_block++;
				if (!counts.first_differs_word)
				{
					counts.first_differs_word = w;
					counts.first_differs_type = (unsigned long)type;
					counts.first_before = a[w];
					counts.first_after = b[w];
					counts.first_definition = ((struct object_datum const *)header->datum)->definition_index;
				}
				differs = TRUE;
				break;
			}
		}
	}
	else if (block_copy_size)
	{
		counts.differs_block++;
		differs = TRUE;
	}
	if (before_state.whole)
	{
		counts.checked_whole++;
		state_pages(after_page);
	}
	light_resting_tables_digest(lights);
	if (before_state.seed != *get_global_random_seed_address())
	{
		counts.differs_seed++;
		differs = TRUE;
	}
	if (lights[0] != before_state.lights[0] || lights[1] != before_state.lights[1])
	{
		counts.differs_lights++;
		differs = TRUE;
	}
	for (page = 0; before_state.whole && page < PAGES; page++)
	{
		if (after_page[page] != before_state.page[page])
		{
			if (!counts.differs_state)
			{
				counts.first_differs_page = page;
				counts.first_differs_type = (unsigned long)type;
			}
			counts.differs_state++;
			differs = TRUE;
		}
	}
	if (differs)
		counts.differs++;
	(void)object_index;
}

#endif /* HALO_DC_RESTING_CHECK */

/* ---------- phase W and W2 */

#ifdef DC_TOUCH_MARKS_BUILT
#define TOUCH_SLOT(absolute_index) ((absolute_index) & (DC_OBJECT_TOUCH_SLOTS - 1))
#endif

#ifdef HALO_DC_TOUCH_CHECK
/* (build.py --touch-check) a skip the marks proved: the digest made anyway must be the record's. A difference
stops the run */
static void touch_check(long object_index, struct object_header_datum const *header, struct resting_record const *record)
{
	unsigned long digest[DC_DIGEST_WORDS];

	object_digest(object_index, header, digest);
	counts.touch_checked++;
	if (memcmp(digest, record->digest, sizeof(digest)))
	{
		printf("halo: touch-check: FAILED: type %d %s (object %08lx): a skip the marks proved, its digest is not the "
			"record's (%lu checked)\n", (int)header->type,
			tag_get_name(((struct object_datum const *)header->datum)->definition_index), (unsigned long)object_index,
			counts.touch_checked);
		dc_assert_failed(TRUE);
		system_exit(-1);
	}
}
#endif

#ifdef DC_TOUCH_BACKOFF_BUILT
/* (W2) an update that did not leave the object at rest (counted), or that made no record either way (not
counted): the run kept in the record, and the backoff once it is long enough */
static void record_unrested(struct resting_record *record, long object_index, unsigned run, boolean counted)
{
	if (!DC_TOUCH_BACKOFF_ON)
		return;
	if (counted && run < 255)
		run++;
	if (!run)
		return;
	record->object_index = object_index;
	record->resting = FALSE;
	record->never = FALSE;
	record->unrested_run = (byte)run;
	record->backoff = run >= BACKOFF_AFTER ? BACKOFF_TICKS : 0;
}
#define UNRESTED(counted) record_unrested(record, object_index, run, (counted))
#else
#define UNRESTED(counted) ((void)0)
#endif

/* ---------- the loop's two calls */

void dc_resting_reset(void)
{
	short i;

	for (i = 0; i < RESTING_COUNT; i++)
		records[i].object_index = NONE;
	records_valid = TRUE;
	pending.object_index = NONE;
}

boolean dc_resting_before(long object_index, struct object_header_datum *header)
{
	struct resting_record *record;
	short absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);

	pending.object_index = NONE;
	dc_resting_nodes_made = FALSE;
	if (absolute_index >= RESTING_COUNT || !((1UL << header->type) & RESTING_TYPES_N166) ||
		!records_valid || TEST_FLAG(header->flags, _object_header_do_not_update_bit))
		return FALSE;
	counts.candidates[header->type]++;
	record = &records[absolute_index];
	if (record->object_index == object_index && record->never)
	{
		counts.never[header->type]++;
		return FALSE;
	}
#ifdef DC_TOUCH_BACKOFF_BUILT
	if (DC_TOUCH_BACKOFF_ON && record->object_index == object_index && record->backoff)
	{
		/* (W2) neither digest: the update is made, as without the skip */
		record->backoff--;
		counts.backoff[header->type]++;
		return FALSE;
	}
#endif
#ifdef DC_TOUCH_MARKS_BUILT
	if (record->object_index == object_index && record->resting)
	{
		if (dc_object_touched[TOUCH_SLOT(absolute_index)])
		{
			counts.touch_marked[header->type]++;
		}
		else if (DC_TOUCH_MARKS_ON && record->bsp_index == global_structure_bsp_index_get())
		{
			/* (phase W) nothing reached the block since its record: what the digest holds outside it decides */
			unsigned long outside[2];

			object_outside_digest(object_index, header, outside);
			if (outside[0] == record->outside[0] && outside[1] == record->outside[1])
			{
#ifdef HALO_DC_TOUCH_CHECK
				touch_check(object_index, header, record);
#endif
				dc_object_touched[TOUCH_SLOT(absolute_index)] = 0; /* (the outside's own lookups) */
				counts.skipped[header->type]++;
				counts.touch_skipped[header->type]++;
				census_skips++;
#ifdef HALO_DC_RESTING_CHECK
				/* (made anyway, and compared) */
				pending.object_index = object_index;
				pending.seed = *get_global_random_seed_address();
				check_before(header);
				pending.would_skip = TRUE;
				return FALSE;
#else
				return TRUE;
#endif
			}
			counts.touch_outside[header->type]++;
		}
	}
#endif
	pending.object_index = object_index;
	pending.would_skip = FALSE;
	pending.seed = *get_global_random_seed_address();
	object_digest(object_index, header, pending.digest);
#ifdef DC_TOUCH_MARKS_BUILT
	census_digests++;
#endif
#ifdef HALO_DC_PROBE_N166_DIFF
	/* PROBE (phase N166): a body's block kept before its update, to name the words the update changes */
	if (header->type == _object_type_biped && header->data_size <= 4096)
	{
		extern unsigned long n166_before[1024];
		extern long n166_before_index;

		memcpy(n166_before, header->datum, header->data_size);
		n166_before_index = object_index;
	}
#endif
#ifdef HALO_DC_TOUCH_CENSUS
	touch.digests_before++;
	touch.words_before += header->data_size > 0 ? (unsigned long)header->data_size / 4 : 0;
	if (record->object_index == object_index && record->resting)
	{
		boolean same = record->digest[0] == pending.digest[0] && record->digest[1] == pending.digest[1] &&
			record->digest[2] == pending.digest[2] && record->digest[3] == pending.digest[3] &&
			record->digest[4] == pending.digest[4] && record->bsp_index == global_structure_bsp_index_get();

		if (same && touched[absolute_index])
			touch.dirty[header->type]++;
		else if (same)
			touch.clean[header->type]++;
		else if (!touched[absolute_index] && !touch.violations[header->type]++ && !touch.first_violation_definition)
		{
			touch.first_violation_definition = (unsigned long)((struct object_datum const *)header->datum)->definition_index;
			touch.first_violation_type = header->type;
		}
	}
#endif
	if (record->object_index == object_index && record->resting &&
		record->digest[0] == pending.digest[0] && record->digest[1] == pending.digest[1] &&
		record->digest[2] == pending.digest[2] && record->digest[3] == pending.digest[3] &&
		record->digest[4] == pending.digest[4] && record->bsp_index == global_structure_bsp_index_get())
	{
#ifdef DC_TOUCH_MARKS_BUILT
		/* (phase W) the block is the record's again: marks from here */
		dc_object_touched[TOUCH_SLOT(absolute_index)] = 0;
#endif
#ifdef HALO_DC_RESTING_CHECK
		/* (made anyway, and compared) */
		check_before(header);
		pending.would_skip = TRUE;
		counts.skipped[header->type]++;
		return FALSE;
#else
		counts.skipped[header->type]++;
		return TRUE;
#endif
	}
	return FALSE;
}

void dc_resting_after(long object_index)
{
	struct object_header_datum *header;
	struct resting_record *record;
	unsigned long digest[DC_DIGEST_WORDS];
	short absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);
	int type;
	boolean rested;
#ifdef DC_TOUCH_BACKOFF_BUILT
	unsigned run;
#endif

	if (pending.object_index != object_index)
		return;
	pending.object_index = NONE;
	header = (struct object_header_datum *)datum_try_and_get(object_header_data, object_index);
	if (!header)
	{
		records[absolute_index].object_index = NONE;
		return;
	}
	type = header->type;
#ifdef HALO_DC_RESTING_CHECK
	if (pending.would_skip)
	{
		check_after(object_index, type, header);
#ifdef DC_TOUCH_MARKS_BUILT
		dc_object_touched[TOUCH_SLOT(absolute_index)] = 0; /* (the update the check made left it: check_after says) */
#endif
		return;
	}
#endif
	counts.updated[type]++;
	record = &records[absolute_index];
#ifdef DC_TOUCH_BACKOFF_BUILT
	run = record->object_index == object_index ? record->unrested_run : 0;
	record->backoff = 0;
#endif
	record->object_index = NONE;
	record->never = FALSE;
	if (!object_may_rest(object_index, header))
	{
		counts.not_eligible[type]++;
		if (never_rests)
		{
			record->object_index = object_index;
			record->never = TRUE;
			record->resting = FALSE;
			return;
		}
		UNRESTED(TRUE);
		return;
	}
	if (!dc_resting_nodes_made)
	{
		counts.no_nodes[type]++;
		UNRESTED(FALSE);
		return;
	}
	object_digest(object_index, header, digest);
#ifdef HALO_DC_TOUCH_CENSUS
	touch.digests_after++;
	touch.words_after += header->data_size > 0 ? (unsigned long)header->data_size / 4 : 0;
#endif
	rested = digest[0] == pending.digest[0] && digest[1] == pending.digest[1] && digest[2] == pending.digest[2] &&
		digest[3] == pending.digest[3] && digest[4] == pending.digest[4];
#ifdef HALO_DC_PROBE_N166_DIFF
	if (!rested && type == _object_type_biped && n166_before_index == object_index)
	{
		static int prints;
		unsigned long const *w = (unsigned long const *)header->datum;
		unsigned long i, n = (unsigned long)header->data_size / 4, shown = 0;

		if (prints < 40)
		{
			prints++;
			printf("n166-diff: tick=%ld size=%d", (long)game_time_get(), (int)header->data_size);
			for (i = 0; i < n && shown < 12; i++)
				if (w[i] != n166_before[i])
				{
					printf(" +%03lx:%08lx>%08lx", i * 4, n166_before[i], w[i]);
					shown++;
				}
			printf("\n");
		}
	}
#endif
	if (!rested)
	{
		counts.changed[type]++;
		UNRESTED(TRUE);
		return;
	}
	if (pending.seed != *get_global_random_seed_address())
	{
		counts.drew[type]++;
		UNRESTED(TRUE);
		return;
	}
	counts.rested[type]++;
	record->object_index = object_index;
	memcpy(record->digest, digest, sizeof(record->digest));
	record->bsp_index = global_structure_bsp_index_get();
	record->resting = TRUE;
#ifdef DC_TOUCH_BACKOFF_BUILT
	record->unrested_run = 0;
#endif
#ifdef DC_TOUCH_MARKS_BUILT
	/* (phase W) what is outside the block, and marks from here (after the outside's own lookups) */
	object_outside_digest(object_index, header, record->outside);
	dc_object_touched[TOUCH_SLOT(absolute_index)] = 0;
#endif
#ifdef HALO_DC_TOUCH_CENSUS
	touched[absolute_index] = 0;
#endif
}

#endif /* DC_RESTING_SKIP_BUILT */

/* ---------- the bench line */

#ifdef DC_RESTING_SKIP_BUILT
static const char *const type_names[NUMBER_OF_OBJECT_TYPES] = {
	"biped", "vehicle", "weapon", "equipment", "garbage", "projectile", "scenery", "machine", "control",
	"light_fixture", "placeholder", "sound_scenery"};
#endif

void halo_dc_resting_report(void)
{
#ifdef DC_RESTING_SKIP_BUILT
	int type;

	for (type = 0; type < NUMBER_OF_OBJECT_TYPES; type++)
	{
		if (!counts.candidates[type])
			continue;
		{
			int r;
			char text[96];
			int n = 0;

			for (r = 0; r < NUMBER_OF_REASONS; r++)
				n += sprintf(text + n, " %lu", reasons[type][r]);
			printf("resting: %s not-eligible by header,family,interpolating,functions,tracking,fired,not-at-rest,inputs,animation:%s\n",
				type_names[type], text);
			memset(reasons[type], 0, sizeof(reasons[type]));
		}
		printf("resting: %s candidates=%lu skipped=%lu updated=%lu rested=%lu changed=%lu drew=%lu not-eligible=%lu no-nodes=%lu never=%lu\n",
			type_names[type], counts.candidates[type], counts.skipped[type], counts.updated[type], counts.rested[type],
			counts.changed[type], counts.drew[type], counts.not_eligible[type], counts.no_nodes[type], counts.never[type]);
	}
#if defined(DC_TOUCH_MARKS_BUILT) || defined(DC_TOUCH_BACKOFF_BUILT)
	for (type = 0; type < NUMBER_OF_OBJECT_TYPES; type++)
	{
		unsigned long values[4] = { 0, 0, 0, 0 };

#ifdef DC_TOUCH_MARKS_BUILT
		values[0] = counts.touch_skipped[type];
		values[1] = counts.touch_marked[type];
		values[2] = counts.touch_outside[type];
#endif
#ifdef DC_TOUCH_BACKOFF_BUILT
		values[3] = counts.backoff[type];
#endif
		if (values[0] || values[1] || values[2] || values[3])
			printf("resting: touch %s marks-skipped=%lu marked=%lu outside-differs=%lu backoff=%lu\n", type_names[type],
				values[0], values[1], values[2], values[3]);
	}
#endif
#ifdef HALO_DC_TOUCH_CHECK
	printf("resting: touch-check checked=%lu differ=0\n", counts.touch_checked);
#endif
#ifdef HALO_DC_RESTING_CHECK
	if (counts.checked)
	{
		printf("resting: check compared=%lu whole-state=%lu differs=%lu (block=%lu seed=%lu lights=%lu state-pages=%lu; "
			"first: type %s block word %lu page %lu)\n",
			counts.checked, counts.checked_whole, counts.differs, counts.differs_block, counts.differs_seed,
			counts.differs_lights, counts.differs_state,
			counts.first_differs_type < NUMBER_OF_OBJECT_TYPES ? type_names[counts.first_differs_type] : "-",
			counts.first_differs_word, counts.first_differs_page);
		if (counts.differs_block)
			printf("resting: first block difference: %s word %lu (offset 0x%lx) %08lx -> %08lx\n",
				tag_get_name(counts.first_definition), counts.first_differs_word, counts.first_differs_word * 4,
				counts.first_before, counts.first_after);
	}
#endif
#ifdef HALO_DC_TOUCH_CENSUS
	{
		int i;

		for (type = 0; type < NUMBER_OF_OBJECT_TYPES; type++)
		{
			if (touch.clean[type] || touch.dirty[type] || touch.violations[type])
				printf("touch: %s clean=%lu dirty=%lu violations=%lu\n", type_names[type], touch.clean[type],
					touch.dirty[type], touch.violations[type]);
		}
		printf("touch: digests before=%lu (words %lu) after=%lu (words %lu) lost=%lu first-violation %s %s\n",
			touch.digests_before, touch.words_before, touch.digests_after, touch.words_after, touch.touches_lost,
			touch.first_violation_type < NUMBER_OF_OBJECT_TYPES ? type_names[touch.first_violation_type] : "-",
			touch.first_violation_definition ? tag_get_name((long)touch.first_violation_definition) : "-");
		for (i = 0; i < TOUCHERS && touchers[i].caller; i++)
			printf("touch: caller %08lx tick=%lu other=%lu\n", touchers[i].caller, touchers[i].tick, touchers[i].other);
		memset(&touch, 0, sizeof(touch));
		memset(touchers, 0, sizeof(touchers));
	}
#endif
	memset(&counts, 0, sizeof(counts));
#endif
#if defined(DC_DARK_LIGHTS_BUILT) && defined(HALO_DC_RESTING_CHECK)
	{
		unsigned long dark[3];

		light_dark_report(dark);
		if (dark[0] || dark[1] || dark[2])
			printf("resting: dark lights left-out=%lu wrong=%lu refreshed=%lu\n", dark[0], dark[1], dark[2]);
	}
#endif
}
