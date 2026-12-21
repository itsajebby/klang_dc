/*
DC_STUB.C

What a generated stub (stubs_generated.c, dreamcast/tools/gen_stubs.py) does
when the game reaches it: name the function the platform layer does not
implement yet, then stop, so that each run says what to implement next.

The name goes to the serial port's registers directly: KOS turns the port
off for good when a write times out (scif.c), and the one message that
matters most must not be lost. The program then halts in place, rather
than returning to the BIOS, which would boot the disc again.
*/

#include <kos.h>
#include <dc/dcload.h>
#include <dc/fs_dcload.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define SCIF_SCSCR2 (*(volatile uint16_t *)0xFFE80008)
#define SCIF_SCFTDR2 (*(volatile uint8_t *)0xFFE8000C)
#define SCIF_SCFSR2 (*(volatile uint16_t *)0xFFE80010)
#define SCIF_SCFDR2 (*(volatile uint16_t *)0xFFE8001C)

/* port: the serial port's transmitter is off while a W5500 board (KOS's w5500_adapter.c, SPI on the same pins) holds the
port: scif_spi_init sets SCSCR2 to 0. The FIFO then never drains, and each character after the sixteenth waited the
whole 100,000 spins below (task W5, probe: tens of ms a character): a game log line took a second, and the menu stalled
and the game lagged for as long as it printed. With the transmitter off a line is dropped; the cable is not in use then,
the board is */
#define SCIF_TRANSMIT_ENABLE 0x20

/* a line to the serial port, past KOS */
void halo_dc_screen_log_put(const char *text); /* dc_screen_log.c: --screen-log */

#if defined(HALO_DC_PROBE_WORST_LINES) || defined(HALO_DC_PARTICLE_NATIVE_AB) || defined(HALO_DC_LIGHT_VOLUME_NATIVE_AB) || \
	defined(HALO_DC_DECALS_NATIVE_AB) || defined(HALO_DC_DECALS_NATIVE_CLIP_AB) || defined(HALO_DC_MODEL_LIGHTS_REF_AB) || defined(HALO_DC_MEMSET_MOVCA_AB) || \
	defined(HALO_DC_PROBE_HITCH) || defined(HALO_DC_PROBE_N132)
volatile unsigned long halo_dc_probe_dcload_writes; /* (PROBE, N127: dc_bench.c's worst5 leaves such frames out) */
#endif
#ifdef HALO_DC_PROBE_HITCH
volatile unsigned long halo_dc_probe_dcload_write_us; /* (PROBE, WH: the time in dcload's writes, dc_bench.c's hitch) */
#endif
#ifdef HALO_DC_DCLOAD_CONSOLE
/* port: --dcload-console (a bench build under dcload-ip, an internal note): what goes to the serial port also goes
to dcload's console, a line at a time (a write is a round trip to the Mac, so not a character at a time: KOS's
handler below calls this for each character), and never from an interrupt or an exception. Under any other
loader, or none, dcload_type is not IP and it does nothing. */
/* a piece to dcload's console in one call: dcload's calls are not reentrant (one shared packet buffer), so with interrupts
off for the round trip, from any thread (dc_dcload_guard.c's lines too). Not under dcload-ip: the serial port. */
static void dcload_write_now(const char *text, int length, int held);

#ifdef HALO_DC_PERF_HEADLESS
/* port: phase BM's DPQ2 (tooling). A --perf-headless program holds every dcload write made while it measures (the game's
prints, the guard's heartbeats and looks) in this buffer, and sends them in the bench report's window, whose time the bench
leaves out of the frame: a write over dcload-ip is 12-35 ms with interrupts off, inside whatever frame it falls in (N150: 159
of the 331 frames over 100 ms in the 4-view fights held one; 1.2-2.5 ms of writes a frame). The hold is on from the bench's
first frame to its end (halo_dc_print_hold_end, before any exit); a line the report's drain does not reach in
PRINT_HOLD_AGED_MS (a game thread stuck or in a long load) is sent by the guard, so the Mac still hears the heartbeat.
Any other build writes at once. The shipping game is unchanged */
#define PRINT_HOLD_SIZE 8192
static char print_hold[PRINT_HOLD_SIZE];
static unsigned long print_hold_read, print_hold_length;
static volatile int print_hold_on, print_hold_ended;
static unsigned long long print_hold_since_ms;
/* the check: lines held, sent by the buffer filling or by the guard's ageing, and writes made while the hold was on that were
not a drain's (none in a clean run). Told once, at the end: "dpq2: ..." */
static unsigned long print_hold_lines, print_hold_overflows, print_hold_aged_drains, print_hold_inframe;

/* the held text, a line (at most 512 bytes) a write, as the game's own lines were */
void halo_dc_print_hold_drain(void)
{
	char piece[512];

	for (;;)
	{
		int length = 0;

		{
			irq_disable_scoped();
			if (print_hold_read < print_hold_length)
			{
				const char *at = print_hold + print_hold_read;
				unsigned long left = print_hold_length - print_hold_read;

				while ((unsigned long)length < left && length < (int)sizeof(piece))
					if (at[length++] == '\n')
						break;
				memcpy(piece, at, (size_t)length);
				print_hold_read += (unsigned long)length;
			}
			else
				print_hold_read = print_hold_length = 0;
		}
		if (!length)
			return;
		dcload_write_now(piece, length, 1);
	}
}

/* 1: held. 0: it did not fit (the buffer is sent, and the caller writes its own text at once) */
static int print_hold_add(const char *text, int length)
{
	{
		irq_disable_scoped();
		if (print_hold_read == print_hold_length)
			print_hold_read = print_hold_length = 0;
		else if (print_hold_read && print_hold_length + (unsigned long)length > PRINT_HOLD_SIZE)
		{
			memmove(print_hold, print_hold + print_hold_read, print_hold_length - print_hold_read);
			print_hold_length -= print_hold_read;
			print_hold_read = 0;
		}
		if (print_hold_length + (unsigned long)length <= PRINT_HOLD_SIZE)
		{
			if (print_hold_read == print_hold_length)
				print_hold_since_ms = timer_ms_gettime64();
			memcpy(print_hold + print_hold_length, text, (size_t)length);
			print_hold_length += (unsigned long)length;
			print_hold_lines++;
			return 1;
		}
	}
	print_hold_overflows++;
	halo_dc_print_hold_drain();
	return 0;
}

void halo_dc_print_hold_start(void)
{
	print_hold_on = !print_hold_ended;
}

/* the report's window opens: send what is held, and write the report's own lines at once */
void halo_dc_print_hold_release(void)
{
	print_hold_on = 0;
	halo_dc_print_hold_drain();
}

void halo_dc_print_hold_resume(void)
{
	print_hold_on = !print_hold_ended;
}

/* the bench is over, or the guard is about to say its last words: send everything, hold nothing more */
void halo_dc_print_hold_end(void)
{
	char line[160];
	int length;

	if (print_hold_ended)
		return;
	print_hold_ended = 1;
	print_hold_on = 0;
	halo_dc_print_hold_drain();
	length = snprintf(line, sizeof(line), "dpq2: held %lu writes: %lu sent by a full buffer, %lu by the guard's ageing, %lu made "
		"inside a frame\n", print_hold_lines, print_hold_overflows, print_hold_aged_drains, print_hold_inframe);
	dcload_write_now(line, length, 1);
}

int halo_dc_print_hold_is_on(void)
{
	return print_hold_on;
}

/* the guard's: text held for longer than milliseconds (the game thread is not at its report) is sent now */
void halo_dc_print_hold_aged(unsigned long milliseconds)
{
	if (print_hold_on && print_hold_read < print_hold_length && timer_ms_gettime64() - print_hold_since_ms >= milliseconds)
	{
		print_hold_aged_drains++;
		halo_dc_print_hold_drain();
	}
}
#endif

void halo_dc_dcload_write(const char *text, int length)
{
#ifdef HALO_DC_PERF_HEADLESS
	if (print_hold_on && dcload_type == DCLOAD_TYPE_IP && !irq_inside_int() && print_hold_add(text, length))
		return;
#endif
	dcload_write_now(text, length, 0);
}

static void dcload_write_now(const char *text, int length, int held)
{
#ifdef HALO_DC_PERF_HEADLESS
	if (!held && print_hold_on)
		print_hold_inframe++;
#else
	(void)held;
#endif
#if defined(HALO_DC_PROBE_WORST_LINES) || defined(HALO_DC_PARTICLE_NATIVE_AB) || defined(HALO_DC_LIGHT_VOLUME_NATIVE_AB) || \
	defined(HALO_DC_DECALS_NATIVE_AB) || defined(HALO_DC_DECALS_NATIVE_CLIP_AB) || defined(HALO_DC_MODEL_LIGHTS_REF_AB) || defined(HALO_DC_MEMSET_MOVCA_AB) || \
	defined(HALO_DC_PROBE_HITCH) || defined(HALO_DC_PROBE_N132)
	halo_dc_probe_dcload_writes++;
#endif
	if (dcload_type == DCLOAD_TYPE_IP)
	{
		if (!irq_inside_int())
		{
#ifdef HALO_DC_PROBE_HITCH
			uint64_t write_start = timer_us_gettime64();
#endif
			irq_disable_scoped();
			dcload_write(1, (const uint8_t *)text, (size_t)length);
#ifdef HALO_DC_PROBE_HITCH
			halo_dc_probe_dcload_write_us += (unsigned long)(timer_us_gettime64() - write_start);
#endif
		}
		return;
	}
	{
		char copy[300];

		if (length > (int)sizeof(copy) - 1)
			length = (int)sizeof(copy) - 1;
		memcpy(copy, text, (size_t)length);
		copy[length] = 0;
		halo_dc_screen_log_put(copy);
#ifdef HALO_DC_NO_SERIAL_DEBUG
		return;
#endif
#if defined(HALO_DC_SERIAL_PPP)
		/* (task SPP: the port is PPP's while its link is up) */
		{
			int dc_serial_ppp_owns_port(void);
			void dc_serial_ppp_log(const char *text);

			if (dc_serial_ppp_owns_port())
			{
				dc_serial_ppp_log(copy);
				return;
			}
		}
#endif
		if (!(SCIF_SCSCR2 & SCIF_TRANSMIT_ENABLE))
			return;
		for (length = 0; copy[length]; length++)
		{
			int spins = 100000;

			while ((SCIF_SCFDR2 >> 8) >= 16 && spins-- > 0);
			SCIF_SCFTDR2 = (uint8_t)copy[length];
			SCIF_SCFSR2 &= 0xff9f;
		}
	}
}

static void dcload_console_put(const char *text)
{
	static char line[512];
	static int length;

#ifdef HALO_DC_DCLOAD_QUIET
	/* (--dcload-quiet, a play test: no game line reaches dcload, each is a ~40 ms stall; the guard writes its own) */
	(void)text;
	return;
#endif
	if (dcload_type != DCLOAD_TYPE_IP || irq_inside_int())
		return;
	for (; *text; text++)
	{
		line[length++] = *text;
		if (*text == '\n' || length == (int)sizeof(line))
		{
			halo_dc_dcload_write(line, length);
			length = 0;
		}
	}
}
#endif

void halo_dc_serial_line(const char *text)
{
	halo_dc_screen_log_put(text);
#ifdef HALO_DC_DCLOAD_CONSOLE
	dcload_console_put(text);
#endif
#ifdef HALO_DC_NO_SERIAL_DEBUG
	return; /* a release build: nothing to the serial port (build.py --release-cut) */
#endif
#if defined(HALO_DC_SERIAL_PPP)
	/* (task SPP: the port is PPP's while its link is up: the line between frames for Flycast's test, else nowhere) */
	{
		int dc_serial_ppp_owns_port(void);
		void dc_serial_ppp_log(const char *text);

		if (dc_serial_ppp_owns_port())
		{
			dc_serial_ppp_log(text);
			return;
		}
	}
#endif
	if (!(SCIF_SCSCR2 & SCIF_TRANSMIT_ENABLE))
		return;
	for (; *text; text++)
	{
		int spins = 100000;

		if (*text == '\n')
		{
			while ((SCIF_SCFDR2 >> 8) >= 16 && spins-- > 0);
			SCIF_SCFTDR2 = '\r';
		}
		spins = 100000;
		while ((SCIF_SCFDR2 >> 8) >= 16 && spins-- > 0);
		SCIF_SCFTDR2 = (uint8_t)*text;
		SCIF_SCFSR2 &= 0xff9f;
	}
}

/* KOS's debug output (dbglog, printf to the console, a panic's thread list)
through the same registers, so a timed-out write cannot silence what comes
after it */
static int raw_detected(void) { return 1; }
static int raw_none(void) { return 0; }
static int raw_irq_usage(int mode) { (void)mode; return 0; }

static int raw_write_buffer(const uint8_t *data, int length, int translate)
{
	char text[2] = { 0, 0 };
	int index;

	(void)translate;
	for (index = 0; index < length; index++)
	{
		text[0] = (char)data[index];
		halo_dc_serial_line(text);
	}
	return length;
}

static int raw_read_buffer(uint8_t *data, int length)
{
	(void)data;
	(void)length;
	errno = EAGAIN;
	return -1;
}

static dbgio_handler_t raw_serial = {
	.name = "halo raw scif",
	.detected = raw_detected,
	.init = raw_none,
	.shutdown = raw_none,
	.set_irq_usage = raw_irq_usage,
	.flush = raw_none,
	.write_buffer = raw_write_buffer,
	.read_buffer = raw_read_buffer,
};

void halo_dc_raw_debug_output(void)
{
	/* the serial port at its fastest, 1,562,500 baud (the peripheral clock's
	50 MHz / 32, SCBRR2 0), from KOS's 115,200: a line is written while the
	game waits for it, about 12 ms for 140 characters at 115,200, and the
	diagnostics that come together at a busy view's first sight (draws
	refused, first drawn, the budget's level: 3 KB on the Blood Gulch
	route's red base) held its frame 230-270 ms in Flycast, 241 ms on the
	console. (dcload-serial keeps its own rate: scif_init leaves it) */
	scif_set_parameters(1562500, 1);
	scif_init();
	dbgio_add_handler(&raw_serial);
	dbgio_dev_select(raw_serial.name);
}

void halo_dc_stub(const char *name) __attribute__((noreturn));

void halo_dc_stub(const char *name)
{
	halo_dc_serial_line("halo: unimplemented: ");
	halo_dc_serial_line(name);
	halo_dc_serial_line("\n");
	for (;;)
		thd_sleep(1000);
}

/* When the game exits, KOS would return to the BIOS, which boots the disc
again with the program's data as the last run left it. Stop instead, and
say so (dreamcast/tools/boot.sh stops on it). */
static void halo_dc_exited(void)
{
#if defined(HALO_DC_DCLOAD_CONSOLE) && defined(HALO_DC_PERF_HEADLESS)
	halo_dc_print_hold_end(); /* (BM's DPQ2: any exit sends what is held first) */
#endif
	halo_dc_serial_line("halo: stop: the game exited\n");
#ifdef HALO_DC_DCLOAD_CONSOLE
	/* port: under dcload-ip, back to dcload-ip's start, which shows its address again and waits for the next program (no
	reset between runs): not by KOS's exit, which hung four times since 12-01 (EXH, dc_dcload_guard.c halo_dc_dcload_exit) */
	if (dcload_type == DCLOAD_TYPE_IP)
	{
		unsigned long dc_aica_sound_quiet_dma(void);   /* dc_aica_sound.c */
		void halo_dc_dcload_exit(int code) __attribute__((noreturn)); /* dc_dcload_guard.c */
		char line[80];

		snprintf(line, sizeof(line), "halo: stop: sound DMA quiet after %lu ms, back to dcload-ip\n",
			dc_aica_sound_quiet_dma());
		fflush(stdout);
		halo_dc_serial_line(line);
		halo_dc_dcload_exit(0);
	}
#endif
	for (;;)
		thd_sleep(1000);
}

__attribute__((constructor))
static void halo_dc_stop_at_exit(void)
{
	atexit(halo_dc_exited);
}

#ifdef HALO_DC_DCLOAD_CONSOLE
/* port: a bench that has its answer (dc_bench.c: the A/B windows done, the route's end) hands the console back
to dcload-ip: what it printed is already on the Mac (a write returns once the tool has it). Not under another loader. */
void halo_dc_dcload_finish(void)
{
	if (dcload_type != DCLOAD_TYPE_IP)
		return;
#ifdef HALO_DC_PERF_HEADLESS
	{
		void halo_dc_pvr_record_final(void); /* dc_pvr.c: the TA record, told once, not every 600 frames */

		halo_dc_print_hold_end(); /* (BM's DPQ2: what the measured frames printed, before the bench's last lines) */
		halo_dc_pvr_record_final();
	}
#endif
	halo_dc_serial_line("halo: dcload: the bench is done, back to dcload-ip\n");
	/* port: no sound DMA under way when KOS shuts the G2 bus's DMA off (dc_aica_sound.c, dc_aica_sound_quiet_dma) */
	{
		unsigned long dc_aica_sound_quiet_dma(void); /* dc_aica_sound.c */
		char line[80];

		snprintf(line, sizeof(line), "halo: dcload: sound DMA quiet after %lu ms\n", dc_aica_sound_quiet_dma());
		halo_dc_serial_line(line);
	}
	exit(0);
}
#endif

#ifdef HALO_DC_DCLOAD_STAMP
/* port: the map stamp (convert_map/stamp.py; build.py --dcload-stamp): the text of the stamp this program's maps must
carry, with a marker dcload_run.py finds in the ELF before it sends the program. */
static const char halo_dc_map_stamp[] = "HALO-MAP-STAMP:" HALO_DC_DCLOAD_STAMP;

/* a map container the game opens (dc_dcmap.c) with its stamp's eight words, or NULL when it has none: the same as this
program's, or one line naming what differs and a return to dcload-ip, so a run on maps made another way (a trim argument,
the converter, the tag cache) does not measure them. */
void halo_dc_map_stamp_check(const char *path, const unsigned long *words)
{
	static const char *const names[] = { "trim arguments", "convert arguments", "converter sources", "tag cache size",
		"container version", "script nodes" };
	char have[64], differ[160] = "";
	const char *want = halo_dc_map_stamp + sizeof("HALO-MAP-STAMP:") - 1;
	unsigned long wanted[7];
	char line[400];
	int index;

	if (words)
	{
		snprintf(have, sizeof(have), "%08lx-%08lx-%08lx-%08lx-%08lx-%08lx-%08lx", words[1], words[2], words[3], words[4],
			words[5], words[6], words[7]);
		if (!strcmp(have, want))
			return;
#ifdef HALO_DC_DCLOAD_PC_MAPS
		/* (phase MF, --dcload-pc-maps: a container from /pc is the one the test brought, made another way on purpose:
		accepted, and said; only those, every map from the disc is still checked. Not a "stamp:" line: dcload_run.py's
		guard pattern takes one for the run's failure) */
		if (!strncmp(path, "/pc/", 4))
		{
			snprintf(line, sizeof(line), "halo: dcload: %s carries map stamp %s, the program wants %s: accepted (a map "
				"from /pc only)\n", path, have, want);
			halo_dc_serial_line(line);
			return;
		}
#endif
		{
			/* (the program's stamp as words, parsed by hand: eight hex digits and a dash, seven times) */
			const char *at = want;
			int count = 0;

			while (count < 7 && *at)
			{
				unsigned long value = 0;
				int digits = 0;

				for (; digits < 8 && ((*at >= '0' && *at <= '9') || (*at >= 'a' && *at <= 'f')); digits++, at++)
					value = value << 4 | (unsigned long)(*at <= '9' ? *at - '0' : *at - 'a' + 10);
				if (digits != 8)
					break;
				wanted[count++] = value;
				if (*at == '-')
					at++;
			}
			if (count == 7)
				for (index = 0; index < 6; index++)
					if (words[2 + index] != wanted[1 + index])
					{
						strncat(differ, differ[0] ? ", " : "", sizeof(differ) - strlen(differ) - 1);
						strncat(differ, names[index], sizeof(differ) - strlen(differ) - 1);
					}
		}
	}
	else
		snprintf(have, sizeof(have), "none");
	snprintf(line, sizeof(line), "stamp: MISMATCH %s: differs in %s; the map has %s, this program wants %s: build the "
		"base disc again (dreamcast/tools/dcload_base.py)\n", path, differ[0] ? differ : "the stamp", have, want);
	halo_dc_serial_line(line);
	/* (a hard stop: back to dcload-ip; under another loader the exit's stop) */
	exit(0);
}
#endif

#ifdef HALO_DC_DCLOAD_CONSOLE
/* port: a scene's own text files from the Mac. Under dcload-ip with dc-tool-ip -m DIR, /cd/init.txt, /cd/start.txt
and /cd/input.txt are read from /pc/ (DIR) when it holds them, so one dev disc (an internal note, disc 235: the maps)
serves every scene whose maps match it: the scene's init and start files come with the ELF. */
const char *halo_dc_scene_file(const char *path)
{
	static char override[64];
	const char *name;
	FILE *file;
	int index;

	if (dcload_type != DCLOAD_TYPE_IP || strncmp(path, "/cd/", 4))
		return path;
	name = path + 4;
#ifdef HALO_DC_DCLOAD_PC_MAPS
	/* port: phase MF (build.py --dcload-pc-maps, a test build's only): a map file in /pc/maps/ (the program's folder on
	the Mac) in place of the disc's, the map and its container alike, so a converter A/B on one map needs no disc. Said
	once a file; halo_dc_map_stamp_check accepts its container's stamp (a map from /pc only) */
	if (!strncasecmp(name, "maps/", 5) && strlen(name) < sizeof(override) - 8)
	{
		static char said[8][24];

		snprintf(override, sizeof(override), "/pc/maps/%s", name + 5);
		for (index = 9; override[index]; index++)
			if (override[index] >= 'A' && override[index] <= 'Z')
				override[index] = (char)(override[index] | 0x20);
		file = fopen(override, "rb");
		if (!file)
			return path;
		fclose(file);
		for (index = 0; index < 8 && said[index][0] && strcmp(said[index], override + 9); index++)
			;
		if (index < 8 && !said[index][0])
		{
			snprintf(said[index], sizeof(said[index]), "%s", override + 9);
			printf("halo: dcload: %s from the Mac (/pc), not the disc (--dcload-pc-maps)\n", override + 4);
		}
		return override;
	}
#endif
	/* (the disc's names are upper case: the platform layer resolves them as found) */
	if (strcasecmp(name, "init.txt") && strcasecmp(name, "start.txt") && strcasecmp(name, "input.txt") && strcasecmp(name, "hangtest.txt") &&
		strcasecmp(name, "network.txt") && strcasecmp(name, "maps_hash.txt"))
		return path;
	snprintf(override, sizeof(override), "/pc/%s", name);
	for (index = 4; override[index]; index++)
		if (override[index] >= 'A' && override[index] <= 'Z')
			override[index] = (char)(override[index] | 0x20);
	file = fopen(override, "r");
	if (!file)
		return path;
	fclose(file);
	return override;
}
#endif
