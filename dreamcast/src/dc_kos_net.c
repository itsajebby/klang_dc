/*
DC_KOS_NET.C

The Xbox's network (XNet and Winsock) on the network disc (build.py
--network-mp, LAN M1; an internal note, section 1), over KOS's
sockets (dc_kos_sockets.c, dc_kos_net.h). The multiplayer disc keeps
dc_xbox_net.c's: no network.

As OpenCE's xnet.c has it:
- XNet's secure addressing is plain IPv4: an XNADDR holds the adapter's
  address, keys are random and unused, and XNetXnAddrToInAddr is the
  identity;
- the game's streams send each write at once (TCP_NODELAY);
- with no adapter the network is this machine alone: the link is up, its
  address 127.0.0.1, so that a host's own client joins it through the
  loopback (the game's client drops a game whose link goes down) and no
  other machine is found.
What KOS's UDP lacks of the options the game sets (SO_BROADCAST,
SO_REUSEADDR, the buffer sizes) is accepted and ignored. A Winsock socket is
dc_kos_sockets.c's number plus one (0 is no socket's).

Every call's time is counted (dc_kos_net_frame_ms: the perf overlay's net
line), and so are the bytes and datagrams (dc_kos_sockets.c).

The Winsock calls are defined under OpenCE's names (halo_ws_*:
halo_linux_winsock_names.h), which the game's units call them by: platform.h
takes the names' macros away again after the XDK's headers.
*/

#include "platform.h"
#include "dc_bench.h"
#include "dc_kos_net.h"
#if defined(HALO_DC_SERIAL_PPP)
#include "dc_serial_ppp.h"
#endif
#if defined(HALO_DC_ONE_PROGRAM)
#include "dc_one_program.h"

/* port: the one program (phase OP1): the netcode's three entries the net line times go to its local stand-ins
(dc_network_distributed.c) outside a network mode, where its section is heap */
void dc_local_network_distributed_tick(void);
void dc_local_network_distributed_handle_message(long machine_index, unsigned short const *message,
	unsigned short size);
void dc_local_network_distributed_handle_stream_message(long machine_index, unsigned short const *message,
	unsigned short size);
#define NETCODE_LOCAL(call) do { if (!HALO_DC_NET_ON()) { call; return; } halo_dc_net_canary_check(#call); } while (0)
#else
#define NETCODE_LOCAL(call) do { } while (0)
#endif

#include <stdio.h>
#include <string.h>

#include <arch/timer.h>

/* Winsock's, which the SDK headers here leave out */
#ifndef SO_ERROR
#define SO_ERROR 0x1007
#endif
#ifndef SO_TYPE
#define SO_TYPE 0x1008
#endif

/* what the game's buffer sizes are taken as (transport_endpoint_winsock.c
asks for 1 MB; KOS's UDP has none to set) */
#define REPORTED_BUFFER_SIZE (1024 * 1024)

static int last_error;
/* the calls' time since the last frame (microseconds) */
static unsigned long long call_microseconds;

/* (a call's time) */
#define TIMED_BEGIN unsigned long long call_start_ = dc_bench_now()
#define TIMED_END call_microseconds += dc_bench_now() - call_start_

static int socket_number(SOCKET socket_handle)
{
	return socket_handle == INVALID_SOCKET || socket_handle == 0 ? -1 : (int)socket_handle - 1;
}

static int failed(void)
{
	last_error = dc_kos_net_last_error();
	return SOCKET_ERROR;
}

static int result_of(int result)
{
	return result < 0 ? failed() : result;
}

static int address_in(const struct sockaddr *address, int length, unsigned long *ip, unsigned short *port)
{
	const struct sockaddr_in *in = (const struct sockaddr_in *)address;

	if (!address || length < (int)sizeof(*in) || in->sin_family != AF_INET)
	{
		last_error = !address ? WSAEFAULT : WSAEAFNOSUPPORT;
		return 0;
	}
	*ip = in->sin_addr.s_addr;
	*port = in->sin_port;
	return 1;
}

static void address_out(struct sockaddr *address, int *length, unsigned long ip, unsigned short port)
{
	struct sockaddr_in in;

	if (!address || !length)
		return;
	memset(&in, 0, sizeof(in));
	in.sin_family = AF_INET;
	in.sin_port = port;
	in.sin_addr.s_addr = ip;
	memcpy(address, &in, (size_t)(*length < (int)sizeof(in) ? *length : (int)sizeof(in)));
	*length = sizeof(in);
}

/* ---------- the net line

The distributed netcode's own time: its tick and its message handlers,
wrapped at the link (build.py --network-mp: --wrap), the batch's inner
messages counted with the batch */
static unsigned long long netcode_microseconds;
/* (the last line's, for the QR code: dc_kos_net_qr) */
static struct
{
	double ms, up_kbs, down_kbs;
	long round_trip;
} qr_numbers = { 0.0, 0.0, 0.0, -1 };

void __real_network_distributed_tick(void);
void __real_network_distributed_handle_message(long machine_index, unsigned short const *message,
	unsigned short size);
void __real_network_distributed_handle_stream_message(long machine_index, unsigned short const *message,
	unsigned short size);
long distributed_player_ping(short player_index);

void __wrap_network_distributed_tick(void)
{
	unsigned long long start;

	NETCODE_LOCAL(dc_local_network_distributed_tick());
	start = dc_bench_now();
	__real_network_distributed_tick();
	netcode_microseconds += dc_bench_now() - start;
}

void __wrap_network_distributed_handle_message(long machine_index, unsigned short const *message,
	unsigned short size)
{
	unsigned long long start;

	NETCODE_LOCAL(dc_local_network_distributed_handle_message(machine_index, message, size));
	start = dc_bench_now();

	__real_network_distributed_handle_message(machine_index, message, size);
	netcode_microseconds += dc_bench_now() - start;
}

void __wrap_network_distributed_handle_stream_message(long machine_index, unsigned short const *message,
	unsigned short size)
{
	unsigned long long start;

	NETCODE_LOCAL(dc_local_network_distributed_handle_stream_message(machine_index, message, size));
	start = dc_bench_now();

	__real_network_distributed_handle_stream_message(machine_index, message, size);
	netcode_microseconds += dc_bench_now() - start;
}

/* the bench's net line (dc_bench.c: its log and the perf overlay's 42
characters), over the bench interval's frames and seconds: the shim's and
the netcode's ms a frame, the network's KB and datagrams a second each way
(up, dn), the longest round trip the netcode has of its players (rt, ms;
-1 for none), the datagrams dropped since the start (x), and the loopback's
KB a second (the log's) */
void dc_kos_net_line(char *log, int log_size, char *overlay, int overlay_size, unsigned long frames,
	double seconds)
{
	static struct dc_kos_net_counters last;
	struct dc_kos_net_counters now;
	long round_trip = -1;
	short player_index;
	double shim_ms, netcode_ms, up_kbs, up_pps, down_kbs, down_pps;

	dc_kos_net_counters(&now);
	for (player_index = 0; player_index < 16; player_index++)
	{
		long ping = distributed_player_ping(player_index);

		if (ping >= 0 && ping > round_trip)
			round_trip = ping;
	}
	if (!frames)
		frames = 1;
	if (seconds <= 0.0)
		seconds = 1.0;
	shim_ms = (double)call_microseconds / 1000.0 / frames;
	netcode_ms = (double)netcode_microseconds / 1000.0 / frames;
	up_kbs = (double)(now.bytes_sent - last.bytes_sent) / 1024.0 / seconds;
	up_pps = (double)(now.packets_sent - last.packets_sent) / seconds;
	down_kbs = (double)(now.bytes_received - last.bytes_received) / 1024.0 / seconds;
	down_pps = (double)(now.packets_received - last.packets_received) / seconds;
	snprintf(log, (size_t)log_size, "net: shim_ms=%.3f netcode_ms=%.3f up_kbs=%.2f up_pps=%.1f down_kbs=%.2f "
		"down_pps=%.1f round_trip_ms=%ld dropped=%lu tx_dropped=%lu loopback_kbs=%.2f", shim_ms, netcode_ms, up_kbs,
		up_pps, down_kbs, down_pps, round_trip, now.dropped, now.tx_dropped,
		(double)(now.loopback_bytes - last.loopback_bytes) / 1024.0 / seconds);
#if defined(HALO_DC_W5500_POLL)
	/* (task M3, the W5500 A/B, debug.w5500_ab N net lines a window: this line tells the mode its interval ran in and the
	next interval's is set: thread, poll, thread, poll, thread, the traffic having started (200 datagrams in). The
	line after a change is its window's first: read the others) */
	{
		extern long config_integer(const char *name);
		static long counted = -1;
		long window = config_integer("debug.w5500_ab");
		size_t length = strlen(log);

		if (window > 0)
		{
			long next;

			if (counted < 0 && now.packets_received >= 200)
				counted = 0;
			next = counted < 0 ? 0 : (counted + 1) / window;
			if (length < (size_t)log_size)
			{
				snprintf(log + length, (size_t)log_size - length, " ab_mode=%s ab_window=%ld",
					dc_kos_net_poll_active() ? "poll" : "thread", counted < 0 ? -1L : counted / window);
			}
			if (counted >= 0)
				counted++;
			dc_kos_net_poll_want(next < 5 && (next & 1));
		}
		else if (length < (size_t)log_size)
		{
			snprintf(log + length, (size_t)log_size - length, " ab_mode=%s", dc_kos_net_poll_active() ? "poll" : "thread");
		}
	}
#endif
	/* (task M3: the time a frame spends in the adapter's transmit and, with --w5500-poll, in the game's poll of the chip,
	with the frames each moves a frame) */
	{
		size_t length = strlen(log);

		if (length < (size_t)log_size)
		{
			snprintf(log + length, (size_t)log_size - length, " tx_ms=%.3f tx_n=%.2f poll_ms=%.3f poll_n=%.2f poll_pkts=%.2f",
				(double)(now.tx_microseconds - last.tx_microseconds) / 1000.0 / frames,
				(double)(now.tx_calls - last.tx_calls) / frames,
				(double)(now.poll_microseconds - last.poll_microseconds) / 1000.0 / frames,
				(double)(now.poll_calls - last.poll_calls) / frames,
				(double)(now.poll_packets - last.poll_packets) / frames);
		}
	}
	/* (net-lean.patch: the frames the adapter's receive ring had no room for since the start; absent with KOS's own
	network, so weak) */
	{
		extern unsigned long halo_bba_rx_full __attribute__((weak));
		size_t length = strlen(log);

		if (&halo_bba_rx_full && length < (size_t)log_size)
			snprintf(log + length, (size_t)log_size - length, " rx_full=%lu", halo_bba_rx_full);
	}
	/* (with an adapter: how deep the network's threads have been into their stacks, net-lean.patch's sizes) */
	{
		unsigned long receive_used, receive_size, queue_used, queue_size;
		size_t length = strlen(log);

		dc_kos_net_stacks(&receive_used, &receive_size, &queue_used, &queue_size);
		if (receive_size && length < (size_t)log_size)
		{
			snprintf(log + length, (size_t)log_size - length, " stack_rx=%lu/%lu stack_wq=%lu/%lu", receive_used,
				receive_size, queue_used, queue_size);
		}
	}
#if defined(HALO_DC_SERIAL_PPP)
	/* (task SPP: PPP over the serial port, on the wire with its framing: KB a second each way, the line's use of its
	rate both ways (a byte is 10 bits), and since the start the frames dropped unsent (queue full), the bytes lost
	received, the FIFO's overruns and the line errors, and the most queued to send) */
	if (dc_serial_ppp_owns_port())
	{
		static struct dc_serial_ppp_counts ppp_last;
		struct dc_serial_ppp_counts ppp_now;
		size_t length = strlen(log);
		double up = 0.0, down = 0.0;

		dc_serial_ppp_counts(&ppp_now);
		if (ppp_now.tx_bytes >= ppp_last.tx_bytes && ppp_now.rx_bytes >= ppp_last.rx_bytes)
		{
			up = (double)(ppp_now.tx_bytes - ppp_last.tx_bytes) / seconds;
			down = (double)(ppp_now.rx_bytes - ppp_last.rx_bytes) / seconds;
		}
		if (length < (size_t)log_size)
		{
			snprintf(log + length, (size_t)log_size - length, " ppp_up_kbs=%.2f ppp_dn_kbs=%.2f ppp_up_use=%.0f%% "
				"ppp_dn_use=%.0f%% ppp_dropped=%lu ppp_lost=%lu ppp_overruns=%lu ppp_errors=%lu ppp_queue_peak=%lu ppp_txi=%lu",
				up / 1024.0, down / 1024.0, ppp_now.rate ? up * 1000.0 / ppp_now.rate : 0.0,
				ppp_now.rate ? down * 1000.0 / ppp_now.rate : 0.0, ppp_now.tx_refused + ppp_now.tx_dropped, ppp_now.rx_lost,
				ppp_now.overruns, ppp_now.line_errors, ppp_now.queue_peak, ppp_now.tx_interrupts);
		}
		ppp_last = ppp_now;
	}
#endif
	snprintf(overlay, (size_t)overlay_size, "net %.2f+%.2f up%.1fK/%.0f dn%.1fK/%.0f rt%ld x%lu/%lu", shim_ms, netcode_ms,
		up_kbs, up_pps, down_kbs, down_pps, round_trip, now.dropped, now.tx_dropped);
#if defined(HALO_DC_W5500_POLL) && defined(HALO_DC_PERF_OVERLAY)
	/* (task M3, the W5500 A/B: the line a headless dcload program reads; an overlay build does not log it) */
	printf("%s\n", log);
#endif
	qr_numbers.ms = shim_ms + netcode_ms;
	qr_numbers.up_kbs = up_kbs;
	qr_numbers.down_kbs = down_kbs;
	qr_numbers.round_trip = round_trip;
	call_microseconds = 0;
	netcode_microseconds = 0;
	last = now;
}

void dc_kos_tcp_echo_totals(unsigned long *sent, unsigned long *back, unsigned long *worst);

void dc_kos_net_qr(char *text, int size)
{
	extern unsigned long halo_bba_rx_full __attribute__((weak));
	unsigned long receive_used, receive_size, queue_used, queue_size, sent, back, worst;
	int length;

	length = snprintf(text, (size_t)size, " nt=%.2f up=%.1f dn=%.1f rt=%ld", qr_numbers.ms, qr_numbers.up_kbs,
		qr_numbers.down_kbs, qr_numbers.round_trip);
	/* (phase ONE-B, items 2 and 5, all since the start, the photo being taken once at the end: the frames the
	adapter's ring had no room for (rx), the network threads' deepest stacks, receive and work queue (sk, bytes), and
	the TCP echo test's records back and sent (eb), when it runs. The code's room, 331 bytes, is nearly all taken) */
	if (&halo_bba_rx_full && length < size)
		length += snprintf(text + length, (size_t)(size - length), " rx=%lu", halo_bba_rx_full);
	dc_kos_net_stacks(&receive_used, &receive_size, &queue_used, &queue_size);
	if (receive_size && length < size)
		length += snprintf(text + length, (size_t)(size - length), " sk=%lu,%lu", receive_used, queue_used);
	dc_kos_tcp_echo_totals(&sent, &back, &worst);
	if (sent && length < size)
		snprintf(text + length, (size_t)(size - length), " eb=%lu/%lu", back, sent);
}

/* ---------- the map's load, timed */

static unsigned long long load_started_us;
static unsigned long load_milliseconds;

void dc_kos_net_load_mark(int finished)
{
	unsigned long long now = timer_us_gettime64();

	if (!finished)
	{
		load_started_us = now;
		return;
	}
	if (!load_started_us)
		return;
	load_milliseconds = (unsigned long)((now - load_started_us) / 1000ULL);
	load_started_us = 0;
	printf("halo: network: map load %lu ms\n", load_milliseconds);
}

unsigned long dc_kos_net_load_ms(void)
{
	return load_milliseconds;
}

/* ---------- XNet */

int WINAPI XNetStartup(const XNetStartupParams *parameters)
{
	(void)parameters;
	dc_kos_net_start();
	return 0;
}

int WINAPI XNetCleanup(void)
{
	return 0;
}

/* this machine's address: the adapter's, else the loopback's (none yet
while DHCP has given none) */
static unsigned long title_address(void)
{
#if defined(HALO_DC_ONE_PROGRAM)
	/* port: (phase R2) in Dreamcast Live this console is its stand-in to every other, once the server has said it
	(a joiner takes a host's address from where its advertisement came from, so nothing reads this to join) */
	if (dc_kos_net_start() && dc_kos_live_address())
		return dc_kos_live_address();
#endif
	return dc_kos_net_start() ? dc_kos_net_address() : 0x0100007FUL;
}

DWORD WINAPI XNetGetEthernetLinkStatus(void)
{
	/* (the transport asks before it starts XNet) */
#if defined(HALO_DC_ONE_PROGRAM)
	/* port: (the one program) in split screen the link is down, as with no cable (MSS's dc_loopback_net.c): the
	address is the loopback's, so the game's own server and client start */
	if (!HALO_DC_NET_ON())
		return 0;
#endif
	return title_address() ?
		(XNET_ETHERNET_LINK_ACTIVE | XNET_ETHERNET_LINK_100MBPS | XNET_ETHERNET_LINK_FULL_DUPLEX) : 0;
}

DWORD WINAPI XNetGetTitleXnAddr(XNADDR *address)
{
	unsigned long ip;

	ip = title_address();
	memset(address, 0, sizeof(*address));
	address->ina.s_addr = ip;
	return ip ? (XNET_GET_XNADDR_ETHERNET | XNET_GET_XNADDR_DHCP) : XNET_GET_XNADDR_ETHERNET;
}

int WINAPI XNetRandom(BYTE *buffer, UINT size)
{
	/* (the keys are unused: XNet's addressing is plain IPv4) */
	UINT index;

	for (index = 0; index < size; index++)
		buffer[index] = (BYTE)(rand() >> 7);
	return 0;
}

int WINAPI XNetCreateKey(XNKID *key_id, XNKEY *key)
{
	XNetRandom((BYTE *)key_id, sizeof(*key_id));
	XNetRandom((BYTE *)key, sizeof(*key));
	return 0;
}

int WINAPI XNetRegisterKey(const XNKID *key_id, const XNKEY *key)
{
	(void)key_id;
	(void)key;
	return 0;
}

int WINAPI XNetUnregisterKey(const XNKID *key_id)
{
	(void)key_id;
	return 0;
}

int WINAPI XNetXnAddrToInAddr(const XNADDR *address, const XNKID *key_id, struct in_addr *internet_address)
{
	(void)key_id;
	*internet_address = address->ina;
	return 0;
}

/* ---------- Winsock */

int WINAPI WSAStartup(WORD version, WSADATA *data)
{
	dc_kos_net_start();
	if (data)
	{
		memset(data, 0, sizeof(*data));
		data->wVersion = version;
		data->wHighVersion = MAKEWORD(2, 2);
		data->iMaxSockets = 16;
		data->iMaxUdpDg = 1264;
	}
	return 0;
}

int WINAPI WSACleanup(void)
{
	return 0;
}

int WINAPI WSAGetLastError(void)
{
	return last_error;
}

int WINAPI __WSAFDIsSet(SOCKET socket_handle, halo_ws_fd_set *set)
{
	u_int index;

	for (index = 0; index < set->fd_count; index++)
	{
		if (set->fd_array[index] == socket_handle)
			return 1;
	}
	return 0;
}

SOCKET WINAPI halo_ws_socket(int family, int type, int protocol)
{
	int result;
	TIMED_BEGIN;

	(void)protocol;
	if (family != AF_INET || (type != SOCK_STREAM && type != SOCK_DGRAM))
	{
		last_error = family != AF_INET ? WSAEAFNOSUPPORT : WSAEPROTONOSUPPORT;
		TIMED_END;
		return INVALID_SOCKET;
	}
	result = dc_kos_net_socket(type == SOCK_STREAM);
	/* (the game's connections: every tick's messages go at once) */
	if (result >= 0 && type == SOCK_STREAM)
		dc_kos_net_set_nodelay(result);
	TIMED_END;
	if (result < 0)
	{
		failed();
		return INVALID_SOCKET;
	}
	return (SOCKET)(result + 1);
}

SOCKET WINAPI halo_ws_accept(SOCKET socket_handle, struct sockaddr *address, int *length)
{
	unsigned long ip = 0;
	unsigned short port = 0;
	int result;
	TIMED_BEGIN;

	result = dc_kos_net_accept(socket_number(socket_handle), &ip, &port);
	if (result >= 0)
	{
		dc_kos_net_set_nodelay(result);
		address_out(address, length, ip, port);
	}
	TIMED_END;
	if (result < 0)
	{
		failed();
		return INVALID_SOCKET;
	}
	return (SOCKET)(result + 1);
}

int WINAPI halo_ws_bind(SOCKET socket_handle, const struct sockaddr *address, int length)
{
	unsigned long ip;
	unsigned short port;
	int result;
	TIMED_BEGIN;

	result = address_in(address, length, &ip, &port) ?
		result_of(dc_kos_net_bind(socket_number(socket_handle), ip, port)) : SOCKET_ERROR;
	TIMED_END;
	return result;
}

int WINAPI halo_ws_closesocket(SOCKET socket_handle)
{
	int result;
	TIMED_BEGIN;

	result = result_of(dc_kos_net_close(socket_number(socket_handle)));
	TIMED_END;
	return result;
}

int WINAPI halo_ws_connect(SOCKET socket_handle, const struct sockaddr *address, int length)
{
	unsigned long ip;
	unsigned short port;
	int result;
	TIMED_BEGIN;

	result = address_in(address, length, &ip, &port) ?
		result_of(dc_kos_net_connect(socket_number(socket_handle), ip, port)) : SOCKET_ERROR;
	TIMED_END;
	return result;
}

int WINAPI halo_ws_getpeername(SOCKET socket_handle, struct sockaddr *address, int *length)
{
	unsigned long ip;
	unsigned short port;

	if (dc_kos_net_peername(socket_number(socket_handle), &ip, &port) < 0)
		return failed();
	address_out(address, length, ip, port);
	return 0;
}

int WINAPI halo_ws_getsockname(SOCKET socket_handle, struct sockaddr *address, int *length)
{
	unsigned long ip;
	unsigned short port;

	if (dc_kos_net_sockname(socket_number(socket_handle), &ip, &port) < 0)
		return failed();
	address_out(address, length, ip, port);
	return 0;
}

int WINAPI halo_ws_getsockopt(SOCKET socket_handle, int level, int name, char *value, int *length)
{
	int stream = dc_kos_net_stream(socket_number(socket_handle));
	int option = 0;

	if (stream < 0)
		return failed();
	if (!value || !length || *length < (int)sizeof(option))
	{
		last_error = WSAEFAULT;
		return SOCKET_ERROR;
	}
	if (level == SOL_SOCKET && name == SO_TYPE)
		option = stream ? SOCK_STREAM : SOCK_DGRAM;
	else if (level == SOL_SOCKET && (name == SO_SNDBUF || name == SO_RCVBUF))
		option = REPORTED_BUFFER_SIZE;
	/* (SO_ERROR and the rest: none, off) */
	memcpy(value, &option, sizeof(option));
	*length = sizeof(option);
	return 0;
}

int WINAPI halo_ws_ioctlsocket(SOCKET socket_handle, long command, u_long *argument)
{
	switch ((unsigned long)command)
	{
	case (unsigned long)FIONBIO:
		return result_of(dc_kos_net_set_nonblocking(socket_number(socket_handle), *argument != 0));
	case (unsigned long)FIONREAD:
	{
		unsigned long count;

		DC_KOS_NET_POLL();
		if (dc_kos_net_bytes_available(socket_number(socket_handle), &count) < 0)
			return failed();
		*argument = count;
		return 0;
	}
	default:
		last_error = WSAEINVAL;
		return SOCKET_ERROR;
	}
}

int WINAPI halo_ws_listen(SOCKET socket_handle, int backlog)
{
	return result_of(dc_kos_net_listen(socket_number(socket_handle), backlog));
}

int WINAPI halo_ws_recv(SOCKET socket_handle, char *buffer, int length, int flags)
{
	int result;
	TIMED_BEGIN;

	(void)flags;
	DC_KOS_NET_POLL();
	result = result_of(dc_kos_net_recv(socket_number(socket_handle), buffer, length));
	TIMED_END;
	return result;
}

int WINAPI halo_ws_recvfrom(SOCKET socket_handle, char *buffer, int length, int flags, struct sockaddr *address,
	int *address_length)
{
	unsigned long ip = 0;
	unsigned short port = 0;
	int result;
	TIMED_BEGIN;

	(void)flags;
	DC_KOS_NET_POLL();
	result = dc_kos_net_recvfrom(socket_number(socket_handle), buffer, length, &ip, &port);
	if (result >= 0 || dc_kos_net_last_error() == WSAEMSGSIZE)
		address_out(address, address_length, ip, port);
	TIMED_END;
	return result_of(result);
}

/* (each list as dc_kos_sockets.c's numbers, and back) */
static int select_set_in(const halo_ws_fd_set *set, int *list)
{
	u_int index;
	int count = 0;

	if (!set)
		return 0;
	for (index = 0; index < set->fd_count && count < FD_SETSIZE; index++)
		list[count++] = socket_number(set->fd_array[index]);
	return count;
}

static void select_set_out(halo_ws_fd_set *set, const int *list, int count)
{
	int index;

	if (!set)
		return;
	for (index = 0; index < count; index++)
		set->fd_array[index] = (SOCKET)(list[index] + 1);
	set->fd_count = (u_int)count;
}

int WINAPI halo_ws_select(int count, halo_ws_fd_set *readable, halo_ws_fd_set *writable, halo_ws_fd_set *failing,
	const struct halo_ws_timeval *timeout)
{
	int read[FD_SETSIZE], write[FD_SETSIZE], error[FD_SETSIZE];
	int read_count = select_set_in(readable, read);
	int write_count = select_set_in(writable, write);
	int error_count = select_set_in(failing, error);
	int result;
	TIMED_BEGIN;

	(void)count;
	DC_KOS_NET_POLL();
	result = dc_kos_net_select(read, &read_count, write, &write_count, error, &error_count,
		timeout ? (long)timeout->tv_sec * 1000 + (long)timeout->tv_usec / 1000 : -1);
	if (result >= 0)
	{
		select_set_out(readable, read, read_count);
		select_set_out(writable, write, write_count);
		select_set_out(failing, error, error_count);
	}
	TIMED_END;
	return result_of(result);
}

int WINAPI halo_ws_send(SOCKET socket_handle, const char *buffer, int length, int flags)
{
	int result;
	TIMED_BEGIN;

	(void)flags;
	result = result_of(dc_kos_net_send(socket_number(socket_handle), buffer, length));
	TIMED_END;
	return result;
}

/* a dotted quad (spaces about it allowed) in [text, end): its address in
network byte order, or 0 */
static unsigned long parse_address(const char *text, const char *end)
{
	unsigned long value = 0;
	int part;

	while (text < end && (*text == ' ' || *text == '\t'))
		text++;
	while (end > text && (end[-1] == ' ' || end[-1] == '\t'))
		end--;
	for (part = 0; part < 4; part++)
	{
		unsigned long number = 0;
		int digits = 0;

		while (text < end && *text >= '0' && *text <= '9' && digits < 3)
		{
			number = number * 10 + (unsigned long)(*text++ - '0');
			digits++;
		}
		if (!digits || number > 255 || (part < 3 && (text >= end || *text++ != '.')))
			return 0;
		value |= number << (8 * part);
	}
	return text == end ? value : 0;
}

/* network.broadcast (OpenCE's setting, as its xnet.c has it): the
addresses, by commas, the game's broadcasts go to instead of
255.255.255.255 (which, listed, still broadcasts). Joining by IP lists the
host's: the client's search reaches it, and its game is in the list as a
system link game is. Their count */
static int broadcast_targets(unsigned long *targets, int maximum)
{
	const char *config_string(const char *name);
	const char *text = config_string("network.broadcast");
	int count = 0;

	while (text && *text && count < maximum)
	{
		const char *end = text + strcspn(text, ",");
		unsigned long address = parse_address(text, end);

		if (address)
			targets[count++] = address;
		text = *end ? end + 1 : end;
	}
	return count;
}

/* (joining by address: dc_kos_net.h) */
void dc_kos_net_join_address(char *text, int size)
{
	unsigned long targets[8];
	int count = broadcast_targets(targets, 8);
	int index;

	text[0] = '\0';
	for (index = 0; index < count; index++)
	{
		if (targets[index] != 0xFFFFFFFFUL)
		{
			unsigned long ip = targets[index];

			snprintf(text, (size_t)size, "%lu.%lu.%lu.%lu", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF,
				ip >> 24);
			return;
		}
	}
}

int dc_kos_net_set_join_address(const char *text)
{
	int config_write(const char *name, const char *value);
	unsigned long ip = parse_address(text, text + strlen(text));
	char setting[48];

	if (!ip || ip == 0xFFFFFFFFUL)
	{
		printf("halo: join by IP: \"%s\" is not an address\n", text);
		return 0;
	}
	snprintf(setting, sizeof(setting), "255.255.255.255, %lu.%lu.%lu.%lu", ip & 0xFF, (ip >> 8) & 0xFF,
		(ip >> 16) & 0xFF, ip >> 24);
	printf("halo: join by IP: network.broadcast = \"%s\"\n", setting);
	return config_write("network.broadcast", setting);
}

void dc_kos_net_own_address(char *text, int size)
{
	unsigned long ip = title_address();

	if (!dc_kos_net_start())
	{
		snprintf(text, (size_t)size, "no adapter");
		return;
	}
	snprintf(text, (size_t)size, "%lu.%lu.%lu.%lu", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, ip >> 24);
}

int WINAPI halo_ws_sendto(SOCKET socket_handle, const char *buffer, int length, int flags, const struct sockaddr *address,
	int address_length)
{
	unsigned long targets[8];
	unsigned long ip;
	unsigned short port;
	int target_count;
	int result;
	TIMED_BEGIN;

	(void)flags;
	if (!address_in(address, address_length, &ip, &port))
	{
		result = SOCKET_ERROR;
	}
	else if (ip == 0xFFFFFFFFUL && (target_count = broadcast_targets(targets, 8)) > 0)
	{
		int index;

		/* (one datagram each; sent if any is) */
		result = SOCKET_ERROR;
		for (index = 0; index < target_count; index++)
		{
			int sent = dc_kos_net_sendto(socket_number(socket_handle), buffer, length, targets[index], port);

			if (sent >= 0 || index == 0)
				result = sent >= 0 ? sent : result_of(sent);
		}
	}
	else
	{
		result = result_of(dc_kos_net_sendto(socket_number(socket_handle), buffer, length, ip, port));
	}
	TIMED_END;
	return result;
}

int WINAPI halo_ws_setsockopt(SOCKET socket_handle, int level, int name, const char *value, int length)
{
	/* (SO_BROADCAST, SO_REUSEADDR and the buffer sizes: KOS's UDP has none
	to set, and its broadcasts go; TCP_NODELAY is set on every stream) */
	(void)level;
	(void)name;
	(void)value;
	(void)length;
	return dc_kos_net_stream(socket_number(socket_handle)) < 0 ? failed() : 0;
}

int WINAPI halo_ws_shutdown(SOCKET socket_handle, int how)
{
	return result_of(dc_kos_net_shutdown(socket_number(socket_handle), how));
}
