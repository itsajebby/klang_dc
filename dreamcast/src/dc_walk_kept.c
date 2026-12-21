/*
DC_WALK_KEPT.C

A view's front walk of a structure meshlet wholly inside the view kept
(dc_walk_kept.h; N93, an internal note; build.py --walk-kept,
on by default since 2026-11-10, the project plan D87).

The slots: two ways a set, the set by the meshlet's address and the view.
A slot's mask words and runs are in a ring (the pool), written in turn: a
slot whose words the ring has gone round over since is gone (its start
more than the ring's size behind the ring's count).
*/

#if defined(HALO_DC_WALK_KEPT) || defined(HALO_DC_WALK_KEPT_AB)

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef HALO_DC_PROBE_WALK_KEPT_BANDS
#include <stdio.h>
#endif

#include "dc_walk_kept.h"
#include "dc_tag_tail.h"
#if defined(HALO_DC_ONE_NET_VIEWS_LEAN)
#include "dc_one_program.h"
#endif

/* (N93's counts: CTF at 4 views walks about 117 meshlets wholly inside a
view a frame, about 15 runs and 3 mask words each) */
/* port: (phase KS) two sizes. N93's, 256 sets of 2 ways and a ring of 4,096 words (16 KB), holds CTF at 4 views, a still
view. Sidewinder's worst views at 4 views walk about 470 meshlets inside a view a frame, 18 words each: against 512 ways
and 4,096 words 30% of the finds missed (the ring lapped, the way taken), and each keep (the room's corners, normals and
plane distances: about 8 walks) was copied 4.4 times before it was lost (Flycast, counted: 75k keeps in 469k finds).
Twice the sets and the ring: 96.6% copied, 3k keeps. --walk-kept-big takes the second; the A/B build holds both */
#define WALK_KEPT_SET_BITS_SMALL 8
#define WALK_KEPT_POOL_SMALL 4096     /* words (16 KB) */
#define WALK_KEPT_SET_BITS_BIG 9
#define WALK_KEPT_POOL_BIG 8192       /* words (32 KB) */
#define WALK_KEPT_RUNS 96       /* the most runs kept (N93: 41 seen) */
#define WALK_KEPT_POSITIONS 128 /* a meshlet's positions at most (the index byte's 7 bits) */
/* (a room under this is never kept: the eye almost on a triangle's plane) */
#define WALK_KEPT_ROOM_LEAST 0.01f
/* (a keep never copied makes the slot wait, doubled each time up to this
many walks, before it keeps again) */
#define WALK_KEPT_WAIT_MOST 8

struct dc_walk_kept_slot
{
	const void *meshlet;
	uint8_t view, word_count, wait, waited;
	uint16_t run_count;
	uint8_t used, referenced; /* referenced: copied since another meshlet last asked for its way (G1P) */
	uint32_t start;   /* its mask words, then its runs, in the pool from start (mod the pool) */
	float eye[3];
	float inverse[3]; /* 1 / (each axis's room x DC_WALK_KEPT_LIMIT) */
};

/* (one block of the map's arena a size, made at the first keep in a map at that size and freed with its blocks: 38 KB in
.bss pushed the dcload image into the fixed regions; the big size 79 KB) */
struct dc_walk_kept_tables
{
	uint32_t pool_pos; /* the words the ring has taken, mod 2^32 */
	uint32_t pool_words, sets, set_shift;
	struct dc_walk_kept_slot (*slot_table)[2];
	uint8_t *recent_way; /* the way last found or kept, by set */
	uint32_t *ring;
	float (*corner_floats)[3];
};
static struct dc_walk_kept_tables *tables[2], *store; /* (store: the size in use) */
#if defined(HALO_DC_WALK_KEPT_BIG) || defined(HALO_DC_WALK_KEPT_BIG_AB)
static unsigned selected = 1;
#else
static unsigned selected = 0;
#endif
#define slots (store->slot_table)
#define recent (store->recent_way)
#define pool (store->ring)
#define corners (store->corner_floats)
#define pool_count (store->pool_pos)
#define POOL_WORDS (store->pool_words)
unsigned long dc_walk_kept_counts[5];

#ifdef HALO_DC_PROBE_WALK_KEPT_BANDS
/* PROBE (phase KS, --probe-define HALO_DC_PROBE_WALK_KEPT_BANDS): finds, copies, the finds' misses by reason, keeps, waits and
refusals, by the meshlet's nearest point's band from the eye (0-10, 10-25, 25-50, 50-100, 100+ wu; set by the driver),
printed every 2048 asks */
unsigned dc_walk_kept_probe_band;
enum { PB_FINDS, PB_COPIES, PB_NO_SLOT, PB_LAPPED, PB_EYE, PB_MASK, PB_KEEPS, PB_WAITS, PB_REFUSED, PB_LATE, PB_COUNT };
static unsigned long probe_counts[5][PB_COUNT], probe_asks;
#define PROBE(what) (probe_counts[dc_walk_kept_probe_band][what]++)
static void probe_print(void)
{
	static const char *const names[PB_COUNT] = { "finds", "copies", "no_slot", "lapped", "eye", "mask", "keeps", "waits",
		"refused", "late" };
	unsigned long band, k;

	for (band = 0; band < 5; band++)
	{
		printf("walk-kept bands: band=%lu", band);
		for (k = 0; k < PB_COUNT; k++)
			printf(" %s=%lu", names[k], probe_counts[band][k]);
		printf("\n");
	}
}
#else
#define PROBE(what) ((void)0)
#endif

/* (a slot whose words the ring still holds: found, or worth keeping) */
static inline int slot_live(const struct dc_walk_kept_slot *slot)
{
	return slot->meshlet && pool_count - slot->start <= POOL_WORDS;
}

static inline unsigned long set_of(unsigned long view, const void *meshlet)
{
	return (((uint32_t)(uintptr_t)meshlet >> 4) * 2654435761u >> store->set_shift ^ (uint32_t)view * 67u) & (store->sets - 1);
}

/* (a mask word's bits that are triangles: the last word's past the last
triangle are not) */
static inline uint32_t mask_bits(unsigned long k, unsigned long words, unsigned long triangle_count)
{
	return k + 1 < words || !(triangle_count & 31) ? ~0u : (1u << (triangle_count & 31)) - 1;
}

/* (the tables of a size, made: NULL when the arena has no room) */
static struct dc_walk_kept_tables *tables_made(unsigned big)
{
	unsigned long sets = 1ul << (big ? WALK_KEPT_SET_BITS_BIG : WALK_KEPT_SET_BITS_SMALL),
		words = big ? WALK_KEPT_POOL_BIG : WALK_KEPT_POOL_SMALL;
	unsigned long slots_bytes = sets * 2 * sizeof(struct dc_walk_kept_slot), recent_bytes = (sets + 3) & ~3ul,
		pool_bytes = words * sizeof(uint32_t), corner_bytes = WALK_KEPT_POSITIONS * 3 * sizeof(float);
	uint8_t *bytes = dc_map_calloc(1, (sizeof(struct dc_walk_kept_tables) + 7) / 8 * 8 + slots_bytes + recent_bytes +
		pool_bytes + corner_bytes); /* (phase TB: the map's arena) */
	struct dc_walk_kept_tables *made = (struct dc_walk_kept_tables *)bytes;

	if (!bytes)
		return NULL;
	bytes += (sizeof(*made) + 7) / 8 * 8;
	made->sets = (uint32_t)sets;
	made->pool_words = (uint32_t)words;
	made->set_shift = 32 - (big ? WALK_KEPT_SET_BITS_BIG : WALK_KEPT_SET_BITS_SMALL);
	made->slot_table = (struct dc_walk_kept_slot (*)[2])bytes;
	made->recent_way = bytes + slots_bytes;
	made->ring = (uint32_t *)(bytes + slots_bytes + recent_bytes);
	made->corner_floats = (float (*)[3])(bytes + slots_bytes + recent_bytes + pool_bytes);
	tables[big != 0] = made;
	return made;
}

const struct dc_walk_kept_slot *dc_walk_kept_find(unsigned long view, const void *meshlet, const float eye[3],
	const uint32_t *mask, unsigned long triangle_count)
{
	unsigned long set, words = (triangle_count + 31) >> 5, k;
	const struct dc_walk_kept_slot *slot;
	const uint32_t *kept;

	if (!store)
		return NULL;
	set = set_of(view, meshlet);
	PROBE(PB_FINDS);
#ifdef HALO_DC_PROBE_WALK_KEPT_BANDS
	if (!(++probe_asks & 2047))
		probe_print();
#endif
	slot = &slots[set][0];
	if (slot->meshlet != meshlet || slot->view != view)
	{
		slot++;
		if (slot->meshlet != meshlet || slot->view != view)
		{
			PROBE(PB_NO_SLOT);
			return NULL;
		}
	}
	if (pool_count - slot->start > POOL_WORDS ||
		fabsf(eye[0] - slot->eye[0]) * slot->inverse[0] + fabsf(eye[1] - slot->eye[1]) * slot->inverse[1] +
		fabsf(eye[2] - slot->eye[2]) * slot->inverse[2] >= 1.0f)
	{
#ifdef HALO_DC_PROBE_WALK_KEPT_BANDS
		if (pool_count - slot->start > POOL_WORDS)
			PROBE(PB_LAPPED);
		else
			PROBE(PB_EYE);
#endif
		return NULL;
	}
	kept = &pool[slot->start & (POOL_WORDS - 1)];
	for (k = 0; k < words; k++)
	{
		if (((mask ? mask[k] : ~0u) & mask_bits(k, words, triangle_count)) != kept[k])
		{
			PROBE(PB_MASK);
			return NULL;
		}
	}
	recent[set] = (uint8_t)(slot - slots[set]);
	return slot;
}

unsigned long dc_walk_kept_copy(const struct dc_walk_kept_slot *slot, const uint8_t *bytes, struct dc_fk_run *runs)
{
	const uint32_t *kept = &pool[(slot->start + slot->word_count) & (POOL_WORDS - 1)];
	unsigned long count = slot->run_count, run;

	((struct dc_walk_kept_slot *)slot)->used = 1;
	((struct dc_walk_kept_slot *)slot)->referenced = 1;
	for (run = 0; run < count; run++)
	{
		uint32_t word = kept[run];

		runs[run].first = bytes + (word & 0xffff);
		runs[run].odd = (uint16_t)(word >> 16 & 1);
		runs[run].count = (uint16_t)(word >> 17);
	}
	dc_walk_kept_counts[0]++;
	PROBE(PB_COPIES);
	return count;
}

const float *dc_walk_kept_eye(const struct dc_walk_kept_slot *slot)
{
	return slot->eye;
}

/* the inverse of each axis's room from the shown triangles; 0: a room
under WALK_KEPT_ROOM_LEAST */
static int rooms(float inverse[3], const uint8_t *bytes, unsigned long index_count, const struct dc_fk_stage *staging,
	unsigned long positions, const uint32_t *mask, const float origin[3], float step, const float eye[3])
{
	float ox = origin[0] - eye[0], oy = origin[1] - eye[1], oz = origin[2] - eye[2];
	/* (each axis's least |N.(e - a)| / |N_axis| as the fraction num / den:
	no division a triangle; den 0 is no room found yet) */
	float num[3] = { 1.0f, 1.0f, 1.0f }, den[3] = { 0.0f, 0.0f, 0.0f };
	unsigned long index, k = 0, triangle = 0;
	int axis;

	for (index = 0; index < positions; index++)
	{
		const int16_t *q = (const int16_t *)staging[index].record;

		corners[index][0] = q[0] * step + ox;
		corners[index][1] = q[1] * step + oy;
		corners[index][2] = q[2] * step + oz;
	}
	while (k < index_count)
	{
		unsigned long begin = k, length, t;

		while (!(bytes[k] & 0x80) && k + 1 < index_count)
			k++;
		k++;
		length = k - begin;
		if (length < 3)
			continue;
		for (t = 0; t + 2 < length; t++, triangle++)
		{
			const float *a = corners[bytes[begin + t] & 0x7f], *b = corners[bytes[begin + t + 1] & 0x7f],
				*c = corners[bytes[begin + t + 2] & 0x7f];
			float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
			float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
			float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
			float distance = fabsf(nx * a[0] + ny * a[1] + nz * a[2]), n[3];

			if (mask && !(mask[triangle >> 5] >> (triangle & 31) & 1))
				continue;
			n[0] = fabsf(nx);
			n[1] = fabsf(ny);
			n[2] = fabsf(nz);
			for (axis = 0; axis < 3; axis++)
			{
				if (distance * den[axis] < num[axis] * n[axis])
				{
					num[axis] = distance;
					den[axis] = n[axis];
				}
			}
		}
	}
	for (axis = 0; axis < 3; axis++)
	{
		if (num[axis] < WALK_KEPT_ROOM_LEAST * den[axis])
			return 0;
		inverse[axis] = den[axis] / (num[axis] * DC_WALK_KEPT_LIMIT);
	}
	return 1;
}

void dc_walk_kept_store(unsigned long view, const void *meshlet, const float eye[3], const uint32_t *mask,
	unsigned long triangle_count, const struct dc_fk_run *runs, unsigned long run_count, const uint8_t *bytes,
	unsigned long index_count, const struct dc_fk_stage *staging, unsigned long positions, const float origin[3],
	float step)
{
	unsigned long set, words = (triangle_count + 31) >> 5, length = words + run_count, k;
	struct dc_walk_kept_slot *slot;
	uint32_t start, *kept;
	float inverse[3];
	int way;

#if defined(HALO_DC_ONE_NET_VIEWS_LEAN)
	/* port: (the one program, build.py --one-net-views-lean, COUNTED and OFF: the user has not approved it, phase OP1)
	nothing kept while a network mode is on, its store given back to the heap */
	if (HALO_DC_NET_ON())
	{
		dc_walk_kept_forget();
		return;
	}
#endif
	if (!store && !(store = tables_made(selected)))
		return;
	set = set_of(view, meshlet);
	if (run_count > WALK_KEPT_RUNS || positions > WALK_KEPT_POSITIONS || words > 8)
	{
		dc_walk_kept_counts[3]++;
		PROBE(PB_REFUSED);
		return;
	}
	/* (its own way, else a way gone (empty or lapped), else the one not found or kept last) */
	way = slots[set][0].meshlet == meshlet && slots[set][0].view == view ? 0 :
		slots[set][1].meshlet == meshlet && slots[set][1].view == view ? 1 :
		!slot_live(&slots[set][!recent[set]]) ? !recent[set] : !slot_live(&slots[set][recent[set]]) ? recent[set] :
		!recent[set];
	slot = &slots[set][way];
	/* port: (phase G1P) a way another meshlet holds that has been copied since it was last asked for is not taken
	(a second chance): it is asked again at this meshlet's next walk. Three or more meshlet-views of a set took
	each other's ways at every walk, and each keep costs more than the walk it saves (Boarding Action, 4 views,
	with G1's pieces, Flycast: of 101 finds a frame, 6.6 missed by eviction and 2.9 by the ring their keeps lapped) */
	if ((slot->meshlet != meshlet || slot->view != view) && slot_live(slot) && slot->referenced)
	{
		slot->referenced = 0;
		dc_walk_kept_counts[3]++;
		PROBE(PB_REFUSED);
		return;
	}
	if (slot->meshlet == meshlet && slot->view == view && !slot->used)
	{
		/* (its last keep never copied: wait, longer each time) */
		if (++slot->waited < slot->wait)
		{
			dc_walk_kept_counts[2]++;
			PROBE(PB_WAITS);
			return;
		}
		slot->wait = slot->wait ? (slot->wait * 2 > WALK_KEPT_WAIT_MOST ? WALK_KEPT_WAIT_MOST : slot->wait * 2) : 1;
	}
	else
		slot->wait = 0;
	slot->waited = 0;
	recent[set] = (uint8_t)way;
	if (!rooms(inverse, bytes, index_count, staging, positions, mask, origin, step, eye))
	{
		/* (kept as a slot that is never found: its back-off stands) */
		slot->meshlet = meshlet;
		slot->view = (uint8_t)view;
		slot->used = 0;
		slot->start = pool_count - POOL_WORDS - 1;
		dc_walk_kept_counts[3]++;
		PROBE(PB_REFUSED);
		return;
	}
	/* (a run of words that would wrap the ring starts its next lap) */
	start = pool_count;
	if ((start & (POOL_WORDS - 1)) + length > POOL_WORDS)
		start += POOL_WORDS - (start & (POOL_WORDS - 1));
	pool_count = start + length;
	kept = &pool[start & (POOL_WORDS - 1)];
	for (k = 0; k < words; k++)
		kept[k] = (mask ? mask[k] : ~0u) & mask_bits(k, words, triangle_count);
	for (k = 0; k < run_count; k++)
		kept[words + k] = (uint32_t)(runs[k].first - bytes) | (uint32_t)runs[k].odd << 16 | (uint32_t)runs[k].count << 17;
	slot->meshlet = meshlet;
	slot->view = (uint8_t)view;
	slot->word_count = (uint8_t)words;
	slot->run_count = (uint16_t)run_count;
	slot->used = 0;
	slot->referenced = 1;
	slot->start = start;
	memcpy(slot->eye, eye, sizeof(slot->eye));
	memcpy(slot->inverse, inverse, sizeof(slot->inverse));
	dc_walk_kept_counts[1]++;
	dc_walk_kept_counts[4] += length;
	PROBE(PB_KEEPS);
}

void dc_walk_kept_forget(void)
{
	unsigned size;

	for (size = 0; size < 2; size++)
	{
		dc_map_free(tables[size]);
		tables[size] = NULL;
	}
	store = NULL;
}

void dc_walk_kept_select(unsigned big)
{
	selected = big != 0;
	store = tables[selected];
}

#endif
