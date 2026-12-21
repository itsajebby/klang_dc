/*
DC_NODE_KERNEL.C

The tick kernels' self-check (phase N23, dc_node_kernel.h; build.py
--tick-kernels-check): the game's hunks run the C beside each kernel and
count here what differed; each bench line prints the counts
("nodecheck: ..."), and the first differences are told.
*/

#include <stdio.h>

#include "dc_node_kernel.h"

#ifdef HALO_DC_TICK_KERNELS_CHECK
unsigned long dc_node_checks[DC_NODE_CHECK_COUNT][2];
static unsigned long told;

void dc_node_check_differs(int piece, const char *what, unsigned long at)
{
	dc_node_checks[piece][1]++;
	if (told++ < 16)
		printf("halo: tick kernels: %s differs from the C (at %lu)\n", what, at);
}

void halo_dc_tick_kernels_report(unsigned long frames)
{
	static const char *const names[DC_NODE_CHECK_COUNT] = { "child", "continuous", "aiming", "light" };
	int piece;

	if (!frames)
		return;
	printf("nodecheck:");
	for (piece = 0; piece < DC_NODE_CHECK_COUNT; piece++)
		printf(" %s=%lu/%lu", names[piece], dc_node_checks[piece][1], dc_node_checks[piece][0]);
	printf(" (differed/checked, since the start)\n");
}
#endif
