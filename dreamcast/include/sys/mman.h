/*
SYS/MMAN.H

KOS has no virtual memory, and newlib no <sys/mman.h>. OpenCE's units that
include it only for what they do not call on the Dreamcast get this empty
one; the Xbox memory calls are dreamcast/src/dc_memory.c's.
*/

#ifndef __HALO_DC_SYS_MMAN_H
#define __HALO_DC_SYS_MMAN_H

#endif
