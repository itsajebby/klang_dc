/*
DC_DCMAP.C

The Dreamcast map container's reader (dc_dcmap.h; the format is
dreamcast/tools/convert_map/FORMAT.md). Opening reads the header, the
section table, the bitmaps section's records and the sounds section's index
into main memory; a bitmap's texture is read from the disc into a 32-byte
aligned staging buffer when it is loaded, and copied into video memory by
the store queues (pvr_txr_load) or the TA's DMA; a sound's blob likewise
into sound RAM (spu_memload_dma), or into the caller's memory.
*/

#include "dc_dcmap.h"
#include "dc_pvr.h"

#include <kos.h>
#include <dc/pvr.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <malloc.h>
#include "dc_tag_tail.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef char dc_dcmap_bitmap_size_assert[sizeof(struct dc_dcmap_bitmap) == 32 ? 1 : -1];
typedef char dc_dcmap_sound_size_assert[sizeof(struct dc_dcmap_sound) == 32 ? 1 : -1];
typedef char dc_dcmap_sound_entry_size_assert[sizeof(struct dc_dcmap_sound_entry) == 16 ? 1 : -1];

#define HEADER_SIZE 32
#define SECTION_SIZE 32
#define MAXIMUM_SECTIONS 64
#define BITMAPS_HEADER_SIZE 32
#define ALIGNMENT 32
#define SECTION_BITMAPS 0x4D544942u /* "BITM" */
#define SECTION_SOUNDS 0x53444E53u /* "SNDS" */
#define SECTION_MATERIALS 0x4C54414Du /* "MATL" */
#define SECTION_HUD 0x41445548u /* "HUDA" */
#define SECTION_HVIS 0x53495648u /* "HVIS": the visibility sets (phase HV2) */
#define SECTION_HVPS 0x53505648u /* "HVPS": the visibility sets by piece (phase HPB) */
#define SECTION_STAMP 0x504D5453u /* "STMP": the map stamp (convert_map/stamp.py) */
#define SOUNDS_HEADER_SIZE 32
/* the blob's header (dc_aica_sound.h struct dc_aica_blob): its channel
data's offset and stride, and its rate */
#define BLOB_RATE 12
#define BLOB_CHANNEL_OFFSET 24
#define BLOB_CHANNEL_STRIDE 28
#define CONTAINER_MAGIC 0x504D4344u /* "DCMP" */

static uint32_t read_u32(const unsigned char *bytes)
{
	return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static int read_at(file_t file, uint32_t offset, void *buffer, size_t size)
{
	if (fs_seek(file, (off_t)offset, SEEK_SET) != (off_t)offset)
		return 0;
	return fs_read(file, buffer, size) == (ssize_t)size;
}

static unsigned long round_up(unsigned long value)
{
	return (value + ALIGNMENT - 1) & ~(unsigned long)(ALIGNMENT - 1);
}

int dc_dcmap_open(struct dc_dcmap *map, const char *path)
{
	return dc_dcmap_open_sections(map, path, DC_DCMAP_OPEN_BITMAPS | DC_DCMAP_OPEN_SOUNDS);
}

int dc_dcmap_open_sections(struct dc_dcmap *map, const char *path, unsigned wanted)
{
	unsigned char header[HEADER_SIZE];
	unsigned char bitmaps_header[BITMAPS_HEADER_SIZE];
	unsigned char *sections = NULL;
	uint32_t section_count, table_offset, index;
	uint32_t bitmaps_offset = 0, bitmaps_size = 0;
	uint32_t sounds_offset = 0, sounds_size = 0;
	uint32_t materials_offset = 0, materials_size = 0;
	uint32_t hud_offset = 0, hud_size = 0, hvis_offset = 0, hvis_size = 0, hvps_offset = 0, hvps_size = 0;
#ifdef HALO_DC_DCLOAD_STAMP
	uint32_t stamp_offset = 0;
#endif
	file_t file;

#ifdef HALO_DC_DCLOAD_PC_MAPS
	/* port: phase MF (build.py --dcload-pc-maps): the container from /pc/maps/ when the test brought one (dc_stub.c) */
	char pc_path[96];
	const char *halo_dc_scene_file(const char *path);

	snprintf(pc_path, sizeof(pc_path), "%s", halo_dc_scene_file(path));
	path = pc_path;
#endif
	memset(map, 0, sizeof(*map));
	map->file = (int)FILEHND_INVALID;
	file = fs_open(path, O_RDONLY);
	if (file == FILEHND_INVALID)
		return 0;
	map->file = (int)file;
	if (!read_at(file, 0, header, sizeof(header)) || read_u32(header) != CONTAINER_MAGIC ||
		(header[4] | header[5] << 8) != DC_DCMAP_VERSION_MAJOR)
	{
		printf("halo: %s is not a map container this reads\n", path);
		goto fail;
	}
	section_count = read_u32(header + 8);
	table_offset = read_u32(header + 12);
	map->file_size = read_u32(header + 16);
	map->tag_checksum = read_u32(header + 20);
	map->xbox_file_length = read_u32(header + 24);
	if (section_count > MAXIMUM_SECTIONS || fs_total(file) != (ssize_t)map->file_size)
	{
		printf("halo: %s: %lu sections, %lu bytes: not whole\n", path, (unsigned long)section_count,
			(unsigned long)fs_total(file));
		goto fail;
	}
	sections = malloc(section_count * SECTION_SIZE + 1);
	if (!sections || !read_at(file, table_offset, sections, section_count * SECTION_SIZE))
		goto fail;
	for (index = 0; index < section_count; index++)
	{
		const unsigned char *section = sections + index * SECTION_SIZE;

		if (read_u32(section) == SECTION_BITMAPS)
		{
			bitmaps_offset = read_u32(section + 8);
			bitmaps_size = read_u32(section + 12);
		}
		if (read_u32(section) == SECTION_SOUNDS)
		{
			sounds_offset = read_u32(section + 8);
			sounds_size = read_u32(section + 12);
		}
		if (read_u32(section) == SECTION_MATERIALS)
		{
			materials_offset = read_u32(section + 8);
			materials_size = read_u32(section + 12);
		}
		if (read_u32(section) == SECTION_HUD)
		{
			hud_offset = read_u32(section + 8);
			hud_size = read_u32(section + 12);
		}
		if (read_u32(section) == SECTION_HVIS)
		{
			hvis_offset = read_u32(section + 8);
			hvis_size = read_u32(section + 12);
		}
		if (read_u32(section) == SECTION_HVPS)
		{
			hvps_offset = read_u32(section + 8);
			hvps_size = read_u32(section + 12);
		}
#ifdef HALO_DC_DCLOAD_STAMP
		if (read_u32(section) == SECTION_STAMP && read_u32(section + 12) >= 32)
			stamp_offset = read_u32(section + 8);
#endif
	}
	free(sections);
	sections = NULL;
#ifdef HALO_DC_DCLOAD_STAMP
	{
		/* port: --dcload-stamp: the map must be the one this program was built for (dc_stub.c: a mismatch leaves for dcload) */
		void halo_dc_map_stamp_check(const char *path, const unsigned long *words);
		unsigned char stamp[32];
		unsigned long words[8];
		int word;

		if (stamp_offset && read_at(file, stamp_offset, stamp, sizeof(stamp)))
		{
			for (word = 0; word < 8; word++)
				words[word] = read_u32(stamp + word * 4);
			halo_dc_map_stamp_check(path, words);
		}
		else
			halo_dc_map_stamp_check(path, NULL);
	}
#endif
	/* (the indexes not asked for are not read: none) */
	if (!(wanted & DC_DCMAP_OPEN_SOUNDS))
		sounds_offset = 0;
	if (!(wanted & DC_DCMAP_OPEN_BITMAPS))
		bitmaps_offset = 0;
	if ((wanted & DC_DCMAP_OPEN_MATERIALS) && materials_offset && materials_size)
	{
		map->materials = dc_map_malloc(materials_size); /* port: (phase TB) the map's arena */
		if (!map->materials || !read_at(file, materials_offset, map->materials, materials_size))
			goto fail;
		map->materials_size = materials_size;
	}
	if ((wanted & DC_DCMAP_OPEN_HUD) && hud_offset && hud_size)
	{
		/* (32-byte aligned: the atlas's texels are copied to video memory by
		the store queues) */
		map->hud = memalign(32, hud_size);
		if (!map->hud || !read_at(file, hud_offset, map->hud, hud_size))
			goto fail;
		map->hud_size = hud_size;
	}
#ifdef HALO_DC_DCLOAD_PC_MAPS
	/* port: phase HV2 (the console A/B over dcload): a container with no HVIS takes the section's payload from
	/pc/maps/NAME.hvis when the test brought one (dcload_run.py --pc-map), so the A/B's maps are the disc's own and only the
	155 KB come from the Mac: a whole map from /pc is minutes of dcload round trips at the first frame (the guard's hang) */
	/* port: (phase HV4) a /pc side file also takes the place of the container's own HVIS: the disc's maps carry the meshlets' sets
	only (disc 280), and the extras' A/B brings a section with the extras */
	if (wanted & DC_DCMAP_OPEN_HVIS)
	{
		char side[96];
		const char *halo_dc_scene_file(const char *path);
		const char *base = strrchr(path, '/'), *dot = base ? strrchr(base, '.') : NULL;
		const char *found;
		file_t side_file;

		if (base && dot && dot - base < 60)
		{
			snprintf(side, sizeof(side), "/cd/maps%.*s.hvis", (int)(dot - base), base);
			found = halo_dc_scene_file(side);
			side_file = strncmp(found, "/pc/", 4) ? FILEHND_INVALID : fs_open(found, O_RDONLY);
			if (side_file != FILEHND_INVALID)
			{
				ssize_t total = fs_total(side_file);

				if (total > 0 && total <= 256 * 1024 && (map->hvis = calloc((size_t)total + 8, 1)) &&
					read_at(side_file, 0, map->hvis, (size_t)total))
				{
					map->hvis_size = (uint32_t)total;
					printf("halo: dcload: HVIS from %s (%lu bytes)\n", found, (unsigned long)total);
				}
				else
				{
					free(map->hvis);
					map->hvis = NULL;
				}
				fs_close(side_file);
			}
		}
	}
#endif
	if ((wanted & DC_DCMAP_OPEN_HVIS) && !map->hvis && hvis_offset && hvis_size && hvis_size <= (256 * 1024))
	{
		/* (the heap's, not the map's arena: dc_hv.c frees it; a zero byte after it, for the inflater) */
		map->hvis = calloc(hvis_size + 8, 1);
		if (!map->hvis || !read_at(file, hvis_offset, map->hvis, hvis_size))
			goto fail;
		map->hvis_size = hvis_size;
	}
	if ((wanted & DC_DCMAP_OPEN_HVPS) && hvps_offset && hvps_size && hvps_size <= (512 * 1024))
	{
		/* (phase HPB: the map's arena, where it has room; a zero byte after it, for the inflater) */
		map->hvps = dc_map_calloc(hvps_size + 8, 1);
		if (!map->hvps || !read_at(file, hvps_offset, map->hvps, hvps_size))
			goto fail;
		map->hvps_size = hvps_size;
	}
	if (sounds_offset)
	{
		unsigned char sounds_header[SOUNDS_HEADER_SIZE];
		uint32_t count, record_size, records_offset, index_offset, data_offset, data_size;

		if (sounds_size < SOUNDS_HEADER_SIZE || !read_at(file, sounds_offset, sounds_header, sizeof(sounds_header)))
			goto fail;
		count = read_u32(sounds_header);
		record_size = read_u32(sounds_header + 4);
		records_offset = read_u32(sounds_header + 8);
		index_offset = read_u32(sounds_header + 12);
		data_offset = read_u32(sounds_header + 16);
		data_size = read_u32(sounds_header + 20);
		if (record_size != sizeof(struct dc_dcmap_sound) ||
			records_offset + (unsigned long long)count * record_size > sounds_size ||
			index_offset + (unsigned long long)count * sizeof(struct dc_dcmap_sound_entry) > sounds_size ||
			data_offset + (unsigned long long)data_size > sounds_size || (sounds_offset + data_offset) % ALIGNMENT)
		{
			printf("halo: %s: its sounds section is not one this reads\n", path);
			goto fail;
		}
		map->sound_index = malloc(count * sizeof(struct dc_dcmap_sound_entry) + 1);
		if (!map->sound_index ||
			!read_at(file, sounds_offset + index_offset, map->sound_index, count * sizeof(struct dc_dcmap_sound_entry)))
		{
			goto fail;
		}
		map->sound_count = count;
		map->sound_records_offset = sounds_offset + records_offset;
		map->sound_data_offset = sounds_offset + data_offset;
		map->sound_data_size = data_size;
	}
	if (!bitmaps_offset)
		return 1; /* no bitmaps: an empty list */

	if (bitmaps_size < BITMAPS_HEADER_SIZE || !read_at(file, bitmaps_offset, bitmaps_header, sizeof(bitmaps_header)))
		goto fail;
	{
		uint32_t count = read_u32(bitmaps_header);
		uint32_t record_size = read_u32(bitmaps_header + 4);
		uint32_t records_offset = read_u32(bitmaps_header + 8);
		uint32_t data_offset = read_u32(bitmaps_header + 12);
		uint32_t data_size = read_u32(bitmaps_header + 16);

		if (record_size != sizeof(struct dc_dcmap_bitmap) ||
			records_offset + (unsigned long long)count * record_size > bitmaps_size ||
			data_offset + (unsigned long long)data_size > bitmaps_size || (bitmaps_offset + data_offset) % ALIGNMENT)
		{
			printf("halo: %s: its bitmaps section is not one this reads\n", path);
			goto fail;
		}
		map->bitmaps = dc_map_malloc(count * record_size + 1); /* port: (phase TB) the map's arena */
		if (!map->bitmaps || !read_at(file, bitmaps_offset + records_offset, map->bitmaps, count * record_size))
			goto fail;
		map->bitmap_count = count;
		map->bitmap_data_offset = bitmaps_offset + data_offset;
		map->bitmap_data_size = data_size;
	}
	return 1;

fail:
	free(sections);
	dc_dcmap_close(map);
	return 0;
}

void dc_dcmap_close(struct dc_dcmap *map)
{
	if ((file_t)map->file != FILEHND_INVALID)
		fs_close((file_t)map->file);
	dc_map_free(map->bitmaps);
	free(map->sound_index);
	dc_map_free(map->materials);
	free(map->hud);
	free(map->hvis);
	dc_map_free(map->hvps);
	memset(map, 0, sizeof(*map));
	map->file = (int)FILEHND_INVALID;
}

static int compare_key(const struct dc_dcmap_bitmap *record, unsigned tag, unsigned bitmap, unsigned layer)
{
	if (record->tag_index != tag)
		return record->tag_index < tag ? -1 : 1;
	if (record->bitmap_index != bitmap)
		return record->bitmap_index < bitmap ? -1 : 1;
	if (record->layer != layer)
		return record->layer < layer ? -1 : 1;
	return 0;
}

const struct dc_dcmap_bitmap *dc_dcmap_find_bitmap(const struct dc_dcmap *map, long tag_index, int bitmap_index,
	int layer)
{
	unsigned tag = (unsigned long)tag_index & 0xFFFF;
	unsigned salt = (unsigned long)tag_index >> 16 & 0xFFFF;
	unsigned long low = 0, high = map->bitmap_count;

	while (low < high)
	{
		unsigned long middle = (low + high) / 2;
		const struct dc_dcmap_bitmap *record = &map->bitmaps[middle];
		int order = compare_key(record, tag, (unsigned)bitmap_index, (unsigned)layer);

		if (!order)
			return (!salt || record->tag_salt == salt) ? record : NULL;
		if (order < 0)
			low = middle + 1;
		else
			high = middle;
	}
	return NULL;
}

int dc_dcmap_read_bitmap(struct dc_dcmap *map, const struct dc_dcmap_bitmap *bitmap, void *buffer)
{
	unsigned long size = round_up(bitmap->size);

	if ((file_t)map->file == FILEHND_INVALID || bitmap->offset % ALIGNMENT ||
		bitmap->offset + (unsigned long long)size > map->bitmap_data_size)
	{
		return 0;
	}
	return read_at((file_t)map->file, map->bitmap_data_offset + bitmap->offset, buffer, size);
}

/* port: phase SRB: part of a bitmap record's data (the sky ring strip's geometry, the last bytes of its record) */
int dc_dcmap_read_bitmap_range(struct dc_dcmap *map, const struct dc_dcmap_bitmap *bitmap, unsigned long offset,
	unsigned long bytes, void *buffer)
{
	unsigned long size = round_up(bitmap->size);

	if ((file_t)map->file == FILEHND_INVALID || bitmap->offset % ALIGNMENT || offset % ALIGNMENT || bytes % ALIGNMENT ||
		offset + bytes > size || bitmap->offset + (unsigned long long)size > map->bitmap_data_size)
	{
		return 0;
	}
	return read_at((file_t)map->file, map->bitmap_data_offset + bitmap->offset + offset, buffer, bytes);
}

#if defined(HALO_DC_PROBE_N153) || defined(HALO_DC_EFFECT_TRIM)
/* (phase N153's HT and HT-L, dc_xbox_native.c: a texture's boxes and masks dropped at its load and its free) */
void halo_dc_n153_texture_loaded(void const *memory, unsigned long size);
void halo_dc_n153_mask_free(void const *memory, unsigned long size);
#endif

/* a load goes through a staging buffer of this size at most (the largest
textures are hundreds of KB; the heap is not) */
#define STAGING_SIZE 0x8000

unsigned long dc_dcmap_bitmap_size_without_top(const struct dc_dcmap_bitmap *bitmap)
{
	unsigned long side = bitmap->width, k = 0, below, top;

	if (!(bitmap->texture_word & DC_DCMAP_WORD_MIPMAPPED) || bitmap->width != bitmap->height || side < 16 ||
		(side & (side - 1)))
	{
		return 0;
	}
	while ((1UL << k) < side)
		k++;
	if (bitmap->texture_word & DC_DCMAP_WORD_VQ)
	{
		/* the stored codebook (its entries from codebook_skip on, 8 bytes each), then an index per 2x2 block of
		each level from 1x1 up (the 1x1 level one): 1 + (4^(k-1) - 1) / 3 below the largest, whose (side / 2)^2
		come last */
		below = 8 * (256 - (unsigned long)bitmap->codebook_skip) + 1 + ((1UL << (2 * (k - 1))) - 1) / 3;
		top = (side / 2) * (side / 2);
	}
	else
	{
		/* 6 bytes of padding, then 16-bit texels of each level from 1x1 up: (4^k - 1) / 3 below the largest */
		below = 6 + 2 * (((1UL << (2 * k)) - 1) / 3);
		top = 2 * side * side;
	}
	/* (the record's data is the whole chain: anything else is loaded whole) */
	return below + top == bitmap->size ? below : 0;
}

static void texture_memory_free(pvr_ptr_t memory)
{
#ifdef HALO_DC_MENU_TA_ROOM
	if (dc_pvr_room_free(memory))
		return;
#endif
	pvr_mem_free(memory);
}

int dc_dcmap_load_bitmap(struct dc_dcmap *map, const struct dc_dcmap_bitmap *bitmap,
	struct dc_dcmap_texture *texture, unsigned flags)
{
	unsigned long without_top = flags & DC_DCMAP_LOAD_DROP_TOP ? dc_dcmap_bitmap_size_without_top(bitmap) : 0;
	unsigned long size = round_up(without_top ? without_top : bitmap->size);
	unsigned long staging_size = size < STAGING_SIZE ? size : STAGING_SIZE, done;
	void *staging;
	pvr_ptr_t memory;
	int loaded = 0;

	memset(texture, 0, sizeof(*texture));
	if ((file_t)map->file == FILEHND_INVALID || bitmap->offset % ALIGNMENT ||
		bitmap->offset + (unsigned long long)size > map->bitmap_data_size)
	{
		return 0;
	}
	staging = memalign(ALIGNMENT, staging_size);
	if (!staging)
		return 0;
#ifdef HALO_DC_MENU_TA_ROOM
	/* port: phase MF2: the menu's TA room first, while it is in (dc_pvr.c), so KOS's block is kept whole for the large ones */
	memory = dc_pvr_room_malloc(size);
	if (!memory)
#endif
	memory = pvr_mem_malloc(size);
	if (!memory)
		goto done;
	for (done = 0; done < size; done += staging_size)
	{
		unsigned long part = size - done < staging_size ? size - done : staging_size;

		if (!read_at((file_t)map->file, map->bitmap_data_offset + bitmap->offset + done, staging, part))
		{
			texture_memory_free(memory);
			goto done;
		}
		if (flags & DC_DCMAP_LOAD_DMA)
		{
			dcache_wback_range((uintptr_t)staging, part);
			dc_pvr_dma_wait();
			if (pvr_txr_load_dma(staging, (unsigned char *)memory + done, part, true, NULL, NULL) < 0)
				pvr_txr_load(staging, (unsigned char *)memory + done, part);
		}
		else
		{
			pvr_txr_load(staging, (unsigned char *)memory + done, part);
		}
	}
	texture->memory = memory;
	texture->memory_size = size;
#if defined(HALO_DC_PROBE_N153)
	halo_dc_n153_texture_loaded(memory, size);
#elif defined(HALO_DC_EFFECT_TRIM)
	halo_dc_n153_mask_free(memory, size);
#endif
	/* a VQ texture's codebook starts skip entries in: the PVR is given the
	address of the first entry it could index */
	texture->address = (unsigned char *)memory - 8 * (unsigned long)bitmap->codebook_skip;
	texture->format = bitmap->texture_word & ~(DC_DCMAP_WORD_MIPMAPPED | DC_DCMAP_WORD_ADDRESS_MASK);
	texture->mipmapped = (bitmap->texture_word & DC_DCMAP_WORD_MIPMAPPED) != 0;
	texture->texture_word = (bitmap->texture_word & ~DC_DCMAP_WORD_ADDRESS_MASK) |
		(((uint32_t)(uintptr_t)texture->address & 0x00FFFFF8u) >> 3);
	texture->width = without_top ? bitmap->width / 2 : bitmap->width;
	texture->height = without_top ? bitmap->height / 2 : bitmap->height;
	loaded = 1;

done:
	free(staging);
	return loaded;
}

void dc_dcmap_texture_free(struct dc_dcmap_texture *texture)
{
#if defined(HALO_DC_PROBE_N153) || defined(HALO_DC_EFFECT_TRIM)
	if (texture->memory)
		halo_dc_n153_mask_free(texture->memory, texture->memory_size);
#endif
	if (texture->memory)
		texture_memory_free(texture->memory);
	memset(texture, 0, sizeof(*texture));
}

int dc_dcmap_video_memory_fits(unsigned long size)
{
	/* (quietly: KOS's allocator logs each refusal as an error, and the
	serial port's line costs the frame milliseconds on a console) */
	int level = dbglog_level;
	pvr_ptr_t memory;

	dbglog_level = DBG_CRITICAL;
	memory = pvr_mem_malloc(size);
	dbglog_level = level;
	if (!memory)
		return 0;
	pvr_mem_free(memory);
	return 1;
}

int dc_dcmap_texture_memory_fits(unsigned long size)
{
#ifdef HALO_DC_MENU_TA_ROOM
	if (dc_pvr_room_fits(round_up(size)))
		return 1;
#endif
	return dc_dcmap_video_memory_fits(size);
}

/* ---------- sounds */

const struct dc_dcmap_sound_entry *dc_dcmap_find_sound_samples(const struct dc_dcmap *map,
	uint32_t xbox_file_offset, uint32_t xbox_size)
{
	unsigned long low = 0, high = map->sound_count;

	while (low < high)
	{
		unsigned long middle = (low + high) / 2;
		const struct dc_dcmap_sound_entry *entry = &map->sound_index[middle];

		if (entry->xbox_file_offset == xbox_file_offset)
		{
			/* (samples the map shares are one entry for each sharer) */
			while (middle > 0 && map->sound_index[middle - 1].xbox_file_offset == xbox_file_offset)
				middle--;
			for (; middle < map->sound_count && map->sound_index[middle].xbox_file_offset == xbox_file_offset; middle++)
			{
				if (map->sound_index[middle].xbox_size == xbox_size)
					return &map->sound_index[middle];
			}
			return NULL;
		}
		if (entry->xbox_file_offset < xbox_file_offset)
			low = middle + 1;
		else
			high = middle;
	}
	return NULL;
}

int dc_dcmap_read_sound_record(struct dc_dcmap *map, unsigned long record, struct dc_dcmap_sound *sound)
{
	if ((file_t)map->file == FILEHND_INVALID || record >= map->sound_count)
		return 0;
	return read_at((file_t)map->file, map->sound_records_offset + record * sizeof(*sound), sound, sizeof(*sound));
}

int dc_dcmap_find_sound(struct dc_dcmap *map, long tag_index, int pitch_range, int permutation,
	struct dc_dcmap_sound *sound)
{
	unsigned tag = (unsigned long)tag_index & 0xFFFF;
	unsigned salt = (unsigned long)tag_index >> 16 & 0xFFFF;
	unsigned long low = 0, high = map->sound_count;

	while (low < high)
	{
		unsigned long middle = (low + high) / 2;
		int order;

		if (!dc_dcmap_read_sound_record(map, middle, sound))
			return 0;
		order = sound->tag_index != tag ? (sound->tag_index < tag ? -1 : 1) :
			sound->pitch_range != (unsigned)pitch_range ? (sound->pitch_range < (unsigned)pitch_range ? -1 : 1) :
			sound->permutation != (unsigned)permutation ? (sound->permutation < (unsigned)permutation ? -1 : 1) : 0;
		if (!order)
			return !salt || sound->tag_salt == salt;
		if (order < 0)
			low = middle + 1;
		else
			high = middle;
	}
	return 0;
}

int dc_dcmap_read_sound(struct dc_dcmap *map, uint32_t offset, uint32_t size, void *buffer)
{
	unsigned long rounded = round_up(size);

	if ((file_t)map->file == FILEHND_INVALID || offset % ALIGNMENT ||
		offset + (unsigned long long)rounded > map->sound_data_size)
	{
		return 0;
	}
	return read_at((file_t)map->file, map->sound_data_offset + offset, buffer, rounded);
}

int dc_dcmap_load_sound(struct dc_dcmap *map, const struct dc_dcmap_sound *sound,
	struct dc_dcmap_sound_memory *memory)
{
	unsigned long size = round_up(sound->size);
	unsigned char *staging;
	uint32_t address;
	int loaded = 0, channel;

	memset(memory, 0, sizeof(*memory));
	staging = memalign(ALIGNMENT, size);
	if (!staging)
		return 0;
	if (!dc_dcmap_read_sound(map, sound->offset, sound->size, staging))
		goto done;
	address = snd_mem_malloc(size);
	if (!address)
		goto done;
	dcache_wback_range((uintptr_t)staging, size);
	spu_memload_dma(address, staging, size);
	memory->memory = address;
	memory->memory_size = size;
	memory->format = sound->format;
	memory->channel_count = sound->channels;
	memory->frames = sound->frames;
	memory->rate = read_u32(staging + BLOB_RATE);
	for (channel = 0; channel < sound->channels && channel < 2; channel++)
		memory->channels[channel] = address + read_u32(staging + BLOB_CHANNEL_OFFSET) +
			channel * read_u32(staging + BLOB_CHANNEL_STRIDE);
	loaded = 1;

done:
	free(staging);
	return loaded;
}

void dc_dcmap_sound_free(struct dc_dcmap_sound_memory *memory)
{
	if (memory->memory)
		snd_mem_free(memory->memory);
	memset(memory, 0, sizeof(*memory));
}

int dc_dcmap_sound_test(const char *path)
{
	struct dc_dcmap map;
	unsigned long index, loaded = 0, failures = 0, bytes = 0, adpcm = 0, fits = 0;
	uint64_t started;

	if (!dc_dcmap_open(&map, path))
	{
		printf("dcmap sound test: %s can't be opened\n", path);
		return -1;
	}
	snd_init();
	printf("dcmap sound test: %s: %lu sounds, %lu bytes; %lu KB of sound RAM free\n", path,
		(unsigned long)map.sound_count, (unsigned long)map.sound_data_size,
		(unsigned long)snd_mem_available() / 1024);
	started = timer_us_gettime64();
	for (index = 0; index < map.sound_count; index++)
	{
		struct dc_dcmap_sound record, found;
		const struct dc_dcmap_sound_entry *entry;
		struct dc_dcmap_sound_memory memory;
		unsigned char *staging;
		unsigned long size;

		if (!dc_dcmap_read_sound_record(&map, index, &record))
		{
			failures++;
			continue;
		}
		size = round_up(record.size);
		if (!dc_dcmap_find_sound(&map, (long)((uint32_t)record.tag_salt << 16 | record.tag_index), record.pitch_range,
				record.permutation, &found) || found.offset != record.offset)
		{
			printf("dcmap sound test: tag %u [%u][%u] not found by its key\n", record.tag_index, record.pitch_range,
				record.permutation);
			failures++;
			continue;
		}
		entry = dc_dcmap_find_sound_samples(&map, record.xbox_file_offset, record.xbox_size);
		if (!entry || entry->offset != record.offset)
		{
			printf("dcmap sound test: tag %u [%u][%u] not found by its samples\n", record.tag_index,
				record.pitch_range, record.permutation);
			failures++;
			continue;
		}
		if (!dc_dcmap_load_sound(&map, &record, &memory))
		{
			printf("dcmap sound test: tag %u [%u][%u]: not loaded (%lu bytes; %lu KB free)\n", record.tag_index,
				record.pitch_range, record.permutation, size, (unsigned long)snd_mem_available() / 1024);
			failures++;
			continue;
		}
		/* the first and last 32 bytes, as sound RAM holds them */
		staging = memalign(ALIGNMENT, size);
		if (staging && dc_dcmap_read_sound(&map, record.offset, record.size, staging))
		{
			uint32_t check[8];
			unsigned long word;

			spu_memread(check, memory.memory, sizeof(check));
			for (word = 0; word < 8; word++)
			{
				if (check[word] != read_u32(staging + word * 4))
				{
					printf("dcmap sound test: tag %u [%u][%u]: sound RAM differs at byte %lu\n", record.tag_index,
						record.pitch_range, record.permutation, word * 4);
					failures++;
					break;
				}
			}
			spu_memread(check, memory.memory + size - sizeof(check), sizeof(check));
			if (memcmp(check, staging + size - sizeof(check), sizeof(check)))
			{
				printf("dcmap sound test: tag %u [%u][%u]: sound RAM differs at its end\n", record.tag_index,
					record.pitch_range, record.permutation);
				failures++;
			}
			if (read_u32(staging) != 0x31444E53u)
			{
				printf("dcmap sound test: tag %u [%u][%u]: not a sound blob\n", record.tag_index, record.pitch_range,
					record.permutation);
				failures++;
			}
		}
		free(staging);
		loaded++;
		bytes += size;
		adpcm += record.format == DC_DCMAP_SOUND_ADPCM;
		fits += (record.flags & DC_DCMAP_SOUND_FITS) != 0;
		dc_dcmap_sound_free(&memory);
	}
	printf("dcmap sound test: %lu loaded (%lu ADPCM, %lu fit the sound cache, %lu KB) in %lu ms, %lu failures; "
		"%lu KB of sound RAM free after\n", loaded, adpcm, fits, bytes / 1024,
		(unsigned long)((timer_us_gettime64() - started) / 1000), failures,
		(unsigned long)snd_mem_available() / 1024);
	if (dc_dcmap_find_sound_samples(&map, 0xFFFFFFFFu, 1))
	{
		printf("dcmap sound test: samples that aren't there were found\n");
		failures++;
	}
	dc_dcmap_close(&map);
	return (int)failures;
}

/* ---------- texels, read back by the CPU */

/* the twiddled index of (x, y) in a width x height texture: y's bits in the
even places, x's in the odd ones, as far as the shorter side goes, and the
longer side's remaining bits above them */
static unsigned long twiddle(unsigned long x, unsigned long y, unsigned long width, unsigned long height)
{
	unsigned long shorter = width < height ? width : height;
	unsigned long index = 0, bit, shift = 0;

	for (bit = 1; bit < shorter; bit <<= 1, shift += 2)
		index |= ((y & bit) ? 1UL << shift : 0) | ((x & bit) ? 2UL << shift : 0);
	if (width > height)
		index |= (x / shorter) * shorter * shorter;
	else if (height > width)
		index |= (y / shorter) * shorter * shorter;
	return index;
}

/* video memory read a word at a time (it takes no byte accesses) */
static unsigned long video_halfword(const unsigned char *base, unsigned long offset)
{
	uint32_t word = *(const volatile uint32_t *)(base + (offset & ~3UL));

	return offset & 2 ? word >> 16 : word & 0xffff;
}

static unsigned long video_byte(const unsigned char *base, unsigned long offset)
{
	uint32_t word = *(const volatile uint32_t *)(base + (offset & ~3UL));

	return (word >> (8 * (offset & 3))) & 0xff;
}

static unsigned long log2_of(unsigned long value)
{
	unsigned long result = 0;

	while ((1UL << result) < value)
		result++;
	return result;
}

uint32_t dc_dcmap_texture_fetch(const struct dc_dcmap_texture *texture, unsigned long x, unsigned long y)
{
	const unsigned char *base = (const unsigned char *)texture->address;
	unsigned long width = texture->width, height = texture->height, texel;
	uint32_t format = (texture->texture_word & DC_DCMAP_WORD_FORMAT_MASK) >> 27;

	if (!base)
		return 0;
	x &= width - 1;
	y &= height - 1;
	if (texture->texture_word & DC_DCMAP_WORD_VQ)
	{
		/* the codebook's 256 entries (2 KB from the address), then an index
		per 2x2 block in the twiddled order of the half-size image; the
		largest level's indices last of a mipmapped one's */
		unsigned long indices = 2048, k = log2_of(width), entry;

		if (texture->mipmapped && k)
			indices += 1 + ((1UL << (2 * (k - 1))) - 1) / 3;
		entry = video_byte(base, indices + twiddle(x >> 1, y >> 1, width >> 1 ? width >> 1 : 1,
			height >> 1 ? height >> 1 : 1));
		texel = video_halfword(base, entry * 8 + 2 * (((x & 1) << 1) | (y & 1)));
	}
	else
	{
		unsigned long offset = 0, k = log2_of(width);

		/* 6 bytes of padding, then the levels from 1x1 up */
		if (texture->mipmapped)
			offset = 6 + 2 * (((1UL << (2 * k)) - 1) / 3);
		texel = video_halfword(base, offset + 2 * twiddle(x, y, width, height));
	}
	switch (format)
	{
	case 1: /* RGB565 */
		return 0xff000000u | (uint32_t)((texel >> 11) * 255 / 31) << 16 |
			(uint32_t)(((texel >> 5) & 63) * 255 / 63) << 8 | (uint32_t)((texel & 31) * 255 / 31);
	case 2: /* ARGB4444 */
		return (uint32_t)((texel >> 12) * 17) << 24 | (uint32_t)(((texel >> 8) & 15) * 17) << 16 |
			(uint32_t)(((texel >> 4) & 15) * 17) << 8 | (uint32_t)((texel & 15) * 17);
	default: /* ARGB1555 */
		return (texel & 0x8000 ? 0xff000000u : 0) | (uint32_t)(((texel >> 10) & 31) * 255 / 31) << 16 |
			(uint32_t)(((texel >> 5) & 31) * 255 / 31) << 8 | (uint32_t)((texel & 31) * 255 / 31);
	}
}

/* ---------- the test */

int dc_dcmap_test(const char *path)
{
	struct dc_dcmap map;
	unsigned long index, loaded = 0, failures = 0, bytes = 0, vq = 0;
	unsigned long free_before;
	uint64_t started;

	dc_pvr_initialize();
	if (!dc_dcmap_open(&map, path))
	{
		printf("dcmap test: %s can't be opened\n", path);
		return -1;
	}
	free_before = (unsigned long)pvr_mem_available();
	printf("dcmap test: %s: %lu bitmaps, %lu bytes of textures, tag checksum %08lx; %lu KB of video memory free\n",
		path, (unsigned long)map.bitmap_count, (unsigned long)map.bitmap_data_size,
		(unsigned long)map.tag_checksum, free_before / 1024);
	started = timer_us_gettime64();
	for (index = 0; index < map.bitmap_count; index++)
	{
		const struct dc_dcmap_bitmap *record = &map.bitmaps[index];
		const struct dc_dcmap_bitmap *found = dc_dcmap_find_bitmap(&map,
			(long)((uint32_t)record->tag_salt << 16 | record->tag_index), record->bitmap_index, record->layer);
		struct dc_dcmap_texture texture;
		uint32_t *staging;
		unsigned long size = round_up(record->size);

		if (found != record)
		{
			printf("dcmap test: tag %u bitmap %u layer %u not found by its key\n", record->tag_index,
				record->bitmap_index, record->layer);
			failures++;
			continue;
		}
		if (!dc_dcmap_load_bitmap(&map, record, &texture, 0))
		{
			printf("dcmap test: tag %u bitmap %u: not loaded (%lu bytes; %lu KB free)\n", record->tag_index,
				record->bitmap_index, size, (unsigned long)pvr_mem_available() / 1024);
			failures++;
			continue;
		}
		/* the first and last 32 bytes, as video memory holds them */
		staging = memalign(ALIGNMENT, size);
		if (staging && dc_dcmap_read_bitmap(&map, record, staging))
		{
			const volatile uint32_t *video = (const volatile uint32_t *)texture.memory;
			unsigned long words = size / 4, word;

			for (word = 0; word < words; word++)
			{
				if (word == 8 && words > 16)
					word = words - 8;
				if (video[word] != staging[word])
				{
					printf("dcmap test: tag %u bitmap %u: video memory differs at byte %lu\n",
						record->tag_index, record->bitmap_index, word * 4);
					failures++;
					break;
				}
			}
		}
		free(staging);
		loaded++;
		bytes += size;
		vq += (record->texture_word & DC_DCMAP_WORD_VQ) != 0;
		dc_dcmap_texture_free(&texture);
	}
	printf("dcmap test: %lu loaded (%lu VQ, %lu KB) in %lu ms, %lu failures; %lu KB of video memory free after\n",
		loaded, vq, bytes / 1024, (unsigned long)((timer_us_gettime64() - started) / 1000), failures,
		(unsigned long)pvr_mem_available() / 1024);
	if (dc_dcmap_find_bitmap(&map, 0xFFFF, 0xFFFF, 0))
	{
		printf("dcmap test: a key that isn't there was found\n");
		failures++;
	}
	dc_dcmap_close(&map);
	return (int)failures;
}
