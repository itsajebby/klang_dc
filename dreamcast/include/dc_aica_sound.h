/*
DC_AICA_SOUND.H

The game's DirectSound voices on the AICA's hardware channels (the log, the project log,
"Audio on the AICA"). dsound_sdl.c keeps the game's side, its streams and
their packets, and the 3D maths that make a voice's gains (voice_gains); this
plays each voice on one AICA channel (two for a stereo voice) from a ring in
sound RAM, fed from its packets about every 10 ms on the sound thread, and
tells dsound_sdl.c how many of their frames the AICA has played, so that the
packets complete as the game expects.

A packet is either a converted sound's (the map converter's sounds plug-in,
FORMAT.md "SNDS": the game's sound cache holds the blob below in place of the
Xbox samples, dc_sounds.h), which goes into the ring as it is, AICA ADPCM
for nearly all of them; or the Xbox's, decoded to 16-bit PCM on the CPU when
the game submits it, the fallback.

Plain C, no floats passed by value: dsound_sdl.c is built with the game's
ABI, this with KOS's.
*/

#ifndef __HALO_DC_AICA_SOUND_H
#define __HALO_DC_AICA_SOUND_H

#include <stdint.h>
#include "dc_sound_fixes.h" /* port: phase SND: N145's four fixes (SND_B_BUILT below) */

/* the formats of a ring, and of a converted sound (the AICA's AICA_SM_*;
ADPCM plays as AICA_SM_ADPCM_LS, its decoder's state going on round the
ring) */
enum
{
	DC_AICA_FORMAT_PCM16,
	DC_AICA_FORMAT_PCM8,
	DC_AICA_FORMAT_ADPCM,
};

/* a converted sound (64 bytes; FORMAT.md, "SNDS", the blob) */
struct dc_aica_blob
{
	char magic[4];            /* "SND1" */
	uint8_t format;           /* DC_AICA_FORMAT_* */
	uint8_t channels;
	uint16_t seek_interval;   /* frames between seek states (ADPCM), else 0 */
	uint32_t frames;
	uint32_t rate;
	uint32_t xbox_file_offset; /* of the Xbox samples it replaces */
	uint32_t xbox_size;
	uint32_t channel_offset;  /* channel 0's data, from the blob (32-byte aligned) */
	uint32_t channel_stride;  /* from one channel's data to the next's */
	uint32_t seek_offset;     /* the seek states, from the blob */
	uint16_t seek_count;      /* a channel's: one every seek_interval frames, then the end's */
	uint16_t seek_entry_size; /* 12 */
	uint32_t loop_start, loop_end;
	uint16_t tag_index, pitch_range, permutation, flags;
	uint8_t reserved[8];
};

/* the ADPCM decoder's state before a frame, and the factor classes that
raise its quant from 127 to this one (FORMAT.md) */
struct dc_aica_seek
{
	int16_t previous;
	uint16_t quant;
	uint8_t path[8];
};

#define DC_AICA_BLOB_MAGIC 0x31444E53u /* "SND1" */

/* where a voice's frames are, from some frames past its play cursor: a run
of them, all in one packet */
struct dc_aica_span
{
	/* a converted sound's, from its frame `frame` on; or NULL, the frames
	at samples, 16-bit PCM interleaved by channel */
	const struct dc_aica_blob *blob;
	unsigned long frame;
	const short *samples;
	unsigned long frames;
};

/* the span of the voice's frames from skip frames past its play cursor:
its frames (0 if it has none there) */
typedef unsigned long (*dc_aica_span_function)(void *owner, unsigned long skip, struct dc_aica_span *span);
/* the voice's play cursor moved on by frames, the packets it passes
finished */
typedef void (*dc_aica_advance_function)(void *owner, unsigned long frames);

#define DC_AICA_RUNS 4

/* a voice's hardware side, in each of dsound_sdl.c's streams */
struct dc_aica_voice
{
	void *owner;
	/* its AICA channels (-1: none) and how many it plays on */
	int channels[2];
	int channel_count;
	/* its rings' format, frames and unit (frames in 32 bytes) */
	int format;
	unsigned long ring_frames, unit;
	/* frames of its ring since its channels were keyed on: played (by the
	AICA's position) and written (data or silence) */
	unsigned long play, write;
	unsigned short position;
	/* port: phase SD: when position was last taken (aica.now, us) */
	unsigned long long position_us;
	/* the runs of the ring that are the voice's own frames, in order (more
	than one where a bridge joins two), and the last's end */
	unsigned long runs[DC_AICA_RUNS][2];
	int run_count;
	unsigned long data_end;
	/* the frames data_end was ahead of the AICA when what follows came and
	could not be bridged there (the underrun log), else -1 */
	long close;
	/* where the frames before data_end came from: a converted sound and the
	frame after them in it (NULL for the CPU's PCM) */
	const struct dc_aica_blob *blob;
	unsigned long blob_frame;
	/* ADPCM: the decoder's state at data_end, if known, and from hold_from
	on (the silence written after the data holds it) */
	int state_known, hold_known;
	int state_previous[2], state_quant[2];
	unsigned long hold_from;
	int hold_previous[2];
	/* port: phase SD (an internal note): the decoder's
	previous less state_previous, what a bridge left (it ends near its
	target, not on it); carried into the next bridge, settling unit or
	encoding, which take it out. Before SD it was dropped, so it summed over
	every bridge while the channel stayed keyed on: the DC drifted to the
	rails and the decoder clipped (with --no-sound-drift-carry it is still
	counted, not carried: the probe's figure) */
	int drift[2];
	/* what the channels were last set to */
	unsigned long frequency;
	int volumes[2], pans[2];
	/* the budget's (dc_aica_update_end): its priority this update, whether
	it asked for channels, and whether it waited without them last update
	(moved on by the clock meanwhile), with the fraction of a frame left */
	unsigned long priority;
	int wanted, waiting;
	unsigned long fraction;
	/* what dc_aica_voice_update was told */
	unsigned long frequency_wanted, available;
	int volumes_wanted[2], pans_wanted[2];
#ifdef SND_B_BUILT
	/* port: phase SND's B (N145): the gains volumes_wanted and pans_wanted were made from (the same bits, the same
	volumes and pan) */
	float quant_left, quant_right;
	int quant_count, quant_valid;
#endif
};

/* a voice's state this update, from dsound_sdl.c */
struct dc_aica_voice_state
{
	unsigned long channels;   /* 1 or 2 */
	unsigned long frequency;  /* frames a second */
	/* the gains to the left and right (voice_gains), 0 to 1; a stereo
	voice's are its channels' */
	float left, right;
	int paused;
	int spatial;              /* a 3D voice (ranked under 2D ones) */
	unsigned long available;  /* frames queued past the play cursor */
};

/* the AICA's driver, the channels and their rings; FALSE if there is no
sound */
int dc_aica_sound_initialize(dc_aica_span_function span, dc_aica_advance_function advance);

void dc_aica_voice_initialize(struct dc_aica_voice *voice, void *owner);
/* the voice's channels stopped and given back (a flush, a release) */
void dc_aica_voice_stop(struct dc_aica_voice *voice);

/* an update of every voice: begin, each voice, end (which shares the
channels out); dsound_sdl.c's lock held throughout */
void dc_aica_update_begin(void);
void dc_aica_voice_update(struct dc_aica_voice *voice, const struct dc_aica_voice_state *state);
void dc_aica_update_end(void);
/* after the lock is let go: the update's large transfers, then its commands
to the AICA (dc_aica_sound.c, "transfers after the update") */
void dc_aica_update_transfer(void);

/* port: the game's sound cache in sound RAM (physical_memory_map.c): its
memory, as an address the game keeps (SPU_RAM_UNCACHED_BASE + an offset in
sound RAM; main memory if sound RAM has no room), or NULL. Nothing reads or
writes it as memory: reads into it go through main memory
(dc_aica_sound_cache_write, xbox_files.c), and a packet of the Xbox's
samples is copied out to be decoded (dc_aica_sound_cache_read, dsound_sdl.c) */
void *dc_aica_sound_cache_allocate(unsigned long size);
void dc_aica_sound_cache_free(void *base);
/* whether [address, address + size) is the sound cache's, in sound RAM */
int dc_aica_sound_cache_contains(const void *address, unsigned long size);
void dc_aica_sound_cache_read(void *destination, const void *address, unsigned long size);
void dc_aica_sound_cache_write(void *address, const void *source, unsigned long size);

/* a packet the game submits (dsound_sdl.c stream_process): if it is a
converted sound's, the blob and the frames it covers, and TRUE. context is
the packet's (the game's struct sound_permutation), buffer and size its
samples in the sound cache; adpcm and channels the stream's format. The
blob is a copy of its header in main memory (the frames are in sound RAM) */
int dc_aica_packet_converted(const void *context, const void *buffer, unsigned long size, int adpcm,
	unsigned long channels, const struct dc_aica_blob **blob, unsigned long *first_frame, unsigned long *frames);

/* a DMA read from sound RAM disagreed with the same read by words: they are
by words since (dc_aica_sound.c) */
extern int dc_aica_dma_reads_failed;
/* port: the exit's quiet sound DMA: no new sound DMA after this, and it waits (up to 500 ms) for those under way; the ms it
waited (dc_aica_sound.c) */
unsigned long dc_aica_sound_quiet_dma(void);
/* rings run dry and voices keyed on again since boot, and the longest gap
between two updates (microseconds) since the bench last set it back */
extern unsigned long dc_aica_underruns, dc_aica_restarts, dc_aica_gap_most_us;
/* sounds handed over too late to bridge where the last ended, and joined
after its settling unit instead (a few ms of its fall to silence), or
after the ring had run out (4 ms ahead of the AICA; also an underrun) */
extern unsigned long dc_aica_late;
/* port: phase SD (an internal note): channel positions refused since boot, a step past the
most the AICA can have played since the last one taken (a misread of the channel monitor, or a key-on's stale
position); the bench line's positions_refused */
extern unsigned long dc_aica_positions_refused;
/* port: phase SD: the most uncorrected ADPCM decoder drift held now and since boot (sound_drift, sound_drift_peak) */
extern int dc_aica_drift_now, dc_aica_drift_peak;
/* port: phase SD: ADPCM frames not run on from data_end since boot, it being under the guard ahead of the AICA (the
bench line's sound_edges) */
extern unsigned long dc_aica_edges;
/* port: phase SD: sound loads whose read failed, since boot (xbox_sound_cache.c; the bench line's sound_loads_failed) */
extern unsigned long halo_dc_sound_loads_failed;
#if defined(HALO_DC_SOUND_ARM7) || defined(HALO_DC_SOUND_ARM7_AB)
/* phase A2 (an internal note): the ARM7 driver's counters since the last call, printed as an
"aica-arm:" line (the A/B's, at each window's end) */
void dc_aica_arm_report(int window);
#endif
/* the last underrun: the sound that came late (tag index and permutation),
the silence it left (ms), how far ahead of the AICA the voice's frames were
when it came and could not be bridged on (ms; -1 if they had played out),
and the sound cache's last read before it: its wait in the cache file
thread's queue, its time, and how long before the underrun it ended (ms);
with the longest wait and read since boot (the --sound-log overlay) */
struct dc_aica_underrun
{
	unsigned tag, permutation;
	long gap_ms, close_ms, wait_ms, read_ms, age_ms;
};
extern struct dc_aica_underrun dc_aica_last_underrun;
extern unsigned long dc_aica_read_wait_most_ms, dc_aica_read_most_ms;
/* the sound cache's reads (a buffer in sound RAM; others are ignored):
asked for (cache_files_windows.c), begun and ended (xbox_files.c) */
void dc_aica_sound_read_requested(const void *buffer, unsigned long size);
void dc_aica_sound_read_begun(const void *buffer);
void dc_aica_sound_read_ended(const void *buffer);

/* --sound-ab: the sound as before phase 4 now (dc_aica_sound.c) */
extern int dc_aica_legacy;

#ifdef HALO_DC_SAMPLE_PROFILE
/* what the sound thread moves over the G2 bus, counted from boot (a
--sample-profile build: dc_sample_profile.c reports a window's) */
struct dc_aica_traffic
{
	unsigned long updates, voices, starts;
	unsigned long ring_bytes, silence_bytes; /* main memory to the rings, by the store queues */
	unsigned long read_bytes;                /* sound RAM to main memory (the sound cache's frames) */
	unsigned long cache_bytes;               /* the cache file's reads into sound RAM (the game thread's) */
	unsigned long commands;                  /* the driver's channel commands */
	unsigned long dma_bytes;                 /* of those, moved by the G2 bus's DMA */
	/* what could be heard: a voice's ring run dry before its next frames
	came (written again ahead of the AICA, after a bridge), a voice keyed on
	again, the bridges written, voices that lost their channels; and the
	longest time between two updates (microseconds; the lead is 163 ms) */
	unsigned long underruns, restarts, bridges, steals, gap_most_us;
};
extern struct dc_aica_traffic dc_aica_traffic;
#endif

#endif
