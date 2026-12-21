/*
DC_CONFIG.C

OpenCE's settings interface (port/linux/src/port_config.h) for the Dreamcast.
There is no config.toml: every setting starts at OpenCE's default (the table
dreamcast/tools/gen_config_defaults.py extracts from port_config.c), and a
setting written while the game runs keeps its value until it is turned off.
Saving settings to a VMU is for later.
*/

#include "port_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kos/dbglog.h>

#define MAXIMUM_SETTING_TEXT 256

struct dc_setting
{
	const char *name;
	char type; /* 'b'oolean, 'i'nteger, 'r'eal, 's'tring */
	/* as TOML writes it: strings quoted */
	const char *default_value;
};

static const struct dc_setting dc_settings[] =
{
#include "dc_config_defaults.inc"
};

#define SETTING_COUNT (sizeof(dc_settings) / sizeof(dc_settings[0]))

/* the Dreamcast's own defaults, over OpenCE's: d:\ is the disc, and the other
drives (z:\ and the saves) are the save root, dc_save_store.c's directory
tree over a flat store (KOS's RAM disk until saves go to the VMU) */
static const struct
{
	const char *name;
	const char *value;
} dc_defaults[] =
{
	{ "paths.data", "\"/cd\"" },
	{ "paths.saves", "\"/saves\"" },
	/* no reverb: its mix is too much for the SH-4 (dsound_sdl.c) */
	{ "audio.reverb", "false" },
	/* the Xbox game's behaviour where OpenCE's defaults add to it
	(an internal note): the view from the last tick's facing (D3),
	the Xbox's animations (D4), no names above heads (D9), the Xbox's
	scoreboard (D10), no Custom Edition data, 30 frames a second */
	{ "display.direct_camera", "false" },
	{ "game.enhanced_animations", "false" },
	{ "display.player_names", "\"none\"" },
	{ "display.scoreboard_background", "false" },
	{ "display.scoreboard_team_layout", "\"score\"" },
	{ "game.custom_edition", "false" },
	{ "display.interpolation", "false" },
};

/* a setting's value as TOML text, once config_write has changed it */
static char *written_values[SETTING_COUNT];
/* a string setting's value without its quotes, made when first asked for */
static char *string_values[SETTING_COUNT];
static unsigned long change_count = 0;

#if defined(HALO_DC_NETWORK_MP)
int config_write(const char *name, const char *value);
static void unquote(const char *value, char *text, size_t size);

/* port: the network disc's settings (build.py --network-mp, LAN M1):
/cd/network.txt, if the disc has one, a setting a line as TOML writes it
(debug.network_test = "host:bloodgulch:ctf"), read at the first setting
asked for: the scripted sessions' (port/linux/game/network_test.c) */
static void network_settings_read(void)
{
	static int read;
	char line[MAXIMUM_SETTING_TEXT];
	FILE *file;

	if (read)
		return;
	read = 1;
#if defined(HALO_DC_DCLOAD_CONSOLE)
	/* (LAN M3: a dcload program's own, from the Mac's /pc folder, as init.txt is: dc_stub.c) */
	{
		extern const char *halo_dc_scene_file(const char *path);

		file = fopen(halo_dc_scene_file("/cd/network.txt"), "r");
	}
#else
	file = fopen("/cd/network.txt", "r");
#endif
	if (!file)
		return;
	while (fgets(line, sizeof(line), file))
	{
		char *equals = strchr(line, '=');
		char *name = line, *value, *end;
		char text[MAXIMUM_SETTING_TEXT];

		if (!equals || line[0] == '#')
			continue;
		*equals = '\0';
		value = equals + 1;
		while (*name == ' ' || *name == '\t')
			name++;
		for (end = equals; end > name && (end[-1] == ' ' || end[-1] == '\t'); end--)
			end[-1] = '\0';
		while (*value == ' ' || *value == '\t')
			value++;
		for (end = value + strlen(value); end > value && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' '); end--)
			end[-1] = '\0';
		/* (config_write quotes a string's value itself) */
		unquote(value, text, sizeof(text));
		if (config_write(name, *value == '"' ? text : value))
			dbglog(DBG_INFO, "halo: config: %s = %s (network.txt)\n", name, value);
	}
	fclose(file);
}
#endif

static long setting_index(const char *name)
{
	size_t index;

#if defined(HALO_DC_NETWORK_MP)
	network_settings_read();
#endif
	for (index = 0; index < SETTING_COUNT; index++)
	{
		if (strcmp(dc_settings[index].name, name) == 0)
			return (long)index;
	}
	dbglog(DBG_WARNING, "halo: config: no setting %s\n", name);
	return -1;
}

static const char *setting_default(long index)
{
	size_t override;

	for (override = 0; override < sizeof(dc_defaults) / sizeof(dc_defaults[0]); override++)
	{
		if (strcmp(dc_defaults[override].name, dc_settings[index].name) == 0)
			return dc_defaults[override].value;
	}
	return dc_settings[index].default_value;
}

static const char *setting_value(long index)
{
	return written_values[index] ? written_values[index] : setting_default(index);
}

/* a TOML basic string's contents: its quotes off, its escapes undone */
static void unquote(const char *value, char *text, size_t size)
{
	size_t length = 0;

	if (*value == '"')
		value++;
	while (*value && *value != '"' && length + 1 < size)
	{
		if (*value == '\\' && value[1])
		{
			value++;
			switch (*value)
			{
			case 'n': text[length++] = '\n'; break;
			case 't': text[length++] = '\t'; break;
			default: text[length++] = *value; break;
			}
		}
		else
		{
			text[length++] = *value;
		}
		value++;
	}
	text[length] = '\0';
}

int config_boolean(const char *name)
{
	long index = setting_index(name);

	return index != -1 && strcmp(setting_value(index), "true") == 0;
}

long config_integer(const char *name)
{
	long index = setting_index(name);

	return index != -1 ? strtol(setting_value(index), NULL, 0) : 0;
}

double config_real(const char *name)
{
	long index = setting_index(name);

	return index != -1 ? strtod(setting_value(index), NULL) : 0.0;
}

const char *config_string(const char *name)
{
	long index = setting_index(name);
	char text[MAXIMUM_SETTING_TEXT];

	if (index == -1)
		return "";
	if (!string_values[index])
	{
		unquote(setting_value(index), text, sizeof(text));
		string_values[index] = strdup(text);
	}
	return string_values[index] ? string_values[index] : "";
}

int config_write(const char *name, const char *value)
{
	long index = setting_index(name);
	char text[MAXIMUM_SETTING_TEXT];
	char *copy;

	if (index == -1)
		return 0;
	if (dc_settings[index].type == 's')
		snprintf(text, sizeof(text), "\"%s\"", value);
	else
		snprintf(text, sizeof(text), "%s", value);
	copy = strdup(text);
	if (!copy)
		return 0;
	free(written_values[index]);
	written_values[index] = copy;
	free(string_values[index]);
	string_values[index] = NULL;
	change_count++;
	return 1;
}

int config_write_boolean(const char *name, int value)
{
	return config_write(name, value ? "true" : "false");
}

int config_text(const char *name, char *text, size_t size)
{
	long index = setting_index(name);

	if (index == -1)
		return 0;
	if (dc_settings[index].type == 's')
		unquote(setting_value(index), text, size);
	else
		snprintf(text, size, "%s", setting_value(index));
	return 1;
}

int config_default(const char *name, char *text, size_t size)
{
	long index = setting_index(name);

	if (index == -1)
		return 0;
	if (dc_settings[index].type == 's')
		unquote(setting_default(index), text, size);
	else
		snprintf(text, size, "%s", setting_default(index));
	return 1;
}

void config_folder(char *path, size_t size)
{
	/* the game's data: the disc */
	snprintf(path, size, "/cd/");
}

char *config_file_read(const char *path, size_t *size)
{
	FILE *file = fopen(path, "rb");
	char *data = NULL;
	long length;

	if (!file)
		return NULL;
	if (fseek(file, 0, SEEK_END) == 0 && (length = ftell(file)) >= 0 && fseek(file, 0, SEEK_SET) == 0)
	{
		data = malloc((size_t)length + 1);
		if (data && fread(data, 1, (size_t)length, file) == (size_t)length)
		{
			data[length] = '\0';
			if (size)
				*size = (size_t)length;
		}
		else
		{
			free(data);
			data = NULL;
		}
	}
	fclose(file);
	return data;
}

unsigned long config_changes(void)
{
	return change_count;
}
