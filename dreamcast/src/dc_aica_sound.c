/*
DC_AICA_SOUND.C

The game's DirectSound voices on the AICA's 64 hardware channels
(dc_aica_sound.h; the log, the project log, "Audio on the AICA"), as dca3 plays GTA III's
(an internal note, section 5). The AICA decodes, resamples, sets each
channel's volume and pan and mixes them; the SH-4 only copies frames into
sound RAM and reads back how far each channel has played.

	- Each hardware channel owns a ring of DC_AICA_RING_BYTES in sound RAM,
	  which it plays looping from key-on. A mono voice plays on one channel,
	  a stereo voice on two, panned hard left and right.
	- A ring's format is its voice's, chosen at key-on from its first
	  packet: a converted sound's (the map converter's sounds plug-in,
	  FORMAT.md "SNDS"), nearly always the AICA's 4-bit ADPCM, which goes
	  into the ring as the sound cache holds it, by the store queues, with no
	  decoding; or 16-bit PCM, which dsound_sdl.c decoded from the Xbox's
	  ADPCM when the game submitted it (the fallback). PCM after ADPCM (a
	  piece whose blob is not in the sound cache) is encoded to ADPCM on the
	  SH-4 and goes on in the ring (ring_write_encoded); any other packet of
	  the other kind waits for the ring to play out, and the voice starts
	  again in its format.
	- Every update (the sound thread's, about every 10 ms) reads a channel's
	  position, counts the frames played since the last, moves the voice's
	  play cursor on by those that were its own (so dsound_sdl.c finishes its
	  packets as they are heard, and the game completes them from
	  DirectSoundDoWork), and writes the frames that follow its cursor into
	  the ring, up to DC_AICA_LEAD_FRAMES ahead of the position. Past the
	  voice's last frame the ring is written with silence; when more come
	  they go on where the frames left off if the AICA has not reached there,
	  else DC_AICA_GUARD_US ahead of it. A voice played out with nothing
	  queued gives its channels back.
	- ADPCM is a stream: the AICA decodes each nibble from the state the last
	  left (the long-stream mode carries it round the ring). The converter
	  encodes a chain of permutations (the music's pieces) as one stream, so
	  a piece that follows its predecessor goes on as it is; it records the
	  decoder's state every 1024 frames of a sound and at its end, and the
	  quant path to each. Where a sound follows something else (a loop
	  starting over, a sound after silence, a voice started part way into a
	  sound, at the next such frame), a bridge of 64 or 128 frames of the
	  SH-4's own nibbles takes the decoder from the state it is in to the
	  state the sound's data begins from: quant down to 127 while previous
	  moves towards the target, then up along the path, which ends with quant
	  exactly the target's and previous within a step of it (bridge_write).
	  Silence after the data is a bridge to 0, then a pattern that holds.
	  Where the state is not known, the voice starts again.
	- Volume, pan and frequency are the AICA's own: the voice's gains
	  (dsound_sdl.c voice_gains, its 3D maths, worked out once a voice an
	  update) become a channel volume and a pan of 3 dB steps, sent when they
	  change. A stereo voice placed in the world keeps its channels' gains but
	  not the software mixer's narrowing of the image. There is no reverb.
	- The budget: a voice that wants channels and has none gets free ones in
	  order of priority, its louder gain, 2D voices (the music, the
	  interface) over 3D ones; failing that it takes those of the quietest
	  voice playing if it is louder by DC_AICA_STEAL_MARGIN. A voice without
	  channels (inaudible, outranked, or paused) is moved on by the clock, so
	  its packets still complete in time.
*/

#include "dc_aica_sound.h"
#include "dc_bench.h"

#include <kos.h>
#include <dc/g2bus.h>
#include <kos/cache.h>
#include <dc/spu.h>
#include <dc/sound/sound.h>
#include <dc/sound/aica_comm.h>
#include <malloc.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef HALO_DC_SAMPLE_PROFILE
struct dc_aica_traffic dc_aica_traffic;
#define TRAFFIC(field, amount) (dc_aica_traffic.field += (amount))
#else
#define TRAFFIC(field, amount) ((void)0)
#endif

#ifdef HALO_DC_PROBE_N145_COUNT
#include "dc_n145.h"
unsigned long dc_n145[N145_COUNT];
#define N145(field, amount) (dc_n145[field] += (amount))

void dc_n145_print(void)
{
	static const char *const names[N145_COUNT] = {
		"ticks", "kept_signal", "kept_close", "kept_close_final", "updates", "streams", "idle", "gains", "gains_3d", "gains_stereo",
		"gains_key_same", "gains_out_same", "voice_updates", "quant_same", "hardware", "feed_idle", "feed_work",
		"commands", "bridges", "bridge_frames", "bridge_diffs", "settles", "advances", "update_us", "frames", "sounds",
		"audible_3d", "obstructions", "obstruction_hits", "rays", "looping", "channels_busy", "render_us" };
	int index;

	printf("n145:");
	for (index = 0; index < N145_COUNT; index++)
		printf(" %s=%lu", names[index], dc_n145[index]);
	printf("\n");
}
#else
#define N145(field, amount) ((void)0)
#endif

typedef char dc_aica_blob_size_assert[sizeof(struct dc_aica_blob) == 64 ? 1 : -1];
typedef char dc_aica_seek_size_assert[sizeof(struct dc_aica_seek) == 12 ? 1 : -1];

#define DC_AICA_CHANNELS 64
/* a channel's ring: 16 KB of sound RAM, 64 of them 1 MB of the 2 MB. 8,192
frames of 16-bit PCM (186 ms at 44.1 kHz), 32,768 of ADPCM (743 ms) */
#define DC_AICA_RING_BYTES 16384
/* frames written ahead of a channel's position: 163 ms at 44.1 kHz, what a
16-bit ring less an eighth holds (an ADPCM ring holds four times that: its
whole was written at a start, data and silence, 14 KB a channel through the
G2 bus; 2026-10-20) */
#define DC_AICA_LEAD_FRAMES 7168
/* how far ahead of a channel's position (microseconds) frames are written
where it is still to play them: past the update's own transfers, which land
before the next. It was 512 frames (12 ms at 44.1 kHz, 23 at 22 kHz),
the silence a voice that ran dry left before it went on: the console's
skips at the ambience's chain ends, where the game hands over the next
piece some ms before the last runs out (2026-10-24) */
#define DC_AICA_GUARD_US 4000
/* frames are written in units of 32 bytes, the store queues' */
#define DC_AICA_UNIT_BYTES 32
#define DC_AICA_STAGE_FRAMES 1024
/* a voice takes a playing voice's channels when its priority (a gain of 0
to 255, plus 256 for a 2D voice) is higher by this much */
#define DC_AICA_STEAL_MARGIN 24
#define DC_AICA_MAXIMUM_CANDIDATES 128
/* the AICA driver's channel records in sound RAM (KOS's aica_cmd_iface.h
AICA_CHANNEL, as snd_get_pos reads them) */
#define DC_AICA_CHANNEL_RECORD(channel) (0x20000 + (channel) * sizeof(aica_channel_t))
/* -DDC_AICA_TRACE logs each voice's starts, underruns, bridges and running
dry */
/* how often the activity line is printed */
#define DC_AICA_REPORT_MICROSECONDS 10000000ULL

/* the ADPCM decoder (aica_adpcm.py; Flycast's sgc_if.cpp DecodeADPCM) */
#define ADPCM_QUANT_MINIMUM 127
#define ADPCM_QUANT_MAXIMUM 24576
#define ADPCM_BRIDGE_UNIT 64
#define ADPCM_BRIDGE_MAXIMUM 128
#define ADPCM_HOLD_BYTE 0x80 /* +, then - the least step: previous stays */

/* port: phase SD (an internal note; build.py --no-sound-drift-carry bisects): a bridge's
residual (voice->drift) carried into what follows it on the channel, so the decoder's previous never strays more than
one bridge's from where the SH-4 holds it. The bridges' sum was the playtest 286's sound "distorted progressively
until very staticky" over a match */
#ifdef HALO_DC_SOUND_DRIFT_OFF
#define SOUND_CARRY 0
#else
#define SOUND_CARRY 1
#endif
/* (the 10 s report's: the largest |drift| on a busy channel, and the largest bridge residual since the last) */
static int drift_residual_most;

/* port: phase SD (build.py --no-sound-cursor-keep bisects): a channel position that steps past the most the AICA can
have played since the last one taken is refused: the voice's cursor stays on that one (play's place in the ring is
always the AICA's last position taken), and the next good one moves it on by what was really played. Before SD the
step was clamped and the position taken, so every misread left the cursor off the AICA's for as long as the channel
stayed keyed on (a whole match for an ambience), more with each: the console's channel monitor misreads (A2's listen
test, 2026-11-12) and Flycast's never does */
#ifdef HALO_DC_SOUND_CURSOR_CLAMP
#define SOUND_CURSOR_KEEP 0
#else
#define SOUND_CURSOR_KEEP 1
#endif
unsigned long dc_aica_positions_refused;
/* port: phase SD: the most uncorrected decoder drift of an ADPCM channel held now, and the most seen since boot, at each
report (the bench line's sound_drift and sound_drift_peak: a headless run's reading of D215) */
int dc_aica_drift_now, dc_aica_drift_peak;

/* port: phase SD (build.py --no-sound-edge-guard bisects): an ADPCM voice's next frames not run on from data_end
(the next piece of a sound, or PCM encoded on from it) when data_end is under the guard ahead of the AICA's position:
the position is read before the update and the writes land after it, so the AICA may already be in the settling unit
after data_end, its decoder off from the state the frames are written from, for as long as the channel stays keyed
on. They join from the hold after it instead (or the voice plays out and joins late), as a sound that follows another
does: every other join waits for the guard. dc_aica_edges counts them, on or off (the bench line's sound_edges) */
#ifdef HALO_DC_SOUND_EDGE_OFF
#define SOUND_EDGE_GUARD 0
#else
#define SOUND_EDGE_GUARD 1
#endif
unsigned long dc_aica_edges;
/* (PROBE, build.py --probe-define HALO_DC_PROBE_SOUND_MISREAD: in Flycast, whose registers never misread, one
channel's position every 100 updates (2 s) read as the channel's before it (channel 63's for 0), as the console's
channel monitor misread: the channel selected before) */
#ifdef HALO_DC_PROBE_SOUND_MISREAD
static unsigned long misread_updates;
#endif

/* feed results */
enum
{
	FEED_OK,
	FEED_RESTART, /* played out, and what follows needs the voice keyed on again */
};

static struct
{
	int initialized;
	dc_aica_span_function span;
	dc_aica_advance_function advance;
	int channel_total;
	uint32_t rings[DC_AICA_CHANNELS];
	struct dc_aica_voice *owners[DC_AICA_CHANNELS];
	/* the channels owned, and the most since the last report (N41: the
	sound cache and the rings share sound RAM) */
	int busy, busy_peak;

	/* this update's: when it began, how long since the last, and the voices
	that want channels */
	unsigned long long now, last;
	unsigned long elapsed;
	struct dc_aica_voice *candidates[DC_AICA_MAXIMUM_CANDIDATES];
	int candidate_count;

	/* the activity line's */
	unsigned long long reported;
	unsigned long frames_written, adpcm_frames, starts, steals, restarts, bridges, encoded, peak;
	int waiting;
} aica;

/* the frames being written, one buffer a channel (and 64 bytes over: a
blob's frames read from sound RAM from the 32-byte line before them, and
each buffer on a line of its own, for the DMA: sound_stage) */
static short stage[2][DC_AICA_STAGE_FRAMES + 32] __attribute__((aligned(32)));
/* a bridge's nibbles */
static unsigned char bridge_stage[ADPCM_BRIDGE_MAXIMUM / 2] __attribute__((aligned(32)));

/* ---------- formats */

static unsigned long ring_frames_of(int format)
{
	return format == DC_AICA_FORMAT_ADPCM ? DC_AICA_RING_BYTES * 2 :
		format == DC_AICA_FORMAT_PCM8 ? DC_AICA_RING_BYTES : DC_AICA_RING_BYTES / 2;
}

/* the ring offset in bytes of frame position */
static unsigned long ring_byte(const struct dc_aica_voice *voice, unsigned long position)
{
	unsigned long frame = position & (voice->ring_frames - 1);

	return voice->format == DC_AICA_FORMAT_ADPCM ? frame / 2 :
		voice->format == DC_AICA_FORMAT_PCM8 ? frame : frame * 2;
}

static unsigned long align_up(const struct dc_aica_voice *voice, unsigned long value)
{
	return (value + voice->unit - 1) & ~(voice->unit - 1);
}

static unsigned long align_down(const struct dc_aica_voice *voice, unsigned long value)
{
	return value & ~(voice->unit - 1);
}

/* frames written ahead of a channel's position: the ring, less room for the
position's lag (the AICA driver reads the channels' positions every 2.3 ms)
and for the sound thread being late */
/* --sound-ab (build.py): every 30 s the sound runs as before phase 4 (the
ring less an eighth ahead, a voice fed every update, the store queues
only, nothing queued past the lock) and then as now, the perf overlay
saying which ('a' now, 'b' before), so a listener tells whether a pop is
phase 4's or older (2026-10-23) */
int dc_aica_legacy;

static unsigned long lead_of(const struct dc_aica_voice *voice)
{
	unsigned long most = voice->ring_frames - voice->ring_frames / 8;

	if (dc_aica_legacy)
		return most;
	return most < DC_AICA_LEAD_FRAMES ? most : DC_AICA_LEAD_FRAMES;
}

/* port: phase N50's K (build.py --sound-long-lead, or the A/B window of --sound-items-ab): an ADPCM voice's
data written up to the ring less an eighth ahead (28,672 frames: its ring holds four times the PCM's), where
today's lead is DC_AICA_LEAD_FRAMES (7,168, 163 ms at 44.1 kHz): a sound of up to 650 ms at 22 kHz is one
write (a refill every 650 ms where it was every 163, each with its settling unit and its DMA wake). The
silence after the data goes up to today's lead only, so a short sound is not followed by more of it than
before. The frames are the same and at the same places in the ring: the ring less an eighth is what the
position's lag and a late update left room for before phase 4 (the legacy mode of --sound-ab) */
#if defined(HALO_DC_SOUND_LONG_LEAD)
#define SOUND_LONG_LEAD 1
#elif defined(HALO_DC_PROBE_N162)
#define SOUND_LONG_LEAD DC_N162(DC_N162_LONG_LEAD) /* (PROBE N162's window) */
#elif defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_LONG_LEAD (DC_AB3(DC_AB3_SOUND_LONG_LEAD) != 0)
#else
#define SOUND_LONG_LEAD 0
#endif

/* port: N97's probe (build.py --sound-ceiling-ab, never a play build): in its "ck" and "k2" windows every voice is
moved on by the clock with no channel, as a voice outranked is: no key-on, feeding, position read or command, so the
sound is silent. What is left is what the SH-4 would still do under an ARM7 driver (the walk, the gains, the packets
completed): the A/B's difference is the most such a driver could take off the SH-4. Read once an update */
#if defined(HALO_DC_SOUND_CEILING_AB)
static int sound_clock_only;
#define SOUND_CLOCK_ONLY sound_clock_only
#else
#define SOUND_CLOCK_ONLY 0
#endif

static unsigned long data_lead_of(const struct dc_aica_voice *voice)
{
	if (SOUND_LONG_LEAD && !dc_aica_legacy && voice->format == DC_AICA_FORMAT_ADPCM)
		return voice->ring_frames - voice->ring_frames / 8;
	return lead_of(voice);
}

/* ---------- the sound cache in sound RAM

port: the game's sound cache (physical_memory_map.c, xbox_sound_cache.c)
is in sound RAM, not main memory (an internal note, "The campaign's
heap"): dc_aica_sound_cache_allocate's, an address the game keeps as the
cache's base (SPU_RAM_UNCACHED_BASE + its offset), into which the cache
file's reads go through main memory (xbox_files.c read_at). The game itself
reads nothing of it: its packets' converted blobs are the AICA's, and the
Xbox's samples are copied out to be decoded (dsound_sdl.c). The voices hold
a copy of a blob's header in main memory, one for each of the cache's 4 KB
pages, where its blocks begin; its frames and seek states are read from
sound RAM. Should sound RAM have no room the cache is in main memory, as
before, and read in place. */
#define SOUND_CACHE_PAGE_BITS 12

struct blob_copy
{
	struct dc_aica_blob header;
	/* the blob: in sound RAM (SPU_RAM_UNCACHED_BASE + its offset), or in
	main memory */
	uintptr_t address;
};

static struct
{
	uintptr_t base;
	unsigned long size;
	int in_sound_ram;
	struct blob_copy *copies;
	/* the activity line's: bytes written into it (the cache file's reads)
	and read from it (frames, headers, seek states), and the time each took */
	unsigned long written, write_us, read, read_us;
} sound_cache;

static int sound_ram_address(uintptr_t address)
{
	return address >= SPU_RAM_UNCACHED_BASE && address < SPU_RAM_UNCACHED_BASE + SPU_RAM_SIZE_8MB;
}

/* ---------- the G2 bus's DMA

A transfer this long goes by the G2 bus's DMA (KOS's channel 0, the
AICA's): the sound thread sleeps while it runs, and the game's thread runs.
By the store queues (writes) or word by word (reads) the CPU did the
moving, and the store queues held the bus with interrupts off (spu.c's
g2_lock) and the store queues' mutex, which the game's direct draws to the
TA take too (dc_pvr.c). Every DMA_VERIFY_EVERY-th read by DMA is read
again word by word: if they differ, reads go back to words for good and
dc_aica_dma_reads_failed says so (the perf overlay's last line). */
#define DMA_MINIMUM_BYTES 512
#define DMA_VERIFY_EVERY 16

int dc_aica_dma_reads_failed;

/* port: the exit's quiet sound DMA (2026-11-30, the maintainer; four consoles lost on the way back to dcload-ip since 11-27, every
one after "the game exited"): a program that leaves while the sound thread's G2 DMA runs has KOS's shutdown turn that DMA
off part-way (g2_dma_shutdown), and the broadband adapter dcload-ip answers on is on the same G2 bus. Every sound DMA goes
through these two calls: none starts once dc_aica_sound_quiet_dma has been asked, and it waits for the ones under way (each
is a blocking transfer, so its call returns only when the DMA is done). A refused DMA falls back to the CPU's copy, as a
refused DMA always has. The same bytes reach the same places */
static volatile int dma_quiet, dma_busy;

static int dma_enter(void)
{
	int state = irq_disable(), go = !dma_quiet;

	if (go)
		dma_busy++;
	irq_restore(state);
	return go;
}

static void dma_leave(void)
{
	int state = irq_disable();

	dma_busy--;
	irq_restore(state);
}

unsigned long dc_aica_sound_quiet_dma(void)
{
	unsigned long waited = 0;
	int state = irq_disable();

	dma_quiet = 1;
	irq_restore(state);
	while (dma_busy && waited < 500)
	{
		thd_sleep(1);
		waited++;
	}
	return waited;
}

static int spu_dma_quiet(void *source, uintptr_t offset, unsigned long bytes)
{
	int result;

	if (!dma_enter())
		return -1;
	result = spu_dma_transfer(source, offset, bytes, 1, NULL, NULL);
	dma_leave();
	return result;
}
/* what could be heard, in every build (the perf overlay's third line): a
ring run dry before its next frames came, a voice keyed on again (since
boot), and the longest time between two updates (microseconds; the bench
sets it back each line) */
unsigned long dc_aica_underruns, dc_aica_restarts, dc_aica_gap_most_us, dc_aica_late;
struct dc_aica_underrun dc_aica_last_underrun;
unsigned long dc_aica_read_wait_most_ms, dc_aica_read_most_ms;
static unsigned long dma_reads;
static unsigned char *dma_check; /* (from the heap, at the first check) */

/* bytes of main memory at source to sound RAM's offset */
static void sound_ram_write(uintptr_t offset, const void *source, unsigned long bytes)
{
	if (!dc_aica_legacy && bytes >= DMA_MINIMUM_BYTES && !((uintptr_t)source & 31) && !(offset & 31) &&
		!(bytes & 31))
	{
		unsigned long long asleep = timer_us_gettime64();
		int moved;

		/* (the source's lines written back: the DMA reads memory, not the cache) */
		dcache_wback_range((uintptr_t)source, bytes);
		moved = spu_dma_quiet((void *)source, offset, bytes) >= 0;
		dc_bench_leave_out(DC_BENCH_AUDIO, (unsigned long)(timer_us_gettime64() - asleep));
		if (moved)
		{
			TRAFFIC(dma_bytes, bytes);
			return;
		}
	}
	spu_memload_sq(offset, source, bytes);
}

/* bytes of sound RAM at offset set to pattern (a word, repeated): by DMA
from a buffer of it when long, as the rings' silence is (each voice's end
wrote up to its lead of it, more bytes than its sound while firing on the
console, 2026-10-20) */
#define FILL_BUFFER_BYTES 2048

static void sound_ram_fill(uintptr_t offset, uint32_t pattern, unsigned long bytes)
{
	/* (a buffer of each pattern the rings use: ADPCM's hold, PCM's zero) */
	static uint32_t *buffers[2], patterns[2];
	int which = pattern == patterns[1] && buffers[1] ? 1 : 0;

	if (!dc_aica_legacy && bytes >= DMA_MINIMUM_BYTES && !(offset & 31) && !(bytes & 31))
	{
		if (!buffers[which] || patterns[which] != pattern)
		{
			which = !buffers[0] || patterns[0] == pattern ? 0 : 1;
			if (!buffers[which])
				buffers[which] = memalign(32, FILL_BUFFER_BYTES);
			if (buffers[which])
			{
				unsigned long index;

				for (index = 0; index < FILL_BUFFER_BYTES / 4; index++)
					buffers[which][index] = pattern;
				patterns[which] = pattern;
			}
		}
		if (buffers[which] && patterns[which] == pattern)
		{
			while (bytes)
			{
				unsigned long piece = bytes < FILL_BUFFER_BYTES ? bytes : FILL_BUFFER_BYTES;

				sound_ram_write(offset, buffers[which], piece);
				offset += piece;
				bytes -= piece;
			}
			return;
		}
	}
	spu_memset_sq(offset, pattern, bytes);
}

/* ---------- phase A2: our driver on the ARM7 (an internal note)

port: build.py --sound-arm7 (or the A/B windows of --sound-arm7-ab): our own AICA driver (dreamcast/arm/halo_aica.c)
in place of KOS's. It is KOS's driver plus an op queue. Each update's ring writes and channel commands become ops,
in the order this file makes them, written to the queue as one store-queue burst where today's transfers are made
(dc_aica_update_transfer); the ARM does them inside sound RAM, so a sound's frames are copied from the sound cache to
the ring there, not read into main memory and written back across the G2 bus. Every decision is this file's as
before, so the same bytes reach the same places in the same order (a channel is keyed on after its ring is written;
later writes win). The channels' positions are one block the ARM keeps, read once an update. Which path an update
takes is read at its beginning */
#if defined(HALO_DC_SOUND_ARM7) || defined(HALO_DC_SOUND_ARM7_AB)
#define ARM7_BUILT 1
#include "dc_aica_arm.h"
#ifdef HALO_DC_SOUND_ARM7_DIAG
#include "../arm/halo_aica_drv_diag.h"
#else
#include "../arm/halo_aica_drv.h"
#endif

#if defined(HALO_DC_SOUND_ARM7) && defined(HALO_DC_SOUND_ARM7_KOS_PATH)
/* (the diagnostic's twin, build.py --sound-arm7-kos-path: our driver loaded, today's path on it: KOS's commands,
the rings written by the SH-4) */
#define ARM7_WANTED 0
#elif defined(HALO_DC_SOUND_ARM7)
#define ARM7_WANTED 1
#else
#define ARM7_WANTED (DC_AB3(DC_AB3_SOUND_ARM7) != 0)
#endif

/* this update's path (ops), the last update's, and whether the driver answered at load */
static int arm7, arm7_was, arm7_ready;
#define ARM7 arm7
/* the sound thread holds the mutex from an update's beginning to its transfer (as KOS's queue_proc_mutex); a
command from another thread (a voice the game stops) takes it, adds its op and writes the batch */
static mutex_t arm7_mutex = MUTEX_INITIALIZER;
static kthread_t *arm7_sound_thread;
static int arm7_held;
#define ARM7_BATCH_BYTES 8192
static uint32_t arm7_batch[ARM7_BATCH_BYTES / 4] __attribute__((aligned(32)));
static unsigned long arm7_batch_bytes;
static uint32_t arm7_head;
/* each channel's last START's number, and the number its voice reads its position under (ARM7_ANY: keyed on by
KOS's commands, the A/B's other side) */
#define ARM7_ANY 0xFFFFFFFFu
static uint32_t arm7_numbers[DC_AICA_CHANNELS], arm7_expect[DC_AICA_CHANNELS];
static uint32_t arm7_positions[DC_AICA_CHANNELS] __attribute__((aligned(32)));
/* (the A/B's aica-arm line: batches written and waits for room in the queue) */
unsigned long dc_aica_arm_batches, dc_aica_arm_waits;

#define ARM7_CONTROL(word) (SPU_RAM_UNCACHED_BASE + DC_AICA_ARM_CONTROL + (word) * 4)

/* our driver in place of KOS's (snd_init loaded KOS's and set snd_mem up from 0x30000, which ours leaves alone);
KOS's again if it does not answer */
static void arm7_load(void)
{
	uint32_t magic = 0;
	int tries, channel;

	spu_disable();
	spu_memset_sq(0, 0, DC_AICA_ARM_QUEUE_END);
	spu_memload_sq(0, halo_aica_drv, HALO_AICA_DRV_BYTES);
	spu_enable();
	for (tries = 0; tries < 100 && magic != DC_AICA_ARM_MAGIC; tries++)
	{
		thd_sleep(1);
		magic = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_MAGIC));
	}
	for (channel = 0; channel < DC_AICA_CHANNELS; channel++)
		arm7_expect[channel] = ARM7_ANY;
	if (magic == DC_AICA_ARM_MAGIC && g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_VERSION)) == DC_AICA_ARM_VERSION)
	{
		arm7_ready = 1;
		printf("aica: A2's driver runs on the ARM7 (%d bytes)\n", HALO_AICA_DRV_BYTES);
		return;
	}
	printf("aica: A2's driver did not answer (%08lx): KOS's driver again, and A2 off\n", (unsigned long)magic);
	snd_shutdown();
	snd_init();
}

static int arm7_snd_init(void)
{
	static int loaded;
	int result = snd_init();

	if (result >= 0 && !loaded)
	{
		loaded = 1;
		arm7_load();
	}
	return result;
}
#define SND_INIT() arm7_snd_init()

/* whether bytes fit at the queue's head, in one piece, with the head not reaching the tail */
static int arm7_room(uint32_t head, uint32_t tail, unsigned long bytes)
{
	if (tail > head)
		return tail - head > bytes;
	if (head + bytes > DC_AICA_ARM_QUEUE_BYTES)
		return 0;
	return head + bytes < DC_AICA_ARM_QUEUE_BYTES || tail != 0;
}

/* whether the queue may go on from its start, the rest skipped by a WRAP at the head: the ARM done with what is at
the start, bytes of it (or the queue empty) */
static int arm7_wrap_room(uint32_t head, uint32_t tail, unsigned long bytes)
{
	return tail == head || (tail <= head && tail > bytes);
}

/* a wait's turn: thd_pass for its first 2 ms, then a sleep. (The sound thread runs above the game's priority, and
KOS's thd_pass picks it again at once: a wait on an ARM that had stopped would starve the game thread, so past 2 ms
it sleeps) */
/* (PROBE N162: AW's switch from awgp-wait-glyphs-bd2027, 230522c7, by window: the pass left out, the wait asleep
from its first turn) */
#ifdef HALO_DC_PROBE_N162
#define ARM7_WAIT_SLEEP DC_N162(DC_N162_ARM7_SLEEP)
#else
#define ARM7_WAIT_SLEEP 0
#endif
static void arm7_yield(unsigned long long since)
{
	if (ARM7_WAIT_SLEEP || timer_us_gettime64() - since > 2000)
	{
		/* (phase BM's AWB, tooling: the sleep is not the sound thread's work, as the DMA waits above are not; the game thread
		runs through it. The bench counted it as sound: N150, the sound line over-read by 8-10 ms in 9-14% of the 4-view fight's
		frames and the other lines under-read by as much. Nothing else changes) */
		unsigned long long asleep = timer_us_gettime64();

		thd_sleep(1);
		if (thd_get_current() == arm7_sound_thread) /* (the timer is the sound thread's: a flush from the game thread, a voice it stops, is not) */
			dc_bench_leave_out(DC_BENCH_AUDIO, (unsigned long)(timer_us_gettime64() - asleep));
	}
	else
		thd_pass();
}

static void arm7_wait(int wrap, unsigned long bytes)
{
	unsigned long long waited = 0;

	for (;;)
	{
		uint32_t tail = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_TAIL));

		if (wrap ? arm7_wrap_room(arm7_head, tail, bytes) : arm7_room(arm7_head, tail, bytes))
			return;
		if (!waited)
		{
			waited = timer_us_gettime64();
			dc_aica_arm_waits++;
		}
		else if (timer_us_gettime64() - waited > 500000)
		{
			printf("aica: A2's queue has not moved in 500 ms (head %lu, tail %lu)\n", (unsigned long)arm7_head,
				(unsigned long)tail);
			waited = timer_us_gettime64();
		}
		arm7_yield(waited);
	}
}

#ifdef HALO_DC_SOUND_ARM7_CHECK
static void arm7_check(const uint32_t *ops, unsigned long bytes);
#endif

#ifdef HALO_DC_SOUND_ARM7_DIAG
/* port: build.py --sound-arm7-diag (a console diagnostic, never a default): the ops the ARM has yet to do are
counted (every op it steps over, pads and wraps too, as its OPS counter counts them), the last COPYs' sources kept
with their op's number, and a write to the sound cache over a source the ARM has yet to copy said ("a2-diag:
RACE"): the cache's loads are not ordered with the queue */
#define ARM7_DIAG_COPIES 512
static struct
{
	uint32_t source, bytes, op, ring;
} arm7_diag_copies[ARM7_DIAG_COPIES];
static volatile unsigned long arm7_diag_copy_count;
static volatile uint32_t arm7_diag_ops;
static unsigned long arm7_diag_races, arm7_diag_cache_writes, arm7_diag_cache_writes_pending;

static void arm7_diag_flushed(const uint32_t *ops, unsigned long bytes, int wrapped)
{
	unsigned long at, words = bytes / 4;

	if (wrapped)
		arm7_diag_ops++; /* (the WRAP: the ARM goes to the queue's start from it, its pads not stepped over) */
	for (at = 0; at < words; at += DC_AICA_ARM_OP_WORDS(ops[at]) ? DC_AICA_ARM_OP_WORDS(ops[at]) : 1)
	{
		if (DC_AICA_ARM_OP_KIND(ops[at]) == DC_AICA_ARM_COPY)
		{
			unsigned long slot = arm7_diag_copy_count % ARM7_DIAG_COPIES;

			arm7_diag_copies[slot].source = ops[at + 2];
			arm7_diag_copies[slot].bytes = ops[at + 3];
			arm7_diag_copies[slot].ring = ops[at + 1];
			arm7_diag_copies[slot].op = arm7_diag_ops;
			arm7_diag_copy_count++;
		}
		arm7_diag_ops++;
	}
}

/* a write to the sound cache (any thread): over a COPY's source the ARM has yet to do? */
static void arm7_diag_cache_write(uint32_t offset, unsigned long bytes)
{
	uint32_t done, flushed = arm7_diag_ops;
	unsigned long count = arm7_diag_copy_count, index, first;

	if (!arm7_ready)
		return;
	done = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_OPS));
	arm7_diag_cache_writes++;
	if (done == flushed)
		return;
	arm7_diag_cache_writes_pending++;
	first = count > ARM7_DIAG_COPIES ? count - ARM7_DIAG_COPIES : 0;
	for (index = count; index-- > first;)
	{
		unsigned long slot = index % ARM7_DIAG_COPIES;

		if ((int32_t)(arm7_diag_copies[slot].op - done) < 0)
			break; /* (done, and every one before it) */
		if (arm7_diag_copies[slot].source < offset + bytes && offset < arm7_diag_copies[slot].source +
			arm7_diag_copies[slot].bytes)
		{
			arm7_diag_races++;
			printf("a2-diag: RACE ms=%lu cache write %lu+%lu over a COPY not yet done: src %lu+%lu to %lu, op %lu, "
				"ARM at op %lu of %lu (races %lu)\n", (unsigned long)timer_ms_gettime64(), (unsigned long)offset, bytes,
				(unsigned long)arm7_diag_copies[slot].source, (unsigned long)arm7_diag_copies[slot].bytes,
				(unsigned long)arm7_diag_copies[slot].ring, (unsigned long)arm7_diag_copies[slot].op,
				(unsigned long)done, (unsigned long)flushed, arm7_diag_races);
			return;
		}
	}
}

/* the ARM's events since the last call, printed (from the update, every 100 ms) */
static void arm7_diag_print(void)
{
	static uint32_t read;
	static unsigned long long last, last_counts;
	unsigned long long now = timer_ms_gettime64();
	uint32_t head, clock, late, near, short_bad, long_bad;
	static const char *const kinds[] = { "?", "START", "STOP", "LATE", "NEAR" };

	if (now - last < 100)
		return;
	last = now;
	head = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_LOG_HEAD));
	if (head == read && now - last_counts < 2000)
		return;
	last_counts = now;
	clock = g2_read_32(SPU_RAM_UNCACHED_BASE + DC_AICA_ARM_KOS_CLOCK);
	late = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_LATE));
	near = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_NEAR));
	short_bad = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_SHORT_BAD));
	long_bad = g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_LONG_BAD));
	printf("a2-diag: ms=%lu arm_ticks=%lu events=%lu late=%lu near=%lu races=%lu cache_writes=%lu with_ops_queued=%lu "
		"short_reads_bad=%lu long_reads_bad=%lu\n", (unsigned long)now, (unsigned long)clock, (unsigned long)head,
		(unsigned long)late, (unsigned long)near, arm7_diag_races, arm7_diag_cache_writes, arm7_diag_cache_writes_pending,
		(unsigned long)short_bad, (unsigned long)long_bad);
	if (head - read > DC_AICA_ARM_LOG_ENTRIES)
	{
		printf("a2-diag: %lu events lost\n", (unsigned long)(head - read - DC_AICA_ARM_LOG_ENTRIES));
		read = head - DC_AICA_ARM_LOG_ENTRIES;
	}
	for (; read != head; read++)
	{
		uint32_t entry[8] __attribute__((aligned(32)));
		uint32_t kind, ch;

		spu_memread(entry, DC_AICA_ARM_LOG + (read & (DC_AICA_ARM_LOG_ENTRIES - 1)) * 32, sizeof(entry));
		kind = entry[1] & 0xFF;
		ch = entry[1] >> 8 & 63;
		if (kind == DC_AICA_ARM_LOG_START)
			printf("a2-diag: t=%lu START ch=%lu base=%lu type=%lu loop=%lu loopend=%lu pitch=%04lx vol=%lu pan=%02lx "
				"reg0=%04lx\n", (unsigned long)entry[0], (unsigned long)ch, (unsigned long)entry[2],
				(unsigned long)(entry[3] & 0xFF), (unsigned long)(entry[3] >> 8 & 0xFF), (unsigned long)entry[4],
				(unsigned long)entry[5], (unsigned long)(entry[6] & 0xFF), (unsigned long)(entry[6] >> 8 & 0xFF),
				(unsigned long)entry[7]);
		else if (kind == DC_AICA_ARM_LOG_STOP)
			printf("a2-diag: t=%lu STOP ch=%lu pos=%lu reg0=%04lx\n", (unsigned long)entry[0], (unsigned long)ch,
				(unsigned long)entry[2], (unsigned long)entry[3]);
		else
			printf("a2-diag: t=%lu %s ch=%lu dst=%lu bytes=%lu ahead=%lu ring=%lu op=%lu pos=%lu\n",
				(unsigned long)entry[0], kinds[kind < 5 ? kind : 0], (unsigned long)ch, (unsigned long)entry[2],
				(unsigned long)entry[3], (unsigned long)entry[4], (unsigned long)entry[5], (unsigned long)entry[6],
				(unsigned long)entry[7]);
	}
}
#endif

/* the batch to the queue, and its head moved on past it */
static void arm7_flush(void)
{
	unsigned long bytes;

	/* (padded to the store queues' 32 bytes with ops of one word the driver skips) */
	while (arm7_batch_bytes & 31)
	{
		arm7_batch[arm7_batch_bytes / 4] = DC_AICA_ARM_OP(0, 1);
		arm7_batch_bytes += 4;
	}
	bytes = arm7_batch_bytes;
	if (!bytes)
		return;
	if (arm7_head + bytes > DC_AICA_ARM_QUEUE_BYTES)
	{
		static uint32_t wrap[8] __attribute__((aligned(32)));
		int index;

		wrap[0] = DC_AICA_ARM_OP(DC_AICA_ARM_WRAP, 1);
		for (index = 1; index < 8; index++)
			wrap[index] = DC_AICA_ARM_OP(0, 1);
		arm7_wait(1, bytes);
		spu_memload_sq(DC_AICA_ARM_QUEUE + arm7_head, wrap, sizeof(wrap));
		arm7_head = 0;
#ifdef HALO_DC_SOUND_ARM7_DIAG
		arm7_diag_ops++; /* (the WRAP alone: the ARM goes to the queue's start from it) */
#endif
	}
	else
	{
		arm7_wait(0, bytes);
	}
#ifdef HALO_DC_SOUND_ARM7_DIAG
	arm7_diag_flushed(arm7_batch, bytes, 0);
#endif
	spu_memload_sq(DC_AICA_ARM_QUEUE + arm7_head, arm7_batch, bytes);
	arm7_head += bytes;
	if (arm7_head >= DC_AICA_ARM_QUEUE_BYTES)
		arm7_head = 0;
	g2_fifo_wait();
	g2_write_32(ARM7_CONTROL(DC_AICA_ARM_C_HEAD), arm7_head);
	dc_aica_arm_batches++;
#ifdef HALO_DC_SOUND_ARM7_CHECK
	arm7_check(arm7_batch, bytes);
#endif
	arm7_batch_bytes = 0;
}

/* an op of words in the batch (its first word made): the batch written first if it is full */
static uint32_t *arm7_op(int kind, unsigned long words)
{
	uint32_t *op;

	if (arm7_batch_bytes + words * 4 > ARM7_BATCH_BYTES)
		arm7_flush();
	op = &arm7_batch[arm7_batch_bytes / 4];
	op[0] = DC_AICA_ARM_OP(kind, words);
	arm7_batch_bytes += words * 4;
	return op;
}

static void arm7_copy(uint32_t offset, uintptr_t source, unsigned long bytes)
{
	uint32_t *op = arm7_op(DC_AICA_ARM_COPY, 4);

	op[1] = offset;
	op[2] = (uint32_t)(source - SPU_RAM_UNCACHED_BASE);
	op[3] = bytes;
}

static void arm7_fill(uint32_t offset, uint32_t pattern, unsigned long bytes)
{
	uint32_t *op = arm7_op(DC_AICA_ARM_FILL, 4);

	op[1] = offset;
	op[2] = pattern;
	op[3] = bytes;
}

/* bytes of main memory into sound RAM, carried in the op (in pieces of at most DC_AICA_ARM_DATA_MOST_BYTES) */
static void arm7_data(uint32_t offset, const void *source, unsigned long bytes)
{
	const unsigned char *from = source;

	while (bytes)
	{
		unsigned long piece = bytes < DC_AICA_ARM_DATA_MOST_BYTES ? bytes : DC_AICA_ARM_DATA_MOST_BYTES;
		uint32_t *op = arm7_op(DC_AICA_ARM_DATA, 3 + (piece + 3) / 4);

		op[1] = offset;
		op[2] = piece;
		op[2 + (piece + 3) / 4] = 0; /* (the last word's padding) */
		memcpy(op + 3, from, piece);
		offset += piece;
		from += piece;
		bytes -= piece;
	}
}

/* a KOS channel command as our op */
static void arm7_channel(int channel, const aica_channel_t *settings)
{
	uint32_t *op;

	switch (settings->cmd & AICA_CH_CMD_MASK)
	{
	case AICA_CH_CMD_START:
		arm7_numbers[channel] = arm7_numbers[channel] % 0xFFFFu + 1;
		arm7_expect[channel] = arm7_numbers[channel];
		op = arm7_op(DC_AICA_ARM_START, 8);
		op[1] = (uint32_t)channel | arm7_numbers[channel] << 16;
		op[2] = settings->base;
		op[3] = settings->type | settings->loop << 8;
		op[4] = settings->loopstart;
		op[5] = settings->loopend;
		op[6] = settings->freq;
		op[7] = settings->vol | settings->pan << 8;
		break;
	case AICA_CH_CMD_STOP:
		op = arm7_op(DC_AICA_ARM_STOP, 2);
		op[1] = (uint32_t)channel;
		break;
	case AICA_CH_CMD_UPDATE:
		op = arm7_op(DC_AICA_ARM_UPDATE, 5);
		op[1] = (uint32_t)channel | ((settings->cmd & AICA_CH_UPDATE_SET_FREQ ? DC_AICA_ARM_UPDATE_FREQ : 0) |
			(settings->cmd & AICA_CH_UPDATE_SET_VOL ? DC_AICA_ARM_UPDATE_VOL : 0) |
			(settings->cmd & AICA_CH_UPDATE_SET_PAN ? DC_AICA_ARM_UPDATE_PAN : 0)) << 8;
		op[2] = settings->freq;
		op[3] = settings->vol;
		op[4] = settings->pan;
		break;
	default:
		break;
	}
}

/* the channels' positions, from channel 0 to the highest owned (they are handed out lowest first) */
static void arm7_positions_read(void)
{
	int channel, last = -1;

	for (channel = 0; channel < aica.channel_total; channel++)
		if (aica.owners[channel])
			last = channel;
	if (last >= 0)
		spu_memread(arm7_positions, DC_AICA_ARM_POSITIONS, (unsigned long)(last + 1) * 4);
}

/* a channel's position, or 0 where the ARM has yet to key on its voice's start */
static unsigned short arm7_position(int channel)
{
	uint32_t word = arm7_positions[channel];

#ifdef HALO_DC_PROBE_SOUND_MISREAD
	if (misread_updates >= 100)
	{
		misread_updates = 0;
		return (unsigned short)arm7_positions[(channel + DC_AICA_CHANNELS - 1) % DC_AICA_CHANNELS];
	}
#endif

	if (arm7_expect[channel] != ARM7_ANY && word >> 16 != arm7_expect[channel])
		return 0;
	return (unsigned short)word;
}

/* the queue emptied by the ARM (before today's path writes sound RAM itself: a write must not pass a queued one) */
static void arm7_drain(void)
{
	unsigned long long started = timer_us_gettime64();

	while (g2_read_32(ARM7_CONTROL(DC_AICA_ARM_C_TAIL)) != arm7_head)
	{
		if (timer_us_gettime64() - started > 500000)
		{
			printf("aica: A2's queue did not empty in 500 ms\n");
			started = timer_us_gettime64();
		}
		arm7_yield(started);
	}
}

/* the ARM's counters since the last report (the A/B's "aica-arm:" line, dc_bench.c, at each window's end) */
void dc_aica_arm_report(int window)
{
	static uint32_t last[DC_AICA_ARM_C_COUNT];
	static unsigned long last_batches, last_waits;
	static unsigned long long last_us;
	uint32_t now[DC_AICA_ARM_C_COUNT];
	unsigned long long us = timer_us_gettime64();
	unsigned long moved, busy;

	if (!arm7_ready)
		return;
	spu_memread(now, DC_AICA_ARM_CONTROL, sizeof(now));
	moved = (now[DC_AICA_ARM_C_COPIED] - last[DC_AICA_ARM_C_COPIED]) +
		(now[DC_AICA_ARM_C_FILLED] - last[DC_AICA_ARM_C_FILLED]) +
		(now[DC_AICA_ARM_C_WRITTEN] - last[DC_AICA_ARM_C_WRITTEN]);
	busy = now[DC_AICA_ARM_C_BUSY] - last[DC_AICA_ARM_C_BUSY];
	/* (ticks of the ARM's clock: 4,410 a second; its rate, KB a second of its busy time) */
	printf("aica-arm: window=%d seconds=%.1f passes=%lu ops=%lu batches=%lu copied_kb=%lu filled_kb=%lu written_kb=%lu "
		"busy_ticks=%lu busy_pct=%.1f rate_kb_s=%lu batch_most_ticks=%lu queue_waits=%lu\n", window,
		last_us ? (double)(us - last_us) / 1e6 : 0.0, (unsigned long)(now[DC_AICA_ARM_C_PASSES] - last[DC_AICA_ARM_C_PASSES]),
		(unsigned long)(now[DC_AICA_ARM_C_OPS] - last[DC_AICA_ARM_C_OPS]), dc_aica_arm_batches - last_batches,
		(unsigned long)(now[DC_AICA_ARM_C_COPIED] - last[DC_AICA_ARM_C_COPIED]) / 1024,
		(unsigned long)(now[DC_AICA_ARM_C_FILLED] - last[DC_AICA_ARM_C_FILLED]) / 1024,
		(unsigned long)(now[DC_AICA_ARM_C_WRITTEN] - last[DC_AICA_ARM_C_WRITTEN]) / 1024, busy,
		last_us ? 100.0 * busy / 4410.0 / ((double)(us - last_us) / 1e6) : 0.0,
		busy ? (unsigned long)((double)moved / 1024.0 / (busy / 4410.0)) : 0UL,
		(unsigned long)now[DC_AICA_ARM_C_BATCH_MOST], dc_aica_arm_waits - last_waits);
	g2_write_32(ARM7_CONTROL(DC_AICA_ARM_C_BATCH_MOST), 0);
	memcpy(last, now, sizeof(last));
	last_batches = dc_aica_arm_batches;
	last_waits = dc_aica_arm_waits;
	last_us = us;
}

#ifdef HALO_DC_SOUND_ARM7_CHECK
/* port: build.py --sound-arm7-check (Flycast): after each batch the ARM is waited for, and every COPY, FILL and DATA
no later op of the batch writes over is read back and compared with what it was to write (a COPY's source read
again): the transport's own check. "sound-arm7-check: DIFFERENCE" names one that differs */
static void arm7_check(const uint32_t *ops, unsigned long bytes)
{
	static unsigned char *got, *wanted;
	static unsigned long batches, checked, skipped, differences;
	unsigned long at, words = bytes / 4;

	if (!got)
	{
		got = memalign(32, 20 * 1024);
		wanted = memalign(32, 20 * 1024);
		if (!got || !wanted)
			return;
	}
	arm7_drain();
	for (at = 0; at < words; at += DC_AICA_ARM_OP_WORDS(ops[at]) ? DC_AICA_ARM_OP_WORDS(ops[at]) : 1)
	{
		uint32_t kind = DC_AICA_ARM_OP_KIND(ops[at]), dst, length, later, index, skip;

		if (kind != DC_AICA_ARM_COPY && kind != DC_AICA_ARM_FILL && kind != DC_AICA_ARM_DATA)
			continue;
		dst = ops[at + 1];
		length = kind == DC_AICA_ARM_DATA ? ops[at + 2] : ops[at + 3];
		for (later = at + DC_AICA_ARM_OP_WORDS(ops[at]); later < words;
			later += DC_AICA_ARM_OP_WORDS(ops[later]) ? DC_AICA_ARM_OP_WORDS(ops[later]) : 1)
		{
			uint32_t other = DC_AICA_ARM_OP_KIND(ops[later]), other_dst, other_length;

			if (other != DC_AICA_ARM_COPY && other != DC_AICA_ARM_FILL && other != DC_AICA_ARM_DATA)
				continue;
			other_dst = ops[later + 1];
			other_length = other == DC_AICA_ARM_DATA ? ops[later + 2] : ops[later + 3];
			if (other_dst < dst + length && dst < other_dst + other_length)
				break;
		}
		if (later < words || length + 8 > 20 * 1024)
		{
			skipped++;
			continue;
		}
		skip = dst & 3;
		spu_memread(got, dst - skip, (skip + length + 3) & ~3UL);
		if (kind == DC_AICA_ARM_COPY)
		{
			uint32_t source_skip = ops[at + 2] & 3;

			spu_memread(wanted, ops[at + 2] - source_skip, (source_skip + length + 3) & ~3UL);
			memmove(wanted, wanted + source_skip, length);
		}
		else if (kind == DC_AICA_ARM_FILL)
		{
			for (index = 0; index < length; index++)
				wanted[index] = (unsigned char)(ops[at + 2] >> (((dst + index) & 3) * 8));
		}
		else
		{
			memcpy(wanted, ops + at + 3, length);
		}
		checked++;
		if (memcmp(got + skip, wanted, length))
		{
			for (index = 0; index < length && got[skip + index] == wanted[index]; index++)
				;
			if (differences++ < 8)
				printf("sound-arm7-check: DIFFERENCE op %lu dst %lu bytes %lu at %lu: %02x not %02x\n",
					(unsigned long)kind, (unsigned long)dst, (unsigned long)length, (unsigned long)index,
					got[skip + index], wanted[index]);
		}
	}
	if (++batches % 100 == 1)
		printf("sound-arm7-check: %lu batches, %lu ops checked, %lu written over in their batch, %lu differences\n",
			batches, checked, skipped, differences);
}
#endif
#else
#define ARM7 0
#define SND_INIT() snd_init()
#endif

/* ---------- transfers after the update

The update runs under dsound_sdl.c's lock, which the game's sound code
takes too, each frame. A transfer by DMA puts the sound thread to sleep,
and with the lock held the game's thread waited for it (the console's
firing profile, 7de0195: 72 samples of 20,000 blocked on the lock, the
sound thread 1,082 asleep in DMA). So an update's large transfers are
queued, by where they go and where from (sound RAM: a sound's frames, or a
pattern), and made after the lock is let go (dc_aica_update_transfer),
before the AICA takes the update's commands: a channel is keyed on after
its ring is written, as before. Small ones (bridges, a unit written again)
are made at once by the store queues, as before; they touch other bytes
of the ring. A channel given up drops what was queued for its ring */
#define DEFERRED_TRANSFERS 192

static struct deferred_transfer
{
	uint32_t ring;     /* its ring's sound RAM offset (the channel's) */
	uint32_t offset;   /* where in sound RAM it goes */
	uintptr_t source;  /* a sound's frames (an address in sound RAM), or 0: the pattern */
	uint32_t pattern;
	uint32_t bytes;
} deferred[DEFERRED_TRANSFERS];
static int deferred_count, deferring;

/* whether a queued transfer writes any of [offset, offset + bytes) */
static int deferred_overlaps(uint32_t offset, unsigned long bytes)
{
	int index;

	for (index = 0; index < deferred_count; index++)
		if (deferred[index].offset < offset + bytes && offset < deferred[index].offset + deferred[index].bytes)
			return 1;
	return 0;
}

static void deferred_run(struct deferred_transfer const *transfer);

/* port: the queue made now, in its order, if any of it writes bytes an
immediate write is about to: writes to the same bytes land in the order
the update made them. (A stream continued across two packets in one
update writes its last unit again, small and at once, after the first
packet's frames were queued: made after it, the queued write left the
first packet's padding in that unit, which the AICA decoded as a pop and
then a decoder off its state: the console's pops of 2026-10-22, 82dcfda) */
static void deferred_flush_overlap(uint32_t offset, unsigned long bytes)
{
	int index;

	if (!deferring || !deferred_overlaps(offset, bytes))
		return;
	for (index = 0; index < deferred_count; index++)
		deferred_run(&deferred[index]);
	deferred_count = 0;
}

static int defer(uint32_t ring, uint32_t offset, uintptr_t source, uint32_t pattern, unsigned long bytes)
{
	struct deferred_transfer *transfer;

	/* (a small one is queued too behind a queued one it writes over, to
	keep their order; a full queue is made now first) */
	if (dc_aica_legacy || !deferring || (bytes < DMA_MINIMUM_BYTES && !deferred_overlaps(offset, bytes)))
		return 0;
	if (deferred_count == DEFERRED_TRANSFERS)
	{
		deferred_flush_overlap(offset, bytes);
		if (deferred_count == DEFERRED_TRANSFERS)
			return 0;
	}
	transfer = &deferred[deferred_count++];
	transfer->ring = ring;
	transfer->offset = offset;
	transfer->source = source;
	transfer->pattern = pattern;
	transfer->bytes = bytes;
	return 1;
}

/* (what was queued for a ring given up, in the update: a voice the game
stops between updates, under the lock, leaves the queue to the transfer,
which only writes its stopped channel's ring; its channel is given out
again only by a later update) */
static void deferred_drop(uint32_t ring)
{
	int from, to;

	if (!deferring)
		return;
	for (from = to = 0; from < deferred_count; from++)
		if (deferred[from].ring != ring)
			deferred[to++] = deferred[from];
	deferred_count = to;
}

static void sound_stage(short *stage_buffer, uintptr_t address, unsigned long bytes);

/* bytes of sound RAM from offset (both on a 32-byte line, bytes whole
lines) into destination by DMA; FALSE when it was not */
static int sound_ram_read_dma(void *destination, uintptr_t offset, unsigned long bytes)
{
	if (dc_aica_dma_reads_failed || dc_aica_legacy)
		return 0;
	/* (the destination's lines out of the cache: written back first, so
	none is written over the DMA's later) */
	unsigned long long asleep;
	int moved;

	dcache_purge_range((uintptr_t)destination, bytes);
	asleep = timer_us_gettime64();
	moved = 0;
	if (dma_enter())
	{
		moved = g2_dma_transfer(destination, (void *)(SPU_RAM_BASE + offset), bytes, 1, NULL, NULL, G2_DMA_TO_SH4, 0,
			G2_DMA_CHAN_SPU, 0) >= 0;
		dma_leave();
	}
	dc_bench_leave_out(DC_BENCH_AUDIO, (unsigned long)(timer_us_gettime64() - asleep));
	if (!moved)
		return 0;
	dcache_inval_range((uintptr_t)destination, bytes);
	TRAFFIC(dma_bytes, bytes);
	if (++dma_reads % DMA_VERIFY_EVERY == 0)
	{
		if (!dma_check)
			dma_check = memalign(32, sizeof(stage[0]));
		if (dma_check && bytes <= sizeof(stage[0]))
		{
			spu_memread(dma_check, offset, bytes);
			if (memcmp(dma_check, destination, bytes))
			{
				printf("aica: a DMA read from sound RAM disagreed with its words: reads by words from now on\n");
				dc_aica_dma_reads_failed = 1;
				return 0;
			}
		}
	}
	return 1;
}

/* bytes at address (sound RAM's, or main memory's) into destination */
static void sound_read(void *destination, uintptr_t address, unsigned long bytes)
{
	unsigned char *out = destination;
	unsigned long long started;

	if (!sound_ram_address(address))
	{
		memcpy(out, (const void *)address, bytes);
		return;
	}
	started = timer_us_gettime64();
	sound_cache.read += bytes;
	TRAFFIC(read_bytes, bytes);
	if (!(address & 3) && !((uintptr_t)out & 3) && bytes >= 4)
	{
		unsigned long words = bytes & ~3UL;

		spu_memread(out, address - SPU_RAM_UNCACHED_BASE, words);
		out += words;
		address += words;
		bytes -= words;
	}
	while (bytes)
	{
		uint32_t word = g2_read_32(address & ~(uintptr_t)3);
		unsigned long skip = address & 3, take = 4 - skip;

		if (take > bytes)
			take = bytes;
		memcpy(out, (const unsigned char *)&word + skip, take);
		out += take;
		address += take;
		bytes -= take;
	}
	sound_cache.read_us += (unsigned long)(timer_us_gettime64() - started);
}

/* bytes at address into a stage (which has a word over: sound RAM's are
read from the word they begin in) */
static void sound_stage(short *stage_buffer, uintptr_t address, unsigned long bytes)
{
	unsigned long skip;
	unsigned long long started;

	if (!sound_ram_address(address))
	{
		memcpy(stage_buffer, (const void *)address, bytes);
		return;
	}
	started = timer_us_gettime64();
	skip = address & 31;
	if (bytes >= DMA_MINIMUM_BYTES &&
		sound_ram_read_dma(stage_buffer, address - skip - SPU_RAM_UNCACHED_BASE, (skip + bytes + 31) & ~31UL))
	{
		/* (by DMA, from the line it begins in) */
	}
	else
	{
		skip = address & 3;
		spu_memread(stage_buffer, address - skip - SPU_RAM_UNCACHED_BASE, bytes + skip);
	}
	if (skip)
		memmove(stage_buffer, (unsigned char *)stage_buffer + skip, bytes);
	sound_cache.read += bytes;
	TRAFFIC(read_bytes, bytes);
	sound_cache.read_us += (unsigned long)(timer_us_gettime64() - started);
}

void *dc_aica_sound_cache_allocate(unsigned long size)
{
	uint32_t offset;

	SND_INIT();
	offset = snd_mem_malloc(size);
	sound_cache.copies = calloc((size >> SOUND_CACHE_PAGE_BITS) + 1, sizeof(*sound_cache.copies));
	if (!sound_cache.copies)
	{
		if (offset)
			snd_mem_free(offset);
		return NULL;
	}
	if (offset)
	{
		sound_cache.base = SPU_RAM_UNCACHED_BASE + offset;
		sound_cache.in_sound_ram = 1;
		printf("aica: the sound cache: %lu KB of sound RAM, %lu KB left\n", size / 1024,
			(unsigned long)(snd_mem_available() / 1024));
	}
	else
	{
		void *memory = memalign(32, size);

		printf("aica: no sound RAM for the sound cache (%lu KB): it is in main memory\n", size / 1024);
		if (!memory)
		{
			free(sound_cache.copies);
			sound_cache.copies = NULL;
			return NULL;
		}
		sound_cache.base = (uintptr_t)memory;
		sound_cache.in_sound_ram = 0;
	}
	sound_cache.size = size;
	return (void *)sound_cache.base;
}

void dc_aica_sound_cache_free(void *base)
{
	if (!base || (uintptr_t)base != sound_cache.base)
		return;
	if (sound_cache.in_sound_ram)
		snd_mem_free((uint32_t)(sound_cache.base - SPU_RAM_UNCACHED_BASE));
	else
		free(base);
	free(sound_cache.copies);
	memset(&sound_cache, 0, sizeof(sound_cache));
}

int dc_aica_sound_cache_contains(const void *address, unsigned long size)
{
	return sound_cache.in_sound_ram && (uintptr_t)address >= sound_cache.base &&
		(uintptr_t)address - sound_cache.base + size <= sound_cache.size;
}

/* the sound cache's reads, timed: a few in flight at once, by buffer */
#define TIMED_READS 8
static struct
{
	const void *buffer;
	unsigned long long asked, begun;
} timed_reads[TIMED_READS];
static unsigned long long last_read_end;
static long last_read_wait_ms, last_read_ms;

void dc_aica_sound_read_requested(const void *buffer, unsigned long size)
{
	int index, free_index = -1;

	if (!dc_aica_sound_cache_contains(buffer, size))
		return;
	for (index = 0; index < TIMED_READS; index++)
	{
		if (timed_reads[index].buffer == buffer || (!timed_reads[index].buffer && free_index < 0))
			free_index = index;
		if (timed_reads[index].buffer == buffer)
			break;
	}
	if (free_index < 0)
		free_index = 0;
	timed_reads[free_index].buffer = buffer;
	timed_reads[free_index].asked = timer_us_gettime64();
	timed_reads[free_index].begun = 0;
}

void dc_aica_sound_read_begun(const void *buffer)
{
	int index;

	for (index = 0; index < TIMED_READS; index++)
	{
		if (timed_reads[index].buffer == buffer)
			timed_reads[index].begun = timer_us_gettime64();
	}
}

void dc_aica_sound_read_ended(const void *buffer)
{
	int index;

	for (index = 0; index < TIMED_READS; index++)
	{
		if (timed_reads[index].buffer == buffer && timed_reads[index].begun)
		{
			unsigned long long now = timer_us_gettime64();

			last_read_wait_ms = (long)((timed_reads[index].begun - timed_reads[index].asked) / 1000);
			last_read_ms = (long)((now - timed_reads[index].begun) / 1000);
			last_read_end = now;
			if ((unsigned long)last_read_wait_ms > dc_aica_read_wait_most_ms)
				dc_aica_read_wait_most_ms = (unsigned long)last_read_wait_ms;
			if ((unsigned long)last_read_ms > dc_aica_read_most_ms)
				dc_aica_read_most_ms = (unsigned long)last_read_ms;
			timed_reads[index].buffer = NULL;
		}
	}
}

void dc_aica_sound_cache_read(void *destination, const void *address, unsigned long size)
{
	sound_read(destination, (uintptr_t)address, size);
}

/* (by the store queues, which hold the G2 bus with interrupts off while they
copy: SOUND_CACHE_WRITE_PIECE bytes at a time)
port: phase N50's F (build.py --sound-cache-dma, or the A/B window of --sound-items-ab): the cache's loads (1,450 KB
in 20 s of the Blood Gulch fight, the store queues' 266 us a KB: about 2 ms of a frame) by the G2 DMA, in
SOUND_CACHE_DMA_PIECE bytes at a time: the thread sleeps while the DMA runs, the game's runs, and nothing holds
the bus with interrupts off. The file read's bounce buffer is 32-byte aligned (xbox_files.c), a piece at an
unaligned address or with a tail short of 32 bytes goes by the store queues as before; a DMA the other
thread's holds (the update's) is refused by KOS (EINPROGRESS) and the piece goes by the store queues. The same
bytes reach the same places */
#define SOUND_CACHE_WRITE_PIECE 2048
#define SOUND_CACHE_DMA_PIECE 16384
#if defined(HALO_DC_SOUND_CACHE_DMA)
#define SOUND_CACHE_DMA 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_CACHE_DMA (DC_AB3(DC_AB3_SOUND_CACHE_DMA) != 0)
#else
#define SOUND_CACHE_DMA 0
#endif

#if defined(HALO_DC_SOUND_CACHE_DMA) || defined(HALO_DC_SOUND_ITEMS_AB)
/* one piece of the cache's load by DMA when it can be, else by the store queues */
static void cache_piece_write(uintptr_t offset, const unsigned char *source, unsigned long bytes)
{
	if (!dc_aica_legacy && bytes >= DMA_MINIMUM_BYTES && !((uintptr_t)source & 31) && !(offset & 31) && !(bytes & 31))
	{
		dcache_wback_range((uintptr_t)source, bytes);
		if (spu_dma_quiet((void *)source, offset, bytes) >= 0)
			return;
	}
	spu_memload_sq(offset, source, bytes);
}
#endif

void dc_aica_sound_cache_write(void *address, const void *source, unsigned long size)
{
	uintptr_t to = (uintptr_t)address;
	const unsigned char *from = source;
	unsigned long long started;

	if (!sound_ram_address(to))
	{
		memcpy(address, source, size);
		return;
	}
#if defined(ARM7_BUILT) && defined(HALO_DC_SOUND_ARM7_DIAG)
	arm7_diag_cache_write((uint32_t)(to - SPU_RAM_UNCACHED_BASE), size);
#endif
	started = timer_us_gettime64();
	sound_cache.written += size;
	TRAFFIC(cache_bytes, size);
#if defined(HALO_DC_SOUND_CACHE_DMA) || defined(HALO_DC_SOUND_ITEMS_AB)
	if (SOUND_CACHE_DMA)
	{
		while (size)
		{
			unsigned long piece = size < SOUND_CACHE_DMA_PIECE ? size : SOUND_CACHE_DMA_PIECE;

			cache_piece_write(to - SPU_RAM_UNCACHED_BASE, from, piece);
			to += piece;
			from += piece;
			size -= piece;
		}
		sound_cache.write_us += (unsigned long)(timer_us_gettime64() - started);
		return;
	}
#endif
	while (size)
	{
		unsigned long piece = size < SOUND_CACHE_WRITE_PIECE ? size : SOUND_CACHE_WRITE_PIECE;

		spu_memload_sq(to - SPU_RAM_UNCACHED_BASE, from, piece);
		to += piece;
		from += piece;
		size -= piece;
	}
	sound_cache.write_us += (unsigned long)(timer_us_gettime64() - started);
}

/* ---------- blobs */

/* the address of a blob's channel's frames (sound RAM's, or main memory's) */
static uintptr_t blob_channel(const struct dc_aica_blob *blob, int channel)
{
	return ((const struct blob_copy *)blob)->address + blob->channel_offset + channel * blob->channel_stride;
}

static void blob_seek(const struct dc_aica_blob *blob, int channel, unsigned long index, struct dc_aica_seek *seek)
{
	sound_read(seek, ((const struct blob_copy *)blob)->address + blob->seek_offset +
		(channel * blob->seek_count + index) * blob->seek_entry_size, sizeof(*seek));
}

/* the format a span's frames are in */
static int span_format(const struct dc_aica_span *span)
{
	return span->blob ? span->blob->format : DC_AICA_FORMAT_PCM16;
}

/* the decoder's state before a blob's frame, if it has one there: its seek
states, and the last after its last frame */
static int blob_state(const struct dc_aica_blob *blob, int channel, unsigned long frame, struct dc_aica_seek *seek)
{
	if (blob->format != DC_AICA_FORMAT_ADPCM || !blob->seek_interval || !blob->seek_count)
		return 0;
	if (frame == blob->frames)
	{
		blob_seek(blob, channel, blob->seek_count - 1, seek);
		return 1;
	}
	if (frame % blob->seek_interval || frame / blob->seek_interval >= (unsigned long)blob->seek_count - 1)
		return 0;
	blob_seek(blob, channel, frame / blob->seek_interval, seek);
	return 1;
}

/* ---------- the ADPCM decoder's steps, and bridges */

static const unsigned short quant_factors[8] = { 0x0E6, 0x0E6, 0x0E6, 0x0E6, 0x133, 0x199, 0x200, 0x266 };

static int adpcm_step(int quant, int magnitude)
{
	int step = (quant * (2 * magnitude + 1)) >> 3;

	return step > 0x7FFF ? 0x7FFF : step;
}

static int adpcm_quant(int quant, int magnitude)
{
	quant = (quant * quant_factors[magnitude]) >> 8;
	return quant < ADPCM_QUANT_MINIMUM ? ADPCM_QUANT_MINIMUM : quant > ADPCM_QUANT_MAXIMUM ? ADPCM_QUANT_MAXIMUM : quant;
}

static int clamp16(int value)
{
	return value < -32768 ? -32768 : value > 32767 ? 32767 : value;
}

/* the steps quant takes to fall to 127 by the least magnitudes */
static int quant_falls(int quant)
{
	int falls = 0;

	while (quant > ADPCM_QUANT_MINIMUM)
	{
		quant = adpcm_quant(quant, 0);
		falls++;
	}
	return falls;
}

/* the largest quant that falls to 127 within `steps` steps of magnitude 0
(the fall is monotonic in quant: within them is at or under this); a table
made once, where the bridge's search walked the falls for every nibble it
weighed (the Warthog bench's settling bridges, about 80 a second, took
186 us each in Flycast) */
static int fall_limit(int steps)
{
	static int limits[ADPCM_BRIDGE_MAXIMUM];
	static int made;

	if (!made)
	{
		int index;

		limits[0] = ADPCM_QUANT_MINIMUM;
		for (index = 1; index < ADPCM_BRIDGE_MAXIMUM; index++)
		{
			/* (the largest q whose (q * 0xE6) >> 8 is at most the last) */
			int limit = ((limits[index - 1] + 1) * 256 - 1) / quant_factors[0];

			limits[index] = limit > ADPCM_QUANT_MAXIMUM ? ADPCM_QUANT_MAXIMUM : limit;
		}
		made = 1;
	}
	return limits[steps < ADPCM_BRIDGE_MAXIMUM ? steps : ADPCM_BRIDGE_MAXIMUM - 1];
}

/* a path's classes (FORMAT.md: class + 1 a nibble, ended by 0); how many */
static int path_unpack(const unsigned char *packed, int *classes)
{
	int count = 0;

	while (count < 16)
	{
		int nibble = packed[count >> 1] >> ((count & 1) * 4) & 0xF;

		if (!nibble)
			break;
		classes[count++] = nibble - 1;
	}
	return count;
}

static int bridge_frames(int quant, const unsigned char *path)
{
	int classes[16];
	int frames = quant_falls(quant) + path_unpack(path, classes) + 16;

	frames = (frames + ADPCM_BRIDGE_UNIT - 1) & ~(ADPCM_BRIDGE_UNIT - 1);
	return frames > ADPCM_BRIDGE_MAXIMUM ? ADPCM_BRIDGE_MAXIMUM : frames;
}

/* frames nibbles into bridge_stage that take the decoder from *previous,
*quant to quant exactly target's (along path, from 127) and previous near
target_previous; the state they end in is left in *previous, *quant
(aica_adpcm.py bridge, which the checker runs) */
static void bridge_write(int frames, int *previous, int *quant, int target_previous, const unsigned char *path)
{
	int classes[16], steps[16], negative[16], used[16];
	int count = path_unpack(path, classes), approach = frames - count, total = 0, index, q;
	int wanted = target_previous - *previous;

	N145(N145_BRIDGES, 1);
	N145(N145_BRIDGE_FRAMES, frames);
	memset(bridge_stage, 0, sizeof(bridge_stage));
	/* the path's own steps, their signs chosen (largest first) to move
	previous most of the way to the target; the approach before them moves
	it to where the path then ends on the target */
	for (q = ADPCM_QUANT_MINIMUM, index = 0; index < count; index++)
	{
		int magnitude = classes[index] ? classes[index] + 3 : 0;

		steps[index] = adpcm_step(q, magnitude);
		q = adpcm_quant(q, magnitude);
		used[index] = 0;
	}
	for (index = 0; index < count; index++)
	{
		int largest = -1, other;

		for (other = 0; other < count; other++)
		{
			if (!used[other] && (largest < 0 || steps[other] > steps[largest]))
				largest = other;
		}
		used[largest] = 1;
		negative[largest] = total > wanted;
		total += negative[largest] ? -steps[largest] : steps[largest];
	}
	target_previous -= total;
	/* towards it while quant can still fall to 127 in the steps left */
	for (index = 0; index < approach; index++)
	{
		int left = approach - index - 1, magnitude, best_error = -1, best_nibble = 0;
		int best_value = *previous, best_quant = *quant;

#ifdef SND_D_BUILT
		/* port: phase SND's D (N145's D): each sign's error is unimodal in the magnitude (|c + s| of a step that
		never falls, through a clamp that never falls), so its first least is where it first rises; the magnitudes
		allowed are a prefix (a larger one's quant is no smaller). The two signs' leasts are taken as the search
		below takes them: the smaller error, and on a tie the earlier (magnitude, sign). The same nibbles (a host
		check: 3,000,000 random and edge cases, 0 differences; HALO_DC_PROBE_N145_CHECK compares them here) */
		if (SND_FIX_D)
		{
			int last = 8, sign, limit = fall_limit(left), p = *previous, q0 = *quant;
			int sign_magnitude[2], sign_error[2], sign_value[2];

			for (magnitude = 4; magnitude < 8; magnitude++)
			{
				if (adpcm_quant(q0, magnitude) > limit)
				{
					last = magnitude;
					break;
				}
			}
			for (sign = 0; sign < 2; sign++)
			{
				int least = -1, least_magnitude = 0, least_value = p;

				for (magnitude = 0; magnitude < last; magnitude++)
				{
					int step = adpcm_step(q0, magnitude);
					int value = clamp16(sign ? p - step : p + step);
					int error = value > target_previous ? value - target_previous : target_previous - value;

					if (least < 0 || error < least)
					{
						least = error;
						least_magnitude = magnitude;
						least_value = value;
					}
					else if (error > least)
						break;
				}
				sign_magnitude[sign] = least_magnitude;
				sign_error[sign] = least;
				sign_value[sign] = least_value;
			}
			sign = sign_error[1] < sign_error[0] ||
				(sign_error[1] == sign_error[0] && 2 * sign_magnitude[1] + 1 < 2 * sign_magnitude[0]);
#ifndef HALO_DC_PROBE_N145_CHECK
			bridge_stage[index >> 1] |= (sign_magnitude[sign] | (sign ? 8 : 0)) << ((index & 1) * 4);
			*previous = sign_value[sign];
			*quant = adpcm_quant(q0, sign_magnitude[sign]);
			continue;
#else
			best_nibble = sign_magnitude[sign] | (sign ? 8 : 0);
			best_value = sign_value[sign];
			best_quant = adpcm_quant(q0, sign_magnitude[sign]);
			{
				int fast_nibble = best_nibble, fast_value = best_value, fast_quant = best_quant;

				best_error = -1;
				best_nibble = 0;
				best_value = *previous;
				best_quant = *quant;
				for (magnitude = 0; magnitude < 8; magnitude++)
				{
					int following = adpcm_quant(*quant, magnitude), step;

					if (magnitude > 3 && following > fall_limit(left))
						break;
					step = adpcm_step(*quant, magnitude);
					for (sign = 0; sign < 2; sign++)
					{
						int value = clamp16(sign ? *previous - step : *previous + step);
						int error = value > target_previous ? value - target_previous : target_previous - value;

						if (best_error < 0 || error < best_error)
						{
							best_error = error;
							best_nibble = magnitude | (sign ? 8 : 0);
							best_value = value;
							best_quant = following;
						}
					}
				}
				if (fast_nibble != best_nibble || fast_value != best_value || fast_quant != best_quant)
					N145(N145_BRIDGE_DIFFS, 1);
				bridge_stage[index >> 1] |= best_nibble << ((index & 1) * 4);
				*previous = best_value;
				*quant = best_quant;
				continue;
			}
#endif
		}
#endif
		for (magnitude = 0; magnitude < 8; magnitude++)
		{
			int following = adpcm_quant(*quant, magnitude), step, sign;

			/* (a quant that can't fall to 127 in the steps left: nor can a
			larger magnitude's, its factor larger) */
			if (magnitude > 3 && following > fall_limit(left))
				break;
			step = adpcm_step(*quant, magnitude);
			for (sign = 0; sign < 2; sign++)
			{
				int value = clamp16(sign ? *previous - step : *previous + step);
				int error = value > target_previous ? value - target_previous : target_previous - value;

				if (best_error < 0 || error < best_error)
				{
					best_error = error;
					best_nibble = magnitude | (sign ? 8 : 0);
					best_value = value;
					best_quant = following;
				}
			}
		}
		bridge_stage[index >> 1] |= best_nibble << ((index & 1) * 4);
		*previous = best_value;
		*quant = best_quant;
	}
	for (index = 0; index < count; index++)
	{
		int magnitude = classes[index] ? classes[index] + 3 : 0;
		int step = adpcm_step(*quant, magnitude);
		int position = approach + index;

		*previous = clamp16(negative[index] ? *previous - step : *previous + step);
		*quant = adpcm_quant(*quant, magnitude);
		bridge_stage[position >> 1] |= (magnitude | (negative[index] ? 8 : 0)) << ((position & 1) * 4);
	}
}

/* ---------- channels */

static void channel_command(int channel, const aica_channel_t *settings)
{
	AICA_CMDSTR_CHANNEL(buffer, command, payload);

#ifdef ARM7_BUILT
	if (ARM7)
	{
		/* (A2: an op; from another thread than the update's (a voice the game stops), written at once, after
		what the update queued) */
		int other = !arm7_held || thd_get_current() != arm7_sound_thread;

		if (other)
			mutex_lock(&arm7_mutex);
		arm7_channel(channel, settings);
		if (other)
		{
			arm7_flush();
			mutex_unlock(&arm7_mutex);
		}
		TRAFFIC(commands, 1);
		N145(N145_COMMANDS, 1);
		return;
	}
	if ((settings->cmd & AICA_CH_CMD_MASK) == AICA_CH_CMD_START)
		arm7_expect[channel] = ARM7_ANY;
#endif
	memset(buffer, 0, sizeof(buffer));
	command->cmd = AICA_CMD_CHAN;
	command->timestamp = 0;
	command->size = AICA_CMDSTR_CHANNEL_SIZE;
	command->cmd_id = channel;
	*payload = *settings;
	snd_sh4_to_aica(buffer, command->size);
	TRAFFIC(commands, 1);
}

static void channel_stop(int channel)
{
	aica_channel_t settings;

	memset(&settings, 0, sizeof(settings));
	settings.cmd = AICA_CH_CMD_STOP;
	channel_command(channel, &settings);
}

static void channel_start(const struct dc_aica_voice *voice, int channel, int volume, int pan)
{
	aica_channel_t settings;

	memset(&settings, 0, sizeof(settings));
	settings.cmd = AICA_CH_CMD_START;
	settings.base = aica.rings[channel];
	settings.type = voice->format == DC_AICA_FORMAT_ADPCM ? AICA_SM_ADPCM_LS :
		voice->format == DC_AICA_FORMAT_PCM8 ? AICA_SM_8BIT : AICA_SM_16BIT;
	settings.length = voice->ring_frames;
	settings.loop = 1;
	settings.loopstart = 0;
	settings.loopend = voice->ring_frames;
	settings.freq = voice->frequency_wanted;
	settings.vol = volume;
	settings.pan = pan;
	channel_command(channel, &settings);
}

/* the voice's volumes, pans and frequency sent where they changed */
static void voice_settings_send(struct dc_aica_voice *voice)
{
	int side;

	for (side = 0; side < voice->channel_count; side++)
	{
		aica_channel_t settings;

		memset(&settings, 0, sizeof(settings));
		settings.cmd = AICA_CH_CMD_UPDATE;
		if (voice->frequency != voice->frequency_wanted)
		{
			settings.cmd |= AICA_CH_UPDATE_SET_FREQ;
			settings.freq = voice->frequency_wanted;
		}
		if (voice->volumes[side] != voice->volumes_wanted[side])
		{
			settings.cmd |= AICA_CH_UPDATE_SET_VOL;
			settings.vol = voice->volumes_wanted[side];
		}
		if (voice->pans[side] != voice->pans_wanted[side])
		{
			settings.cmd |= AICA_CH_UPDATE_SET_PAN;
			settings.pan = voice->pans_wanted[side];
		}
		if (settings.cmd != AICA_CH_CMD_UPDATE)
			channel_command(voice->channels[side], &settings);
		voice->volumes[side] = voice->volumes_wanted[side];
		voice->pans[side] = voice->pans_wanted[side];
	}
	voice->frequency = voice->frequency_wanted;
}

static void voice_release(struct dc_aica_voice *voice)
{
	int side;

	for (side = 0; side < voice->channel_count; side++)
	{
		deferred_drop(aica.rings[voice->channels[side]]);
		channel_stop(voice->channels[side]);
		aica.owners[voice->channels[side]] = NULL;
		aica.busy--;
		voice->channels[side] = -1;
	}
	voice->channel_count = 0;
}

/* ---------- the runs */

/* the voice's own frames written past position (not yet played) */
static unsigned long voice_ahead(const struct dc_aica_voice *voice, unsigned long position)
{
	unsigned long ahead = 0;
	int run;

	for (run = 0; run < voice->run_count; run++)
	{
		unsigned long start = voice->runs[run][0] > position ? voice->runs[run][0] : position;

		if (voice->runs[run][1] > start)
			ahead += voice->runs[run][1] - start;
	}
	return ahead;
}

/* DC_AICA_GUARD_US in the voice's frames, a whole unit */
static unsigned long guard_frames(const struct dc_aica_voice *voice)
{
	unsigned long frames = align_up(voice, (voice->frequency * (DC_AICA_GUARD_US / 100) + 9999) / 10000);

	return frames < voice->unit ? voice->unit : frames;
}

/* a run of the voice's frames from start (data_end is its end, for now) */
static void run_begin(struct dc_aica_voice *voice, unsigned long start)
{
	int run;

	/* (runs played out make room) */
	for (run = 0; run < voice->run_count && voice->run_count == DC_AICA_RUNS; run++)
	{
		if (voice->runs[run][1] <= voice->play)
		{
			memmove(voice->runs[run], voice->runs[run + 1], (voice->run_count - run - 1) * sizeof(voice->runs[0]));
			voice->run_count--;
			run--;
		}
	}
	if (voice->run_count == DC_AICA_RUNS)
	{
		memmove(voice->runs[0], voice->runs[1], (DC_AICA_RUNS - 1) * sizeof(voice->runs[0]));
		voice->run_count--;
	}
	voice->runs[voice->run_count][0] = voice->runs[voice->run_count][1] = start;
	voice->run_count++;
	voice->data_end = start;
	voice->close = -1;
}

static void run_extend(struct dc_aica_voice *voice, unsigned long end)
{
	if (end > voice->data_end)
	{
		voice->close = -1;
		voice->data_end = end;
		voice->runs[voice->run_count - 1][1] = end;
	}
}

/* ---------- writing the rings */

static void ring_store(const struct dc_aica_voice *voice, int side, unsigned long position, const void *source,
	unsigned long bytes)
{
	uint32_t offset = aica.rings[voice->channels[side]] + ring_byte(voice, position);

#ifdef ARM7_BUILT
	if (ARM7)
	{
		/* (A2: in the batch, in order) */
		arm7_data(offset, source, bytes);
		TRAFFIC(ring_bytes, bytes);
		return;
	}
#endif
	deferred_flush_overlap(offset, bytes); /* port: (in order: above) */
	sound_ram_write(offset, source, bytes);
	TRAFFIC(ring_bytes, bytes);
}

/* ADPCM: frames of the blob from its frame `frame` at the ring's position
(both on a unit; the frames run to a unit, the blob's whole units) */
static void ring_write_blob(struct dc_aica_voice *voice, unsigned long position, const struct dc_aica_blob *blob,
	unsigned long frame, unsigned long frames)
{
	while (frames)
	{
		unsigned long offset = position & (voice->ring_frames - 1);
		unsigned long count = frames;
		int side;

		if (count > voice->ring_frames - offset)
			count = voice->ring_frames - offset;
		/* (through the stage, from sound RAM: a whole number of units) */
		if (count > DC_AICA_STAGE_FRAMES * 4)
			count = DC_AICA_STAGE_FRAMES * 4;
		for (side = 0; side < voice->channel_count; side++)
		{
			uintptr_t source = blob_channel(blob, side) + frame / 2;

			if (sound_ram_address(source))
			{
				uint32_t ring = aica.rings[voice->channels[side]];

#ifdef ARM7_BUILT
				if (ARM7)
				{
					/* (A2: copied by the ARM, sound RAM to sound RAM) */
					arm7_copy(ring + ring_byte(voice, position), source, count / 2);
					TRAFFIC(ring_bytes, count / 2);
				}
				else
#endif
				if (!defer(ring, ring + ring_byte(voice, position), source, 0, count / 2))
				{
					sound_stage(stage[side], source, count / 2);
					ring_store(voice, side, position, stage[side], count / 2);
				}
				else
				{
					TRAFFIC(ring_bytes, count / 2);
				}
			}
			else
			{
				ring_store(voice, side, position, (const void *)source, count / 2);
			}
		}
		position += count;
		frame += count;
		frames -= count;
	}
}

/* PCM: the voice's frames from skip past its cursor at the ring's position,
up to frames (through the stage, a unit at a time); how many it had */
static unsigned long ring_write_pcm(struct dc_aica_voice *voice, unsigned long position, unsigned long skip,
	unsigned long frames)
{
	unsigned long written = 0;

	while (written < frames)
	{
		unsigned long offset = position & (voice->ring_frames - 1);
		unsigned long count = frames - written, got, padded, frame, bytes;
		struct dc_aica_span span;
		int side;

		if (count > voice->ring_frames - offset)
			count = voice->ring_frames - offset;
		if (count > DC_AICA_STAGE_FRAMES)
			count = DC_AICA_STAGE_FRAMES;
		got = aica.span(voice->owner, skip, &span);
		if (!got || span_format(&span) != voice->format)
			break;
		if (got > count)
			got = count;
		for (side = 0; side < voice->channel_count; side++)
		{
			short *out = stage[side];

#ifdef ARM7_BUILT
			/* (A2: a sound's frames in sound RAM are copied there by the ARM, below) */
			if (ARM7 && span.blob && sound_ram_address(blob_channel(span.blob, side)))
				continue;
#endif
			if (span.blob && voice->format == DC_AICA_FORMAT_PCM8)
			{
				sound_stage(out, blob_channel(span.blob, side) + span.frame, got);
			}
			else if (span.blob)
			{
				sound_stage(out, blob_channel(span.blob, side) + span.frame * 2, got * 2);
			}
			else
			{
				for (frame = 0; frame < got; frame++)
				{
					short sample = span.samples[frame * voice->channel_count + side];
					unsigned long magnitude = sample < 0 ? -sample : sample;

					if (magnitude > aica.peak)
						aica.peak = magnitude;
					out[frame] = sample;
				}
			}
		}
		padded = align_up(voice, got);
		bytes = voice->format == DC_AICA_FORMAT_PCM8 ? padded : padded * 2;
		for (side = 0; side < voice->channel_count; side++)
		{
			unsigned char *out = (unsigned char *)stage[side];
			unsigned long used = voice->format == DC_AICA_FORMAT_PCM8 ? got : got * 2;

#ifdef ARM7_BUILT
			if (ARM7 && span.blob && sound_ram_address(blob_channel(span.blob, side)))
			{
				/* (A2: the frames copied, the unit's rest zero, as the stage's padding wrote it) */
				uint32_t offset = aica.rings[voice->channels[side]] + ring_byte(voice, position);

				arm7_copy(offset, blob_channel(span.blob, side) +
					(voice->format == DC_AICA_FORMAT_PCM8 ? span.frame : span.frame * 2), used);
				if (bytes > used)
					arm7_fill(offset + used, 0, bytes - used);
				TRAFFIC(ring_bytes, bytes);
				continue;
			}
#endif
			memset(out + used, 0, bytes - used);
			ring_store(voice, side, position, out, bytes);
		}
		aica.frames_written += got;
		voice->blob = span.blob;
		voice->blob_frame = span.frame + got;
		position += got;
		skip += got;
		written += got;
		if (got < count)
			break;
		if (position & (voice->unit - 1))
			break; /* (a span ended mid-unit: the next write starts from the unit) */
	}
	return written;
}

/* ADPCM: PCM frames from skip past the voice's cursor (the Xbox's samples
decoded on the SH-4: a piece whose blob is not in the sound cache) encoded
here at the ring's position (on a unit), on from the decoder's state there,
whole units of them up to frames; how many. Keyed on again in PCM and then
in ADPCM, the voice went silent twice within a few milliseconds: a pop
(Blood Gulch's ambience, whose 256-frame piece's blob is larger than the
Xbox's samples, 2026-10-23) */
static unsigned long ring_write_encoded(struct dc_aica_voice *voice, unsigned long position, unsigned long skip,
	unsigned long frames)
{
	unsigned long written = 0;

	frames &= ~(voice->unit - 1);
	while (written < frames)
	{
		unsigned long offset = position & (voice->ring_frames - 1);
		unsigned long count = frames - written, got, frame;
		struct dc_aica_span span;
		int side;

		if (count > voice->ring_frames - offset)
			count = voice->ring_frames - offset;
		if (count > DC_AICA_STAGE_FRAMES)
			count = DC_AICA_STAGE_FRAMES;
		got = aica.span(voice->owner, skip, &span);
		if (!got || span.blob)
			break;
		if (got > count)
			got = count;
		got &= ~(voice->unit - 1);
		if (!got)
			break;
		for (side = 0; side < voice->channel_count; side++)
		{
			unsigned char *out = (unsigned char *)stage[side];
			int previous = clamp16(voice->state_previous[side] + (SOUND_CARRY ? voice->drift[side] : 0));
			int quant = voice->state_quant[side];

			memset(out, 0, got / 2);
			for (frame = 0; frame < got; frame++)
			{
				int target = span.samples[frame * voice->channel_count + side];
				int negative = target < previous, magnitude, best = 0, best_error = -1, best_value = previous;

				/* (the nearest of the eight steps towards the sample) */
				for (magnitude = 0; magnitude < 8; magnitude++)
				{
					int step = adpcm_step(quant, magnitude);
					int value = clamp16(negative ? previous - step : previous + step);
					int error = value > target ? value - target : target - value;

					if (best_error < 0 || error < best_error)
					{
						best_error = error;
						best = magnitude;
						best_value = value;
					}
				}
				out[frame >> 1] |= (best | (negative ? 8 : 0)) << ((frame & 1) * 4);
				previous = best_value;
				quant = adpcm_quant(quant, best);
			}
			voice->state_previous[side] = previous;
			voice->state_quant[side] = quant;
			if (SOUND_CARRY)
				voice->drift[side] = 0;
			ring_store(voice, side, position, out, got / 2);
		}
		aica.frames_written += got;
		aica.encoded += got;
		voice->blob = NULL;
		voice->blob_frame = span.frame + got;
		position += got;
		skip += got;
		written += got;
		if (got < count)
			break;
	}
	return written;
}

/* the silence after the data, from data_end (ADPCM: a bridge to 0, then
the hold), and on to the target */
/* port: phase N50's B (build.py --sound-settle-memo, or the A/B window of --sound-items-ab): the settling unit
after a sound's data (ADPCM_BRIDGE_UNIT frames from the decoder's state, to the hold: bridge_write's greedy
search, 1,024 trial steps a channel) is a function of that state alone (previous and quant), and a sound ends in
a handful of them: its 32 bytes and the state after them kept, 64 entries by the state's hash, compared in full.
--sound-settle-check makes each reuse fresh and compares */
#if defined(HALO_DC_PROBE_N162)
#define SOUND_SETTLE DC_N162(DC_N162_SETTLE) /* (PROBE N162's window, whatever the build's default) */
#elif defined(HALO_DC_SOUND_SETTLE)
#define SOUND_SETTLE 1
#elif defined(HALO_DC_SOUND_ITEMS_AB)
#define SOUND_SETTLE (DC_AB3(DC_AB3_SOUND_SETTLE) != 0)
#else
#define SOUND_SETTLE 0
#endif

#if defined(HALO_DC_SOUND_SETTLE) || defined(HALO_DC_SOUND_ITEMS_AB) || defined(HALO_DC_PROBE_N162)
#define SETTLE_MEMO_ENTRIES 64
static struct
{
	int previous, quant, previous_after;
	int valid;
	unsigned char bytes[ADPCM_BRIDGE_UNIT / 2];
} settle_memo[SETTLE_MEMO_ENTRIES];

/* the unit's bytes (in bridge_stage) and the previous after it, for a state with no path to follow */
static void settle_unit(int previous_in, int quant_in, int *previous_out)
{
	static const unsigned char no_path[8];
	unsigned int slot = ((unsigned int)previous_in * 31u + (unsigned int)quant_in) & (SETTLE_MEMO_ENTRIES - 1);
	int previous = previous_in, quant = quant_in;

	if (settle_memo[slot].valid && settle_memo[slot].previous == previous_in && settle_memo[slot].quant == quant_in)
	{
#ifdef HALO_DC_SOUND_SETTLE_CHECK
		static unsigned long reused, differences;
		unsigned char kept[ADPCM_BRIDGE_UNIT / 2];

		memcpy(kept, settle_memo[slot].bytes, sizeof(kept));
		bridge_write(ADPCM_BRIDGE_UNIT, &previous, &quant, 0, no_path);
		if (memcmp(kept, bridge_stage, sizeof(kept)) || previous != settle_memo[slot].previous_after)
		{
			if (differences++ < 8)
				printf("sound-settle: DIFFERENCE\n");
		}
		if (++reused % 500 == 1)
			printf("sound-settle: %lu reused, %lu differences\n", reused, differences);
		*previous_out = settle_memo[slot].previous_after;
		return;
#else
		memcpy(bridge_stage, settle_memo[slot].bytes, sizeof(settle_memo[slot].bytes));
		*previous_out = settle_memo[slot].previous_after;
		return;
#endif
	}
	bridge_write(ADPCM_BRIDGE_UNIT, &previous, &quant, 0, no_path);
	settle_memo[slot].previous = previous_in;
	settle_memo[slot].quant = quant_in;
	settle_memo[slot].previous_after = previous;
	memcpy(settle_memo[slot].bytes, bridge_stage, sizeof(settle_memo[slot].bytes));
	settle_memo[slot].valid = 1;
	*previous_out = previous;
}
#endif

static void ring_write_silence(struct dc_aica_voice *voice, unsigned long target)
{
	int side;

	if (voice->format == DC_AICA_FORMAT_ADPCM)
	{
		unsigned long start = align_up(voice, voice->data_end);

		if (voice->write < start + ADPCM_BRIDGE_UNIT || voice->hold_from != start + ADPCM_BRIDGE_UNIT)
		{
			/* the settling unit after the data: written again whenever the
			data's end moves */
			for (side = 0; side < voice->channel_count; side++)
			{
				int previous = clamp16(voice->state_previous[side] + (SOUND_CARRY ? voice->drift[side] : 0));
				int quant = voice->state_quant[side];
				static const unsigned char no_path[8];

				if (voice->state_known)
				{
#if defined(HALO_DC_SOUND_SETTLE) || defined(HALO_DC_SOUND_ITEMS_AB) || defined(HALO_DC_PROBE_N162)
					if (SOUND_SETTLE)
						settle_unit(previous, quant, &previous);
					else
#endif
					bridge_write(ADPCM_BRIDGE_UNIT, &previous, &quant, 0, no_path);
				}
				else
				{
					/* (its quant falls to 127 all the same) */
					memset(bridge_stage, ADPCM_HOLD_BYTE, sizeof(bridge_stage));
				}
				voice->hold_previous[side] = previous;
				ring_store(voice, side, start, bridge_stage, ADPCM_BRIDGE_UNIT / 2);
			}
			voice->hold_known = voice->state_known;
			voice->hold_from = start + ADPCM_BRIDGE_UNIT;
			if (voice->write < voice->hold_from)
				voice->write = voice->hold_from;
		}
	}
	else if (voice->write < voice->data_end)
	{
		voice->write = align_up(voice, voice->data_end);
	}
	while (voice->write < target)
	{
		unsigned long offset = voice->write & (voice->ring_frames - 1);
		unsigned long frames = align_up(voice, target - voice->write), bytes;

		if (frames > voice->ring_frames - offset)
			frames = voice->ring_frames - offset;
		bytes = voice->format == DC_AICA_FORMAT_ADPCM ? frames / 2 :
			voice->format == DC_AICA_FORMAT_PCM8 ? frames : frames * 2;
		for (side = 0; side < voice->channel_count; side++)
		{
			uint32_t ring = aica.rings[voice->channels[side]];
			uint32_t pattern = voice->format == DC_AICA_FORMAT_ADPCM ? ADPCM_HOLD_BYTE * 0x01010101u : 0;

#ifdef ARM7_BUILT
			if (ARM7)
				arm7_fill(ring + ring_byte(voice, voice->write), pattern, bytes);
			else
#endif
			if (!defer(ring, ring + ring_byte(voice, voice->write), 0, pattern, bytes))
			{
				deferred_flush_overlap(ring + ring_byte(voice, voice->write), bytes);
				sound_ram_fill(ring + ring_byte(voice, voice->write), pattern, bytes);
			}
			TRAFFIC(silence_bytes, bytes);
		}
		voice->write += frames;
	}
}

/* the ADPCM decoder's state recorded at data_end: the blob's, where it has
one */
static void state_after_data(struct dc_aica_voice *voice)
{
	int side;

	voice->state_known = voice->blob != NULL;
	for (side = 0; side < voice->channel_count && voice->state_known; side++)
	{
		struct dc_aica_seek seek;

		if (!blob_state(voice->blob, side, voice->blob_frame, &seek))
		{
			voice->state_known = 0;
			break;
		}
		voice->state_previous[side] = seek.previous;
		voice->state_quant[side] = seek.quant;
	}
}

/* whether the AICA has yet to reach the end of the voice's frames (or a
run just begun, before any): more can go on from there */
static int data_ahead(const struct dc_aica_voice *voice)
{
	return voice->run_count && (voice->data_end > voice->play ||
		voice->runs[voice->run_count - 1][0] == voice->data_end);
}

/* whether span's frames go on from those before data_end as they are */
static int span_continues(const struct dc_aica_voice *voice, const struct dc_aica_span *span)
{
	int side;

	if (span_format(span) != voice->format)
		return 0;
	if (voice->format != DC_AICA_FORMAT_ADPCM)
		return 1;
	if (span->blob == voice->blob && span->frame == voice->blob_frame)
		return 1;
	/* (a piece of a chain: encoded on from the state its predecessor ends in) */
	if (!voice->state_known || (voice->data_end & (voice->unit - 1)))
		return 0;
	for (side = 0; side < voice->channel_count; side++)
	{
		struct dc_aica_seek seek;

		if (!blob_state(span->blob, side, span->frame, &seek) || seek.previous != voice->state_previous[side] ||
			seek.quant != voice->state_quant[side])
		{
			return 0;
		}
	}
	return 1;
}

/* the span moved on to its blob's next frame with a seek state (by
advancing the voice's cursor past those before it); FALSE if there is none
in the frames queued, which are skipped */
static int span_to_seek(struct dc_aica_voice *voice, struct dc_aica_span *span)
{
	unsigned long interval = span->blob->seek_interval, skip;

	if (!interval || span->blob->format != DC_AICA_FORMAT_ADPCM)
		return 0;
	skip = (interval - span->frame % interval) % interval;
	if (!skip)
		return 1;
	if (skip >= voice->available || span->frame + skip >= span->blob->frames)
	{
		skip = span->frames < voice->available ? span->frames : voice->available;
		aica.advance(voice->owner, skip);
		voice->available -= skip;
		return 0;
	}
	aica.advance(voice->owner, skip);
	voice->available -= skip;
	return aica.span(voice->owner, 0, span) != 0 && span->blob && span->frame % interval == 0;
}

/* a new run of ADPCM from the ring's position start, where the decoder is
in the state the voice says (state or hold): a bridge to the span's first
state if it isn't that, then the data */
static void adpcm_run_begin(struct dc_aica_voice *voice, unsigned long start, const struct dc_aica_span *span,
	const int *previous, const int *quant)
{
	unsigned long frames = 0;
	int side;

	for (side = 0; side < voice->channel_count; side++)
	{
		struct dc_aica_seek seek;

		blob_state(span->blob, side, span->frame, &seek);
		if (seek.previous != previous[side] || seek.quant != quant[side])
		{
			int length = bridge_frames(quant[side], seek.path);

			if ((unsigned long)length > frames)
				frames = length;
		}
	}
	if (frames)
	{
		for (side = 0; side < voice->channel_count; side++)
		{
			struct dc_aica_seek seek;
			int p = previous[side], q = quant[side], residual;

			blob_state(span->blob, side, span->frame, &seek);
			bridge_write((int)frames, &p, &q, seek.previous, seek.path);
			ring_store(voice, side, start, bridge_stage, frames / 2);
			/* (phase SD: carried, the bridge began where the decoder is; else what it was off by stays too) */
			residual = p - seek.previous;
			voice->drift[side] = SOUND_CARRY ? residual : voice->drift[side] + residual;
			if (residual < 0)
				residual = -residual;
			if (residual > drift_residual_most)
				drift_residual_most = residual;
		}
		aica.bridges++;
		TRAFFIC(bridges, 1);
		N145(N145_SETTLES, 1); /* (n145: a bridge with a path; settles = bridges - this) */
#ifdef DC_AICA_TRACE
		printf("aica: %p bridge of %lu at %lu to frame %lu t=%llu\n", voice->owner, frames, start, span->frame,
			aica.now / 1000);
#endif
	}
	else if (SOUND_CARRY)
	{
		/* (previous is the span's own) */
		for (side = 0; side < voice->channel_count; side++)
			voice->drift[side] = 0;
	}
	/* (the decoder is in the span's state now but for the bridge's
	residual, voice->drift, which the data carries on with) */
	run_begin(voice, start + frames);
	voice->blob = span->blob;
	voice->blob_frame = span->frame;
	state_after_data(voice);
	if (voice->write < voice->data_end)
		voice->write = voice->data_end;
}

/* (phase SD) whether an ADPCM voice's data_end is under the guard ahead of the AICA, with frames before it (a run
just begun was placed past the guard, or before key-on) */
static int feed_at_edge(const struct dc_aica_voice *voice)
{
	if (voice->format != DC_AICA_FORMAT_ADPCM || voice->runs[voice->run_count - 1][0] == voice->data_end ||
		voice->data_end >= voice->play + guard_frames(voice))
	{
		return 0;
	}
	dc_aica_edges++;
	return SOUND_EDGE_GUARD;
}

/* the voice's ring written up to the lead ahead of its position: its
frames, then silence */
static int voice_feed(struct dc_aica_voice *voice)
{
	unsigned long lead = data_lead_of(voice);
	unsigned long target = voice->play + lead;
	unsigned long low = lead / 2;
	int rounds;

	/* a voice is fed in large pieces: left alone while what is written of
	it reaches half its lead ahead of the AICA (81 ms) and its frames do
	too, or none are waiting; then written to its lead. Fed a sound's
	frames each update (about 220 bytes a channel) every voice cost a
	transfer, a read from sound RAM, and its settling unit worked out again,
	ten times a second: Damnation's five ambient voices were its 16.7 ms of
	sound on the console (2026-10-20). Written in pieces this large the
	frames go by DMA. The same frames go to the same places */
	if (!dc_aica_legacy && voice->run_count && voice->write >= voice->play + low &&
		(voice->data_end >= voice->play + low || voice_ahead(voice, voice->play) >= voice->available))
	{
		N145(N145_FEED_IDLE, 1);
		return FEED_OK;
	}
	N145(N145_FEED_WORK, 1);

	for (rounds = 0; rounds < 64 && voice->data_end < target; rounds++)
	{
		unsigned long ahead = voice_ahead(voice, voice->play), frames;
		struct dc_aica_span span;
		struct dc_aica_seek first_seek;

		if (ahead >= voice->available)
			break;
		if (!aica.span(voice->owner, ahead, &span))
			break;
		if (data_ahead(voice) && span_continues(voice, &span) && !feed_at_edge(voice))
		{
			/* on from the run's last unit (its frames written again, as
			they were); unless the AICA is already in it */
			unsigned long base = align_down(voice, voice->data_end), back = voice->data_end - base;

			if (back && base < voice->play)
				break;
			frames = target - base;
			if (voice->format == DC_AICA_FORMAT_ADPCM)
			{
				/* (the blob's frames, the unit's before data_end too) */
				unsigned long count = span.frames + back;

				if (count > frames)
					count = frames;
				count = align_up(voice, count);
				if (span.frame - back + count > span.blob->frames)
					count = align_up(voice, span.blob->frames - (span.frame - back));
				ring_write_blob(voice, base, span.blob, span.frame - back, count);
				count = count - back < span.frames ? count - back : span.frames;
				aica.frames_written += count;
				aica.adpcm_frames += count;
				voice->blob = span.blob;
				voice->blob_frame = span.frame + count;
				run_extend(voice, voice->data_end + count);
			}
			else
			{
				unsigned long got = ring_write_pcm(voice, base, ahead - back, frames);

				if (got <= back)
					break;
				run_extend(voice, base + got);
			}
			if (voice->format == DC_AICA_FORMAT_ADPCM)
				state_after_data(voice);
			continue;
		}

		/* PCM after ADPCM (a piece the sound cache has only as the Xbox's
		samples): on in ADPCM, encoded here, where the decoder's state is
		known */
		if (data_ahead(voice) && voice->format == DC_AICA_FORMAT_ADPCM && !span.blob && voice->state_known &&
			!(voice->data_end & (voice->unit - 1)) && !feed_at_edge(voice))
		{
			unsigned long got = ring_write_encoded(voice, voice->data_end, ahead, target - voice->data_end);

			if (got)
			{
				run_extend(voice, voice->data_end + got);
				if (voice->write < voice->data_end)
					voice->write = voice->data_end;
				continue;
			}
		}

		/* what follows doesn't go on from what was written */
		if (data_ahead(voice))
		{
			/* a sound after another while the ring still plays the first:
			bridged where the first ends, if there is time and the
			decoder's state there is known; else after the settling unit
			that follows it (written already), from the hold, if the AICA
			has yet to reach that */
			if (voice->format == DC_AICA_FORMAT_ADPCM && span.blob && span.blob->format == DC_AICA_FORMAT_ADPCM &&
				blob_state(span.blob, 0, span.frame, &first_seek))
			{
				if (voice->state_known && !(voice->data_end & (voice->unit - 1)) &&
					voice->data_end >= voice->play + ADPCM_BRIDGE_MAXIMUM + guard_frames(voice))
				{
					int previous[2] = { voice->state_previous[0], voice->state_previous[1] };

					if (SOUND_CARRY)
					{
						previous[0] = clamp16(previous[0] + voice->drift[0]);
						previous[1] = clamp16(previous[1] + voice->drift[1]);
					}
					adpcm_run_begin(voice, voice->data_end, &span, previous, voice->state_quant);
					continue;
				}
				if (voice->hold_known && voice->hold_from == align_up(voice, voice->data_end) + ADPCM_BRIDGE_UNIT &&
					voice->write >= voice->hold_from && voice->hold_from >= voice->play + guard_frames(voice))
				{
					int quant[2] = { ADPCM_QUANT_MINIMUM, ADPCM_QUANT_MINIMUM };

					adpcm_run_begin(voice, voice->hold_from, &span, voice->hold_previous, quant);
					dc_aica_late++;
					continue;
				}
			}
			if (voice->close < 0)
				voice->close = (long)(voice->data_end - voice->play);
			break; /* (it plays out first) */
		}
		/* ran dry, or starting: a new run, from the start of the ring at
		key-on, else ahead of where the AICA is */
		if (span_format(&span) != voice->format)
			return FEED_RESTART;
		if (voice->run_count)
			TRAFFIC(underruns, 1);
		if (voice->run_count)
		{
			unsigned long long now = timer_us_gettime64();
			long gap = (long)(voice->play + guard_frames(voice)) - (long)voice->data_end;

			dc_aica_underruns++;
#if defined(ARM7_BUILT) && defined(HALO_DC_SOUND_ARM7_DIAG)
			printf("a2-diag: underrun ms=%lu ch=%d gap_ms=%ld\n", (unsigned long)timer_ms_gettime64(), voice->channels[0],
				gap * 1000 / (long)(voice->frequency ? voice->frequency : 1));
#endif
			dc_aica_last_underrun.tag = span.blob ? span.blob->tag_index : 0xFFFF;
			dc_aica_last_underrun.permutation = span.blob ? span.blob->permutation : 0xFFFF;
			dc_aica_last_underrun.gap_ms = gap * 1000 / (long)(voice->frequency ? voice->frequency : 1);
			dc_aica_last_underrun.close_ms = voice->close < 0 ? -1 :
				voice->close * 1000 / (long)(voice->frequency ? voice->frequency : 1);
			dc_aica_last_underrun.wait_ms = last_read_wait_ms;
			dc_aica_last_underrun.read_ms = last_read_ms;
			dc_aica_last_underrun.age_ms = last_read_end ? (long)((now - last_read_end) / 1000) : -1;
		}
#ifdef DC_AICA_TRACE
		if (voice->run_count)
			printf("aica: %p underrun at %lu t=%llu\n", voice->owner, voice->play, aica.now / 1000);
#endif
		if (voice->format == DC_AICA_FORMAT_ADPCM)
		{
			static const int key_on_previous[2] = { 0, 0 };
			static const int key_on_quant[2] = { ADPCM_QUANT_MINIMUM, ADPCM_QUANT_MINIMUM };
			unsigned long start;

			if (!span_to_seek(voice, &span))
				continue; /* (its frames before the next seek state skipped) */
			if (!voice->run_count && !voice->write)
			{
				adpcm_run_begin(voice, 0, &span, key_on_previous, key_on_quant);
				continue;
			}
			if (!voice->hold_known)
				return FEED_RESTART;
			/* (a late join too, after the data has run out) */
			dc_aica_late++;
			start = align_up(voice, voice->play + guard_frames(voice));
			if (start < voice->hold_from)
				start = voice->hold_from;
			{
				int quant[2] = { ADPCM_QUANT_MINIMUM, ADPCM_QUANT_MINIMUM };

				adpcm_run_begin(voice, start, &span, voice->hold_previous, quant);
			}
			continue;
		}
		run_begin(voice, voice->write ? align_up(voice, voice->play + guard_frames(voice)) : 0);
		voice->blob = span.blob;
		voice->blob_frame = span.frame;
		frames = ring_write_pcm(voice, voice->data_end, ahead, target - voice->data_end);
		if (!frames)
			break;
		run_extend(voice, voice->data_end + frames);
	}
	ring_write_silence(voice, SOUND_LONG_LEAD ? voice->play + lead_of(voice) : target);
	return FEED_OK;
}

/* the voice keyed on, from the start of its channels' rings, in the
format of its first frames */
static void voice_start(struct dc_aica_voice *voice, const int *channels, int count)
{
	struct dc_aica_span span;
	int side;

	voice->format = aica.span(voice->owner, 0, &span) && span.blob ? span.blob->format : DC_AICA_FORMAT_PCM16;
	voice->ring_frames = ring_frames_of(voice->format);
	voice->unit = voice->format == DC_AICA_FORMAT_ADPCM ? DC_AICA_UNIT_BYTES * 2 :
		voice->format == DC_AICA_FORMAT_PCM8 ? DC_AICA_UNIT_BYTES : DC_AICA_UNIT_BYTES / 2;
	voice->channel_count = count;
	voice->play = voice->write = voice->data_end = 0;
	voice->close = -1;
	voice->run_count = 0;
	voice->blob = NULL;
	voice->blob_frame = 0;
	voice->state_known = voice->hold_known = 0;
	voice->hold_from = 0;
	voice->drift[0] = voice->drift[1] = 0;
	voice->position = 0;
	voice->position_us = aica.now;
	for (side = 0; side < count; side++)
	{
		voice->channels[side] = channels[side];
		aica.owners[channels[side]] = voice;
		if (++aica.busy > aica.busy_peak)
			aica.busy_peak = aica.busy;
		/* (the driver sets it at key-on too; until then the position read
		is not the last sound's) */
#ifdef ARM7_BUILT
		/* (A2: the start op's number does that) */
		if (!ARM7)
#endif
		g2_write_32(SPU_RAM_UNCACHED_BASE + DC_AICA_CHANNEL_RECORD(channels[side]) +
			offsetof(aica_channel_t, pos), 0);
	}
	voice_feed(voice);
	for (side = 0; side < count; side++)
	{
		channel_start(voice, channels[side], voice->volumes_wanted[side], voice->pans_wanted[side]);
		voice->volumes[side] = voice->volumes_wanted[side];
		voice->pans[side] = voice->pans_wanted[side];
	}
	voice->frequency = voice->frequency_wanted;
	voice->waiting = 0;
	voice->fraction = 0;
	aica.starts++;
	TRAFFIC(starts, 1);
#ifdef DC_AICA_TRACE
	printf("aica: %p start %d ch %lu Hz %s, %lu queued t=%llu\n", voice->owner, count, voice->frequency,
		voice->format == DC_AICA_FORMAT_ADPCM ? "adpcm" : voice->format == DC_AICA_FORMAT_PCM8 ? "pcm8" : "pcm16",
		voice->available, aica.now / 1000);
#endif
}

/* ---------- interface */

int dc_aica_sound_initialize(dc_aica_span_function span, dc_aica_advance_function advance)
{
	int channel;

	if (aica.initialized)
		return aica.channel_total > 0;
	aica.initialized = 1;
	aica.span = span;
	aica.advance = advance;
	if (SND_INIT() < 0)
	{
		printf("aica: no sound driver; sound is silent\n");
		return 0;
	}
	for (channel = 0; channel < DC_AICA_CHANNELS; channel++)
	{
		uint32_t ring = snd_mem_malloc(DC_AICA_RING_BYTES);

		if (!ring)
			break;
		spu_memset_sq(ring, 0, DC_AICA_RING_BYTES);
		aica.rings[channel] = ring;
	}
	aica.channel_total = channel;
	aica.last = aica.reported = timer_us_gettime64();
	printf("aica: %d channels, %d KB of rings, %lu KB of sound RAM free\n", aica.channel_total,
		aica.channel_total * DC_AICA_RING_BYTES / 1024, (unsigned long)(snd_mem_available() / 1024));
	return aica.channel_total > 0;
}

void dc_aica_voice_initialize(struct dc_aica_voice *voice, void *owner)
{
	memset(voice, 0, sizeof(*voice));
	voice->owner = owner;
	voice->channels[0] = voice->channels[1] = -1;
}

void dc_aica_voice_stop(struct dc_aica_voice *voice)
{
	if (voice->channel_count)
		voice_release(voice);
	voice->waiting = 0;
	voice->fraction = 0;
	voice->wanted = 0;
}

void dc_aica_update_begin(void)
{
	static int prioritized = 0;

	if (!prioritized)
	{
		/* the sound thread ahead of the game's, so a long frame does not
		starve the rings (it sleeps 10 ms between updates) */
		thd_set_prio(thd_get_current(), PRIO_DEFAULT - 1);
		prioritized = 1;
	}
	aica.now = timer_us_gettime64();
#ifdef HALO_DC_SOUND_AB
	/* (the queue is empty here: a switch between updates is clean) */
	dc_aica_legacy = (int)((aica.now / 30000000ULL) & 1);
#endif
	aica.elapsed = (unsigned long)(aica.now - aica.last);
	aica.last = aica.now;
#if defined(HALO_DC_SOUND_CEILING_AB)
	sound_clock_only = DC_AB3(DC_AB3_SOUND_CLOCK_ONLY) != 0;
#endif
	if (aica.elapsed > dc_aica_gap_most_us)
		dc_aica_gap_most_us = aica.elapsed;
#ifdef HALO_DC_SAMPLE_PROFILE
	if (aica.elapsed > dc_aica_traffic.gap_most_us)
		dc_aica_traffic.gap_most_us = aica.elapsed;
#endif
	aica.candidate_count = 0;
	aica.waiting = 0;
#ifdef HALO_DC_PROBE_SOUND_MISREAD
	misread_updates++;
#endif
	TRAFFIC(updates, 1);
	deferring = 1;
	deferred_count = 0;
#ifdef ARM7_BUILT
	/* (A2: the path read once an update; from the ops to today's path, the ARM's queue emptied first) */
	arm7_was = arm7;
	arm7 = arm7_ready && ARM7_WANTED;
	if (arm7_was && !arm7)
		arm7_drain();
#ifdef HALO_DC_SOUND_ARM7_DIAG
	if (arm7_ready && !arm7)
		arm7_diag_print();
#endif
	if (arm7)
	{
		arm7_sound_thread = thd_get_current();
		mutex_lock(&arm7_mutex);
		arm7_held = 1;
		arm7_positions_read();
#ifdef HALO_DC_SOUND_ARM7_DIAG
		arm7_diag_print();
#endif
		return;
	}
#endif
	/* the commands of the update taken together */
	snd_sh4_to_aica_stop();
}

/* a gain of 0 to 1 as the driver's volume, 0 to 255 */
static int volume_from_gain(float gain)
{
	int volume = (int)(gain * 255.0f + 0.5f);

	return volume < 0 ? 0 : volume > 255 ? 255 : volume;
}

/* the driver's pan (0 left, 128 centre, 255 right) that sets a mono voice's
gains to the left and right, the quieter side 3 dB down a step of the
AICA's */
static int pan_from_gains(float left, float right)
{
	float louder = left > right ? left : right, quieter = left > right ? right : left;
	int level;

	if (louder <= 0.0f)
		return 128;
	level = quieter <= 0.0f ? 15 : (int)(-20.0f * log10f(quieter / louder) / 3.0f + 0.5f);
	if (level > 15)
		level = 15;
	if (!level)
		return 128;
	return left > right ? 0x7f - 8 * level : 0x80 + 8 * level;
}

/* the channels' positions read, the voice's play cursor moved on and its
ring fed; FALSE if it played out and gave its channels back */
static int voice_hardware_update(struct dc_aica_voice *voice)
{
#ifdef ARM7_BUILT
	unsigned short position = ARM7 ? arm7_position(voice->channels[0]) : snd_get_pos(voice->channels[0]);
#else
	unsigned short position = snd_get_pos(voice->channels[0]);
#endif
	unsigned long delta = (unsigned long)(position - voice->position) & (voice->ring_frames - 1);
	unsigned long long since = SOUND_CURSOR_KEEP ? aica.now - voice->position_us : aica.elapsed;
	unsigned long most = (unsigned long)(since * voice->frequency / 1000000ULL) * 2 + 1024;
	unsigned long old_play = voice->play, played;

	if (SOUND_CURSOR_KEEP)
	{
		/* (refused: a misread, or a position the driver had not yet set at key-on; the cursor stays) */
		if (delta > most)
		{
			delta = 0;
			dc_aica_positions_refused++;
		}
		else
		{
			voice->position = position;
			voice->position_us = aica.now;
		}
	}
	else
	{
		/* (a position the driver had not yet set at key-on; counted as SD's refusals would be) */
		if (delta > most)
		{
			delta = most;
			dc_aica_positions_refused++;
		}
		voice->position = position;
	}
	voice->play += delta;
	played = voice_ahead(voice, old_play) - voice_ahead(voice, voice->play);
	N145(N145_HARDWARE, 1);
	if (played)
	{
		if (played > voice->available)
			played = voice->available;
		N145(N145_ADVANCES, 1);
		aica.advance(voice->owner, played);
		voice->available -= played;
	}
	if (voice->play >= voice->data_end && !voice->available)
	{
#ifdef DC_AICA_TRACE
		printf("aica: %p dry at %lu (%lu written) t=%llu\n", voice->owner, voice->play, voice->data_end, aica.now / 1000);
#endif
		voice_release(voice);
		return 0;
	}
	voice_settings_send(voice);
	if (voice_feed(voice) == FEED_RESTART)
	{
		/* (keyed on again in the format of what follows, at this update's
		end) */
#ifdef DC_AICA_TRACE
		printf("aica: %p restart at %lu t=%llu\n", voice->owner, voice->play, aica.now / 1000);
#endif
		voice_release(voice);
		aica.restarts++;
		TRAFFIC(restarts, 1);
		dc_aica_restarts++;
#if defined(ARM7_BUILT) && defined(HALO_DC_SOUND_ARM7_DIAG)
		printf("a2-diag: restart ms=%lu\n", (unsigned long)timer_ms_gettime64());
#endif
		return 0;
	}
	return 1;
}

void dc_aica_voice_update(struct dc_aica_voice *voice, const struct dc_aica_voice_state *state)
{
	int count = state->channels == 2 ? 2 : 1;
#ifdef HALO_DC_PROBE_N145_COUNT
	int was_volume0 = voice->volumes_wanted[0], was_volume1 = voice->volumes_wanted[1];
	int was_pan0 = voice->pans_wanted[0];
#endif

	voice->wanted = 0;
	voice->available = state->available;
	voice->frequency_wanted = state->frequency;
	TRAFFIC(voices, 1);
#ifdef SND_B_BUILT
	/* port: phase SND's B (N145): the volumes and pan are a function of the two gains and the count */
	if (SND_FIX_B && voice->quant_valid && voice->quant_count == count && voice->quant_left == state->left &&
		voice->quant_right == state->right)
	{
#ifdef HALO_DC_SOUND_GAINS_CHECK
		/* (PROBE, --sound-gains-check: the kept volumes and pan against fresh ones) */
		static unsigned long reused, differences;
		int volume0, volume1 = 0, pan0, pan1 = 0;

		if (count == 2)
		{
			volume0 = volume_from_gain(state->left);
			volume1 = volume_from_gain(state->right);
			pan0 = 0;
			pan1 = 255;
		}
		else
		{
			volume0 = volume_from_gain(state->left > state->right ? state->left : state->right);
			pan0 = pan_from_gains(state->left, state->right);
		}
		if (volume0 != voice->volumes_wanted[0] || pan0 != voice->pans_wanted[0] ||
			(count == 2 && (volume1 != voice->volumes_wanted[1] || pan1 != voice->pans_wanted[1])))
		{
			if (differences++ < 8)
				printf("sound-gains: DIFFERENCE (aica quant)\n");
		}
		if (++reused % 5000 == 1)
			printf("sound-gains: %lu aica quants reused, %lu differences\n", reused, differences);
#endif
	}
	else
#endif
	if (count == 2)
	{
		voice->volumes_wanted[0] = volume_from_gain(state->left);
		voice->volumes_wanted[1] = volume_from_gain(state->right);
		voice->pans_wanted[0] = 0;
		voice->pans_wanted[1] = 255;
	}
	else
	{
		voice->volumes_wanted[0] = volume_from_gain(state->left > state->right ? state->left : state->right);
		voice->pans_wanted[0] = pan_from_gains(state->left, state->right);
	}
#ifdef SND_B_BUILT
	voice->quant_left = state->left;
	voice->quant_right = state->right;
	voice->quant_count = count;
	voice->quant_valid = 1;
#endif
#ifdef HALO_DC_PROBE_N145_COUNT
	N145(N145_VOICE_UPDATES, 1);
	if (was_volume0 == voice->volumes_wanted[0] && was_pan0 == voice->pans_wanted[0] &&
		(count == 1 || was_volume1 == voice->volumes_wanted[1]))
		N145(N145_QUANT_SAME, 1);
#endif
	voice->priority = (unsigned long)(voice->volumes_wanted[0] > voice->volumes_wanted[count - 1] ?
		voice->volumes_wanted[0] : voice->volumes_wanted[count - 1]) + (state->spatial ? 0 : 256);

	if (state->paused || !aica.channel_total || !state->frequency)
	{
		/* (paused, it plays from its cursor when it goes on) */
		dc_aica_voice_stop(voice);
		return;
	}
	if (voice->channel_count && voice->channel_count != count)
		voice_release(voice);
	if (SOUND_CLOCK_ONLY && voice->channel_count)
	{
		/* (N97's probe: given back, moved on by the clock from this update, as a voice stolen is) */
		voice_release(voice);
		voice->waiting = 1;
	}
	if (voice->channel_count)
	{
		if (voice_hardware_update(voice) || !voice->available)
			return;
		/* (given back to start again: it asks for channels below, not
		moved on by the clock) */
		voice->waiting = 0;
	}
	if (!voice->available)
	{
		voice->waiting = 0;
		voice->fraction = 0;
		return;
	}
	if (voice->waiting)
	{
		/* without channels since the last update: moved on by the clock */
		unsigned long long total = (unsigned long long)aica.elapsed * voice->frequency_wanted + voice->fraction;
		unsigned long frames = (unsigned long)(total / 1000000ULL);

		voice->fraction = (unsigned long)(total % 1000000ULL);
		if (frames > voice->available)
			frames = voice->available;
		if (frames)
		{
			aica.advance(voice->owner, frames);
			voice->available -= frames;
		}
		if (!voice->available)
		{
			voice->waiting = 0;
			return;
		}
	}
	voice->waiting = 1;
	aica.waiting++;
	/* (an inaudible voice only moves on) */
	if (voice->priority % 256 && aica.candidate_count < DC_AICA_MAXIMUM_CANDIDATES)
	{
		voice->wanted = count;
		aica.candidates[aica.candidate_count++] = voice;
	}
}

/* free channels into channels, up to count; how many */
static int channels_free(int *channels, int count)
{
	int channel, found = 0;

	for (channel = 0; channel < aica.channel_total && found < count; channel++)
	{
		if (!aica.owners[channel])
			channels[found++] = channel;
	}
	return found;
}

/* the playing voice of the lowest priority, if under priority */
static struct dc_aica_voice *voice_to_steal(unsigned long priority)
{
	struct dc_aica_voice *lowest = NULL;
	int channel;

	for (channel = 0; channel < aica.channel_total; channel++)
	{
		struct dc_aica_voice *voice = aica.owners[channel];

		if (voice && (!lowest || voice->priority < lowest->priority))
			lowest = voice;
	}
	return lowest && lowest->priority + DC_AICA_STEAL_MARGIN < priority ? lowest : NULL;
}

void dc_aica_update_end(void)
{
	int index, position;

	/* the voices wanting channels, the highest priority first */
	for (index = 1; index < aica.candidate_count; index++)
	{
		struct dc_aica_voice *voice = aica.candidates[index];

		for (position = index; position > 0 && aica.candidates[position - 1]->priority < voice->priority; position--)
			aica.candidates[position] = aica.candidates[position - 1];
		aica.candidates[position] = voice;
	}
	for (index = 0; index < aica.candidate_count; index++)
	{
		struct dc_aica_voice *voice = aica.candidates[index];
		int channels[2], found;

		/* (N97's probe: no voice keyed on) */
		if (SOUND_CLOCK_ONLY)
			break;
		found = channels_free(channels, voice->wanted);

		while (found < voice->wanted)
		{
			struct dc_aica_voice *stolen = voice_to_steal(voice->priority);

			if (!stolen)
				break;
			/* (moved on by the clock from the next update) */
			voice_release(stolen);
			stolen->waiting = 1;
			aica.steals++;
			TRAFFIC(steals, 1);
			found = channels_free(channels, voice->wanted);
		}
		if (found == voice->wanted)
		{
			voice_start(voice, channels, found);
			aica.waiting--;
		}
	}
	deferring = 0;
	/* (the commands go to the AICA after the transfers: dc_aica_update_transfer) */

	if (aica.now - aica.reported >= DC_AICA_REPORT_MICROSECONDS)
	{
		int channel, busy = 0, drift_most = 0;

		for (channel = 0; channel < aica.channel_total; channel++)
		{
			struct dc_aica_voice *owner = aica.owners[channel];

			busy += owner != NULL;
			if (owner && owner->format == DC_AICA_FORMAT_ADPCM)
			{
				int side;

				for (side = 0; side < owner->channel_count; side++)
				{
					int drift = owner->drift[side] < 0 ? -owner->drift[side] : owner->drift[side];

					if (drift > drift_most)
						drift_most = drift;
				}
			}
		}
		dc_aica_drift_now = drift_most;
		if (drift_most > dc_aica_drift_peak)
			dc_aica_drift_peak = drift_most;
#ifndef HALO_DC_PERF_HEADLESS /* (port: not printed in a --perf-headless build, which prints nothing periodic while it measures) */
		printf("aica: channels=%d/%d (most %d) waiting=%d starts=%lu steals=%lu restarts=%lu underruns=%lu late=%lu bridges=%lu "
			"encoded=%lu frames=%lu adpcm=%lu peak=%lu cache_kb=%lu cache_us=%lu read_kb=%lu read_us=%lu drift_most=%d "
			"residual_most=%d refused=%lu edges=%lu\n", busy, aica.channel_total,
			aica.busy_peak, aica.waiting, aica.starts, aica.steals, aica.restarts, dc_aica_underruns, dc_aica_late, aica.bridges, aica.encoded,
			aica.frames_written, aica.adpcm_frames,
			aica.peak, sound_cache.written / 1024, sound_cache.write_us, sound_cache.read / 1024, sound_cache.read_us, drift_most,
			drift_residual_most, dc_aica_positions_refused, dc_aica_edges);
#endif
		drift_residual_most = 0;
		aica.reported = aica.now;
		aica.busy_peak = aica.busy;
		aica.frames_written = 0;
		aica.adpcm_frames = 0;
		aica.peak = 0;
		sound_cache.written = sound_cache.write_us = sound_cache.read = sound_cache.read_us = 0;
	}
}

/* the update's queued transfers made, the lock let go, and then its
commands to the AICA (a channel keyed on finds its ring written) */
/* (its own stage: the queue is made inside an immediate write too, whose
frames are in the channels' stages) */
static short deferred_stage[DC_AICA_STAGE_FRAMES + 32] __attribute__((aligned(32)));

static void deferred_run(struct deferred_transfer const *transfer)
{
	if (transfer->source)
	{
		sound_stage(deferred_stage, transfer->source, transfer->bytes);
		sound_ram_write(transfer->offset, deferred_stage, transfer->bytes);
	}
	else
	{
		sound_ram_fill(transfer->offset, transfer->pattern, transfer->bytes);
	}
}

void dc_aica_update_transfer(void)
{
	int index;

#ifdef ARM7_BUILT
	if (ARM7)
	{
		/* (A2: the update's ops to the ARM) */
		arm7_flush();
		arm7_held = 0;
		mutex_unlock(&arm7_mutex);
		return;
	}
#endif
	for (index = 0; index < deferred_count; index++)
		deferred_run(&deferred[index]);
	deferred_count = 0;
	snd_sh4_to_aica_start();
}

/* ---------- converted packets */

/* the game's struct sound_permutation (sound_definitions.h): its sound
cache address (xbox_sound_cache.c cache_base_address, unknown1) and its
samples' tag_data (size, pad, file_offset) */
#define PERMUTATION_CACHE_BASE_ADDRESS 48
#define PERMUTATION_SAMPLES_SIZE 64
#define PERMUTATION_SAMPLES_FILE_OFFSET 72
#define XBOX_ADPCM_BLOCK_BYTES 36
#define XBOX_ADPCM_BLOCK_FRAMES 64

/* why the last packet was not a converted sound's (dsound_sdl.c's tally of
packets decoded on the SH-4): 1 no permutation, 2 no cache base, 3 not in
the sound cache, 4 not a converted blob, 5 past the sound's end */
int dc_aica_unconverted_reason;

int dc_aica_packet_converted(const void *context, const void *buffer, unsigned long size, int adpcm,
	unsigned long channels, const struct dc_aica_blob **blob, unsigned long *first_frame, unsigned long *frames)
{
	const unsigned char *permutation = context;
	struct dc_aica_blob header;
	struct blob_copy *copy;
	const struct dc_aica_blob *found;
	unsigned long base, offset, block_bytes, block_frames;
	uint32_t magic;

	if (!permutation)
		return (dc_aica_unconverted_reason = 1, 0);
	base = *(const uint32_t *)(permutation + PERMUTATION_CACHE_BASE_ADDRESS);
	if (!base || base & 31 || (uintptr_t)buffer < base)
		return (dc_aica_unconverted_reason = 2, 0);
	/* port: the blob is in the sound cache (sound RAM): its header read
	into its page's copy, which the voices hold (above) */
	if (!sound_cache.copies || base < sound_cache.base || base - sound_cache.base >= sound_cache.size)
		return (dc_aica_unconverted_reason = 3, 0);
	sound_read(&header, base, sizeof(header));
	memcpy(&magic, header.magic, sizeof(magic));
	if (magic != DC_AICA_BLOB_MAGIC ||
		header.xbox_file_offset != *(const uint32_t *)(permutation + PERMUTATION_SAMPLES_FILE_OFFSET) ||
		header.xbox_size != *(const uint32_t *)(permutation + PERMUTATION_SAMPLES_SIZE) ||
		header.channels != channels)
	{
#ifndef HALO_DC_PERF_HEADLESS
		/* (phase SD: what was there, once an address, the first few) */
		static unsigned long told_bases[200];
		static int told;
		int index;

		for (index = 0; index < told && told_bases[index] != base; index++)
			;
		if (index == told && told < 200)
		{
			told_bases[told++] = base;
			printf("aica: not converted: base %08lx (page %lu) magic %08lx file %08lx want %08lx size %lu want %lu "
				"channels %lu want %lu frames %lu t=%llu\n", base, (base - sound_cache.base) >> SOUND_CACHE_PAGE_BITS,
				(unsigned long)magic, (unsigned long)header.xbox_file_offset,
				(unsigned long)*(const uint32_t *)(permutation + PERMUTATION_SAMPLES_FILE_OFFSET),
				(unsigned long)header.xbox_size, (unsigned long)*(const uint32_t *)(permutation + PERMUTATION_SAMPLES_SIZE),
				(unsigned long)header.channels, channels, (unsigned long)header.frames, aica.now / 1000);
		}
#endif
		return (dc_aica_unconverted_reason = 4, 0);
	}
	copy = &sound_cache.copies[(base - sound_cache.base) >> SOUND_CACHE_PAGE_BITS];
	if (copy->address != base || memcmp(&copy->header, &header, sizeof(header)))
	{
		copy->header = header;
		copy->address = base;
	}
	found = &copy->header;
	offset = (uintptr_t)buffer - base;
	if (offset + size > found->xbox_size)
		return (dc_aica_unconverted_reason = 5, 0);
	block_bytes = adpcm ? XBOX_ADPCM_BLOCK_BYTES * channels : 2 * channels;
	block_frames = adpcm ? XBOX_ADPCM_BLOCK_FRAMES : 1;
	*first_frame = offset / block_bytes * block_frames;
	*frames = size / block_bytes * block_frames;
	if (*first_frame > found->frames)
		*first_frame = found->frames;
	if (*frames > found->frames - *first_frame)
		*frames = found->frames - *first_frame;
	*blob = found;
	return 1;
}
