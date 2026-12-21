/*
DC_DCMAP.H

The Dreamcast map container's reader (dreamcast/tools/convert_map,
FORMAT.md): the file the offline converter writes beside an Xbox map, with
one section per tag group. It reads the bitmaps section (BITM): each bitmap
of the map's bitmap tags as a PVR-native texture, twiddled, VQ or 16-bit,
mipmapped or not, that loads straight into video memory; and the sounds
section (SNDS): each permutation of the map's sound tags as the AICA plays
it, ADPCM or PCM, found by its tag or by the Xbox samples it replaces, read
into main memory (the game's sound cache: dc_sounds.c) or loaded into sound
RAM.

A bitmap is found by its tag (the game's tag_index: the datum, salt << 16
| index, or the index alone), its index in the tag's bitmaps block, and its
layer (a cube map's face in the Xbox's order +X -X +Y -Y +Z -Z, a 3D
texture's slice; 0 otherwise).

Plain C types only (as dc_pvr.h): KOS's headers stay in dc_dcmap.c. The
PVR must be initialized (dc_pvr_initialize) before a texture is loaded.
*/

#ifndef __HALO_DC_DCMAP_H
#define __HALO_DC_DCMAP_H

#include <stdint.h>

#define DC_DCMAP_VERSION_MAJOR 1

/* a bitmap's record in the file (32 bytes, FORMAT.md "BITM") */
struct dc_dcmap_bitmap
{
	uint16_t tag_index;       /* the tag's index in the map's tag instances */
	uint16_t tag_salt;        /* its datum's salt (the high 16 bits) */
	uint16_t bitmap_index;    /* in the tag's bitmaps block */
	uint8_t layer;            /* cube map face or 3D slice; 0 */
	uint8_t bitmap_class;     /* DC_DCMAP_CLASS_* */
	uint32_t texture_word;    /* the PVR texture control word, address 0 */
	uint16_t width, height;   /* of the largest level */
	uint32_t offset;          /* of its data, from the section's data (32-byte aligned) */
	uint32_t size;            /* of its data in bytes */
	uint16_t source_width, source_height; /* the Xbox bitmap's */
	uint8_t levels;           /* 1, or the whole chain of a square */
	uint8_t codebook_skip;    /* VQ: codebook entries left out before the first */
	uint16_t flags;           /* DC_DCMAP_BITMAP_*; bits 12-15 the Xbox level it was made from */
};

/* texture_word's bits (the rest are the address in video memory / 8) */
#define DC_DCMAP_WORD_MIPMAPPED 0x80000000u
#define DC_DCMAP_WORD_VQ 0x40000000u
#define DC_DCMAP_WORD_FORMAT_MASK 0x38000000u  /* 0 ARGB1555, 1 RGB565, 2 ARGB4444 (<< 27) */
#define DC_DCMAP_WORD_ADDRESS_MASK 0x001FFFFFu

enum
{
	DC_DCMAP_CLASS_SURFACE,
	DC_DCMAP_CLASS_DETAIL,
	DC_DCMAP_CLASS_BUMP,
	DC_DCMAP_CLASS_LIGHTMAP,
	DC_DCMAP_CLASS_SPRITE,
	DC_DCMAP_CLASS_INTERFACE,
	DC_DCMAP_CLASS_CUBEMAP,
	DC_DCMAP_CLASS_VOLUME,
};

#define DC_DCMAP_BITMAP_LINEAR 0x0001        /* the Xbox addressed it in texels */
#define DC_DCMAP_BITMAP_ALPHA 0x0002
#define DC_DCMAP_BITMAP_ALPHA_BINARY 0x0004
#define DC_DCMAP_BITMAP_SHARED 0x0008        /* its data is an earlier record's too */
#define DC_DCMAP_BITMAP_REDUCED 0x0010       /* from a smaller Xbox level (the size cap) */
#define DC_DCMAP_BITMAP_RESAMPLED 0x0020
#define DC_DCMAP_BITMAP_VQ 0x0040
#define DC_DCMAP_BITMAP_MIPMAPPED 0x0080
#define DC_DCMAP_BITMAP_SKY_ONLY 0x0100      /* only a baked sky's shaders use it (the dome leaves it undrawn) */
/* (phase FPR) a redesigned first person's atlas: the view counts that draw it (convert_map/fp_redesign.py); none
for every other bitmap */
#define DC_DCMAP_BITMAP_FP_1VIEW 0x0200
#define DC_DCMAP_BITMAP_FP_2VIEW 0x0400
#define DC_DCMAP_BITMAP_FP_34VIEW 0x0800
#define DC_DCMAP_BITMAP_LEVEL_SHIFT 12

/* a sound's record (32 bytes, FORMAT.md "SNDS"): a permutation of a sound
tag */
struct dc_dcmap_sound
{
	uint16_t tag_index;       /* the sound tag's index in the map's tag instances */
	uint16_t tag_salt;
	uint16_t pitch_range;     /* in the tag's pitch ranges */
	uint16_t permutation;     /* in the pitch range's permutations */
	uint32_t xbox_file_offset; /* the Xbox samples it replaces: where in the map, and their size */
	uint32_t xbox_size;
	uint32_t offset;          /* of its blob, from the section's data (32-byte aligned) */
	uint32_t size;            /* of its blob in bytes */
	uint32_t frames;
	uint8_t format;           /* DC_DCMAP_SOUND_PCM16, _PCM8, _ADPCM */
	uint8_t channels;
	uint16_t flags;           /* DC_DCMAP_SOUND_* */
};

/* the sounds' index by the Xbox samples' offset (16 bytes) */
struct dc_dcmap_sound_entry
{
	uint32_t xbox_file_offset;
	uint32_t xbox_size;
	uint32_t offset;          /* of the blob, from the section's data */
	uint32_t size;            /* of the blob: no larger than xbox_size, the sound cache holds it in their place */
};

enum
{
	DC_DCMAP_SOUND_PCM16,
	DC_DCMAP_SOUND_PCM8,
	DC_DCMAP_SOUND_ADPCM,
};

#define DC_DCMAP_SOUND_FITS 0x0001       /* no larger than the Xbox samples: the sound cache holds it in their place */
#define DC_DCMAP_SOUND_HEAD 0x0002       /* a chain's first piece */
#define DC_DCMAP_SOUND_CONTINUES 0x0004  /* encoded on from its predecessor's end */
#define DC_DCMAP_SOUND_SHARED 0x0008     /* its blob is an earlier record's */
#define DC_DCMAP_SOUND_XBOX_PCM 0x0010   /* the Xbox's samples were 16-bit PCM */

struct dc_dcmap
{
	int file;                 /* KOS file_t */
	uint32_t file_size;
	uint32_t tag_checksum;    /* the Xbox map's (its tag data header's) */
	uint32_t bitmap_count;
	struct dc_dcmap_bitmap *bitmaps;   /* sorted by tag, bitmap, layer */
	uint32_t bitmap_data_offset;       /* in the file */
	uint32_t bitmap_data_size;
	uint32_t xbox_file_length;         /* the Xbox map's */
	/* the sounds: the index in memory, the records read when wanted */
	uint32_t sound_count;
	struct dc_dcmap_sound_entry *sound_index; /* sorted by the Xbox samples' offset */
	uint32_t sound_records_offset;     /* in the file */
	uint32_t sound_data_offset;        /* in the file */
	uint32_t sound_data_size;
	/* the material types (MATL), read whole when asked for: the reader's to
	keep or free (NULL: none) */
	void *materials;
	uint32_t materials_size;
	/* the native HUD's art (HUDA), read whole when asked for: the reader's
	(NULL: none) */
	void *hud;
	uint32_t hud_size;
	/* the visibility sets (HVIS, phase HV2), read whole when asked for, the reader's to keep or free (NULL: none); a byte
	of zero padding follows it (zlib 1.1.3's raw inflate reads one past the end of a stream) */
	void *hvis;
	uint32_t hvis_size;
	/* (phase HPB) the visibility sets by G1 piece (HVPS), read whole when asked for, in the map's arena (dc_map_calloc: the
	reader's to keep, or dc_map_free); the same padding follows it */
	void *hvps;
	uint32_t hvps_size;
};

/* a sound loaded into sound RAM */
struct dc_dcmap_sound_memory
{
	uint32_t memory;          /* snd_mem_malloc's (an offset in sound RAM), 0 for none */
	unsigned long memory_size;
	uint32_t channels[2];     /* each channel's data, in sound RAM, for the channel's start address */
	uint8_t format;           /* DC_DCMAP_SOUND_*: the AICA's AICA_SM_* */
	uint8_t channel_count;
	uint32_t frames;
	uint32_t rate;
};

/* a bitmap loaded into video memory */
struct dc_dcmap_texture
{
	void *memory;             /* pvr_mem_malloc's, NULL for none */
	unsigned long memory_size;
	/* what the polygon header takes: the address to give the PVR (a VQ
	texture's lies before memory by its codebook skip), the KOS format bits
	(PVR_TXRFMT_*: VQ, texel format, twiddled) and whether it is mipmapped
	(pvr_poly_cxt_t txr.mipmap); texture_word is the whole control word */
	void *address;
	uint32_t format;
	int mipmapped;
	uint32_t texture_word;
	unsigned short width, height;
};

/* the load's flags */
#define DC_DCMAP_LOAD_DMA 1   /* by TA DMA (the frame's vertex DMA must not be running) */
/* (phase N82, build.py --mip-drop-3-4) without its largest level: a mipmapped square's levels are stored smallest
first, so the data up to its largest level (after the codebook, for VQ) is the same texture at half the size, whole
(dc_dcmap_bitmap_size_without_top). A bitmap that cannot lose it loads whole */
#define DC_DCMAP_LOAD_DROP_TOP 2

/* opens a container: TRUE (1), or 0 if it isn't one this reads */
int dc_dcmap_open(struct dc_dcmap *map, const char *path);
/* the same, reading into memory only the indexes asked for (the others are
left empty: no bitmaps, no sounds). The renderer keeps the bitmaps' records
and dc_sounds.c the sounds' index; each read both, which held a campaign
map's sounds index twice (an internal note, "The campaign's heap") */
#define DC_DCMAP_OPEN_BITMAPS 1
#define DC_DCMAP_OPEN_SOUNDS 2
#define DC_DCMAP_OPEN_MATERIALS 4
#define DC_DCMAP_OPEN_HUD 8
#define DC_DCMAP_OPEN_HVIS 16
#define DC_DCMAP_OPEN_HVPS 32
int dc_dcmap_open_sections(struct dc_dcmap *map, const char *path, unsigned sections);
void dc_dcmap_close(struct dc_dcmap *map);

/* a bitmap's record: tag_index is the game's (a datum, whose salt must
match, or a bare index); NULL if the container has none */
const struct dc_dcmap_bitmap *dc_dcmap_find_bitmap(const struct dc_dcmap *map, long tag_index, int bitmap_index,
	int layer);

/* a bitmap's data into main memory (32-byte aligned, the size rounded up to
32 bytes): TRUE, or 0 if it can't be read */
int dc_dcmap_read_bitmap(struct dc_dcmap *map, const struct dc_dcmap_bitmap *bitmap, void *buffer);

/* port: phase SRB: bytes of a bitmap's data from offset (both multiples of 32, within its size) into main memory (32-byte
aligned): TRUE, or 0 if it can't be read. The sky ring strip's record holds its geometry after its texture */
int dc_dcmap_read_bitmap_range(struct dc_dcmap *map, const struct dc_dcmap_bitmap *bitmap, unsigned long offset,
	unsigned long bytes, void *buffer);

/* a bitmap into video memory, through a staging buffer of 32 KB at most: TRUE,
or 0 if there is no room or it can't be read. Textures that share data
(DC_DCMAP_BITMAP_SHARED, the same offset) can share one load: the caller
keys them by offset. */
int dc_dcmap_load_bitmap(struct dc_dcmap *map, const struct dc_dcmap_bitmap *bitmap,
	struct dc_dcmap_texture *texture, unsigned flags);
void dc_dcmap_texture_free(struct dc_dcmap_texture *texture);
/* the bytes of a bitmap's data before its largest level: the half-size texture DC_DCMAP_LOAD_DROP_TOP loads, or 0
when it has none to drop (not mipmapped, not square, or under 16 a side: the PVR's smallest is 8) */
unsigned long dc_dcmap_bitmap_size_without_top(const struct dc_dcmap_bitmap *bitmap);
/* whether size bytes of video memory can be had in one block now (a probe,
given back at once): the free total says nothing of its pieces */
int dc_dcmap_video_memory_fits(unsigned long size);
/* (a map texture of size fits video memory: KOS's, or the menu's TA room while it is in, dc_pvr.c) */
int dc_dcmap_texture_memory_fits(unsigned long size);

/* a sound's index entry by the Xbox samples it replaces (a permutation's
samples tag_data: file offset and size); NULL if the container has none */
const struct dc_dcmap_sound_entry *dc_dcmap_find_sound_samples(const struct dc_dcmap *map,
	uint32_t xbox_file_offset, uint32_t xbox_size);

/* a sound's record by its tag (the game's tag_index: a datum, whose salt
must match, or a bare index), pitch range and permutation: TRUE, or 0 if the
container has none (the records are read from the disc) */
int dc_dcmap_find_sound(struct dc_dcmap *map, long tag_index, int pitch_range, int permutation,
	struct dc_dcmap_sound *sound);
/* a record by its number */
int dc_dcmap_read_sound_record(struct dc_dcmap *map, unsigned long record, struct dc_dcmap_sound *sound);

/* a sound's blob (FORMAT.md "SNDS"; dc_aica_sound.h struct dc_aica_blob)
into main memory (32-byte aligned, the size rounded up to 32 bytes): TRUE,
or 0 if it can't be read. offset is the record's or the index entry's. */
int dc_dcmap_read_sound(struct dc_dcmap *map, uint32_t offset, uint32_t size, void *buffer);

/* a sound into sound RAM (snd_mem_malloc; the AICA's driver must be up,
snd_init), through a staging buffer of its size, by DMA (or the store
queues): TRUE, or 0 if there is no room or it can't be read. The channels'
addresses are where an AICA channel plays it from. */
int dc_dcmap_load_sound(struct dc_dcmap *map, const struct dc_dcmap_sound *sound,
	struct dc_dcmap_sound_memory *memory);
void dc_dcmap_sound_free(struct dc_dcmap_sound_memory *memory);

/* the sounds' test: finds every sound by its key and by its samples, loads
each into sound RAM and checks it reads back, and frees it. Returns the
number of failures (0 a pass, -1 when the container can't be opened). */
int dc_dcmap_sound_test(const char *path);

/* a loaded texture's texel (x, y) of its largest level, wrapped into its
size, as ARGB8888: read back from video memory by the CPU (the CPU's
compositing of 2D widgets, dc_xbox_pvr.c). Slow: a few reads of video
memory each. */
uint32_t dc_dcmap_texture_fetch(const struct dc_dcmap_texture *texture, unsigned long x, unsigned long y);

/* the test: opens the container, finds every bitmap by its key, loads
each into video memory and checks it reads back, and frees it; prints
what it did. Returns the number of failures (0 is a pass, -1 when the
container can't be opened). */
int dc_dcmap_test(const char *path);

#endif
