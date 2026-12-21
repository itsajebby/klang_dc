/*
DC_SAVE_VMU.C

The save root's files that the player keeps (halo_dc_vmu_keeps: the
profiles, the playlists, the hard drive's mapfile and the last-used names),
on the VMU. A struct save_store (dc_save_store.h) whose files are in memory,
and are written to the VMU, all of them in one VMU file, a moment after each
change.

One file, not one per profile: the game's files are many and small (a
profile is a 512-byte blam.sav and a SaveMeta.xbx of its name, a playlist a
512-byte blam.lst, and z:\saved\hdmu.map is a 518-byte record per profile
and playlist), and a VMU file is whole 512-byte blocks with a 640-byte
header (the icon). Together, deflated, they are a few blocks.

The VMU file (HALO_SAVE_A or HALO_SAVE_B):
- a VMS header (vmu_pkg_t): the description, the app id, and a 32x32 icon
  drawn here (Halo's ring round its planet)
- struct container below: the save's identity (made at its first write), a
  generation (one more at each write), and the files' size and CRC
- the files and the directory table, deflated (the game's zlib: a 4 KB
  window, which keeps deflate's memory to about 30 KB)

A write never puts the save it replaces at risk: vmufs_write over a file
frees the old file's blocks before it writes the new one's. So the two
names take turns: the new save is written under the name not in use, and
the old one is deleted only after. At start-up the newer valid one is
loaded, should both be there.

The VMU is the first found at start-up (A1, then A2...). Without one, the
saves stay in memory, and the first VMU plugged in later gets them. A
write fails when the VMU is unplugged or full, and is tried again every few
seconds while one is pending; nothing in memory is lost meanwhile. A save
on a VMU that is some other save's (another identity: another card in the
slot) is never written over.
*/

#include <kos.h>
#include <dc/maple.h>
#include <dc/vmu_pkg.h>
#include <dc/vmufs.h>

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "zlib.h"

#include "dc_save_store.h"

#define VMU_NAME_COUNT 2
static const char *const vmu_names[VMU_NAME_COUNT] = { "HALO_SAVE_A", "HALO_SAVE_B" };

#define VMU_APP_ID "HALO_DC_PORT"
#define VMU_SHORT_DESCRIPTION "Halo"
#define VMU_LONG_DESCRIPTION "Halo: Combat Evolved saves"

/* (a burst of the game's writes is one VMU write: a profile's few files, or
the default playlists it deletes and writes again at each start-up. The
write waits for a second without changes, up to 5) */
#define QUIET_MS 1000
#define QUIET_MAXIMUM_MS 5000
#define RETRY_MS 5000

/* deflate's window (4 KB) and memory level: about 30 KB while it runs */
#define DEFLATE_WINDOW_BITS 12
#define DEFLATE_MEMORY_LEVEL 5

/* port: the VMU's bus lock (phase VMU, an internal note). A write of the saves to the VMU's
flash (write_file: the directory and FAT reads, the deletes and the blocks) holds it, and so does a screen write
(dc_vmu_screen.c: the dev profiler's pages, the match scores). So a screen frame is never put on the bus in the middle
of a save, and a save never starts between a screen's checks: each waits for the other's one operation. Held for no
other purpose, and only around the VMU traffic, never the game loop's. It changes nothing a save writes. */
#if defined(HALO_DC_VMU_PROFILER) || defined(HALO_DC_VMU_SCORES)
static mutex_t vmu_bus = MUTEX_INITIALIZER;

void halo_dc_vmu_bus_lock(void)
{
	mutex_lock(&vmu_bus);
}

void halo_dc_vmu_bus_unlock(void)
{
	mutex_unlock(&vmu_bus);
}
#define VMU_BUS_LOCK() mutex_lock(&vmu_bus)
#define VMU_BUS_UNLOCK() mutex_unlock(&vmu_bus)
#else
/* (no screen is written in any other build: the saves take no lock they do not need) */
#define VMU_BUS_LOCK() ((void)0)
#define VMU_BUS_UNLOCK() ((void)0)
#endif

/* ---------- what is kept */

int halo_dc_vmu_keeps(const char *name)
{
	if (!strncasecmp(name, "u\\", 2) || !strcasecmp(name, "u"))
		return 1;
	/* (the recordings are the game's films: too large) */
	if (!strncasecmp(name, "z\\saved\\recordings", 18))
		return 0;
	if (!strncasecmp(name, "z\\saved\\", 8) || !strcasecmp(name, "z\\saved"))
		return 1;
	/* z:\lastprof.txt, lastmpvr.txt, lastmpmp.txt, last_solo.txt and
	last_language.dat */
	return !strncasecmp(name, "z\\last", 6);
}

/* ---------- the files, in memory (under the save root's lock) */

struct vmu_file
{
	struct vmu_file *next;
	void *data;
	size_t size;
	char name[];
};

static struct vmu_file *files = NULL;

/* a change not yet on the VMU, and the writer's wake-up */
static int dirty = 0;
static semaphore_t wake;
static int writer_started = 0;

static void changed(void)
{
	dirty = 1;
	if (writer_started)
		sem_signal(&wake);
}

void halo_dc_vmu_directories_changed(void)
{
	changed();
}

static struct vmu_file **file_link(const char *name)
{
	struct vmu_file **link;

	for (link = &files; *link; link = &(*link)->next)
	{
		if (!strcasecmp((*link)->name, name))
			break;
	}
	return link;
}

static int file_put(const char *name, void *data, size_t size)
{
	struct vmu_file **link = file_link(name);
	struct vmu_file *file = *link;

	if (!file)
	{
		if ((file = calloc(1, sizeof(*file) + strlen(name) + 1)) == NULL)
		{
			errno = ENOMEM;
			return -1;
		}
		strcpy(file->name, name);
		*link = file;
	}
	free(file->data);
	file->data = data;
	file->size = size;
	return 0;
}

/* (a copy: the store keeps its own while the file is open, which is what
the VMU gets meanwhile) */
static int vmu_store_load(const char *name, void **data, size_t *size)
{
	struct vmu_file *file = *file_link(name);
	void *copy;

	if (!file)
	{
		errno = ENOENT;
		return -1;
	}
	if ((copy = malloc(file->size ? file->size : 1)) == NULL)
	{
		errno = ENOMEM;
		return -1;
	}
	memcpy(copy, file->data, file->size);
	*data = copy;
	*size = file->size;
	return 0;
}

static int vmu_store_save(const char *name, void *data, size_t size)
{
	if (file_put(name, data, size) != 0)
		return -1;
	changed();
	return 0;
}

static int vmu_store_remove(const char *name)
{
	struct vmu_file **link = file_link(name);
	struct vmu_file *file = *link;

	if (!file)
	{
		errno = ENOENT;
		return -1;
	}
	*link = file->next;
	free(file->data);
	free(file);
	changed();
	return 0;
}

static void vmu_store_list(void (*each)(const char *name, size_t size, void *context), void *context)
{
	struct vmu_file *file;

	for (file = files; file; file = file->next)
		each(file->name, file->size, context);
}

const struct save_store halo_dc_vmu_store =
{
	vmu_store_load, vmu_store_save, vmu_store_remove, vmu_store_list, 0
};

/* ---------- the files as bytes

Each entry: its kind (a byte), its name's length (a byte), a file's size
(4 bytes, little-endian), the name, a file's contents. The last entry's
kind is 0. Entries are in name order, so the same files are the same bytes
(and a write of them is skipped). */

enum
{
	_entry_end,
	_entry_file,
	_entry_directory,
};

struct entry
{
	int kind;
	const char *name;
	const void *data;
	size_t size;
};

struct entries
{
	struct entry *entries;
	int count;
	int capacity;
	size_t bytes;
	int failed;
};

static void entries_add(struct entries *entries, int kind, const char *name, const void *data, size_t size)
{
	size_t length = strlen(name);
	struct entry *entry;

	if (length > 255 || !halo_dc_vmu_keeps(name))
		return;
	if (entries->count == entries->capacity)
	{
		int capacity = entries->capacity ? entries->capacity * 2 : 32;
		struct entry *grown = realloc(entries->entries, capacity * sizeof(*grown));

		if (!grown)
		{
			entries->failed = 1;
			return;
		}
		entries->entries = grown;
		entries->capacity = capacity;
	}
	entry = &entries->entries[entries->count++];
	entry->kind = kind;
	entry->name = name;
	entry->data = data;
	entry->size = size;
	entries->bytes += 2 + (kind == _entry_file ? 4 + size : 0) + length;
}

static void entries_add_directory(const char *name, void *context)
{
	/* (the names are the save root's, gone at its unlock: a copy) */
	char *copy = strdup(name);

	if (!copy)
	{
		((struct entries *)context)->failed = 1;
		return;
	}
	entries_add(context, _entry_directory, copy, NULL, 0);
}

static int entry_order(const void *a, const void *b)
{
	const struct entry *first = a, *second = b;

	if (first->kind != second->kind)
		return first->kind - second->kind;
	return strcmp(first->name, second->name);
}

static void put_u32(unsigned char *bytes, uint32_t value)
{
	bytes[0] = value;
	bytes[1] = value >> 8;
	bytes[2] = value >> 16;
	bytes[3] = value >> 24;
}

static uint32_t get_u32(const unsigned char *bytes)
{
	return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

/* the files and directories now, as bytes (under the lock); NULL without
the memory */
static unsigned char *files_to_bytes(size_t *size, int *file_count)
{
	struct entries entries = { NULL, 0, 0, 1, 0 };
	struct vmu_file *file;
	unsigned char *bytes = NULL, *at;
	int index;

	*file_count = 0;
	for (file = files; file; file = file->next)
		entries_add(&entries, _entry_file, file->name, file->data, file->size);
	*file_count = entries.count;
	halo_dc_save_directories(entries_add_directory, &entries);
	if (!entries.failed)
		bytes = malloc(entries.bytes);
	if (bytes)
	{
		qsort(entries.entries, entries.count, sizeof(*entries.entries), entry_order);
		at = bytes;
		for (index = 0; index < entries.count; index++)
		{
			const struct entry *entry = &entries.entries[index];
			size_t length = strlen(entry->name);

			*at++ = entry->kind;
			*at++ = length;
			if (entry->kind == _entry_file)
			{
				put_u32(at, entry->size);
				at += 4;
			}
			memcpy(at, entry->name, length);
			at += length;
			if (entry->kind == _entry_file)
			{
				memcpy(at, entry->data, entry->size);
				at += entry->size;
			}
		}
		*at++ = _entry_end;
		*size = at - bytes;
	}
	for (index = 0; index < entries.count; index++)
	{
		if (entries.entries[index].kind == _entry_directory)
			free((char *)entries.entries[index].name);
	}
	free(entries.entries);
	return bytes;
}

/* the files and directories from bytes (at start-up, under the lock) */
static int bytes_to_files(const unsigned char *bytes, size_t size, int *file_count)
{
	const unsigned char *at = bytes, *end = bytes + size;
	char name[256];

	*file_count = 0;
	while (at < end && *at != _entry_end)
	{
		int kind = *at++;
		size_t length, file_size = 0;

		if (at >= end)
			return -1;
		length = *at++;
		if (kind == _entry_file)
		{
			if (end - at < 4)
				return -1;
			file_size = get_u32(at);
			at += 4;
		}
		if ((size_t)(end - at) < length || (size_t)(end - at - length) < file_size || !length)
			return -1;
		memcpy(name, at, length);
		name[length] = '\0';
		at += length;
		if (kind == _entry_file)
		{
			void *data = malloc(file_size ? file_size : 1);

			if (!data)
				return -1;
			memcpy(data, at, file_size);
			at += file_size;
			if (file_put(name, data, file_size) != 0)
			{
				free(data);
				return -1;
			}
			(*file_count)++;
		}
		else if (kind == _entry_directory)
		{
			halo_dc_save_directory_add(name);
		}
		else
		{
			return -1;
		}
	}
	return at < end ? 0 : -1;
}

/* ---------- the VMU file */

/* the payload, after the VMS header; then the deflated bytes */
struct container
{
	char magic[4];
	unsigned char version[4];
	unsigned char identity[4];
	unsigned char generation[4];
	unsigned char size[4];
	unsigned char crc[4];
};

#define CONTAINER_MAGIC "HLDC"
#define CONTAINER_VERSION 1

/* the save (in memory) and what is on the VMU */
static uint32_t identity = 0;
static uint32_t generation = 0;
/* the VMU written to (or loaded from), or none yet (-1) */
static int vmu_port = -1, vmu_unit = -1;
/* the bytes last written, so the same ones are not written again */
static int written = 0;
static uint32_t written_crc = 0;
static size_t written_size = 0;
/* port (phase PF, the saves' safety, 2026-11-23): the files' CRC at the writer's first look (the start-up's own writes
done), and whether the write being made may take a card's save in place of this run's (flush_locked: nothing loaded,
nothing written, nothing changed since) */
static int first_crc_set = 0;
static uint32_t first_crc = 0;
static int adopt_allowed = 0;

#ifdef HALO_DC_VMU_SAFETY_TEST
/* CHECK ONLY (build.py --vmu-safety-test MODE): the card hidden for the run's first 20 s, then the writer's first 3
reads of it failed (its files there, not read back); MODE 2 also writes a file of the run's own at 12 s */
#define SAFETY_HIDDEN_MS 20000
static int safety_bad_reads = 3;

static int safety_hidden(void)
{
	return timer_ms_gettime64() < SAFETY_HIDDEN_MS;
}
#endif

static uint8_t icon_bitmap[512];
static uint16_t icon_palette[16];

enum
{
	_icon_space,
	_icon_star,
	_icon_sea_dark,
	_icon_sea_light,
	_icon_land,
	_icon_ring_far,
	_icon_ring_near,
	_icon_ring_inside,
	NUMBER_OF_ICON_COLORS
};

static const uint16_t icon_colors[NUMBER_OF_ICON_COLORS] =
{
	0xF012, /* space */
	0xFFFF, /* a star */
	0xF137, /* the planet's sea, in shadow */
	0xF49C, /* and in light */
	0xF5A5, /* its land */
	0xF89A, /* the ring's far side, behind the planet */
	0xFDEF, /* its near side */
	0xF668, /* its inside face */
};

/* Halo's ring round its planet, seen from above its plane */
static void draw_icon(void)
{
	static const unsigned char stars[][2] = { { 3, 3 }, { 27, 5 }, { 8, 27 }, { 29, 26 }, { 22, 2 }, { 2, 18 } };
	int x, y, star;

	memcpy(icon_palette, icon_colors, sizeof(icon_colors));
	for (y = 0; y < 32; y++)
	{
		for (x = 0; x < 32; x++)
		{
			float dx = x + 0.5f - 16.0f, dy = y + 0.5f - 16.0f;
			/* the ring: an ellipse 29 pixels wide, its band thick at the
			sides and thin at the front and back */
			float ring = sqrtf((dx / 14.5f) * (dx / 14.5f) + (dy / 6.0f) * (dy / 6.0f));
			int in_ring = ring >= 0.76f && ring <= 1.0f;
			/* the planet: centred a little above the ring's centre */
			float px = dx, py = dy + 1.5f;
			int in_planet = px * px + py * py <= 7.0f * 7.0f;
			int color = _icon_space;

			if (in_planet)
			{
				float lx = px + 3.0f, ly = py + 4.0f;
				float ax = px + 2.5f, ay = py + 2.0f, bx = px - 3.0f, by = py - 2.5f;

				color = lx * lx + ly * ly < 40.0f ? _icon_sea_light : _icon_sea_dark;
				if (ax * ax + ay * ay < 6.0f || bx * bx + by * by < 5.0f)
					color = _icon_land;
			}
			if (in_ring && (dy >= 0.0f || !in_planet))
				color = ring < 0.84f ? _icon_ring_inside : dy >= 0.0f ? _icon_ring_near : _icon_ring_far;
			if (x & 1)
				icon_bitmap[y * 16 + x / 2] |= color;
			else
				icon_bitmap[y * 16 + x / 2] = color << 4;
		}
	}
	for (star = 0; star < (int)(sizeof(stars) / sizeof(stars[0])); star++)
	{
		int sx = stars[star][0], sy = stars[star][1];
		uint8_t *pixel = &icon_bitmap[sy * 16 + sx / 2];

		*pixel = sx & 1 ? (*pixel & 0xF0) | _icon_star : (*pixel & 0x0F) | (_icon_star << 4);
	}
}

/* the VMU file of the bytes, whole blocks (vmufs_write reads whole blocks
from its buffer); NULL without the memory */
static uint8_t *pack(const unsigned char *bytes, size_t size, uint32_t crc, uint32_t file_generation, int *file_size)
{
	struct container *container;
	unsigned char *payload;
	size_t bound = size + size / 1000 + 64;
	z_stream stream;
	vmu_pkg_t package;
	uint8_t *file = NULL, *padded;
	int built_size, result;

	if ((payload = malloc(sizeof(*container) + bound)) == NULL)
		return NULL;
	memset(&stream, 0, sizeof(stream));
	if (deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED, DEFLATE_WINDOW_BITS, DEFLATE_MEMORY_LEVEL,
		Z_DEFAULT_STRATEGY) != Z_OK)
	{
		free(payload);
		return NULL;
	}
	stream.next_in = (Bytef *)bytes;
	stream.avail_in = size;
	stream.next_out = payload + sizeof(*container);
	stream.avail_out = bound;
	result = deflate(&stream, Z_FINISH);
	deflateEnd(&stream);
	if (result != Z_STREAM_END)
	{
		free(payload);
		return NULL;
	}
	container = (struct container *)payload;
	memcpy(container->magic, CONTAINER_MAGIC, 4);
	put_u32(container->version, CONTAINER_VERSION);
	put_u32(container->identity, identity);
	put_u32(container->generation, file_generation);
	put_u32(container->size, size);
	put_u32(container->crc, crc);

	memset(&package, 0, sizeof(package));
	strcpy(package.desc_short, VMU_SHORT_DESCRIPTION);
	strcpy(package.desc_long, VMU_LONG_DESCRIPTION);
	strcpy(package.app_id, VMU_APP_ID);
	package.icon_cnt = 1;
	package.icon_anim_speed = 0;
	package.eyecatch_type = VMUPKG_EC_NONE;
	memcpy(package.icon_pal, icon_palette, sizeof(icon_palette));
	package.icon_data = icon_bitmap;
	package.data = payload;
	package.data_len = sizeof(*container) + stream.total_out;
	result = vmu_pkg_build(&package, &file, &built_size);
	free(payload);
	if (result != 0)
		return NULL;
	*file_size = (built_size + VMU_BLOCK_SIZE - 1) / VMU_BLOCK_SIZE * VMU_BLOCK_SIZE;
	if ((padded = realloc(file, *file_size)) == NULL)
	{
		free(file);
		return NULL;
	}
	memset(padded + built_size, 0, *file_size - built_size);
	return padded;
}

/* a VMU file's save, checked: its identity and generation, and its bytes
when asked for (malloc's) */
struct unpacked
{
	uint32_t identity;
	uint32_t generation;
	unsigned char *bytes;
	size_t size;
};

static int unpack(uint8_t *file, int file_size, int want_bytes, struct unpacked *unpacked)
{
	vmu_pkg_t package;
	const struct container *container;
	z_stream stream;
	unsigned char *bytes;
	size_t size;
	int result;

	memset(unpacked, 0, sizeof(*unpacked));
	if (file_size < (int)sizeof(vmu_hdr_t) || vmu_pkg_parse(file, file_size, &package) != 0 ||
		strcmp(package.app_id, VMU_APP_ID) || package.data_len < (int)sizeof(*container))
	{
		return -1;
	}
	container = (const struct container *)package.data;
	if (memcmp(container->magic, CONTAINER_MAGIC, 4) || get_u32(container->version) != CONTAINER_VERSION)
		return -1;
	unpacked->identity = get_u32(container->identity);
	unpacked->generation = get_u32(container->generation);
	if (!want_bytes)
		return 0;
	size = get_u32(container->size);
	if (size > 1024 * 1024 || (bytes = malloc(size ? size : 1)) == NULL)
		return -1;
	memset(&stream, 0, sizeof(stream));
	if (inflateInit2(&stream, DEFLATE_WINDOW_BITS) != Z_OK)
	{
		free(bytes);
		return -1;
	}
	stream.next_in = (Bytef *)(container + 1);
	stream.avail_in = package.data_len - sizeof(*container);
	stream.next_out = bytes;
	stream.avail_out = size;
	result = inflate(&stream, Z_FINISH);
	inflateEnd(&stream);
	if (result != Z_STREAM_END || stream.total_out != size ||
		crc32(0, bytes, size) != get_u32(container->crc))
	{
		free(bytes);
		return -1;
	}
	unpacked->bytes = bytes;
	unpacked->size = size;
	return 0;
}

static int dirent_is(const vmu_dir_t *entry, const char *name)
{
	char entry_name[VMU_FILENAME_SIZE + 1];

	memcpy(entry_name, entry->filename, VMU_FILENAME_SIZE);
	entry_name[VMU_FILENAME_SIZE] = '\0';
	return !strcmp(entry_name, name);
}

/* the saves on a VMU: which names are there, and which hold a valid save */
struct vmu_saves
{
	int present[VMU_NAME_COUNT];
	int valid[VMU_NAME_COUNT];
	int blocks[VMU_NAME_COUNT];
	struct unpacked saves[VMU_NAME_COUNT];
};

static int read_saves(maple_device_t *device, int want_bytes, struct vmu_saves *saves)
{
	vmu_dir_t *directory = NULL;
	int count = 0, index, name;

	memset(saves, 0, sizeof(*saves));
	if (vmufs_readdir(device, &directory, &count) < 0)
		return -1;
	for (index = 0; index < count; index++)
	{
		for (name = 0; name < VMU_NAME_COUNT; name++)
		{
			void *file;
			int file_size;

			if (!dirent_is(&directory[index], vmu_names[name]))
				continue;
			saves->present[name] = 1;
			saves->blocks[name] = directory[index].filesize;
			if (vmufs_read_dirent(device, &directory[index], &file, &file_size) == 0)
			{
				saves->valid[name] = unpack(file, file_size, want_bytes, &saves->saves[name]) == 0;
				free(file);
			}
		}
	}
	free(directory);
	return 0;
}

/* the newest valid save's name, or -1 */
static int newest_save(const struct vmu_saves *saves)
{
	int name, newest = -1;

	for (name = 0; name < VMU_NAME_COUNT; name++)
	{
		if (saves->valid[name] &&
			(newest < 0 || (int32_t)(saves->saves[name].generation - saves->saves[newest].generation) > 0))
		{
			newest = name;
		}
	}
	return newest;
}

static void free_saves(struct vmu_saves *saves)
{
	int name;

	for (name = 0; name < VMU_NAME_COUNT; name++)
		free(saves->saves[name].bytes);
}

static maple_device_t *memory_card(int port, int unit)
{
	maple_device_t *device = maple_enum_dev(port, unit);

	return device && device->valid && (device->info.functions & MAPLE_FUNC_MEMCARD) ? device : NULL;
}

/* ---------- writing */

enum
{
	_problem_none,
	_problem_no_vmu,
	_problem_unplugged,
	_problem_unreadable,
	_problem_another_save,
	_problem_full,
	_problem_write,
	_problem_memory,
};

static int last_problem = _problem_none;

static void report(int problem, char port, int unit, int needed, int free_blocks)
{
	if (problem == last_problem)
		return;
	last_problem = problem;
	switch (problem)
	{
	case _problem_no_vmu:
		dbglog(DBG_WARNING, "halo: vmu: no VMU: the saves are kept in memory until one is plugged in\n");
		break;
	case _problem_unplugged:
		dbglog(DBG_WARNING, "halo: vmu: VMU %c%d was unplugged: the saves are kept in memory until it is "
			"back\n", port, unit);
		break;
	case _problem_unreadable:
		dbglog(DBG_WARNING, "halo: vmu: VMU %c%d could not be read: trying again\n", port, unit);
		break;
	case _problem_another_save:
		dbglog(DBG_WARNING, "halo: vmu: VMU %c%d holds another Halo save, which is not written over: "
			"the saves are kept in memory\n", port, unit);
		break;
	case _problem_full:
		dbglog(DBG_WARNING, "halo: vmu: VMU %c%d is full: the save needs %d blocks, %d are free: "
			"the saves are kept in memory\n", port, unit, needed, free_blocks);
		break;
	case _problem_write:
		dbglog(DBG_WARNING, "halo: vmu: the write to VMU %c%d failed (unplugged?): the save there is "
			"the one before, and this one is tried again\n", port, unit);
		break;
	case _problem_memory:
		dbglog(DBG_WARNING, "halo: vmu: no memory to pack the saves: trying again\n");
		break;
	}
}

/* port (phase PF, the saves' safety): a HALO_SAVE file on the card that did not read back as a save (its read failed,
or its header did not parse). The card's directory was read, so the file is there; a read made while the card is
plugged in, or on a slow port, fails so. It is never deleted or written over: it may be the player's save */
static int saves_unreadable(const struct vmu_saves *saves)
{
	int name;

	for (name = 0; name < VMU_NAME_COUNT; name++)
	{
		if (saves->present[name] && !saves->valid[name])
			return 1;
	}
	return 0;
}

static void files_free_list(struct vmu_file *list)
{
	while (list)
	{
		struct vmu_file *file = list;

		list = file->next;
		free(file->data);
		free(file);
	}
}

void saved_game_files_notify_memory_units_changed(void); /* the game's saved_game_files.c */

/* port (phase PF, the saves' safety): a card plugged in after start-up (none was found then: the run made its own
saves, and a card's of another identity was never written over, so the player's profiles stayed on the card but out of
the game, and what the run made was lost at the reset), when the run has changed nothing since its start-up: the
card's save is taken as the start-up's load would have, and the game told to look at its files again. 2 once taken,
0 to try again (the card's read failed, or a file is open, or a change came meanwhile) */
static int adopt(maple_device_t *device)
{
	struct vmu_saves saves;
	struct vmu_file *kept;
	int newest, result, file_count = 0;

	if (read_saves(device, 1, &saves) != 0)
		return 0;
	newest = newest_save(&saves);
	if (newest < 0 || saves_unreadable(&saves))
	{
		free_saves(&saves);
		return 0;
	}
	halo_dc_save_lock();
	/* (a change since flush_locked looked, or an open file that would give its old contents back at its close) */
	if (dirty || halo_dc_save_kept_open())
	{
		halo_dc_save_unlock();
		free_saves(&saves);
		return 0;
	}
	kept = files;
	files = NULL;
	result = bytes_to_files(saves.saves[newest].bytes, saves.saves[newest].size, &file_count);
	if (result != 0)
	{
		files_free_list(files);
		files = kept;
	}
	else
	{
		files_free_list(kept);
		identity = saves.saves[newest].identity;
		generation = saves.saves[newest].generation;
		written = 1;
		written_crc = crc32(0, saves.saves[newest].bytes, saves.saves[newest].size);
		written_size = saves.saves[newest].size;
		vmu_port = device->port;
		vmu_unit = device->unit;
	}
	halo_dc_save_unlock();
	if (result != 0)
	{
		dbglog(DBG_WARNING, "halo: vmu: %s on VMU %c%d did not unpack: not taken\n", vmu_names[newest],
			'A' + device->port, device->unit);
		free_saves(&saves);
		return 0;
	}
	saved_game_files_notify_memory_units_changed();
	last_problem = _problem_none;
	dbglog(DBG_INFO, "halo: vmu: VMU %c%d plugged in after start-up: its %s taken (%d files, generation %lu), as "
		"nothing had changed since the start\n", 'A' + device->port, device->unit, vmu_names[newest], file_count,
		(unsigned long)generation);
	free_saves(&saves);
	return 2;
}

/* writes the VMU file to the VMU (the one loaded from or written to
before, or else the first found), under the name not in use; nonzero once
it is there (2: a card's save taken instead, adopt) */
static int write_file_locked(uint8_t *file, int file_size, int file_count, size_t size)
{
	maple_device_t *device;
	struct vmu_saves saves;
	int name, newest, target, needed = file_size / VMU_BLOCK_SIZE, free_blocks;
	char port;

	/* (a VMU unplugged is waited for, not replaced by another: the player
	may be swapping cards) */
	if (vmu_port >= 0)
	{
		if ((device = memory_card(vmu_port, vmu_unit)) == NULL)
		{
			report(_problem_unplugged, 'A' + vmu_port, vmu_unit, 0, 0);
			return 0;
		}
	}
	else if ((device = maple_enum_type(0, MAPLE_FUNC_MEMCARD)) == NULL
#ifdef HALO_DC_VMU_SAFETY_TEST
		|| safety_hidden()
#endif
		)
	{
		report(_problem_no_vmu, 0, 0, 0, 0);
		return 0;
	}
	port = 'A' + device->port;
	if (read_saves(device, 0, &saves) != 0)
	{
		report(_problem_unreadable, port, device->unit, 0, 0);
		return 0;
	}
#ifdef HALO_DC_VMU_SAFETY_TEST
	if (safety_bad_reads > 0)
	{
		safety_bad_reads--;
		for (name = 0; name < VMU_NAME_COUNT; name++)
			saves.valid[name] = 0;
		dbglog(DBG_INFO, "halo: vmu safety test: a read of VMU %c%d made to fail (%d more)\n", port, device->unit,
			safety_bad_reads);
	}
#endif
	/* port (phase PF): a file there that did not read back is never deleted or written over (saves_unreadable); the
	read is tried again. Before, it counted as no save: the target's delete took the player's (the console, 2026-11-15:
	a 41-file save on B1 replaced by a run's 2 files) */
	if (saves_unreadable(&saves))
	{
		report(_problem_unreadable, port, device->unit, 0, 0);
		return 0;
	}
	for (name = 0; name < VMU_NAME_COUNT; name++)
	{
		if (saves.valid[name] && saves.saves[name].identity != identity)
		{
			if (adopt_allowed)
				return adopt(device);
			report(_problem_another_save, port, device->unit, 0, 0);
			return 0;
		}
	}
	/* (the newest is kept until the new one is written; a name not in use,
	or holding an older or broken save, takes the new one) */
	newest = newest_save(&saves);
	target = newest == 0 ? 1 : 0;
	if (saves.present[target] && vmufs_delete(device, vmu_names[target]) != 0)
	{
		report(_problem_write, port, device->unit, 0, 0);
		return 0;
	}
	free_blocks = vmufs_free_blocks(device);
	if (free_blocks < needed)
	{
		report(_problem_full, port, device->unit, needed, free_blocks);
		return 0;
	}
	if (vmufs_write(device, vmu_names[target], file, file_size, 0) != 0)
	{
		report(_problem_write, port, device->unit, 0, 0);
		return 0;
	}
	if (newest >= 0)
		vmufs_delete(device, vmu_names[newest]);
	vmu_port = device->port;
	vmu_unit = device->unit;
	last_problem = _problem_none;
	dbglog(DBG_INFO, "halo: vmu: saved %d files (%u bytes, %d blocks) to VMU %c%d as %s, generation %lu; "
		"%d blocks free\n", file_count, (unsigned)size, needed, port, device->unit, vmu_names[target],
		(unsigned long)generation + 1, vmufs_free_blocks(device));
	return 1;
}

/* (port: under the VMU's bus lock, vmu_bus above, in a build with a screen) */
#ifdef HALO_DC_VMU_SAVE_TEST
extern unsigned long halo_dc_vmu_present_failed, halo_dc_vmu_bus_wait_most_us; /* dc_vmu_screen.c */
#endif

static int write_file(uint8_t *file, int file_size, int file_count, size_t size)
{
	int done;
#ifdef HALO_DC_VMU_SAVE_TEST
	uint64_t started = timer_us_gettime64();
#endif

	VMU_BUS_LOCK();
	done = write_file_locked(file, file_size, file_count, size);
	VMU_BUS_UNLOCK();
#ifdef HALO_DC_VMU_SAVE_TEST
	dbglog(DBG_WARNING, "halo: vmu save test: a write took %lu ms (done %d); the screens: %lu writes failed, the longest wait for the bus "
		"%lu ms\n", (unsigned long)((timer_us_gettime64() - started) / 1000), done, halo_dc_vmu_present_failed,
		halo_dc_vmu_bus_wait_most_us / 1000);
#endif
	return done;
}

/* port (2026-11-17, the playtests' saves that sometimes did not carry over): the writer's flush and a flush asked for
(halo_dc_vmu_flush_now) never run at once: two would pack the same generation */
static mutex_t flush_lock = MUTEX_INITIALIZER;

/* writes the saves, when they changed; zero when a write is still owed */
static int flush_locked(void)
{
	unsigned char *bytes;
	uint8_t *file = NULL;
	size_t size = 0;
	uint32_t crc;
	int file_count, file_size, done = 0;

	halo_dc_save_lock();
	if (!dirty)
	{
		halo_dc_save_unlock();
		return 1;
	}
	dirty = 0;
	bytes = files_to_bytes(&size, &file_count);
	halo_dc_save_unlock();
	if (bytes)
	{
		crc = crc32(0, bytes, size);
		if (!first_crc_set)
		{
			first_crc = crc;
			first_crc_set = 1;
		}
		/* (port, phase PF: a card's save may be taken only by a run that loaded none, wrote none and changed nothing
		since its start-up's own writes) */
		adopt_allowed = vmu_port < 0 && !written && crc == first_crc;
		if (written && crc == written_crc && size == written_size)
		{
			free(bytes);
			return 1;
		}
		file = pack(bytes, size, crc, generation + 1, &file_size);
		free(bytes);
	}
	if (!file)
	{
		report(_problem_memory, 0, 0, 0, 0);
	}
	else if ((done = write_file(file, file_size, file_count, size)) == 2)
	{
		/* (the card's save taken: the store's files are its now, and nothing is owed) */
		done = 1;
	}
	else if (done != 0)
	{
		generation++;
		written = 1;
		written_crc = crc;
		written_size = size;
	}
	free(file);
	if (!done)
	{
		halo_dc_save_lock();
		dirty = 1;
		halo_dc_save_unlock();
	}
	return done;
}

static int flush(void)
{
	int done;

	mutex_lock(&flush_lock);
	done = flush_locked();
	mutex_unlock(&flush_lock);
	return done;
}

/* port: the saves written now, not after the writer's quiet second: before the program restarts itself into another mode
(dc_one_program.c; a restart kills the writer with whatever it still owed). A few tries: a write that fails (the bus busy)
is tried again */
void halo_dc_vmu_flush_now(void)
{
	int attempt;

	if (!writer_started)
		return;
	for (attempt = 0; attempt < 3; attempt++)
	{
		if (flush())
			return;
		thd_sleep(300);
	}
}

static void *writer(void *unused)
{
	int owed = 0, waited;

	(void)unused;
	for (;;)
	{
		if (owed)
			sem_wait_timed(&wake, RETRY_MS);
		else
			sem_wait(&wake);
		/* (the rest of a burst of changes) */
		for (waited = 0; waited < QUIET_MAXIMUM_MS; waited += QUIET_MS)
		{
			int more = 0;

			thd_sleep(QUIET_MS);
			while (sem_trywait(&wake) == 0)
				more = 1;
			if (!more)
				break;
		}
		owed = !flush();
	}
	return NULL;
}

#ifdef HALO_DC_VMU_SAVE_TEST
/* build.py --vmu-save-test, CHECK ONLY (2026-11-12): a save every 3 s, 60 times, while the screens update, to show a save and a
screen write never collide (the VMU needs 4 free blocks: a save is 2, the old one is deleted after the new is written). Writes the
user's VMU flash: 120 blocks written in all. Then the newest save is read back and checked. */
static void *save_test(void *unused)
{
	int count;

	(void)unused;
	thd_sleep(8000);
	for (count = 1; count <= 60; count++)
	{
		char *data = calloc(1, 256);

		if (data)
		{
			snprintf(data, 256, "save test %d", count);
			halo_dc_save_lock();
			vmu_store_save("z\\saved\\savetest.txt", data, 256);
			halo_dc_save_unlock();
		}
		thd_sleep(3000);
	}
	thd_sleep(6000);
	{
		maple_device_t *device = vmu_port >= 0 ? memory_card(vmu_port, vmu_unit) : NULL;
		struct vmu_saves saves;
		int newest;

		VMU_BUS_LOCK();
		if (!device || read_saves(device, 0, &saves) != 0)
		{
			VMU_BUS_UNLOCK();
			dbglog(DBG_WARNING, "halo: vmu save test: the read back failed\n");
			return NULL;
		}
		VMU_BUS_UNLOCK();
		newest = newest_save(&saves);
		dbglog(DBG_WARNING, "halo: vmu save test: 60 saves asked for; the newest valid save on the VMU is generation %lu (%s)\n",
			newest >= 0 ? (unsigned long)saves.saves[newest].generation : 0UL, newest >= 0 ? "valid" : "NONE VALID");
		free_saves(&saves);
	}
	return NULL;
}
#endif

#ifdef HALO_DC_VMU_READ_TEST
/* build.py --vmu-read-test, CHECK ONLY (2026-11-12, the unplug hang): the saves' read, read_saves (the root block, the FAT and
the directory), every second on its own thread, so that unplugging a controller lands during or near a read and the retry
path runs ("could not be read: trying again"). Reads only: nothing is ever written. */
/* a pointer left on the stack where vmufs_readdir's uninitialised local lives, then a root block read that fails (a device
that is not on the bus): KOS's own vmufs freed it (build.py --vmufs-unfixed shows that: "freed"), the port's copy does not */
static void __attribute__((noinline)) poison_stack(void *victim)
{
	void *volatile filler[256];
	int index;

	for (index = 0; index < 256; index++)
		filler[index] = victim;
}

static void stale_pointer_test(void)
{
	static maple_device_t absent;
	vmu_dir_t *directory = NULL;
	int count = 0;
	void *victim = malloc(64), *again;
	int result;

	if (!victim)
		return;
	absent.port = 3;
	absent.unit = 1;
	absent.info.functions = MAPLE_FUNC_MEMCARD;
	poison_stack(victim);
	result = vmufs_readdir(&absent, &directory, &count);
	again = malloc(64);
	dbglog(DBG_WARNING, "halo: vmu read test: stale-pointer free: a failed root read returned %d: the pointer on the stack was %s\n",
		result, again == victim ? "FREED (the bug)" : "left alone (fixed)");
	free(again);
	if (again != victim)
		free(victim);
}

static void *read_test(void *unused)
{
	unsigned long reads = 0, failed = 0;

	(void)unused;
	thd_sleep(4000);
	stale_pointer_test();
	for (;;)
	{
		maple_device_t *device;
		struct vmu_saves saves;
		int result;

		thd_sleep(1000);
		device = vmu_port >= 0 ? memory_card(vmu_port, vmu_unit) : maple_enum_type(0, MAPLE_FUNC_MEMCARD);
		if (!device)
		{
			report(vmu_port >= 0 ? _problem_unplugged : _problem_no_vmu, 'A' + (vmu_port >= 0 ? vmu_port : 0),
				vmu_port >= 0 ? vmu_unit : 0, 0, 0);
			continue;
		}
		VMU_BUS_LOCK();
		result = read_saves(device, 0, &saves);
		VMU_BUS_UNLOCK();
		reads++;
		if (result != 0)
		{
			failed++;
			report(_problem_unreadable, 'A' + device->port, device->unit, 0, 0);
			dbglog(DBG_WARNING, "halo: vmu read test: read %lu failed (%lu failed so far)\n", reads, failed);
		}
		else
		{
			free_saves(&saves);
			if (last_problem != _problem_none)
				dbglog(DBG_WARNING, "halo: vmu read test: read %lu worked again\n", reads);
			last_problem = _problem_none;
			if (reads % 30 == 0)
				dbglog(DBG_INFO, "halo: vmu read test: %lu reads, %lu failed\n", reads, failed);
		}
	}
	return NULL;
}
#endif

/* ---------- start-up */

#if defined(HALO_DC_VMU_SAFETY_TEST) && HALO_DC_VMU_SAFETY_TEST == 2
/* (the run's own change, while the card is hidden: a file of its own) */
static void *safety_change(void *unused)
{
	char *data = calloc(1, 64);

	(void)unused;
	thd_sleep(12000);
	if (data)
	{
		strcpy(data, "a change of the run's own");
		halo_dc_save_lock();
		vmu_store_save("z\\saved\\safetytest.txt", data, 64);
		halo_dc_save_unlock();
		dbglog(DBG_INFO, "halo: vmu safety test: the run changed its saves at 12 s\n");
	}
	return NULL;
}
#endif

static uint32_t new_identity(void)
{
	uint32_t value = (uint32_t)timer_us_gettime64() * 2654435761u ^ (uint32_t)time(NULL);

	return value ? value : 1;
}

/* port (2026-11-17): the boot's read of the VMU is tried again. A read that failed once (the bus busy, the card still
answering the scan) left the saves out of the run: the player's profiles were not there, and the new ones were never
written (a VMU that holds a valid save of another identity is not written over). A pad with no card yet is waited for
a little as well: the scan's last answers can come after the first look */
/* port (phase PF, 2026-11-23): 10 tries, 3 s, for a card on any controller (B1 answered later than A's 0.9 s on the
console: the run started without it); and a HALO_SAVE file that did not read back makes the read go again */
#define INIT_READ_ATTEMPTS 10
#define INIT_NO_CARD_ATTEMPTS 10
#define INIT_RETRY_MS 300

void halo_dc_vmu_init(void)
{
	kthread_attr_t attributes = { .stack_size = 16 * 1024, .prio = PRIO_DEFAULT, .label = "vmu saves" };
	maple_device_t *device = NULL;
	struct vmu_saves saves;
	int newest, file_count = 0, attempt, read_result = -1;

	draw_icon();
	sem_init(&wake, 0);
	identity = new_identity();
	for (attempt = 0; attempt < INIT_READ_ATTEMPTS; attempt++)
	{
		device = maple_enum_type(0, MAPLE_FUNC_MEMCARD);
#ifdef HALO_DC_VMU_SAFETY_TEST
		if (safety_hidden())
			device = NULL;
#endif
		if (device)
		{
			read_result = read_saves(device, 1, &saves);
			if (read_result == 0)
			{
				/* (the last try's read is taken as it is: what did not read back is left alone, saves_unreadable) */
				if (!saves_unreadable(&saves) || attempt + 1 >= INIT_READ_ATTEMPTS)
					break;
				free_saves(&saves);
				read_result = -1;
			}
		}
		else if (attempt + 1 >= INIT_NO_CARD_ATTEMPTS || !maple_enum_type(0, MAPLE_FUNC_CONTROLLER))
		{
			break;
		}
		if (attempt + 1 < INIT_READ_ATTEMPTS)
			thd_sleep(INIT_RETRY_MS);
	}
	if (attempt > 0 && device && read_result == 0)
		dbglog(DBG_INFO, "halo: vmu: VMU %c%d read at the %d. try\n", 'A' + device->port, device->unit, attempt + 1);
	if (!device)
	{
		report(_problem_no_vmu, 0, 0, 0, 0);
	}
	else if (read_result != 0)
	{
		report(_problem_unreadable, 'A' + device->port, device->unit, 0, 0);
	}
	else
	{
		vmu_port = device->port;
		vmu_unit = device->unit;
		newest = newest_save(&saves);
		if (newest < 0)
		{
			dbglog(DBG_INFO, "halo: vmu: VMU %c%d has no Halo save yet (%d blocks free)\n",
				'A' + device->port, device->unit, vmufs_free_blocks(device));
		}
		else
		{
			const struct unpacked *save = &saves.saves[newest];
			int result;

			halo_dc_save_lock();
			result = bytes_to_files(save->bytes, save->size, &file_count);
			halo_dc_save_unlock();
			if (result != 0)
			{
				while (files)
				{
					struct vmu_file *file = files;

					files = file->next;
					free(file->data);
					free(file);
				}
				dbglog(DBG_WARNING, "halo: vmu: %s on VMU %c%d did not unpack: starting without it\n",
					vmu_names[newest], 'A' + device->port, device->unit);
			}
			else
			{
				identity = save->identity;
				generation = save->generation;
				written = 1;
				written_crc = crc32(0, save->bytes, save->size);
				written_size = save->size;
				dbglog(DBG_INFO, "halo: vmu: loaded %d files (%u bytes, %d blocks) from VMU %c%d's %s, "
					"generation %lu\n", file_count, (unsigned)save->size, saves.blocks[newest],
					'A' + device->port, device->unit, vmu_names[newest], (unsigned long)generation);
			}
		}
		free_saves(&saves);
	}
	if (thd_create_ex(&attributes, writer, NULL))
		writer_started = 1;
	else
		dbglog(DBG_ERROR, "halo: vmu: no thread to write the saves: they are kept in memory\n");
#if defined(HALO_DC_VMU_SAFETY_TEST) && HALO_DC_VMU_SAFETY_TEST == 2
	{
		kthread_attr_t test_attributes = { .stack_size = 8 * 1024, .prio = PRIO_DEFAULT, .label = "vmu safety test" };

		if (!thd_create_ex(&test_attributes, safety_change, NULL))
			dbglog(DBG_ERROR, "halo: vmu safety test: no thread\n");
	}
#endif
#ifdef HALO_DC_VMU_SAVE_TEST
	{
		kthread_attr_t test_attributes = { .stack_size = 16 * 1024, .prio = PRIO_DEFAULT, .label = "vmu save test" };

		if (!thd_create_ex(&test_attributes, save_test, NULL))
			dbglog(DBG_ERROR, "halo: vmu save test: no thread\n");
	}
#endif
#ifdef HALO_DC_VMU_READ_TEST
	{
		kthread_attr_t test_attributes = { .stack_size = 16 * 1024, .prio = PRIO_DEFAULT, .label = "vmu read test" };

		if (!thd_create_ex(&test_attributes, read_test, NULL))
			dbglog(DBG_ERROR, "halo: vmu read test: no thread\n");
	}
#endif
}
