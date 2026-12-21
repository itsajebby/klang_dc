/*
OBJECT_LIGHTS.C

symbols in this file:
00128730 0030:
	_texture_cache_bitmap_load (0000)
00128760 0020:
	_shade_scalar (0000)
00128780 0040:
	_shade_vector2d (0000)
001287C0 0060:
	_shade_vector3d (0000)
00128820 0100:
	_sample_lightmap (0000)
00128920 00f0:
	_sample_diffuse_texture (0000)
00128A10 0020:
	_should_render_lights (0000)
00128A30 00c0:
	_lights_initialize (0000)
00128AF0 0010:
	_lights_dispose (0000)
00128B00 0030:
	_lights_initialize_for_new_map (0000)
00128B30 0020:
	_lights_dispose_from_old_map (0000)
00128B50 0010:
	_lights_enable (0000)
00128B60 0040:
	_light_delete (0000)
00128BA0 0060:
	_light_build_cluster_array (0000)
00128C00 00d0:
	_object_get_self_illumination (0000)
00128CD0 0260:
	_light_particle (0000)
00128F30 0060:
	_light_disconnect_from_map (0000)
00128F90 00b0:
	_lights_disconnect_from_structure_bsp (0000)
00129040 0020:
	_light_attenuation (0000)
00129060 00a0:
	_brighten_real_rgb_color (0000)
00129100 0020:
	_cluster_get_first_light (0000)
00129120 0020:
	_cluster_get_next_light (0000)
00129140 0040:
	_light_marker_begin (0000)
00129180 0060:
	_light_unmarked (0000)
001291E0 0060:
	_light_mark (0000)
00129240 0040:
	_light_marker_end (0000)
00129280 0110:
	_render_debug_light (0000)
00129390 00e0:
	_lights_queue_lens_flare (0000)
00129470 0230:
	_find_point_lights_for_object_in_cluster (0000)
001296A0 0400:
	_build_distant_lights (0000)
00129AA0 00f0:
	_light_compute_bounding_sphere (0000)
00129B90 00e0:
	_light_get_bounding_sphere (0000)
00129C70 01d0:
	_lights_render_diffuse (0000)
00129E40 0150:
	_lights_render_specular (0000)
00129F90 02d0:
	_lights_illumination_at_point (0000)
0012A260 0110:
	_lights_prepare_for_object_dynamic (0000)
0012A370 03b0:
	_lights_distant_lighting_at_point (0000)
0012A720 0280:
	_light_reconnect_to_map (0000)
0012A9A0 0060:
	_lights_reconnect_to_structure_bsp (0000)
0012AA00 00e0:
	_light_new (0000)
0012AAE0 00f0:
	_light_new_unattached (0000)
0012ABD0 0960:
	_lights_preprocess_scene (0000)
0012B530 0340:
	_lights_prepare_for_object_static (0000)
002896C0 00b0:
	_default_object_lighting (0000)
00289770 0021:
	??_C@_0CB@NDAECIIM@c?3?2halo?2source?2objects?2objects?4h@ (0000)
00289798 00b9:
	??_C@_0LJ@HECDDFBP@material?9?$DOlightmap_vertices?4type@ (0000)
00289854 0027:
	??_C@_0CH@GHJLLMCD@c?3?2halo?2SOURCE?2objects?2object_li@ (0000)
00289880 0095:
	??_C@_0JF@BFHNCHBA@material?9?$DOvertices?4type?$DN?$DN_raster@ (0000)
00289918 002c:
	??_C@_0CM@CCFOPHPG@couldn?8t?5allocate?5memory?5for?5obj@ (0000)
00289944 0014:
	??_C@_0BE@MMBBLMKK@lights_game_globals?$AA@ (0000)
00289958 000b:
	??_C@_0L@PNIBKHKO@light_data?$AA@ (0000)
00289964 000f:
	??_C@_0P@MLOLKFEJ@lights?5globals?$AA@ (0000)
00289974 0007:
	??_C@_06IDBEMGIK@lights?$AA@ (0000)
0028997C 003b:
	??_C@_0DL@OAOFOGFN@TEST_FLAG?$CIlight?9?$DOflags?0?5_point_l@ (0000)
002899B8 0023:
	??_C@_0CD@CEANBCDI@?$CBlights_globals?4marker_initializ@ (0000)
002899DC 0022:
	??_C@_0CC@DMOOLGHL@lights_globals?4marker_initialize@ (0000)
00289A00 0004:
	__real@3f34fdf4 (0000)
00289A04 003c:
	??_C@_0DM@NOKGCMAM@?$CBTEST_FLAG?$CIlight?9?$DOflags?0?5_point_@ (0000)
00289A40 002a:
	??_C@_0CK@JMHDKADE@lens_flare_parameters?4light_iden@ (0000)
00289A6C 0035:
	??_C@_0DF@MMLEIBDB@light?9?$DOcolor?4blue?5?$DO?$DN0?40f?5?$CG?$CG?5ligh@ (0000)
00289AA4 0035:
	??_C@_0DF@KFPEGOCE@light?9?$DOcolor?4green?$DO?$DN0?40f?5?$CG?$CG?5ligh@ (0000)
00289ADC 0033:
	??_C@_0DD@NIPJINKE@light?9?$DOcolor?4red?5?$DO?$DN0?40f?5?$CG?$CG?5light@ (0000)
00289B10 0004:
	__real@bf3504f3 (0000)
0030B388 0605:
	_data_0030b388 (0000)
	_object_light_ambient_base (05f8)
	_object_light_ambient_scale (05fc)
	_object_light_secondary_scale (0600)
	_object_light_interpolate (0604)
00456E94 0004:
	_lights_game_globals (0000)
*/

/* ---------- headers */

/* objects.h lies in this unit's own directory, so January's __FILE__ for it was the absolute
   path (see OBJECTS_H_FILE in objects.h) */
#define OBJECTS_H_FILE "c:\\halo\\source\\objects\\objects.h"

#include "cseries/cseries.h"
#include "cseries/errors.h"
#include "cseries/profile.h"
#include "bitmaps/bitmaps.h"
#include "bitmaps/bitmap_group.h"
#include "bitmaps/bitmap_group_lookup.h"
#include "bitmaps/bitmaps_sampling.h"
#include "bitmaps/bitmap_utilities.h"
#include "effects/decals.h"
#include "math/real_math.h"
#include "cache/texture_cache.h"
#include "game/game.h"
#include "game/game_engine.h"
#include "interface/first_person_weapons.h"
#include "math/periodic_functions.h"
#include "memory/data.h"
#include "objects/light_definitions.h"
#include "objects/object_lights.h"
#include "objects/object_lights_rendering.h"
#include "objects/objects.h"
#include "render/render.h"
#include "render/render_debug.h"
#include "rasterizer/rasterizer.h"
#include "rasterizer/rasterizer_environment.h"
#include "rasterizer/rasterizer_geometry.h"
#include "rasterizer/rasterizer_geometry_environment.h"
#include "rasterizer/rasterizer_lights.h"
#include "saved games/game_state.h"
#include "scenario/scenario.h"
#include "shaders/shader_definitions.h"
#include "structures/cluster_partitions.h"
#include "structures/structure_bsp_definitions.h"
#include "structures/structure_render.h"
#include "structures/structure_render_lights.h"
#include "structures/structures.h"
#include "structures/structure_vector_tests.h"
#include "structures/structure_visibility.h"
#include "tag_files/tag_groups.h"
#include "units/units.h"
#include "cache/cache_files.h" /* port: (tag_iterator: light_port_glow_definition_get) */
#if defined(HALO_DC_MODEL_LIGHTS_OUT) || defined(HALO_DC_PROBE_SW1)
#include "dc_bench.h" /* (DC_SW1) */
#include "game/players.h"
/* port: (phase ML, N168's ML, N164's CB-B; the user, 2026-12-07 "yes on ML for 4 views"; cut tier 2; build.py --model-lights-out) at 4 views no
point light (a muzzle flash, an impact, a plasma bolt) is given to an object's lighting, so no model takes one; the first person's weapon
keeps its lights (lights_prepare_for_object_dynamic_lit), and effects, particles and the structure are lit as before. Rendering only:
the lights are the same to the game; 1-3 views as before */
#define MODEL_LIGHTS_OUT_ON (DC_SW1(DC_SW1_MODEL_LIGHTS_OUT) && local_player_count() >= DC_N171_VIEWS(DC_N171_ML, 4))
#else
#define MODEL_LIGHTS_OUT_ON 0
#endif
#if (defined(HALO_DC_LIGHT_LISTS_DIRECT) || defined(HALO_DC_PROBE_SW1)) && !defined(HALO_DC_OBJECTS_WALKED_ONCE)
#include "dc_bench.h" /* port: SW1 (DC_SW1) */
#include "objects/reference_lists.h"
#define LIGHT_LISTS_DIRECT_BUILT
#endif
#include "physics/breakable_surfaces.h" /* port: (N88 L1: the memo's key) */

/* port: phase N57's G2 (build.py --lights-once, or the A/B window of --small-wins-8-ab): a light's colour (its object's
function value, interpolated and scaled) and its bounding sphere made once a frame, not once a view: the views of a split
screen share the frame's tick, so the numbers are the same in each. --lights-once-check makes them again and compares */
#if defined(HALO_DC_LIGHTS_ONCE) || defined(HALO_DC_LIGHTS_ONCE_CHECK)
#define LIGHTS_ONCE_BUILT 1
#define LIGHTS_ONCE 1
#elif defined(HALO_DC_SMALL_WINS_8_AB)
#include "dc_bench.h"
#define LIGHTS_ONCE_BUILT 1
#define LIGHTS_ONCE DC_AB3(DC_AB3_LIGHTS_ONCE)
#endif

/* port: phase N106's FS (build.py --flares-prep-off, or the A/B window of --flares-prep-off-ab;
an internal note): where the views' lens flares are not drawn (DC_SPLIT_FLARES_OFF, the project plan D68: at
2 views and more), the flares' parameters are not made: the BSP's flare markers per rendered cluster, each flared
light's markers, colour, scale and axes, and the queued flares' submits. Only the flares' occlusion tests and draw read
them (rasterizer_lights.c), and render.c skips both there, so the picture is the same. 0 where the flares are drawn */
#if defined(HALO_DC_FLARES_PREP_OFF)
#include "dc_bench.h"
#define FLARES_PREP_OFF (DC_SPLIT_FLARES_OFF)
#elif defined(HALO_DC_FLARES_PREP_OFF_AB)
#include "dc_bench.h"
#define FLARES_PREP_OFF (DC_AB3(DC_AB3_FLARES_PREP_OFF) != 0 && DC_SPLIT_FLARES_OFF)
#else
#define FLARES_PREP_OFF 0
#endif

/* port: phase LDB's LD2 (build.py --flare-lights-off, off; an internal note, LD's design
an internal note): where the views' lens flares are not drawn (DC_SPLIT_FLARES_OFF, the project plan D68:
2 views and more), an object's light whose definition is not dynamic is not made. Such a light exists only for its
lens flare: it is no rasterizer light (lights_preprocess_scene submits only dynamic ones), so no object's light list
takes it (find_point_light_for_object), and lights_illumination_at_point adds only dynamic ones. Its one other reader,
object_get_self_illumination, feeds only the units' debug print (units.c, phase N39's find 2). When the flares come
back (the postgame's single screen, or an A/B window) the lights are made again (objects_flare_lights_set), so a
flare is never missing where it is drawn. --flare-lights-off-check makes them anyway and counts every read of one past
the flares' skipped paths: 'halo: flare-lights-off-check: ... reads=0' */
#if defined(HALO_DC_FLARE_LIGHTS_OFF) || defined(HALO_DC_FLARE_LIGHTS_OFF_CHECK) || defined(HALO_DC_FLARE_LIGHTS_OFF_AB)
#include "dc_bench.h"
#include "objects/object_definitions.h"
#define FLARE_LIGHTS_OFF_BUILT 1
#if defined(HALO_DC_FLARE_LIGHTS_OFF_AB)
#define FLARE_LIGHTS_OFF_ON (DC_AB5(DC_AB5_FLARE_LIGHTS_OFF) != 0)
#else
#define FLARE_LIGHTS_OFF_ON 1
#endif
#define FLARE_LIGHTS_OFF (FLARE_LIGHTS_OFF_ON && DC_SPLIT_FLARES_OFF)
static void objects_flare_lights_set(boolean off);
boolean light_flare_only(long light_index);
static long flare_lights_applied; /* (the state the objects' lights were last made for: bit 0 LD2's, bit 1 the held
weapons' flares') */
#ifdef HALO_DC_FLARE_LIGHTS_OFF_CHECK
static struct
{
	unsigned long frames, lights, reads, read_kinds[4];
} flare_lights_check;
#define FLARE_LIGHT_READ(kind) ((kind) < 2 ? flare_lights_check.reads++ : 0, flare_lights_check.read_kinds[(kind)]++)
#endif
#endif

/* port: the held weapons' glows (build.py --held-weapon-flares, off; the maintainer, 2026-11-20, the user's E: "Needler glow
back as well"; dc_bench.h's DC_HELD_WEAPON_FLARES): where the views' lens flares are not drawn (D68), a weapon's
flare-only lights (a light whose definition is not dynamic: the plasma pistol's charge and prongs, the plasma rifle's
heat, the needler's) keep their flares while a unit holds the weapon, in every view, as at 1 view. With LD2 such a
weapon's lights are made when a unit takes it (object_attach_to_node) and let go when it is dropped (object_detach);
its flares are the only ones made (lights_preprocess_scene) and render.c tests and draws them. Every other flare stays
cut */
#if defined(HALO_DC_HELD_WEAPON_FLARES) || defined(HALO_DC_HELD_WEAPON_FLARES_AB)
#include "dc_bench.h"
#include "objects/object_definitions.h"
#include "render/render_cameras_internal.h" /* (M: render_frustum_sphere_visible) */
#endif
#ifndef DC_HELD_WEAPON_FLARES
#define DC_HELD_WEAPON_FLARES 0
#endif
#ifdef DC_HELD_WEAPON_FLARES_BUILT
/* (E: the held weapon's lights made, and their flares; the A/B's decomposition makes the lights alone; C,
--held-weapon-flares-fp, makes no light: each view's own first-person weapon's flares are drawn from its attachments,
held_weapon_flares_first_person) */
#define HELD_WEAPON_LIGHTS (DC_HELD_WEAPON_FLARES && !DC_HELD_WEAPON_FLARES_FP && !DC_HELD_WEAPON_FLARES_MARKERS)
#define HELD_WEAPON_LIGHT_FLARES (HELD_WEAPON_LIGHTS && !DC_HELD_WEAPON_LIGHTS_ONLY)
#define HELD_WEAPON_FIRST_PERSON_FLARES (DC_HELD_WEAPON_FLARES && (DC_HELD_WEAPON_FLARES_FP || DC_HELD_WEAPON_FLARES_MARKERS))
/* (M, --held-weapon-flares-markers: as C in the view's own first person, and every other held weapon's flares from its
markers: held_weapon_flares_third_person) */
#define HELD_WEAPON_THIRD_PERSON_FLARES (DC_HELD_WEAPON_FLARES && DC_HELD_WEAPON_FLARES_MARKERS)
#else
#define HELD_WEAPON_LIGHTS 0
#endif

/* port: phase N5's tick work (build.py --tick-work, or a window of
--tick-work-ab: an internal note) */
#if defined(HALO_DC_TICK_WORK) || defined(HALO_DC_TICK_WORK_AB)
#include "dc_bench.h"
#define TICK_WORK_BUILT 1
#ifdef HALO_DC_TICK_WORK
#define TICK_WORK 1
#else
#define TICK_WORK DC_AB(DC_AB_TICK_LIGHTS)
#endif
#endif
/* port: phase N23's T2 (build.py --tick-kernels: dc_node_kernel.h), with
N5's keep (it keeps the connection; T2 the light's place before it) */
#ifdef HALO_DREAMCAST
#include "dc_node_kernel.h"
#if defined(TICK_KERNELS_BUILT) && defined(TICK_WORK_BUILT)
#define LIGHTS_KEPT_BUILT 1
static void light_keys_clear(void);
#endif
#endif
/* port: phase N39 (build.py --resting-skip, --dark-lights-skip: dc_resting.h) */
#include "dc_resting.h"
void shield_glow_update(void); /* port: port/linux/game/shield_glow.c */
#ifdef HALO_DREAMCAST
#include "dc_bench.h" /* port: (DC_PREP_COUNT, phase N7's probe) */
#ifdef HALO_DREAMCAST
#include "dc_highwater.h" /* port: (HIGHWATER) */
#endif
#else
#define DC_PREP_COUNT(item, amount) ((void)0)
#define DC_PREP_BEGIN(name) ((void)0)
#define DC_PREP_END(item, name) ((void)0)
#endif

/* port: port/linux/src (halo.log) */
void platform_log(const char *format, ...);

/* ---------- constants */

enum
{
	_light_definition_dynamic_bit = 0,
	_light_definition_no_specular_bit,
	_light_definition_dont_light_own_object_bit,
	_light_definition_supersize_in_first_person_bit,
	_light_definition_is_first_person_flashlight_bit,
	_light_definition_dont_fade_active_camouflage_bit,
};

enum
{
	_point_light_dynamic_bit = 0,
	_point_light_connects_to_map_bit = 1,
	_point_light_connected_to_map_bit = 2,
	_point_light_attached_to_first_person_weapon_bit = 3,
	/* port: a glow the port colors and sizes itself (light_port_glow_set) */
	_point_light_port_glow_bit = 4,
};

enum
{
	MAXIMUM_CLUSTERS_PER_LIGHT = 512,
	LENS_FLARE_FIRST_PERSON_MARKER_FLAG = FLAG(7),
};

enum
{
	_distant_lighting_raycast_sideways_bit = 0,
	_distant_lighting_block_on_textures_bit,
	_distant_lighting_brighten_bit,
};

enum
{
	NUMBER_OF_LIGHTMAP_SAMPLE_SIDEWAYS_RAYCASTS = 4,
};

enum
{
	LENS_FLARE_DEFINITION_TAG = 'lens',
};

enum
{
	_shader_type_environment = 3,
};

/* ---------- macros */

#define light_get(index) \
	((struct light_datum *)datum_get(light_data, (index)))

#define light_definition_get(index) \
	((struct point_light_definition *)tag_get(LIGHT_DEFINITION_TAG, (index)))

#define lens_flare_definition_get(index) \
	((struct lens_flare_definition *)tag_get(LENS_FLARE_DEFINITION_TAG, (index)))

#define shader_environment_definition_get(shader) \
	((struct shader_environment_definition *)shader_get_and_verify_type( \
		(shader), \
		_shader_type_environment))

/* port: a material's vertices read through its GEOM block when the trim
made one (dc_xbox_native.c, FORMAT.md "GEOM"), else where the map has them */
void const *dc_geometry_environment_vertex(struct structure_material const *material, long index);
void const *dc_geometry_environment_lightmap_vertex(struct structure_material const *material, long index);
#define structure_material_get_vertex(material, vertex_index) \
	((struct environment_vertex_compressed const *)dc_geometry_environment_vertex((material), (vertex_index)))

#define structure_material_get_lightmap_vertex(material, vertex_index) \
	((struct environment_lightmap_vertex_compressed const *) \
		dc_geometry_environment_lightmap_vertex((material), (vertex_index)))

/* ---------- structures */

struct environment_vertex_compressed
{
	real_point3d position;
	unsigned long normal;
	unsigned long binormal;
	unsigned long tangent;
	real_point2d texcoord;
};

struct environment_lightmap_vertex_compressed
{
	unsigned long incident_radiosity;
	short lightmap_u;
	short lightmap_v;
};

struct shader_environment_definition
{
	struct shader shader;
	byte reserved28[0x60];
	struct tag_reference base_map;
};

struct lights_game_globals
{
	boolean render_lights;
	byte reserved01[3];
};

struct point_light_definition
{
	long flags;
	real radius;
	real radius_modifier_lower_bound;
	real radius_modifier_upper_bound;
	real falloff_angle;
	real cutoff_angle;
	real lens_flare_radius;
	real runtime_cosine_falloff_angle;
	real runtime_cosine_cutoff_angle;
	real specular_radius_multiplier;
	real runtime_sine_cutoff_angle;
	byte reserved2C[0x8];
	unsigned long color_interpolation_flags;
	real_argb_color color_lower_bound;
	real_argb_color color_upper_bound;
	byte reserved58[0x54];
	struct tag_reference lens_flare;
	byte reservedBC[0x38];
	real transition_duration;
	word reservedF8;
	short falloff_function;
	byte reservedFC[0x8];
};

struct light_datum
{
	struct datum_header header;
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
	long parent_light_index;
	short attachment_marker_index;
	short function_index;
	union
	{
		short color_function_index;
		struct
		{
			real_point3d relative_position;
			real_vector3d relative_forward;
		} node;
	};
	real intensity_scale;
};

struct rasterizer_lens_flare_submit_parameters
{
	struct lens_flare_definition *definition;
	real_point3d position;
	unsigned long compressed_direction;
	unsigned long compressed_up;
	unsigned long compressed_light_color;
	short light_identifier;
	short light_index;
	short lens_flare_index;
	byte compressed_window_index;
	byte compressed_light_scale;
	long internal_occlusion_pixels;
};

struct lights_globals
{
	boolean marker_initialized;
	byte pad1[3];
	long marker;
	short scene_point_light_count;
	short padA;
	long scene_point_lights[128];
	struct rasterizer_lens_flare_submit_parameters queued_lens_flares[8];
	short queued_lens_flare_count;
	short pad34E;
};

typedef char verify_lights_game_globals_size[
	sizeof(struct lights_game_globals) == 0x4 ? 1 : -1];
typedef char verify_light_datum_flags_offset[
	offsetof(struct light_datum, flags) == 0x2 ? 1 : -1];
typedef char verify_light_datum_cluster_reference_offset[
	offsetof(struct light_datum, cluster_reference) == 0x10 ? 1 : -1];
typedef char verify_light_definition_lens_flare_offset[
	offsetof(struct point_light_definition, lens_flare) == 0xAC ? 1 : -1];
typedef char verify_light_definition_color_offset[
	offsetof(struct point_light_definition, color_interpolation_flags) == 0x34 ? 1 : -1];
typedef char verify_light_definition_transition_duration_offset[
	offsetof(struct point_light_definition, transition_duration) == 0xF4 ? 1 : -1];
typedef char verify_light_definition_falloff_function_offset[
	offsetof(struct point_light_definition, falloff_function) == 0xFA ? 1 : -1];
typedef char verify_light_datum_size[
	sizeof(struct light_datum) == 0x7C ? 1 : -1];
typedef char verify_rasterizer_light_submit_parameters_size[
	sizeof(struct rasterizer_light_submit_parameters) == 0x38 ? 1 : -1];
typedef char verify_lights_globals_size[
	sizeof(struct lights_globals) == 0x350 ? 1 : -1];

/* ---------- prototypes */

static boolean should_render_lights(
	void);
static void light_marker_begin(
	void);
static void light_marker_end(
	void);
static boolean light_unmarked(
	long light_index);
#ifdef LIGHT_LISTS_DIRECT_BUILT
static short light_find_direct(
	void);
#endif
static boolean light_mark(
	long light_index);
static long cluster_get_first_light(
	long *reference_index,
	short cluster_index);
static long cluster_get_next_light(
	long *reference_index);
static void find_point_lights_for_object_in_cluster(
	long object_index,
	short cluster_index,
	real_point3d const *center,
	real radius,
	long *light_indices,
	real *light_intensities,
	real *light_attenuations,
	short *light_count,
	short maximum_light_count);
static void shade_vector3d(
	real_vector3d const *vertex0,
	real_vector3d const *vertex1,
	real_vector3d const *vertex2,
	real b,
	real c,
	real_vector3d *result);
static void brighten_real_rgb_color(
	real_rgb_color *color,
	real fraction);
static void build_distant_lights(
	long flags,
	real_vector3d const *surface_normal,
	real_rgb_color const *diffuse_color,
	real_vector3d const *radiosity_normal,
	real radiosity_accuracy,
	real_rgb_color const *lightmap_color,
	struct render_lighting *lighting);
static short light_build_cluster_array(
	long light_index,
	short maximum_count,
	short *cluster_indices);
static void light_compute_bounding_sphere(
	long light_index,
	boolean maximum,
	boolean specular,
	boolean lens_flare_only,
	real_point3d *position,
	real *radius);
static void render_debug_light(
	long light_index);
static void light_get_bounding_sphere(
	long light_index,
	real_point3d *position,
	real *radius);

/* ---------- globals */

struct render_lighting const default_object_lighting =
{
	{ 0.2f, 0.2f, 0.2f },
	2,
	0,
	{
		{ { 1.0f, 1.0f, 1.0f }, { -0.577f, -0.577f, -0.577f } },
		{ { 0.4f, 0.4f, 0.5f }, { 0.0f, 0.0f, 1.0f } },
	},
	0,
	0,
	{ 0, 0 },
	{ 0.5f, 1.0f, 1.0f, 1.0f },
	{ 0.0f, 0.0f, -1.0f },
	{ 0.0f, 0.0f, 0.0f },
};

static real_vector3d const lightmap_sample_raycast_down = { 0.0f, 0.0f, -10.0f };
static real_vector3d const lightmap_sample_raycast_sideways[NUMBER_OF_LIGHTMAP_SAMPLE_SIDEWAYS_RAYCASTS] =
{
	{ -10.0f, 0.0f, 0.0f },
	{ 10.0f, 0.0f, 0.0f },
	{ 0.0f, -10.0f, 0.0f },
	{ 0.0f, 10.0f, 0.0f },
};

static struct profile_section lights_section = { "render_lights", NONE, TRUE };

real object_light_ambient_base = 0.03f;
real object_light_ambient_scale = 0.4f;
real object_light_secondary_scale = 1.0f;
boolean object_light_interpolate = TRUE;

boolean debug_lights;
boolean debug_object_lights;
struct data_array *light_data;
struct cluster_partition light_cluster_partition;
#ifdef DC_RESTING_SKIP_BUILT
/* port: (phase N39) the generation of a light's connection, below: by the
light's absolute index, and the epoch of all */
static unsigned short light_generations[MAXIMUM_LIGHTS_PER_MAP];
static unsigned long light_epoch;
#define LIGHT_GENERATION_BUMP(light_index) (light_generations[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index)]++)
#endif
#ifdef DC_DARK_LIGHTS_BUILT
/* port: (phase N39, find 1) below */
static boolean light_is_dark(long light_index);
#ifdef HALO_DC_RESTING_CHECK
static byte light_dark_flags[MAXIMUM_LIGHTS_PER_MAP];
static unsigned long light_dark_counts[3];
#endif
#endif

/* port: the clusters' lights kept for lighting objects (lights_port_cluster):
as many as the light partition's lists can hold */
enum
{
#if defined(HALO_DREAMCAST) && !defined(HALO_DC_DISC_CAMPAIGN) && !defined(HALO_DC_NETWORK)
	/* the multiplayer disc's 256 (build.py --highwater, 2026-10-30: at most 22
	in a frame, CTF at 4 views and the six heaviest maps; 11x); a frame that
	needs more walks the rest of its clusters' lights without keeping them */
	LIGHTS_PORT_MAXIMUM_ENTRIES = 256,
#else
	LIGHTS_PORT_MAXIMUM_ENTRIES = HALO_PORT_MAXIMUM_CLUSTER_REFERENCES,
#endif
};
struct lights_port_entry
{
	long light_index;
	real_point3d position;
	real radius;
};
static struct
{
	/* each light's radius or rasterizer light written (lights_preprocess_scene) */
	unsigned long radius_writes;
	/* what the entries were kept for; each cluster's, and where they are */
	unsigned long generation;
	short entry_count;
	unsigned long cluster_generations[MAXIMUM_CLUSTERS_PER_STRUCTURE];
	short cluster_first_entries[MAXIMUM_CLUSTERS_PER_STRUCTURE];
	short cluster_entry_counts[MAXIMUM_CLUSTERS_PER_STRUCTURE];
	struct lights_port_entry entries[LIGHTS_PORT_MAXIMUM_ENTRIES];
} lights_port;
struct lights_game_globals *lights_game_globals = NULL;
short debug_rasterizer_light_count;
struct lights_globals lights_globals;

/* ---------- public code */

void *texture_cache_bitmap_load(
	struct bitmap_data *bitmap)
{
	void *hardware_format;

	profile_texture_start();
	hardware_format = _texture_cache_bitmap_get_hardware_format(
		bitmap,
		TRUE,
		TRUE);
	profile_texture_end();

	return hardware_format;
}

static real shade_scalar(
	real scalar0,
	real scalar1,
	real scalar2,
	real b,
	real c)
{
	return (scalar1 - scalar0) * b + (scalar2 - scalar0) * c + scalar0;
}

static void shade_vector2d(
	real_point2d const *vertex0,
	real_point2d const *vertex1,
	real_point2d const *vertex2,
	real b,
	real c,
	real_point2d *result)
{
	result->x = shade_scalar(vertex0->x, vertex1->x, vertex2->x, b, c);
	result->y = shade_scalar(vertex0->y, vertex1->y, vertex2->y, b, c);

	return;
}

static void shade_vector3d(
	real_vector3d const *vertex0,
	real_vector3d const *vertex1,
	real_vector3d const *vertex2,
	real b,
	real c,
	real_vector3d *result)
{
	result->i = shade_scalar(vertex0->i, vertex1->i, vertex2->i, b, c);
	result->j = shade_scalar(vertex0->j, vertex1->j, vertex2->j, b, c);
	result->k = shade_scalar(vertex0->k, vertex1->k, vertex2->k, b, c);

	return;
}

void sample_lightmap(
	struct structure_material *material,
	struct bitmap_data *bitmap,
	struct structure_surface const *surface,
	real s,
	real t,
	real_rgb_color *color)
{
	real_point2d texcoords[3];
	real_point2d texcoord;

	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		143,
		material->lightmap_vertices.type==_rasterizer_vertex_type_environment_lightmap_uncompressed || material->lightmap_vertices.type==_rasterizer_vertex_type_environment_lightmap_compressed);
	environment_lightmap_vertex_compressed_get_texcoord(
		structure_material_get_lightmap_vertex(material, surface->vertex_indices[0]),
		&texcoords[0]);
	environment_lightmap_vertex_compressed_get_texcoord(
		structure_material_get_lightmap_vertex(material, surface->vertex_indices[1]),
		&texcoords[1]);
	environment_lightmap_vertex_compressed_get_texcoord(
		structure_material_get_lightmap_vertex(material, surface->vertex_indices[2]),
		&texcoords[2]);
	shade_vector2d(
		&texcoords[0],
		&texcoords[1],
		&texcoords[2],
		s,
		t,
		&texcoord);
	pixel32_to_real_rgb_color(
		bitmap_2d_get_pixel(bitmap, &texcoord, 1.0f),
		color);

	return;
}

void sample_diffuse_texture(
	struct structure_material *material,
	struct bitmap_data *bitmap,
	struct structure_surface const *surface,
	real s,
	real t,
	real_rgb_color *color)
{
	real_point2d texcoords[3];
	real_point2d texcoord;

	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		167,
		material->vertices.type==_rasterizer_vertex_type_environment_uncompressed || material->vertices.type==_rasterizer_vertex_type_environment_compressed);
	environment_vertex_compressed_get_texcoord(
		structure_material_get_vertex(material, surface->vertex_indices[0]),
		&texcoords[0]);
	environment_vertex_compressed_get_texcoord(
		structure_material_get_vertex(material, surface->vertex_indices[1]),
		&texcoords[1]);
	environment_vertex_compressed_get_texcoord(
		structure_material_get_vertex(material, surface->vertex_indices[2]),
		&texcoords[2]);
	shade_vector2d(
		&texcoords[0],
		&texcoords[1],
		&texcoords[2],
		s,
		t,
		&texcoord);
	pixel32_to_real_rgb_color(
		bitmap_2d_get_pixel(bitmap, &texcoord, 0.3f),
		color);

	return;
}

static boolean should_render_lights(
	void)
{
	if (lights_game_globals->render_lights && game_engine_allow_dynamic_lighting())
	{
		return TRUE;
	}

	return FALSE;
}

void lights_initialize(
	void)
{
	light_data = game_state_data_new(
		"lights",
		MAXIMUM_LIGHTS_PER_MAP,
		sizeof(struct light_datum));
	lights_game_globals = game_state_malloc(
		"lights globals",
		NULL,
		sizeof(struct lights_game_globals));
	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		0xC2,
		light_data);
	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		0xC3,
		lights_game_globals);
	lights_game_globals->render_lights = TRUE;
	if (light_data)
	{
		cluster_partition_new(&light_cluster_partition, "light");
	}
	else
	{
		error(_error_silent, "couldn't allocate memory for object lights.");
	}

	return;
}

void lights_dispose(
	void)
{
	cluster_partition_delete(&light_cluster_partition);

	return;
}

/* port: glows the port lights itself (port/linux/game/shield_glow.c): an
unattached light (light_new_unattached) on an object's node, kept alive and
colored and sized each frame by its maker, gone a moment after its maker
stops. Drawn with a light definition the map has (one without a lens flare
or a flashlight's flags, a plasma one where there is one), so no new tags;
NONE if it has none */
static long light_port_glow_definition = NONE - 1;

long light_port_glow_definition_get(
	void)
{
	if (light_port_glow_definition == NONE - 1)
	{
		struct tag_iterator iterator;
		long tag_index;
		long found = NONE;

		tag_iterator_new(&iterator, LIGHT_DEFINITION_TAG);
		for (tag_index = tag_iterator_next(&iterator); tag_index != NONE; tag_index = tag_iterator_next(&iterator))
		{
			struct point_light_definition *definition = light_definition_get(tag_index);

			if (!definition || definition->lens_flare.index != NONE ||
				TEST_FLAG(definition->flags, _light_definition_is_first_person_flashlight_bit))
			{
				continue;
			}
			found = tag_index;
			if (strstr(tag_get_name(tag_index), "plasma"))
				break;
		}
		light_port_glow_definition = found;
	}
	return light_port_glow_definition;
}

/* port: a glow's light (one made with that definition, on that object) its
color and radius for now; FALSE if it is gone */
boolean light_port_glow_set(
	long light_index,
	long object_index,
	real_rgb_color const *color,
	real radius)
{
	struct light_datum *light;

	if (light_index == NONE || !light_data->valid)
		return FALSE;
	light = (struct light_datum *)datum_try_and_get(light_data, light_index);
	if (!light || light->definition_index != light_port_glow_definition || light->object_index != object_index)
		return FALSE;
	SET_FLAG(light->flags, _point_light_port_glow_bit, TRUE);
	light->parent_light_index = game_time_get(); /* (alive another moment) */
	light->color.red = PIN(color->red, 0.0f, 1.0f);
	light->color.green = PIN(color->green, 0.0f, 1.0f);
	light->color.blue = PIN(color->blue, 0.0f, 1.0f);
	light->intensity_scale = radius;
	return TRUE;
}

#ifdef DC_HELD_WEAPON_FLARES_BUILT
/* (M's held weapons: the weapons a unit holds that have flare-only attachments, kept as they are taken and dropped
(light_held_weapon_flares_update); each entry owns HELD_FLARE_SLOTS of the BSP flare marker slots from the top, for its
flares' occlusion and fade in each view) */
#define HELD_FLARE_WEAPONS 16
#define HELD_FLARE_SLOTS 4
static long held_flare_weapons[HELD_FLARE_WEAPONS];

static long held_flare_slot_base(
	short entry)
{
	return rasterizer_lens_flare_marker_slot_count() - (long)(entry + 1) * HELD_FLARE_SLOTS;
}

static void held_flare_weapons_clear(
	void)
{
	short entry;

	for (entry = 0; entry < HELD_FLARE_WEAPONS; entry++)
		held_flare_weapons[entry] = NONE;
}
#endif

void lights_initialize_for_new_map(
	void)
{
	light_port_glow_definition = NONE - 1; /* port: (looked for again) */
#ifdef DC_HELD_WEAPON_FLARES_BUILT
	held_flare_weapons_clear();
#endif
#ifdef FLARE_LIGHTS_OFF_BUILT
	flare_lights_applied = FALSE; /* port: (phase LDB's LD2) the map's objects made their lights for today's views */
#endif
#ifdef DC_RESTING_SKIP_BUILT
	light_epoch++; /* port: (phase N39) every light's connection forgotten */
#endif
#if defined(DC_DARK_LIGHTS_BUILT) && defined(HALO_DC_RESTING_CHECK)
	memset(light_dark_flags, 0, sizeof(light_dark_flags));
#endif
#ifdef LIGHTS_KEPT_BUILT
	light_keys_clear(); /* port: (phase N23) no light's key kept */
#endif
	data_make_valid(light_data);
	lights_game_globals->render_lights = TRUE;
	cluster_partition_make_valid(&light_cluster_partition);

	return;
}

void lights_dispose_from_old_map(
	void)
{
	data_make_invalid(light_data);
	cluster_partition_make_invalid(&light_cluster_partition);

	return;
}

/* port: the lights array out of order in a map (game_state.c's
game_state_check_data_arrays reports how): Sentry's NATIVE-7 found it made
for no map, every light lost, and the next light made or looked up crashed.
Lights are only seen, so they all go: the array is made again, valid and
empty, its clusters' references with it, and the objects let go of the
lights they had (their attachments, light_delete and
object_get_self_illumination take none for lost). Lights made from then on
are as ever. Whether it did. */
boolean lights_port_recover(
	void)
{
	struct data_array *data = light_data;
	struct object_iterator iterator;
	struct object_datum *object;

	if (data->signature == 'd@t@' && data->data == (void *)(data + 1) && data->valid && data->next_identifier &&
		data->maximum_count == MAXIMUM_LIGHTS_PER_MAP && data->size == sizeof(struct light_datum) &&
		data->count >= 0 && data->count <= data->maximum_count &&
		data->actual_count >= 0 && data->actual_count <= data->count &&
		data->first_free_absolute_index >= 0 && data->first_free_absolute_index <= data->maximum_count)
	{
		return FALSE;
	}
	/* (how, and since when) */
	game_state_check_data_arrays();
	data_initialize(data, "lights", MAXIMUM_LIGHTS_PER_MAP, sizeof(struct light_datum));
	lights_initialize_for_new_map();
	object_iterator_new(&iterator, _object_mask_all, 0);
	while ((object = object_iterator_next(&iterator)) != NULL)
	{
		struct object_definition *definition = object_definition_get(object->definition_index);
		short attachment_count = (short)MIN(definition->object.attachments.count, MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT);
		short attachment_index;

		for (attachment_index = 0; attachment_index < attachment_count; attachment_index++)
		{
			if (object->object.attachment_types[attachment_index] == _object_attachment_type_light)
				object->object.attachment_indices[attachment_index] = NONE;
		}
	}
	platform_log("lights: the lights were out of order and all of them were let go");

	return TRUE;
}

boolean lights_enable(
	boolean enable)
{
	lights_game_globals->render_lights = enable;

	return enable;
}

#ifdef DC_FIXTURES_CENSUS_BUILT
/* port: (phase LDB's census, device_light_fixtures.c) whether a light definition is dynamic */
boolean light_definition_port_dynamic(
	long definition_index)
{
	return TEST_FLAG(light_definition_get(definition_index)->flags, _light_definition_dynamic_bit);
}

/* (--inert-fixtures-check: what a light's readers read of it, its place and colour) */
void light_port_reader_state(
	long light_index,
	real *state)
{
	struct light_datum *light = datum_try_and_get(light_data, light_index);

	csmemset(state, 0, 13 * sizeof(real));
	if (!light)
		return;
	csmemcpy(&state[0], &light->position, sizeof(light->position));
	csmemcpy(&state[3], &light->forward, sizeof(light->forward));
	csmemcpy(&state[6], &light->up, sizeof(light->up));
	csmemcpy(&state[9], &light->color, sizeof(light->color));
	state[12] = light->radius;
}
#endif

#if defined(FLARE_LIGHTS_OFF_BUILT) || defined(DC_HELD_WEAPON_FLARES_BUILT)
/* port: (phase LDB's LD2, above) a light made only for its lens flare: an object's light whose definition is not
dynamic (light_new_unattached's are all dynamic, a glow's too) */
boolean light_flare_only(
	long light_index)
{
	struct light_datum *light = datum_try_and_get(light_data, light_index);

	return light && !TEST_FLAG(light->flags, _point_light_dynamic_bit) && light->parent_light_index == NONE &&
		!TEST_FLAG(light->flags, _point_light_port_glow_bit);
}

/* (a definition light_new makes only for its lens flare) */
boolean light_definition_flare_only(
	long definition_index)
{
	struct point_light_definition *definition = light_definition_get(definition_index);

	return !TEST_FLAG(definition->flags, _light_definition_dynamic_bit) && definition->lens_flare.index != NONE;
}
#endif

#ifdef DC_HELD_WEAPON_FLARES_BUILT
/* (a weapon a unit holds) */
static boolean object_held_weapon(
	struct object_datum const *object)
{
	return object && object->object.type == _object_type_weapon && object->object.parent_object_index != NONE;
}

/* (a light of a weapon a unit holds, made only for its flare: the held weapons' flares, above) */
static boolean light_held_weapon_flare(
	struct light_datum const *light,
	struct object_datum const *object)
{
	return object_held_weapon(object) && !TEST_FLAG(light->flags, _point_light_dynamic_bit) &&
		light->parent_light_index == NONE;
}
#endif

#if defined(FLARE_LIGHTS_OFF_BUILT) && !defined(HALO_DC_FLARE_LIGHTS_OFF_CHECK)
/* (an object's flare-only lights let go (off), or made again where light_new would make them now (on), as
attachments_new made them: the same marker, function and change colour; an invisible object's left out of the map, as
object_set_visibility leaves them) */
static unsigned long object_flare_lights_set(
	long object_index,
	struct object_datum *object,
	boolean off)
{
	struct object_definition *definition = object_definition_get(object->definition_index);
	short attachment_count = (short)MIN(definition->object.attachments.count, MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT);
	short attachment_index;
	unsigned long changed = 0;

	for (attachment_index = 0; attachment_index < attachment_count; attachment_index++)
	{
		struct object_attachment_definition *attachment;
		long light_index;

		if (object->object.attachment_types[attachment_index] != _object_attachment_type_light)
			continue;
		light_index = object->object.attachment_indices[attachment_index];
		if (off)
		{
			if (light_index != NONE && light_flare_only(light_index))
			{
				light_delete(light_index);
				object->object.attachment_indices[attachment_index] = NONE;
				changed++;
			}
			continue;
		}
		attachment = TAG_BLOCK_GET_ELEMENT(&definition->object.attachments, attachment_index,
			struct object_attachment_definition);
		if (light_index != NONE || attachment->type.index == NONE ||
			attachment->type.group_tag != LIGHT_DEFINITION_TAG ||
			!light_definition_flare_only(attachment->type.index))
			continue;
		light_index = light_new(attachment->type.index, object_index, attachment_index,
			attachment->primary_scale_function_reference - 1, attachment->change_color_reference - 1);
		if (light_index == NONE)
			continue;
		object->object.attachment_indices[attachment_index] = light_index;
		SET_FLAG(object->object.flags, _object_has_attached_lights_bit, TRUE);
		if (TEST_FLAG(object->object.flags, _object_invisible_bit) && definition->object.model.index != NONE)
			light_disconnect_from_map(light_index);
		changed++;
	}

	return changed;
}

/* (every object's flare-only lights let go (off) or made again (on); off keeps a held weapon's where its flares are
drawn (the held weapons' flares, above)) */
static void objects_flare_lights_set(
	boolean off)
{
	struct object_iterator iterator;
	struct object_datum *object;
	unsigned long changed = 0;

	object_iterator_new(&iterator, _object_mask_all, 0);
	while ((object = object_iterator_next(&iterator)) != NULL)
	{
#ifdef DC_HELD_WEAPON_FLARES_BUILT
		if (off && HELD_WEAPON_LIGHTS && object_held_weapon(object))
			continue;
#endif
		changed += object_flare_lights_set(iterator.index, object, off);
	}
#ifndef HALO_DC_AB
	/* (not in an A/B program, whose windows flip it every few frames: a print over dcload stalls the frame) */
	printf("halo: flare-lights-off: %s, %lu lights %s\n", off ? "on" : "off", changed, off ? "let go" : "made again");
#endif
}
#endif

/* port: (the held weapons' flares, above) a weapon taken by a unit or dropped: its flare-only lights made or let go
where the views' flares are not drawn (objects.c's object_attach_to_node and object_detach) */
#ifdef DC_HELD_WEAPON_FLARES_BUILT
/* (a weapon definition with a flare-only light attached) */
static boolean weapon_definition_flare_lights(
	long definition_index)
{
	struct object_definition *definition = object_definition_get(definition_index);
	short attachment_index;

	for (attachment_index = 0; attachment_index < definition->object.attachments.count; attachment_index++)
	{
		struct object_attachment_definition *attachment = TAG_BLOCK_GET_ELEMENT(&definition->object.attachments,
			attachment_index, struct object_attachment_definition);

		if (attachment->type.index != NONE && attachment->type.group_tag == LIGHT_DEFINITION_TAG &&
			light_definition_flare_only(attachment->type.index))
		{
			return TRUE;
		}
	}
	return FALSE;
}

/* (M's list: a weapon taken in, a dropped one let go; a free entry's slots cleared for its new owner) */
static void held_flare_weapons_update(
	long object_index,
	struct object_datum const *object)
{
	boolean held = object->object.parent_object_index != NONE;
	short entry, free_entry = NONE;

	for (entry = 0; entry < HELD_FLARE_WEAPONS; entry++)
	{
		if (held_flare_weapons[entry] == object_index)
		{
			if (!held)
				held_flare_weapons[entry] = NONE;
			return;
		}
		if (free_entry == NONE && (held_flare_weapons[entry] == NONE ||
			!object_held_weapon(object_try_and_get(held_flare_weapons[entry]))))
		{
			free_entry = entry;
		}
	}
	if (!held || free_entry == NONE || !weapon_definition_flare_lights(object->definition_index))
		return;
	held_flare_weapons[free_entry] = object_index;
	rasterizer_lens_flare_marker_slots_clear(held_flare_slot_base(free_entry), HELD_FLARE_SLOTS);
}
#endif

void light_held_weapon_flares_update(
	long object_index)
{
#ifdef DC_HELD_WEAPON_FLARES_BUILT
	struct object_datum *object = object_try_and_get(object_index);

	if (!object || object->object.type != _object_type_weapon)
		return;
	held_flare_weapons_update(object_index, object);
#if defined(FLARE_LIGHTS_OFF_BUILT) && !defined(HALO_DC_FLARE_LIGHTS_OFF_CHECK)
	if (FLARE_LIGHTS_OFF && HELD_WEAPON_LIGHTS)
		object_flare_lights_set(object_index, object, object->object.parent_object_index == NONE);
#endif
#else
	(void)object_index;
#endif
}

long light_new(
	long definition_index,
	long object_index,
	short object_attachment_index,
	short object_function_index,
	short object_change_color_index)
{
	struct point_light_definition *definition = light_definition_get(definition_index);
	long light_index = NONE;

#if defined(FLARE_LIGHTS_OFF_BUILT) && !defined(HALO_DC_FLARE_LIGHTS_OFF_CHECK)
	/* port: (phase LDB's LD2, above) a light only for its flare, where no flare is drawn: not made */
	if (!TEST_FLAG(definition->flags, _light_definition_dynamic_bit) && FLARE_LIGHTS_OFF)
	{
#ifdef DC_HELD_WEAPON_FLARES_BUILT
		/* (but a held weapon's, where its flares are drawn: the held weapons' flares, above) */
		if (!HELD_WEAPON_LIGHTS || !object_held_weapon(object_try_and_get(object_index)))
#endif
		return NONE;
	}
#endif
	if (TEST_FLAG(definition->flags, _light_definition_dynamic_bit)
		|| definition->lens_flare.index != NONE)
	{
		light_index = datum_new(light_data);
		/* port: no light if the new one can't be had (data.c's data_usable) */
		if (light_index != NONE && !datum_try_and_get(light_data, light_index))
			light_index = NONE;
		if (light_index != NONE)
		{
			struct light_datum *light = light_get(light_index);

			light->definition_index = definition_index;
			light->object_index = object_index;
			light->attachment_marker_index = object_attachment_index;
			/* port: a function and a change color the object holds, or none
			(an attachment's references in a map; retail's are none to d for
			the function, none to b for the color) */
			light->function_index = object_function_index;
			light->color_function_index = object_change_color_index;
			if ((object_function_index!=NONE && !VALID_INDEX(object_function_index, NUMBER_OF_OUTGOING_OBJECT_FUNCTIONS)) ||
				(object_change_color_index!=NONE && !VALID_INDEX(object_change_color_index, NUMBER_OF_OBJECT_CHANGE_COLORS)))
			{
				static boolean reference_reported = FALSE;

				if (!reference_reported)
				{
					reference_reported = TRUE;
					error(
						_error_silent,
						"### ERROR light %s is attached with function #%d and change color #%d; the bad one is none",
						tag_get_name(definition_index),
						object_function_index,
						object_change_color_index);
				}
				if (!VALID_INDEX(object_function_index, NUMBER_OF_OUTGOING_OBJECT_FUNCTIONS))
				{
					light->function_index = NONE;
				}
				if (!VALID_INDEX(object_change_color_index, NUMBER_OF_OBJECT_CHANGE_COLORS))
				{
					light->color_function_index = NONE;
				}
			}
			light->flags = 0;
			SET_FLAG(light->flags, _point_light_dynamic_bit,
				TEST_FLAG(definition->flags, _light_definition_dynamic_bit));
			SET_FLAG(light->flags, _point_light_connects_to_map_bit,
				TEST_FLAG(light->flags, _point_light_dynamic_bit)
				|| definition->lens_flare.index != NONE);
			light->cluster_reference = NONE;
			light->parent_light_index = NONE;
			light_reconnect_to_map(light_index);
			light->marker = lights_globals.marker - 1;
		}
	}

	return light_index;
}

long light_new_unattached(
	long definition_index,
	long object_index,
	short object_node_index,
	real_point3d const *position,
	real_vector3d const *direction,
	real scale)
{
	long light_index = datum_new(light_data);

	if (light_index != NONE)
	{
		struct light_datum *light = light_get(light_index);
		struct point_light_definition *definition = light_definition_get(definition_index);

		light->flags = 0;
		light->parent_light_index = game_time_get();
		light->definition_index = definition_index;
		light->object_index = object_index;
		light->intensity_scale = scale;
		light->cluster_reference = NONE;
		SET_FLAG(light->flags, _point_light_dynamic_bit, TRUE);
		SET_FLAG(light->flags, _point_light_connects_to_map_bit, TRUE);
		if (object_index == NONE)
		{
			light->position = *position;
			light->forward = *direction;
		}
		else
		{
			light->attachment_marker_index = object_node_index;
			light->node.relative_position = *position;
			light->node.relative_forward = *direction;
		}
		light_reconnect_to_map(light_index);
		light->marker = lights_globals.marker - 1;
	}

	return light_index;
}

#ifdef LIGHTS_ONCE_BUILT
struct light_once
{
	long handle;
	long color_frame, sphere_frame;
	real_rgb_color color;
	real intensity;
	real_point3d position;
	real radius;
};
/* (direct-mapped by the light's slot: a light is found by its handle, and the entry of another light that
shares the slot is emptied, as a different light's would be; 256 entries, 11 KB of the image's room, not
MAXIMUM_LIGHTS_PER_MAP's 39 KB: a map's lights lit at once are far fewer than that) */
#define LIGHT_ONCE_ENTRIES 256
static struct light_once light_once[LIGHT_ONCE_ENTRIES];

/* (the entry for LIGHT_INDEX, emptied if it was the entry of another light) */
static struct light_once *light_once_get(
	long light_index)
{
	struct light_once *entry = &light_once[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index) & (LIGHT_ONCE_ENTRIES - 1)];

	if (entry->handle != light_index)
	{
		entry->handle = light_index;
		entry->color_frame = 0;
		entry->sphere_frame = 0;
	}
	return entry;
}
#endif

#ifdef DC_HELD_WEAPON_FLARES_BUILT
/* (a held weapon's flare-only attachments drawn as their flares, as the light loop draws a held weapon's light's (its
function, change colour, camouflage), with no light made: no cluster connection a tick, no other view's or object's walk
of it. first_person: the view's own first-person weapon, from its first-person markers, the flares taking the queued
flares' occlusion slots from the top (no queued flare is submitted where they are drawn); else a weapon seen in the third
person, from its own markers, in the BSP marker slots from slot (M's)) */
static void held_weapon_flares_submit(
	long weapon_index,
	struct object_datum *weapon,
	boolean first_person,
	long slot,
	long slot_end)
{
	struct object_definition *definition = object_definition_get(weapon->definition_index);
	short attachment_count, attachment_index;
	real camouflage_scale = 1.0f;
	real camera_distance_squared = 0.0f;

	{
		long unit_index = object_get_ultimate_parent(weapon_index);
		struct object_datum const *unit = object_peek(unit_index);

		if (TEST_FLAG(_object_mask_unit, unit->object.type) && unit_get(unit_index)->unit.active_camouflage > 0.0f)
			camouflage_scale = 1.0f - unit_get(unit_index)->unit.active_camouflage;
	}
	if (!first_person)
		camera_distance_squared = distance_squared3d(&render.camera.position, &weapon->object.bounding_sphere_center);
	attachment_count = (short)MIN(definition->object.attachments.count, MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT);
	for (attachment_index = 0; attachment_index < attachment_count; attachment_index++)
	{
		struct object_attachment_definition *attachment = TAG_BLOCK_GET_ELEMENT(&definition->object.attachments,
			attachment_index, struct object_attachment_definition);
		struct point_light_definition *light_definition;
		struct rasterizer_lens_flare_submit_parameters lens_flare_parameters;
		struct object_marker markers[MAXIMUM_LENS_FLARES_PER_LIGHT];
		short function_index = attachment->primary_scale_function_reference - 1;
		short color_index = attachment->change_color_reference - 1;
		real_rgb_color color;
		real intensity, lens_flare_scale = 1.0f;
		short marker_count, marker_index;

		if (attachment->type.index == NONE || attachment->type.group_tag != LIGHT_DEFINITION_TAG ||
			!light_definition_flare_only(attachment->type.index))
			continue;
		light_definition = light_definition_get(attachment->type.index);
		lens_flare_parameters.definition = lens_flare_definition_get(light_definition->lens_flare.index);
		/* (a third-person weapon past its flare's fade distance, with its weapon's radius: its markers not looked up;
		rasterizer_lens_flare_submit would drop the flare) */
		if (!first_person)
		{
			real fade = rasterizer_lens_flare_far_fade_distance(lens_flare_parameters.definition);
			real reach = fade + weapon->object.bounding_sphere_radius;

			if (fade > 0.0f && camera_distance_squared > reach * reach)
				continue;
		}
		if (function_index != NONE && !VALID_INDEX(function_index, NUMBER_OF_OUTGOING_OBJECT_FUNCTIONS))
			function_index = NONE;
		if (color_index != NONE && !VALID_INDEX(color_index, NUMBER_OF_OBJECT_CHANGE_COLORS))
			color_index = NONE;
		object_get_function_value(weapon_index, function_index, &intensity);
		rgb_colors_interpolate_and_scale(&color, light_definition->color_interpolation_flags,
			&light_definition->color_lower_bound, &light_definition->color_upper_bound,
			color_index == NONE ? global_real_rgb_white : &weapon->object.outgoing_change_colors[color_index], intensity);
		if (camouflage_scale < 1.0f &&
			!TEST_FLAG(light_definition->flags, _light_definition_dont_fade_active_camouflage_bit))
		{
			lens_flare_scale = camouflage_scale;
			color.red *= lens_flare_scale;
			color.green *= lens_flare_scale;
			color.blue *= lens_flare_scale;
		}
		if (color.red == 0.0f && color.green == 0.0f && color.blue == 0.0f)
			continue;
		marker_count = first_person ?
			first_person_weapon_get_marker_by_name_render(weapon_index,
				object_get_attachment_marker_name(weapon_index, attachment_index), markers, MAXIMUM_LENS_FLARES_PER_LIGHT) :
			object_get_marker_by_name(weapon_index,
				object_get_attachment_marker_name(weapon_index, attachment_index), markers, MAXIMUM_LENS_FLARES_PER_LIGHT);
		lens_flare_parameters.compressed_light_color = real_a_rgb_color_to_pixel32(lens_flare_scale, &color);
		lens_flare_parameters.compressed_light_scale = compress_real_to_int8(intensity);
		lens_flare_parameters.compressed_window_index = (byte)render.window_index |
			(first_person ? LENS_FLARE_FIRST_PERSON_MARKER_FLAG : 0);
		/* (first person: a queued flare's slot (light NONE); third person: a BSP marker's (light 0, the slot its index)) */
		lens_flare_parameters.light_index = first_person ? NONE : 0;
		lens_flare_parameters.light_identifier = NONE;
		for (marker_index = 0; marker_index < marker_count; marker_index++)
		{
			if (first_person ? slot < slot_end : slot >= slot_end)
				return;
			lens_flare_parameters.position = markers[marker_index].matrix.position;
			lens_flare_parameters.compressed_direction =
				compress_real_vector3d_to_int32_clamp(&markers[marker_index].matrix.forward);
			lens_flare_parameters.compressed_up = compress_real_vector3d_to_int32_clamp(&markers[marker_index].matrix.up);
			lens_flare_parameters.lens_flare_index = (short)(first_person ? slot-- : slot++);
			rasterizer_lens_flare_submit(&lens_flare_parameters);
		}
	}
}

/* (C, --held-weapon-flares-fp, and M's own view: this view's own first-person weapon's) */
static void held_weapon_flares_first_person(
	void)
{
	long weapon_index = first_person_weapon_render_weapon_index();
	struct object_datum *weapon = weapon_index != NONE ? object_try_and_get(weapon_index) : NULL;

	if (!weapon || weapon->object.type != _object_type_weapon || weapon->object.parent_object_index == NONE)
		return;
	held_weapon_flares_submit(weapon_index, weapon, TRUE, MAXIMUM_QUEUED_LENS_FLARES - 1, 0);
}

/* (M, --held-weapon-flares-markers: every other held weapon with flare-only lights, from its own markers, where this
view's frustum holds it; what E's lights drew in the views that see them) */
static void held_weapon_flares_third_person(
	void)
{
	long own_index = first_person_weapon_render_weapon_index();
	short entry;

	for (entry = 0; entry < HELD_FLARE_WEAPONS; entry++)
	{
		long weapon_index = held_flare_weapons[entry];
		struct object_datum *weapon;

		if (weapon_index == NONE || weapon_index == own_index)
			continue;
		weapon = object_try_and_get(weapon_index);
		if (!object_held_weapon(weapon))
		{
			held_flare_weapons[entry] = NONE;
			continue;
		}
		if (!render_frustum_sphere_visible(&render.frustum, &weapon->object.bounding_sphere_center,
			weapon->object.bounding_sphere_radius))
		{
			continue;
		}
		held_weapon_flares_submit(weapon_index, weapon, FALSE, held_flare_slot_base(entry),
			held_flare_slot_base(entry) + HELD_FLARE_SLOTS);
	}
}
#endif

#ifdef DC_LIGHTS_FRAME_ONCE_BUILT
/* port: (phase PN's LF-1, build.py --lights-frame-once) the frame's lights loop (lights_port_recover, the shield glows, each
light's transition: deleted past its duration, else moved in the map) is the frame's: its answer the same in each view of
a frame (the glows by the nearest of every view's camera, the transitions by the game's time). A later view of the frame
makes only the loop's per-view part: the view index and first-person flag cleared, on the lights the view before it set
(the scene lights' loop sets them on its scene lights alone). --lights-frame-once-check makes the reset, digests the lights and
their cluster lists, makes the whole loop, digests again, and compares */
unsigned long dc_pvr_frames(void);
static struct
{
	unsigned long frame;
	long game_time;
	boolean made;
	short previous_count;
	long previous[MAXIMUM_RENDERED_LIGHTS];
#ifdef HALO_DC_LIGHTS_FRAME_ONCE_CHECK
	unsigned long checked, differ;
#endif
} lights_frame_once;

static void lights_frame_once_reset(
	void)
{
	short index;

	for (index = 0; index < lights_frame_once.previous_count; index++)
	{
		struct light_datum *light = datum_try_and_get(light_data, lights_frame_once.previous[index]);

		if (!light)
			continue;
		SET_FLAG(light->flags, _point_light_attached_to_first_person_weapon_bit, FALSE);
		light->rasterizer_light_index = NONE;
	}
}

#ifdef HALO_DC_LIGHTS_FRAME_ONCE_CHECK
static unsigned long lights_frame_once_digest_bytes(
	unsigned long hash,
	void const *bytes,
	unsigned long count)
{
	unsigned char const *at = (unsigned char const *)bytes;

	while (count--)
		hash = (hash ^ *at++) * 16777619UL;
	return hash;
}

static unsigned long lights_frame_once_digest_array(
	unsigned long hash,
	struct data_array const *data)
{
	if (!data)
		return hash;
	hash = lights_frame_once_digest_bytes(hash, &data->first_free_absolute_index,
		sizeof(data->first_free_absolute_index) + sizeof(data->count) + sizeof(data->actual_count) + sizeof(data->next_identifier));
	return lights_frame_once_digest_bytes(hash, data->data, (unsigned long)data->maximum_count * (unsigned long)data->size);
}

/* (the lights and their cluster lists, as the find reads them) */
static unsigned long lights_frame_once_digest(
	void)
{
	unsigned long hash = 2166136261UL;

	hash = lights_frame_once_digest_array(hash, light_data);
	hash = lights_frame_once_digest_array(hash, light_cluster_partition.data_reference_data);
	hash = lights_frame_once_digest_array(hash, light_cluster_partition.cluster_reference_data);
	if (light_cluster_partition.cluster_first_data_references)
		hash = lights_frame_once_digest_bytes(hash, light_cluster_partition.cluster_first_data_references,
			MAXIMUM_CLUSTERS_PER_STRUCTURE * sizeof(*light_cluster_partition.cluster_first_data_references));
	return hash;
}
#endif
#endif
#ifdef HALO_DC_PROBE_LF
/* PROBE (phase PN's LF, build.py --probe-define HALO_DC_PROBE_LF; never a play build): lights_preprocess_scene a view by
stage (us), told every 300 frames */
unsigned long dc_pvr_frames(void);
static struct
{
	unsigned long long us[8], t;
	unsigned long n[8], frame;
} lf_probe;
static char const *const lf_probe_names[8] = { "the frame's lights loop (recover, glow, parents)", "the find (lists, marks)",
	"rasterizer lights begin, clusters' flares", "the scene lights' set-up and submit", "held flares, queued flares, end",
	"whole", "scene lights", "" };
static void lights_preprocess_scene_timed(void);
#define LF_LAP(k) do { unsigned long long lf_now = dc_bench_now(); lf_probe.us[k] += lf_now - lf_probe.t; lf_probe.n[k]++; \
	lf_probe.t = lf_now; } while (0)
#else
#define LF_LAP(k) ((void)0)
#endif
void lights_preprocess_scene(
	void)
#ifdef HALO_DC_PROBE_LF
{
	unsigned long frame = dc_pvr_frames();
	unsigned long long whole = dc_bench_now();
	int k;

	if (frame / 300 != lf_probe.frame / 300 && lf_probe.frame)
	{
		for (k = 0; k < 7; k++)
			if (lf_probe.n[k])
				printf("lfprobe: frame=%lu %-46s %8.1f us/frame %6.2f/frame %7.1f us each\n", frame, lf_probe_names[k],
					lf_probe.us[k] / 300.0, lf_probe.n[k] / 300.0, (double)lf_probe.us[k] / lf_probe.n[k]);
		memset(lf_probe.us, 0, sizeof(lf_probe.us));
		memset(lf_probe.n, 0, sizeof(lf_probe.n));
	}
	lf_probe.frame = frame;
	lf_probe.t = whole;
	lights_preprocess_scene_timed();
	lf_probe.us[5] += dc_bench_now() - whole;
	lf_probe.n[5]++;
	lf_probe.us[6] += (unsigned long long)lights_globals.scene_point_light_count;
	lf_probe.n[6]++;
}

static void lights_preprocess_scene_timed(
	void)
#endif
{
	long current_time = game_time_get();
	long light_index;
	short rendered_cluster_index;
	short scene_light_index;
	short queued_lens_flare_index;
	boolean flares = !FLARES_PREP_OFF; /* port: (phase N106's FS, above) */
#ifdef DC_HELD_WEAPON_FLARES_BUILT
	/* port: (the held weapons' flares, above) where they are in force, theirs are the only flares made */
	boolean held_flares = HELD_WEAPON_LIGHT_FLARES != 0;

	if (DC_HELD_WEAPON_FLARES)
		flares = FALSE;
#endif

	profile_enter(lights_section);
	debug_rasterizer_light_count = 0;
	{
	DC_PREP_BEGIN(lights_start); /* port: (phase N7's probe) */
#if defined(FLARE_LIGHTS_OFF_BUILT) && !defined(HALO_DC_FLARE_LIGHTS_OFF_CHECK)
	/* port: (phase LDB's LD2, above) the objects' flare-only lights let go or made again when the views' flares
	went or came back since they were last made */
	{
		long state = (FLARE_LIGHTS_OFF != 0) | (HELD_WEAPON_LIGHTS != 0) << 1;

		if (state != flare_lights_applied)
		{
#ifdef DC_HELD_WEAPON_FLARES_BUILT
			if ((state ^ flare_lights_applied) == 2 && FLARE_LIGHTS_OFF)
			{
				/* (only the held weapons' changed (an A/B window): theirs made or let go, the rest as they are) */
				struct object_iterator iterator;
				struct object_datum *weapon;

				object_iterator_new(&iterator, _object_mask_weapon, 0);
				while ((weapon = object_iterator_next(&iterator)) != NULL)
				{
					if (object_held_weapon(weapon))
						object_flare_lights_set(iterator.index, weapon, !HELD_WEAPON_LIGHTS);
				}
				flare_lights_applied = state;
			}
			else
#endif
			{
				flare_lights_applied = state;
				objects_flare_lights_set(FLARE_LIGHTS_OFF != 0);
#ifdef DC_HELD_WEAPON_FLARES_BUILT
				/* (and the held weapons' made, where their flares are drawn) */
				if (FLARE_LIGHTS_OFF && HELD_WEAPON_LIGHTS)
					objects_flare_lights_set(FALSE);
#endif
			}
		}
	}
#endif
#ifdef HALO_DC_FLARE_LIGHTS_OFF_CHECK
	if (FLARE_LIGHTS_OFF && render.window_index == 0)
	{
		/* (the flare-only lights a frame: those the switch would not have made) */
		flare_lights_check.frames++;
		for (light_index = data_next_index(light_data, NONE); light_index != NONE;
			light_index = data_next_index(light_data, light_index))
		{
			if (light_flare_only(light_index))
				flare_lights_check.lights++;
		}
		if (flare_lights_check.frames % 240 == 0)
		{
			printf("halo: flare-lights-off-check: frames=%lu flare-only lights a frame=%.1f reads=%lu "
				"(lists %lu, illumination %lu; self-illumination, the units' debug print only, %lu)\n",
				flare_lights_check.frames, (double)flare_lights_check.lights / flare_lights_check.frames,
				flare_lights_check.reads, flare_lights_check.read_kinds[0], flare_lights_check.read_kinds[1],
				flare_lights_check.read_kinds[2]);
		}
	}
#endif
#ifdef DC_LIGHTS_FRAME_ONCE_BUILT
	{
		/* port: (phase PN's LF-1, above) a later view of the frame: the per-view part alone */
		unsigned long frame = dc_pvr_frames();
		boolean later = DC_LIGHTS_FRAME_ONCE && lights_frame_once.made && lights_frame_once.frame == frame &&
			lights_frame_once.game_time == current_time;
#ifdef HALO_DC_LIGHTS_FRAME_ONCE_CHECK
		unsigned long reset_digest = 0;
#endif

		if (later)
		{
			lights_frame_once_reset();
#ifdef HALO_DC_LIGHTS_FRAME_ONCE_CHECK
			reset_digest = lights_frame_once_digest();
#else
			goto lights_frame_made;
#endif
		}
		lights_frame_once.frame = frame;
		lights_frame_once.game_time = current_time;
		lights_frame_once.made = TRUE;
#ifdef HALO_DC_LIGHTS_FRAME_ONCE_CHECK
		if (later)
		{
			/* (the whole loop after the reset: the digest the same where the reset was the loop's whole effect) */
			lights_port_recover();
			shield_glow_update();
			for (light_index = data_next_index(light_data, NONE); light_index != NONE;
				light_index = data_next_index(light_data, light_index))
			{
				struct light_datum *light = light_get(light_index);

				SET_FLAG(light->flags, _point_light_attached_to_first_person_weapon_bit, FALSE);
				light->rasterizer_light_index = NONE;
				if (light->parent_light_index != NONE)
				{
					struct point_light_definition *definition = light_definition_get(light->definition_index);
					real elapsed = (real)(current_time - light->parent_light_index);

					if (elapsed > definition->transition_duration)
					{
						cluster_partition_disconnect(&light_cluster_partition, light_index,
							&light_get(light_index)->cluster_reference);
						datum_delete(light_data, light_index);
					}
					else if (object_try_and_get(light->object_index))
					{
						light_disconnect_from_map(light_index);
						light_reconnect_to_map(light_index);
					}
				}
			}
			lights_frame_once.checked++;
			if (lights_frame_once_digest() != reset_digest && lights_frame_once.differ++ < 8)
				printf("halo: lights frame once check: frame %lu view %d: the whole loop's lights DIFFER from the reset's\n",
					frame, (int)render.local_player_index);
			if (!(lights_frame_once.checked & 511))
				printf("halo: lights frame once check: %lu later views compared, %lu differ\n", lights_frame_once.checked,
					lights_frame_once.differ);
			goto lights_frame_made;
		}
#endif
	}
#endif
	/* port: the lights in order before they are drawn (a frame can come
	between ticks: lights_port_recover) */
	lights_port_recover();
	shield_glow_update(); /* port: port/linux/game/shield_glow.c */
	for (light_index = data_next_index(light_data, NONE);
		light_index != NONE;
		light_index = data_next_index(light_data, light_index))
	{
		struct light_datum *light = light_get(light_index);

#if defined(DC_DARK_LIGHTS_BUILT) && defined(HALO_DC_RESTING_CHECK)
		/* (the check: a light the tick left out as dark is dark now) */
		if (light_dark_flags[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index)])
		{
			if (!light_is_dark(light_index))
				light_dark_counts[1]++;
		}
#endif
		SET_FLAG(
			light->flags,
			_point_light_attached_to_first_person_weapon_bit,
			FALSE);
		light->rasterizer_light_index = NONE;
		lights_port.radius_writes++;
		if (light->parent_light_index != NONE)
		{
			struct point_light_definition *definition = light_definition_get(
				light->definition_index);
			real elapsed = (real)(current_time - light->parent_light_index);

			if (elapsed > definition->transition_duration)
			{
				cluster_partition_disconnect(
					&light_cluster_partition,
					light_index,
					&light_get(light_index)->cluster_reference);
				datum_delete(light_data, light_index);
			}
			else if (object_try_and_get(light->object_index))
			{
				light_disconnect_from_map(light_index);
				light_reconnect_to_map(light_index);
			}
		}
	}
#ifdef DC_LIGHTS_FRAME_ONCE_BUILT
lights_frame_made: __attribute__((unused));
#endif
	DC_PREP_END(DC_PREP_LIGHTS_FRAME, lights_start);
	}
	LF_LAP(0);

	light_marker_begin();
#if defined(HALO_DC_OBJECTS_WALKED_ONCE) || defined(HALO_DC_SMALL_WINS_20_AB)
	structure_visibility_find_objects_kept(&light_cluster_partition); /* port: (--objects-walked-once) */
#endif
#ifdef LIGHT_LISTS_DIRECT_BUILT
	if (DC_SW1(DC_SW1_LIGHT_LISTS))
		lights_globals.scene_point_light_count = light_find_direct();
	else
#endif
	lights_globals.scene_point_light_count = structure_visibility_find_objects(
		lights_globals.scene_point_lights,
		MAXIMUM_RENDERED_LIGHTS,
		cluster_get_first_light,
		cluster_get_next_light,
		light_get_bounding_sphere,
		light_unmarked,
		light_mark);
	light_marker_end();
	DC_PREP_COUNT(DC_PREP_SCENE_LIGHTS, lights_globals.scene_point_light_count); /* port: (phase N7's probe) */
	LF_LAP(1);
	rasterizer_lights_begin();
	for (rendered_cluster_index = 0;
		flares && rendered_cluster_index < render.rendered_cluster_count; /* port: (phase N106's FS) */
		rendered_cluster_index++)
	{
		rasterizer_lens_flare_submit_for_cluster(
			rendered_cluster_get(rendered_cluster_index)->cluster_index);
	}

	LF_LAP(2);
	for (scene_light_index = 0;
		scene_light_index < lights_globals.scene_point_light_count;
		scene_light_index++)
	{
		long scene_light_handle = lights_globals.scene_point_lights[scene_light_index];
		struct light_datum *light = light_get(scene_light_handle);
		struct point_light_definition *definition = light_definition_get(
			light->definition_index);
		struct object_datum *object;
		real intensity;
		real inverse_intensity;
		real lens_flare_scale = 1.0f;

		render_debug_light(scene_light_handle);
#if defined(HALO_DC_TOUCH_PEEK)
		/* port: (N107, the probe's --touch-peek) the renderer reads */
		object = light->object_index != NONE && object_header_try_and_get(light->object_index)
			? (struct object_datum *)object_header_try_and_get(light->object_index)->datum
			: NULL;
#else
		object = light->object_index != NONE
			? object_try_and_get(light->object_index)
			: NULL;
#endif
		if (TEST_FLAG(light->flags, _point_light_port_glow_bit))
		{
			/* port: a glow's color is as set (light_port_glow_set) */
			intensity = 1.0f;
		}
		else if (light->parent_light_index == NONE)
		{
			real_rgb_color const *color;

			match_assert(
				"c:\\halo\\SOURCE\\objects\\object_lights.c",
				0x1AC,
				object);
#ifdef LIGHTS_ONCE_BUILT
			struct light_once *once = LIGHTS_ONCE ? light_once_get(scene_light_handle) : NULL;

			if (once != NULL && once->color_frame == render.frame_index)
			{
				/* (this frame's, made by an earlier view) */
				light->color = once->color;
				intensity = once->intensity;
#ifdef HALO_DC_LIGHTS_ONCE_CHECK
				{
					static unsigned long differences, reused;
					real_rgb_color again;

					if (++reused % 500 == 1)
					{
						printf("lights-once: %lu colours reused, %lu differences\n", reused, differences);
					}
					real again_intensity;

					object_get_function_value(light->object_index, light->function_index, &again_intensity);
					color = light->color_function_index == NONE
						? global_real_rgb_white
						: &object->object.outgoing_change_colors[light->color_function_index];
					rgb_colors_interpolate_and_scale(&again, definition->color_interpolation_flags,
						&definition->color_lower_bound, &definition->color_upper_bound, color, again_intensity);
					if ((memcmp(&again, &once->color, sizeof(again)) != 0 || again_intensity != intensity) && differences++ < 8)
					{
						printf("lights-once: DIFFERENCE colour of light %ld\n", scene_light_handle);
					}
				}
#endif
			}
			else
#endif
			{
				object_get_function_value(
					light->object_index,
					light->function_index,
					&intensity);
				color = light->color_function_index == NONE
					? global_real_rgb_white
					: &object->object.outgoing_change_colors[light->color_function_index];
				rgb_colors_interpolate_and_scale(
					&light->color,
					definition->color_interpolation_flags,
					&definition->color_lower_bound,
					&definition->color_upper_bound,
					color,
					intensity);
#ifdef LIGHTS_ONCE_BUILT
				if (once != NULL)
				{
					once->color = light->color;
					once->intensity = intensity;
					once->color_frame = render.frame_index;
				}
#endif
			}
		}
		else
		{
			intensity = (1.0f - transition_function_evaluate(
				definition->falloff_function,
				(real)(current_time - light->parent_light_index)
					/ definition->transition_duration))
				* light->intensity_scale;
			rgb_colors_interpolate(
				&light->color,
				definition->color_interpolation_flags,
				&definition->color_lower_bound.rgb,
				&definition->color_upper_bound.rgb,
				intensity);
		}

		inverse_intensity = 1.0f - intensity;
		match_assert(
			"c:\\halo\\SOURCE\\objects\\object_lights.c",
			0x1BB,
			light->color.red >=0.0f && light->color.red <=1.0f);
		match_assert(
			"c:\\halo\\SOURCE\\objects\\object_lights.c",
			0x1BC,
			light->color.green>=0.0f && light->color.green<=1.0f);
		match_assert(
			"c:\\halo\\SOURCE\\objects\\object_lights.c",
			0x1BD,
			light->color.blue >=0.0f && light->color.blue <=1.0f);

		if (object)
		{
			long ultimate_parent_index = object_get_ultimate_parent(
				light->object_index);
			struct object_datum const *ultimate_parent = object_peek( /* port: (phase W) reads */
				ultimate_parent_index);

			if (TEST_FLAG(_object_mask_unit, ultimate_parent->object.type))
			{
				struct unit_datum *parent_unit = unit_get(ultimate_parent_index);

				if (parent_unit->unit.active_camouflage > 0.0f
					&& !TEST_FLAG(
						light_definition_get(light->definition_index)->flags,
						_light_definition_dont_fade_active_camouflage_bit))
				{
					lens_flare_scale = 1.0f - parent_unit->unit.active_camouflage;
					light->color.red *= lens_flare_scale;
					light->color.green *= lens_flare_scale;
					light->color.blue *= lens_flare_scale;
					match_assert(
						"c:\\halo\\SOURCE\\objects\\object_lights.c",
						0x1D1,
						light->color.red >=0.0f && light->color.red <=1.0f);
					match_assert(
						"c:\\halo\\SOURCE\\objects\\object_lights.c",
						0x1D2,
						light->color.green>=0.0f && light->color.green<=1.0f);
					match_assert(
						"c:\\halo\\SOURCE\\objects\\object_lights.c",
						0x1D3,
						light->color.blue >=0.0f && light->color.blue <=1.0f);
				}
			}
		}

		if (light->color.red != 0.0f
			|| light->color.green != 0.0f
			|| light->color.blue != 0.0f)
		{
			if (TEST_FLAG(light->flags, _point_light_dynamic_bit))
			{
				light->radius = (definition->radius_modifier_lower_bound * inverse_intensity
					+ definition->radius_modifier_upper_bound * intensity)
					* definition->radius;
				/* port: a glow's radius is as set (light_port_glow_set) */
				if (TEST_FLAG(light->flags, _point_light_port_glow_bit))
					light->radius = light->intensity_scale;
				lights_port.radius_writes++;
				if (light->radius != 0.0f)
				{
					struct rasterizer_light_submit_parameters light_parameters;

					light_parameters.definition = light_definition_get(
						light->definition_index);
					light_parameters.position = light->position;
					light_parameters.forward = light->forward;
					light_parameters.up = light->up;
					light_parameters.radius = light->radius;
					light_parameters.color = light->color;
					match_assert(
						"c:\\halo\\SOURCE\\objects\\object_lights.c",
						0x1EE,
						light->color.red >=0.0f && light->color.red <=1.0f);
					match_assert(
						"c:\\halo\\SOURCE\\objects\\object_lights.c",
						0x1EF,
						light->color.green>=0.0f && light->color.green<=1.0f);
					match_assert(
						"c:\\halo\\SOURCE\\objects\\object_lights.c",
						0x1F0,
						light->color.blue >=0.0f && light->color.blue <=1.0f);

					if (light->parent_light_index == NONE)
					{
						boolean adjusted = FALSE;

						if (TEST_FLAG(
							definition->flags,
							_light_definition_is_first_person_flashlight_bit))
						{
							first_person_weapon_center_flashlight(
								light->object_index,
								&light_parameters.position,
								&light_parameters.forward,
								&light_parameters.up);
							adjusted = TRUE;
						}
						else if (object->object.type == _object_type_weapon
							&& object->object.parent_object_index != NONE)
						{
							adjusted = first_person_weapon_adjust_light(
								light->object_index,
								object_get_attachment_marker_name(
									light->object_index,
									light->attachment_marker_index),
								&light_parameters.position,
								&light_parameters.forward,
								&light_parameters.up);
						}
						if (adjusted)
						{
							SET_FLAG(
								light->flags,
								_point_light_attached_to_first_person_weapon_bit,
								TRUE);
						}
					}

					light->rasterizer_light_index = rasterizer_light_submit(
						&light_parameters);
					debug_rasterizer_light_count = light->rasterizer_light_index + 1;
				}
			}
			else
			{
				light->radius = definition->radius;
				lights_port.radius_writes++;
			}

			if ((flares /* port: (phase N106's FS) */
#ifdef DC_HELD_WEAPON_FLARES_BUILT
				|| (held_flares && light_held_weapon_flare(light, object))
#endif
				) && definition->lens_flare.index != NONE)
			{
				struct rasterizer_lens_flare_submit_parameters lens_flare_parameters;

				lens_flare_parameters.definition = lens_flare_definition_get(
					definition->lens_flare.index);
				lens_flare_parameters.compressed_light_color =
					real_a_rgb_color_to_pixel32(lens_flare_scale, &light->color);
				lens_flare_parameters.compressed_light_scale =
					compress_real_to_int8(intensity);
				lens_flare_parameters.compressed_window_index = (byte)render.window_index;
				lens_flare_parameters.light_index =
					(short)DATUM_INDEX_TO_ABSOLUTE_INDEX(scene_light_handle);
				lens_flare_parameters.light_identifier =
					(short)DATUM_INDEX_TO_IDENTIFIER(scene_light_handle);
				match_assert(
					"c:\\halo\\SOURCE\\objects\\object_lights.c",
					0x21C,
					lens_flare_parameters.light_identifier!=0);
				if (lens_flare_parameters.light_identifier == NONE)
				{
					lens_flare_parameters.light_identifier = 0;
				}

				if (light->parent_light_index == NONE)
				{
					char const *marker_name = object_get_attachment_marker_name(
						light->object_index,
						light->attachment_marker_index);
					struct object_marker markers[MAXIMUM_LENS_FLARES_PER_LIGHT];
					short marker_count = 0;
					short marker_index;

					if (object->object.type == _object_type_weapon
						&& object->object.parent_object_index != NONE)
					{
						marker_count = first_person_weapon_get_marker_by_name_render(
							light->object_index,
							marker_name,
							markers,
							MAXIMUM_LENS_FLARES_PER_LIGHT);
						if (marker_count > 0)
						{
							lens_flare_parameters.compressed_window_index |=
								LENS_FLARE_FIRST_PERSON_MARKER_FLAG;
						}
					}
					if (!marker_count)
					{
						marker_count = object_get_marker_by_name(
							light->object_index,
							marker_name,
							markers,
							MAXIMUM_LENS_FLARES_PER_LIGHT);
					}

					for (marker_index = 0;
						marker_index < marker_count;
						marker_index++)
					{
						lens_flare_parameters.position = markers[marker_index].matrix.position;
						lens_flare_parameters.compressed_direction =
							compress_real_vector3d_to_int32_clamp(
								&markers[marker_index].matrix.forward);
						lens_flare_parameters.compressed_up =
							compress_real_vector3d_to_int32_clamp(
								&markers[marker_index].matrix.up);
						lens_flare_parameters.lens_flare_index = marker_index;
						rasterizer_lens_flare_submit(&lens_flare_parameters);
					}
				}
				else
				{
					lens_flare_parameters.position = light->position;
					lens_flare_parameters.compressed_direction =
						compress_real_vector3d_to_int32_clamp(&light->forward);
					lens_flare_parameters.compressed_up =
						compress_real_vector3d_to_int32_clamp(&light->up);
					lens_flare_parameters.lens_flare_index = 0;
					rasterizer_lens_flare_submit(&lens_flare_parameters);
				}
			}
		}
	}

	LF_LAP(3);
#ifdef DC_HELD_WEAPON_FLARES_BUILT
	if (HELD_WEAPON_FIRST_PERSON_FLARES)
		held_weapon_flares_first_person();
	if (HELD_WEAPON_THIRD_PERSON_FLARES)
		held_weapon_flares_third_person();
#endif
	for (queued_lens_flare_index = 0;
		flares && queued_lens_flare_index < lights_globals.queued_lens_flare_count; /* port: (phase N106's FS) */
		queued_lens_flare_index++)
	{
		rasterizer_lens_flare_submit(
			&lights_globals.queued_lens_flares[queued_lens_flare_index]);
	}
	lights_globals.queued_lens_flare_count = 0;
	rasterizer_lights_end();
#ifdef DC_LIGHTS_FRAME_ONCE_BUILT
	/* (LF-1: the lights this view set, for the next view's reset) */
	lights_frame_once.previous_count = (short)MIN(lights_globals.scene_point_light_count, MAXIMUM_RENDERED_LIGHTS);
	csmemcpy(lights_frame_once.previous, lights_globals.scene_point_lights,
		lights_frame_once.previous_count * sizeof(lights_frame_once.previous[0]));
#endif
	LF_LAP(4);
	profile_exit(lights_section);

	return;
}

void light_delete(
	long light_index)
{
	struct light_datum *light = datum_try_and_get(light_data, light_index);

	/* port: not one let go of (lights_port_recover) */
	if (!light)
		return;
	cluster_partition_disconnect(
		&light_cluster_partition,
		light_index,
		&light->cluster_reference);
	datum_delete(light_data, light_index);

	return;
}

real object_get_self_illumination(
	long object_index)
{
	struct object_datum *object = object_get(object_index);
	struct object_definition *definition = object_definition_get(object->definition_index);
	real illumination = 0.0f;
	short attachment_index = 0;
	/* port: the attachments attachments_new made (a map's count; past them
	the types and indices were the object's other fields; retail has up to
	8) */
	short attachment_count = (short)MIN(definition->object.attachments.count, MAXIMUM_NUMBER_OF_ATTACHMENTS_PER_OBJECT);

	if (attachment_count > 0)
	{
		do
		{
			if (object->object.attachment_types[attachment_index] == _object_attachment_type_light
				&& object->object.attachment_indices[attachment_index] != NONE)
			{
				struct light_datum *light = datum_try_and_get(light_data, object->object.attachment_indices[attachment_index]);

				/* (port: not one let go of: lights_port_recover) */
				if (light)
				{
#ifdef HALO_DC_FLARE_LIGHTS_OFF_CHECK
					/* (phase LDB's LD2: read by the units' debug print only) */
					if (FLARE_LIGHTS_OFF && light_flare_only(object->object.attachment_indices[attachment_index]) &&
						real_rgb_color_brightness(&light->color) != 0.0f)
						FLARE_LIGHT_READ(2);
#endif
					illumination += real_rgb_color_brightness(&light->color);
				}
			}
			attachment_index++;
		}
		while (attachment_index < attachment_count);
	}

	if (object->object.first_child_object_index != NONE)
	{
		illumination += object_get_self_illumination(object->object.first_child_object_index);
	}
	if (object->object.next_object_index != NONE)
	{
		illumination += object_get_self_illumination(object->object.next_object_index);
	}

	return illumination;
}

void lights_queue_lens_flare(
	long lens_flare_definition_index,
	real_point3d const *position,
	real_vector3d const *direction,
	real_vector3d const *up,
	real_rgb_color const *color,
	real scale)
{
	if (lights_globals.queued_lens_flare_count < MAXIMUM_QUEUED_LENS_FLARES
		&& (color->red != 0.0f || color->green != 0.0f || color->blue != 0.0f))
	{
		struct rasterizer_lens_flare_submit_parameters *lens_flare_parameters =
			&lights_globals.queued_lens_flares[lights_globals.queued_lens_flare_count];

		lens_flare_parameters->compressed_light_color = real_a_rgb_color_to_pixel32(1.0f, color);
		lens_flare_parameters->compressed_light_scale = compress_real_to_int8(scale);
		lens_flare_parameters->definition = lens_flare_definition_get(lens_flare_definition_index);
		lens_flare_parameters->position = *position;
		lens_flare_parameters->compressed_direction = compress_real_vector3d_to_int32_clamp(direction);
		lens_flare_parameters->compressed_up = compress_real_vector3d_to_int32_clamp(up);
		lens_flare_parameters->compressed_window_index = (byte)render.window_index;
		lens_flare_parameters->light_index = NONE;
		lens_flare_parameters->light_identifier = NONE;
		lens_flare_parameters->lens_flare_index = lights_globals.queued_lens_flare_count;
		lights_globals.queued_lens_flare_count++;
	}

	return;
}

void light_particle(
	real_point3d const *position,
	real_rgb_color *light,
	real_rgb_color *diffuse,
	boolean block)
{
	short lightmap_index;
	short material_index;
	long surface_index;
	real s;
	real t;
	real_point3d collision_point;

	*light = *global_real_rgb_grey;
	*diffuse = *global_real_rgb_grey;
	if (structure_test_vector(
		position,
		&lightmap_sample_raycast_down,
		&collision_point,
		&lightmap_index,
		&material_index,
		&surface_index,
		&s,
		&t))
	{
		struct structure_bsp *structure = global_structure_bsp_get();
		struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(
			&structure->lightmaps,
			lightmap_index,
			struct structure_lightmap);
		struct structure_material *material = TAG_BLOCK_GET_ELEMENT(
			&lightmap->materials,
			material_index,
			struct structure_material);
		struct shader *shader = shader_definition_get(material->shader.index);

		if (shader->base.type == _shader_type_environment)
		{
			struct shader_environment_definition *shader_environment =
				shader_environment_definition_get(shader);

			if (structure->lightmap_group.index != NONE
				&& shader_environment->base_map.index != NONE
				&& lightmap->bitmap_index != NONE)
			{
				struct bitmap_data *lightmap_bitmap = bitmap_group_try_and_get_bitmap(
					structure->lightmap_group.index,
					lightmap->bitmap_index);
				struct bitmap_data *diffuse_bitmap = bitmap_group_try_and_get_bitmap(
					shader_environment->base_map.index,
					(short)(material->permutation_index
						% bitmap_group_get(shader_environment->base_map.index)->bitmaps.count));
				struct structure_surface const *surface = NULL;

				if (lightmap_bitmap
					&& ((block && texture_cache_bitmap_load(lightmap_bitmap))
						|| _texture_cache_bitmap_get_hardware_format(lightmap_bitmap, FALSE, FALSE)))
				{
					surface = TAG_BLOCK_GET_ELEMENT(
						&structure->surfaces,
						surface_index,
						struct structure_surface);
					sample_lightmap(material, lightmap_bitmap, surface, s, t, light);
					light->red = MIN(light->red + 0.1f, 1.0f);
					light->green = MIN(light->green + 0.1f, 1.0f);
					light->blue = MIN(light->blue + 0.1f, 1.0f);
				}

				if (diffuse_bitmap
					&& ((block && texture_cache_bitmap_load(diffuse_bitmap))
						|| _texture_cache_bitmap_get_hardware_format(diffuse_bitmap, FALSE, FALSE)))
				{
					if (!surface)
					{
						surface = TAG_BLOCK_GET_ELEMENT(
							&structure->surfaces,
							surface_index,
							struct structure_surface);
					}
					sample_diffuse_texture(material, diffuse_bitmap, surface, s, t, diffuse);
				}
			}
		}
	}

	return;
}

#ifdef TICK_WORK_BUILT
/* port: the sphere and cluster a light was last connected to the map with,
by its absolute index, and the light's index then (NONE: none kept): see
light_refresh_connection */
static struct
{
	long light_index;
	real_point3d center;
	real radius;
	short cluster_index;
} light_connections[MAXIMUM_LIGHTS_PER_MAP];
#endif
#ifdef LIGHTS_KEPT_BUILT
/* port: (phase N23 T2) what a light's place was last made of: its object's
node matrix the light hangs on (by its marker or its node), bit for bit,
the object's region permutations (which pick the marker's node) and
mirroring, and its ultimate parent's cluster. With them the same, the
marker's matrix, the light's frame and its sphere are too, so
light_connect_to_map has nothing to redo: exact by construction. A table
of LIGHT_KEYS by the light's absolute index; a light another holds is
made, as before */
enum
{
	LIGHT_KEYS = 128,
};
/* (a key's flags: bit 0 the node read by object_get_node_matrices, as
object_get_marker_by_name reads it, not object_get_node_matrix; bit 1 the
object mirrored) */
static struct light_key
{
	long light_index; /* NONE: none */
	short node_index;
	short cluster_index;
	byte region_permutations[MAXIMUM_REGIONS_PER_OBJECT];
	unsigned long flags;
	unsigned long node_matrix[sizeof(real_matrix4x3) / sizeof(unsigned long)];
} light_keys[LIGHT_KEYS];

static void light_keys_clear(
	void)
{
	memset(light_keys, 0, sizeof(light_keys));
}

static struct light_key *light_key_get(
	long light_index)
{
	return &light_keys[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index) & (LIGHT_KEYS - 1)];
}

static real_matrix4x3 const *light_key_node_matrix(
	long object_index,
	short node_index,
	unsigned long flags)
{
	return TEST_FLAG(flags, 0) ? &object_get_node_matrices(object_index)[node_index] :
		object_get_node_matrix(object_index, node_index);
}

/* the key the light's place would be made of now, its node and source
those of its last */
static boolean light_key_same(
	long light_index,
	struct light_datum const *light)
{
	struct light_key const *key = light_key_get(light_index);
	struct object_datum const *object;
	struct location location;

	if (key->light_index != light_index || light->object_index == NONE ||
		!(object = object_try_and_get(light->object_index)))
	{
		return FALSE;
	}
	if (key->flags != ((key->flags & FLAG(0)) | (TEST_FLAG(object->object.flags, _object_mirrored_bit) ? FLAG(1) : 0)) ||
		memcmp(key->region_permutations, object->object.region_permutations, sizeof(key->region_permutations)) ||
		memcmp(key->node_matrix, light_key_node_matrix(light->object_index, key->node_index, key->flags),
			sizeof(key->node_matrix)))
	{
		return FALSE;
	}
	object_get_location(light->object_index, &location);
	return location.cluster_index == key->cluster_index;
}

static void light_key_set(
	long light_index,
	struct light_datum const *light,
	short node_index,
	unsigned long flags,
	short cluster_index)
{
	struct light_key *key = light_key_get(light_index);
	struct object_datum const *object = object_get(light->object_index);

	key->light_index = light_index;
	key->node_index = node_index;
	key->cluster_index = cluster_index;
	key->flags = flags | (TEST_FLAG(object->object.flags, _object_mirrored_bit) ? FLAG(1) : 0);
	memcpy(key->region_permutations, object->object.region_permutations, sizeof(key->region_permutations));
	memcpy(key->node_matrix, light_key_node_matrix(light->object_index, node_index, flags), sizeof(key->node_matrix));
}

static void light_key_forget(
	long light_index)
{
	struct light_key *key = light_key_get(light_index);

	if (key->light_index == light_index)
		key->light_index = NONE;
}

#ifdef HALO_DC_TICK_KERNELS_CHECK
/* (the check: a kept light made again, its frame and connection compared) */
static struct
{
	long light_index;
	real_point3d position;
	real_vector3d forward;
	real_vector3d up;
} light_kept_check;

static void light_kept_compare(
	long light_index,
	boolean connection_kept)
{
	struct light_datum *light;

	if (light_kept_check.light_index != light_index)
		return;
	light_kept_check.light_index = NONE;
	light = light_get(light_index);
	dc_node_checks[DC_NODE_CHECK_LIGHT][0]++;
	if (!connection_kept || memcmp(&light_kept_check.position, &light->position, sizeof(real_point3d)) ||
		memcmp(&light_kept_check.forward, &light->forward, sizeof(real_vector3d)) ||
		memcmp(&light_kept_check.up, &light->up, sizeof(real_vector3d)))
	{
		dc_node_check_differs(DC_NODE_CHECK_LIGHT, "a kept light", (unsigned long)DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index));
	}
}
#endif
#endif

#ifdef DC_RESTING_SKIP_BUILT
/* port: (phase N39) the generation of a light's connection (its entry in
light_connections and light_keys, its place in the partition): bumped where
any of it is made or undone, and with it the epoch when all are forgotten.
A resting object's record holds them (dc_resting.c) */
void light_resting_digest(
	long light_index,
	unsigned long digest[DC_DIGEST_WORDS])
{
	struct light_datum const *light = (struct light_datum const *)datum_try_and_get(light_data, light_index);
	unsigned long const *w = (unsigned long const *)light;
	unsigned long head[2];

	if (!light)
	{
		head[0] = 0x1BADL;
		head[1] = (unsigned long)light_index;
		dc_digest_words(digest, head, 2);
		return;
	}
	/* (without the mark, the word after rasterizer_light_index: a frame's finding of lights writes it) */
	head[0] = (unsigned long)light_generations[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index)] | (light_epoch << 16);
	head[1] = (unsigned long)light_index;
	dc_digest_words(digest, head, 2);
	dc_digest_words(digest, w, offsetof(struct light_datum, marker) / 4);
	dc_digest_words(digest, w + offsetof(struct light_datum, marker) / 4 + 1,
		sizeof(struct light_datum) / 4 - offsetof(struct light_datum, marker) / 4 - 1);
}

#ifdef HALO_DC_RESTING_CHECK
/* (the check's: every light's mark put aside and zeroed, or put back, and the
statics a light's connection is made of hashed) */
void light_resting_marks(
	boolean save_and_zero)
{
	static long saved[MAXIMUM_LIGHTS_PER_MAP];
	long light_index;

	for (light_index = data_next_index(light_data, NONE);
		light_index != NONE;
		light_index = data_next_index(light_data, light_index))
	{
		struct light_datum *light = light_get(light_index);
		short absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index);

		if (save_and_zero)
		{
			saved[absolute_index] = light->marker;
			light->marker = 0;
		}
		else
		{
			light->marker = saved[absolute_index];
		}
	}
}

void light_resting_tables_digest(
	unsigned long digest[2])
{
	unsigned long const *w = (unsigned long const *)light_connections;
	unsigned long i;

	for (i = 0; i < sizeof(light_connections) / 4; i++)
	{
		digest[0] = (digest[0] ^ w[i]) * 16777619UL;
		digest[1] = (digest[1] ^ w[i]) * 0x9E3779B1UL;
		digest[1] ^= digest[1] >> 15;
	}
	digest[0] ^= light_cluster_partition.port_modification_count * 31UL + light_epoch;
}
#endif
#endif
#ifndef DC_RESTING_SKIP_BUILT
#define LIGHT_GENERATION_BUMP(light_index) ((void)0)
#endif

#ifdef DC_DARK_LIGHTS_BUILT
/* port: (phase N39, find 1) the renderer's colour for the light, from its
object's function value and change colour as lights_preprocess_scene makes it
(before the active camouflage scales it: a light that scaling leaves black
is not found dark here): all three channels 0 and the light is not drawn, not
lit, no lens flare, nothing in a unit's illumination. It is then left out of
the partition's refresh; the first tick its colour is not black, it is
refreshed as it was. Timed lights (parent_light_index) and glows are not
tested */
static boolean light_is_dark(
	long light_index)
{
	struct light_datum const *light = light_get(light_index);
	struct point_light_definition const *definition;
	struct object_datum const *object;
	real_rgb_color color;
	real_rgb_color const *change_color;
	real intensity;

	if (light->parent_light_index != NONE || TEST_FLAG(light->flags, _point_light_port_glow_bit) ||
		light->object_index == NONE || !(object = object_try_and_get(light->object_index)))
	{
		return FALSE;
	}
	definition = light_definition_get(light->definition_index);
	object_get_function_value(light->object_index, light->function_index, &intensity);
	change_color = light->color_function_index == NONE
		? global_real_rgb_white
		: &object->object.outgoing_change_colors[light->color_function_index];
	rgb_colors_interpolate_and_scale(
		&color,
		definition->color_interpolation_flags,
		&definition->color_lower_bound,
		&definition->color_upper_bound,
		change_color,
		intensity);
	return color.red == 0.0f && color.green == 0.0f && color.blue == 0.0f;
}

#ifdef HALO_DC_RESTING_CHECK
/* (the check: a light left out is flagged until it is refreshed; the render
then finds whether it is lit) */
void light_dark_report(
	unsigned long counts[3])
{
	counts[0] = light_dark_counts[0];
	counts[1] = light_dark_counts[1];
	counts[2] = light_dark_counts[2];
	memset(light_dark_counts, 0, sizeof(light_dark_counts));
}
#endif

boolean light_dark_skip(
	long light_index)
{
	boolean dark = light_is_dark(light_index);

#ifdef HALO_DC_RESTING_CHECK
	light_dark_flags[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index)] = dark;
	light_dark_counts[dark ? 0 : 2]++;
#endif
	return dark;
}
#endif

void light_disconnect_from_map(
	long light_index)
{
	struct light_datum *light = light_get(light_index);

	LIGHT_GENERATION_BUMP(light_index);
#ifdef TICK_WORK_BUILT
	light_connections[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index)].light_index = NONE;
#endif
#ifdef LIGHTS_KEPT_BUILT
	light_key_forget(light_index);
#endif
	if (TEST_FLAG(light->flags, _point_light_connects_to_map_bit))
	{
		match_assert(
			"c:\\halo\\SOURCE\\objects\\object_lights.c",
			0x4D0,
			TEST_FLAG(light->flags, _point_light_connected_to_map_bit));
		cluster_partition_disconnect(
			&light_cluster_partition,
			light_index,
			&light->cluster_reference);
		SET_FLAG(light->flags, _point_light_connected_to_map_bit, FALSE);
	}

	return;
}

void lights_disconnect_from_structure_bsp(
	void)
{
	long light_index;

	for (light_index = data_next_index(light_data, NONE);
		light_index != NONE;
		light_index = data_next_index(light_data, light_index))
	{
		struct light_datum *light = light_get(light_index);

		if (TEST_FLAG(light->flags, _point_light_connected_to_map_bit))
		{
			light_disconnect_from_map(light_index);
			SET_FLAG(light->flags, _point_light_connected_to_map_bit, TRUE);
		}
	}

	return;
}

void lights_reconnect_to_structure_bsp(
	void)
{
	long light_index;

	for (light_index = data_next_index(light_data, NONE);
		light_index != NONE;
		light_index = data_next_index(light_data, light_index))
	{
		struct light_datum *light = light_get(light_index);

		if (TEST_FLAG(light->flags, _point_light_connected_to_map_bit))
		{
			SET_FLAG(light->flags, _point_light_connected_to_map_bit, FALSE);
			light_reconnect_to_map(light_index);
		}
	}

	return;
}

static void light_marker_begin(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		0x664,
		!lights_globals.marker_initialized);
	lights_globals.marker++;
	lights_globals.marker_initialized = TRUE;

	return;
}

static boolean light_mark(
	long light_index)
{
	struct light_datum *light = light_get(light_index);

	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		0x67F,
		lights_globals.marker_initialized);
	if (light->marker != lights_globals.marker)
	{
		light->marker = lights_globals.marker;
		return TRUE;
	}

	return FALSE;
}

#ifdef LIGHT_LISTS_DIRECT_BUILT
/* port: SW1 (G4's LK; build.py --light-lists-direct, off): structure_visibility_find_objects for the lights' partition with its
five callbacks called directly, and the clusters' reference lists walked as cluster_partition_get_first_datum and
reference_list_get_next_datum_index do (the first reference of a cluster index outside the lists is NONE). The same lights in
the same order, marked and tested in the same order: a light unmarked, its sphere asked (light_get_bounding_sphere, with its
per-frame memo), then the frustum's test, then the mark */
#ifdef DC_NATIVE_LIGHTS_BUILT
/* port: (phase LPN, N242's R-lights; build.py --native-lights, off; an internal note row 42) the find as a native
loop. A cluster's lights (its reference list's datum indices, in order) kept in one array while the light partition's
lists are as they were (port_modification_count, light_epoch): the frame's first view to reach a cluster walks its list,
the later views read the kept indices. And a light passed over by its mark, as light_unmarked does, from a bit a light
cleared at the find's start: between light_marker_begin and light_marker_end only this find marks, a light made since the
last find holds marker - 1 (light_new), and one marked by an earlier find an older marker, so a light's marker is the
find's own exactly where it was marked in this find. The same lights in the same order, marked and their spheres asked as
light_find_direct does */
enum
{
	LIGHTS_NATIVE_MAXIMUM_ENTRIES = 2048,
	LIGHTS_NATIVE_SEEN_WORDS = (MAXIMUM_LIGHTS_PER_MAP + 31) / 32
};
#ifdef DC_RESTING_SKIP_BUILT
#define LIGHTS_NATIVE_EPOCH light_epoch
#else
#define LIGHTS_NATIVE_EPOCH 0
#endif
static struct
{
	unsigned long modification_count, epoch;
	struct data_array *references;
	unsigned short stamp;
	short entry_count;
	unsigned short cluster_stamps[MAXIMUM_CLUSTERS_PER_STRUCTURE];
	short cluster_first[MAXIMUM_CLUSTERS_PER_STRUCTURE];
	short cluster_counts[MAXIMUM_CLUSTERS_PER_STRUCTURE];
	long entries[LIGHTS_NATIVE_MAXIMUM_ENTRIES];
	unsigned long seen[LIGHTS_NATIVE_SEEN_WORDS];
} lights_native;

/* (a cluster's kept lights: FALSE where more than are kept, the list then walked) */
static boolean lights_native_cluster(
	short cluster_index,
	long const **entries,
	short *count)
{
	if (lights_native.modification_count != light_cluster_partition.port_modification_count ||
		lights_native.epoch != LIGHTS_NATIVE_EPOCH || lights_native.references != light_cluster_partition.data_reference_data ||
		lights_native.stamp == 0)
	{
		lights_native.modification_count = light_cluster_partition.port_modification_count;
		lights_native.epoch = LIGHTS_NATIVE_EPOCH;
		lights_native.references = light_cluster_partition.data_reference_data;
		lights_native.entry_count = 0;
		if (++lights_native.stamp == 0)
		{
			csmemset(lights_native.cluster_stamps, 0, sizeof(lights_native.cluster_stamps));
			lights_native.stamp = 1;
		}
	}
	if (lights_native.cluster_stamps[cluster_index] != lights_native.stamp)
	{
		struct data_array *references = light_cluster_partition.data_reference_data;
		long reference_index = light_cluster_partition.cluster_first_data_references[cluster_index];
		short first = lights_native.entry_count;
		short entry = first;

		while (reference_index != NONE)
		{
			struct data_reference const *reference = (struct data_reference const *)datum_get(references, reference_index);

			if (entry >= LIGHTS_NATIVE_MAXIMUM_ENTRIES)
			{
				first = NONE;
				entry = lights_native.entry_count;
				break;
			}
			lights_native.entries[entry++] = reference->datum_index;
			reference_index = reference->next_reference_index;
		}
		HIGHWATER("lights_native_entries", entry);
		lights_native.entry_count = entry;
		lights_native.cluster_stamps[cluster_index] = lights_native.stamp;
		lights_native.cluster_first[cluster_index] = first;
		lights_native.cluster_counts[cluster_index] = (short)(first == NONE ? 0 : entry - first);
	}
	if (lights_native.cluster_first[cluster_index] == NONE)
		return FALSE;
	*entries = &lights_native.entries[lights_native.cluster_first[cluster_index]];
	*count = lights_native.cluster_counts[cluster_index];
	return TRUE;
}

/* (mark: TRUE in play, the found lights marked; FALSE for the check, which runs it after light_find_direct into lights) */
static short light_find_native(
	long *lights,
	boolean mark)
{
	struct data_array *references = light_cluster_partition.data_reference_data;
	unsigned long *const seen = lights_native.seen;
	short const maximum_count = MAXIMUM_RENDERED_LIGHTS;
	short found_count = 0;
	short rendered_cluster_index;

	csmemset(seen, 0, sizeof(lights_native.seen));
	for (rendered_cluster_index = 0;
		rendered_cluster_index < render.rendered_cluster_count;
		rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster = rendered_cluster_get(rendered_cluster_index);
		short cluster_index = rendered_cluster->cluster_index;
		long const *entries;
		short count;
		short entry;

		if (cluster_index < 0 || cluster_index >= MAXIMUM_CLUSTERS_PER_STRUCTURE)
			continue;
		if (lights_native_cluster(cluster_index, &entries, &count))
		{
			for (entry = 0; entry < count; entry++)
			{
				long light_index = entries[entry];
				unsigned long absolute_index = (unsigned short)DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index);
				unsigned long bit = 1ul << (absolute_index & 31);
				real_point3d center;
				real radius;

				if (seen[absolute_index >> 5] & bit)
					continue;
				light_get_bounding_sphere(light_index, &center, &radius);
				if (found_count < maximum_count &&
					(render.cluster_index == NONE ||
					render_frustum_sphere_visible(&rendered_cluster->frustum, &center, radius)))
				{
					lights[found_count++] = light_index;
					seen[absolute_index >> 5] |= bit;
					if (mark)
						light_mark(light_index);
				}
			}
		}
		else
		{
			long reference_index = light_cluster_partition.cluster_first_data_references[cluster_index];

			while (reference_index != NONE)
			{
				struct data_reference const *reference = (struct data_reference const *)datum_get(references, reference_index);
				long light_index = reference->datum_index;
				unsigned long absolute_index = (unsigned short)DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index);
				unsigned long bit = 1ul << (absolute_index & 31);
				real_point3d center;
				real radius;

				reference_index = reference->next_reference_index;
				if (seen[absolute_index >> 5] & bit)
					continue;
				light_get_bounding_sphere(light_index, &center, &radius);
				if (found_count < maximum_count &&
					(render.cluster_index == NONE ||
					render_frustum_sphere_visible(&rendered_cluster->frustum, &center, radius)))
				{
					lights[found_count++] = light_index;
					seen[absolute_index >> 5] |= bit;
					if (mark)
						light_mark(light_index);
				}
			}
		}
	}

	return found_count;
}
#endif

static short light_find_direct(
	void)
{
	struct data_array *references = light_cluster_partition.data_reference_data;
	short const maximum_count = MAXIMUM_RENDERED_LIGHTS;
	short found_count = 0;
	short rendered_cluster_index;

#if defined(DC_NATIVE_LIGHTS_BUILT) && !defined(HALO_DC_NATIVE_LIGHTS_CHECK)
	if (DC_NATIVE_LIGHTS)
		return light_find_native(lights_globals.scene_point_lights, TRUE);
#endif
	for (rendered_cluster_index = 0;
		rendered_cluster_index < render.rendered_cluster_count;
		rendered_cluster_index++)
	{
		struct rendered_cluster *rendered_cluster = rendered_cluster_get(rendered_cluster_index);
		short cluster_index = rendered_cluster->cluster_index;
		long reference_index = cluster_index < 0 || cluster_index >= MAXIMUM_CLUSTERS_PER_STRUCTURE ? NONE :
			light_cluster_partition.cluster_first_data_references[cluster_index];

		while (reference_index != NONE)
		{
			struct data_reference const *reference = (struct data_reference const *)datum_get(references, reference_index);
			long light_index = reference->datum_index;
			real_point3d center;
			real radius;

			reference_index = reference->next_reference_index;
			if (!light_unmarked(light_index))
				continue;
			light_get_bounding_sphere(light_index, &center, &radius);
			if (found_count < maximum_count &&
				(render.cluster_index == NONE ||
				render_frustum_sphere_visible(&rendered_cluster->frustum, &center, radius)))
			{
				lights_globals.scene_point_lights[found_count++] = light_index;
				light_mark(light_index);
			}
		}
	}
#ifdef HALO_DC_NATIVE_LIGHTS_CHECK
	{
		/* (the check: the native find after this one, its lights and their order the same) */
		static unsigned long views, differ, lights;
		static long native_lights[MAXIMUM_RENDERED_LIGHTS];
		short native_count = light_find_native(native_lights, FALSE);

		views++;
		lights += found_count;
		if ((native_count != found_count ||
			memcmp(native_lights, lights_globals.scene_point_lights, found_count * sizeof(native_lights[0])) != 0) &&
			differ++ < 8)
			printf("halo: native-lights-check: view %d: the native find's %d lights DIFFER from the find's %d\n",
				(int)render.local_player_index, (int)native_count, (int)found_count);
		if (!(views & 1023))
			printf("halo: native-lights-check: views=%lu lights=%lu differ=%lu kept=%d\n", views, lights, differ,
				(int)lights_native.entry_count);
	}
#endif

	return found_count;
}
#endif

static boolean light_unmarked(
	long light_index)
{
	struct light_datum *light = light_get(light_index);

	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		0x66F,
		lights_globals.marker_initialized);
	if (light->marker != lights_globals.marker)
	{
		return TRUE;
	}

	return FALSE;
}

static void light_marker_end(
	void)
{
	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		0x68E,
		lights_globals.marker_initialized);
	lights_globals.marker_initialized = FALSE;

	return;
}

static void render_debug_light(
	long light_index)
{
	if (debug_lights)
	{
		struct light_datum *light = light_get(light_index);
		struct point_light_definition *definition = light_definition_get(light->definition_index);
		real radius = definition->radius_modifier_upper_bound * definition->radius;
		real_argb_color color = *global_real_argb_orange;

		render_debug_sphere(
			TRUE,
			&light->position,
			definition->lens_flare_radius,
			global_real_argb_white);
		render_debug_sphere(
			TRUE,
			&light->position,
			light->radius,
			&color);
		color.red *= 0.8f;
		color.green *= 0.8f;
		color.blue *= 0.8f;
		if (!TEST_FLAG(definition->flags, _light_definition_no_specular_bit))
		{
			radius *= definition->specular_radius_multiplier;
			render_debug_sphere(
				TRUE,
				&light->position,
				definition->specular_radius_multiplier * light->radius,
				&color);
		}
		color.red *= 0.8f;
		color.green *= 0.8f;
		color.blue *= 0.8f;
		render_debug_sphere(
			TRUE,
			&light->position,
			radius,
			&color);
	}

	return;
}

/* ---------- private code */

static real light_attenuation(
	real radius,
	real distance)
{
	return 1.0f - (distance * distance) / (radius * radius);
}

static void brighten_real_rgb_color(
	real_rgb_color *color,
	real fraction)
{
	real maximum = MAX(color->red, MAX(color->green, color->blue));
	real scale = fraction + 1.0f;
	real scaled_maximum = scale * maximum;

	if (scaled_maximum > 1.0f)
	{
		scale = 1.0f / maximum;
	}
	else if (scaled_maximum < fraction)
	{
		scale = fraction / maximum;
	}

	color->red *= scale;
	color->green *= scale;
	color->blue *= scale;

	return;
}

static long cluster_get_first_light(
	long *reference_index,
	short cluster_index)
{
	return cluster_partition_get_first_datum(
		&light_cluster_partition,
		reference_index,
		cluster_index);
}

static long cluster_get_next_light(
	long *reference_index)
{
	return cluster_partition_get_next_datum(
		&light_cluster_partition,
		reference_index);
}

static void light_compute_bounding_sphere(
	long light_index,
	boolean maximum,
	boolean specular,
	boolean lens_flare_only,
	real_point3d *position,
	real *radius)
{
	struct light_datum *light = light_get(light_index);
	struct point_light_definition *definition = light_definition_get(light->definition_index);
	real light_radius = maximum
		? definition->radius_modifier_upper_bound * definition->radius
		: light->radius;

	if (!TEST_FLAG(definition->flags, _light_definition_no_specular_bit)
		&& (specular || maximum))
	{
		light_radius *= definition->specular_radius_multiplier;
	}

	if (lens_flare_only && light_radius < definition->lens_flare_radius)
	{
		*position = light->position;
		*radius = definition->lens_flare_radius;
	}
	else if (definition->cutoff_angle < _pi / 2)
	{
		if (definition->cutoff_angle < _pi / 4)
		{
			light_radius = *radius = light_radius / definition->runtime_cosine_cutoff_angle;
			position->x = light_radius * light->forward.i + light->position.x;
			position->y = light_radius * light->forward.j + light->position.y;
			position->z = light_radius * light->forward.k + light->position.z;
		}
		else
		{
			*radius = light_radius * definition->runtime_sine_cutoff_angle;
			light_radius *= definition->runtime_cosine_cutoff_angle;
			position->x = light_radius * light->forward.i + light->position.x;
			position->y = light_radius * light->forward.j + light->position.y;
			position->z = light_radius * light->forward.k + light->position.z;
		}
	}
	else
	{
		*position = light->position;
		*radius = light_radius;
	}

	return;
}

static short light_build_cluster_array(
	long light_index,
	short maximum_count,
	short *cluster_indices)
{
	struct light_datum *light = light_get(light_index);
	short cluster_count = 0;
	short cluster_index;
	long reference_index;

	for (cluster_index = (short)cluster_partition_get_first_cluster(
			&light_cluster_partition,
			&reference_index,
			light->cluster_reference);
		cluster_count < maximum_count;
		cluster_index = (short)cluster_partition_get_next_cluster(
			&light_cluster_partition,
			&reference_index))
	{
		if (cluster_index == NONE)
		{
			break;
		}
		cluster_indices[cluster_count++] = cluster_index;
	}

	return cluster_count;
}

static void light_get_bounding_sphere(
	long light_index,
	real_point3d *position,
	real *radius)
{
#ifdef LIGHTS_ONCE_BUILT
	if (LIGHTS_ONCE)
	{
		struct light_once *once = light_once_get(light_index);

		if (once->sphere_frame == render.frame_index)
		{
			*position = once->position;
			*radius = once->radius;
#ifdef HALO_DC_LIGHTS_ONCE_CHECK
			{
				static unsigned long differences, reused;
				real_point3d again_position;

				if (++reused % 500 == 1)
				{
					printf("lights-once: %lu spheres reused, %lu differences\n", reused, differences);
				}
				real again_radius;

				light_compute_bounding_sphere(light_index, TRUE, FALSE, TRUE, &again_position, &again_radius);
				if ((memcmp(&again_position, position, sizeof(again_position)) != 0 || again_radius != *radius) &&
					differences++ < 8)
				{
					printf("lights-once: DIFFERENCE sphere of light %ld\n", light_index);
				}
			}
#endif
			return;
		}
		light_compute_bounding_sphere(light_index, TRUE, FALSE, TRUE, position, radius);
		once->position = *position;
		once->radius = *radius;
		once->sphere_frame = render.frame_index;
		return;
	}
#endif
	light_compute_bounding_sphere(
		light_index,
		TRUE,
		FALSE,
		TRUE,
		position,
		radius);

	return;
}

void lights_render_diffuse(
	void)
{
	short cluster_indices[MAXIMUM_CLUSTERS_PER_LIGHT];
	short light_index;

	rasterizer_environment_diffuse_lights_begin();
	if (should_render_lights())
	{
		for (light_index = 0;
			light_index < lights_globals.scene_point_light_count;
			light_index++)
		{
			struct light_datum *light = light_get(
				lights_globals.scene_point_lights[light_index]);

			if (TEST_FLAG(light->flags, _point_light_dynamic_bit)
				&& light->rasterizer_light_index != NONE)
			{
				boolean skip_clusters = TEST_FLAG(light->flags,
						_point_light_attached_to_first_person_weapon_bit)
					&& TEST_FLAG(light_definition_get(light->definition_index)->flags,
						_light_definition_supersize_in_first_person_bit);
				short cluster_count = 0;
				real_point3d center;
				real radius;

				if (!skip_clusters)
				{
					cluster_count = light_build_cluster_array(
						lights_globals.scene_point_lights[light_index],
						MAXIMUM_CLUSTERS_PER_LIGHT,
						cluster_indices);
				}
				light_compute_bounding_sphere(
					lights_globals.scene_point_lights[light_index],
					FALSE,
					FALSE,
					FALSE,
					&center,
					&radius);
				structure_render_diffuse_light(
					light->rasterizer_light_index,
					&center,
					radius,
					cluster_count,
					skip_clusters ? NULL : cluster_indices);
			}
		}
	}
	rasterizer_environment_diffuse_lights_end();

	return;
}

void lights_render_specular(
	void)
{
	short cluster_indices[MAXIMUM_CLUSTERS_PER_LIGHT];
	short light_index;

	rasterizer_environment_specular_lights_begin();
	if (should_render_lights())
	{
		for (light_index = 0;
			light_index < lights_globals.scene_point_light_count;
			light_index++)
		{
			struct light_datum *light = light_get(
				lights_globals.scene_point_lights[light_index]);

			if (TEST_FLAG(light->flags, _point_light_dynamic_bit)
				&& light->rasterizer_light_index != NONE
				&& !TEST_FLAG(light_definition_get(light->definition_index)->flags,
					_light_definition_no_specular_bit))
			{
				boolean skip_clusters = TEST_FLAG(light->flags,
						_point_light_attached_to_first_person_weapon_bit)
					&& TEST_FLAG(light_definition_get(light->definition_index)->flags,
						_light_definition_supersize_in_first_person_bit);
				short cluster_count = 0;
				real_point3d center;
				real radius;

				if (!skip_clusters)
				{
					cluster_count = light_build_cluster_array(
						lights_globals.scene_point_lights[light_index],
						MAXIMUM_CLUSTERS_PER_LIGHT,
						cluster_indices);
				}
				light_compute_bounding_sphere(
					lights_globals.scene_point_lights[light_index],
					FALSE,
					TRUE,
					FALSE,
					&center,
					&radius);
				structure_render_specular_light(
					light->rasterizer_light_index,
					&center,
					radius,
					cluster_count,
					skip_clusters ? NULL : cluster_indices);
			}
		}
	}
	rasterizer_environment_specular_lights_end();

	return;
}

#ifdef HALO_DC_PHASE_TIMERS
/* port: PROBE (phase N5's levers; --phase-timers): light reconnects, those
whose sphere and cluster are the ones of its last, and their time in us:
all, the marker's part, the cluster partition's (dc_phase_timers.c) */
unsigned long halo_dc_light_counts[5];
unsigned long long dc_bench_now(void);
static real_point3d probe_light_center[MAXIMUM_LIGHTS_PER_MAP];
static real probe_light_radius[MAXIMUM_LIGHTS_PER_MAP];
static short probe_light_cluster[MAXIMUM_LIGHTS_PER_MAP];
#endif

/* (refresh: light_refresh_connection's, a light still connected) */
static void light_connect_to_map(
	long light_index,
	boolean refresh)
{
	struct light_datum *light = light_get(light_index);
	struct point_light_definition *definition = light_definition_get(light->definition_index);
	struct object_marker markers[1];
	struct location location;
	real_point3d position;
	real radius;
#ifdef LIGHTS_KEPT_BUILT
	short key_node_index = NONE;
	unsigned long key_flags = 0;
#endif
#ifdef HALO_DC_PHASE_TIMERS
	unsigned long long probe_start = dc_bench_now(), probe_mark;

	halo_dc_light_counts[0]++;
#endif

#ifdef LIGHTS_KEPT_BUILT
	/* port: (phase N23 T2) a light whose place is made of what it was last
	time is where it was, and connected as it was (N5's keep, below,
	which it passes over); the check makes it again and compares */
	if (TICK_KERNEL_LIGHTS && TICK_WORK && refresh &&
		TEST_FLAG(light->flags, _point_light_connects_to_map_bit) &&
		TEST_FLAG(light->flags, _point_light_connected_to_map_bit) &&
		light_connections[DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index)].light_index == light_index &&
		light_key_same(light_index, light))
	{
#ifdef HALO_DC_TICK_KERNELS_CHECK
		light_kept_check.light_index = light_index;
		light_kept_check.position = light->position;
		light_kept_check.forward = light->forward;
		light_kept_check.up = light->up;
#else
		return;
#endif
	}
#endif

	if (light->parent_light_index == NONE)
	{
#ifdef LIGHTS_KEPT_BUILT
		short marker_count =
#endif
		object_get_marker_by_name(
			light->object_index,
			object_get_attachment_marker_name(light->object_index, light->attachment_marker_index),
			markers,
			1);
#ifdef LIGHTS_KEPT_BUILT
		/* (no marker: node 0, by object_get_node_matrix) */
		key_node_index = markers[0].node_index;
		key_flags = marker_count > 0 ? FLAG(0) : 0;
#endif
		light->position = markers[0].matrix.position;
		light->forward = markers[0].matrix.forward;
		light->up = markers[0].matrix.up;
	}
	else if (object_try_and_get(light->object_index))
	{
		real_matrix4x3 *node_matrix = object_get_node_matrix(light->object_index, light->attachment_marker_index);
#ifdef LIGHTS_KEPT_BUILT
		key_node_index = light->attachment_marker_index;
#endif

		matrix4x3_transform_point(node_matrix, &light->node.relative_position, &light->position);
		matrix4x3_transform_normal(node_matrix, &light->node.relative_forward, &light->forward);
		perpendicular3d(&light->forward, &light->up);
		normalize3d(&light->up);
	}
#ifdef HALO_DC_PHASE_TIMERS
	probe_mark = dc_bench_now();
	halo_dc_light_counts[3] += (unsigned long)(probe_mark - probe_start);
#endif

	if (TEST_FLAG(light->flags, _point_light_connects_to_map_bit))
	{
		light_compute_bounding_sphere(
			light_index,
			TRUE,
			FALSE,
			TRUE,
			&position,
			&radius);
		match_assert(
			"c:\\halo\\SOURCE\\objects\\object_lights.c",
			0x4F9,
			refresh || !TEST_FLAG(light->flags, _point_light_connected_to_map_bit));
		if (light->object_index != NONE && object_try_and_get(light->object_index))
		{
			object_get_location(light->object_index, &location);
		}
		else
		{
			scenario_location_from_point(&location, &position);
		}
#ifdef HALO_DC_PHASE_TIMERS
		{
			short absolute = DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index);

			if (probe_light_radius[absolute] == radius && probe_light_cluster[absolute] == location.cluster_index &&
				probe_light_center[absolute].x == position.x && probe_light_center[absolute].y == position.y &&
				probe_light_center[absolute].z == position.z)
			{
				halo_dc_light_counts[1]++;
			}
			probe_light_radius[absolute] = radius;
			probe_light_cluster[absolute] = location.cluster_index;
			probe_light_center[absolute] = position;
			probe_mark = dc_bench_now();
		}
#endif
#ifdef TICK_WORK_BUILT
		if (TICK_WORK && refresh)
		{
			short absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index);

			/* port: (phase N5) the clusters a light is in come of its sphere
			and its object's cluster alone (cluster_partition_reconnect), so a
			light connected with the same ones keeps its references: a
			resting weapon's or vehicle's every tick, which it disconnected
			and reconnected to the same clusters. Only the order of a
			cluster's lights changes, which the renderer reads (the brightest
			kept when more reach an object than it takes) */
			if (TEST_FLAG(light->flags, _point_light_connected_to_map_bit) &&
				light_connections[absolute_index].light_index == light_index &&
				light_connections[absolute_index].radius == radius &&
				light_connections[absolute_index].cluster_index == location.cluster_index &&
				light_connections[absolute_index].center.x == position.x &&
				light_connections[absolute_index].center.y == position.y &&
				light_connections[absolute_index].center.z == position.z)
			{
#ifdef LIGHTS_KEPT_BUILT
				if (TICK_KERNEL_LIGHTS && key_node_index != NONE && light->object_index != NONE &&
					object_try_and_get(light->object_index))
					light_key_set(light_index, light, key_node_index, key_flags, location.cluster_index);
#ifdef HALO_DC_TICK_KERNELS_CHECK
				light_kept_compare(light_index, TRUE);
#endif
#endif
				return;
			}
			if (TEST_FLAG(light->flags, _point_light_connected_to_map_bit))
			{
				light_disconnect_from_map(light_index);
			}
		}
#endif
		cluster_partition_reconnect(
			&light_cluster_partition,
			light_index,
			&light->cluster_reference,
			&position,
			radius,
			&location);
		LIGHT_GENERATION_BUMP(light_index);
		SET_FLAG(light->flags, _point_light_connected_to_map_bit, TRUE);
#ifdef TICK_WORK_BUILT
		{
			short absolute_index = DATUM_INDEX_TO_ABSOLUTE_INDEX(light_index);

			light_connections[absolute_index].light_index = light_index;
			light_connections[absolute_index].center = position;
			light_connections[absolute_index].radius = radius;
			light_connections[absolute_index].cluster_index = location.cluster_index;
		}
#endif
#ifdef LIGHTS_KEPT_BUILT
		if (TICK_KERNEL_LIGHTS && TICK_WORK && key_node_index != NONE && light->object_index != NONE &&
			object_try_and_get(light->object_index))
		{
			light_key_set(light_index, light, key_node_index, key_flags, location.cluster_index);
		}
#ifdef HALO_DC_TICK_KERNELS_CHECK
		light_kept_compare(light_index, FALSE);
#endif
#endif
#ifdef HALO_DC_PHASE_TIMERS
		halo_dc_light_counts[4] += (unsigned long)(dc_bench_now() - probe_mark);
#endif
	}
#ifdef HALO_DC_PHASE_TIMERS
	halo_dc_light_counts[2] += (unsigned long)(dc_bench_now() - probe_start);
#endif

	return;
}

void light_reconnect_to_map(
	long light_index)
{
	light_connect_to_map(light_index, FALSE);
}

#ifdef TICK_WORK_BUILT
/* port: (phase N5) light_disconnect_from_map and light_reconnect_to_map in
one, for a light that is connected: its references kept when its sphere
and cluster are the ones it has (light_connect_to_map) */
void light_refresh_connection(
	long light_index)
{
	if (TICK_WORK)
	{
		light_connect_to_map(light_index, TRUE);
	}
	else
	{
		light_disconnect_from_map(light_index);
		light_reconnect_to_map(light_index);
	}
}
#endif

/* a light of a cluster, for find_point_lights_for_object_in_cluster: as
the Xbox's loop does each, marking it (so its other clusters pass it over) */
static void find_point_light_for_object(
	long object_index,
	long light_index,
	real_point3d const *center,
	real radius,
	long *light_indices,
	real *light_intensities,
	real *light_attenuations,
	short *light_count,
	short maximum_light_count)
{
	if (light_unmarked(light_index))
	{
		struct light_datum *light = light_get(light_index);

		if (light->rasterizer_light_index != NONE
			&& (light->object_index != object_index
				|| !TEST_FLAG(light_definition_get(light->definition_index)->flags,
					_light_definition_dont_light_own_object_bit)))
		{
			real distance = distance3d(&light->position, center);

			if (distance < radius + light->radius)
			{
				real attenuation = light_attenuation(light->radius, distance);
				real intensity = real_rgb_color_brightness(&light->color) * attenuation;
				short index;

				if (*light_count < maximum_light_count)
				{
					index = (*light_count)++;
				}
				else
				{
					real minimum_intensity = REAL_MAX;
					short dimmest_index = NONE;

					for (index = 0; index < *light_count; index++)
					{
						if (minimum_intensity > light_intensities[index])
						{
							minimum_intensity = light_intensities[index];
							dimmest_index = index;
						}
					}

					if (minimum_intensity < intensity)
					{
						index = dimmest_index;
					}
				}

				if (index < maximum_light_count)
				{
#ifdef HALO_DC_FLARE_LIGHTS_OFF_CHECK
					/* (phase LDB's LD2: a light the switch would not have made, in an object's list) */
					if (FLARE_LIGHTS_OFF && light_flare_only(light_index))
						FLARE_LIGHT_READ(0);
#endif
					light_indices[index] = light_index;
					light_intensities[index] = intensity;
					light_attenuations[index] = attenuation;
				}
			}
		}
		light_mark(light_index);
	}
}

/* port: a cluster's lights in its list's order, with where each is and how
far it reaches, kept while none of that changes: while the light partition's
lists (cluster_partitions.c's port_modification_count) and the lights' radii
and rasterizer lights (lights_port.radius_writes, written as a frame's lights
are prepared) are as they were; a light only moves as it joins its clusters
again. An object lit (each object drawn, each shadow) then passes over the
lights too far to reach it without their datums or the list's: with hundreds
of lights in a cluster (network co-op's extra enemies), reading them was
most of a frame's lighting. FALSE: not kept (the list walked as before). */
static boolean lights_port_cluster(
	short cluster_index,
	short *first_entry,
	short *entry_count)
{
	unsigned long generation = 1 + light_cluster_partition.port_modification_count + lights_port.radius_writes;
	long reference_index;
	long light_index;
	short first;

	if (cluster_index < 0 || cluster_index >= MAXIMUM_CLUSTERS_PER_STRUCTURE)
		return FALSE;
	if (lights_port.generation != generation)
	{
		lights_port.generation = generation;
		lights_port.entry_count = 0;
	}
	if (lights_port.cluster_generations[cluster_index] != generation)
	{
		first = lights_port.entry_count;
		for (light_index = cluster_partition_get_first_datum(&light_cluster_partition, &reference_index, cluster_index);
			light_index != NONE;
			light_index = cluster_partition_get_next_datum(&light_cluster_partition, &reference_index))
		{
			struct light_datum *light = light_get(light_index);
			struct lights_port_entry *entry;

			/* (one not drawn this frame lights nothing: reaching an object,
			it would only be marked, for that object's other clusters to pass
			over) */
			if (light->rasterizer_light_index == NONE)
				continue;
			if (lights_port.entry_count >= LIGHTS_PORT_MAXIMUM_ENTRIES)
			{
				/* (more than are kept: this cluster's walked) */
				lights_port.entry_count = first;
				first = NONE;
				break;
			}
			entry = &lights_port.entries[lights_port.entry_count++];
#ifdef HALO_DREAMCAST
			HIGHWATER("lights_port_entries", lights_port.entry_count);
#endif
			entry->light_index = light_index;
			entry->position = light->position;
			entry->radius = light->radius;
		}
		lights_port.cluster_generations[cluster_index] = generation;
		lights_port.cluster_first_entries[cluster_index] = first;
		lights_port.cluster_entry_counts[cluster_index] = first == NONE ? 0 : (short)(lights_port.entry_count - first);
	}
	if (lights_port.cluster_first_entries[cluster_index] == NONE)
		return FALSE;
	*first_entry = lights_port.cluster_first_entries[cluster_index];
	*entry_count = lights_port.cluster_entry_counts[cluster_index];
	return TRUE;
}

static void find_point_lights_for_object_in_cluster(
	long object_index,
	short cluster_index,
	real_point3d const *center,
	real radius,
	long *light_indices,
	real *light_intensities,
	real *light_attenuations,
	short *light_count,
	short maximum_light_count)
{
	long light_index;
	long reference_index;
	short first_entry, entry_count;

	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		0x544,
		lights_globals.marker_initialized);
	/* port: the cluster's lights as kept (lights_port_cluster). A light too
	far to reach the object is passed over: the Xbox's loop tested it the
	same, on the same position and radius, and rejected it. Left unmarked, it
	is tested again in the object's other clusters, and rejected again.
	Most are far along one axis, which says so without the distance: a
	distance is never less than one axis of it but for rounding, a few parts
	in 2^24, well inside the margin here. */
	if (lights_port_cluster(cluster_index, &first_entry, &entry_count))
	{
		short entry_index;

		for (entry_index = first_entry; entry_index < first_entry + entry_count; entry_index++)
		{
			struct lights_port_entry const *entry = &lights_port.entries[entry_index];
			real reach = radius + entry->radius;
			real bound = reach * 1.000001f;
			real offset;

			offset = entry->position.x - center->x;
			if (offset > bound || -offset > bound)
				continue;
			offset = entry->position.y - center->y;
			if (offset > bound || -offset > bound)
				continue;
			offset = entry->position.z - center->z;
			if (offset > bound || -offset > bound)
				continue;
			if (!(distance3d(&entry->position, center) < reach))
				continue;
			find_point_light_for_object(object_index, entry->light_index, center, radius, light_indices,
				light_intensities, light_attenuations, light_count, maximum_light_count);
		}
		return;
	}
	for (light_index = cluster_partition_get_first_datum(&light_cluster_partition, &reference_index, cluster_index);
		light_index != NONE;
		light_index = cluster_partition_get_next_datum(&light_cluster_partition, &reference_index))
	{
		find_point_light_for_object(object_index, light_index, center, radius, light_indices, light_intensities,
			light_attenuations, light_count, maximum_light_count);
	}

	return;
}

void lights_illumination_at_point(
	real_point3d const *point,
	struct location const *location,
	real_rgb_color *color)
{
	*color = *global_real_rgb_black;
	{
		short lightmap_index;
		short material_index;
		long surface_index;
		real s;
		real t;
		real_point3d collision_point;

		if (structure_test_vector(
			point,
			&lightmap_sample_raycast_down,
			&collision_point,
			&lightmap_index,
			&material_index,
			&surface_index,
			&s,
			&t))
		{
			struct structure_bsp *structure = global_structure_bsp_get();
			struct structure_lightmap *lightmap = TAG_BLOCK_GET_ELEMENT(
				&structure->lightmaps,
				lightmap_index,
				struct structure_lightmap);
			struct structure_material *material = TAG_BLOCK_GET_ELEMENT(
				&lightmap->materials,
				material_index,
				struct structure_material);

			if (structure->lightmap_group.index != NONE
				&& lightmap->bitmap_index != NONE)
			{
				struct bitmap_data *bitmap = bitmap_group_try_and_get_bitmap(
					structure->lightmap_group.index,
					lightmap->bitmap_index);
				struct structure_surface const *surface = TAG_BLOCK_GET_ELEMENT(
					&structure->surfaces,
					surface_index,
					struct structure_surface);

				match_assert(
					"c:\\halo\\SOURCE\\objects\\object_lights.c",
					854,
					material->lightmap_vertices.type==_rasterizer_vertex_type_environment_lightmap_uncompressed || material->lightmap_vertices.type==_rasterizer_vertex_type_environment_lightmap_compressed);
				if (_texture_cache_bitmap_get_hardware_format(bitmap, FALSE, FALSE))
				{
					sample_lightmap(material, bitmap, surface, s, t, color);
				}
			}
		}
	}

	if (location->cluster_index != NONE)
	{
		long light_indices[MAXIMUM_RENDERED_POINT_LIGHTS];
		real light_intensities[MAXIMUM_RENDERED_POINT_LIGHTS];
		real light_attenuations[MAXIMUM_RENDERED_POINT_LIGHTS];
		short light_count = 0;
		short light_index;

		light_marker_begin();
		find_point_lights_for_object_in_cluster(
			NONE,
			location->cluster_index,
			point,
			0.0f,
			light_indices,
			light_intensities,
			light_attenuations,
			&light_count,
			MAXIMUM_RENDERED_POINT_LIGHTS);
		light_marker_end();
		for (light_index = 0; light_index < light_count; light_index++)
		{
			struct light_datum *light = light_get(light_indices[light_index]);

#ifdef HALO_DC_FLARE_LIGHTS_OFF_CHECK
			/* (phase LDB's LD2: a light the switch would not have made, lighting a point) */
			if (FLARE_LIGHTS_OFF && light_flare_only(light_indices[light_index]) &&
				TEST_FLAG(light->flags, _point_light_dynamic_bit))
				FLARE_LIGHT_READ(1);
#endif
			if (TEST_FLAG(light->flags, _point_light_dynamic_bit))
			{
				color->red += light->color.red * light_attenuations[light_index];
				color->green += light->color.green * light_attenuations[light_index];
				color->blue += light->color.blue * light_attenuations[light_index];
			}
		}
	}

	color->red = PIN(color->red, 0.0f, 1.0f);
	color->green = PIN(color->green, 0.0f, 1.0f);
	color->blue = PIN(color->blue, 0.0f, 1.0f);

	return;
}

boolean lights_model_lights_out(
	void)
{
	return MODEL_LIGHTS_OUT_ON;
}

void lights_prepare_for_object_dynamic(
	long object_index,
	struct render_lighting *lighting)
{
	if (MODEL_LIGHTS_OUT_ON) /* port: (phase ML) */
	{
		lighting->point_light_count = 0;
		return;
	}
	lights_prepare_for_object_dynamic_lit(object_index, lighting);
}

void lights_prepare_for_object_dynamic_lit(
	long object_index,
	struct render_lighting *lighting)
{
	struct object_cluster_iterator iterator;
	real_point3d center;
	real radius;
	real light_intensities[MAXIMUM_RENDERED_POINT_LIGHTS];
	real light_attenuations[MAXIMUM_RENDERED_POINT_LIGHTS];
	short cluster_index;
	short light_index;

	object_get_bounding_sphere(object_index, &center, &radius);
	lighting->point_light_count = 0;
	light_marker_begin();
	for (cluster_index = object_get_first_cluster(&iterator, object_index);
		cluster_index != NONE;
		cluster_index = object_get_next_cluster(&iterator, object_index))
	{
		find_point_lights_for_object_in_cluster(
			object_index,
			cluster_index,
			&center,
			radius,
			lighting->point_light_indices,
			light_intensities,
			light_attenuations,
			&lighting->point_light_count,
			MAXIMUM_RENDERED_POINT_LIGHTS);
	}
	light_marker_end();
	for (light_index = 0; light_index < lighting->point_light_count; light_index++)
	{
		lighting->point_light_indices[light_index] =
			light_get(lighting->point_light_indices[light_index])->rasterizer_light_index;
	}

	return;
}

static void build_distant_lights(
	long flags,
	real_vector3d const *surface_normal,
	real_rgb_color const *diffuse_color,
	real_vector3d const *radiosity_normal,
	real radiosity_accuracy,
	real_rgb_color const *lightmap_color,
	struct render_lighting *lighting)
{
	real brightness = real_rgb_color_brightness(lightmap_color);
	real accuracy, horizontal_length, ambient;

	lighting->ambient_color.red = lightmap_color->red * object_light_ambient_scale + object_light_ambient_base;
	lighting->ambient_color.green = lightmap_color->green * object_light_ambient_scale + object_light_ambient_base;
	lighting->ambient_color.blue = lightmap_color->blue * object_light_ambient_scale + object_light_ambient_base;
	lighting->distant_light_count = 2;
	lighting->distant_lights[0].color = *lightmap_color;
	lighting->distant_lights[0].direction.i = -radiosity_normal->i;
	lighting->distant_lights[0].direction.j = -radiosity_normal->j;
	lighting->distant_lights[0].direction.k = -radiosity_normal->k;
	lighting->distant_lights[1].color.red = diffuse_color->red * object_light_secondary_scale * brightness;
	lighting->distant_lights[1].color.green = diffuse_color->green * object_light_secondary_scale * brightness;
	lighting->distant_lights[1].color.blue = diffuse_color->blue * object_light_secondary_scale * brightness;
	lighting->distant_lights[1].direction = *surface_normal;
	lighting->reflection_tint_color.alpha = PIN(brightness * 1.5f + 0.25f, 0.0f, 1.0f);
	lighting->reflection_tint_color.red = PIN(diffuse_color->red * 3.0f + 0.5f, 0.0f, 1.0f);
	lighting->reflection_tint_color.green = PIN(diffuse_color->green * 3.0f + 0.5f, 0.0f, 1.0f);
	lighting->reflection_tint_color.blue = PIN(diffuse_color->blue * 3.0f + 0.5f, 0.0f, 1.0f);
	lighting->reflection_tint_color.red *= PIN(lightmap_color->red * 2.0f + 0.25f, 0.0f, 1.0f);
	lighting->reflection_tint_color.green *= PIN(lightmap_color->green * 2.0f + 0.25f, 0.0f, 1.0f);
	lighting->reflection_tint_color.blue *= PIN(lightmap_color->blue * 2.0f + 0.25f, 0.0f, 1.0f);
	accuracy = power(radiosity_accuracy, 0.25f);
	lighting->shadow_vector.i = lighting->distant_lights[0].direction.i * accuracy;
	lighting->shadow_vector.j = lighting->distant_lights[0].direction.j * accuracy;
	horizontal_length = magnitude2d((real_vector2d *)&lighting->shadow_vector);
	if (horizontal_length < 0.707f)
	{
		lighting->shadow_vector.k = -square_root(1.0f - horizontal_length * horizontal_length);
	}
	else
	{
		lighting->shadow_vector.k = -0.707f;
		horizontal_length = 0.707f / horizontal_length;
		lighting->shadow_vector.i *= horizontal_length;
		lighting->shadow_vector.j *= horizontal_length;
	}
	ambient = (1.0f - radiosity_accuracy) * 0.5f;
	lighting->shadow_color.red = PIN(1.0f - lighting->distant_lights[0].color.red * 1.3f + ambient,
		object_light_ambient_base, 1.0f);
	lighting->shadow_color.green = PIN(1.0f - lighting->distant_lights[0].color.green * 1.3f + ambient,
		object_light_ambient_base, 1.0f);
	lighting->shadow_color.blue = PIN(1.0f - lighting->distant_lights[0].color.blue * 1.3f + ambient,
		object_light_ambient_base, 1.0f);
	if (TEST_FLAG(flags, _distant_lighting_brighten_bit))
	{
		brighten_real_rgb_color(&lighting->ambient_color, 0.2f);
		brighten_real_rgb_color(&lighting->distant_lights[0].color, 0.3f);
		brighten_real_rgb_color(&lighting->distant_lights[1].color, 0.2f);
		brighten_real_rgb_color(&lighting->reflection_tint_color.rgb, 0.5f);
		lighting->reflection_tint_color.alpha = 1.0f;
	}

	return;
}

#if defined(HALO_DC_STATIC_LIGHT_KEEP) || defined(HALO_DC_PROBE_SW1)
#define LIGHT_LOAD_LOG_BUILT 1
/* port: SW2 (--static-light-keep): the loads a call made, kept with its answer (object_lights_rendering.h) */
struct light_load_log *light_load_log_target = NULL;

static void light_load_log_add(
	struct bitmap_data *lightmap_bitmap,
	struct bitmap_data *diffuse_bitmap)
{
	struct light_load_log *log = light_load_log_target;

	if (log)
	{
		if (log->count + 2 > LIGHT_LOAD_LOG_BITMAPS)
		{
			log->failed = TRUE;
		}
		else
		{
			log->bitmaps[log->count++] = lightmap_bitmap;
			log->bitmaps[log->count++] = diffuse_bitmap;
		}
	}
}

static void light_load_log_fail(
	void)
{
	if (light_load_log_target)
	{
		light_load_log_target->failed = TRUE;
	}
}

boolean light_load_log_replay(
	struct light_load_log const *log)
{
	long index;

	for (index = 0; index < log->count; index += 2)
	{
		if (texture_cache_bitmap_load(log->bitmaps[index]) == NULL ||
			texture_cache_bitmap_load(log->bitmaps[index + 1]) == NULL)
		{
			return FALSE;
		}
	}
	return TRUE;
}
#endif

#if defined(HALO_DC_STATIC_LIGHT_MEMO) || defined(HALO_DC_STATIC_LIGHT_MEMO_AB)
/* port: (N88 L1, build.py --static-light-memo; an internal note) an object's light from the
lightmap under it (a ray down, the surface's vertices decoded, its lightmap and base map sampled: about 30,000 cycles)
is a function of the bsp, the breakable surfaces' flags (the ray passes a broken one), the point's bits and the flags
asked with, and whether the two bitmaps are in the texture cache. An item, a parked vehicle or a standing player asks
it again from where it asked last, every tick when it is large on the screen: the answers kept by those inputs, and
the two bitmaps loaded again as the walk loads them (the texture cache sees the same calls; a load that fails gives
the walk's answer for it). --static-light-memo-check walks too and compares */
#define STATIC_LIGHT_MEMO_BUILT 1
#ifdef HALO_DC_STATIC_LIGHT_MEMO_AB
#include "dc_bench.h"
#define STATIC_LIGHT_MEMO DC_AB3(DC_AB3_STATIC_LIGHT_MEMO)
#else
#define STATIC_LIGHT_MEMO 1
#endif
/* port: (phase FO's M, build.py --light-memo-ways; an internal note) the same 32 answers in
16 sets of two: an asker's answer goes into its set's way no asker has found again, else the one found least lately,
so a moving player's answers (asked once each) no longer push out a resting item's (asked again every 11 ticks).
Which answers are kept changes nothing an answer is: the walk's (exact, the check's comparison) */
#if defined(HALO_DC_LIGHT_MEMO_WAYS_AB)
#include "dc_bench.h"
#define LIGHT_MEMO_WAYS (DC_AB4(DC_AB4_LIGHT_MEMO_WAYS) != 0)
#elif defined(HALO_DC_LIGHT_MEMO_WAYS)
#define LIGHT_MEMO_WAYS 1
#else
#define LIGHT_MEMO_WAYS 0
#endif
enum
{
	STATIC_LIGHT_MEMO_ENTRIES = 32,
	STATIC_LIGHT_MEMO_FLAG_BYTES = 32, /* (breakable_surfaces.c's flags a bsp) */
};
struct static_light_memo
{
	struct structure_bsp *bsp; /* NULL: unused */
	unsigned long position[3];
	long flags;
	boolean result;
	boolean found_again; /* (--light-memo-ways: found since it was kept) */
	struct bitmap_data *lightmap_bitmap; /* NULL: the walk loaded none */
	struct bitmap_data *diffuse_bitmap;
	struct render_lighting lighting;
};
static struct static_light_memo static_light_memos[STATIC_LIGHT_MEMO_ENTRIES];
static byte static_light_memo_breakable[STATIC_LIGHT_MEMO_FLAG_BYTES];
static byte static_light_memo_recent[STATIC_LIGHT_MEMO_ENTRIES / 2]; /* (--light-memo-ways: a set's way found last) */
static byte static_light_memo_misses[STATIC_LIGHT_MEMO_ENTRIES / 2]; /* (and its misses since a find: at 16 the set's
answers are no longer kept over others, so one no asker wants any more leaves) */
/* (what the walk below loaded: set as it loads them) */
static struct bitmap_data *static_light_walk_lightmap, *static_light_walk_diffuse;
static boolean static_light_walk_loads_failed;
#ifdef HALO_DC_STATIC_LIGHT_MEMO_CHECK
static unsigned long static_light_memo_used, static_light_memo_differences, static_light_memo_missed;
#endif

void lights_static_memo_flush(
	void)
{
	csmemset(static_light_memos, 0, sizeof(static_light_memos));
}

static boolean lights_distant_lighting_walk(
	long flags,
	real_point3d const *position,
	struct render_lighting *lighting);

static unsigned long static_light_memo_bits(
	real value)
{
	unsigned long bits;

	csmemcpy(&bits, &value, sizeof(bits));
	return bits;
}

boolean lights_distant_lighting_at_point(
	long flags,
	real_point3d const *position,
	struct render_lighting *lighting)
{
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	struct static_light_memo *memo;
	unsigned long bits[3];
	boolean result;

	if (!STATIC_LIGHT_MEMO)
	{
		return lights_distant_lighting_walk(flags, position, lighting);
	}
	{
		byte const *breakable = breakable_surface_flags_get();

		if (csmemcmp(static_light_memo_breakable, breakable, STATIC_LIGHT_MEMO_FLAG_BYTES))
		{
			lights_static_memo_flush();
			csmemcpy(static_light_memo_breakable, breakable, STATIC_LIGHT_MEMO_FLAG_BYTES);
		}
	}
	bits[0] = static_light_memo_bits(position->x);
	bits[1] = static_light_memo_bits(position->y);
	bits[2] = static_light_memo_bits(position->z);
	{
		unsigned long hash = (bits[0] ^ (bits[1] * 3) ^ (bits[2] * 5) ^ (unsigned long)flags) >> 4;

		if (LIGHT_MEMO_WAYS)
		{
			unsigned long set = hash % (STATIC_LIGHT_MEMO_ENTRIES / 2);
			struct static_light_memo *ways = &static_light_memos[2 * set];
			int way;

			for (way = 0; way < 2; way++)
			{
				if (ways[way].bsp == structure_bsp && ways[way].flags == flags && ways[way].position[0] == bits[0] &&
					ways[way].position[1] == bits[1] && ways[way].position[2] == bits[2])
				{
					break;
				}
			}
			if (way < 2)
			{
				ways[way].found_again = TRUE;
				static_light_memo_recent[set] = (byte)way;
				static_light_memo_misses[set] = 0;
			}
			else
			{
				if (++static_light_memo_misses[set] >= 16)
				{
					ways[0].found_again = ways[1].found_again = FALSE;
					static_light_memo_misses[set] = 0;
				}
				/* (the way to fill if the walk is kept: one not found again, the other than the last found first) */
				int other = !static_light_memo_recent[set];

				way = !ways[other].found_again ? other : !ways[!other].found_again ? !other : other;
			}
			memo = &ways[way];
		}
		else
		{
			memo = &static_light_memos[hash % STATIC_LIGHT_MEMO_ENTRIES];
		}
	}
	if (memo->bsp == structure_bsp && memo->flags == flags &&
		memo->position[0] == bits[0] && memo->position[1] == bits[1] && memo->position[2] == bits[2])
	{
		/* (the walk's loads, in its order; a failed one is its answer without the samples) */
		result = memo->result;
#ifdef LIGHT_LOAD_LOG_BUILT
		if (memo->lightmap_bitmap)
		{
			light_load_log_add(memo->lightmap_bitmap, memo->diffuse_bitmap);
		}
#endif
		if (memo->lightmap_bitmap &&
			(texture_cache_bitmap_load(memo->lightmap_bitmap) == NULL ||
				texture_cache_bitmap_load(memo->diffuse_bitmap) == NULL))
		{
#ifdef LIGHT_LOAD_LOG_BUILT
			light_load_log_fail();
#endif
			/* (the walk's lighting before it samples: the bsp's default, or the objects') */
			if (structure_bsp->default_lighting.ambient_color.red != 0.0f)
			{
				*lighting = structure_bsp->default_lighting;
				lighting->distant_light_count = 2;
			}
			else
			{
				*lighting = default_object_lighting;
			}
			result = FALSE;
		}
		else
		{
			*lighting = memo->lighting;
		}
#ifdef HALO_DC_STATIC_LIGHT_MEMO_CHECK
		{
			struct render_lighting walked;
			boolean walked_result = lights_distant_lighting_walk(flags, position, &walked);

			static_light_memo_used++;
			if (walked_result != result || csmemcmp(&walked, lighting, sizeof(walked)))
			{
				static_light_memo_differences++;
				printf("static-light-memo: DIFFERENCE result %d kept %d\n", (int)walked_result, (int)result);
			}
			if ((static_light_memo_used & 1023) == 0)
			{
				printf("static-light-memo: %lu kept and compared, %lu differences\n", static_light_memo_used,
					static_light_memo_differences);
			}
		}
#endif
		return result;
	}
#ifdef HALO_DC_STATIC_LIGHT_MEMO_CHECK
	if ((++static_light_memo_missed & 255) == 0)
	{
		printf("static-light-memo: %lu missed, %lu kept\n", static_light_memo_missed, static_light_memo_used);
	}
#endif
	static_light_walk_lightmap = NULL;
	static_light_walk_diffuse = NULL;
	static_light_walk_loads_failed = FALSE;
	result = lights_distant_lighting_walk(flags, position, lighting);
	if (!static_light_walk_loads_failed)
	{
		memo->bsp = structure_bsp;
		memo->found_again = FALSE;
		if (LIGHT_MEMO_WAYS)
		{
			static_light_memo_recent[(memo - static_light_memos) / 2] = (byte)((memo - static_light_memos) & 1);
		}
		memo->flags = flags;
		memo->position[0] = bits[0];
		memo->position[1] = bits[1];
		memo->position[2] = bits[2];
		memo->result = result;
		memo->lightmap_bitmap = static_light_walk_lightmap;
		memo->diffuse_bitmap = static_light_walk_diffuse;
		memo->lighting = *lighting;
	}
	return result;
}

static boolean lights_distant_lighting_walk(
	long flags,
	real_point3d const *position,
	struct render_lighting *lighting)
#else
boolean lights_distant_lighting_at_point(
	long flags,
	real_point3d const *position,
	struct render_lighting *lighting)
#endif
{
	boolean result = FALSE;
	real s;
	real t;
	short lightmap_index;
	short material_index;
	real lengths[3];
	long surface_index;
	real_rgb_color lightmap_color;
	real_vector3d normals[3];
	real_vector3d radiosity_normal;
	real_vector3d surface_normal;
	real_rgb_color diffuse_color;
	real_point3d collision_point;
	struct structure_bsp *structure_bsp = global_structure_bsp_get();
	real_vector3d const *raycasts;
	short raycast_count;
	short raycast_index;

	if (structure_bsp->default_lighting.ambient_color.red != 0.0f)
	{
		*lighting = structure_bsp->default_lighting;
		lighting->distant_light_count = 2;
	}
	else
	{
		*lighting = default_object_lighting;
	}
	if (TEST_FLAG(flags, _distant_lighting_raycast_sideways_bit))
	{
		raycasts = lightmap_sample_raycast_sideways;
		raycast_count = NUMBER_OF_LIGHTMAP_SAMPLE_SIDEWAYS_RAYCASTS;
	}
	else
	{
		raycasts = &lightmap_sample_raycast_down;
		raycast_count = 1;
	}
	for (raycast_index = 0; raycast_index < raycast_count; raycast_index++)
	{
		if (structure_test_vector(
			position,
			&raycasts[raycast_index],
			&collision_point,
			&lightmap_index,
			&material_index,
			&surface_index,
			&s,
			&t))
		{
			struct structure_lightmap *lightmap;
			struct structure_material *material;
			struct shader *shader;

			structure_bsp = global_structure_bsp_get();
			lightmap = TAG_BLOCK_GET_ELEMENT(
				&structure_bsp->lightmaps,
				lightmap_index,
				struct structure_lightmap);
			material = TAG_BLOCK_GET_ELEMENT(
				&lightmap->materials,
				material_index,
				struct structure_material);
			shader = shader_definition_get(material->shader.index);
			if (shader->base.type == _shader_type_environment)
			{
				struct shader_environment_definition *shader_environment =
					shader_environment_definition_get(shader);

				if (structure_bsp->lightmap_group.index != NONE
					&& lightmap->bitmap_index != NONE
					&& shader_environment->base_map.index != NONE)
				{
					struct structure_surface const *surface = TAG_BLOCK_GET_ELEMENT(
						&structure_bsp->surfaces,
						surface_index,
						struct structure_surface);
					struct bitmap_data *lightmap_bitmap = bitmap_group_try_and_get_bitmap(
						structure_bsp->lightmap_group.index,
						lightmap->bitmap_index);
					struct bitmap_data *diffuse_bitmap = bitmap_group_try_and_get_bitmap(
						shader_environment->base_map.index,
						(short)(material->permutation_index
							% bitmap_group_get(shader_environment->base_map.index)->bitmaps.count));

#ifdef STATIC_LIGHT_MEMO_BUILT
					/* port: (N88 L1) what the memo loads again, and whether a load failed (not kept) */
					if (lightmap_bitmap != NULL && diffuse_bitmap != NULL)
					{
						static_light_walk_lightmap = lightmap_bitmap;
						static_light_walk_diffuse = diffuse_bitmap;
					}
#endif
#ifdef LIGHT_LOAD_LOG_BUILT
					if (lightmap_bitmap != NULL && diffuse_bitmap != NULL)
					{
						light_load_log_add(lightmap_bitmap, diffuse_bitmap);
					}
#endif
					if (lightmap_bitmap != NULL
						&& diffuse_bitmap != NULL
						&& texture_cache_bitmap_load(lightmap_bitmap) != NULL
						&& texture_cache_bitmap_load(diffuse_bitmap) != NULL)
					{
						real radiosity_accuracy;

						sample_diffuse_texture(
							material,
							diffuse_bitmap,
							surface,
							s,
							t,
							&diffuse_color);
						sample_lightmap(
							material,
							lightmap_bitmap,
							surface,
							s,
							t,
							&lightmap_color);
						environment_vertex_compressed_get_normal(
							structure_material_get_vertex(material, surface->vertex_indices[0]),
							&normals[0]);
						environment_vertex_compressed_get_normal(
							structure_material_get_vertex(material, surface->vertex_indices[1]),
							&normals[1]);
						environment_vertex_compressed_get_normal(
							structure_material_get_vertex(material, surface->vertex_indices[2]),
							&normals[2]);
						shade_vector3d(
							&normals[0],
							&normals[1],
							&normals[2],
							s,
							t,
							&surface_normal);
						normalize3d(&surface_normal);
						environment_lightmap_vertex_compressed_get_incident_radiosity(
							structure_material_get_lightmap_vertex(material, surface->vertex_indices[0]),
							&normals[0]);
						environment_lightmap_vertex_compressed_get_incident_radiosity(
							structure_material_get_lightmap_vertex(material, surface->vertex_indices[1]),
							&normals[1]);
						environment_lightmap_vertex_compressed_get_incident_radiosity(
							structure_material_get_lightmap_vertex(material, surface->vertex_indices[2]),
							&normals[2]);
						lengths[0] = normalize3d(&normals[0]);
						lengths[1] = normalize3d(&normals[1]);
						lengths[2] = normalize3d(&normals[2]);
						shade_vector3d(
							&normals[0],
							&normals[1],
							&normals[2],
							s,
							t,
							&radiosity_normal);
						radiosity_accuracy = shade_scalar(lengths[0], lengths[1], lengths[2], s, t);
						normalize3d(&radiosity_normal);
						if (debug_object_lights)
						{
							real_argb_color color;

							color.rgb = lightmap_color;
							color.alpha = 1.0f;
							render_debug_point(
								TRUE,
								position,
								0.5f,
								&color);
							render_debug_vector(
								TRUE,
								position,
								&radiosity_normal,
								radiosity_accuracy,
								&color);
						}
						build_distant_lights(
							flags,
							&surface_normal,
							&diffuse_color,
							&radiosity_normal,
							radiosity_accuracy,
							&lightmap_color,
							lighting);
						result = TRUE;
					}
#if defined(STATIC_LIGHT_MEMO_BUILT) || defined(LIGHT_LOAD_LOG_BUILT)
					else if (lightmap_bitmap != NULL && diffuse_bitmap != NULL)
					{
#ifdef STATIC_LIGHT_MEMO_BUILT
						static_light_walk_loads_failed = TRUE; /* port: (N88 L1) */
#endif
#ifdef LIGHT_LOAD_LOG_BUILT
						light_load_log_fail();
#endif
					}
#endif
				}
			}

			break;
		}
	}

	return result;
}

void lights_prepare_for_object_static(
	long object_index,
	struct render_lighting *lighting)
{
	struct object_datum const *object = object_peek(object_index); /* port: (phase W) reads */
	long flags = 0;
	struct render_lighting sample;
	short sample_count;
	short corner_index;
	boolean sampled;

	match_assert(
		"c:\\halo\\SOURCE\\objects\\object_lights.c",
		970,
		lighting);
	if (TEST_FLAG(object->object.flags, _object_static_lighting_raycast_sideways_bit))
	{
		SET_FLAG(flags, _distant_lighting_raycast_sideways_bit, TRUE);
	}
	if (TEST_FLAG(object_definition_get(object->definition_index)->object.flags,
		_object_artificially_bright_bit))
	{
		SET_FLAG(flags, _distant_lighting_brighten_bit, TRUE);
	}
	sampled = lights_distant_lighting_at_point(
		flags,
		&object->object.bounding_sphere_center,
		lighting);
	if (TEST_FLAG(object->object.flags, _object_static_lighting_recompute_bit))
	{
		return;
	}
	if (sampled)
	{
		sample_count = 1;
	}
	else
	{
		sample_count = 0;
		csmemset(lighting, 0, sizeof(struct render_lighting));
		lighting->distant_light_count = 2;
	}
	for (corner_index = 0; corner_index < 4; corner_index++)
	{
		real_point3d point;

		point.x = (TEST_FLAG(corner_index, 0) ? 0.70710678f : -0.70710678f)
			* object->object.bounding_sphere_radius
			+ object->object.bounding_sphere_center.x;
		point.y = (TEST_FLAG(corner_index, 1) ? 0.70710678f : -0.70710678f)
			* object->object.bounding_sphere_radius
			+ object->object.bounding_sphere_center.y;
		point.z = object->object.bounding_sphere_center.z;
		if (lights_distant_lighting_at_point(
			flags,
			&point,
			&sample))
		{
			sample_count++;
			lighting->ambient_color.red += sample.ambient_color.red;
			lighting->ambient_color.green += sample.ambient_color.green;
			lighting->ambient_color.blue += sample.ambient_color.blue;
			lighting->reflection_tint_color.alpha += sample.reflection_tint_color.alpha;
			lighting->reflection_tint_color.red += sample.reflection_tint_color.red;
			lighting->reflection_tint_color.green += sample.reflection_tint_color.green;
			lighting->reflection_tint_color.blue += sample.reflection_tint_color.blue;
			lighting->distant_lights[0].color.red += sample.distant_lights[0].color.red;
			lighting->distant_lights[0].color.green += sample.distant_lights[0].color.green;
			lighting->distant_lights[0].color.blue += sample.distant_lights[0].color.blue;
			lighting->distant_lights[0].direction.i += sample.distant_lights[0].direction.i;
			lighting->distant_lights[0].direction.j += sample.distant_lights[0].direction.j;
			lighting->distant_lights[0].direction.k += sample.distant_lights[0].direction.k;
			lighting->distant_lights[1].color.red += sample.distant_lights[1].color.red;
			lighting->distant_lights[1].color.green += sample.distant_lights[1].color.green;
			lighting->distant_lights[1].color.blue += sample.distant_lights[1].color.blue;
			lighting->distant_lights[1].direction.i += sample.distant_lights[1].direction.i;
			lighting->distant_lights[1].direction.j += sample.distant_lights[1].direction.j;
			lighting->distant_lights[1].direction.k += sample.distant_lights[1].direction.k;
			lighting->shadow_color.red += sample.shadow_color.red;
			lighting->shadow_color.green += sample.shadow_color.green;
			lighting->shadow_color.blue += sample.shadow_color.blue;
			lighting->shadow_vector.i += sample.shadow_vector.i;
			lighting->shadow_vector.j += sample.shadow_vector.j;
			lighting->shadow_vector.k += sample.shadow_vector.k;
		}
	}
	if (sample_count > 1)
	{
		real scale = 1.0f / sample_count;

		lighting->ambient_color.red *= scale;
		lighting->ambient_color.green *= scale;
		lighting->ambient_color.blue *= scale;
		lighting->reflection_tint_color.alpha *= scale;
		lighting->reflection_tint_color.red *= scale;
		lighting->reflection_tint_color.green *= scale;
		lighting->reflection_tint_color.blue *= scale;
		lighting->distant_lights[0].color.red *= scale;
		lighting->distant_lights[0].color.green *= scale;
		lighting->distant_lights[0].color.blue *= scale;
		scale_vector3d(&lighting->distant_lights[0].direction, scale, &lighting->distant_lights[0].direction);
		normalize3d(&lighting->distant_lights[0].direction);
		lighting->distant_lights[1].color.red *= scale;
		lighting->distant_lights[1].color.green *= scale;
		lighting->distant_lights[1].color.blue *= scale;
		scale_vector3d(&lighting->distant_lights[1].direction, scale, &lighting->distant_lights[1].direction);
		normalize3d(&lighting->distant_lights[1].direction);
		lighting->shadow_color.red *= scale;
		lighting->shadow_color.green *= scale;
		lighting->shadow_color.blue *= scale;
		scale_vector3d(&lighting->shadow_vector, scale, &lighting->shadow_vector);
		normalize3d(&lighting->shadow_vector);
	}
	else if (sample_count == 0)
	{
		*lighting = sample;
	}

	return;
}
