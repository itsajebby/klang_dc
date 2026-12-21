/*
DC_STATUS.C

In a build made with --status (dreamcast/build.py), a thread that prints
every 5 seconds how long the program has run: that the machine still
schedules, while the null renderer draws nothing.
*/

#include <kos.h>
#include <stdio.h>

#ifdef HALO_DC_STATUS

#define STATUS_INTERVAL_MILLISECONDS 2000

extern kthread_t *halo_dc_game_thread; /* dc_main.c */

/* the serial port's registers (SCIF): KOS turns the port off for good when
a write or flush times out (scif.c), which two threads writing at once can
make happen; the status writes its lines to the port itself (DIAGNOSTIC) */
#define SCIF_SCSCR2 (*(volatile uint16_t *)0xFFE80008)
#define SCIF_SCFTDR2 (*(volatile uint8_t *)0xFFE8000C)
#define SCIF_SCFSR2 (*(volatile uint16_t *)0xFFE80010)
#define SCIF_SCFDR2 (*(volatile uint16_t *)0xFFE8001C)

static void serial_put(const char *text)
{
	/* (transmitter off: a W5500 board holds the port, dc_stub.c) */
	if (!(SCIF_SCSCR2 & 0x20))
		return;
#if defined(HALO_DC_SERIAL_PPP)
	/* (task SPP: nor while PPP has it) */
	{
		int dc_serial_ppp_owns_port(void);

		if (dc_serial_ppp_owns_port())
			return;
	}
#endif
	for (; *text; text++)
	{
		int spins = 100000;

		if (*text == '\n')
			serial_put("\r");
		while ((SCIF_SCFDR2 >> 8) >= 16 && spins-- > 0);
		SCIF_SCFTDR2 = (uint8_t)*text;
		SCIF_SCFSR2 &= 0xff9f;
	}
}

static void *status_thread(void *unused)
{
	unsigned long ticks = 0;

	(void)unused;
	dbglog(DBG_INFO, "halo: status: running\n");
	for (;;)
	{
		thd_sleep(STATUS_INTERVAL_MILLISECONDS);
		/* (nothing of the game's is read: before it has started, its state
		is not there to read) */
		{
			char line[96];

			snprintf(line, sizeof(line), "halo: status: tick %lu, game thread sr %08lx pc %08lx\n", ++ticks,
				halo_dc_game_thread ? (unsigned long)halo_dc_game_thread->context.sr : 0UL,
				halo_dc_game_thread ? (unsigned long)halo_dc_game_thread->context.pc : 0UL);
			serial_put(line);
		}
	}
	return NULL;
}

/* the vertical blank interrupt's heartbeat, every 120 blanks (2 s): whether
interrupts still come when the timer's wake-ups have stopped */
static void status_vblank(uint32_t code, void *data)
{
	static unsigned long blanks = 0;

	(void)code;
	(void)data;
	if (++blanks % 120 == 0)
		dbglog(DBG_INFO, "halo: status: vertical blank %lu, %llu ms\n", blanks,
			(unsigned long long)timer_ms_gettime64());
}

/* started by main() (dc_main.c): a thread a constructor makes, before KOS
has started its threads, never wakes from thd_sleep */
void halo_dc_status_start(void)
{
	kthread_attr_t attributes = { .create_detached = true, .prio = PRIO_DEFAULT - 1, .label = "halo status" };

	dbglog(DBG_INFO, "halo: status: %s\n", thd_create_ex(&attributes, status_thread, NULL) ? "started" : "not started");
	vblank_handler_add(status_vblank, NULL);
}

#endif
