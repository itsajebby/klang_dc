/*
DC_KOS_SOCKETS.C

The network disc's sockets, KOS's side (build.py --network-mp, LAN M1;
dc_kos_net.h; an internal note, sections 1 and 2): KOS's
network started, its sockets under the game's, and what KOS lacks.

- **The adapter.** dc_kos_net_start probes the broadband adapter and a
  W5500 on the serial port (not the rare LAN adapter) and starts KOS's
  stack on the first it finds, its address from the flash ROM's settings or
  DHCP. With none, only the loopback runs: the game sees no link, as on an
  Xbox with no cable, and can still host a game its own client joins.
- **The loopback.** KOS has no loopback interface, and a host joins its own
  game through 127.0.0.1 (as OpenCE's xnet.c has it). Datagrams and
  connections to 127.0.0.1, or to the adapter's own address, go between
  this side's sockets in memory: a datagram to the socket bound to its
  port (a few held, the rest dropped), a connection to the socket listening
  on its port (a pair of byte rings, made as it connects). Broadcasts reach
  this machine's own sockets too, as a system's own do.
- **A bound on what KOS holds.** KOS keeps each datagram a socket has not
  read in a malloc of its own, with no limit: a flood would take the heap.
  KOS's input is routed through this side (net_input_set_target), which
  counts what each socket's port is sent and drops past a few dozen.
- **Blocking.** KOS's sockets are kept non-blocking, and a blocking call
  waits here, a millisecond at a time, as select does.

Every socket call holds one mutex (the game's thread and the transport's
connect thread both call), released while waiting.
*/

#include "dc_kos_net.h"
#if defined(HALO_DC_ONE_PROGRAM)
#include "dc_one_program.h"
#include "halo_port_limits.h"
#endif

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <arch/irq.h>
#include <arch/timer.h>
#include <dc/net/broadband_adapter.h>
#include <dc/net/w5500_adapter.h>
#include <kos/dbglog.h>
#include <kos/mutex.h>
#include <kos/net.h>
#include <kos/thread.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include "../../game/port/linux/game/network_counts.h" /* port: phase ND's high-water lines */
#if defined(HALO_DC_SERIAL_PPP)
#include "dc_serial_ppp.h"
#define SERIAL_PPP_NAMED() (dc_serial_ppp_rate() != 0)
#define SERIAL_PPP_PROBING() (dc_serial_ppp_probe_enabled())
#define SERIAL_PPP_FORCED() (dc_serial_ppp_forced())
#define SERIAL_PPP_PROBED() (dc_serial_ppp_probed())
#else
#define SERIAL_PPP_NAMED() 0
#define SERIAL_PPP_PROBING() 0
#define SERIAL_PPP_FORCED() 0
#define SERIAL_PPP_PROBED() 0
#endif

/* Winsock's errors (winsockx.h's values: this side has KOS's headers) */
#define WSAEFAULT 10014
#define WSAEINVAL 10022
#define WSAEMFILE 10024
#define WSAEWOULDBLOCK 10035
#define WSAEALREADY 10037
#define WSAENOTSOCK 10038
#define WSAEDESTADDRREQ 10039
#define WSAEMSGSIZE 10040
#define WSAENOPROTOOPT 10042
#define WSAEPROTONOSUPPORT 10043
#define WSAEOPNOTSUPP 10045
#define WSAEAFNOSUPPORT 10047
#define WSAEADDRINUSE 10048
#define WSAEADDRNOTAVAIL 10049
#define WSAENETDOWN 10050
#define WSAENETUNREACH 10051
#define WSAECONNABORTED 10053
#define WSAECONNRESET 10054
#define WSAENOBUFS 10055
#define WSAEISCONN 10056
#define WSAENOTCONN 10057
#define WSAESHUTDOWN 10058
#define WSAETIMEDOUT 10060
#define WSAECONNREFUSED 10061
#define WSAEHOSTUNREACH 10065

enum
{
	/* the game's sockets at once: a host's two (its datagrams and its
	connections), a connection for each machine and its own client's two */
	MAXIMUM_SOCKETS = 16,
	/* the datagrams KOS holds for a socket, past which its input drops them
	(a tick's from each of 3 clients is 3; the game reads them every frame) */
	MAXIMUM_QUEUED_DATAGRAMS = 32,
	/* the loopback's datagrams held for a socket, each up to the largest the
	game sends (Winsock's iMaxUdpDg: 1,264) */
	LOOPBACK_DATAGRAMS = 3,
	LOOPBACK_DATAGRAM_SIZE = 1280,
	/* each way of a loopback connection (the host's own client, read every
	frame: about 120 KB a second) */
	LOOPBACK_STREAM_SIZE = 4096,
	/* each way of a KOS TCP connection (KOS's default: 64 KB each, 384 KB
	of heap for a host of 3 clients; a frame's stream is a few KB). KOS
	allocates them when they are set, so a stream has its KOS socket only
	once it binds (to listen) or connects to another machine: the host's own
	client, through the loopback, has none */
#if defined(HALO_DC_TCP_STREAM_4K)
	/* port: 4 KB each way (phase ONE-B, item 2, build.py --tcp-stream-4k): the
	stream carries the game's reliable messages, a few KB a second, and KOS's
	resend from the round trip (R4) keeps what is unacknowledged short; also
	the window a joiner offers, so 4 KB a round trip is the stream's most */
	STREAM_BUFFER_SIZE = 4096,
#else
	STREAM_BUFFER_SIZE = 8192,
#endif
	/* the ports the loopback gives a socket with none */
	EPHEMERAL_PORT_FIRST = 49152,
	EPHEMERAL_PORT_COUNT = 16384,
};

#define LOOPBACK_ADDRESS 0x0100007FUL /* 127.0.0.1, network byte order on the SH-4 */

/* one way of a loopback connection: a ring its writer fills and its reader
empties, and whether the writer has closed it */
struct loopback_ring
{
	unsigned long read;
	unsigned long count;
	int closed;
	unsigned char data[LOOPBACK_STREAM_SIZE];
};

/* a loopback connection: its two ways, [0] to the connecting socket and
[1] to the accepting one, freed when both ends have closed */
struct loopback_connection
{
	int ends;
	struct loopback_ring ways[2];
};

struct loopback_datagram
{
	unsigned long address;
	unsigned short port;
	unsigned short length;
	unsigned char data[LOOPBACK_DATAGRAM_SIZE];
};

struct dc_socket
{
	int used;
	int stream;
	/* KOS's socket, or -1 (no adapter; a loopback connection's own end) */
	int kos;
	int nonblocking;
	/* its port and address (network byte order), 0 while it has none */
	unsigned short port;
	unsigned long address;
	int listening;
	/* (a stream) its loopback connection, and its end of it (0: it connected) */
	struct loopback_connection *connection;
	int end;
	unsigned short peer_port;
	/* (a datagram socket) connected: send's destination (peer_port too) */
	int datagram_connected;
	unsigned long peer_address;
	int shut_write;
	/* (listening) the loopback connections waiting to be accepted, their
	ends (1) as sockets of this side's */
	int pending[4];
	int pending_count;
	/* (a datagram socket) the loopback's datagrams, allocated at the first */
	struct loopback_datagram *datagrams;
	int datagram_first;
	int datagram_count;
	/* (a datagram socket on KOS) the datagrams KOS holds for it, as its input counts them */
	volatile int kos_queued;
#if defined(HALO_DC_ONE_PROGRAM)
	/* (Dreamcast Live, phase R2) a stream through the relay: being made (LIVE_STREAM_CONNECTING, _ASKED), joined,
	or failed (LIVE_STREAM_FAILED); 0 for any other. Its other end is peer_address and peer_port (a stand-in) */
	int live_stream;
	unsigned long long live_since;
	/* (a datagram socket) the tunnel's datagrams for it, oldest first, each a malloc of its own (as KOS's are) */
	struct live_datagram *live_first, *live_last;
	int live_count;
#endif
};

static struct dc_socket sockets[MAXIMUM_SOCKETS];
static mutex_t sockets_lock = MUTEX_INITIALIZER;
static int network_started;
static int adapter_up;
static unsigned short next_ephemeral_port;
static struct dc_kos_net_counters counters;
static net_input_func kos_input;
static __thread int last_error;

int dc_kos_net_last_error(void)
{
	return last_error;
}

static int fail(int error)
{
	last_error = error;
	return -1;
}

/* KOS's errno, as Winsock's */
static int fail_errno(void)
{
	switch (errno)
	{
	case EAGAIN: return fail(WSAEWOULDBLOCK);
	case EINPROGRESS: return fail(WSAEWOULDBLOCK);
	case EALREADY: return fail(WSAEALREADY);
	case EBADF: case ENOTSOCK: return fail(WSAENOTSOCK);
	case EFAULT: return fail(WSAEFAULT);
	case EMFILE: case ENFILE: return fail(WSAEMFILE);
	case EDESTADDRREQ: return fail(WSAEDESTADDRREQ);
	case EMSGSIZE: return fail(WSAEMSGSIZE);
	case ENOPROTOOPT: return fail(WSAENOPROTOOPT);
	case EPROTONOSUPPORT: return fail(WSAEPROTONOSUPPORT);
	case EOPNOTSUPP: return fail(WSAEOPNOTSUPP);
	case EAFNOSUPPORT: return fail(WSAEAFNOSUPPORT);
	case EADDRINUSE: return fail(WSAEADDRINUSE);
	case EADDRNOTAVAIL: return fail(WSAEADDRNOTAVAIL);
	case ENETDOWN: return fail(WSAENETDOWN);
	case ENETUNREACH: return fail(WSAENETUNREACH);
	case ECONNABORTED: return fail(WSAECONNABORTED);
	/* (a stream whose other end has gone: the game's connection lost) */
	case ECONNRESET: case EPIPE: return fail(WSAECONNRESET);
	case ENOBUFS: case ENOMEM: return fail(WSAENOBUFS);
	case EISCONN: return fail(WSAEISCONN);
	case ENOTCONN: return fail(WSAENOTCONN);
	case ETIMEDOUT: return fail(WSAETIMEDOUT);
	case ECONNREFUSED: return fail(WSAECONNREFUSED);
	case EHOSTUNREACH: return fail(WSAEHOSTUNREACH);
	default: return fail(WSAEINVAL);
	}
}

static struct dc_socket *socket_get(int handle)
{
	if (handle < 0 || handle >= MAXIMUM_SOCKETS || !sockets[handle].used)
	{
		last_error = WSAENOTSOCK;
		return NULL;
	}
	return &sockets[handle];
}

/* ---------- KOS's network */

static void kos_address(struct sockaddr_in *kos, unsigned long address, unsigned short port)
{
	memset(kos, 0, sizeof(*kos));
	kos->sin_family = AF_INET;
	kos->sin_port = port;
	kos->sin_addr.s_addr = address;
}

#if defined(HALO_DC_ONE_PROGRAM)
static int live_input_full(unsigned short port);
#endif

/* KOS's input: a datagram for a socket of ours whose queue is full goes no
further (an IPv4 packet: 1 to take it, 0 dropped) */
static int bounded_ipv4(const uint8_t *data, int length)
{
	if (length >= 20 + 8 && data[9] == IPPROTO_UDP && (data[6] & 0x3F) == 0 && data[7] == 0)
	{
		int header = (data[0] & 0x0F) * 4;
		unsigned short port;
		int index;

		if (length >= header + 8)
		{
			memcpy(&port, data + header + 2, sizeof(port));
#if defined(HALO_DC_ONE_PROGRAM)
			/* (Dreamcast Live's tunnel: its own bound) */
			if (live_input_full(port))
			{
				counters.dropped++;
				return 0;
			}
#endif
			for (index = 0; index < MAXIMUM_SOCKETS; index++)
			{
				struct dc_socket *socket = &sockets[index];

				if (socket->used && !socket->stream && socket->kos >= 0 && socket->port == port)
				{
					if (socket->kos_queued >= MAXIMUM_QUEUED_DATAGRAMS)
					{
						counters.dropped++;
						return 0;
					}
					socket->kos_queued++;
					NET_PEAK("KOS socket datagrams", socket->kos_queued, MAXIMUM_QUEUED_DATAGRAMS);
					break;
				}
			}
		}
	}
	return 1;
}

/* (an adapter's: an Ethernet frame, IPv4 after its 14 bytes) */
static int bounded_input(netif_t *device, const uint8_t *data, int length)
{
	if (length >= 14 && data[12] == 0x08 && data[13] == 0x00 && !bounded_ipv4(data + 14, length - 14))
		return 0;
	return kos_input(device, data, length);
}

#if defined(HALO_DC_SERIAL_PPP)
/* (PPP's: IPv4 alone, ppp-lean.patch's hook) */
static int bounded_ppp_input(const uint8_t *data, size_t length)
{
	return bounded_ipv4(data, (int)length);
}
#endif

/* ---------- the network's threads' stacks */

/* the BBA's receive worker and the network's work queue (net-lean.patch):
below where each is when the network comes up, their stacks are painted, so
how deep each has been since can be read back (dc_kos_net_stacks). Their
stacks are KOS's (aligned_alloc), and an interrupt runs on KOS's own stack,
so below a thread's saved stack pointer nothing of it lives. */
#define STACK_PAINT 0x5AA5C33CUL
#define NETWORK_THREADS 2
static char const *const network_thread_labels[NETWORK_THREADS] = { "bba-rx-worker", "[workqueue]" };
static kthread_t *network_threads[NETWORK_THREADS];

/* every thread there is when the network comes up: its label and its stack's size, logged once (the heap's
holders: thread stacks are a block each) */
#define LISTED_THREADS 24
static struct
{
	char label[16];
	unsigned long stack_size;
} listed_threads[LISTED_THREADS];
static int listed_thread_count;

static int network_thread_find(kthread_t *thread, void *data)
{
	int index;

	(void)data;
	if (listed_thread_count < LISTED_THREADS)
	{
		strncpy(listed_threads[listed_thread_count].label, thread->label, sizeof(listed_threads[0].label) - 1);
		listed_threads[listed_thread_count].stack_size = (unsigned long)thread->stack_size;
		listed_thread_count++;
	}
	for (index = 0; index < NETWORK_THREADS; index++)
	{
		if (!strcmp(thread->label, network_thread_labels[index]))
			network_threads[index] = thread;
	}
	return 0;
}

/* The adapter's transmit, which never blocks the thread that sends (2026-11-10, after disc 263). KOS's own waits for
the link to be stable, and for a free transmit buffer, with no limit: a cable pulled, or a link renegotiating, would
hold the game thread (a main-thread send) for as long as it lasted. Here a frame the adapter will not take within
TX_WAIT_US is dropped (the netcode's datagrams are lossy by design and its reliable layer and TCP resend), and for
TX_HOLD_US after one the next frames get a single try each, so a dead link costs a frame microseconds, not 3 ms a
send. In an interrupt: one try. Counted: dc_kos_net_counters's tx_dropped. */
#define TX_WAIT_US 3000ULL
#define TX_HOLD_US 200000ULL

static int (*kos_if_tx)(netif_t *self, const uint8_t *data, int length, int blocking);
static unsigned long long tx_hold_until_us;

/* (a test switch, LAN M2 for the lobby design's R4: debug.net_tcp_loss N drops one outgoing TCP frame in N, at
random, as a lossy line would: KOS's TCP must send it again. 0, the default, drops none) */
static unsigned long tcp_loss_one_in;
static unsigned long tcp_loss_seed = 0x2545F491UL;
static unsigned long tcp_loss_dropped;

static int tcp_loss_drop(const uint8_t *data, int length)
{
	/* (Ethernet's type IPv4, the IP header's protocol TCP) */
	if (!tcp_loss_one_in || length < 14 + 20 || data[12] != 0x08 || data[13] != 0x00 || data[14 + 9] != 6)
		return 0;
	tcp_loss_seed = tcp_loss_seed * 1103515245UL + 12345UL;
	if ((tcp_loss_seed >> 8) % tcp_loss_one_in)
		return 0;
	tcp_loss_dropped++;
	return 1;
}

static int bounded_tx_inner(netif_t *self, const uint8_t *data, int length, int blocking)
{
	unsigned long long now, give_up;

	(void)blocking;
	if (tcp_loss_drop(data, length))
		return 0;
	if (irq_inside_int())
		return kos_if_tx(self, data, length, NETIF_NOBLOCK);
	now = timer_us_gettime64();
	if (now < tx_hold_until_us)
	{
		if (kos_if_tx(self, data, length, NETIF_NOBLOCK) == 0)
			return 0;
		counters.tx_dropped++;
		return -1;
	}
	give_up = now + TX_WAIT_US;
	for (;;)
	{
		if (kos_if_tx(self, data, length, NETIF_NOBLOCK) == 0)
			return 0;
		if (timer_us_gettime64() >= give_up)
			break;
		thd_pass();
	}
	tx_hold_until_us = timer_us_gettime64() + TX_HOLD_US;
	counters.tx_dropped++;
	return -1;
}

/* (task M3: what a send costs the thread that makes it, counted) */
static int bounded_tx(netif_t *self, const uint8_t *data, int length, int blocking)
{
	unsigned long long start = timer_us_gettime64();
	int result = bounded_tx_inner(self, data, length, blocking);

	counters.tx_microseconds += timer_us_gettime64() - start;
	counters.tx_calls++;
	return result;
}

static void network_stacks_paint(void)
{
	int index;
	int interrupts = irq_disable();

	thd_each(network_thread_find, NULL);
	for (index = 0; index < NETWORK_THREADS; index++)
	{
		kthread_t *thread = network_threads[index];
		unsigned long *word, *end;

		if (!thread || thread == thd_current || !thread->stack)
			continue;
		/* (a few words short of the saved stack pointer) */
		end = (unsigned long *)(CONTEXT_SP(thread->context) & ~3UL) - 4;
		for (word = (unsigned long *)thread->stack; word < end; word++)
			*word = STACK_PAINT;
	}
	irq_restore(interrupts);
	for (index = 0; index < listed_thread_count; index++)
	{
		dbglog(DBG_INFO, "network: thread \"%s\", stack %lu KB\n", listed_threads[index].label,
			listed_threads[index].stack_size / 1024);
	}
}

void dc_kos_net_stacks(unsigned long *receive_used, unsigned long *receive_size, unsigned long *queue_used,
	unsigned long *queue_size)
{
	unsigned long *used[NETWORK_THREADS] = { receive_used, queue_used };
	unsigned long *size[NETWORK_THREADS] = { receive_size, queue_size };
	int index;

	for (index = 0; index < NETWORK_THREADS; index++)
	{
		kthread_t *thread = network_threads[index];
		unsigned long const *word, *end;

		*used[index] = *size[index] = 0;
		if (!thread || !thread->stack)
			continue;
		word = (unsigned long const *)thread->stack;
		end = (unsigned long const *)((char const *)thread->stack + thread->stack_size);
		while (word < end && *word == STACK_PAINT)
			word++;
		*size[index] = (unsigned long)thread->stack_size;
		*used[index] = (unsigned long)((char const *)end - (char const *)word);
	}
}

/* ---------- the TCP echo test (LAN M2, the lobby design's R4)

debug.net_tcp_echo "ADDRESS:PORT": a thread of its own connects a TCP stream to an echo server there (on the Mac:
dreamcast/tools/tcp_echo_server.py) and every 100 ms sends a 16-byte record, its number and the time it was sent;
each record that comes back is timed. A line a second: "tcp-echo: sent=N back=N rt_median=MS rt_max=MS late=N
dropped=N" (from 40 s in), late the records back more than 3 median round trips plus 30 ms after they were sent (TCP sent a segment
again), dropped the frames debug.net_tcp_loss took. Off unless set: a test, not the game. The stream has the game's
buffers (STREAM_BUFFER_SIZE each way, set before it connects), and debug.net_tcp_burst N also queues N bytes of
records at once every 5 s, sent as the buffer takes them (phase ONE-B: a late joiner's objects through 4 KB) */
#define TCP_ECHO_RECORD 16
#define TCP_ECHO_SAMPLES 64
static unsigned long tcp_echo_burst;
static unsigned long tcp_echo_delay_ms = 40000;
/* (the totals at the last line, for the QR code: a card-swap disc's console has no log; phase ONE-B, items 2 and 5) */
static struct
{
	unsigned long sent, back, worst;
} tcp_echo_totals;

void dc_kos_tcp_echo_totals(unsigned long *sent, unsigned long *back, unsigned long *worst)
{
	*sent = tcp_echo_totals.sent;
	*back = tcp_echo_totals.back;
	*worst = tcp_echo_totals.worst;
}

static void *tcp_echo_thread(void *argument)
{
	struct sockaddr_in address = *(struct sockaddr_in *)argument;
	int kos = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
	unsigned long sent = 0, back = 0, late = 0;
	unsigned long samples[TCP_ECHO_SAMPLES];
	int sample_count = 0, have = 0;
	unsigned char in[TCP_ECHO_RECORD];
	unsigned long long next_send, next_line, next_burst;
	unsigned long burst_left = 0;
	unsigned char pending[TCP_ECHO_RECORD];
	int pending_at = TCP_ECHO_RECORD;
	unsigned long worst = 0, median = 0;

	free(argument);
	/* (debug.net_tcp_delay ms in, 40 s by default: after the hosted map's load. With the stream up from the start the
	guest stopped during a disc load in Flycast, every run: the adapter's interrupt printed "No space in RX buffer" while
	a thread held stdio's lock (2026-11-13, LAN M2; net-lean.patch now counts it). 0 runs the stream across the load) */
	if (tcp_echo_delay_ms)
		thd_sleep((int)tcp_echo_delay_ms);
	if (kos >= 0)
	{
		int size = STREAM_BUFFER_SIZE;

		setsockopt(kos, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
		setsockopt(kos, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	}
	if (kos < 0 || connect(kos, (struct sockaddr *)&address, sizeof(address)) < 0)
	{
		printf("tcp-echo: no connection (errno %d)\n", errno);
		if (kos >= 0)
			close(kos);
		return NULL;
	}
	fcntl(kos, F_SETFL, O_NONBLOCK);
	printf("tcp-echo: connected, loss one frame in %lu, buffers %d, burst %lu\n", tcp_loss_one_in,
		(int)STREAM_BUFFER_SIZE, tcp_echo_burst);
	next_send = next_line = next_burst = timer_ms_gettime64();
	for (;;)
	{
		unsigned long long now = timer_ms_gettime64();
		int got;

		/* (a record is sent whole, in as many sends as the buffer takes: pending holds the one under way) */
		while (pending_at < TCP_ECHO_RECORD)
		{
			int done = send(kos, pending + pending_at, (size_t)(TCP_ECHO_RECORD - pending_at), 0);

			if (done <= 0)
				break;
			pending_at += done;
		}
		if (tcp_echo_burst && now >= next_burst)
		{
			burst_left += tcp_echo_burst / TCP_ECHO_RECORD;
			next_burst += 5000;
		}
		while (pending_at == TCP_ECHO_RECORD && (burst_left || now >= next_send))
		{
			int done;

			memset(pending, 0, sizeof(pending));
			memcpy(pending, &sent, sizeof(sent));
			memcpy(pending + 4, &now, sizeof(now));
			sent++;
			if (burst_left)
				burst_left--;
			else
				next_send += 100;
			pending_at = 0;
			while (pending_at < TCP_ECHO_RECORD &&
				(done = send(kos, pending + pending_at, (size_t)(TCP_ECHO_RECORD - pending_at), 0)) > 0)
			{
				pending_at += done;
			}
		}
		while ((got = recv(kos, in + have, (size_t)(TCP_ECHO_RECORD - have), 0)) > 0)
		{
			have += got;
			if (have == TCP_ECHO_RECORD)
			{
				unsigned long long stamp;
				unsigned long trip;

				memcpy(&stamp, in + 4, sizeof(stamp));
				trip = (unsigned long)(timer_ms_gettime64() - stamp);
				back++;
				if (trip > worst)
					worst = trip;
				if (median && trip > 3 * median + 30)
					late++;
				samples[sample_count++ % TCP_ECHO_SAMPLES] = trip;
				have = 0;
			}
		}
		if (got == 0)
		{
			printf("tcp-echo: the server closed the stream\n");
			break;
		}
		if (now >= next_line)
		{
			/* (the median of the last samples, by counting) */
			int count = sample_count < TCP_ECHO_SAMPLES ? sample_count : TCP_ECHO_SAMPLES, index, other;

			for (index = 0; index < count; index++)
			{
				int below = 0;

				for (other = 0; other < count; other++)
					below += samples[other] < samples[index];
				if (below == count / 2)
				{
					median = samples[index];
					break;
				}
			}
			/* port: (phase KST) and what KOS's TCP did with the segments that did not fit (net-lean.patch's
			   counters; weak: KOS's own net_tcp.c has none): this stream's, then every other's (the host's own
			   join): overlap, past the window, out of order, the window leaked, sends past the peer's window,
			   and this stream's window last advertised */
#define KOS_COUNTER(name) extern unsigned long name __attribute__((weak))
			KOS_COUNTER(halo_tcp_rx_overlap); KOS_COUNTER(halo_tcp_rx_past); KOS_COUNTER(halo_tcp_rx_ooo);
			KOS_COUNTER(halo_tcp_rx_leak); KOS_COUNTER(halo_tcp_rx_txover); KOS_COUNTER(halo_tcp_rx_wnd);
			KOS_COUNTER(halo_tcp_other_overlap); KOS_COUNTER(halo_tcp_other_past); KOS_COUNTER(halo_tcp_other_ooo);
			KOS_COUNTER(halo_tcp_other_leak); KOS_COUNTER(halo_tcp_other_txover);
#undef KOS_COUNTER
			char kos_rx[160] = "";

			if (&halo_tcp_rx_overlap)
				snprintf(kos_rx, sizeof(kos_rx), " rx_overlap=%lu rx_past=%lu rx_ooo=%lu rx_leak=%lu "
					"tx_over=%lu rx_wnd=%lu other=%lu/%lu/%lu/%lu/%lu", halo_tcp_rx_overlap, halo_tcp_rx_past,
					halo_tcp_rx_ooo, halo_tcp_rx_leak, halo_tcp_rx_txover, halo_tcp_rx_wnd,
					halo_tcp_other_overlap, halo_tcp_other_past, halo_tcp_other_ooo, halo_tcp_other_leak,
					halo_tcp_other_txover);
			printf("tcp-echo: sent=%lu back=%lu rt_median=%lu rt_max=%lu late=%lu dropped=%lu%s\n", sent,
				back, median, worst, late, tcp_loss_dropped, kos_rx);
			/* port: (phase KST) the echoes stopped (none back for 5 lines with more than 500 out): KOS's last
			   segments on the stream and its state (net-lean.patch's halo_tcp_dump), then 10 lines later again,
			   and the adapter's full-ring drops */
			{
				extern void halo_tcp_dump(void) __attribute__((weak));
				extern unsigned long halo_bba_rx_full __attribute__((weak));
				static unsigned long last_back, still;

				still = back == last_back && sent - back > 500 ? still + 1 : 0;
				last_back = back;
				if ((still == 5 || still == 15) && halo_tcp_dump)
				{
					printf("tcp-echo: stalled %lu lines, rx_full=%lu\n", still,
						&halo_bba_rx_full ? halo_bba_rx_full : 0ul);
					halo_tcp_dump();
				}
			}
			tcp_echo_totals.sent = sent;
			tcp_echo_totals.back = back;
			tcp_echo_totals.worst = worst;
			next_line += 1000;
		}
		thd_sleep(5);
	}
	close(kos);
	return NULL;
}

static void tcp_echo_start(void)
{
	const char *config_string(const char *name);
	long config_integer(const char *name);
	const char *text = config_string("debug.net_tcp_echo");
	const char *colon;
	struct sockaddr_in *address;
	char host[32];

	tcp_loss_one_in = (unsigned long)(config_integer("debug.net_tcp_loss") > 0 ?
		config_integer("debug.net_tcp_loss") : 0);
	tcp_echo_burst = (unsigned long)(config_integer("debug.net_tcp_burst") > 0 ? config_integer("debug.net_tcp_burst") : 0);
	tcp_echo_delay_ms = (unsigned long)(config_integer("debug.net_tcp_delay") > 0 ? config_integer("debug.net_tcp_delay") : 0);
	/* port: (phase KST) debug.net_tcp_cut N: KOS's TCP takes every Nth in-order segment as if its window ended
	   halfway through it (net-lean.patch's halo_tcp_test_cut), the trigger of the stream's wedge, forced */
	{
		extern unsigned long halo_tcp_test_cut __attribute__((weak));

		if (&halo_tcp_test_cut && text && *text && config_integer("debug.net_tcp_cut") > 0)
			halo_tcp_test_cut = (unsigned long)config_integer("debug.net_tcp_cut");
	}
	if (!text || !*text || !(colon = strchr(text, ':')) || (size_t)(colon - text) >= sizeof(host))
		return;
	memcpy(host, text, (size_t)(colon - text));
	host[colon - text] = 0;
	address = calloc(1, sizeof(*address));
	if (!address)
		return;
	address->sin_family = AF_INET;
	address->sin_port = htons((unsigned short)atoi(colon + 1));
	if (inet_pton(AF_INET, host, &address->sin_addr) != 1)
	{
		free(address);
		return;
	}
	/* port: (phase KST) KOS's receive counters and the cut for this stream alone (the network test's host also
	   joins its own game over TCP) */
	{
		extern unsigned long halo_tcp_test_port __attribute__((weak));

		if (&halo_tcp_test_port)
			halo_tcp_test_port = (unsigned long)atoi(colon + 1);
	}
	thd_create(1, tcp_echo_thread, address);
}

/* port (task M3, build.py --w5500-only, MEASURING): a console on dcload-ip has the broadband adapter busy carrying the
loader (bba_init would reset it), so a test program over the W5500 board starts only that driver */
#if defined(HALO_DC_W5500_ONLY)
#define BBA_INIT() ((void)0)
#else
#define BBA_INIT() bba_init()
#endif

/* port (task M3): the driver's receive thread starts with the adapter either way (it brings the lease in); with
--w5500-poll dc_kos_net_poll stops it once there is an address and the game polls the chip */
#define W5500_THREAD true
#if defined(HALO_DC_W5500_POLL)
extern netif_t w5500_if;
static int poll_taken; /* the driver's thread stopped: the game polls */
#endif

#if defined(HALO_DC_ONE_PROGRAM)
/* (the drivers registered once: a driver stays registered after net_shutdown, which only stops and shuts down the
devices, and net_init probes and starts them again. bba_init and w5500_adapter_init detect first and register only a
device that answers: the detect reads a chip's registers and allocates nothing, so split screen's menus take it, as
the greyed items need, with no thread and no section) */
static int drivers_registered;
static int adapter_registered;
extern netif_t w5500_if;
long config_integer(const char *name);
static int w5500_warm; /* (the W5500 initialised at the menus; cleared when the network is stopped) */

int dc_kos_net_adapter_present(void)
{
	/* port (task SPP): PPP over the serial port named in network.txt is the way in: no adapter probed (the W5500's
	probe would take the same port, and on dcload-ip the broadband adapter carries the loader). The menus offer the
	network modes; a far side that does not answer is said when one is entered */
	if (SERIAL_PPP_NAMED())
		return 1;
	if (!drivers_registered)
	{
		drivers_registered = 1;
		BBA_INIT();
		w5500_adapter_init(NULL, W5500_THREAD);
		adapter_registered = !LIST_EMPTY(&net_if_list);
		dbglog(DBG_INFO, "one program: adapter %s\n", adapter_registered ? "answers" : "none answers");
	}
	/* port (task M3, the pause when System Link or Dreamcast Live is picked): the W5500 initialised at the menus, where its
	PHY's 1.7 s of autonegotiation passes unseen, not in the pick's net_init (net_dev_init skips an initialised device, and
	if_start finds the link up at once). The first DHCPDISCOVER after a fresh link-up was lost in one of two runs (the
	retry is KOS's 4 s later: net_init 5.5 s against 1.9 s); a link long up does not lose it */
	if (adapter_registered && !w5500_warm && (w5500_if.flags & NETIF_DETECTED) && !network_started &&
		!config_integer("debug.w5500_cold"))
	{
		unsigned long long began = timer_ms_gettime64();

		w5500_warm = 1;
		if (w5500_if.if_init(&w5500_if) < 0)
			dbglog(DBG_INFO, "network: the W5500's early init failed\n");
		else
			dbglog(DBG_INFO, "network: the W5500 initialised at the menus (%lu ms)\n",
				(unsigned long)(timer_ms_gettime64() - began));
	}
	/* port (task SPA): with no adapter answering, PPP on the serial port may still be found when a mode is entered: the
	menus offer the network modes (the entry says "No network adapter" when the probe finds nothing too) */
	return adapter_registered || SERIAL_PPP_PROBING();
}
#else
int dc_kos_net_adapter_present(void)
{
	return 1;
}
#endif

#if defined(HALO_DC_W5500_ONLY)
/* port (task M3, MEASURING): the frames of net_init by time, kept in a ring and printed after it (a print mid-way is a
~40 ms stall over dcload): where the 4 s of a lost DHCPDISCOVER's retry would show */
extern netif_t w5500_if;
static struct
{
	unsigned long ms;
	unsigned short length, type, port;
	char kind;
} trace_ring[96];
static int trace_count;
static unsigned long long trace_began_ms;
static net_input_func trace_kos_input;
static int (*trace_kos_tx)(netif_t *self, const uint8_t *data, int length, int blocking);

static void trace_note(char kind, const uint8_t *data, int length)
{
	if (trace_count < (int)(sizeof(trace_ring) / sizeof(trace_ring[0])))
	{
		trace_ring[trace_count].ms = (unsigned long)(timer_ms_gettime64() - trace_began_ms);
		trace_ring[trace_count].kind = kind;
		trace_ring[trace_count].length = (unsigned short)length;
		trace_ring[trace_count].type = length >= 14 ? (unsigned short)((data[12] << 8) | data[13]) : 0;
		trace_ring[trace_count].port = length >= 14 + 20 + 8 && data[12] == 0x08 && data[13] == 0x00 ?
			(unsigned short)((data[14 + (data[14] & 0x0F) * 4 + 2] << 8) | data[14 + (data[14] & 0x0F) * 4 + 3]) : 0;
		trace_count++;
	}
}

static int trace_input(netif_t *device, const uint8_t *data, int length)
{
	trace_note('r', data, length);
	return trace_kos_input(device, data, length);
}

static int trace_tx(netif_t *self, const uint8_t *data, int length, int blocking)
{
	trace_note('t', data, length);
	return trace_kos_tx(self, data, length, blocking);
}
#endif

int dc_kos_net_start(void)
{
#if defined(HALO_DC_ONE_PROGRAM)
	/* port: the one program (phase OP1): KOS's network only in a network mode, whose section holds the adapter's
	stacks and ring (dc_one_program.c). Split screen is the loopback alone and never starts it */
	if (!HALO_DC_NET_ON())
		return 0;
#endif
	if (network_started)
		return adapter_up;
	network_started = 1;
	next_ephemeral_port = 0;
#if defined(HALO_DC_ONE_PROGRAM)
	listed_thread_count = 0;
#endif
#if defined(HALO_DC_SERIAL_PPP)
	int ppp_way = 0;

	/* port (task SPP): PPP over the serial port, when network.txt names it, in place of the adapters: the link made
	first (its address from IPCP), then KOS's network on it (net_init finds the PPP interface and, with an address,
	asks no DHCP). Brief SPA: a rate the probe found earlier is the same, but a link that does not answer again is
	forgotten, and the adapters and the probe run as for a first start */
	if (SERIAL_PPP_NAMED())
	{
		if (dc_serial_ppp_connect())
			ppp_way = 1;
		else if (dc_serial_ppp_forced())
		{
			dbglog(DBG_INFO, "network: serial PPP: no link: the loopback alone\n");
			return adapter_up = 0;
		}
		else
			dc_serial_ppp_forget();
	}
	if (!ppp_way)
#endif
	/* (KOS's drivers registered and probed, as hardware.c's eth_init does
	outside INIT_NET, but for the HIT-0300 LAN adapter's: rare, and left out
	for memory, the user, 2026-11-03) */
#if defined(HALO_DC_ONE_PROGRAM)
	dc_kos_net_adapter_present();
#else
	{
		BBA_INIT();
		w5500_adapter_init(NULL, W5500_THREAD);
	}
#endif
#if defined(HALO_DC_SERIAL_PPP)
	/* port (task SPA): neither the broadband adapter nor the W5500 answered (the W5500's probe is over and the serial port
	is free): PPP on the port at the likely rates, under 2 s when nothing is on it. network.txt's rate forced it above;
	network.serial_ppp_probe = 0 turns this off */
	if (!ppp_way && SERIAL_PPP_PROBING() && LIST_EMPTY(&net_if_list))
	{
		if (dc_serial_ppp_probe())
			ppp_way = 1;
		else
		{
			dbglog(DBG_INFO, "network: no adapter, no PPP on the serial port: the loopback alone\n");
			return adapter_up = 0;
		}
	}
#endif
	/* port (task W5): net_init waits for a DHCP lease (KOS 60 s; net-lean.patch's HALO_DHCP_WAIT_MS bounds it) and then
	returns -1, with the adapter up and its DHCP still retrying in KOS's work queue. That is an adapter with no address
	yet, not no adapter: the menus say "waiting for a network address" (dc_kos_live_status) and the lease, when it
	comes, is used. Only no device at all is the loopback alone */
	{
		/* (task M3: the start's time by stage, the pause when a mode is picked) */
		unsigned long long began = timer_ms_gettime64();

#if defined(HALO_DC_W5500_ONLY)
		trace_count = 0;
		trace_began_ms = began;
		trace_kos_input = net_input_set_target(trace_input);
		trace_kos_tx = w5500_if.if_tx;
		w5500_if.if_tx = trace_tx;
#endif
		net_init(0);
		dbglog(DBG_INFO, "network: net_init %lu ms\n", (unsigned long)(timer_ms_gettime64() - began));
#if defined(HALO_DC_W5500_ONLY)
		net_input_set_target(trace_kos_input);
		w5500_if.if_tx = trace_kos_tx;
		{
			int at;

			for (at = 0; at < trace_count; at++)
				dbglog(DBG_INFO, "network: trace %lu ms: %s %u bytes type %04x port %u\n", trace_ring[at].ms,
					trace_ring[at].kind == 't' ? "tx" : "rx", trace_ring[at].length, trace_ring[at].type,
					trace_ring[at].port);
		}
#endif
	}
	if (!net_default_dev)
	{
		dbglog(DBG_INFO, "network: no adapter: the loopback alone\n");
		return adapter_up = 0;
	}
	kos_input = net_input_set_target(bounded_input);
#if defined(HALO_DC_SERIAL_PPP)
	if (SERIAL_PPP_NAMED())
		dc_serial_ppp_net_ready(bounded_ppp_input);
#endif
	if (!kos_if_tx && net_default_dev->if_tx)
	{
		kos_if_tx = net_default_dev->if_tx;
		net_default_dev->if_tx = bounded_tx;
	}
	network_stacks_paint();
	dbglog(DBG_INFO, "network: %s, %d.%d.%d.%d\n", net_default_dev->descr,
		net_default_dev->ip_addr[0], net_default_dev->ip_addr[1], net_default_dev->ip_addr[2],
		net_default_dev->ip_addr[3]);
	tcp_echo_start();
	return adapter_up = 1;
}

#if defined(HALO_DC_ONE_PROGRAM)
/* the network down again (the one program leaving a network mode, dc_one_program.c): every socket of ours closed,
KOS's network shut down (net_shutdown: its work queue's thread and the adapter's receive worker stopped and joined,
DHCP, TCP, UDP and the sockets' layer shut down, the devices stopped) and its input given back, so that the next
dc_kos_net_start starts it as the program's first did. The loopback's sockets go too: the game has disposed of its
server and client before a mode ends */
void dc_kos_net_stop(void)
{
	int index, closed = 0;

	/* (Dreamcast Live's tunnel first: its BYE goes while the adapter is up) */
	dc_kos_live_stop();
	for (index = 0; index < MAXIMUM_SOCKETS; index++)
	{
		if (sockets[index].used)
		{
			dc_kos_net_close(index);
			closed++;
		}
	}
	if (network_started)
	{
		if (kos_input)
			net_input_set_target(kos_input);
		kos_input = NULL;
#if defined(HALO_DC_W5500_POLL)
		/* (the thread is already stopped and joined: the driver's stop would join it again) */
		if (poll_taken && net_default_dev == &w5500_if)
			w5500_if.flags &= ~NETIF_RUNNING;
		poll_taken = 0;
#endif
		/* (nothing when net_init found no adapter: it never initialised) */
		net_shutdown();
#if defined(HALO_DC_SERIAL_PPP)
		/* (the PPP link after KOS's network, whose last frames it carried) */
		dc_serial_ppp_stop();
#endif
	}
	for (index = 0; index < NETWORK_THREADS; index++)
		network_threads[index] = NULL;
	dbglog(DBG_INFO, "network: down (%d sockets closed)\n", closed);
	network_started = 0;
	adapter_up = 0;
	w5500_warm = 0; /* (net_shutdown shut the device down: the menus initialise it again) */
}
#endif

#if defined(HALO_DC_W5500_POLL)
/* port (task M3, build.py --w5500-poll): the game polls the W5500 where KOS's driver has a thread sleeping 7 ms (a
10 ms tick on this kernel) between looks. The thread stays on while the adapter gets its lease (DHCP's reply must be
read by someone while net_init waits); the first poll after there is an address stops it and takes over. The chip's
frames are read one a call (w5500_rx_poll), so a poll loops until it has none, up to POLL_MAXIMUM */
enum { POLL_MINIMUM_US = 2000, POLL_MAXIMUM = 24 };
static unsigned long long poll_last_us;

/* (the A/B's switch, dc_kos_net.c's schedule: 1 poll, 0 the driver's thread) */
static int poll_wanted = -1; /* (unset: the poll, unless debug.w5500_ab runs the A/B, which starts with the thread) */

void dc_kos_net_poll_want(int poll)
{
	poll_wanted = poll;
}

int dc_kos_net_poll_active(void)
{
	return poll_taken;
}

void dc_kos_net_poll(void)
{
	unsigned long long start;
	int read;

	if (!adapter_up || net_default_dev != &w5500_if)
		return;
	if (poll_wanted < 0)
	{
		long config_integer(const char *name);

		poll_wanted = config_integer("debug.w5500_ab") <= 0;
	}
	if (!poll_wanted)
	{
		/* (back to the driver's thread: its start makes the thread when RUNNING is clear) */
		if (poll_taken)
		{
			start = timer_us_gettime64();
			w5500_if.flags &= ~NETIF_RUNNING;
			w5500_if.if_start(&w5500_if);
			poll_taken = 0;
			dbglog(DBG_INFO, "network: the W5500's receive thread started again (%lu us)\n",
				(unsigned long)(timer_us_gettime64() - start));
		}
		return;
	}
	if (!(w5500_if.flags & NETIF_RUNNING))
		return;
	start = timer_us_gettime64();
	if (!poll_taken)
	{
		if (!net_default_dev->ip_addr[0] && !net_default_dev->ip_addr[1] && !net_default_dev->ip_addr[2] &&
			!net_default_dev->ip_addr[3])
		{
			return;
		}
		/* (the driver's stop joins the thread and clears RUNNING, which its transmit needs: put back) */
		w5500_if.if_stop(&w5500_if);
		w5500_if.flags |= NETIF_RUNNING;
		poll_taken = 1;
		dbglog(DBG_INFO, "network: the W5500's receive thread stopped (%lu us), the game polls\n",
			(unsigned long)(timer_us_gettime64() - start));
		start = timer_us_gettime64();
	}
	else if (start - poll_last_us < POLL_MINIMUM_US)
	{
		return;
	}
	for (read = 0; read < POLL_MAXIMUM && w5500_if.if_rx_poll(&w5500_if); read++)
		;
	poll_last_us = timer_us_gettime64();
	counters.poll_microseconds += poll_last_us - start;
	counters.poll_calls++;
	counters.poll_packets += (unsigned long)read;
}
#endif

unsigned long dc_kos_net_address(void)
{
	unsigned long address;

	if (!adapter_up || !net_default_dev)
		return 0;
	memcpy(&address, net_default_dev->ip_addr, sizeof(address));
	return address;
}

static unsigned long live_own_address(void);

/* a destination on this machine: the loopback's (and in Dreamcast Live this console's stand-in) */
static int local_destination(unsigned long address)
{
	return address == LOOPBACK_ADDRESS || (address != 0 && address == dc_kos_net_address())
#if defined(HALO_DC_ONE_PROGRAM)
		|| (address != 0 && address == live_own_address())
#endif
		;
}

#if defined(HALO_DC_ONE_PROGRAM)
/* (Dreamcast Live: the tunnel, at the end of this file) */
#define LIVE() (halo_dc_net_mode == HALO_DC_MODE_DREAMCAST_LIVE)
static void live_tick(void);
static int live_member_of(unsigned long address);
static int live_connect(struct dc_socket *socket, unsigned long address, unsigned short port);
static int live_stream_ready(struct dc_socket *socket);
static void live_datagram_send(unsigned short source_port, unsigned long address, unsigned short port,
	const void *buffer, int length);
static int live_datagram_take(struct dc_socket *socket, void *buffer, int length, unsigned long *address,
	unsigned short *port);
static void live_datagrams_free(struct dc_socket *socket);
static unsigned long live_datagram_length(struct dc_socket *socket);
static unsigned long live_own_address(void);

/* port: Dreamcast Live reaches other machines only through its tunnel (phase R2, the lobby design's sections 2 and
4): a datagram or a connection to any other address goes nowhere, so that no LAN game is found or joined in Online
mode (the user: no mixing of LAN and online in one game). System Link is the LAN's */
static int outside_closed(unsigned long address)
{
	return LIVE() && !local_destination(address) && address != 0xFFFFFFFFUL && !live_member_of(address);
}
#else
#define LIVE() 0
#define outside_closed(address) 0
#endif

/* ---------- ports */

static int port_taken(unsigned short port, int stream)
{
	int index;

	for (index = 0; index < MAXIMUM_SOCKETS; index++)
	{
		if (sockets[index].used && sockets[index].stream == stream && sockets[index].port == port &&
			sockets[index].end != 1)
		{
			return 1;
		}
	}
	return 0;
}

static int kos_socket_make(struct dc_socket *entry);

/* gives the socket a port (KOS's socket bound to it too, made for a stream
when kos is set), if it has none */
static int socket_take_port(struct dc_socket *socket, unsigned long address, unsigned short port, int kos)
{
	if (!port)
	{
		int tries;

		for (tries = 0; tries < EPHEMERAL_PORT_COUNT; tries++)
		{
			port = htons((unsigned short)(EPHEMERAL_PORT_FIRST + next_ephemeral_port));
			next_ephemeral_port = (unsigned short)((next_ephemeral_port + 1) % EPHEMERAL_PORT_COUNT);
			if (!port_taken(port, socket->stream))
				break;
		}
	}
	else if (port_taken(port, socket->stream))
	{
		return fail(WSAEADDRINUSE);
	}
	if (kos && kos_socket_make(socket) < 0)
		return -1;
	if (socket->kos >= 0)
	{
		struct sockaddr_in kos;
		int one = 1;

		kos_address(&kos, address, port);
		if (socket->stream)
			setsockopt(socket->kos, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
		if (bind(socket->kos, (struct sockaddr *)&kos, sizeof(kos)) < 0)
			return fail_errno();
	}
	socket->port = port;
	socket->address = address;
	return 0;
}

/* ---------- sockets */

/* the socket's KOS socket, made now if it has none (no adapter: none) */
static int kos_socket_make(struct dc_socket *entry)
{
	/* (Dreamcast Live: the game's sockets are this side's alone, the tunnel's KOS sockets carry them: no KOS socket
	bound to 5150 or 5151, and no listening one (its 16 KB of TCP buffers, the lobby design's section 6)) */
	if (entry->kos >= 0 || !adapter_up || LIVE())
		return 0;
	entry->kos = socket(PF_INET, entry->stream ? SOCK_STREAM : SOCK_DGRAM, entry->stream ? IPPROTO_TCP : IPPROTO_UDP);
	if (entry->kos < 0)
		return fail_errno();
	fcntl(entry->kos, F_SETFL, O_NONBLOCK);
	if (entry->stream)
	{
		int size = STREAM_BUFFER_SIZE;

		setsockopt(entry->kos, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
		setsockopt(entry->kos, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	}
	return 0;
}

static int socket_new(int stream, int with_kos)
{
	int index;

	for (index = 0; index < MAXIMUM_SOCKETS; index++)
	{
		struct dc_socket *entry = &sockets[index];

		if (entry->used)
			continue;
		memset(entry, 0, sizeof(*entry));
		entry->kos = -1;
		entry->stream = stream;
		entry->end = -1;
		/* (a stream's, later: kos_socket_make) */
		if (with_kos && !stream && kos_socket_make(entry) < 0)
			return -1;
		entry->used = 1;
		return index;
	}
	return fail(WSAEMFILE);
}

int dc_kos_net_socket(int stream)
{
	int result;

	mutex_lock(&sockets_lock);
	result = socket_new(stream, 1);
	mutex_unlock(&sockets_lock);
	return result;
}

static void connection_close_end(struct dc_socket *socket)
{
	struct loopback_connection *connection = socket->connection;

	if (!connection)
		return;
	/* (what it would have sent: the other end reads the close) */
	connection->ways[1 - socket->end].closed = 1;
	connection->ways[socket->end].closed = 1;
	if (--connection->ends == 0)
		free(connection);
	socket->connection = NULL;
}

int dc_kos_net_close(int handle)
{
	struct dc_socket *socket;
	int index;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (!socket)
	{
		mutex_unlock(&sockets_lock);
		return -1;
	}
	if (socket->kos >= 0)
		close(socket->kos);
	connection_close_end(socket);
	/* (the connections waiting on it are refused: a relayed one's stream to the server closed) */
	for (index = 0; index < socket->pending_count; index++)
	{
		connection_close_end(&sockets[socket->pending[index]]);
		if (sockets[socket->pending[index]].kos >= 0)
			close(sockets[socket->pending[index]].kos);
		sockets[socket->pending[index]].used = 0;
	}
	free(socket->datagrams);
#if defined(HALO_DC_ONE_PROGRAM)
	live_datagrams_free(socket);
#endif
	socket->used = 0;
	mutex_unlock(&sockets_lock);
	return 0;
}

int dc_kos_net_stream(int handle)
{
	struct dc_socket *socket = socket_get(handle);

	return socket ? socket->stream : -1;
}

int dc_kos_net_bind(int handle, unsigned long address, unsigned short port)
{
	struct dc_socket *socket;
	int result;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	result = !socket ? -1 : socket->port ? fail(WSAEINVAL) : socket_take_port(socket, address, port, 1);
	mutex_unlock(&sockets_lock);
	return result;
}

/* the loopback's listening socket on the port, or NULL */
static struct dc_socket *listener(unsigned short port)
{
	int index;

	for (index = 0; index < MAXIMUM_SOCKETS; index++)
	{
		if (sockets[index].used && sockets[index].stream && sockets[index].listening && sockets[index].port == port)
			return &sockets[index];
	}
	return NULL;
}

static int loopback_connect(struct dc_socket *socket, unsigned short port)
{
	struct dc_socket *server = listener(port);
	struct loopback_connection *connection;
	int accepted;

	if (!server || server->pending_count >= (int)(sizeof(server->pending) / sizeof(server->pending[0])))
		return fail(WSAECONNREFUSED);
	if (!socket->port && socket_take_port(socket, 0, 0, 0) < 0)
		return -1;
	connection = calloc(1, sizeof(*connection));
	if (!connection)
		return fail(WSAENOBUFS);
	accepted = socket_new(1, 0);
	if (accepted < 0)
	{
		free(connection);
		return -1;
	}
	connection->ends = 2;
	socket->connection = connection;
	socket->end = 0;
	socket->peer_port = port;
	sockets[accepted].connection = connection;
	sockets[accepted].end = 1;
	sockets[accepted].port = port;
	sockets[accepted].address = LOOPBACK_ADDRESS;
	sockets[accepted].peer_port = socket->port;
	server->pending[server->pending_count++] = accepted;
	/* (the KOS socket it had is not needed) */
	if (socket->kos >= 0)
	{
		close(socket->kos);
		socket->kos = -1;
	}
	return 0;
}

int dc_kos_net_connect(int handle, unsigned long address, unsigned short port)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (!socket)
	{
	}
	else if (socket->connection)
	{
		result = fail(WSAEISCONN);
	}
	else if (outside_closed(address))
	{
		result = fail(WSAENETUNREACH);
	}
	else if (socket->stream && local_destination(address))
	{
		result = loopback_connect(socket, port);
	}
	else if (!socket->stream)
	{
		/* (a datagram socket's destination, for send: the game's client
		connects its unreliable endpoint to its host) */
		result = 0;
		if (!socket->port && socket_take_port(socket, 0, 0, 1) < 0)
		{
			result = -1;
		}
		/* (Dreamcast Live: a stand-in is the tunnel's, no KOS socket) */
		else if (!local_destination(address) && !LIVE())
		{
			struct sockaddr_in kos;

			kos_address(&kos, address, port);
			if (socket->kos < 0)
				result = fail(WSAENETUNREACH);
			else if (connect(socket->kos, (struct sockaddr *)&kos, sizeof(kos)) < 0)
				result = fail_errno();
		}
		if (result == 0)
		{
			socket->datagram_connected = 1;
			socket->peer_address = address;
			socket->peer_port = port;
		}
	}
#if defined(HALO_DC_ONE_PROGRAM)
	else if (LIVE())
	{
		/* (a stream to a stand-in: a TCP connection to the server, which joins it to that console's) */
		result = live_connect(socket, address, port);
	}
#endif
	else if (kos_socket_make(socket) < 0)
	{
	}
	else if (socket->kos < 0)
	{
		result = fail(WSAENETUNREACH);
	}
	else
	{
		struct sockaddr_in kos;

		kos_address(&kos, address, port);
		result = connect(socket->kos, (struct sockaddr *)&kos, sizeof(kos));
		if (result < 0)
			result = fail_errno();
		/* (blocking: until it is made or fails, the transport's way) */
		while (result < 0 && last_error == WSAEWOULDBLOCK && !socket->nonblocking)
		{
			struct pollfd poll_fd = { socket->kos, POLLOUT, 0 };

			mutex_unlock(&sockets_lock);
			DC_KOS_NET_POLL(); /* (task M3: a wait is a poll too) */
			thd_sleep(1);
			mutex_lock(&sockets_lock);
			if (poll(&poll_fd, 1, 0) > 0)
			{
				int error = 0;
				socklen_t length = sizeof(error);

				getsockopt(socket->kos, SOL_SOCKET, SO_ERROR, &error, &length);
				errno = error;
				result = error ? fail_errno() : 0;
			}
		}
		if (result == 0 && !socket->port)
		{
			/* (an IPv6 address's room: KOS's TCP and UDP getsockname and getpeername fail on a buffer of exactly
			sockaddr_in's size (they test <=, not <: "truncated", ENOBUFS)) */
			union { struct sockaddr_in in; struct sockaddr_in6 in6; } bound;
			socklen_t length = sizeof(bound);

			if (getsockname(socket->kos, (struct sockaddr *)&bound, &length) == 0)
				socket->port = bound.in.sin_port;
		}
	}
	mutex_unlock(&sockets_lock);
	return result;
}

int dc_kos_net_listen(int handle, int backlog)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (socket && (!socket->stream || !socket->port))
	{
		result = fail(WSAEINVAL);
	}
	else if (socket)
	{
		result = 0;
		if (socket->kos >= 0 && listen(socket->kos, backlog) < 0)
			result = fail_errno();
		if (result == 0)
			socket->listening = 1;
	}
	mutex_unlock(&sockets_lock);
	return result;
}

/* whether a listening socket has a connection to accept */
static int acceptable(struct dc_socket *socket)
{
	struct pollfd poll_fd;

	if (socket->pending_count)
		return 1;
	if (socket->kos < 0)
		return 0;
	poll_fd.fd = socket->kos;
	poll_fd.events = POLLIN;
	poll_fd.revents = 0;
	return poll(&poll_fd, 1, 0) > 0;
}

int dc_kos_net_accept(int handle, unsigned long *address, unsigned short *port)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	for (;;)
	{
#if defined(HALO_DC_ONE_PROGRAM)
		live_tick();
#endif
		socket = socket_get(handle);
		if (!socket)
			break;
		if (!socket->listening)
		{
			result = fail(WSAEINVAL);
			break;
		}
		if (socket->pending_count)
		{
			result = socket->pending[0];
			memmove(socket->pending, socket->pending + 1, --socket->pending_count * sizeof(socket->pending[0]));
			*address = LOOPBACK_ADDRESS;
#if defined(HALO_DC_ONE_PROGRAM)
			/* (a stream the relay offered: from the joiner's stand-in) */
			if (sockets[result].live_stream)
				*address = sockets[result].peer_address;
#endif
			*port = sockets[result].peer_port;
			break;
		}
		if (socket->kos >= 0)
		{
			struct sockaddr_in from;
			socklen_t length = sizeof(from);
			int kos = accept(socket->kos, (struct sockaddr *)&from, &length);

			if (kos >= 0)
			{
				result = socket_new(1, 0);
				if (result < 0)
				{
					close(kos);
					break;
				}
				fcntl(kos, F_SETFL, O_NONBLOCK);
				{
					int size = STREAM_BUFFER_SIZE;

					setsockopt(kos, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
					setsockopt(kos, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
				}
				sockets[result].kos = kos;
				sockets[result].port = socket->port;
				*address = from.sin_addr.s_addr;
				*port = from.sin_port;
				break;
			}
			if (errno != EAGAIN && errno != EWOULDBLOCK)
			{
				result = fail_errno();
				break;
			}
		}
		if (socket->nonblocking)
		{
			result = fail(WSAEWOULDBLOCK);
			break;
		}
		mutex_unlock(&sockets_lock);
		DC_KOS_NET_POLL(); /* (task M3: a wait is a poll too) */
		thd_sleep(1);
		mutex_lock(&sockets_lock);
	}
	mutex_unlock(&sockets_lock);
	return result;
}

/* ---------- a loopback connection's bytes */

static int ring_write(struct loopback_ring *ring, const unsigned char *data, int length)
{
	int written = 0;

	while (written < length && ring->count < LOOPBACK_STREAM_SIZE)
	{
		unsigned long at = (ring->read + ring->count) % LOOPBACK_STREAM_SIZE;
		/* (the room, as far as the ring's end) */
		unsigned long run = LOOPBACK_STREAM_SIZE - ring->count;

		if (run > LOOPBACK_STREAM_SIZE - at)
			run = LOOPBACK_STREAM_SIZE - at;
		if (run > (unsigned long)(length - written))
			run = (unsigned long)(length - written);
		memcpy(ring->data + at, data + written, run);
		ring->count += run;
		written += (int)run;
	}
	return written;
}

static int ring_read(struct loopback_ring *ring, unsigned char *data, int length)
{
	int read = 0;

	while (read < length && ring->count)
	{
		unsigned long run = LOOPBACK_STREAM_SIZE - ring->read;

		if (run > ring->count)
			run = ring->count;
		if (run > (unsigned long)(length - read))
			run = (unsigned long)(length - read);
		memcpy(data + read, ring->data + ring->read, run);
		ring->read = (ring->read + run) % LOOPBACK_STREAM_SIZE;
		ring->count -= run;
		read += (int)run;
	}
	return read;
}

/* ---------- sending */

/* a datagram into a socket of ours bound to the port (or every one, a
broadcast's) */
static void loopback_deliver(unsigned short port, unsigned long from_address, unsigned short from_port,
	const void *buffer, int length, int broadcast)
{
	int index;

	for (index = 0; index < MAXIMUM_SOCKETS; index++)
	{
		struct dc_socket *socket = &sockets[index];
		struct loopback_datagram *datagram;

		if (!socket->used || socket->stream || socket->port != port)
			continue;
		if (!socket->datagrams)
			socket->datagrams = malloc(LOOPBACK_DATAGRAMS * sizeof(*socket->datagrams));
		if (!socket->datagrams || socket->datagram_count == LOOPBACK_DATAGRAMS || length > LOOPBACK_DATAGRAM_SIZE)
		{
			NET_REFUSED("loopback datagrams");
			counters.dropped++;
		}
		else
		{
			datagram = &socket->datagrams[(socket->datagram_first + socket->datagram_count++) % LOOPBACK_DATAGRAMS];
			NET_PEAK("loopback datagrams", socket->datagram_count, LOOPBACK_DATAGRAMS);
			datagram->address = from_address;
			datagram->port = from_port;
			datagram->length = (unsigned short)length;
			memcpy(datagram->data, buffer, (size_t)length);
			counters.loopback_bytes += (unsigned long)length;
			counters.loopback_packets++;
		}
		if (!broadcast)
			break;
	}
}

int dc_kos_net_sendto(int handle, const void *buffer, int length, unsigned long address, unsigned short port)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (!socket)
	{
	}
	else if (socket->stream)
	{
		result = fail(WSAEOPNOTSUPP);
	}
	else if (length < 0 || length > LOOPBACK_DATAGRAM_SIZE)
	{
		result = fail(WSAEMSGSIZE);
	}
	else if (!socket->port && socket_take_port(socket, 0, 0, 1) < 0)
	{
	}
	else
	{
		int broadcast = address == 0xFFFFFFFFUL;

		result = length;
		if (local_destination(address) || broadcast)
		{
			/* (from this machine's address, as a broadcast's is) */
			loopback_deliver(port, !local_destination(address) && dc_kos_net_address() ? dc_kos_net_address() :
				LOOPBACK_ADDRESS, socket->port, buffer, length, broadcast);
		}
		if (outside_closed(address))
		{
			/* (dropped, as a datagram lost on the way is) */
		}
#if defined(HALO_DC_ONE_PROGRAM)
		else if (LIVE())
		{
			/* (to a stand-in, or a broadcast (a search): into the tunnel) */
			if (!local_destination(address))
				live_datagram_send(socket->port, address, port, buffer, length);
		}
#endif
		else if (!local_destination(address))
		{
			struct sockaddr_in kos;

			if (socket->kos < 0)
			{
				/* (a broadcast with no adapter has reached this machine's own) */
				if (!broadcast)
					result = fail(WSAENETUNREACH);
			}
			else
			{
				kos_address(&kos, address, port);
				/* (KOS's connected socket takes no destination) */
				if ((socket->datagram_connected ? send(socket->kos, buffer, (size_t)length, 0) :
					sendto(socket->kos, buffer, (size_t)length, 0, (struct sockaddr *)&kos, sizeof(kos))) < 0)
				{
					result = fail_errno();
				}
				else
				{
					counters.bytes_sent += (unsigned long)length;
					counters.packets_sent++;
				}
			}
		}
	}
	mutex_unlock(&sockets_lock);
	return result;
}

int dc_kos_net_send(int handle, const void *buffer, int length)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	for (;;)
	{
		socket = socket_get(handle);
		if (!socket)
			break;
		if (!socket->stream)
		{
			unsigned long address = socket->peer_address;
			unsigned short port = socket->peer_port;

			if (!socket->datagram_connected)
			{
				result = fail(WSAEDESTADDRREQ);
				break;
			}
			mutex_unlock(&sockets_lock);
			return dc_kos_net_sendto(handle, buffer, length, address, port);
		}
		if (socket->shut_write)
		{
			result = fail(WSAESHUTDOWN);
			break;
		}
#if defined(HALO_DC_ONE_PROGRAM)
		/* (a relayed stream not joined yet: nothing to send on; one the server refused) */
		if (socket->live_stream && live_stream_ready(socket) <= 0)
		{
			if (socket->live_stream < 0)
			{
				result = fail(WSAECONNREFUSED);
				break;
			}
		}
		else
#endif
		if (socket->connection)
		{
			struct loopback_ring *ring = &socket->connection->ways[1 - socket->end];

			if (ring->closed || socket->connection->ends < 2)
			{
				result = fail(WSAECONNRESET);
				break;
			}
			result = ring_write(ring, buffer, length);
			if (result > 0 || length == 0)
			{
				counters.loopback_bytes += (unsigned long)result;
				break;
			}
		}
		else if (socket->kos >= 0)
		{
			result = (int)send(socket->kos, buffer, (size_t)length, 0);
			if (result >= 0)
			{
				counters.bytes_sent += (unsigned long)result;
				counters.packets_sent++;
				break;
			}
			if (errno != EAGAIN && errno != EWOULDBLOCK)
			{
				result = fail_errno();
				break;
			}
		}
		else
		{
			result = fail(WSAENOTCONN);
			break;
		}
		if (socket->nonblocking)
		{
			result = fail(WSAEWOULDBLOCK);
			break;
		}
		mutex_unlock(&sockets_lock);
		DC_KOS_NET_POLL(); /* (task M3: a wait is a poll too) */
		thd_sleep(1);
		mutex_lock(&sockets_lock);
	}
	mutex_unlock(&sockets_lock);
	return result;
}

/* ---------- receiving */

int dc_kos_net_recvfrom(int handle, void *buffer, int length, unsigned long *address, unsigned short *port)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	for (;;)
	{
		socket = socket_get(handle);
		if (!socket)
			break;
		if (socket->stream)
		{
			result = fail(WSAEOPNOTSUPP);
			break;
		}
#if defined(HALO_DC_ONE_PROGRAM)
		/* (Dreamcast Live: the tunnel read first, its datagrams queued on the game's sockets) */
		live_tick();
		if (socket->live_count)
		{
			result = live_datagram_take(socket, buffer, length, address, port);
			break;
		}
#endif
		if (socket->datagram_count)
		{
			struct loopback_datagram *datagram = &socket->datagrams[socket->datagram_first];

			socket->datagram_first = (socket->datagram_first + 1) % LOOPBACK_DATAGRAMS;
			socket->datagram_count--;
			*address = datagram->address;
			*port = datagram->port;
			/* (one larger than the buffer: its start, and Winsock's error) */
			if (datagram->length > length)
			{
				memcpy(buffer, datagram->data, (size_t)length);
				result = fail(WSAEMSGSIZE);
				break;
			}
			memcpy(buffer, datagram->data, datagram->length);
			result = datagram->length;
			break;
		}
		if (socket->kos >= 0)
		{
			struct sockaddr_in from;
			socklen_t from_length = sizeof(from);

			result = (int)recvfrom(socket->kos, buffer, (size_t)length, 0, (struct sockaddr *)&from, &from_length);
			if (result >= 0)
			{
				if (socket->kos_queued > 0)
					socket->kos_queued--;
				*address = from.sin_addr.s_addr;
				*port = from.sin_port;
				counters.bytes_received += (unsigned long)result;
				counters.packets_received++;
				break;
			}
			if (errno != EAGAIN && errno != EWOULDBLOCK)
			{
				result = fail_errno();
				break;
			}
			/* (none held: what its input counted and KOS dropped is not) */
			socket->kos_queued = 0;
		}
		if (socket->nonblocking)
		{
			result = fail(WSAEWOULDBLOCK);
			break;
		}
		mutex_unlock(&sockets_lock);
		DC_KOS_NET_POLL(); /* (task M3: a wait is a poll too) */
		thd_sleep(1);
		mutex_lock(&sockets_lock);
	}
	mutex_unlock(&sockets_lock);
	return result;
}

int dc_kos_net_recv(int handle, void *buffer, int length)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	for (;;)
	{
		socket = socket_get(handle);
		if (!socket)
			break;
		if (!socket->stream)
		{
			unsigned long address;
			unsigned short port;

			mutex_unlock(&sockets_lock);
			return dc_kos_net_recvfrom(handle, buffer, length, &address, &port);
		}
#if defined(HALO_DC_ONE_PROGRAM)
		/* (a relayed stream not joined yet: nothing to read; one the server refused) */
		if (socket->live_stream && live_stream_ready(socket) <= 0)
		{
			if (socket->live_stream < 0)
			{
				result = fail(WSAECONNREFUSED);
				break;
			}
		}
		else
#endif
		if (socket->connection)
		{
			struct loopback_ring *ring = &socket->connection->ways[socket->end];

			result = ring_read(ring, buffer, length);
			if (result > 0 || ring->closed || length == 0)
			{
				counters.loopback_packets += result > 0;
				break;
			}
		}
		else if (socket->kos >= 0)
		{
			result = (int)recv(socket->kos, buffer, (size_t)length, 0);
			if (result >= 0)
			{
				counters.bytes_received += (unsigned long)result;
				counters.packets_received += result > 0;
				break;
			}
			if (errno != EAGAIN && errno != EWOULDBLOCK)
			{
				result = fail_errno();
				break;
			}
		}
		else
		{
			result = fail(WSAENOTCONN);
			break;
		}
		if (socket->nonblocking)
		{
			result = fail(WSAEWOULDBLOCK);
			break;
		}
		mutex_unlock(&sockets_lock);
		DC_KOS_NET_POLL(); /* (task M3: a wait is a poll too) */
		thd_sleep(1);
		mutex_lock(&sockets_lock);
	}
	mutex_unlock(&sockets_lock);
	return result;
}

int dc_kos_net_shutdown(int handle, int how)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (socket)
	{
		result = 0;
		/* (SD_SEND and SD_BOTH stop its sending: the other end reads the close) */
		if (how != 0)
		{
			socket->shut_write = 1;
			if (socket->connection)
				socket->connection->ways[1 - socket->end].closed = 1;
		}
		if (socket->kos >= 0 && shutdown(socket->kos, how) < 0 && errno != ENOTCONN)
			result = fail_errno();
	}
	mutex_unlock(&sockets_lock);
	return result;
}

/* ---------- options */

int dc_kos_net_set_nonblocking(int handle, int nonblocking)
{
	struct dc_socket *socket;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (socket)
		socket->nonblocking = nonblocking;
	mutex_unlock(&sockets_lock);
	return socket ? 0 : -1;
}

int dc_kos_net_set_nodelay(int handle)
{
	struct dc_socket *socket;
	int one = 1;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (socket && socket->stream && socket->kos >= 0)
		setsockopt(socket->kos, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
	mutex_unlock(&sockets_lock);
	return socket ? 0 : -1;
}

/* whether a socket has something to read (or a stream's close) */
static int readable(struct dc_socket *socket)
{
	struct pollfd poll_fd;

	if (socket->listening)
		return acceptable(socket);
#if defined(HALO_DC_ONE_PROGRAM)
	/* (a relayed stream: nothing until the server has joined it; a refusal reads as a close) */
	if (socket->live_stream && live_stream_ready(socket) <= 0)
		return socket->live_stream < 0;
	if (socket->live_count)
		return 1;
#endif
	if (socket->connection)
		return socket->connection->ways[socket->end].count || socket->connection->ways[socket->end].closed;
	if (socket->datagram_count)
		return 1;
	if (socket->kos < 0)
		return 0;
	poll_fd.fd = socket->kos;
	poll_fd.events = POLLIN;
	poll_fd.revents = 0;
	return poll(&poll_fd, 1, 0) > 0 && (poll_fd.revents & (POLLIN | POLLHUP | POLLERR));
}

static int writable(struct dc_socket *socket)
{
	struct pollfd poll_fd;

	if (socket->connection)
		return socket->connection->ways[1 - socket->end].count < LOOPBACK_STREAM_SIZE ||
			socket->connection->ways[1 - socket->end].closed;
#if defined(HALO_DC_ONE_PROGRAM)
	/* (a relayed stream is connected once the server has joined it: the game's connect waits on this) */
	if (socket->live_stream && live_stream_ready(socket) <= 0)
		return 0;
#endif
	if (!socket->stream || socket->kos < 0)
		return !socket->stream;
	poll_fd.fd = socket->kos;
	poll_fd.events = POLLOUT;
	poll_fd.revents = 0;
	return poll(&poll_fd, 1, 0) > 0 && (poll_fd.revents & (POLLOUT | POLLHUP | POLLERR));
}

/* a stream's connection refused or lost (KOS's) */
static int failed(struct dc_socket *socket)
{
	int error = 0;
	socklen_t length = sizeof(error);

#if defined(HALO_DC_ONE_PROGRAM)
	if (socket->live_stream && live_stream_ready(socket) < 0)
		return 1;
#endif
	if (!socket->stream || socket->kos < 0 || socket->listening)
		return 0;
	return getsockopt(socket->kos, SOL_SOCKET, SO_ERROR, &error, &length) == 0 && error != 0;
}

int dc_kos_net_bytes_available(int handle, unsigned long *count)
{
	struct dc_socket *socket;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	*count = 0;
	if (socket && socket->connection)
		*count = socket->connection->ways[socket->end].count;
#if defined(HALO_DC_ONE_PROGRAM)
	else if (socket && socket->live_count)
		*count = live_datagram_length(socket);
#endif
	else if (socket && socket->datagram_count)
		*count = socket->datagrams[socket->datagram_first].length;
	else if (socket && socket->kos >= 0 && readable(socket))
		*count = 1;
	mutex_unlock(&sockets_lock);
	return socket ? 0 : -1;
}

int dc_kos_net_sockname(int handle, unsigned long *address, unsigned short *port)
{
	struct dc_socket *socket;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (socket)
	{
		*address = socket->connection ? LOOPBACK_ADDRESS : socket->address;
#if defined(HALO_DC_ONE_PROGRAM)
		/* (a relayed stream's own end: this console's stand-in, as the other console sees it) */
		if (socket->live_stream)
			*address = live_own_address();
#endif
		*port = socket->port;
	}
	mutex_unlock(&sockets_lock);
	return socket ? 0 : -1;
}

int dc_kos_net_peername(int handle, unsigned long *address, unsigned short *port)
{
	struct dc_socket *socket;
	int result = -1;

	mutex_lock(&sockets_lock);
	socket = socket_get(handle);
	if (socket && socket->connection)
	{
		*address = LOOPBACK_ADDRESS;
		*port = socket->peer_port;
		result = 0;
	}
#if defined(HALO_DC_ONE_PROGRAM)
	/* (a relayed stream's other end: a stand-in, not the server it runs to) */
	else if (socket && socket->live_stream)
	{
		*address = socket->peer_address;
		*port = socket->peer_port;
		result = 0;
	}
#endif
	else if (socket && socket->datagram_connected)
	{
		*address = socket->peer_address;
		*port = socket->peer_port;
		result = 0;
	}
	else if (socket && socket->kos >= 0)
	{
		/* (an IPv6 address's room, as connect's getsockname: with sockaddr_in's size KOS's getpeername failed, every
		accepted stream's address read 0, and a host refused every joiner but its own loopback (2026-11-13, LAN M2:
		the console's first join, both ways)) */
		union { struct sockaddr_in in; struct sockaddr_in6 in6; } peer;
		socklen_t length = sizeof(peer);

		if (getpeername(socket->kos, (struct sockaddr *)&peer, &length) < 0)
		{
			result = fail_errno();
		}
		else
		{
			*address = peer.in.sin_addr.s_addr;
			*port = peer.in.sin_port;
			result = 0;
		}
	}
	else if (socket)
	{
		result = fail(WSAENOTCONN);
	}
	mutex_unlock(&sockets_lock);
	return result;
}

/* ---------- select */

static int select_list(int *list, int *count, int (*ready)(struct dc_socket *))
{
	int kept = 0;
	int index;

	if (!list || !count)
		return 0;
	for (index = 0; index < *count; index++)
	{
		struct dc_socket *socket = socket_get(list[index]);

		if (socket && ready(socket))
			list[kept++] = list[index];
	}
	return kept;
}

int dc_kos_net_select(int *read, int *read_count, int *write, int *write_count, int *error, int *error_count,
	long timeout_ms)
{
	uint64_t deadline = timer_ms_gettime64() + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);
	int read_kept[MAXIMUM_SOCKETS], write_kept[MAXIMUM_SOCKETS], error_kept[MAXIMUM_SOCKETS];
	int read_original = read_count ? *read_count : 0;
	int write_original = write_count ? *write_count : 0;
	int error_original = error_count ? *error_count : 0;
	int index;

	if (read_original > MAXIMUM_SOCKETS || write_original > MAXIMUM_SOCKETS || error_original > MAXIMUM_SOCKETS)
		return fail(WSAEINVAL);
	if (read)
		memcpy(read_kept, read, (size_t)read_original * sizeof(int));
	if (write)
		memcpy(write_kept, write, (size_t)write_original * sizeof(int));
	if (error)
		memcpy(error_kept, error, (size_t)error_original * sizeof(int));
	mutex_lock(&sockets_lock);
	for (;;)
	{
		int read_ready, write_ready, error_ready;

#if defined(HALO_DC_ONE_PROGRAM)
		live_tick();
#endif
		for (index = 0; index < read_original; index++)
		{
			if (!socket_get(read_kept[index]))
			{
				mutex_unlock(&sockets_lock);
				return -1;
			}
		}
		if (read)
			memcpy(read, read_kept, (size_t)read_original * sizeof(int));
		if (write)
			memcpy(write, write_kept, (size_t)write_original * sizeof(int));
		if (error)
			memcpy(error, error_kept, (size_t)error_original * sizeof(int));
		if (read_count)
			*read_count = read_original;
		if (write_count)
			*write_count = write_original;
		if (error_count)
			*error_count = error_original;
		read_ready = select_list(read, read_count, readable);
		write_ready = select_list(write, write_count, writable);
		error_ready = select_list(error, error_count, failed);
		if (read_count)
			*read_count = read_ready;
		if (write_count)
			*write_count = write_ready;
		if (error_count)
			*error_count = error_ready;
		if (read_ready + write_ready + error_ready || (timeout_ms >= 0 && timer_ms_gettime64() >= deadline))
		{
			mutex_unlock(&sockets_lock);
			return read_ready + write_ready + error_ready;
		}
		mutex_unlock(&sockets_lock);
		DC_KOS_NET_POLL(); /* (task M3: a wait is a poll too) */
		thd_sleep(1);
		mutex_lock(&sockets_lock);
	}
}

#if defined(HALO_DC_ONE_PROGRAM)
/* ---------- Dreamcast Live: the tunnel to the lobby and relay server (phase R2)

an internal note, sections 2-6; the server is dreamcast/tools/relay/halo_relay.py, whose docstring has the
wire form. In Dreamcast Live:

- **One UDP socket to the server**, the tunnel, opened at the mode's first socket call (or status line) once the
  adapter has an address. HELLO (resent each second, five times, then every 5 s) gets a WELCOME: this console's member
  number, its cookie and its stand-in address, 100.64.0.0 plus the number. A KEEPALIVE every 5 s, which the server
  echoes, carries a 16-bit time: the screen's round trip. It also carries the hosting flag (a stream listening on
  5150), sent at once when it changes: the server lists a host's game only while it is up. BYE when the mode ends.
- **Datagrams.** The game's datagram sockets are this side's alone (no KOS socket on 5150 or 5151): a datagram to a
  stand-in, or a broadcast (the games list's search), goes into the tunnel behind its 8-byte header, and what the
  tunnel brings is queued on the game's socket on its port (at most LIVE_DATAGRAMS, a malloc each, as KOS's are),
  from the sender's stand-in. The tunnel's work (its reads, HELLO, keepalives, the streams' steps) runs on the game's
  thread only, where the game already reads (select, recvfrom, accept, the status line), into one packet buffer
  taken from the heap while the tunnel is open: no thread of its own, and nothing on another thread's stack.
- **Streams.** A stream to a stand-in is a KOS TCP connection to the server with a 16-byte preamble ("connect to
  member N's 5150"); the game's connect sees it connected once the server has answered 0 (joined). A host's listening
  stream has no KOS socket: the server OFFERs each joiner's stream over the tunnel (resent each second), and the host
  makes its own TCP connection to the server ("accept offer T"), queued on the listener once joined, from the joiner's
  stand-in at 5151. Both consoles only connect out.
- **No LAN.** Any other address is closed (outside_closed): LAN and online players are not mixed (the user). */

enum
{
	LIVE_MAGIC = 0xD7,
	LIVE_PROTOCOL = 1,
	LIVE_HEADER = 8,
	LIVE_DEFAULT_PORT = 5155,
	/* (the server's limit: halo_relay.py's MAX_DATAGRAM, the header included) */
	LIVE_PACKET_MAXIMUM = 1264,
	/* the tunnel's datagrams held for one of the game's sockets (KOS's bound, MAXIMUM_QUEUED_DATAGRAMS) */
	LIVE_DATAGRAMS = MAXIMUM_QUEUED_DATAGRAMS,
	/* the datagrams the tunnel's KOS socket holds unread, past which its input drops them (a host of 3 clients takes
	about 90 a second, read every frame) */
	LIVE_TUNNEL_QUEUED = 64,
	/* what one read of the tunnel takes at most */
	LIVE_READS = 48,
	/* streams the server offered, being made */
	LIVE_OFFERS = 4,
	/* (LUI) the hosts whose answers to this console's search are timed: the games list's 9 */
	LIVE_PINGS = 9,
	/* an answer later than this after the search is not timed (the game searches every 2 s) */
	LIVE_PING_WINDOW = 1500,
	LIVE_BROADCAST = 0xFFFF,
	LIVE_GAME_PORT = 5150,
};

/* the tunnel's packet types, stream kinds and refusals (halo_relay.py's T_, S_ and R_) */
enum { LIVE_HELLO = 1, LIVE_WELCOME, LIVE_REFUSE, LIVE_KEEPALIVE, LIVE_DATA, LIVE_BYE, LIVE_OFFER, LIVE_NOTICE };
enum { LIVE_CONNECT = 1, LIVE_ACCEPT = 2 };
enum { LIVE_REFUSED_VERSION = 1, LIVE_REFUSED_FULL, LIVE_REFUSED_BUSY };

/* the tunnel's state */
enum
{
	LIVE_OFF,
	/* network.live_server is empty or not an address */
	LIVE_NO_SERVER,
	/* HELLO sent, no answer yet; after five, no answer */
	LIVE_ASKING,
	LIVE_NO_ANSWER,
	LIVE_CONNECTED,
	LIVE_REFUSED,
};

/* a relayed stream's state (dc_socket's live_stream, and an offer's) */
enum
{
	LIVE_STREAM_FAILED = -1,
	LIVE_STREAM_CONNECTING = 1,
	/* the preamble sent, the server's byte awaited */
	LIVE_STREAM_ASKED,
	LIVE_STREAM_JOINED,
};

struct live_datagram
{
	struct live_datagram *next;
	unsigned long address;
	unsigned short port;
	unsigned short length;
	unsigned char data[];
};

struct live_offer
{
	unsigned long token;
	unsigned short joiner;
	unsigned char source_port;
	int kos;
	int state;
	unsigned long long since;
};

static struct
{
	int state;
	/* the tunnel's KOS socket, while open, and its one packet buffer (LIVE_PACKET_MAXIMUM, from the heap while
	open: read into and sent from under sockets_lock, never on a thread's stack, whatever thread calls the shim) */
	int open;
	int kos;
	unsigned char *packet;
	/* the server's (network byte order), and the tunnel's own port */
	unsigned long server_address;
	unsigned short server_port;
	unsigned short port;
	unsigned long nonce;
	/* the server's WELCOME: the member number, its cookie, its stand-in (network byte order) */
	unsigned short member;
	unsigned long cookie;
	unsigned long address;
	unsigned long keepalive_ms;
	int hellos;
	int refusal;
	unsigned long long next_hello, heard, next_keepalive;
	int hosting_sent;
	unsigned long round_trip;
	int have_round_trip;
	/* the server's last NOTICE: open games of a newer build */
	unsigned long notice_count, notice_build;
	unsigned long long notice_at;
	/* (LUI) the online counts the keepalive's echo carries (players and consoles online, games of this build), and
	this console's local players, which the keepalive tells the server */
	unsigned short online_players, online_consoles, online_games;
	int have_counts;
	/* (UPN) the keepalive's echo says the operator's latest release is newer than this build */
	int update_available;
	unsigned char local_players;
	/* (LUI) each host's ping: the time from this console's last search (a broadcast to the hosts' 5150) to the
	first datagram from that host's 5150 after it, the host's answer */
	unsigned long long search_at;
	struct { unsigned short member; unsigned short ms; int answered; } pings[LIVE_PINGS];
	volatile int kos_queued;
	struct live_offer offers[LIVE_OFFERS];
	/* counted for the log: datagrams through the tunnel each way, and those that went nowhere */
	unsigned long datagrams_out, datagrams_in, dropped;
} live;

extern kthread_t *halo_dc_game_thread; /* dc_main.c */

static void put16(unsigned char *at, unsigned long value)
{
	at[0] = (unsigned char)value;
	at[1] = (unsigned char)(value >> 8);
}

static void put32(unsigned char *at, unsigned long value)
{
	put16(at, value & 0xFFFF);
	put16(at + 2, value >> 16);
}

static unsigned long get16(const unsigned char *at)
{
	return (unsigned long)at[0] | ((unsigned long)at[1] << 8);
}

static unsigned long get32(const unsigned char *at)
{
	return get16(at) | (get16(at + 2) << 16);
}

static unsigned long live_own_address(void)
{
	return LIVE() && live.state == LIVE_CONNECTED ? live.address : 0;
}

/* (KOS's input, in the adapter's receive worker) a datagram for the tunnel's port past its bound: 1 (dropped) */
static int live_input_full(unsigned short port)
{
	if (!live.open || port != live.port)
		return 0;
	if (live.kos_queued >= LIVE_TUNNEL_QUEUED)
	{
		NET_REFUSED("Live tunnel datagrams");
		return 1;
	}
	live.kos_queued++;
	NET_PEAK("Live tunnel datagrams", live.kos_queued, LIVE_TUNNEL_QUEUED);
	return 0;
}

/* a stand-in's member number (100.64.0.0/10, 1 to 0xFFFE), or 0 */
static int live_member_of(unsigned long address)
{
	unsigned long host = ntohl(address), member = host - 0x64400000UL;

	if ((host & 0xFFC00000UL) != 0x64400000UL || member == 0 || member >= LIVE_BROADCAST)
		return 0;
	return (int)member;
}

static unsigned long live_stand_in(unsigned long member)
{
	return htonl(0x64400000UL + member);
}

/* a game port's bit in the header (0 5150, 1 5151), or -1 */
static int live_port_bit(unsigned short port)
{
	unsigned short host = ntohs(port);

	return host == LIVE_GAME_PORT ? 0 : host == LIVE_GAME_PORT + 1 ? 1 : -1;
}

static void live_send(int type, int ports, unsigned long peer, const unsigned char *body, int length)
{
	unsigned char packet[LIVE_HEADER + 20];
	struct sockaddr_in server;

	packet[0] = LIVE_MAGIC;
	packet[1] = (unsigned char)(type << 4 | ports);
	put16(packet + 2, peer);
	put32(packet + 4, live.cookie);
	if (length)
		memcpy(packet + LIVE_HEADER, body, (size_t)length);
	kos_address(&server, live.server_address, live.server_port);
	sendto(live.kos, packet, (size_t)(LIVE_HEADER + length), 0, (struct sockaddr *)&server, sizeof(server));
}

static void live_hello(unsigned long long now)
{
	unsigned char body[20];

	put32(body, LIVE_PROTOCOL);
	put32(body + 4, HALO_PORT_NETWORK_VERSION);
	put32(body + 8, HALO_DC_LIVE_BUILD);
	put32(body + 12, dc_kos_net_maps_hash());
	put32(body + 16, live.nonce);
	live_send(LIVE_HELLO, 0, 0, body, sizeof(body));
	live.hellos++;
	live.next_hello = now + (live.hellos < 5 ? 1000 : 5000);
	if (live.hellos == 5 && live.state == LIVE_ASKING)
	{
		live.state = LIVE_NO_ANSWER;
		dbglog(DBG_INFO, "dreamcast live: no answer from the server (5 hellos)\n");
	}
}

static void live_keepalive(unsigned long long now, int hosting)
{
	unsigned char body[6];

	body[0] = (unsigned char)(hosting ? 1 : 0);
	body[1] = 0;
	/* (the time, which the server's echo brings back: the round trip) */
	put16(body + 2, (unsigned long)now & 0xFFFF);
	/* (LUI: this console's local players, for the server's count of players online; a server of R2 reads four bytes) */
	body[4] = live.local_players ? live.local_players : 1;
	body[5] = 0;
	live_send(LIVE_KEEPALIVE, 0, 0, body, sizeof(body));
	live.hosting_sent = hosting;
	live.next_keepalive = now + live.keepalive_ms;
}

/* the tunnel opened: the server's address read, the socket bound to a port of its own (49152 up, from the nonce: a
console started again does not reuse its last NAT mapping) */
static void live_open(unsigned long long now)
{
	const char *config_string(const char *name);
	const char *text = config_string("network.live_server");
	char host[32];
	const char *colon = text ? strchr(text, ':') : NULL;
	size_t length = text ? (colon ? (size_t)(colon - text) : strlen(text)) : 0;
	struct in_addr server;
	struct sockaddr_in bound;
	unsigned long port = colon ? strtoul(colon + 1, NULL, 10) : LIVE_DEFAULT_PORT;

	live.state = LIVE_NO_SERVER;
	if (!length || length >= sizeof(host) || !port || port > 65535)
	{
		dbglog(DBG_INFO, "dreamcast live: no server address (network.live_server \"%s\")\n", text ? text : "");
		return;
	}
	memcpy(host, text, length);
	host[length] = 0;
	if (inet_pton(AF_INET, host, &server) != 1)
	{
		dbglog(DBG_INFO, "dreamcast live: network.live_server \"%s\" is not a numeric address\n", text);
		return;
	}
	live.server_address = server.s_addr;
	live.server_port = htons((unsigned short)port);
	live.nonce = (unsigned long)timer_us_gettime64() ^ ((unsigned long)dc_kos_net_address() * 2654435761UL);
	live.nonce |= 1;
	live.port = htons((unsigned short)(49152 + (live.nonce >> 8) % 16384));
	live.packet = malloc(LIVE_PACKET_MAXIMUM);
	live.kos = live.packet ? socket(PF_INET, SOCK_DGRAM, IPPROTO_UDP) : -1;
	if (live.kos < 0)
	{
		dbglog(DBG_ERROR, "dreamcast live: no socket (errno %d)\n", errno);
		free(live.packet);
		live.packet = NULL;
		return;
	}
	live.open = 1;
	fcntl(live.kos, F_SETFL, O_NONBLOCK);
	kos_address(&bound, 0, live.port);
	bind(live.kos, (struct sockaddr *)&bound, sizeof(bound));
	live.state = LIVE_ASKING;
	live.hellos = 0;
	live.kos_queued = 0;
	live.hosting_sent = -1;
	live.have_round_trip = 0;
	dbglog(DBG_INFO, "dreamcast live: asking the server %s:%lu (network version %d, build %d, maps %08lx)\n", host,
		port, HALO_PORT_NETWORK_VERSION, HALO_DC_LIVE_BUILD, dc_kos_net_maps_hash());
	live_hello(now);
}

/* ---------- the tunnel's streams */

static void live_preamble(unsigned char *preamble, int kind, unsigned long peer, unsigned long token,
	int source_port, int destination_port)
{
	preamble[0] = LIVE_MAGIC;
	preamble[1] = (unsigned char)kind;
	put16(preamble + 2, peer);
	put32(preamble + 4, live.cookie);
	put32(preamble + 8, token);
	preamble[12] = (unsigned char)source_port;
	preamble[13] = (unsigned char)destination_port;
	put16(preamble + 14, 0);
}

/* a KOS TCP connection to the server, being made (the game's buffers, as any stream's): its socket, or -1 */
static int live_stream_open(void)
{
	struct sockaddr_in server;
	int kos = socket(PF_INET, SOCK_STREAM, IPPROTO_TCP);
	int size = STREAM_BUFFER_SIZE, one = 1;

	if (kos < 0)
		return -1;
	fcntl(kos, F_SETFL, O_NONBLOCK);
	setsockopt(kos, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size));
	setsockopt(kos, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size));
	setsockopt(kos, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
	kos_address(&server, live.server_address, live.server_port);
	if (connect(kos, (struct sockaddr *)&server, sizeof(server)) < 0 && errno != EINPROGRESS && errno != EAGAIN)
	{
		close(kos);
		return -1;
	}
	return kos;
}

/* a relayed stream's next step: connected, the preamble sent, the server's byte read (0: joined). The state after
it. 15 s at most (the server gives a host 10 to take a stream) */
static int live_stream_step(int kos, int state, const unsigned char *preamble, unsigned long long since)
{
	struct pollfd poll_fd = { kos, POLLOUT, 0 };
	unsigned char answer;
	int got;

	if (state == LIVE_STREAM_CONNECTING && poll(&poll_fd, 1, 0) > 0)
	{
		int error = 0;
		socklen_t length = sizeof(error);

		getsockopt(kos, SOL_SOCKET, SO_ERROR, &error, &length);
		if (error || send(kos, preamble, 16, 0) != 16)
			return LIVE_STREAM_FAILED;
		state = LIVE_STREAM_ASKED;
	}
	if (state == LIVE_STREAM_ASKED)
	{
		/* (one byte only: the other console's bytes may follow it at once) */
		got = (int)recv(kos, &answer, 1, 0);
		if (got == 1)
			return answer == 0 ? LIVE_STREAM_JOINED : LIVE_STREAM_FAILED;
		if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK))
			return LIVE_STREAM_FAILED;
	}
	if (timer_ms_gettime64() - since > 15000)
		return LIVE_STREAM_FAILED;
	return state;
}

/* (the joiner's side) the game's stream to a stand-in, through the server: made in the background, connected
(writable) once joined */
static int live_connect(struct dc_socket *socket, unsigned long address, unsigned short port)
{
	if (live.state != LIVE_CONNECTED || !live_member_of(address) || live_port_bit(port) != 0)
		return fail(WSAENETUNREACH);
	if (socket->live_stream)
		return fail(socket->live_stream == LIVE_STREAM_JOINED ? WSAEISCONN : WSAEALREADY);
	socket->kos = live_stream_open();
	if (socket->kos < 0)
		return fail(WSAENOBUFS);
	socket->live_stream = LIVE_STREAM_CONNECTING;
	socket->live_since = timer_ms_gettime64();
	socket->peer_address = address;
	socket->peer_port = port;
	/* (this console's end, as the host sees it: its stand-in at 5151) */
	socket->address = live.address;
	if (!socket->port)
		socket->port = htons(LIVE_GAME_PORT + 1);
	dbglog(DBG_INFO, "dreamcast live: a stream to member %d through the server\n", live_member_of(address));
	/* (blocking: until the server has joined it or refused) */
	while (!socket->nonblocking && live_stream_ready(socket) == 0)
	{
		mutex_unlock(&sockets_lock);
		DC_KOS_NET_POLL(); /* (task M3: a wait is a poll too) */
		thd_sleep(1);
		mutex_lock(&sockets_lock);
	}
	if (socket->nonblocking)
		return fail(WSAEWOULDBLOCK);
	return socket->live_stream == LIVE_STREAM_JOINED ? 0 : fail(WSAECONNREFUSED);
}

/* a relayed stream's state, taken a step: 1 joined, 0 being made, -1 failed (or not a relayed stream: 1) */
static int live_stream_ready(struct dc_socket *socket)
{
	/* (stepped on the game's thread alone, as the tunnel is: live_tick) */
	if ((socket->live_stream == LIVE_STREAM_CONNECTING || socket->live_stream == LIVE_STREAM_ASKED) &&
		thd_current == halo_dc_game_thread)
	{
		unsigned char preamble[16];
		int state;

		live_preamble(preamble, LIVE_CONNECT, (unsigned long)live_member_of(socket->peer_address), 0, 1, 0);
		state = live_stream_step(socket->kos, socket->live_stream, preamble, socket->live_since);
		if (state != socket->live_stream)
		{
			if (state == LIVE_STREAM_JOINED)
				dbglog(DBG_INFO, "dreamcast live: the stream to member %d joined\n",
					live_member_of(socket->peer_address));
			else if (state == LIVE_STREAM_FAILED)
				dbglog(DBG_INFO, "dreamcast live: the stream to member %d refused\n",
					live_member_of(socket->peer_address));
		}
		socket->live_stream = state;
	}
	return socket->live_stream == LIVE_STREAM_FAILED ? -1 : socket->live_stream == LIVE_STREAM_JOINED ||
		!socket->live_stream ? 1 : 0;
}

/* (the host's side) an OFFER from the server: a joiner's stream to this console's 5150, taken when the game listens
there (resent each second by the server until taken: once a token) */
static void live_offer_take(unsigned long token, unsigned long joiner, int source_port, int destination_port)
{
	struct live_offer *free_offer = NULL;
	int index;

	if (destination_port != 0 || source_port > 1 || !listener(htons(LIVE_GAME_PORT)))
		return;
	for (index = 0; index < LIVE_OFFERS; index++)
	{
		if (live.offers[index].state && live.offers[index].token == token)
			return;
		if (!live.offers[index].state && !free_offer)
			free_offer = &live.offers[index];
	}
	if (!free_offer)
		return;
	free_offer->kos = live_stream_open();
	if (free_offer->kos < 0)
		return;
	free_offer->token = token;
	free_offer->joiner = (unsigned short)joiner;
	free_offer->source_port = (unsigned char)source_port;
	free_offer->state = LIVE_STREAM_CONNECTING;
	free_offer->since = timer_ms_gettime64();
	dbglog(DBG_INFO, "dreamcast live: member %lu's stream offered: taking it\n", joiner);
}

/* the offers taken a step; a joined one queued on the game's listener, from the joiner's stand-in */
static void live_offers_step(void)
{
	int index;

	for (index = 0; index < LIVE_OFFERS; index++)
	{
		struct live_offer *offer = &live.offers[index];
		struct dc_socket *server;
		unsigned char preamble[16];
		int accepted;

		if (!offer->state)
			continue;
		live_preamble(preamble, LIVE_ACCEPT, 0, offer->token, offer->source_port, 0);
		offer->state = live_stream_step(offer->kos, offer->state, preamble, offer->since);
		if (offer->state != LIVE_STREAM_JOINED && offer->state != LIVE_STREAM_FAILED)
			continue;
		server = listener(htons(LIVE_GAME_PORT));
		accepted = offer->state == LIVE_STREAM_JOINED && server &&
			server->pending_count < (int)(sizeof(server->pending) / sizeof(server->pending[0])) ? socket_new(1, 0) : -1;
		if (accepted < 0)
		{
			dbglog(DBG_INFO, "dreamcast live: member %u's stream %s\n", offer->joiner,
				offer->state == LIVE_STREAM_FAILED ? "failed" : "not taken (the game stopped listening)");
			close(offer->kos);
		}
		else
		{
			struct dc_socket *socket = &sockets[accepted];

			socket->kos = offer->kos;
			socket->port = htons(LIVE_GAME_PORT);
			socket->address = live.address;
			socket->live_stream = LIVE_STREAM_JOINED;
			socket->peer_address = live_stand_in(offer->joiner);
			socket->peer_port = htons((unsigned short)(LIVE_GAME_PORT + offer->source_port));
			server->pending[server->pending_count++] = accepted;
			dbglog(DBG_INFO, "dreamcast live: member %u's stream joined\n", offer->joiner);
		}
		offer->state = 0;
		offer->kos = -1;
	}
}

/* ---------- the tunnel's datagrams */

static void live_datagram_send(unsigned short source_port, unsigned long address, unsigned short port,
	const void *buffer, int length)
{
	unsigned char *packet = live.packet;
	int source = live_port_bit(source_port), destination = live_port_bit(port);
	unsigned long peer = address == 0xFFFFFFFFUL ? LIVE_BROADCAST : (unsigned long)live_member_of(address);
	struct sockaddr_in server;

	/* (not welcomed, not a game port, not a stand-in (a broadcast's only to 5150, the hosts'), too large: lost on
	the way, as any datagram may be) */
	if (live.state != LIVE_CONNECTED || !packet || source < 0 || destination < 0 || !peer ||
		(peer == LIVE_BROADCAST && destination != 0) || LIVE_HEADER + length > LIVE_PACKET_MAXIMUM)
	{
		live.dropped++;
		return;
	}
	packet[0] = LIVE_MAGIC;
	packet[1] = (unsigned char)(LIVE_DATA << 4 | source << 2 | destination);
	put16(packet + 2, peer);
	put32(packet + 4, live.cookie);
	memcpy(packet + LIVE_HEADER, buffer, (size_t)length);
	kos_address(&server, live.server_address, live.server_port);
	if (sendto(live.kos, packet, (size_t)(LIVE_HEADER + length), 0, (struct sockaddr *)&server, sizeof(server)) < 0)
	{
		live.dropped++;
		return;
	}
	live.datagrams_out++;
	/* (LUI: a search: the hosts' answers to it are timed from now) */
	if (peer == LIVE_BROADCAST)
	{
		int index;

		live.search_at = timer_ms_gettime64();
		for (index = 0; index < LIVE_PINGS; index++)
			live.pings[index].answered = 0;
	}
	/* (the first few each way said, with the time: the log's account of a join) */
	if (live.datagrams_out <= 6)
		dbglog(DBG_INFO, "dreamcast live: datagram %lu out at %lu ms: %d bytes to member %lu, %d -> %d\n",
			live.datagrams_out, (unsigned long)timer_ms_gettime64(), length, peer, LIVE_GAME_PORT + source,
			LIVE_GAME_PORT + destination);
	counters.bytes_sent += (unsigned long)length;
	counters.packets_sent++;
}

/* a datagram from the tunnel, for the game's socket on its port: queued, from the sender's stand-in */
static void live_datagram_deliver(unsigned long member, int source, int destination, const unsigned char *data,
	int length)
{
	unsigned short port = htons((unsigned short)(LIVE_GAME_PORT + destination));
	struct live_datagram *datagram;
	int index;

	for (index = 0; index < MAXIMUM_SOCKETS; index++)
	{
		struct dc_socket *socket = &sockets[index];

		if (!socket->used || socket->stream || socket->port != port)
			continue;
		if (socket->live_count >= LIVE_DATAGRAMS ||
			!(datagram = malloc(sizeof(*datagram) + (size_t)length)))
		{
			NET_REFUSED("Live socket datagrams");
			break;
		}
		datagram->next = NULL;
		datagram->address = live_stand_in(member);
		datagram->port = htons((unsigned short)(LIVE_GAME_PORT + source));
		datagram->length = (unsigned short)length;
		memcpy(datagram->data, data, (size_t)length);
		if (socket->live_last)
			socket->live_last->next = datagram;
		else
			socket->live_first = datagram;
		socket->live_last = datagram;
		socket->live_count++;
		NET_PEAK("Live socket datagrams", socket->live_count, LIVE_DATAGRAMS);
		live.datagrams_in++;
		if (live.datagrams_in <= 6)
			dbglog(DBG_INFO, "dreamcast live: datagram %lu in at %lu ms: %d bytes from member %lu, %d -> %d\n",
				live.datagrams_in, (unsigned long)timer_ms_gettime64(), length, member, LIVE_GAME_PORT + source,
				LIVE_GAME_PORT + destination);
		counters.bytes_received += (unsigned long)length;
		counters.packets_received++;
		return;
	}
	live.dropped++;
	counters.dropped++;
}

static int live_datagram_take(struct dc_socket *socket, void *buffer, int length, unsigned long *address,
	unsigned short *port)
{
	struct live_datagram *datagram = socket->live_first;
	int result;

	socket->live_first = datagram->next;
	if (!socket->live_first)
		socket->live_last = NULL;
	socket->live_count--;
	*address = datagram->address;
	*port = datagram->port;
	/* (one larger than the buffer: its start, and Winsock's error) */
	if (datagram->length > length)
	{
		memcpy(buffer, datagram->data, (size_t)length);
		result = fail(WSAEMSGSIZE);
	}
	else
	{
		memcpy(buffer, datagram->data, datagram->length);
		result = datagram->length;
	}
	free(datagram);
	return result;
}

static unsigned long live_datagram_length(struct dc_socket *socket)
{
	return socket->live_first ? socket->live_first->length : 0;
}

static void live_datagrams_free(struct dc_socket *socket)
{
	while (socket->live_first)
	{
		struct live_datagram *next = socket->live_first->next;

		free(socket->live_first);
		socket->live_first = next;
	}
	socket->live_last = NULL;
	socket->live_count = 0;
}

/* ---------- the hosts' pings (LUI) */

/* a host's answer to the last search, MS after it: its ping, the first answer only (the slot of its member, else the
oldest's) */
static void live_ping_note(unsigned short member, unsigned long ms)
{
	int index, slot = -1;

	for (index = 0; index < LIVE_PINGS; index++)
	{
		if (live.pings[index].member == member)
		{
			if (live.pings[index].answered)
				return;
			slot = index;
			break;
		}
		if (slot < 0 && !live.pings[index].member)
			slot = index;
	}
	if (slot < 0)
	{
		/* (more hosts than the list holds: the slot of one that did not answer this search) */
		for (index = 0; index < LIVE_PINGS && slot < 0; index++)
		{
			if (!live.pings[index].answered)
				slot = index;
		}
		if (slot < 0)
			return;
	}
	live.pings[slot].member = member;
	live.pings[slot].ms = (unsigned short)(ms > 9999 ? 9999 : ms);
	live.pings[slot].answered = 1;
}

/* ---------- the tunnel read */

static void live_packet(const unsigned char *packet, int length, unsigned long long now)
{
	const unsigned char *body = packet + LIVE_HEADER;
	int size = length - LIVE_HEADER, type;

	if (length < LIVE_HEADER || packet[0] != LIVE_MAGIC)
		return;
	type = packet[1] >> 4;
	if (type == LIVE_WELCOME)
	{
		unsigned long address;

		if (size < 16 || get32(body + 12) != live.nonce || live.state == LIVE_REFUSED)
			return;
		address = live_stand_in(get32(body + 8) - 0x64400000UL);
		if (live.state != LIVE_CONNECTED || address != live.address)
		{
			dbglog(DBG_INFO, "dreamcast live: connected: member %lu, %lu.%lu.%lu.%lu\n", get16(body),
				address & 0xFF, (address >> 8) & 0xFF, (address >> 16) & 0xFF, address >> 24);
		}
		live.member = (unsigned short)get16(body);
		live.keepalive_ms = get16(body + 2) ? 1000UL * get16(body + 2) / 3 : 5000;
		if (live.keepalive_ms > 5000)
			live.keepalive_ms = 5000;
		live.cookie = get32(body + 4);
		live.address = address;
		live.state = LIVE_CONNECTED;
		live.heard = now;
		/* (a keepalive at once: the round trip on the screen) */
		live.next_keepalive = now;
		return;
	}
	if (type == LIVE_REFUSE)
	{
		if (size < 8 || get32(body + 4) != live.nonce)
			return;
		live.refusal = body[0];
		live.state = LIVE_REFUSED;
		dbglog(DBG_INFO, "dreamcast live: the server refused this console (reason %d)\n", live.refusal);
		return;
	}
	if (live.state != LIVE_CONNECTED || get32(packet + 4) != live.cookie)
	{
		live.dropped++;
		return;
	}
	live.heard = now;
	switch (type)
	{
	case LIVE_KEEPALIVE:
		if (size >= 4)
		{
			live.round_trip = ((unsigned long)now - get16(body + 2)) & 0xFFFF;
			live.have_round_trip = 1;
		}
		/* (LUI: a server that counts adds players online, consoles online and games of this build) */
		if (size >= 10)
		{
			live.online_players = (unsigned short)get16(body + 4);
			live.online_consoles = (unsigned short)get16(body + 6);
			live.online_games = (unsigned short)get16(body + 8);
			live.have_counts = 1;
		}
		/* (UPN: a server with a latest release set ends the echo with flags and a zero byte; flag 1: this build is
		older than it. A server that does not say leaves 0) */
		live.update_available = size >= 12 ? (body[10] & 1) : 0;
		break;
	case LIVE_DATA:
		/* (LUI: a host's first datagram from its 5150 to this console's 5151 after a search is its answer: timed) */
		if (live.search_at && ((packet[1] >> 2) & 3) == 0 && (packet[1] & 3) == 1 &&
			now - live.search_at <= LIVE_PING_WINDOW)
		{
			live_ping_note((unsigned short)get16(packet + 2), (unsigned long)(now - live.search_at));
		}
		live_datagram_deliver(get16(packet + 2), (packet[1] >> 2) & 3, packet[1] & 3, body, size);
		break;
	case LIVE_OFFER:
		if (size >= 8)
			live_offer_take(get32(body), get16(body + 4), body[6], body[7]);
		break;
	case LIVE_NOTICE:
		if (size >= 8 && body[0] == 1)
		{
			if (!live.notice_at)
				dbglog(DBG_INFO, "dreamcast live: %lu open games of a newer build (%lu)\n", get16(body + 2),
					get32(body + 4));
			live.notice_count = get16(body + 2);
			live.notice_build = get32(body + 4);
			live.notice_at = now;
		}
		break;
	}
}

/* the tunnel's work, where the game's network already runs (sockets_lock held): opened once the adapter has an
address, read (on the game's thread), HELLO resent, the keepalive and hosting flag sent, the offers taken a step */
static void live_tick(void)
{
	unsigned long long now;
	int hosting;

	/* (the game's thread alone: other threads reach the shim too, the game's asynchronous connect among them, on a
	16 KB stack (bungie_net's create_thread), and the tunnel's sends run all of KOS's UDP, IP and the adapter's
	transmit on the caller's stack. Run there, it overflowed that stack into the heap below it: a map file's handle
	and a thread queue of KOS's were found written over, about one game in three (Flycast, 2026-11-15)) */
	if (!LIVE() || !adapter_up || !dc_kos_net_address() || thd_current != halo_dc_game_thread)
		return;
	now = timer_ms_gettime64();
	if (live.state == LIVE_OFF)
		live_open(now);
	if (!live.open)
		return;
	{
		unsigned char *packet = live.packet;
		int reads;

		for (reads = 0; reads < LIVE_READS; reads++)
		{
			struct sockaddr_in from;
			socklen_t from_length = sizeof(from);
			int got = (int)recvfrom(live.kos, packet, LIVE_PACKET_MAXIMUM, 0, (struct sockaddr *)&from, &from_length);

			if (got < 0)
			{
				live.kos_queued = 0;
				break;
			}
			if (live.kos_queued > 0)
				live.kos_queued--;
			/* (the server's alone) */
			if (from.sin_addr.s_addr == live.server_address && from.sin_port == live.server_port)
				live_packet(packet, got, now);
		}
	}
	if ((live.state == LIVE_ASKING || live.state == LIVE_NO_ANSWER) && now >= live.next_hello)
		live_hello(now);
	if (live.state != LIVE_CONNECTED)
		return;
	/* (no word from the server for 20 s, keepalives' echoes included (a long map load reads nothing): HELLO again,
	which the server answers with this console's WELCOME while it still has it (45 s); after 60 s it has dropped this
	console, or gone: asked again, as a console starting would) */
	if (now - live.heard > 60000)
	{
		dbglog(DBG_INFO, "dreamcast live: the server has not answered for 60 s: asking again\n");
		live.state = LIVE_ASKING;
		live.hellos = 0;
		live.have_round_trip = 0;
		live_hello(now);
		return;
	}
	if (now - live.heard > 20000 && now >= live.next_hello)
		live_hello(now);
	hosting = listener(htons(LIVE_GAME_PORT)) != NULL;
	if (hosting != live.hosting_sent || now >= live.next_keepalive)
	{
		if (hosting != live.hosting_sent && live.hosting_sent >= 0)
			dbglog(DBG_INFO, "dreamcast live: %s\n", hosting ? "hosting: listed" : "not hosting");
		live_keepalive(now, hosting);
	}
	live_offers_step();
	/* (the joiner's relayed streams being made: taken a step here, where the game's thread runs; the game's connect
	waits on them on its own thread) */
	{
		int index;

		for (index = 0; index < MAXIMUM_SOCKETS; index++)
		{
			if (sockets[index].used && (sockets[index].live_stream == LIVE_STREAM_CONNECTING ||
				sockets[index].live_stream == LIVE_STREAM_ASKED))
			{
				live_stream_ready(&sockets[index]);
			}
		}
	}
	if (live.notice_at && now - live.notice_at > 12000)
		live.notice_at = live.notice_count = 0;
}

static void live_close(void)
{
	int index;

	for (index = 0; index < LIVE_OFFERS; index++)
	{
		if (live.offers[index].state)
			close(live.offers[index].kos);
		live.offers[index].state = 0;
	}
	if (live.open)
	{
		if (live.state == LIVE_CONNECTED)
			live_send(LIVE_BYE, 0, 0, NULL, 0);
		close(live.kos);
		free(live.packet);
		dbglog(DBG_INFO, "dreamcast live: the tunnel closed: %lu datagrams out, %lu in, %lu dropped\n",
			live.datagrams_out, live.datagrams_in, live.dropped);
	}
	memset(&live, 0, sizeof(live));
}

void dc_kos_live_stop(void)
{
	mutex_lock(&sockets_lock);
	live_close();
	mutex_unlock(&sockets_lock);
}

int dc_kos_live_connected(void)
{
	int connected;

	mutex_lock(&sockets_lock);
	live_tick();
	connected = live.state == LIVE_CONNECTED;
	mutex_unlock(&sockets_lock);
	return connected;
}

unsigned long dc_kos_live_address(void)
{
	return live_own_address();
}

void dc_kos_live_status(char *text, int size)
{
	/* (LUI: one line each, in the place of System Link's "This console:" line; the version's refusal is the version
	line's message, the lobby design's section 3) */
	mutex_lock(&sockets_lock);
	live_tick();
	if (!adapter_up && SERIAL_PPP_FORCED())
		snprintf(text, (size_t)size, "No answer on the serial port (PPP)");
	else if (!adapter_up && SERIAL_PPP_PROBED())
		snprintf(text, (size_t)size, "No network adapter, no PPP on the serial port");
	else if (!adapter_up)
		snprintf(text, (size_t)size, "No network adapter");
	else if (!dc_kos_net_address())
		snprintf(text, (size_t)size, "Waiting for a network address...");
	else if (live.state == LIVE_NO_SERVER)
		snprintf(text, (size_t)size, "No server address on this disc");
	else if (live.state == LIVE_ASKING || live.state == LIVE_OFF)
		snprintf(text, (size_t)size, "Connecting...");
	else if (live.state == LIVE_NO_ANSWER)
		snprintf(text, (size_t)size, "No answer from the server");
	else if (live.state == LIVE_REFUSED)
	{
		snprintf(text, (size_t)size, "%s", live.refusal == LIVE_REFUSED_VERSION ?
			"This build is too old for online play: update it" : live.refusal == LIVE_REFUSED_FULL ?
			"The server is full" : live.refusal == LIVE_REFUSED_BUSY ?
			"Too many consoles at this address" : "The server refused this console");
	}
	else if (timer_ms_gettime64() - live.heard > 15000)
		snprintf(text, (size_t)size, "No answer from the server");
	else if (live.have_round_trip)
		snprintf(text, (size_t)size, "Connected (%lu ms)", live.round_trip);
	else
		snprintf(text, (size_t)size, "Connected");
	/* (task SPE: the serial port's way in names itself while it carries the game: experimental, not tested on a console) */
	if (adapter_up && SERIAL_PPP_NAMED() && size > 0)
	{
		size_t used = strlen(text);

		if (used < (size_t)size)
			snprintf(text + used, (size_t)size - used, " - Serial PPP (experimental)");
	}
	mutex_unlock(&sockets_lock);
}

int dc_kos_live_state(void)
{
	int state;

	mutex_lock(&sockets_lock);
	live_tick();
	if (!adapter_up && SERIAL_PPP_FORCED())
		state = HALO_DC_LIVE_NO_SERIAL;
	else if (!adapter_up)
		state = HALO_DC_LIVE_NO_ADAPTER;
	else if (live.state == LIVE_NO_SERVER)
		state = HALO_DC_LIVE_NO_SERVER;
	else if (live.state == LIVE_NO_ANSWER)
		state = HALO_DC_LIVE_NO_ANSWER;
	else if (live.state == LIVE_REFUSED)
		state = live.refusal == LIVE_REFUSED_VERSION ? HALO_DC_LIVE_TOO_OLD : HALO_DC_LIVE_REFUSED;
	/* (welcomed, but no keepalive echo for 15 s (one every 5 s): the server lost, as far as the screen is told) */
	else if (live.state == LIVE_CONNECTED)
		state = timer_ms_gettime64() - live.heard > 15000 ? HALO_DC_LIVE_NO_ANSWER : HALO_DC_LIVE_CONNECTED;
	else
		state = HALO_DC_LIVE_CONNECTING;
	mutex_unlock(&sockets_lock);
	return state;
}

int dc_kos_live_newer_games(void)
{
	return live.notice_at ? (int)live.notice_count : 0;
}

int dc_kos_live_update_available(void)
{
	return LIVE() && live.state == LIVE_CONNECTED && live.update_available;
}

int dc_kos_live_counts(int *players, int *consoles, int *games)
{
	if (!LIVE() || live.state != LIVE_CONNECTED || !live.have_counts)
		return 0;
	*players = live.online_players;
	*consoles = live.online_consoles;
	*games = live.online_games;
	return 1;
}

void dc_kos_live_set_local_players(int players)
{
	live.local_players = (unsigned char)(players < 1 ? 1 : players > 4 ? 4 : players);
}

int dc_kos_live_ping(unsigned long address)
{
	int member = live_member_of(address), index;

	if (!LIVE() || !member)
		return -1;
	for (index = 0; index < LIVE_PINGS; index++)
	{
		if (live.pings[index].member == member)
			return live.pings[index].ms;
	}
	return -1;
}

void dc_kos_live_version(char *text, int size)
{
	if (size <= 0)
		return;
	text[0] = 0;
	if (live.notice_at && live.notice_count)
	{
		snprintf(text, (size_t)size, "Update your build to see %lu more online game%s", live.notice_count,
			live.notice_count == 1 ? "" : "s");
	}
}
#endif

void dc_kos_net_counters(struct dc_kos_net_counters *out)
{
	*out = counters;
}

#ifdef HALO_DC_BUG_REPORT
/* port: Dreamcast Live's round trip, for the bug report's record (phase BR1, dc_bug_report.c); 0 when none */
unsigned long dc_kos_live_round_trip(void)
{
	return live.have_round_trip ? live.round_trip : 0;
}
#endif

unsigned long dc_kos_net_maps_hash(void)
{
	static int read;
	static unsigned long hash;

	if (!read)
	{
#if defined(HALO_DC_DCLOAD_CONSOLE)
		/* (LAN M3: a dcload program's own, from the Mac's /pc folder: the base disc has none, so a peer's disc's is given) */
		const char *halo_dc_scene_file(const char *path);
		FILE *file = fopen(halo_dc_scene_file("/cd/maps_hash.txt"), "r");
#else
		FILE *file = fopen("/cd/maps_hash.txt", "r");
#endif
		char text[16];

		read = 1;
		if (file)
		{
			if (fgets(text, sizeof(text), file))
				hash = strtoul(text, NULL, 16);
			fclose(file);
		}
		dbglog(DBG_INFO, "network: the disc's maps %08lx\n", hash);
	}
	return hash;
}

