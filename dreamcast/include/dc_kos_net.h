/*
DC_KOS_NET.H

The network disc's sockets (build.py --network-mp, LAN M1): KOS's side of
them (dc_kos_sockets.c, on KOS's headers), for the Winsock and XNet the game
calls (dc_kos_net.c, on the XDK's). The two sides' socket structures differ
(KOS's sockaddr_in has a byte for its family, Winsock's a short), so an
address passes as its IPv4 address and port, both in network byte order.

A socket is a small number of this side's. Each call returns -1 on failure,
with the Winsock error in dc_kos_net_last_error() (the calling thread's).
*/

#ifndef __DC_KOS_NET_H
#define __DC_KOS_NET_H

/* KOS's network started (once): 1 when an adapter is up, with an address
or not yet (DHCP), 0 with none, when only the loopback (127.0.0.1) runs */
int dc_kos_net_start(void);
/* (the one program, phase OP1) KOS's network down again, every socket closed: the next dc_kos_net_start starts it
afresh. dc_kos_net_start does nothing outside a network mode there (dc_one_program.h) */
void dc_kos_net_stop(void);
/* (the one program, phase OP2) whether a broadband adapter or a W5500 answers: the drivers' own detect, once, with
KOS's network not started (no thread, no DHCP, nothing of the section's). Split screen's menus grey the network items
on it. 1 when one answers; always 1 outside the one program, whose network is up from the start */
int dc_kos_net_adapter_present(void);
/* the adapter's IPv4 address (network byte order), or 0 */
unsigned long dc_kos_net_address(void);
int dc_kos_net_last_error(void);

int dc_kos_net_socket(int stream);
int dc_kos_net_close(int socket);
int dc_kos_net_stream(int socket);
int dc_kos_net_bind(int socket, unsigned long address, unsigned short port);
int dc_kos_net_connect(int socket, unsigned long address, unsigned short port);
int dc_kos_net_listen(int socket, int backlog);
int dc_kos_net_accept(int socket, unsigned long *address, unsigned short *port);
int dc_kos_net_send(int socket, const void *buffer, int length);
int dc_kos_net_sendto(int socket, const void *buffer, int length, unsigned long address, unsigned short port);
int dc_kos_net_recv(int socket, void *buffer, int length);
int dc_kos_net_recvfrom(int socket, void *buffer, int length, unsigned long *address, unsigned short *port);
int dc_kos_net_shutdown(int socket, int how);
int dc_kos_net_set_nonblocking(int socket, int nonblocking);
int dc_kos_net_set_nodelay(int socket);
int dc_kos_net_bytes_available(int socket, unsigned long *count);
int dc_kos_net_sockname(int socket, unsigned long *address, unsigned short *port);
int dc_kos_net_peername(int socket, unsigned long *address, unsigned short *port);
/* select over lists of sockets, each rewritten in place to hold the ready
ones and its count updated; timeout_ms below 0 waits for ever */
int dc_kos_net_select(int *read, int *read_count, int *write, int *write_count, int *error, int *error_count,
	long timeout_ms);

/* (the one program, phase R2: Dreamcast Live's tunnel to the lobby and relay server, an internal note
sections 2-6; dreamcast/tools/relay/halo_relay.py is the server). In Dreamcast Live the game's sockets reach no
other machine directly: a datagram to a stand-in address (100.64.0.0 plus a member number) or a broadcast goes into
one UDP socket to the server, a stream to a stand-in is a TCP connection to the server, and the server's datagrams
and offered streams arrive on the game's sockets as from stand-ins. The server's address is network.live_server
("A.B.C.D" or "A.B.C.D:PORT", numeric, the disc's network.txt). The tunnel comes up at the mode's first socket call
or status line once the adapter has an address, and goes down when the mode ends */
/* the tunnel down (a BYE to the server): leaving Dreamcast Live */
void dc_kos_live_stop(void);
/* 1 once the server has welcomed this console (the stand-in address is known) */
int dc_kos_live_connected(void);
/* this console's stand-in address (network byte order), 0 until welcomed */
unsigned long dc_kos_live_address(void);
/* the games list's status line ("Online: connected (42 ms)") and version line ("Update your build to see 3 more
online games", "" when none), ASCII, into TEXT of SIZE bytes */
void dc_kos_live_status(char *text, int size);
void dc_kos_live_version(char *text, int size);
/* (LUI) the tunnel's state for the games list's screens (HALO_DC_LIVE_, dc_one_program.h), and the open games of a
newer build the server last told of (0 none) */
int dc_kos_live_state(void);
int dc_kos_live_newer_games(void);
/* (UPN) 1 while connected and the server's last keepalive echo said this build is older than the operator's latest
release (the games list says "Update on KLANG!") */
int dc_kos_live_update_available(void);
/* (LUI) the online counts the server's keepalive echo carries: players online, consoles online, the games of this
build; 0 until a server that counts has answered */
int dc_kos_live_counts(int *players, int *consoles, int *games);
/* (LUI) this console's local players (1-4), which its keepalive tells the server */
void dc_kos_live_set_local_players(int players);
/* (LUI) a host's ping in ms (ADDRESS its stand-in, network byte order): the time from this console's last search to
the host's answer, through the server; -1 when none was timed */
int dc_kos_live_ping(unsigned long address);
/* the build number a console tells the server (HELLO): only consoles of one build see each other's games, and a
console is told when games of a newer one are open. It goes up with each released disc (the release cut's) */
#define HALO_DC_LIVE_BUILD 1      /* (0.1, the first release: MAJOR*100+MINOR; dev discs have always had 1 too, so they see 0.1 games: only dev discs ever had it) */

/* the hash of the disc's maps (maps_hash.txt, make_disc.sh's), which its host
advertises and a client checks: 0 if the disc has none */
unsigned long dc_kos_net_maps_hash(void);

/* joining by address (the menus task, step 4: the System Link Games
screen's X, ui_widget.c): network.broadcast is the broadcast and the typed
address, so the search reaches that host and its game is in the list.
The address typed last, as text ("" for none) */
void dc_kos_net_join_address(char *text, int size);
/* a typed address taken: 1 when it is a dotted quad (written to
network.broadcast), 0 when not (nothing changes) */
int dc_kos_net_set_join_address(const char *text);
/* this machine's address as text: the adapter's (0.0.0.0 while DHCP has
given none), or "no adapter" */
void dc_kos_net_own_address(char *text, int size);

/* what the sockets carried since the start (the adapter's: the loopback's
apart), and the time the calls took (perf counter nanoseconds) */
struct dc_kos_net_counters
{
	unsigned long bytes_sent;
	unsigned long bytes_received;
	unsigned long packets_sent;
	unsigned long packets_received;
	unsigned long loopback_bytes;
	unsigned long loopback_packets;
	/* datagrams dropped: a socket's queue full (KOS's or the loopback's) */
	unsigned long dropped;
	/* frames the adapter would not take in 3 ms (no link, no free transmit buffer): dropped, not waited on */
	unsigned long tx_dropped;
	/* (task M3) the time in the adapter's transmit, whichever thread sends (microseconds), and the frames sent */
	unsigned long long tx_microseconds;
	unsigned long tx_calls;
	/* (task M3, --w5500-poll) the time the game spent polling the chip (microseconds), the polls and the frames they
	read */
	unsigned long long poll_microseconds;
	unsigned long poll_calls;
	unsigned long poll_packets;
};
void dc_kos_net_counters(struct dc_kos_net_counters *counters);

/* (task M3, build.py --w5500-poll) the game's poll of the W5500 in place of KOS's receive thread: called from the
sockets' receive calls, it reads every frame the chip holds, at most once in 2 ms, and nothing where the build has no
poll or the adapter has no address yet (the thread, which brings the lease, is stopped by the first poll after it) */
#if defined(HALO_DC_W5500_POLL)
void dc_kos_net_poll(void);
/* the A/B (debug.w5500_ab, dc_kos_net.c's line): 1 for the game's poll, 0 for the driver's thread; and which is on */
void dc_kos_net_poll_want(int poll);
int dc_kos_net_poll_active(void);
#define DC_KOS_NET_POLL() dc_kos_net_poll()
#else
#define DC_KOS_NET_POLL() ((void)0)
#endif

/* the map's load, as the network disc's host and its own client see it: from the client told to precache the map
(0) to the host's "all machines have successfully loaded" (1), in ms: 0 until a load has ended. Shown on the perf
overlay's QR code (ld) and in the log ("halo: network: map load N ms"): the ISO caches' 4 blocks
(dreamcast/tools/kos/net-lean.patch) against the console's reads */
void dc_kos_net_load_mark(int finished);
unsigned long dc_kos_net_load_ms(void);

/* the deepest the network's two threads have been into their stacks since
the adapter came up, in bytes, and the stacks' sizes (dreamcast/tools/kos/
net-lean.patch's, or KOS's 32 KB with build.py --kos-net-stock): 0 for a
thread that is not there (no adapter) */
void dc_kos_net_stacks(unsigned long *receive_used, unsigned long *receive_size, unsigned long *queue_used,
	unsigned long *queue_size);

/* the bench's net line (dc_kos_net.c), over the interval's frames and
seconds: as the log has it, and as the perf overlay's 42 characters */
void dc_kos_net_line(char *log, int log_size, char *overlay, int overlay_size, unsigned long frames,
	double seconds);

/* the last net line's numbers, short, for the perf overlay's QR code (LAN M2: a card-swap disc's only record of
the console's side): " nt=<shim + netcode ms a frame> up=<KB/s> dn=<KB/s> rt=<ms>" */
void dc_kos_net_qr(char *text, int size);

#endif /* __DC_KOS_NET_H */
