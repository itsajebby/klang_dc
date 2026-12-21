/*
DEVICE_LIGHT_FIXTURES.C

symbols in this file:
00083FE0 0010:
	_light_fixtures_initialize (0000)
00083FF0 0010:
	_light_fixtures_dispose (0000)
00084000 0010:
	_light_fixtures_initialize_for_new_map (0000)
00084010 0010:
	_light_fixtures_dispose_from_old_map (0000)
00084020 0070:
	_light_fixture_place (0000)
00084090 0030:
	_light_fixture_new (0000)
000840C0 0010:
	_light_fixture_delete (0000)
000840D0 0030:
	_light_fixture_update (0000)
*/

/* ---------- headers */

#include "cseries.h"
#include "devices/device_light_fixtures.h"
#include "devices/devices.h"
#include "objects/object_types.h"
#include "scenario/scenario_definitions.h"
#include "tag_files/tag_groups.h"

/* ---------- constants */

/* ---------- macros */

/* ---------- structures */

/* ---------- prototypes */

/* port: phase FS (render_objects.c): a fixture the converter drew as structure */
void render_objects_folded_fixture_add(long object_index);
void render_objects_folded_fixture_remove(long object_index);

#ifdef HALO_DREAMCAST
#include "dc_bench.h" /* port: (phase LDB: DC_FIXTURES_CENSUS_BUILT) */
#endif
#ifdef DC_FIXTURES_CENSUS_BUILT
#include "objects/objects.h"
#include "objects/object_definitions.h"
#include "objects/light_definitions.h"
#include "models/model_definitions.h"
#include "shaders/shader_definitions.h"
#include "tag_files/tag_files.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* port: phase LDB (an internal note; LD's design, an internal note).
A placed light fixture is inert when nothing anything reads changes on it after its first update:
- its placement has no script name and no device group (nothing in the game can find, power or move it);
- its definition has a model of one node, no widgets and no change colours;
- every shader of its model is an environment shader or a transparent generic one that reads no function of its object
  (rasterizer_shader_port_fixture_kind);
- every attachment is a light whose scale and colour references are none and whose definition is not dynamic.
Its update then writes only its function values, which nothing reads, and what it wrote before. Every map's
fixtures are put through the same test at their placement (no map, definition or shader is named); the census is
printed once a map, 'halo: fixtures: N inert, M not (why)'.

LD1 (build.py --inert-fixtures, off): an inert fixture is not updated (objects.c) once its first update has run, while
its block, but for its function values, the collision tests' mark and the renderer's slot, is as that update left it
(a digest). Anything that touches it (damage, a light let go or made again) wakes it for an update.
--inert-fixtures-check makes each such update anyway and compares what its readers read before and after it: its
lights' place and colour, its node matrix, its flags and sphere, and the digest itself */
int rasterizer_shader_port_fixture_kind(struct shader const *shader); /* (rasterizer_xbox_transparent_geometry.c) */
boolean light_definition_port_dynamic(long definition_index); /* (object_lights.c) */
void light_port_reader_state(long light_index, real *state); /* (object_lights.c) */

/* (a model's shader reference, models.c's layout) */
struct fixture_model_shader
{
	struct tag_reference shader;
	short permutation_index;
	word pad;
	long unused[3];
};

enum
{
	FIXTURE_SLOTS = 2048, /* (an object's absolute index: its inert entry + 1, 0 none) */
	INERT_FIXTURES_MAXIMUM = 64,
	FIXTURE_WHY_COUNT = 9,
};

static char const *const fixture_why_names[FIXTURE_WHY_COUNT] =
{
	"a script name", "a device group", "no model", "nodes", "widgets", "change colours", "a shader", "an attachment",
	"no room"
};

#if (defined(HALO_DC_FIXTURES_TOUCH) || defined(HALO_DC_FTIS_AB)) && defined(HALO_DC_TOUCH_MARKS)
/* port: (phase FT, build.py --fixtures-touch; N199's, an internal note) the touch marks (W's, D102) prove an
inert fixture's block as its update left it: a slot only its own object clears (an absolute index under
DC_OBJECT_TOUCH_SLOTS: another object's index in it only marks it, as the resting records' own) */
#define DC_FIXTURES_TOUCH_BUILT 1
#define FIXTURE_TOUCH_OWNS(object_index) (DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) < DC_OBJECT_TOUCH_SLOTS)
#define FIXTURE_TOUCHED(object_index) \
	dc_object_touched[(unsigned long)DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index) & (DC_OBJECT_TOUCH_SLOTS - 1)]
#endif

struct inert_fixture
{
	long object_index;
	unsigned long digest[2];
	boolean updated;
	/* (LD4: its placement, and the inert fixture of the same definition at the same place before it, or NONE) */
	long definition_index;
	real_point3d position;
	real_euler_angles3d rotation;
	long double_of;
#ifdef DC_FIXTURES_TOUCH_BUILT
	/* (FT: what the digest held outside the block, at the update) */
	unsigned short header_flags;
	short cluster_index;
#endif
};

static struct
{
	unsigned char slot[FIXTURE_SLOTS];
	struct inert_fixture entries[INERT_FIXTURES_MAXIMUM];
	short count;
	short inert, not_inert;
	short why[FIXTURE_WHY_COUNT];
	long why_definition[FIXTURE_WHY_COUNT];
	boolean printed;
	short doubles;
	unsigned long slept, woke;
} fixtures;

#ifdef HALO_DC_INERT_FIXTURES_CHECK
static struct
{
	long object_index; /* (the update being checked, or NONE) */
	unsigned long digest[2];
	real node[12];
	unsigned long flags;
	byte header_flags;
	real sphere[4];
	real lights[MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT][13];
	unsigned long compared, differ, differ_kinds[5];
	unsigned long words[sizeof(struct light_fixture_datum) / 4];
	byte header_flags_whole;
	short cluster_index;
	int told;
} fixture_check = { NONE };
#endif

static void fixtures_forget(
	void)
{
	memset(&fixtures, 0, sizeof(fixtures));
}

/* why a placed fixture is not inert (FIXTURE_WHY_COUNT: it is) */
static short fixture_why(
	long object_index,
	struct scenario_light_fixture_datum const *placement)
{
	struct object_datum *object = object_get(object_index);
	struct object_definition *definition = object_definition_get(object->definition_index);
	struct model *model;
	long k;

	if (placement->object.name_index != NONE)
		return 0;
	if (placement->device.power_group_index != NONE || placement->device.position_group_index != NONE)
		return 1;
	if (definition->object.model.index == NONE)
		return 2;
	model = model_definition_get(definition->object.model.index);
	if (model->nodes.count != 1)
		return 3;
	if (definition->object.widgets.count)
		return 4;
	if (definition->object.change_colors.count)
		return 5;
	for (k = 0; k < model->shaders.count; k++)
	{
		struct fixture_model_shader const *reference = TAG_BLOCK_GET_ELEMENT(&model->shaders, k,
			struct fixture_model_shader);

		if (reference->shader.index == NONE ||
			!rasterizer_shader_port_fixture_kind(shader_definition_get(reference->shader.index)))
			return 6;
	}
	for (k = 0; k < definition->object.attachments.count; k++)
	{
		struct object_attachment_definition const *attachment = TAG_BLOCK_GET_ELEMENT(&definition->object.attachments,
			k, struct object_attachment_definition);

		if (attachment->type.index == NONE)
			continue;
		if (attachment->type.group_tag != LIGHT_DEFINITION_TAG || attachment->primary_scale_function_reference ||
			attachment->secondary_scale_function_reference || attachment->change_color_reference ||
			light_definition_port_dynamic(attachment->type.index))
			return 7;
	}
	return FIXTURE_WHY_COUNT;
}

static void fixture_census(
	long object_index,
	struct scenario_light_fixture_datum const *placement)
{
	short why = fixture_why(object_index, placement);
	long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);

	if (why == FIXTURE_WHY_COUNT && (absolute >= FIXTURE_SLOTS || fixtures.count >= INERT_FIXTURES_MAXIMUM))
		why = 8;
	if (why != FIXTURE_WHY_COUNT)
	{
		fixtures.not_inert++;
		if (!fixtures.why[why]++)
			fixtures.why_definition[why] = object_get(object_index)->definition_index;
		return;
	}
	fixtures.inert++;
	{
		struct inert_fixture *entry = &fixtures.entries[fixtures.count];
		short k;

		entry->object_index = object_index;
		entry->updated = FALSE;
		entry->definition_index = object_get(object_index)->definition_index;
		entry->position = placement->object.position;
		entry->rotation = placement->object.rotation;
		entry->double_of = NONE;
		/* (LD4: the same definition, place to 1 mm (0.00033 wu) and angles to 0.001 radian as one before it) */
		for (k = 0; k < fixtures.count; k++)
		{
			struct inert_fixture const *other = &fixtures.entries[k];

			if (other->object_index != NONE && other->double_of == NONE &&
				other->definition_index == entry->definition_index &&
				fabsf(other->position.x - entry->position.x) < 0.00033f &&
				fabsf(other->position.y - entry->position.y) < 0.00033f &&
				fabsf(other->position.z - entry->position.z) < 0.00033f &&
				fabsf(other->rotation.yaw - entry->rotation.yaw) < 0.001f &&
				fabsf(other->rotation.pitch - entry->rotation.pitch) < 0.001f &&
				fabsf(other->rotation.roll - entry->rotation.roll) < 0.001f)
			{
				entry->double_of = other->object_index;
				fixtures.doubles++;
				break;
			}
		}
	}
	fixtures.count++;
	fixtures.slot[absolute] = (unsigned char)fixtures.count;
	fixtures.printed = FALSE;
}

static struct inert_fixture *inert_fixture_get(
	long object_index)
{
	long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);
	struct inert_fixture *entry;

	if (absolute >= FIXTURE_SLOTS || !fixtures.slot[absolute])
		return NULL;
	entry = &fixtures.entries[fixtures.slot[absolute] - 1];
	return entry->object_index == object_index ? entry : NULL;
}

static void fixtures_census_print(void);

/* LD4: the inert fixture this one doubles (the same definition at the same place, placed before it), or NONE */
long light_fixture_port_double_of(
	long object_index)
{
	struct inert_fixture const *entry = inert_fixture_get(object_index);

	return entry && entry->double_of != NONE && inert_fixture_get(entry->double_of) ? entry->double_of : NONE;
}

/* TRUE: the object an inert fixture (phase LDB's census) */
boolean light_fixture_port_inert(
	long object_index)
{
	if (!fixtures.printed && (fixtures.inert || fixtures.not_inert))
		fixtures_census_print();
	return inert_fixture_get(object_index) != NULL;
}

static void fixtures_census_print(
	void)
{
	char why[256];
	int at = 0;
	short k;

	fixtures.printed = TRUE;
	why[0] = 0;
	for (k = 0; k < FIXTURE_WHY_COUNT && at < (int)sizeof(why) - 64; k++)
	{
		if (fixtures.why[k])
			at += snprintf(why + at, sizeof(why) - at, "%s%d %s (%s)", at ? ", " : "", (int)fixtures.why[k],
				fixture_why_names[k], tag_name_strip_path(tag_get_name(fixtures.why_definition[k])));
	}
	printf("halo: fixtures: %d inert (%d doubles), %d not%s%s%s\n", (int)fixtures.inert, (int)fixtures.doubles,
		(int)fixtures.not_inert, at ? " (" : "", why, at ? ")" : "");
}

/* the block's state words digested: the light fixture's datum but for its function values and the flags saying which
are on (functions_active_flags: object_get_function_value's answer, and the functions' own turn-off; nothing reads
an inert fixture's), the collision tests' visit mark and the renderer's slot; and the header's flags (not the
renderer's visible bit) and cluster */
static void fixture_digest(
	long object_index,
	unsigned long digest[2])
{
	struct object_header_datum const *header = object_header_get(object_index);
	unsigned long const *words = (unsigned long const *)header->datum;
	unsigned long a = 2166136261UL, b = 0x9E3779B9UL;
	unsigned long count = sizeof(struct light_fixture_datum) / 4, k;
	unsigned long mark = offsetof(struct light_fixture_datum, object.magic_number) / 4;
	unsigned long render = offsetof(struct light_fixture_datum, object.cached_render_state_index) / 4;
	unsigned long functions = offsetof(struct light_fixture_datum, object.incoming_function_values) / 4;
	unsigned long functions_end = (offsetof(struct light_fixture_datum, object.outgoing_function_values) +
		sizeof(((struct light_fixture_datum *)0)->object.outgoing_function_values)) / 4;

	unsigned long active = offsetof(struct light_fixture_datum, object.functions_active_flags);

	for (k = 0; k < count; k++)
	{
		unsigned long word;

		if (k == mark || k == render || (k >= functions && k < functions_end))
			continue;
		word = words[k];
		if (k == active / 4)
		{
			/* (its byte of the word left out, wherever it sits) */
			union { unsigned long word; byte bytes[4]; } mask;

			mask.word = word;
			mask.bytes[active % 4] = 0;
			word = mask.word;
		}
		a = (a ^ word) * 16777619UL;
		b = (b ^ word) * 2654435761UL + (b >> 13);
	}
	a = (a ^ (unsigned long)(header->flags & ~FLAG(_object_header_visible_bit))) * 16777619UL;
	b = (b ^ (unsigned long)(unsigned short)header->cluster_index) * 2654435761UL;
	digest[0] = a;
	digest[1] = b;
}

#ifdef HALO_DC_INERT_FIXTURES_CHECK
static void fixture_readers(
	long object_index,
	real node[12],
	unsigned long *flags,
	byte *header_flags,
	real sphere[4],
	real lights[][13])
{
	struct object_datum *object = object_get(object_index);
	short k;

	memcpy(node, object_get_node_matrix(object_index, 0), 12 * sizeof(real));
	*flags = object->object.flags;
	*header_flags = (byte)(object_header_get(object_index)->flags & ~FLAG(_object_header_visible_bit));
	memcpy(sphere, &object->object.bounding_sphere_center, 3 * sizeof(real));
	sphere[3] = object->object.bounding_sphere_radius;
	for (k = 0; k < MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT; k++)
	{
		if (object->object.attachment_types[k] == 0 && object->object.attachment_indices[k] != NONE)
			light_port_reader_state(object->object.attachment_indices[k], lights[k]);
		else
			memset(lights[k], 0, 13 * sizeof(real));
	}
}
#endif

/* LD1: TRUE, the inert fixture is asleep this tick (objects.c passes over its update); FALSE, it is updated (the
check: always, its readers taken first) */
boolean light_fixture_port_asleep(
	long object_index)
{
	struct inert_fixture *entry = inert_fixture_get(object_index);
	unsigned long digest[2];

	if (!fixtures.printed && (fixtures.inert || fixtures.not_inert))
		fixtures_census_print();
	if (!entry || !entry->updated)
		return FALSE;
#ifdef DC_FIXTURES_TOUCH_BUILT
	/* port: (phase FT) nothing reached the block since the fixture's update (its touch mark clean) and the header's
	flags and cluster as then: asleep without the digest. --fixtures-touch-check: the digest made anyway and compared */
	if (DC_FIXTURES_TOUCH && FIXTURE_TOUCH_OWNS(object_index) && !FIXTURE_TOUCHED(object_index))
	{
		struct object_header_datum const *header = object_header_get(object_index);

		if ((unsigned short)(header->flags & ~FLAG(_object_header_visible_bit)) == entry->header_flags &&
			header->cluster_index == entry->cluster_index)
		{
#ifdef HALO_DC_FIXTURES_TOUCH_CHECK
			static unsigned long checked, differ;

			fixture_digest(object_index, digest);
			checked++;
			if (digest[0] != entry->digest[0] || digest[1] != entry->digest[1])
				differ++;
			if (!(checked & 4095))
				printf("halo: fixtures-touch-check: %lu mark-proven sleeps digested, %lu differ\n", checked, differ);
#endif
			fixtures.slept++;
#ifdef HALO_DC_INERT_FIXTURES_CHECK
			fixture_digest(object_index, digest); /* (the check's: its readers taken first) */
			goto check;
#else
			return TRUE;
#endif
		}
	}
#endif
	fixture_digest(object_index, digest);
	if (digest[0] != entry->digest[0] || digest[1] != entry->digest[1])
	{
		fixtures.woke++;
		return FALSE;
	}
	fixtures.slept++;
#ifdef HALO_DC_INERT_FIXTURES_CHECK
#ifdef DC_FIXTURES_TOUCH_BUILT
check:
#endif
	fixture_check.object_index = object_index;
	fixture_check.digest[0] = digest[0];
	fixture_check.digest[1] = digest[1];
	fixture_readers(object_index, fixture_check.node, &fixture_check.flags, &fixture_check.header_flags,
		fixture_check.sphere, fixture_check.lights);
	memcpy(fixture_check.words, object_header_get(object_index)->datum, sizeof(fixture_check.words));
	fixture_check.header_flags_whole = object_header_get(object_index)->flags;
	fixture_check.cluster_index = object_header_get(object_index)->cluster_index;
	return FALSE;
#else
	return TRUE;
#endif
}

/* after an inert fixture's update (objects.c's object_update): its digest taken (the check: its readers compared) */
void light_fixture_port_updated(
	long object_index)
{
	struct inert_fixture *entry = inert_fixture_get(object_index);

	if (!entry)
		return;
	fixture_digest(object_index, entry->digest);
	entry->updated = TRUE;
#ifdef DC_FIXTURES_TOUCH_BUILT
	/* port: (phase FT) the header's fields the digest holds, and the marks from here (after the digest's own lookups) */
	entry->header_flags = (unsigned short)(object_header_get(object_index)->flags & ~FLAG(_object_header_visible_bit));
	entry->cluster_index = object_header_get(object_index)->cluster_index;
	if (FIXTURE_TOUCH_OWNS(object_index))
		FIXTURE_TOUCHED(object_index) = 0;
#endif
#ifdef HALO_DC_INERT_FIXTURES_CHECK
	if (fixture_check.object_index == object_index)
	{
		real node[12], sphere[4], lights[MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT][13];
		unsigned long flags;
		byte header_flags;
		int differ = 0;

		fixture_readers(object_index, node, &flags, &header_flags, sphere, lights);
		if (entry->digest[0] != fixture_check.digest[0] || entry->digest[1] != fixture_check.digest[1])
		{
			unsigned long const *words = (unsigned long const *)object_header_get(object_index)->datum;
			unsigned long k;

			differ |= 1, fixture_check.differ_kinds[0]++;
			/* (the first few: which words the update wrote) */
			for (k = 0; k < NUMBEROF(fixture_check.words) && fixture_check.told < 24; k++)
			{
				if (words[k] != fixture_check.words[k])
				{
					printf("halo: inert-fixtures-check: object %08lx word 0x%03lx %08lx -> %08lx\n",
						(unsigned long)object_index, k * 4, fixture_check.words[k], words[k]);
					fixture_check.told++;
				}
			}
			if (fixture_check.told < 24 && (object_header_get(object_index)->flags != fixture_check.header_flags_whole ||
				object_header_get(object_index)->cluster_index != fixture_check.cluster_index))
			{
				printf("halo: inert-fixtures-check: object %08lx header flags %02x -> %02x cluster %d -> %d\n",
					(unsigned long)object_index, fixture_check.header_flags_whole, object_header_get(object_index)->flags,
					fixture_check.cluster_index, object_header_get(object_index)->cluster_index);
				fixture_check.told++;
			}
		}
		if (memcmp(node, fixture_check.node, sizeof(node)))
			differ |= 2, fixture_check.differ_kinds[1]++;
		if (flags != fixture_check.flags || header_flags != fixture_check.header_flags)
			differ |= 4, fixture_check.differ_kinds[2]++;
		if (memcmp(sphere, fixture_check.sphere, sizeof(sphere)))
			differ |= 8, fixture_check.differ_kinds[3]++;
		if (memcmp(lights, fixture_check.lights, sizeof(lights)))
			differ |= 16, fixture_check.differ_kinds[4]++;
		fixture_check.compared++;
		if (differ)
			fixture_check.differ++;
		fixture_check.object_index = NONE;
		if (fixture_check.compared % 2048 == 0)
			printf("halo: inert-fixtures-check: %lu compared, %lu differ (digest %lu, node %lu, flags %lu, sphere %lu, "
				"lights %lu); woke %lu\n", fixture_check.compared, fixture_check.differ, fixture_check.differ_kinds[0],
				fixture_check.differ_kinds[1], fixture_check.differ_kinds[2], fixture_check.differ_kinds[3],
				fixture_check.differ_kinds[4], fixtures.woke);
	}
#else
	if ((fixtures.slept + fixtures.woke) % 8192 == 0 && fixtures.slept)
		printf("halo: inert-fixtures: %lu updates slept, %lu woke\n", fixtures.slept, fixtures.woke);
#endif
}
#endif

/* ---------- globals */

/* ---------- public code */

void light_fixtures_initialize(
	void)
{
	return;
}

void light_fixtures_dispose(
	void)
{
	return;
}

void light_fixtures_initialize_for_new_map(
	void)
{
#ifdef DC_FIXTURES_CENSUS_BUILT
	fixtures_forget(); /* port: (phase LDB) */
#endif
	return;
}

void light_fixtures_dispose_from_old_map(
	void)
{
#ifdef DC_FIXTURES_CENSUS_BUILT
	fixtures_forget(); /* port: (phase LDB) */
#endif
	return;
}

void light_fixture_place(
	long object_index,
	struct scenario_light_fixture_datum *scenario_light_fixture)
{
	struct light_fixture_datum *light_fixture = light_fixture_get(object_index);

	light_fixture_definition_get(light_fixture->definition_index);
	device_add_scenario_information(object_index, &scenario_light_fixture->device);
	light_fixture->light_fixture.color = scenario_light_fixture->color;
	light_fixture->light_fixture.intensity = scenario_light_fixture->intensity;
	light_fixture->light_fixture.falloff_angle = scenario_light_fixture->falloff_angle;
	light_fixture->light_fixture.cutoff_angle = scenario_light_fixture->cutoff_angle;
	/* port: phase FS (convert --trim-fold-fixtures, fixtures_fold.py's FOLD_MARK in the placement's unused word): its
	model is the structure's now, so the views leave it out of their rendered objects */
	if (scenario_light_fixture->object.unused == 0x444C4F46UL)
	{
		render_objects_folded_fixture_add(object_index);
	}
#ifdef DC_FIXTURES_CENSUS_BUILT
	fixture_census(object_index, scenario_light_fixture); /* port: (phase LDB, above) */
#endif

	return;
}

boolean light_fixture_new(
	long object_index)
{
	struct light_fixture_datum *light_fixture = light_fixture_get(object_index);

	light_fixture_definition_get(light_fixture->definition_index);
	return TRUE;
}

void light_fixture_delete(
	long object_index)
{
	render_objects_folded_fixture_remove(object_index); /* port: (phase FS) */
#ifdef DC_FIXTURES_CENSUS_BUILT
	{
		/* port: (phase LDB) no longer an inert fixture */
		long absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(object_index);

		if (inert_fixture_get(object_index))
		{
			fixtures.entries[fixtures.slot[absolute] - 1].object_index = NONE;
			fixtures.slot[absolute] = 0;
		}
	}
#endif
	return;
}

boolean light_fixture_update(
	long object_index)
{
	struct light_fixture_datum *light_fixture = light_fixture_get(object_index);

	light_fixture_definition_get(light_fixture->definition_index);
	return TRUE;
}

/* ---------- private code */
