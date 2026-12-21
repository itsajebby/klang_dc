/*
DC_ANIMATIONS.C

The Dreamcast's encoded animations, decoded (dc_animations.h has the
format, convert_map/animation_codec.py the encoder and the reference
decoder this one matches). Plain C, so dreamcast/tools/test_animations.py
builds it for the host and checks it against the reference.
*/

#include "dc_animations.h"

#include <math.h>
#include <string.h>
#ifdef HALO_DC_PROBE_N146_AD_CHECK
#include <stdio.h>
#endif

/* the header's fields */
#define SEGMENT_SHIFT 3
#define FRAME_COUNT 4
#define FRAME_SIZE 6
#define CHANNEL_COUNT 9
#define ROTATION_SHIFT 10
#define COMPONENT_COUNT 12
#define SEGMENT_COUNT 14
#define CONSTANTS_OFFSET 16
#define RAW_OFFSET 20
#define SEGMENTS_OFFSET 24

static const int channel_sizes[3] = { 8, 12, 4 };

static unsigned read_u16(const uint8_t *bytes)
{
	return (unsigned)bytes[0] | (unsigned)bytes[1] << 8;
}

static uint32_t read_u32(const uint8_t *bytes)
{
	return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static float power_of_two(int shift)
{
	return shift >= 0 ? (float)(1u << shift) : 1.0f / (float)(1u << -shift);
}

int dc_animation_valid(const void *blob, size_t size)
{
	const uint8_t *bytes = blob;
	unsigned channel_count, component_count, segment_count, index, components = 0;
	uint32_t segments_offset;

	if (size < DC_ANIMATION_HEADER_SIZE || read_u16(bytes) != DC_ANIMATION_MAGIC ||
		bytes[2] != DC_ANIMATION_VERSION)
		return 0;
	channel_count = bytes[CHANNEL_COUNT];
	component_count = read_u16(bytes + COMPONENT_COUNT);
	segment_count = read_u16(bytes + SEGMENT_COUNT);
	segments_offset = read_u32(bytes + SEGMENTS_OFFSET);
	if (component_count > DC_ANIMATION_MAXIMUM_COMPONENTS ||
		read_u16(bytes + FRAME_SIZE) > DC_ANIMATION_MAXIMUM_FRAME_SIZE ||
		DC_ANIMATION_HEADER_SIZE + 4 * channel_count > size ||
		read_u32(bytes + CONSTANTS_OFFSET) > size || read_u32(bytes + RAW_OFFSET) > size ||
		segments_offset > size || (size - segments_offset) / 4 < segment_count ||
		segment_count != (read_u16(bytes + FRAME_COUNT) + (1u << bytes[SEGMENT_SHIFT]) - 1) >> bytes[SEGMENT_SHIFT])
		return 0;
	for (index = 0; index < channel_count; index++)
	{
		const uint8_t *channel = bytes + DC_ANIMATION_HEADER_SIZE + 4 * index;

		if ((channel[0] & DC_ANIMATION_CHANNEL_KIND_MASK) > DC_ANIMATION_SCALE)
			return 0;
		if (!(channel[0] & (DC_ANIMATION_CHANNEL_CONSTANT | DC_ANIMATION_CHANNEL_RAW)))
			components += channel[3];
	}
	if (components != component_count)
		return 0;
	for (index = 0; index < segment_count; index++)
	{
		if (read_u32(bytes + segments_offset + 4 * index) + 2 * component_count + (component_count + 1) / 2 > size)
			return 0;
	}
	return 1;
}

int dc_animation_frame_count(const void *blob)
{
	return (int)read_u16((const uint8_t *)blob + FRAME_COUNT);
}

int dc_animation_frame_size(const void *blob)
{
	return (int)read_u16((const uint8_t *)blob + FRAME_SIZE);
}

void dc_animation_cursor_reset(dc_animation_cursor *cursor, const void *blob)
{
	cursor->blob = blob;
	cursor->frame = -1;
	cursor->bits = NULL;
	cursor->bit_buffer = 0;
	cursor->bit_count = 0;
}

static uint32_t read_bits(dc_animation_cursor *cursor, int width)
{
	uint32_t value;

	while (cursor->bit_count < width)
	{
		cursor->bit_buffer |= (uint32_t)*cursor->bits++ << cursor->bit_count;
		cursor->bit_count += 8;
	}
	value = cursor->bit_buffer & ((1u << width) - 1);
	cursor->bit_buffer >>= width;
	cursor->bit_count -= width;
	return value;
}

static void start_segment(dc_animation_cursor *cursor, int segment)
{
	const uint8_t *blob = cursor->blob;
	unsigned count = read_u16(blob + COMPONENT_COUNT);
	const uint8_t *at = blob + read_u32(blob + read_u32(blob + SEGMENTS_OFFSET) + 4 * segment);
	unsigned index;

	for (index = 0; index < count; index++)
		cursor->values[index] = cursor->previous[index] = (int16_t)read_u16(at + 2 * index);
	at += 2 * count;
	for (index = 0; index < count; index++)
		cursor->widths[index] = index & 1 ? at[index >> 1] >> 4 : at[index >> 1] & 15;
	cursor->bits = at + (count + 1) / 2;
	cursor->bit_buffer = 0;
	cursor->bit_count = 0;
	cursor->frame = segment << cursor->blob[SEGMENT_SHIFT];
}

/* the frame after the cursor's, in the same segment */
static void step(dc_animation_cursor *cursor)
{
	unsigned count = read_u16(cursor->blob + COMPONENT_COUNT);
	int first = !(cursor->frame & ((1 << cursor->blob[SEGMENT_SHIFT]) - 1));
	unsigned index;

	for (index = 0; index < count; index++)
	{
		int width = cursor->widths[index];
		int value = cursor->values[index];
		int next;

		if (width == DC_ANIMATION_RAW_WIDTH)
		{
			next = (int16_t)read_bits(cursor, 16);
		}
		else
		{
			uint32_t zigzag = read_bits(cursor, width);
			int prediction = first ? value : 2 * value - cursor->previous[index];

			next = prediction + (int)((zigzag >> 1) ^ (0u - (zigzag & 1)));
		}
		cursor->previous[index] = (int16_t)value;
		cursor->values[index] = (int16_t)next;
	}
	cursor->frame++;
}

void dc_animation_cursor_seek(dc_animation_cursor *cursor, int frame)
{
	int shift = cursor->blob[SEGMENT_SHIFT];
	int frame_count = dc_animation_frame_count(cursor->blob);

	if (frame >= frame_count)
		frame = frame_count - 1;
	if (frame < 0)
		frame = 0;
	if (cursor->frame < 0 || cursor->frame > frame || cursor->frame >> shift != frame >> shift)
		start_segment(cursor, frame >> shift);
	while (cursor->frame < frame)
		step(cursor);
}

static void write_float(uint8_t *out, float value)
{
	memcpy(out, &value, 4);
}

static void write_short(uint8_t *out, int value)
{
	out[0] = (uint8_t)value;
	out[1] = (uint8_t)(value >> 8);
}

void dc_animation_cursor_write_frame(dc_animation_cursor const *cursor, void *out)
{
	const uint8_t *blob = cursor->blob;
	unsigned channel_count = blob[CHANNEL_COUNT];
	const uint8_t *constant = blob + read_u32(blob + CONSTANTS_OFFSET);
	const uint8_t *raw = blob + read_u32(blob + RAW_OFFSET);
	float rotation_scale = 1.0f / power_of_two(blob[ROTATION_SHIFT]);
	uint8_t *at = out;
	unsigned index, component = 0, raw_frame_size = 0;

	for (index = 0; index < channel_count; index++)
	{
		const uint8_t *channel = blob + DC_ANIMATION_HEADER_SIZE + 4 * index;

		if (channel[0] & DC_ANIMATION_CHANNEL_RAW)
			raw_frame_size += channel_sizes[channel[0] & DC_ANIMATION_CHANNEL_KIND_MASK];
	}
	raw += cursor->frame * raw_frame_size;

	for (index = 0; index < channel_count; index++)
	{
		const uint8_t *channel = blob + DC_ANIMATION_HEADER_SIZE + 4 * index;
		int kind = channel[0] & DC_ANIMATION_CHANNEL_KIND_MASK;
		int size = channel_sizes[kind];
		const int16_t *values = cursor->values + component;

		if (channel[0] & DC_ANIMATION_CHANNEL_RAW)
		{
			memcpy(at, raw, size);
			raw += size;
		}
		else if (channel[0] & DC_ANIMATION_CHANNEL_CONSTANT)
		{
			memcpy(at, constant, size);
			constant += size;
		}
		else if (kind == DC_ANIMATION_ROTATION)
		{
			float q[4], inverse, length_squared;
			int c;

			q[0] = values[0] * rotation_scale;
			q[1] = values[1] * rotation_scale;
			q[2] = values[2] * rotation_scale;
			if (channel[3] == 3)
			{
				float w_squared = 1.0f - q[0] * q[0] - q[1] * q[1] - q[2] * q[2];

				q[3] = w_squared > 0.0f ? sqrtf(w_squared) : 0.0f;
			}
			else
			{
				q[3] = values[3] * rotation_scale;
			}
			length_squared = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
			inverse = length_squared > 0.0f ? 1.0f / sqrtf(length_squared) : 0.0f;
			for (c = 0; c < 4; c++)
				write_short(at + 2 * c, (int)(q[c] * inverse * 32767.0f));
			component += channel[3];
		}
		else
		{
			float scale = 1.0f / power_of_two((int8_t)channel[2]);
			int c;

			for (c = 0; c < channel[3]; c++)
				write_float(at + 4 * c, values[c] * scale);
			component += channel[3];
		}
		at += size;
	}
}

/* ---------- the shared cursors and the frame ring */

/* phase N5's tick work (build.py --tick-work, or a window of
--tick-work-ab: an internal note): the frames decoded last,
kept by animation and frame, least recently used replaced. A tick asks for
the same frames again and again: a resting vehicle's steering, speed and
suspension overlays each tick, every vehicle of a kind the same ones, and
a unit's aiming screen four of them. A frame from the memo is the one the
cursor would write (dc_animation_cursor_write_frame of the same blob and
frame), and it stays valid for DC_ANIMATION_MEMO - 1 calls, more than the
ring's DC_ANIMATION_FRAME_SLOTS */
#if defined(HALO_DC_TICK_WORK) || defined(HALO_DC_TICK_WORK_AB)
#include "dc_bench.h"
#ifdef HALO_DC_TICK_WORK
#define TICK_WORK 1
#else
#define TICK_WORK DC_AB(DC_AB_TICK_MEMO)
#endif
#if defined(HALO_DC_PROBE_N146_AD) || defined(HALO_DC_ANIM_MEMO_96)
/* phase AD (build.py --anim-memo-96; N146's probe HALO_DC_PROBE_N146_AD, the same code): the memo's entries
sized to the frames a match asks for (all under 256 bytes in the 4-view fight: N146's counts), 96 of them in 12 sets
of 8, where 24 took 1,536 bytes each: 24 KB of bss for 36. A frame over 256 bytes is not kept (it goes to the ring,
as with the memo off). A set of 8 keeps each of the last 8 calls' frames valid, as the ring does */
#define DC_ANIMATION_MEMO 96
#define AD_WAYS 8
#define AD_SLOT 256
#define AD_SET(blob, frame) (((((unsigned long)(blob) >> 5) ^ ((unsigned long)(frame) * 0x9E37u)) % (DC_ANIMATION_MEMO / AD_WAYS)) * AD_WAYS)
#elif defined(HALO_DC_ANIMATION_MEMO)
#define DC_ANIMATION_MEMO HALO_DC_ANIMATION_MEMO /* (build.py --animation-memo N: a probe of the memo's size) */
#else
#define DC_ANIMATION_MEMO 24
#endif
#ifdef HALO_DC_PHASE_TIMERS
unsigned long halo_dc_memo_checks[3]; /* (hits, hits unlike a fresh decode, misses) */
#endif

static struct
{
	const void *blobs[DC_ANIMATION_MEMO];
	int frame_indices[DC_ANIMATION_MEMO];
	unsigned long last_used[DC_ANIMATION_MEMO];
	unsigned long clock;
#ifdef AD_SLOT
	uint8_t frames[DC_ANIMATION_MEMO][AD_SLOT] __attribute__((aligned(32)));
#else
	uint8_t frames[DC_ANIMATION_MEMO][DC_ANIMATION_MAXIMUM_FRAME_SIZE] __attribute__((aligned(32)));
#endif
} dc_animation_memo;
#endif

static struct
{
	dc_animation_cursor cursors[DC_ANIMATION_CURSORS];
	unsigned long last_used[DC_ANIMATION_CURSORS];
	unsigned long clock;
	/* (32-byte aligned: a frame is read as shorts and floats) */
	uint8_t frames[DC_ANIMATION_FRAME_SLOTS][DC_ANIMATION_MAXIMUM_FRAME_SIZE] __attribute__((aligned(32)));
	int next_frame;
} dc_animation_globals;

#ifdef HALO_DC_PROBE_N146_COUNT
/* port: PROBE (phase N146): calls, memo hits, cursor restarts, steps decoded; misses by frame size (128-byte bins) */
unsigned long halo_dc_n146_anim[4], halo_dc_n146_anim_sizes[12];
static int n146_steps_before(const dc_animation_cursor *c) { return c->frame; }
#endif

void const *dc_animation_frame(const void *blob, int frame_index)
{
	dc_animation_cursor *cursor = NULL;
	uint8_t *out;
	int index, oldest = 0, best = -1, shift = ((const uint8_t *)blob)[SEGMENT_SHIFT];
#ifdef DC_ANIMATION_MEMO
	int memo_slot = -1;

#ifdef AD_SLOT
	if (TICK_WORK && dc_animation_frame_size(blob) <= AD_SLOT)
	{
		int first = (int)AD_SET(blob, frame_index), least = first;

		for (index = first; index < first + AD_WAYS; index++)
		{
#else
	if (TICK_WORK)
	{
		int least = 0;

		for (index = 0; index < DC_ANIMATION_MEMO; index++)
		{
#endif
			if (dc_animation_memo.blobs[index] == blob && dc_animation_memo.frame_indices[index] == frame_index)
			{
				dc_animation_memo.last_used[index] = ++dc_animation_memo.clock;
#ifdef HALO_DC_PHASE_TIMERS
				/* PROBE (phase N5): the frame decoded again, compared */
				{
					static dc_animation_cursor check;
					static uint8_t fresh[DC_ANIMATION_MAXIMUM_FRAME_SIZE] __attribute__((aligned(32)));

					dc_animation_cursor_reset(&check, blob);
					dc_animation_cursor_seek(&check, frame_index);
					dc_animation_cursor_write_frame(&check, fresh);
					halo_dc_memo_checks[0]++;
					if (memcmp(fresh, dc_animation_memo.frames[index], (size_t)dc_animation_frame_size(blob)))
						halo_dc_memo_checks[1]++;
				}
#endif
#ifdef HALO_DC_PROBE_N146_COUNT
				halo_dc_n146_anim[0]++;
				halo_dc_n146_anim[1]++;
#endif
#ifdef HALO_DC_PROBE_N146_AD_CHECK
				/* PROBE (phase N146's AD): the kept frame against a fresh decode */
				{
					static dc_animation_cursor check;
					static uint8_t fresh[DC_ANIMATION_MAXIMUM_FRAME_SIZE] __attribute__((aligned(32)));
					static unsigned long checked, differ;

					dc_animation_cursor_reset(&check, blob);
					dc_animation_cursor_seek(&check, frame_index);
					dc_animation_cursor_write_frame(&check, fresh);
					if (memcmp(fresh, dc_animation_memo.frames[index], (size_t)dc_animation_frame_size(blob)))
						differ++;
					if (!(++checked % 20000))
						printf("halo: n146 ad: %lu kept frames compared, %lu differ\n", checked, differ);
				}
#endif
				return dc_animation_memo.frames[index];
			}
			if (dc_animation_memo.last_used[index] < dc_animation_memo.last_used[least])
				least = index;
		}
		memo_slot = least;
	}
#endif

	/* the cursor of this animation nearest before the frame in its segment
	(a step or a few forward); else the least recently used, restarted.
	Several objects play one animation at their own frames (a match's
	players all walking): with one cursor an animation, each read went back
	to its segment's start, 7% of a 15-player bench's instructions */
	for (index = 0; index < DC_ANIMATION_CURSORS; index++)
	{
		dc_animation_cursor const *candidate = &dc_animation_globals.cursors[index];

		if (candidate->blob == blob && candidate->frame >= 0 && candidate->frame <= frame_index &&
			candidate->frame >> shift == frame_index >> shift &&
			(best < 0 || candidate->frame > dc_animation_globals.cursors[best].frame))
			best = index;
		if (dc_animation_globals.last_used[index] < dc_animation_globals.last_used[oldest])
			oldest = index;
	}
	if (best >= 0)
	{
		index = best;
		cursor = &dc_animation_globals.cursors[index];
	}
	else
	{
		index = oldest;
		cursor = &dc_animation_globals.cursors[index];
		dc_animation_cursor_reset(cursor, blob);
	}
	dc_animation_globals.last_used[index] = ++dc_animation_globals.clock;

#ifdef HALO_DC_PROBE_N146_COUNT
	{
		int n146_from, n146_size = dc_animation_frame_size(blob) / 128;
		int n146_shift = ((const uint8_t *)blob)[SEGMENT_SHIFT];
		int n146_target = frame_index >= dc_animation_frame_count(blob) ? dc_animation_frame_count(blob) - 1 : frame_index < 0 ? 0 : frame_index;

		halo_dc_n146_anim[0]++;
		if (cursor->frame < 0 || cursor->frame > n146_target || cursor->frame >> n146_shift != n146_target >> n146_shift)
		{
			halo_dc_n146_anim[2]++;
			n146_from = (n146_target >> n146_shift) << n146_shift;
		}
		else
			n146_from = n146_steps_before(cursor);
		halo_dc_n146_anim[3] += (unsigned long)(n146_target - n146_from);
		halo_dc_n146_anim_sizes[n146_size < 11 ? n146_size : 11]++;
	}
#endif
	dc_animation_cursor_seek(cursor, frame_index);
#ifdef DC_ANIMATION_MEMO
	if (memo_slot >= 0)
	{
#ifdef HALO_DC_PHASE_TIMERS
		halo_dc_memo_checks[2]++;
#endif
		dc_animation_memo.blobs[memo_slot] = blob;
		dc_animation_memo.frame_indices[memo_slot] = frame_index;
		dc_animation_memo.last_used[memo_slot] = ++dc_animation_memo.clock;
		out = dc_animation_memo.frames[memo_slot];
		dc_animation_cursor_write_frame(cursor, out);
		return out;
	}
#endif
	out = dc_animation_globals.frames[dc_animation_globals.next_frame];
	dc_animation_globals.next_frame = (dc_animation_globals.next_frame + 1) % DC_ANIMATION_FRAME_SLOTS;
	dc_animation_cursor_write_frame(cursor, out);
	return out;
}

void dc_animation_forget(void)
{
	int index;

	for (index = 0; index < DC_ANIMATION_CURSORS; index++)
		dc_animation_cursor_reset(&dc_animation_globals.cursors[index], NULL);
#ifdef DC_ANIMATION_MEMO
	memset(dc_animation_memo.blobs, 0, sizeof(dc_animation_memo.blobs));
#endif
}
