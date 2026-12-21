/* The builder's POSIX shim for Windows (MinGW-w64): hv_region.c includes hv_prove.c, whose parallel bake forks; the
   region never runs that path. Compile with -I builder/posix_shim on Windows only. */
#ifndef HALO_POSIX_SHIM_WAIT_H
#define HALO_POSIX_SHIM_WAIT_H
#include <sys/types.h>
#define WIFEXITED(s) 1
#define WEXITSTATUS(s) (s)
static int fork(void) { return -1; }
static int wait(int *status) { (void)status; return -1; }
#endif
