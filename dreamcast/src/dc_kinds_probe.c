/* dc_kinds_probe.c: PROBE (phase G2, build.py --probe-define HALO_DC_PROBE_KINDS; never a play build).

An object's kind for the bench's by-kind split (dc_bench.h, DC_KIND_*), and a census of the map's objects whose look
reads the game's time (they sway, spin or pulse: N39's resting skip refuses them, SB's merge leaves them out), with
their update and draw time by definition. an internal note */

#include "cseries.h"
#include "objects/objects.h"
#include "objects/object_types.h"
#include "objects/object_definitions.h"
#include "memory/data.h"
#include "tag_files/tag_files.h"
#include "models/models.h"
#include "models/model_definitions.h"
#include "dc_bench.h"
#ifdef HALO_DC_PROBE_N166
#include "units/bipeds.h"
#include "game/players.h"
short dc_n166_view = -1;
#endif

#include <stdio.h>
#include <string.h>

#ifdef HALO_DC_PROBE_KINDS

extern struct data_array *object_header_data;
int dc_resting_animates(long object_index); /* (dc_resting.c) */

/* a definition's facts, kept: its name has "flag" in it (the CTF flag is a weapon) */
#define KINDS_DEFINITIONS 128
static struct
{
	long definition;
	unsigned char flag;
} definitions[KINDS_DEFINITIONS];
static int definition_count;

static int definition_is_flag(long definition)
{
	int at;

	for (at = 0; at < definition_count && definitions[at].definition != definition; at++)
		;
	if (at == definition_count)
	{
		char const *name = tag_get_name(definition);

		if (at == KINDS_DEFINITIONS)
			return name && strstr(name, "flag") != NULL;
		definitions[at].definition = definition;
		definitions[at].flag = name && strstr(name, "flag") != NULL;
		definition_count++;
	}
	return definitions[at].flag;
}

int dc_kind_of(long object_index)
{
	struct object_datum const *object;

	if (object_index == NONE)
		return DC_KIND_NONE;
	object = object_peek(object_index);
	switch (object->object.type)
	{
	case _object_type_biped:
#ifdef HALO_DC_PROBE_N166
		/* (phase N166: the dead bit is a damage flag; G2's test of the object's flags never named a body) */
		if (!TEST_FLAG(object->object.damage_flags, _object_dead_bit))
			return DC_KIND_BIPED;
		if (dc_n166_view >= 0)
		{
			long player_index = local_player_get_player_index(dc_n166_view);

			if (player_index != NONE && player_get(player_index)->dead_unit_index == object_index)
				return DC_KIND_BODY_OWN; /* (the death camera's: dead_camera.c follows the player's dead unit) */
		}
		{
			struct biped_datum const *biped = (struct biped_datum const *)object;

			if (TEST_FLAG(biped->biped.flags, _biped_limp_body_physics_active_bit) &&
				biped->biped.limp_body_current_relaxation_iterations < biped->biped.limp_body_max_relaxation_iterations)
				return DC_KIND_BODY_RELAX;
		}
		return DC_KIND_BODY;
#else
		return TEST_FLAG(object->object.flags, _object_dead_bit) ? DC_KIND_BODY : DC_KIND_BIPED;
#endif
	case _object_type_weapon:
		if (definition_is_flag(object->definition_index))
			return DC_KIND_FLAG;
		return object->object.parent_object_index != NONE ? DC_KIND_WEAPON_HELD : DC_KIND_WEAPON_FLOOR;
	case _object_type_equipment:
		return DC_KIND_EQUIPMENT;
	case _object_type_projectile:
		return DC_KIND_PROJECTILE;
	case _object_type_vehicle:
		return DC_KIND_VEHICLE;
	case _object_type_scenery:
		return dc_resting_animates(object_index) ? DC_KIND_SCENERY_ANIMATED : DC_KIND_SCENERY_STILL;
	case _object_type_machine:
		return DC_KIND_MACHINE;
	case _object_type_control:
		return DC_KIND_CONTROL;
	case _object_type_light_fixture:
		return DC_KIND_FIXTURE;
	default:
		return DC_KIND_OTHER;
	}
}

int dc_kind_of_any(long object_index)
{
	unsigned long absolute = (unsigned long)object_index & 0xffff;
	struct object_header_datum const *header;

	if (object_index == NONE || !((unsigned long)object_index >> 16) || absolute >= (unsigned long)object_header_data->count)
		return DC_KIND_NONE;
	header = (struct object_header_datum const *)object_header_data->data + absolute;
	if (header->identifier != (short)((unsigned long)object_index >> 16) || !header->datum)
		return DC_KIND_NONE;
	return dc_kind_of(object_index);
}

/* ---------- every definition working: its time by line (charged exclusively, as the kinds' is: dc_bench.c), its
updates and draws counted; the interval's and the route's */

#ifdef HALO_DC_PROBE_N166
#define KINDS_LOOKS 180 /* (phase N166: effects and decals too) */
#else
#define KINDS_LOOKS 120
#endif
#define LINES DC_BENCH_LINE_COUNT
struct look
{
	long definition;
	unsigned char kind, why, nodes, parts;
	unsigned long long updates, draws;
	unsigned long long us[LINES];
};
static struct look looks[KINDS_LOOKS], looks_route[KINDS_LOOKS];
static int look_count;
static short look_index[4096]; /* (a definition's tag index -> its slot + 1) */
static unsigned long looks_reports;

int dc_kinds_slot(long definition)
{
	int at;

	if (definition == NONE)
		return -1;
	at = look_index[definition & 4095] - 1;
	if (at >= 0 && looks[at].definition == definition)
		return at;
	for (at = 0; at < look_count && looks[at].definition != definition; at++)
		;
	if (at == look_count)
	{
		struct object_definition const *object_definition;

		if (at == KINDS_LOOKS)
			return -1;
		memset(&looks[at], 0, sizeof(looks[at]));
		looks[at].definition = definition;
		object_definition = object_definition_get(definition);
		if (object_definition && object_definition->object.model.index != NONE)
		{
			struct model *model = model_definition_get(object_definition->object.model.index);

			looks[at].nodes = (unsigned char)MIN(model->nodes.count, 255);
			looks[at].parts = (unsigned char)MIN(model->geometries.count, 255);
		}
		look_count++;
	}
	look_index[definition & 4095] = (short)(at + 1);
	return at;
}

#ifdef HALO_DC_PROBE_N166
/* (phase N166) a tag that is not an object's definition (an effect, a decal): its own slot, no model read */
static int kinds_slot_tag(long tag_index, int kind)
{
	int at;

	if (tag_index == NONE)
		return -1;
	at = look_index[tag_index & 4095] - 1;
	if (at >= 0 && looks[at].definition == tag_index)
		return at;
	for (at = 0; at < look_count && looks[at].definition != tag_index; at++)
		;
	if (at == look_count)
	{
		if (at == KINDS_LOOKS)
			return -1;
		memset(&looks[at], 0, sizeof(looks[at]));
		looks[at].definition = tag_index;
		looks[at].kind = (unsigned char)kind;
		look_count++;
	}
	look_index[tag_index & 4095] = (short)(at + 1);
	return at;
}

int dc_kind_enter_tag(int kind, long tag_index)
{
	int slot = kinds_slot_tag(tag_index, kind);

	if (slot >= 0)
		looks[slot].updates++;
	return dc_kind_switch(kind, slot);
}
#endif

void dc_kinds_slot_charge(int slot, int line, unsigned long long us)
{
	looks[slot].us[line] += us;
}

int dc_kind_enter_object(long object_index)
{
	if (object_index == NONE)
		return dc_kind_enter(DC_KIND_NONE);
	return dc_kind_switch(dc_kind_of(object_index), dc_kinds_slot(object_peek(object_index)->definition_index));
}

void dc_kinds_look_count(long object_index, int draw)
{
	struct object_datum const *object = object_peek(object_index);
	int at = dc_kinds_slot(object->definition_index);

	if (at < 0)
		return;
	looks[at].kind = (unsigned char)dc_kind_of(object_index);
	if (object->object.type >= _object_type_scenery)
		looks[at].why |= (unsigned char)dc_resting_animates(object_index);
	if (draw)
		looks[at].draws++;
	else
		looks[at].updates++;
}

static void looks_print(const char *head, unsigned long frame, struct look const *table, int count, double n)
{
	int at;

	for (at = 0; at < count; at++)
	{
		struct look const *look = &table[at];

		printf("%s: frame=%lu kind=%d why=%d nodes=%d parts=%d updates=%.2f draws=%.2f tick_us=%.1f prep_us=%.1f "
			"objects_us=%.1f effects_us=%.1f other_us=%.1f name=%s\n", head, frame, look->kind, look->why, look->nodes,
			look->parts, look->updates / n, look->draws / n, (double)look->us[DC_BENCH_LINE_TICK] / n,
			(double)look->us[DC_BENCH_LINE_PREP] / n, (double)look->us[DC_BENCH_LINE_OBJECTS] / n,
			(double)look->us[DC_BENCH_LINE_EFFECTS] / n, (double)(look->us[DC_BENCH_LINE_OTHER] +
			look->us[DC_BENCH_LINE_HUD] + look->us[DC_BENCH_LINE_STRUCTURE]) / n, tag_get_name(look->definition));
	}
}

int dc_bench_route_state(void); /* (dc_bench.c) */

/* the interval's: into the route's while one runs; printed; cleared (the slots kept: the current one may be
working) */
void dc_kinds_looks_report(unsigned long frame, unsigned long frames, int print)
{
	int at, line;

	if (dc_bench_route_state() == 1 || (!print && dc_bench_route_state() == 0 && ++looks_reports > 3))
		for (at = 0; at < look_count; at++)
		{
			looks_route[at].definition = looks[at].definition;
			looks_route[at].kind = looks[at].kind;
			looks_route[at].why |= looks[at].why;
			looks_route[at].nodes = looks[at].nodes;
			looks_route[at].parts = looks[at].parts;
			looks_route[at].updates += looks[at].updates;
			looks_route[at].draws += looks[at].draws;
			for (line = 0; line < LINES; line++)
				looks_route[at].us[line] += looks[at].us[line];
		}
	if (print)
		looks_print("kinds-look", frame, looks, look_count, frames ? (double)frames : 1.0);
	for (at = 0; at < look_count; at++)
	{
		looks[at].updates = looks[at].draws = 0;
		memset(looks[at].us, 0, sizeof(looks[at].us));
	}
}

void dc_kinds_looks_route_peek(unsigned long frame, unsigned long long frames)
{
	looks_print("kinds-look-route", frame, looks_route, look_count, frames ? (double)frames : 1.0);
}

void dc_kinds_looks_route(unsigned long frame, unsigned long long frames)
{
	looks_print("kinds-look-route", frame, looks_route, look_count, frames ? (double)frames : 1.0);
	memset(looks_route, 0, sizeof(looks_route));
}

/* the map's objects of the types that may sway (scenery, devices, sound scenery), by definition: how many, and why
their look reads the game's time */
void dc_kinds_census(void)
{
	static const char *const type_names[NUMBER_OF_OBJECT_TYPES] = {
		"biped", "vehicle", "weapon", "equipment", "garbage", "projectile", "scenery", "machine", "control",
		"light_fixture", "placeholder", "sound_scenery" };
	struct
	{
		long definition;
		short type, why, count;
	} rows[160];
	int row_count = 0, at;
	struct object_header_datum *header = (struct object_header_datum *)object_header_data->data;
	short i, count = object_header_data->count;

	for (i = 0; i < count; i++, header++)
	{
		long object_index;
		struct object_datum const *object;
		int why;

		if (!header->identifier || !header->datum || header->type < _object_type_scenery)
			continue;
		object_index = DATUM_INDEX_NEW(i, header->identifier);
		object = object_peek(object_index);
		why = dc_resting_animates(object_index);
		for (at = 0; at < row_count && (rows[at].definition != object->definition_index || rows[at].why != why); at++)
			;
		if (at == row_count)
		{
			if (at == (int)(sizeof(rows) / sizeof(rows[0])))
				continue;
			rows[at].definition = object->definition_index;
			rows[at].type = header->type;
			rows[at].why = (short)why;
			rows[at].count = 0;
			row_count++;
		}
		rows[at].count++;
	}
	for (at = 0; at < row_count; at++)
	{
		struct object_definition const *definition = object_definition_get(rows[at].definition);

		printf("kinds-def: type=%s why=%d count=%d name=%s model=%s\n", type_names[rows[at].type], rows[at].why,
			rows[at].count, tag_get_name(rows[at].definition),
			definition && definition->object.model.index != NONE ? tag_get_name(definition->object.model.index) : "-");
	}
}

#endif
