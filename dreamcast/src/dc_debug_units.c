/*
DC_DEBUG_UNITS.C

The game's debug units (build.py DC_DEBUG_GAME_UNITS) as every Dreamcast
build has them: none (the log, the project log, "Two discs: campaign and
multiplayer"). They are the debug displays
the console's switches turn on, all off by default: render_debug.c's shapes
and strings (each frame's cache of them, and the camera, player, structure,
BSP and input readouts), collision_debug.c's sprays, and the AI's debug
display (ai_debug.c: its selected actor, paths, lines of fire and sight,
speech tests). And stack_walk_windows.c's walk of the stack for an error's
report, which has no symbols to name on the Dreamcast (a crash is
symbolised from halo.elf instead: dreamcast/tools/where.sh). Each function
the game calls in them does here what it does there with the displays off;
the switches HaloScript's globals name are kept, so that setting one does
nothing.

Built as the game's units are (build.py), against their headers.
*/

#include "cseries.h"
#include "ai/ai_debug.h"
#include <stdlib.h>
#include "math/real_math.h"

struct real_matrix4x3;

/* ---------- render_debug.c (nothing is drawn) */

boolean debug_bsp = FALSE;
boolean debug_camera = FALSE;
boolean debug_input = FALSE;
boolean debug_permanent_decals = FALSE;
boolean debug_player = FALSE;
boolean debug_structure = FALSE;

void render_debug(void) {}
void render_debug_line(boolean immediate, real_point3d const *point0, real_point3d const *point1, real_argb_color const *color) {}
void render_debug_matrix(boolean immediate, struct real_matrix4x3 const *matrix, real size) {}
void render_debug_pill(boolean immediate, real_point3d const *base, real_vector3d const *height, real width, real_argb_color const *color) {}
void render_debug_point(boolean immediate, real_point3d const *point, real size, real_argb_color const *color) {}
void render_debug_sphere(boolean immediate, real_point3d const *center, real radius, real_argb_color const *color) {}
void render_debug_string(boolean immediate, char const *string) {}
void render_debug_string_at_point(boolean immediate, real_point3d const *point, char const *string, real_argb_color const *color) {}
void render_debug_triangle(boolean immediate, real_point3d const *point0, real_point3d const *point1, real_point3d const *point2, real_argb_color const *color) {}
void render_debug_vector(boolean immediate, real_point3d const *point, real_vector3d const *vector, real size, real_argb_color const *color) {}
void render_debug_vectors(boolean immediate, const real_point3d *point, const real_vector3d *forward, const real_vector3d *up, real size) {}

/* ---------- collision_debug.c (its switches, as it sets them) */

boolean collision_debug_flag_front_facing_surfaces = TRUE;
boolean collision_debug_flag_ignore_invisible_surfaces = TRUE;
boolean collision_debug_flag_structure = TRUE;
boolean collision_debug_flag_media = TRUE;
boolean collision_debug_flag_objects = TRUE;
real collision_debug_length = 100.0f;
real collision_debug_width = 0.0f;
real collision_debug_height = 0.0f;
boolean collision_debug_phantom_bsp = FALSE;

/* ---------- stack_walk_windows.c (no symbols: the report has no stack) */

void stack_walk_initialize(void) {}
void stack_walk_dispose(void) {}
void stack_walk(short levels_to_ignore) {}

/* ---------- ai_debug.c (the AI's switches, which the AI reads, as
ai_debug_initialize sets them; nothing is recorded or shown) */

struct ai_debug_state ai_debug;
struct actor_debug_info *actor_debug_array = NULL;
/* (every actor's debug record, AI_DEBUG_ACTOR_RECORD: written, never read) */
struct actor_debug_info ai_debug_scratch_record;
static struct ai_debug_actor_record *ai_debug_actor_records_made;

void ai_debug_initialize(
	void)
{
	csmemset(&ai_debug, 0, sizeof(ai_debug));
	ai_debug.selected_actor_index = NONE;
	ai_debug.selected_squad_index = NONE;
	ai_debug.last_render_id = 1;
	ai_debug.render = TRUE;
	/* (ai_debug.h: the actor records on the heap; port: none on the network
	disc, which has no actors to record: 32 KB, LAN M1) */
#if !defined(HALO_DC_NETWORK_MP) && !defined(HALO_DC_AI_DEBUG_OUT)
	/* (phase CM2, build.py --ai-debug-out, the campaign program: the records are written and never read, ai_debug.h
	AI_DEBUG_ACTOR_RECORD, and nothing else touches ai_debug.actor_record: 32 KB) */
	if (!ai_debug_actor_records_made)
	{
		ai_debug_actor_records_made = calloc(NUMBER_OF_AI_DEBUG_ACTOR_RECORDS, sizeof(struct ai_debug_actor_record));
	}
#endif
	ai_debug.actor_record = ai_debug_actor_records_made;
}

void ai_debug_dispose(void) {}
void ai_debug_initialize_for_new_map(void) {}
void ai_debug_dispose_from_old_map(void) {}
void ai_debug_update(void) {}
void ai_debug_render(void) {}
void ai_debug_actor_deleted(long actor_index) {}
/* (no path is recorded: the Dreamcast's ai_debug.c keeps none either,
MAXIMUM_AI_DEBUG_PATH_STORAGE) */
struct path_debug_storage *ai_debug_get_path_storage(long actor_index) { return NULL; }
void ai_debug_lineoffire_new(real_point3d const *start, real_vector3d const *vector) {}
void ai_debug_lineoffire_addpill(real_point3d const *start, real_vector3d const *vector, real radius, boolean hit) {}
void ai_debug_lineoffire_success(boolean success) {}
void ai_debug_lineofsight(real_point3d const *start, short start_key, real_point3d const *end, short end_key) {}
void ai_debug_idle_look_clear(long unit_index) {}
void ai_debug_idle_look_addprop(long prop_index, real weight) {}
void ai_debug_select_actor(long encounter_index, long actor_index) {}
void ai_debug_select_encounter(long encounter_index) {}
void ai_debug_change_selected_actor(boolean forward) {}
void ai_debug_change_selected_encounter(boolean forward) {}
void ai_debug_communication_focus(long name_count, char const **names) {}
void ai_debug_communication_ignore(long name_count, char const **names) {}
void ai_debug_communication_suppress(long name_count, char const **names) {}
boolean ai_debug_highlight_cluster(short index, real_argb_color const **highlight_color) { return FALSE; }
void ai_debug_sound_point_set(void) {}
void ai_debug_speak(char const *vocalization_name) {}
void ai_debug_speak_list(char const *list_name) {}
void ai_debug_teleport_to(long encounter_index) {}
void ai_debug_vocalize(char const *priority_name, char const *vocalization_name) {}

/* (an actor's description in an error: none) */
char *ai_debug_describe_actor(
	long actor_index,
	long unit_index,
	boolean include_squad,
	char *buffer,
	long bufsize)
{
	if (bufsize > 0)
		*buffer = 0;
	return buffer;
}
