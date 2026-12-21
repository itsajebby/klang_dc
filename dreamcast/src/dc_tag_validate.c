/*
DC_TAG_VALIDATE.C

OpenCE's tag validation (port/linux/game/tag_validate.c) as the Dreamcast
has it: the tags are trusted. OpenCE checks each map's tags against their
groups' schemas as they are read, with a bit for each byte of the largest
tag cache to say what each tag claims (2.75 MB for the Xbox's 22 MB), and
the schemas take hundreds of KB more: more memory than the Dreamcast has
for it. The disc's maps are the port's own, relinked by its tools
(dreamcast/tools/relink_map.py), so the check belongs there, offline; a
Custom Edition map is not read on the Dreamcast.
*/

/* (tag_schema.h's prototypes, in the game's types: its boolean is an
unsigned char, cseries.h; a file range is only passed through) */
typedef unsigned char boolean;
struct tag_validate_file_range;

enum { FALSE, TRUE };

boolean tag_validate_tags(void *tag_header, long tag_data_size, long file_length, char const *map_name)
{
	(void)tag_header;
	(void)tag_data_size;
	(void)file_length;
	(void)map_name;
	return TRUE;
}

boolean tag_validate_structure_bsp(long tag_index, void *base, long size)
{
	(void)tag_index;
	(void)base;
	(void)size;
	return TRUE;
}

boolean tag_validate_custom_edition_tags(void *tag_header, long loaded_size, unsigned long tag_cache_size,
	struct tag_validate_file_range const *file_ranges, short file_range_count, char const *map_name)
{
	(void)tag_header;
	(void)loaded_size;
	(void)tag_cache_size;
	(void)file_ranges;
	(void)file_range_count;
	(void)map_name;
	return FALSE;
}

long tag_validate_corrections(void)
{
	return 0;
}
