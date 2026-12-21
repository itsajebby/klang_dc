/*
DC_TICK_CENSUS.C

PROBE (phase N37, build.py --tick-census; an internal note):
how much of a tick recomputes last tick's answer. It counts; its timings
mean nothing (it hashes every active object twice a tick).

The linker's --wrap puts a census around:
- objects_update: every active object's memory block (its datum, nodes and
  the rest object_header_datum's data_size holds) hashed before the update
  loop and after it. By type, a tick: the objects updated; how many came
  in as last tick's update left them (untouched between ticks); how many
  the update left as they came in (a fixed point); both (resting: last
  tick's state in, the same state out); and, for the objects the update
  changed, which 4-byte words of their block changed (a histogram by
  offset, for what keeps an object from resting);
- light_refresh_connection (object_connect_lights' refresh, N5): a call;
  the light's place against last tick's (the same position, forward and
  radius); whether it went to cluster_partition_reconnect (connected again);
  by the type of the object it is attached to;
- the queries, keyed by call site and the call's order among that site's
  calls in its tick (or, outside the tick, in its frame): lights_illumination
  _at_point, structure_test_vector, collision_test_vector, collision_get_
  features_in_sphere, object_get_marker_by_name, cluster_partition_reconnect:
  a call; whether its inputs and then its outputs are what the same key had
  last tick (frame);
- the cheap lookups (tag_get, object_get_and_verify_type): calls only.

dc_bench.c prints, with each bench line, averages a tick (a frame for the
"render" and "other" queries):
	tickc: ticks=N frames=F
	tickc: type NAME updates= untouched= fixed= resting= words=
	tickc: word NAME OFFSET share=  (the words that changed most)
	tickc: light OWNER calls= same-place= reconnects=
	tickc: query NAME WHERE calls= keyed= in-same= out-same= both-same=
	tickc: lookup NAME WHERE calls=
*/

#include "cseries.h"
#include "objects/objects.h"
#include "objects/object_types.h"
#include "physics/collisions.h"
#include "physics/collision_features.h"
#include "structures/structure_vector_tests.h"
#include "objects/object_lights.h"
#include "render/render.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#ifdef HALO_DC_TICK_CENSUS

extern struct data_array *object_header_data;
extern struct data_array *light_data;

enum { WHERE_TICK, WHERE_RENDER, WHERE_OTHER, WHERE_COUNT };
static const char *const where_names[WHERE_COUNT] = { "tick", "render", "other" };
static int where = WHERE_OTHER;

static const char *const type_names[NUMBER_OF_OBJECT_TYPES] = {
	"biped", "vehicle", "weapon", "equipment", "garbage", "projectile", "scenery", "machine", "control",
	"light_fixture", "placeholder", "sound_scenery"};

static unsigned long hash_bytes(void const *data, unsigned long size, unsigned long hash)
{
	unsigned char const *p = (unsigned char const *)data;
	unsigned long i;

	for (i = 0; i < size; i++)
		hash = (hash ^ p[i]) * 16777619UL;
	return hash;
}

#define HASH_START 2166136261UL

/* an object's block hashed without the words that are not its state: the
collision tests' visit mark (object.magic_number, objects.c's
global_object_marker) and the renderer's slot (object.cached_render_state_index) */
#define MARK_WORD ((unsigned long)&((struct object_datum *)0)->object.magic_number / 4)
#define RENDER_WORD ((unsigned long)&((struct object_datum *)0)->object.cached_render_state_index / 4)
static unsigned long hash_object(void const *data, unsigned long size)
{
	unsigned long const *w = (unsigned long const *)data;
	unsigned long hash = HASH_START, i;

	for (i = 0; i < size / 4; i++)
		if (i != MARK_WORD && i != RENDER_WORD)
			hash = (hash ^ w[i]) * 16777619UL;
	return hash;
}

/* ---------- the objects */

#define OBJECTS 2048
#define WORDS 768 /* (the histogram's words by offset; the rest in the last) */
#define SNAPSHOT_BYTES (48 * 1024)

static struct
{
	unsigned long ticks, frames, report_ticks, report_frames;
	/* (by absolute index: the identifier and the hash its block had after the last update) */
	short identifier[OBJECTS];
	unsigned long after[OBJECTS], before[OBJECTS];
	unsigned char active[OBJECTS];
	unsigned long updates[NUMBER_OF_OBJECT_TYPES], untouched[NUMBER_OF_OBJECT_TYPES],
		fixed[NUMBER_OF_OBJECT_TYPES], resting[NUMBER_OF_OBJECT_TYPES], words[NUMBER_OF_OBJECT_TYPES];
	unsigned long word_changes[NUMBER_OF_OBJECT_TYPES][WORDS];
	unsigned long sampled[NUMBER_OF_OBJECT_TYPES];
	/* (the blocks before the update, as far as the snapshot holds them) */
	unsigned char snapshot[SNAPSHOT_BYTES];
	unsigned long snapshot_offset[OBJECTS];
	unsigned short snapshot_size[OBJECTS];
} objects;

static void object_block(short absolute_index, struct object_header_datum const *header,
	void const **data, unsigned long *size)
{
	(void)absolute_index;
	*data = header->datum;
	*size = header->data_size > 0 ? (unsigned long)header->data_size : 0;
}

void __real_objects_update(void);
void __wrap_objects_update(void)
{
	struct object_header_datum *header = (struct object_header_datum *)object_header_data->data;
	short count = object_header_data->count, i;
	unsigned long used = 0;

	for (i = 0; i < count && i < OBJECTS; i++)
	{
		void const *data;
		unsigned long size;

		objects.active[i] = header[i].identifier && TEST_FLAG(header[i].flags, _object_header_active_bit) &&
			!TEST_FLAG(header[i].flags, _object_header_being_created_bit) && header[i].type < NUMBER_OF_OBJECT_TYPES;
		objects.snapshot_size[i] = 0;
		if (!objects.active[i])
			continue;
		object_block(i, &header[i], &data, &size);
		objects.before[i] = hash_object(data, size);
		if (size && size <= 0xffff && used + size <= SNAPSHOT_BYTES)
		{
			memcpy(objects.snapshot + used, data, size);
			objects.snapshot_offset[i] = used;
			objects.snapshot_size[i] = (unsigned short)size;
			used += (size + 3) & ~3UL;
		}
	}

	__real_objects_update();

	header = (struct object_header_datum *)object_header_data->data;
	for (i = 0; i < count && i < OBJECTS; i++)
	{
		void const *data;
		unsigned long size, after;
		int type;
		boolean untouched, fixed;

		if (!objects.active[i])
			continue;
		/* (deleted or replaced in the update: not counted) */
		if (!header[i].identifier || header[i].type >= NUMBER_OF_OBJECT_TYPES)
			continue;
		type = header[i].type;
		object_block(i, &header[i], &data, &size);
		after = hash_object(data, size);
		untouched = objects.identifier[i] == header[i].identifier && objects.after[i] == objects.before[i];
		fixed = after == objects.before[i];
		objects.updates[type]++;
		objects.untouched[type] += untouched;
		objects.fixed[type] += fixed;
		objects.resting[type] += untouched && fixed;
		if (!fixed && objects.snapshot_size[i] == size)
		{
			unsigned long const *a = (unsigned long const *)(objects.snapshot + objects.snapshot_offset[i]);
			unsigned long const *b = (unsigned long const *)data;
			unsigned long w;

			objects.sampled[type]++;
			for (w = 0; w < size / 4; w++)
				if (a[w] != b[w] && w != MARK_WORD && w != RENDER_WORD)
				{
					objects.word_changes[type][w < WORDS ? w : WORDS - 1]++;
					objects.words[type]++;
				}
		}
		objects.identifier[i] = header[i].identifier;
		objects.after[i] = after;
	}
}

/* ---------- the type updates' random draws (a skipped update must not
change the game's random sequence) */

static unsigned long random_updates[NUMBER_OF_OBJECT_TYPES], random_calls[NUMBER_OF_OBJECT_TYPES];

boolean __real_object_type_update(long object_index);
boolean __wrap_object_type_update(long object_index)
{
	struct object_header_datum *header = (struct object_header_datum *)datum_get(object_header_data, object_index);
	unsigned long seed = *get_global_random_seed_address();
	boolean result = __real_object_type_update(object_index);

	if (header->type < NUMBER_OF_OBJECT_TYPES)
	{
		random_calls[header->type]++;
		random_updates[header->type] += seed != *get_global_random_seed_address();
	}
	return result;
}

/* ---------- the ticks and frames (the queries' keys start again) */

#define KEYS 4096

struct key_entry
{
	unsigned long key, in, out, stamp;
};

static struct key_entry keys[KEYS];
static unsigned long stamp_tick = 1, stamp_frame = 1;

#define SITES 512
static struct
{
	unsigned long site, count, stamp;
} site_counts[SITES];

void __real_game_tick(void);
void __wrap_game_tick(void)
{
	int was = where;

	objects.ticks++;
	stamp_tick++;
	where = WHERE_TICK;
	__real_game_tick();
	where = was;
}

struct render_window;
struct bitmap_data;
void __real_render_frame(struct render_window *windows, short window_count, point2d const *screenshot_page_index,
	point2d const *screenshot_index, struct bitmap_data *screenshot_bitmap, real time_delta_since_tick_sec);
void __wrap_render_frame(struct render_window *windows, short window_count, point2d const *screenshot_page_index,
	point2d const *screenshot_index, struct bitmap_data *screenshot_bitmap, real time_delta_since_tick_sec)
{
	int was = where;

	objects.frames++;
	stamp_frame++;
	where = WHERE_RENDER;
	__real_render_frame(windows, window_count, screenshot_page_index, screenshot_index, screenshot_bitmap,
		time_delta_since_tick_sec);
	where = was;
}

/* the call's ordinal among its site's calls this tick (frame) */
static unsigned long site_ordinal(unsigned long site)
{
	unsigned long stamp = where == WHERE_TICK ? stamp_tick : stamp_frame;
	unsigned long slot = (site >> 1) % SITES, n;

	for (n = 0; n < SITES; n++, slot = (slot + 1) % SITES)
	{
		if (site_counts[slot].site == site || !site_counts[slot].site)
		{
			if (site_counts[slot].site != site || site_counts[slot].stamp != stamp)
			{
				site_counts[slot].site = site;
				site_counts[slot].stamp = stamp;
				site_counts[slot].count = 0;
			}
			return site_counts[slot].count++;
		}
	}
	return 0xffff;
}

enum
{
	Q_ILLUMINATION,
	Q_STRUCTURE_VECTOR,
	Q_COLLISION_VECTOR,
	Q_FEATURES_IN_SPHERE,
	Q_MARKER,
	Q_RECONNECT,
	Q_DISTANT,
	Q_COUNT
};
static const char *const query_names[Q_COUNT] = {
	"lights_illumination_at_point", "structure_test_vector", "collision_test_vector",
	"collision_get_features_in_sphere", "object_get_marker_by_name", "cluster_partition_reconnect",
	"lights_distant_lighting_at_point"};

static struct
{
	unsigned long calls, keyed, in_same, out_same, both_same;
} queries[Q_COUNT][WHERE_COUNT];

/* a query's inputs: its key's entry, and whether they are last tick's (frame's) */
static struct key_entry *query_begin(int query, unsigned long site, unsigned long in, boolean *in_same)
{
	unsigned long ordinal = site_ordinal(site);
	unsigned long key = (site * 2654435761UL) ^ (ordinal * 40503UL) ^ ((unsigned long)query << 28) ^
		((unsigned long)where << 30);
	unsigned long slot = key % KEYS, n;

	queries[query][where].calls++;
	*in_same = FALSE;
	for (n = 0; n < 16; n++, slot = (slot + 1) % KEYS)
	{
		if (keys[slot].key == key)
		{
			unsigned long stamp = where == WHERE_TICK ? stamp_tick : stamp_frame;

			/* (last tick's or frame's entry: the previous stamp) */
			if (keys[slot].stamp + 1 == stamp)
			{
				queries[query][where].keyed++;
				*in_same = keys[slot].in == in;
			}
			keys[slot].stamp = stamp;
			keys[slot].in = in;
			return &keys[slot];
		}
		if (!keys[slot].key)
		{
			keys[slot].key = key;
			keys[slot].stamp = where == WHERE_TICK ? stamp_tick : stamp_frame;
			keys[slot].in = in;
			keys[slot].out = 0;
			return &keys[slot];
		}
	}
	return NULL;
}

static void query_end(int query, struct key_entry *entry, boolean in_same, unsigned long out)
{
	if (!entry)
		return;
	if (entry->out == out)
	{
		queries[query][where].out_same++;
		queries[query][where].both_same += in_same;
	}
	queries[query][where].in_same += in_same;
	entry->out = out;
}

#define SITE() ((unsigned long)__builtin_return_address(0))

void __real_lights_illumination_at_point(real_point3d const *point, struct location const *location,
	real_rgb_color *color);
void __wrap_lights_illumination_at_point(real_point3d const *point, struct location const *location,
	real_rgb_color *color)
{
	unsigned long in = hash_bytes(location, sizeof(*location), hash_bytes(point, sizeof(*point), HASH_START));
	boolean same;
	struct key_entry *entry = query_begin(Q_ILLUMINATION, SITE(), in, &same);

	__real_lights_illumination_at_point(point, location, color);
	query_end(Q_ILLUMINATION, entry, same, hash_bytes(color, sizeof(*color), HASH_START));
}

boolean __real_structure_test_vector(real_point3d const *point, real_vector3d const *vector,
	real_point3d *collision_point, short *lightmap_index, short *material_index, long *surface_index, real *s, real *t);
boolean __wrap_structure_test_vector(real_point3d const *point, real_vector3d const *vector,
	real_point3d *collision_point, short *lightmap_index, short *material_index, long *surface_index, real *s, real *t)
{
	unsigned long in = hash_bytes(vector, sizeof(*vector), hash_bytes(point, sizeof(*point), HASH_START));
	boolean same, result;
	struct key_entry *entry = query_begin(Q_STRUCTURE_VECTOR, SITE(), in, &same);
	unsigned long out;

	result = __real_structure_test_vector(point, vector, collision_point, lightmap_index, material_index,
		surface_index, s, t);
	out = hash_bytes(&result, sizeof(result), HASH_START);
	if (result)
	{
		out = hash_bytes(collision_point, sizeof(*collision_point), out);
		out = hash_bytes(surface_index, sizeof(*surface_index), out);
		out = hash_bytes(s, sizeof(*s), hash_bytes(t, sizeof(*t), out));
	}
	query_end(Q_STRUCTURE_VECTOR, entry, same, out);
	return result;
}

boolean __real_collision_test_vector(unsigned long flags, real_point3d const *point, real_vector3d const *vector,
	long ignore_object_index, struct collision_result *collision);
boolean __wrap_collision_test_vector(unsigned long flags, real_point3d const *point, real_vector3d const *vector,
	long ignore_object_index, struct collision_result *collision)
{
	unsigned long in = hash_bytes(vector, sizeof(*vector), hash_bytes(point, sizeof(*point), HASH_START));
	boolean same, result;
	struct key_entry *entry;

	in = hash_bytes(&flags, sizeof(flags), hash_bytes(&ignore_object_index, sizeof(ignore_object_index), in));
	entry = query_begin(Q_COLLISION_VECTOR, SITE(), in, &same);
	result = __real_collision_test_vector(flags, point, vector, ignore_object_index, collision);
	query_end(Q_COLLISION_VECTOR, entry, same,
		result ? hash_bytes(collision, sizeof(*collision), 1) : 0);
	return result;
}

boolean __real_collision_get_features_in_sphere(unsigned long flags, real_point3d const *center,
	real enclosing_radius, real height, real radius, long ignore_object_index, struct collision_feature_list *features);
boolean __wrap_collision_get_features_in_sphere(unsigned long flags, real_point3d const *center,
	real enclosing_radius, real height, real radius, long ignore_object_index, struct collision_feature_list *features)
{
	unsigned long in = hash_bytes(center, sizeof(*center), HASH_START);
	boolean same, result;
	struct key_entry *entry;

	in = hash_bytes(&enclosing_radius, sizeof(real), hash_bytes(&height, sizeof(real), hash_bytes(&radius, sizeof(real), in)));
	in = hash_bytes(&flags, sizeof(flags), hash_bytes(&ignore_object_index, sizeof(ignore_object_index), in));
	entry = query_begin(Q_FEATURES_IN_SPHERE, SITE(), in, &same);
	result = __real_collision_get_features_in_sphere(flags, center, enclosing_radius, height, radius,
		ignore_object_index, features);
	{
		/* (the features found: each kind's count, then that many of each) */
		unsigned long out = hash_bytes(features->count, sizeof(features->count), result);
		short n = features->count[_collision_feature_sphere];

		out = hash_bytes(features->spheres, (unsigned long)MAX(0, MIN(n, MAXIMUM_COLLISION_FEATURES_PER_TEST)) *
			sizeof(features->spheres[0]), out);
		query_end(Q_FEATURES_IN_SPHERE, entry, same, out);
	}
	return result;
}

short __real_object_get_marker_by_name(long object_index, char const *name, struct object_marker *markers,
	short maximum_marker_count);
short __wrap_object_get_marker_by_name(long object_index, char const *name, struct object_marker *markers,
	short maximum_marker_count)
{
	unsigned long in = hash_bytes(&object_index, sizeof(object_index), (unsigned long)name);
	boolean same;
	struct key_entry *entry = query_begin(Q_MARKER, SITE(), in, &same);
	short count = __real_object_get_marker_by_name(object_index, name, markers, maximum_marker_count);

	query_end(Q_MARKER, entry, same,
		hash_bytes(markers, (unsigned long)MAX(1, MIN(count, maximum_marker_count)) * sizeof(*markers), count));
	return count;
}

boolean __real_lights_distant_lighting_at_point(long flags, real_point3d const *position,
	struct render_lighting *lighting);
boolean __wrap_lights_distant_lighting_at_point(long flags, real_point3d const *position,
	struct render_lighting *lighting)
{
	unsigned long in = hash_bytes(&flags, sizeof(flags), hash_bytes(position, sizeof(*position), HASH_START));
	boolean same, result;
	struct key_entry *entry = query_begin(Q_DISTANT, SITE(), in, &same);

	result = __real_lights_distant_lighting_at_point(flags, position, lighting);
	query_end(Q_DISTANT, entry, same, hash_bytes(lighting, sizeof(*lighting), result));
	return result;
}

static int light_reconnects; /* (cluster_partition_reconnect calls inside a light's refresh) */

void __real_cluster_partition_reconnect(struct cluster_partition *partition, long datum_index,
	long *first_cluster_reference, real_point3d const *position, float radius, struct location const *location);
void __wrap_cluster_partition_reconnect(struct cluster_partition *partition, long datum_index,
	long *first_cluster_reference, real_point3d const *position, float radius, struct location const *location)
{
	unsigned long in = hash_bytes(position, sizeof(*position), hash_bytes(location, sizeof(*location), HASH_START));
	boolean same;
	struct key_entry *entry;

	in = hash_bytes(&radius, sizeof(radius), hash_bytes(&datum_index, sizeof(datum_index), in));
	entry = query_begin(Q_RECONNECT, SITE(), in, &same);
	light_reconnects++;
	__real_cluster_partition_reconnect(partition, datum_index, first_cluster_reference, position, radius, location);
	query_end(Q_RECONNECT, entry, same, (unsigned long)*first_cluster_reference);
}

/* ---------- the lights */

/* (object_lights.c's light_datum, as far as the census reads it: the
offsets checked below) */
struct census_light
{
	short identifier;
	word flags;
	long definition_index;
	long rasterizer_light_index;
	long marker;
	long cluster_reference;
	real_rgb_color color;
	byte reserved20[0xC];
	long object_index;
	real_point3d position;
	real_vector3d forward;
	real_vector3d up;
	real radius;
};
typedef char census_light_position_offset[offsetof(struct census_light, position) == 0x30 ? 1 : -1];

#define LIGHTS 512
#define LIGHT_OWNERS (NUMBER_OF_OBJECT_TYPES + 1)
static struct
{
	short identifier[LIGHTS];
	real_point3d position[LIGHTS];
	real_vector3d forward[LIGHTS];
	real radius[LIGHTS];
	unsigned long calls[LIGHT_OWNERS], same_place[LIGHT_OWNERS], reconnects[LIGHT_OWNERS];
	/* (the light as the last frame's lights_preprocess_scene left it: not submitted to the rasterizer, its colour
	black; and of those, the ones reconnected) */
	unsigned long unsubmitted[LIGHT_OWNERS], black[LIGHT_OWNERS], black_reconnects[LIGHT_OWNERS];
} lights;

void __real_light_refresh_connection(long light_index);
void __wrap_light_refresh_connection(long light_index)
{
	struct census_light *light = (struct census_light *)datum_get(light_data, light_index);
	short absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index);
	int owner = NUMBER_OF_OBJECT_TYPES;
	int reconnects = light_reconnects;
	boolean black = light->color.red == 0.f && light->color.green == 0.f && light->color.blue == 0.f;
	boolean unsubmitted = light->rasterizer_light_index == NONE;

	if (light->object_index != NONE)
	{
		struct object_header_datum *header = (struct object_header_datum *)datum_try_and_get(object_header_data,
			light->object_index);

		if (header && header->type < NUMBER_OF_OBJECT_TYPES)
			owner = header->type;
	}
	__real_light_refresh_connection(light_index);
	lights.calls[owner]++;
	lights.reconnects[owner] += light_reconnects != reconnects;
	lights.unsubmitted[owner] += unsubmitted;
	lights.black[owner] += black;
	lights.black_reconnects[owner] += black && light_reconnects != reconnects;
	if (absolute < LIGHTS)
	{
		if (lights.identifier[absolute] == light->identifier &&
			!memcmp(&lights.position[absolute], &light->position, sizeof(light->position)) &&
			!memcmp(&lights.forward[absolute], &light->forward, sizeof(light->forward)) &&
			lights.radius[absolute] == light->radius)
			lights.same_place[owner]++;
		lights.identifier[absolute] = light->identifier;
		lights.position[absolute] = light->position;
		lights.forward[absolute] = light->forward;
		lights.radius[absolute] = light->radius;
	}
}

/* ---------- the cheap lookups: calls */

static unsigned long tag_gets[WHERE_COUNT], object_gets[WHERE_COUNT];

void *__real_tag_get(long group_tag, long tag_index);
void *__wrap_tag_get(long group_tag, long tag_index)
{
	tag_gets[where]++;
	return __real_tag_get(group_tag, tag_index);
}

void *__real_object_get_and_verify_type(long object_index, unsigned long valid_type_flags);
void *__wrap_object_get_and_verify_type(long object_index, unsigned long valid_type_flags)
{
	object_gets[where]++;
	return __real_object_get_and_verify_type(object_index, valid_type_flags);
}

/* ---------- the report */

void halo_dc_tick_census_report(void)
{
	unsigned long ticks = objects.ticks - objects.report_ticks, frames = objects.frames - objects.report_frames;
	int type, q, w;

	if (!ticks || !frames)
		return;
#define PER(x, n) ((double)(x) / (double)(n))
	printf("tickc: ticks=%lu frames=%lu\n", ticks, frames);
	for (type = 0; type < NUMBER_OF_OBJECT_TYPES; type++)
	{
		unsigned long best[6] = { 0 }, best_word[6] = { 0 };
		int k, j;

		if (!objects.updates[type])
			continue;
		printf("tickc: type %s updates=%.2f untouched=%.2f fixed=%.2f resting=%.2f words=%.1f sampled=%.2f "
			"type-updates=%.2f random=%.2f\n",
			type_names[type], PER(objects.updates[type], ticks), PER(objects.untouched[type], ticks),
			PER(objects.fixed[type], ticks), PER(objects.resting[type], ticks),
			objects.sampled[type] ? PER(objects.words[type], objects.sampled[type]) : 0.0,
			PER(objects.sampled[type], ticks), PER(random_calls[type], ticks), PER(random_updates[type], ticks));
		random_calls[type] = random_updates[type] = 0;
		for (k = 0; k < WORDS; k++)
		{
			unsigned long n = objects.word_changes[type][k];

			for (j = 0; j < 6; j++)
				if (n > best[j])
				{
					memmove(best + j + 1, best + j, (5 - j) * sizeof(best[0]));
					memmove(best_word + j + 1, best_word + j, (5 - j) * sizeof(best_word[0]));
					best[j] = n;
					best_word[j] = k;
					break;
				}
		}
		for (j = 0; j < 6 && best[j]; j++)
			printf("tickc: word %s 0x%03lx share=%.2f\n", type_names[type], best_word[j] * 4,
				PER(best[j], objects.sampled[type]));
		objects.updates[type] = objects.untouched[type] = objects.fixed[type] = objects.resting[type] = 0;
		objects.words[type] = objects.sampled[type] = 0;
		memset(objects.word_changes[type], 0, sizeof(objects.word_changes[type]));
	}
	for (type = 0; type < LIGHT_OWNERS; type++)
	{
		if (!lights.calls[type])
			continue;
		printf("tickc: light %s calls=%.2f same-place=%.2f reconnects=%.2f unsubmitted=%.2f black=%.2f "
			"black-reconnects=%.2f\n",
			type < NUMBER_OF_OBJECT_TYPES ? type_names[type] : "none", PER(lights.calls[type], ticks),
			PER(lights.same_place[type], ticks), PER(lights.reconnects[type], ticks),
			PER(lights.unsubmitted[type], ticks), PER(lights.black[type], ticks),
			PER(lights.black_reconnects[type], ticks));
		lights.calls[type] = lights.same_place[type] = lights.reconnects[type] = 0;
		lights.unsubmitted[type] = lights.black[type] = lights.black_reconnects[type] = 0;
	}
	for (q = 0; q < Q_COUNT; q++)
		for (w = 0; w < WHERE_COUNT; w++)
		{
			unsigned long n = w == WHERE_TICK ? ticks : frames;

			if (!queries[q][w].calls)
				continue;
			printf("tickc: query %s %s calls=%.2f keyed=%.2f in-same=%.2f out-same=%.2f both-same=%.2f\n",
				query_names[q], where_names[w], PER(queries[q][w].calls, n), PER(queries[q][w].keyed, n),
				PER(queries[q][w].in_same, n), PER(queries[q][w].out_same, n), PER(queries[q][w].both_same, n));
			memset(&queries[q][w], 0, sizeof(queries[q][w]));
		}
	for (w = 0; w < WHERE_COUNT; w++)
	{
		unsigned long n = w == WHERE_TICK ? ticks : frames;

		printf("tickc: lookup tag_get %s calls=%.1f\n", where_names[w], PER(tag_gets[w], n));
		printf("tickc: lookup object_get_and_verify_type %s calls=%.1f\n", where_names[w], PER(object_gets[w], n));
		tag_gets[w] = object_gets[w] = 0;
	}
	objects.report_ticks = objects.ticks;
	objects.report_frames = objects.frames;
#undef PER
}

#else

void halo_dc_tick_census_report(void) { }

#endif
