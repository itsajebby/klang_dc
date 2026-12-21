/*
DC_SAVE_STORE.H

The save root's flat stores (dreamcast/src/dc_save_store.c): the directory
tree is kept over one, which is /ram's or the VMU's (dc_save_vmu.c) by a
file's name. A name is the file's whole path under the save root, with
backslashes ("z\saved\hdmu.map").
*/

#ifndef DC_SAVE_STORE_H
#define DC_SAVE_STORE_H

#include <stddef.h>

struct save_store
{
	/* the file's contents, which the caller owns (malloc's) until it gives
	them back to save; ENOENT when there is no such file */
	int (*load)(const char *name, void **data, size_t *size);
	/* replaces the file, taking data (which may be NULL when size is 0) */
	int (*save)(const char *name, void *data, size_t size);
	int (*remove)(const char *name);
	/* each file's name and size */
	void (*list)(void (*each)(const char *name, size_t size, void *context), void *context);
	/* nonzero when load takes the file out of the store, so that a file
	loaded and not changed is still given back */
	int load_takes_file;
};

/* ---------- dc_save_store.c's, for the VMU's store */

/* the save root's lock, which every store call is made under */
void halo_dc_save_lock(void);
void halo_dc_save_unlock(void);
/* the directory table (under the lock): each directory's name, and one
added (as when the VMU's are loaded at start-up) */
void halo_dc_save_directories(void (*each)(const char *name, void *context), void *context);
int halo_dc_save_directory_add(const char *name);
/* how many of the VMU's files are open now (under the lock) */
int halo_dc_save_kept_open(void);

/* ---------- dc_save_vmu.c's */

extern const struct save_store halo_dc_vmu_store;

/* whether a file or directory belongs on the VMU (the profiles, playlists
and the last-used names), not in /ram (the checkpoint, the map caches) */
int halo_dc_vmu_keeps(const char *name);
/* loads the saves of the first VMU found, before the save root is mounted,
and starts the thread that writes them back */
void halo_dc_vmu_init(void);
/* the saves written to the VMU now, not after the writer's quiet second (before the one program restarts itself) */
void halo_dc_vmu_flush_now(void);
/* the directory table changed (under the lock) */
void halo_dc_vmu_directories_changed(void);

#endif
