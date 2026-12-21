/*
RASTERIZER_MEMORY_POOL.C
*/

/* ---------- headers */

#include "cseries.h"
#include "errors.h"
#include "real_math.h"
#include "rasterizer.h"
#include "rasterizer_memory_pool.h"

/* ---------- globals */

/* swapped? */
static void *global_memory_pool;
static long global_memory_index;
/* port: whether the pool ran out, logged once (a frame that runs out
usually means every frame does) */
static boolean pool_exceeded_logged;

/* ---------- public code */

boolean rasterizer_memory_pool_initialize(
	void)
{
	boolean success = TRUE;
	global_memory_pool = match_malloc("c:\\halo\\SOURCE\\rasterizer\\rasterizer_memory_pool.c", 19, RASTERIZER_MEMORY_POOL_SIZE);

	if (!global_memory_pool)
	{
		error(_error_silent, "### ERROR rasterizer failed to allocate global memory pool");
		success = FALSE;
	}

	return success;
}

void rasterizer_memory_pool_begin(
	void)
{
	global_memory_index = 0;

	return;
}

void *rasterizer_memory_alloc(
	const void *src,
	unsigned long size)
{
	void *pointer = NULL;

	if (global_memory_index+size <= RASTERIZER_MEMORY_POOL_SIZE)
	{
		pointer = (byte *)global_memory_pool+global_memory_index;
		global_memory_index+= size;
#ifdef HALO_DC_PROBE_MX_HEAP
		{
			extern long halo_dc_probe_mx_pool_peak; /* port: (phase MX's heap census, a probe) */

			if (global_memory_index > halo_dc_probe_mx_pool_peak)
				halo_dc_probe_mx_pool_peak = global_memory_index;
		}
#endif

		if (src)
		{
			memcpy(pointer, src, size);
		}
	}
	else
	{
#ifdef HALO_DC_PROBE_MX_HEAP
		{
			extern long halo_dc_probe_mx_refused[4]; /* port: (phase PS's check, a probe: the pools' refusals) */

			halo_dc_probe_mx_refused[0]++;
		}
#endif
		if (!pool_exceeded_logged)
		{
			pool_exceeded_logged = TRUE;
			error(_error_silent, "### ERROR rasterizer memory pool exceeded (not logged again)");
		}
	}

	return pointer;
}

const void *rasterizer_memory_alloc_const(
	const void *src,
	unsigned long size)
{
	match_assert("c:\\halo\\SOURCE\\rasterizer\\rasterizer_memory_pool.c", 66, src);
	return rasterizer_memory_alloc(src, size);
}

void rasterizer_memory_pool_end(
	void)
{
	return;
}

void rasterizer_memory_pool_dispose(
	void)
{
	if (global_memory_pool!=NULL)
	{
		match_free("c:\\halo\\SOURCE\\rasterizer\\rasterizer_memory_pool.c", 80, global_memory_pool);
	}

	global_memory_pool = NULL;
	global_memory_index = 0;

	return;
}
