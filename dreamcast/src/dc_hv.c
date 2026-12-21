/*
DC_HV.C

Phase HV2 (an internal note; build.py --hv, --hv-ab): the visibility sets baked per cell
(an internal note section 5; FORMAT.md "HVIS"), read at load and looked up a view.

A view's eye is looked up once (again only when it moves): the cells of 0.5, 1 and 2 world units tried in that order, each
in its 4 x 4 x 4 block (inflated into a buffer of the view's own when the eye enters it: raw deflate, a 12-bit window, as
dc_save_vmu.c's saves), the cell's quarter mask tested for the eye's quarter cube. An eye in no baked quarter cube gets
NULL and the view draws as without. The set's bits are the converter's: bit n & 7 of byte n >> 3, 1 = may be drawn.
*/

#if defined(HALO_DC_HV) || defined(HALO_DC_HV_AB)

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zlib.h"

#include "dc_hv.h"
#ifdef HALO_DC_HV_PIECES
#include "dc_tag_tail.h"
#endif
#ifdef HALO_DC_HV_COUNTS
#include "dc_pvr.h"
#endif

#define HV_LEVELS 3
#define HV_WINDOW_BITS 12
/* (a section or block bigger than this is not read: the heap's room, Sidewinder's 192 KB budget the largest) */
#define HV_SECTION_MOST (256 * 1024)
#define HV_RAW_MOST (16 * 1024)
#define HV_HEADER_SIZE 32
#define HV_EXT_SIZE 32
#define HV_EXTENDED 0x80
#define HV_BLOCK_SIDE 4
/* (phase HV4: the clusters a view's set blocks, a bit each as the walk's own vectors: 256 clusters at most) */
#define HV_CLUSTER_WORDS 8

struct hv_block
{
	uint8_t level, cells;
	int16_t bx, by, bz;
	uint32_t offset, size;
};

/* a view's decoded block of a level: its key, and how it went (0 none yet, 1 whole, 2 not whole: not tried again) */
struct hv_cache
{
	int16_t key[3];
	uint8_t state;
	uint8_t *raw;
};

struct hv_view
{
	float eye[3];
	int have;
	const uint8_t *bits;
	/* (phase HV4's C1: the clusters the set hides, a bit each, made once a set: 1 = blocked; 0 words = not made) */
	uint32_t blocked[HV_CLUSTER_WORDS];
	int blocked_made;
	struct hv_cache cache[HV_LEVELS];
#ifdef HALO_DC_HV_COUNTS
	unsigned long frame;
#endif
};

static struct
{
	uint8_t *section;
	uint32_t size, meshlets, set_bytes, block_count, data_offset, raw_max, levels;
	/* (phase HV4: the bits a set holds after the meshlets', in order: clusters, statics, transparent units, the walk's) */
	uint32_t clusters, statics, units, vw, header_size;
	float size0;
	const struct hv_block *blocks;
	const uint8_t *data;
	int open, confirmed, z_open;
	z_stream z;
	uint8_t *pool;
	struct hv_view views[DC_HV_VIEWS];
	unsigned long inflated, bad;
} hv;

#ifdef HALO_DC_HV_PIECES
/* ---------- phase HPB (build.py --hv-pieces): HVPS, the sets a bit a G1 piece (FORMAT.md "HVPS")

HVIS's header, cells, blocks and raw blocks, a bit a piece; after the header the meshlets' count and the table of each
one's first piece bit; each block's entry carries its occupied slots, so a view inflates only the block that holds its eye's
cell, and only up to that cell, into one buffer of its own (the largest raw block). The section and the buffers are the map's
arena's (dc_map_malloc: the tag tail's room where it has some). */
#define HVP_SECTION_MOST (512 * 1024)
#define HVP_HEADER_SIZE 64

struct hvp_block
{
	uint8_t level, cells;
	int16_t bx, by, bz;
	uint32_t offset, size, occupied[2];
};

/* a view's eye, its set, and its buffer's block: its level and key, the bytes inflated (0 none, from the block's start) and
whether the block is bad (not tried again) */
struct hvp_view
{
	float eye[3];
	int have;
	const uint8_t *bits;
	int16_t key[3];
	uint8_t level, bad;
	uint32_t valid;
	uint8_t *raw;
};

static struct
{
	uint8_t *section;
	uint32_t size, pieces, set_bytes, block_count, data_offset, raw_max, levels, meshlets;
	float size0;
	const struct hvp_block *blocks;
	const uint8_t *data;
	const uint16_t *firsts;
	int open, confirmed;
	uint8_t *pool;
	struct hvp_view views[DC_HV_VIEWS];
	unsigned long inflated, bad;
} hvp;

unsigned long dc_hv_piece_counts[2];

static void hvp_close(void)
{
	dc_map_free(hvp.pool);
	dc_map_free(hvp.section);
	memset(&hvp, 0, sizeof(hvp));
	memset(dc_hv_piece_counts, 0, sizeof(dc_hv_piece_counts));
}

static void hvp_confirm(unsigned long total);
#endif

unsigned long dc_hv_dropped[2];
unsigned long dc_hv_clusters_seen[2];
unsigned long dc_hv_decal_counts[3];
int dc_hv_check_print;
#ifdef HALO_DC_HV_COUNTS
static struct { unsigned long first_frame, views_in, views_seen, dropped, vertices, inflated, cluster_views, cluster_total,
	piece_meshlets, pieces, piece_inflated; } told;
#endif

static uint32_t read_u32(const uint8_t *at)
{
	return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

int dc_hv_loaded(void)
{
	return hv.confirmed;
}

unsigned long dc_hv_meshlets(void)
{
	return hv.open ? hv.meshlets : 0;
}

void dc_hv_close(void)
{
#ifdef HALO_DC_HV_PIECES
	hvp_close();
#endif
	if (hv.z_open)
		inflateEnd(&hv.z);
	free(hv.pool);
	free(hv.section);
	memset(&hv, 0, sizeof(hv));
	memset(dc_hv_dropped, 0, sizeof(dc_hv_dropped));
#ifdef HALO_DC_HV_COUNTS
	memset(&told, 0, sizeof(told));
#endif
}

void dc_hv_open(void *section, uint32_t size)
{
	const uint8_t *bytes = (const uint8_t *)section;
	unsigned long index, cells = 0;
	uint32_t blocks_offset;

	dc_hv_close();
	if (!section || !size)
		return;
	hv.section = (uint8_t *)section;
	hv.size = size;
	if (size < HV_HEADER_SIZE || size > HV_SECTION_MOST)
	{
		printf("halo: hv: the section is %lu bytes: not read\n", (unsigned long)size);
		goto off;
	}
	hv.header_size = HV_HEADER_SIZE;
	hv.meshlets = read_u32(bytes);
	hv.set_bytes = read_u32(bytes + 4);
	hv.block_count = read_u32(bytes + 8);
	blocks_offset = read_u32(bytes + 12);
	hv.data_offset = read_u32(bytes + 16);
	hv.raw_max = read_u32(bytes + 20);
	{
		uint32_t word = read_u32(bytes + 24);

		memcpy(&hv.size0, &word, sizeof(word));
	}
	hv.levels = read_u32(bytes + 28);
	if (hv.levels & HV_EXTENDED)
	{
		/* (phase HV4: a second header, the counts of the bits after the meshlets') */
		if (size < HV_HEADER_SIZE + HV_EXT_SIZE)
		{
			printf("halo: hv: the section's extended header is cut short: not read\n");
			goto off;
		}
		hv.header_size = HV_HEADER_SIZE + HV_EXT_SIZE;
		hv.clusters = read_u32(bytes + 32);
		hv.statics = read_u32(bytes + 36);
		hv.units = read_u32(bytes + 40);
		hv.vw = read_u32(bytes + 44);
		hv.levels &= ~(uint32_t)HV_EXTENDED;
	}
	if (!hv.meshlets || hv.set_bytes != (hv.meshlets + hv.clusters + hv.statics + hv.units + hv.vw + 7) / 8 ||
		hv.vw > 1 || blocks_offset != hv.header_size ||
		hv.block_count > (size - hv.header_size) / sizeof(struct hv_block) ||
		hv.data_offset != blocks_offset + hv.block_count * sizeof(struct hv_block) || hv.data_offset > size ||
		hv.raw_max < 8 + hv.set_bytes + 8 || hv.raw_max > HV_RAW_MOST || !(hv.size0 > 0.0f && hv.size0 < 64.0f) ||
		!hv.levels || (hv.levels & ~((1u << HV_LEVELS) - 1)))
	{
		printf("halo: hv: the section's header is not one this reads (meshlets %lu, blocks %lu, raw_max %lu): not read\n",
			(unsigned long)hv.meshlets, (unsigned long)hv.block_count, (unsigned long)hv.raw_max);
		goto off;
	}
	hv.blocks = (const struct hv_block *)(bytes + blocks_offset);
	hv.data = bytes + hv.data_offset;
	/* (sorted by (level, bx, by, bz), each deflated block inside the data: checked once) */
	for (index = 0; index < hv.block_count; index++)
	{
		const struct hv_block *block = &hv.blocks[index];

		if (block->level >= HV_LEVELS || !block->cells || block->cells > 64 ||
			(unsigned long long)block->offset + block->size > size - hv.data_offset ||
			(index && !(hv.blocks[index - 1].level < block->level ||
				(hv.blocks[index - 1].level == block->level &&
					(hv.blocks[index - 1].bx < block->bx ||
						(hv.blocks[index - 1].bx == block->bx &&
							(hv.blocks[index - 1].by < block->by ||
								(hv.blocks[index - 1].by == block->by && hv.blocks[index - 1].bz < block->bz))))))))
		{
			printf("halo: hv: block %lu of the section is not in order or not whole: not read\n", index);
			goto off;
		}
		cells += block->cells;
	}
	memset(&hv.z, 0, sizeof(hv.z));
	if (inflateInit2(&hv.z, -HV_WINDOW_BITS) != Z_OK)
	{
		printf("halo: hv: the inflater did not start: not read\n");
		goto off;
	}
	hv.z_open = 1;
	hv.open = 1;
	/* (the section's blocks are sets, a block holds up to 64 cells': "sets" here are the blocks of cells) */
	printf("halo: hv: %lu cells, %lu sets, %lu bytes (%lu meshlets, levels %lu; extras: %lu clusters, %lu statics, %lu units, "
		"%lu walk)\n", cells, (unsigned long)hv.block_count, (unsigned long)size, (unsigned long)hv.meshlets,
		(unsigned long)hv.levels, (unsigned long)hv.clusters, (unsigned long)hv.statics, (unsigned long)hv.units,
		(unsigned long)hv.vw);
	return;
off:
	free(hv.section);
	memset(&hv, 0, sizeof(hv));
}

/* the game's structure meshlets, counted by the driver once the BSP is up: the section's numbering holds only if they are as
many; the views' buffers are made then */
void dc_hv_blocks_total(unsigned long total, unsigned long blocks)
{
	unsigned long bytes;

	if (!hv.open || hv.confirmed)
		return;
	if (total != hv.meshlets)
	{
		printf("halo: hv: the map's %lu structure meshlets in %lu blocks are not the section's %lu: off for the map\n", total,
			blocks, (unsigned long)hv.meshlets);
		return;
	}
	bytes = (unsigned long)DC_HV_VIEWS * HV_LEVELS * ((hv.raw_max + 7) & ~7UL);
	hv.pool = (uint8_t *)malloc(bytes);
	if (!hv.pool)
	{
		printf("halo: hv: no room for the views' buffers (%lu bytes): off for the map\n", bytes);
		return;
	}
	{
		unsigned long view, level, step = (hv.raw_max + 7) & ~7UL;

		for (view = 0; view < DC_HV_VIEWS; view++)
			for (level = 0; level < HV_LEVELS; level++)
				hv.views[view].cache[level].raw = hv.pool + (view * HV_LEVELS + level) * step;
	}
	hv.confirmed = 1;
	printf("halo: hv: on: %lu structure meshlets in %lu blocks, %lu bytes of buffers\n", total, blocks, bytes);
#ifdef HALO_DC_HV_PIECES
	hvp_confirm(total);
#endif
}

static int block_compare(const struct hv_block *block, int level, int bx, int by, int bz)
{
	if (block->level != level)
		return block->level < level ? -1 : 1;
	if (block->bx != bx)
		return block->bx < bx ? -1 : 1;
	if (block->by != by)
		return block->by < by ? -1 : 1;
	if (block->bz != bz)
		return block->bz < bz ? -1 : 1;
	return 0;
}

/* the view's decoded block of the level at (bx, by, bz): NULL when the section has none there, or it is not whole */
static const uint8_t *block_get(struct hv_view *view, int level, int bx, int by, int bz)
{
	struct hv_cache *cache = &view->cache[level];
	unsigned long low = 0, high = hv.block_count, expect;
	const struct hv_block *block = NULL;
	uint32_t occupied[2];
	int result;

	if (cache->state && cache->key[0] == bx && cache->key[1] == by && cache->key[2] == bz)
		return cache->state == 1 ? cache->raw : NULL;
	while (low < high)
	{
		unsigned long middle = (low + high) >> 1;
		int c = block_compare(&hv.blocks[middle], level, bx, by, bz);

		if (!c)
		{
			block = &hv.blocks[middle];
			break;
		}
		if (c < 0)
			low = middle + 1;
		else
			high = middle;
	}
	if (!block)
	{
		/* (a level's block the section lacks is not kept: the search is the cheaper) */
		return NULL;
	}
	cache->key[0] = (int16_t)bx;
	cache->key[1] = (int16_t)by;
	cache->key[2] = (int16_t)bz;
	cache->state = 2;
	inflateReset(&hv.z);
	hv.z.next_in = (Bytef *)(hv.data + block->offset);
	/* (zlib 1.1.3's raw inflate wants a byte past the end: the next block's, or the padding dc_dcmap.c reads after the
	section's last) */
	hv.z.avail_in = block->size + 1;
	hv.z.next_out = cache->raw;
	hv.z.avail_out = hv.raw_max;
	result = inflate(&hv.z, Z_FINISH);
	hv.inflated++;
	/* (whole: the end of the stream, 8 bytes of occupied slots, then a quarter mask and a set each: as the cells it names) */
	if (result != Z_STREAM_END || hv.z.total_out < 8)
	{
		hv.bad++;
		return NULL;
	}
	memcpy(occupied, cache->raw, sizeof(occupied));
	expect = 8 + (unsigned long)(__builtin_popcount(occupied[0]) + __builtin_popcount(occupied[1])) * (8 + hv.set_bytes);
	if (expect != hv.z.total_out || (unsigned)(__builtin_popcount(occupied[0]) + __builtin_popcount(occupied[1])) != block->cells)
	{
		hv.bad++;
		return NULL;
	}
	cache->state = 1;
	return cache->raw;
}

static const uint8_t *lookup(struct hv_view *view, const float eye[3])
{
	int level, c;

	/* (a position far outside any map, or not a number: no cell) */
	for (c = 0; c < 3; c++)
		if (!(fabsf(eye[c]) < 4096.0f))
			return NULL;
	for (level = HV_LEVELS - 1; level >= 0; level--)
	{
		float size, to_cell;
		int key[3], slot, index, quarter = 0;
		uint32_t occupied[2];
		const uint8_t *raw, *cell;

		if (!(hv.levels >> level & 1))
			continue;
		size = hv.size0 / (float)(1 << level);
		to_cell = 1.0f / size;
		for (c = 0; c < 3; c++)
			key[c] = (int)floorf(eye[c] * to_cell);
		raw = block_get(view, level, key[0] >> 2, key[1] >> 2, key[2] >> 2);
		if (!raw)
			continue;
		slot = (key[0] & 3) + 4 * (key[1] & 3) + 16 * (key[2] & 3);
		memcpy(occupied, raw, sizeof(occupied));
		if (!(occupied[slot >> 5] >> (slot & 31) & 1))
			continue;
		index = __builtin_popcount(occupied[0] & (slot >= 32 ? 0xffffffffu : (1u << slot) - 1u));
		if (slot >= 32)
			index += __builtin_popcount(occupied[1] & ((1u << (slot - 32)) - 1u));
		cell = raw + 8 + (unsigned long)index * (8 + hv.set_bytes);
		for (c = 0; c < 3; c++)
		{
			int q = (int)((eye[c] - (float)key[c] * size) * (4.0f * to_cell));

			quarter += (q < 0 ? 0 : q > 3 ? 3 : q) << (2 * c);
		}
		/* (the quarter cube's bit: the eye's in none that is baked draws as without, the finer levels not tried) */
		return (cell[quarter >> 3] >> (quarter & 7) & 1) ? cell + 8 : NULL;
	}
	return NULL;
}

const uint8_t *dc_hv_view(long view_index, const float eye[3])
{
	struct hv_view *view;

	if (!hv.confirmed || view_index < 0 || view_index >= DC_HV_VIEWS)
		return NULL;
	view = &hv.views[view_index];
	if (!view->have || memcmp(view->eye, eye, sizeof(view->eye)))
	{
		memcpy(view->eye, eye, sizeof(view->eye));
		view->have = 1;
		view->bits = lookup(view, eye);
		view->blocked_made = 0;
	}
#ifdef HALO_DC_HV_COUNTS
	{
		unsigned long frame = dc_pvr_frames();

		if (view->frame != frame + 1)
		{
			view->frame = frame + 1;
			told.views_seen++;
			told.views_in += view->bits != NULL;
		}
		if (!told.first_frame)
			told.first_frame = frame + 1;
		if (frame + 1 >= told.first_frame + 60)
		{
			printf("halo: hv: frames %lu-%lu: %lu of %lu views in a baked box, %lu meshlets dropped (%lu vertices), %lu blocks "
				"inflated (%lu not whole); %lu views walked, %lu clusters rendered; decals noted %lu, hidden draws %lu, always %lu\n", told.first_frame - 1, frame, told.views_in,
				told.views_seen, dc_hv_dropped[0] - told.dropped, dc_hv_dropped[1] - told.vertices, hv.inflated - told.inflated,
				hv.bad, dc_hv_clusters_seen[0] - told.cluster_views, dc_hv_clusters_seen[1] - told.cluster_total,
				dc_hv_decal_counts[0], dc_hv_decal_counts[1], dc_hv_decal_counts[2]);
#ifdef HALO_DC_HV_PIECES
			if (hvp.confirmed)
			{
				printf("halo: hv: pieces: %lu meshlets cut, %lu pieces cleared, %lu blocks inflated (%lu not whole)\n",
					dc_hv_piece_counts[0] - told.piece_meshlets, dc_hv_piece_counts[1] - told.pieces, hvp.inflated - told.piece_inflated,
					hvp.bad);
				told.piece_meshlets = dc_hv_piece_counts[0];
				told.pieces = dc_hv_piece_counts[1];
				told.piece_inflated = hvp.inflated;
			}
#endif
			told.cluster_views = dc_hv_clusters_seen[0];
			told.cluster_total = dc_hv_clusters_seen[1];
			told.first_frame = frame + 1;
			told.views_in = told.views_seen = 0;
			told.dropped = dc_hv_dropped[0];
			told.vertices = dc_hv_dropped[1];
			told.inflated = hv.inflated;
		}
	}
#endif
	return view->bits;
}

/* ---------- phase HV4's extras: the bits a set holds after the meshlets', by the eye's set

The set's bits run: the meshlets (hv.meshlets), the clusters, the statics, the transparent units, the walk's one. A cluster's,
a static's and a unit's bit is 1 = may be used, 0 = hidden from every eye of the cell; the walk's bit is 1 = walk (today's),
0 = the cell is walk-free. A set of a section without the extras answers "no information" (NULL, -1). */
static int set_bit(const uint8_t *bits, unsigned long index)
{
	return bits[index >> 3] >> (index & 7) & 1;
}

#if defined(HALO_DC_HV_CLUSTERS) || defined(HALO_DC_HV_OPEN_WALK)
const uint32_t *dc_hv_clusters_blocked(long view_index, const float eye[3])
{
	struct hv_view *view;
	unsigned long cluster;

	if (!hv.confirmed || !hv.clusters || hv.clusters > HV_CLUSTER_WORDS * 32 || !dc_hv_view(view_index, eye))
		return NULL;
	view = &hv.views[view_index];
	if (!view->blocked_made)
	{
		memset(view->blocked, 0, sizeof(view->blocked));
		for (cluster = 0; cluster < hv.clusters; cluster++)
			if (!set_bit(view->bits, hv.meshlets + cluster))
				view->blocked[cluster >> 5] |= 1u << (cluster & 31);
		view->blocked_made = 1;
	}
	return view->blocked;
}
#endif

#ifdef HALO_DC_HV_PIECES
void dc_hv_pieces_open(void *section, uint32_t size)
{
	const uint8_t *bytes = (const uint8_t *)section;
	uint32_t blocks_offset, firsts_offset;
	unsigned long index, cells = 0;

	hvp_close();
	if (!section || !size)
		return;
	hvp.section = (uint8_t *)section;
	hvp.size = size;
	/* (beside HVIS's sets only: their meshlets are its numbering, and the inflater is theirs) */
	if (!hv.open || !hv.z_open)
	{
		printf("halo: hv: the piece section without the map's sets: not read\n");
		goto off;
	}
	if (size < HVP_HEADER_SIZE || size > HVP_SECTION_MOST)
	{
		printf("halo: hv: the piece section is %lu bytes: not read\n", (unsigned long)size);
		goto off;
	}
	hvp.pieces = read_u32(bytes);
	hvp.set_bytes = read_u32(bytes + 4);
	hvp.block_count = read_u32(bytes + 8);
	blocks_offset = read_u32(bytes + 12);
	hvp.data_offset = read_u32(bytes + 16);
	hvp.raw_max = read_u32(bytes + 20);
	{
		uint32_t word = read_u32(bytes + 24);

		memcpy(&hvp.size0, &word, sizeof(word));
	}
	hvp.levels = read_u32(bytes + 28);
	hvp.meshlets = read_u32(bytes + 32);
	firsts_offset = read_u32(bytes + 36);
	if (!hvp.pieces || hvp.set_bytes != (hvp.pieces + 7) / 8 || firsts_offset != HVP_HEADER_SIZE || !hvp.meshlets ||
		hvp.meshlets > 0xFFFF || blocks_offset != ((firsts_offset + 2 * (hvp.meshlets + 1) + 3) & ~3u) || blocks_offset > size ||
		hvp.block_count > (size - blocks_offset) / sizeof(struct hvp_block) ||
		hvp.data_offset != blocks_offset + hvp.block_count * sizeof(struct hvp_block) || hvp.data_offset > size ||
		hvp.raw_max < 8 + 8 + hvp.set_bytes || hvp.raw_max > HV_RAW_MOST || !(hvp.size0 > 0.0f && hvp.size0 < 64.0f) ||
		!hvp.levels || (hvp.levels & ~((1u << HV_LEVELS) - 1)))
	{
		printf("halo: hv: the piece section's header is not one this reads (pieces %lu, meshlets %lu, blocks %lu): not read\n",
			(unsigned long)hvp.pieces, (unsigned long)hvp.meshlets, (unsigned long)hvp.block_count);
		goto off;
	}
	hvp.firsts = (const uint16_t *)(bytes + firsts_offset);
	for (index = 0; index < hvp.meshlets; index++)
	{
		if (hvp.firsts[index + 1] < hvp.firsts[index] || hvp.firsts[index + 1] - hvp.firsts[index] > 32)
			break;
	}
	if (hvp.firsts[0] || index < hvp.meshlets || hvp.firsts[hvp.meshlets] != hvp.pieces)
	{
		printf("halo: hv: the piece section's meshlet table is not whole: not read\n");
		goto off;
	}
	hvp.blocks = (const struct hvp_block *)(bytes + blocks_offset);
	hvp.data = bytes + hvp.data_offset;
	for (index = 0; index < hvp.block_count; index++)
	{
		const struct hvp_block *block = &hvp.blocks[index];
		const struct hvp_block *before = index ? &hvp.blocks[index - 1] : NULL;

		if (block->level >= HV_LEVELS || !block->cells || block->cells > 64 ||
			(unsigned)(__builtin_popcount(block->occupied[0]) + __builtin_popcount(block->occupied[1])) != block->cells ||
			(unsigned long long)block->offset + block->size > size - hvp.data_offset ||
			(before && !(before->level < block->level || (before->level == block->level && (before->bx < block->bx ||
				(before->bx == block->bx && (before->by < block->by || (before->by == block->by && before->bz < block->bz))))))))
		{
			printf("halo: hv: block %lu of the piece section is not in order or not whole: not read\n", index);
			goto off;
		}
		cells += block->cells;
	}
	hvp.open = 1;
	printf("halo: hv: pieces: %lu cells, %lu blocks, %lu bytes (%lu pieces of %lu meshlets, levels %lu)\n", cells,
		(unsigned long)hvp.block_count, (unsigned long)size, (unsigned long)hvp.pieces, (unsigned long)hvp.meshlets,
		(unsigned long)hvp.levels);
	return;
off:
	dc_map_free(hvp.section);
	memset(&hvp, 0, sizeof(hvp));
}

/* (dc_hv_blocks_total, HVIS confirmed: the piece section's meshlets are HVIS's) a buffer a view, and 8 bytes past the last for
the driver's reads of a set's last bits */
static void hvp_confirm(unsigned long total)
{
	unsigned long bytes, view, step;

	if (!hvp.open || hvp.confirmed)
		return;
	if (total != hvp.meshlets)
	{
		printf("halo: hv: the piece section's %lu meshlets are not the map's %lu: pieces off for the map\n",
			(unsigned long)hvp.meshlets, total);
		return;
	}
	step = (hvp.raw_max + 7) & ~7UL;
	bytes = DC_HV_VIEWS * step + 8;
	hvp.pool = (uint8_t *)dc_map_malloc(bytes);
	if (!hvp.pool)
	{
		printf("halo: hv: no room for the piece section's buffers (%lu bytes): pieces off for the map\n", bytes);
		return;
	}
	for (view = 0; view < DC_HV_VIEWS; view++)
		hvp.views[view].raw = hvp.pool + view * step;
	hvp.confirmed = 1;
	printf("halo: hv: pieces on: %lu pieces, %lu bytes of buffers\n", (unsigned long)hvp.pieces, bytes);
}

const uint16_t *dc_hv_piece_firsts(void)
{
	return hvp.confirmed ? hvp.firsts : NULL;
}

static int hvp_block_compare(const struct hvp_block *block, int level, int bx, int by, int bz)
{
	if (block->level != level)
		return block->level < level ? -1 : 1;
	if (block->bx != bx)
		return block->bx < bx ? -1 : 1;
	if (block->by != by)
		return block->by < by ? -1 : 1;
	if (block->bz != bz)
		return block->bz < bz ? -1 : 1;
	return 0;
}

/* the view's set for the eye: the finest level's cell that holds it (by the blocks' occupied slots, none inflated), its block
inflated into the view's buffer up to that cell (again only for a cell past what it holds) */
static const uint8_t *hvp_lookup(struct hvp_view *view, const float eye[3])
{
	int level, c;

	for (c = 0; c < 3; c++)
		if (!(fabsf(eye[c]) < 4096.0f))
			return NULL;
	for (level = HV_LEVELS - 1; level >= 0; level--)
	{
		float size, to_cell;
		int key[3], bkey[3], slot, index, quarter = 0, result;
		unsigned long low = 0, high = hvp.block_count, need;
		const struct hvp_block *block = NULL;
		const uint8_t *cell;
		int same;

		if (!(hvp.levels >> level & 1))
			continue;
		size = hvp.size0 / (float)(1 << level);
		to_cell = 1.0f / size;
		for (c = 0; c < 3; c++)
		{
			key[c] = (int)floorf(eye[c] * to_cell);
			bkey[c] = key[c] >> 2;
		}
		while (low < high)
		{
			unsigned long middle = (low + high) >> 1;
			int compare = hvp_block_compare(&hvp.blocks[middle], level, bkey[0], bkey[1], bkey[2]);

			if (!compare)
			{
				block = &hvp.blocks[middle];
				break;
			}
			if (compare < 0)
				low = middle + 1;
			else
				high = middle;
		}
		if (!block)
			continue;
		slot = (key[0] & 3) + 4 * (key[1] & 3) + 16 * (key[2] & 3);
		if (!(block->occupied[slot >> 5] >> (slot & 31) & 1))
			continue;
		index = __builtin_popcount(block->occupied[0] & (slot >= 32 ? 0xffffffffu : (1u << slot) - 1u));
		if (slot >= 32)
			index += __builtin_popcount(block->occupied[1] & ((1u << (slot - 32)) - 1u));
		need = 8 + (unsigned long)(index + 1) * (8 + hvp.set_bytes);
		same = view->valid && view->level == level && view->key[0] == bkey[0] && view->key[1] == bkey[1] &&
			view->key[2] == bkey[2];
		if (same && view->bad)
			return NULL;
		if (!same || view->valid < need)
		{
			view->level = (uint8_t)level;
			view->key[0] = (int16_t)bkey[0];
			view->key[1] = (int16_t)bkey[1];
			view->key[2] = (int16_t)bkey[2];
			view->valid = 1;
			view->bad = 1;
			inflateReset(&hv.z);
			/* (zlib 1.1.3's raw inflate wants a byte past the end: the next block's, or the section's padding) */
			hv.z.next_in = (Bytef *)(hvp.data + block->offset);
			hv.z.avail_in = block->size + 1;
			hv.z.next_out = view->raw;
			hv.z.avail_out = need;
			result = inflate(&hv.z, Z_NO_FLUSH);
			hvp.inflated++;
			if ((result != Z_OK && result != Z_STREAM_END) || hv.z.total_out != need || memcmp(view->raw, block->occupied, 8))
			{
				hvp.bad++;
				return NULL;
			}
			view->valid = need;
			view->bad = 0;
		}
		cell = view->raw + 8 + (unsigned long)index * (8 + hvp.set_bytes);
		for (c = 0; c < 3; c++)
		{
			int q = (int)((eye[c] - (float)key[c] * size) * (4.0f * to_cell));

			quarter += (q < 0 ? 0 : q > 3 ? 3 : q) << (2 * c);
		}
		return (cell[quarter >> 3] >> (quarter & 7) & 1) ? cell + 8 : NULL;
	}
	return NULL;
}

const uint8_t *dc_hv_pieces_view(long view_index, const float eye[3])
{
	struct hvp_view *view;

	if (!hvp.confirmed || view_index < 0 || view_index >= DC_HV_VIEWS)
		return NULL;
	view = &hvp.views[view_index];
	if (!view->have || memcmp(view->eye, eye, sizeof(view->eye)))
	{
		memcpy(view->eye, eye, sizeof(view->eye));
		view->have = 1;
		view->bits = hvp_lookup(view, eye);
	}
	return view->bits;
}
#endif

#ifdef HALO_DC_HV_OPEN_WALK
/* (phase HV4's VW) the view's cell is walk-free: its set has the cluster bits and the walk's bit, and the walk's bit is clear */
int dc_hv_open_walk(long view_index, const float eye[3])
{
	if (!hv.confirmed || !hv.vw || !hv.clusters || !dc_hv_view(view_index, eye))
		return 0;
	return !set_bit(hv.views[view_index].bits, hv.meshlets + hv.clusters + hv.statics + hv.units);
}
#endif

#endif
