/*
DC_ANIMATION_SELFTEST.C

The encoded animations, read through the game's own code: a build made with
--animation-selftest (dreamcast/build.py) reads /cd/animtest.bin at
start-up (dreamcast/tools/make_animation_test.py writes it from a map's
animations) and, for each animation, sets up two of the game's struct
animation from the map's element: one encoded (its blob, and
DC_ANIMATION_ENCODED_FLAG) and one with the Xbox frames. Then:

- every frame of the encoded one through animation_get_frame_data
  (model_animation_definitions.c), forward, against the reference
  decoder's frames (convert_map/animation_codec.py), with
  test_animations.py's tolerances: quaternion components within 1,
  floats within 1e-6 of their size;
- every frame of both through the readers that check a frame
  (model_animations.c's animation_frame_valid) before they read it:
  animation_get_node_orientations for a base animation,
  overlay_animation_apply and replacement_animation_apply for the others,
  the encoded animation's pose against the Xbox frames' (the codec's error:
  the largest is reported);
- frames asked for out of order across the animations, each of the last
  DC_ANIMATION_FRAME_SLOTS still its frame when the next are asked for (the
  frame ring);
- an encoded animation whose element disagrees with its blob (its frame
  count, its frame size) is refused: the readers leave the pose alone.

It prints "animation selftest: passed" or "FAILED", with the counts.
*/

#ifdef HALO_DC_ANIMATION_SELFTEST

#include "dc_animations.h"

#include <kos.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the game's struct animation (model_animation_definitions.h), as the map
holds it: the units of dreamcast/src aren't built against the game's
headers */
struct selftest_tag_data
{
	long size;
	unsigned long pad;
	long file_offset;
	void *address;
	void *definition;
};

struct selftest_animation
{
	char name[32];
	short type;
	short frame_count;
	short frame_size;
	short frame_info_type;
	unsigned long node_list_checksum;
	short node_count;
	short loop_frame_index;
	float weight;
	short key_frame_index;
	short second_key_frame_index;
	short next_animation_index;
	unsigned short flags;
	short sound_index;
	short sound_frame_index;
	unsigned char left_foot_frame_index;
	unsigned char right_foot_frame_index;
	short parent_animation_index;
	float normalized_weight;
	struct selftest_tag_data frame_info;
	unsigned long nodes_with_translation_flags[2];
	long unused_translation[2];
	unsigned long nodes_with_rotation_flags[2];
	long unused_rotation[2];
	unsigned long nodes_with_scale_flags[2];
	long unused_scale[1];
	long compressed_data_offset;
	struct selftest_tag_data default_data;
	struct selftest_tag_data data;
};

_Static_assert(offsetof(struct selftest_animation, flags) == 0x3A, "struct animation's flags");
_Static_assert(offsetof(struct selftest_animation, nodes_with_translation_flags) == 0x5C, "translation flags");
_Static_assert(offsetof(struct selftest_animation, nodes_with_rotation_flags) == 0x6C, "rotation flags");
_Static_assert(offsetof(struct selftest_animation, nodes_with_scale_flags) == 0x7C, "scale flags");
_Static_assert(offsetof(struct selftest_animation, compressed_data_offset) == 0x88, "compressed data offset");
_Static_assert(offsetof(struct selftest_animation, data) == 0xA0, "struct animation's data");
_Static_assert(sizeof(struct selftest_animation) == 0xB4, "struct animation");

struct selftest_orientation
{
	float rotation[4];
	float translation[3];
	float scale;
};

enum { BASE, OVERLAY, REPLACEMENT, MAXIMUM_NODES = 64 };

/* the game's (model_animation_definitions.c, model_animations.c) */
unsigned char *animation_get_frame_data(struct selftest_animation const *animation, short frame_index);
void animation_get_node_orientations(void const *model, struct selftest_animation const *animation,
	short frame_index, struct selftest_orientation *node_orientations);
void overlay_animation_apply(struct selftest_animation const *animation, short frame_index,
	struct selftest_orientation *node_orientations);
void replacement_animation_apply(struct selftest_animation const *animation, short frame_index,
	struct selftest_orientation *node_orientations);

struct selftest_entry
{
	struct selftest_animation encoded;
	struct selftest_animation xbox;
	const uint8_t *blob;
	long blob_size;
	const uint8_t *expected;
};

static struct
{
	long frames;
	long frames_differ;
	long poses;
	long poses_differ;
	float rotation_error;
	float translation_error;
	float scale_error;
	long ring_queries;
	long ring_differ;
	long refusals;
	long refusals_failed;
	uint64_t forward_us;
} result;

static const uint8_t *read_part(const uint8_t **at, const uint8_t *end, long *size)
{
	const uint8_t *bytes;
	uint32_t length;

	if (end - *at < 4)
		return NULL;
	memcpy(&length, *at, 4);
	bytes = *at + 4;
	if ((uint32_t)(end - bytes) < length)
		return NULL;
	*at = bytes + ((length + 3) & ~3u);
	*size = (long)length;
	return bytes;
}

static int node_flag(unsigned long const flags[2], int node)
{
	return (flags[node >> 5] >> (node & 31)) & 1;
}

/* the frame at got matches the reference's at expected, channel by channel */
static int frame_close(struct selftest_animation const *animation, const uint8_t *expected, const uint8_t *got)
{
	int node, index;

	for (node = 0; node < animation->node_count; node++)
	{
		if (node_flag(animation->nodes_with_rotation_flags, node))
		{
			for (index = 0; index < 4; index++)
			{
				int16_t a, b;

				memcpy(&a, expected + 2 * index, 2);
				memcpy(&b, got + 2 * index, 2);
				if (abs(a - b) > 1)
					return 0;
			}
			expected += 8;
			got += 8;
		}
		if (node_flag(animation->nodes_with_translation_flags, node))
		{
			for (index = 0; index < 3; index++)
			{
				float a, b;

				memcpy(&a, expected + 4 * index, 4);
				memcpy(&b, got + 4 * index, 4);
				if (fabsf(a - b) > 1e-6f * fmaxf(1.0f, fabsf(a)))
					return 0;
			}
			expected += 12;
			got += 12;
		}
		if (node_flag(animation->nodes_with_scale_flags, node))
		{
			float a, b;

			memcpy(&a, expected, 4);
			memcpy(&b, got, 4);
			if (fabsf(a - b) > 1e-6f * fmaxf(1.0f, fabsf(a)))
				return 0;
			expected += 4;
			got += 4;
		}
	}
	return 1;
}

static void rest_pose(struct selftest_orientation *pose)
{
	int node;

	memset(pose, 0, sizeof(*pose) * MAXIMUM_NODES);
	for (node = 0; node < MAXIMUM_NODES; node++)
	{
		pose[node].rotation[3] = 1.0f;
		pose[node].scale = 1.0f;
	}
}

static void read_pose(struct selftest_animation const *animation, short frame, struct selftest_orientation *pose)
{
	rest_pose(pose);
	switch (animation->type)
	{
	case BASE: animation_get_node_orientations(NULL, animation, frame, pose); break;
	case OVERLAY: overlay_animation_apply(animation, frame, pose); break;
	case REPLACEMENT: replacement_animation_apply(animation, frame, pose); break;
	}
}

/* the largest difference of a component of the two poses' rotations,
translations and scales; FALSE if one isn't a number */
static int pose_errors(struct selftest_orientation const *a, struct selftest_orientation const *b, int node_count,
	float errors[3])
{
	int node, index;

	errors[0] = errors[1] = errors[2] = 0.0f;
	for (node = 0; node < node_count; node++)
	{
		float sign = 1.0f, dot = 0.0f;

		/* (q and -q are the same rotation) */
		for (index = 0; index < 4; index++)
			dot += a[node].rotation[index] * b[node].rotation[index];
		if (dot < 0.0f)
			sign = -1.0f;
		for (index = 0; index < 4; index++)
			errors[0] = fmaxf(errors[0], fabsf(a[node].rotation[index] - sign * b[node].rotation[index]));
		for (index = 0; index < 3; index++)
			errors[1] = fmaxf(errors[1], fabsf(a[node].translation[index] - b[node].translation[index]));
		errors[2] = fmaxf(errors[2], fabsf(a[node].scale - b[node].scale));
	}
	return !isnan(errors[0]) && !isnan(errors[1]) && !isnan(errors[2]);
}

static void check_animation(struct selftest_entry *entry)
{
	static struct selftest_orientation encoded_pose[MAXIMUM_NODES], xbox_pose[MAXIMUM_NODES];
	struct selftest_animation *animation = &entry->encoded;
	short frame;
	uint64_t started;

	started = timer_us_gettime64();
	for (frame = 0; frame < animation->frame_count; frame++)
	{
		const uint8_t *got = animation_get_frame_data(animation, frame);

		result.frames++;
		if (!frame_close(animation, entry->expected + (long)frame * animation->frame_size, got))
		{
			if (result.frames_differ < 5)
				printf("animation selftest: '%.31s' frame %d differs from the reference's\n", animation->name, frame);
			result.frames_differ++;
		}
	}
	result.forward_us += timer_us_gettime64() - started;

	for (frame = 0; frame < animation->frame_count; frame++)
	{
		float errors[3];

		read_pose(&entry->encoded, frame, encoded_pose);
		read_pose(&entry->xbox, frame, xbox_pose);
		result.poses++;
		/* (the codec's error: 0.08 degrees, 0.25 mm; scale is 2^-shift) */
		if (!pose_errors(encoded_pose, xbox_pose, animation->node_count, errors) ||
			errors[0] > 2e-3f || errors[1] > 1e-3f || errors[2] > 1e-3f)
		{
			if (result.poses_differ < 5)
				printf("animation selftest: '%.31s' frame %d: pose off by %g rotation, %g translation, %g scale\n",
					animation->name, frame, errors[0], errors[1], errors[2]);
			result.poses_differ++;
		}
		result.rotation_error = fmaxf(result.rotation_error, errors[0]);
		result.translation_error = fmaxf(result.translation_error, errors[1]);
		result.scale_error = fmaxf(result.scale_error, errors[2]);
	}
}

/* an encoded animation whose element disagrees with its blob reads no
frame: the pose stays the rest pose */
static void check_refusal(struct selftest_entry const *entry, int what)
{
	static struct selftest_orientation pose[MAXIMUM_NODES], rest[MAXIMUM_NODES];
	struct selftest_animation animation = entry->encoded;
	float errors[3];

	if (what == 0)
		animation.frame_count++;
	else
		animation.frame_size += 4;
	read_pose(&animation, 0, pose);
	rest_pose(rest);
	result.refusals++;
	if (!pose_errors(pose, rest, animation.node_count, errors) || errors[0] || errors[1] || errors[2])
	{
		printf("animation selftest: '%.31s' with a bad %s was read\n", animation.name,
			what ? "frame size" : "frame count");
		result.refusals_failed++;
	}
}

/* frames out of order across the animations, the last
DC_ANIMATION_FRAME_SLOTS held: each still its frame */
static void check_ring(struct selftest_entry *entries, int count)
{
	struct { const uint8_t *got; int entry; short frame; } held[DC_ANIMATION_FRAME_SLOTS];
	uint32_t seed = 7;
	int query, index;

	for (query = 0; query < 4000; query++)
	{
		int slot = query % DC_ANIMATION_FRAME_SLOTS;
		struct selftest_entry *entry;

		seed = seed * 1103515245u + 12345u;
		held[slot].entry = (int)((seed >> 8) % (uint32_t)count);
		entry = &entries[held[slot].entry];
		seed = seed * 1103515245u + 12345u;
		held[slot].frame = (short)((seed >> 8) % (uint32_t)entry->encoded.frame_count);
		held[slot].got = animation_get_frame_data(&entry->encoded, held[slot].frame);
		if (query < DC_ANIMATION_FRAME_SLOTS - 1)
			continue;
		for (index = 0; index < DC_ANIMATION_FRAME_SLOTS; index++)
		{
			struct selftest_entry *other = &entries[held[index].entry];

			result.ring_queries++;
			if (!frame_close(&other->encoded,
					other->expected + (long)held[index].frame * other->encoded.frame_size, held[index].got))
				result.ring_differ++;
		}
	}
}

void dc_animation_selftest(void)
{
	FILE *file = fopen("/cd/animtest.bin", "rb");
	uint8_t *bytes;
	const uint8_t *at, *end;
	long size;
	uint32_t count, index;
	struct selftest_entry *entries;
	int failed;

	if (!file)
	{
		printf("animation selftest: FAILED: no /cd/animtest.bin (dreamcast/tools/make_animation_test.py)\n");
		return;
	}
	fseek(file, 0, SEEK_END);
	size = ftell(file);
	fseek(file, 0, SEEK_SET);
	bytes = malloc((size_t)size);
	if (!bytes || fread(bytes, 1, (size_t)size, file) != (size_t)size || size < 8 || memcmp(bytes, "ANMT", 4))
	{
		printf("animation selftest: FAILED: /cd/animtest.bin unread\n");
		fclose(file);
		free(bytes);
		return;
	}
	fclose(file);
	memcpy(&count, bytes + 4, 4);
	entries = calloc(count, sizeof(*entries));
	at = bytes + 8;
	end = bytes + size;
	for (index = 0; index < count; index++)
	{
		struct selftest_entry *entry = &entries[index];
		const uint8_t *element, *defaults, *xbox_frames;
		long element_size = 0, default_size = 0, xbox_size = 0, expected_size = 0;

		element = read_part(&at, end, &element_size);
		defaults = read_part(&at, end, &default_size);
		xbox_frames = read_part(&at, end, &xbox_size);
		entry->blob = read_part(&at, end, &entry->blob_size);
		entry->expected = read_part(&at, end, &expected_size);
		if (!element || element_size != sizeof(struct selftest_animation) || !defaults || !xbox_frames ||
			!entry->blob || !entry->expected)
		{
			printf("animation selftest: FAILED: /cd/animtest.bin's animation %lu unread\n", (unsigned long)index);
			free(entries);
			free(bytes);
			return;
		}
		memcpy(&entry->xbox, element, sizeof(entry->xbox));
		entry->xbox.default_data.address = (void *)defaults;
		entry->xbox.default_data.size = default_size;
		entry->xbox.data.address = (void *)xbox_frames;
		entry->xbox.data.size = xbox_size;
		entry->encoded = entry->xbox;
		entry->encoded.data.address = (void *)entry->blob;
		entry->encoded.data.size = entry->blob_size;
		entry->encoded.flags |= DC_ANIMATION_ENCODED_FLAG;
		if (!dc_animation_valid(entry->blob, (size_t)entry->blob_size) ||
			expected_size != (long)entry->encoded.frame_count * entry->encoded.frame_size)
		{
			printf("animation selftest: FAILED: '%.31s''s blob isn't sound\n", entry->encoded.name);
			result.frames_differ++;
		}
	}

	for (index = 0; index < count; index++)
		check_animation(&entries[index]);
	check_ring(entries, (int)count);
	for (index = 0; index < count && index < 16; index++)
		check_refusal(&entries[index], (int)(index & 1));

	failed = result.frames_differ || result.poses_differ || result.ring_differ || result.refusals_failed;
	printf("animation selftest: %lu animations, %ld frames through animation_get_frame_data (%ld differ, "
		"%.1f us a frame forward), %ld poses through the readers (%ld differ; largest error %.2g rotation, "
		"%.2g translation, %.2g scale), %ld frames held in the ring (%ld differ), %ld bad animations "
		"(%ld read)\n",
		(unsigned long)count, result.frames, result.frames_differ,
		result.frames ? (double)result.forward_us / (double)result.frames : 0.0,
		result.poses, result.poses_differ, (double)result.rotation_error, (double)result.translation_error,
		(double)result.scale_error, result.ring_queries, result.ring_differ, result.refusals,
		result.refusals_failed);
	printf("animation selftest: %s\n", failed ? "FAILED" : "passed");
	free(entries);
	free(bytes);
}

#endif /* HALO_DC_ANIMATION_SELFTEST */
