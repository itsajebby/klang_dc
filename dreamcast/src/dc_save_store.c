/*
DC_SAVE_STORE.C

The save root (paths.saves, dc_config.c): every Xbox drive but d:\, which
OpenCE's xbox_files.c translates to /saves/<drive>/<path>. It is a KOS
file system of its own, mounted at /saves, so xbox_files.c and
posix_files.c run unchanged on it: their open, stat, mkdir, rmdir, rename,
unlink, opendir and readdir all come here.

The game needs a tree (z:\saved\player_profiles\default_profile\00.sav),
and KOS's /ram has no mkdir. So the tree lives here, on top of a flat store
of whole files:
- a directory is an entry in a table (a directory with a file under it
  exists without one, so a store that keeps files from an earlier run, as
  the VMU's does, brings their directories back; the VMU keeps the table's
  directories too)
- a file is one file of the store, named by its whole path, with the
  separators as backslashes ("z\saved\player_profiles\default_profile\00.sav")
- an open file's contents are here, in memory, from its first open to its
  last close, which gives them back to the store. So several handles may
  share it, it may be truncated, and nothing of the store's own limits
  shows through (/ram takes one writer and no readers beside it, has no
  truncate or rename, and its stat reports a file's buffer, not its size)

The store is struct save_store (dc_save_store.h), chosen by a file's name:
- the VMU's (dc_save_vmu.c) for what the player keeps: z:\saved\ (the
  profiles, the playlists and the hard drive's mapfile, hdmu.map), u:\ (the
  profiles' save-game folders) and z:\'s last-used names. Its files are in
  memory here, and written to the VMU, all of them in one file, a moment
  after each change
- /ram's for the rest: z:\savegame.bin (the game state at a checkpoint),
  z:\'s map caches and temporary files, and the recordings. /ram's hands
  its buffers over without copies (fs_ramdisk_detach and fs_ramdisk_attach)

statvfs stays unanswered (dc_posix.c): the game asks GetDiskFreeSpaceEx for
40 MB free on the hard drive before it makes a profile, which no VMU has,
and takes a failure for enough.
*/

#include <kos.h>
#include <kos/fs_ramdisk.h>

#include "dc_save_store.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define SAVE_ROOT "/saves"
#define SAVE_PATH_MAX 256
#define SAVE_DIRECTORY_MAX 64

/* ---------- the flat stores */

/* /ram: the files are in the ramdisk's root, and load and save move their
buffers in and out of it */
#define RAM_STORE "/ram/"

static int ram_store_name(const char *name, char *path)
{
	if (strlen(RAM_STORE) + strlen(name) >= SAVE_PATH_MAX)
	{
		errno = ENAMETOOLONG;
		return 0;
	}
	strcpy(path, RAM_STORE);
	strcat(path, name);
	return 1;
}

/* (fs_ramdisk_detach and fs_ramdisk_attach name a file from the ramdisk's
root, without /ram) */
static int ram_store_load(const char *name, void **data, size_t *size)
{
	if (fs_ramdisk_detach(name, data, size) != 0)
	{
		errno = ENOENT;
		return -1;
	}
	return 0;
}

static int ram_store_save(const char *name, void *data, size_t size)
{
	if (fs_ramdisk_attach(name, data, size) != 0)
	{
		errno = ENOSPC;
		return -1;
	}
	return 0;
}

static int ram_store_remove(const char *name)
{
	char path[SAVE_PATH_MAX];

	if (!ram_store_name(name, path))
		return -1;
	return fs_unlink(path);
}

static void ram_store_list(void (*each)(const char *name, size_t size, void *context), void *context)
{
	file_t directory = fs_open(RAM_STORE, O_RDONLY | O_DIR);
	const dirent_t *entry;

	if (directory == FILEHND_INVALID)
		return;
	while ((entry = fs_readdir(directory)) != NULL)
	{
		if (entry->size >= 0)
			each(entry->name, (size_t)entry->size, context);
	}
	fs_close(directory);
}

static const struct save_store ram_store =
{
	ram_store_load, ram_store_save, ram_store_remove, ram_store_list, 1
};

/* the two, by name */
static const struct save_store *store_for(const char *name)
{
	return halo_dc_vmu_keeps(name) ? &halo_dc_vmu_store : &ram_store;
}

static int routed_load(const char *name, void **data, size_t *size)
{
	return store_for(name)->load(name, data, size);
}

static int routed_save(const char *name, void *data, size_t size)
{
	return store_for(name)->save(name, data, size);
}

static int routed_remove(const char *name)
{
	return store_for(name)->remove(name);
}

static void routed_list(void (*each)(const char *name, size_t size, void *context), void *context)
{
	halo_dc_vmu_store.list(each, context);
	ram_store.list(each, context);
}

static const struct save_store routed_store =
{
	routed_load, routed_save, routed_remove, routed_list, 0
};

static const struct save_store *store = &routed_store;

/* whether loading the file took it out of its store */
static int store_takes_file(const char *name)
{
	return store_for(name)->load_takes_file;
}

/* ---------- paths

A path here is relative to the save root, without leading or trailing
slashes ("z/saved"; the root is ""). Names compare case-insensitively, like
the Xbox's FATX volumes. */

static int normalize_path(const char *path, char *normalized)
{
	size_t length = 0;

	while (*path)
	{
		while (*path == '/')
			path++;
		if (!*path)
			break;
		if (length)
			normalized[length++] = '/';
		while (*path && *path != '/')
		{
			if (length + 1 >= SAVE_PATH_MAX)
			{
				errno = ENAMETOOLONG;
				return 0;
			}
			normalized[length++] = *path++;
		}
	}
	normalized[length] = '\0';
	return 1;
}

static void path_to_name(const char *path, char *name)
{
	for (; *path; path++)
		*name++ = *path == '/' ? '\\' : *path;
	*name = '\0';
}

static void name_to_path(const char *name, char *path)
{
	for (; *name; name++)
		*path++ = *name == '\\' ? '/' : *name;
	*path = '\0';
}

/* whether path is under directory, at any depth */
static int path_is_under(const char *path, const char *directory)
{
	size_t length = strlen(directory);

	if (!length)
		return *path != '\0';
	return strncasecmp(path, directory, length) == 0 && path[length] == '/';
}

static void parent_of(const char *path, char *parent)
{
	const char *slash = strrchr(path, '/');
	size_t length = slash ? (size_t)(slash - path) : 0;

	memcpy(parent, path, length);
	parent[length] = '\0';
}

/* ---------- open files */

struct save_file
{
	struct save_file *next;
	char path[SAVE_PATH_MAX];
	unsigned char *data;
	size_t size;
	size_t capacity;
	int references;
	int changed;
};

static struct save_file *open_files = NULL;

static struct save_file *open_file_find(const char *path)
{
	struct save_file *file;

	for (file = open_files; file; file = file->next)
	{
		if (!strcasecmp(file->path, path))
			return file;
	}
	return NULL;
}

/* ---------- what exists */

static char *directories[SAVE_DIRECTORY_MAX];

static mutex_t save_lock = MUTEX_INITIALIZER;

static int directory_listed(const char *path)
{
	int index;

	for (index = 0; index < SAVE_DIRECTORY_MAX; index++)
	{
		if (directories[index] && !strcasecmp(directories[index], path))
			return index;
	}
	return -1;
}

/* a search of the store's files for one path (its spelling there and its
size), or for any under a directory */
struct store_search
{
	const char *path;
	int under;
	int found;
	char spelling[SAVE_PATH_MAX];
	size_t size;
};

static void store_search_each(const char *name, size_t size, void *context)
{
	struct store_search *search = context;
	char path[SAVE_PATH_MAX];

	if (search->found || strlen(name) >= SAVE_PATH_MAX)
		return;
	name_to_path(name, path);
	if (search->under ? path_is_under(path, search->path) : !strcasecmp(path, search->path))
	{
		search->found = 1;
		strcpy(search->spelling, path);
		search->size = size;
	}
}

/* whether a file is at path: open, or in the store */
static int file_exists(const char *path, char *spelling, size_t *size)
{
	struct save_file *file = open_file_find(path);
	struct store_search search = { path, 0, 0, "", 0 };

	if (file)
	{
		if (spelling)
			strcpy(spelling, file->path);
		if (size)
			*size = file->size;
		return 1;
	}
	store->list(store_search_each, &search);
	if (search.found)
	{
		if (spelling)
			strcpy(spelling, search.spelling);
		if (size)
			*size = search.size;
	}
	return search.found;
}

static int directory_has_files(const char *path)
{
	struct save_file *file;
	struct store_search search = { path, 1, 0, "", 0 };

	for (file = open_files; file; file = file->next)
	{
		if (path_is_under(file->path, path))
			return 1;
	}
	store->list(store_search_each, &search);
	return search.found;
}

static int directory_exists(const char *path)
{
	int index;

	if (!*path || directory_listed(path) >= 0)
		return 1;
	for (index = 0; index < SAVE_DIRECTORY_MAX; index++)
	{
		if (directories[index] && path_is_under(directories[index], path))
			return 1;
	}
	return directory_has_files(path);
}

/* ---------- the file system's calls */

enum
{
	_handle_file,
	_handle_directory,
};

struct save_handle
{
	int kind;
	/* a file */
	struct save_file *file;
	size_t position;
	int mode;
	/* a directory: its entries, as they were when it was opened */
	dirent_t *entries;
	int entry_count;
	int next_entry;
};

static struct save_handle *file_handle(void *handle)
{
	struct save_handle *save = handle;

	if (!save || save->kind != _handle_file)
	{
		errno = EBADF;
		return NULL;
	}
	return save;
}

/* a directory's listing: the directories and files immediately in it */
struct listing
{
	const char *directory;
	dirent_t *entries;
	int count;
	int capacity;
};

static void listing_add(struct listing *listing, const char *path, int size)
{
	const char *name;
	size_t length;
	int index;

	if (!path_is_under(path, listing->directory))
		return;
	name = path + (*listing->directory ? strlen(listing->directory) + 1 : 0);
	/* (a path deeper down names a directory immediately in this one) */
	length = strcspn(name, "/");
	if (name[length])
		size = -1;
	if (length >= sizeof(listing->entries[0].name))
		return;
	for (index = 0; index < listing->count; index++)
	{
		if (!strncasecmp(listing->entries[index].name, name, length) && !listing->entries[index].name[length])
			return;
	}
	if (listing->count == listing->capacity)
	{
		int capacity = listing->capacity ? listing->capacity * 2 : 16;
		dirent_t *entries = realloc(listing->entries, capacity * sizeof(*entries));

		if (!entries)
			return;
		listing->entries = entries;
		listing->capacity = capacity;
	}
	memset(&listing->entries[listing->count], 0, sizeof(listing->entries[0]));
	memcpy(listing->entries[listing->count].name, name, length);
	listing->entries[listing->count].size = size;
	listing->entries[listing->count].attr = size < 0 ? O_DIR : 0;
	listing->count++;
}

static void listing_add_stored(const char *name, size_t size, void *context)
{
	char path[SAVE_PATH_MAX];

	if (strlen(name) >= SAVE_PATH_MAX)
		return;
	name_to_path(name, path);
	listing_add(context, path, (int)size);
}

static void *open_directory(const char *path)
{
	struct save_handle *handle;
	struct listing listing = { path, NULL, 0, 0 };
	struct save_file *file;
	int index;

	if (!directory_exists(path))
	{
		errno = file_exists(path, NULL, NULL) ? ENOTDIR : ENOENT;
		return NULL;
	}
	if ((handle = calloc(1, sizeof(*handle))) == NULL)
	{
		errno = ENOMEM;
		return NULL;
	}
	for (index = 0; index < SAVE_DIRECTORY_MAX; index++)
	{
		if (directories[index])
			listing_add(&listing, directories[index], -1);
	}
	for (file = open_files; file; file = file->next)
		listing_add(&listing, file->path, (int)file->size);
	store->list(listing_add_stored, &listing);
	handle->kind = _handle_directory;
	handle->entries = listing.entries;
	handle->entry_count = listing.count;
	return handle;
}

static int file_release(struct save_file *file);

static void *save_open(vfs_handler_t *vfs, const char *requested, int mode)
{
	char path[SAVE_PATH_MAX], parent[SAVE_PATH_MAX], spelling[SAVE_PATH_MAX];
	struct save_handle *handle;
	struct save_file *file;
	int writing = (mode & O_MODE_MASK) != O_RDONLY;
	void *result = NULL;

	(void)vfs;
	if (!normalize_path(requested, path))
		return NULL;
	mutex_lock(&save_lock);
	if (mode & O_DIR)
	{
		result = open_directory(path);
		goto done;
	}
	if (directory_exists(path))
	{
		errno = EISDIR;
		goto done;
	}
	if ((file = open_file_find(path)) == NULL)
	{
		void *data = NULL;
		size_t size = 0;

		if (!file_exists(path, spelling, NULL))
		{
			parent_of(path, parent);
			if (!(mode & O_CREAT) || !directory_exists(parent))
			{
				errno = ENOENT;
				goto done;
			}
			strcpy(spelling, path);
		}
		else
		{
			char name[SAVE_PATH_MAX];

			if ((mode & O_CREAT) && (mode & O_EXCL))
			{
				errno = EEXIST;
				goto done;
			}
			path_to_name(spelling, name);
			if (store->load(name, &data, &size) != 0)
				goto done;
		}
		if ((file = calloc(1, sizeof(*file))) == NULL)
		{
			free(data);
			errno = ENOMEM;
			goto done;
		}
		strcpy(file->path, spelling);
		file->data = data;
		file->size = file->capacity = size;
		/* (a new file is given to the store at its close, empty or not) */
		file->changed = data == NULL;
		file->next = open_files;
		open_files = file;
	}
	else if ((mode & O_CREAT) && (mode & O_EXCL))
	{
		errno = EEXIST;
		goto done;
	}
	if ((handle = calloc(1, sizeof(*handle))) == NULL)
	{
		if (!file->references)
		{
			/* (the file was opened here: give it back) */
			file->references = 1;
			file_release(file);
		}
		errno = ENOMEM;
		goto done;
	}
	handle->kind = _handle_file;
	handle->file = file;
	handle->mode = mode;
	file->references++;
	if (writing && (mode & O_TRUNC) && file->size)
	{
		file->size = 0;
		file->changed = 1;
	}
	if (mode & O_APPEND)
		handle->position = file->size;
	result = handle;
done:
	mutex_unlock(&save_lock);
	return result;
}

/* gives a file whose last handle closed back to the store */
static int file_release(struct save_file *file)
{
	struct save_file **link;
	char name[SAVE_PATH_MAX];
	int result = 0;

	if (--file->references > 0)
		return 0;
	for (link = &open_files; *link != file; link = &(*link)->next)
		;
	*link = file->next;
	path_to_name(file->path, name);
	if (file->changed || store_takes_file(name))
	{
		/* (the store keeps the buffer: without what its growth left over) */
		if (file->size && file->capacity > file->size)
		{
			unsigned char *data = realloc(file->data, file->size);

			if (data)
				file->data = data;
		}
		result = store->save(name, file->data, file->size);
		if (result != 0)
			free(file->data);
	}
	else
	{
		free(file->data);
	}
	free(file);
	return result;
}

static int save_close(void *handle)
{
	struct save_handle *save = handle;
	int result = 0;

	mutex_lock(&save_lock);
	if (save->kind == _handle_file)
		result = file_release(save->file);
	else
		free(save->entries);
	free(save);
	mutex_unlock(&save_lock);
	return result;
}

static ssize_t save_read(void *handle, void *buffer, size_t count)
{
	struct save_handle *save = file_handle(handle);
	size_t available;

	if (!save)
		return -1;
	if ((save->mode & O_MODE_MASK) == O_WRONLY)
	{
		errno = EBADF;
		return -1;
	}
	mutex_lock(&save_lock);
	available = save->position < save->file->size ? save->file->size - save->position : 0;
	if (count > available)
		count = available;
	memcpy(buffer, save->file->data + save->position, count);
	save->position += count;
	mutex_unlock(&save_lock);
	return (ssize_t)count;
}

/* makes a file size bytes long, the new bytes zeros */
static int file_resize(struct save_file *file, size_t size)
{
	if (size > file->capacity)
	{
		size_t capacity = file->capacity ? file->capacity : 512;
		unsigned char *data;

		while (capacity < size)
			capacity *= 2;
		if ((data = realloc(file->data, capacity)) == NULL)
		{
			errno = ENOSPC;
			return -1;
		}
		file->data = data;
		file->capacity = capacity;
	}
	if (size > file->size)
		memset(file->data + file->size, 0, size - file->size);
	file->size = size;
	file->changed = 1;
	return 0;
}

static ssize_t save_write(void *handle, const void *buffer, size_t count)
{
	struct save_handle *save = file_handle(handle);
	ssize_t result = -1;

	if (!save)
		return -1;
	if ((save->mode & O_MODE_MASK) == O_RDONLY)
	{
		errno = EBADF;
		return -1;
	}
	mutex_lock(&save_lock);
	if (save->mode & O_APPEND)
		save->position = save->file->size;
	if (save->position + count <= save->file->size ||
		file_resize(save->file, save->position + count) == 0)
	{
		memcpy(save->file->data + save->position, buffer, count);
		save->position += count;
		save->file->changed = 1;
		result = (ssize_t)count;
	}
	mutex_unlock(&save_lock);
	return result;
}

static off_t save_seek(void *handle, off_t offset, int whence)
{
	struct save_handle *save = file_handle(handle);
	off_t base;

	if (!save)
		return -1;
	switch (whence)
	{
	case SEEK_SET: base = 0; break;
	case SEEK_CUR: base = (off_t)save->position; break;
	case SEEK_END: base = (off_t)save->file->size; break;
	default:
		errno = EINVAL;
		return -1;
	}
	if (base + offset < 0)
	{
		errno = EINVAL;
		return -1;
	}
	/* (past the end, as POSIX: a write there fills the gap with zeros) */
	save->position = (size_t)(base + offset);
	return (off_t)save->position;
}

static off_t save_tell(void *handle)
{
	struct save_handle *save = file_handle(handle);

	return save ? (off_t)save->position : -1;
}

static size_t save_total(void *handle)
{
	struct save_handle *save = file_handle(handle);

	return save ? save->file->size : (size_t)-1;
}

static const dirent_t *save_readdir(void *handle)
{
	struct save_handle *save = handle;

	if (!save || save->kind != _handle_directory)
	{
		errno = EBADF;
		return NULL;
	}
	if (save->next_entry >= save->entry_count)
		return NULL;
	return &save->entries[save->next_entry++];
}

static int save_rewinddir(void *handle)
{
	struct save_handle *save = handle;

	if (!save || save->kind != _handle_directory)
	{
		errno = EBADF;
		return -1;
	}
	save->next_entry = 0;
	return 0;
}

static int save_ioctl(void *handle, int command, va_list arguments)
{
	(void)handle;
	(void)command;
	(void)arguments;
	errno = EINVAL;
	return -1;
}

static int save_fcntl(void *handle, int command, va_list arguments)
{
	struct save_handle *save = handle;

	(void)arguments;
	switch (command)
	{
	case F_GETFL: return save->mode;
	case F_SETFL: case F_GETFD: case F_SETFD: return 0;
	default:
		errno = EINVAL;
		return -1;
	}
}

static void fill_stat(struct stat *status, int directory, size_t size)
{
	memset(status, 0, sizeof(*status));
	status->st_mode = (directory ? S_IFDIR | S_IXUSR | S_IXGRP | S_IXOTH : S_IFREG) |
		S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH;
	status->st_size = directory ? 0 : (off_t)size;
	status->st_nlink = directory ? 2 : 1;
	status->st_blksize = 512;
	status->st_blocks = (status->st_size + 511) / 512;
}

static int save_stat(vfs_handler_t *vfs, const char *requested, struct stat *status, int flag)
{
	char path[SAVE_PATH_MAX];
	size_t size;
	int result = 0;

	(void)vfs;
	(void)flag;
	if (!normalize_path(requested, path))
		return -1;
	mutex_lock(&save_lock);
	if (directory_exists(path))
	{
		fill_stat(status, 1, 0);
	}
	else if (file_exists(path, NULL, &size))
	{
		fill_stat(status, 0, size);
	}
	else
	{
		errno = ENOENT;
		result = -1;
	}
	mutex_unlock(&save_lock);
	return result;
}

static int save_fstat(void *handle, struct stat *status)
{
	struct save_handle *save = handle;

	if (!save)
	{
		errno = EBADF;
		return -1;
	}
	mutex_lock(&save_lock);
	fill_stat(status, save->kind == _handle_directory, save->kind == _handle_file ? save->file->size : 0);
	mutex_unlock(&save_lock);
	return 0;
}

static int save_mkdir(vfs_handler_t *vfs, const char *requested)
{
	char path[SAVE_PATH_MAX], parent[SAVE_PATH_MAX];
	int index, result = -1;

	(void)vfs;
	if (!normalize_path(requested, path))
		return -1;
	mutex_lock(&save_lock);
	parent_of(path, parent);
	if (directory_exists(path) || file_exists(path, NULL, NULL))
	{
		errno = EEXIST;
	}
	else if (!directory_exists(parent))
	{
		errno = ENOENT;
	}
	else
	{
		for (index = 0; index < SAVE_DIRECTORY_MAX && directories[index]; index++)
			;
		if (index == SAVE_DIRECTORY_MAX)
			errno = ENOSPC;
		else if ((directories[index] = strdup(path)) == NULL)
			errno = ENOMEM;
		else
			result = 0;
	}
	if (result == 0)
		halo_dc_vmu_directories_changed();
	mutex_unlock(&save_lock);
	return result;
}

static int save_rmdir(vfs_handler_t *vfs, const char *requested)
{
	char path[SAVE_PATH_MAX];
	int index, result = -1;

	(void)vfs;
	if (!normalize_path(requested, path))
		return -1;
	mutex_lock(&save_lock);
	if (!*path)
	{
		errno = EBUSY;
	}
	else if (!directory_exists(path))
	{
		errno = file_exists(path, NULL, NULL) ? ENOTDIR : ENOENT;
	}
	else if (directory_has_files(path))
	{
		errno = ENOTEMPTY;
	}
	else
	{
		for (index = 0; index < SAVE_DIRECTORY_MAX; index++)
		{
			if (directories[index] && path_is_under(directories[index], path))
				break;
		}
		if (index < SAVE_DIRECTORY_MAX)
		{
			errno = ENOTEMPTY;
		}
		else
		{
			index = directory_listed(path);
			free(directories[index]);
			directories[index] = NULL;
			result = 0;
		}
	}
	if (result == 0)
		halo_dc_vmu_directories_changed();
	mutex_unlock(&save_lock);
	return result;
}

static int save_unlink(vfs_handler_t *vfs, const char *requested)
{
	char path[SAVE_PATH_MAX], spelling[SAVE_PATH_MAX], name[SAVE_PATH_MAX];
	int result = -1;

	(void)vfs;
	if (!normalize_path(requested, path))
		return -1;
	mutex_lock(&save_lock);
	if (directory_exists(path))
	{
		errno = EISDIR;
	}
	else if (open_file_find(path))
	{
		/* (as on the Xbox, an open file is not deleted) */
		errno = EBUSY;
	}
	else if (!file_exists(path, spelling, NULL))
	{
		errno = ENOENT;
	}
	else
	{
		path_to_name(spelling, name);
		result = store->remove(name);
	}
	mutex_unlock(&save_lock);
	return result;
}

/* moves one stored file, which is not open */
static int move_stored_file(const char *from, const char *to)
{
	char from_name[SAVE_PATH_MAX], to_name[SAVE_PATH_MAX];
	void *data;
	size_t size;

	path_to_name(from, from_name);
	path_to_name(to, to_name);
	if (store->load(from_name, &data, &size) != 0)
		return -1;
	if (store->save(to_name, data, size) != 0)
	{
		/* (put it back where it was) */
		if (store->save(from_name, data, size) != 0)
			free(data);
		return -1;
	}
	if (!store_takes_file(from_name))
		store->remove(from_name);
	return 0;
}

/* the stored files under a directory, gathered before any is moved */
struct gathered
{
	const char *directory;
	char (*paths)[SAVE_PATH_MAX];
	int count;
	int capacity;
};

static void gather_each(const char *name, size_t size, void *context)
{
	struct gathered *gathered = context;
	char path[SAVE_PATH_MAX];

	(void)size;
	if (strlen(name) >= SAVE_PATH_MAX)
		return;
	name_to_path(name, path);
	if (!path_is_under(path, gathered->directory))
		return;
	if (gathered->count == gathered->capacity)
	{
		int capacity = gathered->capacity ? gathered->capacity * 2 : 8;
		char (*paths)[SAVE_PATH_MAX] = realloc(gathered->paths, capacity * sizeof(*paths));

		if (!paths)
			return;
		gathered->paths = paths;
		gathered->capacity = capacity;
	}
	strcpy(gathered->paths[gathered->count++], path);
}

static int rename_directory(const char *from, const char *to)
{
	size_t from_length = strlen(from);
	struct gathered gathered = { from, NULL, 0, 0 };
	struct save_file *file;
	int index, result = 0;

	for (file = open_files; file; file = file->next)
	{
		if (path_is_under(file->path, from))
		{
			errno = EBUSY;
			return -1;
		}
	}
	store->list(gather_each, &gathered);
	for (index = 0; index < gathered.count; index++)
	{
		char moved[SAVE_PATH_MAX];

		if (strlen(to) + strlen(gathered.paths[index] + from_length) >= SAVE_PATH_MAX)
		{
			errno = ENAMETOOLONG;
			result = -1;
			continue;
		}
		strcpy(moved, to);
		strcat(moved, gathered.paths[index] + from_length);
		if (move_stored_file(gathered.paths[index], moved) != 0)
			result = -1;
	}
	free(gathered.paths);
	for (index = 0; index < SAVE_DIRECTORY_MAX; index++)
	{
		char *directory = directories[index];
		char *moved;

		if (!directory || (strcasecmp(directory, from) && !path_is_under(directory, from)))
			continue;
		if (strlen(to) + strlen(directory + from_length) >= SAVE_PATH_MAX ||
			(moved = malloc(strlen(to) + strlen(directory + from_length) + 1)) == NULL)
		{
			result = -1;
			continue;
		}
		strcpy(moved, to);
		strcat(moved, directory + from_length);
		free(directory);
		directories[index] = moved;
	}
	/* (a directory known only by its files is one no longer, when it had
	none: keep it) */
	if (directory_listed(to) < 0 && !directory_exists(to))
	{
		for (index = 0; index < SAVE_DIRECTORY_MAX && directories[index]; index++)
			;
		if (index < SAVE_DIRECTORY_MAX)
			directories[index] = strdup(to);
	}
	return result;
}

static int save_rename(vfs_handler_t *vfs, const char *requested_from, const char *requested_to)
{
	char from[SAVE_PATH_MAX], to[SAVE_PATH_MAX], parent[SAVE_PATH_MAX], spelling[SAVE_PATH_MAX];
	struct save_file *file;
	int result = -1;

	(void)vfs;
	if (!normalize_path(requested_from, from) || !normalize_path(requested_to, to))
		return -1;
	mutex_lock(&save_lock);
	parent_of(to, parent);
	if (!*from || !*to || path_is_under(to, from))
	{
		errno = EINVAL;
	}
	else if (!directory_exists(parent))
	{
		errno = ENOENT;
	}
	else if (!strcasecmp(from, to))
	{
		/* (a change of case only: kept as it is) */
		result = 0;
	}
	else if (directory_exists(to) || file_exists(to, NULL, NULL))
	{
		errno = EEXIST;
	}
	else if (directory_exists(from))
	{
		result = rename_directory(from, to);
	}
	else if ((file = open_file_find(from)) != NULL)
	{
		/* (an open file takes its new name now, and to the store at its
		last close) */
		strcpy(file->path, to);
		file->changed = 1;
		path_to_name(from, spelling);
		if (!store_takes_file(spelling))
			store->remove(spelling);
		result = 0;
	}
	else if (file_exists(from, spelling, NULL))
	{
		result = move_stored_file(spelling, to);
	}
	else
	{
		errno = ENOENT;
	}
	if (result == 0)
		halo_dc_vmu_directories_changed();
	mutex_unlock(&save_lock);
	return result;
}

static vfs_handler_t save_vfs =
{
	{
		SAVE_ROOT,
		0,
		0x00010000,
		0,
		NMMGR_TYPE_VFS,
		NMMGR_LIST_INIT
	},
	0, NULL,
	save_open,
	save_close,
	save_read,
	save_write,
	save_seek,
	save_tell,
	save_total,
	save_readdir,
	save_ioctl,
	save_rename,
	save_unlink,
	NULL,               /* mmap */
	NULL,               /* complete */
	save_stat,
	save_mkdir,
	save_rmdir,
	save_fcntl,
	NULL,               /* poll */
	NULL,               /* link */
	NULL,               /* symlink */
	NULL, NULL, NULL,   /* 64-bit seek, tell and total */
	NULL,               /* readlink */
	save_rewinddir,
	save_fstat,
};

/* ---------- for the VMU's store (dc_save_store.h) */

void halo_dc_save_lock(void)
{
	mutex_lock(&save_lock);
}

void halo_dc_save_unlock(void)
{
	mutex_unlock(&save_lock);
}

/* port (phase PF, the saves' safety): how many of the VMU's files are open now (under the lock). A save the VMU's writer
takes from a card plugged in after start-up replaces the store's files, which an open file would write back over at its
close: none may be open then (dc_save_vmu.c) */
int halo_dc_save_kept_open(void)
{
	struct save_file *file;
	char name[SAVE_PATH_MAX];
	int count = 0;

	for (file = open_files; file; file = file->next)
	{
		path_to_name(file->path, name);
		if (halo_dc_vmu_keeps(name))
			count++;
	}
	return count;
}

void halo_dc_save_directories(void (*each)(const char *name, void *context), void *context)
{
	char name[SAVE_PATH_MAX];
	int index;

	for (index = 0; index < SAVE_DIRECTORY_MAX; index++)
	{
		if (directories[index])
		{
			path_to_name(directories[index], name);
			each(name, context);
		}
	}
}

int halo_dc_save_directory_add(const char *name)
{
	char path[SAVE_PATH_MAX];
	int index;

	if (strlen(name) >= SAVE_PATH_MAX)
		return -1;
	name_to_path(name, path);
	if (directory_listed(path) >= 0)
		return 0;
	for (index = 0; index < SAVE_DIRECTORY_MAX && directories[index]; index++)
		;
	if (index == SAVE_DIRECTORY_MAX || (directories[index] = strdup(path)) == NULL)
		return -1;
	return 0;
}

void halo_dc_save_store_init(void)
{
	/* (the VMU's saves first, so the game's first look finds them) */
	halo_dc_vmu_init();
	if (nmmgr_handler_add(&save_vfs.nmmgr) != 0)
		dbglog(DBG_ERROR, "halo: the save root (%s) could not be mounted\n", SAVE_ROOT);
}

/* ---------- newlib's calls that KOS has none of (stubs_generated.c's are
weak, and stop the game) */

/* (only the save root's files may be truncated: the disc is read-only) */
int ftruncate(int descriptor, off_t length)
{
	struct save_handle *save;
	int result;

	if (length < 0)
	{
		errno = EINVAL;
		return -1;
	}
	if (fs_get_handler(descriptor) != &save_vfs)
	{
		errno = EINVAL;
		return -1;
	}
	if ((save = file_handle(fs_get_handle(descriptor))) == NULL)
		return -1;
	if ((save->mode & O_MODE_MASK) == O_RDONLY)
	{
		errno = EBADF;
		return -1;
	}
	mutex_lock(&save_lock);
	result = file_resize(save->file, (size_t)length);
	mutex_unlock(&save_lock);
	return result;
}

/* no file keeps permissions here (nor on the VMU); SetFileAttributes, which
the game calls before each DeleteFile, asks for the read-only bit */
int chmod(const char *path, mode_t mode)
{
	struct stat status;

	(void)mode;
	return stat(path, &status);
}
