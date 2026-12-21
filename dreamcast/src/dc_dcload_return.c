/*
DC_DCLOAD_RETURN.C

port: build.py --dcload-console only (never a play or release disc). Phase RS (2026-11-19): whatever the Mac does, a program
sent over dcload-ip hands the console back to dcload-ip's address screen without anyone at it. Two ways:

1. The host is gone. Every dcload-ip call (a console write, a /pc file) is a round trip: dcload-ip sends the command and
   polls the adapter until the Mac's answer comes, with no time limit (its bb->loop(0)), and KOS makes the call with
   interrupts off. A Mac that slept, a dc-tool-ip that was killed, or one lost packet therefore held the console in that
   wait until someone pressed reset: no thread, the guard's included, runs again (2026-11-19, 08:25 to 17:00).
   The calls now go through this file's transport (KOS's dcload_syscall_set): the same call into dcload-ip, with every
   interrupt still held off except KOS's one-second timer (TMU2, which only counts seconds; the scheduler's TMU0 and TMU1
   are held for the call's length, so no thread runs and no other dcload call can start, as before). When one call has
   waited HALO_DC_DCLOAD_HOST_SECONDS, the timer's handler sends the CPU, on its return from the interrupt, to a leave
   that makes no dcload call: every later call returns at once, and KOS's abort path (the PVR, maple and sound stopped,
   interrupts off) returns to dcload-ip, which starts over at its address screen. A call that is answered costs a few
   register writes more than before.
2. The host asks. dcload_run.py, when it wants the console back from a program that still runs (a timeout, a --stop-on,
   ctrl-C, build/dcload/LEAVE), creates the file `dcload-leave` in the program's /pc folder. The guard looks for it in
   place of every sixth heartbeat (every third with --dcload-quiet), so the number of dcload calls is unchanged
   (halo_dc_dcload_leave_requested), and leaves as a finished bench does.

It also keeps the longest dcload call seen (halo_dc_dcload_call_max_us, in the heartbeat line): the hardware watchdog's
1.34 s period has to fit it (an internal note, "Getting the console back on its own").
*/

#ifdef HALO_DC_DCLOAD_CONSOLE

#include <kos.h>
#include <arch/arch.h>
#include <arch/irq.h>
#include <arch/timer.h>
#include <dc/dcload.h>
#include <dc/fifo.h>

#ifndef HALO_DC_DCLOAD_HOST_SECONDS
#define HALO_DC_DCLOAD_HOST_SECONDS 15 /* (0: off) */
#endif

#define DCLOAD_VECTOR 0x8c004008U                           /* dcload-ip's one syscall (KOS's dcload_syscalls.c) */
#define IPRA (*(volatile uint16_t *)0xffd00004U)            /* TMU0 15-12, TMU1 11-8, TMU2 7-4, RTC 3-0 */
#define IPRA_TMU2 0x00f0U
#define SR_IMASK 0x000000f0U
#define LEAVE_FILE "/dcload-leave"                          /* in the /pc folder dcload_run.py maps (dc-tool-ip -m) */

volatile unsigned long halo_dc_dcload_call_max_us; /* the longest dcload call so far (the guard's heartbeat prints it) */
volatile unsigned long halo_dc_dcload_calls;

static volatile int host_lost;       /* a call waited HALO_DC_DCLOAD_HOST_SECONDS: no more calls */
static volatile int call_waiting;    /* a call is in dcload-ip, waiting for the Mac */
static volatile unsigned call_seconds;
static irq_cb_t kos_seconds;          /* KOS's own TMU2 handler (timer.c: the seconds count), called first */
static uint32_t kos_vbr;              /* KOS's vectors: after its irq_shutdown no interrupt is let through */
static int installed;

static inline uint32_t sr_get(void)
{
	uint32_t sr;

	__asm__ volatile("stc sr, %0" : "=r"(sr) : : "memory");
	return sr;
}

static inline void sr_set(uint32_t sr)
{
	__asm__ volatile("ldc %0, sr" : : "r"(sr) : "memory", "t");
}

static inline uint32_t vbr_get(void)
{
	uint32_t vbr;

	__asm__ volatile("stc vbr, %0" : "=r"(vbr));
	return vbr;
}

/* the leave when the host is gone: the CPU comes here from TMU2's interrupt, out of dcload-ip's wait, interrupts off, on
the waiting thread's stack (dcload-ip's frames below are abandoned: it starts over from its entry). Nothing here may wait
on the Mac: host_lost makes every dcload call return at once, KOS's own lines included. arch_abort stops the PVR, maple's
DMA and the sound CPU, and its arch_real_exit sends dcload-ip's EXIT (one packet, no answer awaited) and returns to it */
static void __attribute__((noreturn, used)) host_lost_leave(void)
{
	arch_abort();
}

/* TMU2, once a second: KOS's seconds, then the waiting call's */
static void seconds_tick(irq_t code, irq_context_t *context, void *data)
{
	(void)data;
	if (kos_seconds.hdl)
		kos_seconds.hdl(code, context, kos_seconds.data);
	if (!call_waiting || HALO_DC_DCLOAD_HOST_SECONDS <= 0)
		return;
	if (++call_seconds < (unsigned)HALO_DC_DCLOAD_HOST_SECONDS)
		return;
	call_waiting = 0;
	host_lost = 1;
	/* (the return from this interrupt goes to the leave, interrupts off, instead of back into dcload-ip's poll) */
	context->pc = (uint32_t)host_lost_leave;
	context->sr |= SR_IMASK;
}

/* every dcload call (dcload_syscall_set): dcload-ip's own, timed, with TMU2 let through */
static int transport(dcload_cmd_t command, void *one, void *two, void *three)
{
	int (*call)(dcload_cmd_t, void *, void *, void *) = (int (*)(dcload_cmd_t, void *, void *, void *))(*(uint32_t *)DCLOAD_VECTOR);
	uint32_t sr = sr_get();
	uint16_t ipra;
	uint64_t start;
	unsigned long took;
	int result;

	if (host_lost)
		return command == DCLOAD_WRITE ? (int)(uintptr_t)three : -1;
	sr_set(sr | SR_IMASK);
	while (FIFO_STATUS & FIFO_SH4);
	/* (inside an interrupt, or once KOS's interrupts or its seconds timer are shut down: the call as KOS makes it. KOS does
	not nest interrupts: one of its handlers must not be interrupted) */
	if (irq_inside_int() || vbr_get() != kos_vbr || (IPRA & IPRA_TMU2) != IPRA_TMU2)
	{
		result = call(command, one, two, three);
		sr_set(sr);
		return result;
	}
	start = timer_us_gettime64();
	ipra = IPRA;
	IPRA = ipra & IPRA_TMU2; /* (TMU0 and TMU1, the scheduler, and the RTC held: only the seconds come through) */
	(void)IPRA;
	call_seconds = 0;
	call_waiting = 1;
	sr_set((sr & ~SR_IMASK) | 0xe0U); /* (IMASK 14: TMU2's priority, 15, is the only one above it) */
	result = call(command, one, two, three);
	sr_set(sr | SR_IMASK);
	call_waiting = 0;
	IPRA = ipra;
	(void)IPRA;
	took = (unsigned long)(timer_us_gettime64() - start);
	halo_dc_dcload_calls++;
	if (took > halo_dc_dcload_call_max_us)
		halo_dc_dcload_call_max_us = took;
	sr_set(sr);
	return result;
}

static void install(void)
{
	if (installed)
		return;
	kos_vbr = vbr_get();
	kos_seconds = irq_get_handler(EXC_TMU2_TUNI2);
	irq_set_handler(EXC_TMU2_TUNI2, seconds_tick, NULL);
	dcload_syscall_set(transport);
	installed = 1;
}

/* the guard's start (main()): every dcload call from here on through the transport */
void halo_dc_dcload_return_start(void)
{
	if (dcload_type == DCLOAD_TYPE_IP)
		install();
}

#ifdef HALO_DC_DCLOAD_RETURN_TEST
/* dreamcast/tools/dcload_return_test only, in Flycast with no dcload-ip: the transport over a stand-in at dcload-ip's vector
(Flycast's emulated adapter cannot take a program's upload) */
void halo_dc_dcload_return_start_test(void)
{
	install();
}
#endif

/* 1 when dcload_run.py asks the program to leave (the file in its /pc folder): one dcload call (an open that fails when
there is none), so the guard makes it in place of a heartbeat. 0 otherwise, or with no host to ask */
int halo_dc_dcload_leave_requested(void)
{
	int handle;

	if (dcload_type != DCLOAD_TYPE_IP || host_lost)
		return 0;
	handle = dcload_open(LEAVE_FILE, 0 /* (read only) */, 0);
	if (handle < 0)
		return 0;
	dcload_close((uint32_t)handle);
	return 1;
}

int halo_dc_dcload_host_seconds(void)
{
	return installed ? HALO_DC_DCLOAD_HOST_SECONDS : 0;
}

#endif
