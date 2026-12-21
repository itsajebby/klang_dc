/* The builder's POSIX shim for Windows (MinGW-w64): hv_prove.c's timing report; the region never asks for it. */
#ifndef HALO_POSIX_SHIM_RESOURCE_H
#define HALO_POSIX_SHIM_RESOURCE_H
#include <sys/time.h>
struct rusage { struct timeval ru_utime, ru_stime; };
#define RUSAGE_SELF 0
#define RUSAGE_CHILDREN (-1)
static int getrusage(int who, struct rusage *usage) { (void)who; usage->ru_utime.tv_sec = usage->ru_utime.tv_usec = 0;
	usage->ru_stime.tv_sec = usage->ru_stime.tv_usec = 0; return 0; }
#endif
