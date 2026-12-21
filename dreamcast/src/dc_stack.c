/*
DC_STACK.C

Each thread of the game and the platform layer paints the unused part of
its stack when it starts (halo_dc_stack_paint), and a build made with
--stacks (dreamcast/build.py) reports every 200 ms how deep each has
reached: the lowest byte no longer painted. A stack that runs out writes
into the heap block below it.
*/

#include <kos.h>
#include <stdio.h>
#include <string.h>

#define PAINT_BYTE 0xA5
#define MAXIMUM_PAINTED_THREADS 16
/* what is left unpainted below the stack pointer at the start */
#define PAINT_MARGIN 256

static struct
{
	unsigned char *bottom;
	unsigned long size;
	const char *label;
	unsigned long peak;
} painted[MAXIMUM_PAINTED_THREADS];
static int painted_count = 0;

void halo_dc_stack_paint(const char *label)
{
	kthread_t *self = thd_get_current();
	unsigned char *bottom = self->stack;
	unsigned char *here = __builtin_frame_address(0);

	if (!bottom || here - PAINT_MARGIN <= bottom || painted_count == MAXIMUM_PAINTED_THREADS)
		return;
	memset(bottom, PAINT_BYTE, (size_t)(here - PAINT_MARGIN - bottom));
	painted[painted_count].bottom = bottom;
	painted[painted_count].size = self->stack_size;
	painted[painted_count].label = label;
	painted_count++;
}

/* a thread that has finished stops being read: its stack goes back to the heap and is overwritten, which the report
would read as the whole stack used (PLAY, 2026-11-13: the main menu's saved-game check read "65,536 of 65,536,
NEARLY OUT" after its thread had ended; while it ran its peak was 22,384 bytes) */
void halo_dc_stack_retire(void)
{
	kthread_t *self = thd_get_current();
	int index;

	for (index = 0; index < painted_count; index++)
	{
		if (painted[index].bottom == (unsigned char *)self->stack)
			painted[index].bottom = NULL;
	}
}

#ifdef HALO_DC_STACKS
static void *stack_report_thread(void *unused)
{
	(void)unused;
	for (;;)
	{
		int index;

		thd_sleep(200);
		for (index = 0; index < painted_count; index++)
		{
			unsigned long untouched = 0;

			if (!painted[index].bottom)
				continue;
			while (untouched < painted[index].size && painted[index].bottom[untouched] == PAINT_BYTE)
				untouched++;
			if (painted[index].size - untouched > painted[index].peak)
			{
				painted[index].peak = painted[index].size - untouched;
				fprintf(stderr, "halo: stack: %s uses %lu of %lu bytes%s\n", painted[index].label,
					painted[index].peak, painted[index].size, untouched < 1024 ? " (NEARLY OUT)" : "");
			}
		}
	}
	return NULL;
}

/* started by main() (dc_main.c) */
void halo_dc_stack_report_start(void)
{
	thd_create(true, stack_report_thread, NULL);
}
#endif
