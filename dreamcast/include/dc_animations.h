/*
DC_ANIMATIONS.H

The Dreamcast's encoded animations: what the map converter's animations
plug-in writes (dreamcast/tools/convert_map/plugins/animations.py, the ANIM
section in FORMAT.md) and how the game reads them back, a frame at a time,
forward as an animation plays.

Why: animation frame data is the largest tag group of every map
(an internal note): 1.44 MB of a multiplayer map's 7 MB of tag data,
3.3-5.0 MB of a campaign map's. The Xbox maps keep almost all of it
uncompressed (8-byte quaternions and float translations, every frame).
Encoded, it is 3.3-3.7 times smaller, within 0.08 degrees and 0.25 mm
(convert_map check-animations measures it).

What a blob decodes to: the Xbox frame it replaces, byte for byte in
layout. For each node, in order, the channels the animation's node flags
set: rotation (four int16 over 32767, i j k w), translation (three
floats), scale (a float). So every reader of animation_get_frame_data
(model_animations.c: animation_get_node_orientations, the replacement and
overlay paths, aiming_screen_apply) reads the frame as it does now. The
default data (the nodes the flags don't set) is not encoded and stays
where it is.

---------- the blob (little-endian; every offset from the blob's start)

  0  u16 magic 'DA' (0x4144)       2  u8 version (1)     3  u8 segment_shift
  4  u16 frame_count               6  u16 frame_size (the Xbox frame's bytes)
  8  u8 node_count                 9  u8 channel_count  10  u8 rotation_shift
 11  u8 reserved                  12  u16 component_count
 14  u16 segment_count            16  u32 constants_offset
 20  u32 raw_offset               24  u32 segments_offset
 28  channel table: 4 bytes a channel, in the Xbox frame's order
       u8 kind (0 rotation, 1 translation, 2 scale) | 0x80 constant | 0x40 raw
       u8 node; s8 shift (a translation's or scale's step is 2^-shift);
       u8 components (a streamed rotation's 3 or 4; 3 translation; 1 scale)
 constants_offset: each constant channel's Xbox bytes (8, 12 or 4), in order
 raw_offset: per frame, each raw channel's Xbox bytes, in order (a channel
       whose range needs a step coarser than 2^-8 world units: a few
       cinematic root translations)
 segments_offset: u32 offset of each segment, then the segments

A segment covers 2^segment_shift frames (16) and starts on 4 bytes:
  int16 value[component_count]        each streamed component at its first frame
  u8 widths[(component_count+1)/2]    a 4-bit width per component, low nibble first
  bits                                for each later frame of the segment, for
                                      each component, width bits (16 if the
                                      width is 15), least significant first

A streamed component's value at a frame after its segment's first:
  width 15:     the 16 bits are the value (int16)
  otherwise:    prediction + unzigzag(bits), where the prediction is the
                value at the frame before for the segment's second frame,
                and 2 * value[-1] - value[-2] after it;
                unzigzag(z) = (z >> 1) ^ -(z & 1)

A frame's channel, from its components:
  rotation, 4:  q = value / 2^rotation_shift, normalised
  rotation, 3:  (i, j, k) = value / 2^rotation_shift, w = sqrt(1 - i^2 - j^2 - k^2)
                (the encoder keeps w >= 0, and keeps all four components for
                a channel whose w falls below 0.5 in any frame), normalised
  then          each component as (short)(c * 32767), as quaternion_compress_8byte
  translation:  value / 2^shift, each a float
  scale:        value / 2^shift

---------- how the game reads it

1. The converter puts each blob in place of the animation's frame data in
   the tag data: `data.size` becomes the blob's size, its address the
   blob's, and the animation's flags get _animation_dc_encoded_bit (bit 3:
   the Xbox's flags use bits 0-2). The tag-trimming plug-in's rebuild
   (convert_map/tag_rebuild.py) can already replace a data's bytes and fix
   every pointer to what moves.
2. One overlay function: model_animation_definitions.c's
   animation_get_frame_data returns dc_animation_frame(data.address,
   frame_index) for an encoded animation, instead of data + frame_index *
   frame_size. Every reader then gets an Xbox frame. The checks of
   animation_frame_valid that measure frame data against data.size use
   frame_count * frame_size for an encoded animation.
3. The frames it returns live in a ring of DC_ANIMATION_FRAME_SLOTS
   buffers, so up to that many frames are valid at once:
   overlay_animation_apply_continuous holds two, aiming_screen_apply four.
   An animation that plays forward costs one frame's decode a tick; one
   read out of order (aiming, overlays by function value) restarts at its
   segment, at most 15 frames of decode.

The cost: DC_ANIMATION_CURSORS cursors of about 2.6 KB and the frame ring,
about 24 KB in all, against 1-3.6 MB of tag data saved.
*/

#ifndef __DC_ANIMATIONS_H
#define __DC_ANIMATIONS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum
{
	DC_ANIMATION_MAGIC = 0x4144,
	DC_ANIMATION_VERSION = 1,
	DC_ANIMATION_HEADER_SIZE = 28,
	DC_ANIMATION_CHANNEL_CONSTANT = 0x80,
	DC_ANIMATION_CHANNEL_RAW = 0x40,
	DC_ANIMATION_CHANNEL_KIND_MASK = 0x3F,
	DC_ANIMATION_ROTATION = 0,
	DC_ANIMATION_TRANSLATION = 1,
	DC_ANIMATION_SCALE = 2,
	DC_ANIMATION_RAW_WIDTH = 15,
	/* 64 nodes (MAXIMUM_NODES_PER_ANIMATION), each with a rotation of 4,
	a translation of 3 and a scale of 1 */
	DC_ANIMATION_MAXIMUM_COMPONENTS = 512,
	DC_ANIMATION_MAXIMUM_FRAME_SIZE = 64 * 24,
#ifdef HALO_DC_ANIMATION_CURSORS
	DC_ANIMATION_CURSORS = HALO_DC_ANIMATION_CURSORS, /* (build.py --animation-cursors N: a probe of the cache's size) */
#else
	/* (8 since 2026-11-09, from 16: the cursors are a cache, a miss decodes again; Flycast, one run each: CTF 4 views
	0 ms, the Carousel fight +0.3; 20 KB of bss. --animation-cursors 16 brings the old size back) */
	DC_ANIMATION_CURSORS = 8,
#endif
	DC_ANIMATION_FRAME_SLOTS = 8,
	/* the animation's flag that says its data is a blob (animation.flags) */
	DC_ANIMATION_ENCODED_FLAG = 1 << 3,
};

/* where one blob is decoded to: the components' values at frame, and the
bit reader at the next frame */
typedef struct dc_animation_cursor
{
	const uint8_t *blob;
	int frame;                 /* the frame values holds; -1 for none */
	const uint8_t *bits;
	uint32_t bit_buffer;
	int bit_count;
	int16_t values[DC_ANIMATION_MAXIMUM_COMPONENTS];
	int16_t previous[DC_ANIMATION_MAXIMUM_COMPONENTS];
	uint8_t widths[DC_ANIMATION_MAXIMUM_COMPONENTS];
} dc_animation_cursor;

/* TRUE if the size bytes at blob are a blob this decoder reads (its header,
tables and segments inside it) */
int dc_animation_valid(const void *blob, size_t size);

int dc_animation_frame_count(const void *blob);
int dc_animation_frame_size(const void *blob);

/* a cursor on blob, at no frame */
void dc_animation_cursor_reset(dc_animation_cursor *cursor, const void *blob);
/* moves the cursor to frame (clamped to the animation's): forward from
where it is if frame is ahead in the same segment, otherwise from the
start of frame's segment */
void dc_animation_cursor_seek(dc_animation_cursor *cursor, int frame);
/* the cursor's frame as the Xbox frame: frame_size bytes at out */
void dc_animation_cursor_write_frame(dc_animation_cursor const *cursor, void *out);

/* the Xbox frame of blob at frame_index, from the shared cursors (one per
blob, least recently used reused) into the frame ring: valid until
DC_ANIMATION_FRAME_SLOTS more calls. Not thread safe: the game's
animation code runs on its main thread. */
void const *dc_animation_frame(const void *blob, int frame_index);

/* the cursors (and phase N5's memo of frames) forgotten: a map's tags are
loaded where the last map's were, so a blob's address may be another's
(cache_files.c's scenario_tags_load) */
void dc_animation_forget(void);

#ifdef __cplusplus
}
#endif

#endif /* __DC_ANIMATIONS_H */
