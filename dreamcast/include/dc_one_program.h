/*
DC_ONE_PROGRAM.H

The one program's modes (build.py --one-program, phase OP1; an internal note, section 2): split screen,
System Link and Dreamcast Live in one program. The network modes' fixed buffers (the netcode's .bss, the adapter's
two thread stacks and its receive ring) are one section, .halo_net, directly under the game state: heap in split
screen, the network modes' own while one is on. dc_one_program.c lowers the heap's limit (mm-fixed-top.patch's
halo_dc_heap_limit) to the section's start when a network mode starts, and raises it again when the mode ends; when the
heap's end is already above the section's start, the program restarts itself into the mode, with a hand-over block.

Plain C, for the game's side (dc_network_distributed.c, network_test.c, render_objects.c) and KOS's
(dc_one_program.c, dc_kos_sockets.c) alike.
*/

#ifndef __DC_ONE_PROGRAM_H
#define __DC_ONE_PROGRAM_H

enum
{
	/* the program's start, and Split Screen: KOS's network never started, the section heap */
	HALO_DC_MODE_SPLIT_SCREEN = 0,
	HALO_DC_MODE_SYSTEM_LINK = 1,
	HALO_DC_MODE_DREAMCAST_LIVE = 2,
};

/* the mode: a network mode (System Link, Dreamcast Live) when not 0 */
extern volatile int halo_dc_net_mode;
/* (phase R2) set by a scripted test (network_test.c) while it waits in a network mode at the main menu before its
game exists (Dreamcast Live's welcome): the menus' rule that leaves the mode there waits too */
extern volatile int halo_dc_net_mode_hold;

/* the netcode may be reached: a network mode is on (the section is the netcode's) */
#define HALO_DC_NET_ON() (halo_dc_net_mode != HALO_DC_MODE_SPLIT_SCREEN)

/* a network mode started (from split screen) or changed (between the two network modes: only the tunnel's, which is
the lobby design's R2). Takes the section: malloc_trim, the heap's limit lowered to the section's start, the section
zeroed and the netcode's initialised words given their first values, KOS's network started. Returns 1; when the heap's
end is above the section's start, or a test asks for it (debug.one_program_restart), the program restarts into the
mode and this does not return. Called on the game's thread, with no network game */
int halo_dc_net_mode_enter(int mode);
/* back to split screen: every socket closed, KOS's network shut down (net_shutdown), the heap's limit raised to the
game state. Called on the game's thread, with no network game (the game's server and client disposed) */
void halo_dc_net_mode_leave(void);

/* (phase OP2, the menus) whether a broadband adapter or a W5500 answers: the drivers' detect, once, with KOS's network
not started. The menus grey System Link and Dreamcast Live on it; split screen's link status stays down (the game's
own server there reads it) */
int halo_dc_net_adapter_present(void);

/* (phase OP2) Dreamcast Live's status line on its games list ("Online: connected (42 ms)", "Online: no answer from the
server") and its version line ("Update your build to see 3 more online games"; empty when none), as the lobby design's
section 3 has them. The tunnel's client (phase R2) fills them: until it is built the program has no route to the server
and says so. Each into TEXT, SIZE bytes, ASCII */
void halo_dc_live_status(char *text, int size);
void halo_dc_live_version(char *text, int size);
/* (phase R2) Dreamcast Live is on and the server has welcomed this console (its stand-in address known): a scripted
host or joiner (network_test.c's online:) waits for it before it hosts or searches */
int halo_dc_live_connected(void);
/* (LUI, Dreamcast Live's games list) the online counts (players and consoles online, games of this build: 0 until the
server has sent them), this console's local players for the server's count, and a listed host's ping (its stand-in
address, the advertisement's; -1 when none was timed) */
int halo_dc_live_counts(int *players, int *consoles, int *games);
/* (LUI) the tunnel's state, for the list's message and status lines and its error box when the server is lost (no
keepalive echo for 15 s reads NO_ANSWER), and the open games of a newer build (the server's NOTICE) */
enum
{
	HALO_DC_LIVE_CONNECTING,
	HALO_DC_LIVE_CONNECTED,
	HALO_DC_LIVE_NO_ANSWER,
	HALO_DC_LIVE_TOO_OLD,
	HALO_DC_LIVE_REFUSED,
	HALO_DC_LIVE_NO_SERVER,
	HALO_DC_LIVE_NO_ADAPTER,
	/* (task SPP) PPP over the serial port named, and the far side did not answer */
	HALO_DC_LIVE_NO_SERIAL,
};
int halo_dc_live_state(void);
int halo_dc_live_newer_games(void);
/* (UPN) 1 while the lobby says this build is older than the latest release: the games list says "Update available on
KLANG!" beside its counts */
int halo_dc_live_update_available(void);
void halo_dc_live_set_local_players(int players);
int halo_dc_live_ping(unsigned long address);

/* the heap's limit now: the game state, or the section's start while a network mode is on (the heap's free bytes are
counted up to it: dc_bench.c) */
unsigned long halo_dc_heap_limit_now(void);

/* the network modes taken since the program started, and KOS's network brought up (both counted for the gate's log) */
long halo_dc_net_mode_entries(void);

/* (a test build) the section's canary words whole while a network mode is on: logged and stopped when not (a heap
block written over the netcode's buffers) */
void halo_dc_net_canary_check(const char *where);

/* at boot, before the game starts (dc_main.c): the hand-over block of a restart, if there is one. Its mode, when a
network one, is taken at once (the heap is new: the section always fits). Returns the mode handed over, or -1 */
int halo_dc_one_program_boot(void);
/* (KOS's main thread, dc_main.c, after the game's thread has ended) a restart's exec, if one is ready: does not return
then */
void halo_dc_one_program_exec(void);
/* the restarts behind this program (the hand-over's count: 0 for a program booted from the disc) */
long halo_dc_one_program_restarts(void);

#endif /* __DC_ONE_PROGRAM_H */
