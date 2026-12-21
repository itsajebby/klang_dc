/*
DC_SOUNDS.C

The converted sounds of the map being played (dc_sounds.h): the map
container's sounds index, kept in main memory while the map is open (16
bytes a permutation), and the redirect of the sound cache's reads to it.
*/

#include "dc_sounds.h"
#include "dc_dcmap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct
{
	int open;
	struct dc_dcmap map;
	unsigned long redirected, redirected_bytes, xbox_bytes;
} sounds;

int dc_sounds_open(const char *path, unsigned long xbox_file_length)
{
	dc_sounds_close();
	/* (only the sounds' index is read: the bitmaps' records are the
	renderer's) */
	if (!dc_dcmap_open_sections(&sounds.map, path, DC_DCMAP_OPEN_SOUNDS))
	{
		printf("halo: no map container at %s: the Xbox's sounds are decoded on the CPU\n", path);
		return 0;
	}
	if (sounds.map.xbox_file_length != xbox_file_length || !sounds.map.sound_count)
	{
		printf("halo: %s: %s; the Xbox's sounds are decoded on the CPU\n", path,
			sounds.map.sound_count ? "made from another map" : "no sounds section");
		dc_dcmap_close(&sounds.map);
		return 0;
	}
	sounds.open = 1;
	printf("halo: %s: %lu sounds converted for the AICA (%lu KB)\n", path, (unsigned long)sounds.map.sound_count,
		(unsigned long)sounds.map.sound_data_size / 1024);
	return 1;
}

void dc_sounds_close(void)
{
	if (sounds.open)
	{
		printf("halo: converted sounds: %lu read in place of the Xbox's (%lu KB for %lu KB)\n", sounds.redirected,
			sounds.redirected_bytes / 1024, sounds.xbox_bytes / 1024);
		dc_dcmap_close(&sounds.map);
	}
	memset(&sounds, 0, sizeof(sounds));
}

int dc_sounds_redirect(unsigned long *offset, unsigned long *size)
{
	const struct dc_dcmap_sound_entry *entry;

	if (!sounds.open)
		return 0;
	entry = dc_dcmap_find_sound_samples(&sounds.map, (uint32_t)*offset, (uint32_t)*size);
	if (!entry || entry->size > entry->xbox_size || entry->offset + (unsigned long long)entry->size > sounds.map.sound_data_size)
		return 0;
	sounds.redirected++;
	sounds.redirected_bytes += entry->size;
	sounds.xbox_bytes += *size;
	*offset = sounds.map.sound_data_offset + entry->offset;
	*size = entry->size;
	return 1;
}
