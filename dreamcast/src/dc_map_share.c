/*
DC_MAP_SHARE.C

OpenCE's map sharing (port/linux/game/map_share.c: Custom Edition maps sent
between machines in a network game) as the Dreamcast has it: none. It reads
no Custom Edition map and has no network yet (dc_xbox_net.c), so no map is
another version, none is downloading, and a level's name is the menus' own.
*/

#include <string.h>

/* (map_share.h's prototypes, in the game's types: cseries.h's boolean, byte
and word) */
typedef unsigned char boolean;
typedef unsigned char byte;
typedef unsigned short word;

boolean map_share_name_hashed(char const *name)
{
	(void)name;
	return 0;
}

short map_share_name_base_length(char const *name)
{
	return (short)strlen(name);
}

void map_share_level_name_choose(char *level_name, long size)
{
	(void)level_name;
	(void)size;
}

boolean map_share_level_name_version(char const *level_name, unsigned long *version)
{
	(void)level_name;
	(void)version;
	return 0;
}

boolean map_share_map_hash(char const *path, byte *hash)
{
	(void)path;
	(void)hash;
	return 0;
}

boolean map_share_map_version(char const *path, unsigned long *version)
{
	(void)path;
	(void)version;
	return 0;
}

boolean map_share_download_begin(char const *level_name, unsigned long version, char const *message)
{
	(void)level_name;
	(void)version;
	(void)message;
	return 0;
}

boolean map_share_game_map_version(char const *level_name, unsigned long *version)
{
	(void)level_name;
	(void)version;
	return 0;
}

boolean map_share_downloading(char const *level_name)
{
	(void)level_name;
	return 0;
}

boolean map_share_holds_players(void)
{
	return 0;
}

boolean map_share_machine_downloading(long machine_index)
{
	(void)machine_index;
	return 0;
}

boolean map_share_machine_needs_map(long machine_index)
{
	(void)machine_index;
	return 0;
}

boolean map_share_handles_message(word const *message, word size)
{
	(void)message;
	(void)size;
	return 0;
}

void map_share_handle_message(long machine_index, word const *message, word size, boolean from_stream)
{
	(void)machine_index;
	(void)message;
	(void)size;
	(void)from_stream;
}

void map_share_update(void)
{
}

void map_share_render(void)
{
}

/* (MAP_SHARE_NAME_DIGITS, 8, and a terminator) */
void map_share_hash_digits(byte const *hash, char *digits)
{
	static char const hex[] = "0123456789abcdef";
	int index;

	for (index = 0; index < 8; index++)
		digits[index] = hex[(hash[index / 2] >> (index & 1 ? 0 : 4)) & 0xF];
	digits[8] = 0;
}
