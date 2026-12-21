/*
DC_SOUNDS.H

The converted sounds of the map being played: the map container beside it
(dc_dcmap.h, its SNDS section) holds each sound permutation as the AICA
plays it, in a blob no larger than the Xbox samples it replaces. The game's
sound cache reads a sound's samples through cache_file_read
(cache_files_windows.c), which asks here: a converted sound's blob is read
from the container into the cache in place of the Xbox samples, and
dc_aica_sound.c plays it from there with no decoding
(dc_aica_packet_converted). A map without a container, or a sound without a
blob that fits, reads the Xbox samples as before, which are decoded on the
CPU.

Plain C, longs and pointers only: the callers are built with the game's ABI,
this with KOS's.
*/

#ifndef __HALO_DC_SOUNDS_H
#define __HALO_DC_SOUNDS_H

/* the container at path (the map's, .dcm for .map; a KOS path), checked
against the map's length: TRUE if it has sounds */
int dc_sounds_open(const char *path, unsigned long xbox_file_length);
void dc_sounds_close(void);

/* a read of the map, at *offset of *size bytes: if they are a converted
sound's samples, the read of its blob in the container in their place
(*offset and *size become the blob's), and TRUE */
int dc_sounds_redirect(unsigned long *offset, unsigned long *size);

#endif
