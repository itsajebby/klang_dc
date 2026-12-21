/* PPP over the serial port (task SPP, build.py --serial-ppp, dc_serial_ppp.c; an internal note) */
#ifndef DC_SERIAL_PPP_H
#define DC_SERIAL_PPP_H

#include <stddef.h>
#include <stdint.h>

/* network.serial_ppp's bit rate, 0 when PPP is not named (the adapters' way in) */
unsigned long dc_serial_ppp_rate(void);
/* the link made (LCP, IPCP: KOS's PPP interface the default, its address set): 1, else 0 (no answer from the far
side in network.serial_ppp_tries x 3 s, or no memory). Blocks while it is made */
int dc_serial_ppp_connect(void);
/* task SPA: the probe. network.txt's rate, when it names one, is forced (no probe); network.serial_ppp_probe = 0 turns the
probe off (default 1) */
int dc_serial_ppp_forced(void);
int dc_serial_ppp_probe_enabled(void);
/* LCP asked once at each likely rate (1,562,500, 115,200, 230,400, 781,250; 400 ms each, under 2 s in all): 1 the link
is up at the first rate that answered, kept for the session (dc_serial_ppp_rate), else 0 */
int dc_serial_ppp_probe(void);
/* the last probe found nothing; the rate found forgotten (the next start probes again) */
int dc_serial_ppp_probed(void);
void dc_serial_ppp_forget(void);
/* KOS's network up: IPv4 taken from now, each packet through filter first (0 drops it) */
void dc_serial_ppp_net_ready(int (*filter)(const uint8_t *buf, size_t length));
/* the link down, the port and the buffers given back */
void dc_serial_ppp_stop(void);
/* 1 up, -1 the last connect failed, 0 off or not tried */
int dc_serial_ppp_state(void);
/* the port is PPP's (the raw serial log stays off it) */
int dc_serial_ppp_owns_port(void);
/* a log line put between frames (debug.serial_ppp_log, Flycast's test only) */
void dc_serial_ppp_log(const char *text);

struct dc_serial_ppp_counts
{
	unsigned long rate;
	/* on the wire, PPP's framing in */
	unsigned long tx_bytes;
	unsigned long rx_bytes;
	unsigned long tx_frames;
	/* frames dropped for room (the ring full, or a datagram past QUEUE_MS of the line), and frames too long to gather */
	unsigned long tx_refused;
	unsigned long tx_dropped;
	/* bytes the receive ring had no room for, the FIFO's overruns, framing and parity errors */
	unsigned long rx_lost;
	unsigned long overruns;
	unsigned long line_errors;
	/* the most bytes queued to send */
	unsigned long queue_peak;
	/* the transmit interrupts taken, and the bytes they moved */
	unsigned long tx_interrupts;
};
void dc_serial_ppp_counts(struct dc_serial_ppp_counts *counts);

#endif
