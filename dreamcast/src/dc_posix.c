/*
DC_POSIX.C

newlib's POSIX file and clock calls, for the units built against the XDK
stand-ins (dc_xbox_*.c), whose <sys/stat.h> is OpenCE's MSVC one.
*/

#define _POSIX_CLOCK_SELECTION 1

#include <errno.h>
#include <sys/stat.h>
#include <time.h>

#include "dc_posix.h"

int halo_dc_make_directory(const char *path)
{
	return mkdir(path, 0777) == 0 || errno == EEXIST;
}

int halo_dc_path_info(const char *path, int *directory, unsigned long long *size, long long *modified)
{
	struct stat status;

	if (stat(path, &status) != 0)
		return 0;
	*directory = S_ISDIR(status.st_mode);
	*size = (unsigned long long)status.st_size;
	*modified = (long long)status.st_mtime;
	return 1;
}

/* KOS has nanosleep, not clock_nanosleep (d3d8_gl.c's vertical blanks) */
int clock_nanosleep(clockid_t clock_id, int flags, const struct timespec *request, struct timespec *remain)
{
	struct timespec now, interval;

	if (!(flags & TIMER_ABSTIME))
		return nanosleep(request, remain) == 0 ? 0 : errno;
	if (clock_gettime(clock_id, &now) != 0)
		return errno;
	interval.tv_sec = request->tv_sec - now.tv_sec;
	interval.tv_nsec = request->tv_nsec - now.tv_nsec;
	if (interval.tv_nsec < 0)
	{
		interval.tv_nsec += 1000000000L;
		interval.tv_sec--;
	}
	if (interval.tv_sec < 0)
		return 0;
	return nanosleep(&interval, NULL) == 0 ? 0 : errno;
}

/* newlib has no pread or pwrite (posix_files.c): a seek and a read, which no
other thread's I/O on the same descriptor may come between */
#include <unistd.h>

#include <malloc.h>
#include <stdint.h>

int halo_dc_video_memory_contains(const void *address); /* dc_pvr.c */

/* a read into the PVR's video memory (the game's texture cache), which
takes no byte writes and no DMA from the disc: through main memory, and
in words */
static ssize_t read_into_video_memory(int fd, void *buffer, size_t count)
{
	static uint32_t *bounce = NULL;
	size_t done = 0;

	if (!bounce && (bounce = memalign(32, 0x4000)) == NULL)
		return -1;
	while (done < count)
	{
		size_t chunk = count - done > 0x4000 ? 0x4000 : count - done;
		ssize_t got = read(fd, bounce, chunk);
		volatile uint32_t *destination = (volatile uint32_t *)((uint8_t *)buffer + done);
		size_t word;

		if (got <= 0)
			return done ? (ssize_t)done : got;
		/* (a last partial word is padded: the texture cache's reads are of
		whole pages) */
		for (word = 0; word < ((size_t)got + 3) / 4; word++)
			destination[word] = bounce[word];
		done += (size_t)got;
		if ((size_t)got < chunk)
			break;
	}
	return (ssize_t)done;
}

#ifdef HALO_DC_PROBE_HITCH
/* PROBE (phase WH): the disc reads' count and time, from any thread (dc_bench.c's hitch) */
#include <arch/timer.h>
volatile unsigned long halo_dc_probe_reads, halo_dc_probe_read_us;
static ssize_t pread_timed(int fd, void *buffer, size_t count, off_t offset);

ssize_t pread(int fd, void *buffer, size_t count, off_t offset)
{
	uint64_t start = timer_us_gettime64();
	ssize_t got = pread_timed(fd, buffer, count, offset);

	halo_dc_probe_reads++;
	halo_dc_probe_read_us += (unsigned long)(timer_us_gettime64() - start);
	return got;
}
#define pread pread_timed
#endif
ssize_t pread(int fd, void *buffer, size_t count, off_t offset)
{
	if (lseek(fd, offset, SEEK_SET) == (off_t)-1)
		return -1;
	if (halo_dc_video_memory_contains(buffer))
		return read_into_video_memory(fd, buffer, count);
	return read(fd, buffer, count);
}
#ifdef HALO_DC_PROBE_HITCH
#undef pread
#endif

ssize_t pwrite(int fd, const void *buffer, size_t count, off_t offset)
{
	if (lseek(fd, offset, SEEK_SET) == (off_t)-1)
		return -1;
	return write(fd, buffer, count);
}

/* ---------- the disc's streamed DMA

KOS refuses a streamed read ("cdrom_stream_request: Previous DMA request is
in progress", read() fails with EIO) while the last one's DMA has not
cleared its flag, which the DMA's interrupt does, or the vertical blank's
handler when the interrupt was missed (cdrom.c). Under the model's
console-like timing that took 2 or 3 blanks, longer than the five tries 5 ms
apart that the reader made. A read of 32 bytes or less at a stream's tail is
not blocking: it holds the G1 bus's semaphore until the interrupt hands it
back. The wait is on that semaphore when it is held, so that it ends when
the DMA does, and a sleep of a tick otherwise. */
#include <kos/sem.h>
#include <kos/thread.h>

extern semaphore_t _g1_ata_sem;

int halo_dc_wait_disc_dma(unsigned int timeout_ms)
{
	if (sem_count(&_g1_ata_sem) > 0)
	{
		thd_sleep(1);
		return 0;
	}
	if (sem_wait_timed(&_g1_ata_sem, timeout_ms) != 0)
		return -1;
	sem_signal(&_g1_ata_sem);
	return 1;
}

/* no file system here reports its free space (the disc is read-only) */
#include <sys/statvfs.h>

int statvfs(const char *path, struct statvfs *buffer)
{
	(void)path;
	(void)buffer;
	errno = ENOSYS;
	return -1;
}

/* newlib declares utimensat and implements none: a file's times are not
kept here (the disc is read-only, and the VMU keeps no times) */
int utimensat(int directory, const char *path, const struct timespec times[2], int flags)
{
	(void)directory;
	(void)path;
	(void)times;
	(void)flags;
	return 0;
}

/* newlib has no pause(); SleepEx(INFINITE) (OpenCE's xbox_kernel.c) waits
in it for ever. KOS delivers no signals, so it never returns */
#include <kos/thread.h>

int pause(void)
{
	for (;;)
		thd_sleep(1000000);
	return -1;
}

/* ---------- reads without the disc's streaming DMA (DIAGNOSTIC, --no-cd-dma)

KOS's ISO 9660 driver streams a read whose buffer is 32-byte aligned by
DMA straight into it. These reads go through a buffer one byte off that
alignment, which KOS reads by its sector cache, and are copied out. */
#ifdef HALO_DC_NO_CD_DMA
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

ssize_t __real_read(int fd, void *buffer, size_t count);

ssize_t __wrap_read(int fd, void *buffer, size_t count)
{
	static unsigned char *bounce = NULL;
	size_t done = 0;

	if (((uintptr_t)buffer & 31) || count < 32)
		return __real_read(fd, buffer, count);
	if (!bounce && (bounce = malloc(0x8000 + 1)) == NULL)
		return __real_read(fd, buffer, count);
	while (done < count)
	{
		size_t chunk = count - done > 0x8000 ? 0x8000 : count - done;
		ssize_t got = __real_read(fd, bounce + 1, chunk);

		if (got < 0)
			return done ? (ssize_t)done : got;
		memcpy((unsigned char *)buffer + done, bounce + 1, (size_t)got);
		done += (size_t)got;
		if ((size_t)got < chunk)
			break;
	}
	return (ssize_t)done;
}
#endif
