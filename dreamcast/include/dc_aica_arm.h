/*
DC_AICA_ARM.H

Phase A2 (an internal note): the interface between the
SH-4 and our own driver on the AICA's ARM7 (dreamcast/arm/halo_aica.c),
included by both. The driver is KOS's (its queues, channel records and clock
where KOS keeps them, so KOS's SH-4 side works against it unchanged) plus an
op queue: the SH-4 hands it each update's ring writes and channel commands
in order, and it does them inside sound RAM, where the sound cache and the
rings both are. It also keeps every channel's position in one block.

Everything here is in sound RAM offsets (the ARM's addresses), 32-bit words.
*/

#ifndef __HALO_DC_AICA_ARM_H
#define __HALO_DC_AICA_ARM_H

/* KOS's (aica_cmd_iface.h): its queues, channel records and clock */
#define DC_AICA_ARM_KOS_CMD_QUEUE  0x010000
#define DC_AICA_ARM_KOS_RESP_QUEUE 0x018000
#define DC_AICA_ARM_KOS_CHANNELS   0x020000
#define DC_AICA_ARM_KOS_CLOCK      0x021000

/* ours, in the room KOS leaves below the samples (snd_mem from 0x30000) */
#define DC_AICA_ARM_CONTROL   0x021040
#define DC_AICA_ARM_POSITIONS 0x021100 /* 64 words: a channel's position, low 16; its last start's number, high 16 */
#define DC_AICA_ARM_QUEUE     0x022000
#if defined(HALO_AICA_DIAG) || defined(HALO_DC_SOUND_ARM7_DIAG)
/* (the diagnostic build, build.py --sound-arm7-diag: the queue's last 16 KB are the ARM's event log, 512 entries
of 8 words: its clock, kind | channel << 8, six words) */
#define DC_AICA_ARM_QUEUE_END 0x02C000
#define DC_AICA_ARM_LOG       0x02C000
#define DC_AICA_ARM_LOG_ENTRIES 512
enum
{
	DC_AICA_ARM_LOG_START = 1, /* base, type | loop << 8, loop end, pitch register, vol | pan << 8, register 0 written */
	DC_AICA_ARM_LOG_STOP,      /* position, register 0 before */
	DC_AICA_ARM_LOG_LATE,      /* dst, bytes, ahead (bytes), ring bytes, op kind, position: the write crossed the cursor */
	DC_AICA_ARM_LOG_NEAR,      /* (the same) the write began less than DC_AICA_ARM_NEAR_SAMPLES ahead of it */
};
#define DC_AICA_ARM_NEAR_SAMPLES 256
#else
#define DC_AICA_ARM_QUEUE_END 0x030000
#endif
#define DC_AICA_ARM_QUEUE_BYTES (DC_AICA_ARM_QUEUE_END - DC_AICA_ARM_QUEUE)

#define DC_AICA_ARM_MAGIC   0x44324148u /* "HA2D" */
#define DC_AICA_ARM_VERSION 1

/* the control block (word offsets from DC_AICA_ARM_CONTROL) */
enum
{
	DC_AICA_ARM_C_MAGIC,     /* the driver's, once it runs */
	DC_AICA_ARM_C_VERSION,
	DC_AICA_ARM_C_HEAD,      /* the SH-4's: bytes from DC_AICA_ARM_QUEUE to the next op it writes */
	DC_AICA_ARM_C_TAIL,      /* the ARM's: to the next op it does */
	/* the ARM's counters, since boot */
	DC_AICA_ARM_C_PASSES,    /* its loops (positions, queues, wait) */
	DC_AICA_ARM_C_OPS,       /* ops done */
	DC_AICA_ARM_C_COPIED,    /* bytes copied (COPY) */
	DC_AICA_ARM_C_FILLED,    /* bytes filled (FILL) */
	DC_AICA_ARM_C_WRITTEN,   /* bytes written from ops (DATA) */
	DC_AICA_ARM_C_BUSY,      /* clock ticks spent on ops */
	DC_AICA_ARM_C_BATCH_MOST, /* the most ticks one run of the queue took, from seeing the head move to empty */
	DC_AICA_ARM_C_LOG_HEAD,  /* (the diagnostic build) events logged since boot */
	DC_AICA_ARM_C_LATE,      /* (the diagnostic build) ring writes that crossed their channel's cursor */
	DC_AICA_ARM_C_NEAR,      /* (the diagnostic build) ring writes that began just ahead of it */
	DC_AICA_ARM_C_SHORT_BAD, /* (the diagnostic build) position reads after the old 20 straight nops that differed
	                            by more than 64 samples from one after KOS's wait */
	DC_AICA_ARM_C_LONG_BAD,  /* (the diagnostic build) reads after KOS's wait that differed from one after twice it */
	DC_AICA_ARM_C_COUNT
};

/* an op's first word: its kind << 24 | its length in words (this one too) */
#define DC_AICA_ARM_OP(kind, words) ((uint32_t)(kind) << 24 | (uint32_t)(words))
#define DC_AICA_ARM_OP_KIND(word) ((word) >> 24)
#define DC_AICA_ARM_OP_WORDS(word) ((word) & 0xFFFF)

enum
{
	DC_AICA_ARM_WRAP = 1,   /* (1) the rest of the queue is skipped: the next op is at its start */
	DC_AICA_ARM_COPY,       /* (4) dst, src, bytes: sound RAM to sound RAM */
	DC_AICA_ARM_FILL,       /* (4) dst, pattern, bytes: the 32-bit pattern, as its bytes fall on dst's word lanes */
	DC_AICA_ARM_DATA,       /* (3 + n) dst, bytes, then the bytes (padded to a word) */
	DC_AICA_ARM_START,      /* (8) channel | number << 16, base, type | loop << 8, loop start, loop end, freq, vol | pan << 8 */
	DC_AICA_ARM_STOP,       /* (2) channel */
	DC_AICA_ARM_UPDATE,     /* (5) channel | what << 8 (1 freq, 2 vol, 4 pan), freq, vol, pan */
};

#define DC_AICA_ARM_UPDATE_FREQ 1
#define DC_AICA_ARM_UPDATE_VOL  2
#define DC_AICA_ARM_UPDATE_PAN  4

/* the longest op a DATA may make (words), so one always fits the queue */
#define DC_AICA_ARM_DATA_MOST_BYTES 4096

#endif /* __HALO_DC_AICA_ARM_H */
