/*
SYS/STATVFS.H

newlib has no <sys/statvfs.h>. OpenCE's posix_files.c asks it for a disk's
free space; the Dreamcast's statvfs (dc_posix.c) says it cannot tell.
*/

#ifndef __HALO_DC_SYS_STATVFS_H
#define __HALO_DC_SYS_STATVFS_H

struct statvfs
{
	unsigned long f_bsize;
	unsigned long f_frsize;
	unsigned long long f_blocks;
	unsigned long long f_bfree;
	unsigned long long f_bavail;
};

int statvfs(const char *path, struct statvfs *buffer);

#endif
