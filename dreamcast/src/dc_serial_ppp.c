/*
DC_SERIAL_PPP.C

PPP over the Dreamcast's serial port (task SPP, build.py --serial-ppp; an internal note): a third way into the
network beside the broadband adapter and the W5500, named in network.txt (network.serial_ppp = the bit rate). KOS's
libppp (ppp-lean.patch) runs the link; this is its device, the SCIF, driven by interrupts both ways:

- **Sending never waits on the line.** libppp hands a frame over a few bytes at a time; they are gathered and the whole
  frame is put on a ring the transmit interrupt empties into the SCIF's FIFO. A frame the ring cannot take, or a
  datagram that would queue more than QUEUE_MS of the line, is dropped and counted (the netcode's datagrams are lossy
  by design, and its reliable layer and TCP send again). KOS's ppp_scif.c waits on every byte instead (87 us a byte at
  115,200: a host's 9.6 KB/s would be most of its frame).
- **Receiving** fills a ring from the receive interrupt; the PPP thread reads it, and sleeps on a semaphore the
  interrupt signals when there is nothing (libppp's own loops on thd_pass).
- **The rate** is the SCIF's nearest to the one named: the peripheral clock's 50 MHz / 32 / (N + 1), so 1,562,500
  (N 0), 781,250, 520,833, 390,625, 312,500, 260,417, 223,214 ... 115,200 is 111,607 (N 13, -3.1%), which a
  USB-serial adapter at 115,200 reads (an internal note has the table).
- **The serial log.** While PPP has the port, the game's raw serial lines (dc_stub.c) do not reach it: on a console
  the W5500's rule (no raw output) holds. For Flycast's test only, debug.serial_ppp_log = 1 puts each line between two
  frames, whole, its '~' changed (the far side's tool, serial_ppp_peer.py, prints what is outside frames).

The buffers (RX_RING + TX_RING + FRAME_MAXIMUM + READ_CHUNK) and the PPP thread's 8 KB stack come from the heap while
the link is up, and go back when the network stops.
*/

#include "dc_serial_ppp.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <arch/irq.h>
#include <dc/scif.h>
#include <arch/timer.h>
#include <kos/dbglog.h>
#include <kos/net.h>
#include <kos/sem.h>
#include <kos/thread.h>
#include <ppp/ppp.h>

/* the SCIF's registers (SH7750) */
#define SCSMR2 (*(volatile uint16_t *)0xFFE80000)
#define SCBRR2 (*(volatile uint8_t *)0xFFE80004)
#define SCSCR2 (*(volatile uint16_t *)0xFFE80008)
#define SCFTDR2 (*(volatile uint8_t *)0xFFE8000C)
#define SCFSR2 (*(volatile uint16_t *)0xFFE80010)
#define SCFRDR2 (*(volatile uint8_t *)0xFFE80014)
#define SCFCR2 (*(volatile uint16_t *)0xFFE80018)
#define SCFDR2 (*(volatile uint16_t *)0xFFE8001C)
#define SCSPTR2 (*(volatile uint16_t *)0xFFE80020)
#define SCLSR2 (*(volatile uint16_t *)0xFFE80024)

/* SCSCR2 */
#define SCR_TIE 0x80
#define SCR_RIE 0x40
#define SCR_TE 0x20
#define SCR_RE 0x10
#define SCR_REIE 0x08
/* SCFSR2 */
#define FSR_ER 0x80
#define FSR_TEND 0x40
#define FSR_TDFE 0x20
#define FSR_BRK 0x10
#define FSR_FER 0x08
#define FSR_PER 0x04
#define FSR_RDF 0x02
#define FSR_DR 0x01
/* SCFCR2: receive trigger 8 bytes (RTRG 10), transmit trigger 8 (TTRG 00), RTS/CTS (MCE), the FIFOs' resets */
#define FCR_RTRG_8 0x80
#define FCR_MCE 0x08
#define FCR_TFRST 0x04
#define FCR_RFRST 0x02

#define PERIPHERAL_CLOCK 50000000UL

enum
{
	/* each a power of two */
	RX_RING = 8192,
	TX_RING = 8192,
	/* a frame as libppp sends it, every byte escaped at worst: 2 x (1,500 + protocol 2 + address 2 + FCS 2) + flags */
	FRAME_MAXIMUM = 2 * 1506 + 2,
	/* what one read by the PPP thread takes */
	READ_CHUNK = 512,
	/* the line's time a datagram may queue behind (more is dropped): a full queue is latency, not throughput. TCP's
	segments and PPP's own frames are bounded by the ring only: a stream's window (4 KB) goes in one burst, and a
	segment dropped here waits for TCP's resend timeout */
	QUEUE_MS = 150,
	/* the PPP thread's sleep when nothing came (LCP's timers are 3 s) */
	IDLE_MS = 20,
};

/* the build's config.c */
long config_integer(const char *name);
/* ppp-lean.patch's */
extern void (*halo_ppp_idle)(void);
extern int (*halo_ppp_ipv4_filter)(const uint8_t *buf, size_t len);
extern int halo_ppp_lcp_tries;
extern int halo_ppp_lcp_interval;

static struct
{
	/* 0 off, 1 the link up, -1 it failed (the far side did not answer) */
	int state;
	int owns_port;
	int log;
	unsigned long rate;
	unsigned long queue_limit;
	unsigned char *rx_ring, *tx_ring, *frame, *chunk;
	volatile unsigned long rx_head, rx_tail; /* (free running: the interrupt writes at head, the PPP thread reads) */
	volatile unsigned long tx_head, tx_tail; /* (the senders write at head under irq_disable, the interrupt reads) */
	unsigned long frame_length;
	int frame_overflow;
	/* KOS's network up (net_init done): IPv4 is taken from then, through the sockets' bound */
	int net_ready;
	int (*filter)(const uint8_t *buf, size_t len);
	struct dc_serial_ppp_counts counts;
} ppp;

static semaphore_t rx_semaphore = SEM_INITIALIZER(0);

/* ---------- the interrupts */

static void receive_interrupt(irq_t source, irq_context_t *context, void *data)
{
	int got = 0;

	(void)source;
	(void)context;
	(void)data;
	while (SCFDR2 & 0x1F)
	{
		unsigned char byte = SCFRDR2;

		if (ppp.rx_head - ppp.rx_tail < RX_RING)
		{
			ppp.rx_ring[ppp.rx_head & (RX_RING - 1)] = byte;
			ppp.rx_head++;
		}
		else
		{
			ppp.counts.rx_lost++;
		}
		got++;
	}
	SCFSR2 &= (uint16_t)~(FSR_RDF | FSR_DR);
	ppp.counts.rx_bytes += (unsigned long)got;
	if (got && sem_count(&rx_semaphore) <= 0)
		sem_signal(&rx_semaphore);
}

static void error_interrupt(irq_t source, irq_context_t *context, void *data)
{
	uint16_t status = SCFSR2;

	(void)source;
	(void)context;
	(void)data;
	if (status & (FSR_ER | FSR_BRK | FSR_FER | FSR_PER))
	{
		ppp.counts.line_errors++;
		SCFSR2 = (uint16_t)(status & ~(FSR_ER | FSR_BRK | FSR_FER | FSR_PER));
	}
	if (SCLSR2 & 1)
	{
		/* (an overrun: the FIFO's 16 bytes were not read in time; what was in it is kept) */
		ppp.counts.overruns++;
		SCLSR2 = 0;
	}
}

static void transmit_fill(void)
{
	int room = 16 - ((SCFDR2 >> 8) & 0x1F);
	unsigned long sent = 0;

	while (room-- > 0 && ppp.tx_tail != ppp.tx_head)
	{
		SCFTDR2 = ppp.tx_ring[ppp.tx_tail & (TX_RING - 1)];
		ppp.tx_tail++;
		sent++;
	}
	SCFSR2 &= (uint16_t)~(FSR_TDFE | FSR_TEND);
	ppp.counts.tx_bytes += sent;
	if (ppp.tx_tail == ppp.tx_head)
		SCSCR2 &= (uint16_t)~SCR_TIE;
}

static void transmit_interrupt(irq_t source, irq_context_t *context, void *data)
{
	(void)source;
	(void)context;
	(void)data;
	ppp.counts.tx_interrupts++;
	transmit_fill();
}

/* a frame from libppp (escaped, its flag first) carries a UDP datagram: the protocol IPv4 (one byte or two, after the
address and control fields when they are sent) and the IP header's protocol 17 */
static int frame_is_datagram(const unsigned char *bytes, unsigned long length)
{
	unsigned char head[16];
	unsigned long at = 1, got = 0;

	while (at < length && got < sizeof(head))
	{
		if (bytes[at] == 0x7D && at + 1 < length)
		{
			head[got++] = bytes[at + 1] ^ 0x20;
			at += 2;
		}
		else
		{
			head[got++] = bytes[at++];
		}
	}
	at = 0;
	if (got >= 2 && head[0] == 0xFF && head[1] == 0x03)
		at = 2;
	if (at < got && head[at] == 0x21)
		at += 1;
	else if (at + 1 < got && head[at] == 0x00 && head[at + 1] == 0x21)
		at += 2;
	else
		return 0;
	return at + 10 <= got && head[at + 9] == 17;
}

/* bytes onto the transmit ring whole, or none (FALSE): the caller's frame or line */
static int transmit_queue(const unsigned char *bytes, unsigned long length, int frame)
{
	irq_mask_t state;
	unsigned long queued, at, limit;
	int taken = 0;

	if (!ppp.tx_ring)
		return 0;
	/* (a datagram or a log line not past the line's QUEUE_MS, unless the ring is empty; anything else to the ring's
	size) */
	limit = !frame || frame_is_datagram(bytes, length) ? ppp.queue_limit : TX_RING;
	state = irq_disable();
	queued = ppp.tx_head - ppp.tx_tail;
	if (queued + length <= TX_RING && (!queued || queued + length <= limit))
	{
		for (at = 0; at < length; at++)
			ppp.tx_ring[(ppp.tx_head + at) & (TX_RING - 1)] = bytes[at];
		ppp.tx_head += length;
		taken = 1;
		if (queued + length > ppp.counts.queue_peak)
			ppp.counts.queue_peak = queued + length;
		if (frame)
			ppp.counts.tx_frames++;
		/* (the interrupt on: the FIFO's empty flag raises it at once) */
		if (!(SCSCR2 & SCR_TIE))
		{
			SCSCR2 |= SCR_TIE;
			transmit_fill();
		}
	}
	else if (frame)
	{
		ppp.counts.tx_refused++;
	}
	irq_restore(state);
	return taken;
}

/* ---------- libppp's device */

static int device_none(ppp_device_t *self)
{
	(void)self;
	return 0;
}

static void port_release(void);

static int device_shutdown(ppp_device_t *self)
{
	(void)self;
	port_release();
	return 0;
}

static int device_tx(ppp_device_t *self, const uint8_t *data, size_t length, uint32_t flags)
{
	(void)self;
	/* (libppp's mutex holds one frame's calls together) */
	if (ppp.frame_length + length <= FRAME_MAXIMUM)
	{
		memcpy(ppp.frame + ppp.frame_length, data, length);
		ppp.frame_length += length;
	}
	else
	{
		ppp.frame_overflow = 1;
	}
	if (flags & PPP_TX_END_OF_PKT)
	{
		if (ppp.frame_overflow)
			ppp.counts.tx_dropped++;
		else
			transmit_queue(ppp.frame, ppp.frame_length, 1);
		ppp.frame_length = 0;
		ppp.frame_overflow = 0;
	}
	return 0;
}

static const uint8_t *device_rx(ppp_device_t *self, ssize_t *length)
{
	unsigned long count = 0;

	(void)self;
	while (count < READ_CHUNK && ppp.rx_tail != ppp.rx_head)
	{
		ppp.chunk[count++] = ppp.rx_ring[ppp.rx_tail & (RX_RING - 1)];
		ppp.rx_tail++;
	}
	*length = (ssize_t)count;
	return count ? ppp.chunk : NULL;
}

static ppp_device_t serial_device = {
	"scif",
	"PPP over the serial port",
	0,
	0,
	NULL,
	device_none,
	device_none,
	device_shutdown,
	device_tx,
	device_rx,
};

/* (the PPP thread's wait, ppp-lean.patch's: none while bytes are held, else until the receive interrupt signals or
IDLE_MS) */
static void ppp_idle(void)
{
	if (ppp.rx_tail != ppp.rx_head)
		return;
	sem_wait_timed(&rx_semaphore, IDLE_MS);
}

/* (until KOS's network is up, IPv4 is dropped: net_init follows the link) */
static int ipv4_filter(const uint8_t *buf, size_t length)
{
	if (!ppp.net_ready)
		return 0;
	return ppp.filter ? ppp.filter(buf, length) : 1;
}

/* ---------- the port */

static unsigned long divisor_for(unsigned long rate)
{
	/* (the nearest: N = clock / (32 x rate) - 1, rounded) */
	unsigned long n = (PERIPHERAL_CLOCK + 16UL * rate) / (32UL * rate);

	if (n < 1)
		n = 1;
	if (n > 256)
		n = 256;
	return n - 1;
}

static void port_take(unsigned long divisor, int flow)
{
	int spin;

	SCSCR2 = 0;
	SCFCR2 = FCR_TFRST | FCR_RFRST;
	SCSMR2 = 0; /* (8N1, the peripheral clock) */
	SCBRR2 = (uint8_t)divisor;
	/* (a bit's time before the receiver is used, as the manual asks) */
	for (spin = 0; spin < 20000; spin++)
		__asm__ volatile("nop");
	SCFCR2 = (uint16_t)(FCR_RTRG_8 | (flow ? FCR_MCE : 0));
	SCSPTR2 = 0;
	(void)SCFSR2;
	SCFSR2 = 0;
	(void)SCLSR2;
	SCLSR2 = 0;
	irq_set_handler(EXC_SCIF_ERI, error_interrupt, NULL);
	irq_set_handler(EXC_SCIF_BRI, error_interrupt, NULL);
	irq_set_handler(EXC_SCIF_RXI, receive_interrupt, NULL);
	irq_set_handler(EXC_SCIF_TXI, transmit_interrupt, NULL);
	irq_set_priority(IRQ_SRC_SCIF, 14);
	SCSCR2 = SCR_TE | SCR_RE | SCR_RIE | SCR_REIE;
	ppp.owns_port = 1;
}

static void port_release(void)
{
	unsigned long long until;

	if (!ppp.owns_port)
		return;
	/* (what is queued goes, a LCP Terminate among it, up to 100 ms) */
	until = timer_ms_gettime64() + 100;
	while (ppp.tx_tail != ppp.tx_head && timer_ms_gettime64() < until)
		thd_sleep(1);
	SCSCR2 = SCR_TE | SCR_RE;
	irq_set_priority(IRQ_SRC_SCIF, IRQ_PRIO_MASKED);
	irq_set_handler(EXC_SCIF_ERI, NULL, NULL);
	irq_set_handler(EXC_SCIF_BRI, NULL, NULL);
	irq_set_handler(EXC_SCIF_RXI, NULL, NULL);
	irq_set_handler(EXC_SCIF_TXI, NULL, NULL);
	ppp.owns_port = 0;
	/* (the debug log's rate again where the build has one: Flycast's serial log; dc_stub.c's) */
#if !defined(HALO_DC_NO_SERIAL_DEBUG)
	scif_set_parameters(1562500, 1);
	scif_init();
#endif
}

static void buffers_free(void)
{
	free(ppp.rx_ring);
	free(ppp.tx_ring);
	free(ppp.frame);
	free(ppp.chunk);
	ppp.rx_ring = ppp.tx_ring = ppp.frame = ppp.chunk = NULL;
}

/* ---------- the game's side */

/* task SPA: the rate the probe found, kept for the session (0: none yet; network.txt's rate, when it names one, wins) */
static unsigned long found_rate;
static int probed; /* (a probe ran and found nothing) */

unsigned long dc_serial_ppp_rate(void)
{
	long rate = config_integer("network.serial_ppp");

	return rate > 0 ? (unsigned long)rate : found_rate;
}

int dc_serial_ppp_forced(void)
{
	return config_integer("network.serial_ppp") > 0;
}

int dc_serial_ppp_probe_enabled(void)
{
	return !dc_serial_ppp_forced() && config_integer("network.serial_ppp_probe") > 0;
}

int dc_serial_ppp_probed(void)
{
	return probed;
}

void dc_serial_ppp_forget(void)
{
	found_rate = 0;
}

static int connect_at(unsigned long rate, long tries, int interval)
{
	unsigned long divisor, actual;
	unsigned long long began = timer_ms_gettime64();
	int flow = config_integer("network.serial_ppp_flow") > 0;
	int result;

	if (!rate)
		return 0;
	memset(&ppp.counts, 0, sizeof(ppp.counts));
	ppp.rx_ring = malloc(RX_RING);
	ppp.tx_ring = malloc(TX_RING);
	ppp.frame = malloc(FRAME_MAXIMUM);
	ppp.chunk = malloc(READ_CHUNK);
	if (!ppp.rx_ring || !ppp.tx_ring || !ppp.frame || !ppp.chunk)
	{
		dbglog(DBG_ERROR, "serial ppp: no memory for the buffers\n");
		buffers_free();
		ppp.state = -1;
		return 0;
	}
	ppp.rx_head = ppp.rx_tail = ppp.tx_head = ppp.tx_tail = 0;
	ppp.frame_length = 0;
	ppp.frame_overflow = 0;
	ppp.net_ready = 0;
	ppp.filter = NULL;
	ppp.log = config_integer("debug.serial_ppp_log") > 0;
	divisor = divisor_for(rate);
	actual = PERIPHERAL_CLOCK / (32UL * (divisor + 1));
	ppp.rate = actual;
	/* (a byte is 10 bits on the line) */
	ppp.queue_limit = actual / 10 * QUEUE_MS / 1000;
	if (ppp.queue_limit > TX_RING)
		ppp.queue_limit = TX_RING;
	dbglog(DBG_INFO, "serial ppp: %lu bit/s asked, the SCIF's %lu (N %lu, %+.1f%%)%s, LCP %ld tries\n", rate, actual,
		divisor, ((double)actual - (double)rate) * 100.0 / (double)rate, flow ? ", RTS/CTS" : "",
		tries > 0 ? tries : 3L);
	/* (from here the log's raw lines are held back: dc_stub.c asks dc_serial_ppp_owns_port) */
	port_take(divisor, flow);
	halo_ppp_lcp_tries = tries > 0 ? (int)tries : 3;
	halo_ppp_lcp_interval = interval;
	halo_ppp_idle = ppp_idle;
	halo_ppp_ipv4_filter = ipv4_filter;
	ppp.state = 0;
	if (ppp_init() < 0)
	{
		port_release();
		buffers_free();
		ppp.state = -1;
		return 0;
	}
	/* (the peer may send the protocol in one byte: libppp reads it) */
	ppp_set_flags(ppp_get_flags() | PPP_FLAG_PCOMP);
	ppp_set_device(&serial_device);
	result = ppp_connect();
	if (result < 0)
	{
		dbglog(DBG_INFO, "serial ppp: no answer on the serial port (%lu ms)\n",
			(unsigned long)(timer_ms_gettime64() - began));
		dc_serial_ppp_stop();
		net_set_default(NULL);
		ppp.state = -1;
		return 0;
	}
	ppp.state = 1;
	if (net_default_dev)
	{
		dbglog(DBG_INFO, "serial ppp: up in %lu ms: %d.%d.%d.%d, the far side %d.%d.%d.%d\n",
			(unsigned long)(timer_ms_gettime64() - began), net_default_dev->ip_addr[0], net_default_dev->ip_addr[1],
			net_default_dev->ip_addr[2], net_default_dev->ip_addr[3], net_default_dev->gateway[0],
			net_default_dev->gateway[1], net_default_dev->gateway[2], net_default_dev->gateway[3]);
	}
	return 1;
}

int dc_serial_ppp_connect(void)
{
	return connect_at(dc_serial_ppp_rate(), config_integer("network.serial_ppp_tries"), 3000);
}

/* task SPA: PPP found on its own, where the adapters answered nothing: one LCP Configure-Request at each likely rate in
turn, PROBE_MS to answer (the far side's pppd answers a request at once; one that is not at that rate answers nothing).
The first rate that answers is kept for the session, and the link is up. The rates are those SPP's tests ran: the
cable's 1,562,500 first (a coder's cable's own), then the slowest, then the two between. Four at 400 ms with the port's
hand-off is under 2 s with nothing on the line */
enum { PROBE_MS = 400 };

int dc_serial_ppp_probe(void)
{
	static const unsigned long rates[] = { 1562500UL, 115200UL, 230400UL, 781250UL };
	unsigned long long began = timer_ms_gettime64();
	unsigned int at;

	for (at = 0; at < sizeof(rates) / sizeof(rates[0]); at++)
	{
		if (connect_at(rates[at], 1, PROBE_MS))
		{
			found_rate = rates[at];
			probed = 0;
			dbglog(DBG_INFO, "serial ppp: found at %lu bit/s (probe %lu ms)\n", rates[at],
				(unsigned long)(timer_ms_gettime64() - began));
			return 1;
		}
	}
	probed = 1;
	dbglog(DBG_INFO, "serial ppp: probe found nothing (%lu ms)\n", (unsigned long)(timer_ms_gettime64() - began));
	return 0;
}

void dc_serial_ppp_net_ready(int (*filter)(const uint8_t *buf, size_t length))
{
	ppp.filter = filter;
	ppp.net_ready = 1;
}

void dc_serial_ppp_stop(void)
{
	int failed = ppp.state < 0;

	if (!ppp.rx_ring)
		return;
	/* (ppp_shutdown ends and joins the PPP thread and shuts the device down: port_release) */
	ppp.net_ready = 0;
	ppp_shutdown();
	port_release();
	halo_ppp_idle = NULL;
	halo_ppp_ipv4_filter = NULL;
	buffers_free();
	dbglog(DBG_INFO, "serial ppp: down (wire: %lu bytes out, %lu in; %lu frames, %lu refused, %lu dropped; %lu lost, %lu overruns, "
		"%lu line errors; queue peak %lu)\n", ppp.counts.tx_bytes, ppp.counts.rx_bytes, ppp.counts.tx_frames,
		ppp.counts.tx_refused, ppp.counts.tx_dropped, ppp.counts.rx_lost, ppp.counts.overruns, ppp.counts.line_errors, ppp.counts.queue_peak);
	ppp.state = failed ? -1 : 0;
}

int dc_serial_ppp_state(void)
{
	return dc_serial_ppp_rate() ? ppp.state : 0;
}

int dc_serial_ppp_owns_port(void)
{
	return ppp.owns_port;
}

void dc_serial_ppp_log(const char *text)
{
	unsigned char line[160];
	unsigned long length = 0;

	if (!ppp.log || !ppp.owns_port)
		return;
	for (; *text && length < sizeof(line); text++)
	{
		unsigned char byte = (unsigned char)*text;

		/* (a flag or an escape would be read as PPP's by the far side's split) */
		if (byte == 0x7E || byte == 0x7D)
			byte = '-';
		if (byte == '\n' && length < sizeof(line) - 1)
			line[length++] = '\r';
		line[length++] = byte;
	}
	transmit_queue(line, length, 0);
}

void dc_serial_ppp_counts(struct dc_serial_ppp_counts *counts)
{
	*counts = ppp.counts;
	counts->rate = ppp.rate;
}
