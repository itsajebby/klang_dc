/*
DC_POSIX.H

dreamcast/src/dc_posix.c: newlib's POSIX calls for the XDK-facing units.
*/

#ifndef __HALO_DC_POSIX_H
#define __HALO_DC_POSIX_H

/* nonzero when the directory exists afterwards */
int halo_dc_make_directory(const char *path);
/* nonzero when the path exists; modified is in seconds since 1970 */
int halo_dc_path_info(const char *path, int *directory, unsigned long long *size, long long *modified);

/* waits for the disc's last streamed DMA to end: 1 when the G1 bus's
semaphore was held and given back, 0 after a tick's sleep when it was free,
-1 when it was held for timeout_ms */
int halo_dc_wait_disc_dma(unsigned int timeout_ms);

#endif
